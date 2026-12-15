# Apotheca manual

A pocket music workstation for the Anbernic RG40XXV: songs made of scenes,
drum grids and piano rolls, eight synths, a sampler, effects, automation,
and files over WiFi. Everything below is also true on the device's screens;
the bottom bar always says what the buttons do where you are.

- [SONG](#song)
- [PATTERN, drums](#pattern-drums)
- [PATTERN, a synth](#pattern-a-synth)
- [Note effects](#note-effects)
- [Chords](#chords)
- [Chord effects](#chord-effects)
- [INST, drums: the kit](#inst-drums-the-kit)
- [INST, the sampler](#inst-the-sampler)
- [INST, a synth](#inst-a-synth)
- [ACID](#acid)
- [CLOUD](#cloud)
- [FM-6](#fm-6)
- [MORPH](#morph)
- [PHYSIC](#physic)
- [WEAVE](#weave)
- [LEGION](#legion)
- [TORSION (the phone only)](#torsion-the-phone-only)
- [FX](#fx)
- [MOD: a knob that moves by itself](#mod-a-knob-that-moves-by-itself)
- [Automation](#automation)
- [Longer phrases](#longer-phrases)
- [A scene of any length](#a-scene-of-any-length)
- [A scene's own tempo and meter](#a-scenes-own-tempo-and-meter)
- [Next scene: carry on from a copy](#next-scene-carry-on-from-a-copy)
- [Bouncing: getting a song out](#bouncing-getting-a-song-out)
- [Freezing: a busy track played as a file](#freezing-a-busy-track-played-as-a-file)
- [Step effects](#step-effects)
- [FEEL: a lane played by a hand](#feel-a-lane-played-by-a-hand)
- [THROW](#throw)
- [Slices: chopping a break](#slices-chopping-a-break)
- [The list of recordings](#the-list-of-recordings)
- [Files over WiFi](#files-over-wifi)
- [Songs](#songs)
- [Revs](#revs)
- [Presets](#presets)
- [The sound designer](#the-sound-designer)
- [SETUP (the SET tab)](#setup-the-set-tab)
- [Stop all sound](#stop-all-sound)
- [The envelope](#the-envelope)
- [The same on every screen](#the-same-on-every-screen)
- [A USB keyboard](#a-usb-keyboard)
- [PADS: playing on the device](#pads-playing-on-the-device)
- [All four cores](#all-four-cores)


**The first start on the handheld sets up the controls.** Apotheca asks for
each button in turn ("PRESS A", "PRESS B"...) and learns what this handheld
sends for it, whatever the firmware calls it. It takes about twenty seconds,
once. After the stick it asks for **L3, the stick pressed in** (it is RECORD
wherever there is something to record), and R3 for a second stick. MENU, the stick, L3 and R3
may each be left out by waiting eight seconds, for a device that has none or
whose firmware keeps it for itself (whether the stock firmware passes the
stick's click on is not known yet). The answers are kept in
`controls.txt` in the `apotheca` folder.

A handheld set up before L3 was asked for is asked for **L3 alone, once**, at
its next start: press the stick in, or wait eight seconds. Either way it is not
asked again.

**To set them up again** (another handheld, or a button learned wrongly),
either of two ways:

- **SETUP screen, CONTROLS row:** hold A for a second.
- Delete `controls.txt`.

The setup learns triggers that rest at one end of their travel (many L2 / R2
do) as well as ones that rest in the middle. SETUP also has a **button
test**: it lights each button while Apotheca hears it held. One that stays
lit, or never lights, was learned wrongly.
The bottom of the setup screen shows what the handheld last sent: if it
stays at "nothing yet" while you press buttons, the firmware is not passing
them on, and `apotheca.log` and `device-info.log` will say what it has.

**The handheld comes first.** Every action is defined on the Anbernic
RG40XXV's own buttons, named as printed on it. The keyboard is only a
stand-in for testing at a desk: each key presses one handheld button, so the
keyboard can do nothing the handheld cannot.

**The handheld has one stick, and one rule for it.** With nothing held it
moves the cursor (so does the D-pad; hold either and it runs). **The stick is
the fast one: as soon as it is pushed it goes at its full speed, however far it
is pushed, twice as fast as the D-pad held** (at STICK SPEED 75%, as it
starts: fifty a second over cells where the held D-pad runs 33, fourteen
through a list where it runs nine). The stick for the long trips (scene 1 to
scene 40, the top of SET to the bottom), the D-pad for the exact place or
value. **A value it turns** (a level, a note's length) goes at its own speed,
as fast just past the middle as all the way over. **A choice clicks**: BARS, a
drum synth's MODEL, LOOP and REVERSE once a push, however long it is held; a
filter TYPE, a delay TIME or a synth's wave with A held at once, then about
fourteen a second. Hold a button and the stick shapes the thing under the cursor:

| Held | The stick |
| --- | --- |
| Nothing | Moves the cursor |
| A | Turns the value: it fills or drains |
| Y | Chance, on the drum grid. On FX: up / down moves the line under the cursor; on BAND's FREQ, GAIN or Q, across is FREQ and up / down GAIN (or Q) |

**Hold MENU (the small button in the middle) and a help card comes up**: what the buttons do
on every screen, one row each, every row the same shape: the button, what it does in a word or
two, then how. A held button has its own row, its button written HLD (HLD-X is X held):

| Button | Does | How |
| --- | --- | --- |
| X | HEAR | what the cursor is on; on SONG, solo |
| HLD-X | DETAILS | a step's effects, a knob's MOD |
| STICK or D-PAD | MOVE | stick for big moves, D-pad for exact |
| A | PICK | place, open or pick |
| HLD-A + a direction | SHAPE | turn what the cursor is on |
| B | DELETE | delete, empty or go back |
| HLD-X + B | EMPTY FX | empty a step's effects |
| START | PLAY | play / stop |
| L2 R2 | SCREENS | the screen before / after |
| SELECT (shown SEL) | SONG | tap: SONG; on SONG, the song list |
| L1 + L2 + R1 + R2 | PANIC | stop all sound, all four held |

and under **WITH SEL HELD** (SELECT held down with the button):

| Button | Does | How |
| --- | --- | --- |
| B | UNDO | the last change, 20 deep |
| A | REDO | put back what was undone |
| X | WRITE | record knob moves in play, on / off |
| L1 R1 | VOLUME | quieter / louder |
| L2 R2 | SCENE LENGTH | a step shorter / longer |
| Y | NEXT SCENE | a copy of this scene, to add to |
| the four directions | TEMPO | a beat a minute / ten at a time |
| START | QUIT (TURN OFF on our own firmware) | save the song, leave Apotheca (turn off) |

At its foot: how hard the handheld is working, the **battery**, and the build. Let go and it closes. On a handheld whose firmware keeps MENU for
itself, holding SELECT by itself for a moment does it instead. Press another button with SELECT (SELECT
+ B to undo, the D-pad for the tempo...) and the card stays away until SELECT is let go, so what that
did can be seen.

**At the left of its foot the card says how hard the handheld is working**, a new
reading each second while it is open:

| Word | Means |
| --- | --- |
| SOUND 43% | Over the last second, making the sound took 43% of the time that sound lasts. At 100% or over it cannot keep up, and the sound stutters |
| CPU 37% | The whole program (the sound, its helpers, the screen, the WiFi page) as a share of the whole processor, all its cores together. 25% on a four-core handheld is one core kept busy. Shown from a second after the card opens |

**Beside WITH SEL HELD the card says how much memory the recordings take**:
`RECORDINGS 412 MB, 300 MB FREE`. RECORDINGS is every recording loaded, with
the copies Apotheca keeps of it (what EDIT and FIT make, and the copy the sound
plays from). FREE is what more recordings may still take: the handheld's
memory left over, less 96 MB kept back for everything else. A stereo
recording takes twice what a mono one of the same length does.

Measuring costs nothing you could notice: two looks at the clock for each
slice of sound (about 50 billionths of a second, 0.001% of a slice). The bar at the bottom of each screen lists
only what is particular to where the cursor is. A direction that either the
stick or the D-pad gives is written as the direction alone (UP / DOWN); the
two are named only where they do different things. The bar never runs off
the screen: a hint that does not fit is left out.

**While X is held on a hit, a note or a chord, each button stands right under
the thing it sets**, with no word beside it: the name above it says what it
is. The arrows under RATCHET set the ratchet, A under THROW throws. Y and the
die at the left roll all of it. A field with nothing under it (NUDGE on a
note) is not set from there. Where THROW stands at the right-hand end (a drum
hit, a chord) its button takes the place of the words about the help card.

**SELECT + B is undo; SELECT + A puts it back.** Twenty steps deep. One
step is one burst of editing: a paint stroke, a roll of the dice, a cell
emptied, a chord placed, a pass of automation. It covers what is in the
patterns (hits, notes, chords, automation, how long each cell is, how often
each scene plays), and also each track's effects and their settings (a
TYPE changed comes back with its old settings and automation), its sends,
its sound (preset, settings, macros, and a recording: a kit lane's with its
FIT, cut and synth voice, a sampler's, a CLOUD's), its GLIDE FROM, the
master's effects and the buses' (their LEVEL too). So a Catch, a take or a B
on SOUND is put back with SELECT + B. Tempo (but for the tempo from a loop:
hold A + left / right on FIT), mutes, names, a recording
deleted from the card and a track deleted or given another instrument are
not. The song keeps playing while you undo.

**L2 and R2** walk along the screens: SONG, PATTERN, PADS, FX, MOD, INST, SET,
**round the ends**: L2 on SONG is SET, R2 on SET is SONG. PADS sits right of
PATTERN, so the pads are one R2 from the grid.
**SONG opens with its cursor on the cell you are working on.** Move it, and
the next L2 or R2 takes the cell it is on to PATTERN, PADS, FX, MOD and INST, from
its first bar, as a tap of A on it does (brought back to the cell you were
working on, that cell keeps its bar). Leave it alone, or leave it on a track's
head, REPEATS, + or MASTER, and nothing changes. So a trip to mute or solo
another track (Y or X) on its head leaves your cell; on one of its cells it
takes that track.
The bar at the top writes PATTERN as **PTRN**, to give the seven tabs room; this
manual keeps the full word. **INST** is the instrument: the track's synth, its
sampler or its drum kit (the tab read DVICE before).
**SELECT**, tapped by itself, goes to SONG from anywhere (and on SONG opens
the list of songs). **START** plays and stops: the song from
the SONG screen, the scene being worked on from the others. **On SONG, START on an empty scene below the AT
END row plays that scene alone, round and round** (the song from there would only start again at its top). A stop fades
sounding samples fast, so nothing plays on. **SELECT + START**
quits.

## INST, the sampler

![The sampler](manual/sampler.png)

A fourth instrument in the + list. **One recording, played from the
keys**: the piano roll and the chord button work on it as on a synth. Middle C
plays the recording as it was made; an octave up, twice as fast.

| On | Hold A + up / down | B |
| --- | --- | --- |
| SOUND | **Tap A: the list of recordings.** Or hold A + up / down: one at a time. **B with A still held: the sound as it was when A went down** | None |
| PITCH, TUNE, START, END, ATTACK, RELEASE, LOOP, LEVEL | The stick turns it; the D-pad moves it by one. **LOOP is a click a push of the stick**: up ON, down OFF | Its usual value |
| The recording's picture (right from SOUND, left from PITCH) | **LOOP START**: where LOOP goes back to. **Tap A: EDIT** (below) | LOOP START back to START |
| PRESET | The preset after / before, **heard as it goes on** when the song is stopped (as a synth's preset and a kit are): the ends stop. **B with A still held: the sound as it was when A went down**, its effects too | Held a second, on one of your own: deletes its file (the bar says CANNOT BE UNDONE; the track keeps its sound) |

**PRESET is the sound kept as a preset of its own** (or "-"): the
recording, its settings, CHOP and the whole sound around it, as a synth's
save keeps. **R1 on it saves the track's sound under a name**: the name keys
come up (A types, Y deletes a letter, **B saves and leaves**, as START does;
with nothing typed B leaves and saves nothing; 24 letters at most). On one of
your own its name is typed in already, so **R1 then B saves over it**. Under a
name taken it replaces that one, and says REPLACED (SAVED AS for a new one);
while the name typed is taken, the keys' title says B REPLACES THE PRESET:
CANNOT BE UNDONE. **L3 (the stick pressed in) records on every box, PRESET too**,
and stops a recording on every box. R1 does neither: L3 is the one record key.
A preset is kept as `NAME.sampler` in `presets` beside the program.

**A multisample**: where the files beside the picked one spell notes in
their names (C2, C#3, Db3), they play too, each round its own note — up to 24
notes, split halfway between their notes. The picked one plays at its
spelled note, or where PITCH says where it spells none; PITCH moves the whole
set as it moves one recording. The song still names only the one picked, and
the picture says how many play (3 ZONES).

**Picking a set**: a folder whose recordings spell notes is marked in the
list with its count (12 NOTES, or 12 NOTES, 3 LAYERS where notes have layers,
and MULTISAMPLE beside it under the cursor). A on the folder picks the set
whole, played from its note nearest middle C; RIGHT goes in, to pick one
file (it plays as part of the set: PART OF 12 NOTES). A set reads in the
background: after a quarter of a second the picture shows LOADING, 5/17 and
a bar that fills until it lands (a single recording's bar has a piece running
along it), and the track plays what it had meanwhile.

**Velocity layers**: several recordings of one note, played soft to hard.
A harder note plays a harder recording. The layer is read from a word in the
name:

| In the name | Softest to hardest |
| --- | --- |
| A dynamic | PPP, PP, P, MP, MF, F, FF, FFF (not as the name's first word) |
| A word | SOFT, MED or MEDIUM, HARD or LOUD |
| A number | V1, V2... (also VEL, VL, VELOCITY or LAYER), or straight after the note: A0V1 |

A file with no layer word counts as MF. A note's layers share its notes'
range of loudness evenly: with three, the softest third of the notes plays the
first. A note placed on the piano roll (90%) plays the hardest; turn a note's
level down to reach the softer ones, or play a USB keyboard. **Layers need no
note in the name**: "Snare", "Snare soft" and "Snare hard" in one folder are one
sound in three layers, at its own pitch on middle C, as one recording is
(PITCH moves it). At most 4 layers a note and 48
recordings in all: with many notes, fewer layers each (the softest and the
hardest kept first). The picture says it: 6 ZONES  3 LAYERS. A big set takes
a moment to load.

**CHOP (L1)** cuts the one recording into 16 even slices, C1 up: each key
plays its slice at its own pitch, PITCH moving every slice together. START,
END and LOOP work within the slice played. Not with a multisample: where one
is loaded its zones play instead. On the piano roll the slices are numbered
1 to 16 over C1 to D#2, the cursor starts at the first, and notes off them
draw dim (they are silent).

**START and END are where a note begins and ends in the recording**, in
percent of it: a note plays from START to END and stops, and with LOOP on it
goes round between the two. END is beside START and starts at 100% (the
recording's end). **They never cross**: turned toward each other, each stops a
percent short of the other. The recording's picture marks both in purple and
lights only what a note plays. **A note that reaches END fades out over its
last 3 ms**, so it never stops with a click. (Before, it stopped dead: an old
song's notes that run to END now end in that short fade.)

**LOOP START makes a pad**: with LOOP on, a held note plays from START once,
then goes round from LOOP START to END, so the attack is heard only once. Its
usual is START (it reads START), so a sound that never moved it loops as it
always did. Move the cursor onto the recording's picture (right from SOUND)
and hold A + up / down: it moves from START to a percent short of END, and the
heading says LOOP START 40%. With LOOP on, a dashed purple line marks it. B
puts it back to START. **The jump back is blended**: the last 10 ms before
END fade into what follows LOOP START (less on a very short loop), so it does
not click. That is new for old songs with LOOP on too: their jump is now
blended.

**EDIT (tap A on the picture)** is the KIT's EDIT, on the sampler's one
recording: START and END to the millisecond (the page's START and END are
whole percents: 1% of a 20 s file is 200 ms), FADE IN, FADE OUT, GAIN and
REVERSE, with Y for TRIM SILENCE (on START or END) and NORMALIZE (elsewhere),
B back, hold B for every edit back to none. **The file itself is never
changed.** PITCH and FINE are empty boxes: the page's PITCH and TUNE do that.
The page's START, END, LOOP START and CHOP then work on the edited sound (CHOP
cuts what EDIT made into 16). Another recording puts EDIT's START and END
back to the whole; the rest stay. A preset keeps the EDIT. **A multisample has
no EDIT**: each note is its own file, and A on the picture says so (NO EDIT FOR
A MULTISAMPLE). Nor does CLOUD.

**A stereo recording plays in stereo** (as on a kit lane: each side to its own, PAN a balance), each note of
a multisample as its own file is, and EDIT's **MONO** (UP from the top row, hold A + UP) mixes the one
recording into one. CLOUD plays a stereo recording in stereo too: each grain reads both sides at one place,
and its STEREO spread then turns each grain's sides up and down as a balance.

**PITCH is semitones up or down, and up is higher.** (It used to be ROOT, a
key, which ran the other way. Old songs open as they were.) **X hears it at
middle C**: its own pitch at PITCH 0, and the change when PITCH or TUNE is
moved. **Hold X and it plays for as long as you hold it**, to the end of the
recording; let go and it stops (its RELEASE runs). A tap plays a moment
(0.35 s), as before. Pressed again, it starts again from the top. A setting
is also heard as it is changed, when the song is stopped.

**Y is Catch** here too: the last bars the song played become this track's
recording (hold Y + a direction for 1, 2 or 4 bars, of the mix or one track:
see Catch under the kit). Eight notes at a time. SELECT + B puts back the one it had.

## The list of recordings

**Tap A on SOUND** (a kit lane, or the sampler) and the recordings come up
in **three columns**: the folder this one is in, this folder with the cursor
in it, and what is under the cursor (a folder's contents, or a recording's
waveform and length). **The columns stand still**: on SAMPLES the cursor is in
the first column, the folder under it is shown in the second and the
recording's picture is already open in the third, so going into a folder only
moves the cursor one column right. Inside a folder the cursor is in the middle
column. It opens in the folder of the recording that is on, on it.

| Button | Does |
| --- | --- |
| Up / down | The next in the column. A recording goes on **at once**: with the song playing you hear it in the beat; stopped, **half of it plays** (from where it plays from: the sampler's START), and it stops as soon as the cursor moves on. Held: a steady pace, faster after a second and a half, and faster again after three and a half |
| The stick | Big moves: sixty rows a second as soon as it is pushed, however far (at STICK SPEED 75%; it scales with the setting). Going by that fast, the one you stop on goes on, not each one passed |
| Left / right | Out to the folder this one is in / into the folder under the cursor |
| **L1 / R1** | A page up / down |
| **Hold R1** | On a recording: **carry it**. Keep R1 down and steer (D-pad, stick, L1) to a folder, or into one; let go and it is there. The top line says where it would go. Let go on a row of SAMPLES that is no folder: out of every folder. **B with R1 held calls it off** |
| A | On a recording: keep it (one step of SELECT + B, however many you passed on the way). On a folder: into it. On **+ NEW FOLDER**: type its name (A types, Y deletes a letter, **B makes the folder and leaves**, as START does; with nothing typed B leaves and makes none) |
| B | **A tap**: put back what was there before the list opened, a lane's cut (EDIT's START and END) with it. On a recording or a folder (where holding B deletes), only a quick tap does: held longer than a quarter of a second, or with another button pressed meanwhile, letting go does nothing and the list stays where it is |
| X | **While it is still playing: it plays on to its end.** Nothing playing: hear it again; **held, it plays until you let go**, or to its end; a tap plays a moment |
| **Hold B** | For a second: **delete** the recording under the cursor from the handheld (a bad catch, a take not wanted). Lanes that were using it go back to their drum. Or an **empty folder**: one with anything in it is never deleted. Let go before the bar is full and nothing happens |
| Y | **With nothing on the card at all** (no recording, no folder), the list says where recordings come from: **Y catches the last bars and L3 records**, as on the page it was opened from. The list closes as a tap of B closes it |
| L3 (the stick pressed in) | **Records, whatever is on the card**: the list closes as a tap of B closes it, and the recording starts as it does on the page it was opened from |
| START | Play / stop, with the list still open |

**Folders.** Folders inside `samples` (kicks, breaks, vocals...), and
folders inside those: **two levels**, `drums/kicks/808`. A folder inside
that is not looked into. **Make one on the handheld** with + NEW FOLDER, the
last row of SAMPLES and of each first-level folder (twelve letters at most,
kept in small letters), or on the WiFi page.

**A recording carried to another folder keeps playing**, and nothing is
lost: the open song, every saved song and every rev that used it name it
where it is now. It is not moved where one of that name already is, or where
its name with its folders would pass 63 letters; the top line says which.
The folder it left stays, even empty. The first column, SAMPLES, lists the first row (the
built-in drum, or no recording), UNSORTED (the recordings not in a folder)
and each folder with how many recordings are under it. With no folders at
all the recordings are listed there themselves. Under a recording's picture
the list says if it is on elsewhere in the song. Catches go in `catches`,
takes from a microphone in `recorded`, by themselves. A song keeps a
recording as `folder/name` or `folder/inner/name`, 63 letters at most in all.

**A recording that has moved is found again.** When a song is opened and a
recording is not where the song says, Apotheca looks through `samples` and
its folders for one of the same name (the part after the folder). If there is
exactly one, the lane or sampler track takes it and the song is saved with the
new place. If there are two of that name, or none, it does not guess: the lane
says NOT IN THE SAMPLES FOLDER and its built-in drum plays; a sampler track is
silent. So files can be sorted into folders on a computer, with the card out,
and the songs still find them. Renaming a file that way does break the link
(rename on the WiFi page instead: see Files over WiFi).

**When the memory is full, a recording is not loaded, and Apotheca says so**
(it used to be closed by the system, without a word, losing what was not
saved). The handheld has 1 GB shared with its own system, and a 20 s stereo
recording on a lane can take 15 to 31 MB with its copies. Before a recording
is read, Apotheca works out what it will take from the file itself:

| What you did | What happens when it does not fit |
| --- | --- |
| Picked a recording (a lane, the sampler, CLOUD, MORPH, a preset, a new take or CATCH) | Nothing changes: the lane keeps what it had. The box says `NO MEMORY: NEEDS 31 MB` |
| Opened a song, put on a kit, undid a step | Every recording that fits is loaded. The rest are **NOT LOADED**, and the song keeps their names: a lane says NO MEMORY: / DRUM PLAYS, a sampler track is silent, CLOUD plays its TONE, a MORPH on OWN plays ANALOG. The box says `NO MEMORY: 3 NOT LOADED` once |
| A multisample | The notes that fit play; the box says how many did not |
| An EDIT (PITCH down, GAIN...) | The edit is not made; `NO MEMORY: NEEDS ...` |
| FIT | The lane plays the recording as it is, not fitted, until its FIT is changed |
| BOUNCE | Nothing is written: `NO MEMORY TO BOUNCE` (a bounce loads the song a second time) |
| A file sent over WiFi | The page says the handheld has not the memory for it just now |

To get a NOT LOADED recording back, make room (delete lanes you do not use,
use shorter or mono recordings) and open the song again. The
HELP card shows how much is free.

**A line runs across the picture while a recording is heard**, here and on
the kit's rows and the sampler's own picture. It is timed, not measured:
right for a recording played as it is, near enough for one tuned up or down.

## FX

![The FX screen](manual/fx.png)

A fourth screen, after INST. **Two columns, and everything is in view.**

| Column | Holds |
| --- | --- |
| Left: the list | Nine lines, always there. **THIS TRACK**: its three effects, one after the other, then its **MIX**: how much of it goes to ECHO (E), how much to SPACE (S), its LEVEL (L) and its PAN (P). **BUSES**: what **ECHO** and **SPACE** hold, one effect each, shared by every track. **MASTER**: the two effects on everything, after the tracks are mixed, then its **MIX**: the LEVEL and PAN of everything. |
| Right: the line picked | Large. A heading (where it is, the effect, its TYPE, what it is doing just now), a picture of what the effect does, then its settings as dials side by side: each its name and its value. For a MIX line: its rows one above the other (the track's ECHO, SPACE, LEVEL, PAN; the master's LEVEL, PAN). |

Both columns go down to the hints bar.

Each line of the list says what it holds (DELAY TAPE, LEVEL COMP, or
EMPTY). Where the type is the family's own word it says it once (FILTER,
DRIVE); where the two are too long for the line, the type alone (SATURATE). The small
upright mark at its end is how much of the effect there is (its MIX, or a
bus's LEVEL); an effect with no MIX (EQ, BAND, WEAR, TREMOLO, DUCK,
LIMITER, MASTER) has none. COMP, DUCK, LIMITER and MASTER have a second, brass mark: what
they are doing to the sound just now (MASTER: both its sides together).

| Where | Button | Does |
| --- | --- | --- |
| The list | Up / down | The next line. All nine, round the ends. |
| | Right | Into the line's settings, **at the one last used there**: the dial you came in to, walked right to, or pressed anything on. Walking out with left only passes the dials on the way, so right goes back to the dial you started the walk out from (not the first) |
| | **Hold A** | **The list of effects opens on the right**: the seven families, each line naming its types. Up / down steps through it, and you **hear** each one at once, but it is only **tried**: the effect that was in the slot, its settings and its automation are kept aside. **Let go of A** and the one you are on goes in (another family at its usual settings, its automation gone). Let go on the effect you started on and it is back exactly as it was. |
| | Hold A + left / right | The **TYPE**, for an effect that has types. Tried too, with the settings the two types share; let go and it goes in, its automation moved with it |
| | Hold A, then **B** | **As it was**: nothing tried goes in. Leaving the screen or the track with A held does the same |
| | Hold B | **Deletes the effect**, with its settings and its automation: a bar fills for half a second, and the heading says DELETING THIS EFFECT. Let go sooner and it stays. **SELECT + B brings it back**, its settings and automation with it. On the track's MIX a tap of B: nothing sent (its LEVEL and PAN stay). |
| | Hold Y + up / down | On one of the track's own three lines: **moves it** there, settings, automation and MODs with it. The cursor goes with it; the ends stop. One step of undo. The buses' and the master's never move. |
| The settings | Left / right | The next dial, across: they sit side by side (on a MIX line, see below). **Left from the first is back to the list**, on the same line. Right on the last stops. The stick across does the same. A dial left passes through is not remembered as the one last used |
| | Up / down | Nothing, without A (hold A to turn the dial) |
| | **Hold A + left / right** | **The TYPE before / after** (COMP to DUCK), at once, in the same grip that turns the value: the cursor stays on its row. The first and the last type stop. |
| | Hold A + up / down | The stick turns it. The D-pad moves it a twentieth, or to the next choice (BAND's FREQ: a third of an octave). |
| | **Hold Y** on BAND's FREQ, GAIN or Q | **Moves the band two ways at once**: left / right is FREQ, up / down is GAIN (on the Q dial, Q). The stick does both together (push it on a slant); the D-pad moves each a push (FREQ a third of an octave, GAIN or Q a twentieth). The cursor stays. Not on SHAPE, and with A held A's jobs stand (left / right is still the TYPE). With WRITE on, both are recorded. The bar says it only while Y is held: it has no room before. |
| | B | Its usual value. A send: nothing sent. LEVEL: 0 DB. PAN: the MIDDLE. |
| A MIX line | Up / down | **Its rows sit one above the other, so up / down goes between them**: on the track's, ECHO, SPACE, LEVEL, PAN; on the master's, LEVEL, PAN; the ends stop. The stick up / down the same |
| | Left / right | **Left is back to the list** from any; right does nothing. Right from the list lands on the one last used |
| | Hold A + up / down | Turns the one under the cursor, as a dial (hold A + left / right: nothing). A send a twentieth; **LEVEL a dB, PAN a step (up is to the right)**: these are the SONG mixer's own LEVEL and PAN, the same values, so turning one here shows on SONG's card and the other way round |
| | A (a tap) | Its lane, as on any knob (see "The lane" under Automation): a track's in its cell, the master's in the scene |

**A slot remembers each type's own settings.** Turn a COMP, switch to the
DUCK, then back: the COMP is exactly as you left it, not rebuilt from the
DUCK. A type the slot has not held yet starts with what it shares with the
one before. This holds for Hold A + left / right in the list too. It is kept
only while the program runs, not in the song file, and it is forgotten when
another family or EMPTY goes in the slot, another song opens, or the track is
deleted or given another instrument. Automation does not come back with a
type: it follows the settings the two types share, as any change of TYPE
does. Undo after a switch puts back the type before, with its settings.
With A held on a setting the heading's TYPE row shows the key that switches
(RIGHT, LEFT, or LEFT / RIGHT): no RIGHT on the last type, no LEFT on the first.

Two things to know. "Exactly as you left it" includes MIX, and LEVEL on a bus:
turn a bus down on PING, go back to TAPE, and TAPE's own LEVEL is back. And
automation is not kept that exactly: a line both types have comes back
rounded where their scales differ, and a line only one has is cleared (undo
brings it back).

**L1 / R1** is the track before / after, from the list or from a setting: the
cursor stays on the same line and setting, and the top bar names the new
track. It stops at the first and the last track, as the SONG screen does.
**With A held on a setting, A stays held** when the new track has the same
effect in that slot (and always on a MIX line): hold A, turn, R1, turn, R1... turns
one dial across the tracks in one grip. Another effect there, or none, lets A
go; press it again. An effect being tried in the list is called off, as before.

X hears the track and START plays, as everywhere: for as long as X is held (a
tap: a moment), with the song playing too (it sounds over the song). On a drum
track it is lane 1. **Held on a setting of the track's own three effects (not
a choice), or on a send, X is also that knob's MOD** (see MOD: a knob that
moves by itself); not on the buses' or the master's. Y does nothing here but on a line
(moves it) and on BAND's first three dials (above).

**The list of effects** is seven families, each with a TYPE. They come in
this order, and so do their types:

| Family | Types |
| --- | --- |
| FILTER | **FILTER**, **COMB**, **RESONATOR**, **VOWEL**, **EQ**, **BAND**, **WAH** |
| DRIVE | **DRIVE**, **SATURATE**, **FOLD**, **FUZZ** |
| CRUSH | **CRUSH**, **RING**, **CROSS**, **WEAR** |
| MOD | **CHORUS**, **FLANGER**, **ENSEMBLE**, **PHASER**, **TREMOLO**, **PITCH** |
| DELAY | **CLEAN**, **TAPE**, **PING**, **DUB**, **REVERSE**, **STUTTER**, **GRAIN** |
| REVERB | **ROOM**, **HALL**, **SPRING**, **PLATE**, **BLOOM**, **SHIMMER** |
| LEVEL | **COMP**, **DUCK**, **LIMITER**, **SNAP**, **MASTER** |

A family goes in as its first type. Each family's line names all its types in
small letters ("crush, ring, wear"); where they do not fit on one row, the
line takes two. On the line the cursor is on, the type in the slot (or the one
being tried) is lit, so you see what is inside before you pick. The heading's
TYPE row shows the types too, the one it is on a plate (as many as fit, "..."
for the rest). An ECHO bus's list is EMPTY and DELAY; a SPACE bus's, EMPTY and
REVERB. Old songs are untouched: each type is the same effect it always was.

**Changing TYPE keeps what the two types share**: a setting with the same
name, when both are amounts or both are choices. CHORUS's RATE (in HZ) and
TREMOLO's (a note length) are not the same kind, so it is not kept. Within
each family:

| Family | Kept |
| --- | --- |
| FILTER | RESONANCE and MIX among FILTER, VOWEL and WAH; PITCH and MIX between COMB and RESONATOR (the same 25 notes); MIX alone between each of COMB and RESONATOR and those three. EQ and BAND share nothing |
| DRIVE | DRIVE, TONE and MIX among DRIVE, SATURATE and FOLD; TONE and MIX between FUZZ and each of those three |
| CRUSH | MIX among CRUSH, RING and CROSS. WEAR shares nothing |
| MOD | RATE, DEPTH and MIX among CHORUS, FLANGER, ENSEMBLE and PHASER, and FEEDBACK too between FLANGER and PHASER; DEPTH between TREMOLO and those four, and SPREAD too between TREMOLO and ENSEMBLE; MIX alone between PITCH and those four. PITCH and TREMOLO share nothing |
| DELAY | TIME, FEEDBACK and MIX among CLEAN, TAPE, PING, DUB and REVERSE, and TONE too among CLEAN, PING and DUB; MIX alone between STUTTER and each of the others, and between GRAIN and each of the others |
| REVERB | DECAY, TONE and MIX among HALL, SPRING, PLATE, BLOOM and SHIMMER; SIZE and MIX between ROOM and HALL; MIX alone between ROOM and the other four |
| LEVEL | MIX between COMP and SNAP; RELEASE between DUCK and LIMITER. The other pairs share nothing (MASTER's CEILING is a choice and LIMITER's an amount: it is not carried) |

Between two types that share nothing, the new one starts at its usual
values. What is kept is kept **as it reads**: TAPE's FEEDBACK goes to 120%
and CLEAN's to 100%, and 48% stays 48%; DRIVE's 35% is 35% on FOLD, though
each type pushes the sound its own way. What the other type cannot read goes
to the nearest it can: TAPE's 120% becomes 100% on CLEAN, and DUB's 150%
becomes 120% on TAPE; HALL's DECAY of 0.3 S becomes SPRING's 0.4 S, and one
over 4.0 S becomes 4.0 S; a triplet TIME becomes the nearest CLEAN has (1/4
TRIP becomes 1/8 DOT). A setting the new type does not have is dropped, and
its own extra settings start at their usual values. Automation follows the
settings that are kept.

A setting that is a choice (a TIME, a filter's TYPE, COMP's RATIO) is a dial
with **a dot for each choice round its ring; the one it is on is larger and
lit**.

**A setting that moves with the pattern** (see Automation) has its name in
purple and a purple line along its foot; its line in the list has a purple
line too.

### ECHO and SPACE: one delay and one reverb for the whole song

A **send** is a copy of a track fed to a shared effect. ECHO holds a delay,
SPACE holds a reverb. Each track says how much of itself goes to each, from
0 to 100%, on its MIX line. Both start at 0.

| | An effect on the track | A send |
| --- | --- | --- |
| How many run | One for each track that has it | One for the whole song |
| How much | Its MIX | The track's ECHO or SPACE amount |
| The sound | Each track in its own room | Every track in the same room |

- **What ECHO and SPACE hold is in the list, under BUSES.** Their settings
  are the delay's and the reverb's, but for the last: **LEVEL**, how loud the
  echoes or the room come back. It starts at 100%.
- ECHO takes only a DELAY (CLEAN, TAPE, PING, DUB, REVERSE, STUTTER or GRAIN) and
  SPACE only a REVERB (ROOM, HALL, SPRING, PLATE, BLOOM or SHIMMER): hold A
  there and that is all the list offers. Hold B deletes one.
- On ECHO or SPACE an effect gives back only what it adds: the echoes or the
  room, never the sound itself a second time.
- **LEVEL turned right down keeps the echoes going round.** Turn it up again
  and they are still there. A bus goes quiet for good only when its echoes
  have really died away.
- The send is taken after the track's level and its mute: a muted track sends
  nothing, and the echoes it already made ring on.
- The master's effects come after, so they act on the echoes and the room too.
- A send can be **automated** like any setting (see Automation).
- **THROW** sends one drum hit or one note in full, whatever the MIX line
  says: hold X on it and press A. See "THROW" under PATTERN.
- **A new song has DELAY (TAPE) on ECHO and REVERB (HALL) on SPACE.** So does a song made
  before there were sends: nothing in it is sent, so it sounds as it did, and
  the first send turned up in it gives what it gives in a new song. CLEAN and
  ROOM, the older two, are one push away (hold A + left on the line).
- **A song saved here and then opened by an older version of the program
  loses its sends, its throws, its third effects and what ECHO and SPACE hold.** The rest
  of it opens.

One row per type, family by family, in the list's order. **CLEAN** and
**ROOM** are what a song file has always called delay and reverb; every other
type is called by its own name there. MIX at 0 is always the sound untouched.

| Effect | What it does, and its settings |
| --- | --- |
| FILTER | Cutoff, resonance, type, mix. CUTOFF is where it cuts, 30 HZ to 21.7 KHZ; it starts at 1.6 KHZ. Types, in the order the D-pad steps them: LOW 12 DB (two poles, gentle), LOW 24 DB (four poles, steep), BAND PASS, DJ and HIGH PASS. **DJ** is one knob with nothing in the middle (CUTOFF reads OPEN there): turned down it closes from the top (to LOW 60), turned up it clears out the bottom (to HIGH 8.0K); crossing the middle it fades out and back in, so it never clicks. **Every setting slides** when it jumps (a scene change, a MOD's step): CUTOFF sweeps there in about 20 ms, and a new TYPE fades in over 10 ms. |
| COMB (a FILTER type) | Pitch, feedback, tone, mix. **Makes a sound ring at a note.** The sound is fed back on itself one cycle of the note late, so every harmonic of that note rings, like a string or a metal tube the sound strikes: a drum loop through it hums at that note. PITCH is the note, C2 to C4, a semitone a push, always on a note; it starts at C3, and a new PITCH swoops there in about 60 ms. FEEDBACK is how much it rings, -100% to +100%; it starts at +70%. Above 0 every harmonic rings: bright, like a string. Below 0 only the odd ones, an octave lower: hollow, like a clarinet, and PITCH then reads the note that sounds (C1 to C3). At 0 nothing rings, and at either end it still dies away. TONE is how bright the ringing stays (a high cut inside it, 500 Hz to 18 kHz): low, the high harmonics die first, as on a plucked string; high, it rings metallic. It starts at 70%. Drums or noise come out about as loud at any FEEDBACK; a note right on one of PITCH's harmonics comes out louder, by up to 16 dB. It rings in tune, to a few cents. MIX starts at 50%. |
| RESONATOR (a FILTER type) | Pitch, stretch, decay, mix. **The sound strikes a body tuned to a note**: a string, a wooden bar, a bell. Sixty of the body's partials ring side by side, each where the body would ring, so a drum loop through it rings like an instrument hit by the drums. PITCH is the note, C2 to C4, as COMB's (changing TYPE between them keeps the note); it starts at C3 and swoops to a new one in about 60 ms. STRETCH is where the partials sit: low, squeezed under the harmonics (a gong, a dull clank); from 25% to 30%, the harmonics themselves (a string); above, stretched further apart (a bar, then a bell); near the top, a clang of metal. It starts at 50%. DECAY is how long the note rings, 50 MS to 30 S (its time to fall 60 dB); the higher partials die sooner, as in a struck thing. It starts at 1.2 S. Drums or noise come out within about 4 dB of the loudness they went in at, whatever the settings; a note right on a partial rings louder, and a limiter holds the loudest at about full scale. It rings in tune, to 2 cents. Its sound is wide: some partials lean left, the others right. MIX starts at 50%. |
| VOWEL (a FILTER type) | Vowel, shift, resonance, mix. **Makes a sound talk.** Four narrow peaks sit where a singer's mouth puts them for a vowel, so a bright sound (a saw, noise, a hi-hat) seems to say "ah", "eh", "ee", "oh" or "oo". VOWEL is A, E, I, O or U and every shade between (A-E 40% is four tenths of the way from A to E): five pushes go from one vowel to the next, and turning it is a "wah" that speaks. It starts at A. SHIFT moves all four peaks together, -12 ST to +12 ST: up is a smaller mouth (a child, a cartoon), down a bigger one. A push is 1.2 ST, and it reads the nearest whole one. RESONANCE is how narrow the peaks are: low is a soft colour, high whistles; it starts at 50%. A saw comes out 3 to 7 dB quieter; a pure tone right on a peak comes out louder, up to 16 dB at full RESONANCE. MIX starts at 100%. |
| EQ (a FILTER type) | Low, mid, mid freq, high. **Three bands, as on a mixing desk.** LOW is everything under about 200 Hz, up or down alike (a shelf): the kick and the bass. MID is a bell around MID FREQ, about an octave and a half wide: boxiness, body, a voice's middle. HIGH is everything over about 5 kHz (a shelf): air and hiss. LOW, MID and HIGH each go -12 DB to +12 DB, 1.2 DB a push, and start at 0 DB. MID FREQ is 125 HZ to 8.0 KHZ, just under a third of an octave a push (... 660 HZ, 812 HZ, 1.0 KHZ, 1.2 KHZ ...); it starts at 1.0 KHZ. No MIX: with every band at 0 DB the sound comes out exactly as it went in, so adding it changes nothing until a band is turned. For one band anywhere, with its width, take BAND. |
| BAND (a FILTER type) | Freq, gain, Q, shape. **One band of an EQ, put anywhere**: a bump or a cut exactly where you want it, or one ringing note taken right out. FREQ is where, 20 HZ to 20.0 KHZ; **the D-pad moves it a third of an octave a push** (50, 63, 80, 100 HZ ... 1.0 KHZ ...), so mains hum at 50 HZ and the 1.0 KHZ it starts on are each a push away (60 HZ is between two: the stick gets there). GAIN is how much, -12 to +12 DB. Q is how narrow: Q 0.3 is some three octaves wide, Q 30 a single note; it starts at 1.5. SHAPE: BELL (up or down around FREQ), NOTCH (FREQ taken right out, as narrow as Q; GAIN does nothing and reads "-"), LOW SHELF (everything under FREQ up or down alike) and HIGH SHELF (everything over it). A shelf's Q stops at 2 (past that it only rings) and reads so. No MIX. It starts as a BELL at 0 DB, so adding it changes nothing until GAIN or SHAPE is turned. Changing SHAPE while it sounds fades from one to the other over 10 ms, with no click. Put two in a track's slots for two bands. **Hold Y on FREQ, GAIN or Q to move it two ways at once** (see the table above). |
| WAH (a FILTER type) | Sense, speed, resonance, mix. An auto-wah: **a filter that opens as you play.** A hit opens it and it closes as the sound dies away: the "quack" of a funk bass or a keyboard. Nothing turns it but the playing. SENSE is how far a sound opens it, from 250 HZ shut to 3.5 KHZ open: low, only the loudest hits open it a little; high, a quiet one opens it all the way. It starts at 50%. SPEED is how fast it follows, read as two times, in and back: 2/60 MS (a quack on every note) to 30/600 MS (a slow swell); it starts at 5/120 MS. RESONANCE is how much it sings where it cuts; it reads as FILTER's does and starts at 50%. MIX starts at 100%. |
| DRIVE | Drive, tone, mix, output. A soft clip (tanh), **clean on high notes too**. DRIVE is how hard the sound is pushed, 1 to 40 times; it starts at 35%. **The loudness stays about level as it rises** (a quiet sound comes up, a loud one comes down). TONE takes the top off afterwards (500 Hz to 20 kHz). OUTPUT is the level after it, 0 to 200%; it starts at 100%. Every setting slides when it jumps. |
| SATURATE (a DRIVE type) | Drive, type, tone, mix. Clean drive, four characters. DRIVE is how hard the sound is pushed (up to 24 dB); **the loudness stays about level as it rises**, so it is the grit that changes and not the volume (a quiet sound comes up, a loud one comes down). TYPE: TAPE (soft and even), TUBE (lopsided: one way bends before the other, with a touch of the octave), FOLD (past the top the wave folds back down, every turn rounded), HARD (straight, then flat: a clipper). A new TYPE fades in over 10 ms. TONE takes the top off afterwards (500 Hz to 20 kHz). |
| FOLD (a DRIVE type) | Drive, symmetry, tone, mix. **A wavefolder**: past the top the wave folds back down, and pushed harder it folds again and again, so a plain sound grows bright, buzzing overtones that move as it is played louder or softer. DRIVE is how hard it is pushed, 1.5 to 12 times; it starts at 35%. **The loudness stays about level as DRIVE rises.** SYMMETRY, -100% to +100%, moves the folds off centre, so the wave folds sooner one way than the other: at 0% only the odd overtones (hollow); off 0 the even ones come in too. Turning it while a note holds sweeps the sound, as a filter does. TONE takes the top off afterwards, 500 Hz to 20 kHz; it starts at 80%. **Not SATURATE's FOLD**: that one rounds every turn and pushes six times at most; this one has straight, steep sides between rounded corners, so at the same push it has far more high overtones (40 dB and more), goes twice as far, and has SYMMETRY. |
| FUZZ (a DRIVE type) | Fuzz, tone, gate, mix. **A fuzz pedal**: the sound pushed so far it comes out nearly square, one side clipped harder than the other. FUZZ is how far, 6 to 48 dB; it starts at 70%. The loudness stays about level as it rises, and quiet and loud notes come out at about one level. TONE: down is dark and woolly, the middle scooped, up thin and cutting. GATE makes quiet sound sputter and stop instead of hissing on (0 is no gate); it starts at 20%. **High notes and slides stay clean**: far less of the fizz that does not follow the pitch is left. The very top is a touch softer for it. |
| CRUSH | Bits, rate, mix. Fewer bits and fewer samples: the old digital grit. BITS is 16 BITS down to 3; it starts at 10. RATE keeps one sample in so many, FULL to 1 IN 40; it starts at 1 IN 3. Turned, each slides there. |
| RING (a CRUSH type) | Freq, wave, spread, mix. **Metal, bells, robots: a ring modulator.** The sound is multiplied by a steady wave of the effect's own, so every note comes out as two, one FREQ above it and one FREQ below (a 1 kHz note and a FREQ of 300 HZ give 700 Hz and 1.3 kHz), and the note itself is gone. FREQ is 1.0 HZ to 4.0 KHZ, about a fifth a push; it starts at 332 HZ. It does not follow the notes you play. Under 20 HZ it is a choppy tremolo that flips the wave over; 50 to 500 HZ, a robot or a bell; higher, a harsh shimmer. WAVE: SINE (the two new notes only; where it starts), TRIANGLE (a little more: faint ones further out), SQUARE (much more: a buzz). A new WAVE fades in over 10 ms. SPREAD puts the right side's wave behind the left's, up to a quarter of a turn: at a slow FREQ the sound swings from side to side; faster, it is wider. It starts at 0%. The wave starts at its top, so the first moment of a hit comes through whole; after four seconds with no sound it starts there again, so hits far apart all sound alike. MIX starts at 100%. |
| CROSS (a CRUSH type) | Pitch, algorithm, timbre, mix. **The sound tangled with a steady tone of the effect's own**: a fuzzy organ, a clangy robot, a broken digital buzz. PITCH is the tone's note, C2 to C6, a semitone a push; it starts at C4, and swoops to a new one as COMB's does. It does not follow the notes you play. ALGORITHM is how the two are joined, a smooth sweep through six: BLEND (the two side by side: TIMBRE goes from all tone to all sound), FOLD (the two added and folded over, harder as TIMBRE goes up), DIODE (an old analogue ring modulator: rough, with some of the sound bleeding through; where it starts), RING (a clean ring modulator: the two multiplied, then pushed into a soft top by TIMBRE), GLITCH (the two as numbers, their bits crossed: TIMBRE goes from the two added to a broken buzz) and COMPARE (whichever of the two is lower, louder, or over a line: TIMBRE steps through four such rules). Between two names it is both, faded, and reads their first letters and how far along, as VOWEL does: F-D 40% is 60% FOLD and 40% DIODE. TIMBRE is each one's own amount, as above; it starts at 50%. Loud or quiet, every sound is joined as if it came in at one level and given back at its own, so it comes out about as loud as it went in (drums or a held note within about 3 dB, at any setting) and silence stays silence. **The tone dies away with the sound**: about 10 dB down a fifth of a second after a hit, gone in about a second. Each side is its own: a sound on the left alone leaves the right silent. After four seconds with no sound the tone starts again at its top, so hits far apart all sound alike. MIX starts at 100%. |
| WEAR (a CRUSH type) | Wow, dirt, drops, tone. **Old tape, worn records**: the pitch sways, hiss and crackle ride on the sound, now and then it drops away for a moment, and the top and the bottom are worn off. WOW is the sway: a slow one (about one every two seconds), a faster flutter (about six a second) and a slow drift that never repeats; at 100% the pitch strays about 30 cents either way at worst (a cent is a hundredth of a semitone). It starts at 30%. DIRT is hiss and crackle; they come with the sound and fade out with it, so silence stays silence. At 100% the hiss is about 20 dB under the sound and it crackles about 25 times a second; at 25%, where it starts, the hiss is 16 times quieter and it crackles a few times a second. DROPS is the chance of a dropout: for 40 ms or more the sound sinks 6 to 24 dB and comes back, as where the tape was creased. At 100%, nearly one moment in three; at 20%, where it starts, one every few seconds. TONE is how worn: the top rolled off (down to 2.5 kHz) and the bottom thinned (up to 150 Hz); 0% is not worn at all. It starts at 40%. No MIX: with every setting at 0 the sound is untouched, but it does not start there, so adding it wears the sound at once. After four seconds with no sound it starts afresh, so hits far apart all wear alike. A bounce rolls its hiss, crackle, dropouts and drift afresh (a TAKE: see Bouncing). |
| CHORUS | Rate, depth, type, mix. Copies of the sound, a little late and wavering. RATE is how fast they waver, 0.10 HZ to 8.0 HZ; DEPTH how far. TYPE: CHORUS (three copies a side, which makes one sound into several and spreads it left and right), ENSEMBLE (three copies, each at its own speed: thicker, less regular), VIBRATO (one copy, the same on both sides: the pitch itself wavers; at full mix there is no plain sound), FLANGE (one very short copy fed back into itself: the jet sweep). MIX starts at 80%. These ENSEMBLE and FLANGE are not the ENSEMBLE and FLANGER types: each of those has its own row. |
| FLANGER (a MOD type) | Rate, depth, feedback, mix. **The jet sweep**: the sound laid over a copy of itself a moment late, and that moment swept up and down, so the notches where the two cancel sweep through the sound. RATE is how fast, 0.10 HZ to 8.0 HZ; it starts at 0.24 HZ. DEPTH is how far: at 100% the copy runs from about 0.35 to 7.3 ms late, at an even speed in pitch; it starts at 70%. Above 2 HZ the sweep narrows as RATE rises, so the pitch never bends more than it does at 2 HZ, even when RATE is thrown to the top at once. FEEDBACK, -100% to +100%, sends the copy round again; it starts at +60%. Up, the peaks between the notches ring metallic; down, they sound hollow, an octave lower. Noise comes out about as loud at any FEEDBACK, but a steady note sat on a peak rings louder at the ends (up to 11 dB). MIX starts at 100%, where the plain sound and the copy are half and half and the notches go all the way down. Both sides sweep together, so the jet sits in the middle. **Not CHORUS's FLANGE**: that one's feedback is fixed, its sweep is shorter and lingers at its ends, and its two sides are a quarter turn apart. |
| ENSEMBLE (a MOD type) | Rate, depth, spread, mix. **A string section from one sound**: three copies, each a little late, swung by two waves at once, a slow swirl and a fast shimmer, a third of a turn apart, so at every moment one copy is sharp, one flat and one between, and **on average they stay on the note**. RATE is the swirl, 0.10 HZ to 8.0 HZ; it starts at 0.58 HZ. The shimmer runs at 9.7 times it, never over 10 Hz. DEPTH is how far both swing; it starts at 60%. SPREAD is how wide: the right side's copies swing against the left's, half a turn on at 100%; at 0% the two sides are alike. It starts at 70%. The copies are darkened from 7 kHz up, so the top stays clean. MIX starts at 100%, where the plain sound and the copies are equally loud. **Not CHORUS's ENSEMBLE**: there each copy wanders at its own speed, so their pitch drifts; it has no SPREAD and no high cut. |
| PHASER (a MOD type) | Rate, depth, feedback, mix. **Notches sweeping**: the sound goes through six stages that each make some pitches come out a little later than others (they change no loudness), and is laid over the plain sound, so where the two are half a wave apart they cancel: three notches, sweeping up and down, spread unevenly (not a flanger's even comb). RATE is 0.10 HZ to 8.0 HZ; it starts at 0.37 HZ. DEPTH is how far: at 100% the sweep runs from 105 Hz to 3.9 kHz; it starts at 80%. FEEDBACK, -100% to +100%, feeds the last stage back into the first; it starts at +50%. Up, the peaks between the notches sharpen and whistle; down, they move to other places. MIX starts at 100%, where the notches go all the way down. The right side sweeps a quarter turn behind the left, so the notches move from side to side. |
| TREMOLO (a MOD type) | Rate, depth, shape, spread. **The level pulsing in time with the song**; with SPREAD, the sound moving from side to side. RATE is one pulse, a note length that follows the tempo: 1/32, 1/16 TRIP, 1/16, 1/8 TRIP, 1/8, 1/4 TRIP, 1/8 DOT, 1/4, 1/2 or 1 BAR (TRIP is a triplet, three in the space of two; DOT is dotted, half as long again). It starts at 1/8. A new tempo or RATE changes its speed; the wave never jumps. DEPTH is how far down it goes: 0% is the sound untouched, 100% down to silence at the bottom of each pulse; it starts at 50%. SHAPE: SINE (a smooth swell; where it starts), SQUARE (on for half, off for half: chopped), RAMP (down at the start of each pulse and swelling back: the pumping sound with no kick), RANDOM (a new level each pulse, by chance). The jumps in SQUARE, RAMP and RANDOM are smoothed over about 4 ms, so none clicks; a new SHAPE fades in over 10 ms. SPREAD is how far the right side's wave runs behind the left's, up to half a pulse: at 100% one side is up while the other is down. It starts at 0%. No MIX. **In time, but not on the beat**: it knows the tempo, not where the bar is, so its wave starts at its top (RAMP: its bottom) when sound comes after 4 seconds of none, and runs on from there. |
| PITCH (a MOD type) | Pitch, fine, grain, mix. **The sound again, higher or lower**: an octave under a bass, a fifth over a lead. PITCH is -12 to +12 ST (semitones), one click each. FINE is -50 to +50 CENTS on top: a few either way at part MIX thickens a sound, as two players a hair apart. GRAIN is how long each piece it reads is, 20 to 120 MS: short is quick and buzzes on low notes; long is smooth and blurs fast playing. It starts at 60 MS. Each piece is joined on where the sound lines up, so a held note stays at one level. Shifted up, the very top of the sound is cut first, so a bright sound does not fizz. At 100% MIX only the shifted sound is left. At PITCH 0 and FINE 0 the shifted sound is the sound a little late, so with MIX part way it sounds hollow (a comb), as any shifter does. It starts an octave up (+12 ST) at 50% MIX. |
| CLEAN (a DELAY type) | Time, feedback, tone, mix. The plain echo. TIME is 1/16, 1/8, 1/8 DOT, 1/4, 1/4 DOT or 1/2, and follows the tempo; it starts at 1/4. FEEDBACK is how much of each echo goes round again, 0 to 100%. TONE is how bright the echoes stay. MIX starts at 35%. A new TIME (or tempo) crossfades to the new echoes in 30 ms; the other settings slide, so none clicks. |
| TAPE (a DELAY type) | Time, feedback, age, mix. **A tape echo**: each repeat is duller, thinner and a little bent. TIME is 1/16, 1/8 TRIP, 1/8, 1/4 TRIP, 1/8 DOT, 1/4, 1/4 DOT or 1/2, and follows the tempo; it starts at 1/8 DOT. Turn TIME while it sounds and the echoes swoop in pitch, as tape does when its speed changes. FEEDBACK goes to 120%: past 100% it howls and holds there; it does not blow up. **It does not howl for ever either**: while sound is coming in, and for 30 seconds after the last of it, FEEDBACK is what it reads; left alone longer, a FEEDBACK over 90% eases back to 90% and the echoes die away. Play into it again and it is back at once. A FEEDBACK of 90% or less is never touched. AGE is how worn the tape is: more wobble in pitch, duller and thinner repeats, a lower ceiling on the howl. MIX is how loud the echoes are; the sound itself stays as it is. |
| PING (a DELAY type) | Time, feedback, tone, mix. **A clean echo that bounces from side to side**: the first repeat on the left, the next on the right, and so on. TIME is TAPE's eight choices. FEEDBACK is 0 to 100%, how much of each repeat is in the next; it does nine tenths of what it reads, so it cannot ring for ever. TONE is how bright the repeats stay: low is duller each time across. A sound in the middle, or on one side only, bounces all the same. The first repeat is not dulled: a sound in the middle comes back exactly as it was, one on one side at half its size. Turn TIME while it sounds and the echoes swoop in pitch, as TAPE's do. |
| DUB (a DELAY type) | Time, feedback, tone, mix. **A dark echo that can howl**: each repeat is darker and thinner than the last, and past 100% it rises into a held howl that TONE sweeps: the dub siren. TIME is TAPE's eight choices; it starts at 1/8 DOT. FEEDBACK is 0 to 150%; it starts at 72%. **Past 100% it howls** and holds there, under a ceiling. TONE is where the echoes are kept: each time round they pass a band about two octaves wide, centred on 250 Hz at 0%, 1 kHz at 50% and 4 kHz at 100%; it starts at 45%. Low is dark and boomy, high thin and bright, and the howl rings there, so **turning TONE while it howls sweeps it**. Turn TIME while it sounds and the echoes swoop, half as fast as TAPE's; there is no wobble. The echoes are one for both sides, in the middle. **It does not howl for ever**: as TAPE, but left alone longer than 30 seconds, a FEEDBACK over 85% eases back to 85%. MIX starts at 35%. |
| REVERSE (a DELAY type) | Time, feedback, mix. **Echoes played backwards**: a hit comes back as a swell that rises into it. TIME (TAPE's eight choices) cuts the sound into pieces that long, and each piece is played back to front during the next; it starts at 1/8 DOT. **The first sound after a silence comes back with its peak exactly one TIME after it**, its tail swelling up first. A later hit comes back anywhere from just after it to two TIMEs after, by where it falls in its piece, and hits in one piece come back in reverse order. FEEDBACK is 0 to 100% and does nine tenths of what it reads; it starts at 30%. Each time round turns the sound round again: backwards, forwards, backwards... Each piece fades in and out over 4 ms, so its edges do not click. A new TIME (or tempo) is taken at the next piece, with no swoop. MIX starts at 40%. |
| STUTTER (a DELAY type) | Length, repeats, chance, mix. **Now and then, by chance, it catches a slice of the sound and plays it again and again**, in time with the song: a drum break retriggered, a voice's "n-n-n-no". LENGTH is how long a slice is: 1/32, 1/16 TRIP, 1/16, 1/8 TRIP, 1/8, 1/4 TRIP, 1/4 or 1/2; it starts at 1/16. REPEATS is how many times the slice is heard, the first included: 2, 3, 4, 6 or 8 TIMES, and then the sound goes on; it starts at 4 TIMES. Time is cut into places, each REPEATS slices long, counted from the first sound after 4 seconds of none; CHANCE is how likely each place is to stutter (0 never, 100% every one); it starts at 50%. **The dice fall the same way every time it starts**; a bounce rolls them afresh (a TAKE: see Bouncing). So a loop that starts on its first beat has its places on the beat. LENGTH and REPEATS are taken at the start of a place. Each repeat comes in by a 4 ms crossfade that ends on the slice's edge, so a hit's attack is heard whole every time. MIX starts at 100%, where the repeats take the sound's place. **On ECHO it gives back only the repeats**: when a place stutters, its slice of what was sent comes back REPEATS less one more times, each as loud as it went in, and then stops. It has no FEEDBACK, so nothing rings on past a place. |
| GRAIN (a DELAY type) | Size, pitch, density, mix. **The last second of the sound, cut into little pieces (grains) and played back at random**: a cloud of repeats, a shimmer, a backwards wash. Each grain starts at a random place in the last second, swells in and fades out on a smooth curve, and goes to a random place between left and right. SIZE is how long a grain is: from a third of the way round, 7.8 MS up to 4.00 S at the right; it starts at 139 MS. **The left third plays them backwards** (REV): 4.00 S at the far left, down to 7.8 MS at the third. PITCH is the grains' pitch, -24 to +24 semitones, a semitone a push; it starts at 0 ST, the sound's own. DENSITY is how many grains start a second, on average and at random: 0.36 to 74 HZ; it starts at 8.81 HZ. **Long grains hold DENSITY down** so that about ten sound at once on average, and the dial reads what you get: at SIZE 1.53 S it goes no higher than 6.52 HZ, at 4.00 S no higher than 2.50 HZ. Up to 16 sound at once; when all 16 are sounding, the one nearest its end fades out quickly to make room for the next. The more there are at once, the quieter each and the wider they spread, so a thick cloud is about as loud as a thin one. SIZE and PITCH are taken as each grain starts; DENSITY and MIX slide. **The dice fall the same way every time it starts** (after four seconds with no sound), and a bounce rolls them afresh (a TAKE), as STUTTER's and WEAR's. It has no FEEDBACK: once the sound stops, new grains go on for about a second, each sounding its length. MIX starts at 35%. On ECHO it gives back only the grains. |
| ROOM (a REVERB type) | Size, damping, mix. **A room, from a closet to a large room.** SIZE is the room itself: how far apart its walls are, how soon it answers (0.3 to 3 MS), and how long it rings (0.3 S at none, about 1 S at 60%, 2.4 S at full). It answers almost at once with a dense burst of early echoes, the way a real room does, and the side a sound comes from is heard first on that side. DAMPING is how soon the highs die: none is bright, full is dark and soft. MIX is from the sound alone to the room alone, at equal loudness all the way; it starts at 30%. Its notes drift a hair, so the tail never rings on one note. Turning SIZE while it sounds bends the room's pitch for a moment. |
| HALL (a REVERB type) | Size, decay, tone, mix. **A concert hall: dense from its first moment, with a smooth tail that keeps moving.** SIZE is the hall: how big it is, how its early echoes are spread, and the gap before it answers (2 to 24 MS). DECAY is how long the tail lasts, 0.3 S to 20 S, at any SIZE; it starts at 2.0 S. TONE: low is dark (the highs die soon); the middle, where it starts, is a real hall's (the highs last about half as long, the lows a little longer); high is bright, and above the middle the lows are thinned. MIX is from the sound alone to the room alone; it starts at 30%. Its notes drift a hair all the while, so a long tail is a smooth wash, never the same few notes ringing on; a note held into it swells and dips a little, as in a real room. Turning SIZE while it sounds bends the room's pitch for a moment. It is what a new song has on SPACE. |
| SPRING (a REVERB type) | Drip, decay, tone, mix. **A spring tank: the boing.** In a spring the high notes travel slower than the low ones, so a click comes back as a quick sweep, low first, and each time round it is longer. DRIP is how strong that sweep is (at 0%, plain echoes); it starts at 70%. DECAY is 0.4 S to 4.0 S; it starts at 1.6 S. TONE: low is dark (the highs die soon). Like a real one it passes little under 100 Hz or over about 4 kHz, takes the left in at one spring and the right at the other, and gives each side mostly one spring and some of the other. |
| PLATE (a REVERB type) | Pre, decay, tone, mix. **A plate reverb**: a dense wash from its first moment, with no early echoes to pick out, and an even fall. PRE is a gap before it answers, 0 to 100 MS; it starts at 10 MS. DECAY is 0.3 S to 20 S, as HALL's; it starts at 2.0 S. TONE: low is dark, high is bright; at any setting the lowest notes die a little sooner than the rest. Left and right go in together and come out wide. |
| BLOOM (a REVERB type) | Bloom, decay, tone, mix. **A reverb that swells in after the sound** instead of starting with it: a hit is heard dry, then its reverb rises out of nothing and falls away. A held chord gathers a cloud under it, dense and smooth. Left and right go into it together. BLOOM is how long the swell takes, 0.05 S to 4.0 S; it starts at 0.69 S. Short, the reverb's start is only blurred; long, it fades in under the music. DECAY is how long the tail lasts once it has swelled, 0.3 S to 20 S; it starts at 3.0 S. TONE: low is dark, high is bright. **BLOOM turned while it sounds moves slowly** (0.05 S to 4.0 S takes about 8 seconds), and the sound in the swell bends in pitch on the way, an octave down at most. |
| SHIMMER (a REVERB type) | Shimmer, decay, tone, mix. **A reverb whose tail rises**: each time round, part of it goes through an octave-up shifter, so a note's reverb grows a halo an octave above it, then two, thinner as it climbs. SHIMMER is how much goes round an octave up: at 0% it is a plain reverb; at 100% the tail is mostly octaves. It starts at 50%. DECAY is 0.3 S to 20 S; it starts at 3.7 S. The octaves fade as they climb past the top, so at 100% a long tail is shorter: at 20 S a little under half as long. TONE: low is dark, and the octaves die soon with the highs; high is bright. |
| COMP | Threshold, ratio, speed, mix. **A compressor**: it turns the loud parts down and then the whole up, so a sound is more even and sits forward. THRESHOLD is how loud "loud" is, -48 to 0 DB (lower catches more); it starts at -18 DB. RATIO is how hard: 1.5:1, 2:1, 3:1, 4:1 (where it starts), 8:1 or 20:1. SPEED is how fast it acts and lets go, as one knob that reads both: 1/50 MS (it catches every hit) to 30/400 MS (hits get through, the whole is held together). MIX part way keeps the plain sound beside the squashed one. The level comes back up by itself. It does not listen below 60 Hz, so a kick's thump does not pull everything down. After each wave top it waits 12 ms before it lets go (inside the time SPEED reads), so a low note is not made rough at a fast SPEED. **While sound passes, a brass strip at the foot of the THRESHOLD dial shows how far it is turning the sound down**, growing from the right (the whole width is 24 dB), and the heading says it in words (TURNING DOWN 7 DB). **On the master it glues a mix together** (MASTER does that and a limiter in one slot). |
| DUCK (a LEVEL type) | Amount, release, source. **The track dips each time a drum is hit**, and comes back up: the pumping sound, or room made for the kick. SOURCE is which drum: a lane, LANE 1 to LANE 8, of the **first drum track** in the song (lane 1 is the kick in the built-in kits). AMOUNT is how far it dips (100%: right down to nothing); it starts at 60%. RELEASE is how long it takes to come back, 20 MS to 1.0 S. It goes by the hit itself, not by the drum's sound: it works with the drums muted or that lane turned right down, and every hit counts whatever its level (each hit of a ratchet, and a drum played by hand). No MIX. A brass strip at the foot of the AMOUNT dial shows how far it is dipping, and the heading says it in words, as COMP's does. On the master it dips the whole song. |
| LIMITER (a LEVEL type) | Gain, ceiling, release. **A hard top: nothing comes out over the CEILING**, to the sample. GAIN pushes the sound into it, 0 to +20 DB (1 DB a push): the peaks are held down, so the whole sounds louder for the same top. It starts at +3 DB. CEILING is the top, -10.0 to 0.0 DB (half a DB a push); it starts at -2.0 DB. RELEASE is how fast it lets go after a peak, 20 MS to 1.0 S: short is loud and pumps, long is smooth. It turns down along a gentle S, never a sharp corner. **It keeps the sound turned down for 10 ms after each peak before it lets go**, so a low note (a sub, a kick's boom) is not made rough even at a short RELEASE; the price is a little loudness at the same GAIN (0.3 to 1.3 dB). **Last on the master it is the real top**: the master's LEVEL comes before the master's effects, and nothing after it rounds the peaks (without a LIMITER there, a soft top rounds anything over about -2 dB). It sees each peak coming and turns down before it, so the sound always comes out 3 ms late: it is meant for the master, where everything is late alike (on one track it puts that track 3 ms behind the others). No MIX. A brass strip at the foot of the GAIN dial shows how far it is turning down, and the heading says it in words, as COMP's does. |
| MASTER (a LEVEL type) | Glue, punch, loud, ceiling. **A compressor into a limiter, in one slot, made for the master; either side can be turned off.** GLUE is how much the compressor holds the whole together: OFF, then 5% (gentle) to 100% (firm); it starts at 30%. It is **level matched**: it makes up what it takes, following the music over a second or two, so turning GLUE up holds the sound together, it does not just make it louder. PUNCH is how long a hit gets through before the compressor acts, 0.3 MS (it catches every hit) to 30 MS (the front of each hit gets through: punchier); it starts at 3.0 MS. It lets go by itself: quickly after a lone hit, slowly after a loud passage, so it does not pump. LOUD pushes the limiter, 0 to +12 DB (half a DB a push): **the one setting meant to make it louder**. It starts at +3 DB. CEILING is the top: OFF, -3, -2, -1, -0.5 or -0.3 DB; it starts at -1 DB. **Nothing comes out over it**, to the sample, and last on the master it is the real top, as LIMITER's is. CEILING OFF turns the limiter off (LOUD with it: it reads OFF); GLUE OFF turns the compressor off. Both OFF is the sound as it came in. Like LIMITER it sees what is coming, so the sound always comes out 3 ms late, whichever side is on (on one track it puts that track 3 ms behind the others). Neither side lets go between the tops of a low note, so a sub is not made rough. No MIX. The heading says what both sides are doing (GLUE 3 DB  LIMIT 1 DB); a brass strip on the GLUE dial shows the compressor, one on the LOUD dial the limiter. |
| SNAP (a LEVEL type) | Attack, sustain, mix. **It shapes each hit**: it listens not for how loud the sound is but for how it moves. ATTACK (-100 to +100%) turns the start of each hit down (a brush instead of a stick) or up (it cracks); it starts at +50%. SUSTAIN (-100 to +100%) turns each hit's tail down (dry, tight) or up (big, roomy); it starts at 0%. A steady sound is left alone. **It reads the level over the last 14 ms**, so a low note or a long kick's tail is not made rough. So hits closer together than that (a flam, a very fast roll) are shaped as one, and in a busy pattern each hit starts over the tail of the one before, so it cracks less than a hit from silence (sixteenths at 120 BPM, ATTACK +100%: its first ms about +3 dB, where a hit on its own gets about +12). Nothing is late, so MIX part way lays it under the plain sound. |

Effects are kept in the song. They can be changed while it plays. Stopping
all sound empties their tails.

**The newer types slide their settings** to where they are turned instead of
jumping, so they can be turned while sounding without a click, and so does
ROOM. Four of the oldest (FILTER, DRIVE, CRUSH and CLEAN) do not. A few settings of the newer ones act at once all the same:
COMP's THRESHOLD, RATIO and SPEED (its turning down then follows at its own
speed) and DUCK's SOURCE; REVERSE's TIME and STUTTER's LENGTH and REPEATS
are taken at the next piece or place, GRAIN's SIZE and PITCH at the next grain. A song that uses a newer type, opened
by an older version of the program, loads without that effect: the slot is
left as it was.

## Stop all sound

**Hold all four shoulder buttons (L1, L2, R1, R2).** The sound is shut off
within 5 milliseconds and stays off for as long as they are held. The song
stops, every drum is cut and every note is let go. It works on every screen
and changes nothing else.

Let go, and the sound opens again once whatever was left has died away, or
at the next thing you play, or after three seconds at the latest. The top
bar says SILENCED until it has.

A notice comes up (ALL SOUND STOPPED), in case it was an accident. Once
the buttons are let go, any button puts it away (that press does nothing
else), or it goes by itself after four seconds.

What the shoulder buttons did on the way to all four is put back: the tab, a
bar, a cell or a scene copied (or a copy cleared) by the R1 among them.
A recording is left as it was (R1 neither starts nor stops one: L3 does). **Name keys that R1 opened on the way**
(R1 first on PRESET) are closed again, nothing saved; keys that were up
before the panic stay up with what was typed.

## SETUP (the SET tab)

![The SET tab](manual/volume.png)

**Which version this is** shows at the top right of the SET tab (and on the
help card, the WiFi page, and the first line of `apotheca.log`): `BUILD 979`
and the day it was built. The number goes up by one with every build.

The rows stand under five headings: **SONG** (TEMPO, CHORD PACK, KEY, SCALE,
TRACK NAME, BOUNCE), **PLAYING** (CLICK, COUNT IN, MUTES, RECORD, QUANTIZE), **LOOK** (TEXT
SIZE, THEME, PIANO ROLL), **HANDHELD** (VOLUME, BRIGHTNESS, STICK LIGHT, LIGHT
COLOUR, RING LEVEL, STICK SPEED, TURBO) and **SETUP** (WIFI PAGE, NETWORK, HOTSPOT, BUTTONS, CONTROLS). The page moves
a row at a time; a small arrow after a heading says there are rows out of sight
that way. **L1 / R1** go to the first row of the heading before / after
(round the ends: R1 on SETUP is TEMPO again), so THEME is three presses
from TEMPO: R1, R1, DOWN (it was eleven). **UP on the first row goes round to
the last, and DOWN on the last to the first**, a press at a time (CONTROLS is
one press from TEMPO: UP); a held D-pad or the stick stops at the end. While a
track's name is typed L1 and R1 are the keys'.

| Row | Left / right | A |
| --- | --- | --- |
| TEMPO | A beat a minute | **Tap it in time**: from the second tap the tempo is the beat of the last five taps (a pause of two seconds starts again). The box above the bar says TAPPED: 117 BPM |
| CHORD PACK | Another pack | |
| KEY | The song's key, C to B (round) | |
| SCALE | **SCALE LOCK**: CHROMATIC (no key: every key, the usual), MAJOR, MINOR, DORIAN, PHRYGIAN, LYDIAN, MIXOLYDIAN, LOCRIAN, MAJOR PENT, MINOR PENT, HARMONIC MINOR, BLUES. On, the piano roll's cursor steps left / right only through the scale's keys (and any key a note of the bar shown is on, so it can still be reached), the keys out of it are drawn dim, a note carried sideways (hold R1) goes to the next key of the scale, and the chord pack's chords are moved into the key (a major pack in a minor scale to its relative major: C major's chords in A minor stay C, Dm...). Kept in the song; a step of undo | |
| TRACK NAME | A name for the track being worked on, from a list | **Type one**, when A is let go (hold A + left / right only picks from the list): a grid of letters and numbers. A types, **Y deletes a letter, B keeps the name and leaves** (with nothing typed B leaves and the name stays as it was), START keeps it too (with nothing typed: the instrument's own name). Ten characters. |
| VOLUME | A twentieth | |
| BRIGHTNESS | The screen, 10% to 100% in fives (also **MENU + the volume keys**, ten at a time). **Only on Apotheca's own system for the RG40XXV** | |
| STICK LIGHT | The light round the stick: OFF, ON (steady, in LIGHT COLOUR), BEAT (a flash on every beat while the song plays), STEPS (the ring goes round once a scene: its sixteen lights share the scene's length, the bar's first step in brass). **Only on Apotheca's own system** | |
| LIGHT COLOUR | The ring's colour: THEME (a colour picked for each theme: BROWN's is BRASS, DRACULA purple, NORD frost blue, GRUVBOX orange, TOKYO indigo, MONOKAI lime, SOLARIZED cyan, GITHUB blue, LATTE mauve, ONE magenta), TEAL, PURPLE, BRASS, RED, ORANGE, YELLOW, GREEN, BLUE, PINK, WHITE, TRACK (a colour for each track: the track you are on; while it is chosen each track's head on the SONG screen wears a thin bar of its colour along its foot, so the ring can be matched to a track), RAINBOW (each light its own colour, turning a light a beat while the song plays). **Only on Apotheca's own system** | |
| RING LEVEL | The ring's own brightness, 10% to 100% in fives, apart from the screen's. **Only on Apotheca's own system** | |
| TURBO | OFF or ON. ON lets the processor run at its top speed, 1512 MHz instead of 1416: about 7% more room for sound, but the handheld runs warmer and the battery goes sooner. The clock now is shown beside it. OFF until you turn it on, and kept for next time. **Only on Apotheca's own system** | |
| STICK SPEED | How fast the stick goes, 25% to 150%, kept for next time. **At 50% it is the held D-pad's own pace**; at 75% (as it starts) half as fast again, at 100% twice | |
| TEXT SIZE | SMALL, MEDIUM, LARGE or XL, kept for next time | |
| THEME | The colours: BROWN, DRACULA, NORD, GRUVBOX, TOKYO, MONOKAI, SOLARIZED, GITHUB, LATTE or ONE, kept for next time | |
| PIANO ROLL SHOWS | 1, 2 or 3 octaves | |
| RECORD | OFF, or ON: while the song plays, what you play is written: the PADS tab, X on the piano roll or the drum grid, a USB keyboard. **L3 (the stick pressed in) on PADS, the drum grid or the piano roll** turns it on or off too (from stopped: for one take, and the song plays). (It was USB KEYBOARD until 2026-12-01) | |
| QUANTIZE | How far what you record is pulled onto its step: **100%** (as it starts: right on the step), 75%, 50%, 25% or **OFF** (as you played it). Every hit and key still goes on its nearest step; below 100% it keeps part of how early or late you were, as its nudge (at 50%, half of it). For the pads, X on the grids and a USB keyboard alike. Kept for next time | |
| CLICK | The metronome: OFF, ON (a click on every beat while the song plays, higher on a bar's first), RECORDING (only while it plays with RECORD ON). It is never in a bounce, and CATCH never takes it | |
| COUNT IN | OFF, 1 BAR or 2 BARS: **only before a recording**. With RECORD ON, START clicks one or two bars first (the box above the bar counts down the beats) and the song starts after it. START again calls it off. **A plain listen never counts in**: RECORD OFF, START plays at once. A take started by L3 (the stick pressed in) turns RECORD off again at its stop, so the next START just plays | |
| MUTES | AT ONCE, or NEXT BAR: a mute or a solo pressed while the song plays lands on the next bar line. Until then its M or S is drawn hollow on the track's head and the track sounds as it did. Stop lands it at once; pressing it back before the line calls it off | |
| WIFI PAGE | | On / off. On Apotheca's own system the row reads the page's name (`ON apotheca.local/4821`), with the address beside it (`or 192.168.1.5/4821`) |
| NETWORK | | **Only on Apotheca's own system.** Which WiFi network the handheld is on: **hold A + up / down** through those found, let go to join (see "Joining a network" below). **Hold B** a second forgets the one joined |
| HOTSPOT | | **Only on Apotheca's own system.** On / off. On, the handheld is its own network and a phone joins it (see "Our own network" below) |
| BUTTONS | | The button test |
| CONTROLS | | Hold a second: set the controls up again |

**B on a row under PLAYING, LOOK or HANDHELD puts it back to its usual
value** (CLICK OFF, COUNT IN OFF, MUTES AT ONCE, RECORD OFF, QUANTIZE 100%, TEXT
SIZE LARGE, THEME BROWN, PIANO ROLL 2 octaves, VOLUME 100%, BRIGHTNESS and
RING LEVEL 70%, STICK LIGHT ON, LIGHT COLOUR THEME, STICK SPEED 75%, TURBO OFF). B does
nothing on the SONG rows.

The first three belong to the song. The rest belong to the handheld and are
kept in `settings.txt` and `volume.txt` beside the program: written a second
after the last change (a held RIGHT writes once, at the end), and when
Apotheca quits or turns off.

The page shows twelve rows. Going down past BUTTONS moves it up a row to show
CONTROLS; a small arrow after HANDHELD (or PROJECT) says a row is out of sight
that way.

**BRIGHTNESS, STICK LIGHT, LIGHT COLOUR, RING LEVEL and TURBO** show only on Apotheca's own system for the
RG40XXV (`os/README.md`), where nothing else looks after the screen's light and
the ring round the stick. On the stock firmware the firmware keeps them and the
rows are not there. A tap of the power key
turns the screen off and the ring with it. Hold **MENU** and press a **volume
key** to change the brightness from any screen (the help card goes while you
do, so you see the screen itself).

### Joining a network (Apotheca's own system only)

On Apotheca's own system for the RG40XXV the WiFi is the program's, so it is
joined here. On the stock firmware the firmware joins it and this row is not
there.

1. Turn **WIFI PAGE** on. The radio only runs while it is on.
2. Go down to **NETWORK**. It says the network joined, or NONE, and beside it
   what is going on: LOOKING..., 3 FOUND, JOINING..., WRONG PASSWORD, NOT
   FOUND, or the handheld's address once it is on. It looks for networks
   when you reach the row and again every ten seconds.
3. **Hold A** and press **up / down** through the networks found, the
   strongest first. A small lock after a name means it needs a password.
   **Let go of A** to join it. B while A is held: nothing is joined.
4. A network the handheld knows already, or an open one, is joined at once.
   One that needs a password opens the keys: three sets (small letters,
   capitals, signs), **X** turns to the next set, A types, **Y deletes a
   letter** (held, it goes on deleting), **B or START keep it and join** (B
   with nothing typed leaves).
   8 to 63 letters. What you type is shown, so a wrong letter can be seen.
5. The handheld remembers it, and joins it by itself the next time WIFI PAGE
   is turned on. **Hold B** a second on NETWORK to forget it (the row says
   FORGETTING IT: CANNOT BE UNDONE while the bar fills).

The password goes to the system and is kept in `wifi/networks.conf` on the
APOTHECA drive, as any computer keeps its WiFi passwords. It is never written
to a log.

**Our own network**: where there is no router about (a studio, the road), turn
**HOTSPOT** on instead of joining one (the WIFI PAGE comes on with it: one
tap does both). The handheld becomes an open network
called `apotheca`, a phone joins it with one tap, and the page is reached at
`192.168.4.1` (the same number after it). The page still asks for
its PIN. The phone gets no way out through the handheld and keeps its own
internet. A again turns it off: the page goes off too, unless it was on by
hand (then a saved network rejoins by itself). While
it is on, NETWORK names it and HOLD B forgets nothing.

**`apotheca.local`**: on its own system the handheld also has a name on the
network, so the page can be opened as `apotheca.local/4821` (the same
number) as well as by its address. Both are shown, on the WIFI PAGE
row and in the list of songs. Where two handhelds share a network the second
is `apotheca-2.local`. A computer that does not look names up this way
(some Windows and Android ones) still has the address.

**THEME** changes the colours, and nothing else: every box, word and mark
stays where it was. It changes at once. Six are dark and four are light. All
but BROWN take their colours from well-known editor themes, adjusted so every
word and mark is as easy to read as in BROWN. The four light ones each have
their own tint, so they are easy to tell apart:

| Theme | |
| --- | --- |
| BROWN | the look Apotheca was built with; a new handheld gets it |
| DRACULA | purple-grey, with cyan, violet, orange and coral |
| NORD | cool arctic blue-grey, with pale green, mauve and sand |
| GRUVBOX | warm brown-black, with green, rose and yellow |
| TOKYO | deep navy, with aqua, lilac and amber |
| MONOKAI | charcoal, with lime, cyan, yellow and pink |
| SOLARIZED | warm cream, light, for daylight |
| GITHUB | cool white-grey, light |
| LATTE | rose-lilac, light: mauve, teal, peach and red |
| ONE | blue-grey with white boxes, light: bright blue, magenta, gold and crimson |

In every theme each colour keeps its job: the cursor and "on" (teal in
BROWN), automation, glides and chords (purple), a value changed from its usual
(brass), and stop and delete (red).

**TEXT SIZE** is how big the lettering is. It changes at once.

| Size | The three sizes of letter | |
| --- | --- | --- |
| SMALL | 12 / 14 / 16 | where Apotheca started |
| MEDIUM | 13.5 / 16 / 18.5 | |
| LARGE | 14.5 / 17 / 20 | what a new handheld gets; every screen was laid out at it |
| XL | 15.5 / 18.5 / 21.5 | a little bigger |

Some rows stay at LARGE whatever is chosen, because they were laid out to
the pixel: the bar across the top, the hints bar (and the buttons it draws
under a strip), the strip under the drum grid and under the piano roll, and
the controls setup. At XL a few words that would not fit their box stay at
LARGE too (a long recording's name, the help card's longest line): nothing
is cut short and nothing moves.

A still at a size, for looking: `--text-size small` (or `medium`, `large`,
`xl`) with `--view NAME --shot out.bmp`.

## The sound designer

A web page for building sounds on a computer's big screen. **The handheld
makes the sound**: the page is only the controls. Turn the WiFi page on
(SETUP), open its address in a browser, and follow "Open the sound
designer".

- It works on **the track being worked on** on the handheld, if that is a
  PHAZED, JAX-EP, FM-6, PHYSIC, ACID, CLOUD, MORPH, WEAVE, LEGION, SAMPLER or DRUMS track. Move to another track there and the page follows.
- **A SAMPLER track** shows its recording as a picture, with **START and END
  as marks to drag** (or click: the nearer mark comes to the click). They stop
  a percent short of each other, as on the handheld. Under it are its eight
  settings, read as the handheld reads them (PITCH, TUNE, START, END, ATTACK,
  RELEASE, LOOP, LEVEL). **PLAY** (or the space bar), held, plays it at its
  own pitch; the keys play it higher and lower. The list above the picture
  picks another recording from the card (a recording sent from the WiFi page
  is in it at once, one put there another way within five seconds). The page
  does not save presets; the handheld's PRESET row does. Every change is the
  handheld's own: undo, the song file and the SAMPLER screen follow.
- **A DRUMS track** shows its kit: **all eight lanes as pads** down the left
  (each with its sound, a small picture and a PLAY to hold); click a pad and
  its lane fills the right-hand side. A lane has its sound (the built-in drum, a synth model, or a recording from the
  card, picked from its list; a synth lane also has its named voices and
  its knobs, read as the handheld reads them), its picture with **START and END to drag**, **PLAY** (held:
  heard until it is let go; or hold 1 to 8 on the computer's keyboard), its
  VOLUME, CHOKE, FIT TO and FEEL (HUMAN TIME, HUMAN LEVEL, SWING), and its EDIT:
  START, END, FADE IN, FADE OUT, GAIN, PITCH, FINE, REVERSE, with
  **NORMALIZE** and **TRIM SILENCE**. Everything reads as the handheld
  reads it. The picture is what the KIT page's EDIT view draws: the whole
  file (or the built-in drum), the part played lit, as loud as GAIN and the
  fades make it. FIT is for a recording or a synth voice: a built-in drum has none. As on the
  handheld, the file on the card is never changed, and a lane's recording,
  EDIT, FIT, VOLUME, CHOKE, FEEL, SWING and synth voice are undone with undo.
- Every setting of the synth is on the page, in the same groups as the
  handheld's pages: **one tab a page**, with the eight macros (and a
  recording's or MORPH's picture) always in view above the tabs. **ALL
  PAGES** shows every page at once. Phazed's envelopes are drawn as lines.
  Turn something on the handheld and the page shows it. On a computer the
  page fits one screen; only the tab's own panel scrolls.
- Every page has **EFFECTS** and **MODS** tabs, whatever the instrument.
  EFFECTS is the track's three slots (each: which effect it holds, then its
  settings, read as the handheld reads them), its two sends, the ECHO and
  SPACE buses, the master's two slots, and the track's LEVEL and PAN on the
  mixer. MODS is the two MODs: KIND, TARGET, DEPTH, RATE, SHAPE, PHASE,
  LENGTH, SLEW, CHANCE, SPEED, and a STEPPER's row of 16 steps. Aiming an
  OFF MOD at something wakes it as an LFO, as the handheld's new one. A bus
  takes NONE or its own family; a TARGET that does not fit is nothing.
- **Play it** by clicking the keys or with the computer's keyboard
  (A W S E D F T G Y H U J K; Z and X change octave).
- **SAVE AS PRESET** keeps the track's whole sound under a name: the synth
  (macros included), its three effects, its two sends, GLIDE FROM and its two
  MODs. Not its LEVEL and PAN on the mixer: those are the song's balance. It
  appears at once in the handheld's preset list, in a folder called USER,
  and is kept as a file in `presets` beside the program (`NAME.phazed`,
  `NAME.jaxep`, `NAME.fm6`, `NAME.physic`). Saving under the same name again
  replaces it. Picked again, it puts all of that back (see "Presets" below).
- **ROLL A NEW SOUND** (PHYSIC only) is the handheld's Y on MAIN: a new
  strike and ring on the same MODEL.
- **FM-6 stands where QMOD stood** (gone from the program, 2026-11-15). What
  was made for QMOD does not carry over: an old `NAME.qmod` preset stays on
  the card, not listed, and an old song's QMOD tracks open as FM-6 tracks on
  its first preset (BRASS 1), knobs in the middle. They keep their notes,
  scenes, effects, sends, level and pan; not their sound, their macros'
  automation or a MOD on a macro.
- **JAX-EP stands where Twin Analog stood** (a synth of earlier builds, gone
  from the program now), and is another synth, so what was made for Twin
  Analog does not carry over:
  - **An old `NAME.twin` preset stays on the card but is not listed.** Nothing
    reads it. Delete it from the card if you want the room.
  - **An old song still opens.** Its Twin Analog tracks become JAX-EP tracks
    and keep their notes, chords, scenes, effects, sends, level and pan, and
    the automation of effects and sends. Their sound is not kept: each plays
    JAX-EP's first preset (String I), with the macros in the middle and no macro
    automation. Saved again, the song is written for JAX-EP.
  - A JAX-EP preset does not hold VELOCITY or BRILLIANCE. Those two belong
    to the track, and stay as set when another preset is picked.
  - **A song saved by builds 0.485 to 0.493 with a JAX-EP track** was saved
    on that synth's one sound then, "Start". It still sounds as it did (a
    song keeps every setting), but MAIN now names it String I, the first
    preset today.
- TRACK NAME on the page can be anything; on the handheld it is picked from
  a list (SETUP).

A song keeps the whole sound of each track, not only the preset's number,
so a song still sounds right if a preset is later changed or deleted.

## Presets

A preset is a synth's sound, and **it may hold the track's whole sound**: its
three effects, its ECHO and SPACE sends, GLIDE FROM and its two MODs.

| Preset | Picked, it... |
| --- | --- |
| One of your own, saved from now on | puts its whole sound in: every slot, send and MOD as saved (an empty slot is emptied) |
| A built-in that holds a track sound (a few added ones, like JAX-EP's PADS) | the same |
| A plain one: the booklet's, the cartridges', PHYSIC's own 32, one of your own saved before | changes the synth only, and leaves your effects, sends and MODs as they are |

- **One step of undo** takes a pick back: the synth, the effects, the sends and
  the MODs together.
- **Passing over a preset with a sound on the way to a plain one gives your
  own back.** Browsing from your sound (say a FILTER and a little ECHO) over
  PADS / Warm Pad (CHORUS and HALL) to a plain preset leaves your FILTER and
  ECHO, as if Warm Pad had not been passed. Turn anything while on Warm Pad
  and it is yours: the next plain preset leaves it.
- What is heard while browsing is what loads. A track whose effects came from
  a preset is an ordinary track afterwards.
- **B with A still held puts back the sound you started from**: the preset,
  its settings and macros, your effects, sends and MODs, all as they were when
  A went down, however many presets you passed (one press, where undo was one
  step a preset). Your effects come back with their automation and the
  TYPEs they remembered, even where a whole preset you passed put another
  effect in their place. The same on FOLDER, on the sampler's SOUND and
  PRESET, on CLOUD's RECORDING and on a drum lane's SOUND, as on the KIT stop.
  A then does nothing more until you press it again, and a stick still pushed
  moves nothing until it has come back to the middle (so the cursor stays on
  the box).
- **A new track starts plain** on its synth's first preset, whatever that
  preset holds.
- The mixer's LEVEL and PAN are never in a preset.
- **R1 on PRESET** on the INST screen saves the sound as a preset of its
  own: the name keys come up (A types, Y deletes a letter, **B saves and
  leaves**, as START does; with nothing typed B leaves and saves nothing; 24
  letters at most). It lands in the USER folder with everything above, on
  every synth. **On one of your own its name is typed in already: R1 then B
  saves over it** (a sound turned since it was picked, kept in two presses).
  Under a name taken it replaces that one, and says REPLACED (SAVED AS for a
  new one); while you type, the bar says B replace instead of B save, and the
  title over the keys says **B REPLACES THE PRESET: CANNOT BE UNDONE** (the
  old file is gone once it is written over).
- **Hold B a second on PRESET, on one of your own (USER)**: its file is
  deleted. A bar fills along PRESET and the bar at the bottom says DELETING
  THE PRESET: CANNOT BE UNDONE; let go sooner and it stays. Any other button
  calls it off, L2 / R2 and SELECT's tap too: back on PRESET with B still held,
  the bar starts again from empty (the same for a kit, the sampler's presets,
  and a recording in the list). The track keeps
  its sound, named now by the preset before it; another track on one of your
  own stays on it.
- A sampler saves the same way (recording, settings, CHOP and the whole
  sound), picked with hold A + up / down and deleted with B held a second;
  one of yours is kept as `NAME.sampler` in `presets`.
- Built-in presets beyond the synth's own are added after them, each in a
  folder of its own (JAX-EP's PADS, PHYSIC's SHIMMER, ATMOS, METAL..., FM-6's KEYS, BASS...). How to write one:
  `docs/plans/presets-plan.md`.

## A scene of any length

A scene lasts as many steps as its longest cell has: 16 for a bar, 32 for
two. **It can be cut to any number**: 13, or 23 (a bar and seven steps).

- **On any screen: hold SELECT and press L2 (a step shorter) or R2 (a step
  longer).** A line says "SCENE 1: 23 STEPS OF 32". It is the scene being
  worked on; on the SONG screen, the scene the cursor is on.
- On the SONG screen: on the scene's `x2` box, hold A and press left / right.
  Up / down there is still how many times it plays.

The number is the whole scene, for every track in it. Steps past the end are
shaded on both grids and kept: lengthen it and they are back. A scene that is
cut short shows its number in its box on the SONG screen. If a cell is later
made longer, a scene that was never cut grows with it.

(Songs kept before this said "steps to a bar"; they open with the same
length they had for one-bar scenes.)

## A scene's own tempo and meter

Every scene plays at the song's tempo in 4/4 until it is given its own. On
the scene's `x2` box on SONG, **hold L1: up / down is its tempo in BPM, left /
right the steps in its bars** (a bar of 12 is 3/4, of 8 is 2/4), with the
D-pad or the stick (the stick turns the tempo fast, and the steps a click at
once, then fast; one job a push). **B** puts
both back (the tempo follows the song, 16 steps). A line says each as it is
turned. Only the first steps of a pattern bar play in a short bar; the rest
are shaded on the grids and kept, as past a cut. The metronome clicks the
downbeat and every fourth step; a bounce and a MIDI file follow each scene
(a MIDI file writes the tempo and time signature where they change).

**One bar can have its own**: on the `x2` box, **hold X: left / right pick
the bar, up / down its tempo, L1 / R1 the steps in it**, each from the
scene's first. A brass corner on the box says a scene has bars of its own.
**X + B** puts the picked bar back to following the scene. A bounce and a
MIDI file follow each bar.

## Next scene: carry on from a copy

You have a loop going and want the next part of the song to start from it.

- **On any screen: hold SELECT and press Y.** A line says "SCENE 2: COPY
  OF 1".
- **On the SONG screen it copies the scene the cursor is on** (a cell or its
  REPEATS box), and the cursor goes onto the copy. On a track's head or
  +, it copies the scene being worked on, as elsewhere. In the list of
  songs SELECT + Y saves a rev instead, as Y does there.
- The scene you are on is copied whole into a **new scene right after it**:
  every track's cell, how long the scene is, how many times it plays, its
  tempo and meter, its automation. The scenes after it move down one. Nothing
  is written over.
- **You are put on the new scene**, on the same screen, track, bar and
  cursor. Carry on adding; the scene before stays as it was. SELECT + Y never
  does the screen's own Y (a mute, a catch, a new sound).
- **A song that is playing does not miss a step.** The two scenes are the
  same, so it goes on from where it was, now in the new one.
- **A cell or scene copied with R1 moves with its scene**: its brass mark
  is still on what you copied, and R1 on another cell or row still pastes.
- One press, nothing asked. **SELECT + B takes it back** (and puts you, and
  the playing, back on the scene you came from); SELECT + A does it again.
- A song holds 64 scenes. With the 64th in use it says "NO ROOM: 64
  SCENES" and changes nothing. (A scene with nothing in it takes no memory
  and no time, so the 64 cost nothing until they are used.)
- **The SONG screen shows eight scenes at a time** and scrolls as the
  cursor moves: hold the D-pad down (about 2 s from the top to scene 64) or
  push the stick.
- **A song of more than 16 scenes on an older build** (one that holds 16) opens with its
  first 16 scenes only: the rest are not read, and saving it there loses
  them. A song of 16 scenes or fewer is written exactly as before.

## Bouncing: getting a song out

![Bouncing, on the SET tab](manual/bounce.png)

**SET tab, BOUNCE row.** Left / right picks what, A starts it when it is let
go (hold A + left / right only picks, as on other screens; **hold A + up / down
picks the TAKE**, below). **Hold B a second
stops one under way** (the row's bar fills); nothing of it is kept, not even
the tracks of an EACH TRACK already finished. The row says `STOPPING IT` until
it has stopped (a moment; longer if it was still loading the song's samples),
and A starts nothing meanwhile.

| What | Files written |
| --- | --- |
| THE SONG | One WAV of the whole song: every scene as many times as it plays, then **for as long as its echoes and tails take to die away**. Muted tracks are left out. |
| EACH TRACK | One WAV for every track by itself (stems), all the same length (the longest one's), so they line up in any other program |
| THIS TRACK | The track being worked on, by itself |
| TRACK TO SAMPLES | **A loop of this track, made into a recording** (to put on a lane or a sampler, and to free the handheld's work: a busy synth played back as a recording costs little). The track being worked on by itself (muted or not), the scene you are on played round once and then **the second time round kept**, so whatever rings past its end is heard at its start, as when it loops. **1, 2 or 4 whole bars** (the most the scene has, within twenty seconds: 4 bars at 120 BPM, 2 at 40); a scene under a bar, all of it. Stereo, 16-bit 48 kHz, in `samples/bounces` ("bounces/bass 1 take 3", after the track's name and its TAKE), where the list of recordings sees it at once. **The cell's FILL is left out**: a loop is the plain cell. On a lane, **a tap of A on FIT fits it to its bars**. The row says `done: "bounces/bass 1 take 3" in recordings` |
| MIDI FILE | One MIDI file of the whole song (Type 1): every scene as many times as it plays, one track per track, at the song's tempo. Notes and chords as written, with ratchets and nudges; drums as General MIDI on channel 10. Muted tracks are left out. Chance, swing and feel, strum, glide and automation have no MIDI in them and are left out |

A bounce is **not recorded as the song plays**. A second engine works the
song out again from the start, as fast as the handheld can. So you can
carry on (even play) while it works.

**Each bounce is a fresh TAKE.** Chance, the dice and every HUMAN, strum,
arpeggio order, GLIDE FROM RANDOM, the dice of a PHYSIC, CLOUD or MORPH
note, FEEL, a track's DICE, a MOD's RANDOM, DRIFT or STEPPER CHANCE, which
places STUTTER catches, WEAR's hiss, crackle, dropouts and drift and the
grains of a GRAIN effect roll afresh, so two bounces of a song with any of those in it are two performances.
The row says which take A will make (`THE SONG  TAKE 3`), and the file says it
too:

| Bounce | File |
| --- | --- |
| THE SONG | `my song take 3.wav` |
| EACH TRACK, THIS TRACK | `my song take 3 - 1 drums.wav`, one a track |
| TRACK TO SAMPLES | `bounces/bass 1 take 3` (the number counts that track's loops) |
| MIDI FILE | no take (MIDI has no chance in it): `my song 261128-141500.mid` |

- **A new song starts at TAKE 1**, and the count is kept in the song, so a
  song bounced again tomorrow goes on from where it was.
- **Make a favourite again: hold A + UP / DOWN** on the row to pick an earlier
  take (DOWN goes back; it stops at 1 and at the next new one). The row says
  `A: that take again`; let go, then tap A. (On the next new take, once there
  are earlier ones, the row's note says `hold A + up / down: earlier takes`.) **The same take of the same song
  is the same file to the last bit.** If you have changed the song since, it is
  that take of the song as it is now. Where a file of that name is already
  there, the time is added after the take (`my song take 3 261128-141500.wav`),
  so nothing is written over.
- After a bounce, and in another song, the row is back on the next new take.
- A song with no chance or rolls in it bounces the same in every take.
- What you hear as the song plays is not any take: playing is the song's own
  rolls, the same from the top every time.

**Where a bounce ends.** After the song's last step it runs on until there has
been no sound for seven seconds, and the file ends half a second after the last
sound. "Sound" is anything a 16-bit file can hold (90 dB under full). So a
dry song ends just after its last drum has rung out, and a long HALL or a
TAPE with its FEEDBACK up is all there, however long it takes. Echoes far
apart (a half note at 40 BPM is three seconds; a REVERSE echo there can come
six seconds after its hit) count as one tail.

There is a cap: **a tail is never longer than eight minutes**. One that would
be is faded out over its last second. No one delay or reverb rings that
long: at its most extreme settings and the slowest tempo (40 BPM) the longest
takes seven minutes to die away (TAPE, PING or DELAY at a half note with
FEEDBACK full), and at 120 BPM a third of that. HALL takes 48 seconds at most, PLATE
52, ROOM 15, SPRING 19. **Two in a row can**: a TAPE with FEEDBACK full in a track's slot feeding
another on the ECHO bus, at 40 BPM, would ring for about twelve minutes, since
the first keeps the second fed. That bounce stops at eight minutes, faded.

If the handheld loses power in the middle of a bounce, the half-written file
is deleted the next time Apotheca opens, or the next time a bounce starts.

While it works the row says `WORKING 37%`: how much of the song's own playing
is done. In a tail it says `TAIL 12 S` instead: how many seconds of tail so
far. Nobody knows how long a tail will be until it ends, so there is no
percentage to give.

Files are 48 kHz, 16-bit stereo, in a `bounces` folder beside the program.
**Dithered**: a whisper of noise, 96 dB down, is added before the sound is cut to 16 bits, so a fading tail
ends as a smooth hiss and not a grainy buzz. Under one step of the file nothing is added, so silence stays silence.
The WiFi page lists them under BOUNCES, to play, download or delete. (TRACK TO
SAMPLES is the exception: its one file is a recording, in `samples/bounces`.)

## Freezing: a busy track played as a file

**SONG tab, on a track's head, tap L1.** The track's whole song is worked
out once, by a second engine nobody hears (as a bounce is: the song plays on
while it works), and from then on the track plays that file instead of its
instrument. A busy synth played back as a file costs little, so freezing one
or two tracks can take a song the handheld was struggling with back to easy.
The head says how far along it is (`37%`, in place of the name); L1 again
while it works calls it off, and nothing is kept.

What is frozen is **the track as heard soloed, minus the master**: its
instrument with its effects and its own echoes, at unity and centred. The
head carries an **F mark** while it plays its file. Its **level, pan, mute
and solo stay live** (and a MOD on its level or pan), and the master and the
buses treat it as before. Everything else about its sound is locked, and says
`UNFREEZE FIRST`: its patterns, instrument, effects and sends. L1 on its head
unfreezes it, back to its instrument.

A change of the song's shape unfreezes every frozen track at once (said
once): the tempo anywhere, a meter, repeats, a scene's length, a scene moved,
pasted or emptied, the swing, the scale. Playing from a scene, or looping
one, does not: the file knows every bar. Undo can unfreeze too, where what it
puts back is no longer what was frozen.

The file is kept with the song (`samples/frozen`, "frozen/bass 1", after the
track's name), so **a song opened plays its frozen tracks frozen**, and undo
brings a freeze back. It is an ordinary WAV (**32-bit float** stereo, at the engine's
48 kHz: nothing in it is clipped or rounded, so a loud track frozen sounds as it played; one frozen before
BUILD 1182 was 16-bit, and still plays) with the bar lines carried past the sound: downloaded and put back it
still freezes,
but one whose shape is no longer the song's is stale, and the track plays
live (`FROZEN FILE STALE`). A frozen file in use cannot be deleted from the
recordings; deleting its track leaves it on the card, to delete there.

## Automation

A macro, a setting of an effect, a send, or a level or pan on the mixer can be
**moved by the pattern**.

1. **SELECT + X** turns WRITE on. A red WRITE chip shows in the top bar.
2. Play the song, and move the thing: hold A on a macro (INST), on an
   effect's setting, a send, a LEVEL or a PAN (FX: the track's, the buses' and
   the master's lines, and the two MIX lines), or on a head on SONG for its
   LEVEL and PAN, and turn it.
3. What you do is written step by step. Turn WRITE off (SELECT + X again) and
   it plays back every time round.

**Where it is written.** What belongs to a track (its macros, its effects, its
sends, its LEVEL and PAN) is written into **the track's cell** that is playing,
as a hit or a note is. What belongs to no track, **the master's effects, its
LEVEL and PAN, and what ECHO and SPACE hold**, is written into **the scene**
that is playing: turn the master's GLUE with WRITE on, and it comes back every
time that scene plays, whatever cell you were looking at. A scene's lanes run
the scene's whole length (its longest cell), and copy, move and empty with the
scene (NEXT SCENE, a scene pasted, REPEATS' hold B). **COPY A BAR copies only
the cell**, so it carries the track's lanes (its LEVEL and PAN too), never the
scene's master and bus lanes. A cell's FILL has its own
track lanes; the scene's lanes play their own bar under it.

| | |
| --- | --- |
| How fine | One value a step (16 a bar, for every bar of the cell). The setting **glides** to each value over the first half of its step, so a sweep is smooth, not a staircase. |
| Steps with nothing written | The setting rests where its knob is |
| A mark | A purple line under a macro or setting that has automation in the cell being worked on. While it plays, the box shows the value the pattern has it at. |
| Take it away | **B** on the macro, setting or send: back to its middle or default, and its automation in this cell is cleared |
| See and change it step by step | **Tap A** on the knob: its lane (next section). LEVEL and PAN too, on FX's MIX lines |
| What can be automated | A synth's eight macros; the four settings of each of a track's three effects; its two sends; its LEVEL and PAN on the mixer (a MOD on them moves about the automation). On the scene: the four settings of each of the master's two effects, the master's LEVEL and PAN, and the settings of what ECHO and SPACE hold (their LEVEL too). Not the settings on a synth's ADVANCED pages. |
| Undo | SELECT + B takes back a recorded pass like any other edit |

With WRITE off, moving a knob is only moving a knob. Stopped, nothing is
ever written.

### The lane: every step of one knob

![The lane of a macro](manual/auto-lane.png)

**Tap A on a knob** (a synth's macro on INST; on FX an effect's setting or a
send, on the track's lines, the buses' or the master's) and its **lane**
fills the screen: what the pattern does with that knob, one step at a time,
bar by bar. A tap is A down and up again quickly, with nothing turned; held,
A still turns the knob as ever. **LEVEL and PAN are knobs like these** on
FX's MIX lines (the track's, and the master's last in the list): a tap of A
on either opens its lane. (On SONG a tap of A on a head changes the
instrument, and Y with A held there does nothing.)

A track's knob (a macro, its effects, its sends, its LEVEL and PAN) shows
**the cell** you are working on: the cell's bars, and its FILL last. The
master's, ECHO's and SPACE's knobs and the master's LEVEL and PAN show **the
scene**: the top line says SCENE and its number, and the bars are the
scene's (its longest cell). The song can play meanwhile: a purple mark runs along the
step playing, and what you change is heard next time round.

Each step is a bar: purple where a value is written, and a dim line at the
knob's own value where nothing is (the step **rests at the knob**). Over
the steps, every bar of the cell is drawn small, the one you are on
outlined. The top line says the knob's name and which bar; the next the
step under the cursor, its value (or REST) and, at the right, the knob's
own value.

| In the lane | Does |
| --- | --- |
| **Left / right** | The step before / after, over the bar lines; the cell's ends stop |
| **Up / down** | The step's value, a twentieth a push (LEVEL: a dB; a choice, such as a delay's TIME: the next choice). On an empty step the first push starts from the knob's value |
| **Stick** | Across: the cursor, fast. Up / down: turns the step smoothly |
| **Hold A + stick** | **Draws**: across, every step the cursor passes gets the value; push on the slant and it draws a ramp (up and across: rising) |
| **Hold A + left / right** | Carries the step's value onto the next step, one at a time |
| **B** | Empties the step: back to the knob |
| **Hold B** | Deletes the whole lane in this cell (half a second; a red bar fills; SEL + B brings it back) |
| **B with A held** | Puts the lane back as it was when A went down |
| **L1 / R1** | The bar before / after (a cell's FILL is the last; on a scene's lane, the scene's bars) |
| **Y** | The dice: a new value on every step of the bar shown |
| **X** | Hear the track, as long as it is held (from MASTER's head: nothing) |
| **A** (a tap) | Back to the knob |

What the lane writes is ordinary automation, the same as WRITE and LOCK
write: it glides into each step and is undone, copied and saved the same
way. **Each gesture is one step of undo**: a whole stroke with A held
(however long you rest in it), a hold of B, a roll of the dice. Looking
writes nothing. Steps past the scene's meter (a bar of 12 in 3/4) are drawn
dark: they are kept, never heard.

### Locks: a knob's value, a step at a time

On either grid, press **X on the BARS stop** for LOCK mode (a purple LOCK
chip in the top bar; X on BARS again leaves it). Pick a knob with **Y**, then dial
its value on the cursor's step with **L2 / R2** (a tenth a press, from
where the knob is). **B** takes the step's value away, back to the knob.
**X** rolls the dice for the knob's values across the whole bar. One knob
at a time; a synth's eight macros, an effect's settings, a send, the track's
LEVEL and PAN, and, at the end of the list, the scene's: the master's
settings, its LEVEL and PAN, ECHO's and SPACE's (a lock there is on the
scene's step under the cursor: the scene's bar that the cell's bar stands in). Locks
are automation, so they glide, rest at the knob, record over WRITE, and
are kept and undone the same way — and they play on empty steps too, with
no hit or note needed.

## MOD: a knob that moves by itself

![The MOD tab](manual/mod.png)

A **MOD** turns a knob up and down by itself, in time with the song. It is
one of two kinds:

| Kind | What it does |
| --- | --- |
| **LFO** | A slow wave: SINE, TRIANGLE, RAMP UP, RAMP DOWN, SQUARE, RANDOM (a new value each cycle) or DRIFT (glides between random values). In time with the song, or **FREE**: at a speed of its own in Hz |
| **STEPPER** | A row of up to 16 values, one held for each note length, round and round |

Each track has **two MODs**. Each one is aimed at one knob: a macro (INST),
a setting of one of the track's effects, a send (FX), or the track's LEVEL or
PAN on the mixer (aimed from the MOD tab, or with X held on LEVEL or PAN on
FX's MIX line). On LEVEL a MOD at 100% swings from
silence to twice the mixer's level; on PAN from the middle it reaches either
side. The mixer still shows its own LEVEL and PAN. A setting that is a
choice (a filter's TYPE, a delay's TIME, Phazed's CHORUS and OCTAVE) takes no MOD.

**Hold X on the knob.** While X is held its MOD shows: on INST where LIVE
OUTPUT was, on FX where the heading was (on a MIX line, in its pair's row:
ECHO's in SPACE's and back, LEVEL's in PAN's and back).
Each button's chip in the bottom bar stands under the field it sets.

| With X held on a knob | Does |
| --- | --- |
| **UP** (no MOD yet) | Makes one: LFO, SINE, 1 BAR, +25% |
| Up / down | DEPTH, 1% a push. The stick turns it smoothly. Below 0% it turns the other way |
| Left / right | RATE: 1/2 STEP up to 8 BARS, then **FREE** (an LFO only), a click a push |
| A | SHAPE: the next wave; after DRIFT, a STEPPER (its row rolled); then SINE again |
| L1 / R1 | An LFO's PHASE (0, 1/4, 1/2, 3/4); a FREE LFO's **SPEED** (a click, next rule); a STEPPER's LENGTH (1 to 16) |
| Y | The dice: a STEPPER's row; an LFO's shape, rate and depth (a FREE one's shape, SPEED and depth, 0.1 to 5 Hz: it stays free) |
| **Hold B** | Deletes the MOD (half a second; the strip fills; undo brings it back) |

NOW, at the right, shows what the MOD is adding this moment. With the song
stopped, holding X runs the MOD and holds the note, so you hear it. With the
song playing, X holds the note over the song and the MOD runs as the song runs
it (nothing extra is started). With
both MODs in use on other knobs, the strip says **MODS FULL** and nothing is
made. The knob, or its automation, is the middle the MOD moves around.
WRITE records the knob, never the wobble. Undo (SELECT + B) takes a MOD
back like any other change. A song saves its MODs.

While a MOD runs (the song playing, or X held with it stopped), the knob's own
bar on INST or FX has a **thin brass mark** where the knob is this moment:
the bar shows where the knob rests, the mark where the MOD has it. On FX the
effect's picture above the dials is drawn where the MOD has it too: an LFO on
a CHORUS's RATE speeds and slows its wave.

**A MOD's DEPTH can change from scene to scene.** Turn DEPTH (on the knob or
on the MOD tab) with WRITE on while the song plays, and it is written into the
pattern, as a knob's turn is. A scene with nothing written uses the MOD's own
DEPTH, so a MOD set to 0% can wobble in one scene only. On the MOD tab a
written DEPTH has the purple line, and while the song plays DEPTH reads what
the pattern says. B on DEPTH puts it back to +25% and empties what was written
in that scene.

**FREE: an LFO that ignores the tempo.** RATE's last choice, after 8 BARS, is
FREE. A free LFO goes at its own **SPEED**, in Hz (cycles a second), from
0.02 Hz (50 seconds a cycle) to 20 Hz. Its PHASE row becomes SPEED, and RATE
reads FREE.

| SPEED | How |
| --- | --- |
| The D-pad (L1 / R1 on the knob, A + up / down on the MOD tab) | A click along 0.02, 0.025, 0.03, 0.04, 0.05, 0.06, 0.08, 0.1 ... 1, 1.2, 1.5, 2, 2.5, 3, 4, 5, 6, 8, 10, 12, 15, 20 Hz (about a third of an octave a click). Between two, it goes to the next |
| The stick, A held, on the MOD tab | Smoothly, any speed between (it reads two figures: 1.3 HZ) |
| B on the MOD tab | 1 Hz |

- It counts **seconds since Play** (or since X went down, stopped), so a tempo
  change does not move it, and Play from the top is the same wobble again.
- A STEPPER has no FREE: its RATE stops at 8 BARS, and an LFO made a STEPPER
  while FREE goes to 1 BAR. Its SPEED is kept for when it is an LFO again.
- **How fast it really moves a knob.** A MOD is worked out 750 times a second
  for an effect's setting, a send, LEVEL and PAN, but only **94 times a second
  for a macro**. So at 20 Hz a macro gets under five values a cycle: a fast
  free LFO on a macro is a coarse staircase, not a wave. On an effect's setting
  or a send it is 37 values a cycle. Ten effects also smooth what a MOD gives
  them over 20 to 30 ms (CHORUS, COMP, DUCK, HALL, PING, PLATE, ROOM, SATURATE,
  SPRING, TAPE): of a SINE's swing they keep about 72 to 84% at 5 Hz, 46 to
  61% at 10 Hz and 25 to 36% at 20 Hz (measured on the rule, not heard).

### The MOD tab

The tab after FX shows both MODs of the track: a list at the left (MOD 1, its
STEPS, MOD 2, its STEPS), the line picked large at the right, as on FX. A
MOD's line has a small picture of its shape; while the song plays (or X is
held) a dot on it shows where the wave is now, and a STEPPER's row lights
the step playing.

| On the MOD tab | Does |
| --- | --- |
| Up / down, right, left | Move: right goes into the line's settings, left back to the list |
| **Hold A** on TARGET (or on a MOD's line) | The list of targets: MACROS, FX 1 to 3, SENDS, MIXER (LEVEL, PAN), only what a MOD can move. Up / down a line, left / right along it, **let go** to aim it there (a MOD that was off starts as LFO, SINE, 1 BAR, +25%). B with A held: as it was |
| **Hold A** + up / down on a setting | Turns it: DEPTH 1% a push, a step or SLEW or CHANCE 5%; SHAPE, RATE, PHASE and LENGTH a click; a FREE LFO's SPEED a click of its list. The stick turns the amounts (and SPEED) smoothly |
| **Hold A** + left / right on the row | The step before / after, still holding A: a whole row in one grip |
| B | A setting back to its usual (DEPTH +25%, SHAPE SINE, RATE 1 BAR, SPEED 1 Hz, a step 0...) |
| **Hold B** on a MOD's line | Deletes the MOD (half a second; undo brings it back) |
| Y | The dice: on a MOD's line as on the knob; on STEPS, the row |
| X | Hear the track. Held on a MOD's line with the song stopped, that MOD runs |
| L1 / R1 | The track before / after. **With A held on a setting, A stays held** where the new track's MOD on that line is the same kind (an LFO and an LFO, a STEPPER and a STEPPER; on the fifth setting, PHASE and PHASE or SPEED and SPEED): one DEPTH turned across the tracks in one grip. Anything else lets A go |

A MOD's settings: TARGET, SHAPE (SINE ... DRIFT, then STEPPER), DEPTH, RATE,
and PHASE (an LFO), SPEED (an LFO at RATE FREE) or LENGTH (a STEPPER). Its STEPS: the row of 16 (steps past
LENGTH are faint), then LENGTH, **SLEW** (how much of a step it takes to glide
to the next value) and **CHANCE** (how often a step plays a fresh random value
instead of the one written). An LFO keeps a row too, for when it becomes a
STEPPER.

## FM-6

**Six-operator FM, after a classic 80s synth.** FM is sine waves
("operators") bending each other's pitch very fast. An operator that is heard
is a carrier; one that only bends another is a modulator. Which bends which is
the ALGORITHM, one of 32 wirings. Each operator has its own envelope, tuning
and level.

- **256 presets in eight folders: all eight factory banks** of the synth it is
  modeled after, each in its order, names as the cartridges write them with
  their gaps closed up. ROM 1A (the first cartridge, BRASS 1 ... TAKE OFF),
  1B, 2B, 3B and 4B come first; **ROM 2A, 3A and 4A** (2026-12-02: woodwinds,
  more strings and brass, bells, gongs, percussion) come after the added
  folders below, just before USER, so no song's preset moved. A new FM-6 track
  starts on the first. Some names are in two banks, and fourteen voices are
  copies of one before them (kept so each bank is whole: `tools/fm6/README.md`).
  ROM 3A's LASERSWEEP rings about a minute after its keys go up, as the
  cartridge has it.
- **89 more in fourteen folders of their own, each a whole track sound** (the
  synth with its effects, sends and MODs, picked as one): **KEYS** (7: electric
  pianos, a clav through a wah, a worn celeste, vibes), **BASS** (6), **BELLS &
  METAL** (6), **PADS** (6), **LEADS** (6), **PLUCKS** (6), **FX & ATMOS** (6) and
  **MOVING** (6: a MOD is most of the sound); then 24 more, factory voices
  given a room: **ORGANS**, **BRASS**, **DRONES** and **ARPS** (6 each), then **E.PIANOS** (8: tine
  pianos through chorus, phaser, wah, tape) and **MALLETS** (8: marimba, vibes, steel pan,
  celeste, tubular bells). Some are factory voices dressed up,
  some are new voices. Nobody has heard them yet: their levels, peaks and tails
  are measured, and each MOD is checked to change the sound. The ten to try first:

  | Preset | What it is |
  | --- | --- |
  | KEYS / Suitcase | the tine piano in its amp, panning side to side |
  | KEYS / Glass Tines | a new piano: two bodies drifting in and out of tune, a glass layer |
  | BASS / Growl | a rough saw through a low-pass that wobbles |
  | BASS / Acid FM | an acid line: its accents and lengths step on two different counts |
  | BELLS & METAL / Shimmer Bells | tubular bells into a SHIMMER that swells |
  | BELLS & METAL / Chime Cluster | five out-of-tune chimes beating, each again backwards |
  | PADS / Glass Pad | slow glass, its brightness and place drifting |
  | LEADS / Talk Box | a lead that says a different vowel every eighth |
  | FX & ATMOS / Wind Organ | a pipe with wind in it, sung through a vowel, in gusts |
  | MOVING / Feedback Tide | three saws, one torn by FEEDBACK and smoothed again |

  Every one, with what makes it and its figures: `docs/plans/fm6-plan.md`, section 11.
- **Every one of the original's 145 voice settings is there**, by its own
  number, so a sound from any bank of the original goes in setting for
  setting. Not played: pitch bend, the mod wheel, breath and foot.
- **Sixteen voices.** A voice costs only while it sounds.
- **Built on msfa**, the FM core of Google's music-synthesizer-for-android
  (Apache 2.0; its licence ships with the program). The plan, the choices and
  what each preset measures: `docs/plans/fm6-plan.md`.

The macros. Each at +0 is the patch as it is; a preset puts all eight back.

| Macro | Down | Up |
| --- | --- | --- |
| BRIGHT | The modulators quieter, to none: plain sines | Up to 12 dB more: harsher |
| FEEDBACK | The patch's feedback, to none | Up to 7, smoothly |
| ATTACK | Every operator's first rate faster | Slower |
| DECAY | The middle of the envelopes shorter | Longer |
| RELEASE | Shorter after the key is let go | Longer |
| DETUNE | The patch's own detune taken out: all in tune | The operators spread apart, up to 20 cents |
| LFO | The LFO's depths to none | To full (where the patch lets the LFO in) |
| PITCH ENV | The pitch envelope's depth to none | To twice |

FEEDBACK up does nothing on a patch already at 7 (18 of the 32), and LFO up
does nothing where the patch has no LFO sensitivity.

ADVANCED is eight pages. L1 and R1 turn them.

| Page | Holds |
| --- | --- |
| VOICE AND LFO | ALGORITHM (1 to 32), FEEDBACK, TRANSPOSE (in semitones), KEY SYNC; LFO WAVE, SPEED, DELAY, SYNC; PITCH DEPTH, LEVEL DEPTH (the LFO's), PITCH SENS; and a picture of the ALGORITHM |
| OPERATOR 1 to 6 | One page each, all of it: **ON**, OUTPUT LEVEL, COARSE, FINE; MODE, DETUNE, VELOCITY, LEVEL SENS (how much the LFO moves its level); RATE 1 to 4 over LEVEL 1 to 4 (its envelope: each rate is how fast it goes to the level under it); RATE SCALING, BREAK POINT, LEFT and RIGHT DEPTH, LEFT and RIGHT CURVE (how its level follows the keys) |
| PITCH ENVELOPE | RATE 1 to 4 over LEVEL 1 to 4 (50 is the key's own pitch) |

- **The ALGORITHM is drawn** in the last box of VOICE AND LFO, and turns
  with it: six numbered boxes, the operators. The ones heard (carriers) sit on
  the bottom row over a line, the output; each one that bends another stands
  over it, joined by a line. The brass loop is the FEEDBACK. An operator
  turned off is faded. ALGORITHM 5, for example, is three pairs side by side
  (2 over 1, 4 over 3, 6 over 5); ALGORITHM 32 is six carriers in a row, an
  organ of sines.
- **ALGORITHMS 4 and 6 draw a loop through two or three operators** (from 4,
  or 5, back into 6), as the original wires them, and FEEDBACK feeds that
  loop: the last operator's sound goes back into 6, as on the original.
- **ON turns an operator off** without touching its settings: the quick way
  to hear what each one adds.
- **COARSE and FINE read as what they make.** With MODE at RATIO, COARSE is
  the ratio to the key (0.50, 1.00, 2.00 ...) and FINE the whole ratio with
  it (1.41). With MODE at FIXED the operator plays one pitch whatever the key:
  COARSE reads 1, 10, 100 or 1000 HZ and FINE the pitch (324 HZ).
- **BREAK POINT reads as a key** (C3 is where the original's middle is),
  DETUNE -7 to +7, the curves -LIN, -EXP, +EXP, +LIN.
- A setting is heard from the next key played; the LFO's SPEED, DELAY and
  WAVE and the macros at once.
- The operator pages have six rows, so they stand a little closer than other
  pages. At XL their boxes are drawn at LARGE: XL's value would stand on its
  bar.

**Not heard on the handheld yet**, and not run there: the tests and the stills
have seen it. Its estimated cost there is about 6 to 10% of one core for eight
notes (QMOD's was 57%).

## PHYSIC

**Plucked and struck sounds that ring by themselves**: strings, marimba,
vibes, glockenspiel, kalimba, bells, glass, drums, wood. It copies how real
things ring, not how oscillators sound. A note is a **strike**: a mallet or a
pluck on an object (the MODEL), which then rings and dies away. There is no
volume envelope: DECAY is how long the object rings, and letting go of the key
damps it (RELEASE; at RING letting go does nothing, as a marimba has no damper).

- **32 presets in six folders**: MALLETS (Marimba, Soft Marimba, Xylophone,
  Vibes Still, Glockenspiel, Vibes, Celesta), STRINGS (Steel, Harp, Koto, Pizz,
  Plucked Bass, Nylon, Dulcimer, Twelve, Plucked Bass Box), TINES (Music Box,
  Kalimba), BELLS (Church Bell, Handbell, Tubular Bell, Wine Glass, Crystal),
  WOOD AND SKIN (Woodblock, Temple Blocks, Log Drum, Tom, Hand Drum) and DICE
  (Rain, Wind Chime, Loose Strings, Drunk Marimba). **A new PHYSIC track
  starts on Marimba**, so notes placed at once play a marimba line. After
  them, presets that hold a track sound (effects, sends, MODs: "Presets"
  above), in folders of their own: SHIMMER (Glass Steps, a bell through
  SHIMMER with a STEPPER on POSITION), then **95 more in twelve folders**:
  ATMOS (glass drawn by a breath, a singing bowl, pads that swell and beat),
  METAL (gongs, an anvil, a steel pan, a comb, a ring modulator), GAMELAN
  (bronze in pairs that beat), PREPARED (strings with bolts, paper, clips,
  felt and tacks), PERCUSSION (a brush snare, a hand pan, udu, tabla, a
  rattle), PLUCKS (strings and tines through ensemble, dub, phaser, flanger,
  bloom), TEXTURES (worn, crushed, fuzzed, backwards) and MOVING (a MOD is
  most of the sound: a STEPPER walking where a marimba is struck, wood
  turning to metal while it rings), then BASS and KEYS (eight each: plucked,
  struck and buzzing basses; struck strings, tines and bars played as keys),
  then GUITARS and BOWED (eight each: a string through the GUITAR body and a
  pedal, nylon, steel, twelve-string, a funk wah, a surf spring; strings, a
  bell, vibes and glass drawn by a long breath of noise).
  Ten to try first: Bowed Glass, Singing
  Bowl, Gong Wash, Ombak, Bolt Piano, Hand Pan, Dub Kalimba, Jawari, Timbre
  Walk, Wood To Metal. Nobody has heard them yet; each was measured to play
  at a sane level, not clip, end its tail and move its MODs
  (`docs/plans/physic-plan.md`, section 17).
- **Eight voices.** A voice costs only while it rings. A key struck again
  while it rings is the same voice: on a bar or a bell the new hit adds to the
  ringing (a ratchet is a real roll); a string is damped for 2 ms first, as a
  plectrum meets it.
- **GLIDE on a ringing note bends it** without a new strike (a slide guitar),
  when it is the only note of its moment gliding from that key.
- **Stop lets the notes go** (RELEASE damps, RING rings on), so a bounce keeps
  the last bar's bells ringing. Play and the panic damp everything at once.
- **Y on MAIN rolls a new sound**: a new STRIKE, HARDNESS, POSITION, DECAY,
  MATERIAL and STRETCH on the same MODEL, and now and then PAIR, MOTOR and
  BUZZ (BODY MIX too). Its BODY, levels and dice stay. It is a step of undo.
- The plan, the sources of each figure and what was measured:
  `docs/plans/physic-plan.md`.

The macros. Each at +0 is the patch as it is; a preset puts all eight back.
Below the middle a macro slides its setting down to the least, above it up to
the most.

| Macro | Moves | Heard |
| --- | --- | --- |
| TONE | HARDNESS | At the next strike |
| POSITION | POSITION | At the next strike |
| DECAY | DECAY | At once, on ringing notes too |
| MATERIAL | MATERIAL | At once: wood to metal in one sweep |
| STRETCH | STRETCH | At once: ringing notes retune |
| RELEASE | RELEASE | At the next let go |
| DICE | DICE | At the next strike |
| OCTAVE | DOWN / AS PRESET / UP | At the next note. A choice, so it takes no MOD |

ADVANCED is five pages. L1 and R1 turn them.

| Page | Setting | Reads |
| --- | --- | --- |
| SOUND | MODEL | STRING, MARIMBA, XYLO, VIBES, GLOCK, KALIMBA, BELL, CHIME, GLASS, DRUM, WOOD |
| | STRIKE | PLUCK, MALLET or NOISE (a burst of noise: a breath, a bow on glass, a brush) |
| | HARDNESS | With a MALLET, how long it touches: 8.0 MS (yarn) to 0.30 MS (brass), at full velocity. Plucked, finger (0%) to plectrum (100%). With NOISE, how long the burst lasts: 2.0 S to 2 MS |
| | POSITION | Where along it is struck: 1.0% to 50% (the middle), "1/5" where it is the setting nearest a fifth. It decides which parts of the sound wake: a bar struck in its middle has no second part |
| RING | DECAY | 50 MS to 30 S: the longest it rings |
| | MATERIAL | WOOD to METAL. On METAL every part rings for DECAY; toward WOOD the high parts, and high keys, die sooner |
| | STRETCH | AS MADE at the middle: the object's own partials. Below, toward whole-number partials; above, further apart. On a STRING it is the string's stiffness, B (B 0.0005: a piano's high partials are sharp) |
| | RELEASE | 10 MS to 2.8 S after letting go, then RING |
| PLAY | VELOCITY | How much a note's velocity moves its level and its mallet (OFF: every note full) |
| | OCTAVE, FINE | -2 to +2; -50 to +50 CENTS |
| | WIDTH | Low keys left, high keys right, as a marimba stands |
| | LEVEL | -24 to +6 DB |
| DICE | DICE | How much the four below are used: each note struck a little off where, how hard, how in tune and how long the last was |
| | DICE POSITION, DICE HARDNESS | At 100: up to 25 and 30 points either way |
| | DICE TUNE | Up to 15.0 CENTS either way |
| | DICE DECAY | At 100: the time up to 30% longer or shorter |
| BODY | PAIR | OFF, or 1 to 20 CENTS: each note two of it, that far apart, so they beat (a twelve-string, a piano's or a dulcimer's course, a bell's warble). On a string, a second string; on the rest, the two lowest parts each doubled. 20 cents at middle C beats 3 times a second |
| | MOTOR | OFF, or a tremolo of 0.20 HZ (a slow swell) to 8.0 HZ, as a vibraphone's motor. It starts with each note |
| | BODY | NONE, GUITAR, BOX or TUBES. GUITAR and BOX are what the sound sits on: their low resonances (near 100, 200 and 400 Hz; 180 and 420 Hz) added to every note. TUBES is a marimba's tubes: the note's own part rings louder and three times as long |
| | BODY MIX | How much of the BODY: at 100% a resonance is twice as loud |
| | BUZZ | OFF, or loose parts that rattle while the note is loud (an mbira's bottle caps, a snare's wires): for the top 6 DB to 36 DB of its ring |

- The dice are rolled from where and when a note is struck, so Play twice is
  the same performance, and each time round the loop rolls anew.
- HARDNESS and POSITION act at the next strike, as on a real instrument;
  DECAY, MATERIAL and STRETCH on notes already ringing. PAIR and TUBES are
  how the object is made: they act at the next strike. MOTOR, BUZZ and the
  GUITAR and BOX bodies act at once.
- On the designer page STRETCH reads as on a bar (AS MADE, +20): the string's
  B is the handheld's reading only.

**Nobody has heard it**, on the desk or the handheld: the tests and the stills
have seen it, and every claim about its sound is a measurement. Its cost on
the desk is 0.2 to 0.6% of one core for eight notes, about 0.4 to 0.6% with
every BODY page setting on (0.8% with every note gliding as well); the
handheld is about 13 to 17 times slower (not run there).

## ACID

**A one-voice bass in the style of the classic bass line box**: one
oscillator (SAW or SQUARE), a resonant four-pole filter, a filter decay and an
amp decay, ACCENT and SLIDE. Nothing new to learn on the roll: an accent is a
note at 100%, a slide is a note's GLIDE.

- **ACCENT is a note at 95% or more.** A note is placed at 90%, so it is plain;
  hold A + RIGHT once (90% to 100%) and it is accented: louder, its filter
  decay the shortest (0.2 S), and the cutoff swept up. Accents close together
  climb higher (the SWEEP): four accents a sixteenth apart open the filter
  further each time; a second apart, each is the same. On an ACID track an
  accented note wears a small brass corner at its top right. A keyboard's hard
  hit (121 of 127) accents. At ACCENT 0 an accent is a plain note.
- **SLIDE is a note's GLIDE** (hold X + UP on the note: 1/4, then 1/2 a step,
  and longer). A gliding note slides in pitch from the note before and **does
  not start the envelopes again**: it ties. It ties when the note before is
  still held or ended under a step ago, so a note shorter than its step still
  ties into the slide after it; with an empty step between, the slide starts
  the envelopes again. **A GLIDE to the same key is a tie: one long note.** The
  slide takes the glide's own length (the roll's line), or 60 MS at SLIDE FIXED.
- **One voice**: the newest note wins, and letting it go never goes back to a
  note still held. In a chord the last key to start sounds.
- **88 presets in twelve folders**: CLASSIC (Classic Saw, Classic Square,
  Rubber Saw, Hollow Square, Echo Line, Low Pulse, Echo Square, Bright
  Classic), SQUELCH (resonance up, short decays: Squelch, Rubber Duck, Wet
  Snap, Screamer, and four with a STEPPER walking the cutoff: Step Squelch,
  Gurgle Steps, Chance Squelch, Long Squelch), DEEP (an octave down, little
  envelope: Sub Line, Deep Square, Warm Floor, Dark Round, Low Murmur, Velvet
  Bass), DISTORTED (each with DRIVE, SATURATE or FUZZ in its first slot:
  Driven, Saturated, Fuzz Line, Tube Acid, Burnt Rubber, Dub Smash) and MOVING
  (a MOD plays the knob: Breathing, Wobble Reso, Semitone Steps, Drift), then
  CLEAN (round lines, little resonance), LEADS (an octave up, through an
  echo, a ring, a flanger or a vowel), DUB (into the delays and the rooms) and
  HARD (folded, crushed, clipped, fuzzed), eight each, then MINIMAL (little
  resonance, short notes, a room or a dub echo), RAVE (driven hard: saturated,
  folded, phased, an octave under, a dub siren) and BLEEPS (an octave up, short,
  through PING, PITCH, COMB, RING or STUTTER), eight each. **A
  new ACID track starts on Classic Saw.** Ten to try first: Rubber Saw, Echo
  Line, Squelch, Wet Snap, Step Squelch, Long Squelch, Sub Line, Burnt Rubber,
  Dub Smash, Drift. Each was measured playing a 16-step acid line: a sane
  level, nothing into the synth's clip (placed or accented), tails that end,
  MODs that move and are heard.
- **Y on MAIN does nothing** (no dice for this one).

The macros. Each at +0 is the patch as it is; a preset puts all eight back.
Below the middle a macro slides its setting down to the least, above it up to
the most. None is a choice, so each takes a MOD (hold X on it).

| Macro | Moves |
| --- | --- |
| CUTOFF | CUTOFF |
| RESO | RESONANCE |
| ENV MOD | ENV MOD |
| DECAY | DECAY |
| ACCENT | ACCENT |
| DRIVE | DRIVE |
| SWEEP | SWEEP |
| TUNE | TUNE: a STEPPER on it is a line of semitones up and down |

ADVANCED is two pages. L1 and R1 turn them.

| Page | Setting | Reads |
| --- | --- | --- |
| SOUND | WAVE | SAW or SQUARE |
| | OCTAVE | -2 to +1 |
| | TUNE | -100 to +100 CENTS |
| | LEVEL | -24 to +6 DB |
| | VELOCITY | OFF: every plain note one level, as the original. ON: a plain note's level is its velocity |
| | SLIDE | NOTE (the glide's own length) or 60 MS |
| FILTER | CUTOFF | 50 HZ to 6400 HZ: the pitch the filter sings at, with no envelope |
| | RESONANCE | 0% to 100%. From 95% it sings by itself, at the CUTOFF's pitch |
| | ENV MOD | How far the filter decay opens the cutoff: up to 5 octaves |
| | DECAY | 200 MS to 2.0 S, the filter decay's fall to a tenth. An accent always takes the shortest |
| | ACCENT | OFF, or how much an accent does: up to 8 DB louder and 2.5 octaves of sweep |
| | SWEEP | How far accents close together climb. 0: each accent the same |
| | DRIVE | OFF, or into the filter's soft clip: up to 8 times. Heavy dirt is the FX screen's |
| | AMP DECAY | 200 MS to 6.0 S, the amp's fall to a tenth while the note is held |

- **Writing a line on the handheld**: A places a note (keep A held and press
  RIGHT once for an accent); hold X and press UP twice for a slide of half a
  step. A 16-step line with four accents and four slides was 165 presses, most
  of them walking between keys: the stick is quicker for the big leaps.
- Turning RESONANCE up makes the sound louder: the squelchy presets carry
  their LEVEL down for it.

**Nobody has heard it**, on the desk or the handheld: the tests and the stills
have seen it, and every claim about its sound is a measurement against the
plan's own guesses (no recording of the original was measured). Its cost on the
desk is about 0.13% of one core for a busy line; the handheld is about 13 to
17 times slower (not run there). The plan: `docs/plans/acid-plan.md`.

## CLOUD

**Clouds of grains from your recordings.** A grain is a short piece of a
recording (5 MS to 1 S) with a soft fade in and out. A key held on CLOUD plays
many of them at once, each from a slightly different place, at the key's
pitch: a drum loop becomes a hum, a voice a choir, a chord a pad. With no
recording it plays a built-in TONE (a soft note about middle C), so a new
track makes a sound at once.

- **Pick its recording on SOURCE, the first page**: the first stop is
  RECORDING. A opens the list of recordings (the same list as the sampler's:
  folders, a preview as you go, X to hear); **hold A + UP / DOWN** steps to the
  next one, heard at once (B with A still held: the one you started on). R1 turns the page, here as on every page.
  ADVANCED opens on POSITION the first time, and a page turn never lands on RECORDING. **L3 (the stick pressed in)
  records** a new one from any page and box, and stops it again (not while X holds a macro's MOD). **Y on SOURCE is CATCH**: the last bars the
  song played become this track's recording, as the kit's Catch (hold Y + a direction picks the bars and what;
  SELECT + B puts back the one it had). B in the list leaves the
  recording as it was. "THE BUILT-IN TONE" at the top of the list is none.
- **MAIN shows the recording**, between PRESET and the macros: its outline,
  the part the grains come from lit (POSITION give or take SPRAY), POSITION a
  brass line, and a teal tick at the top and bottom for each grain sounding.
  The recording has no ends: a grain that runs past one comes in from the
  other, and the lit part goes round too.
- **Six keys sound at once.** A seventh lets go of the oldest key already let
  go, else the oldest. The same key struck again keeps its grains going.
  At most 24 grains sound in the track at once (12 a key); past that the cloud
  thins, it never clicks. STOP lets keys ring out under their RELEASE; PLAY
  and the panic fade them in 5 MS.
- **Every grain's place, pitch, side and direction is a roll by where and
  when** (the key's start and the grain's count), not dice thrown as it plays:
  Play from the top is the same cloud again. A bounce is a TAKE of its own (see Bouncing).
- **Y on MAIN rolls a new cloud**: SPRAY, SIZE, DENSITY, SCATTER, SHAPE, PITCH
  SPRAY, PITCH STEPS, REVERSE and STEREO. It never changes the recording,
  POSITION, SCAN, PITCH, TUNE, the envelope or the levels. One step of undo.
- **80 presets in twelve folders**: STILL (one place, held: Soft Cloud, Glass
  Hold, Breath Pad, Frozen Shimmer, Still Water, Halo), DRIFT (the place moves:
  Slow Tide, Backwards River, Wander, Tape Scrub, Drifting Choir, Pendulum),
  DUST (short grains, sparse: Dust, Crackle, Rain on Glass, Embers, Static
  Specks, Step Dust) and CHOIR (pitched on octaves and fifths: Fifths Choir,
  Octave Ghosts, Cathedral, Low Choir, Bloom Choir, Choir Sweep), then PADS,
  DRONES, PLUCKS and RHYTHM (in time with the song: a STEPPER or an effect
  plays it), six each, then TEXTURES (beds that keep changing), GLITCH (cut up,
  backwards, crushed, by chance), AIR (breath, wind and vowels) and KEYS (tuned
  grains played as an instrument), eight each. **A new
  CLOUD track starts on Soft Cloud, on the TONE.** A preset picked keeps the track's recording; **a preset of
  your own saved on CLOUD keeps its recording's name**, and picked again puts
  that recording back (by its name, else the one recording of the same name in
  another folder, else it says RECORDING NOT FOUND and keeps the track's).

The macros. Each at +0 is the patch as it is; a preset puts all eight back.
Below the middle a macro slides its setting down to the least, above it up to
the most. None is a choice, so each takes a MOD (hold X on it).

| Macro | Moves |
| --- | --- |
| POSITION | where in the recording the grains come from |
| SPRAY | how far each grain's place is scattered about it |
| SIZE | each grain's length |
| DENSITY | grains a second |
| SCAN | the place moving on by itself, forwards or back |
| PITCH | PITCH SPRAY |
| SHAPE | each grain's fade: PLUCK, SMOOTH, SWELL |
| REVERSE | the share of grains played backwards |

ADVANCED is three pages. L1 and R1 turn them.

| Page | Setting | Reads |
| --- | --- | --- |
| SOURCE | RECORDING | its name, TONE, or NOT FOUND (the TONE plays) |
| | POSITION | 0% to 100% of the way into the recording |
| | SPRAY | OFF to +-50%: how far a grain's place is rolled, as a share of the recording |
| | SCAN | -2.00X to +2.00X: the place moves on at that speed (+1.00X is the speed it was made); FREEZE in the middle |
| | PITCH | semitones up or down, **up is higher**; 0 plays the recording at its own pitch at middle C (it was ROOT, a key, which ran the other way) |
| | TUNE | -100 to +100 CENTS |
| GRAINS | SIZE | 5.0 MS to 1.00 S |
| | DENSITY | 1.00 HZ to 200 HZ, grains a second for each key |
| | SCATTER | 0%: grains evenly spaced; 100%: at random times (the same number a second) |
| | SHAPE | PLUCK (a fast rise), SMOOTH, SWELL (a slow rise) |
| | REVERSE | OFF, or the chance a grain plays backwards |
| | STEREO | how far each grain is placed left or right |
| PLAY | PITCH SPRAY | OFF to +-1200 CENTS: how far each grain's pitch is rolled |
| | PITCH STEPS | FREE, OCTAVES or FIFTHS: the rolled pitch held to that grid |
| | ATTACK | 1.0 MS to 8.0 S |
| | RELEASE | 2.0 MS to 20.0 S, after the key is let go |
| | LEVEL | -40.0 DB to 0.00 DB, OFF at 0 |
| | VELOCITY | OFF: every key one level; 100%: a key's level is its velocity |

- The cloud keeps about one level at any DENSITY and SIZE (more grains, each
  quieter).
- Every click of the D-pad reads another way: the readings carry as many
  figures as it takes (SPRAY 1 reads +-0.005%).

**Nobody has heard it**, on the desk or the handheld: the tests and the stills
have seen it, and every figure is the plan's own choice. Its cost on the desk:
one key about 0.05% of one core, the 24 grains all sounding about 0.55%; the
handheld is about 13 to 17 times slower (not run there). The plan:
`docs/plans/granular-plan.md`.

## MORPH

**Wavetables, swept from wave to wave.** A table is 32 single waves (FRAMES)
in a row: a sine growing into a saw, a pulse narrowing, a vowel changing.
POSITION picks where in the row a key reads, and between two frames it hears
both, crossfaded. Turn POSITION, or let the MOD ENV or a MOD move it, and the
sound walks through the table while the note plays.

- **Two oscillators, A and B**, each on its own table and POSITION; MIX
  crossfades them. B can be tuned against A (B SEMI, B FINE) or be OFF. A
  SUB, a sine an octave under A, sits under both.
- **16 built-in tables**: ANALOG, PULSE, SYNC, VOWEL, ORGAN, HARMONIC, FOLD,
  BEND, FM, RATIO, DRIVE, STEPS, GRIT, COMB, BELL, GLASS. They are made when
  the program starts (about a fifth of a second on a desk).
- **OWN: a table from your own recording.** TABLE A and TABLE B have one more
  choice after the 16, OWN. Its table is made from the track's recording,
  picked on the last page, SOURCE (below): the part of it from START to END is
  cut into **64 equal slices, and each slice is played as one wave**. No pitch
  is guessed, so a voice becomes a buzzing, talking tone and a drum loop a
  gritty one; turn POSITION (or let the MOD ENV or a MOD move it) and the sound
  walks through the recording. A and B on OWN both read the one table.
- **MAIN shows the waves**, between PRESET and the macros: A's wave in teal,
  B's in purple behind it, and under them a strip of the 32 frames (OWN's 64)
  with POSITION A in brass. While a key sounds, the wave is the one the newest
  key reads, so you see the MOD ENV or a MOD moving it. On OWN the names over
  it say the recording ("OWN: BREAK"), or why ANALOG plays in OWN's place:
  NO RECORDING, FILE NOT FOUND, NO MEMORY, or MAKING THE TABLE for the moment
  it is being made.
- **UNISON** stacks up to four copies of each oscillator, spread by DETUNE and
  WIDTH. Six keys sound at once, fewer with UNISON up: the box says how many
  ("2, 6 KEYS"; "4, 3 KEYS" with B on).
- **A filter** (OFF, LOW 12, LOW 24, BAND, HIGH) with CUTOFF, RESONANCE and
  KEY TRACK, an AMP envelope, and a MOD ENV that moves POSITION (both tables)
  and CUTOFF.
- **Y on MAIN rolls a new sound**: both tables and POSITIONs, MIX, B's tuning,
  SUB, UNISON, DETUNE, WIDTH, the filter, the MOD ENV and its two amounts.
  OCTAVE, TUNE, the AMP envelope, KEY TRACK, VELOCITY and LEVEL stay, and so do
  an oscillator on OWN and START and END. One step of undo.
- **88 presets in fifteen folders**: BASIC (one table each, played plainly: Analog
  Sweep, Pulse Width, Sync Rise, Vowel Talk, Organ Stops, Harmonic Walk, Fold
  Grow, FM Bell), PADS, LEADS, BASS and MOVING (a MOD on POSITION in each: a
  table played as a sequence of waves, a free LFO, a step with chance), then
  KEYS, PLUCKS (six each), BELLS, ARPS, DRONES and FX (five each), then
  STRINGS, BRASS, ORGANS and DIGITAL (FM, RATIO, STEPS, GRIT, BELL and GLASS
  tables), six each. **A new MORPH track starts on Analog Sweep.**
- **On the WiFi page** the TABLES section draws A's and B's: every frame of the
  table stacked, the one POSITION reads bright. Click or drag to move POSITION.
  OWN is not drawn there (the page says it is on OWN), and the recording is
  picked on the handheld.

The macros. Each at +0 is the patch as it is; a preset puts all eight back.
None is a choice, so each takes a MOD (hold X on it).

| Macro | Moves |
| --- | --- |
| POSITION | A's and B's POSITION together |
| MIX | A against B |
| CUTOFF | the filter's cutoff |
| RESO | its resonance |
| ENV POS | how far the MOD ENV moves POSITION |
| ENV CUT | how far the MOD ENV moves CUTOFF |
| DETUNE | the unison's spread |
| RELEASE | the AMP envelope's release |

ADVANCED is six pages. L1 and R1 turn them, and go round: SOURCE, the last,
is one L1 from OSC.

| Page | Setting | Reads |
| --- | --- | --- |
| OSC | TABLE A | the table's name |
| | POSITION A | FRAME 1.00 to FRAME 32.00 |
| | TABLE B | OFF, or the table's name |
| | POSITION B | FRAME 1.00 to FRAME 32.00 |
| | MIX | A ONLY, A 50 / B 50, B ONLY |
| | B SEMI | -24 to +24 ST |
| | B FINE | -50 to +50 CENTS |
| | SUB | OFF, or its level in DB |
| VOICE | OCTAVE | -2 to +2 |
| | TUNE | -100 to +100 CENTS |
| | UNISON | 1 to 4, and the keys that leaves |
| | DETUNE | OFF to +-50.0 CENTS (the outer copies) |
| | WIDTH | 0% (all in the middle) to 100% (spread to both sides) |
| | VELOCITY | OFF: every key one level; 100%: a key's level is its velocity |
| | LEVEL | -24 to +6 DB |
| FILTER | FILTER | OFF, LOW 12, LOW 24, BAND, HIGH |
| | CUTOFF | 20 HZ to 20.0 KHZ |
| | RESONANCE | 0% to 100% |
| | KEY TRACK | 0%: the cutoff stays put; 100%: it follows the key an octave an octave |
| AMP | ATTACK, DECAY, SUSTAIN, RELEASE | the envelope below |
| ENV | ATTACK, DECAY, SUSTAIN, RELEASE | the MOD ENV, the same scale |
| | > POSITION | OFF, or +- up to 31 FRAMES at the envelope's top (63 on OWN) |
| | > CUTOFF | OFF, or +- up to 6 OCT at the envelope's top |
| SOURCE | RECORDING | the track's recording, or NONE |
| | START | 0.0% to 100.0% of the recording: where OWN's 64 slices begin |
| | END | where they end (100.0% the recording's end) |

**Your own sound on SOURCE** (as CLOUD's RECORDING, the same keys):

| On RECORDING | Does |
| --- | --- |
| A (a tap) | the list of recordings (MORPH: PICK ITS RECORDING); each one you land on is heard at middle C |
| Hold A + UP / DOWN | the next or the one before, heard at once when stopped |
| B with A held | puts back the recording it had when A went down |
| L3 (the stick pressed in) | RECORD from the input (again to stop), from any page |
| Y | CATCH: the last bar the song played (hold Y + LEFT / RIGHT for 1, 2 or 4 bars, + UP / DOWN for the mix or one track) |

Picking a recording puts TABLE A on OWN when neither A nor B is on it, so you
hear your sound at once (one step of undo with the pick). The table is made in
the background in about a twentieth of a second on a desk (a guess of half a
second on the handheld); until it is ready the track plays what it had.
Turning START or END makes it again. A slice shorter than 32 samples is
widened to that, so START and END together still give 64 slices. A START past
END takes the part between them all the same.

- **Each slice is one wave**: its first 512 harmonics are kept, its join (where
  the wave's end meets its start) is faded so it does not click, and every
  slice takes the first slice's phases, so two slices never cancel each other
  when POSITION is between them (their shapes change, their sound does not).
- **Each slice is made as loud as it can go, but lifted no more than 24 dB
  past the loudest one**: the tail of a hit is a wave to play; near silence
  stays near silent (its hiss is not made loud).
- **The song keeps the recording's name**, START and END, as CLOUD keeps its
  recording, and the table is made again when the song opens. A recording
  missing from the card: OWN plays ANALOG and MAIN says FILE NOT FOUND.
- **It takes memory**: the recording as read and about 5 MB for the table. A
  pick that would not fit is refused (`NO MEMORY: NEEDS 6 MB`); a table that
  would not fit is not made and OWN plays ANALOG until START, END or the
  recording changes.

**Nobody has heard it**, on the desk or the handheld: the tests and the stills
have seen it. The handheld makes the same tables and the same sound to the
bit (tested under an emulator with its build, not on the device; OWN's tables
have not been tried there). Its cost on the desk: six keys about 0.5% of one
core, every stream sounding about 0.7%, the same on OWN; the handheld is about
13 to 17 times slower (not run there). The plan: `docs/plans/wavetable-plan.md`.

## WEAVE

**24 sound models, each played by three knobs.** Pick a MODEL (a pair of
classic waves, FM, chords, a voice, a string, a kick...) and turn HARMONICS,
TIMBRE and MORPH: what each knob does changes with the model (the table
below). It is a macro oscillator's models, from an open-source module (MIT;
its licence is in the program's licences folder), played from the keys.

- **A note is struck, held or droned** (AMP on page AMP):
  - **PING**: each note strikes a low-pass gate (a filter and a level that
    close together, as a plucked or struck sound fades). DECAY sets how long
    it rings, COLOUR how much it darkens as it fades (0%: a filter closing;
    100%: just the level).
  - **GATE**: the gate stays open as long as the key is held, ATTACK to open,
    RELEASE to close.
  - **DRONE**: no gate: each model's own held sound (a bowed string, a held
    vowel, a drum's ringing tone), ATTACK and RELEASE as a plain level.
  - STRING, MODAL, KICK, SNARE, HI-HAT and the 6-OPs shape their own sound and
    skip the gate: they ring as long as MORPH (or the 6-OP patch) says, even
    after the key is let go.
- **The ENV page** moves the pitch (FM ENV, up to 4 octaves), TIMBRE and MORPH
  by the strike's decay (DECAY sets how fast), each -100% to +100%. Not on
  DRONE. On CHIPTUNE, TIMBRE ENV away from 0 is the arpeggio's own envelope.
- **HARMONICS reads what it picks** where it picks something: a chord's name
  on CHORDS, ENSEMBLE and CHIPTUNE (OCTAVE, FIFTH, SUS4, MINOR, MINOR 7,
  MINOR 9, MINOR 11, 6/9, MAJOR 9, MAJOR 7, MAJOR), PATCH 1 to 32 on the
  6-OPs (96 FM patches in three banks), and FORMANT, ROBOT or LPC on SPEECH.
- **Each model has a second output, AUX** (the table's last column). The OUT
  page blends it in (AUX: 0% OUT only, 100% AUX only), or WIDTH puts OUT to the
  left and AUX to the right.
- **Six keys** (VOICES: POLY), or one (MONO: every note strikes the one key
  again, so STRING and MODAL ring on under the next note). A model is taken
  when a key is struck: turn MODEL while a key sounds and the next note has
  it.
- **Velocity** is the strike's force on the drums, STRING, MODAL, the 6-OPs
  and SPEECH, and the level on the others. VELOCITY 0% plays every note alike.
- **38 presets** in BASIC, BASS, BELL, CHORDS, DRUMS, FM, KEYS, LEAD, NOISE,
  PAD, PLUCK and VOICE: every model is in at least one. **A new WEAVE track
  starts on As It Comes**: ANALOG, every knob at noon, PING.

| MODEL | What it is | HARMONICS | TIMBRE | MORPH | AUX |
| --- | --- | --- | --- | --- | --- |
| ANALOG | two classic waves | detune between the two | narrow pulse to square to sync | triangle to saw to notched | the two hard-synced |
| WAVESHAPE | a triangle shaped and folded | the shaper's curve | fold amount | the wave's lean | another curve |
| FM | two-operator FM | ratio | index | feedback | a sub |
| FORMANT | two formants from grains | the two formants' ratio | formant pitch | formant width and shape | filtered-wave copies |
| HARMONIC | additive harmonics | how many bumps | the strongest harmonic | the bumps' shape | drawbar organ |
| WAVETABLE | wavetables | the bank | row | column | a 5-bit copy |
| CHORDS | four-note chords | the chord (reads its name) | inversion | the wave | the root alone |
| SPEECH | vowels and consonants | formant, robot or LPC | the throat's size | the vowel or consonant | the throat alone |
| SWARM | eight drifting saws | how far they spread | grain density | grain length | sines for saws |
| NOISE | clocked filtered noise | low-pass to band to high-pass | the clock | resonance | two band-passes |
| PARTICLE | dust through filters | pitch spread | density | the filter | the raw dust |
| STRING | a plucked string | the material | brightness | how long it rings | the pluck |
| MODAL | a struck resonator | the material | brightness | how long it rings | the strike |
| KICK | an analog kick | attack and drive | brightness | decay | a second kick |
| SNARE | an analog snare | tone against noise | the drum's modes | decay | a second snare |
| HI-HAT | an analog hi-hat | metal against noise | high-pass | decay | a second hat |
| FILTERED | classic waves through a filter | resonance and slope | cutoff | wave and sub | the other slope |
| PHASE | phase distortion | the distortion's pitch | how much | pulse width | a free-running copy |
| 6-OP A, B, C | 6-operator FM, three banks | the patch (PATCH 1 to 32) | the modulators' level | the envelopes' time | as OUT |
| TERRAIN | a path over a wave terrain | the terrain (blends one to the next) | the path's size | the path's place | a sine read off it |
| ENSEMBLE | a string machine | the chord (reads its name) | filter and chorus | organ to strings | the other side |
| CHIPTUNE | a chip's pulses and arpeggios | the chord (reads its name) | arpeggio pattern | pulse width | a triangle bass an octave under |

The pages: SOUND (MODEL, OCTAVE, TUNE, HARMONICS, TIMBRE, MORPH), AMP (AMP,
DECAY, COLOUR, ATTACK, RELEASE), ENV (FM ENV, TIMBRE ENV, MORPH ENV), OUT
(AUX, WIDTH, VOICES, LEVEL, VELOCITY).

The macros. Each at +0 is the patch as it is; none is a choice, so each takes
a MOD (hold X on it). Y on MAIN does nothing.

| Macro | Moves |
| --- | --- |
| HARMONICS, TIMBRE, MORPH | the three knobs |
| DECAY | how long PING rings (and the ENV page's envelope) |
| COLOUR | how much PING darkens as it fades |
| TIMBRE ENV | how far the strike moves TIMBRE |
| AUX | OUT against AUX |
| MODEL | the model: it reads the model's name. Below +0 it goes towards ANALOG, above towards CHIPTUNE. A key keeps the model it was struck on, so a STEPPER MOD on MODEL plays each note on another model |

**Left out:** SPEECH's built-in words (their data came from old speaking
toys' chips, which are not the module maker's to give). SPEECH keeps its
vowels and consonants.

**Nobody has heard it**, on the desk or the handheld: the tests and the stills
have seen it. Its cost on the desk: six keys held, FM (the heaviest model)
3.4% of one core, STRING 2.0%, nothing when no key sounds; the handheld is
about 13 to 20 times slower (not run there: SPEED TEST shows it). The plan:
`docs/plans/weave-plan.md`.

## LEGION

**Seven saws a key that drift, pull and tear: a super saw.** The owner's
Shapetaker module Legion, ported (its sums are the module's own).

- **SAWS**: each key plays seven saws, one in the centre and six around it.
  DETUNE spreads the six (it reads half the outer saws' spread, in cents: 28
  as it comes). MIX sets the six against the centre (-27 DB, nearly one saw,
  to +2.5 DB). WIDTH spreads them across left and right. HIGHPASS (the
  module's own, on as it comes) keeps the lows under the note clean.
  OVERSAMPLE: 1X (the module's own, as it comes) or 2X (cleaner highs, twice
  the work).
- **SWARM**: DRIFT lets each saw wander (in cents). COUPLING pulls the saws
  together (above 0) or pushes them apart (below). FEEDBACK feeds the sound
  back into the saws' pitch: grit, then tearing. LOCK holds all seven on one
  pitch, as one saw. START is what a key struck does to the saws: FREE (they
  run on), SCATTER (a key struck again scrambles them), ALIGN (all seven start
  together: a hard edge).
- **AMP**: ATTACK, DECAY, SUSTAIN, RELEASE and LEVEL.
- **Six keys** sound at once; a seventh takes the oldest. Velocity sets the
  loudness.
- **10 presets**: As It Comes (the module as it comes; a new track starts
  here), Plain Super Saw, Wide Pad, Bees, Gathering, Pushed Apart, One Saw,
  Growl, Torn Lead, Hard Stab.

The pages: SAWS (OCTAVE, TUNE, DETUNE, MIX, WIDTH, HIGHPASS, OVERSAMPLE),
SWARM (DRIFT, COUPLING, FEEDBACK, LOCK, START), AMP (ATTACK, DECAY, SUSTAIN,
RELEASE, LEVEL).

The macros. Each at +0 is the patch as it is; none is a choice, so each takes
a MOD (hold X on it). Y on MAIN does nothing: the saws' own dice are each
key's.

| Macro | Moves |
| --- | --- |
| DETUNE | how far the six spread |
| MIX | the six against the centre |
| DRIFT | how far each saw wanders |
| COUPLING | together or apart |
| FEEDBACK | the grit and the tearing |
| WIDTH | left and right |
| ATTACK | ATTACK |
| RELEASE | RELEASE |

**Nobody has heard it**, on the desk or the handheld: the tests and the stills
have seen it. Its cost on the desk: six keys held, 1.7% of one core at 1X,
3.3% at 2X; the handheld is about 13 to 20 times slower (not run there: SPEED
TEST shows it). The plan: `docs/plans/shapetaker-ports-plan.md`, "LEGION".

## TORSION (the phone only)

**Two phase-warped waves on a six-stage contour**: the owner's Shapetaker
module Torsion, ported. **Only the iPhone offers it** (in +'s list,
last); the handheld never does, but it plays a song that has one.

Each key plays two waves, LINE A and LINE B. Both start as sines. TORSION
bends each one's phase, which brightens it the way a filter opening would,
into one of five SHAPES: SINE, RESONANT, DOUBLE, SAW PULSE, PULSE.

- **The contour is the key's loudness and its brightness.** There is no other
  envelope. Six stages, each a level; a key goes through them at the RATES,
  waits at SUSTAIN while held, and on let go walks on to END and fades. As a
  new track comes it rises to stage 1, falls through 50% and goes quiet at
  stage 6, even held: set SUSTAIN to an earlier stage for a held note. LOOP
  runs the stages before SUSTAIN round while the key is held. A key struck
  again while it sounds starts its contour over.
- **TIME** speeds or slows every stage at once (0.25X to 4.00X); each stage's
  RATE again (0.12X to 8.00X).
- **LINE B** is RATIO (1:2 to 3:1) and DETUNE (up to 20 cents) from LINE A.
  SYNC restarts one line from the other (A > B, B > A). SUB is a sine an
  octave under, up to 200%.
- **WARP**: SYMMETRY tilts the bend, FEEDBACK feeds the sound back into the
  phase (FB SOURCE: CLASSIC as it comes, or CLEAN). INTERACTION:
  INDEPENDENT, CROSS MOD, B FOLLOWS A or RING MOD. RELATION: which line the
  contour bends (PARALLEL, OPPOSED, A ONLY, B ONLY). KEY FOLLOW bends higher
  keys more; VELOCITY bends harder keys more.
- **VOICE**: CHORUS, VINTAGE (a little drift, hiss and a faint whine, as an
  old synth: on as it comes), PHASE (FREE, the waves run on; RESET, every key
  starts them at zero), OVERSAMPLE (1X, 2X, 4X: 4X as it comes, the cleanest)
  and LEVEL.
- **Eight keys** sound at once. Velocity sets the loudness.
- **26 presets**: As It Comes (the module as it comes; a new track starts
  here), then the owner's 25 from the module in BASS, BELLS, KEYS, LEADS and
  PADS.

The pages: OSC (OCTAVE, TUNE, RATIO, DETUNE, SHAPE A, SHAPE B, SYNC, SUB),
WARP (TORSION, SYMMETRY, FEEDBACK, FB SOURCE, INTERACTION, RELATION, KEY
FOLLOW, VELOCITY), CONTOUR (STAGE 1 to 6, SUSTAIN, END), RATES (TIME, RATE 1
to 6, LOOP), VOICE (CHORUS, VINTAGE, PHASE, OVERSAMPLE, LEVEL).

The macros. Each at +0 is the patch as it is; none is a choice, so each takes
a MOD (hold X on it). Y on MAIN does nothing.

| Macro | Moves |
| --- | --- |
| TORSION | how far both waves are bent |
| FEEDBACK | FEEDBACK |
| TIME | every stage's speed |
| SYMMETRY | SYMMETRY |
| SUB | SUB |
| DETUNE | LINE B's DETUNE |
| RATE 1 | how fast the contour opens |
| STAGE 3 | stage 3's level (where it settles as it comes) |

**How it differs from PHAZED** (also phase distortion): PHAZED is a whole
classic synth, with eight-step envelopes for pitch, brightness and loudness
apart. TORSION is the owner's module: one contour for both brightness and
loudness, five warp shapes, a sub, feedback, ring and cross modulation, and
a chorus.

**Nobody has heard it**, on the desk or the phone: the tests and the stills
have seen it. Its sums are the module's own (measured against it: every
third-octave band within 0.5 dB). Its cost on the desk: eight keys about 8%
of one core at 1X, 23% at 4X. The plan: `docs/plans/shapetaker-ports-plan.md`,
"TORSION".

## The envelope

The sampler has one volume envelope (and any synth added later can use
it), so a setting means the same wherever it is:

| Setting | 0 | 50 | 100 |
| --- | --- | --- | --- |
| ATTACK | 1 ms | 89 ms | 8 s |
| DECAY, RELEASE | 2 ms | 200 ms | 20 s |

The attack is curved like an analog one: most of the rise comes early, so a
short attack is snappy, and it starts from wherever the envelope already is,
so a note played again does not click. Decay and release times are how long
the sound takes to fall by 60 dB. Phazed keeps its own eight-step envelopes,
and JAX-EP its own one (ATTACK, DECAY, SUSTAIN, RELEASE as dials; its times
are guesses, as MAIN says there: SPEEDS GUESSED).

## All four cores

The tracks do not depend on each other until they are mixed, so they are
worked out side by side: the audio thread and two helpers each take the next
track not yet done, and the results are mixed in track order. The busiest
song the SPEED TEST knows (twelve tracks: six of drums, two each of JAX-EP,
FM-6 and PHAZED playing strummed chords and arpeggios, every hit and chord
thrown, three effects on every track, both buses, two on the master) took
about 20% of the time it had on one core of the build machine and about 13%
with two helpers (2026-11-15, with QMOD where FM-6 is now; not yet run on the
handheld). The sound is the
same to the last bit, and a test holds it to that. One core is left for the
screen. Bounces use it too.

No synth has a quality setting, so nothing is turned down when the handheld
is busy: a song that is too much for it stutters, and SPEED TEST on the WiFi
page says how near a song of that size comes.

## A USB keyboard

Plug a MIDI keyboard into the handheld's USB-C socket (through an adapter
if its plug is the big kind). Nothing to set up: Apotheca looks for one a
few times a second, and the RECORD row on the SET page says when it has found one (with RECORD OFF).

- **It plays the track being worked on.** A synth track: the keys. A drum
  track: C2 upward is the eight drums, lane 1 first, round again every eight
  keys. How hard a key is hit is how loud.
- **On the piano roll the cursor goes to the last key played**, so A places
  a note there.
- **RECORD ON** (SET, or **L3**, the stick pressed in, on PADS, the drum grid or the piano roll): while the song plays, what is played is also written
  into the cell that is playing: on the step it was played in, as long as
  it was held (whole steps, to the end of the bar at most).
- **No keyboard? X plays notes in.** On an empty step of the piano roll
  or the drum grid, X is a key: what it plays while the song plays is
  written the same way, under the same RECORD switch. On a note
  or a hit X only listens.

The keys are read on a thread of their own and go straight to the sound, so
a note does not wait for the screen. Not tested on a real keyboard yet: the
tests use made-up ones. The handheld's log (`device-info.log`) lists any
MIDI device it sees.

## PADS: playing on the device

The PADS tab (right of PATTERN: one R2 from the grid) is the controller as an instrument, for
playing right on the device where there is no keyboard. Eight pads: Y X A B
on the top row (on a drum track Y the kick, X the snare, A the closed hat, B the open hat), the D-pad's Left Up Right Down
below: **both go round their diamond the same way**, from the left one to the top, the right and the bottom, so Y
and LEFT play the first pad of their row, X and UP the second. On a drum track each pad has its own mark (a dot, a ring, diamonds, a triangle, a square, bars, a star); on a
synth track each wears an **alchemical symbol** (Sol, Luna, Mercury ... forty of them), the track's own: the same
every time you open the song, never two alike on one page, and in CHORDS each chord keeps its symbol. The marks are
purple on the top row and brass below, so you find a pad by its shape as well as its words. The button that plays
each pad is on it as a chip in the same colour.

**The line under the top bar** says, at the right, **RECORD** (with a red dot) or PLAY ONLY. While the song plays
the dot beats with it, lit on each beat, and **BAR 2/4** beside it says which bar of the cell your pads are
writing into (FILL in a cell's FILL bar). On a synth track the left of the line is the PLAY mode, the key and the
octave; where the two would meet, the bar is left out.

**Hits and keys go on the nearest step, leaning to the one.** One played in the first half of a step is written on
that step; one in its second half, on the next step. **The last step of a bar gives way to the one sooner**: from a
quarter of the way into it, a hit lands on the one of the next bar (up to three quarters of a step early: 94 ms at
120 BPM). The first quarter of that last step still takes a hit aimed at it. It sounds when you play it either way.
**After a COUNT IN the same:** a hit from a quarter of the way into the count's last step, aimed at the one, lands
on the one.

**QUANTIZE (SET) says how exactly.** At 100%, as it starts, a hit or a key is written right on its step. Below
that it keeps part of how early or late it was, as the step's nudge: a hit a third of a step late at 50% sits a
sixth of a step late; at OFF it sits where you played it. It goes on the same step at every setting.

**A take is one step of undo.** Everything written from the moment the song plays with RECORD on until it stops
(or RECORD goes off) comes back with **one SEL + B**, however long you paused between hits. Once the song stops
after a take that wrote something, the line says **SEL+B: UNDO TAKE**. (The same goes for X on the grids and a USB
keyboard: a take is a take, whatever played it.)

**A note is as long as you hold it**, to the nearest step, up to the end of its bar: held across the loop's end, it
runs to the bar's end. While you hold it, the roll already shows it as long as it has sounded. **Keys pressed
together are one chord** (within about 35 ms of each other): they all land on the same step, the one the last of
them lands on, so a chord played a little early for the 1 lands on the 1 whole. Playing a key again on a note of its
own makes a new note there, and the earlier one ends where the new one starts. On CHORDS, changing chord while still
holding the last one writes the new chord whole, notes the two share included.

- **A drum track: the eight lanes, in order.** What is held sounds; with
  recording on (SET: RECORD ON, or **L3** here) and the song playing,
  each hit is written into the cell that is playing, on the step it was
  played in.
- **A synth track plays what its PLAY mode says.** The line under the top
  bar names the mode, the key or the chord pack, and the octave (`CHORDS 1-8 - Smoke - OCT 4`);
  each pad shows what it plays. **Push the stick left / right to change the
  mode (and CHORDS' page), up / down to change the octave**: one step a push, however long you
  hold it, stopping at the ends. Left to right: NOTES, CHORDS 1-8, CHORDS 9-16 (as many pages as the pack
  has), CHORD NOTES.

  | Mode | Each pad plays | In C major, OCT 4, pads 1 to 8 |
  | --- | --- | --- |
  | NOTES | a key of the song's scale (every semitone when SCALE is off) | C4 D4 E4 F4 G4 A4 B4 C5 |
  | CHORDS | **a chord of the song's CHORD PACK** (SET), eight to a page, in the pack's order | the built-in pack: C Dm Em F G Am Bdim Cmaj7, then Dm7 Em7 Fmaj7 G7 Am7 |
  | CHORD NOTES | the notes of the last chord you played in CHORDS, up the pads (lowest first, then round again higher); the pack's first until you have played one | after Am: A4 C5 E5 A5 C6 E6 A6 C7 |

  - **CHORDS plays your pack**: change CHORD PACK on SET and the pads change with it. Each chord is
    voiced as the pack writes it (sevenths, ninths, spread chords), lowest note first. With a SCALE on, the pack
    is moved into the song's KEY just as Y's chord on the piano roll is, so a pad and Y give the same chord; with
    SCALE off the pack stays in its own key. A pack of more than eight chords has more pages; pads past its last
    chord are empty. (CHORDS 7 went on 2026-12-04: the packs write their own sevenths. A song saved in CHORDS 7
    opens in CHORDS.)
  - A chord pad shows its name (`Am`) with its notes small under it, joined by dashes (`A-C-E`; a chord with too
    many to fit says how many, `6 NOTES`); a CHORD NOTES pad says which note of the chord it is (`3RD`, `9TH`).
  - The octave goes as high as every pad still fits on the piano roll. A
    mode that cannot go as high plays at its highest.
  - Each track keeps its own mode, octave, page and last chord, with the song.
    Changing them is not an edit: SEL + B does not undo it.
  - A note is as long as it is held, in whole steps, as a MIDI key's is. **A
    chord pad records its notes as separate notes**, all on the step it was
    played in, as a USB keyboard's chord is. Two pads that share a note
    sound it once, and it lasts until the last of them is let go.
- **L1 / R1** play the track before / after. **START** plays and stops the
  song, as soon as it is pressed. **L3 (press the stick in): RECORD.** From stopped, L3 turns RECORD on and *then*
  starts the song, so COUNT IN (SET) counts you in: one press, and you are recording from the top. **The take ends
  at the stop: RECORD goes back off** (unless it was already on from SET), so the next START only listens, with no
  count. While the song plays, L3 turns RECORD on or off and the song plays on (turned on that way it stays on, as
  SET's). The same L3 records on the drum grid and the piano roll (X on an empty step is the key there). Holding
  one pad does not cut the others.
- A frozen track's pads say UNFREEZE FIRST instead of writing; they still
  sound while stopped, as X does.

## SONG

![The SONG screen](manual/song.png)

The track columns share the width of the screen: with few tracks they are wide.

| On | A | Hold A + stick | B | R1 |
| --- | --- | --- | --- | --- |
| A cell | Opens it on PATTERN | Left / right: how long it is (1, 2, 4 or 8 bars). **Up / down: TRANSPOSE** its notes and chords a semitone (the stick up / down: an octave), every bar of it; the box above the bar says how far (MOVED +3 SEMITONES). A drum cell does not move. If a key would pass C0 or C8 nothing moves (NO ROOM). One step of undo | Empties it (on letting go) | **R1** copies it; **R1** on another cell pastes it there, on its let go, and **the copy is cleared** (its brass mark too), so the next R1 copies the cell it is on. Notes go on notes (any synth or sampler) and drums on drums (NO PASTE: OTHER KIND; the copy is kept for elsewhere). **R1** on the copied cell clears the copy without pasting. Each paste is one step of undo |
| A track's head (up from the top scene, with the D-pad) | **A** (a quick tap) changes its instrument: its notes, name and effects stay, and it starts on the new instrument's first sound. Its old sound and its knob moves go (the list warns UNSAVED PATCHES WILL BE LOST). This cannot be undone. Held, it is the mixer: once its card is up, letting go never changes it, turned or not. While it is held the head fills with the level, as a lane's name does. **R1**, on its let go, types its name. **Hold L1 and press R1** copies the track: a new track right after it with the same instrument, sound, effects, sends, MODs, mixer, name and every scene's patterns (the tracks after it move a place along; twelve is the most). The copy is not soloed. It is not undone by SELECT + B: hold B on the copy deletes it. **Hold B** two seconds deletes the track. Y and X work there as on its cells. | | | |
| A track (any of its cells) | **Y** mutes it and **X** solos it, each a tap, at once, playing or not; again to undo. X does not hear the track here: on its INST page it does. L1 does nothing on a track. A muted track's head shows M, a soloed one S. The song keeps mutes, not solos. SELECT + Y there is NEXT SCENE, not a mute. | | | |
| A track | **Hold B for two seconds: delete the whole track.** (A tap of B only empties the cell: when B is let go, or at once if you move or press another button, not A, in its first half second.) After half a second its head starts to fill red and the bar at the bottom says it cannot be undone; let go before it is full and nothing is deleted, the cell neither. **It is the track B went down on: moving the cursor (D-pad or stick) or pressing any other button calls it off.** The tracks after it move down. This cannot be undone, and the last track cannot be deleted. | | | |
| A repeat count (on the last time round, each cell's FILL plays in the scene's last bar: see "A FILL") | Tap: 1, 2, 4, 8. **R1** copies the whole scene; **R1** on another row pastes it there, on its let go, and **the copy is cleared** (its brass mark too). **R1** on the copied scene clears it without pasting | Up / down: times the scene plays, 1 to 16. Left / right: how many steps the scene's bars have, 16 or fewer (as the D-pad's). One job a push | Back to 1; held half a second, empties the whole scene (one step of undo) | |
| The song's end (the REPEATS box of the first empty row, just past the last scene) | Switches what the song does at its end: LOOP (a loop arrow) or STOP (a square) | | Back to LOOP | |
| + | Pick DRUMS, PHAZED, JAX-EP, SAMPLER, FM-6, PHYSIC, ACID, CLOUD, MORPH, WEAVE or LEGION | | | |
| MASTER (the head at the right-hand end, right of +) | | Its level and pan, as a track's (below) | | |

The song runs to the last scene with anything in it. Then, by its **song end**:

- **LOOP** (the usual): it comes round to the first scene, for good.
- **STOP**: it stops on the step after the last scene's last step: notes let go,
  echoes and tails ring out (a stop by hand instead fades sounding samples
  fast). The next START
  plays from the scene you are on, as always. Catch (Y) after it gives the
  song's last bar.

The song end is kept with the song and undone like any edit. It is for the
song only: a scene played alone (START on PATTERN) goes round as before, and
a bounce plays the song once whatever it says. With all 16 rows holding
scenes there is no empty row, so no place to change it.

### The mixer: a track's LEVEL and PAN

On a track's head, or on MASTER, **hold A**. A card comes up under the head
with the level and the pan, in words and as two bars.

| With A held | Does |
| --- | --- |
| UP / DOWN | LEVEL, one dB a press, from -40 DB to +6 DB. 0 DB is the level a track always had. Held, it runs on. |
| LEFT / RIGHT | PAN, one step a press, from L 50 to R 50. MIDDLE is the usual. |
| The stick | The same, in big moves. |
| B | Back to the usual: 0 DB and MIDDLE. (B on a head without A still only deletes, held.) |
| START | Plays and stops, as always. X, Y and L1 do nothing while A is held, so a track is not muted or soloed by mistake. |
| R1 | **On a synth track: the card turns to its FEEL page, then its DICE page** (below), then back. On a kit or MASTER it does nothing. |

**The FEEL page.** With A held on a synth track's head, **R1** turns the card
to the track's FEEL: HUMAN TIME, HUMAN LEVEL and LENGTHS for every note (see
"FEEL: a track played by a hand" under Note effects). The same card, three
rows: TIME, LEVEL and LENGTHS, each in words and as a bar.

| On the FEEL page, A held | Does |
| --- | --- |
| UP / DOWN | **Which one**: TIME, LEVEL or LENGTHS (it stops at each end). The one picked has a brass edge. |
| LEFT / RIGHT | **That one**: OFF, 10, 25, 50, 75, 100%. One click a push; held, it clicks on. The stick clicks too. |
| Y | **Dice**: a small feel, OFF, 10 or 25% of each. Always something, never what it was. |
| B | **All three back to OFF.** One step of undo. The level and pan stay. |
| R1 | On to the DICE page. |

**The DICE page.** R1 again turns the card to the track's DICE: its notes'
keys rolled (see "DICE: melody dice" under Note effects). The same card, taller:
five rows, SPREAD, BIAS, STEPS, DEJA VU and LENGTH.

| On the DICE page, A held | Does |
| --- | --- |
| UP / DOWN | **Which one** (it stops at each end). The one picked has a brass edge. |
| LEFT / RIGHT | **That one**, a click a push (each stops at its ends); held, it clicks on. The stick clicks too. |
| Y | **A new roll**: another loop of notes, the five as they are. NEW ROLL is said. |
| B | **All five back to usual.** One step of undo. |
| R1 | Back to LEVEL and PAN. |

- **Let go of A and the card goes.** The next hold opens on LEVEL and PAN.
- R1 with A held never names the track (R1 alone on a head still does).

- Pressing A while a track is being deleted (B held, its head filling)
  stops the delete, as any other button does. So does it on a cell.
- **A head not at its usual level or pan has a small brass square** in its
  top left corner, so a changed track can be seen at a glance.
- PAN keeps the loudness even as it moves (equal power): hard to one side,
  that side is 3 dB up and the other silent. In the middle nothing changes.
- MASTER is everything, **before the master's effects** (so a LIMITER last there has the last word: turning
  MASTER up pushes into it, never past it), then the soft limit at the very end, which a LIMITER, or a MASTER
  effect with its CEILING on, last on the master leaves out. Its level and pan work as a track's.
- A change is a step of undo (SEL + B), and the song keeps it. A song from
  before the mixer opens with every track at 0 DB in the middle.
- **Automated with WRITE** (see "Automation"): with WRITE on and the song
  playing, UP / DOWN writes the LEVEL and LEFT / RIGHT the PAN where the song
  is. A track's go into its cell; the MASTER's into the scene that plays. While
  the song plays the card shows where the pattern has them, and LEVEL or PAN
  is purple where it is automated in the cell worked on. **B** with A held puts
  both back and clears their automation in that cell (on MASTER, that scene).
  The head always shows the mixer's own setting.
- With eleven or twelve tracks the columns are a little narrower, since
  MASTER takes one: a drum track's head reads DRUM.
- **LEVEL and PAN are on FX too**, on the track's **MIX** line (under its
  three effects: ECHO, SPACE, LEVEL, PAN) and on the master's MIX line (the
  last line of the list: LEVEL, PAN). They are the same two values: turn one
  here and FX shows it, and the other way round. There they work as a send
  does: UP / DOWN walks to them, **hold A** + UP / DOWN turns them (a dB, a
  step of PAN; UP is to the right), B puts the one under the cursor back (0 DB,
  the MIDDLE) and clears its automation in the cell, **a tap of A opens its
  lane** (every step of it: see "The lane" under Automation), and **hold X**
  is a track's LEVEL or PAN MOD, as on any knob. The master's take no MOD.

## Longer phrases

![Bars on the roll](manual/bars-roll.png)

![The BARS stop on the roll](manual/bars-stop-roll.png)

![The BARS stop on the drums](manual/bars-stop-grid.png)

A **cell** (one track in one scene) can be **1, 2, 4 or 8 bars** long.

- **Hold A on a cell and push the stick left / right** to set its length. A
  tap of A still opens it.
- **A cell made longer is filled with itself.** One bar to two: the second
  bar is the first again, hits, notes, step effects and automation, ready to
  be changed. Two to four: bars 3 and 4 are bars 1 and 2. Only empty bars are
  filled: a bar you wrote and then hid by shortening the cell comes back as
  it was. It is one step of undo.
- **The scene lasts as long as its longest cell.** A shorter cell goes round
  under it: a one-bar drum loop plays four times under a four-bar part.
- A shorter cell is drawn again for each time it goes round, a little dimmer,
  with a thin line where it starts over. An empty cell is drawn blank, but **one longer than a bar says how long** in its middle, dim: 2 BARS, 4 BARS, 8 BARS (the number alone where the column is narrow). One bar, the usual, says nothing.
- **The repeat count is whole passes of the scene.** A four-bar scene at x2
  is eight bars.
- On the PATTERN screen the grid shows one bar. Run the cursor off the end
  of step 16 and you are in the next bar; the top bar says **BAR 2 OF 4**
  (**BAR 2/4** while the song plays, in place of the track's name; it follows
  every change of the count and the bar, on the drum grid and the roll alike).
  **When the count changes, the box behind those words flashes brass** and
  fades within a second, so you see where it changed.
  On the drum grid the lane's name is always one left of step 1.
- **Up from the top is the tempo, and left of it the BARS stop**, as the top
  bar draws them (up from the top lane on the drums, from step 1 of bar 1 on
  the roll; **left** is BARS, **right** the tempo, down back to the grid). On
  BARS hold A with up / down sets the cell's count, and hold A with left /
  right shows the bar before or after. **A tap of Y on the BARS stop rolls
  the dice for the whole bar's step effects at once** (every hit's on the
  drums, every note's and chord's on the roll), one step of undo. The bottom
  bar says so while you are there. Quicker, from anywhere on either grid:
  **hold L1, up / down** turns to the bar before or after, and **hold L1,
  left / right** sets the cell's count.
- On the piano roll **a note may run on over the bar lines**, to the end of
  the cell. In the bars after, it shows faint from the top; it is changed
  in the bar it starts in.
- While it plays, the top bar shows the bar of the scene (2/4) beside the
  progress blocks.

### Copy a bar, paste it on another

On the drum grid (the slice view too) and the piano roll:

| Gesture | Does |
| --- | --- |
| **Hold L1, press R1** | **Copy** the bar on screen: BAR 1 COPIED (on the drums, as it is pressed; on the roll, as R1 is let go unmoved — moved, it carried instead) |
| **Hold L1, press A** | **Paste** it over the bar on screen: PASTED ON BAR 2, and the copy is cleared. With nothing copied it says NOTHING COPIED YET and places nothing |

So steps 1-16 onto 17-32: on bar 1, hold L1 and press R1; run the cursor on
into bar 2; hold L1 and press A.

- **A paste replaces the whole bar.** On the drum grid every lane: each hit
  with its level, nudge, chance, start, step effects and THROW. On the roll
  its notes and chords, with everything they do.
- **It can go anywhere**: another bar of the cell, another cell, another
  scene, another track. The copy is kept, through a new song too, until it
  is pasted, another bar is copied or its track is deleted. A paste that is
  refused, or onto a bar that is already the same, keeps it.
- **A drum bar only goes on a drum track. Notes go on any synth or sampler
  track.** Otherwise it says so and nothing changes.
- **A note that runs over the bar line keeps its length**, but stops at the
  end of the cell it lands in.
- **Automation goes with it only onto the same track.** Another track's lanes
  are other knobs, so there they are left as they were.
- **One step of undo** (SELECT + B). A paste onto a bar that is already the
  same does nothing and is no step.
- While L1 is held the bar at the bottom says what R1 and A do.

### A FILL: one bar for the scene's last time round

![A FILL on the drum grid](manual/fill.png)

A cell can have **one FILL bar**. It plays **instead of** the cell's own bar
in the scene's **last bar**, on the scene's **last time round** (its REPEATS
on SONG). Every other time round the cell plays as it always did. So a drum
fill before the next scene is one scene, not two.

On the drum grid (the slice view too) and the piano roll:

| Gesture | Does |
| --- | --- |
| **Hold L1, press Y** (no FILL yet) | **Makes the FILL** as a copy of the bar on screen, and shows it: FILL MADE. Change it as any bar |
| **Hold L1, press Y** (on the FILL) | Turns it **off** (FILL OFF): it is kept, and plays nothing. Again: **on**, as it was (FILL ON) |
| **Hold L1, press Y** (on another bar) | Goes to the FILL |
| **Hold L1, up / down** | The bars in turn: 1 ... the last bar, then the FILL, then 1 again |
| **Y on the BARS stop** (drums, on the FILL) | Rolls a new fill from the dice: a kick and backbeat, ticking hats, sixteenths across the snares and toms loudest last in a new order every time, every hit with fresh step effects. Again for another; one step of undo. On a plain bar the same tap rolls the bar's step effects instead |

So, from SONG with the cursor on the scene's REPEATS box: RIGHT onto the drum
cell, A to open it, hold L1 and press Y, and draw the fill. Four presses and
the fill itself, with four tracks or twelve.

- **The top bar reads FILL** (1 DRUMS / FILL / SCENE 1), or FILL OFF. While
  the song plays the top bar only has room for the track's name.
- **The FILL is a bar like the others**: the cursor runs into it off the end
  of the last bar (and off the FILL's end back to bar 1); the BARS stop's
  left / right reach it; copy a bar onto it and from it with L1 + R1 and
  L1 + A (FILL COPIED, PASTED ON THE FILL). Its automation is its own.
- **Its step numbers are the scene's last bar's** (a FILL in a scene of two
  bars reads 17 to 32), and a scene cut short shades its steps the same way.
- **A note on the FILL runs at most to the FILL's end.**
- **While you are on the FILL, the view stays there** when the song plays: it
  does not go back to the bar playing (FOLLOW), however long you rest. Move
  off it and the view follows again. When the FILL plays, the view goes to it
  and the playhead runs over it.
- **Each change is one step of undo** (SELECT + B): making it, turning it off
  or on. Going to it is no change.
- **A cell of eight bars has no FILL**: its eighth bar is its own. L1 + Y
  says NO FILL ON 8 BARS. A cell with a FILL made eight bars long: the FILL
  becomes bar 8.
- **A scene played alone (START on PATTERN) counts its times round too**: at
  REPEATS 4 the FILL plays every fourth time. To hear it, wait the four.
  Its REPEATS blocks (the top bar, SONG's box) fill round by round, so you
  see the FILL's round coming.
- Copying a cell or a scene on SONG, NEXT SCENE, undo, the song file, MIDI
  export and a bounce all carry the FILL, but for TRACK TO SAMPLES: a loop is
  the plain cell, so it leaves the FILL out. Emptying a cell or a scene
  empties its FILL too.
- SONG does not mark a cell that has a FILL.

**SELECT** lists the songs: start a new one, or open another.

In the list:

- **UP on the top row goes round to the bottom, and DOWN on the bottom to the
  top**, a press at a time; a held D-pad or the stick stops at the end. The
  revs' list does the same.
- **Y** saves a rev of the open song, wherever the cursor is (X hears, so it
  saves nothing).
- **A on the open song** lists its revs. Its second row, **NEW NAME**, gives
  the song a new two-word name. Press again for another.
- **Hold B on a song for a second** deletes it; the row fills as you hold and
  says CANNOT BE UNDONE (nothing on the handheld brings it back). A
  tap of B only closes the list. A deleted song and its revs are moved to a
  `deleted` folder inside `songs`, not destroyed. One deleted under a name
  that is already there is kept beside it as `NAME 2` (then `NAME 3`).
- **START** plays and stops with the list open, as everywhere: the song, from
  the cursor's scene. So it does with the list of instruments (A on + or
  on a head) open.

**SELECT + D-pad** sets the tempo from any screen: up / down by 1, left /
right by 10.

**SELECT + L1 / R1** is the volume: quieter / louder, from any screen. A bar
shows it for a moment. The handheld's own volume buttons belong to its
firmware and may not reach a running program; if they do arrive as the usual
volume keys, they work too. It starts at 40% on the handheld and is
remembered between starts. Catch takes the sound before the volume, so a
quiet handheld still catches at full level.

The stick's speed, for everything it moves and turns on every screen, is one
setting: STICK SPEED on the SET tab (25% to 150%; 75% until it is changed).
At 50% the stick goes at the held D-pad's own pace, at 75% half as fast again,
at 150% three times. How far it is pushed never changes its speed.

## Files over WiFi

![Files over WiFi, on the SET tab](manual/setup-network.png)

![The address, in the songs dialog](manual/wifi.png)

**L1 in the song list** turns it on. The list then shows an address, like
`192.168.1.23/4821` (`:8080` before the number on the stock firmware). Open it in a browser on any computer or phone on
the same network. Opened without the number (or with a wrong one), the page asks for it.

**What is where.** On a computer the page fits one screen and nothing is below its foot: each list scrolls in its
own panel.

| Where | What |
| --- | --- |
| Top bar | The version and the room left on the card; **SOUND DESIGNER**, **SPEED TEST**, **UPDATE APOTHECA** |
| Left, the big panel | **RECORDINGS**: the folders down its left side, the folder picked on the right, FIND at the top |
| Right, top | **SEND TO THE HANDHELD**: CHOOSE FILES, CHOOSE A FOLDER, RECORDINGS GO IN |
| Right, under it | **BACK UP**: one file of everything that is yours on the card; **RESTORE** puts one back |
| Right, middle | **SENT AND DONE**: each file sent, moved or deleted, with its bar and result (only while there is something). While files send, the list moves with them: once every row in view is green it jumps on, the one sending now at the top. Scroll away to look and it stays where you put it until the next send |
| Right, bottom | **SONGS**, **BOUNCES** and **CHORD PACKS**, as three tabs |

On a phone it is one column: SEND first, then BACK UP, then the recordings (the folders a row to swipe along), then the tabs.

- **Send files**: CHOOSE FILES, or drop them on the page: recordings
  (`.wav`), chord packs (`.json`), songs (`.song`). Many at once is fine;
  they go one after another, each with a bar and a result: `saved`, or
  `refused` and why. A recording is on the kit screen at once; a chord pack
  is in the chord button's list on the next frame.
- **The song open on the handheld is not sent over.** A song sent under its
  name is refused ("that song is open on the handheld"): the handheld saves
  the song it has as you go, and would write over the one sent a moment
  later. Open another song on the handheld first, or send it under a new name.
- **Five wrong numbers** in the address, from anyone, and the page refuses
  every try for a minute ("too many wrong numbers: wait a minute"), the right
  number too. Then five more. A right number in between does not start the
  count again; a minute with no wrong number does. Turning WiFi off and on
  gives a new number and starts the count again.
- **A whole folder**: CHOOSE A FOLDER, or drop one on the page. Every `.wav`
  in it is sent, however deep its sub-folders go. Folders keep their shape:
  one folder goes where RECORDINGS GO IN says (`JupiPoly` with MULTISAMPLES
  chosen lands `MULTISAMPLES/JupiPoly`); two stay as they are; deeper ones
  flatten with spaces (`Pack/Keys/Poly` lands `Pack/Keys Poly`). To send a
  multisample folder into MULTISAMPLES: pick MULTISAMPLES under RECORDINGS
  GO IN and drop the folder. Names too long for the handheld (32 letters,
  24 for a folder) are shortened by dropping words from the middle. **Nothing
  is sent until you have seen the plan**: how many, how big against the room
  on the card, which folders, which names change. Other files in the folder
  are left out. While it runs there is one row with a count and a STOP; only
  what is refused gets a row of its own.
- **BACK UP** saves everything that is yours on the card as one file on the computer,
  `apotheca-backup-2026-12-01-build1104.tar` (the computer's date, the build). Before you press it the box says
  what is in it and how big (`412 recordings, 23 songs, 61 presets: 1.8 GB`). Your browser shows it as a
  download; the handheld's WIFI PAGE row says `SENDING BACKUP 40%` meanwhile. Keep playing if you like: the
  handheld saves the open song and the settings first, and goes on while it sends.
  - **In it**: the recordings (`samples`, every folder, empty ones too), the songs and their revs, your presets
    and kits, your own chord packs (not the ones that come with Apotheca), `settings.txt` and `volume.txt`.
    Bounces only if **include bounces** is ticked (they can be the biggest part). A `BACKUP.txt` first says what
    is in it and what was left out.
  - **Not in it**: the program and its updates, **`controls.txt`** (the buttons belong to one handheld: put on
    another they would be wrong), the logs, the WiFi's saved networks, the `deleted` songs, hidden files, and any
    file the handheld would not take (a name too long, a folder three deep, a file that is not a recording).
    **Saved WiFi networks are never in a backup** (they hold their passwords), and RESTORE never writes them.
  - A `.tar` opens with a double click on a Mac, and on Windows 11 and Linux. Put it back with **RESTORE**
    (below), or by hand: copy the folders and the two `.txt` files inside `apotheca-backup` into the card's
    `apotheca` folder.
  - A file that changed while it was being sent (a song saved again, a recording deleted from the handheld) is
    named in `CHANGED.txt` at the end of the backup: take that one again.
  - A big backup takes minutes: the card and the WiFi set the pace (a guess of 3 to 8 minutes a GB; not yet timed
    on the handheld).
- **RESTORE** (in the BACK UP box) puts a backup back. Choose the `.tar` file. The page reads it on your
  computer (a big file is read a piece at a time, never all at once), compares it with the card, and shows a
  table before anything is sent:

  | Kind | NEW | SAME | DIFFERENT |
  | --- | --- | --- | --- |
  | Recordings, Songs and revs, Presets and kits, Chord packs, Settings, Bounces | not on the card: sent | already on the card: nothing to do | the card has a file of that name that is not the same |

  - **SAME** means the same size and the same bytes: where the sizes match, the handheld reads its own file and
    the page reads the backup's, and the two checksums are compared. A big card the same as the backup takes a
    while to check (it says how far it is).
  - A tick for each kind, all ticked (bounces too, when the backup has them: they are only in it if you asked).
  - **Where the card has a DIFFERENT file**, you choose, for all of them at once:
    - **KEEP THE CARD'S** (the first choice): the backup's is not sent.
    - **REPLACE** (in red): the backup's takes its place. **The card's version is gone: this cannot be undone.**
    - **KEEP BOTH**: the backup's comes in beside it as `name (2)` (the next free number). A preset comes in as
      `NAME 2`, the way the handheld names presets; a kit as the next free `KIT N`; a rev as its song's next
      number. A song kept both takes its revs along under its new name. Every name still fits the handheld's
      rules (shortened where it must be; the number is kept).
  - **Settings** ticked: the backup's take the place of the handheld's at once, as if you had set them on SET.
  - Then **RESTORE** sends only what is new or chosen, one file at a time; the box lists each as it is done.
    **STOP** ends it: what came in stays, the file being sent is not kept. If the WiFi goes half way, the card
    is simply part restored: every file either came in whole or did not come in; the card's own file is never
    left half written. Choose the same backup again to send the rest (what came in is now SAME).
  - The handheld sees what came in at once: the song list, the recordings, the kits and presets, the chord
    packs. **The song open on the handheld is never replaced** (KEEP BOTH still brings the backup's in beside it).
  - **Never restored**, whatever the file holds: `controls.txt` (the buttons belong to one handheld) and saved
    WiFi networks. Nor `BACKUP.txt`, `CHANGED.txt` or the files `CHANGED.txt` names (they changed while the backup
    was made), nor anything the handheld would not take. The box lists them under NOT RESTORED.
  - A recording or a bounce may be bigger than the 30 MB a file sent from the page may be (a frozen track can
    be): RESTORE takes it, up to 2 GB, if the card has room for it.
  - A backup re-packed on a computer (its folder opened and made into a `.tar` again) restores the same.
- **SPEED TEST** (top of the page) times every instrument and effect on the
  device and shows the numbers in a new tab, each row as it is timed (SAVE AS TEXT keeps them), the
  busiest song with 24 MODs running among them. Stop the song first; it takes
  about four minutes on the handheld. It also says how fast the
  processor is let run and what the sound card takes.
- **Recordings are shown by folder**, the loose ones as UNSORTED. Click a
  folder in the list on the left to see what is in it. FIND looks through
  every folder at once and shows each match under its folder's name.
- **To send into a folder**: drop the files on it (on its name in the list,
  or on the folder shown), or press its ADD FILES (the way on a phone), or
  pick it under RECORDINGS GO IN. **+ NEW FOLDER** at the foot of the list of
  folders, or NEW FOLDER under RECORDINGS GO IN, takes a name, or
  `folder/inner` for one inside another; in a folder's own heading + NEW
  FOLDER starts the name inside it (`PROPHET/`, type `brass`). The folder is
  made when the first file lands in it.
- **PLAY** plays a recording or a bounce in the browser.
- **DOWNLOAD** fetches a file back: a catch, a recording, a song, a bounce.
- **Several at once.** Tick the box on each recording (or CHOOSE ALL on a
  folder; with something in the find box, that is every match). A bar comes up:
  pick a folder (or NEW FOLDER) and MOVE, or DELETE (it asks once more). They
  go one after another, each with its own line in the list at the top.
- **RENAME and MOVE** (recordings only) open a small form: the name, and the
  folder. On a computer a recording can also be dragged onto a folder.
  Nothing is written over: a name that is taken is refused. **The song that
  is open follows**: every lane and sampler track that used the old name uses
  the new one, the sound plays on without a gap, and the song is saved with
  it. **Every other song on the card follows too**, and every rev: each file
  that names the recording is rewritten with the new name and nothing else in
  it changes. It keeps its date, so the song list stays in the same order.
  Songs in `deleted` are left alone. With many songs this takes a moment
  after the move: the handheld does a few songs at a time and stays quick
  meanwhile.
- **DELETE** asks once more in the row (DELETE IT / KEEP). A recording, chord
  pack or bounce is gone for good. A song goes to `deleted` in the song
  folder with its revs, the same as one deleted on the handheld. **A folder
  stays when its last recording is deleted or moved out**, as on the
  handheld. An empty folder (no recording and no folder in it) shows DELETE
  FOLDER on its heading, which asks once more too. A folder with any other
  file in it is not deleted: the page says it is not empty.
- **Deleting a recording the open song uses**: the song keeps the name. The
  lane says NOT IN THE SAMPLES FOLDER at once and its built-in drum plays; a
  sampler track is silent. Send a recording of that name again (into any
  folder, if it is the only one of that name) and it is back on the next
  frame. Deleting a recording changes no saved song.
- The top bar shows the version and the room left on the card.
- The four digits on the end are made up each time it is turned on. A
  request without them is refused, so someone on the network who has not
  seen the handheld's screen cannot get in. It is not encryption: use it on
  a network you trust.
- Every file is checked before it is kept: a plain name of the right kind
  (no `..`, nothing hidden; a recording may be one or two folders down,
  63 letters in all, nothing else may), 30 MB at most, and really a WAV, a chord pack or a song.
  Anything else is refused and nothing is written. Deleting, renaming and
  moving hold names to the same rules, and only touch a file that is there.
- It is off until turned on, and off again when Apotheca closes.
- The page is all in the handheld: it needs no internet.

For a script, the same things by hand (`ADDRESS` is what the screen shows):

| Job | Request |
| --- | --- |
| What is there | `GET ADDRESS/list` |
| Fetch | `GET ADDRESS/samples/kicks/808.wav` (also `songs`, `chords`, `bounces`) |
| Send | `PUT` to the same kind of address, the file as the body (not `bounces`) |
| Delete | `DELETE` the same address |
| Rename or move a recording | `POST` its address with a header `X-To: breaks/808.wav` (spaces as `%20`) |
| What a backup holds | `GET ADDRESS/backup/plan?bounces=0` (or `1`): the counts and the size, as JSON |
| A backup | `GET ADDRESS/backup?bounces=0&date=2026-12-01`: the `.tar` (one at a time) |
| What RESTORE compares with | `GET ADDRESS/restore/card`: every file a backup would hold (bounces too), with its size, as JSON |
| One file's checksum | `GET ADDRESS/restore/sum?path=samples%2Fkicks%2F808.wav`: its size and CRC-32 |
| Restore a file | `PUT ADDRESS/restore/samples/kicks/808.wav` with `X-Restore: new` (refused if the name is taken) or `replace`; `X-Time: SECONDS` keeps its date. A folder: `PUT ADDRESS/restore/samples/kicks/` |

**Updating Apotheca the same way.** The page has an UPDATE APOTHECA button at
the top: it opens a small box; choose the new `apotheca` program file (inside
the `apotheca` folder of the zip). Its bar is in SENT AND DONE.

1. The page sends it. It is checked (a program for this processor, 30 MB at
   most) and only set aside. The network alone installs nothing.
2. The handheld shows AN UPDATE HAS ARRIVED. **Hold A for a second** to
   accept, or **hold B for a second** to delete it (a bar fills for either;
   a deleted one has to be sent again). Nothing else responds until it is
   answered.
3. Accepted, it is used the next time Apotheca starts. The program that was
   running is kept. Until then the right-hand end of the hints bar says
   **RESTART TO UPDATE**, on every screen. SELECT + START quits; start
   Apotheca again and the new one runs.
4. If the new one does not get going (it has to run for three seconds), the
   launcher goes back to the one before by itself and starts that.

One that nobody answers is dropped when WiFi is turned off or Apotheca is
closed. The first install still goes by SD card. Only the program is
updated this way: a new launcher script or fonts still come from the zip
(the chord packs that ship are inside the program).

The handheld has to be on a WiFi network already: set in the firmware's own
settings, or, on Apotheca's own system, on SET's NETWORK row (see "Joining a
network"), where the list also says the page's name, `apotheca.local`. Making its own hotspot, so no router is needed, is a job for the
Apotheca-only system image.

## Revs

A rev is a snapshot: the song as it is now, kept beside it and never written
to again.

- **SELECT, then Y** saves a rev (in the list of revs too).
- **SELECT, then A on the open song** lists its revs. A on one goes back to it.
- **Going back loses nothing.** If no rev holds the song as it is now, it is
  kept as a new rev first.
- Revs are files named `<song>.<number>.rev` in the `songs` folder, in the
  same text form as a song.

## Songs

- **Nothing to save.** The song is written to its file a couple of seconds
  after any change, and again on the way out.
- **The last song open comes back** at the next start.
- **LOADING SONG**: a song with long recordings takes a moment to open (on
  the handheld a second or two for eight 20-second drums). A box above the
  bar says LOADING SONG while it opens, and counts as it goes (5/17, the bar
  filling), so it never looks stuck. A short song opens at once, with no box.
  Putting on a folder of long recordings as a kit says LOADING KIT the same way.
- **New songs name themselves** with two words ("brass moth"), so nothing has
  to be typed on a D-pad.
- **Files** live in a `songs` folder beside the program, one `.song` text
  file each. They can be read by eye, copied and backed up. The format is
  described at the top of `app/song_file.hpp`.

## PATTERN, drums

![The drum grid](manual/drums.png)

| Gesture | Sets | The block |
| --- | --- | --- |
| Hold A, stick up / down | Level | Fills or drains |
| Hold A, stick left / right | Nudge, up to half a step | Slides early or late |
| Hold A, **L2 / R2** | Nudge, a tenth of a step a press: L2 early, R2 late | The same |
| Hold Y, stick up / down | Chance | Fades toward a ghost |
| Hold Y, stick left / right | Start: where in the drum's sound the hit begins | A mark slides under it, and it is heard as it moves |

The stick does one of those per push. A places a hit, at 90% (a note or a
chord on the piano roll starts there too, and X or A hears a sound at that level
on every screen). Y places a "maybe"
(50%), or steps a hit's chance 100, 75, 50, 25. With Y held on a hit, R1 /
L1 steps its trig condition instead (see "Conditional trigs"). B deletes. X hears the lane:
on its name or an empty step, held, for as long as you hold it (a tap: a
moment). On a hit X is heard as the pattern plays it, whole. On an
empty step, while the song plays with RECORD on, it writes what
it plays.

Hold **B** and drag to delete every hit the cursor crosses.

**Hold L1 and press R1** to copy the bar on screen, **hold L1 and press A**
to paste it over the bar on screen (see "Copy a bar, paste it on another").
**Hold L1, up / down** turns to the bar before or after, round the ends
(through the FILL, once there is one);
**hold L1, left / right** sets the cell's bars, more or fewer (1, 2, 4 or 8,
as the SONG screen's hold A). **Hold L1 and press Y** makes the cell's FILL,
goes to it, or on it turns it off and on (see "A FILL: one bar for the
scene's last time round"). Y's let go after it does nothing else: no dice,
no chance, no maybe hit.
**Left of the tempo is the BARS stop** (left goes to it, right back to the
tempo): hold A with left / right turns to the bar before or after, round the
ends (held, they run on; Y held does the same); hold A with up / down sets the
cell's bars, more or fewer (1, 2, 4 or 8, as the SONG screen's hold A). A tap
of Y there rolls every hit's step effects, as X + Y rolls one hit's; on the
FILL it rolls a new fill instead (see "A FILL: one bar for the scene's last
time round"). A tap of Y on the tempo rolls the whole kit instead: every
lane's hits anew, as a tap on a lane's name rolls that lane's (each lane
keeps as many as it has; an empty lane gets four). One step of undo puts the
kit back. X there is LOCK mode, on and off again (see "Locks: a knob's
value, a step at a time").

Hold **R1** and drag to paint hits at one level (the level of the hit you
started on, or 90%). **Add R2 while R1 is held** and the brush paints
random levels for as long as R2 is down. R2 by itself is "next screen", at
once.

The cursor can also sit on a lane's name, left of step 1: A by itself is
silent there (X plays the drum), hold A + stick is its volume, **hold X is its FEEL** (see "FEEL" below), and Y is the **lane dice** (hold Y + stick up
and hits arrive in a shuffled order that leans toward the beat; down and
they leave; tap Y to reshuffle). **The dice work on every hit of the lane,
yours too**: down takes any hit away, a tap rolls the lane's hits anew (as
many as it has; an empty lane gets four, a full one eight). Undo puts yours
back. A full lane says THE LANE IS FULL, an empty one THE LANE IS EMPTY.

**EVEN** (a Euclidean rhythm): with Y held on a lane's name, **R1 is one hit
more and L1 one fewer, spread as evenly over the bar as sixteen steps allow**
(3 hits: steps 1, 7, 12; 4: every beat; 5: 1, 5, 8, 11, 14). From then until Y
is let go, **left / right turn the pattern a step** later or earlier. It writes
over the lane's bar as the dice do (a hit that stays where one was keeps its
level and effects; a new one is placed at 90%), the box says EVEN: 5 HITS,
TURNED 2, and undo puts the lane back.
Up from the top lane is the tempo, and down from the bottom lane is the tempo
too: BARS and the tempo are one row above the lanes, BARS on the left (up
from either is the bottom lane, down the top lane: the column goes round
either way).
On the tempo hold A + up / down turns it, and **A tapped in
time sets it** (from the second tap: the beat of the last five taps; a pause of
two seconds starts again). SETUP's TEMPO row taps the same way. **Y held, up
/ down** is the song's swing instead (see "FEEL"); **left / right** is this
track's divide (see "Clock divide"); a tap of Y rolls the whole
kit.

On a lane's name, hold Y and push **right** to roll a new start for every
hit on the lane, on the sixteenths of the sound. **Left** puts them all back
at the top. On a loop fitted to one bar, that rearranges the beat and keeps
it in time.

## The same on every screen

A few things mean one thing everywhere:

| | Means |
| --- | --- |
| A | Place, open, pick. Held: a direction shapes or turns what is under the cursor |
| B | Delete, empty, go back. On a setting: its usual value (a synth's pages: back to MAIN). With A still held after stepping sounds or trying effects (or Y on a chord): back to what was there when it went down |
| **Hold B** | **Delete for good**: a track (2 s), a song (1 s), a recording in the list (1 s), one of your own presets or kits (1 s), an update sent over WiFi (1 s). The row fills as you hold; let go early and nothing happens. **What SELECT + B can bring back takes half a second**: an effect, a MOD, a scene emptied, EDIT's or VOICE's every box back (there the words say DELETING or empty, not CANNOT BE UNDONE) |
| X | Hear it, **for as long as X is held** (a tap: a moment), and over the song while it plays. A drum hit plays whole, as the pattern plays it. Held on a drum hit: its step effects. Held on a knob: its MOD |
| Hold R1 | On an empty step: paint as you drag. On a note or a chord: carry it anywhere in the cell (B puts it back). On SONG (a tap): copy a cell; R1 on another cell pastes it there, and the copy is cleared |
| Y | The screen's own job: chance, a chord, a mute, a catch, a roll of the dice. Held on one of FX's lines, up / down moves the effect |
| L2 / R2 | The tabs, round the ends (L2 on SONG is SET) |
| **L3** (press the stick in) | **RECORD, wherever there is something to record.** On PADS, the drum grid and the piano roll: from stopped, RECORD for one take and then play (COUNT IN counts you in); playing, RECORD on or off. On a kit's lane, the sampler, CLOUD and MORPH (any page), and the list of recordings: record from the input, again to stop. **The only record key**: R1 records nothing (owner, 2026-12-05). On PADS, pressing the stick in can tip it: a stick click in the moment before L3 is undone as L3 goes down (the take starts in the octave and mode you chose), the stick does nothing while L3 is held, and an octave or mode click needs a firm push. Elsewhere (SONG, FX, MOD, SET, another synth) nothing. Only where the controls setup learned it (it asks for it after the stick) |
| SELECT + something | Things about the whole song: undo, tempo, volume, WRITE, the scene's length, the next scene |

A held D-pad runs at one of three speeds on every screen, after a moment's
wait:

| Speed | For | How fast |
| --- | --- | --- |
| Cursor | Moving on a grid or among boxes, and turning a value: the KIT page's lanes and columns, a drum synth's knob with A held, BARS, the list of songs, a preset or a setting stepped with A held | 33 a second |
| List | A list or a choice stepped through, so each one is seen or heard: SET, the name keys (and Y held on them), the kit's sounds and kits, a drum synth's MODEL, the list of instruments, the list of effects, a chord picked | 9 a second |
| Click | What X held sets: a hit's pitch and ratchet, a lane's FEEL, a note's ratchet and glide | 8 a second |

The list of recordings goes faster the longer it is held (it can be hundreds
long).

**Typing a name is the same everywhere** (a track's, a new folder's, a
preset's): A types, Y deletes a letter (**held, Y goes on deleting**, a
letter at a list's pace, so an old name goes in one hold), **B keeps what is
typed and leaves**
(with nothing typed it just leaves), START keeps it too. The keys run at a
list's pace. While they are up every button is theirs: the tabs, SELECT and
L3 do nothing there, and the help card does not come up (the bar does not
offer it). The four shoulder buttons' panic still works; keys that R1 opened
on its way to the panic (R1 pressed first on PRESET) are closed again, with
nothing saved.

On PRESET with A held, **left / right go eight presets at a time**, as in the
list of recordings.

## Step effects

What one hit does besides play. **Hold X on a hit** (a tap of X still just
hears it) and the stick or D-pad sets them, a click at a time, each heard as
it changes:

| Hold X and | Sets | On the block |
| --- | --- | --- |
| Up / down | **PITCH**: a semitone a click, an octave either way | A dash beside it, higher or lower |
| Left / right | **RATCHET**: the hit played 2 to 8 times inside its step | Split into that many slivers |
| L1 | **REVERSE**: backwards, on and off | An arrow on its left |
| R1 | **CUT**: stopped after a step, half a step, a quarter; off | A red edge |
| A | **THROW**: this hit alone goes to ECHO, to SPACE, to both; off (see below) | A short bar above it: over its left half for ECHO, its right for SPACE |
| Y | **Dice**: rolls the first four for this hit. Mostly one effect, sometimes two. Always something, and never what it was. The dice leave THROW as it is. | |
| B | **Empty**: all five go off and the hit plays plain (heard at once). The hit stays, its level, nudge and chance as they were. One step of undo. Let go of X and B deletes the hit, as ever | Plain again |

- They combine, and every hit has its own. The strip under the grid spells
  them out; with X held it shows all five.
- A ratchet is rolled for once: with a chance below 100% it plays all its
  hits or none.
- Backwards plays what the hit would have played (its slice, or the sound
  from its start to the end) from the end to the start.
- A cut hit lasts its time whatever its pitch. In a ratchet each hit also
  stops when the next one comes.
- **Let go of X with the stick still pushed and the cursor waits** for the
  stick to come back to the middle, so it does not run off the hit (on a
  lane's name too).
- Kept in the song, undone by SELECT + B, and gone with the hit when it is
  deleted.
- A synth's notes have their own: see "Note effects" under PATTERN, a
  synth.

## Conditional trigs: some passes only

A hit, a note or a chord can play only on some passes of the scene: the odd
ones, the even ones, one in four, or the fill's moment. Where chance is a
roll of the dice every time round, a condition is exact (Elektron's trig
conditions). The two combine: a 1:2 hit at 50% plays about half the odd
passes.

With **Y held on a hit, R1 steps its condition on and L1 back**, round the
ends; on the piano roll the same **with A held** on a note or a chord (A is
held first so Y does not pick a chord instead; with A held, R1 and L1 do
nothing else there). Each tap is said (COND 1:2) and is one step of undo. A
conditioned hit wears a purple corner on the drum grid; the strip spells it
(beside a ratchet: "1:2 x2").

The conditions, in the order the taps go: **ALWAYS** (off), **1:2** (the odd
passes), **2:2** (the even), **1:4**, **2:4**, **3:4**, **4:4**, **FILL** and
**-FILL**. A pass is the scene's time round: in a song its repeat, a scene
played alone its time round its REPEATS. **FILL is the fill's moment**, the
last bar of the last pass, whether a fill is made or not; **-FILL is
everywhere else**. On a multi-bar cell the fill's moment is the last bar
only: for "the last pass, any bar" use the pass of it (2:2 with two repeats,
4:4 with four).

To hear the later passes the scene needs more than one: **its REPEATS on the
SONG screen** (a repeat count, tap: 1, 2, 4, 8), or loop the scene. A scene
played once has only pass one (1:2 plays, 2:2 never does). A chord's keys
carry their chord's, so a chord plays whole or not at all; an early hit or
note is gated by the pass it belongs to, and a ratchet plays whole or not at
all, as with chance. A deleted hit leaves no condition for the next one, and
a lane rolled anew plays every pass (conditions stay on the hits that stay).
Kept in the song, undone by SELECT + B.

Two recipes: a crash that lands only on the last time round (FILL on its
hit, no fill made); a snare that answers every other loop (2:2) against one
that holds the beat (ALWAYS).

## Clock divide: a track at its own speed

A track can play at its own speed under the song's clock: **/4** (a quarter
speed), **/2** (half: a bass under full-speed drums), **x1** (as ever) or
**x2** (double: double-time hats). With **Y held on TEMPO, left / right**
steps it a click (on the drum grid and the piano roll alike), said each time
(DIVIDE /2); the strip spells it beside the swing. One step of undo; kept in
the song.

Its pattern runs at its speed: notes, chords and hits, their lengths (a
half-speed note sounds twice as long), ratchets (spanning its step), cuts,
glides, arpeggios and its automation (its locks stay with their notes).
What stays at the song's: the swing (a half-time part lands on straight
eighths, as it should), MODs and tempo-synced effects, and the scenes going
by. It keeps its phase through scenes and repeats, so a half-speed pattern
plays whole over two passes, and starts from the top on Play. Turning it
while the song plays continues in place.

## FEEL: a lane played by a hand

**Each lane of a kit can be humanised, and it is live**: nothing is written
into the hits. Every time round the hits land a little differently, as a
drummer's do. A hit on a main beat (steps 1, 5, 9, 13) moves half as much as
one between them, so the beat stays put and what is between leans.

Put the cursor on a lane's **name**, **hold X** (a tap of X still just hears
the drum), and:

| Hold X and | Sets | At 100% |
| --- | --- | --- |
| Left / right | **HUMAN TIME**: OFF, 10, 25, 50, 75, 100% | Each hit up to 12 ms early or late (6 ms on a main beat) |
| Up / down | **HUMAN LEVEL**: the same six | Each hit up to 15% louder or quieter (7.5% on a main beat) |
| L1 / R1 | **SWING**: OFF, 10, 25, 50, 75, 100% (L1 less, R1 more) | Every second sixteenth a third of a step late: a triplet |
| Y | **Dice**: a small feel, OFF, 10 or 25% of each. Always something, never what it was. It leaves SWING alone | |
| A | **This lane's feel onto every lane** of the kit, its SWING too. From a lane at OFF, that clears them all | |
| B | **This lane back to OFF**: HUMAN TIME, HUMAN LEVEL and SWING. The other lanes keep theirs. One step of undo | |

- With X held the strip under the grid shows SWING, HUMAN TIME, HUMAN LEVEL
  and EVERY LANE (COPY, or THE SAME once they are), each button under its field.
- **A lane with a feel wears a purple mark at the left of its name**: the
  upper piece for HUMAN TIME, the lower for HUMAN LEVEL. **A swung lane wears
  a purple long and short dash at the top right of its name.** With the cursor
  on the name the strip says all three in a line.
- It is the lane's, in every scene of the track. A new kit plays plain.
- **It is heard only as the pattern plays.** Set it while the song runs.
  Hearing a drum with X or A is always plain.
- It adds to what each hit has: its own nudge, its own level. A ratchet's
  hits move together and share one level.
- A hit written at full level can only get quieter (nothing is louder than
  full). At 90%, where A places them, it goes both ways (up to full).
- **Play from the top is the same performance again**: the moves are worked
  out from where each hit is and which time round it is, not from luck at the
  moment. A bounce rolls them afresh: each is a TAKE of its own (see Bouncing).
- The song's very first hit cannot come before the top: it lands on it.
- **Slices in order still play as one unbroken sound.** A run of slices
  (each on the step after the last) moves as one, by its first hit's move,
  through the bar lines inside a cell too: a break two bars long, in order,
  is one run. Each slice still gets its own level. Where the cell goes
  round again a new run begins, with a move of its own.
- If the tempo is changed while the song plays, a hit that was waiting
  keeps its place in the step.
- A or Y pressed while X is held (COPY, the dice; THROW on a hit) does
  nothing more if X is let go first: let it go and press it again.
- CHANCE on a hit works as before.
- Kept in the song (a song without it is written as it always was), undone
  by SELECT + B, and in a bounce.

**SWING** plays the hits on steps 2, 4, 6 ... 16 late, the same every time
round (it is not a roll). The main beats are never swung.

| SWING | The off sixteenth comes | As drum machines print it |
| --- | --- | --- |
| 10% | 1/30 of a step late | 51.7% |
| 25% | 1/12 of a step late | 54.2% |
| 50% | 1/6 of a step late | 58.3% |
| 75% | 1/4 of a step late | 62.5% |
| 100% | 1/3 of a step late: each eighth played long and short, 2 to 1, as a triplet | 66.7% |

- It adds to a hit's own nudge and to HUMAN TIME.
- **The song has its own swing**, under every lane's: with **Y held on
  TEMPO, up / down** steps it through the same six amounts (on the drum grid
  and the piano roll alike). Every second sixteenth plays late on every
  track, drums and synths; a lane's own swing adds to it, up to 100%. The
  strip spells it beside the tempo. No step of undo, as the tempo; kept in
  the song.
- A ratcheted hit that is swung squeezes its hits into what is left of its
  step, so the last one ends before the next step's hit.
- **Slices in order still play as one unbroken sound**: a run takes the
  swing of its first hit. A break laid out in order on a swung lane is not
  swung inside; a run that starts on steps 2, 4 ... is moved late as a whole.
- **Nobody has listened to this yet** (FEEL or SWING). The tests measure where
  each hit lands and how loud; whether 12 ms and 15% are the right "most", and
  whether SWING's six steps are the right ones, is for ears.

## THROW

**One hit, or one note, sent in full to ECHO or SPACE.** The snare on beat
four gets the long echo; the rest of the bar stays dry. Hold **X** on the hit
or the note and press **A**: OFF, ECHO, SPACE, BOTH, and round again.

| | A thrown drum hit | A thrown note or chord |
| --- | --- | --- |
| What goes to the bus | That hit alone. The other drums of the track do not | The whole track, for as long as the note lasts. Other notes sounding then go with it |
| How | The drum is played a second time, straight into the bus | The track's send is opened for the note, and shut after it |
| The track's own effects | **Not on the thrown copy**: it is the plain drum | On it, as on any send |
| A ratchet | Every hit of it is thrown | The send stays open through all of them |
| A DUCK on the track | **Does not dip the thrown copy**: the bus gets the whole hit while the track dips | Dips what the bus gets, as it dips the track |
| Starts and stops | With the hit | Over 5 ms each way, so it does not click |

- **How loud is the bus's LEVEL** (FX, the bus's line). THROW has no amount
  of its own: it is a send at 100% for that hit or note.
- If the track's send is already up, THROW tops it up to 100%. It never adds
  on top.
- A muted track throws nothing. Stop and panic shut every send.
- A note's echoes ring on after the send has shut; what is cut is only the
  feed. The note's own fade (its release) after it is let go is not sent.
- In the slice view a thrown slice slides into the bus over a millisecond
  when the break is running on through it, so it does not tick.
- Kept in the song, undone by SELECT + B, copied with its bar, and in a
  bounce. Gone with the hit or the note.
- **A throw on the song's last step is whole in a bounce**: the bounce runs
  on until the echoes have died away (see BOUNCE). A thrown note there is
  stopped by the song's end like any note, so the bus gets what there was of
  it, and its echoes are kept.
- A DUCK on the master dips what comes back from ECHO and SPACE with the
  rest of the song.
- The dice do not throw.

## Slices: chopping a break

**L1 on a lane that plays a recording** zooms the grid into that one lane.
L1 again goes back. (L1 on the kit screen goes straight there too.) It acts
when L1 is let go: held, L1 is the key a bar is copied and pasted with (see
"Copy a bar, paste it on another"), and then letting go opens nothing. Nor
does it after anything else done while L1 was held: another button, or the
stick moved.

The recording is drawn large and cut into **slices**: one to a step if it is
fitted to 12 steps or more (12 for a bar of 3/4, 16 for a bar of 4/4, 32 for
two bars, 64 for four), else sixteen. Laid out in order, each bar of a longer
break plays its own part of it, counted in the scene's meter (bar 2 of a 3/4
break fitted to 2 bars plays slices 13 to 24). A FILL is laid out as the bar
it plays instead of. Under it are the bar's sixteen steps. A line runs from every hit up
to the slice it plays: straight down when the slice is the step's own,
crossing and purple when it has been moved.

Everything the grid does works the same here. What is added:

| Do this | To |
| --- | --- |
| Up / down on a hit | The next / previous slice, heard as it changes. It goes round the ends. |
| A on an empty step | Place a hit on the step's **own** slice (step 5 plays slice 5) |
| Hold R1 and drag | Lay the break out **in order**: a hit on every step crossed, each on its own slice |
| ...and R2 as well | A **random** slice on every step crossed: the break, shuffled |
| X | Hear one slice: the hit's, or on an empty step the one a hit would get |
| Up / down on the lane's name | **Up: ONE SLICE**, each hit plays its slice and stops. **Down: RUNS ON**, through the recording until the next hit. Held, it stays where it was pushed |
| Hold Y + right on the name | Roll every hit's slice. Left: back in order. |
| **Hold Y on a hit, R1** | **Save the slice** as a new recording: the slice the hit plays (from where it starts, to the end of its slice), as the lane plays it (EDIT and FIT made), beside the lane's file, named after it with the next free number (`amen 1`, `amen 2`...; never over a file). The strip says SAVED "AMEN 1". The hit, its chance and the lane stay as they were. |
| **Hold A + right / left on the lane's name** | **Cut at the hits**: the slices are cut where the recording's drums land, not evenly. Each push is a step of SENSITIVITY, from EVEN (sixteen even slices, as before) through AT HITS 1 (only the loudest hits) to AT HITS 10 (soft ghost notes too). See "Slices at the hits" below. |
| **Hold Y on a hit, left / right** | **Move its slice's cut** a millisecond earlier or later (the stick slides it), and every hit that starts on that cut with it. Heard as it moves. |
| **Hold Y on a hit, A** | **Add a cut** inside its slice: where a hit was passed by (the strongest one there), or else in its middle |
| **Hold Y on a hit, hold B** | **Delete its slice's cut** once the bar under the strip has filled (half a second; SELECT + B brings it back): the slice joins the one before, and the hits on it start there. A tap of B deletes nothing. |

So, to chop a break: put it on a lane, FIT it to 1 bar, L1, hold R1 and
sweep the stick across. That is the break as it was, in sixteen hits. Now
move to a step and press up or down until it plays the slice you want.

- **Slices in order play as one unbroken sound.** A hit that starts where
  the recording has just got to carries it on, with no gap or click. Only a
  slice out of order is heard as a cut.
- **ONE SLICE** is for beats with gaps: take a hit out and its step is
  silent. With **RUNS ON** the recording plays on through the gap.
- A hit's start can still be slid off the cuts on the plain drum grid (hold
  Y, stick left / right). In the slice view the strip then reads `9 + 40%`:
  slice 9, and 40% of a slice further in. (In the slice view, hold Y + left /
  right moves the slice's cut instead: below.)
- A slice change is undone by SELECT + B like any other edit. ONE SLICE /
  RUNS ON is kept in the song.

### Slices at the hits

A break is rarely even: its drums do not land on sixteen equal pieces. **Hold
A on the lane's name and push right**, and the slices are cut where its hits
land instead. The name's box says **AT HITS 1** and how many slices it found;
each push right is a step more SENSITIVITY (it finds softer hits, up to AT HITS
10), each push left a step less, back to **EVEN**. Every hit on the lane
follows: a break laid out in order (hold R1 and drag) stays in order, now with
each step starting on a hit; a hit moved out of order starts on the hit it was
playing in. The picture draws each cut where it is.

- Each cut sits a millisecond before its hit, so the hit's attack is heard
  whole.
- **ONE SLICE** now plays each hit to the next cut, so a slice is one clean
  drum.
- **Fix one by hand**: hold Y on a hit and press left / right to move its cut
  a millisecond at a time (the stick slides it); hold Y and press **A** to add a
  cut inside its slice (where a softer hit was passed by), or hold **B** to
  delete its cut (a bar fills for half a second). The first slice always starts at the top of the sound. Moving,
  adding or deleting a cut on EVEN slices makes them the lane's own: the box
  says **BY HAND**. Up to 64 slices.
- A long recording (over 4 seconds) is looked at while you carry on: the box
  says FINDING... for a moment.
- Another recording on the lane makes its slices EVEN again. A change of
  START or END in its EDIT keeps the cuts where they were: cut at the hits
  again after it.
- It is all undone by SELECT + B, and kept in the song and in a kit.
- The sampler's CHOP still cuts its recording into 16 even slices.

## INST, drums: the kit

![The kit](manual/kit.png)

A row for each lane. Each lane plays its built-in drum, a **recording** (a
WAV file from the `samples` folder beside the program) or a **synth voice**
(a drum made from knobs: below). A kit can mix all three.
Left / right moves between the columns, SOUND, FIT TO, CHOKE, SOURCE and the
sound's picture, EDIT (round the ends).

**SOURCE says where each lane's sound comes from**: BUILT IN (brass), SYNTH
(teal) or SAMPLE (purple). **Hold A + UP / DOWN on it changes it**, one push
at a time, in this order:

| From | Hold A + DOWN | Hold A + UP |
| --- | --- | --- |
| SAMPLE | BUILT IN | (the end) |
| BUILT IN | SYNTH: the drum synth's model for the lane (lane 1 KICK, lane 2 SNARE, ... lane 8 CYMBAL) | SAMPLE: **the list of recordings opens**, since a sample needs a file. Pick one with A; **B gives back the lane as it was when you pressed A** |
| SYNTH | (the end) | BUILT IN: the lane's own drum |

Each change is heard, and is one step of undo. B with A still held gives back
the lane as it was when A went down; B on SOURCE puts the built-in drum back.
A on the lane's name still picks within its source: the list of recordings,
or a synth lane's knobs.

**Kits.** UP from lane 1 is the kit's own stop, the box at the top left: KIT,
its name and two arrows. **LEFT / RIGHT there puts on the previous / next
kit**, one a press (held, they run on; the stick, one a push). Hold A + UP /
DOWN (or LEFT / RIGHT) does the same, and B with A still held gives back the
kit you had (and plays it). Each kit put on is heard, and is one step of
undo. The list: seven
built-in kits (DRUMS, SYNTH, TIGHT, BIG, ELECTRO, DUSTY, HAND DRUMS), then
your own, **then each folder of `samples` that holds recordings**; the ends
stop. Y saves the kit as
it is now as KIT 1, KIT 2... (a file `kit 1.kit` beside the presets). Hold B
a second deletes one of your own; the track keeps its sound. A kit is each
lane's sound with its EDIT, FIT, VOLUME, CHOKE, FEEL and SWING, not the
patterns or the effects. A changed kit reads YOUR OWN until it is saved.

**A folder as a kit.** A folder puts its recordings on the eight lanes in one
go, by name where it helps: lane 1 the first KICK or BD, lane 2 the first
SNARE or SD (else a CLAP), lane 3 the first closed hat (CH, HH, or a HAT that
is not OPEN), lane 4 the first open hat (OH, or OPEN with HAT); then the
lanes still empty take the rest in name order. A lane left over plays its
built-in drum. Each lane's sound comes with nothing done to it (no EDIT, no
FIT, full VOLUME), and a hat on lane 3 or 4 is in CHOKE 1. It is one step of
undo, and B with A still held gives back the kit you had. The stop reads
FOLDER and the folder's name until a lane is changed (or the song is opened
again: then YOUR OWN).

**The EDIT column shows every lane's sound**: a recording's outline, a synth
voice's, and a built-in drum's too, each with its length (0.6 S for the kick,
1.8 S for the crash), so a lane is never a blank box.

| On | Hold A + stick up / down | B |
| --- | --- | --- |
| SOUND | From the built-in drum: UP each recording by name, DOWN the twelve synth models. Heard as it changes. **B with A still held: the lane as it was when A went down** (its EDIT and FIT too) | The drum back |
| FIT TO | Off, 1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64 steps, read as bars of the scene's meter where they are whole (16 is 1 BAR in 4/4; 12 is 1 BAR in 3/4, 24 two, 48 four). **A tap of A on a recording: the bars it fills at the tempo** (the scene's own, if it has one) (1, 2 or 4 bars in the scene's meter, or one of the stops under a bar for a short one). From a count between those (20 steps, two bars of a 10-step meter), hold A + down goes to the one below it (16), up to the one above (24). **Hold A + left / right on a recording: the tempo from it** (below) | Off |
| CHOKE | None, 1, 2 | None |
| SOURCE | BUILT IN, SYNTH, SAMPLE (above): one a push | The drum back |
| EDIT | (A opens the lane's EDIT view, below) | |

**DRUM SYNTH: a lane's drum made from knobs.** Hold A + DOWN on SOUND from
the built-in drum steps through twelve models: KICK, SNARE, TOM, CLAP, CL
HAT, OP HAT, CYMBAL, RIM, COWBELL, CLAVE, ZAP and NOISE (SOURCE's SYNTH goes
straight to the lane's own). The row reads the model, and SOURCE reads SYNTH. **A tap of A on a synth lane's SOUND opens its VOICE
view**: the model and the sound's picture on top, its knobs under it (4 to
8 of them, each read in its unit; an empty box is a knob the model does not
have).

| Knob | What it does |
| --- | --- |
| TUNE | The drum's pitch (a kick 30 to 150 HZ, a hat's metal 100 to 600 HZ, a noise's filter 200 HZ to 14 KHZ) |
| DECAY | How long it takes to fall 60 dB |
| TONE | Brighter or darker: the click, the wires, the hats' high pass, a clap's or a noise's width |
| SNAP | The front: a beater's click, a snare's crack, a hat's first tick; on NOISE how fast it starts |
| NOISE | Noise mixed in: a snare's wires, the hats' noise against their metal, breath under a kick |
| SWEEP | How far the pitch falls at the start, in semitones |
| DRIVE | Pushed into a soft curve: louder body, flatter peaks |
| BEND, BODY, SPREAD | A model's own: how fast the SWEEP falls (KICK, TOM, ZAP), the snare's shell, the clap's bursts apart |

In the VOICE view: hold A + up / down turns a knob (the stick through its
whole range in about a second); on the model's box it steps the model, and
**hold A + left / right steps the model's named voices**: CLASSIC first,
then five to eight more, some the classic machines' kind, some odd (BOOM,
SUB DROP, BREATH, CLICKER, FINGER SNAP, GONG, WASH, ALARM, ROCKET, WIND...).
The voice's name stands in brass after the model while the knobs are its.
**The new sound is heard once, when you let go of A** (and it is made), not at every
step of the turn; X hears it at any time.
**Y rolls** the knobs (each somewhere in the middle of its range), B puts a
knob back (B again: back to the kit; **B straight after Y goes back to the kit
and keeps the roll**), **hold B** half a second puts every knob back (undo
brings them back), L1 / R1 go to the
synth lane before / after, X hears it.

Every voice comes out at the same peak (-1 dB): the lane's VOLUME, EDIT's
GAIN and the mixer set how loud it is. **It is made into a sound when a knob
turns, and the engine plays that as it plays a recording**, so it costs
nothing while the song plays, and FIT, slices, EDIT, CHOKE, FEEL, THROW and
a bounce all work on it. A long one (a six-second cymbal) is made on a
helper thread and the lane plays what it had until it is ready. The song
keeps the model and its knobs, not a file. **Nobody has heard these drums
yet**: they are tested by numbers (pitch, decay, peak, how each knob moves
the sound), not by ear.

**EDIT: cut, turn round, pitch and level a lane's sound, without touching
the file.** A on the sound's picture opens the lane's EDIT view: the whole
file drawn large, the part played lit between two purple marks, as loud as
the edits make it, and eight boxes laid out as the sampler's.

| Box | What it does | D-pad step |
| --- | --- | --- |
| START, END | The part of the file played. Never closer than 5 ms. | 1 ms of the file |
| FADE IN, FADE OUT | A straight fade at each end of what is heard (0 ms to 2 s) | The next stop: 0, 1, 2, 3, 5, 10 ... 2000 ms |
| GAIN | -24 to +24 dB | Half a dB |
| PITCH, FINE | Played faster or slower (and so shorter or longer): two octaves either way, then up to half a semitone in cents | A semitone, a cent |
| REVERSE | The whole of the part played, end first | On / off |

- **Hold A + up / down turns a box**; the stick turns it through its whole
  range in about a second, however far it is pushed (the D-pad for the exact
  value). **A box turned is heard
  once, when you let go of A** (and the new sound is made), with the song stopped. **X hears the lane as edited** (held: to its end).
- **B gives a box its usual value; B on a box already there goes back to the
  kit. B straight after Y goes back to the kit too, keeping what Y set**
  (the bar reads "B back"). **Hold B half a second: every edit of the lane
  back to none**, as the bar fills. Undo brings them back.
- **Y on START or END: TRIM SILENCE** (START a millisecond before the first
  sound, END after the last: under 40 dB below its loudest is silence).
  **Y anywhere else: NORMALIZE**: GAIN so the part played peaks at about
  -1 dB, never over it. Both only set the boxes, and are undone like any edit.
- **MONO (a stereo sound only).** A stereo recording shows **STEREO** at the
  right of its name, at the top. UP from the top row of boxes goes there (DOWN
  comes back). **Hold A + UP: MONO**, both sides mixed into one, heard the same
  on both; **hold A + DOWN: STEREO** again, as the file is. B puts it back to
  STEREO. It never changes the file, it is kept with the song and undone like
  any edit. A mono recording has no such word: there is nothing to mix.
- **R1: SAVE A COPY.** What the lane plays, as its EDIT and FIT make it, is
  written as a new recording (16-bit, 48 kHz, as Catch writes; two channels for a stereo sound, one with MONO on),
  beside the lane's file and named after it with the next free number:
  `amen 1`, `amen 2`... (never over a file). A synth voice or a built-in drum
  goes in `samples` itself, after its model or drum (`kick 1`). The line at
  the top says SAVED "AMEN 1", and it is in the list at once. The lane keeps
  its sound; nothing else changes. Not the lane's VOLUME, a hit's level or
  step effects, or the track's effects: the sound itself. Just after a FIT
  or a tempo change it says NOT SAVED: IT IS STILL BEING MADE; press again
  in a moment.
- **The file on the card is never written.** The lane plays a copy made from
  it whenever an edit changes, so FIT stretches the edited sound, slices cut
  it (a trimmed break slices into its trimmed part), and slices in order still
  carry on without a seam. Catch and a bounce take it as heard. The hit's own
  step effects (pitch, reverse, cut) go on top.
- **The built-in drums take the same edits.**
- **Full scale is never passed.** From -0.9 dB up a sample is rounded softly
  into full scale, so GAIN past full flattens the peaks instead of clipping
  hard. (On any edited lane, so a sound already peaking over -0.9 dB is
  rounded a hair even at GAIN 0.)
- A cut edge always fades over 1 ms, so a trim never clicks; an edge that is
  the file's own start or end is left as it is.
- **A long sound pitched is made in the background**: the box reads the new
  value at once, the lane plays what it had for a moment, and the picture says
  MAKING IT... (a 10 s file two octaves down is a tenth of a second on a desk
  computer, about a second or two on the handheld). Short sounds are made at
  once.
- **Another recording on the lane puts START and END back to the whole of
  it**; the rest of the edits stay. On the kit page an edited lane's seconds
  are purple.
- Kept with the song (`laneedit` lines), and undone like a sound is.

**CHOKE: a hit cuts the other lanes of its group.** Each lane is in no
group, CHOKE 1 or CHOKE 2. A hit on a lane in a group fades out every other
lane of that group still sounding, over 3 ms (the fade a lane already cuts
its own last hit with). The usual case: **the closed hat cuts the open hat**,
and **a new kit has its two hats (lanes 3 and 4) in CHOKE 1** already: a new
drum track, a new song's kit, a track given the kit. A song made before
CHOKE has no groups.

- Two hits of one group on the same step both play: both were written.
- Every hit counts: each piece of a ratchet, a slice that carries the sound
  on, a hit by hand with X. A ratchet's later piece on the lane that was cut
  plays again.
- A hit thrown to ECHO or SPACE is cut on the bus too.
- A lane alone in a group plays as it would in none. Changing a group cuts
  nothing by itself.
- On the PATTERN tab a lane in a group has a small brass mark at the bottom
  right of its name: one dash for CHOKE 1, two for CHOKE 2.
- Kept with the song, and undone like a sound is.

**X hears the lane. Hold X and a recording plays for as long as you hold it**,
to its end; let go and it fades out. A tap plays a moment (0.35 s); a
built-in drum tapped plays whole. Another
screen, another track, Play or a new song stops it.

**L1 is Slices**: the PATTERN tab, zoomed into this lane's recording cut
into slices (see "Slices: chopping a break").

**Y is Catch.** The engine remembers the last 25 seconds it played. A tap of Y on a
lane takes the last whole bars the song played, **in stereo, as they were heard**, saves them as `catch 1.wav`, `catch 2.wav`... in
`samples/catches`, and puts them on that lane **fitted to their steps** (2 bars: 32). It catches when Y
is let go. It works just after stopping too. SELECT + B puts back what the lane had, its FIT, cut and
synth voice with it (the catch's file stays in `catches`).

**Hold Y to choose what it catches**; the line at the top says it, e.g. `CATCH THE LAST 2 BARS OF THE MIX`:

| Hold Y + | Does |
| --- | --- |
| LEFT / RIGHT | **1, 2 or 4 bars** (the ends stop) |
| UP / DOWN | **THE MIX** (everything, as it was heard), or **one track alone**, 1 to the last (the ends stop; hold it to run through them) |

The stick does the same, one choice a push. Let go of Y after choosing and nothing is caught; tap it
to catch. The choice stays until you change it (it is not saved with the song).

- **Fewer bars than asked**: since Play only 2 whole bars have gone by, so 4 asked gives 2, and the
  line says `CAUGHT ONLY 2 BARS`. With no whole bar at all (the first bar, or after playing by hand) it
  takes that many bars' worth of the sound up to now.
- **Twenty seconds at most**, the longest recording: 4 bars fit down to 48 BPM; at 40 BPM, 3.
- **One track alone**: what that track puts out after its own effects and level, **muted or not, with
  no soloing**: a muted bass can be caught while the rest plays on. Not its pan, and not what it sends
  to the buses. The handheld starts remembering a track when you choose it, so its bars count from
  then: choose, let a bar or more go by, then tap Y. Before a whole bar of it has gone by nothing is
  caught, and the line says `NO WHOLE BAR OF 3 BASS YET: LET ONE GO BY`.
- **A catch is a stereo file** (two channels, 16-bit, 48 kHz), left and right as they were heard, always: even one with
  nothing off the middle (both sides the same) stays two channels.

**L3 (the stick pressed in) is Record.** (One channel: the input is taken as one.) With a USB microphone or audio
interface plugged into the USB-C port: L3 on a lane starts it waiting for sound, so there is no silence
on the front. L3 again stops it, on any lane or box and on the KIT stop; it
stops by itself at twenty seconds. Silence
on the end is trimmed, a quiet take is brought up, and it is saved as
`rec 1.wav`, `rec 2.wav`... in `samples/recorded` and put on the lane. The sampler has the same
button. Not tried on the handheld yet: it depends on the firmware seeing the
USB device, which `apotheca.log` reports at startup ("audio inputs").

**FIT** stretches the recording, at the same pitch, to last that many steps
at the song's tempo. Change the tempo and it is fitted again, a quarter of a
second after the tempo stops moving. The work is done ahead of time on
another thread and swapped in when ready, so it never costs the sound
anything while playing. Until it is ready the lane plays what it had.
**A tap of A on FIT** picks the length for you: the bars the recording (as
EDIT cuts it) lasts at the tempo (the scene's own, if it has one), rounded to 1, 2 or 4 bars of the scene's
meter (or 1, 2, 3, 4, 6, 8 or 12 steps for a short one, those under a bar). Hold A + up / down still
moves it one stop at a time. Nothing happens on the built-in drum or a synth
voice.

**The tempo from a loop: hold A + right (or left) on FIT.** The other way
round: the song's tempo is set so the recording (as EDIT cuts it) fills 1, 2
or 4 bars of the scene's meter, the nearest to the tempo now first (either
way: a loop already at the song's tempo with FIT OFF keeps the tempo and
gets FIT), as a whole number between 40 and 240. Again with A held: **right** doubles the
bars (a faster tempo), **left** halves them. FIT goes to those bars with it,
so the loop plays as it is and stays in time if the tempo moves later. The
line at the top says TEMPO 123: IT FILLS 2 BARS. **One step of undo, the
tempo with it** (SELECT + B puts the tempo and FIT back; no other change of
tempo is undone). A scene with its own tempo still plays at its own.
Nothing happens on the built-in drum or a synth voice.

- WAV files of 8, 16, 24 or 32 bits or 32-bit float, at 4 kHz to 192 kHz,
  with 1 to 8 channels, played at 48 kHz. **A sound plays as its file is**: a
  stereo file (two channels) in stereo, each side to its own; a mono file as
  one sound in the middle. A file of 3 to 8 channels is mixed into one. EDIT's
  MONO mixes a stereo one into one for that lane.
- **PAN on a stereo sound is a balance**: turned one way, the other side is
  turned down (to nothing at the end) and the side it turns to comes up a
  little (3 dB at the end), as a mono sound's does. So a stereo sound with
  nothing on its left, panned hard left, is silent. The slices, FIT, step
  effects, CHOKE and THROW work on both sides alike (THROW sends both sides
  mixed into one, as a bus is fed one sound).
- **A stereo recording takes twice the memory** of a mono one of the same
  length.
- **Twenty seconds** of each is used; a longer file is cut there, with a short fade so it does not click.
- The song file keeps each lane's file by name and each hit's start. If the
  file is not on the card, the lane plays its drum and says so (FILE NOT
  FOUND. THE DRUM PLAYS.).
- The stretching is done by **Signalsmith Stretch** (MIT licence, in
  `third_party/signalsmith`). A recording too short for it, under about a
  tenth of a second, is done by a simpler method of our own
  (`app/stretch.hpp` says how both are used).

## PATTERN, a synth

![The piano roll](manual/notes.png)

A piano roll on its side. The keys run across the top, laid out as a
keyboard is, two octaves at a time (L1 zooms: one, two or three). The bar runs down the screen, step 1
at the top. A note is as tall as it is long, and filled across as far as it
is loud; holding A shapes it the way it is drawn.

| Gesture | Does |
| --- | --- |
| Stick or D-pad left / right | Along the keys (they scroll) |
| Stick or D-pad up / down | Through the bar |
| A | Place a note, one step long |
| Hold A, left / right | Level |
| Hold A, **stick** up / down | Length, freely: the note's end follows the stick to any point in a step |
| Hold A, **D-pad** up / down | Length by whole steps: the end goes to the next step line, or the one before |
| Hold A, **L2 / R2** | Nudge: the note a tenth of a step early (L2) or late (R2), up to half a step. It sits a little above or below its line. |
| Two notes in one step | 32nd notes of different pitches (a ratchet repeats the one): place both on the step, hold **A** on the later and press **R2** five times, to half a step late. It plays exactly halfway to the next step. Drums the same: hold **A** on the hit, **R2** five times |
| Hold A, **Y** | **CHANCE**: the note plays 100, 75, 50 or 25% of the times round, and round again, as a drum hit's. On a chord, each key rolls on its own, so a chord thins out. Said, and drawn as a ghost with its edge kept. A is held first so Y does not pick a chord instead. |
| Hold A, **R1 / L1** | **CONDITION**: the note (or chord) plays only on some passes: ALWAYS, 1:2, 2:2, 1:4 ... 4:4, FILL, -FILL, round the ends, as a drum hit's (see "Conditional trigs"). Said, and spelled in the strip. A chord plays whole or not at all. |
| B | Delete the note under the cursor |
| X | Hear the key, the note or the chord **for as long as X is held** (a tap: a moment), and over the song while it plays. A key the song plays too stays held while X is; letting X go leaves the song's own note playing. ACID plays one note at a time, so its song's next note takes the key from X. On an empty key, while the song plays with PLAY + RECORD on, it writes what it plays (on a note or a chord it only listens) |
| Hold R1 and drag | Paint a note on every step crossed (the first move paints: let go unmoved it is a tap instead, clearing the set below) |
| Hold B and drag | Delete every note (or chord) the cursor crosses |
| **Hold X on a note**, left / right | **RATCHET**: the note played 2 to 8 times inside its first step |
| **Hold X on a note**, up / down | **GLIDE**: up is one length longer, down one shorter, down to OFF. The note slides in from the note before it |
| **Hold X on a note**, A | **THROW**: the note goes to ECHO, to SPACE, to both; off |
| **Hold X on a note**, L1 / R1 | **GLIDE FROM**, for the whole track: which key of a chord its glides come from. R1 is the next of TOP, PAIRED, NEAREST, RANDOM; L1 the one before. It stops at each end |
| **Hold X on a note**, B | **Empty** what X shows: RATCHET, GLIDE and THROW go off. The note stays, its level, length and nudge as they were (the track's GLIDE FROM too). One step of undo. Let go of X and B deletes, as ever |
| **Hold R1 on a note or a chord** and move | **Carry it anywhere in the cell**, whole: its length, level and effects go with it. R1 on any key of a chord, on any of its steps, takes the whole chord (loose notes go one at a time). **D-pad:** a key or a step a press (with a SCALE on, a note goes to the scale's next key). **Stick:** the same, twice as fast, both ways at once (a diagonal goes across and along). **L1 held:** left / right an octave (the stick one octave a push). It goes over the bar lines into the cell's other bars (the screen follows it), and over a note or chord in its way to the next free place. It stops at the keyboard's ends and at the cell's start and end, with all of it inside: nothing is cut. **Let go: it is there. B with R1 still held puts it back** where it was. |
| **R1 tapped** (let go unmoved) on a note or a chord | **Select it**: one tap at a time, notes and chords together (again: back out). Each tap says how many (2 SELECTED); the set wears brass edges. **Hold R1 on one of them and move: the whole set goes, rigid** (a chord in it goes whole too; with a SCALE on, the grabbed one leads to the scale's next key and the rest follow by the same step). Refused whole where any of it would not fit or falls off (a note on the last step goes nowhere down). Let go: it is there, the set clears; B with R1 still held puts every one back. One step of undo moves the whole set back. Tap R1 on empty to clear the set (it paints nothing: A places single notes, as ever). |
| L1 | Zoom: a tap goes closer (2 octaves, 1, then round to 3). Only a tap: anything done while L1 is held, a stick move included, zooms nothing |
| Hold L1, up / down | The bar before or after, round the ends (through the FILL, once there is one), from anywhere on the grid |
| Hold L1, left / right | The cell's count, more or fewer (1, 2, 4 or 8, as the SONG screen's hold A). One step of undo |
| **TEMPO** (up from step 1 of bar 1, as up from the top lane on the drum grid) | The top bar's tempo, outlined. **Left** is BARS; down is the grid again, up comes round to the bottom of the cell. **A tapped in time sets it** (from the second tap: the beat of the last five taps; a pause of two seconds starts again). **Hold A, up / down**: a beat a minute; **left / right**: ten at a time; **the stick** up / down: freely, fast. The same as the drum grid's tempo; no step of undo (SELECT + B does not put a tempo back). **Hold Y, up / down**: the song's swing, as the drum grid's (see "FEEL"); **left / right**: this track's divide (see "Clock divide") |
| BARS (left of TEMPO) | **Hold A, left / right**: the bar before or after, round the ends. **Hold A, up / down**: the cell's count, more or fewer (1, 2, 4 or 8, as the SONG screen's hold A). One step of undo. **Tap Y**: the dice for every note's and chord's effects. Right is TEMPO again; down is the grid, up comes round to the bottom of the cell |
| Hold L1, R1 / A | **Copy** the bar on screen (let go of R1 unmoved) / **paste** it over the bar on screen (see "Copy a bar, paste it on another"). The tap's zoom does not happen as well |
| Hold L1, Y | **The FILL**: made as a copy of the bar on screen and shown; on it, off and on; from another bar, gone to (see "A FILL: one bar for the scene's last time round"). No chord is picked or placed, and the tap's zoom does not happen |
| X on the BARS stop | **LOCK mode** on and off: a knob's value dialed a step at a time (see "Locks: a knob's value, a step at a time") |

A note runs at most to the end of the bar, or to the next note on that key.
It can be as short as a tenth of a step. The engine lets go of each note on
its own sample, not on a step line.

**A note under a held chord still shows.** A note written where a chord (or a
longer note) is already sounding on the same key is drawn on top of it,
narrower, with a dark edge: a note inside a note.

## Note effects

Hold **X** on a note. The D-pad or the stick sets what the note does besides
play, one click per push. The strip at the bottom shows the values.

| Effect | Does | On a chord |
| --- | --- | --- |
| **RATCHET** (left / right) | The note 2 to 8 times, evenly, inside its first step. Each is let go just before the next. The last is held for the rest of the note. | Yes: the whole chord repeats. It is one of a chord's seven effects (see "Chord effects") |
| **GLIDE** (up = longer, down = shorter) | The note starts at the pitch of the note before it and slides to its own. How long the slide takes is the setting: OFF, 1/4 STEP, 1/2 STEP, 1 STEP, 2 STEPS or FULL. | Yes: each key slides, each from its own (see "Chord effects") |
| **THROW** (A) | The track is sent in full to ECHO, SPACE or both for as long as the note lasts (see "THROW" under PATTERN, drums). A foot at the note's end: on the left for ECHO, the right for SPACE. | Yes: the whole chord |
| **Dice** (Y) | Rolls a ratchet, a glide of some length, or both. Always something, and never what it was. THROW and CHANCE are left as they are. | Rolls among the chord's seven |
| **Empty** (B) | RATCHET, GLIDE and THROW off; the note stays. One step of undo. | All seven and THROW off |

- A note with an effect carries a mark, so it can be told from a plain one.
- **On a chord the directions are shared out differently**: up / down pick
  one of seven effects, left / right set it. See "Chord effects".
- With both set, only the first of the ratchet glides.
- A note too short for its ratchet plays as many as fit.
- **Let go of X with the stick still pushed and the cursor waits** for the
  stick to come back to the middle, so it does not run off the note. (The
  drum grid does the same, as do the knobs' MODs.)
- Kept in the song, undone by SELECT + B, gone with the note.

### FEEL: a track played by a hand

**Every note of a synth track can be humanised, live**, as a drum lane's FEEL
(see "FEEL: a lane played by a hand"). Nothing is written into the notes. Every
time round they land a little differently. A note on a main beat (steps 1, 5,
9, 13) moves half as much in time and level, so the beat stays put.

It is set on SONG: **hold A on the track's head, then R1**, the mixer card's
FEEL page (see "The mixer: a track's LEVEL and PAN"). The card names them
TIME, LEVEL and LENGTHS.

| Setting | At 100% |
| --- | --- |
| **HUMAN TIME** | Each note up to 12 ms early or late (6 ms on a main beat) |
| **HUMAN LEVEL** | Each note up to 15% louder or quieter (7.5% on a main beat) |
| **LENGTHS** | Each note let go sooner, down to half; never longer |

- **Chords on the track take it too**, each of the three it has at OFF itself.
  A chord's own HUMAN TIME, HUMAN LEVEL or LENGTHS wins for that one (see
  "Chord effects").
- It is the track's, in every scene. A new track plays plain. Hearing a note
  with X is always plain.
- **Play from the top is the same performance again.** A bounce rolls it
  afresh: each is a TAKE (see Bouncing).
- The song's very first note cannot come before the top: it lands on it.
- A note moved in time still ends where it was written to end, as a chord's
  key does: early, a little longer; late, a little shorter.
- Kept in the song (`trackfeel TIME LEVEL LENGTHS`, left out at OFF), undone by
  SELECT + B, kept by a duplicated track. A kit has none: its lanes have their own.
- **Nobody has listened to this yet.** The tests measure where each note lands
  and how loud.

**GLIDE, in full.** You set it on the note you slide *to*.

| Thing | How it works |
| --- | --- |
| Which note it slides from | The last note the track began before this one, on any key. After a chord (or any notes that began together), **GLIDE FROM** says which of its keys: see below. |
| The lengths | In steps, so they follow the tempo. **FULL** takes as long as it has been since the note it slides from began: a slow slide between two notes far apart, a quick one between two close together. |
| The line on the roll | A slanted purple line. It starts on the key the note slides from and ends at the note's start. Its height is the slide's length. The slide itself is heard from the note's start on. |
| A slide over more than one bar | FULL from a note bars back: the line is in every bar it crosses, from the bar its source note is in to the bar of its own note. |
| Into step 1 | The note slides from the last note of the loop. Its line is at the foot of the bar before (the same bar, in a one-bar cell), running off the bottom. |
| A key off the side of the roll | The line runs off that side. |
| Nothing to slide from | The first note after pressing play, and a note on the same key as the one before: no slide, no line. The corner mark stays. |
| Notes that begin together | None slides from another of them. Each slides from the note before them all. |
| With a ratchet | The slide is over before the second piece: at most 85% of the first piece, however long it is set. |
| The strip | With X held: GLIDE and its length, and the track's GLIDE FROM where NUDGE stands otherwise. Without: the length under GLIDE, or "x3 GLIDE" beside a ratchet. |
| Old songs | A glide that was ON is 1/2 STEP, which is what it was. On Phazed it was 92 ms at any tempo; it is now half a step there too. |

**GLIDE FROM: which key of a chord a glide comes from.** A setting of the
**track**, not of a note. Hold **X** on any note; **R1** is the next, **L1**
the one before. Every line on the roll moves at once.

"Moment" below: notes that begin together (a chord, or loose notes on one
step). A single note after a single note is the same under every type.

| Type | Each gliding note comes from | 4 keys, then 2 notes | 2 keys, then 4 notes |
| --- | --- | --- | --- |
| **TOP** | The highest key of the moment before. What it always did. | Both from the top key | All four from the upper key |
| **PAIRED** | Its opposite number, by pitch order: lowest from lowest, highest from highest, those between spread evenly. One note alone: from the top. | Bottom from bottom, top from top | Lower two from the lower key, upper two from the upper |
| **NEAREST** | The key nearest in pitch. A tie: the higher. Its own key: no slide. | Each from whichever key is closest | The same |
| **RANDOM** | A key of the moment before, rolled each time it plays. Play from the top gives the same rolls again. | Each from any of the four | Each from either |

| Thing | How it works |
| --- | --- |
| PAIRED counts every note of the moment | A chord's keys too, gliding or not. So a bass note under a chord comes from the bottom of the chord before, a melody note over it from the top. |
| FULL | As long as it has been since that moment began, whichever of its keys is picked. |
| RANDOM on the roll | The lines are as they are the first time the scene plays after Play. Later times round roll anew. |
| The strip, X held | GLIDE FROM and its value: dim while this note has no glide, brass when it is not TOP. |
| The dice | Leave it alone. It is the track's. |
| Undo | Takes it back, as a step of its own (SELECT + B). |
| In the song file | `glidefrom 1` (PAIRED), `2` (NEAREST), `3` (RANDOM), on a line of the track's own. Nothing at TOP. |
| Not on a chord | X held on a chord shows the chord's six effects; L1 / R1 there are as they were. |
| A known oddity | PAIRED, two notes under half a millisecond apart with a step line between them: the first is taken as a note alone (from the top). |

### DICE: melody dice

**A synth track's notes can have their keys rolled, live.** Write the rhythm;
each step the track plays moves its notes up or down by a roll, in the song's
KEY and SCALE (the SET page), around the keys written. Nothing is written into
the notes.

It is set on SONG: **hold A on the track's head, then R1 twice**, the mixer
card's DICE page (see "The mixer: a track's LEVEL and PAN").

| Setting | Values | Does |
| --- | --- | --- |
| **SPREAD** | OFF, 10, 25, 50, 75, 100% | How far a note goes. **OFF: the dice are off**, every note as written. 10: mostly as written, now and then a key either side. 50: anywhere within an octave either way, mostly near. 75: anywhere, about evenly. 100: only an octave down or an octave up, nothing between. |
| **BIAS** | DOWN 100, 50, 25, MIDDLE, UP 25, 50, 100 | Where the notes lean: DOWN lower, UP higher. |
| **STEPS** | ALL 12, SCALE, 5 NOTES, 3 NOTES, 2 NOTES, ROOT | Which keys a note may land on (below). SCALE is the usual. |
| **DEJA VU** | OFF, 10, 25, LOOP, 75, 100% | OFF: a new roll every step. **LOOP (50%): the last LENGTH rolls go round, the same every time.** Under it, now and then a new roll comes into the loop (fewer, nearer LOOP); over it, the loop is played out of order (more, nearer 100). |
| **LENGTH** | 1, 2, 3, 4, 5, 6, 8, 10, 12, 16 | How many steps with notes the loop is. 8 is the usual. |

| STEPS | Lets in (from the song's KEY) | In C MAJOR |
| --- | --- | --- |
| ALL 12 | every key, in the scale or not | all twelve |
| SCALE | the scale's keys | C D E F G A B |
| 5 NOTES | its pentatonic (a minor scale's: the minor pentatonic) | C D E G A |
| 3 NOTES | its triad: the root, the third, the fifth | C E G |
| 2 NOTES | the root and the fifth | C G |
| ROOT | the root | C |

With SCALE at CHROMATIC, SCALE lets in all twelve and the others are as in a
major scale on KEY.

- **One roll a step.** Every note the step begins moves by the same number of
  keys let in, so **a chord moves as one**: C E G under 3 NOTES, one up, is
  E G C. A written key that is not let in goes first to the nearest that is.
- **A step with no notes rolls nothing**: LENGTH 8 is the next eight steps that
  play notes.
- A glide, a ratchet, an arpeggio and CHANCE all go with the moved key. Notes
  played by hand, and a note heard with X, are as written.
- **The first turn gives the track a roll of its own**: two tracks turned on
  apart play apart. **Y on the page is a new roll.** A duplicated track keeps
  its source's, so the two play the same notes; a track moved (one put in or
  deleted before it) plays as it did.
- **Play from the top plays the same notes again.** A bounce rolls afresh: each
  is a TAKE (see Bouncing).
- Kept in the song (`notedice SPREAD BIAS STEPS DEJAVU LENGTH ROLL`, left out
  when all are usual), undone by SELECT + B. Not in a preset (it is the playing,
  not the sound). A track made a kit loses it; another synth keeps it.
- **Nobody has listened to this yet.** The tests check which keys play, when,
  and that a loop goes round.

## Chords

![Placing a chord on the roll](manual/chords.png)

Y is the chord button. Chords come from the song's chord pack.

| Gesture | Does |
| --- | --- |
| Hold Y | The pack's chords appear along the bottom; the one in hand sounds |
| ...left / right | The next chord (stick or D-pad, either) |
| ...up / down | Inversion: the bottom note goes up an octave, or the top one comes down |
| ...L1 / R1 | Another pack |
| ...L2 / R2 | **Half or twice as long**: 1, 2, 4, 8 or 16 steps (from a length between two, the next one that way). The box above the bar says it, and where it does not fit here: CHORD 16 STEPS: 3 FIT. It goes when you pick another chord, inversion or pack, so the chords are not hidden |
| ...X | Hear it, for as long as X is held (a tap: a moment), over the song too |
| Let go of Y | The chord lands at the cursor, and the cursor moves on past it |
| ...B first | Nothing lands |

So a tap of Y places the chord in hand again; hold, flick, let go places a
different one.

**A chord stays a chord**: one block, with one level, one length and its
name. Chords never overlap in time.

- Cursor on one of its notes: hold A to set the level and length of the
  whole chord, B to delete it.
- Cursor anywhere in its steps: hold Y to swap it for another chord in
  place. **B while Y is held puts it back as it was** when Y went down
  (its chord, inversion and length, and the pack), so chords can be tried
  on it safely. **A while Y is held breaks it into loose notes** instead.
  L2 / R2
  while Y is held halve or double the chord's own length, up to the next
  chord or the end of the cell.
- A new chord is as long as the last one you set: with hold A, or with
  L2 / R2 while Y is held.

**Twenty packs come with the program**, all in C (nobody has heard the
thirteen added on 2026-11-17; their notes are checked by the tests):

| Pack | Chords | For |
| --- | --- | --- |
| Plain C | 13 | the plain chords of C major |
| Afterglow | 12 | warm major, sixths and upper extensions, a few borrowed from minor |
| Delta | 18 | blues: every chord a seventh, the twelve-bar, 9ths, 13ths, the sharp nine, a minor blues |
| Elegy | 23 | minor and harmonic minor: the major five, the diminished seventh, the lament, the line cliche |
| Ember | 17 | phrygian: the flat second over the tonic, the Spanish turn |
| Glass | 10 | clear pentatonic fragments, mostly three voices |
| Haze | 15 | ambient: close seconds, suspended stacks, chords over a held C |
| Hearth | 17 | folk: open triads voiced as a guitar holds them |
| Hollow | 17 | dark: minor-major sevenths, augmented and diminished, minor chords a tritone away |
| Horizon | 19 | cinematic: wide fifths, the rising six-three-seven, chords a third away |
| Luminous | 7 | bright lydian |
| Moonlit | 7 | dorian minor |
| Revival | 18 | gospel: walk-ups through diminished chords, the four over the five, the flat six |
| Skyline | 22 | city pop: the four-five-three-six road, major sevenths, secondary dominants |
| Smoke | 23 | jazz: two-five-ones with 9ths and 13ths, altered dominants, the tritone substitute |
| Stone | 15 | fourths: chords stacked in fourths, the modal eleventh |
| Strobe | 15 | deep house stabs: close minor sevenths, ninths and elevenths |
| Tidal | 12 | flowing mixolydian |
| Velvet | 18 | neo-soul: minor ninths and elevenths, lush major sevenths |
| Weightless | 8 | suspended and quartal |

They are built into the program, so an update over WiFi brings them. More are
JSON files in the form Shapetaker's Transmutation reads, in a `chords` folder
beside the program (`assets/chords` in this repository holds the ones that
ship). Drop a file in and it shows up; one with the name of a pack that ships
takes its place. What is read from a pack is listed at the top of
`app/chords.hpp`. A song file stores each chord whole, so a song still plays
on a device without its pack.
A bar holds 64 notes, chords' notes included, and 16 chords.

## Chord effects

**A chord that sounds played by a hand, or an arpeggio.** Hold **X** on any
note of a chord. **Up / down picks the effect, left / right sets it**, one
click per push, stick or D-pad. The strip lists six at a time and marks the
one picked; past LEVEL it scrolls to LENGTHS. X + A is still THROW, X + Y
still the dice, X + L1 / R1 still GLIDE FROM. **X + B empties them**: all
seven back to OFF (ORDER to UP) and THROW off, the chord kept as it is
otherwise. One step of undo.

| Effect | Values | Does |
| --- | --- | --- |
| **RATCHET** | OFF, x2 ... x8 | The whole chord that many times inside its first step, as before |
| **GLIDE** | OFF, 1/4 STEP, 1/2 STEP, 1 STEP, 2 STEPS, FULL | Each key slides to its pitch, as a note's glide does. Which key each slides from is the track's GLIDE FROM: TOP every key from the top key before, the others each from its own |
| **STRUM** | OFF, STRUM, WIDE STRUM | The notes start one after another: 9 ms apart, or 26 ms. The first is on the chord's own moment, the rest land late. Each is held to the chord's end |
| | 1/4 STEP, 1/2 STEP, 1 STEP | **An arpeggio**: one note at a time, that far apart, round and round the chord's notes until the chord ends |
| **ORDER** | UP, DOWN, UP-DOWN, RANDOM | Which way STRUM runs. Does nothing with STRUM off (the strip shows it dim) |
| **HUMAN TIME** | OFF, 10, 25, 50, 75, 100% | Each note starts a little early or late. At 100%: up to 12 ms either way |
| **HUMAN LEVEL** | the same | Each note a little louder or quieter. At 100%: up to 15% of its level either way |
| **LENGTHS** | the same | Each note is let go a little sooner. At 100%: down to half. Never longer, so nothing runs into the next chord |

**The track's FEEL** (the mixer card's FEEL page, R1 with A held on the track's head on SONG: see "FEEL: a track played by a hand"
under Note effects) plays under a chord's HUMAN TIME, HUMAN LEVEL and LENGTHS:
**a chord with one of them at OFF takes the track's**; one it has set itself
wins. The track's is half as much on a main beat; a chord's own never is.

**Random means fresh every time the chord plays.** No two times round the
loop are alike. But pressing play from the top gives the same performance
again. A bounce is a TAKE of its own: the rolls made afresh (see Bouncing).

How the effects meet each other, and the edges:

| Thing | What happens |
| --- | --- |
| A strum on a short chord | The strum never takes more than half the chord's length. A shorter chord is strummed faster |
| STRUM with RATCHET | Every piece of the ratchet is strummed (within half of the piece) |
| RATCHET with any of the others | Every key plays as many hits as the plain chord does, every time. LENGTHS lets the **last** hit go sooner; the hits before it are as they always are |
| An arpeggio with RATCHET | The ratchet is not played. It is kept, and the strip shows it dim |
| An arpeggio past the chord's end | It never goes past. It goes round again through the notes until the chord ends; the last note is cut there |
| UP-DOWN on a strum | Up on one chord, down on the next, as a hand goes. Play starts with up |
| UP-DOWN on an arpeggio | Up, then back down, without playing the top or bottom twice |
| RANDOM on an arpeggio | A fresh order each time round the notes. With three notes or more, never the same note twice running |
| HUMAN TIME, early | The engine looks one step ahead, so a note really can come before the beat. **The song's very first chord cannot**: its early notes land on the first sample |
| HUMAN TIME in an arpeggio | A note never moves more than a quarter of the way to the next, so the order holds |
| HUMAN TIME and the next chord | A note that comes early can start up to 12 ms before the chord before it has ended |
| THROW | The send is open from the chord's first note to the chord's end, strummed or not, however short LENGTHS leaves the notes |
| GLIDE on the chord | Each key slides for the length set, from GLIDE FROM's pick at its own moment (strummed keys from later in the moment too). An arpeggio's notes each slide the same way |
| GLIDE after the chord | A gliding note after it still slides from the chord's keys as written (which one: the track's GLIDE FROM; TOP is its top key), counted from the chord's own moment, as the roll draws it. A strum does not change that |
| X (hear) | Plays the chord plain, all at once, for as long as X is held, over the song too. The effects are heard when the song plays |
| Swap (hold Y) | The new chord keeps the effects |
| Break into notes (hold Y, A) | The loose notes keep the ratchet, the glide and the THROW. **They keep nothing of the other five**: a strum belongs to a chord |
| Move (hold R1), copy, NEXT SCENE, undo | The effects go with the chord |
| The mark | A light corner at the top of **one** key: the chord's lowest, the one under its name. A ratchet's lines are on that key too, once, not on every key. Where the name sits on that key (a chord on step 1, or nudged early) both go on the next key, so nothing is written over the name. THROW's foot is on every key. A ratchet that is not played (an arpeggio) is not drawn. GLIDE's purple corner is on every key instead of the light one, and each key's line slides in from the note before, as a note's |
| Changed while the song plays | The change is heard the next time the chord plays, and that time has each note once. An arpeggio stops at once if its chord is deleted, moved or made a plain chord |
| A bounce | The song is played once, so nothing of its first chord sounds at its end (live, going round, HUMAN TIME's early notes do come just before the bar line) |
| The dice (X + Y) | Always something, never what it was. A strum about half the time, an arpeggio about one roll in seven, a glide about two rolls in five; human amounts only 10 or 25%; an arpeggio is never given a ratchet |

In the song file a chord's effects are one line after it, left out when none
is set: `chordplay STEP STRUM ORDER TIME LEVEL LENGTHS`. A program from
before chord effects skips the line and plays the chord plain.

## INST, a synth

![A synth's panel](manual/phazed.png)

MAIN: folder, preset, eight macros and ADVANCED. Phazed's macros are TONE,
MOTION, ATTACK, RELEASE, DETUNE, VIBRATO, CHORUS, OCTAVE. JAX-EP's are
CUTOFF, RESO, ENV, TUNE, MIX, LFO, ATTACK, RELEASE. FM-6's are BRIGHT,
FEEDBACK, ATTACK, DECAY, RELEASE, DETUNE, LFO, PITCH ENV. PHYSIC's are TONE, POSITION,
DECAY, MATERIAL, STRETCH, RELEASE, DICE, OCTAVE. MORPH's are POSITION, MIX,
CUTOFF, RESO, ENV POS, ENV CUT, DETUNE, RELEASE. Hold A + stick turns the one under
the cursor; B puts a macro back in the middle. **On FOLDER and PRESET, B with A
still held puts back the sound you started from** (its settings, macros and the
effects a whole preset brought), however many you stepped through. On PRESET, R1 saves the sound
as one of your own and hold B deletes one of your own ("Presets", above). Each macro has a small picture
of what it does and a colour for its kind (teal: the sound's colour; purple:
movement and width; cream: time), and stays dim until it is turned. Macros bend the sound and
leave the preset as it was made. A new preset is played at once when the
song is stopped. **X plays the sound for as long as it is held**, on every
stop and page (a tap: a moment), and over the song while it plays.

Phazed's DETUNE tunes the sound's second line (oscillator) up to a semitone
sharp or flat. A sound with only one line is given a copy of that line as
soon as DETUNE leaves the middle, so the macro does something on every
preset. Two things follow from the copy: notes that are sounding at that
moment fade out once, and such a sound then plays four notes at a time
instead of eight.

Phazed's 65 presets are in seven folders (Keys, Bass, Brass & Leads, Strings &
Pads, Bells & Plucks, Organs, Drums & FX). **72 more, in twelve folders of their
own, are each a whole track sound** (the synth with its effects, sends and
MODs: "Presets" above): STAGE KEYS (a tine piano through tremolo, a worn
digital piano, a clav through a wah), DEEP BASS, LEADS, PADS, PLUCKS, BELLS,
DRONES and TEXTURES, six each; then 24 more: SYNTHWAVE, LO-FI (keys and
pads off a worn tape), ARPS and CHIP (squares and noise with the bits cut
down), six each. Each starts from one of the 65 and bends it.
Nobody has heard them yet; each was measured to play at a sane level, not
clip, end its tail and have every MOD change the sound (`presets_test
--heard-phazed`).

ADVANCED: every setting. Phazed has nine pages (the sound, each line, and
each line's volume, wave and pitch envelopes drawn out). JAX-EP has
five (DCO-1, DCO-2, VCF, VCA and envelope, LFO and chorus). FM-6 has eight
(the voice and its LFO, one for each operator, the pitch envelope: see FM-6,
above). PHYSIC has five (SOUND, RING, PLAY, DICE, BODY: see PHYSIC, above). L1 and
R1 turn the pages; B goes back to MAIN. **The cursor keeps its place** as a page
turns (the same row and box, or the nearest the page has): on FM-6 the same
knob of the next operator. **A on ADVANCED comes back to the page and box the
track was last on** (each track its own; the first time, page 1). Another
track of the same synth picked while the pages are up shows its own page and
box, never the last one's. The place is not kept in the song.

JAX-EP is a virtual analog synth modeled after a popular DCO synth, and its
pages are that synth's panel:

- **A knob reads as a dial, 0.0 to 10.0**, in tenths, on the handheld and on
  the designer page. A switch reads by its positions (RANGE 16', 8', 4'; WAVE
  SAW, PULSE, SQUARE; CROSS MOD OFF, SYNC, METAL).
- **A macro reads -100 to +100.** At +0 the setting is as the preset has it;
  below, it slides down to 0.0; above, up to 10.0.
- **Its 32 presets are two folders, BANK A and BANK B, sixteen each**: the
  sounds the synth it is modeled after came with, in their order (String I,
  String II, Organ I ... Planet, Jet). On FOLDER, hold A and press up or down
  to go from one bank to the other. A new JAX-EP track starts on the first.
  After them, presets that hold a track sound (effects, sends, MODs: "Presets"
  above), **142 in sixteen folders of their own**: PADS (Warm Pad, then pads that
  breathe, shimmer and bloom), STRINGS, BRASS, BASS (subs, an accented resonant
  line, sync growls, a dub sub), LEAD (single lines: sync, fuzz, vowels, a breath),
  KEYS (metal pianos, a rotor organ, a wah clavinet), PLUCK, SEQUENCE (for
  sixteenths: STEPPERS that accent, re-tune a synced DCO-2, pan and gate),
  SYNC & METAL (the two CROSS MODs), ATMOS (whistling noise, a worn radio, a
  haunted organ), CLASSIC 80S and MOVING (a MOD is most of the sound), then
  ORGAN and BELLS (eight each: drawbar, pipe and combo organs on the GATE;
  METAL and SYNC rings), then STABS and DRONES (eight each: chord hits through
  a dub echo, a wah or a stutter; slow drones of two DCOs beating). The first 110 have at least one MOD each. Ten to try first: Tidal Pad, Bowed Sync, Acid Line,
  Dub Sub, Sync Scream, Suitcase Keys, Berlin Bass, Night Wind, Haunted Organ,
  Interval Walk. Nobody has heard them yet; each was measured to play at a
  sane level, never reach the VCA's clip (at full velocity too), end its tail
  and move its MODs (the synth's plan in `docs/plans`, "The second set of presets").
- **MAIN says 1983 BOOKLET, SPEEDS GUESSED beside PRESET.** The presets'
  settings are from a booklet of that year that prints each knob's value;
  they may not be the machine's own memory. And every time and rate in this
  synth (envelope times, LFO rate and delay, the chorus's sweep, where the
  filter's cutoff sits, how loud each step of LEVEL is) is a guess until it
  is measured from recordings. So a preset has the right settings and
  guessed speeds. One of your own presets says nothing.
  - **Twelve of them hold a guess of their own**: the booklet draws PULSE and
    SQUARE alike, told apart only by the angle of a knob (Organ II, both
    E. Pianos, Clavi, Vibraphone, Celesta, Flute, Oboe, Distortion Guitar,
    Sync Sweep, Funky Clavi, Planet). Pulsar's CROSS MOD is read as METAL.
  - **The filter's range and the loudness were set from the presets**
    (2026-11-15). CUTOFF 0 to 10 is 50 Hz to 20 kHz at middle C, placed so
    Organ I's filter sings the key played: it is in tune with the other
    tracks now. (At middle C the top of the knob, 8.7 to 10, is one sound:
    the filter is as open as it goes.) LEVEL follows the knob straight:
    LEVEL 5 is half as loud as LEVEL 10 (6 dB down), LEVEL 2.5 a quarter.
    The bank is about as loud as PHAZED's presets, and every one of the 32
    can be heard.
  - **No preset distorts as written.** LEVEL 10 with an ordinary wave is
    the full clean level. Only a wave over full there (the filter ringing
    hard, the macros turned up) bends a little, as too high a LEVEL does on
    the synth it is modeled after. Six keys of E. Piano I, the loudest,
    come out of the synth at about one and a half times full scale (the
    track's usual level takes it under).
  - **RESONANCE keeps the low end and sings only at the top** (2026-11-16).
    Turned up, it used to take a bass note down by about 14 dB and sing a
    loud whistle from 8.7 on. Now a bass note loses 4 to 5 dB at most, the
    filter starts to sing at 9.6, and at 10 it sings a round sine about as
    loud as the note's own lowest part, on the cutoff at any height. A preset
    with RESONANCE up has more low end than before (Harpsichord about 7 dB
    louder); those whose sound is the singing (Organ I, Voice, Pulsar) are
    1.5 dB quieter.
  - **A JAX-EP track saved by an older build loads as it was saved, and
    may sound different.** From builds 0.504 to 0.514: a sound at LEVEL 4
    or under is within 2 dB of what it was; higher LEVELs are quieter and
    clean (LEVEL 6 about 4 dB, LEVEL 8 about 10 dB before the old
    distortion, which is gone); E. Piano I and Voice no longer distort.
    From build 0.502 or earlier: brighter, and most sounds about 12 dB
    louder.
- **The number beside PRESET is the preset's place in its folder**: 7 / 16
  in BANK B is the booklet's B7. Your own presets are counted among
  themselves (every synth counts this way).
- **VELOCITY and BRILLIANCE (last page) belong to the track**, not to the
  preset: picking a preset leaves them as set.

How fast the drum grid moves is set in one place, `Feel` in
`app/pattern_screen.hpp`.

Keyboard stand-ins:

| Handheld | Key | | Handheld | Key |
| --- | --- | --- | --- | --- |
| D-pad | Arrow keys | | L1 / R1 | Q / W |
| A | X | | L2 / R2 | 1 / 2 |
| B | Z | | START | Return |
| X | S | | SELECT | Backspace |
| Y | A | | MENU | Tab |
| The stick | I J K L | | (quit, desk only) | Esc |

The button code lives in `app/input.hpp`. Nothing else in the app may read a
key or a gamepad button directly.
