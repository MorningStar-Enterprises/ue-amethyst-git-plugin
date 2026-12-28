// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitPullFilesTests.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Tests pull files behavior in the editor automation suite.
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
 * @file AmethystGitPullFilesTests.cpp
 * @brief Tests pull files behavior in the editor automation suite.
 */

#include "Repository/AmethystGitPullFiles.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystSyncReloadTest, "Amethyst.Git.Sync.PackageReloadOwnership", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystSyncReloadTest::RunTest(const FString& Parameters)
{
	using AmethystGitSourceControlUtils::CollectPullFiles;
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir());
	const FString Actor = Root / TEXT("Lab/BP_LabActor.uasset");
	const FString Map = Root / TEXT("LabExtra/Map.umap");
	const TArray<FString> Changes = { Actor, Map };

	// The Content Browser reloads its own selection after the synchronous operation.
	TArray<FString> Status = { Actor };
	TestTrue(TEXT("Selected Blueprint is not reloaded twice"), CollectPullFiles(Status, { Actor }, Status).IsEmpty());
	TestEqual(TEXT("Selected file remains available for status"), Status.Num(), 1);

	TArray<FString> Reload = CollectPullFiles(Status, Changes, Status);
	TestTrue(TEXT("Only the additional map needs a reload"), Reload.Num() == 1 && Reload.Contains(Map));
	TestTrue(TEXT("Both paths receive status updates"), Status.Num() == 2 && Status.Contains(Actor) && Status.Contains(Map));
	TestTrue(TEXT("A smaller diff does not reload unchanged selections"), CollectPullFiles(Status, { Actor }, Status).IsEmpty());

	Status = { Root / TEXT("Lab/") };
	Reload = CollectPullFiles(Status, Changes, Status);
	TestTrue(TEXT("Folder sync excludes descendants but not siblings"), Reload.Num() == 1 && Reload.Contains(Map));
	TestTrue(TEXT("Descendants still receive status updates"), Status.Contains(Actor));

	Status.Reset();
	Reload = CollectPullFiles({}, Changes, Status);
	TestTrue(TEXT("Standalone pull handles all changes"), Reload == Changes && Status == Changes);
	return true;
}

#endif
