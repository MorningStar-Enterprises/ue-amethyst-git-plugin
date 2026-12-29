// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitSourceControlOperations.h
//  Scope        : Amethyst Git Source Control
//  Description  : Implements checkout, submission, synchronization and other revision control operations.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-26T02:44:21-03:00
//  Modification Date : 2026-12-29T18:08:53-03:00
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
 * @file AmethystGitSourceControlOperations.h
 * @brief Implements checkout, submission, synchronization and other revision control operations.
 */

#pragma once

#include "CoreMinimal.h"
#include "Operations/IAmethystGitSourceControlWorker.h"
#include "AmethystGitSourceControlState.h"

#include "ISourceControlOperation.h"
#include "SourceControlOperations.h"

/**
 * Internal operation used to fetch from remote
 */
class FAmethystGitFetch : public ISourceControlOperation
{
public:
	// ISourceControlOperation interface
	virtual FName GetName() const override;

	virtual FText GetInProgressString() const override;

	bool bUpdateStatus = false;
};

/** Called when first activated on a project, and then at project load time.
 *  Look for the root directory of the git repository (where the ".git/" subdirectory is located). */
class FAmethystGitConnectWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual ~FAmethystGitConnectWorker() {}
	// IAmethystGitSourceControlWorker interface
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override;

	/** Temporary states for results */
	TMap<const FString, FGitState> States;
};

/** Lock (check-out) a set of files using Git LFS. */
class FAmethystGitCheckOutWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual ~FAmethystGitCheckOutWorker() {}
	// IAmethystGitSourceControlWorker interface
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override;

	/** Temporary states for results */
	TMap<const FString, FGitState> States;
};

/** Commit (check-in) a set of files to the local depot. */
class FAmethystGitCheckInWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual ~FAmethystGitCheckInWorker() {}
	// IAmethystGitSourceControlWorker interface
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override;

	/** Temporary states for results */
	TMap<const FString, FGitState> States;
};

/** Add an untracked file to revision control (so only a subset of the git add command). */
class FAmethystGitMarkForAddWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual ~FAmethystGitMarkForAddWorker() {}
	// IAmethystGitSourceControlWorker interface
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override;

	/** Temporary states for results */
	TMap<const FString, FGitState> States;
};

/** Delete a file and remove it from revision control. */
class FAmethystGitDeleteWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual ~FAmethystGitDeleteWorker() {}
	// IAmethystGitSourceControlWorker interface
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override;

	/** Temporary states for results */
	TMap<const FString, FGitState> States;
};

/** Revert any change to a file to its state on the local depot. */
class FAmethystGitRevertWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual ~FAmethystGitRevertWorker() {}
	// IAmethystGitSourceControlWorker interface
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override;

	/** Temporary states for results */
	TMap<const FString, FGitState> States;
};

/** Release only verified locks on clean, explicitly selected files. */
class FAmethystGitRevertUnchangedWorker final : public FAmethystGitRevertWorker
{
public:
	virtual FName GetName() const override;
	virtual bool Execute(FAmethystGitSourceControlCommand& InCommand) override;

	/**
  * @param[in] Tracked Git ls-files -v rows from the selected paths.
  * @param[in] Changes Porcelain v1 status rows with rename detection disabled.
  * @param[out] Clean Tracked paths with no index or worktree changes.
  * @return False if an ambiguous status row prevents safe selection.
  */
	static bool SelectCleanFiles(const TArray<FString>& Tracked, const TArray<FString>& Changes, TSet<FString>& Clean);
};

/** Git pull --rebase to update branch from its configured remote */
class FAmethystGitSyncWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual ~FAmethystGitSyncWorker() {}
	// IAmethystGitSourceControlWorker interface
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override;

	/** Temporary states for results */
	TMap<const FString, FGitState> States;
};

/** Get revision control status of files on local working copy. */
class FAmethystGitUpdateStatusWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual ~FAmethystGitUpdateStatusWorker() {}
	// IAmethystGitSourceControlWorker interface
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override;

public:
	/** Temporary states for results */
	TMap<const FString, FGitState> States;

	/** Map of filenames to history */
	TMap<FString, TAmethystGitSourceControlHistory> Histories;
};

/** A saved destination and its original path, both absolute. */
struct FAmethystGitRename
{
	FString Source;
	FString Destination;
	bool bStageRedirector = false;
};

/** One AssetTools notification. Only immutable path data crosses the worker boundary. */
class FAmethystGitStageRename final : public FCopy
{
public:
	virtual FName GetName() const override { return TEXT("AmethystStageRename"); }
	TArray<FAmethystGitRename> Moves;
};

/** Stage an ordinary copy or a group of completed editor moves. */
class FAmethystGitCopyWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual ~FAmethystGitCopyWorker() {}
	// IAmethystGitSourceControlWorker interface
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override;

	/** Temporary states for results */
	TMap<const FString, FGitState> States;
};

/** Materialize a conflict revision for Unreal's merge tools without touching the working file. */
class FAmethystGitDownloadFileWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override { return false; }
};

/** git add to mark a conflict as resolved */
class FAmethystGitResolveWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual ~FAmethystGitResolveWorker() {}
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override;

	/** Temporary states for results */
	TMap<const FString, FGitState> States;
};

/** Git push to publish branch for its configured remote */
class FAmethystGitFetchWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual ~FAmethystGitFetchWorker() {}
	// IAmethystGitSourceControlWorker interface
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override;

	/** Temporary states for results */
	TMap<const FString, FGitState> States;
};

#if ENGINE_MAJOR_VERSION == 5
class FAmethystGitMoveToChangelistWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual ~FAmethystGitMoveToChangelistWorker() {}
	// IAmethystGitSourceControlWorker interface
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override;

	/** Temporary states for results */
	TMap<const FString, FGitState> States;
};

class FAmethystGitUpdateStagingWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual ~FAmethystGitUpdateStagingWorker() {}
	// IAmethystGitSourceControlWorker interface
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override;

	/** Temporary states for results */
	TMap<const FString, FGitState> States;
};
#endif
