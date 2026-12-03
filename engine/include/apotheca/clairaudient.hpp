#pragma once
// CLAIRAUDIENT: the owner's Shapetaker Clairaudient (a VCV Rack module) as an instrument. A PHONE-ONLY
// kind (phone_only.hpp; docs/plans/shapetaker-ports-plan.md). The rules are clairaudient_rule.hpp's.
//
// Each key is one channel of the module: two sigmoid oscillators, V and Z, each two copies a FINE apart
// (A to the left, B to the right), crossfaded, through the formant section, oversampled (4X as the module's
// default) and brought down by the house's half-band filters (the module uses Rack's decimators). The oscillators are the module's own code
// (engine/src/shapetaker/clairaudient_core.hpp), held to it by tests/shapetaker_test.cpp. What the module
// does not have, a key needs: the shared envelope (envelope.hpp) and a level.
//
//   Keys      8 sounding (kKeys). A key struck on a free slot starts its oscillators fresh (phase 0); one
//             that finds none steals the oldest let-go key, then the oldest, which fades 5 ms first.
//   Knobs     every setting (the patch, a macro on it) slides there over about 10 ms, a sample at a time;
//             the module itself reads them every 32 samples, counted from the synth's start. So the sound
//             does not hang on how it is cut into blocks.
//   Dice      the module rolls for its drift, noise and REV. CHANCE; here they start from fixed numbers, so
//             Play from the top is the same sound.
//   Sleep     with no key sounding it does no work but count samples (exact zeros out).

#include <memory>

#include "clairaudient_rule.hpp"
#include "instrument.hpp"

namespace apotheca {

struct ClairaudientPatch {
    int value[clairaudient::kSettingRoom] = {};
};

class Clairaudient : public Instrument {
public:
    Clairaudient();
    ~Clairaudient() override;

    void prepare(float sampleRate) override;

    static int presetCount();
    static const char* presetName(int index);
    static const char* presetCategory(int index);
    static ClairaudientPatch presetPatch(int index); // 0: the module as it comes, the new track's sound

    void selectPreset(int index) override;
    void setSetting(int id, int value) override;
    void setMacro(int macro, float value) override;
    void noteOn(int note, float velocity) override;
    void noteOnFrom(int note, float velocity, int from, float seconds) override;
    void noteOff(int note) override;
    void allNotesOff() override; // every key fades out in 5 ms
    void stopNotes() override;   // every key let go, its RELEASE rings on (a bounce keeps the tail)
    void render(float* left, float* right, int frames) override;

    // For the tests and the timings.
    int keysSounding() const;
    bool sounding(int note) const; // a key playing this note (or about to, after a stolen slot's fade)
    long samplesRendered() const;  // samples a key was worked out for (sleep does none)
    float macroNow(int macro) const;  // where a macro's straight line has got to (0..1)
    float settingNow(int id) const;   // where a setting has slid to, macros on it (the setting's units)

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace apotheca
