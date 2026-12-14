// WEAVE: the instrument round the macro oscillator's 24 models (weave.hpp says what it is; docs/plans/weave-plan.md).
//
// A key is the module: its engines, as its voice (third_party's plaits/dsp/voice.cc, not copied) holds them, and
// what that voice does each block, done here after it: the trigger, the decay envelope, the low-pass gate, a model
// taken on, the three attenuverters. Where this differs from the module, it says SELF.

#include "apotheca/weave.hpp"

#include <cmath>
#include <cstring>

#include "apotheca/chord_rule.hpp" // chordHash: a key played by hand rolls from its count
#include "apotheca/envelope.hpp"
#include "apotheca/morph_rule.hpp" // macroSlid: the house's straight line for a macro
#include "apotheca/rate_converter.hpp"

// stmlib's word for "not on the module": its plain C++, not the module's ARM assembly (CMake builds the models so).
#ifndef TEST
#define TEST 1
#endif
#include "plaits/dsp/engine/additive_engine.h"
#include "plaits/dsp/engine/bass_drum_engine.h"
#include "plaits/dsp/engine/chord_engine.h"
#include "plaits/dsp/engine/engine.h"
#include "plaits/dsp/engine/fm_engine.h"
#include "plaits/dsp/engine/grain_engine.h"
#include "plaits/dsp/engine/hi_hat_engine.h"
#include "plaits/dsp/engine/modal_engine.h"
#include "plaits/dsp/engine/noise_engine.h"
#include "plaits/dsp/engine/particle_engine.h"
#include "plaits/dsp/engine/snare_drum_engine.h"
#include "plaits/dsp/engine/speech_engine.h"
#include "plaits/dsp/engine/string_engine.h"
#include "plaits/dsp/engine/swarm_engine.h"
#include "plaits/dsp/engine/virtual_analog_engine.h"
#include "plaits/dsp/engine/waveshaping_engine.h"
#include "plaits/dsp/engine/wavetable_engine.h"
#include "plaits/dsp/engine2/chiptune_engine.h"
#include "plaits/dsp/engine2/phase_distortion_engine.h"
#include "plaits/dsp/engine2/six_op_engine.h"
#include "plaits/dsp/engine2/string_machine_engine.h"
#include "plaits/dsp/engine2/virtual_analog_vcf_engine.h"
#include "plaits/dsp/engine2/wave_terrain_engine.h"
#include "plaits/dsp/envelope.h"
#include "plaits/dsp/fx/low_pass_gate.h"
#include "plaits/resources.h"
#include "stmlib/dsp/limiter.h"
#include "stmlib/utils/buffer_allocator.h"
#include "stmlib/utils/random.h"

namespace apotheca {

using namespace weave;
using morph::kMacroSlideSamples;
using morph::macroSlid;

static_assert(plaits::kBlockSize == static_cast<std::size_t>(kBlock), "the module's block");

namespace {

struct Preset {
    const char* name;
    const char* category;
    // Only what differs from the module as it comes: pairs of (setting, value), -1 to end.
    int changes[32];
};

// SELF: a start in every model, written by numbers (nobody has heard them). HARMONICS on a 6-OP model is a patch's
// middle (patchOf): bank A's 7th is a bass, B's 1st an electric piano and 19th a vibraphone, C's 2nd an organ, 26th
// strings and 30th brass (the module's fm_patches.py says which).
const Preset kPresets[] = {
    {"As It Comes", "BASIC", {-1}},
    {"Two Saws", "LEAD", {Amp, kAmpGate, Harmonics, 30, Timbre, 25, Morph, 60, Attack, 5, Release, 25, -1}},
    {"Sync Lead", "LEAD", {Amp, kAmpGate, Timbre, 80, TimbreEnv, 40, Decay, 40, Release, 20, Voices, kMono, -1}},
    {"Soft Pluck", "PLUCK", {Timbre, 30, Morph, 20, Decay, 35, Colour, 20, -1}},
    {"Folded", "LEAD", {ModelSetting, Waveshape, Amp, kAmpGate, Harmonics, 60, Timbre, 70, Morph, 40, TimbreEnv, 30, Release, 25, -1}},
    {"Fold Pluck", "PLUCK", {ModelSetting, Waveshape, Timbre, 50, TimbreEnv, 60, Decay, 40, Colour, 30, -1}},
    {"FM Bell", "BELL", {ModelSetting, Fm, Harmonics, 70, Timbre, 45, Decay, 70, Colour, 70, TimbreEnv, 40, -1}},
    {"FM Bass", "BASS", {ModelSetting, Fm, Octave, -1, Harmonics, 25, Timbre, 40, Morph, 55, Decay, 40, Colour, 40, TimbreEnv, 50, Voices, kMono, -1}},
    {"Formant Pad", "PAD", {ModelSetting, Formant, Amp, kAmpGate, Harmonics, 40, Timbre, 55, Morph, 40, Attack, 55, Release, 65, -1}},
    {"Drawbars", "KEYS", {ModelSetting, Harmonic, Amp, kAmpGate, Harmonics, 25, Timbre, 30, Morph, 20, Attack, 3, Release, 20, Aux, 100, -1}},
    {"Glass", "BELL", {ModelSetting, Harmonic, Harmonics, 70, Timbre, 75, Morph, 80, Decay, 75, Colour, 80, -1}},
    {"Table Sweep", "PAD", {ModelSetting, Wavetable, Amp, kAmpGate, Harmonics, 20, Timbre, 40, Attack, 40, Release, 60, MorphEnv, 50, Decay, 70, -1}},
    {"Five Bits", "KEYS", {ModelSetting, Wavetable, Harmonics, 60, Timbre, 30, Morph, 60, Aux, 100, Decay, 55, -1}},
    {"Minor Seven", "CHORDS", {ModelSetting, Chords, Amp, kAmpGate, Harmonics, 40, Timbre, 40, Morph, 30, Attack, 10, Release, 45, -1}},
    {"Major Stab", "CHORDS", {ModelSetting, Chords, Harmonics, 98, Timbre, 50, Morph, 60, Decay, 35, -1}},
    {"Vowels", "VOICE", {ModelSetting, Speech, Amp, kAmpGate, Harmonics, 10, Timbre, 50, Morph, 40, MorphEnv, 60, Release, 30, -1}},
    {"Robot", "VOICE", {ModelSetting, Speech, Harmonics, 50, Timbre, 50, Morph, 60, Decay, 60, -1}},
    {"Swarm Pad", "PAD", {ModelSetting, Swarm, Amp, kAmpDrone, Harmonics, 40, Morph, 60, Attack, 50, Release, 60, -1}},
    {"Noise Sweep", "NOISE", {ModelSetting, Noise, Amp, kAmpGate, Harmonics, 30, Timbre, 60, Morph, 70, TimbreEnv, 50, Release, 40, -1}},
    {"Rain", "NOISE", {ModelSetting, Particle, Amp, kAmpDrone, Harmonics, 60, Morph, 30, Attack, 30, Release, 60, -1}},
    {"Plucked String", "PLUCK", {ModelSetting, String, Harmonics, 30, Morph, 60, -1}},
    {"Bowed String", "PAD", {ModelSetting, String, Amp, kAmpDrone, Harmonics, 30, Timbre, 40, Morph, 70, Attack, 40, Release, 50, -1}},
    {"Marimba", "BELL", {ModelSetting, Modal, Harmonics, 35, Timbre, 45, Morph, 45, -1}},
    {"Struck Bell", "BELL", {ModelSetting, Modal, Harmonics, 75, Timbre, 65, Morph, 70, -1}},
    {"Kick", "DRUMS", {ModelSetting, Kick, Octave, -2, Harmonics, 40, Timbre, 40, -1}},
    {"Snare", "DRUMS", {ModelSetting, Snare, Octave, -1, Morph, 40, -1}},
    {"Hat", "DRUMS", {ModelSetting, HiHat, Timbre, 60, Morph, 20, -1}},
    {"Filter Bass", "BASS", {ModelSetting, Filtered, Octave, -1, Harmonics, 70, Timbre, 30, Morph, 40, TimbreEnv, 60, Decay, 35, Colour, 100, Voices, kMono, -1}},
    {"Phase Keys", "KEYS", {ModelSetting, Phase, Harmonics, 40, Morph, 30, TimbreEnv, 40, Decay, 55, Colour, 60, -1}},
    {"Op Bass", "FM", {ModelSetting, SixOpA, Octave, -1, Harmonics, 20, Voices, kMono, -1}},
    {"Op Piano", "FM", {ModelSetting, SixOpB, Harmonics, 2, -1}},
    {"Op Vibes", "FM", {ModelSetting, SixOpB, Harmonics, 57, -1}},
    {"Op Organ", "FM", {ModelSetting, SixOpC, Harmonics, 5, -1}},
    {"Op Strings", "FM", {ModelSetting, SixOpC, Harmonics, 78, -1}},
    {"Op Brass", "FM", {ModelSetting, SixOpC, Harmonics, 90, -1}},
    {"Terrain", "PAD", {ModelSetting, Terrain, Amp, kAmpGate, Morph, 30, Attack, 30, Release, 50, -1}},
    {"Strings", "PAD", {ModelSetting, Ensemble, Amp, kAmpGate, Harmonics, 98, Timbre, 60, Morph, 80, Attack, 45, Release, 60, Width, 100, -1}},
    {"Chip Arp", "LEAD", {ModelSetting, Chiptune, Harmonics, 40, Decay, 60, -1}},
};
constexpr int kPresetCount = static_cast<int>(sizeof kPresets / sizeof kPresets[0]);

// A key played by hand (no seed handed over): the count of such keys since allNotesOff.
inline std::uint32_t liveSeed(std::uint32_t n) { return chordHash(n * 0x9E3779B1u + 0x3EA5Eu); }

// The module's attenuverter on a modulation (voice.h's ApplyModulations): a little dead band at noon, then the
// envelope (or nothing) times the amount.
inline float modulated(float base, float amount, bool envelope, float env, float lo, float hi) {
    amount *= std::fmax(std::fabs(amount) - 0.05f, 0.05f);
    amount *= 1.05f;
    float value = base + amount * (envelope ? env : 0.f); // (SELF: with no envelope, nothing: DRONE's ENV page does nothing)
    return value < lo ? lo : (value > hi ? hi : value);
}

} // namespace

struct Weave::State {
    // ---- a key: one whole module --------------------------------------------------------
    struct Key {
        // The module's engines, as its voice holds them (voice.h).
        plaits::VirtualAnalogEngine virtualAnalog;
        plaits::WaveshapingEngine waveshaping;
        plaits::FMEngine fm;
        plaits::GrainEngine grain;
        plaits::AdditiveEngine additive;
        plaits::WavetableEngine wavetable;
        plaits::ChordEngine chord;
        plaits::SpeechEngine speech;
        plaits::SwarmEngine swarm;
        plaits::NoiseEngine noise;
        plaits::ParticleEngine particle;
        plaits::StringEngine string;
        plaits::ModalEngine modal;
        plaits::BassDrumEngine bassDrum;
        plaits::SnareDrumEngine snareDrum;
        plaits::HiHatEngine hiHat;
        plaits::VirtualAnalogVCFEngine virtualAnalogVcf;
        plaits::PhaseDistortionEngine phaseDistortion;
        plaits::SixOpEngine sixOp;
        plaits::WaveTerrainEngine waveTerrain;
        plaits::StringMachineEngine stringMachine;
        plaits::ChiptuneEngine chiptune;
        plaits::EngineRegistry<24> engines;
        plaits::DecayEnvelope decay;
        plaits::LPGEnvelope lpg;
        plaits::LowPassGate gateOut, gateAux;
        stmlib::Limiter limitOut, limitAux;
        alignas(16) char memory[kMemoryBytes]; // the engines' working memory, shared by them all (the module's shared_buffer)
        float out[plaits::kMaxBlockSize] = {}, aux[plaits::kMaxBlockSize] = {};

        int engine = -1;           // the module's number of the model it has on (-1: none yet)
        int model = 0;             // WEAVE's number of it
        int wantModel = 0;         // taken at the strike, put on at the next block
        bool needReset = false;    // the key let its sound go (free, or a fade over): its next note starts afresh
        std::uint32_t initRng[24] = {}; // the dice each engine's Init met when the key was made (a fresh start meets them again)
        int note = -1;             // the key it plays, -1 free
        long struck = 0;           // when (samples at the module's rate since start): the oldest is stolen first
        bool held = false;
        bool strike = false;       // a rising edge at the next block
        float velocity = 0.f;
        double pitch = 60.0, pitchTo = 60.0, pitchStep = 0.0; // in keys; a GLIDE slides pitch to pitchTo
        long slideLeft = 0;
        float previousNote = 60.f; // the module's previous_note_ (its V/OCT averaged over two blocks)
        envelope::Envelope env;    // GATE's and DRONE's
        std::uint32_t rng = 0x21u; // its random numbers, kept between blocks
        int quiet = 0;             // quiet blocks in a row
        bool ownEnvelope = false;  // CHIPTUNE: TIMBRE ENV was away from 0 at the strike, so its own envelope plays it
        // A stolen key fades out first (kFadeSeconds), then takes the next note: `next*`.
        long fadeLeft = 0;
        int nextNote = -1;
        float nextVelocity = 0.f;
        double nextFrom = -1.0, nextSeconds = 0.0;
        std::uint32_t nextSeed = 0;
        bool nextHeld = true;
        bool sounding() const { return note >= 0; }

        void init(int index) {
            // The module's registration (voice.cc's Init): each engine, whether it shapes its own sound, its gains.
            engines.Init();
            engines.RegisterInstance(&virtualAnalogVcf, false, 1.0f, 1.0f);
            engines.RegisterInstance(&phaseDistortion, false, 0.7f, 0.7f);
            engines.RegisterInstance(&sixOp, true, 1.0f, 1.0f);
            engines.RegisterInstance(&sixOp, true, 1.0f, 1.0f);
            engines.RegisterInstance(&sixOp, true, 1.0f, 1.0f);
            engines.RegisterInstance(&waveTerrain, false, 0.7f, 0.7f);
            engines.RegisterInstance(&stringMachine, false, 0.8f, 0.8f);
            engines.RegisterInstance(&chiptune, false, 0.5f, 0.5f);
            engines.RegisterInstance(&virtualAnalog, false, 0.8f, 0.8f);
            engines.RegisterInstance(&waveshaping, false, 0.7f, 0.6f);
            engines.RegisterInstance(&fm, false, 0.6f, 0.6f);
            engines.RegisterInstance(&grain, false, 0.7f, 0.6f);
            engines.RegisterInstance(&additive, false, 0.8f, 0.8f);
            engines.RegisterInstance(&wavetable, false, 0.6f, 0.6f);
            engines.RegisterInstance(&chord, false, 0.8f, 0.8f);
            engines.RegisterInstance(&speech, false, -0.7f, 0.8f);
            engines.RegisterInstance(&swarm, false, -3.0f, 1.0f);
            engines.RegisterInstance(&noise, false, -1.0f, -1.0f);
            engines.RegisterInstance(&particle, false, -2.0f, 1.0f);
            engines.RegisterInstance(&string, true, -1.0f, 0.8f);
            engines.RegisterInstance(&modal, true, -1.0f, 0.8f);
            engines.RegisterInstance(&bassDrum, true, 0.8f, 0.8f);
            engines.RegisterInstance(&snareDrum, true, 0.8f, 0.8f);
            engines.RegisterInstance(&hiHat, true, 0.8f, 0.8f);
            // All engines share the memory (the module's). A fixed seed a key, so a WEAVE made later is the same as one
            // made first (an engine's Init may roll).
            stmlib::Random::Seed(0x21u + static_cast<std::uint32_t>(index));
            stmlib::BufferAllocator allocator(memory, sizeof memory);
            for (int i = 0; i < engines.size(); ++i) {
                allocator.Free();
                initRng[i] = stmlib::Random::state();
                engines.get(i)->Init(&allocator);
            }
            rng = stmlib::Random::state();
            decay.Init();
            lpg.Init();
            gateOut.Init();
            gateAux.Init();
            limitOut.Init();
            limitAux.Init();
        }
        // The model taken on (voice.cc, when the engine index changes): its data, its reset, OUT's limiter.
        void takeModel(int m) {
            model = m;
            const int e = moduleEngine(m);
            const bool fresh = needReset || engine < 0;
            if (e == engine && !fresh) return;
            if (fresh) {
                // SELF: a key that starts from silence starts as a WEAVE just made: its model made again on cleared
                // memory with the dice it met then (an engine's Reset leaves its oscillators where they were), so a
                // song played again from the top plays the same, and a stolen key's old sound does not come back.
                int last = e;
                for (int j = engines.size() - 1; j > e; --j)
                    if (engines.get(j) == engines.get(e)) { last = j; break; } // (6-OP's one engine: its last Init)
                const std::uint32_t keep = stmlib::Random::state();
                std::memset(memory, 0, sizeof memory);
                stmlib::Random::Seed(initRng[last]);
                stmlib::BufferAllocator allocator(memory, sizeof memory);
                engines.get(e)->Init(&allocator);
                stmlib::Random::Seed(keep);
                decay.Init();
                lpg.Init();
                gateOut.Init();
                gateAux.Init();
                limitAux.Init();
                needReset = false;
            }
            const std::uint8_t* data = e >= 2 && e <= 4 ? plaits::fm_patches_table[e - 2] : nullptr;
            engines.get(e)->LoadUserData(data);
            engines.get(e)->Reset();
            limitOut.Init();
            engine = e;
        }
    };

    WeavePatch patch;
    float aim[kSettings] = {};     // each setting's own value with its macro on it, in the setting's units
    float macro[kMacros] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    // A macro's new value comes in a straight line over kMacroSlideSamples (512, the engine's macro tick), from where
    // it was, a block at a time. ATTACK... none here: MODEL is taken at strikes. Nothing sounding: at once.
    float macroFrom[kMacros] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    long macroSince[kMacros] = {kMacroSlideSamples, kMacroSlideSamples, kMacroSlideSamples, kMacroSlideSamples,
                                kMacroSlideSamples, kMacroSlideSamples, kMacroSlideSamples, kMacroSlideSamples};
    bool macroMoving = false;
    float now[kSettings] = {};     // where each slides (setting units)
    bool settled = true;
    envelope::Shape shape;
    Key keys[kKeys];
    float engineRate = kRate;
    bool converting = false;
    RateConverter converter;
    float slideK = 0.f;
    long clock = 0, rendered = 0;
    float gain = kOutputGain;
    std::uint32_t seedNext = 0, liveCount = 0;
    bool seedGiven = false;
    bool mono = false;             // now[Voices] at work
    // The block being played out (the module's 12 samples), and where in it.
    float blockL[kBlock] = {}, blockR[kBlock] = {};
    int place = kBlock;
    bool blockSilent = true;

    State() {
        for (int k = 0; k < kKeys; ++k) keys[k].init(k);
        slideK = 1.f - std::exp(-static_cast<float>(kBlock) / (kKnobSeconds * kRate / 3.f)); // about 95% of the way in kKnobSeconds
        load(presetPatch(0));
        snap();
    }

    static WeavePatch presetPatch(int index) {
        WeavePatch p;
        for (int i = 0; i < kSettings; ++i) p.value[i] = settingUsual(i);
        if (index < 0 || index >= kPresetCount) index = 0;
        const int* c = kPresets[index].changes;
        for (int i = 0; i + 1 < 32 && c[i] >= 0; i += 2) p.value[c[i]] = settingHeld(c[i], c[i + 1]);
        return p;
    }
    void load(const WeavePatch& p) {
        patch = p;
        work();
    }
    // The patch with its macros on it (each where its line is now): where every setting is heading.
    void work() {
        for (int i = 0; i < kSettings; ++i) aim[i] = static_cast<float>(settingHeld(i, patch.value[i]));
        for (int m = 0; m < kMacros; ++m) bend(m);
        settled = false;
        shape.setFrom(aim[Attack], 50.f, 100.f, aim[Release], kRate); // (no decay: GATE and DRONE hold while the key is)
        if (!anySounding()) snap(); // (nothing to click: at once, so a song's first note meets its own settings)
    }
    float macroNow(int m) const { return macroSlid(macroFrom[m], macro[m], macroSince[m]); }
    void bend(int m) {
        const int s = macroSetting(m);
        if (m == MacroModel) {
            aim[s] = static_cast<float>(modelBent(settingHeld(s, patch.value[s]), macroNow(m)));
            return;
        }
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
        if (m != MacroModel && anySounding() && was != value) {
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
    // A block along the macros' lines.
    void macroStep() {
        bool moving = false;
        for (int m = 0; m < kMacros; ++m) {
            if (macroSince[m] >= kMacroSlideSamples) continue;
            macroSince[m] = macroSince[m] + kBlock < kMacroSlideSamples ? macroSince[m] + kBlock : kMacroSlideSamples;
            bend(m);
            moving = moving || macroSince[m] < kMacroSlideSamples;
        }
        macroMoving = moving;
        settled = false;
    }
    void snap() {
        for (int i = 0; i < kSettings; ++i) now[i] = aim[i];
        settled = true;
        gain = kOutputGain * std::pow(10.f, now[Level] / 20.f);
        mono = static_cast<int>(now[Voices]) == kMono;
    }
    static bool glides(int i) {
        return i == Tune || i == Harmonics || i == Timbre || i == Morph || i == Decay || i == Colour || i == FmEnv || i == TimbreEnv
            || i == MorphEnv || i == Aux || i == Width || i == Level;
    }
    // A block's slide: the continuous ones glide, the steps (octaves, choices, the envelope) jump. Lands exactly.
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
        gain = kOutputGain * std::pow(10.f, now[Level] / 20.f);
        const bool toMono = static_cast<int>(now[Voices]) == kMono;
        if (toMono && !mono) // POLY to MONO: the keys past the first fade out
            for (int k = 1; k < kKeys; ++k) fadeOut(keys[k]);
        mono = toMono;
    }

    void fadeOut(Key& key) {
        key.held = false;
        key.nextNote = -1;
        key.env.off();
        if (key.sounding() && key.fadeLeft == 0) key.fadeLeft = static_cast<long>(kFadeSeconds * kRate) + 1;
    }
    int freeKey() const {
        if (mono) return 0;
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
    void start(Key& key, int note, float velocity, double from, double seconds, std::uint32_t seed) {
        const bool fresh = !key.sounding();
        key.note = note;
        key.held = true;
        key.strike = true;
        key.struck = clock;
        key.velocity = velocity;
        key.quiet = 0;
        key.rng = seed;
        // The model, MODEL with its macro on it, taken at the strike (the module takes its MODEL input on a trigger).
        key.wantModel = modelHeld(static_cast<int>(aim[ModelSetting]));
        key.ownEnvelope = aim[TimbreEnv] != 0.f;
        key.pitchTo = note;
        if (from >= 0.0 && seconds > 0.0) {
            key.pitch = from;
            key.slideLeft = static_cast<long>(std::ceil(seconds * kRate));
            key.pitchStep = (key.pitchTo - key.pitch) / static_cast<double>(key.slideLeft);
        } else {
            key.pitch = note;
            key.slideLeft = 0;
        }
        // SELF: a key that was free has no pitch to be continuous with: its first block is not half way from the last.
        if (fresh) key.previousNote = static_cast<float>(key.pitch);
        key.env.on();
    }
    void strike(int note, float velocity, double from, double seconds) {
        const std::uint32_t seed = seedGiven ? seedNext : liveSeed(liveCount++);
        seedGiven = false;
        if (!mono) {
            // The same key struck again: on the same slot.
            for (int k = 0; k < kKeys; ++k)
                if (keys[k].note == note && keys[k].fadeLeft == 0) {
                    start(keys[k], note, velocity, from, seconds, seed);
                    return;
                }
        }
        const int k = freeKey();
        if (k < 0) return;
        Key& key = keys[k];
        if (key.fadeLeft > 0 || (!mono && key.sounding())) {
            // Stolen (or fading already): fade it, then play the new note on a fresh model.
            if (key.fadeLeft == 0) key.fadeLeft = static_cast<long>(kFadeSeconds * kRate) + 1;
            key.held = false;
            key.nextNote = note, key.nextVelocity = velocity, key.nextFrom = from, key.nextSeconds = seconds, key.nextHeld = true;
            key.nextSeed = seed;
            key.struck = clock;
            return;
        }
        start(key, note, velocity, from, seconds, seed); // (MONO: the one key struck again, as the module)
    }

    // ---- a block ------------------------------------------------------------------------
    // One key's block, added into blockL / blockR.
    void keyBlock(Key& key) {
        stmlib::Random::Seed(key.rng);
        if (key.strike && (key.wantModel != key.model || key.engine < 0 || key.needReset)) key.takeModel(key.wantModel);
        else if (key.engine < 0 || key.needReset) key.takeModel(key.model);
        plaits::Engine* e = key.engines.get(key.engine);
        const int amp = static_cast<int>(now[Amp]);
        const bool drone = amp == kAmpDrone, gate = amp == kAmpGate;
        const bool rising = key.strike;
        key.strike = false;

        // The trigger (voice.cc): the rising edge, and high while held (a strike's own block is high even if let go
        // since: no note is too short to strike).
        int trigger = plaits::TRIGGER_UNPATCHED;
        if (!drone) {
            trigger = (rising ? plaits::TRIGGER_RISING_EDGE : plaits::TRIGGER_LOW) | ((key.held || rising) ? plaits::TRIGGER_HIGH : plaits::TRIGGER_LOW);
            if (rising) {
                if (!gate) key.lpg.Trigger(); // (with LEVEL patched the module does not ping its gate)
                key.decay.Trigger();
            }
        }
        // GATE's and DRONE's envelope, a sample at a time.
        float level[kBlock];
        for (float& l : level) l = key.env.next(shape);

        // The pitch: GLIDE, then the module's V/OCT averaged over two blocks.
        if (key.slideLeft > 0) {
            const long step = key.slideLeft < kBlock ? key.slideLeft : kBlock;
            key.slideLeft -= step;
            key.pitch = key.slideLeft == 0 ? key.pitchTo : key.pitch + key.pitchStep * static_cast<double>(step);
        }
        const float keyNote = static_cast<float>(key.pitch);
        const float note = (keyNote + key.previousNote) * 0.5f;
        key.previousNote = keyNote;

        plaits::EngineParameters p;
        p.trigger = trigger;
        const float decaySetting = now[Decay] / 100.f, colour = now[Colour] / 100.f;
        const float shortDecay = (200.f * kBlock) / kRate * stmlib::SemitonesToRatio(-96.f * decaySetting);
        key.decay.Process(shortDecay * 2.f);
        const float velocityAmount = now[Velocity] / 100.f;
        p.accent = accentOf(key.velocity, velocityAmount);
        const bool envelope = !drone; // the module's internal envelope: with TRIG patched
        p.harmonics = now[Harmonics] / 100.f;

        float envelopeAmount = 1.f, envelopeTimbre = 1.f;
        if (key.model == Speech) {
            // The module's: SPEECH's envelope fades as HARMONICS goes from its robot to LPC (with no words, HARMONICS
            // spans those three alone: CHANGES.md).
            envelopeAmount = 2.f - p.harmonics * 2.f;
            envelopeAmount = envelopeAmount < 0.f ? 0.f : (envelopeAmount > 1.f ? 1.f : envelopeAmount);
            key.speech.set_prosody_amount(envelope ? now[FmEnv] / 100.f : 0.f);
            key.speech.set_speed(envelope ? now[MorphEnv] / 100.f : 0.f);
        } else if (key.model == Chiptune) {
            // The module's: with TRIG patched, TIMBRE's attenuverter picks CHIPTUNE's own envelope, not the decay's.
            // (SELF: TIMBRE ENV at 0 when the key was struck is no envelope of its own: see below.)
            if (envelope && key.ownEnvelope) {
                envelopeTimbre = 0.f;
                key.chiptune.set_envelope_shape(now[TimbreEnv] / 100.f);
            } else {
                key.chiptune.set_envelope_shape(plaits::ChiptuneEngine::NO_ENVELOPE);
            }
        }
        const float d = key.decay.value();
        p.note = modulated(noteOf(note, now[Octave], now[Tune]), now[FmEnv] / 100.f, envelope, envelopeAmount * d * d * 48.f, -119.f, 120.f);
        p.timbre = modulated(now[Timbre] / 100.f, now[TimbreEnv] / 100.f, envelope, envelopeTimbre * d, 0.f, 1.f);
        p.morph = modulated(now[Morph] / 100.f, now[MorphEnv] / 100.f, envelope, envelopeAmount * d, 0.f, 1.f);

        const plaits::PostProcessingSettings& post = e->post_processing_settings;
        bool alreadyEnveloped = post.already_enveloped;
        e->Render(p, key.out, key.aux, kBlock, &alreadyEnveloped);
        // SELF: on the module a struck CHIPTUNE skips the gate, so at TIMBRE ENV 0 (an envelope that never falls) a
        // note would hold until the next. Here it goes through the gate then, as the others (PING's DECAY); and on GATE
        // always, so a key let go ends, its own envelope (TIMBRE ENV away from 0) inside the gate's.
        if (key.model == Chiptune && (gate || !key.ownEnvelope)) alreadyEnveloped = false;
        const bool bypass = alreadyEnveloped || drone;

        // The low-pass gate's numbers (voice.cc).
        if (!bypass) {
            const float tail = (20.f * kBlock) / kRate * stmlib::SemitonesToRatio(-72.f * decaySetting + 12.f * colour) - shortDecay;
            if (gate) {
                const float l = level[kBlock - 1];
                float compressed = 1.3f * l / (0.3f + std::fabs(l));
                compressed = compressed < 0.f ? 0.f : (compressed > 1.f ? 1.f : compressed);
                key.lpg.ProcessLP(compressed, shortDecay, tail, colour);
            } else {
                const float attack = plaits::NoteToFrequency(p.note) * static_cast<float>(kBlock) * 2.f;
                key.lpg.ProcessPing(attack, shortDecay, tail, colour);
            }
        } else {
            key.lpg.Init();
        }
        // Each output through its limiter (a negative gain) and the gate, as the module's ChannelPostProcessor, to its
        // full scale (SELF: as floats, not its DAC's 16 bits; held to +-1 as its Clip16 holds them).
        post1(key.out, post.out_gain, bypass, key.lpg, key.gateOut, key.limitOut);
        post1(key.aux, post.aux_gain, bypass, key.lpg, key.gateAux, key.limitAux);

        // Mixed, levelled and added in.
        const float auxShare = now[Aux] / 100.f, width = now[Width] / 100.f;
        const float keyLevel = post.already_enveloped ? 1.f : levelOf(key.velocity, velocityAmount); // (those read ACCENT)
        const long fadeAll = static_cast<long>(kFadeSeconds * kRate) + 1;
        float peak = 0.f;
        bool faded = false; // (a fade over inside the block: the rest of it is silence, the next note starts on the next)
        for (int i = 0; i < kBlock; ++i) {
            float l = keyLevel;
            if (drone) l *= level[i];
            if (faded) {
                l = 0.f;
            } else if (key.fadeLeft > 0) {
                l *= static_cast<float>(key.fadeLeft) / static_cast<float>(fadeAll);
                faded = --key.fadeLeft == 0;
            }
            const float o = key.out[i], a = key.aux[i];
            const float m = o + (a - o) * auxShare;
            const float left = (m + (o - m) * width) * l, right = (m + (a - m) * width) * l;
            blockL[i] += left;
            blockR[i] += right;
            const float most = std::fabs(left) > std::fabs(right) ? std::fabs(left) : std::fabs(right);
            peak = most > peak ? most : peak;
        }
        key.rng = stmlib::Random::state();
        rendered += kBlock;
        if (faded) {
            fadeOver(key);
            return;
        }

        // A key with nothing left is free: DRONE's once let go and its envelope is over; the others once quiet for
        // kQuietBlocks, let go or (struck, its sound not hanging on the hold) held.
        key.quiet = peak < kQuiet ? key.quiet + 1 : 0;
        if (!key.sounding() || key.fadeLeft > 0) return;
        if (drone ? !key.held && key.env.idle() : key.quiet >= kQuietBlocks && (!key.held || !gate || alreadyEnveloped)) {
            key.note = -1;
            key.env.stop();
            key.needReset = true;
        }
    }
    static void post1(float* x, float g, bool bypass, plaits::LPGEnvelope& lpg, plaits::LowPassGate& gate, stmlib::Limiter& limiter) {
        if (g < 0.f) limiter.Process(-g, x, kBlock);
        const float postGain = g < 0.f ? 1.f : g;
        if (!bypass) gate.Process(postGain * lpg.gain(), lpg.frequency(), lpg.hf_bleed(), x, kBlock);
        else
            for (int i = 0; i < kBlock; ++i) x[i] *= postGain;
        for (int i = 0; i < kBlock; ++i) x[i] = x[i] < -1.f ? -1.f : (x[i] > 1.f ? 1.f : x[i]);
    }
    // A fade (a steal's, allNotesOff's) is over: the key is free, its model to start afresh, and the waiting note on.
    void fadeOver(Key& key) {
        key.note = -1;
        key.env.stop();
        key.needReset = true;
        if (key.nextNote >= 0) {
            const int n = key.nextNote;
            key.nextNote = -1;
            start(key, n, key.nextVelocity, key.nextFrom, key.nextSeconds, key.nextSeed);
            if (!key.nextHeld) key.held = false, key.env.off();
        }
    }

    // The next block of 12 at the module's rate.
    void block() {
        if (macroMoving) macroStep();
        slide();
        for (int i = 0; i < kBlock; ++i) blockL[i] = blockR[i] = 0.f;
        bool any = false;
        for (Key& key : keys) {
            if (!key.sounding()) continue;
            any = true;
            keyBlock(key);
        }
        for (int i = 0; i < kBlock; ++i) blockL[i] *= gain, blockR[i] *= gain;
        clock += kBlock;
        blockSilent = !any;
    }
    void pull(float& l, float& r) {
        if (place == kBlock) {
            block();
            place = 0;
        }
        l = blockL[place];
        r = blockR[place];
        ++place;
    }
};

Weave::Weave() : state_(new State) {}
Weave::~Weave() = default;

void Weave::prepare(float sampleRate) {
    State& s = *state_;
    s.engineRate = sampleRate > 0.f ? sampleRate : kRate;
    s.converting = s.engineRate != kRate;
    if (s.converting) s.converter.prepare(kRate, s.engineRate);
    s.endLines();
    s.work();
    s.snap();
}

int Weave::presetCount() { return kPresetCount; }
const char* Weave::presetName(int index) { return index >= 0 && index < kPresetCount ? kPresets[index].name : ""; }
const char* Weave::presetCategory(int index) { return index >= 0 && index < kPresetCount ? kPresets[index].category : ""; }
WeavePatch Weave::presetPatch(int index) { return State::presetPatch(index); }

void Weave::selectPreset(int index) {
    State& s = *state_;
    for (float& m : s.macro) m = 0.5f;
    s.endLines();
    s.load(presetPatch(index));
}
void Weave::setSetting(int id, int value) {
    if (id < 0 || id >= kSettings) return;
    state_->patch.value[id] = settingHeld(id, value);
    state_->work();
}
void Weave::setMacro(int macro, float value) {
    if (macro < 0 || macro >= kMacros || !(value == value)) return;
    state_->setMacro(macro, value < 0.f ? 0.f : (value > 1.f ? 1.f : value));
}
void Weave::noteSeed(std::uint32_t seed) {
    state_->seedNext = seed;
    state_->seedGiven = true;
}
void Weave::noteOn(int note, float velocity) { state_->strike(note, velocity, -1.0, 0.0); }
void Weave::noteOnFrom(int note, float velocity, int from, float seconds) {
    state_->strike(note, velocity, static_cast<double>(from), static_cast<double>(seconds));
}
void Weave::noteOff(int note) {
    for (auto& key : state_->keys) {
        if (key.note == note && key.held) {
            key.held = false;
            key.env.off();
        }
        if (key.nextNote == note) key.nextHeld = false;
    }
}
void Weave::allNotesOff() {
    State& s = *state_;
    s.liveCount = 0;
    for (auto& key : s.keys) s.fadeOut(key);
}
void Weave::stopNotes() {
    for (auto& key : state_->keys) {
        key.held = false;
        key.env.off();
    }
}

void Weave::render(float* left, float* right, int frames) {
    State& s = *state_;
    // Asleep: nothing sounding, the block played out was silence and the converter's history is zeros. The clock
    // moves on a block at a time, as it would.
    if (!s.anySounding() && s.blockSilent && (!s.converting || s.converter.silent())) {
        int samples = s.converting ? s.converter.skip(frames) : frames;
        for (int i = 0; i < frames; ++i) left[i] = right[i] = 0.f;
        while (samples > 0) {
            if (s.place == kBlock) {
                s.place = 0;
                s.clock += kBlock;
                if (s.macroMoving) s.macroStep();
                s.slide();
            }
            const int take = kBlock - s.place < samples ? kBlock - s.place : samples;
            s.place += take;
            samples -= take;
        }
        return;
    }
    if (!s.converting) {
        for (int i = 0; i < frames; ++i) s.pull(left[i], right[i]);
        return;
    }
    s.converter.render([&s](float& l, float& r) { s.pull(l, r); }, left, right, frames);
}

int Weave::keysSounding() const {
    int n = 0;
    for (const auto& key : state_->keys) n += key.sounding() ? 1 : 0;
    return n;
}
bool Weave::sounding(int note) const {
    for (const auto& key : state_->keys)
        if ((key.note == note && key.fadeLeft == 0) || key.nextNote == note) return true;
    return false;
}
int Weave::modelOf(int note) const {
    for (const auto& key : state_->keys)
        if (key.note == note && key.fadeLeft == 0) return key.strike ? key.wantModel : key.model;
    return -1;
}
long Weave::samplesRendered() const { return state_->rendered; }
float Weave::macroNow(int macro) const { return macro >= 0 && macro < kMacros ? state_->macroNow(macro) : 0.f; }
float Weave::settingNow(int id) const { return id >= 0 && id < kSettings ? state_->now[id] : 0.f; }

} // namespace apotheca
