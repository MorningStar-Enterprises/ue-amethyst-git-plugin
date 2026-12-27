// Copyright (c) 2026 MorningStar Enterprises
// Distributed under the MIT License (see LICENSE.txt).

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Misc/DateTime.h"
#include "Misc/ScopeRWLock.h"
#include "Templates/Function.h"

/** Repository-scoped Git LFS locks. Readers receive copies, never references into a mutable map. */
class FGitLockedFilesCache
{
public:
	using FLocks = TMap<FString, FString>;
	using FNotify = TFunction<void(const FString&, const FString&, bool)>;

	explicit FGitLockedFilesCache(FNotify InNotify) : Notify(MoveTemp(InNotify)) {}
	static FGitLockedFilesCache& Get();

	/** Copy the lock owners and their last successful remote refresh time under the same read lock. */
	void Read(const FString& Root, FLocks& OutLocks, FDateTime& OutUpdated) const;

	/** Reserve a sequence number before starting a remote request, without holding a lock during Git I/O. */
	uint64 BeginRefresh(const FString& Root);

	/** Publish a complete result, or return the current snapshot in InOutLocks if a newer change won. */
	bool Publish(const FString& Root, uint64 Request, FDateTime Updated, FLocks& InOutLocks);

	/** Force the next status query to refresh ownership and reject older in-flight results. */
	void Invalidate(const FString& Root);

	void AddLockedFile(const FString& Root, const FString& File, const FString& User);
	/** Test ownership without copying the entire repository lock list. */
	bool HasOwner(const FString& Root, const FString& File, const FString& User) const;
	void RemoveLockedFile(const FString& Root, const FString& File);

private:
	struct FRepository
	{
		FLocks Locks;
		FDateTime LastUpdated = FDateTime::MinValue();
		uint64 Sequence = 0;
		uint64 Applied = 0;
	};

	struct FChange
	{
		FString File;
		FString User;
		bool bLocked;
	};

	/** Drain permission changes in publication order, allowing callbacks to re-enter the cache. */
	void DispatchChanges();

	mutable FRWLock Mutex;
	TMap<FString, FRepository> Repositories;
	TArray<FChange> Pending;
	bool bDispatching = false;
	FNotify Notify;
};
