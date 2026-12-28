// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitSubmittedLocksTests.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Tests submitted locks behavior in the editor automation suite.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-26T03:09:54-03:00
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
 * @file AmethystGitSubmittedLocksTests.cpp
 * @brief Tests submitted locks behavior in the editor automation suite.
 */

#include "Lfs/AmethystGitSubmittedLocks.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystSubmittedLocksTest, "Amethyst.Git.CheckIn.DeletedExternalActors", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystSubmittedLocksTest::RunTest(const FString& Parameters)
{
	using AmethystGitSourceControlUtils::CollectSubmittedLocks;
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()) / TEXT("Plugins/Child");
	const FString Deleted = TEXT("Content/__ExternalActors__/Map/A/Deleted.uasset");
	const FString Modified = TEXT("Content/__ExternalActors__/Map/B/Modified.uasset");
	const FString Other = TEXT("Content/Other.uasset");
	const FString Unknown = TEXT("Content/Unknown.uasset");
	const FString Outside = TEXT("../ChildOther/Content/Other.uasset");
	const FString Owner = TEXT("Alice");
	// No files or provider states exist in this fixture, as on a retry after a committed deletion.
	const TArray<FString> Submitted = { Root / Deleted, Root / Modified, Root / Other, Root / Unknown, FPaths::ConvertRelativePathToFull(Root, Outside) };
	TArray<FString> Candidates;
	int32 Queries = 0;
	const auto List = [&](TArray<FString>& Rows)
	{
		++Queries;
		Rows = { Deleted + TEXT("\tAlice\tID:1"), Modified + TEXT("\tAlice\tID:2"), Other + TEXT("\tBob\tID:3"),
				 Unknown + TEXT("\tID:4"),        Outside + TEXT("\tAlice\tID:5"),  TEXT("Content/NotSubmitted.uasset\tAlice\tID:6"),
				 Deleted + TEXT("\tAlice\tID:1") };
		return true;
	};

	TestTrue(TEXT("Failed push skips unlock"), CollectSubmittedLocks(Root, Owner, Submitted, false, List, Candidates));
	TestTrue(TEXT("Empty submission skips unlock"), CollectSubmittedLocks(Root, Owner, {}, true, List, Candidates));
	TestEqual(TEXT("No queries before a successful push with changes"), Queries, 0);
	TestTrue(TEXT("Read current locks"), CollectSubmittedLocks(Root, Owner, Submitted, true, List, Candidates));
	TestEqual(TEXT("Only unique owned paths in this repository"), Candidates.Num(), 2);
	TestTrue(TEXT("Deleted actor retained"), Candidates.Contains(Root / Deleted));
	TestTrue(TEXT("Modified actor retained"), Candidates.Contains(Root / Modified));

	const auto Failed = [&](TArray<FString>& Rows)
	{
		List(Rows);
		return false;
	};
	TestFalse(TEXT("Partial listing rejected"), CollectSubmittedLocks(Root, Owner, Submitted, true, Failed, Candidates));
	TestTrue(TEXT("Failed query cannot reuse old candidates"), Candidates.IsEmpty());
	TestFalse(TEXT("Empty owner rejected"), CollectSubmittedLocks(Root, TEXT(""), Submitted, true, List, Candidates));
	TestTrue(TEXT("No unlock without a known owner"), Candidates.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystKeepCheckedOutTest, "Amethyst.Git.CheckIn.KeepCheckedOut", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystKeepCheckedOutTest::RunTest(const FString& Parameters)
{
	using namespace AmethystGitSourceControlUtils;
	TArray<FString> Files;
	TArray<FString> Deleted;
	const TArray<FString> Rows = { TEXT("M\tContent/My Asset.uasset"),
								   TEXT("A\tContent/Restored.uasset"),
								   TEXT("D\tContent/Removed.uasset"),
								   TEXT("D\tContent/Restored.uasset"),
								   TEXT("M\tContent/Removed.uasset") };
	TestTrue(TEXT("Read newest-first changes"), ParseSubmittedChanges(Rows, Files, Deleted));
	TestEqual(TEXT("Refresh all unique paths"), Files.Num(), 3);
	TestEqual(TEXT("Only one deletion remains"), Deleted.Num(), 1);
	TestTrue(TEXT("Deleted asset eligible for unlock"), Deleted.Contains(TEXT("Content/Removed.uasset")));
	TestFalse(TEXT("Reject incomplete records"), ParseSubmittedChanges({ Rows[2], TEXT("M") }, Files, Deleted));
	TestTrue(TEXT("Never unlock from a partial listing"), Deleted.IsEmpty() && Files.IsEmpty());
	return true;
}

#endif
