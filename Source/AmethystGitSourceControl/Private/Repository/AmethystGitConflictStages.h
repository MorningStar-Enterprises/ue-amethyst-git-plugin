// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitConflictStages.h
//  Scope        : Amethyst Git Source Control
//  Description  : Resolves index stages for three-way asset comparisons.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-26T22:36:10-03:00
//  Modification Date : 2026-12-27T23:08:12-03:00
//  Version           : 1.0.0
//
//  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
//
//  License : MIT (see LICENSE.txt).
// -------------------------------------------------------------------------------------------------------------------------------------------------------------

// Copyright (c) 2026 MorningStar Enterprises
// Distributed under the MIT License (see LICENSE.txt).

/**
 * @file AmethystGitConflictStages.h
 * @brief Resolves index stages for three-way asset comparisons.
 */

#pragma once

#include "CoreMinimal.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"

namespace AmethystGitSourceControlUtils
{
/** Index entries for one path. Object IDs refer to blobs, not commits. */
struct FAmethystGitConflictStages
{
	FString Filename;
	FString BaseId;
	FString OursId;
	FString TheirsId;
};

/**
 * Parse the three stages of git ls-files --unmerged in any order.
 * Returns false and clears OutStages for malformed, mixed or incomplete records.
 * The caller retains the unmerged state even when a three-way merge is unavailable.
 */
bool ParseConflictStages(const TArray<FString>& Records, FAmethystGitConflictStages& OutStages);
/** Split the last # delimiter and require a full SHA-1 or SHA-256 object ID. */
bool SplitConflictRequest(const FString& Request, FString& OutFile, FString& OutId);

/** Read only the requested path's current unmerged stages, without updating the provider cache. */
bool ReadConflictStages(const FString& Git, const FString& Root, const FString& File, FAmethystGitConflictStages& OutStages);

/** Extract filtered binary content without mixing Git diagnostics into the payload. */
bool ReadRevisionBytes(const FString& Git, const FString& Root, const FString& Object, const FString& FilterPath, TArray<uint8>& OutBytes);
} // namespace AmethystGitSourceControlUtils

/** One Blueprint merge, bound to the original package, path and unmerged index entries. */
struct FGitPendingMergeSave
{
	FString File;
	FString Root;
	TWeakObjectPtr<UPackage> Package;
	uint64 Frame = 0;
	AmethystGitSourceControlUtils::FAmethystGitConflictStages Stages;

	bool Matches(const FString& SavedFile, const UPackage* SavedPackage, uint64 SavedFrame) const
	{
		return Frame == SavedFrame && SavedPackage && Package.Get() == SavedPackage && FPaths::IsSamePath(File, SavedFile);
	}

	bool IsUnchanged(const AmethystGitSourceControlUtils::FAmethystGitConflictStages& Current) const
	{
		return Stages.Filename.Equals(Current.Filename, ESearchCase::CaseSensitive) && Stages.BaseId == Current.BaseId && Stages.OursId == Current.OursId &&
			Stages.TheirsId == Current.TheirsId;
	}
};
