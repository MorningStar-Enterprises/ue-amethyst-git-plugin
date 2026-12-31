// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitSourceControlProvider.h
//  Scope        : Amethyst Git Source Control
//  Description  : Schedules revision control operations and publishes repository state to the editor.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-26T02:44:21-03:00
//  Modification Date : 2026-12-31T00:21:44-03:00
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
 * @file AmethystGitSourceControlProvider.h
 * @brief Schedules revision control operations and publishes repository state to the editor.
 */

/**
 * @file AmethystGitSourceControlProvider.h
 * @brief Declares the editor provider, its state cache and its command queue.
 */

#pragma once

#include "Misc/EngineVersionComparison.h"
#include "Async/Future.h"
#include "Misc/QueuedThreadPool.h"
#include "Containers/Queue.h"
#include "AmethystGitSourceControlChangelist.h"
#include "ISourceControlProvider.h"
#include "Runtime/Launch/Resources/Version.h"

class IAmethystGitSourceControlWorker;
using FAmethystGitSourceControlWorkerRef = TSharedRef<IAmethystGitSourceControlWorker, ESPMode::ThreadSafe>;
class FAmethystGitSourceControlMenu;

class FAmethystGitSourceControlChangelistState;
class FAmethystGitSourceControlState;

class FAmethystGitSourceControlCommand;

DECLARE_DELEGATE_RetVal(FAmethystGitSourceControlWorkerRef, FGetAmethystGitSourceControlWorker)

/** Parsed Git version and optional vendor-specific suffix. */
struct FGitVersion
{
	int Major;
	int Minor;
	int Patch;
	bool bIsFork;
	FString Fork;
	int ForkMajor;
	int ForkMinor;
	int ForkPatch;

	FGitVersion() : Major(0), Minor(0), Patch(0), bIsFork(false), ForkMajor(0), ForkMinor(0), ForkPatch(0) {}
};

/**
 * Connects Unreal Editor's revision control requests to Git operations.
 *
 * The provider owns the state cache and the queue of commands. The module
 * registers workers by operation name before the editor selects a provider.
 *
 * @note Repository discovery can succeed before the first commit. A local
 *       repository can be available without a reachable remote.
 */
class AMETHYSTGITSOURCECONTROL_API FAmethystGitSourceControlProvider final : public ISourceControlProvider
{
public:
	/**
	 * Discovers Git and installs the editor callbacks used for saves and moves.
	 *
	 * @param[in] bForceConnection Kept for the editor interface. The provider
	 *            does not force a synchronous connection on repeated calls.
	 */
	virtual void Init(bool bForceConnection = true) override;

	/**
	 * Removes editor delegates and drains outstanding work during shutdown.
	 * Repeated calls return immediately once closing has started.
	 */
	virtual void Close() override;
	virtual FText GetStatusText() const override;
	virtual bool IsEnabled() const override;

	/**
	 * Reports whether repository discovery succeeded.
	 *
	 * @return True when the provider found a Git worktree. This check does
	 *         not connect to a remote or validate LFS credentials.
	 */
	virtual bool IsAvailable() const override;
	virtual const FName& GetName(void) const override;
	virtual bool QueryStateBranchConfig(const FString& ConfigSrc, const FString& ConfigDest) override;
	virtual void RegisterStateBranches(const TArray<FString>& BranchNames, const FString& ContentRootIn) override;
	virtual int32 GetStateBranchIndex(const FString& BranchName) const override;

	/**
	 * Appends one cached state per requested file in selection order.
	 *
	 * @param[in] InFiles Paths accepted by the editor's filename helpers.
	 * @param[out] OutState Receives shared state references after existing entries.
	 * @param[in] InStateCacheUsage ForceUpdate requests status for files that
	 *            are not covered by the one-shot refresh suppression cache.
	 * @return Failed when the provider is disabled, otherwise Succeeded after
	 *         appending the states.
	 *
	 * @note Success describes the lookup. A failed refresh can leave earlier
	 *       data in the cache.
	 */
	virtual ECommandResult::Type GetState(
		const TArray<FString>& InFiles, TArray<FSourceControlStateRef>& OutState, EStateCacheUsage::Type InStateCacheUsage) override;
#if ENGINE_MAJOR_VERSION >= 5
	virtual ECommandResult::Type GetState(
		const TArray<FSourceControlChangelistRef>& InChangelists,
		TArray<FSourceControlChangelistStateRef>& OutState,
		EStateCacheUsage::Type InStateCacheUsage) override;
#endif
	virtual TArray<FSourceControlStateRef> GetCachedStateByPredicate(TFunctionRef<bool(const FSourceControlStateRef&)> Predicate) const override;
	virtual FDelegateHandle RegisterSourceControlStateChanged_Handle(const FSourceControlStateChanged::FDelegate& SourceControlStateChanged) override;
	virtual void UnregisterSourceControlStateChanged_Handle(FDelegateHandle Handle) override;
#if ENGINE_MAJOR_VERSION < 5
	virtual ECommandResult::Type Execute(
		const FSourceControlOperationRef& InOperation,
		const TArray<FString>& InFiles,
		EConcurrency::Type InConcurrency = EConcurrency::Synchronous,
		const FSourceControlOperationComplete& InOperationCompleteDelegate = FSourceControlOperationComplete()) override;
	virtual bool CanCancelOperation(const FSourceControlOperationRef& InOperation) const override;
	virtual void CancelOperation(const FSourceControlOperationRef& InOperation) override;
#else
	/**
	 * Dispatches an editor operation with a snapshot of the selected paths.
	 *
	 * @param[in] InOperation Operation whose name selects the registered worker.
	 * @param[in] InChangelist Optional staging or working tree selection.
	 * @param[in] InFiles Selected paths. Empty selections depend on the operation.
	 * @param[in] InConcurrency Whether the caller waits for completion.
	 * @param[in] InOperationCompleteDelegate Optional recipient of the final result.
	 * @return The completed result for synchronous work or the dispatch result
	 *         for asynchronous work. Rejected requests can fail immediately.
	 */
	virtual ECommandResult::Type Execute(
		const FSourceControlOperationRef& InOperation,
		FSourceControlChangelistPtr InChangelist,
		const TArray<FString>& InFiles,
		EConcurrency::Type InConcurrency = EConcurrency::Synchronous,
		const FSourceControlOperationComplete& InOperationCompleteDelegate = FSourceControlOperationComplete()) override;
	virtual bool CanCancelOperation(const FSourceControlOperationRef& InOperation) const override;
	virtual void CancelOperation(const FSourceControlOperationRef& InOperation) override;
#endif
	virtual bool UsesLocalReadOnlyState() const override;
	virtual bool UsesChangelists() const override;
	virtual bool UsesCheckout() const override;
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 1
	virtual bool UsesFileRevisions() const override;
#if ENGINE_MINOR_VERSION >= 8
	virtual TOptional<bool> HasChangesToSync() const override;
	virtual TOptional<bool> HasChangesToCheckIn() const override;
#else
	virtual TOptional<bool> IsAtLatestRevision() const override;
	virtual TOptional<int> GetNumLocalChanges() const override;
#endif
#endif
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 2
	virtual bool AllowsDiffAgainstDepot() const override;
	virtual bool UsesUncontrolledChangelists() const override;
	virtual bool UsesSnapshots() const override;
#endif
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 8
	virtual bool UsesSoftRevertOnDelete() const override;
#endif
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 3
	virtual bool CanExecuteOperation(const FSourceControlOperationRef& InOperation) const override;
	virtual TMap<EStatus, FString> GetStatus() const override;
#endif
	virtual void Tick() override;
	virtual TArray<TSharedRef<class ISourceControlLabel>> GetLabels(const FString& InMatchingSpec) const override;
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 7
	virtual bool GetStateBranchAtIndex(int32 BranchIndex, FString& OutBranchName) const override;
#endif

#if ENGINE_MAJOR_VERSION >= 5
	virtual TArray<FSourceControlChangelistRef> GetChangelists(EStateCacheUsage::Type InStateCacheUsage) override;
#endif

#if SOURCE_CONTROL_WITH_SLATE
	virtual TSharedRef<class SWidget> MakeSettingsWidget() const override;
#endif

	using ISourceControlProvider::Execute;

	/**
	 * Check configuration, else standard paths, and run a Git "version" command to check the availability of the binary.
	 */
	void CheckGitAvailability();

	/** Refresh Git settings from revision control settings */
	void UpdateSettings();

	/**
	 * Find the .git/ repository and check its status.
	 */
	void CheckRepositoryStatus();

	/** Execute a package operation on the game thread before the calling worker continues. */
	void RunPackageTask(TUniqueFunction<void()> Task);

	/** Publish a status snapshot on the game thread without blocking initialization. */
	void PublishChangelists(TUniqueFunction<void()> Apply);

	/** Is git binary found and working. */
	inline bool IsGitAvailable() const { return !bClosing && bGitAvailable; }

	/** Git version for feature checking */
	inline const FGitVersion& GetGitVersion() const { return GitVersion; }

	/** Path to the root of the Unreal revision control repository: usually the ProjectDir */
	inline const FString& GetPathToRepositoryRoot() const { return PathToRepositoryRoot; }

	/** Path to the root of the Git repository: can be the ProjectDir itself, or any parent directory (found by the "Connect" operation) */
	inline const FString& GetPathToGitRoot() const { return PathToGitRoot; }

	/** Gets the path to the Git binary */
	inline const FString& GetGitBinaryPath() const { return PathToGitBinary; }

	/** Git config user.name */
	inline const FString& GetUserName() const { return UserName; }

	/** Git config user.email */
	inline const FString& GetUserEmail() const { return UserEmail; }

	/** Git remote origin url */
	inline const FString& GetRemoteUrl() const { return RemoteUrl; }

	/** @return True if Git successfully enumerated an empty list of remotes. */
	bool IsLocalOnly() const { return bLocalOnly.Load(); }

	inline const FString& GetLockUser() const { return LockUser; }

	/**
	 * @brief Look up or initialize the cached state for one file.
	 *
	 * @param[in] Filename Absolute file path used as the cache key.
	 * @return Cached repository state or a transient unknown state for paths outside the worktree.
	 */
	TSharedRef<FAmethystGitSourceControlState, ESPMode::ThreadSafe> GetStateInternal(const FString& Filename);

#if ENGINE_MAJOR_VERSION == 5

	/**
	 * @brief Look up the cached state for a changelist.
	 *
	 * @param[in] InChangelist Staged or working changelist identifier.
	 * @return Shared changelist state.
	 */
	TSharedRef<FAmethystGitSourceControlChangelistState, ESPMode::ThreadSafe> GetStateInternal(const FAmethystGitSourceControlChangelist& InChangelist);
#endif

	/**
	 * @brief Associate an operation with its worker factory.
	 *
	 * @param[in] InName Operation name used by the editor.
	 * @param[in] InDelegate Factory that creates a worker for each request.
	 */
	void RegisterWorker(const FName& InName, const FGetAmethystGitSourceControlWorker& InDelegate);

	/** Set list of error messages that occurred after last perforce command */
	void SetLastErrors(const TArray<FText>& InErrors);

	/** Get list of error messages that occurred after last perforce command */
	TArray<FText> GetLastErrors() const;

	/** Get number of error messages seen after running last perforce command */
	int32 GetNumLastErrors() const;

	/** Queue a saved, already staged package. Returns whether the request was accepted. */
	bool QueueSavedFile(const FString& Filename);

	/** Remove a named file from the state cache */
	bool RemoveFileFromCache(const FString& Filename);

	/** Get files in cache */
	TArray<FString> GetFilesInCache();

	bool AddFileToIgnoreForceCache(const FString& Filename);

	bool RemoveFileFromIgnoreForceCache(const FString& Filename);

	const FString& GetBranchName() const { return BranchName; }

	const FString& GetRemoteBranchName() const { return RemoteBranchName; }

	TArray<FString> GetStatusBranchNames() const;

	/** Indicates editor binaries are to be updated upon next sync */
	bool bPendingRestart;

#if ENGINE_MAJOR_VERSION >= 5
	uint32 TicksUntilNextForcedUpdate = 0;
#endif

private:
	/** Is git binary found and working. */
	bool bGitAvailable = false;

	/** Is git repository found. */
	bool bGitRepositoryFound = false;
	TAtomic<bool> bLocalOnly{ false };

	/** Is LFS locking enabled? */
	bool bUsingGitLfsLocking = false;

	FString PathToGitBinary;

	FString LockUser;

	/** Critical section for thread safety of error messages that occurred after last perforce command */
	mutable FCriticalSection LastErrorsCriticalSection;

	/** List of error messages that occurred after last perforce command */
	TArray<FText> LastErrors;

	/** Helper function for Execute() */
	TSharedPtr<class IAmethystGitSourceControlWorker, ESPMode::ThreadSafe> CreateWorker(const FName& InOperationName) const;

	/** Helper function for running command synchronously. */
	ECommandResult::Type ExecuteSynchronousCommand(class FAmethystGitSourceControlCommand& InCommand, const FText& Task, bool bSuppressResponseMsg);
	/** Issue a command asynchronously if possible. */
	ECommandResult::Type IssueCommand(class FAmethystGitSourceControlCommand& InCommand, const bool bSynchronous = false);

	/** Output any messages this command holds */
	void OutputCommandMessages(const class FAmethystGitSourceControlCommand& InCommand) const;

	/** Update repository status on Connect and UpdateStatus operations */
	void UpdateRepositoryStatus(const class FAmethystGitSourceControlCommand& InCommand);

	/** Path to the root of the Unreal revision control repository: usually the ProjectDir */
	FString PathToRepositoryRoot;

	/** Path to the root of the Git repository: can be the ProjectDir itself, or any parent directory (found by the "Connect" operation) */
	FString PathToGitRoot;

	/** Git config user.name (from local repository, else globally) */
	FString UserName;

	/** Git config user.email (from local repository, else globally) */
	FString UserEmail;

	/** Name of the current branch */
	FString BranchName;

	/** Name of the current remote branch */
	FString RemoteBranchName;

	/** URL of the "origin" default remote server */
	FString RemoteUrl;

	/** Current Commit full SHA1 */
	FString CommitId;

	/** Current Commit description's Summary */
	FString CommitSummary;

	/** State cache */
	TMap<FString, TSharedRef<class FAmethystGitSourceControlState, ESPMode::ThreadSafe>> StateCache;
#if ENGINE_MAJOR_VERSION == 5
	TMap<FAmethystGitSourceControlChangelist, TSharedRef<class FAmethystGitSourceControlChangelistState, ESPMode::ThreadSafe>> ChangelistsStateCache;
#endif

	/** The currently registered revision control operations */
	TMap<FName, FGetAmethystGitSourceControlWorker> WorkersMap;

	/** Queue for commands given by the main thread */
	TArray<FAmethystGitSourceControlCommand*> CommandQueue;

	/** For notifying when the revision control states in the cache have changed */
	FSourceControlStateChanged OnSourceControlStateChanged;

	/** Git version for feature checking */
	FGitVersion GitVersion;

	/** Revision Control Menu Extension */
	TSharedPtr<FAmethystGitSourceControlMenu> RevisionMenu;

	/**
		Ignore these files when forcing status updates. We add to this list when we've just updated the status already.
		UE's SourceControl has a habit of performing a double status update, immediately after an operation.
	 */
	TArray<FString> IgnoreForceCache;

	/** Array of branch name patterns for status queries */
	TArray<FString> StatusBranchNamePatternsInternal;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FAmethystShutdownTest;
	friend class FAmethystQueryCancelTest;
	friend class FAmethystEarlyCloseTest;
	friend class FAmethystFetchPolicyTest;
	friend class FAmethystExternalStatusTest;
#endif
	bool CanAutoFetch(double Now, bool bCommandlet, bool bUnattended) const;

	void ProcessPackageTasks();
	TQueue<TUniqueFunction<void()>, EQueueMode::Mpsc> PackageTasks;
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION < 4
	// Before UE 5.4, TFuture::Get copies its result. Share the handle, never the captured file states.
	TFuture<TSharedPtr<TUniqueFunction<void()>, ESPMode::ThreadSafe>> Initialization;
#else
	TFuture<TUniqueFunction<void()>> Initialization;
#endif
	/** Queue repository discovery. Only Tick may apply the returned operation on the game thread.
	 * @param Discover Background task that returns the completion callback.
	 */
	void StartInitialization(TUniqueFunction<TUniqueFunction<void()>()> Discover);
	TAtomic<bool> bClosing{ false };
	double NextFetchTime = 0.0;
	FDelegateHandle PreExitHandle;
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 5
	/** Expires when another integration replaces our single-cast project delegate. */
	TWeakPtr<struct FSourceControlProjectInfo> ReconcileProject;
#endif
	/** Match the native project filter to the active provider and LFS locking settings. */
	void RefreshReconcileProject();
	/** Only valid during the synchronous Blueprint merge and its immediate save. */
	TSharedPtr<struct FGitPendingMergeSave> PendingMergeSave;
	bool bCompletingMergeSave = false;
	TOptional<ECommandResult::Type> TryDeferMergeResolve(const FString& File, const FString& Root);
	bool CompleteMergeSave(const FString& Filename, UPackage* Package);
	/** A single writer keeps consecutive saves ordered and independent of the command pool. */
	TUniquePtr<FQueuedThreadPool> StagingPool;
	TMap<FString, TSharedFuture<bool>> PendingStaging;
	FDelegateHandle SavedHandle;
	FDelegateHandle RenamedHandle;
#if UE_VERSION_OLDER_THAN(5, 9, 0)
	/** Map each observed destination to its eligible source until AssetTools finishes the batch. */
	TMap<FSoftObjectPath, FSoftObjectPath> RenameSources;
	FDelegateHandle RegistryRenameHandle;
	uint64 RenameFrame = 0;
#else
	/** Source filenames selected before AssetTools removes staged additions. */
	TSet<FString> RenameSources;
#endif
};
