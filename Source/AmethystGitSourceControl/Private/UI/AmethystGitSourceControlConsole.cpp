// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitSourceControlConsole.cpp
//  Scope        : Amethyst Git Source Control
//  Description  : Exposes repository commands to the Unreal Editor console.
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

// Copyright (c) 2014-2022 Sebastien Rombauts (sebastien.rombauts@gmail.com)

/**
 * @file AmethystGitSourceControlConsole.cpp
 * @brief Exposes repository commands to the Unreal Editor console.
 */

#include "UI/AmethystGitSourceControlConsole.h"

#include "HAL/IConsoleManager.h"
#include "ISourceControlModule.h"

#include "AmethystGitSourceControlModule.h"
#include "AmethystGitSourceControlUtils.h"
#include "Repository/AmethystGitRepository.h"

// Auto-registered console commands:
// No re-register on hot reload, and unregistered only once on editor shutdown.
static FAutoConsoleCommand g_executeGitConsoleCommand(
	TEXT("Amethyst.Git"),
	TEXT("Git Command Line Interface.\n") TEXT("Run any 'git' command directly from the Unreal Editor Console.\n")
		TEXT("Type 'Amethyst.Git help' to get a command list."),
	FConsoleCommandWithArgsDelegate::CreateStatic(&AmethystGitSourceControlConsole::ExecuteGitConsoleCommand));

void AmethystGitSourceControlConsole::ExecuteGitConsoleCommand(const TArray<FString>& a_args)
{
	FAmethystGitSourceControlModule& AmethystGitSourceControl = FModuleManager::LoadModuleChecked<FAmethystGitSourceControlModule>("AmethystGitSourceControl");
	const FString& PathToGitBinary = AmethystGitSourceControl.AccessSettings().GetBinaryPath();
	const FString& RepositoryRoot = AmethystGitSourceControl.GetProvider().GetPathToRepositoryRoot();

	// The first argument is the command to send to git, the following ones are forwarded as parameters for the command
	TArray<FString> Parameters = a_args;
	FString Command;
	if (a_args.Num() > 0)
	{
		Command = a_args[0];
		Parameters.RemoveAt(0);
	}
	else
	{
		// If no command is provided, use "help" to emulate the behavior of the git CLI
		Command = TEXT("help");
	}

	FString Results;
	FString Errors;
	AmethystGitSourceControlUtils::RunCommandInternalRaw(Command, PathToGitBinary, RepositoryRoot, Parameters, TArray<FString>(), Results, Errors);

	UE_LOG(LogSourceControl, Log, TEXT("Output:\n%s"), *Results);
}
