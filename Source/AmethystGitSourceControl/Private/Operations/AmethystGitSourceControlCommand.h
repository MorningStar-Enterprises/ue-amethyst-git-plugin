// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitSourceControlCommand.h
//  Scope        : Amethyst Git Source Control
//  Description  : Carries an operation, cancellation state and results between worker and game threads.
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

// Copyright (c) 2014-2023 Sebastien Rombauts (sebastien.rombauts@gmail.com)
//
// Distributed under the MIT License (MIT) (See accompanying file LICENSE.txt
// or copy at http://opensource.org/licenses/MIT)

/**
 * @file AmethystGitSourceControlCommand.h
 * @brief Carries an operation, cancellation state and results between worker and game threads.
 */

/**
 * @file AmethystGitSourceControlCommand.h
 * @brief Defines the lifetime and results of queued Git work.
 */

#pragma once

#include "AmethystGitSourceControlChangelist.h"
#include "ISourceControlProvider.h"
#include "Misc/IQueuedWork.h"
#include "Async/Future.h"
#include "Runtime/Launch/Resources/Version.h"

/** Accumulated error and info messages for a revision control operation.  */
struct FAmethystGitSourceControlResultInfo
{
	/** Append any messages from another FSourceControlResultInfo, ensuring to keep any already accumulated info. */
	void Append(const FAmethystGitSourceControlResultInfo& InResultInfo)
	{
		InfoMessages.Append(InResultInfo.InfoMessages);
		ErrorMessages.Append(InResultInfo.ErrorMessages);
	}

	/** Info and/or warning message storage */
	TArray<FString> InfoMessages;

	/** Potential error message storage */
	TArray<FString> ErrorMessages;
};


/**
 * Carries one editor operation from dispatch to completion.
 *
 * The command retains the operation and worker while Git runs. It snapshots
 * repository settings at construction so background work can use them
 * without consulting editor widgets.
 */
class FAmethystGitSourceControlCommand : public IQueuedWork
{
public:
	/**
	 * Captures the active provider settings and initializes query tracking.
	 *
	 * @param[in] InOperation Revision control request supplied by Unreal Editor.
	 * @param[in] InWorker Worker selected for this operation by the provider.
	 * @param[in] InOperationCompleteDelegate Optional completion callback.
	 */
	FAmethystGitSourceControlCommand(
		const TSharedRef<class ISourceControlOperation, ESPMode::ThreadSafe>& InOperation,
		const TSharedRef<class IAmethystGitSourceControlWorker, ESPMode::ThreadSafe>& InWorker,
		const FSourceControlOperationComplete& InOperationCompleteDelegate = FSourceControlOperationComplete());

	/**
	 * Validates the selection and resolves the worktree used by the worker.
	 *
	 * @param[in,out] AbsoluteFilePaths Absolute source paths. A copy adds its
	 *                destination before checking the repository boundary.
	 * @return True for an accepted selection. Rejections add diagnostics to ResultInfo.
	 *
	 * @note On UE 5.6 and newer, an AcceptSource branch can arrive before
	 *       the destination is saved. The command clears this validated pair
	 *       so the post-rename callback can stage the saved asset.
	 */
	bool PrepareFiles(TArray<FString>& AbsoluteFilePaths);

	/**
	 * Executes the worker and publishes completion even when a query is canceled.
	 *
	 * @return True if execution succeeded and the request was not canceled.
	 *         The completion flag alone does not indicate success.
	 */
	bool DoWork();

	/**
	 * Tells the queued work that it is being abandoned so that it can do
	 * per object clean up as needed. This will only be called if it is being
	 * abandoned before completion. NOTE: This requires the object to delete
	 * itself using whatever heap it was allocated in.
	 */
	virtual void Abandon() override;

	/**
	 * This method is also used to tell the object to cleanup but not before
	 * the object has finished it's work.
	 */
	virtual void DoThreadedWork() override;

	/** Attempt to cancel the operation */
	void Cancel();

	/** Only status (including history) and changelist queries can be cancelled. */
	bool CanCancel() const;

	/** The innermost cancellable command on this worker thread, never a global process handle. */
	static FAmethystGitSourceControlCommand* GetActiveQuery();
	static bool IsQueryCanceled();

	/** Hold the snapshot until completion wins the race against cancellation. */
	TUniqueFunction<void()> ChangelistSnapshot;

	/** Is the operation canceled? */
	bool IsCanceled() const;

	/** Save any results and call any registered callbacks. */
	ECommandResult::Type ReturnResults();

public:
	/** Path to the Git binary */
	FString PathToGitBinary;

	/** Path to the root of the Unreal revision control repository: usually the ProjectDir */
	FString PathToRepositoryRoot;

	/** Path to the root of the Git repository: can be the ProjectDir itself, or any parent directory (found by the "Connect" operation) */
	FString PathToGitRoot;

	/** Tell if using the Git LFS file Locking workflow */
	bool bUsingGitLfsLocking;

	/** Operation we want to perform - contains outward-facing parameters & results */
	TSharedRef<class ISourceControlOperation, ESPMode::ThreadSafe> Operation;

	/** The object that will actually do the work */
	TSharedRef<class IAmethystGitSourceControlWorker, ESPMode::ThreadSafe> Worker;

	/** Delegate to notify when this operation completes */
	FSourceControlOperationComplete OperationCompleteDelegate;

	/**If true, this command has been processed by the revision control thread*/
	TAtomic<bool> bExecuteProcessed;

private:
	enum class EQueryState : uint8
	{
		Protected,
		Running,
		Cancelled,
		Finished
	};
	TAtomic<EQueryState> QueryState{ EQueryState::Protected };
	bool ExecuteWorker();
	/** Immutable after dispatch. Workers may filter Files concurrently. */
	TSet<FString> CheckoutPaths;

public:
	/** Snapshot the original checkout selection before dispatch. */
	void CaptureCheckoutPaths();

	/**
  * @param[in] Query A synchronous command awaiting dispatch.
  * @return True for a status query that includes a pending checkout path.
  */
	bool OverlapsStatus(const FAmethystGitSourceControlCommand& Query) const;
	/**If true, the revision control command succeeded*/
	bool bCommandSuccessful;

	/** Current Commit full SHA1 */
	FString CommitId;

	/** Current Commit description's Summary */
	FString CommitSummary;

	/** If true, this command will be automatically cleaned up in Tick() */
	bool bAutoDelete;

	/** Wait for previously saved packages before reading or changing the index. */
	TArray<TSharedFuture<bool>> PendingStaging;

	/** Resolve repositories and ignored paths on the execution thread for async operations. */
	bool bPrepareFiles = false;

	/** A filtered selection must never turn into a repository-wide operation. */
	bool bWorkerExecuted = false;

	/** Whether we are running multi-treaded or not*/
	EConcurrency::Type Concurrency;

	/** Files to perform this operation on */
	TArray<FString> Files;

#if ENGINE_MAJOR_VERSION == 5
	/** Changelist to perform this operation on */
	FAmethystGitSourceControlChangelist Changelist;
#endif

	/** Potential error, warning and info message storage */
	FAmethystGitSourceControlResultInfo ResultInfo;

	/** Branch names for status queries */
	TArray<FString> StatusBranchNames;
};
