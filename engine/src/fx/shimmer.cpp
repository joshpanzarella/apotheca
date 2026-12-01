// SHIMMER: a TYPE of REVERB. A reverb whose tail rises: part of it goes round
// through an octave-up shifter every trip, so a note's reverb grows a halo an
// octave above, then two, then three, thinning as it climbs (the "shimmer"
// of ambient guitar records). (Voiced on the 16-line engine, fx/fdn.hpp, since
// 2026-12-01; it was an 8-line tank, fx/tank.hpp. docs/plans/reverb-quality.md,
// "BLOOM and SHIMMER as built".)
//
//   SHIMMER  how much of the tail goes round an octave up: at none it is a
//            plain hall; at full the tail is mostly octaves
//   DECAY    how long the tail lasts: 0.3 to 20 seconds, a real time (RT60),
//            read and set as HALL's and PLATE's are. The octaves fall as fast
//            as the rest (their wait in the shifter is paid for)
//   TONE     low: dark, the highs die soon, and the octaves with them. High:
//            bright
//   MIX      from the sound alone to the reverb alone, at equal power
//
// THE SHIFTER (fdn.hpp), kept clean: four of the sixteen mixed lines are each
// cut under 40 Hz and above 7 kHz (four poles) and written to a short ring;
// two grains read it at twice the speed it is written, half a window (60 ms)
// apart, each faded in and out by sin^2 so the two always add to exactly 1.
// They read whole samples: no reading between samples, nothing smeared, an
// octave exactly. What goes round its way is turned down by DECAY for its
// trip and for its wait in the shifter: no way round is 1 or over.

#include "fdn.hpp"

namespace apotheca {
namespace fx {

namespace {

constexpr float kShortest = 0.3f, kLongest = 20.f; // DECAY, seconds (HALL's and PLATE's)

float decaySeconds(float setting) { return kShortest * std::pow(kLongest / kShortest, clamp01(setting)); }

const FdnVoice kShimmer = {
    {23.75f, 26.32f, 29.17f, 32.33f, 35.83f, 39.71f, 44.01f, 48.77f, 54.05f, 59.90f, 66.39f, 73.58f, 81.54f, 90.37f, 100.16f, 111.00f}, // HALL's
    0.4f,          // (as HALL)
    {0.f, 0.f},    // no gap
    0.f, 0.f,      // no early echoes
    0.2f,          // each line bent 0.2 ms either way
    1.55f, 0.49f, 0.5f, // the tail's level; how hard the lines are fed (at 2 s: the study's chord and snare about as loud as the old one's), and how much less in a small room
    3, 2,          // MIX is the fourth setting; TONE the third
    kFdnShimmer, 0.8f, // the lines stand at HALL's SIZE 80% (21 to 98 ms)
};

FdnShape shimmerShape(float, float decay, float tone) {
    FdnShape s;
    s.seconds = decaySeconds(decay);
    s.cornerHz = 1200.f * std::pow(15.f, tone); // (the old SHIMMER's: 1.2 to 18 kHz)
    s.highs = 0.5f;
    s.lows = 1.f;
    return s;
}

void reading(int index, float v, const float*, char* out, int size) {
    if (index != 1) return readPercent(v, out, size);
    const float seconds = decaySeconds(v);
    std::snprintf(out, static_cast<std::size_t>(size), seconds < 9.95f ? "%.1f S" : "%.0f S", static_cast<double>(seconds));
}

Effect* create() { return new Fdn(kShimmerInfo, kShimmer, shimmerShape); }

} // namespace

const EffectInfo kShimmerInfo = {
    "SHIMMER", 4, {"SHIMMER", "DECAY", "TONE", "MIX"}, {0.5f, 0.6f, 0.6f, 0.3f}, // half the way round an octave up, 3.7 s of tail
    "shimmer", EffectFamily::Reverb, {0, 0, 0, 0}, reading, create,
    "", "SHIMMER",
};

} // namespace fx
} // namespace apotheca
