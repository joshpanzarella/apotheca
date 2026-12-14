// WEAVE (docs/plans/weave-plan.md), the engine part: the rule header, the 24 models through the key, the house's
// rules (blocks, sleep, dice, threads, another rate, no allocation, NaN) and the engine.
//
// The models are the macro oscillator's own code; what is tested here is WEAVE's voice round them, and that each
// model sounds, in tune, under the house's rules. A green test says the code does what the plan chose. NOBODY HAS
// HEARD ANY OF IT.
//
//   weave_test                  all of them
//   weave_test testRule ...     just those
//   weave_test --measure        the figures (every model's level and cost)

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <memory>
#include <new>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "apotheca/denormals.hpp"
#include "apotheca/engine.hpp"
#include "apotheca/weave.hpp"
#include "apotheca/weave_rule.hpp"
#include "measure.hpp"

using namespace apotheca;
using namespace apotheca::weave;

// ---- counted new: nothing on the audio thread allocates -------------------------------------------

#pragma GCC diagnostic ignored "-Wfree-nonheap-object"
static long gNews = 0;
static void* countedNew(std::size_t size) {
    ++gNews;
    void* p = std::malloc(size ? size : 1);
    if (!p) throw std::bad_alloc();
    return p;
}
void* operator new(std::size_t size) { return countedNew(size); }
void* operator new[](std::size_t size) { return countedNew(size); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

static int failures = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);    \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

static bool gPrint = false; // --measure: say the figures

using Settings = std::initializer_list<std::pair<int, int>>;
static std::unique_ptr<Weave> synth(Settings settings, float rate = 48000.f) {
    std::unique_ptr<Weave> w(new Weave);
    w->prepare(rate);
    for (const auto& s : settings) w->setSetting(s.first, s.second);
    return w;
}
// `frames` of it, in blocks of `block`; the left side (and the right, if asked).
static std::vector<float> play(Weave& w, int frames, std::vector<float>* right = nullptr, int block = 256) {
    std::vector<float> l(static_cast<std::size_t>(frames)), r(static_cast<std::size_t>(frames));
    for (int at = 0; at < frames; at += block) {
        const int n = std::min(block, frames - at);
        w.render(l.data() + at, r.data() + at, n);
    }
    if (right) *right = r;
    return l;
}
static bool finite(const std::vector<float>& v) {
    for (float x : v)
        if (!(x == x) || std::fabs(x) > 1e6f) return false;
    return true;
}

// ---- the rule -----------------------------------------------------------------------------------

static void testRule() {
    CHECK(kSettings == 19 && kSettingRoom >= kSettings && kMacros == 8 && kModels == 24);
    CHECK(ModelSetting == 0 && Level == 17 && Velocity == 18);
    for (int id = 0; id < kSettings; ++id) {
        CHECK(settingMin(id) <= settingUsual(id) && settingUsual(id) <= settingMax(id));
        CHECK(settingHeld(id, -1000) == settingMin(id) && settingHeld(id, 1000) == settingMax(id));
    }
    CHECK(settingIsChoice(ModelSetting) && settingIsChoice(Amp) && settingIsChoice(Voices) && !settingIsChoice(weave::Harmonics));
    // Every model has a name of its own, a few words, and one of the module's engines, each once.
    std::set<std::string> names;
    std::set<int> engines;
    for (int m = 0; m < kModels; ++m) {
        names.insert(modelName(m));
        engines.insert(moduleEngine(m));
        CHECK(std::strlen(modelSays(m)) > 0);
        CHECK(std::strlen(modelName(m)) <= 9); // (a choice's reading in a box)
    }
    CHECK(names.size() == 24 && engines.size() == 24 && *engines.begin() == 0 && *engines.rbegin() == 23);
    CHECK(moduleEngine(Analog) == 8 && moduleEngine(Filtered) == 0 && moduleEngine(HiHat) == 23 && moduleEngine(Chiptune) == 7);
    // The macros: eight settings, none a choice but MODEL, which reads as a model.
    std::set<int> aimed;
    for (int m = 0; m < kMacros; ++m) aimed.insert(macroSetting(m));
    CHECK(aimed.size() == 8 && macroSetting(MacroModel) == ModelSetting);
    CHECK(modelBent(Chords, 0.5f) == Chords && modelBent(Chords, 0.f) == 0 && modelBent(Chords, 1.f) == kModels - 1);
    CHECK(modelBent(Analog, 0.25f) == 0 && modelBent(HiHat, 0.75f) == 19); // (15 + 8 x 0.5 = 19)
    // The readings of HARMONICS that name a step.
    char text[32];
    CHECK(harmonicsNamed(Chords, 0, text, 32) && std::string(text) == "OCTAVE");
    CHECK(harmonicsNamed(Chords, 40, text, 32) && std::string(text) == "MINOR 7");
    CHECK(harmonicsNamed(Ensemble, 98, text, 32) && std::string(text) == "MAJOR");
    CHECK(harmonicsNamed(Chiptune, 100, text, 32) && std::string(text) == "MAJOR");
    CHECK(harmonicsNamed(SixOpA, 0, text, 32) && std::string(text) == "PATCH 1");
    CHECK(harmonicsNamed(SixOpC, 100, text, 32) && std::string(text) == "PATCH 32");
    CHECK(patchOf(20) == 6 && patchOf(57) == 18 && patchOf(5) == 1 && patchOf(78) == 25 && patchOf(90) == 29);
    CHECK(harmonicsNamed(Speech, 0, text, 32) && std::string(text) == "FORMANT");
    CHECK(harmonicsNamed(Speech, 50, text, 32) && std::string(text) == "ROBOT");
    CHECK(harmonicsNamed(Speech, 100, text, 32) && std::string(text) == "LPC");
    CHECK(!harmonicsNamed(Analog, 50, text, 32) && !harmonicsNamed(Terrain, 50, text, 32));
    // Every chord step's edge: just under it, the step before.
    for (int c = 1; c < kChords; ++c) {
        const int v = static_cast<int>(std::ceil(c * 100.0 / (1.02 * kChords)));
        CHECK(chordOf(v) == c && chordOf(v - 1) == c - 1);
    }
}

// The presets: every one held to the rule, names their own, every model in at least one.
static void testPresets() {
    CHECK(Weave::presetCount() >= 32);
    std::set<std::string> names;
    std::set<int> models;
    for (int i = 0; i < Weave::presetCount(); ++i) {
        names.insert(Weave::presetName(i));
        CHECK(std::strlen(Weave::presetCategory(i)) > 0);
        const WeavePatch p = Weave::presetPatch(i);
        for (int id = 0; id < kSettings; ++id) CHECK(settingHeld(id, p.value[id]) == p.value[id]);
        for (int id = kSettings; id < kSettingRoom; ++id) CHECK(p.value[id] == 0);
        models.insert(p.value[ModelSetting]);
    }
    CHECK(static_cast<int>(names.size()) == Weave::presetCount());
    CHECK(models.size() == static_cast<std::size_t>(kModels)); // (a start in every model)
    const WeavePatch first = Weave::presetPatch(0);
    for (int id = 0; id < kSettings; ++id) CHECK(first.value[id] == settingUsual(id));
    if (gPrint) std::printf("  presets: %d, models in them: %zu of 24\n", Weave::presetCount(), models.size());
}

// ---- every model sounds -------------------------------------------------------------------------

// Each of the 24 under PING, GATE and DRONE: a held note sounds, nothing is not a number, nothing goes past the
// key's full scale, and once let go it goes quiet and the key is free.
static void testEveryModelSounds() {
    for (int m = 0; m < kModels; ++m)
        for (int amp = 0; amp < kAmps; ++amp) {
            auto w = synth({{ModelSetting, m}, {Amp, amp}, {Decay, 30}, {Release, 10}});
            w->noteOn(60, 1.f);
            std::vector<float> right;
            const std::vector<float> held = play(*w, 24000, &right);
            const double rms = std::max(rmsOf(held), rmsOf(right));
            CHECK(finite(held) && finite(right));
            CHECK(peakOf(held) <= kOutputGain * 1.0001f && peakOf(right) <= kOutputGain * 1.0001f);
            if (!(rms > 1e-4)) std::printf("  silent: %s %s, rms %g\n", modelName(m), ampName(amp), rms);
            CHECK(rms > 1e-4); // (-80 dB of the full scale's 0.13: something is heard)
            w->noteOff(60);
            play(*w, 48000 * 16); // (6-OP A's patch 16 lets go over 11 s; MODAL at MORPH 50 rings 6 s)
            if (w->keysSounding() != 0) std::printf("  still sounding: %s %s\n", modelName(m), ampName(amp));
            CHECK(w->keysSounding() == 0);
            if (gPrint) std::printf("  %-9s %-5s rms %.4f peak %.4f\n", modelName(m), ampName(amp), rms, std::max(peakOf(held), peakOf(right)));
        }
}

// ---- from the top ----------------------------------------------------------------------------

// A song played again from the top plays the same: once every key is let go and faded, a WEAVE is as one just made,
// on every model (an engine's own Reset leaves its oscillators and dice where they were: each fresh key makes its
// model again).
static std::vector<float> busyLine(Weave& w) {
    std::vector<float> out, part;
    auto add = [&](int frames) { part = play(w, frames); out.insert(out.end(), part.begin(), part.end()); };
    w.noteOn(60, 1.f);
    add(6000);
    w.noteOn(64, 0.6f);
    add(6000);
    w.noteOff(60);
    w.noteOn(67, 0.9f);
    add(12000);
    w.noteOff(64);
    w.noteOff(67);
    add(6000);
    return out;
}
static void testPlayFromTheTop() {
    for (int m = 0; m < kModels; ++m)
        for (int amp : {int(kAmpPing), int(kAmpGate)}) {
            const Settings sets = {{ModelSetting, m}, {Amp, amp}, {Decay, 40}};
            auto a = synth(sets), fresh = synth(sets);
            busyLine(*a);
            a->allNotesOff();
            play(*a, 480);
            CHECK(a->keysSounding() == 0);
            const bool same = busyLine(*a) == busyLine(*fresh);
            if (!same) std::printf("  not the same again: %s %s\n", modelName(m), ampName(amp));
            CHECK(same);
        }
}

// ---- pitch ------------------------------------------------------------------------------------

// The module's FM at TIMBRE 0 is a sine at the key: A4 is 440 Hz to a hair (the module's 47,872 Hz correction is
// gone: CHANGES.md), and OCTAVE and TUNE move it as they say. At another engine rate too.
static void testPitch() {
    for (float rate : {48000.f, 44100.f}) {
        auto w = synth({{ModelSetting, Fm}, {Amp, kAmpDrone}, {Timbre, 0}, {weave::Morph, 50}}, rate);
        w->noteOn(69, 1.f);
        const std::vector<float> a = play(*w, static_cast<int>(rate));
        const double cents = centsOff(a, 440.0, 0.2, 60.0, 32.0, rate);
        if (gPrint) std::printf("  A4 at %.0f Hz: %+.3f cents\n", static_cast<double>(rate), cents);
        CHECK(std::fabs(cents) < 0.5);
    }
    auto w = synth({{ModelSetting, Fm}, {Amp, kAmpDrone}, {Timbre, 0}, {Octave, 1}, {Tune, 100}});
    w->noteOn(57, 1.f); // A3, an octave and a semitone up: A#4
    const std::vector<float> b = play(*w, 48000);
    CHECK(std::fabs(centsOff(b, 440.0 * std::pow(2.0, 1.0 / 12.0), 0.2)) < 0.5);
}

// GLIDE slides the key's pitch from the key before to its own.
static void testGlide() {
    auto w = synth({{ModelSetting, Fm}, {Amp, kAmpDrone}, {Timbre, 0}});
    w->noteOnFrom(69, 1.f, 57, 0.5f);
    const std::vector<float> v = play(*w, 48000);
    const double early = pitchOf(v, 480, 2400), late = pitchOf(v, 30000, 46000);
    CHECK(early > 215.0 && early < 240.0); // (near 220, a little up already)
    CHECK(std::fabs(late - 440.0) < 1.0);
}

// ---- the keys ---------------------------------------------------------------------------------

// POLY holds six; a seventh steals the oldest after its fade. MONO holds one, struck again by every note.
static void testKeys() {
    auto w = synth({{Amp, kAmpGate}});
    for (int k = 0; k < 6; ++k) w->noteOn(60 + k, 1.f);
    play(*w, 2400);
    CHECK(w->keysSounding() == 6);
    w->noteOn(70, 1.f);
    CHECK(w->sounding(70));
    play(*w, 2400);
    CHECK(w->sounding(70) && !w->sounding(60) && w->keysSounding() == 6);
    // The same key struck again takes its own slot.
    w->noteOn(61, 1.f);
    play(*w, 480);
    CHECK(w->keysSounding() == 6 && w->sounding(61));

    auto m = synth({{Voices, kMono}, {Amp, kAmpGate}});
    m->noteOn(60, 1.f);
    play(*m, 480);
    m->noteOn(64, 1.f);
    play(*m, 480);
    CHECK(m->keysSounding() == 1 && m->sounding(64) && !m->sounding(60));
    m->noteOff(60); // (not the key it plays: nothing)
    play(*m, 4800);
    CHECK(m->sounding(64));
    // POLY to MONO: the keys past the first fade out.
    auto p = synth({{Amp, kAmpGate}});
    for (int k = 0; k < 4; ++k) p->noteOn(60 + k, 1.f);
    play(*p, 480);
    p->setSetting(Voices, kMono);
    play(*p, 4800);
    CHECK(p->keysSounding() == 1);
}

// A key takes its model when struck; one sounding keeps its own. MODEL's macro bends the next strike's.
static void testModelAtStrike() {
    auto w = synth({{ModelSetting, Chords}, {Amp, kAmpGate}});
    w->noteOn(60, 1.f);
    play(*w, 480);
    CHECK(w->modelOf(60) == Chords);
    w->setSetting(ModelSetting, Swarm);
    play(*w, 480);
    CHECK(w->modelOf(60) == Chords);
    w->noteOn(62, 1.f);
    play(*w, 480);
    CHECK(w->modelOf(62) == Swarm && w->modelOf(60) == Chords);
    w->setMacro(MacroModel, 1.f);
    w->noteOn(64, 1.f);
    play(*w, 480);
    CHECK(w->modelOf(64) == Chiptune);
    w->setMacro(MacroModel, 0.f);
    w->noteOn(64, 1.f); // (struck again: its slot takes the new model)
    play(*w, 480);
    CHECK(w->modelOf(64) == Analog && w->modelOf(62) == Swarm);
}

// PING: the gate rings out by itself, held or not, and the key is then free. GATE: the sound holds as long as the
// key. DRONE: a model's continuous voice (a bowed string), until let go.
static void testAmp() {
    auto ping = synth({{Amp, kAmpPing}, {Decay, 20}});
    ping->noteOn(60, 1.f);
    const std::vector<float> p = play(*ping, 48000 * 2);
    CHECK(rmsOf(p, 0, 4800) > 20.0 * rmsOf(p, 72000, 96000));
    CHECK(ping->keysSounding() == 0); // (rung out while still held)

    auto gate = synth({{Amp, kAmpGate}, {Decay, 20}});
    gate->noteOn(60, 1.f);
    const std::vector<float> g = play(*gate, 48000 * 2);
    CHECK(rmsOf(g, 72000, 96000) > 0.5 * rmsOf(g, 4800, 24000));
    CHECK(gate->keysSounding() == 1);
    gate->noteOff(60);
    play(*gate, 48000 * 2);
    CHECK(gate->keysSounding() == 0);

    auto drone = synth({{ModelSetting, String}, {Amp, kAmpDrone}});
    drone->noteOn(48, 1.f);
    const std::vector<float> d = play(*drone, 48000 * 3);
    CHECK(rmsOf(d, 120000, 144000) > 0.3 * rmsOf(d, 24000, 48000));
    drone->noteOff(48);
    play(*drone, 48000 * 3);
    CHECK(drone->keysSounding() == 0);
}

// VELOCITY: at 100 a note's velocity is its level (the gated models) and its accent (the drums); at 0 every note is
// the module's own (accent 0.8, full level).
static void testVelocity() {
    for (int model : {Analog, Kick}) {
        double loud[2] = {}, soft[2] = {};
        for (int amount : {100, 0}) {
            auto a = synth({{ModelSetting, model}, {Velocity, amount}});
            auto b = synth({{ModelSetting, model}, {Velocity, amount}});
            a->noteOn(48, 1.f);
            b->noteOn(48, 0.3f);
            loud[amount ? 0 : 1] = rmsOf(play(*a, 9600));
            soft[amount ? 0 : 1] = rmsOf(play(*b, 9600));
        }
        CHECK(soft[0] < 0.7 * loud[0]);
        CHECK(std::fabs(soft[1] - loud[1]) < 1e-9);
        if (gPrint) std::printf("  velocity 0.3 against 1 (%s): %.1f dB\n", modelName(model), dB(soft[0] / loud[0]));
    }
}

// WIDTH 0: both sides the same. WIDTH 100: OUT left, AUX right (CHORDS' AUX is its root alone).
static void testWidth() {
    std::vector<float> r;
    auto narrow = synth({{ModelSetting, Chords}, {Amp, kAmpGate}});
    narrow->noteOn(60, 1.f);
    const std::vector<float> l = play(*narrow, 9600, &r);
    CHECK(l == r);
    auto wide = synth({{ModelSetting, Chords}, {Amp, kAmpGate}, {Width, 100}});
    wide->noteOn(60, 1.f);
    const std::vector<float> wl = play(*wide, 9600, &r);
    CHECK(rmsOf(wl) > 0.0 && rmsOf(r) > 0.0 && rmsOf(wl, 0, 9600) != rmsOf(r, 0, 9600));
    // AUX 100, WIDTH 0: both sides AUX: what WIDTH 100 put on the right.
    auto aux = synth({{ModelSetting, Chords}, {Amp, kAmpGate}, {Aux, 100}});
    aux->noteOn(60, 1.f);
    std::vector<float> ar;
    const std::vector<float> al = play(*aux, 9600, &ar);
    CHECK(al == ar && al == r);
}

// ---- the house's rules --------------------------------------------------------------------------

// A line of notes, knobs turned and macros moved, the same to the bit in blocks of 1, 7, 12, 100, 256 and 1000.
static std::vector<float> scripted(int block, float rate = 48000.f) {
    auto w = synth({{ModelSetting, weave::Noise}, {Amp, kAmpGate}}, rate);
    std::vector<float> all;
    const int moments[] = {0, 1000, 5000, 7777, 12000, 20000, 30001};
    int at = 0;
    for (int i = 0; i < 7; ++i) {
        const int until = moments[i];
        if (until > at) {
            const std::vector<float> part = play(*w, until - at, nullptr, block);
            all.insert(all.end(), part.begin(), part.end());
            at = until;
        }
        switch (i) {
        case 0: w->noteSeed(11), w->noteOn(60, 0.9f); break;
        case 1: w->setSetting(Timbre, 80), w->setMacro(MacroHarmonics, 0.9f); break;
        case 2: w->noteSeed(12), w->noteOn(67, 0.7f), w->setSetting(ModelSetting, String); break;
        case 3: w->noteOff(60), w->setMacro(MacroMorph, 0.1f); break;
        case 4: w->noteSeed(13), w->noteOn(72, 1.f), w->setSetting(Amp, kAmpPing); break;
        case 5: w->noteOff(67), w->noteOff(72), w->setSetting(Width, 60); break;
        default: break;
        }
    }
    const std::vector<float> tail = play(*w, 48000, nullptr, block);
    all.insert(all.end(), tail.begin(), tail.end());
    return all;
}
static void testBlocks() {
    const std::vector<float> one = scripted(1);
    CHECK(rmsOf(one) > 1e-4);
    for (int block : {7, 12, 100, 256, 1000}) CHECK(scripted(block) == one);
    const std::vector<float> slow = scripted(1, 44100.f), fast = scripted(333, 44100.f);
    CHECK(slow == fast);
}

// Asleep: nothing sounding, exact zeros, no work. Woken, it plays as one that never slept from the same moment.
static void testSleep() {
    auto w = synth({{Decay, 10}});
    w->noteOn(60, 1.f);
    play(*w, 48000);
    CHECK(w->keysSounding() == 0);
    const long done = w->samplesRendered();
    const std::vector<float> rest = play(*w, 48000);
    CHECK(w->samplesRendered() == done);
    bool zeros = true;
    for (float x : rest) zeros = zeros && x == 0.f && !std::signbit(x);
    CHECK(zeros);
}

// The dice: a seed handed over decides a key's noise; the same seed the same sound, another another. Two WEAVEs on
// two threads at once each sound as alone (the random state is a thread's, set by the key: CHANGES.md).
static std::vector<float> seeded(std::uint32_t seed) {
    auto w = synth({{ModelSetting, Particle}, {Amp, kAmpGate}});
    w->noteSeed(seed);
    w->noteOn(60, 1.f);
    return play(*w, 24000);
}
static void testDice() {
    const std::vector<float> a = seeded(1), b = seeded(1), c = seeded(2);
    CHECK(a == b && a != c);
    std::vector<float> onA, onB;
    std::thread t1([&onA] {
        for (int i = 0; i < 3; ++i) onA = seeded(1);
    });
    std::thread t2([&onB] {
        for (int i = 0; i < 3; ++i) onB = seeded(2);
    });
    t1.join();
    t2.join();
    CHECK(onA == a && onB == c);
    // A WEAVE made after others is the same as the first made (each key's start is its own).
    std::vector<std::unique_ptr<Weave>> others;
    for (int i = 0; i < 3; ++i) others.push_back(synth({}));
    CHECK(seeded(1) == a);
}

// Nothing allocates once made: notes, knobs, macros, every model, the steal, render.
static void testNoAllocation() {
    auto w = synth({});
    play(*w, 480);
    const long before = gNews;
    for (int m = 0; m < kModels; ++m) {
        w->setSetting(ModelSetting, m);
        w->setMacro(m % kMacros, 0.3f);
        for (int k = 0; k < 7; ++k) w->noteOn(48 + k * 5, 0.8f);
        float l[256], r[256];
        w->render(l, r, 256);
        w->noteOff(48);
        w->render(l, r, 256);
    }
    w->allNotesOff();
    float l[256], r[256];
    w->render(l, r, 256);
    CHECK(gNews == before);
}

// A macro that is not a number is held; a setting past its ends is held to them.
static void testNaN() {
    auto w = synth({});
    w->setMacro(MacroTimbre, std::nanf(""));
    CHECK(w->macroNow(MacroTimbre) == 0.5f);
    w->setSetting(weave::Harmonics, 1000);
    w->setSetting(ModelSetting, -4);
    w->noteOn(60, 1.f);
    play(*w, 4800);
    CHECK(w->settingNow(weave::Harmonics) == 100.f && w->modelOf(60) == 0);
    w->setMacro(MacroHarmonics, 2.f);
    play(*w, 600); // (a macro's line: 512 samples)
    CHECK(w->macroNow(MacroHarmonics) == 1.f);
}

// A macro's MOD is a line over 512 samples, a block at a time; a setting turned slides in.
static void testSlides() {
    auto w = synth({{Amp, kAmpGate}});
    w->noteOn(60, 1.f);
    play(*w, 480);
    w->setMacro(MacroTimbre, 1.f);
    play(*w, 252); // (21 blocks: 252 of 512)
    const float half = w->macroNow(MacroTimbre);
    CHECK(half > 0.7f && half < 0.8f);
    play(*w, 480);
    CHECK(w->macroNow(MacroTimbre) == 1.f);
    w->setSetting(weave::Morph, 100);
    play(*w, 12);
    CHECK(w->settingNow(weave::Morph) > 50.f && w->settingNow(weave::Morph) < 100.f);
    play(*w, 4800);
    CHECK(w->settingNow(weave::Morph) == 100.f);
}

// Six keys struck at once at velocity 1 stay under the master's soft ceiling in every preset; the cost of each.
static void testLevel() {
    float most = 0.f;
    for (int i = 0; i < Weave::presetCount(); ++i) {
        std::unique_ptr<Weave> w(new Weave);
        w->prepare(48000.f);
        w->selectPreset(i);
        for (int k = 0; k < kKeys; ++k) w->noteOn(48 + 7 * k, 1.f);
        std::vector<float> r;
        const std::vector<float> l = play(*w, 48000, &r);
        const float peak = std::max(peakOf(l), peakOf(r));
        most = std::max(most, peak);
        CHECK(peak < 0.8f);
        if (gPrint) std::printf("  %-15s six keys: peak %.3f, rms %.4f\n", Weave::presetName(i), peak, std::max(rmsOf(l), rmsOf(r)));
    }
    if (gPrint) std::printf("  the most of any preset: %.3f\n", most);
}

// Through the engine: notes from the song, Play, Stop, Play again: the same to the bit (the dice from takeSeed).
static Command noteAt(int slot, int stepIndex, int pitch, float length, float velocity = 0.9f) {
    Command c;
    c.type = Command::SetNote;
    c.track = 1;
    c.a = slot;
    c.b = stepIndex;
    c.value = velocity;
    c.c = pitch;
    c.d = static_cast<int>(length);
    c.extra = length - static_cast<float>(c.d);
    return c;
}
static void testThroughTheEngine() {
    std::unique_ptr<Engine> engine(new Engine);
    CHECK(engine->addSynthTrack(1, SynthKind::Weave));
    Command set;
    set.type = Command::SetSetting, set.track = 1, set.a = ModelSetting, set.b = Particle;
    engine->send(set);
    engine->send(noteAt(0, 0, 60, 1.f));
    engine->send(noteAt(1, 2, 64, 2.f));
    engine->send(noteAt(2, 4, 67, 1.f));
    Command p;
    p.type = Command::Play;
    engine->send(p);
    std::vector<float> first(2 * 48000), second(2 * 48000);
    engine->render(first.data(), 48000);
    CHECK(rmsOf(first) > 1e-4);
    Command s;
    s.type = Command::Stop;
    engine->send(s);
    std::vector<float> rest(2 * 48000 * 4);
    engine->render(rest.data(), 48000 * 4);
    engine->send(p);
    engine->render(second.data(), 48000);
    CHECK(first == second);
    const Weave* w = dynamic_cast<const Weave*>(engine->synthForTests(1));
    CHECK(w != nullptr);
}

// What a key costs, model by model (a note every 0.1 s, PING, at the desk), with flush-to-zero as the engine runs.
static void measureCost() {
    FlushDenormals flush;
    double total = 0.0;
    for (int m = 0; m < kModels; ++m) {
        auto w = synth({{ModelSetting, m}});
        std::vector<float> l(240), r(240);
        double best = 1e9;
        for (int run = 0; run < 3; ++run) {
            const auto t0 = std::chrono::steady_clock::now();
            for (int n = 0; n < 50; ++n) { // 5 s
                w->noteOn(48 + (n * 5) % 24, 0.9f);
                for (int b = 0; b < 20; ++b) w->render(l.data(), r.data(), 240);
                w->noteOff(48 + (n * 5) % 24);
            }
            best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 5.0);
        }
        total += best;
        std::printf("  %-9s %.2f%% of a desk core (keys %d at the end)\n", modelName(m), 100.0 * best, w->keysSounding());
    }
    std::printf("  mean %.2f%%\n", 100.0 * total / kModels);
}

struct Named {
    const char* name;
    void (*run)();
};

int main(int argc, char** argv) {
    const Named tests[] = {
        {"testRule", testRule},
        {"testPresets", testPresets},
        {"testEveryModelSounds", testEveryModelSounds}, {"testPlayFromTheTop", testPlayFromTheTop},
        {"testPitch", testPitch},
        {"testGlide", testGlide},
        {"testKeys", testKeys},
        {"testModelAtStrike", testModelAtStrike},
        {"testAmp", testAmp},
        {"testVelocity", testVelocity},
        {"testWidth", testWidth},
        {"testBlocks", testBlocks},
        {"testSleep", testSleep},
        {"testDice", testDice},
        {"testNoAllocation", testNoAllocation},
        {"testNaN", testNaN},
        {"testSlides", testSlides},
        {"testLevel", testLevel},
        {"testThroughTheEngine", testThroughTheEngine},
    };
    std::vector<std::string> only;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--measure") gPrint = true;
        else only.push_back(a);
    }
    for (const Named& t : tests) {
        if (!only.empty() && std::find(only.begin(), only.end(), t.name) == only.end()) continue;
        t.run();
    }
    if (gPrint && only.empty()) measureCost();
    if (failures) {
        std::printf("weave_test: %d FAILED\n", failures);
        return 1;
    }
    std::printf("weave_test: all passed\n");
    return 0;
}
