// LEGION: the instrument round the owner's Shapetaker module (legion.hpp says what it is).

#include "apotheca/legion.hpp"

#include <cmath>
#include <cstring>

#include "apotheca/chord_rule.hpp" // chordHash: a key played by hand rolls from its count
#include "apotheca/envelope.hpp"
#include "apotheca/morph_rule.hpp" // macroSlid: the house's straight line for a macro
#include "fx/halfband.hpp"
#include "shapetaker/legion_core.hpp"
#include "shapetaker/osc_helper.hpp" // processDCBlock: the module's DC blocker, as CLAIRAUDIENT's

namespace apotheca {

using namespace legion;
namespace lg = shapetaker::legion;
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
    {"Plain Super Saw", "BASIC", {Detune, 45, Mix, 60, Width, 100, Release, 40, -1}},
    {"Wide Pad", "PAD", {Detune, 75, Mix, 70, Drift, 25, Attack, 55, Release, 65, -1}},
    {"Bees", "SWARM", {Detune, 80, Drift, 90, Mix, 75, Release, 35, -1}},
    {"Gathering", "SWARM", {Detune, 70, Coupling, 45, Drift, 35, Attack, 40, Release, 55, -1}},
    {"Pushed Apart", "SWARM", {Coupling, -80, Detune, 55, Mix, 65, -1}},
    {"One Saw", "LOCK", {Lock, 1, Detune, 90, Drift, 40, Release, 25, -1}},
    {"Growl", "FEEDBACK", {Feedback, 65, Detune, 40, Octave, -1, Sustain, 80, Release, 20, -1}},
    {"Torn Lead", "FEEDBACK", {Feedback, 85, Coupling, 30, Detune, 55, Start, kStartAlign, Release, 20, -1}},
    {"Hard Stab", "BASIC", {Start, kStartAlign, Detune, 60, Decay, 35, Sustain, 0, Release, 30, Level, -4, -1}}, // (ALIGN: 56 saws struck in step peak high)
};
constexpr int kPresetCount = static_cast<int>(sizeof kPresets / sizeof kPresets[0]);

// A key played by hand (no seed handed over): the count of such keys since allNotesOff.
inline std::uint32_t liveSeed(std::uint32_t n) { return chordHash(n * 0x9E3779B1u + 0x1E6104u); }

// Down an octave at a time, through the house's half-band filters (one chain a side).
struct Down {
    fx::Halfband stage[kOversampleMost];
    void reset() {
        for (fx::Halfband& s : stage) s.reset();
    }
    void settle() {
        for (fx::Halfband& s : stage) s.settle();
    }
    // 2^octaves samples in `in` (written over), one out.
    float process(float* in, int octaves) {
        int frames = 1 << octaves;
        for (int s = 0; s < octaves; ++s) {
            frames /= 2;
            stage[s].down(in, in, frames); // (in place: each pair is read before its output is written)
        }
        return in[0];
    }
};

// THE MODULE'S TOP, at 2X. The module's saws are smoothed at their edges by a two-sample PolyBLEP at the
// plain rate, which also takes the top octave down a little (measured against the same saws at 16 times the
// rate: -0.8 dB at 8 kHz, -1.8 at 12k, -3.1 at 16k, -4.5 at 19k). Worked at 2X the edges are smoothed
// higher up, so the saws come out brighter than the module's, by that much. This puts the fall back, so 2X
// is the module's tone with less aliasing (CLAIRAUDIENT's ModuleTop, for the same reason): a 9-tap linear-phase
// filter at the plain rate, one set of taps a setting, fitted by least squares to the measured difference
// between 1X and that setting (twelfth-octave averages of single saws' harmonics, C3 to G6: within 0.03 dB of
// it to 20 kHz at 2X, 0.1 at 4X, 0.15 at 8X; unity at DC). Four samples late. (4X's and 8X's taps went with
// those settings, 2026-12-14: {0.79757539, 0.11182425, -0.012641648, 0.002590551, -0.00056085375} and
// {0.78936526, 0.11681138, -0.014285922, 0.0035995303, -0.00080761052}.)
struct Top {
    static constexpr float kTap[kOversampleMost][5] = {
        {0.83182512f, 0.093601032f, -0.011192646f, 0.0015633258f, 0.00011573104f},    // 2X
    };
    float x[9] = {};
    void reset() {
        for (float& v : x) v = 0.f;
    }
    float process(float in, int octaves) {
        const float* t = kTap[octaves - 1];
        for (int i = 8; i > 0; --i) x[i] = x[i - 1];
        x[0] = in;
        return t[0] * x[4] + t[1] * (x[3] + x[5]) + t[2] * (x[2] + x[6]) + t[3] * (x[1] + x[7]) + t[4] * (x[0] + x[8]);
    }
};
constexpr float Top::kTap[kOversampleMost][5];

} // namespace

struct Legion::State {
    struct Key {
        int note = -1;             // the key it plays, -1 free
        long struck = 0;           // when (samples since start): the oldest is stolen first
        bool held = false;
        float velocity = 0.f;
        double pitch = 60.0, pitchTo = 60.0, pitchStep = 0.0; // in keys; a GLIDE slides pitch to pitchTo
        long slideLeft = 0;
        envelope::Envelope env;
        bool scatter = false;      // START: scatter or align the saws on the next sample
        // A stolen key fades out first (kFadeSeconds), then takes the next note: `next*`.
        long fadeLeft = 0;
        int nextNote = -1;
        float nextVelocity = 0.f;
        double nextFrom = -1.0, nextSeconds = 0.0;
        std::uint32_t nextSeed = 0;
        bool nextHeld = true; // let go before the fade was over: it starts let go
        // The module's pitch cache (its cachedOctaves / cachedPitchHz).
        float cachedOctaves = NAN, cachedHz = kC4Hz;
        lg::Voice voice;
        // The DC blocker on the saws (kDcBlockHz, owner 2026-12-04): each side's last in and out. Emptied with the
        // saws when a voice takes a free slot (start()): every way a key leaves (its release over, a steal's fade
        // over, a key taken at once) frees the slot, and nothing reads a free slot's blocker before that.
        float dcInL = 0.f, dcOutL = 0.f, dcInR = 0.f, dcOutR = 0.f;
        void unblock() { dcInL = dcOutL = dcInR = dcOutR = 0.f; }
        bool sounding() const { return note >= 0; }
    };

    lg::DetuneTable table;
    lg::EngineSettings engine;
    float aim[kSettings] = {};     // each setting's own value with its macro on it, in the setting's units
    LegionPatch patch;
    float macro[kMacros] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    // A macro's new value comes in a straight line over kMacroSlideSamples (512, the engine's macro tick), from
    // where it was, so a MOD's staircase of values is a line, not steps (CLAIRAUDIENT's fix 4, from the start).
    // ATTACK and RELEASE (the envelope's) take their value at once. Nothing sounding: at once.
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
    float dcCoeff[kOversampleMost + 1] = {}; // the blocker's at each OVERSAMPLE's working rate
    long clock = 0, rendered = 0;
    float gain = kOutputGain;
    std::uint32_t seedNext = 0, liveCount = 0;
    bool seedGiven = false;
    int octaves = 0;               // the oversampling at work (now[Oversample]'s)
    Down downL, downR;
    Top topL, topR;
    int downTail = 0;              // samples the half-bands still ring after the last key (2X)

    State() {
        rateTo(sampleRate);
        load(presetPatch(0));
        snap();
    }
    void rateTo(float rate) {
        sampleRate = rate;
        for (int o = 0; o <= kOversampleMost; ++o) dcCoeff[o] = dcBlockCoeff(rate * static_cast<float>(1 << o));
    }

    static LegionPatch presetPatch(int index) {
        LegionPatch p;
        for (int i = 0; i < kSettings; ++i) p.value[i] = settingUsual(i);
        if (index < 0 || index >= kPresetCount) index = 0;
        const int* c = kPresets[index].changes;
        for (int i = 0; i + 1 < 24 && c[i] >= 0; i += 2) p.value[c[i]] = settingHeld(c[i], c[i + 1]);
        return p;
    }
    void load(const LegionPatch& p) {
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
        if (m != MacroAttack && m != MacroRelease && anySounding() && was != value) {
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
        gain = kOutputGain * std::pow(10.f, aim[Level] / 20.f);
    }
    void snap() {
        for (int i = 0; i < kSettings; ++i) now[i] = aim[i];
        settled = true;
        oversampleTo(oversampleOctaves(static_cast<int>(now[Oversample])));
    }
    void oversampleTo(int to) {
        if (to == octaves) return;
        octaves = to;
        downL.reset(), downR.reset();
        topL.reset(), topR.reset();
        downTail = 0;
    }
    static bool glides(int i) { return i == Tune || i == Detune || i == Mix || i == Width || i == Drift || i == Coupling || i == Feedback; }
    // A sample's slide: the continuous ones glide, the steps (octaves, choices, the envelope) jump. Lands exactly.
    void slide() {
        if (settled) return;
        bool moving = false;
        for (int i = 0; i < kSettings; ++i) {
            if (now[i] == aim[i]) continue;
            if (!glides(i)) {
                now[i] = aim[i];
                continue;
            }
            now[i] += (aim[i] - now[i]) * slideK;
            if (std::fabs(aim[i] - now[i]) < 1e-3f) now[i] = aim[i]; // (a thousandth of a step of the dial)
            else moving = true;
        }
        settled = !moving;
        oversampleTo(oversampleOctaves(static_cast<int>(now[Oversample])));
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
    void start(int k, int note, float velocity, double from, double seconds, std::uint32_t seed) {
        Key& key = keys[k];
        const int how = static_cast<int>(aim[Start]);
        if (!key.sounding()) {
            key.voice.reset(seed); // fresh saws on a free slot, each where its roll puts it
            key.unblock();
            key.cachedOctaves = NAN;
            key.scatter = how == kStartAlign;
        } else {
            key.scatter = how != kStartFree;
        }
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
        const std::uint32_t seed = seedGiven ? seedNext : liveSeed(liveCount++);
        seedGiven = false;
        // The same key struck again: on the same slot, from where its envelope is.
        for (int k = 0; k < kKeys; ++k)
            if (keys[k].note == note && keys[k].fadeLeft == 0) {
                start(k, note, velocity, from, seconds, seed);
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
            key.nextSeed = seed;
            key.struck = clock;
            return;
        }
        key.note = -1;
        start(k, note, velocity, from, seconds, seed);
    }

    float blockCoeff = 0.f;        // dcCoeff at the OVERSAMPLE at work (render sets it each sample)
    // One key's saws for one sample at the working rate (`first`: the plain sample's first).
    lg::StereoFrame keySample(Key& key, bool first) {
        lg::VoiceInput in;
        // The module's: +-12 octaves held, its pitch worked out only when it moves.
        float oct = octavesOf(key.pitch, now[Octave], now[Tune]);
        oct = oct < -12.f ? -12.f : (oct > 12.f ? 12.f : oct);
        if (oct != key.cachedOctaves) {
            key.cachedOctaves = oct;
            key.cachedHz = kC4Hz * std::pow(2.f, oct);
        }
        in.pitchHz = key.cachedHz;
        in.detune = now[Detune] / 100.f;
        in.mix = now[Mix] / 100.f;
        in.width = now[Width] / 100.f;
        in.drift = now[Drift] / 100.f;
        in.coupling = now[Coupling] / 100.f;
        in.feedback = now[Feedback] / 100.f;
        in.lock = now[Lock] >= 0.5f;
        in.scatter = first && key.scatter;
        if (in.scatter) key.scatter = false;
        lg::StereoFrame f = key.voice.process(in, engine, table);
        // THE DC BLOCKER (owner, 2026-12-04; the one place LEGION's 1X is not the module's). FEEDBACK 100 with
        // HIGHPASS off leaves DC at -31 dBFS in the module's own voice. The module's kind of blocker at
        // CLAIRAUDIENT's 2 Hz (its fix 3) takes it out and leaves the bass: -0.02 dB at 30 Hz. Per key, like
        // CLAIRAUDIENT's per voice, so a voice that leaves takes its blocker with it (emptied with the saws); and
        // BEFORE the envelope, so the envelope shapes a wave with no offset in it: a quick release does not leave
        // the blocker's own undershoot (a thump at -31 dBFS falling over 80 ms) behind it, as a blocker after the
        // envelope or on the mix would. So it runs at the working rate, not after the half-bands (they work on the
        // keys' mix): its coefficient is the working rate's, and its response is the same at every OVERSAMPLE.
        // A key struck again on its own slot keeps it, as it keeps its saws.
        f.left = shapetaker::processDCBlock(f.left, key.dcInL, key.dcOutL, blockCoeff);
        f.right = shapetaker::processDCBlock(f.right, key.dcInR, key.dcOutR, blockCoeff);
        return f;
    }
};

Legion::Legion() : state_(new State) {}
Legion::~Legion() = default;

void Legion::prepare(float sampleRate) {
    State& s = *state_;
    s.rateTo(sampleRate > 0.f ? sampleRate : 48000.f);
    s.slideK = 1.f - std::exp(-1.f / (kKnobSeconds * s.sampleRate / 3.f)); // about 95% of the way in kKnobSeconds
    s.endLines();
    s.work();
    s.snap();
}

int Legion::presetCount() { return kPresetCount; }
const char* Legion::presetName(int index) { return index >= 0 && index < kPresetCount ? kPresets[index].name : ""; }
const char* Legion::presetCategory(int index) { return index >= 0 && index < kPresetCount ? kPresets[index].category : ""; }
LegionPatch Legion::presetPatch(int index) { return State::presetPatch(index); }

// The module's own readings (its LegionDetuneQuantity, LegionMixQuantity and LegionDriftQuantity), from its sums.
float Legion::detuneCents(int detune) {
    static const lg::DetuneTable table;
    const float y = table.lookup(static_cast<float>(detune) / 100.f);
    const float flat = 1200.f * std::log2(1.f + lg::sawOffset(0) * y), sharp = 1200.f * std::log2(1.f + lg::sawOffset(lg::kSaws - 1) * y);
    return 0.5f * (sharp - flat);
}
float Legion::mixDb(int mix) {
    const lg::MixGains g = lg::mixGains(static_cast<float>(mix) / 100.f);
    return 20.f * std::log10(g.side / g.centre);
}
float Legion::driftCents(int drift) {
    const float d = static_cast<float>(drift) / 100.f;
    return d > 0.f ? 2.f + 58.f * d * d : 0.f;
}

void Legion::selectPreset(int index) {
    State& s = *state_;
    for (float& m : s.macro) m = 0.5f;
    s.endLines();
    s.load(presetPatch(index));
}
void Legion::setSetting(int id, int value) {
    if (id < 0 || id >= kSettings) return;
    state_->patch.value[id] = settingHeld(id, value);
    state_->work();
}
void Legion::setMacro(int macro, float value) {
    if (macro < 0 || macro >= kMacros || !(value == value)) return;
    state_->setMacro(macro, value < 0.f ? 0.f : (value > 1.f ? 1.f : value));
}
void Legion::noteSeed(std::uint32_t seed) {
    state_->seedNext = seed;
    state_->seedGiven = true;
}
void Legion::noteOn(int note, float velocity) { state_->strike(note, velocity, -1.0, 0.0); }
void Legion::noteOnFrom(int note, float velocity, int from, float seconds) {
    state_->strike(note, velocity, static_cast<double>(from), static_cast<double>(seconds));
}
void Legion::noteOff(int note) {
    for (auto& key : state_->keys) {
        if (key.note == note && key.held) {
            key.held = false;
            key.env.off();
        }
        if (key.nextNote == note) key.nextHeld = false;
    }
}
void Legion::allNotesOff() {
    State& s = *state_;
    s.liveCount = 0;
    for (auto& key : s.keys) {
        key.held = false;
        key.nextNote = -1;
        key.env.off();
        if (key.sounding() && key.fadeLeft == 0) key.fadeLeft = static_cast<long>(kFadeSeconds * s.sampleRate) + 1;
    }
}
void Legion::stopNotes() {
    for (auto& key : state_->keys) {
        key.held = false;
        key.env.off();
    }
}

void Legion::render(float* left, float* right, int frames) {
    State& s = *state_;
    const long fadeAll = static_cast<long>(kFadeSeconds * s.sampleRate) + 1;
    for (int i = 0; i < frames; ++i) {
        if (s.macroMoving) s.macroStep();
        s.slide();
        ++s.clock;
        const int octaves = s.octaves, factor = 1 << octaves;
        s.engine.sampleRate = s.sampleRate * static_cast<float>(factor);
        s.engine.sampleTime = 1.f / s.engine.sampleRate;
        s.engine.highpass = s.now[Highpass] >= 0.5f;
        s.engine.scatterAligned = static_cast<int>(s.now[Start]) == kStartAlign;
        s.blockCoeff = s.dcCoeff[octaves];
        float bufL[1 << kOversampleMost] = {}, bufR[1 << kOversampleMost] = {};
        bool any = false;
        for (int k = 0; k < kKeys; ++k) {
            State::Key& key = s.keys[k];
            if (!key.sounding()) continue;
            any = true;
            if (key.slideLeft > 0) key.pitch = --key.slideLeft == 0 ? key.pitchTo : key.pitch + key.pitchStep;
            float level = key.env.next(s.shape) * key.velocity;
            if (key.fadeLeft > 0) level *= static_cast<float>(key.fadeLeft) / static_cast<float>(fadeAll);
            for (int o = 0; o < factor; ++o) {
                const lg::StereoFrame f = s.keySample(key, o == 0);
                bufL[o] += f.left * level;
                bufR[o] += f.right * level;
            }
            ++s.rendered;
            if (key.fadeLeft > 0) {
                if (--key.fadeLeft == 0) {
                    key.note = -1;
                    key.env.stop();
                    if (key.nextNote >= 0) {
                        const int n = key.nextNote;
                        key.nextNote = -1;
                        s.start(k, n, key.nextVelocity, key.nextFrom, key.nextSeconds, key.nextSeed);
                        if (!key.nextHeld) key.held = false, key.env.off();
                    }
                }
            } else if (key.env.idle()) {
                key.note = -1;
            }
        }
        float l = bufL[0], r = bufR[0];
        if (octaves > 0) {
            // The half-bands ring on a few samples after the last key; then they are let go to exact zeros.
            if (any) s.downTail = 64;
            if (any || s.downTail > 0) {
                l = s.topL.process(s.downL.process(bufL, octaves), octaves);
                r = s.topR.process(s.downR.process(bufR, octaves), octaves);
                if (!any && --s.downTail == 0) s.downL.reset(), s.downR.reset(), s.topL.reset(), s.topR.reset();
                if ((s.clock & 255) == 0) s.downL.settle(), s.downR.settle();
            }
        }
        left[i] = l * s.gain;
        right[i] = r * s.gain;
    }
}

int Legion::keysSounding() const {
    int n = 0;
    for (const auto& key : state_->keys) n += key.sounding() ? 1 : 0;
    return n;
}
bool Legion::sounding(int note) const {
    for (const auto& key : state_->keys)
        if ((key.note == note && key.fadeLeft == 0) || key.nextNote == note) return true;
    return false;
}
long Legion::samplesRendered() const { return state_->rendered; }
float Legion::macroNow(int macro) const { return macro >= 0 && macro < kMacros ? state_->macroNow(macro) : 0.f; }
float Legion::settingNow(int id) const { return id >= 0 && id < kSettings ? state_->now[id] : 0.f; }

} // namespace apotheca
