// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitSourceControlRevision.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Reads historical content and materializes LFS assets for editor comparisons.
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

// Copyright (c) 2014-2023 Sebastien Rombauts (sebastien.rombauts@gmail.com)
//
// Distributed under the MIT License (MIT) (See accompanying file LICENSE.txt
// or copy at http://opensource.org/licenses/MIT)

/**
 * @file AmethystGitSourceControlRevision.cpp
 * @brief Reads historical content and materializes LFS assets for editor comparisons.
 */

#include "AmethystGitSourceControlRevision.h"

#include "Repository/AmethystGitConflictStages.h"
#include "Process/AmethystGitProcess.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "AmethystGitSourceControlModule.h"
#include "AmethystGitSourceControlUtils.h"
#include "Repository/AmethystGitRepository.h"
#include "ISourceControlModule.h"

#define LOCTEXT_NAMESPACE "AmethystGitSourceControl"

#include "Repository/AmethystGitHistoryPointer.h"
namespace
{
/** An explicit history request may hydrate one object without changing checkout or repository settings. */
bool HydrateHistoryFile(const FString& Git, const FString& Root, const FString& Object, TArray<uint8>& Bytes)
{
	const FString Lfs = AmethystGitSourceControlUtils::GetLfsExecutable();
	if (Lfs.IsEmpty())
	{
		return false;
	}
	const FString Args = TEXT("-c \"filter.lfs.process=unset GIT_LFS_SKIP_SMUDGE; exec ") + AmethystGitSourceControlUtils::QuoteLfsExecutable(Lfs) +
		TEXT(" filter-process\" ")
			TEXT("-c filter.lfs.required=true -c lfs.skipdownloaderrors=false -c lfs.transfer.maxretries=1 -c lfs.fetchinclude= -c lfs.fetchexclude= ")
				TEXT("cat-file --filters \"") +
		Object + TEXT("\"");
	int32 Code = -1;
	FString Errors;
	if (!AmethystGitProcess::Run(Git, Args, TEXT("cat-file --filters"), Code, Bytes, Errors, *Root) || Code != 0 ||
		AmethystGitSourceControlUtils::IsHistoryPointer(Bytes))
	{
		UE_LOG(LogSourceControl, Warning, TEXT("Unable to retrieve the Git LFS object for %s. Check remote access and Git LFS filters."), *Object);
		return false;
	}
	return true;
}
} // namespace

#if ENGINE_MAJOR_VERSION >= 5
bool FAmethystGitSourceControlRevision::Get(FString& InOutFilename, EConcurrency::Type InConcurrency) const
{
	if (InConcurrency != EConcurrency::Synchronous)
	{
		UE_LOG(LogSourceControl, Warning, TEXT("Only EConcurrency::Synchronous is tested/supported for this operation."));
	}
#else
bool FAmethystGitSourceControlRevision::Get(FString& InOutFilename) const
{
#endif
	const FAmethystGitSourceControlModule* AmethystGitSourceControl = FAmethystGitSourceControlModule::GetThreadSafe();
	if (!AmethystGitSourceControl)
	{
		return false;
	}
	const FAmethystGitSourceControlProvider& Provider = AmethystGitSourceControl->GetProvider();
	const FString PathToGitBinary = Provider.GetGitBinaryPath();
	FString PathToRepositoryRoot = Provider.GetPathToRepositoryRoot();
	// the repo root can be customised if in a plugin that has it's own repo
	if (PathToRepoRoot.Len())
	{
		PathToRepositoryRoot = PathToRepoRoot;
	}

	// A conflict can come from a stash or a replayed commit. Read its captured
	// blob directly and supply the original path for attributes and LFS filters.
	if (CommitId.IsEmpty())
	{
		if (FileHash.IsEmpty() || Filename.IsEmpty() || PathToRepoRoot.IsEmpty() || Filename.Contains(TEXT("\"")))
		{
			return false;
		}
		if (!InOutFilename.IsEmpty() && FPaths::IsSamePath(InOutFilename, PathToRepoRoot / Filename))
		{
			return false;
		}
		if (InOutFilename.IsEmpty())
		{
			IFileManager::Get().MakeDirectory(*FPaths::DiffDir(), true);
			const FString UniqueName = FGuid::NewGuid().ToString() + TEXT("-") + FPaths::GetCleanFilename(Filename);
			InOutFilename = FPaths::ConvertRelativePathToFull(FPaths::DiffDir() / UniqueName);
		}
		return AmethystGitSourceControlUtils::RunDumpToFile(PathToGitBinary, PathToRepoRoot, FileHash, InOutFilename, Filename);
	}

	// if a filename for the temp file wasn't supplied generate a unique-ish one
	if (InOutFilename.Len() == 0)
	{
		// create the diff dir if we don't already have it (Git wont)
		IFileManager::Get().MakeDirectory(*FPaths::DiffDir(), true);
		// create a unique temp file name based on the unique commit Id
		const FString TempFileName = FString::Printf(TEXT("%stemp-%s-%s"), *FPaths::DiffDir(), *CommitId, *FPaths::GetCleanFilename(Filename));
		InOutFilename = FPaths::ConvertRelativePathToFull(TempFileName);
	}

	if (Filename.IsEmpty() || Filename.Contains(TEXT("\"")) || CommitId.Contains(TEXT("\"")) ||
		FPaths::IsSamePath(InOutFilename, PathToRepositoryRoot / Filename))
	{
		return false;
	}

	TArray<uint8> Bytes;
	if (FPaths::FileExists(InOutFilename))
	{
		// Older versions cached pointers as successful downloads. Never load a large asset to check its header.
		if (IFileManager::Get().FileSize(*InOutFilename) >= 1024)
		{
			return true;
		}
		if (!FFileHelper::LoadFileToArray(Bytes, *InOutFilename))
		{
			return false;
		}
		if (!AmethystGitSourceControlUtils::IsHistoryPointer(Bytes))
		{
			return true;
		}
	}

	const FString Object = CommitId + TEXT(":") + Filename;
	if (!AmethystGitSourceControlUtils::ReadRevisionBytes(PathToGitBinary, PathToRepositoryRoot, Object, FString(), Bytes))
	{
		return false;
	}
	if (AmethystGitSourceControlUtils::IsHistoryPointer(Bytes) && !HydrateHistoryFile(PathToGitBinary, PathToRepositoryRoot, Object, Bytes))
	{
		return false;
	}
	return FFileHelper::SaveArrayToFile(Bytes, *InOutFilename);
}

bool FAmethystGitSourceControlRevision::GetAnnotated(TArray<FAnnotationLine>& OutLines) const
{
	return false;
}

bool FAmethystGitSourceControlRevision::GetAnnotated(FString& InOutFilename) const
{
	return false;
}

const FString& FAmethystGitSourceControlRevision::GetFilename() const
{
	return Filename;
}

int32 FAmethystGitSourceControlRevision::GetRevisionNumber() const
{
	return RevisionNumber;
}

const FString& FAmethystGitSourceControlRevision::GetRevision() const
{
	return CommitId.IsEmpty() ? FileHash : ShortCommitId;
}

const FString& FAmethystGitSourceControlRevision::GetDescription() const
{
	return Description;
}

const FString& FAmethystGitSourceControlRevision::GetUserName() const
{
	return UserName;
}

const FString& FAmethystGitSourceControlRevision::GetClientSpec() const
{
	static FString EmptyString(TEXT(""));
	return EmptyString;
}

const FString& FAmethystGitSourceControlRevision::GetAction() const
{
	return Action;
}

TSharedPtr<class ISourceControlRevision, ESPMode::ThreadSafe> FAmethystGitSourceControlRevision::GetBranchSource() const
{
	// if this revision was copied/moved from some other revision
	return BranchSource;
}

const FDateTime& FAmethystGitSourceControlRevision::GetDate() const
{
	return Date;
}

int32 FAmethystGitSourceControlRevision::GetCheckInIdentifier() const
{
	return CommitIdNumber;
}

int32 FAmethystGitSourceControlRevision::GetFileSize() const
{
	return FileSize;
}

#undef LOCTEXT_NAMESPACE
