<!--
# -------------------------------------------------------------------------------------------------------------------------------------------------------------
#  File         : CONTRIBUTING.md
#  Scope        : Amethyst Git Source Control
#  Description  : Describe the contribution and review workflow.
#
#  Author       : MorningStar Enterprises and contributors
#
#  Creation Date     : 2014-05-03T22:42:11+02:00
#  Modification Date : 2026-12-30T04:49:57-03:00
#  Version           : 1.0.0
#
#  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
#
#  Copyright(C) 2026 MorningStar Enterprises. Distributed under the MIT License.
# -------------------------------------------------------------------------------------------------------------------------------------------------------------
-->

# Contributing to Amethyst Git Source Control

Start with [planned work](ROADMAP.md) and [open issues](https://github.com/MorningStar-Enterprises/ue-amethyst-git-plugin/issues). Discuss changes to workflows, supported engines or public interfaces before investing in a large patch. One developer maintains the plugin, so a small reproduction is especially useful.

## Reproduce and implement

1. Branch from `dev`. Keep each change focused and write code, comments and documentation in English.
2. Use a disposable project with a local Git repository. A remote is only necessary for remote operations. Use a test endpoint for lock and push tests.
3. Put consumer-facing headers in `Public/`, implementation details in `Private/` and automation tests in `Private/Tests/`. Keep attribution and file headers intact.
4. Document parameters, outputs, state changes and failure behavior. Mention version boundaries where they affect callers.
5. Apply the repository's `.clang-format` and run `git diff --check`.

## Verify the patch

Build the Development Editor target. In Session Frontend, open Automation and run `Amethyst.Git`. Include the editor patch version, OS, compiler, Git and LFS versions, reproduction steps and results in the pull request. For move operations test tracked, staged-only, ignored and untracked assets with automatic addition both on and off. For file boundaries, test projects on the engine drive and another drive.

Run `doxygen Documentation/Doxyfile` from the repository root with Doxygen 1.15.0. Open `Documentation/Generated/html/index.html`, follow the guide links and search for the affected class. Generated HTML stays outside Git. For artwork changes follow [the export guide](Documentation/Art/README.md).

## Submit

Use a short subject such as `fix(status): preserve ignored asset state`. Explain the previous behavior, the user impact and the evidence for the change. Open a pull request against `dev` and link the relevant issue. Remove usernames, credentials, private paths and proprietary assets from attachments. Do not include engine binaries, generated projects or licensed engine source.

## Contact

For sponsorship and business inquiries, contact [business@morningstarint.com](mailto:business@morningstarint.com). Use [GitHub Discussions](https://github.com/MorningStar-Enterprises/ue-amethyst-git-plugin/discussions) for public workflow questions.
