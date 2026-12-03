#!/usr/bin/env python3
"""The true-size sheet (the side panel at the phone's points) and the switch gesture's stages.

Usage: python3 sheets.py REPO SHOTS LEATHER OUTDIR, after mock.py has written full12-A-BROWN.png,
full12-B-BROWN.png, full12-C-BROWN.png and full12-A-LATTE.png into OUTDIR."""
import math
import sys

from PIL import Image, ImageDraw

sys.argv = sys.argv[:5] + ["none"]
import mock  # noqa: E402
from mock import THEMES, Parts, Style, mix, toggle, lamp, font, SS  # noqa: E402

OUTDIR = sys.argv[4]
HW = sys.argv[4] + "/"  # where mock.py wrote the full12-*.png canvases
BG = (24, 22, 20)
SANS = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
INK = (224, 213, 191)
DIM = (143, 131, 112)


def label(d, x, y, s, size, fill=INK, anchor="la"):
    d.text((x, y), s, font=mock.ImageFont.truetype(SANS, size), fill=fill, anchor=anchor)


# ---------------------------------------------------------------- true size
def true_size():
    pt_per_mm = 460 / 3 / 25.4  # the 16 Pro: 460 pixels an inch, 3 pixels a point
    files = [("A  LEATHER AND BRASS", "full12-A-BROWN.png"), ("B  ANODISED METAL", "full12-B-BROWN.png"),
             ("C  PAINTED STEEL, WOOD CHEEKS", "full12-C-BROWN.png"), ("A ON LATTE (a light theme)", "full12-A-LATTE.png")]
    W, H = 1400, 700
    sheet = Image.new("RGB", (W, H), BG)
    d = ImageDraw.Draw(sheet)
    label(d, 30, 24, "THE SIDE PANEL AT THE PHONE'S OWN SIZE: 1 PIXEL HERE = 1 POINT ON THE 16 PRO (3 REAL PIXELS)", 19)
    label(d, 30, 56, "Twelve tracks, track 12's fader held (brass). On a screen of about 150 pixels an inch at 100%, this is the size "
          "in the hand: 41 x 66 mm.", 17, DIM)
    for i, (name, f) in enumerate(files):
        im = Image.open(HW + f).crop((1760, 3, 2510, 1203)).resize((250, 400), Image.LANCZOS)
        x = 30 + i * 300
        sheet.paste(im, (x, 130))
        label(d, x, 100, name, 14)
    # a ruler in mm, at points
    y0 = 560
    x0 = 30
    d.line([(x0, y0), (x0 + 60 * pt_per_mm, y0)], fill=INK, width=1)
    for mm in range(0, 61):
        h = 14 if mm % 10 == 0 else 8 if mm % 5 == 0 else 4
        x = x0 + mm * pt_per_mm
        d.line([(x, y0), (x, y0 + h)], fill=INK, width=1)
        if mm % 10 == 0:
            label(d, x, y0 + 18, str(mm), 13, DIM, "ma")
    label(d, x0, y0 + 40, "mm on the phone", 14, DIM)
    label(d, 30, 640, "A finger is about 44 points (7 mm). A level cell is 57 x 44 points; the switch's nut 15 across, its touch area 44 x 60; "
          "the selector's cap 27.", 17, DIM)
    sheet.save(OUTDIR + "/hw-true-size.png")


# ---------------------------------------------------------------- the switch's stages
def stages():
    t = THEMES["BROWN"]
    st = Style("A", t)
    cols = 5
    cw, ch = 520, 760
    W, H = cols * cw, ch + 520
    big = Image.new("RGB", (W * SS, H * SS), BG)
    # leather in each stage's box, so the part sits on its surface
    m = mock.mat_leather(t)
    leather = Image.fromarray(m.clip(0, 255).astype("uint8"))
    p = Parts(big)
    stages_ = [
        ("1  REST", "OFF. Nothing touches it.", -1.0, False, None, False),
        ("2  HELD", "A finger down and still for 150 ms: the switch is in hand. A brass ring, a light tick.", -1.0, True, (0, 52), False),
        ("3  HALF-THROWN", "The lever follows the finger. It is pointing at you: let go here and it falls back.", -0.05, True, (0, 0), False),
        ("4  THROWN", "Past the middle it snaps over by itself. A firm click; the lamp warms in 35 ms.", 1.0, True, (0, -52), True),
        ("A TAP", "Down and up with no push: nothing changes. The lever stirs and settles, so it says what it is.", -0.86, False, (0, 20), False),
    ]
    for i, (title, words, throw, held, fing, on) in enumerate(stages_):
        x0 = i * cw
        big.paste(leather.crop((200 + i * 300, 200, 200 + i * 300 + cw - 30, 200 + 600)).resize(((cw - 30) * SS, 600 * SS)),
                  ((x0 + 15) * SS, 130 * SS))
        cx, cy = x0 + cw / 2, 130 + 300
        mark_col = st.legend
        p.text(cx, cy - 210, "ON", 30, mark_col, anchor="ma", spacing=3)
        p.text(cx, cy + 180, "OFF", 30, mark_col, anchor="ma", spacing=3)
        toggle(p, st, cx, cy, throw, held, scale=3.0, finger=(cx + fing[0] * 3, cy + fing[1] * 3) if fing else None)
        lamp(p, cx + 120, cy - 120, 16, t["stop"], on, t)
    base = big.resize((W, H), Image.LANCZOS)
    import numpy as np
    arr = mock.screen_blend(np.asarray(base).astype("float32"), p.glow[:H, :W] if p.glow.shape[0] >= H else
                            np.pad(p.glow, ((0, max(0, H - p.glow.shape[0])), (0, max(0, W - p.glow.shape[1])), (0, 0)))[:H, :W])
    out = Image.fromarray(arr.clip(0, 255).astype("uint8"))
    d = ImageDraw.Draw(out)
    label(d, 30, 30, "A SWITCH: PRESS AND HOLD, THEN PUSH IT UP OR DOWN. A TAP NEVER THROWS IT.", 30)
    label(d, 30, 78, "Drawn at 3x its size on the phone (WRITE in the mockups). The pale oval is the finger.", 22, DIM)
    for i, (title, words, *_r) in enumerate(stages_):
        x0 = i * cw + 20
        label(d, x0, 760, title, 26)
        # wrap the words
        line, y = "", 805
        for w in words.split():
            if mock.ImageFont.truetype(SANS, 20).getlength(line + " " + w) > cw - 50:
                label(d, x0, y, line.strip(), 20, DIM)
                line, y = "", y + 30
            line += " " + w
        label(d, x0, y, line.strip(), 20, DIM)
    # the curve: the lever against the finger's travel
    gx0, gy0, gw, gh = 80, 960, 1100, 260
    d.rectangle([gx0, gy0, gx0 + gw, gy0 + gh], outline=(67, 57, 47))
    d.line([(gx0 + gw / 2, gy0), (gx0 + gw / 2, gy0 + gh)], fill=(67, 57, 47))
    pts = []
    for k in range(0, 201):
        u = k / 200  # finger travel 0..1 of the throw
        if u < 0.5:
            v = u * 0.9  # the lever follows, a little behind (the spring)
        else:
            v = 1.0
        pts.append((gx0 + u * gw, gy0 + gh - v * gh))
    d.line(pts[:101], fill=t["brass"], width=4)
    d.line([pts[100], (pts[100][0], gy0)], fill=t["brass"], width=2)
    d.line(pts[101:], fill=t["brass"], width=4)
    back = [(gx0 + u / 100 * gw, gy0 + gh - (u / 100 * 0.9) * gh * (1 - 0)) for u in range(0, 50)]
    label(d, gx0, gy0 + gh + 12, "finger travel: 0", 20, DIM)
    label(d, gx0 + gw / 2, gy0 + gh + 12, "half the throw (12 points)", 20, DIM, "ma")
    label(d, gx0 + gw, gy0 + gh + 12, "the whole throw", 20, DIM, "ra")
    label(d, gx0 - 10, gy0, "up", 20, DIM, "ra")
    label(d, gx0 - 10, gy0 + gh - 20, "down", 20, DIM, "ra")
    label(d, gx0 + gw / 2 + 14, gy0 + 20, "snap: the over-centre spring takes it", 20, t["brass"])
    tx = gx0 + gw + 60
    rows = ["What the finger feels (Taptic Engine):", "  held: a light tick", "  thrown: a firm click (rigid)",
            "  pushed against its end: nothing more", "  a tap: one faint tick, nothing thrown",
            "", "Let go before the middle: it springs back, no change.", "Moved before 150 ms: a swipe, not a grab: nothing.",
            "The Backbone's buttons do what they did before."]
    for k, r in enumerate(rows):
        label(d, tx, gy0 + k * 30, r, 21, INK if k == 0 else DIM)
    out.save(OUTDIR + "/hw-switch-stages.png")


true_size()
stages()
