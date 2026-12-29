// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitAsyncTests.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Tests async behavior in the editor automation suite.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-27T04:42:10-03:00
//  Modification Date : 2026-12-28T21:41:29-03:00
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
	FAmethystFilteredSelectionTest, "Amethyst.Git.Async.FilteredSelection", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystFilteredSelectionTest::RunTest(const FString& Parameters)
{
	const auto Worker = MakeShared<FPreparationTestWorker, ESPMode::ThreadSafe>();
	FAmethystGitSourceControlCommand Filtered(ISourceControlOperation::Create<FUpdateStatus>(), Worker);
	Filtered.PathToGitBinary.Reset();
	Filtered.PathToRepositoryRoot = TEXT("UnrelatedRoot");
	Filtered.Files.Add(TEXT("OutsideRepository.uasset"));
	Filtered.bPrepareFiles = true;
	AddExpectedError(TEXT("Can't find directory path for file"), EAutomationExpectedErrorFlags::Contains, 1);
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
