// Copyright MorningStar Enterprises. All Rights Reserved.

// -------------------------------------------------------------------------------------------------------------------------------------------------------------
//  File         : AmethystGitSourceControl.Build.cs
//  Scope        : Amethyst Git Source Control
//  Description  : Declares module dependencies and stages Git LFS for the target platform.
//
//  Author       : MorningStar Enterprises and contributors
//
//  Creation Date     : 2026-12-26T02:44:21-03:00
//  Modification Date : 2026-12-29T23:27:18-03:00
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

using UnrealBuildTool;

public class AmethystGitSourceControl : ModuleRules
{
	public AmethystGitSourceControl(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "SourceControl" });

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Slate",
				"SlateCore",
				"InputCore",
				"DesktopWidgets",
				"EditorStyle",
				"UnrealEd",
				"AssetTools",
				"AssetRegistry",
				"SourceControlWindows",
				"Projects"
			}
		);

		PrivateDependencyModuleNames.Add("ToolMenus");

		RuntimeDependencies.Add("$(PluginDir)/Resources/GitLFS-LICENSE.md");
		// Fab distributes source without executables. GitHub archives include the client for each target host.
		string[] Clients = Target.Platform == UnrealTargetPlatform.Win64 ? new[] { "git-lfs.exe" }
			: Target.Platform == UnrealTargetPlatform.Mac ? new[] { "git-lfs-mac-amd64", "git-lfs-mac-arm64" }
			: Target.Platform == UnrealTargetPlatform.Linux ? new[] { "git-lfs" }
			: System.Array.Empty<string>();
		bool bBundleLfs = Clients.Length > 0 && System.Array.TrueForAll(Clients,
			Client => System.IO.File.Exists(System.IO.Path.Combine(ModuleDirectory, "..", "..", Client)));
		PrivateDefinitions.Add("AMETHYST_GIT_BUNDLED_LFS=" + (bBundleLfs ? "1" : "0"));
		if (bBundleLfs)
		{
			foreach (string Client in Clients)
			{
				RuntimeDependencies.Add("$(PluginDir)/" + Client);
			}
		}
	}
}
