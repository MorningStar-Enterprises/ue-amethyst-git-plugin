// Copyright (c) 2014-2023 Sebastien Rombauts (sebastien.rombauts@gmail.com)
//
// Distributed under the MIT License (MIT) (See accompanying file LICENSE.txt
// or copy at http://opensource.org/licenses/MIT)

#include "AmethystGitSourceControlCommand.h"

#include "Modules/ModuleManager.h"
#include "AmethystGitSourceControlModule.h"
#include "AmethystGitSourceControlUtils.h"

FAmethystGitSourceControlCommand::FAmethystGitSourceControlCommand(const TSharedRef<class ISourceControlOperation, ESPMode::ThreadSafe>& InOperation, const TSharedRef<class IAmethystGitSourceControlWorker, ESPMode::ThreadSafe>& InWorker, const FSourceControlOperationComplete& InOperationCompleteDelegate)
	: Operation(InOperation)
	, Worker(InWorker)
	, OperationCompleteDelegate(InOperationCompleteDelegate)
	, bExecuteProcessed(false)
	, bCancelled(0)
	, bCommandSuccessful(false)
	, bAutoDelete(true)
	, Concurrency(EConcurrency::Synchronous)
{
	// cache the providers settings here
	const FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
	const FAmethystGitSourceControlProvider& Provider = AmethystGitSourceControl.GetProvider();
	PathToGitBinary = Provider.GetGitBinaryPath();
	bUsingGitLfsLocking = Provider.UsesCheckout();
	PathToRepositoryRoot = Provider.GetPathToRepositoryRoot();
	PathToGitRoot = Provider.GetPathToGitRoot();
}

void FAmethystGitSourceControlCommand::UpdateRepositoryRootIfSubmodule(TArray<FString>& AbsoluteFilePaths)
{
	PathToRepositoryRoot = AmethystGitSourceControlUtils::ChangeRepositoryRootIfSubmodule(AbsoluteFilePaths, PathToGitBinary, PathToRepositoryRoot);
	PathToGitRoot = PathToRepositoryRoot;
}

bool FAmethystGitSourceControlCommand::DoWork()
{
	bool bStaged = true;
	for (const TSharedFuture<bool>& Save : PendingStaging)
	{
		bStaged &= Save.Get();
	}
	bool bResult = false;
	if (!bStaged && Operation->GetName() == "CheckIn")
	{
		ResultInfo.ErrorMessages.Add(TEXT("Could not stage a saved package. Review the index before submitting."));
	}
	else
	{
		bResult = true;
		const bool bExplicitSelection = !Files.IsEmpty();
		if (bPrepareFiles)
		{
			UpdateRepositoryRootIfSubmodule(Files);
		}
		if (!bExplicitSelection || !Files.IsEmpty())
		{
			bWorkerExecuted = true;
			bResult = Worker->Execute(*this);
		}
	}
	bCommandSuccessful = bResult;
	bExecuteProcessed.Store(true);

	return bResult;
}

void FAmethystGitSourceControlCommand::Abandon()
{
	bExecuteProcessed.Store(true);
}

void FAmethystGitSourceControlCommand::DoThreadedWork()
{
	Concurrency = EConcurrency::Asynchronous;
	DoWork();
}

void FAmethystGitSourceControlCommand::Cancel()
{
	FPlatformAtomics::InterlockedExchange(&bCancelled, 1);
}

bool FAmethystGitSourceControlCommand::IsCanceled() const
{
	return bCancelled != 0;
}

ECommandResult::Type FAmethystGitSourceControlCommand::ReturnResults()
{
	// Save any messages that have accumulated
	for (const auto& String : ResultInfo.InfoMessages)
	{
		Operation->AddInfoMessge(FText::FromString(String));
	}
	for (const auto& String : ResultInfo.ErrorMessages)
	{
		Operation->AddErrorMessge(FText::FromString(String));
	}

	// run the completion delegate if we have one bound
	ECommandResult::Type Result = bCancelled ? ECommandResult::Cancelled : (bCommandSuccessful ? ECommandResult::Succeeded : ECommandResult::Failed);
	OperationCompleteDelegate.ExecuteIfBound(Operation, Result);

	return Result;
}
