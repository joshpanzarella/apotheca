#pragma once
// LEGION: the owner's Shapetaker Legion (a VCV Rack module, a chaotic super saw) as an instrument. A PHONE-ONLY
// kind (phone_only.hpp; docs/plans/shapetaker-ports-plan.md, "LEGION"). The rules are legion_rule.hpp's.
//
// Each key is one voice of the module: seven saws on Szabo's detune table and mix law, which DRIFT and
// FEEDBACK pull apart and COUPLING (and LOCK) pull together. The saws are the module's own code
// (engine/src/shapetaker/legion_core.hpp), held to it by tests/shapetaker_test.cpp. What the module does not
// have, a key needs: the shared envelope (envelope.hpp) and a level.
//
//   Keys        8 sounding (kKeys). A key struck on a free slot starts its saws fresh, each at a place its own
//               roll gives (the strike's seed: takeSeed, so a bounce's TAKE rolls them); a key struck again
//               runs on, or is scattered or aligned by START. One that finds no free slot steals the oldest
//               let-go key, then the oldest, which fades 5 ms first.
//   OVERSAMPLE  1X is the module's sums sample for sample (then the DC blocker, legion_rule.hpp). At 2X and up
//               every key's saws are worked at that rate, summed, and brought down an octave at a time by the
//               house's half-band filters (fx::Halfband):
//               the saws' edges and the soft limit alias less; a short filter (legion.cpp's Top) then puts back
//               the fall the module's own edge smoothing gives the top octave at 1X, so the tone is the module's.
//   Knobs       every setting (the patch, a macro on it) slides there over about 10 ms, a sample at a time; a
//               macro's new value comes in a straight line over the engine's 512-sample macro tick. So the
//               sound does not hang on how it is cut into blocks.
//   Sleep       with no key sounding it does no work (exact zeros out).

#include <cstdint>
#include <memory>

#include "instrument.hpp"
#include "legion_rule.hpp"

namespace apotheca {

struct LegionPatch {
    int value[legion::kSettingRoom] = {};
};

class Legion : public Instrument {
public:
    Legion();
    ~Legion() override;

    void prepare(float sampleRate) override;

    static int presetCount();
    static const char* presetName(int index);
    static const char* presetCategory(int index);
    static LegionPatch presetPatch(int index); // 0: the module as it comes, the new track's sound
    // What the module's own knobs read, for the app's readings (on the app thread; the first call builds a table).
    static float detuneCents(int detune); // DETUNE (0..100): half the outer saws' spread, in cents
    static float mixDb(int mix);          // MIX (0..100): the side saws against the centre one, in dB
    static float driftCents(int drift);   // DRIFT (0..100): how far each saw wanders, in cents (0: none)

    void selectPreset(int index) override;
    void setSetting(int id, int value) override;
    void setMacro(int macro, float value) override;
    void noteSeed(std::uint32_t seed) override;
    void noteOn(int note, float velocity) override;
    void noteOnFrom(int note, float velocity, int from, float seconds) override;
    void noteOff(int note) override;
    void allNotesOff() override; // every key fades out in 5 ms
    void stopNotes() override;   // every key let go, its RELEASE rings on (a bounce keeps the tail)
    void render(float* left, float* right, int frames) override;

    // For the tests and the timings.
    int keysSounding() const;
    bool sounding(int note) const; // a key playing this note (or about to, after a stolen slot's fade)
    long samplesRendered() const;  // key-samples worked out (at the plain rate; sleep does none)
    float macroNow(int macro) const;  // where a macro's straight line has got to (0..1)
    float settingNow(int id) const;   // where a setting has slid to, macros on it (the setting's units)

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace apotheca
