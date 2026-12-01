// BLOOM: a TYPE of REVERB. A reverb that swells in slowly after the sound,
// instead of starting with it: a hit is heard dry, then its reverb rises out
// of nothing over BLOOM and falls away by DECAY. A held chord gathers a cloud
// under it. (Voiced on the 16-line engine, fx/fdn.hpp, since 2026-12-01; it was
// an 8-line tank, fx/tank.hpp. docs/plans/reverb-quality.md, "BLOOM and
// SHIMMER as built".)
//
//   BLOOM   how long the swell takes: 0.05 to 4 seconds. Short, it is a soft
//           reverb whose start is blurred; long, the reverb comes in like a
//           slow fade-in under the music. It is what makes BLOOM itself
//   DECAY   how long the tail lasts once it has swelled: 0.3 to 20 seconds, a
//           real time (RT60), read and set as HALL's and PLATE's are
//   TONE    low: dark, the highs die soon. High: bright
//   MIX     from the sound alone to the reverb alone, at equal power
//
// HOW: the sound (left and right together) goes in through a line of the last
// BLOOM seconds read at 64 places spread unevenly over it (so no rhythm), each
// later one louder than the one before (a straight rise, from 1/64 to full;
// their squares add to 1), then through six smearing stages a side into the
// sixteen lines. The swell is the old BLOOM's, to its taps; the lines are
// HALL's at one size, with no early echoes (they would answer at once). BLOOM
// turned while sounding moves the taps, never faster than half a sample a
// sample, and the sound in them bends in pitch on the way (at most an octave
// down): from 0.05 s to 4 s takes about 8 seconds.
//
// ASLEEP once nothing has come in for as long as its swell's ring and a
// quarter of a second, and nothing worth the name goes round (fdn.hpp): woken,
// it is a fresh one.

#include "fdn.hpp"

namespace apotheca {
namespace fx {

namespace {

constexpr float kShortest = 0.3f, kLongest = 20.f; // DECAY, seconds (HALL's and PLATE's)

float decaySeconds(float setting) { return kShortest * std::pow(kLongest / kShortest, clamp01(setting)); }

const FdnVoice kBloom = {
    {23.75f, 26.32f, 29.17f, 32.33f, 35.83f, 39.71f, 44.01f, 48.77f, 54.05f, 59.90f, 66.39f, 73.58f, 81.54f, 90.37f, 100.16f, 111.00f}, // HALL's
    0.4f,          // (as HALL)
    {0.f, 0.f},    // no gap: the swell is its own
    0.f, 0.f,      // no early echoes
    0.2f,          // each line bent 0.2 ms either way
    1.55f, 0.46f, 0.5f, // the tail's level; how hard the lines are fed (at 2 s: the study's chord and snare about as loud as the old one's), and how much less in a small room
    3, 2,          // MIX is the fourth setting; TONE the third
    kFdnBloom, 0.8f, // the lines stand at HALL's SIZE 80% (21 to 98 ms)
};

FdnShape bloomShape(float, float decay, float tone) {
    FdnShape s;
    s.seconds = decaySeconds(decay);
    s.cornerHz = 1200.f * std::pow(15.f, tone); // (the old BLOOM's: 1.2 to 18 kHz)
    s.highs = 0.5f;
    s.lows = 1.f;
    return s;
}

void reading(int index, float v, const float*, char* out, int size) {
    if (index == 0) {
        const float seconds = bloomSeconds(v);
        std::snprintf(out, static_cast<std::size_t>(size), seconds < 0.995f ? "%.2f S" : "%.1f S", static_cast<double>(seconds));
        return;
    }
    if (index != 1) return readPercent(v, out, size);
    const float seconds = decaySeconds(v);
    std::snprintf(out, static_cast<std::size_t>(size), seconds < 9.95f ? "%.1f S" : "%.0f S", static_cast<double>(seconds));
}

Effect* create() { return new Fdn(kBloomInfo, kBloom, bloomShape); }

} // namespace

const EffectInfo kBloomInfo = {
    "BLOOM", 4, {"BLOOM", "DECAY", "TONE", "MIX"}, {0.6f, 0.55f, 0.6f, 0.3f}, // a 0.69 s swell, 3.0 s of tail
    "bloom", EffectFamily::Reverb, {0, 0, 0, 0}, reading, create,
    "", "BLOOM",
};

void bloomTapAt(int k, float* at, float* gain) {
    static BloomTap taps[kBloomTaps];
    static bool made = false;
    if (!made) bloomTaps(taps), made = true;
    *at = taps[k].at, *gain = taps[k].gain;
}

} // namespace fx
} // namespace apotheca
