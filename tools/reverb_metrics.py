#!/usr/bin/env python3
"""The reverb study's measurements (docs/plans/reverb-quality.md), on the renders of `reverb_study --render DIR`.

    python3 tools/reverb_metrics.py DIR            the tables, printed
    python3 tools/reverb_metrics.py DIR --png      and a spectrogram of each impulse response, DIR/png/*.png

numpy only (PIL for the pictures). Every metric is also run on a reference: Gaussian noise falling away
exponentially, each side its own noise, which is what an ideal late reverb tail is (Schroeder 1962;
Abel and Huang 2006), so each number has its "perfect" beside it.
"""
import os
import struct
import sys

import numpy as np

SR = 48000


def read_wav(path):
    with open(path, "rb") as f:
        data = f.read()
    at = 12
    while at < len(data):
        tag, size = data[at:at + 4], struct.unpack("<I", data[at + 4:at + 8])[0]
        if tag == b"data":
            x = np.frombuffer(data[at + 8:at + 8 + size], dtype="<f4").astype(np.float64)
            return x[0::2].copy(), x[1::2].copy()
        at += 8 + size
    raise ValueError(path)


def db(x, floor=1e-30):
    return 10 * np.log10(np.maximum(x, floor))


# ---- the measures -----------------------------------------------------------------------------------------

def edc_db(x):
    e = np.cumsum((x ** 2)[::-1])[::-1]
    return db(e / e[0])


def rt_from_edc(edc, lo=-5.0, hi=-35.0):
    """RT60 by a straight line through the Schroeder curve from lo to hi dB (T30 by default)."""
    idx = np.where((edc <= lo) & (edc >= hi))[0]
    if len(idx) < 10:
        return float("nan")
    t = idx / SR
    slope = np.polyfit(t, edc[idx], 1)[0]
    return -60.0 / slope if slope < 0 else float("nan")


def band(x, lo, hi):
    """A band of x by zeroing the rest of its spectrum (fine for an impulse response with silence after)."""
    n = 1 << int(np.ceil(np.log2(len(x) * 2)))
    X = np.fft.rfft(x, n)
    f = np.fft.rfftfreq(n, 1 / SR)
    # Raised-cosine edges a sixth of an octave wide, so the band itself does not ring for long.
    w = np.zeros_like(f)
    lo2, hi2 = lo * 2 ** (-1 / 12), hi * 2 ** (1 / 12)
    lo1, hi1 = lo * 2 ** (1 / 12), hi * 2 ** (-1 / 12)
    w[(f >= lo1) & (f <= hi1)] = 1
    m = (f > lo2) & (f < lo1)
    w[m] = 0.5 - 0.5 * np.cos(np.pi * np.log(f[m] / lo2) / np.log(lo1 / lo2))
    m = (f > hi1) & (f < hi2)
    w[m] = 0.5 + 0.5 * np.cos(np.pi * np.log(f[m] / hi1) / np.log(hi2 / hi1))
    return np.fft.irfft(X * w, n)[:len(x)]


OCTAVES = [125, 250, 500, 1000, 2000, 4000, 8000]


def rt_per_octave(x):
    out = []
    for fc in OCTAVES:
        y = band(x, fc / np.sqrt(2), fc * np.sqrt(2))
        e = edc_db(y)
        out.append(rt_from_edc(e, -5, -25) if fc <= 125 else rt_from_edc(e))  # T20 at the bottom: short renders
    return out


def ned(x, win_ms=20.0):
    """Normalised echo density (Abel and Huang 2006): in a sliding window, the share of samples beyond one
    standard deviation, over what Gaussian noise gives (erfc(1/sqrt 2) = 0.3173). 1 = as dense as noise."""
    w = int(win_ms * 1e-3 * SR)
    hop = SR // 1000
    out = []
    win = np.hanning(w)
    win /= win.sum()
    for start in range(0, len(x) - w, hop):
        seg = x[start:start + w]
        sd = np.sqrt(np.sum(win * seg ** 2))
        out.append(np.sum(win * (np.abs(seg) > sd)) / 0.3173 if sd > 0 else 0.0)
    return np.array(out)  # index = ms of the window's start


def onset(x):
    peak = np.max(np.abs(x))
    return int(np.argmax(np.abs(x) > peak * 1e-2))  # first sample within 40 dB of the peak


def envelope_roughness(x, rt):
    """How bumpy the fall is, from 30 ms after the onset down to 40 dB under where it started:
      - sd:      the 5 ms RMS envelope in dB less its slow course (a 100 ms running mean): standard deviation, dB
      - flutter: the same envelope's spectrum from 4 to 60 Hz (a flutter echo, an echo repeating every 17 to
                 250 ms, is a peak there): its highest peak over the median of that range, dB
    Both are also worked out on Gaussian noise falling away (the REFERENCE row): that is the floor."""
    w, hop = int(0.005 * SR), int(0.001 * SR)
    o = onset(x)
    c = np.concatenate([[0], np.cumsum(x ** 2)])
    starts = np.arange(o + int(0.03 * SR), len(x) - w, hop)
    e = (c[starts + w] - c[starts]) / w
    d = 10 * np.log10(np.maximum(e, 1e-40))
    if len(d) < 400:
        return float("nan"), float("nan")
    below = np.where(d < d[:20].mean() - 40)[0]
    # (A tail that falls 40 dB in under 400 ms is taken for 400 ms: until 2026-12-01 it was taken whole, silence and
    # all, and a short room read as lumpy as nothing else: ROOM at SIZE 30% on the 16-line engine, 7.5 dB.)
    d = d[:below[0]] if len(below) and below[0] > 400 else d[:400]
    k = 101
    slow = np.convolve(np.pad(d, k // 2, mode="edge"), np.ones(k) / k, mode="valid")
    r = d - slow
    sd = float(np.std(r))
    n = len(r)
    spec = np.abs(np.fft.rfft((r - r.mean()) * np.hanning(n))) ** 2
    f = np.fft.rfftfreq(n, 0.001)
    m = (f >= 4) & (f <= 60)
    return sd, float(10 * np.log10(np.max(spec[m]) / np.median(spec[m])))


def fine_structure(x, rt):
    """Ringing: the tail from 100 ms on, its fall taken out, as one long spectrum; how far each bin stands off
    the spectrum smoothed over a sixth of an octave. Gaussian noise: a standard deviation of 5.6 dB and its
    99.9th percentile about +8.4 dB. Lasting notes (modes too far apart, or that decay slowly) push both up.
    Also: how many bins in 1/1000 stand 15 dB proud (ringing notes) from 200 Hz to 8 kHz."""
    o = onset(x)
    start = o + int(0.1 * SR)
    seg = x[start:start + int(1.5 * SR)]
    if len(seg) < SR // 2 or not np.isfinite(rt) or rt <= 0:
        return float("nan"), float("nan"), float("nan")
    t = np.arange(len(seg)) / SR
    seg = seg * np.exp(6.9078 * t / rt)
    S = np.abs(np.fft.rfft(seg * np.hanning(len(seg)))) ** 2
    f = np.fft.rfftfreq(len(seg), 1 / SR)
    m = (f > 200) & (f < 8000)
    d = db(S)
    # Smooth: a running mean of power over a sixth of an octave, in log frequency.
    sm = np.zeros_like(S)
    c = np.concatenate([[0], np.cumsum(S)])
    idx = np.arange(len(S))
    lo = np.clip(np.searchsorted(f, f * 2 ** (-1 / 12)), 0, len(S) - 1)
    hi = np.clip(np.searchsorted(f, f * 2 ** (1 / 12)), 1, len(S))
    hi = np.maximum(hi, lo + 1)
    sm = (c[hi] - c[lo]) / (hi - lo)
    r = d[m] - db(sm[m])
    return float(np.std(r)), float(np.percentile(r, 99.9)), float(1000 * np.mean(r > 15))


def icc(l, r, start, end):
    a, b = l[start:end], r[start:end]
    den = np.sqrt(np.sum(a * a) * np.sum(b * b))
    return float(np.sum(a * b) / den) if den > 0 else float("nan")


def reference_ir(rt=2.0, seconds=8.0, seed=1):
    rng = np.random.default_rng(seed)
    t = np.arange(int(seconds * SR)) / SR
    env = np.exp(-6.9078 * t / rt)
    return rng.standard_normal(len(t)) * env * 0.05, rng.standard_normal(len(t)) * env * 0.05


def ir_metrics(l, r):
    m = (l + r) * 0.5
    o = onset(m)
    rt = rt_from_edc(edc_db(m))
    edt = rt_from_edc(edc_db(m), 0, -10)
    n = ned(l)[o * 1000 // SR:]  # from the onset (the first sound within 40 dB of the loudest)
    nm = lambda a, b: float(np.mean(n[a:b])) if len(n) > b else float("nan")
    reach = int(np.argmax(n >= 0.8)) if np.any(n >= 0.8) else -1
    sd, flutter = envelope_roughness(m, rt)
    fsd, fpk, rings = fine_structure(l, rt)
    tail_end = o + int(min(rt, 4.0) * SR * 0.66) if np.isfinite(rt) else o + SR
    e = m ** 2
    c80 = db(np.sum(e[o:o + int(0.08 * SR)]) / max(np.sum(e[o + int(0.08 * SR):]), 1e-30))
    bands = rt_per_octave(m)
    return dict(onset_ms=1000 * o / SR, rt=rt, edt=edt, ned_0_20=nm(0, 20), ned_20_50=nm(20, 50), ned_50_100=nm(50, 100), ned_reach_ms=reach,
                env_sd=sd, flutter=flutter, fine_sd=fsd, fine_pk=fpk, rings=rings,
                icc_early=icc(l, r, o, o + int(0.08 * SR)), icc_tail=icc(l, r, o + int(0.08 * SR), tail_end), c80=c80, bands=bands,
                peak=float(np.max(np.abs(m))), energy=float(np.sum(l * l + r * r)))


def level_metrics(dry, wet):
    rms = lambda x: np.sqrt(np.mean(x ** 2))
    return 20 * np.log10(max(np.max(np.abs(np.concatenate(wet))), 1e-12)), 20 * np.log10(max(rms(np.concatenate(wet)), 1e-12) / rms(dry[0]))


def noise_response(dry, wet):
    """The reverb's steady-state power response to white noise, by octave, in dB against 1 kHz (seconds 1 to 4)."""
    a, b = int(1.0 * SR), int(4.0 * SR)
    x = dry[0][a:b]
    y = (wet[0][a:b] + wet[1][a:b]) * 0.5
    n = 1 << 16
    def psd(s):
        segs = [s[i:i + n] * np.hanning(n) for i in range(0, len(s) - n, n // 2)]
        return np.mean([np.abs(np.fft.rfft(g)) ** 2 for g in segs], axis=0)
    f = np.fft.rfftfreq(n, 1 / SR)
    h = psd(y) / np.maximum(psd(x), 1e-30)
    def at(fc):
        mm = (f >= fc / np.sqrt(2)) & (f < fc * np.sqrt(2))
        return db(np.mean(h[mm]))
    ref = at(1000)
    out = {fc: at(fc) - ref for fc in [31.5, 63, 125, 250, 4000, 8000, 16000]}
    out["sub20"] = db(np.mean(h[(f > 2) & (f < 20)])) - ref
    return out


def sine_metrics(wet):
    """A held 1 kHz sine: how wide the reverb's tone is (Hz holding 90% of its power near 1 kHz), and how much its
    level wanders (50 ms RMS, max - min in dB) from 1.5 to 4 s."""
    a, b = int(1.0 * SR), int(4.0 * SR)
    y = wet[0][a:b]
    S = np.abs(np.fft.rfft(y * np.hanning(len(y)))) ** 2
    f = np.fft.rfftfreq(len(y), 1 / SR)
    m = (f > 900) & (f < 1100)
    p = S[m] / np.sum(S[m])
    order = np.argsort(np.abs(f[m] - 1000))
    width = float(2 * np.abs(f[m][order][np.argmax(np.cumsum(p[order]) >= 0.9)] - 1000))
    w = int(0.05 * SR)
    seg = wet[0][int(1.5 * SR):b]
    e = np.sqrt(np.mean(seg[:len(seg) // w * w].reshape(-1, w) ** 2, axis=1))
    wander = float(20 * np.log10(np.max(e) / max(np.min(e), 1e-20)))
    return width, wander


# ---- BLOOM and SHIMMER's own (2026-12-01) ---------------------------------------------------------------------

def swell_metrics(l, r):
    """BLOOM's swell, from its impulse response: when it is loudest (the centre of the loudest 50 ms of both sides, and
    of a 100 ms running RMS), how far under that the reverb is 50 ms after the click, how long it takes from 20 dB under
    its peak to the peak, and its tail from the peak on (RT60, ringing, bumps, flutter) where the swell is over."""
    e = l * l + r * r
    f = int(0.05 * SR)
    frames = e[:len(e) // f * f].reshape(-1, f).sum(axis=1)
    peak_ms = (np.argmax(frames) + 0.5) * 50.0
    w = int(0.1 * SR)
    c = np.concatenate([[0], np.cumsum(e)])
    run = (c[w:] - c[:-w]) / w
    at = int(np.argmax(run))
    peak2_ms = 1000.0 * (at + w / 2) / SR
    env = db(run / run[at])
    early = float(env[max(int(0.05 * SR) - w // 2, 0)])
    under = np.where(env[:at] < -20.0)[0]
    rise_ms = 1000.0 * (at - under[-1]) / SR if len(under) else float("nan")
    start = at + w // 2
    m = (l + r) * 0.5
    tail = m[start:]
    rt = rt_from_edc(edc_db(tail))
    sd, flutter = envelope_roughness(tail, rt)
    fsd, fpk, _ = fine_structure(l[start:], rt)
    return dict(peak_ms=peak_ms, peak2_ms=peak2_ms, early=early, rise_ms=rise_ms, rt=rt, env_sd=sd, flutter=flutter, fine_sd=fsd, fine_pk=fpk)


def near(x, hz, cents=100):
    """Power within `cents` of hz (both sides of a run, a Hann window)."""
    S = np.abs(np.fft.rfft(x * np.hanning(len(x)))) ** 2
    f = np.fft.rfftfreq(len(x), 1 / SR)
    m = (f > hz * 2 ** (-cents / 1200)) & (f < hz * 2 ** (cents / 1200))
    return float(np.sum(S[m]))


def octave_build(l, r):
    """Half a second of 440 Hz, then the tail: the octave (880) and two (1760) against the note, and an octave down,
    in dB, in the windows 0.5-1, 1-2, 2-3 and 3-5 s."""
    out = []
    for a, b in [(0.5, 1.0), (1.0, 2.0), (2.0, 3.0), (3.0, 5.0)]:
        x, y = l[int(a * SR):int(b * SR)], r[int(a * SR):int(b * SR)]
        base = near(x, 440) + near(y, 440)
        out.append(tuple(db((near(x, hz) + near(y, hz)) / max(base, 1e-30)) for hz in (880, 1760, 220)))
    return out


def octave_grain(l, r, hz=440.0):
    """A held note, seconds 2 to 5: its octave (+- 40 Hz, cut from the spectrum) as an envelope (5 ms RMS): how far
    its level wanders (SD in dB), and its loudest flutter at 10 to 100 Hz (the grains' rate: two 60 ms grains splice
    every 30 ms, 33 Hz) over the median there, in dB; and how much of the octave's power is more than 5 Hz from it
    (sidebands: rough or warbling). How rough a two-grain shifter is depends on the pitch (the grains are in step
    where the note's period divides half a window), so the table averages four notes."""
    out = []
    f8 = 2 * hz
    for x in (l, r):
        y = x[2 * SR:5 * SR]
        n = len(y)
        X = np.fft.rfft(y)
        f = np.fft.rfftfreq(n, 1 / SR)
        X[np.abs(f - f8) > 40] = 0
        h = np.fft.irfft(X, n)
        w = int(0.005 * SR)
        e = np.sqrt(np.mean(h[:n // w * w].reshape(-1, w) ** 2, axis=1))
        d = 20 * np.log10(np.maximum(e, 1e-20))
        k = 41
        slow = np.convolve(np.pad(d, k // 2, mode="edge"), np.ones(k) / k, mode="valid")
        rr = d - slow
        spec = np.abs(np.fft.rfft((rr - rr.mean()) * np.hanning(len(rr)))) ** 2
        fe = np.fft.rfftfreq(len(rr), 0.005)
        mm = (fe >= 10) & (fe <= 100)
        S = np.abs(np.fft.rfft(y * np.hanning(n))) ** 2
        side = np.sum(S[(np.abs(f - f8) > 5) & (np.abs(f - f8) < 60)]) / max(np.sum(S[np.abs(f - f8) < 60]), 1e-30)
        out.append((float(np.std(d)), float(10 * np.log10(np.max(spec[mm]) / np.median(spec[mm]))), float(fe[mm][np.argmax(spec[mm])]), float(db(side))))
    return tuple(float(np.mean([o[i] for o in out])) for i in range(4))


def fold_back(l, r, hz):
    """A steady sine at hz: what the shifter folds back (48 kHz - 2 hz above 12 kHz; for 9 kHz its second octave's
    fold, 48 - 36 = 12 kHz) against the tone, seconds 2 to 4, dB."""
    folded = SR - 2 * hz if hz > 12000 else SR - 4 * hz
    x, y = l[2 * SR:4 * SR], r[2 * SR:4 * SR]
    return db((near(x, folded, 20) + near(y, folded, 20)) / max(near(x, hz, 20) + near(y, hz, 20), 1e-30))


# ---- the other effects --------------------------------------------------------------------------------------

def other_alias(l, f0=4987.0):
    y = l[int(0.5 * SR):int(2.0 * SR)]
    n = len(y)
    win = np.blackman(n)
    S = np.abs(np.fft.rfft(y * win)) ** 2
    f = np.fft.rfftfreq(n, 1 / SR)
    harm = np.zeros_like(f, dtype=bool)
    k = 0
    while k * f0 < SR / 2:
        harm |= np.abs(f - k * f0) < 15
        k += 1
    harm |= f < 15
    total = np.sum(S[harm])
    spur = np.max(S[~harm & (f > 20)])
    return db(np.sum(S[~harm & (f > 20)]) / total), db(spur / np.max(S))


def other_spur(l):
    y = l[int(1.0 * SR):int(4.0 * SR)]
    S = np.abs(np.fft.rfft(y * np.blackman(len(y)))) ** 2
    f = np.fft.rfftfreq(len(y), 1 / SR)
    top = f[np.argmax(S)]
    keep = np.abs(f - top) < 200
    for k in range(1, 24):
        keep |= np.abs(f - k * 1000) < 200
    keep |= f < 20
    return db(np.max(S[~keep]) / np.max(S)), db(np.sum(S[~keep]) / np.sum(S))


def other_hf(dry, wet):
    x, y = dry[0][SR:4 * SR - 1], wet[0][SR:4 * SR - 1]
    n = 1 << 14
    def cs(a, b):
        return np.mean([np.conj(np.fft.rfft(a[i:i + n] * np.hanning(n))) * np.fft.rfft(b[i:i + n] * np.hanning(n)) for i in range(0, len(a) - n, n // 2)], axis=0)
    f = np.fft.rfftfreq(n, 1 / SR)
    Pxx = np.real(cs(x, x))
    Pyy = np.real(cs(y, y))
    def lvl(fc):
        m = (f > fc / 1.2) & (f < fc * 1.2)
        return db(np.mean(Pyy[m]) / np.mean(Pxx[m]))
    ref = lvl(1000)
    return {fc: lvl(fc) - ref for fc in [8000, 12000, 16000, 20000]}


def other_zip(l):
    """The sound above 5 kHz in 5 ms windows: its loudest in the 50 ms after the jump, against the loudest in the
    steady sound before (0.4 to 0.95 s) and after (1.3 to 1.9 s). In dB over the louder steady part."""
    n = len(l)
    X = np.fft.rfft(l)
    f = np.fft.rfftfreq(n, 1 / SR)
    X[f < 5000] = 0
    h = np.fft.irfft(X, n)
    w = int(0.005 * SR)
    def loudest(a, b):
        s = h[int(a * SR):int(b * SR)]
        s = s[:len(s) // w * w].reshape(-1, w)
        return np.max(np.mean(s ** 2, axis=1))
    burst, before, after = loudest(1.0, 1.05), loudest(0.4, 0.95), loudest(1.3, 1.9)
    return db(burst), db(max(before, after)), db(burst) - db(max(before, after, 1e-14))


# ---- the pictures ---------------------------------------------------------------------------------------------

def spectrogram_png(l, path, seconds=3.0, title=""):
    from PIL import Image, ImageDraw
    x = l[:int(seconds * SR)]
    n, hop = 2048, 128
    win = np.hanning(n)
    frames = [np.abs(np.fft.rfft(np.concatenate([x[i:i + n], np.zeros(max(0, i + n - len(x)))]) * win)) for i in range(0, len(x) - n // 2, hop)]
    S = 20 * np.log10(np.maximum(np.array(frames).T, 1e-9))
    S -= S.max()
    f = np.fft.rfftfreq(n, 1 / SR)
    height, width = 360, S.shape[1]
    rows = np.geomspace(30, 20000, height)[::-1]
    img = np.zeros((height, width))
    for y, fr in enumerate(rows):
        img[y] = S[np.argmin(np.abs(f - fr))]
    v = np.clip((img + 90) / 90, 0, 1)
    rgb = np.stack([np.clip(3 * v - 1.2, 0, 1), np.clip(3 * v - 0.6, 0, 1) * 0.9, np.clip(1.6 * v, 0, 1) * (1 - np.clip(3 * v - 2, 0, 1) * 0.6)], axis=-1)
    im = Image.fromarray((rgb * 255).astype(np.uint8)).resize((900, height))
    d = ImageDraw.Draw(im)
    for hz in [100, 1000, 10000]:
        y = int(np.argmin(np.abs(rows - hz)))
        d.line([(0, y), (12, y)], fill=(255, 255, 255))
        d.text((14, y - 6), f"{hz} Hz", fill=(255, 255, 255))
    for s in range(int(seconds) + 1):
        xx = int(s / seconds * 899)
        d.line([(xx, height - 10), (xx, height)], fill=(255, 255, 255))
        d.text((min(xx + 3, 870), height - 22), f"{s} s", fill=(255, 255, 255))
    d.text((40, 6), title + "   (90 dB range, log frequency)", fill=(255, 255, 255))
    im.save(path)


# ---- the tables -----------------------------------------------------------------------------------------------

SUBJECTS = ["room_default", "room_size0", "room_size30", "room_size100", "room_damp0", "room_damp100", "hall_default", "hall_size0", "hall_size20",
            "hall_size100", "hall_tone0", "hall_tone80", "hall_tone100", "hall_decay6s", "plate_default", "spring_default", "bloom_default",
            "shimmer_default", "bloom_b0", "bloom_b40", "bloom_b80", "bloom_b100", "bloom_decay8s", "shimmer_s0", "shimmer_s100",
            "shimmer_bright", "shimmer_decay8s", "cand_hall16", "cand_room16", "cand_hall8"]


def main():
    d = sys.argv[1]
    png = "--png" in sys.argv
    global SUBJECTS
    SUBJECTS = [s for s in SUBJECTS if os.path.exists(os.path.join(d, s + "_ir.wav"))]  # (a render of some of them: --render DIR NAME...)
    W = lambda name: read_wav(os.path.join(d, name + ".wav"))
    rows = {}
    ref = reference_ir()
    rows["REFERENCE (noise, 2 s)"] = ir_metrics(*ref)
    for s in SUBJECTS:
        rows[s] = ir_metrics(*W(s + "_ir"))
    print("IMPULSE RESPONSES (wet only, a centred click)")
    print(f"{'':24} {'onset':>6} {'RT60':>5} {'EDT':>5} {'NED':>5} {'NED':>5} {'NED':>5} {'to.8':>5} {'envSD':>5} {'flut':>5} {'fineSD':>6} {'fine99.9':>8} {'rings':>5} {'ICCe':>5} {'ICCt':>5} {'C80':>6}")
    print(f"{'':24} {'ms':>6} {'s':>5} {'s':>5} {'0-20':>5} {'20-50':>5} {'50-100':>5} {'ms':>5} {'dB':>5} {'':>5} {'dB':>6} {'dB':>8} {'/1000':>5} {'':>5} {'':>5} {'dB':>6}")
    for k, m in rows.items():
        print(f"{k:24} {m['onset_ms']:6.1f} {m['rt']:5.2f} {m['edt']:5.2f} {m['ned_0_20']:5.2f} {m['ned_20_50']:5.2f} {m['ned_50_100']:5.2f} {m['ned_reach_ms']:5d} {m['env_sd']:5.2f} {m['flutter']:5.2f} {m['fine_sd']:6.2f} {m['fine_pk']:8.2f} {m['rings']:5.2f} {m['icc_early']:5.2f} {m['icc_tail']:5.2f} {m['c80']:6.1f}")
    print("\nRT60 BY OCTAVE (s; T30, T20 at 125 Hz), and each band over 1 kHz's")
    print(f"{'':24} " + " ".join(f"{fc:>6}" for fc in OCTAVES) + "   " + " ".join(f"{fc:>5}" for fc in [125, 250, 4000, 8000]))
    for k, m in rows.items():
        b = m["bands"]
        ratio = [b[OCTAVES.index(fc)] / b[3] for fc in [125, 250, 4000, 8000]]
        print(f"{k:24} " + " ".join(f"{v:6.2f}" for v in b) + "   " + " ".join(f"{v:5.2f}" for v in ratio))
    print("\nSTEADY WHITE NOISE IN: the reverb's power by octave, dB against 1 kHz")
    dryn = W("dry_noise")
    print(f"{'':24} {'<20Hz':>6} {'31':>6} {'63':>6} {'125':>6} {'250':>6} {'4k':>6} {'8k':>6} {'16k':>6}")
    for s in SUBJECTS:
        r = noise_response(dryn, W(s + "_noise"))
        print(f"{s:24} {r['sub20']:6.1f} {r[31.5]:6.1f} {r[63]:6.1f} {r[125]:6.1f} {r[250]:6.1f} {r[4000]:6.1f} {r[8000]:6.1f} {r[16000]:6.1f}")
    print("\nLEVELS (wet only, MIX full on a bus) and A HELD 1 kHz SINE")
    print(f"{'':24} {'snare pk':>8} {'snare rms':>9} {'chord pk':>8} {'chord rms':>9} {'1k width':>8} {'wander':>7}")
    drys, dryc = W("dry_snare"), W("dry_chord")
    for s in SUBJECTS:
        sp, sr_ = level_metrics(drys, W(s + "_snare"))
        cp, cr = level_metrics(dryc, W(s + "_chord"))
        width, wander = sine_metrics(W(s + "_sine1k"))
        print(f"{s:24} {sp:8.1f} {sr_:9.1f} {cp:8.1f} {cr:9.1f} {width:8.2f} {wander:7.1f}")
    blooms = [s for s in SUBJECTS if s.startswith("bloom")]
    if blooms:
        print("\nBLOOM'S SWELL (a click, wet only): loudest 50 ms (centre), loudest 100 ms RMS, the reverb 50 ms after the click\n"
              "against its peak, from 20 dB under the peak to it; the tail from the peak on")
        print(f"{'':24} {'pk50':>6} {'pk100':>6} {'@50ms':>6} {'rise':>6} {'RT60':>5} {'envSD':>5} {'flut':>5} {'fineSD':>6} {'fine99.9':>8}")
        for s in blooms:
            m = swell_metrics(*W(s + "_ir"))
            print(f"{s:24} {m['peak_ms']:6.0f} {m['peak2_ms']:6.0f} {m['early']:6.1f} {m['rise_ms']:6.0f} {m['rt']:5.2f} {m['env_sd']:5.2f} {m['flutter']:5.2f} {m['fine_sd']:6.2f} {m['fine_pk']:8.2f}")
    shims = [s for s in SUBJECTS if s.startswith("shimmer") and os.path.exists(os.path.join(d, s + "_oct440.wav"))]
    if shims:
        print("\nSHIMMER'S OCTAVES: 0.5 s of 440 Hz, then the tail: octave / two octaves / octave down against the note (dB), by window")
        for s in shims:
            o = octave_build(*W(s + "_oct440"))
            print(f"{s:24} " + "   ".join(f"{a:+6.1f} {b:+6.1f} {c:+6.1f}" for a, b, c in o) + "   (0.5-1, 1-2, 2-3, 3-5 s)")
        print("\nSHIMMER'S GRAINS on four held notes, averaged (the octave's level SD dB, its loudest flutter dB at Hz, sidebands dB) and FOLD-BACK (dB under the tone)")
        for s in shims:
            each = [octave_grain(*W(s + "_held" + k), hz) for k, hz in (("330", 330.0), ("440", 440.0), ("554", 554.37), ("659", 659.25))]
            g = tuple(float(np.mean([e[i] for e in each])) for i in range(4))
            fb = [fold_back(*W(s + "_hf" + k), hz) for k, hz in (("9k", 9000), ("14k", 14000), ("15k", 15000))]
            print(f"{s:24} SD {g[0]:5.2f}  flutter {g[1]:5.1f} at {g[2]:5.1f} Hz  sidebands {g[3]:6.1f}   fold 9k {fb[0]:6.1f}  14k {fb[1]:6.1f}  15k {fb[2]:6.1f}")
    sub = os.path.join(d, "subnormals.txt")
    if os.path.exists(sub):
        print("\nSMALL NUMBERS (flush-to-zero off): output samples under 1.2e-38 that are not zero, in a 30 s impulse response")
        for line in open(sub):
            name, tiny, zero, total = line.split()
            print(f"{name:24} {int(tiny):9d} of {int(total)}")
    print("\nOTHER EFFECTS")
    for name in sorted(os.listdir(d)):
        if not name.startswith("other_"):
            continue
        stem = name[6:-4]
        l, r = W(name[:-4])
        if stem.startswith("alias_"):
            a, s = other_alias(l)
            print(f"{stem:24} aliases {a:6.1f} dB under the harmonics; loudest alias {s:6.1f} dB under the loudest tone")
        elif stem.startswith("spur_"):
            p, t = other_spur(l)
            print(f"{stem:24} loudest spur {p:6.1f} dB; all spurs {t:6.1f} dB (beyond 200 Hz of the tone and its harmonics)")
        elif stem.startswith("hf_"):
            h = other_hf(W("dry_hf"), (l, r))
            print(f"{stem:24} top against 1 kHz: " + "  ".join(f"{int(fc/1000)}k {v:5.1f}" for fc, v in h.items()))
        elif stem.startswith("zip_"):
            b, s, x = other_zip(l)
            print(f"{stem:24} above 5 kHz: jump {b:6.1f} dBFS, steady {s:6.1f} dBFS, excess {x:6.1f} dB")
    if png:
        out = os.path.join(d, "png")
        os.makedirs(out, exist_ok=True)
        for s in SUBJECTS:
            spectrogram_png(W(s + "_ir")[0], os.path.join(out, s + "_ir.png"), title=s + " impulse response, left")
            spectrogram_png(W(s + "_snare")[0], os.path.join(out, s + "_snare.png"), title=s + " snare, wet, left")
        print(f"\npictures in {out}")


if __name__ == "__main__":
    main()
