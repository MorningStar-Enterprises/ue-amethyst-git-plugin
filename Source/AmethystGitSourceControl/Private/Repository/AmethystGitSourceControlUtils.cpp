// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitSourceControlUtils.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Provides Git operations, status parsing and cache updates for the provider.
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
 * @file AmethystGitSourceControlUtils.cpp
 * @brief Provides Git operations, status parsing and cache updates for the provider.
 */

/**
 * @file AmethystGitSourceControlUtils.cpp
 * @brief Validates worktrees and translates Git output into editor state.
 */

#include "AmethystGitSourceControlUtils.h"
#include "Repository/AmethystGitRepository.h"
#include "Process/AmethystGitProcess.h"
#include "Repository/AmethystGitStatus.h"
#include "Misc/ScopeRWLock.h"
#include "Misc/EngineVersionComparison.h"
#if PLATFORM_WINDOWS && UE_VERSION_OLDER_THAN(5, 8, 0)
#include "Windows/WindowsHWrapper.h"
#endif

#include "UI/AmethystGitMessageLog.h"
#include "Operations/AmethystGitSourceControlCommand.h"
#include "Operations/AmethystGitSourceControlOperations.h"
#include "AmethystGitSourceControlModule.h"
#include "AmethystGitSourceControlProvider.h"
#include "HAL/PlatformProcess.h"

#include "HAL/PlatformFile.h"
#if ENGINE_MAJOR_VERSION >= 5
#include "HAL/PlatformFileManager.h"
#else
#include "HAL/PlatformFilemanager.h"
#endif

#include "HAL/PlatformProcess.h"
#include "Interfaces/IPluginManager.h"
#include "ISourceControlModule.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ISourceControlModule.h"
#include "AmethystGitSourceControlModule.h"
#include "Provider/AmethystGitSourceControlChangelistState.h"
#include "Logging/MessageLog.h"
#include "Misc/DateTime.h"
#include "Lfs/AmethystGitLockedFilesCache.h"
#include "Lfs/AmethystGitVerifiedLocks.h"
#include "Lfs/AmethystGitSubmittedLocks.h"
#include "Repository/AmethystGitPullFiles.h"
#include "Repository/AmethystGitConflictStages.h"
#include "Repository/AmethystGitPackageReload.h"
#include "UObject/Package.h"
#include "Misc/Timespan.h"

#include "PackageTools.h"
#include "FileHelpers.h"
#include "Misc/MessageDialog.h"

#include "Runtime/Launch/Resources/Version.h"
#if ENGINE_MAJOR_VERSION == 5
#include "UObject/ObjectSaveContext.h"
#endif

#include "Async/Async.h"
#include "UObject/Linker.h"

#ifndef GIT_DEBUG_STATUS
#define GIT_DEBUG_STATUS 0
#endif

#define LOCTEXT_NAMESPACE "AmethystGitSourceControl"

FAmethystGitScopedTempFile::FAmethystGitScopedTempFile(const FText& InText)
{
	Filename = FPaths::CreateTempFilename(*FPaths::ProjectLogDir(), TEXT("Git-Temp"), TEXT(".txt"));
	if (!FFileHelper::SaveStringToFile(InText.ToString(), *Filename, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOG(LogSourceControl, Error, TEXT("Failed to write to temp file: %s"), *Filename);
	}
}

FAmethystGitScopedTempFile::~FAmethystGitScopedTempFile()
{
	if (FPaths::FileExists(Filename))
	{
		if (!FPlatformFileManager::Get().GetPlatformFile().DeleteFile(*Filename))
		{
			UE_LOG(LogSourceControl, Error, TEXT("Failed to delete temp file: %s"), *Filename);
		}
	}
}

const FString& FAmethystGitScopedTempFile::GetFilename() const
{
	return Filename;
}

FAmethystGitLockedFilesCache& FAmethystGitLockedFilesCache::Get()
{
	static FAmethystGitLockedFilesCache Cache(
		[](const FString& File, const FString& User, bool bLocked)
		{
			FAmethystGitSourceControlModule* Module = FAmethystGitSourceControlModule::GetThreadSafe();
			if (Module && Module->GetProvider().GetLockUser() == User)
			{
				FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(*File, !bLocked);
			}
		});
	return Cache;
}

namespace AmethystGitSourceControlUtils
{
/**
 * @param[in] Path File or directory being checked for repository traversal.
 * @return Whether the path is a symbolic link or a Windows reparse point.
 */
static bool IsRepositoryLink(const TCHAR* Path)
{
#if !UE_VERSION_OLDER_THAN(5, 8, 0)
	return IFileManager::Get().IsSymlink(Path);
#elif PLATFORM_WINDOWS
	// The 5.7 Windows platform file does not override IPlatformFile::IsSymlink.
	const DWORD Attributes = ::GetFileAttributesW(Path);
	return Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
#else
	return FPlatformFileManager::Get().GetPlatformFile().IsSymlink(Path) == ESymlinkResult::Symlink;
#endif
}

/**
 * @param[in] Git Configured Git executable.
 * @param[in] Parent Previously validated worktree.
 * @param[in] Child Nested directory containing Git metadata.
 * @return True only for a stage-zero gitlink with a matching worktree.
 */
static bool IsRegisteredSubmodule(const FString& Git, const FString& Parent, const FString& Child)
{
	FString RegisteredPath;
	TArray<FString> Rows, Errors;
	if (Git.IsEmpty() ||
		!RunCommand(TEXT("-c core.quotePath=false --literal-pathspecs ls-files"), Git, Parent, { TEXT("--stage"), TEXT("--") }, { Child }, Rows, Errors) ||
		Rows.Num() != 1 || !Rows[0].StartsWith(TEXT("160000 ")) || !Rows[0].Split(TEXT(" 0\t"), nullptr, &RegisteredPath) ||
		!FPaths::IsSamePath(Parent / RegisteredPath.TrimEnd(), Child))
	{
		return false;
	}
	const FString Marker = Child / TEXT(".git");
	if (IsRepositoryLink(*Marker))
	{
		return false;
	}
	if (FPaths::FileExists(Marker))
	{
		// A gitfile must point into this parent's module storage, not an independent index.
		FString Target;
		Rows.Reset();
		if (!FFileHelper::LoadFileToString(Target, *Marker) || !Target.RemoveFromStart(TEXT("gitdir: ")) ||
			!RunCommand(TEXT("rev-parse"), Git, Parent, { TEXT("--absolute-git-dir") }, {}, Rows, Errors) || Rows.Num() != 1 ||
			!FPaths::IsUnderDirectory(FPaths::ConvertRelativePathToFull(Child, Target.TrimStartAndEnd()), Rows[0].TrimEnd() / TEXT("modules")))
		{
			return false;
		}
	}
	Rows.Reset();
	return RunCommand(TEXT("rev-parse"), Git, Child, { TEXT("--show-toplevel") }, {}, Rows, Errors) && Rows.Num() == 1 &&
		FPaths::IsSamePath(Child, Rows[0].TrimEnd());
}

/**
 * @param[in] File Normalized absolute selection path.
 * @param[in] Git Configured Git executable.
 * @param[in] Root Project worktree root.
 * @param[in,out] Owners Directory decisions shared only within this selection.
 * @return Owning worktree or an empty string for an unrelated or redirected path.
 */
static FString ResolveSelectionOwner(const FString& File, const FString& Git, const FString& Root, TMap<FString, FString>& Owners)
{
	if (Root.IsEmpty() || FPaths::IsRelative(File) || !FPaths::IsUnderDirectory(File, Root))
	{
		return {};
	}
	TArray<FString> Pending;
	FString Directory = FPaths::DirectoryExists(File) ? File : FPaths::GetPath(File);
	FPaths::NormalizeDirectoryName(Directory);
	FString Owner = Root;
	while (!FPaths::IsSamePath(Directory, Root))
	{
		if (const FString* Cached = Owners.Find(Directory))
		{
			Owner = *Cached;
			break;
		}
		if (Directory.IsEmpty() || !FPaths::IsUnderDirectory(Directory, Root))
		{
			return {};
		}
		Pending.Add(Directory);
		Directory = FPaths::GetPath(Directory);
	}
	for (int32 Index = Pending.Num() - 1; Index >= 0; --Index)
	{
		const FString& Dir = Pending[Index];
		if (!Owner.IsEmpty())
		{
			const FString Marker = Dir / TEXT(".git");
			if (FPaths::GetCleanFilename(Dir).Equals(TEXT(".git"), ESearchCase::IgnoreCase) || IsRepositoryLink(*Dir))
			{
				Owner.Reset();
			}
			else if (FPaths::DirectoryExists(Marker) || FPaths::FileExists(Marker))
			{
				Owner = IsRegisteredSubmodule(Git, Owner, Dir) ? Dir : FString();
			}
		}
		Owners.Add(Dir, Owner);
	}
	return Owner;
}

TSet<FString> GetRenameSources(const FString& Git, const FString& Root, const TArray<FString>& Files, bool bAutoAdd)
{
	TMap<FString, FString> Owners;
	TMap<FString, TArray<FString>> Groups;
	for (const FString& File : Files)
	{
		if (!File.Contains(TEXT("\"")) && !IsRepositoryLink(*File))
		{
			const FString Owner = ResolveSelectionOwner(File, Git, Root, Owners);
			if (!Owner.IsEmpty())
			{
				Groups.FindOrAdd(Owner).Add(File);
			}
		}
	}

	TArray<FString> Options{ TEXT("--cached") };
	if (bAutoAdd)
	{
		Options.Add(TEXT("--others"));
		Options.Add(TEXT("--exclude-standard"));
	}
	Options.Add(TEXT("--"));

	TSet<FString> Eligible;
	for (const auto& Group : Groups)
	{
		TArray<FString> Rows, Errors;
		if (!RunCommand(TEXT("-c core.quotePath=false --literal-pathspecs ls-files"), Git, Group.Key, Options, Group.Value, Rows, Errors))
		{
			UE_LOG(LogSourceControl, Warning, TEXT("Could not check rename sources in %s: %s"), *Group.Key, *FString::Join(Errors, TEXT("\n")));
			continue;
		}
		for (FString& Row : Rows)
		{
			Row.RemoveFromEnd(TEXT("\r"));
			Eligible.Add(Group.Key / Row);
		}
	}
	return Eligible;
}

/**
 * @brief Resolve ignore rules against the index so tracked exceptions remain eligible.
 * @param[in] Git Configured Git executable.
 * @param[in] Root Verified worktree root.
 * @param[in] Files Absolute paths selected in the editor.
 * @return Ignored paths reported by Git, including unsaved files matched by a rule.
 */
static TSet<FString> GetIgnoredPaths(const FString& Git, const FString& Root, const TArray<FString>& Files)
{
	TSet<FString> Ignored;
	if (!Files.IsEmpty() && !Git.IsEmpty())
	{
		TArray<FString> Rows, Diagnostics;
		// Exit code 1 simply means that a batch had no matches.
		RunCommand(TEXT("-c core.quotePath=false check-ignore"), Git, Root, { TEXT("--") }, Files, Rows, Diagnostics);
		for (FString& Row : Rows)
		{
			Row.RemoveFromEnd(TEXT("\r"));
			Ignored.Add(MoveTemp(Row));
		}
	}
	return Ignored;
}

/** Resolve a normalized selection path without allowing Git metadata or symlink writes. */
static FString ResolveFileOwner(FString& File, const FString& Git, const FString& Root, TMap<FString, FString>& Owners, bool bStatusOnly)
{
	FPaths::NormalizeFilename(File);
	FString Owner;
	if (FPaths::CollapseRelativeDirectories(File) && !File.Contains(TEXT("\"")) &&
		!FPaths::GetCleanFilename(File).Equals(TEXT(".git"), ESearchCase::IgnoreCase))
	{
		Owner = ResolveSelectionOwner(File, Git, Root, Owners);
	}
	return !bStatusOnly && IsRepositoryLink(*File) ? FString() : Owner;
}

bool PrepareRepositoryFiles(
	TArray<FString>& Files, const FString& Git, const FString& Root, bool bStatusOnly, FString& OutRoot, TArray<FString>& Errors, bool bDeferredBranch)
{
	OutRoot = Root;
	TMap<FString, FString> Owners;
	TArray<FString> Accepted;
	Accepted.Reserve(Files.Num());
	for (FString File : Files)
	{
		if (FAmethystGitSourceControlCommand::IsQueryCanceled())
		{
			return false;
		}
		const FString Owner = ResolveFileOwner(File, Git, Root, Owners, bStatusOnly);
		if (Owner.IsEmpty())
		{
			if (bStatusOnly)
			{
				continue;
			}
			Errors.Add(FString::Printf(TEXT("File is outside the project repository or a registered submodule: %s"), *File));
			return false;
		}
		if (!Accepted.IsEmpty() && !FPaths::IsSamePath(Owner, OutRoot))
		{
			Errors.Add(TEXT("Select files from only one Git repository or submodule per operation."));
			return false;
		}
		OutRoot = Owner;
		Accepted.Add(MoveTemp(File));
	}
	Files = MoveTemp(Accepted);
	if (!bStatusOnly && !bDeferredBranch)
	{
		const TSet<FString> Ignored = GetIgnoredPaths(Git, OutRoot, Files);
		Files.RemoveAll(
			[&Ignored](const FString& File)
			{
				return Ignored.Contains(File);
			});
	}
	return true;
}

bool StageRenames(FAmethystGitSourceControlCommand& Command, const TArray<FAmethystGitRename>& Moves, TMap<const FString, FGitState>& States)
{
	const FString& Git = Command.PathToGitBinary;
	const FString& Root = Command.PathToRepositoryRoot;
	TMap<FString, FString> Owners;
	TMap<FString, TArray<FAmethystGitRename>> Groups;
	bool bSuccess = true;
	for (FAmethystGitRename Move : Moves)
	{
		const FString Owner = ResolveFileOwner(Move.Source, Git, Root, Owners, false);
		if (Owner.IsEmpty() || Owner != ResolveFileOwner(Move.Destination, Git, Root, Owners, false) || FPaths::IsSamePath(Move.Source, Move.Destination) ||
			!FPaths::FileExists(Move.Destination) || (Move.bStageRedirector && !FPaths::FileExists(Move.Source)))
		{
			Command.ResultInfo.ErrorMessages.Add(FString::Printf(TEXT("Cannot stage asset move from '%s' to '%s'."), *Move.Source, *Move.Destination));
			bSuccess = false;
			continue;
		}
		Groups.FindOrAdd(Owner).Add(MoveTemp(Move));
	}
	for (const auto& Group : Groups)
	{
		TArray<FString> Selection;
		for (const auto& Move : Group.Value)
		{
			Selection.Add(Move.Source);
			Selection.Add(Move.Destination);
		}
		const TSet<FString> Ignored = GetIgnoredPaths(Git, Group.Key, Selection);
		TArray<FString> Destinations, Redirectors;
		const auto Flush = [&]()
		{
			if (Destinations.IsEmpty())
				return;
			TArray<FString> Paths = Destinations;
			Paths.Append(Redirectors);
			if (RunCommand(
					TEXT("--literal-pathspecs add"), Git, Group.Key, { TEXT("--") }, Paths, Command.ResultInfo.InfoMessages, Command.ResultInfo.ErrorMessages))
			{
				CollectNewStates(Destinations, States, EFileState::Added, ETreeState::Staged);
				CollectNewStates(Redirectors, States, EFileState::Modified, ETreeState::Staged);
			}
			else
			{
				bSuccess = false;
			}
			Destinations.Reset();
			Redirectors.Reset();
		};
		for (const auto& Move : Group.Value)
		{
			if (Ignored.Contains(Move.Source) || Ignored.Contains(Move.Destination))
				continue;
			// Never let the generic path splitter separate a saved redirector from its destination.
			if (Destinations.Num() + Redirectors.Num() + (Move.bStageRedirector ? 2 : 1) > AmethystGitSourceControlConstants::MaxFilesPerBatch)
			{
				Flush();
			}
			Destinations.Add(Move.Destination);
			if (Move.bStageRedirector)
				Redirectors.Add(Move.Source);
		}
		Flush();
	}
	return bSuccess;
}

// Launch the Git command line process and extract its results & errors
bool RunCommandInternalRaw(
	const FString& InCommand,
	const FString& InPathToGitBinary,
	const FString& InRepositoryRoot,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	FString& OutResults,
	FString& OutErrors,
	const int32 ExpectedReturnCode /* = 0 */)
{
	int32 ReturnCode = 0;
	FString FullCommand;
	FString LogableCommand; // short version of the command for logging purpose

	if (!InRepositoryRoot.IsEmpty())
	{
		// Never switch worktrees based on the first filename.
		FullCommand = TEXT("-C \"");
		FullCommand += InRepositoryRoot;
		FullCommand += TEXT("\" ");
	}
	// then the git command itself ("status", "log", "commit"...)
	LogableCommand += InCommand;

	// Append to the command all parameters, and then finally the files
	for (const auto& Parameter : InParameters)
	{
		LogableCommand += TEXT(" ");
		LogableCommand += Parameter;
	}
	for (const auto& File : InFiles)
	{
		LogableCommand += TEXT(" \"");
		LogableCommand += File;
		LogableCommand += TEXT("\"");
	}
	// Also, Git does not have a "--non-interactive" option, as it auto-detects when there are no connected standard input/output streams

	FullCommand += LogableCommand;

#if UE_BUILD_DEBUG
	UE_LOG(LogSourceControl, Log, TEXT("RunCommand: 'git %s'"), *LogableCommand);
#endif

	FString PathToGitOrEnvBinary = InPathToGitBinary;
#if PLATFORM_MAC
	// The Cocoa application does not inherit shell environment variables, so add the path expected to have git-lfs to PATH
	FString PathEnv = FPlatformMisc::GetEnvironmentVariable(TEXT("PATH"));
	FString GitInstallPath = FPaths::GetPath(InPathToGitBinary);

	TArray<FString> PathArray;
	PathEnv.ParseIntoArray(PathArray, FPlatformMisc::GetPathVarDelimiter());
	bool bHasGitInstallPath = false;
	for (auto Path : PathArray)
	{
		if (GitInstallPath.Equals(Path, ESearchCase::CaseSensitive))
		{
			bHasGitInstallPath = true;
			break;
		}
	}

	if (!bHasGitInstallPath)
	{
		PathToGitOrEnvBinary = FString("/usr/bin/env");
		FullCommand = FString::Printf(
			TEXT("PATH=\"%s%s%s\" \"%s\" %s"), *GitInstallPath, FPlatformMisc::GetPathVarDelimiter(), *PathEnv, *InPathToGitBinary, *FullCommand);
	}
#endif

	if (!AmethystGitProcess::RunText(PathToGitOrEnvBinary, FullCommand, InCommand, ReturnCode, OutResults, OutErrors))
	{
		return false;
	}

#if UE_BUILD_DEBUG

	UE_LOG(LogSourceControl, Verbose, TEXT("RunCommand(%s):\n%s"), *InCommand, *OutResults);
	if (ReturnCode != ExpectedReturnCode)
	{
		UE_LOG(LogSourceControl, Warning, TEXT("RunCommand(%s) ReturnCode=%d:\n%s"), *InCommand, ReturnCode, *OutErrors);
	}
#endif

	// Move push/pull progress information from the error stream to the info stream
	if (ReturnCode == ExpectedReturnCode && OutErrors.Len() > 0)
	{
		OutResults.Append(OutErrors);
		OutErrors.Empty();
	}

	return ReturnCode == ExpectedReturnCode;
}

// Basic parsing or results & errors from the Git command line process
static bool RunCommandInternal(
	const FString& InCommand,
	const FString& InPathToGitBinary,
	const FString& InRepositoryRoot,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	TArray<FString>& OutResults,
	TArray<FString>& OutErrorMessages)
{
	bool bResult;
	FString Results;
	FString Errors;

	bResult = RunCommandInternalRaw(InCommand, InPathToGitBinary, InRepositoryRoot, InParameters, InFiles, Results, Errors);
	Results.ParseIntoArray(OutResults, TEXT("\n"), true);
	Errors.ParseIntoArray(OutErrorMessages, TEXT("\n"), true);

	return bResult;
}

FString FindGitBinaryPath()
{
#if PLATFORM_WINDOWS
	// 1) First of all, look into standard install directories
	// NOTE using only "git" (or "git.exe") relying on the "PATH" envvar does not always work as expected, depending on the installation:
	// If the PATH is set with "git/cmd" instead of "git/bin",
	// "git.exe" launch "git/cmd/git.exe" that redirect to "git/bin/git.exe" and ExecProcess() is unable to catch its outputs streams.
	// First check the 64-bit program files directory:
	FString GitBinaryPath(TEXT("C:/Program Files/Git/bin/git.exe"));
	bool bFound = CheckGitAvailability(GitBinaryPath);
	if (!bFound)
	{
		// otherwise check the 32-bit program files directory.
		GitBinaryPath = TEXT("C:/Program Files (x86)/Git/bin/git.exe");
		bFound = CheckGitAvailability(GitBinaryPath);
	}
	if (!bFound)
	{
		// else the install dir for the current user: C:\Users\UserName\AppData\Local\Programs\Git\cmd
		const FString AppDataLocalPath = FPlatformMisc::GetEnvironmentVariable(TEXT("LOCALAPPDATA"));
		GitBinaryPath = FString::Printf(TEXT("%s/Programs/Git/cmd/git.exe"), *AppDataLocalPath);
		bFound = CheckGitAvailability(GitBinaryPath);
	}

	// 2) Else, look for the version of Git bundled with SmartGit "Installer with JRE"
	if (!bFound)
	{
		GitBinaryPath = TEXT("C:/Program Files (x86)/SmartGit/git/bin/git.exe");
		bFound = CheckGitAvailability(GitBinaryPath);
		if (!bFound)
		{
			// If git is not found in "git/bin/" subdirectory, try the "bin/" path that was in use before
			GitBinaryPath = TEXT("C:/Program Files (x86)/SmartGit/bin/git.exe");
			bFound = CheckGitAvailability(GitBinaryPath);
		}
	}

	// 3) Else, look for the local_git provided by SourceTree
	if (!bFound)
	{
		// C:\Users\UserName\AppData\Local\Atlassian\SourceTree\git_local\bin
		const FString AppDataLocalPath = FPlatformMisc::GetEnvironmentVariable(TEXT("LOCALAPPDATA"));
		GitBinaryPath = FString::Printf(TEXT("%s/Atlassian/SourceTree/git_local/bin/git.exe"), *AppDataLocalPath);
		bFound = CheckGitAvailability(GitBinaryPath);
	}

	// 4) Else, look for the PortableGit provided by GitHub Desktop
	if (!bFound)
	{
		// The latest GitHub Desktop adds its binaries into the local appdata directory:
		// C:\Users\UserName\AppData\Local\GitHub\PortableGit_c2ba306e536fdf878271f7fe636a147ff37326ad\cmd
		const FString AppDataLocalPath = FPlatformMisc::GetEnvironmentVariable(TEXT("LOCALAPPDATA"));
		const FString SearchPath = FString::Printf(TEXT("%s/GitHub/PortableGit_*"), *AppDataLocalPath);
		TArray<FString> PortableGitFolders;
		IFileManager::Get().FindFiles(PortableGitFolders, *SearchPath, false, true);
		if (PortableGitFolders.Num() > 0)
		{
			// FindFiles just returns directory names, so we need to prepend the root path to get the full path.
			GitBinaryPath =
				FString::Printf(TEXT("%s/GitHub/%s/cmd/git.exe"), *AppDataLocalPath, *(PortableGitFolders.Last())); // keep only the last PortableGit found
			bFound = CheckGitAvailability(GitBinaryPath);
			if (!bFound)
			{
				// If Portable git is not found in "cmd/" subdirectory, try the "bin/" path that was in use before
				GitBinaryPath = FString::Printf(TEXT("%s/GitHub/%s/bin/git.exe"), *AppDataLocalPath, *(PortableGitFolders.Last())); // keep only the last
																																	// PortableGit found
				bFound = CheckGitAvailability(GitBinaryPath);
			}
		}
	}

	// 5) Else, look for the version of Git bundled with Tower
	if (!bFound)
	{
		GitBinaryPath = TEXT("C:/Program Files (x86)/fournova/Tower/vendor/Git/bin/git.exe");
		bFound = CheckGitAvailability(GitBinaryPath);
	}

	// 6) Else, look for the PortableGit provided by Fork
	if (!bFound)
	{
		// The latest Fork adds its binaries into the local appdata directory:
		// C:\Users\UserName\AppData\Local\Fork\gitInstance\2.39.1\cmd
		const FString AppDataLocalPath = FPlatformMisc::GetEnvironmentVariable(TEXT("LOCALAPPDATA"));
		const FString SearchPath = FString::Printf(TEXT("%s/Fork/gitInstance/*"), *AppDataLocalPath);
		TArray<FString> PortableGitFolders;
		IFileManager::Get().FindFiles(PortableGitFolders, *SearchPath, false, true);
		if (PortableGitFolders.Num() > 0)
		{
			// FindFiles just returns directory names, so we need to prepend the root path to get the full path.
			GitBinaryPath = FString::Printf(
				TEXT("%s/Fork/gitInstance/%s/cmd/git.exe"), *AppDataLocalPath, *(PortableGitFolders.Last())); // keep only the last PortableGit found
			bFound = CheckGitAvailability(GitBinaryPath);
			if (!bFound)
			{
				// If Portable git is not found in "cmd/" subdirectory, try the "bin/" path that was in use before
				GitBinaryPath =
					FString::Printf(TEXT("%s/Fork/gitInstance/%s/bin/git.exe"), *AppDataLocalPath, *(PortableGitFolders.Last())); // keep only the last
																																  // PortableGit found
				bFound = CheckGitAvailability(GitBinaryPath);
			}
		}
	}

#elif PLATFORM_MAC
	// 1) First of all, look for the version of git provided by official git
	FString GitBinaryPath = TEXT("/usr/local/git/bin/git");
	bool bFound = CheckGitAvailability(GitBinaryPath);

	// 2) Else, look for the version of git provided by Homebrew
	if (!bFound)
	{
		GitBinaryPath = TEXT("/usr/local/bin/git");
		bFound = CheckGitAvailability(GitBinaryPath);
	}

	// 2.1) else apple silicon brew stores git in different place
	if (!bFound)
	{
		GitBinaryPath = TEXT("/opt/homebrew/bin/git");
		bFound = CheckGitAvailability(GitBinaryPath);
	}

	// 3) Else, look for the version of git provided by MacPorts
	if (!bFound)
	{
		GitBinaryPath = TEXT("/opt/local/bin/git");
		bFound = CheckGitAvailability(GitBinaryPath);
	}

	// 4) Else, look for the version of git provided by Command Line Tools
	if (!bFound)
	{
		GitBinaryPath = TEXT("/usr/bin/git");
		bFound = CheckGitAvailability(GitBinaryPath);
	}

	{
		SCOPED_AUTORELEASE_POOL;
		NSWorkspace* SharedWorkspace = [NSWorkspace sharedWorkspace];

		// 5) Else, look for the version of local_git provided by SmartGit
		if (!bFound)
		{
			NSURL* AppURL = [SharedWorkspace URLForApplicationWithBundleIdentifier:@"com.syntevo.smartgit"];
			if (AppURL != nullptr)
			{
				NSBundle* Bundle = [NSBundle bundleWithURL:AppURL];
				GitBinaryPath = FString::Printf(TEXT("%s/git/bin/git"), *FString([Bundle resourcePath]));
				bFound = CheckGitAvailability(GitBinaryPath);
			}
		}

		// 6) Else, look for the version of local_git provided by SourceTree
		if (!bFound)
		{
			NSURL* AppURL = [SharedWorkspace URLForApplicationWithBundleIdentifier:@"com.torusknot.SourceTreeNotMAS"];
			if (AppURL != nullptr)
			{
				NSBundle* Bundle = [NSBundle bundleWithURL:AppURL];
				GitBinaryPath = FString::Printf(TEXT("%s/git_local/bin/git"), *FString([Bundle resourcePath]));
				bFound = CheckGitAvailability(GitBinaryPath);
			}
		}

		// 7) Else, look for the version of local_git provided by GitHub Desktop
		if (!bFound)
		{
			NSURL* AppURL = [SharedWorkspace URLForApplicationWithBundleIdentifier:@"com.github.GitHubClient"];
			if (AppURL != nullptr)
			{
				NSBundle* Bundle = [NSBundle bundleWithURL:AppURL];
				GitBinaryPath = FString::Printf(TEXT("%s/app/git/bin/git"), *FString([Bundle resourcePath]));
				bFound = CheckGitAvailability(GitBinaryPath);
			}
		}

		// 8) Else, look for the version of local_git provided by Tower2
		if (!bFound)
		{
			NSURL* AppURL = [SharedWorkspace URLForApplicationWithBundleIdentifier:@"com.fournova.Tower2"];
			if (AppURL != nullptr)
			{
				NSBundle* Bundle = [NSBundle bundleWithURL:AppURL];
				GitBinaryPath = FString::Printf(TEXT("%s/git/bin/git"), *FString([Bundle resourcePath]));
				bFound = CheckGitAvailability(GitBinaryPath);
			}
		}
	}

#else
	FString GitBinaryPath = TEXT("/usr/bin/git");
	bool bFound = CheckGitAvailability(GitBinaryPath);
#endif

	if (bFound)
	{
		FPaths::MakePlatformFilename(GitBinaryPath);
	}
	else
	{
		// If we did not find a path to Git, set it empty
		GitBinaryPath.Empty();
	}

	return GitBinaryPath;
}

bool CheckGitAvailability(const FString& InPathToGitBinary, FGitVersion* OutVersion)
{
	FString InfoMessages;
	FString ErrorMessages;
	bool bGitAvailable = RunCommandInternalRaw(
		TEXT("version"),
		InPathToGitBinary,
		FString(),
		FAmethystGitSourceControlModule::GetEmptyStringArray(),
		FAmethystGitSourceControlModule::GetEmptyStringArray(),
		InfoMessages,
		ErrorMessages);
	if (bGitAvailable)
	{
		if (!InfoMessages.StartsWith("git version"))
		{
			bGitAvailable = false;
		}
		else if (OutVersion)
		{
			ParseGitVersion(InfoMessages, OutVersion);
		}
	}

	return bGitAvailable;
}

void ParseGitVersion(const FString& InVersionString, FGitVersion* OutVersion)
{
#if UE_BUILD_DEBUG
	// Parse "git version 2.31.1.vfs.0.3" into the string "2.31.1.vfs.0.3"
	const FString& TokenVersionStringPtr = InVersionString.RightChop(12);
	if (!TokenVersionStringPtr.IsEmpty())
	{
		// Parse the version into its numerical components
		TArray<FString> ParsedVersionString;
		TokenVersionStringPtr.ParseIntoArray(ParsedVersionString, TEXT("."));
		const int Num = ParsedVersionString.Num();
		if (Num >= 3)
		{
			if (ParsedVersionString[0].IsNumeric() && ParsedVersionString[1].IsNumeric() && ParsedVersionString[2].IsNumeric())
			{
				OutVersion->Major = FCString::Atoi(*ParsedVersionString[0]);
				OutVersion->Minor = FCString::Atoi(*ParsedVersionString[1]);
				OutVersion->Patch = FCString::Atoi(*ParsedVersionString[2]);
				if (Num >= 5)
				{
					// If labeled with fork
					if (!ParsedVersionString[3].IsNumeric())
					{
						OutVersion->Fork = ParsedVersionString[3];
						OutVersion->bIsFork = true;
						OutVersion->ForkMajor = FCString::Atoi(*ParsedVersionString[4]);
						if (Num >= 6)
						{
							OutVersion->ForkMinor = FCString::Atoi(*ParsedVersionString[5]);
							if (Num >= 7)
							{
								OutVersion->ForkPatch = FCString::Atoi(*ParsedVersionString[6]);
							}
						}
					}
				}
				if (OutVersion->bIsFork)
				{
					UE_LOG(
						LogSourceControl,
						Log,
						TEXT("Git version %d.%d.%d.%s.%d.%d.%d"),
						OutVersion->Major,
						OutVersion->Minor,
						OutVersion->Patch,
						*OutVersion->Fork,
						OutVersion->ForkMajor,
						OutVersion->ForkMinor,
						OutVersion->ForkPatch);
				}
				else
				{
					UE_LOG(LogSourceControl, Log, TEXT("Git version %d.%d.%d"), OutVersion->Major, OutVersion->Minor, OutVersion->Patch);
				}
			}
		}
	}
#endif
}

// Find the root of the Git repository, looking from the provided path and upward in its parent directories.
bool FindRootDirectory(const FString& InPath, FString& OutRepositoryRoot)
{
	OutRepositoryRoot = InPath;

	auto TrimTrailing = [](FString& Str, const TCHAR Char)
	{
		int32 Len = Str.Len();
		while (Len && Str[Len - 1] == Char)
		{
			Str = Str.LeftChop(1);
			Len = Str.Len();
		}
	};

	TrimTrailing(OutRepositoryRoot, '\\');
	TrimTrailing(OutRepositoryRoot, '/');

	bool bFound = false;
	FString PathToGitSubdirectory;
	while (!bFound && !OutRepositoryRoot.IsEmpty())
	{
		// Look for the ".git" subdirectory (or file) present at the root of every Git repository
		PathToGitSubdirectory = OutRepositoryRoot / TEXT(".git");
		bFound = IFileManager::Get().DirectoryExists(*PathToGitSubdirectory) || IFileManager::Get().FileExists(*PathToGitSubdirectory);
		if (!bFound)
		{
			int32 LastSlashIndex;
			if (OutRepositoryRoot.FindLastChar('/', LastSlashIndex))
			{
				OutRepositoryRoot = OutRepositoryRoot.Left(LastSlashIndex);
			}
			else
			{
				OutRepositoryRoot.Empty();
			}
		}
	}
	if (!bFound)
	{
		OutRepositoryRoot = InPath; // If not found, return the provided dir as best possible root.
	}
	return bFound;
}

void GetUserConfig(const FString& InPathToGitBinary, const FString& InRepositoryRoot, FString& OutUserName, FString& OutUserEmail)
{
	bool bResults;
	TArray<FString> InfoMessages;
	TArray<FString> ErrorMessages;
	TArray<FString> Parameters;
	Parameters.Add(TEXT("user.name"));
	bResults = RunCommandInternal(
		TEXT("config"), InPathToGitBinary, InRepositoryRoot, Parameters, FAmethystGitSourceControlModule::GetEmptyStringArray(), InfoMessages, ErrorMessages);
	if (bResults && InfoMessages.Num() > 0)
	{
		OutUserName = InfoMessages[0];
	}
	else
	{
		OutUserName = TEXT("");
	}

	Parameters.Reset(1);
	Parameters.Add(TEXT("user.email"));
	InfoMessages.Reset();
	bResults &= RunCommandInternal(
		TEXT("config"), InPathToGitBinary, InRepositoryRoot, Parameters, FAmethystGitSourceControlModule::GetEmptyStringArray(), InfoMessages, ErrorMessages);
	if (bResults && InfoMessages.Num() > 0)
	{
		OutUserEmail = InfoMessages[0];
	}
	else
	{
		OutUserEmail = TEXT("");
	}
}

bool GetBranchName(const FString& InPathToGitBinary, const FString& InRepositoryRoot, FString& OutBranchName)
{
	const FAmethystGitSourceControlModule* AmethystGitSourceControl = FAmethystGitSourceControlModule::GetThreadSafe();
	if (!AmethystGitSourceControl)
	{
		return false;
	}
	const FAmethystGitSourceControlProvider& Provider = AmethystGitSourceControl->GetProvider();
	if (FPaths::IsSamePath(InRepositoryRoot, Provider.GetPathToRepositoryRoot()) && !Provider.GetBranchName().IsEmpty())
	{
		OutBranchName = Provider.GetBranchName();
		return true;
	}

	bool bResults;
	TArray<FString> InfoMessages;
	TArray<FString> ErrorMessages;
	TArray<FString> Parameters;
	Parameters.Add(TEXT("--short"));
	Parameters.Add(TEXT("--quiet")); // no error message while in detached HEAD
	Parameters.Add(TEXT("HEAD"));
	bResults = RunCommand(
		TEXT("symbolic-ref"),
		InPathToGitBinary,
		InRepositoryRoot,
		Parameters,
		FAmethystGitSourceControlModule::GetEmptyStringArray(),
		InfoMessages,
		ErrorMessages);
	if (bResults && InfoMessages.Num() > 0)
	{
		OutBranchName = InfoMessages[0];
	}
	else
	{
		Parameters.Reset(2);
		Parameters.Add(TEXT("-1"));
		Parameters.Add(TEXT("--format=\"%h\"")); // no error message while in detached HEAD
		bResults = RunCommand(
			TEXT("log"), InPathToGitBinary, InRepositoryRoot, Parameters, FAmethystGitSourceControlModule::GetEmptyStringArray(), InfoMessages, ErrorMessages);
		if (bResults && InfoMessages.Num() > 0)
		{
			OutBranchName = "HEAD detached at ";
			OutBranchName += InfoMessages[0];
		}
		else
		{
			bResults = false;
		}
	}

	return bResults;
}

bool GetRemoteBranchName(const FString& InPathToGitBinary, const FString& InRepositoryRoot, FString& OutBranchName)
{
	const FAmethystGitSourceControlModule* AmethystGitSourceControl = FAmethystGitSourceControlModule::GetThreadSafe();
	if (!AmethystGitSourceControl)
	{
		return false;
	}
	const FAmethystGitSourceControlProvider& Provider = AmethystGitSourceControl->GetProvider();
	if (FPaths::IsSamePath(InRepositoryRoot, Provider.GetPathToRepositoryRoot()) && !Provider.GetRemoteBranchName().IsEmpty())
	{
		OutBranchName = Provider.GetRemoteBranchName();
		return true;
	}

	TArray<FString> InfoMessages;
	TArray<FString> ErrorMessages;
	TArray<FString> Parameters;
	Parameters.Add(TEXT("--abbrev-ref"));
	Parameters.Add(TEXT("--symbolic-full-name"));
	Parameters.Add(TEXT("@{u}"));
	bool bResults = RunCommand(
		TEXT("rev-parse"),
		InPathToGitBinary,
		InRepositoryRoot,
		Parameters,
		FAmethystGitSourceControlModule::GetEmptyStringArray(),
		InfoMessages,
		ErrorMessages);
	if (bResults && InfoMessages.Num() > 0)
	{
		OutBranchName = InfoMessages[0];
	}
	if (!bResults && FPaths::IsSamePath(InRepositoryRoot, Provider.GetPathToRepositoryRoot()))
	{
		static bool bRunOnce = true;
		if (bRunOnce)
		{
			UE_LOG(
				LogSourceControl,
				Warning,
				TEXT("Upstream branch not found for the current branch, skipping current branch for remote check. Please push a remote branch."));
			bRunOnce = false;
		}
	}
	return bResults;
}

bool GetRemoteBranchesWildcard(const FString& InPathToGitBinary, const FString& InRepositoryRoot, const FString& PatternMatch, TArray<FString>& OutBranchNames)
{
	TArray<FString> InfoMessages;
	TArray<FString> ErrorMessages;
	TArray<FString> Parameters;
	Parameters.Add(TEXT("--remotes"));
	Parameters.Add(TEXT("--list"));
	bool bResults = RunCommand(TEXT("branch"), InPathToGitBinary, InRepositoryRoot, Parameters, { PatternMatch }, InfoMessages, ErrorMessages);
	if (bResults && InfoMessages.Num() > 0)
	{
		OutBranchNames = InfoMessages;
	}
	if (!bResults)
	{
		static bool bRunOnce = true;
		if (bRunOnce)
		{
			UE_LOG(LogSourceControl, Warning, TEXT("No remote branches matching pattern \"%s\" were found."), *PatternMatch);
			bRunOnce = false;
		}
	}
	return bResults;
}

bool GetCommitInfo(const FString& InPathToGitBinary, const FString& InRepositoryRoot, FString& OutCommitId, FString& OutCommitSummary)
{
	bool bResults;
	TArray<FString> InfoMessages;
	TArray<FString> ErrorMessages;
	TArray<FString> Parameters;
	Parameters.Add(TEXT("-1"));
	Parameters.Add(TEXT("--format=\"%H %s\""));
	bResults = RunCommandInternal(
		TEXT("log"), InPathToGitBinary, InRepositoryRoot, Parameters, FAmethystGitSourceControlModule::GetEmptyStringArray(), InfoMessages, ErrorMessages);
	if (bResults && InfoMessages.Num() > 0)
	{
		OutCommitId = InfoMessages[0].Left(40);
		OutCommitSummary = InfoMessages[0].RightChop(41);
	}

	return bResults;
}

bool QueryRemotes(const FString& InPathToGitBinary, const FString& InRepositoryRoot, bool& bOutHasRemote, TArray<FString>& OutErrors)
{
	TArray<FString> Remotes;
	if (InRepositoryRoot.IsEmpty() || !RunCommand(TEXT("remote"), InPathToGitBinary, InRepositoryRoot, {}, {}, Remotes, OutErrors))
	{
		return false;
	}
	bOutHasRemote = !Remotes.IsEmpty();
	return true;
}

bool GetRemoteUrl(const FString& InPathToGitBinary, const FString& InRepositoryRoot, FString& OutRemoteUrl)
{
	TArray<FString> InfoMessages;
	TArray<FString> ErrorMessages;
	TArray<FString> Parameters;
	Parameters.Add(TEXT("get-url"));
	Parameters.Add(TEXT("origin"));
	const bool bResults = RunCommandInternal(
		TEXT("remote"), InPathToGitBinary, InRepositoryRoot, Parameters, FAmethystGitSourceControlModule::GetEmptyStringArray(), InfoMessages, ErrorMessages);
	if (bResults && InfoMessages.Num() > 0)
	{
		OutRemoteUrl = InfoMessages[0];
	}

	return bResults;
}

TArray<FString> GetProjectContentDirectories(const FString& ProjectDirectory, const TArray<FString>& PluginContentDirectories)
{
	TArray<FString> Roots{ ProjectDirectory / TEXT("Content/") };
	for (const FString& Directory : PluginContentDirectories)
	{
		FString FullPath = FPaths::ConvertRelativePathToFull(Directory);
		FPaths::NormalizeDirectoryName(FullPath);
		if (FPaths::IsUnderDirectory(FullPath, ProjectDirectory))
		{
			Roots.AddUnique(FullPath / TEXT(""));
		}
	}
	return Roots;
}

TArray<FString> GetSourceControlledAssetPaths()
{
	return { FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir()),
			 FPaths::ConvertRelativePathToFull(FPaths::ProjectConfigDir()),
			 FPaths::ConvertRelativePathToFull(FPaths::ProjectPluginsDir()),
			 FPaths::ConvertRelativePathToFull(FPaths::GetProjectFilePath()) };
}

bool RunCommand(
	const FString& InCommand,
	const FString& InPathToGitBinary,
	const FString& InRepositoryRoot,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	TArray<FString>& OutResults,
	TArray<FString>& OutErrorMessages)
{
	bool bResult = true;

	if (InFiles.Num() > AmethystGitSourceControlConstants::MaxFilesPerBatch)
	{
		// Batch files up so we dont exceed command-line limits
		int32 FileCount = 0;
		while (FileCount < InFiles.Num())
		{
			if (FAmethystGitSourceControlCommand::IsQueryCanceled())
			{
				return false;
			}
			TArray<FString> FilesInBatch;
			for (int32 FileIndex = 0; FileCount < InFiles.Num() && FileIndex < AmethystGitSourceControlConstants::MaxFilesPerBatch; FileIndex++, FileCount++)
			{
				FilesInBatch.Add(InFiles[FileCount]);
			}

			TArray<FString> BatchResults;
			TArray<FString> BatchErrors;
			bResult &= RunCommandInternal(InCommand, InPathToGitBinary, InRepositoryRoot, InParameters, FilesInBatch, BatchResults, BatchErrors);
			OutResults += BatchResults;
			OutErrorMessages += BatchErrors;
		}
	}
	else
	{
		bResult = RunCommandInternal(InCommand, InPathToGitBinary, InRepositoryRoot, InParameters, InFiles, OutResults, OutErrorMessages);
	}

	return bResult;
}

FString GetLfsExecutable()
{
	const auto* Module = FAmethystGitSourceControlModule::GetThreadSafe();
	if (!Module)
	{
		return {};
	}
	FString Path = Module->AccessSettings().GetLfsBinaryPath();
	if (Path.IsEmpty())
	{
#if AMETHYST_GIT_BUNDLED_LFS
		const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("AmethystGitSourceControl"));
		if (!Plugin)
		{
			return {};
		}
#if PLATFORM_WINDOWS
		Path = Plugin->GetBaseDir() / TEXT("git-lfs.exe");
#elif PLATFORM_MAC && PLATFORM_CPU_ARM_FAMILY
		Path = Plugin->GetBaseDir() / TEXT("git-lfs-mac-arm64");
#elif PLATFORM_MAC
		Path = Plugin->GetBaseDir() / TEXT("git-lfs-mac-amd64");
#elif PLATFORM_LINUX
		Path = Plugin->GetBaseDir() / TEXT("git-lfs");
#else
		return {};
#endif
		Path = FPaths::ConvertRelativePathToFull(Path);
#else
		UE_LOG(LogSourceControl, Warning, TEXT("Set Git LFS Path in revision control settings to use Git LFS with this installation."));
		return {};
#endif
	}

	FPaths::NormalizeFilename(Path);
	if (FPaths::IsRelative(Path) || Path.Contains(TEXT("\"")) || Path.Contains(TEXT("\n")) || Path.Contains(TEXT("\r")) || !FPaths::FileExists(Path))
	{
		UE_LOG(LogSourceControl, Warning, TEXT("Git LFS executable not found or invalid: %s"), *Path);
		return {};
	}
	return Path;
}

FString QuoteLfsExecutable(const FString& Path)
{
	// Git evaluates filter and alias definitions with its POSIX shell, including on Windows.
	return TEXT("'") + Path.Replace(TEXT("'"), TEXT("'\\''")) + TEXT("'");
}

bool RunLFSCommand(
	const FString& InCommand,
	const FString& InRepositoryRoot,
	const FString& GitBinary,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	TArray<FString>& OutResults,
	TArray<FString>& OutErrorMessages,
	const FString& VerifiedFile)
{
	const FString Lfs = GetLfsExecutable();
	if (Lfs.IsEmpty() || InRepositoryRoot.IsEmpty())
	{
		OutErrorMessages.Add(TEXT("Check the repository and Git LFS Path in revision control settings."));
		return false;
	}
	const FString Root = FPaths::ConvertRelativePathToFull(InRepositoryRoot);
	FString Prefix = InCommand;
	FString Binary = Lfs;
	if (InCommand == TEXT("unlock") && !GitBinary.IsEmpty())
	{
		// Only bypass the LFS attribute scan when RemoveLockedFile will restore permissions.
		// A cache miss leaves the official client's own read-only handling intact.
		const auto* Module = FAmethystGitSourceControlModule::GetThreadSafe();
		const FString User = Module ? Module->GetProvider().GetLockUser() : FString();
		const auto Managed = [&](const FString& File)
		{
			return !User.IsEmpty() && FAmethystGitLockedFilesCache::Get().HasOwner(InRepositoryRoot, File, User);
		};
		const bool bManaged = InFiles.IsEmpty() ? !VerifiedFile.IsEmpty() && Managed(VerifiedFile)
												: !InFiles.ContainsByPredicate(
													  [&](const FString& File)
													  {
														  return !Managed(Root / File);
													  });
		if (bManaged)
		{
			// Scope -c to Git, never git-lfs. The alias forwards the original argv unchanged.
			Binary = GitBinary;
			Prefix = TEXT("-c lfs.setlockablereadonly=false -c \"alias.amethyst-lfs=!exec ") + QuoteLfsExecutable(Lfs) + TEXT("\" amethyst-lfs unlock");
		}
	}
	for (const FString& Parameter : InParameters)
	{
		Prefix += TEXT(" ") + Parameter;
	}
	int32 Index = 0;
	do
	{
		FString Arguments = Prefix;
		if (Index < InFiles.Num())
		{
			Arguments += TEXT(" --");
		}
		const int32 End = FMath::Min(Index + AmethystGitSourceControlConstants::MaxFilesPerBatch, InFiles.Num());
		while (Index < End)
		{
			const FString& File = InFiles[Index++];
			if (File.Contains(TEXT("\"")) || File.Contains(TEXT("\n")) || File.Contains(TEXT("\r")))
			{
				OutErrorMessages.Add(TEXT("Invalid Git LFS path."));
				return false;
			}
			Arguments += TEXT(" \"") + File + TEXT("\"");
		}
		int32 Code = -1;
		FString Output, Errors;
		// Git LFS resolves the repository from its working directory. It does not accept Git's -C.
		const bool bRan = AmethystGitProcess::RunText(Binary, Arguments, InCommand, Code, Output, Errors, *Root);
		TArray<FString> Lines;
		Output.ParseIntoArrayLines(Lines);
		OutResults.Append(Lines);
		Errors.ParseIntoArrayLines(Lines);
		if (!bRan || Code != 0)
		{
			OutErrorMessages.Append(Lines);
			if (Lines.IsEmpty() && !FAmethystGitSourceControlCommand::IsQueryCanceled())
			{
				OutErrorMessages.Add(FString::Printf(TEXT("Git LFS %s failed (exit %d)."), *InCommand, Code));
			}
			if (InCommand == TEXT("lock") || InCommand == TEXT("unlock"))
			{
				FAmethystGitLockedFilesCache::Get().Invalidate(InRepositoryRoot);
			}
			return false;
		}
		if (InCommand != TEXT("locks"))
		{
			OutResults.Append(Lines);
		}
	} while (Index < InFiles.Num());
	return true;
}

// Run a Git "commit" command by batches
bool RunCommit(
	const FString& InPathToGitBinary,
	const FString& InRepositoryRoot,
	const TArray<FString>& InParameters,
	const TArray<FString>& InFiles,
	TArray<FString>& OutResults,
	TArray<FString>& OutErrorMessages)
{
	if (InFiles.IsEmpty())
	{
		OutErrorMessages.Add(TEXT("Cannot commit an empty file selection."));
		return false;
	}
	// A staged deletion is absent from both the index and disk. Git rejects it in
	// an add pathspec, but still needs the old HEAD path for a selective commit.
	const TArray<FString> Existing = InFiles.FilterByPredicate(
		[&InRepositoryRoot](const FString& Path)
		{
			const FString FullPath = FPaths::ConvertRelativePathToFull(InRepositoryRoot, Path);
			return FPaths::FileExists(FullPath) || FPaths::DirectoryExists(FullPath);
		});
	if (!Existing.IsEmpty() &&
		!RunCommand(TEXT("--literal-pathspecs add"), InPathToGitBinary, InRepositoryRoot, { TEXT("-A"), TEXT("--") }, Existing, OutResults, OutErrorMessages))
	{
		return false;
	}

	for (int32 Start = 0; Start < InFiles.Num(); Start += AmethystGitSourceControlConstants::MaxFilesPerBatch)
	{
		TArray<FString> Parameters = InParameters;
		if (Start > 0)
		{
			Parameters.Add(TEXT("--amend"));
		}
		Parameters.Add(TEXT("--"));
		TArray<FString> Batch;
		Batch.Append(InFiles.GetData() + Start, FMath::Min<int32>(InFiles.Num() - Start, AmethystGitSourceControlConstants::MaxFilesPerBatch));
		TArray<FString> Messages, Errors;
		const bool bCommitted =
			RunCommandInternal(TEXT("--literal-pathspecs commit"), InPathToGitBinary, InRepositoryRoot, Parameters, Batch, Messages, Errors);
		OutResults.Append(MoveTemp(Messages));
		OutErrorMessages.Append(MoveTemp(Errors));
		if (!bCommitted)
		{
			return false;
		}
	}
	return true;
}

/**
 * Parse informations on a file locked with Git LFS
 *
 * Examples output of "git lfs locks":
Content\ThirdPersonBP\Blueprints\ThirdPersonCharacter.uasset    SRombauts       ID:891
Content\ThirdPersonBP\Blueprints\ThirdPersonCharacter.uasset                    ID:891
Content\ThirdPersonBP\Blueprints\ThirdPersonCharacter.uasset    ID:891
 */
class FAmethystGitLfsLocksParser
{
public:
	FAmethystGitLfsLocksParser(const FString& InRepositoryRoot, const FString& InStatus, const bool bAbsolutePaths = true, const bool bAssumeLocalOwner = true)
	{
		TArray<FString> Informations;
		InStatus.ParseIntoArray(Informations, TEXT("\t"), true);

		if (Informations.Num() >= 2)
		{
			Informations[0].TrimEndInline(); // Trim whitespace from the end of the filename
			Informations[1].TrimEndInline(); // Trim whitespace from the end of the username
			if (bAbsolutePaths)
				LocalFilename = FPaths::ConvertRelativePathToFull(InRepositoryRoot, Informations[0]);
			else
				LocalFilename = Informations[0];
			// Filename ID (or we expect it to be the username, but it's empty, or is the ID, we have to assume it's the current user)
			if (Informations.Num() == 2 || Informations[1].IsEmpty() || Informations[1].StartsWith(TEXT("ID:")))
			{
				// Display callers retain the legacy fallback. Unlock requires explicit ownership.
				if (bAssumeLocalOwner)
				{
					LockUser = FAmethystGitSourceControlModule::Get().GetProvider().GetLockUser();
				}
			}
			// Filename Username ID
			else
			{
				LockUser = MoveTemp(Informations[1]);
			}
		}
	}

	// Filename on disk
	FString LocalFilename;
	// Name of user who has file locked
	FString LockUser;
};

bool ParseSubmittedChanges(const TArray<FString>& Rows, TArray<FString>& OutFiles, TArray<FString>& OutDeleted)
{
	OutFiles.Reset();
	OutDeleted.Reset();
	TSet<FString> Seen;
	for (const FString& Row : Rows)
	{
		if (Row.Len() < 3 || Row[1] != '\t' || !FString(TEXT("ADMT")).Contains(Row.Left(1), ESearchCase::CaseSensitive))
		{
			OutFiles.Reset();
			OutDeleted.Reset();
			return false;
		}

		// A retry without an upstream can list the same file in multiple commits.
		// Its newest change wins, including a re-add following an earlier deletion.
		FString File = Row.Mid(2);
		bool bAlreadySeen = false;
		Seen.Add(File, &bAlreadySeen);
		if (!bAlreadySeen)
		{
			if (Row[0] == 'D')
			{
				OutDeleted.Add(File);
			}
			OutFiles.Add(MoveTemp(File));
		}
	}
	return true;
}

bool CollectSubmittedLocks(
	const FString& RepositoryRoot,
	const FString& LockUser,
	const TArray<FString>& SubmittedFiles,
	bool bPushSucceeded,
	TFunctionRef<bool(TArray<FString>&)> QueryLocks,
	TArray<FString>& OutFiles)
{
	OutFiles.Reset();
	if (!bPushSucceeded || SubmittedFiles.IsEmpty())
	{
		return true;
	}
	TArray<FString> Results;
	if (RepositoryRoot.IsEmpty() || LockUser.IsEmpty() || !QueryLocks(Results))
	{
		return false;
	}

	// Match the exact submitted paths. A missing file is normal after committing a deletion.
	TSet<FString> Remaining(SubmittedFiles);
	for (const FString& Result : Results)
	{
		const FAmethystGitLfsLocksParser Lock(RepositoryRoot, Result, true, false);
		if (Lock.LockUser.Equals(LockUser, ESearchCase::CaseSensitive) && FPaths::IsUnderDirectory(Lock.LocalFilename, RepositoryRoot) &&
			Remaining.Remove(Lock.LocalFilename) > 0)
		{
			OutFiles.Add(Lock.LocalFilename);
		}
	}
	return true;
}

/**
 * @brief Extract the relative filename from a Git status result.
 *
 * Examples of status results:
M  Content/Textures/T_Perlin_Noise_M.uasset
R  Content/Textures/T_Perlin_Noise_M.uasset -> Content/Textures/T_Perlin_Noise_M2.uasset
?? Content/Materials/M_Basic_Wall.uasset
!! BasicCode.sln
 *
 * @param[in] InResult One line of status
 * @return Relative filename extracted from the line of status
 *
 * @see FAmethystGitStatusFileMatcher and StateFromGitStatus()
 */
static FString FilenameFromGitStatus(const FString& InResult)
{
	int32 RenameIndex;
	FString Result;
	if (InResult.FindLastChar('>', RenameIndex))
	{
		// Extract only the second part of a rename "from -> to"
		Result = InResult.RightChop(RenameIndex + 2);
	}
	else
	{
		// Extract the relative filename from the Git status result (after the 2 letters status and 1 space)
		Result = InResult.RightChop(3);
	}
	return Result.TrimQuotes();
}

/** Match the relative filename of a Git status result with a provided absolute filename */
class FAmethystGitStatusFileMatcher
{
public:
	FAmethystGitStatusFileMatcher(const FString& InAbsoluteFilename) : AbsoluteFilename(InAbsoluteFilename) {}

	bool operator()(const FString& InResult) const { return AbsoluteFilename.Contains(FilenameFromGitStatus(InResult)); }

private:
	const FString& AbsoluteFilename;
};

/**
 * Extract and interpret the file state from the given Git status result.
 * @see http://git-scm.com/docs/git-status
 * ' ' = unmodified
 * 'M' = modified
 * 'A' = added
 * 'D' = deleted
 * 'R' = renamed
 * 'C' = copied
 * 'U' = updated but unmerged
 * '?' = unknown/untracked
 * '!' = ignored
 */
class FAmethystGitStatusParser
{
public:
	FAmethystGitStatusParser(const FString& InResult)
	{
		TCHAR IndexState = InResult[0];
		TCHAR WCopyState = InResult[1];
		if ((IndexState == 'U' || WCopyState == 'U') || (IndexState == 'A' && WCopyState == 'A') || (IndexState == 'D' && WCopyState == 'D'))
		{
			// "Unmerged" conflict cases are generally marked with a "U",
			// but there are also the special cases of both "A"dded, or both "D"eleted
			FileState = EFileState::Unmerged;
			TreeState = ETreeState::Working;
			return;
		}

		// Match changelist precedence when both columns contain changes (e.g. MM).
		TreeState = IndexState == ' ' ? ETreeState::Working : ETreeState::Staged;

		if (IndexState == '?' || WCopyState == '?')
		{
			TreeState = ETreeState::Untracked;
			FileState = EFileState::Unknown;
		}
		else if (IndexState == '!' || WCopyState == '!')
		{
			TreeState = ETreeState::Ignored;
			FileState = EFileState::Unknown;
		}
		else if (IndexState == 'A')
		{
			FileState = EFileState::Added;
		}
		else if (IndexState == 'D')
		{
			FileState = EFileState::Deleted;
		}
		else if (WCopyState == 'D')
		{
			FileState = EFileState::Missing;
		}
		else if (IndexState == 'M' || WCopyState == 'M')
		{
			FileState = EFileState::Modified;
		}
		else if (IndexState == 'R')
		{
			FileState = EFileState::Renamed;
		}
		else if (IndexState == 'C')
		{
			FileState = EFileState::Copied;
		}
		else
		{
			// Unmodified never yield a status
			FileState = EFileState::Unknown;
		}
	}

	EFileState::Type FileState;
	ETreeState::Type TreeState;
};

static bool IsFullObjectId(const FString& Id)
{
	if (Id.Len() != 40 && Id.Len() != 64)
	{
		return false;
	}
	for (TCHAR Digit : Id)
	{
		if (!FChar::IsHexDigit(Digit))
		{
			return false;
		}
	}
	return true;
}

bool SplitConflictRequest(const FString& Request, FString& OutFile, FString& OutId)
{
	if (!Request.Split(TEXT("#"), &OutFile, &OutId, ESearchCase::CaseSensitive, ESearchDir::FromEnd) || OutFile.IsEmpty() || OutFile.Contains(TEXT("\"")) ||
		!IsFullObjectId(OutId))
	{
		OutFile.Reset();
		OutId.Reset();
		return false;
	}
	return true;
}

bool ParseConflictStages(const TArray<FString>& Records, FAmethystGitConflictStages& OutStages)
{
	OutStages = {};
	if (Records.Num() != 3)
	{
		return false;
	}

	FAmethystGitConflictStages Parsed;
	FString* const Slots[] = { &Parsed.BaseId, &Parsed.OursId, &Parsed.TheirsId };
	for (const FString& Record : Records)
	{
		// Git separates "<mode> <object> <stage>" from the path with the first tab.
		FString Metadata;
		FString Path;
		if (!Record.Split(TEXT("\t"), &Metadata, &Path, ESearchCase::CaseSensitive))
		{
			return false;
		}
		Path.RemoveFromEnd(TEXT("\r"));
		if (Path.IsEmpty() || Path.StartsWith(TEXT("\"")) || (!Parsed.Filename.IsEmpty() && !Parsed.Filename.Equals(Path, ESearchCase::CaseSensitive)))
		{
			return false;
		}
		Parsed.Filename = MoveTemp(Path);

		TArray<FString> Fields;
		Metadata.ParseIntoArray(Fields, TEXT(" "), true);
		if (Fields.Num() != 3 || Fields[0].Len() != 6 || !IsFullObjectId(Fields[1]))
		{
			return false;
		}
		for (TCHAR Digit : Fields[0])
		{
			if (Digit < '0' || Digit > '7')
			{
				return false;
			}
		}
		if (Fields[2].Len() != 1 || Fields[2][0] < '1' || Fields[2][0] > '3')
		{
			return false;
		}
		FString& Slot = *Slots[Fields[2][0] - '1'];
		if (!Slot.IsEmpty())
		{
			return false;
		}
		Slot = MoveTemp(Fields[1]);
	}

	if (Parsed.BaseId.Len() != Parsed.OursId.Len() || Parsed.BaseId.Len() != Parsed.TheirsId.Len())
	{
		return false;
	}
	OutStages = MoveTemp(Parsed);
	return true;
}

/** Read index stages for one literal path without changing the repository's Git settings. */
bool ReadConflictStages(const FString& Git, const FString& Root, const FString& File, FAmethystGitConflictStages& OutStages)
{
	TArray<FString> Errors;
	TArray<FString> Results;
	OutStages = {};
	return RunCommandInternal(
			   TEXT("-c core.quotePath=false --literal-pathspecs ls-files"), Git, Root, { TEXT("--unmerged"), TEXT("--") }, { File }, Results, Errors) &&
		ParseConflictStages(Results, OutStages);
}

static void RunGetConflictStatus(
	const FString& InPathToGitBinary, const FString& InRepositoryRoot, const FString& InFile, FAmethystGitSourceControlState& InOutFileState)
{
	FAmethystGitConflictStages Stages;
	if (!ReadConflictStages(InPathToGitBinary, InRepositoryRoot, InFile, Stages))
	{
		return;
	}

#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 3
	InOutFileState.PendingResolveInfo.BaseFile = Stages.Filename;
	InOutFileState.PendingResolveInfo.BaseRevision = MoveTemp(Stages.BaseId);
	InOutFileState.PendingResolveInfo.RemoteFile = MoveTemp(Stages.Filename);
	InOutFileState.PendingResolveInfo.RemoteRevision = MoveTemp(Stages.TheirsId);
#else
	InOutFileState.PendingMergeBaseFileHash = MoveTemp(Stages.BaseId);
#endif
}

TArray<TWeakObjectPtr<UPackage>> UnlinkPackages(const TArray<FString>& InPackageNames)
{
	check(IsInGameThread());
	TArray<TWeakObjectPtr<UPackage>> LoadedPackages;
	// UE-COPY: ContentBrowserUtils::SyncPathsFromSourceControl()
	if (InPackageNames.Num() > 0)
	{
		TArray<FString> PackagesToUnlink;
		for (const auto& Filename : InPackageNames)
		{
			FString PackageName;
			if (FPackageName::TryConvertFilenameToLongPackageName(Filename, PackageName))
			{
				PackagesToUnlink.Add(*PackageName);
			}
		}
		// Form a list of loaded packages to reload...
		LoadedPackages.Reserve(PackagesToUnlink.Num());
		for (const FString& PackageName : PackagesToUnlink)
		{
			UPackage* Package = FindPackage(nullptr, *PackageName);
			if (Package)
			{
				LoadedPackages.Emplace(Package);

				// Detach the linkers of any loaded packages so that SCC can overwrite the files...
				if (!Package->IsFullyLoaded())
				{
					FlushAsyncLoading();
					Package->FullyLoad();
				}
				ResetLoaders(Package);
			}
		}
	}
	return LoadedPackages;
}

TArray<UPackage*> ResolveLivePackages(const TArray<TWeakObjectPtr<UPackage>>& Pending)
{
	check(IsInGameThread());
	TArray<UPackage*> Live;
	Live.Reserve(Pending.Num());
	for (const TWeakObjectPtr<UPackage>& Entry : Pending)
	{
		if (UPackage* Package = Entry.Get())
		{
			Live.Add(Package);
		}
	}
	return Live;
}

void ReloadPackages(const TArray<TWeakObjectPtr<UPackage>>& InPackagesToReload)
{
	TArray<UPackage*> PackagesToReload = ResolveLivePackages(InPackagesToReload);
	TArray<TWeakObjectPtr<UPackage>> Deleted;
	PackagesToReload.RemoveAll(
		[&Deleted](UPackage* Package)
		{
			const FString Extension = Package->ContainsMap() ? FPackageName::GetMapPackageExtension() : FPackageName::GetAssetPackageExtension();
			FString Filename;
			if (!FPackageName::TryConvertLongPackageNameToFilename(Package->GetName(), Filename, Extension))
			{
				// A mount point can disappear during a pull. That does not imply a deletion.
				return true;
			}
			if (!FPaths::FileExists(Filename))
			{
				Deleted.Emplace(Package);
				return true;
			}
			return false;
		});

	if (!PackagesToReload.IsEmpty())
	{
		UPackageTools::ReloadPackages(PackagesToReload);
	}

	// Reloading a world may collect packages that were still live before the reload.
	TArray<UPackage*> PackagesToUnload = ResolveLivePackages(Deleted);
	if (!PackagesToUnload.IsEmpty())
	{
		UPackageTools::UnloadPackages(PackagesToUnload);
	}
}

/** Convert filename relative to the repository root to absolute path (inplace) */
void AbsoluteFilenames(const FString& InRepositoryRoot, TArray<FString>& InFileNames)
{
	for (auto& FileName : InFileNames)
	{
		FileName = FPaths::ConvertRelativePathToFull(InRepositoryRoot, FileName);
	}
}

/** Run a 'git ls-files' command to get all files tracked by Git recursively in a directory.
 *
 * Called in case of a "directory status" (no file listed in the command) when using the "Submit to Revision Control" menu.
 */
bool ListFilesInDirectoryRecurse(const FString& InPathToGitBinary, const FString& InRepositoryRoot, const FString& InDirectory, TArray<FString>& OutFiles)
{
	TArray<FString> ErrorMessages;
	TArray<FString> Directory;
	Directory.Add(InDirectory);
	const bool bResult = RunCommandInternal(
		TEXT("-c core.quotePath=false ls-files"),
		InPathToGitBinary,
		InRepositoryRoot,
		FAmethystGitSourceControlModule::GetEmptyStringArray(),
		Directory,
		OutFiles,
		ErrorMessages);
	AbsoluteFilenames(InRepositoryRoot, OutFiles);
	return bResult;
}

/** Parse the array of strings results of a 'git status' command for a directory
 *
 *  Called in case of a "directory status" (no file listed in the command) ONLY to detect Deleted/Missing/Untracked files
 * since those files are not listed by the 'git ls-files' command.
 *
 * @see #ParseFileStatusResult() above for an example of a 'git status' results
 */
static void ParseDirectoryStatusResult(
	const bool InUsingLfsLocking, const TMap<FString, FString>& InResults, TMap<FString, FAmethystGitSourceControlState>& OutStates)
{
	// Iterate on each line of result of the status command
	for (const auto& Result : InResults)
	{
		FAmethystGitSourceControlState FileState(Result.Key);
		if (!InUsingLfsLocking)
		{
			FileState.State.LockState = ELockState::Unlockable;
		}
		FAmethystGitStatusParser StatusParser(Result.Value);
		if ((EFileState::Deleted == StatusParser.FileState) || (EFileState::Missing == StatusParser.FileState) ||
			(ETreeState::Untracked == StatusParser.TreeState))
		{
			FileState.State.FileState = StatusParser.FileState;
			FileState.State.TreeState = StatusParser.TreeState;
			OutStates.Add(Result.Key, MoveTemp(FileState));
		}
	}
}

/** Parse the array of strings results of a 'git status' command for a provided list of files all in a common directory
 *
 * Called in case of a normal refresh of status on a list of assets in a the Content Browser (or user selected "Refresh" context menu).
 *
 * Example git status results:
M  Content/Textures/T_Perlin_Noise_M.uasset
R  Content/Textures/T_Perlin_Noise_M.uasset -> Content/Textures/T_Perlin_Noise_M2.uasset
?? Content/Materials/M_Basic_Wall.uasset
!! BasicCode.sln
*/
static void ParseFileStatusResult(
	const FString& InPathToGitBinary,
	const FString& InRepositoryRoot,
	const bool InUsingLfsLocking,
	const TSet<FString>& InFiles,
	const TMap<FString, FString>& InResults,
	TMap<FString, FAmethystGitSourceControlState>& OutStates)
{
	FAmethystGitSourceControlModule* AmethystGitSourceControl = FAmethystGitSourceControlModule::GetThreadSafe();
	if (!AmethystGitSourceControl)
	{
		return;
	}
	FAmethystGitSourceControlProvider& Provider = AmethystGitSourceControl->GetProvider();
	const FString& LfsUserName = Provider.GetLockUser();

	TMap<FString, FString> LockedFiles;
	TMap<FString, FString> Results = InResults;
	bool bCheckedLockedFiles = false;
	TArray<FString> ReadOnlyOwnedFiles;

	FString Result;

	// Iterate on all files explicitly listed in the command
	for (const auto& File : InFiles)
	{
		if (FAmethystGitSourceControlCommand::IsQueryCanceled())
		{
			return;
		}
		FAmethystGitSourceControlState FileState(File);
		FileState.State.FileState = EFileState::Unset;
		FileState.State.TreeState = ETreeState::Unset;
		FileState.State.LockState = ELockState::Unset;
		// Search the file in the list of status
		bool bFound = Results.RemoveAndCopyValue(File, Result);
		if (bFound)
		{
			// File found in status results; only the case for "changed" files
			FAmethystGitStatusParser StatusParser(Result);
#if UE_BUILD_DEBUG && GIT_DEBUG_STATUS
			UE_LOG(
				LogSourceControl,
				Log,
				TEXT("Status(%s) = '%s' => File:%d, Tree:%d"),
				*File,
				*Result,
				static_cast<int>(StatusParser.FileState),
				static_cast<int>(StatusParser.TreeState));
#endif

			FileState.State.FileState = StatusParser.FileState;
			FileState.State.TreeState = StatusParser.TreeState;
			if (FileState.IsConflicted())
			{
				// In case of a conflict (unmerged file) get the base revision to merge
				RunGetConflictStatus(InPathToGitBinary, InRepositoryRoot, File, FileState);
			}
		}
		else
		{
			FileState.State.FileState = EFileState::Unknown;
			// File not found in status
			if (FPaths::FileExists(File))
			{
				// usually means the file is unchanged,
				FileState.State.TreeState = ETreeState::Unmodified;
#if UE_BUILD_DEBUG && GIT_DEBUG_STATUS
				UE_LOG(LogSourceControl, Log, TEXT("Status(%s) not found but exists => unchanged"), *File);
#endif
			}
			else
			{
				// but also the case for newly created content: there is no file on disk until the content is saved for the first time
				FileState.State.TreeState = ETreeState::NotInRepo;
#if UE_BUILD_DEBUG && GIT_DEBUG_STATUS
				UE_LOG(LogSourceControl, Log, TEXT("Status(%s) not found and does not exists => new/not controled"), *File);
#endif
			}
		}
		if (!InUsingLfsLocking)
		{
			FileState.State.LockState = ELockState::Unlockable;
		}
		else
		{
			if (IsFileLFSLockable(File))
			{
				if (!bCheckedLockedFiles)
				{
					bCheckedLockedFiles = true;
					TArray<FString> ErrorMessages;
					GetAllLocks(InRepositoryRoot, InPathToGitBinary, ErrorMessages, LockedFiles);
					FTSMessageLog SourceControlLog("SourceControl");
					for (int32 ErrorIndex = 0; ErrorIndex < ErrorMessages.Num(); ++ErrorIndex)
					{
						SourceControlLog.Error(FText::FromString(ErrorMessages[ErrorIndex]));
					}
				}
				if (LockedFiles.Contains(File))
				{
					FileState.State.LockUser = LockedFiles[File];
					if (LfsUserName == FileState.State.LockUser)
					{
						FileState.State.LockState = ELockState::Locked;
						if (!LfsUserName.IsEmpty() && FPaths::IsUnderDirectory(File, InRepositoryRoot) && IFileManager::Get().IsReadOnly(*File))
						{
							ReadOnlyOwnedFiles.Add(File);
						}
					}
					else
					{
						FileState.State.LockState = ELockState::LockedOther;
					}
				}
				else
				{
					FileState.State.LockState = ELockState::NotLocked;
#if UE_BUILD_DEBUG && GIT_DEBUG_STATUS
					UE_LOG(LogSourceControl, Log, TEXT("Status(%s) Not Locked"), *File);
#endif
				}
			}
			else
			{
				FileState.State.LockState = ELockState::Unlockable;
			}


#if UE_BUILD_DEBUG && GIT_DEBUG_STATUS
			UE_LOG(LogSourceControl, Log, TEXT("Status(%s) Locked by '%s'"), *File, *FileState.State.LockUser);
#endif
		}
		OutStates.Add(File, MoveTemp(FileState));
	}

	// A different workstation can acquire a lock before this copy becomes read-only.
	// Verify the entire affected selection once. A cached display name alone cannot authorize a repair.
	if (!ReadOnlyOwnedFiles.IsEmpty() && !FAmethystGitSourceControlCommand::IsQueryCanceled())
	{
		TArray<FString> Rows;
		TArray<FString> Errors;
		TMap<FString, FString> Owned;
		if (RunLFSCommand(TEXT("locks"), InRepositoryRoot, InPathToGitBinary, { TEXT("--verify") }, {}, Rows, Errors) &&
			ParseVerifiedLocks(InRepositoryRoot, ReadOnlyOwnedFiles, Rows, Owned))
		{
			for (const auto& Pair : Owned)
			{
				if (FAmethystGitSourceControlCommand::IsQueryCanceled())
				{
					return;
				}
				FAmethystGitLockedFilesCache::Get().RestoreOwnedWriteAccess(InRepositoryRoot, Pair.Key, LfsUserName);
			}
		}
		else if (!FAmethystGitSourceControlCommand::IsQueryCanceled())
		{
			UE_LOG(LogSourceControl, Warning, TEXT("Could not verify Git LFS ownership. Read-only files were left unchanged."));
		}
	}

	// The above cannot detect deleted assets since there is no file left to enumerate (either by the Content Browser or by git ls-files)
	// => so we also parse the status results to explicitly look for Deleted/Missing assets
	ParseDirectoryStatusResult(InUsingLfsLocking, Results, OutStates);
}

void ParseStatusResults(
	const FString& InPathToGitBinary,
	const FString& InRepositoryRoot,
	const bool InUsingLfsLocking,
	const TArray<FString>& InFiles,
	const TMap<FString, FString>& InResults,
	TMap<FString, FAmethystGitSourceControlState>& OutStates)
{
	TSet<FString> Files;
	for (const auto& File : InFiles)
	{
		if (FPaths::DirectoryExists(File))
		{
			TArray<FString> DirectoryFiles;
			const bool bResult = ListFilesInDirectoryRecurse(InPathToGitBinary, InRepositoryRoot, File, DirectoryFiles);
			if (bResult)
			{
				for (const auto& InnerFile : DirectoryFiles)
				{
					Files.Add(InnerFile);
				}
			}
		}
		else
		{
			Files.Add(File);
		}
	}
	ParseFileStatusResult(InPathToGitBinary, InRepositoryRoot, InUsingLfsLocking, Files, InResults, OutStates);
}

void CheckRemote(
	const FString& InPathToGitBinary,
	const FString& InRepositoryRoot,
	const TArray<FString>& Files,
	TArray<FString>& OutErrorMessages,
	TMap<FString, FAmethystGitSourceControlState>& OutStates)
{
	// We can obtain a list of files that were modified between our remote branches and HEAD. Assumes that fetch has been run to get accurate info.

	// Gather valid remote branches
	FAmethystGitSourceControlModule* AmethystGitSourceControl = FAmethystGitSourceControlModule::GetThreadSafe();
	if (!AmethystGitSourceControl)
	{
		return;
	}
	FAmethystGitSourceControlProvider& Provider = AmethystGitSourceControl->GetProvider();
	const bool bProjectRoot = FPaths::IsSamePath(InRepositoryRoot, Provider.GetPathToRepositoryRoot());
	if (bProjectRoot && Provider.IsLocalOnly())
	{
		return;
	}
	// A submodule has its own upstream and does not inherit project branch policy.
	const TArray<FString> StatusBranches = bProjectRoot ? Provider.GetStatusBranchNames() : TArray<FString>{};

	TSet<FString> BranchesToDiff{ StatusBranches };

	bool bDiffAgainstRemoteCurrent = false;

	// Get the current branch's remote.
	FString CurrentBranchName;
	if (GetRemoteBranchName(InPathToGitBinary, InRepositoryRoot, CurrentBranchName))
	{
		// We have a valid remote, so diff against it.
		bDiffAgainstRemoteCurrent = true;
		// Ensure that the remote branch is in there.
		BranchesToDiff.Add(CurrentBranchName);
	}

	if (!BranchesToDiff.Num())
	{
		return;
	}

	TArray<FString> ErrorMessages;

	TArray<FString> LogResults;
	TArray<FString> DiffResults;
	TArray<FString> Intersection;

	TMap<FString, FString> NewerFiles;

	const FString AbsoluteProjectDirPath = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	const FString AbsolutePluginsDirPath = FPaths::Combine(AbsoluteProjectDirPath, "Plugins/");
	const FString AbsoluteBinariesDirPath = FPaths::Combine(AbsoluteProjectDirPath, "Binaries/");
	const FString AbsoluteChecksumFilePath = FPaths::Combine(AbsoluteProjectDirPath, ".checksum");

	// Restrict project comparisons to assets and build artifacts. Submodules own a separate tree.
	const TArray<FString> FilesToDiff = bProjectRoot ? TArray<FString>{ FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir()),
																		AbsoluteChecksumFilePath,
																		AbsoluteBinariesDirPath,
																		AbsolutePluginsDirPath }
													 : TArray<FString>{ InRepositoryRoot };

	TArray<FString> ParametersLog{ TEXT("--pretty="), TEXT("--name-only"), TEXT(""), TEXT("--") };
	for (auto& Branch : BranchesToDiff)
	{
		if (FAmethystGitSourceControlCommand::IsQueryCanceled())
		{
			return;
		}
		bool bCurrentBranch;
		if (bDiffAgainstRemoteCurrent && Branch.Equals(CurrentBranchName))
		{
			bCurrentBranch = true;
		}
		else
		{
			bCurrentBranch = false;
		}
		// empty defaults to HEAD
		// .. means commits in the right that are not in the left
		ParametersLog[2] = FString::Printf(TEXT("..%s"), *Branch);

		const bool bResultLog = RunCommand(TEXT("log"), InPathToGitBinary, InRepositoryRoot, ParametersLog, FilesToDiff, LogResults, ErrorMessages);
		if (bResultLog)
		{
			// Status Branches may not be initialized because they're not in use by the project. They can also be not initilaized in some other quirky circumstances
			// eg. When running multi client / dedicated server in editor without running them under the same process, those game instances will run as an editor instance
			// which means editor plugins are enabled and running, but they don't run UnrealEdEngine, so the status branches are not initialized.
			if (StatusBranches.Num() > 0)
			{
				// Check if the files state in the branch in which is changed is actually different from compared branch
				// This opens files for edit if they were modified in another branch but have since been reverted back to state in status.
				TArray<FString> DiffParametersLog{ TEXT("--pretty="), TEXT("--name-only"), FString::Printf(TEXT("...%s"), *Branch), TEXT(""), TEXT("--") };
				const bool bResultDiff =
					RunCommand(TEXT("diff"), InPathToGitBinary, InRepositoryRoot, DiffParametersLog, FilesToDiff, DiffResults, ErrorMessages);
				// Get the intersection of the 2 containers
				Intersection = DiffResults.FilterByPredicate(
					[&LogResults](const FString& ChangedFile)
					{
						return LogResults.Contains(ChangedFile);
					});
			}
			else
			{
				Intersection = LogResults;
			}

			for (const FString& NewerFileName : Intersection)
			{
				const FString& NewerFilePath = FPaths::ConvertRelativePathToFull(InRepositoryRoot, NewerFileName);

				// Don't care about mergeable files (.collection, .ini, .uproject, etc)
				if (!IsFileLFSLockable(NewerFileName))
				{
					// Check if there's newer binaries pending on this branch
					if (bCurrentBranch &&
						(NewerFilePath == AbsoluteChecksumFilePath || NewerFilePath.StartsWith(AbsoluteBinariesDirPath, ESearchCase::IgnoreCase) ||
						 NewerFilePath.StartsWith(AbsolutePluginsDirPath, ESearchCase::IgnoreCase)))
					{
						Provider.bPendingRestart = true;
					}
					continue;
				}

				if (bCurrentBranch || !NewerFiles.Contains(NewerFilePath))
				{
					NewerFiles.Add(NewerFilePath, Branch);
				}
			}
		}
		LogResults.Reset();
		DiffResults.Reset();
		Intersection.Reset();
	}

	for (const auto& NewFile : NewerFiles)
	{
		if (FAmethystGitSourceControlState* FileState = OutStates.Find(NewFile.Key))
		{
			FileState->State.RemoteState = NewFile.Value.Equals(CurrentBranchName) ? ERemoteState::NotAtHead : ERemoteState::NotLatest;
			FileState->State.HeadBranch = NewFile.Value;
		}
	}

	OutErrorMessages.Append(ErrorMessages);
}

const FTimespan CacheLimit = FTimespan::FromSeconds(30);

bool GetAllLocks(
	const FString& InRepositoryRoot,
	const FString& GitBinaryFallback,
	TArray<FString>& OutErrorMessages,
	TMap<FString, FString>& OutLocks,
	bool bInvalidateCache)
{
	FAmethystGitLockedFilesCache& Cache = FAmethystGitLockedFilesCache::Get();
	FDateTime LastUpdated;
	if (!bInvalidateCache)
	{
		Cache.Read(InRepositoryRoot, OutLocks, LastUpdated);
		if (FDateTime::Now() - LastUpdated <= CacheLimit)
		{
			return true;
		}
	}

	OutLocks.Reset();
	const uint64 Request = Cache.BeginRefresh(InRepositoryRoot);
	bool bResult = false;
	{
		// Our cache expired, or they asked us to expire cache. Query locks directly from the remote server.
		TArray<FString> ErrorMessages;
		TArray<FString> Results;
		bResult = RunLFSCommand(
			TEXT("locks"),
			InRepositoryRoot,
			GitBinaryFallback,
			FAmethystGitSourceControlModule::GetEmptyStringArray(),
			FAmethystGitSourceControlModule::GetEmptyStringArray(),
			Results,
			OutErrorMessages);
		if (FAmethystGitSourceControlCommand::IsQueryCanceled())
		{
			return false;
		}
		if (bResult)
		{
			for (const FString& Result : Results)
			{
				FAmethystGitLfsLocksParser LockFile(InRepositoryRoot, Result);
#if UE_BUILD_DEBUG && GIT_DEBUG_STATUS
				UE_LOG(LogSourceControl, Log, TEXT("LockedFile(%s, %s)"), *LockFile.LocalFilename, *LockFile.LockUser);
#endif
				OutLocks.Add(MoveTemp(LockFile.LocalFilename), MoveTemp(LockFile.LockUser));
			}
			Cache.Publish(InRepositoryRoot, Request, FDateTime::Now(), OutLocks);
			return bResult;
		}
		// We tried to invalidate the UE cache, but we failed for some reason. Try updating lock state from LFS cache.
		// Get the last known state of remote locks
		TArray<FString> Params;
		Params.Add(TEXT("--cached"));

		FAmethystGitSourceControlModule* AmethystGitSourceControl = FAmethystGitSourceControlModule::GetThreadSafe();
		if (!AmethystGitSourceControl)
		{
			bResult = false;
		}
		else
		{
			FAmethystGitSourceControlProvider& Provider = AmethystGitSourceControl->GetProvider();
			const FString& LockUser = Provider.GetLockUser();

			Results.Reset();
			bResult = RunLFSCommand(
				TEXT("locks"), InRepositoryRoot, GitBinaryFallback, Params, FAmethystGitSourceControlModule::GetEmptyStringArray(), Results, OutErrorMessages);
			for (const FString& Result : Results)
			{
				FAmethystGitLfsLocksParser LockFile(InRepositoryRoot, Result);
#if UE_BUILD_DEBUG && GIT_DEBUG_STATUS
				UE_LOG(LogSourceControl, Log, TEXT("LockedFile(%s, %s)"), *LockFile.LocalFilename, *LockFile.LockUser);
#endif
				// Only update remote locks
				if (LockFile.LockUser != LockUser)
				{
					OutLocks.Add(MoveTemp(LockFile.LocalFilename), MoveTemp(LockFile.LockUser));
				}
			}
			// Get the latest local state of our own locks
			Params.Reset(1);
			Params.Add(TEXT("--local"));

			Results.Reset();
			bResult &= RunLFSCommand(
				TEXT("locks"), InRepositoryRoot, GitBinaryFallback, Params, FAmethystGitSourceControlModule::GetEmptyStringArray(), Results, OutErrorMessages);
			for (const FString& Result : Results)
			{
				FAmethystGitLfsLocksParser LockFile(InRepositoryRoot, Result);
#if UE_BUILD_DEBUG && GIT_DEBUG_STATUS
				UE_LOG(LogSourceControl, Log, TEXT("LockedFile(%s, %s)"), *LockFile.LocalFilename, *LockFile.LockUser);
#endif
				// Only update local locks
				if (LockFile.LockUser == LockUser)
				{
					OutLocks.Add(MoveTemp(LockFile.LocalFilename), MoveTemp(LockFile.LockUser));
				}
			}
		}
	}
	if (!bResult)
	{
		// We can use our internally tracked local lock cache (an effective combination of --cached and --local)
		Cache.Read(InRepositoryRoot, OutLocks, LastUpdated);
		bResult = true;
	}
	return bResult;
}

void GetLockedFiles(const TArray<FString>& InFiles, TArray<FString>& OutFiles)
{
	FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
	FAmethystGitSourceControlProvider& Provider = AmethystGitSourceControl.GetProvider();

	TArray<TSharedRef<ISourceControlState, ESPMode::ThreadSafe>> LocalStates;
	Provider.GetState(InFiles, LocalStates, EStateCacheUsage::Use);
	for (const auto& State : LocalStates)
	{
		const auto& GitState = StaticCastSharedRef<FAmethystGitSourceControlState>(State);
		if (GitState->State.LockState == ELockState::Locked)
		{
			OutFiles.Add(GitState->GetFilename());
		}
	}
}

FString GetFullPathFromGitStatus(const FString& Result, const FString& InRepositoryRoot)
{
	const FString& RelativeFilename = FilenameFromGitStatus(Result);
	FString File = FPaths::ConvertRelativePathToFull(InRepositoryRoot, RelativeFilename);
	return File;
}

/**
 * @param[in] Binary Configured Git executable.
 * @param[in] Root Worktree that owns the selection.
 * @param[in] Paths Explicit files or directories to refresh.
 * @param[out] Rows One porcelain record per path, including deleted redirectors.
 * @param[out] Errors Diagnostics from Git.
 * @return True when all status batches completed successfully.
 */
static bool QueryStatusPaths(const FString& Binary, const FString& Root, const TArray<FString>& Paths, TArray<FString>& Rows, TArray<FString>& Errors)
{
	// Unreal submits paths individually. Keep both sides of a rename even after a cold cache refresh.
	return RunCommand(
		TEXT("-c core.quotePath=false --literal-pathspecs --no-optional-locks status"),
		Binary,
		Root,
		{ TEXT("--porcelain=v1"), TEXT("--no-renames"), TEXT("-uall"), TEXT("--") },
		Paths,
		Rows,
		Errors);
}

#if ENGINE_MAJOR_VERSION == 5
/** An empty selection replaces the full list. Otherwise only reconcile the queried paths. */
void PublishStatusRows(FAmethystGitSourceControlProvider& Provider, const FString& Root, TArray<FString> Results, TSet<FString> Paths)
{
	// Package saves read this cache on the game thread. Publish the complete snapshot there too.
	Provider.PublishChangelists(
		[&Provider, Root, Results = MoveTemp(Results), Paths = MoveTemp(Paths)]()
		{
			TSharedRef<FAmethystGitSourceControlChangelistState, ESPMode::ThreadSafe> StagedChangelist =
				Provider.GetStateInternal(FAmethystGitSourceControlChangelist::StagedChangelist);
			TSharedRef<FAmethystGitSourceControlChangelistState, ESPMode::ThreadSafe> WorkingChangelist =
				Provider.GetStateInternal(FAmethystGitSourceControlChangelist::WorkingChangelist);
			if (Paths.IsEmpty())
			{
				for (const auto& List : { StagedChangelist, WorkingChangelist })
				{
					for (const FSourceControlStateRef& State : List->Files)
					{
						StaticCastSharedRef<FAmethystGitSourceControlState>(State)->Changelist.Reset();
					}
					List->Files.Reset();
				}
			}
			else
			{
				const auto Selected = [&Paths](const FSourceControlStateRef& State)
				{
					return Paths.Contains(State->GetFilename());
				};
				StagedChangelist->Files.RemoveAll(Selected);
				WorkingChangelist->Files.RemoveAll(Selected);
				for (const FString& Path : Paths)
				{
					Provider.GetStateInternal(Path)->Changelist.Reset();
				}
			}

			for (const auto& Result : Results)
			{
				if (Result.Len() < 3)
				{
					continue;
				}
				const FString File = GetFullPathFromGitStatus(Result, Root);
				TSharedRef<FAmethystGitSourceControlState, ESPMode::ThreadSafe> State = Provider.GetStateInternal(File);
				// Staged check
				if (!TChar<TCHAR>::IsWhitespace(Result[0]) && Result[0] != TEXT('?'))
				{
					State->Changelist = FAmethystGitSourceControlChangelist::StagedChangelist;
					StagedChangelist->Files.Add(State);
					continue;
				}
				// Working check
				if (!TChar<TCHAR>::IsWhitespace(Result[1]))
				{
					State->Changelist = FAmethystGitSourceControlChangelist::WorkingChangelist;
					WorkingChangelist->Files.Add(State);
				}
			}
		});
}


bool UpdateChangelistStateByCommand()
{
	FAmethystGitSourceControlModule* Module = FAmethystGitSourceControlModule::GetThreadSafe();
	if (!Module)
	{
		return false;
	}
	FAmethystGitSourceControlProvider& Provider = Module->GetProvider();
	if (!Provider.IsGitAvailable())
	{
		return false;
	}
	const FString Root = Provider.GetPathToRepositoryRoot();
	const FString Content = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir());
	TArray<FString> Results, Errors;
	if (!FPaths::IsUnderDirectory(Content, Root) || !QueryStatusPaths(Provider.GetGitBinaryPath(), Root, { Content }, Results, Errors))
	{
		return false;
	}
	PublishStatusRows(Provider, Root, MoveTemp(Results));
	return true;
}
#endif

// Run a batch of Git "status" command to update status of given files and/or directories.
bool RunUpdateStatus(
	const FString& InPathToGitBinary,
	const FString& InRepositoryRoot,
	const bool InUsingLfsLocking,
	const TArray<FString>& InFiles,
	TArray<FString>& OutErrorMessages,
	TMap<FString, FAmethystGitSourceControlState>& OutStates,
	bool bRefreshChangelists,
	bool bPreparedFiles)
{
	if (FAmethystGitSourceControlCommand::IsQueryCanceled())
	{
		return false;
	}
	TArray<FString> StatusFiles = InFiles;
	FString StatusRepositoryRoot = InRepositoryRoot;
	if (!bPreparedFiles && !PrepareRepositoryFiles(StatusFiles, InPathToGitBinary, InRepositoryRoot, true, StatusRepositoryRoot, OutErrorMessages))
	{
		return false;
	}
	if (InFiles.Num() > 0 && StatusFiles.Num() == 0)
	{
		return true;
	}

	// Git status omits ignored files. Publish them explicitly without consulting LFS or the remote.
	const TSet<FString> Ignored = GetIgnoredPaths(InPathToGitBinary, StatusRepositoryRoot, StatusFiles);
	TArray<FString> RepoFiles;
	for (const FString& File : StatusFiles)
	{
		if (!File.StartsWith(StatusRepositoryRoot))
		{
			continue;
		}
		if (Ignored.Contains(File) && !FPaths::DirectoryExists(File))
		{
			FAmethystGitSourceControlState& State = OutStates.Add(File, FAmethystGitSourceControlState(File));
			State.State.TreeState = ETreeState::Ignored;
			State.State.LockState = ELockState::Unlockable;
		}
		else
		{
			// An ignored directory may still contain tracked assets.
			RepoFiles.Add(File);
		}
	}
	if (FAmethystGitSourceControlCommand::IsQueryCanceled())
	{
		return false;
	}
	if (RepoFiles.IsEmpty())
	{
		if (Ignored.IsEmpty())
		{
			return false;
		}
#if ENGINE_MAJOR_VERSION == 5
		if (auto* Module = FAmethystGitSourceControlModule::GetThreadSafe(); bRefreshChangelists && Module)
		{
			PublishStatusRows(Module->GetProvider(), StatusRepositoryRoot, {}, Ignored);
		}
#endif
		return true;
	}

	TArray<FString> Results;
	const bool bResult = QueryStatusPaths(InPathToGitBinary, StatusRepositoryRoot, RepoFiles, Results, OutErrorMessages);
	TMap<FString, FString> ResultsMap;
	for (const auto& Result : Results)
	{
		const FString& RelativeFilename = FilenameFromGitStatus(Result);
		const FString& File = FPaths::ConvertRelativePathToFull(StatusRepositoryRoot, RelativeFilename);
		ResultsMap.Add(File, Result);
	}
	if (bResult)
	{
		ParseStatusResults(InPathToGitBinary, StatusRepositoryRoot, InUsingLfsLocking, RepoFiles, ResultsMap, OutStates);
	}

#if ENGINE_MAJOR_VERSION == 5
	if (bRefreshChangelists && bResult && !FAmethystGitSourceControlCommand::IsQueryCanceled())
	{
		// Explicit file queries already contain the porcelain rows needed for the two lists.
		// Directory queries need a complete snapshot to remove stale membership.
		auto* Module = FAmethystGitSourceControlModule::GetThreadSafe();
		const FString Content = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir());
		if (bPreparedFiles && Module && FPaths::IsSamePath(StatusRepositoryRoot, Module->GetProvider().GetPathToRepositoryRoot()) &&
			!RepoFiles.ContainsByPredicate(
				[&Content](const FString& Path)
				{
					return !FPaths::IsUnderDirectory(Path, Content) || FPaths::DirectoryExists(Path);
				}))
		{
			PublishStatusRows(Module->GetProvider(), StatusRepositoryRoot, MoveTemp(Results), TSet<FString>(StatusFiles));
		}
		else
		{
			UpdateChangelistStateByCommand();
		}
	}
#endif

	if (FAmethystGitSourceControlCommand::IsQueryCanceled())
	{
		return false;
	}
	CheckRemote(InPathToGitBinary, StatusRepositoryRoot, RepoFiles, OutErrorMessages, OutStates);

	return bResult;
}

#if ENGINE_MAJOR_VERSION == 5
void UpdateFileStagingOnSaved(const FString& Filename, UPackage* Pkg, FObjectPostSaveContext ObjectSaveContext)
{
	UpdateFileStagingOnSavedInternal(Filename);
}

bool UpdateFileStagingOnSavedInternal(const FString& Filename)
{
	FAmethystGitSourceControlModule* Module = FAmethystGitSourceControlModule::GetThreadSafe();
	return Module && Module->GetProvider().QueueSavedFile(Filename);
}
#endif

// Run a Git `cat-file --filters` command to dump the binary content of a revision into a file.
bool RunDumpToFile(
	const FString& InPathToGitBinary, const FString& InRepositoryRoot, const FString& InParameter, const FString& InDumpFileName, const FString& InFilterPath)
{
	TArray<uint8> Bytes;
	return ReadRevisionBytes(InPathToGitBinary, InRepositoryRoot, InParameter, InFilterPath, Bytes) && FFileHelper::SaveArrayToFile(Bytes, *InDumpFileName);
}

bool ReadRevisionBytes(
	const FString& InPathToGitBinary, const FString& InRepositoryRoot, const FString& InParameter, const FString& InFilterPath, TArray<uint8>& OutBytes)
{
	OutBytes.Reset();
	int32 ReturnCode = -1;
	FString FullCommand;

	if (!InRepositoryRoot.IsEmpty())
	{
		// Specify the working copy (the root) of the git repository (before the command itself)
		FullCommand = TEXT("-C \"");
		FullCommand += InRepositoryRoot;
		FullCommand += TEXT("\" ");
	}

	// then the git command itself
	// Newer versions (2.9.3.windows.2) support smudge/clean filters used by Git LFS, git-fat, git-annex, etc
	FullCommand += TEXT("cat-file --filters ");

	if (!InFilterPath.IsEmpty())
	{
		FullCommand += TEXT("--path=\"") + InFilterPath + TEXT("\" ");
	}

	FullCommand += TEXT("\"") + InParameter + TEXT("\"");

	FString PathToGitOrEnvBinary = InPathToGitBinary;
#if PLATFORM_MAC
	// The Cocoa application does not inherit shell environment variables, so add the path expected to have git-lfs to PATH
	FString PathEnv = FPlatformMisc::GetEnvironmentVariable(TEXT("PATH"));
	FString GitInstallPath = FPaths::GetPath(InPathToGitBinary);

	TArray<FString> PathArray;
	PathEnv.ParseIntoArray(PathArray, FPlatformMisc::GetPathVarDelimiter());
	bool bHasGitInstallPath = false;
	for (auto Path : PathArray)
	{
		if (GitInstallPath.Equals(Path, ESearchCase::CaseSensitive))
		{
			bHasGitInstallPath = true;
			break;
		}
	}

	if (!bHasGitInstallPath)
	{
		PathToGitOrEnvBinary = FString("/usr/bin/env");
		FullCommand = FString::Printf(
			TEXT("PATH=\"%s%s%s\" \"%s\" %s"), *GitInstallPath, FPlatformMisc::GetPathVarDelimiter(), *PathEnv, *InPathToGitBinary, *FullCommand);
	}
#endif

	FString Diagnostics;
	if (!AmethystGitProcess::Run(
			PathToGitOrEnvBinary,
			FullCommand,
			TEXT("cat-file --filters"),
			ReturnCode,
			OutBytes,
			Diagnostics,
			InRepositoryRoot.IsEmpty() ? nullptr : *InRepositoryRoot) ||
		ReturnCode != 0)
	{
		OutBytes.Reset();
		UE_LOG(LogSourceControl, Error, TEXT("DumpToFile: ReturnCode=%d: %s"), ReturnCode, *Diagnostics);
		return false;
	}
	return true;
}

/**
 * Translate file actions from the given Git log --name-status command to keywords used by the Editor UI.
 *
 * @see https://www.kernel.org/pub/software/scm/git/docs/git-log.html
 * ' ' = unmodified
 * 'M' = modified
 * 'A' = added
 * 'D' = deleted
 * 'R' = renamed
 * 'C' = copied
 * 'T' = type changed
 * 'U' = updated but unmerged
 * 'X' = unknown
 * 'B' = broken pairing
 *
 * @see SHistoryRevisionListRowContent::GenerateWidgetForColumn(): "add", "edit", "delete", "branch" and "integrate" (everything else is taken like "edit")
 */
static FString LogStatusToString(TCHAR InStatus)
{
	switch (InStatus)
	{
		case TEXT(' '):
			return FString("unmodified");
		case TEXT('M'):
			return FString("modified");
		case TEXT('A'): // added: keyword "add" to display a specific icon instead of the default "edit" action one
			return FString("add");
		case TEXT('D'): // deleted: keyword "delete" to display a specific icon instead of the default "edit" action one
			return FString("delete");
		case TEXT('R'): // renamed keyword "branch" to display a specific icon instead of the default "edit" action one
			return FString("branch");
		case TEXT('C'): // copied keyword "branch" to display a specific icon instead of the default "edit" action one
			return FString("branch");
		case TEXT('T'):
			return FString("type changed");
		case TEXT('U'):
			return FString("unmerged");
		case TEXT('X'):
			return FString("unknown");
		case TEXT('B'):
			return FString("broked pairing");
	}

	return FString();
}

/**
 * Parse the array of strings results of a 'git log' command
 *
 * Example git log results:
commit 97a4e7626681895e073aaefd68b8ac087db81b0b
Author: Sébastien Rombauts <sebastien.rombauts@gmail.com>
Date:   2014-2015-05-15 21:32:27 +0200

	Another commit used to test History

	 - with many lines
	 - some <xml>
	 - and strange characteres $*+

M	Content/Blueprints/Blueprint_CeilingLight.uasset
R100	Content/Textures/T_Concrete_Poured_D.uasset Content/Textures/T_Concrete_Poured_D2.uasset

commit 355f0df26ebd3888adbb558fd42bb8bd3e565000
Author: Sébastien Rombauts <sebastien.rombauts@gmail.com>
Date:   2014-2015-05-12 11:28:14 +0200

	Testing git status, edit, and revert

A	Content/Blueprints/Blueprint_CeilingLight.uasset
C099	Content/Textures/T_Concrete_Poured_N.uasset Content/Textures/T_Concrete_Poured_N2.uasset
*/
static void ParseLogResults(const TArray<FString>& InResults, TAmethystGitSourceControlHistory& OutHistory)
{
	TSharedRef<FAmethystGitSourceControlRevision, ESPMode::ThreadSafe> SourceControlRevision = MakeShareable(new FAmethystGitSourceControlRevision);
	for (const auto& Result : InResults)
	{
		if (Result.StartsWith(TEXT("commit "))) // Start of a new commit
		{
			// End of the previous commit
			if (SourceControlRevision->RevisionNumber != 0)
			{
				OutHistory.Add(MoveTemp(SourceControlRevision));

				SourceControlRevision = MakeShareable(new FAmethystGitSourceControlRevision);
			}
			SourceControlRevision->CommitId = Result.RightChop(7);                          // Full commit SHA1 hexadecimal string
			SourceControlRevision->ShortCommitId = SourceControlRevision->CommitId.Left(8); // Short revision ; first 8 hex characters (max that can hold a 32
																							// bit integer)
			SourceControlRevision->CommitIdNumber = FParse::HexNumber(*SourceControlRevision->ShortCommitId);
			SourceControlRevision->RevisionNumber = -1; // RevisionNumber will be set at the end, based off the index in the History
		}
		else if (Result.StartsWith(TEXT("Author: "))) // Author name & email
		{
			// Remove the 'email' part of the UserName
			FString UserNameEmail = Result.RightChop(8);
			int32 EmailIndex = 0;
			if (UserNameEmail.FindLastChar('<', EmailIndex))
			{
				SourceControlRevision->UserName = UserNameEmail.Left(EmailIndex - 1);
			}
		}
		else if (Result.StartsWith(TEXT("Date:   "))) // Commit date
		{
			FString Date = Result.RightChop(8);
			SourceControlRevision->Date = FDateTime::FromUnixTimestamp(FCString::Atoi(*Date));
		}
		//	else if(Result.IsEmpty()) // empty line before/after commit message has already been taken care by FString::ParseIntoArray()
		else if (Result.StartsWith(TEXT("    "))) // Multi-lines commit message
		{
			SourceControlRevision->Description += Result.RightChop(4);
			SourceControlRevision->Description += TEXT("\n");
		}
		else // Name of the file, starting with an uppercase status letter ("A"/"M"...)
		{
			const TCHAR Status = Result[0];
			SourceControlRevision->Action = LogStatusToString(Status); // Readable action string ("Added", Modified"...) instead of "A"/"M"...
			// Take care of special case for Renamed/Copied file: extract the second filename after second tabulation
			int32 IdxTab;
			if (Result.FindLastChar('\t', IdxTab))
			{
				SourceControlRevision->Filename = Result.RightChop(IdxTab + 1); // relative filename
			}
		}
	}
	// End of the last commit
	if (SourceControlRevision->RevisionNumber != 0)
	{
		OutHistory.Add(MoveTemp(SourceControlRevision));
	}

	// Then set the revision number of each Revision based on its index (reverse order since the log starts with the most recent change)
	for (int32 RevisionIndex = 0; RevisionIndex < OutHistory.Num(); RevisionIndex++)
	{
		const auto& SourceControlRevisionItem = OutHistory[RevisionIndex];
		SourceControlRevisionItem->RevisionNumber = OutHistory.Num() - RevisionIndex;

		// Special case of a move ("branch" in Perforce term): point to the previous change (so the next one in the order of the log)
		if ((SourceControlRevisionItem->Action == "branch") && (RevisionIndex < OutHistory.Num() - 1))
		{
			SourceControlRevisionItem->BranchSource = OutHistory[RevisionIndex + 1];
		}
	}
}

/**
 * Extract the SHA1 identifier and size of a blob (file) from a Git "ls-tree" command.
 *
 * Example output for the command git ls-tree --long 7fdaeb2 Content/Blueprints/BP_Test.uasset
100644 blob a14347dc3b589b78fb19ba62a7e3982f343718bc   70731	Content/Blueprints/BP_Test.uasset
*/
class FAmethystGitLsTreeParser
{
public:
	/** Parse the unmerge status: extract the base SHA1 identifier of the file */
	FAmethystGitLsTreeParser(const TArray<FString>& InResults)
	{
		const FString& FirstResult = InResults[0];
		FileHash = FirstResult.Mid(12, 40);
		int32 IdxTab;
		if (FirstResult.FindChar('\t', IdxTab))
		{
			const FString SizeString = FirstResult.Mid(53, IdxTab - 53);
			FileSize = FCString::Atoi(*SizeString);
		}
	}

	FString FileHash; ///< SHA1 Id of the file (warning: not the commit Id)
	int32 FileSize;   ///< Size of the file (in bytes)
};

// Run a Git "log" command and parse it.
bool RunGetHistory(
	const FString& InPathToGitBinary,
	const FString& InRepositoryRoot,
	const FString& InFile,
	TArray<FString>& OutErrorMessages,
	TAmethystGitSourceControlHistory& OutHistory)
{
	bool bResults;
	{
		TArray<FString> Results;
		TArray<FString> Parameters;
		Parameters.Add(TEXT("--no-color"));
		Parameters.Add(TEXT("--follow")); // follow file renames
		Parameters.Add(TEXT("--date=raw"));
		Parameters.Add(TEXT("--name-status"));   // relative filename at this revision, preceded by a status character
		Parameters.Add(TEXT("--pretty=medium")); // make sure format matches expected in ParseLogResults
		Parameters.Add(TEXT("--max-count=250"));
		Parameters.Add(TEXT("--"));
		TArray<FString> Files;
		Files.Add(*InFile);
		bResults = RunCommand(TEXT("-c core.quotePath=false log"), InPathToGitBinary, InRepositoryRoot, Parameters, Files, Results, OutErrorMessages);
		if (bResults)
		{
			ParseLogResults(Results, OutHistory);
		}
	}
	for (auto& Revision : OutHistory)
	{
		if (FAmethystGitSourceControlCommand::IsQueryCanceled())
		{
			return false;
		}
		// Get file (blob) sha1 id and size
		TArray<FString> Results;
		TArray<FString> Parameters;
		Parameters.Add(TEXT("--long")); // Show object size of blob (file) entries.
		Parameters.Add(Revision->CommitId);
		TArray<FString> Files;
		Files.Add(*Revision->GetFilename());
		bResults &= RunCommand(TEXT("ls-tree"), InPathToGitBinary, InRepositoryRoot, Parameters, Files, Results, OutErrorMessages);
		if (bResults && Results.Num())
		{
			FAmethystGitLsTreeParser LsTree(Results);
			Revision->FileHash = LsTree.FileHash;
			Revision->FileSize = LsTree.FileSize;
		}
		Revision->PathToRepoRoot = InRepositoryRoot;
	}

	return bResults;
}

TArray<FString> RelativeFilenames(const TArray<FString>& InFileNames, const FString& InRelativeTo)
{
	TArray<FString> RelativeFiles;
	FString RelativeTo = InRelativeTo;

	// Ensure that the path ends w/ '/'
	if ((RelativeTo.Len() > 0) && (RelativeTo.EndsWith(TEXT("/"), ESearchCase::CaseSensitive) == false) &&
		(RelativeTo.EndsWith(TEXT("\\"), ESearchCase::CaseSensitive) == false))
	{
		RelativeTo += TEXT("/");
	}
	for (FString FileName : InFileNames) // string copy to be able to convert it inplace
	{
		if (FPaths::MakePathRelativeTo(FileName, *RelativeTo))
		{
			RelativeFiles.Add(FileName);
		}
	}

	return RelativeFiles;
}

TArray<FString> AbsoluteFilenames(const TArray<FString>& InFileNames, const FString& InRelativeTo)
{
	TArray<FString> AbsFiles;

	for (FString FileName : InFileNames) // string copy to be able to convert it inplace
	{
		AbsFiles.Add(FPaths::Combine(InRelativeTo, FileName));
	}

	return AbsFiles;
}

bool UpdateCachedStates(const TMap<const FString, FGitState>& InResults)
{
	if (InResults.Num() == 0)
	{
		return false;
	}

	FAmethystGitSourceControlModule* AmethystGitSourceControl = FAmethystGitSourceControlModule::GetThreadSafe();
	if (!AmethystGitSourceControl)
	{
		return false;
	}
	FAmethystGitSourceControlProvider& Provider = AmethystGitSourceControl->GetProvider();
	const bool bUsingGitLfsLocking = Provider.UsesCheckout();

	const FDateTime Now = bUsingGitLfsLocking ? FDateTime::Now() : FDateTime::MinValue();

	for (const auto& Pair : InResults)
	{
		TSharedRef<FAmethystGitSourceControlState, ESPMode::ThreadSafe> State = Provider.GetStateInternal(Pair.Key);
		const FGitState& NewState = Pair.Value;
		if (NewState.FileState != EFileState::Unset)
		{
			// Invalid transition
			if (NewState.FileState == EFileState::Added && !State->IsConflicted() && !State->IsUnknown() && !State->IsIgnored() && !State->CanAdd())
			{
				continue;
			}
			State->State.FileState = NewState.FileState;
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 3
			// A full status replaces the previous conflict. Lock-only updates leave it intact.
			State->PendingResolveInfo = State->IsConflicted() && NewState.ResolveInfo.IsValid() ? *NewState.ResolveInfo : ISourceControlState::FResolveInfo{};
#endif
		}
		if (NewState.TreeState != ETreeState::Unset)
		{
			State->State.TreeState = NewState.TreeState;
		}
		// If we're updating lock state, also update user
		if (NewState.LockState != ELockState::Unset)
		{
			State->State.LockState = NewState.LockState;
			State->State.LockUser = NewState.LockUser;
		}
		if (NewState.RemoteState != ERemoteState::Unset)
		{
			State->State.RemoteState = NewState.RemoteState;
			if (NewState.RemoteState == ERemoteState::UpToDate)
			{
				State->State.HeadBranch = TEXT("");
			}
			else
			{
				State->State.HeadBranch = NewState.HeadBranch;
			}
		}
		State->TimeStamp = Now;

		// Ignore rules can change independently of the file between consecutive forced refreshes.
		if (State->IsIgnored() || State->CanAdd())
		{
			Provider.RemoveFileFromIgnoreForceCache(State->LocalFilename);
		}
		else
		{
			Provider.AddFileToIgnoreForceCache(State->LocalFilename);
		}
	}

	return true;
}

bool CollectNewStates(const TMap<FString, FAmethystGitSourceControlState>& InStates, TMap<const FString, FGitState>& OutResults)
{
	if (InStates.Num() == 0)
	{
		return false;
	}

	for (const auto& InState : InStates)
	{
		FGitState& Snapshot = OutResults.Add(InState.Key, InState.Value.State);
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 3
		if (InState.Value.IsConflicted() && InState.Value.PendingResolveInfo.IsValid())
		{
			Snapshot.ResolveInfo = MakeShared<ISourceControlState::FResolveInfo, ESPMode::ThreadSafe>(InState.Value.PendingResolveInfo);
		}
#endif
	}

	return true;
}

bool CollectNewStates(
	const TArray<FString>& InFiles,
	TMap<const FString, FGitState>& OutResults,
	EFileState::Type FileState,
	ETreeState::Type TreeState,
	ELockState::Type LockState,
	ERemoteState::Type RemoteState)
{
	if (InFiles.Num() == 0)
	{
		return false;
	}

	FGitState NewState;
	NewState.FileState = FileState;
	NewState.TreeState = TreeState;
	NewState.LockState = LockState;
	NewState.RemoteState = RemoteState;

	for (const auto& File : InFiles)
	{
		FGitState& State = OutResults.FindOrAdd(File, NewState);
		if (NewState.FileState != EFileState::Unset)
		{
			State.FileState = NewState.FileState;
		}
		if (NewState.TreeState != ETreeState::Unset)
		{
			State.TreeState = NewState.TreeState;
		}
		if (NewState.LockState != ELockState::Unset)
		{
			State.LockState = NewState.LockState;
		}
		if (NewState.RemoteState != ERemoteState::Unset)
		{
			State.RemoteState = NewState.RemoteState;
		}
	}

	return true;
}

/**
 * Helper struct for RemoveRedundantErrors()
 */
struct FRemoveRedundantErrors
{
	FRemoveRedundantErrors(const FString& InFilter) : Filter(InFilter) {}

	bool operator()(const FString& String) const
	{
		if (String.Contains(Filter))
		{
			return true;
		}

		return false;
	}

	/** The filter string we try to identify in the reported error */
	FString Filter;
};

void RemoveRedundantErrors(FAmethystGitSourceControlCommand& InCommand, const FString& InFilter)
{
	bool bFoundRedundantError = false;
	for (auto Iter(InCommand.ResultInfo.ErrorMessages.CreateConstIterator()); Iter; Iter++)
	{
		if (Iter->Contains(InFilter))
		{
			InCommand.ResultInfo.InfoMessages.Add(*Iter);
			bFoundRedundantError = true;
		}
	}

	InCommand.ResultInfo.ErrorMessages.RemoveAll(FRemoveRedundantErrors(InFilter));

	// if we have no error messages now, assume success!
	if (bFoundRedundantError && InCommand.ResultInfo.ErrorMessages.Num() == 0 && !InCommand.bCommandSuccessful)
	{
		InCommand.bCommandSuccessful = true;
	}
}

static FRWLock LockableTypesGuard;
static TArray<FString> LockableTypes;

bool IsFileLFSLockable(const FString& InFile)
{
	FReadScopeLock Guard(LockableTypesGuard);
	return LockableTypes.ContainsByPredicate(
		[&InFile](const FString& Extension)
		{
			return InFile.EndsWith(Extension);
		});
}

bool ParseLockableTypes(const TArray<FString>& Patterns, const TArray<FString>& Rows, TArray<FString>& OutExtensions)
{
	OutExtensions.Reset();
	if (Rows.Num() != Patterns.Num())
	{
		return false;
	}
	for (int32 Index = 0; Index < Patterns.Num(); ++Index)
	{
		const FString Prefix = Patterns[Index] + TEXT(": lockable: ");
		if (!Rows[Index].StartsWith(Prefix, ESearchCase::CaseSensitive))
		{
			OutExtensions.Reset();
			return false;
		}
		if (Rows[Index].Mid(Prefix.Len()).Equals(TEXT("set"), ESearchCase::CaseSensitive))
		{
			OutExtensions.Add(Patterns[Index].RightChop(1));
		}
	}
	return true;
}

bool CheckLFSLockable(const FString& InPathToGitBinary, const FString& InRepositoryRoot, const TArray<FString>& InFiles, TArray<FString>& OutErrorMessages)
{
	TArray<FString> Rows;
	TArray<FString> Extensions;
	const bool bRan = RunCommand(TEXT("check-attr"), InPathToGitBinary, InRepositoryRoot, { TEXT("lockable") }, InFiles, Rows, OutErrorMessages);
	const bool bValid = bRan && ParseLockableTypes(InFiles, Rows, Extensions);
	if (bRan && !bValid)
	{
		OutErrorMessages.Add(TEXT("Git returned incomplete or mismatched lockable attributes."));
	}

	// Publish an entire snapshot. Readers must never see a partially filled extension list.
	FWriteScopeLock Guard(LockableTypesGuard);
	LockableTypes = MoveTemp(Extensions);
	return bValid;
}

bool FetchRemote(
	const FString& InPathToGitBinary,
	const FString& InPathToRepositoryRoot,
	bool InUsingGitLfsLocking,
	TArray<FString>& OutResults,
	TArray<FString>& OutErrorMessages)
{
	// Force refresh lock states
	if (InUsingGitLfsLocking)
	{
		TMap<FString, FString> Locks;
		GetAllLocks(InPathToRepositoryRoot, InPathToGitBinary, OutErrorMessages, Locks, true);
	}
	TArray<FString> Params{ "--no-tags" };
	// fetch latest repo


	Params.Add(TEXT("--prune"));
	return RunCommand(
		TEXT("fetch"), InPathToGitBinary, InPathToRepositoryRoot, Params, FAmethystGitSourceControlModule::GetEmptyStringArray(), OutResults, OutErrorMessages);
}

TArray<FString> CollectPullFiles(const TArray<FString>& RequestedFiles, const TArray<FString>& ChangedFiles, TArray<FString>& OutStatusFiles)
{
	if (RequestedFiles.IsEmpty())
	{
		OutStatusFiles.Append(ChangedFiles);
		return ChangedFiles;
	}

	// Sync may pass the same array for input and output. Snapshot the caller's selection
	// before appending status paths. Only the caller reloads packages in that selection.
	TSet<FString> Requested;
	TArray<FString> Directories;
	for (const FString& Path : RequestedFiles)
	{
		FString Normalized = FPaths::ConvertRelativePathToFull(Path);
		FPaths::NormalizeDirectoryName(Normalized);
		if (Path.EndsWith(TEXT("/")) || Path.EndsWith(TEXT("\\")) ||
			(!Normalized.EndsWith(TEXT(".uasset")) && !Normalized.EndsWith(TEXT(".umap")) && FPaths::DirectoryExists(Normalized)))
		{
			Directories.Add(Normalized);
		}
#if PLATFORM_WINDOWS
		Normalized.ToLowerInline();
#endif
		Requested.Add(MoveTemp(Normalized));
	}

	TArray<FString> AdditionalFiles;
	for (const FString& File : ChangedFiles)
	{
		FString Key = FPaths::ConvertRelativePathToFull(File);
#if PLATFORM_WINDOWS
		Key.ToLowerInline();
#endif
		bool bAlreadyRequested = false;
		Requested.Add(Key, &bAlreadyRequested);
		if (bAlreadyRequested)
		{
			continue;
		}

		OutStatusFiles.Add(File);
		if (!Directories.ContainsByPredicate(
				[&File](const FString& Dir)
				{
					return FPaths::IsUnderDirectory(File, Dir);
				}))
		{
			AdditionalFiles.Add(File);
		}
	}
	return AdditionalFiles;
}

bool PullOrigin(
	const FString& InPathToGitBinary,
	const FString& InPathToRepositoryRoot,
	const TArray<FString>& InFiles,
	TArray<FString>& OutFiles,
	TArray<FString>& OutResults,
	TArray<FString>& OutErrorMessages)
{
	FAmethystGitSourceControlModule* Module = FAmethystGitSourceControlModule::GetThreadSafe();
	if (!Module)
	{
		return false;
	}
	FAmethystGitSourceControlProvider& Provider = Module->GetProvider();
	if (Provider.bPendingRestart)
	{
		FText PullFailMessage(LOCTEXT(
			"Git_NeedBinariesUpdate_Msg",
			"Refused to Git Pull because your editor binaries are out of date.\n\n"
			"Without a binaries update, new assets can become corrupted or cause crashes due to format "
			"differences.\n\n"
			"Please exit the editor, and update the project."));
		FText PullFailTitle(LOCTEXT("Git_NeedBinariesUpdate_Title", "Binaries Update Required"));
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 3
		FMessageDialog::Open(EAppMsgType::Ok, PullFailMessage, PullFailTitle);
#else
		FMessageDialog::Open(EAppMsgType::Ok, PullFailMessage, &PullFailTitle);
#endif
		UE_LOG(LogSourceControl, Log, TEXT("Pull failed because we need a binaries update"));
		return false;
	}

	// Get remote branch
	FString RemoteBranch;
	if (!GetRemoteBranchName(InPathToGitBinary, InPathToRepositoryRoot, RemoteBranch))
	{
		// No remote to sync from
		return false;
	}

	// Get the list of files which will be updated (either ones we changed locally, which will get potentially rebased or merged, or the remote ones that will update)
	TArray<FString> DifferentFiles;
	const bool bResultDiff = RunCommand(
		TEXT("-c core.quotePath=false diff"),
		InPathToGitBinary,
		InPathToRepositoryRoot,
		{ TEXT("--name-only"), RemoteBranch, TEXT("--") },
		FAmethystGitSourceControlModule::GetEmptyStringArray(),
		DifferentFiles,
		OutErrorMessages);
	if (!bResultDiff)
	{
		return false;
	}

	// Nothing to pull
	if (!DifferentFiles.Num())
	{
		return true;
	}

	const TArray<FString>& AbsoluteDifferentFiles = AbsoluteFilenames(DifferentFiles, InPathToRepositoryRoot);

	const TArray<FString> AdditionalFiles = CollectPullFiles(InFiles, AbsoluteDifferentFiles, OutFiles);
	TArray<FString> Files;
	for (const auto& File : AdditionalFiles)
	{
		if (IsFileLFSLockable(File))
		{
			Files.Add(File);
		}
	}

	const bool bShouldReload = Files.Num() > 0;
	TArray<TWeakObjectPtr<UPackage>> PackagesToReload;
	if (bShouldReload)
	{
		Provider.RunPackageTask(
			[&Files, &PackagesToReload]()
			{
				PackagesToReload = UnlinkPackages(Files);
			});
	}

	// Reset HEAD and index to remote
	TArray<FString> InfoMessages;
	bool bSuccess = RunCommand(
		TEXT("pull"),
		InPathToGitBinary,
		InPathToRepositoryRoot,
		{ "--rebase", "--autostash" },
		FAmethystGitSourceControlModule::GetEmptyStringArray(),
		InfoMessages,
		OutErrorMessages);

	if (bShouldReload)
	{
		Provider.RunPackageTask(
			[&PackagesToReload]()
			{
				ReloadPackages(PackagesToReload);
			});
	}

	return bSuccess;
}

TSharedPtr<ISourceControlRevision, ESPMode::ThreadSafe> GetOriginRevisionOnBranch(
	const FString& InPathToGitBinary,
	const FString& InRepositoryRoot,
	const FString& InRelativeFileName,
	TArray<FString>& OutErrorMessages,
	const FString& BranchName)
{
	TAmethystGitSourceControlHistory OutHistory;

	TArray<FString> Results;
	TArray<FString> Parameters;
	Parameters.Add(BranchName);
	Parameters.Add(TEXT("--date=raw"));
	Parameters.Add(TEXT("--pretty=medium")); // make sure format matches expected in ParseLogResults

	TArray<FString> Files;
	const auto bResults = RunCommand(TEXT("show"), InPathToGitBinary, InRepositoryRoot, Parameters, Files, Results, OutErrorMessages);

	if (bResults)
	{
		ParseLogResults(Results, OutHistory);
	}

	if (OutHistory.Num() > 0)
	{
		auto AbsoluteFileName = FPaths::ConvertRelativePathToFull(InRelativeFileName);

		AbsoluteFileName.RemoveFromStart(InRepositoryRoot);

		if (AbsoluteFileName[0] == '/')
		{
			AbsoluteFileName.RemoveAt(0);
		}

		OutHistory[0]->Filename = AbsoluteFileName;

		return OutHistory[0];
	}

	return nullptr;
}

} // namespace AmethystGitSourceControlUtils

#undef LOCTEXT_NAMESPACE
