#!/usr/bin/env python3
"""The dials' art for the phone (docs/dev/ios.md, "The knobs' art"): the owner's Shapetaker knob layers, made PNG.

Run on the desk when the art changes; the PNGs are committed (the iOS build cannot run this).

    pip install cairosvg pillow
    python3 scripts/make-knob-art.py /path/to/shapetaker

Each knob is three layers of one size, stacked as Shapetaker's SvgKnob stacks them: the body (still), the turning
layer (turned about its middle) and the cap (still, on top). Each layer is written at 64, 128 and 256 pixels square
(assets/knobs/<knob>_<layer>_<size>.png): the app takes the smallest one at least as big as it draws, so the GPU never
shrinks a picture by more than two (bilinear, no mipmaps).

Drawn as Rack draws it, not as a browser does: Rack 2.6 fills a gradient with ONE colour, its last stop
(Shapetaker's docs/dev/panels.md, measured from a screenshot), so each gradient is made that flat colour here. The
house knob's cap carries four rings whose arcs are written with their two ends one above the other: drawn properly
they are two grey lobes off to the top left; in Rack they are not on screen (the same note), so they are left out.
Everything is clipped to the knob's own circle (the body's sheen paints past it at about 10%: a faint square behind
each knob on a dark ground; Shapetaker's render_module.py does the same).
"""
import io
import os
import re
import sys
import xml.etree.ElementTree as ET

import cairosvg
from PIL import Image, ImageDraw

SIZES = (64, 128, 256)
# name in Apotheca -> (the three layer files under res/knobs/, body / turning / cap)
KNOBS = {
    "vintage": ("indicators/vintage_knob_background.svg", "indicators/vintage_knob_rotate.svg", "indicators/vintage_knob_fg.svg"),
    "attenuverter": ("indicators/vintage_attenuverter_background.svg", "indicators/vintage_attenuverter_rotate.svg",
                     "indicators/vintage_attenuverter_fg.svg"),
}
LAYERS = ("body", "turn", "cap")
# The cap's rings drawn off centre (see above): their fills.
LEFT_OUT = {"url(#gKL)", "url(#gKD)", "url(#gCD)", "url(#gCL)"}

SVG = "{http://www.w3.org/2000/svg}"


def style_of(el):
    out = {}
    for part in (el.get("style") or "").split(";"):
        if ":" in part:
            k, v = part.split(":", 1)
            out[k.strip()] = v.strip()
    return out


def stop_paint(stop):
    s = style_of(stop)
    colour = s.get("stop-color", stop.get("stop-color", "#000000"))
    opacity = float(s.get("stop-opacity", stop.get("stop-opacity", "1")))
    return colour, opacity


def flatten(svg_text):
    """The SVG as Rack draws it: every gradient one flat colour, its last stop."""
    root = ET.fromstring(svg_text)
    grads = {}
    for g in root.iter():
        if g.tag in (SVG + "linearGradient", SVG + "radialGradient"):
            stops = [s for s in g if s.tag == SVG + "stop"]
            if stops:
                grads[g.get("id")] = stop_paint(stops[-1])
    for g in list(root.iter()):
        if g.tag in (SVG + "linearGradient", SVG + "radialGradient") and g.get("id") not in grads:
            href = g.get("{http://www.w3.org/1999/xlink}href") or g.get("href")
            if href and href[1:] in grads:
                grads[g.get("id")] = grads[href[1:]]
    parents = {c: p for p in root.iter() for c in p}
    for el in list(root.iter()):
        s = style_of(el)
        fill = s.get("fill", el.get("fill"))
        if fill in LEFT_OUT:
            parents[el].remove(el)
            continue
        for key in ("fill", "stroke"):
            paint = s.get(key, el.get(key))
            m = re.match(r"url\(#([^)]+)\)", paint or "")
            if not m or m.group(1) not in grads:
                continue
            colour, opacity = grads[m.group(1)]
            el.set(key, colour)
            el.set(key + "-opacity", str(opacity * float(s.get(key + "-opacity", el.get(key + "-opacity", "1")))))
            if key in s:
                del s[key]
            s.pop(key + "-opacity", None)
            el.set("style", ";".join("%s:%s" % kv for kv in s.items()))
    return ET.tostring(root)


def raster(path, size):
    with open(path, "rb") as f:
        flat = flatten(f.read())
    im = Image.open(io.BytesIO(cairosvg.svg2png(bytestring=flat, output_width=size, output_height=size))).convert("RGBA")
    # Clip to the knob's circle: a knob has no corners.
    big = size * 4
    mask = Image.new("L", (big, big), 0)
    ImageDraw.Draw(mask).ellipse([0, 0, big - 1, big - 1], fill=255)
    mask = mask.resize((size, size), Image.LANCZOS)
    alpha = Image.composite(im.split()[3], Image.new("L", (size, size), 0), mask)
    im.putalpha(alpha)
    return im


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    knobs = os.path.join(sys.argv[1], "res", "knobs")
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "knobs")
    os.makedirs(out, exist_ok=True)
    for name, files in KNOBS.items():
        for layer, rel in zip(LAYERS, files):
            for size in SIZES:
                dest = os.path.join(out, "%s_%s_%d.png" % (name, layer, size))
                raster(os.path.join(knobs, rel), size).save(dest, optimize=True)
                print(os.path.relpath(dest))


if __name__ == "__main__":
    main()
