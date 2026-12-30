// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitStatusTests.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Tests status behavior in the editor automation suite.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-27T22:58:33-03:00
//  Modification Date : 2026-12-29T23:16:33-03:00
//  Version           : 1.0.0
//
//  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
//
//  License : MIT (see LICENSE.txt).
// -------------------------------------------------------------------------------------------------------------------------------------------------------------

/**
 * @file AmethystGitStatusTests.cpp
 * @brief Tests status behavior in the editor automation suite.
 */

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "Repository/AmethystGitRepository.h"
#include "Operations/AmethystGitSourceControlCommand.h"
#include "Operations/AmethystGitSourceControlOperations.h"
#include "Repository/AmethystGitStatus.h"
#include "AmethystGitSourceControlUtils.h"
#include "AmethystGitSourceControlModule.h"
#include "AmethystGitSourceControlState.h"
#include "Provider/AmethystGitSourceControlChangelistState.h"
#include "Misc/Paths.h"
#include "SourceControlOperations.h"

namespace AmethystGitSourceControlUtils
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystGitBatchMovesTest, "Amethyst.Git.Copy.BatchedMoves", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystGitBatchMovesTest::RunTest(const FString& Parameters)
{
	const FString Git = FindGitBinaryPath();
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectIntermediateDir() / TEXT("Git Move Tests") / FGuid::NewGuid().ToString());
	if (Git.IsEmpty() || !IFileManager::Get().MakeDirectory(*Root, true))
	{
		AddError(TEXT("A local Git executable and writable test directory are required."));
		return false;
	}
	ON_SCOPE_EXIT
	{
		IFileManager::Get().DeleteDirectory(*Root, false, true);
	};
	TArray<FString> Rows, Errors;
	if (!RunCommand(TEXT("init"), Git, Root, { TEXT("--quiet") }, {}, Rows, Errors) || !FPaths::DirectoryExists(Root / TEXT(".git")) ||
		!FFileHelper::SaveStringToFile(TEXT("Ignored.uasset\n"), *(Root / TEXT(".gitignore"))))
	{
		AddError(TEXT("Could not initialize the isolated move repository."));
		return false;
	}
	const auto Op = ISourceControlOperation::Create<FAmethystGitStageRename>();
	const auto Worker = MakeShared<FAmethystGitCopyWorker, ESPMode::ThreadSafe>();
	FAmethystGitSourceControlCommand Command(Op, Worker);
	Command.PathToRepositoryRoot = Root;
	Command.PathToGitBinary = Git;
	// Leave one slot in the first batch. The final move needs two paths.
	const int32 Limit = AmethystGitSourceControlConstants::MaxFilesPerBatch;
	for (int32 Index = 0; Index < Limit; ++Index)
	{
		const FString Source = Root / FString::Printf(TEXT("Old%d.uasset"), Index);
		const FString Destination = Root / FString::Printf(TEXT("New%d.uasset"), Index);
		if (!FFileHelper::SaveStringToFile(TEXT("asset"), *Destination) || !FFileHelper::SaveStringToFile(TEXT("source"), *Source))
			return false;
		Op->Moves.Add(FAmethystGitRename{ Source, Destination, Index == Limit - 1 });
	}
	const auto Pair = Op->Moves.Last();
	const FString Ignored = Root / TEXT("Ignored.uasset");
	if (!FFileHelper::SaveStringToFile(TEXT("ignored"), *Ignored))
		return false;
	Op->Moves.Add(FAmethystGitRename{ Op->Moves[0].Source, Ignored, true });
	TestTrue(TEXT("Stage eligible moves"), Worker->Execute(Command));
	TestEqual(TEXT("Only verified redirectors are staged"), Worker->States.Num(), Limit + 1);
	TestFalse(TEXT("Do not stage an ignored destination"), Worker->States.Contains(Ignored));
	TestFalse(TEXT("Preserve unrelated source edits"), Worker->States.Contains(Op->Moves[0].Source));
	TestTrue(
		TEXT("Saved redirector is modified"),
		Worker->States.Contains(Pair.Source) && Worker->States.FindChecked(Pair.Source).FileState == EFileState::Modified);
	TestTrue(
		TEXT("Saved destination is added"),
		Worker->States.Contains(Pair.Destination) && Worker->States.FindChecked(Pair.Destination).FileState == EFileState::Added);
	Rows.Reset();
	TestTrue(TEXT("Read staged paths"), RunCommand(TEXT("ls-files"), Git, Root, {}, {}, Rows, Errors));
	TestEqual(TEXT("Index matches the published paths"), Rows.Num(), Limit + 1);
	Op->Moves = { { Root / TEXT("../Other/External.uasset"), Op->Moves[0].Source, false } };
	TestFalse(TEXT("Reject a source outside this repository"), Worker->Execute(Command));
	TestFalse(TEXT("Report invalid moves"), Command.ResultInfo.ErrorMessages.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystGitIgnoredStatusTest, "Amethyst.Git.Status.IgnoredAssets", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystGitIgnoredStatusTest::RunTest(const FString& Parameters)
{
	const FString Git = FindGitBinaryPath();
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectIntermediateDir() / TEXT("Git Ignore Tests") / FGuid::NewGuid().ToString());
	const FString Folder = Root / TEXT("Content/Developers/Fixture");
	if (Git.IsEmpty() || !IFileManager::Get().MakeDirectory(*Folder, true))
	{
		AddError(TEXT("A local Git executable and writable test directory are required."));
		return false;
	}
	ON_SCOPE_EXIT
	{
		IFileManager::Get().DeleteDirectory(*Root, false, true);
	};
	const FString File = Folder / TEXT("Local Asset.uasset");
	const FString Tracked = Folder / TEXT("Tracked.uasset");
	const FString Allowed = Folder / TEXT("Allowed.umap");
	const FString Rules = Root / TEXT(".gitignore");
	TArray<FString> Rows, Errors;
	if (!RunCommand(TEXT("init"), Git, Root, { TEXT("--quiet") }, {}, Rows, Errors) || !FPaths::DirectoryExists(Root / TEXT(".git")) ||
		!FFileHelper::SaveStringToFile(TEXT("tracked"), *Tracked) || !RunCommand(TEXT("add"), Git, Root, { TEXT("--") }, { Tracked }, Rows, Errors) ||
		!FFileHelper::SaveStringToFile(TEXT("local"), *File) ||
		!FFileHelper::SaveStringToFile(TEXT("Content/Developers/**\n!Content/Developers/Fixture/\n!Content/Developers/Fixture/Allowed.umap\n"), *Rules))
	{
		AddError(TEXT("Could not initialize the isolated ignore repository."));
		return false;
	}
	TArray<FString> Selection{ File, Tracked, Allowed };
	FString Owner;
	TestTrue(TEXT("Prepare mixed selection"), PrepareRepositoryFiles(Selection, Git, Root, false, Owner, Errors));
	TestTrue(TEXT("Keep tracked assets and negated exceptions"), Selection == TArray<FString>{ Tracked, Allowed });
	TMap<FString, FAmethystGitSourceControlState> States;
	if (!TestTrue(TEXT("Refresh ignored selection"), RunUpdateStatus(Git, Root, true, { File }, Errors, States, false)) ||
		!TestTrue(TEXT("Return explicit state"), States.Contains(File)))
	{
		return false;
	}
	const auto& State = States.FindChecked(File);
	TestTrue(TEXT("Ignored assets are known"), State.IsIgnored() && !State.IsUnknown() && !State.IsSourceControlled());
	TestFalse(TEXT("No revision control actions"), State.CanAdd() || State.CanCheckout() || State.CanDelete() || State.CanCheckIn() || State.CanRevert());
	TestTrue(TEXT("Remove ignore rule"), IFileManager::Get().Delete(*Rules));
	Selection = { File };
	TestTrue(TEXT("Re-enable asset after removing rule"), PrepareRepositoryFiles(Selection, Git, Root, false, Owner, Errors) && Selection.Contains(File));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystGitRenameSourcesTest, "Amethyst.Git.Status.RenameSources", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystGitRenameSourcesTest::RunTest(const FString& Parameters)
{
	const FString Git = FindGitBinaryPath();
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectIntermediateDir() / TEXT("GitRenameTests") / FGuid::NewGuid().ToString());
	if (Git.IsEmpty() || !IFileManager::Get().MakeDirectory(*Root, true))
	{
		AddError(TEXT("A local Git executable and writable test directory are required."));
		return false;
	}
	ON_SCOPE_EXIT
	{
		IFileManager::Get().DeleteDirectory(*Root, false, true);
	};
	const FString Staged = Root / TEXT("Staged asset.uasset");
	const FString NewFile = Root / TEXT("New.uasset");
	const FString Ignored = Root / TEXT("Ignored.uasset");
	const TArray<FString> Files{ Staged, NewFile, Ignored };
	TArray<FString> Rows, Errors;
	if (!RunCommand(TEXT("init"), Git, Root, { TEXT("--quiet") }, {}, Rows, Errors) || !FPaths::DirectoryExists(Root / TEXT(".git")) ||
		!FFileHelper::SaveStringToFile(TEXT("Ignored.uasset\n"), *(Root / TEXT(".gitignore"))))
	{
		AddError(TEXT("Could not initialize the isolated rename repository."));
		return false;
	}
	for (const FString& File : Files)
	{
		if (!FFileHelper::SaveStringToFile(TEXT("asset"), *File))
		{
			AddError(TEXT("Could not create the test asset."));
			return false;
		}
	}
	if (!RunCommand(TEXT("add"), Git, Root, { TEXT("--") }, { Staged }, Rows, Errors))
	{
		AddError(FString::Join(Errors, TEXT("\n")));
		return false;
	}
	for (bool bAutoAdd : { false, true })
	{
		const TSet<FString> Sources = GetRenameSources(Git, Root, Files, bAutoAdd);
		TestTrue(TEXT("Preserve staged additions before the first commit"), Sources.Contains(Staged));
		TestEqual(TEXT("Untracked assets follow Auto Add"), Sources.Contains(NewFile), bAutoAdd);
		TestFalse(TEXT("Ignored sources stay out of the index"), Sources.Contains(Ignored));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystGitTargetedStatusTest, "Amethyst.Git.Status.TargetedChangelists", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystGitTargetedStatusTest::RunTest(const FString& Parameters)
{
	FAmethystGitSourceControlProvider Provider;
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	const FString File = Root / TEXT("Content/A.uasset");
	const auto Staged = Provider.GetStateInternal(FAmethystGitSourceControlChangelist::StagedChangelist);
	const auto Working = Provider.GetStateInternal(FAmethystGitSourceControlChangelist::WorkingChangelist);
	PublishStatusRows(Provider, Root, { TEXT("M  Content/A.uasset"), TEXT("A  Content/B.uasset") });
	PublishStatusRows(Provider, Root, { TEXT(" M Content/A.uasset") }, { File });
	TestEqual(TEXT("Preserve other staged files"), Staged->Files.Num(), 1);
	TestEqual(TEXT("Move the edited file to working"), Working->Files.Num(), 1);
	PublishStatusRows(Provider, Root, {}, { File });
	TestTrue(TEXT("Clean file removed"), Working->Files.IsEmpty());
	TestTrue(TEXT("Old membership cleared"), Provider.GetStateInternal(File)->Changelist.GetName().IsEmpty());
	TestEqual(TEXT("Unrelated entry remains staged"), Staged->Files.Num(), 1);
	Provider.Close();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystRedirectorStatusTest, "Amethyst.Git.Status.RedirectorDeletion", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystRedirectorStatusTest::RunTest(const FString& Parameters)
{
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());
	const FString Old = Root / TEXT("Game/Content/Original.uasset");
	const FString New = Root / TEXT("Game/Content/Renamed.uasset");
	const FString DeletedRow = TEXT("D  Game/Content/Original.uasset");
	const FString AddedRow = TEXT("A  Game/Content/Renamed.uasset");
	TMap<FString, FString> Rows;
	Rows.Add(Old, DeletedRow);
	Rows.Add(New, AddedRow);
	// Only the destination remains in ls-files after redirector cleanup.
	TMap<FString, FAmethystGitSourceControlState> States;
	ParseStatusResults(FString(), Root, false, { New }, Rows, States);
	TestTrue(TEXT("The missing source is eligible for submission"), States.Contains(Old) && States[Old].IsDeleted() && States[Old].CanCheckIn());
	TestTrue(TEXT("The destination is eligible for submission"), States.Contains(New) && States[New].IsAdded() && States[New].CanCheckIn());
	FAmethystGitSourceControlProvider Provider;
	const auto Staged = Provider.GetStateInternal(FAmethystGitSourceControlChangelist::StagedChangelist);
	PublishStatusRows(Provider, Root, { DeletedRow, AddedRow });
	TestEqual(TEXT("Both paths are staged"), Staged->Files.Num(), 2);
	PublishStatusRows(Provider, Root, {});
	TestTrue(TEXT("Refresh clears the deleted path"), Provider.GetStateInternal(Old)->Changelist.GetName().IsEmpty());
	TestTrue(TEXT("Refresh clears the new path"), Provider.GetStateInternal(New)->Changelist.GetName().IsEmpty());
	Provider.Close();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystMixedStatusTest, "Amethyst.Git.Status.MixedChanges", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystMixedStatusTest::RunTest(const FString& Parameters)
{
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	const FString File = Root / TEXT("Content/Mixed.uasset");
	for (const TCHAR* Row : { TEXT("MM Content/Mixed.uasset"), TEXT("AM Content/Mixed.uasset"), TEXT("MD Content/Mixed.uasset") })
	{
		TMap<FString, FString> Rows;
		Rows.Add(File, Row);
		TMap<FString, FAmethystGitSourceControlState> States;
		ParseStatusResults(FString(), Root, false, { File }, Rows, States);
		const auto* State = States.Find(File);
		TestTrue(Row, State && State->IsModified() && State->State.TreeState == ETreeState::Staged);
	}
	return true;
}
} // namespace AmethystGitSourceControlUtils

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystExternalStatusTest, "Amethyst.Git.Status.ExternalPaths", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystExternalStatusTest::RunTest(const FString& Parameters)
{
	FAmethystGitSourceControlProvider Provider;
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Repository"));
	Provider.PathToRepositoryRoot = Root;
	Provider.bGitRepositoryFound = true;
	const TArray<FString> External{ TEXT("/Temp/"), TEXT("/Memory/Transient"), Root + TEXT("-Other/Content/"), Root / TEXT("../Engine/Asset.uasset") };
	const TArray<FString> Mixed{ External[0], Root / TEXT("Content/Temp/A.uasset"), External[1], Root / TEXT("Content/Memory/B.uasset"), External[2],
								 External[3] };
	TArray<FSourceControlStateRef> States;
	ISourceControlProvider& SourceControl = Provider;
	TestTrue(TEXT("Mixed lookup succeeds"), SourceControl.GetState(Mixed, States, EStateCacheUsage::Use) == ECommandResult::Succeeded);
	TestEqual(TEXT("Preserve input count"), States.Num(), Mixed.Num());
	for (int32 Index = 0; Index < States.Num() && Index < Mixed.Num(); ++Index)
	{
		TestEqual(TEXT("Preserve order"), States[Index]->GetFilename(), Mixed[Index]);
	}
	TestEqual(TEXT("Only local assets are cached"), Provider.StateCache.Num(), 2);
	TestTrue(TEXT("Real Temp folder retained"), Provider.StateCache.Contains(Mixed[1]));
	TestTrue(TEXT("Real Memory folder retained"), Provider.StateCache.Contains(Mixed[3]));
	int32 Calls = 0;
	const auto Op = ISourceControlOperation::Create<FUpdateStatus>();
	const auto Done = FSourceControlOperationComplete::CreateLambda(
		[&](const FSourceControlOperationRef&, ECommandResult::Type Result)
		{
			++Calls;
			TestTrue(TEXT("Skipped refresh completes successfully"), Result == ECommandResult::Succeeded);
		});
	TestTrue(TEXT("External selection is a no-op"), SourceControl.Execute(Op, External, EConcurrency::Asynchronous, Done) == ECommandResult::Succeeded);
	TestEqual(TEXT("Single completion"), Calls, 1);
	TestTrue(TEXT("No status errors"), Op->GetResultInfo().ErrorMessages.IsEmpty());
	Provider.Close();
	return true;
}
#endif
