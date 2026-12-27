// Copyright (c) 2026 MorningStar Enterprises
// Distributed under the MIT License (see LICENSE.txt).

#pragma once

#include "CoreMinimal.h"

namespace AmethystGitSourceControlUtils
{
	/** Index entries for one path. Object IDs refer to blobs, not commits. */
	struct FGitConflictStages
	{
		FString Filename;
		FString BaseId;
		FString OursId;
		FString TheirsId;
	};

	/**
	 * Parse the three stages of git ls-files --unmerged in any order.
	 * Returns false and clears OutStages for malformed, mixed or incomplete records.
	 * The caller retains the unmerged state even when a three-way merge is unavailable.
	 */
	bool ParseConflictStages(const TArray<FString>& Records, FGitConflictStages& OutStages);
	/** Split the last # delimiter and require a full SHA-1 or SHA-256 object ID. */
	bool SplitConflictRequest(const FString& Request, FString& OutFile, FString& OutId);

	/** Read only the requested path's current unmerged stages, without updating the provider cache. */
	bool ReadConflictStages(const FString& Git, const FString& Root, const FString& File, FGitConflictStages& OutStages);

	/** Extract filtered binary content without mixing Git diagnostics into the payload. */
	bool ReadRevisionBytes(const FString& Git, const FString& Root, const FString& Object, const FString& FilterPath, TArray<uint8>& OutBytes);
}
