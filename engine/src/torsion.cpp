// TORSION: the instrument round the owner's Shapetaker module (torsion.hpp says what it is).

#include "apotheca/torsion.hpp"

#include <cmath>
#include <cstring>

#include "apotheca/chord_rule.hpp" // chordHash: a key played by hand rolls from its count
#include "apotheca/morph_rule.hpp" // macroSlid: the house's straight line for a macro
#include "shapetaker/torsion_core.hpp"

namespace apotheca {

using namespace torsion;
namespace tc = shapetaker::torsion;
using morph::kMacroSlideSamples;
using morph::macroSlid;

namespace {

struct Preset {
    const char* name;
    const char* category;
    int value[kSettings]; // every setting, in torsion_rule.hpp's order
};

// The first is the module as it comes (settingUsual). The other 25 are THE OWNER'S: the module's own factory presets
// (Shapetaker's presets/Torsion/, Bass, Bells, Keys, Leads, Pads, five each), every knob and menu item carried over
// (made by a script from the .vcvm files, 2026-12-04). Two things are near, not exact: a knob the module keeps to four
// places is kept here to a hundredth (STAGE TIME and the stage RATEs: within 1% of the owner's times), and DETUNE to
// a fifth of a cent (every preset's is whole cents). TUNE and LEVEL are the port's (0).
const Preset kPresets[] = {
    {"As It Comes", "BASIC", {0, 0, 1, 0, 0, 0, 0, 0, 0, 50, 0, 0, 0, 0, 0, 1, 100, 100, 50, 50, 0, 0, 6, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 2, 0}},
    {"Wedge", "BASS", {-1, 0, 1, 15, 3, 3, 1, 115, 82, 22, 20, 0, 0, 1, 1, 1, 100, 52, 20, 6, 0, 0, 2, 4, -9, 85, 45, 15, 0, 0, 0, 0, 0, 0, 1, 1, 0}},
    {"Deep Circle", "BASS", {-2, 0, 0, 0, 0, 0, 0, 160, 42, 0, 0, 0, 0, 1, 0, 0, 100, 85, 55, 20, 5, 0, 3, 5, 3, 45, 20, 0, -20, 0, 0, 0, 0, 0, 1, 1, 0}},
    {"Growl", "BASS", {-1, 0, 1, 25, 1, 1, 0, 90, 90, 12, 50, 1, 1, 1, 1, 1, 100, 74, 52, 32, 12, 0, 4, 6, 14, 60, 30, 5, 0, 0, 0, 0, 0, 1, 1, 2, 0}},
    {"Knock", "BASS", {-1, 0, 3, 0, 4, 2, 2, 80, 95, 0, 0, 3, 2, 0, 1, 0, 100, 40, 10, 0, 0, 0, 1, 3, -35, 90, 50, 20, 0, 0, 0, 0, 0, 0, 1, 1, 0}},
    {"Rubber", "BASS", {-1, 0, 1, 20, 2, 2, 0, 105, 95, 30, 28, 2, 0, 1, 0, 1, 100, 66, 42, 24, 8, 0, 4, 6, -4, 40, 18, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0}},
    {"Bell Tower", "BELLS", {0, 0, 4, 70, 1, 4, 2, 0, 92, 0, 0, 3, 2, 0, 1, 0, 100, 62, 38, 18, 6, 0, 1, 6, -14, 80, 0, -20, -30, -30, 0, 0, 0, 0, 1, 2, 0}},
    {"Wood", "BELLS", {0, 0, 1, 0, 4, 4, 1, 55, 100, 0, 0, 0, 0, 0, 1, 0, 100, 28, 0, 0, 0, 0, 1, 2, -60, 89, 49, 29, -11, -11, -11, 0, 0, 0, 1, 1, 0}},
    {"Gamelan", "BELLS", {0, 0, 4, 85, 3, 4, 2, 0, 88, 0, 38, 1, 1, 0, 1, 1, 100, 52, 28, 12, 0, 0, 1, 4, -30, 90, 60, 30, 0, 0, 0, 0, 0, 1, 1, 2, 0}},
    {"Tom", "BELLS", {-1, 0, 0, 0, 1, 1, 1, 75, 100, 64, 0, 2, 3, 0, 1, 0, 100, 42, 12, 0, 0, 0, 1, 3, -39, 90, 50, 30, 0, 0, 0, 0, 0, 0, 1, 1, 0}},
    {"Chime Cycle", "BELLS", {0, 0, 1, 55, 2, 2, 0, 0, 86, 0, 0, 0, 0, 1, 0, 0, 100, 22, 82, 18, 62, 12, 6, 6, -6, 50, 50, 40, 40, 30, 0, 1, 1, 0, 1, 1, 0}},
    {"Tine", "KEYS", {0, 0, 1, 25, 3, 3, 0, 28, 78, 14, 0, 0, 0, 1, 1, 0, 100, 58, 34, 16, 5, 0, 3, 6, -2, 65, 25, 0, -20, -30, 0, 0, 1, 0, 1, 1, 0}},
    {"Glass Bell", "KEYS", {0, 0, 3, 30, 1, 1, 0, 18, 92, 0, 0, 0, 3, 1, 1, 0, 100, 72, 44, 22, 7, 0, 3, 6, -34, 75, 30, 0, -20, -30, 0, 0, 1, 0, 1, 2, 0}},
    {"Velvet", "KEYS", {0, 0, 1, 20, 2, 2, 0, 45, 90, 24, 14, 0, 0, 1, 1, 0, 100, 55, 38, 32, 14, 0, 4, 6, -14, 70, 10, -10, -20, 0, 0, 0, 1, 1, 1, 1, 0}},
    {"Positive", "KEYS", {0, 0, 2, 0, 2, 2, 0, 75, 86, 0, 0, 2, 0, 0, 0, 0, 100, 100, 94, 92, 90, 88, 5, 6, -48, 55, 0, 0, 0, 20, 20, 0, 0, 0, 1, 1, 0}},
    {"Clav", "KEYS", {0, 0, 1, 0, 4, 3, 1, 18, 100, 40, 18, 1, 2, 1, 1, 1, 100, 44, 26, 10, 0, 0, 2, 4, -21, 85, 35, 5, 0, 0, 0, 0, 0, 0, 1, 1, 0}},
    {"Brass", "LEADS", {0, 0, 1, 30, 1, 1, 0, 35, 95, 18, 16, 0, 0, 1, 1, 0, 88, 100, 92, 88, 70, 0, 4, 6, 6, 30, 10, 0, -10, -20, 0, 0, 1, 0, 1, 2, 0}},
    {"Reed", "LEADS", {0, 0, 1, 20, 3, 3, 1, 40, 80, 34, 0, 0, 0, 1, 1, 0, 100, 88, 78, 72, 55, 0, 4, 6, 7, 50, 20, 0, -10, -20, 0, 0, 1, 0, 1, 1, 0}},
    {"Breath", "LEADS", {0, 0, 1, 15, 0, 0, 0, 20, 40, 0, 0, 0, 3, 1, 0, 0, 70, 100, 90, 84, 62, 0, 4, 6, -15, -25, 0, 0, -10, -20, 0, 0, 1, 0, 0, 1, 0}},
    {"Sync Scream", "LEADS", {0, 0, 1, 10, 1, 4, 2, 28, 96, 8, 60, 1, 1, 1, 1, 1, 100, 92, 82, 76, 60, 0, 4, 6, 4, 60, 30, 10, 0, -10, 0, 0, 0, 1, 1, 2, 0}},
    {"Octave Cross", "LEADS", {0, 0, 3, 45, 0, 2, 0, 0, 94, 0, 24, 1, 1, 1, 1, 0, 100, 82, 72, 66, 52, 0, 4, 6, -10, 30, 10, 0, -10, -20, 0, 0, 1, 0, 1, 2, 0}},
    {"Aurora", "PADS", {0, 0, 1, 50, 2, 2, 0, 38, 92, 0, 0, 0, 0, 1, 0, 0, 70, 100, 84, 88, 62, 0, 4, 6, -60, -55, -45, -35, -35, -25, -5, 0, 1, 0, 0, 1, 0}},
    {"Resonant Sky", "PADS", {0, 0, 3, 60, 1, 1, 0, 28, 84, 32, 22, 0, 3, 1, 0, 0, 60, 96, 78, 82, 52, 0, 4, 6, -60, -57, -52, -47, -42, -37, -27, 0, 1, 1, 0, 2, 0}},
    {"Halo", "PADS", {0, 0, 2, 60, 0, 0, 0, 0, 100, 0, 0, 1, 1, 1, 0, 0, 48, 98, 72, 84, 56, 0, 4, 6, -60, -47, -44, -42, -39, -37, -22, 0, 1, 0, 0, 2, 0}},
    {"Cathedral", "PADS", {0, 0, 0, 40, 4, 4, 0, 85, 90, 0, 36, 2, 2, 0, 0, 1, 56, 82, 94, 74, 52, 0, 5, 6, -60, -71, -66, -61, -56, -51, -36, 0, 1, 1, 0, 1, 0}},
    {"Slow Torsion", "PADS", {0, 0, 1, 35, 3, 3, 0, 0, 80, 54, 0, 0, 1, 1, 0, 0, 40, 78, 100, 62, 82, 0, 6, 6, -60, -72, -69, -67, -64, -62, -42, 1, 1, 0, 0, 1, 0}},
};
constexpr int kPresetCount = static_cast<int>(sizeof kPresets / sizeof kPresets[0]);

// A key played by hand (no seed handed over): the count of such keys since allNotesOff.
inline std::uint32_t liveSeed(std::uint32_t n) { return chordHash(n * 0x9E3779B1u + 0x7051u); }

} // namespace

struct Torsion::State {
    struct Key {
        int note = -1;             // the key it plays, -1 free
        long struck = 0;           // when (samples since start): the oldest is stolen first
        bool held = false;
        float velocity = 0.f;
        double pitch = 60.0, pitchTo = 60.0, pitchStep = 0.0; // in keys; a GLIDE slides pitch to pitchTo
        long slideLeft = 0;
        bool retrig = false;       // struck again on its own slot: the contour starts again (the next sample)
        long tailLeft = -1;        // once silent and let go: samples left before the slot is let go (-1: not yet)
        // A stolen key fades out first (kFadeSeconds), then takes the next note: `next*`.
        long fadeLeft = 0;
        int nextNote = -1;
        float nextVelocity = 0.f;
        double nextFrom = -1.0, nextSeconds = 0.0;
        std::uint32_t nextSeed = 0;
        bool nextHeld = true;
        bool sounding() const { return note >= 0; }
    };

    tc::Module core;
    tc::Knobs knobs;
    float aim[kSettings] = {};     // each setting's own value with its macro on it, in the setting's units
    TorsionPatch patch;
    float macro[kMacros] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    float macroFrom[kMacros] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    long macroSince[kMacros] = {kMacroSlideSamples, kMacroSlideSamples, kMacroSlideSamples, kMacroSlideSamples,
                                kMacroSlideSamples, kMacroSlideSamples, kMacroSlideSamples, kMacroSlideSamples};
    bool macroMoving = false;
    float now[kSettings] = {};     // where each slides (setting units)
    bool settled = true;
    Key keys[kKeys];
    float sampleRate = 48000.f;
    float slideK = 0.f;
    long clock = 0, rendered = 0;
    float gain = kOutputGain;
    std::uint32_t seedNext = 0, liveCount = 0;
    bool seedGiven = false;

    State() {
        core.prepare(sampleRate);
        load(presetPatch(0));
        snap();
    }

    static TorsionPatch presetPatch(int index) {
        TorsionPatch p;
        if (index < 0 || index >= kPresetCount) index = 0;
        for (int i = 0; i < kSettings; ++i) p.value[i] = settingHeld(i, kPresets[index].value[i]);
        return p;
    }
    void load(const TorsionPatch& p) {
        patch = p;
        work();
    }
    void work() {
        for (int i = 0; i < kSettings; ++i) aim[i] = static_cast<float>(settingHeld(i, patch.value[i]));
        for (int m = 0; m < kMacros; ++m) bend(m);
        settled = false;
        gain = kOutputGain * std::pow(10.f, aim[Level] / 20.f);
    }
    float macroNow(int m) const { return macroSlid(macroFrom[m], macro[m], macroSince[m]); }
    void bend(int m) {
        const int s = macroSetting(m);
        aim[s] = macroBent(static_cast<float>(settingHeld(s, patch.value[s])), macroNow(m), static_cast<float>(settingMin(s)),
                           static_cast<float>(settingMax(s)));
    }
    bool anySounding() const {
        for (const Key& key : keys)
            if (key.sounding()) return true;
        return false;
    }
    void setMacro(int m, float value) {
        const float was = macroNow(m);
        macro[m] = value;
        if (anySounding() && was != value) {
            macroFrom[m] = was;
            macroSince[m] = 0;
            macroMoving = true;
        } else {
            macroSince[m] = kMacroSlideSamples;
        }
        work();
    }
    void endLines() {
        for (long& since : macroSince) since = kMacroSlideSamples;
        macroMoving = false;
    }
    void macroStep() {
        bool moving = false;
        for (int m = 0; m < kMacros; ++m) {
            if (macroSince[m] >= kMacroSlideSamples) continue;
            ++macroSince[m];
            bend(m);
            moving = moving || macroSince[m] < kMacroSlideSamples;
        }
        macroMoving = moving;
        settled = false;
    }
    void snap() {
        for (int i = 0; i < kSettings; ++i) now[i] = aim[i];
        settled = true;
        toKnobs();
    }
    // The continuous ones glide; the choices jump. Lands exactly.
    void slide() {
        if (settled) return;
        bool moving = false;
        for (int i = 0; i < kSettings; ++i) {
            if (now[i] == aim[i]) continue;
            if (settingIsChoice(i) || i == Level) {
                now[i] = aim[i];
                continue;
            }
            const float next = now[i] + (aim[i] - now[i]) * slideK;
            // Lands within a thousandth of a step of the dial, or where a float step no longer moves it (SUB's 160:
            // the step there is smaller than the float's grain, and it would hang a thousandth short for good).
            if (next == now[i] || std::fabs(aim[i] - next) < 1e-3f) now[i] = aim[i];
            else now[i] = next, moving = true;
        }
        settled = !moving;
        toKnobs();
    }
    // The settings as the module's knobs and menu read (its own units).
    void toKnobs() {
        tc::Knobs& k = knobs;
        k.coarse = now[Octave];
        k.detuneCents = detuneCents(now[Detune]);
        k.lineBRatio = static_cast<int>(now[Ratio]);
        k.hardSync = static_cast<int>(now[Sync]);
        k.torsion = now[Depth] / 100.f;
        k.symmetry = now[Symmetry] / 100.f;
        k.warpA = static_cast<int>(now[ShapeA]);
        k.warpB = static_cast<int>(now[ShapeB]);
        k.stageTime = now[Time] / 100.f;
        for (int s = 0; s < kStages; ++s) {
            k.stageLevel[s] = now[Stage1 + s] / 100.f;
            k.stageRate[s] = now[Rate1 + s] / 100.f;
        }
        k.feedback = now[Feedback] / 100.f;
        k.sub = now[Sub] / 100.f;
        k.interaction = static_cast<int>(now[Interaction]);
        k.chorus = now[Chorus] >= 0.5f;
        k.sustainStage = static_cast<int>(now[SustainStage]);
        k.endStage = static_cast<int>(now[EndStage]);
        k.loop = now[Loop] >= 0.5f;
        k.relationship = static_cast<int>(now[Relation]);
        k.keyTrack = now[KeyTrack] >= 0.5f;
        k.velocity = now[Velocity] >= 0.5f;
        k.phaseReset = now[Phase] >= 0.5f;
        k.oversample = oversampleOf(static_cast<int>(now[Oversample]));
        k.feedbackSource = static_cast<int>(now[FeedbackFrom]);
        k.vintage = now[Vintage] >= 0.5f;
    }

    int freeKey() const {
        int best = -1;
        for (int k = 0; k < kKeys; ++k)
            if (!keys[k].sounding()) return k;
        for (int pass = 0; pass < 2 && best < 0; ++pass)
            for (int k = 0; k < kKeys; ++k) {
                // (a slot fading out for a key still held counts as held: that key is not stolen before it sounds)
                if (pass == 0 && (keys[k].held || (keys[k].nextNote >= 0 && keys[k].nextHeld))) continue;
                if (best < 0 || keys[k].struck < keys[best].struck) best = k;
            }
        return best;
    }
    // A key on slot k. A free slot starts the module's channel fresh (its phases and dice from the seed).
    void start(int k, int note, float velocity, double from, double seconds, std::uint32_t seed, bool fresh) {
        Key& key = keys[k];
        if (fresh) {
            core.resetVoiceState(k, false);
            core.seedVoice(k, seed, aim[Phase] < 0.5f);
            key.retrig = false;
        } else {
            key.retrig = true; // (struck again on its own slot: the module's STAGE TRIG with GATE high)
        }
        key.note = note;
        key.held = true;
        key.struck = clock;
        key.velocity = velocity;
        key.tailLeft = -1;
        key.pitchTo = note;
        if (from >= 0.0 && seconds > 0.0) {
            key.pitch = from;
            key.slideLeft = static_cast<long>(std::ceil(seconds * sampleRate));
            key.pitchStep = (key.pitchTo - key.pitch) / static_cast<double>(key.slideLeft);
        } else {
            key.pitch = note;
            key.slideLeft = 0;
        }
    }
    void strike(int note, float velocity, double from, double seconds) {
        const std::uint32_t seed = seedGiven ? seedNext : liveSeed(liveCount++);
        seedGiven = false;
        // A key into silence starts the hiss and the clock bleed from their tops: what it sounds like is the same
        // whatever played before (the module's run on from wherever they were).
        if (!anySounding()) core.resetNoise();
        for (int k = 0; k < kKeys; ++k)
            if (keys[k].note == note && keys[k].fadeLeft == 0) {
                start(k, note, velocity, from, seconds, seed, false);
                return;
            }
        const int k = freeKey();
        if (k < 0) return;
        Key& key = keys[k];
        if (key.sounding()) {
            // Stolen: fade it, then play the new note on a fresh channel.
            if (key.fadeLeft == 0) key.fadeLeft = static_cast<long>(kFadeSeconds * sampleRate) + 1;
            key.held = false;
            key.nextNote = note, key.nextVelocity = velocity, key.nextFrom = from, key.nextSeconds = seconds, key.nextHeld = true;
            key.nextSeed = seed;
            key.struck = clock;
            return;
        }
        start(k, note, velocity, from, seconds, seed, true);
    }
    void freeSlot(int k) {
        keys[k].note = -1;
        keys[k].tailLeft = -1;
    }
};

Torsion::Torsion() : state_(new State) {}
Torsion::~Torsion() = default;

void Torsion::prepare(float sampleRate) {
    State& s = *state_;
    s.sampleRate = sampleRate > 0.f ? sampleRate : 48000.f;
    s.core.prepare(s.sampleRate);
    s.slideK = 1.f - std::exp(-1.f / (kKnobSeconds * s.sampleRate / 3.f)); // about 95% of the way in kKnobSeconds
    s.endLines();
    s.work();
    s.snap();
}

int Torsion::presetCount() { return kPresetCount; }
const char* Torsion::presetName(int index) { return index >= 0 && index < kPresetCount ? kPresets[index].name : ""; }
const char* Torsion::presetCategory(int index) { return index >= 0 && index < kPresetCount ? kPresets[index].category : ""; }
TorsionPatch Torsion::presetPatch(int index) { return State::presetPatch(index); }

void Torsion::selectPreset(int index) {
    State& s = *state_;
    for (float& m : s.macro) m = 0.5f;
    s.endLines();
    s.load(presetPatch(index));
}
void Torsion::setSetting(int id, int value) {
    if (id < 0 || id >= kSettings) return;
    state_->patch.value[id] = settingHeld(id, value);
    state_->work();
}
void Torsion::setMacro(int macro, float value) {
    if (macro < 0 || macro >= kMacros || !(value == value)) return;
    state_->setMacro(macro, value < 0.f ? 0.f : (value > 1.f ? 1.f : value));
}
void Torsion::noteSeed(std::uint32_t seed) {
    state_->seedNext = seed;
    state_->seedGiven = true;
}
void Torsion::noteOn(int note, float velocity) { state_->strike(note, velocity, -1.0, 0.0); }
void Torsion::noteOnFrom(int note, float velocity, int from, float seconds) {
    state_->strike(note, velocity, static_cast<double>(from), static_cast<double>(seconds));
}
void Torsion::noteOff(int note) {
    for (auto& key : state_->keys) {
        if (key.note == note && key.held) key.held = false;
        if (key.nextNote == note) key.nextHeld = false;
    }
}
void Torsion::allNotesOff() {
    State& s = *state_;
    s.liveCount = 0;
    for (auto& key : s.keys) {
        key.held = false;
        key.nextNote = -1;
        if (key.sounding() && key.fadeLeft == 0) key.fadeLeft = static_cast<long>(kFadeSeconds * s.sampleRate) + 1;
    }
}
void Torsion::stopNotes() {
    for (auto& key : state_->keys) key.held = false;
}

void Torsion::render(float* left, float* right, int frames) {
    State& s = *state_;
    const long fadeAll = static_cast<long>(kFadeSeconds * s.sampleRate) + 1;
    const long tailAll = static_cast<long>(kTailSeconds * s.sampleRate);
    for (int i = 0; i < frames; ++i) {
        if (s.macroMoving) s.macroStep();
        s.slide();
        ++s.clock;
        float l = 0.f, r = 0.f;
        if (s.anySounding()) {
            s.core.beginSample(s.knobs);
            for (int k = 0; k < kKeys; ++k) {
                State::Key& key = s.keys[k];
                if (!key.sounding()) continue;
                if (key.slideLeft > 0) key.pitch = --key.slideLeft == 0 ? key.pitchTo : key.pitch + key.pitchStep;
                tc::VoiceIn in;
                in.voct = octavesOf(key.pitch, s.now[Tune]);
                in.gateVolts = key.held ? gateVoltsOf(key.velocity) : 0.f;
                in.retrig = key.retrig;
                key.retrig = false;
                const tc::Stereo out = s.core.voiceSample(k, in, s.knobs);
                float level = key.velocity;
                if (key.fadeLeft > 0) level *= static_cast<float>(key.fadeLeft) / static_cast<float>(fadeAll);
                l += out.left * level;
                r += out.right * level;
                ++s.rendered;
                if ((s.clock & 255) == 0) s.core.settle(k);
                if (key.fadeLeft > 0) {
                    if (--key.fadeLeft == 0) {
                        s.freeSlot(k);
                        if (key.nextNote >= 0) {
                            const int n = key.nextNote;
                            key.nextNote = -1;
                            s.core.resetVoiceState(k, true); // (the stolen key's chorus is emptied, as the module does)
                            s.start(k, n, key.nextVelocity, key.nextFrom, key.nextSeconds, key.nextSeed, true);
                            if (!key.nextHeld) key.held = false;
                        }
                    }
                } else if (!key.held && s.core.silent(k)) {
                    // Silent and let go: the tail (the DC blocker, the chorus) rings out, then the slot is let go.
                    if (key.tailLeft < 0) key.tailLeft = tailAll;
                    if (key.tailLeft-- == 0) s.freeSlot(k);
                }
            }
        }
        left[i] = l * s.gain;
        right[i] = r * s.gain;
    }
}

int Torsion::keysSounding() const {
    int n = 0;
    for (const auto& key : state_->keys) n += key.sounding() ? 1 : 0;
    return n;
}
bool Torsion::sounding(int note) const {
    for (const auto& key : state_->keys)
        if ((key.note == note && key.fadeLeft == 0) || key.nextNote == note) return true;
    return false;
}
long Torsion::samplesRendered() const { return state_->rendered; }
float Torsion::macroNow(int macro) const { return macro >= 0 && macro < kMacros ? state_->macroNow(macro) : 0.f; }
float Torsion::settingNow(int id) const { return id >= 0 && id < kSettings ? state_->now[id] : 0.f; }
float Torsion::contour(int note) const {
    for (int k = 0; k < kKeys; ++k)
        if (state_->keys[k].note == note) return state_->core.envelope(k);
    return -1.f;
}

} // namespace apotheca
