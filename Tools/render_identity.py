# -------------------------------------------------------------------------------------------------------------------------------------------------------------
#  File         : render_identity.py
#  Scope        : Amethyst Git Source Control
#  Description  : Render the editor icon and documentation artwork with Inkscape.
#
#  Author       : MorningStar Enterprises and contributors
#
#  Creation Date     : 2014-05-03T22:42:11+02:00
#  Modification Date : 2026-12-30T04:42:05-03:00
#  Version           : 1.0.0
#
#  Notes : Dates refer to repository paths. See Git history for individual authors and LICENSE.txt for attribution.
#
#  Copyright(C) 2026 MorningStar Enterprises. Distributed under the MIT License.
# -------------------------------------------------------------------------------------------------------------------------------------------------------------

"""Generate raster assets from the single SVG master. Run from any directory."""

from pathlib import Path
import os
import shutil
import struct
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
MASTER = ROOT / "Documentation/Art/amethyst.svg"
OUTPUTS = {128: "Resources/Icon128.png", 512: "Documentation/Art/amethyst.png"}


def render() -> None:
    """Validate both PNG exports before replacing the tracked files."""
    inkscape = shutil.which("inkscape") or str(
        Path(os.environ.get("ProgramFiles", "C:/Program Files")) / "Inkscape/bin/inkscape.com"
    )
    with tempfile.TemporaryDirectory() as temp:
        for size in OUTPUTS:
            png = Path(temp) / f"{size}.png"
            subprocess.run(
                [inkscape, str(MASTER), f"--export-filename={png}", f"--export-width={size}",
                 f"--export-height={size}", "--export-background-opacity=0"],
                check=True,
            )
            header = png.read_bytes()[:26]
            if header[:8] != bytes.fromhex("89504e470d0a1a0a") or struct.unpack(">II", header[16:24]) != (size, size) or header[25] != 6:
                raise ValueError(f"Expected a {size} x {size} RGBA PNG")
        for size, destination in OUTPUTS.items():
            shutil.copyfile(Path(temp) / f"{size}.png", ROOT / destination)


if __name__ == "__main__":
    render()
