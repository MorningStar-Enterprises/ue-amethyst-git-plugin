// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitSourceControlUtils.h
//  Scope        : Amethyst Git Source Control
//  Description  : Provides Git operations, status parsing and cache updates for the provider.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-26T02:44:21-03:00
//  Modification Date : 2026-12-27T23:08:12-03:00
//  Version           : 1.0.0
//
//  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
//
//  License : MIT (see LICENSE.txt).
// -------------------------------------------------------------------------------------------------------------------------------------------------------------

/**
 * @file AmethystGitSourceControlUtils.h
 * @brief Provides Git operations, status parsing and cache updates for the provider.
 */

#pragma once
#include "AmethystGitSourceControlState.h"
namespace AmethystGitSourceControlUtils
{
/**
 * @brief Run a Git operation in a specific worktree.
 *
 * @param[in] InCommand Git command identifier, including any per-command options.
 * @param[in] InPathToGitBinary Executable selected in revision control settings.
 * @param[in] InRepositoryRoot Absolute root of the worktree that owns the paths.
 * @param[in] InParameters Ordered command arguments.
 * @param[in] InFiles Paths to pass after the options.
 * @param[out] OutResults Standard output, split into lines.
 * @param[out] OutErrorMessages Diagnostics produced by Git.
 * @return True when all command batches succeed.
 */
AMETHYSTGITSOURCECONTROL_API bool RunCommand(
	const FString& InCommand,
	const FString& InPathToGitBinary,
	const FString& InRepositoryRoot,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	TArray<FString>& OutResults,
	TArray<FString>& OutErrorMessages);

/**
 * @brief Translate Git status rows into editor file states.
 *
 * @param[in] InPathToGitBinary Executable selected in revision control settings.
 * @param[in] InRepositoryRoot Absolute root of the worktree that owns the paths.
 * @param[in] InUsingLfsLocking Whether to resolve Git LFS owners.
 * @param[in] InFiles Files requested by the editor.
 * @param[in] InResults Porcelain status rows indexed by path.
 * @param[out] OutStates States indexed by absolute filename.
 */
AMETHYSTGITSOURCECONTROL_API void ParseStatusResults(
	const FString& InPathToGitBinary,
	const FString& InRepositoryRoot,
	const bool InUsingLfsLocking,
	const TArray<FString>& InFiles,
	const TMap<FString, FString>& InResults,
	TMap<FString, FAmethystGitSourceControlState>& OutStates);

/**
 * @brief Publish worker results to the editor cache.
 *
 * @param[in] InResults File snapshots keyed by absolute path. Unset fields preserve existing values.
 * @return True when the provider accepts the update.
 */
AMETHYSTGITSOURCECONTROL_API bool UpdateCachedStates(const TMap<const FString, FGitState>& InResults);

/**
 * @brief Snapshot file states for publication on the game thread.
 *
 * @param[in] InStates States parsed by the worker.
 * @param[out] OutResults Snapshots keyed by file, including available conflict metadata.
 * @return True after the snapshots have been collected.
 */
AMETHYSTGITSOURCECONTROL_API bool CollectNewStates(const TMap<FString, FAmethystGitSourceControlState>& InStates, TMap<const FString, FGitState>& OutResults);

/**
 * @brief Refresh remote references without merging them into the worktree.
 *
 * @param[in] InPathToGitBinary Executable selected in revision control settings.
 * @param[in] InPathToRepositoryRoot Worktree whose remotes should be fetched.
 * @param[in] InUsingGitLfsLocking Whether to refresh the lock listing before fetching.
 * @param[out] OutResults Standard output, split into lines.
 * @param[out] OutErrorMessages Diagnostics produced by Git.
 * @return True when Git fetch succeeds.
 */
AMETHYSTGITSOURCECONTROL_API bool FetchRemote(
	const FString& InPathToGitBinary,
	const FString& InPathToRepositoryRoot,
	bool InUsingGitLfsLocking,
	TArray<FString>& OutResults,
	TArray<FString>& OutErrorMessages);

/**
 * @brief Find the file revision used for a branch comparison.
 *
 * @param[in] InPathToGitBinary Executable selected in revision control settings.
 * @param[in] InRepositoryRoot Absolute root of the worktree that owns the paths.
 * @param[in] InRelativeFileName Path relative to the repository root.
 * @param[out] OutErrorMessages Diagnostics produced by Git.
 * @param[in] BranchName Remote branch to inspect.
 * @return The parsed revision, or a null pointer if no usable revision was found.
 */
AMETHYSTGITSOURCECONTROL_API TSharedPtr<class ISourceControlRevision, ESPMode::ThreadSafe> GetOriginRevisionOnBranch(
	const FString& InPathToGitBinary,
	const FString& InRepositoryRoot,
	const FString& InRelativeFileName,
	TArray<FString>& OutErrorMessages,
	const FString& BranchName);
} // namespace AmethystGitSourceControlUtils
