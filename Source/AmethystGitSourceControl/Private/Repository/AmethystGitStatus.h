// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitStatus.h
//  Scope        : Amethyst Git Source Control
//  Description  : Publishes a complete or targeted snapshot of changelist membership.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-27T22:58:33-03:00
//  Modification Date : 2026-12-27T23:08:12-03:00
//  Version           : 1.0.0
//
//  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
//
//  License : MIT (see LICENSE.txt).
// -------------------------------------------------------------------------------------------------------------------------------------------------------------

/**
 * @file AmethystGitStatus.h
 * @brief Publishes a complete or targeted snapshot of changelist membership.
 */

#pragma once
#include "CoreMinimal.h"
class FAmethystGitSourceControlProvider;
namespace AmethystGitSourceControlUtils
{
/** Apply porcelain rows to staged and working changelists on the game thread.
 * @param[in] Provider Provider whose cached membership will be updated.
 * @param[in] Root Absolute worktree directory.
 * @param[in] Results Git status rows for the requested paths.
 * @param[in] Paths Absolute paths to refresh. An empty set replaces the entire snapshot.
 */
void PublishStatusRows(FAmethystGitSourceControlProvider& Provider, const FString& Root, TArray<FString> Results, TSet<FString> Paths = {});
} // namespace AmethystGitSourceControlUtils
