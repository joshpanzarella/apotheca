# Where things are, and how to add an instrument or an effect

The app's and the engine's files, and the steps to add an instrument or an effect.
Moved here word for word from CLAUDE.md on 2026-11-24 (it had grown to 3,139 lines); CLAUDE.md is the index.

## Layout

```
engine/   the sound engine: a static library, no SDL. Instruments, effects, the step clock.
app/      the SDL2 app: screens, the Session, files, WiFi page, MIDI.
tests/    one program per area. CHECK macros, no framework.
tools/    bench.cpp (timings), render_demo.cpp
third_party/  easycz (Phazed's engine), msfa (FM-6's core), eurorack (WEAVE's models: built as its own library, `-DTEST`, warnings its own), signalsmith (stretch). Copied in, and OPEN TO CHANGE (see the rule below).
dist/     the built handheld program, kept in git so the owner can fetch it
```

Where things are in the app:

| File | Holds |
| --- | --- |
| `instruments.hpp/.cpp` | **the one table of instruments**: names, song-file word, engine kind, preset ending, list order |
| `synth_spec.cpp` | per synth: presets, settings, macro names |
| `screen.hpp` | the `Screen` base every screen derives from |
| `app.cpp` | `App::screenNow()` picks the screen; SELECT/MENU/shoulder combos live here |
| `session.cpp` | playing, tracks, patterns, mutes, undo, automation, effects, sending the song to the engine |
| `mods.hpp` | a track's two MODs in the app: what one may be aimed at, held, carried by a TYPE change |
| `session_songs.cpp` | songs on disk, revisions, settings files |
| `session_synth.cpp` | sounds, presets, the designer page, USB keyboard |
| `session_samples.cpp` | recordings, fitting to tempo, the WiFi page, updates |
| `lane_edit.hpp/.cpp`, `edit_view.hpp/.cpp` | EDIT: what is done to a recording without writing its file (the sums), and **the one EDIT view**, a drum lane's and the sampler's (S4: `EditView::Target` says what it edits) |
| `name_keys.hpp/.cpp` | **the one set of keys a name is typed with**: a track's, a new folder's, a preset's (`NameKeys`) |

**Adding an instrument**: a `TrackKind` (project.hpp), a row in
`instruments.cpp`, a `SynthKind` and class in the engine, a `SynthSpec` if it
has presets and macros, and its DEVICE screen in `App::screenNow()` and `App::typingAName()`. Then the
places that list the synths by name: `userList`, `builtInPresets`,
`settingCount`, `specFor` (synth_spec.cpp), `macroIsChoice` (mods.hpp, for a
threshold macro), its stills in `main.cpp` and `kViews`, and the tests'
lists (`textsize`, `scope_test`, `save_test`, `modapp_test`). **`scripts/build-handheld.sh` builds
`engine/src/*.cpp` and `engine/src/*/*.cpp`**, so a source in a folder of its own under `engine/src`
is taken, one two folders down is not (until 0.711 it took only `fx/`, and MORPH's
`engine/src/morph/tables.cpp` did not link). WEAVE was the last added (2026-12-14, weave-plan.md: offered on the handheld, its row after MORPH so the phone-only ones stay last; LEGION's row moved after it the same day, when LEGION came to the handheld; its models are `third_party/eurorack`, compiled one file at a time by `scripts/build-handheld.sh` with `-DTEST`, and its licence goes in the port, the card and the phone; a spec may now read a macro beside the patch, `SynthSpec::macroReadingIn`, MODEL's name). TORSION before it (2026-12-04, shapetaker-ports-plan.md "TORSION": phone only, LEGION's pattern; its core `engine/src/shapetaker/torsion_core.hpp` is the module's own sums on the house's helpers). LEGION before it (2026-12-03, shapetaker-ports-plan.md "LEGION": phone only, CLAIRAUDIENT's pattern to the letter). CLAIRAUDIENT before it (2026-12-03, shapetaker-ports-plan.md: phone only, so its row says `phoneOnly` and
SONG's list reads `offeredInstrument()`; its stills add the track themselves). Before it MORPH (2026-11-17, wavetable-plan.md: a
picture of its tables, a roll); ACID's commit is the plainest pattern.

Where effects are, in the engine:

| File | Holds |
| --- | --- |
| `engine/include/apotheca/effects.hpp` | `EffectKind` (the numbers), `EffectInfo` (a row), and everything that reads the table |
| `engine/src/effects.cpp` | **the one table of effects**: each row's number, the list a player picks from, families and types, how a setting is carried to another type |
| `engine/src/fx/NAME.cpp` | one effect: its class, how its settings read, its row |
| `engine/src/fx/unit.hpp` | what the effects share; the steps to add one are at its top |
| `engine/src/fx/glide.hpp` | what the newer effects share: a setting that slides (`Glide`, the one such helper), a delay read between samples, the going-to-sleep rule |
| `engine/src/fx/halfband.hpp` | twice the sample rate and back, for an effect that bends the wave (SATURATE) |
| `engine/src/fx/svf.hpp` | what the newer filters share (COMB, VOWEL, EQ): the state-variable filter, the TICK, `Slide`, `Gentle` |
| `engine/src/fx/mod.hpp` | what MOD's newer types share (FLANGER, ENSEMBLE, PHASER, TREMOLO): CHORUS's RATE scale, a signed amount, a sine from a place in a turn, a delay line read between samples, the 4 s rest rule |
| `engine/src/fx/echo.hpp` | what DELAY's newer types share (DUB, REVERSE, STUTTER): TAPE's eight TIMEs, a crossfade's curve, the 4 s rest |
| `engine/src/fx/fdn.hpp` | REVERB's 16-line engine (2026-12-01): sixteen lines mixed 16 x 16, a voice (`FdnVoice`) per type. ROOM and HALL (gap, smearing, early echoes); BLOOM (its 64-tap swell in place of the gap and early echoes) and SHIMMER (an octave shifter on four of the lines), whose settings glide a tick at a time. `fx/tank.hpp`, the 8-line tank BLOOM and SHIMMER were built on, is gone |
| `engine/src/fx/bend.hpp` | what the newer DRIVE types share (FOLD, FUZZ): a side bent at twice the rate (`BendSide`, FUZZ's, by the curve's average from one point to the next: its `Curve` gives the area; FOLD at four, `BendSide4`) a sample at a time (so the TICK holds), back on centre, the plain sound made as late; `bendLevel` |
| `engine/src/fx/top.hpp` | `TopTurn`: a top that sees ahead, its need held, let go and smoothed along an S (two boxes); LIMITER's and MASTER's limiter |
| `engine/src/fx/most.hpp` | `SlidingMost`: the most of the last N, in a fixed array (LIMITER's hold, SNAP's 14 ms window) |
| `engine/include/apotheca/denormals.hpp` | flush-to-zero |
| `engine/src/shapetaker/` | **the owner's Shapetaker modules' DSP, ported** (docs/plans/shapetaker-ports-plan.md): the house's helpers in place of VCV Rack's (`house.hpp`: half-band resamplers and the modules' top octave, 2^x, clamp; **nothing of Rack's is in Apotheca**, the plan's section 1), Shapetaker's oscillator helpers, INVOLUTION's filter and attractor (copied word for word but for names and helpers), each module's `process()` for a voice (`clairaudient_core.hpp`, `involution_core.hpp`), Legion's own Rack-free voice word for word (`legion_core.hpp`: its `supersaw.hpp` and `swarm.hpp`; `tools/shapetaker_compare/legion.sh SHAPETAKER`, EQUAL to the bit), and Torsion's voice (`torsion_core.hpp`: its `torsion/dsp.hpp` and the module's per-channel `process()`, the house's half-bands and 2^x for Rack's; `tools/shapetaker_compare/torsion.sh SHAPETAKER RACK_DSP_HEADER`, 1X -80 to -156 dB apart, 2X and 4X within 0.5 dB a band below 16 kHz). Measured against the modules by `tools/shapetaker_compare/run.sh SHAPETAKER RACK_DSP_HEADER` (within 0.5 dB a third-octave band); pinned by `shapetaker_test`. Do not "tidy" their sums: the module is the reference |
| `engine/include/apotheca/phone_only.hpp` | **phone-only kinds**: in every build, offered in the lists only where `offerPhoneOnly()` (an effect row's `phoneOnly`) |
| `tests/effects_test.cpp` | the pinned sound of the old five, and the tools that drive an effect |
| `tests/measure.hpp` | the measuring tools every sound test shares: level, spectrum (`harmonicsIn`), pitch, checksum, no click, a tail ringing on the same notes (`ringOnOf`) |

**Adding an effect**:
1. an `EffectKind` at the **end** of the list in `effects.hpp`;
2. a file `engine/src/fx/NAME.cpp` with its class and its `const EffectInfo kNameInfo`
   (name, settings, defaults, song-file `word`, group, which settings are
   choices, how a setting reads, how to make one, and `says`: a few plain
   words for the list a player picks from);
3. its `extern` line at the bottom of `fx/unit.hpp`;
4. its row in `kTable` in `effects.cpp` and its place in `kList` there;
5. its checks in `tests/effects_test.cpp`, with the tools there.

The screen, the song file and `bench` pick it up from the table; the build
takes every `.cpp` in `engine/src/fx/`. Nothing else is edited.

**Every effect is a TYPE of one of seven families** (owner, 2026-11-13), so
adding a TYPE (COMB to FILTER, FUZZ to DRIVE, BLOOM to REVERB) is adding an
effect, nothing more. Its row names its `family` (`EffectFamily`: FILTER,
DRIVE, CRUSH, MOD, DELAY, REVERB, LEVEL) and, where its name is not what
the type is called, its `type` (DELAY's is "CLEAN"). Put it in `kList`
beside the family's other types: the families in `EffectFamily`'s order,
side by side (`effects_test` fails one out of place), and the first type is
what the family goes in as. The list of effects names it on its family's
line by itself. Name the settings it shares with the other
types as they name them (TIME, FEEDBACK, MIX): changing TYPE carries a
setting over **by its name**. If a shared setting is a choice whose choices
differ (TIME), give the row an `amount` function, so a choice the other does
not have goes to the nearest. `effects_test` checks every pair of every
family by itself; nothing is listed there. A type that shares no name with
another (COMP and DUCK) starts at its usual values.

**A delay or a reverb also goes on a send bus** (by its family: `effectBus`).
Its `process()` must look at `Unit::bus_` and, when set, put out only what it
adds (wet times MIX) and none of what came in. `effects_test` checks every
effect in those two groups and fails one that does not.

## The build number (one N for the port and the card)

The version shown is **BUILD N**, and **N counts main's history only** (2026-11-28; until then the card's app
counted the firmware branch's own commits too, merges and `os/` changes, and showed 1028 where the port of the
same code showed 979).

| Build | N | Where |
| --- | --- | --- |
| The port, and a desk build | main's commits + 1 | `scripts/build-handheld.sh`, `CMakeLists.txt` |
| The card's app | the commits of the **last main commit merged into firmware** (its merge base with `main` and `origin/main`, the newer) | `os/package/apotheca/apotheca.mk` on the firmware branch |

The ship order makes them equal. The port is built from main at commit X (C commits): it shows C + 1. The
"Ship the port" commit follows on main: it is commit C + 1. main is merged into firmware and the card's app is
built: its last main commit is that ship commit, which counts C + 1. **Both show C + 1** (BUILD 979 for both, for
the port shipped in `cc357d1`). Firmware's own commits never move it.

Two things to know. A firmware build with main merged at a commit that is not a ship commit shows that commit's
count, one less than a port built from it. With no `main` or `origin/main` in the repository the card counts its
own branch (Make warns). The number is only shown (screen, log, the WiFi page); nothing compares it, so the card's
N going down from 1028 to 979 changes nothing else.

**`dist/firmware/IMAGE_BUILD`** holds the BUILD N of the card image in `dist/firmware/` (one line, the number;
2026-11-28). The app file beside it can be newer (`dist/VERSION` is the port's). Write it whenever a new
`apotheca-rg40xxv.img.gz` is shipped: the owner's website reads it, with `dist/VERSION` and the image's size, to show
the download's build number (`shapetaker-site`, `src/components/ApothecaDownload.tsx`).

**The DRAM rail follows the kind the SPL found** (`0005-apotheca-sunxi-dram-rail-follows-kind.patch`):
LPDDR3 runs at 1.2 V, LPDDR4 stays at 1.1 V. Before it, every unit ran 1.1 V (the SPL's own
1.2 V set never took effect), and LPDDR3 parts failed silently under load: no oops, no trace,
the board just stopping with the sound buzzing (BUILD 1069, twice). The boot log's `vdd-dram`
line proves the rail (1200000 on LPDDR3). U-Boot proper reads the SPL's mark and pins the
regulator's range in the loaded tree; Linux then holds it there.

**The SET page shows both builds**: `APOTHECA BUILD N   IMAGE M` (the build date is gone: it never changed).
The image writes its own N into itself (`/etc/apotheca-image-build`, one line; `post-build.sh` from
`APOTHECA_IMAGE_BUILD`, which `build-image.sh` sets to main's commits plus one, as `IMAGE_BUILD`).
Where the file is missing or is not a number (stock firmware, the desk, an image from before it):
the app's build alone. A new image (build, etch) is what puts the file on the card. `Session::imageBuild`
(read once, digits only), `app_test testSetShowsBothBuilds`.

## Shipping: the interactive manual

**A ship that changes a screen the website's interactive manual shows** (SONG, the drum grid, the piano roll, the
kit, a synth's MAIN, FX, MOD, PADS, SET: `docs/manual-hotspots.json`'s `screens`) **remakes it**: build the desk
program, `scripts/interactive-manual.sh SITE` (the stills, the hot spots, every `clips/manual-*.clip`, the site's
data), look at `/projects/apotheca/manual` in the site, and commit the site on a branch for the owner to publish
(`docs/plans/interactive-manual-plan.md`).
