#!/usr/bin/env python3
"""THE PORTS' SOUND QUALITY, MEASURED (docs/plans/shapetaker-ports-plan.md, "Sound quality, measured").

Runs port_quality (render.cpp; built by build.sh) case by case and does the sums: aliasing, distortion,
self-oscillation, the noise floor, float against double, zipper noise, levels and DC. Prints every table
and writes small PNG plots.

    python3 tools/port_quality/analyze.py BIN_DIR PLOT_DIR [part ...]

BIN_DIR holds port_quality (with the modules built in, if build.sh was given them: then every table has
the module's figure beside the port's), and port_quality_fix if trial_fixes.py was used (the part "trial").
Parts: clair inv zipper levels trial (default: all).

How aliasing is counted ("alias to signal", dB): a steady note, 0.25 s let settle, then 32768 samples
(0.68 s) through a Kaiser window (beta 20: its side lobes are 150 dB down, so a component 150 dB under the
note still shows); every bin within 10 bins (plus the note's drift, if any) of a harmonic of the note is
signal (REVERSE and MUTUAL: of half the note, as they repeat every two cycles; VINTAGE: the band its
drift and voice character spread the note over), every other bin from 20 Hz to 20 kHz is aliasing. "A" is the same with the A-weighting curve (what
the ear makes of it, roughly: less weight below 500 Hz and above 10 kHz). Needs numpy, scipy, matplotlib.
"""
import json
import subprocess
import sys
from pathlib import Path

import numpy as np
from scipy import signal

RATE = 48000
N = 32768
SETTLE = 0.25
BIN = Path(sys.argv[1]) / "port_quality"
PLOTS = Path(sys.argv[2])
PARTS = sys.argv[3:] or ["clair", "inv", "zipper", "levels", "trial"]
HAS_MODULE = False

# The reference palette (dataviz skill): categorical slots in fixed order, text inks, a light surface.
C = ["#257de0", "#f47230", "#00b894", "#f2a600", "#ee7fac", "#6a4ce2"]
INK, INK2, GRID = "#191919", "#666666", "#e6e6e6"


def render(what, **kw):
    args = [str(BIN), what] + [f"{k}={v}" for k, v in kw.items()]
    out = subprocess.run(args, capture_output=True, check=True)
    return np.frombuffer(out.stdout, dtype=np.float32).reshape(-1, 2).astype(np.float64), out.stderr.decode()


def has_module():
    try:
        render("clairmod", seconds=0.01)
        return True
    except subprocess.CalledProcessError:
        return False


def a_weight(f):
    f2 = np.asarray(f, dtype=np.float64) ** 2
    ra = (12194.0**2 * f2**2) / ((f2 + 20.6**2) * np.sqrt((f2 + 107.7**2) * (f2 + 737.9**2)) * (f2 + 12194.0**2))
    with np.errstate(divide="ignore"):
        return (ra / 0.7943) ** 2  # power, 0 dB at 1 kHz


WIN = signal.windows.kaiser(N, 20.0)


def spectrum(x, start=None):
    """Power spectrum of one channel: N samples from `start` (default: after the settle)."""
    s = int(SETTLE * RATE) if start is None else start
    seg = x[s : s + N]
    p = np.abs(np.fft.rfft(seg * WIN)) ** 2
    f = np.fft.rfftfreq(N, 1.0 / RATE)
    return f, p


def harmonic_mask(f, fundamentals, drift=0.0, width_bins=10):
    df = f[1] - f[0]
    mask = np.zeros_like(f, dtype=bool)
    for f0 in fundamentals:
        k = np.arange(1, int(RATE / 2 / f0) + 2)
        for h in k * f0:
            w = width_bins * df + h * drift
            mask |= np.abs(f - h) <= w
    return mask


def alias_db(x, fundamentals, drift=0.0, both=True):
    """(alias to signal dB, A-weighted dB) over 20 Hz..20 kHz, both channels summed."""
    tot_a = tot_s = tot_aw = tot_sw = 0.0
    chans = [0, 1] if both else [0]
    for ch in chans:
        f, p = spectrum(x[:, ch])
        band = (f >= 20) & (f <= 20000)
        m = harmonic_mask(f, fundamentals, drift)
        w = a_weight(f)
        tot_s += p[band & m].sum()
        tot_a += p[band & ~m].sum()
        tot_sw += (p * w)[band & m].sum()
        tot_aw += (p * w)[band & ~m].sum()
    db = lambda a, s: 10 * np.log10(max(a, 1e-30) / max(s, 1e-30))
    return db(tot_a, tot_s), db(tot_aw, tot_sw)


def note_hz(n):
    return 261.626 * 2 ** ((n - 60) / 12.0)


def table(title, header, rows):
    print(f"\n### {title}\n")
    print("| " + " | ".join(header) + " |")
    print("| " + " | ".join("---" for _ in header) + " |")
    for r in rows:
        print("| " + " | ".join(str(c) for c in r) + " |")


def plot_setup(w=6.0, h=3.4):
    import matplotlib

    matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    plt.rcParams.update({
        "font.size": 8, "axes.edgecolor": INK2, "axes.labelcolor": INK, "xtick.color": INK2, "ytick.color": INK2,
        "axes.grid": True, "grid.color": GRID, "grid.linewidth": 0.6, "axes.spines.top": False,
        "axes.spines.right": False, "legend.frameon": False, "lines.linewidth": 1.5, "figure.facecolor": "white",
    })
    fig, ax = plt.subplots(figsize=(w, h), dpi=100)
    return plt, fig, ax


def save(plt, fig, name):
    PLOTS.mkdir(parents=True, exist_ok=True)
    for a in fig.axes:  # thin lines make thin legend swatches that read as grey: thicken the swatch only
        leg = a.get_legend()
        if leg is not None:
            for h in leg.legend_handles if hasattr(leg, "legend_handles") else leg.legendHandles:
                if hasattr(h, "set_linewidth") and not hasattr(h, "get_height"):
                    h.set_linewidth(2.5)
    fig.tight_layout()
    fig.savefig(PLOTS / name, dpi=100)
    plt.close(fig)
    print(f"\n(plot: {PLOTS / name})")


RESULTS = {}

# ---- CLAIRAUDIENT ------------------------------------------------------------------------------------------
NOTES = [24, 36, 48, 60, 72, 84, 96, 100, 104, 108]
OSES = [1, 2, 4, 8]


def clair_case(note, os_, module=False, **kw):
    base = dict(note=note, os=os_, vintage=0, seconds=SETTLE + N / RATE + 0.02)
    base.update(kw)
    x, _ = render("clairmod" if module else "clair", **base)
    return alias_db(x, *clair_fundamentals(note, kw))


def clair_fundamentals(note, kw):
    """What counts as the note: its harmonics (and Z's, unsynced off an octave). REVERSE and MUTUAL flip
    directions once a cycle, so the sound repeats every TWO cycles of V: their harmonics are of half the note
    (measured on the reference: 50 to 60 dB cleaner counted so). VINTAGE drifts the pitch and moves the copies
    apart (up to about 0.3%): what is within 1% of a harmonic is taken as the note (the drift's own sidebands)."""
    f0 = note_hz(note)
    sync = int(kw.get("sync", 0))
    z = float(kw.get("zsemi", 0))
    funds = [f0 / 2] if sync in (2, 3) else [f0]
    if sync == 0 and z % 12 != 0:
        funds.append(f0 * 2 ** (z / 12))
    drift = 0.0
    v = float(kw.get("vintage", 0))
    if v > 0:
        # VINTAGE's voice character puts V and Z a fixed amount off the note (channel 0's stableVoiceOffset,
        # salts 1 and 2: +0.583 and -0.303 of 0.0025 octave a unit of it) and its drift walks each copy up to
        # 0.001 octave a unit: the note is the band they span, and once more that span for what the output's
        # tanh mixes of the two (2V - Z and the like).
        eff = v * 2 if v <= 0.5 else 1 + (v - 0.5) * 6
        vc0, vc1 = 0.583 * 0.0025 * eff, -0.303 * 0.0025 * eff
        funds = [f * 2 ** ((vc0 + vc1) / 2) for f in funds]
        drift = (abs(vc0 - vc1) * 1.5 + 0.001 * eff) * np.log(2)
    return funds, drift


CLAIR_SETUPS = [
    ("as it comes (SHAPE 50, DEPTH 50)", {}),
    ("saw: SHAPE 0, DEPTH 0", dict(shape1=0, depth=0)),
    ("SHAPE 25, DEPTH 0", dict(shape1=0.25, depth=0)),
    ("SHAPE 75, DEPTH 0", dict(shape1=0.75, depth=0)),
    ("SHAPE 100 (hardest), DEPTH 0", dict(shape1=1.0, depth=0)),
    ("SHAPE 50, DEPTH 100", dict(depth=1.0)),
    ("SHAPE 100, DEPTH 100", dict(shape1=1.0, depth=1.0)),
    ("CROSS sync, Z +7", dict(sync=1, zsemi=7)),
    ("CROSS sync, Z +19", dict(sync=1, zsemi=19)),
    ("REVERSE sync, Z +12", dict(sync=2, zsemi=12)),
    ("MUTUAL sync, Z +12", dict(sync=3, zsemi=12)),
    ("PWM 50%, DEPTH 0", dict(wave=1, depth=0)),
    ("PWM 20%, DEPTH 0", dict(wave=1, shape1=0.2, depth=0)),
    ("PWM 50%, DEPTH 50", dict(wave=1)),
    ("VINTAGE 50 (its usual)", dict(vintage=0.5)),
    ("VINTAGE 100", dict(vintage=1.0)),
]


def reference_alias(note, mult=128, **kw):
    """The same sums at 48 kHz x mult with no oversampling, brought down by a long FIR: what the case is
    without aliasing (nearly: aliasing falls with the rate). Its own 'alias to signal' says how far the case
    is from periodic at all (MUTUAL is not meant to be)."""
    rate = RATE * mult
    secs = SETTLE + N / RATE + 0.1
    x, _ = render("clair", note=note, os=1, rate=rate, vintage=0, seconds=secs, **kw)
    taps = signal.firwin(mult * 64 + 1, 21000, fs=rate, window=("kaiser", 14.0))
    y = np.stack([signal.resample_poly(x[:, c], 1, mult, window=taps) for c in (0, 1)], axis=1)
    return alias_db(y[int(0.05 * RATE) :], *clair_fundamentals(note, kw))


def part_clair():
    print("\n## CLAIRAUDIENT: aliasing (alias to signal, dB, 20 Hz..20 kHz; VINTAGE 0 unless said; 48 kHz)")
    res = {}
    for name, kw in CLAIR_SETUPS:
        rows = []
        for n in NOTES:
            row = [f"{n} ({note_hz(n):.0f} Hz)"]
            for o in OSES:
                a, aw = clair_case(n, o, **kw)
                res[(name, n, o)] = (a, aw)
                row.append(f"{a:.1f} / {aw:.1f}")
            if HAS_MODULE:
                for o in (2, 4):
                    a, aw = clair_case(n, o, module=True, **kw)
                    res[(name + " MODULE", n, o)] = (a, aw)
                    row.append(f"{a:.1f} / {aw:.1f}")
            rows.append(row)
        hdr = ["note"] + [f"{o}X (flat / A)" for o in OSES] + (["module 2X", "module 4X"] if HAS_MODULE else [])
        table(name, hdr, rows)
    RESULTS["clair"] = {f"{k[0]}|{k[1]}|{k[2]}": v for k, v in res.items()}

    # The reference: how much is aliasing and how much is the case's own inharmonic sound (sync's chaos).
    rows = []
    for name, kw in CLAIR_SETUPS:
        if "VINTAGE" in name:
            continue
        for n in (60, 84):
            ra, raw = reference_alias(n, **kw)
            rows.append([name, n, f"{ra:.1f} / {raw:.1f}", f"{res[(name, n, 8)][0]:.1f}", f"{res[(name, n, 1)][0]:.1f}"])
    table("Reference (the same sums at 128 x 48 kHz, brought down by a long filter): the case's own floor",
          ["setup", "note", "reference flat / A", "port 8X", "port 1X"], rows)

    # The summary across notes (power mean over C3..C7, the notes most played) and the worst note.
    rows = []
    for name, _ in CLAIR_SETUPS:
        row = [name]
        for o in OSES:
            vals = [res[(name, n, o)][1] for n in (48, 60, 72, 84, 96)]
            row.append(f"{10 * np.log10(np.mean(10 ** (np.array(vals) / 10))):.1f}")
        worst = max(((res[(name, n, 1)][1], n) for n in NOTES))
        row.append(f"{worst[0]:.1f} at {worst[1]}")
        rows.append(row)
    table("Summary: A-weighted alias to signal, power mean of C3 to C7 (dB), and the worst note at 1X",
          ["setup"] + [f"{o}X" for o in OSES] + ["worst at 1X"], rows)

    # Plots: alias vs note for the usual sound; by setting at C6; one spectrum.
    plt, fig, ax = plot_setup()
    for i, o in enumerate(OSES):
        ax.plot(NOTES, [res[("as it comes (SHAPE 50, DEPTH 50)", n, o)][1] for n in NOTES], color=C[i], marker="o", ms=3, label=f"port {o}X")
    if HAS_MODULE:
        for i, o in enumerate((2, 4)):
            ax.plot(NOTES, [res[("as it comes (SHAPE 50, DEPTH 50) MODULE", n, o)][1] for n in NOTES], color=C[i + 1], ls="--", lw=1, label=f"module {o}X")
    ax.set_xlabel("MIDI note (24 = C1, 60 = C4, 108 = C8)")
    ax.set_ylabel("alias to signal, A-weighted (dB)")
    ax.set_title("CLAIRAUDIENT as it comes: aliasing by note", color=INK, loc="left")
    ax.legend(ncol=3, fontsize=7)
    save(plt, fig, "clair-alias-by-note.png")

    plt, fig, ax = plot_setup(6.4, 3.8)
    names = [n for n, _ in CLAIR_SETUPS]
    y = np.arange(len(names))
    for i, o in enumerate(OSES):
        vals = [res[(nm, 84, o)][1] for nm in names]
        ax.barh(y + (i - 1.5) * 0.2, [v + 140 for v in vals], left=-140, height=0.18, color=C[i], label=f"{o}X")
    ax.set_yticks(y, names)
    ax.invert_yaxis()
    ax.set_xlabel("alias to signal at C6 (1047 Hz), A-weighted (dB)")
    ax.legend(ncol=1, fontsize=7, loc="upper right")
    ax.set_title("CLAIRAUDIENT: aliasing by setting at C6", color=INK, loc="left")
    save(plt, fig, "clair-alias-by-setting.png")

    plt, fig, ax = plot_setup()
    for i, o in enumerate((1, 4)):
        x, _ = render("clair", note=84, os=o, vintage=0, shape1=1.0, depth=0, seconds=SETTLE + N / RATE + 0.02)
        f, p = spectrum(x[:, 0])
        ax.plot(f / 1000, 10 * np.log10(p / p.max() + 1e-20), color=C[i], lw=0.7, label=f"{o}X")
    ax.set_xlim(0, 20)
    ax.set_ylim(-160, 5)
    ax.set_xlabel("kHz")
    ax.set_ylabel("dB (the note's loudest = 0)")
    ax.set_title("CLAIRAUDIENT C6, SHAPE 100: everything between the harmonics is aliasing", color=INK, loc="left")
    ax.legend(fontsize=7)
    save(plt, fig, "clair-spectrum-c6.png")


# ---- INVOLUTION --------------------------------------------------------------------------------------------
def thd_alias(x, f0):
    """THD (harmonics 2.. over the first) and aliasing (everything else over everything harmonic), dB, ch 0."""
    f, p = spectrum(x[:, 0])
    band = (f >= 20) & (f <= 20000)
    m1 = harmonic_mask(f, [f0]) & (np.abs(f - f0) <= 10 * (f[1] - f[0]))
    mh = harmonic_mask(f, [f0])
    h1 = p[band & m1].sum()
    hk = p[band & mh & ~m1].sum()
    al = p[band & ~mh].sum()
    d = lambda a, b: 10 * np.log10(max(a, 1e-30) / max(b, 1e-30))
    return d(hk, h1), d(al, h1 + hk)


def part_inv():
    print("\n## INVOLUTION (the effect as it ships, +-1 in and out; CHAOS 0 unless said)")
    rows = []
    res = {}
    secs = SETTLE + N / RATE + 0.05
    # RESONANCE over 80% crosses into self-oscillation (the module's EXT_RESONANCE_BOOST): its own tone would
    # count as aliasing here, so these stop at 75% and the self-oscillation has its own table below.
    for level in (6, 0, -12):
        for res_ in (0.0, 0.5, 0.75):
            for fr in (100, 1000, 3000, 6000, 10000):
                kw = dict(input="sine", freq=fr, level=level, res=res_, cutoff=1.0, form=0, chaos=0, seconds=secs)
                x, _ = render("inv", **kw)
                thd, al = thd_alias(x, fr)
                row = [f"{level} dBFS", f"{res_*100:.0f}%", fr, f"{thd:.1f}", f"{al:.1f}"]
                res[(level, res_, fr)] = (thd, al)
                if HAS_MODULE:
                    xm, _ = render("invmod", **kw)
                    thd2, al2 = thd_alias(xm / 5, fr)
                    row += [f"{thd2:.1f}", f"{al2:.1f}"]
                rows.append(row)
    table("A sine through it, CUTOFF at the top (20.5 kHz), FORM low-pass",
          ["in", "RES", "Hz", "THD dB", "alias dB"] + (["module THD", "module alias"] if HAS_MODULE else []), rows)
    RESULTS["inv_sine"] = {str(k): v for k, v in res.items()}

    rows = []
    for fr in (110, 440, 1760):
        for res_, cut in ((0.5, 0.7), (0.75, 0.7), (0.75, 0.9)):
            for level in (-6, 0, 6):
                kw = dict(input="saw", freq=fr, level=level, res=res_, cutoff=cut, form=0, chaos=0, seconds=secs)
                x, _ = render("inv", **kw)
                a, aw = alias_db(x, [fr], both=False)
                row = [fr, f"{res_*100:.0f}%", f"{cut}", level, f"{a:.1f} / {aw:.1f}"]
                if HAS_MODULE:
                    xm, _ = render("invmod", **kw)
                    am, awm = alias_db(xm, [fr], both=False)
                    row.append(f"{am:.1f} / {awm:.1f}")
                rows.append(row)
    table("A band-limited saw through it: alias to signal (flat / A, dB)",
          ["saw Hz", "RES", "CUTOFF", "in dBFS", "port"] + (["module"] if HAS_MODULE else []), rows)

    # The sweep's spectrogram: a sine from 20 Hz to 20 kHz at full scale, RES 90%.
    plt, fig, axes = plot_setup(6.4, 3.0)
    import matplotlib.pyplot as mplt

    plt.close(fig)
    cols = 2 if HAS_MODULE else 1
    fig, axes = mplt.subplots(1, cols, figsize=(3.3 * cols, 3.0), dpi=100, sharey=True)
    axes = np.atleast_1d(axes)
    kw = dict(input="sweep", freq=20, freq2=20000, level=0, res=0.75, cutoff=1.0, chaos=0, seconds=4)
    for ax, (what, label, scale) in zip(axes, [("inv", "port", 1.0), ("invmod", "module", 0.2)]):
        x, _ = render(what, **kw)
        f, t, S = signal.spectrogram(x[:, 0] * scale, RATE, window=("kaiser", 14), nperseg=2048, noverlap=1536)
        ax.pcolormesh(t, f / 1000, 10 * np.log10(S / S.max() + 1e-16), vmin=-120, vmax=0, cmap="Greys", shading="auto", rasterized=True)
        ax.set_title(f"{label}: 0 dBFS sweep, RES 75%", color=INK, loc="left", fontsize=8)
        ax.set_xlabel("s")
        ax.grid(False)
    axes[0].set_ylabel("kHz")
    fig.tight_layout()
    PLOTS.mkdir(parents=True, exist_ok=True)
    fig.savefig(PLOTS / "involution-sweep.png", dpi=100)
    mplt.close(fig)
    print(f"\n(plot: {PLOTS / 'involution-sweep.png'})")

    # Self-oscillation: RES at the top, a single click in, then nothing.
    rows = []
    for res_ in (0.75, 0.8, 0.85, 0.9, 1.0):
        for cut in (0.3, 0.5, 0.7, 0.9):
            hz = 20 * 2 ** (cut**1.5 * 10)
            x, _ = render("inv", input="impulse", level=-6, res=res_, cutoff=cut, chaos=0, seconds=4)
            tail = x[int(3 * RATE) :, 0]
            lvl = 20 * np.log10(np.sqrt(np.mean(tail**2)) + 1e-20)
            if lvl > -100:
                f, p = spectrum(x[:, 0], start=int(3 * RATE) - N // 2)
                pk = f[np.argmax(p)]
                thd, _ = thd_alias(x[int(3 * RATE) - N // 2 - int(SETTLE * RATE) :], pk)
                rows.append([f"{res_*100:.0f}%", f"{cut} ({hz:.0f} Hz)", f"{lvl:.1f}", f"{pk:.0f}", f"{thd:.1f}", f"{20*np.log10(np.abs(tail).max()):.1f}"])
            else:
                rows.append([f"{res_*100:.0f}%", f"{cut} ({hz:.0f} Hz)", f"{lvl:.1f} (died away)", "", "", ""])
    table("Self-oscillation: a click in at 50 ms, then silence; what is left after 3 s",
          ["RES", "CUTOFF", "RMS dBFS", "pitch Hz", "THD dB", "peak dBFS"], rows)

    # The noise floor and DC with silence in: the core (no sleep) and the effect (it sleeps).
    rows = []
    for res_ in (0.0, 0.5, 0.9, 1.0):
        for chaos in (0.0, 1.0):
            x, _ = render("inv", mode="core", input="silence", res=res_, cutoff=0.7, chaos=chaos, seconds=6)
            t = x[int(4 * RATE) :, 0] / 5
            rows.append([f"{res_*100:.0f}%", f"{chaos*100:.0f}%", f"{20*np.log10(np.sqrt(np.mean(t**2))+1e-30):.1f}",
                         f"{20*np.log10(abs(t.mean())+1e-30):.1f}", f"{20*np.log10(np.abs(t).max()+1e-30):.1f}"])
    table("Silence in, the core with no sleep (4 to 6 s): what comes out, dBFS",
          ["RES", "CHAOS", "RMS", "DC", "peak"], rows)

    rows = []
    for res_ in (0.5, 1.0):
        x, _ = render("inv", input="saw_then_silence", stop=0.5, level=-6, res=res_, cutoff=0.7, chaos=0.25, seconds=6)
        t = x[:, 0]
        zero = np.nonzero(np.abs(t) > 0)[0]
        last = zero[-1] / RATE if len(zero) else 0
        seg = t[int(1.5 * RATE) : int(2.5 * RATE)]
        rows.append([f"{res_*100:.0f}%", f"{20*np.log10(np.sqrt(np.mean(seg**2))+1e-30):.1f}", f"{last:.2f} s" if last < 5.9 else "never"])
    table("The effect: a saw stopped at 0.5 s; the tail 1.5 to 2.5 s, and when it goes to exact zeros (sleeps)",
          ["RES", "tail RMS dBFS", "sleeps at"], rows)

    # DC with sound in: the bias stage is asymmetric.
    rows = []
    for res_ in (0.5, 1.0):
        for lv in (-12, 0):
            x, _ = render("inv", input="sine", freq=220, level=lv, res=res_, cutoff=0.9, chaos=0, seconds=2)
            dc = x[int(1 * RATE) :, 0].mean()
            rows.append([f"{res_*100:.0f}%", lv, f"{dc:+.2e} ({20*np.log10(abs(dc)+1e-30):.1f} dBFS)"])
    table("DC at the output with a 220 Hz sine in (1 to 2 s)", ["RES", "in dBFS", "DC"], rows)

    # Float against double.
    rows = []
    plt, fig, ax = plot_setup()
    k = 0
    # The first three are below self-oscillation; at 90% the filter sings by itself and the two copies' own tones
    # part company in phase (a different take of the same sound, not an error).
    for cut, res_, chaos, inp in ((0.1, 0.75, 0.0, "saw"), (0.2, 0.75, 0.0, "saw"), (0.2, 0.75, 0.0, "noise"), (0.3, 0.75, 0.25, "saw"),
                                  (0.7, 0.5, 0.25, "saw"), (0.2, 0.9, 0.0, "saw"), (0.7, 0.9, 0.0, "saw")):
        kw = dict(input=inp, freq=55, level=-12, cutoff=cut, res=res_, chaos=chaos, seconds=3)
        xf, _ = render("inv", mode="core", **kw)
        xd, _ = render("inv", mode="double", **kw)
        xa, _ = render("inv", mode="doubleall", **kw)
        s = slice(int(1 * RATE), None)
        d = xf[s, 0] - xd[s, 0]
        rel = 20 * np.log10(np.sqrt(np.mean(d**2)) / np.sqrt(np.mean(xd[s, 0] ** 2)))
        rel_all = 20 * np.log10(np.sqrt(np.mean((xa[s, 0] - xd[s, 0]) ** 2)) / np.sqrt(np.mean(xd[s, 0] ** 2)))
        absd = 20 * np.log10(np.sqrt(np.mean(d**2)) / 5 + 1e-30)
        hz = 20 * 2 ** (cut**1.5 * 10)
        rows.append([f"{cut} ({hz:.0f} Hz)", f"{res_*100:.0f}%", f"{chaos*100:.0f}%", inp, f"{rel:.1f}", f"{absd:.1f}", f"{rel_all:.1f}"])
        if k in (0, 1, 3):  # the saws below self-oscillation (the sound drawn is the first's)
            f, pd = spectrum(d, start=0)
            f, px = spectrum(xd[s, 0], start=0)
            if k == 0:
                ax.plot(f / 1000, 10 * np.log10(px / px.max() + 1e-24), color=INK2, lw=0.6, label="the sound (double)")
            ax.plot(f / 1000, 10 * np.log10(pd / px.max() + 1e-24), color=C[(0, 1, 3).index(k)], lw=0.7, label=f"float - double: CUTOFF {cut} ({hz:.0f} Hz), RES {res_*100:.0f}%, CHAOS {chaos*100:.0f}%")
        k += 1
    table("Float as it ships against the same sums in double (the attractors in float in both; 'all' puts them in double too)",
          ["CUTOFF", "RES", "CHAOS", "in", "difference / sound dB", "difference dBFS", "all in double: dB"], rows)
    ax.set_xscale("log")
    ax.set_xlim(0.02, 20)
    ax.set_ylim(-200, 5)
    ax.set_xlabel("kHz")
    ax.set_ylabel("dB (the sound's loudest = 0)")
    ax.set_title("INVOLUTION: what float loses against double (55 Hz saw, -12 dBFS)", color=INK, loc="left")
    ax.legend(fontsize=6)
    save(plt, fig, "involution-float-vs-double.png")

    # Denormals: the tail after a sound, flush-to-zero off and on.
    rows = []
    for mode in ("core", "fx"):
        for ftz in (0, 1):
            best = 1e9
            for _ in range(3):
                _, err = render("inv", mode=mode, input="saw_then_silence", stop=0.2, level=-6, res=0.5, cutoff=0.7, chaos=0.25, seconds=20, time=1, ftz=ftz)
                best = min(best, float(err.split()[0]))
            rows.append([mode, "on" if ftz else "off", f"{best:.1f}"])
    table("A tail of 20 s after a 0.2 s saw: ns a sample (the core never sleeps; the effect does after 2 s)",
          ["what", "flush-to-zero", "ns a sample"], rows)


# ---- zipper ------------------------------------------------------------------------------------------------
def sweep_spectra(a, b, start, length):
    """Welch power spectra (2048 points, Kaiser 14) of the stepped and the smooth sound over the sweep."""
    s = slice(int(start * RATE), int((start + length) * RATE))
    f, pa = signal.welch(a[s, 0], RATE, window=("kaiser", 14.0), nperseg=2048, noverlap=1536)
    _, pb = signal.welch(b[s, 0], RATE, window=("kaiser", 14.0), nperseg=2048, noverlap=1536)
    return f, pa, pb


def excess_db(f, pa, pb):
    """What the steps add: the spectra's difference, summed over 20 Hz to 20 kHz, against the smooth sound.
    The smooth sweep is made as late as the steps are on average, so their lateness (a few milliseconds, not
    heard) is not counted; what is left is the steps' own sidebands and the ripple between them."""
    band = (f >= 20) & (f <= 20000)
    return 10 * np.log10(np.abs(pa - pb)[band].sum() / pb[band].sum() + 1e-30)


def knob_ripple(over, curve, line, hold32):
    """CLAIRAUDIENT's knob as the core sees a MOD's sweep (0 to 1, from 0.05 s), worked out here: a value every
    512 samples, stepped (before fix 4) or in a straight line over the tick (fix 4), the instrument's 10 ms
    glide, then held 32 samples (the module's read, 1X) or not (2X and up, fix 4). What of its movement is at
    70 Hz and above (the tick is 93.75 Hz: the zipper's own rate and its harmonics), dB against the whole."""
    T, n = 512, int((over + 0.1) * RATE)
    t = np.arange(n) / RATE - 0.05
    u = np.clip(t / over, 0, 1)
    v = 0.5 - 0.5 * np.cos(np.pi * u) if curve else u
    i = np.arange(n)
    held = v[(i // T) * T]
    if line is None:
        x = v
    else:
        target = held
        if line:
            before = v[np.maximum((i // T) * T - T, 0)]
            target = before + (held - before) * (i % T) / T
        k = 1 - np.exp(-1 / (0.010 * RATE / 3))
        x = signal.lfilter([k], [1, -(1 - k)], target, zi=[(1 - k) * target[0]])[0]
        if hold32:
            x = x[(i // 32) * 32]
    x = x - x.mean()
    p = np.abs(np.fft.rfft(x * np.hanning(n))) ** 2
    f = np.fft.rfftfreq(n, 1 / RATE)
    return 10 * np.log10(p[f >= 70].sum() / p.sum())


def part_zipper():
    print("\n## Zipper noise: a knob swept fast against the same sweep made smooth")
    rows = []
    plt, fig, ax0 = plot_setup(7.0, 3.2)
    plt.close(fig)
    fig, (ax0, ax1) = plt.subplots(1, 2, figsize=(7.0, 3.2), dpi=100, sharey=True)
    # INVOLUTION: CUTOFF, FORM, RES; a MOD gives an effect a value every 64 samples (mod_rule.hpp kModTick), and
    # the effect takes each in a straight line over the tick (fix 4). The smooth sweep is the module's own sums
    # (InvolutionCore) given the setting every sample, as late as the line is (63 samples: it reads its
    # setting a sample before the line lands).
    for what, lo, hi in (("cutoff", 0.3, 0.9), ("form", 0.0, 1.0), ("res", 0.0, 0.75)):
        for over in (0.5, 0.1):
            kw = dict(input="saw", freq=110, level=-12, res=0.6, cutoff=0.6, chaos=0, sweep=what, at=0.1, over=over, seconds=0.2 + over)
            kw["from"] = lo
            kw["to"] = hi
            got, _ = render("inv", tick=64, block=64, **kw)
            kw["at"] = 0.1 + 63 / RATE
            ideal, _ = render("inv", mode="core", tick=1, **kw)
            ideal = ideal / 5.0  # (the core's volts to the effect's +-1)
            f, pa, pb = sweep_spectra(got, ideal, 0.1, over + 0.02)
            rows.append(["INVOLUTION", what.upper(), f"{lo} to {hi} in {over} s", "a MOD's value every 64, in a line over it", f"{excess_db(f, pa, pb):.1f}"])
            if what == "cutoff" and over == 0.1:
                ax0.plot(f / 1000, 10 * np.log10(pb / pb.max() + 1e-24), color=INK2, lw=0.6, label="the smooth sweep")
                ax0.plot(f / 1000, 10 * np.log10(np.abs(pa - pb) / pb.max() + 1e-24), color=C[0], lw=0.7, label="what a MOD's 64-sample ticks add")
    # CLAIRAUDIENT: a macro reaches the synth every 512 samples (kModMacroTicks x 64): stepped and glided 10 ms
    # before fix 4; now in a straight line over the tick, then the glide. The core reads its knobs every 32
    # samples at 1X (the module's own), and as they move at 2X and up (fix 4). The sweep starts and ends on
    # the 512 grid, so a straight one is matched exactly by the line: what is left is the every-32 read.
    for what, lo, hi in (("shape", 0.1, 0.9), ("xfade", 0.0, 1.0), ("depth", 0.0, 1.0)):
        for over in (0.5, 0.1):
            kw = dict(note=48, vintage=0, sweep=what, at=9 * 512 / RATE, over=round(over * RATE / 512) * 512 / RATE, seconds=0.2 + over + 0.02)
            kw["from"] = lo
            kw["to"] = hi
            for os_, line, label in ((4, 0, "4X, a macro stepped every 512, glided 10 ms (before fix 4's line)"), (4, 1, "4X, as it ships: the line, the glide, read as they move"),
                                     (1, 1, "1X, as it ships: the line, the glide, read every 32")):
                late = (512 if line else 511 / 2) + (31 / 2 if os_ == 1 else 0)  # (how late the steps are on average: not heard)
                got, _ = render("clair", os=os_, tick=512, line=line, slide=1, ctrl=32, **kw)
                ideal, _ = render("clair", os=os_, tick=1, slide=1, ctrl=1, **dict(kw, at=kw["at"] + late / RATE))
                f, pa, pb = sweep_spectra(got, ideal, kw["at"], kw["over"] + 0.02)
                added = excess_db(f, pa, pb)
                rows.append(["CLAIRAUDIENT", what.upper(), f"{lo} to {hi} in {over} s", label, "none (the same)" if added < -200 else f"{added:.1f}"])
                if what == "depth" and over == 0.1 and os_ == 4 and line == 0:
                    ax1.plot(f / 1000, 10 * np.log10(pb / pb.max() + 1e-24), color=INK2, lw=0.6, label="the smooth sweep")
                    ax1.plot(f / 1000, 10 * np.log10(np.abs(pa - pb) / pb.max() + 1e-24), color=C[1], lw=0.7, label="what the steps add (before fix 4)")
                if what == "depth" and over == 0.1 and os_ == 1:
                    ax1.plot(f / 1000, 10 * np.log10(np.abs(pa - pb) / pb.max() + 1e-24), color=C[2], lw=0.7, label="what is left at 1X (fix 4)")
    table("What the steps add to a fast sweep: the spectra's difference against the smooth sweep's (dB)",
          ["port", "knob", "sweep", "steps", "added dB"], rows)
    rows = []
    for curve in (1, 0):
        for over in (0.1, 0.5):
            rows.append([("half a cosine (an LFO's)" if curve else "a straight line") + f", {over} s", f"{knob_ripple(over, curve, None, False):.1f}",
                         f"{knob_ripple(over, curve, False, True):.1f}", f"{knob_ripple(over, curve, True, True):.1f}", f"{knob_ripple(over, curve, True, False):.1f}"])
    table("CLAIRAUDIENT's knob itself under a MOD: its movement at 70 Hz and above (the zipper), dB against the whole",
          ["sweep", "smooth", "before fix 4", "fix 4 at 1X", "fix 4 at 2X and up"], rows)
    for a, t in ((ax0, "INVOLUTION CUTOFF, 0.1 s sweep"), (ax1, "CLAIRAUDIENT DEPTH, 0.1 s sweep")):
        a.set_xscale("log")
        a.set_xlim(0.05, 20)
        a.set_ylim(-140, 5)
        a.set_xlabel("kHz")
        a.set_title(t, color=INK, loc="left", fontsize=8)
        a.legend(fontsize=6, loc="lower left")
    ax0.set_ylabel("dB (the smooth sound's loudest = 0)")
    save(plt, fig, "zipper.png")


# ---- levels ------------------------------------------------------------------------------------------------
def part_levels():
    print("\n## Levels, headroom and DC")
    rows = []
    levels = {}
    for name, presets in (("clairaudient", range(10)), ("jx3p", range(3)), ("fm6", range(3)), ("acid", range(3)), ("morph", range(3)),
                          ("physic", range(3)), ("phazed", range(3))):
        for pr in presets:
            for notes in ("48", "48,55,60,64"):
                x, _ = render("synth", name=name, preset=pr, notes=notes, seconds=2.5, hold=1.5)
                held = x[int(0.3 * RATE) : int(1.5 * RATE)]
                pk = 20 * np.log10(np.abs(x).max() + 1e-30)
                rms = 20 * np.log10(np.sqrt(np.mean(held**2)) + 1e-30)
                dc = np.abs(x[: int(2.5 * RATE)].mean(axis=0)).max()
                rows.append([name.upper(), pr, notes, f"{pk:.1f}", f"{rms:.1f}", f"{20*np.log10(dc+1e-30):.1f}"])
                levels.setdefault((name, notes), []).append((pk, rms))
    table("Synths: one key (C3) and four (C3 G3 C4 E4), velocity 1, held 1.5 s: dBFS", ["synth", "preset", "keys", "peak", "RMS held", "DC"], rows)
    rows = []
    for (name, notes), v in levels.items():
        a = np.array(v)
        rows.append([name.upper(), notes, f"{a[:,0].max():.1f}", f"{np.median(a[:,1]):.1f}"])
    table("By synth (the presets measured): loudest peak, median RMS", ["synth", "keys", "peak", "median RMS"], rows)
    # Eight keys at once on CLAIRAUDIENT: does it pass full scale?
    rows = []
    for pr in range(10):
        x, _ = render("synth", name="clairaudient", preset=pr, notes="36,43,48,52,55,60,64,67", seconds=2.5, hold=1.5)
        rows.append([pr, f"{20*np.log10(np.abs(x).max()):.1f}", int((np.abs(x) > 1).sum())])
    table("CLAIRAUDIENT, eight keys (C2 to G4), each preset: peak dBFS and samples over full scale", ["preset", "peak", "over 1.0"], rows)
    # INVOLUTION's gain against FILTER's.
    rows = []
    for name, what, kw in (("LIQUID at its usual", "inv", dict()), ("LIQUID, RES 0", "inv", dict(res=0)), ("LIQUID, RES 100%", "inv", dict(res=1.0)),
                           ("FILTER at its usual", "filter", dict(kind=1))):
        for lv in (-12, 0):
            x, _ = render(what, input="saw", freq=110, level=lv, seconds=2, **kw)
            y = x[int(0.5 * RATE) :, 0]
            g = 20 * np.log10(np.sqrt(np.mean(y**2)) / (10 ** (lv / 20) * 0.9 / np.sqrt(3)))
            rows.append([name, lv, f"{g:+.1f}", f"{20*np.log10(np.abs(y).max()):.1f}", f"{20*np.log10(abs(y.mean())+1e-30):.1f}"])
    table("A 110 Hz saw through it: RMS gain (dB), peak and DC (dBFS)", ["effect", "in dBFS", "gain", "peak", "DC"], rows)


# ---- the trial fixes (trial_fixes.py: a patched COPY of the core) --------------------------------------------
def part_trial():
    global BIN
    fixbin = BIN.parent / "port_quality_fix"
    if not fixbin.exists():
        print("\n(no port_quality_fix: the trial fixes are not measured; trial_fixes.py says how to build it)")
        return
    import os

    shipped = BIN
    BIN = fixbin
    setups = [("as it comes", {}), ("saw: SHAPE 0, DEPTH 0", dict(shape1=0, depth=0)), ("SHAPE 100, DEPTH 0", dict(shape1=1.0, depth=0)),
              ("SHAPE 50, DEPTH 100", dict(depth=1.0)), ("VINTAGE 50 (its usual)", dict(vintage=0.5)), ("VINTAGE 100", dict(vintage=1.0)),
              ("CROSS sync, Z +7", dict(sync=1, zsemi=7)), ("REVERSE sync, Z +12", dict(sync=2, zsemi=12))]
    trials = [("0", "as shipped"), ("1", "1: wrap BLEP both ways"), ("6", "2+4: BLEP through the tanh, true step"), ("14", "2+4+8: and no bus colour")]
    res = {}
    rows = []
    for name, kw in setups:
        for fix, label in trials:
            os.environ["PQ_FIX"] = fix
            row = [name, label]
            for o in OSES:
                v = [clair_case(n, o, **kw)[1] for n in (48, 60, 72, 84, 96)]
                res[(name, fix, o)] = 10 * np.log10(np.mean(10 ** (np.array(v) / 10)))
                row.append(f"{res[(name, fix, o)]:.1f}")
            rows.append(row)
    os.environ["PQ_FIX"] = "0"
    a, _ = render("clair", note=84, os=4, sync=2, zsemi=12, seconds=0.3)
    BIN = shipped
    b, _ = render("clair", note=84, os=4, sync=2, zsemi=12, seconds=0.3)
    table("Trial fixes on a copy: A-weighted alias to signal, power mean of C3 to C7 (dB). (PQ_FIX 0 is the shipped sums: " +
          ("the same to the bit" if np.array_equal(a, b) else "NOT the same: the trial copy is stale") + ")",
          ["setup", "trial"] + [f"{o}X" for o in OSES], rows)
    plt, fig, ax = plot_setup()
    for i, (name, ls) in enumerate((("as it comes", "-"), ("saw: SHAPE 0, DEPTH 0", "--"))):
        for j, (fix, label) in enumerate((("0", "as shipped"), ("6", "BLEP through the tanh"))):
            ax.plot(OSES, [res[(name, fix, o)] for o in OSES], color=C[j], ls=ls, marker="o", ms=3, label=f"{name}: {label}")
    ax.set_xscale("log", base=2)
    ax.set_xticks(OSES, [f"{o}X" for o in OSES])
    ax.set_xlabel("CLEAN (oversampling)")
    ax.set_ylabel("alias to signal, A-weighted, C3 to C7 (dB)")
    ax.set_title("CLAIRAUDIENT: the trial fix against the shipped sound", color=INK, loc="left")
    ax.legend(fontsize=7)
    save(plt, fig, "clair-trial-fix.png")


if __name__ == "__main__":
    HAS_MODULE = has_module()
    print(f"(the modules {'are' if HAS_MODULE else 'are NOT'} built in: {'port and module' if HAS_MODULE else 'the ports alone'})")
    for part in PARTS:
        globals()[f"part_{part}"]()
    out = PLOTS / "results.json"
    if RESULTS:
        PLOTS.mkdir(parents=True, exist_ok=True)
        (Path(sys.argv[1]) / "results.json").write_text(json.dumps(RESULTS, indent=1))
