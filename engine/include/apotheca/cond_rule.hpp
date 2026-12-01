#pragma once
// CONDITIONAL TRIGS: a hit, a note or a chord that plays only on some passes. One place for
// the numbers and the arithmetic, so the engine (which gates them), the grids (which set and
// show them) and the tests ask the same thing. Elektron's trig conditions, the small set:
//
//   1:2  2:2            the odd / even passes of the scene
//   1:4  2:4  3:4  4:4  the pass of every four
//   FILL                 only while the scene's FILL bar is the one playing
//   -FILL                everything but the FILL bar
//
// A pass is the scene's time round: in a song its repeat, a scene played alone its pass
// round its REPEATS (Engine::repeat_ / loopPass_). It ANDs with CHANCE: a conditioned hit at
// half chance plays half the passes it is on. Deterministic, so a chord's keys carry their
// chord's and the chord plays whole or not at all (chance rolls each key its own).
//
// Nothing is consumed and no state is kept: the gate reads the pass and the FILL of the step
// the trig is asked on (ask-ahead asks read the step after's), so Play from the top gives the
// same performance again, and a bounce is what was heard.

#include <cstdint>

namespace apotheca {

constexpr std::uint8_t kCondOff = 0;   // always
constexpr std::uint8_t kCond1of2 = 1;  // the odd passes
constexpr std::uint8_t kCond2of2 = 2;  // the even passes
constexpr std::uint8_t kCond1of4 = 3;  // the first of every four
constexpr std::uint8_t kCond2of4 = 4;
constexpr std::uint8_t kCond3of4 = 5;
constexpr std::uint8_t kCond4of4 = 6;
constexpr std::uint8_t kCondFill = 7;   // only on the FILL bar
constexpr std::uint8_t kCondNoFill = 8; // everywhere but the FILL bar
constexpr int kCondChoices = 9;

// Does a trig with this condition play on this pass (0-based), with the FILL now playing or not?
inline bool condFires(std::uint8_t cond, int pass, bool fillNow) {
    switch (cond) {
    case kCondOff: return true;
    case kCond1of2: return pass % 2 == 0;
    case kCond2of2: return pass % 2 == 1;
    case kCond1of4: return pass % 4 == 0;
    case kCond2of4: return pass % 4 == 1;
    case kCond3of4: return pass % 4 == 2;
    case kCond4of4: return pass % 4 == 3;
    case kCondFill: return fillNow;
    case kCondNoFill: return !fillNow;
    default: return true;
    }
}

// As the grids show it (OFF is ALWAYS: "COND ALWAYS" says what a tap of L1 took off).
inline const char* condName(std::uint8_t cond) {
    switch (cond) {
    case kCondOff: return "ALWAYS";
    case kCond1of2: return "1:2";
    case kCond2of2: return "2:2";
    case kCond1of4: return "1:4";
    case kCond2of4: return "2:4";
    case kCond3of4: return "3:4";
    case kCond4of4: return "4:4";
    case kCondFill: return "FILL";
    case kCondNoFill: return "-FILL";
    default: return "ALWAYS";
    }
}

} // namespace apotheca
