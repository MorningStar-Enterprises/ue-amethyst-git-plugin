// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitLockedFilesCache.h
//  Scope        : Amethyst Git Source Control
//  Description  : Tracks lock ownership and orders concurrent refreshes per repository.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-26T02:57:57-03:00
//  Modification Date : 2026-12-28T22:21:34-03:00
//  Version           : 1.0.0
//
//  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
//
//  License : MIT (see LICENSE.txt).
// -------------------------------------------------------------------------------------------------------------------------------------------------------------

// Copyright (c) 2026 MorningStar Enterprises
// Distributed under the MIT License (see LICENSE.txt).

/**
 * @file AmethystGitLockedFilesCache.h
 * @brief Tracks lock ownership and orders concurrent refreshes per repository.
 */

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Misc/DateTime.h"
#include "Misc/ScopeRWLock.h"
#include "Templates/Function.h"

/** Repository-scoped Git LFS locks. Readers receive copies, never references into a mutable map. */
class FAmethystGitLockedFilesCache
{
public:
	using FLocks = TMap<FString, FString>;
	using FNotify = TFunction<void(const FString&, const FString&, bool)>;

	explicit FAmethystGitLockedFilesCache(FNotify InNotify) : Notify(MoveTemp(InNotify)) {}
	static FAmethystGitLockedFilesCache& Get();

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
	/**
 * Reapply write permission only if the verified owner still matches the cache.
 * @param[in] Root Repository that owns the file.
 * @param[in] File Absolute path verified by Git LFS.
 * @param[in] User Expected local owner.
 */
	void RestoreOwnedWriteAccess(const FString& Root, const FString& File, const FString& User);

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
