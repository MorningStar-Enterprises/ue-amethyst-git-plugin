// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitSourceControlOperations.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Implements checkout, submission, synchronization and other revision control operations.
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
 * @file AmethystGitSourceControlOperations.cpp
 * @brief Implements checkout, submission, synchronization and other revision control operations.
 */

/**
 * @file AmethystGitSourceControlOperations.cpp
 * @brief Implements operations for status, staging, locking and conflict resolution.
 */

#include "Operations/AmethystGitSourceControlOperations.h"
#include "Misc/EngineVersionComparison.h"
#include "Lfs/AmethystGitLockedFilesCache.h"
#include "Lfs/AmethystGitSubmittedLocks.h"
#include "Lfs/AmethystGitVerifiedLocks.h"
#include "Provider/AmethystGitSourceControlChangelistState.h"

#include "Misc/Paths.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "Modules/ModuleManager.h"
#include "SourceControlOperations.h"
#include "ISourceControlModule.h"
#include "AmethystGitSourceControlModule.h"
#include "Operations/AmethystGitSourceControlCommand.h"
#include "AmethystGitSourceControlUtils.h"
#include "Repository/AmethystGitRepository.h"
#include "SourceControlHelpers.h"
#include "SourceControlOperations.h"
#include "Repository/AmethystGitConflictStages.h"
#include "Misc/FileHelper.h"
#include "Memory/SharedBuffer.h"
#include "Logging/MessageLog.h"
#include "Misc/MessageDialog.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "GenericPlatform/GenericPlatformFile.h"
#if ENGINE_MAJOR_VERSION >= 5
#include "HAL/PlatformFileManager.h"
#else
#include "HAL/PlatformFilemanager.h"
#endif

#include <thread>

#define LOCTEXT_NAMESPACE "AmethystGitSourceControl"

FName FAmethystGitConnectWorker::GetName() const
{
	return "Connect";
}

bool FAmethystGitConnectWorker::Execute(FAmethystGitSourceControlCommand& InCommand)
{
	// Local repositories only require successful discovery. Validate configured remotes separately.
	check(InCommand.Operation->GetName() == GetName());
	TSharedRef<FConnect, ESPMode::ThreadSafe> Operation = StaticCastSharedRef<FConnect>(InCommand.Operation);

	// Skip login operations, since Git does not have to login.
	// It's not a big deal for async commands though, so let those go through.
	// More information: this is a heuristic for cases where UE is trying to create
	// a valid Perforce connection as a side effect for the connect worker. For Git,
	// the connect worker has no side effects. It is simply a query to retrieve information
	// to be displayed to the user, like in the revision control settings or on init.
	// Therefore, there is no need for synchronously establishing a connection if not there.
	if (InCommand.Concurrency == EConcurrency::Synchronous)
	{
		InCommand.bCommandSuccessful = true;
		return true;
	}

	// Check Git availability
	// We already know that Git is available if PathToGitBinary is not empty, since it is validated then.
	if (InCommand.PathToGitBinary.IsEmpty())
	{
		const FText& NotFound = LOCTEXT(
			"GitNotFound", "Failed to enable Git revision control. You need to install Git and ensure the plugin has a valid path to the git executable.");
		InCommand.ResultInfo.ErrorMessages.Add(NotFound.ToString());
		Operation->SetErrorText(NotFound);
		InCommand.bCommandSuccessful = false;
		return false;
	}

	bool bHasRemote = false;
	if (!AmethystGitSourceControlUtils::QueryRemotes(InCommand.PathToGitBinary, InCommand.PathToRepositoryRoot, bHasRemote, InCommand.ResultInfo.ErrorMessages))
	{
		Operation->SetErrorText(LOCTEXT("GitRepositoryFailed", "Could not inspect the Git repository."));
		InCommand.bCommandSuccessful = false;
		return false;
	}
	if (!bHasRemote)
	{
		InCommand.bCommandSuccessful = true;
		return true;
	}

	TArray<FString> InfoMessages;
	TArray<FString> ErrorMessages;
	InCommand.bCommandSuccessful = AmethystGitSourceControlUtils::RunCommand(
		TEXT("ls-remote"),
		InCommand.PathToGitBinary,
		InCommand.PathToRepositoryRoot,
		FAmethystGitSourceControlModule::GetEmptyStringArray(),
		FAmethystGitSourceControlModule::GetEmptyStringArray(),
		InfoMessages,
		ErrorMessages);
	if (!InCommand.bCommandSuccessful)
	{
		const FText& NotFound =
			LOCTEXT("GitRemoteFailed", "Failed Git remote connection. Ensure your repo is initialized, and check your connection to the Git host.");
		InCommand.ResultInfo.ErrorMessages.Add(NotFound.ToString());
		Operation->SetErrorText(NotFound);
	}

	return InCommand.bCommandSuccessful;
}

bool FAmethystGitConnectWorker::UpdateStates() const
{
	return false;
}

FName FAmethystGitCheckOutWorker::GetName() const
{
	return "CheckOut";
}

bool FAmethystGitCheckOutWorker::Execute(FAmethystGitSourceControlCommand& InCommand)
{
	// If we have nothing to process, exit immediately
	if (InCommand.Files.Num() == 0)
	{
		return true;
	}

	check(InCommand.Operation->GetName() == GetName());

	if (!InCommand.bUsingGitLfsLocking)
	{
		InCommand.bCommandSuccessful = false;
		return InCommand.bCommandSuccessful;
	}

	// lock files: execute the LFS command on relative filenames
	const TArray<FString>& RelativeFiles = AmethystGitSourceControlUtils::RelativeFilenames(InCommand.Files, InCommand.PathToGitRoot);

	const TArray<FString>& LockableRelativeFiles = RelativeFiles.FilterByPredicate(AmethystGitSourceControlUtils::IsFileLFSLockable);

	if (LockableRelativeFiles.Num() < 1)
	{
		InCommand.bCommandSuccessful = true;
		return InCommand.bCommandSuccessful;
	}

	using namespace AmethystGitSourceControlUtils;
	const FString& Root = InCommand.PathToGitRoot;
	const FString LockUser = FAmethystGitSourceControlModule::Get().GetProvider().GetLockUser();
	TArray<FString> AbsoluteFiles;
	InCommand.bCommandSuccessful = true;
	// Resolve each batch before advancing. An already-owned lock must not skip later batches.
	constexpr int32 BatchSize = AmethystGitSourceControlConstants::MaxFilesPerBatch;
	for (int32 Start = 0; Start < LockableRelativeFiles.Num(); Start += BatchSize)
	{
		const TArray<FString> Batch(LockableRelativeFiles.GetData() + Start, FMath::Min(BatchSize, LockableRelativeFiles.Num() - Start));
		TArray<FString> Acquired;
		for (const FString& File : Batch)
		{
			Acquired.Add(FPaths::ConvertRelativePathToFull(Root, File));
		}

		TArray<FString> LockErrors;
		if (!RunLFSCommand(TEXT("lock"), Root, InCommand.PathToGitBinary, {}, Batch, InCommand.ResultInfo.InfoMessages, LockErrors))
		{
			// A failed batch can still acquire locks. Only trust authenticated ownership.
			TArray<FString> Rows;
			if (!RunLFSCommand(TEXT("locks"), Root, InCommand.PathToGitBinary, { TEXT("--verify") }, {}, Rows, LockErrors))
			{
				InCommand.ResultInfo.ErrorMessages.Append(LockErrors);
				InCommand.bCommandSuccessful = false;
				break;
			}
			if (!ReconcileCheckoutLocks(Root, Rows, Acquired))
			{
				InCommand.ResultInfo.ErrorMessages.Append(LockErrors);
				InCommand.bCommandSuccessful = false;
			}
		}
		for (const FString& File : Acquired)
		{
			FAmethystGitLockedFilesCache::Get().AddLockedFile(Root, File, LockUser);
		}
		AbsoluteFiles.Append(MoveTemp(Acquired));
		if (!InCommand.bCommandSuccessful)
		{
			break;
		}
	}
	CollectNewStates(AbsoluteFiles, States, EFileState::Unset, ETreeState::Unset, ELockState::Locked);
	for (auto& State : States)
	{
		State.Value.LockUser = LockUser;
	}

	return InCommand.bCommandSuccessful;
}

bool FAmethystGitCheckOutWorker::UpdateStates() const
{
	return AmethystGitSourceControlUtils::UpdateCachedStates(States);
}

static FText ParseCommitResults(const TArray<FString>& InResults)
{
	if (InResults.Num() >= 1)
	{
		const FString& FirstLine = InResults[0];
		return FText::Format(LOCTEXT("CommitMessage", "Committed {0}."), FText::FromString(FirstLine));
	}
	return LOCTEXT("CommitMessageUnknown", "Submitted revision.");
}

FName FAmethystGitCheckInWorker::GetName() const
{
	return "CheckIn";
}

const FText EmptyCommitMsg;

bool FAmethystGitCheckInWorker::Execute(FAmethystGitSourceControlCommand& InCommand)
{
	check(InCommand.Operation->GetName() == GetName());

	TSharedRef<FCheckIn, ESPMode::ThreadSafe> Operation = StaticCastSharedRef<FCheckIn>(InCommand.Operation);

	// Inspect the owning working tree before creating a commit or pushing existing commits.
	const bool bDoCommit = InCommand.Files.Num() > 0;
	bool bHasRemote = false;
	if (!AmethystGitSourceControlUtils::QueryRemotes(InCommand.PathToGitBinary, InCommand.PathToRepositoryRoot, bHasRemote, InCommand.ResultInfo.ErrorMessages))
	{
		InCommand.bCommandSuccessful = false;
		return false;
	}
	// A remote added outside the editor must not turn a local submission into a push.
	const FAmethystGitSourceControlProvider& ActiveProvider = FAmethystGitSourceControlModule::Get().GetProvider();
	if (ActiveProvider.IsLocalOnly() && FPaths::IsSamePath(InCommand.PathToRepositoryRoot, ActiveProvider.GetPathToRepositoryRoot()))
	{
		bHasRemote = false;
	}
	if (!bHasRemote && !bDoCommit)
	{
		InCommand.ResultInfo.ErrorMessages.Add(TEXT("Push requires a configured Git remote."));
		return false;
	}
	const FText& CommitMsg = bDoCommit ? Operation->GetDescription() : EmptyCommitMsg;
	FAmethystGitScopedTempFile CommitMsgFile(CommitMsg);
	if (CommitMsgFile.GetFilename().Len() > 0)
	{
		FAmethystGitSourceControlProvider& Provider = FAmethystGitSourceControlModule::Get().GetProvider();

		if (bDoCommit)
		{
			FString ParamCommitMsgFilename = TEXT("--file=\"");
			ParamCommitMsgFilename += FPaths::ConvertRelativePathToFull(CommitMsgFile.GetFilename());
			ParamCommitMsgFilename += TEXT("\"");
			TArray<FString> CommitParameters{ ParamCommitMsgFilename };
			const TArray<FString>& FilesToCommit = AmethystGitSourceControlUtils::RelativeFilenames(InCommand.Files, InCommand.PathToRepositoryRoot);

			if (!AmethystGitSourceControlUtils::RunCommit(
					InCommand.PathToGitBinary,
					InCommand.PathToRepositoryRoot,
					CommitParameters,
					FilesToCommit,
					InCommand.ResultInfo.InfoMessages,
					InCommand.ResultInfo.ErrorMessages))
			{
				InCommand.bCommandSuccessful = false;
				return false;
			}
			Operation->SetSuccessMessage(ParseCommitResults(InCommand.ResultInfo.InfoMessages));
			const FString& Message = (InCommand.ResultInfo.InfoMessages.Num() > 0) ? InCommand.ResultInfo.InfoMessages[0] : TEXT("");
			UE_LOG(LogSourceControl, Log, TEXT("commit successful: %s"), *Message);
			AmethystGitSourceControlUtils::GetCommitInfo(
				InCommand.PathToGitBinary, InCommand.PathToRepositoryRoot, InCommand.CommitId, InCommand.CommitSummary);
		}

		// Only remote submissions need a list of pending files. Local commits still refresh the cache below.
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION == 0
		// UE 5.0 has no keep-checked-out option on FCheckIn.
		const bool bKeepCheckedOut = false;
#else
		const bool bKeepCheckedOut = bHasRemote && InCommand.bUsingGitLfsLocking && Operation->GetKeepCheckedOut();
#endif
		const FString OutputFormat = bKeepCheckedOut ? TEXT("--name-status") : TEXT("--name-only");
		TArray<FString> DeletedFiles;
		TArray<FString> CommittedFiles;
		FString BranchName;
		bool bDiffSuccess = true;
		if (bHasRemote && AmethystGitSourceControlUtils::GetRemoteBranchName(InCommand.PathToGitBinary, InCommand.PathToRepositoryRoot, BranchName))
		{
			TArray<FString> Parameters{ OutputFormat, "--no-renames", FString::Printf(TEXT("%s...HEAD"), *BranchName), "--" };
			bDiffSuccess = AmethystGitSourceControlUtils::RunCommand(
				TEXT("-c core.quotePath=false diff"),
				InCommand.PathToGitBinary,
				InCommand.PathToRepositoryRoot,
				Parameters,
				FAmethystGitSourceControlModule::GetEmptyStringArray(),
				CommittedFiles,
				InCommand.ResultInfo.ErrorMessages);
		}
		else if (bHasRemote)
		{
			// Get all non-remote commits and list out their files
			TArray<FString> Parameters{ OutputFormat, "--no-renames", "--pretty=", "HEAD", "--not", "--remotes=origin", "--" };
			bDiffSuccess = AmethystGitSourceControlUtils::RunCommand(
				TEXT("-c core.quotePath=false log"),
				InCommand.PathToGitBinary,
				InCommand.PathToRepositoryRoot,
				Parameters,
				FAmethystGitSourceControlModule::GetEmptyStringArray(),
				CommittedFiles,
				InCommand.ResultInfo.ErrorMessages);
			if (!bKeepCheckedOut)
			{
				CommittedFiles = TSet<FString>{ CommittedFiles }.Array();
			}
		}

		if (bDiffSuccess && bKeepCheckedOut)
		{
			const TArray<FString> Rows = MoveTemp(CommittedFiles);
			bDiffSuccess = AmethystGitSourceControlUtils::ParseSubmittedChanges(Rows, CommittedFiles, DeletedFiles);
			DeletedFiles = AmethystGitSourceControlUtils::AbsoluteFilenames(DeletedFiles, InCommand.PathToRepositoryRoot);
		}

		bool bUnpushedFiles;
		TSet<FString> FilesToCheckIn{ InCommand.Files };
		if (bDiffSuccess)
		{
			// Only push if we have a difference (any commits at all, not just the one we just did)
			bUnpushedFiles = CommittedFiles.Num() > 0;
			CommittedFiles = AmethystGitSourceControlUtils::AbsoluteFilenames(CommittedFiles, InCommand.PathToRepositoryRoot);
			FilesToCheckIn.Append(CommittedFiles.FilterByPredicate(AmethystGitSourceControlUtils::IsFileLFSLockable));
		}
		else
		{
			// Be cautious, try pushing anyway
			bUnpushedFiles = true;
		}

		TArray<FString> PulledFiles;

		// If we have unpushed files, push
		if (bUnpushedFiles)
		{
			TArray<FString> PushParameters{ TEXT("-u"), TEXT("origin"), TEXT("HEAD") };
			InCommand.bCommandSuccessful = AmethystGitSourceControlUtils::RunCommand(
				TEXT("push"),
				InCommand.PathToGitBinary,
				InCommand.PathToRepositoryRoot,
				PushParameters,
				FAmethystGitSourceControlModule::GetEmptyStringArray(),
				InCommand.ResultInfo.InfoMessages,
				InCommand.ResultInfo.ErrorMessages);

			if (!InCommand.bCommandSuccessful)
			{
				// if out of date, pull first, then try again
				bool bWasOutOfDate = false;
				for (const auto& PushError : InCommand.ResultInfo.ErrorMessages)
				{
					if ((PushError.Contains(TEXT("[rejected]")) && (PushError.Contains(TEXT("non-fast-forward")) || PushError.Contains(TEXT("fetch first")))) ||
						PushError.Contains(TEXT("cannot lock ref")))
					{
						// Don't do it during iteration, want to append pull results to InCommand.ResultInfo.ErrorMessages
						bWasOutOfDate = true;
						break;
					}
				}
				if (bWasOutOfDate)
				{
					// Get latest
					const bool bFetched = AmethystGitSourceControlUtils::FetchRemote(
						InCommand.PathToGitBinary,
						InCommand.PathToRepositoryRoot,
						false,
						InCommand.ResultInfo.InfoMessages,
						InCommand.ResultInfo.ErrorMessages);
					if (bFetched)
					{
						// Update local with latest
						const bool bPulled = AmethystGitSourceControlUtils::PullOrigin(
							InCommand.PathToGitBinary,
							InCommand.PathToRepositoryRoot,
							FAmethystGitSourceControlModule::GetEmptyStringArray(),
							PulledFiles,
							InCommand.ResultInfo.InfoMessages,
							InCommand.ResultInfo.ErrorMessages);
						if (bPulled)
						{
							InCommand.bCommandSuccessful = AmethystGitSourceControlUtils::RunCommand(
								TEXT("push"),
								InCommand.PathToGitBinary,
								InCommand.PathToRepositoryRoot,
								PushParameters,
								FAmethystGitSourceControlModule::GetEmptyStringArray(),
								InCommand.ResultInfo.InfoMessages,
								InCommand.ResultInfo.ErrorMessages);
						}
					}

					// Our push still wasn't successful
					if (!InCommand.bCommandSuccessful)
					{
						if (!Provider.bPendingRestart)
						{
							// If it fails, just let the user do it
							FText PushFailMessage(LOCTEXT(
								"GitPush_OutOfDate_Msg",
								"Git Push failed because there are changes you need to pull.\n\n"
								"An attempt was made to pull, but failed, because while the Unreal Editor is "
								"open, files cannot always be updated.\n\n"
								"Please exit the editor, and update the project again."));
							FText PushFailTitle(LOCTEXT("GitPush_OutOfDate_Title", "Git Pull Required"));
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 3
							FMessageDialog::Open(EAppMsgType::Ok, PushFailMessage, PushFailTitle);
#else
							FMessageDialog::Open(EAppMsgType::Ok, PushFailMessage, &PushFailTitle);
#endif
							UE_LOG(LogSourceControl, Log, TEXT("Push failed because we're out of date, prompting user to resolve manually"));
						}
					}
				}
			}
		}
		else
		{
			InCommand.bCommandSuccessful = true;
		}

		// Capture owned locks before evicting deleted states. A retry may have no local state
		// at all, so use the pushed paths and the owning repository's current LFS listing.
		if (bHasRemote && InCommand.bUsingGitLfsLocking)
		{
			TArray<FString> LockedFiles;
			const bool bPushed = bUnpushedFiles && InCommand.bCommandSuccessful;
			const auto QueryLocks = [&InCommand](TArray<FString>& Results)
			{
				return AmethystGitSourceControlUtils::RunLFSCommand(
					TEXT("locks"), InCommand.PathToGitRoot, InCommand.PathToGitBinary, {}, {}, Results, InCommand.ResultInfo.ErrorMessages);
			};
			if (!bDiffSuccess ||
				!AmethystGitSourceControlUtils::CollectSubmittedLocks(
					InCommand.PathToGitRoot, Provider.GetLockUser(), bKeepCheckedOut ? DeletedFiles : CommittedFiles, bPushed, QueryLocks, LockedFiles))
			{
				if (bPushed)
				{
					InCommand.ResultInfo.ErrorMessages.Add(TEXT("Push succeeded, but LFS lock ownership could not be verified. Check git lfs locks."));
				}
			}
			else if (!LockedFiles.IsEmpty())
			{
				const TArray<FString> RelativeFiles = AmethystGitSourceControlUtils::RelativeFilenames(LockedFiles, InCommand.PathToGitRoot);
				if (RelativeFiles.Num() == LockedFiles.Num() &&
					AmethystGitSourceControlUtils::RunLFSCommand(
						TEXT("unlock"),
						InCommand.PathToGitRoot,
						InCommand.PathToGitBinary,
						{},
						RelativeFiles,
						InCommand.ResultInfo.InfoMessages,
						InCommand.ResultInfo.ErrorMessages))
				{
					for (const FString& File : LockedFiles)
					{
						FAmethystGitLockedFilesCache::Get().RemoveLockedFile(InCommand.PathToGitRoot, File);
					}
				}
				else
				{
					InCommand.ResultInfo.ErrorMessages.Add(TEXT("Push succeeded, but some LFS locks may remain. Check git lfs locks."));
				}
			}
		}

		if (bDoCommit && InCommand.bCommandSuccessful)
		{
			// Remove any deleted files from status cache
			TArray<TSharedRef<ISourceControlState, ESPMode::ThreadSafe>> LocalStates;
			Provider.GetState(InCommand.Files, LocalStates, EStateCacheUsage::Use);
			for (const auto& State : LocalStates)
			{
				if (State->IsDeleted())
				{
					Provider.RemoveFileFromCache(State->GetFilename());
				}
			}
		}

		// Collect all the files we touched through the pull update
		if (bUnpushedFiles && PulledFiles.Num())
		{
			FilesToCheckIn.Append(PulledFiles);
		}
		// Before, we added only lockable files from CommittedFiles. But now, we want to update all files, not just lockables.
		FilesToCheckIn.Append(CommittedFiles);

		// now update the status of our files
		TMap<FString, FAmethystGitSourceControlState> UpdatedStates;
		bool bSuccess = AmethystGitSourceControlUtils::RunUpdateStatus(
			InCommand.PathToGitBinary,
			InCommand.PathToRepositoryRoot,
			InCommand.bUsingGitLfsLocking,
			FilesToCheckIn.Array(),
			InCommand.ResultInfo.ErrorMessages,
			UpdatedStates);
		if (bSuccess)
		{
			AmethystGitSourceControlUtils::CollectNewStates(UpdatedStates, States);
		}
		AmethystGitSourceControlUtils::RemoveRedundantErrors(InCommand, TEXT("' is outside repository"));
		return InCommand.bCommandSuccessful;
	}

	InCommand.bCommandSuccessful = false;

	return false;
}

bool FAmethystGitCheckInWorker::UpdateStates() const
{
	return AmethystGitSourceControlUtils::UpdateCachedStates(States);
}

FName FAmethystGitMarkForAddWorker::GetName() const
{
	return "MarkForAdd";
}

bool FAmethystGitMarkForAddWorker::Execute(FAmethystGitSourceControlCommand& InCommand)
{
	// If we have nothing to process, exit immediately
	if (InCommand.Files.Num() == 0)
	{
		return true;
	}

	check(InCommand.Operation->GetName() == GetName());

	InCommand.bCommandSuccessful = AmethystGitSourceControlUtils::RunCommand(
		TEXT("add"),
		InCommand.PathToGitBinary,
		InCommand.PathToRepositoryRoot,
		FAmethystGitSourceControlModule::GetEmptyStringArray(),
		InCommand.Files,
		InCommand.ResultInfo.InfoMessages,
		InCommand.ResultInfo.ErrorMessages);

	if (InCommand.bCommandSuccessful)
	{
		AmethystGitSourceControlUtils::CollectNewStates(InCommand.Files, States, EFileState::Added, ETreeState::Staged);
	}
	else
	{
		TMap<FString, FAmethystGitSourceControlState> UpdatedStates;
		bool bSuccess = AmethystGitSourceControlUtils::RunUpdateStatus(
			InCommand.PathToGitBinary,
			InCommand.PathToRepositoryRoot,
			InCommand.bUsingGitLfsLocking,
			InCommand.Files,
			InCommand.ResultInfo.ErrorMessages,
			UpdatedStates);
		if (bSuccess)
		{
			AmethystGitSourceControlUtils::CollectNewStates(UpdatedStates, States);
		}
		AmethystGitSourceControlUtils::RemoveRedundantErrors(InCommand, TEXT("' is outside repository"));
	}

	return InCommand.bCommandSuccessful;
}

bool FAmethystGitMarkForAddWorker::UpdateStates() const
{
	return AmethystGitSourceControlUtils::UpdateCachedStates(States);
}

FName FAmethystGitDeleteWorker::GetName() const
{
	return "Delete";
}

bool FAmethystGitDeleteWorker::Execute(FAmethystGitSourceControlCommand& InCommand)
{
	// If we have nothing to process, exit immediately
	if (InCommand.Files.Num() == 0)
	{
		return true;
	}

	check(InCommand.Operation->GetName() == GetName());

	InCommand.bCommandSuccessful = AmethystGitSourceControlUtils::RunCommand(
		TEXT("rm"),
		InCommand.PathToGitBinary,
		InCommand.PathToRepositoryRoot,
		FAmethystGitSourceControlModule::GetEmptyStringArray(),
		InCommand.Files,
		InCommand.ResultInfo.InfoMessages,
		InCommand.ResultInfo.ErrorMessages);

	// Revert may have removed the old path from the staged list immediately before
	// redirector cleanup. Refresh the selected paths while the worker owns them.
	TMap<FString, FAmethystGitSourceControlState> UpdatedStates;
	TArray<FString> Diagnostics;
	if (AmethystGitSourceControlUtils::RunUpdateStatus(
			InCommand.PathToGitBinary, InCommand.PathToRepositoryRoot, InCommand.bUsingGitLfsLocking, InCommand.Files, Diagnostics, UpdatedStates, true, true))
	{
		AmethystGitSourceControlUtils::CollectNewStates(UpdatedStates, States);
	}
	else if (InCommand.bCommandSuccessful)
	{
		// A failed refresh must not turn a completed removal into a retry.
		AmethystGitSourceControlUtils::CollectNewStates(InCommand.Files, States, EFileState::Deleted, ETreeState::Staged);
		UE_LOG(LogSourceControl, Warning, TEXT("Could not refresh deleted Git paths: %s"), *FString::Join(Diagnostics, TEXT("\n")));
	}
	if (!InCommand.bCommandSuccessful)
	{
		InCommand.ResultInfo.ErrorMessages.Append(MoveTemp(Diagnostics));
		AmethystGitSourceControlUtils::RemoveRedundantErrors(InCommand, TEXT("' is outside repository"));
	}
	return InCommand.bCommandSuccessful;
}

bool FAmethystGitDeleteWorker::UpdateStates() const
{
	return AmethystGitSourceControlUtils::UpdateCachedStates(States);
}


void GroupFileCommandsForRevert(
	const TArray<FString>& InFiles,
	TArray<FString>& FilesToRemove,
	TArray<FString>& FilesToCheckout,
	TArray<FString>& FilesToReset,
	TArray<FString>& FilesToDelete)
{
	FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
	FAmethystGitSourceControlProvider& Provider = AmethystGitSourceControl.GetProvider();

	TArray<TSharedRef<ISourceControlState, ESPMode::ThreadSafe>> LocalStates;
	Provider.GetState(InFiles, LocalStates, EStateCacheUsage::Use);
	for (const auto& State : LocalStates)
	{
		if (State->IsAdded())
		{
			if (FPaths::FileExists(State->GetFilename()))
			{
				// Git rm won't delete the file because the engine still has it in use, and reset won't work on a file which doesn't exist on disk
				// so we have to delete it ourselves, and then remove it from the index.
				if (USourceControlPreferences::ShouldDeleteNewFilesOnRevert())
				{
					FilesToDelete.Add(State->GetFilename());
					FilesToRemove.Add(State->GetFilename());
				}
				else
				{
					FilesToReset.Add(State->GetFilename());
				}
			}
			else
			{
				// When you delete a file through content browser, UE will send a revert command to allow us to clean up the stage state.
				FilesToRemove.Add(State->GetFilename());
			}
		}
		// Checkout to head will reset the file back to what it is in your current commit, and reset the index.
		else if (State->CanRevert())
		{
			FilesToCheckout.Add(State->GetFilename());
		}
	}
}

bool FAmethystGitRevertUnchangedWorker::SelectCleanFiles(const TArray<FString>& Tracked, const TArray<FString>& Changes, TSet<FString>& Clean)
{
	Clean.Reset();
	for (const FString& Row : Tracked)
	{
		// Lowercase and S entries can hide local edits (assume-unchanged and skip-worktree).
		if (Row.StartsWith(TEXT("H "), ESearchCase::CaseSensitive) && Row.Len() > 2 && Row[2] != '"')
		{
			Clean.Add(Row.Mid(2));
		}
	}
	for (const FString& Row : Changes)
	{
		if (Row.Len() < 4 || Row[2] != ' ' || Row[3] == '"')
		{
			Clean.Reset();
			return false;
		}
		Clean.Remove(Row.Mid(3));
	}
	return true;
}

/**
 * @param[in,out] Command Repository and diagnostics for the current request.
 * @param[in,out] Owned Verified lock IDs, narrowed to clean files before unlock.
 * @return False if Git could not establish a safe selection.
 */
static bool FilterUnchangedLocks(FAmethystGitSourceControlCommand& Command, TMap<FString, FString>& Owned)
{
	if (Owned.IsEmpty())
	{
		return true;
	}
	TArray<FString> Paths;
	Owned.GetKeys(Paths);
	TArray<FString> Tracked, Changes;
	TSet<FString> Clean;
	auto& Errors = Command.ResultInfo.ErrorMessages;
	const FString& Root = Command.PathToGitRoot;
	using namespace AmethystGitSourceControlUtils;
	if (!RunCommand(
			TEXT("-c core.quotePath=false --literal-pathspecs ls-files"), Command.PathToGitBinary, Root, { TEXT("-v"), TEXT("--") }, Paths, Tracked, Errors) ||
		!RunCommand(
			TEXT("-c core.quotePath=false --literal-pathspecs --no-optional-locks status"),
			Command.PathToGitBinary,
			Root,
			{ TEXT("--porcelain=v1"), TEXT("--no-renames"), TEXT("-uall"), TEXT("--") },
			Paths,
			Changes,
			Errors) ||
		!FAmethystGitRevertUnchangedWorker::SelectCleanFiles(Tracked, Changes, Clean))
	{
		Errors.Add(TEXT("Could not verify unchanged files. No locks were released."));
		return false;
	}
	for (auto It = Owned.CreateIterator(); It; ++It)
	{
		FString Relative = It.Key();
		if (!FPaths::FileExists(It.Key()) || !FPaths::MakePathRelativeTo(Relative, *(Root + TEXT("/"))) || !Clean.Contains(Relative))
		{
			It.RemoveCurrent();
		}
	}
	// Disk status cannot see unsaved edits in loaded packages.
	if (!Owned.IsEmpty())
	{
		FAmethystGitSourceControlModule::Get().GetProvider().RunPackageTask(
			[&Owned]()
			{
				for (auto It = Owned.CreateIterator(); It; ++It)
				{
					FString PackageName;
					if (FPackageName::TryConvertFilenameToLongPackageName(It.Key(), PackageName))
					{
						const UPackage* Package = FindPackage(nullptr, *PackageName);
						if (Package && Package->IsDirty())
						{
							It.RemoveCurrent();
						}
					}
				}
			});
	}
	return true;
}

/** Unlock only verified IDs. A replacement lock at the same path belongs to a different operation. */
static bool ReleaseRevertedLocks(FAmethystGitSourceControlCommand& Command, const TArray<FString>& Files)
{
	using namespace AmethystGitSourceControlUtils;
	const FString& Root = Command.PathToGitRoot;
	TArray<FString> Rows;
	TMap<FString, FString> Owned;
	auto& Errors = Command.ResultInfo.ErrorMessages;
	auto& Cache = FAmethystGitLockedFilesCache::Get();
	// The verified text listing propagates the failure and reports authenticated ownership.
	if (!RunLFSCommand(TEXT("locks"), Root, Command.PathToGitBinary, { TEXT("--verify") }, {}, Rows, Errors) || !ParseVerifiedLocks(Root, Files, Rows, Owned))
	{
		Cache.Invalidate(Root);
		Errors.Add(TEXT("Git LFS lock ownership could not be verified. Check git lfs locks."));
		return false;
	}

	if (Command.Operation->GetName() == "RevertUnchanged" && !FilterUnchangedLocks(Command, Owned))
	{
		return false;
	}
	bool bSuccess = true;
	for (const auto& Lock : Owned)
	{
		TArray<FString> UnlockErrors;
		if (RunLFSCommand(
				TEXT("unlock"), Root, Command.PathToGitBinary, { TEXT("--id=") + Lock.Value }, {}, Command.ResultInfo.InfoMessages, UnlockErrors, Lock.Key))
		{
			Cache.RemoveLockedFile(Root, Lock.Key);
		}
		else
		{
			Errors.Append(UnlockErrors);
			Errors.Add(FString::Printf(TEXT("Git LFS could not release the lock on '%s'."), *Lock.Key));
			bSuccess = false;
		}
	}
	Cache.Invalidate(Root);
	return bSuccess;
}

FName FAmethystGitRevertUnchangedWorker::GetName() const
{
	return "RevertUnchanged";
}

bool FAmethystGitRevertUnchangedWorker::Execute(FAmethystGitSourceControlCommand& InCommand)
{
	if (InCommand.Files.IsEmpty() || !InCommand.bUsingGitLfsLocking)
	{
		return true;
	}
	InCommand.bCommandSuccessful = ReleaseRevertedLocks(InCommand, InCommand.Files);
	TMap<FString, FAmethystGitSourceControlState> Updated;
	if (!AmethystGitSourceControlUtils::RunUpdateStatus(
			InCommand.PathToGitBinary, InCommand.PathToRepositoryRoot, true, InCommand.Files, InCommand.ResultInfo.ErrorMessages, Updated))
	{
		return false;
	}
	AmethystGitSourceControlUtils::CollectNewStates(Updated, States);
	return InCommand.bCommandSuccessful;
}

FName FAmethystGitRevertWorker::GetName() const
{
	return "Revert";
}

bool FAmethystGitRevertWorker::Execute(FAmethystGitSourceControlCommand& InCommand)
{
	InCommand.bCommandSuccessful = true;

	const bool bSoftRevert = StaticCastSharedRef<FRevert>(InCommand.Operation)->IsSoftRevert();
	const bool bRevertAll = InCommand.Files.IsEmpty();
	if (bSoftRevert)
	{
		// Soft revert releases checkout only. Never run local restore, index or cleanup commands.
		if (bRevertAll)
		{
			InCommand.ResultInfo.ErrorMessages.Add(TEXT("Soft revert requires an explicit file selection."));
			return false;
		}
		if (!InCommand.bUsingGitLfsLocking)
		{
			return true;
		}
	}
	else if (bRevertAll)
	{
		TArray<FString> Params;
		Params.Add(TEXT("--hard"));
		InCommand.bCommandSuccessful &= AmethystGitSourceControlUtils::RunCommand(
			TEXT("reset"),
			InCommand.PathToGitBinary,
			InCommand.PathToRepositoryRoot,
			Params,
			FAmethystGitSourceControlModule::GetEmptyStringArray(),
			InCommand.ResultInfo.InfoMessages,
			InCommand.ResultInfo.ErrorMessages);

		Params.Reset(2);
		Params.Add(TEXT("-f")); // force
		Params.Add(TEXT("-d")); // remove directories
		InCommand.bCommandSuccessful &= AmethystGitSourceControlUtils::RunCommand(
			TEXT("clean"),
			InCommand.PathToGitBinary,
			InCommand.PathToRepositoryRoot,
			Params,
			FAmethystGitSourceControlModule::GetEmptyStringArray(),
			InCommand.ResultInfo.InfoMessages,
			InCommand.ResultInfo.ErrorMessages);
	}
	else
	{
		TArray<FString> FilesToRemove;
		TArray<FString> FilesToCheckout;
		TArray<FString> FilesToReset;
		TArray<FString> FilesToDelete;
		GroupFileCommandsForRevert(InCommand.Files, FilesToRemove, FilesToCheckout, FilesToReset, FilesToDelete);

		// Verify we haven't missed performing an operation on any file passed on for revert
		if (FilesToRemove.Num() + FilesToCheckout.Num() + FilesToReset.Num() != InCommand.Files.Num())
		{
			InCommand.ResultInfo.ErrorMessages.Add(TEXT("Cannot determine the revert action for every requested file. Refresh revision control status."));
			return false;
		}

		for (const FString& FileName : FilesToDelete)
		{
			bool RequireExists = true;
			bool EvenReadOnly = true;
			if (!IFileManager::Get().Delete(*FileName, RequireExists, EvenReadOnly))
			{
				InCommand.ResultInfo.ErrorMessages.Add(FString::Printf(TEXT("Could not remove '%s' during revert."), *FileName));
				return false;
			}
		}
		if (FilesToReset.Num() > 0)
		{
			InCommand.bCommandSuccessful &= AmethystGitSourceControlUtils::RunCommand(
				TEXT("reset"),
				InCommand.PathToGitBinary,
				InCommand.PathToRepositoryRoot,
				FAmethystGitSourceControlModule::GetEmptyStringArray(),
				FilesToReset,
				InCommand.ResultInfo.InfoMessages,
				InCommand.ResultInfo.ErrorMessages);
		}
		if (FilesToRemove.Num() > 0)
		{
			// "Added" files that have been deleted needs to be removed from revision control
			InCommand.bCommandSuccessful &= AmethystGitSourceControlUtils::RunCommand(
				TEXT("rm"),
				InCommand.PathToGitBinary,
				InCommand.PathToRepositoryRoot,
				FAmethystGitSourceControlModule::GetEmptyStringArray(),
				FilesToRemove,
				InCommand.ResultInfo.InfoMessages,
				InCommand.ResultInfo.ErrorMessages);
		}
		if (FilesToCheckout.Num() > 0)
		{
			// HEAD param allows us to re-pull files which have been deleted.
			TArray<FString> Params;
			Params.Add(TEXT("HEAD"));
			// Checkout back to the last commit for any modified files.
			InCommand.bCommandSuccessful &= AmethystGitSourceControlUtils::RunCommand(
				TEXT("checkout"),
				InCommand.PathToGitBinary,
				InCommand.PathToRepositoryRoot,
				Params,
				FilesToCheckout,
				InCommand.ResultInfo.InfoMessages,
				InCommand.ResultInfo.ErrorMessages);
		}
	}

	// Only a full repository revert can expand the selection to every cached file.
	const TArray<FString>& RequestedReverts = bRevertAll ? FAmethystGitSourceControlModule::Get().GetProvider().GetFilesInCache() : InCommand.Files;
	if (RequestedReverts.IsEmpty())
	{
		// Revert All can finish before the editor has cached any files.
		return InCommand.bCommandSuccessful;
	}
	if (InCommand.bUsingGitLfsLocking && InCommand.bCommandSuccessful)
	{
		InCommand.bCommandSuccessful = ReleaseRevertedLocks(InCommand, RequestedReverts);
	}

	// now update the status of our files
	TMap<FString, FAmethystGitSourceControlState> UpdatedStates;
	TArray<FString> StatusErrors;
	const bool bSuccess = AmethystGitSourceControlUtils::RunUpdateStatus(
		InCommand.PathToGitBinary,
		InCommand.PathToRepositoryRoot,
		InCommand.bUsingGitLfsLocking,
		RequestedReverts,
		StatusErrors,
		UpdatedStates,
		/*bRefreshChangelists=*/false);
	InCommand.ResultInfo.ErrorMessages.Append(StatusErrors);
	if (bSuccess)
	{
		AmethystGitSourceControlUtils::CollectNewStates(UpdatedStates, States);
	}
	AmethystGitSourceControlUtils::RemoveRedundantErrors(InCommand, TEXT("' is outside repository"));

	return InCommand.bCommandSuccessful && bSuccess;
}

bool FAmethystGitRevertWorker::UpdateStates() const
{
	if (!AmethystGitSourceControlUtils::UpdateCachedStates(States))
	{
		return false;
	}
#if ENGINE_MAJOR_VERSION == 5
	// The editor keeps separate lists and per-file staging metadata. Only remove
	// entries confirmed clean by Git, even if a subsequent LFS unlock failed.
	auto& Provider = FAmethystGitSourceControlModule::Get().GetProvider();
	TSet<FString> Clean;
	for (const auto& Pair : States)
	{
		if (Pair.Value.TreeState == ETreeState::Unmodified || Pair.Value.TreeState == ETreeState::NotInRepo)
		{
			Clean.Add(Pair.Key);
			Provider.GetStateInternal(Pair.Key)->Changelist.Reset();
		}
	}
	if (!Clean.IsEmpty())
	{
		const auto IsClean = [&Clean](const FSourceControlStateRef& State)
		{
			return Clean.Contains(State->GetFilename());
		};
		Provider.GetStateInternal(FAmethystGitSourceControlChangelist::WorkingChangelist)->Files.RemoveAll(IsClean);
		Provider.GetStateInternal(FAmethystGitSourceControlChangelist::StagedChangelist)->Files.RemoveAll(IsClean);
	}
#endif
	return true;
}

FName FAmethystGitSyncWorker::GetName() const
{
	return "Sync";
}

bool FAmethystGitSyncWorker::Execute(FAmethystGitSourceControlCommand& InCommand)
{
	if (FAmethystGitSourceControlModule::Get().GetProvider().IsLocalOnly())
	{
		InCommand.ResultInfo.ErrorMessages.Add(TEXT("Sync requires a configured Git remote."));
		return false;
	}
	TArray<FString> Results;
	const bool bFetched = AmethystGitSourceControlUtils::FetchRemote(
		InCommand.PathToGitBinary, InCommand.PathToRepositoryRoot, false, InCommand.ResultInfo.InfoMessages, InCommand.ResultInfo.ErrorMessages);
	if (!bFetched)
	{
		return false;
	}

	InCommand.bCommandSuccessful = AmethystGitSourceControlUtils::PullOrigin(
		InCommand.PathToGitBinary, InCommand.PathToRepositoryRoot, InCommand.Files, InCommand.Files, Results, InCommand.ResultInfo.ErrorMessages);

	// now update the status of our files
	TMap<FString, FAmethystGitSourceControlState> UpdatedStates;
	const bool bSuccess = AmethystGitSourceControlUtils::RunUpdateStatus(
		InCommand.PathToGitBinary,
		InCommand.PathToRepositoryRoot,
		InCommand.bUsingGitLfsLocking,
		InCommand.Files,
		InCommand.ResultInfo.ErrorMessages,
		UpdatedStates);
	if (bSuccess)
	{
		AmethystGitSourceControlUtils::CollectNewStates(UpdatedStates, States);
	}
	AmethystGitSourceControlUtils::RemoveRedundantErrors(InCommand, TEXT("' is outside repository"));
	AmethystGitSourceControlUtils::GetCommitInfo(InCommand.PathToGitBinary, InCommand.PathToRepositoryRoot, InCommand.CommitId, InCommand.CommitSummary);

	return InCommand.bCommandSuccessful;
}

bool FAmethystGitSyncWorker::UpdateStates() const
{
	return AmethystGitSourceControlUtils::UpdateCachedStates(States);
}

FName FAmethystGitFetch::GetName() const
{
	return "Fetch";
}

FText FAmethystGitFetch::GetInProgressString() const
{
	if (bUpdateStatus)
	{
		return LOCTEXT("AmethystRefreshStatus", "Refreshing revision control status...");
	}
	return LOCTEXT("AmethystFetch", "Fetching from remote origin...");
}

FName FAmethystGitFetchWorker::GetName() const
{
	return "Fetch";
}

bool FAmethystGitFetchWorker::Execute(FAmethystGitSourceControlCommand& InCommand)
{
	const bool bLocalOnly = FAmethystGitSourceControlModule::Get().GetProvider().IsLocalOnly();
	InCommand.bCommandSuccessful = bLocalOnly ||
		AmethystGitSourceControlUtils::FetchRemote(
									   InCommand.PathToGitBinary,
									   InCommand.PathToRepositoryRoot,
									   InCommand.bUsingGitLfsLocking,
									   InCommand.ResultInfo.InfoMessages,
									   InCommand.ResultInfo.ErrorMessages);
	if (!InCommand.bCommandSuccessful)
	{
		return false;
	}

	check(InCommand.Operation->GetName() == GetName());
	TSharedRef<FAmethystGitFetch, ESPMode::ThreadSafe> Operation = StaticCastSharedRef<FAmethystGitFetch>(InCommand.Operation);

	if (Operation->bUpdateStatus)
	{
		// Now update the status of all our files
		const TArray<FString> ProjectDirs = AmethystGitSourceControlUtils::GetSourceControlledAssetPaths();

		TMap<FString, FAmethystGitSourceControlState> UpdatedStates;
		InCommand.bCommandSuccessful = AmethystGitSourceControlUtils::RunUpdateStatus(
			InCommand.PathToGitBinary,
			InCommand.PathToRepositoryRoot,
			InCommand.bUsingGitLfsLocking,
			ProjectDirs,
			InCommand.ResultInfo.ErrorMessages,
			UpdatedStates);
		AmethystGitSourceControlUtils::RemoveRedundantErrors(InCommand, TEXT("' is outside repository"));
		if (InCommand.bCommandSuccessful)
		{
			AmethystGitSourceControlUtils::CollectNewStates(UpdatedStates, States);
		}
	}

	return InCommand.bCommandSuccessful;
}

bool FAmethystGitFetchWorker::UpdateStates() const
{
	return AmethystGitSourceControlUtils::UpdateCachedStates(States);
}

FName FAmethystGitUpdateStatusWorker::GetName() const
{
	return "UpdateStatus";
}

bool FAmethystGitUpdateStatusWorker::Execute(FAmethystGitSourceControlCommand& InCommand)
{
	check(InCommand.Operation->GetName() == GetName());

	TSharedRef<FUpdateStatus, ESPMode::ThreadSafe> Operation = StaticCastSharedRef<FUpdateStatus>(InCommand.Operation);

	if (InCommand.Files.Num() > 0)
	{
		TMap<FString, FAmethystGitSourceControlState> UpdatedStates;
		InCommand.bCommandSuccessful = AmethystGitSourceControlUtils::RunUpdateStatus(
			InCommand.PathToGitBinary,
			InCommand.PathToRepositoryRoot,
			InCommand.bUsingGitLfsLocking,
			InCommand.Files,
			InCommand.ResultInfo.ErrorMessages,
			UpdatedStates,
			/*bRefreshChangelists=*/true,
			/*bPreparedFiles=*/true);
		AmethystGitSourceControlUtils::RemoveRedundantErrors(InCommand, TEXT("' is outside repository"));
		if (InCommand.bCommandSuccessful && !InCommand.IsCanceled())
		{
			AmethystGitSourceControlUtils::CollectNewStates(UpdatedStates, States);
			if (Operation->ShouldUpdateHistory())
			{
				for (const auto& State : UpdatedStates)
				{
					if (InCommand.IsCanceled())
					{
						return false;
					}
					if (State.Value.IsIgnored())
					{
						continue;
					}
					const FString& File = State.Key;
					TAmethystGitSourceControlHistory History;

					// Get the history of the file in the current branch
					InCommand.bCommandSuccessful &= AmethystGitSourceControlUtils::RunGetHistory(
						InCommand.PathToGitBinary, InCommand.PathToRepositoryRoot, File, InCommand.ResultInfo.ErrorMessages, History);
					Histories.Add(*File, History);
				}
			}
		}
	}
	else
	{
		// no path provided: only update the status of assets in Content/ directory and also Config files
		const TArray<FString> ProjectDirs = AmethystGitSourceControlUtils::GetSourceControlledAssetPaths();

		TMap<FString, FAmethystGitSourceControlState> UpdatedStates;
		InCommand.bCommandSuccessful = AmethystGitSourceControlUtils::RunUpdateStatus(
			InCommand.PathToGitBinary,
			InCommand.PathToRepositoryRoot,
			InCommand.bUsingGitLfsLocking,
			ProjectDirs,
			InCommand.ResultInfo.ErrorMessages,
			UpdatedStates);
		AmethystGitSourceControlUtils::RemoveRedundantErrors(InCommand, TEXT("' is outside repository"));
		if (InCommand.bCommandSuccessful && !InCommand.IsCanceled())
		{
			AmethystGitSourceControlUtils::CollectNewStates(UpdatedStates, States);
		}
	}

	if (InCommand.IsCanceled())
	{
		return false;
	}
	AmethystGitSourceControlUtils::GetCommitInfo(InCommand.PathToGitBinary, InCommand.PathToRepositoryRoot, InCommand.CommitId, InCommand.CommitSummary);

	// don't use the ShouldUpdateModifiedState() hint here as it is specific to Perforce: the above normal Git status has already told us this information (like Git and Mercurial)

	return InCommand.bCommandSuccessful;
}

bool FAmethystGitUpdateStatusWorker::UpdateStates() const
{
	bool bUpdated = AmethystGitSourceControlUtils::UpdateCachedStates(States);

	FAmethystGitSourceControlModule& AmethystGitSourceControl = FModuleManager::GetModuleChecked<FAmethystGitSourceControlModule>("AmethystGitSourceControl");
	FAmethystGitSourceControlProvider& Provider = AmethystGitSourceControl.GetProvider();
	const bool bUsingGitLfsLocking = Provider.UsesCheckout();

	const FDateTime Now = bUsingGitLfsLocking ? FDateTime::Now() : FDateTime::MinValue();

	// add history, if any
	for (const auto& History : Histories)
	{
		TSharedRef<FAmethystGitSourceControlState, ESPMode::ThreadSafe> State = Provider.GetStateInternal(History.Key);
		State->History = History.Value;
		State->TimeStamp = Now;
		bUpdated = true;
	}

	return bUpdated;
}

FName FAmethystGitCopyWorker::GetName() const
{
	return "Copy";
}

bool FAmethystGitCopyWorker::Execute(FAmethystGitSourceControlCommand& InCommand)
{
	using namespace AmethystGitSourceControlUtils;
	if (InCommand.Operation->GetName() == "AmethystStageRename")
	{
		return StageRenames(InCommand, StaticCastSharedRef<FAmethystGitStageRename>(InCommand.Operation)->Moves, States);
	}
	if (InCommand.Files.Num() != 2)
	{
		return false;
	}
	const FString& Destination = InCommand.Files[1];
	if (!FPaths::FileExists(Destination))
	{
		InCommand.ResultInfo.ErrorMessages.Add(FString::Printf(TEXT("Copy destination was not saved: %s"), *Destination));
		return false;
	}
	const TArray<FString> Paths{ Destination };
	if (!RunCommand(
			TEXT("--literal-pathspecs add"),
			InCommand.PathToGitBinary,
			InCommand.PathToRepositoryRoot,
			{ TEXT("--") },
			Paths,
			InCommand.ResultInfo.InfoMessages,
			InCommand.ResultInfo.ErrorMessages))
	{
		return false;
	}
	CollectNewStates({ Destination }, States, EFileState::Added, ETreeState::Staged);
	return true;
}

bool FAmethystGitCopyWorker::UpdateStates() const
{
	return AmethystGitSourceControlUtils::UpdateCachedStates(States);
}

FName FAmethystGitDownloadFileWorker::GetName() const
{
	return "DownloadFile";
}

bool FAmethystGitDownloadFileWorker::Execute(FAmethystGitSourceControlCommand& InCommand)
{
	using namespace AmethystGitSourceControlUtils;
	check(InCommand.Operation->GetName() == GetName());
	const auto Operation = StaticCastSharedRef<FDownloadFile>(InCommand.Operation);
	const FString Directory = Operation->GetTargetDirectory();
	const auto Fail = [&](const FString& Reason)
	{
#if !UE_VERSION_OLDER_THAN(5, 6, 0)
		if (!Operation->ShouldLogErrors())
		{
			return false;
		}
#endif
		InCommand.ResultInfo.ErrorMessages.Add(Reason);
		return false;
	};

	if (InCommand.Files.IsEmpty())
	{
		return Fail(TEXT("Expected a conflict file and blob ID."));
	}

	TSet<FString> Outputs;
	for (const FString& Request : InCommand.Files)
	{
		FString File;
		FString Id;
		FAmethystGitConflictStages Stages;
		// Check the live index, since the conflict may have changed since the UI opened.
		if (!SplitConflictRequest(Request, File, Id) || !ReadConflictStages(InCommand.PathToGitBinary, InCommand.PathToRepositoryRoot, File, Stages) ||
			!FPaths::IsSamePath(File, InCommand.PathToRepositoryRoot / Stages.Filename) ||
			(Id != Stages.BaseId && Id != Stages.TheirsId && Id != Stages.OursId))
		{
			return Fail(FString::Printf(TEXT("No matching Git conflict revision for '%s'."), *Request));
		}

		TArray<uint8> Bytes;
		if (!ReadRevisionBytes(InCommand.PathToGitBinary, InCommand.PathToRepositoryRoot, Id, Stages.Filename, Bytes))
		{
			return Fail(FString::Printf(TEXT("Could not extract Git conflict revision '%s'."), *Request));
		}

		if (Directory.IsEmpty())
		{
#if UE_VERSION_OLDER_THAN(5, 3, 0)
			Operation->AddFileData(Request, MakeSharedBufferFromArray(MoveTemp(Bytes)));
#else
			Operation->__Internal_AddFileData(Request, MakeSharedBufferFromArray(MoveTemp(Bytes)));
#endif
			continue;
		}

		// MergeUtils moves this exact filename (including #revision) to its own temporary package.
		const FString Output = Directory / FPaths::GetCleanFilename(Request);
		if (Outputs.Contains(Output) || !IFileManager::Get().MakeDirectory(*Directory, true))
		{
			return Fail(FString::Printf(TEXT("Invalid or duplicate Git conflict destination '%s'."), *Output));
		}

		const FString Temporary = FPaths::CreateTempFilename(*Directory);
		if (!FFileHelper::SaveArrayToFile(Bytes, *Temporary) || !IFileManager::Get().Move(*Output, *Temporary, true))
		{
			IFileManager::Get().Delete(*Temporary);
			return Fail(FString::Printf(TEXT("Could not write Git conflict revision to '%s'."), *Output));
		}
		Outputs.Add(Output);
	}
	return true;
}

FName FAmethystGitResolveWorker::GetName() const
{
	return "Resolve";
}

bool FAmethystGitResolveWorker::Execute(class FAmethystGitSourceControlCommand& InCommand)
{
	check(InCommand.Operation->GetName() == GetName());

	// mark the conflicting files as resolved:
	TArray<FString> Results;
	InCommand.bCommandSuccessful = AmethystGitSourceControlUtils::RunCommand(
		TEXT("add"),
		InCommand.PathToGitBinary,
		InCommand.PathToRepositoryRoot,
		FAmethystGitSourceControlModule::GetEmptyStringArray(),
		InCommand.Files,
		Results,
		InCommand.ResultInfo.ErrorMessages);

	// now update the status of our files
	TMap<FString, FAmethystGitSourceControlState> UpdatedStates;
	const bool bSuccess = AmethystGitSourceControlUtils::RunUpdateStatus(
		InCommand.PathToGitBinary,
		InCommand.PathToRepositoryRoot,
		InCommand.bUsingGitLfsLocking,
		InCommand.Files,
		InCommand.ResultInfo.ErrorMessages,
		UpdatedStates);
	AmethystGitSourceControlUtils::RemoveRedundantErrors(InCommand, TEXT("' is outside repository"));
	if (bSuccess)
	{
		AmethystGitSourceControlUtils::CollectNewStates(UpdatedStates, States);
	}

	return InCommand.bCommandSuccessful;
}

bool FAmethystGitResolveWorker::UpdateStates() const
{
	return AmethystGitSourceControlUtils::UpdateCachedStates(States);
}

#if ENGINE_MAJOR_VERSION == 5
FName FAmethystGitMoveToChangelistWorker::GetName() const
{
	return "MoveToChangelist";
}

bool FAmethystGitMoveToChangelistWorker::UpdateStates() const
{
	return true;
}

bool FAmethystGitMoveToChangelistWorker::Execute(FAmethystGitSourceControlCommand& InCommand)
{
	check(InCommand.Operation->GetName() == GetName());

	FAmethystGitSourceControlChangelist DestChangelist = InCommand.Changelist;
	bool bResult = false;
	if (DestChangelist.GetName().Equals(TEXT("Staged")))
	{
		bResult = AmethystGitSourceControlUtils::RunCommand(
			TEXT("add"),
			InCommand.PathToGitBinary,
			InCommand.PathToRepositoryRoot,
			FAmethystGitSourceControlModule::GetEmptyStringArray(),
			InCommand.Files,
			InCommand.ResultInfo.InfoMessages,
			InCommand.ResultInfo.ErrorMessages);
	}
	else if (DestChangelist.GetName().Equals(TEXT("Working")))
	{
		TArray<FString> Parameter;
		Parameter.Add(TEXT("--staged"));
		bResult = AmethystGitSourceControlUtils::RunCommand(
			TEXT("restore"),
			InCommand.PathToGitBinary,
			InCommand.PathToRepositoryRoot,
			Parameter,
			InCommand.Files,
			InCommand.ResultInfo.InfoMessages,
			InCommand.ResultInfo.ErrorMessages);
	}

	if (bResult)
	{
		TMap<FString, FAmethystGitSourceControlState> DummyStates;
		AmethystGitSourceControlUtils::RunUpdateStatus(
			InCommand.PathToGitBinary,
			InCommand.PathToRepositoryRoot,
			InCommand.bUsingGitLfsLocking,
			InCommand.Files,
			InCommand.ResultInfo.InfoMessages,
			DummyStates);
	}
	return bResult;
}

FName FAmethystGitUpdateStagingWorker::GetName() const
{
	return "UpdateChangelistsStatus";
}

bool FAmethystGitUpdateStagingWorker::Execute(FAmethystGitSourceControlCommand& InCommand)
{
	return AmethystGitSourceControlUtils::UpdateChangelistStateByCommand();
}

bool FAmethystGitUpdateStagingWorker::UpdateStates() const
{
	return true;
}
#endif

#undef LOCTEXT_NAMESPACE
