// Copyright (c) 2026 MorningStar Enterprises
// Distributed under the MIT License (see LICENSE.txt).

#include "GitProcess.h"
#include "AmethystGitSourceControlCommand.h"

#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "ISourceControlModule.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

namespace AmethystGitProcess
{
static TAutoConsoleVariable<float> SlowSeconds(TEXT("Amethyst.Git.SlowCommandSeconds"), 10.f,
	TEXT("Warn once when a Git command exceeds this many seconds. Zero disables warnings."));
static TAutoConsoleVariable<float> TimeoutSeconds(TEXT("Amethyst.Git.QueryTimeoutSeconds"), 120.f,
	TEXT("Time limit in seconds for known read-only Git queries. Zero disables the limit."));

/** Match entire command identifiers. Never infer safety from a substring of the command line. */
static bool CanTimeOut(const FString& Command)
{
	static const TCHAR* const Queries[] = {
		TEXT("version"), TEXT("ls-remote"), TEXT("ls-tree"), TEXT("rev-parse"), TEXT("check-attr"),
		TEXT("locks"), TEXT("lfs locks"), TEXT("-c core.quotePath=false check-ignore"),
		TEXT("-c core.quotePath=false --literal-pathspecs ls-files"), TEXT("-c core.quotePath=false ls-files"),
		TEXT("-c core.quotePath=false --no-optional-locks status"), TEXT("-c core.quotePath=false log"),
		TEXT("-c core.quotePath=false diff")
	};
	for (const TCHAR* Query : Queries)
	{
		if (Command.Equals(Query, ESearchCase::CaseSensitive))
		{
			return true;
		}
	}
	return false;
}

static FString Decode(TArray<uint8>& Bytes)
{
	Bytes.Add(0);
	return FString(UTF8_TO_TCHAR(reinterpret_cast<const char*>(Bytes.GetData())));
}

struct FOutputPipe
{
	void* Read = nullptr;
	void* Write = nullptr;

	~FOutputPipe() { FPlatformProcess::ClosePipe(Read, Write); }

	bool Open() { return FPlatformProcess::CreatePipe(Read, Write); }

	bool Drain(TArray<uint8>& Buffer, TArray<uint8>& Destination)
	{
		Buffer.Reset();
		if (!FPlatformProcess::ReadPipeToArray(Read, Buffer) || Buffer.IsEmpty())
		{
			return false;
		}
		Destination.Append(Buffer);
		return true;
	}
};

bool Run(const FString& Binary, const FString& Arguments, const FString& Command, int32& OutReturnCode,
	TArray<uint8>& OutBytes, FString& OutErrors, const TCHAR* WorkingDirectory)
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
	FProcHandle Process = FPlatformProcess::CreateProc(*Binary, *Arguments, bDetached, true, true, &Pid, 0,
		WorkingDirectory, Output.Write, nullptr, Errors.Write);
	if (!Process.IsValid())
	{
		OutErrors = TEXT("Could not launch Git process.");
		return false;
	}
	ON_SCOPE_EXIT { FPlatformProcess::CloseProc(Process); };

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
		for (const TCHAR* Name : { TEXT("add"), TEXT("commit"), TEXT("push"), TEXT("pull"), TEXT("fetch"),
			TEXT("lock"), TEXT("unlock"), TEXT("checkout"), TEXT("rebase"), TEXT("reset"), TEXT("cat-file --filters") })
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
	UE_LOG(LogSourceControl, Verbose, TEXT("Git %s finished in %.3f s (pid=%u, thread=%s, exit=%d)."),
		*Label, FPlatformTime::Seconds() - Start, Pid, Thread, OutReturnCode);
	return true;
}

bool RunText(const FString& Binary, const FString& Arguments, const FString& Command, int32& OutReturnCode,
	FString& OutResults, FString& OutErrors, const TCHAR* WorkingDirectory)
{
	TArray<uint8> Bytes;
	const bool bCompleted = Run(Binary, Arguments, Command, OutReturnCode, Bytes, OutErrors, WorkingDirectory);
	OutResults = Decode(Bytes);
	return bCompleted;
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGitOutputPipeTest, "Amethyst.Git.Process.OutputStreams",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGitOutputPipeTest::RunTest(const FString& Parameters)
{
	FOutputPipe Output, Errors;
	if (!TestTrue(TEXT("Create separate pipes"), Output.Open() && Errors.Open()))
	{
		return false;
	}

	const TArray<uint8> Binary = { 'D', 0, 0xff, '\n' };
	const uint8 Message[] = { 'a', 0xc3, 0xa7, 'o' };
	TArray<uint8> Buffer, Bytes, Diagnostics;
	TestTrue(TEXT("Write binary"), FPlatformProcess::WritePipe(Output.Write, Binary.GetData(), Binary.Num()));
	TestTrue(TEXT("Write UTF-8 prefix"), FPlatformProcess::WritePipe(Errors.Write, Message, 2));
	TestTrue(TEXT("Read diagnostics"), Errors.Drain(Buffer, Diagnostics));
	TestTrue(TEXT("Read revision"), Output.Drain(Buffer, Bytes));
	TestTrue(TEXT("Write UTF-8 suffix"), FPlatformProcess::WritePipe(Errors.Write, Message + 2, 2));
	TestTrue(TEXT("Read remaining diagnostics"), Errors.Drain(Buffer, Diagnostics));
	TestFalse(TEXT("No stale bytes"), Output.Drain(Buffer, Bytes));
	TestTrue(TEXT("Preserve binary content"), Bytes == Binary);
	TestEqual(TEXT("Decode split character"), Decode(Diagnostics), FString(TEXT("a\u00e7o")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGitQueryPolicyTest, "Amethyst.Git.Process.QueryTimeoutPolicy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGitQueryPolicyTest::RunTest(const FString& Parameters)
{
	for (const TCHAR* Query : { TEXT("ls-remote"), TEXT("locks"), TEXT("lfs locks"), TEXT("-c core.quotePath=false --no-optional-locks status") })
	{
		TestTrue(Query, CanTimeOut(Query));
	}
	for (const TCHAR* Write : { TEXT("add"), TEXT("commit"), TEXT("checkout"), TEXT("push"), TEXT("pull"), TEXT("fetch"),
		TEXT("rebase"), TEXT("reset"), TEXT("restore"), TEXT("clean"), TEXT("config"), TEXT("lock"), TEXT("unlock"),
		TEXT("lfs unlock"), TEXT("cat-file --filters"), TEXT("custom locks"), TEXT("unknown") })
	{
		TestFalse(Write, CanTimeOut(Write));
	}
	return true;
}
#endif
} // namespace AmethystGitProcess
