#pragma once
// WEAVE: the macro oscillator's 24 models (third_party/eurorack/plaits, MIT) as an instrument
// (docs/plans/weave-plan.md). The rules are weave_rule.hpp's.
//
// Each key is one whole module: its 22 engines sharing 16 KB of working memory, its decay envelope and its
// low-pass gate. The engines are the module's own code; the voice round them (what the module's voice.cc does: the
// trigger, the gate, the decay, a model taken on, the modulations) is WEAVE's, after it, here.
//
//   Keys     POLY: six (kKeys). The same key struck again strikes its slot again; one that finds no free slot
//            steals the oldest let-go key, then the oldest, which fades 5 ms and starts its model afresh. MONO: one
//            key, the module itself: each note strikes it again (no fade: the model handles it, as on the module).
//   Blocks   the models work in the module's blocks of 12 samples, counted from the instrument's start: a note, a
//            knob and a macro take effect at the next one, so the sound does not hang on how it is cut into blocks.
//   Model    a key takes its model when it is struck (MODEL with its macro on it), as the module takes its MODEL
//            input on a trigger; a key sounding keeps its own.
//   Dice     each key's random numbers start at its strike from the seed handed over (takeSeed: a bounce's TAKE).
//   Rate     the models run at 48 kHz; an engine at another rate gets them through RateConverter.
//   Sleep    a key with nothing left is free; with none sounding it does no work (exact zeros out).

#include <cstdint>
#include <memory>

#include "instrument.hpp"
#include "weave_rule.hpp"

namespace apotheca {

struct WeavePatch {
    int value[weave::kSettingRoom] = {};
};

class Weave : public Instrument {
public:
    Weave();
    ~Weave() override;

    void prepare(float sampleRate) override;

    static int presetCount();
    static const char* presetName(int index);
    static const char* presetCategory(int index);
    static WeavePatch presetPatch(int index); // 0: the module as it comes (ANALOG, every knob at noon), a new track's sound

    void selectPreset(int index) override;
    void setSetting(int id, int value) override;
    void setMacro(int macro, float value) override;
    void noteSeed(std::uint32_t seed) override;
    void noteOn(int note, float velocity) override;
    void noteOnFrom(int note, float velocity, int from, float seconds) override;
    void noteOff(int note) override;
    void allNotesOff() override; // every key fades out in 5 ms
    void stopNotes() override;   // every key let go: what rings rings on (a bounce keeps the tail)
    void render(float* left, float* right, int frames) override;

    // For the tests and the timings.
    int keysSounding() const;
    bool sounding(int note) const;    // a key playing this note (or about to, after a stolen slot's fade)
    int modelOf(int note) const;      // the model a key playing this note took at its strike; -1: none
    long samplesRendered() const;     // key-samples worked out (sleep does none)
    float macroNow(int macro) const;  // where a macro's straight line has got to (0..1)
    float settingNow(int id) const;   // where a setting has slid to, macros on it (the setting's units)

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace apotheca
