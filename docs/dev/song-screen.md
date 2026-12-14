# The SONG screen

Mute and queued mutes, head marks, duplicating a track, solo, AT END, the mixer.
Moved here word for word from CLAUDE.md on 2026-11-24 (it had grown to 3,139 lines); CLAUDE.md is the index.

- **The cursor's edge is 3 pixels** (`SongScreen::kCursorPx`; owner, 2026-11-28: "difficult to see what cell
  you have selected, the border might have to be another pixel or 2 thicker"; it was 2). On a cell, a REPEATS
  box, a head, + TRACK and MASTER: from one pixel outside the box to one inside it. One outside is all there is
  (the columns are one pixel apart: two would stand on the neighbour's edge), so the third is inside. Four was
  weighed and left: a second pixel inside meets the cell's picture, which starts 3 in. **The copied cell's and
  scene's brass ring moved one in to make room** (`kCopiedInset` 2, it was 1): with the cursor on it, it reads
  teal, teal, teal, brass; the play line (purple, from 2 in) and the playing cell's purple edge (under the
  cursor) as before. On a head the cursor is drawn after the muted head's dark wash (its inside pixel would be
  washed) and before the marks (M / S, the mixer's, the track's colour), which stand on it. `copyscene_test`
  `testTheCursorStandsOut` (Brown, Solarized, GitHub: three teal, not four; brass inside; the neighbour's edge
  its own). Lists (the songs, the instruments) keep their 2: they are not the grid.
- **Mute is its own gate** (`SetTrackHeard`), not the track level.
- **QUEUED MUTES: SET's MUTES at NEXT BAR, a mute or solo pressed while playing lands on the next bar's
  first sample** (easywins batch 8; `SetTrackHeard` with b = 1, `Track::heardNext`, `Engine::landHeard`
  from `fireStep` at step 0 and from `stopPlaying`). AT ONCE (b = 0) is the engine as it was. Stopped,
  or told what it is already: at once, and what waited for that track is called off. **The engine says
  when nothing waits, the app does not guess**: an asking's number rides on the LAST track's command
  (c) and comes back in `heardDone()`; `Session::mutesWaiting_` goes down when the two are equal. The
  project's `muted` / `solo` say what was ASKED at once (the song file, undo's text); the SONG head
  draws the mark hollow while it waits (`muteWaits`: going on or coming off) and keeps the head as it
  still sounds (`heardNow`). A song sent again, or MUTES put back to AT ONCE, lands it at once.
  `mutes N` in settings.txt, left out at AT ONCE. Anything new that sends `SetTrackHeard` for a
  press goes through `Session::pressedMute`. Stills `song-mute-waiting`, `setup-mutes`. Its marks
  change only while the song plays, which the redraw already draws: no `idle_test` part. **One mutant
  lives**: the narrow heads' number moved aside for a WAITING mark (11 and 12 tracks) has no test.
- **A head's M or S mark is a box made to its letter** (`SongScreen::headMarkWidth`: the letter at the
  heads' own lettering, LARGE, 2 pixels clear all round; owner, 2026-11-14: in a fixed 11 by 11 the letter
  stood out of it). Where the mark would stand on the track's number (11 and 12 in the narrowest heads)
  the number is centred in the room left of it, clear of the mixer's mark. Stills `song-marks`, `-12`.
- **DUPLICATE A TRACK: L1 held on a SONG head, then R1** (easywins batch 6; `Session::duplicateTrack`,
  `doubleTrackText`). The copy goes right after its track, the tracks after a place down (their type
  memories and preset memories with them), the song sent again (`sendSong`, as a delete). **Undo keeps
  its steps: each has the track twice from then** (the step's own version), so an undo from before the
  copy puts both back to what the one was; the copy itself is not undone. **It is done on R1's LET GO
  with L1 still held**, and the App tells the screen when all four shoulders are down
  (`SongScreen::shouldersPressed`): a panic begun L1, R1 on a head copies nothing. A let go the SONG
  screen never saw copies nothing either (`update`). A cell is emptied by B and copied by a TAP of R1
  (below): nothing was added there.
- **A paste spends the copy: a cell, a scene and a bar** (owner, 2026-11-25: "I didn't like the
  retaining copy. I liked the way we had it where you copy, clipboard has it, another R1 pastes and then
  the clipboard is clear. That gives you the chance to copy something else nearby, and you don't have to
  go all the way back to the thing you originally copied."). **This reverses gesture audit G23** of the
  same morning, which read: "A copy stays after a paste: a cell, a scene and a bar ... One part into the
  next scenes cost a copy before every paste (R1 copy, move, R1 paste: 3 presses a scene, or copying the
  cell just pasted); with the copy kept it is move, R1 (2)." G23 had itself reversed "A copy clears on
  paste (scene, cell, bar)", an item of the owner's feature queue in commit e7b847d (2026-11-21), so that
  rule is back. What G23 missed, on SONG where one R1 does both jobs (it copies only when nothing is
  copied): with the copy kept, copying another cell or scene meant going back to the copied one to clear it
  first. (A bar has its own copy key, L1 + R1, which always copied afresh; it spends its copy too, for one
  rule: `drums-and-samples.md`.) So: R1 copies (the brass mark on the cell or REPEATS box); R1 elsewhere pastes on
  its let go, and the copy and its mark go (`SongScreen::pasteCellHere`, `Session::pasteScene`,
  `Session::pasteBar`, each `has = false`); the next R1 copies whatever is under the cursor. **A refusal
  or a Same pastes nothing and keeps the copy** (NO PASTE: OTHER KIND, DRUMS GO ON A DRUM TRACK, a bar
  past the cell's end; SCENE 2 IS THE SAME, BAR 2 IS THE SAME ALREADY). A bar's L1 + A with nothing
  copied says NOTHING COPIED YET and places nothing. Each paste is its own step of undo, and undo does not
  bring a spent copy back. **Kept from G23**: R1 on the copied cell or scene before a paste clears it
  ("COPY CLEARED"; a scene used to copy itself again: one meaning for both), so R1's hint says `copy` with
  nothing copied, `clear` on the copied one and `paste` elsewhere; `Session::clearSceneCopy` counts in
  `sceneCopies()`, so a panic begun with that R1 puts the copy back, as it does a copy (a cell's the same
  since the [owner-fix] review: next rule but one); and a copy moves
  with its scene through NEXT SCENE (next rule). **SONG's copy is a TAP of R1, not a drag** (the drag went
  on 2026-11-19, `docs/plans/easywins-plan.md`; CLAUDE.md and the manual said "hold R1 and drag" until
  G23). `copyscene_test` `testAPasteSpendsTheCopy`, `testTheGesture`, `testTheMarkAndHints`;
  `copybar_test` `testAPasteSpendsTheCopy` (the slice view in `testTheSlicesAndL1`, the roll in
  `testNotes`); `app_test` `testCopyingABar`.
- **A copy moves with its scene when a NEXT SCENE goes in before it** (G23 review, 2026-11-25). The cell
  copy went on any scene move (`SongScreen::scenesMoved`) and the scene copy kept its number
  (`Session::scenesMoved` moved only the playing and a recording). Short-lived copies hid it; a kept copy
  did not: copy a cell, NEXT SCENE, and R1 on the next scene copied where it should paste, and a scene's
  brass mark and R1's `clear` sat on the scene before the copied one, where R1 on the real one pasted.
  Now both follow `movedScene`, as the cursor and the playing do; SELECT + B / A taking the NEXT SCENE
  back or putting it back moves them too (the same `scenesMoved`). The copy is a snapshot, so only its
  mark's place moves. A copy whose scene falls off the end (the last, pushed off) goes
  (`sceneFallsOff`): its scene is gone and no mark could show it. A paste waiting for R1's let go
  (`cellPasteScene_`, `scenePaste_`) lands on the cell or scene R1 went down on, where it is now: before,
  the copy going called the cell's off and the scene's landed on the old number. With a paste spending
  the copy again (rule above), this still holds for a copy made before a NEXT SCENE and pasted or cleared
  after it. `copyscene_test` `testTheCopyFollowsNextScene`, `testCellCopyCleared`.
- **A panic begun with R1 on a cell takes back what that R1 did, as a scene's** ([owner-fix] review,
  2026-11-25). R1's press copies a cell (CELL COPIED, the brass mark) when nothing is copied, or clears the
  copied one; the App put back only the bar's and the scene's clipboard, and `SongScreen::Visit` carries the
  cursor, not the copy. With a paste spending the copy, the clipboard is empty after most pastes, so a panic
  begun with R1 on a cell often left a copy nobody meant, and the next R1 elsewhere pasted it. Now
  `SongScreen::rememberCellClip` keeps the cell clipboard just before each copy or clear and counts it
  (`cellCopies()`); the App notes the counts (bar, scene, cell) when R1 goes down and, at the fourth
  shoulder, takes back whichever moved (`takeBackCellCopy`, `Session::takeBackSceneCopy` /
  `takeBackBarCopy`), the clipboard as it was just before THAT R1. Not as it was when the first shoulder
  went down, as before: a paste made since (L1 held, R1 tapped on another cell) spent the copy and stays
  spent, and a copy made on purpose before the panic's R1 stays. The snapshots moved from the App (which
  copied a whole scene's clipboard at every first shoulder, the tab keys' L2 / R2 included) to the copies
  themselves. `copyscene_test testTheCellPanic`, `testAPasteSpendsTheCopy`; `copybar_test
  testTheSlicesAndL1`.
- **The owner's five of 2026-11-18** (`easy_test looks`). SONG's column word is REPEATS (`SongScreen::
  kRepeatsWord`, low in the heads' row, 10 above the first box; `kRepeatW` 38, it was 34, so the word
  fits at LARGE: the columns start 4 further right). **A lane's volume in its name's box is `kPanel2`,
  no edge where it ends** (tried 2026-11-18, confusing): panel on bg was 1.08 to 1 in BLACK; the fill
  is 1.22. The
  name's word starts at `kNameTextX`, 5 clear of the feel mark (it was 1), in the grid and the slices.
- **Solo is a tap of X on a track** (a cell or its head; owner, 2026-11-15: "I don't like the hold L1
  for solo since Y for mute is just a one tap"). It was a tap of L1, then for a day L1 HELD 400 ms
  (a tap of L1 soloed by mistake too easily); the hold, its timer and `kSoloHoldMs` are gone, and **L1
  does nothing on a track**. **X no longer hears the track on SONG** (`Session::hearTrack` is gone with
  it): a track is heard by X on its DEVICE page. The head's bar says `X solo` and R1 `instrument` again;
  the cell's bar has no room for `X solo` (20 pixels over): mute and solo are said on the head. The help
  card's X line reads "hear it (SONG: solo). Held: a step's effects, a knob's MOD" (joined with the MOD
  screens' line, 2026-11-15; it is held to the card's margin by `testTheHelpCardDrawsSel`). `app_test` `testMuteSoloAndNames`, still `song-head`.
- **The stick on a scene's REPEATS does what the D-pad does there** (gesture audit G14, 2026-11-24;
  `SongScreen::repeatStick`). **L1 held**: up / down the scene's own tempo, a beat at a time at
  `kSceneTempoPerSecond` (90, the drum grid's tempo row's), left / right its meter.
  **A held**: up / down the repeat count as before, left / right the scene's steps (16 or fewer).
  Sideways is a click at once. Since the owner's stick rule (2026-11-25: screens.md) how far it is pushed
  does not matter (the tempo and the count were squared), and what a held D-pad runs here runs at twice
  its pace (the count, the meter: 50 a second at 75%); the scene's steps, which a held D-pad does not run,
  keep their own 3 a second (`kSceneStepsPerSecond`; both were `kRepeatSidePerSecond`). **One job a push**
  (`repeatAxis_`, set afresh when A or L1 goes down). Before, L1 + the stick moved the cursor off the
  count (and so dropped `l1OnRepeat_`), and hold A read only the stick's y. `easy_test stick`.
- **START on SONG on an empty scene past the song's end loops that scene alone** (owner, 2026-12-02:
  "couldn't figure out what it was doing"). The engine plays a song from a scene past `sceneCount_` from
  scene 0 (`engine.cpp`, `if (!loopScene_ && scene_ >= sceneCount_) scene_ = 0`), so START there played
  the song's top while the cursor sat on silence. `SongScreen::playFromCursor` sends `togglePlay(false)`
  there; inside the song it is the song from there, as before (`app_test testTheScreensKnowWhereTheSongIs`).
- **AT END: a song played as a song LOOPs (as it always did) or STOPs**
  (owner, 2026-11-14; `Project::songEnd`, `kSongLoop` / `kSongStop`). In a
  song file `songend 1` among the song's own lines (`cutSong` knows it),
  **left out at LOOP**, so a looping song is written as before and an old
  program plays it round. In undo with the song (`restorePatterns`); told to
  the engine by `syncSong` (`Command::SetSongEnd`, `sentSongEnd_`, live: it
  may be switched while the song plays). **LOOP is the engine as it was, to
  the bit** (`effects_test --print` and a busy song against `main`, the
  same). STOP: the engine asks nothing early of the top at the last step
  (`playsOnce()`, as a bounce's `once_`), and on the first sample of the step
  after the last step of scene `sceneCount_` (its last time round) it stops
  exactly as `Command::Stop` does (`stopPlaying`, `songEndsNow`, checked in
  `render()` before anything of that sample). Not for a scene alone, not for
  a bounce (`once_`: it stops itself, so a STOP song bounces to the same
  file). **The engine says it stopped, the app does not guess**: it counts
  the Plays it takes (`playsTaken_`) and keeps the one that ended in
  `songEnded()`; the Session counts the Plays it sent (`playsSent_`) and
  takes `project.playing` down only when the two are equal, so a START
  pressed just after the end is never lost. The place: the PLAYS box of the
  first empty row (`SongScreen::songEndRow`, `onSongEnd`) shows a loop arrow
  (dim) or a square (brass); A switches, B puts LOOP back; that box had a
  repeat count of a scene with nothing in it, which it no longer shows.
  Tests: `tests/songend_test.cpp`; stills `song-end-loop`, `song-end-stop`.
  - **A `songend` number nobody knows is LOOP** (`songEndKind`), as an unknown
    GLIDE FROM is TOP: a later program's third choice plays round here.
  - **Where the song stops is a bar line for Catch** (`Engine::barLine`, called
    by `fireStep` and before `stopPlaying` in `render()`): a bar's end is
    marked where the next begins, and a stopped song begins none. Without it
    Catch after the end gave the bar before the last. (A Stop by hand exactly
    on a bar line still gives the bar before: as on `main`.)
  - **AT END switched during the song's LAST step asks that step again**
    (`askAgain(true)` from `SetSongEnd`, only when `playsOnce()` flips and only
    on that step): to LOOP, the top's early hits and notes are asked for (it
    is LOOP all along, to the bit, if none was due yet); to STOP, those not
    yet begun are taken back. On any other step, or told what it already is,
    nothing is asked again: a ratchet's waiting pieces would be dropped.
  - **Only Plays that went are counted** (`togglePlay`: not a Stop, not a
    Play lost to a full queue), and `playsSent_ != 0` keeps a play mark set
    by hand in the tests ("as if playing") from being taken down.
- **The mixer (owner, 2026-11-14): hold A on a track's head on SONG, or on
  MASTER (the head right of + TRACK), and UP / DOWN is LEVEL, LEFT / RIGHT PAN;
  B with A held puts both back.** A tap of A on a head still names the track:
  it acts on letting go, as on a cell, and **only if no other button was
  pressed while A was held** (`mixTurned_`) **and it was let go before the card came up**
  (`kMixCardMs`, 300 ms: `mixShown_`; owner, 2026-11-14: a look at the level opened the keyboard); while A is held on a head every
  other button but START does nothing (Y there muted the track under the
  card). **A pressed while B's delete is filling calls the delete off**, on a
  head and on a cell (`update()`), and is then no tap. `TrackData::mixDb` (whole dB from the
  usual, -40..+6) and `mixPan` (-50..50), `Project::masterDb` / `masterPan`;
  `Session::setMix(track, db, pan)` takes `kMasterTrack` and nothing else
  below zero, calls `noteEdit()` (a step of undo: `restorePatterns` puts them
  back, from the head for the master and from each track's text read).
  In a song file `mix DB PAN` on a track and `master DB PAN` among the song's
  own lines (`cutSong` knows it), each **left out at 0 0**. **0 DB is
  `kUsualTrackLevel` (0.65) exactly** (`mixGain`), and the engine's PAN is
  `panGains`: equal power, the middle exactly 1 and 1. Level and pan glide
  for `kSendGlideSeconds`; at rest in the middle a track runs the loop it
  always ran, and the master at 1 and the middle is not run at all
  (`runMaster`), so a song left alone is the same to the bit (`effects_test
  --print` the same before and after). The thrown copy of a drum hit takes
  the level's glide but not the pan (it is one sound for both sides of a bus).
  Automated since auto-reach (2026-12-02, notes-and-mods.md "Automation's reach": `recordMix`, `resetMix`, the card's
  purple). **LEVEL and PAN are on FX too** (fx-mix; owner, 2026-12-02), on the track's MIX line and the master's
  (screens.md): the same values (`Session::setMix`), and **a tap of A there opens their lane**, as on any knob.
  For a day (auto-join) Y with A held on a head opened LEVEL's lane here; the owner called it an odd combo, so **Y
  with A held on a head does nothing again** (as before auto-join: `mixer_test` pins it, and the card's bar has no
  Y). The card still turns LEVEL and PAN as it did. Stills `mixer-auto` (a written LEVEL's purple); `auto-lane-level`
  is opened from FX now. MASTER takes a column, so with 11 or 12 tracks the heads are
  42 px, their numbers held at LARGE, and DRUMS reads DRUM. Tests:
  `tests/mixer_test.cpp`; stills `song-mixer`, `song-mixer-master`, each also
  `-12`.
- **The mixer's FEEL page (owner, 2026-12-05): with A held on a SYNTH track's head, R1 turns the card to the
  track's FEEL** (HUMAN TIME, HUMAN LEVEL, LENGTHS: notes-and-mods.md) **and R1 again back to LEVEL / PAN**
  (`mixFeel_`); since 2026-12-14 R1 again goes on to the DICE page (below) and R1 once more back. On it UP / DOWN pick (`feelPick_`, kept from hold to hold; it stops at each end), LEFT / RIGHT
  set a click (OFF, 10, 25, 50, 75, 100), held at the Click pace (`runs` is `Pace::Click` there), the stick a
  click a push (`feelStick`: one way a push, at once then `stickPerSecond(Pace::Click)`; pushed already when the
  page came, nothing until let go: `feelWait_`), Y the dice (`trackFeelDice`: 0, 10 or 25 each, never at rest,
  never what it was), B all three OFF as one step of undo of its own (`feelOff`; at OFF, nothing and no step),
  the level and pan untouched. **Letting go of A closes the card; every hold opens on LEVEL / PAN** (A's press
  clears `mixFeel_`). **R1 with A held is the card's, down and up** (`mixerButton` takes it before
  `headButton`): it never arms the name keys, whichever is let go first; R1 down also makes A's let go no tap.
  On a kit's head and on MASTER R1 does nothing (`feelHere()`), and a track made a kit under the page drops
  it (`update`). Not on FX's MIX line. **The card is the same box (`kMixCardW` x `kMixCardH`)**: three rows
  `kFeelRowPitch` (19) apart, each the words and a 3 px bar `kFeelBarY` under them, the row picked a brass
  edge at the left and its name lit, an amount set brass. **The rows read TIME, LEVEL, LENGTHS**
  (`trackFeelCardName`, `lane_feel.hpp`): HUMAN TIME and 100% do not fit 120 px of the fixed small
  lettering side by side; the manual says which is which. Hints: `R1 feel` on a synth track's LEVEL / PAN
  (not on a kit's or MASTER's), and on the page `UP / DOWN pick`, `LEFT / RIGHT set`, `Y dice`, `B all off`,
  `R1 mix`. **The head's brass square is still level and pan only**: a feel is not "not at its usual level
  or pan", and widening it would make the square mean two things. Tests: `tests/trackfeelapp_test.cpp`;
  still `song-mixer-feel`. (Its R1 hint reads `dice page` since the DICE page came.)
- **The mixer's DICE page (2026-12-14, docs/plans/marbles-plan.md): R1 from FEEL turns the card to the track's
  DICE** (melody dice: notes-and-mods.md) **and R1 once more back to LEVEL / PAN** (`mixDice_`; R1 goes LEVEL /
  PAN, FEEL, DICE and round; the three are one card, and two pages of R1 were the owner's FEEL call; the third
  is open to the owner). FEEL's keys exactly (`onPage()`: the Click pace, `feelStick`, `pageTurn`), on five rows
  (`dicePick_`, kept from hold to hold, stopping at each end): SPREAD, BIAS, STEPS, DEJA VU, LENGTH, each a
  click list that stops at its ends (`dice_page.hpp`, `diceStep`). **Y is a new roll** (`diceNewRoll`: another
  seed, never the one it had; the five as they are; says NEW ROLL), **B all five usual** as one step of undo
  of its own (`diceOff`; the seed kept; usual already, nothing). **The first turn of a track's dice gives it a
  seed of its own** (`diceFirstSeed`): the seed alone says the rolls (not the track's number), so two tracks
  turned on apart roll apart, a duplicate plays its source's notes, and a track moved plays as it did. **The
  card is taller on this page** (`kDiceCardH`: five rows at `kFeelRowPitch`): each row the words, its value
  (brass away from usual: `diceRowSet`) and a 3 px bar: SPREAD, DEJA VU and LENGTH filled to their amount
  (DEJA VU's middle, LOOP, marked), BIAS from the middle out, STEPS to the share of the twelve keys it lets in
  in the song's scale. **STEPS reads 2 NOTES for the root and fifth**: ROOT 5TH beside STEPS was 3 px over the
  card's 120 (`diceapp_test testTheCardDrawn` measures every row's widest). Values: SPREAD and DEJA VU the six
  amounts (DEJA VU's 50 reads LOOP), BIAS MIDDLE / DOWN n / UP n, LENGTH a number. Hints `UP / DOWN pick`,
  `LEFT / RIGHT set`, `Y new roll`, `B usual`, `R1 mix`. Tests: `tests/diceapp_test.cpp`; still
  `song-mixer-dice`.
- **Hold B on a track deletes the track B went down on** (gesture audit G02, 2026-11-24). It was tied to
  nothing: the D-pad and the stick still moved the cursor, and `removeTrack(column_)` took whichever
  track the cursor was on when the bar filled (hold on track 3, RIGHT at 1.9 s, track 4 went, for good).
  Now `armTrackHold()` keeps the place (`trackHoldColumn_`, `trackHoldScene_`, as the scene hold keeps
  `sceneHoldScene_`); `update()` calls it off when the cursor leaves it (`atTrackHold`: the stick moves
  with no press), and **any other press calls it off at the top of `onButton`**, as on FX (A's press
  included: `deleteCalledOff` is what makes that A no tap, on a head and on a cell; it was
  `trackHold_ && input.held(B)` read after `update()` had cancelled). **The place includes the head**
  (`trackHoldOnHead_`, review of G02, 2026-11-25): the stick's DOWN leaves a head with no press and
  changes neither column nor scene, so a hold armed on a head was kept, and a quick let go then emptied
  the cell under it (a tap on a head empties nothing). **A tap of B now empties the cell on its LET
  GO**, and only if the bar never began to fill (`trackHoldPart_` still 0): once the bar shows, a hold
  let go of or called off changes nothing, the cell neither (it was emptied on the press, a step of undo
  even when the delete was given up). **Before the bar shows, B was a tap however the hold ends**
  (`dropTrackHold(tap)`, review of G02, 2026-11-25): its let go, the cursor leaving (the D-pad, the
  stick), any other press, a tab (`callOffDelete`) each empty the cell B went down on first. Calling it
  off with nothing done dropped fast taps: B, DOWN, B, DOWN down a column with two thumbs puts the next
  press down before B comes up, and every empty was lost without a sign. B's let go is read before the
  REPEATS box's, so the stick's LEFT off the first track in the same frame keeps the tap. **A is the exception**: A
  pressed in the quiet half second calls the delete off and keeps the cell (`mixer_test` pins it; the
  owner's "A pressed while B's delete is filling calls the delete off", 2026-11-14). House precedent: the KIT EDIT box's B acts on its let go because hold
  B is live there too (`drums-and-samples.md`). The 2 s length with its quiet 0.5 s is unchanged (the
  audit's optional 1.5 s was not part of this batch). The REPEATS hold was left alone: its tap already
  acts on the let go and it has no quiet wait to tell a tap from a hold. **A tab turned and turned
  back with B held** (L2 / R2 are a press the screen never sees) resumed the timer, and the track went
  the moment SONG was back: the App now calls `callOffDelete()` every frame another screen is up, as it
  calls `FxScreen::callOff()`. FX's own hold B has the same gap and was left (not this batch).
  Tests: `app_test` `testTheTrackHoldStaysOnItsTrack`, `mixer_test` `testOtherButtonsWithA`.
- **START plays and stops with SONG's lists open** (the list of songs and the list of instruments;
  gesture audit G39, 2026-11-24): both returned before START's handler, though the help card lists
  START under ON EVERY SCREEN and the recordings lists already passed it. `playFromCursor()`, guarded by
  SELECT not held (SEL + START quits, in `main.cpp`). In the song list it comes after `bHeld_ = false`,
  so it calls a song's delete off, as any press does. The update notice stays modal on purpose
  (`manual.md`: "Nothing else responds until it is answered"). Tests: `app_test`
  `testStartWithTheSongListsOpen`, `save_test`.
- **SELECT + Y on SONG is NEXT SCENE of the scene under the cursor** (gesture audit G03, 2026-11-24;
  `songs-and-undo.md` has the rest): a cell's row or its REPEATS box (`sceneUnderCursor`); off the scenes
  (a head, + TRACK, MASTER) the scene being worked on, as on the other tabs. The cursor goes onto the
  copy (`scenesMoved`). It used to fall through to the screen's Y and mute the track. **Y alone still
  mutes** (owner, 2026-11-15: "Y for mute is just a one tap"). In the open song list SELECT + Y is still
  the list's (save a rev): the App leaves that one to the screen. SELECT + L2 / R2 here is the length of
  the same scene. The App calls `selectWasUsed()`, or SELECT let go would open the song list.
- **SONG opens on the cell being worked on; a tab off SONG takes the cell its cursor was moved to** (gesture
  audit G46, 2026-11-25; `App::showTab`, `SongScreen::openOnWorkingCell`, `movedToCell`). The tabs only changed
  `session.view`, and nothing ever put SONG's cursor on `project.track` / `scene`, so R2 x 3 with the cursor on
  track 5 showed track 2's effects. Now every way the PLAYER opens SONG (L2 / R2, SELECT's tap) puts the cursor
  on that cell, not moved (`movedThisVisit_`; L3 opened on MASTER until 2026-12-05, when it became RECORD).
  A direction or the stick on the grid (`moveCursor`) or `moveCursorTo` (a track added, copied or deleted; the
  tests) is a move. A tab off SONG (L2 to SET too, since the tabs go round: SET's TRACK NAME is that track's)
  takes the cursor's cell if the cursor was moved this visit and is on a CELL (not a head, REPEATS, + TRACK or
  MASTER): track, scene and bar 1, as a tap of A; where that is the cell worked on already (away and back) its
  bar is kept. **A flag, not "is it where it opened"**: START on another scene's cell makes that scene the one
  worked on (`playFromCursor`), and the cursor brought back to where it opened must still take its cell (a first
  try compared places and showed START's scene). Other ways off SONG are their own: A on a cell, R1 on a head
  (TRACK NAME, and back), the panic.
  - **Kept**: FX and MOD's L1 / R1 step the track (owner, 2026-11-14): a look at SONG and back keeps the track
    stepped to, since SONG opens on it. **Solo is a tap of X** (owner, 2026-11-15) and Y mutes: on a track's
    HEAD neither moves the edit; **on a CELL of another track the trip is a move**, and R2 then opens that
    track. That is the audit's named trade-off, accepted with the brief; the bar's mute and solo are said on the
    head, so the head is the usual place.
  - **The panic puts all of it back**: the scene and the bar besides the track (`App::sceneBeforeShoulders_`,
    `barBeforeShoulders_`: R2 first may have taken a cell), and SONG's cursor and where it opened
    (`SongScreen::Visit`, `visit()` / `putBack`: L2 or R2 on the way may have opened SONG and moved it). Tests:
    `app_test` `testSongOpensOnTheCellWorkedOn`. Its first panic case (R2 first) reopens SONG on the very cell
    the cursor was on, so only the `moved` flag was pinned; since the A5 review (2026-11-25) three more start
    where reopening moves the cursor (L2 to SET, R2 back to SONG on the cell worked on, L1, R1): from a track's
    head, from REPEATS a page down (the scene, the column and the first scene shown) and from MASTER. Each of
    `putBack`'s five places is now pinned by one of them.

## The layout: "+", MASTER and the rows (owner, 2026-12-05)

"can we win back some real estate on the SONG page by removing the word TRACK from the '+ TRACK'? would be nice to
make that screen have bigger cells when possible. also you only have to show the next available row", then "that
master button doesn't have to be so big as well".

- **"+" is a column of its own, 30 wide** (`kAddW`); **MASTER is at most 66** (`kMasterW`, its word fits) and never
  wider than a track's column. The tracks share what is left (`columnWidth`, `masterWidth`). DELETING fits whole up
  to five tracks now (four before; `textsize_test` `kLastWholeWord`).
- **The rows shown** (`rowsShown`): the song's scenes (`Project::sceneCount`, the last in use and those above it),
  the next free row (where AT END stands), and the cursor's row if it went further. Nothing below. **Fewer than
  eight are taller**: eight rows' height shared, at most twice a row's (`rowH`: 3 or 4 rows are 88 high, 8 are 44).
  `keepInView` (every update, and on each cursor move) keeps the cursor in view and leaves no empty rows hanging
  below the last, so back up where every row fits the list shows from the top.
- Tests read the boxes (`cellBox`, `repeatBox`, `headRect`), not numbers: `app_test`, `mixer_test`, `songend_test`
  (the row past the end is no longer drawn), `nextscene_test`.

## An empty cell's length (owner, 2026-12-05)

- With an empty cell's bar lines gone (2026-12-04), its length showed nowhere outside the grids: "there is no way to
  tell how many bars it has unless you click into it". **An empty cell longer than a bar now says it in its middle,
  dim, in the fixed small lettering**: `2 BARS`, or the number alone where the column is too narrow (twelve tracks).
- **One bar says nothing** (it is the usual: a "1" in every blank cell would be noise), and **a cell with something
  in it says nothing** (the corner count hid the notes: owner, 2026-11-14; its picture shows the passes).
- `SongScreen::drawCell` (it takes the fonts now). `copyscene_test` `testEmptyCellBars`: the words, the count
  following the length, one bar blank, a full cell blank, twelve tracks the number alone inside its own cell.
  Three mutants killed (no `> 1`, no `empty`, no narrow fallback).
