#pragma once
// Smooth shapes at the real pixels, for the phone (docs/dev/ios.md, "The knobs' art"): a ring's arc, a stroke and a
// round dot, each with a feathered edge one real pixel wide (anti-aliased), drawn as triangles (SDL_RenderGeometry).
//
// The numbers are LOGICAL (the screen's 640 x 480), floats, and go to the real pixels through scaled::gPlace as an
// edge does (times the scale, moved). A point (cx, cy) is an EDGE point: the dials' middle (cx, cy) is the corner
// where their four middle pixels meet, as fx_picture.cpp works the 1x ring out.
//
// Only for drawing at a scale above 1: at the handheld's scale every dial keeps its own pixel-built picture, and
// nothing here is called (the tests hold it).

#include <SDL.h>

namespace apotheca {
namespace smooth {

// An arc of a ring from `inner` to `outer` (radii), from angle `from` to `to` (degrees on the screen, y down,
// clockwise; `to` past `from`). The ends are cut along the radius, feathered too.
void arc(SDL_Renderer* r, float cx, float cy, float inner, float outer, float from, float to, SDL_Color colour);
// A straight stroke `width` wide from (x0, y0) to (x1, y1), its ends square at the points.
void stroke(SDL_Renderer* r, float x0, float y0, float x1, float y1, float width, SDL_Color colour);
// A round dot.
void disc(SDL_Renderer* r, float cx, float cy, float radius, SDL_Color colour);
// A small round mark of a row (SONG's drum dots): a disc whose middle is put on the middle of the real pixel the
// point falls in, so every mark of the row is the same picture, the same width and symmetric. A disc of a few
// pixels at the point's own fraction is drawn differently at each place: one 6 pixels wide, the next 7, each
// blurred to its own side (the SONG cell dots of batch 8 read as smeared that way).
void dot(SDL_Renderer* r, float cx, float cy, float radius, SDL_Color colour);
// Where dot() puts a logical point: the logical number of the middle of the real pixel it falls in.
float dotX(float x);
float dotY(float y);

// A box with round corners (`radius`, logical; held to half its shorter side), filled, its edge feathered.
void roundRect(SDL_Renderer* r, float x, float y, float w, float h, float radius, SDL_Color colour);
// Its frame alone: a band `thickness` wide inside the edge of the same box, both edges feathered.
void roundFrame(SDL_Renderer* r, float x, float y, float w, float h, float radius, float thickness, SDL_Color colour);
// A lamp's glow: `colour` at `alpha` (0..1) in the middle, fading to nothing at `radius` (plain alpha blending, so it
// screens toward the colour and never adds past it: the Nocturne lesson, docs/plans/iphone-hardware-look.md 1.1).
void glow(SDL_Renderer* r, float cx, float cy, float radius, SDL_Color colour, float alpha);
// A line through `count` points (x, y pairs, logical), `width` wide, in one draw (a trace of 256 points is one call,
// not 256). One strip: its corners mitred (one sharper than a mitre three half widths long ends square on each side),
// so no pixel is covered twice and a see-through line is the same shade all along. Its two ends go on `cap` (logical)
// past the first and last points; a line that comes back to its first point is a loop, with no ends.
void polyline(SDL_Renderer* r, const float* xy, int count, float width, SDL_Color colour, float cap = 0.f);
// The area between two lines down the screen: at x[i], from top[i] to bottom[i] (logical; either way round), filled,
// with its top and bottom feathered. A curve's area under it; a recording's outline, top and bottom.
void band(SDL_Renderer* r, const float* x, const float* top, const float* bottom, int count, SDL_Color colour);

// A filled convex polygon through `count` points (x, y pairs, logical; round either way), its edge feathered.
void polygon(SDL_Renderer* r, const float* xy, int count, SDL_Color colour);

// How many shapes have been drawn this run (the tests count on it: none at scale 1).
unsigned long shapesDrawn();

} // namespace smooth
} // namespace apotheca
