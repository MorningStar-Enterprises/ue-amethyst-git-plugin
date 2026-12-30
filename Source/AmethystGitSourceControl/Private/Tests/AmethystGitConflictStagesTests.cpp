// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitConflictStagesTests.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Tests conflict stages behavior in the editor automation suite.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-26T22:36:10-03:00
//  Modification Date : 2026-12-29T23:16:33-03:00
//  Version           : 1.0.0
//
//  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
//
//  License : MIT (see LICENSE.txt).
// -------------------------------------------------------------------------------------------------------------------------------------------------------------

// Copyright (c) 2026 MorningStar Enterprises
// Distributed under the MIT License (see LICENSE.txt).

/**
 * @file AmethystGitConflictStagesTests.cpp
 * @brief Tests conflict stages behavior in the editor automation suite.
 */

#include "Repository/AmethystGitConflictStages.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AmethystGitSourceControlModule.h"
#include "AmethystGitSourceControlProvider.h"
#include "AmethystGitSourceControlState.h"
#include "AmethystGitSourceControlUtils.h"
#include "Repository/AmethystGitRepository.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystConflictStagesTest, "Amethyst.Git.Conflict.IndexStages", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystConflictStagesTest::RunTest(const FString& Parameters)
{
	using namespace AmethystGitSourceControlUtils;
	FAmethystGitConflictStages Stages;
	const FString Base = FString::ChrN(40, 'a');
	const FString Ours = FString::ChrN(40, 'b');
	const FString Theirs = FString::ChrN(40, 'c');
	const auto Rows = [&](const FString& File)
	{
		return TArray<FString>{ TEXT("100644 ") + Theirs + TEXT(" 3\t") + File,
								TEXT("100644 ") + Base + TEXT(" 1\t") + File,
								TEXT("100644 ") + Ours + TEXT(" 2\t") + File };
	};

	const FString Short = TEXT("Content/A.uasset");
	const FString Long = TEXT("Content/Environments/Esta\u00e7\u00e3o Central/Props/Porta de Emerg\u00eancia.uasset");
	for (const FString& File : { Short, Long })
	{
		TestTrue(TEXT("Out-of-order records"), ParseConflictStages(Rows(File), Stages));
		TestEqual(TEXT("Complete path"), Stages.Filename, File);
		TestEqual(TEXT("Ancestor"), Stages.BaseId, Base);
		TestEqual(TEXT("Ours"), Stages.OursId, Ours);
		TestEqual(TEXT("Theirs"), Stages.TheirsId, Theirs);
	}

	TArray<FString> Records = Rows(Short);
	Records.Pop();
	TestFalse(TEXT("Incomplete conflict"), ParseConflictStages(Records, Stages));
	TestTrue(TEXT("Invalid input clears previous result"), Stages.Filename.IsEmpty() && Stages.BaseId.IsEmpty());
	Records.Add(Rows(Short)[0]);
	TestFalse(TEXT("Duplicate stage"), ParseConflictStages(Records, Stages));
	Records[2] = Rows(Long)[2];
	TestFalse(TEXT("Mixed paths"), ParseConflictStages(Records, Stages));
	Records[2] = TEXT("100644 ") + Ours + TEXT(" 2 Content/A.uasset");
	TestFalse(TEXT("Missing delimiter"), ParseConflictStages(Records, Stages));
	return true;
}

#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 3
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystMergeSaveTest, "Amethyst.Git.Conflict.MergeSave", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystMergeSaveTest::RunTest(const FString& Parameters)
{
	FGitPendingMergeSave Pending;
	Pending.Package = GetTransientPackage();
	Pending.File = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir(), TEXT("BP_Merge.uasset"));
	Pending.Frame = 100;
	Pending.Stages = { TEXT("Content/BP_Merge.uasset"), FString::ChrN(40, 'a'), FString::ChrN(40, 'b'), FString::ChrN(40, 'c') };

	TestTrue(TEXT("Immediate save of the merge target"), Pending.Matches(Pending.File, GetTransientPackage(), 100));
	TestFalse(TEXT("Unrelated package"), Pending.Matches(Pending.File, nullptr, 100));
	TestFalse(TEXT("Backup path"), Pending.Matches(Pending.File + TEXT(".bak"), GetTransientPackage(), 100));
	TestFalse(TEXT("Later save after cancellation"), Pending.Matches(Pending.File, GetTransientPackage(), 101));
	TestTrue(TEXT("Original conflict"), Pending.IsUnchanged(Pending.Stages));
	auto Changed = Pending.Stages;
	Changed.OursId = FString::ChrN(40, 'd');
	TestFalse(TEXT("Replaced working revision"), Pending.IsUnchanged(Changed));
	Changed = Pending.Stages;
	Changed.TheirsId = FString::ChrN(40, 'e');
	TestFalse(TEXT("Replaced incoming revision"), Pending.IsUnchanged(Changed));
	TestFalse(TEXT("Conflict already resolved"), Pending.IsUnchanged({}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystConflictRequestTest, "Amethyst.Git.Conflict.DownloadRequest", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystConflictRequestTest::RunTest(const FString& Parameters)
{
	using namespace AmethystGitSourceControlUtils;
	const FString Path = TEXT("Content/Folder #1/Asset Name.uasset");
	FString File;
	FString Id;
	for (int32 Length : { 40, 64 })
	{
		const FString Blob = FString::ChrN(Length, 'a');
		TestTrue(TEXT("Full object ID"), SplitConflictRequest(Path + TEXT("#") + Blob, File, Id));
		TestEqual(TEXT("Only the final delimiter separates the revision"), File, Path);
		TestEqual(TEXT("Full blob ID preserved"), Id, Blob);
	}
	TestFalse(TEXT("Missing revision"), SplitConflictRequest(Path, File, Id));
	TestFalse(TEXT("Missing path"), SplitConflictRequest(TEXT("#") + FString::ChrN(40, 'b'), File, Id));
	TestFalse(TEXT("Short ID"), SplitConflictRequest(Path + TEXT("#abcdef01"), File, Id));
	TestFalse(TEXT("Non-hex ID"), SplitConflictRequest(Path + TEXT("#") + FString::ChrN(40, 'g'), File, Id));
	TestTrue(TEXT("Invalid input clears both outputs"), File.IsEmpty() && Id.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystConflictCacheTest, "Amethyst.Git.Conflict.ResolveInfo", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystConflictCacheTest::RunTest(const FString& Parameters)
{
	using namespace AmethystGitSourceControlUtils;
	FAmethystGitSourceControlProvider& Provider = FAmethystGitSourceControlModule::Get().GetProvider();
	const FString Relative = TEXT("Content/Conflict_") + FGuid::NewGuid().ToString() + TEXT(".uasset");
	const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / Relative);
	TMap<FString, FAmethystGitSourceControlState> Input;
	auto& State = Input.Add(File, FAmethystGitSourceControlState(File));
	State.State.FileState = EFileState::Unmerged;
	State.PendingResolveInfo.BaseFile = Relative;
	State.PendingResolveInfo.RemoteFile = Relative;
	State.PendingResolveInfo.BaseRevision = FString::ChrN(40, 'a');
	State.PendingResolveInfo.RemoteRevision = FString::ChrN(40, 'c');

	TMap<const FString, FGitState> Snapshot;
	CollectNewStates(Input, Snapshot);
	State.PendingResolveInfo = {};
	UpdateCachedStates(Snapshot);
	const auto Cached = Provider.GetStateInternal(File);
	const auto Info = Cached->GetResolveInfo();
	TestTrue(TEXT("Conflict reaches cache"), Cached->IsConflicted() && Info.IsValid());
	TestEqual(TEXT("Base path survives"), Info.BaseFile, File);
	TestEqual(TEXT("Remote path survives"), Info.RemoteFile, File);
	TestEqual(TEXT("Base blob survives"), Info.BaseRevision, FString::ChrN(40, 'a'));
	TestEqual(TEXT("Remote blob survives"), Info.RemoteRevision, FString::ChrN(40, 'c'));

	TMap<const FString, FGitState> Update;
	CollectNewStates({ File }, Update, EFileState::Unset, ETreeState::Unset, ELockState::Locked);
	UpdateCachedStates(Update);
	TestTrue(TEXT("Lock-only refresh preserves conflict"), Cached->GetResolveInfo().IsValid());
	CollectNewStates(Input, Update);
	UpdateCachedStates(Update);
	TestTrue(TEXT("Incomplete conflict clears stale metadata"), Cached->IsConflicted() && !Cached->GetResolveInfo().IsValid());
	UpdateCachedStates(Snapshot);
	CollectNewStates({ File }, Update, EFileState::Added, ETreeState::Staged);
	UpdateCachedStates(Update);
	TestTrue(TEXT("Staging resolves conflict"), !Cached->IsConflicted() && !Cached->GetResolveInfo().IsValid());

	Provider.RemoveFileFromIgnoreForceCache(File);
	Provider.RemoveFileFromCache(File);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystConflictRevisionsTest, "Amethyst.Git.Conflict.Revisions", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystConflictRevisionsTest::RunTest(const FString& Parameters)
{
	const FString Relative = TEXT("Content/Example Asset.uasset");
	const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / Relative);
	FAmethystGitSourceControlState State(File);
	State.State.FileState = EFileState::Unmerged;
	State.PendingResolveInfo.BaseFile = Relative;
	State.PendingResolveInfo.RemoteFile = Relative;
	State.PendingResolveInfo.BaseRevision = FString::ChrN(40, 'a');
	State.PendingResolveInfo.RemoteRevision = FString::ChrN(40, 'c');

	const auto Info = State.GetResolveInfo();
	TestEqual(TEXT("Git path remains relative"), State.PendingResolveInfo.RemoteFile, Relative);
	if (!TestEqual(TEXT("Incoming available without log"), State.GetHistorySize(), 1))
	{
		return false;
	}
	const auto Incoming = State.GetHistoryItem(0);
	const auto Base = State.FindHistoryRevision(Info.BaseRevision);
	if (!TestTrue(TEXT("Both index revisions available"), Incoming.IsValid() && Base.IsValid()))
	{
		return false;
	}
	TestEqual(TEXT("Incoming blob"), Incoming->GetRevision(), Info.RemoteRevision);
	TestEqual(TEXT("Base blob"), Base->GetRevision(), Info.BaseRevision);
	TestTrue(TEXT("Incoming by ID"), State.FindHistoryRevision(Info.RemoteRevision).IsValid());

	auto Commit = MakeShared<FAmethystGitSourceControlRevision, ESPMode::ThreadSafe>();
	Commit->CommitId = FString::ChrN(40, 'd');
	Commit->ShortCommitId = Commit->CommitId.Left(8);
	Commit->RevisionNumber = 1;
	State.History.Add(Commit);
	TestTrue(TEXT("Committed history follows incoming"), State.GetHistoryItem(1) == Commit);
	TestTrue(TEXT("Short commit ID"), State.FindHistoryRevision(Commit->ShortCommitId) == Commit);
	TestTrue(TEXT("Full commit ID"), State.FindHistoryRevision(Commit->CommitId) == Commit);

	State.State.FileState = EFileState::Added;
	TestEqual(TEXT("Only committed history remains"), State.GetHistorySize(), 1);
	TestTrue(TEXT("First commit restored"), State.GetHistoryItem(0) == Commit);
	TestFalse(TEXT("Resolved base expires"), State.FindHistoryRevision(Info.BaseRevision).IsValid());
	return true;
}
#endif

#endif
