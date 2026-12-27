// Copyright (c) 2026 MorningStar Enterprises
// Distributed under the MIT License (see LICENSE.txt).

#pragma once

#include "CoreMinimal.h"

namespace AmethystGitSourceControlUtils
{
	/**
	 * Append changed paths missing from the status list and return only paths outside the
	 * caller's reload selection. RequestedFiles and OutStatusFiles may be the same array.
	 * ChangedFiles contains absolute paths from the repository diff. An empty selection
	 * means the plugin owns the entire pull.
	 */
	TArray<FString> CollectPullFiles(const TArray<FString>& RequestedFiles, const TArray<FString>& ChangedFiles,
		TArray<FString>& OutStatusFiles);
}
