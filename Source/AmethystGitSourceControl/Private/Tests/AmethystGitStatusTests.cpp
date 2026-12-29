// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitStatusTests.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Tests status behavior in the editor automation suite.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-27T22:58:33-03:00
//  Modification Date : 2026-12-29T12:33:43-03:00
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
#include "SourceControlOperations.h"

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
	FAmethystRedirectorStatusTest, "Amethyst.Git.Status.RedirectorDeletion", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystRedirectorStatusTest::RunTest(const FString& Parameters)
{
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());
	const FString Old = Root / TEXT("Game/Content/Original.uasset");
	const FString New = Root / TEXT("Game/Content/Renamed.uasset");
	const FString DeletedRow = TEXT("D  Game/Content/Original.uasset");
	const FString AddedRow = TEXT("A  Game/Content/Renamed.uasset");
	TMap<FString, FString> Rows;
	Rows.Add(Old, DeletedRow);
	Rows.Add(New, AddedRow);
	// Only the destination remains in ls-files after redirector cleanup.
	TMap<FString, FAmethystGitSourceControlState> States;
	ParseStatusResults(FString(), Root, false, { New }, Rows, States);
	TestTrue(TEXT("The missing source is eligible for submission"), States.Contains(Old) && States[Old].IsDeleted() && States[Old].CanCheckIn());
	TestTrue(TEXT("The destination is eligible for submission"), States.Contains(New) && States[New].IsAdded() && States[New].CanCheckIn());
	FAmethystGitSourceControlProvider Provider;
	const auto Staged = Provider.GetStateInternal(FAmethystGitSourceControlChangelist::StagedChangelist);
	PublishStatusRows(Provider, Root, { DeletedRow, AddedRow });
	TestEqual(TEXT("Both paths are staged"), Staged->Files.Num(), 2);
	PublishStatusRows(Provider, Root, {});
	TestTrue(TEXT("Refresh clears the deleted path"), Provider.GetStateInternal(Old)->Changelist.GetName().IsEmpty());
	TestTrue(TEXT("Refresh clears the new path"), Provider.GetStateInternal(New)->Changelist.GetName().IsEmpty());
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystExternalStatusTest, "Amethyst.Git.Status.ExternalPaths", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystExternalStatusTest::RunTest(const FString& Parameters)
{
	FAmethystGitSourceControlProvider Provider;
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir(), TEXT("Repository"));
	Provider.PathToRepositoryRoot = Root;
	Provider.bGitRepositoryFound = true;
	const TArray<FString> External{ TEXT("/Temp/"), TEXT("/Memory/Transient"), Root + TEXT("-Other/Content/"), Root / TEXT("../Engine/Asset.uasset") };
	const TArray<FString> Mixed{ External[0], Root / TEXT("Content/Temp/A.uasset"), External[1], Root / TEXT("Content/Memory/B.uasset"), External[2],
								 External[3] };
	TArray<FSourceControlStateRef> States;
	ISourceControlProvider& SourceControl = Provider;
	TestTrue(TEXT("Mixed lookup succeeds"), SourceControl.GetState(Mixed, States, EStateCacheUsage::Use) == ECommandResult::Succeeded);
	TestEqual(TEXT("Preserve input count"), States.Num(), Mixed.Num());
	for (int32 Index = 0; Index < States.Num() && Index < Mixed.Num(); ++Index)
	{
		TestEqual(TEXT("Preserve order"), States[Index]->GetFilename(), Mixed[Index]);
	}
	TestEqual(TEXT("Only local assets are cached"), Provider.StateCache.Num(), 2);
	TestTrue(TEXT("Real Temp folder retained"), Provider.StateCache.Contains(Mixed[1]));
	TestTrue(TEXT("Real Memory folder retained"), Provider.StateCache.Contains(Mixed[3]));
	int32 Calls = 0;
	const auto Op = ISourceControlOperation::Create<FUpdateStatus>();
	const auto Done = FSourceControlOperationComplete::CreateLambda(
		[&](const FSourceControlOperationRef&, ECommandResult::Type Result)
		{
			++Calls;
			TestTrue(TEXT("Skipped refresh completes successfully"), Result == ECommandResult::Succeeded);
		});
	TestTrue(TEXT("External selection is a no-op"), SourceControl.Execute(Op, External, EConcurrency::Asynchronous, Done) == ECommandResult::Succeeded);
	TestEqual(TEXT("Single completion"), Calls, 1);
	TestTrue(TEXT("No status errors"), Op->GetResultInfo().ErrorMessages.IsEmpty());
	Provider.Close();
	return true;
}
#endif
