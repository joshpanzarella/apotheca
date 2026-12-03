#!/usr/bin/env python3
"""The phone's faceplate grain (docs/dev/ios.md, "The faceplate"): the owner's Shapetaker leather, made a grey grain.

Run on the desk when the art changes; the PNG is committed (the iOS build cannot run this).

    pip install pillow numpy
    python3 scripts/make-faceplate-art.py /path/to/shapetaker

The leather (Shapetaker's res/panels/panel_background.png, 2048 x 3238, licensed to Apotheca by the owner) is a
portrait tile; the phone's canvas is 2622 x 1206 sideways. A band of it is scaled so its width covers the canvas
(as the mockups' script does, docs/plans/iphone/hw-mocks/mock.py), made grey, and written at HALF the canvas's size
(1311 x 603: the grain is soft, and the app scales it up with linear filtering). Its colour is left behind: a
material is GRAIN TIMES A THEME NAME (the plan's section 1), so the app multiplies the theme's own colour by it.

The grey is normalised so its MEAN IS 128 (the app reads value / 128 as the multiplier): the tile is dark (its mean
about 16 of 255), and kept as it is it would have about 30 levels of grey; normalised it keeps the grain's detail.
"""
import os
import sys

import numpy as np
from PIL import Image

W, H = 2622, 1206  # the phone's canvas (app/phone_layout.hpp)
OUT_W, OUT_H = W // 2, H // 2
BAND_TOP = 600  # where the band starts in the tile (the mockups' crop)


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        sys.exit(1)
    tile = Image.open(os.path.join(sys.argv[1], "res", "panels", "panel_background.png")).convert("L")
    k = W / tile.width
    band = tile.crop((0, BAND_TOP, tile.width, BAND_TOP + int(H / k) + 2)).resize((OUT_W, OUT_H), Image.LANCZOS)
    g = np.asarray(band).astype(np.float64)
    g = g / g.mean() * 128.0
    out = Image.fromarray(np.clip(np.round(g), 0, 255).astype(np.uint8), "L")
    here = os.path.dirname(os.path.abspath(__file__))
    path = os.path.join(here, "..", "assets", "faceplate", "leather_grain.png")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    out.save(path, optimize=True)
    a = np.asarray(out).astype(np.float64)
    print("%s: %d x %d, mean %.1f, spread %.1f" % (os.path.normpath(path), OUT_W, OUT_H, a.mean(), a.std()))


if __name__ == "__main__":
    main()
