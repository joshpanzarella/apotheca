# The faceplate's grain (the phone's leather)

**Origin**: the owner's own Shapetaker leather (the Shapetaker VCV Rack modules, `res/panels/panel_background.png`
there, 2048 x 3238), licensed to Apotheca by the owner on 2026-12-02 (the owner chose it for the phone, material A,
on 2026-12-03). Only the picture came over: no Rack code.

| PNG | From | Drawn on |
| --- | --- | --- |
| `leather_grain.png` (1311 x 603, grey) | a band of `panel_background.png` from row 600, scaled so its width covers the phone's canvas (2622 wide), then halved | the phone's faceplate: under the side panel and both margins |

Made by `scripts/make-faceplate-art.py` (Pillow and numpy, on the desk):

    pip install pillow numpy
    python3 scripts/make-faceplate-art.py /path/to/shapetaker

It is grey on purpose: **a material is grain times a theme name** (`docs/plans/iphone-hardware-look.md`, section 1),
so the app multiplies the theme's own colour by it and every theme gets its own leather (pale on a light one). The
grey is normalised to a mean of 128 (the tile is dark, mean about 16: kept so it would have about 30 levels); the app
makes its mean 1 again when it reads it. Why and how it is drawn: `docs/dev/ios.md`, "The faceplate".
