#pragma once
// DICE: melody dice on a synth track's notes (owner, 2026-12-14: docs/plans/marbles-plan.md). The rhythm is
// written on the roll; each step's notes have their keys moved by a roll, in the song's KEY and SCALE, around
// the keys written. After the random sampler of the MIT `eurorack` code (third_party/eurorack/marbles): its
// DEJA VU loop and its SPREAD and BIAS (engine/src/dice_loop.hpp); the weights of the keys and what STEPS
// lets in are worked out here, from the song's scale.
//
// One place for the numbers and the arithmetic, so the engine (which rolls), the mixer card's DICE page (which
// sets and shows it) and the tests ask the same thing.
//
//   SPREAD   how far a note goes: OFF (the dice are off: every note as written, by the very same path), up to
//            100, where every note goes an octave down or up and never between (the module's coin).
//   BIAS     where the notes lean: below 0 lower, above higher.
//   STEPS    which keys a note may land on: ALL 12, SCALE, 5 NOTES (the pentatonic), 3 NOTES (the triad),
//            2 NOTES (the root and fifth), ROOT.
//   DEJA VU  OFF: a new roll every step. 50: the last LENGTH rolls go round, the same every time. 100: the
//            loop is jumped about in. Between, more or less of each.
//   LENGTH   how many steps with notes the loop is: 1 up to 16.
//
// And the seed (not shown: the page's Y gives a new one). The track's rolls start from it at every Play, so
// Play from the top plays the same notes again; a bounce's TAKE (takeSeed) rolls another set.
//
// Kept in songs (`notedice`), appended numbers only (STEPS is stored by its place).

#include <cstdint>

#include "apotheca/chord_rule.hpp"

namespace apotheca {

// The keys a step's roll moves a note by: at the most an octave of allowed keys, either way.
constexpr int kDiceOctaves = 2; // (the whole span: one down, one up)

// STEPS, by place (stored in songs: appended, never reordered).
enum DiceSteps : int { kDiceAll = 0, kDiceScale = 1, kDiceFive = 2, kDiceThree = 3, kDiceRootFifth = 4, kDiceRoot = 5, kDiceStepsKinds = 6 };
inline const char* diceStepsName(int steps) {
    static const char* const names[kDiceStepsKinds] = {"ALL 12", "SCALE", "5 NOTES", "3 NOTES", "2 NOTES", "ROOT"}; // (2 NOTES: the root and fifth)
    return names[steps < 0 || steps >= kDiceStepsKinds ? kDiceScale : steps];
}
// The weight a key needs for STEPS to let it in (the weights: diceWeights).
inline int diceLine(int steps) {
    static const int lines[kDiceStepsKinds] = {0, 32, 96, 128, 192, 255};
    return lines[steps < 0 || steps >= kDiceStepsKinds ? kDiceScale : steps];
}

// The values the page clicks through. SPREAD and DEJA VU are FEEL's six (kAmountAt).
constexpr int kDiceBiasClicks = 7;
constexpr int kDiceBiasAt[kDiceBiasClicks] = {-100, -50, -25, 0, 25, 50, 100};
constexpr int kDiceLengthClicks = 10;
constexpr int kDiceLengthAt[kDiceLengthClicks] = {1, 2, 3, 4, 5, 6, 8, 10, 12, 16}; // (the module's own)
constexpr int kDiceMostLength = 16;
constexpr int kDiceUsualLength = 8;
constexpr int kDiceMostSeed = 65535;

// A synth track's dice. SPREAD at OFF: the track's notes play as written, by the old path.
// (Eight bytes and no gap: the app's undo reads a track's settings as bytes.)
struct NoteDice {
    std::uint16_t seed = 0;                 // 0..65535
    std::uint8_t spread = 0;                // 0..100 (0: OFF)
    std::int8_t bias = 0;                   // -100..100
    std::uint8_t steps = kDiceScale;        // DiceSteps
    std::uint8_t dejaVu = 0;                // 0..100
    std::uint8_t length = kDiceUsualLength; // 1..16
    std::uint8_t spare = 0;                 // (always 0)
    bool atRest() const { return spread == 0; }
    // All usual (a song leaves it out; B on the page puts it back). The seed is usual at 0.
    bool usual() const { return *this == NoteDice(); }
    bool operator==(const NoteDice& o) const {
        return spread == o.spread && bias == o.bias && steps == o.steps && dejaVu == o.dejaVu && length == o.length && seed == o.seed;
    }
    bool operator!=(const NoteDice& o) const { return !(*this == o); }
};
// Numbers from outside (a song file, a command): what is too much is the most; a STEPS nobody knows is SCALE.
inline NoteDice noteDiceOf(int spread, int bias, int steps, int dejaVu, int length, long seed) {
    const auto clamp = [](long v, long lo, long hi) { return v < lo ? lo : (v > hi ? hi : v); };
    NoteDice dice;
    dice.spread = static_cast<std::uint8_t>(clamp(spread, 0, 100));
    dice.bias = static_cast<std::int8_t>(clamp(bias, -100, 100));
    dice.steps = static_cast<std::uint8_t>(steps >= 0 && steps < kDiceStepsKinds ? steps : kDiceScale);
    dice.dejaVu = static_cast<std::uint8_t>(clamp(dejaVu, 0, 100));
    dice.length = static_cast<std::uint8_t>(clamp(length, 1, kDiceMostLength));
    dice.seed = static_cast<std::uint16_t>(clamp(seed, 0, kDiceMostSeed));
    return dice;
}

// The weight of each of the twelve keys above KEY (w[0] the key itself) in a scale given as twelve bits (bit 0
// the key itself; nothing, or all twelve: CHROMATIC). The module's quantizer weighs a scale's keys so; here the
// weights come from the scale: the root, then the fifth, the third, the pentatonic's other two (a major scale's
// second and sixth, a minor one's fourth and seventh), the other two of those four, the rest of the scale, and
// last the keys not in it.
inline void diceWeights(unsigned mask, std::uint8_t w[12]) {
    mask &= 0xFFFu;
    if (mask == 0u) mask = 0xFFFu;
    const auto has = [&](int i) { return i >= 0 && ((mask >> i) & 1u) != 0u; };
    for (int i = 0; i < 12; ++i) w[i] = has(i) ? 40 : 8;
    w[0] = 255; // the root, always
    const int fifth = has(7) ? 7 : has(6) ? 6 : has(8) ? 8 : -1;
    const bool major = has(4) || !has(3); // (no third at all: as a major scale)
    const int third = has(4) ? 4 : has(3) ? 3 : -1;
    const int second = has(2) ? 2 : has(1) ? 1 : -1;
    const int fourth = has(5) ? 5 : (has(6) && fifth != 6) ? 6 : -1;
    const int sixth = major ? (has(9) ? 9 : (has(8) && fifth != 8) ? 8 : -1) : ((has(8) && fifth != 8) ? 8 : has(9) ? 9 : -1);
    const int seventh = major ? (has(11) ? 11 : has(10) ? 10 : -1) : (has(10) ? 10 : has(11) ? 11 : -1);
    const auto weigh = [&](int key, std::uint8_t weight) {
        if (key > 0 && w[key] < weight) w[key] = weight;
    };
    weigh(second, major ? 96 : 80);
    weigh(sixth, major ? 96 : 80);
    weigh(fourth, major ? 80 : 96);
    weigh(seventh, major ? 80 : 96);
    weigh(third, 128);
    weigh(fifth, 192);
}
// The keys STEPS lets in, twelve bits above KEY (never none: the root always).
inline unsigned diceAllowed(unsigned mask, int steps) {
    std::uint8_t w[12];
    diceWeights(mask, w);
    const int line = diceLine(steps);
    unsigned allowed = 0u;
    for (int i = 0; i < 12; ++i)
        if (w[i] >= line) allowed |= 1u << i;
    return allowed | 1u;
}
inline int diceAllowedCount(unsigned allowed) {
    int n = 0;
    for (int i = 0; i < 12; ++i) n += static_cast<int>((allowed >> i) & 1u);
    return n;
}
inline bool diceLets(int pitch, int key, unsigned allowed) { return (allowed >> ((((pitch - key) % 12) + 12) % 12)) & 1u; }

// A key moved: first to the nearest key let in (the lower on a tie; one inside 0..127), then `by` keys let in up
// (below zero: down). It stops at the last let in inside 0..127.
inline int diceMove(int pitch, int key, unsigned allowed, int by) {
    allowed |= 1u; // (the root always)
    int at = pitch;
    for (int d = 0; d < 12; ++d) {
        if (pitch - d >= 0 && diceLets(pitch - d, key, allowed)) { at = pitch - d; break; }
        if (pitch + d <= 127 && diceLets(pitch + d, key, allowed)) { at = pitch + d; break; }
    }
    const int way = by < 0 ? -1 : 1;
    for (int n = by < 0 ? -by : by; n > 0; --n) {
        int next = at + way;
        while (next >= 0 && next <= 127 && !diceLets(next, key, allowed)) next += way;
        if (next < 0 || next > 127) break;
        at = next;
    }
    return at;
}

// What a step's roll does: a number from 0 up to 1, shaped by SPREAD and BIAS as the module's X (engine/src/
// dice_loop.cpp, with its tables). Below 0.5 down, above up.
float diceShape(float uniform, int spread, int bias);
// ...as a number of keys let in: at the most an octave of them either way.
inline int diceBy(float shaped, int allowedCount) {
    const float by = (shaped - 0.5f) * static_cast<float>(kDiceOctaves * allowedCount);
    const int whole = static_cast<int>(by < 0.f ? by - 0.5f : by + 0.5f);
    return whole < -allowedCount ? -allowedCount : (whole > allowedCount ? allowedCount : whole);
}

// Where a track's rolls start, at every Play (Engine::startPlaying, through takeSeed: a bounce is a TAKE). From the
// seed alone, not the track's number: a track moved (one put in or deleted before it) plays the same notes, and a
// duplicated track the same as its source. Two tracks apart each get a seed of their own the first time their dice
// are turned (the DICE page, diceFirstSeed).
inline std::uint32_t diceSeed(int seed) {
    return chordHash(chordHash(kRollDice * 0x9E3779B1u) ^ (static_cast<std::uint32_t>(seed) * 0x85EBCA6Bu + 0x165667B1u));
}

} // namespace apotheca
