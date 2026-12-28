// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitSourceControlModule.h
//  Scope        : Amethyst Git Source Control
//  Description  : Registers the source control provider and manages its editor lifetime.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-26T02:44:21-03:00
//  Modification Date : 2026-12-27T23:08:12-03:00
//  Version           : 1.0.0
//
//  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
//
//  License : MIT (see LICENSE.txt).
// -------------------------------------------------------------------------------------------------------------------------------------------------------------

// Copyright (c) 2014-2020 Sebastien Rombauts (sebastien.rombauts@gmail.com)
//
// Distributed under the MIT License (MIT) (See accompanying file LICENSE.txt
// or copy at http://opensource.org/licenses/MIT)

/**
 * @file AmethystGitSourceControlModule.h
 * @brief Registers the source control provider and manages its editor lifetime.
 */

#pragma once

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

#include "AmethystGitSourceControlSettings.h"
#include "AmethystGitSourceControlProvider.h"

struct FAssetData;
class FExtender;

class FMenuBuilder;

/** Owns the provider and its settings for the editor module lifetime. */
class FAmethystGitSourceControlModule : public IModuleInterface
{
public:
	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	/** Access the Git revision control settings */
	FAmethystGitSourceControlSettings& AccessSettings() { return AmethystGitSourceControlSettings; }

	const FAmethystGitSourceControlSettings& AccessSettings() const { return AmethystGitSourceControlSettings; }

	/** Save the Git revision control settings */
	void SaveSettings();

	/** Access the Git revision control provider */
	FAmethystGitSourceControlProvider& GetProvider() { return AmethystGitSourceControlProvider; }

	const FAmethystGitSourceControlProvider& GetProvider() const { return AmethystGitSourceControlProvider; }

	AMETHYSTGITSOURCECONTROL_API static const TArray<FString>& GetEmptyStringArray() { return EmptyStringArray; }

	/**
	 * Singleton-like access to this module's interface.  This is just for convenience!
	 * Beware of calling this during the shutdown phase, though.  Your module might have been unloaded already.
	 *
	 * @return Returns singleton instance, loading the module on demand if needed
	 */
	static inline FAmethystGitSourceControlModule& Get()
	{
		return FModuleManager::Get().LoadModuleChecked<FAmethystGitSourceControlModule>("AmethystGitSourceControl");
	}

	static inline FAmethystGitSourceControlModule* GetThreadSafe()
	{
		// Queued work can reach either thread after the module has been unregistered.
		return FModuleManager::GetModulePtr<FAmethystGitSourceControlModule>(TEXT("AmethystGitSourceControl"));
	}

	/** Set list of error messages that occurred after last git command */
	static void SetLastErrors(const TArray<FText>& InErrors);

private:
	TSharedRef<FExtender> OnExtendContentBrowserAssetSelectionMenu(const TArray<FAssetData>& SelectedAssets);
	void CreateGitContentBrowserAssetMenu(FMenuBuilder& MenuBuilder, const TArray<FAssetData> SelectedAssets);
	void DiffAssetAgainstGitOriginBranch(const TArray<FAssetData> SelectedAssets, FString BranchName) const;
	void DiffAgainstOriginBranch(UObject* InObject, const FString& InPackagePath, const FString& InPackageName, const FString& BranchName) const;

	/** The one and only Git revision control provider */
	FAmethystGitSourceControlProvider AmethystGitSourceControlProvider;

	/** The settings for Git revision control */
	FAmethystGitSourceControlSettings AmethystGitSourceControlSettings;

	static TArray<FString> EmptyStringArray;

#if ENGINE_MAJOR_VERSION >= 5
	// ContentBrowserDelegate Handles
	FDelegateHandle CbdHandle_OnFilterChanged;
	FDelegateHandle CbdHandle_OnSearchBoxChanged;
	FDelegateHandle CbdHandle_OnAssetSelectionChanged;
	FDelegateHandle CbdHandle_OnSourcesViewChanged;
	FDelegateHandle CbdHandle_OnAssetPathChanged;
#endif
	FDelegateHandle CbdHandle_OnExtendAssetSelectionMenu;
};
