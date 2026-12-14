#pragma once
// WEAVE's rules (docs/plans/weave-plan.md): its settings, models, macros and how each reads, with no state, no sound
// and no SDL. The synth is weave.hpp / engine/src/weave.cpp; the 24 models are the macro oscillator's own
// (third_party/eurorack/plaits, MIT).
//
// One MODEL of 24, three knobs whose meaning changes with it (HARMONICS, TIMBRE, MORPH), and the module's low-pass
// gate. Every setting is one of the module's knobs (FAITHFUL) but for these, the port's own (SELF):
//   OCTAVE and TUNE   the module's FREQUENCY knob: here the key is the pitch, so an octave switch and cents
//   AMP               what the module's TRIG and LEVEL inputs had in them: PING (TRIG), GATE (TRIG and LEVEL, an
//                     envelope held as long as the key), DRONE (neither)
//   ATTACK, RELEASE   GATE's and DRONE's envelope (the shared envelope.hpp's scale)
//   AUX, WIDTH        how the module's two outputs are heard
//   VOICES            POLY: six modules, one a key; MONO: one, the module itself
//   LEVEL, VELOCITY   a track's level, and how far a note's velocity is the module's ACCENT

#include <cmath>
#include <cstdio>

namespace apotheca {
namespace weave {

// ---- models --------------------------------------------------------------------------------
// The module's first 16 (firmware 1.0), then the 8 of 1.2. The order is in songs: appended, never reordered.
enum Model {
    Analog, Waveshape, Fm, Formant, Harmonic, Wavetable, Chords, Speech,
    Swarm, Noise, Particle, String, Modal, Kick, Snare, HiHat,
    Filtered, Phase, SixOpA, SixOpB, SixOpC, Terrain, Ensemble, Chiptune,
    kModels
};
static_assert(kModels == 24, "the module's 24 models");
inline int modelHeld(int m) { return m < 0 ? 0 : (m >= kModels ? kModels - 1 : m); }
inline const char* modelName(int m) {
    static const char* const names[kModels] = {
        "ANALOG", "WAVESHAPE", "FM", "FORMANT", "HARMONIC", "WAVETABLE", "CHORDS", "SPEECH",
        "SWARM", "NOISE", "PARTICLE", "STRING", "MODAL", "KICK", "SNARE", "HI-HAT",
        "FILTERED", "PHASE", "6-OP A", "6-OP B", "6-OP C", "TERRAIN", "ENSEMBLE", "CHIPTUNE"};
    return names[modelHeld(m)];
}
// A few words on what the model is (the manual's table, shortened): for the WiFi page and the tests.
inline const char* modelSays(int m) {
    static const char* const says[kModels] = {
        "two classic waves", "a triangle shaped and folded", "two-operator FM", "two formants from grains",
        "additive harmonics", "wavetables", "four-note chords", "vowels and consonants",
        "eight drifting saws", "clocked filtered noise", "dust through filters", "a plucked inharmonic string",
        "a struck resonator", "an analog kick", "an analog snare", "an analog hi-hat",
        "classic waves through a filter", "phase distortion", "6-operator FM, bank A", "6-operator FM, bank B",
        "6-operator FM, bank C", "a path over a wave terrain", "a string machine", "a chip's pulses and arpeggios"};
    return says[modelHeld(m)];
}
// The module's own number for each (the order its voice registers them: voice.cc).
inline int moduleEngine(int m) {
    static const int engine[kModels] = {8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 0, 1, 2, 3, 4, 5, 6, 7};
    return engine[modelHeld(m)];
}

// ---- settings ------------------------------------------------------------------------------
// Ids are appended, never reordered: songs and presets store them by number.
enum Setting {
    ModelSetting, // 0..23
    Octave,       // -2..2
    Tune,         // -100..100 cents
    Harmonics,    // 0..100
    Timbre,       // 0..100
    Morph,        // 0..100
    Amp,          // 0..2: PING, GATE, DRONE
    Decay,        // 0..100: the module's DECAY (the low-pass gate's and the envelope's)
    Colour,       // 0..100: the module's LPG COLOUR (0: a low-pass, 100: a plain level)
    Attack,       // 0..100: GATE's and DRONE's (envelope.hpp's scale)
    Release,      // 0..100
    FmEnv,        // -100..100: the module's FM attenuverter, the decay envelope on the pitch
    TimbreEnv,    // -100..100: its TIMBRE attenuverter
    MorphEnv,     // -100..100: its MORPH attenuverter
    Aux,          // 0..100: OUT to AUX
    Width,        // 0..100: OUT to the left, AUX to the right
    Voices,       // 0..1: POLY, MONO
    Level,        // -24..6 dB
    Velocity,     // 0..100: how far a note's velocity is the module's ACCENT (0: always 0.8, the module's own)
    kSettings
};
constexpr int kSettingRoom = 24; // room for five more, at 0
static_assert(kSettings == 19, "ids are appended, never reordered");
enum AmpKind { kAmpPing, kAmpGate, kAmpDrone, kAmps };
enum VoicesKind { kPoly, kMono, kVoicesKinds };

inline int settingMin(int id) {
    switch (id) {
    case Octave: return -2;
    case Tune: case FmEnv: case TimbreEnv: case MorphEnv: return -100;
    case Level: return -24;
    default: return 0;
    }
}
inline int settingMax(int id) {
    switch (id) {
    case ModelSetting: return kModels - 1;
    case Octave: return 2;
    case Amp: return kAmps - 1;
    case Voices: return kVoicesKinds - 1;
    case Level: return 6;
    default: return 100;
    }
}
// The usual values: the module's knobs at noon (HARMONICS, TIMBRE, MORPH, DECAY, COLOUR), its attenuverters at
// noon (0), and the port's: PING, POLY, RELEASE 30, VELOCITY 100.
inline int settingUsual(int id) {
    static const int usual[kSettings] = {Analog, 0, 0, 50, 50, 50, kAmpPing, 50, 50, 0, 30, 0, 0, 0, 0, 0, kPoly, 0, 100};
    return id < 0 || id >= kSettings ? 0 : usual[id];
}
inline int settingHeld(int id, int value) {
    const int lo = settingMin(id), hi = settingMax(id);
    return value < lo ? lo : (value > hi ? hi : value);
}
inline bool settingIsChoice(int id) { return id == ModelSetting || id == Amp || id == Voices; }
inline const char* ampName(int a) {
    static const char* const names[kAmps] = {"PING", "GATE", "DRONE"};
    return names[a < 0 || a >= kAmps ? 0 : a];
}
inline const char* voicesName(int v) { return v == kMono ? "MONO" : "POLY"; }

// ---- macros --------------------------------------------------------------------------------
// The module's three knobs, its DECAY and COLOUR, the TIMBRE attenuverter, the AUX blend, and MODEL. None is a
// choice, so each takes a MOD. MODEL is taken at each strike (as the module takes its MODEL input on a trigger):
// a STEPPER on it plays each note on a model of its own.
enum Macro { MacroHarmonics, MacroTimbre, MacroMorph, MacroDecay, MacroColour, MacroTimbreEnv, MacroAux, MacroModel, kMacros };
static_assert(kMacros == 8, "every synth has eight macros (kSynthMacros)");
inline int macroSetting(int macro) {
    static const int setting[kMacros] = {Harmonics, Timbre, Morph, Decay, Colour, TimbreEnv, Aux, ModelSetting};
    return setting[macro < 0 || macro >= kMacros ? 0 : macro];
}
// The house rule (ACID's, LEGION's): below the middle slides the setting from the patch's value down to its least,
// above it up to its most; 0.5 is the patch exactly.
inline float macroBent(float patch, float macro, float least, float most) {
    if (macro == 0.5f) return patch;
    return macro < 0.5f ? least + (patch - least) * (macro * 2.f) : patch + (most - patch) * ((macro - 0.5f) * 2.f);
}
// The model a MODEL macro at `macro` (0..1) bends the patch's `model` to: the nearest.
inline int modelBent(int model, float macro) {
    const float v = macroBent(static_cast<float>(modelHeld(model)), macro, 0.f, static_cast<float>(kModels - 1));
    return modelHeld(static_cast<int>(std::floor(v + 0.5f)));
}

// ---- keys ----------------------------------------------------------------------------------
constexpr int kKeys = 6;               // SELF (the plan's call 3): POLY's keys, each a whole module
constexpr int kBlock = 12;             // the module's block (plaits::kBlockSize): everything moves on it
constexpr float kRate = 48000.f;       // the module's rate; at another the engine gets it through RateConverter
constexpr int kMemoryBytes = 16384;    // a key's working memory, shared by its models (the module's shared_buffer)
constexpr double kFadeSeconds = 0.005; // a stolen key, and every key at allNotesOff
constexpr float kKnobSeconds = 0.010f; // a knob turned (a setting, a macro) slides in over about this
constexpr float kQuiet = 1e-4f;        // under this (the module's full scale is 1: -80 dB, envelope.hpp's kSilent) a block is quiet
                                       // (6-OP's released operators rest at -90 dB, never at nothing)
constexpr int kQuietBlocks = 400;      // 0.1 s of quiet blocks: a key with nothing left is free
// SELF: the module's full scale (its DAC's) to Apotheca's 1.0 at LEVEL 0 dB. Six keys struck together at velocity 1
// on a track at its usual LEVEL stay under the master's soft ceiling (0.8) in every preset (weave_test testLevel).
constexpr float kOutputGain = 0.13f;
// The module's ACCENT with nothing in LEVEL.
constexpr float kAccentUsual = 0.8f;
// A note's ACCENT and, for the models the low-pass gate shapes, its level: VELOCITY's share of the note's velocity.
inline float accentOf(float velocity, float amount) { return kAccentUsual + (velocity - kAccentUsual) * amount; }
inline float levelOf(float velocity, float amount) { return 1.f + (velocity - 1.f) * amount; }
// A key's pitch as the module's note (MIDI numbers: 69 is 440 Hz).
inline float noteOf(double key, float octave, float tuneCents) { return static_cast<float>(key) + 12.f * octave + tuneCents / 100.f; }

// ---- readings ------------------------------------------------------------------------------
// The chords CHORDS, ENSEMBLE and CHIPTUNE play (the module's chord bank, chord_bank.cc, in its order).
constexpr int kChords = 11;
inline const char* chordName(int c) {
    static const char* const names[kChords] = {"OCTAVE", "FIFTH", "SUS4", "MINOR", "MINOR 7", "MINOR 9", "MINOR 11", "6/9", "MAJOR 9", "MAJOR 7", "MAJOR"};
    return names[c < 0 ? 0 : (c >= kChords ? kChords - 1 : c)];
}
// The step a knob at `value` (0..100) sits in, as the module's quantizer takes it (HysteresisQuantizer2, not
// symmetric: `scale` x the knob, floored), with no hysteresis: the model keeps a step a hair past its edge when the
// knob comes from the other side.
inline int stepOf(int value, float scale, int steps) {
    const int s = static_cast<int>(std::floor(static_cast<float>(value) / 100.f * scale));
    return s < 0 ? 0 : (s >= steps ? steps - 1 : s);
}
inline int chordOf(int harmonics) { return stepOf(harmonics, 1.02f * kChords, kChords); }
inline int patchOf(int harmonics) { return stepOf(harmonics, 1.02f * 32.f, 32); } // the 6-ops' 32 a bank
// HARMONICS where it picks something, as the device reads it beside the model; false where it is a plain amount.
inline bool harmonicsNamed(int model, int harmonics, char* out, int size) {
    const std::size_t n = static_cast<std::size_t>(size);
    switch (modelHeld(model)) {
    case Chords: case Ensemble: case Chiptune: std::snprintf(out, n, "%s", chordName(chordOf(harmonics))); return true;
    case SixOpA: case SixOpB: case SixOpC: std::snprintf(out, n, "PATCH %d", patchOf(harmonics) + 1); return true;
    case Speech: // (the three synths SPEECH crossfades: a formant filter, the robot, LPC; words left out)
        std::snprintf(out, n, "%s", harmonics < 25 ? "FORMANT" : (harmonics <= 75 ? "ROBOT" : "LPC"));
        return true;
    default: return false;
    }
}

} // namespace weave
} // namespace apotheca
