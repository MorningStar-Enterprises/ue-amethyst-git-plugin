// Copyright (c) 2026 MorningStar Enterprises
// Distributed under the MIT License (see LICENSE.txt).

#include "GitRevertLocks.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AmethystGitSourceControlChangelistState.h"
#include "AmethystGitSourceControlModule.h"
#include "AmethystGitSourceControlOperations.h"
#include "AmethystGitSourceControlProvider.h"
#include "AmethystGitSourceControlState.h"
#include "GitLockedFilesCache.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAmethystRevertLocksTest, "Amethyst.Git.Revert.VerifiedOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystRevertLocksTest::RunTest(const FString& Parameters)
{
	using namespace AmethystGitSourceControlUtils;
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	const FString Mine = Root / TEXT("Content/My Asset.uasset");
	const FString Other = Root / TEXT("Content/Other.uasset");
	const TArray<FString> Files = { Mine, Other };
	TMap<FString, FString> Locks;
	const TArray<FString> Rows = {
		TEXT("O Content/My Asset.uasset     \tFixture\tID:A-1"),
		TEXT("O Content/Unrelated.uasset\tFixture\tID:2"),
		TEXT("  Content/Other.uasset\tFixture\tID:3")
	};
	TestTrue(TEXT("Verified response"), ParseRevertLocks(Root, Files, Rows, Locks));
	TestEqual(TEXT("Only the requested owned lock"), Locks.Num(), 1);
	TestEqual(TEXT("Exact ID"), Locks.FindRef(Mine), FString(TEXT("A-1")));
	TArray<FString> Invalid = Rows;
	Invalid.Add(TEXT("O Content/Another.uasset\tFixture\tID:A-1"));
	TestFalse(TEXT("Duplicate lock ID"), ParseRevertLocks(Root, Files, Invalid, Locks));
	TestTrue(TEXT("No partial results"), Locks.IsEmpty());
	TestFalse(TEXT("Outside repository"), ParseRevertLocks(Root, Files, { TEXT("O ../File\tFixture\tID:1") }, Locks));
	TestFalse(TEXT("Invalid ID"), ParseRevertLocks(Root, Files, { TEXT("O File\tFixture\tID:1 --force") }, Locks));
	TestFalse(TEXT("Unverified list"), ParseRevertLocks(Root, Files, { TEXT("File\tFixture\tID:1") }, Locks));
	TestTrue(TEXT("No locks"), ParseRevertLocks(Root, Files, {}, Locks));

	FGitLockedFilesCache Cache([](const FString&, const FString&, bool) {});
	FGitLockedFilesCache::FLocks Snapshot;
	const uint64 Older = Cache.BeginRefresh(Root);
	Cache.Invalidate(Root);
	TestFalse(TEXT("Discard pre-revert response"), Cache.Publish(Root, Older, FDateTime::Now(), Snapshot));
	FDateTime Updated;
	Cache.Read(Root, Snapshot, Updated);
	TestTrue(TEXT("Next query must refresh"), Updated == FDateTime::MinValue());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAmethystRevertListsTest, "Amethyst.Git.Revert.Changelists",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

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
		FGitRevertWorker Worker;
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

#endif
