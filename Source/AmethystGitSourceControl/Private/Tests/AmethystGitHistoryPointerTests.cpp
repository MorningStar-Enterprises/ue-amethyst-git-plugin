// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitHistoryPointerTests.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Tests history pointer behavior in the editor automation suite.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-27T22:58:33-03:00
//  Modification Date : 2026-12-27T23:08:12-03:00
//  Version           : 1.0.0
//
//  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
//
//  License : MIT (see LICENSE.txt).
// -------------------------------------------------------------------------------------------------------------------------------------------------------------

/**
 * @file AmethystGitHistoryPointerTests.cpp
 * @brief Tests history pointer behavior in the editor automation suite.
 */

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Repository/AmethystGitHistoryPointer.h"

namespace AmethystGitSourceControlUtils
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystGitHistoryPointerTest, "Amethyst.Git.History.Pointer", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystGitHistoryPointerTest::RunTest(const FString& Parameters)
{
	static constexpr char Pointer[] = "version https://git-lfs.github.com/spec/v1\n"
									  "oid sha256:454d377459df3a19f85b2570068ad2698617d4505dbb17c01389f5a5e018ff18\nsize 10\n";
	TArray<uint8> Bytes;
	Bytes.Append(reinterpret_cast<const uint8*>(Pointer), sizeof(Pointer) - 1);
	TestTrue(TEXT("Detect a skipped smudge"), IsHistoryPointer(Bytes));
	Bytes.Insert('\r', sizeof("version https://git-lfs.github.com/spec/v1") - 1);
	TestTrue(TEXT("Recognize a Windows cache entry"), IsHistoryPointer(Bytes));
	Bytes[0] = 0;
	TestFalse(TEXT("Leave binary assets untouched"), IsHistoryPointer(Bytes));
	TestFalse(TEXT("Empty Git blob"), IsHistoryPointer({}));
	return true;
}
} // namespace AmethystGitSourceControlUtils
#endif
