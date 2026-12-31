// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : SAmethystGitSourceControlSettings.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Builds the provider configuration and repository initialization panel.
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

// Copyright (c) 2014-2020 Sebastien Rombauts (sebastien.rombauts@gmail.com)
//
// Distributed under the MIT License (MIT) (See accompanying file LICENSE.txt
// or copy at http://opensource.org/licenses/MIT)

/**
 * @file SAmethystGitSourceControlSettings.cpp
 * @brief Builds the provider configuration and repository initialization panel.
 */

#include "UI/SAmethystGitSourceControlSettings.h"

#include "Runtime/Launch/Resources/Version.h"
#include "Fonts/SlateFontInfo.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SFilePathPicker.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Framework/Notifications/NotificationManager.h"
#include "EditorDirectories.h"
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 1
#else
#include "EditorStyleSet.h"
#endif
#include "SourceControlOperations.h"
#include "AmethystGitSourceControlModule.h"
#include "AmethystGitSourceControlUtils.h"
#include "Repository/AmethystGitRepository.h"


// Windows headers can remap the Slate getter in older unity builds.
#pragma push_macro("GetUserName")
#undef GetUserName

#define LOCTEXT_NAMESPACE "SAmethystGitSourceControlSettings"

void SAmethystGitSourceControlSettings::Construct(const FArguments& InArgs)
{
	bAutoCreateGitIgnore = true;
	bAutoCreateReadme = true;
	bAutoCreateGitAttributes = false;
	bAutoInitialCommit = true;

	InitialCommitMessage = LOCTEXT("InitialCommitMessage", "Initial commit");
	ReadmeContent = FText::FromString(FString(TEXT("# ")) + FApp::GetProjectName() + "\n\nDeveloped with Unreal Engine\n");

	ConstructBasedOnEngineVersion();
}

void SAmethystGitSourceControlSettings::ConstructBasedOnEngineVersion()
{
	const FText FileFilterType = NSLOCTEXT("AmethystGitSourceControl", "Executables", "Executables");
#if PLATFORM_WINDOWS
	const FString FileFilterText = FString::Printf(TEXT("%s (*.exe)|*.exe"), *FileFilterType.ToString());
#else
	const FString FileFilterText = FString::Printf(TEXT("%s"), *FileFilterType.ToString());
#endif

	using Self = std::remove_pointer_t<decltype(this)>;

#define ROW_LEFT(PADDING_HEIGHT)                                                                                                                               \
	+SHorizontalBox::Slot().VAlign(VAlign_Center).HAlign(HAlign_Right).FillWidth(1.0f).Padding(FMargin(0.0f, 0.0f, 16.0f, PADDING_HEIGHT))

#define ROW_RIGHT(PADDING_HEIGHT) +SHorizontalBox::Slot().VAlign(VAlign_Center).FillWidth(2.0f).Padding(FMargin(0.0f, 0.0f, 0.0f, PADDING_HEIGHT))

#define TT_GitPath LOCTEXT("BinaryPathLabel_Tooltip", "Path to Git binary")
#define TT_RepoRoot LOCTEXT("RepositoryRootLabel_Tooltip", "Path to the root of the Git repository")
#define TT_UserName LOCTEXT("UserNameLabel_Tooltip", "Git Username fetched from local config")
#define TT_Email LOCTEXT("GitUserEmail_Tooltip", "Git E-mail fetched from local config")
#define TT_LFS LOCTEXT("UseGitLfsLocking_Tooltip", "Git LFS file locking requires a remote. Local repositories can still use Git LFS storage.")

	// clang-format off
	ChildSlot
	[
		SNew(SVerticalBox)
		// Git Path
		+SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SHorizontalBox)
			ROW_LEFT( 10.0f )
			[
				SNew(STextBlock)
				.Text(LOCTEXT("BinaryPathLabel", "Git Path"))
				.ToolTipText( TT_GitPath )
			]
			ROW_RIGHT( 10.0f )
			[
				SNew(SFilePathPicker)
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 1
				.BrowseButtonImage(FAppStyle::GetBrush("PropertyWindow.Button_Ellipsis"))
				.BrowseButtonStyle(FAppStyle::Get(), "HoverHintOnly")
#else
				.BrowseButtonImage(FEditorStyle::GetBrush("PropertyWindow.Button_Ellipsis"))
				.BrowseButtonStyle(FEditorStyle::Get(), "HoverHintOnly")
#endif
				.BrowseDirectory(FEditorDirectories::Get().GetLastDirectory(ELastDirectory::GENERIC_OPEN))
				.BrowseTitle(LOCTEXT("BinaryPathBrowseTitle", "File picker..."))
				.FilePath(this, &Self::GetBinaryPathString)
				.FileTypeFilter(FileFilterText)
				.OnPathPicked(this, &Self::OnBinaryPathPicked)
			]
		]
		+SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SHorizontalBox)
			ROW_LEFT( 10.0f )
			[
				SNew(STextBlock)
				.Text(LOCTEXT("LfsPathLabel", "Git LFS Path"))
#if AMETHYST_GIT_BUNDLED_LFS
				.ToolTipText(LOCTEXT("LfsPathHelp", "Choose a Git LFS executable for plugin commands. Clear the path to use the bundled version."))
#else
				.ToolTipText(LOCTEXT("ExternalLfsHelp", "Select your installed Git LFS executable. This installation does not bundle Git LFS."))
#endif
			]
			ROW_RIGHT( 10.0f )
			[
				SNew(SFilePathPicker)
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION == 0
				.BrowseButtonImage(FEditorStyle::GetBrush("PropertyWindow.Button_Ellipsis"))
				.BrowseButtonStyle(FEditorStyle::Get(), "HoverHintOnly")
#else
				.BrowseButtonImage(FAppStyle::GetBrush("PropertyWindow.Button_Ellipsis"))
				.BrowseButtonStyle(FAppStyle::Get(), "HoverHintOnly")
#endif
				.BrowseDirectory(FEditorDirectories::Get().GetLastDirectory(ELastDirectory::GENERIC_OPEN))
				.BrowseTitle(LOCTEXT("LfsBrowseTitle", "Select Git LFS executable"))
				.FilePath(this, &Self::GetLfsBinaryPathString)
				.FileTypeFilter(FileFilterText)
				.OnPathPicked(this, &Self::OnLfsBinaryPathPicked)
			]
			+SHorizontalBox::Slot().AutoWidth().Padding(4, 0, 0, 10)
			[
				SNew(SButton)
				.Text_Lambda([this]()
				{
#if AMETHYST_GIT_BUNDLED_LFS
					return GetLfsBinaryPathString().IsEmpty() ? LOCTEXT("BundledLfs", "Bundled") : LOCTEXT("UseBundledLfs", "Use Bundled");
#else
					return GetLfsBinaryPathString().IsEmpty() ? LOCTEXT("ChooseExternalLfs", "External") : LOCTEXT("ClearExternalLfs", "Clear");
#endif
				})
				.IsEnabled_Lambda([this]() { return !GetLfsBinaryPathString().IsEmpty(); })
				.OnClicked_Lambda([this]() { OnLfsBinaryPathPicked(FString()); return FReply::Handled(); })
			]
		]
		// Repository Root
		+SVerticalBox::Slot()
		[
			SNew(SHorizontalBox)
			ROW_LEFT( 10.0f )
			[
				SNew(STextBlock)
				.Text(LOCTEXT("RepositoryRootLabel", "Root of the repository"))
				.ToolTipText( TT_RepoRoot )
			]
			ROW_RIGHT( 10.0f )
			[
				SNew(STextBlock)
				.Text(this, &Self::GetPathToRepositoryRoot)
				.ToolTipText( TT_RepoRoot )
			]
		]
		// User Name
		+SVerticalBox::Slot()
		[
			SNew(SHorizontalBox)
			ROW_LEFT( 10.0f )
			[
				SNew(STextBlock)
				.Text(LOCTEXT("UserNameLabel", "User Name"))
				.ToolTipText( TT_UserName )
			]
			ROW_RIGHT( 10.0f )
			[
				SNew(STextBlock)
				.Text(this, &Self::GetUserName)
				.ToolTipText( TT_UserName )
			]
		]
		// Email
		+SVerticalBox::Slot()
		[
			SNew(SHorizontalBox)
			ROW_LEFT( 10.0f )
			[
				SNew(STextBlock)
				.Text(LOCTEXT("EmailLabel", "E-mail"))
				.ToolTipText( TT_Email )
			]
			ROW_RIGHT( 10.0f )
			[
				SNew(STextBlock)
				.Text(this, &Self::GetUserEmail )
				.ToolTipText( TT_Email )
			]
		]
		// LFS Config
		+SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SHorizontalBox)
			ROW_LEFT( 10.0f )
			[
				SNew(SCheckBox)
				.IsChecked(this, &Self::IsUsingGitLfsLocking)
				.OnCheckStateChanged(this, &Self::OnCheckedUseGitLfsLocking)
				.IsEnabled(this, &Self::CanUseGitLfsLocking)
				.Content()
				[
					SNew(STextBlock)
					.Text(LOCTEXT("UseGitLfsLocking", "LFS locking"))
					.ToolTipText( TT_LFS )
				]
			]
			ROW_RIGHT( 10.0f )
			[
				SNew(SEditableTextBox)
				.Text(this, &Self::GetLfsUserName)
				.OnTextCommitted(this, &Self::OnLfsUserNameCommitted)
				.IsEnabled(this, &Self::GetIsUsingGitLfsLocking)
				.HintText(LOCTEXT("LfsUserName_Hint", "Username to lock files on the LFS server"))
			]
		]
		// [Optional] Initial Git Commit
		+SVerticalBox::Slot()
		.AutoHeight()
		.Padding(2.0f)
		.VAlign(VAlign_Center)
		[
			SNew(SHorizontalBox)
			.ToolTipText(LOCTEXT("InitialGitCommit_Tooltip", "Make the initial Git commit"))
			.Visibility(this, &SAmethystGitSourceControlSettings::MustInitializeGitRepository)
			+ SHorizontalBox::Slot()
			.FillWidth(0.1f)
			[
				SNew(SCheckBox)
				.IsChecked(ECheckBoxState::Checked)
				.OnCheckStateChanged(this, &SAmethystGitSourceControlSettings::OnCheckedInitialCommit)
			]
			+ SHorizontalBox::Slot()
			.FillWidth(0.9f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("InitialGitCommit", "Make the initial Git commit"))
			]
			+ SHorizontalBox::Slot()
			.FillWidth(2.0f)
			.Padding(2.0f)
			[
				SNew(SMultiLineEditableTextBox)
				.Text(this, &SAmethystGitSourceControlSettings::GetInitialCommitMessage)
				.OnTextCommitted(this, &SAmethystGitSourceControlSettings::OnInitialCommitMessageCommitted)
				.IsEnabled(this, &SAmethystGitSourceControlSettings::GetAutoInitialCommit)
				.SelectAllTextWhenFocused(true)
			]
		]
		// [Optional] Initialize Project with Git
		+SVerticalBox::Slot()
		.FillHeight(2.5f)
		.Padding(4.0f)
		.VAlign(VAlign_Center)
		[
			SNew(SHorizontalBox)
			.Visibility(this, &SAmethystGitSourceControlSettings::MustInitializeGitRepository)
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("GitInitRepository", "Initialize project with Git"))
				.ToolTipText(LOCTEXT("GitInitRepository_Tooltip", "Initialize current project as a new Git repository"))
				.OnClicked(this, &SAmethystGitSourceControlSettings::OnClickedInitializeGitRepository)
				.IsEnabled(this, &SAmethystGitSourceControlSettings::CanInitializeGitRepository)
				.HAlign(HAlign_Center)
				.ContentPadding(6)
			]
		]
	];
	// clang-format on
}

SAmethystGitSourceControlSettings::~SAmethystGitSourceControlSettings()
{
	RemoveInProgressNotification();
}

FString SAmethystGitSourceControlSettings::GetLfsBinaryPathString() const
{
	return FAmethystGitSourceControlModule::Get().AccessSettings().GetLfsBinaryPath();
}

void SAmethystGitSourceControlSettings::OnLfsBinaryPathPicked(const FString& PickedPath) const
{
	FString Path = PickedPath.TrimStartAndEnd().TrimQuotes();
	if (!Path.IsEmpty())
	{
		FPaths::NormalizeFilename(Path);
		if (FPaths::IsRelative(Path) || !FPaths::FileExists(Path))
		{
			FNotificationInfo Info(LOCTEXT("InvalidLfsPath", "Select an existing Git LFS executable using its full path."));
			FSlateNotificationManager::Get().AddNotification(Info);
			return;
		}
	}
	auto& Settings = FAmethystGitSourceControlModule::Get().AccessSettings();
	Settings.SetLfsBinaryPath(Path);
	Settings.SaveSettings();
}

FString SAmethystGitSourceControlSettings::GetBinaryPathString() const
{
	const FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
	return AmethystGitSourceControl.AccessSettings().GetBinaryPath();
}

void SAmethystGitSourceControlSettings::OnBinaryPathPicked(const FString& PickedPath) const
{
	FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
	FString PickedFullPath = FPaths::ConvertRelativePathToFull(PickedPath);
	const bool bChanged = AmethystGitSourceControl.AccessSettings().SetBinaryPath(PickedFullPath);
	if (bChanged)
	{
		// Re-Check provided git binary path for each change
		AmethystGitSourceControl.GetProvider().CheckGitAvailability();
		if (AmethystGitSourceControl.GetProvider().IsGitAvailable())
		{
			AmethystGitSourceControl.SaveSettings();
		}
	}
}

FText SAmethystGitSourceControlSettings::GetPathToRepositoryRoot() const
{
	const FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
	const FString& PathToRepositoryRoot = AmethystGitSourceControl.GetProvider().GetPathToRepositoryRoot();
	return FText::FromString(PathToRepositoryRoot);
}

FText SAmethystGitSourceControlSettings::GetUserName() const
{
	const FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
	const FString& UserName = AmethystGitSourceControl.GetProvider().GetUserName();
	return FText::FromString(UserName);
}

FText SAmethystGitSourceControlSettings::GetUserEmail() const
{
	const FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
	const FString& UserEmail = AmethystGitSourceControl.GetProvider().GetUserEmail();
	return FText::FromString(UserEmail);
}

EVisibility SAmethystGitSourceControlSettings::MustInitializeGitRepository() const
{
	const FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
	const bool bGitAvailable = AmethystGitSourceControl.GetProvider().IsGitAvailable();
	const bool bGitRepositoryFound = AmethystGitSourceControl.GetProvider().IsEnabled();
	return EVisibility::Collapsed;
}

bool SAmethystGitSourceControlSettings::CanInitializeGitRepository() const
{
	const FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
	const bool bGitAvailable = AmethystGitSourceControl.GetProvider().IsGitAvailable();
	const bool bGitRepositoryFound = AmethystGitSourceControl.GetProvider().IsEnabled();
	const FString& LfsUserName = AmethystGitSourceControl.AccessSettings().GetLfsUserName();
	const bool bIsUsingGitLfsLocking = AmethystGitSourceControl.GetProvider().UsesCheckout();
	const bool bGitLfsConfigOk = !bIsUsingGitLfsLocking || !LfsUserName.IsEmpty();
	const bool bInitialCommitConfigOk = !bAutoInitialCommit || !InitialCommitMessage.IsEmpty();
	return false;
}

bool SAmethystGitSourceControlSettings::CanUseGitLfsLocking() const
{
	const FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();

	return !AmethystGitSourceControl.GetProvider().IsLocalOnly();
}

FReply SAmethystGitSourceControlSettings::OnClickedInitializeGitRepository()
{
	FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
	const FString& PathToGitBinary = AmethystGitSourceControl.AccessSettings().GetBinaryPath();
	const FString PathToProjectDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	TArray<FString> InfoMessages;
	TArray<FString> ErrorMessages;

	// 1.a. Synchronous (very quick) "git init" operation: initialize a Git local repository with a .git/ subdirectory
	AmethystGitSourceControlUtils::RunCommand(
		TEXT("init"),
		PathToGitBinary,
		PathToProjectDir,
		FAmethystGitSourceControlModule::GetEmptyStringArray(),
		FAmethystGitSourceControlModule::GetEmptyStringArray(),
		InfoMessages,
		ErrorMessages);
	// 1.b. Synchronous (very quick) "git remote add" operation: configure the URL of the default remote server 'origin' if specified
	if (!RemoteUrl.IsEmpty())
	{
		TArray<FString> Parameters;
		Parameters.Add(TEXT("add origin"));
		Parameters.Add(RemoteUrl.ToString());
		AmethystGitSourceControlUtils::RunCommand(
			TEXT("remote"), PathToGitBinary, PathToProjectDir, Parameters, FAmethystGitSourceControlModule::GetEmptyStringArray(), InfoMessages, ErrorMessages);
	}

	// Check the new repository status to enable connection (branch, user e-mail)
	AmethystGitSourceControl.GetProvider().CheckGitAvailability();
	if (AmethystGitSourceControl.GetProvider().IsAvailable())
	{
		// List of files to add to Revision Control (.uproject, Config/, Content/, Plugins/, Source/ files and .gitignore/.gitattributes if any)
		TArray<FString> ProjectFiles;
		for (const FString& Path : AmethystGitSourceControlUtils::GetSourceControlledAssetPaths())
		{
			ProjectFiles.Add(Path);
		}

		if (FPaths::DirectoryExists(FPaths::GameSourceDir()))
		{
			ProjectFiles.Add(FPaths::GameSourceDir());
		}
		if (bAutoCreateGitIgnore)
		{
			// 2.a. Create a standard ".gitignore" file with common patterns for a typical Blueprint & C++ project
			const FString GitIgnoreFilename = FPaths::Combine(FPaths::ProjectDir(), TEXT(".gitignore"));
			const FString GitIgnoreContent = TEXT(
				"Binaries\nDerivedDataCache\nIntermediate\nSaved\n.vscode\n.vs\n*.VC.db\n*.opensdf\n*.opendb\n*.sdf\n*.sln\n*.suo\n*.xcodeproj\n*.xcworkspace\n*.log");
			if (FFileHelper::SaveStringToFile(GitIgnoreContent, *GitIgnoreFilename, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
			{
				ProjectFiles.Add(GitIgnoreFilename);
			}
		}
		if (bAutoCreateReadme)
		{
			// 2.b. Create a "README.md" file with a custom description
			const FString ReadmeFilename = FPaths::Combine(FPaths::ProjectDir(), TEXT("README.md"));
			if (FFileHelper::SaveStringToFile(ReadmeContent.ToString(), *ReadmeFilename, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
			{
				ProjectFiles.Add(ReadmeFilename);
			}
		}
		if (bAutoCreateGitAttributes)
		{
			// Keep installation local to the repository being initialized.
			if (!AmethystGitSourceControlUtils::RunLFSCommand(
					TEXT("install"), PathToProjectDir, PathToGitBinary, { TEXT("--local") }, {}, InfoMessages, ErrorMessages))
			{
				FNotificationInfo Info(FText::FromString(FString::Join(ErrorMessages, TEXT("\n"))));
				FSlateNotificationManager::Get().AddNotification(Info);
				return FReply::Handled();
			}

			// 2.d. Create a ".gitattributes" file to enable Git LFS (Large File System) for the whole "Content/" subdir
			const FString GitAttributesFilename = FPaths::Combine(FPaths::ProjectDir(), TEXT(".gitattributes"));
			FString GitAttributesContent;
			if (AmethystGitSourceControl.GetProvider().UsesCheckout())
			{
				// Git LFS file locking
				GitAttributesContent = TEXT("Content/** filter=lfs diff=lfs merge=lfs -text lockable\n");
			}
			else
			{
				GitAttributesContent = TEXT("Content/** filter=lfs diff=lfs merge=lfs -text\n");
			}
			if (FFileHelper::SaveStringToFile(GitAttributesContent, *GitAttributesFilename, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
			{
				ProjectFiles.Add(GitAttributesFilename);
			}
		}

		// 3. Add files to Revision Control: launch an asynchronous MarkForAdd operation
		LaunchMarkForAddOperation(ProjectFiles);

		// 4. The CheckIn will follow, at completion of the MarkForAdd operation
		FAmethystGitSourceControlProvider& Provider = FAmethystGitSourceControlModule::Get().GetProvider();
		Provider.CheckRepositoryStatus();
	}
	return FReply::Handled();
}

// Launch an asynchronous "MarkForAdd" operation and start an ongoing notification
void SAmethystGitSourceControlSettings::LaunchMarkForAddOperation(const TArray<FString>& InFiles)
{
	FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
	TSharedRef<FMarkForAdd, ESPMode::ThreadSafe> MarkForAddOperation = ISourceControlOperation::Create<FMarkForAdd>();
#if ENGINE_MAJOR_VERSION >= 5
	ECommandResult::Type Result = AmethystGitSourceControl.GetProvider().Execute(
		MarkForAddOperation,
		FSourceControlChangelistPtr(),
		InFiles,
		EConcurrency::Asynchronous,
		FSourceControlOperationComplete::CreateSP(this, &SAmethystGitSourceControlSettings::OnSourceControlOperationComplete));
#else
	ECommandResult::Type Result = AmethystGitSourceControl.GetProvider().Execute(
		MarkForAddOperation,
		InFiles,
		EConcurrency::Asynchronous,
		FSourceControlOperationComplete::CreateSP(this, &SAmethystGitSourceControlSettings::OnSourceControlOperationComplete));
#endif
	if (Result == ECommandResult::Succeeded)
	{
		DisplayInProgressNotification(MarkForAddOperation);
	}
	else
	{
		DisplayFailureNotification(MarkForAddOperation);
	}
}

// Launch an asynchronous "CheckIn" operation and start another ongoing notification
void SAmethystGitSourceControlSettings::LaunchCheckInOperation()
{
	TSharedRef<FCheckIn, ESPMode::ThreadSafe> CheckInOperation = ISourceControlOperation::Create<FCheckIn>();
	CheckInOperation->SetDescription(InitialCommitMessage);
	FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
#if ENGINE_MAJOR_VERSION >= 5
	ECommandResult::Type Result = AmethystGitSourceControl.GetProvider().Execute(
		CheckInOperation,
		FSourceControlChangelistPtr(),
		FAmethystGitSourceControlModule::GetEmptyStringArray(),
		EConcurrency::Asynchronous,
		FSourceControlOperationComplete::CreateSP(this, &SAmethystGitSourceControlSettings::OnSourceControlOperationComplete));
#else
	ECommandResult::Type Result = AmethystGitSourceControl.GetProvider().Execute(
		CheckInOperation,
		FAmethystGitSourceControlModule::GetEmptyStringArray(),
		EConcurrency::Asynchronous,
		FSourceControlOperationComplete::CreateSP(this, &SAmethystGitSourceControlSettings::OnSourceControlOperationComplete));
#endif
	if (Result == ECommandResult::Succeeded)
	{
		DisplayInProgressNotification(CheckInOperation);
	}
	else
	{
		DisplayFailureNotification(CheckInOperation);
	}
}

/** Delegate called when a Revision control operation has completed: launch the next one and manage notifications */
void SAmethystGitSourceControlSettings::OnSourceControlOperationComplete(const FSourceControlOperationRef& InOperation, ECommandResult::Type InResult)
{
	RemoveInProgressNotification();

	// Report result with a notification
	if (InResult == ECommandResult::Succeeded)
	{
		DisplaySuccessNotification(InOperation);
	}
	else
	{
		DisplayFailureNotification(InOperation);
	}

	if ((InOperation->GetName() == "MarkForAdd") && (InResult == ECommandResult::Succeeded) && bAutoInitialCommit)
	{
		// 4. optional initial Asynchronous commit with custom message: launch a "CheckIn" Operation
		LaunchCheckInOperation();
	}
}


// Display an ongoing notification during the whole operation
void SAmethystGitSourceControlSettings::DisplayInProgressNotification(const FSourceControlOperationRef& InOperation)
{
	FNotificationInfo Info(InOperation->GetInProgressString());
	Info.bFireAndForget = false;
	Info.ExpireDuration = 0.0f;
	Info.FadeOutDuration = 1.0f;
	OperationInProgressNotification = FSlateNotificationManager::Get().AddNotification(Info);
	if (OperationInProgressNotification.IsValid())
	{
		OperationInProgressNotification.Pin()->SetCompletionState(SNotificationItem::CS_Pending);
	}
}

// Remove the ongoing notification at the end of the operation
void SAmethystGitSourceControlSettings::RemoveInProgressNotification()
{
	if (OperationInProgressNotification.IsValid())
	{
		OperationInProgressNotification.Pin()->ExpireAndFadeout();
		OperationInProgressNotification.Reset();
	}
}

// Display a temporary success notification at the end of the operation
void SAmethystGitSourceControlSettings::DisplaySuccessNotification(const FSourceControlOperationRef& InOperation)
{
	const FText NotificationText = FText::Format(LOCTEXT("InitialCommit_Success", "{0} operation was successfull!"), FText::FromName(InOperation->GetName()));
	FNotificationInfo Info(NotificationText);
	Info.bUseSuccessFailIcons = true;
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 1
	Info.Image = FAppStyle::GetBrush(TEXT("NotificationList.SuccessImage"));
#else
	Info.Image = FEditorStyle::GetBrush(TEXT("NotificationList.SuccessImage"));
#endif
	FSlateNotificationManager::Get().AddNotification(Info);
}

// Display a temporary failure notification at the end of the operation
void SAmethystGitSourceControlSettings::DisplayFailureNotification(const FSourceControlOperationRef& InOperation)
{
	const FText NotificationText = FText::Format(LOCTEXT("InitialCommit_Failure", "Error: {0} operation failed!"), FText::FromName(InOperation->GetName()));
	FNotificationInfo Info(NotificationText);
	Info.ExpireDuration = 8.0f;
	FSlateNotificationManager::Get().AddNotification(Info);
}

void SAmethystGitSourceControlSettings::OnCheckedCreateGitIgnore(ECheckBoxState NewCheckedState)
{
	bAutoCreateGitIgnore = (NewCheckedState == ECheckBoxState::Checked);
}

void SAmethystGitSourceControlSettings::OnCheckedCreateReadme(ECheckBoxState NewCheckedState)
{
	bAutoCreateReadme = (NewCheckedState == ECheckBoxState::Checked);
}

bool SAmethystGitSourceControlSettings::GetAutoCreateReadme() const
{
	return bAutoCreateReadme;
}

void SAmethystGitSourceControlSettings::OnReadmeContentCommitted(const FText& InText, ETextCommit::Type InCommitType)
{
	ReadmeContent = InText;
}

FText SAmethystGitSourceControlSettings::GetReadmeContent() const
{
	return ReadmeContent;
}

void SAmethystGitSourceControlSettings::OnCheckedCreateGitAttributes(ECheckBoxState NewCheckedState)
{
	bAutoCreateGitAttributes = (NewCheckedState == ECheckBoxState::Checked);
}

void SAmethystGitSourceControlSettings::OnCheckedUseGitLfsLocking(ECheckBoxState NewCheckedState)
{
	FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
	AmethystGitSourceControl.AccessSettings().SetUsingGitLfsLocking(NewCheckedState == ECheckBoxState::Checked);
	AmethystGitSourceControl.AccessSettings().SaveSettings();
	AmethystGitSourceControl.GetProvider().UpdateSettings();
}

bool SAmethystGitSourceControlSettings::GetIsUsingGitLfsLocking() const
{
	const FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
	return CanUseGitLfsLocking() && AmethystGitSourceControl.AccessSettings().IsUsingGitLfsLocking();
}

ECheckBoxState SAmethystGitSourceControlSettings::IsUsingGitLfsLocking() const
{
	return (GetIsUsingGitLfsLocking() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked);
}

void SAmethystGitSourceControlSettings::OnLfsUserNameCommitted(const FText& InText, ETextCommit::Type InCommitType)
{
	FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
	AmethystGitSourceControl.AccessSettings().SetLfsUserName(InText.ToString());
	AmethystGitSourceControl.AccessSettings().SaveSettings();
	AmethystGitSourceControl.GetProvider().UpdateSettings();
}

FText SAmethystGitSourceControlSettings::GetLfsUserName() const
{
	FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
	const FString LFSUserName = AmethystGitSourceControl.AccessSettings().GetLfsUserName();
	if (LFSUserName.IsEmpty())
	{
		const FText& UserName = GetUserName();
		AmethystGitSourceControl.AccessSettings().SetLfsUserName(UserName.ToString());
		AmethystGitSourceControl.AccessSettings().SaveSettings();
		AmethystGitSourceControl.GetProvider().UpdateSettings();
		return UserName;
	}
	else
	{
		return FText::FromString(LFSUserName);
	}
}

void SAmethystGitSourceControlSettings::OnCheckedInitialCommit(ECheckBoxState NewCheckedState)
{
	bAutoInitialCommit = (NewCheckedState == ECheckBoxState::Checked);
}

bool SAmethystGitSourceControlSettings::GetAutoInitialCommit() const
{
	return bAutoInitialCommit;
}

void SAmethystGitSourceControlSettings::OnInitialCommitMessageCommitted(const FText& InText, ETextCommit::Type InCommitType)
{
	InitialCommitMessage = InText;
}

FText SAmethystGitSourceControlSettings::GetInitialCommitMessage() const
{
	return InitialCommitMessage;
}

void SAmethystGitSourceControlSettings::OnRemoteUrlCommitted(const FText& InText, ETextCommit::Type InCommitType)
{
	RemoteUrl = InText;
}

FText SAmethystGitSourceControlSettings::GetRemoteUrl() const
{
	return RemoteUrl;
}

#undef LOCTEXT_NAMESPACE
#pragma pop_macro("GetUserName")
