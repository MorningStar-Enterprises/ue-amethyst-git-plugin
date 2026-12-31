// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitSourceControlChangelist.h
//  Scope        : Amethyst Git Source Control
//  Description  : Identifies the staged and working changes in a Git worktree.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-26T02:44:21-03:00
//  Modification Date : 2026-12-31T06:51:57-03:00
//  Version           : 1.0.0
//
//  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
//
//  License : MIT (see LICENSE.txt).
// -------------------------------------------------------------------------------------------------------------------------------------------------------------

/**
 * @file AmethystGitSourceControlChangelist.h
 * @brief Identifies the staged and working changes in a Git worktree.
 */

#pragma once
#include "Runtime/Launch/Resources/Version.h"

#if ENGINE_MAJOR_VERSION == 5
#include "ISourceControlChangelist.h"

class FAmethystGitSourceControlChangelist : public ISourceControlChangelist
{
public:
	FAmethystGitSourceControlChangelist() = default;

	explicit FAmethystGitSourceControlChangelist(FString&& InChangelistName, const bool bInInitialized = false)
		: ChangelistName(MoveTemp(InChangelistName)),
		  bInitialized(bInInitialized)
	{
	}

#if ENGINE_MINOR_VERSION >= 1
	virtual bool CanDelete() const override { return false; }
#endif

	bool operator==(const FAmethystGitSourceControlChangelist& InOther) const { return ChangelistName == InOther.ChangelistName; }

	bool operator!=(const FAmethystGitSourceControlChangelist& InOther) const { return ChangelistName != InOther.ChangelistName; }

#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 3
	virtual bool IsDefault() const override { return ChangelistName == WorkingChangelist.ChangelistName; }
#endif

	void SetInitialized() { bInitialized = true; }

	bool IsInitialized() const { return bInitialized; }

	void Reset()
	{
		ChangelistName.Reset();
		bInitialized = false;
	}

	friend FORCEINLINE uint32 GetTypeHash(const FAmethystGitSourceControlChangelist& InGitChangelist) { return GetTypeHash(InGitChangelist.ChangelistName); }

	FString GetName() const { return ChangelistName; }

#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 3
	virtual FString GetIdentifier() const override { return ChangelistName; }
#endif

public:
	static FAmethystGitSourceControlChangelist WorkingChangelist;
	static FAmethystGitSourceControlChangelist StagedChangelist;

private:
	FString ChangelistName;
	bool bInitialized = false;
};

typedef TSharedRef<class FAmethystGitSourceControlChangelist, ESPMode::ThreadSafe> FAmethystGitSourceControlChangelistRef;
#endif
