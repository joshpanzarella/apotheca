#pragma once
// Drawing at a SCALE (the iPhone, docs/dev/ios.md "The look"). The screens keep their 640 x 480 numbers;
// the few calls that put pixels down (fills, outlines, lines, the letters) go through here, and here
// those numbers become the real pixels of a bigger canvas: times `scale`, moved by `x`, `y`.
//
// At scale 1 with no move every call is the SDL call it stands for, with the same numbers: the handheld,
// the port, every still and every test draw exactly the pixels they drew before (a test holds it).
//
// How a number becomes pixels (at a scale):
//   - An EDGE goes to round(edge * scale): a box covers the real pixels from its left edge's to its
//     right edge's, so boxes side by side meet with no seam and no overlap, and a shade laid over its
//     neighbours never doubles (2.5: a 16 wide box is 40 pixels, a 15 wide one 37 or 38).
//   - A THIN LINE (one wide, a fill or a line along an axis) is thinPixels() thick wherever it falls.
//     Mapped by its edges it would be 2 or 3 pixels by turns, and a grid's lines would not match.
//     3 at 2.5x, not 2: a thin line never comes out thinner than the space between its two edges,
//     so the shapes built of lines side by side (the top bar's arrows, the play mark) close with no
//     gap; and at 3 it keeps the weight of the letters beside it (the face's strokes come out 3 to 4).
//   - A SLANTED LINE (a scope, a wave, an icon's stroke) is drawn at the real pixels, from the middle
//     of its first logical pixel to the middle of its last, thinPixels() wide: a smooth stroke with feathered
//     edges (smooth_draw.hpp), not stairs. (At scale 1 moved, thinPixels() passes of SDL's line, as on the handheld.)
//   - A SMALL MARK (a side of 2 to kMarkMost logical: the drum grid's START mark, a die's pip, a dash) keeps its own
//     size wherever it falls, ceil(side * scale), from its left or top edge, so a row of equal marks is one size (3
//     logical is 8 at 2.5, not 7 or 8 by turns). It may cover one pixel of a neighbour that starts at its right edge
//     (never leave a seam); no small box tiles a see-through row.
//   - MARKS AT A PITCH (scan lines, dashes: fillAtPitch) step by whole real pixels above scale 1, so they keep one
//     rhythm (3 logical is 8, not 7 and 8 by turns).
//   - The letters are made at their size times the scale (text.cpp), so they are sharp, not stretched.

#include <SDL.h>

namespace apotheca {
namespace scaled {

// Where the drawing goes on the canvas just now: its scale, and where its (0, 0) is in real pixels.
struct Place {
    float scale = 1.f;
    int x = 0, y = 0;
    bool plain() const { return scale == 1.f && x == 0 && y == 0; } // as the handheld: every call is SDL's own
};
// The biggest side, in logical pixels, that keeps its own size above scale 1 (a small mark; see above).
constexpr int kMarkMost = 4;

// The app thread's alone: set by main.cpp between the parts of a frame (the screen, then the side panel).
inline Place gPlace;
// Drawing above scale 1 (the phone): every graphic is drawn at the real pixels, with smooth edges (smooth_draw.hpp),
// never a 1x picture made bigger (owner, 2026-12-03: "I don't think any graphic should be pixelated on the iPhone
// version"). At 1, moved or not, every caller draws its own pixel-built picture, the same to the pixel.
inline bool sharp() { return gPlace.scale > 1.f; }

// A thin line's thickness in real pixels at a scale: 1 at 1, 3 at 2.5 (the rounding of the scale, up).
int thinPixels(float scale);
// Where a logical edge falls in real pixels, along x and along y (the place's move added).
int edgeX(const Place& place, float x);
int edgeY(const Place& place, float y);
// The real pixels a logical box covers (a thin side kept thinPixels thick). A side of 0 or less is thin, as SDL's.
SDL_Rect rectFor(const Place& place, int x, int y, int w, int h);
// Above scale 1, a logical pitch as whole real pixels (the pitch times the scale, rounded): 3 is 8 at 2.5.
int pitchPixels(const Place& place, int logical);
// A real pixel back to the logical number it lies in (for the touch layer: a finger at real pixels).
float logicalX(const Place& place, float realX);
float logicalY(const Place& place, float realY);

// The drawing calls. Each takes the colour already set on the renderer, as the SDL call does.
void fillRect(SDL_Renderer* r, int x, int y, int w, int h);
void fillRects(SDL_Renderer* r, const SDL_Rect* rects, int count);
void drawRect(SDL_Renderer* r, int x, int y, int w, int h); // a one-pixel outline
void line(SDL_Renderer* r, int x1, int y1, int x2, int y2);
// A line through `count` points (x, y pairs, logical floats, EDGE numbers: a 1x pixel x covers x to x + 1), `width`
// wide, in the colour set on the renderer. Above scale 1 one smooth strip (smooth::polyline); at 1 the pieces as
// line() draws them from the pixels the points fall in (callers keep their own 1x drawing; this is the fallback).
void polyline(SDL_Renderer* r, const float* xy, int count, float width, float cap = 0.f);
// `count` boxes, each w x h, the first at (x, y) and each next `stepX`, `stepY` on (logical): a dotted or dashed
// line, scan lines. At scale 1 the boxes as fillRect draws them; above it every box one size and the steps whole real
// pixels (pitchPixels), none past where the 1x run's last box ends.
void fillAtPitch(SDL_Renderer* r, int x, int y, int w, int h, int stepX, int stepY, int count);
// A box in REAL pixels from the place's (0, 0): for what is made at the real size (the letters' flags).
void fillReal(SDL_Renderer* r, int x, int y, int w, int h);

} // namespace scaled
} // namespace apotheca
