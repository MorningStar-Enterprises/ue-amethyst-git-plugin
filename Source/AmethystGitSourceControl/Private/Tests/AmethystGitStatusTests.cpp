// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitStatusTests.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Tests status behavior in the editor automation suite.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-27T22:58:33-03:00
//  Modification Date : 2026-12-28T22:52:42-03:00
//  Version           : 1.0.0
//
//  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
//
//  License : MIT (see LICENSE.txt).
// -------------------------------------------------------------------------------------------------------------------------------------------------------------

/**
 * @file AmethystGitStatusTests.cpp
 * @brief Tests status behavior in the editor automation suite.
 */

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Repository/AmethystGitStatus.h"
#include "AmethystGitSourceControlUtils.h"
#include "AmethystGitSourceControlModule.h"
#include "AmethystGitSourceControlState.h"
#include "Provider/AmethystGitSourceControlChangelistState.h"
#include "Misc/Paths.h"

namespace AmethystGitSourceControlUtils
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystGitTargetedStatusTest, "Amethyst.Git.Status.TargetedChangelists", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystGitTargetedStatusTest::RunTest(const FString& Parameters)
{
	FAmethystGitSourceControlProvider Provider;
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	const FString File = Root / TEXT("Content/A.uasset");
	const auto Staged = Provider.GetStateInternal(FAmethystGitSourceControlChangelist::StagedChangelist);
	const auto Working = Provider.GetStateInternal(FAmethystGitSourceControlChangelist::WorkingChangelist);
	PublishStatusRows(Provider, Root, { TEXT("M  Content/A.uasset"), TEXT("A  Content/B.uasset") });
	PublishStatusRows(Provider, Root, { TEXT(" M Content/A.uasset") }, { File });
	TestEqual(TEXT("Preserve other staged files"), Staged->Files.Num(), 1);
	TestEqual(TEXT("Move the edited file to working"), Working->Files.Num(), 1);
	PublishStatusRows(Provider, Root, {}, { File });
	TestTrue(TEXT("Clean file removed"), Working->Files.IsEmpty());
	TestTrue(TEXT("Old membership cleared"), Provider.GetStateInternal(File)->Changelist.GetName().IsEmpty());
	TestEqual(TEXT("Unrelated entry remains staged"), Staged->Files.Num(), 1);
	Provider.Close();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystMixedStatusTest, "Amethyst.Git.Status.MixedChanges", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystMixedStatusTest::RunTest(const FString& Parameters)
{
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	const FString File = Root / TEXT("Content/Mixed.uasset");
	for (const TCHAR* Row : { TEXT("MM Content/Mixed.uasset"), TEXT("AM Content/Mixed.uasset"), TEXT("MD Content/Mixed.uasset") })
	{
		TMap<FString, FString> Rows;
		Rows.Add(File, Row);
		TMap<FString, FAmethystGitSourceControlState> States;
		ParseStatusResults(FString(), Root, false, { File }, Rows, States);
		const auto* State = States.Find(File);
		TestTrue(Row, State && State->IsModified() && State->State.TreeState == ETreeState::Staged);
	}
	return true;
}
} // namespace AmethystGitSourceControlUtils
#endif
