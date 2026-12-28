// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitSourceControlSettings.h
//  Scope        : Amethyst Git Source Control
//  Description  : Persists the Git executable, optional LFS client and lock identity.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-26T02:44:21-03:00
//  Modification Date : 2026-12-27T23:15:48-03:00
//  Version           : 1.0.0
//
//  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
//
//  License : MIT (see LICENSE.txt).
// -------------------------------------------------------------------------------------------------------------------------------------------------------------

// Copyright (c) 2014-2020 Sebastien Rombauts (sebastien.rombauts@gmail.com)
//
// Distributed under the MIT License (MIT) (See accompanying file LICENSE.txt
// or copy at http://opensource.org/licenses/MIT)

/**
 * @file AmethystGitSourceControlSettings.h
 * @brief Persists the Git executable, optional LFS client and lock identity.
 */

#pragma once

#include "Containers/UnrealString.h"
#include "HAL/CriticalSection.h"

class AMETHYSTGITSOURCECONTROL_API FAmethystGitSourceControlSettings
{
public:
	/**
	 * @brief Read the Git path under the settings lock.
	 *
	 * @return An independent copy that survives subsequent edits.
	 */
	FString GetBinaryPath() const;

	/**
	 * @brief Update the Git executable path.
	 *
	 * @param[in] InString Path to the Git executable.
	 * @return True if the stored path changed.
	 */
	bool SetBinaryPath(const FString& InString);

	/**
	 * @brief Read the Git LFS executable override.
	 *
	 * @return The configured path, or an empty string when no override is set.
	 */
	FString GetLfsBinaryPath() const;
	/**
	 * @brief Choose which LFS executable the plugin launches.
	 *
	 * @param[in] Path Absolute executable path. An empty string clears the override and selects the bundled client when available.
	 */
	void SetLfsBinaryPath(const FString& Path);

	/**
	 * @brief Read the locking preference.
	 *
	 * @return True if the user requested LFS locking.
	 */
	bool IsUsingGitLfsLocking() const;

	/**
	 * @brief Select the checkout workflow.
	 *
	 * @param[in] InUsingGitLfsLocking Enable remote locking for lockable paths.
	 * @return True when the preference changed.
	 */
	bool SetUsingGitLfsLocking(const bool InUsingGitLfsLocking);

	/**
	 * @brief Read the identity used for lock display.
	 *
	 * @return A copy of the configured owner name.
	 */
	FString GetLfsUserName() const;

	/**
	 * @brief Change the identity used to display local locks.
	 *
	 * @param[in] InString Owner name returned by the lock server.
	 * @return True if the owner name changed.
	 */
	bool SetLfsUserName(const FString& InString);

	/**
	 * @brief Read provider preferences from the active source control configuration.
	 */
	void LoadSettings();

	/**
	 * @brief Write provider preferences to the active source control configuration.
	 */
	void SaveSettings() const;

private:
	/** A critical section for settings access */
	mutable FCriticalSection CriticalSection;

	/** Git binary path */
	FString BinaryPath;
	FString LfsBinaryPath;

	/** Tells if using the Git LFS file Locking workflow */
	bool bUsingGitLfsLocking = true;

	/** Username used by the Git LFS lock server */
	FString LfsUserName;
};
