# DICE: melody dice on a synth track's notes

Owner, 2026-12-14: "Start with Marbles, then move on to the effects (just Rings, Warps, and Clouds/Beads)." Asked what
the random sampler should become on the handheld, the owner picked **melody dice on notes**:

> A per-track setting on a synth track. You write the rhythm on the roll; each note played gets its pitch rolled in
> the song's KEY and SCALE around the note you wrote. Knobs: SPREAD, BIAS, STEPS (scale, chord tones or root and
> fifth), DEJA VU, LENGTH. Bounces roll fresh per TAKE.

The module is the random sampler in Emilie Gillet's `eurorack` repository (MIT). Its name is not shown (CLAUDE.md: no
maker's or model's name where a player reads). On the device the feature is **DICE**: a page of the mixer card.

## 1. What is copied

| Part | Where | Licence |
| --- | --- | --- |
| The DEJA VU loop (`RandomSequence`), its stream and generator | `third_party/eurorack/marbles/random/` | MIT, unchanged |
| The distribution's tables (`dist_icdf_*`, `distributions_table`) and `BetaDistributionSample` | `third_party/eurorack/marbles/resources.*`, `distributions.h` | MIT; the other tables left out (`third_party/CHANGES.md`) |
| The quantizer's weights idea (a weight a key; STEPS lets in the keys over a line) | **not copied**: `engine/include/apotheca/dice_rule.hpp` works the weights out from the song's scale | ours |

The module's X section, as it is used:

- **DEJA VU** (`RandomSequence::NextValue`): a loop of 16 numbers. p = (2 * DEJA VU - 1)^2. At DEJA VU 0.5 or under,
  with chance p a new number is written at the loop's end (0: every number new); over 0.5, with chance p the loop
  jumps to a random place in it (1: always). At 0.5 exactly the last LENGTH numbers go round, the same every time.
- **SPREAD and BIAS** shape each number (`BetaDistributionSample`): a narrow bell at BIAS for a small SPREAD, about
  even at the middle, and at the most only the two ends (the module's own: the bell narrows to BIAS under 0.05,
  and over 0.95 it is a coin, high with chance BIAS).

## 2. What it does

- **One roll a step**: every note of a synth track that a step begins gets its pitch moved by the same roll. The
  roll is a number of **keys allowed by STEPS**, up or down, at most an octave of them either way.
- **The written key first goes to the nearest key STEPS allows** (the lower on a tie), then moves. So a chord moves
  as one, each of its keys the same number of allowed keys: C E G under 3 NOTES moved one up is E G C.
- **SPREAD at OFF is the old path, to the bit**: nothing is rolled, no key is moved, the checksums hold.
- **A step with no notes rolls nothing**: LENGTH 8 is eight notes' steps, as the module clocked by the notes.
- **The keys STEPS allows**, from the song's KEY and SCALE (SET page). Each key of the scale has a weight
  (the module's quantizer: a key's weight, and a line), worked out from the scale:

| Weight | Key (counted from KEY) |
| --- | --- |
| 255 | the root |
| 192 | the fifth (the flat or sharp fifth where the scale has no fifth) |
| 128 | the third (the major third, or the minor where there is no major) |
| 96 | a major scale: the second and the sixth; a minor scale: the fourth and the seventh |
| 80 | the other two of those four |
| 40 | any other key of the scale |
| 8 | a key not in the scale |

| STEPS | Lets in | In C major |
| --- | --- | --- |
| ALL 12 | every key | all twelve |
| SCALE (usual) | 32 and over | C D E F G A B |
| 5 NOTES | 96 and over | C D E G A (a minor scale: its minor pentatonic) |
| 3 NOTES | 128 and over | C E G |
| 2 NOTES | 192 and over | C G (the root and fifth) |
| ROOT | 255 | C |

  KEY and SCALE at CHROMATIC: SCALE lets in all twelve; the others are as in the major scale on KEY.

## 3. The settings (a synth track's, kept in the song)

| Row | Values | Usual |
| --- | --- | --- |
| SPREAD | OFF, 10, 25, 50, 75, 100 | OFF (the dice are off) |
| BIAS | -100, -50, -25, 0, 25, 50, 100 (below 0 lower notes, above higher) | 0 |
| STEPS | ALL 12, SCALE, 5 NOTES, 3 NOTES, 2 NOTES, ROOT | SCALE |
| DEJA VU | OFF, 10, 25, 50, 75, 100 (50: the loop repeats) | OFF |
| LENGTH | 1, 2, 3, 4, 5, 6, 8, 10, 12, 16 | 8 |

- And a **seed**, 0 to 65535 (not shown): Y gives a new one, so a new loop. The roll of a track starts from it at
  every Play: Play from the top plays the same notes again. **The first turn of a track's dice gives it a seed of
  its own**, and the seed alone says the rolls (not the track's number: a first try mixed it in, and a track put in
  or deleted before another changed that one's melody). So a duplicate plays its source's notes.
- **A bounce is a TAKE** (CLAUDE.md): the seed goes through `takeSeed(seed, take_)`. Take 0 is the live song.
- **Not in a preset** (it is the playing, as FEEL and CLOCK DIVIDE). A track made a kit loses it; another synth
  keeps it. Song file: `notedice SPREAD BIAS STEPS DEJAVU LENGTH SEED`, left out when all are usual.

## 4. On the handheld: the mixer card's DICE page

FEEL is set on SONG's mixer card (A held on a synth track's head, R1 turns the card). DICE is a third page:
**R1 goes LEVEL / PAN, FEEL, DICE and round.** The keys on DICE are FEEL's: UP / DOWN pick a row (stopping at the
ends), LEFT / RIGHT click its value, the stick a click a push, **Y a new seed** (a new loop: "NEW DICE"), **B all
five back to usual** (one step of undo). The card is taller on this page (five rows at FEEL's pitch).

## 5. In the engine

- `Command::SetNoteDice` (track; a SPREAD, b BIAS, c STEPS, d DEJA VU, e LENGTH, value the seed) and
  `Command::SetSongScale` (a KEY, b the scale's twelve bits), appended after `SetTrackFeel`. The engine had no key
  before; `Session::setScale` tells it now, and `sendSong` with the rest.
- Each track's loop (`DiceLoop`, `engine/src/dice_loop.hpp`: the module's generator, stream and sequence) is on the
  heap, made once with the Engine: the Engine on a test's stack does not grow by 9 KB.
- **One roll a step, kept for the last four steps** (`DiceLoop::roll(key)`): a PAIRED track goes through a step
  twice (telling, then playing) and asks the step after ahead in each; a CLOCK DIVIDE x2 track two steps and one
  ahead. Each asking of the same step gets the same roll, and the loop moves once. The key is the step counted from
  Play (a divided track's own steps, below zero, so the two never meet).
- The note is moved where it is dispatched (`Engine::diced`, in `fireStep`, `askAheadNotes`, `askDividedNotes`):
  a copy with its pitch rolled goes to `startNote` / `startChordNote`, so a glide, an arpeggio, a ratchet and the
  key let go all follow the moved key. Notes played by hand are never rolled.

## 6. The owner's calls (open)

1. **The page's name, DICE**, and R1 going round three pages (it went back and forth between two).
2. **DEJA VU's usual, OFF** (a new note every time). 50 would loop eight notes from the start.
3. **The span, an octave either way, fixed.** The option the owner picked listed five knobs and no RANGE; a sixth
   row can come.
4. **SPREAD 100 is the module's coin**: every note an octave down or up, nothing between.
5. The words: ALL 12, 5 NOTES, 3 NOTES, 2 NOTES (ROOT 5TH was 3 px too wide for the card); DEJA VU without its
   accents.
