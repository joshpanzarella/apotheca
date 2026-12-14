# Three effects after the eurorack modules: RESONATOR, CROSS, and one to come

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
| the granular processor | to come (not CLOUD: an instrument has that name) | DELAY | | planned |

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

## 3. The granular processor (planned)

- DELAY family (wet only on a bus, as every DELAY and REVERB type).
- Grains started on a counted sample, never on a block's edge, so it sounds the same however it is cut.
- A new grain's place and pitch through `takeSeed` (a bounce is a TAKE).
