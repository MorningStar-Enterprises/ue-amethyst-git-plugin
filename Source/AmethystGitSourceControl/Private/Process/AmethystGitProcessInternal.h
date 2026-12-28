// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitProcessInternal.h
//  Scope        : Amethyst Git Source Control
//  Description  : Defines pipe ownership, text decoding and the read-only timeout policy.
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
 * @file AmethystGitProcessInternal.h
 * @brief Defines pipe ownership, text decoding and the read-only timeout policy.
 */

#pragma once
#include "CoreMinimal.h"
#include "HAL/PlatformProcess.h"
namespace AmethystGitProcess
{
/**
 * @brief Allow timeouts only for explicitly recognized read-only commands.
 *
 * @param[in] Command Full identifier, including Git configuration switches such as -c core.quotePath=false.
 * @return False for mutations and unknown identifiers.
 */
bool CanTimeOut(const FString& Command);
FString Decode(TArray<uint8>& Bytes);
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

} // namespace AmethystGitProcess
