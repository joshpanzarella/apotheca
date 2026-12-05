// CLAIRAUDIENT: the instrument round the owner's Shapetaker module (clairaudient.hpp says what it is).

#include "apotheca/clairaudient.hpp"

#include <cmath>
#include <cstring>

#include "apotheca/envelope.hpp"
#include "apotheca/morph_rule.hpp" // macroSlid: the house's straight line for a macro
#include "shapetaker/clairaudient_core.hpp"

namespace apotheca {

using namespace clairaudient;
using shapetaker::ClairaudientCore;
using morph::kMacroSlideSamples;
using morph::macroSlid;

namespace {

struct Preset {
    const char* name;
    const char* category;
    // Only what differs from the module as it comes: pairs of (setting, value), -1 to end.
    int changes[24];
};

// SELF: a handful to start from, each one of the module's own corners. The first is the module untouched.
const Preset kPresets[] = {
    {"As It Comes", "BASIC", {-1}},
    {"Bare Saws", "BASIC", {VShape, 0, ZShape, 0, Depth, 0, Asym, 0, Vintage, 25, ZSemi, 7, -1}},
    {"Choir Formant", "FORMANT", {Depth, 80, Ratio, 4, Width, 75, VShape, 40, ZShape, 60, -1}},
    {"Hollow Throat", "FORMANT", {Depth, 65, Ratio, 1, Asym, 80, Xfade, 30, -1}},
    {"Reverse Gnarl", "SYNC", {Sync, kSyncReverse, Chance, 70, ZSemi, 12, Xfade, 70, -1}},
    {"Mutual Fight", "SYNC", {Sync, kSyncMutual, Chance, 100, ZSemi, 5, Xfade, 60, Vintage, 70, -1}},
    {"Cross Sync Lead", "SYNC", {Sync, kSyncCross, ZSemi, 19, Xfade, 65, Release, 20, -1}},
    {"PWM Strings", "PAD", {Wave, 1, Depth, 30, Width, 90, VFine, 12, ZFine, -12, Attack, 45, Release, 60, -1}},
    {"Swap Pad", "PAD", {Fade, 1, Xfade, 50, ZSemi, 12, Width, 80, Attack, 50, Release, 65, -1}},
    {"Old Machine", "CHARACTER", {Vintage, 100, Noise, 20, VFine, 8, ZFine, 8, -1}},
};
constexpr int kPresetCount = static_cast<int>(sizeof kPresets / sizeof kPresets[0]);

} // namespace

struct Clairaudient::State {
    struct Key {
        int note = -1;             // the key it plays, -1 free
        long struck = 0;           // when (samples since start): the oldest is stolen first
        bool held = false;
        float velocity = 0.f;
        double pitch = 60.0, pitchTo = 60.0, pitchStep = 0.0; // in keys; a GLIDE slides pitch to pitchTo
        long slideLeft = 0;
        envelope::Envelope env;
        // A stolen key fades out first (kFadeSeconds), then takes the next note: `next*`.
        long fadeLeft = 0;
        int nextNote = -1;
        float nextVelocity = 0.f;
        double nextFrom = -1.0, nextSeconds = 0.0;
        bool nextHeld = true; // let go before the fade was over: it starts let go
        bool sounding() const { return note >= 0; }
    };

    ClairaudientCore core;
    ClairaudientCore::Knobs knobs; // what the core reads (slid towards `aim`)
    float aim[kSettings] = {};     // each setting's own value with its macro on it, in the setting's units
    ClairaudientPatch patch;
    float macro[kMacros] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    // FIX 4 (the plan, section 7): a macro's new value comes in a straight line over kMacroSlideSamples (512,
    // the engine's macro tick), from where it was, so a MOD's staircase of values is a line, not steps with a
    // glide on each. RELEASE (the envelope's) takes its value at once. Nothing sounding: at once.
    float macroFrom[kMacros] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    long macroSince[kMacros] = {kMacroSlideSamples, kMacroSlideSamples, kMacroSlideSamples, kMacroSlideSamples,
                                kMacroSlideSamples, kMacroSlideSamples, kMacroSlideSamples, kMacroSlideSamples};
    bool macroMoving = false;
    float now[kSettings] = {};     // where each slides (setting units)
    bool settled = true;
    envelope::Shape shape;
    Key keys[kKeys];
    float sampleRate = 48000.f;
    float slideK = 0.f;
    long clock = 0, rendered = 0;
    float gain = kOutputGain / ClairaudientCore::OUTPUT_GAIN;

    State() { load(presetPatch(0)); snap(); }

    static ClairaudientPatch presetPatch(int index) {
        ClairaudientPatch p;
        for (int i = 0; i < kSettings; ++i) p.value[i] = settingUsual(i);
        if (index < 0 || index >= kPresetCount) index = 0;
        const int* c = kPresets[index].changes;
        for (int i = 0; i + 1 < 24 && c[i] >= 0; i += 2) p.value[c[i]] = settingHeld(c[i], c[i + 1]);
        return p;
    }
    void load(const ClairaudientPatch& p) {
        patch = p;
        work();
    }
    // The patch with its macros on it (each where its line is now): where every setting is heading.
    void work() {
        for (int i = 0; i < kSettings; ++i) aim[i] = static_cast<float>(settingHeld(i, patch.value[i]));
        for (int m = 0; m < kMacros; ++m) bend(m);
        settled = false;
        shapeEnvelope();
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
        if (m != MacroRelease && anySounding() && was != value) {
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
    // A sample along the macros' lines.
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
    void shapeEnvelope() {
        shape.setFrom(aim[Attack], aim[Decay], aim[Sustain], aim[Release], sampleRate);
        gain = kOutputGain / ClairaudientCore::OUTPUT_GAIN * std::pow(10.f, aim[Level] / 20.f); // volts to Apotheca's 1.0
    }
    void snap() {
        for (int i = 0; i < kSettings; ++i) now[i] = aim[i];
        settled = true;
        toKnobs();
    }
    // A sample's slide: the continuous ones glide, the steps (octaves, choices) jump. Lands exactly.
    void slide() {
        if (settled) return;
        bool moving = false;
        for (int i = 0; i < kSettings; ++i) {
            if (now[i] == aim[i]) continue;
            const bool glides = i == VFine || i == ZFine || i == VShape || i == ZShape || i == Xfade || i == Chance || i == Depth || i == Asym ||
                                i == Width || i == Vintage || i == Noise;
            if (!glides) {
                now[i] = aim[i];
                continue;
            }
            now[i] += (aim[i] - now[i]) * slideK;
            if (std::fabs(aim[i] - now[i]) < 1e-3f) now[i] = aim[i]; // (a thousandth of a step of the dial)
            else moving = true;
        }
        settled = !moving;
        toKnobs();
    }
    void toKnobs() {
        knobs.freq1 = now[VOctave];
        knobs.freq2 = now[ZSemi];
        knobs.fine1 = now[VFine] / 100.f; // cents to the module's semitones
        knobs.fine2 = now[ZFine] / 100.f;
        knobs.shape1 = now[VShape] / 100.f;
        knobs.shape2 = now[ZShape] / 100.f;
        knobs.xfade = now[Xfade] / 100.f;
        const int sync = static_cast<int>(now[Sync]);
        knobs.sync1 = sync == kSyncCross ? 1.f : 0.f;
        knobs.sync2 = sync == kSyncReverse ? 1.f : (sync == kSyncMutual ? 2.f : 0.f);
        knobs.revChance = now[Chance] / 100.f;
        knobs.formantDepth = now[Depth] / 100.f;
        knobs.formantRatio = now[Ratio];
        knobs.formantAsym = now[Asym] / 100.f;
        knobs.formantWidth = now[Width] / 100.f;
        knobs.waveformMode = static_cast<int>(now[Wave]);
        knobs.crossfadeMode = static_cast<int>(now[Fade]);
        knobs.vintage = now[Vintage] / 100.f;
        knobs.noise = now[Noise] / 100.f;
        knobs.oversample = oversampleOf(static_cast<int>(now[Oversample]));
    }

    int freeKey() const {
        int best = -1;
        for (int k = 0; k < kKeys; ++k)
            if (!keys[k].sounding()) return k;
        // The oldest let go, then the oldest.
        for (int pass = 0; pass < 2 && best < 0; ++pass)
            for (int k = 0; k < kKeys; ++k) {
                // (a slot fading out for a key still held counts as held: that key is not stolen before it sounds)
                if (pass == 0 && (keys[k].held || (keys[k].nextNote >= 0 && keys[k].nextHeld))) continue;
                if (best < 0 || keys[k].struck < keys[best].struck) best = k;
            }
        return best;
    }
    void start(int k, int note, float velocity, double from, double seconds) {
        Key& key = keys[k];
        if (!key.sounding()) core.resetChannel(k); // fresh oscillators on a free slot
        key.note = note;
        key.held = true;
        key.struck = clock;
        key.velocity = velocity;
        key.pitchTo = note;
        if (from >= 0.0 && seconds > 0.0) {
            key.pitch = from;
            key.slideLeft = static_cast<long>(std::ceil(seconds * sampleRate));
            key.pitchStep = (key.pitchTo - key.pitch) / static_cast<double>(key.slideLeft);
        } else {
            key.pitch = note;
            key.slideLeft = 0;
        }
        key.env.on();
    }
    void strike(int note, float velocity, double from, double seconds) {
        // The same key struck again: on the same slot, from where its envelope is.
        for (int k = 0; k < kKeys; ++k)
            if (keys[k].note == note && keys[k].fadeLeft == 0) {
                start(k, note, velocity, from, seconds);
                return;
            }
        const int k = freeKey();
        if (k < 0) return;
        Key& key = keys[k];
        if (key.sounding() && key.env.level > 0.f) {
            // Stolen: fade it, then play the new note fresh.
            if (key.fadeLeft == 0) key.fadeLeft = static_cast<long>(kFadeSeconds * sampleRate) + 1;
            key.held = false;
            key.nextNote = note, key.nextVelocity = velocity, key.nextFrom = from, key.nextSeconds = seconds, key.nextHeld = true;
            key.struck = clock;
            return;
        }
        key.note = -1;
        start(k, note, velocity, from, seconds);
    }
};

Clairaudient::Clairaudient() : state_(new State) {}
Clairaudient::~Clairaudient() = default;

void Clairaudient::prepare(float sampleRate) {
    State& s = *state_;
    s.sampleRate = sampleRate > 0.f ? sampleRate : 48000.f;
    s.slideK = 1.f - std::exp(-1.f / (kKnobSeconds * s.sampleRate / 3.f)); // about 95% of the way in kKnobSeconds
    s.endLines();
    s.work();
    s.snap();
}

int Clairaudient::presetCount() { return kPresetCount; }
const char* Clairaudient::presetName(int index) { return index >= 0 && index < kPresetCount ? kPresets[index].name : ""; }
const char* Clairaudient::presetCategory(int index) { return index >= 0 && index < kPresetCount ? kPresets[index].category : ""; }
ClairaudientPatch Clairaudient::presetPatch(int index) { return State::presetPatch(index); }

void Clairaudient::selectPreset(int index) {
    State& s = *state_;
    for (float& m : s.macro) m = 0.5f;
    s.endLines();
    s.load(presetPatch(index));
}
void Clairaudient::setSetting(int id, int value) {
    if (id < 0 || id >= kSettings) return;
    state_->patch.value[id] = settingHeld(id, value);
    state_->work();
}
void Clairaudient::setMacro(int macro, float value) {
    if (macro < 0 || macro >= kMacros || !(value == value)) return;
    state_->setMacro(macro, value < 0.f ? 0.f : (value > 1.f ? 1.f : value));
}
void Clairaudient::noteOn(int note, float velocity) { state_->strike(note, velocity, -1.0, 0.0); }
void Clairaudient::noteOnFrom(int note, float velocity, int from, float seconds) {
    state_->strike(note, velocity, static_cast<double>(from), static_cast<double>(seconds));
}
void Clairaudient::noteOff(int note) {
    for (auto& key : state_->keys) {
        if (key.note == note && key.held) {
            key.held = false;
            key.env.off();
        }
        if (key.nextNote == note) key.nextHeld = false;
    }
}
void Clairaudient::allNotesOff() {
    State& s = *state_;
    for (auto& key : s.keys) {
        key.held = false;
        key.nextNote = -1;
        key.env.off();
        if (key.sounding() && key.fadeLeft == 0) key.fadeLeft = static_cast<long>(kFadeSeconds * s.sampleRate) + 1;
    }
}
void Clairaudient::stopNotes() {
    for (auto& key : state_->keys) {
        key.held = false;
        key.env.off();
    }
}

void Clairaudient::render(float* left, float* right, int frames) {
    State& s = *state_;
    const long fadeAll = static_cast<long>(kFadeSeconds * s.sampleRate) + 1;
    for (int i = 0; i < frames; ++i) {
        if (s.macroMoving) s.macroStep();
        s.slide();
        s.core.beginSample(s.knobs, s.sampleRate); // every sample, sounding or not: its counters keep the grid
        ++s.clock;
        float l = 0.f, r = 0.f;
        for (int k = 0; k < kKeys; ++k) {
            State::Key& key = s.keys[k];
            if (!key.sounding()) continue;
            if (key.slideLeft > 0) {
                key.pitch = --key.slideLeft == 0 ? key.pitchTo : key.pitch + key.pitchStep;
            }
            const float v = voctOf(key.pitch);
            float vl = 0.f, vr = 0.f;
            s.core.voiceSample(k, v, v, vl, vr); // Z follows V, as the module's with Z's V/OCT empty
            ++s.rendered;
            float level = key.env.next(s.shape) * key.velocity;
            if (key.fadeLeft > 0) {
                level *= static_cast<float>(key.fadeLeft) / static_cast<float>(fadeAll);
                if (--key.fadeLeft == 0) {
                    key.note = -1;
                    key.env.stop();
                    if (key.nextNote >= 0) {
                        const int n = key.nextNote;
                        key.nextNote = -1;
                        s.start(k, n, key.nextVelocity, key.nextFrom, key.nextSeconds);
                        if (!key.nextHeld) key.held = false, key.env.off();
                    }
                }
            } else if (key.env.idle()) {
                key.note = -1;
            }
            l += vl * level;
            r += vr * level;
        }
        left[i] = l * s.gain;
        right[i] = r * s.gain;
    }
}

int Clairaudient::keysSounding() const {
    int n = 0;
    for (const auto& key : state_->keys) n += key.sounding() ? 1 : 0;
    return n;
}
bool Clairaudient::sounding(int note) const {
    for (const auto& key : state_->keys)
        if ((key.note == note && key.fadeLeft == 0) || key.nextNote == note) return true;
    return false;
}
long Clairaudient::samplesRendered() const { return state_->rendered; }
float Clairaudient::macroNow(int macro) const { return macro >= 0 && macro < kMacros ? state_->macroNow(macro) : 0.f; }
float Clairaudient::settingNow(int id) const { return id >= 0 && id < kSettings ? state_->now[id] : 0.f; }

} // namespace apotheca
