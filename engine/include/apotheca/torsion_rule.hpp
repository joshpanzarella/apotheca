#pragma once
// TORSION's rules (docs/plans/shapetaker-ports-plan.md, "TORSION"): its settings, macros and how each reads, with
// no state, no sound and no SDL. The synth is torsion.hpp / engine/src/torsion.cpp; the voice is the owner's
// Shapetaker module's own sums (engine/src/shapetaker/torsion_core.hpp).
//
// Every setting is one of the module's knobs or menu items, in the module's own range and usual value (FAITHFUL to
// the module, src/torsion.cpp), but for these, the port's own (SELF):
//   OCTAVE and TUNE   the module's COARSE knob is OCTAVE (its own -2..2 octaves); TUNE (cents) is the port's: the key
//                     is the pitch, as the module's V/OCT
//   PHASE             the module's menu item "reset oscillator phases on gate/trig": FREE (the module's usual: the
//                     phases run on from wherever they were, which here is a place the strike's seed rolls) or RESET
//                     (every strike starts both lines and the sub at zero)
//   OVERSAMPLE        the module's menu (1X, 2X, 4X; 4X its usual): the same, the decimators the house's
//   LEVEL             the port's (dB)
// The module's TORSION CV and FEEDBACK CV attenuverters are not here: a macro turns the knob itself. Its own
// six-stage contour is the key's loudness and brightness (the module's VCA): there is no other envelope.

#include <cmath>

namespace apotheca {
namespace torsion {

// ---- settings ------------------------------------------------------------------------------
// Ids are appended, never reordered: songs and presets store them by number.
enum Setting {
    Octave,         // -2..2: COARSE
    Tune,           // -100..100 cents, SELF
    Ratio,          // 0..4: LINE B RATIO (1:2, 1:1, 3:2, 2:1, 3:1)
    Detune,         // 0..100: DETUNE, line B's, 0..20 cents (a fifth of a cent a step)
    ShapeA,         // 0..4: LINE A WARP (SINE, RESONANT, DOUBLE, SAW PULSE, PULSE)
    ShapeB,         // 0..4: LINE B WARP
    Sync,           // 0..2: HARD SYNC (OFF, A > B, B > A)
    Sub,            // 0..200: SUB (the module's 0..2, read as 0..200%)
    Depth,          // 0..100: TORSION (the DCW depth; the module names the param "torsion depth")
    Symmetry,       // 0..100: SYMMETRY (50 neutral)
    Feedback,       // 0..100: FEEDBACK
    Interaction,    // 0..3: OSC INTERACTION (INDEPENDENT, CROSS MOD, B FOLLOWS A, RING MOD)
    Relation,       // 0..3: the menu's DCW RELATIONSHIP (PARALLEL, OPPOSED, A ONLY, B ONLY)
    KeyTrack,       // 0..1: the menu's KEY FOLLOW
    Velocity,       // 0..1: the menu's VELOCITY SENSITIVITY (the DCW depth)
    FeedbackFrom,   // 0..1: the menu's FEEDBACK SOURCE (CLEAN, CLASSIC; CLASSIC its usual)
    Stage1,         // 0..100: STAGE 1..6 LEVEL
    Stage2,
    Stage3,
    Stage4,
    Stage5,
    Stage6,
    SustainStage,   // 1..6: the menu's SUSTAIN STAGE
    EndStage,       // 1..6: the menu's END STAGE
    Time,           // -100..100: STAGE TIME SCALE (4^v: x0.25..x4)
    Rate1,          // -100..100: STAGE 1..6 RATE (8^v: x0.125..x8)
    Rate2,
    Rate3,
    Rate4,
    Rate5,
    Rate6,
    Loop,           // 0..1: the menu's LOOP (a held key loops the stages before its sustain)
    Chorus,         // 0..1: CHORUS
    Vintage,        // 0..1: the menu's VINTAGE (drift, hiss, clock bleed; on as it comes)
    Phase,          // 0..1: FREE, RESET (the menu's phase reset), SELF in how FREE starts
    Oversample,     // 0..2: 1X, 2X, 4X (4X as it comes)
    Level,          // -24..6 dB, SELF
    kSettings
};
constexpr int kSettingRoom = 48; // room for eleven more, at 0
static_assert(kSettings == 37, "ids are appended, never reordered");
constexpr int kStages = 6;
enum Shape { kSine, kResonant, kDouble, kSawPulse, kPulse, kShapes };
enum SyncKind { kSyncOff, kSyncAB, kSyncBA, kSyncs };
enum InteractionKind { kIndependent, kCrossMod, kFollow, kRingMod, kInteractions };
enum RelationKind { kParallel, kOpposed, kAOnly, kBOnly, kRelations };

inline int settingMin(int id) {
    switch (id) {
    case Octave: return -2;
    case Tune: return -100;
    case Time: case Rate1: case Rate2: case Rate3: case Rate4: case Rate5: case Rate6: return -100;
    case SustainStage: case EndStage: return 1;
    case Level: return -24;
    default: return 0;
    }
}
inline int settingMax(int id) {
    switch (id) {
    case Octave: return 2;
    case Ratio: case ShapeA: case ShapeB: return 4;
    case Sync: case Oversample: return 2;
    case Sub: return 200;
    case Interaction: case Relation: return 3;
    case KeyTrack: case Velocity: case FeedbackFrom: case Loop: case Chorus: case Vintage: case Phase: return 1;
    case SustainStage: case EndStage: return kStages;
    case Level: return 6;
    default: return 100;
    }
}
// The usual values: the module's own (a fresh Torsion: line B at 1:1, both lines a sine, TORSION 0, SYMMETRY 50%,
// the contour 100 100 50 50 0 0 at x1 with SUSTAIN and END on stage 6, FEEDBACK from the output, VINTAGE on, 4X),
// and this port's TUNE 0 and LEVEL 0.
inline int settingUsual(int id) {
    static const int usual[kSettings] = {0, 0, 1, 0, kSine, kSine, kSyncOff, 0,             // OSC
                                         0, 50, 0, kIndependent, kParallel, 0, 0, 1,        // WARP
                                         100, 100, 50, 50, 0, 0, 6, 6,                      // CONTOUR
                                         0, 0, 0, 0, 0, 0, 0, 0,                            // RATES
                                         0, 1, 0, 2, 0};                                    // VOICE
    return id < 0 || id >= kSettings ? 0 : usual[id];
}
inline int settingHeld(int id, int value) {
    const int lo = settingMin(id), hi = settingMax(id);
    return value < lo ? lo : (value > hi ? hi : value);
}
inline bool settingIsChoice(int id) {
    switch (id) {
    case Octave: case Ratio: case ShapeA: case ShapeB: case Sync: case Interaction: case Relation: case KeyTrack:
    case Velocity: case FeedbackFrom: case SustainStage: case EndStage: case Loop: case Chorus: case Vintage: case Phase:
    case Oversample:
        return true;
    default: return false;
    }
}
inline const char* ratioName(int r) {
    static const char* const names[5] = {"1:2", "1:1", "3:2", "2:1", "3:1"};
    return names[r < 0 || r > 4 ? 1 : r];
}
inline const char* shapeName(int s) {
    static const char* const names[kShapes] = {"SINE", "RESONANT", "DOUBLE", "SAW PULSE", "PULSE"};
    return names[s < 0 || s >= kShapes ? 0 : s];
}
inline const char* syncName(int s) {
    static const char* const names[kSyncs] = {"OFF", "A > B", "B > A"};
    return names[s < 0 || s >= kSyncs ? 0 : s];
}
inline const char* interactionName(int i) {
    static const char* const names[kInteractions] = {"INDEPENDENT", "CROSS MOD", "B FOLLOWS A", "RING MOD"};
    return names[i < 0 || i >= kInteractions ? 0 : i];
}
inline const char* relationName(int r) {
    static const char* const names[kRelations] = {"PARALLEL", "OPPOSED", "A ONLY", "B ONLY"};
    return names[r < 0 || r >= kRelations ? 0 : r];
}
inline int oversampleOf(int setting) { return 1 << (setting < 0 ? 0 : (setting > 2 ? 2 : setting)); }
// What the module's own knobs read: DETUNE in cents, TIME and a stage's RATE as multipliers.
inline float detuneCents(float detune) { return detune * 0.2f; }
inline float timeTimes(float time) { return std::pow(4.f, time / 100.f); }  // x0.25..x4
inline float rateTimes(float rate) { return std::pow(8.f, rate / 100.f); }  // x0.125..x8

// ---- macros --------------------------------------------------------------------------------
// The module's three CV jacks (TORSION, FEEDBACK, STAGE RATE: here TIME), then SYMMETRY, SUB, DETUNE, the first stage's
// RATE (how fast the contour opens) and the third stage's level (where it settles as it comes). None is a choice.
enum Macro { MacroDepth, MacroFeedback, MacroTime, MacroSymmetry, MacroSub, MacroDetune, MacroRate1, MacroStage3, kMacros };
static_assert(kMacros == 8, "every synth has eight macros (kSynthMacros)");
inline int macroSetting(int macro) {
    static const int setting[kMacros] = {Depth, Feedback, Time, Symmetry, Sub, Detune, Rate1, Stage3};
    return setting[macro < 0 || macro >= kMacros ? 0 : macro];
}
// The house rule (ACID's, CLAIRAUDIENT's, LEGION's): below the middle slides the setting from the patch's value down
// to its least, above it up to its most; 0.5 is the patch exactly.
inline float macroBent(float patch, float macro, float least, float most) {
    if (macro == 0.5f) return patch;
    return macro < 0.5f ? least + (patch - least) * (macro * 2.f) : patch + (most - patch) * ((macro - 0.5f) * 2.f);
}

// ---- keys ----------------------------------------------------------------------------------
constexpr int kKeys = 8;                // SELF: keys sounding at once (each a module channel)
constexpr double kFadeSeconds = 0.005;  // a stolen key, and every key at allNotesOff
// SELF: the module's volts to Apotheca's 1.0 at LEVEL 0 dB (shapetaker_test testTorsionLevel: eight keys at velocity
// 1, struck together, every preset, under the master's soft ceiling through a track at its usual LEVEL).
constexpr float kOutputGain = 0.025f;
constexpr float kKnobSeconds = 0.010f; // SELF: a knob turned (a setting, a macro) slides in over about this
// SELF: after a key's contour has gone silent, it runs on this long (its silent path: the DC blocker and the chorus's
// delay ringing out, about 18 ms at most) before the slot is let go, to exact zeros.
constexpr double kTailSeconds = 0.05;
// A key's pitch in octaves from C4 (MIDI 60), as the module's V/OCT (COARSE is added in the voice).
inline float octavesOf(double key, float tuneCents) { return static_cast<float>((key - 60.0) / 12.0) + tuneCents / 1200.f; }
// The GATE's volts for a key: 10 V at velocity 1 (the module's VELOCITY reads the gate's tenth), never under 1 V
// (the module's gate threshold).
inline float gateVoltsOf(float velocity) { return velocity * 10.f < 1.f ? 1.f : velocity * 10.f; }

} // namespace torsion
} // namespace apotheca
