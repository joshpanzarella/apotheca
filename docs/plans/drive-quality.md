# Drive quality: the DRIVE family rebuilt, and the old FILTER, DELAY and CRUSH made to glide

Written 2026-12-01 (branch `drive`). The owner, the same day: "after the reverbs, do the drive family next", and no
old song is owed its sound (reverb-quality.md, "The owner's decision"). **Nothing here has been heard, and nothing
has run on the handheld.** Every number comes from the real engine code on the desk (`tools/reverb_study --drive`,
`effects_test`); handheld costs are worked out from instruction counts (speed-plan.md's rule) and are estimates.

## The answer

- **Every drive type now meets one aliasing target** (below), at every DRIVE. DRIVE itself went from the worst
  (a 1 kHz sine at 0.8 at full DRIVE: fold-back 27 dB under the harmonics) to 65 dB under. FUZZ, whose push of up to
  250 makes a square of anything, needed four times the rate to get there.
- **One method for the whole family**: twice the sample rate, each point bent by the curve's **average** since the
  point before (first-order antiderivative anti-aliasing, "ADAA"), both sides worked four floats at a time
  (`fx/bend.hpp`'s `Shaper`). FUZZ: the same at four times (`Shaper4`).
- **FOLD is 3 times cheaper** (it ran at four times the rate, plain), with the same or less fold-back. DRIVE costs
  more (it ran at the plain rate, with no anti-aliasing at all). SATURATE costs the same. **The busiest song is the
  same to 0.05%.**
- **DRIVE now keeps its level** as DRIVE turns, by the family's rule (a sine at half scale comes out as loud as it
  went in). It used to fall 7 dB on a loud sound and rise 8 dB on a quiet one.
- **No setting clicks any more.** FILTER's CUTOFF, TYPE and MIX, DRIVE's TONE and OUTPUT, DELAY's TIME and MIX
  jumped by a scene change or a MOD's step clicked (up to +93 dB over the steady sound above 5 kHz). Each now glides;
  DELAY's TIME is a 30 ms crossfade. The worst left is 90 dB under the sound.
- **Every one of the seven keeps the house rules now**: `soundOnly()`, its own small numbers, sleep, the same
  however it is cut into blocks.

## The target, and why

Measured on a sine of a whole number of hertz (a prime, so what folds back lands between the harmonics): everything
that is not a harmonic, **under 18 kHz**, added up, against the harmonics added up ("fold-back", dB). Under 18 kHz
because above it nobody hears it and the half-band stage is only part way shut there (the reverb study's measure
counted all of it, and a type that folds an image to 22 kHz read 20 to 40 dB worse than it sounds).

| Test | Line | Why |
| --- | --- | --- |
| A 1009 Hz sine at 0.8, every DRIVE (0, 35, 70, 100%), TONE fully up | **55 dB under** | A loud lead in the top of its range. Under 55 dB the fold-back is a sum of many tones each far quieter, between harmonics as loud as the note: masked |
| A 3011 Hz sine at 0.25, every DRIVE | **50 dB under** | A high note at an ordinary level, over the top of most melodies |
| A 4987 Hz sine at 0.8, the usual settings | **45 dB under** | The reverb study's test and its line (R4) |

`testDriveQuality` holds every type to these. The cheapest way to meet them was chosen for each type (below).

## Before and after

### Fold-back (dB under the harmonics, under 18 kHz; worst over DRIVE 0, 35, 70, 100%; TONE fully up)

| Type | 1009 Hz at 0.8 | 3011 Hz at 0.25 | 4987 Hz at 0.8, usual | 4987 Hz at 0.8, full DRIVE |
| --- | --- | --- | --- | --- |
| DRIVE | -27 → **-65** | -23 → **-62** | -34 → **-94** | -14 → -46 |
| SATURATE TAPE | -92 → -91 | -90 → -94 | -91 → -98 | -28 → -50 |
| SATURATE TUBE | -92 → -91 | -91 → -94 | -92 → -100 | -28 → -48 |
| SATURATE FOLD | -119 → -119 | -122 → -121 | -86 → -92 | -53 → -61 |
| SATURATE HARD | -55 → **-78** | -50 → **-70** | -49 → **-70** | -25 → -47 |
| FOLD | -70 → -70 | -71 → -80 | -56 → -59 | -24 → -35 |
| FOLD, SYMMETRY +50% | -70 → -71 | -69 → -74 | -57 → -60 | -22 → -27 |
| FUZZ (GATE off) | -44 → **-57** | -41 → **-55** | -42 → **-53** | -41 → -51 |

Bold: where the old one missed the line. ("Usual" is each type's usual DRIVE and TONE; SATURATE's usual is TAPE, so
its other rows are at DRIVE 40%.) The last column is the reverb study's harsh test at full DRIVE: no line was set
there (a 5 kHz note pushed 16 to 250 times is a buzz either way), and every type got better.

### DC, level, clicks, the house rules

| | Before | After |
| --- | --- | --- |
| DC, a 220 Hz sine at 0.5, every type and DRIVE | under -125 dBFS | the same (TUBE, FOLD off centre and FUZZ are centred at 5 Hz; DRIVE's curve is the same both ways and needs none) |
| Level, a sine at half scale, DRIVE 0 to 100% | DRIVE +1.4 down to -7.1 dB; the rest within 0.2 | **every type within 0.1 dB** |
| Level spread over DRIVE 0 to 100%, the bass line / the drum loop (about -13 dB rms) | DRIVE 6.0 / 5.7 dB; SATURATE 2.3 to 5.2 | DRIVE 3.4 / 2.8; SATURATE as it was |
| Level spread, a quiet guitar chord (-30 dB rms) | DRIVE 10.1 dB | DRIVE **16.7** (see "The level rule") |
| Numbers too small to hold, flush-to-zero off | SATURATE made them | none |
| The same however cut into blocks, a setting turned | SATURATE was not (it worked in blocks of 64) | all seven |
| Exact zeros after the sound | DELAY never (its line kept 1e-30s for good) | all seven (DELAY about 14 s after a click at its usual settings) |

Clicks: each setting jumped 10% ↔ 90% in one chunk under a 220 Hz sine at 0.5 faded in; the loudest 5 ms above
5 kHz in the 50 ms after, over the steady sound there, and against the sine (`zipOf`; the worse of the two ways).
**The line: within 3 dB of the steady sound, or 90 dB under the sine.**

| Setting | Before | After |
| --- | --- | --- |
| FILTER CUTOFF | +93 / -39 dB | +12 / **-119** |
| FILTER RESONANCE | +67 / -64 | -2 / -133 |
| FILTER TYPE | +92 / -40 | +16 / **-115** (a 10 ms fade between the old filter and the new) |
| FILTER MIX | +88 / -43 | +29 / **-102** |
| DRIVE TONE | +82 / -34 | +2 / -123 |
| DRIVE MIX | +66 / -51 | +20 / **-106** |
| DRIVE OUTPUT | +70 / -42 | +27 / **-93** |
| DELAY TIME | +63 / -68 | -14 / -145 (a 30 ms crossfade) |
| DELAY MIX | +74 / -57 | +24 / **-107** |
| SATURATE TONE, MIX | +37 / -94, +18 / -113 | +8 / -123, +19 / -112 (they glided already) |
| FOLD, FUZZ, CRUSH | within the steady sound | the same |

("+12 / -119": the jump is 12 dB over a steady sound that is itself 130 dB under the sine: a clean sine through a
low-pass has nothing above 5 kHz. 119 dB under the sine is nothing anyone hears.)

CRUSH measured no click before (its sound is all steps, and what a jump adds hides under them); it glides now all
the same, as every effect does.

### Cost

Instructions a second of sound (callgrind, the bass line through one copy at its usual settings, the tool's own
work taken off), and a handheld core by speed-plan.md's rule (1.5 G instructions a core-second for an effect
alone; about 1.6 times as much in a busy song):

| Effect | Before | After | Handheld, alone, after (estimate) |
| --- | --- | --- | --- |
| DRIVE | 13.1 M | 19.8 M | 1.3% (was 0.9%) |
| SATURATE TAPE / TUBE / FOLD / HARD | 20.8 / 21.2 / 24.3 / 19.8 M | 20.8 / 22.4 / 24.6 / 19.5 M | 1.4 / 1.5 / 1.6 / 1.3% (the same) |
| FOLD | 68.9 M | **23.0 M** | 1.5% (was 4.6%) |
| FUZZ | 41.6 M | 38.6 M | 2.6% (was 2.8%) |
| FILTER | 3.2 M | 8.7 M | 0.6% (was 0.2%) |
| DELAY | 2.8 M | 6.7 M | 0.4% (was 0.2%) |
| CRUSH | 2.7 M | 4.7 M | 0.3% (was 0.2%) |
| **The busiest song** (seven SATURATEs) | 1,421.8 M | **1,421.2 M** | the same |
| The typical song | 418.9 M | 419.2 M | +0.1% |

At a MIX under 100% the drive types also work out the plain sound (made as late as the bent one): about 4.5 M more
(SATURATE), 7 M (FUZZ). At MIX 100% at rest, every type's usual, they skip it (`Shaper::warmPlain`: its memory is
made again from the last 128 samples when MIX leaves 100%).

**How it is cheap**: the up and down stages for both sides are four lanes of one vector (SSE on the desk, NEON on the
handheld: GCC's and clang's vector type, as `fdn.hpp`); every curve's area is a polynomial in pieces, worked in double
(no `log` or `exp` a point); the stages with small numbers are settled every sample, the rest on the tick; the plain
sound is skipped at MIX 100%. Desk timings (`reverb_study --drive`, COST) moved by a third between runs on a busy
desk, so the table uses instruction counts.

## The method chosen for each, and why

| Type | Before | Now | Why |
| --- | --- | --- | --- |
| DRIVE | `std::tanh` at the plain rate | `soft` (tanh within 0.34%, flat from 3.24) at twice the rate, averaged | The plain rate had no room at all; averaged at twice the rate meets the line at full DRIVE (-65). `std::tanh`'s area is log(cosh): two library calls a point, four points a sample. The polynomial's area costs a few multiplies |
| SATURATE TAPE, TUBE | the rational x(27 + x²)/(27 + 9x²) at twice the rate, plain | `soft` at twice the rate, averaged | It met the line already; averaged, it is 7 to 20 dB cleaner at high DRIVE for the same cost. The rational's area has a logarithm; `soft` is closer to tanh (0.34% against 2.5%) and has no corner where it goes flat |
| SATURATE FOLD | a polynomial sine at twice the rate | the same, averaged (its area a polynomial cosine) | It met the line; averaging is the same arithmetic as the others |
| SATURATE HARD | at twice the rate, plain | averaged | It missed (-55 / -50 at full) |
| FOLD | at **four** times the rate, plain | at twice the rate, averaged | The folder's area is as periodic as the folder (it never grows however hard it is pushed), so averaging is cheap and exact here; it measures as well as four times or better, at a third of the cost |
| FUZZ | at twice the rate, averaged | at **four** times the rate, averaged | Averaged at twice the rate it stayed at -40 dB at every note at FUZZ 70% and over (a square's corners every half wave); four times is the next step and meets the line (-57 / -55). Its lower side is `soft` now, so its area lost its logarithm; that, the vector stages and the plain sound skipped at MIX 100% paid for the extra rate |

Second-order ADAA was not tried: it needs a second area, falls apart where two points are near in two ways, and adds
half a sample of lateness more; first order at the right rate met the line.

## The level rule

**A sine at half scale (-6 dBFS) comes out as loud as it went in, at every DRIVE (and TYPE, SYMMETRY), once it is
back on centre** (`bendLevel` in `fx/bend.hpp`, the rule SATURATE and FOLD already had; FUZZ matches a sine at 0.18,
since a fuzz brings everything to about one level). So turning DRIVE up changes the sound, not how loud it is, for
material near that level: the bass line and the drum loop here (-13 dB rms) move 3 dB at most over the whole of
DRIVE. Quieter material comes up as DRIVE rises (that is what drive is: the curve flattens the loud and keeps the
quiet), by up to the push: the quiet guitar chord (-30 dB rms) 17 dB at full DRIVE. No static rule keeps both level;
a rule matched lower would leave loud material 6 to 10 dB down instead. DRIVE's OUTPUT is there for the rest.

## FILTER, DELAY, CRUSH: how they glide

- **FILTER**: CUTOFF and RESONANCE set off gently (svf.hpp's `Gentle`, 12 ms) and are worked into the filter's
  numbers on the tick, slid to sample by sample (as COMB, VOWEL, EQ). MIX glides (20 ms). **TYPE is a 10 ms fade from
  the old filter, as it stood, to the new one**, which starts from the old one's memory. **The DJ filter turns side
  only where it is not heard**: how much of it is heard slides to 0 (6 ms), the numbers jump, it comes in again.
  Not heard at all (MIX 0, or the DJ filter in its middle) it forgets what it held, as before.
- **DELAY**: FEEDBACK, TONE, MIX glide (20 ms, on the tick). **A new TIME (or tempo) is a 30 ms crossfade** from the
  old read to the new (a clean delay's way: TAPE and PING bend the pitch); one at a time, the last asked for wins. At
  rest the line is read on the sample, so **DELAY at rest is the same to the bit as before**. Nothing under 240 dB
  down goes on the line; once the line is all zeros it sleeps.
- **CRUSH**: BITS (as a number of steps: between two whole bits is simply finer or coarser), RATE and MIX glide on the
  tick. Its count of samples is a clock that runs on, so it sleeps by the rest rule (4 s of nothing). **CRUSH at rest is
  the same to the bit as before.**

## Checksums changed (`effects_test --print`)

FILTER's sixteen pinned renders (its settings glide: every one starts from its settings, but the filter's numbers
are now slid sample by sample and its states settled on the tick), DRIVE's six (a new curve and level), "delay,
moving" and "crush, moving" (they glide now). The other 19 (DELAY's and CRUSH's at rest, ROOM's five, HALL's three),
and the maths line, are the same to the bit. The whole song (`kSongSum`: a FILTER, a CRUSH, two DRIVEs and three
DELAYs) moved, by design. FOLD, FUZZ and SATURATE have no pinned renders; their own tests' figures were remade.

## Tests

- `testDriveQuality` (new): the target for every type at every DRIVE; no offset; the level rule; no click on any
  setting of the seven; the house rules (`holdsTheRules`) for DRIVE, SATURATE and FILTER; the DJ filter turned side
  to side at once.
- `testOldOnesGlide` (new): DELAY and CRUSH the same however cut (12 s four ways, settings and tempo turned); DELAY's
  echo exact at rest and the crossfade; DELAY asleep, woken as a fresh one, nothing too small to hold, the same
  flushed; on a bus only its echoes; CRUSH's sleep by the rest rule and its waking.
- Remade on purpose: testEveryEffect's sweep table (the old five glide now: FILTER TYPE 18 → 1.1, DELAY TIME 33 →
  1.3), testDriveHarmonics, testSaturate's curves and harmonics table, testFold's and testFuzz's figures, testFlushToZero
  (every pinned case now the same flushed or not), testNotSound (every effect now, the old five too), engine_test's
  FILTER and DRIVE checks.

### Mutants

Thirty-five mutants, each built in a scratch copy and run against effects_test's drive, filter, delay and crush tests
and engine_test: **31 killed, 4 lived**. Three were killed only after a test was written for them (`warmPlain` not
warming: the side's warm test; FILTER keeping its memory while not heard: "FILTER NOT HEARD FORGETS"; DELAY never
asleep: its clock test).

| Mutant | Killed by |
| --- | --- |
| `kBendNear` 0 (never the middle) | only the pinned checksums: in double the division is good there too, so it is all but the same |
| the area not taken again on a new shape | testFold's sweep, testEveryEffect's sweep table |
| the last point not kept | 411 checks (everything) |
| no half sample in the plain sound | testSaturate's MIX 50%, testFold and testFuzz in step |
| the first stages not settled each sample; the second not on the tick | faintAfterANote, holdsTheRules' TooSmall (28 and 32 checks) |
| the plain sound not warmed | the warm test |
| soft's area a piece off; flat beyond its end | the area's slope, the level rule, the fold-back (80, 58) |
| the centring not settled | faintAfterANote (5) |
| FUZZ at twice the rate | testDriveQuality's target (FUZZ -40 at 1009 Hz) |
| DRIVE: no level; OUTPUT jumps; the plain sound skipped wrong | the level rule (20); the click test and "drive, moving"; the pins (10) |
| SATURATE: HARD's area off; no TYPE fade; FOLD's area a quarter turn off | the area's slope (9); the fade tests (169); the area (11) |
| FOLD: the falling stretch's area as the rising one | the fold-back target and testFold (10) |
| FILTER: CUTOFF jumps; DJ turns while heard; no TYPE fade; idle keeps its memory; states not settled | the click test; the DJ turn; the click test and the fade; the new test; TooSmall |
| DELAY: TIME jumps; FEEDBACK jumps; never asleep; faint put on the line; no soundOnly | the crossfade test; "delay, moving"; the clock test; the tail ending; testNotSound (70) |
| CRUSH: BITS jumps; sleeps after a tick; woken with its count running | "crush, moving"; the rest rule (6); woken as a fresh one |

**Lived, all four the same in effect**: the plain path not cleared before warming (128 samples forget the stale
memory to the bit, as they forget the history); DRIVE's tone not settled on the tick (with nothing coming in it
falls under kQuiet and the effect sleeps, which clears it, long before 1e-20); SATURATE's new curve slid to over one
tick (0.3 ms) rather than started at once (under the 10 ms fade it is not heard, and no click reading sees it);
FILTER adding a 0 where nothing is heard (only between a DJ middle's arrival and the next tick, and only a -0 could
tell).

## Listening files

`/tmp/claude-0/-home-user/6e651755-2a5f-538c-83cf-2f4a940824c5/scratchpad/drive-new/` (16-bit stereo WAVs, 48 kHz,
**everything 6 dB down** so nothing clips; old and new alike). `NAME_SOUND_old.wav` and `NAME_SOUND_new.wav` for NAME
in drive, saturate_tape, saturate_tube, saturate_fold, saturate_hard, fold, fuzz and SOUND in bass (a saw bass line),
guitar (a strummed E major, plucked strings), drums (kick, snare, hats): each the sound through the type at its usual
settings at DRIVE (FUZZ) 30%, then 70%, then 100%, half a second apart. `dry_*.wav`: the sounds as they went in.
Settings jumped as a MOD's step does: `filter_cutoff_jumps_bass_*`, `filter_type_jumps_bass_*`,
`delay_mix_jumps_drums_*`, `delay_time_jumps_drums_*`, `crush_bits_jumps_guitar_*`, `drive_drive_jumps_guitar_*`.
`reverb_study --drive-heard DIR TAG` makes them again (the old ones from a build of the commit before this one).

## What only your ears can judge

- DRIVE's new level: louder than before on quiet sound at high DRIVE (up to 17 dB on a quiet chord), the same on
  a loud one. And its curve is `soft` now, not tanh (0.34% apart): it should sound the same.
- FUZZ's lower side is `soft` too (it was the rational, 2.5% off tanh), and four times the rate: high notes cleaner.
- Whether a 30 ms crossfade is right for DELAY's TIME (a dip where the two reads are out of step), or a pitch bend as
  TAPE and PING do.
- FILTER's TYPE as a 10 ms fade, and the DJ filter's 6 ms out and in at its turn.
- At 12 kHz the averaged sound is about 0.7 dB quieter than before (FOLD -1.35 against -0.67 dB; SATURATE -0.9
  against -0.2): the average of a straight line is its middle. A hair less top.

## How to run it again

```
cmake --build build --target reverb_study
./build/reverb_study --drive                    # every table above (about 10 s)
./build/reverb_study --drive-heard DIR new       # the listening files
valgrind --tool=callgrind --callgrind-out-file=/dev/null ./build/reverb_study --drive-one fold   # instructions; less `--drive-one none`
./build/effects_test --measure --only testDriveQuality testOldOnesGlide
```

## Sources

- Parker, J., Zavalishin, V., Le Bivic, E. (2016). "Reducing the aliasing of nonlinear waveshaping using continuous-time
  convolution." DAFx-16. First-order antiderivative anti-aliasing.
- Bilbao, S., Esqueda, F., Parker, J., Välimäki, V. (2017). "Antiderivative antialiasing for memoryless
  nonlinearities." IEEE Signal Processing Letters 24(7). First and second order, with oversampling.
- Esqueda, F., Bilbao, S., Välimäki, V. (2016). "Aliasing reduction in clipped signals." IEEE Trans. Signal
  Processing 64(20).
- Zölzer, U. (ed.) (2011). *DAFX*, 2nd ed., ch. 4 (nonlinear processing) and ch. 2 (delays: crossfading a read).
