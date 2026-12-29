// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitRepository.h
//  Scope        : Amethyst Git Source Control
//  Description  : Declares internal worktree, staging, history and Git LFS operations.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-27T22:58:33-03:00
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
 * @file AmethystGitRepository.h
 * @brief Declares internal worktree, staging, history and Git LFS operations.
 */

#pragma once
#include "AmethystGitSourceControlUtils.h"

#include "AmethystGitSourceControlRevision.h"
#include "AmethystGitSourceControlState.h"
#include "Runtime/Launch/Resources/Version.h"
#if ENGINE_MAJOR_VERSION == 5
#include "UObject/ObjectSaveContext.h"
#endif

namespace AmethystGitSourceControlConstants
{
/** The maximum number of files we submit in a single Git command */
inline constexpr int32 MaxFilesPerBatch = 50;
} // namespace AmethystGitSourceControlConstants

class FAmethystGitSourceControlState;

class FAmethystGitSourceControlCommand;
struct FAmethystGitRename;

/**
 * Helper struct for maintaining temporary files for passing to commands
 */
class FAmethystGitScopedTempFile
{
public:
	/** Constructor - open & write string to temp file */
	FAmethystGitScopedTempFile(const FText& InText);

	/** Destructor - delete temp file */
	~FAmethystGitScopedTempFile();

	/** Get the filename of this temp file - empty if it failed to be created */
	const FString& GetFilename() const;

private:
	/** The filename we are writing to */
	FString Filename;
};

struct FGitVersion;

namespace AmethystGitSourceControlUtils
{
/**
 * @param[in] ProjectDirectory Absolute directory of the active project.
 * @param[in] PluginContentDirectories Content roots of enabled plugins.
 * @return The project's Content directory and unique plugin roots inside the project.
 */
TArray<FString> GetProjectContentDirectories(const FString& ProjectDirectory, const TArray<FString>& PluginContentDirectories);


/**
 * @brief Capture eligible rename sources before AssetTools can remove them from the index.
 * @param[in] Git Configured Git executable.
 * @param[in] Root Absolute worktree root.
 * @param[in] Files Absolute source package filenames.
 * @param[in] bAutoAdd Include untracked files allowed by Git's ignore rules.
 * @return Absolute paths eligible for staging at their new locations.
 */
TSet<FString> GetRenameSources(const FString& Git, const FString& Root, const TArray<FString>& Files, bool bAutoAdd);

/**
 * Resolve one repository for a complete selection before dispatching any work.
 * @param[in,out] Files Absolute selection. Writes omit ignored paths. Status retains them for cache updates.
 * @param[in] Git Configured Git executable.
 * @param[in] Root Project worktree root, including monorepo ancestors.
 * @param[in] bStatusOnly Allow background status requests to omit unrelated paths.
 * @param[out] OutRoot Project root or a verified submodule root.
 * @param[out] Errors Diagnostics for rejected requests.
 * @param[in] bDeferredBranch Validate a pre-save branch without dispatching a Git write or ignore query.
 * @return False if the selection crosses repository boundaries or preparation was canceled.
 */
bool PrepareRepositoryFiles(
	TArray<FString>& Files, const FString& Git, const FString& Root, bool bStatusOnly, FString& OutRoot, TArray<FString>& Errors, bool bDeferredBranch = false);

/**
 * @brief Stage saved asset moves in bounded groups, keeping each redirector with its destination.
 * @param[in,out] Command Supplies the Git executable and project root and receives diagnostics.
 * @param[in] Moves Saved paths captured by the editor.
 * @param[out] States Staged paths from successful batches only.
 * @return False if any move was invalid or a Git write failed.
 */
bool StageRenames(FAmethystGitSourceControlCommand& Command, const TArray<FAmethystGitRename>& Moves, TMap<const FString, FGitState>& States);

/**
 * Find the path to the Git binary, looking into a few places (standalone Git install, and other common tools embedding Git)
 * @return the path to the Git binary if found, or an empty string.
 */
FString FindGitBinaryPath();

/**
 * Run a Git "version" command to check the availability of the binary.
 * @param[in] InPathToGitBinary The path to the Git binary
 * @param[out] OutVersion If provided, populate with the git version parsed from "version" command
 * @return true if the command succeeded and returned no errors
 */
bool CheckGitAvailability(const FString& InPathToGitBinary, FGitVersion* OutVersion = nullptr);

/**
 * Parse the output from the "version" command into GitMajorVersion and GitMinorVersion.
 * @param[in] InVersionString The version string returned by `git --version`
 * @param[out] OutVersion The FGitVersion to populate
 */
void ParseGitVersion(const FString& InVersionString, FGitVersion* OutVersion);

/**
 * Find the root of the Git repository, looking from the provided path and upward in its parent directories
 * @param[in] InPath The path to the Game Directory (or any path or file in any git repository)
 * @param[out] OutRepositoryRoot The path to the root directory of the Git repository if found, else the path to the ProjectDir
 * @return true if the command succeeded and returned no errors
 */
bool FindRootDirectory(const FString& InPath, FString& OutRepositoryRoot);

/**
 * Get Git config user.name & user.email
 * @param[in] InPathToGitBinary The path to the Git binary
 * @param[in] InRepositoryRoot The Git repository from where to run the command - usually the Game directory (can be empty)
 * @param[out] OutUserName Name of the Git user configured for this repository (or globaly)
 * @param[out] OutUserEmail E-mail of the Git user configured for this repository (or globaly)
 */
void GetUserConfig(const FString& InPathToGitBinary, const FString& InRepositoryRoot, FString& OutUserName, FString& OutUserEmail);

/**
 * Get Git current checked-out branch
 * @param[in] InPathToGitBinary The path to the Git binary
 * @param[in] InRepositoryRoot The Git repository from where to run the command - usually the Game directory
 * @param[out] OutBranchName Name of the current checked-out branch (if any, ie. not in detached HEAD)
 * @return true if the command succeeded and returned no errors
 */
bool GetBranchName(const FString& InPathToGitBinary, const FString& InRepositoryRoot, FString& OutBranchName);

/**
 * Get Git remote tracking branch
 * @return false if the branch is not tracking a remote
 */
bool GetRemoteBranchName(const FString& InPathToGitBinary, const FString& InRepositoryRoot, FString& OutBranchName);

/**
 * Get Git remote tracking branches that match wildcard
 * @return false if no matching branches
 */
bool GetRemoteBranchesWildcard(const FString& InPathToGitBinary, const FString& InRepositoryRoot, const FString& PatternMatch, TArray<FString>& OutBranchNames);

/**
 * Get Git current commit details
 * @param[in] InPathToGitBinary The path to the Git binary
 * @param[in] InRepositoryRoot The Git repository from where to run the command - usually the Game directory
 * @param[out] OutCommitId Current Commit full SHA1
 * @param[out] OutCommitSummary Current Commit description's Summary
 * @return true if the command succeeded and returned no errors
 */
bool GetCommitInfo(const FString& InPathToGitBinary, const FString& InRepositoryRoot, FString& OutCommitId, FString& OutCommitSummary);

/**
 * @param[in] InPathToGitBinary Git executable.
 * @param[in] InRepositoryRoot Working tree to inspect.
 * @param[out] bOutHasRemote Whether any remote is configured, regardless of name or reachability.
 * @param[out] OutErrors Diagnostics from Git.
 * @return True if Git successfully enumerated the remotes, including an empty list.
 */
bool QueryRemotes(const FString& InPathToGitBinary, const FString& InRepositoryRoot, bool& bOutHasRemote, TArray<FString>& OutErrors);

/**
 * Get the URL of the "origin" defaut remote server
 * @param[in] InPathToGitBinary The path to the Git binary
 * @param[in] InRepositoryRoot The Git repository from where to run the command - usually the Game directory
 * @param[out] OutRemoteUrl URL of "origin" defaut remote server
 * @return true if the command succeeded and returned no errors
 */
bool GetRemoteUrl(const FString& InPathToGitBinary, const FString& InRepositoryRoot, FString& OutRemoteUrl);

// A list of asset paths that we will always check locks, status, etc on startup and periodically
TArray<FString> GetSourceControlledAssetPaths();

/**
 * @brief Run Git without splitting the captured text into lines.
 *
 * @param[in] InCommand Git command identifier.
 * @param[in] InPathToGitBinary Configured Git executable.
 * @param[in] InRepositoryRoot Absolute working tree root.
 * @param[in] InParameters Ordered command options.
 * @param[in] InFiles Paths to pass to Git.
 * @param[out] OutResults Captured standard output.
 * @param[out] OutErrors Captured diagnostics.
 * @param[in] ExpectedReturnCode Exit code accepted by the caller.
 * @return True if the process completed with the expected code.
 */
bool RunCommandInternalRaw(
	const FString& InCommand,
	const FString& InPathToGitBinary,
	const FString& InRepositoryRoot,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	FString& OutResults,
	FString& OutErrors,
	const int32 ExpectedReturnCode = 0);

/**
 * Detach loaded packages on the game thread and retain weak references across the Git operation.
 */
TArray<TWeakObjectPtr<class UPackage>> UnlinkPackages(const TArray<FString>& InPackageNames);

/**
 * Reload surviving packages on the game thread and unload those deleted on disk.
 */
void ReloadPackages(const TArray<TWeakObjectPtr<UPackage>>& InPackagesToReload);

/**
 * Gets all Git tracked files, including within directories, recursively
 */
bool ListFilesInDirectoryRecurse(const FString& InPathToGitBinary, const FString& InRepositoryRoot, const FString& InDirectory, TArray<FString>& OutFiles);

/**
 * @brief Commit the selected files using the prepared message.
 *
 * @param[in] InPathToGitBinary Configured Git executable.
 * @param[in] InRepositoryRoot Absolute working tree root.
 * @param[in] InParameters Commit options, including the message file.
 * @param[in] InFiles Paths included in this submission.
 * @param[out] OutResults Output lines from the operation.
 * @param[out] OutErrorMessages Diagnostics from Git.
 * @return True if Git completed the submission.
 */
bool RunCommit(
	const FString& InPathToGitBinary,
	const FString& InRepositoryRoot,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	TArray<FString>& OutResults,
	TArray<FString>& OutErrorMessages);

/**
 * @brief Compare tracked files with the configured remote branches.
 *
 * @param[in] InPathToGitBinary Configured Git executable.
 * @param[in] InRepositoryRoot Absolute working tree root.
 * @param[in] Files Paths whose remote status should be checked.
 * @param[out] OutErrorMessages Diagnostics from Git.
 * @param[out] OutStates File states updated with branch information.
 */
void CheckRemote(
	const FString& InPathToGitBinary,
	const FString& InRepositoryRoot,
	const TArray<FString>& Files,
	TArray<FString>& OutErrorMessages,
	TMap<FString, FAmethystGitSourceControlState>& OutStates);

/**
 * @brief Build editor file states from a worktree status query.
 *
 * @param[in] InPathToGitBinary Configured Git executable.
 * @param[in] InRepositoryRoot Absolute working tree root.
 * @param[in] InUsingLfsLocking Query lock ownership for lockable types.
 * @param[in] InFiles Paths requested by the editor.
 * @param[out] OutErrorMessages Diagnostics from Git.
 * @param[out] OutStates File states indexed by absolute filename.
 * @param[in] bRefreshChangelists Update staged and working membership.
 * @param[in] bPreparedFiles Use the caller’s prepared path set.
 * @return True when the requested status operation succeeds.
 */
bool RunUpdateStatus(
	const FString& InPathToGitBinary,
	const FString& InRepositoryRoot,
	const bool InUsingLfsLocking,
	const TArray<FString>& InFiles,
	TArray<FString>& OutErrorMessages,
	TMap<FString, FAmethystGitSourceControlState>& OutStates,
	bool bRefreshChangelists = true,
	bool bPreparedFiles = false);

#if ENGINE_MAJOR_VERSION == 5

/**
 * @brief Refresh staging after the editor saves a package.
 *
 * @param[in] Filename Saved package filename.
 * @param[in] Pkg Package supplied by the editor delegate.
 * @param[in] ObjectSaveContext Context for this save operation.
 */
void UpdateFileStagingOnSaved(const FString& Filename, UPackage* Pkg, FObjectPostSaveContext ObjectSaveContext);
#endif

/**
 * Queue an already staged package for restaging after a successful save.
 *
 * @param[in] Filename Saved package path.
 * @return True when queued. Git completion is asynchronous.
 */
bool UpdateFileStagingOnSavedInternal(const FString& Filename);

#if ENGINE_MAJOR_VERSION == 5

/**
 * @brief Refresh staged and working changes from Git porcelain status.
 *
 * @return True if status could be read and submitted for publication.
 */
bool UpdateChangelistStateByCommand();
#endif

/**
 * Run a Git "cat-file" command to dump the binary content of a revision into a file.
 *
 * @param[in] InPathToGitBinary The path to the Git binary
 * @param[in] InRepositoryRoot The Git repository from where to run the command - usually the Game directory
 * @param[in] InParameter A commit:path expression or the full conflict blob ID
 * @param[in] InDumpFileName The temporary file to dump the revision
 * @param[in] InFilterPath Repository-relative path for blob filters, empty for commit:path
 * @return true if the command succeeded and returned no errors
 */
bool RunDumpToFile(
	const FString& InPathToGitBinary,
	const FString& InRepositoryRoot,
	const FString& InParameter,
	const FString& InDumpFileName,
	const FString& InFilterPath = FString());

/**
 * Run a Git "log" command and parse it.
 *
 * @param[in] InPathToGitBinary The path to the Git binary
 * @param[in] InRepositoryRoot The Git repository from where to run the command - usually the Game directory
 * @param[in] InFile The file to be operated on
 * @param[out] OutErrorMessages Any errors (from StdErr) as an array per-line
 * @param[out] OutHistory The history of the file
 */
bool RunGetHistory(
	const FString& InPathToGitBinary,
	const FString& InRepositoryRoot,
	const FString& InFile,
	TArray<FString>& OutErrorMessages,
	TAmethystGitSourceControlHistory& OutHistory);

/**
 * Helper function to convert a filename array to relative paths.
 * @param[in] InFileNames The filename array
 * @param[in] InRelativeTo Path to the WorkspaceRoot
 * @return an array of filenames, transformed into relative paths
 */
TArray<FString> RelativeFilenames(const TArray<FString>& InFileNames, const FString& InRelativeTo);

/**
 * Helper function to convert a filename array to absolute paths.
 * @param[in] InFileNames The filename array (relative paths)
 * @param[in] InRelativeTo Path to the WorkspaceRoot
 * @return an array of filenames, transformed into absolute paths
 */
TArray<FString> AbsoluteFilenames(const TArray<FString>& InFileNames, const FString& InRelativeTo);

/**
 * Remove redundant errors (that contain a particular string) and also
 * update the commands success status if all errors were removed.
 */
void RemoveRedundantErrors(FAmethystGitSourceControlCommand& InCommand, const FString& InFilter);

/** Resolve the selected client. An invalid override must never silently switch clients. */
FString GetLfsExecutable();

/** Quote a validated absolute executable path for a Git shell command. */
FString QuoteLfsExecutable(const FString& Path);

/**
 * @brief Run the selected Git LFS client in the owning worktree.
 *
 * @param[in] InCommand LFS subcommand without a Git prefix.
 * @param[in] InRepositoryRoot Working directory for the client.
 * @param[in] GitBinary Git executable for operations that require per-command configuration.
 * @param[in] InParameters Options preceding the path list.
 * @param[in] InFiles Repository-relative paths.
 * @param[out] OutResults Output lines from the operation.
 * @param[out] OutErrorMessages Diagnostics from Git.
 * @param[in] VerifiedFile Previously verified absolute path for an unlock by ID.
 * @return True when every batch succeeds. A failed batch may still change server locks.
 */
bool RunLFSCommand(
	const FString& InCommand,
	const FString& InRepositoryRoot,
	const FString& GitBinary,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	TArray<FString>& OutResults,
	TArray<FString>& OutErrorMessages,
	const FString& VerifiedFile = FString());


/**
 * Helper function for various commands to collect new states.
 * @return true if any states were updated
 */
bool CollectNewStates(
	const TArray<FString>& InFiles,
	TMap<const FString, FGitState>& OutResults,
	EFileState::Type FileState,
	ETreeState::Type TreeState = ETreeState::Unset,
	ELockState::Type LockState = ELockState::Unset,
	ERemoteState::Type RemoteState = ERemoteState::Unset);

/**
 * @brief Read the lock listing, allowing cached data if remote enumeration fails.
 *
 * @param[in] InRepositoryRoot Absolute root of the worktree that owns the paths.
 * @param[in] GitBinaryFallback Path to the Git executable.
 * @param[out] OutErrorMessages Diagnostics produced by Git.
 * @param[out] OutLocks Absolute paths mapped to owner names.
 * @param[in] bInvalidateCache Request a new server listing even if the snapshot is fresh.
 * @return True when a listing is available. A cached result does not prove authenticated ownership.
 */
bool GetAllLocks(
	const FString& InRepositoryRoot,
	const FString& GitBinaryFallback,
	TArray<FString>& OutErrorMessages,
	TMap<FString, FString>& OutLocks,
	bool bInvalidateCache = false);

/**
 * Gets locks from state cache
 */
void GetLockedFiles(const TArray<FString>& InFiles, TArray<FString>& OutFiles);

/**
 * Checks cache for if this file type is lockable
 */
bool IsFileLFSLockable(const FString& InFile);

/**
 * @brief Validate ordered git check-attr rows before publishing lockable extensions.
 *
 * @param[in] Patterns Wildcard paths sent to Git.
 * @param[in] Rows One lockable attribute response per path.
 * @param[out] OutExtensions Extensions with the set attribute. Cleared on malformed input.
 * @return True when each response corresponds to its requested pattern.
 */
bool ParseLockableTypes(const TArray<FString>& Patterns, const TArray<FString>& Rows, TArray<FString>& OutExtensions);

/**
 * @brief Refresh the lockable extension snapshot from Git attributes.
 *
 * @param[in] InPathToGitBinary Executable selected in revision control settings.
 * @param[in] InRepositoryRoot Absolute root of the worktree that owns the paths.
 * @param[in] InFiles Wildcard patterns to query, one per extension.
 * @param[out] OutErrorMessages Diagnostics produced by Git.
 * @return True when the response matches all requested patterns.
 */
bool CheckLFSLockable(const FString& InPathToGitBinary, const FString& InRepositoryRoot, const TArray<FString>& InFiles, TArray<FString>& OutErrorMessages);

/**
 * @brief Synchronize the working tree and identify affected files.
 *
 * @param[in] InPathToGitBinary Configured Git executable.
 * @param[in] InPathToRepositoryRoot Repository to synchronize.
 * @param[in] InFiles Requested file scope.
 * @param[out] OutFiles Paths affected by the update.
 * @param[out] OutResults Output lines from the operation.
 * @param[out] OutErrorMessages Diagnostics from Git.
 * @return True if the synchronization completed successfully.
 */
bool PullOrigin(
	const FString& InPathToGitBinary,
	const FString& InPathToRepositoryRoot,
	const TArray<FString>& InFiles,
	TArray<FString>& OutFiles,
	TArray<FString>& OutResults,
	TArray<FString>& OutErrorMessages);


} // namespace AmethystGitSourceControlUtils
