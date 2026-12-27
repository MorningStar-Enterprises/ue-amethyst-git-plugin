// Copyright (c) 2026 MorningStar Enterprises
// Distributed under the MIT License (see LICENSE.txt).

#pragma once

#include "CoreMinimal.h"

namespace AmethystGitSourceControlUtils
{
	/**
	 * Match absolute paths against the authenticated user's locks from
	 * git lfs locks --verify. OutLocks maps absolute paths to opaque lock IDs.
	 * Reject ambiguous or incomplete responses without returning partial results.
	 */
	bool ParseVerifiedLocks(const FString& Root, const TArray<FString>& Files, const TArray<FString>& Rows,
		TMap<FString, FString>& OutLocks);

	/** Keep only authenticated locks in the requested batch. Return true if all were acquired. */
	bool ReconcileCheckoutLocks(const FString& Root, const TArray<FString>& Rows, TArray<FString>& InOutFiles);
}
