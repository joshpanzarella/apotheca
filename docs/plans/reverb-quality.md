# Reverb quality: what is wrong with ROOM and HALL, and what better would take

Written 2026-12-01 (branch `reverb-study`). **A study: no sound in the program changed.** Nothing here has been
heard, and nothing has run on the handheld. Every number comes from renders of the real engine code on the desk
(`tools/reverb_study.cpp`) measured by `tools/reverb_metrics.py`. Handheld costs are worked out from instruction
counts (speed-plan.md's rule) and are estimates.

## The owner's decision (2026-12-01)

"When you are considering the effects plan, do not consider previous songs. Nothing is shipped so we do not need to
worry about backwards compatibility. Please go with the best version that's acceptable for this application."

So: **no pin, no "OLD" types, no new kinds where a rebuild will do.** ROOM and HALL are rebuilt in place (their
kinds, words and places stay; their sound changes), on the best engine that fits the handheld: the **16-line**
candidate. The old five's clicks on a jumping setting are fixed (they glide like every other effect), and DRIVE's
aliasing is fixed with the drive family's. Where this document says "pinned", "cannot be fixed" or "a new type",
read it as written before this decision.

## The answer

- **ROOM is a 1960s design and measures like one.** It rings metallic, its echoes come in a grainy trickle, and it
  flutters at about 25 Hz. It is the pinned old REVERB, so **it cannot be fixed. A better room has to be a new type.**
- **HALL's tail is good. Its first 100 ms are not.** The wash is smooth and wide, but the start is a "slap": too
  sparse, too loud against the tail, with a flutter at the shortest line (26 ms). It is also darker than a real hall,
  and its long bends smear the pitch.
- **A 16-line candidate**, built in the study tool only, reaches the "good reverb" figures on every measure. It
  costs **about 2 to 3 times HALL**: some 4 to 7% of a handheld core per copy (an estimate).
- **Freeze pays for it.** Freezing one synth track gives back about 6 to 18% of a handheld core (an estimate). The
  new reverb on the SPACE bus would cost about 2 to 5% more than HALL does today.
- **The other effects need little.** The modulation and delay effects measure clean. The drive family aliases (bright
  "fizz" that does not follow the note), and the old five step when a setting jumps. Those are pinned, so only new
  types can change them.

## 1. What ROOM and HALL are today

### The REVERB family

| Type | Kind (number) | Word in songs | Pinned? | What it is |
| --- | --- | --- | --- | --- |
| **ROOM** | Reverb (4) | `reverb` | **Yes, to the bit** (one of the old five) | Schroeder: 4 combs + 2 allpasses a side |
| **HALL** | Hall (7) | `hall` | By its own test (`testHall`), not by the five-rule | An 8-line FDN (definitions below) |
| SPRING | Spring (13) | `spring` | By its test | A spring model at a fifth of the rate |
| PLATE | Plate (14) | `plate` | By its test | Dattorro's plate tank, with 4 extra smears |
| BLOOM | Bloom (31) | `bloom` | By its test | An 8-line tank with a 64-tap swell |
| SHIMMER | Shimmer (32) | `shimmer` | By its test | The same tank with an octave shifter |

Words used below:

- **Comb**: a delay line fed back into itself. One alone repeats an echo every N ms, which you hear as a pitch.
- **Allpass / "smear"**: a short delay that spreads a click into a burst without changing the tone on average.
- **FDN** (feedback delay network): several delay lines whose outputs are mixed into each other's inputs every
  trip. More lines and a full mixing matrix give more echoes and more resonances. The modern standard (Jot 1991).
- **Bend / modulation**: a line's length moved slowly so its resonances do not ring on one note.

### ROOM (engine/src/fx/reverb.cpp, pinned)

| Part | Value |
| --- | --- |
| Network | 4 parallel combs, then 2 allpasses, **per side**. Left and right are separate rooms |
| Comb lengths | 29.73, 33.71, 37.97, 42.19 ms (right side +0.53 ms each) |
| Allpasses | 5.03 and 1.67 ms, gain 0.5 |
| SIZE (0 to 1) | **Only the feedback**, 0.70 to 0.98. The lines never change length, so SIZE is really "how long" |
| DAMPING | A one-pole low-pass in each comb's loop, 1.2 to 16.8 kHz |
| MIX | Dry eases to half as wet comes up (not equal power) |
| Pre-delay, early echoes, modulation | **None.** The first sound is always the shortest comb, at 29.7 ms |
| Memory | about 58 KB |

### HALL (engine/src/fx/hall.cpp)

| Part | Value |
| --- | --- |
| Network | 8 lines, Hadamard-mixed (energy in = energy out), left feeds the even lines, right the odd |
| Line lengths | 37.1 to 101.9 ms at SIZE full, times 0.25 + 0.75 SIZE (26 to 71 ms at the default 60%) |
| Before the lines | Pre-delay 2 to 30 ms (tied to SIZE), then 4 smears a side: 3.6 to 13.4 ms, gains 0.6 to 0.7 |
| Out | **Half of the smeared input goes straight out** (`kEarly` 0.5), plus 4 lines a side at 0.42 |
| DECAY | 0.3 to 20 s, a true RT60 (time to fall 60 dB) |
| TONE | Above a corner of 600 Hz to 12 kHz, the tail lasts **0.3** of DECAY. Above 50%, lows under 200 Hz shortened too |
| Bends | All 8 lines, 0.4 ms either way, 0.31 to 0.67 Hz, worked out every 8 samples |
| Memory | about 284 KB (8 rings of 8192 floats, the gap, the smears) |

### How an improvement fits the pinned rules

- **ROOM cannot change.** A better room is a **new `EffectKind` appended (36 or later) with a new word**. Old songs
  say `reverb` and keep the old sound to the bit.
- **HALL could change in place**, but HALL is on every song's SPACE bus (`kNewSongBus`), so every song would sound
  different. The house way (as BAND was added beside EQ) is **a new kind beside it.**
- **TYPE carry works for free** if the new types keep HALL's setting names and scales: SIZE, DECAY ("2.0 S", the
  same curve), TONE, MIX, MIX fourth. Then a TYPE change from HALL carries all four to the bit, and their
  automation lanes move as they do today (files.md, "Changing TYPE carries settings by NAME").
- **The place in the list is free** (`kList`), so the new HALL can sit where HALL is and the old one move to the end.
- **One trap:** a song with no `busfx` line gets `kNewSongBus`. If the new HALL becomes the new-song default, old
  bus-less songs need their own constant that stays `Hall`, or they change too.
- A "version" field inside one kind would be new file machinery. **New kinds need none.**

## 2. Why they do not sound good: the measurements

**How it was measured.** Each type rendered through `makeEffect` on a bus (wet only, MIX full), 48 kHz stereo,
64-sample blocks, flush-to-zero on as in the program. Sounds: a centred click, a snare (body and noise burst),
a C major saw chord held 2 s, a held 1 kHz sine, white noise. Each measure was also run on a **reference: Gaussian
noise falling exponentially**, which is what an ideal late tail is (Schroeder 1962; Abel and Huang 2006).

The measures, in plain words:

| Measure | What it catches | Good |
| --- | --- | --- |
| **Echo density (NED)** in the first 0-20, 20-50, 50-100 ms after the first sound | Grainy, "rattly" starts | Near **1.0** (as dense as noise). Abel and Huang 2006 |
| **Ringing (fine SD)**: the tail's long spectrum, how far each frequency stands off the smooth curve | Metallic tone; notes that ring on | **5.6 dB** is noise. Its 99.9th percentile: 8.3 dB |
| **Flutter**: a repeating bump in the fall (4-60 Hz) | Buzzy "boing-boing" flutter echo | Noise's own figure is 10.3 dB; under that is smooth |
| **Bumpiness (env SD)** of the fall | Uneven, lumpy tail | Noise: 0.4 dB |
| **RT60 by octave**, and the bass ratio (BR) and treble ratio (TR) | Boomy, dull or tinny | Halls: BR about 1.1-1.25, TR about 0.8-0.9 (Beranek 2004) |
| **EDT/RT** (how fast the first 10 dB falls against the whole) and **C80** (first 80 ms against the rest) | "Slap then thin tail" | EDT about equal to RT; C80 about -4 to +2 dB in halls (ISO 3382-1 measures; Beranek) |
| **ICC**: how alike left and right are | A narrow, mono tail | Under 0.2 |
| **1 kHz width, wander** (held sine) | Pitch smear, chorusing | Small width; wander is a taste call |

### The results (defaults unless named)

| | First sound | NED 0-20 / 20-50 / 50-100 ms | Ringing (fine SD) | Flutter | Bumpy | EDT/RT | C80 | TR | ICC |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| *Reference (noise)* | 0 ms | 0.98 / 1.04 / 0.96 | 5.6 dB | 10.3 | 0.4 | 0.99 | -1.4 | 1.0 | 0.00 |
| **ROOM** | **29.8 ms** | **0.19 / 0.26 / 0.34** | **19.1 dB** | **18.9** | 2.5 | **0.43** | 7.9 | 0.57 | 0.02 |
| ROOM, SIZE 100% | 29.8 ms | 0.19 / 0.25 / 0.34 | 18.8 dB | 17.5 | 2.3 | 0.62 | 0.5 | **0.25** | 0.05 |
| **HALL** | 18.8 ms | **0.20 / 0.58** / 0.78 | 6.2 dB | **13.4** | 1.1 | **0.60** | **+4.1** | **0.62** | 0.02 |
| HALL, SIZE 100% | 30.0 ms | 0.21 / 0.49 / 0.64 | 6.1 dB | 6.3 | 1.1 | 0.74 | 2.3 | 0.65 | 0.00 |
| HALL, TONE 80% | 18.8 ms | 0.20 / 0.58 / 0.80 | 6.1 dB | 10.6 | 0.8 | 0.69 | 3.0 | 0.87 | 0.02 |
| HALL, DECAY 5.9 s | 18.8 ms | 0.20 / 0.57 / 0.80 | 6.1 dB | 8.8 | 1.2 | **0.44** | 2.2 | 0.61 | 0.01 |
| PLATE | 18.9 ms | 0.96 / 0.99 / 1.01 | 7.6 dB | 7.5 | 0.7 | 0.93 | -3.3 | 0.94 | 0.00 |
| SPRING | 3.3 ms | 0.60 / 0.82 / 1.04 | 23.3 dB | 6.5 | 16.7 | 1.05 | 4.4 | 0.81 | **0.68** |
| BLOOM | 69.7 ms | 0.63 / 0.76 / 0.90 | 7.1 dB | 8.0 | 0.9 | (a swell) | | 0.86 | -0.01 |
| SHIMMER | 43.8 ms | 0.39 / 0.74 / 0.88 | 6.8 dB | 7.1 | 0.7 | 0.87 | -3.9 | 0.90 | 0.07 |
| **Candidate hall (16 lines)** | 12.2 ms | **0.90 / 0.99 / 0.98** | **6.35 dB** | **8.1** | 0.9 | 0.72 | **0.0** | **0.79** | 0.01 |
| Candidate hall (8 lines) | 12.2 ms | 0.90 / 0.97 / 0.98 | 7.4 dB | 8.4 | 1.0 | 0.78 | -1.2 | 0.78 | 0.00 |
| **Candidate room (16 lines)** | 3.1 ms | **0.96 / 1.02 / 0.98** | **6.4 dB** | **8.2** | 1.0 | 0.90 | 5.3 | 0.84 | -0.06 |

RT60 by octave (seconds; DECAY reads 2.0 S for HALL and PLATE):

| | 125 | 250 | 500 | 1k | 2k | 4k | 8k | Bass ratio |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| ROOM | 2.00 | 1.82 | 1.76 | 1.62 | 1.22 | 0.71 | **0.36** | 1.13 |
| ROOM, SIZE 100% | 12.4 | 11.8 | 10.2 | 6.8 | 3.1 | 1.1 | **0.43** | **1.43** |
| HALL | 1.99 | 1.90 | 1.96 | 1.72 | 1.33 | 0.93 | **0.72** | 1.06 |
| PLATE | 1.54 | 1.91 | 2.03 | 2.13 | 2.04 | 1.88 | 1.59 | 0.83 |
| Candidate hall | 2.33 | 2.23 | 2.03 | 1.91 | 1.71 | 1.41 | 0.98 | 1.16 |

### What that means for ROOM (pinned)

- **Metallic.** Its tail spectrum stands **19 dB** off smooth (noise: 5.6). Four combs give too few, too even
  resonances. This is Schroeder's design as published in 1962; even Freeverb (2000) doubled it to 8 combs + 4 allpasses.
- **Grainy start.** Echo density stays at 0.2-0.34 for the first 100 ms and reaches 0.8 only after **230 ms**.
- **Flutter.** A repeating bump at 24.7 Hz (40 ms): the combs' echoes, heard as a buzz on drums.
- **Late and with no room in it.** Nothing comes out before 29.8 ms at any SIZE. No early echoes.
- **SIZE does not change the size.** It only lengthens the ring, to 11 s, and then the low end piles up:
  white noise in comes out **+3 to +5 dB under 250 Hz** and **-10 dB at 8-16 kHz**. A chord comes out 6 dB louder
  than it went in (wet only), peaking at +0.4 dBFS: **it can clip at SIZE 100%.**
- **Small numbers:** at SIZE 0 to 60% it makes about 11,800 denormal samples in 30 s with flush-to-zero off. The
  program runs with it on, so this costs nothing today.

### What that means for HALL

- **The tail is fine.** Ringing 6.2 dB (noise 5.6), stereo unrelated (0.02), level right, no small numbers.
- **The first 50 ms are sparse.** Echo density 0.20 then 0.58; it takes **60 ms after the first sound** to reach 0.8.
  PLATE is dense from the first millisecond.
- **"Slap, then a thin tail."** The first 10 dB falls 1.7 times as fast as the rest (**EDT/RT 0.60**, 0.44 at a
  6 s DECAY), and the first 80 ms hold **4 dB more** than the rest. The cause is in the design: half of the smeared
  input goes straight out (`kEarly` 0.5, hall.cpp:258). The room then sounds smaller and shorter than DECAY says.
- **A flutter at its shortest line.** A bump every **26.0 ms** (38.5 Hz), which is exactly the shortest line at
  SIZE 60% (37.1 x 0.7). At SIZE 100% and 20% it moves out of the range and the figure drops to 6.
- **Dark.** At the default TONE the tail above 2 kHz dies fast: **treble ratio 0.62**, 8 kHz lasting 0.42 of 1 kHz.
  Real halls measure about 0.8. TONE 80% gets to 0.87, so this is partly the default and partly "highs last 0.3".
- **Pitch smear.** A held 1 kHz sine comes back **5.3 Hz wide** (PLATE 2.0, the candidate 4.0), from the
  0.4 ms bends. Its level wanders 15 dB. That is the price of no ringing; the candidate gets the same smoothness
  with less bend because it has twice the lines.

### Gain staging

Wet only, MIX full: no type clips except ROOM at SIZE 100% (above). HALL's snare peaks at -7.4 dBFS and its RMS
sits 2.3 dB under the dry snare's; PLATE and HALL are within 1 dB of each other. Level is not a problem.

## 3. What better would take

### The candidate (in the study tool only)

`Candidate` in tools/reverb_study.cpp. Its settings were found by trying (`reverb_study --try`):

- **6 short smears before the lines** (0.8 to 8.4 ms, gain 0.65): dense from the first millisecond.
- **8 early echoes a side, read after the smears** (each a burst, not a click), over 40 ms, at a level that puts
  C80 near 0 dB. This is Moorer's (1979) tapped delay, made dense.
- **16 lines**, 19 to 89 ms, each a prime number of samples, a 16 x 16 Hadamard mix.
- **Two shelves per line** (Jot 1991): highs above 4 kHz last 0.5 of DECAY, lows under 250 Hz 1.2 of it.
- **Every line bent 0.15 ms** (HALL: 0.4), read with straight-line interpolation.
- The room version: lines 11 to 47 ms, early echoes over 25 ms, bends 0.2 ms.

**The trade-off it shows**: bends against ringing.

| Candidate hall, 16 lines | Ringing (fine SD) | 1 kHz width | Desk cost |
| --- | --- | --- | --- |
| No bends | **10.1 dB** (metallic) | 0.7 Hz | 0.39% |
| Bends 0.06 ms | 7.1 dB | 1.3 Hz | 0.45% |
| **Bends 0.15 ms** | **6.35 dB** | 4.0 Hz | 0.44% |
| 8 lines, bends 0.15 ms | 7.4 dB | 2.7 Hz | 0.29% |

### The options

Costs: desk from `reverb_study --time` (as `bench` times an effect). Handheld from callgrind instructions in one
second of sound: **an effect alone runs about 1.5 G desk instructions a handheld core-second, a whole song
about 0.95 G** (speed-plan.md section 0; PLATE alone measured 2.3% on the device for 34 M). Estimates.

| Option | What it fixes | Desk | Instr./s | Handheld, alone / in a song | Memory |
| --- | --- | --- | --- | --- | --- |
| ROOM today | | 0.06% | 12 M | 0.8% / 1.3% | 58 KB |
| HALL today | | 0.16-0.20% | 33 M | 2.2% / 3.5% | 284 KB |
| PLATE today | | 0.15-0.23% | 30 M | 2.0% / 3.2% (2.3% measured) | |
| **A. HALL retuned, 8 lines** (6 smears, early echoes after them, kEarly gone, bends 0.15 ms, TONE's highs 0.5) | Sparse start, slap, flutter, darkness, smear | 0.29% prototype | 61 M prototype; **35-45 M** with HALL's tricks (estimate) | **2.3-3% / 3.7-4.7%** | about 280 KB |
| **B. 16-line FDN** (the candidate) | All of A, and less ringing at a smaller bend | 0.44% prototype | 100 M prototype; **55-75 M** with HALL's tricks (estimate) | **3.7-5% / 5.8-7.9%** (prototype: 6.7% / 10.5%) | 650 KB as built; about 170 KB with each ring its own size |
| C. Cubic reads in B | Nothing measured | +0.21% | | +2-3% | |
| D. Convolution, a 2 s stereo IR, 256-sample partitions | Any sound, if we had the IRs | (not built) | about 145 M multiply-adds a second, by arithmetic | **about 7-15%**, and 3 MB streamed each block (past the cache) | about 3 MB |
| E. A new ROOM on B's code with short lines | Everything wrong with ROOM | 0.44% prototype | same as B | same as B | |

- **"HALL's tricks"** are what made HALL cheap: the loop on locals, bends worked out every 8 samples, plain reads
  when nothing moves, sleeping when silent (engine.md). The prototype has none of them. Its parts: bends +12%,
  early echoes +7%, two extra smears +3%.
- **Convolution is out.** It is several times B's cost, cannot follow SIZE or DECAY without a new IR, adds 5 ms of
  delay at 256-sample partitions, and needs IR files to manage.
- **The candidate is not finished**: it makes 245,000-360,000 denormal samples in 30 s with flush-to-zero off
  (HALL's floor trick fixes that), does not glide, does not sleep, and its level was not trimmed (its chord sits
  6 dB under HALL's). Those are known house rules, not open questions.

### How many fit

| Where | Today's HALL | Option B (estimate) |
| --- | --- | --- |
| On the SPACE bus (one per song) | 2.2-3.5% of a core | 3.7-7.9% |
| One on every one of 12 tracks | 26-42% | 44-95%: **too much unless the tracks are frozen** |
| The busiest song's 6 HALLs | 13-21% | 22-47% |

**What freezing gives back** (estimates from measured.md's desk figures times 13 to 20): a synth track is about
**6-18% of a handheld core** (FM-6 8 notes 6-10%; JAX-EP 6 notes 7-11%; Phazed 8 notes 12-18%), plus 1-6% for each
of its effects. A frozen track plays a file, which was not timed but should be close to a sample voice. So:

- **The SPACE bus upgrade costs about a third of one frozen track** (+1.5-4.5% over HALL).
- **A reverb inside a frozen track costs nothing after the freeze**: it is in the file. So a dear reverb on a track
  is affordable for anyone who freezes, and only the SPACE bus copy runs all the time.

## 4. The rest of the effects, briefly

Measured with the same tool: a 4987 Hz sine at 0.8 into the drive family (aliases: tones that do not belong to the
note's harmonics, heard as "fizz"); a 1 kHz sine through the modulation and delay effects (spurs: stray tones);
white noise (top-end loss from reading between samples); a setting jumped end to end in one block (a click above
5 kHz, "zipper").

| Rank | Effect | Measured | Gain from a pass | Effort |
| --- | --- | --- | --- | --- |
| 1 | **FOLD** | Aliases **-20.6 dB** under the harmonics, even at 4x | Clear on high notes | Medium: antiderivative anti-aliasing (ADAA) for its folder. +1-3% a copy (estimate) |
| 2 | **SATURATE HARD** | -27.3 dB (TAPE curve: -39.5) | High notes at high DRIVE | Small: ADAA on one curve (effect-quality.md, "Maybe") |
| 3 | **FUZZ** | -24.4 dB at this harsh test (effect-quality.md predicted -52 on its saw test with the average, since built) | Small; mostly done | None now |
| 4 | **DRIVE** (pinned) | -27.2 dB; **-13.2 dB at DRIVE 100%** | Only as a new type; SATURATE already covers it | Owner's call; low |
| 5 | **FILTER, ROOM, DELAY** (pinned) | A jumped setting clicks: **+44, +47, +28 dB** over the steady top. Every new effect: 0 to +3 dB | Clicks on MOD steps and scene changes | Pinned: they must not glide (engine.md). Only by a new type, or the owner relaxing the pin |
| 6 | CHORUS, FLANGER, PHASER, ENSEMBLE, TREMOLO, PITCH, WAH | Stray tones **-110 to -170 dB** | None | None |
| 7 | TAPE, PING, DELAY, DUB | Stray tones -84 to -101 dB; top end within 0.4 dB (PING, DELAY), TAPE -3.3 and DUB -4.7 dB at 20 kHz (their tone, by design) | None | None |
| - | CRUSH, WEAR | Aliases -4.5 / -7.2 dB | It is what they are for | None |

The remaining "maybe" rows of effect-quality.md (COMP, FLANGER's sinc, COMB's 6-point read, VOWEL's widths,
SPRING's wobble, TAPE's flutter) still stand; this study found nothing to move them up.

## 5. The plan

### Batches, in order

| Batch | What | Acceptance (numbers, by `reverb_study` and `reverb_metrics.py`, at the defaults unless named) |
| --- | --- | --- |
| **R1. The new HALL** (**done 2026-12-01, in place**: kind 7 rebuilt, not a new kind; see "As built") | A new kind (36), one FDN engine shared with R2 (as `tank.hpp` is), 16 lines. SIZE, DECAY, TONE, MIX named and scaled as HALL's. Early echoes from SIZE, pre-delay from SIZE. All the house rules: glides, `soundOnly()`, sleeps, same however cut into blocks, HALL's small-number floor | NED **≥ 0.9** in 0-20 and 20-50 ms after the first sound (HALL 0.20, 0.58). Ringing **≤ 6.5 dB** and its 99.9th percentile ≤ 10.5 (HALL 6.2, 10.4). Flutter **≤ 9** (13.4). Bumpy ≤ 1.0 dB. **EDT/RT ≥ 0.75** (0.60), **C80 -2 to +2 dB** (+4.1). TR 0.75-0.9 at TONE 50% (0.62), BR 1.0-1.25. ICC ≤ 0.1. RT60 at 500 Hz-1 kHz within 10% of DECAY at 15 settings (as testHall). 1 kHz width ≤ 4 Hz (5.3). Held chord within 1 dB of HALL's level. **No denormals** with flush-to-zero off. Cost **≤ 0.40% desk, ≤ 75 M instructions a second**, then SPEED TEST on the device |
| **R2. The new ROOM** (**done 2026-12-01, in place**: kind 4 rebuilt; see "As built") | A new kind (37) on R1's engine with short lines (11-47 ms) and a closer, denser set of early echoes. ROOM's settings: SIZE (now a real size), DAMPING, MIX, so a TYPE change from the old ROOM carries | First sound ≤ 5 ms. NED ≥ 0.9 from 0 ms. Ringing ≤ 7 dB (ROOM 19.1). Flutter ≤ 9 (18.9). Under 250 Hz within +2 dB of 1 kHz with white noise, and **no clipping** with the test chord at SIZE 100%. Same house rules and cost line as R1 |
| **R3. The defaults** (**done by the rebuild**: `kNewSongBus` names `Hall`, which is the new one; no old HALL is kept, by the owner's decision) | Point `kNewSongBus` at the new HALL, with a separate constant so a song with no `busfx` line keeps the old HALL. Factory presets that name HALL or ROOM left alone unless the owner says | `effects_test --print` unchanged for every old render. An old song (with and without `busfx`) the same to the bit |
| R4. Drive aliasing (**done 2026-12-01** with the whole drive family: see "The drive family" below) | FOLD's ADAA, then SATURATE HARD's | Aliases ≤ -45 dB at the 4987 Hz test; cost ≤ +3% handheld each (estimate) |

PLATE, SPRING, BLOOM and SHIMMER measured well enough to leave alone (PLATE is the best of today's on every measure
but ringing, 7.6 dB).

### The owner's calls

1. **New types, or change HALL in place?** In place changes every song's SPACE bus. New types keep old songs exact.
   Recommended: **new types**.
2. **Names.** For example the new ones are HALL and ROOM, and the old ones become "HALL OLD" and "ROOM OLD" (or
   "CLASSIC") at the end of the list. The word in song files cannot change; only what the screen shows.
3. **The new HALL as the SPACE bus default for new songs?** Recommended: yes, after you have heard it.
4. **16 lines or 8?** 16 measures better (ringing 6.35 against 7.4 dB) at about 1.6 times the cost. Recommended:
   16, falling back to 8 if SPEED TEST says the busiest song does not fit.
5. **The pinned five's clicks** (FILTER, ROOM, DELAY on a MOD or a scene change): leave them, or allow a glide that
   changes old songs that move those settings. Recommended: leave them; new types cover it.

### What only your ears can judge

- Whether 0.15 ms bends sound like a slight chorus on held notes (the candidate's 1 kHz tone is 4 Hz wide).
- The early echo pattern's "room" character, and its level.
- TONE's default brightness. The numbers say HALL is darker than a real hall; you may like it dark.
- Whether the old HALL's "slap" is what you want on drums.
- Whether the old ROOM's metallic sound is a character worth keeping in the list.

## As built (2026-12-01): R1 and R2 done, in place

ROOM (kind 4, `reverb`) and HALL (kind 7, `hall`) were rebuilt on one 16-line engine, `engine/src/fx/fdn.hpp`
(engine.md, "ROOM and HALL on one 16-line engine"). Their numbers, words, places, setting names and scales are
the old ones; the sound is new. The SPACE bus of a new song gets the new HALL with no change (`kNewSongBus`).
**Nothing here has been heard, and nothing has run on the handheld.**

### Before and after, every measure of section 2 (the Python readers, defaults, one take)

| | First sound | NED 0-20 / 20-50 / 50-100 | Ringing (fine SD / 99.9th) | Flutter | Bumpy | EDT/RT | C80 | TR | BR | ICC tail | 1 kHz width | Chord level | Denormals in 30 s |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| ROOM before | 29.8 ms | 0.19 / 0.26 / 0.34 | 19.1 / 12.0 dB | 18.9 | 2.47 | 0.43 | +7.9 | 0.57 | 1.13 | 0.02 | 0.67 Hz | -0.9 dB | 11,834 |
| **ROOM after** | **2.0 ms** | **0.98 / 1.01 / 0.99** | **6.18 / 10.0 dB** | **3.9** | 0.77 | 0.77 | +5.9 | 0.82 | 1.00 | 0.03 | 3.3 Hz | -1.1 dB | **0** |
| HALL before | 18.8 ms | 0.20 / 0.58 / 0.78 | 6.17 / 10.4 dB | 13.4 | 1.09 | 0.60 | +4.1 | 0.62 | 1.06 | 0.02 | 5.3 Hz | -1.0 dB | 0 |
| **HALL after** | 15.4 ms | **0.94 / 0.96 / 1.02** | **5.78 / 9.5 dB** | 9.5 (7.9 mean of 8 takes) | 1.08 (1.03 mean) | **0.79** | **-0.6** | **0.79** | 1.13 | 0.01 | **3.3 Hz** | **-0.7 dB** | **0** |

**ROOM at its corners** (after; before in brackets): SIZE 0% first sound 0.4 ms (29.8), ringing 7.1 dB (19.3);
SIZE 30% flutter 9.5 (18.1); **SIZE 100%: RT 2.0 s (11.2), ringing 6.1 dB (18.8), white noise under 250 Hz -0.9 to
+0.7 dB of 1 kHz (+3.0 to +5.4), 8 kHz -3.1 dB (-9.8), chord peak -1.9 dBFS (+0.4: it clipped)**. DAMPING 100%:
TR 0.48 (it is dark), bumpy 1.7.

**HALL at its corners**: every SIZE and TONE NED 0.93 to 1.0 from the start; ringing 5.7 to 6.0 dB; TONE 80% TR 0.87
(0.79 before), TONE 0% 0.50; DECAY 5.9 s EDT/RT 0.68 and C80 -3.4 (0.44 and +2.2 before), TR 0.64 (the lines'
reads dull the top a hair each trip, and a long tail makes more trips). RT60 at 500 Hz within 7% of DECAY at all
fifteen settings of testHall (3 SIZEs x 5 DECAYs).

**Against the acceptance lines**: every R1 line is met at the defaults but two, by a hair: the fall's bumpiness
1.03 to 1.08 (line 1.0; the old HALL 1.09) and flutter 9.5 in this one take (line 9; noise itself reads 10.3 on this
measure, and eight takes at other bend phases average 7.9, from 5.5 to 9.7). Every R2 line is met.

**Clicks** (section 4's test, a setting jumped end to end, dB over held still): ROOM SIZE -2.8 (+29.0 before),
DAMPING -0.5 (+11.5), MIX -0.7 (+46.9); HALL SIZE -4.0 (+7.8), DECAY -8.9, TONE -2.4, MIX -3.3.

### What it costs

| | Instructions a second (callgrind, one second of noise) | Desk, % of a core (`reverb_study --time`) | Handheld, estimated: alone / in a song | Memory a copy |
| --- | --- | --- | --- | --- |
| ROOM before / after | 12.3 M / **29.5 M** | 0.06% / 0.18% | 0.8 / 1.3% then **2.0 / 3.1%** | 58 KB / **142 KB** |
| HALL before / after | 33.4 M / **29.2 M** | 0.17% / 0.17% | 2.2 / 3.5% then **1.9 / 3.1%** | 284 KB / **245 KB** (its lines 173 KB) |
| The busiest song (six HALLs and SPACE's) | 1,438.8 M / 1,421.8 M (**-1.2%**) | | | |
| The typical song | 423.1 M / 418.9 M (-1.0%) | | | |

The study's estimate for option B "once optimised" was 55 to 75 M (3.7 to 5% alone); it came in at 29 M, under
today's HALL. The handheld figures use speed-plan.md's rule (1.5 G desk instructions a handheld core-second for an
effect alone, 0.95 G in a song). **SPEED TEST on the handheld is the next step**; nothing here ran there.

### The owner's calls still open

- The bends (HALL 0.3 ms, ROOM 0.2 ms): a held note comes back 3.3 Hz wide (the old HALL 5.3); the tail's notes drift
  a little less than the old HALL's (`ringOnOf` 0.10 against 0.06).
- TONE's middle is now a real hall's (TR 0.79); the old HALL was darker (0.62). TONE 25% is near the old sound.
- ROOM's SIZE now sets how long it rings as well as its size (0.3 to 2.4 s); the old ROOM rang to 11 s at full.
- The early echoes keep a sound's side (6 of 8 taps on its own side): 2.3 dB (HALL) to 3.8 dB (ROOM) in the first
  50 ms; the old HALL kept it 0.3 to 6 dB all through.
- No old ROOM or old HALL is kept (no "ROOM OLD"): the owner's decision of 2026-12-01 read as "rebuild in place".

### Mutants

Twenty mutants of `fdn.hpp`, each built and run against the tests named (a scratch tree): **20 killed**, three of them
only after a test was made sharper or pointed at the right test.

| Mutant | Killed by |
| --- | --- |
| 4 smearing stages, not 6 | testReverbQuality (8 checks: density, ringing) |
| every other early echo crossed (no side kept) | testRoom (3: the side) |
| no bends | testReverbQuality (2: ringing, the 1 kHz width) |
| never asleep | a hang (the stretch cap goes negative): ctest's time limit, not a check |
| the stretch not capped by the sleep | testRoom (2: block cuts) |
| bends worked out at a call's start | testRoom (3: block cuts) |
| no floor (kFdnFloor 0) | testRoom (4: TooSmall, flush on and off) |
| SIZE one glide, not two | testReverbQuality (4: clicks) |
| the dry sound always cleaned | testRoom (1: MIX 0 to the bit) |
| no low shelf | testHall (25: TONE's table, the lows' times); lived against testReverbQuality alone |
| the highs kept whole | testRoom (8: DAMPING); lived against testReverbQuality alone |
| one row of the mix for both sides | testReverbQuality (9: sides alike) |
| the feed not by DECAY | testRoom, testReverbQuality (5: levels) |
| the older read not carried | testReverbQuality (19) |
| lengths never rounded at rest | testRoom (1) |
| no soundOnly | testNotSound (40) |
| the early echoes jump, not slide | testReverbQuality (4: clicks) |
| bends not started again on waking | testRoom (1: woken as a fresh one) |
| a sign in the mix | testReverbQuality (2) |
| the gap read a sample late | testRoom (4), once its first-sound check was made exact (it lived at "within 12 samples") |

## BLOOM and SHIMMER as built (2026-12-01)

The owner: move BLOOM and SHIMMER onto the new engine "for a denser, smoother tail, keeping their character". Both
are now voices of `fdn.hpp` (engine.md, "BLOOM and SHIMMER on the 16-line engine"); their kinds (31, 32), words,
places, setting names and scales are the old ones, so TYPE carries; the sound is new. `fx/tank.hpp`, the 8-line tank
they shared, had no other user and is deleted. **Nothing here has been heard, and nothing has run on the handheld.**

**What of the old design was kept, and why**

- **BLOOM's swell, to its taps**: the 64 unevenly spread taps over the last BLOOM seconds, each later one louder,
  squares adding to 1, moved at most half a sample a sample. It is what makes BLOOM itself. Mono in, as before: a
  stereo swell would double its ring (0.75 MB) and its cost for a side the sixteen lines spread anyway.
- **SHIMMER's shifter**: the 40 Hz and 7 kHz cuts (four poles), two 60 ms grains read twice as fast on whole samples
  (an octave exactly), sin^2 windows adding to 1, the lost quarter given back, the wait paid for in DECAY. It now
  works on one group of four of the sixteen lines, side by side (one vector), inside the loop.
- **Not kept**: the 8 lines, the 4 smears, the 0.12 ms sway, the four-point reads, the ceiling of 64 (the new loop
  loses what DECAY says every way round), the in-cut. Neither gets a gap or early echoes (BLOOM's would answer at
  once; SHIMMER never had them).

**Before and after** (the Python readers, `reverb_study --render` / `reverb_metrics.py`, wet only, MIX full, a
click, at the usual settings unless named; BLOOM's tail measures from its swell's peak; ringing and flutter as the
mean of 8 clicks at other bend phases, `reverb_study --takes`)

| | First sound | NED 0-20 / 20-50 / 50-100 | Ringing (fine SD / 99.9th) | Flutter (8 takes) | Bumpy | TR | 8 kHz / 1 kHz RT | ICC tail | 1 kHz width | Denormals in 30 s |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| BLOOM before | 69.7 ms | 0.63 / 0.76 / 0.90 | 7.40 / 12.1 dB | 8.7 | 0.83 | 0.86 | 0.61 | -0.01 | 2.67 Hz | 0 |
| **BLOOM after** | 55.9 ms | **0.95 / 0.96 / 0.98** | **6.19 / 10.8 dB** | 9.4 | 0.93 | 0.85 | 0.52 | 0.02 | 2.67 Hz | 0 |
| SHIMMER before | 43.8 ms | 0.39 / 0.74 / 0.88 | 6.73 / 10.8 dB | 9.7 | 0.76 | 0.91 | 0.70 | 0.07 | 2.67 Hz | 0 |
| **SHIMMER after** | **20.9 ms** | **0.93 / 0.98 / 0.98** | **6.00 / 9.9 dB** | 9.5 | 0.85 | 0.86 | 0.60 | 0.00 | 2.67 Hz | 0 |
| SHIMMER full, before / after | | 0.39 / 0.74 / 0.89 ; 0.93 / 0.97 / 0.99 | 6.96 / 12.4 ; 6.60 / 11.8 dB | 9.1 ; 8.2 | | 0.94 ; 0.93 | 0.85 ; 0.78 | | | 0 |

Flutter's floor is noise's own 10.3 on this measure; both are under it before and after (the single take reads 7 to
12 either way). Ringing over 8 takes, BLOOM 0.29 s / 4 s: 7.65 / 7.24 dB before, 6.35 / 6.04 after.

**BLOOM's swell** (a click; the loudest 50 ms, its centre, `swell_metrics`):

| BLOOM | 0.05 s | 0.29 s | 0.69 s | 1.67 s | 4 s |
| --- | --- | --- | --- | --- | --- |
| Loudest at, before | 125 ms | 375 | 775 | 1675 | 4025 |
| **Loudest at, after** | 125 ms | **325 (-13%)** | **725 (-6%)** | 1675 | 3975 (-1%) |
| From 20 dB under its peak to it, before / after | | 264 / 262 ms | 572 / 563 | 1388 / 1380 | 3498 / 3502 |
| The reverb 50 ms after the click, against its peak, before / after | -11.7 / -5.0 dB | -33.0 / -24.9 | -41.7 / -33.9 | -50.4 / -41.4 | -57.9 / -47.1 |

The new swell peaks a hair sooner and its first 50 ms is 8 to 11 dB less far under the peak: the shortest of the
sixteen lines answers at 21 ms where the tank's answered at 44.

**SHIMMER's octave** (half a second of 440 Hz, then the tail: the octave and two octaves against the note, dB):

| Window | 0.5-1 s | 1-2 s | 2-3 s | 3-5 s |
| --- | --- | --- | --- | --- |
| 50% before: octave / two | -10.7 / -23.9 | -6.9 / -11.3 | +0.8 / -5.3 | +2.9 / +1.6 |
| **50% after** | **-7.2 / -14.7** | **+0.4 / -5.5** | +0.7 / +1.5 | **+5.4 / +4.0** |
| Full before | -5.5 / -13.1 | -0.2 / +0.9 | +7.4 / +7.4 | +11.3 / +13.7 |
| Full after | -2.0 / -3.1 | +4.2 / +3.9 | +7.4 / +14.6 | +6.9 / +11.9 |

At the usual 50% the octave comes sooner and ends louder; at full it comes sooner and climbs on out past 7 kHz sooner
(more trips a second), so the late octave is lower and a 20 s tail is 0.44 as long as at none (the tank 0.58).
Nothing goes down an octave either way (-52 to -65 dB). `testShimmer`'s tail at 1 to 3 s: 50% -5.7 dB, full -2.8
(the tank -12.7, -8.1). SHIMMER's share at full is 0.45 of the four lines (the tank's 0.3 of four of eight): tried
0.3, 0.45 and 0.6.

**The shifter's artifacts** (a held note at SHIMMER 50%, four notes averaged):

| | Octave's level SD | Flutter at the splices (33 Hz) | Power over 5 Hz off the octave | Fold-back: 9 / 14 / 15 kHz |
| --- | --- | --- | --- | --- |
| Before | 4.63 dB | 33.7 dB | -3.8 dB | -57.3 / -50.6 / -50.9 dB |
| **After** | 5.44 dB | **24.6 dB** | -4.4 dB | **-76.7 / -51.1 / -58.3 dB** |

(`testBloomShimmerQuality`'s own reader, at SHIMMER full: flutter 39.4 dB before, 23.6 after.) The level SD is a
little higher: the octave's level wanders with the room's moving notes, as a held note's does in any bent reverb.
Tried and not kept: the four lanes staggered an eighth of a window apart (24.7 dB, no better, and gathers cost);
grains of 80 and 100 ms (no better on four notes; 40 and 120 ms on one, no better); bends of 0.3 ms (the octave smears more: -2.6 dB
off it) and 0.12 ms (it rings more: 6.3 dB).

**Levels and clicks** (MIX full). The study's chord averaged over BLOOM 0.05 to 4 s: -1.64 dB before, -1.02 after;
over SHIMMER 0, 50%, full: +1.28 before, +1.35 after (`testBloomShimmerQuality`). Held white noise is then 1.6 to
1.9 dB under the old (-4.7 and -3.8 dB against -2.8 and -2.2): the new tails are darker at the very top, where white
noise has most of its power. BLOOM at its usual settings meets the chord 2.7 dB louder than the old (an average of
four takes; at other BLOOMs within 0.7 dB), its peak +1.7 dBFS (the old +0.9: both clip at MIX full with this chord).
Clicks, a setting jumped end to end (dB over held still): BLOOM's BLOOM -4.9, DECAY -17.4, TONE -7.8, MIX -11.6 (the
old MIX +4.7); SHIMMER's SHIMMER -47.7, DECAY -41.9, TONE -15.7, MIX -17.2.

**What it costs**

| | Instructions a second (callgrind, a second of noise) | Desk, % of a core (`reverb_study --time`, load 10) | Handheld, estimated: alone / in a song | Memory a copy |
| --- | --- | --- | --- | --- |
| BLOOM before / after | 88.7 M / **40.6 M** | 0.53-0.55% / **0.23-0.24%** | 5.9 / 9.3% then **2.7 / 4.3%** | 1,177 KB / **928 KB** |
| SHIMMER before / after | 64.1 M / **34.7 M** | 0.34-0.35% / **0.19-0.21%** | 4.3 / 6.7% then **2.3 / 3.7%** | 228 KB / 253 KB |

Handheld by speed-plan.md's rule (1.5 G desk instructions a handheld core-second for an effect alone, 0.95 G in a
song); **SPEED TEST on the handheld is the next step**. The busiest and typical songs hold no BLOOM or SHIMMER, and
ROOM's and HALL's arithmetic is untouched (`effects_test --print` the same to the bit), so their figures do not move.
Where the time goes: BLOOM's swell at rest is two weights a tap worked four samples at a time (9.7 M of its 40.6 M);
SHIMMER's shifter about 4 to 6 M; the rest is HALL's loop. Moving BLOOM reads each tap where it is on each sample, as
before (`bench`'s BLOOM TURNING row).

**No steady offset goes in** (found by `presets_heard_fm6`, the full suite, after the first numbers above). FM-6's
Bloom Strings came out 9.6 dB louder than on the old BLOOM (-8.4 dB against -18.0): the pad carries an offset, and
the sixteen lines add a held offset up in step trip after trip, **+15.7 dB over itself in BLOOM, +17.4 in SHIMMER**
(the old tank +5.6, +6.3). So what goes into their lines is cut under 20 Hz (a one-pole high-pass a side): an offset
now comes out -67 and -73 dB, 5 Hz -15.5 and -18.9 dB, 15 Hz -5.9 and +0.1, 40 Hz -5.2 and -1.6. Bloom Strings then
plays -18.5 dB (the other FM-6 presets with BLOOM or SHIMMER: within 0.5 dB of the old ones). Every figure above was taken again with it in (the same within a few hundredths but the two flutter
takes and the cost: +1.3 M and +1.5 M instructions a second). **ROOM and HALL had the same offset gain (+12.3 and
+14.1 dB) and now have the same cut (owner, 2026-12-01)**: on what goes into the room only, the dry sound untouched. A
0.25 offset now leaves 1.2e-5 and 1.4e-5 (it was 1.03 and 1.27). It moved ROOM at SIZE 0 a little shorter (RT60 0.28 to
0.25 s) and the held-still sweep levels a few hundredths; the pinned renders of ROOM's five and HALL's three and the
song sum were remade on purpose.

**Settings that glide a tick at a time.** ROOM and HALL glide a call at a time (the same however cut, settings at
rest). BLOOM and SHIMMER kept the tank's stronger rule: the same to the bit however the blocks are cut, settings
moving too, so their glides go a 64-sample tick at a time counted from waking, in two steps.

### Mutants (BLOOM and SHIMMER)

Twenty-six mutants of `fdn.hpp`'s new parts, each built and run against testBloom, testShimmer and
testBloomShimmerQuality (a scratch tree): **23 killed**, two of them only after a check was written (the swell read at
its resting places while it moves; MIX 0 written anyway). One lived and its line was taken out (the floor fed into
the shifter: nothing measured needed it, the flush on the bends' ticks does the work; the sums did not move). Two
live, both equivalent. (The first twenty-four were run before the 20 Hz cut went in; eight of them and the two on
the cut were run after it: all ten killed.)

| Mutant | Killed by |
| --- | --- |
| the swell not read (the sound straight in) | testBloom, testBloomShimmerQuality (17) |
| the moving swell read at its resting places | testBloom (1: the taps move), once that check was written |
| the swell moved at any speed | testBloom (2: lands, cuts) |
| the taps not worked out again on landing | testBloom (1: a click after landing) |
| asleep before the swell's ring is empty | testBloom (1: last sound) |
| BLOOM from the left alone | testBloom (1: both sides taken in together) |
| BLOOM's taps not worked out on waking | 56 checks |
| SHIMMER's wait not paid | testShimmer (2: the tail's length at SHIMMER full) |
| no 40 Hz cut | 17 (a steady offset builds up, ringing, levels) |
| no 7 kHz cut | testShimmer (2: fold-back) |
| the shifter's filters never flushed | holdsTheRules (TooSmall) |
| the lost quarter not given back | testShimmer (3) |
| MIX in one step, not two | the corners (4) |
| DECAY and TONE in one step | the corners (1) |
| TONE's corner stepped a tick at a time | the corners (2) |
| ticks counted per call, not from waking | holdsTheRules (2: cut four ways, settings moving) |
| the dry not kept part way through a tick | 6 (cuts, corners) |
| the gains not kept part way through a tick | 4 (cuts, corners) |
| MIX 0 written anyway | testBloomShimmerQuality (2: -0 kept), once that check was written |
| the shifter not started again on waking | holdsTheRules (2: woken as a fresh one) |
| no 20 Hz cut on the way in | testShimmer, testBloomShimmerQuality (3: a steady offset) |
| the 20 Hz cut's memory not taken off | the same (3) |
| SHIMMER's share stepped, not slid | the corners (1) |
| the floor into the shifter left out | lived; the line was taken out |
| **lives**: the grains read a sample late | an extra sample of wait in the shifter: no measure tells; the pinned sums do (testPinnedSound, 3) |
| **lives**: the feed's slide not counted as moving | the feed only moves with DECAY, which moves the gains too: equivalent |

### The owner's calls still open

- BLOOM's level: set by the study's chord on average; its usual setting meets that chord 2.7 dB louder than before.
- The top of a long tail is darker than the tank's (8 kHz against 1 kHz at DECAY 20 s: BLOOM 0.26, the tank 0.50),
  as HALL's: the straight-line reads dull the top a little each trip. Four-point reads would cost about +3 to 5 M a
  second (not built).
- SHIMMER full climbs out sooner (a 20 s tail 0.44 as long as at none; the tank 0.58).
- Woken, they are fresh within 1e-9, not to the bit (as ROOM and HALL); BLOOM sleeps 4.25 s after its tail.

## Listening files

**BLOOM and SHIMMER on the 16-line engine (2026-12-01)**: `/tmp/claude-0/-home-user/6e651755-2a5f-538c-83cf-2f4a940824c5/scratchpad/bloom-new/`.
`bloom_new_heard_snare.wav` / `_chord.wav` and `shimmer_new_heard_*` are in a track's slot at the usual MIX (30%), each
beside the old one (`*_old_heard_*`); `NAME_new_wet_*` and `NAME_old_wet_*` are wet only (ir, snare, chord) for
`bloom_default` and `shimmer_default`, with `bloom_b100_*_wet_chord` (a 4 s swell) and `shimmer_s100_*_wet_held440`
(a held A at SHIMMER full: the octave's grains). `reverb_study --render DIR bloom shimmer` makes the new ones again.

**The rebuilt ROOM and HALL (2026-12-01)**: `/tmp/claude-0/-home-user/6e651755-2a5f-538c-83cf-2f4a940824c5/scratchpad/reverbs-new/`.
`room_new_heard_snare.wav` / `_chord.wav` and `hall_new_heard_*` are in a track's slot at the usual MIX (30%), each
beside the old one (`room_old_heard_*`, `hall_old_heard_*`). `NAME_new_wet_*` and `NAME_old_wet_*` are wet only (ir,
snare, chord) for `room_default`, `room_size100`, `hall_default`, `hall_decay6s`. `reverb_study --render DIR room
hall` makes the new ones again. The study's files, below, are of the old ROOM and HALL.

All in `/tmp/claude-0/-home-user/6e651755-2a5f-538c-83cf-2f4a940824c5/scratchpad/reverb/` (32-bit float WAVs,
48 kHz stereo). The scratchpad can be cleared; `reverb_study --render DIR` makes them again in 15 s.

| File | What |
| --- | --- |
| `heard_reverb_snare.wav`, `heard_reverb_chord.wav` | ROOM in a track slot at its usual MIX |
| `heard_hall_snare.wav`, `heard_hall_chord.wav` | HALL the same |
| `heard_plate_snare.wav`, `heard_plate_chord.wav` | PLATE the same |
| `heard_candhall_*.wav`, `heard_candroom_*.wav` | The candidate hall and room at MIX 30%, equal power |
| `NAME_ir.wav`, `NAME_snare.wav`, `NAME_chord.wav`, `NAME_sine1k.wav`, `NAME_noise.wav` | Wet only, for NAME in: `room_default`, `room_size30`, `room_size100`, `hall_default`, `hall_size20`, `hall_size100`, `hall_tone80`, `hall_decay6s`, `plate_default`, `spring_default`, `bloom_default`, `shimmer_default`, `cand_hall16`, `cand_room16`, `cand_hall8` |
| `png/NAME_ir.png`, `png/NAME_snare.png` | Spectrograms (log frequency, 90 dB). ROOM's shows vertical stripes (the flutter) and horizontal lines (the ringing) |
| `other_*.wav` | The section 4 renders |

## How to run it again

```
cmake --build build --target reverb_study
./build/reverb_study --render DIR        # the renders (about 15 s)
python3 tools/reverb_metrics.py DIR --png  # every table above (numpy; PIL for the pictures)
./build/reverb_study --time              # desk cost
./build/reverb_study --try DIR NAME lines=16 bend=0.15 ...   # a candidate with other settings
valgrind --tool=callgrind --toggle-collect='*process*' ./build/reverb_study --one hall_default   # instructions
```

`ctest -R reverb_study` runs `--check`: every render finite, sounding and falling away.

## The drive family (2026-12-01)

Done next, in `docs/plans/drive-quality.md` (the whole of it: the target and its reasons, the tables, the method for
each, the tests, the listening files). In short, measured under 18 kHz (this study's section 4 counted what folds
back above it too, where the half-band stage is only part way shut and nobody hears):

| Type | Fold-back, 1009 Hz at 0.8, worst DRIVE | 3011 Hz at 0.25 | 4987 Hz at 0.8, usual | Cost, M instructions a second |
| --- | --- | --- | --- | --- |
| DRIVE | -27 → -65 dB | -23 → -62 | -34 → -94 | 13.1 → 19.8 |
| SATURATE TAPE / HARD | -92 → -91 / -55 → -78 | -90 → -94 / -50 → -70 | -91 → -98 / -49 → -70 | 20.8 → 20.8 / 19.8 → 19.5 |
| FOLD | -70 → -70 | -71 → -80 | -56 → -59 | 68.9 → 23.0 |
| FUZZ | -44 → -57 | -41 → -55 | -42 → -53 | 41.6 → 38.6 |

The line was 55, 50 and 45 dB; every type meets it now. The method: twice the rate and each point the curve's
average since the last (first-order antiderivative anti-aliasing), FUZZ at four times. The clicks of section 4 are
gone: FILTER's CUTOFF +44 dB here (+93 by drive-quality's reading) and DELAY's MIX +28 (+74) now glide, DELAY's TIME is
a 30 ms crossfade, and CRUSH glides too. The busiest song costs the same (1,421.8 → 1,421.2 M).

## Sources

- Schroeder, M. R. (1962). "Natural sounding artificial reverberation." *JAES* 10(3). Combs and allpasses; the
  modal and echo density a reverb needs.
- Moorer, J. A. (1979). "About this reverberation business." *Computer Music Journal* 3(2). Low-pass in the loops;
  early echoes from a tapped delay.
- Jot, J.-M. and Chaigne, A. (1991). "Digital delay networks for designing artificial reverberators." AES 90th
  Convention. The FDN; a filter per line for a decay that differs by frequency.
- Dattorro, J. (1997). "Effect design, part 1: reverberator and other filters." *JAES* 45(9). The plate tank
  PLATE is built on; input diffusion; slow modulation against ringing.
- Abel, J. S. and Huang, P. (2006). "A simple, robust measure of reverberation echo density." AES 121st
  Convention. The NED measure.
- Välimäki, V. et al. (2012). "Fifty years of artificial reverberation." *IEEE Trans. Audio, Speech and Language
  Processing* 20(5). Review: FDNs with modulation as the usual modern design.
- ISO 3382-1 (2009). Room acoustics measures: RT, EDT, C80. Beranek, L. (2004). *Concert Halls and Opera
  Houses*, 2nd ed. Typical bass and treble ratios and C80 of concert halls.
- The "5.6 dB" of noise: the standard deviation of a periodogram in dB (an exponential distribution's log),
  10/ln 10 x pi/sqrt 6.
