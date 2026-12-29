// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitLockedFilesCacheTests.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Tests locked files cache behavior in the editor automation suite.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-26T02:57:57-03:00
//  Modification Date : 2026-12-28T22:21:34-03:00
//  Version           : 1.0.0
//
//  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
//
//  License : MIT (see LICENSE.txt).
// -------------------------------------------------------------------------------------------------------------------------------------------------------------

// Copyright (c) 2026 MorningStar Enterprises
// Distributed under the MIT License (see LICENSE.txt).

/**
 * @file AmethystGitLockedFilesCacheTests.cpp
 * @brief Tests locked files cache behavior in the editor automation suite.
 */

#include "Lfs/AmethystGitLockedFilesCache.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Async/Async.h"
#include "HAL/Event.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystLockPermissionTest, "Amethyst.Git.LockCache.WriteAccess", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystLockPermissionTest::RunTest(const FString& Parameters)
{
	const FString Root = TEXT("/Project");
	const FString File = Root / TEXT("Content/Map.umap");
	const FString Owner = TEXT("Owner");
	int32 Writes = 0;
	FAmethystGitLockedFilesCache Cache(
		[&Writes](const FString&, const FString&, bool bLocked)
		{
			Writes += bLocked ? 1 : 0;
		});
	FAmethystGitLockedFilesCache::FLocks Locks;
	Locks.Add(File, Owner);
	Cache.Publish(Root, Cache.BeginRefresh(Root), FDateTime(1), Locks);
	Cache.RestoreOwnedWriteAccess(Root, File, Owner);
	TestEqual(TEXT("Unchanged ownership permits repair"), Writes, 2);
	Cache.RestoreOwnedWriteAccess(Root, File, TEXT("Other"));
	Cache.RestoreOwnedWriteAccess(TEXT("/Other"), File, Owner);
	TestEqual(TEXT("Owner and repository must match"), Writes, 2);
	const uint64 Request = Cache.BeginRefresh(Root);
	Cache.RestoreOwnedWriteAccess(Root, File, Owner);
	Locks.Reset();
	TestTrue(TEXT("Permission repair does not invalidate a pending refresh"), Cache.Publish(Root, Request, FDateTime(2), Locks));
	Cache.RestoreOwnedWriteAccess(Root, File, Owner);
	TestEqual(TEXT("Late verification cannot restore an unlocked file"), Writes, 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystLockOrderingTest, "Amethyst.Git.LockCache.Ordering", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystLockOrderingTest::RunTest(const FString& Parameters)
{
	const FString Root = TEXT("/Project");
	const FString Sub = TEXT("/Project/Plugins/Child");
	const FString File = TEXT("Content/Map.umap");
	const FString User = TEXT("Owner");
	TArray<bool> Events;
	FAmethystGitLockedFilesCache* Target = nullptr;
	FAmethystGitLockedFilesCache Cache(
		[&](const FString&, const FString&, bool bLocked)
		{
			Events.Add(bLocked);
			// A callback can publish another change without a deadlock or nested notification.
			if (Events.Num() == 1)
			{
				Target->RemoveLockedFile(Root, File);
				TestEqual(TEXT("Nested event waits for its turn"), Events.Num(), 1);
			}
		});

	Target = &Cache;
	const uint64 Old = Cache.BeginRefresh(Root);
	Cache.AddLockedFile(Root, File, User);
	TestTrue(TEXT("Permissions follow commit order"), Events.Num() == 2 && Events[0] && !Events[1]);
	FAmethystGitLockedFilesCache::FLocks Locks;
	Locks.Add(File, User);
	TestFalse(TEXT("Delayed refresh cannot undo unlock"), Cache.Publish(Root, Old, FDateTime(1), Locks));
	TestTrue(TEXT("Rejected request receives current state"), Locks.IsEmpty());

	const uint64 BeforeCheckout = Cache.BeginRefresh(Sub);
	Cache.AddLockedFile(Sub, File, User);
	TestTrue(TEXT("Managed unlock for this owner"), Cache.HasOwner(Sub, File, User));
	TestFalse(TEXT("Other owner keeps native permissions"), Cache.HasOwner(Sub, File, TEXT("Other")));
	TestFalse(TEXT("Other repository keeps native permissions"), Cache.HasOwner(Root, File, User));
	TestFalse(TEXT("Delayed refresh cannot undo checkout"), Cache.Publish(Sub, BeforeCheckout, FDateTime(2), Locks));
	TestEqual(TEXT("Checkout remains visible"), Locks.FindRef(File), User);

	const uint64 First = Cache.BeginRefresh(Root);
	const uint64 Second = Cache.BeginRefresh(Root);
	Locks.Add(File, User);
	Cache.Publish(Root, Second, FDateTime(3), Locks);
	Locks.Reset();
	TestFalse(TEXT("Older response rejected"), Cache.Publish(Root, First, FDateTime(2), Locks));
	TestEqual(TEXT("Newer lock retained"), Locks.FindRef(File), User);
	Cache.RemoveLockedFile(Sub, File);
	FDateTime Updated;
	Cache.Read(Root, Locks, Updated);
	TestEqual(TEXT("Parent unchanged by child unlock"), Locks.FindRef(File), User);
	TestEqual(TEXT("Timestamp matches winning result"), Updated.GetTicks(), int64(3));
	Cache.Read(Sub, Locks, Updated);
	TestTrue(TEXT("Child unlocked"), Locks.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAmethystLockConcurrencyTest, "Amethyst.Git.LockCache.ConcurrentAccess", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystLockConcurrencyTest::RunTest(const FString& Parameters)
{
	FAmethystGitLockedFilesCache Cache([](const FString&, const FString&, bool) {});
	const FString Root = TEXT("/Project");
	FEvent* Start = FPlatformProcess::GetSynchEventFromPool(true);
	TArray<TFuture<bool>> Workers;
	for (int32 Worker = 0; Worker < 6; ++Worker)
	{
		Workers.Add(Async(
			EAsyncExecution::Thread,
			[&, Worker]()
			{
				Start->Wait();
				for (int32 Index = 1; Index <= 1000; ++Index)
				{
					FAmethystGitLockedFilesCache::FLocks Locks;
					if (Worker < 2)
					{
						const uint64 Request = Cache.BeginRefresh(Root);
						Locks.Add(TEXT("Snapshot"), LexToString(Request));
						Cache.Publish(Root, Request, FDateTime(Request), Locks);
					}
					else if (Worker < 4)
					{
						Cache.AddLockedFile(Root, TEXT("Local"), TEXT("User"));
						Cache.RemoveLockedFile(Root, TEXT("Local"));
					}
					else
					{
						FDateTime Updated;
						Cache.Read(Root, Locks, Updated);
						if (Updated.GetTicks() != 0 && Locks.FindRef(TEXT("Snapshot")) != LexToString(Updated.GetTicks()))
						{
							return false;
						}
					}
				}
				return true;
			}));
	}
	Start->Trigger();
	for (TFuture<bool>& Worker : Workers)
	{
		TestTrue(TEXT("Each snapshot matches its timestamp"), Worker.Get());
	}
	FPlatformProcess::ReturnSynchEventToPool(Start);
	return true;
}

#endif
