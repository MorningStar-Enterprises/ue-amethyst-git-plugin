<!--
# -------------------------------------------------------------------------------------------------------------------------------------------------------------
#  File         : Specifications.md
#  Scope        : Amethyst Git Source Control
#  Description  : Explain provider capabilities, version boundaries and measured performance.
#
#  Author       : MorningStar Enterprises and contributors
#
#  Creation Date     : 2014-05-03T22:42:11+02:00
#  Modification Date : 2026-12-31T06:59:38-03:00
#  Version           : 1.0.0
#
#  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
#
#  Copyright(C) 2026 MorningStar Enterprises. Distributed under the MIT License.
# -------------------------------------------------------------------------------------------------------------------------------------------------------------
-->

# Technical specifications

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

Both providers use Git. This comparison covers the commands and state each exposes inside Unreal Editor 5.9. Repository settings, server support and access to historical LFS objects affect which operations can finish.

### What changes in a team workflow

**Review before submitting.** Save a Blueprint, stage it and then edit it again. The index holds the snapshot you staged. The working tree holds the newer edit. Review both before submitting. Uncontrolled changelists in either provider serve a different purpose. They track local work and do not represent Git staging.

**Check for competing changes.** Register status branches with `ISourceControlProvider::RegisterStateBranches` and refresh the remote references. Amethyst checks project paths for commits outside the current history and compares them with the merge base. For lockable files, a change that was subsequently reverted on the other branch should no longer appear as a difference. The Content Browser command compares selected assets with the first matching status branch. It does not switch branches or merge files.

**Coordinate binary edits.** Git LFS storage and locking are independent. The built-in provider can configure LFS tracking during repository initialization. Amethyst also exposes checkout when locking is enabled with a remote. Check the server before relying on a lock. A read-only file on disk cannot establish ownership. Use **Revert Unchanged** for a selection or **Release Unchanged Locks** for the project after refreshing.

**Separate fetch, sync and submit.** Fetch updates remote references. Sync integrates changes. Submit records local work and can push earlier commits on the same branch. After a failed push, check the local history before submitting again. Periodic fetch waits for initialization and queued commands to finish. It stays off in local-only repositories, commandlets and unattended sessions.

### Provider capabilities in UE 5.9

| Interface or operation | Built-in Git | Amethyst |
| --- | --- | --- |
| `UsesChangelists()` | False | True |
| `UsesUncontrolledChangelists()` | True | True |
| `UsesCheckout()` and `UsesLocalReadOnlyState()` | False | True only with remote LFS locking enabled |
| `AllowsDiffAgainstDepot()` | True | True |
| `UsesSnapshots()` | False | False |
| `UsesSoftRevertOnDelete()` | False | False |
| `RegisterStateBranches()` | No operation | Stores branch name patterns for status checks |
| `Fetch` and `RevertUnchanged` workers | Neither registered | Both registered |
| `MoveToChangelist` and `UpdateChangelistsStatus` workers | Neither registered | Both registered |

The capability rows describe the provider contracts and registered workers in the 5.9 source trees. They do not measure throughput or imply that every remote server supports locks. For implementation details, see FAmethystGitSourceControlProvider and FAmethystGitSourceControlModule.

## Editor builds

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

### Windows compiler selection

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

### GitHub distribution

| Host | Bundled client | OS floor for the bundled client |
| --- | --- | --- |
| Windows x64 | `git-lfs.exe` | Windows 10 or Windows Server 2016 |
| Linux x64 | `git-lfs` | Linux kernel 3.2 |
| macOS Intel | `git-lfs-mac-amd64` | macOS 13 Ventura |
| macOS Apple Silicon | `git-lfs-mac-arm64` | macOS 13 Ventura |

These are [Go runtime requirements](https://go.dev/wiki/MinimumRequirements#operating-systems) for the bundled [Git LFS 3.8.1](https://github.com/git-lfs/git-lfs/releases/tag/v3.8.1) executables built with Go 1.27.3. Unreal Editor, Git and the host toolchain may require newer systems. Use the requirements of the most restrictive component.

## Status and cache benchmarks

On a Windows 11 workstation running UE 5.9.0, Amethyst refreshed a folder of 10,000 tracked files in **0.642 s**. Built-in Git took **2.194 s**. Requesting 10,000 individual paths in one call reversed the result. Built-in Git took **5.319 s** and Amethyst took **18.136 s**. When the whole folder is in scope, prefer a directory refresh.

| Request | Git refresh (ms) | Amethyst refresh (ms) | Git cache (ms) | Amethyst cache (ms) |
| --- | ---: | ---: | ---: | ---: |
| 100 files | 76.622 | 178.373 | 0.053 | 0.051 |
| 1,000 files | 584.019 | 1,381.588 | 1.166 | 0.529 |
| 5,000 files | 2,663.706 | 6,647.018 | 4.421 | 3.020 |
| 10,000 files | 5,318.645 | 18,135.792 | 7.849 | 6.118 |
| 1 folder with 10,000 files | 2,193.910 | 641.519 | 8.407 | 4.986 |

Times are medians of five measured passes after one warm-up. Lower is better. Cache reads requested the full file list after each refresh. Both providers reported 10,000 tracked files and 1,000 modifications in both full-size scenarios. These measurements cover local text files with no remote, network transfers or LFS locks.

### Reproduce the comparison

1. Use Unreal Editor 5.9.0 for Windows x64 (build 61469031), Development Editor and NullRHI. We ran Git for Windows 2.55.0 on an Intel Core i7-13620H with 16 GB of RAM. Stop other builds before measuring.
2. Create an isolated Git project with 100 directories under `Content/Fixture`. Each contains 100 numbered text files. For each zero-based index, repeat its five-digit number, a space, the word `original` and a line feed 64 times. Commit the fixture. Replace `original` with `modified` in every tenth file without staging it.
3. Launch a fresh editor process for each provider. Disable the Amethyst plugin in the built-in Git run. Check that the selected provider is available. Request the fixture directory once per pass, then run separate cases for the first 100, 1,000, 5,000 and 10,000 absolute paths. Each explicit list goes through a single provider call.
4. Time a synchronous `FUpdateStatus` operation using `FPlatformTime::Seconds()`. Then read the same explicit list 20 times with `GetState` and `EStateCacheUsage::Use`. Reuse the output array and divide elapsed time by 20. The cache columns show milliseconds per list read, including the directory case.
5. Reject a pass if the operation fails or the returned, tracked or modified file counts disagree with the fixture. Discard the first pass of each case and take the median of the next five. This checks aggregate counts, not identity for each individual file.

### Order and variability

The table above uses the release candidate with Amethyst running first. A preliminary run used built-in Git first and an earlier Amethyst build before the initialization compatibility changes. That run only tested explicit paths. Both runs favored built-in Git for explicit refreshes. The gap in cache reads varied, particularly at 1,000 files. The runs used different plugin builds, so they do not isolate the effect of process order.

| Request | Git refresh (ms) | Amethyst refresh (ms) | Git cache (ms) | Amethyst cache (ms) |
| --- | ---: | ---: | ---: | ---: |
| 100 files | 49.107 | 166.089 | 0.075 | 0.052 |
| 1,000 files | 481.901 | 1,353.152 | 0.597 | 0.584 |
| 5,000 files | 2,409.123 | 6,869.345 | 2.876 | 2.652 |
| 10,000 files | 4,722.929 | 13,670.307 | 5.327 | 5.131 |

A refresh can launch Git processes, check ignored paths and publish new states. A cache read only requests states already available to the editor. The timings exclude editor startup, project creation and asset serialization. They do not measure the latency of a remote LFS server, interactive frame times or peak memory.

## Asset moves

| Curve assets moved | Starting state | Time | Staged destinations |
| ---: | --- | ---: | ---: |
| 12 | Tracked, ordinary Git | 0.823 s | 12 |
| 12 | Tracked, LFS | 1.202 s | 12 |
| 12 | Untracked, automatic addition off | 1.113 s | 0 |
| 1,001 | Untracked, LFS | 49.554 s | 1,001 |

These are single measurements from the December 2026 asset move test on Amethyst 5.9.0, Windows x64, NullRHI. Each interval covers the AssetTools rename call in a temporary local repository. It excludes setup, remote transfers and the final index check. The largest batch used 21 Git add invocations. Asset size and storage affect timings.
