// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitLfsClientTests.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Tests lfs client behavior in the editor automation suite.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-27T22:58:33-03:00
//  Modification Date : 2026-12-27T23:15:48-03:00
//  Version           : 1.0.0
//
//  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
//
//  License : MIT (see LICENSE.txt).
// -------------------------------------------------------------------------------------------------------------------------------------------------------------

/**
 * @file AmethystGitLfsClientTests.cpp
 * @brief Tests lfs client behavior in the editor automation suite.
 */

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "AmethystGitSourceControlSettings.h"
#include "AmethystGitSourceControlUtils.h"
#include "Repository/AmethystGitRepository.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystLfsClientTest, "Amethyst.Git.Lfs.ClientSelection", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystLfsClientTest::RunTest(const FString& Parameters)
{
	FAmethystGitSourceControlSettings Settings;
	Settings.SetBinaryPath(TEXT("first"));
	const FString& Snapshot = Settings.GetBinaryPath();
	Settings.SetBinaryPath(TEXT("second"));
	TestEqual(TEXT("Retain an independent settings snapshot"), Snapshot, FString(TEXT("first")));
	TestTrue(TEXT("No client override by default"), Settings.GetLfsBinaryPath().IsEmpty());
	const FString Client = TEXT("C:/Tools/Team's Client/git-lfs.exe");
	Settings.SetLfsBinaryPath(Client);
	TestEqual(TEXT("Preserve chosen executable"), Settings.GetLfsBinaryPath(), Client);
	TestEqual(
		TEXT("Quote apostrophes for Git filters"),
		AmethystGitSourceControlUtils::QuoteLfsExecutable(Client),
		FString(TEXT("'C:/Tools/Team'\\''s Client/git-lfs.exe'")));
	Settings.SetLfsBinaryPath(FString());
	TestTrue(TEXT("Clearing the override removes the client path"), Settings.GetLfsBinaryPath().IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystGitLockableTypesTest, "Amethyst.Git.Lfs.LockableAttributes", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystGitLockableTypesTest::RunTest(const FString& Parameters)
{
	using namespace AmethystGitSourceControlUtils;
	const TArray<FString> Patterns = { TEXT("*.uasset"), TEXT("*.umap") };
	const FString Asset = TEXT("*.uasset: lockable: set");
	const FString Map = TEXT("*.umap: lockable: unset");
	TArray<FString> Extensions;
	TestTrue(TEXT("Ordered attributes"), ParseLockableTypes(Patterns, { Asset, Map }, Extensions));
	TestTrue(TEXT("Exclude unset values"), Extensions.Num() == 1 && Extensions[0] == TEXT(".uasset"));
	TestFalse(TEXT("Truncated response"), ParseLockableTypes(Patterns, { Asset }, Extensions));
	TestTrue(TEXT("No stale results"), Extensions.IsEmpty());
	TestFalse(TEXT("Unexpected order"), ParseLockableTypes(Patterns, { Map, Asset }, Extensions));
	TestTrue(TEXT("No partial results"), Extensions.IsEmpty());
	return true;
}
#endif
