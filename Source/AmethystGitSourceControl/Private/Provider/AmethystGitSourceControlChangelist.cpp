// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitSourceControlChangelist.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Identifies the staged and working changes in a Git worktree.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-26T02:44:21-03:00
//  Modification Date : 2026-12-27T23:08:12-03:00
//  Version           : 1.0.0
//
//  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
//
//  License : MIT (see LICENSE.txt).
// -------------------------------------------------------------------------------------------------------------------------------------------------------------

/**
 * @file AmethystGitSourceControlChangelist.cpp
 * @brief Identifies the staged and working changes in a Git worktree.
 */

#include "AmethystGitSourceControlChangelist.h"

#if ENGINE_MAJOR_VERSION == 5
FAmethystGitSourceControlChangelist FAmethystGitSourceControlChangelist::WorkingChangelist(TEXT("Working"), true);
FAmethystGitSourceControlChangelist FAmethystGitSourceControlChangelist::StagedChangelist(TEXT("Staged"), true);
#endif
