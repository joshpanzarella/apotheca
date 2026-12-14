# Notes, chords, glides and MODs

Note and chord effects, glides and GLIDE FROM, MODs in the song and on the knobs, the MOD tab.
Moved here word for word from CLAUDE.md on 2026-11-24 (it had grown to 3,139 lines); CLAUDE.md is the index.

- **An `Engine` is 1.4 MB: a test does not stand many on the stack.** `engine_test`'s
  `testNudgeMovesAHitOffTheGrid` had six in one frame, 8.37 MB of the 8 MB there is, with 20 KB
  to spare by luck; an Engine a kilobyte bigger (FEEL) and it crashed one run in three, before
  `main` printed anything. Five of them are on the heap now. `testLaneLevel` has five (6.98 MB).
- **Note effects are two bytes on a note** (`NoteEvent::ratchet`, `glide`; a
  chord has `ratchet`, `glide` and its own five, next rule). They reach the engine in `Command::e` (low byte
  the ratchet, +256 a glide, and `glide << 11` for a length other than half a
  step, above THROW's two bits). In a song file: `notefx STEP KEY RATCHET
  GLIDE` and `chordfx STEP RATCHET [THROW] [GLIDE]`, each after its note.
- **Chord effects are a `ChordPlay` on a chord** (owner, 2026-11-12;
  `ChordEvent::play`, `engine/include/apotheca/chord_rule.hpp`): STRUM (0 off,
  1 STRUM, 2 WIDE STRUM, 3 / 4 / 5 an arpeggio at a quarter, half and one
  step), ORDER (0 UP, 1 DOWN, 2 UP-DOWN, 3 RANDOM), and HUMAN TIME, HUMAN
  LEVEL and LENGTHS as percentages. The numbers are in songs: appended. The
  top figures are named constants there (`kHumanTimeMs` 12, `kHumanLevelMost`
  0.15, `kLengthsMost` 0.5, `kStrumMs` 9, `kWideStrumMs` 26).
  - **The engine does not know chords; each note says which key of its chord
    it is.** `NotePattern::render` fills `play.index` and `play.count`; they
    go in `Command::play` (SetNote) and `TrackImage::Note::play`. Anything
    new that writes chord notes out goes through `render`.
  - **A chord with nothing set takes the path it always did**
    (`play.atRest()` in `fireStep`): that is what keeps old songs to the bit.
    ORDER alone is "nothing set".
  - **Every roll is worked out from where and which time**
    (`chordSeed(track, bar of the cell, step, steps since Play)`, then `chordUnit` with
    what it is for and which note; not the scene's number, see the scene-move rules). Never a generator walked: that is what
    makes it the same on any helper count and block length, and Play from
    the top the same performance again. The only counted thing is
    `Track::strokes` (chords begun since Play, for UP-DOWN strums), counted in
    song order on the audio thread.
  - **Everything a chord effect times is a whole number of samples**
    (`kWholeFrames`: the delay, a ratchet's pieces, the note's end). A
    waiting note fires when under one sample is left, so a part of a sample
    plays a sample sooner or later by how the sound is cut into blocks. A
    nudged plain note and a plain ratchet still do (not changed: old songs at
    the handheld's block length). An arpeggio's clock fires as a step does,
    on the first sample at or after its time. **The `ceil` in `startNote`'s ratchet
    loop is reached by no note** (a chord's and an arpeggio's keys come with
    ratchet 0; `startChordNote` counts the pieces and ceils them itself): an
    abort there passed all 46 tests (2026-11-15). Kept as a guard.
  - **A note that may be early is asked for a step ahead**, as a nudged-early
    note is. Which asking takes it is `nudge < 0 || play.time > 0`: nothing
    that depends on the tempo, or a tempo change between the two askings
    plays the note twice or not at all. The song's very first step has no
    step before it: early notes land on the top (`top`).
  - **A spread chord is still one moment to a glide.** Its notes say nothing
    to the `GlideTrail` when they sound (`kUntold`); a waiting note that only
    tells (`kTellOnly`) names each key at the chord's own moment. So what
    follows slides from its keys as written (which one: the track's GLIDE
    FROM; TOP is the top key), as `Project::glideLines` draws, however it is
    strummed. `chordfx_test`, `glide_test` and `glideapp_test` hold it.
  - **An arpeggio is one clock for the chord** (`Track::Arp`, three a track:
    one still playing, the next chord's waiting for its nudge, the one after
    asked a step ahead; the one that begins ends the one playing; with two,
    the third took the clock of the one still playing), not a waiting note
    per note: 512 would not fit. `clearPending` and a track taken away empty
    them; `SetTempo` keeps its place in the step. A ratchet is not played in
    an arpeggio. **An arpeggio ends with its chord**: a `SetNote` into its
    bar sets `Arp::look`, and before its next note it looks whether an
    arpeggio's note is still written on its step (by step, not by slot: a
    chord's keys change slots when a loose note is written).
  - **Which asking takes a chord is remembered, not read twice**
    (`Track::chordAsked`: the step, counted from Play, whose chord was asked
    a step ahead). A chord asked ahead is not begun again on its step; one
    not asked begins on its step, early keys with the step. Read from the
    values at each asking, a HUMAN TIME turned while the song played lost
    the chord once or played it twice.
  - **A ratcheted chord's hits are counted from the CHORD's length**
    (`startChordNote` has the ratchet's loop itself), not from the key's own
    (longer when early, shorter when late or under LENGTHS): keys of one
    chord played different numbers of hits. LENGTHS shortens the last hit
    only. No key is so late that its last hit has no chord left.
  - **A bounce plays the song once** (`Command::Play` with `c = 1`,
    `Engine::once_`): on the song's last step nothing early is asked for
    from its first (chords, notes and drum hits alike), or it sounds in the
    file's last moments and rings into the tail. Live, going round, it is.
  - **THROW holds for the whole chord** (`Note::hold` is set before LENGTHS
    shortens the note; an arpeggio's every note carries what is left).
  - In a song file: `chordplay STEP STRUM ORDER TIME LEVEL LENGTHS`, a line
    of its own after the chord (and its `chordfx`), **left out when all five
    are 0**. A new word and not more numbers on `chordfx`: an old program
    skips a word it does not know, and `chordfx` is written as it always was.
    (GLIDE later joined it fourth: trailing numbers are safe too, every line
    parsing on its own.)
  - **On the roll, X held on a chord shares the directions out the other
    way**: up / down pick one of seven (`NoteScreen::fxPick_`, kept from one
    hold to the next), left / right set it. A plain note's are as they were.
    The list, a click, the words and the dice's odds are
    `app/chord_effects.hpp`; the strip's places are in `note_marks.hpp`
    (`kChordFx...`; six shown, scrolled past LEVEL to LENGTHS). A chord broken into
    notes keeps the glide; none of the other five.
  - **A chord's GLIDE is a note's, per key** (`ChordEvent::glide`, second in
    the list past RATCHET): every key slides for the length set, each from the track's GLIDE
    FROM pick at its own moment (TOP all from the top key, the others each
    from its own). `NotePattern::render` carries it onto the keys, so the
    engine's trail path, an arpeggio's notes and the roll's lines all follow
    with no special case. L1 / R1 with X held turn GLIDE FROM on chords as on
    notes (no chip: the hints bar is full); the dice roll one as a note's.
  - **A chord's RATCHET lines and its light corner are drawn once** (owner,
    2026-11-13): on its lowest key that shows, the one under its name; on
    the next key clear of the name where the name sits on that one (step 1,
    nudged early), and the name is drawn again on top. THROW's foot is on
    every key, and GLIDE's purple corner too, in place of the light one.
    `chordfxapp_test` reads it off the drawn screen.
  - X hears a chord plain. The effects are the step clock's.
- **A synth track's FEEL is the chord effects' own arithmetic for every note** (owner, 2026-12-05;
  `TrackFeel` in `engine/include/apotheca/feel_rule.hpp`, `TrackData::noteFeel`, `Command::SetTrackFeel`,
  appended last). HUMAN TIME, HUMAN LEVEL and LENGTHS, the six amounts, live as a drum lane's FEEL.
  - **A loose note is a chord of one.** `notePlay(own, feel)` gives what a note plays with: a chord's
    key its own `ChordPlay` with the track's amount under each of the three it has at 0 (its own wins),
    a loose note (`count` 0) the track's alone. Every dispatch site (`fireStep`, `askAheadNotes`,
    `askDividedNotes`) asks `notePlay(...).atRest()` where it asked `play.count && !play.atRest()`,
    and `startChordNote` plays it. **At OFF `notePlay` is what the old test was**: a loose note at rest,
    a chord its own play; `trackfeel_test testAtRest` holds a song of every kind of note to the frame.
  - **Main beats are tighter for the track's amounts only**: `ChordPlay::spare` (it was spare) carries
    `kFeelTimeFromTrack` / `kFeelLevelFromTrack` / `kFeelLengthsFromTrack`; `noteTimeShare` and
    `noteLevelShare` halve those on steps 1, 5, 9, 13 (`feelShare`, as a lane's). A chord's own amount
    never is, and LENGTHS never is. An arpeggio's notes are not halved (they are not on steps).
  - **A loose note's seed is `looseSeed`** (`chordSeed` and its key), through `takeSeed` as every roll:
    two loose notes on one step go their own ways, and a bounce is a TAKE. A loose note counts no strum
    (`Track::strokes`, `lastChord`), so a chord's UP-DOWN goes as before between felt notes.
  - **A loose note's CHANCE is rolled once in `startChordNote`**, before the trail hears of it, and the
    pieces carry chance 1: a ratchet plays whole or not at all, as `startNote`'s roll does. (A chord's
    ratcheted keys were never rolled; left as it was.)
  - **Which loose notes went ahead is remembered, as `chordAsked`** (`Track::looseAsked`,
    `looseAskedAll`): all of the step's loose notes when HUMAN TIME was on at the asking, else only the
    early ones. On the step those are passed by, whatever the feel says by then; a scene move puts both
    back (`...Before`, `askAgain`). Turned on and off while playing, no note is played twice or lost
    (`trackfeel_test testTurnedWhilePlaying`, `testAskedAgain`). A divided track reads the values at
    each asking, as its chords do.
  - **It is set on SONG's mixer card: A held on a synth track's head, R1 turns the card to its FEEL page**
    and back (owner, 2026-12-05: "make it some adjustment you do when you hold A on the track name for level
    and pan ... per synth, not overall"). For a day it was X held on the roll's TEMPO stop; that is gone,
    TEMPO put back as it was. The page's keys and the card: `song-screen.md`, "The mixer's FEEL page".
  - Song file: `trackfeel TIME LEVEL LENGTHS` on a synth track, left out at rest; a kit ignores it.
    Undo through `soundMark` and `restoreSounds`; `sendTrack` tells it, at rest too. Not in a preset (it
    is the playing, not the sound: as CLOCK DIVIDE). A track changed to a kit loses it; to another synth
    keeps it. No mark on the head (the mixer's brass square says level or pan only); the card's page
    shows it.
  - **X held + B empties what X shows** (gesture audit G11, 2026-11-24; `NoteScreen::fxEmpty`): a
    note's RATCHET, GLIDE and THROW; a chord's seven (STRUM OFF, ORDER UP, the three amounts 0,
    RATCHET and GLIDE OFF) and its THROW. The note or chord stays, its level, length and nudge as they were;
    GLIDE FROM is the track's and stays. **A step of undo of its own** (`beginOwnUndoStep` /
    `endOwnUndoStep`, as a paste): a turn just before it is a step by itself. Nothing to empty
    (ORDER alone counts, the strip shows it): nothing happens, no step. Plain B deletes once X is let
    go, as ever. **No chip**: the held strips put each chip under the field it sets (owner,
    2026-11-12, `screens.md`) and an "empty all" has no field; the help card says it
    (its HLD-X + B row, EMPTY FX: empty a step's effects) and the manual. On a knob, X + hold B still DELETES the MOD (a
    hold: it deletes, it does not empty). `easy_test xempty`.
  - **Y held, L2 / R2: the chord in hand half or twice as long** (gesture audit G27, 2026-11-24;
    `NoteScreen::doubleHand`). Along 1, 2, 4, 8, 16 steps; a length between two (the stick sets any)
    goes to the next rung that way; the ends stop. A new chord: `handLength_`, which inHand holds to
    the room where it lands as ever. A chord being swapped: its own length, held to the cell's end
    and the next chord as `setLength` holds it, the cursor kept inside it, and `handLength_` takes it
    too (as hold A on a chord sets it). The App's box says what lands (`CHORD 8 STEPS`, `CHORD 16
    STEPS: 3 FIT`); nothing is said where nothing changes. **The App sends L2 / R2 to the roll
    while Y is held on a synth track** (as it does while A is held); on the drum grid Y held is the
    dice and they stay swallowed. **A panic begun with L2 or R2 while Y is held changes the length
    and does not put it back**, as the A-held nudge does not. `easy_test chordlength`.
    - After review (2026-11-25), three things put right:
      - **The box goes as soon as the pick moves on** (`App::dropLengthSaid`): another chord,
        inversion or pack, by the D-pad or the stick. It is drawn at y 410-444, x 190-450, over the
        middle three tiles (y 418 down), the lit one among them, so for 1.5 s after an L2 / R2 the
        chord a RIGHT would pick was hidden. X (hear it again) moves nothing and leaves it; let go of
        Y it stays its moment (the tiles are gone; it says what landed). Something said since (SEL +
        L2 / R2's scene steps) is not the length's and is left be. Showing the length in the strip
        instead was weighed: the strip's top line has no room for it beside the pack, the count, INV
        and the right-hand words, and the look is settled. `testTheLengthsBoxMakesWay`.
      - **`CHORD 16 STEPS: 15 FIT`**, not `CHORD 16 STEPS, 15 FIT HERE`: that measured 256 pixels at
        LARGE and 278 at XL against the box's 248 of room (260 less 12), so it crowded the box's edge
        even held at LARGE. The new one is 204 at LARGE, 222 at XL; the test measures the widest the
        code says (16 asked at step 1 of an empty one-bar cell) at XL.
      - **The swap's row has no `L2 R2 length`**: with `A notes` and `B as it was` (G26) it ran 11
        pixels over with `HLD SEL: HELP` (the help word dropped; the earlier claim "fits at XL, the
        swap's longer B included" was checked with MENU: HELP and the new chord only). A new chord's
        row keeps it; the manual says L2 / R2 do the same on a swap. Both rows are drawn under both
        helps at LARGE and XL in `testTheTriggersSetTheChordsLength`.
  - **B while Y is held on a chord puts it back as Y found it; Y held + A breaks it into loose notes**
    (gesture audit G26, 2026-11-25, under the owner's "any of my decisions can be reversed if there is
    a more logical method", 2026-11-24). Since the first chords (d213631, 2026-11-10) B on a swap
    broke the chord up ("B while Y is held breaks it up into loose notes instead") and dropped its five
    effects: no owner call is recorded, and it predates the standard that B in a held pick is "as it
    was" (the KIT stop, the list of effects, a MOD's target). So browsing chords on a placed chord was
    not safe: only SEL + B got the old one back. `beginPick` keeps `pickWas_` (the whole `ChordEvent`,
    the song's pack, the hand and inversion, `handLength_`); `putPickBack` writes them back. **A new
    chord's B only calls it off, as before** (nothing landed; the pack and chord stepped stay in hand
    for the next tap of Y, which `chord_test` leans on). A was free while Y is held. The swaps were
    live, so a put back leaves a step of undo that changes nothing, as the KIT stop's does. The bar:
    `A notes`, `B as it was`, and UP / DOWN reads `invert` (with A's chip "inversion" ran 13 pixels over
    at XL). `chordfxapp_test testBPutsTheChordBack`, `testSwapBreakAndDrag`; `chord_test
    testBreakingAChordIntoNotes`.
  - Its tests are their own two programs: `tests/chordfx_test.cpp` (the
    engine, with a listening synth) and `tests/chordfxapp_test.cpp` (the
    gesture, the strip off the drawn screen, the dice, the song file, undo,
    swap, break, drag, scenes). `chordfx_test testStrum testArpeggio` runs
    just those.
- **A synth track's DICE: melody dice** (2026-12-14, owner: "Start with Marbles"; the owner picked melody dice on
  notes; `docs/plans/marbles-plan.md`; `engine/include/apotheca/dice_rule.hpp`, `dice_loop.hpp`,
  `engine/src/dice_loop.cpp`; `TrackData::noteDice`; `Command::SetSongScale` and `Command::SetNoteDice`, appended
  after `SetTrackFeel`). The rhythm is written; each step's notes have their keys moved by a roll, in the song's
  KEY and SCALE. After the random sampler of the MIT `eurorack` code: its DEJA VU loop (`RandomSequence` with
  its stream and generator, unchanged) and its SPREAD and BIAS (`BetaDistributionSample` and its tables).
  - **SPREAD OFF is the old path to the bit** (`Engine::diced` gives back the note itself; `dice_test
    testAtRest` plays a song of every kind of note with everything else set). `diced` is called at the three
    dispatch sites (`fireStep`, `askAheadNotes`, `askDividedNotes`) with the step's key (steps since Play; a
    divided track's own steps, below zero) and hands a copy with its pitch moved to `startNote` /
    `startChordNote`: a glide, an arpeggio, a ratchet, the trail and the key let go all follow the moved key.
    Notes by hand (NoteOn, X) are never rolled.
  - **One roll a step, kept for the last four keys** (`DiceLoops::roll`): a PAIRED track goes through a step
    twice (telling, then playing) and asks the step after ahead each time; a CLOCK DIVIDE x2 track has two
    steps due and one ahead. Each asking of a step gets the same roll and the loop moves once. A cache of two
    failed `testOneRollAStep` (mutation checked, as were the keys of each site).
  - **The move**: the written key to the nearest let in (the lower on a tie), then `diceBy` keys let in, at
    the most an octave of them either way (`kDiceOctaves` 2 is the whole span). So a chord moves as one, its
    shape in keys let in kept. STEPS lets in by weights worked out from the scale (`diceWeights`: root 255,
    fifth 192, third 128, the pentatonic's other two 96, the other two of the second, fourth, sixth and
    seventh 80, the rest of the scale 40, out of it 8) over a line (`diceLine`). The module's own quantizer
    weighs a scale's keys the same way; the weights here are ours.
  - **The loops are on the heap** (`Engine::diceLoops_`, one `DiceLoops` made with the Engine): the module's
    stream keeps a 512-byte buffer it never uses here, and twelve of them in the Engine would grow it by 9 KB
    on a test's stack. The module's code is in `dice_loop.cpp` alone, so its macros stay out of the engine.
  - **Seeded at every Play** from `takeSeed(diceSeed(seed), take_)`: Play from the top plays the same notes, a
    bounce is a TAKE. **The seed alone, not the track's number** (a first try mixed the number in: a track put
    in or deleted before another changed that one's melody). A new seed while playing starts the track's loop
    again from it. `ChordRoll` `kRollDice` (8) names the roll.
  - Song file `notedice SPREAD BIAS STEPS DEJAVU LENGTH SEED` on a synth track, left out when all are usual
    (a seed alone is written); a kit ignores it; missing numbers are usual. Undo through `soundMark` and
    `restoreSounds`; `sendTrack` tells it, at rest too; the song's KEY and SCALE go with `sendSong`, `setScale`
    and an undo of them (`Session::sendScale`; CHROMATIC is all twelve). Not in a preset. A track made a kit
    loses it; another synth keeps it; a duplicate keeps it.
  - **Not listened to.** `dice_test` (11 tests: the rule, at rest, in scale, STEPS, chords, DEJA VU, the same
    performance and TAKE, one roll a step, divided, a new seed, hands and commands) and `diceapp_test`.
- **The pads' CHORDS are the song's pack, moved into the KEY by the roll's own rule** (owner, 2026-12-04: "can we
  make it so the chords that show up on the pads are part of the pack that you have selected?"). `packChordInKey`
  (chords.cpp) is the one place a pack's chord meets SCALE LOCK: the roll's `NoteScreen::shapeAt` (Y in hand) and
  PADS' `padChord` both call it, so a pad plays the chord Y would place, name and keys (`pad_test`
  `testPadsFollowThePack`). The pads keep the pack's voicing as written, root from the KEY's tonic up in the octave
  chosen; the roll's Y puts the root nearest the cursor and adds its INVERSION. Pages, CHORDS 7's end and CHORD
  NOTES: screens.md "PADS' PLAY modes".
- **The roll has the drum grid's TEMPO stop** (owner, 2026-11-28: "you can only get to the TEMPO from the drum
  sequence. it isn't possible to get to it the same way from the piano roll and that is a bit confusing").
  **Up from step 1 of bar 1 is TEMPO** (it was BARS at once), exactly the drum grid's column. (BARS was then up
  again from TEMPO; since the owner's call below it is LEFT of it.) On TEMPO: A taps it (`Session::tapTempo`), hold A +
  UP / DOWN a beat, + LEFT / RIGHT ten (`press`), hold A + the stick up / down `ui::kTempoPerSecond` (90 BPM a
  second, the drum grid's `Feel::tempoPerSecond` takes the same constant), the top bar's box drawn by the one
  `ui::tempoCursor` both use, the strip SONG / TEMPO / BPM and a bar, the hints word for word the drum grid's
  (A tap, HOLD A tempo, START, UP bars; held: UP / DOWN tempo). No step of undo (`Session::setTempo`: a tempo
  change is not an edit). Every grid job the BARS stop shuts out, TEMPO shuts out too (`offGrid()`): no note
  placed, no chord picked, B, X, R1, the L1 bar key's directions. The top step's hint reads UP "tempo" (it read
  "bars"). No gesture was taken: TEMPO sits where BARS was, and BARS one further. `app_test` `testTheRollsTempo`
  (the walk, A's tap, the D-pad, the stick at the drum grid's rate and the same number on both, its ends, B X Y
  dead, no undo step), `copybar_test` (the hints on both grids, held too), `testRollBarsLength`.
- **TEMPO and BARS are one row, side by side: LEFT / RIGHT between them** (owner, 2026-11-28: "moving between
  the tempo and bar is up down, when the intuitive move is left right"; `PatternScreen::moveCursor`,
  `NoteScreen::moveCursor`). The top bar draws BARS' box (round the track's name) left of the BPM box.
  - **Now, both grids:** up from the top lane / step 1 of bar 1 is TEMPO, as before. On either stop LEFT is BARS,
    RIGHT is TEMPO, and the ends stop (two stops: nothing to go round to). DOWN from either is the grid (the top
    lane; the roll's top step of the bar shown). UP from either comes round to the bottom (lane 8; the roll's
    cell's last step), as UP from BARS did. Down from lane 8 on the drum grid lands on TEMPO (it was BARS): the
    column is still a ring both ways (G35), the row one stop of it.
  - **Was:** UP from TEMPO was BARS, DOWN from BARS was TEMPO, UP from BARS the bottom. Plain LEFT / RIGHT on
    TEMPO did nothing; **plain LEFT / RIGHT on BARS showed the bar before / after**. That job moved to **A held +
    LEFT / RIGHT on BARS** (Y held too on the drum grid, as before; held, it runs on at the cursor's pace, G21),
    where nothing was (A + sideways on BARS did the same thing already through the press, so nothing is lost).
    Hold L1 + UP / DOWN still shows the bar before / after from anywhere. Held directions and the stick follow
    the cursor's paces as every cursor move does (`ui::Repeat`, `stickPerSecond`).
  - Hints: TEMPO says `LEFT bars` (it said `UP bars`); BARS says `HOLD A more / fewer`, START (drum grid) and
    `RIGHT tempo`; A held on BARS `UP / DOWN more / fewer`, `LEFT / RIGHT bar`. `ui_test testCursorMovesAndWraps`,
    `testTheBrushSkipsNamesAndTempo`; `copybar_test` (the hints, held too; `testRollBarsLength`,
    `testDrumBarsLength`); `app_test` `testTheRollsTempo`, the stick's paces (the drum grid's ring is 9 stops
    now). Stills `bars-stop-grid`, `bars-stop-roll`, `notes-tempo`, `grid-tempo` (the drum grid's TEMPO, A not
    held). Not tried on the handheld.
- **R1 held on a note or a chord carries it anywhere in the cell, whole** (owner, 2026-11-28: "moving a chord
  around on the piano roll isn't working right. I want to hold R1 and move it to wherever I want, not just
  transpose or shorten/lengthen the notes"; `NoteScreen::carry`, `carryBy`, `tests/carry_test.cpp`).
  - **What was wrong** (reproduced in the app's own key handling, a Y chord C E G at step 5, two long):
    - **It could not leave its bar.** DOWN stopped at step 16 of the bar shown, in a cell of any length
      (`step_ + ds` was held to the bar). Only its keys could go on changing: a transpose.
    - **At the end of the bar it hung over the cell's end.** A chord four long went on to step 16, three of its
      steps past the end of a one-bar cell, where they are not played or drawn: shortened, to the eye and ear.
    - **Anything in the way stopped it dead.** A chord could not pass another chord; a note could not pass a note on
      its key. Stuck behind one, only sideways moved it: a transpose again.
    - **The stick up / down slid it off the grid** (`carryFree`, six steps a second, nudged up to half a step either
      side), so it landed between the step lines: never quite where it was wanted.
    - **One job a push** (`axis_`): pushed up first, the stick moved no key until it came back to the middle, so a
      diagonal did one thing only.
    - **B during the hold deleted what R1 carried**, against "B during a held pick puts back what the press found".
  - **Now:** the D-pad a step or a key a press; the stick the same steps and keys, **both ways in one push**
    (`stickAxes`, as the plain cursor), at the cursor's pace (twice the held D-pad's), never off the grid (its
    nudge, set with A + L2 / R2, goes with it unchanged); **L1** held, sideways is an octave (the stick's once a
    push). In any order, as often as wanted, in one hold; let go and it is there.
    - **Over the bar lines of the cell**: it moves into the bar it lands in (a slot there, and room in that bar's
      64 notes, a chord's keys counted; no room is an edge). The bar shown follows it, and the cursor stays on it,
      as far into it as R1 took it, but in the bar its start is in (a note over a bar line is drawn in its own bar
      only). On the FILL it stays on the FILL (`carryOnFill_`, a bar by itself).
    - **Edges keep it whole**: the keyboard's ends (no key of a chord past C0 or C8: it stops, shape kept), the
      cell's start, and its end **with all of it inside** (a chord four long in a one-bar cell starts at 13 at the
      latest). Its length, level, keys, inversion, name and every effect are never touched.
    - **What is in the way is jumped over**: a note over notes on its key (their whole spans, not only their
      starts), a chord over chords, to the next place that is free that way; nothing free that way, it stays. A
      note sideways with a SCALE on still goes to the scale's next key (free), a chord a semitone.
    - **B with R1 held puts it back** as R1 found it (its bar, slot, step and keys; the cursor where it was).
      R1 still held then carries nothing: the D-pad moves the cursor. An undo that takes it from under R1 ends the
      carry too.
    - **L1 then R1, let go unmoved, still copies the bar**; it now also asks that the bar is the same (moved to
      the same step of the next bar was a copy).
  - **What "a chord" is here:** a chord placed with Y (`ChordEvent`): R1 on any of its keys, on any step it lasts,
    takes all of it. **Loose notes on one step are not a chord**: R1 carries the one under the cursor (as before:
    it is how one wrong note of a stack is put right; a chord broken up with Y + A is loose notes). Open to the
    owner if a stack should go together.
  - **Earlier decisions changed** (under "any of my decisions can be reversed if there is a more logical
    method"): the **one job a push** (G14, 2026-11-24) and **the stick's free slide in time** (2026-11-25, its
    own rate, `kCarryStepsPerSecond`) are gone: both were part of what the owner reported, and a carry is a
    move to a place, not a value turned (the nudge has its own exact gesture). The stick goes through `carry()`
    as G14 asked, so the SCALE and L1's octave hold for it. Kept: the SCALE rule for a note, L1's octave once a
    push, a chord by semitones.
  - The hint bar while carrying: `D-PAD / STICK move`, `L1 octave`, `B as it was` (fits at XL with either help,
    `carry_test hints`). Tests: `carry_test` (its sections), `app_test testHoldXCarriesANote`, `easy_test stick`.
    Every new branch was mutated (27 mutants, all killed); one guard is reached by no test (a bar with no free
    chord slot always has every step taken first).
- **X let go with the stick still pushed: the cursor waits on the grids too** (gesture audit G14,
  2026-11-24). It extends the owner's call for FX and DEVICE (`stickWait_`, under "X HELD on a knob" below) to the roll
  and the drum grid (a hit and a lane's name), where the cursor jumped off at once. The stick's state
  is taken **at X's let go** (the event's `Input`), not from frames: a push that came after the let
  go is the cursor's. A hold lost with X still down (an undo took the note or hit) waits the same
  (`fxLastFrame_`). While it waits the stick does nothing at all; the D-pad is not affected.
- **A stick move with L1 held is a use of L1** (gesture audit G31, 2026-11-24): its let go then
  zooms nothing on the roll (`zoomUsed_`) and opens no slices on the drum grid (`l1Used_`, with L1
  held first), as any button pressed meanwhile already did. `copybar_test testAStickMoveIsAUseOfL1`.
  The two grids' COPY timings stay as they are (the drums on R1's press, the roll on its unmoved let
  go): on the roll R1 on a note is also the carry, so only an unmoved let go can mean copy; the
  drums have no carry, and the manual says both. The roll's L1 tap still zooms from BARS (the zoom
  is a view of the whole roll; the drums skip L1 there because slices need a lane).
- **A glide is a length, and its number is not its place** (owner,
  2026-11-12; `engine/include/apotheca/glide_rule.hpp`). The numbers are in
  songs, appended: 0 off, **1 half a step (what ON was, so old songs sound as
  they did)**, 2 a quarter, 3 one step, 4 two, 5 FULL. The order a player
  steps through is `kGlideOrder` (`glideAt` / `glidePlace`). A number nobody
  knows reads as half a step (`glideKind`).
- **Which note a glide comes from, and for how long, is one rule in that
  header, and the engine and the roll both ask it** (`GlideTrail`,
  `glideSteps`, `glideLines`). Do not work either out anywhere else.
  The rule: the last note the track began (Play clears it); a ratchet's later
  pieces are not notes beginning; notes that begin within 1/256 of a step are
  one moment (none slides from another, what follows slides from one of its
  keys: GLIDE FROM, next rule, says which);
  FULL is the time since that moment began; on a ratchet never more than 85% of
  the first piece. The engine counts time in steps since Play (`stepsFired_`
  plus the nudge), not in samples, so both sides get the same numbers.
  `glide_test` holds the rule to the engine with a listening synth;
  `glideapp_test` holds `Project::glideLines` (what the roll draws) to the
  engine through the Session, chords included.
- **A track's two MODs are in the song, and one rule says what a MOD may be
  aimed at** (batch 2, 2026-11-14; `TrackData::mods`, `app/mods.hpp`,
  `Session::setMod`, `tests/modapp_test.cpp`). `modTargetFits`: a send; a
  slot's setting that is there and is an AMOUNT; a macro of a synth that is
  not a choice (`macroIsChoice`: a new synth's threshold macros go there).
  **A MOD that is OFF, or whose target does not fit, is a blank
  `ModSettings()`**: nothing is kept of it, in memory or in the file.
  Whatever changes what a lane belongs to must put its MOD OFF or carry it:
  `Session::setEffect` puts OFF a MOD aimed at the slot, `changeEffectType`
  carries it by the setting's NAME (`modTargetCarried`; a choice on the new
  type: OFF), `setTrackKind` drops one on a macro. Only `Session::setMod`
  writes `mods` outside a song being read (it tells the engine); `sendSong`
  sends them all. Undo sees them through `soundMark()` and compares them as
  the file writes them (`modText`).
  - In a song file: `mod N KIND TARGET DEPTH RATE SHAPE RESTART PHASE`, then
    `modsteps N LENGTH SLEW CHANCE v1..v16` where the row is not as a new
    MOD's; **both left out when OFF**. TARGET is the automation lane's number.
    **DEPTH is 0..1 with 0.5 none** (`depthToFile`; the row's values are
    -1..1). The numbers are `mod_rule.hpp`'s: appended.
  - **A song's MODs are made to fit after the WHOLE song is read**
    (`modsFit` at the end of `parseSong`): a `mod` line may stand before the
    `fx` line it is aimed at.
- **X HELD on a knob is its MOD** (batches 3 and 4, 2026-11-15; the owner's calls A to H;
  `app/mod_knob.hpp`, one `ModKnob` the DEVICE and FX screens share; `tests/modknob_test.cpp`). A
  macro on DEVICE MAIN, a TRACK's slot setting or a send on FX, where `modTargetFits` (a choice,
  a bus's or the master's setting: X only hears). While X is held: UP / DOWN DEPTH by 1% (**the
  first UP on a knob with none makes LFO, SINE, 1 BAR, +25% in the first free MOD**; DOWN makes
  nothing), the stick DEPTH smoothly / RATE a click, LEFT / RIGHT RATE, A the SHAPE (after DRIFT a
  STEPPER, its row rolled if it was never written; then SINE), L1 / R1 PHASE or LENGTH (the ends
  stop), Y the dice (`ModKnob::rolled`: a STEPPER's row; an LFO's SHAPE and RATE, never both as
  they were, DEPTH kept), hold B deletes it (half a second since G29; undo brings it back). Both MODs on other
  knobs: MODS FULL, nothing is made.
  - **The X-held check comes before every other button's own job** (`modKnob_.onButton` right
    after X in `onButton`): L1 / R1 not FX's track, B not the default, the
    D-pad and the stick not the cursor (`update` returns after `modKnob_.update`). A pressed while
    held is the MOD's; let go after X it does nothing. **X is not taken with A held** (turning).
    X let go with the stick pushed: the cursor waits for it to come back (`stickWait_`, both
    screens, and the roll and the drum grid since 2026-11-24, gesture audit G14; the knob's own `stickWait_` the same when X goes down with the stick pushed).
  - **Where the fields go** (call B): DEVICE in SIGNAL's strip, FX in the heading's place, on
    SENDS in the OTHER send's row (`FxScreen::modPanelY`: the held send stays in full view), only
    while X is held. **They are a tight row** (`fonts.fixed()`, the same at every TEXT SIZE:
    `testTheSameAtEverySize`), each chip under its field by ONE constant (`kDeviceModPlaces`,
    `kFxModPlaces`), the dice at the left. NOW is what the engine says the MOD adds
    (`Engine::modShown`), purple, from the middle.
  - **Heard while stopped** (call E): the screen asks `Session::hearMods` every frame X is held,
    which sends `ModAudition` only when what runs changes, nothing while playing (and runs it again
    after Stop); `keepModsHeard` (App, beside `keepHearing`) lets go when X is up, another screen
    or track; `dropHearing` (panic, a new song) forgets it. The synth's note is held as long as X
    is (`auditionHeld`), on DEVICE and on FX: a tap is still a tap. **Since gesture audit G33
    (2026-11-25) the note is held while playing too, over the song** (it was held only while stopped):
    the MOD is still run only while stopped, as call E says; playing, the song's MODs run on the note.
    Why, and the rest of X's one rule (the roll's chord included): `drums-and-samples.md`, "X sounds
    for as long as it is held".
  - **"HOLD X: mod" is in a bar only where it fits at `gHintsOver` 0** (call G): DEVICE MAIN on a
    macro that takes one (FM-6's, every one); FX on SENDS, not on a setting (22
    pixels over). The help card's HLD-X row (DETAILS) says it everywhere.
  - `Session::setMod` sends only the fields and steps that changed while a MOD stays on (a turn is
    one command, not 26); from or to OFF, the whole MOD as before.
  - The fields move by themselves only while X is held, which the redraw already counts (a button
    held); `idle_test` has a part on each screen (made, heard while stopped, let go).
- **Both MODs may aim at one knob; the list of targets marks the other MOD's** (owner,
  2026-11-15): its word purple and underlined (`ModScreen::otherTarget`; an OFF MOD is blank, so
  it marks nothing). X held on that knob still reaches MOD 1 only. `modtab_test`
  `testTheOtherModsTargetIsMarked`.
- **The MOD tab comes after FX** (fifth since 2026-12-04, when PADS moved before FX and INST after MOD; batch 5, 2026-11-15; owner: "keep going", the
  plan's calls at their recommended answers; `app/mod_screen.hpp`, `View::Mods`,
  `tests/modtab_test.cpp`). Laid out as FX: four lines (MOD 1, its STEPS, MOD 2, its STEPS),
  the line picked large at the right. A MOD's rows: TARGET, SHAPE (SINE ... DRIFT then STEPPER,
  `ModKnob::shapeAt`: the knob's one list), DEPTH, RATE, PHASE / LENGTH; its STEPS: the 16, then
  LENGTH, SLEW, CHANCE. **Hold A on TARGET (or the MOD's line) is the list of targets, and it
  only TRIES**: nothing is set or heard while A is held, let go aims it (an OFF MOD made as the
  knob's first, call C), B with A held, another track or another screen calls it off. Only
  `pickLineTargets` (through `modTargetFits`) says what is offered. Everything goes through
  `Session::setMod`, so undo needs nothing here.
  - **The top bar's tabs read SONG, PTRN, PADS, FX, MOD, INST, SET (the order since 2026-12-04), 5 pixels either side of each word**
    (owner, 2026-11-18; `ui::kTabPad`; it was PATTERN and DEVICE at 3; **DVICE became INST**, the instrument,
    owner 2026-11-28, so a player sees a kit is picked there; one list, `ui::kTabNames`, which `modtab_test`
    reads too). INST is narrower than DVICE, so the room below only grew (the numbers here are DVICE's). The screen's words have 182
    stopped, 109 playing (a track's name, "12 PHAZED", is 77), 47 playing with WRITE on
    (`TopBar::wordsRoom`). `modtab_test` holds the name to fit stopped and playing. **The help card
    says PTRN too; README and the web pages keep the full words.**
  - **The dot at now and the step lit are shown only while the song plays or X runs that MOD**
    (`ModScreen::nowPosition`, `nowPlace`: the project's word, then the engine's
    `Engine::modNow`, the position of the MOD's last tick, and `modPlace`). Read from the
    engine alone, a Stop showed the old dot for a block with nothing to stir the redraw.
    `idle_test` has two parts (X held on a MOD's line; a STEPPER while the song plays, then Stop).
- **A modulated knob's own bar has a thin brass mark where it is given now** (batch 6,
  2026-11-15, call 18; `modMarkAt` / `drawModMark` in `app/mod_knob.hpp`): the bar's centre (what
  the bar itself is drawn at) plus `Engine::modShown` of every MOD aimed at that lane, one clamp,
  `kModMarkW` (2) wide and `kModMarkOver` (3) above and below the bar. DEVICE's macros (the bar's
  place is `ui::kMacroBar...`, which `macroBox` draws from), FX's slot settings and SENDS. **Only
  while the song plays or X runs that MOD**, as the MOD tab's dot, and only once the engine has
  ticked it (`modNow` a number). `modknob_test` `testTheBrassMark` reads it off the drawn screen in
  BROWN and PAPER; `idle_test` has two parts (a macro, a send, playing then stopped). Stills
  `device-modded`, `fx-modded`.
  - **FX's picture is drawn where the MOD has a setting, not where its knob rests** (owner, 2026-11-28: "an LFO
    on the rate of the chorus ... showed the movement on the knob, but not on the waveform"). `FxScreen` works
    out each dial's `modMarkAt` once, before the picture, and hands `drawEffectPicture` the marked value where
    there is one (the knob's `shown` where none). Every effect, every setting a MOD can take (no choice; a bus
    and the master have no MODs; SENDS have no picture). The values under the dials still read the knob's own.
    **No new stir**: the mark moves only while the song plays or X is held, and both already stir the redraw;
    stopped and let go, the picture is the settings alone on the very pass. No new drawing cost: the same
    picture, the same `modMarkAt` calls (once each, not twice). `modknob_test testThePictureFollowsTheMod`
    (CHORUS's RATE moving, to the pixel; every effect's every MOD-able setting, COMP and LIMITER compared
    except their meter), `idle_test`'s part "a CHORUS's picture under an LFO on RATE". **Not seen on the
    handheld.**
- **FREE is RATE's last choice, an LFO's only** (owner, 2026-11-15: "a free mode ... PHASE can turn
  into a SPEED control"; `kModRateFree` 12, appended; `modFree`, `modPositionFor` in `mod_rule.hpp`).
  **A free LFO's position is SECONDS since Play** (`Engine::playedFor_`, whole samples counted beside
  `sinceStep_`, over the sample rate; stopped, `heardFor_`), so a tempo change does not move it, and
  it is still worked out from where and when: `lfoCycles` is seconds x SPEED, no PHASE (kept, unused).
  The tick is the same tick (counted from each step's start), so a song is the same in any blocks
  exactly where it was. `Engine::modNow` and the tab's dot are in the MOD's own terms (seconds for a
  free one). **SPEED is an amount in Hz** (`ModSettings::speed`, `kModFieldSpeed` 10, appended),
  0.02 to 20, usual 1: the D-pad clicks along `modSpeedClick`'s 31 numbers (`modSpeedStep`: between
  two, the next; the ends stop), the stick on the tab turns it on its log scale (`modSpeedTurned`,
  `amount()`); B 1 Hz. **A STEPPER has no FREE**: `ModKnob::rates` stops its RATE at 8 BARS, and
  `modHeldFor` puts a STEPPER at FREE to 1 BAR (the one place; a hand-written one also plays 1 BAR's
  16 steps in the engine). The dice keep a free LFO free (SHAPE and SPEED, 0.1 to 5 Hz). In a song
  file SPEED is a ninth number on `mod`, **left off at 1 Hz** (so a song without it is written as
  before), kept while the LFO is in time. The knob's fields moved for "0.025 HZ" (DEVICE's NOW from
  528, FX's RATE 465 and last field 550: `testFreeOnTheKnob` holds the widest Hz the stick can give).
  `mod_test` (`testTheFreeRule`, `testAFreeLfoCountsSeconds`, `testAFreeLfoInAnyBlocks`,
  `testAFreeLfoHeardWhileStopped`), `modapp_test` `testAFreeLfoInTheSong`, `modtab_test` `testFree`,
  `modknob_test` `testFreeOnTheKnob`. Stills `mod-free`, `device-mod-free`. Nobody has heard it.
- **Lanes 22 and 23 are MOD 1's and MOD 2's DEPTH** (batch 7, 2026-11-15, call 10;
  `modDepthLane`, `modDepthToLane` / `modDepthFromLane` in `mod_rule.hpp`: 0.5 no depth, 0 -100%,
  1 +100%, the song file's DEPTH scale). Written like any lane (WRITE records a DEPTH turned:
  `Session::setMod` when DEPTH changes on a MOD that stays on; made or deleted is not a turn), in
  `auto` lines, in the scene's `SceneStore`, so a scene move and undo carry them as any lane. **A
  MOD's own DEPTH is its lane's knob**: `SetMod`'s DEPTH sets the lane's `autoBase` and `autoNow`,
  so a scene with nothing written goes back to it (the owner, 2026-11-15: the clearing is left as
  it is). `runMods` reads the lane's centre, and **where the lane rests on its knob it uses the
  MOD's DEPTH itself** (0..1 and back is not always the same float: a song's MODs at rest give what
  they gave before, to the bit). **So the engine runs a MOD at any DEPTH** (`ModSettings::runs()`;
  `on()` still wants one, for the app): a MOD at 0% cuts the chunks on the tick while the song
  plays, and one turned to 0% lets go at once. A MOD deleted leaves its lane's automation where it
  is (no new clearing: the owner's word); the tab shows it (the purple line) and B on DEPTH
  empties it in the scene worked on, as B on an FX setting does. While playing, the knob's
  DEPTH field, the tab's DEPTH row and line and its pictures read `Session::modDepthShown`.
  `mod_test` (`testTheDepthLanes`, `testASceneMoveCarriesTheDepthLane`...), `modapp_test`
  (`testTheDepthLanes`: WRITE, undo, the file, NEXT SCENE), `modtab_test`, `modknob_test`. Still
  `mod-depth`.
- **LEVEL and PAN are MOD targets 32 and 33** (batch 8, 2026-11-15, call 14; **TREMOLO stays**, the
  owner: an effect taken out would break the songs that use it). Not lanes themselves (since auto-reach, 2026-12-02,
  LEVEL and PAN are ALSO lanes 24 and 25, which the MOD moves about: "Automation's reach" below), every
  track. The engine keeps the mixer's own (`Track::levelSet`, `panSet`, what `SetTrackLevel` /
  `SetTrackPan` say) apart from what is given (`level`, `panL`, `panR`: `Engine::giveMix`):
  `modLevelGiven` (gain times 1 + added, held to 0..2) and `modPanGiven` (place plus added, held to
  -1..1), each the mixer's own **exactly** with nothing added, so a song with no MOD takes the
  render's at-rest path as it always did (`effects_test --print` the same; `mixer_test`
  `testTheMiddleIsUntouched`). `runMods` keeps their offsets in `Track::modMix`; `stillLane` lets
  them go too. The mixer's card, its file line and undo are the mixer's own, never the wobble. The
  MOD tab's list of targets has a sixth line, MIXER. **X held on LEVEL or PAN on FX's MIX line is their knob
  gesture** since fx-mix (2026-12-02: before it there was none, the mixer being A held on a head); no brass mark on
  the mixer's card, nor on FX's LEVEL and PAN rows. `mod_test` (`testTheMixRule`, `testLevelAndPan`,
  `testLevelAndPanHeard`: silence at -100%, hard left, the same in any blocks and helpers),
  `mixer_test` `testAModOnLevelAndPan`. Still `mod-mixer`.
- **THE AUTOMATION STEP EDITOR: a tap of A on a knob opens its LANE** (owner, 2026-12-02: "an automation step
  editor, opened from the knob"; `app/auto_editor.*`, `app/auto_lane.*`; manual "The lane: every step of one
  knob"). On INST a synth's macro on MAIN, on FX a track effect's setting or a send: the lane of that knob in the
  cell worked on (`project.track`, `project.scene`), full screen. **Not heard on the handheld; seen only in
  stills and tests.**
  - **Why A's tap and not Y's** (the brief's "likely fit"): Y on MAIN rolls a new sound on PHYSIC, CLOUD and MORPH
    from any stop, the macros included (`spec_.roll`; the bar leaves it unsaid on a macro for room), and CLOUD's
    first page catches with it; on FX hold Y on BAND's dials moves the band. A **tap** of A did nothing on a knob
    (A held turns it), and the standard says "A places, OPENS, picks". So: A down on the knob and up within
    `AutoEditor::kTapMs` (400 ms), nothing else pressed and nothing turned meanwhile (a D-pad push, the stick, A +
    LEFT / RIGHT's TYPE all spoil it; SET's BOUNCE is the same "acts on the let go"). Held longer with nothing
    done, A's let go is no tap: A held is "grab and turn", and a player who grabbed and thought better of it gets
    no editor. Not on the list (A there is the list of effects), not with X held (the MOD has every button).
    Since auto-join (2026-12-02) a bus's and the master's settings open their SCENE lane (`FxScreen::laneHere`:
    `effectLane`), an empty master slot none (`laneOpens`: `laneFits`).
    **The cost**: a quick press of A meant as "grab" with nothing turned now opens the lane; A again goes back.
    app_test's loops that held A for one frame to read the held bar now hold it past a tap.
  - **Going back is the same tap of A**, not B: the brief allowed "B or the same one", and B is the step's
    empty (the standard's "B empties"). L2 / R2 and SELECT leave too (L3 is RECORD since 2026-12-05, and does nothing with the lane up) (the screen not shown shuts it,
    `App::update` `closeLane()`), and so does another track or scene picked (`SynthScreen::update`,
    `FxScreen::update`, `SongScreen::update`: the screen's track or scene when it opened, `AutoEditor::track()` /
    `scene()`) or the knob going (`laneFits` false: an effect deleted, an undo).
  - **One bar at a time, 16 columns of 38 pixels**, with every bar of the cell drawn small above it (`kMap...`,
    72 pixels a bar, the cursor's outlined, a purple tick under the step playing). All 128 steps of an
    eight-bar cell at once would be 4.75 pixels a step, too thin to aim at with a D-pad or to read a value
    from; one bar is the grids' own shape (16 steps), and the small row still shows the whole cell. The cursor
    runs over the bar lines (RIGHT from step 16 is the next bar's 1); the cell's ends stop (a cursor in a cell,
    not a list). L1 / R1 jump a bar. A cell with its FILL on shows it after its own bars (`laneBars`: the
    eighth bar, `kFillSlot`), named FILL. It opens on the grids' bar (`project.bar`) at step 1. Steps past the
    scene's meter (`meterOf`) are drawn on the screen's background in `kLine`: kept, never heard.
  - **What a step shows**: written, a purple bar from the foot; empty, a dim 3-pixel line at the knob's own
    value ("rests at the knob"). The top line is the knob's name (`laneName`, the one LOCK's `lockName` calls) and
    BAR n OF m / FILL; the next STEP n, its value in the knob's own reading (`laneValueText`: a macro's
    `macroText`, an effect's `effectParamText`, a send's percent, LEVEL and PAN as the mixer card says them) or REST and the knob's value dim beside it, and KNOB value at
    the right. The cursor's column is outlined teal, brass with A held (a held cursor is brass).
  - **The keys**: LEFT / RIGHT the step; UP / DOWN the value a twentieth, landing on them (as a macro's or an
    effect amount's own D-pad step: LOCK's tenth was too coarse for a line, a percent too slow held; **LEVEL a
    whole dB**, as the mixer's UP / DOWN: `laneNotches`, 46, since a twentieth of -40..+6 is 2.3 dB), a choice
    (DELAY's TIME) its next choice; **the first push on an empty step starts from the knob's value**. Held, at
    the cursor's pace (a value turned is a cursor: `screens.md`), a choice at the list's. The stick: across the
    cursor at twice that pace, up / down turns the step at 0.9 a second (`kTurnPerSecond`, FX's), a choice a
    click a push. B empties the step; **hold B deletes the lane in this cell** (`ui::kHoldUndoneMs`, a red bar
    along the steps' foot; the step its press emptied and the lane are one step of undo, so SEL + B brings all
    of it back). Y the dice on the bar shown (as LOCK's X on the bar; a choice rolls a choice). X hears the
    track the screen was on as long as held (from MASTER's head on SONG, nothing: no track). START plays. **B with A held puts the lane back as A found it** (the standard's "B
    during a held pick puts back what the press found"), and A is spent.
  - **The pen: hold A + the stick moves the cursor and writes as it goes** (the brief's two options: stick x
    picking the step and y the value, or the stick moving the cursor while painting). **Chosen: the stick moves
    the cursor and every step it reaches gets the pen's value; up / down turns the pen.** The stick springs back
    to the middle, so as an absolute place it would paint the middle step at the middle value every time it is
    let go, and every step it passed on the way; and it cannot be held still at one of 16 places. Moving the
    cursor is how the stick works on every grid, so the hand knows it: across draws a flat line at the value it
    started on (the step under the cursor, or the knob's where empty), and **on the slant draws a ramp in one
    push** (up and across: rising). Hold A + LEFT / RIGHT carries the pen one step at a time (exact), A + UP /
    DOWN turns the step and the pen. A pass writes nothing until something moves.
  - **What it writes is ordinary automation** (`Session::setLaneStep`: a track's `setAutomation` or the scene's
    `setSceneAutomation`, the same stores WRITE and LOCK write; a frozen track refuses all but LEVEL and PAN).
    **There is no lock flag to keep**: big-features-plan B's `auto_rule.hpp` (a lock stored as v + 2) was never
    built, and LOCK mode writes plain glide steps ("Locks are automation, so they glide": manual). So a step
    written by LOCK is edited as any step. When a flag is built, `AutoEditor::write` is the one place to keep it.
  - **One step of undo a gesture** (`Session::beginHeldUndoStep` / `endHeldUndoStep`): a burst begun before is
    ended where the gesture starts, and everything written until it is let go is one step however long it rests
    (a burst otherwise ends after 0.7 s still: `heldStep_` keeps it open). A's pass and B's hold use it; the
    dice an own step; a D-pad push or a run of them the usual burst. Nothing written, no step at all:
    `autolane_test` holds "only looking" to the same undo count and the same song text.
  - **The lane interface is reach's `AutoLane`** (auto-join, 2026-12-02: the two branches were built in
    parallel, the editor with its own `LaneAddress {store, track, scene, lane}` and eleven switch-on-store
    functions; CLAUDE.md names `AutoLane` THE one way to name a lane, so `LaneAddress` was deleted). The editor
    keeps an `AutoLane` and a scene (the address has no scene: a lane is the same in every scene) and the track
    the screen was on, and asks: `laneFits` (is it there), `laneName`, `laneKnob`, `laneStepIn`, and four extras
    in `auto_lane.cpp` (`laneChoices`, `laneNotches`, `laneValueText`, `laneBars(song, lane, scene, ...)`: a
    track's cell bars and its FILL, or the scene's bars); it writes through `Session::setLaneStep` / `clearLane`
    and reads the step playing from `Session::lanePlaying` (only in its own scene). The meter is
    `project.meterOf(scene)`. A new kind of lane is plugged in in `auto_lane.*` and the Session's lane calls;
    nothing in the editor changes.
  - **On every lane kind** (auto-join): INST's macros and FX's track settings and sends as before; **FX's master
    and bus lines open their SCENE lane** (the top bar says SCENE n / LANE; the bars are the scene's
    `sceneBars`, no FILL, L1 / R1 and the cursor walk them; what is written goes to `sceneAuto`; the step
    playing is the scene's bar's); **LEVEL and PAN open from FX's MIX lines, by a tap of A as any knob** (fx-mix,
    below), a track's in its cell, the master's the scene's.
  - **LEVEL and PAN moved to FX (fx-mix; owner, 2026-12-02)**: for a day (auto-join) SONG's mixer opened LEVEL's lane
    with **Y with A held on a head** (PAN's if PAN was the last turned). The owner's call, as the brief gave it: "an odd combo. Instead: put a
    track's LEVEL and PAN on the FX screen ... so a tap of A on LEVEL or PAN opens its lane in the step editor,
    exactly as a tap of A on any knob does" (one rule everywhere). So the track's SENDS line on FX became its
    **MIX** line (ECHO, SPACE, LEVEL, PAN) and the master got its own MIX line (LEVEL, PAN), each stop a knob as a
    send is: hold A turns it (the mixer's own whole dB and pan steps, `Session::setMix`), B its usual, WRITE
    records (`recordMix`), purple where written, X held a track's MOD on it, and **a tap of A its lane** (screens.md
    has the layout and the keys). **Y with A held on a head does nothing again** (as before auto-join): the
    mixer's `mixPanLast_`, its Y and SongScreen's own step editor are gone, and the card's bar has no Y. The card
    still turns LEVEL and PAN as before; the card and FX read one value. The buses' LEVEL was already on FX (a
    bus's MIX dial reads LEVEL, its scene lane opened by a tap of A since auto-join), so nothing changed there. Not
    heard on the handheld; seen in stills (`fx-mix`, `fx-master-mix`, `fx-mix-mod-held`, `auto-lane-level`).
  - Tests: `autolane_test` (the interface, what opens it and what does not on INST and FX, looking writes
    nothing, UP / DOWN from the knob, a choice, the two-bar cell and its FILL, the pen's line and ramp and a rest
    inside one pass, A + RIGHT carrying, B with A held, hold B and SEL + B, undo a gesture at a time, the dice,
    the step playing drawn and moving, what is drawn, every bar it touches fitting), `idle_test`'s part, the
    stills `auto-lane`, `-drawing`, `-deleting`, `-fx`, `-choice`, `-master`, `-level` in `textviews` and
    `themeviews`, hot spots `auto-lane`; auto-join's `testTheJoinedInterface`, `testASceneLaneOnFx` (L1 / R1
    through the scene's four bars, writes in `sceneAuto` and no track's, the pen across them, hold B, undo),
    `testLevelAndPanFromFx` (fx-mix: a tap of A on FX's LEVEL / PAN / the master's opens their lanes, a dB a
    push, undo, another scene or tab shuts it; it was `testLevelAndPanFromTheMixer`, Y with A held on SONG),
    `testFrozenLevelAndPan` (reach's surviving mutant: the frozen guard's LEVEL / PAN exceptions in
    `setAutomation` and `clearAutomation`). **The bars that changed for it**: MAIN's macro says `A lane` after `HOLD A turn`; an FX dial
    and a send say `A lane` and give up `START` (the top bar shows playing; START still plays), as a filled
    track line gives START to the move.
- **GLIDE FROM is the track's choice of which key of the moment before**
  (owner, 2026-11-13: "I always like the option"; `glideFromKey` in
  `glide_rule.hpp`). The numbers are in songs, appended: 0 TOP (the highest,
  as it was), 1 PAIRED, 2 NEAREST (a tie: the higher), 3 RANDOM. A number
  nobody knows is TOP (`glideFromKind`). The lengths do not change; "that
  note" is the key picked, and FULL counts from its moment.
  - **PAIRED**: new `i` of `n` (by pitch) from old `round(i * (m - 1) / (n - 1))`,
    a half rounded up; one note alone, from the top. **It counts every note
    of the moment**, a chord's keys too, gliding or not: a bass note under a
    chord comes from the bottom, a melody note over it from the top.
  - **The trail keeps every key of the last two moments** (`GlideKeys`: 128
    bits, one a key, so there is no cap and nothing is left out).
  - **PAIRED must know a note's whole moment when its first note begins.** So
    a PAIRED track's step is gone through twice by the one set of conditions
    (`fireStep`: `telling_`, then for real): the first time `startNote` and
    `startChordNote` only tell the trail what is coming (`tellComing`) and
    change nothing. The list holds 128 (`kGlideComing`: all a step can ask);
    one more is not kept and not counted. `glideLines` tells in the same whole
    steps, **and at the scene's last step also the early notes of the first
    step of the next time round**, as the engine's last step asks them ahead
    (a note half a step late there and one half a step early on step 1 are one
    moment: `testPairedWhereTheSceneGoesRound`). **`telling_` is false outside that loop**; anything new that begins
    a pattern's note inside `fireStep` goes through those two functions.
  - **Known, held by `testPairedAcrossAStepLine`, not hidden**: two notes
    within 1/256 of a step with a step line between them. The first is told a
    step before the second, so it counts as alone (from the top). The roll
    draws the same. Also: PAIRED turned on mid-step, that one step's notes
    count as alone.
  - **RANDOM is a roll for where and when** (`glideSeed(track, at)`: the track
    and the whole step nearest the moment, counted from Play; then
    `chordUnit(seed, kRollGlide, pitch)`). Never a generator walked, never the
    scene's number. **The roll draws the first time the scene plays after
    Play** (`glideLines`' `timesRound` 0; later rounds roll anew, and a scene
    that is not first in the song is first played at another time than the
    roll assumes). Play always starts on the scene worked on
    (`Session::togglePlay`), so the roll is right for the scene Play was
    pressed on, song or scene alone; a song played through INTO a later scene
    rolls other keys there. `testRandomOnALaterScene` holds both.
  - **It is the track's, not the patterns'**: `TrackData::glideFrom`,
    `Session::setGlideFrom`, `Command::SetGlideFrom`. Not in a track image,
    not in a scene, so a scene move carries nothing for it. `applyProject`
    tells every track's. `RemoveInstrument` puts the engine's back to TOP.
    **In undo** since 2026-11-14 (a step of its own). In a song file:
    `glidefrom N`, a line of a synth track's own, left out at TOP; under a
    drum track it is read and not taken.
  - **The gesture: X held on a note, L1 back, R1 on**, a click, stopping at
    each end (`NoteScreen::fxFrom`). Zoom and carry wait for X to be let go,
    on a note only: on a chord L1 / R1 are as they were. The dice leave it
    alone. On the strip it has NUDGE's place while X is held
    (`kStripHeldFromX`): dim while the note has no glide, brass when not TOP.
  - Tests: `glide_test` (each type by hand-worked keys, chords strummed and
    arpeggios, ratchets, RANDOM's rolls, block lengths and helpers, the roll
    against the engine under each type), `glideapp_test` (the Session, the
    song file, undo, the lines' lean off the screen), `under_test` (the strip
    and the gesture), `nextscene_test` (`fill`'s chord track is PAIRED; one
    proof again under RANDOM).
- **The roll's glide line ends at the note's start** (the owner's picture);
  the slide is heard FROM the note's start. A line may begin bars before its
  note (FULL), or before the first bar's top, which is the scene's end: so
  the roll draws **every bar's lines wherever they cross the bar shown**
  (`glideShifts`, `glideSpan` in `note_marks.hpp`; drawing only the bar shown
  and the next left a slow line out of the bar it starts in). The line is
  rectangles gathered and drawn in one call (`glideLineRects`): a call a
  pixel cost 0.6 to 0.9 ms for 64 long lines on the desk, this 0.2 to 0.4
  (`GLIDE_PRINT=1 ./build/glideapp_test`; not timed on the handheld). `glideapp_test`
  reads the lines and the strip **off the drawn screen**
  (`testTheLinesOnTheScreen`, a software renderer and the real lettering).

## Automation's reach: LEVEL, PAN, the master and the buses (auto-reach, 2026-12-02)

Owner: make a track's LEVEL and PAN, the master's effects (and its LEVEL and PAN) and what ECHO and SPACE hold
automatable, the same way as the lanes before. **Nothing here has been heard or run on the handheld.**

**Where the lanes live.**
- **A track's LEVEL and PAN are lanes 24 and 25 of the track** (`kAutoLevelLane`, `kAutoPanLane`; `kAutoLanes` 24 to
  26, appended). They are the track's own, so they are in its cell like every other lane: WRITE, undo, COPY A BAR, a
  cell copied, NEXT SCENE, a FILL's own bar and the song file (`auto SCENE 24 ...`) carry them with nothing new. The
  lane is LEVEL in dB from the usual on the mixer's range (`mixLaneOfDb`: 0 is -40 dB, 1 is +6), so a glide is even
  to the ear; PAN's 0 is hard left, 1 hard right (`panLaneOf`).
- **What has no track is automated by the SCENE** (`kSceneLanes` 18: the master's two slots' settings 0..7, its LEVEL
  8 and PAN 9, ECHO's effect 10..13, SPACE's 14..17; numbers appended, never reordered). One set a scene, read by
  **the scene's own bar and step** (`bar * 16 + step`, the scene's longest cell, at most 8 bars: the same 128 steps
  as a cell), whichever cell plays.
- **Why the scene, not a chosen track or cell** (the brief's two options):
  - It is what the player means: "I turn the master's GLUE while the song plays with WRITE on, and it comes back every
    time that scene plays". With a track's cell, the master would follow that cell's length and FILL, stop when that
    track is deleted or given another instrument, and a one-bar drum cell under a four-bar scene would repeat the
    master's move four times.
  - Every scene-wide gesture already exists: NEXT SCENE, a scene put in or taken out (`moveScenesHere`, the engine's
    `ScenesMoved`), a scene copied and pasted (`copyScene` / `pasteScene`), REPEATS' hold B (`clearScene`). Each
    carries the scene lanes the way it carries a scene's repeats and tempo.
  - A FILL is a cell's: the scene's lanes play their own bar under it (`Engine::fireStep` reads `bar_`, never
    `slotOf`). Clock divide is a track's: the scene's lanes run on the song's clock.
  - **COPY A BAR does not carry them**: it copies a cell's bar, and the scene's lanes are not the cell's (another
    track's copy would otherwise move the master). Said in the manual. **The owner's decision (2026-12-02, asked
    "COPY A BAR copies only the cell, not the scene's master and bus lanes?": "yes")**: COPY A BAR copies only the
    cell (its track lanes, LEVEL and PAN included), never the scene's master and bus lanes.
- **No MOD reaches the scene's lanes** (a MOD is a track's). LEVEL and PAN keep their MODs (targets 32, 33), which now
  move about the lane's value: `giveLane` sets `levelSet` / `panSet` and `giveMix` adds the MOD as before.

**The engine** (`engine.hpp`, `engine.cpp`):
- A track's LEVEL lane gives `levelSet`; **at its knob it gives the knob's own gain exactly** (`Track::levelKnob`,
  what `SetTrackLevel` said; `panKnob` likewise), not the lane's dB worked out again, so a song with no LEVEL lane
  gives what it gave to the bit. `SetTrackLevel` / `SetTrackPan` set the lane's rest (`autoBase`), as `SetSend` does.
- The scene's lanes: `SceneLaneStore` (18 x 128 floats, 9 KB) a scene, only where one is written; the rest read
  ONE blank store (`blankLanes`), as a track's scenes do. `SetSceneAutomation` / `ClearSceneAutomation` /
  `GiveSceneLanes` (made by `send()`, counted in `lanesGiven_`) / `SetSceneLanes` (every scene at once, from
  `Session::sendSong`: `Engine::setSceneLanes` builds the stores on the app thread; the audio thread swaps pointers
  and hands the old ones back in the trash). `moveScenes` takes the new scene's lanes and the move swaps pointers.
  Nothing allocates or frees on the audio thread.
- Each scene lane has a rest, a centre and a glide as a track's (`sceneBase_`, `sceneNow_`...), given by
  `giveSceneLane`: the master's LEVEL and PAN (at the knob, the knob exactly), a bus's LEVEL (its effect's MIX: the
  engine's `busLevel_`), or `setParam` on the master's or bus's effect. **The rest is the knob**: `SetEffectParam` on
  the master or a bus sets it (after the same `setParam` call as before, so no sound moved), and an effect put in
  the slot rests at its usual settings (read off its `madeAs`: no command added). Stop puts every lane back
  (`settleAutomation`). `HoldEffectAutomation` now holds the master's slots and the buses' too (`sceneHeld_`), so
  the FX screen trying effects there is not moved by the lanes.
- `frozenDrops` lets a frozen track's LEVEL and PAN lanes through (the file plays through the live level and pan,
  as through a MOD on them); a freeze run takes those lanes and the master's out of its copy of the song (the
  buses' stay: the bus is in the file, as live). **Known limit**: a frozen track's patterns are not sent
  (`SetTrackImage` is dropped), so undo putting back a frozen track's LEVEL lane reaches the engine only at the next
  song send.
- **Glide timing and block cutting**: as every lane before, the eight glide moves land on the chunk after each
  sixteenth of the step, so WHERE in the first half they fall follows how render() is called; WHERE they land by the
  step's middle never does (`autoreach_test testBlocks`; a track effect's lane was the same before, checked).

**The app**:
- `ProjectHead::sceneAuto` (`SceneCells<SceneAutoLanes>`, a piece a scene where written), with the song's own lines,
  so undo reads it with them (`restorePatterns` compares `sceneLanesText` and sends all of them once when they
  differ) and `moveScenesHere` carries it (`take`, and the made scene's from `last->head`).
- The song file: `sceneauto SCENE LANE INDEX VALUE ...`, among the song's own lines (`cutSongAt` knows it), the shape
  of `auto`; none written, no line, so an old song is written as it was. `auto` keeps its meaning; lanes 24 and 25
  are new numbers on it (a program from before skips them: it reads up to its own `kAutoLanes`).
- Session: `setSceneAutomation`, `clearSceneAutomation`, `hasSceneAutomation`, `sceneAutomated`,
  `recordSceneAutomation` (WRITE: the playing scene, `playBar * 16 + playStep`); `setEffectParam` on the master or
  a bus records into it; `setEffect` there clears the slot's lanes in every scene; `changeEffectType` carries them by
  name. The mixer card: `recordMix` (each press, at its end too, writes the one turned) and `resetMix` (B: both back
  and their lanes in the cell worked on, the master's in the scene worked on, cleared). The card shows the pattern's
  value while playing and a purple LEVEL / PAN where automated; the head keeps the mixer's own.
- LOCK: a pick is a number, below `kLockScenePicks` (100) the track's lane, from it the scene's (`lockAddress`);
  the list has the track's LEVEL and PAN after its sends, then the scene's lanes that fit (no choices, as MOD's
  rule). A lock on a scene lane lands on **the scene's bar the grid's bar stands in** (`lockIndex`: a FILL's is the
  scene's last bar), so the scene's other bars are reached from a longer cell or WRITE.

**THE LANE ADDRESS, for the step editor and everything else** (`app/auto_lane.hpp`; the editor's extras are in
`auto_lane.cpp`, above): `AutoLane {owner, lane}`, `owner` a track
(0..11) or `kSceneOwner` (-4); `trackLane(t, l)`, `sceneLane(l)`, `effectLane(track, slot, setting)` (a track's own,
or the master's / a bus's scene lane). Read with no Session: `laneKnown`, `laneFits(song, lane, choices)`,
`laneName` ("CUTOFF, FX 1", "LEVEL", "GLUE, MASTER 2", "MASTER PAN", "SIZE, SPACE"), `laneKnob` (0..1),
`laneSteps(song, lane, scene)` (a cell's bars or the scene's, x 16), `laneStepIn`, `laneWrittenIn`. Through the
Session (a step of undo, the engine told): `setLaneStep`, `clearLane`, `laneStep`, `laneWritten`, `laneKnobNow`,
`laneNow` (the playing value), `lanePlaying` (the step playing, -1), `recordLane`. A track lane's index is the
CELL's (its FILL's bar is `kFillSlot`), a scene lane's the SCENE's.

**Memory**: an Engine grows by about 1.4 KB (64 pointers, the scene lanes' rests and glides, two lanes' state on
each track); each scene store and each app automation piece by 1 KB (two lanes of 128 steps: 12 to 13 KB); each scene
with scene lanes written 9 KB in the engine and 9 KB in the song; the scene copy (and its undo copy) 9 KB each, always;
a `Project` 512 bytes. A song of 64 scenes, every one with scene lanes: 1.2 MB, the desk's largest bench song with every
track lane: +0.8 MB.

Tests: `autoreach_test` (the engine: each lane glides, rests at its knob exactly, Stop, a MOD on LEVEL about the lane,
a FILL's own LEVEL lane, the scene's own bars, a scene move with the new scene's lanes and while playing, a held master
slot, a bus's LEVEL, the master's FILTER heard, every scene sent whole, block cutting, nothing written as it was) and
`autoreachapp_test` (the lane address, WRITE from the mixer card and from FX's master and bus lines, the card's
purple and B, undo, COPY A BAR, NEXT SCENE and its undo, a scene pasted and emptied, LOCK through the list, the song
file and an old song). `effects_test` (both parts: every checksum the same), `engine_test`, `mixer_test`, `nextscene_test`, `save_test`,
`copybar_test`, `copyscene_test`, `fillapp_test`, `modapp_test`, `app_test` pass unchanged; `mod_test`, `effects_test`
and `app_test` had `kAutoLanes == 24` / lane 24 as "past the last" pinned (now 26), and `lock_test` the list ending on
SPACE SEND (now the scene's lanes follow): updated. **Mutants**: 36 (16 engine, 20 app), all killed after three tests
were sharpened (a scene's store after a move, the copy's lanes played at its own place, the card's purple name apart
from its line, an unknown `sceneauto` lane making no piece), but two: the master PAN's knob given exactly (`panOfLane`
there and back gave the knob's own float for every value tried: equivalent so far), and `setAutomation`'s frozen guard
letting LEVEL and PAN through (no test freezes a track). CPU: `autoreach_test --measure`, within the noise (measured.md).
The other 90-odd ctest entries were not run.
