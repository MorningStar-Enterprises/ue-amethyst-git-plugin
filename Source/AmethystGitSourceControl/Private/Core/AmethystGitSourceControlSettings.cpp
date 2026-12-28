// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitSourceControlSettings.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Persists the Git executable, optional LFS client and lock identity.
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

// Copyright (c) 2014-2020 Sebastien Rombauts (sebastien.rombauts@gmail.com)
//
// Distributed under the MIT License (MIT) (See accompanying file LICENSE.txt
// or copy at http://opensource.org/licenses/MIT)

/**
 * @file AmethystGitSourceControlSettings.cpp
 * @brief Persists the Git executable, optional LFS client and lock identity.
 */

#include "AmethystGitSourceControlSettings.h"

#include "Misc/ConfigCacheIni.h"
#include "SourceControlHelpers.h"


namespace GitSettingsConstants
{

/** The section of the ini file we load our settings from */
static const FString SettingsSection = TEXT("AmethystGitSourceControl.AmethystGitSourceControlSettings");

} // namespace GitSettingsConstants

FString FAmethystGitSourceControlSettings::GetBinaryPath() const
{
	FScopeLock ScopeLock(&CriticalSection);
	return BinaryPath;
}

bool FAmethystGitSourceControlSettings::SetBinaryPath(const FString& InString)
{
	FScopeLock ScopeLock(&CriticalSection);
	const bool bChanged = (BinaryPath != InString);
	if (bChanged)
	{
		BinaryPath = InString;
	}
	return bChanged;
}

FString FAmethystGitSourceControlSettings::GetLfsBinaryPath() const
{
	FScopeLock ScopeLock(&CriticalSection);
	return LfsBinaryPath;
}

void FAmethystGitSourceControlSettings::SetLfsBinaryPath(const FString& Path)
{
	FScopeLock ScopeLock(&CriticalSection);
	LfsBinaryPath = Path;
}

/** Tell if using the Git LFS file Locking workflow */
bool FAmethystGitSourceControlSettings::IsUsingGitLfsLocking() const
{
	FScopeLock ScopeLock(&CriticalSection);
	return bUsingGitLfsLocking;
}

/** Configure the usage of Git LFS file Locking workflow */
bool FAmethystGitSourceControlSettings::SetUsingGitLfsLocking(const bool InUsingGitLfsLocking)
{
	FScopeLock ScopeLock(&CriticalSection);
	const bool bChanged = (bUsingGitLfsLocking != InUsingGitLfsLocking);
	bUsingGitLfsLocking = InUsingGitLfsLocking;
	return bChanged;
}

FString FAmethystGitSourceControlSettings::GetLfsUserName() const
{
	FScopeLock ScopeLock(&CriticalSection);
	return LfsUserName;
}

bool FAmethystGitSourceControlSettings::SetLfsUserName(const FString& InString)
{
	FScopeLock ScopeLock(&CriticalSection);
	const bool bChanged = (LfsUserName != InString);
	if (bChanged)
	{
		LfsUserName = InString;
	}
	return bChanged;
}

// This is called at startup nearly before anything else in our module: BinaryPath will then be used by the provider
void FAmethystGitSourceControlSettings::LoadSettings()
{
	FScopeLock ScopeLock(&CriticalSection);
	const FString& IniFile = SourceControlHelpers::GetSettingsIni();
	GConfig->GetString(*GitSettingsConstants::SettingsSection, TEXT("BinaryPath"), BinaryPath, IniFile);
	LfsBinaryPath.Reset();
	GConfig->GetString(*GitSettingsConstants::SettingsSection, TEXT("LfsBinaryPath"), LfsBinaryPath, IniFile);
	GConfig->GetBool(*GitSettingsConstants::SettingsSection, TEXT("UsingGitLfsLocking"), bUsingGitLfsLocking, IniFile);
	GConfig->GetString(*GitSettingsConstants::SettingsSection, TEXT("LfsUserName"), LfsUserName, IniFile);
}

void FAmethystGitSourceControlSettings::SaveSettings() const
{
	FScopeLock ScopeLock(&CriticalSection);
	const FString& IniFile = SourceControlHelpers::GetSettingsIni();
	GConfig->SetString(*GitSettingsConstants::SettingsSection, TEXT("BinaryPath"), *BinaryPath, IniFile);
	GConfig->SetString(*GitSettingsConstants::SettingsSection, TEXT("LfsBinaryPath"), *LfsBinaryPath, IniFile);
	GConfig->SetBool(*GitSettingsConstants::SettingsSection, TEXT("UsingGitLfsLocking"), bUsingGitLfsLocking, IniFile);
	GConfig->SetString(*GitSettingsConstants::SettingsSection, TEXT("LfsUserName"), *LfsUserName, IniFile);
	GConfig->Flush(false, IniFile);
}
