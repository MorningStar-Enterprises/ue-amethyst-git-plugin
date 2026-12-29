// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitSourceControlMenu.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Adds repository actions and progress notifications to editor menus.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-26T02:44:21-03:00
//  Modification Date : 2026-12-28T23:09:12-03:00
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
 * @file AmethystGitSourceControlMenu.cpp
 * @brief Adds repository actions and progress notifications to editor menus.
 */

#include "UI/AmethystGitSourceControlMenu.h"

#include "AmethystGitSourceControlModule.h"
#include "AmethystGitSourceControlProvider.h"
#include "Operations/AmethystGitSourceControlOperations.h"
#include "AmethystGitSourceControlUtils.h"
#include "Repository/AmethystGitRepository.h"

#include "ISourceControlModule.h"
#include "ISourceControlOperation.h"
#include "SourceControlOperations.h"

#include "LevelEditor.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Misc/MessageDialog.h"
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 1
#include "Styling/AppStyle.h"
#else
#include "EditorStyleSet.h"
#endif

#include "PackageTools.h"
#include "FileHelpers.h"

#include "Logging/MessageLog.h"
#include "SourceControlHelpers.h"
#include "SourceControlWindows.h"

#if ENGINE_MAJOR_VERSION == 5
#include "ToolMenus.h"
#include "ToolMenuContext.h"
#include "ToolMenuMisc.h"
#endif

#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 6
#include "EditorModeManager.h"
#endif
#include "UObject/Linker.h"

static const FName AmethystGitSourceControlMenuTabName(TEXT("AmethystGitSourceControlMenu"));
static const FName LevelEditorName(TEXT("LevelEditor"));

#define LOCTEXT_NAMESPACE "AmethystGitSourceControl"

TWeakPtr<SNotificationItem> FAmethystGitSourceControlMenu::OperationInProgressNotification;

void FAmethystGitSourceControlMenu::Register()
{
#if ENGINE_MAJOR_VERSION >= 5
	FToolMenuOwnerScoped SourceControlMenuOwner(AmethystGitSourceControlMenuTabName);
	if (UToolMenus* ToolMenus = UToolMenus::Get())
	{
		UToolMenu* SourceControlMenu = ToolMenus->ExtendMenu("StatusBar.ToolBar.SourceControl");
		FToolMenuSection& Section = SourceControlMenu->AddSection(
			"AmethystGitSourceControlActions",
			LOCTEXT("AmethystGitSourceControlMenuHeadingActions", "Git"),
			FToolMenuInsert(NAME_None, EToolMenuInsertType::First));

		AddMenuExtension(Section);
	}
#else
	// Register the extension with the level editor
	FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>(LevelEditorName);
	if (LevelEditorModule)
	{
		FLevelEditorModule::FLevelEditorMenuExtender ViewMenuExtender =
			FLevelEditorModule::FLevelEditorMenuExtender::CreateRaw(this, &FAmethystGitSourceControlMenu::OnExtendLevelEditorViewMenu);
		auto& MenuExtenders = LevelEditorModule->GetAllLevelEditorToolbarSourceControlMenuExtenders();
		MenuExtenders.Add(ViewMenuExtender);
		ViewMenuExtenderHandle = MenuExtenders.Last().GetHandle();
	}
#endif
}

void FAmethystGitSourceControlMenu::Unregister()
{
#if ENGINE_MAJOR_VERSION >= 5
	if (UToolMenus* ToolMenus = UToolMenus::Get())
	{
		UToolMenus::Get()->UnregisterOwnerByName("AmethystGitSourceControlMenu");
	}
#else
	// Unregister the level editor extensions
	FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>(LevelEditorName);
	if (LevelEditorModule)
	{
		LevelEditorModule->GetAllLevelEditorToolbarSourceControlMenuExtenders().RemoveAll(
			[=](const FLevelEditorModule::FLevelEditorMenuExtender& Extender)
			{
				return Extender.GetHandle() == ViewMenuExtenderHandle;
			});
	}
#endif
}

bool FAmethystGitSourceControlMenu::HaveRemoteUrl() const
{
	const FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
	return !AmethystGitSourceControl.GetProvider().GetRemoteUrl().IsEmpty();
}

bool FAmethystGitSourceControlMenu::CanCommit() const
{
	// The 'Submit Content' operation could lead to a world reload (in UEFN) that takes the user out of their selected editor mode.
	// Piggy back on the 'CanAutoSave' functionality to determine if now is a good time to trigger a 'Submit Content' SCC operation.
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 6
	return GLevelEditorModeTools().CanAutoSave() && FSourceControlWindows::CanChoosePackagesToCheckIn();
#else
	return true;
#endif
}

/** Prompt to save or discard all packages */
bool FAmethystGitSourceControlMenu::SaveDirtyPackages()
{
	const bool bPromptUserToSave = true;
	const bool bSaveMapPackages = true;
	const bool bSaveContentPackages = true;
	const bool bFastSave = false;
	const bool bNotifyNoPackagesSaved = false;
	const bool bCanBeDeclined = true; // If the user clicks "don't save" this will continue and lose their changes
	bool bHadPackagesToSave = false;

	bool bSaved = FEditorFileUtils::SaveDirtyPackages(
		bPromptUserToSave, bSaveMapPackages, bSaveContentPackages, bFastSave, bNotifyNoPackagesSaved, bCanBeDeclined, &bHadPackagesToSave);

	// bSaved can be true if the user selects to not save an asset by unchecking it and clicking "save"
	if (bSaved)
	{
		TArray<UPackage*> DirtyPackages;
		FEditorFileUtils::GetDirtyWorldPackages(DirtyPackages);
		FEditorFileUtils::GetDirtyContentPackages(DirtyPackages);
		bSaved = DirtyPackages.Num() == 0;
	}

	return bSaved;
}

// Ask the user if they want to stash any modification and try to unstash them afterward, which could lead to conflicts
bool FAmethystGitSourceControlMenu::StashAwayAnyModifications()
{
	bool bStashOk = true;

	FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
	const FAmethystGitSourceControlProvider& Provider = AmethystGitSourceControl.GetProvider();
	const FString& PathToRespositoryRoot = Provider.GetPathToRepositoryRoot();
	const FString& PathToGitBinary = Provider.GetGitBinaryPath();
	const TArray<FString> ParametersStatus{ "--porcelain --untracked-files=no" };
	TArray<FString> InfoMessages;
	TArray<FString> ErrorMessages;
	// Check if there is any modification to the working tree
	const bool bStatusOk = AmethystGitSourceControlUtils::RunCommand(
		TEXT("status"),
		PathToGitBinary,
		PathToRespositoryRoot,
		ParametersStatus,
		FAmethystGitSourceControlModule::GetEmptyStringArray(),
		InfoMessages,
		ErrorMessages);
	if ((bStatusOk) && (InfoMessages.Num() > 0))
	{
		// Ask the user before stashing
		const FText DialogText(LOCTEXT("SourceControlMenu_Stash_Ask", "Stash (save) all modifications of the working tree? Required to Sync/Pull!"));
		const EAppReturnType::Type Choice = FMessageDialog::Open(EAppMsgType::OkCancel, DialogText);
		if (Choice == EAppReturnType::Ok)
		{
			const TArray<FString> ParametersStash{ "save \"Stashed by Unreal Engine Git Plugin\"" };
			bStashMadeBeforeSync = AmethystGitSourceControlUtils::RunCommand(
				TEXT("stash"),
				PathToGitBinary,
				PathToRespositoryRoot,
				ParametersStash,
				FAmethystGitSourceControlModule::GetEmptyStringArray(),
				InfoMessages,
				ErrorMessages);
			if (!bStashMadeBeforeSync)
			{
				FMessageLog SourceControlLog("SourceControl");
				SourceControlLog.Warning(LOCTEXT("SourceControlMenu_StashFailed", "Stashing away modifications failed!"));
				SourceControlLog.Notify();
			}
		}
		else
		{
			bStashOk = false;
		}
	}

	return bStashOk;
}

// Unstash any modifications if a stash was made at the beginning of the Sync operation
void FAmethystGitSourceControlMenu::ReApplyStashedModifications()
{
	if (bStashMadeBeforeSync)
	{
		FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
		FAmethystGitSourceControlProvider& Provider = AmethystGitSourceControl.GetProvider();
		const FString& PathToRespositoryRoot = Provider.GetPathToRepositoryRoot();
		const FString& PathToGitBinary = Provider.GetGitBinaryPath();
		const TArray<FString> ParametersStash{ "pop" };
		TArray<FString> InfoMessages;
		TArray<FString> ErrorMessages;
		const bool bUnstashOk = AmethystGitSourceControlUtils::RunCommand(
			TEXT("stash"),
			PathToGitBinary,
			PathToRespositoryRoot,
			ParametersStash,
			FAmethystGitSourceControlModule::GetEmptyStringArray(),
			InfoMessages,
			ErrorMessages);
		if (!bUnstashOk)
		{
			FMessageLog SourceControlLog("SourceControl");
			SourceControlLog.Warning(LOCTEXT("SourceControlMenu_UnstashFailed", "Unstashing previously saved modifications failed!"));
			SourceControlLog.Notify();
		}
	}
}

void FAmethystGitSourceControlMenu::SyncClicked()
{
	if (!OperationInProgressNotification.IsValid())
	{
		// Ask the user to save any dirty assets opened in Editor
		const bool bSaved = SaveDirtyPackages();
		if (bSaved)
		{
			FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
			FAmethystGitSourceControlProvider& Provider = AmethystGitSourceControl.GetProvider();

			// Launch a "Sync" operation
			TSharedRef<FSync, ESPMode::ThreadSafe> SyncOperation = ISourceControlOperation::Create<FSync>();
#if ENGINE_MAJOR_VERSION >= 5
			const ECommandResult::Type Result = Provider.Execute(
				SyncOperation,
				FSourceControlChangelistPtr(),
				FAmethystGitSourceControlModule::GetEmptyStringArray(),
				EConcurrency::Asynchronous,
				FSourceControlOperationComplete::CreateRaw(this, &FAmethystGitSourceControlMenu::OnSourceControlOperationComplete));
#else
			const ECommandResult::Type Result = Provider.Execute(
				SyncOperation,
				FAmethystGitSourceControlModule::GetEmptyStringArray(),
				EConcurrency::Asynchronous,
				FSourceControlOperationComplete::CreateRaw(this, &FAmethystGitSourceControlMenu::OnSourceControlOperationComplete));
#endif
			if (Result == ECommandResult::Succeeded)
			{
				// Display an ongoing notification during the whole operation (packages will be reloaded at the completion of the operation)
				DisplayInProgressNotification(SyncOperation->GetInProgressString());
			}
			else
			{
				// Report failure with a notification and Reload all packages
				DisplayFailureNotification(SyncOperation->GetName());
			}
		}
		else
		{
			FMessageLog SourceControlLog("SourceControl");
			SourceControlLog.Warning(LOCTEXT("SourceControlMenu_Sync_Unsaved", "Save All Assets before attempting to Sync!"));
			SourceControlLog.Notify();
		}
	}
	else
	{
		FMessageLog SourceControlLog("SourceControl");
		SourceControlLog.Warning(LOCTEXT("SourceControlMenu_InProgress", "Revision control operation already in progress"));
		SourceControlLog.Notify();
	}
}

void FAmethystGitSourceControlMenu::CommitClicked()
{
	if (OperationInProgressNotification.IsValid())
	{
		FMessageLog SourceControlLog("SourceControl");
		SourceControlLog.Warning(LOCTEXT("SourceControlMenu_InProgress", "Revision control operation already in progress"));
		SourceControlLog.Notify();
		return;
	}

	FLevelEditorModule& LevelEditorModule = FModuleManager::Get().LoadModuleChecked<FLevelEditorModule>("LevelEditor");
	FSourceControlWindows::ChoosePackagesToCheckIn(nullptr);
}

void FAmethystGitSourceControlMenu::PushClicked()
{
	if (!OperationInProgressNotification.IsValid())
	{
		// Launch a "Push" Operation
		FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
		FAmethystGitSourceControlProvider& Provider = AmethystGitSourceControl.GetProvider();
		TSharedRef<FCheckIn, ESPMode::ThreadSafe> PushOperation = ISourceControlOperation::Create<FCheckIn>();
#if ENGINE_MAJOR_VERSION >= 5
		const ECommandResult::Type Result = Provider.Execute(
			PushOperation,
			FSourceControlChangelistPtr(),
			FAmethystGitSourceControlModule::GetEmptyStringArray(),
			EConcurrency::Asynchronous,
			FSourceControlOperationComplete::CreateRaw(this, &FAmethystGitSourceControlMenu::OnSourceControlOperationComplete));
#else
		const ECommandResult::Type Result = Provider.Execute(
			PushOperation,
			FAmethystGitSourceControlModule::GetEmptyStringArray(),
			EConcurrency::Asynchronous,
			FSourceControlOperationComplete::CreateRaw(this, &FAmethystGitSourceControlMenu::OnSourceControlOperationComplete));
#endif
		if (Result == ECommandResult::Succeeded)
		{
			// Display an ongoing notification during the whole operation
			DisplayInProgressNotification(PushOperation->GetInProgressString());
		}
		else
		{
			// Report failure with a notification
			DisplayFailureNotification(PushOperation->GetName());
		}
	}
	else
	{
		FMessageLog SourceControlLog("SourceControl");
		SourceControlLog.Warning(LOCTEXT("SourceControlMenu_InProgress", "Revision control operation already in progress"));
		SourceControlLog.Notify();
	}
}

void FAmethystGitSourceControlMenu::ReleaseUnchangedClicked()
{
	auto& Provider = FAmethystGitSourceControlModule::Get().GetProvider();
	if (!Provider.UsesCheckout() || OperationInProgressNotification.IsValid())
	{
		return;
	}
	TArray<FString> Files;
	AmethystGitSourceControlUtils::GetLockedFiles(Provider.GetFilesInCache(), Files);
	const FString Project = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	Files.RemoveAll(
		[&](const FString& File)
		{
			FString Root;
			return !FPaths::IsUnderDirectory(File, Project) || !AmethystGitSourceControlUtils::FindRootDirectory(FPaths::GetPath(File), Root) ||
				!FPaths::IsSamePath(Root, Provider.GetPathToRepositoryRoot());
		});
	if (Files.IsEmpty())
	{
		FMessageDialog::Open(
			EAppMsgType::Ok,
			LOCTEXT("NoProjectLocks", "No locks of yours are listed in the project repository. Refresh revision control status and try again."));
		return;
	}
	const FText Question = FText::Format(
		LOCTEXT(
			"ConfirmReleaseUnchanged",
			"Check {0} cached project locks and release yours on unchanged files? Modified files and unsaved packages will be skipped."),
		FText::AsNumber(Files.Num()));
	if (FMessageDialog::Open(EAppMsgType::OkCancel, Question) != EAppReturnType::Ok)
	{
		return;
	}
	ISourceControlProvider& SourceControl = Provider;
	const auto Operation = ISourceControlOperation::Create<FRevertUnchanged>();
	const auto Result = SourceControl.Execute(
		Operation,
		Files,
		EConcurrency::Asynchronous,
		FSourceControlOperationComplete::CreateRaw(this, &FAmethystGitSourceControlMenu::OnSourceControlOperationComplete));
	if (Result == ECommandResult::Succeeded)
	{
		DisplayInProgressNotification(Operation->GetInProgressString());
	}
	else
	{
		DisplayFailureNotification(Operation->GetName());
	}
}

void FAmethystGitSourceControlMenu::RevertClicked()
{
	if (OperationInProgressNotification.IsValid())
	{
		FMessageLog SourceControlLog("SourceControl");
		SourceControlLog.Warning(LOCTEXT("SourceControlMenu_InProgress", "Revision control operation already in progress"));
		SourceControlLog.Notify();
		return;
	}

	// Ask the user before reverting all!
	const FText DialogText(LOCTEXT("SourceControlMenu_Revert_Ask", "Revert all modifications of the working tree?"));
	const EAppReturnType::Type Choice = FMessageDialog::Open(EAppMsgType::OkCancel, DialogText);
	if (Choice != EAppReturnType::Ok)
	{
		return;
	}

	// make sure we update the SCC status of all packages (this could take a long time, so we will run it as a background task)
	const TArray<FString> Filenames = AmethystGitSourceControlUtils::GetSourceControlledAssetPaths();

	ISourceControlProvider& SourceControlProvider = ISourceControlModule::Get().GetProvider();
	FSourceControlOperationRef Operation = ISourceControlOperation::Create<FUpdateStatus>();
#if ENGINE_MAJOR_VERSION >= 5
	SourceControlProvider.Execute(
		Operation,
		FSourceControlChangelistPtr(),
		Filenames,
		EConcurrency::Asynchronous,
		FSourceControlOperationComplete::CreateStatic(&FAmethystGitSourceControlMenu::RevertAllCallback));
#else
	SourceControlProvider.Execute(
		Operation, Filenames, EConcurrency::Asynchronous, FSourceControlOperationComplete::CreateStatic(&FAmethystGitSourceControlMenu::RevertAllCallback));
#endif

	FNotificationInfo Info(LOCTEXT("SourceControlMenuRevertAll", "Checking for assets to revert..."));
	Info.bFireAndForget = false;
	Info.ExpireDuration = 0.0f;
	Info.FadeOutDuration = 1.0f;

	if (SourceControlProvider.CanCancelOperation(Operation))
	{
		Info.ButtonDetails.Add(FNotificationButtonInfo(
			LOCTEXT("SourceControlMenuRevertAll_CancelButton", "Cancel"),
			LOCTEXT("SourceControlMenuRevertAll_CancelButtonTooltip", "Cancel the revert operation."),
			FSimpleDelegate::CreateStatic(&FAmethystGitSourceControlMenu::RevertAllCancelled, Operation)));
	}

	OperationInProgressNotification = FSlateNotificationManager::Get().AddNotification(Info);
	if (OperationInProgressNotification.IsValid())
	{
		OperationInProgressNotification.Pin()->SetCompletionState(SNotificationItem::CS_Pending);
	}
}

void FAmethystGitSourceControlMenu::RevertAllCallback(const FSourceControlOperationRef& InOperation, ECommandResult::Type InResult)
{
	if (InResult != ECommandResult::Succeeded)
	{
		return;
	}

	// Get a list of all the checked out packages
	TArray<FString> PackageNames;
	TArray<TWeakObjectPtr<UPackage>> LoadedPackages;
	TMap<FString, FSourceControlStatePtr> PackageStates;
	FEditorFileUtils::FindAllSubmittablePackageFiles(PackageStates, true);

	for (TMap<FString, FSourceControlStatePtr>::TConstIterator PackageIter(PackageStates); PackageIter; ++PackageIter)
	{
		const FString PackageName = *PackageIter.Key();
		const FSourceControlStatePtr CurPackageSCCState = PackageIter.Value();

		UPackage* Package = FindPackage(nullptr, *PackageName);
		if (Package != nullptr)
		{
			LoadedPackages.Emplace(Package);

			if (!Package->IsFullyLoaded())
			{
				FlushAsyncLoading();
				Package->FullyLoad();
			}
			ResetLoaders(Package);
		}

		PackageNames.Add(PackageName);
	}

	const auto FileNames = SourceControlHelpers::PackageFilenames(PackageNames);

	// Launch a "Revert" Operation
	FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
	FAmethystGitSourceControlProvider& Provider = AmethystGitSourceControl.GetProvider();
	const TSharedRef<FRevert, ESPMode::ThreadSafe> RevertOperation = ISourceControlOperation::Create<FRevert>();
#if ENGINE_MAJOR_VERSION >= 5
	const auto Result = Provider.Execute(RevertOperation, FSourceControlChangelistPtr(), FileNames);
#else
	const auto Result = Provider.Execute(RevertOperation, FileNames);
#endif

	RemoveInProgressNotification();
	if (Result != ECommandResult::Succeeded)
	{
		DisplayFailureNotification(TEXT("Revert"));
	}
	else
	{
		DisplaySuccessNotification(TEXT("Revert"));
	}

	AmethystGitSourceControlUtils::ReloadPackages(LoadedPackages);
#if ENGINE_MAJOR_VERSION >= 5
	Provider.Execute(
		ISourceControlOperation::Create<FUpdateStatus>(),
		FSourceControlChangelistPtr(),
		FAmethystGitSourceControlModule::GetEmptyStringArray(),
		EConcurrency::Asynchronous);
#else
	Provider.Execute(ISourceControlOperation::Create<FUpdateStatus>(), FAmethystGitSourceControlModule::GetEmptyStringArray(), EConcurrency::Asynchronous);
#endif
}

void FAmethystGitSourceControlMenu::RefreshClicked()
{
	if (!OperationInProgressNotification.IsValid())
	{
		FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
		FAmethystGitSourceControlProvider& Provider = AmethystGitSourceControl.GetProvider();
		// Launch an "GitFetch" Operation
		TSharedRef<FAmethystGitFetch, ESPMode::ThreadSafe> RefreshOperation = ISourceControlOperation::Create<FAmethystGitFetch>();
		RefreshOperation->bUpdateStatus = true;
#if ENGINE_MAJOR_VERSION >= 5
		const ECommandResult::Type Result = Provider.Execute(
			RefreshOperation,
			FSourceControlChangelistPtr(),
			FAmethystGitSourceControlModule::GetEmptyStringArray(),
			EConcurrency::Asynchronous,
			FSourceControlOperationComplete::CreateRaw(this, &FAmethystGitSourceControlMenu::OnSourceControlOperationComplete));
#else
		const ECommandResult::Type Result = Provider.Execute(
			RefreshOperation,
			FAmethystGitSourceControlModule::GetEmptyStringArray(),
			EConcurrency::Asynchronous,
			FSourceControlOperationComplete::CreateRaw(this, &FAmethystGitSourceControlMenu::OnSourceControlOperationComplete));
#endif
		if (Result == ECommandResult::Succeeded)
		{
			// Display an ongoing notification during the whole operation
			DisplayInProgressNotification(RefreshOperation->GetInProgressString());
		}
		else
		{
			// Report failure with a notification
			DisplayFailureNotification(RefreshOperation->GetName());
		}
	}
	else
	{
		FMessageLog SourceControlLog("SourceControl");
		SourceControlLog.Warning(LOCTEXT("SourceControlMenu_InProgress", "Revision control operation already in progress"));
		SourceControlLog.Notify();
	}
}

// Display an ongoing notification during the whole operation
void FAmethystGitSourceControlMenu::DisplayInProgressNotification(const FText& InOperationInProgressString)
{
	if (!OperationInProgressNotification.IsValid())
	{
		FNotificationInfo Info(InOperationInProgressString);
		Info.bFireAndForget = false;
		Info.ExpireDuration = 0.0f;
		Info.FadeOutDuration = 1.0f;
		OperationInProgressNotification = FSlateNotificationManager::Get().AddNotification(Info);
		if (OperationInProgressNotification.IsValid())
		{
			OperationInProgressNotification.Pin()->SetCompletionState(SNotificationItem::CS_Pending);
		}
	}
}

void FAmethystGitSourceControlMenu::RevertAllCancelled(FSourceControlOperationRef InOperation)
{
	ISourceControlProvider& SourceControlProvider = ISourceControlModule::Get().GetProvider();
	SourceControlProvider.CancelOperation(InOperation);

	if (OperationInProgressNotification.IsValid())
	{
		OperationInProgressNotification.Pin()->ExpireAndFadeout();
	}

	OperationInProgressNotification.Reset();
}

// Remove the ongoing notification at the end of the operation
void FAmethystGitSourceControlMenu::RemoveInProgressNotification()
{
	if (OperationInProgressNotification.IsValid())
	{
		OperationInProgressNotification.Pin()->ExpireAndFadeout();
		OperationInProgressNotification.Reset();
	}
}

// Display a temporary success notification at the end of the operation
void FAmethystGitSourceControlMenu::DisplaySuccessNotification(const FName& InOperationName)
{
	const FText NotificationText = FText::Format(LOCTEXT("SourceControlMenu_Success", "{0} operation was successful!"), FText::FromName(InOperationName));
	FNotificationInfo Info(NotificationText);
	Info.bUseSuccessFailIcons = true;
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 1
	Info.Image = FAppStyle::GetBrush(TEXT("NotificationList.SuccessImage"));
#else
	Info.Image = FEditorStyle::GetBrush(TEXT("NotificationList.SuccessImage"));
#endif

	FSlateNotificationManager::Get().AddNotification(Info);
#if UE_BUILD_DEBUG
	UE_LOG(LogSourceControl, Log, TEXT("%s"), *NotificationText.ToString());
#endif
}

// Display a temporary failure notification at the end of the operation
void FAmethystGitSourceControlMenu::DisplayFailureNotification(const FName& InOperationName)
{
	const FText NotificationText = FText::Format(LOCTEXT("SourceControlMenu_Failure", "Error: {0} operation failed!"), FText::FromName(InOperationName));
	FNotificationInfo Info(NotificationText);
	Info.ExpireDuration = 8.0f;
	FSlateNotificationManager::Get().AddNotification(Info);
	UE_LOG(LogSourceControl, Error, TEXT("%s"), *NotificationText.ToString());
}

void FAmethystGitSourceControlMenu::OnSourceControlOperationComplete(const FSourceControlOperationRef& InOperation, ECommandResult::Type InResult)
{
	RemoveInProgressNotification();

	if ((InOperation->GetName() == "Sync") || (InOperation->GetName() == "Revert"))
	{
		// Unstash any modifications if a stash was made at the beginning of the Sync operation
		ReApplyStashedModifications();
	}

	// Report result with a notification
	if (InResult == ECommandResult::Succeeded)
	{
		DisplaySuccessNotification(InOperation->GetName());
	}
	else
	{
		DisplayFailureNotification(InOperation->GetName());
	}
}

#if ENGINE_MAJOR_VERSION >= 5
void FAmethystGitSourceControlMenu::AddMenuExtension(FToolMenuSection& Builder)
#else
void FAmethystGitSourceControlMenu::AddMenuExtension(FMenuBuilder& Builder)
#endif
{
	// UE 5.6 doesn't show the Submit Content button if changelists are enabled
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 6
	const FAmethystGitSourceControlProvider& Provider = FAmethystGitSourceControlModule::Get().GetProvider();
	if (Provider.UsesChangelists())
	{
		Builder.AddMenuEntry(
			"CommitAndPush",
			LOCTEXT("GitCommit", "Submit Content"),
			LOCTEXT("GitPushTooltip", "Opens a dialog with check in options for content and levels."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.Actions.Submit"),
			FUIAction(
				FExecuteAction::CreateRaw(this, &FAmethystGitSourceControlMenu::CommitClicked),
				FCanExecuteAction::CreateRaw(this, &FAmethystGitSourceControlMenu::CanCommit)));
	}
#endif

	Builder.AddMenuEntry(
#if ENGINE_MAJOR_VERSION >= 5
		"GitPush",
#endif
		LOCTEXT("GitPush", "Push pending local commits"),
		LOCTEXT("GitPushTooltip", "Push all pending local commits to the remote server."),
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 1
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.Actions.Submit"),
#else
		FSlateIcon(FEditorStyle::GetStyleSetName(), "SourceControl.Actions.Submit"),
#endif
		FUIAction(
			FExecuteAction::CreateRaw(this, &FAmethystGitSourceControlMenu::PushClicked),
			FCanExecuteAction::CreateRaw(this, &FAmethystGitSourceControlMenu::HaveRemoteUrl)));

	Builder.AddMenuEntry(
#if ENGINE_MAJOR_VERSION >= 5
		"GitSync",
#endif
		LOCTEXT("GitSync", "Pull"),
		LOCTEXT("GitSyncTooltip", "Update all files in the local repository to the latest version of the remote server."),
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 1
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.Actions.Sync"),
#else
		FSlateIcon(FEditorStyle::GetStyleSetName(), "SourceControl.Actions.Sync"),
#endif
		FUIAction(
			FExecuteAction::CreateRaw(this, &FAmethystGitSourceControlMenu::SyncClicked),
			FCanExecuteAction::CreateRaw(this, &FAmethystGitSourceControlMenu::HaveRemoteUrl)));

	if (FAmethystGitSourceControlModule::Get().GetProvider().UsesCheckout())
	{
		Builder.AddMenuEntry(
			"GitReleaseUnchanged",
			LOCTEXT("ReleaseUnchanged", "Release Unchanged Locks..."),
			LOCTEXT("ReleaseUnchangedTooltip", "Verify and release your locks on unchanged files in the project repository."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateRaw(this, &FAmethystGitSourceControlMenu::ReleaseUnchangedClicked)));
	}

	Builder.AddMenuEntry(
#if ENGINE_MAJOR_VERSION >= 5
		"GitRevert",
#endif
		LOCTEXT("GitRevert", "Revert"),
		LOCTEXT("GitRevertTooltip", "Revert all files in the repository to their unchanged state."),
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 1
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.Actions.Revert"),
#else
		FSlateIcon(FEditorStyle::GetStyleSetName(), "SourceControl.Actions.Revert"),
#endif
		FUIAction(FExecuteAction::CreateRaw(this, &FAmethystGitSourceControlMenu::RevertClicked), FCanExecuteAction()));

	Builder.AddMenuEntry(
#if ENGINE_MAJOR_VERSION >= 5
		"GitRefresh",
#endif
		LOCTEXT("GitRefresh", "Refresh"),
		LOCTEXT("GitRefreshTooltip", "Update the revision control status of all files in the local repository."),
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 1
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.Actions.Refresh"),
#else
		FSlateIcon(FEditorStyle::GetStyleSetName(), "SourceControl.Actions.Refresh"),
#endif
		FUIAction(FExecuteAction::CreateRaw(this, &FAmethystGitSourceControlMenu::RefreshClicked), FCanExecuteAction()));
}

#if ENGINE_MAJOR_VERSION < 5
TSharedRef<FExtender> FAmethystGitSourceControlMenu::OnExtendLevelEditorViewMenu(const TSharedRef<FUICommandList> CommandList)
{
	TSharedRef<FExtender> Extender(new FExtender());

	Extender->AddMenuExtension(
		"SourceControlActions", EExtensionHook::After, nullptr, FMenuExtensionDelegate::CreateRaw(this, &FAmethystGitSourceControlMenu::AddMenuExtension));

	return Extender;
}
#endif

#undef LOCTEXT_NAMESPACE
