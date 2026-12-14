// DICE: the random sampler's loop and its SPREAD and BIAS, round each synth track's melody dice
// (dice_rule.hpp, dice_loop.hpp; docs/plans/marbles-plan.md).

#include "apotheca/dice_loop.hpp"
#include "apotheca/dice_rule.hpp"

// The module's code (third_party/eurorack, MIT). TEST is stmlib's word for "not on the module".
#ifndef TEST
#define TEST 1
#endif
#include "marbles/random/distributions.h"
#include "marbles/random/random_generator.h"
#include "marbles/random/random_sequence.h"
#include "marbles/random/random_stream.h"

namespace apotheca {

namespace {
constexpr long kNoStep = -0x7fffffffL; // (no step has been rolled)
constexpr int kStepsKept = 4;
} // namespace

struct DiceLoops::Loop {
    marbles::RandomGenerator generator;
    marbles::RandomStream stream;
    marbles::RandomSequence sequence;
    long keys[kStepsKept];
    float rolls[kStepsKept];
    int next = 0;
};

DiceLoops::DiceLoops(int tracks) : loops_(new Loop[tracks > 0 ? tracks : 1]), tracks_(tracks > 0 ? tracks : 1) {
    for (int t = 0; t < tracks_; ++t) seed(t, diceSeed(0));
}

DiceLoops::~DiceLoops() = default;

void DiceLoops::seed(int track, std::uint32_t seed) {
    if (track < 0 || track >= tracks_) return;
    Loop& loop = loops_[track];
    loop.generator.Init(seed);
    loop.stream.Init(&loop.generator); // (nothing is ever written to it: every word is the generator's)
    loop.sequence.Init(&loop.stream);  // (its sixteen first numbers, from the stream)
    for (int i = 0; i < kStepsKept; ++i) loop.keys[i] = kNoStep, loop.rolls[i] = 0.5f;
    loop.next = 0;
}

float DiceLoops::roll(int track, long key, int dejaVu, int length) {
    if (track < 0 || track >= tracks_) return 0.5f;
    Loop& loop = loops_[track];
    for (int i = 0; i < kStepsKept; ++i)
        if (loop.keys[i] == key) return loop.rolls[i];
    loop.sequence.set_deja_vu(static_cast<float>(dejaVu < 0 ? 0 : (dejaVu > 100 ? 100 : dejaVu)) * 0.01f);
    loop.sequence.set_length(length < 1 ? 1 : (length > kDiceMostLength ? kDiceMostLength : length));
    const float u = loop.sequence.NextValue(false, 0.f);
    loop.keys[loop.next] = key;
    loop.rolls[loop.next] = u;
    loop.next = (loop.next + 1) % kStepsKept;
    return u;
}

// The module's X, from its output channel: the number shaped by SPREAD and BIAS with the tables, a narrow bell
// at BIAS under 0.05 of SPREAD and a coin over 0.95 (high with chance BIAS).
float diceShape(float uniform, int spread, int bias) {
    const float s = static_cast<float>(spread < 0 ? 0 : (spread > 100 ? 100 : spread)) * 0.01f;
    const float b = 0.5f + static_cast<float>(bias < -100 ? -100 : (bias > 100 ? 100 : bias)) * 0.005f;
    const float u = uniform < 0.f ? 0.f : (uniform > 0.999999f ? 0.999999f : uniform);
    float degenerate = 1.25f - s * 25.f, coin = s * 25.f - 23.75f;
    CONSTRAIN(degenerate, 0.f, 1.f);
    CONSTRAIN(coin, 0.f, 1.f);
    float value = marbles::BetaDistributionSample(u, s, b);
    const float side = u >= 1.f - b ? 0.999999f : 0.f;
    value += degenerate * (b - value);
    value += coin * (side - value);
    return value;
}

} // namespace apotheca
