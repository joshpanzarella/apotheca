#pragma once
// The sampler: one recording played up and down the keys, eight notes at a
// time. At its ROOT key the recording plays as it was made; an octave up it
// plays twice as fast and half as long.
//
// A key plays the recording from START to END and stops, the last kEndFadeMs faded out (or, with LOOP on,
// goes round from LOOP START to END for as long as the key is held, the jump blended over kLoopBlendMs; LOOP
// START is START until it is moved past it, so the attack plays once). Letting go fades it over RELEASE.
// END is never before START: a note plays at least kLeastSpan percent of the recording (playedEnd).
//
// A multisample: up to kMaxZones recordings, each with the key it was made
// at (its root) and the keys it plays (lo..hi, which cover every key between
// them). A key plays its zone's recording, transposed from the zone's root;
// ROOT moves the whole set as it moves one recording (60: none). START, END,
// LOOP and the fades work as above, on each zone's own recording.
//
// Chopped instead: the one recording in 16 even slices from C1 up, each at its
// own pitch (PITCH moves every slice together). START, END and LOOP work
// within the slice played. Never with a multisample: zones win.

#include <string>
#include <vector>

#include "envelope.hpp"
#include "apotheca/slide.hpp"
#include "apotheca/instrument.hpp"

namespace apotheca {

namespace sampler {
enum Setting {
    Root,    // the key that plays the recording at its own pitch: 0..127
    Tune,    // cents, -100..100
    Start,   // where a note begins in the recording: 0..100 percent
    Attack,  // fade in: 0..100 (a millisecond to two seconds)
    Release, // fade out when the key is let go: 0..100 (five milliseconds to four seconds)
    Loop,    // 0 off, 1 on
    Level,   // 0..100
    End,     // where a note ends in the recording: 1..100 percent (owner, 2026-11-15). Appended: ids are in songs
    LoopStart, // where LOOP goes back to: 0..100 percent, never before START (0: START itself, as before it was; S4, 2026-11-25)
    kSettings
};
constexpr int kLeastSpan = 1; // END is at least this many percent after START (the screen holds them so)
// Where a note ends, as played: END, or kLeastSpan after START where END is not after it (a song
// file may say so; the screen never does).
inline int playedEnd(int start, int end) { return end < start + kLeastSpan ? start + kLeastSpan : end; }
// Where LOOP goes back to, as played: LOOP START, but never before START (so 0, its usual, is START itself, to
// the bit) and never closer to END than kLeastSpan.
inline int playedLoop(int start, int loopStart, int end) {
    const int last = playedEnd(start, end) - kLeastSpan;
    const int at = loopStart < last ? loopStart : last;
    return at > start ? at : start;
}
// A setting turned to `value`, as it is kept. START or END: held kLeastSpan short of the other, so they never
// cross. LOOP START: at or before START it is 0 (its usual, START itself, so the song writes no 9th number that
// plays as the usual), else where it plays (playedLoop). The one rule for whatever turns them: the device's
// screen and the sound-designer page.
inline int heldApart(int id, int value, int start, int end) {
    if (id == Start && value > end - kLeastSpan) return end - kLeastSpan;
    if (id == End && value < start + kLeastSpan) return start + kLeastSpan;
    if (id == LoopStart) return value <= start ? 0 : playedLoop(start, value, end);
    return value;
}
// At the jump back, the end of the part looped is blended into what follows LOOP START over this long (or a third of
// the part looped, if that is shorter), so the jump never clicks: only with LOOP on (S4, 2026-11-25).
constexpr float kLoopBlendMs = 10.f;
// A note that reaches END (LOOP off) fades over this much of the recording before it, so it never stops dead
// (S4, 2026-11-25; the drum lanes' end fades too). Only the last few ms of a note: the rest is as it was, to the bit.
constexpr float kEndFadeMs = 3.f;
int settingMin(int id);
int settingMax(int id);
int settingDefault(int id);
constexpr int kVoices = 8;
constexpr float kVoiceGain = 0.6f; // a full-level note at full velocity; chords have room
constexpr int kMaxZones = 48;      // recordings in a multisample, at most (24 before velocity layers, 2026-11-24)...
constexpr int kMaxZoneNotes = 24;  // ...on this many notes at most...
constexpr int kMaxLayers = 4;      // ...each with at most this many velocity layers
constexpr int kChopSlices = 16;    // ...and in a chop, always sixteen, from kChopBase up
constexpr int kChopBase = 24;      // C1 plays the first slice
struct SampleZone {
    std::vector<float> data; // the zone's recording, mono (or its left side), at the engine's rate
    std::vector<float> right; // a stereo recording's right side, as long as `data`; empty: mono (STEREO, 2026-11-28)
    int root = 60;           // the key it was made at: it plays untransposed there
    int lo = 0, hi = 127;    // the keys that play it
    float top = 1.f;         // the loudest note (velocity, 0..1) that plays it: a note's softer layers come first
    std::string name;        // the file it was read from, for the picture (LaneSound's zoneViews)
};
struct SampleZoneSet {
    // By root, lowest first, and a root's layers softest first (by `top`: the last is 1); lo..hi join with no
    // gaps, and a root's layers share theirs.
    std::vector<SampleZone> zones;
};
}

class Sampler : public Instrument {
public:
    Sampler();
    void prepare(float sampleRate) override;
    void selectPreset(int) override {}      // it has none: its sound is its recording
    void setMacro(int, float) override {}
    void setSetting(int id, int value) override;
    void noteOn(int note, float velocity) override;
    void noteOnFrom(int note, float velocity, int from, float seconds) override;
    void noteOff(int note) override;
    void allNotesOff() override;
    void chokeAll() override;
    void setSample(const float* data, int length, const float* right = nullptr) override;
    void setZones(const sampler::SampleZoneSet* zones) override;
    void setChopped(bool chopped) override;
    void render(float* left, float* right, int frames) override;

private:
    struct Voice {
        int note = -1;       // -1: free
        const float* data = nullptr; // what it reads: its zone's recording, or the one recording
        const float* right = nullptr; // ...and its right side, a stereo one's; nullptr: mono
        int length = 0;
        double spanFrom = 0.0, spanTo = 0.0; // the part it may read: a chop's slice, else the whole
        double position = 0.0, step = 1.0;
        float gain = 0.f;    // velocity
        float fade = 1.f;    // multiplies the gain; falls while choked
        float fadeStep = 0.f; // 0: not choking
        envelope::Envelope env; // the shared one (envelope.hpp): attack, full while held, release
        Slide slide;         // a glide still on its way to this voice's pitch
        unsigned age = 0;    // for choosing which to take when all eight are busy
    };
    const float* data_ = nullptr;
    const float* right_ = nullptr; // the one recording's right side (stereo); nullptr: mono
    int length_ = 0;
    template <bool kStereo>
    void renderVoice(Voice& v, float* left, float* right, int frames);
    const std::vector<sampler::SampleZone>* zones_ = nullptr; // a multisample's zones, or null for one recording
    bool chopped_ = false;                                        // ...played as 16 slices from C1 up (never with zones: they win)
    int value_[sampler::kSettings];
    Voice voices_[sampler::kVoices];
    unsigned clock_ = 0;
    float sampleRate_ = 48000.f;
    envelope::Shape shape_;
    float level_ = 0.8f;
};

} // namespace apotheca
