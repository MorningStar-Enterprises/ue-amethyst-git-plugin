// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitShutdownTests.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Tests shutdown behavior in the editor automation suite.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-26T22:14:40-03:00
//  Modification Date : 2026-12-28T20:57:55-03:00
//  Version           : 1.0.0
//
//  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
//
//  License : MIT (see LICENSE.txt).
// -------------------------------------------------------------------------------------------------------------------------------------------------------------

// Copyright (c) 2026 MorningStar Enterprises
// Distributed under the MIT License (see LICENSE.txt).

/**
 * @file AmethystGitShutdownTests.cpp
 * @brief Tests shutdown behavior in the editor automation suite.
 */

#include "AmethystGitSourceControlProvider.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Operations/AmethystGitSourceControlCommand.h"
#include "Operations/AmethystGitSourceControlOperations.h"
#include "Async/Async.h"
#include "HAL/Event.h"
#include "Misc/AutomationTest.h"

namespace
{
/** Keep a worker in flight until Close services its game-thread request. */
class FShutdownFetchWorker final : public IAmethystGitSourceControlWorker
{
public:
	explicit FShutdownFetchWorker(FAmethystGitSourceControlProvider& InProvider) : Provider(InProvider) {}
	virtual FName GetName() const override { return TEXT("Fetch"); }
	virtual bool UpdateStates() const override { return false; }

	virtual bool Execute(FAmethystGitSourceControlCommand& Command) override
	{
		Started->Trigger();
		Provider.RunPackageTask(
			[this]()
			{
				bServiced = IsInGameThread();
			});
		return true;
	}

	FAmethystGitSourceControlProvider& Provider;
	FEventRef Started;
	bool bServiced = false;
};
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystShutdownTest, "Amethyst.Git.Shutdown.InFlightCommand", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystShutdownTest::RunTest(const FString& Parameters)
{
	if (!GThreadPool)
	{
		AddError(TEXT("The shutdown test requires a thread pool."));
		return false;
	}
	FAmethystGitSourceControlProvider Provider;
	const auto Worker = MakeShared<FShutdownFetchWorker, ESPMode::ThreadSafe>(Provider);
	const auto Fetch = ISourceControlOperation::Create<FAmethystGitFetch>();
	bool bCallback = false;
	auto* Command = new FAmethystGitSourceControlCommand(
		Fetch,
		Worker,
		FSourceControlOperationComplete::CreateLambda(
			[&bCallback](const FSourceControlOperationRef&, ECommandResult::Type)
			{
				bCallback = true;
			}));
	Provider.IssueCommand(*Command);
	TestTrue(TEXT("Worker started"), Worker->Started->Wait(5000));
	Provider.Close();
	Provider.Close();
	Provider.Tick();
	TestTrue(TEXT("Package work finished on the game thread"), Worker->bServiced);
	TestTrue(TEXT("Queue drained"), Provider.CommandQueue.IsEmpty() && Provider.PackageTasks.IsEmpty());
	TestFalse(TEXT("No callback after shutdown"), bCallback);
	TestTrue(
		TEXT("Closed provider rejects new work"),
		Provider.Execute(Fetch, FSourceControlChangelistPtr(), {}, EConcurrency::Asynchronous) == ECommandResult::Failed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystEarlyCloseTest, "Amethyst.Git.Shutdown.EarlyClose", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystEarlyCloseTest::RunTest(const FString& Parameters)
{
	FAmethystGitSourceControlProvider Provider;
	bool bApplied = false;
	Provider.Initialization = Async(
		EAsyncExecution::Thread,
		[&bApplied]() -> TUniqueFunction<void()>
		{
			return [&bApplied]()
			{
				bApplied = true;
			};
		});
	Provider.Close();
	Provider.Tick();
	TestFalse(TEXT("Late initialization discarded"), bApplied);
	TestFalse(TEXT("No pending initialization"), Provider.Initialization.IsValid());
	TestFalse(TEXT("No automatic fetch after close"), Provider.CanAutoFetch(60.0, false, false));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystFetchPolicyTest, "Amethyst.Git.Shutdown.FetchPolicy", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystFetchPolicyTest::RunTest(const FString& Parameters)
{
	FAmethystGitSourceControlProvider Provider;
	Provider.bGitRepositoryFound = true;
	Provider.NextFetchTime = 30.0;
	TestFalse(TEXT("No early polling"), Provider.CanAutoFetch(29.0, false, false));
	TestTrue(TEXT("Editor fetch due"), Provider.CanAutoFetch(30.0, false, false));
	Provider.bLocalOnly = true;
	Provider.bUsingGitLfsLocking = true;
	TestFalse(TEXT("Local repositories do not require checkout"), Provider.UsesCheckout());
	TestFalse(TEXT("Local files remain writable"), Provider.UsesLocalReadOnlyState());
	TestFalse(TEXT("Local repositories never fetch"), Provider.CanAutoFetch(30.0, false, false));
	Provider.bLocalOnly = false;
	TestTrue(TEXT("Local mode preserves the locking preference"), Provider.UsesCheckout());
	TestFalse(TEXT("No polling during cook"), Provider.CanAutoFetch(60.0, true, false));
	TestFalse(TEXT("No unattended polling"), Provider.CanAutoFetch(60.0, false, true));
	Provider.Close();
	return true;
}

#endif
