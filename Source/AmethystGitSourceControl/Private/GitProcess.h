// Copyright (c) 2026 MorningStar Enterprises
// Distributed under the MIT License (see LICENSE.txt).

#pragma once

#include "CoreMinimal.h"

namespace AmethystGitProcess
{
	/** Capture stdout verbatim and stderr as UTF-8. False means no usable exit code or output. */
	bool Run(const FString& Binary, const FString& Arguments, const FString& Command, int32& OutReturnCode,
		TArray<uint8>& OutBytes, FString& OutErrors, const TCHAR* WorkingDirectory = nullptr);

	/** Decode stdout only after the last chunk so split UTF-8 sequences survive pipe reads. */
	bool RunText(const FString& Binary, const FString& Arguments, const FString& Command, int32& OutReturnCode,
		FString& OutResults, FString& OutErrors, const TCHAR* WorkingDirectory = nullptr);
}
