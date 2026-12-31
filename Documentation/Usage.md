<!--
# -------------------------------------------------------------------------------------------------------------------------------------------------------------
#  File         : Usage.md
#  Scope        : Amethyst Git Source Control
#  Description  : Explain installation, common editor operations and recovery.
#
#  Author       : MorningStar Enterprises and contributors
#
#  Creation Date     : 2014-05-03T22:42:11+02:00
#  Modification Date : 2026-12-31T07:04:14-03:00
#  Version           : 1.0.0
#
#  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
#
#  Copyright(C) 2026 MorningStar Enterprises. Distributed under the MIT License.
# -------------------------------------------------------------------------------------------------------------------------------------------------------------
-->

# Usage and questions

## Prepare the repository

Install [Git](https://git-scm.com/downloads) and, for binary assets, [Git LFS](https://git-lfs.com/). Close the editor and open a terminal in the project folder. Clone an existing repository or run `git init` once for a new project. Check your local identity before the first commit.

```sh
git --version
git status
git config user.name
git config user.email
git lfs version
```

If necessary, set the identity with `git config --local user.name "Your Name"` and `git config --local user.email "you@example.com"`. Review existing hooks before running `git lfs install --local`. For a new LFS project, add the asset rules below before importing content.

## Choose one installation

| Method | Steps |
| --- | --- |
| Prebuilt Win64 | Download a matching archive from [Releases](https://github.com/MorningStar-Enterprises/ue-amethyst-git-plugin/releases), verify its SHA-256 and extract the plugin folder under `<Project>/Plugins/`. Check the engine build ID as well as its version. |
| Source | Clone or extract the desired revision into `<Project>/Plugins/AmethystGitSourceControl/`. Regenerate project files and build your project's **Development Editor** target. See the [compiler notes](Specifications.md) for UE 5.5 and 5.6. |
| Fab | When a listing is available, install the package for your engine through the Epic Games Launcher. Install Git LFS separately and choose its executable in the provider settings. |

For a shared source installation, place the plugin under `Engine/Plugins/Marketplace/AmethystGitSourceControl/` instead. Keep only one copy. The folder should directly contain `AmethystGitSourceControl.uplugin`.

Open **Edit → Plugins → Source Control**, enable **Amethyst Git Source Control** and restart the editor. In the revision control picker select **Git (Amethyst)** on the Amethyst fork or **AmethystGitSourceControl** if your editor displays the provider ID. The built-in provider can remain installed.

## First local submit

1. Open the revision control picker. Confirm **Git Path**, the repository root and the commit identity. Leave locking off in a repository without a remote.
2. Accept the settings. Save a new asset and use **Refresh**. Check the changelist for the new file. If automatic addition is off, mark the file for addition.
3. Select the intended changes, enter a summary and choose **Submit**. Inspect `git log -1 --stat` and `git status --short` in the same project folder.
4. Open **History** on that asset to inspect the committed revision. For a Blueprint, save a second change and compare it to the previous revision before deciding whether to submit.

![A local commit is separate from pushing to a remote.](Art/Images/workflow.svg)

## Configure a shared project

**Local repositories** work before the first commit. With no remotes configured, **Submit** commits locally and **Refresh** reads the working tree. Automatic fetch and LFS locking are disabled. LFS storage remains independent of locking. Restart the editor after adding or removing a remote to refresh the provider settings. An unreachable remote still reports a connection error.

![Local repository settings with the bundled Git LFS client in Unreal Engine 5.9.](Art/Images/settings.png)

### Git and Git LFS

Set **Git Path** to the Git executable if discovery fails. Reconnect after changing settings.

- **GitHub** — Leave **Git LFS Path** empty to use the bundled Git LFS 3.8.1 client. Select an absolute executable path to override it. **Use Bundled** clears the override.
- **Fab** — Install [Git](https://git-scm.com/downloads) and [Git LFS](https://git-lfs.com/) separately. Run `git lfs version` to verify the installation. Locate the client with `where.exe git-lfs` on Windows or `command -v git-lfs` on macOS and Linux. Select that executable in **Git LFS Path** before enabling locking. The Fab package includes no executables. **Clear** removes the configured path.

![The Fab build shows External until you select a Git LFS executable.](Art/Images/settings-external.png)

The selection applies to the plugin's direct LFS operations. Git hooks, clean/smudge filters, terminal commands and other tools use their own Git configuration and environment. For a project that stores assets in LFS, install Git LFS for the command line and run `git lfs install --local` inside that repository. Check existing hooks before changing them.

### Asset locking

The remote must implement the Git LFS locking API. Set the lock username to the owner name reported by the server. Credentials are supplied by Git. Enable LFS locking only after the remote and attributes are ready.

For a new **game repository**, add these rules to the root `.gitattributes` before importing assets. Coordinate any migration of existing assets with the team.

```gitattributes
*.uasset filter=lfs diff=lfs merge=lfs -text lockable
*.umap   filter=lfs diff=lfs merge=lfs -text lockable
```

Verify both patterns with `git check-attr lockable -- "*.uasset" "*.umap"`. Both should report `set`. Use `git lfs locks --verify` to check authenticated ownership. The plugin repository stores its own LFS executables as ordinary Git binaries so a fresh clone can bootstrap the client.

![Lock ownership determines whether editing can proceed.](Art/Images/locking.svg)

## Questions and answers

### Can I work without a remote?

Yes. A local submit creates a commit. Connect a remote when you want to share changes. Check `git remote -v` and `git ls-remote origin` and restart the editor after adding the remote.

### Why is a file still read-only after checkout?

Refresh the provider and compare the server's lock owner with the configured name. A lock held on another workstation can outlive a local permission change. Confirm ownership before touching file permissions. Never force-unlock another contributor's changes without coordinating with them.

### Why is the latest save missing from my commit?

Compare `git diff --name-only` with `git diff --cached --name-only`. A file may have staged changes and additional edits. Check the staged revision before submitting. With partial staging, review the index again after saving in the editor.

### A Blueprint comparison fails. What should I check?

Confirm that Git LFS is installed and authenticated. Check whether the historical object exists on the server. A pointer in Git history alone cannot supply the asset bytes. Preserve local changes before retrying.

### What happens when a move creates a redirector?

The provider checks whether the saved redirector points to the moved asset. Review both paths before committing. Refresh first if another Git client has changed the index.

## Troubleshooting

| Symptom | Check |
| --- | --- |
| Missing module or incompatible version | Remove duplicate plugin installations and rebuild the editor target against the active engine. |
| Remote connection fails | Run `git remote -v` and `git ls-remote origin` as the editor user. Complete authentication outside the editor. |
| Locking is disabled | Verify both attribute patterns, the LFS endpoint and the configured owner. |
| Checkout partially succeeds | Refresh status and compare it with `git lfs locks --verify` before retrying the remaining files. |

Report reproducible problems in [Issues](https://github.com/MorningStar-Enterprises/ue-amethyst-git-plugin/issues). Include the engine build, operating system, Git and LFS versions, reproduction steps and a sanitized log.
