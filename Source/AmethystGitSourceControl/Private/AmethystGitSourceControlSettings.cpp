// Copyright (c) 2014-2020 Sebastien Rombauts (sebastien.rombauts@gmail.com)
//
// Distributed under the MIT License (MIT) (See accompanying file LICENSE.txt
// or copy at http://opensource.org/licenses/MIT)

#include "AmethystGitSourceControlSettings.h"

#include "Misc/ConfigCacheIni.h"
#include "SourceControlHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "AmethystGitSourceControlUtils.h"
#include "Misc/AutomationTest.h"
#endif

namespace GitSettingsConstants
{

/** The section of the ini file we load our settings from */
static const FString SettingsSection = TEXT("AmethystGitSourceControl.AmethystGitSourceControlSettings");

}

const FString & FAmethystGitSourceControlSettings::GetBinaryPath() const
{
	FScopeLock ScopeLock(&CriticalSection);
	return BinaryPath; // Return a copy to be thread-safe
}

bool FAmethystGitSourceControlSettings::SetBinaryPath(const FString& InString)
{
	FScopeLock ScopeLock(&CriticalSection);
	const bool bChanged = (BinaryPath != InString);
	if(bChanged)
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

const FString FAmethystGitSourceControlSettings::GetLfsUserName() const
{
	FScopeLock ScopeLock(&CriticalSection);
	return LfsUserName; // Return a copy to be thread-safe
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

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAmethystLfsClientTest, "Amethyst.Git.Lfs.ClientSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystLfsClientTest::RunTest(const FString& Parameters)
{
	FAmethystGitSourceControlSettings Settings;
	TestTrue(TEXT("Bundled by default"), Settings.GetLfsBinaryPath().IsEmpty());
	const FString Client = TEXT("C:/Tools/Team's Client/git-lfs.exe");
	Settings.SetLfsBinaryPath(Client);
	TestEqual(TEXT("Preserve chosen executable"), Settings.GetLfsBinaryPath(), Client);
	TestEqual(TEXT("Quote apostrophes for Git filters"), AmethystGitSourceControlUtils::QuoteLfsExecutable(Client),
		FString(TEXT("'C:/Tools/Team'\\''s Client/git-lfs.exe'")));
	Settings.SetLfsBinaryPath(FString());
	TestTrue(TEXT("Clearing the override restores bundled mode"), Settings.GetLfsBinaryPath().IsEmpty());
	return true;
}
#endif
