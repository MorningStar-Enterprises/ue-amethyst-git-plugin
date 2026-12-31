<!--
# -------------------------------------------------------------------------------------------------------------------------------------------------------------
#  File         : README.md
#  Scope        : Amethyst Git Source Control
#  Description  : Describe the editable plugin mark and the Unreal Editor raster asset.
#
#  Author       : MorningStar Enterprises and contributors
#
#  Creation Date     : 2014-05-03T22:42:11+02:00
#  Modification Date : 2026-12-30T06:00:41-03:00
#  Version           : 1.0.0
#
#  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
#
#  Copyright(C) 2026 MorningStar Enterprises. Distributed under the MIT License.
# -------------------------------------------------------------------------------------------------------------------------------------------------------------
-->

# Amethyst Git Source Control artwork

[amethyst.svg](amethyst.svg) is the editable master. Eight solid purple facets frame a second ring of eight gradient facets. The inner facets catch more light than the rim. The Git symbol uses four circular nodes. Two branches split from the bottom node and merge at the top. Preserve the square view box and transparent background when editing the artwork. Keep the artwork self-contained so the editor and web versions match.

Run `python Tools/render_identity.py` with Python 3.10+ and Inkscape installed. Review and commit [the large raster](amethyst.png) and [the editor icon](../../Resources/Icon128.png) alongside the SVG. Unreal Editor expects the icon at that exact path. The identity workflow also exports both sizes as an artifact without committing generated files.

The README and Doxygen reference the SVG directly. The cover pairs this mark with [the MorningStar Enterprises wordmark](morningstar-enterprises.svg), exported from the white full horizontal variant with lettering converted to paths. The diagrams in [Documentation/Art/Images](Images) have their own editable SVG sources.

## Brand assets

The MIT license grants no trademark rights in the names **Amethyst**, **MorningStar** or **MorningStar Enterprises**, or in their logos. The logos, wordmarks and plugin icon are excluded from the MIT license. © 2026 MorningStar Enterprises. All rights reserved for this artwork.

- [Amethyst logo](amethyst.svg) and [PNG export](amethyst.png)
- [MorningStar Enterprises wordmark](morningstar-enterprises.svg)
- [Unreal Editor plugin icon](../../Resources/Icon128.png)

This notice also covers copies embedded in generated documentation. The workflow and locking diagrams remain under the MIT license. For artwork permissions, contact [business@morningstarint.com](mailto:business@morningstarint.com).
