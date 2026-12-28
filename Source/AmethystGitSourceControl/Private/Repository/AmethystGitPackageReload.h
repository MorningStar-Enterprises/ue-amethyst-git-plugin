// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitPackageReload.h
//  Scope        : Amethyst Git Source Control
//  Description  : Coordinates the reload of assets affected by repository changes.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-26T21:49:32-03:00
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
 * @file AmethystGitPackageReload.h
 * @brief Coordinates the reload of assets affected by repository changes.
 */

#pragma once

#include "CoreMinimal.h"

class UPackage;

namespace AmethystGitSourceControlUtils
{
/** Resolve on the game thread for immediate use only. Resolve again after any operation that can collect packages. */
TArray<UPackage*> ResolveLivePackages(const TArray<TWeakObjectPtr<UPackage>>& Pending);
} // namespace AmethystGitSourceControlUtils
