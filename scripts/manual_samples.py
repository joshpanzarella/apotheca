#!/usr/bin/env python3
"""The interactive manual's recordings (docs/plans/interactive-manual-plan.md), made from nothing, into FOLDER
(committed as assets/manual-samples/; its README says the same):

  break.wav   a mono drum break, two bars at 120 BPM (clip_samples.py's): uneven hits for the slices and AT HITS
  pad.wav     a soft C major chord, two and a half seconds: the sampler's and CLOUD's recording
  hits/       a folder (the list of recordings shows its folders): kick.wav (a falling sine), snare.wav (noise and
              a tone), hat.wav (noise)

Only sines and seeded noise: nothing downloaded, nobody's recording, the same bytes on every desk.

usage: manual_samples.py FOLDER
"""
import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from clip_samples import RATE, drum_break, write  # noqa: E402


def one_shot(seconds, voice):
    return [voice(i / RATE) for i in range(int(seconds * RATE))]


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    folder = sys.argv[1]
    os.makedirs(folder, exist_ok=True)
    rnd = random.Random(11)
    write(os.path.join(folder, "break.wav"), drum_break())
    hits = os.path.join(folder, "hits")
    os.makedirs(hits, exist_ok=True)
    write(os.path.join(hits, "kick.wav"),
          one_shot(0.35, lambda t: 0.9 * math.sin(2 * math.pi * (48 * t + 110 * (1 - math.exp(-t * 28)) / 28)) * math.exp(-t * 10)))
    write(os.path.join(hits, "snare.wav"),
          one_shot(0.25, lambda t: (0.55 * (rnd.random() * 2 - 1) + 0.3 * math.sin(2 * math.pi * 185 * t)) * math.exp(-t * 17)))
    write(os.path.join(hits, "hat.wav"), one_shot(0.08, lambda t: 0.4 * (rnd.random() * 2 - 1) * math.exp(-t * 55)))
    freqs = [261.63, 329.63, 392.0, 523.25]

    def pad(t):
        swell = min(1.0, t / 0.4) * min(1.0, (2.5 - t) / 0.6)
        s = sum(math.sin(2 * math.pi * f * t) + 0.25 * math.sin(2 * math.pi * 2.003 * f * t) for f in freqs)
        return 0.16 * swell * s

    write(os.path.join(folder, "pad.wav"), one_shot(2.5, pad))


if __name__ == "__main__":
    main()
