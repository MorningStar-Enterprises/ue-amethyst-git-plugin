// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitPullFiles.h
//  Scope        : Amethyst Git Source Control
//  Description  : Selects packages affected by incoming changes.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-26T21:39:53-03:00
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
 * @file AmethystGitPullFiles.h
 * @brief Selects packages affected by incoming changes.
 */

#pragma once

#include "CoreMinimal.h"

namespace AmethystGitSourceControlUtils
{
/**
 * Append changed paths missing from the status list and return only paths outside the
 * caller's reload selection. RequestedFiles and OutStatusFiles may be the same array.
 * ChangedFiles contains absolute paths from the repository diff. An empty selection
 * means the plugin owns the entire pull.
 */
TArray<FString> CollectPullFiles(const TArray<FString>& RequestedFiles, const TArray<FString>& ChangedFiles, TArray<FString>& OutStatusFiles);
} // namespace AmethystGitSourceControlUtils
