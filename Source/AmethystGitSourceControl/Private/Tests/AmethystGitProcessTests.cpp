// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitProcessTests.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Tests process behavior in the editor automation suite.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-27T22:58:33-03:00
//  Modification Date : 2026-12-29T12:37:15-03:00
//  Version           : 1.0.0
//
//  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
//
//  License : MIT (see LICENSE.txt).
// -------------------------------------------------------------------------------------------------------------------------------------------------------------

/**
 * @file AmethystGitProcessTests.cpp
 * @brief Tests process behavior in the editor automation suite.
 */

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Process/AmethystGitProcessInternal.h"

namespace AmethystGitProcess
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystGitOutputPipeTest, "Amethyst.Git.Process.OutputStreams", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystGitOutputPipeTest::RunTest(const FString& Parameters)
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystGitQueryPolicyTest, "Amethyst.Git.Process.QueryTimeoutPolicy", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystGitQueryPolicyTest::RunTest(const FString& Parameters)
{
	for (const TCHAR* Query : { TEXT("ls-remote"),
								TEXT("locks"),
								TEXT("-c core.quotePath=false diff"),
								TEXT("-c core.quotePath=false --no-optional-locks status"),
								TEXT("-c core.quotePath=false --literal-pathspecs --no-optional-locks status") })
	{
		TestTrue(Query, CanTimeOut(Query));
	}
	for (const TCHAR* Write : { TEXT("add"),
								TEXT("commit"),
								TEXT("checkout"),
								TEXT("push"),
								TEXT("pull"),
								TEXT("fetch"),
								TEXT("rebase"),
								TEXT("reset"),
								TEXT("restore"),
								TEXT("clean"),
								TEXT("config"),
								TEXT("lock"),
								TEXT("unlock"),
								TEXT("lfs unlock"),
								TEXT("cat-file --filters"),
								TEXT("custom locks"),
								TEXT("unknown"),
								TEXT("-c"),
								TEXT("-c core.quotePath=false push"),
								TEXT("lfs locks") })
	{
		TestFalse(Write, CanTimeOut(Write));
	}
	return true;
}
} // namespace AmethystGitProcess
#endif
