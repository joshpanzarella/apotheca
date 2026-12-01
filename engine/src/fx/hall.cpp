// HALL: a large room on the 16-line engine (fdn.hpp; rebuilt 2026-12-01, docs/plans/reverb-quality.md R1).
//
//   SIZE    the room: how long its sixteen lines are (0.4 of full size to full: 18 to 84 ms at the usual
//           60%), how far its early echoes are spread (21 to 53 ms), and the gap before it answers
//           (2 to 24 ms)
//   DECAY   how long the tail lasts: 0.3 to 20 seconds, a real time (RT60, the time to fall 60 dB, in the
//           middle), whatever SIZE is
//   TONE    low: dark (above a corner of 1.5 kHz the tail lasts a quarter as long). The middle: a real
//           hall's (corner 4.2 kHz, the highs last half as long, the lows a fifth longer). High: bright
//           (corner 12 kHz, the highs three quarters), and above the middle the lows are thinned (0.8 of
//           DECAY at full)
//   MIX     from the sound alone to the room alone, at equal power
//
// Its words, number, place and settings are the old HALL's (an 8-line FDN), so TYPE carries and songs
// keep their settings; the sound is new (owner, 2026-12-01: no song is owed its old sound).

#include "fdn.hpp"

namespace apotheca {
namespace fx {

namespace {

constexpr float kShortest = 0.3f, kLongest = 20.f; // DECAY, seconds

float decaySeconds(float setting) { return kShortest * std::pow(kLongest / kShortest, clamp01(setting)); }

const FdnVoice kHall = {
    {23.75f, 26.32f, 29.17f, 32.33f, 35.83f, 39.71f, 44.01f, 48.77f, 54.05f, 59.90f, 66.39f, 73.58f, 81.54f, 90.37f, 100.16f, 111.00f},
    0.4f,          // the lines at SIZE 0: 0.4 of full
    {2.f, 24.f},   // the gap, ms
    52.6f, 0.18f,  // the early echoes: spread over 52.6 ms at SIZE full (40 at the usual 60%), and how loud
    0.3f,          // each line bent 0.3 ms either way
    1.55f, 0.354f, 0.5f, // the tail's level; how hard the lines are fed (at 2 s), and how much less in a small room
    3, 2,          // MIX is the fourth setting; TONE the third
    kFdnPlain, 0.f, // SIZE is the first setting
};

FdnShape hallShape(float, float decay, float tone) {
    FdnShape s;
    s.seconds = decaySeconds(decay);
    s.cornerHz = 1500.f * std::pow(8.f, tone);
    s.highs = 0.3f + 0.5f * tone;
    s.lows = tone > 0.5f ? 1.2f - 0.8f * (tone - 0.5f) : 1.2f;
    return s;
}

void reading(int index, float v, const float*, char* out, int size) {
    if (index != 1) return readPercent(v, out, size);
    const float seconds = decaySeconds(v);
    std::snprintf(out, static_cast<std::size_t>(size), seconds < 9.95f ? "%.1f S" : "%.0f S", static_cast<double>(seconds));
}

Effect* create() { return new Fdn(kHallInfo, kHall, hallShape); }

} // namespace

const EffectInfo kHallInfo = {
    "HALL", 4, {"SIZE", "DECAY", "TONE", "MIX"}, {0.6f, 0.45f, 0.5f, 0.3f}, // 2.0 seconds
    "hall", EffectFamily::Reverb, {0, 0, 0, 0}, reading, create,
    "", "HALL",
};

} // namespace fx
} // namespace apotheca
