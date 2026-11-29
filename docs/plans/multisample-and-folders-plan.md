# Multisamples and folders: the next jobs

Written 2026-11-29 for whoever picks this up. Four jobs, in the order to do them. Each is one branch, one
review, one ship. Read `CLAUDE.md` first (the house rules, the buttons' standards, how to ship), then the
`docs/dev/` file each job names.

**Nothing here has been seen on the handheld unless it says so.** The owner tests on an RG40XXV running
Apotheca's own card image (BUILD 1020), with the app at BUILD 1026.

## Where things stand (BUILD 1026)

The owner keeps multisamples as one folder each: `samples/MULTISAMPLES/JupiPoly/` holds 12 stereo note
files (`Jupi A1.wav` ... `Jupi A4.wav`). On the handheld he hit, in one evening:

| Problem | Status |
| --- | --- |
| The sampler's list is laggy on a multisample: a press does nothing, then the screen jumps | **Half fixed** (1026): stepping between notes of the set already on reads nothing. Landing on a set the first time still reads every note on the app thread |
| Two 3 s freezes, then the handheld stuck at the start-up picture (the ring still) | **Cause found and half fixed**, see below |
| Every note of a set previewed as the same note | **Fixed** (1026): `samplerHearKey` |
| No obvious way to pick a folder as a multisample | **Not started** (job 2) |
| The WiFi page cannot send a folder into a folder | **Not started** (job 3). Workaround: + NEW FOLDER `MULTISAMPLES/JupiPoly`, RECORDINGS GO IN that, CHOOSE FILES |
| On a phone the page hid second-level folders | **Fixed** (1026) |
| The sampler's picture shows the first note landed on while stepping notes | **New, small** (job 4) |

### The freezes, from the owner's `crash.txt` (BUILD 1020, symbolised with the card build's unstripped binary,
`build-image/output/build/apotheca-local/apotheca` on the firmware branch, and `aarch64-linux-addr2line`)

1. **3180 ms, main loop stalled** in `free` -> `munmap`, called from `Engine::destroy` <- `Engine::collectGarbage`
   <- `Session::update` <- `App::update`. The last set (12 stereo notes) freed on the app thread.
2. **3041 ms**, in `parseWavInto` <- `readWav` <- `readRecording` <- `Session::multisampleOf` <-
   `Session::loadTrackSample` <- `SamplePicker::put` <- `SamplePicker::onButton`. Every note of the set read and
   parsed on the app thread, on one step of the list's cursor.
3. After a restart the ring of signs stood still: the whole system was stuck, not only the app. The likeliest
   reading is memory pressure (each step built a new set while the old one waited to be freed; no swap on a 1 GB
   handheld; a 3 s `munmap` is what reclaim under pressure looks like). **Not proven**: the stuck start's own
   boot log was overwritten. The SOUND / CPU figures the owner saw (15% / 13%) measure work, not memory.

1026 stops (2) and the churn behind (1) and (3) for steps within one set (`Session::sameMultisample`,
`sample_test` "Another note of the same set"). They remain for **the first landing on a set** and for **leaving a
set**.

## Job 1: no multisample work on the app thread (the lag and the freezes)

Read: `docs/dev/drums-and-samples.md` (the sampler, multisamples, velocity layers, THE MEMORY GUARD, the helper
thread), `docs/dev/engine.md` (the trash queue), `docs/dev/measured.md` (the handheld is 13 to 20 times slower).

**Goal:** the list's cursor and the screen answer every press at once on the handheld, whatever is under the
cursor; nothing over one frame (16 ms) on the app thread for a pick, a step or a let-go.

1. **Measure first.** A bench row (`tools/bench.cpp`) or a test that times, on the app thread: landing on one note
   of a 12-file set (3 to 6 s stereo 48 kHz files, real sizes), stepping to another set, leaving to a plain
   recording, and `Engine::collectGarbage` after each. Scale by `measured.md`'s factor. Write the numbers down
   before changing anything.
2. **Read a set off the app thread.** `Session::multisampleOf` / `loadTrackSample` read and parse every note in
   place. Move the reading to the helper thread the FIT and shape jobs already use (`Session::startJob` /
   `collectJob`, `Job`), or a job of its own beside them:
   - the pick changes the track's name at once (the song, undo and the screen follow it at once);
   - the track plays what it had (or silence, say which and why) until the set is ready, then it goes in whole;
   - a newer pick while one is being read wins: the stale result is dropped, never installed;
   - **the memory guard stays whole**: ask before reading each note as `multisampleOf` does now (`LoadAll`), count
     what the job holds (`building_`), and refuse cleanly ("NO MEMORY", the notes left out said once);
   - the picker's `kAtOnceMs` rule (rows going by fast: only the one rested on goes on) stays, and applies to
     sets too.
3. **Free off the app thread.** `Engine::collectGarbage` frees big buffers on the app thread (`munmap`). Hand what
   is over a size (a set, a long recording) to the helper thread to free, or free it in slices across frames.
   The audio thread rule is untouched: it never frees, it bins (`Engine::bin`).
4. **Leaving a set** (to a plain recording, another folder, or B putting the old sound back) must not stall either.
5. **Preview** waits for the set: the first preview plays when the set is in (say it on screen: e.g. LOADING in
   the preview column), never a stale note.
6. Tests: the timings as bounds where the desk can show them; a newer pick beating a slower read; the guard
   refusing a set that does not fit; nothing installed after the track changed kind or was deleted; undo during a
   read. Mutation testing is the standard. An `idle_test` part if anything now moves by itself (LOADING).

**Done when:** the bench shows no app-thread step over 16 ms on the desk for these cases, and the handheld
estimate is under one frame or the work is visibly off the thread; full suite green.

## Job 2: picking a folder as a multisample

Read: `docs/dev/drums-and-samples.md` (the picker), `app/sample_picker.hpp` (its header comment: the columns, the
keys), `CLAUDE.md` "The buttons' standards". The look is settled: no restyle.

**Goal:** a player sees which folders are multisamples and picks one in one press.

1. **Mark it.** In the sampler's list (and CLOUD's only if it takes multisamples: the manual says it does not), a
   folder whose recordings spell notes (`sampleNote`) gets a small mark and its count: e.g. `JUPIPOLY  12 NOTES`
   (with layers: `12 NOTES, 3 LAYERS`). The preview column on that folder says MULTISAMPLE and how many will
   play (the same cap as `multisampleOf`: 24 notes, 48 files).
2. **Pick it whole.** Decide the key with the standards: A "places, opens, picks". Today A on a folder opens it.
   Recommended: **A on a multisample folder picks the set** (the note to play from: the one nearest middle C, or
   the folder's lowest; say which and why), and RIGHT goes in to pick one file, as RIGHT already does where the
   columns move. If A must keep opening, use the next most natural key and say why in the dev note. B with A held
   puts back what the press found, as everywhere.
3. **On one note file** of a set, the preview column says it plays as part of the set (e.g. `PART OF 12 NOTES`).
4. Hints fit (`ui::gHintsOver`), text at XL, a light theme checked, stills for both (`docs/dev/stills.md`).
5. The WiFi designer page and the manual's sampler section say the same.

**Done when:** a still of the list on `MULTISAMPLES` shows JUPIPOLY marked; one press picks it; tests pin the
mark, the pick, the hints; full suite green.

## Job 3: the WiFi page sends a folder into a folder

Read: `docs/dev/wifi-and-bounce.md` (the page), `docs/dev/drums-and-samples.md` (names: two folder levels, each
folder 24 letters, the whole name 63: `sampleNameOk`, `safeSamplePath`, `kSampleNameRoom`).

**The cause:** `planFolders` in `app/transfer.cpp` (used by CHOOSE A FOLDER and by dropping a folder) makes every
folder a first-level folder by its last name. RECORDINGS GO IN only steers loose files. So dropping `JupiPoly`
with MULTISAMPLES chosen lands `samples/JupiPoly`, and dropping `MULTISAMPLES/` (with `JupiPoly/` inside) lands
`samples/JupiPoly` too.

**Goal:**

| Dropped (or chosen) | RECORDINGS GO IN | Lands |
| --- | --- | --- |
| `JupiPoly/` | UNSORTED | `JupiPoly/` (as today) |
| `JupiPoly/` | `MULTISAMPLES` | **`MULTISAMPLES/JupiPoly/`** |
| `JupiPoly/` | `MULTISAMPLES/Other` (second level) | the least surprising: its files into that folder, or beside it; decide and say |
| `MULTISAMPLES/` holding `JupiPoly/` | UNSORTED | **`MULTISAMPLES/JupiPoly/`** (both levels kept) |
| `Pack/Keys/Poly/` (three levels) | any | the extra level flattened into the second: `Pack/Keys Poly/`, within the name rules |

- The plan shown before sending (`showPlan`) says where each folder lands (`PARENT / NAME`).
- The server accepts two-level upload paths (check `safeSamplePath` and the upload handler).
- + NEW FOLDER on the page with `folder/inner` works end to end (an empty inner folder made, shown, files sent into it).
- Tests: `transfer_test` serves the page and checks strings only. If node is on the desk, run `planFolders` on the
  table's cases from a small script ctest runs only where node exists; else test the server side in C++ and say
  what is untested. The page can be rendered in Playwright by extracting `kPage` and filling `@@LOOK@@`,
  `@@BRAND@@`, `@@FONT@@` from `app/web_look.cpp` (mock `/list`; the path needs a PIN-like segment, e.g. `/4821`).
- The manual's WiFi section: how to send a multisample folder into MULTISAMPLES.

**Done when:** every row of the table is pinned by a test or shown in a Playwright check; full suite green.

## Job 4 (small): the picture while stepping a set's notes

Since 1026 a step to another note of the same set changes only the picked name (`sameMultisample`), so the
sampler's waveform picture still shows the note first landed on. Make the picture follow the picked note without
reloading the set: the set already holds every note's samples, so draw the picked zone's (peaks from the zone, or
a peaks list kept per zone when the set is built). Test it; no file read on the step.

## For every job

- **Shipping** (`CLAUDE.md`, "Build, test, ship"): the full suite, read whole (`textviews`, `effects2`, `idle1`,
  `app` can be slow under load: rerun alone before calling one failed), then push main, then the port
  (`scripts/build-handheld.sh`, the qemu `--smoke`), then the card's app file (merge main into the `firmware`
  branch, `scripts/build-firmware-app.sh`, copy `dist/firmware/apotheca` and `.md5` into main's `dist/firmware/`).
  A card image is needed only for a change to `os/`; when one is shipped, write its build number in
  `dist/firmware/IMAGE_BUILD` (the website reads it).
- **Say what has not run on the handheld.** The owner cannot hear-test from here; the stills, the clip tool
  (`docs/dev/videos.md`) and the bench are what the desk can show.
- **A new decision goes in its `docs/dev/` file**; `CLAUDE.md` gets only a new hard rule.
