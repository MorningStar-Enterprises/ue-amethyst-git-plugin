// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitProcess.h
//  Scope        : Amethyst Git Source Control
//  Description  : Runs Git commands and captures standard output separately from diagnostics.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-27T04:24:44-03:00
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
 * @file AmethystGitProcess.h
 * @brief Runs Git commands and captures standard output separately from diagnostics.
 */

#pragma once

#include "CoreMinimal.h"

namespace AmethystGitProcess
{

/**
 * @brief Run a child process and drain stdout and stderr independently.
 *
 * @param[in] Binary Executable to launch.
 * @param[in] Arguments Prepared argument string for the child.
 * @param[in] Command Exact operation identifier used for timeout policy and diagnostics.
 * @param[out] OutReturnCode Process exit code, or -1 if unavailable.
 * @param[out] OutBytes Raw standard output. No text conversion is applied.
 * @param[out] OutErrors Decoded diagnostics or a launch error.
 * @param[in] WorkingDirectory Worktree directory, or null to inherit the current directory.
 * @return True if execution completed with a usable exit code. Check OutReturnCode for command success.
 */
bool Run(
	const FString& Binary,
	const FString& Arguments,
	const FString& Command,
	int32& OutReturnCode,
	TArray<uint8>& OutBytes,
	FString& OutErrors,
	const TCHAR* WorkingDirectory = nullptr);

/**
 * @brief Run a child process and drain stdout and stderr independently.
 *
 * @param[in] Binary Executable to launch.
 * @param[in] Arguments Prepared argument string for the child.
 * @param[in] Command Exact operation identifier used for timeout policy and diagnostics.
 * @param[out] OutReturnCode Process exit code, or -1 if unavailable.
 * @param[out] OutResults Standard output decoded as UTF-8 after the pipes are drained.
 * @param[out] OutErrors Decoded diagnostics or a launch error.
 * @param[in] WorkingDirectory Worktree directory, or null to inherit the current directory.
 * @return True if execution completed with a usable exit code. Check OutReturnCode for command success.
 */
bool RunText(
	const FString& Binary,
	const FString& Arguments,
	const FString& Command,
	int32& OutReturnCode,
	FString& OutResults,
	FString& OutErrors,
	const TCHAR* WorkingDirectory = nullptr);
} // namespace AmethystGitProcess
