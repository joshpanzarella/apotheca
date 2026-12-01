# BACKUP and RESTORE on the WiFi page

Planned 2026-12-01 (road map item 14, `docs/dev/next.md`). The owner (2026-11-28): "a backup and restore utility for
the webpage in the event the user wants to restore their previous sample data or something ... easy access to a
tool that can do all of that for them instead of doing it manually and missing something." After a freeze and
several card reflashes that week, it is what stands between a player and lost work.

Read first: `CLAUDE.md` (house rules, shipping), `docs/dev/wifi-and-bounce.md` (the WiFi page, its server, renames),
`docs/dev/drums-and-samples.md` ("The memory guard"; names and the two folder levels), `docs/dev/files.md`
(song files, presets, kits, settings.txt). **Nothing here has run on the handheld.**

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

Never in it: the program and its update files (`apotheca`, `apotheca.new`, `.old`), `controls.txt` (the buttons
belong to one handheld: a backup put on another would mis-map them), `logs/`, `.cache/`, anything hidden
(`.`-names), and any file the page could not have sent itself (a name `sampleNameOk` / `safeFileName` refuse).
**The batch 0 survey checks this list against the real folder on the card image and the port** (`main.cpp`'s
folders: `samples`, `songs`, `presets`, `bounces`, `chords`, `logs`) and against what the program writes beside
itself that a player would miss (anything new since this plan: freeze's files, PADS's, per-step locks).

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

## Batches

0. **Survey and the owner's calls** (no code). The exact contents list above against the card; the server's request
   handling (where a long download fits: today's answers are short, `Transfer::answer`); how the app thread is asked
   to save; the page's upload path and its limits. Write the calls below into this plan with the owner's answers.
1. **The tar writer** (plain C++, no SDL, `app/backup.hpp/.cpp`): ustar with long names, streamed through a
   callback in blocks, the file list made from the folder walk with the rules above. Tests: a round trip read back
   by `tar -t`/`tar -x` on the desk (bytes equal), long and UTF-8 names, empty folders, a file that grows or shrinks
   mid-read, the memory bound (no allocation the size of a file), the excluded names. Mutation testing.
2. **The download**: `GET /<pin>/backup?bounces=0|1&name=...` streams the tar (chunked, or with the size computed
   first: the sizes are known from the walk, so `Content-Length` is possible: prefer it, browsers show progress),
   after the save handshake. `GET /<pin>/backup/plan` returns the counts and size for the box. The page's box and
   button. Tests in `transfer_test` (a real request, the tar read back) and a Playwright check of the box.
3. **The restore reader in the page**: read the tar a block at a time, list, compare with `/list`, show the table
   (NEW / SAME / DIFFERENT per kind), the choices. A node test of the reader (where node exists) on tars made by
   batch 1, and on one made by the desk's own `tar` (so a backup re-packed on a computer still restores).
4. **The restore's uploads**: the missing endpoints (presets, kits, settings, revs, empty folders, bounces), each with
   its kind's checks; KEEP BOTH's `(2)` names inside the name rules; REPLACE through the same path a dropped file
   with that name takes today (decide: is that allowed for songs, revs, settings?). Settings restored take effect
   as if set on SET (the app thread reads them; the WiFi thread never sets them). Tests per kind.
5. **Docs**: the manual's WiFi section (BACK UP, RESTORE, what is in a backup and what is not, the buttons not
   being in it), INSTALL.md's "back up the apotheca folder before a new card image" becomes "BACK UP on the WiFi
   page", `docs/dev/wifi-and-bounce.md` (the decisions), the road map.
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
