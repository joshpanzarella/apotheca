#pragma once
// LEGION's rules (docs/plans/shapetaker-ports-plan.md, "LEGION"): its settings, macros and how each reads,
// with no state, no sound and no SDL. The synth is legion.hpp / engine/src/legion.cpp; the seven saws are the
// owner's Shapetaker module's own (engine/src/shapetaker/legion_core.hpp).
//
// Every setting is one of the module's knobs or menu items, in the module's own range and usual value
// (FAITHFUL to the module, src/legion.cpp), but for these, the port's own (SELF):
//   OCTAVE and TUNE   the module's FREQ knob (-4..4 octaves, continuous): here the key is the pitch, so an
//                     octave switch and a fine tune in cents
//   START             the module's SCATTER input (a trigger) and its menu's SCATTER ALIGNED, as what a key's
//                     strike does to the saws: FREE (nothing: the saws run on, as the module's with nothing in
//                     SCATTER), SCATTER (every strike scrambles them, the module's crossfade), ALIGN (every
//                     strike starts all seven at zero, the module's aligned scatter, a hard sync)
//   LOCK              the module's LOCK gate, held or not
//   OVERSAMPLE        the module has none (1X is the module, but for the DC blocker below); 2X works the saws
//                     at twice the rate and brings them down through the house's half-band filter: cleaner tops,
//                     twice the work. 1X as it comes, 2X the most (owner, 2026-12-14: LEGION came to the
//                     handheld, "strip Legion down to fit on the handheld if necessary"; 4X and 8X were cut)
//   the envelope      ATTACK, DECAY, SUSTAIN, RELEASE (the module has none: a VCA does it in Rack), and LEVEL

#include <cmath>

namespace apotheca {
namespace legion {

// ---- settings ------------------------------------------------------------------------------
// Ids are appended, never reordered: songs and presets store them by number.
enum Setting {
    Octave,     // -2..2
    Tune,       // -100..100 cents
    Detune,     // 0..100: DETUNE, through Szabo's curve (reads as the module's: half the outer saws' spread, cents)
    Mix,        // 0..100: MIX, the six side saws against the centre one
    Width,      // 0..100: STEREO WIDTH
    Drift,      // 0..100: DRIFT
    Coupling,   // -100..100: COUPLING (below 0 the saws push apart)
    Feedback,   // 0..100: FEEDBACK
    Lock,       // 0..1: OFF, ON (the LOCK gate held)
    Start,      // 0..2: FREE, SCATTER, ALIGN
    Highpass,   // 0..1: OFF, ON (the module's menu item; on as it comes)
    Oversample, // 0..1: 1X, 2X (4X and 8X were 2 and 3: cut for the handheld, 2026-12-14)
    Attack,     // 0..100: the shared envelope's (envelope.hpp), SELF
    Decay,      // 0..100
    Sustain,    // 0..100
    Release,    // 0..100
    Level,      // -24..6 dB, SELF
    kSettings
};
constexpr int kSettingRoom = 24; // room for seven more, at 0
constexpr int kOversampleMost = 1; // OVERSAMPLE's top: 2X (the handheld's cut, 2026-12-14)
static_assert(kSettings == 17, "ids are appended, never reordered");
enum StartKind { kStartFree, kStartScatter, kStartAlign, kStarts };

inline int settingMin(int id) {
    switch (id) {
    case Octave: return -2;
    case Tune: case Coupling: return -100;
    case Level: return -24;
    default: return 0;
    }
}
inline int settingMax(int id) {
    switch (id) {
    case Octave: return 2;
    case Lock: case Highpass: return 1;
    case Start: return kStarts - 1;
    case Oversample: return kOversampleMost;
    case Level: return 6;
    default: return 100;
    }
}
// The usual values: the module's own (a fresh Legion: DETUNE 62%, MIX 55%, WIDTH 80%, the rest at rest,
// HIGHPASS on, and its own rate: OVERSAMPLE 1X; it was 2X before the handheld, twice the work), and this
// port's envelope.
inline int settingUsual(int id) {
    static const int usual[kSettings] = {0, 0, 62, 55, 80, 0, 0, 0, 0, kStartFree, 1, 0, 0, 50, 100, 30, 0};
    return id < 0 || id >= kSettings ? 0 : usual[id];
}
inline int settingHeld(int id, int value) {
    const int lo = settingMin(id), hi = settingMax(id);
    return value < lo ? lo : (value > hi ? hi : value);
}
inline bool settingIsChoice(int id) { return id == Lock || id == Start || id == Highpass || id == Oversample; }
inline const char* startName(int s) {
    static const char* const names[kStarts] = {"FREE", "SCATTER", "ALIGN"};
    return names[s < 0 || s >= kStarts ? 0 : s];
}
inline int oversampleOctaves(int setting) { return setting < 0 ? 0 : (setting > kOversampleMost ? kOversampleMost : setting); }
inline int oversampleOf(int setting) { return 1 << oversampleOctaves(setting); }

// ---- macros --------------------------------------------------------------------------------
// The module's five CV jacks (DETUNE, MIX, DRIFT, COUPLING, FEEDBACK), then WIDTH, ATTACK and RELEASE: what a
// cable did in Rack, a macro (a MOD, automation) does here. None is a choice.
enum Macro { MacroDetune, MacroMix, MacroDrift, MacroCoupling, MacroFeedback, MacroWidth, MacroAttack, MacroRelease, kMacros };
static_assert(kMacros == 8, "every synth has eight macros (kSynthMacros)");
inline int macroSetting(int macro) {
    static const int setting[kMacros] = {Detune, Mix, Drift, Coupling, Feedback, Width, Attack, Release};
    return setting[macro < 0 || macro >= kMacros ? 0 : macro];
}
// The house rule (ACID's, CLAIRAUDIENT's): below the middle slides the setting from the patch's value down to
// its least, above it up to its most; 0.5 is the patch exactly.
inline float macroBent(float patch, float macro, float least, float most) {
    if (macro == 0.5f) return patch;
    return macro < 0.5f ? least + (patch - least) * (macro * 2.f) : patch + (most - patch) * ((macro - 0.5f) * 2.f);
}

// ---- keys ----------------------------------------------------------------------------------
// SELF: keys sounding at once (each is seven saws). Six since LEGION came to the handheld (2026-12-14; it was eight
// on the phone): at 1X a key is about 0.28% of a desk core, six 1.7%, about a fifth to a third of a handheld core.
constexpr int kKeys = 6;
constexpr double kFadeSeconds = 0.005;  // a stolen key, and every key at allNotesOff
// SELF: the module's volts to Apotheca's 1.0 at LEVEL 0 dB. Every key at velocity 1 on a track at its usual
// LEVEL stays under the master's soft ceiling (0.8) in every preset, struck together (shapetaker_test
// testLegionLevel: with eight keys 0.0325 reached 0.975, so 0.025; six are quieter). One key held is then about
// -24 dBFS: kept as it was, so a key is as loud as on the phone.
constexpr float kOutputGain = 0.025f;
constexpr float kKnobSeconds = 0.010f; // SELF: a knob turned (a setting, a macro) slides in over about this
constexpr float kC4Hz = 261.6256f;     // the module's 0 V
// SELF (owner, 2026-12-04): a DC blocker on each key's saws, the module's own kind (Shapetaker's processDCBlock, a
// one-pole highpass) at CLAIRAUDIENT's 2 Hz (its fix 3). The module has none: FEEDBACK 100 with HIGHPASS off left DC
// at -31 dBFS. It runs at the working rate, before the key's envelope (legion.cpp says why), so 1X is the module's
// voice through this blocker, times the envelope and the gain. `rate` is the working rate (48 kHz x OVERSAMPLE).
constexpr float kDcBlockHz = 2.f;
inline float dcBlockCoeff(float rate) { return 1.f - (2.f * 3.14159265358979f * kDcBlockHz / rate); }
// A key's pitch in octaves from C4 (MIDI 60), as the module's V/OCT plus FREQ.
inline float octavesOf(double key, float octave, float tuneCents) {
    return static_cast<float>((key - 60.0) / 12.0) + octave + tuneCents / 1200.f;
}

} // namespace legion
} // namespace apotheca
