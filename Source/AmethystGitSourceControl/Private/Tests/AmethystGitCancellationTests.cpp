// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitCancellationTests.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Tests cancellation behavior in the editor automation suite.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-27T04:52:32-03:00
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
 * @file AmethystGitCancellationTests.cpp
 * @brief Tests cancellation behavior in the editor automation suite.
 */

#include "AmethystGitSourceControlProvider.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Operations/AmethystGitSourceControlCommand.h"
#include "Operations/AmethystGitSourceControlOperations.h"
#include "Misc/AutomationTest.h"
#include "SourceControlOperations.h"

namespace
{
/** Request cancellation from the game thread after preparing unpublished results. */
class FQueryCancelWorker final : public IAmethystGitSourceControlWorker
{
public:
	explicit FQueryCancelWorker(FAmethystGitSourceControlProvider& InProvider) : Provider(InProvider) {}
	virtual FName GetName() const override { return TEXT("UpdateStatus"); }
	virtual bool UpdateStates() const override
	{
		bPublished = true;
		return true;
	}

	virtual bool Execute(FAmethystGitSourceControlCommand& Command) override
	{
		Provider.PublishChangelists(
			[this]()
			{
				bPublished = true;
			});
		Provider.RunPackageTask(
			[this, Operation = Command.Operation]()
			{
				bOffered = Provider.CanCancelOperation(Operation);
				Provider.CancelOperation(Operation);
				Provider.CancelOperation(Operation);
				bWithdrawn = !Provider.CanCancelOperation(Operation);
			});
		Command.ResultInfo.ErrorMessages.Add(TEXT("Discard this partial result"));
		bStopped = FAmethystGitSourceControlCommand::IsQueryCanceled();
		return true;
	}

	FAmethystGitSourceControlProvider& Provider;
	bool bOffered = false;
	bool bWithdrawn = false;
	bool bStopped = false;
	mutable bool bPublished = false;
};
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystQueryCancelTest, "Amethyst.Git.Cancel.Completion", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystQueryCancelTest::RunTest(const FString& Parameters)
{
	if (!GThreadPool)
	{
		AddError(TEXT("Cancellation tests require a worker pool."));
		return false;
	}
	FAmethystGitSourceControlProvider Provider;
	for (bool bAsync : { false, true })
	{
		const auto Worker = MakeShared<FQueryCancelWorker, ESPMode::ThreadSafe>(Provider);
		const auto Operation = ISourceControlOperation::Create<FUpdateStatus>();
		int32 Calls = 0;
		auto* Command = new FAmethystGitSourceControlCommand(
			Operation,
			Worker,
			FSourceControlOperationComplete::CreateLambda(
				[&](const FSourceControlOperationRef&, ECommandResult::Type Result)
				{
					++Calls;
					TestTrue(TEXT("Cancelled after worker stopped"), Worker->bStopped && Result == ECommandResult::Cancelled);
					TestTrue(TEXT("Completion on game thread"), IsInGameThread());
				}));
		Command->bAutoDelete = bAsync;
		if (bAsync)
		{
			Provider.IssueCommand(*Command);
			const double Deadline = FPlatformTime::Seconds() + 5.0;
			while (!Calls && FPlatformTime::Seconds() < Deadline)
			{
				Provider.Tick();
				FPlatformProcess::Sleep(0.001f);
			}
			if (!Calls)
			{
				Provider.Close();
				AddError(TEXT("Missing cancellation callback."));
				return false;
			}
		}
		else
		{
			TestTrue(
				TEXT("Synchronous cancellation result"), Provider.ExecuteSynchronousCommand(*Command, FText::GetEmpty(), true) == ECommandResult::Cancelled);
		}
		Provider.Tick();
		TestEqual(TEXT("Exactly one callback"), Calls, 1);
		TestTrue(TEXT("Cancellation only offered once"), Worker->bOffered && Worker->bWithdrawn);
		TestFalse(TEXT("No partial states or changelists"), Worker->bPublished);
		TestTrue(TEXT("No partial errors"), Operation->GetResultInfo().ErrorMessages.IsEmpty());
		TestTrue(TEXT("Queue drained"), Provider.CommandQueue.IsEmpty());
	}
	Provider.Close();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystCancelPolicyTest, "Amethyst.Git.Cancel.Policy", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystCancelPolicyTest::RunTest(const FString& Parameters)
{
	FAmethystGitSourceControlProvider Provider;
	const auto Worker = MakeShared<FQueryCancelWorker, ESPMode::ThreadSafe>(Provider);
	const FSourceControlOperationRef Protected[] = { ISourceControlOperation::Create<FCheckIn>(),    ISourceControlOperation::Create<FCheckOut>(),
													 ISourceControlOperation::Create<FMarkForAdd>(), ISourceControlOperation::Create<FDelete>(),
													 ISourceControlOperation::Create<FRevert>(),     ISourceControlOperation::Create<FSync>(),
													 ISourceControlOperation::Create<FResolve>(),    ISourceControlOperation::Create<FAmethystGitFetch>() };
	for (const auto& Operation : Protected)
	{
		FAmethystGitSourceControlCommand Command(Operation, Worker);
		Command.Cancel();
		TestFalse(*Operation->GetName().ToString(), Command.CanCancel() || Command.IsCanceled());
	}
	FAmethystGitSourceControlCommand Query(ISourceControlOperation::Create<FUpdatePendingChangelistsStatus>(), Worker);
	Query.Cancel();
	TestTrue(TEXT("Cancel before dispatch"), Query.IsCanceled());
	TestFalse(TEXT("Skip cancelled work"), Query.DoWork());
	TestFalse(TEXT("Worker never started"), Query.bWorkerExecuted);
	TestFalse(TEXT("No leaked cancellation scope"), FAmethystGitSourceControlCommand::IsQueryCanceled());
	Provider.Close();
	return true;
}

#endif
