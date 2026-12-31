// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitSourceControlModule.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Registers the source control provider and manages its editor lifetime.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-26T02:44:21-03:00
//  Modification Date : 2026-12-30T04:46:59-03:00
//  Version           : 1.0.0
//
//  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
//
//  License : MIT (see LICENSE.txt).
// -------------------------------------------------------------------------------------------------------------------------------------------------------------

// Copyright (c) 2014-2020 Sebastien Rombauts (sebastien.rombauts@gmail.com)
//
// Distributed under the MIT License (MIT) (See accompanying file LICENSE.txt
// or copy at http://opensource.org/licenses/MIT)

/**
 * @file AmethystGitSourceControlModule.cpp
 * @brief Registers the source control provider and manages its editor lifetime.
 */

/**
 * @file AmethystGitSourceControlModule.cpp
 * @brief Registers source control workers and manages editor callbacks.
 */

#include "AmethystGitSourceControlModule.h"
#include "Process/AmethystGitProcess.h"

#include "AssetToolsModule.h"
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 1
#include "Styling/AppStyle.h"
#else
#include "EditorStyleSet.h"
#endif
#include "Misc/App.h"
#include "Modules/ModuleManager.h"
#include "Features/IModularFeatures.h"

#include "ContentBrowserModule.h"
#include "ContentBrowserDelegates.h"

#include "Operations/AmethystGitSourceControlOperations.h"
#include "AmethystGitSourceControlUtils.h"
#include "Repository/AmethystGitRepository.h"
#include "ISourceControlModule.h"
#include "SourceControlHelpers.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/MultiBox/MultiBoxExtender.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Misc/ConfigCacheIni.h"
#include "Runtime/Launch/Resources/Version.h"

#define LOCTEXT_NAMESPACE "AmethystGitSourceControl"

TArray<FString> FAmethystGitSourceControlModule::EmptyStringArray;

namespace
{
static const FName NAME_SourceControl(TEXT("SourceControl"));
static const FName NAME_ContentBrowser(TEXT("ContentBrowser"));
} // namespace

template<typename Type> static TSharedRef<IAmethystGitSourceControlWorker, ESPMode::ThreadSafe> CreateWorker()
{
	return MakeShareable(new Type());
}

void FAmethystGitSourceControlModule::StartupModule()
{
	// Register our operations (implemented in AmethystGitSourceControlOperations.cpp by subclassing from Engine\Source\Developer\SourceControl\Public\SourceControlOperations.h)
	AmethystGitSourceControlProvider.RegisterWorker("Connect", FGetAmethystGitSourceControlWorker::CreateStatic(&CreateWorker<FAmethystGitConnectWorker>));
	// Git LFS provides the remote lock operation used by editor checkout.
	AmethystGitSourceControlProvider.RegisterWorker("CheckOut", FGetAmethystGitSourceControlWorker::CreateStatic(&CreateWorker<FAmethystGitCheckOutWorker>));
	AmethystGitSourceControlProvider.RegisterWorker(
		"UpdateStatus", FGetAmethystGitSourceControlWorker::CreateStatic(&CreateWorker<FAmethystGitUpdateStatusWorker>));
	AmethystGitSourceControlProvider.RegisterWorker(
		"MarkForAdd", FGetAmethystGitSourceControlWorker::CreateStatic(&CreateWorker<FAmethystGitMarkForAddWorker>));
	AmethystGitSourceControlProvider.RegisterWorker("Delete", FGetAmethystGitSourceControlWorker::CreateStatic(&CreateWorker<FAmethystGitDeleteWorker>));
	AmethystGitSourceControlProvider.RegisterWorker("Revert", FGetAmethystGitSourceControlWorker::CreateStatic(&CreateWorker<FAmethystGitRevertWorker>));
	AmethystGitSourceControlProvider.RegisterWorker(
		"RevertUnchanged", FGetAmethystGitSourceControlWorker::CreateStatic(&CreateWorker<FAmethystGitRevertUnchangedWorker>));
	AmethystGitSourceControlProvider.RegisterWorker("Sync", FGetAmethystGitSourceControlWorker::CreateStatic(&CreateWorker<FAmethystGitSyncWorker>));
	AmethystGitSourceControlProvider.RegisterWorker("Fetch", FGetAmethystGitSourceControlWorker::CreateStatic(&CreateWorker<FAmethystGitFetchWorker>));
	AmethystGitSourceControlProvider.RegisterWorker("CheckIn", FGetAmethystGitSourceControlWorker::CreateStatic(&CreateWorker<FAmethystGitCheckInWorker>));
	AmethystGitSourceControlProvider.RegisterWorker("Copy", FGetAmethystGitSourceControlWorker::CreateStatic(&CreateWorker<FAmethystGitCopyWorker>));
	AmethystGitSourceControlProvider.RegisterWorker(
		"AmethystStageRename", FGetAmethystGitSourceControlWorker::CreateStatic(&CreateWorker<FAmethystGitCopyWorker>));
	AmethystGitSourceControlProvider.RegisterWorker(
		"DownloadFile", FGetAmethystGitSourceControlWorker::CreateStatic(&CreateWorker<FAmethystGitDownloadFileWorker>));
	AmethystGitSourceControlProvider.RegisterWorker("Resolve", FGetAmethystGitSourceControlWorker::CreateStatic(&CreateWorker<FAmethystGitResolveWorker>));
#if ENGINE_MAJOR_VERSION == 5
	AmethystGitSourceControlProvider.RegisterWorker(
		"MoveToChangelist", FGetAmethystGitSourceControlWorker::CreateStatic(&CreateWorker<FAmethystGitMoveToChangelistWorker>));
	AmethystGitSourceControlProvider.RegisterWorker(
		"UpdateChangelistsStatus", FGetAmethystGitSourceControlWorker::CreateStatic(&CreateWorker<FAmethystGitUpdateStagingWorker>));
#endif

	// load our settings
	AmethystGitSourceControlSettings.LoadSettings();

	// If configured, do a check if the current user has permissions to access a specified repository. Exit with a fatal error if that is the case.
	FString RequiredRepositoryAccessURL, RequiredRepositoryAccessBranchName;
	GConfig->GetString(TEXT("AmethystGitSourceControl"), TEXT("RequiredAccessRepositoryURL"), RequiredRepositoryAccessURL, GEditorIni);
	GConfig->GetString(TEXT("AmethystGitSourceControl"), TEXT("RequiredAccessRepositoryBranchName"), RequiredRepositoryAccessBranchName, GEditorIni);
	if (!RequiredRepositoryAccessURL.IsEmpty())
	{
		if (RequiredRepositoryAccessBranchName.IsEmpty())
		{
			RequiredRepositoryAccessBranchName = "main";
		}
		int32 ReturnCode;
		FString StdErr;
		FString StdOut;
		const bool bCompleted = AmethystGitProcess::RunText(
			TEXT("git"),
			FString::Format(TEXT("ls-remote --exit-code {0} {1}"), { RequiredRepositoryAccessURL, RequiredRepositoryAccessBranchName }),
			TEXT("ls-remote"),
			ReturnCode,
			StdOut,
			StdErr);
		if (!bCompleted)
		{
			UE_LOG(LogSourceControl, Fatal, TEXT("Required repository access check failed: %s"), *StdErr);
		}
		else if (ReturnCode != 0)
		{
			if (StdErr.IsEmpty())
			{
				StdErr = TEXT("Branch not found"); // if there is no output and there is a bad exit code, it's very likely the branch name was not found
			}
			UE_LOG(
				LogSourceControl,
				Fatal,
				TEXT("Could access branch %s on required repository %s(%d): %s"),
				*RequiredRepositoryAccessBranchName,
				*RequiredRepositoryAccessURL,
				ReturnCode,
				*StdErr);
		}
	}

	// Bind our revision control provider to the editor
	IModularFeatures::Get().RegisterModularFeature(NAME_SourceControl, &AmethystGitSourceControlProvider);

	FContentBrowserModule& ContentBrowserModule = FModuleManager::Get().LoadModuleChecked<FContentBrowserModule>(NAME_ContentBrowser);

#if ENGINE_MAJOR_VERSION >= 5
	// Register ContentBrowserDelegate Handles for UE5 EA
	// At the time of writing this UE5 is in Early Access and has no support for revision control yet. So instead we hook into the content browser..
	// .. and force a state update on the next tick for revision control. Usually the contentbrowser assets will request this themselves, but that's not working
	// Values here are 1 or 2 based on whether the change can be done immediately or needs to be delayed as unreal needs to work through its internal delegates first
	// >> Technically you wouldn't need to use `GetOnAssetSelectionChanged` -- but it's there as a safety mechanism. States aren't forceupdated for the first path that loads
	// >> Making sure we force an update on selection change that acts like a just in case other measures fail
	CbdHandle_OnFilterChanged = ContentBrowserModule.GetOnFilterChanged().AddLambda(
		[this](const FARFilter&, bool)
		{
			AmethystGitSourceControlProvider.TicksUntilNextForcedUpdate = 2;
		});
	CbdHandle_OnSearchBoxChanged = ContentBrowserModule.GetOnSearchBoxChanged().AddLambda(
		[this](const FText&, bool)
		{
			AmethystGitSourceControlProvider.TicksUntilNextForcedUpdate = 1;
		});
	CbdHandle_OnAssetSelectionChanged = ContentBrowserModule.GetOnAssetSelectionChanged().AddLambda(
		[this](const TArray<FAssetData>&, bool)
		{
			AmethystGitSourceControlProvider.TicksUntilNextForcedUpdate = 1;
		});
	CbdHandle_OnAssetPathChanged = ContentBrowserModule.GetOnAssetPathChanged().AddLambda(
		[this](const FString&)
		{
			AmethystGitSourceControlProvider.TicksUntilNextForcedUpdate = 2;
		});
#endif

	TArray<FContentBrowserMenuExtender_SelectedAssets>& CBAssetMenuExtenderDelegates = ContentBrowserModule.GetAllAssetViewContextMenuExtenders();
	CBAssetMenuExtenderDelegates.Add(
		FContentBrowserMenuExtender_SelectedAssets::CreateRaw(this, &FAmethystGitSourceControlModule::OnExtendContentBrowserAssetSelectionMenu));
	CbdHandle_OnExtendAssetSelectionMenu = CBAssetMenuExtenderDelegates.Last().GetHandle();
}

void FAmethystGitSourceControlModule::ShutdownModule()
{
	// shut down the provider, as this module is going away
	AmethystGitSourceControlProvider.Close();

	// unbind provider from editor
	IModularFeatures::Get().UnregisterModularFeature(NAME_SourceControl, &AmethystGitSourceControlProvider);


	// Unregister ContentBrowserDelegate Handles
	FContentBrowserModule& ContentBrowserModule = FModuleManager::Get().GetModuleChecked<FContentBrowserModule>(NAME_ContentBrowser);
#if ENGINE_MAJOR_VERSION >= 5
	ContentBrowserModule.GetOnFilterChanged().Remove(CbdHandle_OnFilterChanged);
	ContentBrowserModule.GetOnSearchBoxChanged().Remove(CbdHandle_OnSearchBoxChanged);
	ContentBrowserModule.GetOnAssetSelectionChanged().Remove(CbdHandle_OnAssetSelectionChanged);
	ContentBrowserModule.GetOnAssetPathChanged().Remove(CbdHandle_OnAssetPathChanged);
#endif

	TArray<FContentBrowserMenuExtender_SelectedAssets>& CBAssetMenuExtenderDelegates = ContentBrowserModule.GetAllAssetViewContextMenuExtenders();
	CBAssetMenuExtenderDelegates.RemoveAll(
		[&ExtenderDelegateHandle = CbdHandle_OnExtendAssetSelectionMenu](const FContentBrowserMenuExtender_SelectedAssets& Delegate)
		{
			return Delegate.GetHandle() == ExtenderDelegateHandle;
		});
}

void FAmethystGitSourceControlModule::SaveSettings()
{
	if (FApp::IsUnattended() || IsRunningCommandlet())
	{
		return;
	}

	AmethystGitSourceControlSettings.SaveSettings();
}

void FAmethystGitSourceControlModule::SetLastErrors(const TArray<FText>& InErrors)
{
	FAmethystGitSourceControlModule* Module = FModuleManager::GetModulePtr<FAmethystGitSourceControlModule>("AmethystGitSourceControl");
	if (Module)
	{
		Module->GetProvider().SetLastErrors(InErrors);
	}
}

TSharedRef<FExtender> FAmethystGitSourceControlModule::OnExtendContentBrowserAssetSelectionMenu(const TArray<FAssetData>& SelectedAssets)
{
	TSharedRef<FExtender> Extender(new FExtender());

	Extender->AddMenuExtension(
		"AssetSourceControlActions",
		EExtensionHook::After,
		nullptr,
		FMenuExtensionDelegate::CreateRaw(this, &FAmethystGitSourceControlModule::CreateGitContentBrowserAssetMenu, SelectedAssets));

	return Extender;
}

void FAmethystGitSourceControlModule::CreateGitContentBrowserAssetMenu(FMenuBuilder& MenuBuilder, const TArray<FAssetData> SelectedAssets)
{
	if (!FAmethystGitSourceControlModule::Get().GetProvider().GetStatusBranchNames().Num())
	{
		return;
	}

	const TArray<FString>& StatusBranchNames = FAmethystGitSourceControlModule::Get().GetProvider().GetStatusBranchNames();
	const FString& BranchName = StatusBranchNames[0];
	MenuBuilder.AddMenuEntry(
		FText::Format(LOCTEXT("StatusBranchDiff", "Diff against status branch"), FText::FromString(BranchName)),
		FText::Format(LOCTEXT("StatusBranchDiffDesc", "Compare this asset to the latest status branch version"), FText::FromString(BranchName)),
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 1
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.Actions.Diff"),
#else
		FSlateIcon(FEditorStyle::GetStyleSetName(), "SourceControl.Actions.Diff"),
#endif
		FUIAction(FExecuteAction::CreateRaw(this, &FAmethystGitSourceControlModule::DiffAssetAgainstGitOriginBranch, SelectedAssets, BranchName)));
}

void FAmethystGitSourceControlModule::DiffAssetAgainstGitOriginBranch(const TArray<FAssetData> SelectedAssets, FString BranchName) const
{
	for (int32 AssetIdx = 0; AssetIdx < SelectedAssets.Num(); AssetIdx++)
	{
		// Get the actual asset (will load it)
		const FAssetData& AssetData = SelectedAssets[AssetIdx];

		if (UObject* CurrentObject = AssetData.GetAsset())
		{
			const FString PackagePath = AssetData.PackageName.ToString();
			const FString PackageName = AssetData.AssetName.ToString();
			DiffAgainstOriginBranch(CurrentObject, PackagePath, PackageName, BranchName);
		}
	}
}

void FAmethystGitSourceControlModule::DiffAgainstOriginBranch(
	UObject* InObject, const FString& InPackagePath, const FString& InPackageName, const FString& BranchName) const
{
	check(InObject);

	const FAmethystGitSourceControlModule& AmethystGitSourceControl =
		FModuleManager::GetModuleChecked<FAmethystGitSourceControlModule>("AmethystGitSourceControl");
	const FString& PathToGitBinary = AmethystGitSourceControl.AccessSettings().GetBinaryPath();
	const FString& PathToRepositoryRoot = AmethystGitSourceControl.GetProvider().GetPathToRepositoryRoot();

	ISourceControlProvider& SourceControlProvider = ISourceControlModule::Get().GetProvider();

	const FAssetToolsModule& AssetToolsModule = FModuleManager::GetModuleChecked<FAssetToolsModule>("AssetTools");

	// Get the SCC state
	const FSourceControlStatePtr SourceControlState =
		SourceControlProvider.GetState(SourceControlHelpers::PackageFilename(InPackagePath), EStateCacheUsage::Use);

	// If we have an asset and its in SCC..
	if (SourceControlState.IsValid() && InObject != nullptr && SourceControlState->IsSourceControlled())
	{
		// Get the file name of package
		FString RelativeFileName;
#if ENGINE_MAJOR_VERSION >= 5
		if (FPackageName::DoesPackageExist(InPackagePath, &RelativeFileName))
#else
		if (FPackageName::DoesPackageExist(InPackagePath, nullptr, &RelativeFileName))
#endif
		{
			// if(SourceControlState->GetHistorySize() > 0)
			{
				TArray<FString> Errors;
				const auto& Revision =
					AmethystGitSourceControlUtils::GetOriginRevisionOnBranch(PathToGitBinary, PathToRepositoryRoot, RelativeFileName, Errors, BranchName);

				check(Revision.IsValid());

				FString TempFileName;
				if (Revision->Get(TempFileName))
				{
					// Try and load that package
					UPackage* TempPackage = LoadPackage(nullptr, *TempFileName, LOAD_ForDiff | LOAD_DisableCompileOnLoad);
					if (TempPackage != nullptr)
					{
						// Grab the old asset from that old package
						UObject* OldObject = FindObject<UObject>(TempPackage, *InPackageName);
						if (OldObject != nullptr)
						{
							/* Set the revision information*/
							FRevisionInfo OldRevision;
							OldRevision.Changelist = Revision->GetCheckInIdentifier();
							OldRevision.Date = Revision->GetDate();
							OldRevision.Revision = Revision->GetRevision();

							FRevisionInfo NewRevision;
							NewRevision.Revision = TEXT("");

							AssetToolsModule.Get().DiffAssets(OldObject, InObject, OldRevision, NewRevision);
						}
					}
				}
			}
		}
	}
}

IMPLEMENT_MODULE(FAmethystGitSourceControlModule, AmethystGitSourceControl);

#undef LOCTEXT_NAMESPACE
