// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitSubmittedLocks.h
//  Scope        : Amethyst Git Source Control
//  Description  : Selects locks eligible for release after a successful push.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-26T03:09:54-03:00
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
 * @file AmethystGitSubmittedLocks.h
 * @brief Selects locks eligible for release after a successful push.
 */

#pragma once

#include "CoreMinimal.h"

namespace AmethystGitSourceControlUtils
{
/**
 * Split a --name-status --no-renames diff or newest-first log into submitted
 * paths and deletions. Keep Files Checked Out applies only to surviving paths.
 * Return false and clear both outputs if a record cannot be classified.
 */
bool ParseSubmittedChanges(const TArray<FString>& Rows, TArray<FString>& OutFiles, TArray<FString>& OutDeleted);

/**
 * Collect explicitly owned LFS locks for a successful push, including deleted files.
 * SubmittedFiles contains absolute paths from the pre-push diff. QueryLocks lists locks
 * for RepositoryRoot only. Neither the filesystem nor the editor state cache is authoritative.
 * Returns false if ownership could not be queried. Never returns partial results on failure.
 */
bool CollectSubmittedLocks(
	const FString& RepositoryRoot,
	const FString& LockUser,
	const TArray<FString>& SubmittedFiles,
	bool bPushSucceeded,
	TFunctionRef<bool(TArray<FString>&)> QueryLocks,
	TArray<FString>& OutFiles);
} // namespace AmethystGitSourceControlUtils
