# BACKUP and RESTORE on the WiFi page

Planned 2026-12-01 (road map item 14, `docs/dev/next.md`). The owner (2026-11-28): "a backup and restore utility for
the webpage in the event the user wants to restore their previous sample data or something ... easy access to a
tool that can do all of that for them instead of doing it manually and missing something." After a freeze and
several card reflashes that week, it is what stands between a player and lost work.

Read first: `CLAUDE.md` (house rules, shipping), `docs/dev/wifi-and-bounce.md` (the WiFi page, its server, renames),
`docs/dev/drums-and-samples.md` ("The memory guard"; names and the two folder levels), `docs/dev/files.md`
(song files, presets, kits, settings.txt). **Nothing here has run on the handheld.**

**State (2026-12-01): batches 0 to 5 are done** (BACK UP on branch `backup`, RESTORE on branch `restore`): both work on
the desk and in Chromium. Batch 6 (the review and the handheld check list) is the owner's.

## What a player gets

On the WiFi page, one new box beside SEND TO THE HANDHELD:

- **BACK UP**: one button. The browser downloads one file, `apotheca-backup-2026-12-01-build1104.tar`, holding
  everything that is the player's on the card. Before it starts the box says what is in it and how big
  (`412 recordings, 23 songs, 61 presets: 1.8 GB`), with one tick box: **include bounces** (they can be the
  biggest part; off by default; the owner's call, below).
- **RESTORE**: choose a backup file. The page reads it **in the browser** and shows what it holds, per kind, and what
  it would do to the card: `NEW 120`, `SAME 290` (already on the card, nothing to do), `DIFFERENT 2` (a file of that
  name is on the card and is not the same). The player ticks the kinds to put back (all of them by default) and
  says what to do with DIFFERENT: **keep the card's** (the default), **replace** (said in red: the card's version
  is gone, it cannot be undone), or **keep both** (the backup's comes in as `name (2)`). Then RESTORE sends only
  the files that need sending, through the uploads the page already makes, and the list of what was done fills in
  as they go.

Nothing is overwritten without the player choosing it, nothing is deleted from the card, and a restore stopped
half way (the page closed, WiFi lost) leaves a card that is simply part restored: every file either came in whole
or did not come in.

## What is in a backup

The `apotheca` folder on the card (the program's folder: `/data/apotheca` on the card image, the port's folder on
a stock firmware), these parts only:

| Part | Folder or file | In by default |
| --- | --- | --- |
| Recordings | `samples/` (two folder levels, empty folders too) | yes |
| Songs and their revs | `songs/` (`*.song`, `<song>.<n>.rev`) | yes |
| Presets and kits | `presets/` (sound presets, `kit N.kit`) | yes |
| Chord packs | `chords/` (only the player's own: the shipped ones are in the program) | yes |
| Settings | `settings.txt`, `volume.txt` | yes |
| Bounces | `bounces/` (WAV and MIDI) | **no** (tick box) |

(As built, after the survey below: `samples/` holds the handheld's own `catches/`, `recorded/`, `bounces/` (TRACK
TO SAMPLES) and `frozen/` folders too, so those are in by default whatever the tick box says. `songs/` is its
`.song` and `.rev` files only: not `last.txt`, `renames-owed.txt` (finished before the walk) or `deleted/`.
`presets/` is every synth's own ending, `.sampler` and `.kit`; an old `.twin` or `.qmod` is unlisted and left out.
`chords/` leaves out a file that is a shipped pack's exact copy, by content, not by name.)

Never in it: the program and its update files (`apotheca`, `apotheca.new`, `.old`), `controls.txt` (the buttons
belong to one handheld: a backup put on another would mis-map them), `logs/`, `.cache/`, anything hidden
(`.`-names), and any file the page could not have sent itself (a name `sampleNameOk` / `safeFileName` refuse).
**The batch 0 survey checks this list against the real folder on the card image and the port** (`main.cpp`'s
folders: `samples`, `songs`, `presets`, `bounces`, `chords`, `logs`) and against what the program writes beside
itself that a player would miss (anything new since this plan: freeze's files, PADS's, per-step locks).

Also never in it (found by the survey): the card image's `wifi/networks.conf` (saved networks WITH their passwords:
**owner, 2026-12-01: never in a backup, and a restore never writes them even if a tar holds them**; pinned by
`backup_test never` and `transfer_test`; a reflashed card must join WiFi on the handheld to reach the page anyway),
`power.txt`, `gpu-off` and `sound-card` (one handheld's own overrides, written by hand), `licences/`, the lettering,
`system-version`, `apotheca.log` and the port's `device-info.log`.

Inside the tar the paths are the card's own (`samples/MULTISAMPLES/JupiPoly/Jupi A1.wav`), under one folder
`apotheca-backup/`, plus a first entry `apotheca-backup/BACKUP.txt`: the build, the date, and the counts, in plain
words, so a person who opens the file on a computer knows what it is.

## Why a tar, and the browser does the restore

- **The download is a tar, written as it is sent.** A tar's header carries each file's size before its bytes, so
  the handheld can stream file after file without knowing the whole, without a checksum pass, and with nothing
  held in memory but one block (the memory guard: never hold a file whole). A .zip needs a CRC per file, which
  means reading every recording twice from the card, or a format the restore could not read as it streams.
  Every Mac opens a .tar (Archive Utility), Windows 11 does, Linux does. ustar's 8 GB a file is far over any
  recording (a recording is read to its first 20 s); use GNU long names or pax headers for paths over 100 bytes
  (two folders and a 60-letter name can reach it). Zip is the alternative if the owner wants it (below).
- **The restore runs in the browser.** The page reads the chosen tar with the File API (`File.slice`, a block at a
  time: a multi-GB file is never in the browser's memory whole), lists it, compares with `/list` (names and sizes
  it already has; a SAME check by size and, where sizes match, a hash of the bytes only if the page can get one
  cheaply: decide in batch 3), and sends each chosen file through the page's existing upload path, one at a time,
  with its folder. So the handheld needs **no tar reader, no staging folder, and no new place to fill the card**;
  every file it takes is checked exactly as a dropped file is (`safeSamplePath`, `wavSize`, the memory guard's
  503, the 30 MB cap), and a song comes in as a song upload does (`songs.lock`).
- What the existing uploads do not take yet (presets, kits, settings, chord packs beside songs, revs, empty
  folders, bounces) gets its endpoint in batch 4, each with the same checks as its kind's file on the card.

## The handheld side

- **The WiFi server's thread never touches the `Project`** (CLAUDE.md). A backup only reads files. Before it starts,
  the app thread must have written what is owed: the open song and settings (`keepSettingsNow`, the song's own
  save). Find how the page's other actions get the app thread to act (the update, renames) and use that: the
  server asks, the app saves at its next pass, the server waits for the answer (with a limit), then streams.
- Songs are read under `songs.lock`, file by file (as uploads and deletes take it), never held for the whole
  backup: the player can keep working while a big backup goes out.
- A file that changes or vanishes during the backup: send what was read, or skip it and say so in BACKUP.txt's
  last lines (a tar cannot change a header already sent: if a file shrinks, pad; if it grows, send the size first
  read). Decide and test.
- **Cost:** reading the card is the limit. Measure a 1 GB backup on the desk, and give the handheld estimate from
  `measured.md`; the audio thread must not notice (`late_blocks` / `sound.log` stays quiet during a backup on the
  handheld: the owner's check).
- The handheld's screen says nothing new, or one line on the WiFi page row (`SENDING BACKUP 40%`): decide with the
  hint and redraw rules (a thing that moves by itself says so to the redraw).

## Batch 0: the survey (done 2026-12-01)

**What is in the program's folder, and who writes it.**

| On the card | Written by | In a backup |
| --- | --- | --- |
| `samples/` (two levels; `catches`, `recorded`, `bounces`, `frozen` inside) | main.cpp:565-567, session_samples.cpp:36-37, session.hpp:57-58 | yes: WAVs `safeSamplePath` takes, every folder `plainName(24)` takes, empty ones too |
| `songs/*.song`, `*.N.rev`, `last.txt`, `renames-owed.txt`, `deleted/` | main.cpp:589-594, session_songs.cpp:110, 121, 170, 596; song_file.cpp:1696 | `.song` and `.rev` only |
| `presets/` (synth presets, `.sampler`, `kit N.kit`) | main.cpp:579, session_synth.cpp:329, sampler_presets.cpp:176, kits.cpp:157 | yes |
| `chords/` (the card image and the port COPY the shipped packs there) | firmware `apotheca-start`:53-54, build-handheld.sh:120-121 | the player's own only (`isShippedPackCopy`) |
| `settings.txt`, `volume.txt` | session_songs.cpp:323, 327 (card image: `settings-first.txt` when none, `apotheca-start`:81) | yes |
| `controls.txt` | main.cpp:437, 759 | **never** |
| `bounces/` (`.wav`, `.mid`; `.wav.part` while one is made) | main.cpp:578, bounce.cpp:331, 574 | only when ticked |
| `logs/` (crash.txt, heartbeat, sound.log, battery.log, apotheca-start.log, wifi.log, off.log) | main.cpp:570-575, firmware scripts | never |
| `apotheca`, `.new`, `.old`, `.part`, `.pending`, `update-trying`, `apotheca.log` | the launchers, transfer.cpp (`/update/apotheca`) | never |
| `wifi/networks.conf`, `power.txt`, `gpu-off`, `sound-card` | firmware `apotheca-wifi`:35, `run`:10-24, 103 | never (above) |
| `licences/`, `routed-gothic-narrow.ttf`, `system-version` | firmware `apotheca-start`:51-56, the port's zip | never |

Track FREEZE (app/freeze.cpp) writes into `samples/frozen/` (so it is in); PADS and per-step locks are lines in the
song file (nothing beside it); the heartbeat is in `logs/`. **A frozen file can pass the page's 30 MB upload cap**
(a whole song, stereo): batch 4 must take it some other way, or say it is left out.

**How the server answers** (`Transfer::serve`, transfer.cpp:1462; `Transfer::answer`, 1509): one thread, one
connection at a time, each answer short (`requestMs`, 2 minutes, for a whole request). A backup takes minutes, so
**it is handed to a thread of its own** (`handedOff_`, `backupThread_`; `sendBackup`, 1313): the server goes back
to the door at once; one backup at a time (a second is 409); `stop` shuts its connection and joins it, never
waiting on a browser (`backupConnection_` under `servingMutex_`). Its connection waits a minute for a browser that
stops reading (a save-as box), not five seconds.

**How the app thread is asked to save**: nothing on the page waited for the app thread before; its other actions
are counters and queues the app reads in `Session::update` (`updatesArrived`, `takeChanges`, the designer's
`take`). So a handshake was added: the backup's thread raises `Transfer::saveAsked`; `Session::update`
(session.cpp:493) runs `followNow` (what a rename owes the shut songs), `saveNow` and `keepSettingsNow`, then
`savedFor(that number)`; the backup waits `saveWaitMs` (10 s) at most, then goes on and BACKUP.txt says the
handheld did not answer. **`songs.lock`** (`Transfer::songFiles`) is held by `saveNow` (session_songs.cpp:109),
the followers and the page's song writes; the backup takes it to OPEN each song, and lets go once it is open (every
song is written as a new file renamed over: the open file is whole), so a slow browser never holds the autosave.

**Where the plan was wrong**:
- **No recording's path passes ustar's 100 bytes**: `sampleNameOk` holds the whole name to 63 letters, so the
  longest is `apotheca-backup/samples/` + 63 + `.wav`, 91 bytes. A pax header is still written for any path past
  100 bytes, and for any name past plain ASCII (that is what makes a UTF-8 name read the same everywhere).
- **"Say so in BACKUP.txt's last lines"** cannot be done with a `Content-Length` and BACKUP.txt first: it has
  gone before a file changes. So the LAST entry, **`CHANGED.txt`, is always there and always 1024 bytes**, naming
  what changed while it was sent ("Nothing changed..." otherwise). A file that GREW is sent cut to the size the
  walk found; one that SHRANK or went is padded with zero bytes. **Batch 3 reads CHANGED.txt and does not restore
  the files it names.** The songs and the small files go first, a moment after the save, so the window for them
  is short.
- **One line on the WiFi row has no bar**: with the page's name and address on the row, the bar between them was a
  dot at XL. The words alone: `SENDING BACKUP 40%`, in place of the address said beside the name.

## Batches

0. **Survey and the owner's calls** (no code). The exact contents list above against the card; the server's request
   handling (where a long download fits: today's answers are short, `Transfer::answer`); how the app thread is asked
   to save; the page's upload path and its limits. Write the calls below into this plan with the owner's answers.
1. **The tar writer** (plain C++, no SDL, `app/backup.hpp/.cpp`): ustar with long names, streamed through a
   callback in blocks, the file list made from the folder walk with the rules above. Tests: a round trip read back
   by `tar -t`/`tar -x` on the desk (bytes equal), long and UTF-8 names, empty folders, a file that grows or shrinks
   mid-read, the memory bound (no allocation the size of a file), the excluded names. Mutation testing.
   **Done 2026-12-01.** ustar with pax `x` headers (not GNU `L`: pax is the standard and its names are UTF-8; GNU
   tar 1.35 and libarchive 3.7, bsdtar's library, read the test's tars to the same bytes). `backup_test`:
   round trip by `tar -x` (and `bsdtar` where installed), long and UTF-8 names, empty folders, every exclusion,
   grow / shrink / gone / one byte short, the one buffer (every `new` counted: 64 KB the largest, the same total
   for 4 MB and 40 MB), the songs' lock let go once open, stopping. Left untested: the 8 GB cap (`kLargest`).
2. **The download**: `GET /<pin>/backup?bounces=0|1&name=...` streams the tar (chunked, or with the size computed
   first: the sizes are known from the walk, so `Content-Length` is possible: prefer it, browsers show progress),
   after the save handshake. `GET /<pin>/backup/plan` returns the counts and size for the box. The page's box and
   button. Tests in `transfer_test` (a real request, the tar read back) and a Playwright check of the box.
   **Done 2026-12-01**: `GET /PIN/backup/plan?bounces=0|1` (JSON: each kind's files and bytes, folders, left out,
   the tar's bytes, the build, what the bounces would add) and `GET /PIN/backup?bounces=0|1&date=YYYY-MM-DD`
   (`Content-Length`, `Content-Disposition: attachment; filename="apotheca-backup-<date>-build<N>.tar"`), on a
   thread of its own after the save handshake. `transfer_test` `testTheBackup` (the plan, the tar read back, every
   refusal, the page answered while a slow browser reads, 409, `stop` mid-backup) and
   `testTheBackupHasWhatIsOwed`. The box tried in Chromium with Playwright (made-up `/list` and `/backup/plan`).
   The WiFi row's `SENDING BACKUP 40%`: still `setup-backup`, an `idle_test` part. 49 mutants on batches 1 and
   2: 48 killed, one equivalent (a guard the walk already made: the code taken out). **Desk: 1 GB in 0.5 to 0.9 s
   from the page cache; the busiest song beside it had no late block (0 of 3750, worst 4.35 ms against 3.96
   alone). The handheld: not run** (its card and WiFi set the pace: a guess of 3 to 8 minutes a GB).
3. **The restore reader in the page**: read the tar a block at a time, list, compare with `/list`, show the table
   (NEW / SAME / DIFFERENT per kind), the choices. A node test of the reader (where node exists) on tars made by
   batch 1, and on one made by the desk's own `tar` (so a backup re-packed on a computer still restores).
   **Done 2026-12-01.** The reader reads headers only (`File.slice`, 512 bytes each); compared with a new
   `GET /restore/card` (the backup walk's own list, bounces too) rather than `/list`, which knows only recordings,
   songs, chord packs and bounces. SAME is size plus CRC-32 (`GET /restore/sum`, read on the server's thread), asked
   only where sizes match. Every kind ticked, bounces too; settings sent when ticked whatever the DIFFERENT choice.
   `wifirestore` (node) reads the handheld's tars and GNU tar's gnu, pax and ustar re-packs to the same bytes.
   Details: wifi-and-bounce.md, "RESTORE".
4. **The restore's uploads**: the missing endpoints (presets, kits, settings, revs, empty folders, bounces), each with
   its kind's checks; KEEP BOTH's `(2)` names inside the name rules; REPLACE through the same path a dropped file
   with that name takes today (decide: is that allowed for songs, revs, settings?). Settings restored take effect
   as if set on SET (the app thread reads them; the WiFi thread never sets them). Tests per kind.
   **Done 2026-12-01.** One endpoint for every kind (`PUT /restore/PATH`, `X-Restore: new|replace`), not the page's
   upload path: that one writes in place, holds the file whole and caps at 30 MB. REPLACE is allowed for every kind
   but the open song (409); songs and revs under `songs.lock`. Each file goes to `NAME.restore.part` a block at a time
   and is renamed once whole and checked; NEW never writes over (checked before the body and again before the rename,
   any case). A recording or a bounce up to 2 GB streams (a frozen track); the card's room is checked. Settings go to
   the app thread (`takeSettings`, `Session::applySettings`). The handheld sees songs (an open song list too),
   recordings, folders, presets and kits, chord packs at once. `transfer_test` `testTheRestore`,
   `testTheRestoreReachesTheHandheld`.
5. **Docs**: the manual's WiFi section (BACK UP, RESTORE, what is in a backup and what is not, the buttons not
   being in it), INSTALL.md's "back up the apotheca folder before a new card image" becomes "BACK UP on the WiFi
   page", `docs/dev/wifi-and-bounce.md` (the decisions), the road map.
   **Done 2026-12-01** (the manual's BACK UP and RESTORE, its script table, INSTALL.md's step 3, wifi-and-bounce.md,
   next.md).

**What batches 3 to 5 learned**:
- `/list` was not enough to compare with: it has no presets, kits, revs, settings or folders, and leaves out what a
  backup holds by other rules. The card's side is the backup walk itself (`restoreParts`: `backupParts` with every
  chord pack, since a shipped pack's copy still takes its name).
- With owner's call 4 (DIFFERENT: keep the card's) applied to settings, call 3 (settings restored by default) could
  never happen on a fresh card, whose settings.txt is always there and always different. Settings ticked are sent
  whatever the choice: **open to the owner**.
- A desk's tar has an entry for each part's own folder (`songs/`, `presets/`): read as nothing, not as refused.
- The song list on the handheld was read only when opened; a song sent from the page never showed in an open list.
  It does now (`Session::songsArrived`), for a song sent the old way too.
- Mutants: 23 on the page's reader and jobs (all killed by `wifirestore`), 60 on the server, the session and the song
  list (59 killed; one equivalent: `dropMade` after a folder restore's `foldersMade` fails, which cannot fail once it
  has made the outer folder, but for a race; kept as the guard every other path has).
- Untested: the card's 507 (a full card cannot be made on the desk), STOP pressed in a real browser (the cut-off is
  tested on the server), Safari and Firefox, the handheld (its card read for the SAME check and its WiFi set the
  pace: not timed).
6. **Review and the handheld check list** for the owner: a backup of the real card, opened on the Mac; a restore onto
   a freshly flashed card; a restore with DIFFERENT files; WiFi dropped half way.

Each batch: the full suite read whole, mutation testing, no push of a half batch; ship when 2 (backup alone is
already useful) and again when 4 is done.

## The owner's calls (batch 0)

**Answered 2026-12-01: every recommendation taken** ("Tar works", "Concur", "That's fine").

| # | Question | Taken |
| --- | --- | --- |
| 1 | .tar or .zip | **.tar** (streams; opens on a Mac with a double click). Zip only if Windows players matter more than the cost |
| 2 | Bounces in by default | **No**, a tick box |
| 3 | Settings restored by default | **Yes**, but not `controls.txt`, never |
| 4 | A DIFFERENT file's default | **Keep the card's**; REPLACE and KEEP BOTH chosen by hand |
| 5 | The file's name | `apotheca-backup-<date>-build<N>.tar`, the date from the browser (the handheld's clock may be wrong) |
| 6 | Anything on the handheld's own screen | One line on the WiFi page row while a backup goes out; no new SET row |

## Not in this plan

Backups to the card itself (a second copy on the same card protects nothing from a reflash), backups on a timer,
and a restore from the handheld without a computer. Each could follow if the owner asks.
