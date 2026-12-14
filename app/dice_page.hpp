#pragma once
// DICE as the mixer card's page shows and turns it (A held on a synth track's head, R1 twice; docs/plans/
// marbles-plan.md): its five rows, what one click does to each, how each reads, and the new roll. Apart from the
// screen, so it can be tested. What the dice DO is the engine's: apotheca/dice_rule.hpp.

#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "apotheca/dice_rule.hpp"
#include "lane_feel.hpp"

namespace apotheca {

constexpr int kDiceSpreadRow = 0, kDiceBiasRow = 1, kDiceStepsRow = 2, kDiceDejaVuRow = 3, kDiceLengthRow = 4, kDiceRows = 5;

inline const char* diceRowName(int row) {
    static const char* const names[kDiceRows] = {"SPREAD", "BIAS", "STEPS", "DEJA VU", "LENGTH"};
    return names[row < 0 || row >= kDiceRows ? 0 : row];
}

// The place of `value` in a list of clicks: the last one it reaches (the first if none).
inline int dicePlace(int value, const int* at, int count) {
    int place = 0;
    for (int i = 0; i < count; ++i)
        if (value >= at[i]) place = i;
    return place;
}
inline int diceClick(int value, const int* at, int count, int by) {
    const int to = dicePlace(value, at, count) + by;
    return to < 0 || to >= count ? value : at[to];
}

// One click of a row: `by` is +1 or -1. Every row stops at each end (a choice clicks; it is not a slider).
inline NoteDice diceStep(NoteDice dice, int row, int by) {
    switch (row) {
    case kDiceSpreadRow: dice.spread = static_cast<std::uint8_t>(feelAmountStep(dice.spread, by)); break;
    case kDiceBiasRow: dice.bias = static_cast<std::int8_t>(diceClick(dice.bias, kDiceBiasAt, kDiceBiasClicks, by)); break;
    case kDiceStepsRow: {
        const int to = dice.steps + by;
        if (to >= 0 && to < kDiceStepsKinds) dice.steps = static_cast<std::uint8_t>(to);
        break;
    }
    case kDiceDejaVuRow: dice.dejaVu = static_cast<std::uint8_t>(feelAmountStep(dice.dejaVu, by)); break;
    case kDiceLengthRow: dice.length = static_cast<std::uint8_t>(diceClick(dice.length, kDiceLengthAt, kDiceLengthClicks, by)); break;
    default: break;
    }
    return dice;
}

// How a row reads on the card: SPREAD "OFF" or "50%"; BIAS "MIDDLE", "DOWN 50", "UP 25"; STEPS its words;
// DEJA VU "OFF", "LOOP" at 50 (the loop goes round), else "75%"; LENGTH the steps of its loop.
inline void diceRowText(const NoteDice& dice, int row, char* text, std::size_t size) {
    switch (row) {
    case kDiceSpreadRow: feelAmountText(dice.spread, text, size); break;
    case kDiceBiasRow:
        if (dice.bias == 0) std::snprintf(text, size, "MIDDLE");
        else std::snprintf(text, size, "%s %d", dice.bias < 0 ? "DOWN" : "UP", dice.bias < 0 ? -dice.bias : dice.bias);
        break;
    case kDiceStepsRow: std::snprintf(text, size, "%s", diceStepsName(dice.steps)); break;
    case kDiceDejaVuRow:
        if (dice.dejaVu == 50) std::snprintf(text, size, "LOOP");
        else feelAmountText(dice.dejaVu, text, size);
        break;
    case kDiceLengthRow: std::snprintf(text, size, "%d", dice.length); break;
    default: text[0] = '\0'; break;
    }
}
// Is a row away from its usual (the card writes it in brass)?
inline bool diceRowSet(const NoteDice& dice, int row) {
    const NoteDice usual;
    switch (row) {
    case kDiceSpreadRow: return dice.spread != usual.spread;
    case kDiceBiasRow: return dice.bias != usual.bias;
    case kDiceStepsRow: return dice.steps != usual.steps;
    case kDiceDejaVuRow: return dice.dejaVu != usual.dejaVu;
    case kDiceLengthRow: return dice.length != usual.length;
    default: return false;
    }
}
// All five usual (B puts them so); the seed is not one of them.
inline NoteDice diceUsual(NoteDice dice) {
    const std::uint16_t seed = dice.seed;
    dice = NoteDice();
    dice.seed = seed;
    return dice;
}

// Y: a new seed, so a new loop of rolls; never the one it had. `walk` is the screen's generator, walked.
inline NoteDice diceNewRoll(NoteDice dice, std::uint32_t& walk) {
    const std::uint16_t was = dice.seed;
    do {
        walk = walk * 1664525u + 1013904223u;
        dice.seed = static_cast<std::uint16_t>((walk >> 8) % (kDiceMostSeed + 1));
    } while (dice.seed == was);
    return dice;
}

// A track's first turn of its dice (all usual and no seed before): a seed of its own with it, so two tracks turned on
// apart roll apart (the seed alone says the rolls: dice_rule.hpp, diceSeed). Any later turn keeps the seed.
inline NoteDice diceFirstSeed(const NoteDice& before, NoteDice after, std::uint32_t& walk) {
    if (before.usual() && after != before) after.seed = diceNewRoll(after, walk).seed;
    return after;
}

} // namespace apotheca
