# The iPhone

The plan: `docs/plans/iphone-plan.md`. The owner's calls (2026-12-02): layout **B** (the handheld's screen at 2.5x
and a side panel in the extra width; C, two screens, later as a setting), 12 tracks, TestFlight first.

## The look

Built on the desk (batch 0, the shared half). Nothing of it has been seen on a phone yet: only the desk's stills.

### Drawing at a scale (`app/draw_scale.hpp`)

The screens keep their 640 x 480 numbers. The few calls that put pixels down go through `scaled::`: `fillRect`,
`fillRects`, `drawRect`, `line` (and `ui::fill` / `ui::outline` call them); the letters scale in `text.cpp`.
`scaled::gPlace` says where the drawing goes: its scale and where its (0, 0) is in real pixels. main.cpp sets it
between the parts of a frame (the screen, then the panel).

- **At scale 1 with no move every call is SDL's own call**, with the same numbers. The handheld, the port, every
  still and every test draw what they drew before. Checked three ways: (1) all 402 stills of `tests/stills.hpp` were
  drawn in-process, with the engine rendered on the drawing thread so they are the same every run, by the old
  library and the new one, at LARGE in BROWN, XL in LATTE and SMALL in SOLARIZED: all 1206 the same to the pixel
  but the SET page's BUILD number (the old copy had no git); (2) `phone_test` draws 13 screens at scale 1 MOVED
  (through the scaled path) and holds each to the plain picture moved; (3) the full suite.
- **Why not `SDL_RenderSetScale`** (tried on this desk, SDL 2.30, the software renderer): it cuts a scaled box's x
  and its width each to a whole number, so six 1-wide boxes side by side at 2.5 come out `####.####.####.`, a seam
  every fifth pixel; and a slanted line is drawn as one 2 x 2 box a logical pixel, broken stairs with gaps.
- **An edge goes to floor(edge x scale + 0.5)**: a box covers the real pixels between its two edges, so boxes side
  by side meet with no seam and no overlap (a shade laid over its neighbours never doubles). A 16 wide box is 40.
- **A thin line (1 wide, a fill or a line along an axis) is 3 pixels at 2.5x** wherever it falls (`thinPixels`, the
  scale rounded up). By its edges it would be 2 or 3 by turns, and a grid's lines would not match. 3, not 2: a thin
  line never comes out thinner than the space between its two edges, so shapes built of lines side by side (the top
  bar's arrows, the play mark) close with no gap; at 2 they would show stripes. And 3 keeps the weight of the letters
  beside it (the face's strokes come out 3 to 4 real pixels). On the 16 Pro 3 pixels are 0.17 mm; the handheld's one
  pixel is 0.13 mm.
- **A slanted line** (the scopes, waves, the dials' needles, icons) is drawn at the real pixels, from the middle of
  its first logical pixel to the middle of its last, 3 thick: smooth, not stairs.
- **Two of SDL's own habits are kept** so the moved picture matches: a fill of width or height 0 or less draws a
  hairline (a meter at nothing shows one on the handheld), and a line of no length draws nothing (the top bar's
  arrows' tips).
- **The letters are made at their size times the scale** (`Font::load(..., scale)`, `Fonts::scale`): the sheet
  doubles from 512 x 256 until they fit. Where a letter sits and its sheet are real
  pixels; how far the pen moves is logical, so every width a screen measures is the same at any scale (within a
  quarter of a pixel over a line: `phone_test`). The 1's flag (this face's 1 is a bare stroke) is drawn as the
  handheld's: n logical pixels down to the left from the top of the stem, as thick as the stem.
- What does not get sharper: the art drawn pixel by pixel at 640 x 480 (a dial's ring is a ring of 1 x 1 fills, the
  drum grid's dots) is the handheld's picture made bigger, crisp at its edges but in steps. Each such piece could
  draw itself at the real pixels later; none is done.

### The canvas (`app/phone_layout.hpp`)

`CanvasFrame` is the canvas's size, the scale, where the screen's (0, 0) is, and the panel's place and logical size.
`handheldFrame()` is 640 x 480 with no panel; `phoneFrame(islandLeft)` the 16 Pro held sideways:

| | Real pixels | Why |
| --- | --- | --- |
| Canvas | 2622 x 1206 | the 16 Pro's screen, sideways |
| Scale | 2.5 | the owner's call: the screen 1600 x 1200, 3.5 in wide (the RG40XXV's is 3.2) |
| Screen | x 150, y 3 | 150 clear of the Dynamic Island's edge; 3 over and under |
| Gap | 10 | between the screen and the panel (4 logical) |
| Panel | x 1760, 750 x 1200 (300 x 480 logical) | ends 112 from the far edge: clear of the rounded corners |

Turned round (`--phone-right`, the island on the right) it mirrors: the panel at x 112, the screen at x 872. The
iOS shell picks one from the phone's orientation (the platform half).

**The home bar**: at 2.5x the screen is 1200 of the 1206 rows, so nothing can keep 60 pixels clear of it at the
foot; it sits over the hints bar's middle. The iOS shell should hide it (`prefersHomeIndicatorAutoHidden`, and defer
the edge gestures): with a controller in hand nothing touches there.

Only main.cpp knows the frame: `--phone` / `--phone-right` pick it; the window, the still's surface and SDL's
logical size are the canvas's; `drawFrame` (side_panel.hpp) draws a frame (on the handheld's: `app.draw` and
nothing else). No `kScreenW` in the screens changed.

### The side panel (`app/side_panel.hpp`)

Beside the screen, 300 x 480 logical, at the screen's scale, in the theme's ten colours and the app's font:

- **LEVELS**: a cell a track, four to a row (three rows hold twelve), each 68 x 53 logical: 170 x 132 real, 57 x 44
  points, Apple's size for a finger (`phone_test` holds it). In a cell: the track's number and name (SONG's short
  name where the whole one does not fit), its mixer LEVEL as a bar (a dim mark at 0 DB), and what it sounds now as
  a brass meter under it. The track up is outlined and lit in the cursor's colour; a muted one is dim. The heading
  says the track up's name and level.
- **SCOPE**: the track up's newest sound, SIGNAL's own samples (`Engine::readScope`, the 256 newest), bent as the
  screen's SIGNAL line is.
- **SONG**: scenes down, tracks across, as SONG draws them. A cell with something in it is lit (`line`), the cell
  playing purple with its scene outlined, the scene and track up outlined in the cursor's colour, the scenes'
  numbers at the left. Nine rows at twelve tracks and more with fewer parts; `firstScene` keeps the scene up and,
  while playing, the one playing in sight.

**The audio thread is not touched.** The meters are `Engine::trackPeak` (an atomic a track, written once a block);
the scope is the screen's own scope tap. Nothing new on the audio thread.

**It says so to the redraw**: a meter falls 36 dB a second from its last peak (a peak is one block of sound; it
would flicker), so it moves by itself. `SidePanel::readouts` gives each meter's height in its pixels; the redraw
compares them each pass (`Readouts::panel`, stir `kStirPanel`, only with a panel: `Redraw::watchPanel`). The scope
and the cell playing were already stirs (`kStirScope`, `kStirPlace`). `phone_test` holds the rule to the picture as
idle_test does for the screen: a drum hit by hand with the song stopped and another track up, so the meter alone
moves; every pass drawn, every pass left out shows the last picture; and without `kStirPanel` a pass goes wrong.
(It is not in idle_test's own session: that one draws the 640 x 480 screen only.)

**What it costs** (`phone_test --measure`, this desk, software drawing, the 12-track mixer): the screen 2.5 ms at
1x and 17 ms at 2.5x (the fills are 6.25 times the pixels); the panel 9 ms; its readouts 0.2 microseconds. Only
drawn when the redraw wants a picture. On the phone the drawing is SDL on Metal (the GPU), where fills cost next to
nothing: to be timed there (batch 1).

### Touch on the panel (owner, 2026-12-02)

The panel is new, so it has no handheld habits to keep: **it is touched**. The 640 x 480 screen stays the buttons'
(a finger on it is passed over). `SidePanel::handle` takes SDL's events: a finger (its 0..1 place times the canvas)
or the mouse's left button (canvas pixels: SDL's logical size scales it), so the desk can drive it; the mouse SDL
makes from a finger (`SDL_TOUCH_MOUSEID`) is passed over, or one touch would act twice. One finger at a time. Real
pixels go back to the panel's logical ones through the scale (`scaled::logicalX`). main.cpp hands it each event: one
line.

- **LEVELS are faders.** A finger down on a track's cell and moved sideways sets its LEVEL, a dB every 5 logical
  pixels (46 dB across 230: 575 real, 3.2 cm), wherever the finger goes once down, held to the mixer's -40 to +6.
  It is the mixer's own value (`Session::setMix`), so the FX MIX line and the mixer card agree. **One step of undo a
  drag** (`beginHeldUndoStep` / `endHeldUndoStep`, as the step editor's pen). **WRITE on and the song playing**, each
  dB is written into the LEVEL lane (`Session::recordMix`, as the mixer card's turn). **A double tap** (two taps,
  each moved under 4 logical, the second within 350 ms of the first) is 0 DB, its own step of undo. A single tap does
  nothing. While held the cell and the heading are brass (the house's held cursor) and the heading names that track.
- **An open automation lane is drawn by a finger.** While the step editor is open on the screen (a tap of A on a
  knob: `App::openLane`, FX's or a synth's), the panel shows that lane large: its name, the cell's bars (the one
  shown lit), the bar's sixteen steps as columns (a written step purple, as the screen draws automation, brass while
  a finger draws; an empty one a dim line at the knob's value), the cursor's step, the step playing, and the value
  under the cursor in words. A finger down on the steps draws: x is the step, y the value (the top full). Every step
  between two moves is written, the values in a line, so a quick stroke leaves no gaps; a stroke that wanders out
  keeps drawing at the room's edge; a choice's step goes to the choice under the finger. It goes through the
  editor's own write (`AutoEditor::strokeBegin / strokeTo / strokeEnd`): the engine, a frozen track refused, and
  **one step of undo a stroke**. The cursor goes with the finger. A lane closed under a stroke (a button on the
  screen) ends it.
- **Targets**: each level cell is 170 x 132 real pixels, Apple's 44 points or more both ways. The lane's steps are 17
  logical (42 real, 14 points) wide: under 44, but they are drawn through, not tapped.

**Seen only on the desk**: with the mouse and synthetic finger events (`phone_test`: a drag, its ends, undo a drag at
a time, a double tap and two slow taps, the mouse, the mouse SDL makes from a finger, a finger on the screen, WRITE;
a quick stroke's every step, its line, undo, a stroke off the edge, one from outside, the lane closed mid-stroke).
No finger has touched it on a phone.

### The stills

`--phone` (or `--phone-right`) with any `--view`: a 2622 x 1206 still. Kept in `docs/plans/iphone/`:
`phone-ptrn.png` (the drum grid), `phone-song-latte.png` (SONG on LATTE, a light theme), `phone-fx-xl.png`
(FX at XL), `phone-mixer-12.png` (twelve tracks: the panel at its fullest), `phone-fader.png` (a finger dragging
track 2's LEVEL, held mid-drag: `--view song --phone --finger 2042,138,2142,138`), `phone-lane.png` (the step editor
open on Phazed's TONE, a finger mid-stroke drawing it: `--view auto-lane --phone --finger 1901,378,2326,953`).
`--finger X,Y,X2,Y2` puts a finger down at X,Y (real pixels) on the first pass, moves it to X2,Y2 on the next, and
holds it there.
