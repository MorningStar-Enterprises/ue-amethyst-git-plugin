// Copyright (c) 2026 MorningStar Enterprises
// Distributed under the MIT License (see LICENSE.txt).

#pragma once

#include "CoreMinimal.h"

class UPackage;

namespace AmethystGitSourceControlUtils
{
	/** Resolve on the game thread for immediate use only. Resolve again after any operation that can collect packages. */
	TArray<UPackage*> ResolveLivePackages(const TArray<TWeakObjectPtr<UPackage>>& Pending);
}
