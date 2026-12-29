// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitVerifiedLocksTests.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Tests revert locks behavior in the editor automation suite.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-27T03:51:09-03:00
//  Modification Date : 2026-12-28T23:04:35-03:00
//  Version           : 1.0.0
//
//  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
//
//  License : MIT (see LICENSE.txt).
// -------------------------------------------------------------------------------------------------------------------------------------------------------------

// Copyright (c) 2026 MorningStar Enterprises
// Distributed under the MIT License (see LICENSE.txt).

/**
 * @file AmethystGitVerifiedLocksTests.cpp
 * @brief Tests revert locks behavior in the editor automation suite.
 */

#include "Lfs/AmethystGitVerifiedLocks.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Provider/AmethystGitSourceControlChangelistState.h"
#include "AmethystGitSourceControlModule.h"
#include "Operations/AmethystGitSourceControlOperations.h"
#include "Operations/AmethystGitSourceControlCommand.h"
#include "SourceControlOperations.h"
#include "AmethystGitSourceControlProvider.h"
#include "AmethystGitSourceControlState.h"
#include "Lfs/AmethystGitLockedFilesCache.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystCheckoutLocksTest, "Amethyst.Git.Checkout.VerifiedBatch", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystCheckoutLocksTest::RunTest(const FString& Parameters)
{
	using namespace AmethystGitSourceControlUtils;
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	const FString Mine = Root / TEXT("Mine.uasset");
	const FString Other = Root / TEXT("Other.uasset");
	const TArray<FString> Rows = { TEXT("O Mine.uasset \tFixture\tID:1"), TEXT("  Other.uasset\tFixture\tID:2") };
	TArray<FString> Files = { Mine };
	TestTrue(TEXT("Already owned"), ReconcileCheckoutLocks(Root, Rows, Files));
	Files = { Other, Mine, Root / TEXT("Missing.uasset") };
	TestFalse(TEXT("Partial checkout"), ReconcileCheckoutLocks(Root, Rows, Files));
	TestTrue(TEXT("Only verified ownership survives"), Files.Num() == 1 && Files[0] == Mine);
	TestFalse(TEXT("Malformed response"), ReconcileCheckoutLocks(Root, { Rows[0], TEXT("invalid") }, Files));
	TestTrue(TEXT("No partial trust"), Files.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystRevertLocksTest, "Amethyst.Git.Revert.VerifiedOwnership", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystRevertLocksTest::RunTest(const FString& Parameters)
{
	using namespace AmethystGitSourceControlUtils;
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	const FString Mine = Root / TEXT("Content/My Asset.uasset");
	const FString Other = Root / TEXT("Content/Other.uasset");
	const TArray<FString> Files = { Mine, Other };
	TMap<FString, FString> Locks;
	const TArray<FString> Rows = { TEXT("O Content/My Asset.uasset     \tFixture\tID:A-1"),
								   TEXT("O Content/Unrelated.uasset\tFixture\tID:2"),
								   TEXT("  Content/Other.uasset\tFixture\tID:3") };
	TestTrue(TEXT("Verified response"), ParseVerifiedLocks(Root, Files, Rows, Locks));
	TestEqual(TEXT("Only the requested owned lock"), Locks.Num(), 1);
	TestEqual(TEXT("Exact ID"), Locks.FindRef(Mine), FString(TEXT("A-1")));
	TArray<FString> Invalid = Rows;
	Invalid.Add(TEXT("O Content/Another.uasset\tFixture\tID:A-1"));
	TestFalse(TEXT("Duplicate lock ID"), ParseVerifiedLocks(Root, Files, Invalid, Locks));
	TestTrue(TEXT("No partial results"), Locks.IsEmpty());
	TestFalse(TEXT("Outside repository"), ParseVerifiedLocks(Root, Files, { TEXT("O ../File\tFixture\tID:1") }, Locks));
	TestFalse(TEXT("Invalid ID"), ParseVerifiedLocks(Root, Files, { TEXT("O File\tFixture\tID:1 --force") }, Locks));
	TestFalse(TEXT("Unverified list"), ParseVerifiedLocks(Root, Files, { TEXT("File\tFixture\tID:1") }, Locks));
	TestTrue(TEXT("No locks"), ParseVerifiedLocks(Root, Files, {}, Locks));

	FAmethystGitLockedFilesCache Cache([](const FString&, const FString&, bool) {});
	FAmethystGitLockedFilesCache::FLocks Snapshot;
	const uint64 Older = Cache.BeginRefresh(Root);
	Cache.Invalidate(Root);
	TestFalse(TEXT("Discard pre-revert response"), Cache.Publish(Root, Older, FDateTime::Now(), Snapshot));
	FDateTime Updated;
	Cache.Read(Root, Snapshot, Updated);
	TestTrue(TEXT("Next query must refresh"), Updated == FDateTime::MinValue());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystRevertListsTest, "Amethyst.Git.Revert.Changelists", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystRevertListsTest::RunTest(const FString& Parameters)
{
	auto& Provider = FAmethystGitSourceControlModule::Get().GetProvider();
	const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir(), FGuid::NewGuid().ToString() + TEXT(".uasset"));
	const auto State = Provider.GetStateInternal(File);
	for (const auto& List : { FAmethystGitSourceControlChangelist::WorkingChangelist, FAmethystGitSourceControlChangelist::StagedChangelist })
	{
		const auto Cached = Provider.GetStateInternal(List);
		State->Changelist = List;
		Cached->Files.AddUnique(State);
		FAmethystGitRevertWorker Worker;
		FGitState& Result = Worker.States.Add(File);
		Result.TreeState = ETreeState::Working;
		Worker.UpdateStates();
		TestTrue(TEXT("Keep modified files"), Cached->Files.Contains(State));
		Result.TreeState = ETreeState::Unmodified;
		Worker.UpdateStates();
		TestFalse(TEXT("Remove clean file from list"), Cached->Files.Contains(State));
		TestTrue(TEXT("Clear staging metadata"), State->Changelist.GetName().IsEmpty());
		Cached->Files.Remove(State);
	}
	Provider.RemoveFileFromIgnoreForceCache(File);
	Provider.RemoveFileFromCache(File);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystUnchangedTest, "Amethyst.Git.Revert.Unchanged", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystUnchangedTest::RunTest(const FString& Parameters)
{
	const auto Operation = ISourceControlOperation::Create<FRevertUnchanged>();
	const auto Worker = MakeShared<FAmethystGitRevertUnchangedWorker, ESPMode::ThreadSafe>();
	FAmethystGitSourceControlCommand Command(Operation, Worker);
	Command.bUsingGitLfsLocking = true;
	TestTrue(TEXT("Empty selection does nothing"), Worker->Execute(Command));
	TSet<FString> Clean;
	const TArray<FString> Tracked = { TEXT("H With spaces.uasset"),
									  TEXT("H Staged"),
									  TEXT("H Working"),
									  TEXT("H Mixed"),
									  TEXT("H Deleted"),
									  TEXT("S Sparse"),
									  TEXT("h Assumed"),
									  TEXT("M Conflict") };
	TestTrue(
		TEXT("Parse status selection"),
		Worker->SelectCleanFiles(
			Tracked, { TEXT("A  Staged"), TEXT(" M Working"), TEXT("MM Mixed"), TEXT(" D Deleted"), TEXT("?? Untracked"), TEXT("UU Conflict") }, Clean));
	TestTrue(TEXT("Only clean tracked paths"), Clean.Num() == 1 && Clean.Contains(TEXT("With spaces.uasset")));
	TestFalse(TEXT("Reject ambiguous input"), Worker->SelectCleanFiles(Tracked, { TEXT("bad") }, Clean));
	TestTrue(TEXT("No partial selection"), Clean.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystSoftRevertTest, "Amethyst.Git.Revert.SoftSelection", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystSoftRevertTest::RunTest(const FString& Parameters)
{
	const auto Operation = ISourceControlOperation::Create<FRevert>();
	Operation->SetSoftRevert(true);
	const auto Worker = MakeShared<FAmethystGitRevertWorker, ESPMode::ThreadSafe>();
	FAmethystGitSourceControlCommand Command(Operation, Worker);
	// Keep this test independent of the open project even if selection handling regresses.
	Command.PathToGitBinary.Reset();
	Command.PathToRepositoryRoot = FPaths::ProjectSavedDir() / FGuid::NewGuid().ToString();
	Command.PathToGitRoot = Command.PathToRepositoryRoot;
	Command.bUsingGitLfsLocking = false;
	TestFalse(TEXT("An empty soft selection cannot revert the repository"), Worker->Execute(Command));
	TestTrue(TEXT("The missing selection is reported"), !Command.ResultInfo.ErrorMessages.IsEmpty());
	Command.ResultInfo.ErrorMessages.Reset();
	Command.Files.Add(Command.PathToRepositoryRoot / TEXT("Local.uasset"));
	TestTrue(TEXT("Without locking there is no checkout to release"), Worker->Execute(Command));
	TestTrue(TEXT("No Git command required"), Command.ResultInfo.ErrorMessages.IsEmpty());
	return true;
}

#endif
