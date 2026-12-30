// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitSourceControlCommand.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Carries an operation, cancellation state and results between worker and game threads.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-26T02:44:21-03:00
//  Modification Date : 2026-12-30T00:02:23-03:00
//  Version           : 1.0.0
//
//  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
//
//  License : MIT (see LICENSE.txt).
// -------------------------------------------------------------------------------------------------------------------------------------------------------------

// Copyright (c) 2014-2023 Sebastien Rombauts (sebastien.rombauts@gmail.com)
//
// Distributed under the MIT License (MIT) (See accompanying file LICENSE.txt
// or copy at http://opensource.org/licenses/MIT)

/**
 * @file AmethystGitSourceControlCommand.cpp
 * @brief Carries an operation, cancellation state and results between worker and game threads.
 */

#include "Operations/AmethystGitSourceControlCommand.h"
#include "Misc/EngineVersionComparison.h"
#include "Operations/IAmethystGitSourceControlWorker.h"

#include "Modules/ModuleManager.h"
#include "AmethystGitSourceControlModule.h"
#include "AmethystGitSourceControlUtils.h"
#include "Repository/AmethystGitRepository.h"
#include "SourceControlOperations.h"

FAmethystGitSourceControlCommand::FAmethystGitSourceControlCommand(
	const TSharedRef<class ISourceControlOperation, ESPMode::ThreadSafe>& InOperation,
	const TSharedRef<class IAmethystGitSourceControlWorker, ESPMode::ThreadSafe>& InWorker,
	const FSourceControlOperationComplete& InOperationCompleteDelegate)
	: Operation(InOperation),
	  Worker(InWorker),
	  OperationCompleteDelegate(InOperationCompleteDelegate),
	  bExecuteProcessed(false),
	  bCommandSuccessful(false),
	  bAutoDelete(true),
	  Concurrency(EConcurrency::Synchronous)
{
	const FName Name = Operation->GetName();
	if (Name == "UpdateStatus" || Name == "UpdateChangelistsStatus")
	{
		QueryState.Store(EQueryState::Running);
	}

	// cache the providers settings here
	const FAmethystGitSourceControlModule& AmethystGitSourceControl = FAmethystGitSourceControlModule::Get();
	const FAmethystGitSourceControlProvider& Provider = AmethystGitSourceControl.GetProvider();
	PathToGitBinary = Provider.GetGitBinaryPath();
	bUsingGitLfsLocking = Provider.UsesCheckout();
	PathToRepositoryRoot = Provider.GetPathToRepositoryRoot();
	PathToGitRoot = Provider.GetPathToGitRoot();
}

bool FAmethystGitSourceControlCommand::PrepareFiles(TArray<FString>& AbsoluteFilePaths)
{
	const bool bCopy = Operation->GetName() == "Copy";
	bool bDeferredBranch = false;
	if (bCopy)
	{
		const auto Copy = StaticCastSharedRef<FCopy>(Operation);
		const FString& Destination = Copy->GetDestination();
		if (AbsoluteFilePaths.Num() != 1 || Destination.IsEmpty())
		{
			ResultInfo.ErrorMessages.Add(TEXT("A copy requires one source and one destination."));
			return false;
		}
		// Validate both paths against the original project root before choosing a worktree.
		AbsoluteFilePaths.Add(FPaths::ConvertRelativePathToFull(Destination));
#if !UE_VERSION_OLDER_THAN(5, 6, 0)
		// Only AcceptSource identifies a pre-save branch. UE 5.5 supplies no resolve intent,
		// so its copies must reach the worker even when the destination is missing.
		bDeferredBranch = Copy->CopyMethod == FCopy::ECopyMethod::Branch && Copy->ResolveMethod == FCopy::EResolveMethod::AcceptSource &&
			!FPaths::FileExists(AbsoluteFilePaths.Last());
#endif
	}
	FString Owner;
	if (!AmethystGitSourceControlUtils::PrepareRepositoryFiles(
			AbsoluteFilePaths, PathToGitBinary, PathToRepositoryRoot, Operation->GetName() == "UpdateStatus", Owner, ResultInfo.ErrorMessages, bDeferredBranch))
	{
		return false;
	}
	if (bCopy && (AbsoluteFilePaths.Num() != 2 || FPaths::IsSamePath(AbsoluteFilePaths[0], AbsoluteFilePaths[1])))
	{
		ResultInfo.ErrorMessages.Add(TEXT("Cannot stage a copy with ignored or identical paths."));
		return false;
	}
	if (bDeferredBranch)
	{
		AbsoluteFilePaths.Reset();
	}
	PathToRepositoryRoot = Owner;
	PathToGitRoot = Owner;
	return true;
}

static thread_local FAmethystGitSourceControlCommand* ActiveGitQuery = nullptr;

FAmethystGitSourceControlCommand* FAmethystGitSourceControlCommand::GetActiveQuery()
{
	return ActiveGitQuery;
}

bool FAmethystGitSourceControlCommand::IsQueryCanceled()
{
	return ActiveGitQuery && ActiveGitQuery->IsCanceled();
}

bool FAmethystGitSourceControlCommand::DoWork()
{
	bool bResult = false;
	{
		TGuardValue<FAmethystGitSourceControlCommand*> Scope(ActiveGitQuery, CanCancel() ? this : nullptr);
		bResult = !IsCanceled() && ExecuteWorker();
	}

	EQueryState Expected = EQueryState::Running;
	QueryState.CompareExchange(Expected, EQueryState::Finished);
	bResult &= !IsCanceled();
	bCommandSuccessful = bResult;
	bExecuteProcessed.Store(true);
	return bResult;
}

/**
 * @param[in] Path Absolute filename supplied by the provider.
 * @return Normalized key for comparing checkout and status selections.
 */
static FString CheckoutPathKey(FString Path)
{
	FPaths::NormalizeFilename(Path);
	FPaths::CollapseRelativeDirectories(Path);
#if PLATFORM_WINDOWS
	Path.ToLowerInline();
#endif
	return Path;
}

void FAmethystGitSourceControlCommand::CaptureCheckoutPaths()
{
	if (Operation->GetName() == "CheckOut")
	{
		CheckoutPaths.Reserve(Files.Num());
		for (const FString& File : Files)
		{
			CheckoutPaths.Add(CheckoutPathKey(File));
		}
	}
}

bool FAmethystGitSourceControlCommand::OverlapsStatus(const FAmethystGitSourceControlCommand& Query) const
{
	return !CheckoutPaths.IsEmpty() && Query.Operation->GetName() == "UpdateStatus" &&
		Query.Files.ContainsByPredicate(
			[this](const FString& File)
			{
				return CheckoutPaths.Contains(CheckoutPathKey(File));
			});
}

bool FAmethystGitSourceControlCommand::ExecuteWorker()
{
	bool bStaged = true;
	for (const TSharedFuture<bool>& Save : PendingStaging)
	{
		// A cancelled reader must leave the independent index writer running.
		while (CanCancel() && !Save.WaitFor(FTimespan::FromMilliseconds(10)))
		{
		}
		if (IsCanceled())
		{
			return false;
		}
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
		if (bPrepareFiles && !PrepareFiles(Files))
		{
			return false;
		}
		if (!IsCanceled() && (!bExplicitSelection || !Files.IsEmpty()))
		{
			bWorkerExecuted = true;
			bResult = Worker->Execute(*this);
		}
	}
	return bResult;
}

void FAmethystGitSourceControlCommand::Abandon()
{
	Cancel();
	bExecuteProcessed.Store(true);
}

void FAmethystGitSourceControlCommand::DoThreadedWork()
{
	Concurrency = EConcurrency::Asynchronous;
	DoWork();
}

void FAmethystGitSourceControlCommand::Cancel()
{
	EQueryState Expected = EQueryState::Running;
	QueryState.CompareExchange(Expected, EQueryState::Cancelled);
}

bool FAmethystGitSourceControlCommand::CanCancel() const
{
	return QueryState.Load() == EQueryState::Running;
}

bool FAmethystGitSourceControlCommand::IsCanceled() const
{
	return QueryState.Load() == EQueryState::Cancelled;
}

ECommandResult::Type FAmethystGitSourceControlCommand::ReturnResults()
{
	if (IsCanceled())
	{
		OperationCompleteDelegate.ExecuteIfBound(Operation, ECommandResult::Cancelled);
		return ECommandResult::Cancelled;
	}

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
	ECommandResult::Type Result = bCommandSuccessful ? ECommandResult::Succeeded : ECommandResult::Failed;
	OperationCompleteDelegate.ExecuteIfBound(Operation, Result);

	return Result;
}
