# The interactive manual's recordings

Five short WAVs (48 kHz, 16-bit, mono) that `scripts/interactive-manual.sh` gives the program with `--samples`, so the
kit's EDIT column, the slices, the sampler and the list of recordings show something in the website's manual.

| File | What |
| --- | --- |
| `break.wav` | a drum break, two bars at 120 BPM (kicks, snares, hats) |
| `hits/kick.wav`, `hits/snare.wav`, `hits/hat.wav` | one hit each, in a folder (the list of recordings shows folders) |
| `pad.wav` | a soft C major chord, 2.5 s |

**Made from nothing** by `scripts/manual_samples.py assets/manual-samples` (sines and seeded noise, Python's own
`wave` module): nothing downloaded, nobody's recording. Running it again writes the same bytes.
