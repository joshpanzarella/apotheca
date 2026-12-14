# Apotheca: notes for Claude

A pocket music workstation for the Anbernic RG40XXV (640x480, buttons and one
stick, Linux aarch64, stock firmware). Part of the Shapetaker family. The
manual is `docs/manual.md`; this file is the rules that bite when changing the code.

## How to write to me

Applies to every reply. Not optional.

- **Answer first.** First sentence = the answer. Context after, if needed.
- **Short.** Short sentences, short paragraphs, headers or bullets to skim.
- **Plain words.** "used" not "leveraged". No "delve", "robust", "elegant",
  "powerful", "crucial".
- **No fluff.** No preamble, no restating my question, no congratulations.
- **Explain like I'm new to it.** Define a term inline the first time. A small
  table or a before/after beats a paragraph.
- **Bold the part that matters.**
- **Bad news plainly**, in the first line. Say what was not done or not tested.
- **Don't pad the ending.**

Words on the device follow the same taste: plain, short, upper case. "delete",
never "rub out".

## What the owner wants from every change

- **Everything is for the handheld; the iPhone is paused** (owner, 2026-12-14). Build nothing new for the phone and
  do not work on its look until the owner opens it again (`docs/dev/ios.md`).
- **Speed of the workflow comes first.** Every action is judged by how fast
  and easy it is on the handheld. If it is slow or awkward, it gets fixed.
- **Stick for big moves, D-pad for exact ones.** Choices (a filter type) click
  once per push; they are not sliders.
- **The look is settled.** Clean, the same layout. Do not restyle.
- **Scenes, not a timeline. Up to 12 tracks. Chance and dice are welcome.**
- **I cannot hear.** Nothing is "verified" on the handheld unless the owner
  says so. Say which things only the tests and stills have seen.

## The buttons' standards (from the UI audit)

New screens and gestures keep these; do not invent a variant.

- **A** places, opens, picks. **Hold A + a direction** shapes or turns what is under the cursor.
- **B** deletes, empties, goes back; on a setting it is the usual value (a synth page's B goes back to MAIN; SET's song rows do nothing). **Hold B deletes**, with a bar that fills (`ui::kHoldUndoneMs`, half a second, where SEL + B brings it back; `ui::kHoldForGoodMs`, a second, where nothing can; a track two): never another button.
- **B during a held pick puts back what the press found**: A stepping sounds (`Session::putSoundBack`) or trying effects, Y swapping a chord. The mixer's A + B is a reset (owner, 2026-11-14).
- **Typing a name** (`NameKeys`, every place; the password keys alike): A types, Y deletes a letter (held, on), B or START keeps it and leaves. Every button is the keys' meanwhile; only the four-shoulder panic acts.
- **X** hears, as long as it is held, over the song too (on SONG it solos the track: owner, 2026-11-15). **Hold X** is "what it does": step effects on a drum hit, ratchet and glide on a note.
- **Hold R1** drags: paint from an empty step, carry from a note. **On SONG R1 is a tap**: on a cell or a scene's REPEATS box it copies; on another it pastes, and the paste spends the copy (R1 on the copied one clears it unpasted).
- **Hold L1 on the grids** (drum grid, slices, roll) is the bar key: **+ R1 copies the bar, + A pastes it** (a paste spends the copy), **+ Y is the cell's FILL** (made, gone to, off and on: `songs-and-undo.md`).
  So L1's own tap (the slices, the roll's zoom) acts on its LET GO, and only if nothing else was pressed meanwhile (a stick move included).
- **Y** is the screen's special (chance, chord, mute, catch, roll). **On the kit's lanes, the sampler and CLOUD's SOURCE a tap of Y catches, on its LET GO; hold Y + LEFT / RIGHT the bars (1, 2, 4), + UP / DOWN the mix or a track** (`catch_key.hpp`; batch S3, open to the owner).
- **Hold Y + a direction moves a line where R1 is taken** (FX's effects: R1 is its track key). Not on the drum grid, where hold Y + a direction sets chance, a hit's start and the lane dice; **in the slice view hold Y + sideways moves the slice's cut**, every hit on it with it (batch S2, open to the owner; a hit's own start is slid on the plain grid).
- **L3 (the stick pressed in) records** wherever there is something to record (owner, 2026-12-05): RECORD's take or arm on PADS and the grids, the input on a kit lane, the sampler, CLOUD, MORPH and the list of recordings; elsewhere nothing. **The only record key**: R1 neither starts nor stops a take (owner, 2026-12-05). `Screen::recordKey` (`screens.md`).
- **SELECT + something** is for whole-song things, on every tab; no screen sees a SELECT-held Y but the open song list's (a rev). **L2 / R2** are the tabs, and go round.
- **A long list goes round on a press**; a held run and the stick stop at its end (`ui::listStep`). Tracks and FX's TYPE stop at the ends (owner, 2026-11-14).
- **A held key runs at one of three paces** (`ui::Pace` through `ui::Repeat`, in `ui.hpp`): Cursor for cursors and values turned, List for lists and choices, Click for what hold X clicks. The list of recordings is the one named exception. **The stick runs at full speed at once, however far it is pushed: twice the held D-pad's pace for the same thing, times STICK SPEED** (`ui::stickPerSecond`; owner, 2026-11-25); a value turned keeps its own rate, a choice clicks (`screens.md`).
- **One word: "delete".** Not erase, remove or rub out. A cell is "emptied".
- **What cannot be undone says so** where it is confirmed.

## Build, test, ship

| Job | Command |
| --- | --- |
| Build | `cmake -S . -B build && cmake --build build -j8` |
| All tests (125) | `cd build && ctest -j8` (about 10 min at -j3 on a busy desk; use the FULL path to `build`: a bare `cd build` once landed in another checkout; `nextscene` is the longest; `effects_test` runs as `effects1` to `effects3`, `idle_test` as `idle1` to `idle6`, `hotspots_test views` as `hotspotviews1` and `hotspotviews2`, `sharp_test views` as `sharpviews`; `textsize`, `textviews` and `themeviews` each run by themselves) |
| Timings | `./build/bench`, or `apotheca --bench`. On the handheld: SPEED TEST on the WiFi page (the timings are in the program, `app/bench_run.cpp`, so an update over WiFi brings them). `./build/bench --profile NAME [SECONDS]` renders one setup with no clock for callgrind (`--toggle-collect='*profiledRender*'`; NAME empty lists them; `docs/plans/speed-plan.md`) |
| A still of a screen | `SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy ./build/apotheca --demo --view NAME --shot out.bmp` (every NAME: `docs/dev/stills.md`; `--text-size xl`, `--theme solarized`, `--hold-a`, `--frames DIR` to keep every frame) |
| Handheld build | `scripts/build-handheld.sh` (clang cross-build against an Ubuntu 20.04 arm64 sysroot) |

- **Shipping a build**: run the handheld build, copy `Apotheca-port.zip`,
  `port/apotheca/apotheca` and `VERSION` from `build-handheld/` into `dist/`,
  commit, push to `main`. The owner updates over WiFi or from the SD card.
- **The version is the build number N** (shown BUILD N; it was `0.N` until 2026-11-28). **N counts main's history only**:
  the port and a desk build, main's commits + 1 (the "Ship the port" commit to come); the card's app (firmware branch,
  `os/package/apotheca/apotheca.mk`), the commits of the last main commit merged in. So the same app code shows one N on
  both (`docs/dev/layout.md`). Only `app/version.cpp` is compiled with it, so a new number rebuilds one file.
- **Check a command's real exit code.** `ctest | tail` returns tail's. Use
  `set -o pipefail`. A commit went out past a failing test once this way.
- **Restoring a file with `mv` keeps its old date** and the build then skips
  it. `touch` it, or write the content back.


## Developer notes: `docs/dev/`

**This file is an index. The rules, the measurements and the owner's calls live in `docs/dev/`, word for word as they
were here (moved 2026-11-24, when this file had grown to 3,139 lines); read the file before you change what it covers.**

| File | Covers |
| --- | --- |
| `docs/dev/layout.md` | where things are in `app/` and `engine/`; **the steps to add an instrument or an effect** |
| `docs/dev/files.md` | song files, presets, ids, built-in data, JAX-EP's bank, the pinned old five, effect families and TYPE |
| `docs/dev/engine.md` | the audio thread, the queue, helpers, buses, THROW, tails, MODs in the engine, JAX-EP's insides, an effect's house rules |
| `docs/dev/screens.md` | the FX screen, SIGNAL, the redraw, hints, SEL, text sizes, themes, the SET page, lights, WiFi joining, FOLLOW |
| `docs/dev/songs-and-undo.md` | the project in memory, undo, the song's text, scenes and NEXT SCENE |
| `docs/dev/instruments.md` | FM-6's pages, ROLL, PHYSIC, ACID, CLOUD, MORPH, Phazed |
| `docs/dev/drums-and-samples.md` | hearing, the sampler, recordings, slices, copy a bar, FEEL, SWING, CHOKE, EDIT, DRUM SYNTH, the picker, THROW, kits |
| `docs/dev/notes-and-mods.md` | note and chord effects, glides, GLIDE FROM, MODs on knobs and the MOD tab |
| `docs/dev/song-screen.md` | mutes, solo, duplicating a track, AT END, the mixer |
| `docs/dev/wifi-and-bounce.md` | the WiFi page, the designer page, renames, bounces |
| `docs/dev/tests.md` | how the tests work and their traps |
| `docs/dev/measured.md` | every timing taken |
| `docs/dev/next.md` | the road map, in the owner's order |
| `docs/dev/stills.md` | every `--view` |
| `docs/dev/videos.md` | the feature clips (desk only): `--script`/`--record`, `scripts/make-clips.sh`, the script format, how sound and picture stay in step |
| `docs/dev/ios.md` | **building for the iPhone** (the owner's steps on a Mac), the Backbone's buttons, files on and off the phone, what the phone does differently, what is not checked on a Mac yet; then the look: drawing at a scale, the phone's canvas, the side panel and its touch |

Plans and reviews: `docs/plans/`. The manual: `docs/manual.md`. **A new decision goes in its `docs/dev/` file; this
file gets only a new hard rule.**

## Rules that bite even a small change (each in full in its file)

- **The audio thread never allocates, locks for long, or frees**; what it is done with goes to the trash queue. **Every
  command goes through `Engine::send`**, which can fail. (`engine.md`)
- **Ids are appended, never reordered or reused** (commands, settings, macros, effect kinds and settings, lanes,
  presets' places). An effect has a number, a word and a place, three things. (`files.md`)
- **No effect's sound is pinned for old songs any more** (owner, 2026-12-01: "Nothing is shipped so we do not need
  to worry about backwards compatibility. Please go with the best version"). The old five (FILTER, DRIVE, DELAY,
  REVERB, CRUSH) may be changed or rebuilt like any effect; `effects_test`'s checksums are remade (`--print`) when a
  sound is changed on purpose, and the commit says which. Every effect, old or new, glides its settings, calls
  `soundOnly()` first, looks after its own small numbers, sleeps by the rest rule and sounds the same however it is
  cut into blocks. (`files.md`, `engine.md`)
- **A song's sound changes only on purpose**: the checksums still catch an accidental change; a new feature at rest
  still takes the old path. (`engine.md`)
- **A new roll in the engine goes through `takeSeed(seed, take_)`** (the dice start from `setTake`): a bounce is a
  TAKE, and a roll that skips it bounces the same in every take. Take 0 is the live song, to the bit. (`wifi-and-bounce.md`)
- **Nothing on the app thread holds an `Effect` in a slot**; the WiFi server's thread never touches the `Project`.
- **What has no track (the master's effects, LEVEL and PAN; ECHO's and SPACE's) is automated by the SCENE**
  (`kSceneLanes`, `ProjectHead::sceneAuto`, read by the scene's bar and step), and any lane, a track's or the scene's,
  is named one way: `AutoLane` (`app/auto_lane.hpp`). (`notes-and-mods.md`, "Automation's reach")
- **A folder of the player's comes from `Places`** (`app/places.hpp`, given once by `platform::places()`): never
  `SDL_GetBasePath()` for songs, samples, settings or logs. The phone keeps them in Documents, apart from the
  program. What differs by machine goes through `app/platform.hpp`; only `app/ios/` is iOS code. (`ios.md`)
- **Anything below zero is not a track** (-1 master, -2 and -3 the buses): test `track >= 0`. (`screens.md`)
- **Which bar of a cell plays goes through `fill_rule.hpp`** (`Engine::slotOf`, `Project::cellBarPlaying`),
  never `bar % bars`: a cell's FILL plays in place of its own bar. (`songs-and-undo.md`)
- **Nothing is pixelated on the phone** (owner, 2026-12-03): above scale 1 every graphic is drawn at the phone's own
  resolution (smooth edges, art at its drawn size), never a 1x picture made bigger; scale 1 stays the same to the pixel.
  (`docs/plans/iphone-sharp-drawing.md`, `ios.md`)
- **A colour goes through the theme's ten names**; a new mark is checked on a light theme; **text is checked at XL**;
  tight rows use `fonts.fixed()`. (`screens.md`)
- **Saved WiFi networks (`wifi/networks.conf`, with passwords) are never in a backup, and a restore never writes
  them** (owner, 2026-12-01); nor `controls.txt`. A restore writes only what `backupKindOf` takes. (`wifi-and-bounce.md`)
- **The device writes SEL, never SELECT; no maker's or model's name where a player reads; never erase, remove or rub out** (`ctest -R words`).
- **A thing that moves by itself says so to the redraw** and gets a part in `idle_test`. (`screens.md`)
- **A wait the player sees shows THE LOADING MARK**, never other words: in the background `ui::loadingMark` once
  `loadingDue` (250 ms), on the screen's thread `Session::loadWithMark` (drawn first, run the next pass). (`screens.md`)
- **Hints must fit** (`ui::gHintsOver`); shorten the words. (`screens.md`)
- **Every setting has an icon** (`app/icons.cpp`, by its words; `testEverySettingHasAnIcon`).
- **Check a command's real exit code** and read the WHOLE ctest failure list; **mutation testing is the standard**; a
  test's temporary folder comes from `tempFolder()`; an `Engine` is 1.4 MB, so at most three on a test's stack.
  (`tests.md`)
- **A phone-only kind** (the Shapetaker ports) is in every build, offered only where `offerPhoneOnly()` (a list a player picks
  an instrument from reads `offeredInstrument()`); its sums
  are the owner's module's, measured against it by `tools/shapetaker_compare/` (`files.md`, `layout.md`). **No VCV
  Rack code in Apotheca** (GPL, not the owner's): the ports use the house's helpers (`engine/src/shapetaker/house.hpp`).
- **Say what was not heard or not run on the handheld.** The handheld is 13 to 20 times slower than the desk
  (`measured.md`).

## Rules that bite

### Nothing is closed to change (owner, 2026-11-12)
- **Any instrument may be improved, ported ones too** (Phazed's engine in
  `third_party/easycz`, FM-6's msfa). There was a "copied unchanged; do
  not edit" rule; the owner did not ask for it and it is gone. Never give
  "that code is not ours" as a reason a feature cannot be done.
- What still holds is the usual care: a change to a synth is a change to the
  sound (old songs and presets, the owner's ears), and a file changed under
  `third_party/` gets a line in `third_party/CHANGES.md` (what and why), so a
  fresh copy from where it came from does not lose it without anyone knowing.
