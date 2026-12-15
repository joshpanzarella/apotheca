#pragma once
// The effects a slot can hold. Every setting is 0..1, so the screen, the
// song file and the engine all speak the same numbers; each effect turns
// its own into hertz, seconds or bits.
//
//   FILTER   CUTOFF, RESONANCE, TYPE (low / band / high), MIX
//   DRIVE    DRIVE, TONE, MIX, OUTPUT
//   DELAY    TIME (a 16th, an 8th, a dotted 8th, a quarter, a dotted
//            quarter, a half: it follows the tempo), FEEDBACK, TONE, MIX
//   REVERB   SIZE, DAMPING, MIX
//   CRUSH    BITS, RATE, MIX
//   TAPE     TIME (eight choices, triplets among them), FEEDBACK (to 120%),
//            AGE (wow, dulling and the ceiling together), MIX
//   HALL     SIZE, DECAY (0.3 to 20 seconds), TONE, MIX
//   SATURATE DRIVE, TYPE (tape / tube / fold / hard), TONE, MIX
//   COMP     THRESHOLD, RATIO (six choices), SPEED, MIX
//   CHORUS   RATE, DEPTH, TYPE (chorus / ensemble / vibrato / flange), MIX
//   DUCK     AMOUNT, RELEASE (20 ms to 1 second), SOURCE (a lane of the
//            first drum track, 1 to 8): it dips when that lane is hit
//   PING     TIME (TAPE's eight choices), FEEDBACK (to 90%), TONE, MIX: a clean
//            echo that bounces left, right, left
//   SPRING   DRIP (how strong the chirp is), DECAY (0.4 to 4 seconds), TONE, MIX
//   PLATE    PRE (0 to 100 ms), DECAY (0.3 to 20 seconds), TONE, MIX
//   COMB     PITCH (25 notes, C2 to C4), FEEDBACK (-100 to +100%), TONE, MIX:
//            rings at a note
//   VOWEL    VOWEL (A, E, I, O, U and between), SHIFT (-12 to +12 semitones),
//            RESONANCE, MIX: a formant filter
//   EQ       LOW, MID, MID FREQ (125 Hz to 8 kHz), HIGH: -12 to +12 dB each
//   FOLD     DRIVE, SYMMETRY (-100 to +100%), TONE, MIX: a wavefolder
//   FUZZ     FUZZ (6 to 48 dB), TONE (dark, scooped, thin), GATE, MIX: a fuzz pedal
//   RING     FREQ (1 Hz to 4 kHz), WAVE (sine / triangle / square), SPREAD,
//            MIX: a ring modulator
//   WEAR     WOW, DIRT (hiss and crackle), DROPS (a chance), TONE: old tape, a worn record
//   LIMITER  GAIN (0 to +20 dB), CEILING (-10 to 0 dB), RELEASE (20 ms to 1 second):
//            a hard top, seeing 3 ms ahead; always 3 ms late
//   SNAP     ATTACK, SUSTAIN (-100 to +100% each), MIX: a transient shaper
//   FLANGER  RATE, DEPTH, FEEDBACK (-100 to +100%), MIX: a jet sweeping
//   ENSEMBLE RATE (a slow swirl and a fast shimmer), DEPTH, SPREAD, MIX: a
//            string machine's three-copy chorus
//   PHASER   RATE, DEPTH, FEEDBACK (-100 to +100%), MIX: six stages, three
//            notches sweeping
//   TREMOLO  RATE (ten note lengths, in time), DEPTH, SHAPE (sine / square /
//            ramp / random), SPREAD (auto-pan): the level pulsing
//   DUB      TIME (TAPE's eight), FEEDBACK (to 150%: it howls, and comes down
//            by itself when left alone), TONE (the loop's band, 250 Hz to
//            4 kHz), MIX: a dark echo that sings
//   REVERSE  TIME (TAPE's eight), FEEDBACK (to 100%, doing 90%), MIX: each
//            echo backwards, its peak one TIME after the sound
//   STUTTER  LENGTH (eight note lengths), REPEATS (2 to 8), CHANCE, MIX: a
//            slice caught by chance and played again, in time
//   GRAIN    SIZE (7.8 ms to 4 s; the left third backwards), PITCH (-24 to +24 semitones), DENSITY (0.36 to 74
//            a second on average, at random; held by SIZE to about ten at once), MIX: a cloud of short pieces of
//            the last second, at random
//   BLOOM    BLOOM (the swell: 0.05 to 4 seconds), DECAY (0.3 to 20 seconds),
//            TONE, MIX: a reverb that swells in after the sound
//   SHIMMER  SHIMMER, DECAY (0.3 to 20 seconds), TONE, MIX: a reverb whose
//            tail goes round an octave up, rising
//   RESONATOR PITCH (COMB's 25 notes), STRETCH (squeezed, the harmonics, a bar, a bell, metal), DECAY (50 ms to
//            30 seconds), MIX: a body of 60 partials that rings at a note
//   CROSS    PITCH (49 notes, C2 to C6), ALGORITHM (BLEND, FOLD, DIODE, RING, GLITCH, COMPARE, a sweep), TIMBRE,
//            MIX: the sound joined with a tone at PITCH, six ways
//   INVOLUTION CUTOFF, RESONANCE, FORM (low, band, high), CHAOS: two liquid filters, after the owner's
//            Shapetaker module of that name. PHONE ONLY (phone_only.hpp)
//   MASTER   GLUE (OFF, then a glue compressor's amount), PUNCH (its attack, 0.3 to 30 ms), LOUD (the limiter's
//            drive, 0 to +12 dB), CEILING (OFF, -3, -2, -1, -0.5, -0.3 dB): a compressor into a limiter in one
//            slot, either side off; always 3 ms late
//
// MIX at 0 is the sound untouched.
//
// FAMILIES AND TYPES (owner, 2026-11-13). A player picks from seven families,
// in this order, each with a TYPE: FILTER (FILTER, COMB, RESONATOR, VOWEL, EQ, BAND, WAH), DRIVE (DRIVE, SATURATE,
// FOLD, FUZZ), CRUSH (CRUSH, RING, CROSS, WEAR), MOD (CHORUS, FLANGER, ENSEMBLE, PHASER, TREMOLO), DELAY (CLEAN, TAPE, PING, DUB, REVERSE, STUTTER, GRAIN), REVERB (ROOM, HALL,
// SPRING, PLATE, BLOOM, SHIMMER), LEVEL (COMP, DUCK, LIMITER, SNAP, MASTER). Underneath each type is its own effect,
// with its own number and its own word in a song file, as it always was: a
// family is only how the list is shown. A new type is a new effect
// (fx/unit.hpp) whose row names its family and its type: nothing else is
// edited for it.
//
// ONE TABLE. Everything the rest of the program needs to know about an
// effect is in its EffectInfo: the screen, the song file and the engine read
// it from there and spell no effect out themselves. Each effect is one file
// in engine/src/fx/, which holds its row; effects.cpp gives the row its
// number and its place in the list. How to add one: engine/src/fx/unit.hpp.

#include <memory>

#include "apotheca/effect.hpp"

namespace apotheca {

// An effect's number: what a song in memory and a command call it. NEVER
// reordered, never reused: new ones go at the end, before Count.
enum class EffectKind { None, Filter, Drive, Delay, Reverb, Crush, Tape /* 6 */, Hall /* 7 */, Chorus /* 8 */, Comp /* 9 */, Saturate /* 10 */, Duck /* 11 */, Ping /* 12 */, Spring /* 13 */, Plate /* 14 */, Comb /* 15 */, Vowel /* 16 */, Eq /* 17 */, Fold /* 18 */, Fuzz /* 19 */, Ring /* 20 */, Wear /* 21 */, Limiter /* 22 */, Snap /* 23 */, Flanger /* 24 */, Ensemble /* 25 */, Phaser /* 26 */, Tremolo /* 27 */, Dub /* 28 */, Reverse /* 29 */, Stutter /* 30 */, Bloom /* 31 */, Shimmer /* 32 */, Wah /* 33 */, Pitch /* 34 */, Band /* 35 */, Master /* 36 */, Involution /* 37: phone only */, Resonator /* 38 */, Cross /* 39 */, Grains /* 40 */, Count };
constexpr int kEffectKinds = static_cast<int>(EffectKind::Count);
constexpr int kEffectParams = 4;

// The family an effect is a type of, in the order the list a player picks
// from shows them. Nothing stores a family's number: reorder freely.
enum class EffectFamily { None, Filter, Drive, Crush, Mod, Delay, Reverb, Level, Count };
const char* effectFamilyName(EffectFamily family); // "FILTER", "MOD"...; "" for None

struct EffectInfo {
    const char* name;                       // on the screen: "FILTER"
    int params;                             // how many settings it has, up to four
    const char* paramNames[kEffectParams];
    float defaults[kEffectParams];
    const char* word;                       // in a song file: "filter". One word, and it never changes once it ships
    EffectFamily family;                    // the family it is a type of
    int choices[kEffectParams];             // a setting that is a choice, not an amount: how many choices (0: an amount)
    // How a setting reads: "810 HZ", "1/8 DOT", "8 BITS". `all` is the
    // effect's settings together, for one whose reading depends on another
    // (the DJ filter's cutoff), or nullptr. nullptr here: every setting is a
    // percentage. Use effectParamText(), which knows that.
    void (*reading)(int index, float value, const float* all, char* out, int size);
    Effect* (*create)();                    // a new one. Allocates: not for the audio thread. Use makeEffect()
    // What it is in a few plain words: "fewer bits". For the first type of a
    // family, words for the whole family; the list a player picks from shows
    // them for a family whose types it does not name (FILTER, CRUSH).
    const char* says = "";
    // What the type is called: "TAPE", "CLEAN". nullptr: its name.
    const char* type = nullptr;
    // A setting as a real amount (TIME: how many steps), so that a setting two
    // types share by name can be matched when their choices differ. Not a
    // number for a setting it does not know; nullptr: none are known.
    float (*amount)(int index, float value) = nullptr;
    // How many pushes of the D-pad take a setting that is an amount from one end to the other; 0 is the usual
    // kEffectPushes (a push a twentieth). BAND's FREQ is 30: a third of an octave a push, so its start and
    // 50 Hz are on a push (gesture audit G19). Use effectPushes(). Every other row leaves it at 0, so the D-pad
    // lands where it always did.
    int pushes[kEffectParams] = {};
    // A PHONE-ONLY kind (phone_only.hpp): made for the phone's speed. It is in every build and plays where
    // it is; the list a player picks from offers it only where offerPhoneOnly() says. (INVOLUTION.)
    bool phoneOnly = false;
};
// The row for a number. Anything that is not an effect gets NONE's row.
const EffectInfo& effectInfo(EffectKind kind);

// Every effect in the order a player meets them: the families in the list's
// order and the types of each side by side. The number is not the order.
// Place 0 is NONE. A phone-only kind is in it only while offerPhoneOnly() (phone_only.hpp); so are
// every list below that is made from it (families, types, a bus's).
int effectListSize();
EffectKind effectAt(int place);     // None for a place off either end
int effectPlace(EffectKind kind);   // 0 (NONE's) for anything not in the list
// "delay" -> EffectKind::Delay. A word this version does not know is None.
EffectKind effectFromWord(const char* word);
// How many choices a setting has; 0 if it is an amount (or is not there).
int effectChoices(EffectKind kind, int index);
// How many pushes of the D-pad take an amount from one end to the other: the row's own, else kEffectPushes.
constexpr int kEffectPushes = 20;
int effectPushes(EffectKind kind, int index);
// How a setting reads: "810 HZ", "1/8 DOT", "8 BITS", "35%".
// `all` is the effect's settings together, for one whose reading depends on
// another; without it, each is read by itself.
void effectParamText(EffectKind kind, int index, float value, char* out, int size, const float* all = nullptr);

// What an effect shows while sound passes (Engine::effectMeter): the setting
// whose box on the FX screen draws it, or -1 for an effect that shows nothing.
// COMP: how many dB it is turning the sound down, on its THRESHOLD box.
// DUCK: how many dB it is dipping, on its AMOUNT box.
// LIMITER: how many dB it is turning the sound down, on its GAIN box.
// MASTER: how many dB its compressor is turning down, on its GLUE box.
int effectMeterParam(EffectKind kind);
// MASTER's curve, for the FX screen's picture: from its four settings, the compressor's threshold and ratio (ratio 1
// with GLUE OFF), LOUD in dB and the CEILING in dB (above 0, +1: OFF; LOUD is then 0).
void masterShape(const float* settings, float* thresholdDb, float* ratio, float* loudDbOut, float* ceilingDbOut);
// RESONATOR's partials, for the FX screen's picture: from its four settings, where each of its first `most` partials
// rings, in hertz (the engine's own sums). Gives how many are under the top (the rest are not heard).
int resonatorPartials(const float* settings, float* hz, int most);
// CROSS's join, for the FX screen's picture: from its four settings, what a sample of the sound (-1 to 1) and of
// the tone (-1 to 1) come out as, by the engine's own sums (no gate, no four times the rate).
float crossJoined(const float* settings, float sound, float tone);
// The box that draws an effect's second meter (Effect::secondMeter), or -1: MASTER's limiter, on its LOUD box.
int effectSecondMeterParam(EffectKind kind);
constexpr float kMeterFullDb = 24.f; // what fills the box's width

// ---- families and types ----
// The family's name: "DELAY" for DELAY and for TAPE; "NONE" for NONE.
const char* effectFamily(EffectKind kind);
// What the type is called: "TAPE", "CLEAN", "FILTER"; "" for NONE.
const char* effectTypeName(EffectKind kind);
// The type as it is written beside its family ("DELAY TAPE", "MOD CHORUS"):
// "" where it is the family's own word (FILTER's FILTER, DRIVE's DRIVE).
const char* effectTypeShown(EffectKind kind);
// The types of an effect's family, in the list's order. One: there is no TYPE to change.
int effectTypes(EffectKind kind);
EffectKind effectTypeAt(EffectKind kind, int index); // None off either end
int effectTypeIndex(EffectKind kind);                // which of them this one is
// Whether the list a player picks from names the family's types on its line
// (DELAY: clean, tape, ping; MOD: chorus), or says its words: its types are
// named when there is more than one, or when the one is not called by the
// family's own word. Since RING joined CRUSH every family names its types.
bool effectFamilyNamesTypes(EffectKind kind);
// The list a player picks from: one line a family, place 0 NONE. `bus` 0 or 1
// gives a bus's own short list (NONE and the one family it may hold); anything
// else the whole list. familyAt gives the family's first type; familyPlace
// takes any of its types (0 for one that is not in the list asked for).
int familyListSize(int bus = -1);
EffectKind familyAt(int place, int bus = -1);
int familyPlace(EffectKind kind, int bus = -1);
// A family in a few plain words, its first type's `says`: "fewer bits"; "nothing here" for NONE.
void effectFamilySays(EffectKind kind, char* out, int size);

// Changing TYPE keeps the settings the two types share BY NAME (TIME,
// FEEDBACK, MIX...), as values that READ the same where their scales differ:
// TAPE's FEEDBACK goes to 120% and DELAY's to 100%, and 48% stays 48%.
// Which of `from`'s settings a setting of `to` is carried from; -1: none (it starts at its default).
int effectCarryFrom(EffectKind from, EffectKind to, int toIndex);
// What that setting is in `to`, for `value` in `from`: the value that reads the
// same, or the nearest there is (a choice the other does not have: the nearest
// by `amount`). For a pair that is not carried, `to`'s default.
float effectCarryValue(EffectKind from, int fromIndex, EffectKind to, int toIndex, float value);
// All of them at once. `now` gets kEffectParams values: carried, or the default (on a bus, LEVEL's is full).
void effectCarry(EffectKind from, EffectKind to, const float* was, bool onBus, float* now);

// Which send bus an effect may sit on, by its family: 0 (ECHO) for a DELAY, 1
// (SPACE) for a REVERB, -1 for anything else. A new delay or reverb is
// offered on its bus without being added anywhere.
int effectBus(EffectKind kind);
// The setting named MIX, which on a bus reads LEVEL; -1 if it has none.
int effectMixParam(EffectKind kind);
// A setting's usual value. On a bus, LEVEL (the MIX) starts at full: the
// tracks' send amounts say how much, so the bus gives all of it back.
float effectDefault(EffectKind kind, int index, bool onBus = false);
// The list a bus's player picks from: NONE (place 0), then the effects that
// may sit on that bus, in the order of the main list.
int busListSize(int bus);
EffectKind busEffectAt(int bus, int place); // None off either end
int busEffectPlace(int bus, EffectKind kind); // 0 for anything not in it

// A new one, prepared and set to its defaults. nullptr for None. Allocates:
// not for the audio thread.
std::unique_ptr<Effect> makeEffect(EffectKind kind, float sampleRate, float tempo);

// The filter's TYPE setting as one of five. They are in this order so that
// songs kept when there were three (low, band, high, a third of the range
// each) still open as what they were.
enum class FilterType { LowPass2, LowPass4, BandPass, Dj, HighPass };
inline FilterType filterType(float v) {
    const int i = static_cast<int>((v < 0.f ? 0.f : v) * 5.f);
    return static_cast<FilterType>(i > 4 ? 4 : i);
}
// The DJ filter is one knob for two filters: below the middle it closes down
// from the top (a low-pass), above the middle it clears out the bottom (a
// high-pass), and in the middle it does nothing at all. This says which,
// and where: -1 low-pass, 0 nothing, +1 high-pass; `hz` is the corner.
int djFilter(float cutoffSetting, float& hz);

// The delay's TIME setting as a number of steps (sixteenth notes).
int delaySteps(float time);

} // namespace apotheca
