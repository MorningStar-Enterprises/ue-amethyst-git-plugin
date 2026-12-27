// Copyright (c) 2026 MorningStar Enterprises
// Distributed under the MIT License (see LICENSE.txt).

#include "AmethystGitSourceControlCommand.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "IAmethystGitSourceControlWorker.h"
#include "Misc/AutomationTest.h"
#include "SourceControlOperations.h"

namespace
{
	/** Record execution without running any repository command. */
	class FPreparationTestWorker final : public IAmethystGitSourceControlWorker
	{
	public:
		virtual FName GetName() const override { return TEXT("UpdateStatus"); }
		virtual bool Execute(FAmethystGitSourceControlCommand&) override { ++Calls; return true; }
		virtual bool UpdateStates() const override { return false; }

		int32 Calls = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAmethystFilteredSelectionTest, "Amethyst.Git.Async.FilteredSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAmethystSaveBarrierTest, "Amethyst.Git.Async.StagingFailure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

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

#endif
