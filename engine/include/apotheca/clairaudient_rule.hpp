#pragma once
// CLAIRAUDIENT's rules (docs/plans/shapetaker-ports-plan.md): its settings, macros and how each reads,
// with no state, no sound and no SDL. The synth is clairaudient.hpp / engine/src/clairaudient.cpp; the
// oscillators are the owner's Shapetaker module's own (engine/src/shapetaker/clairaudient_core.hpp).
//
// Every setting is one of the module's knobs or menu items, in the module's own range and usual value
// (FAITHFUL to the module, src/clairaudient.cpp), but for the five that are this port's own (SELF): the
// key's envelope (ATTACK, DECAY, SUSTAIN, RELEASE: Rack's module has none, a VCA does it) and LEVEL.
// The module's two sync switches are one choice here (SYNC: OFF, CROSS, REVERSE, MUTUAL), which loses
// nothing: with CROSS on, the module's reverse switch does nothing.

#include <cmath>

namespace apotheca {
namespace clairaudient {

// ---- settings ------------------------------------------------------------------------------
// Ids are appended, never reordered: songs and presets store them by number.
enum Setting {
    VOctave,   // -2..2: V's octave (the module's V FREQ, snapped to octaves)
    ZSemi,     // -24..24: Z's semitones (the module's Z FREQ, snapped to semitones)
    VFine,     // -20..20 cents: how far apart V's two copies are (the module's V FINE)
    ZFine,     // -20..20 cents: Z's
    VShape,    // 0..100: saw to sigmoid to a razor edge (PWM: the pulse width)
    ZShape,    // 0..100
    Xfade,     // 0..100: V alone to Z alone, equal power
    Sync,      // 0..3: OFF, CROSS, REVERSE, MUTUAL
    Chance,    // 0..100: REV. CHANCE, how often a reverse flip happens
    Depth,     // 0..100: FORMANT DEPTH
    Ratio,     // 0..7: FORMANT RATIO, x0.5 x1 x1.5 x2 x3 x4 x5 x7
    Asym,      // 0..100: SLOPE ASYMMETRY
    Width,     // 0..100: STEREO WIDTH (reads 0 to 200%; 50 is the natural 100%)
    Wave,      // 0..1: SIGMOID (the sigmoid saw), PWM
    Fade,      // 0..1: EQUAL (equal power), SWAP (stereo swap)
    Vintage,   // 0..100: the module's VINTAGE macro (drift, voice character, bus colour together)
    Noise,     // 0..100: the module's NOISE
    Oversample,// 0..3: 1X, 2X, 4X, 8X
    Attack,    // 0..100: the shared envelope's (envelope.hpp), SELF
    Decay,     // 0..100
    Sustain,   // 0..100
    Release,   // 0..100
    Level,     // -24..6 dB, SELF
    kSettings
};
constexpr int kSettingRoom = 32; // room for nine more, at 0
static_assert(kSettings == 23, "ids are appended, never reordered");
enum SyncKind { kSyncOff, kSyncCross, kSyncReverse, kSyncMutual, kSyncs };

inline int settingMin(int id) {
    switch (id) {
    case VOctave: return -2;
    case ZSemi: return -24;
    case VFine: case ZFine: return -20;
    case Level: return -24;
    default: return 0;
    }
}
inline int settingMax(int id) {
    switch (id) {
    case VOctave: return 2;
    case ZSemi: return 24;
    case VFine: case ZFine: return 20;
    case Sync: return kSyncs - 1;
    case Ratio: return 7;
    case Wave: case Fade: return 1;
    case Oversample: return 3;
    case Level: return 6;
    default: return 100;
    }
}
// The usual values: the module's own (a fresh Clairaudient), and this port's envelope.
inline int settingUsual(int id) {
    static const int usual[kSettings] = {0, 0, 0, 0, 50, 50, 50, kSyncOff, 100, 50, 3, 35, 50, 0, 0, 50, 0, 2, 0, 50, 100, 30, 0};
    return id < 0 || id >= kSettings ? 0 : usual[id];
}
inline int settingHeld(int id, int value) {
    const int lo = settingMin(id), hi = settingMax(id);
    return value < lo ? lo : (value > hi ? hi : value);
}
inline bool settingIsChoice(int id) { return id == Sync || id == Ratio || id == Wave || id == Fade || id == Oversample; }
inline const char* syncName(int s) {
    static const char* const names[kSyncs] = {"OFF", "CROSS", "REVERSE", "MUTUAL"};
    return names[s < 0 || s >= kSyncs ? 0 : s];
}
inline const char* ratioName(int r) {
    static const char* const names[8] = {"X0.5", "X1", "X1.5", "X2", "X3", "X4", "X5", "X7"};
    return names[r < 0 || r > 7 ? 3 : r];
}
inline int oversampleOf(int setting) { return 1 << (setting < 0 ? 0 : (setting > 3 ? 3 : setting)); }

// ---- macros --------------------------------------------------------------------------------
// The module's six CV jacks (V SHAPE, Z SHAPE, XFADE, FORMANT DEPTH, STEREO WIDTH, REV. CHANCE), then ASYM
// and RELEASE: what a cable did in Rack, a macro (a MOD, automation) does here. None is a choice.
enum Macro { MacroVShape, MacroZShape, MacroXfade, MacroDepth, MacroWidth, MacroAsym, MacroChance, MacroRelease, kMacros };
static_assert(kMacros == 8, "every synth has eight macros (kSynthMacros)");
inline int macroSetting(int macro) {
    static const int setting[kMacros] = {VShape, ZShape, Xfade, Depth, Width, Asym, Chance, Release};
    return setting[macro < 0 || macro >= kMacros ? 0 : macro];
}
// The house rule (ACID's, PHYSIC's): below the middle slides the setting from the patch's value down to its
// least, above it up to its most; 0.5 is the patch exactly.
inline float macroBent(float patch, float macro, float least, float most) {
    if (macro == 0.5f) return patch;
    return macro < 0.5f ? least + (patch - least) * (macro * 2.f) : patch + (most - patch) * ((macro - 0.5f) * 2.f);
}

// ---- keys ----------------------------------------------------------------------------------
constexpr int kKeys = 8;                // SELF: keys sounding at once (each is two oscillators, four copies)
constexpr double kFadeSeconds = 0.005;  // a stolen key, and every key at allNotesOff
constexpr float kOutputGain = 0.13f;    // SELF: the module's 5 V is 1.0 at LEVEL 0 dB times this. 0.13 (was 0.25, the
                                        // plan section 7, fix 5; the owner took 0.13 over 0.14 for room, 2026-12-03):
                                        // eight keys at velocity 1 on a track at its usual LEVEL peak about 0.7 dB
                                        // under the master's soft ceiling (0.8) in every preset
constexpr float kKnobSeconds = 0.010f;  // SELF: a knob turned (a setting, a macro) slides in over about this
// A key's pitch, as V's V/OCT: 0 V is C4 (MIDI 60), the module's middle C.
inline float voctOf(double key) { return static_cast<float>((key - 60.0) / 12.0); }

} // namespace clairaudient
} // namespace apotheca
