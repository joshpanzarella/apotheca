# The knobs' art (the phone's dials)

**Origin**: the owner's own Shapetaker knob art (the Shapetaker VCV Rack modules, `res/knobs/` there), licensed to
Apotheca by the owner on 2026-12-02. Only the pictures came over: no Rack code.

| PNG | From (Shapetaker `res/knobs/`) | Drawn on |
| --- | --- | --- |
| `vintage_body_*`, `vintage_turn_*`, `vintage_cap_*` | `indicators/vintage_knob_background.svg`, `_rotate.svg`, `_fg.svg` (the house knob) | every ordinary dial (FX's dials) |
| `attenuverter_body_*`, `attenuverter_turn_*`, `attenuverter_cap_*` | `indicators/vintage_attenuverter_background.svg`, `_rotate.svg`, `_fg.svg` | dials turned from the middle (the synths' macros) |

Each layer at 64, 128 and 256 pixels square. Made by `scripts/make-knob-art.py` (cairosvg 2.9, on the desk):

    pip install cairosvg pillow
    python3 scripts/make-knob-art.py /path/to/shapetaker

They are drawn as Rack draws the SVGs, not as a browser does: each gradient one flat colour (its last stop), the
house cap's four off-centre rings left out (not on screen in Rack), everything clipped to the knob's circle. Why and
how they are drawn: `docs/dev/ios.md`, "The knobs' art".
