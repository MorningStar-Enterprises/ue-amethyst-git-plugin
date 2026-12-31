<!--
# -------------------------------------------------------------------------------------------------------------------------------------------------------------
#  File         : README.md
#  Scope        : Amethyst Git Source Control
#  Description  : Describes installation, compatibility and editor workflows for Amethyst Git Source Control.
#
#  Author       : MorningStar Enterprises and contributors
#
#  Creation Date     : 2014-05-03T22:42:11+02:00
#  Modification Date : 2026-12-31T09:18:10-03:00
#  Version           : 1.0.0
#
#  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
#
#  Copyright(C) 2026 MorningStar Enterprises. Distributed under the MIT License.
# -------------------------------------------------------------------------------------------------------------------------------------------------------------
-->

<p align="center"><img src="Documentation/Art/amethyst.svg" alt="Amethyst Git Source Control" width="116"></p>

# Amethyst Git Source Control

[![Release](https://img.shields.io/github/v/release/MorningStar-Enterprises/ue-amethyst-git-plugin?color=A034F5&label=Release)](https://github.com/MorningStar-Enterprises/ue-amethyst-git-plugin/releases/latest)
![Unreal Engine 5.0–5.9](https://img.shields.io/badge/Unreal_Engine-5.0%E2%80%935.9-202024)
[![Amethyst Fork 5.9](https://img.shields.io/badge/Amethyst_Fork-5.9-A034F5)](https://github.com/MorningStar-Enterprises/ue-amethyst-edition)
[![Open Issues](https://img.shields.io/github/issues/MorningStar-Enterprises/ue-amethyst-git-plugin?color=545464&label=Issues)](https://github.com/MorningStar-Enterprises/ue-amethyst-git-plugin/issues)
[![License MIT](https://img.shields.io/badge/License-MIT-202024)](LICENSE.txt)

[Documentation](https://morningstar-enterprises.github.io/ue-amethyst-git-plugin/) · [Features](#features) · [Install](#install) · [Configure](#configure) · [Daily workflow](#daily-workflow) · [Troubleshooting](#troubleshooting) · [Development](#development)

Amethyst Git Source Control brings Git and Git LFS into Unreal Editor. Compare a Blueprint with yesterday’s revision, see who has a map checked out, and review exactly what goes into your next commit.

## Features

- **Review changes in native changelists.** See staged files separately from working tree edits, including changes you made after staging a file.
- **Compare Blueprint revisions visually.** Open History and use Unreal’s Blueprint diff to trace a change back to an earlier revision. Git LFS revisions work when the historical objects are available.
- **Monitor Status Branches.** When you refresh source control, the Content Browser flags lockable assets with changes on other configured branches and shows which branch changed the asset. Check for overlapping work before editing a map or Blueprint.
- **Compare assets across branches.** In the Content Browser, select one or more assets and choose **Diff against status branch** to compare them with the latest available revisions on the first matching status branch, without switching branches.
- **Move assets in batches.** Reorganize folders in the Content Browser while the plugin respects `.gitignore` and the editor’s automatic add setting.
- **Coordinate edits to maps and assets.** With a remote that supports Git LFS locking, check out lockable files and see who holds each lock before you start editing.
- **Release unused locks in one pass.** Free up unchanged assets for teammates while keeping locks on files with staged changes, local edits or unsaved packages.
- **Work locally from the first commit.** Connect a freshly initialized repository, refresh file status and submit changes without a remote. Add a remote later to share your work.
- **Choose your Git LFS client.** Use the client bundled with the GitHub packages or point the plugin to your team’s preferred executable.

MorningStar Enterprises maintains this fork of [Project Borealis UEGitPlugin](https://github.com/ProjectBorealis/UEGitPlugin), itself based on [Sébastien Rombauts’ plugin](https://github.com/SRombauts/UEGitPlugin). We thank both projects and their contributors for the foundations of this integration.

## Technical specifications

### Editor integration

| Workflow in Unreal Editor 5.9 | Built-in Git | Amethyst Git Source Control |
| --- | --- | --- |
| Initialize a local repository and commit | Yes | Yes, including the first submit without a remote |
| Inspect file history and compare revisions | Yes | Yes, including LFS-backed Blueprints when historical objects are available |
| Track local files in uncontrolled changelists | Yes | Yes |
| Review the Git index separately from working changes | No native Git changelists | Staged and working changes in the changelist window |
| Sync with a remote | Yes | Yes |
| Fetch without integrating remote changes | No separate fetch worker | Dedicated fetch worker and periodic fetch while idle |
| Push during Submit | Local commit | Can push local commits when a remote is configured |
| Set up Git LFS storage | Uses an installed LFS client | Bundled client in GitHub packages or a configured executable |
| Check out and lock binary assets | No editor checkout | Lockable paths on a compatible LFS server |
| Release locks on unchanged assets | No lock management | Verify ownership and skip staged, edited or unsaved assets |
| Monitor changes on other branches | No status branch registration | Flag lockable assets on configured status branches |
| Compare selected assets across branches | No status branch command | Diff against the first matching status branch |

Both providers use Git. This comparison covers the commands and state each exposes inside Unreal Editor 5.9. Repository settings, server support and access to historical LFS objects affect which operations can finish. See the [workflow examples and provider capabilities](Documentation/Specifications.md#what-changes-in-a-team-workflow).

### Compatibility

Amethyst Git Source Control targets **Unreal Engine 5.0 through 5.9** and [**Amethyst 5.9**, MorningStar Enterprises’ fork of Unreal Engine](https://github.com/MorningStar-Enterprises/ue-amethyst-edition). The plugin uses Unreal Editor’s source control interfaces and is excluded from game targets.

| Editor version | Windows x64 | Linux x64 | macOS Intel | macOS Apple Silicon |
| :--- | :---: | :---: | :---: | :---: |
| Unreal Engine 5.9.0 | ✔️ | — | — | — |
| Unreal Engine 5.8.4 | ✔️ | — | — | — |
| Unreal Engine 5.7.4 | ✔️ | — | — | — |
| Unreal Engine 5.6.1 | ✔️ | — | — | — |
| Unreal Engine 5.5.4 | ✔️ | — | — | — |
| Unreal Engine 5.4.4 | ✔️ | — | — | — |
| Unreal Engine 5.3.2 | ✔️ | — | — | — |
| Unreal Engine 5.2.1 | ✔️ | — | — | — |
| Unreal Engine 5.1.1 | ✔️ | — | — | — |
| Unreal Engine 5.0.3 | ✔️ | — | — | — |
| Amethyst 5.9.0 (fork) | ✔️ | — | — | — |

✔️ Validated in Development Editor · ❌ Confirmed incompatible · — Not tested

The Windows results cover the listed editor builds. UE 5.0–5.2 passed all 36 applicable tests per version. UE 5.3–5.9 passed all 40 per version. Four additional tests cover conflict resolution APIs introduced in 5.3. The Amethyst 5.9 fork passed all 40 tests with Git for Windows 2.55.0 and Git LFS 3.8.1. Its Win64 binary requires build ID `7ac6add8-bc9e-4ca5-8f30-9ec7b9da92f8`. If your `Engine/Binaries/Win64/UnrealEditor.modules` has a different ID, build the plugin from source. For UE 5.5 and 5.6, check the MSVC requirements below before building.

The fork adds a friendly provider label and skips already-owned packages in mixed Content Browser checkout selections. These editor changes are maintained in the [engine fork](https://github.com/MorningStar-Enterprises/ue-amethyst-edition).

The source descriptor omits `EngineVersion` so the same checkout loads across supported versions. Build separate binaries for each editor. When preparing a version-specific distribution, set `EngineVersion` in the packaged descriptor to the matching minor release (for example, `5.7.0`). The GitHub archives include the Win64 client. Fab source packages require an external Git LFS installation.

#### Windows compiler selection

Use the archive built for your editor. A matching major and minor version alone does not guarantee binary compatibility with a custom engine build.

| Epic editor | MSVC folder | Compiler reported by UBT |
| --- | --- | --- |
| 5.9.0 and 5.8.4 | `14.50.35717` | 14.50.35741 |
| 5.7.4 | `14.44.35207` | 14.44.35230 |
| 5.6.1, 5.5.4 and 5.4.4 | `14.38.33130` | 14.38.33145 |
| 5.3.2 | `14.36.32532` | 14.36.32548 |
| 5.2.1 | `14.34.31933` | 14.34.31948 |
| 5.1.1 and 5.0.3 | `14.29.30133` | 14.29.30159 |

Each row uses a preferred UBT toolchain. In earlier tests, UE 5.5 and 5.6 compiled with MSVC 14.52.37032 but crashed during provider registration. Always test the extracted package in the editor. On UE 5.0 through 5.4, Unreal handles asset discovery using its native project scope. The custom content directory delegate requires UE 5.5 or later.

For example, to build a UE 5.5 project, select the installed toolchain folder with `-CompilerVersion=14.38.33130` on the UBT command line. Verify the selected compiler in the build log. The folder name can differ from the compiler version printed by UBT.

**UE 5.5** ignored project-local XML in our installed editor build. For IDE builds, merge the following setting into the project's `Config/DefaultEngine.ini`. This file is usually shared with the team. Use the command-line option instead if only your machine needs this setting.

```ini
[/Script/WindowsTargetPlatform.WindowsTargetSettings]
CompilerVersion=14.38.33130
```

**UE 5.6** reads the project's `Saved/UnrealBuildTool/BuildConfiguration.xml`. Merge the following setting into the existing XML if present. Removing the Saved directory also removes this local setting.

```xml
<?xml version="1.0" encoding="utf-8"?>
<Configuration xmlns="https://www.unrealengine.com/BuildConfiguration">
  <WindowsPlatform>
    <CompilerVersion>14.38.33130</CompilerVersion>
  </WindowsPlatform>
</Configuration>
```

UE 5.0 does not provide a **Keep Checked Out** option on submission. UE 5.0–5.2 use the legacy conflict interface. On UE 5.0 through 5.5, copy operations follow the normal worker path because the editor does not supply a resolve method. Failed downloads always report an error. UE 5.6 and newer honor the caller's error reporting preference.

#### GitHub distribution

| Host | Bundled client | OS floor for the bundled client |
| --- | --- | --- |
| Windows x64 | `git-lfs.exe` | Windows 10 or Windows Server 2016 |
| Linux x64 | `git-lfs` | Linux kernel 3.2 |
| macOS Intel | `git-lfs-mac-amd64` | macOS 13 Ventura |
| macOS Apple Silicon | `git-lfs-mac-arm64` | macOS 13 Ventura |

These are [Go runtime requirements](https://go.dev/wiki/MinimumRequirements#operating-systems) for the bundled [Git LFS 3.8.1](https://github.com/git-lfs/git-lfs/releases/tag/v3.8.1) executables built with Go 1.27.3. Unreal Editor, Git and the host toolchain may require newer systems. Use the requirements of the most restrictive component.

### Performance

On a Windows 11 workstation running UE 5.9.0, Amethyst refreshed a folder of 10,000 tracked files in **0.642 s**. Built-in Git took **2.194 s**. Requesting 10,000 individual paths in one call reversed the result. Built-in Git took **5.319 s** and Amethyst took **18.136 s**. When the whole folder is in scope, prefer a directory refresh.

| Request | Git refresh (ms) | Amethyst refresh (ms) | Git cache (ms) | Amethyst cache (ms) |
| --- | ---: | ---: | ---: | ---: |
| 100 files | 76.622 | 178.373 | 0.053 | 0.051 |
| 1,000 files | 584.019 | 1,381.588 | 1.166 | 0.529 |
| 5,000 files | 2,663.706 | 6,647.018 | 4.421 | 3.020 |
| 10,000 files | 5,318.645 | 18,135.792 | 7.849 | 6.118 |
| 1 folder with 10,000 files | 2,193.910 | 641.519 | 8.407 | 4.986 |

Times are medians of five measured passes after one warm-up. Lower is better. Cache reads requested the full file list after each refresh. Both providers reported 10,000 tracked files and 1,000 modifications in both full-size scenarios. These measurements cover local text files with no remote, network transfers or LFS locks.

See the [benchmark method and asset move timings](Documentation/Specifications.md#status-and-cache-benchmarks) and the [individual samples](Documentation/Benchmarks/UE5.9-Win64.csv).

## Install

### Prepare the repository

Install [Git](https://git-scm.com/downloads) and, for binary assets, [Git LFS](https://git-lfs.com/). Close the editor and open a terminal in the project folder. Clone an existing repository or run `git init` once for a new project. Check your local identity before the first commit.

```sh
git --version
git status
git config user.name
git config user.email
git lfs version
```

If necessary, set the identity with `git config --local user.name "Your Name"` and `git config --local user.email "you@example.com"`. Review existing hooks before running `git lfs install --local`. For a new LFS project, add the [asset rules](#asset-locking) before importing content.

### Choose one installation

| Method | Steps |
| --- | --- |
| Prebuilt Win64 | Download a matching archive from [Releases](https://github.com/MorningStar-Enterprises/ue-amethyst-git-plugin/releases), verify its SHA-256 and extract the plugin folder under `<Project>/Plugins/`. Check the engine build ID as well as its version. |
| Source | Clone or extract the desired revision into `<Project>/Plugins/AmethystGitSourceControl/`. Regenerate project files and build your project's **Development Editor** target. See the compiler notes above for UE 5.5 and 5.6. |
| Fab | When a listing is available, install the package for your engine through the Epic Games Launcher. Install Git LFS separately and choose its executable in the provider settings. |

For a shared source installation, place the plugin under `Engine/Plugins/Marketplace/AmethystGitSourceControl/` instead. Keep only one copy. The folder should directly contain `AmethystGitSourceControl.uplugin`.

Open **Edit → Plugins → Source Control**, enable **Amethyst Git Source Control** and restart the editor. In the revision control picker select **Git (Amethyst)** on the Amethyst fork or **AmethystGitSourceControl** if your editor displays the provider ID. The built-in provider can remain installed.

## Configure

**Local repositories** work before the first commit. With no remotes configured, **Submit** commits locally and **Refresh** reads the working tree. Automatic fetch and LFS locking are disabled. LFS storage remains independent of locking. Restart the editor after adding or removing a remote to refresh the provider settings. An unreachable remote still reports a connection error.

![Local repository settings with the bundled Git LFS client in Unreal Engine 5.9.](Documentation/Art/Images/settings.png)

### Git and Git LFS

Set **Git Path** to the Git executable if discovery fails. Reconnect after changing settings.

- **GitHub** — Leave **Git LFS Path** empty to use the bundled Git LFS 3.8.1 client. Select an absolute executable path to override it. **Use Bundled** clears the override.
- **Fab** — Install [Git](https://git-scm.com/downloads) and [Git LFS](https://git-lfs.com/) separately. Run `git lfs version` to verify the installation. Locate the client with `where.exe git-lfs` on Windows or `command -v git-lfs` on macOS and Linux. Select that executable in **Git LFS Path** before enabling locking. The Fab package includes no executables. **Clear** removes the configured path.

The selection applies to the plugin's direct LFS operations. Git hooks, clean/smudge filters, terminal commands and other tools use their own Git configuration and environment. For a project that stores assets in LFS, install Git LFS for the command line and run `git lfs install --local` inside that repository. Check existing hooks before changing them.

### Asset locking

The remote must implement the Git LFS locking API. Set the lock username to the owner name reported by the server. Credentials are supplied by Git. Enable LFS locking only after the remote and attributes are ready.

For a new **game repository**, add these rules to the root `.gitattributes` before importing assets. Coordinate any migration of existing assets with the team.

```gitattributes
*.uasset filter=lfs diff=lfs merge=lfs -text lockable
*.umap   filter=lfs diff=lfs merge=lfs -text lockable
```

Verify both patterns with `git check-attr lockable -- "*.uasset" "*.umap"`. Both should report `set`. Use `git lfs locks --verify` to check authenticated ownership. The plugin repository stores its own LFS executables as ordinary Git binaries so a fresh clone can bootstrap the client.

## Daily workflow

Start with **Refresh**. Check out a lockable asset before editing, save it, then inspect the changelist and use **Submit**. For a guided example, see the [usage guide](Documentation/Usage.md). Run `doxygen Documentation/Doxyfile` from the repository root to build the full guide and searchable API reference in `Documentation/Generated/html/index.html`.

When moving assets in the Content Browser, the provider preserves tracked files and staged additions. **Automatically Add New Files** controls whether untracked assets are added at their new paths. Git ignore rules still apply. On UE 5.0 through 5.8 the provider uses Asset Registry events and cached source control state. Refresh status before moving assets if you changed the index outside the editor.

- **Check out** assets before editing. The Amethyst fork accepts mixed selections that include assets you already own. If Git LFS reports a batch failure, the provider verifies ownership and updates confirmed acquisitions. Another user's lock still blocks checkout.
- **Compare** a Blueprint with a revision from History. LFS-backed comparisons require access to the historical object.
- **Release Unchanged Locks...** in the Revision Control menu checks your cached locks in the project repository after confirmation. Use **Refresh** first if a lock is missing. In the changelist window, **Revert Unchanged** limits the check to the selected files or changelist. Both actions verify LFS ownership and skip files with staged changes, working tree edits or unsaved packages. Neither action creates a commit or restores file contents.
- **Submit** changes after reviewing the file list and commit message. Submission can push local commits to the remote. Check the branch and upstream first.
- **Sync** after saving your work. Review conflicts before resolving them. **Revert** discards local changes in the selected files.

### Known limitations

- Saving during automatic checkout can still open the editor's checkout prompt. Wait for checkout to finish before saving.
- A file locked by you on another workstation can remain read-only after a local permission change. Confirm ownership before changing permissions.
- Using only `lockable` without the LFS filter can leave fresh clones writable and suppress checkout prompts. Use the complete rules above for managed assets.

## Troubleshooting

| Symptom | Check |
| --- | --- |
| Missing module or incompatible version | Remove duplicate plugin installations and rebuild the editor target against the active engine. |
| Remote connection fails | Run `git remote -v` and `git ls-remote origin` as the editor user. Complete authentication outside the editor. |
| Locking is disabled | Verify both attribute patterns, the LFS endpoint and the configured owner. |
| Checkout partially succeeds | Refresh status and compare it with `git lfs locks --verify` before retrying the remaining files. |

Report reproducible problems in [Issues](https://github.com/MorningStar-Enterprises/ue-amethyst-git-plugin/issues). Include the engine build, operating system, Git and LFS versions, reproduction steps and a sanitized log.

## Development

Public C++ declarations live in `Source/AmethystGitSourceControl/Public/`. Implementation files are grouped by responsibility under `Private/`. Automation tests live in `Private/Tests/`. Use the **Amethyst.Git** filter in Session Frontend → Automation on a disposable project initialized with Git. The local suite runs without a remote.

To check asset moves after an engine upgrade, move a committed asset, a staged addition and an untracked asset together in the Content Browser. With automatic addition disabled, use `git ls-files -- Content/<destination>` to verify that only the first two destinations entered the index. Repeat with fresh assets and automatic addition enabled. Expect all three destinations unless an ignore rule applies.

Use the repository's Unreal-style [clang-format configuration](https://github.com/MorningStar-Enterprises/ue-amethyst-git-plugin/blob/dev/.clang-format). Formatting was verified with clang-format 22.1.8. Run these PowerShell commands from the repository root. Replace `--dry-run --Werror` with `-i` to apply changes.

```powershell
$files = Get-ChildItem Source -Recurse -File -Include *.h,*.cpp
clang-format --style=file --dry-run --Werror $files.FullName
```

### Package a Win64 editor build

Run the installed engine's `Engine/Build/BatchFiles/RunUAT.bat BuildPlugin -Plugin="<absolute path to AmethystGitSourceControl.uplugin>" -Package="<empty output directory>" -TargetPlatforms=Win64` from a clean source copy. Use a separate output directory outside the source tree for each engine. UAT clears that directory and creates a temporary host project, so the game's project-level compiler settings do not apply.

For UE 5.6, set `$env:UnrealBuildTool_WindowsPlatform__CompilerVersion = '14.38.33130'` in a dedicated PowerShell session before running UAT. UE 5.5 requires a UBT configuration visible to the host project. On a dedicated build account, use the XML above in `%LOCALAPPDATA%/Unreal Engine/UnrealBuildTool/BuildConfiguration.xml`. This affects other builds under that account. Preserve existing settings and restore them after packaging.

Verify the packaged descriptor, the editor BuildId in `Binaries/Win64/UnrealEditor.modules`, the licenses and the bundled `git-lfs.exe`. Extract the plugin to a fresh project's Plugins folder and run the automation suite. For unattended tests on 5.5 and 5.6, use `-NullRHI` and omit `-NoShaderCompile`.

## Contributing

Reproduce the issue in a disposable project, follow the existing style and include a focused test. Read [CONTRIBUTING.md](CONTRIBUTING.md) before opening a pull request. See [planned work](ROADMAP.md) or start a [discussion](https://github.com/MorningStar-Enterprises/ue-amethyst-git-plugin/discussions).

## License and contact

The plugin code and documentation text are available under the [MIT license](LICENSE.txt). See the [Git LFS notices](Resources/GitLFS-LICENSE.md) and [documentation dependencies](Documentation/Theme/README.md).

The MIT license grants no trademark rights in the names **Amethyst**, **MorningStar** or **MorningStar Enterprises**, or in their logos. The logos, wordmarks and plugin icon are excluded from the MIT license. © 2026 MorningStar Enterprises. All rights reserved for this artwork. See the [artwork inventory](Documentation/Art/README.md#brand-assets).

One developer currently maintains the project. Sponsors and donations are welcome. Contact [business@morningstarint.com](mailto:business@morningstarint.com) to discuss sponsorship or maintenance. Use [Issues](https://github.com/MorningStar-Enterprises/ue-amethyst-git-plugin/issues) for reproducible bugs.

## See also

- [Sébastien Rombauts’ Unreal Engine Git plugin](https://github.com/SRombauts/UEGitPlugin)
- [Project Borealis UEGitPlugin](https://github.com/ProjectBorealis/UEGitPlugin)
- [Amethyst, the MorningStar Enterprises fork of Unreal Engine](https://github.com/MorningStar-Enterprises/ue-amethyst-edition)
- [Git documentation](https://git-scm.com/doc) and [Git LFS](https://git-lfs.com/)
