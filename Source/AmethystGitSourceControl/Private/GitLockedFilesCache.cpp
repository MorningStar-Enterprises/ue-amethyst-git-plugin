// Copyright (c) 2026 MorningStar Enterprises
// Distributed under the MIT License (see LICENSE.txt).

#include "GitLockedFilesCache.h"

void FGitLockedFilesCache::Read(const FString& Root, FLocks& OutLocks, FDateTime& OutUpdated) const
{
	FReadScopeLock Guard(Mutex);
	if (const FRepository* Repo = Repositories.Find(Root))
	{
		OutLocks = Repo->Locks;
		OutUpdated = Repo->LastUpdated;
	}
	else
	{
		OutLocks.Reset();
		OutUpdated = FDateTime::MinValue();
	}
}

uint64 FGitLockedFilesCache::BeginRefresh(const FString& Root)
{
	FWriteScopeLock Guard(Mutex);
	return ++Repositories.FindOrAdd(Root).Sequence;
}

bool FGitLockedFilesCache::Publish(const FString& Root, uint64 Request, FDateTime Updated, FLocks& InOutLocks)
{
	{
		FWriteScopeLock Guard(Mutex);
		FRepository& Repo = Repositories.FindChecked(Root);
		if (Request <= Repo.Applied)
		{
			InOutLocks = Repo.Locks;
			return false;
		}

		for (const auto& Pair : Repo.Locks)
		{
			const FString* Owner = InOutLocks.Find(Pair.Key);
			if (!Owner || *Owner != Pair.Value)
			{
				Pending.Add(FChange{Pair.Key, Pair.Value, false});
			}
		}
		for (const auto& Pair : InOutLocks)
		{
			const FString* Owner = Repo.Locks.Find(Pair.Key);
			if (!Owner || *Owner != Pair.Value)
			{
				Pending.Add(FChange{Pair.Key, Pair.Value, true});
			}
		}
		Repo.Locks = InOutLocks;
		Repo.LastUpdated = Updated;
		Repo.Applied = Request;
	}
	DispatchChanges();
	return true;
}

void FGitLockedFilesCache::Invalidate(const FString& Root)
{
	FWriteScopeLock Guard(Mutex);
	FRepository& Repo = Repositories.FindOrAdd(Root);
	Repo.Applied = ++Repo.Sequence;
	Repo.LastUpdated = FDateTime::MinValue();
}

void FGitLockedFilesCache::AddLockedFile(const FString& Root, const FString& File, const FString& User)
{
	{
		FWriteScopeLock Guard(Mutex);
		FRepository& Repo = Repositories.FindOrAdd(Root);
		Repo.Applied = ++Repo.Sequence;
		Repo.Locks.Add(File, User);
		Pending.Add(FChange{File, User, true});
	}
	DispatchChanges();
}

bool FGitLockedFilesCache::HasOwner(const FString& Root, const FString& File, const FString& User) const
{
	FReadScopeLock Guard(Mutex);
	const FRepository* Repo = Repositories.Find(Root);
	const FString* Owner = Repo ? Repo->Locks.Find(File) : nullptr;
	return Owner && *Owner == User;
}

void FGitLockedFilesCache::RemoveLockedFile(const FString& Root, const FString& File)
{
	{
		FWriteScopeLock Guard(Mutex);
		FRepository& Repo = Repositories.FindOrAdd(Root);
		// Even a cache miss must invalidate an in-flight response containing the old lock.
		Repo.Applied = ++Repo.Sequence;
		FString User;
		if (!Repo.Locks.RemoveAndCopyValue(File, User))
		{
			return;
		}
		Pending.Add(FChange{File, MoveTemp(User), false});
	}
	DispatchChanges();
}

void FGitLockedFilesCache::DispatchChanges()
{
	TArray<FChange> Batch;
	{
		FWriteScopeLock Guard(Mutex);
		if (bDispatching || Pending.IsEmpty())
		{
			return;
		}
		bDispatching = true;
		Swap(Batch, Pending);
	}

	for (;;)
	{
		for (const FChange& Change : Batch)
		{
			Notify(Change.File, Change.User, Change.bLocked);
		}
		Batch.Reset();
		FWriteScopeLock Guard(Mutex);
		if (Pending.IsEmpty())
		{
			bDispatching = false;
			return;
		}
		Swap(Batch, Pending);
	}
}
