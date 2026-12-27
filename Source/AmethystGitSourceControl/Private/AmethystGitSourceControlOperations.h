// Copyright (c) 2014-2020 Sebastien Rombauts (sebastien.rombauts@gmail.com)
//
// Distributed under the MIT License (MIT) (See accompanying file LICENSE.txt
// or copy at http://opensource.org/licenses/MIT)

#pragma once

#include "CoreMinimal.h"
#include "IAmethystGitSourceControlWorker.h"
#include "AmethystGitSourceControlState.h"

#include "ISourceControlOperation.h"

/**
 * Internal operation used to fetch from remote
 */
class FGitFetch : public ISourceControlOperation
{
public:
	// ISourceControlOperation interface
	virtual FName GetName() const override;

	virtual FText GetInProgressString() const override;

	bool bUpdateStatus = false;
};

/** Called when first activated on a project, and then at project load time.
 *  Look for the root directory of the git repository (where the ".git/" subdirectory is located). */
class FGitConnectWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual ~FGitConnectWorker() {}
	// IAmethystGitSourceControlWorker interface
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override;

	/** Temporary states for results */
	TMap<const FString, FGitState> States;
};

/** Lock (check-out) a set of files using Git LFS 2. */
class FGitCheckOutWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual ~FGitCheckOutWorker() {}
	// IAmethystGitSourceControlWorker interface
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override;

	/** Temporary states for results */
	TMap<const FString, FGitState> States;
};

/** Commit (check-in) a set of files to the local depot. */
class FGitCheckInWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual ~FGitCheckInWorker() {}
	// IAmethystGitSourceControlWorker interface
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override;

	/** Temporary states for results */
	TMap<const FString, FGitState> States;
};

/** Add an untracked file to revision control (so only a subset of the git add command). */
class FGitMarkForAddWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual ~FGitMarkForAddWorker() {}
	// IAmethystGitSourceControlWorker interface
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override;

	/** Temporary states for results */
	TMap<const FString, FGitState> States;
};

/** Delete a file and remove it from revision control. */
class FGitDeleteWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual ~FGitDeleteWorker() {}
	// IAmethystGitSourceControlWorker interface
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override;

	/** Temporary states for results */
	TMap<const FString, FGitState> States;
};

/** Revert any change to a file to its state on the local depot. */
class FGitRevertWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual ~FGitRevertWorker() {}
	// IAmethystGitSourceControlWorker interface
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override;

	/** Temporary states for results */
	TMap<const FString, FGitState> States;
};

/** Git pull --rebase to update branch from its configured remote */
class FGitSyncWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual ~FGitSyncWorker() {}
	// IAmethystGitSourceControlWorker interface
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override;

	/** Temporary states for results */
	TMap<const FString, FGitState> States;
};

/** Get revision control status of files on local working copy. */
class FGitUpdateStatusWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual ~FGitUpdateStatusWorker() {}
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

/** Copy or Move operation on a single file */
class FGitCopyWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual ~FGitCopyWorker() {}
	// IAmethystGitSourceControlWorker interface
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override;

	/** Temporary states for results */
	TMap<const FString, FGitState> States;
};

/** Materialize a conflict revision for Unreal's merge tools without touching the working file. */
class FGitDownloadFileWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override { return false; }
};

/** git add to mark a conflict as resolved */
class FGitResolveWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual ~FGitResolveWorker() {}
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override;

	/** Temporary states for results */
	TMap<const FString, FGitState> States;
};

/** Git push to publish branch for its configured remote */
class FGitFetchWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual ~FGitFetchWorker() {}
	// IAmethystGitSourceControlWorker interface
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override;

	/** Temporary states for results */
	TMap<const FString, FGitState> States;
};

#if ENGINE_MAJOR_VERSION == 5
class FGitMoveToChangelistWorker : public IAmethystGitSourceControlWorker
{
public:
	virtual ~FGitMoveToChangelistWorker() {}
	// IAmethystGitSourceControlWorker interface
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override;
	
	/** Temporary states for results */
	TMap<const FString, FGitState> States;
};

class FGitUpdateStagingWorker: public IAmethystGitSourceControlWorker
{
public:
	virtual ~FGitUpdateStagingWorker() {}
	// IAmethystGitSourceControlWorker interface
	virtual FName GetName() const override;
	virtual bool Execute(class FAmethystGitSourceControlCommand& InCommand) override;
	virtual bool UpdateStates() const override;
	
	/** Temporary states for results */
	TMap<const FString, FGitState> States;
};
#endif
