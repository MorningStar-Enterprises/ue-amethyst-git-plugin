// Copyright (c) 2014-2023 Sebastien Rombauts (sebastien.rombauts@gmail.com)
//
// Distributed under the MIT License (MIT) (See accompanying file LICENSE.txt
// or copy at http://opensource.org/licenses/MIT)

#include "AmethystGitSourceControlRevision.h"

#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "AmethystGitSourceControlModule.h"
#include "AmethystGitSourceControlUtils.h"
#include "ISourceControlModule.h"

#define LOCTEXT_NAMESPACE "AmethystGitSourceControl"

#if ENGINE_MAJOR_VERSION >= 5
bool FAmethystGitSourceControlRevision::Get( FString& InOutFilename, EConcurrency::Type InConcurrency ) const
{
	if (InConcurrency != EConcurrency::Synchronous)
	{
		UE_LOG(LogSourceControl, Warning, TEXT("Only EConcurrency::Synchronous is tested/supported for this operation."));
	}
#else
bool FAmethystGitSourceControlRevision::Get( FString& InOutFilename ) const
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
	if(InOutFilename.Len() == 0)
	{
		// create the diff dir if we don't already have it (Git wont)
		IFileManager::Get().MakeDirectory(*FPaths::DiffDir(), true);
		// create a unique temp file name based on the unique commit Id
		const FString TempFileName = FString::Printf(TEXT("%stemp-%s-%s"), *FPaths::DiffDir(), *CommitId, *FPaths::GetCleanFilename(Filename));
		InOutFilename = FPaths::ConvertRelativePathToFull(TempFileName);
	}

	// Diff against the revision
	const FString Parameter = FString::Printf(TEXT("%s:%s"), *CommitId, *Filename);

	bool bCommandSuccessful;
	if(FPaths::FileExists(InOutFilename))
	{
		bCommandSuccessful = true; // if the temp file already exists, reuse it directly
	}
	else
	{
		bCommandSuccessful = AmethystGitSourceControlUtils::RunDumpToFile(PathToGitBinary, PathToRepositoryRoot, Parameter, InOutFilename);
	}
	return bCommandSuccessful;
}

bool FAmethystGitSourceControlRevision::GetAnnotated( TArray<FAnnotationLine>& OutLines ) const
{
	return false;
}

bool FAmethystGitSourceControlRevision::GetAnnotated( FString& InOutFilename ) const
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
