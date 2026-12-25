#!/usr/bin/env python3
"""Run EPDiy's font converter with the glyphs narrowed to 80% of their width."""
import runpy
import sys

import freetype

original_set_size = freetype.Face.set_char_size


def set_condensed_size(face, *args, **kwargs):
    original_set_size(face, *args, **kwargs)
    face.set_transform(freetype.Matrix(round(0.8 * 65536), 0, 0, 65536), freetype.Vector(0, 0))


freetype.Face.set_char_size = set_condensed_size
converter = sys.argv[1]
sys.argv = [converter, *sys.argv[2:]]
runpy.run_path(converter, run_name="__main__")
