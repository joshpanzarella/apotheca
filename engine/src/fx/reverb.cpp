// REVERB (the type ROOM): a room on the 16-line engine (fdn.hpp; rebuilt 2026-12-01,
// docs/plans/reverb-quality.md R2). It was Schroeder's 1962 design (four combs and two smearing stages a
// side), which rang metallic, fluttered, started 30 ms late and could clip at SIZE full.
//
//   SIZE     the room, from a closet to a large room: how long its sixteen lines are (0.35 of full to
//            full: 11 to 47 ms at the usual 60%), how far its early echoes are spread (12 to 34 ms), the
//            gap before it answers (0.3 to 3 ms), and how long it rings: 0.3 to 2.4 s (1.0 s at 60%)
//   DAMPING  how soon the highs die: none (above 12 kHz they last 0.85 as long as the rest) to full
//            (above 1.5 kHz, a quarter as long)
//   MIX      from the sound alone to the room alone, at equal power
//
// Its words, number, place and settings are the old ROOM's, so TYPE carries and songs keep their
// settings; the sound is new (owner, 2026-12-01: no song is owed its old sound).

#include "fdn.hpp"

namespace apotheca {
namespace fx {

namespace {

const FdnVoice kRoom = {
    {14.50f, 15.97f, 17.59f, 19.38f, 21.34f, 23.51f, 25.90f, 28.52f, 31.42f, 34.61f, 38.12f, 41.98f, 46.24f, 50.94f, 56.11f, 61.80f},
    0.35f,         // the lines at SIZE 0: 0.35 of full
    {0.3f, 3.f},   // the gap, ms
    33.f, 0.45f,   // the early echoes: spread over 33 ms at SIZE full, and how loud
    0.2f,          // each line bent 0.2 ms either way
    1.25f, 0.354f, 0.5f, // the tail's level; how hard the lines are fed (at 2 s), and how much less in a small room
    2, -1,         // MIX is the third setting; there is no fourth
    kFdnPlain, 0.f, // SIZE is the first setting
};

FdnShape roomShape(float size, float damping, float) {
    FdnShape s;
    s.seconds = 0.3f * std::pow(8.f, size);
    s.cornerHz = 12000.f * std::pow(0.125f, damping);
    s.highs = 0.85f - 0.6f * damping;
    s.lows = 1.f;
    return s;
}

Effect* create() { return new Fdn(kReverbInfo, kRoom, roomShape); }

} // namespace

const EffectInfo kReverbInfo = {
    "REVERB", 3, {"SIZE", "DAMPING", "MIX", ""}, {0.6f, 0.5f, 0.3f, 0.f},
    "reverb", EffectFamily::Reverb, {0, 0, 0, 0}, nullptr, create, // every setting reads as a percentage
    "space", "ROOM", // the REVERB family's first type: its words are the family's
};

} // namespace fx
} // namespace apotheca
