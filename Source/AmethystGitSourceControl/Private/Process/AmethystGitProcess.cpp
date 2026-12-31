// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitProcess.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Runs Git commands and captures standard output separately from diagnostics.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-27T04:24:44-03:00
//  Modification Date : 2026-12-30T04:46:59-03:00
//  Version           : 1.0.0
//
//  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
//
//  License : MIT (see LICENSE.txt).
// -------------------------------------------------------------------------------------------------------------------------------------------------------------

// Copyright (c) 2026 MorningStar Enterprises
// Distributed under the MIT License (see LICENSE.txt).

/**
 * @file AmethystGitProcess.cpp
 * @brief Runs Git commands and captures standard output separately from diagnostics.
 */

/**
 * @file AmethystGitProcess.cpp
 * @brief Runs Git processes and captures command results.
 */

#include "Process/AmethystGitProcess.h"
#include "Process/AmethystGitProcessInternal.h"
#include "Operations/AmethystGitSourceControlCommand.h"

#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "ISourceControlModule.h"
#include "Misc/ScopeExit.h"


namespace AmethystGitProcess
{
static TAutoConsoleVariable<float> SlowSeconds(
	TEXT("Amethyst.Git.SlowCommandSeconds"), 10.f, TEXT("Warn once when a Git command exceeds this many seconds. Zero disables warnings."));
static TAutoConsoleVariable<float> TimeoutSeconds(
	TEXT("Amethyst.Git.QueryTimeoutSeconds"), 120.f, TEXT("Time limit in seconds for known read-only Git queries. Zero disables the limit."));

/** Match entire command identifiers. Never infer safety from a substring of the command line. */
bool CanTimeOut(const FString& Command)
{
	static const TCHAR* const Queries[] = { TEXT("version"),
											TEXT("ls-remote"),
											TEXT("ls-tree"),
											TEXT("rev-parse"),
											TEXT("check-attr"),
											TEXT("locks"),
											TEXT("-c core.quotePath=false check-ignore"),
											TEXT("-c core.quotePath=false --literal-pathspecs ls-files"),
											TEXT("-c core.quotePath=false ls-files"),
											TEXT("-c core.quotePath=false --no-optional-locks status"),
											TEXT("-c core.quotePath=false --literal-pathspecs --no-optional-locks status"),
											TEXT("-c core.quotePath=false log"),
											TEXT("-c core.quotePath=false diff") };
	for (const TCHAR* Query : Queries)
	{
		if (Command.Equals(Query, ESearchCase::CaseSensitive))
		{
			return true;
		}
	}
	return false;
}

FString Decode(TArray<uint8>& Bytes)
{
	Bytes.Add(0);
	return FString(UTF8_TO_TCHAR(reinterpret_cast<const char*>(Bytes.GetData())));
}

bool Run(
	const FString& Binary,
	const FString& Arguments,
	const FString& Command,
	int32& OutReturnCode,
	TArray<uint8>& OutBytes,
	FString& OutErrors,
	const TCHAR* WorkingDirectory)
{
	OutReturnCode = -1;
	OutBytes.Reset();
	OutErrors.Reset();
	if (FAmethystGitSourceControlCommand::IsQueryCanceled())
	{
		return false;
	}
	FOutputPipe Output, Errors;
	if (!Output.Open() || !Errors.Open())
	{
		OutErrors = TEXT("Could not create Git output pipes.");
		return false;
	}

	const double Start = FPlatformTime::Seconds();
	uint32 Pid = 0;
	// On Unix a non-detached handle can block CloseProc while a timed-out child handles SIGTERM.
	const bool bDetached = PLATFORM_UNIX != 0;
	FProcHandle Process =
		FPlatformProcess::CreateProc(*Binary, *Arguments, bDetached, true, true, &Pid, 0, WorkingDirectory, Output.Write, nullptr, Errors.Write);
	if (!Process.IsValid())
	{
		OutErrors = TEXT("Could not launch Git process.");
		return false;
	}
	ON_SCOPE_EXIT
	{
		FPlatformProcess::CloseProc(Process);
	};

	const double Warning = SlowSeconds.GetValueOnAnyThread();
	const bool bQuery = CanTimeOut(Command);
	const double Timeout = bQuery ? TimeoutSeconds.GetValueOnAnyThread() : 0.0;
	const TCHAR* Thread = IsInGameThread() ? TEXT("game") : TEXT("worker");
	// Do not log arguments, URLs or arbitrary console input.
	FString Label = TEXT("command");
	if (bQuery)
	{
		Label = Command;
	}
	else
	{
		for (const TCHAR* Name : { TEXT("add"),
								   TEXT("commit"),
								   TEXT("push"),
								   TEXT("pull"),
								   TEXT("fetch"),
								   TEXT("lock"),
								   TEXT("unlock"),
								   TEXT("checkout"),
								   TEXT("rebase"),
								   TEXT("reset"),
								   TEXT("cat-file --filters") })
		{
			if (Command == Name)
			{
				Label = Name;
				break;
			}
		}
	}
	bool bWarned = false;
	TArray<uint8> Buffer, Diagnostics;
	for (;;)
	{
		const bool bRunning = FPlatformProcess::IsProcRunning(Process);
		const bool bOutput = Output.Drain(Buffer, OutBytes);
		const bool bErrors = Errors.Drain(Buffer, Diagnostics);
		const double Elapsed = FPlatformTime::Seconds() - Start;
		if (!bRunning && !bOutput && !bErrors)
		{
			break;
		}
		// Only the owning worker may terminate its allowlisted read-only child.
		if (bQuery && FAmethystGitSourceControlCommand::IsQueryCanceled())
		{
			if (bRunning)
			{
				FPlatformProcess::TerminateProc(Process, true);
			}
			OutBytes.Reset();
			return false;
		}
		if (Timeout > 0 && Elapsed >= Timeout && bRunning)
		{
			FPlatformProcess::TerminateProc(Process, true);
			OutBytes.Reset();
			OutErrors = FString::Printf(TEXT("Git %s timed out after %.2f s (pid=%u, thread=%s)."), *Label, Elapsed, Pid, Thread);
			UE_LOG(LogSourceControl, Warning, TEXT("%s"), *OutErrors);
			return false;
		}
		if (!bWarned && Warning > 0 && Elapsed >= Warning)
		{
			bWarned = true;
			UE_LOG(LogSourceControl, Warning, TEXT("Git %s still running after %.2f s (pid=%u, thread=%s)."), *Label, Elapsed, Pid, Thread);
		}
		if (!bOutput && !bErrors)
		{
			FPlatformProcess::Sleep(0.001f);
		}
	}

	if (!FPlatformProcess::GetProcReturnCode(Process, &OutReturnCode))
	{
		OutBytes.Reset();
		OutErrors = TEXT("Could not retrieve Git exit code.");
		return false;
	}
	OutErrors = Decode(Diagnostics);
	UE_LOG(
		LogSourceControl,
		Verbose,
		TEXT("Git %s finished in %.3f s (pid=%u, thread=%s, exit=%d)."),
		*Label,
		FPlatformTime::Seconds() - Start,
		Pid,
		Thread,
		OutReturnCode);
	return true;
}

bool RunText(
	const FString& Binary,
	const FString& Arguments,
	const FString& Command,
	int32& OutReturnCode,
	FString& OutResults,
	FString& OutErrors,
	const TCHAR* WorkingDirectory)
{
	TArray<uint8> Bytes;
	const bool bCompleted = Run(Binary, Arguments, Command, OutReturnCode, Bytes, OutErrors, WorkingDirectory);
	OutResults = Decode(Bytes);
	return bCompleted;
}

} // namespace AmethystGitProcess
