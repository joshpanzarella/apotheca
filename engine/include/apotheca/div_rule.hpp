#pragma once
// TRACK CLOCK DIVIDE: a track at its own speed under the song's clock. One place for the rates
// and their names, so the engine (which plays them), the grids (which set and show them) and the
// tests ask the same thing.
//
//   /4    a quarter speed: one of its steps every four of the song's
//   /2    half speed: one every two (a bass under full-speed drums)
//   x1    the song's speed, as ever
//   x2    double speed: two of its steps every one of the song's (double-time hats)
//
// A rate is exact (a power of two), so a track's phase never drifts. What runs at the track's
// speed: its pattern (notes, chords, hits), their lengths, ratchets, cuts, glides, arpeggios,
// THROW holds, and its automation (its locks stay with their notes). What stays at the song's:
// the swing (a half-time part lands on straight eighths, as it should), MODs and tempo-synced
// effects (LFO-natured), the metronome, and the scenes going by (a divided track keeps its
// phase through them, so a half-speed pattern plays whole over two passes).

#include <cstddef>

namespace apotheca {

constexpr float kDivRates[] = {0.25f, 0.5f, 1.f, 2.f}; // /4, /2, x1, x2
constexpr int kDivChoices = 4;

// As the grids show it (ASCII: the handheld's fonts have no division sign).
inline const char* divName(float rate) {
    if (rate < 0.375f) return "/4";
    if (rate < 0.75f) return "/2";
    if (rate < 1.5f) return "x1";
    return "x2";
}

// Held to the nearest rate (a song from the future with another rate plays the nearest).
inline float divSnap(float rate) {
    float best = kDivRates[0], near = rate > best ? rate - best : best - rate;
    for (int i = 1; i < kDivChoices; ++i) {
        const float d = rate > kDivRates[i] ? rate - kDivRates[i] : kDivRates[i] - rate;
        if (d < near) near = d, best = kDivRates[i];
    }
    return best;
}

// One click, `by` +1 or -1 through /4, /2, x1, x2. It stops at each end.
inline float divStep(float rate, int by) {
    int at = 0;
    float near = rate > kDivRates[0] ? rate - kDivRates[0] : kDivRates[0] - rate;
    for (int i = 1; i < kDivChoices; ++i) {
        const float d = rate > kDivRates[i] ? rate - kDivRates[i] : kDivRates[i] - rate;
        if (d < near) near = d, at = i;
    }
    at += by;
    if (at < 0) at = 0;
    if (at >= kDivChoices) at = kDivChoices - 1;
    return kDivRates[at];
}

} // namespace apotheca
