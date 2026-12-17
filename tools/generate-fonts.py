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
for size in (16, 20):
    result = subprocess.run(
        [sys.executable, str(converter), f"FiraBold_{size}", str(size), str(font), "--string", characters],
        check=True, capture_output=True, text=True,
    )
    # Remove the converter's machine-specific command-line comment.
    output = result.stdout
    start, end = output.index("/*"), output.index("*/") + 2
    output = output[:start] + "/* Fira Sans Bold, licensed under assets/fonts/OFL.txt. */" + output[end:]
    (root / f"main/fonts/fira_bold_{size}.h").write_text(output)
