# Next, in the owner's order

The road map and what is open.
Moved here word for word from CLAUDE.md on 2026-11-24 (it had grown to 3,139 lines); CLAUDE.md is the index.

## Next, in the owner's order

1. The effects plan (`docs/plans/effects-plan.md`): all built and joined (0.452): the seven families and their 27 types.
2. Twin Analog became a JX-3P clone, **JAX-EP on the device** (`docs/plans/jx3p-plan.md`; branch `jx3p`: **batches 0 to 8c are done (2026-11-15)**: the engine, the app, the 32 presets, the tests off Twin, Twin's code out, the docs. Not joined to `main`, nobody has heard any of it, SPEED TEST has not run on the handheld. Left: batch 9, calibration from recordings, which waits on the owner's source; and the owner's open calls in the plan's section 8).
3. LFO and random stepper per track (`docs/plans/modulation-plan.md`): batch 0, the groundwork, is built (branch `mods`: the rule, `giveLane`, DETUNE mended, QMOD's early return, the cost row), and batch 1, the engine (the tick, `runMods`, the commands, X held while stopped); their review is mended (the plan's section 14); batch 2, the song, is built too (`TrackData::mods`, `Session::setMod`, the `mod` / `modsteps` words, undo, the TYPE carry: section 15); **batches 3 and 4 are built (2026-11-15, the owner's calls A to H taken; section 18): X held on a knob is its MOD, on DEVICE and FX**; **batch 5, the MOD tab after FX, is built (2026-11-15, section 20)**; next, batch 6 (the brass mark on the target's own bar). **Joined with `main` (2026-11-15)**, and the join's review mended (section 17: no defect, the bench's MOD rows timed in turns): FEEL, AT END, the mixer, the picker, JAX-EP and Twin's removal sit beside the MODs; nobody has heard a MOD.
4. **PHYSIC** (owner, 2026-11-14): a physical-model synth for plucked and struck sounds (strings, mallets, bells). Plan: `docs/plans/physic-plan.md`. **Built and joined: the engine (2026-11-15, 24 presets) and the app (2026-11-16). Batch 10 (BODY, PAIR, MOTOR, NOISE, BUZZ, a fifth page and 8 presets: 32) on branch `physic2`, 2026-11-16. Nobody has heard it, not run on the handheld.**
5. **An acid mono bass** (303-style: accent, slide; **ACID, built 2026-11-16, batches 0 to 5 of `docs/plans/acid-plan.md`: the engine, the app, 32 presets, README. Nobody has heard it, not run on the handheld; batch 6, calibration from recordings, waits on the owner's source**), then **a granular synth** (clouds from the recordings) (owner, 2026-11-14; **CLOUD, planned 2026-11-16 in `docs/plans/granular-plan.md`; its engine and its app built on branch `cloud` (batches 0 to 2; the pool 24, not 32), not heard, not run on the handheld; batch 3's 24 presets, batch 4's designer page and batch 5's review and README too; the owner's three open questions are in the plan's batch 5 section**).
7. **FEEL on the drum grid** (owner, 2026-11-14; `docs/plans/drum-feel-plan.md`): HUMAN TIME and HUMAN LEVEL for each lane, live, the main beats tighter. **Built on branch `feel` (2026-11-15), not heard by anyone**. **SWING built on branch `swing` (2026-11-17: batches 0 to 3 of the plan's SWING section), not joined, not heard**; the owner's seven calls are in the plan. **A synth track's FEEL** (owner, 2026-12-05: HUMAN TIME, HUMAN LEVEL and LENGTHS for every note) shipped in BUILD 1376 on the roll's TEMPO stop (hold X); **moved to SONG's mixer card (A held on a synth track's head, R1: its FEEL page) on branch `feel-card`, not joined, not heard** (`notes-and-mods.md`, `song-screen.md`).
6. **The sample picker in columns** (owner, 2026-11-14; `docs/plans/picker-plan.md`): three columns as yazi, folders two levels deep, new folders and moving recordings on the device. The owner asked for it to go soon: after the JAX-EP's presets. **Batches 0 to 2 are built on branch `picker`** (two levels underneath, the three columns, + NEW FOLDER, carry with hold R1, hold B on an empty folder), not joined, not tried on the handheld; batch 3, the review and its mend, is done (2026-11-15).

8. **The efficiency pass, then FM-6** (owner, 2026-11-15, after SPEED TEST on the handheld: it is
   13 to 20 times slower than the desk, not 5, and the busiest song stutters even with helpers):
   a third helper timed beside two, undo that reads back only what changed (200 ms on the
   handheld), the busiest song profiled, nothing worked out on silence; then QMOD replaced by
   FM-6, a 6-operator FM synth on msfa (Apache 2.0, the core inside Dexed; never Dexed's GPL
   code), with the 32 sounds of the first factory cartridge. **The engine part is built (branch
   `fm6`, 2026-11-15; `docs/plans/fm6-plan.md`)**: `third_party/msfa` (changes in
   `third_party/CHANGES.md`, built with `-fwrapv`), `engine/src/fm6.cpp`, the 32 written by
   `tools/fm6_rom.py`, `fm6_test`. **The app side is built too (2026-11-15): FM-6 is in QMOD's
   place and QMOD is gone** (its code, its test, `third_party/shapetaker`, ROLL). Not heard,
   not run on the handheld; the owner's questions are in the plan's section 9.
9. **The RG505 on the road map** (owner, 2026-11-15: "could be the perfect handheld"; it stays on
   the RG40XXV for now). Unisoc T618 (2 x A75 + 6 x A55 at 2.0 GHz, about 3 to 4 times the
   speed on a big core), 960x544 OLED, a headphone jack, 5000 mAh, **Android 12 only**: a port
   through SDL2's Android side (sound, files, the WiFi page, which core the sound runs on).
   Keep the engine free of Linux-only calls where it costs nothing.
10. **Our own firmware for the RG40XXV, Apotheca and nothing else** (owner, 2026-11-16; `docs/plans/firmware-plan.md`): a Buildroot image on the mainline kernel with ROCKNIX's H700 patches. Batch 0 (ROCKNIX on a spare card, SPEED TEST there) is the owner's and has not happened. **Batch 1 is built on branch `firmware` (2026-11-17)**, tested on the desk only (section 8 of the plan): `os/` is a Buildroot external tree, `scripts/build-image.sh` writes `build-image/apotheca-rg40xxv.img.gz`, `os/tools/check-image.sh` and `os/tools/qemu-test.py` are its desk tests, `os/README.md` is the owner's page. ROCKNIX's kernel patches are vendored in `os/board/rg40xxv/patches/linux` (eight refreshed so they apply with no fuzz: the same tree to the byte; `os/board/rg40xxv/README.md` says where every file came from and its licence). **The image must stay reproducible** (the same `img.gz` from two builds): nothing made at build time may write the clock in. **Batch 2 is built too (2026-11-17, section 9)**: Apotheca starts at boot under `apotheca-keep` on SDL's KMSDRM through Mesa (panfrost; softpipe after two quick stops or with `gpu-off` on the card), `controls-rg40xxv.txt` numbered as SDL numbers the joypad, `S20sound` sets the mixer. **Buildroot's Mesa package is patched** (`os/patches-to-buildroot`: no LLVM on the card), and the first build takes about three hours (host LLVM and clang). Not run on a handheld. **Batch 4, power, is built too (2026-11-17, section 10)**: on the firmware SEL + START turns the handheld off (`app/power_off.hpp`: the system sets `APOTHECA_OFF_MARK` and `APOTHECA_IDLE_OFF_MINUTES`; the app writes the mark after `saveNow`; the port sets neither, so quitting there is unchanged), `apotheca-power` has the power key (tap: the screen off and the joypad held; held 2 s: off) and the battery (5%: off), and **every way off goes through `poweroff`, whose rcK runs `S95apotheca` first so Apotheca saves**. `os/tools/power-test.py` is its desk test. Suspend is opt-in and untried.
11. **A drum synth** (owner, 2026-11-17): a kit lane's sound made from knobs. **Batches 0 to 5 built** (`docs/plans/drumsynth-plan.md`: twelve models, the KIT page's SOUND column and VOICE view, 73 named voices, the designer page, the review); all joined to main (0.700). Not heard, not run on the handheld; the owner's twelve calls are with the owner.
12. **A wavetable synth, MORPH** (owner, 2026-11-17: "let's do the wavetable after that"; `docs/plans/wavetable-plan.md`): batches 0 to 5 built and joined to main (0.718): the rule, the tables and the voice, the app, the 32 presets, the designer page's picture, the review and the qemu bit check. Batch 6, a player's own table from a recording (the owner's call 7), built on branch `morph-own` (2026-12-02; not joined, not heard). Not heard, not run on the handheld; the owner's 17 calls are at the plan's picks.
13. **More scenes: 64** (owner, 2026-11-17: "would it be possible to push the max scenes past 16?"; `docs/plans/scenes-plan.md`): built on branch `scenes` (batches 0 to 5): a scene's patterns are made when something is first written there, in the app and in the engine, so the 48 more cost nothing until used. Not joined, not run on the handheld; the owner's four calls are at the plan's picks.

14. **BACKUP and RESTORE on the WiFi page** (planned 2026-12-01: `docs/plans/backup-restore-plan.md`; owner, 2026-11-28: "for later"; "easy access to a tool that can do all
of that for them instead of doing it manually and missing something"). **BACK UP is built (batches 0 to 2,
2026-12-01, branch `backup`: a .tar, wifi-and-bounce.md); RESTORE too (batches 3 to 5, 2026-12-01, branch `restore`:
the page reads the tar, NEW / SAME / DIFFERENT, keep the card's, replace or keep both). Left: batch 6, the owner's
handheld check list; not run on the handheld.** The first idea: one
button saves the whole `apotheca` folder (songs, samples, presets, bounces, recordings, settings) to the computer as
one zip with the date in its name; RESTORE takes such a zip back, shows what it holds, and puts it back (all of it,
or only the songs or only the samples), never overwriting without saying so. It needs the memory guard's care (a
zip can be bigger than free memory: stream it, never hold it whole) and the same checks as an upload. It would
also make INSTALL.md's "back up the apotheca folder before a new card image" one click.

15. **An interactive manual on the website** (owner, 2026-12-01: "for the plan for now"): the handheld's screen,
hover or tap any part for an overview, click it for a short clip of it in use, with sound. Planned:
`docs/plans/interactive-manual-plan.md`. **Built and live** (63 screens, 44 clips; remade for BUILD 1189 on 2026-12-02
with `scripts/interactive-manual.sh`).

Open (owner's order, 2026-12-02): **the automation step editor** (opened from the knob, the stick draws) **with
more that can be automated** (the mixer's LEVEL and PAN, the master's effects, ECHO's and SPACE's) -- built and
joined on branch `auto-join` (2026-12-02; not shipped, not heard on the handheld);
then **more presets**; **MORPH's own table from a recording** (batch 6 of the wavetable plan, owner 2026-12-02: "the
ability to select your own sound in the MORPH instrument") -- **built on branch `morph-own`** (2026-12-02; not joined,
not shipped, not heard, not run on the handheld: OWN after the 16 tables, the recording on SOURCE, instruments.md);
the RG505 port can wait. (The WiFi HOTSPOT is built: SET's HOTSPOT row, on Apotheca's own system.) (FM-6's other banks, ROM 2A, 3A and 4A, and the picture of
its ALGORITHM are in: 2026-12-02.) **Twin Analog is gone** (owner, 2026-11-11: rethink it; 2026-11-13: it
becomes a faithful Roland JX-3P clone, which is what it was meant to be). The
clone is JAX-EP, built in batches 0 to 8c of `docs/plans/jx3p-plan.md` on
branch `jx3p`; each batch's "what it learned" is there. The owner's calls
(plan section 8) are taken at the recommended answers, each one constant in
`jx3p.hpp` ("THE OWNER'S CALLS") or one named place. The engine stays at
48 kHz: 44.1 would save about 8%, which the owner judged not worth it.

16. **Apotheca on the iPhone** (owner, 2026-12-02: "more powerful, especially from a DSP perspective"; an iPhone 16 Pro in a clip-on controller): planned in `docs/plans/iphone-plan.md`, with layout pictures in `docs/plans/iphone/`. Not started; the owner's five calls are in its section 7. The RG505 was sold out, so the iPhone goes first. **PAUSED (owner, 2026-12-14)**: the owner does not like how it looks on the phone yet and wants that worked out
    before anything more; until then everything asked for is for the handheld (`ios.md`, the note at its top). The same
    day LEGION, phone only till then, came to the handheld (item 18).
17. **A macro oscillator, WEAVE** (owner, 2026-12-14: "Can we create a Macro oscillator instrument for Apotheca?";
    `docs/plans/weave-plan.md`): the 24 models of the MIT macro oscillator most others copy, in `third_party/eurorack`,
    as an instrument offered on the handheld and the phone. **Batches 0 to 2 built** (the copy and its changes, the
    engine and `weave_test`, the app: track, pages, 38 presets, stills, the manual). **Nobody has heard it; not run on the
    handheld** (batch 3: the owner's ears and SPEED TEST's WEAVE rows). The owner's calls are open (the plan's section
    8: the name, SPEECH's words, six keys, MODEL at the strike, the knobs' names, the models' order).
18. **LEGION on the handheld** (owner, 2026-12-14: "I wanted that for the handheld! Not the iPhone version"; "You can
    strip Legion down to fit on the handheld if necessary"): the owner's supersaw, phone only till then, is offered on
    the handheld, after WEAVE. **Stripped to fit: six keys (it had eight) and OVERSAMPLE 1X or 2X (4X and 8X cut), 1X as
    it comes** (the module's own rate; it came at 2X). Desk: six keys 1.64% of a core at 1X, 3.25% at 2X (eight at
    2X were 4.4%, at 8X 17%). The handheld at x13 to x20: about 21 to 33% / 42 to 65% of a core, **a guess: not run on
    the handheld** (SPEED TEST's LEGION rows will tell). **Nobody has heard it.** CLAIRAUDIENT and TORSION stay phone
    only (heavier: CLAIRAUDIENT 1.3% a key at 1X, TORSION about 1% a key), open to the owner.
19. **More of the MIT `eurorack` modules on the handheld** (owner, 2026-12-14: "Start with Marbles, then move on to the
    effects (just Rings, Warps, and Clouds/Beads)").
    - **DICE, melody dice on a synth track's notes** (the random sampler; the owner picked "melody dice on notes"):
      **built 2026-12-14**, `docs/plans/marbles-plan.md`. The mixer card's third page (A held on a synth track's head,
      R1 twice): SPREAD, BIAS, STEPS, DEJA VU, LENGTH; Y a new roll. **Nobody has heard it; not run on the handheld**
      (its cost is a few sums a step). Open to the owner: the page's name and R1 going round three pages, DEJA VU's
      usual (OFF), the fixed span (an octave either way), SPREAD 100 as the module's coin, the words (2 NOTES).
    - Then three effects, each from one module (`docs/plans/eurorack-effects-plan.md`):
      - **RESONATOR** (the modal resonator), a FILTER type after COMB: **built 2026-12-14**. PITCH, STRETCH, DECAY,
        MIX; 60 partials, as loud as it came in. **Nobody has heard it; not run on the handheld** (0.21% of a desk
        core). Open to the owner: brightness and the strike's place fixed (no TONE), the width, DECAY 50 ms to 30 s.
      - **CROSS** (the cross-modulator), a CRUSH type after RING: **built 2026-12-14**. PITCH (a tone, C2 to C6),
        ALGORITHM (BLEND, FOLD, DIODE, RING, GLITCH, COMPARE, a smooth sweep; between two it reads F-D 40%), TIMBRE,
        MIX; at four times the rate, joined at one level and given back at the sound's own. **Nobody has heard it; not
        run on the handheld** (about 0.3 to 0.55% of a desk core). Open to the owner: the name, the joins' names (GLITCH
        for the module's XOR), the tone a sine only, joined at one level (the module's is not), the tone's fade of
        about a second after a hit, the vocoder left out.
      - **GRAIN** (the granular processor's delay mode), a DELAY type after STUTTER: **built 2026-12-14**. SIZE
        (7.8 ms to 4 s; the left third backwards), PITCH (-24 to +24 semitones), DENSITY (0.36 to 74 a second at
        random, held so that about ten sound at once), MIX; the module's grains sum for sum, from a random place in
        the last second; the first effect to take a bounce's TAKE. **Nobody has heard it; not run on the handheld**
        (0.08% of a desk core at its usual, 0.40% at its thickest). Open to the owner: the name (GRAINS did not fit DELAY's line), no TIME (a fixed second), the
        bell shape fixed, no FEEDBACK, reverb or FREEZE, only DENSITY's random side, 16 grains, the hold at ten.
      - STUTTER's and WEAR's dice take a bounce's TAKE: **done 2026-12-15** (owner: "Fix the stutter and wear"). Take
        0, the live song, is the same to the bit; another take other stutters, hiss, crackle, dropouts and drift.
