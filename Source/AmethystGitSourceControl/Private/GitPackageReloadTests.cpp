// Copyright (c) 2026 MorningStar Enterprises
// Distributed under the MIT License (see LICENSE.txt).

#include "GitPackageReload.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AmethystGitSourceControlUtils.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "UObject/GarbageCollection.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAmethystPullLifetimeTest, "Amethyst.Git.Sync.PackageLifetime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAmethystPullLifetimeTest::RunTest(const FString& Parameters)
{
	using namespace AmethystGitSourceControlUtils;
	const FString Name = TEXT("/Game/AmethystPull_") + FGuid::NewGuid().ToString();
	const FString File = FPackageName::LongPackageNameToFilename(Name, FPackageName::GetAssetPackageExtension());
	CreatePackage(*Name)->MarkAsFullyLoaded();

	const auto Pending = UnlinkPackages({ File });
	if (!TestEqual(TEXT("One package queued before pull"), Pending.Num(), 1))
	{
		return false;
	}
	TestEqual(TEXT("Live before pull"), ResolveLivePackages(Pending).Num(), 1);
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, true);
	if (!TestTrue(TEXT("Pull does not keep the package alive"), Pending[0].IsStale()))
	{
		return false;
	}

	// Even a newly loaded package with the same name must not receive the old operation.
	TStrongObjectPtr<UPackage> Replacement(CreatePackage(*Name));
	TestTrue(TEXT("Stale reference cannot select a replacement"), ResolveLivePackages(Pending).IsEmpty());
	ReloadPackages(Pending);

	// Simulate collection during the world reload, before unloading deleted packages.
	const FString DeletedName = Name + TEXT("_Deleted");
	const TArray<TWeakObjectPtr<UPackage>> Deleted = { MakeWeakObjectPtr(CreatePackage(*DeletedName)), MakeWeakObjectPtr(Replacement.Get()) };
	TestEqual(TEXT("Both candidates live before reload"), ResolveLivePackages(Deleted).Num(), 2);
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, true);
	const TArray<UPackage*> Live = ResolveLivePackages(Deleted);
	TestTrue(TEXT("Only surviving candidates reach unload"), Live.Num() == 1 && Live[0] == Replacement.Get());
	return true;
}

#endif
