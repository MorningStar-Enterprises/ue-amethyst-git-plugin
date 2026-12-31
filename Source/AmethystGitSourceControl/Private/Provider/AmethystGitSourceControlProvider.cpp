// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitSourceControlProvider.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Schedules revision control operations and publishes repository state to the editor.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-26T02:44:21-03:00
//  Modification Date : 2026-12-31T06:51:57-03:00
//  Version           : 1.0.0
//
//  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
//
//  License : MIT (see LICENSE.txt).
// -------------------------------------------------------------------------------------------------------------------------------------------------------------

// Copyright (c) 2014-2023 Sebastien Rombauts (sebastien.rombauts@gmail.com)
//
// Distributed under the MIT License (MIT) (See accompanying file LICENSE.txt
// or copy at http://opensource.org/licenses/MIT)

/**
 * @file AmethystGitSourceControlProvider.cpp
 * @brief Schedules revision control operations and publishes repository state to the editor.
 */

/**
 * @file AmethystGitSourceControlProvider.cpp
 * @brief Dispatches operations and reconciles saved assets with the index.
 */

#include "AmethystGitSourceControlProvider.h"

#include "UI/AmethystGitMessageLog.h"
#include "UI/AmethystGitSourceControlMenu.h"
#include "AmethystGitSourceControlState.h"
#include "Misc/Paths.h"
#include "Misc/QueuedThreadPool.h"
#include "Operations/AmethystGitSourceControlCommand.h"
#include "ISourceControlModule.h"
#include "AmethystGitSourceControlModule.h"
#include "AmethystGitSourceControlUtils.h"
#include "Repository/AmethystGitRepository.h"
#include "UI/SAmethystGitSourceControlSettings.h"
#include "Operations/AmethystGitSourceControlOperations.h"
#include "Misc/CoreDelegates.h"
#include "Provider/AmethystGitSourceControlChangelistState.h"
#include "Logging/MessageLog.h"
#include "ScopedSourceControlProgress.h"
#include "SourceControlHelpers.h"
#include "SourceControlOperations.h"
#include "AssetToolsModule.h"
#include "Misc/EngineVersionComparison.h"
#if UE_VERSION_OLDER_THAN(5, 9, 0)
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#endif
#include "Settings/EditorLoadingSavingSettings.h"
#include "UObject/ObjectRedirector.h"
#include "Async/Async.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/App.h"
#include "Misc/EngineVersion.h"
#include "Misc/MessageDialog.h"

#include "Runtime/Launch/Resources/Version.h"
#if ENGINE_MAJOR_VERSION == 5
#include "UObject/ObjectSaveContext.h"
#include "Repository/AmethystGitConflictStages.h"
#include "Misc/PackageName.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Widgets/Docking/SDockTab.h"
#endif

#include "UObject/Package.h"

#define LOCTEXT_NAMESPACE "AmethystGitSourceControl"

static FName ProviderName("AmethystGitSourceControl");

void FAmethystGitSourceControlProvider::Init(bool bForceConnection)
{
	if (IsEngineExitRequested())
	{
		return;
	}
	bClosing = false;
	if (!PreExitHandle.IsValid())
	{
		PreExitHandle = FCoreDelegates::OnEnginePreExit.AddRaw(this, &FAmethystGitSourceControlProvider::Close);
	}
	// Init() is called multiple times at startup: do not check git each time
	if (!bGitAvailable)
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("AmethystGitSourceControl"));
		if (Plugin.IsValid())
		{
			UE_LOG(LogSourceControl, Log, TEXT("Git plugin '%s'"), *(Plugin->GetDescriptor().VersionName));
		}

		CheckGitAvailability();
	}

#if ENGINE_MAJOR_VERSION == 5
	if (!SavedHandle.IsValid())
	{
		SavedHandle = UPackage::PackageSavedWithContextEvent.AddLambda(
			[this](const FString& Filename, UPackage* Package, FObjectPostSaveContext Context)
			{
				if (!IsInGameThread() || !Context.SaveSucceeded() || Context.IsCooking() || Context.IsProceduralSave() ||
					(Context.GetSaveFlags() & SAVE_FromAutosave) || CompleteMergeSave(Filename, Package))
				{
					return;
				}
				QueueSavedFile(Filename);
			});
	}
#endif
	if (!RenamedHandle.IsValid())
	{
#if UE_VERSION_OLDER_THAN(5, 9, 0)
		// AssetTools refreshes source control before moving packages. Capture that state
		// before cleanup can remove a staged addition from both Git and the cache.
		RegistryRenameHandle = IAssetRegistry::GetChecked().OnAssetRenamed().AddLambda(
			[this](const FAssetData& Asset, const FString& OldPath)
			{
				if (!IsInGameThread() || bClosing || IsEngineExitRequested() || !IsEnabled())
				{
					return;
				}
				if (RenameFrame != GFrameCounter)
				{
					RenameSources.Reset();
					RenameFrame = GFrameCounter;
				}
				FString File;
				const FString Extension =
					(Asset.PackageFlags & PKG_ContainsMap) ? FPackageName::GetMapPackageExtension() : FPackageName::GetAssetPackageExtension();
				if (FPackageName::TryConvertLongPackageNameToFilename(FPackageName::ObjectPathToPackageName(OldPath), File, Extension))
				{
					File = FPaths::ConvertRelativePathToFull(File);
					const auto* State = StateCache.Find(File);
					if (GetDefault<UEditorLoadingSavingSettings>()->bSCCAutoAddNewFiles || (State && (*State)->IsSourceControlled()))
					{
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION == 0
						RenameSources.Add(Asset.ToSoftObjectPath(), FSoftObjectPath(OldPath));
#else
						RenameSources.Add(Asset.GetSoftObjectPath(), FSoftObjectPath(OldPath));
#endif
					}
				}
			});
#else
		IAssetTools::Get().RegisterOnAssetPreRenameDelegate(
			ProviderName,
			FAssetPreRenameEvent::CreateLambda(
				[this](TConstArrayView<FAssetRenameData> Renames, TArrayView<bool>)
				{
					if (!IsInGameThread() || !IsEnabled() || bClosing || IsEngineExitRequested())
					{
						return true;
					}
					// A staged addition disappears from the index when AssetTools removes the old path.
					TArray<FString> Files;
					for (const FAssetRenameData& Rename : Renames)
					{
						UObject* Asset = Rename.Asset.Get();
						if (!Asset || Rename.bOnlyFixSoftReferences || !Rename.OldObjectPath.IsValid())
						{
							continue;
						}
						FString Source;
						const FString Extension =
							Asset->GetOutermost()->ContainsMap() ? FPackageName::GetMapPackageExtension() : FPackageName::GetAssetPackageExtension();
						if (FPackageName::TryConvertLongPackageNameToFilename(Rename.OldObjectPath.GetLongPackageName(), Source, Extension))
						{
							Files.Add(FPaths::ConvertRelativePathToFull(Source));
						}
					}
					RenameSources = AmethystGitSourceControlUtils::GetRenameSources(
						PathToGitBinary, PathToRepositoryRoot, Files, GetDefault<UEditorLoadingSavingSettings>()->bSCCAutoAddNewFiles);
					return true;
				}));
#endif
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION == 0
		RenamedHandle = FAssetToolsModule::GetModule().Get().OnAssetPostRename().AddLambda(
#else
		RenamedHandle = IAssetTools::Get().OnAssetPostRename().AddLambda(
#endif
			[this](const TArray<FAssetRenameData>& Renames)
			{
				if (!IsInGameThread() || !IsEnabled() || bClosing || IsEngineExitRequested())
				{
					return;
				}
				const auto Eligible = MoveTemp(RenameSources);
				const auto Op = ISourceControlOperation::Create<FAmethystGitStageRename>();
				for (const FAssetRenameData& Rename : Renames)
				{
					UObject* Asset = Rename.Asset.Get();
#if UE_VERSION_OLDER_THAN(5, 9, 0)
					// Older AssetTools may broadcast the original request with both object paths empty.
					if (!Asset)
					{
						Asset = Rename.NewObjectPath.ResolveObject();
					}
					if (!Asset || Rename.bOnlyFixSoftReferences || RenameFrame != GFrameCounter)
					{
						continue;
					}
					const FSoftObjectPath DestinationPath(Asset);
					const FSoftObjectPath* Captured = Eligible.Find(DestinationPath);
					if (!Captured || (Rename.NewObjectPath.IsValid() && Rename.NewObjectPath != DestinationPath) ||
						(Rename.OldObjectPath.IsValid() && Rename.OldObjectPath != *Captured))
					{
						continue;
					}
					const FSoftObjectPath& OldPath = *Captured;
#else
					const FSoftObjectPath& OldPath = Rename.OldObjectPath;
					if (!Asset || Rename.bOnlyFixSoftReferences || !OldPath.IsValid() || FSoftObjectPath(Asset) != Rename.NewObjectPath)
					{
						continue;
					}
#endif
					UPackage* Package = Asset->GetOutermost();
					if (Package->IsDirty() || Package->HasAnyFlags(RF_Transient) || !Asset->IsAsset())
					{
						continue;
					}
					const FString Extension = Package->ContainsMap() ? FPackageName::GetMapPackageExtension() : FPackageName::GetAssetPackageExtension();
					FString Source, Destination;
					if (!FPackageName::TryConvertLongPackageNameToFilename(OldPath.GetLongPackageName(), Source, Extension) ||
						!FPackageName::TryConvertLongPackageNameToFilename(Package->GetName(), Destination, Extension) || !FPaths::FileExists(Destination))
					{
						continue;
					}
					Source = FPaths::ConvertRelativePathToFull(Source);
#if !UE_VERSION_OLDER_THAN(5, 9, 0)
					if (!Eligible.Contains(Source))
					{
						continue;
					}
#endif
					// Only stage an old path when the saved redirector points to this particular destination.
					const auto* Redirector = FPaths::FileExists(Source) ? FindObject<UObjectRedirector>(nullptr, *OldPath.ToString()) : nullptr;
					const bool bStageRedirector = Redirector && Redirector->DestinationObject == Asset && !Redirector->GetOutermost()->IsDirty();
					Op->Moves.Add(FAmethystGitRename{ Source, FPaths::ConvertRelativePathToFull(Destination), bStageRedirector });
				}
				if (!Op->Moves.IsEmpty())
				{
					static_cast<ISourceControlProvider&>(*this).Execute(Op);
				}
			});
	}

	// bForceConnection: not used anymore
}

void FAmethystGitSourceControlProvider::CheckGitAvailability()
{
	FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
	PathToGitBinary = AmethystGitSourceControl.AccessSettings().GetBinaryPath();
	if (PathToGitBinary.IsEmpty())
	{
		// Try to find Git binary, and update settings accordingly
		PathToGitBinary = AmethystGitSourceControlUtils::FindGitBinaryPath();
		if (!PathToGitBinary.IsEmpty())
		{
			AmethystGitSourceControl.AccessSettings().SetBinaryPath(PathToGitBinary);
		}
	}

	if (!PathToGitBinary.IsEmpty())
	{
		UE_LOG(LogSourceControl, Log, TEXT("Using '%s'"), *PathToGitBinary);
		bGitAvailable = true;
		CheckRepositoryStatus();
	}
	else
	{
		bGitAvailable = false;
	}
}

void FAmethystGitSourceControlProvider::UpdateSettings()
{
	const FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
	bUsingGitLfsLocking = AmethystGitSourceControl.AccessSettings().IsUsingGitLfsLocking();
	LockUser = AmethystGitSourceControl.AccessSettings().GetLfsUserName();
	RefreshReconcileProject();
}

/** Scope native asset discovery to the active project without changing checkout semantics. */
void FAmethystGitSourceControlProvider::RefreshReconcileProject()
{
	// UE 5.4 and earlier only expose a project directory, so keep native asset discovery.
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 5
	if (bClosing || !IsAvailable() || !UsesLocalReadOnlyState())
	{
		if (ReconcileProject.IsValid())
		{
			ReconcileProject.Reset();
			if (ISourceControlModule* SourceControl = FModuleManager::GetModulePtr<ISourceControlModule>(TEXT("SourceControl")))
			{
				SourceControl->UnregisterCustomProjectsDelegate();
			}
		}
		return;
	}
	if (IsRunningCommandlet() || !FPaths::IsProjectFilePathSet() || ReconcileProject.IsValid())
	{
		return;
	}
	ISourceControlModule& SourceControl = ISourceControlModule::Get();
	if (&SourceControl.GetProvider() != this || !SourceControl.GetCustomProjects().IsEmpty())
	{
		return;
	}
	// Keep the trailing separator so UE continues using the default uncontrolled changelist file.
	const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()) / TEXT("");
	TArray<FString> Plugins;
	for (const TSharedRef<IPlugin>& Plugin : IPluginManager::Get().GetEnabledPluginsWithContent())
	{
		Plugins.Add(Plugin->GetContentDir());
	}
	const auto Project = MakeShared<FSourceControlProjectInfo>(Directory);
	Project->ContentDirectories = AmethystGitSourceControlUtils::GetProjectContentDirectories(Directory, Plugins);
	ReconcileProject = Project;
	SourceControl.RegisterCustomProjectsDelegate(
		FSourceControlCustomProjectsDelegate::CreateLambda(
			[Project]()
			{
				return TArray<FSourceControlProjectInfo>{ *Project };
			}));
#endif
}

void FAmethystGitSourceControlProvider::CheckRepositoryStatus()
{
	if (bClosing || Initialization.IsValid() || IsEngineExitRequested())
	{
		return;
	}
	if (!RevisionMenu.IsValid() && !IsRunningCommandlet())
	{
		RevisionMenu = MakeShared<FAmethystGitSourceControlMenu>();
		RevisionMenu->Register();
	}

	// Make sure our settings our up to date
	UpdateSettings();

	// Find the path to the root Git directory (if any, else uses the ProjectDir)
	const FString PathToProjectDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	PathToRepositoryRoot = PathToProjectDir;
	if (!AmethystGitSourceControlUtils::FindRootDirectory(PathToProjectDir, PathToGitRoot))
	{
		UE_LOG(LogSourceControl, Error, TEXT("Failed to find valid Git root directory."));
		bGitRepositoryFound = false;
		return;
	}
	PathToRepositoryRoot = PathToGitRoot;

	if (!AmethystGitSourceControlUtils::CheckGitAvailability(PathToGitBinary, &GitVersion))
	{
		UE_LOG(LogSourceControl, Error, TEXT("Failed to find valid Git executable."));
		bGitRepositoryFound = false;
		return;
	}

	auto InitFunc = [this]() -> TUniqueFunction<void()>
	{
		if (bClosing || IsEngineExitRequested())
		{
			return {};
		}

		// Get user name & email (of the repository, else from the global Git config)
		AmethystGitSourceControlUtils::GetUserConfig(PathToGitBinary, PathToRepositoryRoot, UserName, UserEmail);

		TMap<FString, FAmethystGitSourceControlState> States;
		auto ConditionalRepoInit = [this, &States]()
		{
			if (!AmethystGitSourceControlUtils::GetBranchName(PathToGitBinary, PathToRepositoryRoot, BranchName))
			{
				return false;
			}
			bool bHasRemote = false;
			TArray<FString> RemoteErrors;
			if (!AmethystGitSourceControlUtils::QueryRemotes(PathToGitBinary, PathToRepositoryRoot, bHasRemote, RemoteErrors))
			{
				for (const FString& Error : RemoteErrors)
				{
					UE_LOG(LogSourceControl, Error, TEXT("%s"), *Error);
				}
				return false;
			}
			bLocalOnly = !bHasRemote;
			RemoteBranchName.Reset();
			RemoteUrl.Reset();
			if (bHasRemote)
			{
				AmethystGitSourceControlUtils::GetRemoteBranchName(PathToGitBinary, PathToRepositoryRoot, RemoteBranchName);
				AmethystGitSourceControlUtils::GetRemoteUrl(PathToGitBinary, PathToRepositoryRoot, RemoteUrl);
				const TArray<FString> Files{ TEXT("*.uasset"), TEXT("*.umap") };
				TArray<FString> LockableErrorMessages;
				if (!AmethystGitSourceControlUtils::CheckLFSLockable(PathToGitBinary, PathToRepositoryRoot, Files, LockableErrorMessages))
				{
					bUsingGitLfsLocking = false;
					for (const auto& ErrorMessage : LockableErrorMessages)
					{
						UE_LOG(LogSourceControl, Error, TEXT("%s"), *ErrorMessage);
					}
				}
				else if (bUsingGitLfsLocking)
				{
					if (!AmethystGitSourceControlUtils::IsFileLFSLockable(".umap") || !AmethystGitSourceControlUtils::IsFileLFSLockable(".uasset"))
					{
						UE_LOG(
							LogSourceControl,
							Error,
							TEXT("Git LFS locking is disabled. Mark both *.uasset and *.umap as lockable in the repository root .gitattributes file."));
						bUsingGitLfsLocking = false;
					}
					else
					{
						UE_LOG(LogSourceControl, Log, TEXT("Git LFS Locking is enabled."));
					}
				}
			}
			const TArray<FString> ProjectDirs = AmethystGitSourceControlUtils::GetSourceControlledAssetPaths();

			TArray<FString> StatusErrorMessages;
			if (!AmethystGitSourceControlUtils::RunUpdateStatus(
					PathToGitBinary, PathToRepositoryRoot, UsesCheckout(), ProjectDirs, StatusErrorMessages, States))
			{
				return false;
			}
			return true;
		};
		if (ConditionalRepoInit())
		{
			return [States = MoveTemp(States), this]() mutable
			{
				TMap<const FString, FGitState> Results;
				if (AmethystGitSourceControlUtils::CollectNewStates(States, Results))
				{
					AmethystGitSourceControlUtils::UpdateCachedStates(Results);
				}
				NextFetchTime = FPlatformTime::Seconds() + 30.0;
				bGitRepositoryFound = true;
				RefreshReconcileProject();
			};
		}
		return [this]()
		{
			UE_LOG(LogSourceControl, Error, TEXT("Failed to update repo on initialization."));
			bGitRepositoryFound = false;
			RefreshReconcileProject();
		};
	};

	if (FApp::IsUnattended() || IsRunningCommandlet())
	{
		if (TUniqueFunction<void()> Complete = InitFunc())
		{
			Complete();
		}
	}
	else
	{
		StartInitialization(MoveTemp(InitFunc));
	}
}

void FAmethystGitSourceControlProvider::StartInitialization(TUniqueFunction<TUniqueFunction<void()>()> Discover)
{
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION < 4
	Initialization = Async(
		EAsyncExecution::ThreadPool,
		[Init = MoveTemp(Discover)]() mutable -> TSharedPtr<TUniqueFunction<void()>, ESPMode::ThreadSafe>
		{
			return MakeShared<TUniqueFunction<void()>, ESPMode::ThreadSafe>(Init());
		});
#else
	Initialization = Async(EAsyncExecution::ThreadPool, MoveTemp(Discover));
#endif
}

void FAmethystGitSourceControlProvider::SetLastErrors(const TArray<FText>& InErrors)
{
	FScopeLock Lock(&LastErrorsCriticalSection);
	LastErrors = InErrors;
}

TArray<FText> FAmethystGitSourceControlProvider::GetLastErrors() const
{
	FScopeLock Lock(&LastErrorsCriticalSection);
	TArray<FText> Result = LastErrors;
	return Result;
}

int32 FAmethystGitSourceControlProvider::GetNumLastErrors() const
{
	FScopeLock Lock(&LastErrorsCriticalSection);
	return LastErrors.Num();
}

bool FAmethystGitSourceControlProvider::QueueSavedFile(const FString& Filename)
{
	if (!IsInGameThread() || !IsGitAvailable() || IsEngineExitRequested() || Filename.IsEmpty())
	{
		return false;
	}

	const FString File = FPaths::ConvertRelativePathToFull(Filename);
	const auto* State = StateCache.Find(File);
	if (!State || (*State)->Changelist != FAmethystGitSourceControlChangelist::StagedChangelist)
	{
		return false;
	}

	if (!StagingPool)
	{
		StagingPool.Reset(FQueuedThreadPool::Allocate());
		if (!StagingPool || !StagingPool->Create(1, 512 * 1024, TPri_Normal, TEXT("AmethystGitStaging")))
		{
			StagingPool.Reset();
			UE_LOG(LogSourceControl, Error, TEXT("Could not start the Git staging thread."));
			return false;
		}
	}

	// Only immutable values cross the thread boundary. Never retain a package or cached state.
	PendingStaging.Add(
		File,
		AsyncPool(
			*StagingPool,
			[File, Binary = PathToGitBinary, Root = PathToRepositoryRoot]()
			{
				TArray<FString> Files{ File };
				FString Repository;
				TArray<FString> Diagnostics;
				if (!AmethystGitSourceControlUtils::PrepareRepositoryFiles(Files, Binary, Root, false, Repository, Diagnostics))
				{
					UE_LOG(LogSourceControl, Warning, TEXT("Skipping automatic staging: %s"), *FString::Join(Diagnostics, TEXT("\n")));
					return false;
				}
				if (Files.IsEmpty())
				{
					return true;
				}
				TArray<FString> Results, Errors;
				if (!AmethystGitSourceControlUtils::RunCommand(TEXT("add"), Binary, Repository, { TEXT("--") }, Files, Results, Errors))
				{
					UE_LOG(LogSourceControl, Error, TEXT("Failed to stage saved file '%s': %s"), *File, *FString::Join(Errors, TEXT("\n")));
					return false;
				}
				return true;
			})
			.Share());
	return true;
}

void FAmethystGitSourceControlProvider::Close()
{
	if (bClosing.Exchange(true))
	{
		return;
	}
	FCoreDelegates::OnEnginePreExit.Remove(PreExitHandle);
	PreExitHandle.Reset();
	RefreshReconcileProject();
#if ENGINE_MAJOR_VERSION == 5
	UPackage::PackageSavedWithContextEvent.Remove(SavedHandle);
	SavedHandle.Reset();
	PendingMergeSave.Reset();
#endif
	if (RenamedHandle.IsValid())
	{
		if (auto* Tools = FModuleManager::GetModulePtr<FAssetToolsModule>(TEXT("AssetTools")))
		{
#if !UE_VERSION_OLDER_THAN(5, 9, 0)
			Tools->Get().UnregisterOnAssetPreRenameDelegate(ProviderName);
#endif
			Tools->Get().OnAssetPostRename().Remove(RenamedHandle);
		}
	}
#if UE_VERSION_OLDER_THAN(5, 9, 0)
	if (IAssetRegistry* Registry = IAssetRegistry::Get())
	{
		Registry->OnAssetRenamed().Remove(RegistryRenameHandle);
	}
	RegistryRenameHandle.Reset();
#endif
	RenamedHandle.Reset();
	RenameSources.Reset();

	if (Initialization.IsValid())
	{
		Initialization.Wait();
		Initialization.Reset();
	}

	// Drain accepted saves before destroying the pool or unloading plugin code.
	if (StagingPool)
	{
		for (const auto& Save : PendingStaging)
		{
			Save.Value.Wait();
		}
		PendingStaging.Reset();
		StagingPool->Destroy();
		StagingPool.Reset();
	}

	// Pull can wait for package work on this thread. Service only our own requests
	// while the workers finish, without dispatching editor callbacks during teardown.
	for (FAmethystGitSourceControlCommand* Command : CommandQueue)
	{
		Command->Cancel();
		if (GThreadPool && GThreadPool->RetractQueuedWork(Command))
		{
			Command->Abandon();
		}
		while (!Command->bExecuteProcessed.Load())
		{
			ProcessPackageTasks();
			FPlatformProcess::Sleep(0.001f);
		}
		if (Command->bAutoDelete)
		{
			delete Command;
		}
	}
	CommandQueue.Reset();
	ProcessPackageTasks();
	NextFetchTime = 0.0;
	// clear the cache
	StateCache.Empty();
	ChangelistsStateCache.Empty();
	// Remove all extensions to the "Revision Control" menu in the Editor Toolbar
	if (RevisionMenu.IsValid())
	{
		RevisionMenu->Unregister();
		RevisionMenu.Reset();
	}

	bGitAvailable = false;
	bGitRepositoryFound = false;
	bLocalOnly = false;
	UserName.Empty();
	UserEmail.Empty();
}

TSharedRef<FAmethystGitSourceControlState, ESPMode::ThreadSafe> FAmethystGitSourceControlProvider::GetStateInternal(const FString& Filename)
{
	if (const auto* Cached = StateCache.Find(Filename))
	{
		return *Cached;
	}
	// Callers match states by input index. Preserve that slot without retaining engine or virtual packages.
	auto State = MakeShared<FAmethystGitSourceControlState, ESPMode::ThreadSafe>(Filename);
	if (PathToRepositoryRoot.IsEmpty() || FPaths::IsUnderDirectory(Filename, PathToRepositoryRoot))
	{
		StateCache.Add(Filename, State);
	}
	return State;
}

#if ENGINE_MAJOR_VERSION == 5
TSharedRef<FAmethystGitSourceControlChangelistState, ESPMode::ThreadSafe> FAmethystGitSourceControlProvider::GetStateInternal(
	const FAmethystGitSourceControlChangelist& InChangelist)
{
	TSharedRef<FAmethystGitSourceControlChangelistState, ESPMode::ThreadSafe>* State = ChangelistsStateCache.Find(InChangelist);
	if (State != NULL)
	{
		// found cached item
		return (*State);
	}
	else
	{
		// cache an unknown state for this item
		TSharedRef<FAmethystGitSourceControlChangelistState, ESPMode::ThreadSafe> NewState = MakeShared<FAmethystGitSourceControlChangelistState>(InChangelist);
		ChangelistsStateCache.Add(InChangelist, NewState);
		return NewState;
	}
}
#endif

FText FAmethystGitSourceControlProvider::GetStatusText() const
{
	FFormatNamedArguments Args;
	Args.Add(TEXT("IsAvailable"), (IsEnabled() && IsAvailable()) ? LOCTEXT("Yes", "Yes") : LOCTEXT("No", "No"));
	Args.Add(TEXT("RepositoryName"), FText::FromString(PathToRepositoryRoot));
	Args.Add(TEXT("RemoteUrl"), IsLocalOnly() ? LOCTEXT("LocalOnly", "Local only") : FText::FromString(RemoteUrl));
	Args.Add(TEXT("UserName"), FText::FromString(UserName));
	Args.Add(TEXT("UserEmail"), FText::FromString(UserEmail));
	Args.Add(TEXT("BranchName"), FText::FromString(BranchName));
	Args.Add(TEXT("CommitId"), FText::FromString(CommitId.Left(8)));
	Args.Add(TEXT("CommitSummary"), FText::FromString(CommitSummary));

	FText FormattedError;
	const TArray<FText>& RecentErrors = GetLastErrors();
	if (RecentErrors.Num() > 0)
	{
		FFormatNamedArguments ErrorArgs;
		ErrorArgs.Add(TEXT("ErrorText"), RecentErrors[0]);

		FormattedError = FText::Format(LOCTEXT("GitErrorStatusText", "Error: {ErrorText}\n\n"), ErrorArgs);
	}

	Args.Add(TEXT("ErrorText"), FormattedError);

	return FText::Format(
		NSLOCTEXT(
			"GitStatusText",
			"{ErrorText}Enabled: {IsAvailable}",
			"Local repository: {RepositoryName}\nRemote: {RemoteUrl}\nUser: {UserName}\nE-mail: {UserEmail}\n[{BranchName} {CommitId}] {CommitSummary}"),
		Args);
}

/** Quick check if revision control is enabled */
bool FAmethystGitSourceControlProvider::IsEnabled() const
{
	return bGitRepositoryFound;
}

/** Quick check if revision control is available for use (useful for server-based providers) */
bool FAmethystGitSourceControlProvider::IsAvailable() const
{
	return bGitRepositoryFound;
}

const FName& FAmethystGitSourceControlProvider::GetName(void) const
{
	return ProviderName;
}

ECommandResult::Type FAmethystGitSourceControlProvider::GetState(
	const TArray<FString>& InFiles, TArray<TSharedRef<ISourceControlState, ESPMode::ThreadSafe>>& OutState, EStateCacheUsage::Type InStateCacheUsage)
{
	if (!IsEnabled())
	{
		return ECommandResult::Failed;
	}

	if (InStateCacheUsage == EStateCacheUsage::ForceUpdate)
	{
		TArray<FString> ForceUpdate;
		for (FString Path : InFiles)
		{
			// Remove the path from the cache, so it's not ignored the next time we force check.
			// If the file isn't in the cache, force update it now.
			if (!RemoveFileFromIgnoreForceCache(Path))
			{
				ForceUpdate.Add(Path);
			}
		}
		if (ForceUpdate.Num() > 0)
		{
			Execute(ISourceControlOperation::Create<FUpdateStatus>(), ForceUpdate);
		}
	}

	const TArray<FString>& AbsoluteFiles = SourceControlHelpers::AbsoluteFilenames(InFiles);

	for (TArray<FString>::TConstIterator It(AbsoluteFiles); It; It++)
	{
		OutState.Add(GetStateInternal(*It));
	}

	return ECommandResult::Succeeded;
}

#if ENGINE_MAJOR_VERSION >= 5
ECommandResult::Type FAmethystGitSourceControlProvider::GetState(
	const TArray<FSourceControlChangelistRef>& InChangelists, TArray<FSourceControlChangelistStateRef>& OutState, EStateCacheUsage::Type InStateCacheUsage)
{
	if (!IsEnabled())
	{
		return ECommandResult::Failed;
	}

	for (FSourceControlChangelistRef Changelist : InChangelists)
	{
		FAmethystGitSourceControlChangelistRef GitChangelist = StaticCastSharedRef<FAmethystGitSourceControlChangelist>(Changelist);
		OutState.Add(GetStateInternal(GitChangelist.Get()));
	}
	return ECommandResult::Succeeded;
}
#endif

TArray<FSourceControlStateRef> FAmethystGitSourceControlProvider::GetCachedStateByPredicate(TFunctionRef<bool(const FSourceControlStateRef&)> Predicate) const
{
	TArray<FSourceControlStateRef> Result;
	for (const auto& CacheItem : StateCache)
	{
		const FSourceControlStateRef& State = CacheItem.Value;
		if (Predicate(State))
		{
			Result.Add(State);
		}
	}
	return Result;
}

bool FAmethystGitSourceControlProvider::RemoveFileFromCache(const FString& Filename)
{
	return StateCache.Remove(Filename) > 0;
}

bool FAmethystGitSourceControlProvider::AddFileToIgnoreForceCache(const FString& Filename)
{
	return IgnoreForceCache.Add(Filename) > 0;
}

bool FAmethystGitSourceControlProvider::RemoveFileFromIgnoreForceCache(const FString& Filename)
{
	return IgnoreForceCache.Remove(Filename) > 0;
}

/** Get files in cache */
TArray<FString> FAmethystGitSourceControlProvider::GetFilesInCache()
{
	TArray<FString> Files;
	for (const auto& State : StateCache)
	{
		Files.Add(State.Key);
	}
	return Files;
}

FDelegateHandle FAmethystGitSourceControlProvider::RegisterSourceControlStateChanged_Handle(
	const FSourceControlStateChanged::FDelegate& SourceControlStateChanged)
{
	return OnSourceControlStateChanged.Add(SourceControlStateChanged);
}

void FAmethystGitSourceControlProvider::UnregisterSourceControlStateChanged_Handle(FDelegateHandle Handle)
{
	OnSourceControlStateChanged.Remove(Handle);
}

#if ENGINE_MAJOR_VERSION < 5
ECommandResult::Type FAmethystGitSourceControlProvider::Execute(
	const FSourceControlOperationRef& InOperation,
	const TArray<FString>& InFiles,
	EConcurrency::Type InConcurrency,
	const FSourceControlOperationComplete& InOperationCompleteDelegate)
#else
ECommandResult::Type FAmethystGitSourceControlProvider::Execute(
	const FSourceControlOperationRef& InOperation,
	FSourceControlChangelistPtr InChangelist,
	const TArray<FString>& InFiles,
	EConcurrency::Type InConcurrency,
	const FSourceControlOperationComplete& InOperationCompleteDelegate)
#endif
{
	if (bClosing || IsEngineExitRequested() ||
		(!IsEnabled() && InOperation->GetName() != "Connect")) // Only Connect operation allowed while not Enabled (Repository found)
	{
		InOperationCompleteDelegate.ExecuteIfBound(InOperation, ECommandResult::Failed);
		return ECommandResult::Failed;
	}

	TArray<FString> AbsoluteFiles = SourceControlHelpers::AbsoluteFilenames(InFiles);
	// Browsing assets can include /Temp/, /Memory/ and installed engine content.
	// Only status may drop unrelated paths. An explicit selection must never expand to a full refresh.
	if (InOperation->GetName() == "UpdateStatus" && !AbsoluteFiles.IsEmpty())
	{
		AbsoluteFiles.RemoveAll(
			[this](const FString& File)
			{
				return !FPaths::IsUnderDirectory(File, PathToRepositoryRoot);
			});
		if (AbsoluteFiles.IsEmpty())
		{
			InOperationCompleteDelegate.ExecuteIfBound(InOperation, ECommandResult::Succeeded);
			return ECommandResult::Succeeded;
		}
	}

	// Snapshot the selected list before dispatch. An empty list must never expand to the repository.
	if (InOperation->GetName() == "RevertUnchanged" && InFiles.IsEmpty() && InChangelist.IsValid())
	{
		const auto List = StaticCastSharedPtr<FAmethystGitSourceControlChangelist>(InChangelist);
		for (const auto& State : GetStateInternal(*List)->Files)
		{
			AbsoluteFiles.Add(State->GetFilename());
		}
	}

	// Query to see if we allow this operation
	TSharedPtr<IAmethystGitSourceControlWorker, ESPMode::ThreadSafe> Worker = CreateWorker(InOperation->GetName());
	if (!Worker.IsValid())
	{
		// this operation is unsupported by this revision control provider
		FFormatNamedArguments Arguments;
		Arguments.Add(TEXT("OperationName"), FText::FromName(InOperation->GetName()));
		Arguments.Add(TEXT("ProviderName"), FText::FromName(GetName()));
		FText Message(
			FText::Format(
				LOCTEXT("UnsupportedOperation", "Operation '{OperationName}' not supported by revision control provider '{ProviderName}'"), Arguments));

		FTSMessageLog("SourceControl").Error(Message);
		InOperation->AddErrorMessge(Message);

		InOperationCompleteDelegate.ExecuteIfBound(InOperation, ECommandResult::Failed);
		return ECommandResult::Failed;
	}

	FAmethystGitSourceControlCommand* Command = new FAmethystGitSourceControlCommand(InOperation, Worker.ToSharedRef());
	const bool bHadExplicitFiles = AbsoluteFiles.Num() > 0;
	Command->bPrepareFiles = InConcurrency == EConcurrency::Asynchronous || Command->CanCancel();
	if (!Command->bPrepareFiles && !Command->PrepareFiles(AbsoluteFiles))
	{
		Command->OperationCompleteDelegate = InOperationCompleteDelegate;
		Command->bCommandSuccessful = false;
		const ECommandResult::Type Result = Command->ReturnResults();
		delete Command;
		return Result;
	}
	if (bHadExplicitFiles && AbsoluteFiles.Num() == 0)
	{
		delete Command;
		InOperationCompleteDelegate.ExecuteIfBound(InOperation, ECommandResult::Succeeded);
		return ECommandResult::Succeeded;
	}

#if ENGINE_MAJOR_VERSION == 5
	if (InOperation->GetName() == "Resolve" && InConcurrency == EConcurrency::Synchronous && IsInGameThread() && !bCompletingMergeSave &&
		AbsoluteFiles.Num() == 1)
	{
		if (const auto Result = TryDeferMergeResolve(AbsoluteFiles[0], Command->PathToRepositoryRoot))
		{
			delete Command;
			InOperationCompleteDelegate.ExecuteIfBound(InOperation, Result.GetValue());
			return Result.GetValue();
		}
	}
#endif
	Command->Files = MoveTemp(AbsoluteFiles);
	Command->OperationCompleteDelegate = InOperationCompleteDelegate;

#if ENGINE_MAJOR_VERSION == 5
	TSharedPtr<FAmethystGitSourceControlChangelist, ESPMode::ThreadSafe> ChangelistPtr = StaticCastSharedPtr<FAmethystGitSourceControlChangelist>(InChangelist);
	Command->Changelist = ChangelistPtr ? ChangelistPtr.ToSharedRef().Get() : FAmethystGitSourceControlChangelist();
#endif

	// fire off operation
	if (InConcurrency == EConcurrency::Synchronous)
	{
		Command->bAutoDelete = false;

#if UE_BUILD_DEBUG
		UE_LOG(LogSourceControl, Log, TEXT("ExecuteSynchronousCommand(%s)"), *InOperation->GetName().ToString());
#endif
		// A stale merge request is a local index mismatch. The worker reports the
		// actual failure when requested, so skip the generic connection dialog.
		const bool bSuppressResponse = InOperation->GetName() == "DownloadFile";
		return ExecuteSynchronousCommand(*Command, InOperation->GetInProgressString(), bSuppressResponse);
	}
	else
	{
		Command->bAutoDelete = true;

#if UE_BUILD_DEBUG
		UE_LOG(LogSourceControl, Log, TEXT("IssueAsynchronousCommand(%s)"), *InOperation->GetName().ToString());
#endif
		return IssueCommand(*Command);
	}
}

bool FAmethystGitSourceControlProvider::CanCancelOperation(const FSourceControlOperationRef& InOperation) const
{
	return CommandQueue.ContainsByPredicate(
		[&InOperation](const FAmethystGitSourceControlCommand* Command)
		{
			return Command->Operation == InOperation && Command->CanCancel();
		});
}

void FAmethystGitSourceControlProvider::CancelOperation(const FSourceControlOperationRef& InOperation)
{
	for (FAmethystGitSourceControlCommand* Command : CommandQueue)
	{
		if (Command->Operation == InOperation && Command->CanCancel())
		{
			Command->Cancel();
			if (GThreadPool && GThreadPool->RetractQueuedWork(Command))
			{
				Command->Abandon();
			}
			return;
		}
	}
}

bool FAmethystGitSourceControlProvider::UsesLocalReadOnlyState() const
{
	return !IsLocalOnly() && bUsingGitLfsLocking; // Git LFS Lock uses read-only state
}

bool FAmethystGitSourceControlProvider::UsesChangelists() const
{
	return true;
}

bool FAmethystGitSourceControlProvider::UsesCheckout() const
{
	return !IsLocalOnly() && bUsingGitLfsLocking; // Git LFS Lock uses read-only state
}

#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 1
bool FAmethystGitSourceControlProvider::UsesFileRevisions() const
{
	return true;
}

#if ENGINE_MINOR_VERSION >= 8
TOptional<bool> FAmethystGitSourceControlProvider::HasChangesToSync() const
{
	return TOptional<bool>();
}

TOptional<bool> FAmethystGitSourceControlProvider::HasChangesToCheckIn() const
{
	return TOptional<bool>();
}
#else
TOptional<bool> FAmethystGitSourceControlProvider::IsAtLatestRevision() const
{
	return TOptional<bool>();
}

TOptional<int> FAmethystGitSourceControlProvider::GetNumLocalChanges() const
{
	return TOptional<int>();
}
#endif
#endif

#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 2
bool FAmethystGitSourceControlProvider::AllowsDiffAgainstDepot() const
{
	return true;
}

bool FAmethystGitSourceControlProvider::UsesUncontrolledChangelists() const
{
	return true;
}

bool FAmethystGitSourceControlProvider::UsesSnapshots() const
{
	return false;
}
#endif

#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 8
bool FAmethystGitSourceControlProvider::UsesSoftRevertOnDelete() const
{
	return false;
}
#endif

#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 3
bool FAmethystGitSourceControlProvider::CanExecuteOperation(const FSourceControlOperationRef& InOperation) const
{
	return WorkersMap.Find(InOperation->GetName()) != nullptr;
}

TMap<ISourceControlProvider::EStatus, FString> FAmethystGitSourceControlProvider::GetStatus() const
{
	TMap<EStatus, FString> Result;
	Result.Add(EStatus::Enabled, IsEnabled() ? TEXT("Yes") : TEXT("No"));
	Result.Add(EStatus::Connected, (IsEnabled() && IsAvailable()) ? TEXT("Yes") : TEXT("No"));
	Result.Add(EStatus::User, UserName);
	Result.Add(EStatus::Repository, PathToRepositoryRoot);
	Result.Add(EStatus::Remote, RemoteUrl);
	Result.Add(EStatus::Branch, BranchName);
	Result.Add(EStatus::Email, UserEmail);
	return Result;
}
#endif

TSharedPtr<IAmethystGitSourceControlWorker, ESPMode::ThreadSafe> FAmethystGitSourceControlProvider::CreateWorker(const FName& InOperationName) const
{
	const FGetAmethystGitSourceControlWorker* Operation = WorkersMap.Find(InOperationName);
	if (Operation != nullptr)
	{
		return Operation->Execute();
	}

	return nullptr;
}

void FAmethystGitSourceControlProvider::RegisterWorker(const FName& InName, const FGetAmethystGitSourceControlWorker& InDelegate)
{
	WorkersMap.Add(InName, InDelegate);
}

void FAmethystGitSourceControlProvider::OutputCommandMessages(const FAmethystGitSourceControlCommand& InCommand) const
{
	FTSMessageLog SourceControlLog("SourceControl");

	for (int32 ErrorIndex = 0; ErrorIndex < InCommand.ResultInfo.ErrorMessages.Num(); ++ErrorIndex)
	{
		SourceControlLog.Error(FText::FromString(InCommand.ResultInfo.ErrorMessages[ErrorIndex]));
	}

	for (int32 InfoIndex = 0; InfoIndex < InCommand.ResultInfo.InfoMessages.Num(); ++InfoIndex)
	{
		SourceControlLog.Info(FText::FromString(InCommand.ResultInfo.InfoMessages[InfoIndex]));
	}
}

void FAmethystGitSourceControlProvider::UpdateRepositoryStatus(const class FAmethystGitSourceControlCommand& InCommand)
{
	// For all operations running UpdateStatus, get Commit information:
	if (!InCommand.CommitId.IsEmpty())
	{
		CommitId = InCommand.CommitId;
		CommitSummary = InCommand.CommitSummary;
	}
}

void FAmethystGitSourceControlProvider::PublishChangelists(TUniqueFunction<void()> Apply)
{
	if (auto* Query = FAmethystGitSourceControlCommand::GetActiveQuery())
	{
		Query->ChangelistSnapshot = MoveTemp(Apply);
		return;
	}
	if (IsInGameThread())
	{
		Apply();
	}
	else
	{
		PackageTasks.Enqueue(
			[this, Apply = MoveTemp(Apply)]()
			{
				if (!bClosing)
				{
					Apply();
				}
			});
	}
}

void FAmethystGitSourceControlProvider::RunPackageTask(TUniqueFunction<void()> Task)
{
	if (IsInGameThread())
	{
		Task();
		return;
	}
	TPromise<void> Done;
	TFuture<void> Finished = Done.GetFuture();
	PackageTasks.Enqueue(
		[Work = MoveTemp(Task), Signal = MoveTemp(Done)]() mutable
		{
			Work();
			Signal.SetValue();
		});
	Finished.Wait();
}

void FAmethystGitSourceControlProvider::ProcessPackageTasks()
{
	check(IsInGameThread());
	TUniqueFunction<void()> Task;
	while (PackageTasks.Dequeue(Task))
	{
		Task();
	}
}

bool FAmethystGitSourceControlProvider::CanAutoFetch(double Now, bool bCommandlet, bool bUnattended) const
{
	return !bClosing && !bCommandlet && !bUnattended && !IsEngineExitRequested() && bGitRepositoryFound && !IsLocalOnly() && NextFetchTime > 0.0 &&
		Now >= NextFetchTime && CommandQueue.IsEmpty() && !Initialization.IsValid();
}

#if ENGINE_MAJOR_VERSION == 5
TOptional<ECommandResult::Type> FAmethystGitSourceControlProvider::TryDeferMergeResolve(const FString& File, const FString& Root)
{
	// SBlueprintMerge requests Resolve before PromptForCheckoutAndSave. Staging
	// here would resolve the index to the old working copy, even if saving fails.
	if (!FSlateApplication::IsInitialized() || !GetStateInternal(File)->IsConflicted())
	{
		return {};
	}
	const auto Tab = FGlobalTabmanager::Get()->FindExistingLiveTab(FTabId("MergeTool"));
	FString PackageName;
	if (!Tab || Tab != FGlobalTabmanager::Get()->GetActiveTab() || Tab->GetContent()->GetType() != FName("SBlueprintMerge") ||
		!FPackageName::TryConvertFilenameToLongPackageName(File, PackageName))
	{
		return {};
	}
	UPackage* Package = FindPackage(nullptr, *PackageName);
	const UObject* Asset = Package ? Package->FindAssetInPackage() : nullptr;
	const UClass* BlueprintClass = FindObject<UClass>(nullptr, TEXT("/Script/Engine.Blueprint"));
	if (!Asset || !BlueprintClass || !Asset->IsA(BlueprintClass))
	{
		return {};
	}

	PendingMergeSave.Reset();
	auto Pending = MakeShared<FGitPendingMergeSave>();
	Pending->File = File;
	Pending->Root = Root;
	Pending->Package = Package;
	Pending->Frame = GFrameCounter;
	if (!AmethystGitSourceControlUtils::ReadConflictStages(GetGitBinaryPath(), Root, File, Pending->Stages))
	{
		UE_LOG(LogSourceControl, Error, TEXT("Cannot verify the Git conflict for '%s'. Leaving the index untouched."), *File);
		return ECommandResult::Failed;
	}
	PendingMergeSave = MoveTemp(Pending);
	return ECommandResult::Succeeded;
}

bool FAmethystGitSourceControlProvider::CompleteMergeSave(const FString& Filename, UPackage* Package)
{
	if (!PendingMergeSave || !PendingMergeSave->Matches(Filename, Package, GFrameCounter))
	{
		return false;
	}

	// Consume before invoking the regular worker. Never stage a newer conflict
	// or an unrelated edit after cancellation, provider shutdown or a failed save.
	const auto Pending = MoveTemp(PendingMergeSave);
	AmethystGitSourceControlUtils::FAmethystGitConflictStages Current;
	if (!AmethystGitSourceControlUtils::ReadConflictStages(GetGitBinaryPath(), Pending->Root, Pending->File, Current) || !Pending->IsUnchanged(Current))
	{
		UE_LOG(LogSourceControl, Error, TEXT("Git conflict changed while saving '%s'. Review the index before resolving."), *Filename);
		return true;
	}

	TGuardValue<bool> Completing(bCompletingMergeSave, true);
	ISourceControlProvider& Provider = *this;
	if (Provider.Execute(ISourceControlOperation::Create<FResolve>(), Pending->File, EConcurrency::Synchronous) != ECommandResult::Succeeded)
	{
		UE_LOG(LogSourceControl, Error, TEXT("Could not stage merged Blueprint '%s'. Check the Git index."), *Filename);
	}
	return true;
}
#endif

void FAmethystGitSourceControlProvider::Tick()
{
#if ENGINE_MAJOR_VERSION == 5
	if (PendingMergeSave && PendingMergeSave->Frame != GFrameCounter)
	{
		PendingMergeSave.Reset();
	}
#endif
	if (bClosing)
	{
		return;
	}
	ProcessPackageTasks();
	if (Initialization.IsValid() && Initialization.IsReady())
	{
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION < 4
		TUniqueFunction<void()> Complete = MoveTemp(*Initialization.Get());
		Initialization.Reset();
#else
		TUniqueFunction<void()> Complete = Initialization.Consume();
#endif
		if (Complete && !IsEngineExitRequested())
		{
			Complete();
		}
	}

	// Use the provider's game-thread tick instead of a dedicated polling thread.
	// The fetch itself stays asynchronous. Never overlap it with another command.
	const double Now = FPlatformTime::Seconds();
	if (CanAutoFetch(Now, IsRunningCommandlet(), FApp::IsUnattended()))
	{
		NextFetchTime = Now + 30.0;
		TSharedRef<FAmethystGitFetch, ESPMode::ThreadSafe> Fetch = ISourceControlOperation::Create<FAmethystGitFetch>();
		Fetch->bUpdateStatus = true;
		Execute(Fetch, FSourceControlChangelistPtr(), FAmethystGitSourceControlModule::GetEmptyStringArray(), EConcurrency::Asynchronous);
	}

#if ENGINE_MAJOR_VERSION < 5
	bool bStatesUpdated = false;
#else
	bool bStatesUpdated = TicksUntilNextForcedUpdate == 1;
	if (TicksUntilNextForcedUpdate > 0)
	{
		--TicksUntilNextForcedUpdate;
	}
#endif

	for (int32 CommandIndex = 0; CommandIndex < CommandQueue.Num(); ++CommandIndex)
	{
		FAmethystGitSourceControlCommand& Command = *CommandQueue[CommandIndex];

		if (Command.bExecuteProcessed.Load())
		{
			CommandQueue.RemoveAt(CommandIndex);
			// Apply snapshots queued after the start of this tick before notifying listeners.
			ProcessPackageTasks();

			if (!Command.IsCanceled())
			{
				if (Command.ChangelistSnapshot)
				{
					Command.ChangelistSnapshot();
				}
				if (Command.bWorkerExecuted)
				{
					UpdateRepositoryStatus(Command);
					bStatesUpdated |= Command.Worker->UpdateStates();
				}
				OutputCommandMessages(Command);
			}
			// Dispatch exactly once, after the worker has stopped touching its results.
			Command.ReturnResults();

			// commands that are left in the array during a tick need to be deleted
			if (Command.bAutoDelete)
			{
				// Only delete commands that are not running 'synchronously'
				delete &Command;
			}

			// only do one command per tick loop, as we dont want concurrent modification
			// of the command queue (which can happen in the completion delegate)
			break;
		}
	}

	if (bStatesUpdated)
	{
		OnSourceControlStateChanged.Broadcast();
	}
}

TArray<TSharedRef<ISourceControlLabel>> FAmethystGitSourceControlProvider::GetLabels(const FString& InMatchingSpec) const
{
	TArray<TSharedRef<ISourceControlLabel>> Tags;

	// NOTE list labels. Called by CrashDebugHelper() (to remote debug Engine crash)
	//					 and by SourceControlHelpers::AnnotateFile() (to add source file to report)
	// Reserved for internal use by Epic Games with Perforce only
	return Tags;
}

#if ENGINE_MAJOR_VERSION >= 5
TArray<FSourceControlChangelistRef> FAmethystGitSourceControlProvider::GetChangelists(EStateCacheUsage::Type InStateCacheUsage)
{
	if (!IsEnabled())
	{
		return TArray<FSourceControlChangelistRef>();
	}

	TArray<FSourceControlChangelistRef> Changelists;
	Algo::Transform(
		ChangelistsStateCache,
		Changelists,
		[](const auto& Pair)
		{
			return MakeShared<FAmethystGitSourceControlChangelist, ESPMode::ThreadSafe>(Pair.Key);
		});
	return Changelists;
}
#endif

#if SOURCE_CONTROL_WITH_SLATE
TSharedRef<class SWidget> FAmethystGitSourceControlProvider::MakeSettingsWidget() const
{
	return SNew(SAmethystGitSourceControlSettings);
}
#endif

ECommandResult::Type FAmethystGitSourceControlProvider::ExecuteSynchronousCommand(
	FAmethystGitSourceControlCommand& InCommand, const FText& Task, bool bSuppressResponseMsg)
{
	ECommandResult::Type Result = ECommandResult::Failed;

	FText TaskText = Task;
	// Display the progress dialog
	if (bSuppressResponseMsg)
	{
		TaskText = FText::GetEmpty();
	}

	int i = 0;

	// Display the progress dialog if a string was provided
	{
		// Keep operation references only. Tick can delete completed commands.
		TArray<FSourceControlOperationRef> Checkouts;
		if (IsInGameThread() && InCommand.Operation->GetName() == "UpdateStatus" && !InCommand.Files.IsEmpty())
		{
			for (const FAmethystGitSourceControlCommand* Pending : CommandQueue)
			{
				if (Pending->OverlapsStatus(InCommand))
				{
					Checkouts.Add(Pending->Operation);
				}
			}
		}
		const auto CancelRequested = MakeShared<bool>(false);
		FSimpleDelegate OnCancel;
		if (InCommand.CanCancel())
		{
			OnCancel = FSimpleDelegate::CreateLambda(
				[this, Operation = InCommand.Operation, CancelRequested]()
				{
					*CancelRequested = true;
					CancelOperation(Operation);
				});
		}
		FScopedSourceControlProgress Progress(TaskText, OnCancel);

		// Publish matching checkout results before the save-time query reads the lock cache.
		// On timeout or lock failure, let normal status determine whether the file is editable.
		if (!Checkouts.IsEmpty())
		{
			constexpr double CheckoutWaitSeconds = 10.0;
			const double Deadline = FPlatformTime::Seconds() + CheckoutWaitSeconds;
			while (!bClosing && !IsEngineExitRequested() && !*CancelRequested &&
				   CommandQueue.ContainsByPredicate(
					   [&Checkouts](const FAmethystGitSourceControlCommand* Pending)
					   {
						   return Checkouts.Contains(Pending->Operation);
					   }))
			{
				if (FPlatformTime::Seconds() >= Deadline)
				{
					UE_LOG(LogSourceControl, Warning, TEXT("Checkout still pending. Refreshing the current file state."));
					break;
				}
				Tick();
				Progress.Tick();
				FPlatformProcess::Sleep(0.01f);
			}
		}
		if (!Checkouts.IsEmpty() && (bClosing || IsEngineExitRequested() || *CancelRequested))
		{
			InCommand.Cancel();
			InCommand.ReturnResults();
		}
		else
		{
			IssueCommand(InCommand);
		}

		// ... then wait for its completion (thus making it synchronous)
		while (CommandQueue.Contains(&InCommand))
		{
			// Tick the command queue and update progress.
			Tick();

			if (i >= 20)
			{
				Progress.Tick();
				i = 0;
			}
			i++;

			// Sleep for a bit so we don't busy-wait so much.
			FPlatformProcess::Sleep(0.01f);
		}

		if (InCommand.IsCanceled())
		{
			Result = ECommandResult::Cancelled;
		}
		else if (InCommand.bCommandSuccessful)
		{
			Result = ECommandResult::Succeeded;
		}
		else if (!bSuppressResponseMsg)
		{
			FMessageDialog::Open(
				EAppMsgType::Ok,
				LOCTEXT(
					"Git_ServerUnresponsive", "Git command failed. Please check your connection and try again, or check the output log for more information."));
			UE_LOG(LogSourceControl, Error, TEXT("Command '%s' Failed!"), *InCommand.Operation->GetName().ToString());
		}
	}

	// Delete the command now if not marked as auto-delete
	if (!InCommand.bAutoDelete)
	{
		delete &InCommand;
	}

	return Result;
}

ECommandResult::Type FAmethystGitSourceControlProvider::IssueCommand(FAmethystGitSourceControlCommand& InCommand, const bool bSynchronous)
{
	// Snapshot outstanding writes. A later success for another path must not mask a failure.
	const bool bSubmitting = InCommand.Operation->GetName() == "CheckIn";
	for (auto It = PendingStaging.CreateIterator(); It; ++It)
	{
		if (!It.Value().IsReady())
		{
			InCommand.PendingStaging.Add(It.Value());
		}
		else if (It.Value().Get())
		{
			It.RemoveCurrent();
		}
		else if (bSubmitting)
		{
			InCommand.PendingStaging.Add(It.Value());
			It.RemoveCurrent();
		}
	}
	if (!bSynchronous && GThreadPool != nullptr)
	{
		// Queue this to our worker thread(s) for resolving.
		// When asynchronous, any callback gets called from Tick().
		InCommand.CaptureCheckoutPaths();
		GThreadPool->AddQueuedWork(&InCommand);
		CommandQueue.Add(&InCommand);
		return ECommandResult::Succeeded;
	}
	else
	{
		UE_LOG(
			LogSourceControl,
			Log,
			TEXT("There are no threads available to process the revision control command '%s'. Running synchronously."),
			*InCommand.Operation->GetName().ToString());

		InCommand.bCommandSuccessful = InCommand.DoWork();

		if (!InCommand.IsCanceled())
		{
			if (InCommand.ChangelistSnapshot)
			{
				InCommand.ChangelistSnapshot();
			}
			if (InCommand.bWorkerExecuted)
			{
				InCommand.Worker->UpdateStates();
			}
			OutputCommandMessages(InCommand);
		}

		// Callback now if present. When asynchronous, this callback gets called from Tick().
		return InCommand.ReturnResults();
	}
}

bool FAmethystGitSourceControlProvider::QueryStateBranchConfig(const FString& ConfigSrc, const FString& ConfigDest)
{
	// Check similar preconditions to Perforce (valid src and dest),
	if (ConfigSrc.Len() == 0 || ConfigDest.Len() == 0)
	{
		return false;
	}

	if (!bGitAvailable || !bGitRepositoryFound)
	{
		FTSMessageLog("SourceControl")
			.Error(LOCTEXT("StatusBranchConfigNoConnection", "Unable to retrieve status branch configuration from repo, no connection"));
		return false;
	}

	// Otherwise, we can assume that whatever our user is doing to config state branches is properly synced, so just copy.

	IFileManager::Get().Copy(*ConfigDest, *ConfigSrc);
	return true;
}

void FAmethystGitSourceControlProvider::RegisterStateBranches(const TArray<FString>& BranchNames, const FString& ContentRootIn)
{
	StatusBranchNamePatternsInternal = BranchNames;
}

#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 7
bool FAmethystGitSourceControlProvider::GetStateBranchAtIndex(int32 BranchIndex, FString& OutBranchName) const
{
	auto StatusBranchNames = GetStatusBranchNames();

	if (StatusBranchNames.IsValidIndex(BranchIndex))
	{
		OutBranchName = StatusBranchNames[BranchIndex];
		return true;
	}
	return false;
}
#endif

int32 FAmethystGitSourceControlProvider::GetStateBranchIndex(const FString& StateBranchName) const
{
	// How do state branches indices work?
	// Order matters. Lower values are lower in the hierarchy, i.e., changes from higher branches get automatically merged down.
	// The higher branch is, the stabler it is, and has changes manually promoted up.

	// Check if we are checking the index of the current branch
	// UE uses FEngineVersion for the current branch name because of UEGames setup, but we want to handle otherwise for Git repos.
	auto StatusBranchNames = GetStatusBranchNames();
	if (StateBranchName == FEngineVersion::Current().GetBranch())
	{
		const int32 CurrentBranchStatusIndex = StatusBranchNames.IndexOfByKey(BranchName);
		const bool bCurrentBranchInStatusBranches = CurrentBranchStatusIndex != INDEX_NONE;
		// If the user's current branch is tracked as a status branch, give the proper index
		if (bCurrentBranchInStatusBranches)
		{
			return CurrentBranchStatusIndex;
		}
		// If the current branch is not a status branch, make it the highest branch
		// This is semantically correct, since if a branch is not marked as a status branch
		// it merges changes in a similar fashion to the highest status branch, i.e. manually promotes them
		// based on the user merging those changes in. and these changes always get merged from even the highest point
		// of the stream. i.e, promoted/stable changes are always up for consumption by this branch.
		return INT32_MAX;
	}

	// If we're not checking the current branch, then we don't need to do special handling.
	// If it is not a status branch, there is no message
	return StatusBranchNames.IndexOfByKey(StateBranchName);
}

TArray<FString> FAmethystGitSourceControlProvider::GetStatusBranchNames() const
{
	TArray<FString> StatusBranches;
	if (PathToGitBinary.IsEmpty() || PathToRepositoryRoot.IsEmpty())
		return StatusBranches;

	for (int i = 0; i < StatusBranchNamePatternsInternal.Num(); i++)
	{
		TArray<FString> Matches;
		bool bResult =
			AmethystGitSourceControlUtils::GetRemoteBranchesWildcard(PathToGitBinary, PathToRepositoryRoot, StatusBranchNamePatternsInternal[i], Matches);
		if (bResult && Matches.Num() > 0)
		{
			for (int j = 0; j < Matches.Num(); j++)
			{
				StatusBranches.Add(Matches[j].TrimStartAndEnd());
			}
		}
	}

	return StatusBranches;
}

#undef LOCTEXT_NAMESPACE
