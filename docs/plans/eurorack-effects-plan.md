# Three effects after the eurorack modules: RESONATOR, and two to come

Owner, 2026-12-14: "Start with Marbles, then move on to the effects (just Rings, Warps, and Clouds/Beads)." Marbles
became DICE (`marbles-plan.md`). This file is the three effects.

The modules are in Emilie Gillet's `eurorack` repository (MIT, the same `LICENSE` as `third_party/eurorack/`; commit
f4cfa7697095a28d292bff758beb51deb49b5a86). **No file is copied for these three**: each is the house's own code
(`engine/src/fx/`, the house helpers in `svf.hpp` and `glide.hpp`), with the module's sums worked again in it. A module's
name is never shown (CLAUDE.md: no maker's or model's name where a player reads). Nothing of VCV Rack's.

Each effect keeps every rule an effect keeps (`engine.md`, an effect's house rules): its settings glide on the TICK, it
calls `soundOnly()` first, it sleeps by the rest rule, it sounds the same however it is cut into blocks
(`holdsTheRules`), and it has its checks in `effects_test`.

| Module | On the device | Family | Number, word | State |
| --- | --- | --- | --- | --- |
| the modal resonator | **RESONATOR** | FILTER, after COMB | 38, `resonator` | built 2026-12-14 |
| the cross-modulator | to come | CRUSH, beside RING | | planned |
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

## 2. The cross-modulator (planned)

- CRUSH family, beside RING. The sound is the modulator; a carrier made inside at PITCH (notes), as the module's own
  oscillator does when nothing is patched to its carrier.
- Settings: PITCH, ALGORITHM (one knob across the module's algorithms, crossfaded as the module does: blend and fold,
  the diode ring, the plain ring, XOR, the comparator), TIMBRE (each algorithm's own), MIX.
- Worked out at a higher rate (the house's `halfband.hpp`) as the module does (it runs at 6 times).

## 3. The granular processor (planned)

- DELAY family (wet only on a bus, as every DELAY and REVERB type).
- Grains started on a counted sample, never on a block's edge, so it sounds the same however it is cut.
- A new grain's place and pitch through `takeSeed` (a bounce is a TAKE).
