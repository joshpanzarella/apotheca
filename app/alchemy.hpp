#pragma once
// The alchemical symbols on PADS' melodic pads (owner, 2026-12-04: "when they are notes (not drums) can we make them
// random alchemical symbols rather than the drum style icons?"). The forty named signs of the owner's Shapetaker
// plugin (Sol, Luna, Mercury ... Leviathan Cross), drawn again here from their shapes with Apotheca's own drawing: no
// Rack or NanoVG code. A symbol is a few strokes and dots on a square two units wide (-1..1, y down).
//
// At the handheld's scale a symbol is a picture made of rows of pixels: every pixel whose middle lies within half the
// stroke of a stroke, worked out once for a symbol at a size and kept (the first PADS draws them; each after is a
// handful of rows). Above scale 1 (the phone) each stroke is one smooth line and each dot a smooth disc, at the
// phone's own pixels: nothing pixelated (docs/dev/ios.md, "Every graphic sharp").

#include <SDL.h>

namespace apotheca {
namespace alchemy {

constexpr int kSymbols = 40;
constexpr float kStrokeW = 2.6f; // logical: at scale 1 a stroke along an axis is 3 pixels, so a symbol reads at a pad's size

const char* name(int id); // "SOL" ... ("" past the forty)

// Symbol `id` drawn round (cx, cy) (logical; at scale 1 the middle of the pixel it falls in), reaching `radius` from it
// (a few go a tenth further, as drawn in the plugin), its strokes kStrokeW wide.
void draw(SDL_Renderer* r, int id, float cx, float cy, float radius, SDL_Color colour);

// The symbol a melodic pad shows: "random", and the same every frame and after a reload. The track's own shuffle of
// the forty (seeded by the track's number), read at the pad's slot (the pad, or in CHORDS its chord's place in the
// pack), so the eight pads of a page never show one twice.
int padSymbol(int track, int slot);

// For the tests: the pixels symbol `id` covers at scale 1 with `radius`, and the box round them (from the middle).
int pixelsAt1x(int id, int radius, SDL_Rect* bounds = nullptr);

} // namespace alchemy
} // namespace apotheca
