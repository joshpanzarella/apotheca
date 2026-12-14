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
| 3 | **Legion** | seven drifting saws, tearing and locking | instrument LEGION (**built**, section 8) | `src/legion/` Rack-free (own clamp), `make test-legion` | 17 settings on 3 pages, 8 macros | **MEDIUM, measured** (0.3% a desk core a key at 1X, 0.6 to 0.9% at 2X) | the synchroscope is a picture; "slow-motion screen" |
| 4 | Reverie | five-mode stereo reverb on a Dattorro plate | REVERB types (FIELD BLUR, AFTERIMAGE, REVERSE, LO-FI, MODULATED), or one type with a MODE choice | `src/reverie/` mostly Rack-free; `dattorro_plate.hpp` and `reverb_modes.hpp` include Rack; `make test-reverie` | about 8 context-sensitive knobs: 4 a type works only if each mode's four are chosen | MEDIUM | a send bus (wet only, the house rule); FREEZE (never saved: fits a held button); the waterfall display |
| 5 | Entanglement | 8-operator constellation FM, mutating algorithms | instrument | `constellation.hpp` Rack-free, tested (`make test-entanglement`) | 14: two pages | HEAVY (8 operators a voice, the accurate sine: a guess) | ORBIT (a menu motion) as a setting; MUTATE as a button; algorithms 4 and 8 pinned as they are |
| 6 | Figura | stereo Z-plane filter: a cube of eight 14-pole filters | FILTER type | `src/figura/` Rack-free, `make test-figura` | 5 knobs + PITCH: X, Y, Z, EMPHASIS fit 4; PITCH and MIX left fixed or a second type | HEAVY (seven sections in series, two sides) | coefficients re-set per `Key`; trims measured at 48 kHz (Apotheca's rate: fine) |
| 7 | Fatebinder | four-lane breathing LFO from a Euclidean radar | **MOD type** | `src/fatebinder/` Rack-free, `make test-fatebinder` | 8: a MOD's page | LIGHT | four lanes into a MOD that aims at one setting: one lane a MOD, or a MOD with four aims; RATE as 1 V/oct means a tempo division here |
| 8 | Torsion | dual phase-distortion voice, six-stage contour, sub, feedback, chorus | instrument TORSION (**built**, section 9) | `torsion/dsp.hpp` Rack-free; the rest in a 2400-line module | 37 settings on 5 pages, 8 macros | **MEDIUM, measured** (1.0% a desk core a key at 1X, 2.9% at 4X) | overlaps PHAZED (Apotheca's CZ): section 9 says why both |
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

**Next to port: Torsion and Legion** (owner, 2026-12-03), after the quality measurements. LEGION is built (section 8), TORSION too (section 9).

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
(the module with Z's V/OCT empty). A knob turned glides there over about 10 ms. **OPEN: the presets; the keys (8).**
The level (a key at 0.13 of full scale, was 0.25) was set by fix 5 (section 7).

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
4. **CLAIRAUDIENT's keys, level and presets** (8, 0.25, ten SELF presets), its page layout. OPEN. The level is
   decided: lower it (2026-12-03); 0.13 now (the owner's pick over 0.14, for 0.7 dB of room) (section 7, fix 5). (The setting is OVERSAMPLE: owner, 2026-12-03.)
5. **Faster at the cost of the module's exact bits** (SIMD, rotation sines): OPEN; not done. (The bits already moved
   for the licence; the ear is still the judge.)

## 7. Sound quality, measured (2026-12-03)

**Decided (owner, 2026-12-03): fix all of CLAIRAUDIENT's faults below (1 to 4, at 2X and up where marked, 1X kept to
the module) and lower its level to sit with the other synths (fix 5).**

**DONE (2026-12-03), one commit a fix.** The tables after this block are the measurements the fixes were planned
from (the sound before them); "Fixed: before and after" below has the new figures. **Nothing was listened to, and
nothing ran on the handheld or a phone**: every figure is the desk's.

### Fixed: before and after

**Aliasing** (A-weighted, power mean C3 to C7, `measure` as the table below; before is main at afe6609). 1X is
the module's and did not move.

| Setting | 1X | 2X | 4X (its usual) | 8X | Fix |
| --- | --- | --- | --- | --- | --- |
| As it comes (SHAPE 50, DEPTH 50) | -37.3 | -45.2 -> **-60.7** | -51.4 -> **-73.7** | -57.6 -> **-85.6** | 1 |
| Saw (SHAPE 0, DEPTH 0) | -37.7 | -46.5 -> **-69.0** | -52.8 -> **-87.5** | -58.9 -> **-96.8** | 1 |
| SHAPE 100, DEPTH 0 | -34.1 | -47.7 -> -52.5 | -55.5 -> **-79.3** | -61.7 -> **-98.8** | 1 |
| SHAPE 50, DEPTH 100 | -31.5 | -43.6 -> -47.4 | -51.1 -> -59.7 | -57.5 -> -71.5 | 1 |
| SHAPE 100, DEPTH 100 | -27.6 | -37.4 -> -37.7 | -48.0 -> -48.8 | -60.4 -> -66.3 | 1 |
| PWM 50%, DEPTH 0 | -34.4 | -42.0 -> **-68.6** | -48.2 -> **-87.1** | -54.4 -> **-96.4** | 1 |
| PWM 50%, DEPTH 50 | -27.9 | -34.2 -> -48.6 | -40.2 -> -54.4 | -46.3 -> -60.4 | 1 |
| As it comes, SWAP | -42.3 | -51.3 -> **-64.0** | -57.5 -> **-76.7** | -63.8 -> **-89.1** | 1 |
| CROSS sync, Z +7 | -28.3 | -35.0 -> **-54.3** | -40.7 -> **-66.8** | -46.9 -> **-80.1** | 2 |
| CROSS sync, Z +19 | -23.4 | -29.8 -> -45.0 | -35.8 -> -58.8 | -41.9 -> -72.8 | 2 |
| REVERSE sync, Z +12 | -14.5 | -16.9 -> **-38.1** | -20.6 -> **-44.5** | -25.1 -> **-51.9** | 2 |
| MUTUAL sync, Z +12 (chaos) | -8.1 | -13.2 -> -28.7 | -16.2 -> -44.7 | -16.1 -> -25.9 | 2 |
| VINTAGE 50 (its usual) | -38.6 | -46.5 -> **-56.8** | -49.8 -> **-57.6** | -51.3 -> **-57.5** | 1, 3 |
| VINTAGE 100 | -37.3 | -40.5 -> -41.5 | -40.5 -> -41.3 | -40.7 -> -41.3 | 3 |

- **Fix 1** (the PolyBLEP after the output tanh, at the jump's true size; PWM's edges and SWAP the same way): the
  trial's gain and more, as planned. Where DEPTH is up the gain is smaller: the formant's curve itself is the rest.
- **Fix 2** (the syncs at their moment: CROSS's reset a PolyBLEP; REVERSE's and MUTUAL's turns put back where
  they were due, with a BLAMP): 15 to 25 dB on CROSS, 20 to 27 on REVERSE. MUTUAL at 8X is chaos (a different
  take each time), not a measure.
- **Fix 3** (VINTAGE's bus colour at twice the rate between two half-band filters, 2X and up): VINTAGE 50 gains
  about 5 dB over fixes 1 and 2 alone (-52.3 / -52.2 / -52.0 before it). At VINTAGE 100 nothing more is to be had:
  the colour at four times the rate measured the same as at twice, and with no colour at all it is -52, so the
  rest is the tanh mixing VINTAGE's detuned V and Z (intermodulation, not aliasing). ADAA was not built: it could
  not win more here, and would dull the top.

**DC (fix 3, every setting).** A DC blocker of the module's kind, at 2 Hz, after the bus colour. One key held:
-39 to -75 dBFS -> **-70 to -101**; four keys: -30 to -65 -> **-62 to -84**. What is left is the drift's slow
wander (it falls the longer it is measured), not an offset.

**Zipper (fix 4).** CLAIRAUDIENT: a macro's new value comes in a straight line over the 512-sample tick (every
setting), and at 2X and up the core reads its knobs the sample they move. INVOLUTION: each new setting in a straight
line over the 64-sample tick (every setting). Figures in "Zipper noise" below (before -> now: CLAIRAUDIENT DEPTH,
0.1 s sweep at 4X, -29.3 -> none; at 1X -38.7; INVOLUTION CUTOFF -31.9 -> -52.8).

**Level (fix 5): 0.25 -> 0.14 of full scale, then 0.13 (owner, 2026-12-03: 0.7 dB of room under the ceiling, not 0.1).** At 0.25 eight keys peaked at up to 2.17 (+6.7 dBFS: preset 7, five
chords tried, struck together so the fresh oscillators start in step). A track at its usual LEVEL (0.65) puts
that times 0.65 on the master, whose soft ceiling bends from 0.8: the gain must be under 0.142. At 0.14 the loudest
through the engine is 0.790 (`testClairaudientLevel`, every preset); 0.15 reaches the ceiling. One key held, median
RMS: -15.8 -> -20.8 dBFS (JX3P -20.3, MORPH -19.2). **The margin is thin: 0.1 dB at the worst chord.** 0.13 would
leave 0.7 dB, at -21.5 RMS; the owner's call (section 6, call 4).

**1X against the module (faithfulness).** At 1X only the DC blocker, the level and a moving macro's line may
change it, and only they do:
- `tools/shapetaker_compare` (the module itself beside the port): every 1X case keeps its third-octave bands
  within 0.04 dB of the module's, but one: CROSS sync at 1X, 1.17 dB in the 25 Hz band, 59 dB under the loudest
  (the offset the blocker took out; its 31 Hz band 0.47, the rest under 0.06). The 1X cases are no longer the same
  to the bit ("apart" -21 to -29 dB): the blocker's phase at the lowest notes. MUTUAL fails as it did before the
  fixes (chaos). At 2X and up "cross sync, 8x" now differs by 2.4 dB in a band (fix 2 took out what the module's
  sync aliasing put there), and INVOLUTION's "swept" in blocks by 1.6 dB (fix 4's ramp makes it 64 samples later
  than the module's sweep; the core itself is unchanged).
- `tools/port_quality` (main against this, 1X, 30 core renders, VINTAGE 0 and 50): every band from 25 Hz up within
  0.03 dB. The instrument's ten presets, four keys, the level divided out: from 90 Hz within 0.03 dB on the loud
  bands, 0.28 at most on bands 40 dB down; under 90 Hz (below the lowest key, 40 dB and more down) up to 19 dB:
  the offset's steps as keys start and stop, gone with the offset.
- A steady 1X sound in the core is the same to the bit after fix 4 (`testClairaudient1X`'s sum did not move).

**Cost** (`timing3`, each stage's engine built in turn and run in turn, best of 40; desk load 1.4 to 1.9 on 4
cores; % of a desk core a key, 8 keys held, preset 0):

| Stage | 1X | 2X | 4X | 8X | 4X, a MOD on two macros | INVOLUTION, one (still / CUTOFF moved) |
| --- | --- | --- | --- | --- | --- | --- |
| before (afe6609) | 0.99 | 1.52 | 2.51 | 4.50 | 2.54 | 3.67 / 3.65 |
| fix 1 | 0.98 | 1.67 | 2.82 | 5.12 | 2.77 | |
| fix 2 | 0.97 | 1.71 | 2.85 | 5.20 | 2.81 | |
| fix 3 | 0.99 | 1.80 | 2.96 | 5.36 | 2.97 | |
| fix 4 | 0.99 | 1.80 | 2.91 | 5.31 | 2.97 | 3.65 / 3.68 |
| fix 5 (all) | 0.98 | **1.78** | **2.95** | **5.25** | 2.93 | 3.67 / 3.65 |

Fix 1 is most of it (+0.15 at 2X, +0.3 at 4X, +0.6 at 8X: two or three tanh round each jump, and the jumps come
twice as often at twice the rate); fix 3 about +0.1 at every setting from 2X (the half-bands, once a key at the
plain rate); fixes 2, 4 and 5 are within the desk's noise (about 0.05). 1X and INVOLUTION did not move. All told
**about 17% more a key from 2X up**. On the handheld (13 to 20 times the desk) one key at 4X is 38 to 59% of a
core: phone only, as before.

**Tests** (`shapetaker_test`): `testClairaudient1X`, `testClairaudientEdges`, `testClairaudientSync`,
`testClairaudientColor`, `testClairaudientMacroLine`, `testClairaudientKnobsRead`, `testInvolutionRamp`,
`testClairaudientLevel`; each fix broken by hand (mutants) and seen to fail, listed in its commit.

**CLAIRAUDIENT has three real faults and INVOLUTION has none worth fixing.** CLAIRAUDIENT's aliasing (tones that
are not harmonics of the note, folded back from above the top of the band) falls only about 6 dB for each doubling
of CLEAN, where a clean oscillator falls about 20: one stage at the output undoes the oscillators' edge smoothing. A
trial on a copy fixes most of it for free (+20 dB at 4X). Its sync modes and VINTAGE add more. INVOLUTION is 70 to
100 dB clean, as clean as the module or cleaner, and float is precise enough.

**Measured on the desk only.** Nothing was heard, and nothing ran on the handheld or a phone. Which numbers are
audible is a judgement (given in each table), not a listening test.

How it was measured (`tools/port_quality/`; `build.sh`, then `analyze.py`, every table below comes out of it):

- **Alias to signal**: a steady note, then its spectrum (32768 samples through a Kaiser window whose leakage is
  150 dB down). Every bin near a harmonic of the note counts as the note; every other bin from 20 Hz to 20 kHz
  counts as aliasing. In dB, the aliasing against the note. **A-weighted** means each bin is weighted as the ear
  roughly weights it (less below 500 Hz and above 10 kHz); the tables give that unless they say "flat".
  VINTAGE 0, so the pitch holds still, unless said.
- **The reference**: the same sums run at 128 times 48 kHz with no oversampling, then brought down by a long
  filter. It says how clean the sums themselves can be, and whether a case repeats at all.
- **The module**: built in beside the ports with the same stand-in for Rack as `tools/shapetaker_compare/` and a
  copy of Rack's resamplers kept outside the repository (`rack_dsp.hpp`, rebuilt from Rack's sums, not Rack's own
  file). At 1X the port and the module are the same to the bit.

### CLAIRAUDIENT: aliasing

A-weighted alias to signal, averaged over C3 to C7 (in power), at 48 kHz. CLEAN is the module's oversampling;
4X is its usual. Roughly: under -60 dB nobody hears it; -50 is heard on a high solo note in a quiet mix; -40 is
heard as a grainy or bell-like haze on high notes; -20 is plainly a second, wrong tone.

| Setting | 1X | 2X | 4X | 8X | Worst at 1X | Reference (C4, C6) |
| --- | --- | --- | --- | --- | --- | --- |
| As it comes (SHAPE 50, DEPTH 50) | -37.3 | -45.2 | **-51.4** | -57.6 | -24.6 (C8) | -82, -82 |
| Saw (SHAPE 0, DEPTH 0) | -37.7 | -46.5 | -52.8 | -58.9 | -30.8 | -84, -83 |
| SHAPE 100 (hardest), DEPTH 0 | -34.1 | -47.7 | -55.5 | -61.7 | -20.5 | -87, -86 |
| SHAPE 50, DEPTH 100 | -31.5 | -43.6 | -51.1 | -57.5 | -17.3 | -83, -81 |
| SHAPE 100, DEPTH 100 | -27.6 | -37.4 | -48.0 | -60.4 | -16.6 | -87, -86 |
| CROSS sync, Z +7 | -28.3 | -35.0 | -40.7 | -46.9 | -19.4 | -72, -70 |
| CROSS sync, Z +19 | -23.4 | -29.8 | -35.8 | -41.9 | -14.8 | -70, -65 |
| **REVERSE sync, Z +12** | **-14.5** | -16.9 | **-20.6** | -25.1 | -2.0 | -58, -55 |
| MUTUAL sync, Z +12 (chaos: see below) | -8.1 | -13.2 | -16.2 | -16.1 | +2.9 | -50, -50 |
| PWM 50%, DEPTH 0 | -34.4 | -42.0 | -48.2 | -54.4 | -27.0 | -79, -79 |
| PWM 20%, DEPTH 0 | -33.0 | -40.8 | -47.2 | -53.1 | -23.8 | -79, -77 |
| PWM 50%, DEPTH 50 | -27.9 | -34.2 | -40.2 | -46.3 | -20.9 | -71, -70 |
| VINTAGE 50 (its usual) | -38.6 | -46.5 | -49.8 | **-51.3** | -24.4 | |
| VINTAGE 100 (Old Machine) | -37.3 | -40.5 | -40.5 | **-40.7** | -23.1 | |

![aliasing by note](shapetaker-ports/clair-alias-by-note.png)
![aliasing by setting](shapetaker-ports/clair-alias-by-setting.png)
![a C6 spectrum, 1X and 4X](shapetaker-ports/clair-spectrum-c6.png)

What it says:

- **It is worst on high notes** and gets about 3 dB worse an octave: at 4X, C3 -52, C6 -52, C8 -45 (as it comes).
  At 1X the top two octaves are -25 to -31: plainly heard.
- **Each doubling of CLEAN buys only about 6 dB** (8 dB from 1X to 2X), in every setting. The reference, the same
  sums at 128X, is 25 to 30 dB cleaner than 8X: the sums are fine, the oversampling just cannot catch up.
- **The port is the module, or a little cleaner.** At 4X the module measures within 1 dB of the port below C5 and
  1 to 5 dB worse above it (its resamplers let more through near the top). At 1X they are the same to the bit.
- **REVERSE and MUTUAL repeat every two cycles of V** (each flip lasts a cycle), so they are counted against half
  the note. Counted so, the reference is 55 to 60 dB clean for REVERSE: what the port adds (-15 to -25 dB) is the
  port's. MUTUAL is chaos on purpose (its reference is -50 dB "unclean" by itself); its -16 dB at 4X and 8X is part
  chaos and part the same fault as REVERSE.
- **VINTAGE stops the gain at 2X**: at 50 (its usual) nothing gets past -51 dB at any CLEAN; at 100, -41 dB.

**Why, found by trying fixes on a copy** (`tools/port_quality/trial_fixes.py`; never applied to `engine/src`):

1. **The output tanh after the edge smoothing.** Each oscillator's jump at the end of its cycle is smoothed by a
   PolyBLEP (a small correction over the two samples round a jump, which removes most of the aliasing a sharp
   jump makes). Then V and Z are mixed and put through a tanh (a soft clip) at the oversampled rate. The soft clip
   bends the smoothed jump into a shape the correction no longer matches, and what is left is a sharp jump again.
   On its own the smoothed saw is -60 dB at 2X and -78 at 4X (measured in a model); through the tanh, -43 and -50.
2. **The jump is measured on the wrong curve.** The size of the jump the PolyBLEP corrects is worked out once a
   sample from the plain sigmoid, but the formant (DEPTH) bends the sigmoid every sample, so with DEPTH up the real
   jump is a different size and the difference is not smoothed at all.
3. **Sync events land on the sample grid.** CROSS resets Z with no smoothing at all; REVERSE and MUTUAL turn an
   oscillator round at the first oversampled sample after V's cycle ends, not at the moment it ended. The flips
   then wander against the sample grid and the pattern beats (sidebands near each harmonic: a rough, buzzing edge).
   Smoothing the backwards-running wrap (the module skips it) changed nothing measurable: the flips are the fault.
4. **VINTAGE's bus colour** (a tanh on each key after the resamplers, at the plain rate) aliases by itself.

The trial fix for 1 and 2 (the PolyBLEP applied after the tanh, with the jump measured where it comes out of the
tanh, on the curve as the formant shaped it):

| Setting | Trial | 1X | 2X | 4X | 8X |
| --- | --- | --- | --- | --- | --- |
| As it comes | shipped | -37.3 | -45.2 | -51.4 | -57.6 |
| As it comes | **trial** | -42.4 | **-60.0** | **-71.7** | -80.5 |
| Saw | trial | -47.0 | -69.5 | -88.1 | -96.9 |
| SHAPE 100, DEPTH 0 | trial | -35.2 | -52.5 | -79.3 | -98.8 |
| SHAPE 50, DEPTH 100 | trial | -32.4 | -47.4 | -59.6 | -71.2 |
| VINTAGE 50 | trial | -42.0 | -52.4 | -52.2 | -52.0 |
| VINTAGE 50 | trial, and no bus colour | -44.2 | -60.7 | -66.2 | -66.7 |
| CROSS sync, Z +7 | trial | -30.7 | -36.9 | -42.9 | -48.9 |
| REVERSE sync, Z +12 | trial | -14.6 | -16.9 | -20.6 | -25.1 |

![the trial fix against the shipped sound](shapetaker-ports/clair-trial-fix.png)

Its cost did not show (a render of five notes at 4X: 0.90 s with it, 1.04 s without, within the desk's noise):
the extra work is two or three tanh on the two samples round each jump. The trial leaves out SWAP fade and PWM
(PWM's own edges are smoothed before the same tanh: the same fix applies). Not tried: smoothing the sync events
(fault 3), and the bus colour at a higher rate (fault 4); "no bus colour" in the table is the most that fix can win.
At VINTAGE 100 the rest (-51 dB at every CLEAN) does not fall with CLEAN, so it is the drift's own spread round
each harmonic, not aliasing.

### INVOLUTION

The effect as it ships (Apotheca's +-1 in and out; CHAOS 0 so the cutoff holds still), the module beside it.

| What | Port | Module | Heard? |
| --- | --- | --- | --- |
| Aliasing, sine 0 dBFS, 100 Hz to 6 kHz, RES 0 to 75% | -117 to -139 dB | -113 to -143 dB | no |
| Aliasing, sine 0 dBFS, 10 kHz | -89 to -107 dB | **-50 to -59 dB** | no (module: barely) |
| Aliasing, sine +6 dBFS, 10 kHz | -72 to -80 dB | -46 to -49 dB | no |
| Aliasing, band-limited saw 110 to 1760 Hz, -6 to +6 dBFS, RES 50 and 75% | -72 to -103 dB | -46 to -98 dB | no |
| Distortion (THD: the harmonics against the note), sine 0 dBFS | -13 to -35 dB | the same within 2 dB | yes, by design: its drive stage |
| Distortion, sine -12 dBFS, RES 0 | -48 to -94 dB | the same | no |
| Noise with silence in (no sleep), RES 0 to 50% | under -200 dB (CHAOS 0), -120 to -130 dB (CHAOS 100) | | no |
| DC at the output, sine in | -124 to -144 dBFS; saw -87 to -101 dBFS | | no |
| Level, 110 Hz saw at -12 dBFS, its usual | -2.2 dB (FILTER: 0.0) | | slightly quieter |
| Float against double, below self-oscillation | -78 to -97 dB under the sound | | no |

- **Float is precise enough.** A copy in double (`gen_double.sh`: every `float` made `double`, every constant kept
  at its float value) differs from the shipped float by 78 to 97 dB under the sound, worst at the lowest cutoff
  (37 Hz, RES 75%: -78 dB; 25 Hz: -88 dB), and the difference sits 95 dB and more under the loudest harmonic.
  At RES 90% the two copies' own singing tones drift apart in phase (-47 dB): a different take, not an error. In
  double the chaos itself parts from float's after a while (CHAOS 25%: -107 dB at 3 s), which nobody hears.
- **Self-oscillation** (the filter singing by itself): from about RES 85% (from 75% with CUTOFF 0.9 and over, or
  with a quiet sound in). It holds at -10 to -20 dBFS, never dies and never sleeps; a filter at RES 90% with
  silence in starts singing on its own drive bias. Its pitch is about half the CUTOFF reading: CUTOFF 232 Hz sings
  at 136 to 148 Hz, 1.2 kHz at 658 to 690 Hz, 7.4 kHz at 3.3 kHz; at 62 Hz it never sings (the module's bass
  protection). The module does the same. Not a fault in the sound; the CUTOFF reading is just not the pitch.
- **Denormals** (numbers too small to matter that the processor works out slowly): a 20 s tail after a sound is 22 to
  29% slower with flush-to-zero off in the core that never sleeps (1066 and 1121 against 874 and 869 ns a sample, two
  runs). The effect, which sleeps after 2 s, shows nothing beyond the desk's noise (212 to 272 ns either way). The app and a bounce flush them (engine.md), so only the tests see it. Which state decays into
  them was not traced.

![a 0 dBFS sweep through port and module](shapetaker-ports/involution-sweep.png)
![float against double](shapetaker-ports/involution-float-vs-double.png)

### Zipper noise (a knob turned fast heard as a buzz of little steps)

A knob swept as a MOD sweeps it, against the same sweep made smooth: the spectra's difference over the sweep, in dB
against the sound (the steps' lateness, a few milliseconds, is taken out first: it is not heard). Under about -40 dB
it is hidden by the sweep itself; -30 dB is a faint grain on a fast sweep.

**Before fix 4** (the measurements it was planned from):

| Port, knob | Sweep | How it steps | Added |
| --- | --- | --- | --- |
| INVOLUTION CUTOFF | 0.3 to 0.9 in 0.1 s / 0.5 s | a MOD's value every 64 samples, then the module's 1 ms and 2 ms glides | **-31.9** / -43.1 |
| INVOLUTION FORM | 0 to 1 in 0.1 s / 0.5 s | the same, 15 ms glide | -42.9 / -46.6 |
| INVOLUTION RES | 0 to 75% in 0.1 s / 0.5 s | the same | -52.1 / -48.6 |
| CLAIRAUDIENT SHAPE | 0.1 to 0.9 in 0.1 s / 0.5 s | knobs read every 32 samples (the module's) | -43.1 / -59.5 |
| CLAIRAUDIENT SHAPE | | a macro every 512 samples, glided 10 ms | -30.9 / -40.0 |
| CLAIRAUDIENT SHAPE | | **both, as it shipped** | **-30.1** / -39.9 |
| CLAIRAUDIENT XFADE | 0 to 1 | both, as it shipped | -32.8 / -45.0 |
| CLAIRAUDIENT DEPTH | 0 to 1 | both, as it shipped (knobs every 32 alone: -37.3 / -52.1) | **-28.0** / -39.5 |

The larger part on CLAIRAUDIENT was the engine's: a MOD reaches a synth's macro only every 512 samples
(`kModMacroTicks`), and a 10 ms glide on a staircase still leaves a ripple at 94 Hz. The module's own every-32 read
is 10 to 20 dB under that.

**After fix 4** (2026-12-03; `analyze.py zipper` as it is now: CLAIRAUDIENT's sweeps start and end on the 512 grid,
INVOLUTION's smooth sweep is the module's own sums given every sample):

| Port, knob | Sweep | Steps | Added |
| --- | --- | --- | --- |
| INVOLUTION CUTOFF | 0.3 to 0.9 in 0.1 s / 0.5 s | a MOD's value every 64, in a straight line over it | **-52.8** / -51.6 |
| INVOLUTION FORM | 0 to 1 | the same | -64.5 / -69.4 |
| INVOLUTION RES | 0 to 75% | the same | -70.5 / -61.8 |
| CLAIRAUDIENT SHAPE | 0.1 to 0.9 in 0.1 s / 0.5 s | 4X, a macro stepped every 512, glided 10 ms (before fix 4's line) | -27.5 / -39.6 |
| CLAIRAUDIENT SHAPE | | **4X as it ships**: the line, the glide, the knobs read as they move | **none** / none |
| CLAIRAUDIENT SHAPE | | 1X as it ships: the line, the glide, read every 32 (the module's) | -42.5 / -59.0 |
| CLAIRAUDIENT XFADE | 0 to 1 | stepped (before) / 4X now / 1X now | -31.3 / none / -43.6 (0.1 s) |
| CLAIRAUDIENT DEPTH | 0 to 1 | stepped (before) / 4X now / 1X now | -29.3 / none / **-38.7** (0.1 s) |

"None": a straight sweep on the tick's grid is matched exactly by the line, so this measure cannot see what is left.
What is left on a curved sweep (an LFO's) is the line's corners at each tick: on the knob itself (worked out in
`analyze.py`, `knob_ripple`), what of its movement is at 70 Hz and over (the zipper's rate, 94 Hz, and up):

| Sweep | Smooth | Before fix 4 | Fix 4 at 1X | Fix 4 at 2X and up |
| --- | --- | --- | --- | --- |
| Half a cosine (an LFO's), 0.1 s | -65.5 | -27.3 | -43.0 | **-54.9** |
| Half a cosine, 0.5 s | -90.0 | -37.2 | -52.9 | -81.9 |
| Straight, 0.1 s | -49.1 | -27.5 | -43.2 | -54.6 |
| Straight, 0.5 s | -79.7 | -37.2 | -52.9 | -84.6 |

At 1X what is left is the module's every-32 read (kept: 1X is the module's). INVOLUTION's line costs nothing
measurable; CLAIRAUDIENT's only while a macro or knob moves.

![zipper](shapetaker-ports/zipper.png)

### Level, headroom and DC

| | Peak | RMS held | DC |
| --- | --- | --- | --- |
| CLAIRAUDIENT, one key (C3), its ten presets | -11.2 to -12.2 dBFS | **-15.0 to -18.6** | -39 to -75 dBFS |
| CLAIRAUDIENT, four keys | -0.9 to +0.3 dBFS | -8.8 to -11.5 | -30 to -65 dBFS |
| CLAIRAUDIENT, eight keys (C2 to G4) | **+3.9 to +6.3 dBFS** | | 2,455 to 6,163 samples over 1.0 in 2.5 s |
| JX3P, MORPH, ACID, FM6, one key (first three presets) | -8 to -17 dBFS | -18 to -29 | |
| PHYSIC, PHAZED, one key | -13 to -16 dBFS | -38 to -56 | |

- **Fixed (fix 5): its level is 0.13 now (measured below at 0.14, so about 0.6 dB lower), eight keys peak at -1.0 to +1.7 dBFS out of the synth (0.79 at most on
  the master through a track at its usual LEVEL), one key held -20.0 to -23.6 dBFS RMS. DC one key -70 to -101 dBFS.**
  The rest of this block is as measured before the fixes.
- **CLAIRAUDIENT is the loudest synth**: about 4 dB over JX3P and MORPH, the next loudest, key for key. Eight keys
  go 4 to 6 dB over full scale and into the master's soft ceiling (which rounds off from 0.8) unless the track's
  LEVEL comes down. The level (a key at 0.25 of full scale) is already the owner's open call (section 6, call 4):
  0.15 would sit it with JX3P.
- **It carries DC** (a steady offset), -45 dBFS a key at its usual and up to -36 dBFS with VINTAGE up (four keys
  together: -30 dBFS). The source: VINTAGE's bus colour runs after the module's DC blocker and bends the lopsided
  sigmoid wave, which makes a new offset. The module does the same (-0.0048 against the port's -0.0046 at VINTAGE
  50). Heard only as a soft thump where the envelope starts and stops, and as a little less headroom.
- **No clipping inside either port**: CLAIRAUDIENT's sums end in tanh stages, INVOLUTION's in its soft limiter
  (+-12 V, the effect's +-2.4).

### Cost of CLEAN

Before the fixes; after them, "Fixed: before and after" (about 17% more a key from 2X up, 1X the same).
`shapetaker_test --measure`, best of five, on this desk under load (5 to 6 on 4 cores, so on the high side):

| CLEAN | 8 keys, desk | A key, desk | A key, handheld (estimate, 13 to 20x) | 8 keys, phone (estimate, about the desk) |
| --- | --- | --- | --- | --- |
| 1X | 8.1% of a core | 1.0% | 13 to 20% of a core | about 8% |
| 2X | 12.4 to 12.7% | 1.6% | 20 to 32% | about 13% |
| 4X (its usual) | 20.8 to 21.9% | 2.6 to 2.7% | 34 to 55% | about 21% |
| 8X | 37.0 to 40.9% | 4.6 to 5.1% | 60 to 100% | about 40% |
| INVOLUTION, one | 3.7 to 4.2% | | 34 to 68% (effects run 9 to 16x) | about 4% |

The handheld and phone figures are estimates from the desk, not measured. The phone's SPEED TEST is the real
figure. On the handheld even one key at 4X is a third of a core or more: phone only, as planned.

### The problems, ranked by how likely they are to be heard

1. **CLAIRAUDIENT's output tanh undoes the PolyBLEP** (faults 1 and 2), in every setting, every note. -51 dB at
   its usual 4X (-45 on C8), -37 at 1X (-25 on the top keys). Heard as a faint haze on high notes at 4X; plain at 1X.
2. **CLAIRAUDIENT's sync events on the sample grid** (fault 3): REVERSE -15 to -25 dB, CROSS -28 to -47, at any
   CLEAN. Heard whenever these are chosen: a rough, beating edge beyond the sync sound itself (the same sums at 128X
   are 30 to 40 dB cleaner).
3. **VINTAGE's bus colour at the plain rate** (fault 4): caps every setting at -51 dB (VINTAGE 50, its usual) or
   -41 dB (VINTAGE 100) however high CLEAN goes, and adds DC (-45 to -30 dBFS).
4. **Zipper on a fast MOD**: CLAIRAUDIENT -28 to -33 dB (the engine's 512-sample macro tick), INVOLUTION CUTOFF
   -32 dB (the 64-sample tick). Heard only on fast sweeps, as grain.
5. **CLAIRAUDIENT's level**: 4 dB hotter than any other synth; eight keys reach +6 dBFS and lean on the master's
   soft ceiling.

### What to do about each

**All five done (2026-12-03): "Fixed: before and after" above.** As planned, but for three things: fix 3's DC
blocker is at 2 Hz (at 10 Hz, the module's own corner, it moved 1X's lowest bands by up to 0.7 dB); fix 4 also
lines INVOLUTION's FORM and CHAOS, not only CUTOFF and RES; fix 5 is 0.14, not 0.15 (0.15 reaches the ceiling).

"2X and up" keeps 1X the module to the bit (the plan agreed with the owner); "everywhere" changes 1X too.

| # | Fix | Expected gain | Cost | Where |
| --- | --- | --- | --- | --- |
| 1 | **The PolyBLEP after the tanh**, the jump measured where it comes out of the tanh and on the sigmoid as the formant shaped it (the trial; PWM's edges and SWAP fade the same way) | +15 dB at 2X, +20 at 4X, +23 at 8X (as it comes); the saw +35 at 4X. 1X +5 | none measured: two or three tanh on the two samples round each jump | **2X and up** |
| 2a | **CROSS: a PolyBLEP at Z's reset**, at the moment V's cycle ended (the fraction of a sample is known: V's phase over its step) | estimate: 15 to 25 dB at 2X and up (the reference is 25 to 30 dB cleaner than 8X) | small: a jump worked out once a cycle | 2X and up |
| 2b | **REVERSE and MUTUAL: the flip at the moment it is due**, not the next sample, with a BLAMP (the PolyBLEP's partner for a sudden change of slope) at the turn | estimate: most of the 30 to 40 dB between the port and its reference | small; a sample of lateness in the output to place the correction | 2X and up (a judgement for the ear: the beating may be part of what the owner likes) |
| 3 | **VINTAGE's bus colour at twice the rate** (a halfband up and down round it, `fx/halfband.hpp`, as SATURATE does) or with ADAA (the clip averaged between samples, as FUZZ does, engine.md); a DC blocker after it | up to the "no bus colour" line: +14 dB at VINTAGE 50, +10 at VINTAGE 100; the DC gone | halfband: 8 multiplies and two tanh a key-sample at the plain rate, about 1 to 2% of a key | 2X and up; the DC blocker everywhere (it changes only the offset) |
| 4 | **A macro glided in a straight line over the 512 samples** to its next value (the instrument's slide, not the module's sums), and the module's knobs read every sample instead of every 32; INVOLUTION's CUTOFF and RES given in a straight line over the 64-sample tick | about 10 dB on CLAIRAUDIENT (down to the module's own every-32 floor, -37 to -43 on a 0.1 s sweep, and under that read every sample); INVOLUTION estimate 10 dB | a few cos, sin and square roots a sample for the whole synth, not a key; nothing for the ramp | the glides everywhere (they are Apotheca's, not the module's); reading every sample 2X and up |
| 5 | **CLAIRAUDIENT's level**: 0.25 to about 0.15 of full scale | eight keys back under the ceiling; level with JX3P | none | everywhere (the owner's call 4) |

Not recommended: **double precision in INVOLUTION** (it gains 78 to 97 dB under the sound: nothing heard, twice
the work on the phone); **ADAA on the output tanh in place of fix 1** (tried in a model: +8 dB at 4X against fix 1's
+20).

### What was not measured, and why

- **Nothing was listened to**; the "heard?" judgements are rules of thumb, not tests.
- **The handheld and the phone**: their costs are estimates from the desk.
- **The trial fixes for sync (2a, 2b) and the bus colour (3)**: not built; their gains are estimates or upper
  bounds ("no bus colour").
- **The module's own Rack SDK**: the module runs on a rebuilt copy of Rack's resamplers (`rack_dsp.hpp`, kept out
  of the repository), not the SDK's files. The plan's "How faithful" table was made the same way.
- **PWM with the trial fix, SWAP fade, NOISE**: not covered by the trial (PWM and SWAP) or not measured (NOISE is
  noise on purpose).
- **INVOLUTION with COUPLING, SPREAD and the other routings**: the effect fixes them at the module's usual values,
  so only those were measured.

Tools (`tools/port_quality/`, desk only, not ctests): `render.cpp` renders one case as raw floats; `build.sh` builds
it (and the module beside it, given the Shapetaker checkout and a Rack-helpers header); `gen_double.sh` makes the
double copy of INVOLUTION; `analyze.py` runs every case and prints these tables and the plots;
`trial_fixes.py` patches a copy of the core with the trial fixes (switched by `PQ_FIX`).

## 8. Built: LEGION (2026-12-03)

The owner's Legion (a chaotic super saw: seven saws a voice that DRIFT and FEEDBACK pull apart and COUPLING and
LOCK pull together) as an instrument, PHONE ONLY until 2026-12-14, **on the handheld since** (below, "On the
handheld"). **Nobody has heard it**, on the desk, the phone or the handheld.
Torsion, the other port asked for the same day, was built the day after (section 9).

### What it is in Apotheca

- **The voice is the module's own code, word for word**: `src/legion/supersaw.hpp` and `swarm.hpp` are Rack-free
  (their own clamp), so `engine/src/shapetaker/legion_core.hpp` is those two files in Apotheca's namespace, made by a
  script and not edited (a pragma quiets one GCC warning around them). No Rack helper was needed, so `house.hpp` is
  not used for the sums.
- **A key is one module voice** (`legion.cpp`): 8 keys, a ninth steals the oldest let-go key, then the oldest, with a
  5 ms fade (a key struck that very moment, with nothing out yet, is taken at once). The shared envelope and a level
  are the port's (the module has neither: a VCA does it in Rack).
- **The dice go through `takeSeed`**: each strike's seed (`noteSeed`, from the engine's `takeSeed(strikeSeed)`) rolls
  the seven saws' places and the drift's walk. A key played by hand rolls from its count since `allNotesOff`
  (MORPH's way), so two takes of a bounce differ and take 0 is the live song.
- **Knobs**: every continuous setting slides over about 10 ms, a sample at a time; a macro's new value comes in a
  straight line over the engine's 512-sample tick (CLAIRAUDIENT's fix 4, from the start). The same however the
  block is cut (tested on every preset at 1X, and preset 0 at every OVERSAMPLE).
- **Sleep**: no key, no work, exact zeros (at 2X and up the half-bands ring 64 samples first).
- **A DC blocker on each key** (owner, 2026-12-04): the one place LEGION's 1X is not the module's. Below, "The DC
  blocker".

**Pages** (seventeen settings, every one once):

| Page | Settings | Whose |
| --- | --- | --- |
| SAWS | OCTAVE (-2..2), TUNE (cents), DETUNE (reads half the outer saws' spread in cents, as the module's tooltip: 28 at its usual 62%), MIX (the side saws against the centre, dB: -2.4 at 55%), WIDTH, HIGHPASS (on / off, the module's menu item), OVERSAMPLE (1X to 8X) | the module's, but OCTAVE and TUNE (its FREQ knob, here the key is the pitch) and OVERSAMPLE |
| SWARM | DRIFT (reads the module's cents), COUPLING (-100..100%), FEEDBACK, LOCK (the module's gate, held), START | the module's; START is its SCATTER jack and menu as what a strike does: FREE (nothing), SCATTER (a key struck again scrambles its saws, the module's crossfade), ALIGN (every strike starts the seven at zero, the module's aligned scatter: hard sync) |
| AMP | ATTACK, DECAY, SUSTAIN, RELEASE, LEVEL | the port's |

**Macros** (each takes a MOD, none a choice): DETUNE, MIX, DRIFT, COUPLING, FEEDBACK (the module's five CV jacks),
WIDTH, ATTACK, RELEASE. No roll: Y on MAIN does nothing (the saws' own dice are the strike's).

**Presets**: ten in the engine's table, the first the module as it comes (As It Comes, Plain Super Saw, Wide Pad,
Bees, Gathering, Pushed Apart, One Saw (LOCK), Growl, Torn Lead, Hard Stab). Hard Stab carries LEVEL -4: ALIGN starts
eight keys' 56 saws in step and peaked 0.82 through the engine without it. `app/presets/legion.inc` adds none.

**The level**: `kOutputGain` 0.025 (the module's volts to Apotheca's 1.0). Eight keys at velocity 1, struck together,
every preset, two chords: loudest 0.62 through the engine (under the master's 0.8 bend; `testLegionLevel`). One key
held at C3 is about -24 dBFS RMS (peaks about -10).

### How faithful (tools/shapetaker_compare/legion.sh, 2026-12-03)

`legion.sh SHAPETAKER` builds the owner's own `src/legion/` headers beside Apotheca's engine and runs 12 settings
(as it comes at C4, A5 and C2 without the highpass; DETUNE 100 MIX 90; DRIFT 70; COUPLING +60 and -80; LOCK with
DRIFT 40; FEEDBACK 60 and 100; everything at once; FEEDBACK 100 at C2 with no highpass, the DC, added 2026-12-04),
each held 1 s from one seed. The 2X to 8X rows are from 2026-12-03, before the blocker; rerun on 2026-12-04 with it
they are in the same range (0.01 to 0.24 dB), and the new twelfth is chaos there (3.0 to 3.1 dB).

| What | Result |
| --- | --- |
| The port's core against the module's voice | **EQUAL to the bit**, all 11 (apart -359 to -363 dB) |
| **1X**, the instrument (envelope at its top) against the module's voice **through the port's DC blocker** x the same envelope x the gain | **EQUAL to the bit**, all 12 (-326 to -329 dB) |
| 1X against the bare module (what the blocker changes) | bands below 16 kHz within **0.02 dB**, 11 of 12; the twelfth (FEEDBACK 100, no highpass) is told, not judged ("DC out"): its 25 and 31 Hz bands, 46 to 54 dB down, are the module's DC leaking through the window, and the blocker takes them down 3.3 and 0.2 dB; 0.01 dB from 40 Hz up |
| 2X, 4X, 8X: third-octave bands below 16 kHz | within **0.01 to 0.24 dB** of the module's (16 to 20 kHz: within 0.09) |
| 2X, 4X, 8X: FEEDBACK 100 with COUPLING +30 | 2.65, 4.12, 4.86 dB: **chaos**, not a fault (a hair's difference in the first sample grows; it is not judged) |

At 2X and up the waveform is not the module's sample for sample (the half-bands' phase, and the saws' edges
smoothed at a higher rate): "apart" is -11 to +3 dB there. What is held is the tone, band by band.

**The top octave** (`Top` in `legion.cpp`): the module smooths each saw's edge with a two-sample PolyBLEP at the plain
rate, which also takes the top down (against the same saws at 16X: -0.8 dB at 8 kHz, -1.8 at 12k, -3.1 at 16k, -4.5 at
19k). Worked at 2X and up the edges are smoothed higher, so before `Top` the port was brighter than the module: 2X
+0.39 dB at 12 kHz and +0.63 at 16k against 1X, 4X and 8X about +1.8 and +3.1. `Top` is a 9-tap linear-phase filter
a setting, fitted by least squares to that difference (twelfth-octave averages of single saws' harmonics, C3 to G6):
the bands above are with it. `testLegionOversample` holds every harmonic of a C6 saw below 16 kHz within 0.5 dB of
1X's (it measures 0.14).

### Quality (tools/port_quality/legion.py, 2026-12-03)

**Aliasing**, alias to signal, A-weighted, power mean over C4 to C7 (dB). The reference is the module's voice at 16
times the rate brought down by a long filter. What counts as the note: every harmonic of each of the seven saws.

| Setting | 1X (the module) | 2X | 4X | 8X | Reference | Worst at 1X |
| --- | --- | --- | --- | --- | --- | --- |
| nearly one saw (DETUNE 0, MIX 0: the sides 27 dB down, 0.6 cents) | -42.8 | -66.4 | -84.9 | -92.4 | -116.5 | -40.6 |
| as it comes (DETUNE 62, MIX 55) | -43.4 | -54.4 | -54.0 | -53.6 | -50.4 | -40.5 |
| DETUNE 100, MIX 90 | -43.4 | -54.6 | -54.7 | -55.4 | -52.6 | -40.1 |
| as it comes, HIGHPASS off | -45.5 | -68.7 | -87.2 | -94.7 | -96.2 | -42.7 |

**The -54 floor with HIGHPASS on is not aliasing**: the reference at 16X has it too (-50 to -53). The module's own
note on `softLimit` says why: the highpass makes the detuned saws' peaks taller (16 V against 2.3 V RMS), and the
bend above 10 V (0.03 to 0.06% of samples) makes intermodulation between the seven saws, which lands between their
harmonics. It is the module's sound at any rate; with HIGHPASS off nothing reaches the bend and the floor goes.
`testLegionOversample` holds a C6 saw at 1X -35.9, 2X -59.9, 4X -78.9, 8X -85.3 dB (flat, not A-weighted).

**DC** at the output, one key C2 to C5, the most (dBFS): -76 to -96 everywhere but **FEEDBACK 100 with HIGHPASS off:
-31** (the module's own: the port was the module to the bit at 1X; why the feedback leaves DC was not traced). The
same at every OVERSAMPLE. **Fixed on 2026-12-04, the owner's call**: below, "The DC blocker". (The table above is
from before it.)

### The DC blocker (owner, 2026-12-04)

The owner asked for the DC at FEEDBACK 100 to go, though the VCV module keeps it: **a deliberate departure from
the module**, the only one at 1X.

- **What**: the module's own kind of blocker (Shapetaker's `processDCBlock`, a one-pole highpass:
  `y = x - x1 + c*y1`), at **2 Hz** (`kDcBlockHz` in `legion_rule.hpp`, `c = 1 - 2*pi*2/rate`): CLAIRAUDIENT's,
  where it is also the one 1X departure (section 7, fix 3), and its cutoff.
- **Where**: on each key's saws, both sides, **before the key's envelope**, at the working rate (48 kHz x
  OVERSAMPLE), its coefficient that rate's (`dcCoeff`, one for each OVERSAMPLE, worked out in `prepare`). Not
  after the half-bands, as asked first: they work on the keys' mix, and a blocker there would sit after the
  envelopes, so a key let go quickly would leave the blocker's undershoot behind it (the -31 dBFS offset turned
  over, falling over 80 ms: a thump). Per key and before the envelope, the envelope shapes a wave with no offset
  in it. Per key is also CLAIRAUDIENT's way (per voice). The cost is two one-poles a key a working sample: nothing
  beside the seven saws.
- **Its state**: emptied with the saws when a voice takes a free slot (`start()`), which is every way a key leaves
  and comes back (its release over, a steal's fade over, a key taken at once); nothing reads a free slot's
  blocker in between. A key struck again on its own slot keeps it, as it keeps its saws. Plain members of the key:
  nothing allocated. The same however the block is cut (`testLegionBlocks`, every preset and every OVERSAMPLE).
- **DC, FEEDBACK 100, HIGHPASS off**, one key at C2, C3, C4, C5, the mean, the most (dBFS; a desk program over
  `Legion::render`, seed 7; the -31 above is `tools/port_quality/legion.py`'s, its own seeds, not rerun):

  | | 1X | 2X | 4X | 8X |
  | --- | --- | --- | --- | --- |
  | before (seconds 1 to 3) | -33.5 | -33.2 | -33.1 | -33.0 |
  | after (seconds 1 to 3) | -60.7 | -60.9 | -61.0 | -61.0 |
  | after (seconds 1 to 11) | -73.0 | | | -72.7 |

  What is left after is not DC: it falls as the window grows (-73 to -98 over 10 s, by note), so it is the window
  cutting the wave. With HIGHPASS on: -81 before, -83 after.
- **The low end**: the blocker alone, a sine, every OVERSAMPLE: **-0.019 dB at 30 Hz, -0.007 dB at 50 Hz** (-0.04 at
  20 Hz, -0.17 at 10 Hz). Through the instrument, one saw's fundamental against the module's voice unblocked, at 1X:
  -0.017 dB at 30.9 Hz, -0.006 at 49 Hz (2X to 8X within 0.025 dB, which is the oversampling's own, not the
  blocker's). Not audible as thinning; **not heard by anyone**.
- **Settling**: the blocker's time constant is 80 ms; a key struck at FEEDBACK 100 with HIGHPASS off starts with
  its offset and loses it over about a quarter of a second, as the module's highpass does its own.
- **Tests** (`shapetaker_test`): `testLegionDcBlocked` (the mean under -50 dBFS at every OVERSAMPLE, seconds 1 to 3
  and 0.3 to 1.3; the fundamental at 30.9 and 49 Hz within 0.05 dB of the bare module), `testLegionFreshSlot` (a key
  on a slot that had gone quiet is the same to the bit as on a fresh synth, the blocker full of the old key's offset),
  `testLegion1XIsTheCore` (now the core through the same blocker, a fifth setup at FEEDBACK 100 with no highpass).
  **`testLegionSum` remade**: 0xc7e6b468892f6e7f to 0x25329c619c385906 (preset 4, Gathering, three keys, then
  FEEDBACK 0.8: the blocker's change to every key's sound, the low end's phase below 10 Hz and any offset).
  `testLegionFreshSlot` also holds that a key struck again on its own slot keeps its blocker.
- **Mutation testing** (12 mutants, all killed): the blocker off; on the left side only; the cutoff at 10 Hz (the
  module's own blocker's) and at 0.5 Hz; the coefficient 0.995 (CLAIRAUDIENT's start value), the output rate's at
  every OVERSAMPLE, an octave off, and 1; the state not emptied on a fresh slot, only its outs emptied, only its ins;
  the blocker emptied on every strike (killed by the struck-again check, added for it: it lived at first).
- **Not done**: not heard by anyone; not run on the phone. `tools/port_quality/legion.py dc` was not rerun (the
  numbers above are from a desk program over `Legion::render`).

**Zipper**: a macro swept by a MOD (a value every 512 samples), the knob as the saws see it, its ripple above 70 Hz:
DETUNE -58.4 / -75.9 dB (a 0.1 s / 0.5 s sweep), MIX -59.3 / -80.3, COUPLING -59.1 / -82.0. The line and the glide
leave no step. What the steps add to the SOUND could not be measured: the seven saws' beating hangs on the knob's
exact path, so any two sweeps not the same to the sample differ by -9 to -22 dB in their spectra, steps or none
(tried against the module's voice and against a value every sample).

**Level**, one key at C3 by preset: peaks -10.1 to -13.6 dBFS, RMS held -23.8 to -27.3 (Hard Stab: -22.4 peak, no
sustain).

### Cost (this desk, 2026-12-03, under other agents' load: the figures move by half between runs)

`shapetaker_test --measure`, eight keys, a second of 64-frame blocks, the best of five:

| OVERSAMPLE | Eight keys | A key |
| --- | --- | --- |
| 1X | 2.2 to 2.9% of a desk core | **0.28 to 0.36%** |
| 2X (as it comes) | 4.5 to 6.9% | **0.56 to 0.86%** |
| 4X | 9.1 to 13.3% | **1.1 to 1.7%** |
| 8X | 17.7 to 26.4% | **2.2 to 3.3%** |

About a quarter of CLAIRAUDIENT's at each setting (measured beside it in the same runs: 1.1, 1.9, 3.2, 5.7% a key).
MEDIUM on the phone, as guessed.

### Mutation testing (26 mutants of `legion.cpp`)

12 killed at once. Nine lived and were killed by new checks: ALIGN on a fresh slot (`testLegionSeeds`: two rolls,
aligned, are the same), TUNE not gliding (`testLegionKnobsSlide`), the half-bands' tail cut short
(`testLegionSilence`), a seed used for two strikes and `allNotesOff` not starting the count again
(`testLegionSeeds`), LEVEL's dB read as tenths (`testLegionLevelSetting`), a key struck that moment stolen with a fade
and a stolen key not faded (`testLegionStealFade`), GLIDE the wrong way (`testLegionGlide`). Five live:

- **Equivalent**: the half-bands not settled every 256 samples (the same sound; only time on tiny numbers), the
  scatter flag read on every sub-sample (it is cleared on the first), a fresh slot keeping the pitch cache (it is
  keyed by its own pitch), `noteOff` on a key already let go (release again from where it is: the same).
- **Lives, not equivalent**: OVERSAMPLE changed while a key sounds without clearing the half-bands. Either way the
  change is a short blip (old memory, or a filter starting from zero); not judged which is better.

### LEGION in the app

`TrackKind::Legion` appended, its row last in instruments.cpp with `phoneOnly` (word `legion`, presets
`NAME.legion`, LEGN in a narrow column; since 2026-12-14 not phone only, its row after WEAVE). SONG's + TRACK list
then: nine on the desk and the handheld, **eleven** where `offerPhoneOnly()`; eleven rows close to 30 pixels changing a track (34 adding), so both lines are in the small lettering and, changing, the boxes share their edges (`SongScreen::rowH`) and the two lines close up by what the box needs (`song_screen.cpp`). Tight but read in the stills, XL too.
Icons for the new words (HIGHPASS the high pass, DRIFT the wobble, COUPLING two waves, LOCK the gate). Stills
`legion`, `legion-1` to `-3`, `legion-long`. `app_test` (with `--clairaudient`): the offer, the sound against a fresh
LEGION, the pages, every reading, no roll, undo, a player's preset, the built-in data, the song file, and the hints
at every stop.

### On the handheld (2026-12-14)

The owner: "I wanted that for the handheld! Not the iPhone version" (the iPhone paused the same day), and "You can
strip Legion down to fit on the handheld if necessary". It was: at eight keys and its usual 2X it cost 4.4% of a desk
core (57 to 88% of a handheld core at x13 to x20), and 8X 17%. The voice's time is spread over the seven saws' sums
(callgrind: no one slow line to mend), so it was cut by how much it does, not by changing the module's sums:

| What | Before | Now |
| --- | --- | --- |
| Keys | 8 | **6** (a seventh steals, as before) |
| OVERSAMPLE | 1X, 2X, 4X, 8X; 2X as it comes | **1X or 2X; 1X as it comes** (the module's own rate: 1X is the module, but for the DC blocker). 4X and 8X are gone (their taps and half-bands), a song asking for them gets 2X |
| One key's loudness | | the same (`kOutputGain` kept); every key struck together is quieter |

Cost (`bench`'s new rows, SPEED TEST has them too; a quiet desk): **six keys 1.68% of a desk core at 1X, 3.31% at
2X**, asleep 0.03% (WEAVE's heaviest model, FM, is 3.2%). The handheld at x13 to x20: about 22 to 34% / 43 to 66% of
one core, **a guess: not run on the handheld**. Its row moved after WEAVE in instruments.cpp (the phone-only ones
stay last), so SONG's + TRACK list is eleven on the handheld. The manual has a LEGION section. Its
checksum, `testLegionSum`, was remade (the usual OVERSAMPLE is 1X now: on purpose). Every other LEGION test holds; the 1X
results above (EQUAL to the bit against the module through the blocker) are unchanged. The tools
(`tools/shapetaker_compare/legion.sh`, `tools/port_quality/legion.py`) still ask for 4X and 8X, which are 2X now.

### What is not done

- **Torsion**: built on 2026-12-04 (section 9).
- **Nothing heard**; nothing run on the phone or the handheld (on the handheld since 2026-12-14: SPEED TEST's LEGION
  rows are the first figure to take there).
- The synchroscope (the module's screen) is not drawn: MAIN shows the usual page.
- `app/bench_run.cpp` times it since it came to the handheld (LEGION, 6 keys, 1X / 2X / asleep).

## 9. Built: TORSION (2026-12-04)

The owner's Torsion (a dual phase-distortion voice: two lines bent by one of five warp shapes, a six-stage contour
that is both loudness and brightness, a sub, feedback, chorus and vintage) as an instrument, PHONE ONLY. **Nobody has
heard it**, on the desk, the phone or the handheld.

### What it is in Apotheca

- **The voice is the module's own sums** (`engine/src/shapetaker/torsion_core.hpp`): `src/torsion/dsp.hpp` (Rack-free:
  phases, sync, the stereo drive, the release test) and the module's free functions and per-channel `process()` body
  from `src/torsion.cpp` (warp segments, break points, the resonant partial, the contour, sub ducking, feedback and
  its DC blocker, the interactions, the chorus's Hermite delay lines, vintage drift, hiss and the 9 kHz clock bleed),
  with the house's helpers for Rack's (`house.hpp`: clamp, crossfade, 2^x, the half-band `Downsampler` for Rack's
  `Decimator`). eucMod and rescale are one line each. **No Rack code.** What it leaves out: the module's widgets and
  lights, its CV attenuverters, the trigger-only and free-running contour modes (the GATE is always patched here).
- **A key is one module channel** (`torsion.cpp`): 8 keys, a ninth steals the oldest let-go key, then the oldest,
  with a 5 ms fade, and starts on a fresh channel (its chorus emptied, as the module does a dropped channel). A key
  struck again on its own slot restarts the contour (the module's STAGE TRIG with GATE high). The key's GATE is
  max(1 V, 10 V x velocity): the module's VELOCITY menu item reads its tenth.
- **The contour is the amp**: the module has no other envelope, and neither has the port. A key let go walks its
  release; once silent it runs on 50 ms (`kTailSeconds`: the DC blocker and the chorus) and its slot is let go.
- **The dice go through `takeSeed`**: each strike's seed rolls the fresh channel's phases (PHASE FREE: the module's
  phases run on from wherever they were, so here they start where the seed says) and its vintage drift. A key
  played by hand rolls from its count since `allNotesOff`. The hiss is a fixed table (seed 0x7051), and a key struck
  into silence starts it and the clock bleed from their tops, so a fresh slot sounds the same whatever played before.
- **Knobs**: every continuous setting slides over about 10 ms; choices and LEVEL jump; a macro's new value comes in a
  straight line over the 512-sample tick. The same however the block is cut (every preset).
- **Sleep**: no key, no work, exact zeros.

**Pages** (37 settings, every one once):

| Page | Settings | Whose |
| --- | --- | --- |
| OSC | OCTAVE (-2..2, the module's COARSE), TUNE (cents), RATIO (1:2..3:1), DETUNE (0..20 cents, line B's), SHAPE A, SHAPE B (SINE, RESONANT, DOUBLE, SAW PULSE, PULSE), SYNC (OFF, A > B, B > A), SUB (0..200%) | the module's, but TUNE |
| WARP | TORSION, SYMMETRY, FEEDBACK, FB SOURCE (CLEAN, CLASSIC), INTERACTION (INDEPENDENT, CROSS MOD, B FOLLOWS A, RING MOD), RELATION (the menu's DCW relationship: PARALLEL, OPPOSED, A ONLY, B ONLY), KEY FOLLOW, VELOCITY | the module's knobs and menu items |
| CONTOUR | STAGE 1 to 6 (levels), SUSTAIN, END (stages 1..6) | the module's |
| RATES | TIME (0.25X..4X, the module's STAGE TIME SCALE), RATE 1 to 6 (0.12X..8X), LOOP | the module's |
| VOICE | CHORUS, VINTAGE (on as it comes), PHASE (FREE, RESET), OVERSAMPLE (1X, 2X, 4X; 4X as it comes), LEVEL | the module's menu, but LEVEL |

**Macros** (none a choice, each takes a MOD): TORSION, FEEDBACK, TIME (the module's three CV jacks, its STAGE RATE CV
turning TIME), then SYMMETRY, SUB, DETUNE, RATE 1 (how fast the contour opens) and STAGE 3 (where it settles as it
comes). No roll.

**Presets**: As It Comes (the module as it comes: BASIC), then **the owner's 25 factory presets from the module**
(`res/presets/`), in its folders: BASS (Wedge, Deep Circle, Growl, Knock, Rubber), BELLS (Bell Tower, Wood, Gamelan,
Tom, Chime Cycle), KEYS (Tine, Glass Bell, Velvet, Positive, Clav), LEADS (Brass, Reed, Breath, Sync Scream, Octave
Cross), PADS (Aurora, Resonant Sky, Halo, Cathedral, Slow Torsion). Made from the `.vcvm` files by a script; TIME and
the RATEs are rounded to the dial's 1% steps (within 1%). `app/presets/torsion.inc` adds none.

**The level**: `kOutputGain` 0.025 (the module's volts to Apotheca's 1.0). Eight keys at velocity 1, struck together,
every preset, two chords: loudest 0.693 through the engine, in Tom (0.03 was 0.832: over the master's 0.8 bend).

**Why both, TORSION and PHAZED** (both phase distortion): PHAZED is a whole classic CZ voice (eight-step envelopes
for pitch, brightness and loudness apart, the CZ's waveform pairs and its own presets). TORSION is the owner's
module: one six-stage contour for brightness and loudness together (rates and levels per stage, LOOP), five warp
shapes with SYMMETRY, a sub with ducking, feedback, cross and ring modulation, a chorus and vintage, and the owner's
25 presets. They overlap in kind, not in sound or in how they are played; and TORSION is phone only.

### How faithful (tools/shapetaker_compare/torsion.sh, 2026-12-04)

`torsion.sh SHAPETAKER RACK_DSP_HEADER` copies the module struct out of the owner's `src/torsion.cpp` (everything
before the widgets) with its `torsion/dsp.hpp`, compiles it headless against the fakes, and plays 16 settings (one at velocity 0.4,
the GATE at 4 V) at 1X, 2X and 4X and every preset at its own OVERSAMPLE beside the port, held 1 s and let go 0.5 s, PHASE RESET (so both
start at zero). Third-octave bands below 16 kHz are judged within 0.5 dB.

| What | Result |
| --- | --- |
| **1X**, 15 settings without vintage | apart **-80 to -155 dB** (the house's 2^x against Rack's; the two settings with sync or LOOP move most), bands within 0.01 dB |
| 2X and 4X, the same | bands below 16 kHz within **0.01 to 0.46 dB** (16 to 20 kHz: within 0.89) |
| Every preset, at its own OVERSAMPLE | within; those with VINTAGE on are told as dice (up to 1.14 dB) and run again with VINTAGE off: within 0.17 dB |
| VINTAGE on | **dice**, not judged: the module's drift and hiss come from Rack's random, the port's from the strike's seed |

`shapetaker_test` holds the rest: **a key is the core's channel to the bit** (`testTorsionIsTheCore`, every preset,
held and let go), so the compare's figures stand for the instrument.

### Calls taken (the plan left them open; the recommended answer each)

1. Eight keys (the module has 16 channels; Apotheca's synths have eight).
2. OVERSAMPLE as it comes 4X, the module's.
3. Velocity is the loudness (as LEGION, CLAIRAUDIENT); the gate is max(1 V, 10 V x velocity), so the module's
   VELOCITY menu item works as in Rack.
4. No envelope of the port's: the module's contour is the amp.
5. TUNE and LEVEL added; the TORSION CV and FEEDBACK CV attenuverters dropped (a macro turns the knob).
6. The trigger-only and free-running contour modes not ported (a key always has a gate).
7. PHASE FREE starts a fresh slot where the seed says. The hiss sounds only while a key does (no key, no work).
8. After the contour is silent a key runs on 50 ms, then its slot is let go.
9. The owner's 25 presets, not new ones.
10. Macros TORSION, FEEDBACK, TIME, SYMMETRY, SUB, DETUNE, RATE 1, STAGE 3.
11. Twelve instruments on the phone: changing a track, the list is wider and one line a row (below).

### Faults found by the tests, fixed

- A slide high in a long range (SUB 160) **hung a thousandth short and slid for good**: the slide's last steps were
  under the float's grain there. It lands now where a step stops moving it. (LEGION's and CLAIRAUDIENT's slides have
  the same line; their ranges stop at 100 or less, where it is not reached. Not changed.)
- A slot fading out for a key still held could be stolen again by the next key, losing it. (LEGION's `freeKey` is the
  same; not changed there.)
- The hiss ran on through the fade after `allNotesOff`, so a key after it was not a fresh synth's.

### Cost (this desk, 2026-12-04, under other agents' load)

`shapetaker_test --measure`, eight keys (SUSTAIN on stage 1, TORSION 60), a second of 64-frame blocks, best of five:

| OVERSAMPLE | Eight keys | A key |
| --- | --- | --- |
| 1X | 8.2 to 8.4% of a desk core | **1.0%** |
| 2X | 13.2 to 13.6% | **1.7%** |
| 4X (as it comes) | 22.4 to 23.5% | **2.8 to 2.9%** |

Between LEGION (0.4, 0.8, 1.7% a key in the same runs) and CLAIRAUDIENT (1.3, 2.2 to 2.6, 3.8 to 4.8%). MEDIUM on
the phone, as guessed.

### Mutation testing

Mutants are the deliberate faults put into the code one at a time; one the tests do not notice is a gap. **52 tried:
50 killed, 2 live**, one harmless and one about 100 dB down.

- **The instrument** (`engine/src/torsion.cpp`, `torsion_rule.hpp`; 42 mutants against the 19 `testTorsion*` tests):
  41 killed. A first pass left five more alive. `testTorsionIsTheCore` now plays velocity 0.6, VELOCITY on, PHASE
  RESET and a retrigger, which killed four. `testTorsionStealFade` now runs with CHORUS on too ("nothing of the
  stolen key is left": a stolen 47 and a stolen 48 sound the same after the fade, to the bit), which killed the fifth.
  - **Lives, harmless**: the 256-sample `settle` taken out. It only sets the decimators' tiniest numbers to zero, for
    speed. A key is let go 50 ms after it goes quiet anyway.
- **The core** (`torsion_core.hpp`; 10 mutants, the tests and then the compare against the module): 9 killed.
  - The tests alone miss three: the SAW PULSE curve, OPPOSED read as PARALLEL, and the velocity floor. The checksum's
    preset (Aurora) uses none of them, and `testTorsionIsTheCore` compares the port with its own core, so a fault in
    the core is in both. **The compare catches the first two. The velocity floor lived until the compare gained its
    velocity-0.4 case**; it is 3.4 dB off there now. So the compare is what holds the core to the module, and it
    needs the owner's checkout.
  - **Lives**: each channel's hiss reading its own place in the table (`ch * 977`). Without it, two keys' hiss is
    the same noise. That hiss is 0.00055 V, about 100 dB down, VINTAGE only. It can't be judged against the module,
    whose hiss is Rack's random.

### TORSION in the app

`TrackKind::Torsion` appended, its row last in instruments.cpp with `phoneOnly` (word `torsion`, presets
`NAME.torsion`, TORS in a narrow column). Icons for TORSION (shapes), INTERACTION and RELATION (two waves), STAGE (the
envelope), LOOP (loop), PHASE (place). Stills `torsion`, `torsion-1` to `-5`, `torsion-long`.

**Twelve rows on the phone**: adding a track, 31 apart with two lines (fits, as eleven). Changing one, 27, too short
for two lines at LARGE (25 needed in 22): there the list is 600 wide and each row is one line, the name and then what
it is (`SongScreen::listOneLine`). Seen in the stills, XL too. The handheld still shows nine, unchanged.

`app_test` (with `--clairaudient`): the offer and its order, the sound against a fresh TORSION, the five pages, every
reading, no roll, undo, a player's preset, the built-in data, the song file, and the hints at every stop.
`textsize_test` draws every page at every size.

### What is not done

- **Nothing heard**; nothing run on the phone or the handheld (phone only: the handheld never offers it).
- The module's panel (its contour display, the lit stages) is not drawn: MAIN shows the usual page.
- `tools/port_quality/` has no `torsion.py`: aliasing is measured only by `testTorsionOversample` (SAW PULSE at C6,
  TORSION 100: 1X -12.8, 2X -21.2, 4X -28.7 dB, flat), not against a 16X reference.
- `app/bench_run.cpp` does not time it (phone only).
