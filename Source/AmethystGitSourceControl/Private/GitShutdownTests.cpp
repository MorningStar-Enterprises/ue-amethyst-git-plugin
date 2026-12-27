// Copyright (c) 2026 MorningStar Enterprises
// Distributed under the MIT License (see LICENSE.txt).

#include "AmethystGitSourceControlProvider.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AmethystGitSourceControlCommand.h"
#include "AmethystGitSourceControlOperations.h"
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
			Provider.RunPackageTask([this]() { bServiced = IsInGameThread(); });
			return true;
		}

		FAmethystGitSourceControlProvider& Provider;
		FEventRef Started;
		bool bServiced = false;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAmethystShutdownTest, "Amethyst.Git.Shutdown.InFlightCommand",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystShutdownTest::RunTest(const FString& Parameters)
{
	if (!GThreadPool)
	{
		AddError(TEXT("The shutdown test requires a thread pool."));
		return false;
	}
	FAmethystGitSourceControlProvider Provider;
	const auto Worker = MakeShared<FShutdownFetchWorker, ESPMode::ThreadSafe>(Provider);
	const auto Fetch = ISourceControlOperation::Create<FGitFetch>();
	bool bCallback = false;
	auto* Command = new FAmethystGitSourceControlCommand(Fetch, Worker,
		FSourceControlOperationComplete::CreateLambda([&bCallback](const FSourceControlOperationRef&, ECommandResult::Type)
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
	TestTrue(TEXT("Closed provider rejects new work"), Provider.Execute(Fetch, FSourceControlChangelistPtr(), {},
		EConcurrency::Asynchronous) == ECommandResult::Failed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAmethystEarlyCloseTest, "Amethyst.Git.Shutdown.EarlyClose",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystEarlyCloseTest::RunTest(const FString& Parameters)
{
	FAmethystGitSourceControlProvider Provider;
	bool bApplied = false;
	Provider.Initialization = Async(EAsyncExecution::Thread, [&bApplied]() -> TUniqueFunction<void()>
	{
		return [&bApplied]() { bApplied = true; };
	});
	Provider.Close();
	Provider.Tick();
	TestFalse(TEXT("Late initialization discarded"), bApplied);
	TestFalse(TEXT("No pending initialization"), Provider.Initialization.IsValid());
	TestFalse(TEXT("No automatic fetch after close"), Provider.CanAutoFetch(60.0, false, false));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAmethystFetchPolicyTest, "Amethyst.Git.Shutdown.FetchPolicy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystFetchPolicyTest::RunTest(const FString& Parameters)
{
	FAmethystGitSourceControlProvider Provider;
	Provider.bGitRepositoryFound = true;
	Provider.NextFetchTime = 30.0;
	TestFalse(TEXT("No early polling"), Provider.CanAutoFetch(29.0, false, false));
	TestTrue(TEXT("Editor fetch due"), Provider.CanAutoFetch(30.0, false, false));
	TestFalse(TEXT("No polling during cook"), Provider.CanAutoFetch(60.0, true, false));
	TestFalse(TEXT("No unattended polling"), Provider.CanAutoFetch(60.0, false, true));
	Provider.Close();
	return true;
}

#endif
