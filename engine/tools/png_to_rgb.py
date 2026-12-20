#!/usr/bin/env python3
"""Decode one build-mode PNG to raw RGB bytes for EmbedBuildModeIcons.cmake (requires Pillow)."""

import sys

from PIL import Image


if len(sys.argv) != 3:
    raise SystemExit("usage: png_to_rgb.py SOURCE.png OUTPUT.rgb")
with Image.open(sys.argv[1]) as source:
    image = source.convert("RGB")
if image.size != (24, 24):
    raise SystemExit(f"{sys.argv[1]} must be 24 x 24 pixels")
open(sys.argv[2], "wb").write(image.tobytes())
