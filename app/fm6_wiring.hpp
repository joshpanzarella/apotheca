#pragma once
// FM-6's picture of its ALGORITHM (owner, 2026-12-02: "let's do the FM-6's algorithm"): the six
// operators as small numbered boxes, the ones heard (carriers) on the bottom row over a line that is
// the output, each modulator above what it bends, a line for every bend and a brass loop for the
// feedback. Drawn in the VOICE AND LFO page's free box (the one after PITCH SENS), from the wiring
// msfa's own table gives (fm6::wiring), so it cannot drift from what is played. An operator turned
// off is drawn faded. Theme colours only; the numbers in LARGE's small lettering at every TEXT SIZE
// (a tight picture: fonts.fixed()), the box's name in the chosen size where it fits.
#include <SDL.h>

#include "apotheca/fm6.hpp"
#include "ui.hpp"

namespace apotheca {

// Where each operator stands, in whole steps: its column's middle (0.5 is the first column's) and
// its row (0 the carriers, up from there). Worked out from the wiring alone (a pure function: the
// tests hold it for all 32).
struct WiringLayout {
    float column[7] = {}; // operators 1..6 ([0] unused)
    int row[7] = {};
    int columns = 0, rows = 0;
};
WiringLayout layOutWiring(const fm6::Wiring& wiring);

// The picture in pixels, inside the box x, y, w, h: each operator's box ([0] unused), the output's
// line (y and the span from the first carrier's middle to the last's), where the name is written.
struct WiringPlaces {
    SDL_Rect op[7] = {};
    int outY = 0, outFrom = 0, outTo = 0;
    float nameX = 0.f, nameY = 0.f;
};
constexpr int kWiringOpW = 18, kWiringOpH = 15, kWiringLoop = 4; // an operator's box; how far a feedback loop stands off it
constexpr int kWiringPitchMost = 30; // the most two columns or two rows stand apart, however much room (the picture kept together)
WiringPlaces placeWiring(const WiringLayout& layout, int x, int y, int w, int h, float nameH);

// The whole picture: ALGORITHM `algorithm` (0..31), `opsOn` FM-6's OPERATORS ON (bit 6 - n: OP n).
void drawWiring(SDL_Renderer* r, const Fonts& fonts, int x, int y, int w, int h, int algorithm, int opsOn);

} // namespace apotheca
