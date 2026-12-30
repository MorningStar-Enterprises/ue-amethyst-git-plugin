// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitAsyncTests.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Tests async behavior in the editor automation suite.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-27T04:42:10-03:00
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
 * @file AmethystGitAsyncTests.cpp
 * @brief Tests async behavior in the editor automation suite.
 */

#include "Operations/AmethystGitSourceControlCommand.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Operations/IAmethystGitSourceControlWorker.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Repository/AmethystGitRepository.h"
#include "SourceControlOperations.h"

namespace
{
/** Record execution without running any repository command. */
class FPreparationTestWorker final : public IAmethystGitSourceControlWorker
{
public:
	virtual FName GetName() const override { return TEXT("UpdateStatus"); }
	virtual bool Execute(FAmethystGitSourceControlCommand&) override
	{
		++Calls;
		return true;
	}
	virtual bool UpdateStates() const override { return false; }

	int32 Calls = 0;
};
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystReconcileRootsTest, "Amethyst.Git.Reconcile.ContentRoots", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystReconcileRootsTest::RunTest(const FString& Parameters)
{
	const FString Parent = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());
	const FString Project = Parent / TEXT("Game/");
	const FString Plugin = Project / TEXT("Plugins/Local/Content/");
	const TArray<FString> Roots = AmethystGitSourceControlUtils::GetProjectContentDirectories(
		Project, { Plugin, Plugin, Parent / TEXT("Engine/Content/"), Parent / TEXT("GameOther/Content/"), Project / TEXT("../Shared/Content/") });
	TestEqual(TEXT("Only project and local plugin roots"), Roots.Num(), 2);
	TestTrue(TEXT("Project assets remain discoverable"), Roots.Contains(Project / TEXT("Content/")));
	TestTrue(TEXT("Project plugin assets remain discoverable"), Roots.Contains(Plugin));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystCopySelectionTest, "Amethyst.Git.Copy.RepositorySelection", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystCopySelectionTest::RunTest(const FString& Parameters)
{
	const auto Worker = MakeShared<FPreparationTestWorker, ESPMode::ThreadSafe>();
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("CopyRoot"));
	const FString Source = Root / TEXT("Content/Original.uasset");
	const FString Target = Root / TEXT("Content/Nested/Moved.uasset");
	const auto Check = [&](const FString& Destination, bool bValid)
	{
		const auto Copy = ISourceControlOperation::Create<FCopy>();
		Copy->SetDestination(Destination);
		FAmethystGitSourceControlCommand Request(Copy, Worker);
		Request.PathToGitBinary.Reset();
		Request.PathToRepositoryRoot = Root;
		Request.Files = { Source };
		Request.bPrepareFiles = true;
		TestEqual(TEXT("Copy selection result"), Request.DoWork(), bValid);
		if (bValid)
		{
			TestTrue(TEXT("Validate source and destination together"), Request.Files.Num() == 2 && Request.Files[0] == Source && Request.Files[1] == Target);
		}
		else
		{
			TestFalse(TEXT("Invalid copy cannot run"), Request.bWorkerExecuted);
			TestFalse(TEXT("Invalid copy reports a reason"), Request.ResultInfo.ErrorMessages.IsEmpty());
		}
	};
	Check(Target, true);
	Check(FString(), false);
	Check(Source, false);
	Check(Root / TEXT("Content/../Content/Original.uasset"), false);
	Check(Root / TEXT("../Other/Moved.uasset"), false);
	Check(Root / TEXT(".git/config"), false);
	TestEqual(TEXT("Only one valid copy"), Worker->Calls, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystRepositorySelectionTest, "Amethyst.Git.Async.RepositorySelection", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystRepositorySelectionTest::RunTest(const FString& Parameters)
{
	const auto Worker = MakeShared<FPreparationTestWorker, ESPMode::ThreadSafe>();
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("BoundaryRoot"));
	const FString Local = Root / TEXT("Content/A.uasset");
	const FString Other = Root + TEXT("-Other/B.uasset");
	const auto Reject = [&](TArray<FString> Files)
	{
		FAmethystGitSourceControlCommand Request(ISourceControlOperation::Create<FMarkForAdd>(), Worker);
		Request.PathToGitBinary.Reset();
		Request.PathToRepositoryRoot = Root;
		Request.Files = MoveTemp(Files);
		Request.bPrepareFiles = true;
		TestFalse(TEXT("Invalid write fails"), Request.DoWork());
		TestFalse(TEXT("No partial write"), Request.bWorkerExecuted);
		TestFalse(TEXT("Caller receives a diagnostic"), Request.ResultInfo.ErrorMessages.IsEmpty());
	};
	Reject({ Local, Other });
	Reject({ Other, Local });
	Reject({ Root / TEXT("../Outside.uasset") });
	Reject({ Root / TEXT(".git/config") });
	TestEqual(TEXT("No write was dispatched"), Worker->Calls, 0);

	FAmethystGitSourceControlCommand Status(ISourceControlOperation::Create<FUpdateStatus>(), Worker);
	Status.PathToGitBinary.Reset();
	Status.PathToRepositoryRoot = Root;
	Status.Files = { Other, Local };
	Status.bPrepareFiles = true;
	TestTrue(TEXT("Status accepts a partial selection"), Status.DoWork());
	TestTrue(TEXT("Only the local path survives"), Status.Files.Num() == 1 && Status.Files[0] == Local);
	TestEqual(TEXT("Only one status request"), Worker->Calls, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystFilteredSelectionTest, "Amethyst.Git.Async.FilteredSelection", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystFilteredSelectionTest::RunTest(const FString& Parameters)
{
	const auto Worker = MakeShared<FPreparationTestWorker, ESPMode::ThreadSafe>();
	FAmethystGitSourceControlCommand Filtered(ISourceControlOperation::Create<FUpdateStatus>(), Worker);
	Filtered.PathToGitBinary.Reset();
	Filtered.PathToRepositoryRoot = TEXT("UnrelatedRoot");
	Filtered.Files.Add(TEXT("OutsideRepository.uasset"));
	Filtered.bPrepareFiles = true;
	TestTrue(TEXT("Filtered selection succeeds"), Filtered.DoWork());
	Filtered.Cancel();
	TestFalse(TEXT("Late cancellation cannot replace a successful result"), Filtered.IsCanceled());
	TestTrue(TEXT("Selection emptied"), Filtered.Files.IsEmpty());
	TestFalse(TEXT("No worker state to publish"), Filtered.bWorkerExecuted);
	TestEqual(TEXT("Never widen a filtered selection"), Worker->Calls, 0);

	FAmethystGitSourceControlCommand All(ISourceControlOperation::Create<FUpdateStatus>(), Worker);
	All.bPrepareFiles = true;
	TestTrue(TEXT("Original empty selection still executes"), All.DoWork());
	TestEqual(TEXT("One repository-wide request"), Worker->Calls, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystSaveBarrierTest, "Amethyst.Git.Async.StagingFailure", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystSaveBarrierTest::RunTest(const FString& Parameters)
{
	const auto Worker = MakeShared<FPreparationTestWorker, ESPMode::ThreadSafe>();
	TPromise<bool> First, Second;
	FAmethystGitSourceControlCommand Submit(ISourceControlOperation::Create<FCheckIn>(), Worker);
	Submit.PendingStaging.Add(First.GetFuture().Share());
	Submit.PendingStaging.Add(Second.GetFuture().Share());
	First.SetValue(false);
	Second.SetValue(true);
	TestFalse(TEXT("Later success cannot hide an earlier failed save"), Submit.DoWork());
	TestEqual(TEXT("Skip submit"), Worker->Calls, 0);
	TestFalse(TEXT("Report failure"), Submit.ResultInfo.ErrorMessages.IsEmpty());

	FAmethystGitSourceControlCommand Status(ISourceControlOperation::Create<FUpdateStatus>(), Worker);
	Status.PendingStaging = Submit.PendingStaging;
	TestTrue(TEXT("Status remains available to review the index"), Status.DoWork());
	TestEqual(TEXT("Run status once"), Worker->Calls, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystCheckoutStatusTest, "Amethyst.Git.Async.CheckoutStatus", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystCheckoutStatusTest::RunTest(const FString& Parameters)
{
	const auto Worker = MakeShared<FPreparationTestWorker, ESPMode::ThreadSafe>();
	FAmethystGitSourceControlCommand Checkout(ISourceControlOperation::Create<FCheckOut>(), Worker);
	Checkout.Files = { TEXT("Content/One.uasset"), TEXT("Content/Two.uasset") };
	Checkout.CaptureCheckoutPaths();
	Checkout.Files.Reset();
	FAmethystGitSourceControlCommand Status(ISourceControlOperation::Create<FUpdateStatus>(), Worker);
	TestFalse(TEXT("No explicit file selection"), Checkout.OverlapsStatus(Status));
	Status.Files.Add(TEXT("Content/Other.uasset"));
	TestFalse(TEXT("Unrelated file"), Checkout.OverlapsStatus(Status));
	Status.Files.Add(TEXT("Content/Folder/../Two.uasset"));
	TestTrue(TEXT("Original selection survives worker filtering"), Checkout.OverlapsStatus(Status));
	Status.CaptureCheckoutPaths();
	TestFalse(TEXT("Another status query is not a checkout"), Status.OverlapsStatus(Status));
	FAmethystGitSourceControlCommand Submit(ISourceControlOperation::Create<FCheckIn>(), Worker);
	Submit.Files = Status.Files;
	TestFalse(TEXT("Only status requests wait"), Checkout.OverlapsStatus(Submit));
	return true;
}

#endif
