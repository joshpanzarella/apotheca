#!/usr/bin/env python3
"""LEGION's sound quality, measured (docs/plans/shapetaker-ports-plan.md, "LEGION: quality").

    python3 tools/port_quality/legion.py OUT_DIR PLOTS_DIR [folds] [dc] [zipper] [level]

OUT_DIR holds the port_quality binary (build.sh OUT_DIR). The module's voice needs no stand-in: its sums are the
port's core (legion_core.hpp, equal to the bit: tools/shapetaker_compare/legion.sh), so the reference is that
core run at 16 times 48 kHz with no oversampling and brought down by a long filter. Uses analyze.py's tools.

folds   aliasing: alias to signal, A-weighted (as analyze.py's), power mean over C4 to C7, at each OVERSAMPLE and the
        reference. What counts as the note: every harmonic of each of the seven saws (their pitches are fixed
        with DRIFT, COUPLING and FEEDBACK at rest, so the seven are known exactly). Below C4 the seven saws'
        harmonics fill the spectrum and nothing is left to count.
dc      the mean at the output, one key held, in dBFS.
zipper  a macro swept by a MOD (a value every 512 samples): the knob's own ripple above 70 Hz
        (the knob's ripple only: what the steps add to the sound cannot be told from the saws' beating).
level   one key's peak and RMS held, by preset.
"""
import sys
from pathlib import Path

import numpy as np
from scipy import signal

sys.path.insert(0, str(Path(__file__).resolve().parent))
import analyze as A  # noqa: E402  (its argv: OUT_DIR PLOTS_DIR, the same as this one's)

RATE = A.RATE
OSES = [0, 1, 2, 3]
NOTES = [60, 66, 72, 78, 84, 90, 96]
OFFSETS = [-0.11002313, -0.06288439, -0.01952356, 0.0, 0.01991221, 0.06216538, 0.10745242]
COEF = [10028.7312891634, -50818.8652045924, 111363.4808729368, -138150.6761080548, 106649.6679158292,
        -53046.9642751875, 17019.9518580080, -3425.0836591318, 404.2703938388, -24.1878824391, 0.6717417634,
        0.0030115596]


def detune_amount(knob):
    y = 0.0
    for c in COEF:
        y = y * knob + c
    return y


def saws(note, detune):
    f0 = 261.6256 * 2 ** ((note - 60) / 12)
    a = detune_amount(detune / 100.0)
    return [f0 * (1 + o * a) for o in OFFSETS]


def alias_case(note, os_=None, **kw):
    secs = A.SETTLE + A.N / RATE + 0.02
    if os_ is None:  # the reference
        mult = 16
        x, _ = A.render("legionvoice", rate=RATE * mult, note=note, seconds=secs + 0.1, **kw)
        taps = signal.firwin(mult * 64 + 1, 21000, fs=RATE * mult, window=("kaiser", 14.0))
        x = np.stack([signal.resample_poly(x[:, c], 1, mult, window=taps) for c in (0, 1)], axis=1)[int(0.05 * RATE):]
    else:
        x, _ = A.render("legion", os=os_, note=note, seconds=secs, **kw)
    return A.alias_db(x, saws(note, kw.get("detune", 62)))[1]


SETUPS = [
    ("one saw (DETUNE 0, MIX 0)", dict(detune=0, mix=0)),
    ("as it comes (DETUNE 62, MIX 55)", dict(detune=62, mix=55)),
    ("DETUNE 100, MIX 90", dict(detune=100, mix=90)),
    ("as it comes, HIGHPASS off", dict(detune=62, mix=55, hp=0)),
]


def mean_db(values):
    return 10 * np.log10(np.mean([10 ** (v / 10) for v in values]))


def part_folds():
    rows = []
    for name, kw in SETUPS:
        row = [name]
        for os_ in OSES + [None]:
            vals = [alias_case(n, os_, **kw) for n in NOTES]
            row.append(f"{mean_db(vals):.1f}")
        worst = max(alias_case(n, 0, **kw) for n in NOTES)
        row.append(f"{worst:.1f}")
        rows.append(row)
        print(row, flush=True)
    A.table("LEGION: alias to signal, A-weighted, C4 to C7 (dB)", ["Setting", "1X", "2X", "4X", "8X", "Reference", "Worst at 1X"], rows)


def part_dc():
    rows = []
    for name, kw in [("as it comes", {}), ("HIGHPASS off", dict(hp=0)), ("FEEDBACK 100", dict(feedback=100)),
                     ("FEEDBACK 100, HIGHPASS off", dict(feedback=100, hp=0)), ("LOCK", dict(lock=1)),
                     ("COUPLING -100, HIGHPASS off", dict(coupling=-100, hp=0))]:
        row = [name]
        for os_ in OSES:
            vals = []
            for note in (36, 48, 60, 72):
                x, _ = A.render("legion", os=os_, note=note, seconds=3, **kw)
                vals.append(abs(x[RATE:, :].mean()))
            row.append(f"{20 * np.log10(max(vals) + 1e-12):.0f}")
        rows.append(row)
        print(row, flush=True)
    A.table("LEGION: DC at the output, one key (C2 to C5), the most (dBFS)", ["Setting", "1X", "2X", "4X", "8X"], rows)


def part_zipper():
    rows = []
    for what, frm, to in (("detune", 0.2, 0.9), ("mix", 0.1, 0.9), ("coupling", 0.2, 0.9)):
        for over in (0.1, 0.5):
            row = [what.upper(), f"{over} s"]
            # The knob itself, as the saws see it (settingNow), against the smooth half cosine.
            k, _ = A.render("legion", os=0, note=57, seconds=over + 0.3, sweep=what, **{"from": frm}, to=to, at=0.05,
                            over=over, tick=512, curve=1, knob=1)
            v = k[:, 0]
            v = v - v.mean()
            n = len(v)
            p = np.abs(np.fft.rfft(v * np.hanning(n))) ** 2
            f = np.fft.rfftfreq(n, 1 / RATE)
            row.append(f"{10 * np.log10(p[f >= 70].sum() / p.sum()):.1f}")
            # (No "added to the sound" as analyze.py's: the seven saws' beating hangs on the knob's exact path, so any
            # two sweeps not the same to the sample differ by -9 to -22 dB in their spectra, steps or none: it measures
            # the beating, not the steps. Tried 2026-12-03 against the module's voice and against a value every sample.)
            rows.append(row)
            print(row, flush=True)
    A.table("LEGION: zipper, a macro swept as a MOD sweeps it (dB)", ["Macro", "Sweep", "knob above 70 Hz"], rows)


def part_level():
    rows = []
    for preset in range(10):
        x, _ = A.render("synth", name="legion", preset=preset, notes="48", seconds=2.0, hold=1.5)
        held = x[int(0.6 * RATE):int(1.4 * RATE)]
        rows.append([preset, f"{20 * np.log10(np.abs(x).max()):.1f}", f"{10 * np.log10(np.mean(held ** 2) + 1e-30):.1f}"])
    A.table("LEGION: one key (C3), each preset (dBFS)", ["Preset", "Peak", "RMS held"], rows)


if __name__ == "__main__":
    for part in sys.argv[3:] or ["folds", "dc", "zipper", "level"]:
        globals()[f"part_{part}"]()
