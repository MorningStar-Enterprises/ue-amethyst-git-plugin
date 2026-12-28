// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitVerifiedLocks.h
//  Scope        : Amethyst Git Source Control
//  Description  : Verifies authenticated lock ownership for checkout and revert.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-27T03:51:09-03:00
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
 * @file AmethystGitVerifiedLocks.h
 * @brief Verifies authenticated lock ownership for checkout and revert.
 */

#pragma once

#include "CoreMinimal.h"

namespace AmethystGitSourceControlUtils
{

/**
 * @brief Match authenticated ownership from the Git LFS verified listing.
 *
 * @param[in] Root Absolute repository root.
 * @param[in] Files Requested absolute paths.
 * @param[in] Rows Output of git lfs locks --verify.
 * @param[out] OutLocks Owned paths mapped to opaque lock IDs. Cleared on invalid input.
 * @return True for an unambiguous listing, including an empty one.
 */
bool ParseVerifiedLocks(const FString& Root, const TArray<FString>& Files, const TArray<FString>& Rows, TMap<FString, FString>& OutLocks);

/**
 * @brief Reconcile a failed checkout against the authenticated server response.
 *
 * @param[in] Root Absolute repository root.
 * @param[in] Rows Verified lock listing.
 * @param[in,out] InOutFiles Requested paths, reduced to verified acquisitions even on partial failure.
 * @return True if every requested file belongs to the authenticated user.
 */
bool ReconcileCheckoutLocks(const FString& Root, const TArray<FString>& Rows, TArray<FString>& InOutFiles);
} // namespace AmethystGitSourceControlUtils
