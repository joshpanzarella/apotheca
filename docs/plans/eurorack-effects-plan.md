# Three effects after the eurorack modules: RESONATOR, CROSS and GRAIN

Owner, 2026-12-14: "Start with Marbles, then move on to the effects (just Rings, Warps, and Clouds/Beads)." Marbles
became DICE (`marbles-plan.md`). This file is the three effects.

The modules are in Emilie Gillet's `eurorack` repository (MIT, the same `LICENSE` as `third_party/eurorack/`; commit
f4cfa7697095a28d292bff758beb51deb49b5a86). **One table is copied, nothing else**: the cross-modulator's wavefolding
table (`third_party/eurorack/warps/resources.cc`, `lut_bipolar_fold`, 4097 numbers, word for word; `CHANGES.md`). The
rest is the house's own code (`engine/src/fx/`, the house helpers in `svf.hpp`, `glide.hpp` and `bend.hpp`), with the
module's sums worked again in it. A module's
name is never shown (CLAUDE.md: no maker's or model's name where a player reads). Nothing of VCV Rack's.

Each effect keeps every rule an effect keeps (`engine.md`, an effect's house rules): its settings glide on the TICK, it
calls `soundOnly()` first, it sleeps by the rest rule, it sounds the same however it is cut into blocks
(`holdsTheRules`), and it has its checks in `effects_test`.

| Module | On the device | Family | Number, word | State |
| --- | --- | --- | --- | --- |
| the modal resonator | **RESONATOR** | FILTER, after COMB | 38, `resonator` | built 2026-12-14 |
| the cross-modulator | **CROSS** | CRUSH, after RING | 39, `cross` | built 2026-12-14 |
| the granular processor | **GRAIN** (not CLOUD: an instrument has that name) | DELAY, after STUTTER | 40, `grain` | built 2026-12-14 |

## 1. RESONATOR

A body that rings at a note: 60 tuned band-passes (modes, or partials), the sound going in strikes them. A drum loop
through it comes out as a tuned bell, a bar, a string; a pad comes out as a chord of its partials.

| Setting | What it is | From the module |
| --- | --- | --- |
| PITCH | the lowest partial: 25 notes, C2 to C4, read as a note name. COMB's 25 notes, so TYPE keeps it | FREQUENCY (its note, `kLowestKey` 36) |
| STRETCH | how the partials are spaced: 0 squeezed together (they cross and beat), 0.27 harmonic (a string), 0.5 a little over (a piano's), higher a bar's and a bell's, 1 metal | STRUCTURE, through the module's own stiffness curve (`lookup_tables.py`, `stiffness`) |
| DECAY | how long it rings: 50 ms to 30 s (0.05 x 600^DECAY), read in MS under a second, in S over | DAMPING, but in seconds: the module's own Q curve |
| MIX | 0 the sound untouched, to the sample | the module has none |

### What is the module's, sum for sum

- **Where each partial sits** (`Resonator::ComputeFilters`): partial n is n x PITCH times a stretch that grows by the
  stiffness each partial, the stiffness from STRUCTURE and shrinking as it goes (x 0.93 when it squeezes, x 0.98 when
  it stretches).
- **How long each rings** (the module's `q_loss`): the higher partials lose more, by brightness; `q_loss_damping_rate`.
- **The tangent** (`stmlib`'s FREQUENCY_FAST, `fastTan`): the band-passes' coefficients, every TICK.
- **The input's low-pass** at 7070 Hz, Q 0.8 (the module's brightness at its middle).
- **The limiter** (`rings/dsp/limiter.h`): a peak that rises at 0.05 and falls at 0.00002 a sample, gain 1/peak above
  1, then x 0.8 and the soft limit. The rates are the module's at 48 kHz, made the same in time at any rate.
- **Even partials left, odd ones right** (the module's POSITION at 0.5, where every amplitude is +1 or -1).

### Owner's calls to make (built the plain way, open)

| Call | As built | Why |
| --- | --- | --- |
| Brightness | **fixed at 0.36**, no TONE setting | four settings is the house's most; DECAY was worth more than BRIGHTNESS. The input's low-pass and the partials' loss follow it |
| POSITION (where it is struck) | **fixed at 0.5** | the module's middle: every partial heard, none cancelled |
| Width | **odd partials 0.5 into the left, even 0.5 into the right** (`kWide`) | the module's is all or nothing, which pans the fundamental hard left; at 0.5 it is 6 dB left, the two sides 97% alike or less |
| DECAY's range | **50 ms to 30 s** | a click to a drone; the module's goes from about 25 ms to minutes (its Q, 500 to 5 million) |
| The limiter | **kept** | a held note on a partial at a long DECAY builds up; the limiter holds it to about full scale (`testResonator`: 0.5 to 1.1) |
| The partials past 23.5 kHz (`kTop` 0.49 of the rate) | **silent** | the module drops them too (it stops at its rate's half); here none is heard, so nothing folds back |
| Name | RESONATOR, in FILTER after COMB | "COMB is one string, RESONATOR is a body" |

### The house's own (not the module's)

- **One loudness for every setting.** The module grows much louder with a long DECAY and a low PITCH (a narrow
  band-pass passes more). Here each partial's gain is set so that noise in comes out about as loud as it went in:
  level = 1.5 / sqrt(pi x heard), heard the sum over the partials of Q x f x what the input's low-pass lets through
  there x (1 + o)^0.75, o = (n + 1) / Q, how close they crowd. Measured: noise out within -3.5 dB and +4.6 dB of in,
  across PITCH, STRETCH and DECAY (`testResonator`).
- **o is the average spacing, not the gap to the partial below**: squeezed partials cross, the gap goes to nothing as
  they pass, and the gain jumped (a click when STRETCH was turned down: 236 times the plain step). With the average
  it is 6 times, and that last is the limiter starting to work: no single partial has a corner.
- **Glides**: PITCH, STRETCH and DECAY set off gently (`Gentle`), the 60 partials' coefficients worked out every TICK
  and slid to sample by sample (`Slide`-like, four numbers a partial); MIX glides (`Glide`).
- **Sleep**: nothing in for a TICK and every partial under `kQuiet`: cleared, asleep, a zero block only moves the
  tick. A faint sound (1e-14) keeps it awake.

### What it costs

The desk, `bench` (2026-12-14): `measured.md`. About a quarter of a percent of a core at usual settings (60 partials,
four at a time). **Not run on the handheld**: about 3 to 5% there by the 13 to 20 times rule, a guess.

## 2. CROSS

The sound tangled with a steady tone of the effect's own: the module's cross-modulator with its own oscillator as the
carrier (what it does when nothing is patched into its carrier) and the sound as the modulator. A fuzzy organ, a
clangy robot, a broken digital buzz.

| Setting | What it is | From the module |
| --- | --- | --- |
| PITCH | the tone's note: 49 notes, C2 to C6, a semitone a push, read as a note name | the oscillator's FREQUENCY (its note), but in notes: an effect is not told the notes played |
| ALGORITHM | a smooth sweep through six ways of joining two waves: BLEND, FOLD, DIODE, RING, GLITCH, COMPARE. On a name, that one; between two, both faded, read as VOWEL's are (F-D 40%) | ALGORITHM, the module's order; its vocoder and its do-nothing (NOP) left out |
| TIMBRE | each one's own amount | TIMBRE, bent as the module bends it (more of the travel low the further along ALGORITHM is) |
| MIX | 0 the sound untouched, to the sample | the module has none |

### What is the module's, sum for sum

- **The six joins** (`warps/dsp/modulator.cc`, `XmodAlgorithm`): BLEND's sine and cosine fades; FOLD, the two and a
  quarter of their product into the copied table; DIODE, Julian Parker's diode pair (0.667 and its square) and the soft
  limit; RING, the product driven 1 to 9 times into x / (1 + |x|); GLITCH, the two as 16-bit numbers crossed (XOR), from
  their sum; COMPARE, four rules (the lower, the one over a line, the louder, the louder's size) stepped through by
  TIMBRE. Between two, a straight fade, by a function made for that pair (the module's way).
- **TIMBRE's bend**: p x (1 + skew x (p - 1)), skew the place along ALGORITHM over 8.
- **The carrier's level**: 0.5 (the module's for its own oscillator).
- **The input's level and gate**: a mean square that rises 0.1 and falls 0.0001 a sample at the module's 96 kHz (made the
  same in time at any rate); under 1e-4 (-40 dB) the gate.
- **FOLD's table read as the module reads it**: from the middle, the whole part toward 0, so under the middle it runs
  on past the point along the next step's line. The table is a measured shape, a little uneven: read the plain way
  between its points, FOLD came out up to 0.2% from the module's (2.6e-2 in the test's terms).

### The house's own (not the module's)

- **Joined at one level, given back at its own.** The module's joins sound different at every level that comes in, and
  its tone never stops (BLEND and FOLD would play it over silence). Here the sound is brought to one level by the
  module's own follower (peaks at 0.7), joined, and given back at the level it came; under -40 dB the gate turns it down
  further. So silence in is silence out, a quiet sound is joined as a loud one is (`testCross`: RING at -6 and -40 dB in,
  the same parts 34 dB apart), and the tone dies with the sound (10 dB down at 0.2 s, 59 at 1 s, 143 at 2 s).
- **One loudness for every setting**: a table (`kLevelDb`, 11 places along ALGORITHM by 9 of TIMBRE) made from noise at
  -15 dB through the effect itself. Measured between its points: noise within -1.4 and +1.1 dB of how loud it came, a
  220 Hz sine -1.6 to +2.6, the same at -26, -15 and -6 dB in. Without it the joins were -8 to +10 dB apart; joined at
  the sound's own level (before the follower), +15 dB for a quiet sound and -12 for a loud one.
- **Each side its own level**: a sound on the left alone leaves the right silent (with one level for both, the right
  played the tone).
- **Four times the rate** (`bend.hpp`'s two halfband stages up and two down, four lanes at a time), the plain sound
  mixed up there, so MIX never puts it beside a late copy of itself (MIX 50% at 12 kHz: in step to 0.01 dB). The module
  runs at six times. What folds back (an 1100 Hz sine at -6 dB, the tone A4, against everything): FOLD -55 dB (at the
  plain rate it was -14), DIODE -84, RING -82, GLITCH -32, COMPARE -43, at TIMBRE 50%.
- **Centred**: GLITCH and COMPARE come out lopsided; a 5 Hz high-pass, a side, on what is given back.
- **The tone starts at its top** whenever it wakes, and it rests after four seconds of nothing in (RING's rules).
- **Glides**: PITCH (30 ms, COMB's and RESONATOR's: C2 to C6 is most of the way in 0.1 s, there in 0.2 s), ALGORITHM
  and TIMBRE (12 ms) set off gently (`Gentle`) and slide on the TICK; MIX glides. Each turned at once, end to end, is no
  rougher than held still (`testCross`).

### Owner's calls to make (built the plain way, open)

| Call | As built | Why |
| --- | --- | --- |
| Name | **CROSS**, in CRUSH after RING | short, and it says two things crossed; "RING" was taken |
| The joins' names | **BLEND, FOLD, DIODE, RING, GLITCH, COMPARE**, each its own first letter | between two the dial reads first letters (F-D 40%: spelt out, FOLD-DIODE 41% was 121 wide on a dial of 88). The module's XOR is GLITCH, not BITS: CRUSH's BITS is a setting, and BLEND has the B |
| The tone | **a sine only** | the module's oscillator also has a triangle, a saw, a pulse and a filtered noise; four settings is the house's most, and the joins make plenty of harmonics of a sine |
| PITCH | **49 notes, C2 to C6** | a tone in tune with the song; the module's runs free over its knob |
| Joined at one level | **yes** (the module's is not) | a quiet sound and a loud one sound alike, and silence stays silence; but a sound that swells is joined the same all through, where the module's grows harsher |
| The tone's fade | **the module's follower: about a second** | a drum hit leaves a short tail of tone (BLEND, FOLD, GLITCH, COMPARE: the joins that make tone of nothing); DIODE and RING make none |
| VOCODER and NOP | **left out** | the vocoder is a separate engine, too dear for a CRUSH type; NOP is nothing |
| Four times, not six | **four** | the house's filters come in twos (`bend.hpp`); at four FOLD's fold-back is -55 dB, GLITCH's -32 (six was not tried) |

### What it costs

The desk, `bench` (2026-12-14): `measured.md`. 0.34% (FOLD) to 0.49% (ALGORITHM turning) of a core, 0.47% at its usual
DIODE; the four-times filters are about 0.25% of it, the joins the rest (FUZZ, also at four times, 0.36 to 0.41% in the
same run). **Not run on the handheld**: about 4.5 to 10% there by the 13 to 20 times rule, a guess.

### Tested

`testCross` (`effects_test`): the six joins against the module's own written again in the test (1013 points, 1.2e-5
apart at most), in tune, RING's two new notes, the loudness table and between its points at three levels, the fold-back,
the tone's fade and rest, each side alone, a quiet sound joined as a loud one, every glide, the house rules
(`holdsTheRules`). **Mutation tested**: 32 deliberate faults in `cross.cpp` (a join's numbers, the level follower, the
gate, the table, the centring, the glides, the rest), every one caught; five were missed at first (FOLD's product share,
BLEND's fade, the three glides' times, the floor under -40 dB) and have their own checks now.

## 3. GRAIN

The granular processor's delay mode (the newer of the two modules: its grains, its pulse train, its envelope), as a
DELAY type after STUTTER. **The last second of the sound, cut into little pieces played back at random**: each grain
starts at a random place in the last second, at its own pitch and length, swells in and fades out, and goes to a random
place left to right. `engine/src/fx/grains.cpp`; the manual's GRAIN row.

| Setting | What it is | From the module |
| --- | --- | --- |
| SIZE | a grain's length: 7.8 ms a third of the way round, up to 4 s at the right; **the left third backwards** (REV), 4 s at the far left down to 7.8 ms at the third. Read in MS under a second (tenths under 100 ms; backwards, whole from 10 ms: "REV 40.6 MS" was 91 px on a dial of 88), in S over | SIZE, through the module's own curve (`ComputeGrainDuration`: the reverse third, the 1.025, 2^(-9 x shortness) x 4 s) |
| PITCH | -24 to +24 semitones, a semitone a push (49), read `+7 ST` | PITCH, but in whole semitones |
| DENSITY | how many grains start a second, at random: 0.36 to 74 on average, **held by SIZE so that about ten sound at once on average**; the dial reads what comes (the mean, held) | DENSITY's random side (the module's right half, 0.52 to 1 of its knob) over the whole dial |
| MIX | the sound plus MIX x the grains, as DELAY's; on ECHO the grains alone | the module's DRY/WET is a crossfade |

### What is the module's, sum for sum

- **A grain's length** from SIZE (above): the shortest 2^-9 x 4 s = 7.8 ms, held there for the first 2.5% past the third
  (the 1.025).
- **The pulse train's random side**: the rate `0.5 x 130.81278 / rate x 2^(-(1 - d) x 16)`, d = 0.52 + 0.48 x
  DENSITY, held to 1e-6 .. 0.25 of a sample; each gap's multiplier `-1 / LogOneMinusX(0.1 + 0.9 u)` with the module's
  four-term `LogOneMinusX`; the grain started `t = phase / f` samples late, carried into its envelope and its place.
- **The envelope at SHAPE's bell**: an S-curve up over half the grain, two samples held, an S-curve down over half;
  at least 0.5 ms up and 10 ms down.
- **Loudness and place**: `1 / sqrt(n + 1)` with n sounding; pan `0.5 + (u - 0.5) x min(0.5 (n + 1) v, 1)`; the
  module's stereo pan law (each side's own sound full on its own side, the other side's brought in as it pans over).
- **DelayGrain**: its start's trims (how fast it eats the line; its length cut so it never reads past the line's
  ends; its place moved so it never passes the head) and its render's STOP policy, with the 256-sample S-curve fade
  near the head; the four-point Hermite read.
- **The voice-stealing fade**: a grain taken for a new one fades out (5 ms, below), only if it had more than that left.
- The line: 4 s a side, the module's at its best quality (192000 samples at 48 kHz).

**Checked**: `testGrains` builds the module's cloud again from its code (`moduleCloud`, with the module's own Hermite)
and holds GRAIN to it at seven settings, forwards and backwards, every pitch's sign, up to 13 grains at once: 1.2e-7 of
the loudest at most (the check: 2e-5). The length, the rate and the gap's mean within 1e-6; in tune within 0.0001 cents.

### The house's own (not the module's)

| What | As built | Why |
| --- | --- | --- |
| Where a grain starts | **a random place in the last second** (`kReachSeconds`), plus the module's 257 samples clear of the head | the module's TIME (POSITION) sets it; four settings is the house's most, and SIZE, PITCH, DENSITY and MIX were worth more |
| Grains at once | **16** (the module's 32) | with DENSITY held to ten on average, 16 are rarely all sounding; half the cost when they are |
| DENSITY held by SIZE | **ten sounding on average** (`heldTo`, `kMeanSounding`) | without it long grains at a high DENSITY came out 29 dB quieter than at a low one (the `1 / sqrt(n + 1)` with every grain taken before it had swelled) |
| The grain taken for the next | **fades out by the time the next grain is due**, when that is sooner than the module's 5 ms | the module's 5 ms can be cut short by the next start: a step 8.41 x a steady one (no fade at all: 24.6); now 1.92 |
| The dice | **one roll a grain, by its number since waking**, through `takeSeed(what, take_)` | the same every time it starts, and a bounce is a TAKE: the first effect to take it (`Effect::setTake`) |
| When it acts | SIZE and PITCH at a grain's start (the module's); DENSITY and MIX glide on the TICK (12 ms) | the house's glide |
| Rest | asleep once nothing has come in for 4 s (the line all zeros); it wakes on the first sound, its dice from the start | the rest rule: every grain then reads exact zeros |
| Grains added 64 samples at a time | from one start to the next | each grain's sums run in a short loop; a start always falls on its own sample, so any cut into blocks is the same (`sameAnyBlocks`) |

### Owner's calls to make (built the plain way, open)

| Call | As built | Why |
| --- | --- | --- |
| Name | **GRAIN**, in DELAY after STUTTER | GRAINS was 5 px too long for DELAY's line at LARGE (303 of 298: two rows, the second's tails on the line's foot); "grain delay" is a known name; CLOUD is the instrument's |
| No TIME | **a fixed reach of a second** | above |
| The grain's shape | **the bell, fixed** (no SHAPE setting) | the smoothest; the module's SHAPE runs from a click-edged box to a slow rise |
| FEEDBACK, the reverb, FREEZE | **left out** | a DELAY with four settings; FREEZE would want a held key; SPACE is the reverb |
| DENSITY's left half | **left out** (only the random side) | the module's left half is a steady clock; a tempo-locked train would be another type |
| 16 grains, the hold at ten | as above | |
| PITCH | **-24 to +24 in semitones** | the module's is smooth; a semitone a push stays in tune with the song |
| SIZE's backwards third | **the module's** | one knob for both ways, as the module does |
| MIX's usual | **35%**, DELAY's | |

### What it costs

The desk, `bench` (2026-12-14): `measured.md`. 0.08% of a core at its usual (about one grain sounding), 0.40% at
DENSITY full and 0.31% with 4 s grains (both held to about ten sounding); STUTTER 0.03% and CROSS 0.44% in the same run.
Its cost follows the grains sounding, so the hold at ten is also its ceiling. **Not run on the handheld**: about 1 to
1.6% there at its usual and 4 to 8% at its thickest, by the 13 to 20 times rule, a guess. Memory: two lines of 4 s
(the next power of two: 2 x 1 MB at 48 kHz), set in `prepare`.

### Tested

`testGrains` (`effects_test`): the row, every reading (SIZE's tenths and whole milliseconds, PITCH, DENSITY held and
not, MIX), TYPE carrying MIX from the other six; the module's length, rate and gap's mean within 1e-6; the dice and
the take; **sum for sum** against the module's cloud written again (`moduleCloud`) at seven settings, and **crowded**
(4 s grains, then SIZE turned to 99 ms so new grains take the old: 76 taken over eight takes) against the same
reference taking them by GRAIN's own rule, written again from the rule: 1.2e-7 of the loudest apart at most; in tune;
backwards grains run backwards; DENSITY's count against its reading; the level from sparse to dense; the step a taken
grain leaves (1.92 of a steady one); on a bus, the grains alone; the rest and its waking; any cut into blocks; every
glide; the house rules (`holdsTheRules`); each sweep end to end no rougher than its roughest place held still.
`speed_test` rests it as it runs, to the bit. `app_test` draws its picture inside its box at each end of every setting
(a new check for every effect: GRAIN's grains at PITCH -24 had been drawn under the box). **Mutation tested**: 55
deliberate faults in `grains.cpp` (the module's sums, the trims, the envelope, the pan, the dice and the take, the hold,
the stealing, the rest, the TICK), 53 caught. Three were missed at first, all in the grain-taking path (a taken grain
never let go, its fade always started, 50 ms in place of 5): the crowded case was added for them. The TICK kept while
resting is caught by `speed_test` alone. The two left cannot change the sound:
the 0.5 ms floor on a grain's rise (the shortest grain rises over 3.9 ms) and the pulse rate's clamps (it runs from
3.6e-6 to 0.015 of a sample, inside both).
