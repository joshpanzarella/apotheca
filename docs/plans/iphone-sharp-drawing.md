# iPhone: every graphic sharp (audit and plan, 2026-12-03)

The owner (2026-12-03): "I don't think any graphic should be pixelated on the iPhone version. The screen is way too
nice for that."

**Status (2026-12-04): batches 1 to 8 are done** (one commit each; what was made, the defaults taken for open
questions 2 to 5 and how scale 1 was held: `docs/dev/ios.md`, "Every graphic sharp"). Batches 1 to 5 on 2026-12-03;
6, 7 and 8 on 2026-12-04, asked for by the owner. Where the build differs from the plan below:

- **Batch 6**: `rectFor` keeps a small mark's size as `ceil` (never a seam; at most one pixel over a box that starts
  at its right edge), not `round`; the seam check in `phone_test` holds exactly past `kMarkMost` and "no seam, at most
  one pixel over" below it. Dashes and scan lines go through one helper, `fillAtPitch`, which fits as many as the 1x
  run's span holds at the whole pitch and centres them. The FX pictures' meter cells are shared out in real pixels.
- **Batch 7** answers open question 5 by following the phone: the canvas is built from the renderer's output size
  (`phoneFrameFor`), the 16 Pro's being `phoneFrame()` exactly; the scale is rounded down to 0.25. Not the linear
  hint: nothing is stretched any more. **The device check (the output size logged on a phone, a crop) is not done:
  nothing has been seen on a phone.**
- **Batch 8**: the level bars (`fillSpan`), the 1's flag and SONG's drum dots. The FX screen's meter column and the
  5 x 5 markers stay boxes.
- **SONG's cell dots, again (2026-12-04)**: batch 8 drew each as a disc at its step's own fraction of a pixel. At
  2.5 a dot is 5.6 real pixels across, so where it fell decided its picture: 6 wide here, 7 there, each blurred to its
  own side, and a row read as smeared, not sharp. Now `smooth::dot` puts each disc's middle on the middle of the real
  pixel its place falls in: every dot one picture (`sharp_test`, `testDots` and the twelve-track SONG's dots;
  `docs/plans/iphone/phone-song-dots.png`, before and after). An empty cell stays blank.

**The answer: text, the dials, the faceplate and every plain box are already sharp. Five kinds of drawing are not,
and each is one shared helper or one small family of call sites.** In order of how many places one fix covers:

| # | What is pixelated | Fix in | Places it covers |
| --- | --- | --- | --- |
| 1 | Slanted lines: icons, scopes, LFO and envelope lines | `scaled::line` (+ a float polyline) | 7 call sites; the 43 icons on every macro box and FX dial; every SIGNAL line |
| 2 | Curves built of 1-logical columns | `curve()` in fx_picture.cpp, `ModScreen::drawPicture` | 17 effect pictures, 3 MOD pictures |
| 3 | Shapes built of 1-wide rows: triangles, arrows, corners, the pads' marks, the die | a new `smooth::polygon`, one branch a site | about 12 sites, but the top bar and the hints bar are on every screen |
| 4 | Waveforms as 1-logical bars | `ui::wavePicture` and three own loops | the kit, sampler, slices, EDIT, CLOUD, the wavetable picture |
| 5 | Small marks 7 or 8 pixels by where they fall; dotted and dashed rhythms | `scaled::rectFor` | every mark 3 logical wide or tall |

The worst crops, 1:1 and enlarged: `docs/plans/iphone/sharp-audit.png`.

**Bad news first, found on the way: the handheld build is broken on main.** `smooth_draw.cpp` (`SDL_Vertex`,
`SDL_RenderGeometry`) and `knob_art.cpp` (`SDL_SetTextureScaleMode`) do not compile against the handheld's SDL 2.0.10
(`scripts/build-handheld.sh` sysroot; checked with `g++ -fsyntax-only` against its headers). Geometry came in SDL
2.0.18, scale modes in 2.0.12. The last port shipped (BUILD 1255) was built before the knob art (commit 2917d93), so
nothing on the device is affected yet; the next `scripts/build-handheld.sh` fails. **Batch 0 below fixes it, and every
later batch depends on it**, since every fix here uses the same calls.

**Seen only in desk stills** (`--phone`, the software renderer). Nothing here has been seen on a phone.

## How it was looked at

- Built `build-audit` at `-j3`; 30 `--phone` stills: song, song-mixer-12, song-end-loop, scenes, fx (BROWN and
  LATTE), fx-kind-eq, fx-kind-tremolo, fx-comp, fx-plate, fx-family-2 held, kit, kit-source held, slices,
  sampler-loop, notes, chords, pads, mod-lfo, auto-lane, fm6-wiring, phazed, cloud, clairaudient, acid, help, setup,
  setup-wifi, picker, add-track-phone. Every screen kind.
- Cropped at 1:1 and 4x to 8x (nearest), and measured runs of pixels where widths looked uneven.
- Read every place that puts pixels down: `draw_scale.cpp`, `smooth_draw.cpp`, `text.cpp`, `icons.cpp`, `ui.cpp`,
  `fx_picture.cpp` and each screen's `fill` / `scaled::line` calls.

## What is already sharp (leave it)

- **Text.** Letters are made at their size times 2.5 (`Font::load(..., scale)`) and copied 1:1, anti-aliased by
  stb_truetype. Each letter's place is rounded to a whole real pixel: fine. Only the 1's flag is a one-pixel staircase
  (`text.cpp:161`); at 3 to 6 real pixels it reads as a clean slant. Low.
- **The dials** (`drawDialAtScale`, the knob art, `smooth::arc/stroke/disc`).
- **The faceplate** (leather, bezel, screws: baked on the CPU with soft edges).
- **Plain boxes**: the drum grid's hits, cells, outlines, the cursor boxes, the SONG map, the automation lane's bars,
  the meters' cells, the panel's level bars. Edges land on whole real pixels and boxes side by side meet with no seam.
  A 2-thick outline is 8 pixels every side (measured on the FX cursor).
- **The WiFi page and the designer page** are HTML in the player's browser: sharp already. On the device the WiFi
  rows are boxes and text.
- **SDL's scale mode**: the only stretched textures are the knob art (linear, set) and the faceplate (bilinear, baked).
  The letter sheet is copied 1:1. No 1x picture of the screen is stretched.

## The findings, by shared helper

### 1. `scaled::line`, slanted (draw_scale.cpp:85) — the most places for one fix

**Now**: a slanted line is `thinPixels` (3) passes of `SDL_RenderDrawLine`, offset a pixel each. Each pass is a hard
one-pixel staircase; there is no partial pixel anywhere. The callers also round every point to a whole logical pixel
first, so a slow wave climbs in 2.5-pixel steps (sheet rows 4, 5, 8).

Who calls it:

- `drawIcon` (icons.cpp:147): every icon, **drawn twice, one logical pixel apart**, "one pixel is too faint at this
  size". At 2.5x the two 3-pixel passes overlap by half a pixel, so a **faded icon (alpha 110) gets a lighter band
  where they overlap** (sheet row 5, the FEEDBACK loop), and a slant comes out thinner than a level run (row 4).
- `scopeStrip` (ui.cpp:597), `scopeBox` (ui.cpp:619, also drawn twice), the side panel's SCOPE (side_panel.cpp:254),
  the wavetable line and the envelope (synth_screen.cpp:765, 1007), the slice view's line (pattern_slices.cpp:26),
  the top bar's arrows and play mark (ui.cpp:129, 164; see 3).

**Sharp**: above scale 1, `scaled::line` hands a slant to `smooth::stroke` (a quad with a one-pixel feathered edge,
already built for the dials). Add **`scaled::polyline(const SDL_FPoint*, n, width)`** taking FLOAT logical points,
drawn as one triangle strip with round or mitred joins in one `SDL_RenderGeometry` call. Then:

- icons: one polyline a stroke, **2 logical wide, one pass** (no overlap, no doubled alpha), round joins;
- scopes: pass the sample's exact height (`scopeBent(sample) * half`, unrounded) and x at the real pixel, so the line
  is smooth in both directions; `scopeBox`'s second pass goes (width 2 does it).

**Work**: half a day for `polyline` and its test; an hour each for the callers. Along an axis `scaled::line` stays a
box (already sharp).

### 2. Curves as columns: `curve()` (fx_picture.cpp:69) and `ModScreen::drawPicture` (mod_screen.cpp:511)

**Now**: one column per logical pixel, `2 x (rise + 2)` logical, through `Ink` and `fillRects`. At 2.5x the curve is
a stack of 7-to-8-pixel boxes: stairs on every slope (sheet rows 6 and 7). The filled area under it has the same
stairs; NEON's afterglow is a second staircase. The VINTAGE grid's dots are 1-logical boxes every 3 logical: 3-pixel
squares at 7 or 8 pixel spacing, by turns.

**Sharp**: above scale 1, sample `fn(t)` once a REAL pixel column (`p.w * 2.5` points, about 1,000 for the big
picture), and draw:

- the line as `scaled::polyline`, 2 logical wide;
- the area under as one triangle strip from the curve to `floor` (no feather needed on the flat side);
- the afterglow as a second polyline, offset 3 logical;
- the VINTAGE dots at a real-pixel pitch (every 7 real pixels, 2 square) so they keep one rhythm.

The markers (`fill(... 6, 6 / 7, 7, kBrass)`, the "where it is set" squares) stay boxes, or become `smooth::disc`
(owner's call, open question 2). **Work**: a day for `curve()` (17 pictures follow at once) and half a day for the MOD
picture.

### 3. Shapes built of 1-wide rows or columns

**Now**: a triangle or corner is drawn a logical row at a time. Each 1-wide row is 3 real pixels thick at 2.5
logical-pixel steps, so rows overlap by half a pixel and the edge is a staircase of 2- and 3-pixel steps
(sheet rows 1, 2, 3, 11 to 14). The sites:

| Mark | Where | Seen on |
| --- | --- | --- |
| Top bar's L2 / R2 arrows | ui.cpp:125 | every screen |
| Play triangle | ui.cpp:164 | every screen |
| Hint key arrows (up, down, left, right) | ui.cpp:423 `drawKey` | most hint bars, the help card |
| The die (hints, "dice") | ui.cpp:440 `drawDie` | MOD, the roll, auto lanes |
| KIT's left / right arrows | kit_screen.cpp:968 | the kit |
| Song end's loop arrowhead | song_screen.cpp:1078 | SONG |
| A note's glide / playing corner, ACID's accent | note_screen.cpp:2111, 2137 | the roll |
| A slice hit's pitch arrow | pattern_slices.cpp:45 | slices |
| The eight pad marks (disc, ring, diamonds, triangle, star) | pad_screen.cpp:34 to 95 | PADS |

**Sharp**: add **`smooth::polygon(points, n, colour)`** (a convex fill, edges feathered one real pixel) and
`smooth::roundRect` (the die's body, its pips as `smooth::disc`). Each site keeps its 1x loop exactly and gains an
`if (scaled::gPlace.scale > 1.f)` branch with the same shape in logical floats, as `drawDial` does. The pad marks map
one to one: `disc` and `ringShape` to `smooth::disc` / `smooth::arc` (0 to 360), diamonds and the triangle to
`polygon`, the star to two polygons. **Work**: half a day for `polygon` and `roundRect`; an hour a site; a day all told.

### 4. Waveforms as bars: `ui::wavePicture` (ui.cpp:263) and its cousins

**Now**: one bar per peak (or per logical column), heights in whole logical pixels: a 2.5-pixel staircase along the
outline. Where `w / count` rounds down, dark seams show between bars (CLOUD's SOURCE, sheet row 10). Callers:
`sampler_screen.cpp:597`, `kit_screen.cpp:908` (KIT SOURCE), `edit_view.cpp:274` (EDIT); and the same idea in their
own loops: the kit's lane outlines (kit_screen.cpp:1111, sheet row 9), the slice view (pattern_slices.cpp:100), the
wavetable picture (synth_screen.cpp:694).

**Sharp**: above scale 1, draw the outline as one mirrored triangle strip: for each real-pixel column, the peak at
that x (interpolated between peaks), top and bottom, with the lit span (start to end) as a second strip in the lit
colour. **The data is too coarse for it**: a recording's outline is `kPeaks` 512 points (session_samples.cpp:34) and
the slice view is 512 logical wide, 1,280 real. Two ways:

- interpolate the 512 points (smooth, but a transient's spike is softened); or
- keep 2,048 points (8 KB a sound) and read every 4th at 1x, so the handheld picture is the same to the pixel.
  This touches `session_samples.cpp` (app, not engine). Open question 3.

**Work**: a day, plus half a day if the outline gets more points.

### 5. Small marks and rhythms: `scaled::rectFor` (draw_scale.cpp:24)

**Now**: a box's edges each go to `floor(edge x 2.5 + 0.5)`. That is right for boxes that tile, but a box an odd number
of logical pixels wide comes out 7 or 8 pixels (3 wide), 12 or 13 (5 wide), by where it falls. Measured: the drum
grid's START marks, the same 3 x 4 mark, are 7 pixels on one step and 8 on the next (sheet row 15). The same for the
die's pips (row 14), the dashed LOOP START mark (3 tall every 6: sampler_screen.cpp:602), `displayBox`'s scan lines
(1 tall every 3: ui.cpp:571) and the VINTAGE grid's dots. A row of equal marks then reads as uneven, and that reads as
jagged.

**Sharp**: in `rectFor`, a box 2 to 4 logical on a side keeps **its own width** (`round(w x scale)`) from its left
edge, instead of meeting its neighbour's edge. Small marks never tile, so no seam can open (the existing seam check in
`phone_test` must still pass for every tiling). Dotted and dashed loops step at a real-pixel pitch above scale 1.
**Work**: two hours; the risk is a small box that does tile (to be found by the test, not by eye).

### 6. The platform (to check on the phone)

- **The canvas is fixed at the 16 Pro's 2622 x 1206** (`phoneFrame`), and `SDL_RenderSetLogicalSize` stretches it to
  whatever the phone's drawable is, with SDL's default **nearest** filtering (`SDL_HINT_RENDER_SCALE_QUALITY` is not
  set). On the 16 Pro it is 1:1. On a 15, a 16, a Pro Max, every line would be resampled nearest: uneven everywhere.
  Fix: read `SDL_GetRendererOutputSize` and build the frame (scale, places) from it, or at least set the hint to
  linear. Say the output size on SPEED TEST so the phone reports it.
- **Lines on Metal**: anything still drawn with `SDL_RenderDrawLine` above scale 1 is drawn by Metal's own line rule,
  not the software renderer's; the desk stills cannot show it. After batches 2 to 4 nothing slanted should go through
  it. `SDL_HINT_RENDER_LINE_METHOD` "3" (geometry) is a belt for what is left.

## Build order (small batches, each with its test)

Every batch is **above scale 1 only**: the handheld's picture stays the same to the pixel. Each one is held by the way
batch 0 of the look was: the in-process stills at scale 1, before and after, the same to the pixel (all of
`tests/stills.hpp`, three text sizes and themes), and a count of smooth shapes drawn at scale 1, which must stay 0
(as `knobart_test` holds for the dials).

| Batch | What | Test idea |
| --- | --- | --- |
| **0** | **Mend the handheld build**: `SDL_Vertex` / `SDL_RenderGeometry` behind `SDL_VERSION_ATLEAST(2, 0, 18)`, `SDL_SetTextureScaleMode` behind `(2, 0, 12)`; below them the smooth calls do nothing (the handheld never draws above scale 1) | `scripts/build-handheld.sh` builds; a CI step compiles the app against the 2.0.10 headers |
| 1 | `smooth::polyline` (float points, joins), `smooth::polygon`, `smooth::roundRect`; **one reused vertex buffer** (today each `smooth::` call allocates two vectors) | `smooth_test`: at 2.5 a slanted line, a triangle and a disc each have partial-alpha pixels along every edge, and no full-colour pixel outside the true shape by more than one pixel; after warm-up, no allocation |
| 2 | `scaled::line` slants and `scaled::polyline`; icons one pass, 2 wide; scopes with float points | icons at 2.5: no pixel of a faded icon more opaque than its alpha (no doubled band); a scope of a slow sine has no run of 3 or more equal-height pixels on a slope |
| 3 | `curve()` and the MOD picture at real-pixel columns; the VINTAGE dots at a real pitch | at 2.5 the curve's top edge rises by at most 1 pixel a column on any slope under 45 degrees |
| 4 | The row-built shapes, site by site: top bar, hint keys, die, then kit, SONG, roll, slices, pads | per shape at 2.5: its edge has partial pixels; its bounds match the 1x shape times 2.5 within a pixel (the layout does not move) |
| 5 | Waveforms as strips (and, if chosen, 2,048 peaks) | at 2.5 no dark seam between columns; the 1x picture, read every 4th point, the same to the pixel |
| 6 | `rectFor` keeps small marks' widths; dashes and scan lines at a real pitch | every 3-wide mark on the drum grid the same width; `phone_test`'s seam check over every tiling still passes |
| 7 | The phone itself: the canvas from the real output size (or the linear hint), SPEED TEST says the size | on a phone: the output size logged; a 4x crop of the same marks as `sharp-audit.png` |
| 8 | Polish (owner's call): level bars and meters at sub-pixel lengths with a feathered end, the 1's flag as a stroke, SONG's cell dots as discs | stills |

Batches 1 to 3 remove most of the jaggedness the owner will see (icons and curves are on every INST and FX page);
batch 4 the rest of what is on every screen (the top bar's arrows and play mark, the hint keys).

## The cost on the phone

- **The handheld: none.** Every branch is behind `scale > 1`; the 1x loops are kept as they are.
- **On the phone (Metal, the GPU)**: triangles are what the GPU draws anyway; SDL already turns each box into two.
  A full FX page adds about 1,000 points a curve and a few hundred for the icons: a few thousand vertices, one
  `SDL_RenderGeometry` call each. Small next to the letters. To be timed there (`phone_test --measure` has the desk's
  numbers; the phone's are batch 1 of the iPhone plan).
- **On the desk's software renderer** (stills, `phone_test`), geometry is slower than boxes: the 2.5x screen (17 ms
  now) may grow. Measure before and after each batch; it only matters for test time.
- **CPU**: today `smooth::put` builds two `std::vector`s a shape. With every icon and curve smooth that is hundreds of
  small allocations a frame on the app thread. Batch 1 keeps one buffer and fills it; the redraw only draws when
  something changed, so the cost is a frame's, not a second's.

## Open questions for the owner

1. **Batch 0 first?** The handheld build does not compile today. It is a two-line guard, but it is not this plan's to
   make (read-only audit); it should go before anything else touches `smooth_draw.cpp`.
2. **The small square markers** (an effect's "where it is set" squares, a note's 5 x 5 dot on the envelope): keep them
   square (sharp already) or make them round dots on the phone?
3. **Waveform detail**: interpolate today's 512 points, or keep 2,048 (8 KB a sound, the 1x picture unchanged)?
4. **The scale**: 2.5 is the root of findings 3 and 5 (one logical pixel is 2.5 real ones). Every fix here keeps 2.5,
   the owner's call. A whole number (2, a 1280 x 960 screen) would make every box exact but the screen smaller. Kept
   at 2.5 unless the owner says otherwise.
5. **Other iPhones**: is the 16 Pro the only phone for TestFlight, or should the canvas follow the phone (finding 6)?

## Not checked

- **Nothing was seen on a phone**: no Metal, no real drawable size, no Metal line rule.
- Only the desk's software renderer drew the stills.
- Not every one of the 409 views was shot: a sample of 30 covering every screen kind. The help card, the WiFi rows
  and the picker were looked at; none had a mark outside the five kinds above.
- The handheld build failure was found with a syntax check against its headers, not a full `build-handheld.sh` run.
