# Changes made here to code copied in

One line each: what and why. A fresh copy from where the code came from loses
these unless they are put back.

- `easycz/dsp/cz_synth.c`, `cz_synth.h` (2026-11-12): a glide can be given a
  length. `porta_rate16` on the synth (0: the CZ's own PORTAMENTO TIME, as
  before), `glide_rate16` and `glide_frac` on a voice, `pending_rate16` on a
  slot, and `cz_synth_glide_rate16(seconds)`. Why: Apotheca's GLIDE is a
  length in steps that follows the tempo; the CZ's one fixed time (92 ms)
  could not be it. With `porta_rate16` at 0 nothing is changed.
  A note that waits for its slot keeps the rate and the key to slide from
  that it was played with (`pending_rate16`, `pending_from`): two gliding
  notes played at one moment each took the other's.
- Phazed DETUNE no longer cuts held notes at its middle (2026-11-14). **No file
  under `third_party/` changed**: the mend is in Apotheca's wrapper,
  `engine/src/phazed.cpp` (`keepTwin`, `lineBack`). Recorded here because it
  works round the copied `cz_synth_edit_tone`, which fades every voice when a
  tone's line select changes. DETUNE off the middle makes a one-line sound a
  twin (1 + 1'), and at exactly 0.5 one line again: a held note fell from RMS
  0.087 to 0.008. Now a twin made by DETUNE stays a twin at the middle (not
  detuned) while any voice sounds, and goes back to one line before the next
  note that finds the synth silent. A note that BEGINS on the kept twin (a
  legato part never falls silent) has its lines in tune and in phase, 3 dB
  over the patch: from that note on the twin is trimmed 3 dB more
  (`kDoubleInTuneTrim`, `trimInTune`), given back when DETUNE leaves the middle.
  Moving DETUNE OFF the middle with notes held still changes the layout and
  fades them, once. Held by `phazed_test`
  (`testDetuneThroughTheMiddleKeepsTheNote`). A fresh copy of `cz_synth.c`
  keeps it, since the copy is not touched.
- `easycz/dsp/cz_output.c`, `cz_output.h`, `cz_synth.c`, `cz_synth.h` (2026-11-15,
  speed plan batch 1): the resampler's two filter tables (113 KB each) are made
  once and shared by every Phazed: `resampler_design`, `resampler_init_shared`
  (a `shared` flag so `resampler_free` leaves them), `cz_synth_init_shared`.
  Each track had its own, read every chip sample: a seventh of the busiest
  song's cache misses. And a synth at rest is not worked out: `cz_synth_resting`
  (idle, its output settled, the chorus fed silence longer than it remembers)
  and `cz_synth_rest` (what one-frame renders would do then: the coupling
  capacitor to zero, the chorus's count, the volume's glide; no samples).
  `cz_synth_init` and the render are as they were; Phazed (`engine/src/phazed.cpp`)
  uses the new calls. Same sound to the bit: `speed_test` holds a resting Phazed
  beside one that never rests, and `effects_test`'s pinned song stands.

## msfa (FM-6's core), 2026-11-15

Copied from google/music-synthesizer-for-android at f67d41d (`app/src/main/jni`),
unchanged in its first commit here; then changed as below. Each changed file
says so at its top. **Checked against the original**: with these changes, a
note with nothing bent (a fresh `NoteBend`), at the original's own envelope
rate, with no TRANSPOSE and no AM makes the original's numbers to the bit, and
the same cut into pieces of 1, 17, 3 and 40 samples: all 16 of the factory
cartridge's 32 that have neither (a scratch harness built both side by side,
2026-11-15; the plan, section 4).

- **Everything in `namespace msfa`**, and `synth.h`'s `N` and `LG_N` are
  constants, not macros (a macro named `N` broke any header after it). `min`
  and `max` are std's. Why: the tables were globals named `lut`, `sintab`...
  linked into one program with everything else.
- **No NEON, no memory barrier** (`synth.h`, `fm_op_kernel.*`). The NEON
  kernel was a float approximation of the sine, so the handheld would not
  have made the desk's numbers, and it needed a period of whole fours. The
  experimental kernels that were switched off (`#if 0`) are gone.
- **A period can be cut anywhere** (`fm_core.*`, `fm_op_kernel.*`): each
  kernel takes a starting gain, its step and a count; `FmCore::compute` takes
  where in the period to start (`from`) and how many (`count`), ramping the
  gains as over the whole period. Why: the engine renders blocks of any length
  and a key must start on its own sample; the same sound in any blocks.
- **Feedback is a gain, not a shift** (`compute_fb`: `(y0 + y) * fb_gain >>
  32`; the original's shift s is `fb_gain = 1 << (31 - s)`, the same to the
  bit). Why: the FEEDBACK macro sits between the patch's steps.
- `FmCore::is_carrier`, and `kLevelThresh` shared (the voice asks when it is
  silent).
- `FmCore::algorithm_flags` (2026-12-02): the table's flags of one operator,
  read out. Why: FM-6's picture of its ALGORITHM (`fm6::wiring`) is worked out
  from the table that is played, never typed again. Nothing played changed.
- **The envelope's rates follow the sample rate** (`Env::init_sr`, multiplied
  in `advance`): the original counted its own 49096 samples a second, so at
  48 kHz every envelope ran 2.3% slow. `fm6_test testEnvelopeTimes` holds the
  decay to msfa's own measured figure within 1%.
- **A retrigger may keep the envelope's level** (`Env::init(..., keep_level)`):
  a stolen voice or a key played again carries on, no click.
- **Rates bent while a note sounds** (`Env::bend_rates`, clamped 0..63): the
  ATTACK, DECAY and RELEASE macros. And `level()`, `stage()`, `down()`.
- `Env`, `PitchEnv` and `Lfo` start as numbers (their members were left as
  whatever was in memory); `Lfo::start()` puts it back to its start (Play from
  the top is the same sound); `(a || b && c)` given its brackets.
- **`Dx7Note` is two halves**, `control()` once a period (the envelopes, the
  LFO, the gains: the original `compute`'s first half) and `render(buf, from,
  count)`; `silent()` says when a let-go note can be freed (the original had
  no end of a note). It also plays what the original left out: **TRANSPOSE**
  (24 is none), **OPERATOR ON/OFF** (`patch[155]`, bit 5 OP1 .. bit 0 OP6),
  **OSCILLATOR KEY SYNC** (on a retrigger), and **amplitude modulation** (AMD
  and each operator's AMS; the depths, 0, 3, 9 and 24 dB at AMD 99, are a
  GUESS). A carrier's release always ends in silence whatever its L4 (on the
  original it rang for ever). `NoteBend` carries the macros. The feedback's two
  samples start at 0 on a fresh note (the original never set them). The pitch
  is held to Freqlut's range (-11 to 20 octaves). The helpers (`osc_freq`,
  `ScaleVelocity`...) are the original's, given internal linkage.
- **A feedback loop through more than one operator is played** (`fm_core.cc`, `compute_loop`, 2026-12-02):
  ALGORITHMS 4 and 6 (OP4 or OP5 back into OP6), whose table marks FB_IN and FB_OUT on different operators,
  were the original's "todo: more than one op in a feedback loop", and FEEDBACK did nothing on them. Now the
  loop's operators are worked out a sample at a time, the last one's two latest outputs summed and scaled by
  `fb_gain` (as `compute_fb`) into the first one's phase, as the DX7 plays them. Only with `fb_gain` above 0
  and both ends sounding; every other algorithm, and these at FEEDBACK 0, makes the numbers it did, to the
  bit (`fm6_test testFeedbackOfALoop`). Why: the owner asked for the original's sound (2026-12-02).
- Built with `-fwrapv` (CMake and `scripts/build-handheld.sh`): its phases wrap
  round on purpose, which C++ calls undefined for a signed number.
- **No VCV Rack code is in Apotheca** (2026-12-03; docs/plans/shapetaker-ports-plan.md section 1). Not a file under
  `third_party/`: the Shapetaker ports (`engine/src/shapetaker/`) first ran on `rack_dsp.hpp`, Rack's DSP helpers
  (resamplers, exp2_taylor5, clamp) rebuilt to give Rack's numbers, so derived from VCV's GPL code. It was deleted and
  each replaced by the house's own (`engine/src/shapetaker/house.hpp`). Recorded here so that a fresh copy of a
  Shapetaker module's code, which calls `rack::dsp::`, is not brought in with Rack's helpers again.
- `stb_image.h` (2026-12-03): added, v2.30 (public domain / MIT), unchanged, from
  github.com/nothings/stb at f1c79c0. Why: the phone's dials draw the owner's knob art (PNGs in `assets/knobs/`);
  the app had no image reader. Compiled only in `app/knob_art.cpp`, PNG only.
- `eurorack/` (2026-12-14, WEAVE: `docs/plans/weave-plan.md`): the macro oscillator's models, copied in
  (`eurorack/README.md` says from where). Six changes, each marked APOTHECA in its file:
  - `plaits/dsp/dsp.h`: `kCorrectedSampleRate` is `kSampleRate` (48000). The module's clock really ran at
    47872.34 Hz and its pitch table made up for it; at Apotheca's true 48 kHz that made every key 4.6 cents
    sharp (and the 6-op models' LFOs and envelopes as much fast).
  - `stmlib/utils/random.h`, `random.cc`: the random state is `thread_local`. It was one for the program: the
    engine's helpers render tracks at once, so two WEAVE tracks raced on it, and what a key played hung on
    which thread got there first. Each key now sets the state before it renders and keeps it after
    (`engine/src/weave.cpp`), from the strike's seed (`takeSeed`: a bounce's TAKE rolls it).
  - `plaits/dsp/speech/lpc_speech_synth_words.h`, `.cc`, `plaits/dsp/engine/speech_engine.cc`: the five banks
    of words are left out. The file says they were "extracted from various TI ROMs": not the module maker's
    to give under MIT. With no banks HARMONICS on SPEECH spans the module's first third (the naive formant
    synth, the SAM-like one, LPC's vowels and consonants), as `group` is worked out. Putting the words back
    is the file as it came and `NUM_WORD_BANKS` 5 (the owner's call: the plan's section 8).
  - Three values the module's `Init` never set, so a model's first notes read whatever was in memory (valgrind
    found them; a WEAVE made twice played two ways, and a song played again from the top did not play the same):
    `plaits/dsp/engine/fm_engine.cc` (FM: `sub_fir_` and `carrier_fir_`, its two downsamplers' memory),
    `plaits/dsp/engine2/chiptune_engine.cc` (CHIPTUNE: its loop set four voices of five, `kChordNumNotes` for
    `kChordNumVoices`) and `plaits/dsp/drums/synthetic_bass_drum.h` (KICK: `transient_env_` and
    `transient_env_lp_`). Each is set to 0, as every other value there is.
  - `marbles/resources.h`, `resources.cc` (2026-12-14, the melody dice): only the distribution tables
    (`dist_icdf_*` and `distributions_table`) of the module's generated resources, copied as they are; the rest of
    the tables (its LFO shapes, the logit) are not used and left out.
  - `warps/resources.h`, `resources.cc` (2026-12-14, CROSS's FOLD: `engine/src/fx/cross.cpp`): only the wavefolder's
    table (`lut_bipolar_fold`, made by the module from a measured shape, `timbre.raw`), copied as it is; the rest of
    the module's tables (its filter bank, sines, pitch tables) are left out, and the header names that one alone.

