#pragma once
// FEEL as the drum grid handles it: what one click does to a lane's HUMAN TIME or HUMAN LEVEL,
// how each reads on the strip, and the dice. Apart from the screen, so it can be tested. What
// the feel DOES is the engine's: apotheca/feel_rule.hpp.

#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "apotheca/feel_rule.hpp"

namespace apotheca {

// "OFF", or the amount: "25%".
inline void feelAmountText(int percent, char* text, std::size_t size) {
    if (percent > 0) std::snprintf(text, size, "%d%%", percent);
    else std::snprintf(text, size, "OFF");
}

// One click of an amount: `by` is +1 or -1, through OFF, 10, 25, 50, 75, 100. It stops at each end.
inline int feelAmountStep(int percent, int by) {
    const int to = amountPlace(percent) + by;
    return to < 0 || to >= kAmountClicks ? percent : kAmountAt[to];
}

// The dice: small amounts only (OFF, 10 or 25% each, as a chord's dice roll its human amounts),
// never both off, and never what the lane has already. `dice` is the screen's generator, walked.
inline LaneFeel feelDice(LaneFeel before, std::uint32_t& dice) {
    static const std::uint8_t small[3] = {0, 10, 25};
    const auto roll = [&](std::uint32_t outOf) {
        dice = dice * 1664525u + 1013904223u;
        return (dice >> 12) % outOf;
    };
    for (;;) { // (eight things it can be, and at the most one is ruled out: this ends)
        LaneFeel feel;
        feel.time = small[roll(3)];
        feel.level = small[roll(3)];
        if (!feel.atRest() && feel != before) return feel;
    }
}

// A SYNTH TRACK'S FEEL (feel_rule.hpp, TrackFeel): its three amounts by place, as the mixer card's
// FEEL page picks them (UP / DOWN), their names, and the dice.
constexpr int kTrackFeelTime = 0, kTrackFeelLevel = 1, kTrackFeelLengths = 2, kTrackFeelKinds = 3;
// Their names as the mixer card's FEEL page writes them: its rows are too narrow for HUMAN TIME and an amount
// (they are HUMAN TIME, HUMAN LEVEL and LENGTHS, in that order; the manual says so).
inline const char* trackFeelCardName(int which) {
    static const char* const names[kTrackFeelKinds] = {"TIME", "LEVEL", "LENGTHS"};
    return names[which < 0 || which >= kTrackFeelKinds ? 0 : which];
}
inline std::uint8_t& trackFeelAmount(TrackFeel& feel, int which) { return which == kTrackFeelLevel ? feel.level : which == kTrackFeelLengths ? feel.lengths : feel.time; }
inline int trackFeelAmount(const TrackFeel& feel, int which) { return which == kTrackFeelLevel ? feel.level : which == kTrackFeelLengths ? feel.lengths : feel.time; }
// The dice: small amounts only (OFF, 10 or 25% each, as a lane's), never all off, and never what the
// track has already. `dice` is the screen's generator, walked.
inline TrackFeel trackFeelDice(TrackFeel before, std::uint32_t& dice) {
    static const std::uint8_t small[3] = {0, 10, 25};
    const auto roll = [&](std::uint32_t outOf) {
        dice = dice * 1664525u + 1013904223u;
        return (dice >> 12) % outOf;
    };
    for (;;) { // (26 things it can be, and at the most one is ruled out: this ends)
        TrackFeel feel;
        feel.time = small[roll(3)];
        feel.level = small[roll(3)];
        feel.lengths = small[roll(3)];
        if (!feel.atRest() && feel != before) return feel;
    }
}

} // namespace apotheca
