// Copyright (c) 2026 MorningStar Enterprises
// Distributed under the MIT License (see LICENSE.txt).

#include "GitRevertLocks.h"

#include "Misc/Paths.h"

bool AmethystGitSourceControlUtils::ParseVerifiedLocks(const FString& Root, const TArray<FString>& Files,
	const TArray<FString>& Rows, TMap<FString, FString>& OutLocks)
{
	OutLocks.Reset();
	if (Root.IsEmpty())
	{
		return false;
	}

	const TSet<FString> Requested(Files);
	TMap<FString, FString> Owned;
	TSet<FString> SeenPaths;
	TSet<FString> SeenIds;
	for (const FString& Row : Rows)
	{
		// The verified listing prefixes our locks with "O " and other users' locks with two spaces.
		const bool bOurs = Row.StartsWith(TEXT("O "), ESearchCase::CaseSensitive);
		FString Path;
		FString Metadata;
		FString Id;
		if ((!bOurs && !Row.StartsWith(TEXT("  ")))
			|| !Row.Mid(2).Split(TEXT("\t"), &Path, &Metadata)
			|| !Metadata.Split(TEXT("\tID:"), nullptr, &Id, ESearchCase::CaseSensitive, ESearchDir::FromEnd)
			|| Path.IsEmpty() || !FPaths::IsRelative(Path) || Id.IsEmpty() || SeenIds.Contains(Id))
		{
			return false;
		}
		// IDs become command-line arguments. Never accept quoting or argument separators.
		for (TCHAR C : Id)
		{
			if (!FChar::IsAlnum(C) && C != '-' && C != '_' && C != '.')
			{
				return false;
			}
		}
		// The official client pads the path column to the longest entry in the listing.
		Path.TrimEndInline();
		if (Path.IsEmpty())
		{
			return false;
		}
		const FString File = FPaths::ConvertRelativePathToFull(Root, Path);
		if (!FPaths::IsUnderDirectory(File, Root) || SeenPaths.Contains(File))
		{
			return false;
		}
		SeenIds.Add(Id);
		SeenPaths.Add(File);
		if (bOurs && Requested.Contains(File))
		{
			Owned.Add(File, Id);
		}
	}
	OutLocks = MoveTemp(Owned);
	return true;
}

bool AmethystGitSourceControlUtils::ReconcileCheckoutLocks(const FString& Root, const TArray<FString>& Rows,
	TArray<FString>& InOutFiles)
{
	TMap<FString, FString> Owned;
	if (InOutFiles.IsEmpty() || !ParseVerifiedLocks(Root, InOutFiles, Rows, Owned))
	{
		InOutFiles.Reset();
		return false;
	}
	return InOutFiles.RemoveAll([&Owned](const FString& File) { return !Owned.Contains(File); }) == 0;
}
