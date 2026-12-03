# The Shapetaker ports: the owner's VCV Rack modules on the iPhone

Planned 2026-12-02. Owner: "I would like to attempt to port my instruments from the VCV Rack shapetaker line (like the
Clairaudient and Involution) rather than the smaller more economical ones we built for the handheld." And, on scope:
"I would like it to be most of the ones we built aside from the utilities and such. Just keep it in plan, we can
decide definitively which ones once we have the plan in place."

**Which modules are ported, and in what order, is the owner's call: open.** This plan lists every module that makes or
shapes sound, says what each would become and what it costs, and recommends an order. CLAIRAUDIENT and INVOLUTION are
built (section 4). Nobody has heard either in Apotheca.

These are for the **iPhone** (iphone-plan.md sections 3 and 4): each is a **phone-only kind**, with its own appended id,
in every build so the tests run it, offered in the lists only where `offerPhoneOnly()` says (section 5).

## 1. The licence (DECIDED 2026-12-02, with what is not the owner's)

Shapetaker is GPL-3.0-or-later (`LICENSE`, `plugin.json`). The App Store's terms do not fit GPL code. **The owner
decided, 2026-12-02: "Yes I license them."** The owner licenses their own Shapetaker code to Apotheca under Apotheca's
own terms. Every ported file says so in its first lines.

The owner can license only what is theirs. What in or under these modules is **not** the owner's:

| What | Whose | Where | In a port? |
| --- | --- | --- | --- |
| **VCV Rack's DSP helpers**: `rack::dsp::Decimator`, `Upsampler`, `exp2_taylor5`, `math::clamp`, `crossfade`, the sinc and Blackman-Harris window behind the resamplers | VCV (Andrew Belt), GPL-3.0-or-later | every module calls them | **No: replaced by the house's own, 2026-12-03 (below)** |
| VCV Fundamental's Scope (capture engine) | Andrew Belt and the Fundamental contributors, GPL-3.0-or-later | `src/dioptra.cpp` | No (a utility, left out) |
| `dr_wav.h` (WAV reader/writer) | David Reid, public domain or MIT-0 | `src/dr_wav.h`, used by Tetrarch | Not yet; either licence fits |
| Eleven public-domain photographs | public domain | Nocturne TV | No (a visualizer) |
| The Dattorro plate | an algorithm from a published paper (1997), not code | `src/reverie/dattorro_plate.hpp` is the owner's code of it | Fine to port |

**DONE (2026-12-03): nothing of VCV Rack's is in Apotheca.** The ports first ran on `rack_dsp.hpp`, five Rack helpers
written to give Rack's numbers (so derived from VCV's GPL code). For the licence (the App Store), it was **deleted** and
each helper replaced by Apotheca's own, in `engine/src/shapetaker/house.hpp`, none written from Rack's:

| Rack's | Apotheca's (house.hpp) | What it is |
| --- | --- | --- |
| `math::clamp`, `crossfade` | `clamp`, `crossfade` | one line each (a NaN to the top, as a knob should) |
| `dsp::exp2_taylor5` | `exp2Octaves` | the house's `jx3p::exp2Poly` (ir3109.hpp), exact to about 1e-9 (Rack's is a 1e-6 polynomial) |
| `dsp::Decimator<OS, 8>` (a 32-tap windowed sinc at 4X) | `Downsampler<octaves>` | the house's `fx::Halfband` (SATURATE's, the DRIVE family's) once an octave, then `ModuleTop` |
| `dsp::Upsampler<OS, 8>` | `Upsampler<octaves>` | `ModuleTop`, then `fx::Halfband` once an octave |
| (the resamplers' fall at the top) | `ModuleTop` | 9 taps at the plain rate, fitted by least squares to the modules' MEASURED top-octave fall (-2.0 dB at 16 kHz, -4.6 at 20k): the half-bands are flat, the modules' are not, and without it INVOLUTION was 1.4 dB brighter in the 12.5 kHz third-octave band and 3.4 dB in the 16 kHz |

**Where Rack's code is not, checked 2026-12-03**: `engine/`, `app/`, `tests/`, `tools/` and `third_party/` hold none.
The comparison harness (`tools/shapetaker_compare/`) needs Rack's helpers for the MODULE's side and so is given them at
run time (`run.sh SHAPETAKER RACK_DSP_HEADER`: a header of the person's own from a Rack SDK); its `fake/rack.hpp` holds
only stand-ins for Rack's engine (ports, params), written here. **Git's history still holds `rack_dsp.hpp`** (commit
8c89e2b, `shapetaker-ports`, merged into `shapetaker-ports2`): the app built from today's tree has none of it, but a
public repository would show it in the history. Squashing the branch before it is pushed would take it out: the
owner's call.

The other helpers the modules use (Shapetaker's `OscillatorHelper`, the Lorenz attractor, the liquid filter) are the
owner's own and stay as they are.

Also noted: every commit in the Shapetaker checkout here is authored `Codex CLI <dev@local>` (the coding tool the owner
ran), and the checkout is shallow (from 2026-09-17), so its history cannot show any other hand. `plugin.json` names the
owner as author. Nothing in `src/` but the rows above says it came from elsewhere (searched for licence, copyright,
"ported from", "adapted from" and known projects' names).

## 2. Every Shapetaker module, and what it would become

Costs are for the PHONE. Two are measured (section 4); the rest are guesses from the code's shape, said as such:
LIGHT is under 1% of a phone core a voice or an instance, MEDIUM 1 to 5%, HEAVY over 5%. The handheld is 13 to 20 times
slower than this desk (`measured.md`); the phone is guessed at about this desk's speed a core (iphone-plan.md: 10x a
handheld core, unmeasured).

"Controls" counts the module's knobs and switches, not its CV knobs or jacks. An effect has **four** settings
(`kEffectParams`); an instrument has **eight macros** and pages of settings (any number).

| # | Module | What it is | Becomes | DSP today | Controls, and the fit | Cost | The hard parts |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | **Clairaudient** | dual sigmoid oscillator, formant, stereo crossfade | instrument CLAIRAUDIENT | in the module struct; `src/dsp/oscillators.hpp` needs rack.hpp; rack resamplers | 14 knobs + 5 menu items: 23 settings on 3 pages, 8 macros | **HEAVY, measured** | no envelope (a VCA's job in Rack): the port adds one; Z's own V/OCT jack (follows V here) |
| 2 | **Involution** | two 6th-order liquid filters, cross-coupling, Lorenz chaos | FILTER type INVOLUTION | `liquid_filter.hpp` includes plugin.hpp (rack resamplers, clamp); module code in the struct | 11 knobs + 5 menu items into **4 settings** | **HEAVY, measured** | 4 settings for 16 controls (the rest fixed at the module's usual); released, so its sound is the reference |
| 3 | Legion | seven drifting saws, tearing and locking | instrument | `src/legion/` Rack-free (own clamp), `make test-legion` | 12: one page + macros | MEDIUM (7 saws a key, a lowpass in FEEDBACK) | the synchroscope is a picture; "slow-motion screen" |
| 4 | Reverie | five-mode stereo reverb on a Dattorro plate | REVERB types (FIELD BLUR, AFTERIMAGE, REVERSE, LO-FI, MODULATED), or one type with a MODE choice | `src/reverie/` mostly Rack-free; `dattorro_plate.hpp` and `reverb_modes.hpp` include Rack; `make test-reverie` | about 8 context-sensitive knobs: 4 a type works only if each mode's four are chosen | MEDIUM | a send bus (wet only, the house rule); FREEZE (never saved: fits a held button); the waterfall display |
| 5 | Entanglement | 8-operator constellation FM, mutating algorithms | instrument | `constellation.hpp` Rack-free, tested (`make test-entanglement`) | 14: two pages | HEAVY (8 operators a voice, the accurate sine: a guess) | ORBIT (a menu motion) as a setting; MUTATE as a button; algorithms 4 and 8 pinned as they are |
| 6 | Figura | stereo Z-plane filter: a cube of eight 14-pole filters | FILTER type | `src/figura/` Rack-free, `make test-figura` | 5 knobs + PITCH: X, Y, Z, EMPHASIS fit 4; PITCH and MIX left fixed or a second type | HEAVY (seven sections in series, two sides) | coefficients re-set per `Key`; trims measured at 48 kHz (Apotheca's rate: fine) |
| 7 | Fatebinder | four-lane breathing LFO from a Euclidean radar | **MOD type** | `src/fatebinder/` Rack-free, `make test-fatebinder` | 8: a MOD's page | LIGHT | four lanes into a MOD that aims at one setting: one lane a MOD, or a MOD with four aims; RATE as 1 V/oct means a tempo division here |
| 8 | Torsion | dual phase-distortion voice, six-stage contour, sub, feedback, chorus | instrument | `torsion/dsp.hpp` Rack-free; the rest in a 2400-line module | 30: three pages | MEDIUM | overlaps PHAZED (Apotheca's CZ): say why both |
| 9 | Concordance | divide-down paraphonic ensemble, eight registrations | instrument | `ensemble.hpp` Rack-free | 20 + drawbars in a menu: 2 pages | MEDIUM | paraphonic (one clock divided, shared filter/VCA) against Apotheca's keys; migrated old presets mean nothing here |
| 10 | Tessellation | three synced stereo delays in a circulating network | DELAY type | in the module (127 Rack references); growing per-channel buffers | 25: four settings is tight; a second type, or MODE | MEDIUM | the delay buffers (allocated in prepare here: easier than Rack's growth); kill jacks as buttons |
| 11 | Chiaroscuro | stereo VCA into a five-topology distortion, sidechain | DRIVE type | `src/dsp/effects.hpp` (Rack) | about 10: TYPE, DRIVE, DIST, MIX fit | LIGHT | the sidechain (DUCK's drum-lane source is the house's answer); the two `fastSin2Pi` signs |
| 12 | Reliquary | granular memory: a 60-second buffer that forgets | instrument (CLOUD's kin) or an effect that records | `src/reliquary/` Rack-free | 10: one page + macros | MEDIUM (grains) | 60 s stereo is 23 MB: allocated in prepare, freed in slices (engine.md `freeBig`) |
| 13 | Incantation | 8-band animated resonant filter bank with a step sequencer | FILTER type (the pattern on the song's clock) | module-bound; its test links libRack | 20: a PATTERN choice + 3 | MEDIUM | 24 patterns and tap tempo onto the song's tempo; reset-not-skip on a silent band |
| 14 | Athanor | autoharp synth: chord matrix, strumplate, memory | instrument + a chord effect | `athanor/logic.hpp` Rack-free | 19 + a 36-button matrix | MEDIUM | the matrix and strum are gestures: PADS or the chord effects take them |
| 15 | Campanile | change-ringing arpeggiator, ratchets, bass out | a NOTE effect (ARP type) | `src/campanile/` Rack-free | 15 | LIGHT | two clock domains (note, chord): "collapsing them is how this ships broken" |
| 16 | Susurrus | glides a chord's voices between its own notes; vibrato; pan | a CHORD effect | `src/susurrus/` Rack-free (but `chart.hpp`'s drawing) | 4 | LIGHT | it shapes pitch, not sound: a note-effect slot, glides through the synths' GLIDE |
| 17 | Evocation (+ Recollect) | gesture envelope generator, A/B gesture memory | **MOD type** (a drawn gesture) | `gesture.hpp` Rack-free | 25 + 8 | LIGHT | drawing a gesture needs the stick or touch; 2048-entry tables in a song file |
| 18 | Chimera | four-track cassette multitracker, glue compressor | parts: a CRUSH or DELAY type (cassette), a LEVEL type (its glue) | `src/chimera/` Rack-free | 27 | MEDIUM | the multitracker is Apotheca itself: take its tape and glue, not the deck |
| 19 | Tetrarch | four-voice rhythm engine with patterns | its drum voices into DRUM SYNTH / a kit | in a 4800-line module | 39 | LIGHT | the patterns duplicate the drum grid: take the voices |

**Left out, and why** (no sound made or shaped): Transmutation (a chord sequencer: its chord packs are already
Apotheca's, chordpacks-plan.md), Alembic and Crucible (expanders that carry data), Dioptra (a scope), Specula (VU
meters), Augury (a chord identifier: a possible picture for the phone's side panel), Divergence (a lane switch),
Nocturne TV (a visualizer: perhaps a side-panel picture later), Utility Panel (a blank).

### Recommended order

**Next to port: Torsion and Legion** (owner, 2026-12-03), after the quality measurements.

1. CLAIRAUDIENT (built) 2. INVOLUTION (built) 3. Legion 4. Reverie 5. Entanglement 6. Figura 7. Fatebinder (the first MOD
type) 8. Torsion 9. Concordance 10. Tessellation 11. Chiaroscuro 12. Reliquary 13. Incantation 14. Athanor
15. Campanile 16. Susurrus 17. Evocation 18. Chimera's parts 19. Tetrarch's voices.

Why: instruments and the two big effect families first (what the phone adds most), Rack-free headers with their own
tests before module-bound code (cheaper and safer), the MOD and note-effect kinds after the sound ones (they need app
work: a new MOD type, a gesture), and the ones that overlap Apotheca's own parts last.

## 3. The hard parts, in general

- **Stereo against the voice model.** Apotheca's synths and effects are stereo already (`render(left, right)`,
  `process(left, right)`), so a stereo voice is no trouble. Rack's polyphony is 16 channels of one module; a synth
  here has keys. CLAIRAUDIENT runs one module channel a key (8 keys). An EFFECT in Rack is often polyphonic too
  (Involution's 16 voices each filter one channel): here an effect sees one stereo sound, so it is the module's voice 0.
- **CV inputs with no Apotheca source.** A jack in Rack becomes a MACRO on an instrument (the eight that MODs and
  automation reach) or a SETTING on an effect (MODs and automation reach those too). What the cable did, the MOD does
  by turning the knob; the module's own smoothing then glides it. V/OCT is the key's pitch. Gates are notes.
  Clock inputs are the song's clock. Triggers (Involution's CHAOS FREEZE GATE) have no place yet: a button, later.
- **Panel-only gestures**: Evocation's drawn gesture, Athanor's strum and matrix, Tessellation's kill buttons,
  Reverie's FREEZE. Each needs a gesture by the house's buttons' standards (CLAUDE.md), proposed per port.
- **Menu data** (Clairaudient's oversampling, VINTAGE, NOISE; Involution's routing, chaos destination, character):
  settings on an instrument's page; on an effect, fixed at the module's usual unless one of its four.
- **Randomness**: Rack seeds from the clock. A port seeds from fixed numbers (or `noteSeed`/`takeSeed`), so Play from
  the top is the same sound and a bounce's TAKE rolls (CLAUDE.md).
- **Cost**: the modules were written for a desktop CPU (oversampling by default, per-sample control work). That is
  why they are phone-only.

## 4. Built: CLAIRAUDIENT and INVOLUTION (2026-12-02)

### How faithful, and how it was checked

**Until 2026-12-03 both put out the modules' own numbers, to the bit** (864,000 samples of INVOLUTION, core and
effect in blocks of 1 to 97; 2,016,000 of CLAIRAUDIENT's core in seven setups; 95,040 of the instrument: none
differed), with Rack's helpers rebuilt on both sides. **Since then they run on the house's helpers** (section 1, for
the licence) and are measured, not matched. `tools/shapetaker_compare/run.sh SHAPETAKER RACK_DSP_HEADER` copies the
two module structs out of the owner's checkout unchanged (everything before the widgets), compiles them headless
against a stand-in for Rack's engine (`fake/rack.hpp`: ports, params, no window) and Rack's own helpers (the header
given: on this desk, the old `rack_dsp.hpp` kept outside the repository for the measuring), and runs each beside the
port. Measured 2026-12-03:

| Case (1 to 4 s each) | Apart | Bands < 16 kHz | Bands 16 to 20 kHz |
| --- | --- | --- | --- |
| INVOLUTION as it comes (CUTOFF 1, RES 0): core, and the effect in blocks of 1 to 97 | -12.3 dB | 0.12 dB | 0.14 dB |
| INVOLUTION the slot's usual | -19.2 dB | 0.25 dB | 0.00 dB |
| INVOLUTION swept: cutoff, FORM, CHAOS, RESONANCE to the top | -11.2 dB | 0.43 dB | 0.86 dB |
| CLAIRAUDIENT as it comes, one key | -14.1 dB | 0.09 dB | 0.21 dB |
| CLAIRAUDIENT six keys, formant | -8.4 dB | 0.11 dB | 0.10 dB |
| CLAIRAUDIENT reverse sync, chance | -12.0 dB | 0.05 dB | 0.06 dB |
| CLAIRAUDIENT **mutual sync** | -2.9 dB | **4.77 dB** | 0.03 dB |
| CLAIRAUDIENT cross sync, 8X | -8.0 dB | 0.44 dB | 0.79 dB |
| CLAIRAUDIENT PWM, swap, noise | -8.1 dB | 0.22 dB | 0.29 dB |
| CLAIRAUDIENT 1X, clean (no resampler: only 2^x differs) | -366 dB (equal) | 0.00 dB | 0.00 dB |
| the CLAIRAUDIENT instrument, three keys held | -12.3 dB | 0.04 dB | 0.08 dB |

How to read it:
- **Bands**: the most any third-octave band's level differs from the module's (bands within 60 dB of the loudest:
  what is heard). Every case but MUTUAL is within **0.5 dB**, most within a quarter.
- **Apart** (the difference's RMS over the module's) is -8 to -19 dB, which sounds large and is not heard: the
  half-band filters are not linear-phase as Rack's sinc filters are, so near the top of the band the port is a
  fraction of a sample earlier or later than the module, and a saw's edge shifted that much is a large difference
  sample by sample with the same spectrum. The largest single samples (up to 25 V on six keys' sum) are those edges.
- **MUTUAL sync is the module's own chaos, not the port**: with Rack's resamplers kept and only Rack's 2^x
  (a polynomial good to about 1e-6) put in place of an exact one, the module itself moves by the same 4.76 dB; and
  the port against the module with an exact 2^x is 0.10 dB. The port is the module with an exact 2^x. Every other
  case moves by under 0.02 dB from 2^x alone.
- **Aliasing is less than the module's**: what would fold back below 19.2 kHz is 70 dB down (the module's 32-tap
  decimators let 28.8 kHz, which folds to 19.2 kHz, through at -16 dB, 34 kHz, folding to 14 kHz, at -30 dB; the house's:
  -70 and -93 dB). With the high notes and MUTUAL's edges, the port is cleaner up there than the module.
- The cost did not move beyond the desk's noise (`--measure`, 2026-12-03, load 1.4: 4X 8 keys 21 to 26% of a desk
  core against 22 to 25% before; INVOLUTION 4.2% against 3.7%).

`shapetaker_test testHouseHelpers` holds the helpers (2^x within 1e-6; the resamplers unity at DC, the modules' top
within 0.1 dB, 68 dB and more down where it folds back); `shapetaker_test` pins each port's checksum (remade
2026-12-03), so a change to either sound fails the suite without the Shapetaker checkout.

One module habit kept on purpose: Clairaudient reads FORMANT RATIO, ASYMMETRY and MUTUAL a sample before its other
knobs (they are taken at the top of its `process()`), so they follow a turned knob one sample late, and its very first
sample uses the module's starting values. The port does the same; without it the first comparison differed.

### Mutation testing

23 mutants of the ports, the phone-only list and the carry search (2026-12-02): 18 killed at once; four lived and
were killed by new checks (a key let go while its stolen slot fades, a reused slot not fresh, a held key stolen
before a let-go one, and in effects.cpp the coarse reading search); one lives and is **equivalent**: INVOLUTION's
"sound in keeps it awake" (sound in wakes it on that very sample, so going to sleep a tick early changes nothing).
The sums themselves are held by the checksums and the harness: any change to the module's arithmetic fails both.
The house's helpers (2026-12-03): 19 mutants of `house.hpp` and its callers (the clamp, the crossfade, 2^x, each
resampler's stages, ModuleTop's taps and memory, settle): 14 killed at once; two killed by a new check
(`testInvolutionSettles`: INVOLUTION's upsampler, left to itself on silence, sticks at the smallest numbers); two were
of CLAIRAUDIENT's settle, taken out (below); one lives, **equivalent**: the effect not calling `settle()` each tick (the same sound to the bit; only the time denormal
arithmetic takes where nothing flushes them). A settle for CLAIRAUDIENT was written and taken out: its decimators
never hold tiny numbers (a sounding key's oscillators are full scale; a silent slot is not worked, and starts fresh).

### What each is in Apotheca

**INVOLUTION** (`engine/src/fx/involution.cpp`, `EffectKind::Involution`, 37, word `involution`; **LIQUID on the
screen**, the module's own word, as INVOLUTION's ten letters are over the FX list's eight: OPEN for the owner): a FILTER type with
CUTOFF, RESONANCE, FORM (reads LOW, BAND, HIGH and percentages between) and CHAOS. Left of the module, fixed at its
usual: COUPLING 0, SPREAD 0, CHAOS RATE 0.5 Hz, LINK on, PARALLEL, FULL FIELD, LIQUID. Rack's +-5 V is Apotheca's +-1.
It sleeps by a rule of its own: the module is never silent at rest (its drive's bias sits at 0.012 V in each filter,
stirred by the chaos at -134 dB), so glide.hpp's rule never comes; it sleeps 2 s after nothing came in and nothing over
-120 dB went out (3.4 s after a loud sound, measured), holding its state, and wakes from it. **OPEN for the owner:
which four settings** (COUPLING and SPREAD are the module's stereo; a second type, INVOLUTION X, could carry them).

**CLAIRAUDIENT** (`engine/src/clairaudient.cpp`, `SynthKind::Clairaudient`): eight keys, each a module channel, the
shared envelope (ATTACK, DECAY, SUSTAIN, RELEASE: the module has none) and LEVEL. 23 settings, every one of the
module's knobs and menu items in its own range and usual value; the two sync switches are one SYNC choice (OFF,
CROSS, REVERSE, MUTUAL: nothing lost, CROSS wins in the module). Macros: the module's six CV jacks (V SHAPE, Z SHAPE,
XFADE, DEPTH, WIDTH, CHANCE), then ASYM and RELEASE. Ten presets (SELF), the first the module as it comes. Z follows V
(the module with Z's V/OCT empty). A knob turned glides there over about 10 ms. **OPEN: the presets; the keys (8);
the level (a key at 0.25 of full scale).**

### Cost (measured on this desk, 2026-12-02, under load: 12 to 17 on 4 cores, so high)

`./build/shapetaker_test --measure`, best of five runs of a second's 64-frame blocks:

| | Desk core, 1 s | A key | MORPH for scale |
| --- | --- | --- | --- |
| CLAIRAUDIENT 1X, 8 keys | 12.9% | 1.6% | 0.05% a key |
| CLAIRAUDIENT 2X | 22.1% | 2.8% | |
| CLAIRAUDIENT **4X (its usual)** | **36.7%** | **4.6%** | |
| CLAIRAUDIENT 8X | 64.3% | 8.0% | |
| INVOLUTION, one stereo instance | **5.9%** | | |

Callgrind (load-free): CLAIRAUDIENT at 4X is about 6,000 instructions a key a sample, 85% in the oscillators and
formant (four sigmoid copies and eight sines at 4X), the rest the two 32-tap decimators (since 2026-12-03 the house's
half-bands and ModuleTop: about the same time, section 4 "How faithful"). On the handheld that is
roughly a whole core for one key: **phone only, as planned**. On the phone (guessed at the desk's speed a core) 8 keys
at 4X is about a third of a core, before load is taken off the desk's figure. The SPEED TEST on the phone is the real
figure. Further speed (four copies at once with SIMD, the formant sines by rotation) would
move the bits and needs the owner's ear: not done.

### CLAIRAUDIENT in the app (2026-12-03)

`TrackKind::Clairaudient` (appended), its row LAST in `instruments.cpp` with `phoneOnly` (word `clairaudient`, presets
`NAME.clairaudient`, CLAIR in a narrow column, "two sigmoid oscillators and a formant"). SONG's + TRACK list reads
`offeredInstrument()`: nine on the desk and the handheld, ten where `offerPhoneOnly()` (the phone's build defines
`APOTHECA_PHONE` since this commit: CMakeLists.txt's iOS branch; `APOTHECA_PHONE_KINDS=1` on the desk). The ten
presets are its engine table, as ACID's and MORPH's first ones are; `app/presets/clairaudient.inc` adds none yet.

| Page | Settings (each in its unit) |
| --- | --- |
| MAIN | PRESET, and the eight macros: V SHAPE, Z SHAPE, XFADE, DEPTH, WIDTH, ASYM, CHANCE, RELEASE (none a choice: each takes a MOD) |
| OSC | V OCTAVE (+1), Z SEMI (+7 ST), V FINE and Z FINE (CENTS), V SHAPE and Z SHAPE (%), WAVE (SIGMOID, PWM), XFADE (V ONLY, V 70 / Z 30, Z ONLY) |
| VOICE | SYNC (OFF, CROSS, REVERSE, MUTUAL), CHANCE, FADE (EQUAL, SWAP), VINTAGE, NOISE (OFF, %), **OVERSAMPLE** (1X, 2X, 4X, 8X) |
| FORMANT | DEPTH, RATIO (X0.5 to X7), ASYM, WIDTH (0 to 200%, 100% the module's natural) |
| AMP | ATTACK, DECAY, SUSTAIN, RELEASE (the house's envelope readings), LEVEL (DB) |

**OVERSAMPLE** is the module's own word (owner, 2026-12-03; it was CLEAN while the words test still barred the
removed synth's OVERSAMPLING, a ban the owner lifted): more is a cleaner top and costs more. No ROLL (Y on MAIN does nothing). Every setting has an icon (OVERSAMPLE: the filter's; RATIO reads as
a compressor's knee, the rule list's, OPEN). Stills: `clairaudient`, `-1` to `-4`, `-long`, `add-track-phone`, each
looked at with `--phone`, `--text-size xl` and `--theme latte`. The top bar cuts "4 CLAIRAUDIENT" to fit beside the
play strip ("4 CLAIRAU"), as it cuts any long name; the phone's side panel says CLAIR in a narrow box. Ten
instruments changing a track's close the rows to 32: there the names are in the small lettering, a pixel closer
(`change-instrument-phone`; nine elsewhere, as before).

Mutation testing (2026-12-03): 16 mutants of the app side (the offered list, the row's flag, SONG's list, the DEVICE
screen, readings, names, the player's preset, the lists of presets, the built-in data, the OVERSAMPLE icon, then called CLEAN): 12 killed at
once, two killed by new checks (`app_test --clairaudient`: the built-in data read, a preset added there starting from
As It Comes or its `base`), two live and are **equivalent while CLAIRAUDIENT's row is last**: `offeredInstrument()`
not skipping a phone-only row, and SONG adding `kInstruments[choice]` (with the only phone-only row last, both are the
same row). A phone-only row put anywhere but last would make them real; the test says so by checking it is last.

### What is not done

- **INVOLUTION's app side is in**: the table carries it, the FX screen's picture draws its response (FORM's blend, a
  faint curve where CHAOS can take the cutoff), FORM and CHAOS have icons. Not checked: FILTER's line with seven
  types when it is offered, at XL (textsize_test holds today's lists, without it); no still taken.
- **The handheld and a song with a phone-only kind**: it is made and plays there (it is in every build); batch 5 of
  the iPhone plan (freeze on the phone) is not built.
- Nothing heard. Nothing run on the handheld or a phone.

## 5. Phone-only kinds (the flag)

`engine/include/apotheca/phone_only.hpp`: `offerPhoneOnly()` / `setOfferPhoneOnly()`. An effect's row has
`phoneOnly`; the effect list (`effectAt`, the families, the types, a bus's list) leaves such a kind out unless
offered. Default: offered where the build defines `APOTHECA_PHONE` (the iOS project, when there is one), or the
desk's environment says `APOTHECA_PHONE_KINDS=1`; never on the handheld. Ids are appended as ever (INVOLUTION 37,
CLAIRAUDIENT after MORPH in the memory-only `SynthKind`); a song names them by word.

## 6. The owner's calls

1. **Which modules, and in what order** (recommended: section 2's order). OPEN.
2. **The Rack helpers' licence** (section 1): DONE 2026-12-03, Apotheca's own (the owner's instruction: replace every
   helper). OPEN: whether to squash the branch so git's history no longer holds `rack_dsp.hpp`; and whether to keep
   `ModuleTop` (the modules' top-octave fall) or let the ports be flat to 19 kHz, a touch brighter than the modules.
3. **INVOLUTION's four settings** (CUTOFF, RESONANCE, FORM, CHAOS now), whether a second type carries COUPLING,
   SPREAD and CHAOS RATE, and its name on screen (LIQUID now). OPEN; the owner is undecided on LIQUID (2026-12-03).
   The ports' presets are not a concern (owner, 2026-12-03).
4. **CLAIRAUDIENT's keys, level and presets** (8, 0.25, ten SELF presets), its page layout. OPEN. (The setting is OVERSAMPLE: owner, 2026-12-03.)
5. **Faster at the cost of the module's exact bits** (SIMD, rotation sines): OPEN; not done. (The bits already moved
   for the licence; the ear is still the judge.)
