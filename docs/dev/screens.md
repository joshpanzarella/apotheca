# The screens

Tracks below zero, the FX screen, SIGNAL, the redraw, the help card, buttons and joysticks, the instrument list, hints, chips, SEL, text sizes, themes, the SET page, the metronome, lights, NETWORK, FOLLOW, the drawn-screen checks.
Moved here word for word from CLAUDE.md on 2026-11-24 (it had grown to 3,139 lines); CLAUDE.md is the index.

### The app
- **Anything below zero is not a track**: -1 the master, -2 and -3 the buses.
  `Session::effectData`, `setEffect` and `setEffectParam` take all three
  (`slotsOf(track)` bounds the slot). Test `track >= 0` before touching
  `project.tracks[track]` or automation, never `track != kMasterTrack`: a bus
  would then index the array at -2. A bus takes only its own kind
  (`effectBus`). A bus's and the master's settings are automated by the SCENE (auto-reach, 2026-12-02:
  `effectLane`, notes-and-mods.md "Automation's reach"), never through `project.tracks`.
- **The FX screen is two columns: a list of eight lines, always all in view,
  and the line picked drawn large** (owner, 2026-11-12; the EVERYTHING page
  was never found, so there is no second page and Y does nothing there).
  **Y has had two jobs here since** (added beside the owner's note, not in it): hold Y + UP / DOWN on one
  of the track's own three lines moves its effect there (`moveEffectSlot`, commit ff7080c, 2026-11-21, no
  owner record; the bar says `HOLD Y move`), and hold Y on BAND's FREQ, GAIN or Q moves the band two ways
  (gesture audit G18, below). Y does nothing anywhere else on FX. The move is a standard since G37
  (2026-11-25): CLAUDE.md's "hold Y + a direction moves a line where R1 is taken" (below, "The buttons'
  standards, as the gesture batches left them").
  The lines (`FxScreen::goTo(row, column)`): 0 to 2 the track's slots, 3 its
  MIX (`kSendsRow`: not a slot, so `data(row)` is not for it; it was SENDS until fx-mix), 4 and 5 the
  buses (`kBusRow`), 6 and 7 the master (`kMasterRow`), 8 the master's MIX (`kMasterMixRow`). **Column 0 is the line
  in the list; 1 and up are its settings** (the track's MIX: 1 ECHO, 2 SPACE, 3 LEVEL, 4 PAN; the master's: 1 LEVEL,
  2 PAN; `mixLine`, `mixStop`).
  - **A track's LEVEL and PAN and the master's are on FX's MIX lines** (fx-mix; owner, 2026-12-02, as the brief gave it: the mixer's "hold A
    on a head + Y opens LEVEL's lane" was an odd combo; "put a track's LEVEL and PAN on the FX screen ... so a tap of A
    on LEVEL or PAN opens its lane in the step editor, exactly as a tap of A on any knob does", one rule everywhere).
    The track's SENDS line became its **MIX** line: ECHO, SPACE, LEVEL, PAN, stacked on the right (`kMixH` 92 a row,
    four to the page's foot), and in the list two rows of little bars, E S over L P (`littleTy`, held at LARGE: a
    tight row). The master got a ninth line, its own **MIX** (LEVEL, PAN, the two rows `kSendH` tall as the sends'
    were), so **every line is 36 now, not 41** (`kLineH`; nine lines reach the page's foot; the brief asked to keep
    every row's place "if possible": the master's MIX had no room among eight lines, and the pane of a master slot is
    the effect's). They behave as the sends: UP / DOWN walk them (`mixWalkKeyFor`: DOWN on the first, UP on the
    last, UP / DOWN "mix" between), hold A + UP / DOWN turns (`mixPush`: **LEVEL a whole dB, PAN a step of 50, UP to
    the right**, the stick at the card's own `kMixDbPerSecond` / `kMixPanPerSecond`), B the usual (0 DB, the middle;
    `mixUsual` empties its lane in the cell, the master's in the scene), a tap of A the lane (`mixLane`: a track's 24
    and 25, the master's `kSceneLevelLane` / `kScenePanLane`), WRITE records (`Session::recordMix`, as the card),
    purple where written, X held a track's LEVEL / PAN MOD (`kModTargetLevel` / `kModTargetPan`, the fields in its
    pair's row: `modPanelY`; the master's take no MOD: a MOD is a track's). **The values are the SONG mixer's**
    (`Session::setMix`, `mixDb`, `mixPan`): the card and FX show one value, playing the pattern's (`mixShown`). No
    brass MOD mark on LEVEL / PAN (the card has none). B on the track's MIX line in the list still empties the sends
    only ("send nothing"); on the master's, nothing. **The buses' LEVEL was already there**: a bus's MIX is its LEVEL
    dial, and a tap of A on it opens its scene lane (auto-join), so the bus lines did not change. Tests:
    `autoreachapp_test` `testFxMixLines`, `autolane_test` `testLevelAndPanFromFx`, `app_test`
    `testFxSendsWalkUpAndDown`, `mixer_test` (A + Y does nothing). Stills `fx-mix`, `fx-master-mix`,
    `fx-mix-mod-held`. **Mutants**: 31 on the new code, 28 killed (five after tests were added: PAN read off the pattern, the stick's part of a step let go with the stick, with A and with another track, B on the master's line leaving the sends, the little rows' order), two showed redundant code (B's `setWriting` round `setMix`; the master's MIX in `knobHere`), now gone; one equivalent: `startTrying` on the master's MIX line in place of `mixLine` (nothing is tried there; it reads past `masterEffects`, so keep `mixLine`). **Not seen or heard on the handheld.**
  - Up / down in the list goes round; right goes to the setting the line
    last used (`last_`, kept through a change of track); left comes back. **"Last used" is a dial the cursor
    came to by RIGHT (or `goTo`), or one anything but LEFT was pressed on** (A, B, X, Y, the shoulders,
    UP / DOWN: `onButton`'s first lines); **a LEFT only passes through** (`press`: `--column_`, not `goTo`).
    So walking out from dial 4 to the list and RIGHT again lands on 4, not on dial 1, which every walk out
    crosses (owner, 2026-11-28, a fix he accepted: "the setting last used" had become nearly always the
    first). Walk left from 4 to 2, press A there, walk out: 2. The stick's LEFT is the same `press`.
    `app_test` `testTheEffectsScreen` (the walk out, A on the way, RIGHT then out, the stick) and
    `testFxDialsWalkAcross` pin it.
    `update()` only pulls the cursor in when the line has fewer settings now.
  - **In a slot's settings, A HELD + LEFT / RIGHT switch its TYPE** (owner, 2026-11-14;
    `FxScreen::stepType`): the type before / after, in the grip that turns the value with
    UP / DOWN, as LEFT / RIGHT is the TYPE with A held in the list. The ends stop, the
    cursor keeps its row (pulled in where the new type has fewer), every setting row alike,
    D-pad only (the stick with A held turns the value), repeating at the list's pace
    (`kListEveryMs`). (A first try that day had plain LEFT / RIGHT switch, with LEFT the list only
    from the first setting: LEFT doing two jobs was awkward, and a long RIGHT in from the
    list ran through the types. It is gone, `cameIn_` with it.) **With A held the
    heading's TYPE row and the bar show the key that switches** (`typeKey`, `typeKeyFor`:
    RIGHT, LEFT or LEFT / RIGHT; no RIGHT on the family's last type, no LEFT on its first,
    none for a family of one or on SENDS); with A up the bar names the walk (`walkKeyFor`, 2026-11-25: LEFT / RIGHT "list, dial" on the
    first dial, LEFT / RIGHT "dial" between, LEFT "dial" on the last, as L1 / R1 "track") and HOLD A
    "turn, type" ("turn" where there are no types). B's hint there is "default".
  - **Without A, LEFT / RIGHT walk the dials; UP / DOWN do nothing** (owner, 2026-11-25,
    after using it on the handheld: "moving up and down to traverse the parameters is
    odd... that should be changed to left/right"). **A reversal**: the rule of 2026-11-14
    was "Without A, LEFT is the list from any setting and RIGHT does nothing", with UP /
    DOWN walking the settings. The settings are drawn side by side as dials, four across
    under the picture, so the walk goes across. **LEFT from the first dial is the list, on
    the same line; RIGHT on the last stops.** LEFT has one job again: the 2026-11-14
    awkwardness was LEFT being both the TYPE and the list; the TYPE stays on A held, so
    plain LEFT is only the cursor. (SENDS were the same until 2026-11-28: next rule.)
    The stick across walks them (it presses LEFT / RIGHT through `press`), up / down does
    nothing; a held D-pad repeats at the cursor's pace. Hold Y on BAND's FREQ, GAIN or Q
    is untouched: the D-pad is the grip there, not the cursor. Approved table, as built:

    | Button | Before | Now |
    | --- | --- | --- |
    | LEFT / RIGHT, A up, on a dial | LEFT the list; RIGHT nothing | Walk the dials; LEFT from the first the list; RIGHT on the last stops |
    | UP / DOWN, A up, on a dial | Walk the dials | Nothing |
    | A held + LEFT / RIGHT | The TYPE before / after | Unchanged |
    | A held + UP / DOWN | Turn the dial | Unchanged |

    `app_test` `testFxDialsWalkAcross` pins it. Two things followed: **SENDS' bar lost HOLD X "mod"** (the walk's
    two arrows and "list, dial" put ECHO 43 pixels over; a setting's bar never had room for it, and the help card
    says it), and **"the setting last used" was nearly always the first**, since a walk out to the list passed
    it: fixed 2026-11-28 (above: a LEFT passes through). SENDS' HOLD X is not the owner's call yet.
  - **The keys follow the layout: dials side by side walk with LEFT / RIGHT, the stacked sends with UP / DOWN**
    (owner, 2026-11-28: "it feels weird switching between the ECHO and SPACE sends because it's left/right, when I
    think it should be up/down"). SENDS draws ECHO and SPACE as two wide boxes one above the other, so on SENDS
    alone (`FxScreen::press`, the `sends(row_)` branch): **DOWN from ECHO is SPACE, UP from SPACE is ECHO, the ends
    stop; LEFT from either is the list**, on the same line; RIGHT does nothing. A LEFT out passes through as on the
    dials, so RIGHT from the list lands on the send last used. Hold A + UP / DOWN turns the send under the cursor
    and hold A + LEFT / RIGHT does nothing there, both as before. The stick follows (it presses through `press`:
    up / down walks the two, to the left is the list). The effects' and the buses' own dials keep LEFT / RIGHT.
    The bar (`sendWalkKeyFor`, now `mixWalkKeyFor`): ECHO says DOWN "SPACE", SPACE says UP "ECHO", then LEFT "list", HOLD A "turn",
    B "none", L1 / R1 "track", START; it fits (`gHintsOver` 0; the bar is the same at every text size). (Since
    fx-mix the MIX line has four: SPACE and LEVEL say UP / DOWN "mix", PAN UP "LEVEL"; LEVEL's B "0 DB", PAN's
    "middle".)
    `app_test` `testFxSendsWalkUpAndDown` pins it, with `testTheEffectsScreen` and `modknob`'s send bar.
  - **A TAP of A on a dial, a send, a LEVEL or a PAN opens its automation lane** (a track's, or on the master's and the buses'
    lines the scene's: auto-join; owner, 2026-12-02; LEVEL and PAN since fx-mix, the same day; the step editor,
    `app/auto_editor.*`: every key and why in `notes-and-mods.md`). A held still turns, and A + LEFT / RIGHT is
    still the TYPE; a tap is A down and up within 400 ms with nothing else pressed or turned. The dial's and the
    send's bars say `A lane` and give START's room to it.
  - **A slot remembers each type's own settings** (`Session::rememberType` /
    `rememberedType`, `switchEffectType` in fx_screen.cpp): a switch goes through
    `changeEffectType` (lanes moved as always: **a remembered type's automation is not
    kept**, only its settings), then sets the remembered settings, WRITE off. COMP ->
    DUCK -> COMP is the COMP to the bit. **Every setting, so a MIX or a bus's LEVEL too**:
    a bus turned down to 0 on PING is at TAPE's own LEVEL again on the way back (plain
    `changeEffectType` carried it; the owner has not ruled on this). **The lanes are not
    to the bit**: a shared lane is carried there and back, so where the two scales differ
    it comes back rounded (CLEAN -> TAPE -> CLEAN: FEEDBACK 0.3333 as 0.33, a TIME lane to
    the nearest choice) and an unshared lane is cleared; undo puts them back. The list's LEFT / RIGHT with A held tries and
    commits the same (`wouldGoIn` takes the remembered settings). In memory only, never in
    the song file; forgotten by `Session::setEffect` when another FAMILY or EMPTY goes in
    (a same-family `setEffect` keeps it: `changeEffectType` goes through it), by
    `applyProject`, `setTrackKind`, `addTrack`; `removeTrack` moves the tracks after it
    up with theirs. Undo puts back the type before (as any change of TYPE); it does not
    touch the memory. With the song stopped a switch sounds the track (`hear`); playing,
    or stopped by an end, it does not. `app_test` `testFxSwitchesType`, `testFxSwitchMends`; the engine's slot is read with
    `Engine::effectKindIn` (`Effect::madeAs`, kept by the audio thread beside the meters).
  - **Hold A on a slot's line opens the list of effects** (`picking()`), drawn
    from `familyAt`: DOWN is the next line of it, since it is seen (it was UP
    when the list was stepped through blind). Left / right is the TYPE. The
    group jump is gone. On a setting, A + up / down turns it as before, and
    left / right do nothing.
  - **With A held the list only TRIES** (owner, 2026-11-14: passing over the
    list threw a tuned effect away). The PROJECT is not touched while A is
    held: `tryKind` sends the engine's slot the effect under the cursor
    (`Engine::setEffect` and `SetEffectParam`: the usual 10 ms fade), and
    `Command::HoldEffectAutomation` holds that slot's automation in the engine
    so the pattern does not move the effect tried. `data(row)` (`onLine`) is
    the tried one meanwhile. **Let go of A** (`letGo`): another family goes in
    through `Session::setEffect` (its first type, then `changeEffectType` to the
    type picked), another type of the same family through `changeEffectType`
    from the effect it started with; what was heard is what goes in (the test
    holds the two equal). **Let go on the effect it started on, B with A held,
    another screen up (`App::update` calls `callOff`) or another track**: the
    engine is sent what the project holds, so the slot is as it was to the bit
    (its automation never moved). The family it started in is tried as the
    effect it started with, not afresh, which is what lets "down and back up"
    land on it exactly. LEFT / RIGHT is tried too, carried from the starting
    effect (not from what was passed over). The effect committed is installed
    afresh once more (a second fade, a tail heard while trying is cut): the
    Session has no "put in without telling the engine". **The hold is let go
    by the slot kept in `trySlot_`, after the commit** (letting go by
    `tryRow_`, already -1 by then, left the slot's automation dead in the
    engine for good: found in review, 2026-11-14). A hold is said again with
    every effect tried, and `RemoveInstrument` clears it, so a song sent again
    (a full queue) holds nothing back. `app_test` (`testTryingAnEffectKeepsIt`
    reads `Engine::automationHeld` after every way out, and listens to a
    committed PING's MIX automation), `effects_test` (`testHeldAutomation`).
  - **The list of effects is eight lines, EMPTY and the seven families**
    (`kPickLines`), each a family's name and, from `kPickTypesX`, its types
    in small letters with ", " between ("clean, tape, ping"), the slot's type
    in brass on the cursor's line. **How many rows is LARGE's at every size**
    (as the TYPE row's view is, 2026-11-24): one row where LARGE fits it in
    `kPickTypesRoom` (at the size chosen if that fits too, else LARGE); two where
    LARGE needs two, split where the longer row is shortest, drawn at the size
    chosen where each row fits, else LARGE (`pickRows`). Since PITCH, MOD's six
    are two rows ("chorus, flanger, ensemble" over "phaser, tremolo, pitch") at
    every size. `textsize_test` (`testTheListOfEffectsHoldsTheLaterTypes`)
    holds the planned types (WAH and PITCH among them) to it at every size.
  - **The heading's TYPE row shows as many types as fit** about the one the
    slot is, "..." (`kTypeMore`) for the rest (`typesInView`, in the room the
    row keeps for the LEFT / RIGHT key held or not). **Which are in view is
    LARGE's at every size** (`typeRowView`): MOD's five do not all fit at
    LARGE, and SMALL showing more was other words (`textsize` fails that);
    drawn at the size chosen where they fit it, else held at LARGE, its row
    with it (XL). A family of one shows its type all the
    same where it is not the family's word (MOD: TYPE CHORUS), with no key.
  - **L1 / R1 is the track before / after** (owner, 2026-11-14: a send on
    another track cost five presses). `FxScreen::stepTrack`: it stops at the
    first and the last track, as the SONG screen's columns do (nothing in the
    program wraps tracks); the line and `last_` stay; an effect being tried
    is called off first. DEVICE keeps its own L1 / R1 (pages, record, slices).
    The list's hints were shortened to fit it (settings, effects, sends):
    `testFxStepsTheTrack` holds every line and column to the bar. **A panic
    puts the track back** (`App::trackBeforeShoulders_`, as it puts back the
    tab and the slices): the four shoulders are seldom down at once, and L1 or
    R1 first stepped the track on the way. The help card does not say L1 / R1
    here: it lists what is true on every screen, and it is full.
    **A held on a setting is kept through L1 / R1 where the new track's line holds the same effect**
    (gesture audit G44, 2026-11-25: turning one dial across the tracks took a fresh A per track, and
    meanwhile the stick moved the cursor). "The same" is the same `EffectKind`, not the same family or a
    setting of the same name: CLEAN's FEEDBACK in TAPE's place is another job, and with WRITE on it would
    be written. Another effect, or an EMPTY slot, lets A go: an empty slot pulls the column back to the
    list, where a held A is the list of effects and the stick's push would TRY effects on the new track.
    SENDS keep it (the same two on every track), and a bus's or the master's line is the same whatever
    the track. At the first or the last track nothing changes, so A stays held (it was let go before). A
    try in the list is called off and A let go, as the owner's rule above says. The MOD tab does the same
    (`ModScreen::stepTrack`): the same `modKind` on the line, and on a MOD's fifth setting the same job
    (`ModKnob::moreName`: a FREE LFO's SPEED is not PHASE); a STEPS row keeps it for any two MODs of one
    kind. `app_test` `testFxHoldKeptAcrossTracks`, `modtab_test` `testAHeldThroughTheTracks`.
  - **Hold B deletes an effect** (a slot's line or a bus's: a bar fills for
    `kDeleteHoldMs`, half a second since G29 below (it was a second), on the line and the heading, which says
    `kDeletingWords`; a tap does nothing; any other button or a move calls it
    off; pit stop 2026-11-14; `app_test --hands` runs these tests). A tap of B on SENDS still empties both sends,
    and on a setting gives its usual value; a bus's LEVEL goes back to full
    (`effectDefault(kind, i, true)`).
  - **A D-pad push on an amount is a twentieth, unless the effect's row says otherwise** (`EffectInfo::pushes`,
    `effectPushes`; `pushed` in fx_screen.cpp). The twentieth keeps the arithmetic it always had (`kNotch`), so a
    value the D-pad reaches is the same to the bit. Only BAND's FREQ has its own: thirty (gesture audit G19,
    2026-11-24: engine.md's BAND rule). The sends stay twentieths.
  - **Hold Y on BAND's FREQ, GAIN or Q moves the band two ways at once** (gesture audit G18, 2026-11-25; the
    owner allowed "any of my decisions can be reversed if there is a more logical method", 2026-11-24, and took the
    audit's hold-Y option): LEFT / RIGHT is FREQ, UP / DOWN GAIN, on the Q dial Q (`FxScreen::bandGrip`,
    `kBandFreq` / `kBandGain` / `kBandQ`). **The stick and the D-pad do the same job on each axis**: the D-pad a
    push (`pushed`, the row's own pushes: FREQ thirds of an octave, GAIN and Q twentieths), the stick both axes
    together at A's turning pace (`kTurnPerSecond`), however far it is pushed, with no lock to one axis, as the
    SONG mixer (owner, 2026-11-14); a drift under half the push off one axis is not the other (`ui::stickAxes`,
    owner 2026-11-25: the stick's rule above). The cursor stays. Not on SHAPE (a choice: Y held there leaves the D-pad the cursor's), not on
    another effect (Y on a dial did nothing before and still does), not with A held (A's jobs stand: A + LEFT /
    RIGHT is still the TYPE, owner 2026-11-14, untouched), not while trying or with X's MOD. Through
    `setEffectParam`, so WRITE records both lanes. **The option not taken: hold A + the stick across = FREQ**:
    on a FILTER dial A + D-pad LEFT / RIGHT is the TYPE, so the stick and the D-pad would have done two jobs on
    one axis, which no other two-way grip (the mixer, a drum hit, a roll note) does. Y on the list (column 0)
    still moves the line; a dial is column 1 and up. **They did meet** (review of G18, 2026-11-25; this said
    "the two never meet"): with Y held on BAND's line, RIGHT goes into the settings (usually FREQ), and the
    same RIGHT held then repeated into FREQ, a third of an octave a repeat; a sideways slip of the stick while
    moving the line swept FREQ with no A held; UP held from SHAPE landed on Q and turned it. **A direction that
    brings the cursor onto BAND's dials with Y held is a move, not a turn** (`FxScreen::moved`, the roll's
    rule for X: a direction already held is no turn): the held D-pad stops repeating and the stick waits until
    it is back in the middle; a fresh push turns. The bar with Y up is full (it already
    leaves HOLD X out), so "HOLD Y" is in the manual only; with Y held the bar says LEFT / RIGHT freq, UP / DOWN
    gain (or q). `app_test --fx` `testHoldYMovesABandTwoWays`. **Not heard on the handheld.**
  - A choice has no bar: one piece for each choice, the one it is lit
    (`wideBar`). A value is drawn in the largest lettering that fits
    `kValueRoom` (`Fonts::fit`); `app_test` (`testFxTextsFit`) draws every
    setting of every effect at 33 values and looks at the screen.
  - **In a line of the list a type stands 7 pixels after its family; for one
    too long for that the family is drawn in the type's smaller lettering, or
    the line is held at LARGE** (`FxScreen::lineFonts`: REVERB SPRING is 4
    pixels too long; at XL both are drawn at LARGE). Never close the gap up:
    at 2.9 REVERB SPRING read as one word (`app_test` counts the empty
    columns). A pair too long even with both small at LARGE is drawn as its
    type alone, in the family's lettering (`typeAlone`: DRIVE SATURATE is 4
    pixels over, and the line says SATURATE: the owner is content with that, 2026-11-14). A pair that would end inside the 3-pixel clearance before the mark draws its family small too (REVERB BLOOM, 1.4 in; before batch c3 only one past the mark did). REVERB SHIMMER is drawn as SHIMMER alone, as SATURATE. The tests ask the same
    function. A new type's name is checked there at every size.
  - **The page goes down to `kPageBottom`** (449: 7 above the hints bar, as
    its top is 7 under the top bar; owner, 2026-11-13: it stopped 40 short).
    The same layout, taller: a line of the list is `kLineH` 41 (was 36; 36 again since fx-mix's ninth line), the
    picture `kPicH` 140 and the dials `kDialH` 168, the heading `kHeadH` 93 (was 92), a
    send's row `kSendH` 193 (was 128; its value, bar and purple line at
    `kSendValueY`, `kSendBarY`, `kSendLineY`, the last two from its foot), a
    line of the list of effects `kPickLineH` 38 (was 31). `fx_screen.hpp`
    works each out from the foot and `static_assert`s that all four columns
    end on it.
  - **A slot's settings are DIALS under a PICTURE** (owner, 2026-11-24, design B of two mock-ups: "A was
    feeling a bit too clinical"). Under the heading, `drawEffectPicture` (`app/fx_picture.cpp`) draws what the
    effect does from its settings as shown (a filter's curve, a drive's bent sine, a delay's echoes, a reverb's
    tail, a MOD's sweep, COMP, LIMITER and MASTER's in/out curve with the meter as brass cells, MASTER's in two columns): theme colours only, no
    blending, no words, rectangles gathered by colour. Then four dials (`dialX`, `kDialCY`, `kDialR`; an
    effect with three settings leaves the fourth place empty): an amount a ring lit as far round, a choice a dot
    each, the MOD's brass tick across the ring, COMP's strip at the dial's foot, automation a purple name and
    line (`kAutoY`). A value has `kValueRoom` (88); `testFxTextsFit` holds every reading to it. Tests read a
    dial through `FxScreen::dialAt(p, part)`; `testTheFxPictureFollowsTheSettings` holds every effect's
    picture (drawn, inside its box, theme colours, at least two settings move it, the meter's brass grows).
    **Nobody has seen it on the handheld.**
  - **Playing, the picture moves with the song** (owner, 2026-11-24: "light visual feedback"; `FxLive`): a
    purple line where the song is (DELAY two bars across, its echoes standing where TIME puts them in steps and
    lit as the line passes; MOD four seconds at the rate it READS, with a brass dot on the sweep; DUCK a bar),
    the track's level (`Engine::trackPeak`, held and falling a fifth a pass) in a DRIVE or CRUSH wave, a reverb's
    hit and a brass dot on COMP / LIMITER's curve. **A setting under a MOD is drawn where the MOD has it** (the
    dial's brass tick; it runs stopped while X is held; 2026-11-28, `notes-and-mods.md`). **Stopped, nothing moves**: the song playing is the stir, so
    the redraw needs nothing new. The step's part is counted from when the screen saw the step (SDL ticks).
  - **Each theme has a style** (`FxStyle`, `fxStyle()` by the theme's name; "extra sauce based on the theme"):
    VINTAGE (BROWN, GRUVBOX: a knurled cap, an engraved scale, a dotted grid), NEON (DRACULA, TOKYO, MONOKAI: a
    glow ring outside the lit arc, a lit pointer, curves with a 1-pixel `kLine` afterglow), CLEAN (the rest: a
    thin ring, a dot pointer, no grid). Shapes only: colours stay the theme's jobs. A new theme falls to CLEAN.
  - **FX drawing: cheap, and the same to the pixel** (2026-11-27; app 0.981's `logs/sound.log` had a late sound
    block about twice a second on FX only, the pass about 11.5 ms, drawing 5.4). What a frame sent SDL, counted with
    an `LD_PRELOAD` shim round SDL's render calls (Brown, the GLES2 renderer, the last frame of a still): FILTER
    **9,272 rectangles, 58,544 vertices** (SDL gives the GPU two triangles a rectangle, six vertices) against the
    drum grid's 181 and 6,180; the dials were most of it, a 1x1 rectangle a pixel, and each frame worked out 5,000
    square roots and angles a dial. Now: (1) `Ink::add` makes the last rectangle longer when the next goes on along
    its row at its height (touching: the same pixels once each; over its end only in a solid colour, where twice is
    once); (2) **a dial worked out is kept** (`drawDial`, 32 of them, the latest) with everything it came from:
    place, size, setting, choice, MOD mark, the lit colour, the style and the five theme colours it uses. Anything
    different is worked out afresh, so a kept dial cannot be out of date and nothing new tells the redraw anything;
    the picture is still drawn from its settings every frame (it moves while playing). FILTER is now 1,466
    rectangles, 11,708 vertices (the piano roll's is 13,530; every view in `measured.md`). **No texture is drawn into**: a target texture is
    a render-pass switch on a tiled GPU, a new thing for a driver already suspected in two FX crashes, and it needs a
    rule for when it is stale; the kept dials need none. Pinned by `ui_test`'s `testFxDrawingIsPixelForPixel` (every
    dial shape twice over and every effect's picture at rest, turned and playing, in all ten themes, folded into a
    number a theme taken from the drawing as it was) and `testKeptDialsFollowTheTheme`. The GPU draw calls (SDL's
    GLES2 renderer joins runs of rectangles and of letters) stay about 100 a frame, the grid's 80. **Not seen on the
    handheld**: whether the late blocks on FX went.
  - `--frames DIR` with `--shot` keeps every frame drawn (DIR/0000.bmp on): how to see what moves without a
    handheld.
  - What is automated in the scene worked on has a purple name and line in its
    dial, and a purple line under its line of the list. WRITE itself is said by
    the top bar.
  - The places things are drawn are constants in `fx_screen.hpp`, so the
    tests can read the drawn screen (`testTheFxScreenAsDrawn`, with `inked`:
    is this text drawn here in this colour). `app_test --fx` runs just the FX
    screen's tests (about 9 s).
- **SIGNAL is a thin strip across the DEVICE page, just above the hints
  bar** (owner, 2026-11-14: the half-width box in the bottom right was too big
  and left room unused). `ui::scopeStrip`, its places in `ui.hpp` (`kScopeY`
  416, `kScopeH` 36, its label inside at the left in `kScopeLabelW`). The
  synths' MAIN and settings pages, the sampler and the kit end their controls
  at `ui::kAboveScope` (406) and spread them down to it: MAIN's macros are
  `SynthScreen::kMacroH` 114 (was 70), a settings page's rows `settingH(rows)`
  (four rows 82, three 111, two 170, one 346: however few, they reach the
  strip; no empty band), the kit's lanes `kLaneRowH` 45 (was 37), the
  sampler's settings 109 and its recording's picture `kWaveH` 80 (was 40;
  with no recording its words stand in that room's middle). The line is
  placed by `ui::scopeLineY` (full scale 4 rows inside the strip's edges), **its height bent, not to
  scale** (`scopeBent`, the power `kScopeBend` 0.4; owner, 2026-11-14: to scale a quiet recording was
  half a pixel): 30 dB down stands 3 pixels, half scale 11 of the 14; louder is never smaller. A box taller than `kBoxUsualH` (70) moves its value down by half
  the extra (`boxValueDrop`); at 70 and under nothing moves. The envelope
  pages never had the scope and do not. `scope_test` reads it all off the
  drawn screen in BROWN and PAPER.
- **The screen is drawn only when it can have changed** (owner, 2026-11-15: save the battery,
  "I don't want the user to notice"; `app/redraw.hpp`). main.cpp still goes round every 16 ms
  (a press cuts the rest short: below), reads the buttons and runs `App::update`; only `App::draw` and the present are left out on a
  pass with nothing to show. **The picture must be exactly what drawing every frame shows, and a
  button is drawn on the pass it is pressed.** A pass is drawn on a STIR (`Stir` in redraw.hpp):
  any SDL event but a stick's motion, a button held, the stick pushed, the song playing; the
  engine's readouts moved since the last picture (where the song is, the SIGNAL samples,
  every effect meter, MIDI notes and keyboards: `App::readouts`); `App::stirring` (the volume,
  the App's message, the panic notice, the update's answer, plus `Session::stirring`: a fit, a
  recording, a bounce, WiFi on, and the screen's own `Screen::stirring`: a line said for a moment,
  a line over a recording, the list's resting row, the button test). **And the pass after any
  stir** (`kStirAfter`: what ends a timer is drawn), and `kKeepDrawingMs` (2 s) after, as a margin.
  The controls setup, a text size or theme changed, and every still (`--shot`, `--smoke`) draw
  every pass. `--draw-every-frame` draws as before, for measuring.
  - **A new thing that moves by itself says so** (a timer, an animation, anything read from
    another thread or the clock): a bit, set by the App, the Session, its screen's `stirring()` or
    a readout, **and a part in `tests/idle_test.cpp`'s session** that sets it going and then
    leaves the buttons alone. The test draws EVERY pass into a canvas with the margin at 0 and
    fails a pass left out that is not the last picture shown, pixel for pixel, naming the pass,
    the part and the screen. Then it takes each stir away (`Redraw::ignore`) and must fail;
    PLAYING, RECORDING and PICKER are known to be covered by others where it can be shown (`belts`)
    and are not run. `idle_test --quick` is the session alone (about 20 s); `IDLE_PRINT=PART`
    prints each pass's reasons in a part; `--measure` times a pass's drawing on five screens.
  - **The phone's screen has its own answer** (batch H6, `Redraw::screenWanted`, `docs/dev/ios.md`): the same rule
    with the side panel's own stirs (`kStirPanel`, `kStirMotion`) left out. A pass that only the panel needs draws the
    frame with the screen copied from its own texture (`app/screen_texture.hpp`). A new stir is a SCREEN stir unless
    the screen truly cannot show it; only a panel-only stir goes in `Redraw::kPanelOnly`. `phone_test`'s
    `testScreenKept` holds it to the picture as idle_test does the screen.
  - The test makes the sound between passes, as the audio thread does while main.cpp waits, and
    holds it up once (`stalled`): a Stop heard three passes late takes the playhead away with no
    button, which only the readouts see.
  - **The 16 ms rest is four naps of 4 ms, and a press ends it** (gesture audit G06, 2026-11-24;
    `app/pass_wait.hpp`). Before each nap the events that came are taken off SDL's queue and read on
    a copy of the program's `Input`: a button pressed or let go (a trigger or a D-pad sent as an
    axis too, once past its threshold) or a volume key ends the rest, and the next pass reads it at
    once. Before, every pass ended in one `SDL_Delay(16)`, so a press that came during the drawing
    or the rest waited all of it before it was read. **The idle cadence is the owner's rule above
    and is kept**: nothing but a press ends the rest. The stick's motion does not (a resting stick
    that jitters sends a stream of it: `stirred` already left it out), nor a key's repeat, nor the
    window, so with no press a pass is the same 16 ms rest. A press costs at most one pass (one
    picture) more than before; a held button none. The events the rest took are read by the next
    pass first, in order (`PassWait::next`), so nothing is lost or read twice.
    - Only SDL calls every SDL2 has (`SDL_PumpEvents`, `SDL_PeepEvents`, `SDL_Delay`): the
      handheld runs its firmware's libSDL2, of an age not known here. `SDL_WaitEventTimeout` was
      not used: it wakes on every event, the stick's included.
    - Pumping every 4 ms also times a press: SDL2 stamps an event with `SDL_GetTicks` as it queues
      it, and `ButtonEvent::ms` carries that stamp. **TAP TEMPO times a tap by it**
      (`whenPressed`), not by the pass's clock (`lastMs_`, up to a pass out each tap). A tap during
      the rest is timed to within a nap (4 ms); one during the pass's work is stamped when the
      work ends. A ButtonEvent made up (a gamepad gone, a test's) has no time, and the tap then
      takes the pass's clock.
    - `controls_test` holds it (`testTheRestEndsOnAPressAndOnNothingElse`, `testTheRestWithSdl`
      with SDL's make-believe gamepad, `testAPressHasItsOwnTime`), and `easy_test taptempo`
      the taps (`testTapByThePressesOwnTime`). `idle_test`'s pass is still 16 ms: a press's
      shorter pass is a drawn pass, and nothing in the redraw counts the time between passes.
    - **main.cpp must read its events from the PassWait** (`while (wait.next(event))`), never
      from SDL's queue: the rest takes most presses off that queue, and they would sit in it unread
      (the program would ignore most buttons). The tests above model the loop themselves, and every
      other still pushes its keys before the first pass, so none of them could see that line go
      wrong (review of B1, 2026-11-25). **`textviews` runs the program on the `rest-presses` still**
      (`testPressesInTheRest`): SEL held and eight taps of UP pushed from an SDL timer 7 ms apart
      once the passes are going, so most land in a rest; the top bar must read 108 BPM from 100.
      With the poll put back it reads 100 (even SEL's press is lost). What it cannot see: main.cpp
      resting with `SDL_Delay(16)` again instead of `wait.rest` (every press is still read, only
      later); that is the rest's latency, held in `controls_test` on the PassWait itself.
    - Measured (desk, 2026-11-24, `controls_test --measure`, a model of the loop with 1.7 ms of
      work a pass): a pass with nothing pressed 17.8 ms before, 18.2 ms now (the four naps run
      about 0.1 ms over each); a press read after 9.5 ms on average and 17.7 at worst before,
      2.0 and 4.1 now. With 25 ms of work (the handheld's 13 to 20 times, an estimate): 18.5 /
      40.8 ms before, 8.8 / 24.4 now. The whole program left alone on the drum grid (`--demo`,
      offscreen, dummy sound, under strace): a pass 20.05 ms before, 19.92 ms now; its CPU over
      20 s the same within the desk's noise (8.4 to 8.8 s before, 7.9 to 8.3 s now, nearly all
      the sound's threads). **Not measured on the handheld**: what four pumps a pass cost there,
      and how late its presses really were.
  - Measured (desk, 2026-11-15): the drum grid left alone, the whole program for 20 s (software
    renderer, dummy sound): 1.1 s of CPU, against 5.8 s drawing every frame. A pass's drawing in
    the test's software renderer: 1.8 to 2.4 ms by screen; deciding whether to draw: 0.001 ms.
    **Not measured on the handheld**, where the renderer and the present are its own.
- **THE LOADING MARK: one mark wherever the player waits** (owner, 2026-12-04: "I think we need something to indicate
  that a song is loading. in fact, it might be good to make something that is semi-universal to indicate loading";
  `app/loading.hpp`, `ui::loadingMark` / `ui::loadingBox` in ui.cpp, `tests/loading_test.cpp`). Built by Claude from
  that brief; **not seen on the handheld**.
  - **The look**: the word LOADING (and what, where it helps: LOADING SONG, LOADING KIT), small, in `kText`; at the
    right, where it is known, how far (`3/8`, `kDim`); under the words a bar 8 high in `kLine`. Where the files read
    of the files to read are known (`Loading::done` / `total`, 2 or more) it fills in `kTeal` as far as the load has
    got; where not, a fifth of it (`kLoadingPieceParts`) runs across and back in `kLoadingSweepMs` (1.4 s), so the
    wait is seen to be alive. Rectangles and letters only, in the theme's names: the same on a light theme, and at XL
    the words are held at LARGE where they would not fit (`Fonts::within`). **On the phone the bar's ends are at the
    real pixels** (`fillSpan`: a piece moving by a fraction of a 1x pixel is drawn there, not stepped); at scale 1 it
    is the plain fill, as every other bar. No new colour, no new shape: it is the volume box's look.
  - **Where**: `ui::loadingBox` puts it in its own box in the volume's place above the bar (260 x 46, `kPanel` and
    `kLine`), for a wait with no picture of its own (a song opened, a kit put on). Where a wait has a picture's room
    of its own (the sampler's picture, the list of recordings' preview box), `ui::loadingMark` draws the words and
    the bar there, centred, `kLoadingMarkH` (27) tall.
  - **The API**: a wait is a `Loading` (`what`, `done`, `total`, `since` on the App's clock).
    - **A wait in the background** (a recording read off the thread: `Session::trackLoad(track)`) is drawn only once
      `loadingDue` (it has gone on `kLoadingAfterMs`, 250 ms), so a fast read never flickers; before that its room is
      empty. Whatever shows one says so to the redraw: `Session::stirring` gives **`kStirLoading`** while a read is
      under way (it was `kStirFitting` until 2026-12-04: `stretchingBesidesReads` now leaves the read out of FITTING).
    - **A load that holds the screen's thread** cannot wait for a delay: no pass runs while it runs. **So it is
      drawn first and run on the next pass**: `Session::loadWithMark(what, deskMs, load)`. Where `markWorth(deskMs)`
      (the desk's guess times `kMarkHandheldTimes`, 20, the slow end of measured.md's 13 to 20, reaches 250 ms) the
      load waits in `markedLoad()`; `App::draw` draws `loadingBox` and calls `markDrawn()`; the next `App::update`
      runs it first thing (`runMarkedLoad`, which does nothing before the mark is drawn). Otherwise it runs at once,
      as before. One at a time: another asked meanwhile runs the waiting one first (`runMarkedLoadNow`); a step that
      works out where it goes from what is on now (a kit step) runs it first too; B with A held on the kit calls it
      off (`dropMarkedLoad`). The guess is `songLoadMs` / `revLoadMs` / `projectLoadMs` / `kitLoadMs`
      (session_songs.cpp): each recording by its file's bytes (`kReadMsPerMb`, 4.6 ms a MB on the desk: a drum
      lane's read, outline and shape, the dearest), a multisample's every note, a frozen track's file, each DRUM SYNTH
      voice small enough to be made on this thread by its work (`kVoiceMsPerWork`), plus 1 ms for any song. A kit
      counts only the lanes it changes (putKit leaves the rest). The guess itself is 0.03 to 0.3 ms (it reads and
      parses the song file once more).
    - **THE MARK MOVES** (owner, 2026-12-05: "it looks like it draws the loading bar, but there is no movement or
      anything. it makes it look frozen"). The box stays up while the load runs (`markRunning()`), and the load
      draws frames of its own: `Session::paintMarkWith(painter, clock)`, given once by main.cpp (set the App's
      clock, draw, present). `sendSong` counts its steps first (`markSteps`: every drum lane, every track that holds
      a recording); `markStep()` in `loadLane` and `loadTrackSample` counts one and paints when `kMarkPaintMs` (40 ms)
      have gone since the last. So a song shows "done/total" and a fill rising; a load with no count (a kit, a rev)
      still sweeps, as the clock moves in each painted frame. With no painter (tests, stills) nothing is painted.
      No input is read meanwhile. `loading_test` `testTheMarkMoves`.
    - Why not move the song's load off the thread: `sendSong` reads every recording, outlines and shapes it, makes
      the voices and sends the engine thousands of commands on the app thread, and the screens read `LaneSound`s as it
      goes; taking that off the thread is a rework of the Session (which the rules allow: no `Effect` would be held
      in a slot, only recordings read), not a mark. A frame first gives the player the word at once for a fraction of
      the work. **The cost: a long load lands one pass later (16 ms) than before.**
  - **Where it is used** (2026-12-04; desk times from `loading_test --measure`, the handheld 13 to 20 times them,
    measured.md):

    | Wait | Thread | Desk | Handheld (x13 to 20) | Mark |
    | --- | --- | --- | --- | --- |
    | A song opened from the list, a rev opened (eight 20 s drum recordings / stereo) | screen's | 71 to 74 / 94 to 110 ms | 0.9 to 1.5 / 1.2 to 2.2 s | LOADING SONG, drawn first |
    | A song of twelve drum tracks on built-in kits (DRUM SYNTH voices) | screen's | 30 ms | 0.4 to 0.6 s | LOADING SONG |
    | A song with a 12-note stereo multisample on a sampler | screen's | 24 to 30 ms | 0.3 to 0.6 s | LOADING SONG |
    | A song with no recordings / short ones | screen's | 1.0 / 1.1 to 1.5 ms | 13 to 30 ms | none: opens at once |
    | A folder of 8 x 20 s put on as a kit (hold A on KIT + a direction) | screen's | 66 to 76 ms | 0.9 to 1.5 s | LOADING KIT, drawn first |
    | A track deleted, copied or given another instrument in a song of long recordings (`sendSong`: every recording read again) | screen's | 69 ms | 0.9 to 1.4 s | LOADING, drawn first |
    | The sampler's recording or set read (12 notes x 5 s stereo / one 20 s file) | its own | 38 to 76 / 12 to 20 ms | 0.5 to 1.5 / 0.16 to 0.4 s, plus the card | in the picture and the list's preview, after 250 ms, with its count |
    | A kit preset put on / a drum track added | screen's | 1.3 / 0.7 ms | 17 to 33 / 9 to 15 ms | none (never long) |
    | A DRUM SYNTH voice too big for a frame (helper thread) | its own | 4.7 ms at most | 60 to 80 ms | none: under 250 ms; MAKING IT... stays |
    | MORPH's own table (OWN) | its own | 39 ms | 0.5 to 0.8 s | none: it plays ANALOG meanwhile and says OWN: MAKING THE TABLE |
    | MORPH's sixteen built-in tables, at the program's start | its own | 65 to 78 ms (176 on a loaded desk) | 0.85 to 1.6 s | none: made from the start; only a MORPH track added or MAIN drawn in the first seconds waits |
    | A FIT, a lane's hits found | its own | | | none: the lane plays what it had; FITTING stays |
    | BACK UP / RESTORE, a bounce, a freeze | WiFi's, their own | | | none: each has its own line already (SENDING BACKUP 40%, the BOUNCE row) |
    | The last song at the program's start (`useSongFolder` in main.cpp) | screen's | as a song opened | | **not marked**: before the first frame; the start's own wait |

  - **A new wait uses it**: a load in the background gives a `Loading` and draws `loadingMark` when `loadingDue`, its
    stir in `Session::stirring` (`kStirLoading`) or the screen's; a load on the screen's thread goes through
    `loadWithMark` with a guess measured on the desk (a `loading_test --measure` row). Never other words for a wait.
  - Tests: `loading_test` (the words, the wait, the piece across and back, the box drawn in BROWN and LATTE at LARGE
    and XL, the guess part by part, a long song and a rev drawn first and opened the next pass, a short one at once,
    a long folder kit and its put-back, a track copied and deleted in a long song, one at a time, a read stirring
    LOADING not FITTING); `sample_test` (`testPreviewColumnSaysLoading`, `testSamplerScreenSaysLoadingWhileASetReads`:
    nothing before 250 ms, the bar after, full for a set read whole, the piece moving for one file); `idle_test`'s
    part "the loading mark: a read held back, then landing" (`Session::holdLoads` holds a read before it lands, for
    the tests and the stills). Stills `loading` (LOADING SONG over the list of songs, pretended:
    `Session::pretendMarkedLoad`) and `loading-sampler` (with `--samples`: the first recording's read held back).
  - **Mutants**: 34 on the new code, 33 killed (four after tests were added: a count past its total kept inside the
    bar, the bar's rows in the box, a kit put on over the same kit guessed at 0, a voice for the helper thread not
    counted); one showed a redundant line (`markDrawn_ = false` in `loadWithMark`: `runMarkedLoadNow` above it
    already leaves it false), now gone.
- **The help card: every row one shape, chip | JOB | how** (owner, 2026-12-01: "function capitalized and then
  description... something that makes it look cleaner"). The button's chip (the bar's own: `keyWidth`/`drawKey`),
  the JOB in one or two words, upper case, in `kTeal` (the cursor's colour), then how, short, lower case, in `kDim`;
  three aligned columns, every row one line. **A held use is a row of its own with a HOLD chip** (drawn HLD-X, as
  the bar writes it): no "Held:" sentence inside a how, no full stops. The rows are `App::helpRow` (ON EVERY SCREEN
  rows 0 to 10, PANIC the last of them since the STOP ALL SOUND heading went; WITH SEL HELD 11 to 18, START's last,
  `quitWords` QUIT or TURN OFF with `quitHow`); `App::helpColumns` puts the jobs `kHelpGap` right of the widest chip
  and the hows `kHelpGap` right of the widest job, AT THE SIZE DRAWN (the chips grow at XL). A how that the chosen
  size would take past the margin is held at LARGE (`Fonts::within`): **at LARGE and under none is**; at XL the
  longest are, and each fits held (`app_test testTheHelpCardRowsAreOneShape`, which also reads the drawn card: the shape of every row, the columns at every size, with
  either START row). Rows are 19 apart (they were 22), headings 18, the groups 4: nineteen rows and two headings
  fill the same 560 x 440 box. Every fact of the old card is kept; the words were cut to fit the third column
  ("record knob moves in play, on / off"; TURN OFF's how "save the song, turn off": SEL + START saves first,
  main.cpp). `testTheHelpCardDrawsSel` reads every row as drawn (chip, job's colour, how's colour). **Not seen on
  the handheld.**
- **The card's foot is one line under the rows** (2026-12-01): how hard the program works at the left, the battery
  (CHARGING, the cell, BATTERY N%) and `BUILD N` at the right (APOTHECA went from it: with a battery charging there
  was no room). At its longest (the load at 100%, the battery charging at 100%) it fits at XL with the load
  `kLoadClear` clear of CHARGING, so nothing is held at LARGE (`testTheHelpCardSaysTheLoad` reads it off the
  DrawLog at every size: `App::pretendBattery`, still `help-load`). A longer word there needs that test first.
- **The help card says how hard the program works, in its foot** (owner, 2026-11-15; above the battery until 2026-12-01):
  `SOUND 43%  CPU 37%` (**WORST, the worst call in the second, is still measured but not shown**: owner,
  2026-11-17, "not that helpful"). **Every `Engine::render()` is timed** (`LoadMeter`,
  `apotheca/load_meter.hpp`: a steady clock at the call's start and end against its frames at the
  engine's rate; over a second of sound the share and the worst call go into atomics:
  `soundShare`, `soundWorst`, `loadSeconds`). It costs about 50 ns a call (`load_test --measure`:
  0.001% of a 256-frame block). CPU is the whole program from `/proc/self/stat` (utime + stime over
  the wall time over the cores: `app/cpu_use.hpp`), read once a second on the app thread only while
  the card is open, a second after it opens. The App keeps the numbers it draws (`loadShown`), and
  the redraw compares them (`Readouts::load`, `kStirLoad`; a belt in `idle_test`: the card is up
  only while MENU or SELECT is held). `load_test`, `app_test`
  `testTheHelpCardSaysTheLoad`, stills `help`, `help-load`. **Not run on the handheld.**
- **A new `Session` tells the engine what the buses hold** (its constructor).
  The engine starts as a new song in every other way, but with empty buses;
  without this a handheld with no saved song had sends that did nothing.
- **Every screen's `update()` re-reads held buttons from `input` each frame**
  and drops its own "held" flags when they are not held. Trusting the release
  event left A "stuck down" after a screen change.
- **The joysticks are kept open as they come and go** (`app/joysticks.hpp`; a gamepad that dropped
  out was never read again). A gamepad gone or come back lets go of every button (`Input::letGoOfAll`,
  each let-go handed on). **After every event main.cpp asks `Input::pending`** until it says no: a hat
  sends one event for two changes (a diagonal let go, one way straight to another), and RIGHT stayed held.
  A sound card gone (`SDL_AUDIODEVICEREMOVED`) is opened again a second apart. `controls_test`
  (`testAGamepadComesBack`, SDL's make-believe joystick). **The sound card's return is not tested.**
- **The controls setup asks for L3 and R3 after the stick** (gesture audit G05, 2026-11-25; `ControlLearner`,
  `kSteps` 19): L3 was MASTER from any screen (owner, 2026-11-17; RECORD since 2026-12-05, below), and on the
  stock port it never fired:
  with a learned map a joystick button not in it is dropped (`Input::handleMapped`), and SDL's own
  LEFTSTICK is never read then (the gamepad is not opened). MENU, the stick, L3 and R3 may each be let go
  by after `kSkipAfterMs` (8 s); skipping the stick skips L3 and R3 too. **An axis is never L3 or R3**
  (THAT IS THE STICK MOVING: a stick way learned as L3 would press it whenever the stick was pushed). A
  control already in the map is refused at any step, a kept map's too. **controls.txt's first line is
  `apotheca-controls 2` from this setup on** (`ControlMap::version`); a 1 (or no number) with no L3
  (`neverAskedL3`) is asked for L3 alone, once, at the next start (`askOnlyFor`, main.cpp), and written
  again as a 2 whatever the answer. Our firmware's `controls-rg40xxv.txt` is a 1 with L3 in it: not asked.
  **Whether the stock firmware passes the stick's click is not known**: the setup's "THE HANDHELD LAST
  SENT" line will say. R3 has no job in the program yet (asked because the brief asked for both).
  The setup's last line was a promise nothing kept ("hold any button for two seconds just after Apotheca
  starts"); it names the way that is there: SET, CONTROLS, hold A. `controls_test`
  (`testAnOldMapIsAskedForL3Once`), `textsize_test` (every step's words fit their box).
- **The help card with no MENU is SELECT held by ITSELF** (gesture audit G38, 2026-11-25): any other button
  pressed while SELECT is down (`App::selectUsed_`, every screen, set at the top of `onButton`) puts it
  away until SELECT is let go, as MENU + a volume key does (`menuUsed_`). It covered the box above the bar,
  so SEL + B, B, B undid blind. `app_test` `testTheHelpCard`.
- **The bar offers the help card only where it comes up** (review of gesture audit A3, 2026-11-25):
  `ui::gHelpHint` is empty while `busy` (any name keys, `App::typingAName`, and SET's keys and button
  test), so the bar does not end in HLD SEL: HELP or MENU: HELP there. A3 had made every button the
  preset keys', and their bar still offered a card that no longer came up (SET's keys and the folder
  keys had the same wrong hint before). `Font::draw` of an empty text draws nothing, so `hintHelp` and
  `gHintsOver` need no change (the 6 pixels it keeps for the gap are kept). **It is emptied at the END of
  `App::update`, after the screen's own**: the button test closes by itself in `SettingsScreen::update`, and
  set before that, the hint lagged a pass, so the pass the redraw drew lacked it and the next (left out)
  had it (`idle_test`: 485 pixels). `app_test` `testDeletingAPresetSaysItCannotBeUndone`,
  `testTheHelpCard` (the button test).
- **SET acts on A's LET GO on BOUNCE and TRACK NAME, only if nothing else went down while A was held**
  (gesture audit G15, 2026-11-25; `SettingsScreen::aTap_`, `aRow_`): a direction, the stick moving
  something, or any other button calls the tap off, and so does the cursor on another row. Hold A + a
  direction turns a value on every other screen, and here that habit started a bounce on A's press
  (RIGHT then only changed what to bounce). TEMPO keeps the press (tap tempo is A in time); WIFI PAGE,
  HOTSPOT and BUTTONS keep it too (no LEFT / RIGHT there, so no habit to meet). **Hold B a second on a
  bounce under way stops it** (`stopping_`, `kStopHoldMs`, a red bar as NETWORK's forget, the note
  `kStoppingWords`, the hint HOLD B stop it in place of A (working); any other press calls it off). The box
  above the bar then says `kBounceStoppedWords`. `app_test` `testSetActsOnTheLetGo`.
- **One hold length a kind: half a second where undo brings it back, a second where nothing can**
  (gesture audit G29, 2026-11-25, under the owner's "any of my decisions can be reversed if there is a
  more logical method", 2026-11-24; `ui::kHoldUndoneMs`, `ui::kHoldForGoodMs`). Each screen had its own
  1000 ms; the effect's was recorded as "a bar fills for `kDeleteHoldMs`, a second" (pit stop
  2026-11-14, above), and the manual said 1 s for all but the track. An undoable hold waited as long
  as a permanent one, though SEL + B brings it back, and it is what is done most (an effect, a MOD):
  **0.5 s** for an effect (`FxScreen`), a MOD (`ModScreen`, `ModKnob`), EDIT's and VOICE's every box
  back (`KitScreen::kDeleteHoldMs`) and a scene emptied (`SongScreen::kSceneHoldMs`); **1 s** for a
  recording or folder (`SamplePicker`), a song, an own preset (`SynthScreen`, `SamplerScreen`) or kit
  (`kKitDeleteMs`), a network forgotten and a bounce stopped (`SettingsScreen`). **A track keeps its
  two seconds, red only after a quiet half second** (commit 0852245, 2026-11-11: the B tap that empties
  a cell never flashes red), and the update's hold over WiFi its own second (`App::kUpdateHoldMs`, A's
  too). **The bars keep their looks** ("the look is settled": the song row's brass, the KIT stop's 1 px
  line between the name and lane 1, the sampler PRESET's 2 px line). A shorter hold fires more easily;
  undo is what makes that safe, which is why only the undoable ones are shorter. The stills of the
  undoable bars are taken at 300 ms (`stills.cpp`). `app_test testTheHoldLengths`, `modtab_test
  testHoldBTakesASecond`, `copyscene_test testClearGesture`.
- **B on a SET row under PLAYING, LOOK or HANDHELD gives it its usual value** (gesture audit G17,
  2026-11-25; `SettingsScreen::hasUsual`, `usual`): B did nothing on SET's value rows, where B on an
  effect's dial, a sampler setting or a MOD is its usual value, so VOLUME or STICK SPEED had no
  one-press way back. The usual values are the program's own starting ones, named where they start
  (`Session::kVolumeAsBuilt`, `kOctavesAsBuilt`, `kTextSizeAsBuilt`, `kThemeAsBuilt`,
  `ui::kStickSpeedAsBuilt`, `kBrightUsual`, `kRingOn`, `kLightTheme`, `kClickOff`, `kMutesAtOnce`).
  **Not the SONG rows** (TEMPO, CHORD PACK, KEY, SCALE, TRACK NAME): they are the song, not settings,
  and BOUNCE's B is its stop; whether B there should give 120 BPM and the rest is the owner's call.
  The bar says `B default` (fits at XL). **A synth page keeps "B goes back to MAIN"** (the standard's
  "B goes back"; G17's proposal to make it a usual value was not taken). `app_test
  testBOnASettingIsItsUsual`.
- **The tabs go round** (gesture audit G35, 2026-11-25; `App::onButton`, `showTab`): L2 on SONG is SET, R2 on
  SET is SONG. They stopped at both ends, so SONG to SET was R2 five times and L2 on SONG did nothing; no owner
  decision was found for the ends. A quick run of L2 can now carry on past SONG into SET (the audit's trade-off).
  `app_test` `testTabs`.
- **A long list goes round on a PRESS, and a run stops at its end** (G35; `ui::listStep(at, by, count, pressed)`):
  SET's rows (`SettingsScreen::step(by, pressed)`) and the list of songs and its revs (`SongScreen::moveCursor`'s
  `pressed`). A press of the D-pad at an end goes to the other end; a held D-pad running on, and the stick, stop
  there, so a run never carries past the end it was going to (as SONG's scenes already stopped short of the heads:
  "only a press of the D-pad goes onto the head"). The page follows (`goTo`). **Left as they were, on purpose:
  tracks stop** (FX and MOD's L1 / R1, SONG's columns: "nothing in the program wraps tracks", owner, 2026-11-14:
  the hints show which way is left) **and FX's TYPE stops at its family's ends** (owner, 2026-11-14: the bar shows
  no RIGHT on the last, no LEFT on the first). Lists that went round on every move still do (the FX list, KIT's
  rows and columns, synth MAIN, presets with UP / DOWN, the instrument list); SET's KEY, CHORD PACK, TRACK NAME
  and BOUNCE values still go round and SCALE, THEME, TEXT SIZE still stop (values, not the list).
  `app_test` `testTheEndsOfSetsRows`, `testTheSetupScreen`; `save_test` (the list of songs and its revs, a press
  and a run, `Rig::run`); `lights_test`, `theme_test` (the page with it).
- **The drum grid's column is a ring both ways** (G35; `PatternScreen::moveCursor`): down from lane 8 is the tempo,
  then lane 1, as up from lane 1 is the tempo, then lane 8. (BARS is LEFT of the tempo since 2026-11-28, owner:
  one row, `notes-and-mods.md`; before, the ring ran lane 8, BARS, tempo, lane 1.) Down from lane 8 went
  straight to lane 1, skipping both. The brushes and B's drag skip the two stops (`onStep`). `ui_test`
  `testCursorMovesAndWraps`. (The KIT page's lanes have the same one-way ring: down from lane 8 is lane 1, up from
  lane 1 the KIT stop. Not in the brief; left. LEFT / RIGHT on the KIT stop step the kits since 2026-11-28.)
- **On SET, L1 / R1 go to the first row of the heading before / after the cursor's, round the ends** (gesture
  audit G28, 2026-11-25; `SettingsScreen::jumpGroup`). TEMPO to THEME was 11 presses; it is 3 (R1, R1,
  DOWN). (TEMPO to CONTROLS, 17 presses on the stock port before the audit, is one since G35: UP from the first
  row goes round. This note said "3 (L1, DOWN, DOWN)" until the A5 review, 2026-11-25: the slower path.) From
  inside a group L1 is the group BEFORE (THEME, L1: CLICK), never its own first row: one meaning each way. A
  press, never a run; a hold of A on CONTROLS lets go as a move does (`holding_`); while a name or a password
  is typed every button is the keys'; NETWORK's pick (A held) swallows them. **L1 / R1 kept their FX and MOD
  meaning** (the track, owner, 2026-11-14): SET's TRACK NAME and BOUNCE THIS TRACK act on the
  track worked on, and on SET L1 / R1 are the headings, as they are a page in the list of recordings. The bar
  says `L1 / R1 page` (the recordings list's word: "heading" ran 15 pixels over on NETWORK with HOLD A and HOLD B,
  "group" a fraction); it is left off while NETWORK picks or forgets, whose bars are their own. **The panic puts
  the row back** (`App::setRowBeforeShoulders_`, as FX's track). `app_test` `testSetJumpsHeadings` (every row's
  bar fits and says it).
- **The stick runs at its full speed at once, twice the held D-pad's pace, times STICK SPEED** (owner,
  2026-11-25; `ui::stickPerSecond`, `ui::stickWay`, `ui::stickAxes` in `ui.hpp`). **It reverses gesture audit
  G07.** The rule it replaced, as it stood: "The stick on a CURSOR speeds up when it is pushed all the way and
  held (gesture audit G07, 2026-11-25; `ui::StickClimb`, `kStickFullPush` 0.9 after the dead zone,
  `kStickClimbTo` 3, `kStickClimbMs` 1000): a part push moves at the screen's own rate exactly as before; a full
  push held climbs from that rate to three times it over a second and stays there." **The owner's words:** "I
  also wanted the stick to be fast in comparison to the d-pad. As soon as you move it, it goes as fast as you set
  the speed to. Stick for macro moves and d-pad for detailed ones." G07 had seen the same fault (at 75% the stick
  ran slower than a held D-pad: SET 5.25 rows a second against 9, FX 10.5 against 33) and answered it with a
  climb the owner did not want: a part push still crawled, and a full push took a second to get fast.
  `ui::StickClimb`, `kStickFullPush`, `kStickClimbTo`, `kStickClimbMs`, `kStickClimbGapMs` and every screen's
  `climb_` went, with the screens' own step rates (`kMovesPerSecond` on SET, FX, MOD and the sampler,
  `kStickCellsPerSecond`, `Feel::stickCellsPerSecond`, `kStickKeysPerSecond`, `kStickStepsPerSecond`,
  `kStickStopsPerSecond`, `kEditMovesPerSecond`, `kChangesPerSecond`, `kChoicesPerSecond`, `kKindsPerSecond`,
  `kClicksPerSecond`, `kSoundsPerSecond`, `kStepsPerSecond`, `kPresetsPerSecond`, `kChordsPerSecond`,
  `kInversionsPerSecond`, `ui::kStickClicksPerSecond`, `NameKeys::kMovesPerSecond`, `kRepeatsPerSecond`,
  `kDiceHitsPerSecond`, `kRatesPerSecond`, `kLengthStepsPerSecond`, `kCarryKeysPerSecond`, `kCarryStepsPerSecond`;
  the last two but one came back in the [owner-fix] review, below).
  - **How far it is pushed does not matter.** Past the dead zone (`input.cpp`, 0.2 of the travel, kept) it runs
    at its full rate at once, for everything it moves, steps or turns: the `|push|` and the squares went from
    every screen; only the way it is pushed is used. The first move is still at once, where it was.
  - **Its full rate, for anything a held D-pad also runs, is twice the held D-pad's pace for the same thing**
    (`kStickTimesPace` 2): the pace the screen's own `repeat_.due(..., Pace::...)` names, so a list stays a list
    and a cursor a cursor. STICK SPEED is in each screen's dt once (`dt *= gStickSpeed`), so it scales every rate
    exactly once. **At the default 75%: a cursor 50 a second against the D-pad's 33, a list 13.6 against 9.1, a
    click 12 against 8. At 50% the stick is the D-pad's own pace**; 25% is half of it, 150% three times. STICK
    SPEED's default (75%) and range (25 to 150%) stay.
  - **Before and after, a full push at 75%** (moves a second; "climbing" was G07's full push held a second):

    | Where | Before | After |
    | --- | --- | --- |
    | SET's rows, NETWORK's list | 5.25 (rows climbing to 15.75) | 13.6 (list) |
    | SET's values sideways (TEMPO a BPM a step) | 6.75 | 13.6 (list) |
    | the name keys, the password keys | 5.25 | 13.6 (list) |
    | SONG's cells | 18, climbing to 54 | 50 (cursor) |
    | SONG's list of songs | 18 | 50 (its held D-pad runs at the cursor's) |
    | SONG's list of instruments | 18 | 13.6 (list) |
    | SONG, A on REPEATS, up / down | 15 (squared) | 50 (cursor) |
    | SONG, L1 on REPEATS, sideways (the meter) | 2.25 | 50 (cursor) |
    | the drum grid's cursor: steps / lanes | 27 / 13.5, climbing to 81 / 40.5 | 50 / 50 |
    | the drum grid, A on BARS | 2.25 bars | once a push (a choice) |
    | the drum grid, Y on a lane's name (the dice) | 18 hits | 50 |
    | X held on a hit, a lane's name or a note (clicks) | 6 | 12 (click) |
    | the roll's cursor: keys / steps | 27 / 18, climbing to 81 / 54 | 50 / 50 |
    | the roll, Y held: chords / inversions | 5.25 / 3.75 | 13.6 / 13.6 |
    | the roll, A held: a note's length | 7.5 steps | 7.5 steps (its own rate, kept) |
    | the roll, A on BARS | once a push past half | once a push, any push (a choice) |
    | the roll, R1 carrying: keys / in time | 7.5 / 4.5 steps | 50 / 50 (whole steps, both ways in one push: 2026-11-28, `notes-and-mods.md`) |
    | FX's and MOD's lines | 10.5, climbing to 31.5 | 50 |
    | FX's list of effects and a TYPE; MOD's targets and a choice with A | 3.75 | 13.6 |
    | FX's choice dial with A (TIME, TYPE, SHAPE) | 3.75 | 13.6 (twice the list's: a choice) |
    | X on a knob: a MOD's RATE | 3.75 | 13.6 |
    | the sampler's stops | 10.5, climbing to 31.5 | 50 |
    | the sampler with A: SOUND / PRESET | 6 / 6 | 13.6 / 50 |
    | a synth's stops | 12, climbing to 36 | 50 |
    | a synth with A: PRESET, FOLDER, CLOUD's RECORDING / a choice | 7.5 / 3.75 | 50 / 13.6 (a choice: the list's) |
    | the kit's lanes and columns | 12, climbing to 36 | 50 |
    | the kit with A: sounds, FIT, CHOKE, kits | 6 | 13.6 |
    | EDIT's and VOICE's boxes | 10.5, climbing to 31.5 | 50 |
    | VOICE's MODEL with A | once a push past half | once a push, any push (a choice) |

  - **Kept on their own rates, times STICK SPEED, at full at once** (the push's depth ignored, the rate as it
    was): what a held D-pad does not run (A on a SONG cell: its length 3 a second and TRANSPOSE 2 octaves; A on
    REPEATS sideways: the scene's steps, 3), **the list of recordings** (`SamplePicker::kStickRowsPerSecond` 80:
    60 a second at 75%; it was by the square of the push; its held D-pad goes on to 50 a second there, so twice
    the list's pace would have made the stick the slower one), and **values turned in units a second**: the drum
    grid's tempo row (90 BPM) and its fills (a hit's level, a lane's level, nudge, chance, a slice's start: 3),
    SONG's scene tempo with L1 (90 BPM), the mixer (24 dB, 60 pan steps), MACRO (2), a MOD's DEPTH (1.2), FX's
    and MOD's turns (0.9, 1.8), a synth's setting (1.5 of its range), the sampler's settings, EDIT's boxes and
    VOICE's knobs (their range), the roll's level (3), **the roll's note length (10 steps)** (a carried note slid in time, 6 steps, was one
    until 2026-11-28: a carry now goes by whole steps at the cursor's pace, `notes-and-mods.md`), a slice's cut with Y held in the slice view (a quarter second of sound, `kCutSlideSeconds`;
    SLICES AT THE HITS, on merging the sampling lane). A turn is now as fast at the dead zone's edge as all the way over: the fine move is
    the D-pad's.
  - **A choice clicks** (CLAUDE.md: "Choices (a filter type) click once per push; they are not sliders").
    **Once a push, however far and however long**: the sampler's LOOP and EDIT's REVERSE (up ON, down OFF), BARS
    on both grids (1, 2, 4, 8) and VOICE's MODEL; any push past the dead zone, though not a sideways one that
    drifts (`stickAxes`). LOOP, REVERSE and MODEL were once a push past half, the roll's BARS too, the drum
    grid's BARS a 2.25-a-second fill. CATCH's choice with Y held (bars and what, `CatchKey::stick`) is once a push
    too, the larger way (past 0.6 on the sampling lane, merged after). The slice view's SENSITIVITY (A held on the
    lane's name: EVEN, AT HITS 1 to 10) clicks at once and runs at twice the list's pace, as the choices below. **A choice with more values, with A held** (FX's choice dials: the filter
    TYPE, the delay TIME, BAND's SHAPE; a synth's choice, a wave or a type), clicks at once and, held on, runs at
    **twice the LIST's pace** (13.6 a second at 75%), not twice the cursor's its held D-pad was left at (G08's
    "not made slower", the owner's question): the only place the stick does not run at twice its D-pad. At
    the cursor's a push of any length passed several types; at 3.75 a second, before, a push clicked once.
  - **Values turned, not steps run** ([owner-fix] review, 2026-11-25): the roll's note length with A held and
    a carried note slid in time with R1 are free (to any point in a step), where the D-pad goes a whole step.
    (**The carry's slide is gone since 2026-11-28**: it left chords off the grid, which was half of "it does not
    go where I want"; a carry is whole steps and keys, the stick at the cursor's pace, both ways at once.
    `notes-and-mods.md`. The length's stays.)
    At twice the cursor's pace (50 steps a second at 75%, 0.8 of a step a frame) the stick could no longer land
    between the step lines, and the same A-held gesture had its level on its own rate and its length on the
    cursor's. Back on `kLengthStepsPerSecond` 10 and `kCarryStepsPerSecond` 6, push depth ignored, times STICK
    SPEED. `app_test testNoteLevelAndLength`, `testHoldXCarriesANote`, `chord_test` (their counts at 100% as
    before).
  - **Only up / down, not a drift** ([owner-fix] review): where a button held leaves the stick one axis (the
    list of recordings; FX's, MOD's, a synth's, the sampler's turns and lists with A held; the kit's sounds,
    EDIT's boxes and VOICE's knobs with A held), the axis is read through `stickAxes` too: a sideways push
    drifting under half of it turns nothing. By the square of the push, before, the drift crawled (raw 0.3, a
    row a second on the recordings); at the full rate it ran (60). `app_test testASidewaysDriftTurnsNothing`,
    `testChoicesClick`, `picker_test testBigMoves`.
  - **Diagonals** (`ui::stickAxes`, `kStickDiagonal` 0.5): with the depth no longer slowing a move, a slight
    drift off one axis would run the other at full rate. Where a screen reads both axes (SONG's cells, the drum
    grid's and the roll's cursors, a synth's stops, the mixer, A on a SONG cell, Y on BAND's dials) the larger
    always counts and the smaller only from half of it: a real diagonal. Screens that pick one axis
    (`sideways = |x| > |y|`) or lock the first way pushed (`axis_`) keep that.
  - **Named risks**: a row that goes round (the drum grid's steps and lanes, FX's and MOD's lines, the kit's
    lanes, the name keys) goes round in well under a second; the drum grid's lanes, at half the steps' rate
    before ("eight lanes: half speed is plenty"), run at the cursor's now, as their D-pad does; the lists with A
    held (the kit's sounds, a synth's PRESET at 50 a second) pass sounds quicker than each can be heard (the kit's
    were kept at 8 a second, "slow enough to hear each sound": kit_screen.cpp's `kStepsPerSecond` comment,
    removed 2026-11-25; G07 kept them). Each is the owner's "stick for macro moves and d-pad for detailed ones".
  - Tests: `app_test` `testTheStickIsTwiceTheDpad` (the rule; then on SET's rows, SONG's cells, the drum grid,
    the roll, FX, MOD, the sampler, a synth's stops across and down, the kit's lanes, EDIT's and VOICE's boxes and
    the name keys, each from its own call: a push just past the dead zone moves exactly as far as a full one;
    further than a held D-pad at 75%; the same as the D-pad to the move at 50%, over 960 ms of a cursor (32) or
    880 ms of a list (8) once both run steadily; exact counts at 25% and 150%; a drift under half moves nothing
    across, a diagonal both; the kit's sounds and SONG's instruments at the list's pace; since the [owner-fix]
    review the other axis of SONG's cells, the drum grid and the roll on its own), `testTheStickIgnoresHowFarEverywhere`
    ([owner-fix] review: the roll's chords, inversions, carry and clicks, SONG's REPEATS count and meter, a
    synth's macro, each as far just past the dead zone as all the way; A on a SONG cell, a drift is no octave),
    `testTheStickWithAButtonHeld` (a hit's fill as fast just past the dead zone; the dice at its new pace; BARS
    on both grids and VOICE's MODEL once a push, a new hold of A a new click), `wifi_test` (the password keys),
    `mixer_test` and `testHoldYMovesABandTwoWays` (a drift is not the other axis), `app_test --stick` runs them
    all, `testTheStickSpeedAndTheVolume` (SONG at 100, 75 and 50%: 25, 19 and 13 in 24
    frames), `picker_test` `testBigMoves` (the recordings: 59 in 62 frames, just past the dead zone or all the
    way), `feelapp_test` (the clicks, twelve a second), `modknob_test` (RATE), `easy_test` (the carry, SONG's
    REPEATS and meter), `chord_test`, `wifi_test` (NETWORK's list), `ui_test`. Mutants: 46 of 46 killed (the
    push's depth put back on each screen, STICK SPEED scaled twice, the diagonal helper broken or not used, the
    2x dropped, each pace swapped, each old rate put back). **Not felt on the handheld**; how the handheld's
    stick reads near the dead zone's edge is not measured.
- **A held key's repeats are one helper, `ui::Repeat`, on every screen** (gesture audit G08, 2026-11-25).
  Each repeat is counted from when the one before was DUE, not from the frame that saw it, as the list of
  recordings always counted: the cursor's 30 ms was rounded up to two frames' time (about 28 to 31 a second, not the
  33 the manual says), and now is 33; a pace faster than the frames gives several in a frame; a frame held
  up more than `kRepeatStallMs` (100) makes one, not a burst. Each screen names its pace (`ui::Pace`:
  Cursor, List, Click) with `due(now, held, pace)`; `due(now, held, waits, runs)` waits as one and runs as
  another. Twelve hand-rolled copies (`repeatAt_ = nowMs + every`) went. Tests that counted repeats were
  moved to the exact count (`chord_test`, `feelapp_test`, `app_test`). `app_test`
  `testHeldKeysRunAtTheirPace` (the rule, the roll's keys a second, the instrument list, LOOP, the roll's
  clicks), `drumsynthapp_test testHeldKeysOnTheKitPage`.
  - **Brought to the cursor's pace** (the standard calls them cursors): the KIT page's lanes and columns
    (they ran at the list's: a held DOWN is 3.7 times as fast) and a drum synth's knob with A held (0 to
    100 took about 11 s, now about 3). With A held the kit's sounds, FIT, CHOKE and the kits, and VOICE's
    MODEL (models and named voices), stay lists.
  - **The list of instruments runs when held** (it did not), at the list's pace, still going round (G35
    left it going round on every move; a held run now does too). A or B closing it ends the run, so a
    direction still held does not run on over the cells (`testHeldKeysRunAtTheirPace` closes it with each: the
    B half had no test until the C1 review).
  - **The sampler's LOOP clicks once a push of the stick** (`loopPush_`; past half until the owner's stick
    rule, 2026-11-25: now any push, not a sideways one that drifts): up ON, down OFF, as the D-pad and a synth's choices; back in the middle, or pushed the other way (a flick across can pass
    the middle between two frames), the next push clicks. It was turned as a range of one: about 1.3 s of
    full push to flip it.
  - **Not made slower, though the standard would** (the owner's rule in `pattern_screen.hpp`'s `Feel`:
    "faster is better; nobody has ever asked for slower"): the list of songs and its revs, a synth's and
    the sampler's PRESET, FOLDER and choices with A held, CLOUD's RECORDING, FX's choice dials (TIME,
    filter TYPE, BAND's SHAPE with A + UP / DOWN) and BARS on both grids keep the cursor's pace. The
    lists that always waited the cursor's 170 before running at the list's 110 keep that wait (FX's list
    and TYPE, MOD's targets and clicks, the sampler's SOUND with A held, the chord picker). Both are the
    owner's question (the audit's G08 risk: the song list would scroll at 9 a second).
- **A third pace, for clicks** (gesture audit G32, 2026-11-25; `ui::kClickDelayMs` 170, `kClickEveryMs`
  125; the stick had `kStickClicksPerSecond` 8, since the owner's stick rule twice the pace, 16, times STICK
  SPEED: `stickPerSecond(Pace::Click)`): what X held sets on a hit or a note. It was three rates written in the
  screens, "clicks, not a slide": the drum grid's pitch 8 a second, its ratchet and a lane's FEEL 4, the
  roll's ratchet and glide one each 220 ms after 200; the stick the same 8 and 4 on the drums, 4 on the
  roll. **One pace, the fastest of them**, so none clicks slower than it did: the ratchet, FEEL and the
  roll's clicks go twice as fast (FEEL's six clicks end to end in about 0.8 s held; with the stick at
  75%, about 0.8 s then, 0.4 s since the stick's rule). FX's list of effects ran at a bare 200 ms; it runs at the list's 110 (it reaches its end in
  less than a second held). **The list of recordings' faster paces are named in `ui.hpp` as the one
  exception** (`kRecordings...`). CLAUDE.md's "two speeds" line is the owner's to change (changed in
  C4-docs, next).
- **The buttons' standards, as the gesture batches left them** (CLAUDE.md, gesture audit C4-docs,
  2026-11-25, under the owner's "any of my decisions can be reversed if there is a more logical method",
  2026-11-24). The standards are what a new screen copies, so they follow what the batches built; each
  line's reasoning is in the batch's own note, named here.
  - **"A held D-pad has two speeds, in `ui.hpp`: `kCursor...` for cursors, `kList...` for lists and
    choices"** became three paces through `ui::Repeat` (Cursor, List, Click), the recordings list named
    as the one exception, and the stick's climb on a cursor (G08, G32, G07; the climb itself reversed by the
    owner the same day: the stick runs at twice the D-pad's pace, above). A new screen written
    to "two speeds" would have hand-rolled its own repeat and clicked at a cursor's or a list's pace.
  - **"Hold B deletes for good"** became "Hold B deletes", with the two lengths: since G29 the half-second
    holds (an effect, a MOD, a scene emptied, EDIT's and VOICE's every box) are undone by SEL + B, so
    "for good" was wrong for them, and the bar's length is what says which kind it is.
  - **"Hold Y + a direction moves a line where R1 is taken"** is new (gesture audit G37). Carrying is hold
    R1's job, but on FX R1 is the track key (owner, 2026-11-14, above), and the move there had been hold
    Y + UP / DOWN since ff7080c with no standard: a new screen with R1 taken now has one gesture to reuse.
    It says "where R1 is taken" because on the drum grid hold Y + a direction is already the exact chance,
    a hit's slice and the lane dice (`PatternScreen::nudgeExact`), and the roll's hold Y is the chord.
  - Brought in line, each from its own batch: L2 / R2 go round and a long list goes round on a press (G35);
    SELECT's combos on every tab (G03); R1 on the copied cell or scene clears it (G23; G23's other half,
    keeping the copy after a paste, the owner reversed on 2026-11-25: a paste spends the copy, on SONG and the
    grids); a stick
    move is a use of L1 (G31); B during a held pick puts back what it found (G12, G26; the mixer's reset
    stays, owner 2026-11-14); B on a setting is its usual value, a synth page's still goes back (G17);
    one set of name keys with every button theirs (G01), Y held deleting on (G48); X heard as long as held,
    over the song (G33).
- **The list of instruments stands higher when it must** (`SongScreen::listTop`): six rows and what
  goes said under them (another instrument for a track) reached past the hints bar from `kListY`
  (70), so the box rises to end `kListBottom` (8 above the bar); adding a track it stands at 70 as
  before.
- **Hints must fit.** The hints bar drops what does not fit; do not rely on
  that, shorten the words. The bar draws `HOLD` as `HLD` joined to its key by a hyphen (`HOLD A` is
  `HLD-A`, one action: owner, 2026-11-28, "HLD A" read as HLD and A; a direction after it stays an arrow; the hyphen is
  drawn in a space's room, so a hold's chip is as wide as "HLD A" was and no bar moved), `SELECT` as `SEL`,
  directions as arrows, and the one word `dice` as a die (`ui.cpp`): write
  hints in full. `ui::gHintsOver` says how many pixels the last bar was
  short of holding every hint and the help: `app_test`
  (`testTheHintsFitAndSayWhatTheyDo`) holds the SONG screen and the drum grid
  to 0 with either help (pit stop, 2026-11-14: SONG's cell leaves mute and
  solo to the head, the drum grid lists a hit's own jobs on a hit and the
  brushes on an empty step). JAX-EP's MAIN and five pages are held to 0 at
  every stop, A held and not (`testJaxepsHintsFit`). **The piano roll on a note is still 48 to 69
  pixels over** (its help is not drawn): not mended. Since the hint audit (2026-11-28) its A reads `HOLD A level /
  length` (a tap of A on a note does nothing) and `HOLD X fx` (as the drum grid's) so every hint still draws;
  `app_test` holds it to "only the help left out".
- **A hint names the press that does it** (hint audit, 2026-11-28): a tap of A on a hit (drum grid and slice view)
  or a note does nothing, so the bar says `HOLD A level / nudge` / `HOLD A level / length`; an empty step keeps `A
  place`. On a hit `Y chance` (a tap steps it; where the sound starts is Y held, which that bar says). The
  sampler's SOUND says `A pick from list` (a tap opens it, as the KIT's SOUND); PRESET keeps `HOLD A pick one`.
  Pinned by `app_test testTheHintsFitAndSayWhatTheyDo` (`hintKeyed`, now one copy in `tests/canvas.hpp`) and
  `under_test`'s bars.
- **The help card says X held + B empties the effects** (gesture audit G11, 2026-11-24; its own row since
  2026-12-01: HLD-X + B | EMPTY FX | empty a step's effects): X + B empties what X shows on a hit, a lane's name,
  a note and a chord, and no held strip has room for its chip (next rule). `testTheHelpCardDrawsSel` reads it.
- **With X held on a hit, a note or a chord, each button's chip stands under
  the field it sets** (owner, 2026-11-12; `ui::hintsUnder`): no word, the
  field's label says it; the dice alone at the left (a chord: at the right). On a note the
  fourth chip is L1 / R1 under GLIDE FROM, and NUDGE, which nothing sets there, is not drawn
  until X is let go. **The chip and the field take their x from one
  constant** (`kFx...X` in `pattern_layout.hpp`; `kStripHeld...X` and
  `kChordFx...X` in `note_marks.hpp`): never write the number twice. On a
  chord LEFT / RIGHT is under the picked effect's large value at the left
  (`kChordFxSetX`), UP / DOWN under the list's names, and the dice at the
  right-hand end (owner, 2026-11-13). The chips are the bar's own (`hintChip`): do not draw
  another kind. The help's words need eleven pixels clear after the last
  chip, or they give way: they do on a drum hit and a chord, where THROW's
  chip is at the right, and on a note, where GLIDE FROM's is. `tests/under_test.cpp` reads all of it off the drawn
  screen, and that the plain bar is back, pixel for pixel, with X let go.
- **The device writes SEL, never SELECT** (owner, 2026-11-12). A hint's key
  and a help-card key are written in full and drawn short (`keyWords`); any
  other text on the screen is written `SEL` ("also SEL + L1 / R1"); a button's
  name goes through `buttonLabel`, never `buttonName` (that is the word in
  controls.txt, which stays SELECT). The web pages, README and the manual keep
  the full word. `ctest -R words` (`tests/words_test.sh`) reads the sources and fails
  on a string that would show it spelled out; it plants its own faults at the
  end and must catch each (add a plant with a new rule). **It fails erase, remove and rub out
  too** (any form; gesture audit G10, 2026-11-24): the word is delete, a cell is emptied.
- **The lettering's size is a setting, and the program holds TWO sets of
  fonts** (owner, 2026-11-12; SET page, TEXT SIZE: SMALL, MEDIUM, LARGE, XL;
  `kTextPoints` in `ui.hpp`; kept as `text N` in settings.txt, the numbers
  appended, no line reads LARGE). A screen is handed the chosen set;
  `fonts.fixed()` is the other, always LARGE, which every screen was laid
  out at. `main.cpp` loads the chosen set again between two frames when
  `Session::textSize()` changes.
  - **The tight rows are drawn with `fixed()`**, so they are the same pixels
    at every size: the top bar (and the tempo's box), the hints bar and
    `hintsUnder` (inside `ui.cpp`: hand them the set you were given), the
    strip under the drum grid and under the piano roll (`tight` in both),
    anything written over a little picture (a
    recording's seconds in the list), the heads of narrow SONG columns, the
    controls setup. The tests that read a strip or a bar off the screen
    draw at LARGE and hold at every size for that reason.
  - **Everything else follows the setting, and a new text is checked at XL.**
    Where it would not fit its room at XL it is drawn with
    `fonts.within(&Fonts::small, text, room)`: the chosen size if it fits,
    LARGE if not. Never cut it shorter than LARGE cuts it, never move it,
    never change the words. A name cut by width is cut with the font
    `within` gave. A text that stands on a line is placed from the line
    (the roll's OCTAVE: `line - capHeight`), not at a number that was right
    at 12 pixels.
  - **A held text takes its row with it.** What shares a line with a text
    held at LARGE is held too (a song's name and OPEN NOW > REVS; a SET
    row's value and its note; all sixteen step numbers of a roll's bar of
    three figures), and it is placed with the capitals' height of the font
    it is DRAWN in, not the chosen one's. A text that is made at run time
    (a name, a number, what a toast says) is checked at its longest: no
    still shows a ten-W track name or scene 10's 127 STEPS OF 128.
  - **A font loaded again lets its old letters go** (`Font::sheets()` counts
    them; a test holds it), and the fonts are unloaded before the renderer
    is destroyed (`main.cpp`'s end).
  - **`ctest -R text` holds it.** `textviews` has the program draw every
    still it knows at all four sizes (`--texts FILE` writes down each text
    and rectangle; `tests/textfit.hpp` measures them against LARGE: the same
    words, no text out of its box, into its neighbour, or into the bar beside
    it). **A new `--view` goes in `kViews` in `tests/stills.hpp`**; the
    test reads `main.cpp` and fails on one that is missing. `textsize` draws
    the screens the stills do not reach (every FX setting, long names,
    twelve tracks) and checks the tight rows pixel for pixel. A new screen or
    state with words in it gets a `holds(rig, "what")` there.
  - A still at a size: `--text-size xl`.
- **The colours are a THEME** (owner, 2026-11-13; SET page, THEME: BROWN,
  DRACULA, NORD, GRUVBOX, TOKYO, MONOKAI dark, SOLARIZED, GITHUB light: the
  owner, 2026-11-23, "more like common terminal or IDE themes"; they replaced
  BLUE, GREEN, BLACK, PAPER and GREY and took their numbers; `kThemeTable` in
  `ui.hpp`, `kDarkThemes` the first six; LATTE and ONE light, appended 2026-11-28 (below); kept as `theme N` in settings.txt, no
  line reads BROWN, which is the look as built to the number). Each new one is
  its namesake's colours moved in lightness, hues kept, until it met
  `theme_test`'s rules and stood apart from the others (a script, not by hand:
  the rules are below). `ui::kBg` ... `ui::kStop` are
  references into `ui::gTheme`, which `App::draw` (and main.cpp, before the
  controls setup) sets from `Session::theme()` each frame. A theme changes
  colours only, never a size or a place.
  - **A new colour goes through the ten names (or `faded()` of one): never
    numbers of its own.** Each name is a JOB (`ui.hpp` says which), kept in
    every theme; pick by job, not by hue.
  - **A new mark is checked on a light theme** (`--theme solarized`; the tests' light theme is `kThemeSolarized`, PAPER's before). A light
    theme keeps the order of the surfaces (bg the deepest, then panel,
    panel2) with its line darker than them; text on a chip filled with an
    accent or with text is written in `kBg`; a wash is `faded(kBg, ...)`.
    Anything that only works light-on-dark breaks there.
  - **A thing drawn as an object, not a surface, asks `ui::lightTheme()`.**
    The roll's keyboard is the one: by job its white keys were dim and its
    black keys the background, a negative on PAPER and GREY. On a light
    theme the white keys are panel2 and the black keys text.
  - A new theme meets the contrast in `theme_test` (text 7, dim 4.5, an
    accent 4.5 on every surface and under bg letters, accents and the two
    letterings 20 apart in delta E). BROWN is measured, not held to it (its
    dim is 4.16 on panel2), and stays as it is. **Every theme, BROWN
    included:** the cursor's colour 1.4 or more in lightness from purple and
    from dim (PAPER and GREY were 1.12 and 1.01 at first: the cursor's
    outline and the purple line beside it read as one dark border), and the
    four accents 15 apart in delta E as a reader without red or without
    green sees them (simulated, not seen by a person).
  - **`ctest -R theme` holds it.** `themeviews` has the program draw every
    still in all ten (`--themes PREFIX`) and finds, by pixels, any colour
    that is not the theme's or one of its laid over another (`Explain`); a
    new alpha given to `faded()` goes in its list there. **A drum hit's body (its CHANCE: any alpha)
    and the play line's glow over anything are in it** (2026-11-17: the stills play the demo, so the
    glow lands where the clock puts it, and over a ghost hit it failed now and then); a new
    translucent thing that moves with the clock is added the same way. A still in a theme:
    `--theme solarized`.
  - **LATTE and ONE: two more light themes, each with a look of its own** (owner, 2026-11-28: first asked for
    "at least 2 more light themes" for outdoors; ids 8 and 9, appended after GITHUB, so `kDarkThemes` stays 6
    and the four light ones stand together).
    - **First made for contrast, then re-coloured for LOOK the same day.** As first made they were at the most
      contrast `theme_test` allowed (lettering near black on a near-white ground, accents dark) and
      `testTheOutdoorThemes` held them above SOLARIZED and GITHUB. The owner, having seen them: "I don't think
      the new themes look different enough from the others. It doesn't have to be strictly about contrast...
      I can see the others outside with no issue, so let's make them look more different." So the ground
      carries the character now: **four light grounds, four tints**: SOLARIZED cream, GITHUB white-grey,
      LATTE rose-lilac, ONE blue-grey. **`testTheOutdoorThemes` is gone** (it held each above SOLARIZED and
      GITHUB on text, dim, line and every accent, text 15.9 or more); they meet only the rules every theme meets.
    - **LATTE** (Catppuccin Latte): a rose-lilac ground (its pink and lavender), lettering Latte's deep
      violet-navy, lines lavender. The cursor is Latte's **mauve** (a deep violet: the only light theme whose
      cursor is not blue), purple's job its **teal**, brass its **peach** (a burnt orange, not bronze), stop
      its red. The cursor is the dark one (7.2) and the rest light, for the 1.4 cursor rule; the red is
      darkened to 6.2 because peach and red at the same lightness were 13.5 apart for a reader without green
      (the rule is 15).
    - **ONE** (Atom One Light): One Light's **blue-grey chrome** for the ground, its near-white editor
      (`#fafafa`-like) for panel2, so a box stands out as a white card. The cursor is One's **bright blue**
      at the least contrast allowed (4.6: the most colour), purple its magenta, brass its gold, stop its
      crimson `#ca1243`. Here the cursor is the LIGHT one, so magenta, crimson and dim are dark (6.7 to 7.2) for
      the 1.4 rule; the orange-red `#e45649` stays out (beside the gold it was 3 apart without green).
      Its magenta was moved a hair, (116,27,115) to (118,22,108): BROWN's purple, laid on the screen, came
      out as ONE's own purple glow over its purple wash, so `testTheColourCheck` could not have caught it.
    - **Weighed and left**: a sage-green ground (Everforest light, as a third tint): with a green cursor and a red
      stop, the only set that passed the colour-blind rule had an olive cursor. Grey chrome alone (ONE darker grey
      under white boxes, no tint) still read as GITHUB in the stills. AYU and DAWN (Rose Pine Dawn) as before.
    - **Measured** (`theme_test --measure`; accents on bg, the lowest surface on a light theme):

      | Theme | bg | text | dim | line | cursor | purple | brass | stop |
      | --- | --- | --- | --- | --- | --- | --- | --- | --- |
      | SOLARIZED | cream 238,232,213 | 10.61 | 4.93 | 2.18 | 7.54 | 5.31 | 5.21 | 8.83 |
      | GITHUB | white-grey 230,234,239 | 13.07 | 5.04 | 2.51 | 7.28 | 4.68 | 7.08 | 4.52 |
      | **LATTE** | rose-lilac 234,214,234 | 11.27 | 4.89 | 2.15 | 7.21 mauve | 4.62 teal | 4.62 peach | 6.23 red |
      | **ONE** | blue-grey 200,213,235 | 12.41 | 7.20 | 2.08 | 4.64 blue | 6.74 magenta | 4.62 gold | 6.91 crimson |

      Before (for contrast): LATTE text 16.07 on 232,234,246 with a dark teal cursor; ONE 15.98 on 235,235,236 with
      a navy-blue one. Stills before and after, the drum grid and FX at LARGE in the four light themes: made by
      hand from `--theme`, not kept in the tree.
    - Ring colour (LIGHT COLOUR at THEME, hand-picked in `lights.hpp`, not derived): LATTE mauve (its cursor
      now), ONE magenta (its purple; GITHUB's ring is already blue), unseen. FX style: CLEAN, as the light
      ones' (`fxStyle()` falls to it). The WiFi pages do not follow the theme (`web_look.cpp` is BROWN's alone).
    - **Not seen on the handheld**: only the numbers and desk stills.
- **Each tab has an ACCENT, worn by the top bar only** (owner, 2026-11-28: "can we get some slight visual
  differentiation using some of the theme colors on all of the screens?"; `ui::tabAccent`, `topBar`). Slight,
  because the look is settled: no shape, size or place changed, only two things that were already drawn take
  the tab's colour, on every screen of the tab: **the lit tab's fill** (it was teal on all seven; its word stays
  in kBg, as on any chip) and **the 1-pixel line along the top bar's foot** (it was kLine). Which colour is
  picked by the colour's JOB (ui.hpp), so it reads as the same kind of thing it means elsewhere:

  | Tab | Accent | Why that job |
  | --- | --- | --- |
  | SONG | purple | where the song is playing: the scenes in time |
  | PTRN | teal | writing: the cursor's colour, as it was |
  | PADS | brass | a key held: brass is the held cursor's colour (teal until 2026-12-04; see below) |
  | FX | teal | as it was; teal and not brass so INST and FX, side by side, differed |
  | MOD | purple | automation, what moves by itself |
  | INST | brass | the knobs, meters and a value changed (the tab read DVICE until 2026-11-28) |
  | SET | text | the handheld's own: no musical job, the neutral lettering |

  No two neighbours share one (L2 / R2 go round: SET's text and SONG's purple meet there too). When PADS moved next
  to PTRN (2026-12-04) it would have made three teals side by side (PTRN, PADS, FX), so PADS alone changed, teal to
  brass (a held key: the held cursor's colour); the row reads purple, teal, brass, teal, purple, brass, text, the
  same colours in the same places as before the move. Open to the owner (another colour for PADS is a one-line change). Stop (red) is
  never an accent: it means stop, WRITE, delete. **The cursor is NOT the accent**: it stays teal (brass held)
  on every tab, so "the cursor is teal" holds everywhere; a heading or title in the accent was weighed and
  left out (brass headings would read as "changed", teal ones as the cursor). Every chip's contrast is
  `theme_test`'s accent-under-bg rule, which every theme already meets; SET's chip is text under bg letters
  (7 or more). Checked in all ten themes by `themeviews` and by `theme_test` `testEachTabHasItsAccent`
  (which accent per tab, the foot across, the lit tab where it should be, neighbours differ); `modtab_test`
  finds each lit tab by its accent. Stills before and after: Brown and Solarized, LARGE and XL.
- **THE TAB'S TINT and FX's group colours** (owner, 2026-12-05: "I feel like the FX screen does not have enough
  visual differentiation within the theme. it looks like it's all one color. I would like a little more
  differentiation throughout the app ... subtle, but more than there is now"). Two things, still no shape, size or
  place changed:
  - **Every tab's boxes lean to its accent** (`ui::tintForTab`, called by `App::draw` after `useTheme`): kLine
    moves `kTintLine` (32%) of the way to the tab's accent, kPanel and kPanel2 `kTintPanel` (6%). One place, so
    every screen of a tab wears it, the top bar and the dials' tracks included. SET's accent is the lettering, so
    its boxes go a little lighter (darker on a light theme). The ten names are still the only colours:
    `mixed()` (ui.hpp, once side_panel's own) makes a colour of two of them.
  - **FX's three groups each wear a colour** on a 2-pixel edge inside the left of each line (`groupEdge`, kGroupEdgeAlpha
    190) and on its tag (the dim lettering 55% toward it), and on the pane's heading box while one of its lines is
    picked: the track's lines teal, the buses' purple (what every track shares), the master's brass. The cursor stays
    teal on all of them.
  - `theme_test`'s colour check knows the tints (`drawnOf`: the ten and twelve tinted surfaces);
    `testTheTabsTint` pins the tint on every tab and the FX edges, in every theme (four mutants caught). The pane's
    edge and the tags are seen in stills only. **Not seen on the handheld**: desk stills, Brown and Solarized.
- **The SET page is five groups under headings, and shows as many rows as fit** (owner, 2026-11-17:
  "enough rows now"; `SettingsScreen::Row`, `groupOf`, `groupName`): SONG (TEMPO, CHORD PACK, KEY,
  SCALE, TRACK NAME, BOUNCE), PLAYING (CLICK, COUNT IN, MUTES, RECORD), LOOK (TEXT SIZE, THEME, PIANO
  ROLL), HANDHELD (VOLUME, BRIGHTNESS, STICK LIGHT, LIGHT COLOUR, RING LEVEL, STICK SPEED, TURBO), SETUP (WIFI PAGE,
  NETWORK, BUTTONS, CONTROLS). The heading of the first row in view stands above the rows (`kHeadingY`); every
  other heading in view takes `kHeadingGap` before its group's first row. So **twelve rows are in
  view with one heading among them, eleven with two, ten with three** (`placeY`, `fits`, `kPageFoot`;
  `kRowsShown` 12 is the most). It moves one row at a time (L1 / R1 a heading, and a press at either end goes
  round: G28, G35 above), by as little as shows the cursor, and
  leaves no room empty under the last row. **The page counts PLACES, not rows** (`here`, `placeOf`,
  `rowAt`; `firstShown` is a place): a row that is not on this handheld is passed by. **A group's
  first row must always be here** (a heading stands on it): only BRIGHTNESS, STICK LIGHT, LIGHT
  COLOUR, RING LEVEL, TURBO, NETWORK and HOTSPOT can be missing. A new row costs its place in `Row` (the numbers are kept nowhere: a setting
  is kept by its word in settings.txt) and its group in `groupOf`. An UP arrow after the top heading
  and a DOWN arrow after the last heading in view say rows are out of sight.
- **TURBO: the processor's 1512 MHz step, OFF until turned on** (owner, 2026-12-01: "build the TURBO switch,
  off by default"; `app/turbo.hpp`, `Session::setTurbo`, `lights_test` `testTurbo`). Our firmware's kernel marks
  the H700's 1512 MHz step `turbo-mode` (`os/board/rg40xxv/patches/linux/0200-h700-update-opps.patch`), so Linux
  keeps the cores at 1416 MHz (governor "performance") until `/sys/devices/system/cpu/cpufreq/boost` is 1 (or
  `policy0/boost`). **No new card image**: the program finds the switch itself, only where the system is ours
  (`APOTHECA_OFF_MARK`, which only our `run` sets) and the file can be written (Apotheca is root there).
  `APOTHECA_TURBO` names another file (the tests). The port touches nothing and has no row. The row (HANDHELD,
  after STICK SPEED) shows the clock now beside ON / OFF (`scaling_cur_freq`), so whether this chip's speed grade
  has the step at all shows on the handheld (the step's `opp-supported-hw` is 0x2a). **The owner's handheld has no 1512 step** (2026-12-02: its speed grade is bin 0 or 2, which the H616/H700 table holds to 1416; the stock firmware ran it at 1512 regardless). Letting it in would mean a new card image (1512 for bins 0 and 2 at 1.16 V): **the owner said leave it** (2026-12-02); look again only if SPEED TEST says the busiest songs need it. Kept in
  settings.txt only when ON (`turbo 1`); put to the switch when the program starts. A reboot puts the kernel's
  own OFF back until Apotheca starts. Still: `setup-turbo`.
  **The row is shown only where the kernel lists a faster step** (`scaling_boost_frequencies`; owner, 2026-12-02,
  SPEED TEST with TURBO on, every core still 1416: "I don't think that this chipset can run at 1512 MHZ"), so on the
  owner's handheld it is gone; `lights_test` holds it.
- **The METRONOME is added after Catch and before the volume, and never reaches a bounce**
  (easywins batch 2, `docs/plans/easywins-plan.md`; `Command::SetClick`, `Engine::addClick`). Off
  with nothing sounding it adds nothing: the output is as it was, to the bit. Only the live engine
  is told (`Session::syncClick`); a bounce's engine is its own. **COUNT IN is OFF / 1 BAR / 2 BARS
  (`countin 0..2`; owner, 2026-12-02: "only during recording, I don't like it when I am just trying to
  listen")**: `d` is the scene's first bar times the bars, and only with RECORD on. **L3 from stopped
  is a take** (`Session::recordKey` → `recordTake`, `takeOnly_`; it was the PADS tab's held START until
  2026-12-05): RECORD on for it, off again however the song stops (`syncSong` sees `!playing`), and never
  saved on (`midirec` writes 0). RECORD already on from SET stays on, and so does RECORD turned on by L3
  while playing (a hand's switch, as SET's). So a plain START after a take only listens. **The COUNT IN is `Play`'s `d`**:
  the Play waits aside (`countPlay_`) and `startPlaying` runs where the count's last step ends, on
  its sample. The Play is counted as taken when it ARRIVES (`playsTaken_`), so a count called off
  by Stop still agrees with the app's count of Plays (AT END STOP). Anything new that starts the
  song goes through `startPlaying`; anything that stops it calls the count off (`stopPlaying`, Panic).
- **L3 (the stick pressed in) is RECORD wherever there is something to record** (owner, 2026-12-05: "I've had a
  rethink about recording. I would actually like the stick click to be record wherever there is a record function.
  I think right now it's hold start, and I don't like that. also, the current stick click just takes you to the
  master, which I dont think is super useful. let's update that everywhere it is used"). `App::onButton` sends L3's
  press to `Screen::recordKey()` (empty by default: nothing) and never to `onButton`; not in a panic, and the name
  keys still have it first (`typingAName`). Where it records:
  - **What is played, written** (`Session::recordKey(song)`): PADS (a track with an instrument), the drum grid (a
    drum track) and the piano roll. Stopped: `recordTake` and then play (PADS plays the song, the grids the scene's
    loop, as each one's START does), so COUNT IN counts it in. Playing: RECORD on or off, playing on.
  - **Audio from the input** (`toggleRecording`): a kit's lane (A not held; not the KIT stop), the sampler's every
    stop (PRESET too, where R1 saves), CLOUD's and MORPH's every page, and the list of recordings from any of them,
    full or not (`SamplePicker::recordKey`: the list put back, then the screen's record job). While a take waits or
    runs L3 stops it from any of those stops (the KIT stop too). **L3 is the only record key** (owner, 2026-12-05,
    the same day: "L3 should always be the record. I like the consistency"): R1 recorded on a lane, the sampler,
    CLOUD's RECORDING and the empty list, and stopped a take anywhere; it does none of that now, and the hints and
    the recording line say L3. EDIT, VOICE, the automation lane and a MOD held with X keep their buttons.
  - **Nothing** on SONG, FX, MOD, SET, a synth with no recording, an empty track. A USB keyboard writes from any
    screen with RECORD on, but L3 arms it only where X or the pads are a key (the owner listed the screens).
  - **PADS' START plays and stops on its press**: the half-second hold (`kRecordHoldMs`, its bar under RECORD)
    is gone, so nothing waits for a let-go and nothing starts and then stops (the owner's point of 2026-12-02 still
    holds). The hint bar says `L3 record` (`START play/stop`, `L1/R1 track`, `STICK mode / octave`: fits at XL).
  - `pad_test` `testPadsL3Records`, `testL3RecordsOnTheGrids`, `testPadsL3CountsIn`; `sample_test`
    `testL3Records`, `testL3StopsATakeFromAnyStop`; `app_test` `testL3IsNoLongerTheMaster`. **Not tried on the handheld**: whether the
    stock firmware passes the stick's click on is still not known (the controls setup's "THE HANDHELD LAST SENT").
- **A press aimed at the 1 after a COUNT IN lands on the 1** (owner, 2026-12-04: "when I press a button for a note
  to hit on the 1 it always misses. it never registers directly on the 1"; `tests/countin_test.cpp`). **The cause
  was two things.** (1) Live recording (`padNoteOn`, `padDrumHit`: the PADS tab, X on the roll and the grid, a USB
  keyboard) gave up on any press while `project.playStep` was -1, and it is -1 for the whole count: a press a
  little early, in the count's last moments, was never written. (2) A press was judged by the FRAME's copy of the
  step (read at the last `update`, a pass ago, 16 ms on the desk and more on the handheld) and the engine's live
  `playPart`. A press just after the 1 found the copy still in the count (-1: lost) or, at a loop's wrap, still on
  the bar's last step with a small part: written on step 16 of the bar before, a step early. Mid-bar the same
  mismatch put a press just after a step began on the step before it. **The rule now:** a press is judged by
  where the engine is AT the press (`Session::pressLands` calls `readPlayhead` first, the same snapshot `update`
  takes), and the step and how far into it come in ONE atomic read (`Engine::where`, `where_`: part, step + 1 and
  the count's steps left + 1 packed in 32 bits), so they cannot disagree. **The nearest step, across the count's
  end too:** in a step's first half, on it; in its second half, the next; in the count's LAST half step, the song's
  step 1 (pending with step -1, written by `writePending` once the song's first step has begun; `writePending`
  keeps what waits while playing with no step yet, and lets it go only at a stop). Earlier in the count, nothing
  (no step of the song is nearer). So **a press may be up to half a step early (62 ms at 120 BPM) or up to half a
  step late and still land on the 1**, for 1 and 2 bars of count and at every wrap. Not changed: the output
  latency (the click is heard a sound block after the engine plays it, so a press aimed at the heard click comes
  that much late; it is inside the half step at the handheld's block size, not measured on it).
- **THE LEAN TO THE 1** (owner, 2026-12-05: "I still don't think that this is recording on the one of the beat. I
  think I might be a little to early and it is pushing it to the end of the bar, not the beginning. is there a way that
  we can make that prefer the 1"). Half a step early was not enough on the handheld. **A bar's LAST step (the bar's
  own `barSteps`, so a 12-step bar's step 12) gives way to the next bar's 1 from a quarter of the way in, not half;
  a COUNT IN's last step the same** (`record_quantize.hpp` `pressGoesNext`, `kNextFromBeforeTheOne` 0.25). So up to
  three quarters of a step early (94 ms at 120 BPM) lands on the 1, inside a cell (bar 1's end: bar 2's 1) and at the
  wrap. Every other step is still the plain nearest (half). Why a quarter and not the whole step: step 16 must still
  take a press aimed at it, which comes on time or a little late, so its first quarter keeps it. Below 100% the
  nudge of a leaning press is (part - 1) x (1 - Q), held to -0.5. `countin_test` `testTheLeanToTheOne` and the
  wrap and count tests' new places; four mutants killed. **Not tried on the handheld**: whether a quarter is enough
  for the owner's hands is theirs to say (0.25 is one constant).
- **QUANTIZE: the step is chosen as at 100%, then part of the press's distance from it is kept as its nudge**
  (owner, 2026-12-04: "quantize on by default, the player can change how strict it is, and turn it off"; one setting
  for the whole handheld, OFF / 25 / 50 / 75 / 100%, the usual 100%, `quantize` in settings.txt, written only when not
  100%; `app/record_quantize.hpp`, `tests/countin_test.cpp`). `pressLands` picks the nearest step exactly as before
  and hands back `pressNudge(from, Q, late)`: `from` is where the press was from that step (part, or part - 1 when it
  lands on the next: across a COUNT IN's end too), `late` is **one sound block (`kPressLateSeconds`, 384 frames, 8
  ms; 0.064 of a step at 120 BPM) taken back off the press's place for the NUDGE ONLY** (the player plays to what
  they hear, a block or so after the engine made it), and nudge = (from - late) x (1 - Q), held to -0.5..0.5. **The
  block is a guess from the buffer's size, not measured on the handheld**, and the pass between a press and its
  being read (up to 16 ms) is not taken back. The step is never moved by it, so **100% is what it was to the bit**:
  a note's nudge 0, and a drum hit's nudge LEFT AS IT WAS (a hit played over one nudged by hand keeps the hand's
  nudge, as recording always did; below 100% the press's own replaces it). A press that waits for its step
  (`PendingHit`, `Recording::nudge`) carries its nudge. A late nudge is always smaller than how far into the step
  the press was, so the engine never plays the written hit a second time in the step it was heard in; an early one
  is written after its step has begun, as before. The USB keyboard records through `padNoteOn` / `padDrumHit`
  (`hearMidi`), so it is quantized the same.
- **KEYS AND CHORDS RECORDED AS PLAYED** (owner, 2026-12-06: "I am still having a hard time catching the chord that I
  am trying to play on the pads in a piano roll on the one", and "it doesn't always catch right, it repeats randomly,
  and some of the lengths are much shorter than I played them, even as I was monitoring them back"). Seven faults in
  `Session::padNoteOn` / `writeNoteOn` / `padNoteOff` and `PadsScreen`, each reproduced on the desk first
  (`tests/padrec_test.cpp`, the countin rig), none heard on the handheld:
  1. **Held across the loop's wrap: a step long.** The let-go was measured as where the CELL was, modulo its length,
     less where it began: a 1-bar loop held to the next 1 read 0, then 1. Now **a held note grows with the playhead**
     (`growRecording`, once a frame from `update` and at the let-go): `reached` is the furthest place in its bar seen
     while held, and its bar is known by where the song was (`playBar`, `playRepeat`, `playPass`, the cell's bar).
     Once the song is in another bar, or the same bar again, the note is held to its bar's end (the most a note is)
     and its recording is over: the let-go after it changes nothing.
  2. **Lengths rounded down, judged from the frame's copy.** `padNoteOff` now reads the playhead first, and a let-go
     length is to the NEAREST step from the note's step (3.8 steps held: 4). A short tap is a step.
  3. **A key struck again moved its own note.** `writeNoteOn` took any note of the key that COVERED the step
     (`NotePattern::at`) and rewrote its step and length: pass 2 on a held note took pass 1's away, and a re-press
     (or a bouncing button) moved the note and cut it to a step. Now only a note that STARTS on the step is played
     over; one begun before and still sounding there is ended there, and the key is a new note.
  4. **A held note was a step long in the bar until its let-go.** Held across the wrap, the engine struck that
     one-step note again on the next time round; a lost let-go left it a step long for good. **Chosen: grow it**
     (each frame, as far as it has sounded, rounded up; sent to the engine only when its length changes), not a
     "held" mark the engine skips: no engine change, no new command, and a let-go never seen still leaves the note as
     long as it was held. The next time round plays the recorded note, as a loop recording does.
  5. **A let-go seen after a slow pass was dropped.** `PadsScreen` ended the recording only if the let-go came within
     100 ms of the last pass that saw the pad held (`kLetGoWindowMs`, meant for "a let-go missed while hidden"; but
     the App polls the pads on every tab, so the only case it caught was a slow pass, and the handheld has them).
     Gone: a pad's let-go always ends what it wrote.
  6. **A chord's keys were judged one at a time**, so keys a few ms apart fell either side of a line (the lean before
     the 1, a step's half way): the first on the bar's last step, the rest on the 1. Now **keys within
     `kChordWindowMs` (35 ms) of the chord's first, on one track, are one chord, and it lands where its LATEST key
     lands** (`Session::chordKey`): keys already written on the step are taken off it and wait for the next with it;
     keys a COUNT IN's early part let fall are written on the 1 with it. The window's clock is `songSteps_`, where the
     song is in steps running on across bars (`readPlayhead`), so it is the sound's time, not the frame's. Why the
     latest: at the bar line the later landing is the 1 the chord was aimed at; mid-bar either is defensible, and one
     rule is easier to trust.
  7. **CHORDS legato lost the shared keys.** C held, then Em: Em's E and G were already sounding (C's), so they were
     neither struck nor written, and C's E and G ran on to Em's let-go. Sound is still struck once (`sounding`), but
     **the recording is the pad's own**: a key shared with a pad still held is written again for the new pad (C's
     note of it ends there) and the new pad OWNS it (`Held::owns`); only the owner's let-go ends what is written.
  The roll's X on a chord in hand and a USB keyboard go through the same `padNoteOn` / `padNoteOff`, so they gain the
  same. `padrec_test` failed 17 checks on the code before and passes after. **Mutants**: 16, 15 killed (one after the
  let-go test was given a long pass); one equivalent: `songSteps_` counting a bar's rest when the song moves on (made
  1000 steps). `chordKey` moves keys only when a later key lands on the NEXT step, and a key in the next bar is at
  least 0.75 of a step after one that landed on the bar's last step (the lean), longer than 35 ms below 385 BPM.
  Three more on `chordKey`'s move: the `written` guard killed; its pitch and step checks survive as guards no input
  reaches (`writeNoteOn` ends a key's earlier held note before it writes, so a held key in the chord is the note the
  chord wrote, on its step). Kept against a slot changed meanwhile.
  **Not heard or played on the handheld**: whether 35 ms is the right window for
  the owner's hands is theirs to say (one constant).
- **BRIGHTNESS and STICK LIGHT are the program's only where the system says so**
  (2026-11-17, `app/lights.hpp`, `docs/plans/lights-plan.md`, `tests/lights_test.cpp`):
  `APOTHECA_OWNS_SCREEN=1` and `APOTHECA_STICK_LIGHT=/dev/ttyS2`, set by our
  firmware's `run`, never by the port. Elsewhere nothing is written and the two
  rows are not shown. **`bl_power` is apotheca-power's, never written here** (the
  kernel keeps a screen at bl_power 4 dark whatever `brightness` says). The ring is
  a GPIO switch (`rgb:kbd_backlight`, on/off) plus a controller on UART5 that takes
  ROCKNIX's 51-byte frame; every file is written only when what it should say
  changes, on the app thread (`Session::update`). MENU + a volume key is the
  brightness (`App::volumeKey`). **The owner has seen ON and BEAT work** (2026-11-17).
  **STEPS goes round once a SCENE** (owner: once a bar it "completes all the steps before the scene
  is up"): `RingPlace` carries the scene's step and its length (`Project::sceneSteps`), the lit LED is
  the share played, brass on a bar's first step; a one-bar scene is as it was. **LIGHT COLOUR**
  (`LightColour`, `ringColours`; a row shown only where STICK LIGHT is; `lightcolour N` in
  settings.txt, left out at THEME): premade colours, TRACK (twelve hues, the track up) and RAINBOW (a
  hue a LED, turning a LED a beat). **The owner has seen the colours and likes them** (2026-11-17).
  **THEME's colour on the ring is the theme's own cursor colour** (`ringThemeColour`; owner, 2026-12-02: the
  earlier picks by name, DRACULA purple, GRUVBOX orange and the rest, "do not fit any of the other colors in the
  theme"): the `teal` of its kThemeTable row, its hue exactly, as bright as the LEDs go and at least 60% saturated
  (pale shows white on a LED). BROWN's is still BRASS (the owner's word). `lights_test` `testRingFollowsTheScreen`
  holds each within 3 degrees of its screen's hue; a new theme must be given one (a `static_assert` counts). A bar's first step is brass, or white where the ring is too near brass (`ringFirstFor`).
- **NETWORK: our firmware's WiFi is joined on the SET page** (2026-11-18, `docs/plans/firmware-plan.md`
  section 14 on branch `firmware`; `app/wifi.hpp`, `tests/wifi_test.cpp`). The row is under WIFI PAGE,
  **only where `APOTHECA_WIFI` names the system's `apotheca-wifi`** (`Session::wifiHere`; the port: no row,
  nothing runs). **Every call is on the `Wifi`'s own thread, one at a time in the order asked** (no frame
  waits; a status or a scan already waiting is not asked twice); it touches only its own answers, under
  its lock, and the app thread reads a copy (`now()`). `Session::update` asks the status every second
  while the page is on, on every screen, and a scan at once and every 10 s while the row is up
  (`wifiLooking`). **No scan again while a network is being joined or is joined** (2026-12-06, the owner:
  joining unsteady, the page not loading): a scan takes the radio off its channel for two to four seconds,
  which can spoil a join's handshake or address, and stalls the page, and the NETWORK row is where the
  address is read, so the player sits on it. Only the first look happens then (hold A needs a list);
  a wrong password, NOT FOUND or OFF looks every 10 s as before. `wifi_test`. **The password goes on the program's stdin, never its words, never a log**, and is
  written over after. Hold A + UP / DOWN picks from the list as it was when A went down (a scan landing
  meanwhile moves nothing), let go joins: saved or open at once, else the keys in their PASSWORD mode
  (`passwordButton`: three sets of forty, X the next set, 8 to 63; the track name's keys are as they
  were). Hold B a second forgets (`kForgettingWords`). **`status`'s `joined NAME ADDRESS [HOSTNAME]` is
  read from the right** (a name may hold spaces); the hostname (`apotheca.local`, `apotheca-2.local`)
  is said beside the address, never instead (`Session::transferName`: the WIFI PAGE row in the medium or
  small of LARGE, the list of songs on a line of its own with one row fewer). A still pretends it all
  (`Session::pretendWifi`): `setup-network`, `-held`, `-keys`, `-forgetting`, `-long`, `-songs`. **The
  system side is built** (2026-11-18, branch `firmware`: `/usr/sbin/apotheca-wifi` on wpa_supplicant,
  udhcpc and avahi; `qemu-test.py` joins made-up radios). **Not run on a handheld.**
- **FOLLOW: the drum grid, its slices and the roll show each bar as the playhead comes into it**
  (owner, 2026-11-18; `app/follow_bar.hpp`, one rule for both grids, `tests/follow_test.cpp`): only
  while the song plays the scene on screen; never while a button is held or the stick pushed, nor
  `kFollowRestMs` (1.5 s) after, so a bar looked at by hand stays until the playhead next enters a bar.
  The cursor keeps its step.
  **The bar the song starts in is always shown** (owner, 2026-12-05: "if I am editing the last bar in an 8 bar
  cell and I press play, I think the view should move to where the playhead is (so the first bar) ... it does it
  for other bars, just not 1"). START itself is a button held, so the rest above kept bar 1 from being shown and
  only bar 2 was. Now the first bar entered after the song starts here (or comes into this scene) is shown at once,
  START held or not; the bars after keep the rest. Back to the last bar: hold L1 + UP (round the ends). The FILL
  looked at by hand still holds (below). `follow_test` `testTheRule`, `testTheFirstBarOnBothGrids`.
  **A cell's FILL looked at by hand holds the view still** (F2-fill-screens, 2026-11-25: the plan's question 3,
  "Should it hold still on the FILL instead (recommended)?", approved with the plan; the rule's change is
  Claude's, open to the owner). The rule above, quoted: "a bar looked at by hand stays until the playhead next
  enters a bar" (and 1.5 s after the controls rest): on the FILL, which plays once in REPEATS rounds, that took
  the view back to the bar playing a moment after the player stopped pressing, in the middle of drawing it.
  Now, while the view is on the FILL because the player put it there, or worked on it there (anything held or
  pushed while it is shown), no bar entered moves it, however long the rest; only the player moves it off. A
  FILL that FOLLOW itself showed (it played) is followed on from as any bar. `BarFollow::step` takes the bar
  shown and whether it is the FILL, and remembers the bar it last put the view on (`put_`). The playing bar is
  `Project::cellBarPlaying` (the FILL's place while it plays). `follow_test` `testTheFillRule`,
  `testTheFillOnBothGrids`.
  **The roll's keys follow the notes too** (owner, 2026-11-24; `keysToShow` in follow_bar.hpp, `NoteScreen::followTheNotes`):
  when FOLLOW shows a bar, the keys go to the stretch holding the most of its notes (then the most of their length,
  then centred on them, then nearest where they were); a bar with none leaves them; the cursor, if left out of view,
  goes to the nearest key shown. Read only (the const `pat()`: the writable one makes a scene's piece).
  `follow_test` `testTheKeysRule`, `testTheRollsKeys`.
- **SCALE's OFF reads CHROMATIC** (owner, 2026-11-18: "no key" was not seen as there; `scaleName`):
  the number in songs is unchanged.
- **The one colour on the screen that is not the theme's: a track's ring colour on its SONG head**
  (owner, 2026-11-17: "a little color identifier to the tracks"; a deliberate exception to "a colour
  goes through the ten names"). Only while LIGHT COLOUR is TRACK on a ring that is here and lit
  (`Session::trackColoursShown`): a bar `kHueMarkH` high along the head's foot in
  `ringTrackColour(track)`, a dim line over it for an edge on a light theme, drawn AFTER a muted
  head's dark wash (so it is flat and as bright), clear of the M / S and mixer marks at the top.
  `themeviews`' `Explain` knows the twelve hues as flat colours; `lights_test` `testTrackColours`
  reads the heads in BROWN and PAPER at 2 and 12 tracks. Not on the top bar's track name (no room
  that is not a tight row). Anything else that wants a track's colour asks `ringTrackColour`.
  A row's bar starts after its value's words and ends short of what is said
  at the right, at every text size (`SettingsScreen::barPlace`: BOUNCE's
  WORKING 37% / TAIL 12 S; VOLUME's and STICK's stay at 250, 110 wide).
- **A check of what is DRAWN uses `tests/canvas.hpp`**: a 640x480 screen in
  memory with the program's lettering. `ui_test` looks at the hints bar's
  pixels and `app_test` at the help card's boxes; a check of the text alone
  passed with the bar drawing the key as written.
- **The tabs' order: SONG, PTRN, PADS, FX, MOD, INST, SET** (owner, 2026-12-04: "can we put the PADS view directly
  next to the PTRN view (on the right)? basically just swap INST and PADS"). `View`'s order is the tabs' order
  (`kTabNames`, `kTabTags`, L2 / R2's walk in `App::onButton`, the top bar), and a `View` is never saved by number:
  not in settings, song files, the designer page or the hot spots (they name tabs by word); `crash::note` logs the
  number, read by a person. PTRN to PADS is one R2; PTRN to INST is now three presses either way (it was one R2).
  `modtab_test` pins the order; `app_test` `testTabs` walks it.
- **PADS' PLAY modes on a synth track** (owner, 2026-12-01: "I think we also need a selection for melodic
  instruments. Chords or single notes. and maybe even notes within the chord or the key"; `app/pad_play.hpp`,
  `PadsScreen::stick`). NOTES (as PADS always was: the scale's keys up from the octave's C), CHORDS and CHORD NOTES.
  - **CHORDS is the song's chord PACK** (owner, 2026-12-04: "can we make it so the chords that show up on the pads
    are part of the pack that you have selected?"; SET's CHORD PACK, `Session::packIndex`; until then a triad on each
    degree of the key). Decided, each open to the owner:
    - **Eight to a page, in the pack's own order and voicing** (its sevenths, ninths, spreads, slash basses: what the
      pack's writer chose), lowest key first. Pads past the pack's end are silent (`--`, no mark): a pack of 7
      (Luminous, Moonlit) leaves pad 8 empty, Plain C's 13 leave three on page 2.
    - **The pages are on the stick's LEFT / RIGHT walk, one click each**: NOTES, CHORDS 1-8, CHORDS 9-16 ...,
      CHORD NOTES; coming back from CHORD NOTES enters at the last page. No new button: every other one is taken
      (A B X Y and the D-pad are the pads, L1 / R1 the track, START plays, SEL is whole-song). The head line says
      the page where there is more than one: `CHORDS 9-16 - Smoke - OCT 4`; one page: `CHORDS - Luminous - OCT 4`.
      The page is the track's (`TrackFields::padPage`), held to the pack in use (`padPage`), so another pack never
      shows an empty page.
    - **The KEY moves them as it moves the roll's Y**: one function, `packChordInKey` (chords.cpp; the roll's
      `NoteScreen::shapeAt` calls it too), so a pad and Y place the same chord. With a SCALE on the pack sits in the
      song's KEY (a major pack on a minor scale's relative major: `packShift`), the roots climb from the KEY's tonic
      in the octave; with SCALE off the pack stays in its own key and its own tonic leads.
    - **CHORDS 7 is retired**: a pack writes its own sevenths, and the walk is one stop shorter. Its number (2) is
      kept, never reused, and reads as CHORDS (`padPlayOf`); `padSeventh` went with it.
    - **No pack chosen is Plain C** (`builtInPack`, always there): C Dm Em F G Am Bdim Cmaj7, then Dm7 Em7 Fmaj7 G7
      Am7, much what CHORDS and CHORDS 7 played before.
  - **CHORD NOTES: the chord last played in CHORDS** (its place in the pack, `padChord`; the pack's first before any,
    or when another pack is shorter), its keys as the pack voices them, lowest first, then round again, each the next
    key of its name above the one before (so the pads always climb, and a spread voicing does not leap two
    octaves). Each says its job counted from the root (`padRole`: ROOT, 3RD, 5TH, 7TH, 9TH, 11TH, 13TH, b9...).
  - **The stick: LEFT / RIGHT the walk above, UP / DOWN the octave, one click a push** (a choice: "choices click once
    per push"), stopping at the ends; the larger axis wins (`ui::stickAxes`). It was the only free control:
    A B X Y and the D-pad are the pads, L1 / R1 the track, L2 / R2 the tabs, START plays, SEL is whole-song,
    L3 is RECORD (below). `watchStick` runs every frame from the App, so a push made on another tab and
    still held when PADS comes up is no click. Nothing on drums.
  - **L3 is the stick pressed in, and pressing it tips the stick** (owner, 2026-12-06: a take began an octave up, the
    octave moved by the press). So a click needs a FIRM push (`kStickFirm`, 0.6 of the way past the dead zone); a
    click made in the last `kClickBeforeL3Ms` (400 ms) before L3 is put back as L3 goes down (mode, page and octave),
    and the take begins in what was chosen; nothing the stick does while L3 is held counts, and it must come back to
    the middle after. A click longer before L3 is kept. `pad_test` `testPadsStickGuardsL3`. Not tried on the
    handheld: whether 0.6 is firm enough, and not too firm.
  - **The octave**: OCT 0 to the highest where every pad's every key is on the roll (C0..C8); one kept past it
    plays at the highest (`padOctave`), and a step of the walk keeps the octave heard. A silent pad is no bar. OCT 4
    always fits but for CHORD NOTES of a pack's widest voicing (Hearth's Em over two octaves, from B), which starts
    at OCT 3.
  - **Velocity: every key at the pad's one level** (`kPlacedLevel`), as a roll chord plays every key at its own
    one velocity.
  - **Recording writes loose notes** through `Session::padNoteOn`, each key as long as its pad is held, as a USB
    keyboard's chord and the roll's own X on a chord in hand (`NoteScreen::pickButton`) already do. A
    `ChordEvent` was not chosen: the record path would need a second writer, the chord's keys could not each
    end on their own let-go, and two pads held together would make two overlapping chord events. Two held pads
    that share a key strike it once, and its NoteOff waits for the last of them (`PadsScreen::sounding`); its
    RECORDING is the pad pressed last's (2026-12-06, "KEYS AND CHORDS RECORDED AS PLAYED", fault 7).
  - **Not an edit**: mode, octave, page and last chord are a playing aid, kept with the song (`TrackFields::padPlay`,
    `padOctave`, `padChord`, `padPage`; `padplay` in files.md) and never a step of undo (undo puts back
    patterns and sounds, not these), as mutes are.
  - **The screen**: the head line under the top bar (`padHeadLine`: `CHORDS 1-8 - Smoke - OCT 4`; the font has no
    middle dot, so a hyphen); a chord pad its name medium and its keys small under it (a name too wide for the pad
    at XL in the small letters; keys too many to fit across, `6 NOTES`); a CHORD NOTES pad its key and its role.
    The hints say `track`, `hold: record`, `STICK mode / octave`. `pad_test` (pitches in every mode for several
    keys, scales and packs, every shipped pack's every chord against `packChordInKey`, the pages, the octave ends,
    the stick's walk, recording, shared keys, drums, the fit at LARGE and XL with Smoke, Elegy and Afterglow, the
    file, undo, the symbols); stills `pads`, `pads-chords` (Smoke), `pads-page2`, `pads-scaleoff`,
    `pads-chordnotes` (Smoke's Cmaj9), `pads-drums`.
  - **Melodic pads wear alchemical symbols** (owner, 2026-12-04: "when they are notes (not drums) can we make them
    random alchemical symbols rather than the drum style icons?"; `app/alchemy.hpp`). The forty named signs of the
    owner's Shapetaker plugin (`src/graphics/drawing.cpp` there), drawn again from their shapes with the house's own
    drawing: no Rack or NanoVG code. Drum pads keep their own eight marks. Decided, open to the owner:
    - **"Random" is a shuffle of the forty seeded by the track's number** (`padSymbol(track, slot)`), read at the
      pad's slot: the pad in NOTES and CHORD NOTES, the chord's place in the pack in CHORDS (so a chord keeps its
      symbol, and the next page brings eight others). The same every frame and after a reload; never one twice on a
      page; another track, another set. Not the song's name (a rename would change them) nor the clock.
    - **Colour and size**: the row's colour as the drum marks (purple on A B X Y, brass on the D-pad, the ground's
      when held), from the theme's names; reaching 13% of the pad's height from its middle (25 pixels at 1x), strokes
      2.6 wide: three pixels along an axis at 1x, so a symbol reads at the handheld's pad size.
    - **At 1x a symbol is rows of pixels** (every pixel whose middle is within half a stroke of a stroke), worked
      out once a symbol and size and kept; then a handful of `fillRects`. **Above 1x every stroke is one
      `smooth::polyline` and every dot a `smooth::disc`** at the real pixels (ios.md: nothing pixelated).
    - The plugin's Yin Yang joins its two half circles with a stray line; here the S is drawn whole. Every other
      symbol is its numbers as drawn there.
    - Checked: dark, LATTE (light) and XL stills; `pad_test` `testPadSymbols` holds the shuffle, every symbol's
      pixels and box, no two alike, and what the screen draws against `alchemy::pixelsAt1x`. Not seen on the
      handheld or a phone.
