# The phone's hardware look and hardware gestures: the plan

Planned 2026-12-03. Built since: H1 to H6, on the desk (how each was built: `docs/dev/ios.md`; H5's and H6's "as built" below). H7 needs the phone.

**The answer:** the phone gets a faceplate (a real material, baked once into a texture), a bezel round the screen,
screws, printed legends, lamps that glow, and controls that move like parts: **a switch is held, then pushed; a
fader's cap is grabbed and never jumps; a tap acts only on a button.** The Taptic Engine gives the clicks. The
handheld does not change at all.

The owner (2026-12-03): "I always want to strive to make everything look and feel like hardware ... make things
more textured, make the gestures feel more real (a click and hold for a switch that you then push up or down, no
single click to toggle) ... I think it's like the refined older sibling to Apotheca on the handheld, which is
limited on purpose."

## 0. What stays the same

- **The handheld.** Its look is settled (CLAUDE.md). Everything here draws only when the frame has a panel
  (`CanvasFrame::panel`). The handheld's frame keeps its one line, `screen()`, and every still stays the same
  to the pixel (the 402-still check from batch 0 is rerun each batch).
- **The 640 x 480 screen.** Drawn as now, at 2.5x. The new look goes round it and over the side panel; the only
  thing drawn over the screen is the glass (section 1.2, an open question).
- **The layout.** `phoneFrame()`'s numbers and the side panel's parts (LEVELS, SCOPE, SONG, the lane) keep their
  places and sizes. The hardware dresses them; it does not move them.
- **The theme's ten names** (`ui.hpp`, `screens.md`). **A material is grain times a name**: the leather is a grey
  grain multiplied by `bg`; brass is `kBrass`; nickel and steel are mixes of `dim` and `text`; ivory is `text`
  toward `brass`; the wood is `bg` toward `brass`. No colour has numbers of its own. A light theme gets a light
  material (see `hw-true-size.png`, A on LATTE).
- **Text checked at XL.** Fixed legends are drawn from the app's font at the chosen text size into the faceplate;
  the readout windows are sized for XL.
- **The buttons.** The Backbone's buttons do exactly what they do now. The screen stays theirs: a finger on the
  screen is passed over, as today. Touch is only on the panel, and everything touch does there has a button route
  already (the mixer card for LEVEL, the step editor for a lane, SEL + X for WRITE, START for play).
- **The knob layers** (another batch, in progress): VCV-style knobs as PNG layers made from the Shapetaker SVGs,
  loaded with stb_image, anti-aliased rings. This plan uses that loader for every part drawn from art (caps,
  screws, the bar selector) and does not redo it.
- **No VCV Rack code.** The Shapetaker *art* is licensed to Apotheca by the owner (the leather, the knob and
  switch SVGs). The motion and gesture rules below are written fresh in Apotheca's own headers, from the notes in
  the shapetaker repo's `docs/dev/widgets.md`, not copied.

## 1. Materials

The mockups show three directions, each on the real Simulator screen (`demo-song`):

| | Picture | The surface | Hardware | Legends |
| --- | --- | --- | --- | --- |
| **A. Leather and brass** | `iphone/hw-a-leather.png` | the Shapetaker leather (`panel_background.png`), its grain times `bg` | brass bezel, brass slotted screws, bakelite caps with a brass line, label tape for names | printed cream |
| **B. Anodised metal** | `iphone/hw-b-metal.png` | brushed aluminium, anodised in the theme (`panel2` toward `line`), a soft band of sheen | a bright chamfer round the screen, steel hex screws, machined caps | laser-etched |
| **C. Painted steel, wood cheeks** | `iphone/hw-c-steel-wood.png` | wrinkle-finish paint, with a wood cheek at each end (the island's and the far one) | a nickel bezel, ivory caps and name plates, jewel lamps | screen-printed |

Also: `iphone/hw-true-size.png` (the panel at the phone's own size, twelve tracks, all three and A on LATTE) and
`iphone/hw-switch-stages.png` (section 2.1). The scripts that drew them: `iphone/hw-mocks/` (Python and PIL).

**Recommended: A.** It is the Shapetaker family's own skin, so the phone reads as the owner's modules' sibling,
and the leather is already licensed and measured (2048 x 3238; its mean colour is BROWN's `bg` to within 2).
B is the cleanest at small sizes. C has the most character and the most to get wrong (the wood).

### 1.1 What each part is

- **The faceplate.** One surface under the panel and the two margins. Light from the **upper left**, as the
  Shapetaker prototype draws it (`LIGHT_A`); it stays upper left when the phone is turned round (a room's light
  does not turn with the phone). Shadows fall down and right, 4 to 6 real pixels, soft.
- **The bezel.** **Only the sides have room**: the screen is 1200 of the canvas's 1206 rows (3 over and 3 under),
  so a bezel can be 16 to 18 real pixels on the left (in the island's margin) and on the right (the 10-pixel gap
  and the panel's inset), and a hairline top and bottom, where the phone's own edge is the frame. A full bezel
  needs a smaller scale (open question 7).
- **Screws.** Four, two in the island's margin and two beyond the panel, clear of the rounded corners (the corner
  is about 165 pixels round). Drawn from art, at a slight angle each, as screws land.
- **Legends.** Words that never change (LEVELS, SCOPE, SONG, ON, OFF) are part of the faceplate: printed or
  etched. **Words that change live behind glass**: the heading's track and level, SCENE 1 OF 3, and the track
  names (on label tape in A, a glass strip in B, an ivory plate in C) sit in small windows cut into the panel.
- **Lamps and LEDs.** A lens: unlit it is dark glass in its colour; lit, a bright lens and a glow. **The glow
  screens, it does not add** (the Nocturne lesson: adding turns everything white). On a light theme a glow
  cannot brighten the surface much, so a lamp there carries by its lens: checked on LATTE in the stills.
  - The track up: its cell's edge is a **light pipe**, lit in the cursor's colour (brass while a finger holds it).
  - A meter: a row of twelve lenses under the fader, `brass`, the last one `stop`.
  - The SONG map: one lens a cell: dim warm for a cell with something in it, `purple` lit for the one playing,
    a `teal` ring for the cursor.
  - The SCOPE: a window with a faint graticule; the trace with a phosphor glow.
- **The glass over the screen.** A faint diagonal sheen (3.5%) and a shade 10 to 14 pixels in from the top and
  left edges, where the bezel would shadow it. It touches the screen's pixels, so it must pass the XL and light
  theme checks; open question 6.

### 1.2 What it costs per frame

The phone draws with SDL on Metal (the GPU). Fills and texture copies cost next to nothing there; the rule is to
**bake what never moves once, and draw only the moving parts each frame**.

| Part | Drawn | Cost |
| --- | --- | --- |
| The faceplate: material, bezel, screws, fixed legends, every shadow that never moves | **once**, into one 2622 x 1206 texture (12.6 MB on the GPU), again when the theme, the text size or the way round changes | a bake of about 3 million pixels on the CPU, a few ms (to time on the phone); per frame one textured copy |
| The material's grain | shipped as a grey PNG (the leather: a crop of the Shapetaker tile, about 1 MB) | nothing per frame |
| The screen | as now; **in batch H6, into its own 1600 x 1200 texture**, redrawn only when the screen's redraw wants it | per frame one copy, so the panel can move at 120 Hz without redrawing the screen |
| The glass | one blended quad over the screen | one copy |
| The panel's moving parts: 12 caps, 144 meter lenses, up to 108 map lenses, the light pipes, the trace, the readouts' words | each frame the panel is drawn | a few hundred small quads, under 1 ms on the GPU (to time) |
| Glows | pre-drawn sprites, tinted by the lamp's name (`SDL_SetTextureColorMod`), plain alpha blending | one quad a lamp |

The desk's software renderer (stills, tests) is slower: the panel took 9 ms there already (`ios.md`). Stills are
not timed; the desk is only the check that the picture is right. **Plain alpha blending only**, no custom blend
modes, so the desk's stills and the phone's Metal draw the same picture.

## 2. Gestures: one standard a kind

The house keeps one standard per kind of gesture (CLAUDE.md, "The buttons' standards"). The phone's touch gets
the same. **The first rule: a plain tap never changes a switch, a fader, a knob or a selector.** Only a button
acts on a tap, because a real button does.

| Kind | Grab | Move | Let go | A tap | A double tap | What the finger feels |
| --- | --- | --- | --- | --- | --- | --- |
| **Switch** | down and still (within 4 logical) for **150 ms**: the switch is in hand | push up or down; the lever follows to the middle, **past half the throw (12 points) it snaps over** | before the middle: it springs back, nothing changes | nothing; the lever stirs and settles | nothing | a light tick at the grab, a firm click at the throw |
| **Fader** | down anywhere on the track's cell: the cap lifts; **it never jumps to the finger** | sideways, 5 logical a dB (as built), relative to where the cap was | it stays | nothing (as built) | the usual value, 0 DB (as built: owner, 2026-12-02) | a detent at 0 DB (the cap also holds there for 3 more logical of travel), a bump at -40 and +6 |
| **Knob** | down on the knob | up and down: up is more, a whole sweep in 200 points; **move the finger sideways away from the knob, past 40 points, for a quarter of the speed** (the fine move) | it stays | nothing | the usual value (B's job on the handheld) | a tick a step on a stepped value; on a smooth one, ticks at the usual value and the ends only |
| **Selector** (the Shapetaker bar selector, the plugin's only selector style) | down on the cap | up and down, **a stop every 24 points** | it stays | nothing | nothing | a click a stop, a bump at the end |
| **Button** (with travel) | down: **it acts on the way down**, as the Backbone's own keys do; held as long as the finger is | | it rises | presses | two presses | a light tap down, a softer one up |
| **Lane** (drawing automation; as built) | down on the steps | draws | ends the stroke, one step of undo | writes one step | | a tick as a stroke starts; none a step (too many) |

- **Why the switch waits 150 ms.** A thumb sweeping across the panel must not throw anything. A finger that moves
  before it is held is a swipe and does nothing. This is the touch form of the Shapetaker rule for switches:
  "bare clicks do nothing; the value only changes via click-hold-drag" (`DragOnlySvgSwitch`).
- **Hit areas are 44 points or more**, whatever the part draws: the switch's nut is 15 points across, its touch
  area 44 x 60; a selector's cap is 27, its area 44 x 44.
- **The finger owns what it holds.** If a button changes the same value mid-hold (the mixer card, automation
  playing), the change takes effect and the drag carries on from the new value, so nothing jumps.
- **The Backbone's buttons are untouched.** Touch is extra. A switch on the panel and its button route are the
  same action through the same `Session` call (WRITE: `SEL + X` or the switch), with the same undo.
- **Selectors keep the owner's rejected designs out**: no chicken-head, no fluted skirt under a hub-and-arm, no
  flat drawing, no cream index line; the small black dot behind the bar's tip stays (shapetaker `widgets.md`).

The switch's stages, drawn: `iphone/hw-switch-stages.png` (rest, held, half-thrown, thrown, and a tap).

### 2.1 Where the rules live

`app/touch_gesture.hpp`, **with no SDL in it**: one small struct a kind (`SwitchGesture`, `FaderGesture`,
`KnobGesture`, `SelectorGesture`, `ButtonGesture`), each fed Down, Move and Up with a logical place and the time,
each giving back what changed and a list of **cues** (`Grab`, `Detent`, `Throw`, `EndStop`, `Press`, `Release`).
The side panel turns the cues into haptics and the changes into `Session` calls. The fader's drag that is in
`SidePanel::touch` now moves into it unchanged (its tests keep passing).

## 3. Haptics

Through `app/platform.hpp`, one call, **nothing on the handheld or a desk**:

```cpp
enum class Feel { Grab, Detent, Throw, EndStop, Press, Release };
void feel(Feel what); // the phone's Taptic Engine; does nothing elsewhere
```

- On the phone (`app/ios/ios_platform.mm`): UIKit's feedback generators: `UISelectionFeedbackGenerator` for a
  detent, `UIImpactFeedbackGenerator` light for a grab and a press, rigid for a throw, medium for an end stop;
  `prepare()` on every finger down so the first click is not late. Called on the main thread, where SDL's loop
  runs on iOS. **Never from the audio thread.**
- At most one detent every 25 ms (the engine merges faster ones into mush).
- iOS's own Settings > Sounds & Haptics > System Haptics turns them all off; UIKit obeys it by itself.
- **Felt through the Backbone**: the phone sits in the controller's grip, so the clicks reach the hands damped.
  Only the owner's hands can say if they are strong enough (open question 8).
- Tests: the gesture headers' cues are the test; `feel()` itself is a line of Objective-C, checked by hand.

## 4. Motion

Everything that moves by itself **says so to the redraw** (house rule, `screens.md`): a new stir, `kStirMotion`
(the next free bit), and each moving part's drawn position in `SidePanel::readouts`, so `phone_test` can hold
"a pass left out shows the last picture" for every one of them, as it does for the meters now. While nothing
moves the phone draws nothing (120 Hz only while something moves).

| What | How it moves | Numbers |
| --- | --- | --- |
| A switch's throw | follows the finger to the middle, then an over-centre snap | snap 40 ms; springs back in 80 ms if let go short |
| A fader's cap, moved by anything but the finger (a button, undo, automation playing) | **a motor: one speed, braking by the distance left, lands exactly, no overshoot; the first value seen is adopted, not travelled to** (the owner's motorised fader rules) | the whole throw in about 280 ms, a tenth in 50 ms |
| A cap grabbed | lifts: its shadow grows | 60 ms |
| A button | down at once; up | up in 50 ms |
| A lamp | an incandescent warm-up and fade | 35 ms up, 180 ms down (Tessellation's lamps) |
| A selector's bar | turns to the next stop | 60 ms, with the click |

`app/motion.hpp`, with no SDL: the motor, the snap and the lamp as pure functions of time, tested for: lands
exactly, never overshoots, adopts the first value, a lamp under fast changes holds its light.

## 5. The order to build it

Small batches, each with its tests, each ending with the handheld's stills unchanged to the pixel, `ctest -R
phone`, mutants on the new headers (the house standard) and the CI Simulator's screenshots.

1. **H1, the gestures, no pixels.** `touch_gesture.hpp` and its test, mutation-tested; the fader's drag moved
   into it; `platform::feel` (empty on the desk, UIKit on the phone). `--finger` learns a hold time so a still
   can show a held switch.
2. **H2, the motion.** `motion.hpp` and its test; `kStirMotion`; every moving part in `readouts`; `phone_test`'s
   left-out-pass check for each.
3. **H3, the faceplate.** The chosen material baked into a texture from a grey grain PNG and the theme's names;
   the bezel, screws, fixed legends; rebuilt on theme, text size, the way round. Stills in all ten themes and at
   XL. Timed on the desk.
4. **H4, the panel's parts dressed.** Fader cells (slot, cap, lens meter, light pipe), the scope's window, the
   SONG map's lenses, the readout windows; on the knob layers' PNG loader. Stills, the light-theme check.
5. **H5, the first switches and buttons** (the owner picks which: open question 2), each through the same
   `Session` call as its button route, with its undo.
   **As built (2026-12-03)**: PLAY is START itself, WRITE is `App::toggleWrite` (SEL + X's), each mute is
   `Session::setMuted` (Y's); the SCOPE's MASTER and INPUT are new (no key had them). A strip at the panel's foot,
   a mute in each LEVEL cell's foot. New questions for the owner: the map shows 4 scenes at nine to twelve tracks
   (was 9), and a mute's room is 20 points tall, under Apple's 44 (it is a hold, so a near miss does nothing).
   Details: `docs/dev/ios.md`, "The panel's controls".
6. **H6, the glass and the screen's own texture.** The screen redrawn only when its redraw wants it, so the panel
   moves at 120 Hz on its own. Timed on the phone (the help card's figures, until SPEED TEST runs there).
   **As built (2026-12-04)**: `app/screen_texture.hpp`. The screen (1600 x 1200) is drawn into its own texture when
   `Redraw::screenWanted()` says so (the frame's rule without the panel's own stirs, `kStirPanel` and `kStirMotion`);
   each frame is the faceplate's copy, one copy of the screen and the panel. The faceplate's pixels under the screen
   are copied in first, so the texture path is the straight picture to the pixel. **The glass is baked into the
   screen's texture** each time the screen is drawn, not laid as a quad every frame: the mock's numbers (a shade 30% at
   the left edge falling over 14 real pixels, 20% at the top over 10, toward the theme's darkest name; a sheen 3.15%
   toward its lightest on the diagonal), each one constant in `glass::` (question 6 still open). Not done: **the pass
   is still 16 ms**, so the panel moves at 60 Hz without the screen's cost, not 120 (question 11); **not timed on a
   phone**, only on the desk. A finger dragging a fader still redraws the screen (the LEVEL is on it too). Details:
   `docs/dev/ios.md`, "The screen's own texture and the glass".
7. **H7, on the phone, in the owner's hands.** The hold time, the throw, the haptics' strength through the
   Backbone. Only the owner can say these are right.

## 6. Open questions for the owner

**Decided (owner, 2026-12-03): material A, the Shapetaker leather and brass.** **And the panel's switches and buttons (H5): a PLAY / STOP button, a WRITE (record) switch with a red lamp, a SCOPE
source selector (track, master, input), and a mute switch under each LEVEL fader** (owner, 2026-12-03). The rest below is still open.

1. **Which material: A, B or C**, or a mix (A's leather with B's bezel, say)? Recommended: A.
2. **Which switches and buttons does the panel get?** The mockups' strip (PLAY, a WRITE switch, a SCOPE
   selector) is an example of each kind, not a decision. None is needed for the rest of this plan.
3. **Fader: the whole cell is the handle** (as built, faster) **or the cap only** ("grab the cap", stricter)?
   Recommended: the whole cell; either way it never jumps.
4. **Keep the double tap** for the usual value on faders and knobs? It is not a toggle, but it is not hardware
   either.
5. **The numbers**: a switch's hold 150 ms and throw 12 points; a selector's 24 points a stop (Rack's 50 pixels
   a stop is about 70 points on the phone: too far for a thumb).
6. **The glass over the screen**: faint (as mocked), fainter, or none?
7. **The bezel**: at 2.5x it only fits at the sides. A whole bezel needs the screen at about 2.45x (15 pixels
   over and under). Recommended: keep 2.5x, your call of 2026-12-02.
8. **Haptics**: on always (iOS's own switch still turns them off), or a HAPTICS row on SET (phone only; it needs
   an icon)? And are they strong enough through the Backbone?
9. **Light themes**: the material follows the theme (pale leather on LATTE, as mocked), **or the faceplate stays
   dark in every theme** and only the screen and the lamps take the theme? Hardware is one colour; the theme rule
   says the ten names colour everything.
10. **The Shapetaker headers** (`fader_motor.hpp`, `collar.hpp`) are your own code and SDK-free. Copy them in
    under your licence, or write the same rules fresh (the default in this plan)?
11. **120 Hz** (H6): the screen is now kept while only the panel moves, but main.cpp's pass is still 16 ms, so the
    panel moves at 60 frames a second. Go to an 8 ms pass on the phone while only the panel moves (more battery
    while a meter falls), or keep 60?

## What the mockups are not

- The **waveforms, meter levels and held states** are made up to show every part lit; the screen is the real
  Simulator still. The LATTE crops sit beside a BROWN screen (only the panel was redrawn).
- The **strip of controls** at the panel's foot is a proposal (question 2); with three tracks the space above it
  is empty in the real layout too.
- The **1's flag** is drawn as the app draws it; the PIL font has no hinting, so small letters are softer than
  the app's.
- Nothing was drawn on a phone. **Not seen on the 16 Pro, not felt, not timed.**
