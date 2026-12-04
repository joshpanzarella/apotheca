#pragma once
// TORSION: the owner's Shapetaker Torsion (a VCV Rack module: a dual phase-distortion voice with a six-stage contour,
// a sub, feedback and a chorus) as an instrument. A PHONE-ONLY kind (phone_only.hpp; docs/plans/shapetaker-ports-plan.md,
// "TORSION"). The rules are torsion_rule.hpp's.
//
// Each key is one channel of the module (engine/src/shapetaker/torsion_core.hpp, the module's own sums, held to it by
// tests/shapetaker_test.cpp and tools/shapetaker_compare/torsion.sh). The key's GATE is the module's GATE jack; its
// pitch the V/OCT jack. The module's own contour is the key's loudness and its brightness: there is no other envelope.
//
//   Keys        8 sounding (kKeys). A key struck on a free slot starts the channel fresh, its phases (PHASE FREE) and
//               its vintage drift where the strike's seed rolls them (takeSeed, so a bounce's TAKE rolls them); a
//               key struck again restarts the contour on its own slot (the module's GATE with STAGE TRIG). One that
//               finds no free slot steals the oldest let-go key, then the oldest, which fades 5 ms first. A key let
//               go walks its release; once the contour is silent it runs on kTailSeconds (the chorus, the DC
//               blocker) and its slot is let go.
//   OVERSAMPLE  the module's (1X, 2X, 4X): the voice worked at that rate and brought down by the house's half-bands.
//   Knobs       every continuous setting slides there over about 10 ms, a sample at a time; a macro's new value comes
//               in a straight line over the engine's 512-sample macro tick.
//   Sleep       with no key sounding it does no work (exact zeros out). A key struck into that silence starts the
//               VINTAGE hiss and clock bleed from their tops, so it sounds the same whatever played before.

#include <cstdint>
#include <memory>

#include "instrument.hpp"
#include "torsion_rule.hpp"

namespace apotheca {

struct TorsionPatch {
    int value[torsion::kSettingRoom] = {};
};

class Torsion : public Instrument {
public:
    Torsion();
    ~Torsion() override;

    void prepare(float sampleRate) override;

    static int presetCount();
    static const char* presetName(int index);
    static const char* presetCategory(int index);
    static TorsionPatch presetPatch(int index); // 0: the module as it comes, the new track's sound

    void selectPreset(int index) override;
    void setSetting(int id, int value) override;
    void setMacro(int macro, float value) override;
    void noteSeed(std::uint32_t seed) override;
    void noteOn(int note, float velocity) override;
    void noteOnFrom(int note, float velocity, int from, float seconds) override;
    void noteOff(int note) override;
    void allNotesOff() override; // every key fades out in 5 ms
    void stopNotes() override;   // every key let go, its release rings on (a bounce keeps the tail)
    void render(float* left, float* right, int frames) override;

    // For the tests and the timings.
    int keysSounding() const;
    bool sounding(int note) const;   // a key playing this note (or about to, after a stolen slot's fade)
    long samplesRendered() const;    // key-samples worked out (at the plain rate; sleep does none)
    float macroNow(int macro) const; // where a macro's straight line has got to (0..1)
    float settingNow(int id) const;  // where a setting has slid to, macros on it (the setting's units)
    float contour(int note) const;   // the key's contour (the module's stage envelope, 0..1), or -1: no such key

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace apotheca
