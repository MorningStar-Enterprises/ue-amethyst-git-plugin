#include "AmethystGitSourceControlChangelistState.h"

#if ENGINE_MAJOR_VERSION == 5
#define LOCTEXT_NAMESPACE "AmethystGitSourceControl.ChangelistState"

FName FAmethystGitSourceControlChangelistState::GetIconName() const
{
	// Mimic P4V colors, returning the red icon if there are active file(s), the blue if the changelist is empty or all the files are shelved.
	return FName("SourceControl.Changelist");
}

FName FAmethystGitSourceControlChangelistState::GetSmallIconName() const
{
	return GetIconName();
}

FText FAmethystGitSourceControlChangelistState::GetDisplayText() const
{
	return FText::FromString(Changelist.GetName());
}

FText FAmethystGitSourceControlChangelistState::GetDescriptionText() const
{
	return FText::FromString(Description);
}

FText FAmethystGitSourceControlChangelistState::GetDisplayTooltip() const
{
	return LOCTEXT("Tooltip", "Tooltip");
}

const FDateTime& FAmethystGitSourceControlChangelistState::GetTimeStamp() const
{
	return TimeStamp;
}

#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 4
const TArray<FSourceControlStateRef> FAmethystGitSourceControlChangelistState::GetFilesStates() const
#else
const TArray<FSourceControlStateRef>& FAmethystGitSourceControlChangelistState::GetFilesStates() const
#endif
{
	return Files;
}

#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 4
int32 FAmethystGitSourceControlChangelistState::GetFilesStatesNum() const
{
	return Files.Num();
}
#endif

#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 4
const TArray<FSourceControlStateRef> FAmethystGitSourceControlChangelistState::GetShelvedFilesStates() const
#else
const TArray<FSourceControlStateRef>& FAmethystGitSourceControlChangelistState::GetShelvedFilesStates() const
#endif
{
	return ShelvedFiles;
}

#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 4
int32 FAmethystGitSourceControlChangelistState::GetShelvedFilesStatesNum() const
{
	return ShelvedFiles.Num();
}
#endif

FSourceControlChangelistRef FAmethystGitSourceControlChangelistState::GetChangelist() const
{
	FAmethystGitSourceControlChangelistRef ChangelistCopy = MakeShareable( new FAmethystGitSourceControlChangelist(Changelist));
	return StaticCastSharedRef<ISourceControlChangelist>(ChangelistCopy);
}

#undef LOCTEXT_NAMESPACE
#endif
