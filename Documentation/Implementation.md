<!--
# -------------------------------------------------------------------------------------------------------------------------------------------------------------
#  File         : Implementation.md
#  Scope        : Amethyst Git Source Control
#  Description  : Trace provider operations through the editor module.
#
#  Author       : MorningStar Enterprises and contributors
#
#  Creation Date     : 2014-05-03T22:42:11+02:00
#  Modification Date : 2026-12-31T06:55:04-03:00
#  Version           : 1.0.0
#
#  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
#
#  Copyright(C) 2026 MorningStar Enterprises. Distributed under the MIT License.
# -------------------------------------------------------------------------------------------------------------------------------------------------------------
-->

# Implementation

## From an editor action to Git

1. FAmethystGitSourceControlModule registers workers and exposes the provider for the module lifetime. See AmethystGitSourceControlModule.cpp for startup and shutdown.
2. FAmethystGitSourceControlProvider converts selections into absolute paths and dispatches the operation. Its cache supplies the file states used by the Content Browser.
3. FAmethystGitSourceControlCommand validates the repository and records cancellation, results and errors. Inspect AmethystGitSourceControlCommand.cpp when a selection is rejected before dispatch.
4. Workers in AmethystGitSourceControlOperations.cpp execute the requested action. AmethystGitProcess.cpp handles the external process. Results return to the provider for cache updates.
5. FAmethystGitSourceControlState describes a file. FAmethystGitSourceControlRevision represents one revision used by History and comparisons.

## Boundaries worth testing

**Repository selection.** A selection outside the project or a registered submodule must never expand into a whole-repository write. The repository helpers group rename operations by worktree and reject cross-repository moves.

**Asset moves.** On UE 5.0–5.8, the Asset Registry captures eligibility before the index entry can disappear. The post-rename callback matches destinations to this frame's observed sources. UE 5.9 takes a snapshot through the AssetTools pre-rename delegate. Both paths require a saved destination and independently check ignore rules.

**Cancellation.** Completion and success are separate. Workers publish a completion state even if cancellation prevents a successful result. UI code should inspect the operation result before displaying success.

**Lock ownership.** Local cache entries drive editor feedback. A remote ownership check protects lock release. Review AmethystGitVerifiedLocks.cpp and AmethystGitLockedFilesCache.cpp together.

## Reading the reference

The generated reference includes internal classes so contributors can trace the call path. Include headers from `Public/` in consumers. Files in `Private/` describe implementation details and can change without maintaining a public interface. The preprocessor view models UE 5.9 with editor support enabled.
