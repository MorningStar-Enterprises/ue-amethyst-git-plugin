// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitSourceControlConsole.h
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
 * @file AmethystGitSourceControlConsole.h
 * @brief Exposes repository commands to the Unreal Editor console.
 */

#pragma once

#include "CoreMinimal.h"

/**
 * Editor only console commands.
 *
 *  Such commands can be executed from the editor output log window, but also from command line arguments,
 * from Editor Blueprints utilities, or from C++ Code using. eg. GEngine->Exec("git status Content/");
 */
class AmethystGitSourceControlConsole
{
public:
	// Git Command Line Interface: Run 'git' commands directly from the Unreal Editor Console.
	static void ExecuteGitConsoleCommand(const TArray<FString>& a_args);
};
