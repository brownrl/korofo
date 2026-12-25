#!/usr/bin/env python3
"""Regenerate the bundled EPDiy fonts. Requires freetype-py and the KoRoFo toolchain."""
from pathlib import Path
import os
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
toolchain = Path(os.environ.get("KOROFO_TOOLCHAIN_DIR", root / ".toolchain"))
converter = toolchain / "epdiy-upstream/scripts/fontconvert.py"
font = root / "assets/fonts/FiraSans-Bold.ttf"
characters = "".join(chr(n) for n in [*range(32, 127), *range(160, 0x250), *range(0x2010, 0x2028)])
fonts = [
    ("FiraBold_16", 16, characters, "fira_bold_16.h", False),
    ("FiraBold_20", 20, characters, "fira_bold_20.h", False),
    ("FiraBold_Status24", 24, "0123456789.KM:/- ", "fira_bold_status_24.h", False),
    ("FiraBold_Status24Narrow", 24, "0123456789.KM:/- ", "fira_bold_status_24_narrow.h", True),
    ("FiraBold_PoweredOff", 40, "poweredf", "fira_bold_powered_off.h", False),
]
for name, size, glyphs, filename, condensed in fonts:
    command = [sys.executable]
    if condensed:
        command.append(str(root / "tools/convert-condensed-font.py"))
    command += [str(converter), name, str(size), str(font), "--string", glyphs]
    result = subprocess.run(
        command,
        check=True, capture_output=True, text=True,
    )
    # Remove the converter's machine-specific command-line comment.
    output = result.stdout
    start, end = output.index("/*"), output.index("*/") + 2
    output = output[:start] + "/* Fira Sans Bold, licensed under assets/fonts/OFL.txt. */" + output[end:]
    (root / "main/fonts" / filename).write_text(output)
