<!--
# -------------------------------------------------------------------------------------------------------------------------------------------------------------
#  File         : README.md
#  Scope        : Amethyst Git Source Control
#  Description  : Describes installation, compatibility and editor workflows for release 1.0.
#
#  Author       : MorningStar Enterprises and contributors
#
#  Creation Date     : 2014-05-03T22:42:11+02:00
#  Modification Date : 2026-12-30T00:13:06-03:00
#  Version           : 1.0.0
#
#  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
#
#  Copyright(C) 2026 MorningStar Enterprises. Distributed under the MIT License.
# -------------------------------------------------------------------------------------------------------------------------------------------------------------
-->

# Amethyst Git Source Control

> Git revision control for Unreal Editor, with Git LFS locking, Blueprint history and separate staged and working changes.

![Plugin version](https://img.shields.io/badge/Plugin-1.0-A034F5)
![Unreal Engine 5.5–5.9](https://img.shields.io/badge/Unreal_Engine-5.5%20to%205.9-202024)
[![Amethyst 5.9 fork](https://img.shields.io/badge/Amethyst_fork-5.9-A034F5)](https://github.com/MorningStar-Enterprises/ue-amethyst-edition)
![Git LFS](https://img.shields.io/badge/Git_LFS-3.8.1-545464)
[![License](https://img.shields.io/badge/License-MIT-202024)](LICENSE.txt)

[Install](#install) · [Configure](#configure) · [Daily workflow](#daily-workflow) · [Troubleshooting](#troubleshooting) · [Development](#development)

## Compatibility

Amethyst Git Source Control targets **Unreal Engine 5.5 through 5.9** and [**Amethyst 5.9**, MorningStar Enterprises’ fork of Unreal Engine](https://github.com/MorningStar-Enterprises/ue-amethyst-edition). The plugin uses Unreal Editor’s source control interfaces and is excluded from game targets.

| Editor | Installation | Validation |
| --- | --- | --- |
| Unreal Engine 5.5–5.9 (Epic) | Build from source for each editor version. | Development Editor on Windows x64. All 40 plugin tests passed on 5.5.4, 5.6.1, 5.7.4, 5.8.4 and 5.9.0. |
| Amethyst 5.9 (fork) | Build from source or use the matching Win64 release binaries. | Tested on the 5.9.0 fork with Development Editor, Windows x64, Git for Windows 2.55.0 and Git LFS 3.8.1. |

The fork adds a friendly provider label and skips already-owned packages in mixed Content Browser checkout selections. These editor changes are maintained in the [engine fork](https://github.com/MorningStar-Enterprises/ue-amethyst-edition). UE 5.4 and earlier are unsupported.

The source descriptor omits `EngineVersion` so the same checkout loads across supported versions. Build separate binaries for each editor. When preparing a version-specific distribution, set `EngineVersion` in the packaged descriptor to the matching minor release (for example, `5.7.0`). The original v1.0 archive predates support for UE 5.5 through 5.8.

### Windows builds for UE 5.5 and 5.6

Use a matching precompiled package or build with a compatible MSVC toolchain. We verified MSVC 14.44.35230 on Windows x64. Both editors crashed while registering the provider with MSVC 14.52.37032, even though compilation succeeded. UBT recommends 14.38.33130 for these editors. We have not validated that version.

For a project build, select the installed toolchain folder with `-CompilerVersion=14.44.35207` on the UBT command line. Verify the selected compiler in the build log. The folder name can differ from the compiler version printed by UBT.

**UE 5.5** ignored project-local XML in our installed editor build. For IDE builds, merge the following setting into the project's `Config/DefaultEngine.ini`. This file is usually shared with the team. Use the command-line option instead if only your machine needs this setting.

```ini
[/Script/WindowsTargetPlatform.WindowsTargetSettings]
CompilerVersion=14.44.35207
```

**UE 5.6** reads the project's `Saved/UnrealBuildTool/BuildConfiguration.xml`. Merge the following setting into the existing XML if present. Removing the Saved directory also removes this local setting.

```xml
<?xml version="1.0" encoding="utf-8"?>
<Configuration xmlns="https://www.unrealengine.com/BuildConfiguration">
  <WindowsPlatform>
    <CompilerVersion>14.44.35207</CompilerVersion>
  </WindowsPlatform>
</Configuration>
```

On UE 5.5, copy operations follow the normal worker path because the editor does not supply a resolve method. Failed downloads always report an error. UE 5.6 and newer honor the caller's error reporting preference.

### GitHub distribution

| Host | Bundled client | OS floor for the bundled client | Editor validation |
| --- | --- | --- | --- |
| Windows x64 | `git-lfs.exe` | Windows 10 or Windows Server 2016 | Unreal Engine 5.5–5.9 and Amethyst 5.9 (fork) |
| Linux x64 | `git-lfs` | Linux kernel 3.2 | Pending |
| macOS Intel | `git-lfs-mac-amd64` | macOS 13 Ventura | Pending |
| macOS Apple Silicon | `git-lfs-mac-arm64` | macOS 13 Ventura | Pending |

These are [Go runtime requirements](https://go.dev/wiki/MinimumRequirements#operating-systems) for the bundled [Git LFS 3.8.1](https://github.com/git-lfs/git-lfs/releases/tag/v3.8.1) executables built with Go 1.27.3. Unreal Editor, Git and the host toolchain may require newer systems. Use the requirements of the most restrictive component.

## Install

1. Close Unreal Editor. Install Git and configure your commit name and email. Use an existing repository or run `git init` in the project directory. If you use a remote, verify access with `git ls-remote origin` from the project repository.
2. Place **one copy** of the plugin under `Engine/Plugins/AmethystGitPlugin/` for all projects or `<Project>/Plugins/AmethystGitPlugin/` for one project. The directory must contain `AmethystGitSourceControl.uplugin`, `Source/`, `Resources/` and, for the GitHub distribution, the client for the host.
3. For a source installation, regenerate project files and build the corresponding editor target in **Development Editor**. For a precompiled installation, use binaries built for the exact editor build ID. Rebuild from source if it differs.
4. In **Edit → Plugins → Source Control**, enable **Amethyst Git Source Control** and restart if prompted. In the revision control picker choose **Git (Amethyst)** on the Amethyst fork or **AmethystGitSourceControl** if the editor shows the internal provider ID. The built-in Git provider can remain installed.

## Configure

**Local repositories** work before the first commit. With no remotes configured, **Submit** commits locally and **Refresh** reads the working tree. Automatic fetch and LFS locking are disabled. LFS storage remains independent of locking. Restart the editor after adding or removing a remote to refresh the provider settings. An unreachable remote still reports a connection error.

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

When moving assets in the Content Browser, the provider preserves tracked files and staged additions. **Automatically Add New Files** controls whether untracked assets are added at their new paths. Git ignore rules still apply. On UE 5.5 through 5.8 the provider uses Asset Registry events and cached source control state. Refresh status before moving assets if you changed the index outside the editor.

- **Check out** assets before editing. The Amethyst fork accepts mixed selections that include assets you already own. If Git LFS reports a batch failure, the provider verifies ownership and updates confirmed acquisitions. Another user's lock still blocks checkout.
- **Compare** a Blueprint with a revision from History. LFS-backed comparisons require access to the historical object.
- **Release Unchanged Locks...** in the Revision Control menu checks your cached locks in the project repository after confirmation. Use **Refresh** first if a lock is missing. In the changelist window, **Revert Unchanged** limits the check to the selected files or changelist. Both actions verify LFS ownership and skip files with staged changes, working tree edits or unsaved packages. Neither action creates a commit or restores file contents.
- **Submit** changes after reviewing the file list and commit message. Submission can push local commits to the remote. Check the branch and upstream first.
- **Sync** after saving your work. Review conflicts before resolving them. **Revert** discards local changes in the selected files.

### Known limitations in 1.0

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

Use the repository's Unreal-style [clang-format configuration](https://github.com/MorningStar-Enterprises/ue-amethyst-git-plugin/blob/v1.0/.clang-format). Formatting was verified with clang-format 22.1.8. Run these PowerShell commands from the repository root. Replace `--dry-run --Werror` with `-i` to apply changes.

```powershell
$files = Get-ChildItem Source -Recurse -File -Include *.h,*.cpp
clang-format --style=file --dry-run --Werror $files.FullName
```

### Package a Win64 editor build

Run the installed engine's `Engine/Build/BatchFiles/RunUAT.bat BuildPlugin -Plugin="<absolute path to AmethystGitSourceControl.uplugin>" -Package="<empty output directory>" -TargetPlatforms=Win64` from a clean source copy. Use a separate output directory outside the source tree for each engine. UAT clears that directory and creates a temporary host project, so the game's project-level compiler settings do not apply.

For UE 5.6, set `$env:UnrealBuildTool_WindowsPlatform__CompilerVersion = '14.44.35207'` in a dedicated PowerShell session before running UAT. UE 5.5 requires a UBT configuration visible to the host project. On a dedicated build account, use the XML above in `%LOCALAPPDATA%/Unreal Engine/UnrealBuildTool/BuildConfiguration.xml`. This affects other builds under that account. Preserve existing settings and restore them after packaging.

Verify the packaged descriptor, the editor BuildId in `Binaries/Win64/UnrealEditor.modules`, the licenses and the bundled `git-lfs.exe`. Extract the plugin to a fresh project's Plugins folder and run the automation suite. For unattended tests on 5.5 and 5.6, use `-NullRHI` and omit `-NoShaderCompile`.

## Credits and license

Maintained by **MorningStar Enterprises**. Derived from [Project Borealis UEGitPlugin](https://github.com/ProjectBorealis/UEGitPlugin) and [Sébastien Rombauts' Unreal Engine Git plugin](https://github.com/SRombauts/UEGitPlugin). See the [MIT license](LICENSE.txt) and [Git LFS notices](Resources/GitLFS-LICENSE.md).
