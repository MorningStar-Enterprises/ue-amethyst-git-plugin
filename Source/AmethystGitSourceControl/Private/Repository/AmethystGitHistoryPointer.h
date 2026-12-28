// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitHistoryPointer.h
//  Scope        : Amethyst Git Source Control
//  Description  : Detects unexpanded Git LFS pointers before opening a historical revision.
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
 * @file AmethystGitHistoryPointer.h
 * @brief Detects unexpanded Git LFS pointers before opening a historical revision.
 */

#pragma once
#include "CoreMinimal.h"
namespace AmethystGitSourceControlUtils
{

/** Git LFS can successfully return its pointer instead of the binary when smudging is skipped. */
inline bool IsHistoryPointer(const TArray<uint8>& Bytes)
{
	static constexpr char Header[] = "version https://git-lfs.github.com/spec/v1";
	if (Bytes.Num() >= 1024 || Bytes.Num() < sizeof(Header) || FMemory::Memcmp(Bytes.GetData(), Header, sizeof(Header) - 1))
	{
		return false;
	}
	const FUTF8ToTCHAR Text(reinterpret_cast<const ANSICHAR*>(Bytes.GetData()), Bytes.Num());
	const FString Pointer(Text.Length(), Text.Get());
	return (Pointer[sizeof(Header) - 1] == '\n' || Pointer[sizeof(Header) - 1] == '\r') &&
		Pointer.Contains(TEXT("\noid sha256:"), ESearchCase::CaseSensitive) && Pointer.Contains(TEXT("\nsize "), ESearchCase::CaseSensitive);
}

} // namespace AmethystGitSourceControlUtils
