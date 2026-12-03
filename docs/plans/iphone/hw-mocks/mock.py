#!/usr/bin/env python3
"""Hardware-look mockups for Apotheca's phone layout (plan only, not final art).

Draws the whole 2622 x 1206 canvas: a material faceplate, the bezel and glass round the real
screen (taken from a Simulator still), and the side panel dressed as hardware, in three
directions. Every colour is made from the theme's ten names (a material is grain times a name).

Usage: python3 mock.py REPO SHOTS LEATHER OUT WHAT
  REPO     this repository (for the app's font)
  SHOTS    a folder holding demo-song.png, a 2622 x 1206 phone still (the Simulator's, or --view song --phone)
  LEATHER  the Shapetaker leather, res/panels/panel_background.png in the shapetaker repo (licensed by the owner)
  WHAT     A, B or C (three tracks, BROWN); or full12-<A|B|C>-<BROWN|LATTE> (twelve tracks)
"""
import math
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

W, H = 2622, 1206
SS = 2  # parts drawn at 2x, then scaled down
SCREEN = (150, 3, 1750, 1203)
PX, PY, PS = 1760, 3, 2.5  # the panel's (0,0) and its scale
CORNER = 165
ISLAND = (42, 415, 150, 790)

REPO = sys.argv[1]
SHOTS = sys.argv[2]
LEATHER = sys.argv[3]
OUT = sys.argv[4]
FONT = REPO + "/assets/fonts/routed-gothic-narrow.ttf"

THEMES = {
    "BROWN": dict(bg=(20, 17, 14), panel=(31, 26, 22), panel2=(42, 35, 29), line=(67, 57, 47), text=(224, 213, 191),
                  dim=(143, 131, 112), teal=(111, 191, 163), purple=(154, 118, 176), brass=(201, 161, 90), stop=(196, 84, 70)),
    "LATTE": dict(bg=(234, 214, 234), panel=(240, 226, 241), panel2=(248, 240, 249), line=(170, 140, 180), text=(44, 30, 60),
                  dim=(104, 84, 120), teal=(86, 15, 180), purple=(17, 106, 111), brass=(167, 61, 1), stop=(154, 11, 42)),
}


def mix(a, b, t):
    return tuple(int(round(a[i] + (b[i] - a[i]) * t)) for i in range(3))


def light_theme(t):
    return sum(t["bg"]) > sum(t["text"])


def font(px):
    return ImageFont.truetype(FONT, int(px * SS))


rng = np.random.default_rng(7)


def blur_np(a, r):
    im = Image.fromarray(np.clip((a - a.min()) / (np.ptp(a) + 1e-9) * 255, 0, 255).astype(np.uint8))
    im = im.filter(ImageFilter.GaussianBlur(r))
    b = np.asarray(im).astype(np.float32) / 255.0
    return (b - b.mean()) / (b.std() + 1e-9)


def lighting(strength=0.10):
    # light from the upper left (the Shapetaker prototype's LIGHT_A): brighter there, a little darker lower right
    y, x = np.mgrid[0:H, 0:W].astype(np.float32)
    d = (x / W + y / H) / 2.0
    return 1.0 + strength * (0.5 - d) * 2


# ---------------------------------------------------------------- materials (1x, float RGB)
def mat_leather(t):
    lt = Image.open(LEATHER).convert("L")
    # the tile is portrait; crop a band and scale it so its width covers the canvas
    k = W / lt.width
    band = lt.crop((0, 600, lt.width, 600 + int(H / k) + 2)).resize((W, H), Image.LANCZOS)
    g = np.asarray(band).astype(np.float32)
    g = g / g.mean()
    if light_theme(t):
        g = 1 + (g - 1) * 0.18
        base = np.array(mix(t["bg"], t["line"], 0.25), np.float32)
    else:
        base = np.array(mix(t["bg"], t["panel"], 0.3), np.float32)
    out = base[None, None, :] * g[..., None] * lighting(0.12)[..., None]
    return out


def mat_brushed(t):
    n = rng.normal(size=(H, W)).astype(np.float32)
    # long horizontal streaks: a box blur along x
    k = 241
    c = np.cumsum(np.pad(n, ((0, 0), (k, k)), mode="wrap"), axis=1)
    streak = (c[:, 2 * k:2 * k + W] - c[:, k:k + W]) / k
    streak = (streak - streak.mean()) / streak.std()
    rows = rng.normal(size=(H, 1)).astype(np.float32)
    fine = rng.normal(size=(H, W)).astype(np.float32)
    g = 1 + 0.045 * streak + 0.03 * rows + 0.012 * fine
    if light_theme(t):
        base = np.array(mix(t["bg"], t["line"], 0.35), np.float32)
    else:
        base = np.array(mix(t["panel2"], t["line"], 0.25), np.float32)
    # an anisotropic sheen: a soft horizontal band of light, as brushed metal catches it
    y = np.arange(H, dtype=np.float32)[:, None]
    sheen = 1 + 0.10 * np.exp(-((y - 260) / 260.0) ** 2)
    out = base[None, None, :] * (g * sheen * lighting(0.10))[..., None]
    return out


def mat_wrinkle(t):
    h = blur_np(rng.normal(size=(H, W)).astype(np.float32), 2.2) + 0.6 * blur_np(rng.normal(size=(H, W)).astype(np.float32), 6)
    # light from the upper left: shade by the slope toward it
    shade = (np.roll(h, 1, 0) + np.roll(h, 1, 1) - np.roll(h, -1, 0) - np.roll(h, -1, 1))
    shade = shade / (np.abs(shade).std() + 1e-9)
    g = 1 + (0.045 if light_theme(t) else 0.10) * shade
    if light_theme(t):
        base = np.array(mix(t["bg"], t["line"], 0.2), np.float32)
    else:
        base = np.array(mix(t["bg"], t["panel2"], 0.55), np.float32)
    return base[None, None, :] * (g * lighting(0.10))[..., None]


def wood(t, x0, x1):
    w = x1 - x0
    y, x = np.mgrid[0:H, 0:w].astype(np.float32)
    # grain runs along the cheek: noise that changes slowly down it and quickly across it
    n = rng.normal(size=(H // 90 + 2, w // 10 + 2)).astype(np.float32)
    n = np.asarray(Image.fromarray(n).resize((w, H), Image.BICUBIC))
    n2 = rng.normal(size=(H // 300 + 2, 3)).astype(np.float32)
    n2 = np.asarray(Image.fromarray(n2).resize((w, H), Image.BICUBIC))
    v = np.sin(2 * math.pi * (x / 9.0 + 0.35 * n + 0.9 * n2))
    v2 = np.sin(2 * math.pi * (x / 2.7 + 0.2 * n))
    pores = rng.normal(size=(H, w)).astype(np.float32)
    dark = np.array(mix(t["bg"], t["brass"], 0.22 if not light_theme(t) else 0.55), np.float32)
    lite = np.array(mix(t["bg"], t["brass"], 0.42 if not light_theme(t) else 0.75), np.float32)
    f = (0.5 + 0.28 * v + 0.10 * v2 + 0.06 * pores)[..., None]
    out = dark + (lite - dark) * np.clip(f, 0, 1)
    # rounded edge: darker toward both long edges (a turned cheek)
    e = np.minimum(x, w - 1 - x) / 18.0
    out *= (0.55 + 0.45 * np.clip(e, 0, 1))[..., None]
    return out


# ---------------------------------------------------------------- the parts layer (2x)
class Parts:
    def __init__(self, base=None):
        self.im = base if base is not None else Image.new("RGB", (W * SS, H * SS), (0, 0, 0))
        self.d = ImageDraw.Draw(self.im, "RGBA")
        self.sh = Image.new("L", (W * SS, H * SS), 0)  # cast shadows
        self.shd = ImageDraw.Draw(self.sh)
        self.glow = np.zeros((H, W, 3), np.float32)  # lamps' light (1x), screened over

    def r(self, v):
        return int(round(v * SS))

    def box(self, x0, y0, x1, y1):
        return [self.r(x0), self.r(y0), self.r(x1) - 1, self.r(y1) - 1]

    def rect(self, x0, y0, x1, y1, fill, radius=0, outline=None, width=1):
        self.d.rounded_rectangle(self.box(x0, y0, x1, y1), radius=self.r(radius), fill=fill, outline=outline,
                                 width=self.r(width) if outline else 0)

    def shadow(self, x0, y0, x1, y1, radius=0, dx=4, dy=5, a=170, ellipse=False):
        b = self.box(x0 + dx, y0 + dy, x1 + dx, y1 + dy)
        if ellipse:
            self.shd.ellipse(b, fill=a)
        else:
            self.shd.rounded_rectangle(b, radius=self.r(radius), fill=a)

    def ellipse(self, cx, cy, rx, ry, fill, outline=None, width=1):
        self.d.ellipse(self.box(cx - rx, cy - ry, cx + rx, cy + ry), fill=fill, outline=outline,
                       width=self.r(width) if outline else 0)

    def line(self, pts, fill, width):
        self.d.line([(self.r(x), self.r(y)) for x, y in pts], fill=fill, width=max(1, self.r(width)), joint="curve")

    def text(self, x, y, s, size, fill, anchor="la", spacing=0):
        # letter by letter, so the 1 gets its flag as the app draws it (this face's 1 is a bare stroke)
        f = font(size)
        widths = [f.getlength(ch) / SS + spacing for ch in s]
        total = sum(widths) - spacing
        h, v = anchor[0], anchor[1]
        cx = x - (total if h == "r" else total / 2 if h == "m" else 0)
        for ch, w in zip(s, widths):
            self.d.text((self.r(cx), self.r(y)), ch, font=f, fill=fill, anchor="l" + v)
            if ch == "1":
                bb = self.d.textbbox((self.r(cx), self.r(y)), ch, font=f, anchor="l" + v)
                sx = (bb[0] + bb[2]) / 2
                st = max(2, (bb[2] - bb[0]) * 0.8)
                fl = (bb[3] - bb[1]) * 0.2
                self.d.line([(bb[0] + st * 0.4, bb[1] + st * 0.4), (bb[0] + st * 0.4 - fl * 0.8, bb[1] + fl)], fill=fill, width=int(st))
            cx += w

    def text_w(self, s, size, spacing=0):
        return font(size).getlength(s) / SS + spacing * len(s)

    def recess(self, x0, y0, x1, y1, fill, radius=2, depth=1.0):
        # a window or groove cut into the surface: dark lip top-left (shadowed), light lip bottom-right
        self.rect(x0, y0, x1, y1, (0, 0, 0, int(150 * depth)), radius)
        self.rect(x0 + 1.5, y0 + 1.5, x1, y1, (255, 255, 255, int(20 * depth)), radius)
        self.rect(x0 + 2.5, y0 + 2.5, x1 - 1.5, y1 - 1.5, fill, radius)

    def add_glow(self, cx, cy, color, radius, strength):
        x0, x1 = int(max(0, cx - radius * 3)), int(min(W, cx + radius * 3))
        y0, y1 = int(max(0, cy - radius * 3)), int(min(H, cy + radius * 3))
        y, x = np.mgrid[y0:y1, x0:x1].astype(np.float32)
        g = np.exp(-(((x - cx) ** 2 + (y - cy) ** 2) / (2 * radius * radius))) * strength
        self.glow[y0:y1, x0:x1] += g[..., None] * np.array(color, np.float32)[None, None, :]

    def add_glow_rect(self, x0, y0, x1, y1, color, radius, strength):
        m = Image.new("L", (W, H), 0)
        ImageDraw.Draw(m).rectangle([int(x0), int(y0), int(x1), int(y1)], fill=255)
        m = np.asarray(m.filter(ImageFilter.GaussianBlur(radius))).astype(np.float32) / 255.0
        self.glow += (m * strength)[..., None] * np.array(color, np.float32)[None, None, :]


def screen_blend(base, glow):
    a = np.clip(base / 255.0, 0, 1)
    b = np.clip(glow / 255.0, 0, 1)
    return (1 - (1 - a) * (1 - b)) * 255.0


# ---------------------------------------------------------------- hardware pieces
def screw(p, cx, cy, r, style, t):
    p.shadow(cx - r, cy - r, cx + r, cy + r, dx=2, dy=3, a=200, ellipse=True)
    if style == "brass":
        rim, face, hi = mix(t["brass"], (0, 0, 0), 0.45), t["brass"], mix(t["brass"], (255, 255, 255), 0.45)
    else:
        rim, face, hi = mix(t["dim"], (0, 0, 0), 0.5), mix(t["dim"], t["text"], 0.25), mix(t["text"], (255, 255, 255), 0.5)
    p.ellipse(cx, cy, r, r, rim)
    p.ellipse(cx - 0.6, cy - 0.6, r - 1.6, r - 1.6, face)
    # a highlight toward the light
    p.ellipse(cx - r * 0.35, cy - r * 0.35, r * 0.38, r * 0.30, hi + (110,))
    dark = mix(t["bg"], (0, 0, 0), 0.6)
    if style == "brass":  # slotted, at an angle as screws land
        a = math.radians(28)
        dx, dy = math.cos(a) * r * 0.78, math.sin(a) * r * 0.78
        p.line([(cx - dx, cy - dy), (cx + dx, cy + dy)], dark, r * 0.22)
    elif style == "hex":
        pts = [(cx + r * 0.42 * math.cos(math.radians(60 * i + 10)), cy + r * 0.42 * math.sin(math.radians(60 * i + 10))) for i in range(6)]
        p.d.polygon([(p.r(x), p.r(y)) for x, y in pts], fill=dark)
    else:  # phillips
        for a in (20, 110):
            aa = math.radians(a)
            dx, dy = math.cos(aa) * r * 0.62, math.sin(aa) * r * 0.62
            p.line([(cx - dx, cy - dy), (cx + dx, cy + dy)], dark, r * 0.17)


def lamp(p, cx, cy, r, color, on, t, kind="led"):
    # a lens: unlit it is dark glass tinted by its colour; lit it glows (screened, never added)
    p.ellipse(cx + 0.8, cy + 0.8, r + 1.4, r + 1.4, (0, 0, 0, 140))
    if kind == "jewel":
        p.ellipse(cx, cy, r + 1.6, r + 1.6, mix(t["dim"], t["text"], 0.3))
    if on:
        p.ellipse(cx, cy, r, r, mix(color, (255, 255, 255), 0.15))
        p.ellipse(cx - r * 0.25, cy - r * 0.25, r * 0.45, r * 0.45, mix(color, (255, 255, 255), 0.7))
        p.add_glow(cx, cy, color, r * 1.6, 0.85)
    else:
        p.ellipse(cx, cy, r, r, mix(color, (0, 0, 0), 0.72))
        p.ellipse(cx - r * 0.3, cy - r * 0.3, r * 0.3, r * 0.25, (255, 255, 255, 50))


# ---------------------------------------------------------------- the panel
def L(x, y):
    return PX + x * PS, PY + y * PS


class Style:
    def __init__(self, name, t):
        self.name, self.t = name, t
        if name == "A":
            self.legend = mix(t["text"], t["brass"], 0.25)
            self.screw = "brass"
            self.trim = t["brass"]
        elif name == "B":
            self.legend = mix(t["text"], t["dim"], 0.15)
            self.screw = "hex"
            self.trim = mix(t["dim"], t["text"], 0.35)
        else:
            self.legend = mix(t["text"], t["brass"], 0.12)
            self.screw = "phillips"
            self.trim = mix(t["dim"], t["text"], 0.45)


def legend(p, st, x, y, s, size=12.5, anchor="la"):
    # fixed words are part of the faceplate: printed (A, C) or laser-etched (B)
    X, Y = L(x, y)
    if st.name == "B":
        p.text(X + 1, Y + 1, s, size * PS, (0, 0, 0, 120), anchor=anchor, spacing=2)
    p.text(X, Y, s, size * PS, st.legend, anchor=anchor, spacing=2)


def readout(p, st, x0, y0, x1, y1, s, color, size=11, anchor="right"):
    # changing words live behind glass, in a window cut into the panel
    t = st.t
    X0, Y0 = L(x0, y0)
    X1, Y1 = L(x1, y1)
    if st.name == "A":
        p.rect(X0 - 4, Y0 - 4, X1 + 4, Y1 + 4, mix(t["brass"], (0, 0, 0), 0.35), 6)
        p.rect(X0 - 2.5, Y0 - 2.5, X1 + 2.5, Y1 + 2.5, mix(t["brass"], (255, 255, 255), 0.1), 5)
    p.recess(X0, Y0, X1, Y1, mix(t["bg"], (0, 0, 0), 0.35 if not light_theme(t) else 0.0), 3)
    f = size * PS
    if anchor == "right":
        p.text(X1 - 10, (Y0 + Y1) / 2 + 1, s, f, color, anchor="rm")
    else:
        p.text(X0 + 10, (Y0 + Y1) / 2 + 1, s, f, color, anchor="lm")
    # the glass: a faint diagonal sheen
    p.rect(X0 + 3, Y0 + 3, X0 + (X1 - X0) * 0.45, Y0 + (Y1 - Y0) * 0.42, (255, 255, 255, 14), 2)


def fader_cell(p, st, x, y, name, db, meter, up, held=False):
    t = st.t
    X0, Y0 = L(x, y)
    X1, Y1 = L(x + 68, y + 53)
    # the cell's edge is a light pipe: lit in the cursor's colour for the track up (brass while held)
    pipe = t["brass"] if held else t["teal"]
    p.recess(X0, Y0, X1, Y1, (0, 0, 0, 0), 5, depth=0.55)
    if up or held:
        p.rect(X0, Y0, X1, Y1, None, 5, outline=pipe + (255,), width=3)
        p.add_glow_rect(X0, Y0, X1, Y1, pipe, 6, 0.0)
        for (ax, ay, bx, by) in ((X0, Y0, X1, Y0), (X0, Y1, X1, Y1), (X0, Y0, X0, Y1), (X1, Y0, X1, Y1)):
            p.add_glow_rect(ax, ay, bx, by, pipe, 5, 0.55)
    # the name: on a strip (A: label tape; B: a glass strip; C: an ivory plate)
    sx0, sy0, sx1, sy1 = X0 + 8, Y0 + 8, X1 - 8, Y0 + 40
    if st.name == "A":
        tape = mix(t["text"], t["brass"], 0.15)
        p.shadow(sx0, sy0, sx1, sy1, 1, 2, 3, 150)
        p.rect(sx0, sy0, sx1, sy1, tape, 1)
        p.text(sx0 + 8, (sy0 + sy1) / 2 + 1, name, 10.5 * PS, mix(t["bg"], (0, 0, 0), 0.2), anchor="lm")
    elif st.name == "B":
        p.recess(sx0, sy0, sx1, sy1, mix(t["bg"], (0, 0, 0), 0.4 if not light_theme(t) else 0), 2)
        p.text(sx0 + 8, (sy0 + sy1) / 2 + 1, name, 10.5 * PS, t["teal"] if up else t["text"], anchor="lm")
    else:
        plate = mix(t["text"], t["brass"], 0.1)
        p.shadow(sx0, sy0, sx1, sy1, 4, 2, 3, 150)
        p.rect(sx0, sy0, sx1, sy1, plate, 4)
        p.rect(sx0 + 1, sy0 + 1, sx1 - 1, sy0 + 6, (255, 255, 255, 50), 3)
        p.text(sx0 + 8, (sy0 + sy1) / 2 + 1, name, 10.5 * PS, mix(t["bg"], (0, 0, 0), 0.3), anchor="lm")
    # the slot
    gx0, gx1 = X0 + 16, X1 - 16
    gy = Y0 + 70
    p.recess(gx0 - 3, gy - 5, gx1 + 3, gy + 5, mix(t["bg"], (0, 0, 0), 0.6), 4)
    # 0 dB mark, printed under the slot's far end
    z = gx0 + (gx1 - gx0) * (40 / 46)
    p.line([(z, gy - 13), (z, gy - 8)], st.legend, 2)
    # the meter: a row of lenses under the slot; brass, the top one stop
    n = 12
    for i in range(n):
        lx = gx0 + (gx1 - gx0) * (i + 0.5) / n
        ly = Y1 - 16
        on = (i + 0.5) / n < meter
        col = t["stop"] if i == n - 1 else t["brass"]
        p.rect(lx - 5, ly - 4, lx + 5, ly + 4, (0, 0, 0, 160), 1.5)
        if on:
            p.rect(lx - 4, ly - 3, lx + 4, ly + 3, mix(col, (255, 255, 255), 0.15), 1)
        else:
            p.rect(lx - 4, ly - 3, lx + 4, ly + 3, mix(col, (0, 0, 0), 0.75), 1)
    if meter > 0:
        p.add_glow_rect(gx0, Y1 - 19, gx0 + (gx1 - gx0) * meter, Y1 - 13, t["brass"], 5, 0.35)
    # the cap, where the level stands: it never jumps to a finger
    pos = (db + 40) / 46
    cx = gx0 + (gx1 - gx0) * pos
    lift = 3 if held else 0
    cw, ch = 13, 44
    p.shadow(cx - cw, gy - ch / 2, cx + cw, gy + ch / 2, 3, 4 + lift * 2, 6 + lift * 2, 190 if not held else 140)
    if st.name == "A":  # black bakelite, a brass line
        body, top, mark = mix(t["bg"], (0, 0, 0), 0.5), mix(t["bg"], t["line"], 0.6), t["brass"]
    elif st.name == "B":  # machined aluminium, an etched line
        body, top, mark = mix(t["dim"], (0, 0, 0), 0.35), mix(t["dim"], t["text"], 0.35), mix(t["bg"], (0, 0, 0), 0.4)
    else:  # ivory, a black line
        body, top, mark = mix(t["text"], t["brass"], 0.25), mix(t["text"], (255, 255, 255), 0.2), mix(t["bg"], (0, 0, 0), 0.4)
    cy = gy - lift
    p.rect(cx - cw, cy - ch / 2, cx + cw, cy + ch / 2, body, 4)
    p.rect(cx - cw + 2, cy - ch / 2 + 2, cx + cw - 3, cy + ch / 2 - 4, top, 3)
    # finger grooves, lit edge toward the light
    for k in (-10, 10):
        p.line([(cx - cw + 5, cy + k), (cx + cw - 6, cy + k)], mix(body, (0, 0, 0), 0.4), 2)
        p.line([(cx - cw + 5, cy + k + 2), (cx + cw - 6, cy + k + 2)], (255, 255, 255, 40), 1)
    p.line([(cx - 0.5, cy - ch / 2 + 4), (cx - 0.5, cy + ch / 2 - 6)], mark, 3)


def scope(p, st, x0, y0, x1, y1, wave):
    t = st.t
    X0, Y0 = L(x0, y0)
    X1, Y1 = L(x1, y1)
    if st.name == "A":
        p.shadow(X0 - 8, Y0 - 8, X1 + 8, Y1 + 8, 10, 4, 6, 170)
        p.rect(X0 - 9, Y0 - 9, X1 + 9, Y1 + 9, mix(t["brass"], (0, 0, 0), 0.4), 11)
        p.rect(X0 - 7, Y0 - 7, X1 + 7, Y1 + 7, t["brass"], 9)
        p.rect(X0 - 6, Y0 - 6, X1 + 5, Y1 + 5, mix(t["brass"], (255, 255, 255), 0.25), 8)
        p.rect(X0 - 4, Y0 - 4, X1 + 4, Y1 + 4, mix(t["brass"], (0, 0, 0), 0.25), 7)
    elif st.name == "B":
        p.rect(X0 - 7, Y0 - 7, X1 + 7, Y1 + 7, mix(t["text"], (255, 255, 255), 0.3) + (120,), 8)  # a bright chamfer
        p.rect(X0 - 5, Y0 - 5, X1 + 7, Y1 + 7, (0, 0, 0, 120), 8)
    else:
        p.shadow(X0 - 6, Y0 - 6, X1 + 6, Y1 + 6, 9, 3, 5, 170)
        p.rect(X0 - 7, Y0 - 7, X1 + 7, Y1 + 7, mix(t["dim"], t["text"], 0.5), 10)
        p.rect(X0 - 5, Y0 - 5, X1 + 5, Y1 + 5, mix(t["dim"], (0, 0, 0), 0.2), 9)
    glass = mix(t["bg"], (0, 0, 0), 0.5) if not light_theme(t) else mix(t["text"], t["bg"], 0.1)
    p.recess(X0, Y0, X1, Y1, glass, 6)
    # graticule, faint
    grid = mix(glass, t["teal"], 0.12)
    for i in range(1, 8):
        gx = X0 + (X1 - X0) * i / 8
        p.line([(gx, Y0 + 4), (gx, Y1 - 4)], grid, 1)
    for i in range(1, 4):
        gy = Y0 + (Y1 - Y0) * i / 4
        p.line([(X0 + 4, gy), (X1 - 4, gy)], grid, 1)
    pts = []
    for i, v in enumerate(wave):
        pts.append((X0 + 8 + (X1 - X0 - 16) * i / (len(wave) - 1), (Y0 + Y1) / 2 - v * (Y1 - Y0) * 0.38))
    p.line(pts, mix(t["teal"], (255, 255, 255), 0.2), 3)
    for i in range(0, len(pts), 3):
        p.add_glow(pts[i][0], pts[i][1], t["teal"], 5, 0.10)
    # the glass sheen
    p.d.polygon([(p.r(X0 + 6), p.r(Y0 + 6)), (p.r(X0 + (X1 - X0) * 0.55), p.r(Y0 + 6)), (p.r(X0 + (X1 - X0) * 0.30), p.r(Y1 - 6)),
                 (p.r(X0 + 6), p.r(Y1 - 6))], fill=(255, 255, 255, 12))


def song_map(p, st, x0, y0, tracks, scenes, playing, cursor, filled):
    t = st.t
    cellw = (292 - 26) / max(3, tracks) if tracks > 3 else 40
    cellh = 16
    for s in range(scenes):
        X, Y = L(x0 - 18, y0 + s * cellh)
        num_col = t["purple"] if s == playing else st.legend
        p.text(X + 8, Y + cellh * PS / 2, str(s + 1), 11 * PS, num_col, anchor="lm")
        for k in range(tracks):
            a0, b0 = L(x0 + k * cellw, y0 + s * cellh)
            a1, b1 = L(x0 + (k + 1) * cellw, y0 + (s + 1) * cellh)
            a0, b0, a1, b1 = a0 + 3, b0 + 3, a1 - 3, b1 - 3
            p.rect(a0 - 1.5, b0 - 1.5, a1 + 1.5, b1 + 1.5, (0, 0, 0, 160), 3)
            has = (s, k) in filled
            if s == playing and has:
                col = t["purple"]
                p.rect(a0, b0, a1, b1, mix(col, (255, 255, 255), 0.2), 2)
                p.rect(a0 + 2, b0 + 2, a1 - 2, b0 + 7, (255, 255, 255, 70), 2)
                p.add_glow_rect(a0, b0, a1, b1, col, 7, 0.45)
            elif has:
                col = mix(t["line"], t["text"], 0.35)
                p.rect(a0, b0, a1, b1, mix(col, (0, 0, 0), 0.25), 2)
                p.rect(a0 + 2, b0 + 2, a1 - 2, b0 + 6, (255, 255, 255, 25), 2)
            else:
                p.rect(a0, b0, a1, b1, mix(t["bg"], (0, 0, 0), 0.4) if not light_theme(t) else mix(t["line"], t["bg"], 0.5), 2)
                p.rect(a0 + 2, b0 + 2, a0 + 12, b0 + 6, (255, 255, 255, 30), 2)
            if (s, k) == cursor:
                p.rect(a0 - 3, b0 - 3, a1 + 3, b1 + 3, None, 3, outline=t["teal"] + (255,), width=3)
                for (ax, ay, bx, by) in ((a0, b0, a1, b0), (a0, b1, a1, b1), (a0, b0, a0, b1), (a1, b0, a1, b1)):
                    p.add_glow_rect(ax, ay, bx, by, t["teal"], 4, 0.45)


def toggle(p, st, cx, cy, throw, held, scale=1.0, lamp_on=False, label=None, finger=None):
    """A bat-lever toggle seen from the front. throw: -1 down (rest), +1 up; between, the lever leans to the viewer."""
    t = st.t
    s = scale
    # the hex nut and washer
    p.shadow(cx - 22 * s, cy - 22 * s, cx + 22 * s, cy + 22 * s, dx=3 * s, dy=4 * s, a=190, ellipse=True)
    p.ellipse(cx, cy, 22 * s, 22 * s, mix(t["dim"], (0, 0, 0), 0.35))
    p.ellipse(cx - 1 * s, cy - 1 * s, 20 * s, 20 * s, mix(t["dim"], t["text"], 0.25))
    hexp = [(cx + 15 * s * math.cos(math.radians(60 * i)), cy + 15 * s * math.sin(math.radians(60 * i))) for i in range(6)]
    p.d.polygon([(p.r(x), p.r(y)) for x, y in hexp], fill=mix(t["dim"], t["text"], 0.45))
    p.ellipse(cx, cy, 9 * s, 9 * s, mix(t["dim"], (0, 0, 0), 0.55))
    if held:  # grabbed: a brass ring round the bushing says the switch is in hand
        p.ellipse(cx, cy, 26 * s, 26 * s, None, outline=t["brass"] + (255,), width=3 * s)
        p.add_glow(cx, cy, t["brass"], 22 * s, 0.25)
    # the lever: its tip's distance from the centre is sin of its tilt; at the middle it points at you
    ang = throw * 24.0  # degrees from straight out
    tipd = math.sin(math.radians(ang)) * 46 * s
    tip = (cx, cy - tipd)
    lever = mix(t["dim"], t["text"], 0.55)
    p.shadow(cx - 7 * s, min(cy, tip[1]) - 7 * s, cx + 7 * s, max(cy, tip[1]) + 7 * s, 7 * s, 6 * s, 9 * s, 150)
    p.line([(cx, cy), tip], mix(lever, (0, 0, 0), 0.2), 11 * s)
    p.line([(cx - 2 * s, cy), (tip[0] - 2 * s, tip[1])], mix(lever, (255, 255, 255), 0.3), 3 * s)
    rr = (8 + 3 * math.cos(math.radians(ang))) * s
    p.ellipse(tip[0], tip[1], rr, rr * (0.75 + 0.25 * math.cos(math.radians(ang))), mix(lever, (255, 255, 255), 0.1))
    p.ellipse(tip[0] - rr * 0.3, tip[1] - rr * 0.3, rr * 0.35, rr * 0.28, (255, 255, 255, 140))
    if finger is not None:
        fx, fy = finger
        p.ellipse(fx, fy, 38 * s, 46 * s, (255, 255, 255, 38), outline=(255, 255, 255, 90), width=2 * s)


def bar_selector(p, st, cx, cy, r, stops, at, labels):
    """The Shapetaker bar selector, as its notes describe it: a flat cap, two scoops, a raised brass bar with a
    small black dot behind its pointing tip (no index line), in an engraved detent arc with the live stop lit."""
    t = st.t
    sweep = 100.0
    angs = [(-sweep / 2 + sweep * i / (stops - 1)) for i in range(stops)]
    for i, a in enumerate(angs):
        rad = math.radians(a - 90)
        ex, ey = cx + math.cos(rad) * (r + 11), cy + math.sin(rad) * (r + 11)
        if i == at:
            lamp(p, ex, ey, 4.2, t["teal"], True, t)
        else:
            p.ellipse(ex, ey, 3, 3, (0, 0, 0, 170))
            p.ellipse(ex + 0.6, ey + 0.6, 2.2, 2.2, mix(st.legend, (0, 0, 0), 0.5))
        lx, ly = cx + math.cos(rad) * (r + 34), cy + math.sin(rad) * (r + 30)
        p.text(lx, ly, labels[i], 8.5 * PS, st.legend, anchor="mm")
    p.shadow(cx - r, cy - r, cx + r, cy + r, dx=4, dy=6, a=200, ellipse=True)
    cap = mix(t["bg"], t["line"], 0.45) if not light_theme(t) else mix(t["text"], t["line"], 0.4)
    p.ellipse(cx, cy, r, r, cap)
    # scoops: dark on the side nearest the light
    for k in (-1, 1):
        a = math.radians(angs[at] - 90 + 90 * k)
        sx, sy = cx + math.cos(a) * r * 0.55, cy + math.sin(a) * r * 0.55
        p.ellipse(sx, sy, r * 0.28, r * 0.28, mix(cap, (0, 0, 0), 0.25))
        p.ellipse(sx + r * 0.05, sy + r * 0.05, r * 0.22, r * 0.22, mix(cap, (255, 255, 255), 0.06))
    a = math.radians(angs[at] - 90)
    bx, by = math.cos(a) * r * 0.98, math.sin(a) * r * 0.98
    p.line([(cx - bx + 3, cy - by + 4), (cx + bx + 3, cy + by + 4)], (0, 0, 0, 120), r * 0.34)
    p.line([(cx - bx, cy - by), (cx + bx, cy + by)], mix(t["brass"], (0, 0, 0), 0.25), r * 0.30)
    p.line([(cx - bx - 1.5, cy - by - 1.5), (cx + bx - 1.5, cy + by - 1.5)], mix(t["brass"], (255, 255, 255), 0.2), r * 0.16)
    # the dot, 0.95 of the bar's width back from the pointing tip
    bw = r * 0.30
    dx, dy = cx + math.cos(a) * (r * 0.98 - 0.95 * bw), cy + math.sin(a) * (r * 0.98 - 0.95 * bw)
    p.ellipse(dx, dy, 0.22 * bw, 0.22 * bw, (10, 8, 6))


def button(p, st, x0, y0, x1, y1, pressed, color, on):
    t = st.t
    d = 3 if pressed else 0
    p.recess(x0 - 6, y0 - 6, x1 + 6, y1 + 6, mix(t["bg"], (0, 0, 0), 0.5), 6)
    if not pressed:
        p.shadow(x0, y0, x1, y1, 5, 5, 7, 200)
    cap = mix(t["bg"], t["line"], 0.55) if st.name != "C" else mix(t["text"], t["brass"], 0.25)
    if st.name == "B":
        cap = mix(t["dim"], (0, 0, 0), 0.3)
    p.rect(x0 + d, y0 + d, x1 + d, y1 + d, mix(cap, (0, 0, 0), 0.35), 5)
    p.rect(x0 + d, y0 + d, x1 + d - 3, y1 + d - 3, cap, 5)
    p.rect(x0 + d + 3, y0 + d + 3, x1 + d - 8, y0 + d + 9, (255, 255, 255, 30), 3)
    # the lamp in the cap
    lamp(p, (x0 + x1) / 2 + d, y0 + d + (y1 - y0) * 0.38, 7, color, on, t)
    # the play mark, printed
    mx, my = (x0 + x1) / 2 + d, y0 + d + (y1 - y0) * 0.72
    tri = [(mx - 8, my - 9), (mx - 8, my + 9), (mx + 10, my)]
    ink = mix(t["bg"], (0, 0, 0), 0.3) if st.name == "C" else st.legend
    p.d.polygon([(p.r(x), p.r(y)) for x, y in tri], fill=ink)


def wave(n=160, kind="drums"):
    r = np.random.default_rng(3)
    x = np.linspace(0, 1, n)
    if kind == "drums":
        return 0.25 * np.sin(x * 80) * (0.6 + 0.4 * np.sin(x * 9)) + 0.12 * r.normal(size=n)
    return 0.5 * np.sin(x * 21)


# ---------------------------------------------------------------- the whole canvas
def faceplate(direction, t):
    if direction == "A":
        m = mat_leather(t)
    elif direction == "B":
        m = mat_brushed(t)
    else:
        m = mat_wrinkle(t)
        m[:, :118] = wood(t, 0, 118)
        m[:, W - 96:] = wood(t, W - 96, W)
    return m


def draw_canvas(direction, t, screen_img, tracks, songinfo, extras=True, panel_only=False):
    st = Style(direction, t)
    m = faceplate(direction, t)
    p0 = Parts()
    build(p0, st, t, direction, tracks, songinfo, extras)
    sh = p0.sh.filter(ImageFilter.GaussianBlur(7 * SS)).resize((W, H), Image.LANCZOS)
    sha = np.asarray(sh).astype(np.float32)[..., None] / 255.0
    base = m * (1 - 0.75 * sha)
    big = Image.fromarray(np.clip(base, 0, 255).astype(np.uint8), "RGB").resize((W * SS, H * SS), Image.BICUBIC)
    p = Parts(big)
    build(p, st, t, direction, tracks, songinfo, extras)
    base = np.asarray(p.im.resize((W, H), Image.LANCZOS)).astype(np.float32)
    sx0, sy0, sx1, sy1 = SCREEN
    return finish(base, p, screen_img)


def build(p, st, t, direction, tracks, songinfo, extras):

    # the bezel round the screen: only the sides have room (the screen is 1200 of the 1206 rows)
    sx0, sy0, sx1, sy1 = SCREEN
    if direction == "A":
        p.shadow(sx0 - 18, sy0 - 6, sx1 + 18, sy1 + 6, 6, 5, 6, 200)
        p.rect(sx0 - 18, sy0 - 6, sx1 + 18, sy1 + 6, mix(t["brass"], (0, 0, 0), 0.45), 10)
        p.rect(sx0 - 16, sy0 - 5, sx1 + 15, sy1 + 4, t["brass"], 9)
        p.rect(sx0 - 14, sy0 - 4, sx1 + 13, sy1 + 3, mix(t["brass"], (255, 255, 255), 0.25), 8)
        p.rect(sx0 - 11, sy0 - 3, sx1 + 11, sy1 + 3, mix(t["brass"], (0, 0, 0), 0.3), 7)
    elif direction == "B":
        p.rect(sx0 - 16, sy0 - 6, sx1 + 16, sy1 + 6, mix(t["text"], (255, 255, 255), 0.3) + (150,), 6)
        p.rect(sx0 - 13, sy0 - 4, sx1 + 16, sy1 + 6, (0, 0, 0, 170), 6)
    else:
        p.shadow(sx0 - 16, sy0 - 6, sx1 + 16, sy1 + 6, 6, 4, 5, 180)
        p.rect(sx0 - 16, sy0 - 6, sx1 + 16, sy1 + 6, mix(t["dim"], t["text"], 0.45), 9)
        p.rect(sx0 - 13, sy0 - 4, sx1 + 13, sy1 + 4, mix(t["dim"], (0, 0, 0), 0.3), 8)
    p.rect(sx0 - 3, sy0 - 2, sx1 + 3, sy1 + 2, (0, 0, 0, 255), 4)

    # screws: in the island's margin and beyond the panel, clear of the rounded corners
    for (x, y) in ((70, 230), (70, 976), (2566, 230), (2566, 976)):
        if direction == "C":
            continue
        screw(p, x, y, 17, st.screw, t)
    if direction == "C":  # the cheeks are held by screws into the faceplate's edge
        for (x, y) in ((2512 - 0, 60 + 70), (2512, 1076)):
            pass

    # ---- the side panel (logical 300 x 480 at 2.5)
    n = len(tracks)
    rows = (n + 3) // 4
    legend(p, st, 8, 8, "LEVELS")
    up = songinfo["up"]
    readout(p, st, 120, 6, 292, 25, "%s  %s" % (tracks[up][0].replace("PHZD", "PHAZED").replace("DRUM", "DRUMS"), songinfo["updb"]),
            t["text"])
    for i, (name, db, meter) in enumerate(tracks):
        r_, c_ = divmod(i, 4)
        fader_cell(p, st, 8 + c_ * 71.3, 30 + r_ * 56, name, db, meter, i == up, held=(i == songinfo.get("held", -1)))
    y = 30 + rows * 56 + 6
    legend(p, st, 8, y, "SCOPE")
    readout(p, st, 150, y - 2, 292, y + 17, tracks[up][0].replace("PHZD", "PHAZED").replace("DRUM", "DRUMS"), t["text"])
    scope(p, st, 10, y + 26, 290, y + 86, wave())
    y += 100
    legend(p, st, 8, y, "SONG")
    readout(p, st, 150, y - 2, 292, y + 17, "SCENE %d OF %d" % (songinfo["scene"] + 1, songinfo["scenes"]), t["text"])
    song_map(p, st, 26, y + 26, n, songinfo["scenes"], songinfo["playing"], songinfo["cursor"], songinfo["filled"])

    if extras:
        # a proposed strip: one of each kind of control (examples, not decided)
        X0, Y0 = L(8, 392)
        X1, _ = L(292, 392)
        p.line([(X0, Y0), (X1, Y0)], (0, 0, 0, 150), 2)
        p.line([(X0, Y0 + 2), (X1, Y0 + 2)], (255, 255, 255, 25), 1.5)
        bx, by = L(18, 404)
        button(p, st, bx, by, bx + 80, by + 92, False, t["purple"], songinfo["play"])
        legend(p, st, 34, 455, "PLAY", 10, "ma")
        tx, ty = L(124, 428)
        legend(p, st, 124, 400, "ON", 8.5, "ma")
        legend(p, st, 124, 445, "OFF", 8.5, "ma")
        toggle(p, st, tx, ty, -1, False)
        lx, ly = L(148, 428)
        lamp(p, lx, ly, 8, t["stop"], False, t, "jewel" if direction == "C" else "led")
        legend(p, st, 134, 459, "WRITE", 10, "ma")
        sx, sy = L(232, 432)
        bar_selector(p, st, sx, sy, 40, 3, 0, ["TRACK", "MASTER", "IN"])
        legend(p, st, 232, 459, "SCOPE", 10, "ma")



def finish(base, p, screen_img):
    sx0, sy0, sx1, sy1 = SCREEN
    # the real screen, then glass over it
    scr = np.asarray(screen_img.convert("RGB")).astype(np.float32)
    base[sy0:sy1, sx0:sx1] = scr[sy0:sy1, sx0:sx1]
    gy, gx = np.mgrid[sy0:sy1, sx0:sx1].astype(np.float32)
    u, v = (gx - sx0) / (sx1 - sx0), (gy - sy0) / (sy1 - sy0)
    sheen = np.clip(1 - np.abs((u * 0.9 + v * 0.6) - 0.35) / 0.18, 0, 1) * 0.035
    edge = np.exp(-(gx - sx0) / 14.0) * 0.30 + np.exp(-(gy - sy0) / 10.0) * 0.20
    region = base[sy0:sy1, sx0:sx1]
    region = region * (1 - edge[..., None]) + (255 - region) * sheen[..., None] * 0.9
    base[sy0:sy1, sx0:sx1] = region
    base = screen_blend(base, p.glow * 255.0 / 255.0)
    img = Image.fromarray(np.clip(base, 0, 255).astype(np.uint8), "RGB")
    # the phone's own edge and island
    mask = Image.new("L", (W * SS, H * SS), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, W * SS - 1, H * SS - 1], radius=CORNER * SS, fill=255)
    mask = mask.resize((W, H), Image.LANCZOS)
    out = Image.new("RGB", (W, H), (0, 0, 0))
    out.paste(img, (0, 0), mask)
    isl = Image.new("L", (W * SS, H * SS), 0)
    ImageDraw.Draw(isl).rounded_rectangle([ISLAND[0] * SS, ISLAND[1] * SS, ISLAND[2] * SS, ISLAND[3] * SS], radius=54 * SS, fill=255)
    out.paste((0, 0, 0), (0, 0), isl.resize((W, H), Image.LANCZOS))
    return out


TRACKS3 = [("1 DRUM", -2, 0.62), ("2 PHZD", 0, 0.42), ("3 PHZD", 0, 0.30)]
SONG3 = dict(up=0, updb="-2 DB", scene=0, scenes=3, playing=2, cursor=(0, 0), play=True,
             filled={(s, k) for s in range(3) for k in range(3)})
TRACKS12 = [("1 DRUM", -2, 0.62), ("2 PHZD", 0, 0.42), ("3 PHZD", 0, 0.30), ("4 PHZD", 0, 0.0), ("5 JAX", -4, 0.0),
            ("6 DRUM", -1, 0.0), ("7 PHZD", 0, 0.18), ("8 JAX", -6, 0.0), ("9 DRUM", 0, 0.0), ("10 PHZD", -3, 0.0),
            ("11 JAX", 0, 0.0), ("12 DRU", 3, 0.0)]
SONG12 = dict(up=0, updb="-2 DB", scene=0, scenes=3, playing=0, cursor=(0, 0), play=True, held=11,
              filled={(s, k) for s in range(3) for k in range(3)} | {(0, 6)})

if __name__ == "__main__":
    what = sys.argv[5]
    shot = Image.open(SHOTS + "/demo-song.png")
    if what in ("A", "B", "C"):
        draw_canvas(what, THEMES["BROWN"], shot, TRACKS3, SONG3).save(OUT)
    elif what.startswith("full12-"):
        d, th = what.split("-")[1], what.split("-")[2]
        draw_canvas(d, THEMES[th], shot, TRACKS12, SONG12).save(OUT)
