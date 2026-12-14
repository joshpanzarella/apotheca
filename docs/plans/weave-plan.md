# WEAVE: a macro oscillator

Owner, 2026-12-14: "Can we create a Macro oscillator instrument for Apotheca? I'm assuming it would be based off of the
Mutable Instruments oscillator which most of them seem to be..."

**Yes, and it is built on that one's own code.** The macro oscillator most others copy (the module whose firmware is
in Emilie Gillet's `eurorack` repository) is **MIT**: its code can go in, as msfa went in for FM-6. WEAVE is its 24
sound models (firmware 1.2) as an Apotheca instrument: one MODEL picked from 24, three knobs (HARMONICS, TIMBRE,
MORPH) whose meaning changes with the model, and the module's low-pass gate.

The name is WEAVE (a plait is woven; the module's name is never shown: CLAUDE.md, no maker's or model's name where a
player reads). "MACRO" could not be its name: a MACRO is already one of a synth's eight knobs, and the MOD tab says
so. The name is the owner's call (section 8).

## 1. What is copied, and what is not

| Part | Where | Licence |
| --- | --- | --- |
| The 24 models, their tables (`resources.cc`) | `third_party/eurorack/plaits/` | MIT |
| The DSP helpers they use (14 files) | `third_party/eurorack/stmlib/` | MIT |
| The module's voice (`voice.cc`: trigger, low-pass gate, decay, model change) | **not copied**: WEAVE's key does it, in `engine/src/weave.cpp`, after it | (ours, after MIT code) |

`third_party/eurorack/README.md` says from which commit. Four kinds of change, each in `third_party/CHANGES.md`:

1. **The pitch is at the true 48 kHz.** The module's clock ran at 47,872 Hz and its tables made up for it: at
   Apotheca's 48 kHz every key would be 4.6 cents sharp.
2. **The random numbers are one stream a key**, not one for the program (`thread_local`, set from the strike's seed).
   The engine renders tracks on helper threads at once; one shared state raced, and a bounce's TAKE could not roll
   it (CLAUDE.md: a new roll goes through `takeSeed`).
3. **SPEECH's words are left out.** The code says its five banks of words were "extracted from various TI ROMs":
   that data is not the module maker's to give under MIT. SPEECH keeps its three synths of vowels and consonants
   (a formant filter, a SAM-like one, LPC), which HARMONICS sweeps. The words can come back (section 8).
4. **Three values no `Init` set** (FM's two downsamplers, CHIPTUNE's fifth voice, KICK's transient envelope): a model's
   first notes read whatever was in memory, so two WEAVEs made the same played two ways. Valgrind found them; each is
   set to 0. With them set, every model is clean under valgrind.

The 6-op models' 96 patches are DX7 sound banks, as FM-6's are; their names are not shown (one is "CS-80": a
model's name).

## 2. The models

The module's order: its first 16 (firmware 1.0), then the 8 of 1.2. **The order is in songs and never changes**
(ids are appended). AUX is the module's second output (section 4 mixes it in).

| # | MODEL | The module's | HARMONICS | TIMBRE | MORPH | AUX |
| --- | --- | --- | --- | --- | --- | --- |
| 0 | ANALOG | pair of classic waveforms | detune between the two | square: narrow pulse to square to sync | saw: triangle to saw to notched | the two hard-synced |
| 1 | WAVESHAPE | waveshaping oscillator | the shaper's curve | fold amount | the wave's lean (triangle to saw) | another curve |
| 2 | FM | two-operator FM | ratio | index | feedback | sub oscillator |
| 3 | FORMANT | granular formant | ratio of the two formants | formant frequency | formant width and shape | filtered-wave copies |
| 4 | HARMONIC | additive | how many bumps | the strongest harmonic | the bumps' shape | drawbar organ |
| 5 | WAVETABLE | wavetables | the bank | row | column | 5-bit copy |
| 6 | CHORDS | chords | the chord (reads its name) | inversion | wave | the root alone |
| 7 | SPEECH | vowels and speech | formant, robot, LPC (reads which) | the throat's size | the vowel or consonant | the throat alone |
| 8 | SWARM | eight-saw swarm | how far their pitches spread | grain density | grain length | sines in place of saws |
| 9 | NOISE | clocked filtered noise | low-pass to band to high-pass | the clock | resonance | two band-passes |
| 10 | PARTICLE | dust through filters | pitch spread | density | the filter (all-pass to band-pass) | the raw dust |
| 11 | STRING | inharmonic string | the material | brightness | decay | the exciter |
| 12 | MODAL | modal resonator | the material | brightness | decay | the exciter |
| 13 | KICK | analog bass drum | attack and drive | brightness | decay | a second kick |
| 14 | SNARE | analog snare | tone against noise | the drum's modes | decay | a second snare |
| 15 | HI-HAT | analog hi-hat | metal against noise | high-pass | decay | a second hat |
| 16 | FILTERED | classic waves with a filter | resonance and slope | cutoff | wave and sub | the filter's other slope |
| 17 | PHASE | phase distortion | the distortion's pitch | distortion amount | pulse width | free-running copy |
| 18 | 6-OP A | 6-operator FM, bank 1 | the patch (reads PATCH n) | the modulators' level | the envelopes' time | as OUT |
| 19 | 6-OP B | bank 2 | the patch | modulators | time | as OUT |
| 20 | 6-OP C | bank 3 | the patch | modulators | time | as OUT |
| 21 | TERRAIN | wave terrain | the terrain (blends from one of 8 to the next) | the path's size | the path's place | a sine read off it |
| 22 | ENSEMBLE | string machine | the chord (reads its name) | filter and chorus | registration (organ to strings) | the other side |
| 23 | CHIPTUNE | chiptune | the chord (reads its name) | arpeggio pattern | pulse width | a triangle bass an octave under |

A reading of HARMONICS that names a step (a chord, a patch, a synth) is the step the value sits in. The
model keeps a step a hair past its edge when the knob comes from the other side (its hysteresis); the reading does
not know which way the knob came.

## 3. Settings, pages, macros

Ids are appended, never reordered (songs hold them). 19 settings, room for 24.

| Id | Setting | Range | Usual | Page |
| --- | --- | --- | --- | --- |
| 0 | MODEL | the 24 | ANALOG | SOUND |
| 1 | OCTAVE | -2..2 | 0 | SOUND |
| 2 | TUNE | -100..100 cents | 0 | SOUND |
| 3 | HARMONICS | 0..100 | 50 | SOUND |
| 4 | TIMBRE | 0..100 | 50 | SOUND |
| 5 | MORPH | 0..100 | 50 | SOUND |
| 6 | AMP | PING, GATE, DRONE | PING | AMP |
| 7 | DECAY | 0..100 | 50 | AMP |
| 8 | COLOUR | 0..100 | 50 | AMP |
| 9 | ATTACK | 0..100 (the shared envelope's) | 0 | AMP |
| 10 | RELEASE | 0..100 | 30 | AMP |
| 11 | FM ENV | -100..100 | 0 | ENV |
| 12 | TIMBRE ENV | -100..100 | 0 | ENV |
| 13 | MORPH ENV | -100..100 | 0 | ENV |
| 14 | AUX | 0..100: OUT to AUX | 0 | OUT |
| 15 | WIDTH | 0..100: OUT left, AUX right | 0 | OUT |
| 16 | VOICES | POLY, MONO | POLY | OUT |
| 17 | LEVEL | -24..6 dB | 0 | OUT |
| 18 | VELOCITY | 0..100 | 100 | OUT |

Pages: MAIN, SOUND (6), AMP (5), ENV (3), OUT (5).

**Macros** (the eight knobs; none a choice, so each takes a MOD): HARMONICS, TIMBRE, MORPH, DECAY, COLOUR,
TIMBRE ENV, AUX, MODEL. **MODEL as a macro** reads as a model's name; it is taken at each strike (as the module
takes its MODEL input on a trigger), so a STEPPER on it plays each note on a model of its own, and a key already
sounding keeps its model. The house's rule bends it: 0.5 is the patch's model, below slides towards the first,
above towards the last.

## 4. How a key plays

- **Keys.** POLY: six keys, each a whole module (all 22 engines and the low-pass gate). A key struck with none free
  steals the oldest let-go key, then the oldest; it fades 5 ms first (LEGION's rule) and its model starts afresh.
  MONO: one key, the module itself: every note strikes it again, with no fade (the model handles its own: STRING
  rings on in its other strings, as on the module).
- **AMP.**
  - **PING** (the module with TRIG patched): each note strikes the low-pass gate; DECAY and COLOUR shape it. A key
    held is the module's gate held (6-OP's envelopes sustain while it is).
  - **GATE** (TRIG and LEVEL patched): the gate opens as long as the key is held, ATTACK to open, RELEASE to close;
    COLOUR still colours it; DECAY still runs the envelope the ENV page sends.
  - **DRONE** (TRIG not patched): each model's continuous voice (a bowed string, a held vowel, a drum's tone), no
    low-pass gate; ATTACK and RELEASE as a plain level. The ENV page does nothing.
  - The models that shape their own sound (STRING, MODAL, the drums, 6-OP; SPEECH at its top) skip the gate, as on
    the module.
- **ENV page.** The module's three attenuverters with TRIG patched: how far the decay envelope moves the pitch
  (FM ENV, up to 4 octaves), TIMBRE and MORPH. On CHIPTUNE, TIMBRE ENV picks its own envelope's shape (the module's); at 0 (no envelope of its own, which on
  the module holds a note until the next) its notes go through the gate as the others', and on GATE always, so a key
  let go ends (SELF).
- **Velocity.** The module's ACCENT (what the drums, STRING, MODAL, 6-OP and SPEECH read) is the note's velocity;
  the others' level follows it. VELOCITY 0 plays every note as the module does with nothing in LEVEL (accent 0.8).
- **GLIDE** slides the key's pitch.
- **Out.** AUX blends OUT into AUX; WIDTH puts OUT to the left and AUX to the right (ENSEMBLE's two sides are a
  stereo pair).

## 5. The house's rules

| Rule | How |
| --- | --- |
| The same however it is cut into blocks | the models run in the module's blocks of 12 samples, counted from the instrument's start; a note, a knob, a macro takes effect at the next one |
| A knob turned does not click | a setting slides in over about 10 ms, a block at a time; the models smooth inside a block |
| A macro's MOD is a line | `macroSlid` over the 512-sample tick, a block at a time |
| Sleep | a key with nothing left (its level under -80 dB, the house's, for 0.1 s, let go or, on PING, struck and gone quiet) is free; with none sounding, exact zeros and no work |
| Dice | each key's random stream starts at its strike from `noteSeed` (`takeSeed`: a bounce's TAKE rolls it) |
| Another rate | the models run at 48 kHz always; an engine at another rate gets them through `RateConverter` (PHAZED's) |
| No allocation | each key's 16 KB of working memory is made in the constructor |
| From the top | a key that starts from silence starts as a WEAVE just made: its model made again (`Init`) on cleared memory with the dice it met then (a model's `Reset` leaves its oscillators where they were). A song played again from the top plays the same, every model (`testPlayFromTheTop`) |
| Settings before a note | a setting changed with no key sounding is taken at once, not slid (a song's first note meets its own sound) |

## 6. Cost

Measured on the desk with flush-to-zero (as the engine runs), the module's own voice, one key, a note every 0.1 s:

| | Desk core per key |
| --- | --- |
| Lightest (CHIPTUNE, SPEECH) | 0.07% |
| Most (ANALOG, WAVESHAPE, the drums, TERRAIN, the 6-ops) | 0.18 to 0.30% |
| Heaviest (FM 0.52%, STRING 0.35%, PARTICLE 0.34%, HARMONIC 0.33%) | to 0.52% |
| Mean of the 24 | 0.26% |

Through the program's own timings (`./build/bench`, SPEED TEST on the handheld), six keys held on GATE: **FM 3.40%
of a desk core, STRING 1.95%, asleep 0.00%** (2026-12-14; `measured.md`).

LEGION is 0.3% a key at 1X, so a WEAVE key costs a LEGION key. The handheld is 13 to 20 times slower: **3 to 10%
of a handheld core a key**, six keys of FM at most 60%. So **it is offered on the handheld too, not phone-only**.
Without flush-to-zero STRING was 2.4% (denormals): the engine's flush matters here.

## 7. Batches

| Batch | What | State |
| --- | --- | --- |
| 0 | This plan; the copy in `third_party/eurorack`, its changes, the build (CMake, the handheld, the card, the phone) | built |
| 1 | The engine: `weave_rule.hpp`, `weave.hpp`, `weave.cpp`; `weave_test` | built |
| 2 | The app: the track, its pages and readings, presets, stills, the manual | built |
| 3 | The owner's ears, and SPEED TEST on the handheld | **not done**: nobody has heard it |

## 8. The owner's calls (each taken at the recommended answer)

1. **The name**: WEAVE (recommended). Others: SHAPES, MODELS, BRAID.
2. **SPEECH's words**: left out (recommended, the licence above). Putting them in is one file as it came.
3. **Keys**: six in POLY (recommended: six of the heaviest model fit a handheld core), or eight as LEGION.
4. **MODEL turned while a key sounds**: the key keeps its model until struck again (recommended: no click, and the
   module's MODEL input works so with TRIG patched). The module's own button changes a sounding voice at once.
5. **HARMONICS, TIMBRE, MORPH keep the module's names** on every model (recommended: the module's panel does; the
   manual's table says what each does). A name that follows the model ("CHORD" on CHORDS) needs the synth screen
   to ask the spec for a name: small, but every synth's screen.
6. **The 1.2 models after the 16** (recommended: the module's own two banks, the order the module's players know).
