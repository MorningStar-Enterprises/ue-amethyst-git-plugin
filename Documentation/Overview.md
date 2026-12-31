<!--
# -------------------------------------------------------------------------------------------------------------------------------------------------------------
#  File         : Overview.md
#  Scope        : Amethyst Git Source Control
#  Description  : Introduce the provider and its documentation.
#
#  Author       : MorningStar Enterprises and contributors
#
#  Creation Date     : 2014-05-03T22:42:11+02:00
#  Modification Date : 2026-12-30T05:06:14-03:00
#  Version           : 1.0.0
#
#  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
#
#  Copyright(C) 2026 MorningStar Enterprises. Distributed under the MIT License.
# -------------------------------------------------------------------------------------------------------------------------------------------------------------
-->

# About the plugin

Amethyst Git Source Control brings Git staging, asset history and optional Git LFS locking into Unreal Editor. You can start a project in a local repository before its first commit and connect a team remote later.

MorningStar Enterprises maintains this fork of [Project Borealis UEGitPlugin](https://github.com/ProjectBorealis/UEGitPlugin), itself based on [Sébastien Rombauts’ plugin](https://github.com/SRombauts/UEGitPlugin). We thank both projects and their contributors for the foundations of this integration.

- Review staged changes separately from edits in the working tree.
- Inspect Blueprint history and compare revisions backed by Git LFS.
- Move assets in batches while respecting Git ignore rules and the editor's automatic addition preference.
- Check lock ownership and release unchanged locks without discarding local edits.

![Changes move from the working tree to the index, then to a commit.](Art/Images/workflow.svg)

## Where to start

- [Usage and questions](Usage.md) walks through a first local submit and a shared LFS checkout.
- [Technical specifications](Specifications.md) compares the providers and explains the measurements.
- [Implementation](Implementation.md) follows an operation through the C++ classes.

The **Classes** and **Files** tabs open the generated reference. Search for `FAmethystGitSourceControlProvider` to find the editor entry points.

## License and branding

The plugin code and documentation text are available under the MIT license. The MIT license grants no trademark rights in the names **Amethyst**, **MorningStar** or **MorningStar Enterprises**, or in their logos. The logos, wordmarks and plugin icon are excluded from the MIT license. © 2026 MorningStar Enterprises. All rights reserved for this artwork.

## Contact

For sponsorship and business inquiries, contact [business@morningstarint.com](mailto:business@morningstarint.com). Use [GitHub Discussions](https://github.com/MorningStar-Enterprises/ue-amethyst-git-plugin/discussions) for public workflow questions.
