#include "synth_spec.hpp"
#include "presets.hpp"

#include "apotheca/envelope.hpp"

#include <cmath>
#include <cstdint>

#include <cstdio>
#include <cstring>

namespace apotheca {

namespace {

std::vector<UserPreset>& userList(TrackKind kind) {
    static std::vector<UserPreset> phazedOnes, jx3pOnes, fm6Ones, physicOnes, acidOnes, cloudOnes, morphOnes, clairaudientOnes, legionOnes, torsionOnes, weaveOnes;
    return kind == TrackKind::Jx3p ? jx3pOnes : kind == TrackKind::Fm6 ? fm6Ones : kind == TrackKind::Physic ? physicOnes : kind == TrackKind::Acid ? acidOnes
         : kind == TrackKind::Cloud ? cloudOnes : kind == TrackKind::Morph ? morphOnes : kind == TrackKind::Clairaudient ? clairaudientOnes
         : kind == TrackKind::Legion ? legionOnes : kind == TrackKind::Torsion ? torsionOnes : kind == TrackKind::Weave ? weaveOnes : phazedOnes;
}

// The preset functions every spec uses: the engine's built-in presets first, then the ones the app's
// preset data adds (presets.hpp), then the player's own.
template <typename Synth, TrackKind kind>
struct Presets {
    static int count() { return builtInPresets(kind) + static_cast<int>(userList(kind).size()); }
    static const char* name(int i) {
        const UserPreset* p = listedPreset(kind, i);
        return p ? p->name.c_str() : Synth::presetName(i);
    }
    static const char* category(int i) {
        const UserPreset* p = listedPreset(kind, i);
        return p ? (p->folder.empty() ? "USER" : p->folder.c_str()) : Synth::presetCategory(i);
    }
    // The values the app holds for preset `i` (an added built-in, the player's own), or nullptr for one of the engine's.
    static const std::vector<int>* own(int i) {
        const UserPreset* p = listedPreset(kind, i);
        return p ? &p->values : nullptr;
    }
};

void plusMinus(float v, char* out, int size) { // a macro as -100..+100
    std::snprintf(out, static_cast<std::size_t>(size), "%+d", static_cast<int>(std::round((v - 0.5f) * 200.f)));
}

// ---- Phazed ------------------------------------------------------------------------

namespace pz {
using namespace phazed;

const char* const kPages[10] = {"MAIN", "SOUND", "LINE 1", "LINE 2", "LINE 1 VOLUME", "LINE 1 WAVE",
                                "LINE 1 PITCH", "LINE 2 VOLUME", "LINE 2 WAVE", "LINE 2 PITCH"};
const char* const kWaveNames[9] = {"NONE", "SAW", "SQUARE", "PULSE", "DOUBLE SINE", "SAW PULSE", "RESO 1", "RESO 2", "RESO 3"};
const char* const kStepNames[kEnvSteps] = {"1", "2", "3", "4", "5", "6", "7", "8"};

void loadPreset(TrackData& t, int index) {
    if (const std::vector<int>* own = Presets<Phazed, TrackKind::Phazed>::own(index)) {
        for (int id = 0; id < kSettings && id < static_cast<int>(own->size()); ++id) {
            const int v = (*own)[id];
            t.patch.value[id] = v < settingMin(id) ? settingMin(id) : (v > settingMax(id) ? settingMax(id) : v);
        }
    } else {
        t.patch = Phazed::presetPatch(index);
    }
}
int* values(TrackData& t) { return t.patch.value; }

void settingText(int id, int value, char* out, int size) {
    const std::size_t n = static_cast<std::size_t>(size);
    if (id == LineSelect) {
        static const char* lines[4] = {"LINE 1", "LINE 2", "1 + 1'", "1 + 2'"};
        std::snprintf(out, n, "%s", lines[value & 3]);
    } else if (id == Octave) {
        std::snprintf(out, n, "%+d", value);
    } else if (id == DetuneSign) {
        std::snprintf(out, n, "%s", value ? "UP" : "DOWN");
    } else if (id == Mod) {
        static const char* mods[3] = {"OFF", "RING", "NOISE"};
        std::snprintf(out, n, "%s", mods[value % 3]);
    } else if (id == VibratoWave) {
        static const char* waves[4] = {"TRIANGLE", "SAW UP", "SAW DOWN", "SQUARE"};
        std::snprintf(out, n, "%s", waves[value & 3]);
    } else if (id == ChorusOn) {
        std::snprintf(out, n, "%s", value ? "ON" : "OFF");
    } else if (id == Level) {
        std::snprintf(out, n, "%+d dB", value);
    } else if (id >= kGlobals && (id - kGlobals) % kLineSettings <= Wave2) {
        const bool second = (id - kGlobals) % kLineSettings == Wave2;
        const bool lineTwo = (id - kGlobals) / kLineSettings == 1;
        if (value == 0 && !second && lineTwo) std::snprintf(out, n, "AS LINE 1");
        else std::snprintf(out, n, "%s", kWaveNames[value < 0 || value > 8 ? 0 : value]);
    } else if (id >= kGlobals && (id - kGlobals) % kLineSettings >= kLineHead &&
               ((id - kGlobals) % kLineSettings - kLineHead) % kEnvSettings >= 2 * kEnvSteps) {
        if (value == 0) std::snprintf(out, n, "NONE");
        else std::snprintf(out, n, "STEP %d", value);
    } else {
        std::snprintf(out, n, "%d", value);
    }
}

void macroText(int macro, float v, char* out, int size) {
    const std::size_t n = static_cast<std::size_t>(size);
    if (macro == Chorus) std::snprintf(out, n, "%s", v < 0.4f ? "OFF" : v > 0.6f ? "ON" : "AS PRESET");
    else if (macro == MacroOctave) std::snprintf(out, n, "%s", v < 0.25f ? "DOWN" : v > 0.75f ? "UP" : "AS PRESET");
    else plusMinus(v, out, size);
}

bool envelopePage(int page) { return page >= 4; }

int itemCount(int page) { return page == 1 ? kGlobals : page <= 3 ? kLineHead : kEnvSettings; }

void item(int page, int index, int& id, const char*& name) {
    if (page == 1) {
        static const char* names[kGlobals] = {"LINES", "OCTAVE", "DETUNE", "DETUNE OCTAVE", "DETUNE NOTE", "DETUNE FINE", "MODULATION",
                                              "VIBRATO WAVE", "VIBRATO DELAY", "VIBRATO RATE", "VIBRATO DEPTH", "CHORUS", "LEVEL"};
        id = index;
        name = names[index];
    } else if (page <= 3) {
        static const char* names[kLineHead] = {"WAVE", "SECOND WAVE", "LEVEL KEY FOLLOW", "WAVE KEY FOLLOW"};
        id = lineSetting(page - 2, index);
        name = names[index];
    } else {
        const int line = (page - 4) / 3, env = (page - 4) % 3;
        if (index < kEnvSteps) { id = envRate(line, env, index); name = kStepNames[index]; }
        else if (index < 2 * kEnvSteps) { id = envLevel(line, env, index - kEnvSteps); name = kStepNames[index - kEnvSteps]; }
        else if (index == 2 * kEnvSteps) { id = envSustain(line, env); name = "HOLD AT"; }
        else { id = envEnd(line, env); name = "LAST STEP"; }
    }
}
} // namespace pz

// ---- JAX-EP (Jx3p in the code) ----------------------------------------------------------
// The plan: docs/plans/jx3p-plan.md, section 4.

namespace jx {
using namespace jx3p;

// Grouped like the PG-200's panel, one page a section. The two depths the DCOs share stand on
// DCO-1's page, as they stand at the left of the PG-200's DCO block.
const char* const kPages[6] = {"MAIN", "DCO-1", "DCO-2", "VCF", "VCA AND ENVELOPE", "LFO AND CHORUS"};
struct Item { int id; const char* name; };
const Item kDco1[] = {{Dco1Range, "RANGE"}, {Dco1Wave, "WAVE"}, {Dco1Lfo, "LFO"}, {Dco1Env, "ENV"},
                      {DcoLfoDepth, "LFO DEPTH"}, {DcoEnvDepth, "ENV DEPTH"}, {DcoEnvPolarity, "ENV POLARITY"}};
const Item kDco2[] = {{Dco2Range, "RANGE"}, {Dco2Wave, "WAVE"}, {Dco2CrossMod, "CROSS MOD"}, {Dco2Tune, "TUNE"},
                      {Dco2Fine, "FINE"}, {Dco2Lfo, "LFO"}, {Dco2Env, "ENV"}};
const Item kVcf[] = {{SourceMix, "MIX"}, {Hpf, "HPF"}, {Cutoff, "CUTOFF"}, {Resonance, "RESONANCE"},
                     {VcfLfo, "LFO MOD"}, {VcfEnv, "ENV MOD"}, {VcfEnvPolarity, "ENV POLARITY"}, {KeyFollow, "KEY FOLLOW"}};
const Item kVca[] = {{VcaMode, "MODE"}, {VcaLevel, "LEVEL"}, {Attack, "ATTACK"}, {Decay, "DECAY"}, {Sustain, "SUSTAIN"}, {Release, "RELEASE"}};
const Item kLfo[] = {{LfoWave, "WAVE"}, {LfoDelay, "DELAY"}, {LfoRate, "RATE"}, {Chorus, "CHORUS"}, {Brilliance, "BRILLIANCE"}, {Velocity, "VELOCITY"}};
struct Page { const Item* items; int count; };
const Page kPageItems[6] = {{nullptr, 0}, {kDco1, 7}, {kDco2, 7}, {kVcf, 8}, {kVca, 6}, {kLfo, 6}};
static_assert(7 + 7 + 8 + 6 + 6 == kSettings, "every setting is on one page");

// A PRESET WRITES IDS 0 TO 31 ONLY (jx3p::kPatchSettings). VELOCITY and BRILLIANCE, ids 32 and 33,
// are the track's own, as BRILLIANCE is a knob on the real one's panel and not in its patch: they
// stay as the track has them, whichever preset is picked, built-in or the player's own.
void loadPreset(TrackData& t, int index) {
    if (const std::vector<int>* own = Presets<Jx3p, TrackKind::Jx3p>::own(index)) {
        for (int id = 0; id < kPatchSettings && id < static_cast<int>(own->size()); ++id) {
            const int v = (*own)[id];
            t.jx3p.value[id] = v < settingMin(id) ? settingMin(id) : (v > settingMax(id) ? settingMax(id) : v);
        }
    } else {
        const Jx3pPatch preset = Jx3p::presetPatch(index);
        for (int id = 0; id < kPatchSettings; ++id) t.jx3p.value[id] = preset.value[id];
    }
}
int* values(TrackData& t) { return t.jx3p.value; }

void settingText(int id, int value, char* out, int size) {
    const std::size_t n = static_cast<std::size_t>(size);
    const auto one = [&](const char* const* names, int count) { std::snprintf(out, n, "%s", names[value < 0 ? 0 : (value >= count ? count - 1 : value)]); };
    static const char* const ranges[3] = {"16'", "8'", "4'"};
    static const char* const waves[4] = {"SAW", "PULSE", "SQUARE", "NOISE"};
    static const char* const cross[3] = {"OFF", "SYNC", "METAL"};
    static const char* const onOff[2] = {"OFF", "ON"};
    static const char* const polarity[2] = {"NORMAL", "INVERTED"};
    static const char* const modes[2] = {"ENV", "GATE"};
    static const char* const lfoWaves[3] = {"SINE", "SQUARE", "RANDOM"};
    switch (id) {
    case Dco1Range: case Dco2Range: one(ranges, 3); break;
    case Dco1Wave: one(waves, 3); break;
    case Dco2Wave: one(waves, 4); break;
    case Dco2CrossMod: one(cross, 3); break;
    case Dco1Lfo: case Dco1Env: case Dco2Lfo: case Dco2Env: case Chorus: case Velocity: one(onOff, 2); break;
    case DcoEnvPolarity: case VcfEnvPolarity: one(polarity, 2); break;
    case VcaMode: one(modes, 2); break;
    case LfoWave: one(lfoWaves, 3); break;
    default: {
        // A knob, as the programmer's dial reads: 0.0 to 10.0. Held to the dial: a value from outside
        // it (a file written by hand) read "0.-5" and "10.5".
        const int dial = value < 0 ? 0 : (value > 100 ? 100 : value);
        std::snprintf(out, n, "%d.%d", dial / 10, dial % 10);
        break;
    }
    }
}

// A macro reads -100 to +100, +0 "as the patch": under the middle it slides its setting from the
// patch's value down to 0, over it up to 10 (the engine's apply), so the number is how far, not a dial.
void macroText(int, float v, char* out, int size) { plusMinus(v, out, size); }
bool envelopePage(int) { return false; }
// The player's own presets (the USER folder) say nothing: they were set by ear, on this synth. A
// built-in added after the booklet's is in a folder of its own: SPEEDS GUESSED, as any built-in's.
const char* folderNote(int index) {
    if (const UserPreset* p = listedPreset(TrackKind::Jx3p, index)) return p->folder.empty() ? nullptr : kJaxepGuessNote;
    return jaxepFolderNote(Jx3p::presetCategory(index));
}
int itemCount(int page) { return page >= 1 && page < 6 ? kPageItems[page].count : 0; }
void item(int page, int index, int& id, const char*& name) {
    const Item& it = kPageItems[page].items[index];
    id = it.id;
    name = it.name;
}
} // namespace jx

// ---- FM-6 ------------------------------------------------------------------------------
// The plan: docs/plans/fm6-plan.md. Every one of the original's 145 voice settings, in its own
// numbering, and which operators are on.

namespace fm {
using namespace fm6;

// One page for the voice as a whole and its LFO, one a operator, and the pitch envelope last (the
// least used). An operator's page is all of its 21 settings and its ON, so one operator is worked
// on without turning a page: its tuning and level on the first two rows, its envelope on the next
// two (the four rates over the four levels they reach), how it follows the keys on the last two.
const char* const kPages[9] = {"MAIN", "VOICE AND LFO", "OPERATOR 1", "OPERATOR 2", "OPERATOR 3",
                               "OPERATOR 4", "OPERATOR 5", "OPERATOR 6", "PITCH ENVELOPE"};
constexpr int kFirstOpPage = 2, kPitchPage = 8;
struct Item { int id; const char* name; };
const Item kVoice[] = {{Algorithm, "ALGORITHM"}, {Feedback, "FEEDBACK"}, {Transpose, "TRANSPOSE"}, {KeySync, "KEY SYNC"},
                       {LfoWave, "LFO WAVE"}, {LfoSpeed, "LFO SPEED"}, {LfoDelay, "LFO DELAY"}, {LfoSync, "LFO SYNC"},
                       {LfoPmd, "PITCH DEPTH"}, {LfoAmd, "LEVEL DEPTH"}, {Pms, "PITCH SENS"}};
constexpr int kVoiceItems = static_cast<int>(sizeof kVoice / sizeof kVoice[0]);
const Item kPitch[] = {{PitchR1, "RATE 1"}, {PitchR2, "RATE 2"}, {PitchR3, "RATE 3"}, {PitchR4, "RATE 4"},
                       {PitchL1, "LEVEL 1"}, {PitchL2, "LEVEL 2"}, {PitchL3, "LEVEL 3"}, {PitchL4, "LEVEL 4"}};
constexpr int kPitchItems = 8;
// An operator's page, by its own setting (kOpOn: its ON, a bit of OPERATORS ON: opOnId below).
constexpr int kOpOn = -1;
const Item kOp[] = {{kOpOn, "ON"}, {OpLevel, "OUTPUT LEVEL"}, {OpCoarse, "COARSE"}, {OpFine, "FINE"},
                    {OpMode, "MODE"}, {OpDetune, "DETUNE"}, {OpVelocity, "VELOCITY"}, {OpAms, "LEVEL SENS"},
                    {OpR1, "RATE 1"}, {OpR2, "RATE 2"}, {OpR3, "RATE 3"}, {OpR4, "RATE 4"},
                    {OpL1, "LEVEL 1"}, {OpL2, "LEVEL 2"}, {OpL3, "LEVEL 3"}, {OpL4, "LEVEL 4"},
                    {OpRateScaling, "RATE SCALING"}, {OpBreakPoint, "BREAK POINT"}, {OpLeftDepth, "LEFT DEPTH"}, {OpRightDepth, "RIGHT DEPTH"},
                    {OpLeftCurve, "LEFT CURVE"}, {OpRightCurve, "RIGHT CURVE"}};
constexpr int kOpItems = static_cast<int>(sizeof kOp / sizeof kOp[0]);
static_assert(kOpItems == kOpSettings + 1, "every setting of an operator, and its ON");
static_assert(kVoiceItems + kPitchItems + 6 * kOpSettings + 1 == kSettings, "every setting is on one page (OPERATORS ON as six ONs)");

// OPERATOR n ON: shown on its page as a setting of its own, past the synth's (kSettings + n - 1).
// The engine has one, OPERATORS ON, a bit an operator (bit 6 - n).
constexpr int opOnId(int op) { return kSettings + op - 1; }
constexpr int kShownSettings = kSettings + 6;
bool bitOf(int id, int& whole, int& bit) {
    if (id < kSettings || id >= kShownSettings) return false;
    whole = OpsOn;
    bit = 6 - (id - kSettings + 1);
    return true;
}
int shownMin(int id) { return id >= kSettings ? 0 : settingMin(id); }
int shownMax(int id) { return id >= kSettings ? (id < kShownSettings ? 1 : 0) : settingMax(id); }

void loadPreset(TrackData& t, int index) {
    if (const std::vector<int>* own = Presets<Fm6, TrackKind::Fm6>::own(index)) {
        for (int id = 0; id < kPatchSettings && id < static_cast<int>(own->size()); ++id) {
            const int v = (*own)[id];
            t.fm6.value[id] = v < settingMin(id) ? settingMin(id) : (v > settingMax(id) ? settingMax(id) : v);
        }
    } else {
        t.fm6 = Fm6::presetPatch(index);
    }
}
int* values(TrackData& t) { return t.fm6.value; }

// Which operator's setting `id` is, and which of its 21; false for the voice's own.
bool opOf(int id, int& op, int& s) {
    if (id < 0 || id >= 6 * kOpSettings) return false;
    op = 6 - id / kOpSettings;
    s = id % kOpSettings;
    return true;
}

// A ratio: COARSE 0 is a half, then 1 to 31. With FINE: up to nearly twice that.
void ratioText(int coarse, int fine, char* out, std::size_t n) {
    const double ratio = (coarse == 0 ? 0.5 : static_cast<double>(coarse)) * (1.0 + fine / 100.0);
    std::snprintf(out, n, "%.2f", ratio);
}
// A fixed pitch: 1, 10, 100 or 1000 Hz by COARSE (its last two bits), times up to nearly ten by FINE.
void fixedText(int coarse, int fine, char* out, std::size_t n) {
    const double hz = std::pow(10.0, ((coarse & 3) * 100 + fine) / 100.0);
    if (hz < 9.995) std::snprintf(out, n, "%.2f HZ", hz);
    else if (hz < 99.95) std::snprintf(out, n, "%.1f HZ", hz);
    else std::snprintf(out, n, "%.0f HZ", hz);
}

void settingText(int id, int value, char* out, int size) {
    const std::size_t n = static_cast<std::size_t>(size);
    const auto one = [&](const char* const* names, int count) { std::snprintf(out, n, "%s", names[value < 0 ? 0 : (value >= count ? count - 1 : value)]); };
    static const char* const onOff[2] = {"OFF", "ON"};
    static const char* const modes[2] = {"RATIO", "FIXED"};
    static const char* const curves[4] = {"-LIN", "-EXP", "+EXP", "+LIN"};
    static const char* const waves[6] = {"TRIANGLE", "SAW DOWN", "SAW UP", "SQUARE", "SINE", "RANDOM"};
    static const char* const notes[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    if (id >= kSettings) return one(onOff, 2); // an operator's ON
    int op = 0, s = 0;
    if (opOf(id, op, s)) {
        switch (s) {
        case OpMode: return one(modes, 2);
        case OpLeftCurve: case OpRightCurve: return one(curves, 4);
        case OpCoarse: return ratioText(value, 0, out, n); // (alone it reads as a ratio: the device reads it with MODE)
        case OpDetune: std::snprintf(out, n, "%+d", value - 7); return;
        case OpBreakPoint: {
            // 0 is A-1 and 99 C8: 39 is C3, as the original names its keys.
            const int key = (value < 0 ? 0 : value > 99 ? 99 : value) + 9;
            std::snprintf(out, n, "%s%d", notes[key % 12], key / 12 - 1);
            return;
        }
        default: std::snprintf(out, n, "%d", value); return;
        }
    }
    switch (id) {
    case Algorithm: std::snprintf(out, n, "%d", value + 1); return;
    case KeySync: case LfoSync: return one(onOff, 2);
    case LfoWave: return one(waves, 6);
    case Transpose: std::snprintf(out, n, "%+d", value - 24); return; // in semitones, 0 as the key is played
    default: std::snprintf(out, n, "%d", value); return;
    }
}

// COARSE and FINE read with the rest of their operator: a ratio of the key ("1.41"), or under MODE
// FIXED a pitch ("141 HZ"). COARSE says its own part, FINE where the two land together.
void readingIn(const int* values, int id, int value, char* out, int size) {
    const std::size_t n = static_cast<std::size_t>(size);
    int op = 0, s = 0;
    if (!opOf(id, op, s) || (s != OpCoarse && s != OpFine)) return settingText(id, value, out, size);
    const int coarse = s == OpCoarse ? value : values[opSetting(op, OpCoarse)];
    const int fine = s == OpFine ? value : 0;
    if (values[opSetting(op, OpMode)] != 0) fixedText(coarse, fine, out, n);
    else ratioText(coarse, fine, out, n);
}

void macroText(int, float v, char* out, int size) { plusMinus(v, out, size); }
bool envelopePage(int) { return false; }
int itemCount(int page) {
    if (page == 1) return kVoiceItems;
    if (page >= kFirstOpPage && page < kFirstOpPage + 6) return kOpItems;
    if (page == kPitchPage) return kPitchItems;
    return 0;
}
void item(int page, int index, int& id, const char*& name) {
    if (page == 1) { id = kVoice[index].id; name = kVoice[index].name; return; }
    if (page == kPitchPage) { id = kPitch[index].id; name = kPitch[index].name; return; }
    const int op = page - kFirstOpPage + 1;
    const Item& it = kOp[index];
    id = it.id == kOpOn ? opOnId(op) : opSetting(op, it.id);
    name = it.name;
}
} // namespace fm

// ---- PHYSIC ----------------------------------------------------------------------------
// The plan: docs/plans/physic-plan.md, sections 3 and 7. Twenty-three settings on five pages (BODY,
// batch 10's), every one read in its own unit where it has one (seconds, cents, dB, hertz, where along
// it is struck).

namespace ps {
using namespace physic;

const char* const kPages[6] = {"MAIN", "SOUND", "RING", "PLAY", "DICE", "BODY"};
struct Item { int id; const char* name; };
const Item kSound[] = {{Model, "MODEL"}, {Strike, "STRIKE"}, {Hardness, "HARDNESS"}, {Position, "POSITION"}};
const Item kRing[] = {{Decay, "DECAY"}, {Material, "MATERIAL"}, {Stretch, "STRETCH"}, {Release, "RELEASE"}};
const Item kPlay[] = {{Velocity, "VELOCITY"}, {Octave, "OCTAVE"}, {Fine, "FINE"}, {Width, "WIDTH"}, {Level, "LEVEL"}};
const Item kDice[] = {{Dice, "DICE"}, {DicePosition, "DICE POSITION"}, {DiceHardness, "DICE HARDNESS"}, {DiceTune, "DICE TUNE"}, {DiceDecay, "DICE DECAY"}};
const Item kBody[] = {{Pair, "PAIR"}, {Motor, "MOTOR"}, {Body, "BODY"}, {BodyMix, "BODY MIX"}, {Buzz, "BUZZ"}};
struct Page { const Item* items; int count; };
const Page kPageItems[6] = {{nullptr, 0}, {kSound, 4}, {kRing, 4}, {kPlay, 5}, {kDice, 5}, {kBody, 5}};
static_assert(4 + 4 + 5 + 5 + 5 == kSettings, "every setting is on one page");

// A player's own preset is written over the FIRST preset's sound, not over what the track had: a
// preset saved before a setting was appended (the plan's batch 10: PAIR, MOTOR, BODY) then plays
// the new setting as the factory has it, not as the last preset left it.
void loadPreset(TrackData& t, int index) {
    if (const std::vector<int>* own = Presets<Physic, TrackKind::Physic>::own(index)) {
        t.physic = Physic::presetPatch(0);
        for (int id = 0; id < kSettings && id < static_cast<int>(own->size()); ++id) {
            const int v = (*own)[id];
            t.physic.value[id] = v < settingMin(id) ? settingMin(id) : (v > settingMax(id) ? settingMax(id) : v);
        }
    } else {
        t.physic = Physic::presetPatch(index);
    }
}
int* values(TrackData& t) { return t.physic.value; }

// A time: "50 MS", "1.2 S", "30 S".
void secondsText(double s, char* out, std::size_t n) {
    if (s < 0.9995) std::snprintf(out, n, "%.0f MS", s * 1000.0);
    else if (s < 9.95) std::snprintf(out, n, "%.1f S", s);
    else std::snprintf(out, n, "%.0f S", s);
}
// Where along it is struck: "1/7" where that is the nearest setting to a seventh, else a share ("23.5%").
void positionText(int value, char* out, std::size_t n) {
    const double along = positionAlong(value), step = 0.49 / 100.0;
    for (int part = 2; part <= 9; ++part)
        if (std::fabs(along - 1.0 / part) <= step * 0.5) return static_cast<void>(std::snprintf(out, n, "1/%d", part));
    std::snprintf(out, n, "%.1f%%", along * 100.0);
}
// STRING's stiffness, B (F64): "B 0.0004"; under a ten-thousandth, as a power of ten.
void stiffnessText(int value, char* out, std::size_t n) {
    const double b = stiffnessOf(value);
    if (b <= 0.0) std::snprintf(out, n, "B 0");
    else if (b < 1e-4) std::snprintf(out, n, "B %.1E", b);
    else std::snprintf(out, n, "B %.4f", b);
}

void settingText(int id, int value, char* out, int size) {
    const std::size_t n = static_cast<std::size_t>(size);
    switch (id) {
    case Model: std::snprintf(out, n, "%s", modelName(value)); return;
    case Strike: std::snprintf(out, n, "%s", strikeName(value)); return;
    case Body: std::snprintf(out, n, "%s", bodyName(value)); return;
    case Pair: // the two of a pair this far apart
        if (value <= 0) std::snprintf(out, n, "OFF");
        else std::snprintf(out, n, "%d CENTS", value);
        return;
    case Motor: { // the tremolo's speed
        const double hz = motorHz(value);
        if (hz <= 0.0) std::snprintf(out, n, "OFF");
        else std::snprintf(out, n, hz < 0.995 ? "%.2f HZ" : "%.1f HZ", hz);
        return;
    }
    case Buzz: // how far under its loudest the note still rattles
        if (value <= 0) std::snprintf(out, n, "OFF");
        else std::snprintf(out, n, "%.0f DB", buzzDb(value));
        return;
    case Position: return positionText(value, out, n);
    case Decay: return secondsText(decaySeconds(value), out, n);
    case Material:
        if (value <= 0) std::snprintf(out, n, "WOOD");
        else if (value >= 100) std::snprintf(out, n, "METAL");
        else std::snprintf(out, n, "%d", value);
        return;
    case Stretch: // (alone, as on a modal model; on STRING the device reads B: readingIn)
        if (value == 50) std::snprintf(out, n, "AS MADE");
        else std::snprintf(out, n, "%+d", value - 50);
        return;
    case Release:
        if (releaseRings(value)) std::snprintf(out, n, "RING");
        else secondsText(releaseSeconds(value), out, n);
        return;
    case Octave: std::snprintf(out, n, "%+d", value); return;
    case Fine: std::snprintf(out, n, "%+d CENTS", value); return;
    case Level: std::snprintf(out, n, "%+d DB", value); return;
    case DiceTune: // its most: kDiceTuneCents either way, at DICE 100
        if (value <= 0) std::snprintf(out, n, "OFF");
        else std::snprintf(out, n, "%.1f CENTS", kDiceTuneCents * value / 100.0);
        return;
    case Velocity: case Dice: case DicePosition: case DiceHardness: case DiceDecay: case BodyMix:
        if (value <= 0) std::snprintf(out, n, "OFF");
        else std::snprintf(out, n, "%d%%", value);
        return;
    default: std::snprintf(out, n, "%d%%", value); return; // HARDNESS, WIDTH
    }
}

// What a setting does with the rest of the sound: HARDNESS under MALLET is the mallet's contact
// ("2.1 MS", at full velocity: a softer note's is longer, by Hertz's law) and under NOISE the burst's
// length ("2.0 S" to "2 MS"), and STRETCH on STRING is the string's stiffness ("B 0.0004").
void readingIn(const int* values, int id, int value, char* out, int size) {
    const std::size_t n = static_cast<std::size_t>(size);
    if (id == Hardness && values[Strike] == kNoise) return secondsText(noiseSeconds(value), out, n);
    if (id == Hardness && values[Strike] == kMallet) {
        const double ms = contactSeconds(value, 1.0, 1.0) * 1000.0;
        std::snprintf(out, n, ms < 0.995 ? "%.2f MS" : "%.1f MS", ms);
        return;
    }
    if (id == Stretch && values[Model] == kString) return stiffnessText(value, out, n);
    settingText(id, value, out, size);
}

// OCTAVE's macro is a threshold (down under a quarter, up over three), as Phazed's.
void macroText(int macro, float v, char* out, int size) {
    if (macro == MacroOctave) std::snprintf(out, static_cast<std::size_t>(size), "%s", v < 0.25f ? "DOWN" : v > 0.75f ? "UP" : "AS PRESET");
    else plusMinus(v, out, size);
}
bool envelopePage(int) { return false; }
int itemCount(int page) { return page >= 1 && page < 6 ? kPageItems[page].count : 0; }
void item(int page, int index, int& id, const char*& name) {
    const Item& it = kPageItems[page].items[index];
    id = it.id;
    name = it.name;
}

// Y on MAIN (the plan's call 10): a new strike and ring for the same MODEL. STRIKE, HARDNESS,
// POSITION, DECAY, MATERIAL and STRETCH are rolled, each from the seed and its own place (a hash,
// never a generator walked), and of batch 10's PAIR, MOTOR, BODY MIX and BUZZ; MODEL, BODY, RELEASE,
// the levels and the dice are left as they are. Each roll keeps inside what sounds as the model: a
// modal model is struck by a mallet three times in four, a string plucked, and either is breathed on
// (NOISE) one time in eight; a string is never made more than a little stiff, nor rings past 15 s.
// PAIR is off half the time (else 2 to 12 cents), MOTOR three times in four (else 10 to 90), BUZZ four
// in five (else 5 to 45): a sound with all of them on every time is no longer the model's own.
double unit(unsigned seed, int which) { // 0 up to 1
    return chordHash(chordHash(seed * 0x9E3779B1u + 0x2545F491u) ^ static_cast<std::uint32_t>(which + 1) * 0x85EBCA6Bu) / 4294967296.0;
}
int between(unsigned seed, int which, int lo, int hi) { return lo + static_cast<int>(unit(seed, which) * (hi - lo + 1)); }
void roll(TrackData& t, unsigned seed) {
    int* v = t.physic.value;
    const bool string = v[Model] == kString;
    v[Strike] = (unit(seed, 0) < 0.75) == string ? 0 : 1; // PLUCK on a string, MALLET on the rest, mostly
    v[Hardness] = between(seed, 1, 10, 95);
    v[Position] = between(seed, 2, 5, 95);
    v[Decay] = string ? between(seed, 3, 30, 85) : between(seed, 3, 20, 92);
    v[Material] = between(seed, 4, 0, 100);
    v[Stretch] = string ? between(seed, 5, 0, 50) : between(seed, 5, 30, 70);
    if (unit(seed, 6) < 0.125) v[Strike] = kNoise;
    v[Pair] = unit(seed, 7) < 0.5 ? 0 : between(seed, 8, 2, 12);
    v[Motor] = unit(seed, 9) < 0.75 ? 0 : between(seed, 10, 10, 90);
    v[Buzz] = unit(seed, 11) < 0.8 ? 0 : between(seed, 12, 5, 45);
    v[BodyMix] = between(seed, 13, 20, 90);
}
} // namespace ps

// ---- ACID ------------------------------------------------------------------------------
// The plan: docs/plans/acid-plan.md, sections 1 and 3. Fourteen settings on two pages, SOUND (three
// rows of two) and FILTER (four rows of two), each read in its unit where it has one.

namespace ac {
using namespace acid;

const char* const kPages[3] = {"MAIN", "SOUND", "FILTER"};
struct Item { int id; const char* name; };
const Item kSound[] = {{Wave, "WAVE"}, {Octave, "OCTAVE"}, {Tune, "TUNE"}, {Level, "LEVEL"}, {Velocity, "VELOCITY"}, {acid::Slide, "SLIDE"}};
const Item kFilter[] = {{Cutoff, "CUTOFF"}, {Resonance, "RESONANCE"}, {EnvMod, "ENV MOD"}, {Decay, "DECAY"},
                        {Accent, "ACCENT"}, {Sweep, "SWEEP"}, {Drive, "DRIVE"}, {AmpDecay, "AMP DECAY"}};
struct Page { const Item* items; int count; };
const Page kPageItems[3] = {{nullptr, 0}, {kSound, 6}, {kFilter, 8}};
static_assert(6 + 8 == kSettings, "every setting is on one page");

// A player's own preset is written over the FIRST preset's sound (as PHYSIC's): a setting appended
// after it was saved plays as the factory has it.
void loadPreset(TrackData& t, int index) {
    if (const std::vector<int>* own = Presets<Acid, TrackKind::Acid>::own(index)) {
        t.acid = Acid::presetPatch(0);
        for (int id = 0; id < kSettings && id < static_cast<int>(own->size()); ++id) t.acid.value[id] = settingHeld(id, (*own)[id]);
    } else {
        t.acid = Acid::presetPatch(index);
    }
}
int* values(TrackData& t) { return t.acid.value; }

// A time: "200 MS", "1.2 S".
void secondsText(double s, char* out, std::size_t n) {
    if (s < 0.9995) std::snprintf(out, n, "%.0f MS", s * 1000.0);
    else std::snprintf(out, n, "%.1f S", s);
}
void settingText(int id, int value, char* out, int size) {
    const std::size_t n = static_cast<std::size_t>(size);
    switch (id) {
    case Wave: std::snprintf(out, n, "%s", waveName(value)); return;
    case acid::Slide: // NOTE: the glide's own length, as the roll draws it
        if (value == kSlideFixed) std::snprintf(out, n, "%.0f MS", kSlideFixedSeconds * 1000.0);
        else std::snprintf(out, n, "NOTE");
        return;
    case Velocity: std::snprintf(out, n, "%s", value ? "ON" : "OFF"); return;
    case Octave: std::snprintf(out, n, "%+d", value); return;
    case Tune: std::snprintf(out, n, "%+d CENTS", value); return;
    case Level: std::snprintf(out, n, "%+d DB", value); return;
    case Cutoff: std::snprintf(out, n, "%.0f HZ", cutoffHz(value)); return;
    case Decay: return secondsText(decaySeconds(value), out, n);
    case AmpDecay: return secondsText(ampDecaySeconds(value), out, n);
    case Accent: case Drive:
        if (value <= 0) std::snprintf(out, n, "OFF");
        else std::snprintf(out, n, "%d%%", value);
        return;
    default: std::snprintf(out, n, "%d%%", value); return; // RESONANCE, ENV MOD, SWEEP
    }
}
// No macro is a choice: each reads -100 to +100 about the patch.
void macroText(int, float v, char* out, int size) { plusMinus(v, out, size); }
bool envelopePage(int) { return false; }
int itemCount(int page) { return page >= 1 && page < 3 ? kPageItems[page].count : 0; }
void item(int page, int index, int& id, const char*& name) {
    const Item& it = kPageItems[page].items[index];
    id = it.id;
    name = it.name;
}
} // namespace ac


// ---- CLOUD -----------------------------------------------------------------------------
// The plan: docs/plans/granular-plan.md, sections 1 and 4. Seventeen settings on three pages, SOURCE
// (the screen puts RECORDING first: SynthSpec::recording), GRAINS and PLAY, each read in its unit.

namespace cl {
using namespace cloud;

const char* const kPages[4] = {"MAIN", "SOURCE", "GRAINS", "PLAY"};
struct Item { int id; const char* name; };
const Item kSource[] = {{Position, "POSITION"}, {Spray, "SPRAY"}, {Scan, "SCAN"}, {Root, "PITCH"}, {Tune, "TUNE"}};
const Item kGrains[] = {{Size, "SIZE"}, {Density, "DENSITY"}, {Scatter, "SCATTER"}, {Shape, "SHAPE"}, {Reverse, "REVERSE"}, {Stereo, "STEREO"}};
const Item kPlay[] = {{PitchSpray, "PITCH SPRAY"}, {PitchSteps, "PITCH STEPS"}, {Attack, "ATTACK"}, {Release, "RELEASE"}, {Level, "LEVEL"}, {Velocity, "VELOCITY"}};
struct Page { const Item* items; int count; };
const Page kPageItems[4] = {{nullptr, 0}, {kSource, 5}, {kGrains, 6}, {kPlay, 6}};
static_assert(5 + 6 + 6 == kSettings, "every setting is on one page");

// A player's own preset is written over the FIRST preset's sound (as PHYSIC's and ACID's).
void loadPreset(TrackData& t, int index) {
    if (const std::vector<int>* own = Presets<Cloud, TrackKind::Cloud>::own(index)) {
        t.cloud = Cloud::presetPatch(0);
        for (int id = 0; id < kSettings && id < static_cast<int>(own->size()); ++id) t.cloud.value[id] = settingHeld(id, (*own)[id]);
    } else {
        t.cloud = Cloud::presetPatch(index);
    }
}
int* values(TrackData& t) { return t.cloud.value; }

void secondsText(double s, char* out, std::size_t n) { // "2.4 MS", "120 MS", "1.0 S": each click its own reading
    if (s < 0.09995) std::snprintf(out, n, "%.1f MS", s * 1000.0);
    else if (s < 0.9995) std::snprintf(out, n, "%.0f MS", s * 1000.0);
    else std::snprintf(out, n, "%.1f S", s);
}
void settingText(int id, int value, char* out, int size) {
    const std::size_t n = static_cast<std::size_t>(size);
    switch (id) {
    case Spray: { // a share of the recording either way (its length is the track's, not the setting's)
        const double p = 100.0 * sprayShare(value);
        // (As many figures as it takes for every click of the D-pad to read another way: the dial is
        // squared, and +-0.0% at SPRAY 1 to 3 read as off while it was not.)
        if (value <= 0) std::snprintf(out, n, "OFF");
        else std::snprintf(out, n, p < 0.0995 ? "+-%.3f%%" : (p < 9.995 ? "+-%.2f%%" : "+-%.1f%%"), p);
        return;
    }
    case Size: { // (each click its own reading, as SPRAY's)
        const double s = sizeSeconds(value);
        if (s < 0.09995) std::snprintf(out, n, "%.1f MS", s * 1000.0);
        else if (s < 0.9995) std::snprintf(out, n, "%.0f MS", s * 1000.0);
        else std::snprintf(out, n, "%.2f S", s);
        return;
    }
    case Density: {
        const double hz = densityHz(value);
        std::snprintf(out, n, hz < 9.995 ? "%.2f HZ" : (hz < 99.95 ? "%.1f HZ" : "%.0f HZ"), hz);
        return;
    }
    case Shape:
        if (value == 0) std::snprintf(out, n, "PLUCK");
        else if (value == 50) std::snprintf(out, n, "SMOOTH");
        else if (value == 100) std::snprintf(out, n, "SWELL");
        else std::snprintf(out, n, "PEAK %d%%", value);
        return;
    case PitchSpray:
        if (value <= 0) std::snprintf(out, n, "OFF");
        else std::snprintf(out, n, pitchSprayCents(value) < 9.95 ? "+-%.1f CENTS" : "+-%.0f CENTS", pitchSprayCents(value));
        return;
    case PitchSteps: std::snprintf(out, n, "%s", stepsName(value)); return;
    case Reverse: case Velocity:
        if (value <= 0) std::snprintf(out, n, "OFF");
        else std::snprintf(out, n, "%d%%", value);
        return;
    case Scan:
        if (value == 50) std::snprintf(out, n, "FREEZE");
        else std::snprintf(out, n, "%+.2fX", scanTimes(value));
        return;
    case Root: if (value == 60) std::snprintf(out, n, "0"); else std::snprintf(out, n, "%+d", value - 60); return; // PITCH: semitones, up higher
    case Tune: std::snprintf(out, n, "%+d CENTS", value); return;
    case Attack: return secondsText(envelope::attackSeconds(static_cast<float>(value)), out, n);
    case Release: return secondsText(envelope::fallSeconds(static_cast<float>(value)), out, n);
    case Level:
        if (value <= 0) std::snprintf(out, n, "OFF");
        else std::snprintf(out, n, levelDb(value) > -0.995 ? "%.2f DB" : "%.1f DB", levelDb(value));
        return;
    default: std::snprintf(out, n, "%d%%", value); return; // POSITION, SCATTER, STEREO
    }
}
// No macro is a choice: each reads -100 to +100 about the patch.
void macroText(int, float v, char* out, int size) { plusMinus(v, out, size); }
bool envelopePage(int) { return false; }
int itemCount(int page) { return page >= 1 && page < 4 ? kPageItems[page].count : 0; }
void item(int page, int index, int& id, const char*& name) {
    const Item& it = kPageItems[page].items[index];
    id = it.id;
    name = it.name;
}

// ROLL (Y on MAIN, the plan's call 11): a new cloud from the dice, by a hash of the seed and each
// one's place (PHYSIC's rule). SPRAY, SIZE, DENSITY, SCATTER, SHAPE, PITCH SPRAY (off more often
// than not), PITCH STEPS (FREE mostly), REVERSE (off more often than not) and STEREO are rolled; the
// recording, POSITION, SCAN, ROOT, TUNE, the envelope and the levels stay.
void roll(TrackData& t, unsigned seed) {
    int* v = t.cloud.value;
    v[Spray] = ps::between(seed, 0, 0, 60);
    v[Size] = ps::between(seed, 1, 25, 90);
    v[Density] = ps::between(seed, 2, 20, 85);
    v[Scatter] = ps::between(seed, 3, 0, 100);
    v[Shape] = ps::between(seed, 4, 0, 100);
    v[PitchSpray] = ps::unit(seed, 5) < 0.6 ? 0 : ps::between(seed, 6, 5, 60);
    v[PitchSteps] = ps::unit(seed, 7) < 0.7 ? kStepsFree : (ps::unit(seed, 8) < 0.5 ? kStepsOctaves : kStepsFifths);
    v[Reverse] = ps::unit(seed, 9) < 0.6 ? 0 : ps::between(seed, 10, 10, 60);
    v[Stereo] = ps::between(seed, 11, 10, 90);
}
} // namespace cl

// ---- MORPH -----------------------------------------------------------------------------
// The plan: docs/plans/wavetable-plan.md, sections 1 and 5. Thirty-one settings on six pages, OSC,
// VOICE, FILTER, AMP, ENV and SOURCE, each read in its unit. MAIN shows the wave POSITION reads
// (SynthSpec::table). SOURCE (batch 6) is the track's recording, OWN's table made from it: its
// RECORDING stop (the screen's, as CLOUD's: SynthSpec::recordingPage), then START and END.

namespace mo {
using namespace morph;

const char* const kPages[7] = {"MAIN", "OSC", "VOICE", "FILTER", "AMP", "ENV", "SOURCE"};
constexpr int kSourcePage = 6;
struct Item { int id; const char* name; };
const Item kOsc[] = {{TableA, "TABLE A"}, {PositionA, "POSITION A"}, {TableB, "TABLE B"}, {PositionB, "POSITION B"},
                     {Mix, "MIX"}, {BSemi, "B SEMI"}, {BFine, "B FINE"}, {Sub, "SUB"}};
const Item kVoice[] = {{Octave, "OCTAVE"}, {Tune, "TUNE"}, {Unison, "UNISON"}, {Detune, "DETUNE"}, {Width, "WIDTH"}, {Velocity, "VELOCITY"}, {Level, "LEVEL"}};
const Item kFilter[] = {{morph::Filter, "FILTER"}, {Cutoff, "CUTOFF"}, {Resonance, "RESONANCE"}, {KeyTrack, "KEY TRACK"}};
const Item kAmp[] = {{Attack, "ATTACK"}, {Decay, "DECAY"}, {Sustain, "SUSTAIN"}, {Release, "RELEASE"}};
const Item kEnv[] = {{EnvAttack, "ATTACK"}, {EnvDecay, "DECAY"}, {EnvSustain, "SUSTAIN"}, {EnvRelease, "RELEASE"}, {EnvPosition, "> POSITION"}, {EnvCutoff, "> CUTOFF"}};
const Item kSource[] = {{Start, "START"}, {End, "END"}};
struct Page { const Item* items; int count; };
const Page kPageItems[7] = {{nullptr, 0}, {kOsc, 8}, {kVoice, 7}, {kFilter, 4}, {kAmp, 4}, {kEnv, 6}, {kSource, 2}};
static_assert(8 + 7 + 4 + 4 + 6 + 2 == kSettings, "every setting is on one page");

// A player's own preset is written over the FIRST preset's sound (as PHYSIC's, ACID's, CLOUD's).
void loadPreset(TrackData& t, int index) {
    if (const std::vector<int>* own = Presets<Morph, TrackKind::Morph>::own(index)) {
        t.morph = Morph::presetPatch(0);
        for (int id = 0; id < kSettings && id < static_cast<int>(own->size()); ++id) t.morph.value[id] = settingHeld(id, (*own)[id]);
    } else {
        t.morph = Morph::presetPatch(index);
    }
}
int* values(TrackData& t) { return t.morph.value; }

void secondsText(double s, char* out, std::size_t n) { // "2.1 MS", "120 MS", "1.0 S": each click its own reading
    if (s < 0.09995) std::snprintf(out, n, "%.1f MS", s * 1000.0);
    else if (s < 0.9995) std::snprintf(out, n, "%.0f MS", s * 1000.0);
    else std::snprintf(out, n, "%.1f S", s);
}
void settingText(int id, int value, char* out, int size) {
    const std::size_t n = static_cast<std::size_t>(size);
    switch (id) {
    case TableA: std::snprintf(out, n, "%s", tableName(value)); return;
    case TableB: std::snprintf(out, n, "%s", tableBName(value)); return;
    case PositionA: case PositionB: std::snprintf(out, n, "FRAME %.1f", positionFrame(value, kTableFrames)); return;
    case Mix:
        if (value <= 0) std::snprintf(out, n, "A ONLY");
        else if (value >= 100) std::snprintf(out, n, "B ONLY");
        else std::snprintf(out, n, "A %d / B %d", 100 - value, value);
        return;
    case BSemi: std::snprintf(out, n, "%+d ST", value); return;
    case BFine: case Tune: std::snprintf(out, n, "%+d CENTS", value); return;
    case Sub:
        if (value <= 0) std::snprintf(out, n, "OFF");
        else std::snprintf(out, n, subDb(value) > -9.995 ? "%.2f DB" : "%.1f DB", subDb(value));
        return;
    case Octave: std::snprintf(out, n, "%+d", value); return;
    case Unison: std::snprintf(out, n, "%d", value); return;
    case Detune: { // squared: as many figures as it takes for every click to read another way
        const double c = detuneCents(value);
        if (value <= 0) std::snprintf(out, n, "OFF");
        else std::snprintf(out, n, c < 0.0995 ? "+-%.3f CENTS" : (c < 9.995 ? "+-%.2f CENTS" : "+-%.1f CENTS"), c);
        return;
    }
    case morph::Filter: std::snprintf(out, n, "%s", filterName(value)); return;
    case Cutoff: {
        const double hz = cutoffHz(value);
        if (hz < 9999.5) std::snprintf(out, n, "%.0f HZ", hz);
        else std::snprintf(out, n, "%.1f KHZ", hz / 1000.0);
        return;
    }
    case Attack: case EnvAttack: return secondsText(envelope::attackSeconds(static_cast<float>(value)), out, n);
    case Decay: case Release: case EnvDecay: case EnvRelease: return secondsText(envelope::fallSeconds(static_cast<float>(value)), out, n);
    case EnvPosition:
        if (value == 0) std::snprintf(out, n, "OFF");
        else std::snprintf(out, n, "%+.1f FRAMES", envPositionFrames(value, kTableFrames));
        return;
    case EnvCutoff:
        if (value == 0) std::snprintf(out, n, "OFF");
        else std::snprintf(out, n, "%+.2f OCT", envCutoffOctaves(value));
        return;
    case Velocity:
        if (value <= 0) std::snprintf(out, n, "OFF");
        else std::snprintf(out, n, "%d%%", value);
        return;
    case Level: std::snprintf(out, n, "%+d DB", value); return;
    case Start: case End: std::snprintf(out, n, "%.1f%%", value / 10.0); return; // of the recording
    default: std::snprintf(out, n, "%d%%", value); return; // WIDTH, RESONANCE, KEY TRACK, the SUSTAINs
    }
}
// UNISON reads with the keys the pool leaves at it (B on takes twice the streams): "2, 6 KEYS". POSITION
// and ENV > POSITION read in the frames of the table they move (OWN's 64).
void readingIn(const int* values, int id, int value, char* out, int size) {
    const std::size_t n = static_cast<std::size_t>(size);
    const int framesA = values[TableA] == kOwnTable ? kOwnFrames : kTableFrames, framesB = tableOfB(values[TableB]) == kOwnTable ? kOwnFrames : kTableFrames;
    if (id == PositionA || id == PositionB) {
        std::snprintf(out, n, "FRAME %.1f", positionFrame(value, id == PositionA ? framesA : framesB));
        return;
    }
    if (id == EnvPosition && value != 0) {
        std::snprintf(out, n, "%+.1f FRAMES", envPositionFrames(value, framesA));
        return;
    }
    if (id == Unison) {
        const int keys = keysFor(value, tableOfB(values[TableB]) >= 0);
        std::snprintf(out, static_cast<std::size_t>(size), "%d, %d KEY%s", value, keys, keys == 1 ? "" : "S");
        return;
    }
    settingText(id, value, out, size);
}
// No macro is a choice: each reads -100 to +100 about the patch.
void macroText(int, float v, char* out, int size) { plusMinus(v, out, size); }
bool envelopePage(int) { return false; }
int itemCount(int page) { return page >= 1 && page < 7 ? kPageItems[page].count : 0; }
void item(int page, int index, int& id, const char*& name) {
    const Item& it = kPageItems[page].items[index];
    id = it.id;
    name = it.name;
}

// ROLL (Y on MAIN, the plan's section 5): a new sound from the dice, by a hash of the seed and each
// one's place (PHYSIC's rule). Both TABLEs (B off one time in four), both POSITIONs, MIX, B's tuning (on
// octaves and fifths mostly, a few cents off), SUB (off half the time), UNISON (one mostly), DETUNE,
// WIDTH, the FILTER (a low-pass mostly), CUTOFF, RESONANCE (low mostly), the MOD ENV and its two
// amounts. OCTAVE, TUNE, the AMP envelope (a pad stays a pad), KEY TRACK, VELOCITY and LEVEL stay; so do an
// oscillator on OWN (the recording picked is the player's) and START and END (batch 6).
void roll(TrackData& t, unsigned seed) {
    int* v = t.morph.value;
    static const int kSemis[8] = {0, 0, 0, 12, -12, 7, 19, 5};
    if (v[TableA] != kOwnTable) v[TableA] = ps::between(seed, 0, 0, kTables - 1);
    if (tableOfB(v[TableB]) != kOwnTable) v[TableB] = ps::unit(seed, 1) < 0.25 ? 0 : 1 + ps::between(seed, 2, 0, kTables - 1);
    v[PositionA] = ps::between(seed, 3, 0, 100);
    v[PositionB] = ps::between(seed, 4, 0, 100);
    v[Mix] = ps::between(seed, 5, 20, 80);
    v[BSemi] = kSemis[ps::between(seed, 6, 0, 7)];
    v[BFine] = ps::between(seed, 7, -12, 12);
    v[Sub] = ps::unit(seed, 8) < 0.5 ? 0 : ps::between(seed, 9, 20, 60);
    v[Unison] = ps::unit(seed, 10) < 0.6 ? 1 : ps::between(seed, 11, 2, 3);
    v[Detune] = ps::between(seed, 12, 5, 50);
    v[Width] = ps::between(seed, 13, 20, 90);
    const double f = ps::unit(seed, 14);
    v[morph::Filter] = f < 0.45 ? kLow12 : (f < 0.85 ? kLow24 : (f < 0.95 ? kBand : kHigh));
    v[Cutoff] = ps::between(seed, 15, 45, 100);
    v[Resonance] = ps::unit(seed, 16) < 0.6 ? ps::between(seed, 17, 0, 30) : ps::between(seed, 17, 30, 70);
    v[EnvAttack] = ps::between(seed, 18, 0, 60);
    v[EnvDecay] = ps::between(seed, 19, 30, 85);
    v[EnvSustain] = ps::between(seed, 20, 0, 60);
    v[EnvRelease] = ps::between(seed, 21, 20, 70);
    v[EnvPosition] = ps::between(seed, 22, -60, 60);
    v[EnvCutoff] = ps::between(seed, 23, -30, 60);
}
} // namespace mo

// ---- CLAIRAUDIENT ------------------------------------------------------------------------
// The plan: docs/plans/shapetaker-ports-plan.md, section 4. PHONE ONLY (instruments.cpp). Twenty-three
// settings on four pages, each the module's knob or menu item in its own range (clairaudient_rule.hpp):
// OSC (the two oscillators, V and Z, and the crossfade between them), VOICE (the sync, the stereo crossfade,
// VINTAGE, NOISE and OVERSAMPLE, the module's own word and menu item), FORMANT and AMP (the port's own envelope
// and LEVEL).

namespace cla {
using namespace clairaudient;

const char* const kPages[5] = {"MAIN", "OSC", "VOICE", "FORMANT", "AMP"};
struct Item { int id; const char* name; };
const Item kOsc[] = {{VOctave, "V OCTAVE"}, {ZSemi, "Z SEMI"}, {VFine, "V FINE"}, {ZFine, "Z FINE"},
                     {VShape, "V SHAPE"}, {ZShape, "Z SHAPE"}, {Wave, "WAVE"}, {Xfade, "XFADE"}};
const Item kVoice[] = {{Sync, "SYNC"}, {Chance, "CHANCE"}, {Fade, "FADE"}, {Vintage, "VINTAGE"}, {Noise, "NOISE"}, {Oversample, "OVERSAMPLE"}};
const Item kFormant[] = {{Depth, "DEPTH"}, {Ratio, "RATIO"}, {Asym, "ASYM"}, {Width, "WIDTH"}};
const Item kAmp[] = {{Attack, "ATTACK"}, {Decay, "DECAY"}, {Sustain, "SUSTAIN"}, {Release, "RELEASE"}, {Level, "LEVEL"}};
struct Page { const Item* items; int count; };
const Page kPageItems[5] = {{nullptr, 0}, {kOsc, 8}, {kVoice, 6}, {kFormant, 4}, {kAmp, 5}};
static_assert(8 + 6 + 4 + 5 == kSettings, "every setting is on one page");

// A player's own preset is written over the FIRST preset's sound (as PHYSIC's, ACID's, MORPH's).
void loadPreset(TrackData& t, int index) {
    if (const std::vector<int>* own = Presets<Clairaudient, TrackKind::Clairaudient>::own(index)) {
        t.clairaudient = Clairaudient::presetPatch(0);
        for (int id = 0; id < kSettings && id < static_cast<int>(own->size()); ++id) t.clairaudient.value[id] = settingHeld(id, (*own)[id]);
    } else {
        t.clairaudient = Clairaudient::presetPatch(index);
    }
}
int* values(TrackData& t) { return t.clairaudient.value; }

void settingText(int id, int value, char* out, int size) {
    const std::size_t n = static_cast<std::size_t>(size);
    switch (id) {
    case VOctave: std::snprintf(out, n, "%+d", value); return;
    case ZSemi: std::snprintf(out, n, "%+d ST", value); return;
    case VFine: case ZFine: std::snprintf(out, n, "%+d CENTS", value); return;
    case Xfade:
        if (value <= 0) std::snprintf(out, n, "V ONLY");
        else if (value >= 100) std::snprintf(out, n, "Z ONLY");
        else std::snprintf(out, n, "V %d / Z %d", 100 - value, value);
        return;
    case Sync: std::snprintf(out, n, "%s", syncName(value)); return;
    case Ratio: std::snprintf(out, n, "%s", ratioName(value)); return;
    case Width: std::snprintf(out, n, "%d%%", value * 2); return; // the module's: 50 is the natural 100%
    case Wave: std::snprintf(out, n, "%s", value ? "PWM" : "SIGMOID"); return;
    case Fade: std::snprintf(out, n, "%s", value ? "SWAP" : "EQUAL"); return;
    case Noise:
        if (value <= 0) std::snprintf(out, n, "OFF");
        else std::snprintf(out, n, "%d%%", value);
        return;
    case Oversample: std::snprintf(out, n, "%dX", oversampleOf(value)); return;
    case Attack: return mo::secondsText(envelope::attackSeconds(static_cast<float>(value)), out, n);
    case Decay: case Release: return mo::secondsText(envelope::fallSeconds(static_cast<float>(value)), out, n);
    case Level: std::snprintf(out, n, "%+d DB", value); return;
    default: std::snprintf(out, n, "%d%%", value); return; // the SHAPEs, CHANCE, DEPTH, ASYM, VINTAGE, SUSTAIN
    }
}
// No macro is a choice: each reads -100 to +100 about the patch.
void macroText(int, float v, char* out, int size) { plusMinus(v, out, size); }
bool envelopePage(int) { return false; }
int itemCount(int page) { return page >= 1 && page < 5 ? kPageItems[page].count : 0; }
void item(int page, int index, int& id, const char*& name) {
    const Item& it = kPageItems[page].items[index];
    id = it.id;
    name = it.name;
}
} // namespace cla

// ---- LEGION ------------------------------------------------------------------------------
// The plan: docs/plans/shapetaker-ports-plan.md, "LEGION". PHONE ONLY (instruments.cpp). Seventeen settings on
// three pages (legion_rule.hpp): SAWS (the pitch, the seven saws' spread and mix, the stereo, the module's HIGHPASS
// and the port's OVERSAMPLE), SWARM (what pulls the saws apart and together, and what a strike does to them) and AMP.
// DETUNE, MIX and DRIFT read as the module's own knobs do: cents, dB, cents.

namespace lgn {
using namespace legion;

const char* const kPages[4] = {"MAIN", "SAWS", "SWARM", "AMP"};
struct Item { int id; const char* name; };
const Item kSaws[] = {{Octave, "OCTAVE"}, {Tune, "TUNE"}, {Detune, "DETUNE"}, {Mix, "MIX"}, {Width, "WIDTH"}, {Highpass, "HIGHPASS"}, {Oversample, "OVERSAMPLE"}};
const Item kSwarm[] = {{Drift, "DRIFT"}, {Coupling, "COUPLING"}, {Feedback, "FEEDBACK"}, {Lock, "LOCK"}, {Start, "START"}};
const Item kAmp[] = {{Attack, "ATTACK"}, {Decay, "DECAY"}, {Sustain, "SUSTAIN"}, {Release, "RELEASE"}, {Level, "LEVEL"}};
struct Page { const Item* items; int count; };
const Page kPageItems[4] = {{nullptr, 0}, {kSaws, 7}, {kSwarm, 5}, {kAmp, 5}};
static_assert(7 + 5 + 5 == kSettings, "every setting is on one page");

// A player's own preset is written over the FIRST preset's sound (as CLAIRAUDIENT's).
void loadPreset(TrackData& t, int index) {
    if (const std::vector<int>* own = Presets<Legion, TrackKind::Legion>::own(index)) {
        t.legion = Legion::presetPatch(0);
        for (int id = 0; id < kSettings && id < static_cast<int>(own->size()); ++id) t.legion.value[id] = settingHeld(id, (*own)[id]);
    } else {
        t.legion = Legion::presetPatch(index);
    }
}
int* values(TrackData& t) { return t.legion.value; }

void settingText(int id, int value, char* out, int size) {
    const std::size_t n = static_cast<std::size_t>(size);
    switch (id) {
    case Octave: std::snprintf(out, n, "%+d", value); return;
    case Tune: std::snprintf(out, n, "%+d CENTS", value); return;
    case Detune: {
        const float cents = Legion::detuneCents(value); // (never quite 0: the module's curve starts a hair above)
        if (cents < 9.95f) std::snprintf(out, n, "%.1f CENTS", static_cast<double>(cents));
        else std::snprintf(out, n, "%.0f CENTS", static_cast<double>(cents));
        return;
    }
    case Mix: std::snprintf(out, n, "%+.1f DB", static_cast<double>(Legion::mixDb(value))); return; // (the side saws never quite go)
    case Drift:
        if (value <= 0) std::snprintf(out, n, "OFF");
        else std::snprintf(out, n, "%.0f CENTS", static_cast<double>(Legion::driftCents(value)));
        return;
    case Coupling: std::snprintf(out, n, "%+d%%", value); return;
    case Lock: case Highpass: std::snprintf(out, n, "%s", value ? "ON" : "OFF"); return;
    case Start: std::snprintf(out, n, "%s", startName(value)); return;
    case Oversample: std::snprintf(out, n, "%dX", oversampleOf(value)); return;
    case Attack: return mo::secondsText(envelope::attackSeconds(static_cast<float>(value)), out, n);
    case Decay: case Release: return mo::secondsText(envelope::fallSeconds(static_cast<float>(value)), out, n);
    case Level: std::snprintf(out, n, "%+d DB", value); return;
    default: std::snprintf(out, n, "%d%%", value); return; // WIDTH, FEEDBACK, SUSTAIN
    }
}
// No macro is a choice: each reads -100 to +100 about the patch.
void macroText(int, float v, char* out, int size) { plusMinus(v, out, size); }
bool envelopePage(int) { return false; }
int itemCount(int page) { return page >= 1 && page < 4 ? kPageItems[page].count : 0; }
void item(int page, int index, int& id, const char*& name) {
    const Item& it = kPageItems[page].items[index];
    id = it.id;
    name = it.name;
}
} // namespace lgn

// ---- TORSION -----------------------------------------------------------------------------
// The plan: docs/plans/shapetaker-ports-plan.md, "TORSION". PHONE ONLY (instruments.cpp). Thirty-seven settings on
// five pages (torsion_rule.hpp), each the module's knob or menu item: OSC (the two lines' pitch and shape, the sync and
// the sub), WARP (how far the lines are warped and how they touch), CONTOUR (the six stages' levels, where a held key
// waits and where the release ends), RATES (how fast the stages go, and LOOP) and VOICE (the chorus, the module's
// VINTAGE and phase reset, OVERSAMPLE and the port's LEVEL). They read as the module's own: DETUNE in cents, TIME and
// a stage's RATE as times the speed.

namespace trs {
using namespace torsion;

const char* const kPages[6] = {"MAIN", "OSC", "WARP", "CONTOUR", "RATES", "VOICE"};
struct Item { int id; const char* name; };
const Item kOsc[] = {{Octave, "OCTAVE"}, {Tune, "TUNE"}, {Ratio, "RATIO"}, {Detune, "DETUNE"},
                     {ShapeA, "SHAPE A"}, {ShapeB, "SHAPE B"}, {Sync, "SYNC"}, {Sub, "SUB"}};
const Item kWarp[] = {{Depth, "TORSION"}, {Symmetry, "SYMMETRY"}, {Feedback, "FEEDBACK"}, {FeedbackFrom, "FB SOURCE"},
                      {Interaction, "INTERACTION"}, {Relation, "RELATION"}, {KeyTrack, "KEY FOLLOW"}, {Velocity, "VELOCITY"}};
const Item kContour[] = {{Stage1, "STAGE 1"}, {Stage2, "STAGE 2"}, {Stage3, "STAGE 3"}, {Stage4, "STAGE 4"},
                         {Stage5, "STAGE 5"}, {Stage6, "STAGE 6"}, {SustainStage, "SUSTAIN"}, {EndStage, "END"}};
const Item kRates[] = {{Time, "TIME"}, {Rate1, "RATE 1"}, {Rate2, "RATE 2"}, {Rate3, "RATE 3"},
                       {Rate4, "RATE 4"}, {Rate5, "RATE 5"}, {Rate6, "RATE 6"}, {Loop, "LOOP"}};
const Item kVoice[] = {{Chorus, "CHORUS"}, {Vintage, "VINTAGE"}, {Phase, "PHASE"}, {Oversample, "OVERSAMPLE"}, {Level, "LEVEL"}};
struct Page { const Item* items; int count; };
const Page kPageItems[6] = {{nullptr, 0}, {kOsc, 8}, {kWarp, 8}, {kContour, 8}, {kRates, 8}, {kVoice, 5}};
static_assert(8 + 8 + 8 + 8 + 5 == kSettings, "every setting is on one page");

// A player's own preset is written over the FIRST preset's sound (as CLAIRAUDIENT's).
void loadPreset(TrackData& t, int index) {
    if (const std::vector<int>* own = Presets<Torsion, TrackKind::Torsion>::own(index)) {
        t.torsion = Torsion::presetPatch(0);
        for (int id = 0; id < kSettings && id < static_cast<int>(own->size()); ++id) t.torsion.value[id] = settingHeld(id, (*own)[id]);
    } else {
        t.torsion = Torsion::presetPatch(index);
    }
}
int* values(TrackData& t) { return t.torsion.value; }

void settingText(int id, int value, char* out, int size) {
    const std::size_t n = static_cast<std::size_t>(size);
    switch (id) {
    case Octave: std::snprintf(out, n, "%+d", value); return;
    case Tune: std::snprintf(out, n, "%+d CENTS", value); return;
    case Ratio: std::snprintf(out, n, "%s", ratioName(value)); return;
    case Detune: std::snprintf(out, n, "%.1f CENTS", static_cast<double>(detuneCents(static_cast<float>(value)))); return;
    case ShapeA: case ShapeB: std::snprintf(out, n, "%s", shapeName(value)); return;
    case Sync: std::snprintf(out, n, "%s", syncName(value)); return;
    case Interaction: std::snprintf(out, n, "%s", interactionName(value)); return;
    case Relation: std::snprintf(out, n, "%s", relationName(value)); return;
    case FeedbackFrom: std::snprintf(out, n, "%s", value ? "CLASSIC" : "CLEAN"); return;
    case KeyTrack: case Velocity: case Loop: case Chorus: case Vintage: std::snprintf(out, n, "%s", value ? "ON" : "OFF"); return;
    case Phase: std::snprintf(out, n, "%s", value ? "RESET" : "FREE"); return;
    case SustainStage: case EndStage: std::snprintf(out, n, "STAGE %d", value); return;
    case Time: std::snprintf(out, n, "%.2fX", static_cast<double>(timeTimes(static_cast<float>(value)))); return;
    case Rate1: case Rate2: case Rate3: case Rate4: case Rate5: case Rate6:
        std::snprintf(out, n, "%.2fX", static_cast<double>(rateTimes(static_cast<float>(value))));
        return;
    case Oversample: std::snprintf(out, n, "%dX", oversampleOf(value)); return;
    case Level: std::snprintf(out, n, "%+d DB", value); return;
    default: std::snprintf(out, n, "%d%%", value); return; // SUB, TORSION, SYMMETRY, FEEDBACK, the stages' levels
    }
}
// No macro is a choice: each reads -100 to +100 about the patch.
void macroText(int, float v, char* out, int size) { plusMinus(v, out, size); }
bool envelopePage(int) { return false; }
int itemCount(int page) { return page >= 1 && page < 6 ? kPageItems[page].count : 0; }
void item(int page, int index, int& id, const char*& name) {
    const Item& it = kPageItems[page].items[index];
    id = it.id;
    name = it.name;
}
} // namespace trs

// ---- WEAVE -------------------------------------------------------------------------------
// The plan: docs/plans/weave-plan.md. Nineteen settings on four pages (weave_rule.hpp): SOUND (the model, its pitch
// and its three knobs), AMP (how a note is shaped: PING, GATE or DRONE, and the module's DECAY and COLOUR), ENV (the
// module's three attenuverters: how far its decay envelope moves the pitch, TIMBRE and MORPH) and OUT (AUX, the
// stereo, the keys, LEVEL and VELOCITY). HARMONICS reads as what it picks where it picks something (a chord, a 6-OP
// patch, a kind of speech); MODEL's macro reads as the model it gives.

namespace wv {
using namespace weave;

const char* const kPages[5] = {"MAIN", "SOUND", "AMP", "ENV", "OUT"};
struct Item { int id; const char* name; };
const Item kSound[] = {{ModelSetting, "MODEL"}, {Octave, "OCTAVE"}, {Tune, "TUNE"}, {Harmonics, "HARMONICS"}, {Timbre, "TIMBRE"}, {weave::Morph, "MORPH"}};
const Item kAmp[] = {{Amp, "AMP"}, {Decay, "DECAY"}, {Colour, "COLOUR"}, {Attack, "ATTACK"}, {Release, "RELEASE"}};
const Item kEnv[] = {{FmEnv, "FM ENV"}, {TimbreEnv, "TIMBRE ENV"}, {MorphEnv, "MORPH ENV"}};
const Item kOut[] = {{Aux, "AUX"}, {Width, "WIDTH"}, {Voices, "VOICES"}, {Level, "LEVEL"}, {Velocity, "VELOCITY"}};
struct Page { const Item* items; int count; };
const Page kPageItems[5] = {{nullptr, 0}, {kSound, 6}, {kAmp, 5}, {kEnv, 3}, {kOut, 5}};
static_assert(6 + 5 + 3 + 5 == kSettings, "every setting is on one page");

// A player's own preset is written over the FIRST preset's sound (as LEGION's).
void loadPreset(TrackData& t, int index) {
    if (const std::vector<int>* own = Presets<Weave, TrackKind::Weave>::own(index)) {
        t.weave = Weave::presetPatch(0);
        for (int id = 0; id < kSettings && id < static_cast<int>(own->size()); ++id) t.weave.value[id] = settingHeld(id, (*own)[id]);
    } else {
        t.weave = Weave::presetPatch(index);
    }
}
int* values(TrackData& t) { return t.weave.value; }

void settingText(int id, int value, char* out, int size) {
    const std::size_t n = static_cast<std::size_t>(size);
    switch (id) {
    case ModelSetting: std::snprintf(out, n, "%s", modelName(value)); return;
    case Octave: std::snprintf(out, n, "%+d", value); return;
    case Tune: std::snprintf(out, n, "%+d CENTS", value); return;
    case Amp: std::snprintf(out, n, "%s", ampName(value)); return;
    case Voices: std::snprintf(out, n, "%s", voicesName(value)); return;
    case Attack: return mo::secondsText(envelope::attackSeconds(static_cast<float>(value)), out, n);
    case Release: return mo::secondsText(envelope::fallSeconds(static_cast<float>(value)), out, n);
    case FmEnv: case TimbreEnv: case MorphEnv: std::snprintf(out, n, "%+d%%", value); return;
    case Level: std::snprintf(out, n, "%+d DB", value); return;
    default: std::snprintf(out, n, "%d%%", value); return; // HARMONICS, TIMBRE, MORPH, DECAY, COLOUR, AUX, WIDTH, VELOCITY
    }
}
// HARMONICS beside the model: what it picks, where it picks something.
void readingIn(const int* values, int id, int value, char* out, int size) {
    if (id == Harmonics && harmonicsNamed(values[ModelSetting], value, out, size)) return;
    settingText(id, value, out, size);
}
// No macro is a choice (each takes a MOD): each reads -100 to +100 about the patch, alone (an automation lane's)...
void macroText(int, float v, char* out, int size) { plusMinus(v, out, size); }
// ...and on MAIN, MODEL's as the model it gives with the patch's own.
void macroReadingIn(const int* values, int macro, float v, char* out, int size) {
    if (macro == MacroModel) std::snprintf(out, static_cast<std::size_t>(size), "%s", modelName(modelBent(values[ModelSetting], v)));
    else plusMinus(v, out, size);
}
bool envelopePage(int) { return false; }
int itemCount(int page) { return page >= 1 && page < 5 ? kPageItems[page].count : 0; }
void item(int page, int index, int& id, const char*& name) {
    const Item& it = kPageItems[page].items[index];
    id = it.id;
    name = it.name;
}
} // namespace wv
} // namespace

const char* const kJaxepBankNote = "1983 BOOKLET, SPEEDS GUESSED";
const char* const kJaxepGuessNote = "SPEEDS GUESSED";
const char* jaxepFolderNote(const char* folder) { return std::strncmp(folder, "BANK ", 5) == 0 ? kJaxepBankNote : kJaxepGuessNote; }

const SynthSpec& phazedSpec() {
    static const SynthSpec spec = {"PHAZED", Presets<Phazed, TrackKind::Phazed>::count, Presets<Phazed, TrackKind::Phazed>::name, Presets<Phazed, TrackKind::Phazed>::category, pz::loadPreset, pz::values,
                                   phazed::settingMin, phazed::settingMax, pz::settingText,
                                   {"TONE", "MOTION", "ATTACK", "RELEASE", "DETUNE", "VIBRATO", "CHORUS", "OCTAVE"}, pz::macroText,
                                   10, pz::kPages, pz::itemCount, pz::item, pz::envelopePage, nullptr, false, nullptr, nullptr, nullptr, false, false};
    return spec;
}

const SynthSpec& jx3pSpec() {
    static const SynthSpec spec = {"JAX-EP", Presets<Jx3p, TrackKind::Jx3p>::count, Presets<Jx3p, TrackKind::Jx3p>::name, Presets<Jx3p, TrackKind::Jx3p>::category, jx::loadPreset, jx::values,
                                   jx3p::settingMin, jx3p::settingMax, jx::settingText,
                                   {"CUTOFF", "RESO", "ENV", "TUNE", "MIX", "LFO", "ATTACK", "RELEASE"}, jx::macroText,
                                   6, jx::kPages, jx::itemCount, jx::item, jx::envelopePage, jx::folderNote, true, nullptr, nullptr, nullptr, false, false};
    return spec;
}

void setUserPresets(TrackKind kind, std::vector<UserPreset> presets) { userList(kind) = std::move(presets); }
const std::vector<UserPreset>& userPresets(TrackKind kind) { return userList(kind); }
int enginePresets(TrackKind kind) {
    return kind == TrackKind::Jx3p ? Jx3p::presetCount() : kind == TrackKind::Phazed ? Phazed::presetCount() : kind == TrackKind::Fm6 ? fm6::kPresetsListedFirst
         : kind == TrackKind::Physic ? Physic::presetCount() : kind == TrackKind::Acid ? Acid::presetCount() : kind == TrackKind::Cloud ? Cloud::presetCount()
         : kind == TrackKind::Morph ? Morph::presetCount() : kind == TrackKind::Clairaudient ? Clairaudient::presetCount() : kind == TrackKind::Legion ? Legion::presetCount()
         : kind == TrackKind::Torsion ? Torsion::presetCount() : kind == TrackKind::Weave ? Weave::presetCount() : 0;
}

namespace {
// The engine's built-ins listed after the added ones (FM-6's ROM 2A, 3A and 4A, 2026-12-02: a
// preset's place is in songs, so they could not go in before the added ones). Held by the app as
// an added one is, their values and macros as the engine's table has them, the bank their folder.
const std::vector<UserPreset>& laterList(TrackKind kind) {
    static const std::vector<UserPreset> fm6Later = [] {
        std::vector<UserPreset> list;
        for (int i = fm6::kPresetsListedFirst; i < Fm6::presetCount(); ++i) {
            UserPreset p;
            p.name = Fm6::presetName(i);
            p.folder = Fm6::presetCategory(i);
            const Fm6Patch patch = Fm6::presetPatch(i);
            p.values.assign(patch.value, patch.value + fm6::kPatchSettings);
            p.macros.assign(kSynthMacros, 0.5f);
            list.push_back(p);
        }
        return list;
    }();
    static const std::vector<UserPreset> none;
    return kind == TrackKind::Fm6 ? fm6Later : none;
}
} // namespace

int laterEnginePresets(TrackKind kind) { return static_cast<int>(laterList(kind).size()); }
int builtInPresets(TrackKind kind) {
    return specFor(kind) ? enginePresets(kind) + static_cast<int>(builtInData(kind).added.size()) + laterEnginePresets(kind) : 0;
}
const UserPreset* listedPreset(TrackKind kind, int index) {
    if (!specFor(kind)) return nullptr;
    const int engine = enginePresets(kind);
    const std::vector<UserPreset>& added = builtInData(kind).added;
    const std::vector<UserPreset>& later = laterList(kind);
    const int at = index - engine, past = at - static_cast<int>(added.size()), own = past - static_cast<int>(later.size());
    if (at < 0) return nullptr;
    if (past < 0) return &added[static_cast<std::size_t>(at)];
    if (own < 0) return &later[static_cast<std::size_t>(past)];
    return own < static_cast<int>(userList(kind).size()) ? &userList(kind)[static_cast<std::size_t>(own)] : nullptr;
}
int settingCount(TrackKind kind) {
    return kind == TrackKind::Jx3p ? static_cast<int>(jx3p::kSettings) : kind == TrackKind::Phazed ? static_cast<int>(phazed::kSettings) : kind == TrackKind::Fm6 ? static_cast<int>(fm6::kSettings)
         : kind == TrackKind::Physic ? static_cast<int>(physic::kSettings) : kind == TrackKind::Acid ? static_cast<int>(acid::kSettings)
         : kind == TrackKind::Cloud ? static_cast<int>(cloud::kSettings) : kind == TrackKind::Morph ? static_cast<int>(morph::kSettings)
         : kind == TrackKind::Clairaudient ? static_cast<int>(clairaudient::kSettings) : kind == TrackKind::Legion ? static_cast<int>(legion::kSettings)
         : kind == TrackKind::Torsion ? static_cast<int>(torsion::kSettings) : kind == TrackKind::Weave ? static_cast<int>(weave::kSettings) : 0;
}
int shownSettingCount(TrackKind kind) { return kind == TrackKind::Fm6 ? fm::kShownSettings : settingCount(kind); }

int settingValue(const SynthSpec& spec, const int* values, int id) {
    int whole = 0, bit = 0;
    if (spec.bitOf && spec.bitOf(id, whole, bit)) return (values[whole] >> bit) & 1;
    return values[id];
}
void settingWrite(const SynthSpec& spec, const int* values, int id, int value, int& realId, int& realValue) {
    value = value < spec.settingMin(id) ? spec.settingMin(id) : (value > spec.settingMax(id) ? spec.settingMax(id) : value);
    int whole = 0, bit = 0;
    if (spec.bitOf && spec.bitOf(id, whole, bit)) {
        realId = whole;
        realValue = (values[whole] & ~(1 << bit)) | (value << bit);
        return;
    }
    realId = id;
    realValue = value;
}
void settingReading(const SynthSpec& spec, const int* values, int id, char* out, int size) {
    const int value = settingValue(spec, values, id);
    if (spec.readingIn) spec.readingIn(values, id, value, out, size);
    else spec.settingText(id, value, out, size);
}
int presetSettingCount(TrackKind kind) {
    return kind == TrackKind::Jx3p ? static_cast<int>(jx3p::kPatchSettings) : settingCount(kind);
}

const SynthSpec& fm6Spec() {
    static const SynthSpec spec = {"FM-6", Presets<Fm6, TrackKind::Fm6>::count, Presets<Fm6, TrackKind::Fm6>::name, Presets<Fm6, TrackKind::Fm6>::category, fm::loadPreset, fm::values,
                                   fm::shownMin, fm::shownMax, fm::settingText,
                                   {"BRIGHT", "FEEDBACK", "ATTACK", "DECAY", "RELEASE", "DETUNE", "LFO", "PITCH ENV"}, fm::macroText,
                                   9, fm::kPages, fm::itemCount, fm::item, fm::envelopePage, nullptr, false, fm::bitOf, fm::readingIn, nullptr, false, false, 1};
    return spec;
}

// PHYSIC's macros are the engine's eight (physic::Macro): TONE is HARDNESS, the rest are named for
// what they move. Its WiFi page reads every setting as the device does (pageReadsAsDevice): "1.2 S".
const SynthSpec& physicSpec() {
    static const SynthSpec spec = {"PHYSIC", Presets<Physic, TrackKind::Physic>::count, Presets<Physic, TrackKind::Physic>::name, Presets<Physic, TrackKind::Physic>::category, ps::loadPreset, ps::values,
                                   physic::settingMin, physic::settingMax, ps::settingText,
                                   {"TONE", "POSITION", "DECAY", "MATERIAL", "STRETCH", "RELEASE", "DICE", "OCTAVE"}, ps::macroText,
                                   6, ps::kPages, ps::itemCount, ps::item, ps::envelopePage, nullptr, true, nullptr, ps::readingIn, ps::roll, false, false};
    return spec;
}

// ACID's macros are the engine's eight (acid::Macro), none a choice. Its WiFi page reads every setting
// as the device does (pageReadsAsDevice): "214 HZ", "500 MS". No roll: Y on MAIN does nothing.
const SynthSpec& acidSpec() {
    static const SynthSpec spec = {"ACID", Presets<Acid, TrackKind::Acid>::count, Presets<Acid, TrackKind::Acid>::name, Presets<Acid, TrackKind::Acid>::category, ac::loadPreset, ac::values,
                                   acid::settingMin, acid::settingMax, ac::settingText,
                                   {"CUTOFF", "RESO", "ENV MOD", "DECAY", "ACCENT", "DRIVE", "SWEEP", "TUNE"}, ac::macroText,
                                   3, ac::kPages, ac::itemCount, ac::item, ac::envelopePage, nullptr, true, nullptr, nullptr, nullptr, false, false};
    return spec;
}

// CLOUD's macros are the engine's eight (cloud::Macro), none a choice. Its WiFi page reads every
// setting as the device does. Y on MAIN rolls a new cloud (cl::roll); it plays the track's recording.
const SynthSpec& cloudSpec() {
    static const SynthSpec spec = {"CLOUD", Presets<Cloud, TrackKind::Cloud>::count, Presets<Cloud, TrackKind::Cloud>::name, Presets<Cloud, TrackKind::Cloud>::category, cl::loadPreset, cl::values,
                                   cloud::settingMin, cloud::settingMax, cl::settingText,
                                   {"POSITION", "SPRAY", "SIZE", "DENSITY", "SCAN", "PITCH", "SHAPE", "REVERSE"}, cl::macroText,
                                   4, cl::kPages, cl::itemCount, cl::item, cl::envelopePage, nullptr, true, nullptr, nullptr, cl::roll, true, false};
    return spec;
}

// MORPH's macros are the engine's eight (morph::Macro), none a choice. Its WiFi page reads every
// setting as the device does. Y on MAIN rolls a new sound (mo::roll); MAIN shows the wave POSITION reads.
// It plays the track's recording too (batch 6: OWN's table is made from it), picked on its last page, SOURCE.
const SynthSpec& morphSpec() {
    static const SynthSpec spec = {"MORPH", Presets<Morph, TrackKind::Morph>::count, Presets<Morph, TrackKind::Morph>::name, Presets<Morph, TrackKind::Morph>::category, mo::loadPreset, mo::values,
                                   morph::settingMin, morph::settingMax, mo::settingText,
                                   {"POSITION", "MIX", "CUTOFF", "RESO", "ENV POS", "ENV CUT", "DETUNE", "RELEASE"}, mo::macroText,
                                   7, mo::kPages, mo::itemCount, mo::item, mo::envelopePage, nullptr, true, nullptr, mo::readingIn, mo::roll, true, true, 0, mo::kSourcePage};
    return spec;
}

// CLAIRAUDIENT's macros are the engine's eight (clairaudient::Macro): the module's six CV jacks (V SHAPE, Z SHAPE, XFADE,
// DEPTH, WIDTH, CHANCE), with ASYM before CHANCE, and RELEASE; none a choice. Its WiFi page reads every setting as the device
// does. No roll: Y on MAIN does nothing.
const SynthSpec& clairaudientSpec() {
    static const SynthSpec spec = {"CLAIRAUDIENT", Presets<Clairaudient, TrackKind::Clairaudient>::count, Presets<Clairaudient, TrackKind::Clairaudient>::name,
                                   Presets<Clairaudient, TrackKind::Clairaudient>::category, cla::loadPreset, cla::values,
                                   clairaudient::settingMin, clairaudient::settingMax, cla::settingText,
                                   {"V SHAPE", "Z SHAPE", "XFADE", "DEPTH", "WIDTH", "ASYM", "CHANCE", "RELEASE"}, cla::macroText,
                                   5, cla::kPages, cla::itemCount, cla::item, cla::envelopePage, nullptr, true, nullptr, nullptr, nullptr, false, false};
    return spec;
}

// LEGION's macros are the engine's eight (legion::Macro): the module's five CV jacks (DETUNE, MIX, DRIFT, COUPLING,
// FEEDBACK), then WIDTH, ATTACK and RELEASE; none a choice. Its WiFi page reads every setting as the device does. No
// roll: Y on MAIN does nothing (the saws' own dice are the strike's, takeSeed's).
const SynthSpec& legionSpec() {
    static const SynthSpec spec = {"LEGION", Presets<Legion, TrackKind::Legion>::count, Presets<Legion, TrackKind::Legion>::name,
                                   Presets<Legion, TrackKind::Legion>::category, lgn::loadPreset, lgn::values,
                                   legion::settingMin, legion::settingMax, lgn::settingText,
                                   {"DETUNE", "MIX", "DRIFT", "COUPLING", "FEEDBACK", "WIDTH", "ATTACK", "RELEASE"}, lgn::macroText,
                                   4, lgn::kPages, lgn::itemCount, lgn::item, lgn::envelopePage, nullptr, true, nullptr, nullptr, nullptr, false, false};
    return spec;
}

// TORSION's macros are the engine's eight (torsion::Macro): the module's three CV jacks (TORSION, FEEDBACK, and its
// STAGE RATE CV, which turns TIME), then SYMMETRY, SUB, DETUNE, RATE 1 and STAGE 3; none a choice. Its WiFi page reads
// every setting as the device does. No roll: Y on MAIN does nothing (a key's own dice are the strike's, takeSeed's).
const SynthSpec& torsionSpec() {
    static const SynthSpec spec = {"TORSION", Presets<Torsion, TrackKind::Torsion>::count, Presets<Torsion, TrackKind::Torsion>::name,
                                   Presets<Torsion, TrackKind::Torsion>::category, trs::loadPreset, trs::values,
                                   torsion::settingMin, torsion::settingMax, trs::settingText,
                                   {"TORSION", "FEEDBACK", "TIME", "SYMMETRY", "SUB", "DETUNE", "RATE 1", "STAGE 3"}, trs::macroText,
                                   6, trs::kPages, trs::itemCount, trs::item, trs::envelopePage, nullptr, true, nullptr, nullptr, nullptr, false, false};
    return spec;
}

// WEAVE's macros are the engine's eight (weave::Macro): the module's three knobs, its DECAY and COLOUR, its TIMBRE
// attenuverter, the AUX blend and MODEL (taken at each strike); none a choice, so each takes a MOD. MODEL reads on MAIN
// as the model it gives (macroReadingIn). Its WiFi page reads every setting as the device does. No roll: Y on MAIN does
// nothing (a key's own dice are the strike's, takeSeed's).
const SynthSpec& weaveSpec() {
    static const SynthSpec spec = {"WEAVE", Presets<Weave, TrackKind::Weave>::count, Presets<Weave, TrackKind::Weave>::name,
                                   Presets<Weave, TrackKind::Weave>::category, wv::loadPreset, wv::values,
                                   weave::settingMin, weave::settingMax, wv::settingText,
                                   {"HARMONICS", "TIMBRE", "MORPH", "DECAY", "COLOUR", "TIMBRE ENV", "AUX", "MODEL"}, wv::macroText,
                                   5, wv::kPages, wv::itemCount, wv::item, wv::envelopePage, nullptr, true, nullptr, wv::readingIn, nullptr, false, false,
                                   0, 1, wv::macroReadingIn};
    return spec;
}

const std::vector<float>& cloudToneOutline() {
    static std::vector<float> peaks;
    if (peaks.empty()) {
        const std::vector<float>& tone = Cloud::tone(48000.f);
        peaks.assign(512, 0.f);
        for (std::size_t i = 0; i < tone.size(); ++i) {
            float& peak = peaks[i * peaks.size() / tone.size()];
            peak = std::fabs(tone[i]) > peak ? std::fabs(tone[i]) : peak;
        }
    }
    return peaks;
}

const SynthSpec* specFor(TrackKind kind) {
    return kind == TrackKind::Phazed ? &phazedSpec() : kind == TrackKind::Jx3p ? &jx3pSpec() : kind == TrackKind::Fm6 ? &fm6Spec()
         : kind == TrackKind::Physic ? &physicSpec() : kind == TrackKind::Acid ? &acidSpec() : kind == TrackKind::Cloud ? &cloudSpec() : kind == TrackKind::Morph ? &morphSpec()
         : kind == TrackKind::Clairaudient ? &clairaudientSpec() : kind == TrackKind::Legion ? &legionSpec() : kind == TrackKind::Torsion ? &torsionSpec()
         : kind == TrackKind::Weave ? &weaveSpec() : nullptr;
}

} // namespace apotheca
