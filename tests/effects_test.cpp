// Effects tests: the test bench every effect is measured on.
//
// 1. THE PINNED SOUND. The five effects old songs use (FILTER, DRIVE, DELAY,
//    REVERB, CRUSH) are held to the exact samples they made on 2026-11-11,
//    before the effects were split into one file each. Each case below is a
//    fixed input through one effect at fixed settings, and the number beside
//    it is a checksum of every bit of the output. A change to any of the five
//    that moves one sample by one bit fails here. That is the proof that an
//    old song sounds the same. (Since 2026-12-01 the pin is lifted, owner: a
//    sound changed on purpose has its numbers remade with --print. ROOM's five
//    were remade then, when it was rebuilt, and HALL's three were added. FILTER's sixteen, DRIVE's six, and
//    "delay, moving" and "crush, moving" were remade later that day, when they were rebuilt to glide:
//    docs/plans/drive-quality.md. DELAY and CRUSH at rest are the same to the bit as on 2026-11-11.)
//
//    The numbers are only exact where the maths library is the one they were
//    made with (tanh, pow, exp, tan and sin differ in the last bit between
//    machines). The test checks that first (`mathsPrint`). Where it differs,
//    each case is held to its loudness and its peak instead, within a
//    thousandth, and the test says so.
//
//    To make the numbers again (only ever from code known to be right):
//        ./build/effects_test --print
//
// 2. THE TABLE: every effect's row says what the rest of the program needs.
//
// 3. THE TOOLS every later effect is measured with, each used here on the
//    old five so that the tools themselves are tested and today's numbers
//    are written down:
//      impulseOf / rt60 / tailSeconds / echoesIn   a reverb's tail
//      echoAt / echoGain                           a delay's times and feedback
//      levelAt                                     level in and out at a frequency
//      harmonicsOf                                 a waveshaper's harmonics and its aliasing
//      largestJump / sweepJump / swapJump          "no click" on a turn and on a swap
//      effectsSong / swapSong                      the same on 0, 1, 2 and 3 helper threads
//    ./build/effects_test --measure prints the numbers the comments quote.
//    The tools that read a run of samples and know no Effect (level, spectrum,
//    pitch, checksum, no click) are in tests/measure.hpp, shared with the
//    synths' tests; the ones above that drive an Effect stay here.
//
// 4. FLUSH-TO-ZERO and 5. THE FADE when an effect is swapped.
//
// No framework: each CHECK prints its line on failure and the program exits
// non-zero if any failed.

#include <algorithm>
#include <atomic>
#include <cfenv>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "apotheca/denormals.hpp"
#include "apotheca/engine.hpp"
#include "apotheca/phone_only.hpp"

#include "../engine/src/fx/glide.hpp"    // Glide, by itself
#include "../engine/src/fx/halfband.hpp" // the 2x stage, measured by itself
#include "../engine/src/fx/most.hpp"     // SlidingMost, at the edge of its room
#include "../engine/src/fx/unit.hpp"     // makeSaturatePlain: SATURATE without it
#include "../engine/src/fx/echo.hpp"     // DELAY's newer types: TAPE's eight TIMEs
#include "../engine/src/fx/bend.hpp"     // FUZZ's side, its average by itself
#include "measure.hpp"                   // the shared measuring tools: level, spectrum, pitch, checksum

using namespace apotheca;

static int failures = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);    \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

// ---- tools: checksums ----------------------------------------------------------------------

// Which maths library this is, as a checksum of what it answers. The pinned
// numbers hold only where this matches the machine they were made on.
#if defined(__GNUC__)
__attribute__((noinline))
#endif
static float mulAdd(float a, float b, float c) { return a * b + c; } // one instruction on some machines, two on others: the answers differ
static std::uint64_t mathsPrint() {
    Sum sum;
    std::vector<float> got;
    for (int i = 0; i < 400; ++i) {
        const float x = 0.0173f * static_cast<float>(i) - 3.1f;
        got.push_back(std::tanh(x));
        got.push_back(std::pow(40.f, 0.0025f * static_cast<float>(i)));
        got.push_back(std::pow(2.f, x * 3.f));
        got.push_back(std::exp(-0.004f * static_cast<float>(i)));
        got.push_back(std::tan(0.0035f * static_cast<float>(i) + 0.001f));
        got.push_back(std::sin(x * 7.f));
        got.push_back(std::round(x * 100.f));
        got.push_back(mulAdd(x, 1.0000001f, -x));
    }
    sum.add(got);
    return sum.h;
}

// ---- tools: signals -------------------------------------------------------------------------

struct Stereo {
    std::vector<float> l, r;
    explicit Stereo(std::size_t frames = 0) : l(frames, 0.f), r(frames, 0.f) {}
    std::size_t frames() const { return l.size(); }
};

// Through an effect in the engine's own chunks of 64 frames, as a slot runs it.
// A drum is being played meanwhile, for the one effect that listens (DUCK;
// the rest are deaf to it): lane 1 is hit five times a second (at frame 0,
// 9600, ...) and lane 8 as often, half way between (4800, 14400, ...).
static const std::size_t kHitEvery = 9600;
static void through(Effect& effect, Stereo& io, std::size_t from = 0, std::size_t to = static_cast<std::size_t>(-1)) {
    if (to > io.frames()) to = io.frames();
    for (std::size_t at = from; at < to; at += kMaxBlock) {
        const std::size_t n = to - at < static_cast<std::size_t>(kMaxBlock) ? to - at : static_cast<std::size_t>(kMaxBlock);
        if (at % kHitEvery == 0) effect.drumHits(1u);
        if (at % kHitEvery == kHitEvery / 2) effect.drumHits(1u << 7);
        effect.process(io.l.data() + at, io.r.data() + at, static_cast<int>(n));
    }
}

// ---- 1. the pinned sound ------------------------------------------------------------------------

// What every pinned case is fed: two seconds. A click, then a burst of noise,
// then a sine sweeping up from 20 Hz to 12 kHz, then nothing, so that echoes
// and tails are in the checksum too. Left and right differ.
static Stereo pinInput(float rate) {
    const std::size_t frames = 96000;
    Stereo in(frames);
    in.l[0] = 0.9f;
    in.r[0] = -0.7f;
    Noise left(12345u), right(67890u);
    for (std::size_t i = 4800; i < 14400; ++i) {
        in.l[i] = 0.5f * left.next();
        in.r[i] = 0.5f * right.next();
    }
    double phase = 0.0;
    for (std::size_t i = 14400; i < 38400; ++i) {
        const double along = static_cast<double>(i - 14400) / 24000.0;
        const double hz = 20.0 * std::pow(600.0, along);
        phase += 6.283185307179586 * hz / rate;
        in.l[i] = 0.6f * static_cast<float>(std::sin(phase));
        in.r[i] = 0.6f * static_cast<float>(std::sin(phase + 1.0));
    }
    return in;
}

struct PinCase {
    const char* name;
    EffectKind kind;
    float rate, tempo;
    float p[kEffectParams]; // below 0: left at its default
    bool moving;            // the settings jump about every chunk, the tempo changes, and it is reset part way
    std::uint64_t sum;      // every bit of the output
    double rms;             // and, for a machine with other maths, how loud
    float peak;
};

static Stereo renderPin(const PinCase& c) {
    Stereo io = pinInput(c.rate);
    std::unique_ptr<Effect> effect = makeEffect(c.kind, c.rate, c.tempo);
    if (!effect) return Stereo();
    const int params = effectInfo(c.kind).params;
    for (int i = 0; i < params; ++i)
        if (c.p[i] >= 0.f) effect->setParam(i, c.p[i]);
    if (!c.moving) {
        through(*effect, io);
        return io;
    }
    const std::size_t chunks = io.frames() / kMaxBlock;
    for (std::size_t chunk = 0; chunk < chunks; ++chunk) {
        for (int i = 0; i < params; ++i)
            if (chunk % static_cast<std::size_t>(3 + i) == 0) effect->setParam(i, static_cast<float>((chunk * static_cast<std::size_t>(37 + 22 * i)) % 1000) / 999.f);
        if (chunk == 700) effect->setTempo(87.f);
        if (chunk == 1000) effect->reset();
        through(*effect, io, chunk * kMaxBlock, (chunk + 1) * kMaxBlock);
    }
    return io;
}

static const float D = -1.f; // "its default"
// name, effect, sample rate, tempo, settings, moving, then what it made on 2026-11-11. ROOM's five ("reverb, ...")
// were remade on 2026-12-01 when it was rebuilt on the 16-line engine, and HALL's three were added then
// (`--print`: the other 35 the same to the bit). FILTER's, DRIVE's and the moving DELAY's and CRUSH's were remade
// the same day when they were rebuilt (drive-quality.md; the other 19 the same to the bit). BLOOM's three and
// SHIMMER's three were added the same day, when they were moved onto the 16-line engine. ROOM's five and HALL's three
// were remade again the same day for the 20 Hz cut on the way in (the other 41 the same to the bit).
static const PinCase kPins[] = {
#include "effects_pins.inc"
};
static const int kPinCount = static_cast<int>(sizeof kPins / sizeof kPins[0]);
// mathsPrint() of the machine the numbers were made on.
static const std::uint64_t kPinMaths =
#include "effects_pins_maths.inc"
    ;

static const char* kindWord(EffectKind kind) {
    switch (kind) {
    case EffectKind::Filter: return "Filter";
    case EffectKind::Drive: return "Drive";
    case EffectKind::Delay: return "Delay";
    case EffectKind::Reverb: return "Reverb";
    case EffectKind::Crush: return "Crush";
    case EffectKind::Hall: return "Hall";
    case EffectKind::Bloom: return "Bloom";
    case EffectKind::Shimmer: return "Shimmer";
    default: return "None";
    }
}

static std::string settingWord(float v) {
    if (v < 0.f) return "D";
    char text[32];
    std::snprintf(text, sizeof text, "%.9gf", static_cast<double>(v));
    if (!std::strchr(text, '.') && !std::strchr(text, 'e')) { // "1f" is not a number in C++
        text[std::strlen(text) - 1] = 0;
        std::strcat(text, ".f");
    }
    return text;
}

// The table again, with the numbers this build makes. For effects_pins.inc.
static void printPins() {
    for (int i = 0; i < kPinCount; ++i) {
        const PinCase& c = kPins[i];
        const Stereo out = renderPin(c);
        Sum sum;
        sum.add(out.l);
        sum.add(out.r);
        std::vector<float> both(out.l);
        both.insert(both.end(), out.r.begin(), out.r.end());
        std::printf("    {\"%s\", EffectKind::%s, %.0f.f, %.0f.f, {%s, %s, %s, %s}, %s, 0x%016llxull, %.9g, %.9gf},\n", c.name, kindWord(c.kind), static_cast<double>(c.rate),
                    static_cast<double>(c.tempo), settingWord(c.p[0]).c_str(), settingWord(c.p[1]).c_str(), settingWord(c.p[2]).c_str(), settingWord(c.p[3]).c_str(),
                    c.moving ? "true" : "false", static_cast<unsigned long long>(sum.h), rmsOf(both), static_cast<double>(peakOf(both)));
    }
    std::printf("maths: 0x%016llxull\n", static_cast<unsigned long long>(mathsPrint()));
}

// Each of the five, at each of its pinned settings: the same to the last bit.
// Returns how many matched exactly.
static int checkPins(const char* when) {
    const bool sameMaths = mathsPrint() == kPinMaths;
    int exact = 0;
    int perKind[kEffectKinds] = {};
    for (int i = 0; i < kPinCount; ++i) {
        const PinCase& c = kPins[i];
        const Stereo out = renderPin(c);
        CHECK(out.frames() == 96000);
        if (out.frames() != 96000) continue;
        Sum sum;
        sum.add(out.l);
        sum.add(out.r);
        std::vector<float> both(out.l);
        both.insert(both.end(), out.r.begin(), out.r.end());
        const double rms = rmsOf(both);
        const float peak = peakOf(both);
        const bool same = sum.h == c.sum;
        exact += same ? 1 : 0;
        ++perKind[static_cast<int>(c.kind)];
        // Either way it is about as loud as it was: a second, coarser net.
        const bool close = std::fabs(rms - c.rms) <= 1e-3 * c.rms + 1e-9 && std::fabs(peak - c.peak) <= 1e-3f * c.peak + 1e-9f;
        if ((sameMaths && !same) || !close) {
            std::printf("FAIL pinned sound (%s): %s  sum %016llx, was %016llx; rms %.9g, was %.9g; peak %.9g, was %.9g\n", when, c.name, static_cast<unsigned long long>(sum.h),
                        static_cast<unsigned long long>(c.sum), rms, c.rms, static_cast<double>(peak), static_cast<double>(c.peak));
            ++failures;
        }
    }
    // Every one of the five is in the table, more than once.
    for (int k = 1; k <= static_cast<int>(EffectKind::Crush); ++k) CHECK(perKind[k] >= 4);
    if (!sameMaths)
        std::printf("NOTE pinned sound (%s): this machine's maths library differs from the one the numbers were made with, so the %d cases were held to their loudness and peak only "
                    "(%d still matched to the bit)\n",
                    when, kPinCount, exact);
    return exact;
}

static void testPinnedSound() {
    const int exact = checkPins("as built");
    if (mathsPrint() == kPinMaths) CHECK(exact == kPinCount);
    // The table itself: what a setting is called and where it starts is part of what a song stores.
    const EffectInfo& filter = effectInfo(EffectKind::Filter);
    CHECK(std::string(filter.name) == "FILTER" && filter.params == 4 && std::string(filter.paramNames[0]) == "CUTOFF" && std::string(filter.paramNames[1]) == "RESONANCE");
    CHECK(std::string(filter.paramNames[2]) == "TYPE" && std::string(filter.paramNames[3]) == "MIX");
    CHECK(filter.defaults[0] == 0.6f && filter.defaults[1] == 0.2f && filter.defaults[2] == 0.f && filter.defaults[3] == 1.f);
    const EffectInfo& drive = effectInfo(EffectKind::Drive);
    CHECK(std::string(drive.name) == "DRIVE" && drive.params == 4 && std::string(drive.paramNames[0]) == "DRIVE" && std::string(drive.paramNames[1]) == "TONE");
    CHECK(std::string(drive.paramNames[2]) == "MIX" && std::string(drive.paramNames[3]) == "OUTPUT");
    CHECK(drive.defaults[0] == 0.35f && drive.defaults[1] == 0.7f && drive.defaults[2] == 1.f && drive.defaults[3] == 0.5f);
    const EffectInfo& delay = effectInfo(EffectKind::Delay);
    CHECK(std::string(delay.name) == "DELAY" && delay.params == 4 && std::string(delay.paramNames[0]) == "TIME" && std::string(delay.paramNames[1]) == "FEEDBACK");
    CHECK(std::string(delay.paramNames[2]) == "TONE" && std::string(delay.paramNames[3]) == "MIX");
    CHECK(delay.defaults[0] == 0.5f && delay.defaults[1] == 0.45f && delay.defaults[2] == 0.6f && delay.defaults[3] == 0.35f);
    const EffectInfo& reverb = effectInfo(EffectKind::Reverb);
    CHECK(std::string(reverb.name) == "REVERB" && reverb.params == 3 && std::string(reverb.paramNames[0]) == "SIZE" && std::string(reverb.paramNames[1]) == "DAMPING");
    CHECK(std::string(reverb.paramNames[2]) == "MIX");
    CHECK(reverb.defaults[0] == 0.6f && reverb.defaults[1] == 0.5f && reverb.defaults[2] == 0.3f);
    const EffectInfo& crush = effectInfo(EffectKind::Crush);
    CHECK(std::string(crush.name) == "CRUSH" && crush.params == 3 && std::string(crush.paramNames[0]) == "BITS" && std::string(crush.paramNames[1]) == "RATE");
    CHECK(std::string(crush.paramNames[2]) == "MIX");
    CHECK(crush.defaults[0] == 0.5f && crush.defaults[1] == 0.3f && crush.defaults[2] == 1.f);
    // And their numbers, which songs in memory and commands use.
    CHECK(static_cast<int>(EffectKind::None) == 0 && static_cast<int>(EffectKind::Filter) == 1 && static_cast<int>(EffectKind::Drive) == 2);
    CHECK(static_cast<int>(EffectKind::Delay) == 3 && static_cast<int>(EffectKind::Reverb) == 4 && static_cast<int>(EffectKind::Crush) == 5);
    // The new ones' numbers were given out before they were built (6 TAPE, 7 HALL, 8 CHORUS, 9 COMP, 10 SATURATE, 11 DUCK).
    CHECK(static_cast<int>(EffectKind::Chorus) == 8 && static_cast<int>(EffectKind::Comp) == 9 && static_cast<int>(EffectKind::Saturate) == 10);
}

// ---- a whole song, with an effect in every slot ------------------------------------------------

static Command make(Command::Type type, int track = 0, int a = 0, int b = 0, float value = 0.f) {
    Command c;
    c.type = type;
    c.track = track;
    c.a = a;
    c.b = b;
    c.value = value;
    return c;
}

// Drums and three synths, all five effects on the tracks and two on the
// master, settings off their defaults, one effect setting automated. Three
// bars, asked for in blocks of odd sizes as a sound card might. Everything is
// in place and has had a moment before the song starts (as a bounce does it).
// `buses`: an effect on each send bus as a new song has, and nothing sent to
// them (sendSong() is the one whose sends sound).
static std::vector<float> effectsSong(int helpers, bool buses = false) {
    std::unique_ptr<Engine> engine(new Engine);
    engine->useWorkers(helpers);
    if (buses) {
        CHECK(engine->setEffect(kEchoBus, 0, EffectKind::Delay) && engine->setEffect(kSpaceBus, 0, EffectKind::Reverb));
        engine->send(make(Command::SetEffectParam, kSpaceBus, 0, 0, 0.9f));
    }
    const int step = 6000; // frames in one step at 120 BPM and 48 kHz
    for (int s = 0; s < kSteps; s += 2) engine->send(make(Command::SetStep, 0, s % 4 == 0 ? 0 : 6, s, 0.9f));
    const SynthKind kinds[3] = {SynthKind::Phazed, SynthKind::Fm6, SynthKind::Jx3p};
    for (int t = 1; t <= 3; ++t) {
        CHECK(engine->addSynthTrack(t, kinds[t - 1]));
        for (int n = 0; n < 4; ++n) {
            Command note = make(Command::SetNote, t, n, n * 4 + (t % 3), 0.7f);
            note.c = 40 + 5 * t + 3 * n;
            note.d = 3;
            engine->send(note);
        }
    }
    const EffectKind slots[4][2] = {{EffectKind::Filter, EffectKind::Crush}, {EffectKind::Drive, EffectKind::Delay}, {EffectKind::Reverb, EffectKind::Filter}, {EffectKind::Delay, EffectKind::Drive}};
    for (int t = 0; t < 4; ++t)
        for (int slot = 0; slot < 2; ++slot) CHECK(engine->setEffect(t, slot, slots[t][slot]));
    CHECK(engine->setEffect(kMasterTrack, 0, EffectKind::Delay) && engine->setEffect(kMasterTrack, 1, EffectKind::Reverb));
    engine->send(make(Command::SetEffectParam, 0, 0, 2, 0.3f));  // the drums' filter: low 24
    engine->send(make(Command::SetEffectParam, 0, 0, 0, 0.8f));
    engine->send(make(Command::SetEffectParam, 0, 1, 0, 0.7f));  // their crush: fewer bits
    engine->send(make(Command::SetEffectParam, 1, 1, 0, 0.4f));  // a dotted eighth
    engine->send(make(Command::SetEffectParam, 2, 1, 2, 0.7f));  // the DJ filter, on its high side
    engine->send(make(Command::SetEffectParam, 2, 1, 0, 0.7f));
    engine->send(make(Command::SetEffectParam, kMasterTrack, 0, 3, 0.2f));
    engine->send(make(Command::SetEffectParam, kMasterTrack, 1, 0, 0.3f));
    // The drums' filter closes and opens by itself as the bar goes by.
    for (int s = 0; s < kSteps; s += 4) engine->send(make(Command::SetAutomation, 0, autoLaneOfEffect(0, 0), s, s % 8 == 0 ? 0.35f : 0.9f));
    std::vector<float> all(2 * 1024);
    engine->render(all.data(), 1024);
    engine->send(make(Command::Play, 0, 0, 1));
    for (int done = 0, size = 37; done < 3 * 16 * step; done += size, size = size % 301 + 64) {
        std::vector<float> got(static_cast<std::size_t>(2 * size), 99.f);
        engine->render(got.data(), size);
        all.insert(all.end(), got.begin(), got.end());
    }
    float peaks = 0.f;
    for (int t = 0; t < 4; ++t) peaks += engine->trackPeak(t);
    all.push_back(peaks); // the meters agree too
    return all;
}

// The song's checksum. (The same maths-library caveat: the instruments use it too.)
// Taken on 2026-11-11, before the effects were moved: 0xd8819d428dab766d, rms 0.355528453, with
// the song's third synth the one JAX-EP replaced. REMADE ONCE, 2026-11-15 (jx3p-plan.md, batch 8a),
// when that track went to JAX-EP and nothing else did: on the commit before, the old sum held and
// `--print` gave the 40 pinned renders and the maths line; with only the synth's kind changed it
// gave the same 41 lines and this sum. The effects' arithmetic was not touched on the way.
// REMADE AGAIN, 2026-11-15, when JAX-EP's VCA went straight (the owner's call: no patch distorts;
// it was 0x6536b73551f423cb, rms 0.353221477): the 40 pinned renders and the maths line held, and
// only the song moved, by a hair in its loudness (its JAX-EP track is quiet in the mix).
// REMADE A THIRD TIME, 2026-11-15, when its second synth went from QMOD to FM-6 (the owner's
// decision, fm6-plan.md; it was 0x97cdd450e1e17437, rms 0.353221461): the 40 pinned renders and
// the maths line held, with only that track's kind changed. It pins FM-6's start patch now too.
// REMADE A FOURTH TIME, 2026-11-16, when JAX-EP's filter was mended (the owner's report on its
// resonance, jx3p-plan.md; it was 0x4d22a4cb79f8b0f5): the song's JAX-EP track is at RESONANCE 0,
// where the filter now skips the feedback's sum (y4 is the stages' sum itself, not 27 sum / 27), so
// it moved in its last bits only: the rms is the same to nine figures, and `--print` on main (0.565)
// and on this commit gave the same 40 pinned renders and the same maths line.
// REMADE A FIFTH TIME, 2026-12-01, ON PURPOSE: ROOM (REVERB) was rebuilt on the 16-line engine (fx/fdn.hpp;
// owner: no song is owed its old sound). The song holds a ROOM on its third track and on the master. It was
// 0x2182632645c3686e, rms 0.352323948; 0.86 dB quieter now (0.319408293) (ROOM's MIX is equal power, as HALL's: at 30% the
// sound is 0.89 of itself, not 0.955). `--print` gave the same 35 other renders and the same maths line;
// only ROOM's five moved (and HALL's three were added).
// REMADE A SIXTH TIME, 2026-12-01, ON PURPOSE: the drive family and the old FILTER, DELAY and CRUSH were rebuilt
// (docs/plans/drive-quality.md). The song holds a FILTER (automated), a CRUSH, two DRIVEs and three DELAYs. It was
// 0x73070d2f60a82c40, rms 0.319408293. `--print` gave the same maths line and the same renders for every effect
// but FILTER, DRIVE and the moving DELAY and CRUSH (at rest those two are the same to the bit).
// REMADE A SEVENTH TIME, 2026-12-01, ON PURPOSE: ROOM and HALL cut what goes into the room under 20 Hz, as BLOOM
// and SHIMMER do (reverb-quality.md). It was 0x183ad028310e1223, rms 0.318768241. `--print` gave the same maths
// line and the same renders for every effect but ROOM's five and HALL's three.
static const std::uint64_t kSongSum = 0x5ed79a6ee4d38cc4ull;
static const double kSongRms = 0.326774097;

static void testWholeSong() {
    const std::vector<float> alone = effectsSong(0);
    Sum sum;
    sum.add(alone);
    const double rms = rmsOf(alone, 0, alone.size() - 1);
    CHECK(peakOf(alone) > 0.1f && alone.size() > 500000);
    for (float v : alone) {
        if (v != v) {
            CHECK(!"a sample that is not a number");
            break;
        }
    }
    if (mathsPrint() == kPinMaths) {
        if (sum.h != kSongSum) std::printf("the whole song: sum 0x%016llxull, rms %.9g\n", static_cast<unsigned long long>(sum.h), rms);
        CHECK(sum.h == kSongSum);
    }
    CHECK(std::fabs(rms - kSongRms) <= 1e-3 * kSongRms);
    // The same to the last bit however many processor cores share the tracks out.
    for (int helpers : {1, 2, 3}) CHECK(effectsSong(helpers) == alone);
    // And the same to the last bit with an effect waiting on each send bus and
    // nothing sent: the buses are at rest, and add nothing, not even zeros.
    CHECK(effectsSong(0, true) == alone && effectsSong(2, true) == alone);
}

// ---- 2. the table ----------------------------------------------------------------------------

static std::string reads(EffectKind kind, int index, float v, const float* all = nullptr) {
    char text[32] = "?";
    effectParamText(kind, index, v, text, sizeof text, all);
    return text;
}

static void testTheTable() {
    // The word in a song file. These five are in songs already: they never change.
    CHECK(std::string(effectInfo(EffectKind::Filter).word) == "filter" && std::string(effectInfo(EffectKind::Drive).word) == "drive");
    CHECK(std::string(effectInfo(EffectKind::Delay).word) == "delay" && std::string(effectInfo(EffectKind::Reverb).word) == "reverb");
    CHECK(std::string(effectInfo(EffectKind::Crush).word) == "crush" && std::string(effectInfo(EffectKind::None).word).empty());
    CHECK(effectFromWord("filter") == EffectKind::Filter && effectFromWord("drive") == EffectKind::Drive && effectFromWord("delay") == EffectKind::Delay);
    CHECK(effectFromWord("reverb") == EffectKind::Reverb && effectFromWord("crush") == EffectKind::Crush);
    CHECK(effectFromWord("") == EffectKind::None && effectFromWord(nullptr) == EffectKind::None && effectFromWord("FILTER") == EffectKind::None);
    CHECK(effectFromWord("nosuch") == EffectKind::None && effectFromWord("filte") == EffectKind::None && effectFromWord("filters") == EffectKind::None);
    // Every effect: a word of its own, one word, lower case; in a group; in the list once.
    // (A PHONE-ONLY kind, phone_only.hpp, is in the list only while offered: shapetaker_test holds INVOLUTION's place.)
    int phoneOnly = 0;
    for (int k = 1; k < kEffectKinds; ++k) phoneOnly += effectInfo(static_cast<EffectKind>(k)).phoneOnly ? 1 : 0;
    CHECK(!offerPhoneOnly() && phoneOnly == 1);
    CHECK(effectListSize() == kEffectKinds - phoneOnly && effectAt(0) == EffectKind::None && effectPlace(EffectKind::None) == 0);
    CHECK(effectAt(-1) == EffectKind::None && effectAt(effectListSize()) == EffectKind::None && effectPlace(EffectKind::Count) == 0 && effectPlace(static_cast<EffectKind>(-3)) == 0);
    for (int k = 1; k < kEffectKinds; ++k) {
        const EffectKind kind = static_cast<EffectKind>(k);
        const EffectInfo& info = effectInfo(kind);
        const std::string word = info.word;
        CHECK(!word.empty() && effectFromWord(info.word) == kind);
        for (char c : word) CHECK((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'));
        for (int other = 1; other < k; ++other) CHECK(word != effectInfo(static_cast<EffectKind>(other)).word);
        CHECK(info.family != EffectFamily::None && effectFamilyName(info.family)[0] != 0);
        CHECK(info.create != nullptr && info.params >= 1 && info.params <= kEffectParams);
        const int place = effectPlace(kind);
        int times = 0;
        for (int i = 0; i < effectListSize(); ++i) times += effectAt(i) == kind ? 1 : 0;
        if (info.phoneOnly) {
            CHECK(place == 0 && times == 0);
            setOfferPhoneOnly(true);
            CHECK(effectPlace(kind) >= 1 && effectAt(effectPlace(kind)) == kind);
            setOfferPhoneOnly(false);
        } else {
            CHECK(place >= 1 && place < effectListSize() && effectAt(place) == kind);
            CHECK(times == 1);
        }
        for (int i = 0; i < kEffectParams; ++i) {
            CHECK(info.defaults[i] >= 0.f && info.defaults[i] <= 1.f && info.choices[i] >= 0);
            CHECK(effectChoices(kind, i) == (i < info.params ? info.choices[i] : 0));
            CHECK((i < info.params) == (info.paramNames[i][0] != 0));
            // Every setting reads as something, wherever it is turned to, and fits its box.
            for (float v : {0.f, 0.25f, 0.5f, 0.75f, 1.f}) {
                const std::string text = reads(kind, i, v);
                if (i < info.params) CHECK(!text.empty() && text != "?" && text.size() <= 12);
            }
        }
        // A setting that is a choice reads differently at each choice.
        for (int i = 0; i < info.params; ++i) {
            const int count = info.choices[i];
            for (int a = 0; a < count; ++a)
                for (int b = 0; b < a; ++b) CHECK(reads(kind, i, (a + 0.5f) / count) != reads(kind, i, (b + 0.5f) / count));
        }
    }
    CHECK(effectChoices(EffectKind::Filter, -1) == 0 && effectChoices(EffectKind::Filter, 4) == 0 && effectChoices(EffectKind::None, 0) == 0);
    CHECK(effectChoices(static_cast<EffectKind>(77), 0) == 0);
    // The list as it is today, in its seven families (FILTER, DRIVE, CRUSH, MOD, DELAY, REVERB, LEVEL), the types of a family side by side.
    static const EffectKind list[] = {EffectKind::None, EffectKind::Filter, EffectKind::Comb, EffectKind::Resonator, EffectKind::Vowel, EffectKind::Eq, EffectKind::Band, EffectKind::Wah, EffectKind::Drive, EffectKind::Saturate, EffectKind::Fold, EffectKind::Fuzz, EffectKind::Crush, EffectKind::Ring, EffectKind::Cross, EffectKind::Wear, EffectKind::Chorus, EffectKind::Flanger, EffectKind::Ensemble, EffectKind::Phaser, EffectKind::Tremolo, EffectKind::Pitch, EffectKind::Delay, EffectKind::Tape, EffectKind::Ping, EffectKind::Dub, EffectKind::Reverse, EffectKind::Stutter, EffectKind::Reverb, EffectKind::Hall, EffectKind::Spring, EffectKind::Plate, EffectKind::Bloom, EffectKind::Shimmer, EffectKind::Comp, EffectKind::Duck, EffectKind::Limiter, EffectKind::Snap, EffectKind::Master};
    CHECK(effectListSize() == static_cast<int>(sizeof list / sizeof list[0]));
    for (int i = 0; i < effectListSize(); ++i) CHECK(effectAt(i) == list[i]);
    // ...and the families in EffectFamily's order, so a family is never in two pieces (the list a player picks from has each once).
    for (int i = 2; i < effectListSize(); ++i) CHECK(static_cast<int>(effectInfo(effectAt(i - 1)).family) <= static_cast<int>(effectInfo(effectAt(i)).family));
    // The numbers of the new ones: fixed for good, as the old five's are.
    CHECK(static_cast<int>(EffectKind::Tape) == 6 && static_cast<int>(EffectKind::Hall) == 7 && static_cast<int>(EffectKind::Ping) == 12 && static_cast<int>(EffectKind::Spring) == 13 && static_cast<int>(EffectKind::Plate) == 14);
    CHECK(static_cast<int>(EffectKind::Comb) == 15 && static_cast<int>(EffectKind::Vowel) == 16 && static_cast<int>(EffectKind::Eq) == 17);
    CHECK(static_cast<int>(EffectKind::Fold) == 18 && static_cast<int>(EffectKind::Fuzz) == 19 && static_cast<int>(EffectKind::Ring) == 20);
    CHECK(static_cast<int>(EffectKind::Wear) == 21 && static_cast<int>(EffectKind::Limiter) == 22 && static_cast<int>(EffectKind::Snap) == 23);
    CHECK(static_cast<int>(EffectKind::Flanger) == 24 && static_cast<int>(EffectKind::Ensemble) == 25 && static_cast<int>(EffectKind::Phaser) == 26 && static_cast<int>(EffectKind::Tremolo) == 27);
    CHECK(static_cast<int>(EffectKind::Dub) == 28 && static_cast<int>(EffectKind::Reverse) == 29 && static_cast<int>(EffectKind::Stutter) == 30);
    CHECK(static_cast<int>(EffectKind::Bloom) == 31 && static_cast<int>(EffectKind::Shimmer) == 32);
    CHECK(static_cast<int>(EffectKind::Resonator) == 38 && static_cast<int>(EffectKind::Cross) == 39);
    CHECK(std::string(effectInfo(EffectKind::Hall).word) == "hall" && effectFromWord("hall") == EffectKind::Hall);
    CHECK(std::string(effectInfo(EffectKind::Plate).word) == "plate" && effectFromWord("plate") == EffectKind::Plate && effectInfo(EffectKind::Plate).family == EffectFamily::Reverb);
    CHECK(effectInfo(EffectKind::Hall).family == EffectFamily::Reverb && effectChoices(EffectKind::Hall, 0) == 0 && effectChoices(EffectKind::Hall, 1) == 0);
    CHECK(std::string(effectInfo(EffectKind::Tape).word) == "tape" && effectFromWord("tape") == EffectKind::Tape);
    CHECK(effectInfo(EffectKind::Tape).family == EffectFamily::Delay && effectChoices(EffectKind::Tape, 0) == 8 && effectChoices(EffectKind::Tape, 1) == 0);
    // Which settings are choices today, and the groups.
    CHECK(effectChoices(EffectKind::Filter, 2) == 5 && effectChoices(EffectKind::Delay, 0) == 6);
    CHECK(effectChoices(EffectKind::Filter, 0) == 0 && effectChoices(EffectKind::Delay, 1) == 0 && effectChoices(EffectKind::Drive, 0) == 0);
    CHECK(effectChoices(EffectKind::Reverb, 0) == 0 && effectChoices(EffectKind::Crush, 0) == 0);
    CHECK(effectInfo(EffectKind::Filter).family == EffectFamily::Filter && effectInfo(EffectKind::Drive).family == EffectFamily::Drive);
    CHECK(effectInfo(EffectKind::Delay).family == EffectFamily::Delay && effectInfo(EffectKind::Reverb).family == EffectFamily::Reverb);
    CHECK(effectInfo(EffectKind::Crush).family == EffectFamily::Crush && effectInfo(EffectKind::None).family == EffectFamily::None);
    CHECK(std::string(effectFamilyName(EffectFamily::Filter)) == "FILTER" && static_cast<int>(EffectFamily::Count) == 8);
    CHECK(std::string(effectFamilyName(EffectFamily::Delay)) == "DELAY" && std::string(effectFamilyName(EffectFamily::Reverb)) == "REVERB");
    CHECK(std::string(effectFamilyName(EffectFamily::Mod)) == "MOD" && std::string(effectFamilyName(EffectFamily::Level)) == "LEVEL");
    CHECK(std::string(effectFamilyName(EffectFamily::Drive)) == "DRIVE" && std::string(effectFamilyName(EffectFamily::Crush)) == "CRUSH");
    CHECK(std::string(effectFamilyName(EffectFamily::None)).empty());
    CHECK(std::string(effectFamilyName(EffectFamily::Count)).empty() && std::string(effectFamilyName(static_cast<EffectFamily>(-1))).empty());
    // How settings read, each effect's own way.
    CHECK(reads(EffectKind::Filter, 0, 0.f) == "30 HZ" && reads(EffectKind::Filter, 0, 1.f) == "21.7 KHZ" && reads(EffectKind::Filter, 1, 0.2f) == "20%");
    CHECK(reads(EffectKind::Filter, 2, 0.1f) == "LOW 12 DB" && reads(EffectKind::Filter, 2, 0.3f) == "LOW 24 DB" && reads(EffectKind::Filter, 2, 0.5f) == "BAND PASS");
    CHECK(reads(EffectKind::Filter, 2, 0.7f) == "DJ" && reads(EffectKind::Filter, 2, 0.9f) == "HIGH PASS" && reads(EffectKind::Filter, 3, 1.f) == "100%");
    const float dj[4] = {0.5f, 0.2f, 0.7f, 1.f}, low[4] = {0.5f, 0.2f, 0.1f, 1.f};
    CHECK(reads(EffectKind::Filter, 0, 0.5f, dj) == "OPEN" && reads(EffectKind::Filter, 0, 0.f, dj) == "LOW 60" && reads(EffectKind::Filter, 0, 1.f, dj) == "HIGH 8.0K");
    CHECK(reads(EffectKind::Filter, 0, 0.f, low) == "30 HZ");
    CHECK(reads(EffectKind::Drive, 0, 0.35f) == "35%" && reads(EffectKind::Drive, 3, 0.5f) == "100%" && reads(EffectKind::Drive, 3, 1.f) == "200%" && reads(EffectKind::Drive, 3, 0.333f) == "66%");
    CHECK(reads(EffectKind::Delay, 0, 0.f) == "1/16" && reads(EffectKind::Delay, 0, 0.2f) == "1/8" && reads(EffectKind::Delay, 0, 0.4f) == "1/8 DOT");
    CHECK(reads(EffectKind::Delay, 0, 0.5f) == "1/4" && reads(EffectKind::Delay, 0, 0.7f) == "1/4 DOT" && reads(EffectKind::Delay, 0, 1.f) == "1/2" && reads(EffectKind::Delay, 1, 0.45f) == "45%");
    CHECK(reads(EffectKind::Reverb, 0, 0.6f) == "60%" && reads(EffectKind::Reverb, 2, 0.3f) == "30%");
    CHECK(reads(EffectKind::Reverb, 0, 0.29f) == "29%" && reads(EffectKind::Reverb, 0, 0.996f) == "100%"); // to the nearest, not cut short (0.29 is stored as 0.28999...)
    CHECK(reads(EffectKind::Crush, 0, 0.f) == "16 BITS" && reads(EffectKind::Crush, 0, 1.f) == "3 BITS" && reads(EffectKind::Crush, 1, 0.f) == "FULL");
    CHECK(reads(EffectKind::Crush, 1, 1.f) == "1 IN 40" && reads(EffectKind::Crush, 2, 1.f) == "100%");
    CHECK(reads(EffectKind::None, 0, 0.5f) == "50%" && reads(static_cast<EffectKind>(99), 0, 0.5f) == "50%");
    // Nowhere to write: nothing is written.
    char small[4] = "abc";
    effectParamText(EffectKind::Filter, 0, 0.5f, small, 0);
    effectParamText(EffectKind::Filter, 0, 0.5f, nullptr, 8);
    CHECK(std::string(small) == "abc");
    effectParamText(EffectKind::Filter, 2, 0.5f, small, sizeof small); // too short: cut, and still ended
    CHECK(std::string(small) == "BAN");
    // makeEffect goes by the table too.
    CHECK(makeEffect(EffectKind::None, 48000.f, 120.f) == nullptr && makeEffect(EffectKind::Count, 48000.f, 120.f) == nullptr && makeEffect(static_cast<EffectKind>(-1), 48000.f, 120.f) == nullptr);
    for (int k = 1; k < kEffectKinds; ++k) CHECK(makeEffect(static_cast<EffectKind>(k), 48000.f, 120.f) != nullptr);
}

// ---- 3. the measuring tools ------------------------------------------------------------------

// The setting called MIX, or -1.
static int mixOf(EffectKind kind) {
    const EffectInfo& info = effectInfo(kind);
    for (int i = 0; i < info.params; ++i)
        if (std::string(info.paramNames[i]) == "MIX") return i;
    return -1;
}

// LEVEL IN AND OUT AT A FREQUENCY, in dB: a steady sine goes in, and after a
// second to settle the same frequency is measured coming out. `hz` a whole number.
static double levelAt(Effect& effect, double hz, double amp = 0.25) {
    Stereo io(96000);
    io.l = io.r = sineOf(hz, amp, 96000);
    effect.reset();
    through(effect, io);
    return dB(partAt(io.l.data() + 48000, 48000, hz) / amp);
}

// AN IMPULSE RESPONSE: one click in, `seconds` out. The left side.
static std::vector<float> impulseOf(Effect& effect, double seconds, double rate = 48000.0) {
    Stereo io(static_cast<std::size_t>(seconds * rate));
    io.l[0] = io.r[0] = 1.f;
    effect.reset();
    through(effect, io);
    return io.l;
}

// A TAIL'S DECAY TIME (RT60): how long it would take to fall 60 dB, read off
// the stretch from 5 dB down to 35 dB down of the energy still to come
// (Schroeder's way, which is steady where the tail itself is bumpy).
// `from` skips the click itself. 0 if the tail never falls that far.
static double rt60(const std::vector<float>& ir, std::size_t from = 1, double rate = 48000.0) {
    std::vector<double> left(ir.size() + 1, 0.0);
    for (std::size_t i = ir.size(); i-- > from;) left[i] = left[i + 1] + static_cast<double>(ir[i]) * ir[i];
    const double all = left[from];
    if (all <= 0.0) return 0.0;
    double t5 = -1.0, t35 = -1.0;
    for (std::size_t i = from; i < ir.size(); ++i) {
        const double down = 10.0 * std::log10(left[i] / all + 1e-300);
        if (t5 < 0.0 && down <= -5.0) t5 = static_cast<double>(i) / rate;
        if (down <= -35.0) {
            t35 = static_cast<double>(i) / rate;
            break;
        }
    }
    return t5 >= 0.0 && t35 > t5 ? 2.0 * (t35 - t5) : 0.0;
}

// HOW LONG A TAIL IS: the last moment it is within `down` dB of its loudest.
static double tailSeconds(const std::vector<float>& ir, double down = 60.0, std::size_t from = 1, double rate = 48000.0) {
    float peak = 0.f;
    for (std::size_t i = from; i < ir.size(); ++i) peak = std::fabs(ir[i]) > peak ? std::fabs(ir[i]) : peak;
    const float floor = peak * static_cast<float>(std::pow(10.0, -down / 20.0));
    for (std::size_t i = ir.size(); i-- > from;)
        if (std::fabs(ir[i]) > floor) return static_cast<double>(i) / rate;
    return 0.0;
}

// HOW DENSE A TAIL IS: separate echoes between two moments. An echo is a
// sample that stands above both its neighbours and is within 60 dB of the
// loudest. A reverb wants many of them early.
static int echoesIn(const std::vector<float>& ir, double fromSeconds, double toSeconds, double rate = 48000.0) {
    std::size_t from = static_cast<std::size_t>(fromSeconds * rate), to = static_cast<std::size_t>(toSeconds * rate);
    if (from < 1) from = 1;
    if (to + 1 > ir.size()) to = ir.size() > 0 ? ir.size() - 1 : 0;
    float peak = 0.f;
    for (std::size_t i = from; i < to; ++i) peak = std::fabs(ir[i]) > peak ? std::fabs(ir[i]) : peak;
    int count = 0;
    for (std::size_t i = from; i < to; ++i) {
        const float v = std::fabs(ir[i]);
        count += v > peak * 1e-3f && v > std::fabs(ir[i - 1]) && v > std::fabs(ir[i + 1]) ? 1 : 0;
    }
    return count;
}

// WHEN AN ECHO LANDS: the first sample after `after` that is not silent, or -1.
static long echoAt(const std::vector<float>& ir, std::size_t after) {
    for (std::size_t i = after + 1; i < ir.size(); ++i)
        if (ir[i] != 0.f) return static_cast<long>(i);
    return -1;
}

// A DELAY'S FEEDBACK: how much of one echo is in the next, with echoes every
// `every` samples. The sum of a whole echo is used, not its top, so a tone
// control in the loop (which spreads an echo out but keeps its sum) does not count.
static double echoGain(const std::vector<float>& ir, std::size_t every, int which = 1) {
    const auto sum = [&](int n) {
        double s = 0.0;
        for (std::size_t i = static_cast<std::size_t>(n) * every; i < static_cast<std::size_t>(n + 1) * every && i < ir.size(); ++i) s += ir[i];
        return s;
    };
    const double first = sum(which);
    return first != 0.0 ? sum(which + 1) / first : 0.0;
}

// A WAVESHAPER'S HARMONICS AND ITS ALIASING. A sine at `hz` (a whole number
// of hertz) goes in; the second second of what comes out is read by
// harmonicsIn (measure.hpp), in dB against the sine that went in.
static Harmonics harmonicsOf(Effect& effect, int hz, double amp) {
    const std::size_t n = 48000;
    Stereo io(2 * n);
    io.l = io.r = sineOf(hz, amp, 2 * n);
    effect.reset();
    through(effect, io);
    const float* out = io.l.data() + n; // the second second: settled
    return harmonicsIn(out, n, hz, amp);
}


// NO CLICK ON A TURN: one setting swept end to end over a second, a little
// each chunk as the engine would, under a 100 Hz sine. Returns the largest
// step, counted in the sine's own largest step (1 = no rougher than the sine).
// `steady` gets the same with the setting left alone, to compare.
static double sweepJump(EffectKind kind, int param, double* steady = nullptr) {
    const double amp = 0.5;
    double result[2] = {};
    for (int pass = 0; pass < 2; ++pass) {
        std::unique_ptr<Effect> effect = makeEffect(kind, 48000.f, 120.f);
        if (pass == 0) effect->setParam(param, 0.f); // it starts where the sweep starts
        Stereo io(96000);
        io.l = io.r = sineOf(100.0, amp, 96000);
        through(*effect, io, 0, 48000); // settle
        for (std::size_t chunk = 0; chunk < 750; ++chunk) {
            if (pass == 0) effect->setParam(param, static_cast<float>(chunk) / 749.f);
            through(*effect, io, 48000 + chunk * 64, 48000 + (chunk + 1) * 64);
        }
        result[pass] = largestJump(io.l, 48000 - 1, 96000) / sineStep(100.0, amp);
    }
    if (steady) *steady = result[1];
    return result[0];
}

// ---- the tools, on the old five ----------------------------------------------------------------

static bool gMeasure = false; // --measure: print the numbers the comments below quote
#define SAY(...)                              \
    do {                                      \
        if (gMeasure) std::printf(__VA_ARGS__); \
    } while (0)

static std::unique_ptr<Effect> fresh(EffectKind kind, float a = -1.f, float b = -1.f, float c = -1.f, float d = -1.f, float tempo = 120.f) {
    std::unique_ptr<Effect> effect = makeEffect(kind, 48000.f, tempo);
    const float p[4] = {a, b, c, d};
    for (int i = 0; i < effectInfo(kind).params; ++i)
        if (p[i] >= 0.f) effect->setParam(i, p[i]);
    return effect;
}

static void testEveryEffect() {
    for (int k = 1; k < kEffectKinds; ++k) {
        const EffectKind kind = static_cast<EffectKind>(k);
        const EffectInfo& info = effectInfo(kind);
        const int mix = mixOf(kind);
        // MIX at 0: the sound untouched, to the sample. (DRIVE has an OUTPUT
        // after its MIX: at its middle, which is "as it came in", exactly 1 since 2026-12-01.)
        if (mix >= 0) {
            std::unique_ptr<Effect> effect = makeEffect(kind, 48000.f, 120.f);
            effect->setParam(mix, 0.f);
            const Stereo in = pinInput(48000.f);
            Stereo out = in;
            through(*effect, out);
            CHECK(out.l == in.l && out.r == in.r);
            float worst = 0.f;
            for (std::size_t i = 0; i < in.frames(); ++i) worst = std::fmax(worst, std::fabs(out.l[i] - in.l[i]));
            CHECK(worst < 1e-6f);
        }
        // Stays bounded: every setting at each end, loud noise in for ten seconds.
        float loudest = 0.f;
        for (int ends = 0; ends < (1 << info.params); ++ends) {
            std::unique_ptr<Effect> effect = makeEffect(kind, 48000.f, 120.f);
            for (int i = 0; i < info.params; ++i) effect->setParam(i, (ends >> i) & 1 ? 1.f : 0.f);
            Stereo io(480000);
            Noise noise(99u + static_cast<std::uint32_t>(ends));
            for (std::size_t i = 0; i < io.frames(); ++i) io.l[i] = io.r[i] = noise.next();
            through(*effect, io);
            bool number = true;
            for (float v : io.l) number = number && v == v;
            for (float v : io.r) number = number && v == v;
            CHECK(number);
            loudest = std::fmax(loudest, std::fmax(peakOf(io.l), peakOf(io.r)));
        }
        // Today, with full-scale noise in, the loudest sample out:
        //   FILTER 4.2   DRIVE 2.0   DELAY 4.8   REVERB 3.9   CRUSH 1.0   TAPE 2.9   HALL 2.4   SPRING 1.3   PLATE 2.9
        SAY("bounded  %-7s loudest %.2f\n", info.name, static_cast<double>(loudest));
        // (EQ with every band at +12 dB is the sound 24 dB up at the bottom, where the bell and the low
        // shelf meet: 14.4. That is what it is asked for; the others make nothing that much louder.)
        CHECK(loudest < (kind == EffectKind::Eq ? 16.f : 8.f));
        // A setting past either end is the end; one that is not a number is 0;
        // a setting that is not there is nothing. To the bit.
        {
            const auto sumWith = [&](int index, float value, bool set) {
                std::unique_ptr<Effect> effect = makeEffect(kind, 48000.f, 120.f);
                if (set) effect->setParam(index, value);
                Stereo io = pinInput(48000.f);
                through(*effect, io);
                Sum sum;
                sum.add(io.l);
                sum.add(io.r);
                return sum.h;
            };
            const std::uint64_t untouched = sumWith(0, 0.f, false);
            CHECK(sumWith(-1, 0.9f, true) == untouched && sumWith(kEffectParams, 0.9f, true) == untouched && sumWith(kEffectParams + 1, 0.9f, true) == untouched);
            for (int p = 0; p < info.params; ++p) {
                CHECK(sumWith(p, 7.f, true) == sumWith(p, 1.f, true) && sumWith(p, -7.f, true) == sumWith(p, 0.f, true) && sumWith(p, std::nanf(""), true) == sumWith(p, 0.f, true));
                // And the setting does do something. (EQ's MID FREQ moves a bell that is flat at its usual 0 dB: testEq.
                // BAND at its usual 0 dB is flat whatever FREQ, Q and SHAPE, a BELL or a shelf: testBand moves each.)
                if (!(kind == EffectKind::Eq && p == 2) && !(kind == EffectKind::Band && p != 1)) CHECK(sumWith(p, 0.f, true) != sumWith(p, 1.f, true));
            }
        }
        // Repeats: twice from fresh, the same to the last bit.
        {
            Stereo a = pinInput(48000.f), b = a;
            through(*makeEffect(kind, 48000.f, 120.f), a);
            through(*makeEffect(kind, 48000.f, 120.f), b);
            CHECK(a.l == b.l && a.r == b.r);
        }
        // Silence in, silence out: after its tail, exact zeros.
        {
            std::unique_ptr<Effect> effect = makeEffect(kind, 48000.f, 120.f);
            Stereo io(48000 * 40);
            Noise noise(5u);
            for (std::size_t i = 0; i < 4800; ++i) io.l[i] = io.r[i] = noise.next();
            through(*effect, io);
            bool silent = true;
            for (std::size_t i = io.frames() - 4800; i < io.frames(); ++i) silent = silent && io.l[i] == 0.f && io.r[i] == 0.f;
            CHECK(silent);
        }
        // No click on a turn. Counted in steps of the 100 Hz sine underneath
        // (1.0 = as smooth as the sine going in). Until 2026-12-01 the old
        // five did not glide (FILTER's TYPE 18, DELAY's TIME 33); now every effect does. Today:
        //             1st           2nd             3rd         4th          held still
        //   FILTER  CUTOFF 1.2    RESONANCE 1.0   TYPE 1.1    MIX 1.0        1.0  (glides since 2026-12-01: TYPE was 18)
        //   DRIVE   DRIVE 12.1    TONE 1.7        MIX 1.6     OUTPUT 3.2     1.7  (it steepens the sine; OUTPUT to 200%. Rebuilt
        //                                                 2026-12-01, a sine held level: DRIVE 5.9 before, made quieter as it rose)
        //   DELAY   TIME 1.3      FEEDBACK 1.5    TONE 1.6    MIX 2.5        1.6  (TIME a crossfade since 2026-12-01: it was 33;
        //                                                 MIX up adds the echo of the sine to the sine)
        //   REVERB  SIZE 1.5      DAMPING 0.8     MIX 1.0                    0.8  (rebuilt 2026-12-01: it glides now. SIZE moves
        //                                                 the room, and its pitch bends while it does, as HALL's and BLOOM's.
        //                                                 Until then SIZE 0.9, DAMPING 0.9, MIX 1.1, unglided)
        //   CRUSH   BITS 32       RATE 36         MIX 3.7                    4.2  (it is steps by design; it glides since 2026-12-01)
        // The choices (TYPE, TIME) jump from one to the next, and CRUSH is
        // all jumps; the tool shows both as it should.
        // The new ones glide every setting, a choice included:
        //   TAPE    TIME 1.2      FEEDBACK 0.9    AGE 1.0     MIX 1.0        0.9
        //   HALL    SIZE 1.4      DECAY 0.9       TONE 0.8    MIX 1.0        0.7  (SIZE bends the room's pitch on the way)
        // CHORUS, COMP and SATURATE too. Their numbers are over 1 only
        // because they come out louder or steeper than the sine went in
        // ("held still" says by how much), not because anything jumps:
        //   CHORUS  RATE 1.3      DEPTH 1.7       TYPE 0.7    MIX 1.3        1.3
        //   COMP    THRESHOLD 1.1 RATIO 0.9       SPEED 0.8   MIX 1.0        0.8  (it turns this sine down)
        //   SATURATE DRIVE 5.4    TYPE 2.1        TONE 1.4    MIX 1.4        1.4  (it squares the sine: at full DRIVE
        //                                                 held still it is 5.8, and FOLD held still 2.1. testSaturate)
        //   DUCK    AMOUNT 1.0    RELEASE 1.0     SOURCE 1.0                 1.0  (dipping all the while: testDuck)
        //   PING    TIME 1.4      FEEDBACK 0.7    TONE 0.7    MIX 1.0        0.7  (TIME bends the echoes' pitch on the way, as TAPE's)
        //   SPRING  DRIP 1.1      DECAY 1.0       TONE 1.0    MIX 1.0        1.0  (DRIP bends the springs' echoes on the way: testSpring)
        //   PLATE   PRE 1.5       DECAY 1.1       TONE 1.0    MIX 1.3        1.0  (PRE bends the gap's pitch on the way)
        //   COMB    PITCH 1.6     FEEDBACK 1.0    TONE 0.8    MIX 1.0        0.8  (PITCH passes notes that ring with the sine: testComb)
        //   VOWEL   VOWEL 0.20    SHIFT 0.22      RESONANCE 0.13  MIX 1.0    0.10 (a 100 Hz sine is under every vowel's peaks)
        //   EQ      LOW 3.4       MID 1.0         MID FREQ 1.0  HIGH 1.0     1.0  (LOW at +12 dB is the sine four times as big)
        //   FOLD    DRIVE 7.5     SYMMETRY 2.2    TONE 1.8    MIX 1.8        1.8  (it folds the sine: more DRIVE, more folds)
        //   FUZZ    FUZZ 18.8     TONE 14.4       GATE 10.8   MIX 9.7        9.9  (it squares the sine; TONE up is a high-pass, made up.
        //                                                 Bent plainly it was 21.3, 14.7, 11.1, 10.1 and 10.3: its average rounds the corners)
        //   RING    FREQ 31.8     WAVE 114        SPREAD 3.3  MIX 3.2        3.3  (the sine times a 4 kHz wave, a square)
        //   WEAR    WOW 1.2       DIRT 6.3        DROPS 1.2   TONE 1.8       1.2  (DIRT and TONE: the hiss on the sine, brighter at TONE 0)
        //   LIMITER GAIN 1.6      CEILING 1.4     RELEASE 1.4                1.4  (GAIN +3 dB as it comes; +20 dB squares the sine)
        //   SNAP    ATTACK 1.0    SUSTAIN 1.0     MIX 1.0                    1.0  (a steady sine has no attack and no tail)
        //   FLANGER RATE 1.2      DEPTH 1.3       FEEDBACK 1.2  MIX 1.2      1.2  (at 100 Hz the copy is all but in step: louder)
        //   ENSEMBLE RATE 1.4     DEPTH 1.4       SPREAD 1.3  MIX 1.3        1.3  (the same: three copies of a low note add up)
        //   PHASER  RATE 1.3      DEPTH 1.3       FEEDBACK 1.4  MIX 1.2      1.3  (FEEDBACK +50% rings a little at 100 Hz)
        //   TREMOLO RATE 1.0      DEPTH 1.0       SHAPE 1.0   SPREAD 1.0     1.0  (it only turns the sine down, 1/8 at 50%)
        //   DUB     TIME 1.0      FEEDBACK 1.0    TONE 1.0    MIX 1.0        1.0  (a 100 Hz sine is under its band: the echoes are faint)
        //   REVERSE TIME 1.6      FEEDBACK 1.6    MIX 2.3                    1.6  (the sine backwards laid on the sine: up to twice as
        //                                                 big at MIX 100%, which is where MIX's sweep ends; no window edge clicks: testReverse)
        //   STUTTER LENGTH 1.0    REPEATS 1.2     CHANCE 1.0  MIX 1.0        1.2  (its splices are 4 ms crossfades of the sine to itself)
        //   BLOOM   BLOOM 1.4     DECAY 0.7       TONE 0.7    MIX 1.1        0.7  (BLOOM moves the swell's taps: its sound bends in pitch on
        //                                                 the way, at most an octave down, as PLATE's PRE does)
        //   SHIMMER SHIMMER 1.1   DECAY 1.2       TONE 1.2    MIX 3.3        1.3  (its octaves of the sine come and go as DECAY moves; held
        //                                                 still at MIX full they are 3.5: the 16-line one's octaves are louder)
        //   RESONATOR PITCH 0.99  STRETCH 0.80    DECAY 0.56  MIX 1.00       0.51 (C3's partials are not on a 100 Hz sine: a quiet ring)
        //   CROSS   PITCH 17.3    ALGORITHM 98.1  TIMBRE 6.61 MIX 5.36       5.54 (a C4 tone joined with the sine; GLITCH crosses their bits)
        // (FOLD, FUZZ, RING, CROSS, WEAR and LIMITER's GAIN: their own tests hold each turn to no rougher than held
        // still where the turn ends.)
        static const double today[kEffectKinds][kEffectParams + 1] = {
            {0, 0, 0, 0, 0},
            {1.15, 1.00, 1.14, 1.00, 1.00},   // FILTER (glides since 2026-12-01: TYPE was 18.1, a jump)
            {12.1, 1.65, 1.64, 3.22, 1.65},   // DRIVE (rebuilt 2026-12-01; it was 5.87, 1.91, 1.90, 3.80, 1.91: DRIVE now keeps a sine level)
            {1.30, 1.50, 1.55, 2.54, 1.55},   // DELAY (TIME a 30 ms crossfade since 2026-12-01: it was 33.5)
            {1.59, 0.83, 1.00, 0, 0.83},      // REVERB (ROOM; 0.94, 0.90, 1.09, 0.83 until it was rebuilt, 2026-12-01; 1.54, 0.77, 1.00, 0.77 until the 20 Hz cut)
            {31.9, 36.3, 3.73, 0, 4.22},      // CRUSH (it glides since 2026-12-01: 38.2, 38.8, 3.79 before; steps by design)
            {1.15, 0.90, 1.01, 1.00, 0.88}, // TAPE
            {1.38, 1.19, 1.27, 1.12, 1.23}, // HALL (1.33, 1.22, 1.30, 1.16, 1.27 until the 20 Hz cut, 2026-12-01; 16 lines since 2026-12-01, brighter: 1.37, 0.91, 0.77, 1.00, 0.67 before; 1.38, 0.96, 0.80, 1.00, 0.69 until every line was bent, 2026-11-25)
            {1.26, 1.67, 0.71, 1.25, 1.25},   // CHORUS
            {1.05, 0.91, 0.83, 1.00, 0.82},   // COMP
            {5.38, 2.10, 1.48, 1.46, 1.48},   // SATURATE (averaged at twice the rate since 2026-12-01: 5.42, 2.10, 1.44, 1.43, 1.44)
            {1.00, 1.00, 1.00, 0, 1.00},      // DUCK (a drum is hit five times a second all through: see through())
            {1.35, 0.65, 0.65, 1.00, 0.65},   // PING
            {1.14, 0.98, 0.95, 1.01, 0.95},   // SPRING
            {1.45, 1.07, 1.01, 1.27, 1.01},   // PLATE
            {1.58, 1.00, 0.79, 1.00, 0.79},   // COMB
            {0.20, 0.22, 0.13, 1.00, 0.10},   // VOWEL
            {3.39, 1.03, 1.00, 1.00, 1.00},   // EQ
            {7.50, 2.22, 1.80, 1.79, 1.80},   // FOLD
            {20.9, 14.7, 10.9, 10.0, 10.3},   // FUZZ (four times the rate since 2026-12-01: 18.8, 14.4, 10.8, 9.71, 9.93)
            {31.8, 114.3, 3.32, 3.20, 3.32},  // RING
            {1.18, 6.32, 1.19, 1.75, 1.19},   // WEAR
            {1.61, 1.41, 1.41, 0, 1.41},      // LIMITER
            {1.00, 1.00, 1.00, 0, 1.00},      // SNAP
            {1.23, 1.34, 1.20, 1.22, 1.23},   // FLANGER
            {1.35, 1.35, 1.28, 1.29, 1.28},   // ENSEMBLE
            {1.33, 1.26, 1.39, 1.24, 1.29},   // PHASER
            {1.00, 1.00, 1.00, 1.00, 1.00},   // TREMOLO
            {1.04, 0.99, 1.00, 1.00, 0.99},   // DUB
            {1.55, 1.64, 2.33, 0, 1.55},      // REVERSE
            {1.00, 1.19, 1.00, 1.00, 1.19},   // STUTTER
            {1.40, 0.73, 0.66, 1.10, 0.67},   // BLOOM (on the 16-line engine since 2026-12-01: 1.48, 1.23, 1.13, 1.08, 1.14 on the tank)
            {1.12, 1.23, 1.22, 3.25, 1.25},   // SHIMMER (the same: 1.16, 1.30, 1.10, 1.12, 1.13 on the tank; MIX at full brings in its octaves of the sine)
            {0.54, 0.54, 1.00, 1.00, 0.54},   // WAH (a low-pass: the sine comes out gentler)
            {1.47, 1.53, 1.50, 1.97, 1.50},   // PITCH (an octave up beside the sine: steeper held still too)
            {1.00, 1.00, 1.00, 1.00, 1.00},   // BAND (as it comes, 0 dB: nothing to the sine)
            {1.41, 1.41, 1.77, 1.41, 1.41},   // MASTER (LOUD +3 dB into -1 dB as it comes: the sine held down, and +12 dB squares it, as LIMITER's GAIN)
            {1.17, 3.57, 1.06, 1.07, 1.07},   // INVOLUTION (phone only; RESONANCE's sweep ends where the module sings by itself)
            {0.99, 0.80, 0.56, 1.00, 0.51},   // RESONATOR (PITCH passes partials over the sine, which ring as they pass: testResonator)
            {17.3, 98.1, 6.61, 5.36, 5.54},   // CROSS (the tone joined with the sine: steeper held still too; testCross holds each sweep to its roughest place held still)
        };
        for (int p = 0; p < info.params; ++p) {
            double steady = 0.0;
            const double jump = sweepJump(kind, p, &steady);
            SAY("sweep    %-7s %-10s %6.2f  (held still %.2f)\n", info.name, info.paramNames[p], jump, steady);
            CHECK(std::fabs(jump - today[k][p]) < 0.1 * today[k][p] + 0.05);
            CHECK(std::fabs(steady - today[k][kEffectParams]) < 0.05 * today[k][kEffectParams] + 0.02);
            // A new effect glides: turning it is about as smooth as the sine. The three
            // over that line come out steeper than the sine went in even held still at
            // the far end of the setting (the table above; testChorus and testSaturate
            // hold each to "no steeper than held still").
            // COMB's PITCH passes notes whose harmonics sit on the sine, which ring it louder (testComb holds
            // it to the loudest note held still), and EQ's LOW at +12 dB is the sine four times as big.
            const bool steeperByDesign = (kind == EffectKind::Chorus && p == 1) || (kind == EffectKind::Saturate && p <= 1) || (kind == EffectKind::Comb && p == 0) ||
                                         (kind == EffectKind::Eq && (p == 0 || p == 3)) ||
                                         kind == EffectKind::Fold || kind == EffectKind::Fuzz || kind == EffectKind::Ring || kind == EffectKind::Cross ||
                                         kind == EffectKind::Wear || (kind == EffectKind::Limiter && p == 0) || (kind == EffectKind::Master && p == 2) || kind == EffectKind::Reverse ||
                                         (kind == EffectKind::Bloom && p == 0) || kind == EffectKind::Pitch || // (PITCH: an octave up is twice as steep)
                                         (kind == EffectKind::Shimmer && p == 3) || // (SHIMMER's MIX up to full: its octaves of the sine held still there are 3.47, steeper than the sweep's 3.25)
                                         (kind == EffectKind::Reverb && p == 0) || // (ROOM's SIZE: the room bends in pitch as it changes size)
                                         (kind == EffectKind::Involution && p == 1) || // (RESONANCE's top: the module's self-oscillation, by design)
                                         (kind == EffectKind::Drive && (p == 0 || p == 3)) || (kind == EffectKind::Delay && p == 3); // (DRIVE squares the sine, OUTPUT doubles it; DELAY's MIX adds its echo)
            if (kind != EffectKind::Crush && !steeperByDesign) CHECK(jump < std::fmax(1.5, 1.05 * steady + 0.05)); // (no rougher than held still: DRIVE and DELAY are steeper than the sine held still) // (ROOM glides since 2026-12-01, FILTER, DRIVE and DELAY since later that day; CRUSH is steps by design)
        }
    }
}

// ---- CHORUS ---------------------------------------------------------------------------------

// A MOVING DELAY'S TIMES. Clicks go in, `every` samples apart; each comes
// back as a copy, and where the copy's weight is centred is how late it was
// just then (a cubic read keeps a click's centre exact, to a hundredth of a
// sample). One number for each click: the delay, in samples, of the copy
// found between `fromMs` and `toMs` after it. `sums` gets each copy's size.
static std::vector<double> delaysOf(const std::vector<float>& out, std::size_t every, double fromMs, double toMs, std::vector<double>* sums = nullptr, double rate = 48000.0) {
    std::vector<double> delays;
    const std::size_t from = static_cast<std::size_t>(fromMs * rate / 1000.0), to = static_cast<std::size_t>(toMs * rate / 1000.0);
    for (std::size_t click = 0; click + every <= out.size(); click += every) {
        double sum = 0.0, moment = 0.0;
        for (std::size_t i = from; i < to && i < every; ++i) {
            sum += out[click + i];
            moment += static_cast<double>(i) * out[click + i];
        }
        delays.push_back(sum != 0.0 ? moment / sum : 0.0);
        if (sums) sums->push_back(sum);
    }
    return delays;
}
// A run of clicks through an effect: both sides out.
static Stereo clicksThrough(Effect& effect, std::size_t every, double seconds, double rate = 48000.0) {
    Stereo io(static_cast<std::size_t>(seconds * rate) / every * every);
    for (std::size_t i = 0; i < io.frames(); i += every) io.l[i] = io.r[i] = 1.f;
    through(effect, io);
    return io;
}
// A WAVER: something read `dt` seconds apart that goes up and down. Its
// middle, how long one turn takes (from where it rises through its middle),
// and how far it swings each way and where in its turn it started (by
// laying a sine of that length against it).
struct Waver {
    double middle = 0.0, period = 0.0, swing = 0.0, phase = 0.0; // phase in turns, 0..1
};
static Waver waverOf(const std::vector<double>& v, double dt) {
    Waver w;
    if (v.size() < 8) return w;
    double low = v[0], high = v[0];
    for (double x : v) low = x < low ? x : low, high = x > high ? x : high;
    w.middle = 0.5 * (low + high);
    double first = -1.0, last = -1.0;
    int rises = 0;
    for (std::size_t i = 1; i < v.size(); ++i) {
        if (v[i - 1] < w.middle && v[i] >= w.middle) {
            const double at = (static_cast<double>(i - 1) + (w.middle - v[i - 1]) / (v[i] - v[i - 1])) * dt;
            if (first < 0.0) first = at;
            last = at;
            ++rises;
        }
    }
    if (rises < 2) return w;
    w.period = (last - first) / (rises - 1);
    // Over a whole number of turns, so the sine laid against it comes out exact.
    const std::size_t from = static_cast<std::size_t>(first / dt), to = static_cast<std::size_t>(last / dt);
    double re = 0.0, im = 0.0, mean = 0.0;
    for (std::size_t i = from; i < to; ++i) mean += v[i];
    mean /= static_cast<double>(to - from);
    for (std::size_t i = from; i < to; ++i) {
        const double a = 2.0 * kPi * static_cast<double>(i) * dt / w.period;
        re += (v[i] - mean) * std::sin(a);
        im += (v[i] - mean) * std::cos(a);
    }
    w.middle = mean;
    w.swing = 2.0 * std::sqrt(re * re + im * im) / static_cast<double>(to - from);
    w.phase = std::atan2(im, re) / (2.0 * kPi);
    if (w.phase < 0.0) w.phase += 1.0;
    return w;
}
// How far one waver is behind another, in turns, 0..1.
static double turnsBehind(const Waver& a, const Waver& b) {
    double d = a.phase - b.phase;
    while (d < 0.0) d += 1.0;
    while (d >= 1.0) d -= 1.0;
    return d;
}
// HOW ALIKE LEFT AND RIGHT ARE: 1 the same (no width), 0 unrelated.
static double alike(const std::vector<float>& a, const std::vector<float>& b, std::size_t from = 0) {
    double ab = 0.0, aa = 0.0, bb = 0.0;
    for (std::size_t i = from; i < a.size(); ++i) {
        ab += static_cast<double>(a[i]) * b[i];
        aa += static_cast<double>(a[i]) * a[i];
        bb += static_cast<double>(b[i]) * b[i];
    }
    return aa > 0.0 && bb > 0.0 ? ab / std::sqrt(aa * bb) : 1.0;
}

static const float kChorusType[4] = {0.1f, 0.3f, 0.6f, 0.9f}; // CHORUS, ENSEMBLE, VIBRATO, FLANGE
static float chorusRate(double hz) { return static_cast<float>(std::log(hz / 0.1) / std::log(80.0)); } // the RATE setting for a speed

static void testChorus() {
    const EffectKind kind = EffectKind::Chorus;
    // Its row: what a song stores.
    const EffectInfo& info = effectInfo(kind);
    CHECK(std::string(info.name) == "CHORUS" && std::string(info.word) == "chorus" && info.params == 4 && info.family == EffectFamily::Mod);
    CHECK(std::string(info.paramNames[0]) == "RATE" && std::string(info.paramNames[1]) == "DEPTH" && std::string(info.paramNames[2]) == "TYPE" && std::string(info.paramNames[3]) == "MIX");
    CHECK(info.defaults[0] == 0.4f && info.defaults[1] == 0.5f && info.defaults[2] == 0.f && info.defaults[3] == 0.8f);
    CHECK(effectChoices(kind, 2) == 4 && effectChoices(kind, 0) == 0 && effectChoices(kind, 1) == 0 && effectChoices(kind, 3) == 0);
    CHECK(reads(kind, 2, 0.f) == "CHORUS" && reads(kind, 2, 0.25f) == "ENSEMBLE" && reads(kind, 2, 0.5f) == "VIBRATO" && reads(kind, 2, 0.75f) == "FLANGE" && reads(kind, 2, 1.f) == "FLANGE");
    CHECK(reads(kind, 2, 0.24f) == "CHORUS" && reads(kind, 2, 0.49f) == "ENSEMBLE" && reads(kind, 2, 0.74f) == "VIBRATO");
    CHECK(reads(kind, 0, 0.f) == "0.10 HZ" && reads(kind, 0, 1.f) == "8.0 HZ" && reads(kind, 0, 0.4f) == "0.58 HZ" && reads(kind, 0, chorusRate(1.0)) == "1.0 HZ");
    CHECK(reads(kind, 1, 0.5f) == "50%" && reads(kind, 3, 0.8f) == "80%");

    const std::size_t every = 960; // a click every 20 ms: longer than the longest copy is late
    const double dt = every / 48000.0, ms = 48.0;
    // CHORUS. Three copies a side, at rest 7, 10.5 and 14 ms late, each
    // swinging 3 ms each way at DEPTH 100% (so 1.5 at 50%), at the speed RATE
    // reads, a third of a turn after one another; the right side a quarter
    // turn after the left. Today, RATE 0.58 HZ, DEPTH 50%:
    //   copy   at rest    swing     one turn    behind the first   right behind left
    //   1      7.00 ms    1.50 ms   1.733 s     0                  0.25 of a turn
    //   2     10.50       1.50      1.733       0.667              0.25
    //   3     14.00       1.50      1.733       0.333              0.25
    {
        std::unique_ptr<Effect> c = fresh(kind, 0.4f, 0.5f, kChorusType[0], 1.f);
        const Stereo out = clicksThrough(*c, every, 12.0);
        const double read = std::atof(reads(kind, 0, 0.4f).c_str()); // "0.58 HZ"
        const double windows[4] = {5.0, 8.75, 12.25, 16.0}, rest[3] = {7.0, 10.5, 14.0};
        Waver first;
        for (int v = 0; v < 3; ++v) {
            std::vector<double> sums;
            const Waver l = waverOf(delaysOf(out.l, every, windows[v], windows[v + 1], &sums), dt), r = waverOf(delaysOf(out.r, every, windows[v], windows[v + 1]), dt);
            if (v == 0) first = l;
            SAY("chorus   copy %d: at rest %.2f ms, swing %.2f ms, one turn %.3f s, %.3f of a turn behind the first; right %.3f behind left; each click comes back x %.3f\n", v + 1, l.middle / ms,
                l.swing / ms, l.period, turnsBehind(first, l), turnsBehind(l, r), sums[5]);
            CHECK(std::fabs(l.middle / ms - rest[v]) < 0.05 && std::fabs(r.middle / ms - rest[v]) < 0.05);
            CHECK(std::fabs(l.swing / ms - 1.5) < 0.03 && std::fabs(r.swing / ms - 1.5) < 0.03);
            CHECK(std::fabs(l.period * read - 1.0) < 0.05 && std::fabs(r.period * read - 1.0) < 0.05); // the speed on the screen, within a twentieth
            CHECK(std::fabs(l.period - 1.0 / (0.1 * std::pow(80.0, 0.4))) < 0.01);
            static const double behind[3] = {0.0, 2.0 / 3.0, 1.0 / 3.0};
            CHECK(std::fabs(turnsBehind(first, l) - behind[v]) < 0.01 || std::fabs(turnsBehind(first, l) - 1.0) < 0.01);
            CHECK(std::fabs(turnsBehind(l, r) - 0.25) < 0.01);
            // Each copy is a third of the power: the dry and the three together are as loud as the dry alone was.
            // (A copy whose delay is moving is squeezed or stretched by half a percent: the pitch bend.)
            bool third = true;
            for (double sum : sums) third = third && std::fabs(sum - std::sin(kPi / 4.0) / std::sqrt(3.0)) < 0.004;
            CHECK(third);
        }
        CHECK(std::fabs(out.l[0] - std::cos(kPi / 4.0)) < 1e-6 && out.l[1] == 0.f && out.l[200] == 0.f); // the dry click, and nothing till the first copy
    }
    // DEPTH is how far: nothing at 0 (the copies stand still), 3 ms at full.
    {
        std::unique_ptr<Effect> still = fresh(kind, 0.4f, 0.f, kChorusType[0], 1.f), full = fresh(kind, 0.4f, 1.f, kChorusType[0], 1.f);
        const Stereo a = clicksThrough(*still, every, 4.0);
        for (double d : delaysOf(a.l, every, 5.0, 8.75)) CHECK(std::fabs(d / ms - 7.0) < 0.001);
        CHECK(a.l == a.r); // and with nothing wavering there is no width
        // At full the copies' ranges cross, so only the first is read, on its early side: 7 - 3 = 4 ms.
        const Stereo b = clicksThrough(*full, every, 4.0);
        double earliest = 1e9;
        for (std::size_t click = 0; click < b.frames(); click += every)
            for (std::size_t i = 1; i < every; ++i)
                if (b.l[click + i] != 0.f) {
                    earliest = i < earliest ? static_cast<double>(i) : earliest;
                    break;
                }
        SAY("chorus   DEPTH 100%%: the earliest a copy comes back is %.2f ms\n", earliest / ms);
        CHECK(earliest / ms > 3.9 && earliest / ms < 4.1);
    }
    // Above 1 Hz the swing shrinks as the speed rises, so the pitch bends
    // by the same amount: swing x speed stays what it is at 1 Hz.
    //   Today, DEPTH 100%: 1 Hz 3.00 ms; 2 Hz 1.50; 4 Hz 0.75; 8 Hz 0.375.
    for (double hz : {0.25, 1.0, 2.0, 4.0, 8.0}) {
        std::unique_ptr<Effect> c = fresh(kind, chorusRate(hz), 1.f, kChorusType[2], 1.f); // VIBRATO: one copy, easy to read
        const std::size_t close = 480;
        const Stereo out = clicksThrough(*c, close, hz < 1.0 ? 14.0 : 5.0);
        const Waver w = waverOf(delaysOf(out.l, close, 0.5, 9.9), close / 48000.0);
        const double want = 4.0 * (hz > 1.0 ? 1.0 / hz : 1.0);
        SAY("vibrato  RATE %.2f Hz: one turn %.4f s, at rest %.2f ms, swing %.3f ms\n", hz, w.period, w.middle / ms, w.swing / ms);
        CHECK(std::fabs(w.period * hz - 1.0) < 0.02 && std::fabs(w.swing / ms - want) < 0.03 * want && std::fabs(w.middle / ms - 5.0) < 0.05);
        const double read = std::atof(reads(kind, 0, chorusRate(hz)).c_str());
        CHECK(std::fabs(w.period * read - 1.0) < 0.05);
    }
    // ENSEMBLE: the three copies each at a speed of its own (1, 1.29 and 0.77 times RATE), 2.5 ms at full.
    {
        std::unique_ptr<Effect> c = fresh(kind, chorusRate(1.0), 0.5f, kChorusType[1], 1.f);
        const Stereo out = clicksThrough(*c, every, 12.0);
        const double windows[4] = {5.0, 8.75, 12.25, 16.0}, speeds[3] = {1.0, 1.29, 0.77};
        for (int v = 0; v < 3; ++v) {
            const Waver l = waverOf(delaysOf(out.l, every, windows[v], windows[v + 1]), dt), r = waverOf(delaysOf(out.r, every, windows[v], windows[v + 1]), dt);
            SAY("ensemble copy %d: one turn %.3f s (%.3f Hz), swing %.2f ms, right %.3f of a turn behind left\n", v + 1, l.period, 1.0 / l.period, l.swing / ms, turnsBehind(l, r));
            CHECK(std::fabs(l.period * speeds[v] - 1.0) < 0.02 && std::fabs(l.swing / ms - 1.25) < 0.04 && std::fabs(turnsBehind(l, r) - 0.25) < 0.01);
        }
    }
    // VIBRATO: one copy, and at full MIX no dry sound at all; left and right in
    // step (it is one pitch). A 1 kHz sine comes out wavering in pitch, at the
    // speed RATE reads, by 2 pi x speed x swing: at 5 Hz and DEPTH 50% the swing
    // is 0.4 ms, so 1.26% each way (22 cents). Today: 987.4 to 1012.6 Hz, 5.00 Hz.
    {
        std::unique_ptr<Effect> v = fresh(kind, chorusRate(5.0), 0.5f, kChorusType[2], 1.f);
        const std::vector<float> click = impulseOf(*v, 0.1);
        CHECK(click[0] == 0.f && echoAt(click, 0) > 200); // no dry sound
        Stereo io(48000 * 3);
        io.l = io.r = sineOf(1000.0, 0.5, io.frames());
        v->reset();
        through(*v, io);
        CHECK(io.l == io.r);
        std::vector<double> when;
        const std::vector<double> hz = pitchAsItGoes(io.l, 4800, 4, &when);
        const Waver w = waverOf(hz, when[1] - when[0]);
        double low = 1e9, high = 0.0;
        for (double f : hz) low = f < low ? f : low, high = f > high ? f : high;
        SAY("vibrato  a 1 kHz sine at 5 Hz, DEPTH 50%%: %.1f to %.1f Hz, wavering at %.2f Hz\n", low, high, 1.0 / w.period);
        const double bend = 2.0 * kPi * 5.0 * 0.0004 * 1000.0; // 12.6 Hz
        CHECK(std::fabs((high - 1000.0) - bend) < 0.05 * bend && std::fabs((1000.0 - low) - bend) < 0.05 * bend);
        CHECK(std::fabs(w.period * std::atof(reads(kind, 0, chorusRate(5.0)).c_str()) - 1.0) < 0.05);
        // Half way up MIX it is half dry and half the copy.
        std::unique_ptr<Effect> half = fresh(kind, chorusRate(5.0), 0.f, kChorusType[2], 0.5f);
        const std::vector<float> both = impulseOf(*half, 0.1);
        CHECK(both[0] == 0.5f && std::fabs(both[240] - 0.5f) < 1e-6f);
    }
    // FLANGE: one very short copy, 2.2 ms at rest, swinging 1.9 ms each way at
    // full, and fed back into itself: each time round is 0.6 of the last.
    {
        std::unique_ptr<Effect> still = fresh(kind, 0.4f, 0.f, kChorusType[3], 1.f);
        const std::vector<float> ir = impulseOf(*still, 0.1);
        const std::size_t round = static_cast<std::size_t>(2.2 * ms + 0.5); // 106 samples
        std::vector<double> size;
        for (int n = 1; n <= 4; ++n) {
            double sum = 0.0;
            for (std::size_t i = n * round - round / 2; i < n * round + round / 2; ++i) sum += ir[i];
            size.push_back(sum);
        }
        SAY("flange   at rest: copies %.4f, %.4f, %.4f, %.4f (each x %.3f of the last)\n", size[0], size[1], size[2], size[3], size[1] / size[0]);
        CHECK(std::fabs(size[0] - std::sin(kPi / 4.0)) < 0.002);
        for (int n = 1; n < 4; ++n) CHECK(std::fabs(size[static_cast<std::size_t>(n)] / size[static_cast<std::size_t>(n - 1)] - 0.6) < 0.005);
        std::unique_ptr<Effect> moving = fresh(kind, 0.4f, 0.25f, kChorusType[3], 1.f);
        const Stereo out = clicksThrough(*moving, every, 12.0);
        const Waver l = waverOf(delaysOf(out.l, every, 1.0, 3.2), dt), r = waverOf(delaysOf(out.r, every, 1.0, 3.2), dt);
        SAY("flange   DEPTH 25%%: at rest %.2f ms, swing %.3f ms, right %.3f of a turn behind left\n", l.middle / ms, l.swing / ms, turnsBehind(l, r));
        CHECK(std::fabs(l.middle / ms - 2.2) < 0.03 && std::fabs(l.swing / ms - 0.475) < 0.02 && std::fabs(turnsBehind(l, r) - 0.25) < 0.01);
    }
    // WIDTH and LOUDNESS, with the same noise on both sides going in.
    // "Alike" is 1 when left and right are the same and 0 when unrelated. Today, MIX 100%:
    //             alike    louder than it went in
    //   CHORUS     0.55    -0.4 dB
    //   ENSEMBLE   0.55    -0.4
    //   VIBRATO    1.00    -0.9   (in step: no width)
    //   FLANGE     0.46    +0.4   (the feedback)
    // The dry sound and the copies together are as loud as the dry alone, but
    // for this: a copy read between samples loses a little of the very top
    // (noise is all top, so it shows here: 0.9 dB for a copy by itself; a
    // sine at 1 kHz loses nothing).
    {
        static const double wantAlike[4] = {0.55, 0.55, 1.0, 0.46}, wantLouder[4] = {-0.4, -0.4, -0.9, 0.4};
        for (int type = 0; type < 4; ++type) {
            std::unique_ptr<Effect> c = fresh(kind, 0.4f, 0.5f, kChorusType[type], 1.f);
            Stereo io(48000 * 6);
            Noise noise(77u);
            for (std::size_t i = 0; i < io.frames(); ++i) io.l[i] = io.r[i] = 0.25f * noise.next();
            const double in = rmsOf(io.l);
            through(*c, io);
            const double same = alike(io.l, io.r, 4800), louder = dB(rmsOf(io.l, 4800) / in);
            SAY("chorus   type %d: left and right alike %.2f, %.1f dB louder than it went in\n", type, same, louder);
            CHECK(std::fabs(same - wantAlike[type]) < 0.04 && std::fabs(louder - wantLouder[type]) < 0.4);
            if (type == 2) CHECK(io.l == io.r);
        }
    }
    // MIX at 0 is the sound untouched, to the sample, in every type; and it
    // has been listening all the while (turned up, the copies are already there).
    for (int type = 0; type < 4; ++type) {
        std::unique_ptr<Effect> c = fresh(kind, 0.4f, 1.f, kChorusType[type], 0.f);
        const Stereo in = pinInput(48000.f);
        Stereo out = in;
        through(*c, out);
        CHECK(out.l == in.l && out.r == in.r);
    }
    // Turned down to 0 while it sounds, MIX gets there, exactly, and soon.
    {
        std::unique_ptr<Effect> c = fresh(kind, 0.4f, 1.f, kChorusType[0], 1.f);
        Noise noise(31u);
        Stereo in(96000);
        for (std::size_t i = 0; i < in.frames(); ++i) in.l[i] = in.r[i] = 0.3f * noise.next();
        Stereo out = in;
        through(*c, out, 0, 24000);
        c->setParam(3, 0.f);
        through(*c, out, 24000, 96000);
        bool same = true;
        for (std::size_t i = 48000; i < 96000; ++i) same = same && out.l[i] == in.l[i] && out.r[i] == in.r[i];
        CHECK(same && out.l[24100] != in.l[24100]);
    }
    // MIX part way: at 50% the dry sound is cos(pi/8) = 0.924 and the copies sin(pi/8) = 0.383 between them.
    {
        std::unique_ptr<Effect> c = fresh(kind, 0.4f, 0.f, kChorusType[0], 0.5f);
        const std::vector<float> ir = impulseOf(*c, 0.05);
        CHECK(std::fabs(ir[0] - std::cos(kPi / 8.0)) < 1e-6 && std::fabs(ir[336] - std::sin(kPi / 8.0) / std::sqrt(3.0)) < 1e-6 && std::fabs(ir[504] - ir[336]) < 1e-6 && std::fabs(ir[672] - ir[336]) < 1e-6);
    }
    // Each side is its own: a sound on the left only leaves the right silent, FLANGE's feedback included.
    {
        std::unique_ptr<Effect> c = fresh(kind, 0.4f, 1.f, kChorusType[3], 1.f);
        Stereo io(48000);
        Noise noise(32u);
        for (std::size_t i = 0; i < 24000; ++i) io.l[i] = 0.3f * noise.next();
        through(*c, io);
        CHECK(peakOf(io.r) == 0.f && peakOf(io.l) > 0.2f);
    }
    // A setting thrown from one end to the other in one go is a slide too:
    // nothing steeper than the sound is anyway. (With the glide taken out, MIX
    // thrown open steps by 40 of the sine's own; TYPE by 60.)
    for (int p = 0; p < 4; ++p) {
        std::unique_ptr<Effect> c = fresh(kind, 0.4f, 0.5f, 0.f, p == 3 ? 0.f : 1.f);
        Stereo io(48000);
        io.l = io.r = sineOf(100.0, 0.5, 48000);
        through(*c, io, 0, 24000);
        c->setParam(p, 1.f);
        through(*c, io, 24000, 48000);
        const double jump = largestJump(io.l, 23999, 48000) / sineStep(100.0, 0.5);
        SAY("chorus   %s thrown to the top at once: %.2f\n", info.paramNames[p], jump);
        CHECK(jump < 2.0);
    }
    // The same at any sample rate: 7 ms is 7 ms.
    {
        std::unique_ptr<Effect> c = makeEffect(kind, 96000.f, 120.f);
        c->setParam(1, 0.f);
        c->setParam(3, 1.f);
        Stereo io(9600);
        io.l[0] = io.r[0] = 1.f;
        through(*c, io);
        CHECK(echoAt(io.l, 0) >= 671 && echoAt(io.l, 0) <= 672 && io.l[672] > 0.3f);
    }
    // However the sound is cut into blocks, the same to the last bit.
    {
        Stereo whole = pinInput(48000.f), cut = whole, big = whole;
        through(*fresh(kind, 0.7f, 0.8f, kChorusType[3], 1.f), whole);
        std::unique_ptr<Effect> c = fresh(kind, 0.7f, 0.8f, kChorusType[3], 1.f), d = fresh(kind, 0.7f, 0.8f, kChorusType[3], 1.f);
        for (std::size_t at = 0, n = 1; at < cut.frames(); at += n, n = n % 61 + 1) {
            if (at + n > cut.frames()) n = cut.frames() - at;
            c->process(cut.l.data() + at, cut.r.data() + at, static_cast<int>(n));
        }
        d->process(big.l.data(), big.r.data(), static_cast<int>(big.frames()));
        CHECK(cut.l == whole.l && cut.r == whole.r && big.l == whole.l && big.r == whole.r);
    }
    // A reset is a fresh start: the same sound again, to the bit.
    {
        std::unique_ptr<Effect> c = fresh(kind, 0.7f, 0.8f, kChorusType[3], 1.f);
        Stereo a = pinInput(48000.f), b = a, cut = a;
        through(*c, a);
        through(*c, cut, 0, 12000); // reset in the middle of a sound: nothing of it is left over
        c->reset();
        through(*c, b);
        CHECK(a.l == b.l && a.r == b.r);
    }
}

static void testFilterLevels() {
    // Level in and out at a frequency. CUTOFF 0.5: 30 Hz * 2^4.75 = 807 Hz. RESONANCE 0.2 (Q about 1).
    // (The 6400 Hz column is lower than a textbook filter's: this kind bends toward
    // silence at half the sample rate.)
    const double corner = 30.0 * std::pow(2.0, 4.75);
    CHECK(std::fabs(corner - 807.0) < 1.0);
    struct Row { const char* name; float type; double at100, at800, at1600, at6400; };
    // Today, in dB:            100 Hz   800 Hz  1600 Hz  6400 Hz
    //   LOW 12 DB                0.1     -0.3   -11.1    -37.0
    //   LOW 24 DB                0.1     -3.2   -23.3    -74.0
    //   BAND PASS              -17.7      0.0    -4.8    -18.1
    //   HIGH PASS              -36.2     -0.4     0.8      0.1
    const Row rows[4] = {{"LOW 12 DB", 0.1f, 0.1, -0.3, -11.1, -37.0}, {"LOW 24 DB", 0.3f, 0.1, -3.2, -23.3, -74.0}, {"BAND PASS", 0.5f, -17.7, 0.0, -4.8, -18.1}, {"HIGH PASS", 0.9f, -36.2, -0.4, 0.8, 0.1}};
    for (const Row& row : rows) {
        std::unique_ptr<Effect> f = fresh(EffectKind::Filter, 0.5f, 0.2f, row.type, 1.f);
        const double got[4] = {levelAt(*f, 100), levelAt(*f, 800), levelAt(*f, 1600), levelAt(*f, 6400)};
        SAY("filter   %-10s %7.1f %7.1f %7.1f %7.1f dB at 100, 800, 1600, 6400 Hz\n", row.name, got[0], got[1], got[2], got[3]);
        CHECK(std::fabs(got[0] - row.at100) < 0.3 && std::fabs(got[1] - row.at800) < 0.3 && std::fabs(got[2] - row.at1600) < 0.3 && std::fabs(got[3] - row.at6400) < 0.5);
    }
    // The slopes their names promise, an octave apart well above the corner:
    // 12 dB an octave, and 24. Today 13.0 and 25.9, between 3200 and 6400 Hz.
    std::unique_ptr<Effect> two = fresh(EffectKind::Filter, 0.5f, 0.2f, 0.1f, 1.f), four = fresh(EffectKind::Filter, 0.5f, 0.2f, 0.3f, 1.f);
    const double slope2 = levelAt(*two, 3200) - levelAt(*two, 6400), slope4 = levelAt(*four, 3200) - levelAt(*four, 6400);
    SAY("filter   slopes %.1f and %.1f dB an octave\n", slope2, slope4);
    CHECK(slope2 > 11.5 && slope2 < 13.5 && slope4 > 23.0 && slope4 < 27.0);
    // RESONANCE at full is a peak at the corner of about Q = 12 (21.6 dB).
    std::unique_ptr<Effect> ringing = fresh(EffectKind::Filter, 0.5f, 1.f, 0.1f, 1.f);
    const double peak = levelAt(*ringing, 807, 0.02);
    SAY("filter   resonance at full: %.1f dB at the corner\n", peak);
    CHECK(peak > 20.5 && peak < 22.5);
    // The tool reads a plain gain right: DRIVE with nothing but OUTPUT at 25% is half, -6.02 dB.
    std::unique_ptr<Effect> half = fresh(EffectKind::Drive, 0.f, 1.f, 0.f, 0.25f);
    CHECK(std::fabs(levelAt(*half, 1000) + 6.02) < 0.01);
}

static void testDriveHarmonics() {
    // A 4186 Hz sine (the top C of a piano) at half scale. DRIVE's curve is
    // the same either side of zero, so it makes odd harmonics only: the third
    // at 12558 Hz and the fifth at 20930. The seventh would be 29302 Hz, which
    // 48 kHz cannot hold: it folds back to 18698 Hz. That is aliasing.
    //
    // Today, in dB against the sine going in (TONE fully up, MIX full, OUTPUT 100%). Rebuilt 2026-12-01
    // (drive-quality.md): averaged at twice the rate, the sine held level. Before, std::tanh at the plain rate:
    //   DRIVE    sine   2nd     3rd     5th    loudest fold-back    everything not a harmonic
    //   35%       1.0   none   -15.9   -30.3    -43.8 at 18698 Hz     -43.6      (before)
    //   81%      -5.0   none   -15.5   -21.0    -24.6 at 18698 Hz     -21.3      (before)
    //   100%     -8.0   none   -18.3   -23.3    -26.4 at 18698 Hz     -21.7      (before)
    //   35%      -0.3   none   -17.4   -31.9   -107.6 at 18698 Hz    -107.5
    //   81%      -0.8   none   -11.5   -17.5    -52.2 at 16466 Hz     -49.6
    //   100%     -1.0   none   -11.5   -17.0    -44.8 at 16466 Hz     -42.1
    // At 81% the loudest fold-back is now 41 dB under the third harmonic (9 before) and all of it together 49
    // under the sine (16 before): 28 dB less. (The sine is a little under 0 dB here: at 4186 Hz the harmonics
    // the sample rate has no room for are lost, as SATURATE's.)
    struct Row { float drive; double sine, third, fifth, alias, rest; };
    const Row rows[3] = {{0.35f, -0.3, -17.4, -31.9, -107.6, -107.5}, {0.81f, -0.8, -11.5, -17.5, -52.2, -49.6}, {1.f, -1.0, -11.5, -17.0, -44.8, -42.1}};
    for (const Row& row : rows) {
        std::unique_ptr<Effect> d = fresh(EffectKind::Drive, row.drive, 1.f, 1.f, 0.5f);
        const Harmonics h = harmonicsOf(*d, 4186, 0.5);
        SAY("drive    %3.0f%%  sine %6.1f  2nd %6.1f  3rd %6.1f  5th %6.1f  fold-back %6.1f at %.0f Hz  rest %6.1f\n", row.drive * 100.0, h.part[1], h.part[2], h.part[3], h.part[5],
            h.alias, h.aliasHz, h.rest);
        CHECK(std::fabs(h.part[1] - row.sine) < 0.3 && std::fabs(h.part[3] - row.third) < 0.5 && std::fabs(h.part[5] - row.fifth) < 0.5);
        CHECK(h.alias < row.alias + 2.0 && h.rest < row.rest + 2.0); // no worse than written down
        if (row.alias > -90.0) CHECK(std::fabs(h.alias - row.alias) < 2.0 && std::fabs(h.rest - row.rest) < 2.0);
        CHECK(h.part[2] < -100.0 && h.part[4] < -100.0); // no even harmonics
        CHECK(h.part[6] == -600.0);                       // the sixth is above the top: not measured
        CHECK(h.rest - h.part[1] < -40.0);                // the old one's was -22 at 81%
        CHECK(std::fabs(h.strongest - h.part[3]) < 1e-9);
    }
    // The tool on something with no harmonics at all: a filter passes a sine as a sine.
    std::unique_ptr<Effect> f = fresh(EffectKind::Filter, 1.f, 0.f, 0.1f, 1.f);
    const Harmonics clean = harmonicsOf(*f, 4186, 0.5);
    SAY("filter   a sine through it: 3rd %.1f, fold-back %.1f, rest %.1f\n", clean.part[3], clean.alias, clean.rest);
    CHECK(clean.part[3] < -100.0 && clean.alias < -100.0 && clean.rest < -100.0 && std::fabs(clean.part[1]) < 1.0);
    // CRUSH at 1 in 4 is fold-back by design: what is not the sine or a harmonic is
    // only 4.9 dB under the sine going in. (Its fold-back is around its own
    // slower rate, not the sample rate, so `rest` is the number to read, not `alias`.)
    std::unique_ptr<Effect> c = fresh(EffectKind::Crush, 0.f, 0.376f, 1.f);
    const Harmonics crushed = harmonicsOf(*c, 4186, 0.5);
    SAY("crush    1 in 4: sine %.1f, rest %.1f\n", crushed.part[1], crushed.rest);
    CHECK(std::fabs(crushed.rest + 4.9) < 1.0 && std::fabs(crushed.part[1] + 1.7) < 0.5);
}

static void testDelayEchoes() {
    // When each echo lands: TIME in steps (sixteenths) at the tempo, to the sample.
    const float times[6] = {0.05f, 0.2f, 0.4f, 0.5f, 0.7f, 1.f};
    const int steps[6] = {1, 2, 3, 4, 6, 8};
    for (float tempo : {90.f, 120.f, 174.f}) {
        for (int i = 0; i < 6; ++i) {
            std::unique_ptr<Effect> d = fresh(EffectKind::Delay, times[i], 0.5f, 1.f, 1.f, tempo);
            const long want = std::lround(steps[i] * 15.0 / tempo * 48000.0);
            const std::vector<float> ir = impulseOf(*d, 3.0 * static_cast<double>(want) / 48000.0 + 0.1);
            const long first = echoAt(ir, 0);
            CHECK(first == want);
            CHECK(echoAt(ir, static_cast<std::size_t>(first + want / 2)) == 2 * want); // and the echo's echo
            CHECK(delaySteps(times[i]) == steps[i]);
        }
    }
    // A quarter note at 120: 24000 samples, half a second.
    // How much quieter each echo is: FEEDBACK times 0.9, whatever TONE does to its shape.
    //   Today: FEEDBACK 50% -> 0.450 (-6.9 dB an echo); 100% -> 0.900 (-0.9 dB); 0 -> one echo and no more.
    for (float tone : {0.f, 0.6f, 1.f}) {
        for (float feedback : {0.25f, 0.5f, 1.f}) {
            std::unique_ptr<Effect> d = fresh(EffectKind::Delay, 0.5f, feedback, tone, 1.f);
            const std::vector<float> ir = impulseOf(*d, 2.6);
            const double gain = echoGain(ir, 24000, 1), next = echoGain(ir, 24000, 2);
            SAY("delay    feedback %3.0f%% tone %3.0f%%: each echo x %.4f, then x %.4f (%.2f dB)\n", feedback * 100.0, tone * 100.0, gain, next, dB(gain));
            CHECK(std::fabs(gain - 0.9 * feedback) < 0.002 && std::fabs(next - 0.9 * feedback) < 0.002);
        }
    }
    std::unique_ptr<Effect> once = fresh(EffectKind::Delay, 0.5f, 0.f, 1.f, 1.f);
    const std::vector<float> ir = impulseOf(*once, 1.6);
    CHECK(ir[24000] == 1.f && echoAt(ir, 24000) == -1 && echoGain(ir, 24000, 1) == 0.0);
    // TONE dulls the repeats: the first echo is the click itself, and the second is spread out and lower.
    std::unique_ptr<Effect> dull = fresh(EffectKind::Delay, 0.5f, 1.f, 0.f, 1.f);
    const std::vector<float> dulled = impulseOf(*dull, 1.1);
    CHECK(dulled[24000] == 1.f && std::fabs(dulled[48000]) < 0.1f && std::fabs(dulled[48000]) > 0.01f);
}

static void testReverbTail() {
    // An impulse, MIX full. ROOM on the 16-line engine (2026-12-01; DAMPING 50%). SIZE is the room's size and
    // how long it rings: 0.3 to 2.4 s in the middle (0.3 x 8 ^ SIZE); all pitches together, as here, a little
    // less (the highs go sooner):
    //   SIZE     RT60       within 60 dB of its loudest for    echoes in the first 100 ms
    //   0%       0.25 s          0.28 s                           1450   (0.28 and 0.30 s before the 20 Hz cut)
    //   60%      0.85 s          0.83 s                           1476
    //   100%     2.00 s          1.82 s                           1473
    // (The old Schroeder ROOM: 0.59, 1.44 and 10.8 s, 0.51, 1.15 and 6.5 s, about 200 echoes at every SIZE.)
    struct Row { float size; double rt, tail; };
    const Row rows[3] = {{0.f, 0.25, 0.28}, {0.6f, 0.85, 0.83}, {1.f, 2.00, 1.82}};
    double last = 0.0;
    for (const Row& row : rows) {
        std::unique_ptr<Effect> r = fresh(EffectKind::Reverb, row.size, 0.5f, 1.f);
        const std::vector<float> ir = impulseOf(*r, 30.0);
        const double rt = rt60(ir), tail = tailSeconds(ir);
        SAY("reverb   size %3.0f%%: RT60 %.2f s, tail %.2f s, %d echoes in the first 100 ms\n", row.size * 100.0, rt, tail, echoesIn(ir, 0.0005, 0.1));
        CHECK(std::fabs(rt - row.rt) < 0.06 * row.rt && std::fabs(tail - row.tail) < 0.08 * row.tail);
        CHECK(rt > last);
        last = rt;
        const int echoes = echoesIn(ir, 0.0005, 0.1);
        CHECK(echoes > 1300 && echoes < 1600);
    }
    // More DAMPING: a shorter tail (the top dies sooner). Today 0.91 s at none, 0.74 s at full (1.54 and 1.27 s before 2026-12-01).
    std::unique_ptr<Effect> bright = fresh(EffectKind::Reverb, 0.6f, 0.f, 1.f), dark = fresh(EffectKind::Reverb, 0.6f, 1.f, 1.f);
    const double brightRt = rt60(impulseOf(*bright, 12.0)), darkRt = rt60(impulseOf(*dark, 12.0));
    SAY("reverb   size 60%%: RT60 %.2f s bright, %.2f s damped\n", brightRt, darkRt);
    CHECK(brightRt > darkRt + 0.1 && darkRt > 0.6);
    // The tools on tails whose answer is known. A tail falling 60 dB a second: RT60 is 1 s.
    std::vector<float> made(96000);
    Noise noise(7u);
    for (std::size_t i = 0; i < made.size(); ++i) made[i] = noise.next() * static_cast<float>(std::pow(10.0, -3.0 * static_cast<double>(i) / 48000.0));
    CHECK(std::fabs(rt60(made, 0) - 1.0) < 0.03);
    CHECK(tailSeconds(made, 60.0, 0) > 0.9 && tailSeconds(made, 60.0, 0) <= 1.0 && tailSeconds(made, 30.0, 0) > 0.4 && tailSeconds(made, 30.0, 0) <= 0.5);
    std::vector<float> nothing(1000, 0.f), click(1000, 0.f);
    click[0] = 1.f;
    click[300] = 0.5f;
    click[301] = -0.25f;
    click[303] = 0.1f;
    CHECK(rt60(nothing) == 0.0 && tailSeconds(nothing) == 0.0 && echoesIn(nothing, 0.0, 1.0) == 0 && echoAt(nothing, 0) == -1);
    CHECK(echoesIn(click, 0.0, 1.0) == 2 && echoesIn(click, 0.0063, 1.0) == 1 && echoesIn(click, 0.007, 1.0) == 0); // 300 and 303 stand above their neighbours; 301 does not
    CHECK(echoAt(click, 0) == 300 && echoAt(click, 300) == 301 && echoAt(click, 301) == 303 && echoAt(click, 303) == -1);
    // ...and the click finder and the one-frequency meter.
    CHECK(largestJump(click) == 1.f && largestJump(nothing) == 0.f && largestJump(click, 304) == 0.f && largestJump(click, 302) == 0.1f);
    const std::vector<float> tone = sineOf(100.0, 0.5, 48000);
    CHECK(std::fabs(largestJump(tone) / sineStep(100.0, 0.5) - 1.0) < 1e-3);
    CHECK(std::fabs(partAt(tone.data(), 48000, 100.0) - 0.5) < 1e-6 && partAt(tone.data(), 48000, 200.0) < 1e-6 && partAt(tone.data(), 48000, 101.0) < 1e-6);
}

// ---- tools for the effects that glide (TAPE, HALL) ------------------------------------------------

// The wet sound alone: what came out, less what went in. (In a slot TAPE
// keeps the dry sound whole, so this is its echoes times MIX.)
static std::vector<float> wetOf(Effect& effect, const std::vector<float>& in, std::vector<float>* out = nullptr) {
    Stereo io(in.size());
    io.l = io.r = in;
    through(effect, io);
    if (out) *out = io.l;
    std::vector<float> wet(in.size());
    for (std::size_t i = 0; i < in.size(); ++i) wet[i] = io.l[i] - in[i];
    return wet;
}

// A click of a chosen size (impulseOf's is 1, which a ceiling would bend).
static std::vector<float> clickOf(Effect& effect, double seconds, float size) {
    Stereo io(static_cast<std::size_t>(seconds * 48000.0));
    io.l[0] = io.r[0] = size;
    through(effect, io);
    return io.l;
}

// Where the loudest sample is between two places, or -1 if all is silent.
static long peakAt(const std::vector<float>& v, std::size_t from, std::size_t to) {
    long at = -1;
    float peak = 0.f;
    for (std::size_t i = from; i < to && i < v.size(); ++i)
        if (std::fabs(v[i]) > peak) peak = std::fabs(v[i]), at = static_cast<long>(i);
    return at;
}

// A DELAY'S FEEDBACK AT ONE FREQUENCY: how much of echo `which` is in the
// next, at `hz`, with echoes every `every` samples (a whole number of cycles
// of `hz`). echoGain adds an echo up, which a low cut in the loop brings to
// nothing; this does not mind.
static double echoGainAt(const std::vector<float>& ir, std::size_t every, double hz, int which = 1) {
    // Each echo is looked for half a gap either side of where it is due, so one that comes a little early is still whole.
    const std::size_t from = static_cast<std::size_t>(which) * every - every / 2;
    if (from + 2 * every > ir.size()) return 0.0;
    const double first = partAt(ir.data() + from, every, hz);
    return first > 0.0 ? partAt(ir.data() + from + every, every, hz) / first : 0.0;
}

// What a 6 dB an octave cut with its corner at `corner` leaves at `hz`:
// the high cut, and (low: true) the low cut. Exact for the kind used here.
static double cutAt(double corner, double hz, bool low = false, double rate = 48000.0) {
    const double a = 1.0 - std::exp(-2.0 * kPi * corner / rate), w = 2.0 * kPi * hz / rate;
    const double re = 1.0 - (1.0 - a) * std::cos(w), im = (1.0 - a) * std::sin(w); // 1 - (1-a)/z
    const double pass = a / std::sqrt(re * re + im * im);
    if (!low) return pass;
    // 1 - a / (1 - (1-a)/z) = (1-a)(1 - 1/z) / (1 - (1-a)/z)
    return (1.0 - a) * 2.0 * std::sin(0.5 * w) / std::sqrt(re * re + im * im);
}

// THE DELAY OF A SINE AS IT WANDERS: `wet` is a sine at `hz` (48 whole
// samples to a cycle or a divisor of 480) coming out late by an amount that
// moves. One reading every 10 ms, in samples, give or take a whole number of
// cycles: only how it MOVES is meant.
static std::vector<double> delayTrack(const std::vector<float>& wet, double hz, std::size_t from, std::size_t to) {
    std::vector<double> track;
    const double w = 2.0 * kPi * hz / 48000.0;
    double last = 0.0, turns = 0.0;
    for (std::size_t at = from; at + 480 <= to && at + 480 <= wet.size(); at += 480) {
        double re = 0.0, im = 0.0;
        for (std::size_t i = at; i < at + 480; ++i) {
            re += wet[i] * std::cos(w * static_cast<double>(i));
            im += wet[i] * std::sin(w * static_cast<double>(i));
        }
        const double angle = std::atan2(-re, im); // sin(w(n - d)): w d
        if (!track.empty()) {
            if (angle - last > kPi) turns -= 2.0 * kPi;
            if (angle - last < -kPi) turns += 2.0 * kPi;
        }
        last = angle;
        track.push_back((angle + turns) / w);
    }
    return track;
}
struct Wander {
    double depth = 0.0; // samples either way
    double hz = 0.0;    // how often it goes round
    double cents = 0.0; // the most the pitch is off, either way
};
static Wander wanderOf(const std::vector<double>& track) {
    Wander result;
    if (track.size() < 3) return result;
    double low = track[0], high = track[0], mean = 0.0, steepest = 0.0;
    for (double d : track) low = d < low ? d : low, high = d > high ? d : high, mean += d / static_cast<double>(track.size());
    for (std::size_t i = 1; i < track.size(); ++i) steepest = std::fmax(steepest, std::fabs(track[i] - track[i - 1]) / 480.0);
    result.depth = 0.5 * (high - low);
    result.cents = 1200.0 * std::log2(1.0 + steepest);
    double firstUp = -1.0, lastUp = -1.0;
    int ups = 0;
    for (std::size_t i = 1; i < track.size(); ++i) {
        if (track[i - 1] < mean && track[i] >= mean) {
            const double at = static_cast<double>(i - 1) + (mean - track[i - 1]) / (track[i] - track[i - 1]);
            if (firstUp < 0.0) firstUp = at;
            lastUp = at;
            ++ups;
        }
    }
    if (ups >= 2) result.hz = (ups - 1) / ((lastUp - firstUp) * 0.01);
    return result;
}

// How long a block takes, in microseconds, over `count` blocks of silence.
// (The quickest of five runs: a busy machine takes the processor away for a moment, and that is
// not the effect being slow. The whole test suite runs at once, and other builds may be going.)
static double blocksOfSilence(Effect& effect, int count) {
    Stereo io(kMaxBlock);
    double best = 1e30;
    for (int part = 0; part < 5; ++part) {
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < count / 5; ++i) {
            io.l.assign(kMaxBlock, 0.f);
            io.r.assign(kMaxBlock, 0.f);
            effect.process(io.l.data(), io.r.data(), kMaxBlock);
        }
        best = std::fmin(best, std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / (count / 5));
    }
    return best;
}
// A TAIL DOES NOT SLOW DOWN, with the processor's flush-to-zero OFF (as the
// app has it): a click, then `seconds` of silence timed a second at a time.
// `early` is the first second, `slowest` the worst, `late` the last.
struct TailTimes { double early, slowest, late; };
static TailTimes tailTimes(Effect& effect, int seconds) {
    CHECK(!denormalsFlushed());
    Stereo io(kMaxBlock);
    io.l[0] = io.r[0] = 1.f;
    effect.process(io.l.data(), io.r.data(), kMaxBlock);
    TailTimes t = {blocksOfSilence(effect, 750), 0.0, 0.0};
    for (int second = 0; second < seconds; ++second) t.slowest = std::fmax(t.slowest, blocksOfSilence(effect, 750));
    t.late = blocksOfSilence(effect, 750);
    return t;
}
// THE SAME WITH FLUSH-TO-ZERO ON OR OFF, to the last bit: the pinned input,
// then `seconds` of nothing. (The old five are not: see testFlushToZero.)
static bool sameFlushed(EffectKind kind, float a, float b, float c, float d, double seconds) {
    Stereo plain = pinInput(48000.f);
    plain.l.resize(plain.l.size() + static_cast<std::size_t>(seconds * 48000.0), 0.f);
    plain.r.resize(plain.l.size(), 0.f);
    Stereo flushed = plain;
    through(*fresh(kind, a, b, c, d), plain);
    {
        const FlushDenormals on;
        through(*fresh(kind, a, b, c, d), flushed);
    }
    return std::memcmp(plain.l.data(), flushed.l.data(), plain.l.size() * sizeof(float)) == 0 && std::memcmp(plain.r.data(), flushed.r.data(), plain.r.size() * sizeof(float)) == 0 &&
           peakOf(plain.l) > 0.1f;
}

// NUMBERS TOO SMALL TO HOLD, COUNTED WITHOUT A CLOCK. The processor keeps a
// mark that is set whenever a sum comes out too small to hold (and is not
// exact). Lower the mark, run something, look.
struct TooSmall {
    TooSmall() {
        CHECK(!denormalsFlushed()); // with flush-to-zero on there is nothing to see
        std::feclearexcept(FE_UNDERFLOW);
    }
    bool seen() const { return std::fetestexcept(FE_UNDERFLOW) != 0; }
};

// ---- TAPE -------------------------------------------------------------------------------------------

static float tapeTime(int choice) { return (static_cast<float>(choice) + 0.5f) / 8.f; }

static void testTape() {
    const EffectKind tape = EffectKind::Tape;
    const EffectInfo& info = effectInfo(tape);
    CHECK(std::string(info.name) == "TAPE" && info.params == 4 && std::string(info.paramNames[0]) == "TIME" && std::string(info.paramNames[1]) == "FEEDBACK");
    CHECK(std::string(info.paramNames[2]) == "AGE" && std::string(info.paramNames[3]) == "MIX");
    CHECK(info.defaults[0] == 0.5625f && info.defaults[1] == 0.4f && info.defaults[2] == 0.35f && info.defaults[3] == 0.35f);
    // How it reads.
    const char* names[8] = {"1/16", "1/8 TRIP", "1/8", "1/4 TRIP", "1/8 DOT", "1/4", "1/4 DOT", "1/2"};
    for (int i = 0; i < 8; ++i) CHECK(reads(tape, 0, tapeTime(i)) == names[i]);
    CHECK(reads(tape, 0, 0.f) == "1/16" && reads(tape, 0, 1.f) == "1/2" && reads(tape, 0, info.defaults[0]) == "1/8 DOT" && reads(tape, 0, 0.125f) == "1/8 TRIP");
    CHECK(reads(tape, 1, 0.f) == "0%" && reads(tape, 1, 1.f) == "120%" && reads(tape, 1, 0.4f) == "48%" && reads(tape, 2, 0.35f) == "35%" && reads(tape, 3, 1.f) == "100%");

    // WHEN EACH ECHO LANDS: the step length to the nearest sample, at three
    // tempos, each of the eight choices. In thirds of a step: 3 4 6 8 9 12 18 24.
    const int thirds[8] = {3, 4, 6, 8, 9, 12, 18, 24};
    for (float tempo : {90.f, 120.f, 174.f}) {
        for (int i = 0; i < 8; ++i) {
            std::unique_ptr<Effect> t = fresh(tape, tapeTime(i), 0.5f, 0.f, 1.f, tempo);
            const long want = std::lround(thirds[i] * 5.0 / tempo * 48000.0);
            const std::vector<float> ir = clickOf(*t, 2.6 * static_cast<double>(want) / 48000.0, 0.1f);
            CHECK(echoAt(ir, 0) == want);                                                                                     // nothing before it, to the sample
            CHECK(peakAt(ir, 1, ir.size()) == want);                                                                          // and it is the loudest thing there
            CHECK(peakAt(ir, static_cast<std::size_t>(want + want / 2), ir.size()) == 2 * want);                              // the echo's echo
        }
    }
    // A quarter note at 120 is 24000 samples; a dotted eighth (where it starts) 18000.
    CHECK(echoAt(clickOf(*fresh(tape, -1.f, -1.f, 0.f), 0.5, 0.1f), 0) == 18000);

    // FEEDBACK AND THE TONE LOST EACH TIME ROUND. A small click (well under the
    // ceiling), echoes a quarter note apart. How much of one echo is in the
    // next, at three frequencies, is FEEDBACK (0 to 120%) times what the two
    // cuts leave, times the little FEEDBACK adds to make up for them
    // (1 + low corner / high corner). In dB a repeat, against FEEDBACK:
    //   AGE     high cut   low cut     100 Hz    1 kHz    6 kHz
    //   0%      12 kHz     40 Hz        -0.6      0.0     -0.8
    //   50%     4.2 kHz    126 Hz       -3.9     -0.1     -4.5
    //   100%    1.5 kHz    400 Hz      -10.3     -0.2    -10.6
    // At AGE 0 and 1 kHz an echo comes back at FEEDBACK to within 0.05 dB.
    for (float age : {0.f, 0.5f, 1.f}) {
        const double highCorner = 12000.0 * std::pow(0.125, age), lowCorner = 40.0 * std::pow(10.0, age);
        for (float feedback : {0.25f, 0.5f, 0.75f}) {
            std::unique_ptr<Effect> t = fresh(tape, tapeTime(5), feedback, 0.f, 1.f);
            t->setParam(2, age);
            const std::vector<float> ir = clickOf(*t, 2.0, 0.01f);
            for (double hz : {100.0, 1000.0, 6000.0}) {
                const double want = 1.2 * feedback * (1.0 + lowCorner / highCorner) * cutAt(highCorner, hz) * cutAt(lowCorner, hz, true);
                const double got = echoGainAt(ir, 24000, hz, 1), next = echoGainAt(ir, 24000, hz, 2);
                if (feedback == 0.5f) SAY("tape     age %3.0f%% at %5.0f Hz: each echo x %.4f (FEEDBACK 60%%, and %.2f dB from the cuts)\n", age * 100.0, hz, got, dB(got / 0.6));
                CHECK(std::fabs(dB(got / want)) < 0.1 && std::fabs(dB(next / want)) < 0.1);
                if (age == 0.f && hz == 1000.0) CHECK(std::fabs(dB(got / (1.2 * feedback))) < 0.05);
            }
        }
    }
    SAY("tape     the tool: a cut at its own corner leaves %.2f dB (high cut at 1500 Hz), %.2f dB (low cut at 400 Hz)\n", dB(cutAt(1500.0, 1500.0)), dB(cutAt(400.0, 400.0, true)));
    CHECK(std::fabs(dB(cutAt(1500.0, 1500.0)) + 3.0) < 0.3 && std::fabs(dB(cutAt(400.0, 400.0, true)) + 3.0) < 0.3 && cutAt(400.0, 0.0, true) == 0.0); // the tool: 3 dB down at the corner
    // The first echo has been through the cuts once: duller than the click, and its sum is nothing (no low end at all).
    {
        const std::vector<float> ir = clickOf(*fresh(tape, tapeTime(5), 0.f, 1.f, 1.f), 1.4, 0.01f);
        const long at = peakAt(ir, 1, ir.size());
        CHECK(at > 24000 - 74 && at < 24000 + 74); // the wow has moved it, by 72 samples at the very most
        const float top = std::fabs(ir[static_cast<std::size_t>(at)]);
        CHECK(top < 0.2f * 0.01f && top > 0.1f * 0.01f);
        double sum = 0.0;
        for (std::size_t i = 12000; i < 36000; ++i) sum += ir[i];
        CHECK(std::fabs(sum) < 1e-3 * 0.01);
        CHECK(std::fabs(dB(partAt(ir.data() + 12000, 24000, 1000.0) / (0.01 * 2.0 / 24000.0)) - dB(cutAt(1500.0, 1000.0) * cutAt(400.0, 1000.0, true))) < 0.1);
        // FEEDBACK at 0: one echo and no more.
        float after = 0.f;
        for (std::size_t i = 36000; i < ir.size(); ++i) after = std::fmax(after, std::fabs(ir[i]));
        CHECK(after < 1e-6f * top);
    }

    // MIX is how loud the echoes are; the sound itself is not touched.
    {
        const std::vector<float> in = sineOf(1000.0, 0.25, 48000);
        std::vector<float> outFull, outHalf;
        const std::vector<float> full = wetOf(*fresh(tape, tapeTime(0), 0.5f, 0.3f, 1.f), in, &outFull), half = wetOf(*fresh(tape, tapeTime(0), 0.5f, 0.3f, 0.5f), in, &outHalf);
        bool dryWhole = true, halved = true;
        for (std::size_t i = 0; i < 6000 - 80; ++i) dryWhole = dryWhole && outFull[i] == in[i]; // before the first echo (less the wow's reach): the sine, to the bit
        for (std::size_t i = 0; i < in.size(); ++i) halved = halved && std::fabs(half[i] - 0.5f * full[i]) < 1e-6f;
        CHECK(dryWhole && halved && rmsOf(full, 24000) > 0.1);
    }

    // WOW. A 1 kHz sine, one echo: how late the echo is, tracked for ten
    // seconds. It swings as a 0.8 Hz sine, 1.5 ms (72 samples) either way at
    // AGE full, which is 13 cents of pitch either way; half of each at AGE 50%;
    // nothing at AGE 0.
    for (float age : {0.f, 0.5f, 1.f}) {
        const std::vector<float> wet = wetOf(*fresh(tape, tapeTime(0), 0.f, age, 1.f), sineOf(1000.0, 0.25, 12 * 48000));
        const Wander wow = wanderOf(delayTrack(wet, 1000.0, 48000, 11 * 48000));
        SAY("tape     age %3.0f%%: wow %.2f samples either way (%.3f ms), %.3f Hz, %.2f cents either way\n", age * 100.0, wow.depth, wow.depth / 48.0, wow.hz, wow.cents);
        if (age == 0.f) {
            CHECK(wow.depth < 0.001 && wow.cents < 0.001);
        } else {
            CHECK(std::fabs(wow.depth - 72.0 * age) < 0.02 * 72.0 * age);
            CHECK(std::fabs(wow.hz - 0.8) < 0.01);
            CHECK(std::fabs(wow.cents - 13.0 * age) < 0.3);
        }
    }
    // The tools on a wander that is known: 48 samples either way, twice a second.
    {
        std::vector<float> made(6 * 48000);
        for (std::size_t i = 0; i < made.size(); ++i) {
            const double t = static_cast<double>(i) / 48000.0;
            made[i] = static_cast<float>(0.25 * std::sin(2.0 * kPi * 1000.0 * (t - (4800.0 + 48.0 * std::sin(2.0 * kPi * 2.0 * t)) / 48000.0)));
        }
        const Wander known = wanderOf(delayTrack(made, 1000.0, 0, made.size()));
        CHECK(std::fabs(known.depth - 48.0) < 0.5 && std::fabs(known.hz - 2.0) < 0.01 && std::fabs(known.cents - 1200.0 * std::log2(1.0 + 2.0 * kPi * 2.0 * 0.001)) < 0.3);
        CHECK(std::fabs(pitchOf(sineOf(1000.0, 0.3, 48000), 0, 48000) - 1000.0) < 0.01 && std::fabs(pitchOf(sineOf(437.0, 0.3, 48000), 100, 40000) - 437.0) < 0.01);
        CHECK(pitchOf(std::vector<float>(1000, 0.f), 0, 1000) == 0.0);
    }

    // TIME GLIDES, as tape does: turned from a sixteenth to a half note, the
    // tape slows to half speed (a 1 kHz sine on it reads 500 Hz) until it has
    // got there, and is then exactly a half note; turned back it runs at
    // double (2 kHz). Never slower or faster than that, and never a jump.
    {
        std::unique_ptr<Effect> t = fresh(tape, 0.f, 0.f, 0.f, 1.f), there = fresh(tape, 1.f, 0.f, 0.f, 1.f);
        Stereo io(13 * 48000), other(0);
        io.l = io.r = sineOf(1000.0, 0.25, io.frames());
        other = io;
        const std::vector<float> in = io.l;
        through(*t, io, 0, 48000);
        t->setParam(0, 1.f);
        through(*t, io, 48000, 7 * 48000);
        t->setParam(0, 0.f);
        through(*t, io, 7 * 48000, io.frames());
        through(*there, other, 0, 7 * 48000);
        std::vector<float> wet(io.frames());
        for (std::size_t i = 0; i < wet.size(); ++i) wet[i] = io.l[i] - in[i];
        double slowest = 1e9, fastest = 0.0;
        for (std::size_t at = 48000; at + 2400 <= wet.size(); at += 2400) {
            const double hz = pitchOf(wet, at, at + 2400);
            (at < 7 * 48000 ? slowest : fastest) = at < 7 * 48000 ? std::fmin(slowest, hz) : std::fmax(fastest, hz);
            if (at >= 7 * 48000) CHECK(hz > 990.0);
            else CHECK(hz < 1010.0);
        }
        SAY("tape     TIME turned: the slowest the tape reads a 1 kHz sine is %.1f Hz, the fastest %.1f Hz\n", slowest, fastest);
        CHECK(std::fabs(slowest - 500.0) < 5.0 && std::fabs(fastest - 2000.0) < 20.0);
        // Slowing: 42000 samples further away at half a sample a sample is 1.75 s. Still on the way at 1.5 s, there by 6.
        CHECK(pitchOf(wet, 48000 + 72000 - 2400, 48000 + 72000) < 510.0);
        CHECK(std::fabs(pitchOf(wet, 6 * 48000, 7 * 48000) - 1000.0) < 0.01 && std::fabs(pitchOf(wet, 12 * 48000, 13 * 48000) - 1000.0) < 0.01);
        bool arrived = true;
        for (std::size_t i = 7 * 48000 - 4800; i < 7 * 48000; ++i) arrived = arrived && io.l[i] == other.l[i]; // exactly where one that started there is
        CHECK(arrived);
        const double roughest = largestJump(io.l, 48000, io.frames()) / (sineStep(1000.0, 0.25) + sineStep(2000.0, 0.25));
        SAY("tape     TIME turned: the largest step is %.2f of a 1 kHz and a 2 kHz sine together\n", roughest);
        CHECK(roughest < 1.02);
        // A new tempo is the same thing: half the tempo, and the tape slows to half speed to get there.
        std::unique_ptr<Effect> slowed = fresh(tape, 0.f, 0.f, 0.f, 1.f);
        Stereo again(4 * 48000);
        again.l = again.r = sineOf(1000.0, 0.25, again.frames());
        through(*slowed, again, 0, 48000);
        slowed->setTempo(60.f);
        through(*slowed, again, 48000, again.frames());
        for (std::size_t i = 0; i < wet.size() && i < again.frames(); ++i) wet[i] = again.l[i] - in[i];
        CHECK(std::fabs(pitchOf(wet, 48000 + 2400, 48000 + 4800) - 500.0) < 5.0 && std::fabs(pitchOf(wet, 3 * 48000, 4 * 48000) - 1000.0) < 0.01);
        CHECK(largestJump(again.l, 48000, again.frames()) / (sineStep(1000.0, 0.25) + sineStep(2000.0, 0.25)) < 1.02);
        // A tempo that is no tempo is not taken.
        std::unique_ptr<Effect> odd = fresh(tape, tapeTime(5), 0.f, 0.f, 1.f);
        odd->setTempo(10.f);
        odd->setTempo(900.f);
        odd->setTempo(std::nanf(""));
        CHECK(echoAt(clickOf(*odd, 0.6, 0.1f), 0) == 24000);
        // And the slowest one that is: half a bar at 20 would not fit on the tape, so it is as long as the tape allows.
        odd->reset();
        odd->setTempo(20.f);
        odd->setParam(0, 1.f);
        const long longest = echoAt(clickOf(*odd, 3.2, 0.1f), 0);
        CHECK(longest == 144008); // three seconds (half a bar at 40) and the spare: 144088, less the wow's reach and 8
    }

    // IT NEVER RUNS AWAY. FEEDBACK at 120%, a burst of noise, then nothing for
    // 30 seconds: it howls, and holds one level. The echo alone, at a sixteenth:
    //   AGE     level from 10 to 20 s, and from 20 to 30 s     loudest once it has settled
    //   0%          0.79   0.80                                   1.02
    //   35%         0.43   0.44                                   0.63
    //   100%        0.18   0.18                                   0.27
    // (The ceiling is 1, 0.59 and 0.33; the low cut after it can lift a peak
    // a little over.) At 96% it dies away instead.
    for (float age : {0.f, 0.35f, 1.f}) {
        std::vector<float> in(30 * 48000, 0.f);
        Noise noise(31u);
        for (std::size_t i = 0; i < 12000; ++i) in[i] = 0.5f * noise.next();
        const std::vector<float> wet = wetOf(*fresh(tape, 0.f, 1.f, age, 1.f), in);
        const double middle = rmsOf(wet, 10 * 48000, 20 * 48000), end = rmsOf(wet, 20 * 48000, 30 * 48000);
        const float ceiling = 1.f / (1.f + 2.f * age);
        float held = 0.f;
        for (std::size_t i = 10 * 48000; i < wet.size(); ++i) held = std::fmax(held, std::fabs(wet[i]));
        SAY("tape     feedback 120%%, age %3.0f%%: level %.3f from 10 to 20 s, %.3f from 20 to 30 s; loudest %.3f (the ceiling is %.2f)\n", age * 100.0, middle, end, static_cast<double>(held), static_cast<double>(ceiling));
        CHECK(middle > 0.5 * ceiling && std::fabs(dB(end / middle)) < 0.2);
        CHECK(peakOf(wet) < 1.5f); // the noise itself, once round
        CHECK(held <= 1.1f * ceiling && held > 0.7f * ceiling);
        const std::vector<float> dying = wetOf(*fresh(tape, 0.f, 0.8f, age, 1.f), in);
        CHECK(rmsOf(dying, 20 * 48000, 30 * 48000) < 0.05 * rmsOf(dying, 48000, 2 * 48000));
    }
    // The ceiling on one loud echo: a click four times full scale comes back no louder than the ceiling.
    for (float age : {0.f, 1.f}) {
        const std::vector<float> ir = clickOf(*fresh(tape, tapeTime(5), 1.f, age, 1.f), 2.0, 4.f);
        const float second = std::fabs(ir[static_cast<std::size_t>(peakAt(ir, 36000, 60000))]);
        CHECK(second <= 1.f / (1.f + 2.f * age) && second > 0.1f / (1.f + 2.f * age));
    }

    // SILENCE IN, SILENCE OUT, and no slower on the way. With FEEDBACK at
    // 60% and a sixteenth, each echo is 4.4 dB under the last: the tail is
    // 180 dB down after 5 s and still there (it is not cut short), goes
    // round for the last time when it is 240 dB down (6.75 s), and the effect
    // is asleep (exact zeros, no work) once a whole tape of nothing has gone
    // by, 3 s later. Measured: a block takes 1.4 us while it rings, 1.4 us at
    // its slowest, 0.1 us asleep.
    {
        const std::vector<float> ir = clickOf(*fresh(tape, 0.f, 0.5f, 0.f, 1.f), 14.0, 1.f);
        float late = 0.f;
        for (std::size_t i = 5 * 48000; i < 5 * 48000 + 6000; ++i) late = std::fmax(late, std::fabs(ir[i]));
        std::size_t last = 0;
        for (std::size_t i = 0; i < ir.size(); ++i) last = ir[i] != 0.f ? i : last;
        SAY("tape     a click at 60%%: 5 s on the echo is %.1e; the last sample that is not zero is %.2f s in\n", static_cast<double>(late), static_cast<double>(last) / 48000.0);
        CHECK(late > 1e-10f && late < 1e-8f);
        CHECK(last > 6 * 48000 + 24000 && last < 11 * 48000);
        float smallest = 1.f;
        for (float v : ir) smallest = v != 0.f ? std::fmin(smallest, std::fabs(v)) : smallest;
        CHECK(smallest > 1e-30f); // nothing that came out was anywhere near too small to hold (that starts at 1e-38)
        // Woken by a new sound, it plays as one fresh from the box does.
        // (The wow starts again too, so this holds on a worn tape. What is left on the tape is under 240 dB down.)
        std::unique_ptr<Effect> slept = fresh(tape, 0.f, 0.5f, 0.6f, 1.f), box = fresh(tape, 0.f, 0.5f, 0.6f, 1.f);
        const std::vector<float> first = clickOf(*slept, 14.3, 1.f);
        const std::vector<float> a = clickOf(*slept, 1.0, 0.5f), b = clickOf(*box, 1.0, 0.5f);
        float apart = 0.f;
        for (std::size_t i = 0; i < a.size(); ++i) apart = std::fmax(apart, std::fabs(a[i] - b[i]));
        CHECK(first.back() == 0.f && apart < 1e-9f && rmsOf(a, 5900, 6100) > 0.005);
        // Sound too faint to be sound (1e-20) does not get onto the tape: what comes out is what went in, to the bit.
        std::unique_ptr<Effect> faint = fresh(tape, 0.f, 0.f, 0.f, 1.f);
        Stereo io(48000);
        io.l.assign(48000, 1e-20f);
        io.r.assign(48000, 1e-20f);
        io.l[0] = io.r[0] = 0.5f;
        io.l[36000] = io.r[36000] = 0.5f; // and a second click, to read the tape back by
        const Stereo before = io;
        through(*faint, io);
        bool nothingOn = io.l[6000] != before.l[6000];
        for (std::size_t i = 36001; i < 42000; ++i) nothingOn = nothingOn && std::fabs(io.l[i] - before.l[i]) < 1e-22f && std::fabs(io.r[i] - before.r[i]) < 1e-22f; // the echo of 1e-20 would be 8e-21
        CHECK(nothingOn);
        // Turned while asleep, a setting is simply there when sound comes: no glide from where it was.
        std::unique_ptr<Effect> turned = fresh(tape, 1.f, 0.f, 0.f, 0.f);
        clickOf(*turned, 0.1, 0.f);
        turned->setParam(0, 0.f);
        turned->setParam(3, 1.f);
        const std::vector<float> woke = clickOf(*turned, 0.5, 0.1f);
        CHECK(echoAt(woke, 0) == 6000 && std::fabs(woke[6000]) > 0.05f);
    }
    CHECK(sameFlushed(tape, tapeTime(0), 0.5f, 0.6f, 1.f, 14.0)); // the same with the processor's flush-to-zero on or off
    // NOTHING TOO SMALL TO HOLD IS EVER MADE, with flush-to-zero off: a whole
    // tail, down to asleep, at three ages; and the same with sound coming in
    // that is itself too small to hold (another effect's dying tail).
    for (float age : {0.f, 0.35f, 1.f}) {
        std::unique_ptr<Effect> t = fresh(tape, 0.f, 0.5f, age, 1.f);
        const TooSmall marks;
        const std::vector<float> ir = clickOf(*t, 14.0, 1.f);
        const bool seen = marks.seen();
        CHECK(!seen && ir.back() == 0.f && rmsOf(ir, 5900, 6100) > 0.005);
    }
    {
        std::unique_ptr<Effect> t = fresh(tape, 0.f, 0.5f, 0.35f, 1.f);
        Stereo io(4 * 48000);
        io.l.assign(io.frames(), 1e-39f);
        io.r.assign(io.frames(), -1e-39f);
        io.l[0] = io.r[0] = 0.5f;
        const TooSmall marks;
        through(*t, io);
        const bool seen = marks.seen();
        CHECK(!seen && rmsOf(io.l, 5900, 6100) > 0.005);
    }
    {
        // The tool does see them: a number made too small to hold. (Until 2026-12-01 the old REVERB's tail showed it,
        // fading through them; ROOM looks after its own small numbers now.)
        const TooSmall marks;
        volatile float tiny = 1e-36f;
        volatile float less = tiny * 1e-3f;
        (void)less;
        const bool seen = marks.seen();
        CHECK(seen);
    }
    // A TURNED SETTING ARRIVES IN ABOUT 20 MS, and then is exactly there. MIX
    // from 0 to full under a steady echo: 6% of the way after the first chunk
    // (64 samples), about a quarter after 5 ms, all but there after 100 ms.
    {
        std::unique_ptr<Effect> t = fresh(tape, 0.f, 0.f, 0.f, 0.f);
        Stereo io(96000);
        io.l = io.r = sineOf(1000.0, 0.25, io.frames());
        const std::vector<float> in = io.l;
        through(*t, io, 0, 48000);
        t->setParam(3, 1.f);
        through(*t, io, 48000, 72000);
        std::vector<float> wet(io.frames());
        for (std::size_t i = 0; i < wet.size(); ++i) wet[i] = io.l[i] - in[i];
        const double full = partAt(wet.data() + 67200, 4800, 1000.0), first = partAt(wet.data() + 48000 + 48, 48, 1000.0), soon = partAt(wet.data() + 48000 + 240, 48, 1000.0);
        SAY("tape     MIX turned to full: the echo is %.3f of the way after 1.5 ms, %.3f after 5.5 ms, %.4f after 100 ms\n", first / full, soon / full, partAt(wet.data() + 52800, 4800, 1000.0) / full);
        CHECK(std::fabs(full - 0.25) < 0.005);
        CHECK(first / full > 0.02 && first / full < 0.12 && soon / full > 0.15 && soon / full < 0.4);
        CHECK(std::fabs(partAt(wet.data() + 52800, 4800, 1000.0) / full - 1.0) < 0.01);
        // ...and back to 0: within a second the sound is untouched, to the bit (it lands; it does not creep for ever).
        t->setParam(3, 0.f);
        through(*t, io, 72000, 96000);
        bool untouched = true;
        for (std::size_t i = 84000; i < 96000; ++i) untouched = untouched && io.l[i] == in[i];
        CHECK(untouched && io.l[72100] != in[72100]);
    }
    {
        std::unique_ptr<Effect> t = fresh(tape, 0.f, 0.5f, 0.35f, 1.f);
        const TailTimes took = tailTimes(*t, 16);
        SAY("flush    tape (flush-to-zero OFF): a block takes %.2f us early, %.2f us at its slowest, %.2f us at the end (asleep)\n", took.early, took.slowest, took.late);
        CHECK(took.slowest < 3.0 * took.early + 20.0 && took.late < took.early + 5.0);
    }
    // Both sides are the same tape: left and right in, left and right out, each its own.
    {
        std::unique_ptr<Effect> t = fresh(tape, 0.f, 0.5f, 0.f, 1.f);
        Stereo io(24000);
        io.l[0] = 0.1f;
        io.r[100] = -0.05f;
        through(*t, io);
        const long l = peakAt(io.l, 1, io.frames()), r = peakAt(io.r, 101, io.frames());
        CHECK(l == 6000 && r == 6100 && std::fabs(io.r[static_cast<std::size_t>(r)] + 0.5f * io.l[static_cast<std::size_t>(l)]) < 1e-4f);
        CHECK(io.l[static_cast<std::size_t>(r)] != io.r[static_cast<std::size_t>(r)]);
    }
}

// ---- HALL -------------------------------------------------------------------------------------------

// A click in both sides (or one), both sides out.
static Stereo clickBoth(Effect& effect, double seconds, float left = 1.f, float right = 1.f) {
    Stereo io(static_cast<std::size_t>(seconds * 48000.0));
    io.l[0] = left;
    io.r[0] = right;
    through(effect, io);
    return io;
}
// How alike two sounds are between two places: 1 the same, 0 unrelated, -1 opposite.
static double alike(const std::vector<float>& a, const std::vector<float>& b, std::size_t from, std::size_t to) {
    double ab = 0.0, aa = 0.0, bb = 0.0;
    for (std::size_t i = from; i < to && i < a.size() && i < b.size(); ++i) ab += static_cast<double>(a[i]) * b[i], aa += static_cast<double>(a[i]) * a[i], bb += static_cast<double>(b[i]) * b[i];
    return aa > 0.0 && bb > 0.0 ? ab / std::sqrt(aa * bb) : 0.0;
}

// When a sound first rises over `floor`, or -1. (HALL rests on a floor 360 dB down, not on nothing.)
static long soundAt(const std::vector<float>& v, float floor = 1e-9f) {
    for (std::size_t i = 0; i < v.size(); ++i)
        if (std::fabs(v[i]) > floor) return static_cast<long>(i);
    return -1;
}
static float hallDecay(double seconds) { return static_cast<float>(std::log(seconds / 0.3) / std::log(20.0 / 0.3)); }

// Measured, and pinned (see the comments where they are used).
// THE WANDER was 4.86 dB and 34 times with two lines bent; since every line is (2026-11-25) it is 30.6 dB and 60
// times. That is the price of the ringing gone, not a fault: a held sine sits between the room's notes, and a room
// whose notes move (so that none rings on) moves them past it, so its level there rises and falls. How far is about
// the same at any bend deep enough to stop the ringing (0.12 ms either way or more: 26 to 35 dB at 2 s), and the
// old HALL already wandered 26 to 39 dB at DECAY 7 to 20 s (where two lines had time to move every note). BLOOM and
// SHIMMER (every line bent 0.12 ms) wander 13 dB at their usual 2 s and 24 to 43 dB at long DECAY; PLATE 7.
// SINCE 2026-12-01 (16 lines, each bent 0.3 ms) 40.7 dB and 55 times: its notes are closer together and each moves
// less, so a held sine meets deeper dips between them.
static const double kHallWander = 40.7; // dB, lowest to highest
static const int kHallWanderUps = 55;    // times up through its middle in 40 s
// [setting][down, up][the largest step, the sharpest corner], each against the steady one.
static const double kHallTurn[4][2][2] = {
    {{1.67, 2.34}, {1.23, 1.23}},  // SIZE: the bent sound (see where it is used); it sets off gently since 2026-12-01
    {{0.99, 0.94}, {1.42, 1.77}},  // DECAY (up: the room swells to 20 s under the sine)
    {{0.81, 0.85}, {0.82, 0.92}},  // TONE
    {{0.86, 1.88}, {0.83, 1.22}},  // MIX
};
// (The 8-line HALL, 2026-11-25: SIZE 2.30 / 13.9 and 1.23 / 4.6, DECAY 0.48 / 0.40 and 0.87 / 0.92, TONE 1.05 / 1.43 and
// 1.00 / 1.24, MIX 1.00 / 1.02 and 1.01 / 1.00.)
// (Until 2026-11-25, against before and after only, with two lines bent: SIZE 2.47 / 16.5 and 1.34 / 5.8, DECAY
// 0.88 / 0.88 and 0.64 / 0.77, TONE 1.16 / 1.48 and 0.86 / 0.98, MIX 0.92 / 0.92 and 1.01 / 1.01.)

static void testHall() {
    const EffectKind hall = EffectKind::Hall;
    const EffectInfo& info = effectInfo(hall);
    CHECK(std::string(info.name) == "HALL" && info.params == 4 && std::string(info.paramNames[0]) == "SIZE" && std::string(info.paramNames[1]) == "DECAY");
    CHECK(std::string(info.paramNames[2]) == "TONE" && std::string(info.paramNames[3]) == "MIX");
    CHECK(info.defaults[0] == 0.6f && info.defaults[1] == 0.45f && info.defaults[2] == 0.5f && info.defaults[3] == 0.3f);
    // How it reads: DECAY in seconds, 0.3 to 20; the rest as amounts.
    CHECK(reads(hall, 1, 0.f) == "0.3 S" && reads(hall, 1, 0.45f) == "2.0 S" && reads(hall, 1, 0.5f) == "2.4 S" && reads(hall, 1, 1.f) == "20 S" && reads(hall, 1, hallDecay(1.0)) == "1.0 S");
    CHECK(reads(hall, 1, hallDecay(9.9)) == "9.9 S" && reads(hall, 1, hallDecay(9.97)) == "10 S" && reads(hall, 1, hallDecay(12.4)) == "12 S");
    CHECK(reads(hall, 0, 0.6f) == "60%" && reads(hall, 2, 0.5f) == "50%" && reads(hall, 3, 0.3f) == "30%");

    // DECAY IS A REAL TIME, WHATEVER SIZE IS. A click, MIX full, TONE in the
    // middle: the RT60 around 500 Hz against what DECAY reads (the 16-line HALL, 2026-12-01).
    //   DECAY       SIZE 0%    50%     100%
    //   0.3 s        0.31      0.30    0.32
    //   0.86 s       0.82      0.86    0.86
    //   2.45 s       2.51      2.61    2.53
    //   7.0 s        7.28      7.12    7.10
    //   20 s        19.2      19.7    20.0
    // The plan asks for within 10% at fifteen settings: it is, every one within 7%. At 80 Hz the tail lasts 1.13 to
    // 1.22 as long (TONE 50%: the lows a fifth longer, as a hall's: a bass ratio of 1.1). (The 8-line HALL read about
    // 6% short at 500 Hz, and its lows lasted as long as DECAY.)
    for (float size : {0.f, 0.5f, 1.f}) {
        double last = 0.0;
        for (float decay : {0.f, 0.25f, 0.5f, 0.75f, 1.f}) {
            const double want = 0.3 * std::pow(20.0 / 0.3, decay);
            const std::vector<float> ir = clickOf(*fresh(hall, size, decay, 0.5f, 1.f), std::fmin(40.0, 2.0 + want * 1.2), 1.f);
            const double mid = rt60(bandOf(ir, 500.0)), low = rt60(bandOf(ir, 80.0)), high = rt60(bandOf(ir, 8000.0));
            const int echoes = echoesIn(ir, 0.0005, 0.1);
            SAY("hall     size %3.0f%% decay %5.2f s: RT60 at 500 Hz %6.2f s (x %.3f), at 80 Hz x %.3f, at 8 kHz x %.3f; %d echoes in the first 100 ms\n", size * 100.0, want, mid, mid / want, low / want, high / want, echoes);
            CHECK(std::fabs(mid / want - 1.0) < (decay == 0.f ? 0.16 : 0.10));
            if (decay > 0.f) CHECK(low / want > 1.08 && low / want < 1.27 && mid / want < 1.08); // (TONE 50%: the lows last 1.2 as long)
            CHECK(mid > 2.0 * last);
            last = mid;
            // The highs die sooner: at 8 kHz the tail lasts 0.14 to 0.77 as long (TONE in the middle): the highs'
            // shelf takes a share each trip, and each line is read between two samples, which dulls the very top a hair
            // more each trip, so the most trips (the smallest room, the longest DECAY) the least. (The 8-line HALL:
            // 0.23 to 0.46.)
            if (decay > 0.f) CHECK(high / want > 0.12 && high / want < 0.8);
            // DENSE: 1440 to 1500 separate echoes in the first 100 ms in the smallest room, 1280 to 1340 in the middle,
            // 1140 to 1160 in the largest. (The 8-line HALL 1190 / 850 / 640; the old REVERB 200.)
            CHECK(echoes > (size == 0.f ? 1350 : (size == 0.5f ? 1200 : 1050)) && echoes < 1600);
        }
    }
    // The same DECAY at two sizes is the same time, within 5%.
    {
        const double small = rt60(bandOf(clickOf(*fresh(hall, 0.1f, 0.5f, 0.5f, 1.f), 5.0, 1.f), 500.0)), large = rt60(bandOf(clickOf(*fresh(hall, 0.9f, 0.5f, 0.5f, 1.f), 5.0, 1.f), 500.0));
        CHECK(std::fabs(small / large - 1.0) < 0.05);
    }

    // TONE: HOW LONG THE TAIL LASTS AT EACH PITCH. DECAY 2.0 s (the usual), in seconds (the 16-line HALL, 2026-12-01):
    //   TONE     80 Hz   250 Hz   1 kHz   4 kHz   8 kHz   14 kHz
    //   0%       2.31    2.21     1.40    0.71    0.57    0.43      dark: above 1.5 kHz the tail lasts 0.3 as long
    //   50%      2.34    2.29     1.95    1.43    1.01    0.65      a real hall's: corner 4.2 kHz, the highs 0.55, the lows 1.2
    //   100%     1.76    1.81     1.95    1.71    1.28    0.79      bright (corner 12 kHz, the highs 0.8), the lows thinned to 0.8
    // (The 8-line HALL: 1.90 1.63 0.86 0.63 0.60 0.52 / 1.95 2.03 1.69 0.93 0.73 0.58 / 0.94 1.37 1.87 1.77 1.44 0.94:
    // at TONE 50% its treble lasted 0.62 of the middle, a real hall's about 0.8.)
    {
        struct Row { float tone; double at[6]; };
        const double hz[6] = {80.0, 250.0, 1000.0, 4000.0, 8000.0, 14000.0};
        const Row rows[3] = {{0.f, {2.31, 2.21, 1.40, 0.71, 0.57, 0.43}}, {0.5f, {2.34, 2.29, 1.95, 1.43, 1.01, 0.65}}, {1.f, {1.76, 1.81, 1.95, 1.71, 1.28, 0.79}}};
        for (const Row& row : rows) {
            const std::vector<float> ir = clickOf(*fresh(hall, 0.6f, 0.45f, row.tone, 1.f), 6.0, 1.f);
            for (int i = 0; i < 6; ++i) {
                const double got = rt60(bandOf(ir, hz[i]));
                SAY("hall     tone %3.0f%%: RT60 at %5.0f Hz %.2f s\n", row.tone * 100.0, hz[i], got);
                CHECK(std::fabs(got / row.at[i] - 1.0) < 0.06);
            }
        }
        // Up to the middle the lows are whole (the bottom lasts as long as DECAY says); only above it are they thinned.
        const double below = rt60(bandOf(clickOf(*fresh(hall, 0.6f, 0.45f, 0.45f, 1.f), 6.0, 1.f), 80.0)), above = rt60(bandOf(clickOf(*fresh(hall, 0.6f, 0.45f, 0.75f, 1.f), 6.0, 1.f), 80.0));
        SAY("hall     the bottom (80 Hz) at TONE 45%%: %.2f s, at 75%%: %.2f s\n", below, above);
        CHECK(std::fabs(below / 2.34 - 1.0) < 0.05 && above < 0.95 * below && above > 0.75 * below);
        // The tool: a tail that falls 60 dB a second at one pitch reads 1 s there, and nothing is found at another.
        std::vector<float> made(96000);
        for (std::size_t i = 0; i < made.size(); ++i) made[i] = static_cast<float>(std::sin(2.0 * kPi * 1000.0 * static_cast<double>(i) / 48000.0) * std::pow(10.0, -3.0 * static_cast<double>(i) / 48000.0));
        CHECK(std::fabs(rt60(bandOf(made, 1000.0), 0) - 1.0) < 0.03 && rmsOf(bandOf(made, 8000.0), 4800) < 0.01 * rmsOf(bandOf(made, 1000.0), 4800));
    }

    // THE GAP BEFORE THE ROOM ANSWERS (pre-delay) follows SIZE: 2 ms to 24 ms (30 ms until 2026-12-01), to the sample;
    // the first sound is the first early echo, a few samples on. Nothing comes out in the gap.
    {
        const float sizes[4] = {0.f, 0.5f, 0.6f, 1.f};
        const long gaps[4] = {96, 624, 730, 1152};
        for (int i = 0; i < 4; ++i) {
            const std::vector<float> ir = clickOf(*fresh(hall, sizes[i], 0.45f, 0.5f, 1.f), 0.1, 1.f);
            SAY("hall     size %3.0f%%: the gap %ld samples, the first sound %ld\n", sizes[i] * 100.0, gaps[i], soundAt(ir));
            CHECK(soundAt(ir) >= gaps[i] && soundAt(ir) < gaps[i] + 30);
        }
    }

    // LEFT AND RIGHT ARE NEARLY UNRELATED (1 the same, 0 unrelated), so the room is wide (the 16-line HALL):
    //   SIZE     one click in both: the first 100 ms, and after     a click on the left only: the right side against the left, from 100 ms
    //   0%          0.01    0.00                                     -0.2 dB
    //   60%         0.02    0.01                                      0.0 dB
    //   100%       -0.02   -0.02                                      0.1 dB
    // The late sound fills both sides alike; the side a sound came from is in the early echoes (testRoom: 2.3 dB
    // louder on its side over the first 50 ms). (The 8-line HALL: its own side 0.3 to 6.1 dB louder all through.)
    for (float size : {0.f, 0.6f, 1.f}) {
        const Stereo both = clickBoth(*fresh(hall, size, 0.45f, 0.5f, 1.f), 3.0), one = clickBoth(*fresh(hall, size, 0.45f, 0.5f, 1.f), 3.0, 1.f, 0.f), other = clickBoth(*fresh(hall, size, 0.45f, 0.5f, 1.f), 3.0, 0.f, 1.f);
        const double early = alike(both.l, both.r, 1, 4800), later = alike(both.l, both.r, 4800, 96000), across = dB(rmsOf(one.r, 4800, 96000) / rmsOf(one.l, 4800, 96000));
        SAY("hall     size %3.0f%%: left and right alike %.3f early, %.3f later; a click on the left: the right is %.1f dB of the left (alike %.3f); on the right: the left is %.1f dB\n", size * 100.0, early, later, across, alike(one.l, one.r, 4800, 96000),
            dB(rmsOf(other.l, 4800, 96000) / rmsOf(other.r, 4800, 96000)));
        CHECK(std::fabs(early) < 0.08 && std::fabs(later) < 0.08 && std::fabs(alike(one.l, one.r, 4800, 96000)) < 0.12);
        // (Since 2026-12-01 the tail is as loud on both sides, as a hall's late sound is; the side a sound came from is
        // in its early echoes: testRoom. The 8-line HALL kept its own side 0.3 to 6 dB louder all through.)
        CHECK(std::fabs(across) < 1.0);
        const double back = dB(rmsOf(other.l, 4800, 96000) / rmsOf(other.r, 4800, 96000));
        CHECK(std::fabs(back) < 1.0);
        CHECK(rmsOf(both.l, 4800, 96000) > 1e-4 && std::fabs(dB(rmsOf(both.l, 4800, 96000) / rmsOf(both.r, 4800, 96000))) < 1.5); // and neither side is the louder
    }
    CHECK(std::fabs(alike(sineOf(100.0, 1.0, 4800), sineOf(100.0, 0.3, 4800), 0, 4800) - 1.0) < 1e-9 && alike(sineOf(100.0, 1.0, 4800), sineOf(200.0, 1.0, 4800), 0, 4800) < 1e-9); // the tool

    // ABOUT AS LOUD AT ANY SIZE AND DECAY. Held noise, MIX full: the room comes out 5.9 to 8.9 dB under the noise at
    // every corner (a long tail is fed less, a small room less). White noise is mostly highs, which the 16-line HALL
    // lets die sooner than its middle; a song's sound (the study's chord) comes out 0.7 dB under (testReverbQuality).
    // (The 8-line HALL: 2.1 to 4.4 dB, half its smeared sound going straight out.)
    for (float size : {0.f, 0.5f, 1.f})
        for (float decay : {0.f, 0.5f, 1.f}) {
            std::unique_ptr<Effect> h = fresh(hall, size, decay, 0.5f, 1.f);
            Stereo io(48000 * 20);
            Noise noise(3u);
            for (std::size_t i = 0; i < io.frames(); ++i) io.l[i] = io.r[i] = 0.25f * noise.next();
            const double inRms = rmsOf(io.l);
            through(*h, io);
            const double level = dB(rmsOf(io.l, 19 * 48000, 20 * 48000) / inRms);
            SAY("hall     size %3.0f%% decay %3.0f%%: held noise comes out at %.1f dB\n", size * 100.0, decay * 100.0, level);
            CHECK(level > -9.8 && level < -5.3);
        }

    // MIX: the sound and the room swap over at equal power. Before the room
    // answers (the gap), what comes out is the sound alone times cos(MIX x 90 degrees):
    // all of it at 0, 0.891 at 30%, 0.707 at half, none at full. The room is
    // sin of the same: 0.454 at 30%, 0.707 at half, all at full.
    {
        const std::vector<float> in = sineOf(1000.0, 0.25, 48000);
        std::vector<float> out, room;
        const std::vector<float> full = wetOf(*fresh(hall, 1.f, 0.45f, 0.5f, 1.f), in, &room);
        for (float mix : {0.3f, 0.5f, 1.f}) {
            const std::vector<float> wet = wetOf(*fresh(hall, 1.f, 0.45f, 0.5f, mix), in, &out);
            const float dry = mix == 1.f ? 0.f : std::cos(1.5707963f * mix), share = std::sin(1.5707963f * mix);
            bool before = true, after = true;
            for (std::size_t i = 0; i < 1152; ++i) before = before && std::fabs(out[i] - dry * in[i]) < 1e-6f;
            for (std::size_t i = 1152; i < in.size(); ++i) after = after && std::fabs(out[i] - (dry * in[i] + share * room[i])) < 2e-6f;
            CHECK(before && after && rmsOf(room, 24000) > 0.02);
        }
    }

    // EVERY LINE IS BENT, SLOWLY, so the tail does not sit on one note (two of
    // the eight were until 2026-11-25). A held 1 kHz sine, MIX full, the usual
    // settings: its level in the room wanders (a room that stood still would
    // hold it steady to a thousandth of a dB). Measured over 40 s from the 10th,
    // a reading every 100 ms: see kHallWander. With no bend it reads 0.00 dB and 0 times.
    {
        std::unique_ptr<Effect> h = fresh(hall, 0.6f, 0.45f, 0.5f, 1.f);
        Stereo io(50 * 48000);
        io.l = io.r = sineOf(1000.0, 0.25, io.frames());
        through(*h, io);
        std::vector<double> level;
        for (std::size_t at = 10 * 48000; at + 4800 <= io.frames(); at += 4800) level.push_back(dB(partAt(io.l.data() + at, 4800, 1000.0)));
        double low = level[0], high = level[0], mean = 0.0;
        for (double v : level) low = std::fmin(low, v), high = std::fmax(high, v), mean += v / static_cast<double>(level.size());
        int ups = 0;
        for (std::size_t i = 1; i < level.size(); ++i) ups += level[i - 1] < mean && level[i] >= mean ? 1 : 0;
        SAY("hall     a held 1 kHz sine: its level in the room wanders %.2f dB, up through its middle %d times in 40 s\n", high - low, ups);
        CHECK(std::fabs((high - low) - kHallWander) < 0.1 * kHallWander && std::abs(ups - kHallWanderUps) <= 1);
    }
    // ...AND IT STILL DOES AFTER TWENTY MINUTES. Each line's bend is a pair (cos, sin) turned on every 8 samples, and a
    // float turned for ever drifts off its circle: left alone, the lines' bends were 0.82 to 1.05 of their depth after
    // 20 minutes and 0.51 to 1.31 after an hour. So every 4096 samples each pair is put back on its circle
    // (kBendRound). Every bend's rate is a whole hundredth of a hertz, so the room comes round every 100 s exactly: a
    // held sine 20 minutes on (seconds 1210 to 1250) is the same sound as seconds 10 to 50, but for the turns'
    // rounding. Put back: 2.0e-4 apart at most (the sound 0.14 across); never put back: 0.24 (5 minutes 0.06), and
    // the wander 28.8 dB. About 3 s of the desk.
    {
        std::unique_ptr<Effect> h = fresh(hall, 0.6f, 0.45f, 0.5f, 1.f);
        const std::size_t second = 48000, total = (20 * 60 + 50) * second;
        std::vector<float> early, late;
        Stereo io(second);
        const std::vector<float> sine = sineOf(1000.0, 0.25, second); // whole cycles: it goes on as one
        for (std::size_t done = 0; done < total; done += second) {
            io.l = io.r = sine;
            through(*h, io);
            if (done >= 10 * second && done < 50 * second) early.insert(early.end(), io.l.begin(), io.l.end());
            if (done >= total - 40 * second) late.insert(late.end(), io.l.begin(), io.l.end());
        }
        double apart = 0.0;
        for (std::size_t i = 0; i < early.size(); ++i) apart = std::fmax(apart, std::fabs(static_cast<double>(early[i]) - late[i]));
        std::vector<double> level;
        for (std::size_t at = 0; at + 4800 <= late.size(); at += 4800) level.push_back(dB(partAt(late.data() + at, 4800, 1000.0)));
        double low = level[0], high = level[0];
        for (double v : level) low = std::fmin(low, v), high = std::fmax(high, v);
        SAY("hall     the held sine 20 minutes on: %.1e apart from 20 minutes before (the sound %.2f across); it wanders %.2f dB\n", apart, rmsOf(early), high - low);
        CHECK(early.size() == 40 * second && late.size() == early.size() && apart < 2e-3 && std::fabs((high - low) - kHallWander) < 0.1 * kHallWander);
    }

    // A LONG TAIL DOES NOT RING ON THE SAME NOTES (every line bent, 2026-11-25). A click, MIX full, SIZE 60%, TONE
    // 50%; ringOnOf over five windows of a second (1 to 5 s), 200 Hz to 3 kHz, and 100 to 600 Hz (a piano's and a
    // pad's low notes). How alike the windows are (1: the same notes stand out a second or more later; 0: others
    // do), and how far over their neighbours the 20 notes that stood out most in one still stand in a later one:
    //                          DECAY 2 s                 5 s                       20 s
    //   no line bent           0.85 (0.89) / 9.1 dB      0.93 (0.94) / 9.8         0.95 (0.95) / 10.0
    //   two, until 2026-11-25  0.26 (0.62) / 3.6         0.29 (0.65) / 4.0         0.30 (0.65) / 4.4
    //   all eight              0.06 (0.31) / 1.0 dB      0.07 (0.32) / 1.3         0.07 (0.33) / 1.8
    // (No line bent: a scratch copy of HALL. Two lines: the old HALL linked in here by hand. Low notes in brackets.) Unrelated windows read about 0 and
    // 1.5 dB. So a long tail on a pad no longer holds the same few notes over its wash: they drift apart. The
    // tool on what it knows: forty notes that stand still read nearly 1; noise, nearly 0.
    {
        const double secondsOf[3] = {2.0, 5.0, 20.0};
        for (double seconds : secondsOf) {
            const std::vector<float> ir = clickOf(*fresh(hall, 0.6f, hallDecay(seconds), 0.5f, 1.f), 6.0, 1.f);
            const RingOn mid = ringOnOf(ir, 1.0, 5, 200.0, 3000.0), low = ringOnOf(ir, 1.0, 5, 100.0, 600.0);
            SAY("hall     decay %4.1f s: the tail's notes a second or more apart are alike %.3f (low notes %.3f); the 20 that stood out most still stand %.1f dB over their neighbours (low %.1f)\n", seconds, mid.alike, low.alike, mid.standing, low.standing);
            CHECK(mid.alike < 0.12 && low.alike < 0.45 && mid.standing < 2.5 && low.standing < 5.0);
        }
        std::vector<float> still(6 * 48000), noise(6 * 48000);
        Noise n(5u);
        for (std::size_t i = 0; i < still.size(); ++i) {
            double sum = 0.0;
            for (int k = 0; k < 40; ++k) sum += std::sin(2.0 * kPi * (230.0 + 61.3 * k) * static_cast<double>(i) / 48000.0 + k) * std::exp(-static_cast<double>(i) / 48000.0 * (0.5 + 0.03 * k));
            still[i] = static_cast<float>(0.02 * sum) + 1e-4f * n.next();
            noise[i] = n.next();
        }
        // ...and forty notes that each slide up 3 Hz a second: a second apart they have moved four bins, so the
        // windows next to each other are partly alike and the far ones not at all; every two windows are taken.
        std::vector<float> sliding(6 * 48000);
        for (std::size_t i = 0; i < sliding.size(); ++i) {
            const double t = static_cast<double>(i) / 48000.0;
            double sum = 0.0;
            for (int k = 0; k < 40; ++k) sum += std::sin(2.0 * kPi * ((230.0 + 61.3 * k) * t + 1.5 * t * t) + k);
            sliding[i] = static_cast<float>(0.02 * sum) + 1e-4f * n.next();
        }
        const RingOn standing = ringOnOf(still, 1.0, 5, 200.0, 3000.0), none = ringOnOf(noise, 1.0, 5, 200.0, 3000.0), slid = ringOnOf(sliding, 1.0, 5, 200.0, 3000.0);
        SAY("hall     the ringing tool: forty notes standing still read alike %.3f, still standing %.1f dB; sliding %.3f, %.1f dB; noise %.3f, %.1f dB\n", standing.alike, standing.standing, slid.alike, slid.standing, none.alike, none.standing);
        CHECK(standing.alike > 0.8 && standing.standing > 15.0 && std::fabs(none.alike) < 0.05 && none.standing < 2.5);
        CHECK(std::fabs(slid.alike - 0.720) < 0.02);
    }

    // THE BENDS DO NOT BUZZ. Each line's read is worked out every 8 samples and held till the next (kBendEvery),
    // so it moves in small steps, and steps come back as a faint tone either side of a held one, at the rate they
    // come. A held 4 kHz sine, TONE full (the brightest), MIX full: what is 3 kHz and 6 kHz either side of it
    // (within 30 Hz), against it. Every 8 samples: 132 to 135 dB down at 3 kHz, 64 dB at 6 kHz (its own rate);
    // every 16 (the TICK, as the tank's) was 56 to 57 dB down at 3 kHz.
    {
        std::unique_ptr<Effect> h = fresh(hall, 0.6f, 0.45f, 1.f, 1.f);
        Stereo io(48000 * 7);
        io.l = io.r = sineOf(4000.0, 0.25, io.frames());
        through(*h, io);
        std::vector<double> power(32768, 0.0);
        for (int w = 0; w < 3; ++w) {
            const std::vector<double> size = spectrumOf(io.l.data() + 2 * 48000 + w * 65536, 65536);
            for (std::size_t i = 0; i < power.size(); ++i) power[i] += size[i] * size[i];
        }
        const auto band = [&](double hz) {
            double sum = 0.0;
            for (std::size_t i = static_cast<std::size_t>((hz - 30.0) / (48000.0 / 65536.0)); i <= static_cast<std::size_t>((hz + 30.0) / (48000.0 / 65536.0)); ++i) sum += power[i];
            return sum;
        };
        const double tone = band(4000.0), below3 = 10.0 * std::log10(band(1000.0) / tone), above3 = 10.0 * std::log10(band(7000.0) / tone);
        const double above6 = 10.0 * std::log10(band(10000.0) / tone);
        SAY("hall     a held 4 kHz sine, TONE full: 3 kHz below it %.1f dB, above %.1f dB; 6 kHz above %.1f dB\n", below3, above3, above6);
        CHECK(below3 < -60.0 && above3 < -60.0 && above6 < -60.0);
    }

    // A TURNED SETTING GLIDES. Each turned end to end AT ONCE (the worst a
    // player can do), under a held 100 Hz sine at MIX 50%. Two readings while
    // it gets there, each against the same reading with nothing turned (the
    // roughest of before, after, and the same room held all along where it was
    // turned to: a room whose notes move swells and dips under a held sine by
    // itself, most at a long DECAY, and that is not a click): the largest step,
    // and the sharpest corner (a click is a corner). See kHallTurn for the numbers.
    //   - DECAY, TONE and MIX: no rougher than the sound standing still.
    //   - SIZE: the room's pitch bends while it changes size (the lines take a
    //     tenth of a second), so for a moment there is more going on: a step
    //     2.3 times the steady one going small, and that is the bent sound, not
    //     a click. Ears decide whether it is wanted.
    {
        for (int p = 0; p < 4; ++p)
            for (int up = 0; up < 2; ++up) {
                std::unique_ptr<Effect> h = fresh(hall, 0.6f, 0.45f, 0.5f, 0.5f);
                h->setParam(p, up ? 0.f : 1.f);
                Stereo io(5 * 48000);
                io.l = io.r = sineOf(100.0, 0.5, io.frames());
                through(*h, io, 0, 96000);
                h->setParam(p, up ? 1.f : 0.f);
                through(*h, io, 96000, io.frames());
                std::unique_ptr<Effect> held = fresh(hall, 0.6f, 0.45f, 0.5f, 0.5f); // (its bends are the turned one's: both woke on sample 0)
                held->setParam(p, up ? 1.f : 0.f);
                Stereo still(io.frames());
                still.l = still.r = sineOf(100.0, 0.5, still.frames());
                through(*held, still);
                const auto cornerOf = [](const std::vector<float>& v, std::size_t from, std::size_t to) {
                    double most = 0.0;
                    for (std::size_t i = from + 2; i < to; ++i) most = std::fmax(most, std::fabs(static_cast<double>(v[i]) - 2.0 * v[i - 1] + v[i - 2]));
                    return most;
                };
                const auto corner = [&](std::size_t from, std::size_t to) { return cornerOf(io.l, from, to); };
                const double steady = std::fmax(std::fmax(largestJump(io.l, 48000, 96000), largestJump(io.l, 4 * 48000, 5 * 48000)), largestJump(still.l, 48000, 5 * 48000));
                const double steadyCorner = std::fmax(std::fmax(corner(48000, 96000), corner(4 * 48000, 5 * 48000)), cornerOf(still.l, 48000, 5 * 48000));
                const double step = largestJump(io.l, 96000 - 1, 4 * 48000) / steady, sharp = corner(96000 - 2, 4 * 48000) / steadyCorner;
                SAY("hall     %-5s turned %-4s at once: the largest step is %.2f of the steady one, the sharpest corner %.2f of the steady one\n", info.paramNames[p], up ? "up" : "down", step, sharp);
                CHECK(std::fabs(step - kHallTurn[p][up][0]) < 0.08 * kHallTurn[p][up][0]);
                CHECK(sharp < 1.25 * kHallTurn[p][up][1] + 0.1);
                if (p > 0) CHECK(step < 1.5 && sharp < 2.5);
            }
    }
    // MIX arrives in about 30 ms. Three rooms hear the same sine: one at MIX
    // none (the sine), one at full (the room alone), one turned from none to
    // full while sounding. The third is some of each of the others; how much
    // of each, in a stretch of 2 ms: the room's share is 0.03 in the first,
    // 0.18 from 5 ms, 0.96 from 100 ms, and the sine's share is what is left
    // (on the way the two slide straight across; at rest they are at equal power).
    {
        std::unique_ptr<Effect> h = fresh(hall, 0.6f, 0.45f, 0.5f, 0.f), room = fresh(hall, 0.6f, 0.45f, 0.5f, 1.f);
        Stereo io(96000), wet(0);
        io.l = io.r = sineOf(1000.0, 0.25, io.frames());
        const std::vector<float> in = io.l;
        wet = io;
        through(*room, wet);
        through(*h, io, 0, 48000);
        h->setParam(3, 1.f);
        through(*h, io, 48000, io.frames());
        // Least squares over a stretch: out = a x in + b x room.
        const auto shares = [&](std::size_t at, double* a, double* b) {
            double ii = 0, rr = 0, ir = 0, oi = 0, orr = 0;
            for (std::size_t i = at; i < at + 96; ++i) ii += static_cast<double>(in[i]) * in[i], rr += static_cast<double>(wet.l[i]) * wet.l[i], ir += static_cast<double>(in[i]) * wet.l[i], oi += static_cast<double>(io.l[i]) * in[i], orr += static_cast<double>(io.l[i]) * wet.l[i];
            const double det = ii * rr - ir * ir;
            *a = (oi * rr - orr * ir) / det, *b = (orr * ii - oi * ir) / det;
        };
        double dry[3], share[3];
        shares(48000, &dry[0], &share[0]);
        shares(48000 + 240, &dry[1], &share[1]);
        shares(48000 + 4800, &dry[2], &share[2]);
        SAY("hall     MIX turned to full: the room's share is %.3f over the first 2 ms, %.3f from 5 ms, %.4f from 100 ms; the sine's %.3f, %.3f, %.4f\n", share[0], share[1], share[2], dry[0], dry[1], dry[2]);
        // (0.938 from 100 ms, and 0.035 off in all, since the 20 Hz cut went in, 2026-12-01: 0.958 and 0.008 before. A
        // 1 kHz sine and a room's 1 kHz sine are much alike, so the fit is touchy; the ear-level checks are the sweep's.)
        CHECK(share[0] > 0.015 && share[0] < 0.06 && share[1] > 0.12 && share[1] < 0.24 && share[2] > 0.92 && share[2] < 0.985);
        for (int i = 0; i < 3; ++i) CHECK(std::fabs(dry[i] + share[i] - 1.0) < 0.05); // (the room's early echoes are a little like the sine itself, and the fit shares that out)
        // ...and turned back to none it lands: the sound untouched, to the bit, within a second.
        h->setParam(3, 0.f);
        Stereo more(96000);
        more.l = more.r = in;
        through(*h, more);
        bool untouched = true;
        for (std::size_t i = 48000; i < 96000; ++i) untouched = untouched && more.l[i] == in[i];
        CHECK(untouched && more.l[100] != in[100]);
    }
    // SIZE LANDS: once it has got there, the room is exactly the room of that
    // size. Two rooms with the same past, turned from small to large while
    // sounding; one is then given a click. What that click adds is what it adds
    // to two rooms that were large all along, with the same past (the bends are
    // alike in all four: each woke on the same sample), for half a second: the
    // gap and every line are whole numbers of samples again, and every gain is
    // where it was going. (Until every line was bent, 2026-11-25, it was held
    // against a fresh room, up to where its first bent line came back.)
    {
        std::unique_ptr<Effect> a = fresh(hall, 0.f, 0.45f, 0.5f, 1.f), b = fresh(hall, 0.f, 0.45f, 0.5f, 1.f), c = fresh(hall, 1.f, 0.45f, 0.5f, 1.f), d = fresh(hall, 1.f, 0.45f, 0.5f, 1.f);
        Stereo ioA(4 * 48000), ioB(0);
        Noise noise(11u);
        for (std::size_t i = 0; i < 24000; ++i) ioA.l[i] = ioA.r[i] = 0.25f * noise.next();
        ioB = ioA;
        ioA.l[3 * 48000] = ioA.r[3 * 48000] = 1.f;
        Stereo ioC = ioA, ioD = ioB;
        for (Effect* e : {a.get(), b.get()}) {
            Stereo& io = e == a.get() ? ioA : ioB;
            through(*e, io, 0, 12000);
            e->setParam(0, 1.f);
            through(*e, io, 12000, io.frames());
        }
        through(*c, ioC);
        through(*d, ioD);
        float apart = 0.f, loud = 0.f;
        std::vector<float> want(24000);
        for (std::size_t i = 0; i < want.size(); ++i) {
            const std::size_t at = 3 * 48000 + i;
            want[i] = ioC.l[at] - ioD.l[at];
            apart = std::fmax(apart, std::fabs((ioA.l[at] - ioB.l[at]) - want[i])), loud = std::fmax(loud, std::fabs(want[i]));
        }
        SAY("hall     SIZE turned and landed: a click then differs from a room large all along by %.1e at most (the click's own sound is %.2f)\n", static_cast<double>(apart), static_cast<double>(loud));
        CHECK(apart < 2e-6f && loud > 0.01f && soundAt(want) >= 1152 && soundAt(want) < 1152 + 30);
        CHECK(rmsOf(want, 1440 + 1800, want.size()) > 1e-3); // (the lines are in it: it is not only the early sound)
    }

    // SILENCE IN, SILENCE OUT IN THE END, AND NOTHING TOO SMALL TO HOLD ON
    // THE WAY, with the processor's flush-to-zero off. A click, then nothing:
    // the room fades on a floor 360 dB down (never through the numbers too
    // small to hold), and a quarter of a second after it has held nothing
    // over 240 dB down it is asleep: exact zeros. At DECAY 2.0 s that is
    // 6.7 s after the click; at 0.3 s, 1.3 s; at 20 s, 60 s.
    {
        struct Row { float size, decay, tone, mix; double seconds, asleepBy; };
        const Row rows[4] = {{0.6f, 0.45f, 0.5f, 1.f, 9.0, 7.55}, {0.f, 0.f, 1.f, 0.5f, 3.0, 1.29}, {1.f, 0.f, 0.f, 1.f, 3.0, 1.44}, {0.3f, 1.f, 0.75f, 1.f, 70.0, 60.4}};
        for (const Row& row : rows) {
            std::unique_ptr<Effect> h = fresh(hall, row.size, row.decay, row.tone, row.mix);
            const TooSmall marks;
            Stereo io(static_cast<std::size_t>(row.seconds * 48000.0));
            io.l[0] = io.r[0] = 1.f;
            through(*h, io);
            const bool seen = marks.seen();
            std::size_t last = 0;
            float smallest = 1.f;
            for (std::size_t i = 1; i < io.frames(); ++i) {
                if (io.l[i] != 0.f) last = i, smallest = std::fmin(smallest, std::fabs(io.l[i]));
                if (io.r[i] != 0.f) last = i > last ? i : last, smallest = std::fmin(smallest, std::fabs(io.r[i]));
            }
            SAY("hall     decay %5.2f s size %3.0f%%: the last sample that is not zero is %.2f s in; the smallest that came out is %.1e\n", 0.3 * std::pow(20.0 / 0.3, row.decay), row.size * 100.0, static_cast<double>(last) / 48000.0, static_cast<double>(smallest));
            CHECK(!seen);
            CHECK(std::fabs(static_cast<double>(last) / 48000.0 - row.asleepBy) < 0.06 * row.asleepBy + 0.05);
            CHECK(smallest > 1e-25f && io.l.back() == 0.f && io.r.back() == 0.f);
        }
        // The same with sound coming in that is itself too small to hold (another effect's dying tail): it is taken as none.
        std::unique_ptr<Effect> h = fresh(hall, 0.6f, 0.f, 1.f, 0.5f);
        Stereo io(4 * 48000);
        io.l.assign(io.frames(), 1e-39f);
        io.r.assign(io.frames(), -1e-39f);
        io.l[0] = io.r[0] = 0.5f;
        const TooSmall marks;
        through(*h, io);
        const bool seen = marks.seen();
        CHECK(!seen && rmsOf(io.l, 730, 4800) > 1e-3 && io.l.back() == 0.f && io.r.back() == 0.f);
    }
    CHECK(sameFlushed(hall, 0.6f, 0.f, 0.75f, 0.5f, 3.0)); // the same with the processor's flush-to-zero on or off, to the bit
    CHECK(sameFlushed(hall, 0.2f, 0.3f, 0.2f, 1.f, 6.0));
    // And by the clock (the app's way, flush-to-zero OFF). A block of 64 takes
    // 2.7 us while the tail is loud, 2.8 us at its slowest in 40 s, 0.13 us
    // asleep. With the floor and the sleep taken out it was measured at 2.7 us,
    // then 30 us from the second second, then 100 to 130 us for good.
    {
        std::unique_ptr<Effect> h = fresh(hall, 0.6f, 0.45f, 0.5f, 1.f);
        const TailTimes took = tailTimes(*h, 40);
        SAY("flush    hall (flush-to-zero OFF): a block takes %.2f us early, %.2f us at its slowest, %.2f us at the end (asleep)\n", took.early, took.slowest, took.late);
        CHECK(took.slowest < 3.0 * took.early + 5.0 && took.late < 0.5 * took.early + 1.0);
    }
    // A SOUND COMING IN STARTS THE QUIET COUNT AGAIN. Woken by a sound too faint to put anything over kQuiet in
    // the room (5e-14: over kNothing), it would fall asleep a quarter of a second later (12000 samples); a click
    // 100 samples before that must be answered, though it takes the gap and the smearing (19 ms) to reach the lines.
    {
        std::unique_ptr<Effect> h = fresh(hall, 0.6f, 0.45f, 0.5f, 1.f), box = fresh(hall, 0.6f, 0.45f, 0.5f, 1.f);
        Stereo io(48000);
        io.l[0] = io.r[0] = 5e-14f;
        io.l[11900] = io.r[11900] = 1.f;
        through(*h, io);
        const Stereo want = clickBoth(*box, 0.5);
        const double answer = rmsOf(io.l, 11900, 11900 + 24000), fresh = rmsOf(want.l, 0, 24000);
        SAY("hall     woken by a faint sound, clicked 100 samples before it would sleep: the room answers at %.5f (a fresh room %.5f)\n", answer, fresh);
        float early = 0.f, apart = 0.f;
        for (std::size_t i = 0; i < 1500; ++i) early = std::fmax(early, std::fabs(want.l[i])), apart = std::fmax(apart, std::fabs(io.l[11900 + i] - want.l[i]));
        CHECK(std::fabs(answer / fresh - 1.0) < 0.1 && apart < 1e-6f && early > 0.01f); // (the early echoes, as a fresh room's)
    }
    // HOWEVER IT IS CUT INTO BLOCKS, THE SAME TO THE LAST BIT (2026-11-25: until then its bend was worked out at
    // each end of a call, and it fell asleep and woke at a call's edge, so blocks of 64 and of 48 were apart from
    // 0.02 s). 150 s, four ways (blocks of 64, of 48, of 1 to 61 in turn, of 256), both sides, through the tail,
    // the sleep, and a waking part way through a block by a sound far too faint to hear (and asleep again, but for
    // DECAY 20 s). Settings at rest (a setting turned glides a call at a time, as CHORUS's and TAPE's: engine.md).
    // Four rooms, one on a bus.
    {
        struct Cut { float size, decay, tone, mix; bool bus; };
        for (const Cut& c : {Cut{0.6f, 0.45f, 0.5f, 0.5f, false}, Cut{0.1f, 0.2f, 1.f, 1.f, false}, Cut{1.f, 1.f, 0.f, 0.3f, false}, Cut{0.37f, 0.6f, 0.8f, 0.7f, true}}) {
            const std::size_t second = 48000;
            std::vector<float> in(150 * second, 0.f);
            Noise noise(31u);
            for (std::size_t i = 0; i < 4800; ++i) in[1000 + i] = 0.5f * noise.next();
            in[120 * second + 1237] = 5e-5f;
            std::vector<float> ways[4];
            const std::size_t sizes[4] = {64, 48, 0, 256}; // 0: odd sizes, 1 to 61 in turn
            for (int way = 0; way < 4; ++way) {
                std::unique_ptr<Effect> h = fresh(hall, c.size, c.decay, c.tone, c.mix);
                if (c.bus) h->setOnBus(true);
                Stereo io(in.size());
                io.l = io.r = in;
                for (std::size_t i = 0; i < in.size(); ++i) io.r[i] = -0.5f * in[i];
                for (std::size_t at = 0, n = sizes[way] ? sizes[way] : 1; at < io.frames(); at += n, n = sizes[way] ? sizes[way] : n % 61 + 1) {
                    if (at + n > io.frames()) n = io.frames() - at;
                    h->process(io.l.data() + at, io.r.data() + at, static_cast<int>(n));
                }
                ways[way] = io.l;
                ways[way].insert(ways[way].end(), io.r.begin(), io.r.end());
            }
            std::size_t firstApart = ways[0].size();
            for (int way = 1; way < 4; ++way)
                for (std::size_t i = 0; i < ways[0].size(); ++i)
                    if (ways[way][i] != ways[0][i]) firstApart = std::min(firstApart, i);
            // (And it did all of it: rang, slept, was woken by the faint sound, and slept again.)
            const std::vector<float>& l = ways[0];
            std::size_t lastBefore = 0, lastAfter = 0;
            for (std::size_t i = 0; i < 120 * second; ++i) lastBefore = l[i] != 0.f ? i : lastBefore;
            for (std::size_t i = 120 * second; i < 150 * second; ++i) lastAfter = l[i] != 0.f ? i : lastAfter;
            SAY("hall     size %3.0f%% decay %5.2f s tone %3.0f%%%s: cut into blocks four ways, first apart at %s; asleep from %.2f s, woken and asleep again from %.2f s\n", c.size * 100.0, 0.3 * std::pow(20.0 / 0.3, c.decay), c.tone * 100.0,
                c.bus ? " on a bus" : "", firstApart == ways[0].size() ? "nowhere" : "SOMEWHERE", static_cast<double>(lastBefore) / 48000.0, static_cast<double>(lastAfter) / 48000.0);
            CHECK(firstApart == ways[0].size());
            CHECK(lastBefore > 1 * second && lastBefore < 118 * second && lastAfter > 120 * second && (lastAfter < 149 * second) == (c.decay < 1.f));
            CHECK(rmsOf(l, 120 * second + 1237 + 96, 120 * second + 48000) > 1e-12);
        }
    }
    // Woken by a new sound, it plays as one fresh from the box does (the bend
    // starts again too; what is left in the room is under 240 dB down); and a
    // setting turned while it slept is simply there.
    {
        std::unique_ptr<Effect> slept = fresh(hall, 0.f, 0.f, 0.5f, 0.7f), box = fresh(hall, 0.f, 0.f, 0.5f, 0.7f), turned = fresh(hall, 1.f, 0.f, 0.5f, 0.f);
        const Stereo first = clickBoth(*slept, 3.0), a = clickBoth(*slept, 3.0, 0.5f, -0.25f), b = clickBoth(*box, 3.0, 0.5f, -0.25f);
        float apart = 0.f;
        for (std::size_t i = 0; i < a.frames(); ++i) apart = std::fmax(apart, std::fmax(std::fabs(a.l[i] - b.l[i]), std::fabs(a.r[i] - b.r[i])));
        CHECK(first.l.back() == 0.f && a.l.back() == 0.f && apart < 1e-9f && rmsOf(a.l, 96, 4800) > 1e-3);
        clickBoth(*turned, 0.1, 0.f, 0.f);
        turned->setParam(0, 0.f);
        turned->setParam(3, 0.7f);
        const Stereo c = clickBoth(*turned, 3.0, 0.5f, -0.25f);
        CHECK(c.l == b.l && c.r == b.r);
        // Asleep, with nothing coming in, what comes out is nothing; at MIX 0 the sound is not touched at all.
        Stereo faint(256);
        faint.l.assign(256, 1e-20f);
        through(*slept, faint);
        CHECK(faint.l[0] == 0.f && faint.l[255] == 0.f);
        slept->setParam(3, 0.f);
        faint.l.assign(256, 1e-20f);
        through(*slept, faint);
        CHECK(faint.l[0] == 1e-20f && faint.l[255] == 1e-20f);
    }
}

// ---- 4. flush-to-zero ------------------------------------------------------------------------

// Whether a sum that should come out too small to hold comes out as nothing.
static bool tinyIsZero() {
    volatile float small = 1e-30f, smaller = 1e-10f;
    volatile float product = small * smaller; // 1e-40: a denormal, or zero when flushed
    // Its bits, not `product == 0`: where a vanishing number coming in counts
    // as zero, that comparison says yes to one that was never flushed.
    const float got = product;
    std::uint32_t bits;
    std::memcpy(&bits, &got, sizeof bits);
    return bits == 0u;
}

// Whether a number that small coming IN counts as nothing.
static bool tinyInIsZero() {
    volatile float small = 1e-30f, smaller = 1e-10f, big = 1e30f;
    const bool was = flushDenormals(false);
    volatile float vanishing = small * smaller; // made with it off: 1e-40, a real vanishing number
    flushDenormals(was);
    volatile float product = vanishing * big;   // 1e-10 as plain arithmetic; nothing if `vanishing` reads as zero
    return product == 0.f;
}

// An "effect" that only looks at the thread it is run on.
struct ThreadProbe : Effect {
    std::thread::id home;
    std::atomic<int>* elsewhere;
    std::atomic<int>* unflushed;
    std::atomic<int>* runs;
    void setParam(int, float) override {}
    void process(float*, float*, int) override {
        runs->fetch_add(1);
        if (!tinyIsZero() || !denormalsFlushed()) unflushed->fetch_add(1);
        if (std::this_thread::get_id() != home) elsewhere->fetch_add(1);
        // Long enough for a helper to wake and take a track of its own.
        const auto until = std::chrono::steady_clock::now() + std::chrono::microseconds(100);
        while (std::chrono::steady_clock::now() < until) {}
    }
};

static void testFlushToZero() {
    const bool was = flushDenormals(true);
    const bool can = denormalsFlushed(); // false on a processor this does not know
    flushDenormals(was);
    if (!can) {
        std::printf("NOTE flush-to-zero is not available on this processor: its tests were skipped\n");
        return;
    }
    // The switch itself.
    CHECK(!was && !denormalsFlushed() && !tinyIsZero()); // a thread starts with it off
    CHECK(!tinyInIsZero());
    CHECK(flushDenormals(true) == false && denormalsFlushed() && tinyIsZero() && tinyInIsZero());
    CHECK(flushDenormals(true) == true && denormalsFlushed());
    CHECK(flushDenormals(false) == true && !denormalsFlushed() && !tinyIsZero());
    CHECK(flushDenormals(false) == false);
    {
        const FlushDenormals on;
        CHECK(denormalsFlushed() && tinyIsZero());
        {
            const FlushDenormals again;
            CHECK(denormalsFlushed());
        }
        CHECK(denormalsFlushed()); // the inner one put back "on"
    }
    CHECK(!denormalsFlushed() && !tinyIsZero());

    // The engine, asked to: on for the whole of render() on the thread that
    // calls it, and on every helper; and the caller's thread is as it was
    // afterwards. Not asked (as it starts): off everywhere.
    {
        std::unique_ptr<Engine> engine(new Engine);
        std::atomic<int> elsewhere{0}, unflushed{0}, runs{0};
        for (int t = 1; t < 4; ++t) CHECK(engine->addSynthTrack(t, SynthKind::Sampler));
        for (int t = 0; t < 4; ++t) {
            std::unique_ptr<ThreadProbe> probe(new ThreadProbe);
            probe->home = std::this_thread::get_id();
            probe->elsewhere = &elsewhere;
            probe->unflushed = &unflushed;
            probe->runs = &runs;
            engine->setTrackEffect(t, 0, std::move(probe));
        }
        std::vector<float> out(128);
        CHECK(!engine->flushesDenormals());
        engine->render(out.data(), 64);
        CHECK(runs.load() == 4 && elsewhere.load() == 0 && unflushed.load() == 4); // not asked: off
        engine->setFlushDenormals(true);
        CHECK(engine->flushesDenormals());
        runs = 0;
        unflushed = 0;
        engine->render(out.data(), 64);
        CHECK(runs.load() == 4 && elsewhere.load() == 0 && unflushed.load() == 0); // no helpers: all here, all flushed
        CHECK(!denormalsFlushed());                                                  // and put back
        engine->useWorkers(3);
        for (int i = 0; i < 4000 && elsewhere.load() < 50; ++i) engine->render(out.data(), 64);
        CHECK(elsewhere.load() >= 50); // the helpers did take tracks
        CHECK(unflushed.load() == 0);
        CHECK(!denormalsFlushed());
        // A thread that already had it on keeps it on.
        flushDenormals(true);
        engine->render(out.data(), 64);
        CHECK(denormalsFlushed());
        flushDenormals(false);
        // Turned off again: off on the helpers too, from the next chunk.
        engine->setFlushDenormals(false);
        runs = 0;
        elsewhere = 0;
        for (int i = 0; i < 4000 && elsewhere.load() < 50; ++i) engine->render(out.data(), 64);
        CHECK(elsewhere.load() >= 50 && unflushed.load() == runs.load());
        engine->useWorkers(0);
    }

    // WHAT IT CHANGES, measured. Every pinned case again with it on, sample
    // against sample. Today: every one comes out the same to the last bit. Until 2026-12-01 one did not:
    // "drive, none and bright", where DRIVE's tone filter at its brightest fell from a sound to nothing inside
    // one chunk, through numbers too small to hold; DRIVE was rebuilt then and looks after its own (the tick's
    // kTiny). In any tail the samples that may differ are all below 1e-30 (600 dB down; a 16-bit file's smallest
    // step is 3e-5). Flushed, they are zero, or differ in their last bits.
    {
        int changed = 0;
        float biggest = 0.f;
        std::string which;
        for (int i = 0; i < kPinCount; ++i) {
            const Stereo plain = renderPin(kPins[i]);
            Stereo flushed;
            {
                const FlushDenormals on;
                flushed = renderPin(kPins[i]);
            }
            int differ = 0;
            for (int side = 0; side < 2; ++side) {
                const std::vector<float>& a = side ? plain.r : plain.l;
                const std::vector<float>& b = side ? flushed.r : flushed.l;
                for (std::size_t n = 0; n < a.size(); ++n) {
                    if (std::memcmp(&a[n], &b[n], sizeof(float)) == 0) continue;
                    ++differ;
                    biggest = std::fmax(biggest, std::fmax(std::fabs(a[n]), std::fabs(b[n])));
                }
            }
            if (differ) {
                ++changed;
                which += std::string(which.empty() ? "" : "; ") + kPins[i].name;
                SAY("flush    pinned case \"%s\": %d samples differ\n", kPins[i].name, differ);
            }
        }
        SAY("flush    %d of %d pinned cases differ with it on; the largest sample that differs is %g\n", changed, kPinCount, static_cast<double>(biggest));
        CHECK(biggest < 1e-30f);
        if (mathsPrint() == kPinMaths) CHECK(changed == 0); // ("drive, none and bright" differed until DRIVE looked after its own small numbers, 2026-12-01)
        // The pinned song goes through the engine, which leaves it off: checked in testWholeSong.
    }
    // The same on a long tail. ROOM at its smallest, a click, then eight seconds. Not one sample differs: it
    // looks after its own small numbers and falls asleep (since 2026-12-01; the old REVERB had about 9500 differ,
    // the first 4.9 s in, the largest of them 7e-31).
    {
        std::unique_ptr<Effect> plain = fresh(EffectKind::Reverb, 0.f, 0.5f, 1.f), flushed = fresh(EffectKind::Reverb, 0.f, 0.5f, 1.f);
        const std::vector<float> a = impulseOf(*plain, 8.0);
        std::vector<float> b;
        {
            const FlushDenormals on;
            b = impulseOf(*flushed, 8.0);
        }
        int differ = 0;
        float biggest = 0.f;
        std::size_t firstAt = 0;
        for (std::size_t i = 0; i < a.size(); ++i) {
            if (std::memcmp(&a[i], &b[i], sizeof(float)) == 0) continue;
            if (!differ) firstAt = i;
            ++differ;
            biggest = std::fmax(biggest, std::fmax(std::fabs(a[i]), std::fabs(b[i])));
        }
        SAY("flush    reverb tail: %d samples differ, from %.2f s; the largest is %g\n", differ, static_cast<double>(firstAt) / 48000.0, static_cast<double>(biggest));
        CHECK(biggest < 1e-30f);
        CHECK(differ == 0 && rmsOf(a, 0, 4800) > 1e-3);
        CHECK(b.back() == 0.f && a.back() == 0.f);
    }
}

// A reverb fed a click and then silence for a long time does not slow down.
static void testReverbDoesNotSlowDown() {
    const FlushDenormals on; // as the engine runs it
    for (float size : {0.f, 0.6f}) {
        std::unique_ptr<Effect> r = fresh(EffectKind::Reverb, size, 0.5f, 1.f);
        Stereo io(kMaxBlock);
        // The time of a block, as the quickest of five runs of them: a busy machine (other builds
        // going on) takes the processor away for a moment, and that is not the effect being slow.
        const auto blocks = [&](int count) {
            double best = 1e30;
            for (int part = 0; part < 5; ++part) {
                const auto t0 = std::chrono::steady_clock::now();
                for (int i = 0; i < count / 5; ++i) {
                    io.l.assign(kMaxBlock, 0.f);
                    io.r.assign(kMaxBlock, 0.f);
                    r->process(io.l.data(), io.r.data(), kMaxBlock);
                }
                best = std::min(best, std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / (count / 5));
            }
            return best;
        };
        io.l[0] = io.r[0] = 1.f;
        r->process(io.l.data(), io.r.data(), kMaxBlock);
        const double early = blocks(750); // the first second: the tail is loud
        // Then 40 seconds of silence, timed a second at a time; the slowest second counts.
        double slowest = 0.0;
        for (int second = 0; second < 40; ++second) {
            const double took = blocks(750);
            slowest = took > slowest ? took : slowest;
        }
        const double late = blocks(750);
        SAY("flush    reverb size %3.0f%%: a block takes %.2f us early, %.2f us at its slowest, %.2f us at the end\n", size * 100.0, early, slowest, late);
        // Generous: three times, plus room for a busy machine. Vanishing
        // numbers unflushed cost ten to thirty times.
        CHECK(slowest < 3.0 * early + 20.0 && late < 3.0 * early + 20.0);
        CHECK(io.l[kMaxBlock - 1] == 0.f || size > 0.f); // and the short one has ended in exact zeros
    }
}

// ---- 5. the fade when an effect is swapped ------------------------------------------------------

// A steady 100 Hz sine in place of whatever the track's instrument made: put
// in a track's first slot, it gives the second slot something to work on.
struct SineSource : Effect {
    double phase = 0.0;
    void setParam(int, float) override {}
    void process(float* left, float* right, int frames) override {
        for (int i = 0; i < frames; ++i) {
            left[i] = right[i] = static_cast<float>(0.5 * std::sin(phase));
            phase += 2.0 * kPi * 100.0 / 48000.0;
        }
    }
};
// An effect that counts what is done to it, to see when it runs and when it is freed.
struct Counted : Effect {
    static std::atomic<int> alive, freed;
    std::atomic<int>* frames;
    explicit Counted(std::atomic<int>* f) : frames(f) { alive.fetch_add(1); }
    ~Counted() override {
        alive.fetch_sub(1);
        freed.fetch_add(1);
    }
    void setParam(int, float) override {}
    void process(float* left, float* right, int n) override {
        if (frames) frames->fetch_add(n);
        for (int i = 0; i < n; ++i) left[i] = right[i] = 0.f; // it silences the track: easy to see in the output
    }
};
std::atomic<int> Counted::alive{0};
std::atomic<int> Counted::freed{0};

static std::vector<float> leftOf(Engine& engine, int frames) {
    std::vector<float> both(static_cast<std::size_t>(2 * frames)), left(static_cast<std::size_t>(frames));
    engine.render(both.data(), frames);
    for (int i = 0; i < frames; ++i) left[static_cast<std::size_t>(i)] = both[static_cast<std::size_t>(2 * i)];
    return left;
}

// An engine whose first track makes a steady sine (0.5 times the track's level of 0.65).
static std::unique_ptr<Engine> sineEngine() {
    std::unique_ptr<Engine> engine(new Engine);
    engine->setTrackEffect(0, 0, std::unique_ptr<Effect>(new SineSource));
    return engine;
}
static const double kEngineSine = 0.5 * 0.65;
static const int kFade = 480; // 10 ms at 48 kHz

// NO CLICK ON A SWAP: `from` is in the slot (None: empty) and has run for a
// second; then `to` goes in. The largest step in the 50 ms around the swap,
// counted in the sine's own. `master`: the master's slot instead of the track's.
// `held`, if given, gets the roughest of the two held still: `from` in the half second before the swap,
// `to` in the 50 ms after that 50 ms (FUZZ makes the sine nearly square, RING multiplies it by another).
static double swapJump(EffectKind from, EffectKind to, bool master = false, double* held = nullptr) {
    std::unique_ptr<Engine> engine = sineEngine();
    const int track = master ? kMasterTrack : 0, slot = master ? 0 : 1;
    CHECK(engine->setEffect(track, slot, from));
    std::vector<float> all = leftOf(*engine, 48000);
    CHECK(engine->setEffect(track, slot, to));
    const std::vector<float> after = leftOf(*engine, 4800);
    all.insert(all.end(), after.begin(), after.end());
    engine->collectGarbage();
    if (held) *held = std::fmax(largestJump(all, 24000, 48000 - 2), largestJump(all, 48000 + 2400, 48000 + 4800)) / sineStep(100.0, kEngineSine);
    return largestJump(all, 48000 - 2, 48000 + 2400) / sineStep(100.0, kEngineSine);
}

// ---- COMP ------------------------------------------------------------------------------------

// What a compressor should turn a level down by, worked out here from its
// description and not from its code: nothing below the knee, (1 - 1/ratio)
// of the dB over the threshold above it, a curve across the 6 dB between.
static double shouldTurnDown(double levelDb, double thresholdDb, double ratio) {
    const double over = levelDb - thresholdDb, slope = 1.0 - 1.0 / ratio, knee = 6.0;
    if (over <= -0.5 * knee) return 0.0;
    if (over >= 0.5 * knee) return slope * over;
    return slope * (over + 0.5 * knee) * (over + 0.5 * knee) / (2.0 * knee);
}
static double shouldMakeUp(double thresholdDb, double ratio) {
    const double half = 0.5 * (1.0 - 1.0 / ratio) * -thresholdDb;
    return half > 12.0 ? 12.0 : half;
}
static double ampOf(double levelDb) { return std::pow(10.0, levelDb / 20.0); }

// THE GAIN AS IT GOES: a sine goes in whose level is `levels[n]` dB for the
// n-th stretch of `each` samples; out comes how many dB the effect has the
// sound up or down at every sample (read where the sine is well away from
// zero, and held between).
static std::vector<double> gainOf(Effect& effect, double hz, const std::vector<double>& levels, std::size_t each, std::vector<float>* output = nullptr, double rate = 48000.0) {
    Stereo io(levels.size() * each);
    for (std::size_t i = 0; i < io.frames(); ++i) io.l[i] = io.r[i] = static_cast<float>(ampOf(levels[i / each]) * std::sin(2.0 * kPi * hz * static_cast<double>(i) / rate));
    const std::vector<float> in = io.l;
    through(effect, io);
    std::vector<double> gain(io.frames(), 0.0);
    double last = 0.0;
    for (std::size_t i = 0; i < io.frames(); ++i) {
        if (std::fabs(in[i]) > 0.4 * ampOf(levels[i / each])) last = dB(std::fabs(io.l[i] / in[i]));
        gain[i] = last;
    }
    if (output) *output = io.l;
    return gain;
}
// When a run of numbers first gets `part` of the way from `from` to `to`, counted from `start`, in ms. Between samples.
static double msToReach(const std::vector<double>& v, std::size_t start, double from, double to, double part, double rate = 48000.0) {
    const double mark = from + (to - from) * part;
    for (std::size_t i = start + 1; i < v.size(); ++i)
        if ((v[i] - mark) * (to - from) >= 0.0) {
            const double between = v[i] != v[i - 1] ? (mark - v[i - 1]) / (v[i] - v[i - 1]) : 0.0;
            return (static_cast<double>(i - 1 - start) + between) * 1000.0 / rate;
        }
    return -1.0;
}

static const float kCompRatio[6] = {0.05f, 0.2f, 0.4f, 0.58f, 0.7f, 0.9f}; // 1.5, 2, 3, 4, 8, 20 to 1
static float compThreshold(double dBs) { return static_cast<float>((dBs + 48.0) / 48.0); }

static double underTheNote(Effect& effect, int hz, double amp); // (below, with LIMITER)
static void testComp() {
    const EffectKind kind = EffectKind::Comp;
    // Its row: what a song stores.
    const EffectInfo& info = effectInfo(kind);
    CHECK(std::string(info.name) == "COMP" && std::string(info.word) == "comp" && info.params == 4 && info.family == EffectFamily::Level);
    CHECK(std::string(info.paramNames[0]) == "THRESHOLD" && std::string(info.paramNames[1]) == "RATIO" && std::string(info.paramNames[2]) == "SPEED" && std::string(info.paramNames[3]) == "MIX");
    CHECK(info.defaults[0] == 0.625f && info.defaults[1] == 0.58f && info.defaults[2] == 0.4f && info.defaults[3] == 1.f);
    CHECK(effectChoices(kind, 1) == 6 && effectChoices(kind, 0) == 0 && effectChoices(kind, 2) == 0 && effectChoices(kind, 3) == 0);
    CHECK(reads(kind, 0, 0.f) == "-48 DB" && reads(kind, 0, 1.f) == "0 DB" && reads(kind, 0, 0.625f) == "-18 DB" && reads(kind, 0, 0.5f) == "-24 DB");
    static const char* const ratioNames[6] = {"1.5:1", "2:1", "3:1", "4:1", "8:1", "20:1"};
    for (int i = 0; i < 6; ++i) CHECK(reads(kind, 1, kCompRatio[i]) == ratioNames[i]);
    CHECK(reads(kind, 1, 0.f) == "1.5:1" && reads(kind, 1, 1.f) == "20:1");
    CHECK(reads(kind, 2, 0.f) == "1/50 MS" && reads(kind, 2, 1.f) == "30/400 MS" && reads(kind, 2, 0.4f) == "4/115 MS" && reads(kind, 3, 0.5f) == "50%");

    // THE CURVE: a steady 1 kHz sine at eleven levels, at three thresholds and
    // three ratios. What comes out against what should: the level, less the
    // turn-down, plus the make-up. Today the worst of the 99 is 0.1 dB out.
    //   e.g. THRESHOLD -24 DB, RATIO 4:1 (make-up 9.0 dB):
    //     in    -40    -36    -32    -28    -24    -20    -16    -12     -8     -4      0 dB
    //     out   -31.0  -27.0  -23.0  -19.1  -15.6  -13.6  -13.0  -12.0  -11.0  -10.0   -9.0
    {
        double worst = 0.0;
        const double ratios[3] = {2.0, 4.0, 20.0};
        const float ratioAt[3] = {kCompRatio[1], kCompRatio[3], kCompRatio[5]};
        for (double threshold : {-36.0, -24.0, -12.0})
            for (int r = 0; r < 3; ++r) {
                std::unique_ptr<Effect> c = fresh(kind, compThreshold(threshold), ratioAt[r], 0.4f, 1.f);
                if (gMeasure) std::printf("comp     %3.0f dB, %2.0f:1 (make-up %4.1f):", threshold, ratios[r], shouldMakeUp(threshold, ratios[r]));
                for (int n = 0; n < 11; ++n) {
                    const double in = -40.0 + 4.0 * n;
                    const double out = in + levelAt(*c, 1000, ampOf(in));
                    const double want = in - shouldTurnDown(in, threshold, ratios[r]) + shouldMakeUp(threshold, ratios[r]);
                    SAY(" %6.1f", out);
                    worst = std::fabs(out - want) > worst ? std::fabs(out - want) : worst;
                    CHECK(std::fabs(out - want) < 0.15);
                }
                SAY("\n");
            }
        SAY("comp     the curve: the worst of 99 levels is %.2f dB from what it should be\n", worst);
    }
    // THE KNEE: across the 6 dB around the threshold the turn-down eases in.
    // Half a dB at a time from 4 dB under to 4 over, at -24 DB, 4:1. Today
    // every one is within 0.01 dB; at the threshold itself it is 0.56 dB down
    // (a hard corner would be 0, and a 3 dB knee 0.28).
    {
        std::unique_ptr<Effect> c = fresh(kind, compThreshold(-24.0), kCompRatio[3], 0.4f, 1.f);
        double worst = 0.0;
        for (int n = -8; n <= 8; ++n) {
            const double in = -24.0 + 0.5 * n;
            const double down = 9.0 - levelAt(*c, 1000, ampOf(in));
            worst = std::fabs(down - shouldTurnDown(in, -24.0, 4.0)) > worst ? std::fabs(down - shouldTurnDown(in, -24.0, 4.0)) : worst;
            CHECK(std::fabs(down - shouldTurnDown(in, -24.0, 4.0)) < 0.04);
        }
        SAY("comp     the knee: the worst of 17 levels is %.3f dB out\n", worst);
        CHECK(shouldTurnDown(-24.0, -24.0, 4.0) == 0.5625 && shouldTurnDown(-27.0, -24.0, 4.0) == 0.0 && shouldTurnDown(-21.0, -24.0, 4.0) == 2.25);
    }
    // THE MAKE-UP: half of what a full-scale sound is turned down by, and
    // never more than 12 dB. A sound far under the threshold comes up by just that.
    //   Today: -18 DB 4:1 +6.75; -24 DB 4:1 +9.0; -12 DB 2:1 +3.0; -48 DB 20:1 +12.0 (would be 22.8); 0 DB +0.0.
    {
        struct Row { double threshold, ratio; float ratioAt; };
        const Row rows[5] = {{-18.0, 4.0, kCompRatio[3]}, {-24.0, 4.0, kCompRatio[3]}, {-12.0, 2.0, kCompRatio[1]}, {-48.0, 20.0, kCompRatio[5]}, {0.0, 8.0, kCompRatio[4]}};
        for (const Row& row : rows) {
            std::unique_ptr<Effect> c = fresh(kind, compThreshold(row.threshold), row.ratioAt, 0.4f, 1.f);
            const double up = levelAt(*c, 1000, ampOf(-70.0));
            SAY("comp     make-up at %3.0f dB, %2.0f:1: %+.2f dB\n", row.threshold, row.ratio, up);
            CHECK(std::fabs(up - shouldMakeUp(row.threshold, row.ratio)) < 0.02);
        }
        CHECK(shouldMakeUp(-48.0, 20.0) == 12.0 && shouldMakeUp(-18.0, 4.0) == 6.75);
    }
    // ATTACK AND RELEASE, from a step in level: a 4 kHz sine at -40 dB (left
    // alone), then at -4 dB for a second (turned down 15 dB at -24 DB, 4:1),
    // then at -40 again. The attack is how long the turn-down takes to get
    // 63% of the way there, in dB; the release how long to come 63% of the
    // way back. Against what SPEED reads. Today:
    //   SPEED 0%    reads 1/50 MS      measured  1.0 /  51 ms
    //   SPEED 40%   reads 4/115 MS     measured  3.9 / 119 ms
    //   SPEED 100%  reads 30/400 MS    measured 30.0 / 430 ms
    // (The release is a little longer than it reads, by about the attack: the
    // turn-down is held, lets go at the release speed, and is then smoothed at
    // the attack speed.)
    for (double rate : {48000.0, 96000.0})
        for (float speed : {0.f, 0.4f, 1.f}) {
            std::unique_ptr<Effect> c = makeEffect(kind, static_cast<float>(rate), 120.f);
            c->setParam(0, compThreshold(-24.0));
            c->setParam(1, kCompRatio[3]);
            c->setParam(2, speed);
            const std::size_t each = static_cast<std::size_t>(2.0 * rate);
            const std::vector<double> gain = gainOf(*c, 4000.0, {-40.0, -4.0, -40.0}, each, nullptr, rate);
            const double rest = shouldMakeUp(-24.0, 4.0), down = rest - 15.0;
            // (Two seconds on, the slowest release still has a tenth of a dB to go.)
            CHECK(std::fabs(gain[each - 1] - rest) < 0.01 && std::fabs(gain[2 * each - 1] - down) < 0.05 && std::fabs(gain[3 * each - 1] - rest) < (speed == 1.f ? 0.15 : 0.01));
            const double attack = msToReach(gain, each, rest, gain[2 * each - 1], 0.632, rate), release = msToReach(gain, 2 * each, gain[2 * each - 1], rest, 0.632, rate);
            int readAttack = 0, readRelease = 0;
            CHECK(std::sscanf(reads(kind, 2, speed).c_str(), "%d/%d MS", &readAttack, &readRelease) == 2);
            SAY("comp     SPEED %3.0f%% at %.0f Hz: reads %d/%d MS, measured %.2f / %.1f ms\n", speed * 100.0, rate, readAttack, readRelease, attack, release);
            CHECK(std::fabs(attack - readAttack) < 0.2 * readAttack && std::fabs(release - readRelease) < 0.2 * readRelease);
            // And the exact ends of SPEED: 1 ms and 50 ms, 30 ms and 400 ms.
            if (speed == 0.f) CHECK(std::fabs(attack - 1.0) < 0.15 && std::fabs(release - 51.0) < 2.5);
            if (speed == 1.f) CHECK(std::fabs(attack - 30.0) < 1.0 && std::fabs(release - 430.0) < 15.0);
        }
    // IT DOES NOT PUMP ON A STEADY TONE. A sine at -6 dB, turned down 13.5 dB
    // (-24 DB, 4:1): once settled, how much the gain still moves within the
    // tone's own cycle, and the harmonics that movement adds. Today, with the 12 ms hold (2026-12-02; before it in
    // brackets):
    //                         gain moves by          3rd harmonic
    //   1 kHz, SPEED 40%        0.000 dB (0.000)      -185 dB (-103)
    //   100 Hz, SPEED 40%       0.000 dB (0.040)      -169 dB  (-65)
    //   100 Hz, SPEED 0% (1/50) 0.000 dB (0.251)      -168 dB  (-48: as fast as it went, it followed the wave)
    //   50 Hz, SPEED 100%       0.010 dB (0.005)       -88 dB  (-78)
    // A tone's tops come closer than the hold, so it is never let go between them: the gain stands still.
    {
        struct Row { int hz; float speed; double moves, third; };
        const Row rows[4] = {{1000, 0.4f, 0.001, -150.0}, {100, 0.4f, 0.001, -150.0}, {100, 0.f, 0.001, -150.0}, {50, 1.f, 0.02, -80.0}};
        for (const Row& row : rows) {
            std::unique_ptr<Effect> c = fresh(kind, compThreshold(-24.0), kCompRatio[3], row.speed, 1.f);
            const std::vector<double> gain = gainOf(*c, row.hz, {-6.0}, 144000);
            double low = 1e9, high = -1e9;
            for (std::size_t i = 96000; i < gain.size(); ++i) low = gain[i] < low ? gain[i] : low, high = gain[i] > high ? gain[i] : high;
            const Harmonics h = harmonicsOf(*c, row.hz, ampOf(-6.0));
            SAY("comp     steady %4d Hz, SPEED %3.0f%%: the gain moves by %.3f dB, 3rd harmonic %.1f dB under the sine going in\n", row.hz, row.speed * 100.0, high - low, h.part[3]);
            CHECK(high - low < row.moves && h.part[3] < row.third);
        }
        // ...AND THE HOLD ON A SUB (effect-quality.md option A): 40 Hz at SPEED 0%, the same 13 dB down. Its tops are
        // 12.5 ms apart, the hold 12: harmonics 2 to 9 were 34 dB under the note without it.
        std::unique_ptr<Effect> c = fresh(kind, compThreshold(-24.0), kCompRatio[3], 0.f, 1.f);
        const double sub = underTheNote(*c, 40, ampOf(-6.0));
        SAY("comp     40 Hz at SPEED 0%%: harmonics 2 to 9 %.1f dB under the note\n", sub);
        CHECK(sub < -60.0);
    }
    // IT IGNORES WHAT IS UNDER 60 HZ when it reads the level: the same sine at
    // -6 dB is turned down 13.5 dB at 1 kHz and far less down low. Today:
    //   1 kHz 13.5 dB    120 Hz 13.3    60 Hz 11.2    40 Hz 7.6    30 Hz 4.2
    {
        std::unique_ptr<Effect> c = fresh(kind, compThreshold(-24.0), kCompRatio[3], 1.f, 1.f);
        const double rest = shouldMakeUp(-24.0, 4.0);
        double down[5];
        const int at[5] = {1000, 120, 60, 40, 30};
        for (int i = 0; i < 5; ++i) {
            down[i] = rest - levelAt(*c, at[i], ampOf(-6.0));
            SAY("comp     a sine at -6 dB, %4d Hz: turned down %.1f dB\n", at[i], down[i]);
        }
        // A two-pole high-pass at 60 Hz in front of the level reading: 3 dB down at 60, 7.8 at 40, 12.3 at 30.
        CHECK(std::fabs(down[0] - 13.5) < 0.2 && std::fabs(down[1] - 13.3) < 0.3 && std::fabs(down[2] - 0.75 * (18.0 - 3.0)) < 0.2);
        CHECK(std::fabs(down[3] - 0.75 * (18.0 - 7.8)) < 0.2 && std::fabs(down[4] - 0.75 * (18.0 - 12.3)) < 0.2);
        // 60 Hz is 60 Hz at any sample rate: the same 30 Hz sine at 96 kHz is turned down the same 4.2 dB.
        std::unique_ptr<Effect> fast = makeEffect(kind, 96000.f, 120.f);
        fast->setParam(0, compThreshold(-24.0));
        fast->setParam(2, 1.f);
        Stereo io(4 * 96000);
        io.l = io.r = sineOf(30.0, ampOf(-6.0), io.frames(), 96000.0);
        through(*fast, io);
        const double at96 = rest - dB(partAt(io.l.data() + 2 * 96000, 2 * 96000, 30.0, 96000.0) / ampOf(-6.0));
        SAY("comp     at 96 kHz, 30 Hz: turned down %.1f dB\n", at96);
        CHECK(std::fabs(at96 - down[4]) < 0.1);
    }
    // LEFT AND RIGHT ARE TURNED DOWN TOGETHER, by the louder of the two, so
    // the picture does not lean: a loud sine on the left and a quiet one on
    // the right come out with the same gain. And the other way about.
    for (int loudSide = 0; loudSide < 2; ++loudSide) {
        std::unique_ptr<Effect> c = fresh(kind, compThreshold(-24.0), kCompRatio[3], 0.4f, 1.f);
        Stereo io(96000);
        (loudSide ? io.r : io.l) = sineOf(1000.0, ampOf(-6.0), 96000);
        (loudSide ? io.l : io.r) = sineOf(1000.0, ampOf(-40.0), 96000);
        through(*c, io);
        const double loud = dB(partAt((loudSide ? io.r : io.l).data() + 48000, 48000, 1000.0) / ampOf(-6.0)), quiet = dB(partAt((loudSide ? io.l : io.r).data() + 48000, 48000, 1000.0) / ampOf(-40.0));
        CHECK(std::fabs(loud - quiet) < 0.01 && std::fabs(loud - (shouldMakeUp(-24.0, 4.0) - 13.5)) < 0.2);
    }
    // MIX is the squashed sound beside the plain one: at 50%, half of each.
    {
        std::unique_ptr<Effect> full = fresh(kind, compThreshold(-24.0), kCompRatio[3], 0.4f, 1.f), half = fresh(kind, compThreshold(-24.0), kCompRatio[3], 0.4f, 0.5f);
        const double squashed = ampOf(levelAt(*full, 1000, ampOf(-6.0))), both = ampOf(levelAt(*half, 1000, ampOf(-6.0)));
        CHECK(std::fabs(both - 0.5 * (1.0 + squashed)) < 0.002);
    }
    // THE METER: how many dB it is turning down, as of the last block.
    {
        std::unique_ptr<Effect> c = fresh(kind, compThreshold(-24.0), kCompRatio[3], 0.4f, 1.f);
        CHECK(c->meter() == 0.f);
        Stereo io(96000);
        io.l = io.r = sineOf(1000.0, ampOf(-6.0), 96000);
        through(*c, io, 0, 48000);
        SAY("comp     the meter on a 1 kHz sine at -6 dB, -24 DB 4:1: %.2f dB\n", static_cast<double>(c->meter()));
        CHECK(std::fabs(c->meter() - 13.5f) < 0.2f);
        // It is the most in the last call, however long the call.
        std::unique_ptr<Effect> d = fresh(kind, compThreshold(-24.0), kCompRatio[3], 0.4f, 1.f);
        Stereo burst(4800);
        for (std::size_t i = 0; i < 2400; ++i) burst.l[i] = burst.r[i] = io.l[i];
        d->process(burst.l.data(), burst.r.data(), 4800);
        CHECK(d->meter() > 12.f);
        // MIX does not change what it reads; a sound under the threshold reads 0; so does silence, exactly, soon after.
        std::unique_ptr<Effect> dry = fresh(kind, compThreshold(-24.0), kCompRatio[3], 0.4f, 0.f);
        Stereo again(48000);
        again.l = again.r = sineOf(1000.0, ampOf(-6.0), 48000);
        const std::vector<float> plain = again.l;
        through(*dry, again);
        CHECK(std::fabs(dry->meter() - c->meter()) < 1e-4f && again.l == plain);
        Stereo quiet(48000 * 3);
        quiet.l = quiet.r = sineOf(1000.0, ampOf(-30.0), quiet.frames());
        through(*c, quiet, 0, 4800);
        CHECK(c->meter() > 5.f && c->meter() < 13.f); // letting go
        through(*c, quiet, 4800, quiet.frames());
        CHECK(c->meter() == 0.f);
        through(*c, again, 0, 4800); // (what came out of `dry` is the plain sine)
        CHECK(c->meter() > 10.f);
        c->reset();
        CHECK(c->meter() == 0.f);
        // An effect with nothing to show reads 0.
        for (EffectKind other : {EffectKind::Filter, EffectKind::Drive, EffectKind::Delay, EffectKind::Reverb, EffectKind::Crush, EffectKind::Chorus}) {
            std::unique_ptr<Effect> e = makeEffect(other, 48000.f, 120.f);
            through(*e, io, 0, 4800);
            CHECK(e->meter() == 0.f);
        }
    }
    // THE METER, AS THE SCREEN ASKS FOR IT: Engine::effectMeter(track, slot).
    // The engine's test sine is at -6 dB in the track's slots (0.5), and at
    // -9.8 dB on the master (after the track's level of 0.65). It is at 100 Hz,
    // where the level reading has already lost half a dB to its 60 Hz cut. At
    // COMP's usual settings (-18 DB, 4:1) that is 8.5 dB down on the track
    // (0.75 of 11.5); on the master 5.7.
    {
        std::unique_ptr<Engine> engine = sineEngine();
        for (int slot = -1; slot <= kTrackSlots; ++slot) CHECK(engine->effectMeter(0, slot) == 0.f && engine->effectMeter(kMasterTrack, slot) == 0.f);
        CHECK(engine->setEffect(0, 1, kind));
        leftOf(*engine, 48000);
        SAY("comp     Engine::effectMeter on a track: %.2f dB\n", static_cast<double>(engine->effectMeter(0, 1)));
        CHECK(std::fabs(engine->effectMeter(0, 1) - 8.53f) < 0.15f);
        CHECK(engine->effectMeter(0, 0) == 0.f && engine->effectMeter(1, 1) == 0.f && engine->effectMeter(kMasterTrack, 0) == 0.f && engine->effectMeter(kMasterTrack, 1) == 0.f);
        CHECK(engine->effectMeter(-2, 1) == 0.f && engine->effectMeter(kNumTracks, 1) == 0.f && engine->effectMeter(0, kTrackSlots) == 0.f && engine->effectMeter(0, -1) == 0.f);
        // What comes out agrees with it: the sine, down by the meter, up by the make-up (6.75 dB).
        const std::vector<float> out = leftOf(*engine, 48000);
        CHECK(std::fabs(dB(partAt(out.data(), 48000, 100.0) / kEngineSine) - (6.75 - engine->effectMeter(0, 1))) < 0.3);
        // Its THRESHOLD turned up out of the way: it lets go, and the meter falls to 0.
        engine->send(make(Command::SetEffectParam, 0, 1, 0, 1.f));
        leftOf(*engine, 3 * 48000);
        CHECK(engine->effectMeter(0, 1) == 0.f);
        engine->send(make(Command::SetEffectParam, 0, 1, 0, 0.625f));
        leftOf(*engine, 24000);
        CHECK(engine->effectMeter(0, 1) > 8.f);
        // Taken out of the slot, the slot reads 0 from the next chunk.
        CHECK(engine->setEffect(0, 1, EffectKind::None));
        leftOf(*engine, 64);
        CHECK(engine->effectMeter(0, 1) == 0.f);
        // A track that is deleted is not rendered any more: its effects show nothing, though they are still in their slots.
        CHECK(engine->addSynthTrack(1, SynthKind::Sampler));
        engine->setTrackEffect(1, 0, std::unique_ptr<Effect>(new SineSource));
        CHECK(engine->setEffect(1, 1, kind));
        leftOf(*engine, 24000);
        CHECK(engine->effectMeter(1, 1) > 8.f);
        CHECK(engine->removeTrack(1));
        leftOf(*engine, 512); // (sounding: it fades for 5 ms before it goes)
        CHECK(engine->effectMeter(1, 1) == 0.f);
        // On the master, in either slot.
        CHECK(engine->setEffect(kMasterTrack, 1, kind));
        leftOf(*engine, 48000);
        SAY("comp     Engine::effectMeter on the master: %.2f dB\n", static_cast<double>(engine->effectMeter(kMasterTrack, 1)));
        CHECK(std::fabs(engine->effectMeter(kMasterTrack, 1) - 5.72f) < 0.15f && engine->effectMeter(kMasterTrack, 0) == 0.f && engine->effectMeter(0, 1) == 0.f);
        engine->collectGarbage();
        // With helpers sharing the tracks out, the same reading.
        std::unique_ptr<Engine> shared = sineEngine();
        shared->useWorkers(3);
        for (int t = 1; t < 4; ++t) {
            CHECK(shared->addSynthTrack(t, SynthKind::Sampler));
            shared->setTrackEffect(t, 0, std::unique_ptr<Effect>(new SineSource));
            CHECK(shared->setEffect(t, 1, kind));
        }
        CHECK(shared->setEffect(0, 1, kind));
        leftOf(*shared, 48000);
        for (int t = 0; t < 4; ++t) CHECK(std::fabs(shared->effectMeter(t, 1) - 8.53f) < 0.15f);
        shared->useWorkers(0);
        shared->collectGarbage();
    }
    // A setting thrown from one end to the other in one go is not a click:
    // the turn-down moves at its own speed, and the make-up glides.
    for (int p = 0; p < 4; ++p) {
        std::unique_ptr<Effect> c = fresh(kind, p == 0 ? 1.f : compThreshold(-24.0), kCompRatio[p == 1 ? 5 : 0], 0.4f, p == 3 ? 0.f : 1.f);
        Stereo io(48000);
        io.l = io.r = sineOf(100.0, 0.5, 48000);
        through(*c, io, 0, 24000);
        c->setParam(p, p == 1 ? 0.f : (p == 0 ? 0.f : 1.f));
        through(*c, io, 24000, 48000);
        const double jump = largestJump(io.l, 23999, 48000) / sineStep(100.0, 0.5);
        SAY("comp     %s thrown across at once: %.2f\n", info.paramNames[p], jump);
        CHECK(jump < 2.6);
    }
    // Turned down to 0 while it sounds, MIX gets there, exactly.
    {
        std::unique_ptr<Effect> c = fresh(kind, compThreshold(-24.0), kCompRatio[3], 0.4f, 1.f);
        Stereo in(96000);
        in.l = in.r = sineOf(1000.0, 0.5, 96000);
        Stereo out = in;
        through(*c, out, 0, 24000);
        c->setParam(3, 0.f);
        through(*c, out, 24000, 96000);
        bool same = true;
        for (std::size_t i = 48000; i < 96000; ++i) same = same && out.l[i] == in.l[i] && out.r[i] == in.r[i];
        CHECK(same && out.l[24100] != in.l[24100]);
    }
    // However the sound is cut into blocks, the same to the last bit; and a reset is a fresh start.
    {
        Stereo whole = pinInput(48000.f), cut = whole, big = whole, twice = whole;
        through(*fresh(kind, compThreshold(-30.0), kCompRatio[4], 0.2f, 0.9f), whole);
        std::unique_ptr<Effect> c = fresh(kind, compThreshold(-30.0), kCompRatio[4], 0.2f, 0.9f), d = fresh(kind, compThreshold(-30.0), kCompRatio[4], 0.2f, 0.9f);
        for (std::size_t at = 0, n = 1; at < cut.frames(); at += n, n = n % 61 + 1) {
            if (at + n > cut.frames()) n = cut.frames() - at;
            c->process(cut.l.data() + at, cut.r.data() + at, static_cast<int>(n));
        }
        d->process(big.l.data(), big.r.data(), static_cast<int>(big.frames()));
        CHECK(cut.l == whole.l && cut.r == whole.r && big.l == whole.l && big.r == whole.r);
        Stereo part = twice;
        through(*d, part, 0, 12000); // (d has had the whole sound, and now some more)
        d->reset();
        through(*d, twice);
        CHECK(twice.l == whole.l && twice.r == whole.r);
    }
}

// ---- SATURATE, and the 2x stage -------------------------------------------------------------

// The 2x stage by itself (engine/src/fx/halfband.hpp).
static void testHalfband() {
    // Up and back down with nothing done between, a sine comes through
    // whole, right to the top: 0.000 dB at every one of these. (Near the top
    // each way loses a little, and the two losses make each other good.)
    for (int hz : {100, 1000, 10000, 19000, 21000, 22000, 23000}) {
        fx::Halfband up, down;
        const std::vector<float> in = sineOf(hz, 0.5, 96000);
        std::vector<float> twice(2 * 64), out(96000);
        for (std::size_t at = 0; at < 96000; at += 64) {
            up.up(in.data() + at, twice.data(), 64);
            down.down(twice.data(), out.data() + at, 64);
        }
        const double level = dB(partAt(out.data() + 48000, 48000, hz) / 0.5);
        SAY("halfband up and down, %5d Hz: %.3f dB\n", hz, level);
        CHECK(std::fabs(level) < 0.01);
    }
    // Going up, the copy of the sound an octave above (its "image") is taken
    // out: a sine at 1, 10 and 19 kHz leaves under a thousandth (70 dB down) at 47, 38 and 29 kHz.
    for (int hz : {1000, 10000, 19000}) {
        fx::Halfband up;
        const std::vector<float> in = sineOf(hz, 0.5, 48000);
        std::vector<float> twice(96000);
        up.up(in.data(), twice.data(), 48000);
        const double kept = dB(partAt(twice.data() + 48000, 48000, hz, 96000.0) / 0.5), image = dB(partAt(twice.data() + 48000, 48000, 48000 - hz, 96000.0) / 0.5);
        SAY("halfband up, %5d Hz: the sine %.3f dB, its image at %d Hz %.1f dB\n", hz, kept, 48000 - hz, image);
        CHECK(std::fabs(kept) < 0.01 && image < -69.0);
    }
    // Coming down, what is above half the 48 kHz rate would fold back; it is
    // taken out first. A sine at the 2x rate, and what is left of it folded:
    //   29 kHz -97 dB (at 19 kHz)   36 kHz -71   47 kHz -79   26 kHz -21 (at 22 kHz: part way shut)   25 kHz -10
    for (int hz : {29000, 36000, 47000, 26000, 25000}) {
        fx::Halfband down;
        std::vector<float> twice(96000), out(48000);
        for (std::size_t i = 0; i < 96000; ++i) twice[i] = static_cast<float>(0.5 * std::sin(2.0 * kPi * hz * static_cast<double>(i) / 96000.0));
        down.down(twice.data(), out.data(), 48000);
        const double folded = dB(partAt(out.data() + 24000, 24000, 48000 - hz) / 0.5);
        SAY("halfband down, %5d Hz at the 2x rate: %.1f dB left, at %d Hz\n", hz, folded, 48000 - hz);
        if (hz >= 28800) CHECK(folded < -69.0);
        else CHECK(folded < -5.0 && folded > -25.0); // between "passed" and "stopped": this is where it is, written down
    }
    // late() is up and then down with nothing between, without going up: the
    // same samples, to a few parts in ten million. (That is what lets the
    // plain sound be mixed with what was bent at the 2x rate.)
    {
        fx::Halfband up, down, line;
        Noise noise(11u);
        std::vector<float> in(4800), twice(9600), out(4800), late(4800);
        for (float& v : in) v = noise.next();
        up.up(in.data(), twice.data(), 4800);
        down.down(twice.data(), out.data(), 4800);
        line.late(in.data(), late.data(), 4800);
        float apart = 0.f;
        for (std::size_t i = 0; i < 4800; ++i) apart = std::fmax(apart, std::fabs(out[i] - late[i]));
        SAY("halfband late() against up and down, noise at %.2f: at most %.2g apart\n", static_cast<double>(peakOf(in)), static_cast<double>(apart));
        CHECK(apart < 2e-6f && peakOf(out) > 0.5f);
    }
    // How late: a sine up and back against the one that went in, in samples.
    //   Today: 100 Hz 1.79, 1 kHz 1.80, 5 kHz 1.83, 10 kHz 1.95, 12 kHz 2.03 (half a wave: mixed with the plain sound, gone), 16 kHz 2.26
    {
        double at12k = 0.0;
        for (int hz : {100, 1000, 5000, 10000, 12000, 16000}) {
            fx::Halfband line;
            const std::vector<float> in = sineOf(hz, 0.5, 96000);
            std::vector<float> out(96000);
            line.late(in.data(), out.data(), 96000);
            double s = 0.0, c = 0.0, s0 = 0.0, c0 = 0.0;
            for (std::size_t i = 48000; i < 96000; ++i) {
                const double w = 2.0 * kPi * hz * static_cast<double>(i) / 48000.0;
                s += out[i] * std::sin(w), c += out[i] * std::cos(w), s0 += in[i] * std::sin(w), c0 += in[i] * std::cos(w);
            }
            double turn = (std::atan2(c0, s0) - std::atan2(c, s)) / (2.0 * kPi);
            turn -= std::floor(turn);
            const double samples = turn * 48000.0 / hz;
            SAY("halfband late, %5d Hz: %.2f samples (%.2f of a wave)\n", hz, samples, turn);
            if (hz == 12000) at12k = turn;
            if (hz <= 1000) CHECK(std::fabs(samples - 1.8) < 0.05);
        }
        CHECK(std::fabs(at12k - 0.5) < 0.02);
    }
    // It is hardly late: a click up and back comes out whole (its samples add
    // to 1) and centred 1.8 samples on. And reset() empties it.
    {
        fx::Halfband up, down;
        std::vector<float> in(256, 0.f), twice(512), out(256);
        in[0] = 1.f;
        up.up(in.data(), twice.data(), 256);
        down.down(twice.data(), out.data(), 256);
        double sum = 0.0, moment = 0.0;
        for (std::size_t i = 0; i < 256; ++i) sum += out[i], moment += static_cast<double>(i) * out[i];
        SAY("halfband a click up and down: adds to %.5f, centred %.2f samples late\n", sum, moment / sum);
        CHECK(std::fabs(sum - 1.0) < 1e-4 && std::fabs(moment / sum - 1.8) < 0.1);
        up.reset();
        down.reset();
        std::vector<float> none(256, 0.f);
        up.up(none.data(), twice.data(), 256);
        down.down(twice.data(), out.data(), 256);
        CHECK(peakOf(out) == 0.f && peakOf(twice) == 0.f);
    }
}

static const float kSatType[4] = {0.1f, 0.3f, 0.6f, 0.9f}; // TAPE, TUBE, FOLD, HARD
static const char* const kSatName[4] = {"TAPE", "TUBE", "FOLD", "HARD"};
static const float kDrive20dB = 20.f / 24.f; // DRIVE is 24 dB at full: 20 dB is 83%

// SATURATE as it ships. (`twice` is always true: until 2026-12-01 false was SATURATE with its 2x stage left
// out, to measure what the stage bought; the average since needs the stage, drive-quality.md has the before.)
static std::unique_ptr<Effect> saturate(bool twice, float drive, int type, float tone = 1.f, float mix = 1.f, float rate = 48000.f) {
    (void)twice;
    std::unique_ptr<Effect> e = makeEffect(EffectKind::Saturate, rate, 120.f);
    e->setParam(0, drive);
    e->setParam(1, kSatType[type]);
    e->setParam(2, tone);
    e->setParam(3, mix);
    return e;
}
// How steep the steepest step is when a 100 Hz sine at half scale goes through, settled, in the sine's own steps.
static double steepness(Effect& effect) {
    Stereo io(48000);
    io.l = io.r = sineOf(100.0, 0.5, 48000);
    through(effect, io);
    return largestJump(io.l, 24000, 48000) / sineStep(100.0, 0.5);
}

// The sharpest corner in a run of samples: how far one sample stands off the line between its neighbours.
static double largestBend(const std::vector<float>& v, std::size_t from, std::size_t to) {
    double bend = 0.0;
    for (std::size_t i = from + 1; i + 1 < to; ++i) bend = std::fmax(bend, std::fabs(static_cast<double>(v[i + 1]) - 2.0 * v[i] + v[i - 1]));
    return bend;
}

static void testSaturate() {
    const EffectKind kind = EffectKind::Saturate;
    // Its row: what a song stores.
    const EffectInfo& info = effectInfo(kind);
    CHECK(std::string(info.name) == "SATURATE" && std::string(info.word) == "saturate" && info.params == 4 && info.family == EffectFamily::Drive);
    CHECK(std::string(info.paramNames[0]) == "DRIVE" && std::string(info.paramNames[1]) == "TYPE" && std::string(info.paramNames[2]) == "TONE" && std::string(info.paramNames[3]) == "MIX");
    CHECK(info.defaults[0] == 0.4f && info.defaults[1] == 0.f && info.defaults[2] == 0.8f && info.defaults[3] == 1.f);
    CHECK(effectChoices(kind, 1) == 4 && effectChoices(kind, 0) == 0 && effectChoices(kind, 2) == 0 && effectChoices(kind, 3) == 0);
    for (int t = 0; t < 4; ++t) CHECK(reads(kind, 1, kSatType[t]) == kSatName[t]);
    CHECK(reads(kind, 1, 0.f) == "TAPE" && reads(kind, 1, 0.25f) == "TUBE" && reads(kind, 1, 0.5f) == "FOLD" && reads(kind, 1, 0.75f) == "HARD" && reads(kind, 1, 1.f) == "HARD");
    CHECK(reads(kind, 0, 0.4f) == "40%" && reads(kind, 2, 0.8f) == "80%" && reads(kind, 3, 1.f) == "100%");

    // THE FOUR CURVES, by themselves: what comes out for what goes in.
    //   in      0     0.25    0.5     0.75    1       1.5     2       3       5
    //   TAPE    0     0.245   0.464   0.638   0.764   0.903   0.966   0.997   1        (tanh within 0.34%, flat from 3.24: since 2026-12-01;
    //                                                                                     the rational before it, 0.778 at 1 and flat from 3)
    //   TUBE    0     0.174   0.300   0.383   0.438   0.502   0.522   0.536   0.536    (and -0.464 for -0.5, -1.228 for -1.5, -1.464 for -5)
    //   FOLD    0     0.383   0.707   0.924   1       0.707   0      -1       1        (a sine: back to 0 at 2, 4, 6...)
    //   HARD    0     0.25    0.5     0.75    0.938   1       1       1       1
    {
        const auto at = [](int type, double x) { return static_cast<double>(fx::saturateCurve(type, static_cast<float>(x))); };
        const double in[9] = {0, 0.25, 0.5, 0.75, 1, 1.5, 2, 3, 5};
        static const double want[4][9] = {
            {0, 0.24527, 0.46407, 0.63849, 0.76386, 0.90251, 0.96572, 0.99675, 1},
            {0, 0.17442, 0.29979, 0.38343, 0.43843, 0.50165, 0.52154, 0.53593, 0.53593},
            {0, 0.38268, 0.70711, 0.92388, 1, 0.70711, 0, -1, 1},
            {0, 0.25, 0.5, 0.75, 0.9375, 1, 1, 1, 1},
        };
        for (int type = 0; type < 4; ++type) {
            if (gMeasure) {
                std::printf("saturate %s curve:", kSatName[type]);
                for (double x : in) std::printf(" %.5f", at(type, x));
                std::printf("\n");
            }
            for (int i = 0; i < 9; ++i) CHECK(std::fabs(at(type, in[i]) - want[type][i]) < 2e-5);
        }
        CHECK(std::fabs(at(1, -0.5) + 0.46407) < 2e-5 && std::fabs(at(1, -1.5) + 1.22793) < 2e-5 && std::fabs(at(1, -5.0) + 1.46407) < 2e-5);
        // TAPE is tanh, nearly: within 0.0034 of it everywhere (0.025 until 2026-12-01).
        // Every curve is one unbroken line with no corner in it: walked in
        // steps of a thousandth from -6 to 6, it never jumps, and its slope
        // never jumps either. TAPE, FOLD and HARD are the same both ways
        // round (odd harmonics only); TUBE is not. Through zero the slope is
        // 1 (FOLD: pi / 2; TUBE: 0.80, being off centre). Nothing is over 1
        // but TUBE's far side (-1.47).
        for (int type = 0; type < 4; ++type) {
            double jump = 0.0, bend = 0.0, top = 0.0, lopsided = 0.0, fromTanh = 0.0;
            for (int i = -6000; i < 6000; ++i) {
                const double x = 0.001 * i, a = at(type, x - 0.001), b = at(type, x), c = at(type, x + 0.001);
                jump = std::fmax(jump, std::fabs(c - b));
                bend = std::fmax(bend, std::fabs(c - 2.0 * b + a));
                top = std::fmax(top, std::fabs(b));
                lopsided = std::fmax(lopsided, std::fabs(b + at(type, -x)));
                fromTanh = std::fmax(fromTanh, std::fabs(b - std::tanh(x)));
            }
            const double slope = (at(type, 0.001) - at(type, -0.001)) / 0.002;
            SAY("saturate %s curve: largest step %.5f, largest bend %.7f, top %.3f, lopsided by %.3f, slope through zero %.3f, from tanh %.3f\n", kSatName[type], jump, bend, top, lopsided, slope, fromTanh);
            // A step of 0.001 in cannot move it more than its steepest slope allows; a corner would show as a bend a thousand times the rest.
            CHECK(jump < 0.0017 && bend < 1e-5);
            CHECK(type == 1 ? (std::fabs(top - 1.46407) < 1e-4 && lopsided > 0.9) : (std::fabs(top - 1.0) < 1e-5 && lopsided < 1e-6));
            CHECK(std::fabs(slope - (type == 2 ? kPi / 2.0 : type == 1 ? 0.794 : 1.0)) < 2e-3);
            if (type == 0) CHECK(fromTanh < 0.0035);
            // Its area (what it is averaged by, at twice the rate) is its area: the slope of the area is the curve,
            // and the area is 0 at 0.
            double worstSlope = 0.0;
            for (int i = -6000; i < 6000; ++i) {
                const double x = 0.001 * i + 0.0003, h = 1e-5;
                worstSlope = std::fmax(worstSlope, std::fabs((fx::saturateCurveArea(type, x + h) - fx::saturateCurveArea(type, x - h)) / (2.0 * h) - at(type, x)));
            }
            SAY("saturate %s area: its slope at most %.1e from the curve\n", kSatName[type], worstSlope);
            CHECK(worstSlope < (type == 2 ? 5e-5 : 2e-5) && fx::saturateCurveArea(type, 0.0) == 0.0); // (FOLD's sine and its cosine are each a polynomial: 2.5e-5)
            // TAPE, TUBE and HARD only ever flatten: more in is never less out. FOLD folds.
            bool rising = true;
            for (int i = -6000; i < 6000; ++i) rising = rising && at(type, 0.001 * (i + 1)) >= at(type, 0.001 * i) - 1e-6;
            CHECK(rising == (type != 2));
        }
    }
    // ITS HARMONICS, AND ITS FOLD-BACK, the way DRIVE was measured above: a
    // 4186 Hz sine at half scale, TONE fully up, MIX full; dB against the
    // sine going in. "Fold-back" is the loudest note that was never played;
    // "under 19 kHz" the loudest of those low enough to matter (above it the
    // 2x stage is only part way shut); "rest" is all of it added up.
    //
    // As it ships: since 2026-12-01 each point at twice the rate is the curve's AVERAGE since the point before
    // (bend.hpp's Shaper). Today, and in brackets the fold-back under 19 kHz bent plainly at twice the rate
    // (before 2026-12-01; drive-quality.md has the rest):
    //   TYPE  DRIVE   sine    2nd     3rd     5th    fold-back         under 19 kHz    rest
    //   TAPE   25%    -0.2    none   -24.6   -48.7   -136 at 18698     -136 (-125)    -125
    //   TAPE   50%    -0.3    none   -16.7   -30.1   -104 at 18698     -104  (-98)    -104
    //   TAPE   83%    -0.6    none   -12.1   -19.7    -69 at 16466      -69  (-59)     -66     (83% is 20 dB of drive)
    //   TAPE  100%    -0.8    none   -11.6   -17.9    -57 at 16466      -57  (-43)     -54
    //   TUBE   25%    -0.3   -16.0   -29.7   -61.1    -73 at 22884     -147 (-135)     -73
    //   TUBE   50%    -0.4   -15.7   -19.0   -38.2    -49 at 22884     -110 (-103)     -49
    //   TUBE   83%    -0.6   -21.2   -12.5   -20.8    -40 at 22884      -77  (-63)     -40
    //   TUBE  100%    -0.7   -25.2   -11.7   -18.3    -41 at 22884      -61  (-45)     -40
    //   FOLD   25%    -0.2    none   -17.0   -45.7   -135 at 16466     -135 (-133)    -123
    //   FOLD   50%    -1.4    none    -6.7   -26.7   -114 at 18698     -114 (-106)    -113
    //   FOLD   83%   -15.6    none    -1.6   -12.6    -92 at 18698      -92  (-84)     -92
    //   FOLD  100%    -6.0    none    -3.4    -9.8    -86 at 18698      -86  (-78)     -86
    //   HARD   25%    -0.2    none   -34.7   -41.5    -93 at 16466      -93  (-77)     -91
    //   HARD   50%    -0.3    none   -14.4   -30.1    -82 at 23162      -85  (-69)     -80
    //   HARD   83%    -0.7    none   -11.6   -18.0    -58 at 16466      -58  (-43)     -56
    //   HARD  100%    -0.8    none   -11.4   -17.2    -54 at 16466      -54  (-39)     -51
    //
    // Against the old DRIVE (above), at its 81%: its loudest fold-back was 20 dB under the sine going in and 9
    // under its third harmonic, and all of it together 16 under the sine. SATURATE on TAPE at 20 dB of drive: 69,
    // 57 and 66. TUBE's sixth harmonic (25116 Hz) folds to 22884 Hz, where the stage is part way shut: 40 dB
    // down, and too high to hear; under 19 kHz TUBE is 77 down. (Until 2026-12-01 a test here also measured
    // SATURATE with its 2x stage left out: the stage bought 11 to 54 dB. The average needs the stage.)
    struct Row { int type; float drive; double sine, second, third, fifth, alias, aliasLow, rest; };
    static const Row rows[16] = {
        {0, 0.25f, -0.2, -600, -24.6, -48.7, -135.7, -135.7, -124.8}, {0, 0.5f, -0.3, -600, -16.7, -30.1, -104.2, -104.2, -103.9}, {0, kDrive20dB, -0.6, -600, -12.1, -19.7, -68.8, -68.8, -66.1}, {0, 1.f, -0.8, -600, -11.6, -17.9, -56.6, -56.6, -54.0},
        {1, 0.25f, -0.3, -16.0, -29.7, -61.1, -72.5, -147.4, -72.5},  {1, 0.5f, -0.4, -15.7, -19.0, -38.2, -48.9, -109.6, -48.9}, {1, kDrive20dB, -0.6, -21.2, -12.5, -20.8, -39.5, -76.5, -39.5}, {1, 1.f, -0.7, -25.2, -11.7, -18.3, -40.5, -61.4, -40.2},
        {2, 0.25f, -0.2, -600, -17.0, -45.7, -134.8, -134.8, -123.1}, {2, 0.5f, -1.4, -600, -6.7, -26.7, -113.6, -113.6, -112.5}, {2, kDrive20dB, -15.6, -600, -1.6, -12.6, -91.9, -91.9, -91.9}, {2, 1.f, -6.0, -600, -3.4, -9.8, -86.0, -86.0, -85.9},
        {3, 0.25f, -0.2, -600, -34.7, -41.5, -92.9, -92.9, -91.4},    {3, 0.5f, -0.3, -600, -14.4, -30.1, -82.2, -85.2, -79.5},   {3, kDrive20dB, -0.7, -600, -11.6, -18.0, -58.2, -58.2, -55.9},  {3, 1.f, -0.8, -600, -11.4, -17.2, -53.6, -53.6, -50.8},
    };
    for (const Row& row : rows) {
        const Harmonics h = harmonicsOf(*saturate(true, row.drive, row.type), 4186, 0.5);
        SAY("saturate %s %3.0f%%  sine %6.1f  2nd %6.1f  3rd %6.1f  5th %6.1f  fold-back %6.1f at %5.0f  under 19 kHz %6.1f  rest %6.1f  level %5.2f\n", kSatName[row.type], row.drive * 100.0, h.part[1],
            h.part[2], h.part[3], h.part[5], h.alias, h.aliasHz, h.aliasLow, h.rest, h.level);
        CHECK(std::fabs(h.part[1] - row.sine) < 0.3 && std::fabs(h.part[3] - row.third) < 0.5 && std::fabs(h.part[5] - row.fifth) < 0.5);
        // Even harmonics: TUBE has them (it is lopsided), the others none at all.
        if (row.type == 1) CHECK(std::fabs(h.part[2] - row.second) < 0.5 && h.part[4] > -40.0);
        else CHECK(h.part[2] < -100.0 && h.part[4] < -100.0);
        // Fold-back: no worse than written down (2 dB of room), and far down is far down.
        CHECK(h.alias < row.alias + 2.0 && h.aliasLow < row.aliasLow + 2.0 && h.rest < row.rest + 2.0);
        if (row.alias > -90.0) CHECK(std::fabs(h.alias - row.alias) < 2.0 && std::fabs(h.rest - row.rest) < 2.0);
    }
    // The plan's line: at 20 dB of drive, everything that is not a harmonic
    // at least 50 dB under the sine. TAPE and FOLD do it anywhere; TUBE under
    // 19 kHz (see above); HARD too since it is averaged (55 dB; 38 before, 2026-12-01).
    {
        const Harmonics tape = harmonicsOf(*saturate(true, kDrive20dB, 0), 4186, 0.5), tube = harmonicsOf(*saturate(true, kDrive20dB, 1), 4186, 0.5);
        const Harmonics fold = harmonicsOf(*saturate(true, kDrive20dB, 2), 4186, 0.5), hard = harmonicsOf(*saturate(true, kDrive20dB, 3), 4186, 0.5);
        CHECK(tape.rest - tape.part[1] < -50.0 && fold.rest - fold.part[1] < -50.0 && tube.aliasLow - tube.part[1] < -50.0);
        CHECK(tube.aliasHz == 22884.0 && hard.rest - hard.part[1] < -50.0); // (HARD made it too once averaged, 2026-12-01: -55; it was -37)
        CHECK(tape.alias - tape.strongest < -45.0); // 48 dB under its third harmonic; DRIVE's is 9
    }
    // FOLD folds: past the top the wave comes back down, so as DRIVE rises
    // the sine itself falls away under its own harmonics (at 83% the third is
    // 13 dB over it). The others only flatten: the sine stays on top.
    {
        const Harmonics folded = harmonicsOf(*saturate(true, kDrive20dB, 2), 4186, 0.5), flat = harmonicsOf(*saturate(true, kDrive20dB, 0), 4186, 0.5);
        CHECK(folded.part[3] > folded.part[1] + 5.0 && flat.part[3] < flat.part[1] - 8.0);
    }
    // THE LOUDNESS IS HELD LEVEL AS DRIVE RISES: a sine at half scale comes
    // out as loud as it went in (everything it has become, added up), at
    // every DRIVE, in every TYPE. Today the worst is 0.03 dB, with TONE fully
    // up, at 100 Hz, where nothing is lost off the top (at 4186 Hz, above:
    // 0.1 to 0.75 dB quieter, the harmonics the sample rate has no room
    // for). The old DRIVE over its range, the same way: +1.4 dB down to -7.1.
    //   A quieter sine (a tenth of full scale) comes UP as DRIVE rises, and
    //   a full-scale one comes DOWN: that is what drive is. Today, TAPE:
    //     DRIVE        0%     50%    100%
    //     in  -20 dB   +0.4   +4.4   +11.8 dB
    //     in   -6 dB    0.0    0.0     0.0
    //     in    0 dB   -1.2   -5.0    -5.9
    {
        for (int type = 0; type < 4; ++type) {
            double low = 1e9, high = -1e9;
            for (int step = 0; step <= 10; ++step) {
                const Harmonics h = harmonicsOf(*saturate(true, 0.1f * step, type), 100, 0.5);
                low = h.level < low ? h.level : low, high = h.level > high ? h.level : high;
            }
            SAY("saturate %s: a sine at half scale comes out %.2f to %.2f dB louder over the whole of DRIVE\n", kSatName[type], low, high);
            CHECK(low > -0.1 && high < 0.1);
        }
        double low = 1e9, high = -1e9;
        for (int step = 0; step <= 10; ++step) {
            const Harmonics h = harmonicsOf(*fresh(EffectKind::Drive, 0.1f * step, 1.f, 1.f, 0.5f), 100, 0.5);
            low = h.level < low ? h.level : low, high = h.level > high ? h.level : high;
        }
        SAY("drive    the same: %.2f to %.2f dB\n", low, high);
        CHECK(low > -0.15 && high < 0.1); // the family's rule since 2026-12-01 (+1.4 down to -7.1 dB before)
        static const double want[3][3] = {{0.4, 4.4, 11.8}, {0.0, 0.0, 0.0}, {-1.2, -5.0, -5.9}};
        const double amps[3] = {0.1, 0.5, 1.0};
        for (int a = 0; a < 3; ++a)
            for (int d = 0; d < 3; ++d) {
                const Harmonics h = harmonicsOf(*saturate(true, 0.5f * d, 0), 100, amps[a]);
                SAY("saturate TAPE, a sine at %.1f, DRIVE %3d%%: %+.1f dB\n", amps[a], 50 * d, h.level);
                CHECK(std::fabs(h.level - want[a][d]) < 0.5);
            }
    }
    // Silence in, silence out, to exact zeros, in every type and with TONE
    // right down (where its filter would otherwise ring on for ever, far too
    // small to hear but never nothing).
    // (And at a part-way MIX, where the plain sound made late is heard too.)
    for (int type = 0; type < 4; ++type)
        for (float tone : {0.f, 1.f, 2.f}) {
            std::unique_ptr<Effect> e = saturate(true, 1.f, type, tone > 1.f ? 1.f : tone, tone > 1.f ? 0.5f : 1.f);
            Stereo io(48000 * 20);
            Noise noise(5u);
            for (std::size_t i = 0; i < 4800; ++i) io.l[i] = io.r[i] = noise.next();
            through(*e, io);
            bool silent = true;
            for (std::size_t i = io.frames() - 4800; i < io.frames(); ++i) silent = silent && io.l[i] == 0.f && io.r[i] == 0.f;
            CHECK(silent);
        }
    // TUBE bends one way before the other, which leaves the wave off centre;
    // it is brought back. What comes out sits on zero.
    {
        std::unique_ptr<Effect> e = saturate(true, 0.5f, 1);
        Stereo io(96000);
        io.l = io.r = sineOf(1000.0, 0.5, 96000);
        through(*e, io);
        double mean = 0.0;
        for (std::size_t i = 48000; i < 96000; ++i) mean += io.l[i];
        SAY("saturate TUBE: what comes out is off centre by %.6f\n", mean / 48000.0);
        CHECK(std::fabs(mean / 48000.0) < 1e-4); // (before it is brought back: 0.1)
    }
    // TONE is a low-pass after the curve: 500 Hz at the bottom, 20 kHz at the
    // top, 3 dB down at the corner. Read with a sine too quiet to bend.
    //   Today: TONE 0%: 100 Hz -0.2 dB, 500 Hz -3.0, 4 kHz -18.0.  TONE 50% (3.2 kHz): 3162 Hz -3.0.  TONE 100%: 10 kHz -0.5.
    for (float rate : {48000.f, 96000.f}) {
        const auto level = [&](float tone, double hz) {
            std::unique_ptr<Effect> e = saturate(true, 0.f, 0, tone, 1.f, rate);
            const std::size_t n = static_cast<std::size_t>(rate);
            Stereo io(2 * n), ref(2 * n);
            io.l = io.r = sineOf(hz, 0.01, 2 * n, rate);
            through(*e, io);
            return dB(partAt(io.l.data() + n, n, hz, rate) / 0.01);
        };
        const double flat = level(1.f, 100.0); // a quiet sound's own gain at DRIVE 0 (+0.4 dB)
        // And at the bottom, what brings TUBE back on centre: 3 dB down at 5 Hz, so 1.0 dB at 10 Hz.
        const double bottom = level(1.f, 10.0) - flat;
        SAY("saturate at %.0f Hz, a 10 Hz sine: %.2f dB\n", static_cast<double>(rate), bottom);
        CHECK(std::fabs(bottom + 1.0) < 0.15);
        const double got[5] = {level(0.f, 100.0) - flat, level(0.f, 500.0) - flat, level(0.f, 4000.0) - flat, level(0.5f, 3162.0) - flat, level(1.f, 10000.0) - flat};
        SAY("saturate TONE at %.0f Hz: 0%%: %.1f, %.1f, %.1f dB at 100, 500, 4000 Hz; 50%%: %.1f at 3162 Hz; 100%%: %.1f at 10 kHz\n", static_cast<double>(rate), got[0], got[1], got[2], got[3], got[4]);
        CHECK(std::fabs(got[0] + 0.2) < 0.1 && std::fabs(got[1] + 3.0) < 0.15 && std::fabs(got[2] + 18.0) < 0.4 && std::fabs(got[3] + 3.0) < 0.3 && got[4] < 0.0 && got[4] > -1.0);
    }
    // MIX at 0 is the sound untouched, to the sample, in every type; and
    // half way it is half of each, sample for sample: half the bent sound,
    // and half the plain one made as late as the 2x stage makes the bent one.
    for (int type = 0; type < 4; ++type) {
        const Stereo in = pinInput(48000.f);
        Stereo dry = in, half = in, full = in;
        through(*saturate(true, 0.7f, type, 0.6f, 0.f), dry);
        through(*saturate(true, 0.7f, type, 0.6f, 0.5f), half);
        through(*saturate(true, 0.7f, type, 0.6f, 1.f), full);
        CHECK(dry.l == in.l && dry.r == in.r);
        fx::Shaper line; // the plain sound's way: up, half a sample late at twice the rate, down
        std::vector<float> late(in.frames());
        for (std::size_t i = 0; i < in.frames(); ++i) {
            float other = 0.f;
            line.plain(in.l[i], in.r[i], late[i], other);
        }
        float worst = 0.f, asItCame = 0.f;
        for (std::size_t i = 0; i < in.frames(); ++i) {
            worst = std::fmax(worst, std::fabs(half.l[i] - 0.5f * (late[i] + full.l[i])));
            asItCame = std::fmax(asItCame, std::fabs(half.l[i] - 0.5f * (in.l[i] + full.l[i])));
        }
        CHECK(worst < 1e-6f && asItCame > 0.01f && peakOf(full.l) > 0.3f);
        // Each side is its own. (To 1e-9, not the bit, since 2026-12-01: it sleeps once both sides are under
        // kQuiet, so with one side silent its other side's last 1e-13s are zeros a little sooner.)
        Stereo one = in;
        one.r.assign(one.frames(), 0.f);
        through(*saturate(true, 0.7f, type, 0.6f, 1.f), one);
        float apart = 0.f;
        for (std::size_t i = 0; i < in.frames(); ++i) apart = std::fmax(apart, std::fabs(one.l[i] - full.l[i]));
        CHECK(peakOf(one.r) == 0.f && apart < 1e-9f);
    }
    // MIX PART WAY HAS NO HOLE IN THE TREBLE. What comes out of the 2x stage is
    // about 2 samples late, and up high 2 samples is half a wave: added to the
    // sound as it came in, the two cancel (a comb filter). So the plain sound
    // is made late by the same amount before the two are mixed. Read with a
    // sine too quiet to bend, where the wet sound is the plain one times a
    // gain: part way, the level is then part way between the two.
    //   Before this was mended, DRIVE 0, MIX 50%: 5 kHz -1.6 dB, 8 kHz -5.6, 10 kHz -11.8, 12 kHz -24.9, 14 kHz -8.1.
    //   Today, DRIVE 0, MIX 50%: 5 kHz +0.2 dB, 8 kHz +0.1, 10 kHz -0.0, 12 kHz -0.1, 14 kHz -0.2, 18 kHz -0.3: each within 0.1 dB of part way.
    for (float drive : {0.f, 0.4f})
        for (int type : {0, 2}) {
            const auto level = [&](float mix, double hz) {
                std::unique_ptr<Effect> e = saturate(true, drive, type, 1.f, mix);
                Stereo io(96000);
                io.l = io.r = sineOf(hz, 0.01, 96000);
                through(*e, io);
                return partAt(io.l.data() + 48000, 48000, hz) / 0.01;
            };
            for (double hz : {1000.0, 5000.0, 8000.0, 10000.0, 12000.0, 14000.0, 16000.0, 18000.0}) {
                const double full = level(1.f, hz);
                for (float mix : {0.25f, 0.5f, 0.75f}) {
                    const double got = level(mix, hz), partWay = (1.0 - mix) + mix * full;
                    SAY("saturate %s DRIVE %2.0f%% MIX %2.0f%%, %5.0f Hz: %+.1f dB (all wet %+.1f; part way between would be %+.1f)\n", kSatName[type], drive * 100.0, mix * 100.0, hz, dB(got), dB(full), dB(partWay));
                    CHECK(std::fabs(dB(got / partWay)) < 0.2);
                }
            }
        }
    // MIX leaving 0, and coming back to it: the plain sound slides from "as
    // it came in" to "late", it does not jump. Under a 100 Hz sine the late
    // one is 1.8 of the sine's steps behind, so a jump would be a corner:
    // one sample standing off the line between its neighbours. The sharpest
    // corner, in the sine's own steepest steps:
    //   Today: leaving 0 for 50%: 0.013. Coming back: 0.013. (Jumping instead: 1.6 and 0.8.)
    for (int back = 0; back < 2; ++back) {
        std::unique_ptr<Effect> e = saturate(true, 0.f, 0, 1.f, back ? 0.5f : 0.f);
        Stereo io(48000);
        const std::vector<float> in = sineOf(100.0, 0.5, 48000);
        io.l = io.r = in;
        through(*e, io, 0, 24037);
        e->setParam(3, back ? 0.f : 0.5f);
        through(*e, io, 24037, 48000);
        const double corner = largestBend(io.l, 24000, 48000) / sineStep(100.0, 0.5);
        SAY("saturate MIX %s under a 100 Hz sine: the sharpest corner is %.4f of the sine's steepest step\n", back ? "back to 0" : "leaving 0 for 50%", corner);
        CHECK(corner < 0.02);
        // And it gets there: back at 0 it is the sound untouched again; away from 0 it is not.
        bool same = true;
        for (std::size_t i = 36000; i < 48000; ++i) same = same && io.l[i] == in[i];
        CHECK(same == (back == 1));
    }
    // NO CLICKS. A turned setting slides, and a change of TYPE fades from one
    // curve to the other over 10 ms. Under a 100 Hz sine, nothing is steeper
    // than the wave is anyway when held still (DRIVE at full squares it: 5.8
    // of the sine's own steps; FOLD at 40%: 2.1). Thrown from one end to the
    // other at once, the same.
    {
        double steepest[4], steepestOfAll = 0.0;
        for (int type = 0; type < 4; ++type) {
            steepest[type] = steepness(*saturate(true, 0.4f, type, 0.8f));
            steepestOfAll = steepest[type] > steepestOfAll ? steepest[type] : steepestOfAll;
        }
        const double squared = steepness(*saturate(true, 1.f, 0, 0.8f));
        SAY("saturate held still: TAPE %.2f, TUBE %.2f, FOLD %.2f, HARD %.2f; TAPE at full DRIVE %.2f\n", steepest[0], steepest[1], steepest[2], steepest[3], squared);
        CHECK(sweepJump(kind, 0) < 1.05 * squared && sweepJump(kind, 1) < 1.05 * steepestOfAll && sweepJump(kind, 2) < 1.05 * steepest[0] && sweepJump(kind, 3) < 1.05 * steepest[0]);
        const double limits[4] = {squared, steepestOfAll, steepest[0], steepest[0]};
        for (int p = 0; p < 4; ++p) {
            std::unique_ptr<Effect> e = fresh(kind, 0.4f, 0.f, p == 2 ? 0.f : 0.8f, p == 3 ? 0.f : 1.f);
            if (p == 0) e->setParam(0, 0.f);
            Stereo io(48000);
            io.l = io.r = sineOf(100.0, 0.5, 48000);
            through(*e, io, 0, 24037);
            e->setParam(p, 1.f);
            through(*e, io, 24037, 48000);
            const double jump = largestJump(io.l, 24000, 48000) / sineStep(100.0, 0.5);
            SAY("saturate %s thrown to the top at once: %.2f\n", info.paramNames[p], jump);
            CHECK(jump < 1.1 * limits[p]);
        }
        // DRIVE thrown part of the way, where the wave is not yet square and a step would show.
        {
            std::unique_ptr<Effect> e = saturate(true, 0.f, 0, 0.8f);
            Stereo io(48000);
            io.l = io.r = sineOf(100.0, 0.5, 48000);
            through(*e, io, 0, 24100);
            e->setParam(0, 0.5f);
            through(*e, io, 24100, 48000);
            const double jump = largestJump(io.l, 24000, 48000) / sineStep(100.0, 0.5), still = steepness(*saturate(true, 0.5f, 0, 0.8f));
            SAY("saturate DRIVE thrown from 0 to 50%%: %.2f (held still at 50%%: %.2f)\n", jump, still);
            CHECK(jump < 1.1 * still);
            // A small step hides in a slope; it cannot hide as a corner. The
            // sharpest corner while DRIVE slides is no sharper than the wave's
            // own at 50%. (Moved a block at a time it is far sharper: this was seen to fail that way.)
            Stereo held(48000);
            held.l = held.r = sineOf(100.0, 0.5, 48000);
            through(*saturate(true, 0.5f, 0, 0.8f), held);
            const double sliding = largestBend(io.l, 24000, 48000), own = largestBend(held.l, 24000, 48000);
            SAY("saturate the sharpest corner while DRIVE slides: %.5f (the wave's own at 50%%: %.5f)\n", sliding, own);
            CHECK(sliding < 1.5 * own);
        }
        // Each TYPE to each other, at a DRIVE where they differ a lot.
        double worst = 0.0;
        for (int a = 0; a < 4; ++a)
            for (int b = 0; b < 4; ++b) {
                if (a == b) continue;
                std::unique_ptr<Effect> e = saturate(true, 0.7f, a, 0.8f);
                Stereo io(48000);
                io.l = io.r = sineOf(100.0, 0.5, 48000);
                through(*e, io, 0, 24037);
                e->setParam(1, kSatType[b]);
                through(*e, io, 24037, 48000);
                const double jump = largestJump(io.l, 24000, 48000) / sineStep(100.0, 0.5);
                const double still = std::fmax(steepness(*saturate(true, 0.7f, a, 0.8f)), steepness(*saturate(true, 0.7f, b, 0.8f)));
                worst = jump / still > worst ? jump / still : worst;
                CHECK(jump < 1.1 * still);
            }
        SAY("saturate TYPE to TYPE at DRIVE 70%%: the worst is %.2f of the steeper wave's own steepest step\n", worst);
        // A SECOND change of TYPE before the first one's 10 ms fade is over (a
        // song's automation can do it; a thumb cannot). It used to start the
        // new fade from the old curve as if the first had finished: a step up
        // to 11.6 times the steady one. Now the second waits for the first.
        double worstTwice = 0.0;
        for (int a = 0; a < 4; ++a)
            for (int b = 0; b < 4; ++b)
                for (int c = 0; c < 4; ++c) {
                    if (a == b || b == c) continue;
                    for (int gap : {1, 37, 100, 240, 479}) {
                        std::unique_ptr<Effect> e = saturate(true, 0.7f, a, 0.8f), straight = saturate(true, 0.7f, c, 0.8f);
                        Stereo io(48000), other(48000);
                        io.l = io.r = other.l = other.r = sineOf(100.0, 0.5, 48000);
                        through(*e, io, 0, 24037);
                        e->setParam(1, kSatType[b]);
                        through(*e, io, 24037, 24037 + gap);
                        e->setParam(1, kSatType[c]);
                        through(*e, io, 24037 + gap, 48000);
                        through(*straight, other);
                        const double jump = largestJump(io.l, 24000, 48000) / sineStep(100.0, 0.5);
                        const double still = std::fmax(steepness(*saturate(true, 0.7f, a, 0.8f)), std::fmax(steepness(*saturate(true, 0.7f, b, 0.8f)), steepness(*saturate(true, 0.7f, c, 0.8f))));
                        worstTwice = jump / still > worstTwice ? jump / still : worstTwice;
                        CHECK(jump < 1.1 * still);
                        // And it ends up as the last one asked for: the same sound as one that was always that.
                        double apart = 0.0;
                        for (std::size_t i = 43200; i < 48000; ++i) apart = std::fmax(apart, std::fabs(static_cast<double>(io.l[i]) - other.l[i]));
                        CHECK(apart < 1e-4);
                    }
                }
        SAY("saturate TYPE changed twice inside one fade, DRIVE 70%%: the worst is %.2f of the steepest wave's own steepest step\n", worstTwice);
        // Three changes inside one fade: the middle one is never heard, and the last is where it ends.
        {
            std::unique_ptr<Effect> e = saturate(true, 0.7f, 0, 0.8f), straight = saturate(true, 0.7f, 3, 0.8f);
            Stereo io(48000), other(48000);
            io.l = io.r = other.l = other.r = sineOf(100.0, 0.5, 48000);
            through(*e, io, 0, 24000);
            e->setParam(1, kSatType[2]);
            through(*e, io, 24000, 24050);
            e->setParam(1, kSatType[1]);
            through(*e, io, 24050, 24100);
            e->setParam(1, kSatType[3]);
            through(*e, io, 24100, 48000);
            through(*straight, other);
            double apart = 0.0;
            for (std::size_t i = 24000 + 2 * 480 + 64 + 480; i < 25200; ++i) apart = std::fmax(apart, std::fabs(static_cast<double>(io.l[i]) - other.l[i]));
            CHECK(apart < 0.02); // two fades and it is HARD (but for the tone filter's memory): TUBE was passed over
            CHECK(largestJump(io.l, 23990, 48000) / sineStep(100.0, 0.5) < 1.1 * std::fmax(steepness(*saturate(true, 0.7f, 2, 0.8f)), steepness(*saturate(true, 0.7f, 3, 0.8f))));
        }
    }
    // The first sound is in the TYPE that is set, with no fade from another: from
    // new, after a long silence, and after a reset() from another curve.
    for (int c = 0; c < 4; ++c) {
        Stereo fresh(4800), waited(48000 + 4800), again(9600 + 4800);
        const std::vector<float> sine = sineOf(100.0, 0.5, 4800);
        fresh.l = fresh.r = sine;
        std::copy(sine.begin(), sine.end(), waited.l.begin() + 48000);
        std::copy(sine.begin(), sine.end(), waited.r.begin() + 48000);
        again.l = again.r = sineOf(100.0, 0.5, 9600 + 4800);
        std::copy(sine.begin(), sine.end(), again.l.begin() + 9600);
        std::copy(sine.begin(), sine.end(), again.r.begin() + 9600);
        through(*saturate(true, 0.7f, c, 0.8f), fresh);
        through(*saturate(true, 0.7f, c, 0.8f), waited);
        std::unique_ptr<Effect> e = saturate(true, 0.7f, (c + 1) % 4, 0.8f);
        through(*e, again, 0, 9600);
        e->reset();
        e->setParam(1, kSatType[c]);
        through(*e, again, 9600, 9600 + 4800);
        CHECK(std::equal(fresh.l.begin(), fresh.l.end(), waited.l.begin() + 48000));
        CHECK(std::equal(fresh.l.begin(), fresh.l.end(), again.l.begin() + 9600));
    }
    // Turned down to 0 while it sounds, MIX gets there, exactly.
    {
        std::unique_ptr<Effect> e = saturate(true, 0.7f, 1);
        Stereo in(96000);
        in.l = in.r = sineOf(1000.0, 0.5, 96000);
        Stereo out = in;
        through(*e, out, 0, 24000);
        e->setParam(3, 0.f);
        through(*e, out, 24000, 96000);
        bool same = true;
        for (std::size_t i = 48000; i < 96000; ++i) same = same && out.l[i] == in.l[i] && out.r[i] == in.r[i];
        CHECK(same && out.l[24100] != in.l[24100]);
    }
    // However the sound is cut into blocks, the same to the last bit; and a reset is a fresh start.
    for (int type = 0; type < 4; ++type) {
        Stereo whole = pinInput(48000.f), cut = whole, big = whole, twice = whole;
        through(*saturate(true, 0.6f, type, 0.5f, 0.9f), whole);
        std::unique_ptr<Effect> c = saturate(true, 0.6f, type, 0.5f, 0.9f), d = saturate(true, 0.6f, type, 0.5f, 0.9f);
        for (std::size_t at = 0, n = 1; at < cut.frames(); at += n, n = n % 61 + 1) {
            if (at + n > cut.frames()) n = cut.frames() - at;
            c->process(cut.l.data() + at, cut.r.data() + at, static_cast<int>(n));
        }
        d->process(big.l.data(), big.r.data(), static_cast<int>(big.frames()));
        CHECK(cut.l == whole.l && cut.r == whole.r && big.l == whole.l && big.r == whole.r);
        Stereo part = twice;
        through(*d, part, 0, 12000);
        d->reset();
        through(*d, twice);
        CHECK(twice.l == whole.l && twice.r == whole.r);
    }
}

static void testSwapFade() {
    CHECK(static_cast<int>(kSwapFadeSeconds * 48000.f) == kFade);
    // The sine comes out as made, and the click finder agrees it is smooth.
    {
        std::unique_ptr<Engine> engine = sineEngine();
        const std::vector<float> plain = leftOf(*engine, 4800);
        CHECK(std::fabs(peakOf(plain) - kEngineSine) < 1e-3 && std::fabs(largestJump(plain) / sineStep(100.0, kEngineSine) - 1.0) < 0.01);
    }
    // Every effect in, out, and for every other, on a track and on the master.
    // Counted in the sine's own largest step: 1.0 is no click at all.
    // Before there was a fade (measured by taking it out): a REVERB coming
    // out of a slot jumped by 21, its tail cut off mid-air.
    // With the fade, today: nothing over 1.9 (DRIVE, which steepens the sine
    // that much by itself), and with CRUSH 4.2 (it steps by that much by
    // itself once it is in).
    double worst = 0.0;
    for (int master = 0; master < 2; ++master)
        for (int a = 0; a < kEffectKinds; ++a)
            for (int b = 0; b < kEffectKinds; ++b) {
                if (a == b) continue;
                double held = 0.0;
                const double jump = swapJump(static_cast<EffectKind>(a), static_cast<EffectKind>(b), master == 1, &held);
                SAY("swap     %-6s to %-6s %s %5.2f (held still %5.2f)\n", effectInfo(static_cast<EffectKind>(a)).name, effectInfo(static_cast<EffectKind>(b)).name, master ? "master" : "track ", jump, held);
                const bool crush = a == static_cast<int>(EffectKind::Crush) || b == static_cast<int>(EffectKind::Crush);
                // FUZZ, RING and CROSS are rougher than that held still (FUZZ makes the sine nearly square: 18 times
                // its step; RING 5; CROSS, a C4 tone joined with it, 5.5): for a swap with any of them, no rougher than
                // the rougher of the two held still (or CRUSH's 4.5).
                const auto rough = [](int k) { return k == static_cast<int>(EffectKind::Fuzz) || k == static_cast<int>(EffectKind::Ring) || k == static_cast<int>(EffectKind::Cross); };
                // LIMITER is 3 ms late: through the fade the sine is laid over itself 3 ms earlier (2.10 into DRIVE,
                // which is 1.91 held still).
                const bool late = a == static_cast<int>(EffectKind::Limiter) || b == static_cast<int>(EffectKind::Limiter);
                const double most = std::fmax(crush ? 4.5 : (late ? 2.3 : 2.1), rough(a) || rough(b) ? 1.05 * held + 0.05 : 0.0);
                CHECK(jump < most);
                if (jump >= most) std::printf("     swap %s to %s: %.2f (held still %.2f)\n", effectInfo(static_cast<EffectKind>(a)).name, effectInfo(static_cast<EffectKind>(b)).name, jump, held);
                if (!crush && !rough(a) && !rough(b)) worst = jump > worst ? jump : worst;
            }
    SAY("swap     the worst without CRUSH: %.2f\n", worst);

    // Going in. A delay whose echo is still far off is, for now, the plain
    // sound: fading it in changes nothing, to the bit, and its echo of what
    // was played DURING the fade is whole (it was listening from the start).
    {
        std::unique_ptr<Engine> engine = sineEngine(), plain = sineEngine();
        leftOf(*engine, 4800);
        leftOf(*plain, 4800);
        CHECK(engine->setEffect(0, 1, EffectKind::Delay));
        engine->send(make(Command::SetEffectParam, 0, 1, 3, 1.f)); // MIX full
        engine->send(make(Command::SetEffectParam, 0, 1, 1, 0.f)); // one echo
        const std::vector<float> out = leftOf(*engine, 24000 + 2000), dry = leftOf(*plain, 24000 + 2000);
        bool same = true, echoed = true;
        for (int i = 0; i < 24000; ++i) same = same && out[static_cast<std::size_t>(i)] == dry[static_cast<std::size_t>(i)];
        // A quarter note on, the echo: the sine as it was 24000 samples before, on top of the sine now.
        for (int i = 24000; i < 26000; ++i) echoed = echoed && std::fabs(out[static_cast<std::size_t>(i)] - dry[static_cast<std::size_t>(i)] - dry[static_cast<std::size_t>(i - 24000)]) < 1e-6f;
        CHECK(same && echoed);
    }
    // Out to nothing: the effect that was there runs for the 480 samples of
    // its fade and not one more, is not freed on the audio thread, and is
    // freed by collectGarbage().
    {
        Counted::alive = 0;
        Counted::freed = 0;
        std::atomic<int> ran{0};
        std::unique_ptr<Engine> engine = sineEngine(), plain = sineEngine();
        engine->setTrackEffect(0, 1, std::unique_ptr<Effect>(new Counted(&ran)));
        const std::vector<float> silent = leftOf(*engine, 4800);
        const std::vector<float> ahead = leftOf(*plain, 4800);
        CHECK(peakOf(silent) == 0.f && ran.load() == 4800 && peakOf(ahead) > 0.3f);
        CHECK(engine->setEffect(0, 1, EffectKind::None));
        const std::vector<float> out = leftOf(*engine, 2000), dry = leftOf(*plain, 2000);
        CHECK(ran.load() == 4800 + kFade + (kMaxBlock - kFade % kMaxBlock) % kMaxBlock); // to the end of the chunk its fade ended in
        CHECK(Counted::alive.load() == 1 && Counted::freed.load() == 0);                  // still there: the audio thread frees nothing
        // The slide: from silence (what it made) up to the plain sine, in a straight line.
        for (int i = 0; i < 2000; ++i) {
            const float want = dry[static_cast<std::size_t>(i)] * (i < kFade ? static_cast<float>(i + 1) / kFade : 1.f);
            if (std::fabs(out[static_cast<std::size_t>(i)] - want) > 1e-6f) {
                CHECK(!"the fade is not a straight slide over 480 samples");
                break;
            }
        }
        CHECK(out[10] != dry[10] && out[kFade - 2] != dry[kFade - 2]); // part way, it is not there yet
        for (int i = kFade - 1; i < 2000; ++i) {
            if (out[static_cast<std::size_t>(i)] != dry[static_cast<std::size_t>(i)]) { // and after it, the plain sound to the bit
                CHECK(!"after the fade the slot is not exactly empty");
                break;
            }
        }
        engine->collectGarbage();
        CHECK(Counted::alive.load() == 0 && Counted::freed.load() == 1);
        // Later renders cost what an empty slot costs: it is not run again.
        leftOf(*engine, 1000);
        CHECK(ran.load() == 4800 + kFade + (kMaxBlock - kFade % kMaxBlock) % kMaxBlock);
    }
    // Swapped again before the fade is over: nothing is lost or freed twice,
    // and the last one in is the one that stays.
    {
        Counted::alive = 0;
        Counted::freed = 0;
        std::atomic<int> ran{0};
        std::unique_ptr<Engine> engine = sineEngine(), plain = sineEngine();
        engine->setTrackEffect(0, 1, std::unique_ptr<Effect>(new Counted(&ran)));
        leftOf(*engine, 640);
        leftOf(*plain, 640);
        CHECK(engine->setEffect(0, 1, EffectKind::Delay));
        leftOf(*engine, 128); // part way through the fade
        leftOf(*plain, 128);
        CHECK(Counted::alive.load() == 1);
        CHECK(engine->setEffect(0, 1, EffectKind::None));
        CHECK(engine->setEffect(0, 1, EffectKind::Filter));
        CHECK(engine->setEffect(0, 1, EffectKind::None)); // three more in one go
        const int before = ran.load();
        const std::vector<float> out = leftOf(*engine, 1920), dry = leftOf(*plain, 1920);
        CHECK(ran.load() == before); // the one that was fading out went at the second swap
        CHECK(Counted::alive.load() == 1 && Counted::freed.load() == 0); // ...to the trash, not freed on the audio thread
        engine->collectGarbage();
        CHECK(Counted::alive.load() == 0 && Counted::freed.load() == 1);
        bool same = true;
        for (int i = kFade; i < 1920; ++i) same = same && out[static_cast<std::size_t>(i)] == dry[static_cast<std::size_t>(i)];
        CHECK(same); // empty at the end of it
        for (float v : out) CHECK(v == v);
    }
    // An engine that goes while a fade is under way frees what was fading.
    {
        Counted::alive = 0;
        std::atomic<int> ran{0};
        {
            std::unique_ptr<Engine> engine = sineEngine();
            engine->setTrackEffect(0, 1, std::unique_ptr<Effect>(new Counted(&ran)));
            engine->setMasterEffect(0, std::unique_ptr<Effect>(new Counted(&ran)));
            leftOf(*engine, 64);
            CHECK(engine->setEffect(0, 1, EffectKind::Reverb) && engine->setEffect(kMasterTrack, 0, EffectKind::None));
            leftOf(*engine, 64);
            CHECK(Counted::alive.load() == 2);
        }
        CHECK(Counted::alive.load() == 0);
    }
    // A slot that was empty and is "emptied" does nothing at all.
    {
        std::unique_ptr<Engine> engine = sineEngine(), plain = sineEngine();
        CHECK(engine->setEffect(0, 1, EffectKind::None) && engine->setEffect(kMasterTrack, 0, EffectKind::None));
        CHECK(leftOf(*engine, 1000) == leftOf(*plain, 1000));
    }
    // A panic part way through a fade: nothing breaks, and silence follows.
    {
        std::unique_ptr<Engine> engine = sineEngine();
        CHECK(engine->setEffect(kMasterTrack, 0, EffectKind::Delay));
        engine->send(make(Command::SetEffectParam, kMasterTrack, 0, 0, 0.05f));
        leftOf(*engine, 48000);
        CHECK(engine->setEffect(kMasterTrack, 0, EffectKind::None));
        leftOf(*engine, 100);
        engine->send(make(Command::Panic, 0, 1));
        const std::vector<float> shut = leftOf(*engine, 4800);
        for (float v : shut) CHECK(v == v);
        CHECK(shut.back() == 0.f);
    }
    // Both sides fade. (Everything above listened to the left.)
    {
        std::unique_ptr<Engine> engine = sineEngine();
        engine->setTrackEffect(0, 1, std::unique_ptr<Effect>(new Counted(nullptr)));
        std::vector<float> both(2 * 640);
        engine->render(both.data(), 640);
        CHECK(engine->setEffect(0, 1, EffectKind::None));
        engine->render(both.data(), 640);
        bool same = true;
        for (int i = 0; i < 640; ++i) same = same && both[static_cast<std::size_t>(2 * i)] == both[static_cast<std::size_t>(2 * i + 1)];
        CHECK(same && both[2 * 100] != 0.f && std::fabs(both[2 * 100 + 1]) < 0.1f); // part way up from silence, on the right as on the left
        engine->collectGarbage();
    }
    // The setup calls are not swaps: prepare() and setTrackEffect() end a
    // fade that is under way, and free what was fading there and then.
    for (int which = 0; which < 4; ++which) { // 0: prepare, a track's slot; 1: setTrackEffect; 2: setMasterEffect; 3: prepare, the master's slot
        Counted::alive = 0;
        std::unique_ptr<Engine> engine = sineEngine(), plain = sineEngine();
        if (which >= 2) engine->setMasterEffect(0, std::unique_ptr<Effect>(new Counted(nullptr)));
        else engine->setTrackEffect(0, 1, std::unique_ptr<Effect>(new Counted(nullptr)));
        leftOf(*engine, 640);
        leftOf(*plain, 640);
        CHECK(engine->setEffect(which >= 2 ? kMasterTrack : 0, which >= 2 ? 0 : 1, EffectKind::None));
        leftOf(*engine, 64);
        leftOf(*plain, 64);
        CHECK(Counted::alive.load() == 1);
        if (which == 0 || which == 3) engine->prepare(48000.f);
        if (which == 1) engine->setTrackEffect(0, 1, nullptr);
        if (which == 2) engine->setMasterEffect(0, nullptr);
        CHECK(Counted::alive.load() == 0);
        if (which == 0 || which == 3) plain->prepare(48000.f);
        CHECK(leftOf(*engine, 640) == leftOf(*plain, 640)); // and the slot is simply empty: no fade left over
    }
    // The master's slots hand their old effects back the same way.
    {
        Counted::alive = 0;
        Counted::freed = 0;
        std::atomic<int> ran{0};
        std::unique_ptr<Engine> engine = sineEngine();
        engine->setMasterEffect(1, std::unique_ptr<Effect>(new Counted(&ran)));
        leftOf(*engine, 640);
        CHECK(engine->setEffect(kMasterTrack, 1, EffectKind::Filter));
        leftOf(*engine, 640);
        CHECK(Counted::alive.load() == 1 && ran.load() == 640 + 512); // its fade, to the end of the chunk it ended in
        engine->collectGarbage();
        CHECK(Counted::alive.load() == 0 && Counted::freed.load() == 1);
    }
}

// Effects swapped while a song plays, on every track and the master, with
// helpers: the same to the last bit however the tracks are shared out. (A
// fade's old effect is handed to the trash by the audio thread alone.)
static std::vector<float> swapSong(int helpers) {
    std::unique_ptr<Engine> engine(new Engine);
    engine->useWorkers(helpers);
    for (int s = 0; s < kSteps; s += 2) engine->send(make(Command::SetStep, 0, s % 4 == 0 ? 0 : 6, s, 0.9f));
    for (int t = 1; t <= 3; ++t) {
        CHECK(engine->addSynthTrack(t, t == 2 ? SynthKind::Fm6 : SynthKind::Phazed));
        for (int n = 0; n < 4; ++n) {
            Command note = make(Command::SetNote, t, n, n * 4 + (t % 3), 0.7f);
            note.c = 40 + 5 * t + 3 * n;
            note.d = 3;
            engine->send(note);
        }
    }
    engine->send(make(Command::Play, 0, 0, 1));
    std::vector<float> all;
    int round = 0;
    for (int done = 0, size = 37; done < 2 * 16 * 6000; done += size, size = size % 301 + 64, ++round) {
        // Every few blocks another slot gets another effect; some swaps land inside the last one's fade.
        if (round % 5 == 0) {
            const int which = round / 5;
            const int track = which % 5 == 4 ? kMasterTrack : which % 5;
            CHECK(engine->setEffect(track, which % 2, static_cast<EffectKind>(which % kEffectKinds)));
            if (which % 7 == 0) CHECK(engine->setEffect(track, which % 2, static_cast<EffectKind>((which + 2) % kEffectKinds)));
        }
        std::vector<float> got(static_cast<std::size_t>(2 * size), 99.f);
        engine->render(got.data(), size);
        all.insert(all.end(), got.begin(), got.end());
        engine->collectGarbage();
    }
    return all;
}

static void testSwapsOnAnyHelperCount() {
    const std::vector<float> alone = swapSong(0);
    CHECK(peakOf(alone) > 0.1f && alone.size() > 300000);
    for (float v : alone) {
        if (v != v || v == 99.f) {
            CHECK(!"a sample that is not a number, or was never written");
            break;
        }
    }
    for (int helpers : {1, 2, 3}) CHECK(swapSong(helpers) == alone);
}

// ---- 6. the send buses ------------------------------------------------------------------------

// Stands on a bus (or in a slot) and writes down what it is given. What it
// gives back: the same times `gain`; then, once nothing comes in, a steady
// `ringLevel` for `ring` frames (a tail of a known length).
struct Probe : Effect {
    std::vector<float> fed;
    int resets = 0, ringLeft = 0, ring = 0, onBus = -1, runs = 0;
    float gain = 1.f, ringLevel = 1e-3f, lastParam = -1.f, tempo = 0.f;
    int lastIndex = -1;
    Probe() { fed.reserve(48000 * 60); } // room up front: process() must not allocate
    void reset() override {
        ++resets;
        ringLeft = 0;
    }
    void setOnBus(bool on) override { onBus = on ? 1 : 0; }
    void setTempo(float bpm) override { tempo = bpm; }
    void setParam(int index, float value) override {
        lastIndex = index;
        lastParam = value;
    }
    void process(float* left, float* right, int frames) override {
        ++runs;
        for (int i = 0; i < frames; ++i) {
            if (fed.size() < fed.capacity()) fed.push_back(left[i]);
            if (left[i] != 0.f || right[i] != 0.f) {
                ringLeft = ring;
                left[i] *= gain;
                right[i] *= gain;
            } else if (ringLeft > 0) {
                --ringLeft;
                left[i] = right[i] = ringLevel;
            }
        }
    }
};

// A sine engine with a probe on each bus. The probes are the engine's: they live as long as it does.
struct SendRig {
    std::unique_ptr<Engine> engine = sineEngine();
    Probe* echo = new Probe;
    Probe* space = new Probe;
    SendRig() {
        engine->setBusEffect(0, std::unique_ptr<Effect>(echo));
        engine->setBusEffect(1, std::unique_ptr<Effect>(space));
    }
    void send(int bus, float amount, int track = 0) { engine->send(make(Command::SetSend, track, bus, 0, amount)); }
};
static const int kSendGlide = 240; // 5 ms at 48 kHz: a send from nothing to full

// EVERY DELAY AND REVERB, ON A BUS. It gives back what it adds and none of
// what came in; MIX is how loud. And the engine's rest rule suits it.
static void testEffectsOnABus() {
    CHECK(static_cast<int>(kSendGlideSeconds * 48000.f) == kSendGlide);
    CHECK(effectBus(EffectKind::Delay) == 0 && effectBus(EffectKind::Reverb) == 1);
    CHECK(effectBus(EffectKind::None) == -1 && effectBus(EffectKind::Filter) == -1 && effectBus(EffectKind::Drive) == -1 && effectBus(EffectKind::Crush) == -1);
    CHECK(effectMixParam(EffectKind::Delay) == 3 && effectMixParam(EffectKind::Reverb) == 2 && effectMixParam(EffectKind::Filter) == 3);
    CHECK(effectMixParam(EffectKind::Drive) == 2 && effectMixParam(EffectKind::None) == -1);
    // The list each bus picks from: NONE, then its own kind, in the main list's order.
    for (int bus = 0; bus < kBuses; ++bus) {
        CHECK(busListSize(bus) >= 2 && busEffectAt(bus, 0) == EffectKind::None);
        CHECK(busEffectAt(bus, -1) == EffectKind::None && busEffectAt(bus, busListSize(bus)) == EffectKind::None);
        int lastPlace = 0;
        for (int place = 1; place < busListSize(bus); ++place) {
            const EffectKind kind = busEffectAt(bus, place);
            CHECK(kind != EffectKind::None && effectBus(kind) == bus && busEffectPlace(bus, kind) == place);
            CHECK(effectPlace(kind) > lastPlace);
            lastPlace = effectPlace(kind);
        }
        CHECK(busEffectPlace(bus, EffectKind::Filter) == 0 && busEffectPlace(bus, EffectKind::None) == 0);
    }
    // DELAY, TAPE, PING, DUB, REVERSE and STUTTER on ECHO, REVERB, HALL, SPRING, PLATE, BLOOM and SHIMMER on SPACE, in the main list's order.
    CHECK(busListSize(0) == 7 && busEffectAt(0, 1) == EffectKind::Delay && busEffectAt(0, 2) == EffectKind::Tape && busEffectAt(0, 3) == EffectKind::Ping);
    CHECK(busEffectAt(0, 4) == EffectKind::Dub && busEffectAt(0, 5) == EffectKind::Reverse && busEffectAt(0, 6) == EffectKind::Stutter);
    CHECK(busListSize(1) == 7 && busEffectAt(1, 1) == EffectKind::Reverb && busEffectAt(1, 2) == EffectKind::Hall && busEffectAt(1, 3) == EffectKind::Spring && busEffectAt(1, 4) == EffectKind::Plate);
    CHECK(busEffectAt(1, 5) == EffectKind::Bloom && busEffectAt(1, 6) == EffectKind::Shimmer);
    CHECK(busEffectPlace(0, EffectKind::Reverb) == 0 && busEffectPlace(1, EffectKind::Delay) == 0);
    CHECK(busListSize(-1) == 1 && busListSize(kBuses) == 1 && busEffectAt(-1, 1) == EffectKind::None);
    int found = 0;
    for (int place = 1; place < effectListSize(); ++place) {
        const EffectKind kind = effectAt(place);
        if (effectBus(kind) < 0) continue;
        ++found;
        const int mix = effectMixParam(kind);
        CHECK(mix >= 0); // it needs a LEVEL
        if (mix < 0) continue;
        // LEVEL at nothing: silence. (Off a bus, MIX at nothing is the sound untouched.)
        {
            std::unique_ptr<Effect> effect = makeEffect(kind, 48000.f, 120.f);
            effect->setOnBus(true);
            effect->setParam(mix, 0.f);
            Stereo io = pinInput(48000.f);
            through(*effect, io);
            CHECK(peakOf(io.l) == 0.f && peakOf(io.r) == 0.f);
        }
        // LEVEL is a plain volume on what comes back: half is half.
        Stereo full = pinInput(48000.f), half = full, off = full;
        {
            std::unique_ptr<Effect> effect = makeEffect(kind, 48000.f, 120.f);
            effect->setOnBus(true);
            effect->setParam(mix, 1.f);
            through(*effect, full);
            effect = makeEffect(kind, 48000.f, 120.f);
            effect->setOnBus(true);
            effect->setParam(mix, 0.5f);
            through(*effect, half);
            double worst = 0.0;
            for (std::size_t i = 0; i < full.frames(); ++i) {
                worst = std::fmax(worst, std::fabs(static_cast<double>(half.l[i]) - 0.5 * full.l[i]));
                worst = std::fmax(worst, std::fabs(static_cast<double>(half.r[i]) - 0.5 * full.r[i]));
            }
            CHECK(peakOf(full.l) > 0.05f && peakOf(full.r) > 0.05f && worst < 1e-6);
            // Told it is off the bus again, it is as it was made.
            effect = makeEffect(kind, 48000.f, 120.f);
            effect->setOnBus(true);
            effect->setOnBus(false);
            through(*effect, off);
            Stereo plain = pinInput(48000.f);
            through(*makeEffect(kind, 48000.f, 120.f), plain);
            CHECK(off.l == plain.l && off.r == plain.r);
        }
        // The rest rule (kBusRestSeconds): once it has been quiet that long with
        // nothing going in, it has nothing more to say. Every setting at each
        // end, at the slowest tempo (the longest echoes), a full-scale click.
        const int rest = static_cast<int>(kBusRestSeconds * 48000.f);
        double longestGap = 0.0;
        for (int corner = 0; corner < 16; ++corner) {
            std::unique_ptr<Effect> effect = makeEffect(kind, 48000.f, kMinTempo);
            effect->setOnBus(true);
            for (int i = 0; i < effectInfo(kind).params; ++i) effect->setParam(i, i == mix ? 1.f : ((corner >> i) & 1 ? 1.f : 0.f));
            Stereo io(48000 * 45);
            io.l[0] = io.r[0] = 1.f;
            through(*effect, io);
            int quiet = 0;
            bool begun = false, late = false;
            for (std::size_t i = 0; i < io.frames(); ++i) {
                const bool loud = !(std::fabs(io.l[i]) < kBusQuiet && std::fabs(io.r[i]) < kBusQuiet);
                if (loud) {
                    if (begun && quiet >= rest) late = true;
                    if (begun) longestGap = std::fmax(longestGap, quiet / 48000.0);
                    begun = true;
                    quiet = 0;
                } else {
                    ++quiet;
                }
            }
            // (STUTTER at CHANCE 0 never stutters, and on a bus gives back nothing at all.)
            const bool silentByDesign = kind == EffectKind::Stutter && !((corner >> 2) & 1);
            CHECK(begun != silentByDesign && !late);
        }
        SAY("%s on a bus: the longest silence between two sounds %.2f s (the rest rule waits %.0f)\n", effectInfo(kind).name, longestGap, static_cast<double>(kBusRestSeconds));
        CHECK(longestGap < 0.8 * kBusRestSeconds && longestGap <= kLongestEchoGapSeconds);
    }
    CHECK(found >= 2);
    // DELAY on a bus: a click in, its echoes out, and no click. Each echo is LEVEL times FEEDBACK's share.
    {
        std::unique_ptr<Effect> delay = fresh(EffectKind::Delay, 0.f, 0.5f, 1.f, 0.8f); // a sixteenth: 6000 frames
        delay->setOnBus(true);
        const std::vector<float> ir = impulseOf(*delay, 0.5);
        CHECK(ir[0] == 0.f && echoAt(ir, 0) == 6000 && std::fabs(ir[6000] - 0.8f) < 1e-6f);
        CHECK(std::fabs(echoGain(ir, 6000) - 0.45) < 0.01 && peakOf(std::vector<float>(ir.begin(), ir.begin() + 6000)) == 0.f);
    }
    // REVERB on a bus: no click at the front, and the same room (the tail's time is as it is in a slot).
    {
        std::unique_ptr<Effect> on = fresh(EffectKind::Reverb, 0.6f, 0.5f, 1.f), in = fresh(EffectKind::Reverb, 0.6f, 0.5f, 1.f);
        on->setOnBus(true);
        const std::vector<float> wet = impulseOf(*on, 4.0), both = impulseOf(*in, 4.0);
        CHECK(wet[0] == 0.f && rt60(wet) > 0.7);
        CHECK(wet == both); // (MIX full in a slot is the room alone, as HALL's: since 2026-12-01 ROOM's MIX is equal power)
        // At MIX 50%: on a bus the room times a half, in a slot the click times cos 45 degrees and the room times sin 45.
        std::unique_ptr<Effect> half = fresh(EffectKind::Reverb, 0.6f, 0.5f, 0.5f), halfOn = fresh(EffectKind::Reverb, 0.6f, 0.5f, 0.5f);
        halfOn->setOnBus(true);
        const std::vector<float> slot = impulseOf(*half, 1.0), bus = impulseOf(*halfOn, 1.0);
        double worst = 0.0;
        for (std::size_t i = 1; i < slot.size(); ++i) worst = std::fmax(worst, std::fabs(static_cast<double>(slot[i]) - 1.41421356 * bus[i]));
        CHECK(std::fabs(slot[0] - 0.70710678f) < 1e-6f && bus[0] == 0.f && worst < 1e-6);
    }
}

// SENDS: one track, its send at half: the bus gets half. After the track's
// level and its mute. Nonsense is ignored.
static void testSends() {
    const std::vector<float> plain = leftOf(*sineEngine(), 48000);
    {
        SendRig rig;
        rig.send(0, 0.5f);
        const std::vector<float> out = leftOf(*rig.engine, 48000);
        CHECK(rig.echo->onBus == 1 && rig.space->onBus == 1);
        CHECK(rig.echo->fed.size() == 48000 && rig.space->fed.empty() && rig.space->runs == 0);
        CHECK(rig.engine->busAwake(0) && !rig.engine->busAwake(1) && !rig.engine->busAwake(2) && !rig.engine->busAwake(-1));
        // It opens over 2.5 ms (half of the 5 ms that nothing to full takes), smoothly...
        bool rising = true, exact = true, mixed = true;
        for (int i = 2; i < kSendGlide / 2; ++i) rising = rising && std::fabs(rig.echo->fed[i] - plain[i] * (i + 1) / static_cast<float>(kSendGlide)) < 1e-5f;
        CHECK(rising && rig.echo->fed[60] != 0.f && std::fabs(rig.echo->fed[60]) < std::fabs(plain[60]) * 0.26f);
        // ...and from then on the bus is given exactly half, and what it gives back is added to the mix.
        for (int i = kSendGlide / 2; i < 48000; ++i) {
            exact = exact && rig.echo->fed[i] == plain[i] * 0.5f;
            mixed = mixed && out[i] == plain[i] + rig.echo->fed[i];
        }
        CHECK(exact && mixed);
        CHECK(largestJump(out) / sineStep(100.0, kEngineSine * 1.5) < 1.02);
        // The other bus, the same; the first is not touched by it.
        rig.send(1, 0.25f);
        const std::vector<float> two = leftOf(*rig.engine, 4800);
        CHECK(rig.space->fed.size() == 4800 && std::fabs(rig.space->fed[4700] - rig.echo->fed[48000 + 4700] * 0.5f) < 1e-7f);
        CHECK(std::fabs(peakOf(two) - kEngineSine * 1.75) < 1e-3);
        // Down again: it closes as smoothly, and to nothing exactly.
        rig.send(0, 0.f);
        rig.send(1, 0.f);
        const std::vector<float> closing = leftOf(*rig.engine, 4800);
        CHECK(largestJump(closing) / sineStep(100.0, kEngineSine * 1.75) < 1.02);
        CHECK(rig.echo->fed.back() == 0.f && rig.space->fed.back() == 0.f);
        const std::vector<float> shut = leftOf(*rig.engine, 480);
        const std::vector<float> same = leftOf(*sineEngine(), 48000 + 4800 + 4800 + 480);
        CHECK(std::equal(shut.begin(), shut.end(), same.end() - 480));
    }
    // After the track's level...
    {
        SendRig rig;
        rig.send(0, 1.f);
        rig.engine->send(make(Command::SetTrackLevel, 0, 0, 0, 0.2f));
        leftOf(*rig.engine, 4800);
        CHECK(std::fabs(peakOf(std::vector<float>(rig.echo->fed.end() - 960, rig.echo->fed.end())) - 0.5f * 0.2f) < 1e-4f);
    }
    // ...and after its mute: a muted track sends nothing (once the 5 ms the mute takes are over).
    {
        SendRig rig;
        rig.send(0, 1.f);
        leftOf(*rig.engine, 4800);
        rig.engine->send(make(Command::SetTrackHeard, 0, 0));
        const std::vector<float> muted = leftOf(*rig.engine, 4800);
        CHECK(peakOf(std::vector<float>(rig.echo->fed.begin() + 4800, rig.echo->fed.begin() + 4800 + 200)) > 0.05f);
        CHECK(peakOf(std::vector<float>(rig.echo->fed.begin() + 4800 + 245, rig.echo->fed.end())) == 0.f);
        CHECK(peakOf(std::vector<float>(muted.begin() + 245, muted.end())) == 0.f);
    }
    // Full is full, more than full is full, less than nothing is nothing.
    {
        SendRig rig;
        rig.send(0, 7.f);
        rig.send(1, -3.f);
        leftOf(*rig.engine, 4800);
        bool full = true;
        for (int i = kSendGlide; i < 4800; ++i) full = full && rig.echo->fed[i] == plain[i];
        CHECK(full && rig.space->runs == 0);
    }
    // Nonsense: no such bus, no such track, not a number. Nothing is sent anywhere.
    {
        SendRig rig;
        rig.send(2, 1.f);
        rig.send(-1, 1.f);
        rig.send(0, 1.f, kNumTracks);
        rig.send(0, 1.f, -1);
        rig.send(0, 1.f, kEchoBus);
        rig.send(0, std::nanf(""));
        const std::vector<float> out = leftOf(*rig.engine, 4800);
        CHECK(rig.echo->runs == 0 && rig.space->runs == 0 && std::equal(out.begin(), out.end(), plain.begin()));
        // A track with no instrument sends nothing, whatever its send says.
        rig.send(1, 1.f, 5);
        leftOf(*rig.engine, 4800);
        CHECK(rig.space->runs == 0);
    }
    // Two tracks into one bus: it gets the sum, each at its own amount.
    {
        SendRig rig;
        CHECK(rig.engine->addDrumTrack(3));
        rig.engine->setTrackEffect(3, 0, std::unique_ptr<Effect>(new SineSource));
        rig.send(0, 0.5f, 0);
        rig.send(0, 0.25f, 3);
        leftOf(*rig.engine, 4800);
        bool sum = true;
        for (int i = kSendGlide; i < 4800; ++i) sum = sum && rig.echo->fed[i] == plain[i] * 0.5f + plain[i] * 0.25f;
        CHECK(sum);
    }
    // A bus with no effect gives nothing back: the sound is not there twice.
    {
        std::unique_ptr<Engine> engine = sineEngine();
        engine->send(make(Command::SetSend, 0, 0, 0, 1.f));
        engine->send(make(Command::SetSend, 0, 1, 0, 1.f));
        const std::vector<float> out = leftOf(*engine, 4800);
        CHECK(std::equal(out.begin(), out.end(), plain.begin()) && !engine->busAwake(0) && !engine->busAwake(1));
    }
    // The buses join the mix BEFORE the master's slots: a master effect works on them too.
    {
        SendRig rig;
        rig.send(0, 1.f);
        std::unique_ptr<Effect> gain(new GainEffect);
        gain->setParam(0, 0.25f);
        rig.engine->setMasterEffect(1, std::move(gain));
        const std::vector<float> out = leftOf(*rig.engine, 4800);
        bool quarter = true;
        for (int i = kSendGlide; i < 4800; ++i) quarter = quarter && out[i] == (plain[i] + plain[i]) * 0.25f;
        CHECK(quarter);
    }
}

// A send is automated like any setting: lane 20 is ECHO's, lane 21 SPACE's.
static void testSendLanes() {
    CHECK(autoLaneOfSend(0) == 20 && autoLaneOfSend(1) == 21 && kAutoLanes == 26 && autoLaneOfEffect(2, 3) == 19);
    const int step = 6000;
    for (int bus = 0; bus < kBuses; ++bus) {
        SendRig rig;
        Probe* mine = bus == 0 ? rig.echo : rig.space;
        Probe* other = bus == 0 ? rig.space : rig.echo;
        rig.send(bus, 0.25f); // where the knob rests
        rig.engine->send(make(Command::SetAutomation, 0, autoLaneOfSend(bus), 4, 1.f));
        rig.engine->send(make(Command::SetAutomation, 0, autoLaneOfSend(bus), 8, 0.f));
        rig.engine->send(make(Command::Play, 0, 0, 1));
        leftOf(*rig.engine, 16 * step);
        const auto peakIn = [&](int from, int to) { return static_cast<double>(peakOf(std::vector<float>(mine->fed.begin() + from, mine->fed.begin() + to))) / kEngineSine; };
        CHECK(std::fabs(peakIn(2 * step, 4 * step) - 0.25) < 1e-3);                  // at rest
        CHECK(std::fabs(peakIn(4 * step + step / 2 + 300, 5 * step) - 1.0) < 1e-3);  // by the middle of step 5: full
        CHECK(std::fabs(peakIn(5 * step + step / 2 + 300, 8 * step) - 0.25) < 1e-3); // back to the knob
        CHECK(peakIn(8 * step + step / 2 + 300, 9 * step) == 0.0);                   // written as nothing: nothing
        CHECK(std::fabs(peakIn(10 * step, 16 * step) - 0.25) < 1e-3);
        // It glides there: no step in what the bus is given beyond the sine's own, with a margin for the eight moves.
        CHECK(largestJump(mine->fed) / sineStep(100.0, kEngineSine) < 1.5);
        CHECK(other->runs == 0);
        // Stopped part way through the automated step: back to the knob.
        leftOf(*rig.engine, 4 * step + step * 3 / 4);
        rig.engine->send(make(Command::Stop));
        leftOf(*rig.engine, 4800);
        CHECK(std::fabs(static_cast<double>(peakOf(std::vector<float>(mine->fed.end() - 960, mine->fed.end()))) / kEngineSine - 0.25) < 1e-3);
        // The knob moved while stopped: that is where it rests, and automation starts from there.
        rig.send(bus, 0.5f);
        leftOf(*rig.engine, 4800);
        CHECK(std::fabs(static_cast<double>(peakOf(std::vector<float>(mine->fed.end() - 960, mine->fed.end()))) / kEngineSine - 0.5) < 1e-3);
    }
    // The knob moved while automation is moving it: the knob wins, at once, for the rest of the step.
    {
        SendRig rig;
        rig.engine->send(make(Command::SetAutomation, 0, autoLaneOfSend(0), 4, 1.f));
        rig.engine->send(make(Command::Play, 0, 0, 1));
        leftOf(*rig.engine, 4 * step + step / 8); // an eighth of the way into the step whose glide takes half of it
        rig.send(0, 0.3f);
        leftOf(*rig.engine, step - step / 8);
        CHECK(std::fabs(static_cast<double>(peakOf(std::vector<float>(rig.echo->fed.end() - step / 2, rig.echo->fed.end()))) / kEngineSine - 0.3) < 1e-3);
    }
    // A send whose knob was never touched rests at nothing, and automation comes back to that.
    {
        SendRig rig;
        rig.engine->send(make(Command::SetAutomation, 0, autoLaneOfSend(0), 4, 1.f));
        rig.engine->send(make(Command::Play, 0, 0, 1));
        const std::vector<float> out = leftOf(*rig.engine, 8 * step);
        const std::vector<float> plain = leftOf(*sineEngine(), 8 * step);
        CHECK(std::fabs(peakOf(std::vector<float>(out.begin() + 4 * step + step / 2 + 300, out.begin() + 5 * step)) - 2.0 * kEngineSine) < 1e-3);
        CHECK(std::equal(out.begin() + 5 * step + step / 2 + 300, out.end(), plain.begin() + 5 * step + step / 2 + 300));
    }
    // The two spare lanes do nothing at all.
    {
        SendRig rig;
        rig.engine->send(make(Command::SetAutomation, 0, 22, 0, 1.f));
        rig.engine->send(make(Command::SetAutomation, 0, 23, 0, 1.f));
        rig.engine->send(make(Command::Play, 0, 0, 1));
        const std::vector<float> out = leftOf(*rig.engine, 2 * step);
        const std::vector<float> plain = leftOf(*sineEngine(), 2 * step);
        CHECK(out == plain && rig.echo->runs == 0 && rig.space->runs == 0);
    }
}

// A bus that has been sent nothing for longer than its tail is put to rest,
// and costs nothing until something is sent again.
static void testBusRests() {
    const int rest = static_cast<int>(kBusRestSeconds * 48000.f);
    CHECK(rest == 480000);
    // Never sent to: never run.
    {
        SendRig rig;
        leftOf(*rig.engine, 48000);
        CHECK(rig.echo->runs == 0 && rig.space->runs == 0 && !rig.engine->busAwake(0) && !rig.engine->busAwake(1));
    }
    for (int ring : {0, 96000}) {
        SendRig rig;
        rig.echo->ring = ring;
        rig.send(0, 1.f);
        leftOf(*rig.engine, 4800);
        CHECK(rig.engine->busAwake(0) && rig.echo->resets == 0);
        rig.engine->send(make(Command::SetTrackHeard, 0, 0)); // the track goes quiet: 240 frames, and then nothing is sent
        const std::size_t before = rig.echo->fed.size();
        leftOf(*rig.engine, 240 + ring + rest - 2000);
        CHECK(rig.engine->busAwake(0)); // still listening for its tail...
        const std::vector<float> last = leftOf(*rig.engine, 2000 + 64);
        CHECK(!rig.engine->busAwake(0)); // ...and now at rest
        const std::size_t ran = rig.echo->fed.size() - before;
        // It ran for its tail and the rest time after it, to the chunk.
        CHECK(ran >= static_cast<std::size_t>(ring + rest) && ran <= static_cast<std::size_t>(240 + ring + rest + 2 * kMaxBlock));
        CHECK(rig.echo->resets == 1); // cleared as it goes to rest, so it wakes clean
        const int runs = rig.echo->runs;
        const std::vector<float> resting = leftOf(*rig.engine, 48000);
        CHECK(rig.echo->runs == runs && peakOf(resting) == 0.f);
        // Something is sent again: it is awake from that chunk on.
        rig.engine->send(make(Command::SetTrackHeard, 0, 1));
        leftOf(*rig.engine, 4800);
        CHECK(rig.engine->busAwake(0) && rig.echo->fed.size() == before + ran + 4800 && rig.echo->resets == 1);
        // And a tail that keeps on sounding keeps it awake (it is the quiet that counts, not the time).
        rig.echo->ring = 3 * rest;
        rig.engine->send(make(Command::SetTrackHeard, 0, 0));
        leftOf(*rig.engine, 2 * rest);
        CHECK(rig.engine->busAwake(0));
    }
    // The quiet is counted from when it was last sent anything: sent to again half way, it starts over.
    {
        SendRig rig;
        rig.send(0, 1.f);
        leftOf(*rig.engine, 4800);
        rig.engine->send(make(Command::SetTrackHeard, 0, 0));
        leftOf(*rig.engine, rest * 3 / 4);
        rig.engine->send(make(Command::SetTrackHeard, 0, 1));
        leftOf(*rig.engine, 4800);
        rig.engine->send(make(Command::SetTrackHeard, 0, 0));
        leftOf(*rig.engine, rest * 3 / 4);
        CHECK(rig.engine->busAwake(0) && rig.echo->resets == 0);
        leftOf(*rig.engine, rest / 4 + 1000);
        CHECK(!rig.engine->busAwake(0) && rig.echo->resets == 1);
    }
    // A tail under the quiet line does not keep it awake; one just over it does.
    for (int loud = 0; loud < 2; ++loud) {
        SendRig rig;
        rig.echo->ring = 3 * rest;
        rig.echo->ringLevel = loud ? kBusQuiet * 1.01f : kBusQuiet * 0.99f;
        rig.send(0, 1.f);
        leftOf(*rig.engine, 4800);
        rig.engine->send(make(Command::SetTrackHeard, 0, 0));
        leftOf(*rig.engine, rest + 1000);
        CHECK(rig.engine->busAwake(0) == (loud == 1));
    }
    // An effect that has gone wrong (not a number) is not hidden by resting it.
    {
        SendRig rig;
        rig.echo->ring = 3 * rest;
        rig.echo->ringLevel = std::nanf("");
        rig.send(0, 1.f);
        leftOf(*rig.engine, 4800);
        rig.engine->send(make(Command::SetTrackHeard, 0, 0));
        leftOf(*rig.engine, rest + 1000);
        CHECK(rig.engine->busAwake(0));
    }
    // A send that is up on a track making no sound wakes nothing.
    {
        std::unique_ptr<Engine> engine(new Engine); // drums, and no hits
        Probe* probe = new Probe;
        engine->setBusEffect(0, std::unique_ptr<Effect>(probe));
        engine->send(make(Command::SetSend, 0, 0, 0, 1.f));
        leftOf(*engine, 4800);
        CHECK(probe->runs == 0 && !engine->busAwake(0));
    }
    // An effect changed on a bus at rest: no fade to run, and the old one is freed.
    {
        std::atomic<int> ran{0};
        std::unique_ptr<Engine> engine = sineEngine();
        const int before = Counted::alive.load();
        engine->setBusEffect(0, std::unique_ptr<Effect>(new Counted(&ran)));
        CHECK(engine->setEffect(kEchoBus, 0, EffectKind::Delay));
        const std::vector<float> out = leftOf(*engine, 4800);
        engine->collectGarbage();
        CHECK(ran.load() == 0 && Counted::alive.load() == before && !engine->busAwake(0));
        const std::vector<float> plain = leftOf(*sineEngine(), 4800);
        CHECK(out == plain);
    }
    // ...and the same when something is sent to it in that very moment: the old one never runs.
    {
        std::atomic<int> ran{0};
        std::unique_ptr<Engine> engine = sineEngine();
        const int before = Counted::alive.load();
        engine->setBusEffect(0, std::unique_ptr<Effect>(new Counted(&ran)));
        CHECK(engine->setEffect(kEchoBus, 0, EffectKind::Delay));
        engine->send(make(Command::SetSend, 0, 0, 0, 1.f));
        leftOf(*engine, 4800);
        engine->collectGarbage();
        CHECK(ran.load() == 0 && Counted::alive.load() == before && engine->busAwake(0));
    }
    // Panic clears the buses and puts them to rest.
    {
        SendRig rig;
        rig.echo->ring = 480000;
        rig.send(0, 1.f);
        leftOf(*rig.engine, 4800);
        rig.engine->send(make(Command::SetSend, 0, 0, 0, 0.f));
        rig.engine->send(make(Command::Panic, 0, 1));
        leftOf(*rig.engine, 4800);
        CHECK(rig.echo->resets == 1 && !rig.engine->busAwake(0));
        const int runs = rig.echo->runs;
        rig.engine->send(make(Command::Panic, 0, 0));
        leftOf(*rig.engine, 48000);
        CHECK(rig.echo->runs == runs);
    }
}

// The real effects on a bus, through the engine's own calls.
static void testBusEffectsInTheEngine() {
    const std::vector<float> plain = leftOf(*sineEngine(), 48000);
    // DELAY on ECHO, a sixteenth (6000 frames at 120): for the first 6000
    // frames nothing comes back, so the sound is there once and not twice.
    {
        std::unique_ptr<Engine> engine = sineEngine();
        CHECK(engine->setEffect(kEchoBus, 0, EffectKind::Delay));
        engine->send(make(Command::SetEffectParam, kEchoBus, 0, 0, 0.f));
        engine->send(make(Command::SetEffectParam, kEchoBus, 0, 1, 0.f)); // one echo
        engine->send(make(Command::SetEffectParam, kEchoBus, 0, 3, 0.5f)); // LEVEL
        leftOf(*engine, 4800); // (the 10 ms a new effect takes to come in)
        engine->send(make(Command::SetSend, 0, 0, 0, 1.f));
        const std::vector<float> out = leftOf(*engine, 12000);
        CHECK(std::equal(out.begin(), out.begin() + 6000, plain.begin() + 4800));
        // Then the echo: the track, 6000 frames late, at LEVEL. (100 Hz: 6000 frames is 12.5 cycles, so it comes back upside down.)
        bool echo = true;
        for (int i = 6000 + kSendGlide; i < 12000; ++i) echo = echo && std::fabs(out[i] - (plain[4800 + i] + 0.5f * plain[4800 + i - 6000])) < 1e-6f;
        CHECK(echo && std::fabs(peakOf(std::vector<float>(out.begin() + 7000, out.end())) - kEngineSine * 0.5) < 1e-3);
        // The tempo reaches it: at 60 the sixteenth is 12000 frames.
        engine->send(make(Command::SetTempo, 0, 0, 0, 60.f));
        engine->send(make(Command::SetSend, 0, 0, 0, 0.f));
        engine->send(make(Command::SetTrackHeard, 0, 0));
        const std::vector<float> tail = leftOf(*engine, 24000);
        CHECK(peakOf(std::vector<float>(tail.begin() + 6000, tail.begin() + 11900)) > 0.1f); // still echoing what it was sent
        CHECK(peakOf(std::vector<float>(tail.begin() + 12300, tail.end())) < 1e-6f);        // and 12000 after the send shut, nothing
    }
    // An effect put on a bus starts with its LEVEL at full: the echo comes back as loud as what was sent.
    {
        CHECK(effectDefault(EffectKind::Delay, 3) == 0.35f && effectDefault(EffectKind::Delay, 3, true) == 1.f && effectDefault(EffectKind::Reverb, 2, true) == 1.f);
        CHECK(effectDefault(EffectKind::Delay, 1, true) == 0.45f && effectDefault(EffectKind::Delay, 0, true) == 0.5f && effectDefault(EffectKind::Filter, 3, true) == 1.f);
        CHECK(effectDefault(EffectKind::Delay, 4, true) == 0.f && effectDefault(EffectKind::Delay, -1) == 0.f && effectDefault(EffectKind::Reverb, 3, true) == 0.f && effectDefault(EffectKind::None, 0, true) == 0.f);
        std::unique_ptr<Engine> engine = sineEngine();
        CHECK(engine->setEffect(kEchoBus, 0, EffectKind::Delay)); // a quarter note: 24000 frames
        engine->send(make(Command::SetSend, 0, 0, 0, 0.5f));
        const std::vector<float> out = leftOf(*engine, 48000);
        bool echo = true;
        for (int i = 24000 + kSendGlide; i < 47000; ++i) echo = echo && std::fabs(out[i] - (plain[i] + 0.5f * plain[i - 24000])) < 1e-6f;
        CHECK(echo && std::equal(out.begin(), out.begin() + 24000, plain.begin()));
    }
    // Its LEVEL at nothing: nothing comes back.
    {
        std::unique_ptr<Engine> engine = sineEngine();
        CHECK(engine->setEffect(kEchoBus, 0, EffectKind::Delay) && engine->setEffect(kSpaceBus, 0, EffectKind::Reverb));
        engine->send(make(Command::SetEffectParam, kEchoBus, 0, 3, 0.f));
        engine->send(make(Command::SetEffectParam, kSpaceBus, 0, 2, 0.f));
        engine->send(make(Command::SetSend, 0, 0, 0, 1.f));
        engine->send(make(Command::SetSend, 0, 1, 0, 1.f));
        const std::vector<float> out = leftOf(*engine, 48000);
        CHECK(out == plain && engine->busAwake(0) && engine->busAwake(1));
        // A bus has one slot; a setting for another is not for the master or a track by mistake.
        engine->send(make(Command::SetEffectParam, kEchoBus, 1, 3, 1.f));
        engine->send(make(Command::SetEffectParam, kSpaceBus - 1, 0, 2, 1.f));
        CHECK(!engine->setEffect(kEchoBus, 1, EffectKind::Reverb) && !engine->setEffect(kSpaceBus, -1, EffectKind::Reverb) && !engine->setEffect(kSpaceBus - 1, 0, EffectKind::Reverb));
        const std::vector<float> still = leftOf(*engine, 4800), longer = leftOf(*sineEngine(), 48000 + 4800);
        CHECK(std::equal(still.begin(), still.end(), longer.begin() + 48000));
    }
    // REVERB on SPACE: the room comes back, the sound is not doubled at the front.
    {
        std::unique_ptr<Engine> engine = sineEngine();
        CHECK(engine->setEffect(kSpaceBus, 0, EffectKind::Reverb));
        engine->send(make(Command::SetEffectParam, kSpaceBus, 0, 2, 1.f));
        leftOf(*engine, 4800);
        engine->send(make(Command::SetSend, 0, 1, 0, 1.f));
        const std::vector<float> out = leftOf(*engine, 48000);
        CHECK(std::equal(out.begin(), out.begin() + 90, plain.begin() + 4800)); // its gap is 1.9 ms at SIZE 60% (92 samples; 29 ms until 2026-12-01)
        // (Against the plain sound of the same moment: 4800 frames on, so a longer run of it. This once
        // read `plain` 4800 floats past its end.)
        const std::vector<float> longer = leftOf(*sineEngine(), 4800 + 48000);
        CHECK(std::equal(plain.begin(), plain.end(), longer.begin()));
        double differs = 0.0;
        for (int i = 24000; i < 48000; ++i) differs = std::fmax(differs, std::fabs(static_cast<double>(out[i]) - longer.at(4800 + i)));
        CHECK(differs > 0.05);
    }
    // An effect put on a bus that is sounding fades in and out like any other: no click.
    {
        SendRig rig;
        rig.send(0, 1.f);
        std::vector<float> all = leftOf(*rig.engine, 48000);
        CHECK(rig.engine->setEffect(kEchoBus, 0, EffectKind::None)); // the probe (which gave the sound back whole) goes
        std::vector<float> after = leftOf(*rig.engine, 2400);
        all.insert(all.end(), after.begin(), after.end());
        CHECK(largestJump(all, 48000 - 2, 48000 + 2400) / sineStep(100.0, kEngineSine * 2.0) < 1.05);
        // Part way through the fade it is part way; after it, the bus gives nothing (it holds no effect).
        CHECK(std::fabs(peakOf(std::vector<float>(all.begin() + 48000 + kFade, all.end())) - kEngineSine) < 1e-3);
        CHECK(peakOf(std::vector<float>(all.begin() + 48000 + 100, all.begin() + 48000 + 340)) > kEngineSine * 1.3);
        // And in again, from nothing.
        CHECK(rig.engine->setEffect(kEchoBus, 0, EffectKind::Delay));
        rig.engine->send(make(Command::SetEffectParam, kEchoBus, 0, 0, 0.f));
        after = leftOf(*rig.engine, 12000);
        CHECK(largestJump(after) / sineStep(100.0, kEngineSine * 1.35) < 1.05);
        rig.engine->collectGarbage();
    }
    // The setup call tells the effect where it is; an effect put there by setEffect is told too.
    {
        std::unique_ptr<Engine> engine(new Engine);
        Probe* probe = new Probe;
        engine->setBusEffect(1, std::unique_ptr<Effect>(probe));
        CHECK(probe->onBus == 1);
        engine->send(make(Command::SetEffectParam, kSpaceBus, 0, 2, 0.4f));
        engine->send(make(Command::SetTempo, 0, 0, 0, 90.f));
        leftOf(*engine, 64);
        CHECK(probe->lastIndex == 2 && probe->lastParam == 0.4f && probe->tempo == 90.f);
        engine->setBusEffect(2, std::unique_ptr<Effect>(new Probe)); // no such bus: freed, nothing put anywhere
        engine->setBusEffect(-1, std::unique_ptr<Effect>(new Probe));
        engine->prepare(48000.f);
        CHECK(probe->resets == 1);
    }
}

// The FX screen trying an effect (A held on a slot's line): the slot's automation is held, so the pattern does
// not move the effect being tried; let go, it moves it again from the next step. Only that slot's.
static void testHeldAutomation() {
    std::unique_ptr<Engine> engine = sineEngine();
    Probe* first = new Probe;
    Probe* second = new Probe;
    engine->setTrackEffect(0, 0, std::unique_ptr<Effect>(first));
    engine->setTrackEffect(0, 1, std::unique_ptr<Effect>(second));
    engine->send(make(Command::SetEffectParam, 0, 0, 2, 0.3f));
    engine->send(make(Command::SetEffectParam, 0, 1, 2, 0.3f));
    for (int step = 0; step < kSteps; ++step) {
        engine->send(make(Command::SetAutomation, 0, autoLaneOfEffect(0, 2), step, step % 2 ? 0.9f : 0.7f));
        engine->send(make(Command::SetAutomation, 0, autoLaneOfEffect(1, 2), step, step % 2 ? 0.9f : 0.7f));
    }
    engine->send(make(Command::HoldEffectAutomation, 0, 1, 1));
    engine->send(make(Command::Play, 0, 0, 1));
    leftOf(*engine, 4 * 6000);
    CHECK(first->lastIndex == 2 && first->lastParam > 0.6f);                       // moved by its lanes
    CHECK(second->lastIndex == 2 && second->lastParam == 0.3f);                    // held: where its knob is
    engine->send(make(Command::Stop));
    leftOf(*engine, 64);
    CHECK(second->lastParam == 0.3f && first->lastParam == 0.3f);                  // stopped: back to the knob (the held one never left it)
    engine->send(make(Command::HoldEffectAutomation, 0, 5, 0));                    // no such slot: nothing
    engine->send(make(Command::HoldEffectAutomation, kMasterTrack, 1, 0));
    engine->send(make(Command::HoldEffectAutomation, 0, 1, 0));
    engine->send(make(Command::Play, 0, 0, 1));
    leftOf(*engine, 4 * 6000);
    CHECK(second->lastIndex == 2 && second->lastParam > 0.6f);                     // let go: its lanes move it again
    engine->send(make(Command::HoldEffectAutomation, 0, 1, 1));                    // held while it plays: it stays where it got to
    leftOf(*engine, 64);
    const float stayed = second->lastParam;
    leftOf(*engine, 4 * 6000);
    CHECK(second->lastParam == stayed && first->lastParam > 0.6f);
    engine->send(make(Command::Stop));
    leftOf(*engine, 64);
    CHECK(second->lastParam == stayed && first->lastParam == 0.3f); // stopped while held: left where it is
    // Held in the middle of a glide (step 1: 0.7 to 0.9 over half a step): it stops where it got to.
    engine->send(make(Command::HoldEffectAutomation, 0, 1, 0));
    engine->send(make(Command::Play, 0, 0, 1));
    leftOf(*engine, 6000 + 1000);
    engine->send(make(Command::HoldEffectAutomation, 0, 1, 1));
    leftOf(*engine, 64);
    const float midway = second->lastParam;
    leftOf(*engine, 3000);
    CHECK(midway > 0.7f && midway < 0.9f && second->lastParam == midway);
    if (!(midway > 0.7f && midway < 0.9f && second->lastParam == midway)) std::printf("    held mid-glide at %.4f, then %.4f\n", static_cast<double>(midway), static_cast<double>(second->lastParam));
    engine->send(make(Command::Stop));
    leftOf(*engine, 64);
}

// Tracks have a third slot: it runs after the second, and lanes 16 to 19 are its settings.
static void testThirdSlot() {
    CHECK(kTrackSlots == 3 && kMasterSlots == 2 && slotsOf(0) == 3 && slotsOf(kMasterTrack) == 2 && slotsOf(kEchoBus) == 1 && slotsOf(kSpaceBus) == 1);
    CHECK(slotsOf(kNumTracks) == 0 && slotsOf(kSpaceBus - 1) == 0 && busTrack(0) == kEchoBus && busTrack(1) == kSpaceBus);
    CHECK(busOfTrack(kEchoBus) == 0 && busOfTrack(kSpaceBus) == 1 && busOfTrack(kMasterTrack) == -1 && busOfTrack(0) == -1);
    const std::vector<float> plain = leftOf(*sineEngine(), 9600);
    {
        std::unique_ptr<Engine> engine = sineEngine();
        Probe* second = new Probe;
        Probe* third = new Probe;
        second->gain = 0.5f;
        third->gain = 0.25f;
        engine->setTrackEffect(0, 1, std::unique_ptr<Effect>(second));
        engine->setTrackEffect(0, 2, std::unique_ptr<Effect>(third));
        engine->setTrackEffect(0, 3, std::unique_ptr<Effect>(new Probe)); // no such slot: freed
        const std::vector<float> out = leftOf(*engine, 4800);
        bool series = true;
        for (int i = 1; i < 4800; ++i) series = series && third->fed[i] == second->fed[i] * 0.5f && out[i] == third->fed[i] * 0.25f * 0.65f;
        CHECK(series && second->onBus == -1);
        // Its settings by command and by automation (lane 8 + 2 * 4 + setting).
        engine->send(make(Command::SetEffectParam, 0, 2, 1, 0.3f));
        leftOf(*engine, 64);
        CHECK(third->lastIndex == 1 && third->lastParam == 0.3f && second->lastIndex == -1);
        engine->send(make(Command::SetAutomation, 0, autoLaneOfEffect(2, 3), 1, 0.9f));
        engine->send(make(Command::Play, 0, 0, 1));
        leftOf(*engine, 2 * 6000);
        CHECK(third->lastIndex == 3 && third->lastParam == 0.9f && second->lastIndex == -1);
        engine->send(make(Command::Stop));
        leftOf(*engine, 64);
        CHECK(third->lastIndex == 3); // (its knob for that setting was never said: it stays)
    }
    // A real effect in it, by the usual call, and out again.
    {
        std::unique_ptr<Engine> engine = sineEngine();
        CHECK(engine->setEffect(0, 2, EffectKind::Crush));
        const std::vector<float> crushed = leftOf(*engine, 9600);
        CHECK(!std::equal(crushed.begin() + 4800, crushed.end(), plain.begin() + 4800));
        CHECK(engine->setEffect(0, 2, EffectKind::None));
        leftOf(*engine, 4800);
        const std::vector<float> clean = leftOf(*engine, 4800), same = leftOf(*sineEngine(), 9600 + 9600);
        CHECK(std::equal(clean.begin(), clean.end(), same.end() - 4800));
        engine->collectGarbage();
    }
}

// A song with everything this step added: sends from every track, one
// automated, real effects on both buses, a third slot, a mute and a change of
// bus effect part way. The same to the last bit however many helpers share
// the tracks out, and the same twice from fresh.
static std::vector<float> sendSong(int helpers, bool sends = true) {
    std::unique_ptr<Engine> engine(new Engine);
    engine->useWorkers(helpers);
    for (int s = 0; s < kSteps; s += 2) engine->send(make(Command::SetStep, 0, s % 4 == 0 ? 0 : 6, s, 0.9f));
    const SynthKind kinds[3] = {SynthKind::Phazed, SynthKind::Fm6, SynthKind::Jx3p};
    for (int t = 1; t <= 3; ++t) {
        CHECK(engine->addSynthTrack(t, kinds[t - 1]));
        for (int n = 0; n < 4; ++n) {
            Command note = make(Command::SetNote, t, n, n * 4 + (t % 3), 0.7f);
            note.c = 40 + 5 * t + 3 * n;
            note.d = 3;
            engine->send(note);
        }
    }
    CHECK(engine->setEffect(kEchoBus, 0, EffectKind::Delay) && engine->setEffect(kSpaceBus, 0, EffectKind::Reverb));
    engine->send(make(Command::SetEffectParam, kEchoBus, 0, 3, 0.8f));
    engine->send(make(Command::SetEffectParam, kSpaceBus, 0, 2, 0.7f));
    CHECK(engine->setEffect(0, 2, EffectKind::Crush) && engine->setEffect(2, 2, EffectKind::Filter) && engine->setEffect(kMasterTrack, 1, EffectKind::Drive));
    if (sends) {
        for (int t = 0; t < 4; ++t) {
            engine->send(make(Command::SetSend, t, 0, 0, 0.2f + 0.2f * static_cast<float>(t)));
            engine->send(make(Command::SetSend, t, 1, 0, 0.9f - 0.2f * static_cast<float>(t)));
        }
        for (int s = 0; s < kSteps; s += 4) engine->send(make(Command::SetAutomation, 1, autoLaneOfSend(0), s, s % 8 == 0 ? 1.f : 0.f));
        for (int s = 2; s < kSteps; s += 4) engine->send(make(Command::SetAutomation, 0, autoLaneOfSend(1), s, 0.1f));
    }
    engine->send(make(Command::SetAutomation, 2, autoLaneOfEffect(2, 0), 4, 0.3f));
    std::vector<float> all(2 * 1024);
    engine->render(all.data(), 1024);
    engine->send(make(Command::Play, 0, 0, 1));
    int round = 0;
    for (int done = 0, size = 37; done < 3 * 16 * 6000; done += size, size = size % 301 + 64, ++round) {
        if (round == 300) engine->send(make(Command::SetTrackHeard, 3, 0));
        if (round == 500) CHECK(engine->setEffect(kEchoBus, 0, EffectKind::None));
        if (round == 501) CHECK(engine->setEffect(kEchoBus, 0, EffectKind::Delay)); // inside the last one's fade
        if (round == 700) engine->send(make(Command::SetTrackHeard, 3, 1));
        std::vector<float> got(static_cast<std::size_t>(2 * size), 99.f);
        engine->render(got.data(), size);
        all.insert(all.end(), got.begin(), got.end());
        engine->collectGarbage();
    }
    all.push_back(engine->busAwake(0) ? 1.f : 0.f);
    all.push_back(engine->busAwake(1) ? 1.f : 0.f);
    return all;
}

static void testSendsOnAnyHelperCount() {
    const std::vector<float> alone = sendSong(0);
    CHECK(peakOf(alone) > 0.1f && alone.size() > 500000 && alone[alone.size() - 1] == 1.f && alone[alone.size() - 2] == 1.f);
    for (float v : alone) {
        if (v != v || v == 99.f) {
            CHECK(!"a sample that is not a number, or was never written");
            break;
        }
    }
    CHECK(sendSong(0) == alone); // twice from fresh
    for (int helpers : {1, 2, 3}) CHECK(sendSong(helpers) == alone);
    // The sends are heard (it is not the same song without them), and without them the buses rest.
    const std::vector<float> dry = sendSong(0, false);
    CHECK(dry != alone && dry[dry.size() - 1] == 0.f && dry[dry.size() - 2] == 0.f);
    double apart = 0.0;
    for (std::size_t i = 0; i + 2 < alone.size(); ++i) apart += (static_cast<double>(alone[i]) - dry[i]) * (static_cast<double>(alone[i]) - dry[i]);
    CHECK(std::sqrt(apart / static_cast<double>(alone.size())) > 0.01);
}

// FAMILIES AND TYPES (owner, 2026-11-13): what a player picks from is seven families, each with a TYPE: FILTER (FILTER),
// DRIVE (DRIVE, SATURATE), CRUSH (CRUSH), MOD (CHORUS), DELAY (CLEAN, TAPE, PING), REVERB (ROOM, HALL, SPRING, PLATE),
// LEVEL (COMP, DUCK). Underneath each type is the effect it always was.
static void testFamiliesAndTypes() {
    const EffectKind N = EffectKind::None, D = EffectKind::Delay, T = EffectKind::Tape, R = EffectKind::Reverb, H = EffectKind::Hall;
    // Nothing moved underneath: the numbers and the song-file words of every effect, as they shipped.
    static const char* const words[kEffectKinds] = {"", "filter", "drive", "delay", "reverb", "crush", "tape", "hall", "chorus", "comp", "saturate", "duck", "ping", "spring", "plate", "comb", "vowel", "eq", "fold", "fuzz", "ring", "wear", "limiter", "snap", "flanger", "ensemble", "phaser", "tremolo", "dub", "reverse", "stutter", "bloom", "shimmer", "wah", "pitch", "band", "mastercomp", "involution", "resonator", "cross"};
    static const char* const names[kEffectKinds] = {"NONE", "FILTER", "DRIVE", "DELAY", "REVERB", "CRUSH", "TAPE", "HALL", "CHORUS", "COMP", "SATURATE", "DUCK", "PING", "SPRING", "PLATE", "COMB", "VOWEL", "EQ", "FOLD", "FUZZ", "RING", "WEAR", "LIMITER", "SNAP", "FLANGER", "ENSEMBLE", "PHASER", "TREMOLO", "DUB", "REVERSE", "STUTTER", "BLOOM", "SHIMMER", "WAH", "PITCH", "BAND", "MASTER", "LIQUID", "RESONATOR", "CROSS"};
    CHECK(kEffectKinds == 40);
    for (int k = 0; k < kEffectKinds; ++k) {
        const EffectKind kind = static_cast<EffectKind>(k);
        CHECK(std::string(effectInfo(kind).word) == words[k] && std::string(effectInfo(kind).name) == names[k]);
        if (k > 0) CHECK(effectFromWord(words[k]) == kind);
    }
    // Every old kind in its family, as its type, in the families' order.
    struct Row { EffectKind kind; const char* family; const char* type; const char* shown; int types, index; EffectFamily id; };
    static const Row rows[] = {
        {EffectKind::Filter, "FILTER", "FILTER", "", 7, 0, EffectFamily::Filter},
        {EffectKind::Comb, "FILTER", "COMB", "COMB", 7, 1, EffectFamily::Filter},
        {EffectKind::Resonator, "FILTER", "RESONATOR", "RESONATOR", 7, 2, EffectFamily::Filter},
        {EffectKind::Vowel, "FILTER", "VOWEL", "VOWEL", 7, 3, EffectFamily::Filter},
        {EffectKind::Eq, "FILTER", "EQ", "EQ", 7, 4, EffectFamily::Filter},
        {EffectKind::Band, "FILTER", "BAND", "BAND", 7, 5, EffectFamily::Filter},
        {EffectKind::Wah, "FILTER", "WAH", "WAH", 7, 6, EffectFamily::Filter},
        {EffectKind::Drive, "DRIVE", "DRIVE", "", 4, 0, EffectFamily::Drive},
        {EffectKind::Saturate, "DRIVE", "SATURATE", "SATURATE", 4, 1, EffectFamily::Drive},
        {EffectKind::Fold, "DRIVE", "FOLD", "FOLD", 4, 2, EffectFamily::Drive},
        {EffectKind::Fuzz, "DRIVE", "FUZZ", "FUZZ", 4, 3, EffectFamily::Drive},
        {EffectKind::Crush, "CRUSH", "CRUSH", "", 4, 0, EffectFamily::Crush},
        {EffectKind::Ring, "CRUSH", "RING", "RING", 4, 1, EffectFamily::Crush},
        {EffectKind::Cross, "CRUSH", "CROSS", "CROSS", 4, 2, EffectFamily::Crush},
        {EffectKind::Wear, "CRUSH", "WEAR", "WEAR", 4, 3, EffectFamily::Crush},
        {EffectKind::Chorus, "MOD", "CHORUS", "CHORUS", 6, 0, EffectFamily::Mod},
        {EffectKind::Flanger, "MOD", "FLANGER", "FLANGER", 6, 1, EffectFamily::Mod},
        {EffectKind::Ensemble, "MOD", "ENSEMBLE", "ENSEMBLE", 6, 2, EffectFamily::Mod},
        {EffectKind::Phaser, "MOD", "PHASER", "PHASER", 6, 3, EffectFamily::Mod},
        {EffectKind::Tremolo, "MOD", "TREMOLO", "TREMOLO", 6, 4, EffectFamily::Mod},
        {EffectKind::Pitch, "MOD", "PITCH", "PITCH", 6, 5, EffectFamily::Mod},
        {D, "DELAY", "CLEAN", "CLEAN", 6, 0, EffectFamily::Delay},
        {T, "DELAY", "TAPE", "TAPE", 6, 1, EffectFamily::Delay},
        {EffectKind::Ping, "DELAY", "PING", "PING", 6, 2, EffectFamily::Delay},
        {EffectKind::Dub, "DELAY", "DUB", "DUB", 6, 3, EffectFamily::Delay},
        {EffectKind::Reverse, "DELAY", "REVERSE", "REVERSE", 6, 4, EffectFamily::Delay},
        {EffectKind::Stutter, "DELAY", "STUTTER", "STUTTER", 6, 5, EffectFamily::Delay},
        {R, "REVERB", "ROOM", "ROOM", 6, 0, EffectFamily::Reverb},
        {H, "REVERB", "HALL", "HALL", 6, 1, EffectFamily::Reverb},
        {EffectKind::Spring, "REVERB", "SPRING", "SPRING", 6, 2, EffectFamily::Reverb},
        {EffectKind::Plate, "REVERB", "PLATE", "PLATE", 6, 3, EffectFamily::Reverb},
        {EffectKind::Bloom, "REVERB", "BLOOM", "BLOOM", 6, 4, EffectFamily::Reverb},
        {EffectKind::Shimmer, "REVERB", "SHIMMER", "SHIMMER", 6, 5, EffectFamily::Reverb},
        {EffectKind::Comp, "LEVEL", "COMP", "COMP", 5, 0, EffectFamily::Level},
        {EffectKind::Duck, "LEVEL", "DUCK", "DUCK", 5, 1, EffectFamily::Level},
        {EffectKind::Limiter, "LEVEL", "LIMITER", "LIMITER", 5, 2, EffectFamily::Level},
        {EffectKind::Snap, "LEVEL", "SNAP", "SNAP", 5, 3, EffectFamily::Level},
        {EffectKind::Master, "LEVEL", "MASTER", "MASTER", 5, 4, EffectFamily::Level},
    };
    // (Less NONE and INVOLUTION, phone only and not in the list unless offered: its place is held below.)
    CHECK(static_cast<int>(sizeof rows / sizeof rows[0]) == kEffectKinds - 2);
    for (int i = 0; i < kEffectKinds - 2; ++i) {
        const Row& row = rows[i];
        CHECK(effectInfo(row.kind).family == row.id && std::string(effectFamily(row.kind)) == row.family && std::string(effectFamilyName(row.id)) == row.family);
        CHECK(std::string(effectTypeName(row.kind)) == row.type && std::string(effectTypeShown(row.kind)) == row.shown);
        CHECK(effectTypes(row.kind) == row.types && effectTypeIndex(row.kind) == row.index && effectTypeAt(row.kind, row.index) == row.kind);
        CHECK(effectPlace(row.kind) == i + 1); // the whole list, in this order
        CHECK(effectFamilyNamesTypes(row.kind) == (row.types > 1 || row.shown[0] != 0)); // CRUSH says its words
    }
    CHECK(!effectFamilyNamesTypes(N) && !effectFamilyNamesTypes(static_cast<EffectKind>(77)));
    // Stepping the TYPE within each family: the types in order, ends that stop (None off either end).
    for (const Row& row : rows) {
        CHECK(effectTypeAt(row.kind, -1) == N && effectTypeAt(row.kind, row.types) == N);
        for (int t = 0; t < row.types; ++t) CHECK(effectTypeAt(row.kind, t) == rows[&row - rows - row.index + t].kind);
    }
    CHECK(effectTypeAt(D, 1) == T && effectTypeAt(T, 2) == EffectKind::Ping && effectTypeAt(H, 3) == EffectKind::Plate && effectTypeAt(EffectKind::Duck, 0) == EffectKind::Comp);
    CHECK(effectTypeAt(EffectKind::Saturate, 0) == EffectKind::Drive && effectTypeAt(EffectKind::Drive, 1) == EffectKind::Saturate);
    // Every effect is a type of a family; a family's types are side by side, one bus.
    int families = 1; // NONE's
    for (int k = 1; k < kEffectKinds; ++k) {
        const EffectKind kind = static_cast<EffectKind>(k);
        const EffectInfo& info = effectInfo(kind);
        if (info.phoneOnly) continue; // (held below, offered)
        CHECK(info.family != EffectFamily::None && effectTypeName(kind)[0] != 0);
        const int types = effectTypes(kind), at = effectTypeIndex(kind);
        CHECK(types >= 1 && at >= 0 && at < types && effectTypeAt(kind, at) == kind);
        for (int t = 0; t < types; ++t) {
            const EffectKind other = effectTypeAt(kind, t);
            CHECK(other != N && std::string(effectFamily(other)) == effectFamily(kind) && effectPlace(other) == effectPlace(kind) - at + t);
            CHECK(effectInfo(other).family == info.family && effectBus(other) == effectBus(kind)); // one family, one bus
            CHECK(effectTypes(other) == types && effectTypeIndex(other) == t);
            for (int u = 0; u < t; ++u) CHECK(std::string(effectTypeName(other)) != effectTypeName(effectTypeAt(kind, u)));
        }
        families += at == 0 ? 1 : 0;
        // In the list a player picks from: a family once, at its first type.
        const int place = familyPlace(kind);
        CHECK(place >= 1 && place < familyListSize() && familyAt(place) == effectTypeAt(kind, 0));
        CHECK(place == static_cast<int>(info.family)); // the families in EffectFamily's order
        // A few plain words for it: its first type's.
        char says[64] = "?";
        effectFamilySays(kind, says, sizeof says);
        CHECK(says[0] != 0 && std::string(says) == effectInfo(effectTypeAt(kind, 0)).says);
    }
    CHECK(effectTypes(N) == 1 && effectTypeAt(N, 0) == N && effectTypeIndex(N) == 0 && effectTypeName(N)[0] == 0 && effectTypeShown(N)[0] == 0 && std::string(effectFamily(N)) == "NONE");
    const EffectKind bad = static_cast<EffectKind>(77);
    CHECK(effectTypes(bad) == 1 && effectTypeAt(bad, 0) == N && effectTypeIndex(bad) == 0 && familyPlace(bad) == 0 && effectTypeName(bad)[0] == 0);
    // The list of families: EMPTY and the seven, in the owner's order.
    static const EffectKind list[] = {N, EffectKind::Filter, EffectKind::Drive, EffectKind::Crush, EffectKind::Chorus, D, R, EffectKind::Comp};
    CHECK(familyListSize() == 8 && families == 8 && static_cast<int>(EffectFamily::Count) == 8);
    for (int i = 0; i < 8; ++i) CHECK(familyAt(i) == list[i] && familyPlace(list[i]) == i);
    for (int i = 1; i < 8; ++i) CHECK(effectInfo(familyAt(i)).family == static_cast<EffectFamily>(i));
    CHECK(familyAt(-1) == N && familyAt(8) == N && familyPlace(T) == 5 && familyPlace(H) == 6 && familyPlace(EffectKind::Saturate) == 2 && familyPlace(EffectKind::Duck) == 7 && familyPlace(N) == 0);
    // A bus's own list: NONE and the one family it may hold.
    CHECK(familyListSize(0) == 2 && familyAt(0, 0) == N && familyAt(1, 0) == D && familyAt(2, 0) == N && familyAt(-1, 0) == N);
    CHECK(familyListSize(1) == 2 && familyAt(0, 1) == N && familyAt(1, 1) == R && familyAt(2, 1) == N);
    CHECK(familyPlace(D, 0) == 1 && familyPlace(T, 0) == 1 && familyPlace(R, 0) == 0 && familyPlace(H, 0) == 0 && familyPlace(EffectKind::Filter, 0) == 0 && familyPlace(N, 0) == 0);
    CHECK(familyPlace(R, 1) == 1 && familyPlace(H, 1) == 1 && familyPlace(D, 1) == 0 && familyPlace(T, 1) == 0 && familyPlace(EffectKind::Crush, 1) == 0);
    CHECK(familyListSize(2) == 8 && familyListSize(-5) == 8 && familyAt(6, 7) == R); // no such bus: the whole list
    // Only a DELAY goes on ECHO and only a REVERB on SPACE, every type of each.
    for (int k = 1; k < kEffectKinds; ++k) {
        const EffectFamily family = effectInfo(static_cast<EffectKind>(k)).family;
        CHECK(effectBus(static_cast<EffectKind>(k)) == (family == EffectFamily::Delay ? 0 : (family == EffectFamily::Reverb ? 1 : -1)));
    }
    const auto says = [](EffectKind kind) {
        char text[64] = "?";
        effectFamilySays(kind, text, sizeof text);
        return std::string(text);
    };
    CHECK(says(D) == "echoes" && says(EffectKind::Ping) == says(D) && says(R) == "space" && says(EffectKind::Plate) == says(R));
    CHECK(says(EffectKind::Crush) == "fewer bits" && says(N) == "nothing here" && says(bad) == "nothing here" && says(EffectKind::Duck) == "evens loud and quiet");
    CHECK(says(EffectKind::Filter) == "low, band, high, DJ" && says(EffectKind::Saturate) == "hard edge");
    char tiny[4] = "zzz";
    effectFamilySays(D, tiny, sizeof tiny);
    CHECK(std::string(tiny) == "ech");
    effectFamilySays(D, nullptr, 8);
    effectFamilySays(D, tiny, 0);
    // A PHONE-ONLY kind, offered (phone_only.hpp): INVOLUTION is FILTER's eighth type, after WAH; not offered,
    // FILTER has its seven and nothing else moves.
    CHECK(effectTypes(EffectKind::Filter) == 7 && effectPlace(EffectKind::Involution) == 0);
    setOfferPhoneOnly(true);
    CHECK(effectTypes(EffectKind::Filter) == 8 && effectTypeIndex(EffectKind::Involution) == 7 && effectTypeAt(EffectKind::Wah, 7) == EffectKind::Involution);
    CHECK(effectPlace(EffectKind::Involution) == effectPlace(EffectKind::Wah) + 1 && effectPlace(EffectKind::Drive) == effectPlace(EffectKind::Involution) + 1);
    CHECK(std::string(effectFamily(EffectKind::Involution)) == "FILTER" && std::string(effectTypeShown(EffectKind::Involution)) == "LIQUID" && familyPlace(EffectKind::Involution) == 1);
    CHECK(familyListSize() == 8 && effectBus(EffectKind::Involution) == -1);
    setOfferPhoneOnly(false);
    CHECK(effectTypes(EffectKind::Filter) == 7);
}

// CHANGING TYPE keeps what the two types share by name, as values that READ the same.
static void testTypeChangeCarriesSettings() {
    const EffectKind D = EffectKind::Delay, T = EffectKind::Tape, R = EffectKind::Reverb, H = EffectKind::Hall;
    // What is carried from what, today.
    CHECK(effectCarryFrom(D, T, 0) == 0 && effectCarryFrom(D, T, 1) == 1 && effectCarryFrom(D, T, 2) == -1 && effectCarryFrom(D, T, 3) == 3); // TIME, FEEDBACK, (AGE), MIX
    CHECK(effectCarryFrom(T, D, 0) == 0 && effectCarryFrom(T, D, 1) == 1 && effectCarryFrom(T, D, 2) == -1 && effectCarryFrom(T, D, 3) == 3); // (TONE)
    CHECK(effectCarryFrom(R, H, 0) == 0 && effectCarryFrom(R, H, 1) == -1 && effectCarryFrom(R, H, 2) == -1 && effectCarryFrom(R, H, 3) == 2); // SIZE, (DECAY), (TONE), MIX
    CHECK(effectCarryFrom(H, R, 0) == 0 && effectCarryFrom(H, R, 1) == -1 && effectCarryFrom(H, R, 2) == 3 && effectCarryFrom(H, R, 3) == -1);  // SIZE, (DAMPING), MIX
    CHECK(effectCarryFrom(D, T, -1) == -1 && effectCarryFrom(D, T, 4) == -1 && effectCarryFrom(EffectKind::None, T, 0) == -1 && effectCarryFrom(D, EffectKind::None, 0) == -1);
    CHECK(effectCarryFrom(H, EffectKind::Delay, 2) == 2); // by name alone: HALL's TONE and DELAY's
    // PLATE: PRE, DECAY, TONE, MIX. From HALL it keeps DECAY, TONE and MIX (the same scales: untouched, to the bit); from ROOM, MIX.
    {
        const EffectKind P = EffectKind::Plate;
        CHECK(effectCarryFrom(H, P, 0) == -1 && effectCarryFrom(H, P, 1) == 1 && effectCarryFrom(H, P, 2) == 2 && effectCarryFrom(H, P, 3) == 3);
        CHECK(effectCarryFrom(P, H, 0) == -1 && effectCarryFrom(P, H, 1) == 1 && effectCarryFrom(P, H, 2) == 2 && effectCarryFrom(P, H, 3) == 3); // (HALL's SIZE starts at its usual)
        CHECK(effectCarryFrom(R, P, 0) == -1 && effectCarryFrom(R, P, 1) == -1 && effectCarryFrom(R, P, 2) == -1 && effectCarryFrom(R, P, 3) == 2);
        CHECK(effectCarryFrom(P, R, 0) == -1 && effectCarryFrom(P, R, 1) == -1 && effectCarryFrom(P, R, 2) == 3);
        for (float v : {0.f, 0.123456f, 0.45f, 0.987654f, 1.f})
            for (int i = 1; i < 4; ++i) CHECK(effectCarryValue(H, i, P, i, v) == v && effectCarryValue(P, i, H, i, v) == v);
        const float hallWas[4] = {0.9f, 0.77f, 0.15f, 0.4f};
        float now[4];
        effectCarry(H, P, hallWas, false, now);
        CHECK(now[0] == effectInfo(P).defaults[0] && now[1] == 0.77f && now[2] == 0.15f && now[3] == 0.4f && reads(P, 1, now[1]) == reads(H, 1, 0.77f));
        effectCarry(H, P, hallWas, true, now);
        CHECK(now[0] == effectInfo(P).defaults[0] && now[3] == 0.4f);
        const float roomWas[4] = {0.9f, 0.1f, 0.6f, 0.f};
        effectCarry(R, P, roomWas, true, now);
        CHECK(now[0] == effectInfo(P).defaults[0] && now[1] == effectInfo(P).defaults[1] && now[2] == effectInfo(P).defaults[2] && now[3] == 0.6f);
        effectCarry(P, R, nullptr, true, now); // nothing to carry: ROOM as it comes, its LEVEL full on a bus
        CHECK(now[0] == effectInfo(R).defaults[0] && now[2] == 1.f);
    }
    // The words of the promise: 48% stays 48%, though TAPE's FEEDBACK goes to 120% and DELAY's to 100%.
    CHECK(reads(T, 1, 0.4f) == "48%" && reads(D, 1, effectCarryValue(T, 1, D, 1, 0.4f)) == "48%" && std::fabs(effectCarryValue(T, 1, D, 1, 0.4f) - 0.48f) < 0.005f);
    CHECK(reads(D, 1, 0.48f) == "48%" && reads(T, 1, effectCarryValue(D, 1, T, 1, 0.48f)) == "48%" && std::fabs(effectCarryValue(D, 1, T, 1, 0.48f) - 0.4f) < 0.005f);
    // It lands on the ROUNDEST value that reads so, not on the reading's low edge (found in review: 45% came back as
    // 0.4452, the first push up went to 0.45, still 45%, and nothing was seen to move).
    CHECK(effectCarryValue(D, 1, T, 1, 0.45f) == 0.375f && effectCarryValue(T, 1, D, 1, 0.375f) == 0.45f);
    CHECK(effectCarryValue(T, 1, D, 1, 0.4f) == 0.48f && effectCarryValue(D, 1, T, 1, 0.48f) == 0.4f);
    CHECK(effectCarryValue(D, 1, T, 1, 0.452f) == 0.375f && effectCarryValue(D, 1, T, 1, 0.4461f) == 0.375f); // anywhere in the 45%: the one place
    CHECK(effectCarryValue(D, 1, T, 1, 1.f) == 0.83f && reads(T, 1, 0.83f) == "100%"); // no twentieth reads 100% on the TAPE: a hundredth
    CHECK(effectCarryValue(D, 1, T, 1, 0.f) == 0.f && effectCarryValue(T, 1, D, 1, 0.f) == 0.f);
    // Every twentieth the D-pad can leave a setting on comes back as itself, to the bit, if the other type can read it.
    for (int k = 0; k <= 20; ++k) {
        const float v = static_cast<float>(k) / 20.f;
        const float there = effectCarryValue(D, 1, T, 1, v);
        CHECK(reads(T, 1, there) == reads(D, 1, v) && effectCarryValue(T, 1, D, 1, there) == v);
        const float back = effectCarryValue(T, 1, D, 1, v);
        if (reads(D, 1, back) == reads(T, 1, v)) CHECK(effectCarryValue(D, 1, T, 1, back) == v);
        else CHECK(k > 16); // 105% and over: DELAY has no such reading
    }
    // More than DELAY can read: the nearest there is, its most.
    CHECK(reads(T, 1, 1.f) == "120%" && effectCarryValue(T, 1, D, 1, 1.f) > 0.999f && reads(D, 1, effectCarryValue(T, 1, D, 1, 1.f)) == "100%");
    // A scale that is the same on both sides is not touched at all, to the bit.
    for (float v : {0.f, 0.123456f, 0.5f, 0.987654f, 1.f}) {
        CHECK(effectCarryValue(D, 3, T, 3, v) == v && effectCarryValue(T, 3, D, 3, v) == v);
        CHECK(effectCarryValue(R, 0, H, 0, v) == v && effectCarryValue(H, 0, R, 0, v) == v && effectCarryValue(R, 2, H, 3, v) == v && effectCarryValue(H, 3, R, 2, v) == v);
    }
    // TIME: the one that reads the same; a triplet DELAY does not have goes to the nearest in steps.
    const auto time = [&](EffectKind from, EffectKind to, float v) { return reads(to, 0, effectCarryValue(from, 0, to, 0, v)); };
    for (int c = 0; c < 6; ++c) CHECK(time(D, T, (c + 0.5f) / 6.f) == reads(D, 0, (c + 0.5f) / 6.f)); // every one of DELAY's is on the TAPE
    CHECK(reads(T, 0, 1.5f / 8.f) == "1/8 TRIP" && time(T, D, 1.5f / 8.f) == "1/16");   // 1.33 steps: 1 is nearer than 2
    CHECK(reads(T, 0, 3.5f / 8.f) == "1/4 TRIP" && time(T, D, 3.5f / 8.f) == "1/8 DOT"); // 2.67 steps: 3 is nearer than 2
    for (int c : {0, 2, 4, 5, 6, 7}) CHECK(time(T, D, (c + 0.5f) / 8.f) == reads(T, 0, (c + 0.5f) / 8.f));
    // A choice lands in the middle of its part, as the screen puts it.
    CHECK(effectCarryValue(D, 0, T, 0, 0.99f) == 7.5f / 8.f && effectCarryValue(T, 0, D, 0, 0.01f) == 0.5f / 6.f);

    // EVERY PAIR in every family, both ways, every setting of the new type, right along the old one's range.
    int pairs = 0, carried = 0, same = 0, nearest = 0;
    for (int a = 1; a < kEffectKinds; ++a)
        for (int b = 1; b < kEffectKinds; ++b) {
            const EffectKind from = static_cast<EffectKind>(a), to = static_cast<EffectKind>(b);
            if (a == b || std::string(effectFamily(from)) != effectFamily(to)) continue;
            ++pairs;
            const EffectInfo& was = effectInfo(from);
            const EffectInfo& is = effectInfo(to);
            for (int i = 0; i < is.params; ++i) {
                const int had = effectCarryFrom(from, to, i);
                // By name, and never a choice from an amount.
                int byName = -1;
                for (int j = 0; j < was.params; ++j)
                    if (std::string(was.paramNames[j]) == is.paramNames[i] && (was.choices[j] > 0) == (is.choices[i] > 0)) byName = byName < 0 ? j : byName;
                CHECK(had == byName);
                if (had < 0) {
                    CHECK(effectCarryValue(from, 0, to, i, 0.9f) == is.defaults[i] && effectCarryValue(from, -1, to, i, 0.9f) == is.defaults[i]);
                    continue;
                }
                ++carried;
                // Everything the new type can read, to look the old reading up in.
                std::vector<std::string> can;
                std::vector<float> where;
                const int steps = is.choices[i] ? is.choices[i] : 20000;
                for (int k = 0; k <= steps; ++k) {
                    const float v = is.choices[i] ? (std::min(k, steps - 1) + 0.5f) / steps : static_cast<float>(k) / steps;
                    can.push_back(reads(to, i, v));
                    where.push_back(v);
                }
                const int points = was.choices[had] ? was.choices[had] : 32;
                for (int k = 0; k <= points; ++k) {
                    const float v = was.choices[had] ? (std::min(k, points - 1) + 0.5f) / points : static_cast<float>(k) / points; // 0, 50%, 100% among them
                    const float got = effectCarryValue(from, had, to, i, v);
                    CHECK(got >= 0.f && got <= 1.f);
                    const std::string before = reads(from, had, v), after = reads(to, i, got);
                    const bool reachable = std::find(can.begin(), can.end(), before) != can.end();
                    if (reachable) {
                        CHECK(after == before);
                        if (after != before) std::printf("    %s %s %.4f reads %s, as %s reads %s\n", was.name, was.paramNames[had], static_cast<double>(v), before.c_str(), is.name, after.c_str());
                        ++same;
                    } else {
                        // It cannot be read there: the nearest that can. For an amount, by the number read.
                        ++nearest;
                        if (!is.choices[i]) {
                            // (A reading in KHZ is a thousand of its number, as effects.cpp's numberIn reads it.)
                            const auto number = [](const std::string& text) {
                                char* end = nullptr;
                                const float n = std::strtof(text.c_str(), &end);
                                while (end && *end == ' ') ++end;
                                return end && *end == 'K' ? n * 1000.f : n;
                            };
                            const float want = number(before), gave = number(after);
                            for (const std::string& other : can) CHECK(std::fabs(number(other) - want) >= std::fabs(gave - want) - 1e-4f);
                        } else {
                            CHECK(was.amount && is.amount);
                            const float want = was.amount(had, v), gave = is.amount(i, got);
                            for (float other : where) CHECK(std::fabs(is.amount(i, other) - want) >= std::fabs(gave - want) - 1e-4f);
                        }
                    }
                    // A choice is put in the middle of its part.
                    if (const int count = is.choices[i]) CHECK(std::fabs(got * count - std::floor(got * count) - 0.5f) < 1e-4f);
                }
                // What is not a number, or off the range, is carried as the end of the range would be.
                CHECK(effectCarryValue(from, had, to, i, std::nanf("")) == effectCarryValue(from, had, to, i, 0.f));
                CHECK(effectCarryValue(from, had, to, i, -3.f) == effectCarryValue(from, had, to, i, 0.f) && effectCarryValue(from, had, to, i, 7.f) == effectCarryValue(from, had, to, i, 1.f));
            }
            // All four at once: carried, or the new type's default; on a bus LEVEL's default is full.
            const float old[kEffectParams] = {0.3f, 0.7f, 0.2f, 0.9f};
            for (int onBus = 0; onBus < 2; ++onBus) {
                float now[kEffectParams] = {-1.f, -1.f, -1.f, -1.f};
                effectCarry(from, to, old, onBus != 0, now);
                for (int i = 0; i < kEffectParams; ++i) {
                    const int had = effectCarryFrom(from, to, i);
                    CHECK(now[i] == (had >= 0 ? effectCarryValue(from, had, to, i, old[had]) : effectDefault(to, i, onBus != 0)));
                }
                float fresh[kEffectParams];
                effectCarry(from, to, nullptr, onBus != 0, fresh); // nothing to carry: its usual settings
                for (int i = 0; i < kEffectParams; ++i) CHECK(fresh[i] == effectDefault(to, i, onBus != 0));
            }
            effectCarry(from, to, old, false, nullptr);
        }
    // DELAY's three types and CRUSH's three: six pairs each; REVERB's four, FILTER's four, DRIVE's four and LEVEL's
    // four: twelve each. Every pair both ways. FILTER's carry MIX among FILTER, COMB and VOWEL, and RESONANCE
    // between FILTER and VOWEL: eight more. DRIVE, SATURATE and FOLD share DRIVE, TONE and MIX (18), FUZZ TONE and
    // MIX with each of them (12); CRUSH and RING share MIX (2), WEAR nothing; COMP and SNAP share MIX, DUCK and
    // LIMITER RELEASE (4). MOD's five: twenty pairs; CHORUS, FLANGER, ENSEMBLE and PHASER share RATE, DEPTH and MIX
    // (36), FLANGER and PHASER FEEDBACK (2), TREMOLO DEPTH with each (8) and SPREAD with ENSEMBLE (2); its RATE is
    // a choice of note lengths, the others' an amount in hertz, so it is not carried. DELAY's six since batch c2:
    // thirty pairs, twenty-four of them new; DUB shares TIME, FEEDBACK, TONE and MIX with CLEAN and PING and three
    // with TAPE (22), REVERSE TIME, FEEDBACK and MIX with each of the four (24), STUTTER only MIX with each (10):
    // its LENGTH is a slice, not an echo's time. REVERB's six since batch c3: thirty pairs, eighteen of them new;
    // BLOOM and SHIMMER share DECAY, TONE and MIX with HALL, SPRING, PLATE and each other, MIX alone with ROOM (46).
    // WAH (2026-11-24): FILTER's five, eight pairs new; it shares RESONANCE and MIX with FILTER and VOWEL, MIX with
    // COMB (10). PITCH: MOD's six, ten pairs new; MIX with CHORUS, FLANGER, ENSEMBLE and PHASER (8). BAND: FILTER's
    // six, ten pairs new; it shares no setting's name (FREQ, GAIN, Q, SHAPE), so it starts as it comes. MASTER
    // (2026-12-02): LEVEL's five, eight pairs new, none carried: its CEILING is a choice, LIMITER's an amount.
    SAY("carry    %d pairs, %d settings carried, %d the same, %d to the nearest\n", pairs, carried, same, nearest);
    // INVOLUTION (2026-12-02, phone only): FILTER's seventh, twelve pairs new; CUTOFF and RESONANCE with FILTER,
    // RESONANCE with VOWEL and WAH (8). RESONATOR (2026-12-14): FILTER's eighth, fourteen pairs new; PITCH with COMB
    // (the same 25 notes: to the bit), MIX with FILTER, COMB, VOWEL and WAH (10). CROSS (2026-12-14): CRUSH's fourth,
    // six pairs new; MIX with CRUSH and RING (4). Its PITCH is a note, RING's FREQ hertz: not carried.
    CHECK(pairs == 190 && carried == 280 && same > 250 && nearest >= 2);
    // FILTER and VOWEL read RESONANCE alike (a percentage): it goes over untouched, both ways, as MIX does; EQ shares nothing.
    for (float v : {0.f, 0.2f, 0.37f, 1.f}) {
        CHECK(effectCarryFrom(EffectKind::Filter, EffectKind::Vowel, 2) == 1 && effectCarryValue(EffectKind::Filter, 1, EffectKind::Vowel, 2, v) == v);
        CHECK(effectCarryFrom(EffectKind::Vowel, EffectKind::Filter, 1) == 2 && effectCarryValue(EffectKind::Vowel, 2, EffectKind::Filter, 1, v) == v);
        CHECK(effectCarryValue(EffectKind::Comb, 3, EffectKind::Vowel, 3, v) == v && effectCarryValue(EffectKind::Filter, 3, EffectKind::Comb, 3, v) == v);
    }
    for (int i = 0; i < 4; ++i) CHECK(effectCarryFrom(EffectKind::Filter, EffectKind::Eq, i) == -1 && effectCarryFrom(EffectKind::Eq, EffectKind::Comb, i) == -1);
    // DRIVE and SATURATE share DRIVE, TONE and MIX, on one scale (percentages): each goes over untouched, to the bit.
    // DRIVE's OUTPUT and SATURATE's TYPE start at their usual values.
    {
        const EffectKind V = EffectKind::Drive, S = EffectKind::Saturate;
        CHECK(effectCarryFrom(V, S, 0) == 0 && effectCarryFrom(V, S, 1) == -1 && effectCarryFrom(V, S, 2) == 1 && effectCarryFrom(V, S, 3) == 2);
        CHECK(effectCarryFrom(S, V, 0) == 0 && effectCarryFrom(S, V, 1) == 2 && effectCarryFrom(S, V, 2) == 3 && effectCarryFrom(S, V, 3) == -1);
        for (float v : {0.f, 0.123456f, 0.35f, 0.987654f, 1.f}) CHECK(effectCarryValue(V, 0, S, 0, v) == v && effectCarryValue(S, 2, V, 1, v) == v && effectCarryValue(S, 3, V, 2, v) == v);
        const float driveWas[4] = {0.8f, 0.25f, 0.6f, 0.9f};
        float now[4];
        effectCarry(V, S, driveWas, false, now);
        CHECK(now[0] == 0.8f && now[1] == effectInfo(S).defaults[1] && now[2] == 0.25f && now[3] == 0.6f);
        const float satWas[4] = {0.7f, 0.9f, 0.1f, 0.5f};
        effectCarry(S, V, satWas, false, now);
        CHECK(now[0] == 0.7f && now[1] == 0.1f && now[2] == 0.5f && now[3] == effectInfo(V).defaults[3]);
    }
    // COMP and DUCK share no setting's name: the new one starts at its usual values, whatever the old one was at.
    {
        const EffectKind C = EffectKind::Comp, K = EffectKind::Duck;
        for (int i = 0; i < kEffectParams; ++i) CHECK(effectCarryFrom(C, K, i) == -1 && effectCarryFrom(K, C, i) == -1);
        const float was[4] = {0.11f, 0.22f, 0.33f, 0.44f};
        float now[4];
        effectCarry(C, K, was, false, now);
        for (int i = 0; i < kEffectParams; ++i) CHECK(now[i] == effectDefault(K, i));
        effectCarry(K, C, was, false, now);
        for (int i = 0; i < kEffectParams; ++i) CHECK(now[i] == effectDefault(C, i));
    }
    CHECK(effectCarryValue(D, 9, T, 1, 0.5f) == effectInfo(T).defaults[1] && effectCarryValue(D, 1, T, 9, 0.5f) == 0.f && effectCarryValue(D, 1, T, -1, 0.5f) == 0.f);
    CHECK(effectCarryValue(D, 2, T, 1, 0.5f) == effectInfo(T).defaults[1]); // not the setting it is carried from: the default
}

// ---- 7. found in review, 2026-11-12 -----------------------------------------------------------

// A GLIDE ALWAYS LANDS, whatever the block length. It used not to in blocks
// of 8 frames and under: the fraction of what is left fell below what a float
// can be moved by, and the value stood a hair short for good, "moving".
static void testGlideLands() {
    struct Case {
        float from, to;
    };
    static const Case cases[] = {{0.f, 1.f}, {1.f, 0.f}, {0.2f, 0.6f}, {0.6f, 0.61f}, {0.3f, 0.30001f}, {1.f, 0.999f}, {0.f, 4800.37f}, {4891.2f, 1222.8f}, {4800.f, 4800.4f}, {-0.5f, 0.5f}, {0.f, 1e-4f}};
    for (const Case& c : cases) {
        for (int frames : {1, 2, 3, 5, 8, 16, 64}) {
            for (float seconds : {0.02f, 0.1f}) {
                fx::Glide g;
                g.to = c.from;
                g.snap();
                CHECK(!g.moving() && g.now == c.from);
                g.to = c.to;
                const float k = fx::glideK(frames, seconds, 48000.f);
                int samples = 0;
                bool straight = true; // never past where it is going, never backwards
                float fastest = 0.f;
                const float span = std::fabs(c.to - c.from);
                while (g.moving() && samples < 48000 * 3) {
                    const float before = g.now, step = g.begin(frames, k);
                    float at = before;
                    for (int i = 0; i < frames; ++i) at += step;
                    g.done();
                    samples += frames;
                    straight = straight && (c.to > c.from ? g.now >= before && g.now <= c.to : g.now <= before && g.now >= c.to);
                    straight = straight && std::fabs(at - g.now) <= 1e-4f * (1.f + std::fabs(c.to)); // the steps add up to where it says it got to
                    fastest = std::fmax(fastest, std::fabs(step));
                }
                // There, exactly, within twelve times its settling time.
                CHECK(!g.moving() && g.now == c.to && g.end == c.to);
                CHECK(samples <= static_cast<int>(12.f * seconds * 48000.f));
                CHECK(straight);
                // And it is a glide, not a jump: no sample moves it by more than its share of the way.
                CHECK(fastest <= span / (seconds * 48000.f) * 1.001f + 2e-7f * (1.f + std::fabs(c.to)));
                // Standing still, it stays: no step, and done() changes nothing.
                CHECK(g.begin(frames, k) == 0.f && g.next() == c.to);
                g.done();
                CHECK(g.now == c.to);
            }
        }
    }
    // Most of the way in the time it is given, at any block length: after `seconds`, between 60 and 70% there.
    for (int frames : {1, 8, 64}) {
        fx::Glide g;
        g.to = 1.f;
        const float k = fx::glideK(frames, 0.02f, 48000.f);
        for (int done = 0; done < 960; done += frames) g.begin(frames, k), g.done();
        CHECK(g.now > 0.6f && g.now < 0.7f);
    }
}

// Sits in a track's slot and, at one sample, puts out `bad` (on both sides).
struct Poison : Effect {
    float bad;
    long at, seen = 0;
    Poison(float value, long sample) : bad(value), at(sample) {}
    void setParam(int, float) override {}
    void process(float* left, float* right, int n) override {
        for (int i = 0; i < n; ++i, ++seen)
            if (seen == at) left[i] = right[i] = bad;
    }
};

// WHAT IS NOT SOUND IS SILENCE AT THE WAY IN. One sample that is not a
// number, is infinite, or is absurdly loud used to stay for good in every new
// effect and in both buses. Now it is the same, to the bit, as a zero there.
static void testNotSound() {
    // The rule by itself.
    {
        float v[] = {1.f, -1.f, 1e8f, -1e8f, 1.1e8f, -1.1e8f, std::nanf(""), INFINITY, -INFINITY, 0.f, 1e-30f, FLT_MAX};
        const float want[] = {1.f, -1.f, 1e8f, -1e8f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 1e-30f, 0.f};
        float w[12];
        std::memcpy(w, v, sizeof v);
        fx::soundOnly(v, w, 12);
        for (int i = 0; i < 12; ++i) CHECK(v[i] == want[i] && w[i] == want[i]);
        CHECK(fx::kLoudest == kBusLoudest);
    }
    const float bads[] = {std::nanf(""), INFINITY, -INFINITY, 1e30f, -FLT_MAX};
    int tried = 0;
    for (int k = 1; k < kEffectKinds; ++k) { // every effect, and any to come (the old five since 2026-12-01: ROOM rebuilt, then FILTER, DRIVE, DELAY and CRUSH)
        const EffectKind kind = static_cast<EffectKind>(k);
        const EffectInfo& info = effectInfo(kind);
        // Each choice of each setting that is a choice (SATURATE's four curves, CHORUS's types...), and on a bus where it can be.
        struct Variant {
            int param;
            float value;
            bool bus;
        };
        std::vector<Variant> variants = {{-1, 0.f, false}};
        if (effectBus(kind) >= 0) variants.push_back({-1, 0.f, true});
        for (int p = 0; p < info.params; ++p)
            for (int c = 1; c < info.choices[p]; ++c) variants.push_back({p, (static_cast<float>(c) + 0.5f) / static_cast<float>(info.choices[p]), false});
        for (const Variant& variant : variants) {
            for (float bad : bads) {
                std::unique_ptr<Effect> hurt = makeEffect(kind, 48000.f, 120.f), well = makeEffect(kind, 48000.f, 120.f);
                for (Effect* e : {hurt.get(), well.get()}) {
                    if (variant.bus) e->setOnBus(true);
                    if (variant.param >= 0) e->setParam(variant.param, variant.value);
                }
                Stereo a(72000), b(0);
                Noise noise(77u);
                for (std::size_t i = 0; i < a.frames(); ++i) a.l[i] = 0.5f * noise.next(), a.r[i] = 0.5f * noise.next();
                a.l[10000] = a.r[10001] = a.l[10002] = 0.f;
                b = a;
                a.l[10000] = bad;
                a.r[10001] = bad;
                a.l[10002] = -bad;
                through(*hurt, a);
                through(*well, b);
                bool numbers = true;
                for (std::size_t i = 0; i < a.frames(); ++i) numbers = numbers && std::fabs(a.l[i]) < 100.f && std::fabs(a.r[i]) < 100.f;
                CHECK(numbers);
                CHECK(a.l == b.l && a.r == b.r);
                CHECK(hurt->meter() == well->meter()); // (COMP: its reading of the level is not left broken either)
                ++tried;
            }
        }
    }
    CHECK(tried >= 5 * (2 + 2 + 4 + 6 + 4)); // TAPE and HALL on and off a bus, CHORUS's four types, COMP's six ratios, SATURATE's four curves
    // SATURATE's FOLD counts the turns with a cast to int: too far round, it gives nothing rather than anything at all.
    for (float x : {1e7f, 3e9f, 1e30f, FLT_MAX, INFINITY, std::nanf("")}) {
        CHECK(std::fabs(fx::saturateCurve(2, x)) <= 1.f && std::fabs(fx::saturateCurve(2, -x)) <= 1.f);
        if (x > 1e9f || x != x) CHECK(fx::saturateCurve(2, x) == 0.f && fx::saturateCurve(2, -x) == 0.f);
    }
    CHECK(std::fabs(fx::saturateCurve(2, 1.f) - 1.f) < 1e-5f && std::fabs(fx::saturateCurve(2, 401.f) - 1.f) < 1e-3f && std::fabs(fx::saturateCurve(2, -3.f) - 1.f) < 1e-5f);

    // THE BUSES. A track puts out one bad sample with both sends up, into the
    // old DELAY and REVERB (which do not look after themselves). What comes
    // out is what comes out when that sample is a zero, but for the track's own
    // sound at that one sample.
    for (float bad : bads) {
        std::vector<float> out[2];
        for (int run = 0; run < 2; ++run) {
            std::unique_ptr<Engine> engine = sineEngine();
            engine->setTrackEffect(0, 2, std::unique_ptr<Effect>(new Poison(run == 0 ? bad : 0.f, 30000)));
            CHECK(engine->setEffect(kEchoBus, 0, EffectKind::Delay) && engine->setEffect(kSpaceBus, 0, EffectKind::Reverb));
            engine->send(make(Command::SetEffectParam, kEchoBus, 0, 1, 1.f)); // FEEDBACK full: what gets in stays a long while
            engine->send(make(Command::SetSend, 0, 0, 0, 1.f));
            engine->send(make(Command::SetSend, 0, 1, 0, 0.7f));
            out[run].resize(2 * 144000); // both sides: each has its own delay line and its own room
            engine->render(out[run].data(), 144000);
        }
        int differ = 0;
        bool numbers = true;
        for (std::size_t i = 0; i < out[0].size(); ++i) {
            if (i / 2 == 30000) continue;
            differ += out[0][i] != out[1][i];
            numbers = numbers && std::fabs(out[0][i]) < 10.f;
        }
        CHECK(numbers && differ == 0);
        float late = 0.f;
        for (std::size_t i = 200000; i < out[0].size(); ++i) late = std::fmax(late, std::fabs(out[0][i]));
        CHECK(late > 0.3f); // (and the buses are sounding)
    }
}


// A BUS HOLDS ITS OWN KIND, in the engine too (the Session already refused the rest).
static void testABusTakesItsOwnKind() {
    int refused = 0, taken = 0;
    for (int k = 0; k < kEffectKinds; ++k) {
        const EffectKind kind = static_cast<EffectKind>(k);
        for (int bus = 0; bus < kBuses; ++bus) {
            std::unique_ptr<Engine> engine = sineEngine(), second = sineEngine();
            for (Engine* e : {engine.get(), second.get()}) {
                CHECK(e->setEffect(busTrack(bus), 0, busEffectAt(bus, 1))); // DELAY, or REVERB
                e->send(make(Command::SetSend, 0, bus, 0, 1.f));
            }
            const bool fits = kind == EffectKind::None || effectBus(kind) == bus;
            CHECK(engine->setEffect(busTrack(bus), 0, kind) == fits);
            fits ? ++taken : ++refused;
            const std::vector<float> out = leftOf(*engine, 24000), same = leftOf(*second, 24000);
            // Refused: nothing changed, and the bus holds what it held. (A FILTER there would have
            // given the track's own sound back a second time: twice as loud at once.)
            if (!fits) CHECK(out == same && peakOf(std::vector<float>(out.begin(), out.begin() + 1000)) < kEngineSine * 1.01f);
            if (!fits) CHECK(engine->dropped() == 0);
            engine->collectGarbage();
        }
    }
    CHECK(taken == 7 + 7 && refused == 2 * kEffectKinds - 14); // ECHO: NONE and its six; SPACE: NONE and its six; everything else is turned away
    CHECK(effectBus(EffectKind::Tape) == 0 && effectBus(EffectKind::Hall) == 1 && effectBus(EffectKind::Chorus) == -1 && effectBus(EffectKind::Comp) == -1 && effectBus(EffectKind::Saturate) == -1);
}

// A BUS'S LEVEL IS THE ENGINE'S, applied after the rest rule has listened.
static void testBusLevel() {
    const std::vector<float> plain = leftOf(*sineEngine(), 48000);
    // Every effect a bus can hold, through the engine: LEVEL 0 is the track
    // alone (no dry sound comes back from the bus, and nothing else), and
    // LEVEL at half is half of what comes back at full.
    int tried = 0;
    for (int bus = 0; bus < kBuses; ++bus)
        for (int place = 1; place < busListSize(bus); ++place, ++tried) {
            const EffectKind kind = busEffectAt(bus, place);
            std::vector<float> out[3];
            const float levels[3] = {0.f, 0.5f, 1.f};
            for (int l = 0; l < 3; ++l) {
                std::unique_ptr<Engine> engine = sineEngine();
                CHECK(engine->setEffect(busTrack(bus), 0, kind));
                if (l < 2) engine->send(make(Command::SetEffectParam, busTrack(bus), 0, effectMixParam(kind), levels[l])); // (unsaid, it is at full)
                engine->send(make(Command::SetSend, 0, bus, 0, 1.f));
                out[l] = leftOf(*engine, 48000);
                CHECK(engine->busAwake(bus));
            }
            CHECK(out[0] == plain);
            double worst = 0.0, loudest = 0.0;
            for (std::size_t i = 0; i < plain.size(); ++i) {
                const double full = static_cast<double>(out[2][i]) - plain[i], half = static_cast<double>(out[1][i]) - plain[i];
                worst = std::fmax(worst, std::fabs(half - 0.5 * full));
                loudest = std::fmax(loudest, std::fabs(full));
            }
            CHECK(loudest > 0.05 && worst < 1e-6);
        }
    CHECK(tried == 12); // TAPE, DELAY, HALL, REVERB, PING, SPRING, PLATE, DUB, REVERSE, STUTTER, BLOOM, SHIMMER
    // PARKED AT LEVEL 0 WITH ECHOES IN IT. The rule used to listen after the
    // level: it heard nothing, and after ten seconds cleared the echoes away.
    {
        std::unique_ptr<Engine> engine = sineEngine();
        CHECK(engine->setEffect(kEchoBus, 0, EffectKind::Delay));
        engine->send(make(Command::SetEffectParam, kEchoBus, 0, 0, 0.99f)); // TIME: the longest
        engine->send(make(Command::SetEffectParam, kEchoBus, 0, 1, 1.f));   // FEEDBACK full: each echo 90% of the last
        engine->send(make(Command::SetSend, 0, 0, 0, 1.f));
        std::vector<float> down = leftOf(*engine, 48000 + 1320); // (to a moment when the first echo is at the top of its wave: a step in LEVEL there is a step in the sound)
        down.erase(down.begin(), down.end() - 8);
        engine->send(make(Command::SetTrackHeard, 0, 0));
        engine->send(make(Command::SetEffectParam, kEchoBus, 0, 3, 0.f)); // LEVEL right down
        const std::vector<float> going = leftOf(*engine, 2400);
        down.insert(down.end(), going.begin(), going.end()); // (with the last of the sound before, so a step at the very first sample is seen)
        // It goes down like a send does (5 ms), not in one step...
        CHECK(largestJump(down) / sineStep(100.0, 2.0 * kEngineSine) < 1.05 && down[8 + kSendGlide + 240 + 1] == 0.f);
        const std::vector<float> parked = leftOf(*engine, static_cast<int>(1.2f * kBusRestSeconds * 48000.f));
        CHECK(peakOf(parked) == 0.f); // ...nothing is heard...
        CHECK(engine->busAwake(0));   // ...and the bus is still going round
        engine->send(make(Command::SetEffectParam, kEchoBus, 0, 3, 1.f));
        std::vector<float> back = leftOf(*engine, 96000);
        back.insert(back.begin(), 0.f); // (it was silent before: a step at the first sample is seen)
        CHECK(peakOf(back) > 0.03f); // the echoes were kept (0.9 of the last, a second apart: about 0.07 by now)
        CHECK(largestJump(back) / sineStep(100.0, 2.0 * kEngineSine) < 1.05);
        // The level is where it was said: a second engine never turned down has the same echoes by now.
        engine->send(make(Command::SetEffectParam, kEchoBus, 0, 3, 0.5f));
        leftOf(*engine, 4800);
        const std::vector<float> half = leftOf(*engine, 48000);
        std::unique_ptr<Engine> second = sineEngine();
        CHECK(second->setEffect(kEchoBus, 0, EffectKind::Delay));
        second->send(make(Command::SetEffectParam, kEchoBus, 0, 0, 0.99f));
        second->send(make(Command::SetEffectParam, kEchoBus, 0, 1, 1.f));
        second->send(make(Command::SetSend, 0, 0, 0, 1.f));
        leftOf(*second, 48000 + 1320);
        second->send(make(Command::SetTrackHeard, 0, 0));
        leftOf(*second, 2400 + static_cast<int>(1.2f * kBusRestSeconds * 48000.f) + 96000 + 4800);
        const std::vector<float> whole = leftOf(*second, 48000);
        double worst = 0.0;
        for (std::size_t i = 0; i < whole.size(); ++i) worst = std::fmax(worst, std::fabs(static_cast<double>(half[i]) - 0.5 * whole[i]));
        CHECK(peakOf(whole) > 0.03f && worst < 1e-6);
    }
    // Nonsense for a LEVEL: not a number is ignored, and the rest is held to 0 .. 100%.
    {
        const auto with = [](std::initializer_list<float> levels) {
            std::unique_ptr<Engine> engine = sineEngine();
            CHECK(engine->setEffect(kEchoBus, 0, EffectKind::Delay));
            engine->send(make(Command::SetEffectParam, kEchoBus, 0, 0, 0.f)); // a sixteenth
            for (float level : levels) engine->send(make(Command::SetEffectParam, kEchoBus, 0, 3, level));
            engine->send(make(Command::SetSend, 0, 0, 0, 1.f));
            return leftOf(*engine, 24000);
        };
        const std::vector<float> half = with({0.5f}), full = with({}), none = with({0.f});
        CHECK(half != full && half != none && full != none);
        CHECK(with({0.5f, std::nanf("")}) == half && with({7.f}) == full && with({INFINITY}) == full && with({-3.f}) == none && with({-INFINITY}) == none);
    }
    // At LEVEL 0 a bus whose echoes HAVE gone still goes to rest.
    {
        std::unique_ptr<Engine> engine = sineEngine();
        CHECK(engine->setEffect(kEchoBus, 0, EffectKind::Delay));
        engine->send(make(Command::SetEffectParam, kEchoBus, 0, 1, 0.f)); // one echo
        engine->send(make(Command::SetEffectParam, kEchoBus, 0, 3, 0.f));
        engine->send(make(Command::SetSend, 0, 0, 0, 1.f));
        leftOf(*engine, 4800);
        engine->send(make(Command::SetTrackHeard, 0, 0));
        leftOf(*engine, static_cast<int>(kBusRestSeconds * 48000.f) - 4800);
        CHECK(engine->busAwake(0));
        leftOf(*engine, 48000 + 9600);
        CHECK(!engine->busAwake(0));
    }
    // Another effect put on the bus starts at full, whatever the last one's LEVEL was;
    // and an effect handed over whole (the setup call) keeps its own MIX.
    {
        std::unique_ptr<Engine> engine = sineEngine(), fresh = sineEngine();
        CHECK(engine->setEffect(kSpaceBus, 0, EffectKind::Reverb));
        engine->send(make(Command::SetEffectParam, kSpaceBus, 0, 2, 0.1f));
        leftOf(*engine, 64);
        CHECK(engine->setEffect(kSpaceBus, 0, EffectKind::Hall) && fresh->setEffect(kSpaceBus, 0, EffectKind::Hall));
        leftOf(*engine, 64);
        leftOf(*fresh, 128);
        for (Engine* e : {engine.get(), fresh.get()}) e->send(make(Command::SetSend, 0, 1, 0, 1.f));
        CHECK(leftOf(*engine, 24000) == leftOf(*fresh, 24000));
        SendRig rig;
        rig.send(0, 1.f);
        rig.engine->send(make(Command::SetEffectParam, kEchoBus, 0, 3, 0.25f));
        const std::vector<float> out = leftOf(*rig.engine, 4800);
        CHECK(rig.echo->lastIndex == 3 && rig.echo->lastParam == 0.25f);
        CHECK(std::fabs(peakOf(std::vector<float>(out.begin() + 2400, out.end())) - 2.f * kEngineSine) < 1e-3f); // (the probe gives the sound back whole, at its own level)
    }
    // ANOTHER EFFECT PUT ON A RINGING BUS WHOSE LEVEL IS DOWN. The level used
    // to jump to full at once, so the one leaving was turned UP while it faded
    // out: 10 ms louder than anything that was playing. The level stays where
    // it was until the fade is over, and only then goes to the new one's.
    for (const EffectKind old : {EffectKind::Delay, EffectKind::Tape})
        for (const float level : {0.f, 0.3f})
            for (const EffectKind next : {EffectKind::None, EffectKind::Delay, EffectKind::Tape}) {
                std::unique_ptr<Engine> engine = sineEngine();
                CHECK(engine->setEffect(kEchoBus, 0, old));
                engine->send(make(Command::SetEffectParam, kEchoBus, 0, 0, 0.f));
                engine->send(make(Command::SetEffectParam, kEchoBus, 0, 1, 1.f)); // FEEDBACK full: it rings
                engine->send(make(Command::SetSend, 0, 0, 0, 1.f));
                leftOf(*engine, 48000);
                engine->send(make(Command::SetTrackHeard, 0, 0));
                leftOf(*engine, 4800);
                const float full = peakOf(leftOf(*engine, 4800));
                CHECK(full > 0.02f); // it is ringing, with the track gone
                engine->send(make(Command::SetEffectParam, kEchoBus, 0, 3, level));
                leftOf(*engine, 4800);
                const float before = peakOf(leftOf(*engine, 4800));
                CHECK(level == 0.f ? before == 0.f : (before > 0.2f * full && before < 0.4f * full));
                CHECK(engine->setEffect(kEchoBus, 0, next));
                const float after = peakOf(leftOf(*engine, 960)); // the 10 ms of the fade, and 10 ms more
                CHECK(after <= before * 1.02f); // never louder than what was playing (at LEVEL 0: nothing at all)
            }
    // ...and it does then go to the new one's LEVEL (full): a second later the
    // bus gives what a bus that always held the new effect gives.
    {
        std::unique_ptr<Engine> engine = sineEngine(), fresh = sineEngine();
        CHECK(engine->setEffect(kEchoBus, 0, EffectKind::Tape) && fresh->setEffect(kEchoBus, 0, EffectKind::Delay));
        engine->send(make(Command::SetEffectParam, kEchoBus, 0, effectMixParam(EffectKind::Tape), 0.f));
        for (Engine* e : {engine.get(), fresh.get()}) e->send(make(Command::SetSend, 0, 0, 0, 1.f));
        leftOf(*engine, 24000);
        leftOf(*fresh, 24000 - 64);
        CHECK(engine->busAwake(0) && engine->setEffect(kEchoBus, 0, EffectKind::Delay));
        for (Engine* e : {engine.get(), fresh.get()}) {
            e->send(make(Command::SetEffectParam, kEchoBus, 0, 0, 0.f)); // a sixteenth
            e->send(make(Command::SetEffectParam, kEchoBus, 0, 1, 0.f)); // one echo
        }
        leftOf(*fresh, 64);
        leftOf(*engine, 24000);
        leftOf(*fresh, 24000);
        const std::vector<float> a = leftOf(*engine, 24000), b = leftOf(*fresh, 24000), plain2 = leftOf(*sineEngine(), 72000);
        double worst = 0.0, echo = 0.0;
        for (std::size_t i = 0; i < a.size(); ++i) {
            worst = std::fmax(worst, std::fabs(static_cast<double>(a[i]) - b[i]));
            echo = std::fmax(echo, std::fabs(static_cast<double>(b[i]) - plain2[48000 + i]));
        }
        CHECK(echo > 0.05 && worst < 1e-6);
    }
}

// THE REST RULE'S NUMBERS, and the setup call that puts the buses to rest.
static void testBusRestNumbers() {
    CHECK(kBusQuiet == 1e-6f && kBusRestSeconds == 10.f); // 120 dB under full scale, for ten seconds
    const int rest = 480000;
    const float levels[4] = {0.9e-6f, 1.1e-6f, -0.9e-6f, -1.1e-6f};
    for (int side = 0; side < 2; ++side)
        for (float level : levels) {
            // A tail at this level on one side only, the other silent.
            struct OneSide : Probe {
                int side = 0;
                void process(float* left, float* right, int frames) override {
                    Probe::process(left, right, frames);
                    for (int i = 0; i < frames; ++i) (side == 0 ? right : left)[i] = 0.f;
                }
            };
            std::unique_ptr<Engine> engine = sineEngine();
            OneSide* probe = new OneSide;
            probe->side = side;
            probe->gain = 0.f;
            probe->ring = 3 * rest;
            probe->ringLevel = level;
            engine->setBusEffect(0, std::unique_ptr<Effect>(probe));
            engine->send(make(Command::SetSend, 0, 0, 0, 1.f));
            leftOf(*engine, 4800);
            engine->send(make(Command::SetTrackHeard, 0, 0));
            leftOf(*engine, rest + 1000);
            CHECK(engine->busAwake(0) == (std::fabs(level) > 1e-6f));
        }
    // prepare() (a new sample rate, the program starting): the buses are at rest at once, their
    // effects cleared, and nothing comes out of them until something is sent again.
    {
        SendRig rig;
        rig.echo->ring = rig.space->ring = 480000;
        rig.send(0, 1.f);
        rig.send(1, 1.f);
        leftOf(*rig.engine, 4800);
        rig.engine->send(make(Command::SetSend, 0, 0, 0, 0.f));
        rig.engine->send(make(Command::SetSend, 0, 1, 0, 0.f));
        leftOf(*rig.engine, 4800);
        CHECK(rig.engine->busAwake(0) && rig.engine->busAwake(1) && rig.echo->resets == 0); // ringing on
        rig.engine->prepare(48000.f);
        CHECK(!rig.engine->busAwake(0) && !rig.engine->busAwake(1) && rig.echo->resets == 1 && rig.space->resets == 1);
        const int runs = rig.echo->runs + rig.space->runs;
        const std::vector<float> after = leftOf(*rig.engine, 4800);
        CHECK(rig.echo->runs + rig.space->runs == runs && !rig.engine->busAwake(0) && !rig.engine->busAwake(1));
        std::unique_ptr<Engine> plain = sineEngine();
        leftOf(*plain, 9600);
        plain->prepare(48000.f);
        CHECK(after == leftOf(*plain, 4800));
    }
}

// ---- DUCK ---------------------------------------------------------------------------------------

static const int kDuckFall = 144; // 3 ms at 48 kHz: from the top to the full dip
static float duckRelease(double seconds) { return static_cast<float>(std::log(seconds / 0.02) / std::log(50.0)); } // the RELEASE setting for a time
static const double kDuckUsual = 0.02 * std::pow(50.0, 0.6); // RELEASE as it comes: 209 ms
static float duckLane(int lane) { return (static_cast<float>(lane) + 0.5f) / 8.f; }                               // the SOURCE setting for a lane, 0 to 7
// What is left of the sound `n` samples after a hit (0: the hit's own sample), from rest.
static double duckGain(long n, double amount, double release, double rate = 48000.0) {
    if (n < 0) return 1.0;
    if (n < kDuckFall) return 1.0 - amount * static_cast<double>(n + 1) / kDuckFall;
    const double back = static_cast<double>(n - kDuckFall + 1) / (release * rate);
    return back >= 1.0 ? 1.0 : 1.0 - amount * (1.0 - back) * (1.0 - back);
}
// A steady 1 through an effect, cut into blocks of `block`; `lanes` are hit at each frame in `hits`
// (which must fall on a block's first frame). What comes out is how much of the sound is left.
static std::vector<float> duckedOnes(Effect& effect, std::size_t frames, const std::vector<std::size_t>& hits, unsigned lanes = 1u, std::size_t block = kMaxBlock, float in = 1.f) {
    Stereo io(frames);
    io.l.assign(frames, in);
    io.r.assign(frames, -in);
    for (std::size_t at = 0; at < frames; at += block) {
        for (std::size_t hit : hits)
            if (hit == at) effect.drumHits(lanes);
        effect.process(io.l.data() + at, io.r.data() + at, static_cast<int>(frames - at < block ? frames - at : block));
    }
    for (std::size_t i = 0; i < frames; ++i) CHECK(io.r[i] == -io.l[i]); // both sides alike
    return io.l;
}

// Puts out a steady 1, whatever came in: in a track's first slot, what leaves the track is its level times what the later slots leave.
struct Flat : Effect {
    void setParam(int, float) override {}
    void process(float* left, float* right, int n) override {
        for (int i = 0; i < n; ++i) left[i] = right[i] = 1.f;
    }
};
// Writes down which lanes it is told were hit, and on which frame.
struct HitWatch : Effect {
    std::vector<std::pair<long, unsigned>> heard;
    long frames = 0;
    HitWatch() { heard.reserve(4096); }
    void setParam(int, float) override {}
    void drumHits(unsigned lanes) override {
        if (heard.size() < heard.capacity()) heard.emplace_back(frames, lanes);
    }
    void process(float*, float*, int n) override { frames += n; }
};
static const double kTrackLevel = 0.65;
static const int kStepFrames = 6000; // a step at 120 BPM and 48 kHz

// An engine whose first track (the drums) puts out a steady 1 into a DUCK in its second slot.
struct DuckRig {
    std::unique_ptr<Engine> engine{new Engine};
    explicit DuckRig(float amount = 1.f, float release = -1.f, int lane = 0, bool withDuck = true) {
        engine->setTrackEffect(0, 0, std::unique_ptr<Effect>(new Flat));
        if (withDuck) engine->setTrackEffect(0, 1, fresh(EffectKind::Duck, amount, release, duckLane(lane)));
    }
    void step(int lane, int at, float level = 1.f, int track = 0) { engine->send(make(Command::SetStep, track, lane, at, level)); }
    void play() { engine->send(make(Command::Play, 0, 0, 1)); }
    // What is left of the track's sound, frame by frame, asked for in blocks of odd sizes.
    std::vector<float> left(int frames) {
        std::vector<float> all;
        for (int done = 0, size = 37; done < frames; done += size, size = size % 301 + 64) {
            const int n = frames - done < size ? frames - done : size;
            const std::vector<float> got = leftOf(*engine, n);
            for (float v : got) all.push_back(static_cast<float>(v / kTrackLevel));
            size = n;
        }
        return all;
    }
};
// The frames at which a dip starts: the sound was whole and is now less.
static std::vector<long> dipsIn(const std::vector<float>& left) {
    std::vector<long> at;
    for (std::size_t i = 1; i < left.size(); ++i)
        if (left[i] < left[i - 1] - 1e-4f && (i < 2 || left[i - 1] >= left[i - 2] - 1e-6f)) at.push_back(static_cast<long>(i));
    return at;
}

// A song for the helpers: drums that duck themselves, three synths ducked from three lanes (one of
// them a lane that is ratcheted and pushed late), a DUCK on the master, one swapped out and in.
static std::vector<float> duckSong(int helpers, bool ducks = true) {
    std::unique_ptr<Engine> engine(new Engine);
    engine->useWorkers(helpers);
    for (int s = 0; s < kSteps; s += 4) engine->send(make(Command::SetStep, 0, 0, s, 0.9f));
    for (int s = 2; s < kSteps; s += 4) engine->send(make(Command::SetStep, 0, 2, s, 0.7f));
    engine->send(make(Command::SetStep, 0, 4, 6, 0.8f));
    engine->send(make(Command::SetStepNudge, 0, 4, 6, 0.3f));
    Command fx = make(Command::SetStepFx, 0, 4, 6);
    fx.d = 3;
    engine->send(fx);
    engine->send(make(Command::SetStepChance, 0, 2, 10, 0.5f));
    const SynthKind kinds[3] = {SynthKind::Phazed, SynthKind::Fm6, SynthKind::Phazed};
    for (int t = 1; t <= 3; ++t) {
        CHECK(engine->addSynthTrack(t, kinds[t - 1]));
        for (int n = 0; n < 4; ++n) {
            Command note = make(Command::SetNote, t, n, n * 4, 0.7f);
            note.c = 36 + 7 * t + 2 * n;
            note.d = 4;
            engine->send(note);
        }
    }
    if (ducks) {
        CHECK(engine->setEffect(0, 1, EffectKind::Duck) && engine->setEffect(1, 0, EffectKind::Duck) && engine->setEffect(2, 2, EffectKind::Duck) && engine->setEffect(3, 0, EffectKind::Duck));
        CHECK(engine->setEffect(kMasterTrack, 0, EffectKind::Duck));
        engine->send(make(Command::SetEffectParam, 0, 1, 2, duckLane(2)));
        engine->send(make(Command::SetEffectParam, 1, 0, 0, 1.f));
        engine->send(make(Command::SetEffectParam, 2, 2, 2, duckLane(4)));
        engine->send(make(Command::SetEffectParam, 2, 2, 1, 0.2f));
        engine->send(make(Command::SetEffectParam, 3, 0, 1, 0.9f));
        engine->send(make(Command::SetEffectParam, kMasterTrack, 0, 0, 0.3f));
    }
    std::vector<float> all(2 * 1024);
    engine->render(all.data(), 1024);
    engine->send(make(Command::Play, 0, 0, 1));
    int round = 0;
    for (int done = 0, size = 37; done < 3 * 16 * kStepFrames; done += size, size = size % 301 + 64, ++round) {
        if (ducks && round == 400) CHECK(engine->setEffect(1, 0, EffectKind::None));
        if (ducks && round == 640) CHECK(engine->setEffect(1, 0, EffectKind::Duck));
        std::vector<float> got(static_cast<std::size_t>(2 * size), 99.f);
        engine->render(got.data(), size);
        all.insert(all.end(), got.begin(), got.end());
        engine->collectGarbage();
    }
    return all;
}

static void testDuck() {
    // ---- the table
    CHECK(static_cast<int>(EffectKind::Duck) == 11 && std::string(effectInfo(EffectKind::Duck).word) == "duck" && effectFromWord("duck") == EffectKind::Duck);
    CHECK(effectInfo(EffectKind::Duck).family == EffectFamily::Level && effectInfo(EffectKind::Duck).params == 3 && effectChoices(EffectKind::Duck, 2) == 8);
    CHECK(effectChoices(EffectKind::Duck, 0) == 0 && effectChoices(EffectKind::Duck, 1) == 0 && effectBus(EffectKind::Duck) == -1 && effectMixParam(EffectKind::Duck) == -1);
    CHECK(reads(EffectKind::Duck, 0, 0.6f) == "60%" && reads(EffectKind::Duck, 1, 0.f) == "20 MS" && reads(EffectKind::Duck, 1, 1.f) == "1.0 S" && reads(EffectKind::Duck, 1, 0.6f) == "209 MS");
    CHECK(reads(EffectKind::Duck, 1, duckRelease(0.1)) == "100 MS" && reads(EffectKind::Duck, 1, duckRelease(0.5)) == "500 MS" && reads(EffectKind::Duck, 1, 0.99f) == "962 MS");
    for (int lane = 0; lane < 8; ++lane) CHECK(reads(EffectKind::Duck, 2, duckLane(lane)) == std::string("LANE ") + static_cast<char>('1' + lane));
    CHECK(reads(EffectKind::Duck, 2, 0.f) == "LANE 1" && reads(EffectKind::Duck, 2, 1.f) == "LANE 8");
    CHECK(effectMeterParam(EffectKind::Duck) == 0 && std::string(effectInfo(EffectKind::Duck).paramNames[0]) == "AMOUNT");
    // As it comes: 60%, 209 ms, lane 1.
    CHECK(effectInfo(EffectKind::Duck).defaults[0] == 0.6f && effectInfo(EffectKind::Duck).defaults[1] == 0.6f && effectInfo(EffectKind::Duck).defaults[2] == 0.f);

    // ---- no hit: the sound untouched, to the sample, wherever the settings are
    for (float amount : {0.f, 0.6f, 1.f}) {
        std::unique_ptr<Effect> duck = fresh(EffectKind::Duck, amount, 0.3f, duckLane(3));
        const Stereo in = pinInput(48000.f);
        Stereo out = in;
        for (std::size_t at = 0; at < out.frames(); at += kMaxBlock) {
            if (at % 4800 == 0) duck->drumHits(0xffu & ~(1u << 3)); // every lane but its own is being hit
            duck->process(out.l.data() + at, out.r.data() + at, kMaxBlock < out.frames() - at ? kMaxBlock : static_cast<int>(out.frames() - at));
            CHECK(duck->meter() == 0.f);
        }
        CHECK(out.l == in.l && out.r == in.r);
    }
    // AMOUNT at 0 with its own lane hit: untouched too.
    {
        std::unique_ptr<Effect> duck = fresh(EffectKind::Duck, 0.f);
        const Stereo in = pinInput(48000.f);
        Stereo out = in;
        through(*duck, out);
        CHECK(out.l == in.l && out.r == in.r && duck->meter() == 0.f);
    }

    // ---- the shape: a straight fall of 3 ms to 1 - AMOUNT, then back over RELEASE, and it arrives
    double worst = 0.0;
    for (float amount : {1.f, 0.6f, 0.25f}) {
        for (double release : {0.02, 0.1, kDuckUsual, 1.0}) {
            std::unique_ptr<Effect> duck = fresh(EffectKind::Duck, amount, release == kDuckUsual ? -1.f : duckRelease(release));
            const std::size_t hit = 6400, frames = hit + static_cast<std::size_t>(release * 48000.0) + 9600;
            const std::vector<float> left = duckedOnes(*duck, frames, {hit});
            const long back = static_cast<long>(std::lround(release * 48000.0));
            for (std::size_t i = 0; i < frames; ++i) {
                const long n = static_cast<long>(i) - static_cast<long>(hit);
                const double want = duckGain(n, amount, release);
                worst = std::fmax(worst, std::fabs(left[i] - want));
                // Untouched before the hit, from its very sample on it dips, and once back it is untouched again.
                if (n < 0 || n > kDuckFall + back + 2) CHECK(left[i] == 1.f);
                if (n >= 0 && n < kDuckFall + static_cast<long>(0.97 * back)) CHECK(left[i] < 1.f);
            }
            // Right down to 1 - AMOUNT, on the last sample of the fall, and nowhere lower.
            CHECK(std::fabs(left[hit + kDuckFall - 1] - (1.0 - amount)) < 1e-5);
            float lowest = 1.f;
            for (float v : left) lowest = std::fmin(lowest, v);
            CHECK(lowest == left[hit + kDuckFall - 1] && lowest >= 0.f);
            // Half of the dip is back 29% of the way through RELEASE (1 - sqrt(1/2)).
            const std::size_t half = hit + kDuckFall + static_cast<std::size_t>(0.2929 * release * 48000.0);
            CHECK(std::fabs(left[half] - (1.0 - 0.5 * amount)) < 0.01 * amount + 2e-3);
            // No step anywhere larger than the fall's own.
            CHECK(largestJump(left) <= amount / kDuckFall * 1.001f + 1e-6f);
        }
    }
    SAY("duck     furthest from the written shape %.2e\n", worst);
    CHECK(worst < 2e-4); // today 3e-5: the sums of small steps

    // ---- which lane: each SOURCE hears its own lane and no other
    for (int source = 0; source < 8; ++source)
        for (int lane = 0; lane < 8; ++lane) {
            std::unique_ptr<Effect> duck = fresh(EffectKind::Duck, 1.f, -1.f, duckLane(source));
            const std::vector<float> left = duckedOnes(*duck, 1280, {640}, 1u << lane);
            float lowest = 1.f;
            for (float v : left) lowest = std::fmin(lowest, v);
            CHECK(lane == source ? lowest == 0.f : lowest == 1.f);
        }
    // Several lanes hit together: it hears its own among them. A lane past the eighth is nobody's.
    {
        std::unique_ptr<Effect> duck = fresh(EffectKind::Duck, 1.f, -1.f, duckLane(5));
        CHECK(duckedOnes(*duck, 640, {0}, 0x21u)[kDuckFall - 1] == 0.f);
        std::unique_ptr<Effect> other = fresh(EffectKind::Duck, 1.f, -1.f, duckLane(7));
        CHECK(duckedOnes(*other, 640, {0}, 0x100u)[kDuckFall - 1] == 1.f);
    }

    // ---- a hit before it is back: the fall starts again from where the level is, with no jump
    {
        std::unique_ptr<Effect> duck = fresh(EffectKind::Duck, 0.8f, duckRelease(0.2));
        const std::size_t first = 640, again = first + 3840; // 80 ms on: about 37% of the dip is still on
        const std::vector<float> left = duckedOnes(*duck, 24000, {first, again});
        const double before = left[again - 1];
        CHECK(before > 0.5 && before < 0.9 && std::fabs(before - duckGain(static_cast<long>(again - 1 - first), 0.8, 0.2)) < 1e-4);
        CHECK(left[again] < before && std::fabs((before - left[again]) - 0.8 / kDuckFall) < 1e-5); // down at the fall's speed, from where it was
        CHECK(largestJump(left) <= 0.8f / kDuckFall * 1.001f + 1e-6f);
        // It reaches the bottom sooner (it had less far to go), and then comes back as from any hit.
        long bottom = 0;
        for (std::size_t i = again; i < left.size(); ++i)
            if (std::fabs(left[i] - 0.2f) < 1e-5f) {
                bottom = static_cast<long>(i);
                break;
            }
        CHECK(bottom > static_cast<long>(again) + 20 && bottom < static_cast<long>(again) + kDuckFall - 20);
        for (long n = 0; n < 12000; n += 97) CHECK(std::fabs(left[static_cast<std::size_t>(bottom + n)] - duckGain(kDuckFall - 1 + n, 0.8, 0.2)) < 2e-4);
        CHECK(left.back() == 1.f);
        // Two hits told in one go are one hit.
        std::unique_ptr<Effect> twice = fresh(EffectKind::Duck, 0.8f, duckRelease(0.2));
        twice->drumHits(1u);
        std::unique_ptr<Effect> once = fresh(EffectKind::Duck, 0.8f, duckRelease(0.2));
        CHECK(duckedOnes(*twice, 12000, {0}) == duckedOnes(*once, 12000, {0}));
    }

    // ---- the same however it is cut into blocks, to the bit; and with flush-to-zero on or off
    {
        const std::vector<std::size_t> hits = {4480, 13440, 17920, 44800};
        std::vector<float> whole;
        for (std::size_t block : {std::size_t(64), std::size_t(1), std::size_t(7), std::size_t(35), std::size_t(4480)}) {
            std::unique_ptr<Effect> duck = fresh(EffectKind::Duck, 0.7f, duckRelease(0.3));
            const std::vector<float> left = duckedOnes(*duck, 67200, hits, 1u, block, 0.37f);
            if (whole.empty()) whole = left;
            CHECK(left == whole && largestJump(left) > 1e-4f);
        }
        CHECK(sameFlushed(EffectKind::Duck, 0.9f, 0.5f, 0.f, -1.f, 2.0));
        // Nothing too small to hold, ever: a whole dip and the way back, on a sound and on a whisper.
        for (float in : {0.5f, 1e-30f}) {
            std::unique_ptr<Effect> duck = fresh(EffectKind::Duck, 1.f, duckRelease(0.05));
            const TooSmall watch;
            duckedOnes(*duck, 9600, {0, 6400}, 1u, 64, in);
            CHECK(!watch.seen());
        }
    }

    // ---- a turned setting glides: AMOUNT turned up in the middle of a dip does not jump
    {
        const auto run = [](Effect& effect, Stereo& io, std::size_t from, std::size_t to) { // (through() would hit the drum again)
            for (std::size_t at = from; at < to; at += kMaxBlock) effect.process(io.l.data() + at, io.r.data() + at, kMaxBlock);
        };
        std::unique_ptr<Effect> duck = fresh(EffectKind::Duck, 0.2f, 1.f);
        Stereo io(48000);
        io.l.assign(48000, 1.f);
        io.r.assign(48000, 1.f);
        duck->drumHits(1u);
        run(*duck, io, 64, 640);
        duck->setParam(0, 1.f);
        run(*duck, io, 640, 19200);
        // 576 frames in: 0.2 * (1 - 432/48000)^2 of the sound was off; it goes to five times that over the glide's 20 ms and more.
        CHECK(std::fabs(io.l[639] - (1.0 - 0.2 * 0.982)) < 1e-3);
        CHECK(largestJump(io.l, 639, 4800) < 0.8f / 960.f * 1.2f && largestJump(io.l, 639, 4800) > 0.8f / 960.f * 0.3f);
        CHECK(std::fabs(io.l[1600] - duckGain(1600 - 64, 0.2 + 0.8 * 0.63, 1.0)) < 0.03); // most of the way after its 20 ms
        CHECK(std::fabs(io.l[19199] - duckGain(19199 - 64, 1.0, 1.0)) < 1e-5); // ...and it got there, exactly
        // RELEASE turned in the middle of the way back: the level carries on from where it is, faster.
        std::unique_ptr<Effect> slow = fresh(EffectKind::Duck, 1.f, 1.f);
        io.l.assign(48000, 1.f);
        io.r.assign(48000, 1.f);
        slow->drumHits(1u);
        run(*slow, io, 64, 4864);
        const float was = io.l[4863];
        slow->setParam(1, duckRelease(0.1));
        run(*slow, io, 4864, 19264);
        CHECK(was < 0.2f && std::fabs(io.l[4864] - was) < 1e-3f && largestJump(io.l, 4800, 19264) < 2.f / 4800.f * 1.2f);
        CHECK(io.l[4864 + 6000] == 1.f && io.l[4864 + 3360] < 1.f && io.l[19263] == 1.f); // back in about the new 100 ms, not the old second
        // ...and the speed itself glides: just after the turn it is still climbing nearly as slowly as before, not ten times as fast.
        const float slopeBefore = io.l[4863] - io.l[4862], slopeAfter = io.l[4864 + 9] - io.l[4864 + 8];
        CHECK(slopeBefore > 0.f && slopeAfter > slopeBefore && slopeAfter < 2.f * slopeBefore && io.l[4864 + 2000] - io.l[4864 + 1999] > 5.f * slopeBefore);
        // At rest a turned setting is simply there: the next hit dips by the new AMOUNT from its first sample.
        std::unique_ptr<Effect> rest = fresh(EffectKind::Duck, 0.2f);
        Stereo quiet(640);
        rest->process(quiet.l.data(), quiet.r.data(), 640);
        rest->setParam(0, 1.f);
        const std::vector<float> left = duckedOnes(*rest, 640, {0});
        CHECK(std::fabs(left[0] - (1.0 - 1.0 / kDuckFall)) < 1e-6 && left[kDuckFall - 1] == 0.f);
    }

    // ---- reset: whatever it was doing, it is at rest
    {
        std::unique_ptr<Effect> duck = fresh(EffectKind::Duck, 1.f, 1.f);
        duckedOnes(*duck, 640, {0});
        CHECK(duck->meter() > 0.f);
        duck->reset();
        CHECK(duck->meter() == 0.f);
        const std::vector<float> after = duckedOnes(*duck, 640, {});
        for (float v : after) CHECK(v == 1.f);
        // A hit told and then a reset: forgotten.
        duck->drumHits(1u);
        duck->reset();
        CHECK(duckedOnes(*duck, 640, {})[200] == 1.f);
        // In the middle of the fall: it stops there.
        duckedOnes(*duck, 64, {0});
        duck->reset();
        for (float v : duckedOnes(*duck, 640, {})) CHECK(v == 1.f);
    }
    // ---- at another sample rate the times are the same times: 3 ms down, RELEASE back
    {
        std::unique_ptr<Effect> duck = makeEffect(EffectKind::Duck, 44100.f, 120.f);
        duck->setParam(0, 1.f);
        duck->setParam(1, duckRelease(0.1));
        const std::vector<float> left = duckedOnes(*duck, 8820, {0});
        long bottom = -1, back = -1;
        for (std::size_t i = 0; i < left.size(); ++i) {
            if (bottom < 0 && left[i] == 0.f) bottom = static_cast<long>(i);
            if (bottom >= 0 && back < 0 && left[i] == 1.f) back = static_cast<long>(i);
        }
        CHECK(bottom >= 131 && bottom <= 133 && back - bottom >= 4390 && back - bottom <= 4412); // 132.3 samples, then 4410
    }

    // ---- what it shows: the most it dipped in the last block, in dB
    {
        std::unique_ptr<Effect> duck = fresh(EffectKind::Duck, 0.5f, 1.f);
        duckedOnes(*duck, 256, {0}, 1u, 256); // the block that holds the bottom of the fall
        CHECK(std::fabs(duck->meter() - 6.0206f) < 0.01f);
        duckedOnes(*duck, 24000, {});
        CHECK(duck->meter() > 0.5f && duck->meter() < 3.f); // half way back in time, a quarter of the dip is left: 1.2 dB
        duckedOnes(*duck, 48000, {});
        CHECK(duck->meter() == 0.f);
        std::unique_ptr<Effect> all = fresh(EffectKind::Duck, 1.f, 1.f);
        duckedOnes(*all, 256, {0}, 1u, 256);
        CHECK(all->meter() == 60.f); // right down: "a lot", not infinity
        std::unique_ptr<Effect> some = fresh(EffectKind::Duck, 0.9f, 1.f);
        duckedOnes(*some, 256, {0}, 1u, 256);
        CHECK(std::fabs(some->meter() - 20.f) < 0.01f);
    }

    // ==== in the engine ====
    // ---- what a slot is told: the first drum track's hits, on their own sample
    {
        std::unique_ptr<Engine> engine(new Engine);
        HitWatch* watch = new HitWatch;
        HitWatch* master = new HitWatch;
        HitWatch* bus = new HitWatch;
        CHECK(engine->addSynthTrack(1, SynthKind::Phazed));
        engine->setTrackEffect(1, 2, std::unique_ptr<Effect>(watch));
        engine->setMasterEffect(1, std::unique_ptr<Effect>(master));
        engine->setBusEffect(0, std::unique_ptr<Effect>(bus));
        engine->send(make(Command::SetSend, 0, 0, 0, 1.f));
        engine->send(make(Command::SetStep, 0, 0, 0, 1.f));
        engine->send(make(Command::SetStep, 0, 0, 8, 0.01f)); // a ghost of a hit is a hit
        engine->send(make(Command::SetStep, 0, 3, 4, 1.f));
        engine->send(make(Command::SetStep, 0, 7, 4, 1.f));
        engine->send(make(Command::SetStep, 0, 5, 12, 1.f));
        engine->send(make(Command::SetStepChance, 0, 5, 12, 0.f)); // never played: never told
        engine->send(make(Command::SetStep, 0, 2, 10, 1.f));
        engine->send(make(Command::SetStepNudge, 0, 2, 10, 0.25f)); // late by a quarter of a step
        engine->send(make(Command::SetStep, 0, 1, 14, 1.f));
        engine->send(make(Command::SetStepNudge, 0, 1, 14, -0.5f)); // early by half a step
        engine->send(make(Command::SetStep, 0, 6, 6, 1.f));
        Command fx = make(Command::SetStepFx, 0, 6, 6);
        fx.d = 4; // a ratchet of four: four hits
        engine->send(fx);
        engine->send(make(Command::SetLaneLevel, 0, 0, 0, 0.f)); // turned right down: it is the hit that counts, not the sound
        engine->send(make(Command::Play, 0, 0, 1));
        for (int done = 0, size = 37; done < 16 * kStepFrames; done += size, size = size % 301 + 64) leftOf(*engine, done + size > 16 * kStepFrames ? 16 * kStepFrames - done : size);
        const std::vector<std::pair<long, unsigned>> want = {
            {0, 1u}, {4 * kStepFrames, 0x88u}, {6 * kStepFrames, 0x40u}, {6 * kStepFrames + 1500, 0x40u}, {6 * kStepFrames + 3000, 0x40u}, {6 * kStepFrames + 4500, 0x40u},
            {8 * kStepFrames, 1u}, {10 * kStepFrames + 1500, 4u}, {13 * kStepFrames + 3000, 2u},
        };
        CHECK(watch->heard == want);
        CHECK(master->heard == want);  // the master's slots are told too
        CHECK(bus->heard.empty() && bus->frames > 0); // a bus is not (no DUCK can be on one), though it ran
        CHECK(effectBus(EffectKind::Duck) == -1 && !engine->setEffect(kEchoBus, 0, EffectKind::Duck) && !engine->setEffect(kSpaceBus, 0, EffectKind::Duck));
        // Stopped, a hit played by hand is told on the first frame of the next render; a ratchet's later hits on theirs.
        engine->send(make(Command::Stop));
        leftOf(*engine, 48000);
        watch->heard.clear();
        const long from = watch->frames;
        engine->send(make(Command::Trigger, 0, 3, 0, 0.8f));
        Command roll = make(Command::Trigger, 0, 5, 0, 0.8f);
        roll.bar = 2;
        engine->send(roll);
        leftOf(*engine, 300);
        leftOf(*engine, 9000);
        const std::vector<std::pair<long, unsigned>> hand = {{from, 0x28u}, {from + 3000, 0x20u}};
        CHECK(watch->heard == hand);
        // A hit on another drum track is not told: only the first one's are.
        CHECK(engine->addDrumTrack(2));
        leftOf(*engine, 64);
        watch->heard.clear();
        engine->send(make(Command::Trigger, 2, 0, 0, 0.8f));
        leftOf(*engine, 640);
        CHECK(watch->heard.empty());
        // ...until it IS the first: the drums on track 1 go, and track 3's are the first there are.
        CHECK(engine->removeTrack(0));
        leftOf(*engine, 640);
        const long now = watch->frames;
        engine->send(make(Command::Trigger, 2, 4, 0, 0.8f));
        leftOf(*engine, 640);
        const std::vector<std::pair<long, unsigned>> third = {{now, 0x10u}};
        CHECK(watch->heard == third);
        // With no drums left at all nothing is told, and the last hit is not told again and again.
        engine->send(make(Command::Trigger, 2, 1, 0, 0.8f));
        leftOf(*engine, 64);
        CHECK(watch->heard.size() == 2);
        CHECK(engine->removeTrack(2));
        leftOf(*engine, 640);
        CHECK(watch->heard.size() == 2);
        engine->collectGarbage();
    }
    // ---- a DUCK in a slot: the dip starts on the hit's own sample, however the audio is asked for
    {
        DuckRig rig(0.75f, duckRelease(0.1)), plain(0.f, -1.f, 0, false);
        for (DuckRig* r : {&rig, &plain}) {
            r->step(0, 0);
            r->step(0, 4);
            r->step(3, 6); // another lane: nothing
            r->step(0, 9);
            r->engine->send(make(Command::SetStepNudge, 0, 0, 9, 0.25f));
            r->engine->send(make(Command::SetTrackHeard, 1, 0));
            r->play();
        }
        const std::vector<float> left = rig.left(16 * kStepFrames), whole = plain.left(16 * kStepFrames);
        for (float v : whole) CHECK(std::fabs(v - 1.f) < 1e-6f);
        const std::vector<long> hits = {0, 4 * kStepFrames, 9 * kStepFrames + 1500};
        double off = 0.0;
        for (std::size_t i = 0; i < left.size(); ++i) {
            double want = 1.0;
            for (long hit : hits) want = std::fmin(want, duckGain(static_cast<long>(i) - hit, 0.75, 0.1));
            off = std::fmax(off, std::fabs(left[i] - want));
        }
        CHECK(off < 3e-4);
        CHECK(left[0] < 1.f && left[4 * kStepFrames - 1] > 0.9999f && left[4 * kStepFrames] < 0.9999f); // from the very sample, not the block after
        // The screen can see it: the dB it is dipping, through the engine.
        DuckRig seen(0.5f, 1.f);
        seen.step(0, 0);
        seen.play();
        seen.left(2048);
        CHECK(seen.engine->effectMeter(0, 1) > 3.f && seen.engine->effectMeter(0, 1) < 6.1f && seen.engine->effectMeter(0, 0) == 0.f);
    }
    // ---- on the master: the whole mix dips
    {
        std::unique_ptr<Engine> engine(new Engine);
        engine->setTrackEffect(0, 0, std::unique_ptr<Effect>(new Flat));
        engine->setMasterEffect(0, fresh(EffectKind::Duck, 1.f, duckRelease(0.05), duckLane(2)));
        engine->send(make(Command::SetStep, 0, 2, 2, 1.f));
        engine->send(make(Command::Play, 0, 0, 1));
        const std::vector<float> left = leftOf(*engine, 4 * kStepFrames);
        CHECK(std::fabs(left[2 * kStepFrames - 1] - kTrackLevel) < 1e-6 && left[2 * kStepFrames + kDuckFall - 1] == 0.f && std::fabs(left[2 * kStepFrames + kDuckFall + 2400] - kTrackLevel) < 1e-6);
        CHECK(engine->setEffect(kMasterTrack, 1, EffectKind::Duck)); // and by the usual way in
    }
    // ---- one that is fading out of its slot still hears the hits (it is still sounding)
    {
        DuckRig rig(1.f, 1.f);
        leftOf(*rig.engine, 640);
        rig.engine->send(make(Command::Trigger, 0, 0, 0, 0.8f));
        CHECK(rig.engine->setEffect(0, 1, EffectKind::None));
        const std::vector<float> left = rig.left(kFade + 64);
        // The fall is over 3 ms in; the old effect is 70% of the sound then.
        CHECK(std::fabs(left[kDuckFall - 1] - (1.0 - (1.0 - static_cast<double>(kDuckFall) / kFade))) < 0.01);
        CHECK(std::fabs(left[kFade + 10] - 1.f) < 1e-6f);
        rig.engine->collectGarbage();
    }
    // ---- with the drums muted: another track still dips (it is keyed by the hit, not the sound)
    for (int heard = 0; heard < 2; ++heard) {
        std::unique_ptr<Engine> engine(new Engine);
        CHECK(engine->addSynthTrack(1, SynthKind::Phazed));
        engine->setTrackEffect(1, 0, std::unique_ptr<Effect>(new Flat));
        engine->setTrackEffect(1, 1, fresh(EffectKind::Duck, 1.f, duckRelease(0.05)));
        engine->send(make(Command::SetStep, 0, 0, 1, 1.f));
        engine->send(make(Command::SetTrackHeard, 0, heard));
        engine->send(make(Command::SetLaneLevel, 0, 0, 0, 0.f)); // (and silent either way, so that only track 2 is in what is measured)
        engine->send(make(Command::Play, 0, 0, 1));
        const std::vector<float> left = leftOf(*engine, 3 * kStepFrames);
        CHECK(std::fabs(left[kStepFrames - 1] - kTrackLevel) < 1e-6 && left[kStepFrames + kDuckFall - 1] == 0.f && std::fabs(left[kStepFrames + kDuckFall + 2400] - kTrackLevel) < 1e-6);
    }
    // ---- the same on any number of helpers, and twice from fresh, to the last bit
    {
        const std::vector<float> alone = duckSong(0);
        CHECK(peakOf(alone) > 0.1f && alone.size() > 500000);
        for (float v : alone) {
            if (v != v || v == 99.f) {
                CHECK(!"a sample that is not a number, or was never written");
                break;
            }
        }
        CHECK(duckSong(0) == alone);
        for (int helpers : {1, 2, 3}) CHECK(duckSong(helpers) == alone);
        // And it is ducking: the song without them is louder.
        const std::vector<float> dry = duckSong(0, false);
        CHECK(dry.size() == alone.size() && rmsOf(alone) < 0.9 * rmsOf(dry));
    }
}

// ---- A TAIL ALWAYS ENDS -------------------------------------------------------------------------

// A track's sound for these: full-scale noise for `frames`, then nothing at all.
struct Burst : Effect {
    long left;
    Noise noise{4242u};
    explicit Burst(long frames) : left(frames) {}
    void setParam(int, float) override {}
    void process(float* l, float* r, int n) override {
        for (int i = 0; i < n; ++i) {
            l[i] = r[i] = left > 0 ? noise.next() : 0.f;
            if (left > 0) --left;
        }
    }
};
// A quarter of a second of full-scale noise is sent to a bus that holds `kind`, set as `settings`
// say (its LEVEL full). From the last sample sent: how many seconds until the bus is at rest (its
// tail under kBusQuiet for kBusRestSeconds, and the effect cleared). `most`: give up there.
static double secondsToRest(EffectKind kind, const float* settings, float tempo, double most) {
    const int bus = effectBus(kind), sent = 12000;
    std::unique_ptr<Engine> engine(new Engine);
    engine->setTrackEffect(0, 0, std::unique_ptr<Effect>(new Burst(sent)));
    engine->send(make(Command::SetTempo, 0, 0, 0, tempo));
    engine->send(make(Command::SetTrackLevel, 0, 0, 0, 1.f));
    CHECK(bus >= 0 && engine->setEffect(busTrack(bus), 0, kind));
    for (int i = 0; i < effectInfo(kind).params; ++i)
        if (i != effectMixParam(kind)) engine->send(make(Command::SetEffectParam, busTrack(bus), 0, i, settings[i]));
    engine->send(make(Command::SetSend, 0, bus, 0, 1.f));
    std::vector<float> out(2 * 4800);
    engine->render(out.data(), 4800);
    engine->render(out.data(), 4800);
    engine->render(out.data(), 2400);
    CHECK(engine->busAwake(bus));
    double seconds = 0.0;
    while (engine->busAwake(bus) && seconds < most) {
        engine->render(out.data(), 4800);
        seconds += 0.1;
    }
    return seconds;
}

// EVERY EFFECT A BUS CAN HOLD DIES AWAY, at every setting, at the slowest tempo (where echoes are
// furthest apart): a bus always comes to rest, and a bounce always ends. kLongestTailSeconds is
// the promise; these are the times behind it, the worst of each effect's settings at 0, 50% and
// 100% each, in seconds from the last sound sent to the bus at rest (which is ten seconds after
// its tail has fallen 120 dB under full):
static void testATailAlwaysEnds() {
    double longest = 0.0;
    for (int k = 1; k < kEffectKinds; ++k) {
        const EffectKind kind = static_cast<EffectKind>(k);
        if (effectBus(kind) < 0) continue;
        const EffectInfo& info = effectInfo(kind);
        const int mix = effectMixParam(kind);
        int free = 0;
        for (int i = 0; i < info.params; ++i) free += i != mix ? 1 : 0;
        double worst = 0.0;
        float worstAt[kEffectParams] = {};
        int cases = 1;
        for (int i = 0; i < free; ++i) cases *= 3;
        for (int c = 0; c < cases; ++c) {
            float settings[kEffectParams] = {};
            for (int i = 0, digit = c; i < info.params; ++i) {
                if (i == mix) continue;
                settings[i] = 0.5f * static_cast<float>(digit % 3);
                digit /= 3;
            }
            const double seconds = secondsToRest(kind, settings, kMinTempo, kLongestTailSeconds + 60.0);
            CHECK(seconds < kLongestTailSeconds);
            if (seconds > worst) {
                worst = seconds;
                for (int i = 0; i < kEffectParams; ++i) worstAt[i] = settings[i];
            }
        }
        SAY("tail     %-7s at rest %.1f s after the last sound, at its worst (settings %.0f%% %.0f%% %.0f%% %.0f%%, %g BPM)\n", info.name, worst, worstAt[0] * 100.0, worstAt[1] * 100.0, worstAt[2] * 100.0, worstAt[3] * 100.0, static_cast<double>(kMinTempo));
        longest = std::fmax(longest, worst);
    }
    SAY("tail     the longest of all: %.1f s (kLongestTailSeconds is %.0f)\n", longest, static_cast<double>(kLongestTailSeconds));
    CHECK(longest > 0.8 * kLongestTailSeconds); // and the promise is not far over what is measured
}

// TAPE ALWAYS ENDS, and until it is left alone it is as it was. (The hold is 30 s, the tired
// FEEDBACK 90%, sound coming in is anything over 80 dB under full: tape.cpp, "IT ALWAYS ENDS".)
static void testTapeAlwaysEnds() {
    const EffectKind tape = EffectKind::Tape;
    const std::size_t second = 48000;
    const auto level = [&](const std::vector<float>& v, double from, double to) { return rmsOf(v, static_cast<std::size_t>(from * 48000.0), static_cast<std::size_t>(to * 48000.0)); };
    const auto burst = [&](std::size_t seconds, std::size_t at = 0) {
        std::vector<float> in(seconds * second, 0.f);
        Noise noise(31u);
        for (std::size_t i = 0; i < 12000; ++i) in[at + i] = 0.5f * noise.next();
        return in;
    };
    CHECK(reads(tape, 1, 1.f) == "120%" && reads(tape, 1, 0.75f) == "90%"); // FEEDBACK reads what it does while sound comes in

    // ---- FEEDBACK at 120%, a sixteenth, a burst and then nothing: it howls at one level for thirty
    // seconds (as it always did), and then falls, each echo nine tenths of the last (7.3 dB a second
    // at a sixteenth), smoothly, to nothing at all.
    //   AGE     10 to 20 s   28 to 30 s   32 to 33 s   a second on from 40 s   silent from
    //   0%        0.79         0.80         0.46         -7.7 dB                 68.7 s
    //   35%       0.43         0.44         0.24         -7.9 dB                 67.0 s
    //   100%      0.18         0.18         0.09         -9.2 dB                 61.5 s
    // (Silent is the exact zero: the tape asleep, 240 dB down and a tape's length more. It is 120 dB down, where a bus rests, by 48 s.)
    for (float age : {0.f, 0.35f, 1.f}) {
        const std::vector<float> in = burst(90);
        const std::vector<float> wet = wetOf(*fresh(tape, 0.f, 1.f, age, 1.f), in);
        const double early = level(wet, 10, 20), held = level(wet, 28, 30), falling = level(wet, 32, 33), later = dB(level(wet, 41, 42) / level(wet, 40, 41));
        std::size_t last = 0;
        for (std::size_t i = 0; i < wet.size(); ++i) last = wet[i] != 0.f ? i : last;
        SAY("tape     ends: age %3.0f%%: level %.3f from 10 to 20 s, %.3f from 28 to 30 s, %.3f from 32 to 33 s; %.2f dB a second from 40 s; silent from %.1f s\n", age * 100.0, early, held, falling, later,
            static_cast<double>(last) / 48000.0);
        CHECK(std::fabs(dB(held / early)) < 0.2);                       // thirty seconds of singing, at one level
        CHECK(falling < 0.9 * held && falling > 0.4 * held);            // then it eases down: not a cut
        CHECK(later < -7.3 && later > (age < 0.5f ? -8.1 : -9.6));      // and falls at nine tenths an echo (-7.32 dB a second), and more off the notes the cuts take
        CHECK(level(wet, 47, 48) < 1e-5 * held && level(wet, 44, 45) > 1e-6); // 120 dB under full by 48 s, and not cut short on the way
        CHECK(level(wet, 80, 90) == 0.0 && last > 58 * second && last < 74 * second); // gone, to the exact zero (asleep)
        // No click where the fall starts: no step larger than the howl's own.
        CHECK(largestJump(wet, 30 * second, 40 * second) <= 1.02f * largestJump(wet, 20 * second, 30 * second));
        float smallest = 1.f;
        for (float v : wet) smallest = v != 0.f ? std::fmin(smallest, std::fabs(v)) : smallest;
        CHECK(smallest > 1e-30f); // and nothing on the way was near too small to hold
    }
    // ---- As long as sound keeps coming in it never tires: a click every 20 seconds (40 dB down)
    // and it is howling as loud after 100 seconds as after 10. Clicks too faint to be "sound
    // coming in" (86 dB down) do not hold it: it is left alone, and ends.
    for (float click : {0.01f, 5e-5f}) {
        std::vector<float> in = burst(110);
        for (std::size_t at = 20 * second; at < in.size(); at += 20 * second) in[at] = click;
        const std::vector<float> wet = wetOf(*fresh(tape, 0.f, 1.f, 0.f, 1.f), in);
        if (click > 1e-4f) CHECK(std::fabs(dB(level(wet, 90, 100) / level(wet, 10, 20))) < 0.2 && std::fabs(dB(level(wet, 50, 60) / level(wet, 10, 20))) < 0.2);
        else CHECK(level(wet, 60, 70) < 1e-4 && level(wet, 28, 30) > 0.5);
    }
    // ...and just over the line it is held: 78 dB down is sound, 82 dB down is not.
    for (float click : {1.26e-4f, 0.8e-4f}) {
        std::vector<float> in = burst(60);
        for (std::size_t at = 20 * second; at < in.size(); at += 5 * second) in[at] = in[at + 1] = click;
        const std::vector<float> wet = wetOf(*fresh(tape, 0.f, 1.f, 0.f, 1.f), in);
        CHECK(click > 1e-4f ? std::fabs(dB(level(wet, 50, 60) / level(wet, 10, 20))) < 0.2 : level(wet, 55, 60) < 1e-3);
    }
    // ---- Sound coming in again wakes a tired loop: FEEDBACK is back at what it reads, and it builds again.
    {
        std::vector<float> in = burst(80);
        in[37 * second] = 0.01f; // falling by now (30 s of hold, and 7 more)
        const std::vector<float> wet = wetOf(*fresh(tape, 0.f, 1.f, 0.f, 1.f), in);
        const double howl = level(wet, 10, 20);
        CHECK(level(wet, 36, 37) < 0.3 * howl && std::fabs(dB(level(wet, 50, 60) / howl)) < 0.3); // down, then all the way back up
        CHECK(level(wet, 64, 67) > 0.5 * howl && level(wet, 76, 80) < 0.1 * howl);               // held thirty seconds from THAT click, and then it tires again
        CHECK(largestJump(wet, 37 * second, 40 * second) <= 1.02f * largestJump(wet, 20 * second, 30 * second));
        CHECK(level(wet, 38.0, 38.5) > 1.5 * level(wet, 37.0, 37.5)); // at once (20 ms), not as slowly as it tired: a second on it is well up again
    }
    // A tired loop that has gone to sleep wakes as one fresh from the box, whatever wakes it: a click
    // too faint to count as "sound coming in" gets its thirty seconds of full FEEDBACK all the same.
    // (With AGE up too: the wow starts again from its first point.)
    for (float age : {0.f, 0.35f}) {
        std::unique_ptr<Effect> slept = fresh(tape, 0.f, 1.f, age, 1.f), box = fresh(tape, 0.f, 1.f, age, 1.f);
        const std::vector<float> first = wetOf(*slept, burst(90));
        CHECK(first.back() == 0.f && level(first, 10, 20) > 0.3);
        std::vector<float> faint(20 * second, 0.f);
        faint[0] = 2e-5f;
        const std::vector<float> a = wetOf(*slept, faint), b = wetOf(*box, faint);
        float apart = 0.f;
        for (std::size_t i = 0; i < a.size(); ++i) apart = std::fmax(apart, std::fabs(a[i] - b[i]));
        CHECK(apart < 1e-9f && level(a, 10, 11) > 10.0 * level(a, 1, 2) && level(a, 10, 11) > 1e-5); // and it is building
    }
    // ---- What each echo is of the last, at 1 kHz, before the hold is up and long after. A half
    // note at 40 BPM: an echo every three seconds, a small click (far under the ceiling), AGE 0.
    //   FEEDBACK   reads    3 to 9 s    66 to 72 s
    //   75%         90%      0.900       0.900     never touched: the same to five places
    //   50%         60%      0.600       (gone)
    //   79%         95%      0.950       0.900
    //   100%       120%      1.200       0.900
    {
        const std::size_t every = 144000;
        struct Row { float feedback; double reads; bool touched; };
        for (const Row& row : {Row{0.75f, 0.9, false}, Row{0.5f, 0.6, false}, Row{0.95f / 1.2f, 0.95, true}, Row{1.f, 1.2, true}}) {
            const std::vector<float> ir = clickOf(*fresh(tape, 1.f, row.feedback, 0.f, 1.f, 40.f), 78.0, 0.002f);
            const double before = echoGainAt(ir, every, 1000.0, 1), after = echoGainAt(ir, every, 1000.0, 22), between = echoGainAt(ir, every, 1000.0, 9);
            SAY("tape     ends: FEEDBACK %3.0f%%: each echo x %.4f at 6 s, x %.4f at 27 s, x %.4f at 69 s\n", row.reads * 100.0, before, between, after);
            CHECK(std::fabs(dB(before / row.reads)) < 0.05 && std::fabs(dB(between / before)) < 0.01); // as it reads, right up to the hold's end
            if (row.reads >= 0.9) CHECK(std::fabs(dB(after / 0.9)) < 0.05);                            // and after it: 90%, or what it was if that is less
            if (!row.touched && row.reads >= 0.9) CHECK(std::fabs(after / before - 1.0) < 2e-5);
            // A FEEDBACK under 90% is not brought UP to it either: at 60% the thirteenth echo is still 0.6 of the twelfth (at 39 s).
            if (row.reads < 0.9) CHECK(std::fabs(dB(echoGainAt(ir, every, 1000.0, 12) / before)) < 0.05);
        }
    }
    // ---- The line itself. A FEEDBACK that reads 90% is multiplied by exactly 1 (not by a hair
    // under it: 1.2f * 0.75f is 0.90000004 and 0.9f is 0.89999998, so comparing what it READS
    // touched 90% itself). Whatever way the setting gets to 75%, by the D-pad's notches of 5% too.
    {
        float byNotches = 0.4f; // the default, and seven pushes up
        for (int i = 0; i < 7; ++i) byNotches = std::floor(byNotches / 0.05f + 1.001f) * 0.05f;
        float bySums = 0.4f;
        for (int i = 0; i < 7; ++i) bySums += 0.05f; // 0.75000006: it still reads 90%
        CHECK(reads(tape, 1, byNotches) == "90%" && reads(tape, 1, bySums) == "90%");
        for (float at : {0.f, 0.4f, 0.5f, 0.74f, 0.75f, byNotches, bySums}) CHECK(fx::tapeTire(at) == 1.f);
        CHECK(fx::tapeTire(1.f) == 0.9f / 1.2f && fx::tapeTire(0.95f / 1.2f) < 0.95f && fx::tapeTire(0.95f / 1.2f) > 0.94f);
        CHECK(reads(tape, 1, 0.76f) == "91%" && fx::tapeTire(0.76f) < 0.99f && fx::tapeTire(0.76f) > 0.98f); // the first setting that reads over 90% is brought down to it
    }
    // The way there, a sample at a time: down gently (most of the way in two seconds), up at once
    // (20 ms), and it LANDS both ways. A fraction of what is left only ever creeps closer: it stood
    // still a hair short, and a loop fed again was then never quite the FEEDBACK it reads.
    {
        const float tired = fx::tapeTire(1.f);
        float down = 1.f, up = tired;
        long downAt = 0, upAt = 0, halfDown = 0, halfUp = 0;
        for (long i = 1; i <= 40 * 48000 && down != tired; ++i) {
            down = fx::tapeTireStep(down, tired, 48000.f), downAt = i;
            if (!halfDown && down < 0.5f * (1.f + tired)) halfDown = i;
        }
        for (long i = 1; i <= 40 * 48000 && up != 1.f; ++i) {
            up = fx::tapeTireStep(up, 1.f, 48000.f), upAt = i;
            if (!halfUp && up > 0.5f * (1.f + tired)) halfUp = i;
        }
        SAY("tape     ends: the multiplier is half way down after %.2f s and there after %.1f s; half way up after %.1f ms and there after %.2f s\n", halfDown / 48000.0, downAt / 48000.0, halfUp / 48.0, upAt / 48000.0);
        CHECK(down == tired && up == 1.f);                                   // exactly
        CHECK(downAt < 30 * 48000 && upAt < 48000);                          // and soon: 7.4 s down (the last of it far too small to hear), 0.17 s up
        CHECK(std::labs(halfDown - 66542) < 500 && std::labs(halfUp - 665) < 10); // half way in 1.39 s (2 s x ln 2) and in 13.9 ms
        CHECK(fx::tapeTireStep(1.f, 1.f, 48000.f) == 1.f && fx::tapeTireStep(tired, tired, 48000.f) == tired); // at rest it stays
    }
    // Sound on one side only is sound coming in.
    for (int side = 0; side < 2; ++side) {
        Stereo io(110 * second);
        io.l = io.r = burst(110);
        for (std::size_t at = 20 * second; at < io.frames(); at += 20 * second) (side ? io.r : io.l)[at] = 0.01f;
        through(*fresh(tape, 0.f, 1.f, 0.f, 1.f), io);
        CHECK(std::fabs(dB(level(side ? io.l : io.r, 90, 100) / level(side ? io.l : io.r, 10, 20))) < 0.2); // (listened to on the other side)
        // ...and it wakes a sleeping tape by itself: its echoes are there, on its side only.
        Stereo one(4 * second);
        const std::vector<float> sound = burst(4);
        (side ? one.r : one.l) = sound;
        through(*fresh(tape, 0.f, 0.5f, 0.f, 1.f), one);
        std::vector<float>& heard = side ? one.r : one.l;
        for (std::size_t i = 0; i < heard.size(); ++i) heard[i] -= sound[i];
        CHECK(level(heard, 0.5, 2) > 0.01 && level(side ? one.l : one.r, 0, 4) == 0.0);
    }
    // ---- However it is cut into blocks, the same to the last bit: through the hold, the tiring,
    // the fall and into sleep. (The count of time left alone went up a block at a time and the ease
    // down was a glide a block: blocks of 64 and of 48 were the same for 30.47 s and then up to
    // 5.8e-5 apart, so a bounce and live play differed in a tired TAPE's tail.) And with AGE up:
    // the wow was a sine worked out at each END OF A BLOCK and joined by a straight line, so its
    // shape was the block's (apart from 0.15 s, and by 0.05 once it howled).
    // The second sound is too faint to be "coming in" and wakes the sleeping tape part way through
    // a block: the thirty seconds count from that sample, not from the block's first.
    struct Cut { float feedback, age; };
    for (const Cut& c : {Cut{1.f, 0.f}, Cut{0.8f, 0.f}, Cut{1.f, 0.35f}, Cut{0.8f, 1.f}}) {
        const float feedback = c.feedback;
        std::vector<float> in(150 * second, 0.f);
        Noise noise(31u);
        for (std::size_t i = 0; i < 4800; ++i) in[1000 + i] = 0.5f * noise.next();
        in[75 * second + 1237] = 5e-5f;
        std::vector<float> ways[4];
        const std::size_t sizes[4] = {64, 48, 0, 256}; // 0: odd sizes, 1 to 61 in turn
        for (int way = 0; way < 4; ++way) {
            std::unique_ptr<Effect> t = fresh(tape, 0.f, feedback, c.age, 1.f);
            Stereo io(in.size());
            io.l = io.r = in;
            for (std::size_t at = 0, n = sizes[way] ? sizes[way] : 1; at < io.frames(); at += n, n = sizes[way] ? sizes[way] : n % 61 + 1) {
                if (at + n > io.frames()) n = io.frames() - at;
                t->process(io.l.data() + at, io.r.data() + at, static_cast<int>(n));
            }
            ways[way] = io.l;
        }
        std::size_t firstApart = in.size();
        float apart = 0.f;
        for (int way = 1; way < 4; ++way)
            for (std::size_t i = 0; i < in.size(); ++i)
                if (ways[way][i] != ways[0][i]) firstApart = std::min(firstApart, i), apart = std::fmax(apart, std::fabs(ways[way][i] - ways[0][i]));
        SAY("tape     ends: FEEDBACK %3.0f%%, AGE %3.0f%%: cut into blocks four ways, first apart at %.2f s, by %g at most\n", feedback * 120.0, c.age * 100.0, static_cast<double>(firstApart) / 48000.0, static_cast<double>(apart));
        CHECK(firstApart == in.size());
        // (And it did all of it: howled, tired, slept, was woken by the faint sound and built again, tired again.)
        if (feedback == 1.f && c.age == 0.f) CHECK(level(ways[0], 20, 30) > 0.5 && level(ways[0], 70, 75) == 0.0 && level(ways[0], 100, 105) > 0.5 && level(ways[0], 140, 150) < 1e-6);
    }
    // ---- On a bus it is the same loop: the bus comes to rest (testATailAlwaysEnds has every setting; this is the howl by itself).
    {
        const float howl[4] = {0.f, 1.f, 0.f, 1.f};
        const double seconds = secondsToRest(tape, howl, 120.f, 200.0);
        SAY("tape     ends: on a bus, a sixteenth at 120 BPM, FEEDBACK 120%%: at rest %.1f s after the last sound\n", seconds);
        CHECK(seconds > 40.0 && seconds < 70.0); // 30 s held, about 2 s easing, 16 s falling 120 dB, 10 s of quiet before the bus rests: 58.6
    }
}

// ---- PING ---------------------------------------------------------------------------------------

// Both sides of what came out, added: every echo in one run, whichever side it landed on.
static std::vector<float> bothOf(const Stereo& io) {
    std::vector<float> v(io.frames());
    for (std::size_t i = 0; i < v.size(); ++i) v[i] = io.l[i] + io.r[i];
    return v;
}
// Is every sample from `from` up to `to` an exact zero?
static bool silentIn(const std::vector<float>& v, std::size_t from, std::size_t to) {
    for (std::size_t i = from; i < to && i < v.size(); ++i)
        if (v[i] != 0.f) return false;
    return true;
}
static const float kPingMost = 0.9f; // FEEDBACK at full: what each echo is of the last

// PING: a clean echo that bounces from side to side (ping.cpp). The plan's row: when each echo
// lands, and how much quieter; TIME within a sample of the step length at three tempos; each
// repeat down by FEEDBACK within 0.5 dB; echoes swap sides.
static void testPing() {
    const EffectKind ping = EffectKind::Ping, tape = EffectKind::Tape, delay = EffectKind::Delay;
    const EffectInfo& info = effectInfo(ping);
    CHECK(static_cast<int>(ping) == 12 && std::string(info.word) == "ping" && effectFromWord("ping") == ping); // its number and its word: fixed for good
    CHECK(std::string(info.name) == "PING" && std::string(effectFamily(ping)) == "DELAY" && std::string(effectTypeName(ping)) == "PING" && effectTypeIndex(ping) == 2);
    CHECK(info.family == EffectFamily::Delay && effectBus(ping) == 0 && effectMixParam(ping) == 3 && effectMeterParam(ping) == -1);
    CHECK(info.params == 4 && std::string(info.paramNames[0]) == "TIME" && std::string(info.paramNames[1]) == "FEEDBACK" && std::string(info.paramNames[2]) == "TONE" && std::string(info.paramNames[3]) == "MIX");
    CHECK(info.defaults[0] == 0.5625f && info.defaults[1] == 0.5f && info.defaults[2] == 0.6f && info.defaults[3] == 0.35f);
    CHECK(effectChoices(ping, 0) == 8 && effectChoices(ping, 1) == 0 && effectChoices(ping, 2) == 0 && effectChoices(ping, 3) == 0);
    // How it reads. TIME is TAPE's eight; FEEDBACK reads 0 to 100% as CLEAN's does (and does nine tenths of it, kPingMost at full).
    const char* names[8] = {"1/16", "1/8 TRIP", "1/8", "1/4 TRIP", "1/8 DOT", "1/4", "1/4 DOT", "1/2"};
    for (int i = 0; i < 8; ++i) CHECK(reads(ping, 0, tapeTime(i)) == names[i] && reads(ping, 0, tapeTime(i)) == reads(tape, 0, tapeTime(i)));
    CHECK(reads(ping, 0, 0.f) == "1/16" && reads(ping, 0, 1.f) == "1/2" && reads(ping, 0, info.defaults[0]) == "1/8 DOT");
    CHECK(reads(ping, 1, 0.f) == "0%" && reads(ping, 1, 1.f) == "100%" && reads(ping, 1, 0.5f) == "50%" && reads(ping, 2, 0.6f) == "60%" && reads(ping, 3, 0.35f) == "35%" && reads(ping, 3, 1.f) == "100%");
    for (int k = 0; k <= 20; ++k) { // every push of the D-pad reads a round 5%, and reads as CLEAN's at the same place
        char five[8];
        std::snprintf(five, sizeof five, "%d%%", 5 * k);
        CHECK(reads(ping, 1, static_cast<float>(k) / 20.f) == five && reads(ping, 1, static_cast<float>(k) / 20.f) == reads(delay, 1, static_cast<float>(k) / 20.f));
    }

    // WHEN EACH ECHO LANDS, AND ON WHICH SIDE. A click in the middle (both sides alike), FEEDBACK
    // 50% (each echo 0.45 of the last), TONE full. The step length to the sample, at three tempos, each of the eight choices
    // (in thirds of a step: 3 4 6 8 9 12 18 24): the first echo is on the LEFT one TIME after the
    // click and is the click itself, to the bit; the second is on the RIGHT two TIMEs after; the
    // third on the left again; and between its own echoes a side is silent, to the exact zero.
    const int thirds[8] = {3, 4, 6, 8, 9, 12, 18, 24};
    for (float tempo : {90.f, 120.f, 174.f}) {
        for (int i = 0; i < 8; ++i) {
            std::unique_ptr<Effect> p = fresh(ping, tapeTime(i), 0.5f, 1.f, 1.f, tempo);
            const long want = std::lround(thirds[i] * 5.0 / tempo * 48000.0);
            const std::size_t w = static_cast<std::size_t>(want);
            const Stereo io = clickBoth(*p, 4.6 * static_cast<double>(want) / 48000.0, 0.1f, 0.1f);
            CHECK(echoAt(io.l, 0) == want && io.l[w] == 0.1f);          // left first, nothing before it, the click as it was
            CHECK(echoAt(io.r, 0) == 2 * want);                         // right next
            CHECK(echoAt(io.l, w + w / 2) == 3 * want);                 // left again
            CHECK(echoAt(io.r, 2 * w + w / 2) == 4 * want);             // and right
            CHECK(silentIn(io.r, 1, 2 * w) && silentIn(io.l, w + w / 2, 3 * w) && silentIn(io.r, 2 * w + w / 2, 4 * w));
            CHECK(peakAt(io.l, 1, io.frames()) == want && peakAt(io.r, 1, io.frames()) == 2 * want); // each side's first is its loudest
        }
    }
    // A quarter note at 120 is 24000 samples; a dotted eighth (where it starts) 18000.
    CHECK(echoAt(clickOf(*fresh(ping), 0.5, 0.1f), 0) == 18000);

    // ECHOES SWAP SIDES. Noise for 50 ms in the middle, a sixteenth (6000 samples), FEEDBACK 100% (0.9),
    // TONE full: the first eight echoes, each in its own window. All of echo n is on one side (the
    // other is exact zeros there): left for 1, 3, 5, 7 and right for 2, 4, 6, 8.
    //   echo        1      2      3      4      5      6      7      8
    //   side        L      R      L      R      L      R      L      R
    //   level       0.290  0.237  0.196  0.163  0.137  0.116  0.099  0.085   (noise: each 0.9 of the last, less what TONE's
    //                                                                          cut at 18 kHz takes off the top of it)
    // So left and right are never alike: over the whole tail what they share is 0.000 of it.
    {
        Stereo io(60000);
        Noise noise(12u);
        for (std::size_t i = 0; i < 2400; ++i) io.l[i] = io.r[i] = 0.5f * noise.next();
        const Stereo in = io;
        through(*fresh(ping, 0.f, 1.f, 1.f, 1.f), io);
        for (std::size_t i = 0; i < io.frames(); ++i) io.l[i] -= in.l[i], io.r[i] -= in.r[i];
        for (std::size_t n = 1; n <= 8; ++n) {
            const std::vector<float>& on = n % 2 ? io.l : io.r;
            const std::vector<float>& off = n % 2 ? io.r : io.l;
            SAY("ping     echo %d is on the %s: level %.3f there, %.3f on the other side\n", static_cast<int>(n), n % 2 ? "left" : "right", rmsOf(on, n * 6000, n * 6000 + 2400), rmsOf(off, n * 6000, n * 6000 + 2400));
            CHECK(rmsOf(on, n * 6000, n * 6000 + 2400) > 0.07 && silentIn(off, n * 6000, n * 6000 + 2400));
        }
        SAY("ping     left and right over the whole tail: alike %.4f\n", alike(io.l, io.r, 0, io.frames()));
        CHECK(std::fabs(alike(io.l, io.r, 0, io.frames())) < 1e-6);
        // The first echo is the sound that came in, to the bit: nothing is cut on the way to it.
        bool itself = true;
        for (std::size_t i = 0; i < 2400; ++i) itself = itself && io.l[6000 + i] == in.l[i];
        CHECK(itself);
    }
    // What comes in on ONE side bounces all the same, from the left, at half the size (the two
    // sides are halved and added on the way in); and it stays where it was, untouched. Opposite
    // on the two sides, it adds to nothing: no echo at all.
    for (int side = 0; side < 2; ++side) {
        const Stereo io = clickBoth(*fresh(ping, 0.f, 0.5f, 1.f, 1.f), 0.5, side ? 0.f : 0.2f, side ? 0.2f : 0.f);
        CHECK(echoAt(io.l, 0) == 6000 && io.l[6000] == 0.1f && echoAt(io.r, 0) == 12000 && (side ? io.r : io.l)[0] == 0.2f && (side ? io.l : io.r)[0] == 0.f);
    }
    {
        const Stereo io = clickBoth(*fresh(ping, 0.f, 0.5f, 1.f, 1.f), 0.5, 0.2f, -0.2f);
        CHECK(io.l[0] == 0.2f && io.r[0] == -0.2f && echoAt(io.l, 0) == -1 && echoAt(io.r, 0) == -1);
    }

    // HOW MUCH QUIETER EACH ECHO IS: FEEDBACK, as it reads (0 to 100%, doing nine tenths of it), and what TONE's high cut
    // takes (6 dB an octave; its corner 600 Hz at TONE 0, 3.3 kHz at 50%, 4.6 kHz at 60%, 18 kHz
    // at full). A small click, echoes a quarter note apart, both sides added. In dB a repeat,
    // against FEEDBACK:
    //   TONE    corner     the whole echo (its sum)   100 Hz    1 kHz    6 kHz
    //   0%      600 Hz          0.00                   -0.12    -5.77   -19.82
    //   60%     4.6 kHz         0.00                    0.00    -0.19    -4.07
    //   100%    18 kHz          0.00                    0.00    -0.01    -0.28
    // So at 1 kHz each repeat is down by FEEDBACK to within 0.2 dB from TONE 60% up, and the sum
    // of an echo (what TONE spreads out but does not take) by FEEDBACK exactly, at any TONE.
    for (float tone : {0.f, 0.6f, 1.f}) {
        const double corner = 600.0 * std::pow(30.0, tone);
        for (float feedback : {0.25f, 0.5f, 1.f}) {
            const std::vector<float> ir = bothOf(clickBoth(*fresh(ping, tapeTime(5), feedback, tone, 1.f), 3.0, 0.01f, 0.01f));
            const double reads = kPingMost * feedback;
            CHECK(std::fabs(echoGain(ir, 24000, 1) - reads) < 0.002 && std::fabs(echoGain(ir, 24000, 2) - reads) < 0.002 && std::fabs(echoGain(ir, 24000, 3) - reads) < 0.002);
            if (feedback == 0.5f) SAY("ping     tone %3.0f%% (corner %5.0f Hz): each echo's sum x %.4f (FEEDBACK reads 50%%: 0.45)\n", tone * 100.0, corner, echoGain(ir, 24000, 1));
            for (double hz : {100.0, 1000.0, 6000.0}) {
                const double want = reads * cutAt(corner, hz), got = echoGainAt(ir, 24000, hz, 1), next = echoGainAt(ir, 24000, hz, 2);
                if (feedback == 0.5f) SAY("ping     tone %3.0f%% at %5.0f Hz: each echo x %.4f (%.2f dB against FEEDBACK)\n", tone * 100.0, hz, got, dB(got / reads));
                CHECK(std::fabs(dB(got / want)) < 0.1 && std::fabs(dB(next / want)) < 0.1);
                if (tone >= 0.6f && hz == 1000.0) CHECK(std::fabs(dB(got / reads)) < 0.25); // the plan asks 0.5 dB
                if (tone == 1.f && hz <= 1000.0) CHECK(std::fabs(dB(got / reads)) < 0.05);
            }
        }
    }
    // FEEDBACK at 0: one echo, on the left, and no more. TONE at 0: the second echo is spread out and lower.
    {
        const Stereo once = clickBoth(*fresh(ping, tapeTime(5), 0.f, 1.f, 1.f), 2.0, 0.1f, 0.1f);
        CHECK(once.l[24000] == 0.1f && echoAt(once.l, 24000) == -1 && echoAt(once.r, 0) == -1);
        const Stereo dull = clickBoth(*fresh(ping, tapeTime(5), 1.f, 0.f, 1.f), 2.0, 0.1f, 0.1f);
        CHECK(dull.l[24000] == 0.1f && std::fabs(dull.r[48000]) < 0.1f * 0.1f && std::fabs(dull.r[48000]) > 0.01f * 0.1f && dull.r[48100] != 0.f);
    }

    // MIX is how loud the echoes are; the sound itself is not touched. At MIX 50% and at full: the
    // sound that came in is there to the bit until the first echo, and the echoes at 50% are half
    // what they are at full, on both sides. (An echo is late by design; nothing else in here is,
    // so there is no second, late copy of the plain sound to cancel with it.)
    {
        Stereo full(48000), half(0);
        full.l = full.r = sineOf(1000.0, 0.25, 48000);
        const Stereo in = half = full;
        through(*fresh(ping, 0.f, 0.5f, 0.3f, 1.f), full);
        through(*fresh(ping, 0.f, 0.5f, 0.3f, 0.5f), half);
        bool dryWhole = true, halved = true;
        for (std::size_t i = 0; i < 6000; ++i) dryWhole = dryWhole && full.l[i] == in.l[i] && half.l[i] == in.l[i] && half.r[i] == in.r[i];
        for (std::size_t i = 0; i < 12000; ++i) dryWhole = dryWhole && full.r[i] == in.r[i]; // the right side waits twice as long
        for (std::size_t i = 0; i < in.frames(); ++i)
            halved = halved && std::fabs((half.l[i] - in.l[i]) - 0.5f * (full.l[i] - in.l[i])) < 1e-6f && std::fabs((half.r[i] - in.r[i]) - 0.5f * (full.r[i] - in.r[i])) < 1e-6f;
        CHECK(dryWhole && halved && full.l[6001] != in.l[6001] && full.r[12001] != in.r[12001]);
        // At MIX 50% a steady 1 kHz sine and its first echo (a whole number of cycles late) add: 0.25 + 0.125.
        CHECK(std::fabs(partAt(half.l.data() + 6000, 6000, 1000.0) - 0.375) < 0.001);
    }

    // TIME GLIDES, as TAPE's does: turned from a sixteenth to a half note the lines slow to half
    // speed (a 1 kHz sine on them reads 500 Hz) until they are there, and are then exactly a half
    // note; turned back they run at double (2 kHz). Never slower or faster, and never a jump.
    {
        std::unique_ptr<Effect> t = fresh(ping, 0.f, 0.f, 1.f, 1.f), there = fresh(ping, 1.f, 0.f, 1.f, 1.f);
        Stereo io(13 * 48000), other(0);
        io.l = io.r = sineOf(1000.0, 0.25, io.frames());
        other = io;
        const std::vector<float> in = io.l;
        through(*t, io, 0, 48000);
        t->setParam(0, 1.f);
        through(*t, io, 48000, 7 * 48000);
        t->setParam(0, 0.f);
        through(*t, io, 7 * 48000, io.frames());
        through(*there, other, 0, 7 * 48000);
        std::vector<float> wet(io.frames());
        for (std::size_t i = 0; i < wet.size(); ++i) wet[i] = io.l[i] - in[i];
        double slowest = 1e9, fastest = 0.0;
        for (std::size_t at = 48000; at + 2400 <= wet.size(); at += 2400) {
            const double hz = pitchOf(wet, at, at + 2400);
            (at < 7 * 48000 ? slowest : fastest) = at < 7 * 48000 ? std::fmin(slowest, hz) : std::fmax(fastest, hz);
            if (at >= 7 * 48000) CHECK(hz > 990.0);
            else CHECK(hz < 1010.0);
        }
        SAY("ping     TIME turned: the slowest the lines read a 1 kHz sine is %.1f Hz, the fastest %.1f Hz\n", slowest, fastest);
        CHECK(std::fabs(slowest - 500.0) < 5.0 && std::fabs(fastest - 2000.0) < 20.0);
        // Slowing: 42000 samples further away at half a sample a sample is 1.75 s. Still on the way at 1.5 s, there by 6.
        CHECK(pitchOf(wet, 48000 + 72000 - 2400, 48000 + 72000) < 510.0);
        CHECK(std::fabs(pitchOf(wet, 6 * 48000, 7 * 48000) - 1000.0) < 0.01 && std::fabs(pitchOf(wet, 12 * 48000, 13 * 48000) - 1000.0) < 0.01);
        bool arrived = true;
        for (std::size_t i = 7 * 48000 - 4800; i < 7 * 48000; ++i) arrived = arrived && io.l[i] == other.l[i]; // exactly where one that started there is
        CHECK(arrived);
        // ...and back at a sixteenth it is read on the sample again: the sound and itself 6000 samples ago, to the bit.
        // (But where the sine crosses nothing: a sample under 240 dB down went on the line as a zero.)
        bool back = true;
        for (std::size_t i = io.frames() - 4800; i < io.frames(); ++i) back = back && (io.l[i] == in[i] + in[i - 6000] || (std::fabs(in[i - 6000]) < 1e-12f && io.l[i] == in[i]));
        CHECK(back);
        const double roughest = largestJump(io.l, 48000, io.frames()) / (sineStep(1000.0, 0.25) + sineStep(2000.0, 0.25));
        SAY("ping     TIME turned: the largest step is %.2f of a 1 kHz and a 2 kHz sine together\n", roughest);
        CHECK(roughest < 1.02);
        // A new tempo is the same thing: half the tempo, and the lines slow to half speed to get there.
        std::unique_ptr<Effect> slowed = fresh(ping, 0.f, 0.f, 1.f, 1.f);
        Stereo again(4 * 48000);
        again.l = again.r = sineOf(1000.0, 0.25, again.frames());
        through(*slowed, again, 0, 48000);
        slowed->setTempo(60.f);
        through(*slowed, again, 48000, again.frames());
        for (std::size_t i = 0; i < wet.size() && i < again.frames(); ++i) wet[i] = again.l[i] - in[i];
        CHECK(std::fabs(pitchOf(wet, 48000 + 2400, 48000 + 4800) - 500.0) < 5.0 && std::fabs(pitchOf(wet, 3 * 48000, 4 * 48000) - 1000.0) < 0.01);
        CHECK(largestJump(again.l, 48000, again.frames()) / (sineStep(1000.0, 0.25) + sineStep(2000.0, 0.25)) < 1.02);
        // A tempo that is no tempo is not taken.
        std::unique_ptr<Effect> odd = fresh(ping, tapeTime(5), 0.f, 1.f, 1.f);
        odd->setTempo(10.f);
        odd->setTempo(900.f);
        odd->setTempo(std::nanf(""));
        CHECK(echoAt(clickOf(*odd, 0.6, 0.1f), 0) == 24000);
        // And the slowest one that is: half a bar at 20 would not fit on a line, so it is as long as the line allows.
        odd->reset();
        odd->setTempo(20.f);
        odd->setParam(0, 1.f);
        CHECK(echoAt(clickOf(*odd, 3.2, 0.1f), 0) == 144008); // three seconds (half a bar at 40) and the spare of 16, less 8
        // The slowest tempo a song has: a half note at 40 BPM is three seconds, and it fits to the sample.
        CHECK(echoAt(clickOf(*fresh(ping, 1.f, 0.f, 1.f, 1.f, kMinTempo), 3.2, 0.1f), 0) == 144000);
    }

    // IT CANNOT RING FOR GOOD. FEEDBACK at its most (100%: 0.9), a sixteenth, TONE full, a burst of
    // noise and then nothing: eight echoes a second, each nine tenths of the last, is 7.32 dB a
    // second, to nothing at all. Measured: 8.3 dB a second from 2 s (the top of the noise goes
    // faster: TONE's cut, eight times a second), 7.43 from 20 s; silent (the exact zero) from 31.2 s.
    {
        std::vector<float> in(45 * 48000, 0.f);
        Noise noise(31u);
        for (std::size_t i = 0; i < 12000; ++i) in[i] = 0.5f * noise.next();
        Stereo io(in.size());
        io.l = io.r = in;
        through(*fresh(ping, 0.f, 1.f, 1.f, 1.f), io);
        for (std::size_t i = 0; i < in.size(); ++i) io.l[i] -= in[i], io.r[i] -= in[i];
        const std::vector<float> wet = bothOf(io);
        const auto level = [&](double from, double to) { return rmsOf(wet, static_cast<std::size_t>(from * 48000.0), static_cast<std::size_t>(to * 48000.0)); };
        const double early = dB(level(3, 4) / level(2, 3)), late = dB(level(21, 22) / level(20, 21));
        std::size_t last = 0;
        for (std::size_t i = 0; i < wet.size(); ++i) last = wet[i] != 0.f ? i : last;
        SAY("ping     feedback 100%% (0.9): %.2f dB a second from 2 s, %.2f dB a second from 20 s; loudest %.2f; silent from %.1f s\n", early, late, static_cast<double>(peakOf(wet)), static_cast<double>(last) / 48000.0);
        CHECK(early < -7.3 && early > -9.0 && late < -7.3 && late > -7.6);
        CHECK(peakOf(wet) < 1.5f); // the echoes pile up while the burst lasts, and no further
        CHECK(last > 28 * 48000 && last < 36 * 48000 && silentIn(wet, 36 * 48000, wet.size()));
    }

    // SILENCE IN, SILENCE OUT, and no slower on the way. A full-scale click, FEEDBACK 50% (0.45), a
    // sixteenth, TONE full: each echo is 6.9 dB under the last. Nothing under 240 dB down goes
    // on a line (an exact zero does instead), so the last echo is the 33rd, 4.125 s in (the click
    // would be 240 dB down at the 35th; TONE has spread each echo out, and lower, by then); a
    // line's length of zeros later (3 s) the effect is asleep. The smallest sample that ever
    // comes out is 1e-12: nothing is anywhere near too small to hold (that starts at 1e-38).
    {
        const Stereo io = clickBoth(*fresh(ping, 0.f, 0.5f, 1.f, 1.f), 9.0);
        const std::vector<float> ir = bothOf(io);
        std::size_t last = 0;
        for (std::size_t i = 1; i < ir.size(); ++i) last = ir[i] != 0.f ? i : last;
        float smallest = 1.f;
        for (float v : ir) smallest = v != 0.f ? std::fmin(smallest, std::fabs(v)) : smallest;
        SAY("ping     a click at FEEDBACK 50%%: the last sample that is not zero is %.3f s in; the smallest that came out %.1e\n", static_cast<double>(last) / 48000.0, static_cast<double>(smallest));
        CHECK(last > 4 * 48000 && last < 5 * 48000 && smallest >= 1e-12f);
        // Half way down it is still all there, not cut short: the 17th echo's sum is 0.45 to the 16th of the click (2.83e-6).
        double mid = 0.0;
        for (std::size_t i = 17 * 6000; i < 18 * 6000; ++i) mid += ir[i];
        CHECK(std::fabs(mid / std::pow(0.45, 16.0) - 1.0) < 0.01);
        // Woken by a new sound, it plays as one fresh from the box does, TO THE BIT (its lines are zeros, its cuts at rest).
        std::unique_ptr<Effect> slept = fresh(ping, 0.f, 0.5f, 0.3f, 1.f), box = fresh(ping, 0.f, 0.5f, 0.3f, 1.f);
        const Stereo first = clickBoth(*slept, 9.0);
        const Stereo a = clickBoth(*slept, 1.0, 0.5f, 0.3f), b = clickBoth(*box, 1.0, 0.5f, 0.3f);
        CHECK(first.l.back() == 0.f && first.r.back() == 0.f && a.l == b.l && a.r == b.r && rmsOf(a.l, 5900, 6100) > 0.005 && rmsOf(a.r, 11900, 12200) > 0.0005);
        // Sound too faint to be sound (1e-20) does not get onto a line: what comes out is what went in, to the bit.
        std::unique_ptr<Effect> faint = fresh(ping, 0.f, 0.f, 1.f, 1.f);
        Stereo f(48000);
        f.l.assign(48000, 1e-20f);
        f.r.assign(48000, 1e-20f);
        f.l[0] = f.r[0] = 0.5f;
        const Stereo before = f;
        through(*faint, f);
        bool nothingOn = f.l[6000] != before.l[6000];
        for (std::size_t i = 6001; i < 48000; ++i) nothingOn = nothingOn && f.l[i] == before.l[i] && f.r[i] == before.r[i];
        CHECK(nothingOn);
        // Asleep means BOTH lines are empty. A half note at 40 BPM is a whole line long (three seconds), and with
        // FEEDBACK next to nothing (a millionth) the left line is given nothing but zeros from the click on: the
        // right echo, six seconds after the click and 120 dB down, is still on its way, and comes.
        {
            const Stereo far = clickBoth(*fresh(ping, 1.f, 1e-6f / kPingMost, 1.f, 1.f, kMinTempo), 6.5);
            CHECK(far.l[144000] == 1.f && echoAt(far.r, 0) == 288000 && std::fabs(far.r[288000]) > 5e-7f && std::fabs(far.r[288000]) < 1e-6f);
        }
        // Turned while asleep, a setting is simply there when sound comes: no glide from where it was.
        std::unique_ptr<Effect> turned = fresh(ping, 1.f, 0.f, 1.f, 0.f);
        clickOf(*turned, 0.1, 0.f);
        turned->setParam(0, 0.f);
        turned->setParam(3, 1.f);
        const std::vector<float> woke = clickOf(*turned, 0.5, 0.1f);
        CHECK(echoAt(woke, 0) == 6000 && woke[6000] == 0.1f);
        // reset() is the same as new: a ringing one, reset, plays as one fresh from the box. (It has rung for
        // longer than a line is long, so every place on both lines has been written, and is reset in the middle
        // of an echo, the 25th, with the high cuts full of it.)
        std::unique_ptr<Effect> rung = fresh(ping, 0.f, 1.f, 0.3f, 1.f), made = fresh(ping, 0.f, 1.f, 0.3f, 1.f);
        const Stereo ringing = clickBoth(*rung, 150100.5 / 48000.0);
        CHECK(ringing.frames() == 150100 && std::fabs(ringing.l[150099]) + std::fabs(ringing.r[150099]) > 1e-3f);
        rung->reset();
        const Stereo c = clickBoth(*rung, 1.0, 0.5f, 0.3f), d = clickBoth(*made, 1.0, 0.5f, 0.3f);
        CHECK(c.l == d.l && c.r == d.r);
    }
    CHECK(sameFlushed(ping, tapeTime(0), 0.5f, 0.6f, 1.f, 9.0)); // the same with the processor's flush-to-zero on or off
    // NOTHING TOO SMALL TO HOLD IS EVER MADE, with flush-to-zero off: a whole tail, down to
    // asleep, at three TONEs (the high cut is what would fade through them: it rests on a floor
    // instead); and the same with sound coming in that is itself too small to hold.
    for (float tone : {0.f, 0.6f, 1.f}) {
        std::unique_ptr<Effect> p = fresh(ping, 0.f, 0.5f, tone, 1.f);
        const TooSmall marks;
        const std::vector<float> ir = clickOf(*p, 12.0, 1.f);
        const bool seen = marks.seen();
        CHECK(!seen && ir.back() == 0.f && rmsOf(ir, 5900, 6100) > 0.005);
    }
    {
        std::unique_ptr<Effect> p = fresh(ping, 0.f, 0.5f, 0.3f, 1.f);
        Stereo io(4 * 48000);
        io.l.assign(io.frames(), 1e-39f);
        io.r.assign(io.frames(), -1e-39f);
        io.l[0] = io.r[0] = 0.5f;
        const TooSmall marks;
        through(*p, io);
        const bool seen = marks.seen();
        CHECK(!seen && rmsOf(io.l, 5900, 6100) > 0.005);
    }
    {
        std::unique_ptr<Effect> p = fresh(ping, 0.f, 0.5f, 0.3f, 1.f);
        const TailTimes took = tailTimes(*p, 9);
        SAY("flush    ping (flush-to-zero OFF): a block takes %.2f us early, %.2f us at its slowest, %.2f us at the end (asleep)\n", took.early, took.slowest, took.late);
        CHECK(took.slowest < 3.0 * took.early + 20.0 && took.late < took.early + 5.0);
    }

    // A TURNED SETTING ARRIVES IN ABOUT 20 MS, and then is exactly there. MIX from 0 to full under
    // a steady echo: 6% of the way after the first chunk (64 samples), about a quarter after 5 ms,
    // all but there after 100 ms.
    {
        std::unique_ptr<Effect> t = fresh(ping, 0.f, 0.f, 1.f, 0.f);
        Stereo io(96000);
        io.l = io.r = sineOf(1000.0, 0.25, io.frames());
        const std::vector<float> in = io.l;
        through(*t, io, 0, 48000);
        t->setParam(3, 1.f);
        through(*t, io, 48000, 72000);
        std::vector<float> wet(io.frames());
        for (std::size_t i = 0; i < wet.size(); ++i) wet[i] = io.l[i] - in[i];
        const double full = partAt(wet.data() + 67200, 4800, 1000.0), first = partAt(wet.data() + 48000 + 48, 48, 1000.0), soon = partAt(wet.data() + 48000 + 240, 48, 1000.0);
        SAY("ping     MIX turned to full: the echo is %.3f of the way after 1.5 ms, %.3f after 5.5 ms, %.4f after 100 ms\n", first / full, soon / full, partAt(wet.data() + 52800, 4800, 1000.0) / full);
        CHECK(std::fabs(full - 0.25) < 0.001);
        CHECK(first / full > 0.02 && first / full < 0.12 && soon / full > 0.15 && soon / full < 0.4);
        CHECK(std::fabs(partAt(wet.data() + 52800, 4800, 1000.0) / full - 1.0) < 0.01);
        // ...and back to 0: within a second the sound is untouched, to the bit (it lands; it does not creep for ever).
        t->setParam(3, 0.f);
        through(*t, io, 72000, 96000);
        bool untouched = true;
        for (std::size_t i = 84000; i < 96000; ++i) untouched = untouched && io.l[i] == in[i] && io.r[i] == in[i];
        CHECK(untouched && io.l[72100] != in[72100]);
    }
    // FEEDBACK and TONE slide too, and land. Turned from full to nothing under a steady 1 kHz sine
    // and its echoes: no step is larger than a 1 kHz sine as loud as the loudest sample there
    // would make (1.00 of it, both), and with FEEDBACK at nothing the echoes stop: one echo, on
    // the left, and after it the exact zero.
    for (int which : {1, 2}) {
        std::unique_ptr<Effect> t = fresh(ping, 0.f, 1.f, 1.f, 1.f);
        Stereo io(4 * 48000);
        std::vector<float> in = sineOf(1000.0, 0.25, io.frames());
        for (std::size_t i = 72000; i < in.size(); ++i) in[i] = 0.f; // the sound stops (at a zero crossing) a half second after the turn
        io.l = io.r = in;
        through(*t, io, 0, 48012); // (turned at the top of the sine, not where it crosses zero)
        t->setParam(which, 0.f);
        through(*t, io, 48012, io.frames());
        float loudest = 0.f;
        for (std::size_t i = 48000; i < 72000; ++i) loudest = std::fmax(loudest, std::fmax(std::fabs(io.l[i]), std::fabs(io.r[i])));
        const double roughest = std::fmax(largestJump(io.l, 48000, 72000), largestJump(io.r, 48000, 72000)) / sineStep(1000.0, loudest);
        SAY("ping     %s turned from full to nothing: the largest step is %.3f of a 1 kHz sine as loud (%.2f)\n", info.paramNames[which], roughest, static_cast<double>(loudest));
        CHECK(roughest < 1.02 && loudest > 0.5f);
        if (which == 1) CHECK(silentIn(io.l, 72000 + 6000, io.frames()) && silentIn(io.r, 72000 + 12000, io.frames()) && io.r[60010] != in[60010] && io.r[66010] == in[66010] && io.l[66010] != in[66010]); // FEEDBACK 0: one echo, left only (it is there within a quarter second)
    }

    // TONE slides as the others do, sample by sample (it is the high cut's coefficient that glides).
    // A burst of a 6 kHz sine, FEEDBACK full, a sixteenth: its left echo is the burst itself, and
    // on the way to the right it passes the cut. TONE is turned from full to nothing in the middle
    // of that echo. What reaches the right, against the burst (0.9 is FEEDBACK):
    //   before the turn                0.871   (the cut at 18 kHz leaves 0.968 at 6 kHz)
    //   2 to 3 ms after the turn       0.832   (on its way)
    //   50 ms after                    0.166   (nearly there: the cut at 600 Hz leaves 0.101, which is 0.091)
    {
        std::unique_ptr<Effect> t = fresh(ping, 0.f, 1.f, 1.f, 1.f);
        Stereo io(72000);
        for (std::size_t i = 44000; i < 50000; ++i) io.l[i] = io.r[i] = static_cast<float>(0.25 * std::sin(2.0 * kPi * 6000.0 * static_cast<double>(i) / 48000.0));
        through(*t, io, 0, 53000);
        t->setParam(2, 0.f);
        through(*t, io, 53000, 72000);
        // The burst is 6000 samples: its left echo is from 50000 (and passes the cut then), its right echo from 56000, alone there.
        // What passed the cut at 53000, the turn, is on the right at 59000.
        const double before = partAt(io.r.data() + 58000, 480, 6000.0) / 0.25, soon = partAt(io.r.data() + 59000 + 96, 48, 6000.0) / 0.25, later = partAt(io.r.data() + 59000 + 2400, 480, 6000.0) / 0.25;
        SAY("ping     TONE turned to nothing: at 6 kHz the right echo is %.3f of the sound before the turn, %.3f from 2 to 3 ms after it, %.3f 50 ms after\n", before, soon, later);
        CHECK(before > 0.8 && before < 0.95 && soon > 0.5 * before && soon < 0.98 * before && later < 0.25 * before && later > 0.09);
    }
    // ...and on the RIGHT side's cut the same (the right echo on its way back to the left): the same
    // burst, TONE turned in the middle of its RIGHT echo, and what reaches the left (two cuts, two
    // FEEDBACKs: 0.871 x 0.871 is 0.759):
    //   before the turn                0.759
    //   2 to 3 ms after the turn       0.725   (on its way, as the left side's)
    //   50 ms after                    0.145
    {
        std::unique_ptr<Effect> t = fresh(ping, 0.f, 1.f, 1.f, 1.f);
        Stereo io(72000);
        for (std::size_t i = 44000; i < 50000; ++i) io.l[i] = io.r[i] = static_cast<float>(0.25 * std::sin(2.0 * kPi * 6000.0 * static_cast<double>(i) / 48000.0));
        through(*t, io, 0, 59000);
        t->setParam(2, 0.f);
        through(*t, io, 59000, 72000);
        // The right echo is from 56000; what passed its cut at 59000, the turn, is on the left at 65000.
        const double before = partAt(io.l.data() + 64000, 480, 6000.0) / 0.25, soon = partAt(io.l.data() + 65000 + 96, 48, 6000.0) / 0.25, later = partAt(io.l.data() + 65000 + 2400, 480, 6000.0) / 0.25;
        SAY("ping     TONE turned to nothing on the right echo: at 6 kHz the next left echo is %.3f of the sound before the turn, %.3f from 2 to 3 ms after it, %.3f 50 ms after\n", before, soon, later);
        CHECK(before > 0.7 && before < 0.8 && soon > 0.5 * before && soon < 0.98 * before && later < 0.25 * before && later > 0.08);
    }

    // EVERY SETTING SLIDES SAMPLE BY SAMPLE, ON BOTH SIDES: never still for a block and then a step
    // (blocks of 64 here; that zipper is heard: MIX turned under a sine made steps 41% larger).
    // A steady level on the way in (0.5 both sides, FEEDBACK 50% (0.45), a sixteenth, TONE full) makes every
    // echo steady too. MIX turned moves both echoes by a little every sample at once; FEEDBACK turned
    // moves them a sixteenth later, when what it scaled comes off the lines. Each sample's move is
    // from 0.5 to 2 times the one before it, in the same direction, through the first 10 blocks.
    {
        const auto slides = [](const std::vector<float>& v, std::size_t from, std::size_t count) {
            double worst = 1.0;
            bool ok = true;
            for (std::size_t i = from + 1; i < from + count; ++i) {
                const double now = v[i] - v[i - 1], was = v[i - 1] - v[i - 2];
                const double ratio = was != 0.0 ? now / was : 0.0;
                ok = ok && ratio >= 0.5 && ratio <= 2.0;
                worst = std::fabs(std::log(ratio > 0.0 ? ratio : 1e-9)) > std::fabs(std::log(worst)) ? (ratio > 0.0 ? ratio : 0.0) : worst;
            }
            return std::make_pair(ok, worst);
        };
        std::unique_ptr<Effect> t = fresh(ping, 0.f, 0.5f, 1.f, 1.f);
        const std::size_t turnMix = 6 * 48000, turnFeedback = turnMix + 150 * 64; // both on a block's edge
        Stereo io(turnFeedback + 6000 + 4800);
        io.l.assign(io.frames(), 0.5f);
        io.r.assign(io.frames(), 0.5f);
        through(*t, io, 0, turnMix);
        t->setParam(3, 0.2f);
        through(*t, io, turnMix, turnFeedback);
        t->setParam(1, 0.1f);
        through(*t, io, turnFeedback, io.frames());
        const auto mixL = slides(io.l, turnMix + 1, 640), mixR = slides(io.r, turnMix + 1, 640);
        const auto fbL = slides(io.l, turnFeedback + 6000 + 1, 640), fbR = slides(io.r, turnFeedback + 6000 + 1, 640);
        SAY("ping     MIX turned: each sample's move against the last, at worst %.3f left, %.3f right; FEEDBACK: %.3f, %.3f\n", mixL.second, mixR.second, fbL.second, fbR.second);
        CHECK(mixL.first && mixR.first && fbL.first && fbR.first);
        CHECK(io.l[turnMix - 1] == io.l[turnMix - 2] && io.r[turnFeedback + 5999] == io.r[turnFeedback + 5998] && io.l[turnFeedback + 6000] != io.l[turnFeedback + 5999]); // steady before each
    }
    // TONE too: a steady level passes a high cut whatever it is set to, so a steady SLOPE is used
    // (the cut lags a slope by an amount that is its setting). On a bus, a slope on the way in, a
    // sixteenth: its first right echo is FEEDBACK of what left the cut, alone there. TONE turned from
    // full to nothing while the slope is in the cut: the largest change in that echo's step from one
    // sample to the next, in the 20 ms after (against the slope's own step, 9e-5 a sample):
    //   gliding sample by sample         9e-8   (a float's grain: 6e-8 before the turn)
    //   still for a block, then a step   5.2e-6 (the lag jumps at each block's edge)
    {
        std::unique_ptr<Effect> t = fresh(ping, 0.f, 1.f, 1.f, 1.f);
        t->setOnBus(true);
        Stereo io(30000);
        for (std::size_t i = 0; i < 12000; ++i) io.l[i] = io.r[i] = static_cast<float>(1e-4 * (static_cast<double>(i) - 6000.0));
        const std::size_t turn = 9000; // the slope from 3000 on is in the cut now; on the right 6000 later
        through(*t, io, 0, turn);
        t->setParam(2, 0.f);
        through(*t, io, turn, io.frames());
        double bend = 0.0, quiet = 0.0;
        for (std::size_t i = turn + 6000 + 2; i < turn + 6000 + 960; ++i) bend = std::fmax(bend, std::fabs(static_cast<double>(io.r[i]) - 2.0 * io.r[i - 1] + io.r[i - 2]));
        for (std::size_t i = turn + 6000 - 960; i < turn + 6000; ++i) quiet = std::fmax(quiet, std::fabs(static_cast<double>(io.r[i]) - 2.0 * io.r[i - 1] + io.r[i - 2]));
        SAY("ping     TONE turned under a slope: the right echo's step changes by at most %.2e a sample after the turn (%.2e before it)\n", bend, quiet);
        CHECK(bend < 1e-6);
    }

    // TIME LANDS ON THE SAMPLE WITHOUT A STEP. Turned from a sixteenth to an eighth under a steady
    // 1 kHz sine, the lines are read between samples until the reading is within a thousandth of a
    // sample of the new TIME, and then on it. Measured: on the sample 2.36 s after the turn; in the
    // 10 ms before, it reads the sound an eighth ago to within 3.5e-5 (a thousandth of a sample of
    // this sine is 3.3e-5; a tenth of one, 3.3e-3, would be a step).
    {
        std::unique_ptr<Effect> t = fresh(ping, 0.f, 0.f, 1.f, 1.f);
        Stereo io(6 * 48000);
        io.l = io.r = sineOf(1000.0, 0.25, io.frames());
        const std::vector<float> in = io.l;
        through(*t, io, 0, 48000);
        t->setParam(0, tapeTime(2));
        through(*t, io, 48000, io.frames());
        const auto exact = [&](std::size_t i) { return io.l[i] == in[i] + in[i - 12000] || (std::fabs(in[i - 12000]) < 1e-12f && io.l[i] == in[i]); };
        std::size_t landed = 48000;
        for (std::size_t i = 48000; i < io.frames(); ++i) landed = exact(i) ? landed : i + 1;
        double worst = 0.0;
        for (std::size_t i = landed - 480; i < landed; ++i) worst = std::fmax(worst, std::fabs(static_cast<double>(io.l[i]) - (static_cast<double>(in[i]) + in[i - 12000])));
        SAY("ping     TIME turned to an eighth: on the sample %.2f s after the turn; in the 10 ms before, within %.1e of the sound an eighth ago\n", static_cast<double>(landed - 48000) / 48000.0, worst);
        CHECK(landed > 48000 + 2.2 * 48000 && landed < 48000 + 2.6 * 48000 && worst < 1e-4);
    }

    // THE TAIL LEANS LEFT, by design (the owner's call to change it: see ping.cpp). The first echo is
    // on the left and each right echo is FEEDBACK of the left one before it, so over the whole tail
    // the left has 1 / FEEDBACK squared of the right's energy: 20 log10(1 / FEEDBACK) dB, and a
    // little more for what TONE takes off noise on the way across. 50 ms of noise in the middle,
    // TONE full, a sixteenth at 120 BPM. Measured, left over right:
    //   FEEDBACK reads    0%               25%     50%     75%     100%   (doing 0, 0.225, 0.45, 0.675, 0.9)
    //   left over right   (right silent)   13.8    7.8     4.25    1.64 dB
    //   1 / FEEDBACK^2    -                13.0    6.9     3.4     0.9 dB
    {
        const float settings[4] = {0.25f, 0.5f, 0.75f, 1.f};
        const double measured[4] = {13.82, 7.80, 4.25, 1.64};
        for (int s = 0; s < 4; ++s) {
            Stereo io(60 * 48000);
            Noise noise(5u);
            for (std::size_t i = 0; i < 2400; ++i) io.l[i] = io.r[i] = 0.5f * noise.next();
            std::unique_ptr<Effect> p = fresh(ping, 0.f, settings[s], 1.f, 1.f);
            p->setOnBus(true);
            through(*p, io);
            double l = 0.0, r = 0.0;
            for (std::size_t i = 0; i < io.frames(); ++i) l += static_cast<double>(io.l[i]) * io.l[i], r += static_cast<double>(io.r[i]) * io.r[i];
            const double lean = 10.0 * std::log10(l / r), plain = -20.0 * std::log10(kPingMost * settings[s]);
            SAY("ping     FEEDBACK %s: the tail's left over its right %.2f dB (1 / FEEDBACK squared: %.2f dB)\n", reads(ping, 1, settings[s]).c_str(), lean, plain);
            CHECK(std::fabs(lean - measured[s]) < 0.1 && lean > plain && lean < plain + 1.0);
        }
        const Stereo once = clickBoth(*fresh(ping, 0.f, 0.f, 1.f, 1.f), 1.0);
        CHECK(echoAt(once.r, 1) == -1); // at 0%: one echo, on the left
    }

    // HOWEVER IT IS CUT INTO BLOCKS, the same to the last bit, both sides: through a whole tail,
    // into sleep, and awake again part way through a block (a second, faint sound 60 dB down at
    // 45 s and 1237 samples). Blocks of 64, of 48, of every size from 1 to 61 in turn, and of 256.
    struct Cut { float time, feedback, tone; };
    for (const Cut& c : {Cut{0.f, 1.f, 1.f}, Cut{tapeTime(4), 0.5f, 0.f}, Cut{tapeTime(5), 0.6f, 0.6f}}) {
        const std::size_t second = 48000;
        Stereo in(70 * second);
        Noise noise(31u);
        for (std::size_t i = 0; i < 4800; ++i) in.l[1000 + i] = 0.5f * noise.next(), in.r[1000 + i] = 0.5f * noise.next();
        in.l[45 * second + 1237] = 5e-4f;
        Stereo ways[4];
        const std::size_t sizes[4] = {64, 48, 0, 256}; // 0: odd sizes, 1 to 61 in turn
        for (int way = 0; way < 4; ++way) {
            std::unique_ptr<Effect> p = fresh(ping, c.time, c.feedback, c.tone, 1.f);
            Stereo io = in;
            for (std::size_t at = 0, n = sizes[way] ? sizes[way] : 1; at < io.frames(); at += n, n = sizes[way] ? sizes[way] : n % 61 + 1) {
                if (at + n > io.frames()) n = io.frames() - at;
                p->process(io.l.data() + at, io.r.data() + at, static_cast<int>(n));
            }
            ways[way] = io;
        }
        std::size_t firstApart = in.frames();
        for (int way = 1; way < 4; ++way)
            for (std::size_t i = 0; i < in.frames(); ++i)
                if (ways[way].l[i] != ways[0].l[i] || ways[way].r[i] != ways[0].r[i]) firstApart = std::min(firstApart, i);
        // Where it fell silent the first time, and that the faint sound's echoes are there after it.
        std::size_t last = 0;
        for (std::size_t i = 0; i < 45 * second; ++i) last = ways[0].l[i] != 0.f || ways[0].r[i] != 0.f ? i : last;
        SAY("ping     cut into blocks four ways (TIME %s, FEEDBACK %s): first apart at %.2f s of %d; silent from %.1f s until the faint sound\n", reads(ping, 0, c.time).c_str(), reads(ping, 1, c.feedback).c_str(),
            static_cast<double>(firstApart) / 48000.0, static_cast<int>(in.frames() / second), static_cast<double>(last) / 48000.0);
        CHECK(firstApart == in.frames());
        // (And it did all of it: rang, fell silent with a line's length to spare before the faint sound, and that sound's echo came.)
        const std::size_t time = static_cast<std::size_t>(std::lround(thirds[std::min(7, static_cast<int>(c.time * 8.f))] * 5.0 / 120.0 * 48000.0));
        CHECK(rmsOf(ways[0].l, 2 * second, 3 * second) + rmsOf(ways[0].r, 2 * second, 3 * second) > 1e-5 && last < 41 * second);
        CHECK(ways[0].l[45 * second + 1237 + time] == 2.5e-4f && silentIn(ways[0].l, 45 * second + 1238, 45 * second + 1237 + time));
    }

    // ON A BUS: a click in, its echoes out, and no click. MIX is the level there.
    {
        std::unique_ptr<Effect> p = fresh(ping, 0.f, 0.5f, 1.f, 0.8f);
        p->setOnBus(true);
        const Stereo io = clickBoth(*p, 0.5);
        CHECK(io.l[0] == 0.f && io.r[0] == 0.f && echoAt(io.l, 0) == 6000 && io.l[6000] == 0.8f && echoAt(io.r, 0) == 12000);
        CHECK(std::fabs(echoGain(bothOf(io), 6000) - 0.45) < 0.002);
        // Asleep on a bus, what comes in is not given back either (sound too faint to wake it).
        std::unique_ptr<Effect> q = fresh(ping, 0.f, 0.5f, 1.f, 1.f);
        q->setOnBus(true);
        Stereo faint(4800);
        faint.l.assign(4800, 1e-16f);
        faint.r.assign(4800, -1e-16f);
        through(*q, faint);
        CHECK(peakOf(faint.l) == 0.f && peakOf(faint.r) == 0.f);
        // The bus comes to rest (testATailAlwaysEnds has every setting at 40 BPM; this is its most at 120).
        const float most[4] = {0.f, 1.f, 1.f, 1.f};
        const double seconds = secondsToRest(ping, most, 120.f, 100.0);
        SAY("ping     on a bus, a sixteenth at 120 BPM, FEEDBACK 100%% (0.9): at rest %.1f s after the last sound\n", seconds);
        CHECK(seconds > 20.0 && seconds < 35.0); // 120 dB at 7.5 dB a second is 16 s, and the 10 s of quiet before a bus rests
    }

    // CHANGING TYPE, to and from the family's other two. What is carried: TIME, FEEDBACK, TONE and
    // MIX with CLEAN; TIME, FEEDBACK and MIX with TAPE (its third is AGE: not TONE).
    for (int i = 0; i < 4; ++i) {
        CHECK(effectCarryFrom(delay, ping, i) == i && effectCarryFrom(ping, delay, i) == i);
        CHECK(effectCarryFrom(tape, ping, i) == (i == 2 ? -1 : i) && effectCarryFrom(ping, tape, i) == (i == 2 ? -1 : i));
    }
    // TIME: with TAPE the same eight, each to itself; to CLEAN a triplet goes to the nearest in steps, as TAPE's does.
    const auto time = [&](EffectKind from, EffectKind to, float v) { return reads(to, 0, effectCarryValue(from, 0, to, 0, v)); };
    for (int c = 0; c < 8; ++c) {
        CHECK(effectCarryValue(tape, 0, ping, 0, tapeTime(c)) == tapeTime(c) && effectCarryValue(ping, 0, tape, 0, tapeTime(c)) == tapeTime(c));
        CHECK(time(ping, delay, tapeTime(c)) == time(tape, delay, tapeTime(c)));
    }
    for (int c = 0; c < 6; ++c) CHECK(time(delay, ping, (c + 0.5f) / 6.f) == reads(delay, 0, (c + 0.5f) / 6.f)); // every one of CLEAN's is here
    CHECK(time(ping, delay, tapeTime(1)) == "1/16" && time(ping, delay, tapeTime(3)) == "1/8 DOT" && time(ping, delay, tapeTime(7)) == "1/2");
    // FEEDBACK as it READS. With CLEAN it is one scale (0 to 100%): not touched, to the bit, so a CLEAN and a PING at
    // the same reading do the same (each echo 0.9 of the reading). With TAPE (to 120%): the same reading, on the roundest value.
    for (float v : {0.f, 0.05f, 0.123456f, 0.45f, 0.5f, 0.987654f, 1.f}) CHECK(effectCarryValue(delay, 1, ping, 1, v) == v && effectCarryValue(ping, 1, delay, 1, v) == v);
    CHECK(effectCarryValue(ping, 1, tape, 1, 0.5f) == 0.42f && reads(tape, 1, 0.42f) == "50%" && effectCarryValue(tape, 1, ping, 1, 0.42f) == 0.5f);
    CHECK(reads(tape, 1, 0.375f) == "45%" && effectCarryValue(tape, 1, ping, 1, 0.375f) == 0.45f);
    CHECK(reads(tape, 1, 0.4f) == "48%" && reads(ping, 1, effectCarryValue(tape, 1, ping, 1, 0.4f)) == "48%" && effectCarryValue(ping, 1, tape, 1, effectCarryValue(tape, 1, ping, 1, 0.4f)) == 0.4f);
    // More than PING reads (TAPE over 100%): its most. All PING reads, TAPE can.
    CHECK(reads(ping, 1, effectCarryValue(tape, 1, ping, 1, 1.f)) == "100%" && effectCarryValue(tape, 1, ping, 1, 1.f) == 1.f);
    CHECK(reads(tape, 1, effectCarryValue(ping, 1, tape, 1, 1.f)) == "100%" && effectCarryValue(ping, 1, tape, 1, 0.f) == 0.f);
    // TONE (with CLEAN) and MIX (with both) are one scale: not touched, to the bit.
    for (float v : {0.f, 0.123456f, 0.5f, 0.987654f, 1.f}) {
        CHECK(effectCarryValue(delay, 2, ping, 2, v) == v && effectCarryValue(ping, 2, delay, 2, v) == v);
        CHECK(effectCarryValue(delay, 3, ping, 3, v) == v && effectCarryValue(ping, 3, delay, 3, v) == v && effectCarryValue(tape, 3, ping, 3, v) == v && effectCarryValue(ping, 3, tape, 3, v) == v);
    }
    // From TAPE its TONE starts where a new PING's does; on a bus LEVEL is full.
    {
        const float was[4] = {tapeTime(2), 0.4f, 0.9f, 0.2f};
        float now[4];
        effectCarry(tape, ping, was, false, now);
        CHECK(now[0] == tapeTime(2) && reads(ping, 1, now[1]) == "48%" && now[1] == 0.48f && now[2] == 0.6f && now[3] == 0.2f);
        effectCarry(tape, ping, nullptr, true, now);
        CHECK(now[0] == 0.5625f && now[1] == 0.5f && now[2] == 0.6f && now[3] == 1.f);
    }
}

// ---- SPRING -------------------------------------------------------------------------------------

// WHEN A PITCH ARRIVES: where the weight of one band of a sound is between two moments, in ms.
static double arrivesAt(const std::vector<float>& v, double hz, double fromMs, double toMs) {
    const std::vector<float> band = bandOf(v, hz);
    double sum = 0.0, weight = 0.0;
    for (std::size_t i = static_cast<std::size_t>(fromMs * 48.0); i < static_cast<std::size_t>(toMs * 48.0) && i < band.size(); ++i) {
        const double e = static_cast<double>(band[i]) * band[i];
        sum += e * static_cast<double>(i), weight += e;
    }
    return weight > 0.0 ? sum / weight / 48.0 : 0.0;
}
// HOW MUCH OF A SOUND IS BETWEEN TWO PITCHES, in dB against all of it (the first `count` samples, a reading every 25 Hz).
static double shareBetween(const std::vector<float>& v, std::size_t count, double fromHz, double toHz) {
    double all = 0.0, part = 0.0;
    for (double hz = 25.0; hz < 24000.0; hz += 25.0) {
        const double size = partAt(v.data(), count, hz), e = size * size;
        all += e;
        if (hz >= fromHz && hz < toHz) part += e;
    }
    return all > 0.0 ? 10.0 * std::log10(part / all + 1e-30) : -300.0;
}
static float springDecay(double seconds) { return static_cast<float>(std::log(seconds / 0.4) / std::log(10.0)); }
// [setting][down, up][the largest step, the sharpest corner], each against the steady one (see where it is used).
static const double kSpringTurn[4][2][2] = {
    {{1.00, 1.18}, {1.57, 2.02}}, // DRIP: the bent sound (see where it is used)
    {{1.0, 1.0}, {1.0, 1.0}}, // DECAY
    {{1.0, 1.0}, {1.0, 1.0}}, // TONE
    {{1.0, 1.0}, {1.0, 1.0}}, // MIX
};

static void testSpring() {
    const EffectKind spring = EffectKind::Spring, hall = EffectKind::Hall, room = EffectKind::Reverb;
    const EffectInfo& info = effectInfo(spring);
    // Its row: number 12 and the word "spring" for good; a TYPE of REVERB, after ROOM and HALL; it may sit on SPACE.
    CHECK(static_cast<int>(spring) == 13 && std::string(info.word) == "spring" && effectFromWord("spring") == spring);
    CHECK(std::string(info.name) == "SPRING" && info.params == 4 && info.family == EffectFamily::Reverb && effectBus(spring) == 1);
    CHECK(std::string(info.paramNames[0]) == "DRIP" && std::string(info.paramNames[1]) == "DECAY" && std::string(info.paramNames[2]) == "TONE" && std::string(info.paramNames[3]) == "MIX");
    CHECK(info.defaults[0] == 0.7f && info.defaults[1] == 0.6f && info.defaults[2] == 0.5f && info.defaults[3] == 0.3f);
    CHECK(std::string(effectFamily(spring)) == "REVERB" && std::string(effectTypeName(spring)) == "SPRING" && effectTypeIndex(spring) == 2 && effectTypeAt(room, 2) == spring);
    CHECK(effectPlace(spring) == effectPlace(hall) + 1 && familyPlace(spring) == familyPlace(room) && familyPlace(spring, 1) == 1 && familyPlace(spring, 0) == 0);
    for (int i = 0; i < 4; ++i) CHECK(effectChoices(spring, i) == 0);
    CHECK(effectMixParam(spring) == 3 && effectDefault(spring, 3, true) == 1.f && effectDefault(spring, 3) == 0.3f && effectMeterParam(spring) == -1);
    // How it reads: DECAY in seconds, 0.4 to 4; the rest as amounts.
    CHECK(reads(spring, 1, 0.f) == "0.4 S" && reads(spring, 1, 0.5f) == "1.3 S" && reads(spring, 1, 0.6f) == "1.6 S" && reads(spring, 1, 1.f) == "4.0 S" && reads(spring, 1, springDecay(2.0)) == "2.0 S");
    CHECK(reads(spring, 0, 0.7f) == "70%" && reads(spring, 2, 0.5f) == "50%" && reads(spring, 3, 0.3f) == "30%");
    // CHANGING TYPE (every pair is in testTypeChangeCarriesSettings; these are its own): from HALL the DECAY comes
    // over as the seconds it reads, or the nearest SPRING has; TONE and MIX as they are; DRIP is its usual.
    // From ROOM only MIX is shared. HALL's TONE and MIX stay in their lanes (third and fourth).
    CHECK(effectCarryFrom(hall, spring, 0) == -1 && effectCarryFrom(hall, spring, 1) == 1 && effectCarryFrom(hall, spring, 2) == 2 && effectCarryFrom(hall, spring, 3) == 3);
    CHECK(effectCarryFrom(spring, hall, 0) == -1 && effectCarryFrom(spring, hall, 1) == 1 && effectCarryFrom(spring, hall, 2) == 2 && effectCarryFrom(spring, hall, 3) == 3);
    CHECK(effectCarryFrom(room, spring, 0) == -1 && effectCarryFrom(room, spring, 1) == -1 && effectCarryFrom(room, spring, 2) == -1 && effectCarryFrom(room, spring, 3) == 2);
    CHECK(effectCarryFrom(spring, room, 0) == -1 && effectCarryFrom(spring, room, 1) == -1 && effectCarryFrom(spring, room, 2) == 3);
    CHECK(reads(hall, 1, 0.45f) == "2.0 S" && reads(spring, 1, effectCarryValue(hall, 1, spring, 1, 0.45f)) == "2.0 S");
    CHECK(reads(hall, 1, 1.f) == "20 S" && effectCarryValue(hall, 1, spring, 1, 1.f) > 0.999f && reads(hall, 1, 0.f) == "0.3 S" && effectCarryValue(hall, 1, spring, 1, 0.f) < 0.001f);
    CHECK(reads(hall, 1, effectCarryValue(spring, 1, hall, 1, 0.6f)) == "1.6 S" && reads(hall, 1, effectCarryValue(spring, 1, hall, 1, 1.f)) == "4.0 S");
    for (int k = 0; k <= 20; ++k) { // every twentieth the D-pad can leave DECAY on reads the same in the HALL, and comes back reading the same
        const float v = static_cast<float>(k) / 20.f, there = effectCarryValue(spring, 1, hall, 1, v);
        CHECK(reads(hall, 1, there) == reads(spring, 1, v) && reads(spring, 1, effectCarryValue(hall, 1, spring, 1, there)) == reads(spring, 1, v));
    }
    {
        const float was[4] = {0.2f, 0.45f, 0.35f, 0.8f};
        float now[4], onBus[4];
        effectCarry(hall, spring, was, false, now);
        effectCarry(room, spring, was, true, onBus);
        CHECK(now[0] == 0.7f && reads(spring, 1, now[1]) == "2.0 S" && now[2] == 0.35f && now[3] == 0.8f);
        CHECK(onBus[0] == 0.7f && onBus[1] == 0.6f && onBus[2] == 0.5f && onBus[3] == 0.35f); // ROOM's MIX is its third
    }

    // THE CHIRP: THE HIGH NOTES ARRIVE LATER. A click, MIX full, TONE full: where the weight of each pitch is in
    // the first 30 ms (before either spring's sound has been round once), in ms after the click:
    //   DRIP     1 kHz    2 kHz    3 kHz    3.5 kHz    4 kHz      4 kHz after 1 kHz
    //   0%        9.9      9.4      9.4      9.5        9.6          -0.3      plain: every pitch together
    //   50%       6.4      7.5     10.2     11.8       12.9           6.5
    //   70%       5.3      6.4      9.7     12.0       13.8           8.4      (as it comes)
    //   100%      3.9      4.6      7.9     10.8       13.5           9.6
    // (Turned up, the lows hurry and the highs hang back: a stage holds a low note for less than its one sample.)
    {
        const double hz[5] = {1000.0, 2000.0, 3000.0, 3500.0, 4000.0};
        struct Row { float drip; double at[5]; };
        const Row rows[4] = {{0.f, {9.85, 9.35, 9.38, 9.46, 9.57}}, {0.5f, {6.44, 7.48, 10.19, 11.76, 12.92}}, {0.7f, {5.32, 6.39, 9.70, 11.96, 13.77}}, {1.f, {3.89, 4.63, 7.93, 10.80, 13.46}}};
        double lastSpread = -2.0;
        for (const Row& row : rows) {
            const std::vector<float> ir = clickOf(*fresh(spring, row.drip, 0.6f, 1.f, 1.f), 0.2, 1.f);
            double at[5];
            for (int i = 0; i < 5; ++i) {
                at[i] = arrivesAt(ir, hz[i], 0.0, 30.0);
                SAY("spring   drip %3.0f%%: %4.0f Hz arrives at %5.2f ms\n", row.drip * 100.0, hz[i], at[i]);
                CHECK(std::fabs(at[i] - row.at[i]) < 0.25);
                if (row.drip > 0.f && i > 0) CHECK(at[i] > at[i - 1] + 0.5); // each higher pitch later than the one below
            }
            if (row.drip == 0.f) CHECK(std::fabs(at[4] - at[0]) < 0.6 && std::fabs(at[3] - at[1]) < 0.3); // no chirp: together
            CHECK(at[4] - at[0] > lastSpread + 1.0); // and more DRIP is more chirp
            lastSpread = at[4] - at[0];
        }
        // The tool: a click through nothing arrives when it was made, whatever the pitch; made 5 ms late, 5 ms later.
        std::vector<float> click(4800, 0.f);
        click[480] = 1.f;
        const double low = arrivesAt(click, 1000.0, 0.0, 60.0), high = arrivesAt(click, 4000.0, 0.0, 60.0);
        click[480] = 0.f, click[720] = 1.f;
        CHECK(std::fabs(arrivesAt(click, 1000.0, 0.0, 60.0) - low - 5.0) < 0.01 && std::fabs(high - low) < 1.0 && low > 10.0 && low < 11.5);
    }

    // DECAY IS A REAL TIME, WHATEVER DRIP IS. A click, MIX full, TONE full (next to nothing damped): the RT60
    // against what DECAY reads, around 500 Hz; all within 9% (the echoes are few and far apart at DRIP none,
    // so the reading is bumpy there), and at 3 kHz within 9% (TONE full still trims the highs a little: see TONE).
    //   DECAY     DRIP 0%   70%    100%
    //   0.40 s     0.39     0.40   0.42
    //   0.71 s     0.76     0.74   0.69
    //   1.26 s     1.26     1.28   1.29
    //   2.25 s     2.24     2.19   2.21
    //   4.00 s     3.92     3.96   3.90
    // At TONE 50% (as it comes) it reads 0 to 10% short there: TONE's damping already takes a little at 500 Hz.
    for (float drip : {0.f, 0.7f, 1.f}) {
        double last = 0.0;
        for (float decay : {0.f, 0.25f, 0.5f, 0.75f, 1.f}) {
            const double want = 0.4 * std::pow(10.0, decay);
            const std::vector<float> ir = clickOf(*fresh(spring, drip, decay, 1.f, 1.f), 2.0 + want * 1.2, 1.f);
            const double mid = rt60(bandOf(ir, 500.0)), high = rt60(bandOf(ir, 3000.0));
            const double usual = rt60(bandOf(clickOf(*fresh(spring, drip, decay, 0.5f, 1.f), 2.0 + want * 1.2, 1.f), 500.0));
            SAY("spring   drip %3.0f%% decay %4.2f s: RT60 at 500 Hz %5.2f s (x %.3f), at 3 kHz x %.3f; at TONE 50%% x %.3f\n", drip * 100.0, want, mid, mid / want, high / want, usual / want);
            CHECK(std::fabs(mid / want - 1.0) < 0.10 && std::fabs(high / want - 1.0) < 0.10);
            CHECK(usual / want > 0.88 && usual / want < 1.01);
            CHECK(mid > 1.5 * last);
            last = mid;
        }
    }

    // TONE: HOW LONG THE TAIL LASTS AT EACH PITCH. DECAY 1.6 s (the usual), in seconds. The corner stays at
    // 1.5 kHz; TONE sets how long what is above it lasts: 0.2 as long at none, 0.85 at full (the highs take
    // longer a trip, so with nothing damped they would outlast DECAY by a fifth).
    //   TONE     300 Hz   500 Hz   1 kHz   2 kHz   3.5 kHz    3.5 kHz against 1 kHz
    //   0%       1.49     1.40     1.06    0.80    0.71       0.67    dark: the highs die soon
    //   25%      1.51     1.48     1.18    0.89    0.87       0.74
    //   50%      1.52     1.44     1.32    1.10    1.11       0.84
    //   75%      1.57     1.53     1.43    1.34    1.42       0.99
    //   100%     1.59     1.57     1.54    1.56    1.75       1.13    bright
    // The darker the TONE, the sooner the highs die against the mids, at every step (it was not so: with the
    // corner swept from 400 Hz, at TONE none the whole band was above it, and 0% was BRIGHTER than 50%).
    {
        struct Row { float tone; double at[5]; };
        const double hz[5] = {300.0, 500.0, 1000.0, 2000.0, 3500.0};
        const Row rows[5] = {{0.f, {1.49, 1.40, 1.06, 0.80, 0.71}}, {0.25f, {1.51, 1.48, 1.18, 0.89, 0.87}}, {0.5f, {1.52, 1.44, 1.32, 1.10, 1.11}}, {0.75f, {1.57, 1.53, 1.43, 1.34, 1.42}}, {1.f, {1.59, 1.57, 1.54, 1.56, 1.75}}};
        double lastTilt = 0.0;
        for (const Row& row : rows) {
            const std::vector<float> ir = clickOf(*fresh(spring, 0.7f, 0.6f, row.tone, 1.f), 8.0, 1.f);
            double got[5];
            for (int i = 0; i < 5; ++i) {
                got[i] = rt60(bandOf(ir, hz[i]));
                SAY("spring   tone %3.0f%%: RT60 at %4.0f Hz %.2f s\n", row.tone * 100.0, hz[i], got[i]);
                CHECK(std::fabs(got[i] / row.at[i] - 1.0) < 0.06);
            }
            const double tilt = got[4] / got[2];
            SAY("spring   tone %3.0f%%: 3.5 kHz lasts %.2f as long as 1 kHz\n", row.tone * 100.0, tilt);
            CHECK(tilt > lastTilt + 0.05); // each step brighter than the one before
            if (row.tone == 0.f) CHECK(tilt < 0.75);
            lastTilt = tilt;
        }
    }

    // BAND-LIMITED, as a spring is: little under 100 Hz, little over 5 kHz. A click, MIX full, TONE full, DECAY at
    // its shortest (so half a second holds the tail); how much of what comes out is where, against all of it:
    //   under 100 Hz  -34 dB     100 Hz to 4.5 kHz: all but a hundredth     over 5 kHz  -38 dB     over 6 kHz  -47 dB
    // and between 500 Hz and 4 kHz no 500 Hz stretch holds more than 2 dB more or 3 dB less than its even share.
    {
        const std::vector<float> ir = clickOf(*fresh(spring, 0.7f, 0.f, 1.f, 1.f), 1.0, 1.f);
        const std::size_t count = 48000;
        const double under = shareBetween(ir, count, 0.0, 100.0), over5 = shareBetween(ir, count, 5000.0, 24000.0), over6 = shareBetween(ir, count, 6000.0, 24000.0), within = shareBetween(ir, count, 100.0, 4500.0);
        SAY("spring   of a click's sound: %.1f dB is under 100 Hz, %.1f dB over 5 kHz, %.1f dB over 6 kHz, %.3f dB between 100 Hz and 4.5 kHz\n", under, over5, over6, within);
        CHECK(under < -28.0 && under > -40.0 && over5 < -32.0 && over6 < -40.0 && within > -0.05);
        for (double from = 500.0; from < 4000.0; from += 500.0) {
            const double share = shareBetween(ir, count, from, from + 500.0);
            SAY("spring   %4.0f to %4.0f Hz: %.1f dB\n", from, from + 500.0, share);
            CHECK(share > -12.2 && share < -7.0); // an even share of nine such stretches would be -9.5 dB
        }
        // The tool: a click by itself has as much in every stretch (a 480th of it in each 50 Hz).
        std::vector<float> click(count, 0.f);
        click[0] = 1.f;
        CHECK(std::fabs(shareBetween(click, count, 1000.0, 2000.0) - 10.0 * std::log10(40.0 / 959.0)) < 0.01);
    }
    // NOTHING FOLDS BACK THAT MATTERS. The springs run at a fifth of the rate, so a pitch over 4.8 kHz that got
    // down to them would come back as another pitch (5.2 kHz as 4.4, 6 kHz as 3.6, 8 kHz as 1.6). A held sine, MIX
    // full; what comes out at the pitch it would fold to, against the sine:
    //   5.2 kHz -> 4.4 kHz: -27 dB      6 kHz -> 3.6 kHz: -46 dB      8 kHz -> 1.6 kHz: -53 dB      (a 1 kHz sine comes out at 1 kHz, 1.2 dB down)
    // The worst is just over the top of the springs' rate, where the way down has not finished cutting.
    {
        const double pairs[3][2] = {{5200.0, 4400.0}, {6000.0, 3600.0}, {8000.0, 1600.0}};
        const double most[3] = {-24.0, -40.0, -47.0};
        for (int i = 0; i < 3; ++i) {
            Stereo io(96000);
            io.l = io.r = sineOf(pairs[i][0], 0.25, io.frames());
            through(*fresh(spring, 0.7f, 0.6f, 1.f, 1.f), io);
            const double folded = dB(partAt(io.l.data() + 48000, 48000, pairs[i][1]) / 0.25), itself = dB(partAt(io.l.data() + 48000, 48000, pairs[i][0]) / 0.25), all = dB(rmsOf(io.l, 48000, 96000) / (0.25 / std::sqrt(2.0)));
            SAY("spring   a %4.0f Hz sine: %.1f dB comes out at %4.0f Hz, %.1f dB at its own pitch, %.1f dB in all\n", pairs[i][0], folded, pairs[i][1], itself, all);
            CHECK(folded < most[i] && all < most[i] + 1.0);
        }
        Stereo io(96000);
        io.l = io.r = sineOf(1000.0, 0.25, io.frames());
        through(*fresh(spring, 0.7f, 0.6f, 1.f, 1.f), io);
        const double itself = dB(partAt(io.l.data() + 48000, 48000, 1000.0) / 0.25), all = dB(rmsOf(io.l, 48000, 96000) / (0.25 / std::sqrt(2.0)));
        SAY("spring   a 1000 Hz sine: %.1f dB comes out at its own pitch, %.1f dB in all\n", itself, all);
        CHECK(itself > -20.0 && itself < 12.0 && all - itself < 0.01); // (a held sine sits on a peak or in a dip of the springs' echoes: which, is the pitch's luck)
    }

    // TWO SPRINGS, ONE A SIDE: A SLIGHT DIFFERENCE SIDE TO SIDE. The left goes in at one spring and the right at
    // the other, and each side gets mostly one spring and some of the other.
    //   a click in both: left and right alike 0.80 (1 the same, 0 unrelated), the left 0.6 dB under the right
    //   a click on the left only: the left 5.7 to 6.0 dB over the right; on the right only, the right 3.8 to 4.0 dB over the left
    //   a click on the left with its opposite on the right: 2.2 to 2.3 dB under a click in both
    // (The sound was once taken in as one, left and right added: a sound opposite on the two sides, as a wide
    // stereo sound partly is, then put nothing in at all, where ROOM and HALL take it.)
    for (float drip : {0.f, 0.7f, 1.f}) {
        const Stereo both = clickBoth(*fresh(spring, drip, 0.6f, 0.5f, 1.f), 3.0), one = clickBoth(*fresh(spring, drip, 0.6f, 0.5f, 1.f), 3.0, 1.f, 0.f), other = clickBoth(*fresh(spring, drip, 0.6f, 0.5f, 1.f), 3.0, 0.f, 1.f);
        const Stereo opposite = clickBoth(*fresh(spring, drip, 0.6f, 0.5f, 1.f), 3.0, 1.f, -1.f);
        const double same = alike(both.l, both.r, 1, 144000), level = dB(rmsOf(both.l, 1, 144000) / rmsOf(both.r, 1, 144000));
        const double leftOnly = dB(rmsOf(one.l, 1, 144000) / rmsOf(one.r, 1, 144000)), rightOnly = dB(rmsOf(other.r, 1, 144000) / rmsOf(other.l, 1, 144000));
        const double opp = dB((rmsOf(opposite.l, 1, 144000) + rmsOf(opposite.r, 1, 144000)) / (rmsOf(both.l, 1, 144000) + rmsOf(both.r, 1, 144000)));
        SAY("spring   drip %3.0f%%: left and right alike %.3f, the left %.2f dB of the right; the left alone %.2f dB over the right, the right alone %.2f dB over the left; opposite sides %.2f dB of both alike\n", drip * 100.0, same, level, leftOnly, rightOnly, opp);
        CHECK(same > 0.7 && same < 0.9 && std::fabs(level) < 1.0);
        CHECK(leftOnly > 5.4 && leftOnly < 6.3 && rightOnly > 3.5 && rightOnly < 4.3 && opp > -2.6 && opp < -1.9);
        // What goes in at each side adds up: the left alone and the right alone together are a click in both.
        float apart = 0.f;
        for (std::size_t i = 0; i < both.frames(); ++i) apart = std::fmax(apart, std::fmax(std::fabs(one.l[i] + other.l[i] - both.l[i]), std::fabs(one.r[i] + other.r[i] - both.r[i])));
        CHECK(apart < 1e-6f && rmsOf(both.l, 1, 48000) > 1e-3);
    }
    // ABOUT AS LOUD AT ANY DECAY AND DRIP. Held white noise, MIX full: the springs come out 8.7 to 9.6 dB under
    // it (a spring passes a sixth of white noise's range: a sound that is all under 4 kHz comes back about as
    // loud as it went in).
    for (float drip : {0.f, 0.7f, 1.f})
        for (float decay : {0.f, 0.6f, 1.f}) {
            Stereo io(48000 * 20);
            Noise noise(3u);
            for (std::size_t i = 0; i < io.frames(); ++i) io.l[i] = io.r[i] = 0.25f * noise.next();
            const double inRms = rmsOf(io.l);
            through(*fresh(spring, drip, decay, 0.5f, 1.f), io);
            const double level = dB(rmsOf(io.l, 19 * 48000, 20 * 48000) / inRms);
            SAY("spring   drip %3.0f%% decay %3.0f%%: held noise comes out at %.1f dB\n", drip * 100.0, decay * 100.0, level);
            CHECK(level > -10.6 && level < -7.7);
        }

    // AS LOUD AS HALL, FOR A SOUND IN A SPRING'S BAND. White noise comes out 9 dB under (above) because most of
    // its power is over 5 kHz, where a spring passes nothing; HALL gives back 3 dB under. A noise that is
    // mostly between 150 Hz and 2 kHz (as most of a song's power is), MIX full, against HALL with the same DECAY:
    //   DECAY    0.4 s      1.6 s      4 s
    //   SPRING   -2.1       -1.4       -0.1 dB   (both sides, against what went in)
    //   HALL     -3.5       -1.9       -1.6 dB     (the 16-line HALL, 2026-12-01; the 8-line one -2.4, -2.3, -1.6, and -2.3, -2.4,
    //                                              -1.7 with two of its lines bent, until 2026-11-25)
    // So a TYPE changed from HALL to SPRING keeps about its level (within 2 dB).
    {
        const float decays[3] = {0.f, 0.6f, 1.f};
        for (float decay : decays) {
            double level[2];
            for (int k = 0; k < 2; ++k) {
                const EffectKind kind = k ? hall : spring;
                std::unique_ptr<Effect> e = makeEffect(kind, 48000.f, 120.f);
                e->setParam(1, k ? effectCarryValue(spring, 1, hall, 1, decay) : decay);
                e->setParam(3, 1.f);
                e->reset();
                Stereo io(48000 * 6);
                Noise noise(5u);
                float lp = 0.f, lp2 = 0.f, hp = 0.f;
                for (std::size_t i = 0; i < io.frames(); ++i) {
                    lp += 0.25f * (0.25f * noise.next() - lp), lp2 += 0.25f * (lp - lp2), hp += 0.02f * (lp2 - hp);
                    io.l[i] = io.r[i] = 3.f * (lp2 - hp);
                }
                const double inRms = rmsOf(io.l, 48000, io.frames());
                through(*e, io);
                level[k] = dB(0.5 * (rmsOf(io.l, 48000, io.frames()) + rmsOf(io.r, 48000, io.frames())) / inRms);
            }
            SAY("spring   decay %3.0f%%: noise in a spring's band comes out at %.1f dB; HALL at %.1f dB\n", decay * 100.0, level[0], level[1]);
            CHECK(std::fabs(level[0] - level[1]) < 2.0 && level[0] > -3.0 && level[0] < 1.0);
        }
    }

    // MIX: the sound and the springs swap over at equal power, as HALL's do: the sound times cos(MIX x 90
    // degrees), the springs times sin of the same. At full the sound is gone, exactly.
    {
        const std::vector<float> in = sineOf(1000.0, 0.25, 48000);
        std::vector<float> out, tank;
        wetOf(*fresh(spring, 0.7f, 0.6f, 0.5f, 1.f), in, &tank);
        for (float mix : {0.3f, 0.5f, 1.f}) {
            wetOf(*fresh(spring, 0.7f, 0.6f, 0.5f, mix), in, &out);
            const float dry = mix == 1.f ? 0.f : std::cos(1.5707963f * mix), share = std::sin(1.5707963f * mix);
            bool right = true;
            for (std::size_t i = 0; i < in.size(); ++i) right = right && std::fabs(out[i] - (dry * in[i] + share * tank[i])) < 2e-6f;
            CHECK(right && rmsOf(tank, 24000) > 0.02);
        }
        // The springs alone: a sound that stops is gone from what comes out at once but for them (no dry sound left over at all).
        Stereo io(4800);
        io.l[0] = io.r[0] = 1.f;
        through(*fresh(spring, 0.f, 0.6f, 0.5f, 1.f), io); // DRIP none: nothing has come through the stages yet
        CHECK(std::fabs(io.l[0]) < 1e-15f && std::fabs(io.r[0]) < 1e-15f); // (cos of 90 degrees as a float is 4e-8, not 0: that much of the click would be left)
    }
    // AT MIX 50%, NO HOLE. What the springs add comes out late (the way down, the stages, the way up: 4 to 14
    // ms), and is not the sound that went in but its echoes, so beside the plain sound it does not cancel it.
    // Held white noise, each band out against the same band in: the plain sound alone would be -3.0 dB.
    //   250 Hz   1 kHz   3 kHz   8 kHz (the springs add nothing there)
    {
        Stereo io(48000 * 10);
        Noise noise(7u);
        for (std::size_t i = 0; i < io.frames(); ++i) io.l[i] = io.r[i] = 0.25f * noise.next();
        const std::vector<float> in = io.l;
        through(*fresh(spring, 0.7f, 0.6f, 0.5f, 0.5f), io);
        const double hz[4] = {250.0, 1000.0, 3000.0, 8000.0};
        for (int i = 0; i < 4; ++i) {
            const double level = dB(rmsOf(bandOf(io.l, hz[i]), 96000) / rmsOf(bandOf(in, hz[i]), 96000));
            SAY("spring   MIX 50%%: the band at %4.0f Hz comes out at %.2f dB\n", hz[i], level);
            CHECK(level > -3.3 && level < (i == 3 ? -2.7 : 3.0));
        }
    }

    // A TURNED SETTING GLIDES. Each turned end to end AT ONCE, under a held 100 Hz sine at MIX 50%: the largest
    // step and the sharpest corner on the way, each against the same with nothing turned (see kSpringTurn).
    // DECAY, TONE and MIX: no rougher than the sound standing still. DRIP: a stage holds a low note for less
    // as it is turned up, so for a moment the springs' echoes bend in pitch: turned up at once the largest step
    // is 1.6 times the steady one. That is the bent sound, not a click. Ears decide whether it is wanted.
    for (int p = 0; p < 4; ++p)
        for (int up = 0; up < 2; ++up) {
            std::unique_ptr<Effect> e = fresh(spring, 0.7f, 0.6f, 0.5f, 0.5f);
            e->setParam(p, up ? 0.f : 1.f);
            Stereo io(5 * 48000);
            io.l = io.r = sineOf(100.0, 0.5, io.frames());
            through(*e, io, 0, 96000);
            e->setParam(p, up ? 1.f : 0.f);
            through(*e, io, 96000, io.frames());
            const auto corner = [&](std::size_t from, std::size_t to) {
                double most = 0.0;
                for (std::size_t i = from + 2; i < to; ++i) most = std::fmax(most, std::fabs(static_cast<double>(io.l[i]) - 2.0 * io.l[i - 1] + io.l[i - 2]));
                return most;
            };
            const double steady = std::fmax(largestJump(io.l, 48000, 96000), largestJump(io.l, 4 * 48000, 5 * 48000)), steadyCorner = std::fmax(corner(48000, 96000), corner(4 * 48000, 5 * 48000));
            const double step = largestJump(io.l, 96000 - 1, 4 * 48000) / steady, sharp = corner(96000 - 2, 4 * 48000) / steadyCorner;
            SAY("spring   %-5s turned %-4s at once: the largest step is %.2f of the steady one, the sharpest corner %.2f of the steady one\n", info.paramNames[p], up ? "up" : "down", step, sharp);
            CHECK(std::fabs(step - kSpringTurn[p][up][0]) < 0.08 * kSpringTurn[p][up][0]);
            CHECK(sharp < 1.25 * kSpringTurn[p][up][1] + 0.1);
            if (p > 0) CHECK(step < 1.1 && sharp < 1.2);
        }
    // TONE again, where it is heard: under a held 500 Hz sine, MIX full, DECAY full, TONE turned from bright to
    // dark at once. What the springs send back round changes by TONE's damping, so it must not change in a step.
    {
        std::unique_ptr<Effect> e = fresh(spring, 0.7f, 1.f, 1.f, 1.f);
        Stereo io(4 * 48000);
        io.l = io.r = sineOf(500.0, 0.5, io.frames());
        through(*e, io, 0, 96000);
        e->setParam(2, 0.f);
        through(*e, io, 96000, io.frames());
        const auto corner = [&](std::size_t from, std::size_t to) {
            double most = 0.0;
            for (std::size_t i = from + 2; i < to; ++i) most = std::fmax(most, std::fabs(static_cast<double>(io.l[i]) - 2.0 * io.l[i - 1] + io.l[i - 2]));
            return most;
        };
        const double before = corner(48000, 96000), during = corner(96000 - 2, 96000 + 4800);
        SAY("spring   TONE turned down at once under 500 Hz: the sharpest corner is %.3f of the one before\n", during / before);
        CHECK(during < 1.02 * before);
    }
    // ...and it takes its 30 ms. A held 1 kHz sine, DRIP none (so what goes back round is heard 8 ms on),
    // TONE turned from bright to dark at once: the level 10 to 20 ms after the turn is still the level before
    // it (0.99 of it), and by 110 ms it has changed (1.11). Had TONE jumped, it would be 1.09 by 10 ms.
    {
        std::unique_ptr<Effect> e = fresh(spring, 0.f, 1.f, 1.f, 1.f);
        Stereo io(3 * 48000);
        io.l = io.r = sineOf(1000.0, 0.5, io.frames());
        through(*e, io, 0, 96000);
        e->setParam(2, 0.f);
        through(*e, io, 96000, io.frames());
        const double before = rmsOf(io.l, 96000 - 4800, 96000), soon = rmsOf(io.l, 96000 + 480, 96000 + 960) / before, later = rmsOf(io.l, 96000 + 5280, 96000 + 5760) / before;
        SAY("spring   TONE turned down at once under 1 kHz: the level is %.3f of what it was 10 to 20 ms on, %.3f at 110 ms\n", soon, later);
        CHECK(std::fabs(soon - 0.991) < 0.03 && std::fabs(later - 1.110) < 0.03);
    }
    // WHAT FOLLOWS FROM DECAY SLIDES SAMPLE BY SAMPLE, the springs' feed too (it is turned down for a long DECAY).
    // Kept awake by an earlier click, DECAY turned from 0.4 to 4 s, then ONE block of 0.2 s, a click in it at its
    // first sample or 7000 samples on. What the click adds (the run with no second click taken away), in the 29 ms
    // before it has been round a spring once: at the block's first sample as at DECAY 0.4 s, 7000 samples on
    // 0.78 of that. A fresh one at 4 s gives 0.66 of it; a feed that waited for the next block would give 1.
    {
        const auto added = [&](int at) {
            std::unique_ptr<Effect> e = fresh(spring, 0.f, 0.f, 1.f, 1.f);
            Stereo io(480 + 9600);
            io.l[0] = io.r[0] = 1.f;
            through(*e, io, 0, 480);
            e->setParam(1, 1.f);
            if (at >= 0) io.l[480 + at] = io.r[480 + at] = 1.f;
            e->process(io.l.data() + 480, io.r.data() + 480, 9600);
            return io.l;
        };
        const std::vector<float> none = added(-1), first = added(0), later = added(7000);
        const auto size = [&](const std::vector<float>& v, std::size_t from) {
            double sum = 0.0;
            for (std::size_t i = from; i < from + 1400; ++i) sum += (static_cast<double>(v[i]) - none[i]) * (static_cast<double>(v[i]) - none[i]);
            return std::sqrt(sum);
        };
        const double atFirst = size(first, 480), atLater = size(later, 480 + 7000);
        const std::vector<float> short4 = clickOf(*fresh(spring, 0.f, 0.f, 1.f, 1.f), 0.03, 1.f), long4 = clickOf(*fresh(spring, 0.f, 1.f, 1.f, 1.f), 0.03, 1.f);
        const double ends = rmsOf(long4, 0, 1400) / rmsOf(short4, 0, 1400), startRatio = atFirst / (rmsOf(short4, 0, 1400) * std::sqrt(1400.0));
        SAY("spring   DECAY turned in a block: a click at its first sample %.3f of one at 0.4 s, 7000 samples on %.3f of the first (a fresh one at 4 s: %.3f)\n", startRatio, atLater / atFirst, ends);
        CHECK(std::fabs(startRatio - 1.0) < 0.01 && std::fabs(atLater / atFirst - 0.782) < 0.02 && atLater / atFirst > ends + 0.05);
    }
    // MIX turned back to none lands: the sound untouched, to the bit, within a second.
    {
        std::unique_ptr<Effect> e = fresh(spring, 0.7f, 0.6f, 0.5f, 1.f);
        const std::vector<float> in = sineOf(1000.0, 0.25, 96000);
        Stereo io(96000), more(96000);
        io.l = io.r = more.l = more.r = in;
        through(*e, io);
        e->setParam(3, 0.f);
        through(*e, more);
        bool untouched = true;
        for (std::size_t i = 48000; i < 96000; ++i) untouched = untouched && more.l[i] == in[i] && more.r[i] == in[i];
        CHECK(untouched && more.l[100] != in[100]);
    }
    // A setting LANDS: once it has got there the springs are exactly the springs of that setting. Two with the
    // same past, each setting turned from one end to the other while sounding; one is then given a click, and
    // what the click adds is what one fresh from the box does with it (a spring's working is the same at any level).
    {
        std::unique_ptr<Effect> a = fresh(spring, 0.f, 0.f, 0.f, 1.f), b = fresh(spring, 0.f, 0.f, 0.f, 1.f), box = fresh(spring, 1.f, 1.f, 1.f, 1.f);
        Stereo ioA(4 * 48000), ioB(0);
        Noise noise(11u);
        for (std::size_t i = 0; i < 24000; ++i) ioA.l[i] = ioA.r[i] = 0.25f * noise.next();
        ioB = ioA;
        ioA.l[3 * 48000] = ioA.r[3 * 48000] = 1.f; // (3 x 48000 is a whole number of the springs' own samples since it woke: the click lands as a fresh one's does)
        for (Effect* e : {a.get(), b.get()}) {
            Stereo& io = e == a.get() ? ioA : ioB;
            through(*e, io, 0, 12000);
            for (int p = 0; p < 3; ++p) e->setParam(p, 1.f);
            through(*e, io, 12000, io.frames());
        }
        const std::vector<float> want = clickOf(*box, 1.0, 1.f);
        float apart = 0.f, loud = 0.f;
        for (std::size_t i = 0; i < 48000; ++i) apart = std::fmax(apart, std::fabs((ioA.l[3 * 48000 + i] - ioB.l[3 * 48000 + i]) - want[i])), loud = std::fmax(loud, std::fabs(want[i]));
        SAY("spring   DRIP, DECAY and TONE turned and landed: a click then differs from a fresh one's by %.1e at most (the click's own sound is %.3f)\n", static_cast<double>(apart), static_cast<double>(loud));
        CHECK(apart < 2e-6f && loud > 0.02f);
    }

    // SILENCE IN, SILENCE OUT IN THE END, AND NOTHING TOO SMALL TO HOLD ON THE WAY, with the processor's
    // flush-to-zero off. A click, then nothing: the springs fade onto a floor 360 dB down, and a quarter of a
    // second after they have held nothing over 240 dB down it is asleep: exact zeros. At DECAY 1.6 s that is
    // 5.047 s after the click; at 0.4 s, 1.491 to 1.576 s; at 4 s, 12.402 s.
    {
        struct Row { float drip, decay, tone, mix; double seconds, asleepBy; };
        const Row rows[4] = {{0.7f, 0.6f, 0.5f, 1.f, 8.0, 5.047}, {0.f, 0.f, 1.f, 0.5f, 3.0, 1.576}, {1.f, 0.f, 0.f, 1.f, 3.0, 1.491}, {0.3f, 1.f, 0.75f, 1.f, 20.0, 12.402}};
        for (const Row& row : rows) {
            std::unique_ptr<Effect> e = fresh(spring, row.drip, row.decay, row.tone, row.mix);
            const TooSmall marks;
            Stereo io(static_cast<std::size_t>(row.seconds * 48000.0));
            io.l[0] = io.r[0] = 1.f;
            through(*e, io);
            const bool seen = marks.seen();
            std::size_t last = 0;
            float smallest = 1.f;
            for (std::size_t i = 1; i < io.frames(); ++i) {
                if (io.l[i] != 0.f) last = i, smallest = std::fmin(smallest, std::fabs(io.l[i]));
                if (io.r[i] != 0.f) last = i > last ? i : last, smallest = std::fmin(smallest, std::fabs(io.r[i]));
            }
            SAY("spring   decay %4.2f s drip %3.0f%%: the last sample that is not zero is %.3f s in; the smallest that came out is %.1e\n", 0.4 * std::pow(10.0, row.decay), row.drip * 100.0, static_cast<double>(last) / 48000.0, static_cast<double>(smallest));
            CHECK(!seen);
            // (Held close: it sleeps when BOTH springs are quiet. Listening to one alone it slept up to 0.12 s sooner.)
            CHECK(std::fabs(static_cast<double>(last) / 48000.0 - row.asleepBy) < 0.004 * row.asleepBy + 0.005);
            CHECK(smallest > 1e-30f && io.l.back() == 0.f && io.r.back() == 0.f);
        }
        // The same with sound coming in that is itself too small to hold (another effect's dying tail): it is taken as none.
        std::unique_ptr<Effect> e = fresh(spring, 0.7f, 0.f, 1.f, 0.5f);
        Stereo io(4 * 48000);
        io.l.assign(io.frames(), 1e-39f);
        io.r.assign(io.frames(), -1e-39f);
        io.l[0] = io.r[0] = 0.5f;
        const TooSmall marks;
        through(*e, io);
        const bool seen = marks.seen();
        CHECK(!seen && rmsOf(io.l, 96, 4800) > 1e-3 && io.l.back() == 0.f && io.r.back() == 0.f);
        // A sound that is faint but is a sound (260 dB down: over kNothing, under what the springs call quiet)
        // keeps it awake: it is never cut to nothing while it lasts.
        std::unique_ptr<Effect> held = fresh(spring, 0.7f, 0.6f, 0.5f, 0.5f);
        Stereo faint(96000);
        faint.l.assign(faint.frames(), 1e-13f);
        faint.r.assign(faint.frames(), 1e-13f);
        through(*held, faint);
        bool sounding = true;
        for (std::size_t i = 0; i < faint.frames(); ++i) sounding = sounding && faint.l[i] > 0.5e-13f && faint.l[i] < 3e-13f;
        CHECK(sounding);
        // ...and the springs go on sounding under it: a 1 kHz sine that faint, MIX full, comes out as steady as it goes in (a hundredth of a second at a time, from half a second in).
        std::unique_ptr<Effect> under = fresh(spring, 0.7f, 0.6f, 0.5f, 1.f);
        Stereo sine(96000);
        sine.l = sine.r = sineOf(1000.0, 1e-13, sine.frames());
        through(*under, sine);
        double least = 1.0, most = 0.0;
        for (std::size_t at = 24000; at + 480 <= sine.frames(); at += 480) least = std::fmin(least, rmsOf(sine.l, at, at + 480)), most = std::fmax(most, rmsOf(sine.l, at, at + 480));
        SAY("spring   a 1 kHz sine 260 dB down: comes out between %.2e and %.2e\n", least, most);
        CHECK(least > 2e-14 && most < 1.5 * least);
    }
    CHECK(sameFlushed(spring, 0.7f, 0.f, 0.75f, 0.5f, 3.0)); // the same with the processor's flush-to-zero on or off, to the bit
    CHECK(sameFlushed(spring, 0.2f, 0.3f, 0.2f, 1.f, 6.0));
    // And by the clock (the app's way, flush-to-zero OFF): a block takes as long at its slowest in 12 s as while the tail is loud, and next to nothing asleep.
    {
        std::unique_ptr<Effect> e = fresh(spring, 0.7f, 0.6f, 0.5f, 1.f);
        const TailTimes took = tailTimes(*e, 12);
        SAY("flush    spring (flush-to-zero OFF): a block takes %.2f us early, %.2f us at its slowest, %.2f us at the end (asleep)\n", took.early, took.slowest, took.late);
        CHECK(took.slowest < 3.0 * took.early + 5.0 && took.late < 0.5 * took.early + 1.0);
    }
    // Woken by a new sound, it plays as one fresh from the box does, TO THE BIT (every memory is cleared as it
    // wakes); and a setting turned while it slept is simply there.
    {
        std::unique_ptr<Effect> slept = fresh(spring, 0.7f, 0.f, 0.5f, 0.7f), box = fresh(spring, 0.7f, 0.f, 0.5f, 0.7f), turned = fresh(spring, 0.f, 1.f, 1.f, 0.f);
        const Stereo first = clickBoth(*slept, 3.0), a = clickBoth(*slept, 3.0, 0.5f, -0.25f), b = clickBoth(*box, 3.0, 0.5f, -0.25f);
        CHECK(first.l.back() == 0.f && a.l.back() == 0.f && a.l == b.l && a.r == b.r && rmsOf(a.l, 96, 4800) > 1e-4);
        // ...wherever in the springs' own count of samples (one in five) it fell asleep: a sound too faint to
        // stir them (280 dB down) on some odd sample of the tail's last quarter second puts the sleep a
        // quarter second after THAT sample, and the count starts again when it wakes.
        {
            std::size_t last = 0;
            for (std::size_t i = 0; i < first.frames(); ++i) last = first.l[i] != 0.f ? i : last;
            for (std::size_t odd = 1; odd <= 4; ++odd) {
                std::unique_ptr<Effect> again = fresh(spring, 0.7f, 0.f, 0.5f, 0.7f);
                Stereo tail(144000);
                tail.l[0] = tail.r[0] = 1.f;
                const std::size_t faintAt = last - 4800 + odd;
                tail.l[faintAt] = 1e-14f;
                through(*again, tail);
                std::size_t asleepAt = 0;
                for (std::size_t i = 0; i < tail.frames(); ++i) asleepAt = tail.l[i] != 0.f || tail.r[i] != 0.f ? i + 1 : asleepAt;
                CHECK(asleepAt == faintAt + 12001); // (a quarter of a second of nothing after the faint sample, to the sample)
                const Stereo then = clickBoth(*again, 3.0, 0.5f, -0.25f);
                CHECK(then.l == b.l && then.r == b.r);
            }
        }
        // ...whichever sample wakes it: the springs' own samples (one in five) are counted from that one.
        for (std::size_t late = 1; late <= 5; ++late) {
            std::unique_ptr<Effect> again = fresh(spring, 0.7f, 0.f, 0.5f, 0.7f);
            Stereo woken(144000), want(144000);
            woken.l[late] = want.l[0] = 0.5f, woken.r[late] = want.r[0] = -0.25f;
            through(*slept, woken);
            through(*again, want);
            bool same = woken.l.back() == 0.f;
            for (std::size_t i = 0; i + late < woken.frames(); ++i) same = same && woken.l[i + late] == want.l[i] && woken.r[i + late] == want.r[i];
            CHECK(same);
        }
        clickBoth(*turned, 0.1, 0.f, 0.f);
        turned->setParam(0, 0.7f), turned->setParam(1, 0.f), turned->setParam(2, 0.5f), turned->setParam(3, 0.7f);
        const Stereo c = clickBoth(*turned, 3.0, 0.5f, -0.25f);
        CHECK(c.l == b.l && c.r == b.r);
        // Asleep, with nothing coming in, what comes out is nothing; at MIX 0 the sound is not touched at all.
        Stereo faint(256);
        faint.l.assign(256, 1e-20f);
        through(*slept, faint);
        CHECK(faint.l[0] == 0.f && faint.l[255] == 0.f);
        slept->setParam(3, 0.f);
        faint.l.assign(256, 1e-20f);
        through(*slept, faint);
        CHECK(faint.l[0] == 1e-20f && faint.l[255] == 1e-20f);
    }

    // HOWEVER IT IS CUT INTO BLOCKS, THE SAME TO THE LAST BIT: through the tail, into sleep, and woken part way
    // through a block by a second sound (the springs' own samples are counted from the sample that wakes it,
    // not from a block's first), through that tail and into sleep again. Blocks of 64, of 48, of odd sizes
    // (1 to 61 in turn) and of 256; in a slot and on a bus; a sound on one side only wakes it too.
    {
        struct Cut { float drip, decay, tone, mix; bool bus; };
        for (const Cut& c : {Cut{0.7f, 0.6f, 0.5f, 0.5f, false}, Cut{1.f, 1.f, 1.f, 1.f, false}, Cut{0.f, 0.f, 0.f, 0.3f, false}, Cut{0.7f, 0.6f, 0.5f, 1.f, true}}) {
            const std::size_t second = 48000, wakes = 25 * second + 1237;
            Stereo in(46 * second);
            Noise noise(31u);
            for (std::size_t i = 0; i < 4800; ++i) in.l[1000 + i] = 0.5f * noise.next(), in.r[1000 + i] = 0.5f * noise.next();
            in.l[24 * second + 7] = in.r[24 * second + 7] = 1e-16f; // too faint to be a sound: it sleeps on
            in.r[wakes] = 0.25f;
            std::vector<float> ways[4];
            const std::size_t sizes[4] = {64, 48, 0, 256}; // 0: odd sizes, 1 to 61 in turn
            for (int way = 0; way < 4; ++way) {
                std::unique_ptr<Effect> e = fresh(spring, c.drip, c.decay, c.tone, c.mix);
                if (c.bus) e->setOnBus(true);
                Stereo io = in;
                for (std::size_t at = 0, n = sizes[way] ? sizes[way] : 1; at < io.frames(); at += n, n = sizes[way] ? sizes[way] : n % 61 + 1) {
                    if (at + n > io.frames()) n = io.frames() - at;
                    e->process(io.l.data() + at, io.r.data() + at, static_cast<int>(n));
                }
                ways[way] = io.l;
                ways[way].insert(ways[way].end(), io.r.begin(), io.r.end());
            }
            std::size_t firstApart = ways[0].size();
            float apart = 0.f;
            for (int way = 1; way < 4; ++way)
                for (std::size_t i = 0; i < ways[0].size(); ++i)
                    if (ways[way][i] != ways[0][i]) firstApart = std::min(firstApart, i), apart = std::fmax(apart, std::fabs(ways[way][i] - ways[0][i]));
            SAY("spring   drip %3.0f%% decay %3.0f%%%s: cut into blocks four ways, %s apart (first at %.2f s, by %g at most)\n", c.drip * 100.0, c.decay * 100.0, c.bus ? " on a bus" : "", firstApart == ways[0].size() ? "never" : "APART", static_cast<double>(firstApart % in.frames()) / 48000.0, static_cast<double>(apart));
            CHECK(firstApart == ways[0].size());
            // (And it did all of it: sounded, slept, slept on through the faint sample, was woken, sounded, slept.)
            CHECK(rmsOf(ways[0], 4800, 24000) > 1e-3 && rmsOf(ways[0], 23 * second, wakes) == 0.0 && rmsOf(ways[0], wakes + 96, wakes + 9600) > 1e-4 && rmsOf(ways[0], 45 * second, 46 * second) == 0.0);
        }
    }

    // AT ANOTHER SAMPLE RATE the springs run at the whole division of it nearest 9600 Hz, and DECAY is still the time it reads.
    for (float rate : {22050.f, 44100.f, 96000.f}) {
        std::unique_ptr<Effect> e = makeEffect(spring, rate, 120.f);
        e->setParam(2, 1.f), e->setParam(3, 1.f);
        Stereo io(static_cast<std::size_t>(8.0 * rate));
        io.l[0] = io.r[0] = 1.f;
        through(*e, io);
        const double got = rt60(bandOf(io.l, 500.0, rate), 1, rate);
        SAY("spring   at %.0f Hz: RT60 at 500 Hz %.2f s (DECAY reads 1.6)\n", static_cast<double>(rate), got);
        CHECK(std::fabs(got / 1.585 - 1.0) < 0.08 && io.l.back() == 0.f && peakOf(io.l) < 1.f);
    }
}

// ---- PLATE ------------------------------------------------------------------------------------------

// HOW EVEN A TAIL FALLS: the energy still to come (as rt60 reads it), in dB, against the straight
// line through it from 5 dB down to 35 dB down. The most it strays from that line, in dB, there.
static double strays(const std::vector<float>& ir, std::size_t from = 1) {
    std::vector<double> left(ir.size() + 1, 0.0);
    for (std::size_t i = ir.size(); i-- > from;) left[i] = left[i + 1] + static_cast<double>(ir[i]) * ir[i];
    const double all = left[from];
    if (all <= 0.0) return 0.0;
    std::size_t a = 0, b = 0;
    for (std::size_t i = from; i < ir.size(); ++i) {
        const double down = 10.0 * std::log10(left[i] / all + 1e-300);
        if (!a && down <= -5.0) a = i;
        if (down <= -35.0) {
            b = i;
            break;
        }
    }
    if (!a || b <= a) return 0.0;
    const double da = 10.0 * std::log10(left[a] / all), db = 10.0 * std::log10(left[b] / all);
    double most = 0.0;
    for (std::size_t i = a; i <= b; ++i) {
        const double line = da + (db - da) * static_cast<double>(i - a) / static_cast<double>(b - a);
        most = std::fmax(most, std::fabs(10.0 * std::log10(left[i] / all) - line));
    }
    return most;
}
// HOW SPIKY THE START IS: the loudest sample against the loudness, over the `ms` after the first sound.
// Noise reads about 3 to 4; a few separate echoes read far more.
static double crest(const std::vector<float>& v, double ms, float floor = 1e-9f) {
    const long at = soundAt(v, floor);
    if (at < 0) return 0.0;
    const std::size_t from = static_cast<std::size_t>(at), to = from + static_cast<std::size_t>(ms * 48.0);
    float peak = 0.f;
    for (std::size_t i = from; i < to && i < v.size(); ++i) peak = std::fmax(peak, std::fabs(v[i]));
    const double rms = rmsOf(v, from, to);
    return rms > 0.0 ? peak / rms : 0.0;
}

// Measured, and pinned (see where each is used).
static const double kPlateWander = 6.96; // dB, lowest to highest: a held 1 kHz sine's level in the plate
static const int kPlateWanderUps = 36;   // times up through its middle in 40 s

static void testPlate() {
    const EffectKind plate = EffectKind::Plate, hall = EffectKind::Hall;
    const EffectInfo& info = effectInfo(plate);
    // Its row: what a song stores, and a TYPE of REVERB.
    CHECK(static_cast<int>(plate) == 14 && std::string(info.word) == "plate" && effectFromWord("plate") == plate && std::string(info.name) == "PLATE");
    CHECK(info.family == EffectFamily::Reverb && effectBus(plate) == 1 && std::string(effectFamily(plate)) == "REVERB" && std::string(info.type) == "PLATE" && info.params == 4);
    CHECK(std::string(info.paramNames[0]) == "PRE" && std::string(info.paramNames[1]) == "DECAY" && std::string(info.paramNames[2]) == "TONE" && std::string(info.paramNames[3]) == "MIX");
    CHECK(info.defaults[0] == 0.1f && info.defaults[1] == 0.45f && info.defaults[2] == 0.6f && info.defaults[3] == 0.3f);
    for (int i = 0; i < 4; ++i) CHECK(effectChoices(plate, i) == 0);
    // How it reads: PRE in ms, DECAY in seconds as HALL's (so a TYPE change carries it untouched), the rest as amounts.
    CHECK(reads(plate, 0, 0.f) == "0 MS" && reads(plate, 0, 0.1f) == "10 MS" && reads(plate, 0, 0.29f) == "29 MS" && reads(plate, 0, 1.f) == "100 MS");
    for (float v : {0.f, 0.13f, 0.45f, 0.5f, 0.77f, 1.f}) CHECK(reads(plate, 1, v) == reads(hall, 1, v));
    CHECK(reads(plate, 1, 0.45f) == "2.0 S" && reads(plate, 1, 1.f) == "20 S" && reads(plate, 2, 0.6f) == "60%" && reads(plate, 3, 0.3f) == "30%");

    // DECAY IS A REAL TIME, and the plate is DENSE. A click, MIX full, PRE 0, TONE at its usual (60%): the RT60
    // against what DECAY reads; separate echoes in the first 100 ms; and how far the fall at 500 Hz strays
    // from a straight line (in dB, see strays()).
    //   DECAY      80 Hz    500 Hz   8 kHz    echoes   strays
    //   0.3 s      x0.89    x1.04    x0.92    1374     2.2 dB   (a third of a second is under one trip round both loops)
    //   0.86 s     x0.88    x1.06    x0.89    1397     1.3
    //   2.45 s     x0.82    x1.02    x0.78    1411     1.4
    //   7.0 s      x0.78    x1.01    x0.66    1406     0.6
    //   20 s       x0.78    x1.00    x0.61    1406     0.4
    // A plate is thin at the bottom and bright at the top, at any DECAY: in each loop, below 200 Hz the tail is
    // made to last 0.75 of DECAY and above TONE's corner 0.4 of it (shelves set from the trip, as HALL's are).
    // With a plain lowpass in the loops and nothing for the lows (before 2026-11-13), 80 Hz lasted x1.00 and
    // 8 kHz x0.27 at 20 s: held noise at DECAY 20 s came out 3 dB heavier at 80 Hz than at 1 kHz (see BRIGHT
    // AT ANY DECAY). The smearing stages are held to ring no longer than 0.45 of DECAY: without that a 0.3 s
    // plate measured 0.57 s (x1.9) and 0.86 s x1.17. The
    // second smear in each loop is turned the other way from the classic plate's (-0.4 for +0.5): with it as it
    // was, the lows lasted 15% longer than DECAY says (a smear that way round holds the lows three times its length).
    // (The old REVERB: about 200 echoes; HALL 640 to 1210.)
    {
        const double want80[5] = {0.892, 0.880, 0.815, 0.777, 0.784}, want500[5] = {1.036, 1.058, 1.021, 1.005, 1.002}, want8k[5] = {0.923, 0.890, 0.776, 0.664, 0.607};
        int row = 0;
        double last = 0.0;
        for (float decay : {0.f, 0.25f, 0.5f, 0.75f, 1.f}) {
            const double want = 0.3 * std::pow(20.0 / 0.3, decay);
            const std::vector<float> ir = clickOf(*fresh(plate, 0.f, decay, 0.6f, 1.f), std::fmin(45.0, 2.0 + want * 1.3), 1.f);
            const double mid = rt60(bandOf(ir, 500.0)), low = rt60(bandOf(ir, 80.0)), high = rt60(bandOf(ir, 8000.0)), stray = strays(bandOf(ir, 500.0));
            const int echoes = echoesIn(ir, 0.0005, 0.1);
            SAY("plate    decay %5.2f s: RT60 at 80 Hz x %.3f, at 500 Hz x %.3f, at 8 kHz x %.3f; %d echoes in the first 100 ms; strays %.2f dB from an even fall\n", want, low / want, mid / want, high / want, echoes, stray);
            CHECK(std::fabs(mid / want - 1.0) < 0.07 && low / want > 0.7 && low / want < 0.95); // within 7% at 500 Hz, at every DECAY; the lows shorter
            CHECK(std::fabs(mid / want - want500[row]) < 0.02 && std::fabs(low / want - want80[row]) < 0.03 && std::fabs(high / want - want8k[row]) < 0.03);
            CHECK(echoes > 1300 && echoes < 1500);
            CHECK(stray < (decay == 0.f ? 2.6 : 1.6));
            CHECK(mid > 2.0 * last);
            last = mid;
            ++row;
        }
    }

    // THE START FALLS AT ONCE. A click, PRE 0, MIX full: left and right's energy in 10 ms frames, and read off
    // the energy still to come (as rt60): EDT, the time to fall the first 10 dB, times 6, and T20 (from 5 to 25
    // dB down, times 3), against what DECAY reads. An even fall has EDT about T20; a tail that stands level
    // before it falls has a long EDT.
    //              loudest 10 ms   150 ms on      EDT      T20      before 2026-11-13: loudest, 150 ms on, EDT
    //   PLATE 0.3 s    60 ms       -14.0 dB     x2.23    x1.05     150 ms, 0.0 dB, x3.67: level for 170 ms
    //   PLATE 0.86 s   50 ms        -3.9        x1.26    x0.86     140 ms, -0.7, x1.43
    //   PLATE 2.0 s   100 ms        -1.5        x0.90    x0.85     130 ms, -0.7, x0.96
    //   HALL 0.3 s     40 ms       -12.1        x2.37    x0.90     (SIZE at its usual; every line bent since 2026-11-25:
    //   HALL 0.86 s    40 ms       -10.6        x0.89    x0.60      it read -11.0 / -9.8 / -8.5 dB, EDT x2.41 / x0.91 /
    //   HALL 2.0 s     40 ms        -9.3        x0.49    x0.60      x0.51, T20 x0.85 / x0.57 / x0.57)
    // The taps were read before DECAY's gains were taken (at the end of each half of a loop), so a tap 120 ms
    // in was as loud as one 5 ms in. Now each tap is turned down for how far into its half it is. At 2 s the
    // plate still builds for its first 150 ms: the taps in the second half of each loop join 172 ms in, once
    // the sound has got there, and add as much as the tail has fallen.
    {
        const auto shape = [](Effect& e, double seconds, double* peakMs, double* at150, double* edt, double* t20) {
            const Stereo io = clickBoth(e, seconds);
            std::vector<double> energy(io.frames());
            for (std::size_t i = 0; i < io.frames(); ++i) energy[i] = static_cast<double>(io.l[i]) * io.l[i] + static_cast<double>(io.r[i]) * io.r[i];
            double loudest = 0.0;
            for (std::size_t f = 0; f < 50; ++f) {
                double sum = 0.0;
                for (std::size_t i = f * 480; i < (f + 1) * 480; ++i) sum += energy[i];
                if (sum > loudest) loudest = sum, *peakMs = 10.0 * static_cast<double>(f);
                if (f == 15) *at150 = sum;
            }
            *at150 = dB(std::sqrt(*at150 / loudest));
            std::vector<double> left(energy.size() + 1, 0.0);
            for (std::size_t i = energy.size(); i-- > 1;) left[i] = left[i + 1] + energy[i];
            double t5 = -1.0, t10 = -1.0, t25 = -1.0;
            for (std::size_t i = 1; i < energy.size() && t25 < 0.0; ++i) {
                const double down = 10.0 * std::log10(left[i] / left[1] + 1e-300), t = static_cast<double>(i) / 48000.0;
                if (t5 < 0.0 && down <= -5.0) t5 = t;
                if (t10 < 0.0 && down <= -10.0) t10 = t;
                if (down <= -25.0) t25 = t;
            }
            *edt = 6.0 * t10, *t20 = 3.0 * (t25 - t5);
        };
        const float decays[3] = {0.f, 0.25f, 0.45f};
        const double wantPeak[3] = {60, 50, 100}, want150[3] = {-14.0, -3.9, -1.5}, wantEdt[3] = {2.23, 1.26, 0.90}, wantT20[3] = {1.05, 0.86, 0.85};
        for (int i = 0; i < 3; ++i) {
            const double want = 0.3 * std::pow(20.0 / 0.3, decays[i]);
            double peak = 0, at150 = 0, edt = 0, t20 = 0, hPeak = 0, h150 = 0, hEdt = 0, hT20 = 0;
            shape(*fresh(plate, 0.f, decays[i], 0.6f, 1.f), 2.0 + want * 1.3, &peak, &at150, &edt, &t20);
            shape(*fresh(hall, 0.6f, decays[i], 0.5f, 1.f), 2.0 + want * 1.3, &hPeak, &h150, &hEdt, &hT20);
            SAY("plate    decay %4.2f s: loudest 10 ms at %3.0f ms, 150 ms on %5.1f dB, EDT x %.2f, T20 x %.2f; HALL %3.0f ms, %5.1f dB, x %.2f, x %.2f\n", want, peak, at150, edt / want, t20 / want, hPeak, h150, hEdt / want, hT20 / want);
            CHECK(std::fabs(peak - wantPeak[i]) < 15.0 && std::fabs(at150 - want150[i]) < 1.0 && std::fabs(edt / want - wantEdt[i]) < 0.06 && std::fabs(t20 / want - wantT20[i]) < 0.04);
        }
    }

    // THE START. When it first answers: PRE to the sample, and then 8.9 ms (the left's first tap) and 11.9 ms (the right's).
    //   PRE      0     10 ms   50 ms   100 ms
    //   left    429    909     2829    5229 samples
    //   right   569   1049     2969    5369
    {
        const float pres[4] = {0.f, 0.1f, 0.5f, 1.f};
        for (int i = 0; i < 4; ++i) {
            const Stereo io = clickBoth(*fresh(plate, pres[i], 0.45f, 0.6f, 1.f), 0.5);
            const long gap = std::lround(pres[i] * 4800.f);
            SAY("plate    PRE %3.0f%%: first sound at %ld (left), %ld (right) samples\n", pres[i] * 100.0, soundAt(io.l, 1e-9f), soundAt(io.r, 1e-9f));
            CHECK(soundAt(io.l, 1e-9f) == gap + 429 && soundAt(io.r, 1e-9f) == gap + 569);
        }
    }
    // NO EARLY ECHOES TO PICK OUT: from its first sound the plate is a wash, not a few clicks. Its loudest
    // sample against its loudness (a crest), over the first 20 and 50 ms after its first sound; noise reads
    // about 3.5 to 4.5, separate echoes far more:
    //              20 ms    50 ms    strays (500 Hz)   echoes in the first 100 ms
    //   PLATE      4.08     4.40     2.1 dB            1412
    //   HALL       3.99     4.10     1.4 dB            1469      (the 16-line HALL, 2026-12-01; the 8-line one read 10.4, 9.7,
    //                                                              1.4 dB, 1192, and 10.2, 9.8, 0.6 dB, 1244 until every line was bent)
    //   ROOM       4.45     4.90     1.3 dB            1476      (the 16-line ROOM; the old Schroeder ROOM read 31.0, 35.6, 1.1 dB, 203)
    // (Without its four short smearing stages ahead of the classic four, PLATE read 11.4 and 10.7: a click at
    // 8.9 ms, a silent gap, another at 12 ms.) DECAY 2.0 s, PRE 0; HALL and ROOM at their usual settings.
    {
        const std::vector<float> p = clickOf(*fresh(plate, 0.f, 0.45f, 0.6f, 1.f), 3.0, 1.f), h = clickOf(*fresh(hall, 0.f, 0.45f, 0.5f, 1.f), 3.0, 1.f), r = clickOf(*fresh(EffectKind::Reverb, 0.6f, 0.5f, 1.f), 3.0, 1.f);
        SAY("plate    the first 20 / 50 ms after the first sound, its loudest sample against its loudness: PLATE %.2f / %.2f, HALL %.2f / %.2f, ROOM %.2f / %.2f\n", crest(p, 20), crest(p, 50), crest(h, 20), crest(h, 50), crest(r, 20), crest(r, 50));
        SAY("plate    strays from an even fall (500 Hz): PLATE %.2f dB, HALL %.2f dB, ROOM %.2f dB; echoes in 100 ms: %d, %d, %d\n", strays(bandOf(p, 500.0)), strays(bandOf(h, 500.0)), strays(bandOf(r, 500.0)), echoesIn(p, 0.0005, 0.1), echoesIn(h, 0.0005, 0.1), echoesIn(r, 0.0005, 0.1));
        CHECK(crest(p, 20) < 4.5 && crest(p, 50) < 5.0 && crest(h, 20) < 4.5 && crest(h, 50) < 5.0 && crest(r, 20) < 5.0 && crest(r, 50) < 5.5);
        // The tool: noise reads about 4; one click in silence reads the square root of the samples.
        std::vector<float> noise(4800), click(4800, 0.f);
        Noise n(2u);
        for (float& v : noise) v = n.next();
        click[100] = 1.f;
        CHECK(crest(noise, 50) > 1.5 && crest(noise, 50) < 2.0 && std::fabs(crest(click, 20) - std::sqrt(960.0)) < 1e-6); // (uniform noise: its crest is the square root of 3)
    }

    // BRIGHT. Held noise, MIX full, PRE 10 ms, DECAY 2.0 s: the plate at each pitch against the noise, in dB.
    //   TONE    80 Hz   250 Hz   1 kHz   4 kHz   8 kHz   14 kHz
    //   0%      -1.6    -0.7     -1.6    -5.8     -9.9   -14.1     dark: TONE's corner at 1.2 kHz
    //   60%     -1.6    -0.6     -0.5    -1.1     -2.2    -3.9     its usual: 6.1 kHz
    //   100%    -1.6    -0.6     -0.4    -0.6     -1.2    -2.5     bright: 18 kHz
    // (The gentle cut on the way in is at three times TONE's corner; it was twice, and 14 kHz read -5.4 at 60%.)
    {
        const double hz[6] = {80, 250, 1000, 4000, 8000, 14000};
        const double rows[3][6] = {{-1.6, -0.7, -1.6, -5.8, -9.9, -14.1}, {-1.6, -0.6, -0.5, -1.1, -2.2, -3.9}, {-1.6, -0.6, -0.4, -0.6, -1.2, -2.5}};
        const float tones[3] = {0.f, 0.6f, 1.f};
        for (int t = 0; t < 3; ++t) {
            Stereo io(48000 * 10);
            Noise noise(3u);
            for (std::size_t i = 0; i < io.frames(); ++i) io.l[i] = io.r[i] = 0.25f * noise.next();
            const std::vector<float> in = io.l;
            through(*fresh(plate, 0.1f, 0.45f, tones[t], 1.f), io);
            char line[256] = "";
            for (int i = 0; i < 6; ++i) {
                const double level = dB(rmsOf(bandOf(io.l, hz[i]), 5 * 48000) / rmsOf(bandOf(in, hz[i]), 5 * 48000));
                std::snprintf(line + std::strlen(line), sizeof line - std::strlen(line), " %5.0f Hz %6.1f", hz[i], level);
                CHECK(std::fabs(level - rows[t][i]) < 0.5);
            }
            SAY("plate    tone %3.0f%%: held noise comes out at%s dB\n", tones[t] * 100.0, line);
        }
    }

    // WIDE: left and right nearly unrelated (1 the same, 0 unrelated): 0.004 in the first 100 ms, 0.000 after.
    // It takes left and right in together (as the classic plate does): a click on the left alone fills both
    // sides alike, 0.0 dB apart.
    {
        const Stereo both = clickBoth(*fresh(plate, 0.1f, 0.45f, 0.6f, 1.f), 3.0), one = clickBoth(*fresh(plate, 0.1f, 0.45f, 0.6f, 1.f), 3.0, 1.f, 0.f);
        const double early = alike(both.l, both.r, 1, 4800), later = alike(both.l, both.r, 4800, 96000), across = dB(rmsOf(one.r, 4800, 96000) / rmsOf(one.l, 4800, 96000));
        SAY("plate    left and right alike %.3f early, %.3f later; a click on the left: right is %.1f dB of the left\n", early, later, across);
        CHECK(std::fabs(early) < 0.05 && std::fabs(later) < 0.05 && std::fabs(across) < 0.3 && std::fabs(dB(rmsOf(both.l, 4800, 96000) / rmsOf(both.r, 4800, 96000))) < 1.0);
    }
    // Left and right are taken in together, to the bit: a click on the right alone is a click on the left alone,
    // and half of one in each.
    {
        const Stereo l = clickBoth(*fresh(plate, 0.1f, 0.45f, 0.6f, 1.f), 1.0, 1.f, 0.f), r = clickBoth(*fresh(plate, 0.1f, 0.45f, 0.6f, 1.f), 1.0, 0.f, 1.f), both = clickBoth(*fresh(plate, 0.1f, 0.45f, 0.6f, 1.f), 1.0, 0.5f, 0.5f);
        CHECK(l.l == r.l && l.r == r.r && l.l == both.l && l.r == both.r && rmsOf(r.r, 909) > 1e-3);
    }
    // THE SAME AT ANY LEVEL, and never asleep while sound comes in: noise 260 dB down (so faint that what goes round
    // in the plate is under what it calls quiet, but sound all the same) comes out as the same noise at full does,
    // turned down by as much: 2.5e-3 apart, scaled back up (the plate's floor, 360 dB down, is only 100 dB under
    // this noise). Let fall asleep with sound coming in, it woke at once, a fresh plate with its bend started
    // again: 0.25 apart.
    {
        Stereo loud(4 * 48000), faint(0);
        Noise noise(12u);
        for (std::size_t i = 0; i < loud.frames(); ++i) loud.l[i] = 0.25f * noise.next(), loud.r[i] = 0.25f * noise.next();
        faint = loud;
        for (std::size_t i = 0; i < faint.frames(); ++i) faint.l[i] *= 1e-13f, faint.r[i] *= 1e-13f;
        through(*fresh(plate, 0.1f, 0.45f, 0.6f, 1.f), loud);
        through(*fresh(plate, 0.1f, 0.45f, 0.6f, 1.f), faint);
        double worst = 0.0;
        for (std::size_t i = 0; i < loud.frames(); ++i) worst = std::fmax(worst, std::fabs(1e13 * faint.l[i] - loud.l[i]));
        SAY("plate    noise 260 dB down comes out as noise at full does, 260 dB down: apart by %.1e (the loud noise's own peak %.2f)\n", worst, static_cast<double>(peakOf(loud.l)));
        CHECK(worst < 1e-2 && peakOf(loud.l) > 0.1f);
    }
    // PRE LANDS: turned while sounding, once it has got there the gap is a whole number of samples again. Two
    // plates with the same past, PRE turned from 80 ms to 29 ms in both; one is then given a click at 2 s. What the
    // click adds is to the sample what it adds to two plates that were at 29 ms all along (at that same moment:
    // the bend moves with time), and it begins 1392 + 429 samples after the click.
    {
        Stereo turned[2], still[2];
        Noise noise(11u);
        Stereo in(3 * 48000);
        for (std::size_t i = 0; i < 24000; ++i) in.l[i] = in.r[i] = 0.25f * noise.next();
        for (int k = 0; k < 2; ++k) {
            turned[k] = still[k] = in;
            if (k == 0) turned[k].l[2 * 48000] = turned[k].r[2 * 48000] = still[k].l[2 * 48000] = still[k].r[2 * 48000] = 1.f;
            std::unique_ptr<Effect> a = fresh(plate, 0.8f, 0.45f, 0.6f, 1.f), b = fresh(plate, 0.29f, 0.45f, 0.6f, 1.f);
            through(*a, turned[k], 0, 12000);
            a->setParam(0, 0.29f);
            through(*a, turned[k], 12000, in.frames());
            through(*b, still[k]);
        }
        float apart = 0.f, loud = 0.f;
        std::vector<float> added(in.frames() - 2 * 48000);
        for (std::size_t i = 0; i < added.size(); ++i) {
            added[i] = turned[0].l[2 * 48000 + i] - turned[1].l[2 * 48000 + i];
            apart = std::fmax(apart, std::fabs(added[i] - (still[0].l[2 * 48000 + i] - still[1].l[2 * 48000 + i])));
            loud = std::fmax(loud, std::fabs(added[i]));
        }
        SAY("plate    PRE turned and landed: a click then differs from one in a plate never turned by %.1e at most (the click's own sound %.3f)\n", static_cast<double>(apart), static_cast<double>(loud));
        CHECK(apart < 1e-6f && loud > 0.01f && soundAt(added, 1e-9f) == 1392 + 429);
    }
    // ABOUT AS LOUD AT ANY DECAY. Held noise, MIX full: -2.3 dB at 0.3 s, -3.1 at 2.45 s, -2.7 at 20 s (HALL: -2.1 to -4.4).
    for (float decay : {0.f, 0.5f, 1.f}) {
        Stereo io(48000 * 20);
        Noise noise(3u);
        for (std::size_t i = 0; i < io.frames(); ++i) io.l[i] = io.r[i] = 0.25f * noise.next();
        const double inRms = rmsOf(io.l);
        through(*fresh(plate, 0.1f, decay, 0.6f, 1.f), io);
        const double level = dB(rmsOf(io.l, 19 * 48000, 20 * 48000) / inRms);
        SAY("plate    decay %3.0f%%: held noise comes out at %.1f dB\n", decay * 100.0, level);
        CHECK(level > -3.6 && level < -1.8);
    }

    // BRIGHT AT ANY DECAY, and thin at the bottom. Held noise for 30 s, MIX full, PRE 10 ms, DECAY 20 s: each
    // pitch against the noise, in dB, over the last 10 s (HALL at its usual SIZE and TONE 50%, for the eye).
    //   TONE           80 Hz   250 Hz   1 kHz   8 kHz   14 kHz
    //   60%    PLATE    0.0     0.9      0.8    -1.8     -4.6
    //   100%   PLATE    0.0     0.9      0.9    -0.0     -3.0
    //   50%    HALL     0.8     2.1      0.8    -2.4     -4.4     (0.5, 0.9, 0.7, -1.8, -2.9 until every line was bent)
    // Before 2026-11-13 (a plain lowpass in the loops, nothing for the lows) the plate tilted dark and heavy
    // as DECAY grew: at 60% +3.5 +4.1 +3.2 -4.3 -8.1, at 100% +3.5 +4.1 +3.6 +1.4 -1.9.
    {
        const double hz[5] = {80, 250, 1000, 8000, 14000};
        const double rows[2][5] = {{0.0, 0.9, 0.8, -1.8, -4.6}, {0.0, 0.9, 0.9, -0.0, -3.0}};
        const float tones[2] = {0.6f, 1.f};
        for (int t = 0; t < 3; ++t) {
            Stereo io(48000 * 30);
            Noise noise(5u);
            for (std::size_t i = 0; i < io.frames(); ++i) io.l[i] = io.r[i] = 0.25f * noise.next();
            const std::vector<float> in = io.l;
            through(t < 2 ? *fresh(plate, 0.1f, 1.f, tones[t], 1.f) : *fresh(hall, 0.6f, 1.f, 0.5f, 1.f), io);
            char line[256] = "";
            double level[5];
            for (int i = 0; i < 5; ++i) {
                level[i] = dB(rmsOf(bandOf(io.l, hz[i]), 20 * 48000) / rmsOf(bandOf(in, hz[i]), 20 * 48000));
                std::snprintf(line + std::strlen(line), sizeof line - std::strlen(line), " %5.0f Hz %6.1f", hz[i], level[i]);
                if (t < 2) CHECK(std::fabs(level[i] - rows[t][i]) < 0.5);
            }
            SAY("plate    %s, DECAY 20 s: held noise comes out at%s dB\n", t == 0 ? "PLATE TONE 60%" : (t == 1 ? "PLATE TONE 100%" : "HALL TONE 50%"), line);
            if (t < 2) CHECK(level[0] < level[2] - 0.4 && level[1] < level[2] + 1.0 && level[4] > level[2] - (t ? 4.0 : 6.5)); // no heavier at the bottom than in the middle; the top not far under it
        }
    }

    // NO COPY OF THE SOUND COMES BACK LATE, so at MIX 50% nothing combs. The plate alone against the noise that
    // went in, 0 to 10 ms late: alike 0.016 at most (a copy would read 1). A held sine at 39 pitches from 100 Hz
    // to 11 kHz at MIX 50%: -10.1 to +3.4 dB, -2.0 on average: what any room does to a held sine (HALL at its
    // usual: -10.5 to +2.3, -2.7; -15.9 to +2.9, -2.8 until every line was bent), not the even notches of a comb.
    {
        Stereo io(48000 * 4);
        Noise noise(9u);
        for (std::size_t i = 0; i < io.frames(); ++i) io.l[i] = io.r[i] = 0.25f * noise.next();
        const std::vector<float> in = io.l;
        through(*fresh(plate, 0.f, 0.45f, 0.6f, 1.f), io);
        double most = 0.0;
        for (int lag = 0; lag <= 480; ++lag) {
            double ab = 0, aa = 0, bb = 0;
            for (std::size_t i = 48000; i < io.frames(); ++i) ab += static_cast<double>(io.l[i]) * in[i - lag], aa += static_cast<double>(io.l[i]) * io.l[i], bb += static_cast<double>(in[i - lag]) * in[i - lag];
            most = std::fmax(most, std::fabs(ab / std::sqrt(aa * bb)));
        }
        SAY("plate    the plate alone against the sound that went in, 0 to 10 ms late: alike %.3f at most\n", most);
        CHECK(most < 0.04);
        double lo = 1e9, hi = -1e9, sum = 0.0;
        int n = 0;
        for (int f = 100; f < 12000; f = static_cast<int>(f * 1.13) + 1) {
            const double level = levelAt(*fresh(plate, 0.1f, 0.45f, 0.6f, 0.5f), f);
            lo = std::fmin(lo, level), hi = std::fmax(hi, level), sum += level, ++n;
        }
        SAY("plate    MIX 50%%, a held sine at %d pitches: %.1f to %.1f dB, %.1f on average\n", n, lo, hi, sum / n);
        CHECK(n == 39 && lo > -12.0 && hi < 4.0 && std::fabs(sum / n + 2.0) < 0.6);
    }
    // MIX: the sound and the plate swap over at equal power. Before the plate answers, what comes out is the
    // sound alone times cos(MIX x 90 degrees); after, plus sin of it times the plate alone.
    {
        const std::vector<float> in = sineOf(1000.0, 0.25, 48000);
        std::vector<float> out, room;
        wetOf(*fresh(plate, 0.1f, 0.45f, 0.6f, 1.f), in, &room);
        for (float mix : {0.3f, 0.5f, 1.f}) {
            wetOf(*fresh(plate, 0.1f, 0.45f, 0.6f, mix), in, &out);
            const float dry = mix == 1.f ? 0.f : std::cos(1.5707963f * mix), share = std::sin(1.5707963f * mix);
            bool before = true, after = true;
            for (std::size_t i = 0; i < 909; ++i) before = before && std::fabs(out[i] - dry * in[i]) < 1e-6f;
            for (std::size_t i = 909; i < in.size(); ++i) after = after && std::fabs(out[i] - (dry * in[i] + share * room[i])) < 2e-6f;
            CHECK(before && after && rmsOf(room, 24000) > 0.02);
        }
    }
    // ON A BUS: no dry sound at all, and the same plate (MIX is its LEVEL): what a slot gives at MIX full, to the
    // sample. (Before the plate answers, nothing but its floor, 360 dB down: see plate.cpp.)
    {
        std::unique_ptr<Effect> on = fresh(plate, 0.1f, 0.45f, 0.6f, 1.f), in = fresh(plate, 0.1f, 0.45f, 0.6f, 1.f), half = fresh(plate, 0.1f, 0.45f, 0.6f, 0.3f);
        on->setOnBus(true);
        half->setOnBus(true);
        const std::vector<float> wet = clickOf(*on, 3.0, 1.f), both = clickOf(*in, 3.0, 1.f), some = clickOf(*half, 3.0, 1.f);
        CHECK(std::fabs(wet[0]) < 1e-15f && peakOf(std::vector<float>(wet.begin(), wet.begin() + 909)) < 1e-15f && rmsOf(wet, 909) > 1e-3);
        CHECK(wet == both);
        double worst = 0.0;
        for (std::size_t i = 0; i < wet.size(); ++i) worst = std::fmax(worst, std::fabs(static_cast<double>(some[i]) - 0.3 * wet[i]));
        CHECK(worst < 1e-6);
        // ...and a held sine on a bus comes back with none of itself: before the plate answers, nothing.
        std::unique_ptr<Effect> sine = fresh(plate, 0.1f, 0.45f, 0.6f, 1.f);
        sine->setOnBus(true);
        std::vector<float> got;
        wetOf(*sine, sineOf(1000.0, 0.25, 4800), &got);
        CHECK(peakOf(std::vector<float>(got.begin(), got.begin() + 909)) < 1e-15f && peakOf(got) > 0.01f);
    }

    // THE BEND: the two bent smears move, so the tail does not sit on one note. A held 1 kHz sine, MIX full:
    // its level in the plate wanders (a plate that stood still would hold it to a thousandth of a dB).
    // Over 40 s from the 10th, a reading every 100 ms: see kPlateWander.
    {
        Stereo io(50 * 48000);
        io.l = io.r = sineOf(1000.0, 0.25, io.frames());
        through(*fresh(plate, 0.1f, 0.45f, 0.6f, 1.f), io);
        std::vector<double> level;
        for (std::size_t at = 10 * 48000; at + 4800 <= io.frames(); at += 4800) level.push_back(dB(partAt(io.l.data() + at, 4800, 1000.0)));
        double low = level[0], high = level[0], mean = 0.0;
        for (double v : level) low = std::fmin(low, v), high = std::fmax(high, v), mean += v / static_cast<double>(level.size());
        int ups = 0;
        for (std::size_t i = 1; i < level.size(); ++i) ups += level[i - 1] < mean && level[i] >= mean ? 1 : 0;
        SAY("plate    a held 1 kHz sine: its level in the plate wanders %.2f dB, up through its middle %d times in 40 s\n", high - low, ups);
        CHECK(std::fabs((high - low) - kPlateWander) < 0.1 * kPlateWander && std::abs(ups - kPlateWanderUps) <= 2);
    }

    // A TURNED SETTING GLIDES: each turned end to end at once under a held 100 Hz sine at MIX 50%. Two readings
    // while it gets there, each against the same with nothing turned (the rougher of before and after): the
    // largest step, and the sharpest corner (a click is a corner).
    //            down: step  corner     up: step  corner
    //   PRE         1.91     3.03          1.53     2.16
    //   DECAY       1.00     1.00          1.42     1.69
    //   TONE        1.00     1.00          1.00     1.00
    //   MIX         0.97     4.85          1.00     3.84
    // MIX's corner is the glide setting off (the same Glide as every new effect's), against a plate whose
    // steady sound under a 100 Hz sine is very smooth: 5.3e-4 in all, under a 0.5 sine (a click of 0.01 reads 0.01).
    // PRE bends the pitch for a moment while the gap changes length (about a tenth of a second, as HALL's SIZE
    // does): going to none the plate's sound is read up to twice as fast, an octave up, so its steps are twice
    // the size. DECAY turned up from 0.3 s to 20 s: the plate fills up louder than it stood at 0.3 s. Neither is
    // a click: the corners say so. DECAY glides in 0.1 s, not 0.03: from 0.3 s up the far taps are turned up
    // thirty times (see THE START FALLS AT ONCE), and in 0.03 s that read 1.70 and 3.97 turned up.
    for (int p = 0; p < 4; ++p)
        for (int up = 0; up < 2; ++up) {
            std::unique_ptr<Effect> h = fresh(plate, 0.1f, 0.45f, 0.6f, 0.5f);
            h->setParam(p, up ? 0.f : 1.f);
            Stereo io(5 * 48000);
            io.l = io.r = sineOf(100.0, 0.5, io.frames());
            for (std::size_t i = 0; i < 4800; ++i) io.l[i] = io.r[i] = io.l[i] * static_cast<float>(i) / 4800.f; // faded in: a sine that starts at once is a click of its own, and the plate rings with it
            through(*h, io, 0, 96000);
            h->setParam(p, up ? 1.f : 0.f);
            through(*h, io, 96000, io.frames());
            const auto corner = [&](std::size_t from, std::size_t to) {
                double most = 0.0;
                for (std::size_t i = from + 2; i < to; ++i) most = std::fmax(most, std::fabs(static_cast<double>(io.l[i]) - 2.0 * io.l[i - 1] + io.l[i - 2]));
                return most;
            };
            const double steady = std::fmax(largestJump(io.l, 48000, 96000), largestJump(io.l, 4 * 48000, 5 * 48000)), steadyCorner = std::fmax(corner(48000, 96000), corner(4 * 48000, 5 * 48000));
            const double step = largestJump(io.l, 96000 - 1, 4 * 48000) / steady, sharp = corner(96000 - 2, 4 * 48000) / steadyCorner;
            SAY("plate    %-5s turned %-4s at once: the largest step is %.2f of the steady one, the sharpest corner %.2f (%.1e)\n", info.paramNames[p], up ? "up" : "down", step, sharp, sharp * steadyCorner);
            CHECK(step < (p == 0 ? 2.2 : (p == 1 ? 1.7 : 1.1)));
            CHECK(sharp < (p == 0 ? 3.5 : 2.5) || (p == 3 && sharp * steadyCorner < 1e-3)); // (MIX: see above)
        }
    // MIX 0 IS THE SOUND UNTOUCHED, TO THE BIT, awake or asleep: sound far too faint to be sound (under 1e-15,
    // which the plate takes in as none) comes out as it came, and a -0 stays -0. (Before 2026-11-13 the faint
    // samples came out as 0 while the plate was awake, and as they were while it slept: 1002 of these differed.
    // HALL does the same: not changed here.)
    {
        std::unique_ptr<Effect> h = fresh(plate, 0.1f, 0.45f, 0.6f, 0.f);
        Stereo io(48000);
        Noise noise(13u);
        for (std::size_t i = 0; i < io.frames(); ++i) io.l[i] = 0.25f * noise.next(), io.r[i] = 0.25f * noise.next();
        for (std::size_t i = 24000; i < 25000; ++i) io.l[i] *= 4e-16f, io.r[i] *= -4e-16f; // awake: loud sound just before
        io.l[25000] = -0.f, io.r[25001] = 1e-39f;
        const Stereo in = io;
        through(*h, io);
        int apart = 0;
        for (std::size_t i = 0; i < io.frames(); ++i)
            apart += std::memcmp(&io.l[i], &in.l[i], sizeof(float)) != 0 || std::memcmp(&io.r[i], &in.r[i], sizeof(float)) != 0 ? 1 : 0;
        SAY("plate    MIX 0, awake, sound 300 dB down and a -0: %d samples differ from what came in\n", apart);
        CHECK(apart == 0 && std::fabs(in.l[24500]) < 1e-15f && std::fabs(in.l[24500]) > 0.f);
    }
    // ...and MIX turned to none LANDS: the sound untouched, to the bit, within a second.
    {
        std::unique_ptr<Effect> h = fresh(plate, 0.1f, 0.45f, 0.6f, 1.f);
        const std::vector<float> in = sineOf(1000.0, 0.25, 96000);
        Stereo io(96000);
        io.l = io.r = in;
        through(*h, io, 0, 48000);
        h->setParam(3, 0.f);
        through(*h, io, 48000, 96000);
        bool untouched = true;
        for (std::size_t i = 72000; i < 96000; ++i) untouched = untouched && io.l[i] == in[i] && io.r[i] == in[i];
        CHECK(untouched && io.l[48100] != in[48100]);
    }

    // SILENCE IN, SILENCE OUT IN THE END, AND NOTHING TOO SMALL TO HOLD ON THE WAY, with the processor's
    // flush-to-zero off. A click, then nothing: the plate fades on a floor 360 dB down, and a second after
    // it has held nothing over 240 dB down it is asleep: exact zeros.
    //   DECAY 2.0 s: the last sample that is not zero 8.9 s after the click; 0.3 s: 2.1 s; 20 s: 76 s.
    {
        struct Row { float pre, decay, tone, mix; double seconds, asleepBy; };
        const Row rows[4] = {{0.1f, 0.45f, 0.6f, 1.f, 12.0, 8.91}, {0.f, 0.f, 1.f, 0.5f, 4.0, 2.14}, {1.f, 0.f, 0.f, 1.f, 4.0, 2.18}, {0.3f, 1.f, 0.75f, 1.f, 90.0, 76.4}};
        for (const Row& row : rows) {
            std::unique_ptr<Effect> h = fresh(plate, row.pre, row.decay, row.tone, row.mix);
            const TooSmall marks;
            Stereo io(static_cast<std::size_t>(row.seconds * 48000.0));
            io.l[0] = io.r[0] = 1.f;
            through(*h, io);
            const bool seen = marks.seen();
            std::size_t last = 0;
            float smallest = 1.f;
            for (std::size_t i = 1; i < io.frames(); ++i) {
                if (io.l[i] != 0.f) last = i, smallest = std::fmin(smallest, std::fabs(io.l[i]));
                if (io.r[i] != 0.f) last = i > last ? i : last, smallest = std::fmin(smallest, std::fabs(io.r[i]));
            }
            SAY("plate    decay %5.2f s pre %3.0f%%: the last sample that is not zero is %.2f s in; the smallest that came out is %.1e\n", 0.3 * std::pow(20.0 / 0.3, row.decay), row.pre * 100.0, static_cast<double>(last) / 48000.0, static_cast<double>(smallest));
            CHECK(!seen);
            CHECK(std::fabs(static_cast<double>(last) / 48000.0 - row.asleepBy) < 0.06 * row.asleepBy + 0.05);
            CHECK(smallest > 1e-25f && io.l.back() == 0.f && io.r.back() == 0.f);
        }
        // The same with sound coming in that is itself too small to hold (another effect's dying tail): it is taken as none.
        std::unique_ptr<Effect> h = fresh(plate, 0.1f, 0.f, 1.f, 0.5f);
        Stereo io(5 * 48000);
        io.l.assign(io.frames(), 1e-39f);
        io.r.assign(io.frames(), -1e-39f);
        io.l[0] = io.r[0] = 0.5f;
        const TooSmall marks;
        through(*h, io);
        const bool seen = marks.seen();
        CHECK(!seen && rmsOf(io.l, 909, 4800) > 1e-3 && io.l.back() == 0.f && io.r.back() == 0.f);
    }
    CHECK(sameFlushed(plate, 0.1f, 0.f, 0.75f, 0.5f, 4.0)); // the same with the processor's flush-to-zero on or off, to the bit
    CHECK(sameFlushed(plate, 0.6f, 0.3f, 0.2f, 1.f, 8.0));
    // And by the clock (the app's way, flush-to-zero OFF): a block of 64 is no slower late in a tail than
    // early, and asleep it is next to nothing.
    {
        std::unique_ptr<Effect> h = fresh(plate, 0.1f, 0.45f, 0.6f, 1.f);
        const TailTimes took = tailTimes(*h, 40);
        SAY("flush    plate (flush-to-zero OFF): a block takes %.2f us early, %.2f us at its slowest, %.2f us at the end (asleep)\n", took.early, took.slowest, took.late);
        CHECK(took.slowest < 3.0 * took.early + 5.0 && took.late < 0.5 * took.early + 1.0);
    }
    // Woken by a new sound, it plays as one fresh from the box does (the bend starts again too; what is left in
    // it is under 240 dB down); a setting turned while it slept is simply there. Asleep, with nothing coming in,
    // what comes out is nothing; at MIX 0 the sound is not touched at all.
    {
        std::unique_ptr<Effect> slept = fresh(plate, 0.f, 0.f, 0.5f, 0.7f), box = fresh(plate, 0.f, 0.f, 0.5f, 0.7f), turned = fresh(plate, 1.f, 1.f, 0.f, 0.f);
        const Stereo first = clickBoth(*slept, 4.0), a = clickBoth(*slept, 4.0, 0.5f, -0.25f), b = clickBoth(*box, 4.0, 0.5f, -0.25f);
        float apart = 0.f;
        for (std::size_t i = 0; i < a.frames(); ++i) apart = std::fmax(apart, std::fmax(std::fabs(a.l[i] - b.l[i]), std::fabs(a.r[i] - b.r[i])));
        CHECK(first.l.back() == 0.f && a.l.back() == 0.f && apart < 1e-9f && rmsOf(a.l, 429, 4800) > 1e-4);
        clickBoth(*turned, 0.1, 0.f, 0.f);
        turned->setParam(0, 0.f);
        turned->setParam(1, 0.f);
        turned->setParam(2, 0.5f);
        turned->setParam(3, 0.7f);
        const Stereo c = clickBoth(*turned, 4.0, 0.5f, -0.25f);
        CHECK(c.l == b.l && c.r == b.r);
        Stereo faint(256);
        faint.l.assign(256, 1e-20f);
        through(*slept, faint);
        CHECK(faint.l[0] == 0.f && faint.l[255] == 0.f);
        slept->setParam(3, 0.f);
        faint.l.assign(256, 1e-20f);
        through(*slept, faint);
        CHECK(faint.l[0] == 1e-20f && faint.l[255] == 1e-20f);
    }

    // IT SLEEPS ONLY WHEN IT IS EMPTY. It falls asleep once nothing has come in, and what it gives out (all
    // fourteen taps: they read every piece of both loops, and each trip round is under 0.4 s) has stayed under
    // kQuiet, 240 dB down, for a second. What is still in it then is so little that, woken by a click of 1e-6,
    // it differs from a fresh plate by 7.0e-13 at most (DECAY 20 s; 2e-16 at 0.3 s), at five DECAYs, TONE 0 and
    // full. Asleep at ten times kQuiet, that read 7.5e-12; after a tenth of a second, 1.3e-12. (It used to watch
    // what went into the loops: a test could not tell that from watching half of it, and the taps are what is
    // heard. Watching one side's taps and not the other's is the same within 3e-13: each side reads both loops.)
    {
        double worst = 0.0;
        for (float decay : {0.f, 0.2f, 0.45f, 0.8f, 1.f})
            for (float tone : {0.f, 1.f}) {
                const double seconds = 0.3 * std::pow(20.0 / 0.3, decay) * 5.0 + 3.0;
                std::unique_ptr<Effect> slept = fresh(plate, 0.f, decay, tone, 1.f), box = fresh(plate, 0.f, decay, tone, 1.f);
                const Stereo first = clickBoth(*slept, seconds);
                const Stereo a = clickBoth(*slept, 3.0, 1e-6f, -0.5e-6f), b = clickBoth(*box, 3.0, 1e-6f, -0.5e-6f);
                double apart = 0.0;
                for (std::size_t i = 0; i < a.frames(); ++i) apart = std::fmax(apart, std::fmax(std::fabs(static_cast<double>(a.l[i]) - b.l[i]), std::fabs(static_cast<double>(a.r[i]) - b.r[i])));
                CHECK(first.l.back() == 0.f && first.r.back() == 0.f && rmsOf(b.l, 429, 4800) > 1e-10);
                worst = std::fmax(worst, apart);
            }
        SAY("plate    asleep, then woken by a click of 1e-6: it differs from a fresh plate by %.1e at most\n", worst);
        CHECK(worst < 1e-12);
    }

    // HOWEVER IT IS CUT INTO BLOCKS, THE SAME TO THE LAST BIT: 150 s, four ways (blocks of 64, of 48, of 1 to
    // 61 in turn, of 256), through the tail, the sleep, and a waking part way through a block by a sound far
    // too faint to hear (and again into sleep, but for the longest DECAY: asleep at 88 s, woken at 120 s, and
    // still ringing at 150). Four settings.
    {
        struct Cut { float pre, decay, tone; };
        for (const Cut& c : {Cut{0.1f, 0.45f, 0.6f}, Cut{0.73f, 0.2f, 1.f}, Cut{0.f, 0.8f, 0.f}, Cut{0.37f, 1.f, 0.6f}}) {
            const std::size_t second = 48000;
            std::vector<float> in(150 * second, 0.f);
            Noise noise(31u);
            for (std::size_t i = 0; i < 4800; ++i) in[1000 + i] = 0.5f * noise.next();
            in[120 * second + 1237] = 5e-5f;
            std::vector<float> ways[4];
            const std::size_t sizes[4] = {64, 48, 0, 256}; // 0: odd sizes, 1 to 61 in turn
            for (int way = 0; way < 4; ++way) {
                std::unique_ptr<Effect> t = fresh(plate, c.pre, c.decay, c.tone, 1.f);
                Stereo io(in.size());
                io.l = io.r = in;
                for (std::size_t at = 0, n = sizes[way] ? sizes[way] : 1; at < io.frames(); at += n, n = sizes[way] ? sizes[way] : n % 61 + 1) {
                    if (at + n > io.frames()) n = io.frames() - at;
                    t->process(io.l.data() + at, io.r.data() + at, static_cast<int>(n));
                }
                ways[way] = io.l;
                ways[way].insert(ways[way].end(), io.r.begin(), io.r.end());
            }
            std::size_t firstApart = ways[0].size();
            for (int way = 1; way < 4; ++way)
                for (std::size_t i = 0; i < ways[0].size(); ++i)
                    if (ways[way][i] != ways[0][i]) firstApart = std::min(firstApart, i);
            // (And it did all of it: rang, slept, was woken by the faint sound, and slept again.)
            const std::vector<float>& l = ways[0];
            std::size_t lastBefore = 0, lastAfter = 0;
            for (std::size_t i = 0; i < 120 * second; ++i) lastBefore = l[i] != 0.f ? i : lastBefore;
            for (std::size_t i = 120 * second; i < 150 * second; ++i) lastAfter = l[i] != 0.f ? i : lastAfter;
            SAY("plate    pre %3.0f%% decay %5.2f s tone %3.0f%%: cut into blocks four ways, first apart at %s; asleep from %.2f s, woken and asleep again from %.2f s\n", c.pre * 100.0, 0.3 * std::pow(20.0 / 0.3, c.decay), c.tone * 100.0,
                firstApart == ways[0].size() ? "nowhere" : "SOMEWHERE", static_cast<double>(lastBefore) / 48000.0, static_cast<double>(lastAfter) / 48000.0);
            CHECK(firstApart == ways[0].size());
            CHECK(lastBefore > 2 * second && lastBefore < 118 * second && lastAfter > 120 * second && (lastAfter < 149 * second) == (c.decay < 1.f));
            CHECK(rmsOf(l, 120 * second + 1237 + 909, 120 * second + 48000) > 1e-9);
        }
    }
    // On a bus it comes to rest; testATailAlwaysEnds has every setting at 40 BPM (DECAY 20 s is its worst).
    // Here DECAY 20 s by itself: 51.2 s (the tail falls 120 dB in about 40 s, and the bus waits 10).
    {
        const float longest[4] = {0.f, 1.f, 1.f, 1.f};
        const double seconds = secondsToRest(plate, longest, kMinTempo, 200.0);
        SAY("plate    on a bus, DECAY 20 s, TONE full: at rest %.1f s after the last sound\n", seconds);
        CHECK(seconds > 45.0 && seconds < 55.0);
    }
}

// ---- COMB, VOWEL, EQ: FILTER's newer types ------------------------------------------------------

// THE RULES EVERY NEW EFFECT KEEPS, for a type with no bus: one set of settings `set` (and `other`, turned to
// while it sounds). `sleepBy` is how long after a click it is asleep at the most, with `set`. Says what it
// measured; each type's own test holds the numbers. `room`: a type on the 16-line engine (fx/fdn.hpp: BLOOM,
// SHIMMER), whose lines are not emptied when it falls asleep (what is left is under kQuiet, 240 dB down): woken, it
// plays as one fresh from the box within 1e-9, not to the bit; and asleep, sound too faint to be sound is none
// unless MIX is 0 (as it is awake).
struct RulesSeen {
    double lastAfterClick = 0.0;  // seconds: the last sample that is not zero after a click
    double stepDown[4] = {}, stepUp[4] = {}, cornerDown[4] = {}, cornerUp[4] = {}; // a setting turned at once (see below)
};
static RulesSeen holdsTheRules(EffectKind kind, const float* set, const float* other, double sleepBy, bool room = false) {
    RulesSeen seen;
    const EffectInfo& info = effectInfo(kind);
    const auto make = [&](const float* p) { return fresh(kind, p[0], p[1], p[2], p[3]); };
    const int mix = mixOf(kind);
    // 1. HOWEVER IT IS CUT INTO BLOCKS, THE SAME TO THE LAST BIT, settings moving too: 30 s, four ways (blocks
    // of 64, of 48, of 1 to 61 in turn, of 256). A burst of noise, then another at 2.9 s with every setting
    // turned to `other` at 3.0 s (a sample no way's blocks have to end on), asleep, woken at 20 s by a
    // sound far too faint to hear, asleep again.
    {
        const std::size_t second = 48000, turn = 3 * second + 17;
        std::vector<float> in(30 * second, 0.f);
        Noise noise(41u);
        for (std::size_t i = 0; i < 4800; ++i) in[1000 + i] = 0.5f * noise.next();
        for (std::size_t i = 0; i < 14400; ++i) in[2 * second + 43200 + i] = 0.5f * noise.next();
        in[20 * second + 1237] = 5e-5f;
        std::vector<float> ways[4];
        const std::size_t sizes[4] = {64, 48, 0, 256};
        for (int way = 0; way < 4; ++way) {
            std::unique_ptr<Effect> e = make(set);
            Stereo io(in.size());
            io.l = io.r = in;
            for (std::size_t i = 0; i < in.size(); ++i) io.r[i] = -0.5f * in[i];
            bool turned = false;
            for (std::size_t at = 0, n = sizes[way] ? sizes[way] : 1; at < io.frames(); at += n, n = sizes[way] ? sizes[way] : n % 61 + 1) {
                if (at + n > io.frames()) n = io.frames() - at;
                if (!turned && at + n > turn) n = turn - at; // up to the turn, then on
                e->process(io.l.data() + at, io.r.data() + at, static_cast<int>(n));
                if (!turned && at + n == turn) {
                    for (int p = 0; p < info.params; ++p) e->setParam(p, other[p]);
                    turned = true;
                }
            }
            ways[way] = io.l;
            ways[way].insert(ways[way].end(), io.r.begin(), io.r.end());
        }
        bool same = true;
        for (int way = 1; way < 4; ++way) same = same && ways[way] == ways[0];
        CHECK(same);
        const std::vector<float>& l = ways[0];
        std::size_t lastBefore = 0, lastAfter = 0;
        for (std::size_t i = 0; i < 20 * second; ++i) lastBefore = l[i] != 0.f ? i : lastBefore;
        for (std::size_t i = 20 * second; i < 30 * second; ++i) lastAfter = l[i] != 0.f ? i : lastAfter;
        CHECK(lastBefore > 3 * second && lastBefore < 19 * second && lastAfter > 20 * second && lastAfter < 29 * second); // it slept, woke and slept again
        CHECK(rmsOf(l, 3 * second + 4800, 3 * second + 9600) > 1e-3); // (and it was sounding while the settings moved)
    }
    // 2. SILENCE IN, SILENCE OUT IN THE END, AND NOTHING TOO SMALL TO HOLD ON THE WAY (flush-to-zero off): a click
    // and nothing after it; a click in sound itself too small to hold (another effect's dying tail); and a
    // steady offset, under which a filter's band state falls away for good.
    {
        std::unique_ptr<Effect> e = make(set);
        const TooSmall marks;
        Stereo io(static_cast<std::size_t>((sleepBy + 2.0) * 48000.0));
        io.l[0] = io.r[0] = 1.f;
        through(*e, io);
        CHECK(!marks.seen());
        std::size_t last = 0;
        for (std::size_t i = 1; i < io.frames(); ++i) last = io.l[i] != 0.f || io.r[i] != 0.f ? i : last;
        seen.lastAfterClick = static_cast<double>(last) / 48000.0;
        CHECK(seen.lastAfterClick < sleepBy && io.l.back() == 0.f && io.r.back() == 0.f);
    }
    {
        std::unique_ptr<Effect> e = make(set);
        Stereo io(3 * 48000);
        io.l.assign(io.frames(), 1e-39f);
        io.r.assign(io.frames(), -1e-39f);
        io.l[0] = io.r[0] = 0.5f;
        const TooSmall marks;
        through(*e, io);
        CHECK(!marks.seen() && peakOf(io.l) >= 0.f);
    }
    {
        std::unique_ptr<Effect> e = make(set);
        Stereo io(4 * 48000);
        io.l.assign(io.frames(), 0.5f);
        io.r.assign(io.frames(), -0.25f);
        const TooSmall marks;
        through(*e, io);
        CHECK(!marks.seen());
    }
    CHECK(sameFlushed(kind, set[0], set[1], set[2], set[3], sleepBy)); // the same with the processor's flush-to-zero on or off, to the bit
    // 3. Woken, it plays as one fresh from the box does, to the bit; a setting turned while it slept is simply
    // there. Asleep, what comes out is what came in.
    {
        std::unique_ptr<Effect> slept = make(set), box = make(set), turned = make(other);
        clickBoth(*slept, sleepBy + 0.5);
        const Stereo a = clickBoth(*slept, 1.0, 0.5f, -0.25f), b = clickBoth(*box, 1.0, 0.5f, -0.25f);
        const auto apart = [](const Stereo& x, const Stereo& y) {
            float most = 0.f;
            for (std::size_t i = 0; i < x.frames(); ++i) most = std::fmax(most, std::fmax(std::fabs(x.l[i] - y.l[i]), std::fabs(x.r[i] - y.r[i])));
            return most;
        };
        CHECK((room ? apart(a, b) < 1e-9f : (a.l == b.l && a.r == b.r)) && rmsOf(b.l) > 1e-4);
        clickBoth(*turned, 0.05, 0.f, 0.f);
        clickBoth(*turned, sleepBy + 0.5);
        for (int p = 0; p < info.params; ++p) turned->setParam(p, set[p]);
        const Stereo c = clickBoth(*turned, 1.0, 0.5f, -0.25f);
        // (MASTER keeps its make-up through a rest, on purpose: what it learned at `other` is still there. testMaster.)
        if (kind != EffectKind::Master) CHECK(room ? apart(c, b) < 1e-9f : (c.l == b.l && c.r == b.r));
        clickBoth(*slept, sleepBy + 0.5);
        Stereo faint(256);
        faint.l.assign(256, 1e-20f);
        faint.r.assign(256, -0.f);
        const Stereo before = faint;
        through(*slept, faint);
        if (room) CHECK(peakOf(faint.l) == 0.f && peakOf(faint.r) == 0.f);
        else CHECK(std::memcmp(faint.l.data(), before.l.data(), 256 * sizeof(float)) == 0 && std::memcmp(faint.r.data(), before.r.data(), 256 * sizeof(float)) == 0);
    }
    // 4. By the clock (the app's way, flush-to-zero OFF): a block of 64 is no slower late in a tail than early,
    // and asleep it is next to nothing.
    {
        std::unique_ptr<Effect> e = make(set);
        const TailTimes took = tailTimes(*e, static_cast<int>(sleepBy) + 2);
        SAY("flush    %-6s (flush-to-zero OFF): a block takes %.2f us early, %.2f us at its slowest, %.2f us at the end (asleep)\n", info.name, took.early, took.slowest, took.late);
        CHECK(took.slowest < 3.0 * took.early + 5.0 && took.late < 0.5 * took.early + 1.0);
    }
    // 5. MIX 0 (EQ: every band at 0 dB; WEAR: every setting at 0; TREMOLO: DEPTH 0) IS THE SOUND UNTOUCHED, TO THE BIT, awake or
    // asleep: noise, sound far too faint to be sound, a -0. (LIMITER has no such setting: it is always 3 ms late.
    // testLimiter holds it to the sound as it came in, 3 ms later.)
    if (kind != EffectKind::Limiter && kind != EffectKind::Master) { // (MASTER: testMaster, both sides OFF)
        float still[kEffectParams];
        for (int p = 0; p < kEffectParams; ++p) still[p] = set[p];
        if (mix >= 0) still[mix] = 0.f;
        else if (kind == EffectKind::Wear)
            for (float& p : still) p = 0.f;
        else if (kind == EffectKind::Tremolo)
            still[1] = 0.f; // DEPTH 0
        else
            for (int p : {0, 1, 3}) still[p] = 0.5f; // EQ's three bands at 0 dB
        std::unique_ptr<Effect> e = make(still);
        Stereo io(96000);
        Noise noise(13u);
        for (std::size_t i = 0; i < 48000; ++i) io.l[i] = 0.25f * noise.next(), io.r[i] = 0.25f * noise.next();
        for (std::size_t i = 24000; i < 25000; ++i) io.l[i] *= 4e-16f, io.r[i] *= -4e-16f;
        io.l[25000] = -0.f, io.r[25001] = 1e-39f, io.l[90000] = -0.f, io.r[90001] = 1e-39f, io.l[90002] = 3e-17f;
        const Stereo in = io;
        through(*e, io);
        CHECK(std::memcmp(io.l.data(), in.l.data(), 96000 * sizeof(float)) == 0 && std::memcmp(io.r.data(), in.r.data(), 96000 * sizeof(float)) == 0);
    }
    // 6. A SETTING TURNED AT ONCE GLIDES: each turned end to end under a held 100 Hz sine (at MIX 50%). The largest
    // step and the sharpest corner while it gets there, each against the same held still (the rougher of before
    // and after). Each type's test holds the numbers.
    for (int p = 0; p < info.params; ++p)
        for (int up = 0; up < 2; ++up) {
            float at[kEffectParams];
            for (int q = 0; q < kEffectParams; ++q) at[q] = set[q];
            if (mix >= 0 && p != mix) at[mix] = 0.5f;
            at[p] = up ? 0.f : 1.f;
            std::unique_ptr<Effect> e = make(at);
            Stereo io(4 * 48000);
            io.l = io.r = sineOf(100.0, 0.5, io.frames());
            for (std::size_t i = 0; i < 4800; ++i) io.l[i] = io.r[i] = io.l[i] * static_cast<float>(i) / 4800.f;
            through(*e, io, 0, 96000);
            e->setParam(p, up ? 1.f : 0.f);
            through(*e, io, 96000, io.frames());
            const auto corner = [&](std::size_t from, std::size_t to) {
                double most = 0.0;
                for (std::size_t i = from + 2; i < to; ++i) most = std::fmax(most, std::fabs(static_cast<double>(io.l[i]) - 2.0 * io.l[i - 1] + io.l[i - 2]));
                return most;
            };
            const double steady = std::fmax(largestJump(io.l, 48000, 96000), largestJump(io.l, 3 * 48000, 4 * 48000));
            const double steadyCorner = std::fmax(corner(48000, 96000), corner(3 * 48000, 4 * 48000));
            const double step = largestJump(io.l, 96000 - 1, 3 * 48000) / steady, sharp = corner(96000 - 2, 3 * 48000) / steadyCorner;
            SAY("glide    %-6s %-9s turned %-4s at once: the largest step is %.2f of the steady one, the sharpest corner %.2f (%.1e)\n", info.name, info.paramNames[p], up ? "up" : "down", step, sharp, sharp * steadyCorner);
            (up ? seen.stepUp : seen.stepDown)[p] = step;
            (up ? seen.cornerUp : seen.cornerDown)[p] = sharp;
        }
    return seen;
}

// ---- COMB ----

static float combNote(int note) { return (static_cast<float>(note) + 0.5f) / 25.f; } // the PITCH setting for a note, 0 (C2) to 24 (C4)
static float combFeedback(double f) { return static_cast<float>((f + 1.0) / 2.0); } // the FEEDBACK setting that reads f (-1 to 1)

// Where a comb rings: the strongest of `count` frequencies a cent apart about `hz`, in a click's ringing.
static double ringsAt(const std::vector<float>& ir, double hz, int cents = 60) {
    double best = 0.0, bestHz = hz;
    for (int c = -cents; c <= cents; ++c) {
        const double f = hz * std::pow(2.0, c / 1200.0), part = partAt(ir.data() + 1, ir.size() - 1, f);
        if (part > best) best = part, bestHz = f;
    }
    return bestHz;
}
static double cents(double hz, double want) { return 1200.0 * std::log2(hz / want); }

// THE TICK COUNTS WHILE ASLEEP (svf.hpp: ticks are counted from the effect's start). An effect that starts
// asleep and is fed zeros 3 samples, or 3 and five ticks, then noise, then a setting turned, gives the same
// to the bit; fed none first, the turn's glide lands on other samples (it is not the same).
static void tickCountsAsleep(EffectKind kind, int turn, float to) {
    const auto run = [&](int zeros) {
        std::unique_ptr<Effect> e = fresh(kind);
        std::vector<float> l(static_cast<std::size_t>(zeros) + 4800, 0.f), r;
        Noise noise(5u);
        for (std::size_t i = static_cast<std::size_t>(zeros); i < l.size(); ++i) l[i] = 0.25f * noise.next();
        r = l;
        if (zeros > 0) e->process(l.data(), r.data(), zeros);
        e->process(l.data() + zeros, r.data() + zeros, 2400);
        e->setParam(turn, to);
        e->process(l.data() + zeros + 2400, r.data() + zeros + 2400, 2400);
        return std::vector<float>(l.begin() + zeros, l.end());
    };
    const std::vector<float> three = run(3), later = run(3 + 5 * 16), none = run(0);
    CHECK(three == later && three != none);
}

// The same with settings `at`, and long enough for an echo: 24000 samples of noise, the turn half way.
static void tickCountsAsleepAt(EffectKind kind, const float* at, int turn, float to) {
    const auto run = [&](int zeros) {
        std::unique_ptr<Effect> e = fresh(kind, at[0], at[1], at[2], at[3]);
        std::vector<float> l(static_cast<std::size_t>(zeros) + 48000, 0.f), r;
        Noise noise(5u);
        for (std::size_t i = static_cast<std::size_t>(zeros); i < l.size(); ++i) l[i] = 0.25f * noise.next();
        r = l;
        if (zeros > 0) e->process(l.data(), r.data(), zeros);
        e->process(l.data() + zeros, r.data() + zeros, 24000);
        e->setParam(turn, to);
        e->process(l.data() + zeros + 24000, r.data() + zeros + 24000, 24000);
        return std::vector<float>(l.begin() + zeros, l.end());
    };
    const std::vector<float> three = run(3), later = run(3 + 5 * 16), none = run(0);
    CHECK(three == later && three != none);
}

static void testComb() {
    const EffectKind comb = EffectKind::Comb;
    const EffectInfo& info = effectInfo(comb);
    // Its row: what a song stores, and a TYPE of FILTER.
    CHECK(static_cast<int>(comb) == 15 && std::string(info.word) == "comb" && effectFromWord("comb") == comb && std::string(info.name) == "COMB");
    CHECK(info.family == EffectFamily::Filter && effectBus(comb) == -1 && std::string(effectFamily(comb)) == "FILTER" && std::string(effectTypeName(comb)) == "COMB" && info.params == 4);
    CHECK(std::string(info.paramNames[0]) == "PITCH" && std::string(info.paramNames[1]) == "FEEDBACK" && std::string(info.paramNames[2]) == "TONE" && std::string(info.paramNames[3]) == "MIX");
    CHECK(effectChoices(comb, 0) == 25 && effectChoices(comb, 1) == 0 && effectChoices(comb, 2) == 0 && effectChoices(comb, 3) == 0);
    CHECK(info.defaults[0] == combNote(12) && info.defaults[1] == 0.85f && info.defaults[2] == 0.7f && info.defaults[3] == 0.5f);
    // How it reads: a note, a signed percentage (0 is 0%), amounts.
    CHECK(reads(comb, 0, combNote(0)) == "C2" && reads(comb, 0, combNote(1)) == "C#2" && reads(comb, 0, combNote(9)) == "A2" && reads(comb, 0, combNote(12)) == "C3");
    CHECK(reads(comb, 0, combNote(24)) == "C4" && reads(comb, 0, 0.f) == "C2" && reads(comb, 0, 1.f) == "C4" && reads(comb, 0, combNote(23)) == "B3");
    // Below 0 FEEDBACK it rings an octave down, and PITCH reads the note that sounds; at 0 and above, as set.
    {
        const float under[4] = {combNote(0), combFeedback(-0.01), 0.7f, 0.5f}, at0[4] = {combNote(0), 0.5f, 0.7f, 0.5f}, over[4] = {combNote(0), 1.f, 0.7f, 0.5f};
        CHECK(reads(comb, 0, combNote(0), under) == "C1" && reads(comb, 0, combNote(12), under) == "C2" && reads(comb, 0, combNote(24), under) == "C3" && reads(comb, 0, combNote(9), under) == "A1");
        CHECK(reads(comb, 0, combNote(0), at0) == "C2" && reads(comb, 0, combNote(24), over) == "C4" && reads(comb, 0, combNote(24)) == "C4");
    }
    CHECK(reads(comb, 1, 0.f) == "-100%" && reads(comb, 1, 0.5f) == "0%" && reads(comb, 1, 0.85f) == "+70%" && reads(comb, 1, 1.f) == "+100%" && reads(comb, 1, 0.45f) == "-10%");
    CHECK(reads(comb, 2, 0.7f) == "70%" && reads(comb, 3, 0.5f) == "50%");
    CHECK(std::fabs(fx::combHz(combNote(9)) - 110.0) < 1e-6 && std::fabs(fx::combHz(combNote(12)) - 130.8128) < 1e-3 && std::fabs(fx::combHz(1.f) - 261.6256) < 1e-3);

    // IN TUNE: a click, MIX full, FEEDBACK +90%: where it rings, in cents from the note. Above 0 at the note;
    // below 0 an octave under it (odd harmonics only). At every TONE: the high cut's lateness is taken out.
    //   note     TONE 0%    50%    100%     and FEEDBACK -90%, at the note's half: the same, but C4 -2 at TONE 0
    //   C2         0         0       0
    //   G2         0         0       0
    //   C3        -1         0       0
    //   G3        -2         0       0
    //   C4        -3         0       0     (TONE 0 is a 500 Hz cut: it leans on the lowest harmonics, whose
    //                                       lateness is not quite the note's)
    // Left out, the high cut's lateness put C4 at TONE 0 a semitone flat.
    {
        double worst = 0.0;
        for (int note : {0, 7, 12, 19, 24})
            for (float tone : {0.f, 0.5f, 1.f})
                for (int below = 0; below < 2; ++below) {
                    const double hz = fx::combHz(combNote(note)), want = below ? hz / 2.0 : hz;
                    std::unique_ptr<Effect> e = fresh(comb, combNote(note), combFeedback(below ? -0.9 : 0.9), tone, 1.f);
                    const std::vector<float> ir = impulseOf(*e, 1.0);
                    const double off = cents(ringsAt(ir, want), want);
                    // ...and PITCH, read beside this FEEDBACK, names the note it rings at.
                    const float all[4] = {combNote(note), combFeedback(below ? -0.9 : 0.9), tone, 1.f};
                    const int key = static_cast<int>(std::lround(69.0 + 12.0 * std::log2(want / 440.0)));
                    static const char* const names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
                    CHECK(reads(comb, 0, combNote(note), all) == std::string(names[key % 12]) + std::to_string(key / 12 - 1));
                    SAY("comb     %-3s TONE %3.0f%% FEEDBACK %s90%%: rings %+.0f cents from %.1f Hz\n", reads(comb, 0, combNote(note)).c_str(), tone * 100.0, below ? "-" : "+", off, want);
                    worst = std::fmax(worst, std::fabs(off));
                    // ...and its harmonics: above 0 the second is there, below 0 the half's second (the note) is not.
                    const double second = partAt(ir.data() + 1, ir.size() - 1, 2.0 * want), first = partAt(ir.data() + 1, ir.size() - 1, want);
                    if (below) CHECK(second < 0.1 * first);
                    else CHECK(second > 0.2 * first);
                }
        CHECK(worst <= 3.5);
    }
    // HOW LONG IT RINGS: a click, MIX full, TONE full, the time to fall 60 dB (rt60), by note and FEEDBACK.
    //   FEEDBACK   C2      C3      C4
    //   +50%      0.12    0.06    0.03 s
    //   +100%     1.84    0.92    0.45  (0.95 a trip round)
    //   -100%     1.84            0.45
    {
        struct Row { int note; double feedback, rt; };
        const Row rows[] = {{0, 0.5, 0.122}, {12, 0.5, 0.061}, {24, 0.5, 0.031}, {0, 1.0, 1.835}, {12, 1.0, 0.917}, {24, 1.0, 0.451}, {0, -1.0, 1.835}, {24, -1.0, 0.451}};
        for (const Row& row : rows) {
            std::unique_ptr<Effect> e = fresh(comb, combNote(row.note), combFeedback(row.feedback), 1.f, 1.f);
            const double rt = rt60(impulseOf(*e, 5.0));
            SAY("comb     %-3s FEEDBACK %+4.0f%%, TONE full: rt60 %.3f s\n", reads(comb, 0, combNote(row.note)).c_str(), row.feedback * 100.0, rt);
            CHECK(std::fabs(rt - row.rt) < 0.05 * row.rt);
        }
        // Lower TONE, the high harmonics die first: C2 at +100%, its 16th harmonic (1046 Hz) by itself.
        const double dark = rt60(bandOf(impulseOf(*fresh(comb, combNote(0), 1.f, 0.f, 1.f), 5.0), 16.0 * fx::combHz(combNote(0))));
        const double bright = rt60(bandOf(impulseOf(*fresh(comb, combNote(0), 1.f, 1.f, 1.f), 5.0), 16.0 * fx::combHz(combNote(0))));
        SAY("comb     C2 +100%%: its 16th harmonic rings %.3f s at TONE 0, %.3f s at TONE full\n", dark, bright);
        CHECK(dark < 0.25 * bright);
    }
    // AS LOUD AT ANY FEEDBACK, on a full sound: noise, MIX full, TONE full, out against in in dB. A sine on
    // the note's second harmonic: up by sqrt((1 + f) / (1 - f)), 16 dB at the most.
    //   FEEDBACK          -100%    -50%    0%    +50%   +100%
    //   noise             -3.8     -0.3    0.0   -0.3   -4.0 dB   (the high cut in the loop takes some)
    //   a sine on C4     -15.9     -4.5    0.0   +4.5  +15.4 dB   (by the sum: 15.9, 4.5)
    {
        for (double f : {-1.0, -0.5, 0.0, 0.5, 1.0}) {
            std::unique_ptr<Effect> e = fresh(comb, combNote(12), combFeedback(f), 1.f, 1.f);
            Stereo io(3 * 48000);
            Noise noise(3u);
            for (std::size_t i = 0; i < io.frames(); ++i) io.l[i] = io.r[i] = 0.25f * noise.next();
            const std::vector<float> in = io.l;
            through(*e, io);
            const double noiseDb = dB(rmsOf(io.l, 48000) / rmsOf(in, 48000));
            const double hz = 2.0 * fx::combHz(combNote(12)), sineDb = levelAt(*fresh(comb, combNote(12), combFeedback(f), 1.f, 1.f), std::round(hz), 0.05);
            const double g = 0.95 * f, want = 10.0 * std::log10((1.0 + std::fabs(g)) / (1.0 - std::fabs(g))) * (f >= 0.0 ? 1.0 : -1.0);
            SAY("comb     FEEDBACK %+4.0f%%: noise %+.1f dB, a sine on C4 %+.1f dB (by the sum %+.1f)\n", f * 100.0, noiseDb, sineDb, want);
            CHECK(std::fabs(noiseDb) < (std::fabs(f) > 0.9 ? 4.5 : 0.5));
            // (130.81 * 2 is not a whole hertz: 262 Hz is 5 cents off the peak, a little short of it.)
            if (f > 0.0) CHECK(sineDb > want - 3.0 && sineDb < want + 0.5);
            if (f < 0.0) CHECK(sineDb < -3.0); // below 0 the note's own place is a notch
        }
    }
    // MIX 50% IS HALF THE COMB ON THE PLAIN SOUND, aligned (the comb's own sound is not late): a click comes out at
    // half itself plus half of what it puts on the line, to the sample.
    {
        const std::vector<float> full = impulseOf(*fresh(comb, combNote(5), 0.8f, 0.6f, 1.f), 0.5), half = impulseOf(*fresh(comb, combNote(5), 0.8f, 0.6f, 0.5f), 0.5);
        double worst = 0.0;
        for (std::size_t i = 0; i < full.size(); ++i) worst = std::fmax(worst, std::fabs(static_cast<double>(half[i]) - ((i == 0 ? 0.5 : 0.0) + 0.5 * full[i])));
        CHECK(worst < 1e-6 && full[0] > 0.f && full[0] < 1.f);
    }
    // PITCH SWEPT (testEveryEffect): no steeper than the loudest note held still.
    {
        double loudest = 0.0;
        for (int note = 0; note < 25; ++note) {
            std::unique_ptr<Effect> e = fresh(comb, combNote(note));
            Stereo io(96000);
            io.l = io.r = sineOf(100.0, 0.5, 96000);
            through(*e, io);
            loudest = std::fmax(loudest, largestJump(io.l, 48000, 96000) / sineStep(100.0, 0.5));
        }
        const double swept = sweepJump(comb, 0);
        SAY("comb     PITCH swept end to end: %.2f; the loudest note held still %.2f\n", swept, loudest);
        CHECK(swept < 1.05 * loudest);
    }
    // THE RULES.
    const float set[4] = {combNote(0), 1.f, 1.f, 1.f}, other[4] = {combNote(20), 0.1f, 0.3f, 0.6f};
    // A click: asleep 7.0 s on (C2, FEEDBACK +100%, TONE full: it rings 240 dB down first).
    // Turned at once, end to end, from C2 at +100% (testEveryEffect has it swept): the largest step and the
    // sharpest corner while it moves, against held still. PITCH moves the 100 Hz sine on and off the comb's
    // peaks (a note's 60 ms swoop, 1.9 at the most: louder, not a click); FEEDBACK from -100% to +100% rings
    // the comb's harmonics a moment as it passes 0. Before PITCH, FEEDBACK and TONE set off gently (Gentle in
    // svf.hpp) and the loop's numbers were slid to sample by sample, FEEDBACK up read a corner of 6.28 and PITCH up 3.34.
    //              down: step  corner    up: step  corner
    //   PITCH         1.55     1.48         1.88     2.72
    //   FEEDBACK      1.51     1.50         1.05     1.10
    //   TONE          1.00     1.00         1.00     1.01
    //   MIX           1.00     1.00         1.00     0.92
    tickCountsAsleep(comb, 0, 0.9f);
    const RulesSeen seen = holdsTheRules(comb, set, other, 8.0);
    SAY("comb     C2, FEEDBACK +100%%, TONE full: the last sample that is not zero %.2f s after a click\n", seen.lastAfterClick);
    CHECK(std::fabs(seen.lastAfterClick - 7.02) < 0.1);
    const double was[4][4] = {{1.55, 1.48, 1.88, 2.72}, {1.51, 1.50, 1.05, 1.10}, {1.00, 1.00, 1.00, 1.01}, {1.00, 1.00, 1.00, 0.92}};
    for (int p = 0; p < 4; ++p) {
        CHECK(seen.stepDown[p] < 1.1 * was[p][0] && seen.cornerDown[p] < 1.1 * was[p][1]);
        CHECK(seen.stepUp[p] < 1.1 * was[p][2] && seen.cornerUp[p] < 1.1 * was[p][3]);
    }
}

// ---- RESONATOR (2026-12-14): a body of 60 partials that rings at a note, a TYPE of FILTER ----

static void testResonator() {
    const EffectKind reso = EffectKind::Resonator;
    const EffectInfo& info = effectInfo(reso);
    // Its row: what a song stores, and a TYPE of FILTER beside COMB, with COMB's 25 notes (so TYPE keeps the note).
    CHECK(static_cast<int>(reso) == 38 && std::string(info.word) == "resonator" && effectFromWord("resonator") == reso && std::string(info.name) == "RESONATOR");
    CHECK(info.family == EffectFamily::Filter && effectBus(reso) == -1 && std::string(effectTypeName(reso)) == "RESONATOR" && info.params == 4);
    CHECK(std::string(info.paramNames[0]) == "PITCH" && std::string(info.paramNames[1]) == "STRETCH" && std::string(info.paramNames[2]) == "DECAY" && std::string(info.paramNames[3]) == "MIX");
    CHECK(effectChoices(reso, 0) == 25 && effectChoices(reso, 1) == 0 && effectChoices(reso, 2) == 0 && effectChoices(reso, 3) == 0);
    CHECK(info.defaults[0] == combNote(12) && info.defaults[1] == 0.5f && info.defaults[2] == 0.5f && info.defaults[3] == 0.5f);
    CHECK(effectPlace(reso) == effectPlace(EffectKind::Comb) + 1);
    // How it reads: COMB's notes; DECAY in milliseconds under a second, then seconds.
    for (int note = 0; note < 25; ++note) CHECK(reads(reso, 0, combNote(note)) == reads(EffectKind::Comb, 0, combNote(note)));
    CHECK(reads(reso, 2, 0.f) == "50 MS" && reads(reso, 2, 0.5f) == "1.2 S" && reads(reso, 2, 1.f) == "30 S" && reads(reso, 2, 0.25f) == "250 MS");
    CHECK(reads(reso, 1, 0.27f) == "27%" && reads(reso, 3, 0.5f) == "50%");
    // TYPE from COMB keeps the note, to the bit, and MIX.
    for (int note : {0, 9, 24}) CHECK(effectCarryValue(EffectKind::Comb, 0, reso, 0, combNote(note)) == combNote(note));
    CHECK(effectCarryFrom(EffectKind::Comb, reso, 0) == 0 && effectCarryFrom(EffectKind::Comb, reso, 3) == 3 && effectCarryFrom(EffectKind::Comb, reso, 1) == -1);

    // WHERE THE PARTIALS SIT (resonatorPartials, the engine's own sums), at C3: from 25% to 30% STRETCH the
    // harmonics themselves; under, squeezed below them; over, stretched above them, more the further up.
    {
        const auto places = [](float stretch, float* hz) {
            const float at[4] = {combNote(12), stretch, 0.5f, 1.f};
            return resonatorPartials(at, hz, 60);
        };
        float hz[60];
        const int harmonic = places(0.27f, hz);
        CHECK(harmonic == 60); // (C3's 60th harmonic is 7.8 kHz, all heard)
        for (int m = 0; m < 60; ++m) CHECK(std::fabs(hz[m] - static_cast<float>(m + 1) * hz[0]) < 1e-3f * hz[m]);
        CHECK(std::fabs(hz[0] - 130.8128f) < 0.01f);
        float squeezed[60], bar[60], metal[60];
        places(0.1f, squeezed), places(0.6f, bar);
        const int clang = places(1.f, metal);
        for (int m = 1; m < 10; ++m) CHECK(squeezed[m] < 0.99f * hz[m] && bar[m] > 1.01f * hz[m] && metal[m] > bar[m]);
        CHECK(squeezed[0] == hz[0] && bar[0] == hz[0] && clang < 60 && clang > 5); // (the top partials of metal are past hearing: not heard)
        SAY("resonator C3 partials 2, 3, 5: squeezed %.0f %.0f %.0f, harmonics %.0f %.0f %.0f, a bar %.0f %.0f %.0f, metal %.0f %.0f %.0f Hz (%d heard)\n",
            squeezed[1], squeezed[2], squeezed[4], hz[1], hz[2], hz[4], bar[1], bar[2], bar[4], metal[1], metal[2], metal[4], clang);
        float none[4];
        CHECK(resonatorPartials(hz, none, 0) == 0);
    }
    // IN TUNE: a click, MIX full, STRETCH at the harmonics: where the lowest partial rings, in cents from the note,
    // and the second at twice it.
    {
        double worst = 0.0;
        for (int note : {0, 7, 12, 19, 24}) {
            const double hz = fx::combHz(combNote(note));
            const std::vector<float> ir = impulseOf(*fresh(reso, combNote(note), 0.27f, 0.6f, 1.f), 1.0);
            const double off = cents(ringsAt(ir, hz), hz), second = cents(ringsAt(ir, 2.0 * hz), 2.0 * hz);
            SAY("resonator %-3s rings %+.1f cents from %.1f Hz, its second partial %+.1f cents from twice\n", reads(reso, 0, combNote(note)).c_str(), off, hz, second);
            worst = std::fmax(worst, std::fmax(std::fabs(off), std::fabs(second)));
        }
        CHECK(worst <= 2.5);
    }
    // HOW LONG IT RINGS: the lowest partial by itself, the time to fall 60 dB, against DECAY's reading.
    {
        for (float decay : {0.3f, 0.5f, 0.7f}) {
            const double want = 0.05 * std::pow(600.0, decay), hz = fx::combHz(combNote(12));
            const double got = rt60(bandOf(impulseOf(*fresh(reso, combNote(12), 0.27f, decay, 1.f), 4.0 * want + 1.0), hz));
            SAY("resonator C3 DECAY %s: its lowest partial falls 60 dB in %.3f s\n", reads(reso, 2, decay).c_str(), got);
            CHECK(std::fabs(got - want) < 0.1 * want);
        }
        // The higher partials die sooner (as in a struck thing): the tenth by itself, against the first.
        const std::vector<float> ir = impulseOf(*fresh(reso, combNote(12), 0.27f, 0.5f, 1.f), 6.0);
        const double hz = fx::combHz(combNote(12)), first = rt60(bandOf(ir, hz)), tenth = rt60(bandOf(ir, 10.0 * hz));
        SAY("resonator C3 DECAY 1.2 S: the first partial %.3f s, the tenth %.3f s\n", first, tenth);
        CHECK(tenth < 0.5 * first);
    }
    // AS LOUD AS IT CAME: noise, MIX full, out against in in dB, at every corner. Today -3.5 to +4.6 dB (the loudest a
    // short DECAY, its wide partials overlapping; the quietest the partials stretched far apart).
    {
        double low = 1e9, high = -1e9;
        for (int note : {0, 12, 24})
            for (float stretch : {0.f, 0.27f, 0.5f, 0.8f, 1.f})
                for (float decay : {0.f, 0.25f, 0.5f}) {
                    std::unique_ptr<Effect> e = fresh(reso, combNote(note), stretch, decay, 1.f);
                    Stereo io(4 * 48000);
                    Noise noise(3u);
                    for (std::size_t i = 0; i < io.frames(); ++i) io.l[i] = io.r[i] = 0.25f * noise.next();
                    const std::vector<float> in = io.l;
                    through(*e, io);
                    const double db = dB(rmsOf(io.l, 2 * 48000) / rmsOf(in, 2 * 48000));
                    low = std::fmin(low, db), high = std::fmax(high, db);
                }
        SAY("resonator noise in, MIX full: out %+.1f to %+.1f dB\n", low, high);
        CHECK(low > -4.5 && high < 5.0);
    }
    // NEVER PAST FULL SCALE BY MUCH: a sine right on a partial, DECAY full (the loudest it rings), its limiter.
    {
        std::unique_ptr<Effect> e = fresh(reso, combNote(12), 0.27f, 1.f, 1.f);
        Stereo io(4 * 48000);
        io.l = io.r = sineOf(fx::combHz(combNote(12)) * 2.0, 0.5, io.frames());
        through(*e, io);
        const double peak = std::fmax(peakOf(io.l), peakOf(io.r));
        SAY("resonator a sine on C3's second partial, DECAY 30 S: peak %.2f\n", peak);
        CHECK(peak > 0.5 && peak < 1.1);
    }
    // NOTHING PAST THE TOP: at STRETCH full only the lowest ten partials are under 49% of the rate; the rest are
    // not heard (in the module they would ring at the top of hearing, about 20.5 kHz, where its quick tangent puts
    // them). C4, the half octave about 20.5 kHz against the whole.
    {
        const std::vector<float> ir = impulseOf(*fresh(reso, combNote(24), 1.f, 0.7f, 1.f), 2.0);
        const double top = rmsOf(bandOf(ir, 20500.0)), all = rmsOf(ir);
        SAY("resonator C4, STRETCH full: the top half octave %.1f dB under the whole\n", dB(top / all));
        CHECK(top < 0.05 * all); // (today -35 dB; heard, the top partials were -11.5 dB)
    }
    // A FAINT SOUND KEEPS IT AWAKE: noise 280 dB down (over kNothing, so it is sound), a block at a time; it never
    // says it is asleep while that comes in.
    {
        std::unique_ptr<Effect> e = fresh(reso);
        Noise noise(8u);
        bool awake = true;
        for (int block = 0; block < 400; ++block) {
            float l[64], r[64];
            for (int i = 0; i < 64; ++i) l[i] = r[i] = 1e-14f * (noise.next() > 0.f ? 1.f : -1.f);
            e->process(l, r, 64);
            awake = awake && !e->asleep();
        }
        CHECK(awake);
    }
    // WIDE: the partials of even place lean left, the others right; each side has them all. Its two sides are
    // not the same, and the lowest partial is in both (the left louder).
    {
        Stereo io(2 * 48000);
        io.l[0] = io.r[0] = 1.f;
        through(*fresh(reso, combNote(12), 0.27f, 0.6f, 1.f), io);
        const double hz = fx::combHz(combNote(12));
        const double l1 = partAt(io.l.data() + 1, io.frames() - 1, hz), r1 = partAt(io.r.data() + 1, io.frames() - 1, hz);
        const double l2 = partAt(io.l.data() + 1, io.frames() - 1, 2.0 * hz), r2 = partAt(io.r.data() + 1, io.frames() - 1, 2.0 * hz);
        SAY("resonator wide: alike %.2f; the first partial left %.1f dB to the right, the second %.1f dB\n", alike(io.l, io.r), dB(l1 / r1), dB(l2 / r2));
        CHECK(alike(io.l, io.r) < 0.97 && l1 > r1 && r2 > l2 && r1 > 0.4 * l1 && l2 > 0.4 * r2);
    }
    // MIX 50% IS HALF THE BODY ON THE PLAIN SOUND, aligned (nothing in it is late): to the sample.
    {
        const std::vector<float> full = impulseOf(*fresh(reso, combNote(5), 0.6f, 0.4f, 1.f), 0.5), half = impulseOf(*fresh(reso, combNote(5), 0.6f, 0.4f, 0.5f), 0.5);
        double worst = 0.0;
        for (std::size_t i = 0; i < full.size(); ++i) worst = std::fmax(worst, std::fabs(static_cast<double>(half[i]) - ((i == 0 ? 0.5 : 0.0) + 0.5 * full[i])));
        CHECK(worst < 1e-6 && rmsOf(full) > 1e-4);
    }
    // PITCH SWEPT (testEveryEffect): no steeper than the loudest note held still (a note whose partial sits on
    // the 100 Hz sine rings it louder).
    {
        double loudest = 0.0;
        for (int note = 0; note < 25; ++note) {
            std::unique_ptr<Effect> e = fresh(reso, combNote(note));
            Stereo io(96000);
            io.l = io.r = sineOf(100.0, 0.5, 96000);
            through(*e, io);
            loudest = std::fmax(loudest, largestJump(io.l, 48000, 96000) / sineStep(100.0, 0.5));
        }
        const double swept = sweepJump(reso, 0);
        SAY("resonator PITCH swept end to end: %.2f; the loudest note held still %.2f\n", swept, loudest);
        CHECK(swept < 1.3 * loudest); // (its partials pass over the sine on the way, and ring it as they pass)
    }
    // THE RULES. Asleep 4.1 s after a click (C2, the harmonics, DECAY 1.2 s: it rings 240 dB down first).
    // Turned at once, end to end, from C2 at the harmonics (testEveryEffect has it swept): the largest step and
    // the sharpest corner while it moves, against held still. STRETCH down to 0 squeezes a partial onto the 100 Hz
    // sine, which rings it past full scale: the corner (6.1) is the module's limiter taking hold as it gets there,
    // not the glide (each partial by itself is smooth; before the partials' level was counted by their average
    // spacing, two squeezed partials passing each other jumped it: 236).
    //              down: step  corner    up: step  corner
    //   PITCH         1.45     1.35         1.55     2.31
    //   STRETCH       1.02     6.12         0.73     1.36
    //   DECAY         1.00     1.00         1.00     1.00
    //   MIX           1.00     2.30         1.03     1.99
    const float set[4] = {combNote(0), 0.27f, 0.5f, 1.f}, other[4] = {combNote(20), 0.8f, 0.3f, 0.6f};
    tickCountsAsleep(reso, 1, 0.9f);
    const RulesSeen seen = holdsTheRules(reso, set, other, 8.0);
    SAY("resonator C2, DECAY 1.2 S: the last sample that is not zero %.2f s after a click\n", seen.lastAfterClick);
    CHECK(std::fabs(seen.lastAfterClick - 4.11) < 0.1);
    const double was[4][4] = {{1.45, 1.35, 1.55, 2.31}, {1.02, 6.12, 0.73, 1.36}, {1.00, 1.00, 1.00, 1.00}, {1.00, 2.30, 1.03, 1.99}};
    for (int p = 0; p < 4; ++p) {
        CHECK(seen.stepDown[p] < 1.1 * was[p][0] && seen.cornerDown[p] < 1.1 * was[p][1]);
        CHECK(seen.stepUp[p] < 1.1 * was[p][2] && seen.cornerUp[p] < 1.1 * was[p][3]);
    }
}

// ---- VOWEL ----

static float vowelAt(int vowel) { return static_cast<float>(vowel) / 4.f; } // A 0, E 1, I 2, O 3, U 4
static std::vector<float> sawOf(double hz, double amp, std::size_t frames) {
    std::vector<float> v(frames);
    for (std::size_t i = 0; i < frames; ++i) {
        const double t = std::fmod(hz * static_cast<double>(i) / 48000.0, 1.0);
        v[i] = static_cast<float>(amp * (2.0 * t - 1.0));
    }
    return v;
}
// Out against in, in dB, after the first half second.
static double loudnessThrough(Effect& effect, const std::vector<float>& in) {
    Stereo io(in.size());
    io.l = io.r = in;
    through(effect, io);
    return dB(rmsOf(io.l, 24000) / rmsOf(in, 24000));
}

// Through one effect, its settings as given, in blocks of 256, the same into both sides.
static std::vector<float> throughOne(EffectKind kind, const float* settings, const std::vector<float>& in) {
    std::unique_ptr<Effect> fx = makeEffect(kind, 48000.f, 120.f);
    for (int i = 0; i < 4; ++i) fx->setParam(i, settings[i]);
    std::vector<float> left = in, right = in;
    for (std::size_t at = 0; at < in.size(); at += 256) {
        const int n = static_cast<int>(std::min<std::size_t>(256, in.size() - at));
        fx->process(left.data() + at, right.data() + at, n);
    }
    return left;
}

// WAH (2026-11-24): an auto-wah, a TYPE of FILTER. A loud sound opens it: a 2 kHz tone comes through louder, as a
// share of what went in, at full level than quietly; SENSE up opens it further for the same sound; MIX 0 is the
// sound untouched to the sample.
static void testWah() {
    const EffectKind wah = EffectKind::Wah;
    const EffectInfo& info = effectInfo(wah);
    CHECK(static_cast<int>(wah) == 33 && std::string(info.word) == "wah" && effectFromWord("wah") == wah);
    CHECK(info.family == EffectFamily::Filter && effectBus(wah) == -1 && std::string(effectTypeName(wah)) == "WAH");
    CHECK(std::string(info.paramNames[2]) == "RESONANCE" && std::string(info.paramNames[3]) == "MIX"); // (as FILTER's: carried)
    CHECK(reads(wah, 1, 0.f) == "2/60 MS" && reads(wah, 1, 1.f) == "30/600 MS" && reads(wah, 2, 0.5f) == "50%");
    // RESONANCE reads as FILTER's and VOWEL's, so changing TYPE leaves the knob where it was, to the bit (read as a
    // Q it was carried by the number: a FILTER at 50% came over as Q 12, the top).
    for (float v : {0.f, 0.3f, 0.5f, 0.77f, 1.f})
        CHECK(effectCarryValue(EffectKind::Filter, 1, wah, 2, v) == v && effectCarryValue(wah, 2, EffectKind::Vowel, 2, v) == v && effectCarryValue(wah, 3, EffectKind::Comb, 3, v) == v);
    const float settings[4] = {0.5f, 0.3f, 0.5f, 1.f};
    const auto share = [&](float amp, float sense) {
        float s[4] = {sense, settings[1], settings[2], settings[3]};
        const std::vector<float> in = sineOf(2000.0, amp, 48000);
        const std::vector<float> out = throughOne(wah, s, in);
        return rmsOf(out, 24000) / rmsOf(in, 24000);
    };
    const double loud = share(0.5f, 0.5f), quiet = share(0.01f, 0.5f);
    SAY("wah      2 kHz through: loud %.3f, quiet %.3f (SENSE 50%%)\n", loud, quiet);
    CHECK(loud > 3.0 * quiet); // the loud one opens it
    CHECK(share(0.05f, 1.f) > 2.0 * share(0.05f, 0.2f)); // SENSE: further for the same sound
    // MIX 0: untouched, to the sample.
    const float none[4] = {0.5f, 0.3f, 0.5f, 0.f};
    const std::vector<float> in = sineOf(300.0, 0.4, 9600);
    CHECK(throughOne(wah, none, in) == in);
}

// BAND (owner, 2026-11-24: "set a band, move it freely and change the Q ... notch out a certain frequency"): one EQ
// band set anywhere, a TYPE of FILTER. Each shape does what it says at the frequency asked, as wide as Q says; at 0 dB
// a BELL or a shelf is the sound untouched to the bit; a NOTCH takes its frequency out; a change of SHAPE fades.
static void testBand() {
    const EffectKind band = EffectKind::Band;
    const EffectInfo& info = effectInfo(band);
    CHECK(static_cast<int>(band) == 35 && std::string(info.word) == "band" && effectFromWord("band") == band);
    CHECK(info.family == EffectFamily::Filter && effectBus(band) == -1 && std::string(effectTypeName(band)) == "BAND");
    CHECK(effectChoices(band, 3) == 4 && effectChoices(band, 0) == 0 && effectChoices(band, 1) == 0 && effectChoices(band, 2) == 0);
    CHECK(reads(band, 0, 0.f) == "20 HZ" && reads(band, 0, 1.f) == "20.0 KHZ" && reads(band, 0, info.defaults[0]) == "1.0 KHZ" && reads(band, 0, 0.3f) == "159 HZ");
    CHECK(reads(band, 1, 0.f) == "-12 DB" && reads(band, 1, 0.5f) == "0 DB" && reads(band, 1, 1.f) == "+12 DB" && reads(band, 1, 0.55f) == "+1.2 DB");
    const float notchAll[4] = {0.5f, 0.8f, 0.5f, 0.375f}, bellAll[4] = {0.5f, 0.8f, 0.5f, 0.125f};
    CHECK(reads(band, 2, 0.f) == "Q 0.3" && reads(band, 2, 1.f) == "Q 30" && reads(band, 2, info.defaults[2]) == "Q 1.5");
    const float shelfAll[4] = {0.5f, 0.8f, 1.f, 0.625f};
    CHECK(reads(band, 2, 1.f, shelfAll) == "Q 2.0" && reads(band, 2, 0.f, shelfAll) == "Q 0.3" && reads(band, 2, 1.f, bellAll) == "Q 30"); // a shelf's is held at 2
    CHECK(reads(band, 3, 0.125f) == "BELL" && reads(band, 3, 0.375f) == "NOTCH" && reads(band, 3, 0.625f) == "LOW SHELF" && reads(band, 3, 0.875f) == "HIGH SHELF");
    CHECK(reads(band, 3, info.defaults[3]) == "BELL" && reads(band, 1, info.defaults[1]) == "0 DB");
    CHECK(reads(band, 1, 0.8f, notchAll) == "-" && reads(band, 1, 0.8f, bellAll) == "+7.2 DB"); // a NOTCH has no gain
    // A D-pad push on FREQ is a thirtieth (gesture audit G19): 10^0.1, a third of an octave, so the points are 20 * 10^(k/10)
    // Hz. 50 Hz is one, and the start is one, reading 1.0 KHZ. Every other setting of every effect keeps the usual
    // twenty, so the D-pad lands where it always did.
    CHECK(effectPushes(band, 0) == 30 && info.pushes[0] == 30 && info.defaults[0] == 17.f / 30.f);
    CHECK(reads(band, 0, 4.f / 30.f) == "50 HZ" && reads(band, 0, 5.f / 30.f) == "63 HZ" && reads(band, 0, 7.f / 30.f) == "100 HZ" && reads(band, 0, 27.f / 30.f) == "10.0 KHZ");
    for (int k = 0; k < kEffectKinds; ++k)
        for (int i = -1; i <= kEffectParams; ++i)
            if (!(k == static_cast<int>(band) && i == 0) && !(k == static_cast<int>(EffectKind::Master) && i == 2)) CHECK(effectPushes(static_cast<EffectKind>(k), i) == kEffectPushes);
    CHECK(effectPushes(EffectKind::Master, 2) == 24); // (MASTER's LOUD: half a dB a push)
    CHECK(kEffectPushes == 20);
    const auto settings = [](double hz, double db, double q, int shape, float* s) {
        s[0] = static_cast<float>(std::log(hz / 20.0) / std::log(1000.0));
        s[1] = static_cast<float>((db / 12.0 + 1.0) / 2.0);
        s[2] = static_cast<float>(std::log(q / 0.3) / std::log(100.0));
        s[3] = (static_cast<float>(shape) + 0.5f) / 4.f;
    };
    // What a sine at `hz` comes out as, in dB, the second half second.
    const auto gainAt = [&](double setHz, double db, double q, int shape, double hz) {
        float s[4];
        settings(setHz, db, q, shape, s);
        const std::vector<float> in = sineOf(hz, 0.25, 48000);
        const std::vector<float> out = throughOne(band, s, in);
        return dB(rmsOf(out, 24000) / rmsOf(in, 24000));
    };
    // At 0 dB, untouched to the bit: as it comes, and a BELL or a shelf anywhere at 0 dB.
    std::vector<float> mixed = sineOf(300.0, 0.3, 9600);
    const std::vector<float> high = sineOf(7000.0, 0.2, 9600);
    for (std::size_t i = 0; i < mixed.size(); ++i) mixed[i] += high[i];
    CHECK(throughOne(band, info.defaults, mixed) == mixed);
    for (int shape : {0, 2, 3}) {
        float s[4];
        settings(250.0, 0.0, 8.0, shape, s);
        CHECK(throughOne(band, s, mixed) == mixed);
    }
    // BELL: +12 dB at its frequency, next to nothing three octaves off; a cut as deep.
    const double up = gainAt(1000.0, 12.0, 1.5, 0, 1000.0), down = gainAt(1000.0, -12.0, 1.5, 0, 1000.0);
    SAY("band     BELL at 1 kHz: +12 DB gives %+.2f dB, -12 DB gives %+.2f dB\n", up, down);
    CHECK(std::fabs(up - 12.0) < 0.3 && std::fabs(down + 12.0) < 0.3);
    CHECK(std::fabs(gainAt(1000.0, 12.0, 1.5, 0, 125.0)) < 0.6 && std::fabs(gainAt(1000.0, 12.0, 1.5, 0, 8000.0)) < 0.6);
    // Anywhere: at 50 Hz and at 15 kHz too.
    CHECK(std::fabs(gainAt(50.0, 12.0, 1.5, 0, 50.0) - 12.0) < 0.4 && std::fabs(gainAt(15000.0, 12.0, 1.5, 0, 15000.0) - 12.0) < 0.4);
    // Q: an octave above, a wide band (Q 0.5) still lifts it; a narrow one (Q 8) next to nothing.
    const double wide = gainAt(1000.0, 12.0, 0.5, 0, 2000.0), narrow = gainAt(1000.0, 12.0, 8.0, 0, 2000.0);
    SAY("band     an octave off a +12 DB BELL: Q 0.5 %+.2f dB, Q 8 %+.2f dB\n", wide, narrow);
    CHECK(wide > 7.0 && narrow < 1.0);
    // NOTCH: its frequency taken out, an octave either side as it was.
    const double hole = gainAt(1000.0, 0.0, 8.0, 1, 1000.0);
    SAY("band     NOTCH at 1 kHz, Q 8: %+.1f dB there, %+.2f / %+.2f dB an octave either side\n", hole, gainAt(1000.0, 0.0, 8.0, 1, 500.0), gainAt(1000.0, 0.0, 8.0, 1, 2000.0));
    CHECK(hole < -40.0 && std::fabs(gainAt(1000.0, 0.0, 8.0, 1, 500.0)) < 0.3 && std::fabs(gainAt(1000.0, 0.0, 8.0, 1, 2000.0)) < 0.3);
    CHECK(gainAt(1000.0, 12.0, 8.0, 1, 1000.0) < -40.0); // (GAIN does nothing to it)
    // Shelves: everything under (LOW) or over (HIGH) the frequency alike, the other side left be.
    CHECK(std::fabs(gainAt(500.0, 12.0, 0.7, 2, 50.0) - 12.0) < 0.5 && std::fabs(gainAt(500.0, 12.0, 0.7, 2, 8000.0)) < 0.5);
    CHECK(std::fabs(gainAt(2000.0, -12.0, 0.7, 3, 15000.0) + 12.0) < 0.5 && std::fabs(gainAt(2000.0, -12.0, 0.7, 3, 100.0)) < 0.5);
    // ...and halfway there at FREQ itself: FREQ is the shelf's middle.
    const double lowMiddle = gainAt(500.0, 12.0, 0.7, 2, 500.0), highMiddle = gainAt(2000.0, -12.0, 0.7, 3, 2000.0);
    SAY("band     shelves at FREQ: LOW +12 DB gives %+.2f dB, HIGH -12 DB gives %+.2f dB\n", lowMiddle, highMiddle);
    CHECK(std::fabs(lowMiddle - 6.0) < 0.3 && std::fabs(highMiddle + 6.0) < 0.3);
    // A cut is the lift turned upside down (the band's width goes with its gain): +12 and -12 dB add to nothing an
    // octave off, and at a third of an octave.
    for (double off : {2000.0, 1260.0}) CHECK(std::fabs(gainAt(1000.0, 12.0, 1.5, 0, off) + gainAt(1000.0, -12.0, 1.5, 0, off)) < 0.05);
    // A shelf's Q stops at 2: asked for 30 or 20, it is the same shelf to the bit (a BELL's is not).
    {
        float at30[4], at20[4];
        settings(500.0, 12.0, 30.0, 2, at30);
        settings(500.0, 12.0, 20.0, 2, at20);
        CHECK(throughOne(band, at30, mixed) == throughOne(band, at20, mixed) && throughOne(band, at20, mixed) != mixed);
        at30[3] = at20[3] = 0.125f;
        CHECK(throughOne(band, at30, mixed) != throughOne(band, at20, mixed));
    }
    // A change of SHAPE fades over 10 ms: a 1 kHz sine through a BELL at 0 dB, turned to a NOTCH there, is still
    // mostly there 2 ms on (a fifth of the way: with no fade it is a ninth of the sine by then) and all but gone 40 ms
    // on (the notch's own ring included).
    {
        std::unique_ptr<Effect> fx = makeEffect(band, 48000.f, 120.f);
        float s[4];
        settings(1000.0, 0.0, 4.0, 0, s);
        for (int i = 0; i < 4; ++i) fx->setParam(i, s[i]);
        std::vector<float> left = sineOf(1000.0, 0.5, 9600), right = left;
        fx->process(left.data(), right.data(), 4800);
        fx->setParam(3, 0.375f);
        fx->process(left.data() + 4800, right.data() + 4800, 4800);
        const auto peakFrom = [&](int at) {
            float most = 0.f;
            for (int i = at; i < at + 48; ++i) most = std::fmax(most, std::fabs(left[static_cast<std::size_t>(i)]));
            return most;
        };
        SAY("band     BELL to NOTCH: peak %.3f 2 ms on, %.4f 40 ms on\n", static_cast<double>(peakFrom(4800 + 96)), static_cast<double>(peakFrom(4800 + 1920)));
        CHECK(peakFrom(4800 + 96) > 0.3f && peakFrom(4800 + 1920) < 0.02f);
    }
}

// BAND's BELL IS MATCHED to the analogue bell (Vicanek's way, 2026-11-24: band.cpp, bellOf): sines through it come out
// as the analogue bell's |H(jw)| says, up to 20 kHz, a lift and a cut alike. Made the plain way (g = tan(pi f / rate))
// it was squeezed back to 0 dB at 24 kHz. The worst gap at these points (31 a third of an octave apart from 20 Hz,
// every 1 kHz from 10 to 20 kHz, and FREQ), matched / the plain bell before:
//   10 kHz Q 0.7 +-12 dB  0.71 / 4.47     16 kHz Q 1.5 +-12  0.83 / 6.05     20 kHz Q 4 +-12  1.03 / 7.04
//   1 kHz Q 1.5 +-12      0.01 / 0.02      1 kHz Q 0.3 +-12  0.13 / 0.40
//   4 kHz Q 0.3 +-6       0.36 / 1.64     10 kHz Q 0.3 +-6   0.36 / 2.88  (Q times A under 0.5: two real poles)
//   40 Hz Q 30 +-12       0.01 / 0.01     (the narrowest, low: worked out in double; Vicanek's own sums worked in
//                                          float, in a model, were 17 dB wrong here)
// Over the whole range (every FREQ and Q, +3 to +12 dB) the matched bell's worst is 2.1 dB (20 kHz, Q 0.7); the plain
// one's was 7.4 (20 kHz, Q 27).
static void testBandMatched() {
    const EffectKind band = EffectKind::Band;
    const auto settings = [](double hz, double db, double q, int shape, float* s) {
        s[0] = static_cast<float>(std::log(hz / 20.0) / std::log(1000.0));
        s[1] = static_cast<float>((db / 12.0 + 1.0) / 2.0);
        s[2] = static_cast<float>(std::log(q / 0.3) / std::log(100.0));
        s[3] = (static_cast<float>(shape) + 0.5f) / 4.f;
    };
    // The analogue bell, in dB: (s^2 + s A/Q + 1) / (s^2 + s/(Q A) + 1), s = j f / FREQ.
    const auto analogue = [](double hz, double db, double q, double f) {
        const double a = std::pow(10.0, db / 40.0), w = f / hz, x = 1.0 - w * w, top = w * a / q, under = w / (q * a);
        return 10.0 * std::log10((x * x + top * top) / (x * x + under * under));
    };
    std::vector<double> points;
    for (int i = 0; i <= 30; ++i) points.push_back(20.0 * std::pow(1000.0, i / 30.0));
    for (int k = 10; k <= 20; ++k) points.push_back(1000.0 * k);
    struct Case { double hz, db, q, most; };
    const Case cases[] = {{10000.0, 12.0, 0.7, 0.8}, {16000.0, 12.0, 1.5, 0.9}, {20000.0, 12.0, 4.0, 1.1}, {1000.0, 12.0, 1.5, 0.05},
                          {1000.0, 12.0, 0.3, 0.2},  {4000.0, 6.0, 0.3, 0.45},  {10000.0, 6.0, 0.3, 0.45}, {40.0, 12.0, 30.0, 0.05}};
    for (const Case& c : cases) {
        // Long enough for the narrowest to settle (40 Hz at Q 30 rings for half a second), read over the last second.
        const std::size_t frames = c.q > 10.0 ? 4 * 48000 : 48000;
        for (double sign : {1.0, -1.0}) {
            float s[4];
            settings(c.hz, sign * c.db, c.q, 0, s);
            double worst = 0.0, where = 0.0, atFreq = 0.0;
            std::vector<double> at = points;
            at.push_back(c.hz);
            for (double f : at) {
                const std::vector<float> in = sineOf(f, 0.25, frames), out = throughOne(band, s, in);
                const double got = dB(rmsOf(out, frames - 48000) / rmsOf(in, frames - 48000)), gap = std::fabs(got - analogue(c.hz, sign * c.db, c.q, f));
                if (gap > worst) worst = gap, where = f;
                if (f == c.hz) atFreq = got;
            }
            SAY("band     matched BELL %5.0f Hz %+3.0f dB Q %4.1f: %+.2f dB at FREQ, the worst %.2f dB off the analogue (at %.0f Hz)\n", c.hz, sign * c.db, c.q, atFreq, worst, where);
            CHECK(worst < c.most);
            CHECK(std::fabs(atFreq - sign * c.db) < 0.05); // (matched there exactly)
        }
    }
    // At 0 dB it is the plain numbers, to the bit, high up too: a click comes out a click and then exact zeros
    // (worked out by the matched sums instead, m1 comes out a hair off 0 and the ring leaks into the zeros after it).
    for (double hz : {16000.0, 20000.0, 1000.0}) {
        for (double q : {0.3, 1.5, 30.0}) {
            float s[4];
            settings(hz, 0.0, q, 0, s);
            std::vector<float> click(4800, 0.f);
            click[100] = 0.9f, click[101] = -0.4f;
            CHECK(throughOne(band, s, click) == click);
        }
    }
    // A change of SHAPE from a bell at its furthest (its gain at 24 kHz far from 1, or its poles closest to the
    // circle) to each other shape and back holds: every step of the fade is a filter (g and k over 0), noise in,
    // nothing out much louder than the louder of the two ends.
    {
        const double bells[][3] = {{20000.0, 12.0, 0.3}, {20000.0, -12.0, 0.3}, {20.0, 12.0, 30.0}, {16000.0, -12.0, 30.0}};
        double worstShare = 0.0;
        for (const auto& b : bells) {
            for (int other = 1; other < 4; ++other) {
                std::unique_ptr<Effect> fx = makeEffect(band, 48000.f, 120.f);
                float s[4];
                settings(b[0], b[1], b[2], 0, s);
                for (int i = 0; i < 4; ++i) fx->setParam(i, s[i]);
                std::vector<float> left(4 * 9600), right;
                Noise n(5u);
                for (float& v : left) v = 0.25f * n.next();
                right = left;
                float loudest = 0.f;
                for (int part = 0; part < 4; ++part) {
                    if (part == 1) fx->setParam(3, (static_cast<float>(other) + 0.5f) / 4.f);
                    if (part == 3) fx->setParam(3, 0.125f);
                    fx->process(left.data() + part * 9600, right.data() + part * 9600, 9600);
                }
                for (float v : left) loudest = std::isfinite(v) ? std::fmax(loudest, std::fabs(v)) : 1e30f;
                worstShare = std::fmax(worstShare, static_cast<double>(loudest) / 0.25);
            }
        }
        SAY("band     a matched BELL's SHAPE faded to each other shape and back: the loudest out %.2f times the noise's loudest\n", worstShare);
        CHECK(worstShare < 8.0);
    }
    // At a rate where 20 kHz is past half of it (the engine runs at 48 kHz; an effect can be made at any), a bell
    // there is made at 0.45 of the rate, as svfG's corner: past half the rate a cut's damping goes under 0 and the
    // filter runs away (at 32 kHz, Q 1.5: -3.5).
    for (double db : {-12.0, 12.0}) {
        for (double q : {0.3, 1.5, 30.0}) {
            std::unique_ptr<Effect> fx = makeEffect(band, 32000.f, 120.f);
            float s[4];
            settings(20000.0, db, q, 0, s);
            for (int i = 0; i < 4; ++i) fx->setParam(i, s[i]);
            std::vector<float> left(16000), right;
            Noise n(6u);
            for (float& v : left) v = 0.25f * n.next();
            right = left;
            fx->process(left.data(), right.data(), 16000);
            float loudest = 0.f;
            for (float v : left) loudest = std::isfinite(v) ? std::fmax(loudest, std::fabs(v)) : 1e30f;
            CHECK(loudest < 2.f);
        }
    }
    // The matched sums are worked out on the TICK: the same to the bit however the sound is cut into blocks, with
    // GAIN and FREQ turned while it sounds (every tick works them out), through a sleep and a waking.
    {
        std::vector<float> noise(48000);
        Noise n(8u);
        for (std::size_t i = 0; i < noise.size(); ++i) noise[i] = i >= 20000 && i < 30000 ? 0.f : 0.4f * n.next();
        std::vector<float> whole;
        for (int block : {256, 1, 7, 64}) {
            std::unique_ptr<Effect> fx = makeEffect(band, 48000.f, 120.f);
            float s[4];
            settings(16000.0, 9.0, 2.0, 0, s);
            for (int i = 0; i < 4; ++i) fx->setParam(i, s[i]);
            std::vector<float> left = noise, right = noise;
            const int ends[3] = {6000, 12000, 48000}; // turned at the same samples however it is cut
            for (int part = 0, at = 0; part < 3; ++part) {
                if (part == 1) fx->setParam(1, 0.1f);  // GAIN down to -9.6 dB
                if (part == 2) fx->setParam(0, 0.95f); // FREQ up to 14 kHz
                for (; at < ends[part]; at += std::min(block, ends[part] - at)) fx->process(left.data() + at, right.data() + at, std::min(block, ends[part] - at));
            }
            if (whole.empty()) whole = left;
            CHECK(left == whole && left != noise);
        }
    }
}

// PITCH (2026-11-24): a pitch shifter, a TYPE of MOD. MIX full: a 440 Hz tone comes out an octave up (880), an octave
// down (220), a fifth up (659), as near as the pitch can be read; PITCH is a choice of 25 (-12..+12) read in
// semitones; MIX 0 is the sound untouched to the sample.
static void testPitch() {
    const EffectKind pitch = EffectKind::Pitch;
    const EffectInfo& info = effectInfo(pitch);
    CHECK(static_cast<int>(pitch) == 34 && std::string(info.word) == "pitch" && effectFromWord("pitch") == pitch);
    CHECK(info.family == EffectFamily::Mod && effectBus(pitch) == -1 && effectChoices(pitch, 0) == 25 && effectChoices(pitch, 1) == 0);
    CHECK(reads(pitch, 0, 0.f) == "-12 ST" && reads(pitch, 0, 0.5f) == "0 ST" && reads(pitch, 0, 1.f) == "+12 ST" && reads(pitch, 0, info.defaults[0]) == "+12 ST");
    CHECK(reads(pitch, 1, 0.f) == "-50 CENTS" && reads(pitch, 1, 0.5f) == "0 CENTS" && reads(pitch, 2, 0.f) == "20 MS" && reads(pitch, 2, 1.f) == "120 MS");
    const auto out = [&](int semis) {
        const float s[4] = {(static_cast<float>(semis + 12) + 0.5f) / 25.f, 0.5f, 0.4f, 1.f};
        return throughOne(pitch, s, sineOf(440.0, 0.5, 48000));
    };
    // Read by bands (half an octave about each pitch): a grain shifter spreads a tone a few hertz either side (each
    // head fades in and out some 17 times a second), so one exact frequency misses most of it.
    const std::vector<float> plain = sineOf(440.0, 0.5, 48000);
    const double reference = rmsOf(bandOf(plain, 440.0), 24000);
    for (int semis : {12, -12, 7}) {
        const std::vector<float> o = out(semis);
        const double want = 440.0 * std::pow(2.0, semis / 12.0);
        const double there = rmsOf(bandOf(o, want), 24000), old = rmsOf(bandOf(o, 440.0), 24000);
        SAY("pitch    440 Hz, %+d: about %.1f Hz %.1f dB of the tone in, about 440 Hz %.1f dB under it\n", semis, want, dB(there / reference), dB(there / (old > 1e-9 ? old : 1e-9)));
        // The new pitch within 6 dB of the tone; the old one 9.5 dB under it (the octaves read 20 dB under; the fifth 11, as
        // its own band's skirt reaches 440 Hz, seven semitones off).
        CHECK(there > 0.5 * reference && there > 3.0 * old);
    }
    // It is as loud as it went in, near enough (two heads crossfading: within 3 dB).
    const std::vector<float> o = out(12), in = sineOf(440.0, 0.5, 48000);
    CHECK(std::fabs(dB(rmsOf(o, 24000) / rmsOf(in, 24000))) < 3.0);
    const float none[4] = {0.98f, 0.5f, 0.4f, 0.f};
    CHECK(throughOne(pitch, none, in) == in);
}

// A HELD NOTE THROUGH PITCH, MIX full: how far its level strays from steady, in dB against its median. A sine of
// 0.5 is held 1.3 s; from 0.3 s on its size is read at every sample, from the sample and its two neighbours (a
// sine's own: y^2 + ((y[n+1] - y[n-1]) / (2 sin w))^2, w the shifted pitch), as a mean over 1 ms, so a dip of a
// few ms shows even on a 40 Hz note, whose own cycle is 25 ms. `level`: the median against the 0.5 that went in.
struct HeldLevel {
    double dip = 0.0, bump = 0.0, level = 0.0;
};
// The size of a sine of `hz` in `y`, read as above at every sample from `from` to `to`, against its median.
static HeldLevel strayOf(const std::vector<float>& y, double hz, std::size_t from, std::size_t to) {
    const std::size_t mean = 48;
    const double d = 2.0 * std::sin(2.0 * kPi * hz / 48000.0);
    std::vector<double> power(y.size(), 0.0), sizes;
    for (std::size_t i = 1; i + 1 < y.size(); ++i) {
        const double slope = (static_cast<double>(y[i + 1]) - y[i - 1]) / d;
        power[i] = static_cast<double>(y[i]) * y[i] + slope * slope;
    }
    double sum = 0.0;
    for (std::size_t i = from - mean; i < to; ++i) {
        sum += power[i] - (i >= from ? power[i - mean] : 0.0);
        if (i >= from) sizes.push_back(std::sqrt(std::fmax(sum, 0.0) / static_cast<double>(mean)));
    }
    std::sort(sizes.begin(), sizes.end());
    const double median = sizes[sizes.size() / 2];
    HeldLevel h;
    h.dip = dB(sizes.front() / median);
    h.bump = dB(sizes.back() / median);
    h.level = dB(median / 0.5);
    return h;
}
// `turning` 1: GRAIN turned all the while instead, every 64 samples, from 120 ms down to 20 in 50 steps and back at
// once; 2: GRAIN 120 ms turned to 20 at once at 0.6 s.
static HeldLevel heldThroughPitch(int semis, double hz, float grain = 0.4f, int turning = 0) {
    const float s[4] = {(static_cast<float>(semis + 12) + 0.5f) / 25.f, 0.5f, grain, 1.f};
    const std::size_t frames = 62400, from = 14400;
    std::vector<float> y = throughOne(EffectKind::Pitch, s, sineOf(hz, 0.5, frames));
    if (turning) {
        std::unique_ptr<Effect> fx = fresh(EffectKind::Pitch, s[0], s[1], 1.f, s[3]);
        std::vector<float> right = sineOf(hz, 0.5, frames);
        y = right;
        for (std::size_t at = 0; at < frames; at += 64) {
            if (turning == 1) fx->setParam(2, 1.f - static_cast<float>(at / 64 % 50) / 50.f);
            if (turning == 2 && at == 28800) fx->setParam(2, 0.f);
            fx->process(y.data() + at, right.data() + at, static_cast<int>(std::min<std::size_t>(64, frames - at)));
        }
    }
    return strayOf(y, hz * std::pow(2.0, semis / 12.0), from, frames - 1);
}

// A NEW NOTE AFTER THE HEAD WAS SENT OFF ITS SPLICE: a sine of `before` held at -12, GRAIN 20 ms, MIX full; at `turn`,
// GRAIN turned to 120 ms, which sends the place the head splices at 100 ms further off. `stop`: PITCH turned to 0 with
// it (the head stands still short of its splice), held 0.5 s, then to -5. A sine of `after` instead a little later
// (10 ms on; stopping, 0.25 s). Its size from when the head reads the new note alone (175 ms on; stopping, 0.1 s
// after -5) for 1.4 s, through the first splice after the turn and some after.
static HeldLevel newNoteThroughPitch(double before, double after, std::size_t turn, bool stop) {
    const auto semis = [](int st) { return (static_cast<float>(st + 12) + 0.5f) / 25.f; };
    std::unique_ptr<Effect> fx = fresh(EffectKind::Pitch, semis(-12), 0.5f, 0.f, 1.f);
    const std::size_t back = turn + 24000, change = stop ? turn + 12000 : turn + 480, from = stop ? back + 4800 : turn + 8400, to = from + 67200;
    std::vector<float> y(to + 64), right;
    double phase = 0.0;
    for (std::size_t i = 0; i < y.size(); ++i) {
        y[i] = static_cast<float>(0.5 * std::sin(phase));
        phase += 2.0 * kPi * (i < change ? before : after) / 48000.0;
    }
    right = y;
    for (std::size_t at = 0; at < y.size(); at += 64) {
        if (at == turn) {
            fx->setParam(2, 1.f);
            if (stop) fx->setParam(0, semis(0));
        }
        if (stop && at == back) fx->setParam(0, semis(-5));
        fx->process(y.data() + at, right.data() + at, static_cast<int>(std::min<std::size_t>(64, y.size() - at)));
    }
    return strayOf(y, after * std::pow(2.0, (stop ? -5 : -12) / 12.0), from, to);
}

// A SEARCH CAUGHT BY THE STOP: a sine of 220 Hz at -12, GRAIN 120 ms, MIX full; at 6400 samples PITCH turned to 0, so
// the head stops short of its place, no search under way; at `shorter`, GRAIN turned to 20 ms, which brings the place
// in behind the head and starts a search late (a share a tick: the head has all the time it likes). The speed lands on
// 0 some 12300 samples after the turn; a search begun in the 32 ticks before it is caught half done. 0.4 s after the
// turn a sine of 329.6 Hz instead; at 0.6 s FINE to -50 cents (PITCH still 0), and the head splices at once. The new
// note's size from then for 1 s (read at -50 cents: while FINE glides there it reads up to 0.26 dB out).
static HeldLevel caughtByTheStop(std::size_t shorter) {
    std::unique_ptr<Effect> fx = fresh(EffectKind::Pitch, 0.5f / 25.f, 0.5f, 1.f, 1.f);
    const std::size_t stop = 6400, change = stop + 19200, back = stop + 28800, to = back + 48000;
    std::vector<float> y(to + 64), right;
    double phase = 0.0;
    for (std::size_t i = 0; i < y.size(); ++i) {
        y[i] = static_cast<float>(0.5 * std::sin(phase));
        phase += 2.0 * kPi * (i < change ? 220.0 : 329.6) / 48000.0;
    }
    right = y;
    for (std::size_t at = 0; at < y.size(); at += 64) {
        if (at == stop) fx->setParam(0, 12.5f / 25.f);
        if (at == shorter) fx->setParam(2, 0.f);
        if (at == back) fx->setParam(1, 0.f);
        fx->process(y.data() + at, right.data() + at, static_cast<int>(std::min<std::size_t>(64, y.size() - at)));
    }
    return strayOf(y, 329.6 * std::pow(2.0, -0.5 / 12.0), back, to);
}

// THE FOLD-BACK OF A BRIGHT SOUND SHIFTED UP: a saw at `hz` with every harmonic up to 23 kHz (as a synth's), through
// PITCH at `semis`, MIX full. What was over 24 kHz over the speed comes out over 24 kHz and folds back down between
// the harmonics. The loudest fold-back landing under 16 kHz, in dB: what is within 60 Hz of where it lands, against
// the same about the shifted first harmonic (in bands, as a grain shifter spreads every part a few hertz).
static double foldBackOf(int hz, int semis) {
    const std::size_t frames = 24000 + 65536;
    std::vector<float> saw(frames, 0.f);
    for (int k = 1; k * hz <= 23000; ++k) {
        const double w = 2.0 * kPi * k * hz / 48000.0;
        for (std::size_t i = 0; i < frames; ++i) saw[i] += static_cast<float>(0.3 / k * std::sin(w * static_cast<double>(i)));
    }
    const float s[4] = {(static_cast<float>(semis + 12) + 0.5f) / 25.f, 0.5f, 0.4f, 1.f};
    const std::vector<float> out = throughOne(EffectKind::Pitch, s, saw);
    const std::vector<double> size = spectrumOf(out.data() + 24000, 65536);
    const double bin = 48000.0 / 65536.0, speed = std::pow(2.0, semis / 12.0);
    const auto band = [&](double at) {
        double p = 0.0;
        for (std::size_t i = 0; i < size.size(); ++i)
            if (std::fabs(static_cast<double>(i) * bin - at) <= 60.0) p += size[i] * size[i];
        return p;
    };
    const double first = band(hz * speed);
    double loudest = -600.0;
    for (int k = 1; k * hz <= 23000; ++k) {
        const double lands = 48000.0 - k * hz * speed;
        if (k * hz * speed > 24000.0 && lands > 0.0 && lands < 16000.0) loudest = std::fmax(loudest, 10.0 * std::log10(band(lands) / first));
    }
    return loudest;
}

// PITCH'S MATCHED SPLICES AND ITS LOW-PASS (2026-11-24, after 0.877 shipped it with two heads half a GRAIN apart and
// triangle fades). Each held note comes out at a steady level, at every shift: before, 35 of these 216 notes dipped
// more than 6 dB, the worst 17.8 dB at 1016 Hz (the heads 30 ms apart there are half a cycle out), and 349 and 784 Hz
// 16 to 19 dB (22 to 25 against the loudest: the scratch model that found them read 21 and 24). Now every one is
// within 0.1 dB. Shifting up, what would fold back is low-passed
// first. And the house rules, which PITCH had not been through.
static void testPitchMatched() {
    const EffectKind pitch = EffectKind::Pitch;
    // HELD NOTES: 27 a shift, every whole tone from 80 Hz to 1.6 kHz, at eight shifts; the two the scratch model found
    // worst; at the ends of GRAIN an octave up and down; and on up to 3.2 kHz, where a splice a sample out would show.
    {
        double worstDip = 0.0, worstBump = -600.0, lowest = 600.0, highest = -600.0;
        int over6 = 0, notes = 0;
        const auto hold = [&](int semis, double hz, float grain, int turning = 0) {
            const HeldLevel h = heldThroughPitch(semis, hz, grain, turning);
            worstDip = std::fmin(worstDip, h.dip), worstBump = std::fmax(worstBump, h.bump);
            lowest = std::fmin(lowest, h.level), highest = std::fmax(highest, h.level);
            over6 += h.dip < -6.0 ? 1 : 0;
            ++notes;
            return h;
        };
        for (int semis : {12, 7, 5, 3, -3, -5, -7, -12}) {
            double dipHere = 0.0, hzThere = 0.0;
            for (int k = 0; k <= 52; k += 2) {
                const double hz = 80.0 * std::pow(2.0, k / 12.0);
                const HeldLevel h = hold(semis, hz, 0.4f);
                if (h.dip < dipHere) dipHere = h.dip, hzThere = hz;
                if (gMeasure && (semis == 12 || semis == -12)) SAY("pitch    held %+3d at %6.1f Hz: dip %5.2f dB, bump %+5.2f, level %+5.2f\n", semis, hz, h.dip, h.bump, h.level);
            }
            SAY("pitch    held %+3d, 27 notes 80 Hz to 1.6 kHz: the deepest dip %.2f dB (at %.1f Hz)\n", semis, dipHere, hzThere);
        }
        for (int semis : {12, 7, -12})
            for (double hz : {349.2, 784.0}) {
                const HeldLevel h = hold(semis, hz, 0.4f);
                SAY("pitch    held %+3d at %.1f Hz: dip %.2f dB, bump %+.2f\n", semis, hz, h.dip, h.bump);
            }
        for (float grain : {0.f, 1.f})
            for (int semis : {12, -12})
                for (double hz : {82.4, 110.0, 349.2, 784.0, 1318.5}) {
                    const HeldLevel h = hold(semis, hz, grain);
                    SAY("pitch    held %+3d at %6.1f Hz, GRAIN %3.0f ms: dip %.2f dB, bump %+.2f\n", semis, hz, 1000.0 * (0.02 + 0.1 * grain), h.dip, h.bump);
                }
        // GRAIN TURNED UNDER IT: shifting down, a GRAIN turned shorter brings the splice on early, so the head waits for
        // its search and for the place it found to be behind the newest sample. Spliced at once: 7.5 dB at 220 Hz with
        // GRAIN turned from 120 ms to 20 at once (a search a few ticks old: its best so far); turned all the while, the
        // place found put at the line's start, out of step: 6.8 dB at 110 Hz.
        for (int semis : {12, -5, -12})
            for (double hz : {110.0, 174.6, 440.0, 1318.5}) {
                const HeldLevel h = hold(semis, hz, 0.4f, 1);
                SAY("pitch    held %+3d at %6.1f Hz, GRAIN turned all the while: dip %.2f dB, bump %+.2f\n", semis, hz, h.dip, h.bump);
            }
        for (int semis : {-5, -12})
            for (double hz : {55.0, 65.4, 220.0}) {
                const HeldLevel h = hold(semis, hz, 1.f, 2);
                SAY("pitch    held %+3d at %6.1f Hz, GRAIN 120 ms turned to 20 at once: dip %.2f dB, bump %+.2f\n", semis, hz, h.dip, h.bump);
            }
        for (int semis : {12, 7, -12})
            for (double hz : {1760.0, 2093.0, 2637.0, 3136.0}) {
                const HeldLevel h = hold(semis, hz, 0.4f);
                SAY("pitch    held %+3d at %.0f Hz: dip %.2f dB, bump %+.2f\n", semis, hz, h.dip, h.bump);
            }
        SAY("pitch    held: %d of %d dip more than 6 dB; the deepest dip %.2f dB, the highest bump %+.2f dB; the level %+.2f to %+.2f dB\n", over6, notes, worstDip, worstBump, lowest, highest);
        CHECK(worstDip > -0.5 && worstBump < 0.5 && lowest > -0.5 && highest < 0.5);
    }
    // A CHORD, AND PARTS NOT IN TUNE WITH EACH OTHER (a bell's): what the splices spread off the shifted partials (more
    // than 4 Hz from each), in dB of all of it. No place matches every part, so each splice moves some a little: before,
    // the chord an octave up was -1.0 dB (most of it spread), the bell's -4.0; now -16.2 and -12.3. The fine pass is
    // what does it for the bell (the rough pass alone, -6.1: its best is a sample or two out on every splice there).
    {
        const auto offParts = [&](int semis, std::initializer_list<double> parts) {
            const std::size_t frames = 24000 + 65536;
            std::vector<float> in(frames, 0.f);
            for (double f : parts)
                for (std::size_t i = 0; i < frames; ++i) in[i] += static_cast<float>(0.2 * std::sin(2.0 * kPi * f * static_cast<double>(i) / 48000.0));
            const float s[4] = {(static_cast<float>(semis + 12) + 0.5f) / 25.f, 0.5f, 0.4f, 1.f};
            const std::vector<float> out = throughOne(pitch, s, in);
            const std::vector<double> size = spectrumOf(out.data() + 24000, 65536);
            const double bin = 48000.0 / 65536.0, speed = std::pow(2.0, semis / 12.0);
            double all = 0.0, on = 0.0;
            for (std::size_t i = 1; i < size.size(); ++i) {
                bool near = false;
                for (double f : parts) near = near || std::fabs(static_cast<double>(i) * bin - f * speed) <= 4.0;
                all += size[i] * size[i], on += near ? size[i] * size[i] : 0.0;
            }
            return 10.0 * std::log10((all - on) / all);
        };
        const double chord = offParts(12, {261.6, 329.6, 392.0, 493.9}), bell = offParts(12, {500.0, 1370.0, 2690.0, 4410.0});
        SAY("pitch    an octave up, off the partials: C E G B %.1f dB; a bell's four %.1f dB\n", chord, bell);
        CHECK(chord < -14.0 && bell < -10.0);
    }
    // THE FOLD-BACK: an octave-up saw. Its loudest fold-back under 16 kHz, today -24 to -33 dB (440, 660, 1300 Hz),
    // now -52 to -57; a fifth up, under it too.
    for (int hz : {440, 660, 1300}) {
        const double up = foldBackOf(hz, 12);
        SAY("pitch    a %d Hz saw an octave up: the loudest fold-back under 16 kHz %.1f dB\n", hz, up);
        CHECK(up < -48.0);
    }
    {
        const double fifth = foldBackOf(1300, 7);
        SAY("pitch    a 1300 Hz saw a fifth up: the loudest fold-back under 16 kHz %.1f dB\n", fifth);
        CHECK(fifth < -48.0);
    }
    // ...and the low-pass is on the line only shifting up, so the sound shifted down is as bright as it was: a
    // 9 kHz sine an octave down comes out at 4.5 kHz as loud as an 800 Hz one does (at 400).
    {
        const float down[4] = {0.5f / 25.f, 0.5f, 0.4f, 1.f};
        const std::vector<float> high = throughOne(pitch, down, sineOf(9000.0, 0.5, 72000)), low = throughOne(pitch, down, sineOf(800.0, 0.5, 72000));
        const double h = partNear(high.data() + 24000, 48000, 4500.0), l = partNear(low.data() + 24000, 48000, 400.0);
        SAY("pitch    an octave down: 9 kHz comes out %.2f dB against 800 Hz\n", dB(h / l));
        CHECK(std::fabs(dB(h / l)) < 0.5);
    }
    // PITCH 0, FINE 0: the head stands still, half a GRAIN back from waking (and kLeast - 1): the sound 1442 samples
    // late at GRAIN 60 ms, 2882 at 120 (within a hair: a GRAIN in float is not a whole number of samples).
    for (float grain : {0.4f, 1.f}) {
        const float still[4] = {12.5f / 25.f, 0.5f, grain, 1.f};
        Noise noise(3u);
        std::vector<float> in(48000);
        for (float& v : in) v = 0.5f * noise.next();
        const std::vector<float> out = throughOne(pitch, still, in);
        const std::size_t late = static_cast<std::size_t>(std::lround(2.0 + 0.5 * (0.02 + 0.1 * grain) * 48000.0));
        float apart = 0.f;
        for (std::size_t i = 0; i < in.size(); ++i) apart = std::fmax(apart, std::fabs(out[i] - (i >= late ? in[i - late] : 0.f)));
        SAY("pitch    PITCH 0, FINE 0, GRAIN %.0f ms: the sound %zu samples late, apart by %.1e at most\n", 1000.0 * (0.02 + 0.1 * grain), late, static_cast<double>(apart));
        CHECK(apart < 1e-3f);
    }
    // THE SEARCH IS SPREAD OVER TICKS, by the clock (flush-to-zero off, as the tests run): noise through it in calls of
    // one tick (16 samples), each tick's time the least of 7 runs (a busy machine only makes a run slower); the slowest
    // tick against the middle one. +12 and 50 cents at GRAIN 20 ms splices most often; GRAIN turned all the while at -12
    // keeps making the search late (it waits for it). Measured 2.2 and 4.7 times (done in one go, 11 and 16).
    {
        struct Way { float p[4]; bool turning; };
        for (const Way& way : {Way{{24.5f / 25.f, 1.f, 0.f, 0.5f}, false}, Way{{0.5f / 25.f, 0.5f, 0.4f, 0.5f}, true}}) {
            const int ticks = 1500;
            std::vector<double> least(ticks, 1e30);
            Noise noise(9u);
            std::vector<float> in(ticks * 16);
            for (float& v : in) v = 0.5f * noise.next();
            for (int run = 0; run < 7; ++run) {
                std::unique_ptr<Effect> e = fresh(pitch, way.p[0], way.p[1], way.p[2], way.p[3]);
                float l[16], r[16];
                for (int t = 0; t < ticks; ++t) {
                    for (int i = 0; i < 16; ++i) l[i] = in[16 * t + i], r[i] = 0.5f * in[16 * t + i]; // (not -l: left and right added are matched)
                    if (way.turning && t % 4 == 0) e->setParam(2, static_cast<float>(t / 4 % 50) / 50.f);
                    const auto t0 = std::chrono::steady_clock::now();
                    e->process(l, r, 16);
                    least[t] = std::min(least[t], std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count());
                }
            }
            std::vector<double> sorted(least.begin() + 100, least.end());
            std::sort(sorted.begin(), sorted.end());
            const double middle = sorted[sorted.size() / 2], slowest = sorted.back();
            SAY("pitch    by the clock, %s: a tick %.2f us in the middle, %.2f at the slowest (%.1f times)\n", way.turning ? "-12, GRAIN turned all the while" : "+12 +50 cents, GRAIN 20 ms", middle, slowest, slowest / middle);
            CHECK(slowest < 8.0 * middle);
        }
    }
    // THE HOUSE RULES: an octave up (the low-pass on), and turned to an octave down and back across (the low-pass
    // off and on again, the search started again the other way round).
    const float set[4] = {24.5f / 25.f, 0.5f, 0.4f, 1.f}, other[4] = {0.5f / 25.f, 0.8f, 0.1f, 0.7f};
    tickCountsAsleepAt(pitch, set, 1, 0.9f);
    const RulesSeen seen = holdsTheRules(pitch, set, other, 4.5); // it sleeps four seconds after the last sound
    SAY("pitch    +12: the last sample that is not zero %.2f s after a click\n", seen.lastAfterClick);
    CHECK(seen.lastAfterClick < 0.2);
    // Each setting turned end to end at once is no rougher than held still (today 0.93 to 1.09). PITCH turned up
    // across 0 read a corner of 5.00 while the low-pass came on at 0.45 of the rate (a fraction of a sample late
    // at once); its corner now rises to the top of the band as the speed comes down to 1.
    for (int p = 0; p < 4; ++p) CHECK(seen.stepDown[p] < 1.2 && seen.cornerDown[p] < 1.2 && seen.stepUp[p] < 1.2 && seen.cornerUp[p] < 1.2);
}

// PITCH'S SEARCH GOES STALE (review of the matched splices, 2026-11-25). Shifting down, GRAIN turned longer sends the
// place the head splices at further off (20 ms to 120: 0.2 s more at -12), and PITCH and FINE landing on 0 with it
// stop the head short of it. The search for that splice was kept, and used whenever the head got there: matched to
// the sound before, out of step with a note played since. 220 Hz at -12, GRAIN 20 ms, turned at each of 75 places 64
// samples apart (a whole round of the head and more: a search is under way or done for its last 544 samples), then a
// fifth up (newNoteThroughPitch). Before: a 9.4 dB dip at the next splice; stopped, 9.9. One note held through the
// stop (the review's own case) was 0.02 either way: a place found on a held note is in step with it whenever found.
// And a search caught half done by the stop was frozen, then went on reading a line written over since: 11.8 dB
// (caughtByTheStop, GRAIN turned shorter at 41 places about where the speed lands on 0). Dropping a search sent far
// off mends the first two (with only the stop mended, the first was still 9.4); forgetting it at the stop mends the
// last (with only the dropping, still 11.8). Now 0.00, 0.00, 0.02, 0.01.
static void testPitchStaleSearch() {
    for (int way = 0; way < 4; ++way) {
        // 0: GRAIN turned, the new note 10 ms on; 1: and PITCH to 0, the new note in the stop; 2: the same, one note;
        // 3: caught by the stop.
        const double before = 220.0, after = way == 2 ? 220.0 : 329.6;
        const std::size_t first = way == 3 ? 6400 + 10880 : 28800, places = way == 3 ? 41 : 75;
        double dip = 0.0, bump = -600.0;
        std::size_t worstAt = 0;
        for (std::size_t turn = first; turn < first + places * 64; turn += 64) {
            const HeldLevel h = way == 3 ? caughtByTheStop(turn) : newNoteThroughPitch(before, after, turn, way > 0);
            if (h.dip < dip) dip = h.dip, worstAt = turn;
            bump = std::fmax(bump, h.bump);
        }
        static const char* const ways[4] = {"GRAIN 20 ms to 120 at -12, a new note", "...and PITCH to 0, held 0.5 s, then -5, a new note in the stop", "...the same, one note held", "a search caught half done by the stop, a new note"};
        SAY("pitch    %s: the deepest dip %.2f dB (turned at %zu), the highest bump %+.2f\n", ways[way], dip, worstAt, bump);
        CHECK(dip > -0.5 && bump < 0.5);
    }
}

static void testVowel() {
    const EffectKind vowel = EffectKind::Vowel;
    const EffectInfo& info = effectInfo(vowel);
    CHECK(static_cast<int>(vowel) == 16 && std::string(info.word) == "vowel" && effectFromWord("vowel") == vowel && std::string(info.name) == "VOWEL");
    CHECK(info.family == EffectFamily::Filter && effectBus(vowel) == -1 && std::string(effectTypeName(vowel)) == "VOWEL" && info.params == 4);
    CHECK(std::string(info.paramNames[0]) == "VOWEL" && std::string(info.paramNames[1]) == "SHIFT" && std::string(info.paramNames[2]) == "RESONANCE" && std::string(info.paramNames[3]) == "MIX");
    for (int i = 0; i < 4; ++i) CHECK(effectChoices(vowel, i) == 0);
    CHECK(info.defaults[0] == 0.f && info.defaults[1] == 0.5f && info.defaults[2] == 0.5f && info.defaults[3] == 1.f);
    // How it reads: a vowel, or how far from one to the next (a D-pad push is a fifth of the way); SHIFT in semitones.
    CHECK(reads(vowel, 0, 0.f) == "A" && reads(vowel, 0, 0.25f) == "E" && reads(vowel, 0, 0.5f) == "I" && reads(vowel, 0, 0.75f) == "O" && reads(vowel, 0, 1.f) == "U");
    CHECK(reads(vowel, 0, 0.05f) == "A-E 20%" && reads(vowel, 0, 0.1f) == "A-E 40%" && reads(vowel, 0, 0.95f) == "O-U 80%" && reads(vowel, 0, 0.6f) == "I-O 40%");
    CHECK(reads(vowel, 1, 0.f) == "-12 ST" && reads(vowel, 1, 0.5f) == "0 ST" && reads(vowel, 1, 1.f) == "+12 ST" && reads(vowel, 1, 0.55f) == "+1 ST");
    CHECK(reads(vowel, 2, 0.5f) == "50%" && reads(vowel, 3, 1.f) == "100%");
    for (int k = 0; k <= 20; ++k) CHECK(reads(vowel, 0, k / 20.f).size() <= 7);

    // THE VOWELS: sines through it, MIX full, RESONANCE at its usual, in dB. Each vowel's first peak is +10.9 dB
    // and stands out over a place between it and the next:
    //   A  +10.9 at 600 Hz    +4.1 at 1040    -11.8 between, at 820
    //   E  +10.8 at 400       -0.7 at 1620    -25.6 at 900
    //   I  +10.8 at 250      -17.5 at 1750    -17.4 at 700
    //   O  +10.9 at 400       +0.4 at 750      -8.0 at 560
    //   U  +10.8 at 350       -5.6 at 600      -4.5 at 470   (U's two are close: its dip between is shallow)
    struct Peaks { int vowel; double first, second, between; };
    const Peaks peaks[] = {{0, 600, 1040, 820}, {1, 400, 1620, 900}, {2, 250, 1750, 700}, {3, 400, 750, 560}, {4, 350, 600, 470}};
    for (const Peaks& p : peaks) {
        std::unique_ptr<Effect> e = fresh(vowel, vowelAt(p.vowel));
        const double a = levelAt(*e, p.first), b = levelAt(*e, p.second), c = levelAt(*e, p.between);
        SAY("vowel    %s: %+.1f dB at %.0f Hz, %+.1f at %.0f, %+.1f between at %.0f\n", reads(vowel, 0, vowelAt(p.vowel)).c_str(), a, p.first, b, p.second, c, p.between);
        CHECK(a > c + 6.0 && std::fabs(a - 10.9) < 0.5 && a > b);
    }
    // SHIFT moves every peak: +12 semitones puts A's first at 1200 Hz, -12 at 300.
    {
        const double plain = levelAt(*fresh(vowel, 0.f, 0.5f), 600), up = levelAt(*fresh(vowel, 0.f, 1.f), 1200), down = levelAt(*fresh(vowel, 0.f, 0.f), 300);
        const double off = levelAt(*fresh(vowel, 0.f, 1.f), 600);
        SAY("vowel    A's first peak: %+.1f dB at 600 Hz; shifted up an octave %+.1f at 1200 (and %+.1f at 600); down %+.1f at 300\n", plain, up, off, down);
        CHECK(std::fabs(up - plain) < 1.0 && std::fabs(down - plain) < 1.0 && off < plain - 10.0);
    }
    // HALF WAY FROM A TO E the first peak is half way in pitch: sqrt(600 * 400) = 490 Hz.
    {
        double best = -1e9, at = 0.0;
        for (double hz = 400.0; hz <= 600.0; hz += 5.0) {
            const double l = levelAt(*fresh(vowel, 0.125f), hz);
            if (l > best) best = l, at = hz;
        }
        SAY("vowel    A-E 50%%: the first peak at %.0f Hz\n", at);
        CHECK(std::fabs(at - 490.0) < 6.0); // (in hertz it would be 500)
    }
    // RESONANCE: narrower peaks. A's first peak against 100 Hz either side of it.
    {
        for (float r : {0.f, 0.5f, 1.f}) {
            std::unique_ptr<Effect> e = fresh(vowel, 0.f, 0.5f, r);
            const double sharp = levelAt(*e, 600) - 0.5 * (levelAt(*e, 500) + levelAt(*e, 700));
            SAY("vowel    RESONANCE %3.0f%%: A's first peak stands %.1f dB over 100 Hz either side\n", r * 100.0, sharp);
        }
        std::unique_ptr<Effect> low = fresh(vowel, 0.f, 0.5f, 0.f), high = fresh(vowel, 0.f, 0.5f, 1.f);
        CHECK(levelAt(*high, 600) - levelAt(*high, 500) > levelAt(*low, 600) - levelAt(*low, 500) + 10.0);
    }
    // ABOUT AS LOUD AT ANY RESONANCE on a bright sound: a 110 Hz saw, each vowel, RESONANCE 0, 50%, 100%: -3.1 to
    // -7.2 dB (U and I the loudest: their first peak takes the saw's strong low harmonics). Noise, whose most is
    // up high where the vowels have little: -6.1 (A, full) to -16.7 dB (U, 0). The peaks are made up by Q to
    // the 3/4: by sqrt(Q) the saw read -10 dB at RESONANCE 0 and -17 at full.
    {
        const std::vector<float> saw = sawOf(110.0, 0.5, 96000);
        std::vector<float> noise(96000);
        Noise n(9u);
        for (float& v : noise) v = 0.5f * n.next();
        for (float r : {0.f, 0.5f, 1.f}) {
            for (int v = 0; v < 5; ++v) {
                const double s = loudnessThrough(*fresh(vowel, vowelAt(v), 0.5f, r), saw), z = loudnessThrough(*fresh(vowel, vowelAt(v), 0.5f, r), noise);
                SAY("vowel    RESONANCE %3.0f%% %s: a saw %+.1f dB, noise %+.1f dB\n", r * 100.0, reads(vowel, 0, vowelAt(v)).c_str(), s, z);
                CHECK(s > -7.6 && s < -2.7 && z > -17.2 && z < -5.6);
            }
        }
    }
    // MIX 50% IS HALF THE PEAKS ON THE PLAIN SOUND, aligned: a click comes out at half itself and half the filter's, to the sample.
    {
        const std::vector<float> full = impulseOf(*fresh(vowel, 0.3f, 0.5f, 0.5f, 1.f), 0.5), half = impulseOf(*fresh(vowel, 0.3f, 0.5f, 0.5f, 0.5f), 0.5);
        double worst = 0.0;
        for (std::size_t i = 0; i < full.size(); ++i) worst = std::fmax(worst, std::fabs(static_cast<double>(half[i]) - ((i == 0 ? 0.5 : 0.0) + 0.5 * full[i])));
        CHECK(worst < 1e-6);
    }
    const float set[4] = {0.f, 0.5f, 1.f, 1.f}, other[4] = {1.f, 0.9f, 0.2f, 0.4f};
    // A click: asleep 0.32 s on (A, RESONANCE full). Turned at once, end to end (as COMB's):
    //              down: step  corner    up: step  corner
    //   VOWEL         1.02     1.12         1.02     1.13
    //   SHIFT         1.00     1.00         0.99     0.99
    //   RESONANCE     1.00     1.00         1.00     1.00
    //   MIX           1.00     1.00         1.01     0.92
    // (With the peaks' numbers stepped once a tick and a plain Glide, VOWEL read corners of 3.95 and RESONANCE 4.41.)
    tickCountsAsleep(vowel, 0, 0.9f);
    const RulesSeen seen = holdsTheRules(vowel, set, other, 2.0);
    SAY("vowel    A, RESONANCE full: the last sample that is not zero %.2f s after a click\n", seen.lastAfterClick);
    CHECK(std::fabs(seen.lastAfterClick - 0.32) < 0.03);
    const double was[4][4] = {{1.02, 1.12, 1.02, 1.13}, {1.00, 1.00, 0.99, 0.99}, {1.00, 1.00, 1.00, 1.00}, {1.00, 1.00, 1.01, 0.92}};
    for (int p = 0; p < 4; ++p) {
        CHECK(seen.stepDown[p] < 1.1 * was[p][0] && seen.cornerDown[p] < 1.1 * was[p][1]);
        CHECK(seen.stepUp[p] < 1.1 * was[p][2] && seen.cornerUp[p] < 1.1 * was[p][3]);
    }
}

// ---- EQ ----

static float eqDb(double db) { return static_cast<float>((db / 12.0 + 1.0) / 2.0); } // the setting that reads `db`

static void testEq() {
    const EffectKind eq = EffectKind::Eq;
    const EffectInfo& info = effectInfo(eq);
    CHECK(static_cast<int>(eq) == 17 && std::string(info.word) == "eq" && effectFromWord("eq") == eq && std::string(info.name) == "EQ");
    CHECK(info.family == EffectFamily::Filter && effectBus(eq) == -1 && std::string(effectTypeName(eq)) == "EQ" && info.params == 4 && mixOf(eq) == -1);
    CHECK(std::string(info.paramNames[0]) == "LOW" && std::string(info.paramNames[1]) == "MID" && std::string(info.paramNames[2]) == "MID FREQ" && std::string(info.paramNames[3]) == "HIGH");
    for (int i = 0; i < 4; ++i) CHECK(effectChoices(eq, i) == 0 && info.defaults[i] == 0.5f);
    // How it reads: dB with a sign (a D-pad push is 1.2 dB), the bell's place in hertz.
    CHECK(reads(eq, 0, 0.5f) == "0 DB" && reads(eq, 0, 1.f) == "+12 DB" && reads(eq, 0, 0.f) == "-12 DB" && reads(eq, 1, 0.55f) == "+1.2 DB" && reads(eq, 3, 0.45f) == "-1.2 DB");
    CHECK(reads(eq, 3, 0.75f) == "+6 DB" && reads(eq, 1, 0.3f) == "-4.8 DB");
    CHECK(reads(eq, 2, 0.f) == "125 HZ" && reads(eq, 2, 0.5f) == "1.0 KHZ" && reads(eq, 2, 1.f) == "8.0 KHZ" && reads(eq, 2, 0.25f) == "354 HZ");
    for (int k = 0; k <= 20; ++k)
        for (int p = 0; p < 4; ++p) CHECK(reads(eq, p, k / 20.f).size() <= 8);

    // FLAT IS THE SOUND UNTOUCHED, TO THE BIT: every band at 0 dB, wherever MID FREQ is, ten seconds of noise.
    for (float where : {0.f, 0.37f, 1.f}) {
        std::unique_ptr<Effect> e = fresh(eq, 0.5f, 0.5f, where, 0.5f);
        Stereo io(480000);
        Noise noise(4u);
        for (std::size_t i = 0; i < io.frames(); ++i) io.l[i] = noise.next(), io.r[i] = 0.3f * noise.next();
        const Stereo in = io;
        through(*e, io);
        CHECK(io.l == in.l && io.r == in.r);
    }
    // ...and turned back to flat it lands there, to the bit, within a second.
    {
        std::unique_ptr<Effect> e = fresh(eq, 1.f, 0.f, 0.2f, 0.8f);
        Stereo io(96000);
        Noise noise(6u);
        for (std::size_t i = 0; i < io.frames(); ++i) io.l[i] = io.r[i] = 0.5f * noise.next();
        const Stereo in = io;
        through(*e, io, 0, 48000);
        for (int p : {0, 1, 3}) e->setParam(p, 0.5f);
        through(*e, io, 48000, 96000);
        bool untouched = true;
        for (std::size_t i = 72000; i < 96000; ++i) untouched = untouched && io.l[i] == in.l[i];
        CHECK(untouched && io.l[47000] != in.l[47000]);
    }

    // THE BANDS, in dB, sines through it (the rest flat):
    //                      40 Hz   200 Hz   1 kHz   5 kHz   15 kHz
    //   LOW +12           +12.0    +6.0      0.0     0.0     0.0     a shelf: half way at its corner
    //   LOW -12           -12.0    -6.0      0.0     0.0     0.0
    //   MID +12 at 1 kHz    0.0    +0.8    +12.0    +0.7     0.0     a bell, a little over two octaves to half way
    //   MID -12 at 1 kHz    0.0    -0.8    -12.0    -0.7     0.0
    //   HIGH +12            0.0     0.0      0.0    +6.0   +12.0
    //   HIGH -12            0.0     0.0      0.0    -6.0   -12.0
    {
        struct Row { float low, mid, freq, high; double at[5]; };
        const double hz[5] = {40, 200, 1000, 5000, 15000};
        const Row rows[] = {
            {eqDb(12), 0.5f, 0.5f, 0.5f, {12.0, 6.0, 0.0, 0.0, 0.0}},  {eqDb(-12), 0.5f, 0.5f, 0.5f, {-12.0, -6.0, 0.0, 0.0, 0.0}},
            {0.5f, eqDb(12), 0.5f, 0.5f, {0.0, 0.8, 12.0, 0.7, 0.0}},  {0.5f, eqDb(-12), 0.5f, 0.5f, {0.0, -0.8, -12.0, -0.7, 0.0}},
            {0.5f, 0.5f, 0.5f, eqDb(12), {0.0, 0.0, 0.0, 6.0, 12.0}},  {0.5f, 0.5f, 0.5f, eqDb(-12), {0.0, 0.0, 0.0, -6.0, -12.0}},
        };
        for (const Row& row : rows) {
            std::unique_ptr<Effect> e = fresh(eq, row.low, row.mid, row.freq, row.high);
            double got[5];
            for (int i = 0; i < 5; ++i) got[i] = levelAt(*e, hz[i]);
            SAY("eq       LOW %s MID %s HIGH %s: %+.1f %+.1f %+.1f %+.1f %+.1f dB at 40, 200, 1k, 5k, 15k\n", reads(eq, 0, row.low).c_str(), reads(eq, 1, row.mid).c_str(), reads(eq, 3, row.high).c_str(), got[0], got[1], got[2], got[3], got[4]);
            for (int i = 0; i < 5; ++i) CHECK(std::fabs(got[i] - row.at[i]) < 0.1);
        }
    }
    // MID FREQ moves the bell: +12 dB at 125 Hz, 354 Hz, 1 kHz, 2.8 kHz, 8 kHz, each at its own place.
    for (float where : {0.f, 0.25f, 0.5f, 0.75f, 1.f}) {
        const double hz = std::round(125.0 * std::pow(64.0, where));
        const double at = levelAt(*fresh(eq, 0.5f, 1.f, where, 0.5f), hz);
        SAY("eq       MID +12 at %s: %+.1f dB at %.0f Hz\n", reads(eq, 2, where).c_str(), at, hz);
        CHECK(std::fabs(at - 12.0) < 0.3);
    }
    CHECK(levelAt(*fresh(eq, 0.5f, 1.f, 0.f, 0.5f), 1000) < 3.0 && levelAt(*fresh(eq, 0.5f, 1.f, 1.f, 0.5f), 1000) < 3.0);
    // Every band its own sound: MID FREQ does something once the bell is up (testEveryEffect leaves it out).
    {
        Stereo a = pinInput(48000.f), b = a;
        through(*fresh(eq, 0.5f, 1.f, 0.f, 0.5f), a);
        through(*fresh(eq, 0.5f, 1.f, 1.f, 0.5f), b);
        CHECK(a.l != b.l);
    }
    // THE RULES. A click: asleep 0.04 s on, every band at +12 dB. Turned at once, end to end, under the 100 Hz sine
    // (+12 dB at its usual, the bell at 354 Hz): LOW turned down is the sine going from four times its size to a
    // quarter, setting off gently. With a plain Glide and the bands' numbers stepped once a tick, that read a
    // step of 8.1 and a corner of 790 (0.28: a click), then with the numbers slid but a plain Glide, a corner of 34.
    //              down: step  corner    up: step  corner
    //   LOW           1.03     2.20         1.00     1.00
    //   MID           0.99     1.44         1.00     1.00
    //   MID FREQ      1.00     1.00         1.02     1.20
    //   HIGH          1.00     1.00         1.00     1.01
    const float set[4] = {1.f, 1.f, 0.25f, 1.f}, other[4] = {0.f, 0.2f, 0.9f, 0.4f};
    tickCountsAsleep(eq, 0, 0.9f);
    const RulesSeen seen = holdsTheRules(eq, set, other, 2.0);
    SAY("eq       every band +12: the last sample that is not zero %.2f s after a click\n", seen.lastAfterClick);
    CHECK(seen.lastAfterClick < 0.1);
    const double was[4][4] = {{1.03, 2.20, 1.00, 1.00}, {0.99, 1.44, 1.00, 1.00}, {1.00, 1.00, 1.02, 1.20}, {1.00, 1.00, 1.00, 1.01}};
    for (int p = 0; p < 4; ++p) {
        CHECK(seen.stepDown[p] < 1.1 * was[p][0] && seen.cornerDown[p] < 1.1 * was[p][1]);
        CHECK(seen.stepUp[p] < 1.1 * was[p][2] && seen.cornerUp[p] < 1.1 * was[p][3]);
    }
}

// ---- FOLD, FUZZ: DRIVE's newer types; RING: CRUSH's --------------------------------------------------

// How rough a 100 Hz sine at half scale comes out with setting `p` held at `v` (the rest at their usual),
// in the sine's own steps, settled.
static double heldRough(EffectKind kind, int p, float v) {
    std::unique_ptr<Effect> e = fresh(kind);
    e->setParam(p, v);
    Stereo io(96000);
    io.l = io.r = sineOf(100.0, 0.5, 96000);
    through(*e, io);
    return largestJump(io.l, 48000, 96000) / sineStep(100.0, 0.5);
}
// EVERY SETTING SWEPT END TO END (sweepJump) IS NO ROUGHER THAN IT IS HELD STILL at the rougher end: these
// three make the sine rougher by design, so "as smooth as the sine" (testEveryEffect) is not the measure.
static void sweptNoRougherThanHeld(EffectKind kind) {
    const EffectInfo& info = effectInfo(kind);
    for (int p = 0; p < info.params; ++p) {
        const double swept = sweepJump(kind, p), held = std::fmax(heldRough(kind, p, 0.f), heldRough(kind, p, 1.f));
        SAY("swept    %-6s %-9s end to end %.2f; held still at the rougher end %.2f\n", info.name, info.paramNames[p], swept, held);
        CHECK(swept < 1.1 * held + 0.1);
    }
}
// The share of a sine's harmonics `from` to `to` (in what comes out, settled), in dB against all of it.
static double harmonicShare(Effect& effect, int hz, double amp, int from, int to) {
    const std::size_t n = 48000;
    Stereo io(2 * n);
    io.l = io.r = sineOf(hz, amp, 2 * n);
    effect.reset();
    through(effect, io);
    const float* out = io.l.data() + n;
    double all = 0.0, some = 0.0;
    for (int k = 1; k * hz < 24000; ++k) {
        const double a = partAt(out, n, static_cast<double>(k) * hz), e = 0.5 * a * a;
        all += e;
        if (k >= from && k <= to) some += e;
    }
    return 10.0 * std::log10(some / all + 1e-60);
}
// THE 2X STAGE'S LATENESS IS MATCHED AT MIX 50%: a 12 kHz sine, quiet enough to go through straight, comes out
// as loud as it went in (mixed with the plain sound as it came in, the two cancelled up there).
static double mixedAt12k(EffectKind kind, const float* p) {
    std::unique_ptr<Effect> e = fresh(kind, p[0], p[1], p[2], p[3]);
    return levelAt(*e, 12000, 0.05);
}

// A SETTING TURNED BY ITSELF GETS THERE: one that has run a second at its usual settings, then setting `p`
// turned to `v`, a second later comes out as one made with it (a 220 Hz sine at half scale, to 1e-4).
// `skip`: a setting that cannot be held to the sample so (RING's FREQ: the carrier is somewhere else in its turn).
static void turnedLands(EffectKind kind, int skip = -1, int skip2 = -1) {
    const EffectInfo& info = effectInfo(kind);
    for (int p = 0; p < info.params; ++p) {
        if (p == skip || p == skip2) continue;
        const float v = info.defaults[p] > 0.5f ? 0.1f : 0.9f;
        std::unique_ptr<Effect> turned = fresh(kind), made = fresh(kind);
        made->setParam(p, v);
        Stereo a(3 * 48000), b(3 * 48000);
        a.l = a.r = b.l = b.r = sineOf(220.0, 0.5, a.frames());
        through(*turned, a, 0, 48000);
        turned->setParam(p, v);
        through(*turned, a, 48000, a.frames());
        through(*made, b);
        double worst = 0.0, size = 0.0;
        for (std::size_t i = 2 * 48000 + 24000; i < a.frames(); ++i) {
            worst = std::fmax(worst, std::fmax(std::fabs(static_cast<double>(a.l[i]) - b.l[i]), std::fabs(static_cast<double>(a.r[i]) - b.r[i])));
            size = std::fmax(size, std::fabs(static_cast<double>(b.l[i])));
        }
        Stereo c(3 * 48000);
        c.l = c.r = sineOf(220.0, 0.5, c.frames());
        through(*fresh(kind), c);
        double moved = 0.0;
        for (std::size_t i = 2 * 48000 + 24000; i < c.frames(); ++i) moved = std::fmax(moved, std::fmax(std::fabs(static_cast<double>(c.l[i]) - b.l[i]), std::fabs(static_cast<double>(c.r[i]) - b.r[i])));
        SAY("lands    %-6s %-9s turned to %s: %.1e from one made so (which is %.1e from its usual)\n", info.name, info.paramNames[p], reads(kind, p, v).c_str(), worst, moved);
        CHECK(worst < 1e-4 * size + 1e-6 && moved > 1e-2);
    }
}

// MIX GLIDES, TAKING ABOUT 20 MS (kMixSettle) TO GET MOST OF THE WAY: a 220 Hz sine at half scale, MIX turned from
// 0 to full at once after a second. How far it has got (0 the plain sound, 1 all of the effect: what comes out
// laid against one left at each) in the first 3 ms after the turn, 60 to 80 ms after it, and 300 to 400 ms
// after it. `at`: the other settings.
struct MixGot {
    double early = 0.0, later = 0.0, late = 0.0;
};
static MixGot mixGlides(EffectKind kind, const float* at) {
    const int mix = mixOf(kind);
    float p[kEffectParams];
    for (int q = 0; q < kEffectParams; ++q) p[q] = at[q];
    Stereo ways[3];
    for (int way = 0; way < 3; ++way) { // 0 turned, 1 left at 0, 2 left at full
        p[mix] = way == 2 ? 1.f : 0.f;
        std::unique_ptr<Effect> e = fresh(kind, p[0], p[1], p[2], p[3]);
        ways[way] = Stereo(48000 + 19200);
        ways[way].l = ways[way].r = sineOf(220.0, 0.5, ways[way].frames());
        through(*e, ways[way], 0, 48000);
        if (way == 0) e->setParam(mix, 1.f);
        through(*e, ways[way], 48000, ways[way].frames());
    }
    const auto got = [&](std::size_t from, std::size_t to) {
        double along = 0.0, size = 0.0;
        for (std::size_t i = from; i < to; ++i) {
            const double d = static_cast<double>(ways[2].l[i]) - ways[1].l[i];
            along += (static_cast<double>(ways[0].l[i]) - ways[1].l[i]) * d;
            size += d * d;
        }
        return size > 0.0 ? along / size : 0.0;
    };
    MixGot g;
    g.early = got(48000, 48000 + 144);
    g.later = got(48000 + 2880, 48000 + 3840);
    g.late = got(48000 + 14400, 48000 + 19200);
    SAY("mix      %-6s MIX turned from 0 to full: %.3f of the way in the first 3 ms, %.4f at 60 to 80 ms, %.6f at 300 to 400 ms\n", effectInfo(kind).name, g.early, g.later, g.late);
    return g;
}

// A NOTE, THEN A FAINT STEADY OFFSET, IS NOTHING TOO SMALL TO HOLD (flush-to-zero off): 0.1 s of a 220 Hz sine at
// half scale (or a steady 0.5), then 1e-12 (or 3e-9) held for five seconds. Coming in, so it never sleeps: its
// filters ring down under the offset, past 1e-20, and are made exact zeros there (FOLD's TONE, FUZZ's two)
// or they would go on down past the smallest number a float holds. holdsTheRules' offset is too loud for that.
static bool faintAfterANote(EffectKind kind, const float* at) {
    bool clean = true;
    for (int way = 0; way < 2; ++way) {
        std::unique_ptr<Effect> e = fresh(kind, at[0], at[1], at[2], at[3]);
        Stereo io(5 * 48000);
        for (std::size_t i = 0; i < io.frames(); ++i)
            io.l[i] = io.r[i] = i < 4800 ? (way ? 0.5f : static_cast<float>(0.5 * std::sin(2.0 * kPi * 220.0 * static_cast<double>(i) / 48000.0))) : (way ? 3e-9f : 1e-12f);
        const TooSmall marks;
        through(*e, io);
        clean = clean && !marks.seen();
    }
    return clean;
}

// ---- FOLD ----

static float foldDrive(double push) { return static_cast<float>(std::log(push / 1.5) / std::log(8.0)); } // the DRIVE setting for a push

static void testFold() {
    const EffectKind fold = EffectKind::Fold;
    const EffectInfo& info = effectInfo(fold);
    CHECK(static_cast<int>(fold) == 18 && std::string(info.word) == "fold" && effectFromWord("fold") == fold && std::string(info.name) == "FOLD");
    CHECK(info.family == EffectFamily::Drive && effectBus(fold) == -1 && std::string(effectTypeName(fold)) == "FOLD" && info.params == 4);
    CHECK(std::string(info.paramNames[0]) == "DRIVE" && std::string(info.paramNames[1]) == "SYMMETRY" && std::string(info.paramNames[2]) == "TONE" && std::string(info.paramNames[3]) == "MIX");
    for (int i = 0; i < 4; ++i) CHECK(effectChoices(fold, i) == 0);
    CHECK(info.defaults[0] == 0.35f && info.defaults[1] == 0.5f && info.defaults[2] == 0.8f && info.defaults[3] == 1.f);
    CHECK(reads(fold, 0, 0.35f) == "35%" && reads(fold, 1, 0.5f) == "0%" && reads(fold, 1, 1.f) == "+100%" && reads(fold, 1, 0.f) == "-100%" && reads(fold, 1, 0.55f) == "+10%" && reads(fold, 1, 0.45f) == "-10%");
    // DRIVE and TONE are SATURATE's, so changing TYPE between them keeps both to the bit.
    CHECK(effectCarryFrom(EffectKind::Saturate, fold, 0) == 0 && effectCarryFrom(EffectKind::Saturate, fold, 2) == 2 && effectCarryFrom(EffectKind::Saturate, fold, 1) == -1);
    CHECK(effectCarryValue(EffectKind::Saturate, 0, fold, 0, 0.437f) == 0.437f && effectCarryValue(EffectKind::Saturate, 2, fold, 2, 0.613f) == 0.613f);

    // THE FOLDER BY ITSELF: a triangle with its top 30% rounded, flat where it turns.
    //   in    0     0.5    0.7    0.85     1      1.5    2      3       5
    //   out   0     0.5    0.7    0.8125  0.85   0.5    0     -0.85    0.85
    {
        const float in[] = {0.f, 0.5f, 0.7f, 0.85f, 1.f, 1.5f, 2.f, 3.f, 5.f};
        const float out[] = {0.f, 0.5f, 0.7f, 0.8125f, 0.85f, 0.5f, 0.f, -0.85f, 0.85f};
        for (int i = 0; i < 9; ++i) CHECK(std::fabs(fx::foldCurve(in[i]) - out[i]) < 1e-5f && std::fabs(fx::foldCurve(-in[i]) + out[i]) < 1e-5f);
        // No step and no corner anywhere: the slope either side of every point within a hair.
        double worst = 0.0;
        for (int i = -4000; i < 4000; ++i) {
            const double x = i / 1000.0, h = 1e-3;
            const double left = (fx::foldCurve(static_cast<float>(x)) - fx::foldCurve(static_cast<float>(x - h))) / h, right = (fx::foldCurve(static_cast<float>(x + h)) - fx::foldCurve(static_cast<float>(x))) / h;
            worst = std::fmax(worst, std::fabs(left - right));
        }
        CHECK(worst < 0.02);
        CHECK(fx::foldCurve(1e7f) == 0.f && fx::foldCurve(std::nanf("")) == 0.f);
    }
    // NOT SATURATE'S FOLD. At the same push, a 220 Hz sine at half scale: the share of its harmonics 10 to 40.
    //   push        2       3       4.5     6
    //   FOLD       -57.2   -45.9   -27.7   -25.6 dB
    //   SATURATE  -159.9  -122.8   -92.5   -69.0 dB (its FOLD)
    for (double push : {2.0, 3.0, 4.5, 6.0}) {
        std::unique_ptr<Effect> f = fresh(fold, foldDrive(push), 0.5f, 1.f, 1.f), sat = saturate(true, static_cast<float>((push - 1.0) / 5.0), 2, 1.f, 1.f);
        const double a = harmonicShare(*f, 220, 0.5, 10, 40), b = harmonicShare(*sat, 220, 0.5, 10, 40);
        SAY("fold     push %.1f: harmonics 10 to 40 are %.1f dB of it; SATURATE's FOLD %.1f dB\n", push, a, b);
        CHECK(a > b + 40.0 && a > -60.0);
    }
    // SYMMETRY: at 0 no even harmonics; off 0, the second comes in. A 220 Hz sine at half scale, DRIVE 60%.
    {
        Harmonics h[3];
        const float sym[3] = {0.5f, 0.75f, 1.f};
        for (int i = 0; i < 3; ++i) {
            std::unique_ptr<Effect> e = fresh(fold, 0.6f, sym[i], 1.f, 1.f);
            h[i] = harmonicsOf(*e, 220, 0.5);
            SAY("fold     SYMMETRY %s: 2nd %.1f dB, 3rd %.1f dB, 4th %.1f\n", reads(fold, 1, sym[i]).c_str(), h[i].part[2], h[i].part[3], h[i].part[4]);
        }
        CHECK(h[0].part[2] < -90.0 && h[0].part[4] < -90.0 && h[1].part[2] > -30.0 && h[2].part[2] > -30.0);
    }
    // AS LOUD AS IT WENT IN, the reference sine (half scale, 220 Hz), at every DRIVE and SYMMETRY.
    {
        double low = 1e9, high = -1e9;
        for (float d : {0.f, 0.25f, 0.5f, 0.75f, 1.f})
            for (float sy : {0.f, 0.5f, 1.f}) {
                std::unique_ptr<Effect> e = fresh(fold, d, sy, 1.f, 1.f);
                const double l = harmonicsOf(*e, 220, 0.5).level;
                low = std::fmin(low, l), high = std::fmax(high, l);
            }
        SAY("fold     the reference sine comes out between %+.2f and %+.2f dB at every DRIVE and SYMMETRY\n", low, high);
        CHECK(low > -1.0 && high < 0.5);
    }
    // ALIASING. A 4186 Hz sine at half scale, DRIVE 50%: what folds back under 19 kHz, against the strongest harmonic.
    {
        std::unique_ptr<Effect> e = fresh(fold, 0.5f, 0.5f, 1.f, 1.f);
        const Harmonics h = harmonicsOf(*e, 4186, 0.5);
        SAY("fold     4186 Hz at DRIVE 50%%: the strongest harmonic %.1f dB, the loudest fold-back under 19 kHz %.1f dB (at %.0f Hz)\n", h.strongest, h.aliasLow, h.aliasLowHz);
        CHECK(h.aliasLow < h.strongest - 40.0);
    }
    // ...AND AT FULL DRIVE, HIGH UP: averaged at twice the rate (since 2026-12-01), what folds back under 19 kHz
    // stays well under the harmonics. Bent plainly at twice the rate, as it was first, a 5 kHz note at full DRIVE
    // came out mostly as notes that were never played. The strongest harmonic, and the loudest fold-back, under it:
    //   at       averaged 2x (now)   4x (to 2026-12-01)   2x
    //   2.5 kHz   50 dB               54 dB                37 dB
    //   5 kHz     34 dB               34 dB                14 dB
    for (int hz : {2500, 5000}) {
        std::unique_ptr<Effect> e = fresh(fold, 1.f, 0.5f, 1.f, 1.f);
        const Harmonics h = harmonicsOf(*e, hz, 0.5);
        SAY("fold     %d Hz at full DRIVE: the strongest harmonic %.1f dB, the loudest fold-back under 19 kHz %.1f dB (at %.0f Hz)\n", hz, h.strongest, h.aliasLow, h.aliasLowHz);
        CHECK(h.aliasLow < h.strongest - (hz < 4000 ? 45.0 : 25.0));
    }
    // MIX 50% IS ALIGNED: 12 kHz at 0.05 goes straight through the folder.
    {
        const float half[4] = {0.f, 0.5f, 1.f, 0.5f}, full[4] = {0.f, 0.5f, 1.f, 1.f};
        const double a = mixedAt12k(fold, half), b = mixedAt12k(fold, full);
        const double between = dB(0.5 * (1.0 + std::pow(10.0, b / 20.0))); // the plain sound and the bent one added in step
        SAY("fold     12 kHz at 0.05, DRIVE 0: MIX 50%% %+.2f dB, MIX 100%% %+.2f dB (in step: %+.2f)\n", a, b, between);
        CHECK(std::fabs(a - between) < 0.1 && b > -1.6); // (averaged at twice the rate the bent sound is 1.35 dB down at 12 kHz; at four times plain, until 2026-12-01, 0.67)
    }
    sweptNoRougherThanHeld(fold);
    turnedLands(fold);
    {
        const float at[4] = {0.8f, 0.6f, 0.8f, 0.f};
        const MixGot g = mixGlides(fold, at);
        CHECK(g.early > 0.01 && g.early < 0.2 && g.later > 0.9 && g.later < 0.99 && std::fabs(g.late - 1.0) < 1e-5);
    }
    const float set[4] = {0.8f, 0.8f, 0.6f, 0.7f}, other[4] = {0.2f, 0.1f, 1.f, 1.f};
    tickCountsAsleep(fold, 0, 0.9f);
    for (float tone : {0.f, 1.f}) {
        const float at[4] = {0.8f, 0.5f, tone, 1.f};
        CHECK(faintAfterANote(fold, at));
    }
    const RulesSeen seen = holdsTheRules(fold, set, other, 3.0);
    SAY("fold     the last sample that is not zero %.2f s after a click\n", seen.lastAfterClick);
    CHECK(seen.lastAfterClick > 0.3 && seen.lastAfterClick < 2.0);
    for (int p = 0; p < 4; ++p) SAY("fold     turned at once %-9s down: step %.2f corner %.2f   up: step %.2f corner %.2f\n", info.paramNames[p], seen.stepDown[p], seen.cornerDown[p], seen.stepUp[p], seen.cornerUp[p]);
    // Each setting turned at once, end to end (down: step, corner; up: step, corner), against the steady sound:
    const double was[4][4] = {{1.00, 0.99, 1.00, 1.00}, {1.09, 1.11, 1.09, 1.10}, {1.00, 1.00, 1.00, 1.00}, {0.99, 0.96, 1.00, 1.00}};
    for (int p = 0; p < 4; ++p) {
        CHECK(seen.stepDown[p] < 1.1 * was[p][0] && seen.cornerDown[p] < 1.1 * was[p][1]);
        CHECK(seen.stepUp[p] < 1.1 * was[p][2] && seen.cornerUp[p] < 1.1 * was[p][3]);
    }
}

// ---- FUZZ ----

// THE FOLD-BACK OF A BRIGHT NOTE through a bend: a saw at `hz` (whole hertz) with every harmonic under `top`, about
// 0.3 at its peaks, through `kind` at `settings`, MIX as given. Everything that is not a harmonic of `hz` (more
// than 6 bins from every one), from 20 Hz to `below`, added up, against the harmonics added up over the same
// stretch, in dB. `loudest` gets the loudest single part of it, against the loudest harmonic.
static double foldedOf(EffectKind kind, const float* settings, int hz, double top, double below = 19000.0, double* loudest = nullptr) {
    const std::size_t frames = 24000 + 65536;
    std::vector<float> saw(frames, 0.f);
    for (int k = 1; k * hz < top; ++k) {
        const double w = 2.0 * kPi * k * hz / 48000.0, size = 0.3 / 1.85 / k;
        for (std::size_t i = 0; i < frames; ++i) saw[i] += static_cast<float>(size * std::sin(w * static_cast<double>(i)));
    }
    const std::vector<float> out = throughOne(kind, settings, saw);
    const std::vector<double> size = spectrumOf(out.data() + 24000, 65536);
    const double bin = 48000.0 / 65536.0;
    double harmonic = 0.0, rest = 0.0, strongest = 0.0, most = 0.0;
    for (std::size_t i = 0; i < size.size(); ++i) {
        const double f = static_cast<double>(i) * bin;
        if (f < 20.0 || f >= below) continue;
        const double k = std::floor(f / hz + 0.5), p = size[i] * size[i];
        if (k >= 1.0 && std::fabs(f - k * hz) <= 6.0 * bin) {
            harmonic += p, strongest = std::fmax(strongest, p);
        } else {
            rest += p, most = std::fmax(most, p);
        }
    }
    if (loudest) *loudest = 10.0 * std::log10(most / strongest);
    return 10.0 * std::log10(rest / harmonic);
}

static void testFuzz() {
    const EffectKind fuzz = EffectKind::Fuzz;
    const EffectInfo& info = effectInfo(fuzz);
    CHECK(static_cast<int>(fuzz) == 19 && std::string(info.word) == "fuzz" && effectFromWord("fuzz") == fuzz && std::string(info.name) == "FUZZ");
    CHECK(info.family == EffectFamily::Drive && effectBus(fuzz) == -1 && std::string(effectTypeName(fuzz)) == "FUZZ" && info.params == 4);
    CHECK(std::string(info.paramNames[0]) == "FUZZ" && std::string(info.paramNames[1]) == "TONE" && std::string(info.paramNames[2]) == "GATE" && std::string(info.paramNames[3]) == "MIX");
    for (int i = 0; i < 4; ++i) CHECK(effectChoices(fuzz, i) == 0);
    CHECK(info.defaults[0] == 0.7f && info.defaults[1] == 0.5f && info.defaults[2] == 0.2f && info.defaults[3] == 1.f);
    CHECK(reads(fuzz, 0, 0.7f) == "70%" && reads(fuzz, 2, 0.2f) == "20%");
    // From SATURATE, TONE and MIX are kept; FUZZ starts at its own 70%.
    CHECK(effectCarryFrom(EffectKind::Saturate, fuzz, 0) == -1 && effectCarryFrom(EffectKind::Saturate, fuzz, 1) == 2 && effectCarryFrom(EffectKind::Saturate, fuzz, 3) == 3);

    // THE CLIP BY ITSELF: the upper side to 1, the lower softer, to 0.6; nothing under the gate's step.
    {
        CHECK(fx::fuzzCurve(0.f, 0.f) == 0.f && fx::fuzzCurve(0.5f, 0.f) == 0.5f && fx::fuzzCurve(5.f, 0.f) == 1.f && fx::fuzzCurve(1.f, 0.f) == 0.9375f);
        CHECK(std::fabs(fx::fuzzCurve(-5.f, 0.f) + 0.6f) < 1e-6f && std::fabs(fx::fuzzCurve(-0.3f, 0.f) + 0.2784f) < 1e-4f && std::fabs(fx::fuzzCurve(-0.01f, 0.f) + 0.01f) < 1e-4f);
        CHECK(fx::fuzzCurve(0.5f, 1.f) == 0.f && fx::fuzzCurve(-0.99f, 1.f) == 0.f && fx::fuzzCurve(1.5f, 1.f) == 0.5f && fx::fuzzCurve(std::nanf(""), 0.f) == 0.f);
    }
    // ITS AREA (2026-11-25: what the clip's average is worked from): nothing inside the gate's step, above 0 past it on
    // either side, and its slope is the clip everywhere (the gate's step, the bend to the flat top, soft's flat end,
    // at three gates), with no step where one piece meets the next.
    {
        double worstSlope = 0.0, worstJoin = 0.0;
        for (float gate : {0.f, 0.4f, 2.f}) {
            for (int i = -4000; i <= 4000; ++i) {
                const double x = 0.001 * i + 0.0003, h = 1e-6;
                const double slope = (fx::fuzzCurveArea(x + h, gate) - fx::fuzzCurveArea(x - h, gate)) / (2.0 * h);
                worstSlope = std::fmax(worstSlope, std::fabs(slope - fx::fuzzCurve(static_cast<float>(x), gate)));
            }
            for (double join : {0.75 + gate, 1.25 + gate, -(gate + 3.0 * 0.6)})
                worstJoin = std::fmax(worstJoin, std::fabs(fx::fuzzCurveArea(join + 1e-9, gate) - fx::fuzzCurveArea(join - 1e-9, gate)));
        }
        SAY("fuzz     its area: the slope at most %.1e from the clip, a join at most %.1e apart\n", worstSlope, worstJoin);
        CHECK(worstSlope < 1e-5 && worstJoin < 1e-8);
        CHECK(fx::fuzzCurveArea(0.0, 0.f) == 0.0 && fx::fuzzCurveArea(0.39, 0.4f) == 0.0 && fx::fuzzCurveArea(-0.39, 0.4f) == 0.0);
        CHECK(fx::fuzzCurveArea(0.5, 0.f) == 0.125 && fx::fuzzCurveArea(-0.5, 0.f) > 0.1 && fx::fuzzCurveArea(-0.5, 0.f) < 0.125);
    }
    // THE SIDE BY ITSELF (bend.hpp's BendSide). Its average on curves whose averages are known: u squared, whose
    // average from w to u is (u^3 - w^3) / 3 (u - w). Far apart it is that (0.01 apart the curve at the middle is
    // 8e-6 off); nearer than kBendNear, the curve at the middle (at the end it is 3e-5 off). A curve turned between
    // two points (u + s, s turned from 0 to 1) is averaged on the new one: on two curves it came to 1002, not 2.
    {
        struct Square {
            float push = 1.f, level = 1.f, shape = 0.f;
            float at(float u) const { return u * u; }
            double area(double u) const { return u * u * u / 3.0; }
        };
        struct Moved {
            float push = 1.f, level = 1.f, shape = 0.f;
            float at(float u) const { return u + shape; }
            double area(double u) const { return 0.5 * u * u + shape * u; }
        };
        const auto exact = [](double w, double u) { return (u * u * u - w * w * w) / (3.0 * (u - w)); };
        fx::Shaper side;
        side.reset();
        const Square square;
        const float far = 0.51f, nearer = 0.51f + 5e-5f;
        const double middle = 0.5 * (static_cast<double>(far) + nearer);
        CHECK(std::fabs(side.average(0, square, 0.5f) - 1.0 / 12.0) < 1e-6);
        CHECK(std::fabs(side.average(0, square, far) - exact(0.5f, far)) < 1e-6);
        CHECK(std::fabs(side.average(0, square, nearer) - middle * middle) < 1e-6);
        CHECK(std::fabs(side.average(1, square, 0.5f) - 1.0 / 12.0) < 1e-6); // the other side's own memory
        fx::Shaper turned;
        turned.reset();
        Moved moved;
        CHECK(std::fabs(turned.average(0, moved, 1.f) - 0.5) < 1e-6);
        moved.shape = 1.f;
        CHECK(std::fabs(turned.average(0, moved, 1.001f) - (1.0 + 0.5 * (1.0 + static_cast<double>(1.001f)))) < 1e-3);
        // A sample's points at once (averages, as bend() uses it) is the same arithmetic as one at a time.
        fx::Shaper one, all;
        one.reset(), all.reset();
        float pts[4] = {0.3f, -0.2f, 0.31f, 0.9f}, each[4];
        for (int i = 0; i < 4; ++i) each[i] = one.average(i & 1, square, pts[i]);
        all.averages(square, pts);
        for (int i = 0; i < 4; ++i) CHECK(std::fabs(pts[i] - each[i]) < 1e-6f);
    }
    // THE PLAIN SOUND SKIPPED AND MADE AGAIN (MIX 100% at rest, bend.hpp's warmPlain): a side that only held the
    // sound for a second and was then warmed gives the same plain sound as one that worked it out all along (to the bit, today).
    {
        fx::Shaper always, skipped;
        always.reset(), skipped.reset();
        const std::vector<float> in = sineOf(3000.0, 0.5, 72000);
        float a = 0.f, b = 0.f, other = 0.f, worst = 0.f;
        for (std::size_t i = 0; i < 48000; ++i) always.plain(in[i], -in[i], a, other), skipped.plain(0.3f * in[i], 0.f, b, other); // (its memory before: another sound)
        for (std::size_t i = 0; i < 24000; ++i) always.plain(in[i], -in[i], a, other), skipped.hold(in[i], -in[i]);
        skipped.warmPlain();
        for (std::size_t i = 0; i < 4800; ++i) {
            always.plain(in[i], -in[i], a, other), skipped.plain(in[i], -in[i], b, other);
            worst = std::fmax(worst, std::fabs(a - b));
        }
        SAY("fuzz     the plain sound warmed from 128 samples: at most %.1e from one worked out all along\n", worst);
        CHECK(worst < 1e-7f); // (0 today; from 64 samples it was 2.7e-6)
    }
    // ...AND ITS PLAIN SOUND IN STEP: a straight line through the side, against its plain sound, a 12 kHz sine. The
    // average of a straight line is its middle, half a sample late at twice the rate and 0.69 dB down there (a
    // cosine); the plain sound is as late (Thiran's all-pass: 0.9 degrees apart at 12 kHz) and as loud as it came.
    // (With no half sample its plain sound is 22.5 degrees early here; with the all-pass's number at 0.5, a third of a
    // sample late, 7.5.)
    {
        struct Line {
            float push = 1.f, level = 1.f, shape = 0.f;
            float at(float u) const { return u; }
            double area(double u) const { return 0.5 * u * u; }
        };
        fx::Shaper side;
        side.reset();
        const Line line;
        const float keep = fx::dcKeep(48000.f);
        const std::vector<float> in = sineOf(12000.0, 0.5, 9600);
        std::vector<float> bent(in.size()), plain(in.size());
        for (std::size_t i = 0; i < in.size(); ++i) {
            float other = 0.f;
            side.bend(in[i], -in[i], line, keep, bent[i], other);
            side.plain(in[i], -in[i], plain[i], other);
        }
        const auto at12k = [](const std::vector<float>& v, double& phase) { // 12 kHz is a quarter of the rate: whole cycles
            double re = 0.0, im = 0.0;
            for (std::size_t i = 4800; i < v.size(); ++i) re += v[i] * std::cos(0.5 * kPi * static_cast<double>(i)), im += v[i] * std::sin(0.5 * kPi * static_cast<double>(i));
            phase = std::atan2(im, re) * 180.0 / kPi;
            return dB(2.0 * std::sqrt(re * re + im * im) / 4800.0 / 0.5);
        };
        double bentPhase = 0.0, plainPhase = 0.0;
        const double bentDb = at12k(bent, bentPhase), plainDb = at12k(plain, plainPhase);
        double apart = bentPhase - plainPhase;
        apart -= 360.0 * std::floor(apart / 360.0 + 0.5);
        SAY("fuzz     the side, a straight line at 12 kHz: averaged %+.2f dB, the plain sound %+.3f dB, %.2f degrees apart\n", bentDb, plainDb, apart);
        CHECK(std::fabs(bentDb + 0.69) < 0.05 && std::fabs(plainDb) < 0.02 && std::fabs(apart) < 1.5);
    }
    // LOPSIDED, SO EVEN HARMONICS; NEARLY SQUARE. A 220 Hz sine at half scale, TONE in the middle, against the 1st:
    //   FUZZ     2nd     3rd     5th
    //   0%     -20.0   -26.7   -57.5    hardly fuzzed
    //   35%    -31.6   -13.1   -19.2
    //   70%    -46.3   -12.8   -18.1    nearly square: the lopsided sides both flat, so the 2nd fades
    //   100%   -58.9   -12.8   -18.1
    {
        for (float f : {0.f, 0.35f, 0.7f, 1.f}) {
            const Harmonics h = harmonicsOf(*fresh(fuzz, f, 0.5f, 0.f, 1.f), 220, 0.5);
            SAY("fuzz     FUZZ %s: 2nd %.1f, 3rd %.1f, 5th %.1f dB against the 1st (%.1f); level %+.2f dB\n", reads(fuzz, 0, f).c_str(), h.part[2] - h.part[1], h.part[3] - h.part[1], h.part[5] - h.part[1], h.part[1], h.level);
        }
        const Harmonics low = harmonicsOf(*fresh(fuzz, 0.35f, 0.5f, 0.f, 1.f), 220, 0.5), h = harmonicsOf(*fresh(fuzz, 0.7f, 0.5f, 0.f, 1.f), 220, 0.5);
        CHECK(low.part[2] - low.part[1] > -35.0 && h.part[2] - h.part[1] > -50.0 && h.part[3] - h.part[1] > -14.0 && h.part[5] - h.part[1] > -20.0);
    }
    // THE FOLD-BACK (aliasing: overtones too high for the sample rate folding back down between the harmonics as
    // notes never played, which do not follow a glide or vibrato). A saw, about 0.3 at its peaks, through FUZZ at
    // its usual settings (FUZZ 70%, TONE 50%, GATE 20%): everything that is not a harmonic, under 19 kHz, against
    // the harmonics. "Bent" is the clip itself at twice the rate (0.883 to 2026-11-25), "averaged" the clip's
    // average between one point and the next (bend.hpp's BendSide, 2026-11-25):
    //                                           bent    averaged
    //   887 Hz, harmonics under 20 kHz         -27.8    -46.6     (the scratch model, before TONE: -30.6, -49.7;
    //   223 Hz                                 -37.4    -56.1      at four times the rate it was -39.3)
    //   443 Hz                                 -32.5    -51.3
    //   1777 Hz                                -25.8    -44.7
    //   887 Hz at FUZZ 35% / 100%           -32.5 / -25.6   -50.1 / -44.1
    //   887 Hz, every harmonic to 24 kHz       -26.1    -33.5
    // A saw with every harmonic to 24 kHz gains less: its harmonics over 19.2 kHz come out of the way up
    // (halfband.hpp) as images between 24 and 28.8 kHz only partly taken out, and the clip mixes those with the
    // note's own harmonics down between them (the loudest, 10746 Hz, is 48 kHz less 42 x 887). No average of the
    // clip reaches that: only less of the input over 19.2 kHz would.
    {
        const float usual[4] = {0.7f, 0.5f, 0.2f, 1.f}, low[4] = {0.35f, 0.5f, 0.2f, 1.f}, most[4] = {1.f, 0.5f, 0.2f, 1.f};
        double loudest = 0.0;
        const double folded = foldedOf(fuzz, usual, 887, 20000.0, 19000.0, &loudest), full = foldedOf(fuzz, usual, 887, 24000.0);
        const double under12k = foldedOf(fuzz, usual, 887, 20000.0, 12000.0); // -30.1 with the old 2x clip, -52.7 now
        SAY("fuzz     an 887 Hz saw (harmonics under 20 kHz) at its usual settings: the fold-back under 19 kHz %.1f dB (the loudest part %.1f), under 12 kHz %.1f dB\n", folded, loudest, under12k);
        double each[3];
        const int notes[3] = {223, 443, 1777};
        for (int n = 0; n < 3; ++n) {
            each[n] = foldedOf(fuzz, usual, notes[n], 20000.0);
            SAY("fuzz     a %d Hz saw at its usual settings: the fold-back under 19 kHz %.1f dB\n", notes[n], each[n]);
        }
        const double atLow = foldedOf(fuzz, low, 887, 20000.0), atMost = foldedOf(fuzz, most, 887, 20000.0);
        SAY("fuzz     an 887 Hz saw at FUZZ 35%%: %.1f dB, at FUZZ 100%%: %.1f dB; with every harmonic to 24 kHz, at its usual settings: %.1f dB\n", atLow, atMost, full);
        CHECK(folded < -44.0 && under12k < -50.0 && each[0] < -53.0 && each[1] < -48.0 && each[2] < -42.0 && atLow < -47.0 && atMost < -41.0 && full < -31.0);
    }
    // THE LOUDNESS IS HELD: the reference sine (0.18, 220 Hz) comes out about as loud as it went in at any FUZZ
    // from 35% (GATE off, TONE in the middle: its making up is for squares A1 to A7, not this one alone).
    {
        double low = 1e9, high = -1e9;
        for (float f : {0.35f, 0.5f, 0.75f, 1.f}) {
            const double l = harmonicsOf(*fresh(fuzz, f, 0.5f, 0.f, 1.f), 220, 0.18).level;
            low = std::fmin(low, l), high = std::fmax(high, l);
        }
        SAY("fuzz     the reference sine (0.18) comes out between %+.2f and %+.2f dB at FUZZ 35%% to 100%%, TONE 50%%\n", low, high);
        CHECK(low > -2.0 && high < 1.0);
    }
    // GATE ONLY TAKES AWAY. A sine at half scale, every FUZZ, GATE 50% against GATE off: never louder. (The level
    // was once evened out with the gate in it: a reference only just past the step was made up as much as four
    // times over, and FUZZ 25% at GATE 50% came out 12 dB over its neighbours.)
    {
        double most = -1e9;
        for (int k = 0; k <= 20; ++k) {
            const float f = k / 20.f;
            most = std::fmax(most, harmonicsOf(*fresh(fuzz, f, 0.5f, 0.5f, 1.f), 220, 0.5).level - harmonicsOf(*fresh(fuzz, f, 0.5f, 0.f, 1.f), 220, 0.5).level);
        }
        SAY("fuzz     GATE 50%% against GATE off, a half-scale sine, every FUZZ: at most %+.2f dB\n", most);
        CHECK(most < 0.1);
    }
    // ACROSS THE KEYBOARD (a 0.3 sine, FUZZ 70%, GATE 20%): TONE's making up is averaged over squares A1 to A7, so no
    // note comes out louder than it went in, nor anywhere near full scale. Worked out for a 220 Hz square alone,
    // TONE full gave A7 +14 dB and peaks of 2.2. TONE is a tone control all the same: at either end a note far
    // from 1 kHz loses up to 20 dB, as a pedal's does.
    //   TONE       A1     A2     A3     A4     A5     A6     A7   (dB, RMS out against in)
    //   0%       -1.8   -2.0   -2.6   -4.1   -7.2  -12.1  -17.7
    //   50%      -3.2   -3.4   -4.0   -5.4   -7.0   -5.9   -4.5
    //   100%    -20.0  -15.3  -11.1   -7.5   -4.1   -1.6   -0.4   (DRIVE at its usual: +2.5 to +3.5 on all)
    // (Before the clip's average, 2026-11-25: TONE 50% A6 -5.8, A7 -4.4; TONE 100% A6 -1.5, A7 -0.3.)
    {
        double loudest = -1e9, middleLow = 1e9, middleHigh = -1e9;
        float peak = 0.f;
        for (float t : {0.f, 0.5f, 1.f}) {
            for (int octave = 0; octave < 7; ++octave) {
                const double hz = 55.0 * (1 << octave);
                std::unique_ptr<Effect> e = fresh(fuzz, 0.7f, t, 0.2f, 1.f);
                Stereo io(96000);
                io.l = io.r = sineOf(hz, 0.3, io.frames());
                through(*e, io);
                const double l = dB(rmsOf(io.l, 48000) / (0.3 * std::sqrt(0.5)));
                peak = std::fmax(peak, peakOf(std::vector<float>(io.l.begin() + 48000, io.l.end())));
                loudest = std::fmax(loudest, l);
                if (t == 0.5f) middleLow = std::fmin(middleLow, l), middleHigh = std::fmax(middleHigh, l);
                SAY("fuzz     TONE %3.0f%%, a 0.3 sine at %4.0f Hz: %+.1f dB\n", t * 100.0, hz, l);
            }
        }
        SAY("fuzz     across the keyboard: the loudest %+.1f dB, the highest peak %.2f; TONE 50%% from %+.1f to %+.1f dB\n", loudest, peak, middleLow, middleHigh);
        CHECK(loudest < 1.0 && peak < 0.6f && middleHigh - middleLow < 5.0);
    }
    // QUIET OR LOUD, AT ITS USUAL SETTINGS: never 10 dB louder than DRIVE at its usual (the family's first), and never
    // much quieter. A fuzz brings everything to about one level (a sine at 0.18 comes out as it went in), so it is
    // louder than DRIVE on quiet sound and quieter on loud. Matched at half scale it was 17 dB over DRIVE on a
    // 0.02 sine. RMS out against in, 220 Hz:
    //   sine      0.01   0.02   0.05   0.1    0.25   0.5    0.9    noise (0.15 across)
    //   DRIVE     +4.4   +4.4   +4.3   +4.1   +2.9    0.0   -3.9   -1.4   (since 2026-12-01: a half-scale sine held level;
    //                                                                       +5.6 +5.6 +5.5 +5.3 +4.1 +1.2 -2.7 -0.1 before)
    //   FUZZ      +7.2  +14.5  +10.8   +5.3   -2.5   -8.4  -13.5   -1.9
    {
        double over = -1e9, under = 1e9;
        const auto gain = [&](EffectKind kind, const std::vector<float>& in) {
            std::unique_ptr<Effect> e = fresh(kind);
            Stereo io(in.size());
            io.l = io.r = in;
            through(*e, io);
            return dB(rmsOf(io.l, in.size() / 2) / rmsOf(in, in.size() / 2));
        };
        std::vector<std::vector<float>> ins;
        for (double amp : {0.01, 0.02, 0.05, 0.1, 0.25, 0.5, 0.9}) ins.push_back(sineOf(220.0, amp, 96000));
        Noise noise(77u);
        std::vector<float> loose(96000);
        for (float& v : loose) v = 0.26f * noise.next(); // 0.15 across
        ins.push_back(loose);
        for (const std::vector<float>& in : ins) {
            const double d = gain(EffectKind::Drive, in), f = gain(fuzz, in);
            SAY("fuzz     at their usual settings, %.3f across in: DRIVE %+.1f dB, FUZZ %+.1f dB\n", rmsOf(in), d, f);
            over = std::fmax(over, f - d), under = std::fmin(under, f - d);
        }
        SAY("fuzz     against DRIVE: at most %+.1f dB, at least %+.1f dB\n", over, under);
        CHECK(over < 10.5 && under > -12.0); // (+10.1 since DRIVE holds a sine level, 2026-12-01: +8.9 before)
    }
    // TONE: a scoop in the middle. Sines too quiet to clip (0.02 at FUZZ 0), through each TONE (made up for a
    // fuzzed note, so a quiet sine comes out louder at the ends):
    //   TONE    100 Hz   1 kHz   3 kHz   8 kHz
    //   0%      +3.2    -2.5   -10.8   -19.1 (-18.8)
    //   50%     +1.7    -3.0    +0.1    +0.9 (+0.2, +1.2)
    //   100%   -18.2    +0.2    +4.3    +4.9 (+4.4, +5.2)
    // (In brackets, before the clip's average, 2026-11-25: the average's cosine takes 0.3 dB off 8 kHz.)
    {
        for (float t : {0.f, 0.5f, 1.f}) {
            double l[4];
            const double hz[4] = {100, 1000, 3000, 8000};
            for (int i = 0; i < 4; ++i) l[i] = levelAt(*fresh(fuzz, 0.f, t, 0.f, 1.f), hz[i], 0.02);
            SAY("fuzz     TONE %3.0f%%: %+.1f %+.1f %+.1f %+.1f dB at 100, 1k, 3k, 8k\n", t * 100.0, l[0], l[1], l[2], l[3]);
        }
        const auto at = [&](float t, double hz) { return levelAt(*fresh(fuzz, 0.f, t, 0.f, 1.f), hz, 0.02); };
        CHECK(at(0.f, 100) > at(0.f, 8000) + 15.0 && at(1.f, 8000) > at(1.f, 100) + 15.0);
        CHECK(at(0.5f, 1000) < at(0.5f, 100) - 3.0 && at(0.5f, 1000) < at(0.5f, 8000) - 3.0);
    }
    // THE GATE: a 220 Hz note dying away over two seconds (from half scale, 40 dB a second). Where the last
    // sound louder than 60 dB under the start comes out, with the gate off and at 50% and full.
    {
        double last[3];
        const float gate[3] = {0.f, 0.5f, 1.f};
        for (int g = 0; g < 3; ++g) {
            std::unique_ptr<Effect> e = fresh(fuzz, 0.7f, 0.5f, gate[g], 1.f);
            Stereo io(3 * 48000);
            for (std::size_t i = 0; i < 2 * 48000; ++i) io.l[i] = io.r[i] = static_cast<float>(0.5 * std::sin(2.0 * kPi * 220.0 * i / 48000.0) * std::pow(10.0, -2.0 * i / 48000.0));
            through(*e, io);
            last[g] = 0.0;
            for (std::size_t i = 0; i < io.frames(); ++i)
                if (std::fabs(io.l[i]) > 5e-4f) last[g] = i / 48000.0;
            SAY("fuzz     a dying note, GATE %s: the last sound over -60 dB at %.2f s\n", reads(fuzz, 2, gate[g]).c_str(), last[g]);
        }
        CHECK(last[0] > 1.9 && last[1] < last[0] - 0.3 && last[2] < last[1] - 0.1);
    }
    // MIX 50% IS ALIGNED (TONE full: the high-pass, nearly flat at 12 kHz).
    {
        const float half[4] = {0.f, 1.f, 0.f, 0.5f}, full[4] = {0.f, 1.f, 0.f, 1.f};
        const double a = mixedAt12k(fuzz, half), b = mixedAt12k(fuzz, full);
        const double aligned = dB(0.5 * (1.0 + std::pow(10.0, b / 20.0))); // the two added as they are, in step
        SAY("fuzz     12 kHz at 0.05, FUZZ 0, TONE full: MIX 50%% %+.2f dB (in step: %+.2f), MIX 100%% %+.2f dB\n", a, aligned, b);
        // (0.01 dB apart before the average, 0.02 since. The average is half a sample late at twice the rate: the
        // plain sound as it was, a quarter of a sample early, is 0.16 dB out at 12 kHz; the plain sound averaged as
        // the bent one is in step but 0.69 dB quieter there, which "in step" above does not allow for: 0.26 out.)
        CHECK(std::fabs(a - aligned) < 0.06);
    }
    // NOTHING TOO SMALL TO HOLD AT GATE 0 (flush-to-zero off). holdsTheRules turns GATE to 50%, where the step keeps
    // small sound from the clip; at GATE 0 the clip's lower side squared it, and before 2026-11-25 a click, a click in
    // sound too small to hold, and noise and then silence each made a number too small for a float, at every FUZZ.
    for (float f : {0.f, 0.7f, 1.f})
        for (float mix : {0.5f, 1.f})
            for (int what = 0; what < 3; ++what) {
                std::unique_ptr<Effect> e = fresh(fuzz, f, 0.5f, 0.f, mix);
                Stereo io(3 * 48000);
                Noise noise(5u);
                for (std::size_t i = 0; i < io.frames(); ++i) {
                    if (what == 1) io.l[i] = 1e-39f, io.r[i] = -1e-39f;
                    if (what == 2 && i < 24000) io.l[i] = 0.5f * noise.next(), io.r[i] = -io.l[i];
                }
                if (what < 2) io.l[0] = io.r[0] = 0.5f;
                const TooSmall marks;
                through(*e, io);
                CHECK(!marks.seen());
            }
    // RESET IS FRESH: reset() in the middle of a loud note (the engine does it on a stop), and it plays on as one fresh
    // from the box does, to the bit: the side's last point is forgotten with the rest.
    {
        std::unique_ptr<Effect> used = fresh(fuzz, 0.7f, 0.5f, 0.f, 0.6f), box = fresh(fuzz, 0.7f, 0.5f, 0.f, 0.6f);
        Stereo before(4800), a(4800), b(4800);
        before.l = before.r = sineOf(220.0, 0.5, 4800);
        through(*used, before);
        used->reset();
        a.l = a.r = b.l = b.r = sineOf(330.0, 0.4, 4800);
        through(*used, a);
        through(*box, b);
        CHECK(a.l == b.l && a.r == b.r && rmsOf(a.l) > 0.01);
    }
    sweptNoRougherThanHeld(fuzz);
    turnedLands(fuzz);
    {
        const float at[4] = {0.7f, 0.5f, 0.2f, 0.f};
        const MixGot g = mixGlides(fuzz, at);
        CHECK(g.early > 0.01 && g.early < 0.2 && g.later > 0.9 && g.later < 0.99 && std::fabs(g.late - 1.0) < 1e-5);
    }
    const float set[4] = {0.9f, 0.3f, 0.5f, 0.7f}, other[4] = {0.2f, 0.9f, 0.f, 1.f};
    tickCountsAsleep(fuzz, 0, 0.2f);
    for (float tone : {0.f, 0.5f, 1.f}) {
        const float at[4] = {0.7f, tone, 0.f, 1.f};
        CHECK(faintAfterANote(fuzz, at));
    }
    const RulesSeen seen = holdsTheRules(fuzz, set, other, 3.0);
    SAY("fuzz     the last sample that is not zero %.2f s after a click\n", seen.lastAfterClick);
    CHECK(seen.lastAfterClick > 0.3 && seen.lastAfterClick < 2.0);
    for (int p = 0; p < 4; ++p) SAY("fuzz     turned at once %-9s down: step %.2f corner %.2f   up: step %.2f corner %.2f\n", info.paramNames[p], seen.stepDown[p], seen.cornerDown[p], seen.stepUp[p], seen.cornerUp[p]);
    // Each setting turned at once, end to end (down: step, corner; up: step, corner), against the steady sound:
    const double was[4][4] = {{0.85, 1.00, 1.09, 1.09}, {1.02, 1.00, 1.03, 1.00}, {1.00, 1.00, 1.00, 1.00}, {1.00, 0.99, 1.00, 1.00}};
    for (int p = 0; p < 4; ++p) {
        CHECK(seen.stepDown[p] < 1.1 * was[p][0] && seen.cornerDown[p] < 1.1 * was[p][1]);
        CHECK(seen.stepUp[p] < 1.1 * was[p][2] && seen.cornerUp[p] < 1.1 * was[p][3]);
    }
}

// ---- RING ----

static float ringFreq(double hz) { return static_cast<float>(std::log(hz) / std::log(4000.0)); } // the FREQ setting for a pitch
static const float kRingWave[3] = {1.f / 6.f, 0.5f, 5.f / 6.f};                                  // SINE, TRIANGLE, SQUARE

static void testRing() {
    const EffectKind ring = EffectKind::Ring;
    const EffectInfo& info = effectInfo(ring);
    CHECK(static_cast<int>(ring) == 20 && std::string(info.word) == "ring" && effectFromWord("ring") == ring && std::string(info.name) == "RING");
    CHECK(info.family == EffectFamily::Crush && effectBus(ring) == -1 && std::string(effectTypeName(ring)) == "RING" && info.params == 4);
    CHECK(std::string(info.paramNames[0]) == "FREQ" && std::string(info.paramNames[1]) == "WAVE" && std::string(info.paramNames[2]) == "SPREAD" && std::string(info.paramNames[3]) == "MIX");
    CHECK(effectChoices(ring, 0) == 0 && effectChoices(ring, 1) == 3 && effectChoices(ring, 2) == 0 && effectChoices(ring, 3) == 0);
    CHECK(info.defaults[0] == 0.7f && info.defaults[1] == 0.f && info.defaults[2] == 0.f && info.defaults[3] == 1.f);
    CHECK(reads(ring, 0, 0.f) == "1.0 HZ" && reads(ring, 0, 1.f) == "4.0 KHZ" && reads(ring, 0, 0.5f) == "63 HZ" && reads(ring, 0, 0.7f) == "332 HZ" && reads(ring, 0, 0.25f) == "8.0 HZ");
    CHECK(reads(ring, 1, kRingWave[0]) == "SINE" && reads(ring, 1, kRingWave[1]) == "TRIANGLE" && reads(ring, 1, kRingWave[2]) == "SQUARE" && reads(ring, 2, 0.5f) == "50%");
    for (int k = 0; k <= 20; ++k) CHECK(reads(ring, 0, k / 20.f).size() <= 8);
    CHECK(effectCarryFrom(EffectKind::Crush, ring, 3) == 2 && effectCarryFrom(EffectKind::Crush, ring, 0) == -1); // CRUSH's MIX is kept

    // THE CARRIER: never past 1 either way, at any place and any pitch (a square at 0.49999997 of its turn read
    // 2 once: 0.49999997 + 0.5 is a whole turn in a float); the sine is a sine, the triangle a triangle.
    {
        float most = 0.f;
        for (float dt : {4000.f / 48000.f, 333.f / 48000.f, 1.f / 48000.f})
            for (int w = 0; w < 3; ++w) {
                for (int i = 0; i < 100000; ++i) most = std::fmax(most, std::fabs(fx::ringCarrier(w, i / 100000.f, dt)));
                for (float at : {0.f, 0.49999997f, 0.5f, 0.99999994f}) most = std::fmax(most, std::fabs(fx::ringCarrier(w, at, dt)));
            }
        CHECK(most <= 1.0001f);
        float worst = 0.f;
        for (int i = 0; i < 1000; ++i) worst = std::fmax(worst, std::fabs(fx::ringCarrier(0, i / 1000.f, 0.01f) - static_cast<float>(std::sin(2.0 * kPi * i / 1000.0))));
        CHECK(worst < 1e-5f && fx::ringCarrier(1, 0.25f, 0.01f) == 1.f && fx::ringCarrier(1, 0.75f, 0.01f) == -1.f && fx::ringCarrier(1, 0.5f, 0.01f) == 0.f);
        CHECK(fx::ringCarrier(2, 0.25f, 0.01f) == 1.f && fx::ringCarrier(2, 0.75f, 0.01f) == -1.f && fx::ringCarrier(2, 0.f, 0.01f) == 0.f && fx::ringCarrier(2, 0.5f, 0.01f) == 0.f);
    }
    // TWO NEW NOTES, THE OLD ONE GONE: a 1 kHz sine at half scale, a 300 Hz SINE: 700 and 1300 Hz at a quarter
    // each, nothing at 1 kHz. SQUARE: 4/pi as much at 700 and 1300, a third of that at 100 and 1900.
    {
        const auto parts = [&](int wave, float mix, double* at, int count, const double* hz) {
            std::unique_ptr<Effect> e = fresh(ring, ringFreq(300.0), kRingWave[wave], 0.f, mix);
            Stereo io(96000);
            io.l = io.r = sineOf(1000.0, 0.5, 96000);
            through(*e, io);
            for (int i = 0; i < count; ++i) at[i] = partAt(io.l.data() + 48000, 48000, hz[i]);
        };
        const double hz[5] = {700, 1300, 1000, 100, 1900};
        double sine[5], square[5], half[5];
        parts(0, 1.f, sine, 5, hz);
        parts(2, 1.f, square, 5, hz);
        parts(0, 0.5f, half, 5, hz);
        SAY("ring     1 kHz by 300 Hz: SINE %.3f %.3f at 700 and 1300, %.5f at 1 kHz; SQUARE %.3f %.3f, %.3f %.3f at 100 and 1900; MIX 50%% %.3f at 1 kHz, %.3f at 700\n",
            sine[0], sine[1], sine[2], square[0], square[1], square[3], square[4], half[2], half[0]);
        CHECK(std::fabs(sine[0] - 0.25) < 0.002 && std::fabs(sine[1] - 0.25) < 0.002 && sine[2] < 1e-3 && sine[3] < 1e-3);
        CHECK(std::fabs(square[0] - 0.25 * 4.0 / kPi) < 0.005 && std::fabs(square[1] - 0.25 * 4.0 / kPi) < 0.005 && std::fabs(square[3] - 0.25 * 4.0 / kPi / 3.0) < 0.01);
        CHECK(std::fabs(half[2] - 0.25) < 0.002 && std::fabs(half[0] - 0.125) < 0.002);
    }
    // WHAT FOLDS BACK, the carrier by itself (a steady 0.5 in) at 2.9 kHz: everything that is not one of its
    // harmonics, against all of it. SQUARE is smoothed at its jumps (polyBLEP); TRIANGLE is plain.
    {
        double rest[3];
        for (int w = 0; w < 3; ++w) {
            std::unique_ptr<Effect> e = fresh(ring, ringFreq(2900.0), kRingWave[w], 0.f, 1.f);
            Stereo io(96000);
            io.l.assign(96000, 0.5f);
            io.r = io.l;
            through(*e, io);
            const float* out = io.l.data() + 48000;
            double all = 0.0, harmonic = 0.0;
            for (std::size_t i = 0; i < 48000; ++i) all += static_cast<double>(out[i]) * out[i];
            all /= 48000.0;
            const double hz = std::pow(4000.0, static_cast<double>(ringFreq(2900.0)));
            for (int k = 1; k * hz < 24000.0; ++k) {
                const double a = partAt(out, 48000, k * hz);
                harmonic += 0.5 * a * a;
            }
            rest[w] = 10.0 * std::log10(std::fmax(all - harmonic, 1e-30) / all);
        }
        SAY("ring     a 2.9 kHz carrier: what is not its own harmonics is %.1f dB (SINE), %.1f dB (TRIANGLE), %.1f dB (SQUARE)\n", rest[0], rest[1], rest[2]);
        CHECK(rest[0] < -60.0 && rest[1] < -35.0 && rest[2] < -20.0);
    }
    // SPREAD: the right side's carrier a quarter turn behind at full. At 2 Hz the right is the left an eighth
    // of a second later (a 1 kHz sine: whole cycles); at 0 they are the same.
    {
        for (float spread : {0.f, 1.f}) {
            std::unique_ptr<Effect> e = fresh(ring, ringFreq(2.0), kRingWave[0], spread, 1.f);
            Stereo io(96000);
            io.l = io.r = sineOf(1000.0, 0.5, 96000);
            through(*e, io);
            const std::size_t lag = spread > 0.f ? 6000 : 0;
            double worst = 0.0;
            for (std::size_t i = 12000; i < 96000; ++i) worst = std::fmax(worst, std::fabs(static_cast<double>(io.r[i]) - io.l[i - lag]));
            SAY("ring     SPREAD %s at 2 Hz: the right is the left %zu samples later, to %.1e\n", reads(ring, 2, spread).c_str(), lag, worst);
            CHECK(worst < 2e-3);
            if (spread > 0.f) CHECK(largestJump(io.l) < 0.1f && alike(io.l, io.r, 12000, 96000) < 0.1);
        }
    }
    // IT STARTS AT THE CARRIER'S TOP, AND AGAIN AFTER SLEEP (four seconds of nothing): a click comes through
    // whole, every time.
    {
        std::unique_ptr<Effect> e = fresh(ring);
        for (int time = 0; time < 3; ++time) {
            const Stereo a = clickBoth(*e, 4.1, 0.8f, -0.5f);
            CHECK(std::fabs(a.l[0] - 0.8f) < 1e-5f && std::fabs(a.r[0] + 0.5f) < 1e-5f);
        }
    }
    // ...BUT ONLY AFTER FOUR SECONDS: hits closer than that meet the carrier where it has got to, as they would with
    // sound between them. At 1 Hz (it starts at its top), a click 3.9 s after another meets it 0.9 of a turn on
    // (0.809 of the way up, 0.818 as the carrier's steps add up in a float); 4.1 s after, at its top again.
    {
        for (double gap : {3.9, 4.1}) {
            std::unique_ptr<Effect> e = fresh(ring, 0.f);
            clickBoth(*e, gap, 0.8f, 0.8f);
            const Stereo a = clickBoth(*e, 0.01, 0.8f, 0.8f);
            SAY("ring     1 Hz, a click %.1f s after another: the carrier reads %.3f\n", gap, a.l[0] / 0.8f);
            CHECK(gap < 4.0 ? std::fabs(a.l[0] / 0.8f - std::sin(2.0 * kPi * 0.15)) < 0.02 : std::fabs(a.l[0] / 0.8f - 1.f) < 1e-5f);
        }
    }
    // HITS WITH DIGITAL SILENCE BETWEEN THEM SOUND AS HITS WITH SOUND TOO FAINT TO HEAR BETWEEN THEM. Sixteen hits a
    // quarter of a second apart (10 ms of 1 kHz at half scale), a 1 Hz SINE: once with exact zeros between, once
    // with noise 120 dB down. It slept after a third of a millisecond of zeros at first, so every hit met the
    // carrier at its top (each came out whole, and SPREAD's right side was near silent on every one), while
    // with the noise they went whole, nothing, whole, nothing... and swung from side to side.
    {
        for (float spread : {0.f, 1.f}) {
            Stereo ways[2];
            for (int way = 0; way < 2; ++way) {
                std::unique_ptr<Effect> e = fresh(ring, 0.f, kRingWave[0], spread, 1.f);
                ways[way] = Stereo(16 * 12000);
                Noise noise(9u);
                for (std::size_t i = 0; i < ways[way].frames(); ++i) {
                    const std::size_t in = i % 12000;
                    const float v = in < 480 ? static_cast<float>(0.5 * std::sin(2.0 * kPi * 1000.0 * static_cast<double>(in) / 48000.0)) : (way ? 1e-6f * noise.next() : 0.f);
                    ways[way].l[i] = ways[way].r[i] = v;
                }
                through(*e, ways[way]);
            }
            double apart = 0.0, least = 1e9, most = 0.0, rightMost = 0.0;
            for (std::size_t i = 0; i < ways[0].frames(); ++i) apart = std::fmax(apart, std::fmax(std::fabs(static_cast<double>(ways[0].l[i]) - ways[1].l[i]), std::fabs(static_cast<double>(ways[0].r[i]) - ways[1].r[i])));
            for (int hit = 0; hit < 16; ++hit) {
                const std::size_t from = static_cast<std::size_t>(hit) * 12000;
                float l = 0.f, r = 0.f;
                for (std::size_t i = from; i < from + 480; ++i) l = std::fmax(l, std::fabs(ways[0].l[i])), r = std::fmax(r, std::fabs(ways[0].r[i]));
                least = std::fmin(least, l / 0.5), most = std::fmax(most, l / 0.5), rightMost = std::fmax(rightMost, r / 0.5);
            }
            SAY("ring     SPREAD %s, hits 0.25 s apart at 1 Hz: zeros between or noise 120 dB down %.1e apart; each hit from %.2f to %.2f of what went in, the right at most %.2f\n",
                reads(ring, 2, spread).c_str(), apart, least, most, rightMost);
            CHECK(apart < 1e-5 && least < 0.1 && most > 0.95);
            if (spread > 0.f) CHECK(rightMost > 0.9);
        }
    }
    // A CHANGE OF WAVE fades in 10 ms, one fade at a time, the last asked for winning: SINE, then TRIANGLE and
    // SQUARE 2 ms apart, comes out after 30 ms as SQUARE from the start does (a steady 0.5 in: the carrier).
    {
        std::unique_ptr<Effect> changed = fresh(ring, 0.5f, kRingWave[0]), square = fresh(ring, 0.5f, kRingWave[2]);
        Stereo a(4800), b(4800);
        a.l.assign(4800, 0.5f), a.r = a.l, b.l = a.l, b.r = a.l;
        through(*changed, a, 0, 960);
        changed->setParam(1, kRingWave[1]);
        through(*changed, a, 960, 1056);
        changed->setParam(1, kRingWave[2]);
        through(*changed, a, 1056, 4800);
        through(*square, b);
        CHECK(std::vector<float>(a.l.begin() + 2600, a.l.end()) == std::vector<float>(b.l.begin() + 2600, b.l.end()) && a.l[1200] != b.l[1200]);
        CHECK(largestJump(a.l, 900, 2600) < 1.05f * largestJump(b.l, 2600, 4800)); // (a square jumps by itself)
    }
    // ...and a fade is never cut short by the next change, nor left out: SINE to TRIANGLE, and 2 ms later back to
    // SINE, at 50 Hz (a steady 0.5 in) is as smooth as the carrier itself all through (cut, it jumped by a sixth
    // of full scale), and is SINE again, to the bit, once both fades are over. The turns land where the two waves
    // are far apart (a fifth of a turn: 0.95 and 0.8), so a change made at once jumps 23 times the carrier's own
    // step. (At 960 samples they landed on the top and the bottom, where SINE and TRIANGLE meet, and a WAVE
    // that did not fade at all passed.)
    {
        std::unique_ptr<Effect> changed = fresh(ring, ringFreq(50.0), kRingWave[0]), sine = fresh(ring, ringFreq(50.0), kRingWave[0]);
        Stereo a(4800), b(4800);
        a.l.assign(4800, 0.5f), a.r = a.l, b.l = a.l, b.r = a.l;
        through(*changed, a, 0, 900);
        changed->setParam(1, kRingWave[1]);
        through(*changed, a, 900, 1056);
        changed->setParam(1, kRingWave[0]);
        through(*changed, a, 1056, 4800);
        through(*sine, b);
        const float smooth = largestJump(b.l);
        SAY("ring     SINE to TRIANGLE and straight back: the largest step %.4f, the carrier's own %.4f\n", largestJump(a.l), smooth);
        CHECK(largestJump(a.l) < 1.2f * smooth && std::vector<float>(a.l.begin() + 2600, a.l.end()) == std::vector<float>(b.l.begin() + 2600, b.l.end()) && a.l[1200] != b.l[1200]);
    }
    // FULL-SCALE NOISE: never past full scale.
    {
        float loudest = 0.f;
        for (int w = 0; w < 3; ++w) {
            std::unique_ptr<Effect> e = fresh(ring, 1.f, kRingWave[w], 1.f, 1.f);
            Stereo io(96000);
            Noise noise(3u);
            for (std::size_t i = 0; i < io.frames(); ++i) io.l[i] = io.r[i] = noise.next();
            through(*e, io);
            loudest = std::fmax(loudest, std::fmax(peakOf(io.l), peakOf(io.r)));
        }
        CHECK(loudest <= 1.0001f);
    }
    sweptNoRougherThanHeld(ring);
    turnedLands(ring, 0);
    {
        const float at[4] = {0.7f, kRingWave[0], 0.f, 0.f};
        const MixGot g = mixGlides(ring, at);
        CHECK(g.early > 0.01 && g.early < 0.2 && g.later > 0.9 && g.later < 0.99 && std::fabs(g.late - 1.0) < 1e-5);
    }
    // ...and FREQ, by what it makes: turned by itself from 332 Hz to 300 Hz, a 1 kHz sine comes out at 700 and 1300.
    {
        std::unique_ptr<Effect> e = fresh(ring);
        Stereo io(3 * 48000);
        io.l = io.r = sineOf(1000.0, 0.5, io.frames());
        through(*e, io, 0, 24000);
        e->setParam(0, ringFreq(300.0));
        through(*e, io, 24000, io.frames());
        CHECK(std::fabs(partAt(io.l.data() + 96000, 48000, 700.0) - 0.25) < 0.003 && partAt(io.l.data() + 96000, 48000, 668.0) < 0.01);
    }
    const float set[4] = {0.6f, kRingWave[2], 0.5f, 0.6f}, other[4] = {0.2f, kRingWave[1], 1.f, 1.f};
    tickCountsAsleep(ring, 0, 0.2f);
    const RulesSeen seen = holdsTheRules(ring, set, other, 4.5); // it sleeps four seconds after the last sound
    SAY("ring     the last sample that is not zero %.4f s after a click\n", seen.lastAfterClick);
    CHECK(seen.lastAfterClick < 0.001);
    for (int p = 0; p < 4; ++p) SAY("ring     turned at once %-9s down: step %.2f corner %.2f   up: step %.2f corner %.2f\n", info.paramNames[p], seen.stepDown[p], seen.cornerDown[p], seen.stepUp[p], seen.cornerUp[p]);
    // Each setting turned at once, end to end (down: step, corner; up: step, corner), against the steady sound:
    const double was[4][4] = {{0.96, 1.06, 1.01, 1.02}, {0.74, 0.76, 1.00, 1.00}, {1.00, 1.00, 1.00, 1.00}, {0.86, 0.89, 1.00, 1.00}};
    for (int p = 0; p < 4; ++p) {
        CHECK(seen.stepDown[p] < 1.1 * was[p][0] && seen.cornerDown[p] < 1.1 * was[p][1]);
        CHECK(seen.stepUp[p] < 1.1 * was[p][2] && seen.cornerUp[p] < 1.1 * was[p][3]);
    }
}

// ---- CROSS ----

namespace warps {
extern const float lut_bipolar_fold[]; // the module's fold table, copied (third_party/eurorack/warps): testCross's sums
}

static float crossNote(int note) { return (static_cast<float>(note) + 0.5f) / 49.f; } // PITCH for a note, 0 (C2) to 48 (C6); 33 is A4
static float crossPlace(double place) { return static_cast<float>(place / 5.0); }       // ALGORITHM at a place, 0 BLEND to 5 COMPARE

// WHAT FOLDS BACK in a sound whose parts are all on a 220 Hz grid: what is off it under 18 kHz, against all of it,
// in dB. (A Hann window over 4800 samples, its bins 10 Hz apart: a part on the grid touches its own bin and the
// two beside it, and nothing else.)
static double offGrid220(const float* x) {
    const int n = 4800;
    std::vector<double> w(n), cosOf(n), sinOf(n);
    for (int i = 0; i < n; ++i) {
        w[i] = x[i] * (0.5 - 0.5 * std::cos(2.0 * kPi * i / n));
        cosOf[i] = std::cos(2.0 * kPi * i / n), sinOf[i] = std::sin(2.0 * kPi * i / n);
    }
    double on = 0.0, off = 0.0;
    for (int k = 1; k <= 1800; ++k) {
        double re = 0.0, im = 0.0;
        for (int i = 0, at = 0; i < n; ++i, at = (at + k) % n) re += w[i] * cosOf[at], im += w[i] * sinOf[at];
        const int d = k % 22;
        (d <= 1 || d == 21 ? on : off) += re * re + im * im;
    }
    return 10.0 * std::log10(off / on + 1e-30);
}

static void testCross() {
    const EffectKind cross = EffectKind::Cross;
    const EffectInfo& info = effectInfo(cross);
    // Its row: a TYPE of CRUSH beside RING; PITCH 49 notes (C2 to C6), the rest amounts.
    CHECK(static_cast<int>(cross) == 39 && std::string(info.word) == "cross" && effectFromWord("cross") == cross && std::string(info.name) == "CROSS");
    CHECK(info.family == EffectFamily::Crush && effectBus(cross) == -1 && std::string(effectTypeName(cross)) == "CROSS" && info.params == 4);
    CHECK(std::string(info.paramNames[0]) == "PITCH" && std::string(info.paramNames[1]) == "ALGORITHM" && std::string(info.paramNames[2]) == "TIMBRE" && std::string(info.paramNames[3]) == "MIX");
    CHECK(effectChoices(cross, 0) == 49 && effectChoices(cross, 1) == 0 && effectChoices(cross, 2) == 0 && effectChoices(cross, 3) == 0);
    CHECK(info.defaults[0] == crossNote(24) && info.defaults[1] == 0.4f && info.defaults[2] == 0.5f && info.defaults[3] == 1.f);
    CHECK(effectPlace(cross) == effectPlace(EffectKind::Ring) + 1);
    // How it reads: a note; ALGORITHM a name, or the first letters of the two it is between and how far (VOWEL's
    // way; spelt out, FOLD-DIODE 41% was 121 wide on a dial of 88). Each name its own first letter.
    CHECK(reads(cross, 0, 0.f) == "C2" && reads(cross, 0, 1.f) == "C6" && reads(cross, 0, crossNote(24)) == "C4" && reads(cross, 0, crossNote(33)) == "A4" && reads(cross, 0, crossNote(1)) == "C#2");
    CHECK(reads(cross, 1, 0.f) == "BLEND" && reads(cross, 1, 0.2f) == "FOLD" && reads(cross, 1, 0.4f) == "DIODE" && reads(cross, 1, 0.6f) == "RING" && reads(cross, 1, 0.8f) == "GLITCH" && reads(cross, 1, 1.f) == "COMPARE");
    CHECK(reads(cross, 1, crossPlace(1.5)) == "F-D 50%" && reads(cross, 1, crossPlace(0.25)) == "B-F 25%" && reads(cross, 1, crossPlace(3.4)) == "R-G 40%" && reads(cross, 1, crossPlace(4.5)) == "G-C 50%");
    CHECK(reads(cross, 1, crossPlace(4.999)) == "COMPARE" && reads(cross, 1, crossPlace(2.004)) == "DIODE" && reads(cross, 1, crossPlace(2.996)) == "RING");
    CHECK(reads(cross, 2, 0.27f) == "27%" && reads(cross, 3, 0.5f) == "50%");
    // TYPE from RING or CRUSH keeps MIX, nothing else.
    CHECK(effectCarryFrom(EffectKind::Ring, cross, 3) == 3 && effectCarryFrom(EffectKind::Crush, cross, 3) == 2 && effectCarryFrom(EffectKind::Ring, cross, 0) == -1 && effectCarryFrom(EffectKind::Ring, cross, 1) == -1);

    // THE TONE, IN TUNE: BLEND at TIMBRE 0 is all tone (a 1 kHz sine in, none of it out). Where it is strongest, in
    // cents from the note.
    {
        double worst = 0.0;
        for (int note : {0, 33, 48}) {
            std::unique_ptr<Effect> e = fresh(cross, crossNote(note), 0.f, 0.f, 1.f);
            Stereo io(2 * 48000);
            io.l = io.r = sineOf(1000.0, 0.5, io.frames());
            through(*e, io);
            const std::vector<float> out(io.l.begin() + 48000, io.l.end());
            const double want = 440.0 * std::pow(2.0, (note + 36 - 69) / 12.0), off = cents(ringsAt(out, want), want);
            const double tone = partAt(out.data(), 48000, want), sound = partAt(out.data(), 48000, 1000.0);
            SAY("cross    %-3s BLEND, TIMBRE 0: the tone %+.1f cents from %.1f Hz, %.3f of full scale; the 1 kHz sound in it %.1e\n", reads(cross, 0, crossNote(note)).c_str(), off, want, tone, sound);
            worst = std::fmax(worst, std::fabs(off));
            if (note == 33) CHECK(tone > 0.3 && tone < 0.55 && sound < 1e-3 * tone);
        }
        CHECK(worst < 1.0);
    }
    // RING: the sound and the tone multiplied: 1 kHz by A4 is 560 and 1440 Hz, alike, and neither of the two.
    {
        std::unique_ptr<Effect> e = fresh(cross, crossNote(33), 0.6f, 0.f, 1.f);
        Stereo io(2 * 48000);
        io.l = io.r = sineOf(1000.0, 0.5, io.frames());
        through(*e, io);
        const float* out = io.l.data() + 48000;
        const double low = partAt(out, 48000, 560.0), high = partAt(out, 48000, 1440.0), sound = partAt(out, 48000, 1000.0), tone = partAt(out, 48000, 440.0);
        SAY("cross    RING, 1 kHz by A4: %.3f at 560 Hz, %.3f at 1440, %.1e at 1 kHz, %.1e at 440\n", low, high, sound, tone);
        CHECK(low > 0.2 && std::fabs(low - high) < 0.05 * low && sound < 1e-3 * low && tone < 1e-3 * low);
    }
    // BLEND at TIMBRE full is the sound itself, as loud as it came, and MIX 50% puts it beside itself in step (no
    // comb: the plain sound and the joined one are mixed at four times the rate, before the way down).
    {
        const float half[4] = {crossNote(24), 0.f, 1.f, 0.5f}, full[4] = {crossNote(24), 0.f, 1.f, 1.f};
        const double a = mixedAt12k(cross, half), b = mixedAt12k(cross, full);
        std::unique_ptr<Effect> e = fresh(cross, full[0], full[1], full[2], full[3]);
        const double low = levelAt(*e, 1000.0, 0.05);
        const double between = dB(0.5 * (1.0 + std::pow(10.0, b / 20.0)));
        SAY("cross    BLEND, TIMBRE full: 1 kHz %+.2f dB, 12 kHz %+.2f dB; MIX 50%% at 12 kHz %+.2f dB (in step: %+.2f)\n", low, b, a, between);
        CHECK(std::fabs(low) < 0.1 && std::fabs(b) < 0.3 && std::fabs(a - between) < 0.05);
    }
    // SUM FOR SUM, THE MODULE'S: each of the six joins written again here from the module's own code
    // (warps/dsp/modulator.cc, XmodAlgorithm; its fold table, copied), against CROSS's (crossJoined, the same sums the
    // effect works with, before the way up and down). What comes out is the join times the loudness table's number:
    // one number for every sound and tone at one setting, so the two are held to that (to 1e-4), whatever the table.
    {
        const auto softLimit = [](double x) { return x * (27.0 + x * x) / (27.0 + 9.0 * x * x); };
        const auto diode = [](double x) {
            const double over = std::fabs(x) - 0.667, on = over > 0.0 ? 2.0 * over : 0.0;
            return std::copysign(0.04324765822726063 * on * on, x);
        };
        const auto fold = [](double sum) { // (the module reads its table from the middle, its whole part toward 0)
            const double at = sum * (2048.0 / (2.25 * 1.02));
            const int i = static_cast<int>(at);
            const float* t = warps::lut_bipolar_fold + 2048;
            return t[i] + (t[i + 1] - t[i]) * (at - i);
        };
        const auto to16 = [](double x) { return static_cast<int>(std::fmin(std::fmax(std::trunc(x * 32768.0), -32768.0), 32767.0)); };
        const auto module = [&](int a, double m, double c, double p) {
            switch (a) {
            case 0: {
                const double t = std::fmin(std::fmax(1.04 * p - 0.02, 0.0), 1.0) * kPi / 2.0;
                return (m * std::sin(t) + c * std::cos(t)) / std::sqrt(2.0);
            }
            case 1: return fold((m + c + m * c / 4.0) * (0.02 + p));
            case 2: return softLimit((diode(m + 2.0 * c) + diode(m - 2.0 * c)) * (4.0 + 24.0 * p));
            case 3: {
                const double ring = 4.0 * m * c * (1.0 + 8.0 * p);
                return ring / (1.0 + std::fabs(ring));
            }
            case 4: {
                const double crossed = (to16(m) ^ to16(c)) / 32768.0, sum = (m + c) * 0.7;
                return sum + (crossed - sum) * p;
            }
            default: {
                const double x = p * 2.995;
                const int step = static_cast<int>(x);
                const bool louder = std::fabs(m) > std::fabs(c);
                const double rules[4] = {std::fmin(m, c), c > 0.05 ? c : m, louder ? m : c, louder ? std::fabs(m) : -std::fabs(c)};
                return rules[step] + (rules[step + 1] - rules[step]) * (x - step);
            }
            }
        };
        double worst = 0.0;
        int tried = 0;
        for (double place : {0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 0.5, 1.5, 2.25, 3.7, 4.5})
            for (float timbre : {0.f, 0.3f, 0.7f, 1.f}) {
                const float s[4] = {crossNote(24), crossPlace(place), timbre, 1.f};
                const double p = timbre * (1.0 + (place / 8.0) * (timbre - 1.0)); // TIMBRE as the module bends it
                const int first = std::min(static_cast<int>(place), 4);
                const double part = place - first;
                double gain = 0.0;
                for (double sound : {-0.6, -0.23, 0.11, 0.37, 0.52})
                    for (double tone : {-0.9, -0.4, 0.05, 0.6, 1.0}) {
                        const double m = static_cast<float>(sound), c = 0.5f * static_cast<float>(tone); // the module's carrier at its own oscillator's level
                        const double want = module(first, m, c, p) + (module(first + 1, m, c, p) - module(first, m, c, p)) * part;
                        const double got = crossJoined(s, static_cast<float>(sound), static_cast<float>(tone));
                        if (std::fabs(want) < 0.02 || std::fabs(got) > 0.99) continue; // (nothing to divide by; held to full scale)
                        if (gain == 0.0) gain = got / want;
                        worst = std::fmax(worst, std::fabs(got / want - gain) / gain);
                        ++tried;
                    }
            }
        SAY("cross    the six joins against the module's, written again: %d points, the most apart %.1e\n", tried, worst);
        CHECK(worst < 1e-4 && tried > 500); // (1.2e-5 today; FOLD's table read between its points the plain way was 2.6e-2 apart)
        // Under its line DIODE lets nothing through (both diodes off), and a sound with no tone is nothing.
        const float diodes[4] = {crossNote(24), crossPlace(2.0), 0.5f, 1.f};
        CHECK(crossJoined(diodes, 0.4f, 0.25f) == 0.f && crossJoined(diodes, -0.4f, -0.25f) == 0.f && crossJoined(diodes, 0.f, 0.9f) == 0.f && crossJoined(diodes, 0.4f, 0.3f) != 0.f);
    }
    // PITCH GLIDES (Gentle's two glides of 30 ms, kPitchSettle, COMB's and RESONATOR's): BLEND at TIMBRE 0 (all tone),
    // turned from C2 to C6 at once. The tone's zero crossings in the 10 ms after the turn, and 200 to 210 ms after,
    // against C6's own 21. (Today 2, 6 at 50 ms, 15 at 100 ms, 21 at 200 ms.)
    {
        std::unique_ptr<Effect> e = fresh(cross, crossNote(0), 0.f, 0.f, 1.f);
        Stereo io(48000);
        io.l = io.r = sineOf(1000.0, 0.5, io.frames());
        through(*e, io, 0, 24000);
        e->setParam(0, crossNote(48));
        through(*e, io, 24000, io.frames());
        const auto crossings = [&](std::size_t from, std::size_t to) {
            int n = 0;
            for (std::size_t i = from + 1; i < to; ++i) n += (io.l[i - 1] < 0.f) != (io.l[i] < 0.f) ? 1 : 0;
            return n;
        };
        const int early = crossings(24000, 24480), late = crossings(24000 + 9600, 24000 + 10080);
        SAY("cross    PITCH turned from C2 to C6 at once: %d zero crossings in the first 10 ms, %d at 200 to 210 ms (C6: 21)\n", early, late);
        CHECK(early < 13 && std::abs(late - 21) <= 1);
    }
    // TIMBRE AND ALGORITHM GLIDE (Gentle's two glides of 12 ms, kSettle): at BLEND, TIMBRE 0 (all tone), a 1 kHz sine at
    // half scale in; TIMBRE turned at once to full (all sound), and ALGORITHM to FOLD. Snapped, one would give way to
    // the other between one sample and the next; glided, no step is much over the steadier one's own. (ALGORITHM to
    // COMPARE passes DIODE and GLITCH, rougher than either end: testEveryEffect has that sweep.)
    // And how much of what it was is still there 1 to 5 ms after the turn (what comes out laid against one left as it
    // was): glided, most; snapped, none (the TICK's slide alone spreads a jump over a third of a millisecond).
    for (int p : {2, 1}) {
        std::unique_ptr<Effect> e = fresh(cross, crossNote(33), 0.f, 0.f, 1.f), held = fresh(cross, crossNote(33), 0.f, 0.f, 1.f);
        Stereo io(48000), was(48000);
        io.l = io.r = was.l = was.r = sineOf(1000.0, 0.5, io.frames());
        through(*e, io, 0, 24000);
        e->setParam(p, p == 2 ? 1.f : 0.2f);
        through(*e, io, 24000, io.frames());
        through(*held, was);
        const double before = largestJump(io.l, 12000, 24000), after = largestJump(io.l, 36000, 48000), turning = largestJump(io.l, 23999, 26400);
        double along = 0.0, size = 0.0;
        for (std::size_t i = 24000 + 48; i < 24000 + 240; ++i) along += static_cast<double>(io.l[i]) * was.l[i], size += static_cast<double>(was.l[i]) * was.l[i];
        along /= size;
        SAY("cross    %s turned at once from BLEND, TIMBRE 0: the largest step %.3f, held still before %.3f and after %.3f; 1 to 5 ms on, %.2f of it as it was\n", info.paramNames[p], turning, before, after, along);
        CHECK(turning < 1.3 * std::fmax(before, after) && along > 0.6);
    }
    // UNDER -40 DB A SOUND IS NOT BROUGHT ALL THE WAY UP (kFloor: as if at -40 dB, then the module's gate turns it down):
    // RING (TIMBRE 0) at -50 dB in is joined more gently than at -6 dB. Its third-order part (3 kHz less A4, 2560 Hz)
    // against the first (560 Hz), in dB: today -18.7 and -25.9 (brought all the way up, the two would be alike).
    {
        double share[2];
        for (int q = 0; q < 2; ++q) {
            std::unique_ptr<Effect> e = fresh(cross, crossNote(33), 0.6f, 0.f, 1.f);
            Stereo io(2 * 48000);
            io.l = io.r = sineOf(1000.0, q ? 0.00316 : 0.5, io.frames());
            through(*e, io);
            share[q] = dB(partAt(io.l.data() + 48000, 48000, 2560.0) / partAt(io.l.data() + 48000, 48000, 560.0));
        }
        SAY("cross    RING, 2560 Hz against 560 Hz: %.1f dB at -6 dB in, %.1f dB at -50 dB in\n", share[0], share[1]);
        CHECK(share[1] < share[0] - 5.0);
    }
    // AS LOUD AS IT CAME. (1) At the level table's own points (kLevelDb: noise at -15 dB, PITCH C4, MIX full), out
    // against in. Under --measure it prints what to add to each of the table's numbers (remake it so if a sum
    // changes: cross.cpp).
    const auto louder = [&](float place, float timbre, bool sine, double amp, int note = 24) {
        std::unique_ptr<Effect> e = fresh(cross, crossNote(note), place, timbre, 1.f);
        Stereo io(72000);
        Noise noise(7u);
        for (std::size_t i = 0; i < io.frames(); ++i)
            io.l[i] = io.r[i] = static_cast<float>(sine ? amp * 1.41421356 * std::sin(2.0 * kPi * 220.0 * static_cast<double>(i) / 48000.0) : amp * 1.7320508 * noise.next());
        const std::vector<float> in = io.l;
        through(*e, io);
        return dB(rmsOf(io.l, 24000) / rmsOf(in, 24000));
    };
    {
        double worst = 0.0;
        for (int r = 0; r <= 10; ++r) {
            SAY("cross    level table row %2d, add:", r);
            for (int c = 0; c <= 8; ++c) {
                const double d = louder(static_cast<float>(r) / 10.f, static_cast<float>(c) / 8.f, false, 0.178);
                SAY(" %+.1f", -d);
                worst = std::fmax(worst, std::fabs(d));
            }
            SAY("\n");
        }
        SAY("cross    noise at -15 dB, at the table's points: within %.2f dB of how loud it came\n", worst);
        CHECK(worst < 0.2); // (0.08 today)
    }
    // (2) Between the points, and at three levels in (-26, -15 and -6 dB), noise and a 220 Hz sine.
    {
        for (int sine = 0; sine < 2; ++sine)
            for (double amp : {0.05, 0.178, 0.5}) {
                double low = 1e9, high = -1e9;
                for (int r = 1; r < 20; r += 2)
                    for (int c = 1; c < 16; c += 2) {
                        const double d = louder(static_cast<float>(r) / 20.f, static_cast<float>(c) / 16.f, sine != 0, amp);
                        low = std::fmin(low, d), high = std::fmax(high, d);
                    }
                SAY("cross    %s at %.0f dB, between the table's points: out %+.1f to %+.1f dB\n", sine ? "a 220 Hz sine" : "noise", dB(amp), low, high);
                CHECK(sine ? low > -2.5 && high < 3.5 : low > -2.0 && high < 2.0); // (today noise -1.4 to +1.1, the sine -1.6 to +2.6, at each level)
            }
    }
    // WHAT FOLDS BACK: a 1100 Hz sine at -6 dB, the tone A4, everything it should make on a 220 Hz grid. Worked out
    // at the plain rate (crossJoined, the picture's sums, sample by sample) FOLD's fold-back is 40 dB louder.
    {
        // At most, TIMBRE 50% and 100% (today BLEND -89 and -145 dB, FOLD -55 and -54, DIODE -84 and -83, RING -82 and
        // -74, GLITCH -32 and -29, COMPARE -43 and -31; at the plain rate FOLD -14 and -12, GLITCH -20 and -17).
        const double was[6][2] = {{-84, -140}, {-50, -49}, {-79, -78}, {-77, -69}, {-28, -25}, {-38, -27}};
        for (int a = 0; a < 6; ++a)
            for (int t = 0; t < 2; ++t) {
                const float s[4] = {crossNote(33), crossPlace(a), t ? 1.f : 0.5f, 1.f};
                std::unique_ptr<Effect> e = fresh(cross, s[0], s[1], s[2], s[3]);
                Stereo io(48000);
                io.l = io.r = sineOf(1100.0, 0.5, io.frames());
                through(*e, io);
                std::vector<float> plain(48000);
                for (std::size_t i = 0; i < plain.size(); ++i)
                    plain[i] = crossJoined(s, static_cast<float>(0.7 * std::sin(2.0 * kPi * 1100.0 * i / 48000.0)), static_cast<float>(std::sin(2.0 * kPi * 440.0 * i / 48000.0)));
                const double folded = offGrid220(io.l.data() + 24000), once = offGrid220(plain.data() + 24000);
                SAY("cross    %-7s TIMBRE %3.0f%%: folded back %+6.1f dB (at the plain rate %+6.1f)\n", reads(cross, 1, s[1]).c_str(), s[2] * 100.0, folded, once);
                CHECK(folded < was[a][t]);
                if (a == 1) CHECK(folded < once - 30.0);
            }
    }
    // SILENCE IN, SILENCE OUT, AND THE TONE DIES WITH THE SOUND: BLEND at TIMBRE 0 (all tone), half a second of
    // noise, then nothing. The module's level falls in about a tenth of a second (its square: the tone, at the
    // level it was, in a fifth), then under -40 dB its gate shuts it faster: today 10 dB under the noise at 0.2 s,
    // 23 at 0.5 s, 59 at 1 s, 143 at 2 s; asleep (exact zeros) four seconds after the last sound.
    {
        std::unique_ptr<Effect> e = fresh(cross, crossNote(24), 0.f, 0.f, 1.f);
        Stereo io(6 * 48000);
        Noise noise(4u);
        for (std::size_t i = 0; i < 24000; ++i) io.l[i] = io.r[i] = 0.25f * noise.next();
        const double in = rmsOf(io.l, 0, 24000);
        through(*e, io);
        std::size_t last = 0;
        for (std::size_t i = 0; i < io.frames(); ++i) last = io.l[i] != 0.f ? i : last;
        const auto after = [&](double s) { return dB(rmsOf(io.l, 24000 + static_cast<std::size_t>(s * 48000), 24000 + static_cast<std::size_t>((s + 0.1) * 48000)) / in); };
        SAY("cross    BLEND, TIMBRE 0, after half a second of noise: the tone %.0f dB under it at 0.2 s, %.0f dB at 0.5 s, %.0f dB at 1 s, %.0f dB at 2 s; the last sample not zero %.2f s on\n",
            -after(0.2), -after(0.5), -after(1.0), -after(2.0), static_cast<double>(last - 24000) / 48000.0);
        CHECK(after(0.2) < -8.0 && after(0.2) > -12.0 && after(0.5) < -20.0 && after(1.0) < -55.0 && after(2.0) < -120.0);
        CHECK(last > 24000 + 3.9 * 48000 && last < 24000 + 4.1 * 48000);
        std::unique_ptr<Effect> still = fresh(cross, crossNote(24), 0.f, 0.f, 1.f);
        Stereo none(48000);
        through(*still, none);
        CHECK(peakOf(none.l) == 0.f && peakOf(none.r) == 0.f && still->asleep());
    }
    // EACH SIDE BY ITSELF: a sound on the left alone leaves the right silent, all tone (BLEND, TIMBRE 0) as it is.
    {
        std::unique_ptr<Effect> e = fresh(cross, crossNote(24), 0.f, 0.f, 1.f);
        Stereo io(48000);
        Noise noise(6u);
        for (std::size_t i = 0; i < io.frames(); ++i) io.l[i] = 0.25f * noise.next();
        through(*e, io);
        CHECK(peakOf(io.r) == 0.f && rmsOf(io.l) > 0.05);
    }
    // A QUIET SOUND IS JOINED AS A LOUD ONE: RING at -6 and -40 dB in, the same shape out, 34 dB apart.
    {
        double parts[2][2];
        for (int q = 0; q < 2; ++q) {
            std::unique_ptr<Effect> e = fresh(cross, crossNote(33), 0.6f, 0.5f, 1.f);
            Stereo io(2 * 48000);
            io.l = io.r = sineOf(1000.0, q ? 0.01 : 0.5, io.frames());
            through(*e, io);
            parts[q][0] = partAt(io.l.data() + 48000, 48000, 560.0), parts[q][1] = partAt(io.l.data() + 48000, 48000, 2320.0);
        }
        SAY("cross    RING at -6 and -40 dB in: 560 Hz %.1f dB apart, 2320 Hz %.1f dB apart\n", dB(parts[0][0] / parts[1][0]), dB(parts[0][1] / parts[1][1]));
        CHECK(std::fabs(dB(parts[0][0] / parts[1][0]) - 34.0) < 0.5 && std::fabs(dB(parts[0][1] / parts[1][1]) - 34.0) < 0.5);
    }
    // THE TONE GOES ON BETWEEN HITS CLOSER THAN FOUR SECONDS (a hit 3.9 s after another is not as one fresh from
    // the box); 4.1 s after, it has rested, and starts again at its top (holdsTheRules: as one fresh, to the bit).
    {
        std::unique_ptr<Effect> e = fresh(cross, crossNote(24), 0.f, 0.f, 1.f), box = fresh(cross, crossNote(24), 0.f, 0.f, 1.f);
        clickBoth(*e, 3.9, 0.8f, 0.8f);
        const Stereo a = clickBoth(*e, 0.05, 0.8f, 0.8f), b = clickBoth(*box, 0.05, 0.8f, 0.8f);
        CHECK(a.l != b.l);
    }
    // A FAINT SOUND KEEPS IT AWAKE: noise 280 dB down (over kNothing, so it is sound), a block at a time.
    {
        std::unique_ptr<Effect> e = fresh(cross);
        Noise noise(8u);
        bool awake = true;
        for (int block = 0; block < 4000; ++block) {
            float l[64], r[64];
            for (int i = 0; i < 64; ++i) l[i] = r[i] = 1e-14f * (noise.next() > 0.f ? 1.f : -1.f);
            e->process(l, r, 64);
            awake = awake && !e->asleep();
        }
        CHECK(awake);
    }
    // FULL-SCALE NOISE, at every join and half way between, TIMBRE at each end: as loud as it came, and its peaks
    // those of noise through a filter. (The join is held to full scale and given back at the sound's level. Even
    // noise that is all at one level, as this is, peaking at 1.7 times its own level, comes out of the way up and
    // down peaking at about 3.5 times: the filters move each pitch by its own part of a turn. BLEND at TIMBRE full,
    // the sound itself, peaks at 2.0; the most today 2.7.)
    {
        float loudest = 0.f;
        double low = 1e9, high = -1e9;
        for (int a = 0; a <= 10; ++a)
            for (float t : {0.f, 1.f}) {
                std::unique_ptr<Effect> e = fresh(cross, crossNote(48), crossPlace(a * 0.5), t, 1.f);
                Stereo io(48000);
                Noise noise(3u);
                for (std::size_t i = 0; i < io.frames(); ++i) io.l[i] = io.r[i] = noise.next();
                const double in = rmsOf(io.l);
                through(*e, io);
                loudest = std::fmax(loudest, std::fmax(peakOf(io.l), peakOf(io.r)));
                low = std::fmin(low, dB(rmsOf(io.l, 24000) / in)), high = std::fmax(high, dB(rmsOf(io.l, 24000) / in));
            }
        SAY("cross    full-scale noise: out %+.1f to %+.1f dB, the loudest sample %.2f\n", low, high, loudest);
        CHECK(low > -2.0 && high < 2.0 && loudest < 3.f);
    }
    // EACH SETTING SWEPT END TO END IS NO ROUGHER THAN THE ROUGHEST PLACE ALONG IT HELD STILL (not only its ends,
    // as sweptNoRougherThanHeld: ALGORITHM's roughest is GLITCH, in the middle).
    for (int p = 0; p < 4; ++p) {
        double held = 0.0;
        for (int i = 0; i <= 20; ++i) held = std::fmax(held, heldRough(cross, p, static_cast<float>(i) / 20.f));
        const double swept = sweepJump(cross, p);
        SAY("swept    CROSS  %-9s end to end %.2f; held still at its roughest %.2f\n", info.paramNames[p], swept, held);
        CHECK(swept < 1.1 * held + 0.1);
    }
    turnedLands(cross, 0); // (PITCH: the tone is somewhere else in its turn)
    {
        const float at[4] = {crossNote(24), 0.4f, 0.5f, 0.f};
        const MixGot g = mixGlides(cross, at);
        CHECK(g.early > 0.005 && g.early < 0.2 && g.later > 0.9 && g.later < 0.99 && std::fabs(g.late - 1.0) < 1e-4);
    }
    // THE RULES. Asleep four seconds after a click (FOLD makes the tone of nothing, dying with the click's level).
    // Turned at once, end to end, from C3 at FOLD (testEveryEffect has each swept): the largest step and the
    // sharpest corner while it moves, against held still.
    //              down: step  corner    up: step  corner
    //   PITCH         0.97     0.92         0.99     1.00
    //   ALGORITHM     0.92     0.52         1.00     1.00
    //   TIMBRE        0.97     0.91         1.00     0.98
    //   MIX           0.84     0.84         1.00     0.99
    const float set[4] = {crossNote(12), 0.2f, 0.5f, 1.f}, other[4] = {crossNote(36), 0.9f, 0.8f, 0.6f};
    tickCountsAsleep(cross, 1, 0.9f);
    const RulesSeen seen = holdsTheRules(cross, set, other, 4.5); // it sleeps four seconds after the last sound
    SAY("cross    C3, FOLD: the last sample that is not zero %.2f s after a click\n", seen.lastAfterClick);
    CHECK(seen.lastAfterClick > 3.9 && seen.lastAfterClick < 4.1);
    for (int p = 0; p < 4; ++p) SAY("cross    turned at once %-9s down: step %.2f corner %.2f   up: step %.2f corner %.2f\n", info.paramNames[p], seen.stepDown[p], seen.cornerDown[p], seen.stepUp[p], seen.cornerUp[p]);
    const double was[4][4] = {{0.97, 0.92, 0.99, 1.00}, {0.92, 0.52, 1.00, 1.00}, {0.97, 0.91, 1.00, 0.98}, {0.84, 0.84, 1.00, 0.99}};
    for (int p = 0; p < 4; ++p) {
        CHECK(seen.stepDown[p] < 1.1 * was[p][0] && seen.cornerDown[p] < 1.1 * was[p][1]);
        CHECK(seen.stepUp[p] < 1.1 * was[p][2] && seen.cornerUp[p] < 1.1 * was[p][3]);
    }
}

// ---- WEAR ----

// The pitch's sway, in cents either way at most, of a 1 kHz sine at half scale through `effect` (5 s to 25 s).
static double swayCents(Effect& effect, double* meanCents = nullptr) {
    Stereo io(25 * 48000);
    io.l = io.r = sineOf(1000.0, 0.5, io.frames());
    through(effect, io);
    const std::vector<double> hz = pitchAsItGoes(io.l, 5 * 48000, 10);
    double most = 0.0, sum = 0.0;
    for (double h : hz) most = std::fmax(most, std::fabs(cents(h, 1000.0))), sum += cents(h, 1000.0);
    if (meanCents) *meanCents = sum / static_cast<double>(hz.size());
    return most;
}

static void testWear() {
    const EffectKind wear = EffectKind::Wear;
    const EffectInfo& info = effectInfo(wear);
    CHECK(static_cast<int>(wear) == 21 && std::string(info.word) == "wear" && effectFromWord("wear") == wear && std::string(info.name) == "WEAR");
    CHECK(info.family == EffectFamily::Crush && effectBus(wear) == -1 && std::string(effectTypeName(wear)) == "WEAR" && info.params == 4 && effectMixParam(wear) == -1);
    CHECK(std::string(info.paramNames[0]) == "WOW" && std::string(info.paramNames[1]) == "DIRT" && std::string(info.paramNames[2]) == "DROPS" && std::string(info.paramNames[3]) == "TONE");
    CHECK(info.defaults[0] == 0.3f && info.defaults[1] == 0.25f && info.defaults[2] == 0.2f && info.defaults[3] == 0.4f && effectMeterParam(wear) == -1);
    for (int p = 0; p < 4; ++p) CHECK(effectChoices(wear, p) == 0 && reads(wear, p, 0.35f) == "35%");
    CHECK(effectTypes(EffectKind::Crush) == 4 && effectTypeAt(EffectKind::Crush, 3) == wear && effectCarryFrom(EffectKind::Crush, wear, 0) == -1 && effectCarryFrom(EffectKind::Ring, wear, 3) == -1);

    // WOW: a 1 kHz sine's pitch sways. At 100% about 30 cents either way at worst, at 30% (as it comes) about a
    // third of that, at 0 not at all (the sound untouched).
    {
        double mean = 0.0;
        const double full = swayCents(*fresh(wear, 1.f, 0.f, 0.f, 0.f), &mean), usual = swayCents(*fresh(wear, 0.3f, 0.f, 0.f, 0.f)), none = swayCents(*fresh(wear, 0.f, 0.f, 0.f, 0.f));
        SAY("wear     WOW: a 1 kHz sine sways %.1f cents at 100%% (on average %.2f), %.1f at 30%%, %.3f at 0\n", full, mean, usual, none);
        CHECK(full > 20.0 && full < 45.0 && std::fabs(mean) < 1.0 && usual > 0.2 * full && usual < 0.4 * full && none < 0.01);
    }
    // ...and it is a sway, not a jump: the sine at WOW 100% is as smooth as the sine (a step of it, at most 1.05 times).
    {
        std::unique_ptr<Effect> e = fresh(wear, 1.f, 0.f, 0.f, 0.f);
        Stereo io(10 * 48000);
        io.l = io.r = sineOf(1000.0, 0.5, io.frames());
        through(*e, io);
        CHECK(largestJump(io.l, 4800, io.frames()) < 1.05 * sineStep(1000.0, 0.5));
        // Its three parts, from the pitch over each 5 ms (one a millisecond): the FLUTTER is what is left over
        // 160 ms (a turn of it); the slow part, past the best 0.55 Hz sway laid over it, is the DRIFT (it never repeats).
        const std::vector<double> hz = pitchAsItGoes(io.l, 48000, 5);
        std::vector<double> slow(hz.size(), 0.0);
        double flutter = 0.0;
        int counted = 0;
        for (std::size_t i = 80; i + 80 < hz.size(); ++i) {
            for (std::size_t j = i - 80; j < i + 80; ++j) slow[i] += cents(hz[j], 1000.0) / 160.0;
            const double d = cents(hz[i], 1000.0) - slow[i];
            flutter += d * d, ++counted;
        }
        flutter = std::sqrt(flutter / counted);
        double c = 0.0, sn = 0.0, all = 0.0;
        const double dt = 1.0 / 1000.0;
        for (std::size_t i = 80; i + 80 < hz.size(); ++i) {
            const double t = static_cast<double>(i) * dt;
            c += slow[i] * std::cos(2.0 * kPi * 0.55 * t), sn += slow[i] * std::sin(2.0 * kPi * 0.55 * t), all += slow[i] * slow[i];
        }
        const double n = static_cast<double>(hz.size() - 160), sway = 2.0 * (c * c + sn * sn) / n / n, drift = std::sqrt(std::fmax(all / n - sway, 0.0));
        SAY("wear     WOW 100%%: the flutter %.2f cents (rms), the sway %.1f cents (rms), the drift past it %.2f cents (rms)\n", flutter, std::sqrt(sway), drift);
        CHECK(flutter > 1.5 && flutter < 5.0 && std::sqrt(sway) > 6.0 && drift > 3.0);
    }
    // ...and at WOW 1%, where the sound is read under a sample late much of the time (between this sample and the
    // three before it), and over at others: as smooth as the sine all through.
    {
        std::unique_ptr<Effect> e = fresh(wear, 0.01f, 0.f, 0.f, 0.f);
        Stereo io(20 * 48000);
        io.l = io.r = sineOf(1000.0, 0.5, io.frames());
        through(*e, io);
        SAY("wear     WOW 1%%: the largest step %.4f of the sine's\n", largestJump(io.l, 4800, io.frames()) / sineStep(1000.0, 0.5));
        CHECK(largestJump(io.l, 4800, io.frames()) < 1.01 * sineStep(1000.0, 0.5));
    }
    // ...and TURNING WOW does not dive: WOW sets how late the sound is read, so a WOW that moves fast bends the
    // pitch while it moves (on the usual 20 ms glide, 0 to 100% swooped 500 cents down, 0 to 30% 143, 100% to 0
    // 120 up: a tape-speed dive on every automated step). It moves at most all its way in a second, so turned
    // at once the pitch strays at most about as far as it sways at rest (30 cents at 100%), over the whole move.
    // A 1 kHz sine's pitch every 4 ms, worst from the turn to 3 s after it; and how long WOW takes to get there.
    {
        const auto turned = [&](float from, float to, double* there) {
            std::unique_ptr<Effect> e = fresh(wear, from, 0.f, 0.f, 0.f);
            Stereo io(5 * 48000);
            io.l = io.r = sineOf(1000.0, 0.5, io.frames());
            through(*e, io, 0, 2 * 48000);
            e->setParam(0, to);
            through(*e, io, 2 * 48000, io.frames());
            std::vector<double> when;
            const std::vector<double> hz = pitchAsItGoes(io.l, 2 * 48000 - 480, 4, &when);
            double worst = 0.0;
            for (double h : hz) worst = std::fmax(worst, std::fabs(cents(h, 1000.0)));
            if (there) { // how late the sine is read, from where it crosses zero, against a WEAR left at `to`
                std::unique_ptr<Effect> still = fresh(wear, to, 0.f, 0.f, 0.f);
                Stereo s(io.frames());
                s.l = s.r = sineOf(1000.0, 0.5, s.frames());
                through(*still, s);
                *there = 0.0;
                for (std::size_t i = 2 * 48000; i < io.frames(); ++i)
                    if (std::fabs(io.l[i] - s.l[i]) > 1e-4f) *there = static_cast<double>(i - 2 * 48000) / 48000.0;
            }
            return worst;
        };
        double there = 0.0;
        const double up = turned(0.f, 1.f, &there), down = turned(1.f, 0.f, nullptr), usual = turned(0.f, 0.3f, nullptr), restFull = swayCents(*fresh(wear, 1.f, 0.f, 0.f, 0.f));
        SAY("wear     WOW turned at once: 0 to 100%% strays %.1f cents at worst (there in %.2f s), 100%% to 0 %.1f, 0 to 30%% %.1f (at rest at 100%% it sways %.1f)\n", up, there, down, usual, restFull);
        CHECK(up < 1.6 * restFull && down < 1.6 * restFull && usual < 0.8 * restFull && there > 0.9 && there < 1.3);
    }
    // DIRT: hiss and crackle on the sound, and only while there is sound. A 330 Hz sine at half scale for two
    // seconds, then nothing (WOW, DROPS and TONE at 0, so what is not the sine is the dirt).
    {
        double hiss[2] = {}, after[2] = {}, lowShare = 1.0;
        int crackles[2] = {};
        for (int way = 0; way < 2; ++way) {
            const float dirt = way ? 1.f : 0.25f;
            std::unique_ptr<Effect> e = fresh(wear, 0.f, dirt, 0.f, 0.f);
            Stereo io(7 * 48000);
            const std::vector<float> sine = sineOf(330.0, 0.5, 2 * 48000);
            std::copy(sine.begin(), sine.end(), io.l.begin());
            io.r = io.l;
            through(*e, io);
            std::vector<float> dirtOf(io.frames());
            for (std::size_t i = 0; i < io.frames(); ++i) dirtOf[i] = io.l[i] - (i < sine.size() ? sine[i] : 0.f);
            hiss[way] = dB(rmsOf(dirtOf, 48000, 2 * 48000) / (0.5 / std::sqrt(2.0)));
            if (way == 0) { // the hiss is high: under 300 Hz there is next to none of it
                std::vector<float> low(dirtOf.size(), 0.f);
                float state = 0.f;
                const float k = static_cast<float>(1.0 - std::exp(-2.0 * kPi * 300.0 / 48000.0));
                for (std::size_t i = 0; i < low.size(); ++i) low[i] = state += k * (dirtOf[i] - state);
                lowShare = rmsOf(low, 48000, 2 * 48000) / rmsOf(dirtOf, 48000, 2 * 48000);
            }
            after[way] = dB(rmsOf(dirtOf, 2 * 48000 + 24000, 2 * 48000 + 48000) / (0.5 / std::sqrt(2.0)));
            for (std::size_t i = 48000, quiet = 0; i < 2 * 48000; ++i, ++quiet)
                if (std::fabs(dirtOf[i]) > 0.09f * (way ? 1.f : 0.0625f) && quiet > 96) ++crackles[way], quiet = 0;
            CHECK(io.l.back() == 0.f);
        }
        SAY("wear     DIRT 100%%: the dirt %.1f dB under the sound, %d crackles in a second, %.1f dB half a second after it stops; DIRT 25%%: %.1f dB, %d crackles, %.1f dB\n",
            -hiss[1], crackles[1], -after[1], -hiss[0], crackles[0], -after[0]);
        SAY("wear     the hiss under 300 Hz: %.3f of it\n", lowShare);
        CHECK(hiss[1] > -26.0 && hiss[1] < -12.0 && crackles[1] >= 8 && crackles[1] <= 20 && after[1] < hiss[1] - 20.0 && lowShare < 0.08);
        CHECK(std::fabs(hiss[0] - (hiss[1] - 24.1)) < 3.0 && crackles[0] <= 6);
    }
    // THE HISS IS STEREO: the same sine on both sides, DIRT 100%; what is added on the left and on the right are
    // two hisses, not one. Their likeness (1 the same, 0 nothing alike) is the crackles that land on both sides.
    {
        std::unique_ptr<Effect> e = fresh(wear, 0.f, 1.f, 0.f, 0.f);
        Stereo io(2 * 48000);
        io.l = io.r = sineOf(330.0, 0.5, io.frames());
        const Stereo in = io;
        through(*e, io);
        double lr = 0.0, ll = 0.0, rr = 0.0;
        for (std::size_t i = 48000; i < io.frames(); ++i) {
            const double a = static_cast<double>(io.l[i]) - in.l[i], b = static_cast<double>(io.r[i]) - in.r[i];
            lr += a * b, ll += a * a, rr += b * b;
        }
        const double alike = lr / std::sqrt(ll * rr);
        SAY("wear     DIRT 100%%: the left's and the right's dirt alike by %.2f\n", alike);
        CHECK(alike > -0.2 && alike < 0.5);
    }
    // DROPS: dropouts on a steady sine, counted in 40 ms pieces at least 5 dB under the sound. 100%: most of
    // a third of the pieces; 20% (as it comes): a few in 20 s; 0: none. Each sinks smoothly (no step over the
    // sine's own) and comes back.
    {
        int dropped[3] = {};
        double worst = 0.0;
        const float drops[3] = {1.f, 0.2f, 0.f};
        for (int way = 0; way < 3; ++way) {
            std::unique_ptr<Effect> e = fresh(wear, 0.f, 0.f, drops[way], 0.f);
            Stereo io(20 * 48000);
            io.l = io.r = sineOf(997.0, 0.5, io.frames()); // (not 1 kHz: 40 ms of it is whole turns, and every piece would start at a zero)
            through(*e, io);
            for (std::size_t at = 0; at + 1920 <= io.frames(); at += 1920) dropped[way] += rmsOf(io.l, at, at + 1920) < 0.5 / std::sqrt(2.0) * 0.56 ? 1 : 0;
            worst = std::fmax(worst, largestJump(io.l) / sineStep(997.0, 0.5));
        }
        SAY("wear     DROPS: pieces of 40 ms 5 dB down in 20 s: %d at 100%%, %d at 20%%, %d at 0 (of 500); the largest step %.2f of the sine's\n", dropped[0], dropped[1], dropped[2], worst);
        CHECK(dropped[0] > 80 && dropped[0] < 200 && dropped[1] >= 1 && dropped[1] <= 15 && dropped[2] == 0 && worst < 1.01);
    }
    // TONE: worn, the top goes (10 kHz 12 dB and more down at 100%) and the bottom thins (40 Hz down); 1 kHz is kept.
    {
        const auto at = [&](float tone, double hz) {
            std::unique_ptr<Effect> e = fresh(wear, 0.f, 0.f, 0.f, tone);
            return levelAt(*e, hz);
        };
        const double top = at(1.f, 10000.0), mid = at(1.f, 1000.0), low = at(1.f, 40.0), half = at(0.5f, 10000.0), bright = at(0.f, 10000.0);
        SAY("wear     TONE 100%%: 10 kHz %.1f dB, 1 kHz %.1f, 40 Hz %.1f; TONE 50%%: 10 kHz %.1f; TONE 0: %.2f\n", top, mid, low, half, bright);
        CHECK(top < -12.0 && mid > -2.0 && low < -3.0 && half < -3.0 && half > top && std::fabs(bright) < 1e-6);
    }
    // THE DICE ARE BY PLACE, so two hits closer together than four seconds hear other dice, and hits with
    // silence between them as hits with sound too faint to hear between them (to 1e-4); four seconds apart,
    // it has slept, and each hit is as the first.
    {
        const auto hits = [&](double gap, bool faint) {
            std::unique_ptr<Effect> e = fresh(wear, 0.5f, 1.f, 1.f, 0.5f);
            const std::size_t every = static_cast<std::size_t>(gap * 48000.0);
            Stereo io(3 * every);
            Noise noise(4u);
            for (std::size_t i = 0; i < io.frames(); ++i) io.l[i] = io.r[i] = i % every < 9600 ? static_cast<float>(0.5 * std::sin(2.0 * kPi * 440.0 * static_cast<double>(i % every) / 48000.0)) : (faint ? 1e-7f * noise.next() : 0.f);
            through(*e, io);
            return io;
        };
        const Stereo near = hits(2.0, false), nearFaint = hits(2.0, true), far = hits(4.5, false);
        const auto piece = [](const Stereo& s, std::size_t at) { return std::vector<float>(s.l.begin() + static_cast<long>(at), s.l.begin() + static_cast<long>(at + 9600)); };
        double apart = 0.0;
        for (std::size_t i = 0; i < near.frames(); ++i) apart = std::fmax(apart, std::fabs(static_cast<double>(near.l[i]) - nearFaint.l[i]));
        SAY("wear     hits 2 s apart, zeros or noise 140 dB down between: %.1e apart\n", apart);
        CHECK(piece(near, 0) != piece(near, 96000) && piece(far, 0) == piece(far, 216000) && apart < 1e-4);
    }
    // NOTHING TOO SMALL TO HOLD after a click with no DIRT (no hiss to keep the tone's filters busy): they fall away
    // fast (a 20 kHz one-pole), and are made exact zeros on the tick before they pass the smallest float.
    for (float tone : {0.f, 0.7f, 1.f}) {
        std::unique_ptr<Effect> e = fresh(wear, 0.3f, 0.f, 0.f, tone);
        const TooSmall marks;
        clickBoth(*e, 3.0, 0.7f, -0.3f);
        CHECK(!marks.seen());
    }
    sweptNoRougherThanHeld(wear);
    turnedLands(wear, 1, 2); // (DIRT and DROPS: by chance; DIRT's hiss and DROPS' dropouts are held above)
    CHECK(faintAfterANote(wear, info.defaults));
    const float set[4] = {0.6f, 0.5f, 0.5f, 0.7f}, other[4] = {0.2f, 1.f, 0.1f, 0.2f};
    tickCountsAsleep(wear, 3, 0.9f);
    const RulesSeen seen = holdsTheRules(wear, set, other, 4.5); // it sleeps four seconds after the last sound
    SAY("wear     the last sample that is not zero %.4f s after a click\n", seen.lastAfterClick);
    CHECK(seen.lastAfterClick > 3.9); // the hiss rides on, ever fainter, until it sleeps
    for (int p = 0; p < 4; ++p) SAY("wear     turned at once %-9s down: step %.2f corner %.2f   up: step %.2f corner %.2f\n", info.paramNames[p], seen.stepDown[p], seen.cornerDown[p], seen.stepUp[p], seen.cornerUp[p]);
    // Each setting turned at once, end to end (down: step, corner; up: step, corner), against the steady sound:
    // (WOW up's step was 0.98 when WOW got there in 20 ms; moving at most all its way a second it is 1.20 at any such
    // speed, 0.5 to 2 a second, and its corner is as it was: under DIRT, a crackle meets the sine at another place.)
    const double was[4][4] = {{1.14, 1.11, 1.20, 1.11}, {0.32, 0.50, 1.03, 1.03}, {1.18, 1.11, 1.38, 1.10}, {1.18, 1.16, 0.58, 0.84}};
    for (int p = 0; p < 4; ++p) {
        CHECK(seen.stepDown[p] < 1.1 * was[p][0] && seen.cornerDown[p] < 1.1 * was[p][1]);
        CHECK(seen.stepUp[p] < 1.1 * was[p][2] && seen.cornerUp[p] < 1.1 * was[p][3]);
    }
}

// ---- LIMITER ----

// A low note's bend, quickly: harmonics 2 to 9 of a sine at `hz` (settled, as harmonicShare reads it) against the note
// itself, in dB. harmonicShare adds up every harmonic to 24 kHz for its "all", 1,200 of them at 20 Hz: seconds of work.
static double underTheNote(Effect& effect, int hz, double amp) {
    const std::size_t n = 48000;
    Stereo io(2 * n);
    io.l = io.r = sineOf(hz, amp, 2 * n);
    effect.reset();
    through(effect, io);
    const float* out = io.l.data() + n;
    const double note = partAt(out, n, hz);
    double some = 0.0;
    for (int k = 2; k <= 9; ++k) {
        const double a = partAt(out, n, static_cast<double>(k) * hz);
        some += a * a;
    }
    return 10.0 * std::log10(some / (note * note) + 1e-60);
}

static float limiterGain(double db) { return static_cast<float>(db / 20.0); }
static float limiterCeiling(double db) { return static_cast<float>((db + 10.0) / 10.0); }

static void testLimiter() {
    const EffectKind lim = EffectKind::Limiter;
    const EffectInfo& info = effectInfo(lim);
    CHECK(static_cast<int>(lim) == 22 && std::string(info.word) == "limiter" && effectFromWord("limiter") == lim && std::string(info.name) == "LIMITER");
    CHECK(info.family == EffectFamily::Level && effectBus(lim) == -1 && info.params == 3 && effectMixParam(lim) == -1 && effectMeterParam(lim) == 0);
    CHECK(std::string(info.paramNames[0]) == "GAIN" && std::string(info.paramNames[1]) == "CEILING" && std::string(info.paramNames[2]) == "RELEASE");
    CHECK(reads(lim, 0, 0.f) == "0 DB" && reads(lim, 0, 0.15f) == "+3 DB" && reads(lim, 0, 1.f) == "+20 DB" && reads(lim, 1, 0.f) == "-10.0 DB" && reads(lim, 1, 0.8f) == "-2.0 DB" && reads(lim, 1, 1.f) == "0.0 DB");
    CHECK(reads(lim, 1, 0.85f) == "-1.5 DB" && reads(lim, 2, 0.f) == "20 MS" && reads(lim, 2, 0.4f) == "96 MS" && reads(lim, 2, 1.f) == "1.0 S");
    // RELEASE is DUCK's, the same scale: carried to the bit; nothing else is shared with COMP or DUCK.
    CHECK(effectCarryFrom(EffectKind::Duck, lim, 2) == 1 && effectCarryValue(EffectKind::Duck, 1, lim, 2, 0.37f) == 0.37f && effectCarryFrom(EffectKind::Comp, lim, 0) == -1);
    for (int i = 0; i <= 20; ++i) CHECK(reads(EffectKind::Duck, 1, i / 20.f) == reads(lim, 2, i / 20.f));

    // EXACTLY 3 MS LATE, and under the top the sound as it came in, to the bit (GAIN 0 dB): 144 samples at
    // 48 kHz, 132 at 44.1, 288 at 96.
    for (float rate : {48000.f, 44100.f, 96000.f}) {
        std::unique_ptr<Effect> e = makeEffect(lim, rate, 120.f);
        e->setParam(0, 0.f);
        e->setParam(1, 1.f);
        Stereo io(static_cast<std::size_t>(rate));
        Noise noise(7u);
        for (std::size_t i = 100; i < io.frames(); ++i) io.l[i] = 0.4f * noise.next(), io.r[i] = -0.3f * noise.next();
        io.l[200] = -0.f;
        const Stereo in = io;
        through(*e, io);
        const std::size_t late = static_cast<std::size_t>(std::round(0.003 * rate));
        bool same = true;
        for (std::size_t i = 0; i + late < io.frames(); ++i) same = same && io.l[i + late] == in.l[i] && io.r[i + late] == in.r[i];
        for (std::size_t i = 0; i < late; ++i) same = same && io.l[i] == 0.f;
        CHECK(same && e->meter() == 0.f);
    }
    // NOTHING OVER THE CEILING, to the sample, whatever goes in: full-scale noise, clicks, a sweep, at +20 dB,
    // at every ceiling. (And not by clipping: see the corners below.)
    {
        float over = 0.f;
        for (float ceiling : {0.f, 0.37f, 0.8f, 1.f})
            for (float release : {0.f, 1.f}) {
                std::unique_ptr<Effect> e = fresh(lim, 1.f, ceiling, release);
                Stereo io = pinInput(48000.f);
                Noise noise(3u);
                for (std::size_t i = 50000; i < 60000; ++i) io.l[i] = noise.next(), io.r[i] = (i % 777 == 0) ? 1.f : 0.f;
                through(*e, io);
                const float top = static_cast<float>(std::pow(10.0, (-10.0 + 10.0 * ceiling) / 20.0));
                over = std::fmax(over, std::fmax(peakOf(io.l), peakOf(io.r)) / top);
            }
        SAY("limiter  the loudest out against the ceiling: %.7f\n", over);
        CHECK(over <= 1.0000001f && over > 0.999f);
    }
    // IT SEES THE PEAK COMING: a steady 100 Hz sine at 0.1 and one click of 1 at 0.5 s, GAIN 0, CEILING -6 dB.
    // The click comes out at the ceiling exactly, and the sine is already on its way down 3 ms before it,
    // most of the way 1.5 ms before; it is not touched before that.
    {
        std::unique_ptr<Effect> e = fresh(lim, 0.f, limiterCeiling(-6.0), 0.4f);
        Stereo io(48000);
        io.l = io.r = sineOf(100.0, 0.1, io.frames());
        const std::size_t click = 24000 + 60; // where the sine is 0 (a whole number of its turns): the click is 1
        io.l[click] = io.r[click] = 1.f;
        const Stereo in = io;
        through(*e, io);
        const double top = std::pow(10.0, -6.0 / 20.0);
        const auto gainAt = [&](std::size_t i) { return static_cast<double>(io.l[i + 144]) / in.l[i]; };
        const std::size_t before = click - 72, wayBefore = click - 150;
        SAY("limiter  a click: comes out at %.6f of the ceiling; the sound 1.5 ms before it turned down to %.3f, 3.1 ms before %.6f\n", io.l[click + 144] / top, gainAt(before), gainAt(wayBefore));
        CHECK(std::fabs(io.l[click + 144] / top - 1.0) < 1e-5 && gainAt(before) < 0.8 && gainAt(before) > 0.3 && gainAt(wayBefore) == 1.0);
        // THE S (2026-12-02): the turn-down sets off along an S, two boxes of half the look ahead one after the other,
        // not a straight ramp with a corner at each end. How fast the gain's slope changes (its second difference, in
        // dB, read on a steady offset so every sample shows it), against one box's corner, the whole turn-down over the
        // look ahead in one sample: one box is 1.0 by its making; the S about 2 / 72 of it, spread over the ramp.
        std::unique_ptr<Effect> f = fresh(lim, 0.f, limiterCeiling(-6.0), 0.4f);
        Stereo flat(48000);
        flat.l.assign(flat.frames(), 0.1f), flat.r.assign(flat.frames(), 0.1f);
        flat.l[click] = flat.r[click] = 1.f;
        through(*f, flat);
        const auto db = [&](std::size_t i) { return dB(flat.l[i + 144] / 0.1); };
        double bend = 0.0;
        for (std::size_t i = click - 200; i + 1 < click; ++i) bend = std::fmax(bend, std::fabs(db(i + 1) - 2.0 * db(i) + db(i - 1)));
        const double corner = 6.0 / 144.0; // one box: the click needs 6 dB (1 against -6 dB), and its slope jumps by a 144th of that
        SAY("limiter  the turn-down's sharpest bend before a click: %.4f dB a sample a sample, %.3f of one box's corner\n", bend, bend / corner);
        CHECK(bend / corner < 0.05);
    }
    // NO CORNERS: a sine at half scale pushed 12 dB into a ceiling 6 dB down (heavy limiting). Clipped it would be a
    // square (harmonics 3 to 9 together -13 dB); held down ahead of time, the shape is kept.
    // THE HOLD (2026-11-25, effect-quality.md): the turn-down is held 10 ms after each peak before it lets go. A wave
    // whose peaks (either way up) come closer than that is never let go between them, so it is not bent at any
    // RELEASE. Before the hold every wave was let go and caught again each half turn, more the shorter the RELEASE:
    // 100 Hz read -52.7 dB (RELEASE 96 ms), -71.8 (1 s), -41.8 (20 ms), and 50 Hz at 20 ms -26.9 (4.5% of it: a buzz on
    // a sub). A wave slower than the hold (20 Hz: a peak every 25 ms) is still let go between its peaks as fast as
    // RELEASE says, so there a short RELEASE bends it more than a long one, as it did every note before the hold (that
    // was this check's `shareFast > share`): -31.8 dB (96 ms), -48.3 (1 s), -25.5 (20 ms); before the hold -24.9,
    // -42.0, -17.2. (Harmonics 2 to 9 against the note: `underTheNote`.)
    {
        double shares[3][3] = {}; // 100, 50, 20 Hz; RELEASE 96 ms, 1 s, 20 ms
        const int notes[3] = {100, 50, 20};
        const float releases[3] = {0.4f, 1.f, 0.f};
        for (int n = 0; n < 3; ++n)
            for (int r = 0; r < 3; ++r) {
                std::unique_ptr<Effect> e = fresh(lim, limiterGain(12.0), limiterCeiling(-6.0), releases[r]);
                shares[n][r] = underTheNote(*e, notes[n], 0.5);
            }
        for (int n = 0; n < 3; ++n)
            SAY("limiter  a %3d Hz sine 12 dB into the ceiling: harmonics 2 to 9 %.1f dB under the note (RELEASE 96 ms), %.1f (1 s), %.1f (20 ms)\n", notes[n], shares[n][0], shares[n][1], shares[n][2]);
        for (int n = 0; n < 2; ++n)
            for (int r = 0; r < 3; ++r) CHECK(shares[n][r] < -100.0);
        CHECK(shares[2][2] > shares[2][0] + 3.0 && shares[2][0] > shares[2][1] + 6.0 && shares[2][2] > -40.0);
    }
    // ...THE HOLD ITSELF (and the two boxes together reach back as far as the one did: look ahead + 1): a steady level of 0.1 (an offset: every sample shows the gain) and one click of 1, 6 dB over
    // a ceiling at -6 dB, RELEASE 20 ms. What is under the click is turned down to make room for it and stays turned
    // down EXACTLY as far for 10 ms after it (480 samples; 482 to a millionth since the S, 2026-12-02: it sets off so gently), then lets go. Without the hold it let go from the sample
    // after the click (0.7038 5 ms on, 0.8476 20 ms on; now 0.5599 and 0.7608).
    {
        std::unique_ptr<Effect> e = fresh(lim, 0.f, limiterCeiling(-6.0), 0.f);
        Stereo io(48000);
        io.l.assign(io.frames(), 0.1f), io.r.assign(io.frames(), 0.1f);
        const std::size_t click = 24000;
        io.l[click] = io.r[click] = 1.f;
        const Stereo in = io;
        through(*e, io);
        const auto gainAt = [&](std::size_t i) { return static_cast<double>(io.l[i + 144]) / in.l[i]; };
        const double atClick = gainAt(click - 1); // (the click itself comes out at the ceiling)
        std::size_t heldTo = click;
        while (heldTo < click + 2000 && std::fabs(gainAt(heldTo + 1) / atClick - 1.0) < 1e-6) ++heldTo;
        const double after = gainAt(click + 480 + 240), later = gainAt(click + 480 + 960);
        SAY("limiter  the hold: the click at %.6f of the ceiling, what is under it turned to %.4f; held there %zu samples (%.2f ms), then %.4f 5 ms on, %.4f 20 ms on\n",
            io.l[click + 144] / std::pow(10.0, -6.0 / 20.0), atClick, heldTo - click, static_cast<double>(heldTo - click) / 48.0, after, later);
        CHECK(std::fabs(atClick - std::pow(10.0, -6.0 / 20.0)) < 1e-4 && heldTo >= click + 480 && heldTo <= click + 483 && after > 1.05 * atClick && later > after);
    }
    // reset() IS THE SAME AS NEW, the hold included: one reset while it is turning a loud sound down (the hold full of
    // it) plays a quiet sine as one fresh from the box does, to the bit.
    {
        std::unique_ptr<Effect> used = fresh(lim, 1.f, limiterCeiling(-6.0), 0.f), made = fresh(lim, 1.f, limiterCeiling(-6.0), 0.f);
        Stereo loud(4800), a(9600), b(9600);
        loud.l = loud.r = sineOf(50.0, 0.5, loud.frames());
        through(*used, loud);
        CHECK(used->meter() > 10.f);
        used->reset();
        a.l = a.r = b.l = b.r = sineOf(220.0, 0.01, a.frames());
        through(*used, a);
        through(*made, b);
        CHECK(a.l == b.l && a.r == b.r && peakOf(b.l) > 0.09f);
    }
    // ...AND WHAT IT COSTS: the turn-down let go 10 ms later after every peak makes the whole a little quieter at the
    // same GAIN, with the same top. GAIN +6 dB, CEILING -2 dB: a dark mix (noise through a gentle low-pass) and bright
    // hits (noise falling away in 30 ms, four a second), each peaking at full scale, how loud they come out against
    // what went in. Before the hold: dark +0.39 dB (RELEASE 20 ms), -0.03 (96 ms); hits +1.57, -0.77. With it: -0.21,
    // -0.34; +0.25, -1.25. So the hold gives up 0.60 and 0.31 dB on the dark mix, 1.32 and 0.48 on the hits: the
    // shorter the RELEASE and the more spaced the peaks, the more. A GAIN a click higher (+7 dB) does NOT win it back:
    // the extra goes into the turn-down. Dark -0.20, -0.32; hits +0.52, -1.16: 0.01 of 0.60 dB back, 0.02 of 0.31; 0.27
    // of 1.32, 0.09 of 0.48.
    {
        Stereo dark(4 * 48000), hits(4 * 48000);
        Noise a(1u), b(3u);
        float p = 0.f;
        for (std::size_t i = 0; i < dark.frames(); ++i) {
            p += 0.3f * (a.next() - p);
            dark.l[i] = p;
            hits.l[i] = static_cast<float>(std::exp(-static_cast<double>(i % 12000) / 48000.0 / 0.03)) * b.next();
        }
        const float darkTop = peakOf(dark.l), hitsTop = peakOf(hits.l);
        for (std::size_t i = 0; i < dark.frames(); ++i) dark.r[i] = dark.l[i] /= darkTop, hits.r[i] = hits.l[i] /= hitsTop;
        double got[2][2] = {}, click[2][2] = {}; // dark, hits; RELEASE 20 ms, 96 ms; at +6 dB and a click higher, +7
        for (int m = 0; m < 2; ++m)
            for (int r = 0; r < 2; ++r)
                for (int g = 0; g < 2; ++g) {
                    Stereo io = m ? hits : dark;
                    std::unique_ptr<Effect> e = fresh(lim, limiterGain(g ? 7.0 : 6.0), limiterCeiling(-2.0), r ? 0.4f : 0.f);
                    through(*e, io);
                    (g ? click : got)[m][r] = dB(rmsOf(io.l, 4800 + 144) / rmsOf(m ? hits.l : dark.l, 4800, io.frames() - 144));
                }
        SAY("limiter  +6 dB into -2 dB, how loud it comes out: dark %+.2f dB (RELEASE 20 ms), %+.2f (96 ms); hits %+.2f, %+.2f\n", got[0][0], got[0][1], got[1][0], got[1][1]);
        const double was[2][2] = {{0.39, -0.03}, {1.57, -0.77}}, now[2][2] = {{-0.21, -0.34}, {0.25, -1.25}};
        SAY("limiter  ...given up to the hold: dark %.2f dB (RELEASE 20 ms), %.2f (96 ms); hits %.2f, %.2f\n", was[0][0] - got[0][0], was[0][1] - got[0][1], was[1][0] - got[1][0], was[1][1] - got[1][1]);
        for (int m = 0; m < 2; ++m)
            for (int r = 0; r < 2; ++r) CHECK(std::fabs(got[m][r] - now[m][r]) < 0.05);
        SAY("limiter  +7 dB into -2 dB, with the hold: dark %+.2f dB (RELEASE 20 ms), %+.2f (96 ms); hits %+.2f, %+.2f\n", click[0][0], click[0][1], click[1][0], click[1][1]);
        SAY("limiter  ...won back by the click, of what the hold gave up: dark %.2f of %.2f dB, %.2f of %.2f; hits %.2f of %.2f, %.2f of %.2f\n",
            click[0][0] - got[0][0], was[0][0] - got[0][0], click[0][1] - got[0][1], was[0][1] - got[0][1],
            click[1][0] - got[1][0], was[1][0] - got[1][0], click[1][1] - got[1][1], was[1][1] - got[1][1]);
        const double clickNow[2][2] = {{-0.20, -0.32}, {0.52, -1.16}};
        for (int m = 0; m < 2; ++m)
            for (int r = 0; r < 2; ++r) CHECK(std::fabs(click[m][r] - clickNow[m][r]) < 0.05 && click[m][r] - got[m][r] < 0.3);
    }
    // THE METER says how far it is turning down: a sine at half scale, +20 dB, ceiling 0 dB: 20 log 5 = 14 dB.
    {
        std::unique_ptr<Effect> e = fresh(lim, 1.f, 1.f, 0.4f);
        Stereo io(48000);
        io.l = io.r = sineOf(220.0, 0.5, 48000);
        through(*e, io);
        SAY("limiter  the meter on a sine 14 dB over: %.2f dB\n", e->meter());
        CHECK(std::fabs(e->meter() - 13.98f) < 0.2f);
    }
    // ...and it is the MOST it turned down in the block, not where the block ended: one block of 1.5 s, the loud
    // sine for its first half second and then a quiet one (RELEASE 20 ms: long let go by the block's end). The
    // meter reads the 14 dB; a meter that read the last sample would read 0 and miss every peak between.
    {
        std::unique_ptr<Effect> e = fresh(lim, 1.f, 1.f, 0.f);
        std::vector<float> l = sineOf(220.0, 0.5, 72000), r;
        for (std::size_t i = 24000; i < l.size(); ++i) l[i] *= 0.01f;
        r = l;
        e->process(l.data(), r.data(), static_cast<int>(l.size()));
        SAY("limiter  the meter on a block loud at first and quiet at its end: %.2f dB\n", e->meter());
        CHECK(std::fabs(e->meter() - 13.98f) < 0.2f);
    }
    // RELEASE: after a second of loud sound, a quiet one comes back to full in about RELEASE times 2.5 (to
    // within 1 dB from 12 dB down), and then exactly.
    {
        double back[3] = {};
        const float settings[3] = {0.f, 0.4f, 1.f};
        for (int way = 0; way < 3; ++way) {
            std::unique_ptr<Effect> e = fresh(lim, 0.f, limiterCeiling(-6.0), settings[way]);
            Stereo io(10 * 48000);
            io.l = io.r = sineOf(1000.0, 0.05, io.frames());
            for (std::size_t i = 0; i < 48000; ++i) io.l[i] *= 40.f, io.r[i] *= 40.f; // 2.0: 12 dB over
            const Stereo in = io;
            through(*e, io);
            std::size_t at = 48000 + 144;
            for (std::size_t i = at; i < io.frames(); i += 48) {
                const double g = rmsOf(io.l, i, i + 48) / rmsOf(in.l, i - 144, i - 96);
                if (g < std::pow(10.0, -1.0 / 20.0)) at = i;
            }
            back[way] = static_cast<double>(at - 48000) / 48.0;
            bool exact = true;
            for (std::size_t i = 9 * 48000; i < io.frames(); ++i) exact = exact && io.l[i] == (std::fabs(in.l[i - 144]) >= 1e-15f ? in.l[i - 144] : 0.f); // (under kNothing is none)
            CHECK(exact);
        }
        SAY("limiter  back to within 1 dB after 12 dB down: %.0f ms (RELEASE 20 ms), %.0f ms (96 ms), %.0f ms (1 s)\n", back[0], back[1], back[2]);
        CHECK(back[0] < 80.0 && back[1] > 150.0 && back[1] < 350.0 && back[2] > 1500.0 && back[2] < 3500.0);
    }
    // LEFT AND RIGHT TOGETHER: a loud side turns the other down as much, so the picture does not lean (either way round).
    for (int loud = 0; loud < 2; ++loud) {
        std::unique_ptr<Effect> e = fresh(lim, 0.f, limiterCeiling(-6.0), 0.4f);
        Stereo io(48000);
        io.l = sineOf(220.0, loud ? 0.1 : 1.0, 48000);
        io.r = sineOf(220.0, loud ? 1.0 : 0.1, 48000);
        through(*e, io);
        CHECK(std::fabs(rmsOf(loud ? io.r : io.l, 24000, 48000) / rmsOf(loud ? io.l : io.r, 24000, 48000) - 10.0) < 0.05 && peakOf(loud ? io.r : io.l) <= 0.5012f);
    }
    // IT LETS GO THE SAME THROUGH SILENCE: a loud second, 50 ms of nothing, then a quiet sine (RELEASE 1 s). With exact
    // zeros between it does not sleep while it is still letting go: the quiet sine starts as turned down as it does
    // with sound far too faint to hear between (to 1e-6).
    {
        Stereo ways[2];
        for (int way = 0; way < 2; ++way) {
            std::unique_ptr<Effect> e = fresh(lim, 0.f, limiterCeiling(-6.0), 1.f);
            ways[way] = Stereo(2 * 48000);
            Noise noise(6u);
            const std::vector<float> sine = sineOf(500.0, 0.05, ways[way].frames());
            for (std::size_t i = 0; i < ways[way].frames(); ++i) {
                const float v = i < 48000 ? 40.f * sine[i] : (i < 48000 + 2400 ? (way ? 1e-7f * noise.next() : 0.f) : sine[i]);
                ways[way].l[i] = ways[way].r[i] = v;
            }
            through(*e, ways[way]);
        }
        double apart = 0.0;
        for (std::size_t i = 48000 + 2400 + 144; i < 2 * 48000; ++i) apart = std::fmax(apart, std::fabs(static_cast<double>(ways[0].l[i]) - ways[1].l[i]));
        const double down = rmsOf(ways[0].l, 48000 + 2400 + 144, 48000 + 2400 + 144 + 480) / (0.05 / std::sqrt(2.0));
        SAY("limiter  a quiet sine 50 ms after a loud second: %.2f of its size at first; zeros or faint noise between %.1e apart\n", down, apart);
        CHECK(apart < 1e-6 && down < 0.7);
    }
    sweptNoRougherThanHeld(lim);
    turnedLands(lim, 2); // (RELEASE: the usual sine is not over the ceiling; RELEASE's times are above)
    {
        const float faintAt[4] = {0.15f, 0.8f, 0.4f, 0.f};
        CHECK(faintAfterANote(lim, faintAt));
    }
    const float set[4] = {0.5f, 0.6f, 0.3f, 0.f}, other[4] = {0.1f, 1.f, 0.6f, 0.f};
    tickCountsAsleep(lim, 0, 0.9f);
    const RulesSeen seen = holdsTheRules(lim, set, other, 2.0);
    SAY("limiter  the last sample that is not zero %.4f s after a click\n", seen.lastAfterClick);
    CHECK(seen.lastAfterClick > 0.0029 && seen.lastAfterClick < 0.0031); // the click itself, 3 ms late
    for (int p = 0; p < 3; ++p) SAY("limiter  turned at once %-9s down: step %.2f corner %.2f   up: step %.2f corner %.2f\n", info.paramNames[p], seen.stepDown[p], seen.cornerDown[p], seen.stepUp[p], seen.cornerUp[p]);
    // Each setting turned at once, end to end (down: step, corner; up: step, corner), against the steady sound:
    const double was[3][4] = {{1.02, 1.03, 1.07, 2.03}, {0.98, 1.00, 1.00, 1.00}, {1.00, 1.00, 1.00, 1.00}};
    for (int p = 0; p < 3; ++p) {
        CHECK(seen.stepDown[p] < 1.1 * was[p][0] && seen.cornerDown[p] < 1.1 * was[p][1]);
        CHECK(seen.stepUp[p] < 1.1 * was[p][2] && seen.cornerUp[p] < 1.1 * was[p][3]);
    }
}

// ---- MASTER ----

static float masterCeiling(int choice) { return (static_cast<float>(choice) + 0.5f) / 6.f; } // 0 OFF, 1 -3 dB ... 5 -0.3 dB
static float masterLoud(double db) { return static_cast<float>(db / 12.0); }
// A steady mix to level-match against: noise through a gentle low-pass, peaking at `peak`, and a 110 Hz sine under it.
static Stereo masterMix(std::size_t frames, double peak, std::uint32_t seed = 9u) {
    Stereo io(frames);
    Noise noise(seed);
    float p = 0.f;
    for (std::size_t i = 0; i < frames; ++i) {
        p += 0.2f * (noise.next() - p);
        io.l[i] = p + 0.25f * static_cast<float>(std::sin(2.0 * kPi * 110.0 * static_cast<double>(i) / 48000.0));
    }
    const float top = peakOf(io.l);
    for (std::size_t i = 0; i < frames; ++i) io.l[i] *= static_cast<float>(peak) / top, io.r[i] = io.l[i];
    return io;
}

static void testMaster() {
    const EffectKind m = EffectKind::Master;
    const EffectInfo& info = effectInfo(m);
    CHECK(static_cast<int>(m) == 36 && std::string(info.word) == "mastercomp" && effectFromWord("mastercomp") == m && std::string(info.name) == "MASTER");
    CHECK(info.family == EffectFamily::Level && effectBus(m) == -1 && info.params == 4 && effectMixParam(m) == -1 && effectMeterParam(m) == 0 && effectSecondMeterParam(m) == 2);
    CHECK(std::string(info.paramNames[0]) == "GLUE" && std::string(info.paramNames[1]) == "PUNCH" && std::string(info.paramNames[2]) == "LOUD" && std::string(info.paramNames[3]) == "CEILING");
    CHECK(effectChoices(m, 0) == 0 && effectChoices(m, 1) == 0 && effectChoices(m, 2) == 0 && effectChoices(m, 3) == 6 && effectPushes(m, 2) == 24);
    CHECK(reads(m, 0, 0.f) == "OFF" && reads(m, 0, 0.3f) == "30%" && reads(m, 0, 1.f) == "100%" && reads(m, 1, 0.f) == "0.3 MS" && reads(m, 1, 0.5f) == "3.0 MS" && reads(m, 1, 1.f) == "30 MS");
    CHECK(reads(m, 2, 0.f) == "0 DB" && reads(m, 2, 0.25f) == "+3 DB" && reads(m, 2, 1.f) == "+12 DB" && reads(m, 2, 1.f / 24.f) == "+0.5 DB");
    const char* ceilings[6] = {"OFF", "-3 DB", "-2 DB", "-1 DB", "-0.5 DB", "-0.3 DB"};
    for (int c = 0; c < 6; ++c) CHECK(reads(m, 3, masterCeiling(c)) == ceilings[c]);
    {
        const float off[4] = {0.3f, 0.5f, 0.5f, masterCeiling(0)}, on[4] = {0.3f, 0.5f, 0.5f, masterCeiling(3)};
        CHECK(reads(m, 2, 0.5f, off) == "OFF" && reads(m, 2, 0.5f, on) == "+6 DB"); // (LOUD is the limiter's: nothing with CEILING OFF)
    }
    CHECK(reads(m, 0, info.defaults[0]) == "30%" && reads(m, 1, info.defaults[1]) == "3.0 MS" && reads(m, 2, info.defaults[2]) == "+3 DB" && reads(m, 3, info.defaults[3]) == "-1 DB");
    // Nothing shared by name with COMP, DUCK or SNAP; CEILING is LIMITER's word, but a choice here and an amount there: not carried.
    for (int p = 0; p < 4; ++p) CHECK(effectCarryFrom(EffectKind::Limiter, m, p) == -1 && effectCarryFrom(EffectKind::Comp, m, p) == -1);

    // BOTH SIDES OFF: EXACTLY 3 MS LATE, to the bit, at three rates, whatever PUNCH and LOUD say; no meter, no top.
    for (float rate : {48000.f, 44100.f, 96000.f}) {
        std::unique_ptr<Effect> e = makeEffect(m, rate, 120.f);
        e->setParam(0, 0.f), e->setParam(1, 0.9f), e->setParam(2, 1.f), e->setParam(3, masterCeiling(0));
        Stereo io(static_cast<std::size_t>(rate));
        Noise noise(7u);
        for (std::size_t i = 100; i < io.frames(); ++i) io.l[i] = 1.4f * noise.next(), io.r[i] = -0.3f * noise.next();
        io.l[200] = -0.f;
        const Stereo in = io;
        through(*e, io);
        const std::size_t late = static_cast<std::size_t>(std::round(0.003 * rate));
        bool same = true;
        for (std::size_t i = 0; i + late < io.frames(); ++i) same = same && io.l[i + late] == in.l[i] && io.r[i + late] == in.r[i];
        for (std::size_t i = 0; i < late; ++i) same = same && io.l[i] == 0.f;
        CHECK(same && e->meter() == 0.f && e->secondMeter() == 0.f && !e->topsOut());
    }
    // GLUE OFF IS THE COMPRESSOR OUT: what comes out is LIMITER's at the same drive, top and release (100 ms), to
    // a rounding (their settings are worked out by two scales). And GLUE turned OFF while it was squeezing hard lets go
    // and is then out to the bit: the make-up back at nothing.
    {
        std::unique_ptr<Effect> e = fresh(m, 0.f, 0.5f, masterLoud(6.0), masterCeiling(3));
        std::unique_ptr<Effect> lim = fresh(EffectKind::Limiter, limiterGain(6.0), limiterCeiling(-1.0), static_cast<float>(std::log(5.0) / std::log(50.0)));
        Stereo a = masterMix(3 * 48000, 1.0), b = a;
        through(*e, a);
        through(*lim, b);
        double apart = 0.0;
        for (std::size_t i = 0; i < a.frames(); ++i) apart = std::fmax(apart, std::fabs(static_cast<double>(a.l[i]) - b.l[i]));
        SAY("master   GLUE OFF against LIMITER (+6 dB, -1 dB, 100 ms): %.2e apart; the limiter %.1f dB\n", apart, e->secondMeter());
        CHECK(apart < 1e-4 && e->meter() == 0.f && e->secondMeter() > 1.f);
    }
    {
        std::unique_ptr<Effect> e = fresh(m, 1.f, 0.f, 0.f, masterCeiling(0));
        Stereo io = masterMix(11 * 48000, 0.9);
        const Stereo in = io;
        through(*e, io, 0, 3 * 48000);
        CHECK(e->meter() > 3.f);
        e->setParam(0, 0.f);
        through(*e, io, 3 * 48000, io.frames());
        bool same = true; // (its slow follower lets go of 16 dB over about 4.5 s, the make-up of 12 over about 3.5)
        for (std::size_t i = 9 * 48000; i < io.frames(); ++i) same = same && io.l[i] == in.l[i - 144] && io.r[i] == in.r[i - 144];
        CHECK(same && e->meter() == 0.f);
    }
    // CEILING OFF IS THE LIMITER OUT, LOUD WITH IT: LOUD at 0 or +12 dB comes out the same to the bit, never on top.
    {
        Stereo a = masterMix(2 * 48000, 1.0), b = a;
        std::unique_ptr<Effect> one = fresh(m, 0.6f, 0.5f, 0.f, masterCeiling(0)), two = fresh(m, 0.6f, 0.5f, 1.f, masterCeiling(0));
        through(*one, a);
        through(*two, b);
        CHECK(a.l == b.l && a.r == b.r && !one->topsOut() && one->secondMeter() == 0.f && one->meter() > 1.f);
    }
    // NOTHING OVER THE CEILING, to the sample, whatever goes in: full-scale noise, clicks, a 40 Hz sine at full
    // scale, LOUD +12 dB; every ceiling, GLUE off and full, PUNCH at both ends. topsOut() says so.
    {
        double worst = 0.0;
        bool tops = true;
        for (int c = 1; c < 6; ++c)
            for (float glue : {0.f, 1.f})
                for (float punch : {0.f, 1.f}) {
                    std::unique_ptr<Effect> e = fresh(m, glue, punch, 1.f, masterCeiling(c));
                    Stereo io = pinInput(48000.f);
                    Noise noise(3u);
                    const std::vector<float> low = sineOf(40.0, 1.0, 20000);
                    for (std::size_t i = 50000; i < 60000; ++i) io.l[i] = noise.next(), io.r[i] = (i % 777 == 0) ? 1.f : 0.f;
                    for (std::size_t i = 0; i < low.size() && 70000 + i < io.frames(); ++i) io.l[70000 + i] = io.r[70000 + i] = low[i];
                    through(*e, io);
                    const double top = std::pow(10.0, (c == 1 ? -3.0 : c == 2 ? -2.0 : c == 3 ? -1.0 : c == 4 ? -0.5 : -0.3) / 20.0);
                    worst = std::fmax(worst, std::fmax(peakOf(io.l), peakOf(io.r)) / top);
                    tops = tops && e->topsOut();
                }
        SAY("master   the loudest out against the ceiling: %.7f\n", worst);
        CHECK(worst <= 1.0000001 && worst > 0.999 && tops);
    }
    // topsOut() ONLY WHILE THE LIMITER IS ON: false at once when CEILING is turned OFF (the engine asks before the
    // block), true again only once the sound put in while it was off has come out (3 ms).
    {
        std::unique_ptr<Effect> e = fresh(m);
        Stereo io = masterMix(48000, 0.5);
        through(*e, io, 0, 4800);
        CHECK(e->topsOut());
        e->setParam(3, masterCeiling(0));
        CHECK(!e->topsOut());
        through(*e, io, 4800, 9600);
        e->setParam(3, masterCeiling(2));
        through(*e, io, 9600, 9600 + 64);
        CHECK(!e->topsOut());
        through(*e, io, 9600 + 64, 9600 + 160);
        CHECK(e->topsOut());
    }
    // LEVEL MATCHED: GLUE at 30%, 60% and 100% on a steady mix peaking at -1 dB (CEILING OFF): it is turning down,
    // and once it has settled (6 s) the whole comes out within 1 dB as loud as it went in.
    {
        for (float glue : {0.3f, 0.6f, 1.f}) {
            std::unique_ptr<Effect> e = fresh(m, glue, 0.5f, 0.f, masterCeiling(0));
            Stereo io = masterMix(10 * 48000, std::pow(10.0, -1.0 / 20.0));
            const Stereo in = io;
            through(*e, io);
            const double level = dB(rmsOf(io.l, 8 * 48000, io.frames()) / rmsOf(in.l, 8 * 48000 - 144, io.frames() - 144));
            const double peaks = dB(static_cast<double>(peakOf(std::vector<float>(io.l.begin() + 8 * 48000, io.l.end()))) / peakOf(in.l));
            SAY("master   GLUE %3.0f%%: turning down %.1f dB; comes out %+.2f dB as loud, its peaks %+.2f dB\n", glue * 100.0, e->meter(), level, peaks);
            // (At 100% this mix is turned down further than the make-up's 12 dB can give back.)
            CHECK(e->meter() > 1.f && (glue < 1.f ? std::fabs(level) < 1.0 : level > -4.0 && level < 0.0) && peaks < -0.3);
        }
    }
    // PUNCH: a hit (noise falling away in 80 ms, from near silence, twice a second), GLUE full. At 30 ms its first
    // millisecond gets through: louder against what follows than at 0.3 ms, where it is caught before it plays.
    {
        double front[2] = {};
        for (int way = 0; way < 2; ++way) {
            std::unique_ptr<Effect> e = fresh(m, 1.f, way ? 1.f : 0.f, 0.f, masterCeiling(0));
            Stereo io(4 * 48000);
            Noise noise(21u);
            for (std::size_t i = 0; i < io.frames(); ++i)
                io.l[i] = io.r[i] = static_cast<float>(0.9 * std::exp(-static_cast<double>(i % 24000) / 48000.0 / 0.08)) * noise.next();
            const Stereo in = io;
            through(*e, io);
            double first = 0.0, then = 0.0, firstIn = 0.0, thenIn = 0.0;
            for (int hit = 4; hit < 8; ++hit) {
                const std::size_t at = static_cast<std::size_t>(hit) * 24000;
                for (std::size_t i = at; i < at + 48; ++i) first += static_cast<double>(io.l[i + 144]) * io.l[i + 144], firstIn += static_cast<double>(in.l[i]) * in.l[i];
                for (std::size_t i = at + 960; i < at + 1920; ++i) then += static_cast<double>(io.l[i + 144]) * io.l[i + 144], thenIn += static_cast<double>(in.l[i]) * in.l[i];
            }
            front[way] = 10.0 * std::log10(first / firstIn) - 10.0 * std::log10(then / thenIn);
        }
        SAY("master   a hit's first ms against 20 to 40 ms on: %+.2f dB at PUNCH 0.3 ms, %+.2f dB at 30 ms\n", front[0], front[1]);
        CHECK(front[1] > 3.0 && front[1] > front[0] + 3.0);
    }
    // AUTO RELEASE: after one short hit it lets go quickly; after three seconds of loud music, slowly. A quiet 1 kHz
    // sine under it, GLUE full, PUNCH 0.3 ms: how long its turn-down (the meter, a millisecond at a time) takes to
    // come back under 1 dB. (The make-up then moves for seconds, as the loudness it reads moves.)
    {
        double back[2] = {};
        for (int way = 0; way < 2; ++way) {
            std::unique_ptr<Effect> e = fresh(m, 1.f, 0.f, 0.f, masterCeiling(0));
            const std::size_t loud = way ? 3 * 48000 : 2400, start = 48000;
            Stereo io(start + loud + 4 * 48000);
            io.l = io.r = sineOf(1000.0, 0.02, io.frames());
            for (std::size_t i = start; i < start + loud; ++i) io.l[i] *= 40.f, io.r[i] *= 40.f;
            std::size_t at = start + loud;
            for (std::size_t i = 0; i < io.frames(); i += 48) {
                e->process(io.l.data() + i, io.r.data() + i, 48);
                if (i >= start + loud && e->meter() > 1.f) at = i + 48;
            }
            back[way] = static_cast<double>(at - start - loud) / 48.0;
        }
        SAY("master   back to within 1 dB: %.0f ms after a 50 ms hit, %.0f ms after 3 s loud\n", back[0], back[1]);
        CHECK(back[0] < 250.0 && back[1] > 2.0 * back[0] && back[1] > 400.0);
    }
    // A LOW NOTE IS NOT BENT: 40 and 50 Hz at 0.9, GLUE full, PUNCH 0.3 ms (fastest), and the limiter pushed +12 dB
    // into -1 dB: harmonics 2 to 9 far under the note (the two holds: neither side lets go between the tops). Read
    // over the 8th second: the make-up takes seconds to settle, and while it moves the note's level moves with it
    // (read over the 2nd second, as underTheNote does, that slow rise alone shows as -55 dB).
    {
        const auto under = [](Effect& e, int hz) {
            const std::size_t n = 48000;
            Stereo io(8 * n);
            io.l = io.r = sineOf(hz, 0.9, 8 * n);
            through(e, io);
            const float* out = io.l.data() + 7 * n;
            const double note = partAt(out, n, hz);
            double some = 0.0;
            for (int k = 2; k <= 9; ++k) {
                const double a = partAt(out, n, static_cast<double>(k) * hz);
                some += a * a;
            }
            return 10.0 * std::log10(some / (note * note) + 1e-60);
        };
        for (int hz : {40, 50}) {
            std::unique_ptr<Effect> comp = fresh(m, 1.f, 0.f, 0.f, masterCeiling(0)), both = fresh(m, 1.f, 0.f, 1.f, masterCeiling(3));
            const double a = under(*comp, hz), b = under(*both, hz);
            SAY("master   a %d Hz sine: harmonics 2 to 9 %.1f dB under the note (the compressor), %.1f (and the limiter +12 dB)\n", hz, a, b);
            CHECK(a < -80.0 && b < -80.0);
        }
    }
    // THE METERS: the compressor's and the limiter's, each the most in the block.
    {
        std::unique_ptr<Effect> e = fresh(m, 1.f, 0.f, 1.f, masterCeiling(3));
        Stereo io = masterMix(2 * 48000, 0.9);
        through(*e, io);
        SAY("master   the meters on a loud mix: GLUE %.1f dB, LIMIT %.1f dB\n", e->meter(), e->secondMeter());
        CHECK(e->meter() > 3.f && e->secondMeter() > 3.f);
    }
    // LEFT AND RIGHT TOGETHER, each side: a loud side (40 dB over the other, which is under the threshold) turns the other down as much, the compressor alone (CEILING OFF)
    // and the limiter alone (GLUE OFF), either way round.
    for (int way = 0; way < 4; ++way) {
        const bool loudRight = way & 1, limiter = way & 2;
        std::unique_ptr<Effect> e = limiter ? fresh(m, 0.f, 0.f, 1.f, masterCeiling(3)) : fresh(m, 1.f, 0.f, 0.f, masterCeiling(0));
        Stereo io(48000);
        io.l = sineOf(220.0, loudRight ? 0.01 : 1.0, 48000);
        io.r = sineOf(220.0, loudRight ? 1.0 : 0.01, 48000);
        through(*e, io);
        const std::vector<float>& quiet = loudRight ? io.l : io.r;
        CHECK(std::fabs(rmsOf(loudRight ? io.r : io.l, 24000, 48000) / rmsOf(quiet, 24000, 48000) - 100.0) < 0.5 && (limiter ? e->secondMeter() : e->meter()) > 3.f);
    }
    // IT LETS GO THE SAME THROUGH SILENCE (LIMITER's): a loud second, 50 ms of nothing, then a quiet sine. With exact
    // zeros between it does not sleep while either side is still letting go: the quiet sine starts as one with sound
    // far too faint to hear between does (to 1e-6), the limiter alone and both sides.
    for (float glue : {0.f, 1.f}) {
        Stereo ways[2];
        for (int way = 0; way < 2; ++way) {
            std::unique_ptr<Effect> e = fresh(m, glue, 0.f, 1.f, masterCeiling(1));
            ways[way] = Stereo(2 * 48000);
            Noise noise(6u);
            const std::vector<float> sine = sineOf(500.0, 0.05, ways[way].frames());
            for (std::size_t i = 0; i < ways[way].frames(); ++i) {
                const float v = i < 48000 ? 16.f * sine[i] : (i < 48000 + 2400 ? (way ? 1e-7f * noise.next() : 0.f) : sine[i]);
                ways[way].l[i] = ways[way].r[i] = v;
            }
            through(*e, ways[way]);
        }
        double apart = 0.0;
        for (std::size_t i = 48000 + 2400 + 144; i < 2 * 48000; ++i) apart = std::fmax(apart, std::fabs(static_cast<double>(ways[0].l[i]) - ways[1].l[i]));
        const double down = rmsOf(ways[0].l, 48000 + 2400 + 144, 48000 + 2400 + 144 + 480) / rmsOf(ways[0].l, 2 * 48000 - 4800, 2 * 48000);
        SAY("master   GLUE %.0f%%: a quiet sine 50 ms after a loud second: %.2f of its size a second on; zeros or faint noise between %.1e apart\n", glue * 100.0, down, apart);
        CHECK(apart < 1e-6 && down < 0.9);
    }
    sweptNoRougherThanHeld(m);
    turnedLands(m, 0, 1); // (GLUE and PUNCH: the make-up follows the music for seconds after: testMaster's level matching)
    {
        const float faintAt[4] = {1.f, 0.f, 0.5f, masterCeiling(3)};
        CHECK(faintAfterANote(m, faintAt));
    }
    tickCountsAsleep(m, 2, 0.9f);
    const float set[4] = {0.5f, 0.3f, 0.5f, masterCeiling(3)}, other[4] = {0.9f, 0.8f, 0.2f, masterCeiling(5)};
    const RulesSeen seen = holdsTheRules(m, set, other, 6.0);
    SAY("master   the last sample that is not zero %.4f s after a click\n", seen.lastAfterClick);
    CHECK(seen.lastAfterClick > 0.0029 && seen.lastAfterClick < 0.0031); // the click itself, 3 ms late
    for (int p = 0; p < 4; ++p) SAY("master   turned at once %-9s down: step %.2f corner %.2f   up: step %.2f corner %.2f\n", info.paramNames[p], seen.stepDown[p], seen.cornerDown[p], seen.stepUp[p], seen.cornerUp[p]);
    // Each setting turned at once, end to end (down: step, corner; up: step, corner), against the steady sound. GLUE's
    // corners are the compressor taking hold of a 100 Hz sine at 1.2 ms (its threshold moves a tick at a time):
    const double was[4][4] = {{1.03, 3.02, 1.00, 2.10}, {1.00, 1.00, 1.00, 1.00}, {1.00, 1.00, 1.07, 1.12}, {1.00, 1.00, 1.00, 1.00}};
    for (int p = 0; p < 4; ++p) {
        CHECK(seen.stepDown[p] < 1.1 * was[p][0] && seen.cornerDown[p] < 1.1 * was[p][1]);
        CHECK(seen.stepUp[p] < 1.1 * was[p][2] && seen.cornerUp[p] < 1.1 * was[p][3]);
    }
}

// ---- SNAP ----

static float snapAmount(double a) { return static_cast<float>((a + 1.0) / 2.0); } // the setting that reads a (-1 to 1)
// A drum: a burst of noise falling 60 dB in 0.3 s, from silence, every half second; what SNAP does to it,
// in dB, over a stretch after each hit (averaged over six hits).
static double snapOnAHit(float attack, float sustain, double fromMs, double toMs, float mix = 1.f, double size = 0.8) {
    std::unique_ptr<Effect> e = fresh(EffectKind::Snap, attack, sustain, mix);
    Stereo io(3 * 48000);
    Noise noise(17u);
    for (std::size_t i = 0; i < io.frames(); ++i) {
        const double t = static_cast<double>(i % 24000) / 48000.0;
        io.l[i] = io.r[i] = static_cast<float>(size * std::pow(10.0, -3.0 * t / 0.3)) * noise.next();
    }
    const Stereo in = io;
    through(*e, io);
    double got = 0.0, was = 0.0;
    for (int hit = 0; hit < 6; ++hit) {
        const std::size_t from = static_cast<std::size_t>(hit) * 24000 + static_cast<std::size_t>(fromMs * 48.0), to = static_cast<std::size_t>(hit) * 24000 + static_cast<std::size_t>(toMs * 48.0);
        for (std::size_t i = from; i < to; ++i) got += static_cast<double>(io.l[i]) * io.l[i], was += static_cast<double>(in.l[i]) * in.l[i];
    }
    return 10.0 * std::log10(got / was);
}

// How much a gain moves within each turn of a falling low note (0.5, falling 29 dB a second), in dB, averaged over
// the turns from 0.2 s to 0.83 s: the straight line through the gain over each turn (the note's own fall, and how the
// effect follows it) taken out first, and the samples near the zero crossings left out (a gain says nothing there).
static double wobbleOnAFallingNote(Effect& e, double hz) {
    const std::size_t n = 48000;
    Stereo io(n);
    for (std::size_t i = 0; i < n; ++i)
        io.l[i] = io.r[i] = static_cast<float>(0.5 * std::exp(-static_cast<double>(i) / 48000.0 / 0.3) * std::sin(2.0 * kPi * hz * static_cast<double>(i) / 48000.0));
    const Stereo in = io;
    through(e, io);
    const std::size_t per = static_cast<std::size_t>(48000.0 / hz);
    double sum = 0.0;
    int count = 0;
    for (std::size_t w = 9600; w + per < 40000; w += per) {
        double top = 0.0, sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0, lo = 1e9, hi = -1e9;
        int m = 0;
        for (std::size_t i = w; i < w + per; ++i) top = std::fmax(top, std::fabs(in.l[i]));
        for (std::size_t i = w; i < w + per; ++i) {
            if (std::fabs(in.l[i]) < 0.1 * top) continue;
            const double g = dB(std::fabs(static_cast<double>(io.l[i]) / in.l[i])), x = static_cast<double>(i - w);
            sx += x, sy += g, sxx += x * x, sxy += x * g, ++m;
        }
        const double slope = (m * sxy - sx * sy) / (m * sxx - sx * sx), at0 = (sy - slope * sx) / m;
        for (std::size_t i = w; i < w + per; ++i) {
            if (std::fabs(in.l[i]) < 0.1 * top) continue;
            const double g = dB(std::fabs(static_cast<double>(io.l[i]) / in.l[i])) - (at0 + slope * static_cast<double>(i - w));
            lo = std::fmin(lo, g), hi = std::fmax(hi, g);
        }
        sum += hi - lo, ++count;
    }
    return sum / count;
}
// A busy pattern: snapOnAHit's drum (noise falling 60 dB in 0.3 s) every `everyMs`, ATTACK `attack`: what SNAP does to
// the first millisecond of hits 2 to 8 (each over the tail of the one before), in dB.
static double snapOnARoll(float attack, double everyMs) {
    std::unique_ptr<Effect> e = fresh(EffectKind::Snap, attack, 0.5f, 1.f);
    const std::size_t per = static_cast<std::size_t>(everyMs * 48.0), first = 4800;
    Stereo io(first + 10 * per);
    Noise noise(17u);
    for (std::size_t i = first; i < io.frames(); ++i) {
        const double t = static_cast<double>((i - first) % per) / 48000.0;
        io.l[i] = io.r[i] = static_cast<float>(0.8 * std::pow(10.0, -3.0 * t / 0.3)) * noise.next();
    }
    const Stereo in = io;
    through(*e, io);
    double got = 0.0, was = 0.0;
    for (std::size_t hit = 1; hit < 8; ++hit)
        for (std::size_t i = first + hit * per; i < first + hit * per + 48; ++i) got += static_cast<double>(io.l[i]) * io.l[i], was += static_cast<double>(in.l[i]) * in.l[i];
    return 10.0 * std::log10(got / was);
}
// Two hits `apartMs` apart (each 3 ms of noise falling away, from silence), ATTACK +100%: how far the second one turns
// the sound up in its first millisecond, in dB, beyond what SNAP does there to the first hit alone.
static double snapOnTwoHits(double apartMs) {
    const std::size_t first = 4800, second = first + static_cast<std::size_t>(apartMs * 48.0);
    double gain[2] = {};
    for (int both = 0; both < 2; ++both) {
        std::unique_ptr<Effect> e = fresh(EffectKind::Snap, 1.f, 0.5f, 1.f);
        Stereo io(24000);
        Noise noise(5u);
        for (std::size_t i = first; i < io.frames(); ++i) {
            double v = std::exp(-static_cast<double>(i - first) / 144.0);
            if (both && i >= second) v += std::exp(-static_cast<double>(i - second) / 144.0);
            io.l[i] = io.r[i] = static_cast<float>(0.5 * v) * noise.next();
        }
        const Stereo in = io;
        through(*e, io);
        const double was = rmsOf(in.l, second, second + 48);
        gain[both] = was > 1e-12 ? dB(rmsOf(io.l, second, second + 48) / was) : 0.0; // (the first long gone: nothing to turn)
    }
    return gain[1] - gain[0];
}

// SLIDINGMOST AT THE EDGE OF ITS ROOM: a push writes before the oldest is dropped, so `back` can be at most N - 2.
// Against the most found by hand, falling numbers (the case that filled the queue) and noise, at back N - 2; and a
// `back` past that is taken as N - 2 (with N - 1, falling numbers wrote over the front: 10, 9, 8, 7, 6 gave 6, not 9).
static void testSlidingMost() {
    bool exact = true;
    for (unsigned asked : {2u, 3u, 100u}) {
        fx::SlidingMost<4> most;
        const unsigned back = asked > 2u ? 2u : asked;
        std::vector<float> seen;
        Noise noise(5u);
        for (int i = 0; i < 200; ++i) {
            const float v = i < 100 ? 100.f - static_cast<float>(i) : noise.next();
            seen.push_back(v);
            float want = v;
            for (std::size_t k = 1; k <= back && k < seen.size(); ++k) want = std::fmax(want, seen[seen.size() - 1 - k]);
            exact = exact && most.push(v, asked) == want;
        }
    }
    // As SNAP and LIMITER use it, at 192 kHz: SNAP's 14 ms (2688 samples) is past its 2048, so it reads 2046 back.
    {
        fx::SlidingMost<2048> most;
        std::vector<float> seen;
        for (int i = 0; i < 6000; ++i) {
            const float v = 6000.f - static_cast<float>(i);
            seen.push_back(v);
            const std::size_t from = seen.size() > 2047 ? seen.size() - 2047 : 0;
            exact = exact && most.push(v, 2688u) == seen[from];
        }
    }
    CHECK(exact);
}

static void testSnap() {
    const EffectKind snap = EffectKind::Snap;
    const EffectInfo& info = effectInfo(snap);
    CHECK(static_cast<int>(snap) == 23 && std::string(info.word) == "snap" && effectFromWord("snap") == snap && std::string(info.name) == "SNAP");
    CHECK(info.family == EffectFamily::Level && effectBus(snap) == -1 && info.params == 3 && effectMixParam(snap) == 2 && effectMeterParam(snap) == -1);
    CHECK(std::string(info.paramNames[0]) == "ATTACK" && std::string(info.paramNames[1]) == "SUSTAIN" && std::string(info.paramNames[2]) == "MIX");
    CHECK(reads(snap, 0, 0.75f) == "+50%" && reads(snap, 0, 0.5f) == "0%" && reads(snap, 1, 0.f) == "-100%" && reads(snap, 2, 0.4f) == "40%");
    CHECK(effectCarryFrom(EffectKind::Comp, snap, 2) == 3 && effectCarryValue(EffectKind::Comp, 3, snap, 2, 0.45f) == 0.45f && effectCarryFrom(EffectKind::Limiter, snap, 0) == -1);
    CHECK(effectTypes(EffectKind::Comp) == 5 && effectTypeAt(EffectKind::Comp, 2) == EffectKind::Limiter && effectTypeAt(EffectKind::Comp, 3) == snap &&
          effectTypeAt(EffectKind::Comp, 4) == EffectKind::Master);

    // ON A DRUM: what it does to the first millisecond of each hit, 4 to 6 ms in, 20 to 40 ms in, and the tail
    // 100 to 250 ms in.
    {
        struct Row { float attack, sustain; double first, early, later, tail; };
        Row rows[5] = {{1.f, 0.5f}, {0.f, 0.5f}, {0.5f, 1.f}, {0.5f, 0.f}, {0.5f, 0.5f}};
        for (Row& r : rows) {
            r.first = snapOnAHit(r.attack, r.sustain, 0.0, 1.0), r.early = snapOnAHit(r.attack, r.sustain, 4.0, 6.0);
            r.later = snapOnAHit(r.attack, r.sustain, 20.0, 40.0), r.tail = snapOnAHit(r.attack, r.sustain, 100.0, 250.0);
            SAY("snap     ATTACK %-5s SUSTAIN %-5s a hit: first ms %+.2f dB, 4-6 ms %+.2f, 20-40 ms %+.2f, 100-250 ms %+.2f\n", reads(snap, 0, r.attack).c_str(), reads(snap, 1, r.sustain).c_str(), r.first, r.early, r.later, r.tail);
        }
        // Read over 14 ms (2026-11-25), a hit is shaped within 0.3 dB of what it was before, each stretch of each row
        // (the most, 0.27 dB, at 20 to 40 ms with ATTACK +100%: the start is followed 14 ms longer; at 15 ms it was 0.32):
        const double before[5][4] = {{12.00, 7.37, 0.73, 0.00}, {-12.96, -7.32, -0.65, 0.00}, {0.00, 0.00, 0.12, 6.01}, {0.00, 0.00, -0.11, -5.98}, {0.0, 0.0, 0.0, 0.0}};
        for (int k = 0; k < 5; ++k) {
            const double now[4] = {rows[k].first, rows[k].early, rows[k].later, rows[k].tail};
            for (int j = 0; j < 4; ++j) CHECK(std::fabs(now[j] - before[k][j]) < 0.3);
        }
        CHECK(rows[0].first > 11.0 && rows[0].first < 12.8 && rows[0].early > 6.5 && rows[0].early < 8.5 && rows[0].later < rows[0].early - 2.0 && std::fabs(rows[0].tail) < 0.5);
        CHECK(rows[1].first < -12.5 && rows[1].first > -14.0 && rows[1].early < -6.5 && rows[1].early > -8.5 && std::fabs(rows[1].tail) < 0.5);
        CHECK(rows[2].tail > 5.0 && rows[2].tail < 7.0 && std::fabs(rows[2].first) < 0.5);
        CHECK(rows[3].tail < -5.0 && rows[3].tail > -7.0 && std::fabs(rows[3].first) < 0.5);
        CHECK(rows[4].first == 0.0 && rows[4].tail == 0.0);
        // A QUIET DRUM is shaped as a loud one: the same hit 40 dB down (it listens to how the sound moves, not how loud it is).
        const double quietFirst = snapOnAHit(1.f, 0.5f, 0.0, 1.0, 1.f, 0.008), quietTail = snapOnAHit(0.5f, 1.f, 100.0, 250.0, 1.f, 0.008);
        SAY("snap     the hit 40 dB down: first ms %+.2f dB, tail %+.2f dB (at 0.8: %+.2f, %+.2f)\n", quietFirst, quietTail, rows[0].first, rows[2].tail);
        CHECK(std::fabs(quietFirst - rows[0].first) < 0.5 && std::fabs(quietTail - rows[2].tail) < 0.5);
        // MIX 50% is half of it, laid under the plain sound (not late: the two add up).
        const double half = snapOnAHit(1.f, 0.5f, 0.0, 1.0, 0.5f), want = 20.0 * std::log10(0.5 + 0.5 * std::pow(10.0, rows[0].first / 20.0));
        SAY("snap     MIX 50%%, ATTACK +100%%: the first ms %+.2f dB (the two added: %+.2f)\n", half, want);
        CHECK(std::fabs(half - want) < 0.5);
    }
    // ...ON BOTH SIDES, at every MIX between: the same drum on left and right comes out the same on both, to the
    // bit (a right side that dropped the plain sound at MIX 50% was 6 dB quiet, and the checks above, on the
    // left, did not hear it). And the right side at MIX 50% is the plain sound and the shaped one added, halved.
    for (float mix : {0.25f, 0.5f, 0.8f}) {
        Stereo io(48000), shaped(48000);
        Noise noise(23u);
        for (std::size_t i = 0; i < io.frames(); ++i) io.l[i] = io.r[i] = static_cast<float>(0.8 * std::pow(10.0, -3.0 * static_cast<double>(i % 12000) / 48000.0 / 0.3)) * noise.next();
        shaped = io;
        const Stereo in = io;
        std::unique_ptr<Effect> e = fresh(snap, 1.f, 0.f, mix), full = fresh(snap, 1.f, 0.f, 1.f);
        through(*e, io);
        through(*full, shaped);
        double worst = 0.0;
        for (std::size_t i = 0; i < io.frames(); ++i) worst = std::fmax(worst, std::fabs(static_cast<double>(io.r[i]) - (in.r[i] + mix * (static_cast<double>(shaped.r[i]) - in.r[i]))));
        SAY("snap     MIX %.0f%%: left and right %s; the right off the plain and the shaped laid together by %.1e\n", mix * 100.0, io.l == io.r ? "the same" : "APART", worst);
        CHECK(io.l == io.r && worst < 1e-5);
    }
    // A STEADY SOUND IS LEFT ALONE: a sine at half scale, every end of ATTACK and SUSTAIN, after its first half
    // second, within 0.5 dB of what went in, and not bent (harmonics 2 to 9). Since the level is read over 14 ms
    // (2026-11-25) a note's peaks are always in view, so on any note over 36 Hz the reading holds still and nothing is
    // bent. Before, it fell between the peaks: 40 Hz read -22.7 to -28.5 dB under the note, 50 Hz -24.7 to -30.1
    // (SUSTAIN +100%: -27.5, about 4%, a buzz), 100 Hz -32.5 to -36.2, 1 kHz -69 to -71. Under 36 Hz the peaks are
    // further apart than the window: bent there, less than before (30 Hz at SUSTAIN +100%: -23.6 before, -49 now).
    for (double hz : {40.0, 50.0, 100.0, 1000.0})
        for (float a : {0.f, 1.f})
            for (float s : {0.f, 1.f}) {
                std::unique_ptr<Effect> e = fresh(snap, a, s, 1.f);
                const double level = levelAt(*e, hz, 0.5);
                const double bent = underTheNote(*e, static_cast<int>(hz), 0.5);
                SAY("snap     a steady %4.0f Hz sine, ATTACK %-5s SUSTAIN %-5s: %+.2f dB, harmonics %.1f dB\n", hz, reads(snap, 0, a).c_str(), reads(snap, 1, s).c_str(), level, bent);
                CHECK(std::fabs(level) < 0.5 && bent < -100.0);
            }
    {
        std::unique_ptr<Effect> held = fresh(snap, 0.5f, 1.f, 1.f);
        const double at50 = underTheNote(*held, 50, 0.5), at30 = underTheNote(*held, 30, 0.5);
        SAY("snap     SUSTAIN +100%%: a 50 Hz sine's harmonics %.1f dB (-27.5 before the window); 30 Hz, past it, %.1f (-23.6)\n", at50, at30);
        CHECK(at50 < -100.0 && at30 > -90.0);
    }
    // AN 808'S TAIL: a 50 Hz note at half scale falling 29 dB a second, SUSTAIN +100%. SNAP follows its fall, but should
    // not move within a turn: how far the gain moves within each turn, the straight line through it (the fall itself)
    // taken out, averaged over the turns from 0.2 to 0.83 s. Before the window: 2.26 dB (100 Hz 0.93), a wobble at the
    // note's own rate; now 0.19 (0.07): the reading steps down once a turn as the note falls.
    for (double hz : {50.0, 100.0}) {
        std::unique_ptr<Effect> e = fresh(snap, 0.5f, 1.f, 1.f);
        const double wobble = wobbleOnAFallingNote(*e, hz);
        SAY("snap     SUSTAIN +100%%, a falling %3.0f Hz note: the gain moves %.3f dB within each turn\n", hz, wobble);
        CHECK(wobble < (hz < 75.0 ? 0.3 : 0.1));
    }
    // A FAST ROLL: two hits (each 3 ms of noise falling away, as loud) some way apart, ATTACK +100%. How far the second
    // one turns the sound up in its first millisecond, beyond what SNAP does there to the first alone. Under 14 ms apart
    // it is in the window of the first and is read as part of it (a flam, a very fast roll): next to nothing. Further
    // apart it is a hit of its own, if less of one than before the window: the first is read 14 ms longer, so the
    // second starts from higher. Before: 5 ms +0.51 dB, 10 ms +0.70, 15 ms +1.37, 20 ms +1.70, 31 ms (a ratchet of four
    // at 120 BPM) +1.75, 40 ms +2.19, 125 ms (sixteenths at 120 BPM) +9.52. Now: +0.21, +0.08, +0.24, +0.44, +0.67,
    // +0.84, +8.10.
    {
        const double apart[7] = {5.0, 10.0, 15.0, 20.0, 31.25, 40.0, 125.0};
        double second[7] = {};
        for (int k = 0; k < 7; ++k) second[k] = snapOnTwoHits(apart[k]);
        SAY("snap     ATTACK +100%%, the second of two hits turns its first ms up: %+.2f dB 5 ms after the first, %+.2f 10 ms, %+.2f 15 ms, %+.2f 20 ms, %+.2f 31 ms, %+.2f 40 ms, %+.2f 125 ms\n",
            second[0], second[1], second[2], second[3], second[4], second[5], second[6]);
        CHECK(second[0] < 0.3 && second[1] < 0.3 && second[3] > 0.3 && second[4] > 0.5 && second[6] > 7.5 && second[6] < 9.0);
    }
    // ...AND A BUSY PATTERN, each hit over the tail of the one before: the tail is read 14 ms late, so a little higher,
    // and the next hit starts from there. The first ms of each hit, ATTACK +100% / +50%: sixteenths at 120 BPM (125 ms)
    // +3.33 dB / +1.58 (before the window +4.33 / +2.07), eighths (250 ms) +10.52 / +5.20 (+11.00 / +5.45). A hit on its
    // own (the rows above) is shaped as before.
    {
        const double sixteenths = snapOnARoll(1.f, 125.0), half = snapOnARoll(0.75f, 125.0), eighths = snapOnARoll(1.f, 250.0);
        SAY("snap     a busy pattern, the first ms of each hit: sixteenths %+.2f dB (ATTACK +100%%), %+.2f (+50%%); eighths %+.2f (+100%%)\n", sixteenths, half, eighths);
        CHECK(std::fabs(sixteenths - 3.33) < 0.1 && std::fabs(half - 1.58) < 0.1 && std::fabs(eighths - 10.52) < 0.1);
    }
    // reset() IS THE SAME AS NEW, the window included: one reset in the middle of a loud low note (the window full of
    // its peaks) shapes quiet hits as one fresh from the box does, to the bit.
    {
        std::unique_ptr<Effect> used = fresh(snap, 1.f, 1.f, 1.f), made = fresh(snap, 1.f, 1.f, 1.f);
        Stereo loud(4800), a(9600), b(9600);
        loud.l = loud.r = sineOf(50.0, 0.5, loud.frames());
        through(*used, loud);
        used->reset();
        Noise noise(9u);
        for (std::size_t i = 0; i < a.frames(); ++i) a.l[i] = a.r[i] = static_cast<float>(0.01 * std::exp(-static_cast<double>(i % 2400) / 144.0)) * noise.next();
        b = a;
        through(*used, a);
        through(*made, b);
        CHECK(a.l == b.l && a.r == b.r && rmsOf(b.l) > 1e-4);
    }
    // ...AND ASLEEP IT FORGETS THE WINDOW: it can fall asleep within 14 ms of sound too faint to keep (under kQuiet), so
    // the window still holds it; woken by a sound fainter still, it plays as one fresh from the box, to the bit.
    {
        std::unique_ptr<Effect> slept = fresh(snap, 1.f, 1.f, 1.f), box = fresh(snap, 1.f, 1.f, 1.f);
        Stereo before(160), a(2400), b(2400);
        for (std::size_t i = 0; i < 128; ++i) before.l[i] = before.r[i] = 9e-13f; // then 32 zeros: asleep at the tick's end
        through(*slept, before);
        Noise noise(4u);
        for (std::size_t i = 0; i < a.frames(); ++i) a.l[i] = a.r[i] = 3e-13f * noise.next();
        b = a;
        through(*slept, a);
        through(*box, b);
        CHECK(a.l == b.l && a.r == b.r && before.l[159] == 0.f);
    }
    // LEFT AND RIGHT TOGETHER: a hit on one side turns a steady other side up with it (either way round).
    for (int side = 0; side < 2; ++side) {
        std::unique_ptr<Effect> e = fresh(snap, 1.f, 0.5f, 1.f);
        Stereo io(48000);
        io.r = sineOf(440.0, 0.1, 48000);
        Noise noise(2u);
        for (std::size_t i = 24000; i < 24480; ++i) io.l[i] = 0.8f * noise.next();
        if (side) std::swap(io.l, io.r);
        through(*e, io);
        Stereo in(48000);
        in.r = sineOf(440.0, 0.1, 48000);
        if (side) std::swap(io.l, io.r);
        SAY("snap     a hit on the left alone: the right's first ms %.2f times, before it %.4f times\n", rmsOf(io.r, 24000, 24048) / rmsOf(in.r, 24000, 24048), rmsOf(io.r, 12000, 20000) / rmsOf(in.r, 12000, 20000));
        CHECK(rmsOf(io.r, 24000, 24048) > 1.5 * rmsOf(in.r, 24000, 24048) && std::fabs(rmsOf(io.r, 12000, 20000) / rmsOf(in.r, 12000, 20000) - 1.0) < 0.01);
    }
    {
        const float faintAt[4] = {1.f, 1.f, 1.f, 0.f};
        CHECK(faintAfterANote(snap, faintAt));
        const float at[4] = {1.f, 0.f, 0.f, 0.f};
        const MixGot g = mixGlides(snap, at);
        CHECK(g.early > 0.01 && g.early < 0.2 && g.later > 0.9 && std::fabs(g.late - 1.0) < 1e-4);
    }
    // (No turnedLands: a steady sine is what SNAP leaves alone, so a setting turned under one shows nothing.)
    // ATTACK AND SUSTAIN GLIDE, as MIX does: hits every 20 ms (each 3 ms of noise falling away), the setting turned from
    // 0 to its end at once after a second. How far it has got, laid against ones left at each, in the first 3 ms,
    // 60 to 80 ms after, and 300 to 400 ms after.
    for (int p = 0; p < 2; ++p) {
        Stereo ways[3];
        Noise noise(8u);
        std::vector<float> hits(48000 + 19200);
        for (std::size_t i = 0; i < hits.size(); ++i) hits[i] = static_cast<float>(0.5 * std::exp(-static_cast<double>(i % 960) / 144.0)) * noise.next();
        for (int way = 0; way < 3; ++way) { // 0 turned, 1 left at 0, 2 left at its end
            std::unique_ptr<Effect> e = fresh(snap, p == 0 ? (way == 2 ? 1.f : 0.5f) : 0.5f, p == 1 ? (way == 2 ? 1.f : 0.5f) : 0.5f, 1.f);
            ways[way] = Stereo(hits.size());
            ways[way].l = ways[way].r = hits;
            through(*e, ways[way], 0, 48000);
            if (way == 0) e->setParam(p, 1.f);
            through(*e, ways[way], 48000, ways[way].frames());
        }
        const auto got = [&](std::size_t from, std::size_t to) {
            double along = 0.0, size = 0.0;
            for (std::size_t i = from; i < to; ++i) {
                const double d = static_cast<double>(ways[2].l[i]) - ways[1].l[i];
                along += (static_cast<double>(ways[0].l[i]) - ways[1].l[i]) * d, size += d * d;
            }
            return size > 0.0 ? along / size : 0.0;
        };
        const double early = got(48000, 48000 + 144), later = got(48000 + 2880, 48000 + 3840), late = got(48000 + 14400, 48000 + 19200);
        SAY("snap     %s turned from 0 to its end at once under hits: %.3f of the way in 3 ms, %.4f at 60 to 80 ms, %.6f at 300 to 400 ms\n", info.paramNames[p], early, later, late);
        CHECK(early < 0.25 && later > 0.85 && std::fabs(late - 1.0) < 1e-4);
    }
    const float set[4] = {0.9f, 0.2f, 0.7f, 0.f}, other[4] = {0.1f, 1.f, 1.f, 0.f};
    tickCountsAsleep(snap, 0, 0.1f);
    const RulesSeen seen = holdsTheRules(snap, set, other, 1.5);
    SAY("snap     the last sample that is not zero %.4f s after a click\n", seen.lastAfterClick);
    CHECK(seen.lastAfterClick < 0.001); // nothing late, no tail
    for (int p = 0; p < 3; ++p) SAY("snap     turned at once %-9s down: step %.2f corner %.2f   up: step %.2f corner %.2f\n", info.paramNames[p], seen.stepDown[p], seen.cornerDown[p], seen.stepUp[p], seen.cornerUp[p]);
    // Each setting turned at once, end to end (down: step, corner; up: step, corner), against the steady sound:
    const double was[3][4] = {{1.00, 1.00, 1.00, 1.00}, {1.00, 1.00, 1.00, 1.00}, {1.00, 0.99, 1.00, 1.00}}; // (before the 14 ms window, 2026-11-25: {1.00, 1.00, 1.00, 0.92}, {1.00, 0.86, 1.00, 1.00}, {1.00, 0.94, 1.00, 1.00}: the steady sound wobbled more)
    for (int p = 0; p < 3; ++p) {
        CHECK(seen.stepDown[p] < 1.1 * was[p][0] && seen.cornerDown[p] < 1.1 * was[p][1]);
        CHECK(seen.stepUp[p] < 1.1 * was[p][2] && seen.cornerUp[p] < 1.1 * was[p][3]);
    }
}

// ---- FLANGER, ENSEMBLE, PHASER, TREMOLO: MOD's newer types ---------------------------------------

// A STEADY SINE'S LEVEL, in dB, at any pitch (levelAt's needs a whole number of hertz): two seconds of a sine at
// `amp` through `effect` (fresh), then the part at `hz` read over as many whole turns of it as fit in the last second.
static double steadyLevel(Effect& effect, double hz, double amp = 0.25, bool right = false) {
    Stereo io(2 * 48000);
    io.l = io.r = sineOf(hz, amp, io.frames());
    through(effect, io);
    const std::size_t count = static_cast<std::size_t>(std::floor(hz) * 48000.0 / hz + 0.5);
    const std::vector<float>& v = right ? io.r : io.l;
    return dB(partAt(v.data() + v.size() - count, count, hz) / amp);
}
// Noise in (both sides alike, `amp`), how loud it comes out against how loud it went in, in dB (after a second).
static double noiseGain(Effect& effect, double amp = 0.25, double seconds = 6.0) {
    Stereo io(static_cast<std::size_t>(seconds * 48000.0));
    Noise noise(77u);
    for (std::size_t i = 0; i < io.frames(); ++i) io.l[i] = io.r[i] = static_cast<float>(amp) * noise.next();
    const Stereo in = io;
    through(effect, io);
    return dB(rmsOf(io.l, 48000) / rmsOf(in.l, 48000));
}
static float modRate(double hz) { return static_cast<float>(std::log(hz / 0.1) / std::log(80.0)); } // the RATE setting for a speed
static float signedSet(double v) { return static_cast<float>((v + 1.0) / 2.0); }                    // the setting that reads v (-1 to 1)

// THE TYPES' NAMES, NUMBERS AND WORDS, and that each is MOD's.
static void modRow(EffectKind kind, int number, const char* word, const char* name, int index) {
    const EffectInfo& info = effectInfo(kind);
    CHECK(static_cast<int>(kind) == number && std::string(info.word) == word && effectFromWord(word) == kind && std::string(info.name) == name);
    CHECK(info.family == EffectFamily::Mod && effectBus(kind) == -1 && info.params == 4 && effectMeterParam(kind) == -1);
    CHECK(std::string(effectTypeName(kind)) == name && effectTypes(kind) == 6 && effectTypeIndex(kind) == index && effectTypeAt(EffectKind::Chorus, index) == kind);
}

static void testFlanger() {
    const EffectKind flanger = EffectKind::Flanger;
    const EffectInfo& info = effectInfo(flanger);
    modRow(flanger, 24, "flanger", "FLANGER", 1);
    CHECK(std::string(info.paramNames[0]) == "RATE" && std::string(info.paramNames[1]) == "DEPTH" && std::string(info.paramNames[2]) == "FEEDBACK" && std::string(info.paramNames[3]) == "MIX");
    for (int p = 0; p < 4; ++p) CHECK(effectChoices(flanger, p) == 0);
    CHECK(reads(flanger, 0, 0.f) == "0.10 HZ" && reads(flanger, 0, 1.f) == "8.0 HZ" && reads(flanger, 2, 0.f) == "-100%" && reads(flanger, 2, 0.5f) == "0%" && reads(flanger, 2, 0.9f) == "+80%");
    // RATE, DEPTH and MIX are CHORUS's, to the bit; FEEDBACK PHASER's.
    for (float v : {0.f, 0.13f, 0.5f, 1.f}) {
        CHECK(effectCarryValue(EffectKind::Chorus, 0, flanger, 0, v) == v && effectCarryValue(EffectKind::Chorus, 1, flanger, 1, v) == v && effectCarryValue(EffectKind::Chorus, 3, flanger, 3, v) == v);
        CHECK(effectCarryValue(EffectKind::Phaser, 2, flanger, 2, v) == v && effectCarryValue(flanger, 2, EffectKind::Phaser, 2, v) == v);
    }
    CHECK(effectCarryFrom(EffectKind::Chorus, flanger, 2) == -1); // CHORUS's TYPE is not FEEDBACK
    // THE SWEEP, BY ITSELF: at DEPTH 100% from 7.35 ms (its start) down to 0.35 ms half a turn on and back, by octaves;
    // at DEPTH 0 1.6 ms all the time; above 2 Hz narrower as 2 / rate.
    {
        const double longest = fx::flangerDelayMs(1.f, 0.f, 0.0), shortest = fx::flangerDelayMs(1.f, 0.f, 0.5);
        SAY("flanger  the sweep at DEPTH 100%%: %.3f to %.3f ms (%.2f octaves); at DEPTH 0 %.3f ms\n", longest, shortest, std::log2(longest / shortest), static_cast<double>(fx::flangerDelayMs(0.f, 0.f, 0.3)));
        CHECK(std::fabs(longest - 1.6 * std::pow(2.0, 2.2)) < 1e-4 && std::fabs(shortest - 1.6 / std::pow(2.0, 2.2)) < 1e-5 && fx::flangerDelayMs(0.f, 0.5f, 0.3) == 1.6f);
        CHECK(std::fabs(fx::flangerDelayMs(1.f, 0.f, 0.25) - 1.6) < 1e-5 && std::fabs(fx::flangerDelayMs(1.f, 0.f, 0.75) - 1.6) < 1e-5);
        // An even speed in octaves through the middle (rounded only at its turns): from 0.2 to 0.3 of a turn it moves
        // as far as from 0.15 to 0.2 and 0.3 to 0.35 together, to a hair. (A sine would move 0.2 to 0.3 faster: 1.38 times.)
        const auto oct = [](double at) { return std::log2(static_cast<double>(fx::flangerDelayMs(1.f, 0.f, at))); };
        const double middle = oct(0.2) - oct(0.3), sides = (oct(0.15) - oct(0.2)) + (oct(0.3) - oct(0.35));
        SAY("flanger  octaves moved 0.2 to 0.3 of a turn %.3f, 0.15 to 0.2 and 0.3 to 0.35 together %.3f\n", middle, sides);
        CHECK(middle > 0.0 && std::fabs(middle / sides - 1.0) < 0.15);
        // ...and ROUNDED AT ITS TURNS: the first 2% of a turn from the top moves under a quarter of what 2% does in the
        // middle (a plain triangle turns at once: a jump in pitch at each end of the sweep).
        const double top = oct(0.0) - oct(0.02), mid = oct(0.2) - oct(0.22);
        SAY("flanger  octaves moved in 2%% of a turn: from the top %.4f, in the middle %.4f\n", top, mid);
        CHECK(top < 0.25 * mid && top > 0.0);
        const double at4 = std::log2(fx::flangerDelayMs(1.f, modRate(4.0), 0.0) / 1.6);
        CHECK(std::fabs(at4 - 1.1) < 1e-3); // at 4 Hz half as far
    }
    // ...AND AS IT SOUNDS: clicks 25 ms apart, FEEDBACK 0, MIX 100% (each click and its copy half and half): where each
    // copy lands is where the sweep is, to a hundredth of an octave, at 0.24 Hz for eight seconds.
    {
        const float rate = 0.2f;
        const double hz = 0.1 * std::pow(80.0, static_cast<double>(rate));
        std::unique_ptr<Effect> e = fresh(flanger, rate, 1.f, 0.5f, 1.f);
        const Stereo out = clicksThrough(*e, 1200, 8.0);
        std::vector<double> sums;
        const std::vector<double> delays = delaysOf(out.l, 1200, 0.2, 24.0, &sums);
        double worst = 0.0, low = 1e9, high = 0.0, size = 0.0;
        for (std::size_t k = 0; k < delays.size(); ++k) {
            const double at = (static_cast<double>(k * 1200) + delays[k]) * hz / 48000.0;
            worst = std::fmax(worst, std::fabs(std::log2(delays[k] / (fx::flangerDelayMs(1.f, rate, at) * 48.0))));
            low = std::fmin(low, delays[k]), high = std::fmax(high, delays[k]);
            size = std::fmax(size, std::fabs(sums[k] / 0.5 - 1.0));
        }
        // (A copy read from a moving delay is squeezed or stretched, so its size is not quite 0.5: 1.6% at most here.)
        SAY("flanger  clicks at 0.24 Hz: the copy %.1f to %.1f samples late, off the sweep by %.4f octaves at worst; its size off 0.5 by %.4f of it\n", low, high, worst, size);
        CHECK(worst < 0.01 && low < 17.5 && high > 350.0 && out.l == out.r && size < 0.02);
    }
    // FEEDBACK: at DEPTH 0 (1.6 ms, 76.8 samples), each time round 0.95 of the last at +100%, -0.95 at -100%; the first
    // copy is scaled so that noise comes out about as loud at any FEEDBACK (sqrt(1 - 0.95^2) = 0.312).
    for (int sign = -1; sign <= 1; sign += 2) {
        std::unique_ptr<Effect> e = fresh(flanger, 0.2f, 0.f, sign > 0 ? 1.f : 0.f, 1.f);
        const std::vector<float> ir = impulseOf(*e, 0.1);
        double first = 0.0, second = 0.0;
        for (std::size_t i = 60; i < 100; ++i) first += ir[i];
        for (std::size_t i = 140; i < 170; ++i) second += ir[i];
        SAY("flanger  FEEDBACK %+d%%: the copy %.4f (0.5 x 0.312), the next %.4f of it\n", sign * 100, first, second / first);
        CHECK(std::fabs(first - 0.5 * std::sqrt(1.0 - 0.95 * 0.95)) < 1e-4 && std::fabs(second / first - sign * 0.95) < 2e-3 && ir[0] == 0.5f);
    }
    // THE NOTCHES: at DEPTH 0, FEEDBACK 0, MIX 100%, a sine at 312.5 Hz (half a wave in 1.6 ms) is gone, one at 625 Hz is
    // whole; at MIX 50% the notch is 9.5 dB down (0.75 and 0.25 laid against each other).
    {
        std::unique_ptr<Effect> a = fresh(flanger, 0.2f, 0.f, 0.5f, 1.f), b = fresh(flanger, 0.2f, 0.f, 0.5f, 1.f), c = fresh(flanger, 0.2f, 0.f, 0.5f, 0.5f);
        const double notch = steadyLevel(*a, 312.5), peak = steadyLevel(*b, 625.0), half = steadyLevel(*c, 312.5);
        SAY("flanger  DEPTH 0: 312.5 Hz %.1f dB, 625 Hz %.2f dB; at MIX 50%% 312.5 Hz %.2f dB\n", notch, peak, half);
        CHECK(notch < -40.0 && std::fabs(peak) < 0.1 && std::fabs(half - dB(0.5)) < 0.1);
    }
    // ABOUT AS LOUD AT ANY FEEDBACK: noise at the usual sweep, MIX 100%.
    {
        // (Half and half, a comb's notches take half the power away: -3 dB is the plain flanger at FEEDBACK 0.)
        double gain[3];
        for (int f = 0; f < 3; ++f) {
            std::unique_ptr<Effect> e = fresh(flanger, -1.f, -1.f, 0.5f * f, 1.f);
            gain[f] = noiseGain(*e);
        }
        SAY("flanger  noise at FEEDBACK -100 / 0 / +100%%: %+.2f / %+.2f / %+.2f dB\n", gain[0], gain[1], gain[2]);
        for (double g : gain) CHECK(g > -5.0 && g < -2.5);
    }
    // BOTH SIDES SWEEP TOGETHER, and each keeps to itself: noise on the left alone leaves the right silent.
    {
        std::unique_ptr<Effect> e = fresh(flanger);
        Stereo io(48000);
        Noise noise(3u);
        for (float& v : io.l) v = 0.3f * noise.next();
        through(*e, io);
        CHECK(peakOf(io.r) == 0.f && rmsOf(io.l) > 0.05);
    }
    // THE PITCH NEVER BENDS MORE THAN AT 2 HZ, NOT EVEN AS RATE OR DEPTH IS THROWN: a slow saw through it (FEEDBACK 0,
    // MIX 100%) comes out as itself less half its slope times the delay, so the delay is read off every sample, and how
    // fast it moves is the bend (0.1 samples a sample is 10% sharp or flat). At rest at 2 Hz, DEPTH 100%, is the most;
    // RATE thrown from 0.1 to 8 Hz, and DEPTH from 0 to 100% at 8 Hz, stay under it. (Before the sweep's reach was
    // held to its whole way in a second, and the sweep's speed to what that reach allows, RATE thrown so moved the delay 0.33 samples a sample for 25 ms as the
    // sweep closed up: five semitones.)
    {
        const auto bendOf = [&](float rate0, float depth0, float rate1, float depth1, double* afterwards, std::size_t change = 2 * 48000) {
            std::unique_ptr<Effect> e = fresh(flanger, rate0, depth0, 0.5f, 1.f);
            const std::size_t period = 4800;
            Stereo io(change + 2 * 48000);
            for (std::size_t n = 0; n < io.frames(); ++n) io.l[n] = io.r[n] = -0.5f + static_cast<float>(n % period) / static_cast<float>(period);
            const std::vector<float> in = io.l;
            through(*e, io, 0, change);
            e->setParam(0, rate1);
            e->setParam(1, depth1);
            through(*e, io, change, io.frames());
            double most = 0.0, prev = -1.0;
            *afterwards = 0.0;
            for (std::size_t n = 48000; n < io.frames(); ++n) {
                if (n % period < 400) {
                    prev = -1.0;
                    continue;
                }
                const double delay = 2.0 * static_cast<double>(period) * (static_cast<double>(in[n]) - io.l[n]);
                if (prev >= 0.0) {
                    const double speed = std::fabs(delay - prev);
                    if (n >= change) most = std::fmax(most, speed);
                    if (n >= change + 48000) *afterwards = std::fmax(*afterwards, speed);
                }
                prev = delay;
            }
            return most;
        };
        double at2 = 0.0, rest8 = 0.0, restDepth = 0.0;
        bendOf(modRate(2.0), 1.f, modRate(2.0), 1.f, &at2);
        const double rateThrown = bendOf(0.f, 1.f, 1.f, 1.f, &rest8), rateBack = bendOf(1.f, 1.f, 0.f, 1.f, &restDepth);
        const double depthThrown = bendOf(1.f, 0.f, 1.f, 1.f, &restDepth);
        SAY("flanger  the delay's speed (samples a sample): at rest at 2 Hz %.4f; RATE 0.1 to 8 Hz at once %.4f (at rest after %.4f); 8 to 0.1 Hz %.4f; DEPTH 0 to 100%% at 8 Hz %.4f\n", at2, rateThrown, rest8, rateBack, depthThrown);
        CHECK(at2 > 0.05 && rest8 > 0.4 * at2 && rest8 < 1.05 * at2);
        CHECK(rateThrown < at2 && rateBack < at2 && depthThrown < at2);
        // The reach moves its whole way in a second, no faster: DEPTH 0 to 100% at 0.1 Hz, turned at the top of a turn
        // (ten seconds in: the sweep itself barely moving, at its long end) bends the pitch about half a percent. (Its
        // whole way in a third of a second, or in two, is caught.)
        double slow = 0.0;
        const double depthSlow = bendOf(0.f, 0.f, 0.f, 1.f, &slow, 10 * 48000);
        SAY("flanger  DEPTH 0 to 100%% at 0.1 Hz: the delay's speed %.4f\n", depthSlow);
        CHECK(depthSlow > 0.0035 && depthSlow < 0.009); // (0.0051)
        // ...and it LANDS, to the bit: DEPTH turned from 70% to 10% sounds, a second on, as one made at 10%.
        std::unique_ptr<Effect> turned = fresh(flanger), made = fresh(flanger, -1.f, 0.1f);
        Stereo a(3 * 48000), b(3 * 48000);
        a.l = a.r = b.l = b.r = sineOf(220.0, 0.5, a.frames());
        through(*turned, a, 0, 48000);
        turned->setParam(1, 0.1f);
        through(*turned, a, 48000, a.frames());
        through(*made, b);
        bool same = true;
        for (std::size_t i = 2 * 48000 + 24000; i < a.frames(); ++i) same = same && a.l[i] == b.l[i];
        CHECK(same);
    }
    const float faintAt[4] = {0.3f, 1.f, 1.f, 1.f};
    CHECK(faintAfterANote(flanger, faintAt));
    const float at[4] = {0.3f, 0.7f, 0.8f, 0.f};
    const MixGot g = mixGlides(flanger, at);
    CHECK(g.early > 0.01 && g.early < 0.2 && g.later > 0.9 && std::fabs(g.late - 1.0) < 1e-4);
    turnedLands(flanger, 0); // (RATE: the sweep is somewhere else by then)
    tickCountsAsleep(flanger, 1, 0.1f);
    const float set[4] = {0.5f, 0.9f, 1.f, 0.7f}, other[4] = {0.1f, 0.2f, 0.f, 1.f};
    const RulesSeen seen = holdsTheRules(flanger, set, other, 6.5);
    SAY("flanger  the last sample that is not zero %.3f s after a click (FEEDBACK +100%%)\n", seen.lastAfterClick);
    CHECK(seen.lastAfterClick > 0.5 && seen.lastAfterClick < 2.5);
    for (int p = 0; p < 4; ++p) {
        SAY("flanger  turned at once %-9s down: step %.2f corner %.2f   up: step %.2f corner %.2f\n", info.paramNames[p], seen.stepDown[p], seen.cornerDown[p], seen.stepUp[p], seen.cornerUp[p]);
        CHECK(seen.stepDown[p] < 1.5 && seen.stepUp[p] < 1.5 && seen.cornerDown[p] < 3.0 && seen.cornerUp[p] < 3.0);
    }
}

static void testEnsemble() {
    const EffectKind ensemble = EffectKind::Ensemble;
    const EffectInfo& info = effectInfo(ensemble);
    modRow(ensemble, 25, "ensemble", "ENSEMBLE", 2);
    CHECK(std::string(info.paramNames[0]) == "RATE" && std::string(info.paramNames[1]) == "DEPTH" && std::string(info.paramNames[2]) == "SPREAD" && std::string(info.paramNames[3]) == "MIX");
    for (int p = 0; p < 4; ++p) CHECK(effectChoices(ensemble, p) == 0);
    CHECK(reads(ensemble, 0, 0.4f) == "0.58 HZ" && reads(ensemble, 2, 0.7f) == "70%");
    for (float v : {0.f, 0.37f, 1.f}) {
        CHECK(effectCarryValue(EffectKind::Chorus, 0, ensemble, 0, v) == v && effectCarryValue(EffectKind::Flanger, 3, ensemble, 3, v) == v);
        CHECK(effectCarryValue(EffectKind::Tremolo, 3, ensemble, 2, v) == v && effectCarryValue(ensemble, 2, EffectKind::Tremolo, 3, v) == v); // SPREAD
    }
    // THE THREE COPIES, BY CLICKS 20 ms APART (MIX 100%: the plain click, then the three, darkened). Where their weight
    // is centred never moves (a third of a turn apart, they always pull against each other: the pitch stays the
    // sound's own), while they spread: their spread squared, over that at DEPTH 0, averages (swirl^2 + shimmer^2) / 2
    // and swings by swirl x shimmer either way as the two waves pass each other. CHORUS's ENSEMBLE, laid against it,
    // moves its centre (each copy at its own speed).
    const auto cluster = [](Effect& e, double seconds, std::vector<double>& centre, std::vector<double>& spread) {
        const Stereo out = clicksThrough(e, 960, seconds);
        centre.clear(), spread.clear();
        for (std::size_t c = 0; c + 960 <= out.frames(); c += 960) {
            double sum = 0.0, moment = 0.0, second = 0.0;
            for (std::size_t i = 4 * 48; i < 19 * 48; ++i) sum += out.l[c + i], moment += static_cast<double>(i) * out.l[c + i];
            const double mid = moment / sum;
            for (std::size_t i = 4 * 48; i < 19 * 48; ++i) second += (static_cast<double>(i) - mid) * (static_cast<double>(i) - mid) * out.l[c + i];
            centre.push_back(mid), spread.push_back(second / sum);
        }
    };
    {
        std::vector<double> c0, s0, c1, s1, c2, s2, cc, sc;
        std::unique_ptr<Effect> still = fresh(ensemble, 0.4f, 0.f, 0.f, 1.f), slow = fresh(ensemble, 0.4f, 1.f, 0.f, 1.f), fast = fresh(ensemble, 1.f, 1.f, 0.f, 1.f);
        std::unique_ptr<Effect> chorus = fresh(EffectKind::Chorus, 0.4f, 1.f, 0.3f, 1.f);
        cluster(*still, 4.0, c0, s0);
        cluster(*slow, 12.0, c1, s1);
        cluster(*fast, 12.0, c2, s2);
        cluster(*chorus, 12.0, cc, sc);
        const auto range = [](const std::vector<double>& v, double& lo, double& hi, double& mean) {
            lo = 1e30, hi = -1e30, mean = 0.0;
            for (std::size_t i = 25; i < v.size(); ++i) lo = std::fmin(lo, v[i]), hi = std::fmax(hi, v[i]), mean += v[i];
            mean /= static_cast<double>(v.size() - 25);
        };
        double lo0, hi0, m0, clo1, chi1, cm1, slo1, shi1, sm1, clo2, chi2, cm2, slo2, shi2, sm2, clc, chc, cmc, d1, d2, d3;
        range(c0, lo0, hi0, m0), range(s0, d1, d2, d3);
        const double base = d3;
        range(c1, clo1, chi1, cm1), range(s1, slo1, shi1, sm1);
        range(c2, clo2, chi2, cm2), range(s2, slo2, shi2, sm2);
        range(cc, clc, chc, cmc);
        // The swings, in samples: at 0.58 Hz 1.8 ms and 0.14 ms (its shimmer at 5.6 Hz, under 6 Hz); at 8 Hz the swirl
        // 1.8 ms / 8 and the shimmer, at 10 Hz, 0.14 ms x 6 / 10.
        const double sw1 = 86.4, sh1 = 6.72, sw2 = 86.4 / 8.0, sh2 = 6.72 * 0.6;
        SAY("ensemble DEPTH 0: centred %.2f samples late (moves %.3f), spread^2 %.2f\n", m0, hi0 - lo0, base);
        SAY("ensemble DEPTH 100%%, 0.58 Hz: the centre moves %.3f samples; spread^2 over DEPTH 0 %.1f (%.1f to %.1f), wanted %.1f, +-%.1f\n", chi1 - clo1, sm1 - base, slo1 - base, shi1 - base, (sw1 * sw1 + sh1 * sh1) / 2, sw1 * sh1);
        SAY("ensemble DEPTH 100%%, 8 Hz: the centre moves %.3f samples; spread^2 over DEPTH 0 %.1f (%.1f to %.1f), wanted %.1f, +-%.1f\n", chi2 - clo2, sm2 - base, slo2 - base, shi2 - base, (sw2 * sw2 + sh2 * sh2) / 2, sw2 * sh2);
        SAY("ensemble CHORUS's ENSEMBLE at DEPTH 100%%: its centre moves %.1f samples\n", chc - clc);
        CHECK(std::fabs(m0 - 9.0 * 48.0 - 0.4 / 0.6) < 0.05 && hi0 - lo0 < 1e-3); // (the high cut's own lateness: 0.67 of a sample)
        CHECK(chi1 - clo1 < 1.5 && chi2 - clo2 < 1.5 && chc - clc > 100.0); // (a copy read from a moving delay is squeezed: its centre a hair off)
        CHECK(std::fabs((sm1 - base) / ((sw1 * sw1 + sh1 * sh1) / 2) - 1.0) < 0.05 && std::fabs((shi1 - slo1) / (2 * sw1 * sh1) - 1.0) < 0.15);
        CHECK(std::fabs((sm2 - base) / ((sw2 * sw2 + sh2 * sh2) / 2) - 1.0) < 0.05 && std::fabs((shi2 - slo2) / (2 * sw2 * sh2) - 1.0) < 0.15);
    }
    // SPREAD: the same sound on both sides comes out the same at 0, to the bit; at 100% the right's copies swing the other
    // way, so the two sides' copies are far less alike (the plain sound is the same on both).
    {
        double was[3];
        for (int s = 0; s < 3; ++s) {
            std::unique_ptr<Effect> e = fresh(ensemble, 0.4f, 1.f, 0.5f * s, 1.f);
            Stereo io(4 * 48000);
            Noise noise(9u);
            for (std::size_t i = 0; i < io.frames(); ++i) io.l[i] = io.r[i] = 0.3f * noise.next();
            const Stereo in = io;
            through(*e, io);
            if (s == 0) CHECK(io.l == io.r);
            std::vector<float> wl(io.frames()), wr(io.frames());
            const float dry = std::cos(0.78539816f);
            for (std::size_t i = 0; i < io.frames(); ++i) wl[i] = io.l[i] - dry * in.l[i], wr[i] = io.r[i] - dry * in.r[i];
            was[s] = alike(wl, wr, 48000);
        }
        SAY("ensemble the copies, left against right (1 the same): SPREAD 0 %.3f, 50%% %.3f, 100%% %.3f\n", was[0], was[1], was[2]);
        CHECK(was[0] > 0.9999 && was[1] < 0.6 && was[2] < was[1]);
    }
    // DARKENED: the copies go through a gentle high cut from 7 kHz (the plain sound does not). What the copies add at
    // MIX 100%, DEPTH 0 (the output less the plain sound's 0.707): at 333 Hz about all of 0.707, at 12 kHz 0.56 of it.
    {
        const auto copies = [&](double hz) {
            std::unique_ptr<Effect> e = fresh(ensemble, 0.4f, 0.f, 0.f, 1.f);
            Stereo io(96000);
            io.l = io.r = sineOf(hz, 0.25, io.frames());
            const Stereo in = io;
            through(*e, io);
            std::vector<float> wet(io.frames());
            for (std::size_t i = 0; i < wet.size(); ++i) wet[i] = io.l[i] - 0.70710678f * in.l[i];
            const std::size_t count = static_cast<std::size_t>(std::floor(hz) * 48000.0 / hz + 0.5);
            return dB(partAt(wet.data() + wet.size() - count, count, hz) / (0.25 * 0.70710678));
        };
        const double low = copies(1000.0 / 3.0), high = copies(12000.0);
        SAY("ensemble DEPTH 0, MIX 100%%: the copies at 333 Hz %+.2f dB, at 12 kHz %+.2f dB (of the 0.707 they are given)\n", low, high);
        CHECK(std::fabs(low) < 0.1 && high < -4.5 && high > -5.5);
        // MIX is CHORUS's law: at 50% the plain sound cos(22.5 degrees) and the copies sin(22.5) (333 Hz: the copies three
        // turns late, in step): 0.924 + 0.383, +2.33 dB.
        std::unique_ptr<Effect> half = fresh(ensemble, 0.4f, 0.f, 0.f, 0.5f);
        const double at50 = steadyLevel(*half, 1000.0 / 3.0);
        SAY("ensemble DEPTH 0, MIX 50%%, 333 Hz: %+.3f dB (wanted %+.3f)\n", at50, dB(std::cos(kPi / 8.0) + std::sin(kPi / 8.0)));
        CHECK(std::fabs(at50 - dB(std::cos(kPi / 8.0) + std::sin(kPi / 8.0))) < 0.03);
    }
    // LOUDNESS: noise at its usual settings.
    {
        std::unique_ptr<Effect> e = fresh(ensemble);
        const double gain = noiseGain(*e);
        SAY("ensemble noise at its usual settings: %+.2f dB\n", gain);
        CHECK(gain > -3.0 && gain < -1.5); // (three copies unlike each other add to less than one: 1/3 each)
    }
    const float faintAt[4] = {0.4f, 1.f, 1.f, 1.f};
    CHECK(faintAfterANote(ensemble, faintAt));
    const float at[4] = {0.4f, 0.6f, 0.7f, 0.f};
    const MixGot g = mixGlides(ensemble, at);
    CHECK(g.early > 0.01 && g.early < 0.2 && g.later > 0.9 && std::fabs(g.late - 1.0) < 1e-4);
    turnedLands(ensemble, 0);
    tickCountsAsleep(ensemble, 1, 0.1f);
    const float set[4] = {0.6f, 0.9f, 1.f, 0.8f}, other[4] = {0.1f, 0.2f, 0.f, 1.f};
    const RulesSeen seen = holdsTheRules(ensemble, set, other, 5.5);
    SAY("ensemble the last sample that is not zero %.3f s after a click\n", seen.lastAfterClick);
    CHECK(seen.lastAfterClick < 0.05);
    for (int p = 0; p < 4; ++p) {
        SAY("ensemble turned at once %-9s down: step %.2f corner %.2f   up: step %.2f corner %.2f\n", info.paramNames[p], seen.stepDown[p], seen.cornerDown[p], seen.stepUp[p], seen.cornerUp[p]);
        CHECK(seen.stepDown[p] < 1.5 && seen.stepUp[p] < 1.5 && seen.cornerDown[p] < 3.0 && seen.cornerUp[p] < 3.0);
    }
}

// Where a six-stage phaser with its corner at `corner` notches: total turn 180, 540 and 900 degrees.
static double phaserNotch(double corner, int which) {
    const double g = std::tan(kPi * corner / 48000.0), deg = 15.0 * (2 * which + 1);
    return 48000.0 / kPi * std::atan(g * std::tan(deg * kPi / 180.0));
}

static void testPhaser() {
    const EffectKind phaser = EffectKind::Phaser;
    const EffectInfo& info = effectInfo(phaser);
    modRow(phaser, 26, "phaser", "PHASER", 3);
    CHECK(std::string(info.paramNames[0]) == "RATE" && std::string(info.paramNames[1]) == "DEPTH" && std::string(info.paramNames[2]) == "FEEDBACK" && std::string(info.paramNames[3]) == "MIX");
    for (int p = 0; p < 4; ++p) CHECK(effectChoices(phaser, p) == 0);
    CHECK(reads(phaser, 0, 0.3f) == "0.37 HZ" && reads(phaser, 2, 0.75f) == "+50%" && reads(phaser, 1, 0.8f) == "80%");
    // THREE NOTCHES at DEPTH 0 (the corner at 640 Hz), FEEDBACK 0, MIX 100%: at 171, 640 and 2390 Hz the sound is gone;
    // half way between (in turn: 360 and 720 degrees) it is whole.
    {
        double worst = -600.0, whole = 0.0;
        for (int k = 0; k < 3; ++k) {
            std::unique_ptr<Effect> e = fresh(phaser, 0.3f, 0.f, 0.5f, 1.f);
            const double hz = phaserNotch(640.0, k), level = steadyLevel(*e, hz);
            SAY("phaser   notch %d at %.1f Hz: %.1f dB\n", k + 1, hz, level);
            worst = std::fmax(worst, level);
        }
        for (double deg : {30.0, 60.0}) {
            std::unique_ptr<Effect> e = fresh(phaser, 0.3f, 0.f, 0.5f, 1.f);
            const double hz = 48000.0 / kPi * std::atan(std::tan(kPi * 640.0 / 48000.0) * std::tan(deg * kPi / 180.0)), level = steadyLevel(*e, hz);
            SAY("phaser   between at %.1f Hz: %+.3f dB\n", hz, level);
            whole = std::fmax(whole, std::fabs(level));
        }
        CHECK(worst < -40.0 && whole < 0.05);
    }
    // FEEDBACK at DEPTH 0: +100% makes the place between two notches (369 Hz) ring up, -100% takes it down.
    {
        double level[3];
        for (int f = 0; f < 3; ++f) {
            std::unique_ptr<Effect> e = fresh(phaser, 0.3f, 0.f, 0.5f * f, 1.f);
            level[f] = steadyLevel(*e, 48000.0 / kPi * std::atan(std::tan(kPi * 640.0 / 48000.0) * std::tan(kPi / 6.0)));
        }
        // 0.5 + 0.5 x 0.436 / (1 -+ 0.9): +8.6 dB, -4.2 dB.
        SAY("phaser   between two notches at FEEDBACK -100 / 0 / +100%%: %+.2f / %+.2f / %+.2f dB\n", level[0], level[1], level[2]);
        // (Measured 7.8 and -4.2: the loop's one sample of lateness moves the ringing a hair off that place.)
        CHECK(std::fabs(level[2] - dB(0.5 + 0.5 * std::sqrt(0.19) / 0.1)) < 1.0 && std::fabs(level[0] - dB(0.5 + 0.5 * std::sqrt(0.19) / 1.9)) < 0.2 && std::fabs(level[1]) < 0.05);
    }
    // THE SWEEP: a 640 Hz sine at DEPTH 100%, 1 Hz: notches pass it, so its level falls deep and comes back; the right
    // side does the same a quarter of a second after the left (a quarter turn behind).
    {
        std::unique_ptr<Effect> e = fresh(phaser, modRate(1.0), 1.f, 0.5f, 1.f);
        Stereo io(6 * 48000);
        io.l = io.r = sineOf(640.0, 0.25, io.frames());
        through(*e, io);
        // The level, in 5 ms pieces (about three turns of the sine each), from the second second on.
        std::vector<double> el, er;
        for (std::size_t at = 48000; at + 240 <= io.frames(); at += 240) el.push_back(rmsOf(io.l, at, at + 240)), er.push_back(rmsOf(io.r, at, at + 240));
        double lo = 1e9, hi = 0.0;
        for (double v : el) lo = std::fmin(lo, v), hi = std::fmax(hi, v);
        // The lag that lays the right's levels on the left's best, in pieces.
        int best = 0;
        double bestErr = 1e30;
        for (int lag = 0; lag < 200; ++lag) {
            double err = 0.0;
            for (std::size_t i = 0; i + lag < er.size() && i < 600; ++i) err += (el[i] - er[i + lag]) * (el[i] - er[i + lag]);
            if (err < bestErr) bestErr = err, best = lag;
        }
        SAY("phaser   640 Hz at DEPTH 100%%, 1 Hz: from %.1f to %+.1f dB; the right %.3f s behind\n", dB(lo / (0.25 * 0.7071)), dB(hi / (0.25 * 0.7071)), best * 0.005);
        CHECK(dB(lo / (0.25 * 0.7071)) < -25.0 && dB(hi / (0.25 * 0.7071)) > -0.5 && std::abs(best - 50) <= 1);
    }
    // ABOUT AS LOUD AT ANY FEEDBACK: noise at the usual sweep, MIX 100%.
    {
        double gain[3];
        for (int f = 0; f < 3; ++f) {
            std::unique_ptr<Effect> e = fresh(phaser, -1.f, -1.f, 0.5f * f, 1.f);
            gain[f] = noiseGain(*e);
        }
        SAY("phaser   noise at FEEDBACK -100 / 0 / +100%%: %+.2f / %+.2f / %+.2f dB\n", gain[0], gain[1], gain[2]);
        for (double g : gain) CHECK(g > -4.0 && g < 1.0);
    }
    for (float v : {0.f, 0.37f, 1.f}) CHECK(effectCarryValue(EffectKind::Ensemble, 1, phaser, 1, v) == v && effectCarryValue(phaser, 0, EffectKind::Chorus, 0, v) == v);
    // EACH SIDE KEEPS TO ITSELF, its feedback too: noise on the left alone (FEEDBACK +100%) leaves the right silent.
    {
        std::unique_ptr<Effect> e = fresh(phaser, 0.3f, 0.8f, 1.f, 1.f);
        Stereo io(48000);
        Noise noise(3u);
        for (float& v : io.l) v = 0.3f * noise.next();
        through(*e, io);
        CHECK(peakOf(io.r) == 0.f && rmsOf(io.l) > 0.05);
    }
    const float faintAt[4] = {0.3f, 1.f, 1.f, 1.f};
    CHECK(faintAfterANote(phaser, faintAt));
    const float at[4] = {0.3f, 0.8f, 0.75f, 0.f};
    const MixGot g = mixGlides(phaser, at);
    CHECK(g.early > 0.01 && g.early < 0.2 && g.later > 0.9 && std::fabs(g.late - 1.0) < 1e-4);
    turnedLands(phaser, 0);
    tickCountsAsleep(phaser, 1, 0.1f);
    const float set[4] = {0.5f, 1.f, 1.f, 0.7f}, other[4] = {0.1f, 0.2f, 0.f, 1.f};
    const RulesSeen seen = holdsTheRules(phaser, set, other, 5.5);
    SAY("phaser   the last sample that is not zero %.3f s after a click (FEEDBACK +100%%)\n", seen.lastAfterClick);
    CHECK(seen.lastAfterClick < 1.0);
    for (int p = 0; p < 4; ++p) {
        SAY("phaser   turned at once %-9s down: step %.2f corner %.2f   up: step %.2f corner %.2f\n", info.paramNames[p], seen.stepDown[p], seen.cornerDown[p], seen.stepUp[p], seen.cornerUp[p]);
        CHECK(seen.stepDown[p] < 1.5 && seen.stepUp[p] < 1.5 && seen.cornerDown[p] < 3.0 && seen.cornerUp[p] < 3.0);
    }
}

// ---- TREMOLO ----

static float tremoloRate(int choice) { return (static_cast<float>(choice) + 0.5f) / 10.f; }
static float tremoloShape(int shape) { return (static_cast<float>(shape) + 0.5f) / 4.f; }
// What it does to the level: a steady 0.5 on both sides in, what comes out over 0.5, each side. `seconds` long.
static Stereo tremoloGain(Effect& e, double seconds) {
    Stereo io(static_cast<std::size_t>(seconds * 48000.0));
    io.l.assign(io.frames(), 0.5f);
    io.r.assign(io.frames(), 0.5f);
    through(e, io);
    for (float& v : io.l) v *= 2.f;
    for (float& v : io.r) v *= 2.f;
    return io;
}

static void testTremolo() {
    const EffectKind tremolo = EffectKind::Tremolo;
    const EffectInfo& info = effectInfo(tremolo);
    modRow(tremolo, 27, "tremolo", "TREMOLO", 4);
    CHECK(std::string(info.paramNames[0]) == "RATE" && std::string(info.paramNames[1]) == "DEPTH" && std::string(info.paramNames[2]) == "SHAPE" && std::string(info.paramNames[3]) == "SPREAD");
    CHECK(effectChoices(tremolo, 0) == 10 && effectChoices(tremolo, 1) == 0 && effectChoices(tremolo, 2) == 4 && effectChoices(tremolo, 3) == 0 && effectMixParam(tremolo) == -1);
    static const char* const rates[10] = {"1/32", "1/16 TRIP", "1/16", "1/8 TRIP", "1/8", "1/4 TRIP", "1/8 DOT", "1/4", "1/2", "1 BAR"};
    static const char* const shapes[4] = {"SINE", "SQUARE", "RAMP", "RANDOM"};
    for (int c = 0; c < 10; ++c) CHECK(reads(tremolo, 0, tremoloRate(c)) == rates[c]);
    for (int s = 0; s < 4; ++s) CHECK(reads(tremolo, 2, tremoloShape(s)) == shapes[s]);
    CHECK(reads(tremolo, 0, info.defaults[0]) == "1/8" && reads(tremolo, 2, info.defaults[2]) == "SINE" && info.defaults[1] == 0.5f && info.defaults[3] == 0.f);
    // DEPTH and SPREAD are carried (SPREAD from ENSEMBLE); RATE is not: CHORUS's is hertz, this one note lengths.
    CHECK(effectCarryFrom(EffectKind::Chorus, tremolo, 0) == -1 && effectCarryFrom(EffectKind::Chorus, tremolo, 1) == 1 && effectCarryFrom(EffectKind::Ensemble, tremolo, 3) == 2);
    // IN TIME: SINE at DEPTH 100%, every RATE at 120 and at 90 BPM: the level is 0.5 + 0.5 cos(a turn a note length),
    // from its top when the sound arrives, to 1e-4 for four seconds.
    const double steps[10] = {0.5, 2.0 / 3.0, 1.0, 4.0 / 3.0, 2.0, 8.0 / 3.0, 3.0, 4.0, 8.0, 16.0};
    for (float bpm : {120.f, 90.f}) {
        double worst = 0.0;
        for (int c = 0; c < 10; ++c) {
            std::unique_ptr<Effect> e = fresh(tremolo, tremoloRate(c), 1.f, tremoloShape(0), 0.f, bpm);
            const Stereo g = tremoloGain(*e, 4.0);
            const double turn = steps[c] * 15.0 / bpm * 48000.0; // samples
            for (std::size_t i = 0; i < g.frames(); ++i) worst = std::fmax(worst, std::fabs(g.l[i] - (0.5 + 0.5 * std::cos(2.0 * kPi * static_cast<double>(i) / turn))));
            CHECK(g.l == g.r && g.l[0] == 1.f);
        }
        SAY("tremolo  SINE at %.0f BPM, every RATE: off 0.5 + 0.5 cos by %.1e at worst\n", static_cast<double>(bpm), worst);
        CHECK(worst < 1e-4);
    }
    // DEPTH: at 50% the level runs 0.5 to 1; at 0 the sound untouched to the bit (holdsTheRules has that).
    {
        std::unique_ptr<Effect> e = fresh(tremolo, tremoloRate(4), 0.5f, tremoloShape(0), 0.f);
        const Stereo g = tremoloGain(*e, 1.0);
        float lo = 2.f, hi = 0.f;
        for (float v : g.l) lo = std::fmin(lo, v), hi = std::fmax(hi, v);
        CHECK(std::fabs(lo - 0.5f) < 1e-4f && hi == 1.f);
    }
    // SQUARE: up for the first half of each turn and down for the second, each jump smoothed (two stages of 0.6 ms: from
    // 99% to 1% of the way in 6.5 of them, 187 samples, under 4 ms), at a whole bar (2 s turns) and at 1/32. The largest
    // step is the smoothing's steepest (1 / (e x 28.8 samples) = 0.0128), never more.
    const double steepest = 1.0 / (std::exp(1.0) * 28.8);
    for (int c : {9, 0}) {
        std::unique_ptr<Effect> e = fresh(tremolo, tremoloRate(c), 1.f, tremoloShape(1), 0.f);
        const Stereo g = tremoloGain(*e, 4.0);
        const double turn = steps[c] * 15.0 / 120.0 * 48000.0;
        std::size_t falls = 0, rises = 0, upFor = 0;
        long below = -1;
        double edge = 0.0;
        for (std::size_t i = 1; i < g.frames(); ++i) {
            if (g.l[i - 1] >= 0.99f && g.l[i] < 0.99f) below = static_cast<long>(i);
            if (g.l[i - 1] > 0.01f && g.l[i] <= 0.01f && below >= 0) edge = std::fmax(edge, static_cast<double>(i - below)), ++falls;
            if (g.l[i - 1] < 0.5f && g.l[i] >= 0.5f) ++rises;
            upFor += g.l[i] > 0.5f ? 1 : 0;
        }
        SAY("tremolo  SQUARE at %s: %zu falls, %zu rises in 4 s; a fall from 99%% to 1%% %.0f samples; up %.3f of the time; the largest step %.4f (the smoothing's steepest %.4f)\n", rates[c], falls, rises,
            edge, static_cast<double>(upFor) / g.frames(), static_cast<double>(largestJump(g.l)), steepest);
        CHECK(falls == static_cast<std::size_t>(std::ceil(4.0 * 48000.0 / turn - 0.5)) && std::fabs(static_cast<double>(upFor) / g.frames() - 0.5) < 0.01);
        CHECK(edge < 192.0 && edge > 170.0 && largestJump(g.l) < 1.01 * steepest);
    }
    // RAMP: the pump: at the bottom as a turn starts, up fast and easing (1 - (1 - a)^2), back down, smoothed, at its end (4 ms on, 0.02: the drop all but done, the next rise begun).
    {
        std::unique_ptr<Effect> e = fresh(tremolo, tremoloRate(7), 1.f, tremoloShape(2), 0.f);
        const Stereo g = tremoloGain(*e, 2.0);
        const std::size_t turn = 24000; // a quarter note at 120
        SAY("tremolo  RAMP at 1/4: %.3f at the start, %.3f a quarter in, %.3f half way, %.3f just before the end, %.4f 4 ms into the next turn\n", g.l[0], g.l[turn / 4], g.l[turn / 2], g.l[turn - 20], g.l[turn + 192]);
        CHECK(g.l[0] == 0.f && std::fabs(g.l[turn / 4] - 0.4375) < 0.01 && std::fabs(g.l[turn / 2] - 0.75) < 0.01 && g.l[turn - 20] > 0.99f && g.l[turn + 192] < 0.03f && largestJump(g.l) < 1.01 * steepest);
    }
    // RANDOM: a new level each turn, the first at the top; the same every time; levels from near 0 to near 1; never a
    // step steeper than the smoothing's.
    {
        std::unique_ptr<Effect> a = fresh(tremolo, tremoloRate(2), 1.f, tremoloShape(3), 0.f), b = fresh(tremolo, tremoloRate(2), 1.f, tremoloShape(3), 0.f);
        const Stereo g = tremoloGain(*a, 30.0), h = tremoloGain(*b, 30.0);
        const std::size_t turn = 6000;
        double lo = 1.0, hi = 0.0, sum = 0.0;
        int count = 0, changed = 0;
        for (std::size_t t = 1; (t + 1) * turn <= g.frames(); ++t) {
            const double v = g.l[t * turn + turn / 2];
            lo = std::fmin(lo, v), hi = std::fmax(hi, v), sum += v, ++count;
            changed += g.l[t * turn + turn / 2] != g.l[(t - 1) * turn + turn / 2] ? 1 : 0;
            CHECK(g.l[t * turn + 1000] == g.l[t * turn + turn - 1]); // steady once its jump is smoothed
        }
        SAY("tremolo  RANDOM at 1/16 for 30 s: %d turns, levels %.3f to %.3f, %.3f on average, %d changed; the largest step %.4f\n", count, lo, hi, sum / count, changed, static_cast<double>(largestJump(g.l)));
        CHECK(g.l[100] == 1.f && g.l == h.l && lo < 0.05 && hi > 0.95 && std::fabs(sum / count - 0.5) < 0.08 && changed == count && largestJump(g.l) < 1.01 * steepest);
    }
    // SPREAD: 100% with SINE at DEPTH 100% is a pan, the two sides adding to 1 at every sample; 50% puts the right a quarter
    // turn behind.
    {
        std::unique_ptr<Effect> e = fresh(tremolo, tremoloRate(4), 1.f, tremoloShape(0), 1.f), q = fresh(tremolo, tremoloRate(4), 1.f, tremoloShape(0), 0.5f);
        const Stereo g = tremoloGain(*e, 2.0), h = tremoloGain(*q, 2.0);
        double worst = 0.0, quarter = 0.0;
        for (std::size_t i = 0; i < g.frames(); ++i) {
            worst = std::fmax(worst, std::fabs(g.l[i] + g.r[i] - 1.0));
            quarter = std::fmax(quarter, std::fabs(h.r[i] - (0.5 + 0.5 * std::cos(2.0 * kPi * (static_cast<double>(i) / 12000.0 - 0.25)))));
        }
        SAY("tremolo  SPREAD 100%%: the two sides add to 1 within %.1e; 50%%: the right a quarter turn behind within %.1e\n", worst, quarter);
        CHECK(worst < 1e-4 && quarter < 1e-4);
    }
    // A NEW TEMPO OR RATE IS A NEW SPEED, never a jump in the wave: 1/8 at 120 BPM, then 60 BPM after a second (or 1/4).
    for (int way = 0; way < 2; ++way) {
        std::unique_ptr<Effect> e = fresh(tremolo, tremoloRate(4), 1.f, tremoloShape(0), 0.f);
        Stereo io(4 * 48000);
        io.l.assign(io.frames(), 0.5f), io.r = io.l;
        through(*e, io, 0, 48000 + 100);
        if (way == 0) e->setTempo(60.f);
        else e->setParam(0, tremoloRate(7));
        through(*e, io, 48000 + 100, io.frames());
        // Its turns after it, from where it rises through its middle.
        std::vector<double> ups;
        for (std::size_t i = 2 * 48000; i < io.frames(); ++i)
            if (io.l[i - 1] < 0.25f && io.l[i] >= 0.25f) ups.push_back(static_cast<double>(i));
        SAY("tremolo  %s after a second: a turn is then %.0f samples; the largest step %.5f (the wave's own at its fastest %.5f)\n", way ? "1/4" : "60 BPM", ups.size() > 1 ? ups[1] - ups[0] : 0.0,
            static_cast<double>(largestJump(io.l)), 0.25 * 2.0 * kPi / 12000.0);
        CHECK(ups.size() > 1 && std::fabs(ups[1] - ups[0] - 24000.0) < 2.0 && largestJump(io.l) < 1.02 * 0.25 * 2.0 * kPi / 12000.0);
    }
    // A NEW SHAPE fades in over 10 ms: SINE to SQUARE at 1/8 where the two are far apart, no step more than the fade's.
    {
        std::unique_ptr<Effect> e = fresh(tremolo, tremoloRate(4), 1.f, tremoloShape(0), 0.f);
        Stereo io(48000);
        io.l.assign(io.frames(), 0.5f), io.r = io.l;
        through(*e, io, 0, 12000 + 2000);
        e->setParam(2, tremoloShape(1));
        through(*e, io, 12000 + 2000, io.frames());
        SAY("tremolo  SINE to SQUARE where they are %.2f apart: the largest step %.5f (all at once: %.2f)\n", 1.0 - io.l[14000] * 2.0, static_cast<double>(largestJump(io.l, 13990, 15000)), 0.5 * (1.0 - io.l[14000] * 2.0));
        CHECK(largestJump(io.l, 13990, 15000) < 0.5f / 480.f * 1.1f);
        // ...and it takes the 10 ms: the level gets to the square's top (0.5 here) about 480 samples after the turn,
        // and is half way there after 240. (A 3 ms fade passed the step's bound above: the two are only 0.25 apart.)
        std::size_t arrived = 15000;
        while (arrived > 14000 && std::fabs(io.l[arrived - 1] - 0.5f) < 1e-5f) --arrived;
        const double halfWay = (io.l[14240] - io.l[14000]) / (0.5 - io.l[14000]);
        SAY("tremolo  SINE to SQUARE: at the square %zu samples after the turn; %.2f of the way there after 240\n", arrived - 14000, halfWay);
        CHECK(arrived >= 14000 + 470 && arrived <= 14000 + 500 && halfWay > 0.35 && halfWay < 0.65);
    }
    // A NEW SHAPE'S SMOOTHING STARTS WHERE THE SOUND IS: SINE to RAMP half a turn in (the sine at its bottom, the ramp
    // half way up): no corner in the level as the fade begins (a smoothing left where it last was, at the top, bent the
    // level 0.002 a sample at once).
    {
        std::unique_ptr<Effect> e = fresh(tremolo, tremoloRate(4), 1.f, tremoloShape(0), 0.f);
        Stereo io(24000);
        io.l.assign(io.frames(), 0.5f), io.r = io.l;
        through(*e, io, 0, 6000);
        e->setParam(2, tremoloShape(2));
        through(*e, io, 6000, io.frames());
        double corner = 0.0;
        for (std::size_t i = 5990; i < 6100; ++i) corner = std::fmax(corner, std::fabs(2.0 * (static_cast<double>(io.l[i]) - 2.0 * io.l[i - 1] + io.l[i - 2])));
        // (Where the 10 ms fade ENDS the level bends 0.0016 at once: the crossfade's own straight lines, not looked at here.)
        SAY("tremolo  SINE to RAMP at the sine's bottom: the sharpest corner in the level in the fade's first 2 ms %.1e\n", corner);
        CHECK(corner < 3e-4);
    }
    // RANDOM ON THE RIGHT, SPREAD 100%: the left's levels, half a turn later, each turn's own.
    {
        std::unique_ptr<Effect> e = fresh(tremolo, tremoloRate(2), 1.f, tremoloShape(3), 1.f);
        const Stereo g = tremoloGain(*e, 10.0);
        bool same = true;
        for (std::size_t k = 1; (k + 2) * 6000 < g.frames(); ++k) same = same && g.r[k * 6000 + 3000 + 1500] == g.l[k * 6000 + 1500];
        CHECK(same && g.l != g.r);
    }
    // ...AND WOKEN, IT STARTS ITS DICE AGAIN: noise for a second, 6 s of nothing, then a steady 0.5: the same levels as a
    // fresh one's, to the bit.
    {
        std::unique_ptr<Effect> slept = fresh(tremolo, tremoloRate(2), 1.f, tremoloShape(3), 0.f), box = fresh(tremolo, tremoloRate(2), 1.f, tremoloShape(3), 0.f);
        Stereo a(7 * 48000);
        Noise noise(4u);
        for (std::size_t i = 0; i < 48000; ++i) a.l[i] = a.r[i] = 0.3f * noise.next();
        through(*slept, a);
        const Stereo g = tremoloGain(*slept, 3.0), h = tremoloGain(*box, 3.0);
        CHECK(g.l == h.l && g.r == h.r);
    }
    // ASLEEP AFTER 4 S OF NOTHING, and then it starts again at its top: hits 1 s apart meet the wave where it has got to,
    // one after 5 s of zeros meets it at its top. (1/2 at 120 BPM: a turn is a second; hits at 0.25 s into each.)
    {
        std::unique_ptr<Effect> e = fresh(tremolo, tremoloRate(8), 1.f, tremoloShape(0), 0.f);
        Stereo io(12 * 48000);
        for (double t : {0.25, 1.75, 8.0}) io.l[static_cast<std::size_t>(t * 48000.0)] = io.r[static_cast<std::size_t>(t * 48000.0)] = 1.f;
        through(*e, io);
        // The first wakes it: the top (1); at 1.75 s, 1.5 turns on: the bottom (0); at 8.0, woken again: the top.
        SAY("tremolo  hits at 0.25, 1.75 and (after 6 s of nothing) 8.0 s: %.4f %.4f %.4f\n", io.l[12000], io.l[84000], io.l[384000]);
        CHECK(io.l[12000] == 1.f && std::fabs(io.l[84000]) < 1e-3f && io.l[384000] == 1.f);
    }
    const float set[4] = {tremoloRate(3), 0.9f, tremoloShape(1), 0.6f}, other[4] = {tremoloRate(8), 0.2f, tremoloShape(3), 0.1f};
    tickCountsAsleep(tremolo, 1, 0.1f);
    const RulesSeen seen = holdsTheRules(tremolo, set, other, 5.0);
    SAY("tremolo  the last sample that is not zero %.4f s after a click\n", seen.lastAfterClick);
    CHECK(seen.lastAfterClick < 0.001);
    for (int p = 0; p < 4; ++p) SAY("tremolo  turned at once %-9s down: step %.2f corner %.2f   up: step %.2f corner %.2f\n", info.paramNames[p], seen.stepDown[p], seen.cornerDown[p], seen.stepUp[p], seen.cornerUp[p]);
    for (int p : {1, 3}) CHECK(seen.stepDown[p] < 1.2 && seen.stepUp[p] < 1.2 && seen.cornerDown[p] < 2.0 && seen.cornerUp[p] < 2.0);
}

// ---- DUB, REVERSE, STUTTER: DELAY's newer types ---------------------------------------------------

static float echoTime(int choice) { return (static_cast<float>(choice) + 0.5f) / 8.f; } // TIME as TAPE's eight: 0 1/16 ... 7 1/2

// THE TYPES' NAMES, NUMBERS AND WORDS, and that each is DELAY's, on ECHO.
static void delayRow(EffectKind kind, int number, const char* word, const char* name, int index) {
    const EffectInfo& info = effectInfo(kind);
    CHECK(static_cast<int>(kind) == number && std::string(info.word) == word && effectFromWord(word) == kind && std::string(info.name) == name);
    CHECK(info.family == EffectFamily::Delay && effectBus(kind) == 0 && effectMeterParam(kind) == -1 && effectMixParam(kind) == mixOf(kind) && mixOf(kind) >= 0);
    CHECK(std::string(effectTypeName(kind)) == name && effectTypes(kind) == 6 && effectTypeIndex(kind) == index && effectTypeAt(EffectKind::Delay, index) == kind);
    CHECK(busEffectAt(0, index + 1) == kind && busEffectPlace(0, kind) == index + 1);
}

// The same input cut into blocks four ways (64, 48, 1 to 61 in turn, 256), with every setting `set`: the same to the bit?
static bool sameAnyBlocks(EffectKind kind, const float* set, const Stereo& in, bool bus = false, float tempo = 120.f) {
    std::vector<float> first;
    bool same = true;
    const std::size_t sizes[4] = {64, 48, 0, 256};
    for (int way = 0; way < 4; ++way) {
        std::unique_ptr<Effect> e = fresh(kind, set[0], set[1], set[2], set[3], tempo);
        e->setOnBus(bus);
        Stereo io = in;
        for (std::size_t at = 0, n = sizes[way] ? sizes[way] : 1; at < io.frames(); at += n, n = sizes[way] ? sizes[way] : n % 61 + 1) {
            if (at + n > io.frames()) n = io.frames() - at;
            e->process(io.l.data() + at, io.r.data() + at, static_cast<int>(n));
        }
        std::vector<float> both = io.l;
        both.insert(both.end(), io.r.begin(), io.r.end());
        if (way == 0) first = both;
        else same = same && both == first;
    }
    return same;
}
static double peakBetween(const std::vector<float>& v, double from, double to) {
    float most = 0.f;
    for (std::size_t i = static_cast<std::size_t>(from * 48000.0); i < static_cast<std::size_t>(to * 48000.0) && i < v.size(); ++i) most = std::fmax(most, std::fabs(v[i]));
    return most;
}

static void testDub() {
    const EffectKind dub = EffectKind::Dub;
    const EffectInfo& info = effectInfo(dub);
    delayRow(dub, 28, "dub", "DUB", 3);
    CHECK(std::string(info.paramNames[0]) == "TIME" && std::string(info.paramNames[1]) == "FEEDBACK" && std::string(info.paramNames[2]) == "TONE" && std::string(info.paramNames[3]) == "MIX");
    CHECK(effectChoices(dub, 0) == 8 && effectChoices(dub, 1) == 0);
    CHECK(reads(dub, 0, 0.f) == "1/16" && reads(dub, 0, 1.f) == "1/2" && reads(dub, 1, 1.f) == "150%" && reads(dub, 1, 0.48f) == "72%" && reads(dub, 2, 0.45f) == "45%");
    // TIME and TONE are PING's to the bit (TONE reads as a percentage in both); FEEDBACK as it reads (PING's 50% is DUB's 50%).
    for (float v : {0.f, 0.13f, 0.5f, 1.f}) CHECK(effectCarryValue(EffectKind::Ping, 2, dub, 2, v) == v && effectCarryValue(EffectKind::Ping, 3, dub, 3, v) == v);
    for (int c = 0; c < 8; ++c) CHECK(effectCarryValue(EffectKind::Ping, 0, dub, 0, echoTime(c)) == echoTime(c) && effectCarryValue(dub, 0, EffectKind::Tape, 0, echoTime(c)) == echoTime(c));
    CHECK(reads(dub, 1, effectCarryValue(EffectKind::Ping, 1, dub, 1, 0.5f)) == "50%" && effectCarryFrom(EffectKind::Tape, dub, 2) == -1); // TAPE's AGE is not TONE
    // The band: 250 Hz to 4 kHz.
    CHECK(std::fabs(fx::dubToneHz(0.f) - 250.f) < 1e-3f && std::fabs(fx::dubToneHz(1.f) - 4000.f) < 0.05f && std::fabs(fx::dubToneHz(0.5f) - 1000.f) < 0.01f);
    // The way down: 85% and under never touched; over it, brought to 85% exactly.
    CHECK(fx::dubTireOf(0.f) == 1.f && fx::dubTireOf(0.5f) == 1.f && fx::dubTireOf(0.85f / 1.5f) == 1.f && fx::dubTireOf(0.85f / 1.5f + 2e-4f) < 1.f);
    CHECK(std::fabs(fx::dubTireOf(1.f) * 1.5f - 0.85f) < 1e-6f && std::fabs(fx::dubTireOf(0.8f) * 1.5f * 0.8f - 0.85f) < 1e-6f);
    // THE ECHO LANDS ON TIME, at three tempos: a click on a bus, FEEDBACK 0. Nothing before it, and one echo only.
    for (float tempo : {90.f, 120.f, 155.f})
        for (int choice : {0, 4, 7}) {
            std::unique_ptr<Effect> e = fresh(dub, echoTime(choice), 0.f, 0.5f, 1.f, tempo);
            e->setOnBus(true);
            Stereo io(static_cast<std::size_t>(2.5 * 48000.0));
            io.l[0] = io.r[0] = 1.f;
            through(*e, io);
            const long want = std::lround(fx::kEchoThirds[choice] * 5.0 / tempo * 48000.0);
            CHECK(echoAt(io.l, 0) == want && io.l[0] == 0.f && io.r == io.l);
            CHECK(peakOf(std::vector<float>(io.l.begin() + want + 4800, io.l.end())) < 1e-6f); // (the band's ring under the echo, gone in 0.1 s)
        }
    // THE BAND: a steady sine, FEEDBACK 0, on a bus (the echo alone). At TONE's place it comes back as it went in; two
    // octaves either side a second-order band with Q 0.7 has it 9.0 dB down (1 / sqrt(1 + 0.49 x 3.75^2)).
    for (float tone : {0.25f, 0.5f, 0.75f}) {
        const double centre = fx::dubToneHz(tone);
        const auto echoLevel = [&](double hz) {
            std::unique_ptr<Effect> e = fresh(dub, echoTime(0), 0.f, tone, 1.f);
            e->setOnBus(true);
            return steadyLevel(*e, hz);
        };
        const double at = echoLevel(centre), below = echoLevel(centre / 4.0), above = echoLevel(centre * 4.0);
        SAY("dub      TONE %.0f%% (%.0f Hz): a sine there %+.2f dB, two octaves under %+.2f dB, over %+.2f dB\n", tone * 100.0, centre, at, below, above);
        CHECK(std::fabs(at) < 0.1 && std::fabs(below + 9.0) < 0.5 && above < -8.5 && above > -10.5); // (over it a little more: the filter's top is squeezed toward 24 kHz)
    }
    // EACH REPEAT DARKER: noise in, FEEDBACK 50% (75%): the share of the echo over 3 kHz falls echo by echo (TONE 45%, 870 Hz).
    {
        std::unique_ptr<Effect> e = fresh(dub, echoTime(2), 0.5f, 0.45f, 1.f); // 1/8: 12000 frames
        e->setOnBus(true);
        Stereo io(5 * 12000);
        Noise noise(3u);
        for (std::size_t i = 0; i < 2400; ++i) io.l[i] = io.r[i] = 0.5f * noise.next();
        through(*e, io);
        double was = 1.0;
        for (int echo = 1; echo <= 4; ++echo) {
            const std::vector<float> part(io.l.begin() + echo * 12000, io.l.begin() + echo * 12000 + 6000);
            const double high = rmsOf(bandOf(part, 6000.0)) / rmsOf(part);
            SAY("dub      echo %d: what is near 6 kHz is %.4f of it\n", echo, high);
            CHECK(high < 0.7 * was);
            was = high;
        }
    }
    // PAST 100% IT HOWLS AT TONE, HELD UNDER ITS CEILING; LEFT ALONE IT COMES DOWN AND SLEEPS; FED AGAIN IT HOWLS AGAIN.
    for (float tone : {0.25f, 0.75f}) {
        std::unique_ptr<Effect> e = fresh(dub, echoTime(0), 1.f, tone, 1.f);
        e->setOnBus(true);
        Stereo io(85 * 48000);
        Noise noise(9u);
        for (std::size_t i = 0; i < 480; ++i) io.l[i] = io.r[i] = 0.3f * noise.next();
        for (std::size_t i = 70 * 48000; i < 70 * 48000 + 480; ++i) io.l[i] = io.r[i] = 0.3f * noise.next();
        through(*e, io);
        // Where the howl is: the middle of its power, in octaves, over 1/24-octave steps from 100 Hz to 16 kHz.
        double sum = 0.0, weighted = 0.0, near = 0.0;
        const double want = fx::dubToneHz(tone);
        for (double oct = 0.0; oct < 7.32; oct += 1.0 / 24.0) {
            const double f = 100.0 * std::pow(2.0, oct), p = partAt(io.l.data() + 20 * 48000, 12000, f);
            sum += p * p, weighted += p * p * oct;
            near += std::fabs(std::log2(f / want)) < 1.0 ? p * p : 0.0;
        }
        const double hz = 100.0 * std::pow(2.0, weighted / sum);
        const double held = peakBetween(io.l, 10.0, 11.0), still = peakBetween(io.l, 29.0, 30.0), down = peakBetween(io.l, 36.0, 37.0);
        const double again = peakBetween(io.l, 82.0, 83.0);
        long last = 0;
        for (std::size_t i = 0; i < 70 * 48000; ++i) last = io.l[i] != 0.f ? static_cast<long>(i) : last;
        SAY("dub      FEEDBACK 150%%, TONE %.0f%%: howls about %.0f Hz (TONE's %.0f; %.0f%% of it within an octave), peak %.3f at 10 s, %.3f at 29 s, %.2e at 36 s, silent from %.2f s; fed again at 70 s: %.3f at 82 s\n", tone * 100.0, hz, want, 100.0 * near / sum, held, still, down, last / 48000.0, again);
        CHECK(std::fabs(cents(hz, want)) < 400.0 && near > 0.85 * sum);
        CHECK(held > 1.15 && held < 1.21 && std::fabs(still - held) < 0.05 * held && down < 0.2 * held && peakBetween(io.l, 45.0, 46.0) < 1e-3 * held);
        CHECK(last > 32 * 48000 && last < 70 * 48000 && std::fabs(again - held) < 0.05 * held);
    }
    // ...and the tiring is a sample at a time: 70 s of it cut into blocks four ways, the same to the bit.
    {
        Stereo in(70 * 48000);
        Noise noise(19u);
        for (std::size_t i = 0; i < 480; ++i) in.l[i] = 0.3f * noise.next(), in.r[i] = -0.2f * noise.next();
        in.l[33 * 48000 + 77] = 0.01f; // fed again while coming down
        const float set[4] = {echoTime(1), 1.f, 0.6f, 0.8f};
        CHECK(sameAnyBlocks(dub, set, in) && sameAnyBlocks(dub, set, in, true));
    }
    // A FEEDBACK OF 85% OR LESS IS NEVER TOUCHED: at 85%, half a bar at 40 BPM, a faint click on a bus, left alone
    // past the 30 s hold, against the same click with a faint steady offset fed all along (so it never counts as left
    // alone) less that offset's own echoes (the band takes all but its first moment away: it is all but linear here).
    {
        const float fb = 0.85f / 1.5f;
        const auto run = [&](float click, float offset) {
            std::unique_ptr<Effect> e = fresh(dub, echoTime(7), fb, 0.5f, 1.f, 40.f);
            e->setOnBus(true);
            Stereo io(40 * 48000);
            io.l.assign(io.frames(), offset), io.r.assign(io.frames(), offset);
            io.l[0] += click, io.r[0] += click;
            through(*e, io);
            return io.l;
        };
        const std::vector<float> alone = run(0.01f, 0.f), fed = run(0.01f, 2e-4f), offset = run(0.f, 2e-4f);
        double worst = 0.0, size = 0.0;
        for (std::size_t i = 31 * 48000; i < alone.size(); ++i) {
            worst = std::fmax(worst, std::fabs(static_cast<double>(fed[i]) - offset[i] - alone[i]));
            size = std::fmax(size, std::fabs(static_cast<double>(alone[i])));
        }
        SAY("dub      FEEDBACK 85%%, left alone 31 to 40 s: %.2e from one fed all along (its echoes %.2e)\n", worst, size);
        CHECK(size > 1e-5 && worst < 1e-3 * size);
    }
    // SOUND UNDER 80 DB DOWN DOES NOT COUNT AS FED (kFedLevel): a howl with a faint offset of 3e-5 fed all along still
    // tires and stops; with 3e-4 it never does. (The band takes the offset itself away.) And sound coming in while it
    // comes down (a burst at 34 s) puts FEEDBACK back: it howls again. At the edge: 1e-4 exactly is fed, a hair under it
    // is not.
    for (int way = 0; way < 5; ++way) {
        const float offset = way == 0 ? 3e-5f : (way == 1 ? 3e-4f : (way == 3 ? 1e-4f : (way == 4 ? std::nextafter(1e-4f, 0.f) : 0.f)));
        std::unique_ptr<Effect> e = fresh(dub, echoTime(0), 1.f, 0.5f, 1.f);
        e->setOnBus(true);
        Stereo io(45 * 48000);
        io.l.assign(io.frames(), offset), io.r.assign(io.frames(), offset);
        Noise noise(9u);
        for (std::size_t i = 0; i < 480; ++i) io.l[i] = io.r[i] = 0.3f * noise.next();
        if (way == 2)
            for (std::size_t i = 34 * 48000; i < 34 * 48000 + 480; ++i) io.l[i] = io.r[i] = 0.3f * noise.next();
        through(*e, io);
        const double late = peakBetween(io.l, 44.0, 45.0);
        static const char* const kWays[5] = {"3e-5 fed all along", "3e-4 fed all along", "fed again at 34 s", "1e-4 fed all along", "under 1e-4 fed all along"};
        SAY("dub      a howl, %s: its peak at 44 s %.3e\n", kWays[way], late);
        CHECK(way == 0 || way == 4 ? late < 1e-3 : late > 0.5);
    }
    // FEEDBACK IS WHAT IT READS at the top of the band: a faint sine at TONE's place, FEEDBACK 60%: each echo 0.6 of the last.
    {
        std::unique_ptr<Effect> e = fresh(dub, echoTime(5), 0.4f, 0.5f, 1.f); // 1/4: 24000 frames; the band at 1 kHz
        e->setOnBus(true);
        Stereo io(72000);
        const std::vector<float> sine = sineOf(1000.0, 0.01, 14400);
        for (std::size_t i = 0; i < 14400; ++i) io.l[i] = io.r[i] = sine[i];
        through(*e, io);
        const double first = partAt(io.l.data() + 26400, 9600, 1000.0), second = partAt(io.l.data() + 50400, 9600, 1000.0);
        SAY("dub      FEEDBACK 60%%: the first echo %.5f of the sine, the next %.5f of the first\n", first / 0.01, second / first);
        CHECK(std::fabs(first / 0.01 - 1.0) < 0.005 && std::fabs(second / first - 0.6) < 0.005);
    }
    // ONE ECHO FOR BOTH SIDES: a click on the right alone echoes on both, half as big (the two sides are halved and
    // added); in a slot the echo is laid on each side alike; on a bus, sound that cancels to nothing (left = -right)
    // gives back nothing at all.
    {
        std::unique_ptr<Effect> e = fresh(dub, echoTime(0), 0.f, 0.5f, 1.f);
        e->setOnBus(true);
        const Stereo right = clickBoth(*e, 0.5, 0.f, 1.f);
        std::unique_ptr<Effect> both = fresh(dub, echoTime(0), 0.f, 0.5f, 1.f);
        both->setOnBus(true);
        const Stereo whole = clickBoth(*both, 0.5, 1.f, 1.f);
        double worst = 0.0;
        for (std::size_t i = 0; i < right.frames(); ++i) worst = std::fmax(worst, std::fabs(right.l[i] - 0.5 * whole.l[i]) + std::fabs(right.r[i] - 0.5 * whole.l[i]));
        CHECK(worst < 1e-7 && peakOf(whole.l) > 0.1f);
        std::unique_ptr<Effect> slot = fresh(dub, echoTime(0), 0.5f, 0.5f, 1.f);
        const Stereo laid = clickBoth(*slot, 1.0, 0.5f, -0.25f);
        bool alike = true;
        for (std::size_t i = 1; i < laid.frames(); ++i) alike = alike && laid.l[i] == laid.r[i];
        CHECK(alike && laid.l[0] == 0.5f && laid.r[0] == -0.25f && peakOf(laid.l) > 0.05f);
        std::unique_ptr<Effect> cancel = fresh(dub, echoTime(0), 0.5f, 0.5f, 1.f);
        cancel->setOnBus(true);
        Stereo io(4800);
        const std::vector<float> sine = sineOf(300.0, 0.5, 4800);
        for (std::size_t i = 0; i < 4800; ++i) io.l[i] = sine[i], io.r[i] = -sine[i];
        through(*cancel, io);
        CHECK(peakOf(io.l) == 0.f && peakOf(io.r) == 0.f);
    }
    // TIME TURNED GLIDES OVER SECONDS (kInertia, 0.3 s: twice TAPE's): from 1/16 to 1/8 at once, clicks every 0.1 s on a
    // bus; the first click whose echo lands on the new TIME (to half a sample, and every one after) comes 2 to 4.5 s after the turn.
    // And never faster than double or half speed: from 1/16 to 1/2, a 1 kHz sine's echo bends down to 500 Hz and no lower.
    {
        std::unique_ptr<Effect> e = fresh(dub, echoTime(0), 0.f, 1.f, 1.f);
        e->setOnBus(true);
        Stereo io(10 * 48000);
        for (std::size_t i = 0; i < io.frames(); i += 4800) io.l[i] = io.r[i] = 1.f;
        through(*e, io, 0, 48000);
        e->setParam(0, echoTime(2)); // 12000 frames
        through(*e, io, 48000, io.frames());
        // (Each echo's peak against one held at 1/8 all along: the band puts it a few samples after the echo's start.)
        std::unique_ptr<Effect> held = fresh(dub, echoTime(2), 0.f, 1.f, 1.f);
        held->setOnBus(true);
        Stereo ref(io.frames());
        for (std::size_t i = 0; i < ref.frames(); i += 4800) ref.l[i] = ref.r[i] = 1.f;
        through(*held, ref);
        double arrived = -1.0;
        for (std::size_t at = 48000; at + 12000 + 4800 < io.frames(); at += 4800) {
            if (peakAt(io.l, at + 9000, at + 15000) != peakAt(ref.l, at + 9000, at + 15000)) arrived = -1.0;
            else if (arrived < 0.0) arrived = (static_cast<double>(at) - 48000.0) / 48000.0;
        }
        SAY("dub      TIME turned 1/16 to 1/8: on the new TIME (to half a sample) from %.1f s after the turn\n", arrived);
        CHECK(arrived > 2.0 && arrived < 4.5);
        std::unique_ptr<Effect> f = fresh(dub, echoTime(0), 0.f, 1.f, 1.f);
        f->setOnBus(true);
        Stereo bend(3 * 48000);
        bend.l = bend.r = sineOf(1000.0, 0.3, bend.frames());
        through(*f, bend, 0, 24000);
        f->setParam(0, echoTime(7));
        through(*f, bend, 24000, bend.frames());
        double lowest = 1e9;
        for (std::size_t at = 30000; at + 480 < bend.frames(); at += 480) lowest = std::fmin(lowest, pitchOf(bend.l, at, at + 480));
        SAY("dub      TIME turned 1/16 to 1/2: the echo bends down to %.1f Hz (a 1 kHz sine)\n", lowest);
        CHECK(lowest > 490.0 && lowest < 515.0);
    }
    // THE MIX GLIDES; a note then a faint offset is nothing too small to hold; turned settings land.
    {
        const float at[4] = {echoTime(0), 0.3f, 0.5f, 0.f};
        const MixGot g = mixGlides(dub, at);
        CHECK(g.early > 0.01 && g.early < 0.2 && g.later > 0.9 && g.later < 0.99 && std::fabs(g.late - 1.0) < 1e-5);
        CHECK(faintAfterANote(dub, at));
    }
    // (turnedLands is not for a delay with FEEDBACK: what was in the loop before the turn is still in it.)
    {
        const float at[4] = {echoTime(0), 0.3f, 0.5f, 0.7f};
        tickCountsAsleepAt(dub, at, 2, 0.9f);
    }
    const float set[4] = {echoTime(0), 0.3f, 0.5f, 0.7f}, other[4] = {echoTime(5), 0.1f, 0.1f, 0.3f};
    const RulesSeen seen = holdsTheRules(dub, set, other, 9.0);
    SAY("dub      the last sample that is not zero %.2f s after a click (FEEDBACK 45%%)\n", seen.lastAfterClick);
    CHECK(seen.lastAfterClick > 1.0 && seen.lastAfterClick < 6.0);
    // (TIME bends the echoes' pitch while the line glides, up to an octave: its corners are the swoop, 4.2 and 2.8 today.)
    for (int p = 0; p < 4; ++p) {
        SAY("dub      turned at once %-9s down: step %.2f corner %.2f   up: step %.2f corner %.2f\n", info.paramNames[p], seen.stepDown[p], seen.cornerDown[p], seen.stepUp[p], seen.cornerUp[p]);
        const double corner = p == 0 ? 5.0 : 2.0;
        CHECK(seen.stepDown[p] < 1.5 && seen.stepUp[p] < 1.5 && seen.cornerDown[p] < corner && seen.cornerUp[p] < corner);
    }
}

static void testReverse() {
    const EffectKind rev = EffectKind::Reverse;
    const EffectInfo& info = effectInfo(rev);
    delayRow(rev, 29, "reverse", "REVERSE", 4);
    CHECK(info.params == 3 && std::string(info.paramNames[0]) == "TIME" && std::string(info.paramNames[1]) == "FEEDBACK" && std::string(info.paramNames[2]) == "MIX");
    CHECK(effectChoices(rev, 0) == 8 && reads(rev, 0, echoTime(4)) == "1/8 DOT" && reads(rev, 1, 1.f) == "100%");
    // FEEDBACK and MIX are CLEAN's and PING's to the bit; TIME PING's to the bit, CLEAN's by its steps.
    for (float v : {0.f, 0.13f, 0.5f, 1.f}) {
        CHECK(effectCarryValue(EffectKind::Delay, 1, rev, 1, v) == v && effectCarryValue(EffectKind::Ping, 1, rev, 1, v) == v && effectCarryValue(EffectKind::Delay, 3, rev, 2, v) == v);
    }
    for (int c = 0; c < 8; ++c) CHECK(effectCarryValue(EffectKind::Ping, 0, rev, 0, echoTime(c)) == echoTime(c) && effectCarryValue(rev, 0, EffectKind::Dub, 0, echoTime(c)) == echoTime(c));
    CHECK(reads(rev, 0, effectCarryValue(EffectKind::Delay, 0, rev, 0, 0.4f)) == "1/8 DOT");
    // A HIT COMES BACK BACKWARDS, ITS PEAK ONE TIME LATER: a hit falling from 1 to 0 over 600 samples, on a bus,
    // FEEDBACK 50% (each trip 0.45), at three tempos and TIMEs. The first echo is the hit backwards, sample for sample,
    // its last sample (the hit's top) one TIME after the hit (to a sample: T - 1 for an even TIME); the second is the
    // first backwards again (forwards), 0.45 of it, its top exactly two TIMEs after the hit.
    for (float tempo : {40.f, 90.f, 120.f, 155.f})
        for (int choice : {0, 4, 7}) {
            if (tempo < 50.f && choice != 7) continue; // (40 BPM: the longest window there is)
            std::unique_ptr<Effect> e = fresh(rev, echoTime(choice), 0.5f, 1.f, -1.f, tempo);
            e->setOnBus(true);
            const long T = std::lround(fx::kEchoThirds[choice] * 5.0 / tempo * 48000.0);
            Stereo io(static_cast<std::size_t>(2 * T + 2000));
            for (int k = 0; k < 600; ++k) io.l[k] = 1.f - k / 600.f, io.r[k] = -0.5f * io.l[k];
            const Stereo in = io;
            through(*e, io);
            const long top = T - 1 + (T & 1); // where the hit's top lands
            bool backwards = true, forwards = true;
            for (int k = 0; k < 600; ++k) {
                backwards = backwards && io.l[static_cast<std::size_t>(top - k)] == in.l[static_cast<std::size_t>(k)] && io.r[static_cast<std::size_t>(top - k)] == in.r[static_cast<std::size_t>(k)];
                forwards = forwards && std::fabs(io.l[static_cast<std::size_t>(2 * T + k)] - 0.45f * in.l[static_cast<std::size_t>(k)]) < 1e-6f;
                forwards = forwards && std::fabs(io.r[static_cast<std::size_t>(2 * T + k)] - 0.45f * in.r[static_cast<std::size_t>(k)]) < 1e-6f;
            }
            CHECK(backwards && forwards && echoAt(io.l, 0) == top - 599);
            CHECK(peakOf(std::vector<float>(io.l.begin() + top + 1, io.l.begin() + 2 * T)) == 0.f); // nothing between the two
        }
    // NO CLICK AT A WINDOW'S EDGE: a steady 100 Hz sine, its echo alone (a bus, FEEDBACK 0): no step bigger than the
    // sine's own, and at each edge the echo fades to nothing and back in 4 ms.
    {
        std::unique_ptr<Effect> e = fresh(rev, echoTime(2), 0.f, 1.f);
        e->setOnBus(true);
        Stereo io(3 * 48000);
        io.l = io.r = sineOf(97.0, 0.5, io.frames()); // (not a whole number of turns a window: its edges fall anywhere on the sine)
        through(*e, io);
        const double step = largestJump(io.l, 12000, io.frames()) / sineStep(97.0, 0.5);
        // (From 13000 on: the sine's own start, a corner, comes back backwards at 12000.)
        double corner = 0.0;
        for (std::size_t i = 13002; i < io.frames(); ++i) corner = std::fmax(corner, std::fabs(static_cast<double>(io.l[i]) - 2.0 * io.l[i - 1] + io.l[i - 2]));
        const double sineCorner = 0.5 * std::pow(2.0 * kPi * 97.0 / 48000.0, 2.0);
        SAY("reverse  a 97 Hz sine backwards: its largest step %.2f of the sine's, its sharpest corner %.2f of the sine's\n", step, corner / sineCorner);
        CHECK(step < 1.05 && corner < 2.5 * sineCorner);
    }
    // TIME TURNED IS TAKEN AT THE NEXT WINDOW'S START: a window already begun keeps its length.
    {
        std::unique_ptr<Effect> e = fresh(rev, echoTime(2), 0.f, 1.f), still = fresh(rev, echoTime(2), 0.f, 1.f);
        e->setOnBus(true), still->setOnBus(true);
        Stereo a(30000), b(30000);
        a.l[0] = a.r[0] = b.l[0] = b.r[0] = 1.f; // wakes it: a window of 12000 began 6000 ago
        through(*e, a, 0, 3000);
        e->setParam(0, echoTime(7));
        through(*e, a, 3000, a.frames());
        through(*still, b);
        // the echo of the click, at the end of the next window, is where it would have been
        CHECK(a.l[11999] == 1.f && b.l[11999] == 1.f && std::equal(a.l.begin(), a.l.begin() + 12000, b.l.begin()));
        // ...and the next window has it: a click in the middle of that window (now 48000 long, from 6000) is echoed
        // 48000 later, at its mirror place in the window after.
        std::unique_ptr<Effect> g = fresh(rev, echoTime(2), 0.f, 1.f);
        g->setOnBus(true);
        Stereo c(110000);
        c.l[0] = c.r[0] = 1.f;
        c.l[30000] = c.r[30000] = 1.f;
        through(*g, c, 0, 3000);
        g->setParam(0, echoTime(7));
        through(*g, c, 3000, c.frames());
        CHECK(c.l[77999] == 1.f);
    }
    // A WINDOW'S START IS READ AT THE NEXT ONE'S END, two windows later: at 40 BPM, TIME 1/2 (144000), a click when it
    // wakes and another at a window's start, 72000 later: the second comes back 287999 samples after it.
    {
        std::unique_ptr<Effect> e = fresh(rev, echoTime(7), 0.f, 1.f, -1.f, 40.f);
        e->setOnBus(true);
        Stereo io(400000);
        io.l[0] = io.r[0] = 1.f;
        io.l[72000] = io.r[72000] = 1.f;
        through(*e, io);
        SAY("reverse  40 BPM: %g at 143999, %g at 359999, the next sound after 144000 at %ld\n", io.l[143999], io.l[359999], echoAt(io.l, 144000));
        CHECK(io.l[143999] == 1.f && io.l[359999] > 0.f && io.l[359999] < 0.01f && echoAt(io.l, 144000) == 359999); // (at the very edge of a window: in its fade)
        // That is the longest gap a tail can have (kLongestEchoGapSeconds: a bounce's quiet and a bus's rest wait longer).
        const double gap = (359999 - 72000) / 48000.0;
        CHECK(gap <= kLongestEchoGapSeconds && gap > kLongestEchoGapSeconds - 0.01);
    }
    // ONE TIME LATER IS THE FIRST HIT'S ALONE: TIME 1/8 DOT (three steps), clicks on steps 0, 1 and 2 at 120 BPM. The
    // first (it wakes it, mid-window) comes back three steps later; the second, late in that window, a step later
    // (before the first's); the third, early in the next window, five steps later.
    {
        std::unique_ptr<Effect> e = fresh(rev, echoTime(4), 0.f, 1.f);
        e->setOnBus(true);
        Stereo io(60000);
        for (std::size_t at : {std::size_t(0), std::size_t(6000), std::size_t(12000)}) io.l[at] = io.r[at] = 1.f;
        through(*e, io);
        std::vector<std::size_t> back;
        for (std::size_t i = 0; i < io.frames(); ++i)
            if (io.l[i] != 0.f) back.push_back(i);
        CHECK(back.size() == 3 && back[0] == 11999 && back[1] == 17999 && back[2] == 41999 && io.l[11999] == 1.f && io.l[17999] == 1.f && io.l[41999] == 1.f);
    }
    // IN A SLOT: each side's echo laid on its own side.
    {
        std::unique_ptr<Effect> e = fresh(rev, echoTime(2), 0.f, 1.f);
        const Stereo io = clickBoth(*e, 0.5, 1.f, -0.5f);
        CHECK(io.l[0] == 1.f && io.r[0] == -0.5f && io.l[11999] == 1.f && io.r[11999] == -0.5f);
    }
    {
        const float at[4] = {echoTime(0), 0.3f, 0.f, 0.f};
        const MixGot g = mixGlides(rev, at);
        CHECK(g.early > 0.003 && g.early < 0.2 && g.later > 0.9 && g.later < 0.99 && std::fabs(g.late - 1.0) < 1e-5);
        CHECK(faintAfterANote(rev, at));
    }
    turnedLands(rev, 0, 1); // MIX (TIME: the windows fall elsewhere; FEEDBACK: what was in the loop is still in it)
    {
        const float at[4] = {echoTime(0), 0.3f, 0.7f, 0.f};
        tickCountsAsleepAt(rev, at, 2, 0.1f);
    }
    {
        Stereo in(30 * 48000);
        Noise noise(23u);
        for (std::size_t i = 0; i < 4800; ++i) in.l[i] = 0.5f * noise.next(), in.r[i] = 0.3f * noise.next();
        const float loud[4] = {echoTime(3), 1.f, 1.f, 0.f};
        CHECK(sameAnyBlocks(rev, loud, in) && sameAnyBlocks(rev, loud, in, true));
    }
    const float set[4] = {echoTime(0), 0.3f, 0.7f, 0.f}, other[4] = {echoTime(2), 0.1f, 0.3f, 0.f};
    const RulesSeen seen = holdsTheRules(rev, set, other, 10.0);
    SAY("reverse  the last sample that is not zero %.2f s after a click (FEEDBACK 30%%)\n", seen.lastAfterClick);
    CHECK(seen.lastAfterClick > 1.0 && seen.lastAfterClick < 5.0);
    for (int p = 0; p < 3; ++p) {
        SAY("reverse  turned at once %-9s down: step %.2f corner %.2f   up: step %.2f corner %.2f\n", info.paramNames[p], seen.stepDown[p], seen.cornerDown[p], seen.stepUp[p], seen.cornerUp[p]);
        CHECK(seen.stepDown[p] < 2.5 && seen.stepUp[p] < 2.5 && seen.cornerDown[p] < 4.0 && seen.cornerUp[p] < 4.0);
    }
}

// A slice that is a hit: falling from 1 to 0 over 300 samples, then nothing.
static Stereo hitOf(std::size_t frames, std::size_t at = 0) {
    Stereo io(frames);
    for (std::size_t k = 0; k < 300; ++k) io.l[at + k] = 1.f - static_cast<float>(k) / 300.f, io.r[at + k] = -0.5f * io.l[at + k];
    return io;
}

static void testStutter() {
    const EffectKind st = EffectKind::Stutter;
    const EffectInfo& info = effectInfo(st);
    delayRow(st, 30, "stutter", "STUTTER", 5);
    CHECK(std::string(info.paramNames[0]) == "LENGTH" && std::string(info.paramNames[1]) == "REPEATS" && std::string(info.paramNames[2]) == "CHANCE" && std::string(info.paramNames[3]) == "MIX");
    CHECK(effectChoices(st, 0) == 8 && effectChoices(st, 1) == 5 && effectChoices(st, 2) == 0);
    CHECK(reads(st, 0, 0.f) == "1/32" && reads(st, 0, 0.3125f) == "1/16" && reads(st, 0, 1.f) == "1/2" && reads(st, 1, 0.f) == "2 TIMES" && reads(st, 1, 1.f) == "8 TIMES" && reads(st, 2, 0.5f) == "50%");
    CHECK(effectCarryFrom(EffectKind::Delay, st, 0) == -1 && effectCarryFrom(EffectKind::Delay, st, 3) == 3); // a slice is not an echo's time; MIX is MIX
    static const int kRepeat[5] = {2, 3, 4, 6, 8};
    static const int kSixth[8] = {3, 4, 6, 8, 12, 16, 24, 48};
    // ON THE BUS, CHANCE 100%: a hit comes back REPEATS - 1 more times, each a slice later, as it went in, to the bit;
    // nothing else at all (the splice into each starts with what came just before the hit: nothing).
    for (float tempo : {90.f, 120.f})
        for (int len : {0, 2, 5})
            for (int rep : {0, 2, 4}) {
                std::unique_ptr<Effect> e = fresh(st, (len + 0.5f) / 8.f, (rep + 0.5f) / 5.f, 1.f, 1.f, tempo);
                e->setOnBus(true);
                const double L = kSixth[len] * 2.5 / tempo * 48000.0; // (at 90 BPM 1/4 TRIP: 26666.67; each repeat starts at the whole sample at or before its time)
                const std::size_t frames = static_cast<std::size_t>(L * (kRepeat[rep] + 2));
                const Stereo in = hitOf(frames);
                Stereo io = in;
                through(*e, io);
                Stereo want(frames);
                for (int r = 1; r < kRepeat[rep]; ++r) {
                    const std::size_t at = static_cast<std::size_t>(std::floor(r * L));
                    for (std::size_t k = 0; k < 300; ++k) want.l[at + k] = in.l[k], want.r[at + k] = in.r[k];
                }
                CHECK(io.l == want.l && io.r == want.r);
            }
    // ON A BUS AT 40 BPM, LENGTH 1/2 EIGHT TIMES (3 s slices: 24 s), nothing coming in after the hit: all seven repeats.
    {
        std::unique_ptr<Effect> e = fresh(st, 1.f, 1.f, 1.f, 1.f, 40.f);
        e->setOnBus(true);
        Stereo io = hitOf(26 * 48000);
        through(*e, io);
        bool all = true;
        for (int r = 1; r < 8; ++r) all = all && io.l[static_cast<std::size_t>(r) * 144000] == 1.f;
        CHECK(all && peakOf(std::vector<float>(io.l.begin() + 8 * 144000, io.l.end())) == 0.f);
    }
    // IN A SLOT, AS WORKED OUT BY HAND: two places (1/16 four times, CHANCE 100%, MIX 100%), each side its own sine.
    // At 133 BPM a slice is 5413.53: each edge on the whole sample at or before where it falls, so a repeat may be a
    // sample longer than the slice it plays, and its last sample is the one that came just after the slice.
    for (float tempo : {120.f, 133.f}) {
        std::unique_ptr<Effect> e = fresh(st, 0.3125f, 0.5f, 1.f, 1.f, tempo);
        const double L = 6.0 * 2.5 / tempo * 48000.0;
        const std::size_t F = 192;
        const auto edge = [&](std::size_t slice) { return static_cast<std::size_t>(std::floor(static_cast<double>(slice) * L)); };
        Stereo in(48000);
        for (std::size_t i = 0; i < in.frames(); ++i) {
            in.l[i] = static_cast<float>(0.3 * std::cos(2.0 * kPi * 331.0 * static_cast<double>(i) / 48000.0));
            in.r[i] = static_cast<float>(0.2 * std::cos(2.0 * kPi * 523.0 * static_cast<double>(i) / 48000.0));
        }
        Stereo io = in;
        through(*e, io);
        double worst = 0.0;
        for (int side = 0; side < 2; ++side) {
            const std::vector<float>& x = side ? in.r : in.l;
            const std::vector<float>& y = side ? io.r : io.l;
            for (std::size_t t = 0; t < 48000; ++t) {
                std::size_t slice = static_cast<std::size_t>(static_cast<double>(t) / L) + 1;
                while (edge(slice) > t) --slice;
                const std::size_t place = edge(slice / 4 * 4), s = slice % 4, n = t - edge(slice), length = edge(slice + 1) - edge(slice);
                const long m = static_cast<long>(n) - static_cast<long>(length - F);
                const float w = m >= 0 ? fx::echoCurve((static_cast<float>(m) + 0.5f) / static_cast<float>(F)) : 0.f;
                const auto before = [&](long k) { return place >= F ? x[place - F + static_cast<std::size_t>(k)] : 0.f; }; // the 4 ms before the place
                double want;
                if (s == 0) want = m < 0 ? x[t] : x[t] * (1.0 - w) + before(m) * w;
                else {
                    double r = x[place + n];
                    double a = 1.0;
                    if (m >= 0) {
                        r *= 1.0 - w;
                        if (s < 3) r += w * before(m);
                        else a = 1.0 - w;
                    }
                    want = x[t] * (1.0 - a) + r;
                }
                worst = std::fmax(worst, std::fabs(want - y[t]));
            }
        }
        SAY("stutter  %.0f BPM, two places by hand: %.1e at most from it\n", tempo, worst);
        CHECK(worst < 1e-6);
    }
    // MIX 0 while it stutters: the sound untouched, to the bit, -0 included.
    {
        Stereo in(48000);
        Noise noise(43u);
        for (std::size_t i = 0; i < in.frames(); ++i) in.l[i] = i % 7 == 3 ? -0.f : 0.3f * noise.next(), in.r[i] = in.l[i];
        Stereo io = in;
        through(*fresh(st, 0.3125f, 0.5f, 1.f, 0.f), io);
        CHECK(std::memcmp(io.l.data(), in.l.data(), 48000 * sizeof(float)) == 0 && std::memcmp(io.r.data(), in.r.data(), 48000 * sizeof(float)) == 0);
    }
    // IN A SLOT, MIX 100%: the hit's place is the slice again and again; then the sound as it was, to the bit.
    {
        std::unique_ptr<Effect> e = fresh(st, 0.3125f, 0.5f, 1.f, 1.f); // 1/16 (6000), four times
        Stereo in(48000);
        for (std::size_t i = 0; i < 48000; ++i) in.l[i] = in.r[i] = static_cast<float>(0.3 * std::cos(2.0 * kPi * 331.0 * static_cast<double>(i) / 48000.0)); // (not 0 at the first sample: it wakes there; and no sample under kNothing, which is caught as nothing)
        Stereo io = in;
        through(*e, io);
        bool repeated = true;
        for (int r = 1; r < 4; ++r)
            for (std::size_t k = 0; k < 6000 - 192; ++k) repeated = repeated && io.l[static_cast<std::size_t>(r) * 6000 + k] == in.l[k];
        CHECK(repeated && std::equal(io.l.begin(), io.l.begin() + 6000 - 192, in.l.begin()) && std::equal(io.l.begin() + 24000, io.l.begin() + 30000 - 192, in.l.begin() + 24000));
        CHECK(!std::equal(io.l.begin() + 6000, io.l.begin() + 24000, in.l.begin() + 6000));
        // The splices: no step over 1.3 of the sine's own (a crossfade between two places of one sine). From the second
        // place on: the first's slice starts where the sine did (from nothing: a click, played again whole each time).
        const double step = largestJump(io.l, 24000, 48000) / sineStep(331.0, 0.3);
        SAY("stutter  a 331 Hz sine stuttered: its largest step %.2f of the sine's\n", step);
        CHECK(step < 1.3);
    }
    // CHANCE 0: the sound untouched, to the bit; on a bus nothing at all.
    {
        Stereo in(96000), bus(96000);
        Noise noise(31u);
        for (std::size_t i = 0; i < in.frames(); ++i) in.l[i] = bus.l[i] = 0.4f * noise.next(), in.r[i] = bus.r[i] = 0.4f * noise.next();
        Stereo io = in;
        through(*fresh(st, 0.3125f, 0.5f, 0.f, 1.f), io);
        CHECK(io.l == in.l && io.r == in.r);
        std::unique_ptr<Effect> b = fresh(st, 0.3125f, 0.5f, 0.f, 1.f);
        b->setOnBus(true);
        through(*b, bus);
        CHECK(peakOf(bus.l) == 0.f && peakOf(bus.r) == 0.f);
    }
    // THE DICE: place p (REPEATS slices, counted from waking) stutters exactly when its roll is under CHANCE. Steady
    // noise for 60 places at CHANCE 50% and 20%; then the same after 6 s of nothing (it slept): the same places again.
    for (float chance : {0.5f, 0.2f}) {
        const std::size_t place = 4 * 6000, places = 60;
        Stereo in(2 * places * place + 6 * 48000);
        Noise noise(37u);
        for (std::size_t i = 0; i < places * place; ++i) in.l[i] = in.r[i] = 0.4f * noise.next();
        for (std::size_t i = 0; i < places * place; ++i) in.l[places * place + 6 * 48000 + i] = in.r[places * place + 6 * 48000 + i] = in.l[i];
        Stereo io = in;
        through(*fresh(st, 0.3125f, 0.5f, chance, 1.f), io);
        int hits = 0;
        bool asRolled = true, again = true;
        for (std::size_t p = 0; p < places; ++p) {
            const std::size_t from = p * place + 6000; // its repeats
            const bool changed = !std::equal(io.l.begin() + static_cast<long>(from), io.l.begin() + static_cast<long>(from + 3 * 6000 - 192), in.l.begin() + static_cast<long>(from));
            asRolled = asRolled && changed == (fx::stutterRoll(static_cast<std::uint32_t>(p)) < chance);
            hits += changed ? 1 : 0;
            const std::size_t later = places * place + 6 * 48000;
            again = again && std::equal(io.l.begin() + static_cast<long>(p * place), io.l.begin() + static_cast<long>((p + 1) * place), io.l.begin() + static_cast<long>(later + p * place));
        }
        SAY("stutter  CHANCE %.0f%%: %d places of 60 stuttered\n", chance * 100.0, hits);
        CHECK(asRolled && again && hits > static_cast<int>(60 * chance * 0.5) && hits < static_cast<int>(60 * chance * 1.6) + 2);
    }
    // A GAP UNDER FOUR SECONDS DOES NOT START IT AGAIN: noise for ten places, then 3.5 s of nothing (seven places), then
    // noise: the places go on being counted (the eighteenth stutters as the eighteenth's roll says). After 4.5 s of
    // nothing it slept, and the noise after it starts again from the first place.
    for (int gapPlaces : {7, 9}) { // (3.5 s and 4.5 s)
        const std::size_t place = 4 * 6000, before = 10, after = 24;
        const std::size_t again = (before + gapPlaces) * place;
        Stereo in(again + after * place);
        Noise noise(41u);
        for (std::size_t i = 0; i < before * place; ++i) in.l[i] = in.r[i] = 0.4f * noise.next();
        for (std::size_t i = again; i < in.frames(); ++i) in.l[i] = in.r[i] = 0.4f * noise.next();
        Stereo io = in;
        through(*fresh(st, 0.3125f, 0.5f, 0.5f, 1.f), io);
        const std::uint32_t first = gapPlaces == 7 ? static_cast<std::uint32_t>(before + gapPlaces) : 0u;
        bool asRolled = true;
        for (std::size_t p = 0; p < after; ++p) {
            const std::size_t from = again + p * place + 6000;
            const bool changed = !std::equal(io.l.begin() + static_cast<long>(from), io.l.begin() + static_cast<long>(from + 3 * 6000 - 192), in.l.begin() + static_cast<long>(from));
            asRolled = asRolled && changed == (fx::stutterRoll(first + static_cast<std::uint32_t>(p)) < 0.5f);
        }
        CHECK(asRolled);
    }
    // IN TIME FOR MINUTES, AT ANY TEMPO: a step is rarely a whole number of samples (133 BPM: 5413.53), and the engine
    // starts each on the first sample at or after its time. A hit on every step, loud on the even ones and quiet on the
    // odd; 1/16 twice, CHANCE 100%: every loud hit is heard as it is, on its own sample, and each odd step is the loud
    // hit again (its top within two samples of where the quiet one was). Counted in whole rounded slices, the places
    // ran half a sample a slice late at 133 BPM, and from 9.7 s on the offbeat was caught in the downbeat's place.
    for (float tempo : {93.f, 120.f, 127.f, 133.f, 133.7f, 140.f}) {
        const double step = 15.0 / tempo * 48000.0;
        const std::size_t frames = static_cast<std::size_t>((tempo == 93.f ? 120 : 45) * 48000);
        Stereo io(frames);
        std::vector<std::size_t> hits;
        for (long k = 0;; ++k) {
            const std::size_t at = static_cast<std::size_t>(std::ceil(k * step));
            if (at + 200 >= frames) break;
            hits.push_back(at);
            for (std::size_t j = 0; j < 200; ++j) io.l[at + j] = io.r[at + j] = (k % 2 ? 0.3f : 1.f) * std::exp(-static_cast<float>(j) / 30.f);
        }
        through(*fresh(st, 0.3125f, 0.f, 1.f, 1.f, tempo), io);
        int lost = 0, again = 0, pairs = 0;
        for (std::size_t k = 0; k + 1 < hits.size(); k += 2, ++pairs) {
            lost += io.l[hits[k]] == 1.f ? 0 : 1;
            const std::size_t at = hits[k + 1];
            again += peakOf(std::vector<float>(io.l.begin() + static_cast<long>(at - 2), io.l.begin() + static_cast<long>(at + 3))) == 1.f ? 1 : 0;
        }
        SAY("stutter  %.1f BPM: %d of %d downbeats lost, %d repeated\n", tempo, lost, pairs, again);
        CHECK(pairs > 100 && lost == 0 && again == pairs);
    }
    // ON THE ECHO BUS, THROUGH THE ENGINE: a track sends one hit, its send full; STUTTER on ECHO (CHANCE 100%, its
    // usual 1/16 four times) gives back the hit three more times, a sixteenth apart, and then nothing.
    {
        struct LateHit : Effect {
            long at = 0;
            void setParam(int, float) override {}
            void process(float* l, float* r, int n) override {
                for (int i = 0; i < n; ++i, ++at) l[i] = r[i] = at >= 4800 && at < 5100 ? 0.5f * (1.f - static_cast<float>(at - 4800) / 300.f) : 0.f;
            }
        };
        std::unique_ptr<Engine> engine(new Engine);
        engine->setTrackEffect(0, 0, std::unique_ptr<Effect>(new LateHit));
        engine->send(make(Command::SetTrackLevel, 0, 0, 0, 1.f));
        CHECK(engine->setEffect(kEchoBus, 0, st));
        engine->send(make(Command::SetEffectParam, kEchoBus, 0, 2, 1.f));
        engine->send(make(Command::SetSend, 0, 0, 0, 1.f));
        const std::vector<float> out = leftOf(*engine, 48000);
        // The hit at 4800 itself, then at 10800, 16800 and 22800 (the bus's places count from the hit), then nothing.
        const auto loud = [&](std::size_t from) { return peakOf(std::vector<float>(out.begin() + static_cast<long>(from), out.begin() + static_cast<long>(from + 300))); };
        const float hit = loud(4800);
        SAY("stutter  on ECHO: the hit %.3f, its repeats %.3f %.3f %.3f, then %.2e\n", hit, loud(10800), loud(16800), loud(22800), peakOf(std::vector<float>(out.begin() + 23200, out.end())));
        CHECK(hit > 0.2f && std::fabs(loud(10800) - hit) < 1e-3f && std::fabs(loud(16800) - hit) < 1e-3f && std::fabs(loud(22800) - hit) < 1e-3f);
        CHECK(peakOf(std::vector<float>(out.begin() + 5200, out.begin() + 10700)) < 1e-6f && peakOf(std::vector<float>(out.begin() + 23200, out.end())) < 1e-6f);
    }
    {
        const float at[4] = {0.0625f, 0.3f, 1.f, 0.f}; // 1/32 three times: the turn falls in a repeat, and a repeat is not the sine in step
        const MixGot g = mixGlides(st, at);
        CHECK(g.early > 0.01 && g.early < 0.2 && g.later > 0.9 && g.later < 0.99 && std::fabs(g.late - 1.0) < 1e-5);
        CHECK(faintAfterANote(st, at));
    }
    {
        const float at[4] = {0.3125f, 0.3f, 1.f, 1.f};
        tickCountsAsleepAt(st, at, 3, 0.2f);
    }
    {
        Stereo in(20 * 48000);
        Noise noise(29u);
        for (std::size_t i = 0; i < 10 * 48000; ++i) in.l[i] = 0.5f * noise.next(), in.r[i] = 0.3f * noise.next();
        const float busy[4] = {0.1f, 0.9f, 0.7f, 0.8f};
        CHECK(sameAnyBlocks(st, busy, in) && sameAnyBlocks(st, busy, in, true));
        CHECK(sameAnyBlocks(st, busy, in, false, 133.7f) && sameAnyBlocks(st, busy, in, true, 133.7f)); // (slices not whole)
    }
    const float set[4] = {0.3125f, 0.5f, 0.8f, 0.7f}, other[4] = {0.1f, 0.1f, 0.3f, 1.f};
    const RulesSeen seen = holdsTheRules(st, set, other, 5.0); // it sleeps four seconds after the last sound
    SAY("stutter  the last sample that is not zero %.2f s after a click\n", seen.lastAfterClick);
    CHECK(seen.lastAfterClick < 1.0);
    for (int p = 0; p < 4; ++p) {
        SAY("stutter  turned at once %-9s down: step %.2f corner %.2f   up: step %.2f corner %.2f\n", info.paramNames[p], seen.stepDown[p], seen.cornerDown[p], seen.stepUp[p], seen.cornerUp[p]);
        CHECK(seen.stepDown[p] < 2.0 && seen.stepUp[p] < 2.0 && seen.cornerDown[p] < 4.0 && seen.cornerUp[p] < 4.0);
    }
}

// ---- BLOOM, SHIMMER: REVERB's newer types (fx/fdn.hpp since 2026-12-01; an 8-line tank, fx/tank.hpp, before) --

// Their row: the number and word a song stores, a TYPE of REVERB on the SPACE bus, DECAY, TONE and MIX named and
// read as HALL's and PLATE's (so a TYPE change carries them to the bit, both ways).
static void tankRow(EffectKind kind, int number, const char* word, const char* name) {
    const EffectInfo& info = effectInfo(kind);
    CHECK(static_cast<int>(kind) == number && std::string(info.word) == word && effectFromWord(word) == kind && std::string(info.name) == name);
    CHECK(info.family == EffectFamily::Reverb && effectBus(kind) == 1 && std::string(effectFamily(kind)) == "REVERB" && std::string(info.type) == name && info.params == 4);
    CHECK(std::string(info.paramNames[0]) == name && std::string(info.paramNames[1]) == "DECAY" && std::string(info.paramNames[2]) == "TONE" && std::string(info.paramNames[3]) == "MIX");
    for (int i = 0; i < 4; ++i) CHECK(effectChoices(kind, i) == 0);
    for (float v : {0.f, 0.13f, 0.45f, 0.5f, 0.77f, 1.f}) CHECK(reads(kind, 1, v) == reads(EffectKind::Hall, 1, v));
    for (EffectKind other : {EffectKind::Hall, EffectKind::Plate, EffectKind::Spring, EffectKind::Bloom, EffectKind::Shimmer}) {
        if (other == kind) continue;
        for (int i : {1, 2, 3}) CHECK(effectCarryFrom(other, kind, i) == i);
        CHECK(effectCarryFrom(other, kind, 0) == -1); // BLOOM, SHIMMER, PRE, DRIP, SIZE: each its own
        if (other != EffectKind::Spring)
            for (float v : {0.f, 0.123456f, 0.45f, 1.f})
                for (int i : {1, 2, 3}) CHECK(effectCarryValue(other, i, kind, i, v) == v && effectCarryValue(kind, i, other, i, v) == v);
    }
    CHECK(effectCarryFrom(EffectKind::Reverb, kind, 3) == 2 && effectCarryFrom(EffectKind::Reverb, kind, 1) == -1); // ROOM: MIX alone
}

// THE SAME ON A BUS: no dry sound at all, and the same reverb (MIX is its LEVEL): what a slot gives at MIX full, to the
// sample; at LEVEL 30%, three tenths of it.
static void tankOnABus(EffectKind kind, const float* at) {
    std::unique_ptr<Effect> on = fresh(kind, at[0], at[1], at[2], 1.f), in = fresh(kind, at[0], at[1], at[2], 1.f), part = fresh(kind, at[0], at[1], at[2], 0.3f);
    on->setOnBus(true);
    part->setOnBus(true);
    const std::vector<float> wet = clickOf(*on, 3.0, 1.f), both = clickOf(*in, 3.0, 1.f), some = clickOf(*part, 3.0, 1.f);
    CHECK(wet[0] == 0.f && wet == both && rmsOf(wet) > 1e-4);
    double worst = 0.0;
    for (std::size_t i = 0; i < wet.size(); ++i) worst = std::fmax(worst, std::fabs(static_cast<double>(some[i]) - 0.3 * wet[i]));
    CHECK(worst < 1e-6);
    // ...a held sine there comes back with none of itself: before the room answers (its shortest line, 20.9 ms, since
    // 2026-12-01 on the 16-line engine; 43.7 ms on the old tank), nothing but the engine's floor (fdn.hpp, 360 dB down).
    std::unique_ptr<Effect> sine = fresh(kind, at[0], at[1], at[2], 1.f);
    sine->setOnBus(true);
    std::vector<float> got;
    wetOf(*sine, sineOf(1000.0, 0.25, 9600), &got);
    CHECK(peakOf(std::vector<float>(got.begin(), got.begin() + 1000)) < 1e-12f && peakOf(got) > 1e-3f);
    // ...asleep there, sound too faint to be sound gives back nothing at all (in a slot it would pass as it came).
    {
        std::unique_ptr<Effect> e = fresh(kind, at[0], at[1], at[2], 0.5f);
        e->setOnBus(true);
        Stereo faint(256);
        faint.l.assign(256, 1e-20f), faint.r.assign(256, -1e-20f);
        through(*e, faint);
        CHECK(faint.l == std::vector<float>(256, 0.f) && faint.r == std::vector<float>(256, 0.f));
    }
    // TOLD IT IS ON A BUS WHILE IT SOUNDS (nothing turned): the plain sound glides away (as MIX turned does: since
    // 2026-12-01 on the 16-line engine, where it went in a tick on the old tank), the reverb is then MIX of it. Two
    // with the same past at MIX 50%; one told at 0.5 s; from 0.5 s after, it is the other's reverb alone, times
    // 0.5 / sin(45 degrees).
    {
        std::unique_ptr<Effect> slot = fresh(kind, at[0], at[1], at[2], 0.5f), told = fresh(kind, at[0], at[1], at[2], 0.5f);
        Stereo a(96000), b(96000);
        a.l = a.r = b.l = b.r = sineOf(440.0, 0.25, 96000);
        const std::vector<float> in = a.l;
        through(*slot, a);
        through(*told, b, 0, 24000);
        told->setOnBus(true);
        through(*told, b, 24000, 96000);
        double worst = 0.0;
        for (std::size_t i = 48000; i < 96000; ++i) worst = std::fmax(worst, std::fabs(b.l[i] - (a.l[i] - std::cos(0.785398163) * in[i]) * 0.5 / std::sin(0.785398163)));
        CHECK(worst < 1e-5 && rmsOf(b.l, 48000, 96000) > 1e-3);
    }
    // THE SAME AT ANY LEVEL up to its ceiling (36 dB over full scale): a click of 20 is twenty clicks of 1, to a float's grain.
    {
        const std::vector<float> one = clickOf(*fresh(kind, at[0], at[1], at[2], 1.f), 2.0, 1.f), loud = clickOf(*fresh(kind, at[0], at[1], at[2], 1.f), 2.0, 20.f);
        double worst = 0.0;
        for (std::size_t i = 0; i < one.size(); ++i) worst = std::fmax(worst, std::fabs(loud[i] - 20.0 * one[i]));
        CHECK(worst < 1e-4 * 20.0 * peakOf(one) && peakOf(one) > 1e-3f);
    }
}

// HELD NOISE, MIX full: how loud it comes out, in dB against what went in (the last of 20 s).
static double tankHeld(EffectKind kind, float a, float decay) {
    Stereo io(48000 * 20);
    Noise noise(3u);
    for (std::size_t i = 0; i < io.frames(); ++i) io.l[i] = io.r[i] = 0.25f * noise.next();
    const double inRms = rmsOf(io.l);
    through(*fresh(kind, a, decay, 0.6f, 1.f), io);
    return dB(rmsOf(io.l, 19 * 48000, 20 * 48000) / inRms);
}

// Energy in 50 ms frames of both sides: which frame is loudest (in ms), and each frame in dB against it.
static double loudestFrameMs(const Stereo& io, std::vector<double>* frames = nullptr) {
    const std::size_t n = io.frames() / 2400;
    std::vector<double> e(n, 0.0);
    double best = 0.0;
    std::size_t at = 0;
    for (std::size_t f = 0; f < n; ++f) {
        for (std::size_t i = f * 2400; i < (f + 1) * 2400; ++i) e[f] += static_cast<double>(io.l[i]) * io.l[i] + static_cast<double>(io.r[i]) * io.r[i];
        if (e[f] > best) best = e[f], at = f;
    }
    if (frames) {
        frames->resize(n);
        for (std::size_t f = 0; f < n; ++f) (*frames)[f] = 10.0 * std::log10(e[f] / best + 1e-300);
    }
    return 50.0 * static_cast<double>(at);
}

static void testBloom() {
    const EffectKind bloom = EffectKind::Bloom;
    const EffectInfo& info = effectInfo(bloom);
    tankRow(bloom, 31, "bloom", "BLOOM");
    CHECK(info.defaults[0] == 0.6f && info.defaults[1] == 0.55f && info.defaults[2] == 0.6f && info.defaults[3] == 0.3f);
    CHECK(reads(bloom, 0, 0.f) == "0.05 S" && reads(bloom, 0, 0.6f) == "0.69 S" && reads(bloom, 0, 0.8f) == "1.7 S" && reads(bloom, 0, 1.f) == "4.0 S");
    CHECK(reads(bloom, 1, 0.55f) == "3.0 S" && reads(bloom, 2, 0.6f) == "60%" && reads(bloom, 3, 0.3f) == "30%");

    // IT SWELLS IN AFTER THE SOUND: a click, MIX full, DECAY 3.0 s, TONE 60%. The loudest 50 ms of the reverb, against
    // BLOOM; and how far under that the first quarter of the swell is (from the tank's first sound, 50 ms in) against
    // its last quarter. HALL and PLATE at the same DECAY are loudest in their first 100 ms.
    //   BLOOM     loudest at     the swell's first quarter against its last
    //   0.05 s      X ms           -
    {
        const float settings[5] = {0.f, 0.4f, 0.6f, 0.8f, 1.f};
        for (float b : settings) {
            const double swell = 0.05 * std::pow(80.0, b);
            const Stereo io = clickBoth(*fresh(bloom, b, 0.55f, 0.6f, 1.f), swell + 4.0);
            std::vector<double> frames;
            const double loudest = loudestFrameMs(io, &frames);
            double first = 0.0, last = 0.0;
            const std::size_t from = 1 + static_cast<std::size_t>(swell * 20.0 * 0.0), quarter = static_cast<std::size_t>(swell * 20.0 / 4.0);
            for (std::size_t f = from; f < from + quarter; ++f) first += std::pow(10.0, frames[f] / 10.0);
            for (std::size_t f = from + 3 * quarter; f < from + 4 * quarter; ++f) last += std::pow(10.0, frames[f] / 10.0);
            SAY("bloom    BLOOM %.2f s: loudest 50 ms at %.0f ms; the swell's first quarter %.1f dB under its last\n", swell, loudest, quarter ? dB(std::sqrt(last / first)) : 0.0);
            CHECK(loudest > 900.0 * swell - 60.0 && loudest < 1000.0 * swell + 120.0);
            if (b >= 0.6f) CHECK(dB(std::sqrt(last / first)) > 6.0);
        }
        for (EffectKind other : {EffectKind::Hall, EffectKind::Plate}) {
            const Stereo io = clickBoth(*fresh(other, other == EffectKind::Hall ? 0.6f : 0.f, 0.55f, 0.6f, 1.f), 4.0);
            const double loudest = loudestFrameMs(io);
            SAY("bloom    %s at the same DECAY: loudest 50 ms at %.0f ms\n", effectInfo(other).name, loudest);
            CHECK(loudest <= 100.0);
        }
    }
    // DECAY IS A REAL TIME, once it has swelled. BLOOM 0.12 s, a click, MIX full: the RT60 at 500 Hz from 0.3 s on,
    // against what DECAY reads; and how dense it is (separate echoes in the 100 ms after the swell).
    //   DECAY     0.3 s   0.86 s   2.45 s   7.0 s   20 s
    //   500 Hz    x0.96   x0.99    x0.97    x1.05   x0.98   (the old 8-line tank: 1.07, 1.03, 1.01, 0.98, 0.99)
    //   8 kHz     x0.76   x0.67    x0.54    x0.39   x0.26   (the old tank: 0.81, 0.66, 0.61, 0.57, 0.50)
    // (Since 2026-12-01 on the 16-line engine: its lines are read between two samples on a straight line, which dulls
    // the top a little every trip, so a long tail's top dies sooner, as HALL's does; the old tank read four points.)
    {
        const double want8k[5] = {0.759, 0.666, 0.538, 0.393, 0.259};
        int row = 0;
        for (float decay : {0.f, 0.25f, 0.5f, 0.75f, 1.f}) {
            const double want = 0.3 * std::pow(20.0 / 0.3, decay);
            const std::vector<float> ir = clickOf(*fresh(bloom, 0.2f, decay, 0.6f, 1.f), std::fmin(45.0, 2.0 + want * 1.3), 1.f);
            const double mid = rt60(bandOf(ir, 500.0), 14400), low = rt60(bandOf(ir, 80.0), 14400), high = rt60(bandOf(ir, 8000.0), 14400);
            const int echoes = echoesIn(ir, 0.2, 0.3);
            SAY("bloom    decay %5.2f s: RT60 at 80 Hz x %.3f, at 500 Hz x %.3f, at 8 kHz x %.3f; %d echoes in 100 ms after the swell\n", want, low / want, mid / want, high / want, echoes);
            CHECK(std::fabs(mid / want - 1.0) < 0.1);
            CHECK(std::fabs(high / want - want8k[row]) < 0.04); // (TONE 60%: above its corner the tail lasts 0.4 of DECAY; 8 kHz is near the corner)
            CHECK(echoes > 1000);
            ++row;
        }
    }
    // ABOUT AS LOUD AT ANY DECAY: held noise, MIX full.
    for (float decay : {0.f, 0.25f, 0.55f, 1.f}) {
        const double level = tankHeld(bloom, 0.6f, decay);
        SAY("bloom    decay %3.0f%%: held noise comes out at %.1f dB\n", decay * 100.0, level);
        CHECK(level > -8.0 && level < -4.0); // (-7.5, -5.0, -4.7, -6.8; the old tank -4.7, -2.4, -2.8, -5.1: the new one's level is set by the
                                             // study's chord, testBloomShimmerQuality, and its very top is darker, where white noise is loudest)
    }
    // WIDE: left and right nearly unrelated; left and right are taken in together (a click on the right alone is one on
    // the left alone, and half of one in each, to the bit).
    {
        const Stereo both = clickBoth(*fresh(bloom, 0.6f, 0.55f, 0.6f, 1.f), 4.0);
        const double together = alike(both.l, both.r, 0, both.frames());
        SAY("bloom    left and right alike %.3f\n", together);
        CHECK(std::fabs(together) < 0.1 && std::fabs(dB(rmsOf(both.l) / rmsOf(both.r))) < 1.0);
        const Stereo l = clickBoth(*fresh(bloom, 0.6f, 0.55f, 0.6f, 1.f), 1.0, 1.f, 0.f), r = clickBoth(*fresh(bloom, 0.6f, 0.55f, 0.6f, 1.f), 1.0, 0.f, 1.f), half = clickBoth(*fresh(bloom, 0.6f, 0.55f, 0.6f, 1.f), 1.0, 0.5f, 0.5f);
        CHECK(l.l == r.l && l.r == r.r && l.l == half.l && rmsOf(r.r) > 1e-4);
    }
    // MIX: the sound and the reverb swap over at equal power. Before the reverb answers, the sound alone times cos.
    {
        const std::vector<float> in = sineOf(1000.0, 0.25, 48000);
        std::vector<float> out, all;
        wetOf(*fresh(bloom, 0.6f, 0.55f, 0.6f, 1.f), in, &all);
        for (float mix : {0.3f, 0.5f, 1.f}) {
            wetOf(*fresh(bloom, 0.6f, 0.55f, 0.6f, mix), in, &out);
            const float dry = mix == 1.f ? 0.f : std::cos(1.5707963f * mix), share = std::sin(1.5707963f * mix);
            bool fits = true;
            for (std::size_t i = 0; i < in.size(); ++i) fits = fits && std::fabs(out[i] - (dry * in[i] + share * all[i])) < 2e-6f;
            CHECK(fits && rmsOf(all, 24000) > 0.01);
        }
    }
    // THE 64 TAPS: each in its own 64th of BLOOM but spread unevenly in it (no rhythm), both ways round, each later
    // one louder (a straight rise), their squares adding to 1.
    {
        double squares = 0.0, nearest = 1.0, farthest = 0.0;
        int negative = 0;
        float was = 0.f;
        for (int k = 0; k < 64; ++k) {
            float place = 0.f, gain = 0.f;
            fx::bloomTapAt(k, &place, &gain);
            CHECK(place > k / 64.f && place < (k + 1) / 64.f && std::fabs(gain) > std::fabs(was));
            if (k > 0) {
                float before = 0.f, g = 0.f;
                fx::bloomTapAt(k - 1, &before, &g);
                nearest = std::fmin(nearest, (place - before) * 64.0), farthest = std::fmax(farthest, (place - before) * 64.0);
            }
            squares += static_cast<double>(gain) * gain, negative += gain < 0.f ? 1 : 0, was = gain;
        }
        SAY("bloom    the taps: %d of 64 the other way round; a 64th of BLOOM apart x %.2f to x %.2f\n", negative, nearest, farthest);
        CHECK(std::fabs(squares - 1.0) < 1e-5 && negative > 20 && negative < 44 && nearest < 0.5 && farthest > 1.5);
    }
    // THE SWELL TURNED A LITTLE LANDS WITHOUT A STEP: a held 9 kHz sine (where a step of a sample in its taps would
    // show), MIX full, BLOOM turned from 0.69 to 0.83 s: no sample-to-sample step after it larger than 1.3 of the
    // largest before it.
    {
        std::unique_ptr<Effect> e = fresh(bloom, 0.6f, 0.3f, 1.f, 1.f);
        Stereo io(4 * 48000);
        io.l = io.r = sineOf(9000.0, 0.25, io.frames());
        through(*e, io, 0, 2 * 48000);
        e->setParam(0, 0.64f);
        through(*e, io, 2 * 48000, io.frames());
        const double before = largestJump(io.l, 48000, 2 * 48000), after = largestJump(io.l, 2 * 48000, io.frames());
        SAY("bloom    BLOOM turned a little under a 9 kHz sine: the largest step after it %.2f of before\n", after / before);
        CHECK(after < 1.3 * before);
    }
    const float at[4] = {0.6f, 0.55f, 0.6f, 1.f};
    tankOnABus(bloom, at);
    // THE TAPS MOVE WHILE BLOOM MOVES (each read where it is on that sample): BLOOM turned from 0.05 s to 4 s at
    // 0.25 s, a click 2 s later, when the swell is about 1.05 s long and growing; what the click adds (against the same
    // without it, a hiss 180 dB down keeping both awake) is loudest 1.9 s after it. Read at the 0.05 s places
    // until it lands, it would be loudest within 0.15 s.
    {
        const std::size_t when = static_cast<std::size_t>(2.25 * 48000.0);
        Stereo io[2];
        for (int k = 0; k < 2; ++k) {
            io[k] = Stereo(when + 3 * 48000);
            Noise hiss(5u);
            for (std::size_t i = 0; i < io[k].frames(); ++i) io[k].l[i] = io[k].r[i] = 1e-9f * hiss.next();
            if (k == 0) io[k].l[when] = io[k].r[when] = 1.f;
            std::unique_ptr<Effect> e = fresh(bloom, 0.f, 0.3f, 0.6f, 1.f);
            through(*e, io[k], 0, 12000);
            e->setParam(0, 1.f);
            through(*e, io[k], 12000, io[k].frames());
        }
        Stereo added(3 * 48000);
        for (std::size_t i = 0; i < added.frames(); ++i) added.l[i] = io[0].l[when + i] - io[1].l[when + i], added.r[i] = io[0].r[when + i] - io[1].r[when + i];
        const double loudest = loudestFrameMs(added);
        SAY("bloom    BLOOM turning, a click 2 s on: what it adds is loudest %.0f ms after it\n", loudest);
        CHECK(loudest > 800.0 && loudest < 2900.0); // (1900 ms: the swell grows on while the click is in it)
    }
    // THE SWELL MOVES SLOWLY AND LANDS: BLOOM turned from 0.05 s to 4 s takes about eight seconds (never more than half a
    // sample a sample, so its farthest tap bends an octave down at most), and once there its taps are on whole samples
    // again: a click then adds exactly what it adds to one at 4 s all along. Two of each, the same past (noise, then BLOOM
    // turned); one of each pair then given a click. (A hiss 180 dB down all the while keeps all four awake, so their
    // lines' bends are where each other's are: one that slept would start them again when the click woke it.)
    for (double clickAt : {6.0, 9.0}) {
        const std::size_t when = static_cast<std::size_t>(clickAt * 48000.0);
        Stereo turned[2], still[2];
        Noise noise(11u);
        Stereo in(when + 6 * 48000);
        for (std::size_t i = 0; i < in.frames(); ++i) in.l[i] = in.r[i] = i < 24000 ? 0.25f * noise.next() : 1e-9f * noise.next();
        for (int k = 0; k < 2; ++k) {
            turned[k] = still[k] = in;
            if (k == 0) turned[k].l[when] = turned[k].r[when] = still[k].l[when] = still[k].r[when] = 1.f;
            std::unique_ptr<Effect> a = fresh(bloom, 0.f, 0.3f, 0.6f, 1.f), b = fresh(bloom, 1.f, 0.3f, 0.6f, 1.f);
            through(*a, turned[k], 0, 12000);
            a->setParam(0, 1.f);
            through(*a, turned[k], 12000, in.frames());
            through(*b, still[k]);
        }
        double apart = 0.0, loud = 0.0;
        for (std::size_t i = when; i < in.frames(); ++i) {
            const double added = static_cast<double>(turned[0].l[i]) - turned[1].l[i];
            apart = std::fmax(apart, std::fabs(added - (static_cast<double>(still[0].l[i]) - still[1].l[i])));
            loud = std::fmax(loud, std::fabs(added));
        }
        SAY("bloom    BLOOM turned 0.05 s to 4 s: a click %.0f s after differs from one at 4 s all along by %.1e (its own sound %.1e)\n", clickAt, apart, loud);
        CHECK(loud > 1e-4 && (clickAt < 8.0 ? apart > 0.1 * loud : apart < 1e-6));
    }
    // The rules every new effect keeps (fx/fdn.hpp): the same in any blocks, settings moving too (a tick at a time);
    // asleep 4.25 s after the tail (its swell's ring, 4 s and a little, all zeros, and a quarter of a second) and a
    // fresh one when it wakes (within 1e-9); nothing too small to hold.
    {
        // (At equal power the first 3 ms are the plain sound turned down by cos, which hardly moves: about 0 of the way.)
        const MixGot g = mixGlides(bloom, at);
        CHECK(std::fabs(g.early) < 0.05 && g.later > 0.9 && g.later < 0.99 && std::fabs(g.late - 1.0) < 1e-5);
        CHECK(faintAfterANote(bloom, at));
    }
    const float set[4] = {0.3f, 0.f, 0.6f, 0.7f}, other[4] = {0.7f, 0.2f, 0.2f, 0.3f};
    const RulesSeen seen = holdsTheRules(bloom, set, other, 10.0, true); // (`other`'s 1.1 s swell and 0.7 s tail, then 4.25 s of nothing)
    SAY("bloom    the last sample that is not zero %.2f s after a click (BLOOM 0.19 s, DECAY 0.3 s)\n", seen.lastAfterClick);
    // (Asleep a quarter of a second and the swell's 4 s ring after nothing goes round: until then the engine's floor,
    // 360 dB down, keeps the last samples from being exact zeros. The old tank's were zeros from 1 to 2 s on.)
    CHECK(seen.lastAfterClick > 4.5 && seen.lastAfterClick < 6.5);
    for (int p = 0; p < 4; ++p) {
        SAY("bloom    turned at once %-9s down: step %.2f corner %.2f   up: step %.2f corner %.2f\n", info.paramNames[p], seen.stepDown[p], seen.cornerDown[p], seen.stepUp[p], seen.cornerUp[p]);
        CHECK(seen.stepDown[p] < 1.5 && seen.stepUp[p] < 1.5 && seen.cornerDown[p] < 1.5 && seen.cornerUp[p] < 1.5); // (1.42 at most: DECAY turned up, its step as the tail grows; the old tank 1.26)
    }
    // On a bus it comes to rest: DECAY 20 s, BLOOM 4 s, TONE full.
    {
        const float longest[4] = {1.f, 1.f, 1.f, 1.f};
        const double seconds = secondsToRest(bloom, longest, kMinTempo, 200.0);
        SAY("bloom    on a bus, BLOOM 4 s, DECAY 20 s, TONE full: at rest %.1f s after the last sound\n", seconds);
        CHECK(seconds > 40.0 && seconds < 120.0);
    }
}

// The share of a run's power within a third of an octave of `hz`.
static double powerNear(const std::vector<float>& v, std::size_t from, std::size_t count, double hz) {
    double sum = 0.0;
    for (int c = -200; c <= 200; c += 10) {
        const double p = partAt(v.data() + from, count, hz * std::pow(2.0, c / 1200.0));
        sum += p * p;
    }
    return sum;
}

static void testShimmer() {
    const EffectKind sh = EffectKind::Shimmer;
    const EffectInfo& info = effectInfo(sh);
    tankRow(sh, 32, "shimmer", "SHIMMER");
    CHECK(info.defaults[0] == 0.5f && info.defaults[1] == 0.6f && info.defaults[2] == 0.6f && info.defaults[3] == 0.3f);
    CHECK(reads(sh, 0, 0.5f) == "50%" && reads(sh, 1, 0.6f) == "3.7 S" && reads(sh, 3, 0.3f) == "30%");

    // THE OCTAVES: half a second of 440 Hz, MIX full, DECAY 8.3 s; in the tail from 1 to 3 s, what is near 880 Hz and
    // near 1760 Hz against what is near 440 (and near 220: nothing goes down).
    {
        double was880 = -1e9;
        for (float amount : {0.f, 0.5f, 1.f}) {
            Stereo io(4 * 48000);
            for (std::size_t i = 0; i < 24000; ++i) io.l[i] = io.r[i] = static_cast<float>(0.3 * std::sin(2.0 * kPi * 440.0 * i / 48000.0) * std::fmin(1.0, i / 480.0) * std::fmin(1.0, (24000.0 - i) / 480.0));
            through(*fresh(sh, amount, 0.8f, 0.6f, 1.f), io);
            const double base = powerNear(io.l, 48000, 96000, 440.0) + powerNear(io.r, 48000, 96000, 440.0);
            const double up = 10.0 * std::log10((powerNear(io.l, 48000, 96000, 880.0) + powerNear(io.r, 48000, 96000, 880.0)) / base);
            const double up2 = 10.0 * std::log10((powerNear(io.l, 48000, 96000, 1760.0) + powerNear(io.r, 48000, 96000, 1760.0)) / base);
            const double down = 10.0 * std::log10((powerNear(io.l, 48000, 96000, 220.0) + powerNear(io.r, 48000, 96000, 220.0)) / base);
            SAY("shimmer  SHIMMER %3.0f%%: in the tail, an octave up %+.1f dB, two %+.1f dB, an octave down %+.1f dB against the note\n", amount * 100.0, up, up2, down);
            CHECK(up > was880 + 2.0 && down < -35.0); // (none, 50%, full: -49.5, -5.7, -2.8 dB; the old tank -43.2, -12.7, -8.1)
            if (amount == 0.f) CHECK(up < -35.0 && up2 < -35.0);
            if (amount == 1.f) CHECK(up > -15.0 && up2 > -30.0);
            was880 = up;
        }
    }
    // EXACTLY AN OCTAVE: a held 300 Hz sine for two seconds; while it is held (1 to 2 s), the strongest pitch within
    // half a semitone of 600 Hz. (Not in the free tail after it, as until 2026-12-01: there the room's own notes
    // nearest 600 Hz ring, a few hertz either way, 603.1 Hz on the 16-line engine; the shifter is not what moves it.)
    {
        Stereo io(4 * 48000);
        const std::vector<float> s = sineOf(300.0, 0.3, 96000);
        for (std::size_t i = 0; i < 96000; ++i) io.l[i] = io.r[i] = s[i] * static_cast<float>(std::fmin(1.0, (96000.0 - i) / 480.0));
        through(*fresh(sh, 1.f, 0.8f, 0.6f, 1.f), io);
        const std::vector<float> tail(io.l.begin() + 48000, io.l.begin() + 96000);
        double best = 0.0, bestHz = 0.0;
        for (int c = -50; c <= 50; ++c) {
            const double f = 600.0 * std::pow(2.0, c / 1200.0), p = partAt(tail.data(), tail.size(), f);
            if (p > best) best = p, bestHz = f;
        }
        SAY("shimmer  a held 300 Hz sine: its octave at %.2f Hz (%.2f of the note)\n", bestHz, best / partAt(tail.data(), tail.size(), 300.0));
        CHECK(std::fabs(1200.0 * std::log2(bestHz / 600.0)) < 2.5);
    }
    // NOTHING FOLDS BACK DOWN: the shifter reads twice as fast, so what goes into it above 12 kHz would come out
    // folded under 24 kHz (15 kHz to 18 kHz, 14 kHz to 20 kHz). A steady high sine, SHIMMER, TONE and MIX full: in
    // 2 to 4 s (a Hann window), the folded tone against the tone itself. (42 dB down today; with the shifter's
    // 7 kHz cut raised to 20 kHz, 11 dB.)
    for (double hz : {14000.0, 15000.0}) {
        Stereo io(4 * 48000);
        const std::vector<float> s = sineOf(hz, 0.3, io.frames());
        io.l = s, io.r = s;
        through(*fresh(sh, 1.f, 0.6f, 1.f, 1.f), io);
        std::vector<float> tail(io.l.begin() + 96000, io.l.end());
        for (std::size_t i = 0; i < tail.size(); ++i) tail[i] *= static_cast<float>(0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(i) / static_cast<double>(tail.size())));
        const double folded = 48000.0 - 2.0 * hz, below = dB(partAt(tail.data(), tail.size(), folded) / partAt(tail.data(), tail.size(), hz));
        SAY("shimmer  a steady %.0f Hz: folded to %.0f Hz %.1f dB under the tone\n", hz, folded, -below);
        CHECK(below < -30.0);
    }
    // DECAY IS A REAL TIME: SHIMMER 0, a click, MIX full: the RT60 at 500 Hz against what DECAY reads. With SHIMMER at
    // full, the whole tail's RT60 against SHIMMER 0's (the octaves pay for their wait in the shifter: no slower; the
    // octaves climb past 7 kHz and are taken away, so a little faster: at DECAY 20 s 0.44 as long. On the old 8-line
    // tank 0.988, 0.968, 0.925, 0.817, 0.581: the 16 lines are shorter, so the octaves climb out sooner.)
    const double fullTail[5] = {0.981, 0.953, 0.887, 0.704, 0.440};
    int row = 0;
    for (float decay : {0.f, 0.25f, 0.5f, 0.75f, 1.f}) {
        const double want = 0.3 * std::pow(20.0 / 0.3, decay), seconds = std::fmin(45.0, 2.0 + want * 1.3);
        const std::vector<float> ir = clickOf(*fresh(sh, 0.f, decay, 0.6f, 1.f), seconds, 1.f), full = clickOf(*fresh(sh, 1.f, decay, 0.6f, 1.f), seconds, 1.f);
        const double mid = rt60(bandOf(ir, 500.0)), whole = rt60(ir), shimmered = rt60(full);
        SAY("shimmer  decay %5.2f s: RT60 at 500 Hz x %.3f; the whole tail at SHIMMER full x %.3f of at none\n", want, mid / want, shimmered / whole);
        CHECK(std::fabs(mid / want - 1.0) < 0.1 && std::fabs(shimmered / whole - fullTail[row]) < 0.03);
        ++row;
    }
    // NOTHING BUILDS UP: a steady offset of 0.5 for 20 s at SHIMMER full, DECAY 20 s (an octave of nothing is nothing:
    // the shifter takes nothing under 40 Hz). Since 2026-12-01 no offset goes into the lines at all (under 20 Hz is
    // cut on the way in): after its first moment, nothing comes out. (On the old tank 3.9, steady; the 16 lines
    // without the cut add an offset up 17 dB over itself.)
    {
        Stereo io(20 * 48000);
        io.l.assign(io.frames(), 0.5f);
        io.r.assign(io.frames(), 0.5f);
        through(*fresh(sh, 1.f, 1.f, 1.f, 1.f), io);
        const double at10 = rmsOf(io.l, 10 * 48000, 11 * 48000), end = rmsOf(io.l, 19 * 48000, 20 * 48000);
        SAY("shimmer  a steady 0.5 at SHIMMER full, DECAY 20 s: %.3f at 10 s, %.3f at 20 s, peak %.3f\n", at10, end, static_cast<double>(peakOf(io.l)));
        CHECK(at10 < 1e-3 && end < 1e-3 && peakOf(io.l) < 0.2f); // (0.000, 0.000, peak 0.076)
    }
    for (float decay : {0.f, 0.25f, 0.6f, 1.f}) {
        const double level = tankHeld(sh, 0.5f, decay);
        SAY("shimmer  decay %3.0f%%: held noise comes out at %.1f dB\n", decay * 100.0, level);
        CHECK(level > -7.0 && level < -3.0); // (-6.0, -3.6, -3.8, -6.5; the old tank -3.9, -1.5, -2.2, -5.3: see BLOOM's)
    }
    {
        const Stereo both = clickBoth(*fresh(sh, 0.5f, 0.6f, 0.6f, 1.f), 4.0);
        const double together = alike(both.l, both.r, 0, both.frames());
        SAY("shimmer  left and right alike %.3f\n", together);
        CHECK(std::fabs(together) < 0.1);
    }
    const float at[4] = {0.5f, 0.6f, 0.6f, 1.f};
    tankOnABus(sh, at);
    {
        const MixGot g = mixGlides(sh, at);
        CHECK(std::fabs(g.early) < 0.05 && g.later > 0.9 && g.later < 0.99 && std::fabs(g.late - 1.0) < 1e-5);
        CHECK(faintAfterANote(sh, at));
    }
    const float set[4] = {0.7f, 0.f, 0.6f, 0.7f}, other[4] = {0.2f, 0.2f, 0.2f, 0.3f};
    const RulesSeen seen = holdsTheRules(sh, set, other, 3.0, true);
    SAY("shimmer  the last sample that is not zero %.2f s after a click (SHIMMER 70%%, DECAY 0.3 s)\n", seen.lastAfterClick);
    CHECK(seen.lastAfterClick > 0.5 && seen.lastAfterClick < 2.5);
    for (int p = 0; p < 4; ++p) {
        SAY("shimmer  turned at once %-9s down: step %.2f corner %.2f   up: step %.2f corner %.2f\n", info.paramNames[p], seen.stepDown[p], seen.cornerDown[p], seen.stepUp[p], seen.cornerUp[p]);
        CHECK(seen.stepDown[p] < 1.4 && seen.stepUp[p] < 1.4 && seen.cornerDown[p] < 1.6 && seen.cornerUp[p] < 1.6); // (1.51 at most today, MIX's corner; the old tank 1.26)
    }
    {
        const float longest[4] = {1.f, 1.f, 1.f, 1.f};
        const double seconds = secondsToRest(sh, longest, kMinTempo, 200.0);
        SAY("shimmer  on a bus, SHIMMER full, DECAY 20 s, TONE full: at rest %.1f s after the last sound\n", seconds);
        CHECK(seconds > 20.0 && seconds < 120.0);
    }
}

// ---- ROOM and HALL on the 16-line engine (fx/fdn.hpp, 2026-12-01; docs/plans/reverb-quality.md) ----------------

// THE STUDY'S CLICK TEST (reverb_study's "zip"): a held 220 Hz sine at 0.5 through the effect at its usual MIX, one
// setting jumped from `from` to `to` at once 1 s in. What is above 5 kHz (four high-pass sections at 5 kHz, 48 dB an
// octave: the sine is 210 dB under), its loudest 5 ms in the 50 ms after the jump, against its loudest held still
// (0.4 to 0.95 s and 1.3 to 1.9 s). dB over the steady: a setting that jumps clicks tens of dB over (the old ROOM's
// MIX +47); a glide stays under +3.
static double clickOver(EffectKind kind, int param, float from, float to) {
    std::unique_ptr<Effect> e = makeEffect(kind, 48000.f, 120.f);
    e->setParam(param, from);
    Stereo io(2 * 48000);
    io.l = io.r = sineOf(220.0, 0.5, io.frames());
    through(*e, io, 0, 48000);
    e->setParam(param, to);
    through(*e, io, 48000, io.frames());
    std::vector<double> h(io.l.begin(), io.l.end());
    const double w0 = 2.0 * kPi * 5000.0 / 48000.0, alpha = std::sin(w0) / (2.0 * 0.70710678), c = std::cos(w0);
    const double b0 = (1.0 + c) / 2.0 / (1.0 + alpha), b1 = -(1.0 + c) / (1.0 + alpha), a1 = -2.0 * c / (1.0 + alpha), a2 = (1.0 - alpha) / (1.0 + alpha);
    for (int stage = 0; stage < 4; ++stage) {
        double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
        for (double& v : h) {
            const double y = b0 * v + b1 * x1 + b0 * x2 - a1 * y1 - a2 * y2;
            x2 = x1, x1 = v, y2 = y1, y1 = y, v = y;
        }
    }
    const auto loudest = [&](double a, double b) {
        double most = 0.0;
        for (std::size_t at = static_cast<std::size_t>(a * 48000.0); at + 240 <= static_cast<std::size_t>(b * 48000.0); at += 240) {
            double e2 = 0.0;
            for (std::size_t i = at; i < at + 240; ++i) e2 += h[i] * h[i];
            most = std::fmax(most, e2 / 240.0);
        }
        return most;
    };
    return 10.0 * std::log10(loudest(1.0, 1.05) / std::fmax(std::fmax(loudest(0.4, 0.95), loudest(1.3, 1.9)), 1e-30));
}
// HOW WIDE A HELD 1 kHz SINE COMES BACK (Hz holding 90% of the power near it, seconds 1 to 3.7), MIX full: a room whose
// lines are bent smears a held note a little in pitch. The old HALL (bends 0.4 ms) 5.3 Hz.
static double widthAt1k(EffectKind kind, float size, float second) {
    std::unique_ptr<Effect> e = fresh(kind, size, second, kind == EffectKind::Hall ? 0.5f : 1.f, 1.f);
    Stereo io(4 * 48000);
    io.l = io.r = sineOf(1000.0, 0.5, io.frames());
    through(*e, io);
    const std::size_t n = 131072;
    const std::vector<double> size1 = spectrumOf(io.l.data() + 48000, n);
    const double bin = 48000.0 / static_cast<double>(n);
    const std::size_t mid = static_cast<std::size_t>(std::lround(1000.0 / bin));
    double total = 0.0;
    for (std::size_t i = mid - 300; i <= mid + 300; ++i) total += size1[i] * size1[i];
    double got = size1[mid] * size1[mid];
    std::size_t r = 0;
    while (got < 0.9 * total && r < 300) ++r, got += size1[mid + r] * size1[mid + r] + size1[mid - r] * size1[mid - r];
    return 2.0 * static_cast<double>(r) * bin;
}
// HELD WHITE NOISE, MIX full: the room's power in an octave about `hz` against the noise's, less the same at 1 kHz (dB).
static double noiseShape(EffectKind kind, float size, float second, double hz) {
    std::unique_ptr<Effect> e = fresh(kind, size, second, kind == EffectKind::Hall ? 0.5f : 1.f, 1.f);
    Stereo io(4 * 48000);
    Noise noise(5u);
    for (std::size_t i = 0; i < io.frames(); ++i) io.l[i] = io.r[i] = 0.25f * noise.next();
    const std::vector<float> in = io.l;
    through(*e, io);
    const auto band = [&](const std::vector<float>& v, double at) {
        double sum = 0.0;
        for (int w = 0; w < 2; ++w) {
            const std::vector<double> s = spectrumOf(v.data() + 48000 + static_cast<std::size_t>(w) * 65536, 65536);
            for (std::size_t i = static_cast<std::size_t>(at / 1.41421356 / (48000.0 / 65536.0)); i < static_cast<std::size_t>(at * 1.41421356 / (48000.0 / 65536.0)); ++i) sum += s[i] * s[i];
        }
        return sum;
    };
    return 10.0 * std::log10(band(io.l, hz) / band(in, hz)) - 10.0 * std::log10(band(io.l, 1000.0) / band(in, 1000.0));
}
// The chord of the study (C3 E3 G3 C4, band-limited saws, 2 s, centred), 3 s long.
static std::vector<float> studyChord() {
    std::vector<float> v(3 * 48000, 0.f);
    const double notes[4] = {130.81, 164.81, 196.0, 261.63};
    for (std::size_t i = 0; i < 2 * 48000; ++i) {
        const double t = static_cast<double>(i) / 48000.0;
        double sum = 0.0;
        for (double f : notes)
            for (int h = 1; h * f < 18000.0; ++h) sum += std::sin(2.0 * kPi * h * f * t) / h;
        v[i] = static_cast<float>(0.09 * sum * (i < 240 ? static_cast<double>(i) / 240.0 : 1.0));
    }
    return v;
}

// THE STUDY'S MEASURES, AS BOUNDS (docs/plans/reverb-quality.md, R1 and R2). A click, MIX full, at the settings
// named, the left side; tests/measure.hpp's readers (the Python ones in tools/reverb_metrics.py read the two sides
// together, so their figures differ a little). Measured 2026-12-01, and what the old ROOM and HALL read:
//                     density 0-20/20-50   ringing sd/top   bumps sd/flutter   C80    EDT/T30   treble/bass ratio
//   HALL (usual)      see --measure: each CHECK below carries the figure it was set from
// The old Schroeder ROOM read density 0.19 / 0.26, ringing 19 dB, flutter 19; the old 8-line HALL 0.20 / 0.58,
// C80 +4.1, EDT/RT 0.60, treble ratio 0.62 (the Python readers). Each bound fails the old one it is about.
struct StudyRow {
    const char* name;
    EffectKind kind;
    float size, second;
};
static void testReverbQuality() {
    const EffectKind room = EffectKind::Reverb, hall = EffectKind::Hall;
    const StudyRow rows[] = {{"hall usual", hall, 0.6f, 0.45f}, {"hall small", hall, 0.f, 0.45f}, {"hall large", hall, 1.f, 0.45f}, {"hall 6 s", hall, 0.6f, 0.7088f},
                             {"room usual", room, 0.6f, 0.5f}, {"room small", room, 0.3f, 0.5f}, {"room large", room, 1.f, 0.5f}};
    for (const StudyRow& row : rows) {
        const bool isHall = row.kind == hall;
        const Stereo io = clickBoth(*fresh(row.kind, row.size, row.second, isHall ? 0.5f : 1.f, 1.f), isHall && row.second > 0.5f ? 12.0 : 6.0);
        const std::vector<float>& ir = io.l;
        const double t30 = fallOf(ir, 5.0, 35.0), edt = fallOf(ir, 0.0, 10.0);
        const double nedA = echoDensity(ir, 0.0, 20.0), nedB = echoDensity(ir, 20.0, 50.0);
        const TailFine fine = fineOf(ir, t30);
        const Bumps bumps = bumpsOf(ir);
        const double c80 = c80Of(ir);
        const double r500 = rt60(bandOf(ir, 500.0)), r1k = rt60(bandOf(ir, 1000.0)), r2k = rt60(bandOf(ir, 2000.0)), r4k = rt60(bandOf(ir, 4000.0)), r125 = rt60(bandOf(ir, 125.0)), r250 = rt60(bandOf(ir, 250.0));
        const double treble = (r2k + r4k) / (r500 + r1k), bass = (r125 + r250) / (r500 + r1k);
        const double early = alike(io.l, io.r, 1, 3840), tail = alike(io.l, io.r, 3840, 96000);
        SAY("quality  %-10s first sound %.1f ms; density %.2f / %.2f; ringing %.2f / %.2f dB; bumps %.2f dB, flutter %.1f; C80 %+.1f dB; EDT/T30 %.2f (T30 %.2f s); treble %.2f bass %.2f; sides alike %.3f / %.3f\n", row.name,
            static_cast<double>(onsetOf(ir)) / 48.0, nedA, nedB, fine.sd, fine.top, bumps.sd, bumps.flutter, c80, edt / t30, t30, treble, bass, early, tail);
        CHECK(nedA > 0.85 && nedB > 0.88);                // dense from the start (the old ones 0.2 and 0.26 to 0.58)
        CHECK(fine.sd < (isHall ? 6.6 : 7.0) && fine.top < 11.0); // no ringing notes (noise 5.6; the old ROOM 19)
        CHECK(bumps.sd < 1.3 && bumps.flutter < 11.0);    // no flutter (the old ROOM 19, the old HALL 13.4)
        CHECK(std::fabs(early) < 0.1 && std::fabs(tail) < 0.1);
        if (isHall) {
            CHECK(c80 > -4.0 && c80 < 2.0 && edt / t30 > (row.size == 0.6f && row.second < 0.5f ? 0.75 : 0.67)); // no slap (the old HALL +4.1, 0.60)
            CHECK(bass > 1.0 && bass < 1.3);
            if (row.second < 0.5f) CHECK(treble > 0.72 && treble < 0.92); // a real hall's treble (the old HALL 0.62)
        } else {
            CHECK(onsetOf(ir) < 5 * 48);                          // the room answers within 5 ms (the old one 29.7 ms at every SIZE)
            CHECK(treble > 0.6 && bass > 0.9 && bass < 1.2);
        }
    }
    // A HELD NOTE IS NOT SMEARED (a 1 kHz sine's width; the old HALL 5.3 Hz).
    for (EffectKind kind : {hall, room}) {
        const double width = widthAt1k(kind, 0.6f, kind == hall ? 0.45f : 0.5f);
        SAY("quality  %s: a held 1 kHz sine comes back %.2f Hz wide\n", effectInfo(kind).name, width);
        CHECK(width < 4.0 && width > 0.3);
    }
    // BALANCED OVER FREQUENCY: ROOM fed held white noise, under 250 Hz within 2 dB of 1 kHz (the old ROOM at SIZE full
    // +3 to +5 dB, and 8 kHz -10 dB).
    for (float size : {0.3f, 0.6f, 1.f}) {
        const double low = noiseShape(room, size, 0.5f, 125.0), lowMid = noiseShape(room, size, 0.5f, 250.0), top = noiseShape(room, size, 0.5f, 8000.0);
        SAY("quality  ROOM size %3.0f%%: held noise at 125 Hz %+.1f dB, 250 Hz %+.1f dB, 8 kHz %+.1f dB against 1 kHz\n", size * 100.0, low, lowMid, top);
        CHECK(low < 2.0 && lowMid < 2.0 && low > -4.0 && top > -6.0);
    }
    // NO CLIPPING, AND THE LEVEL: the study's chord, MIX full. ROOM at SIZE full peaks at -1.9 dBFS (the old one
    // +0.4); ROOM's and HALL's chord at their usual settings sit at -1.1 and -0.7 dB, the old HALL's -1.0.
    {
        const std::vector<float> chord = studyChord();
        for (const StudyRow& row : {StudyRow{"room large", room, 1.f, 0.5f}, StudyRow{"room usual", room, 0.6f, 0.5f}, StudyRow{"hall usual", hall, 0.6f, 0.45f}}) {
            Stereo io(chord.size());
            io.l = io.r = chord;
            through(*fresh(row.kind, row.size, row.second, row.kind == hall ? 0.5f : 1.f, 1.f), io);
            const double level = dB(std::sqrt((rmsOf(io.l) * rmsOf(io.l) + rmsOf(io.r) * rmsOf(io.r)) / 2.0) / rmsOf(chord));
            const float peak = std::fmax(peakOf(io.l), peakOf(io.r));
            SAY("quality  %-10s the chord: peak %.1f dBFS, %.1f dB against what went in\n", row.name, dB(peak), level);
            CHECK(peak < 0.89f && level > -3.0 && level < 0.5);
            if (row.size == 0.6f) CHECK(std::fabs(level - -1.0) < 0.6); // (HALL and ROOM at their usual settings: the old HALL's -1.0)
        }
    }
    // EVERY SETTING GLIDES: the click test, each setting jumped end to end (the old ROOM: SIZE +29 dB, DAMPING +11.5,
    // MIX +47; the old HALL's SIZE +7.8).
    const struct { EffectKind kind; int param; float from, to; } jumps[] = {{room, 0, 0.1f, 0.9f}, {room, 1, 0.1f, 0.9f}, {room, 2, 0.f, 1.f}, {hall, 0, 0.1f, 0.9f},
                                                                           {hall, 1, 0.1f, 0.9f}, {hall, 2, 0.2f, 0.9f}, {hall, 3, 0.f, 1.f}, {room, 0, 0.9f, 0.1f}, {hall, 0, 0.9f, 0.1f}};
    for (const auto& j : jumps) {
        const double over = clickOver(j.kind, j.param, j.from, j.to);
        SAY("quality  %-6s %-8s %3.0f%% to %3.0f%% at once: above 5 kHz %+.1f dB over held still\n", effectInfo(j.kind).name, effectInfo(j.kind).paramNames[j.param], j.from * 100.0, j.to * 100.0, over);
        CHECK(over < 3.0);
    }
}

// HOW MUCH A HELD NOTE'S OCTAVE FLUTTERS AT THE SHIFTER'S SPLICES (SHIMMER; reverb_metrics.py's "grains", read on one
// side): a note `hz` held 5 s, MIX full; its octave (a band-pass at 2 hz, Q 20) as a 5 ms envelope in dB over seconds
// 2 to 5, its slow course taken out (a 41-point running mean), and the loudest of its spectrum from 10 to 100 Hz over
// the median there, dB. Two grains splice every half window (30 ms: 33 Hz); out of step with the note, each splice
// dips the octave, and a dip that comes round at one rate is a flutter.
static double octaveFlutter(EffectKind kind, float shimmer, double hz) {
    Stereo io(5 * 48000);
    io.l = io.r = sineOf(hz, 0.3, io.frames());
    through(*fresh(kind, shimmer, 0.6f, 0.6f, 1.f), io);
    const double w0 = 2.0 * kPi * 2.0 * hz / 48000.0, alpha = std::sin(w0) / (2.0 * 20.0), a0 = 1.0 + alpha;
    const double b0 = alpha / a0, a1 = -2.0 * std::cos(w0) / a0, a2 = (1.0 - alpha) / a0;
    double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
    std::vector<double> band(io.frames());
    for (std::size_t i = 0; i < io.frames(); ++i) {
        const double y = b0 * io.l[i] - b0 * x2 - a1 * y1 - a2 * y2;
        x2 = x1, x1 = io.l[i], y2 = y1, y1 = y, band[i] = y;
    }
    std::vector<double> d;
    for (std::size_t at = 2 * 48000; at + 240 <= io.frames(); at += 240) {
        double e = 0.0;
        for (std::size_t i = at; i < at + 240; ++i) e += band[i] * band[i];
        d.push_back(10.0 * std::log10(e / 240.0 + 1e-30));
    }
    const int n = static_cast<int>(d.size()), k = 20;
    std::vector<double> r(d.size());
    for (int i = 0; i < n; ++i) {
        double sum = 0.0;
        for (int j = i - k; j <= i + k; ++j) sum += d[static_cast<std::size_t>(j < 0 ? 0 : (j >= n ? n - 1 : j))];
        r[static_cast<std::size_t>(i)] = (d[static_cast<std::size_t>(i)] - sum / (2 * k + 1)) * (0.5 - 0.5 * std::cos(2.0 * kPi * i / (n - 1)));
    }
    std::vector<double> power;
    for (double f = 10.0; f <= 100.0; f += 1.0 / 3.0) {
        double re = 0.0, im = 0.0;
        for (int i = 0; i < n; ++i) re += r[static_cast<std::size_t>(i)] * std::cos(2.0 * kPi * f * i / 200.0), im += r[static_cast<std::size_t>(i)] * std::sin(2.0 * kPi * f * i / 200.0);
        power.push_back(re * re + im * im);
    }
    std::vector<double> sorted = power;
    std::sort(sorted.begin(), sorted.end());
    return 10.0 * std::log10(*std::max_element(power.begin(), power.end()) / sorted[sorted.size() / 2]);
}

// BLOOM AND SHIMMER ON THE 16-LINE ENGINE (2026-12-01; docs/plans/reverb-quality.md, "BLOOM and SHIMMER as built"):
// the study's measures as bounds, as testReverbQuality holds ROOM's and HALL's, and what makes each itself. Each
// bound fails the old 8-line tank it is about (its figure in brackets, measured the same way).
static const double kOldBloomChord = -1.64, kOldShimmerChord = 1.28; // (the old tank's, measured by this test on the commit before)
static void testBloomShimmerQuality() {
    const EffectKind bloom = EffectKind::Bloom, shimmer = EffectKind::Shimmer;
    // THE TAIL: a click, MIX full, the left side. BLOOM's measured from its swell's loudest 50 ms on (before it the
    // swell is rising, not falling).
    struct Row { const char* name; EffectKind kind; float first, decay; };
    for (const Row& row : {Row{"bloom usual", bloom, 0.6f, 0.55f}, Row{"bloom 0.29 s", bloom, 0.4f, 0.55f}, Row{"bloom 4 s", bloom, 1.f, 0.55f},
                           Row{"shimmer usual", shimmer, 0.5f, 0.6f}, Row{"shimmer full", shimmer, 1.f, 0.6f}, Row{"shimmer none", shimmer, 0.f, 0.6f}}) {
        const bool isBloom = row.kind == bloom;
        const Stereo io = clickBoth(*fresh(row.kind, row.first, row.decay, 0.6f, 1.f), isBloom ? 12.0 : 8.0);
        const std::size_t from = isBloom ? static_cast<std::size_t>(loudestFrameMs(io) * 48.0) : 0;
        const std::vector<float> ir(io.l.begin() + static_cast<std::ptrdiff_t>(from), io.l.end()), right(io.r.begin() + static_cast<std::ptrdiff_t>(from), io.r.end());
        const double t30 = fallOf(ir, 5.0, 35.0);
        const double nedA = echoDensity(ir, 0.0, 20.0), nedB = echoDensity(ir, 20.0, 50.0);
        const TailFine fine = fineOf(ir, t30);
        const Bumps bumps = bumpsOf(ir);
        const double r500 = rt60(bandOf(ir, 500.0)), r1k = rt60(bandOf(ir, 1000.0)), r2k = rt60(bandOf(ir, 2000.0)), r4k = rt60(bandOf(ir, 4000.0));
        const double treble = (r2k + r4k) / (r500 + r1k), sides = alike(ir, right, 0, 4 * 48000);
        SAY("bloomsh  %-13s from %5.0f ms: density %.2f / %.2f; ringing %.2f / %.2f dB; bumps %.2f dB, flutter %.1f; T30 %.2f s; treble %.2f; sides alike %.3f\n", row.name,
            static_cast<double>(from) / 48.0, nedA, nedB, fine.sd, fine.top, bumps.sd, bumps.flutter, t30, treble, sides);
        CHECK(nedA > 0.85 && nedB > 0.88);                                  // dense (the old SHIMMER 0.39 in its first 20 ms)
        CHECK(fine.sd < (row.first == 1.f && !isBloom ? 6.75 : 6.6) && fine.top < (row.first == 1.f && !isBloom ? 12.5 : 11.5)); // no ringing notes (the old ones 6.6 to 7.4 dB; SHIMMER full 6.84 / 12.6)
        CHECK(bumps.sd < 1.3 && bumps.flutter < 11.0);                      // no flutter
        CHECK(std::fabs(sides) < 0.1);                                      // wide
        if (row.first != 1.f || isBloom) CHECK(treble > 0.72 && treble < 0.95); // (SHIMMER at full: its octaves lengthen the top)
    }
    // BLOOM'S SWELL KEPT: its loudest 50 ms within 20% of the old one's at the same settings (the old: 350, 750, 1650,
    // 4000 ms at BLOOM 0.29, 0.69, 1.67 and 4 s); and the first quarter of the swell well under its last.
    {
        const double old[4] = {350.0, 750.0, 1650.0, 4000.0};
        const float settings[4] = {0.4f, 0.6f, 0.8f, 1.f};
        for (int i = 0; i < 4; ++i) {
            const double swell = 0.05 * std::pow(80.0, settings[i]);
            const double loudest = loudestFrameMs(clickBoth(*fresh(bloom, settings[i], 0.55f, 0.6f, 1.f), swell + 4.0));
            SAY("bloomsh  BLOOM %.2f s: loudest 50 ms at %.0f ms (the old tank %.0f)\n", swell, loudest, old[i]);
            CHECK(std::fabs(loudest / old[i] - 1.0) < 0.2);
        }
    }
    // SHIMMER'S OCTAVE: clearer, and it flutters less at the splices. A held note's octave over four notes (the old
    // tank: 39.4 dB on average, 33 to 49; the sixteen bent lines smooth what the splices dip). How loud the octave is
    // in the tail of half a second of 440 Hz is testShimmer's (50% -5.7 dB, full -2.8; the old -12.7 and -8.1).
    {
        double sum = 0.0;
        for (double hz : {330.0, 440.0, 554.37, 659.25}) {
            const double f = octaveFlutter(shimmer, 1.f, hz);
            SAY("bloomsh  SHIMMER full, a held %.0f Hz: its octave flutters %.1f dB over the rest of its envelope's spectrum\n", hz, f);
            sum += f;
        }
        SAY("bloomsh  ...on average %.1f dB\n", sum / 4.0);
        CHECK(sum / 4.0 < 30.0); // (23.6 today)
    }
    // LEVEL, MIX full: the study's chord (C3 E3 G3 C4 saws, 2 s) as loud as through the old ones, on average over
    // BLOOM 0.05, 0.29, 0.69 and 4 s, and SHIMMER 0, 50% and full (the old: -1.64 and +1.28 dB; today -1.02 and +1.35);
    // held white noise is then 1.6 to 1.9 dB under the old (the new tails are darker at the very top, where white
    // noise has most of its power).
    {
        const std::vector<float> chord = studyChord();
        const auto chordLevel = [&](EffectKind kind, float first) {
            Stereo io(chord.size());
            io.l = io.r = chord;
            through(*fresh(kind, first, -1.f, -1.f, 1.f), io);
            return dB(std::sqrt((rmsOf(io.l) * rmsOf(io.l) + rmsOf(io.r) * rmsOf(io.r)) / 2.0) / rmsOf(chord));
        };
        double b = 0.0, sh = 0.0;
        for (float first : {0.f, 0.4f, 0.6f, 1.f}) b += chordLevel(bloom, first) / 4.0;
        for (float first : {0.f, 0.5f, 1.f}) sh += chordLevel(shimmer, first) / 3.0;
        const double heldB = tankHeld(bloom, 0.6f, 0.55f), heldSh = tankHeld(shimmer, 0.5f, 0.6f);
        SAY("bloomsh  the chord on average: BLOOM %+.2f dB, SHIMMER %+.2f dB; held noise at the usual settings %.2f, %.2f dB\n", b, sh, heldB, heldSh);
        CHECK(std::fabs(b - kOldBloomChord) < 0.75 && std::fabs(sh - kOldShimmerChord) < 0.75);
    }
    // A HELD NOTE IS NOT SMEARED: a 1 kHz sine's width, MIX full (the old ones 2.67 Hz, in reverb_metrics.py).
    for (EffectKind kind : {bloom, shimmer}) {
        std::unique_ptr<Effect> e = fresh(kind, kind == bloom ? 0.6f : 0.f, 0.55f, 0.6f, 1.f);
        Stereo io(4 * 48000);
        io.l = io.r = sineOf(1000.0, 0.5, io.frames());
        through(*e, io);
        const std::size_t n = 131072;
        const std::vector<double> size1 = spectrumOf(io.l.data() + 48000, n);
        const double bin = 48000.0 / static_cast<double>(n);
        const std::size_t mid = static_cast<std::size_t>(std::lround(1000.0 / bin));
        double total = 0.0;
        for (std::size_t i = mid - 300; i <= mid + 300; ++i) total += size1[i] * size1[i];
        double got = size1[mid] * size1[mid];
        std::size_t r = 0;
        while (got < 0.9 * total && r < 300) ++r, got += size1[mid + r] * size1[mid + r] + size1[mid - r] * size1[mid - r];
        SAY("bloomsh  %-7s a held 1 kHz sine comes back %.2f Hz wide\n", effectInfo(kind).name, 2.0 * static_cast<double>(r) * bin);
        CHECK(2.0 * static_cast<double>(r) * bin < 3.5);
    }
    // NO STEADY OFFSET: an offset held 8 s, MIX full; what comes out at 6 to 8 s (BLOOM's swell is 0.69 s: long over).
    // Without the cut on the way in, the sixteen lines add it up 13 to 17 dB over itself (an FM-6 pad with an offset in
    // it came out of BLOOM 10 dB louder than the pad; the old tank +6 dB).
    for (EffectKind kind : {bloom, shimmer}) {
        Stereo io(8 * 48000);
        io.l.assign(io.frames(), 0.25f), io.r.assign(io.frames(), 0.25f);
        through(*fresh(kind, -1.f, -1.f, -1.f, 1.f), io);
        SAY("bloomsh  %-7s a steady offset of 0.25: %.2e at 6 to 8 s\n", effectInfo(kind).name, rmsOf(io.l, 6 * 48000, 8 * 48000));
        CHECK(rmsOf(io.l, 6 * 48000, 8 * 48000) < 1e-3);
    }
    // ...and ROOM and HALL the same (owner, 2026-12-01; they came out 12.3 and 14.1 dB over the offset before).
    for (int which = 0; which < 2; ++which) {
        Stereo io(8 * 48000);
        io.l.assign(io.frames(), 0.25f), io.r.assign(io.frames(), 0.25f);
        through(*(which == 0 ? fresh(EffectKind::Reverb, -1.f, -1.f, 1.f) : fresh(EffectKind::Hall, -1.f, -1.f, -1.f, 1.f)), io);
        SAY("bloomsh  %-7s a steady offset of 0.25: %.2e at 6 to 8 s\n", which == 0 ? "REVERB" : "HALL", rmsOf(io.l, 6 * 48000, 8 * 48000));
        CHECK(rmsOf(io.l, 6 * 48000, 8 * 48000) < 1e-3);
    }
    // MIX 0 IS THE SOUND UNTOUCHED, TO THE BIT, AWAKE: a burst of noise, then a run of -0 while the tail goes round (an
    // output of -0 x 1 + 0 x the tail would be +0 where the tail is above zero).
    for (EffectKind kind : {bloom, shimmer}) {
        std::unique_ptr<Effect> e = fresh(kind, -1.f, -1.f, -1.f, 0.f);
        Stereo io(48000);
        Noise noise(9u);
        for (std::size_t i = 0; i < 4800; ++i) io.l[i] = io.r[i] = 0.25f * noise.next();
        for (std::size_t i = 4800; i < io.frames(); ++i) io.l[i] = io.r[i] = -0.f;
        const Stereo in = io;
        through(*e, io);
        CHECK(std::memcmp(io.l.data(), in.l.data(), io.frames() * sizeof(float)) == 0 && std::memcmp(io.r.data(), in.r.data(), io.frames() * sizeof(float)) == 0);
    }
    // EVERY SETTING GLIDES: the click test, each jumped end to end (the old ones: BLOOM's MIX +4.7 dB).
    for (EffectKind kind : {bloom, shimmer})
        for (int p = 0; p < 4; ++p) {
            const double over = clickOver(kind, p, p == 3 ? 0.f : 0.1f, p == 3 ? 1.f : 0.9f);
            SAY("bloomsh  %-7s %-8s jumped at once: above 5 kHz %+.1f dB over held still\n", effectInfo(kind).name, effectInfo(kind).paramNames[p], over);
            CHECK(over < 3.0);
        }
}

// ROOM (REVERB), REBUILT 2026-12-01 on HALL's engine with short lines. Its table, what its settings do, and the house
// rules (testReverbTail has its tails, testReverbQuality the study's measures).
static void testRoom() {
    const EffectKind room = EffectKind::Reverb;
    // THE GAP before the room answers follows SIZE: 0.3 to 3 ms, to the sample (and the click is in it from there).
    {
        const float sizes[4] = {0.f, 0.3f, 0.6f, 1.f};
        for (float size : sizes) {
            const std::vector<float> ir = clickOf(*fresh(room, size, 0.5f, 1.f), 0.1, 1.f);
            const long gap = std::lround((0.3f + 2.7f * size) * 48.f);
            SAY("room     size %3.0f%%: first sound at %ld samples (the gap %ld, then the first early echo)\n", size * 100.0, soundAt(ir), gap);
            const long first = size == 0.f ? 17 : (size == 0.3f ? 58 : (size == 0.6f ? 98 : 152)); // (the first early echo: 3, 2, 6 and 8 samples on)
            CHECK(soundAt(ir) == first && soundAt(ir) > gap && soundAt(ir) < 5 * 48);
        }
    }
    // SIZE IS THE ROOM, AND HOW LONG IT RINGS: in the middle (500 Hz) 0.3 x 8 ^ SIZE seconds, within 3% up to DAMPING
    // 50%. Full DAMPING's corner (1.5 kHz) takes a little at 500 Hz too: 0.80 to 0.89 as long.
    for (float size : {0.f, 0.3f, 0.6f, 1.f})
        for (float damping : {0.f, 0.5f, 1.f}) {
            const double want = 0.3 * std::pow(8.0, size);
            const std::vector<float> ir = clickOf(*fresh(room, size, damping, 1.f), 2.0 + 2.0 * want, 1.f);
            const double mid = rt60(bandOf(ir, 500.0)), high = rt60(bandOf(ir, 8000.0));
            SAY("room     size %3.0f%% damping %3.0f%%: RT60 at 500 Hz %.2f s (x %.3f), at 8 kHz x %.2f\n", size * 100.0, damping * 100.0, mid, mid / want, high / want);
            CHECK(damping < 1.f ? std::fabs(mid / want - 1.0) < 0.03 : (mid / want > 0.78 && mid / want < 0.91));
            // DAMPING: the top dies sooner (8 kHz: 0.54 to 0.78 as long at none, 0.22 to 0.47 at full).
            if (damping == 0.f) CHECK(high / want > 0.5 && high / want < 0.85);
            if (damping == 1.f) CHECK(high / want > 0.18 && high / want < 0.5);
        }
    // A SOUND ON ONE SIDE IS HEARD FIRST ON ITS SIDE (six of each side's eight early echoes read their own side), and
    // then the room fills both: the first 50 ms of a click on the left, the right against the left; then the tail.
    for (EffectKind kind : {room, EffectKind::Hall}) {
        const Stereo one = clickBoth(*fresh(kind, 0.6f, kind == room ? 0.5f : 0.45f, kind == room ? 1.f : 0.5f, 1.f), 2.0, 1.f, 0.f);
        const std::size_t o = static_cast<std::size_t>(onsetOf(one.l));
        const double first = dB(rmsOf(one.r, o, o + 2400) / rmsOf(one.l, o, o + 2400)), later = dB(rmsOf(one.r, o + 9600, 96000) / rmsOf(one.l, o + 9600, 96000));
        SAY("room     %s, a click on the left: the right is %.1f dB of the left over the first 50 ms, %.1f dB after 200 ms\n", effectInfo(kind).name, first, later);
        CHECK(first < -2.0 && first > -12.0 && std::fabs(later) < 1.5);
    }
    // MIX: the sound and the room swap over at equal power, as HALL's (until 2026-12-01 the dry eased to half).
    {
        const std::vector<float> in = sineOf(1000.0, 0.25, 48000);
        std::vector<float> out, all;
        wetOf(*fresh(room, 0.6f, 0.5f, 1.f), in, &all);
        for (float mix : {0.f, 0.3f, 0.5f}) {
            wetOf(*fresh(room, 0.6f, 0.5f, mix), in, &out);
            const float dry = std::cos(1.5707963f * mix), share = std::sin(1.5707963f * mix);
            double worst = 0.0;
            for (std::size_t i = 0; i < in.size(); ++i) worst = std::fmax(worst, std::fabs(out[i] - (dry * in[i] + share * all[i])));
            SAY("room     MIX %3.0f%%: the sound times cos and the room alone times sin, %.1e apart at most\n", mix * 100.0, worst);
            CHECK(worst < 2e-6 && (mix > 0.f || out == in)); // (MIX 0: the sound untouched, to the bit)
        }
    }
    // SILENCE IN, SILENCE OUT, AND NOTHING TOO SMALL TO HOLD on the way (flush-to-zero off): a quarter of a second after
    // the room holds nothing over 240 dB down it is asleep, exact zeros.
    {
        struct Row { float size, damping, mix; double asleepBy; };
        for (const Row& row : {Row{0.6f, 0.5f, 1.f, 3.68}, Row{0.f, 1.f, 0.5f, 1.28}, Row{1.f, 0.f, 1.f, 8.11}}) {
            std::unique_ptr<Effect> r = fresh(room, row.size, row.damping, row.mix);
            const TooSmall marks;
            Stereo io(static_cast<std::size_t>((row.asleepBy + 2.0) * 48000.0));
            io.l[0] = io.r[0] = 1.f;
            through(*r, io);
            const bool seen = marks.seen();
            std::size_t last = 0;
            for (std::size_t i = 1; i < io.frames(); ++i) last = io.l[i] != 0.f || io.r[i] != 0.f ? i : last;
            SAY("room     size %3.0f%% damping %3.0f%%: the last sample that is not zero is %.2f s in\n", row.size * 100.0, row.damping * 100.0, static_cast<double>(last) / 48000.0);
            CHECK(!seen && std::fabs(static_cast<double>(last) / 48000.0 - row.asleepBy) < 0.06 * row.asleepBy && io.l.back() == 0.f);
        }
        CHECK(sameFlushed(room, 0.6f, 0.5f, 0.5f, -1.f, 3.0) && sameFlushed(room, 0.1f, 0.2f, 1.f, -1.f, 4.0));
        std::unique_ptr<Effect> r = fresh(room, 0.6f, 0.5f, 1.f);
        const TailTimes took = tailTimes(*r, 12);
        SAY("flush    room (flush-to-zero OFF): a block takes %.2f us early, %.2f us at its slowest, %.2f us at the end (asleep)\n", took.early, took.slowest, took.late);
        CHECK(took.slowest < 3.0 * took.early + 5.0 && took.late < 0.5 * took.early + 1.0);
    }
    // HOWEVER IT IS CUT INTO BLOCKS, THE SAME TO THE LAST BIT (settings at rest): 60 s four ways, through the tail, the
    // sleep, a waking part way through a block by a faint sound, and the sleep again. Three rooms, one on a bus.
    {
        struct Cut { float size, damping, mix; bool bus; };
        for (const Cut& c : {Cut{0.6f, 0.5f, 0.5f, false}, Cut{0.05f, 1.f, 1.f, false}, Cut{1.f, 0.f, 0.7f, true}}) {
            const std::size_t second = 48000;
            std::vector<float> in(60 * second, 0.f);
            Noise noise(31u);
            for (std::size_t i = 0; i < 4800; ++i) in[1000 + i] = 0.5f * noise.next();
            in[40 * second + 1237] = 5e-5f;
            std::vector<float> ways[4];
            const std::size_t sizes[4] = {64, 48, 0, 256};
            for (int way = 0; way < 4; ++way) {
                std::unique_ptr<Effect> r = fresh(room, c.size, c.damping, c.mix);
                if (c.bus) r->setOnBus(true);
                Stereo io(in.size());
                io.l = in;
                for (std::size_t i = 0; i < in.size(); ++i) io.r[i] = -0.5f * in[i];
                for (std::size_t at = 0, n = sizes[way] ? sizes[way] : 1; at < io.frames(); at += n, n = sizes[way] ? sizes[way] : n % 61 + 1) {
                    if (at + n > io.frames()) n = io.frames() - at;
                    r->process(io.l.data() + at, io.r.data() + at, static_cast<int>(n));
                }
                ways[way] = io.l;
                ways[way].insert(ways[way].end(), io.r.begin(), io.r.end());
            }
            bool same = true;
            for (int way = 1; way < 4; ++way) same = same && ways[way] == ways[0];
            std::size_t lastBefore = 0, lastAfter = 0;
            for (std::size_t i = 0; i < 40 * second; ++i) lastBefore = ways[0][i] != 0.f ? i : lastBefore;
            for (std::size_t i = 40 * second; i < 60 * second; ++i) lastAfter = ways[0][i] != 0.f ? i : lastAfter;
            SAY("room     size %3.0f%% damping %3.0f%%%s: cut four ways %s; asleep from %.2f s, woken and asleep again from %.2f s\n", c.size * 100.0, c.damping * 100.0, c.bus ? " on a bus" : "", same ? "the same" : "APART",
                static_cast<double>(lastBefore) / 48000.0, static_cast<double>(lastAfter) / 48000.0);
            CHECK(same && lastBefore > second && lastBefore < 20 * second && lastAfter > 40 * second && lastAfter < 50 * second);
        }
    }
    // WOKEN, IT PLAYS AS ONE FRESH FROM THE BOX (what is left in it is under 240 dB down), and a setting turned while it
    // slept is simply there. Asleep at MIX 0 the sound is not touched.
    {
        std::unique_ptr<Effect> slept = fresh(room, 0.2f, 0.5f, 0.7f), box = fresh(room, 0.2f, 0.5f, 0.7f), turned = fresh(room, 1.f, 0.f, 0.f);
        const Stereo first = clickBoth(*slept, 3.0), a = clickBoth(*slept, 3.0, 0.5f, -0.25f), b = clickBoth(*box, 3.0, 0.5f, -0.25f);
        float apart = 0.f;
        for (std::size_t i = 0; i < a.frames(); ++i) apart = std::fmax(apart, std::fmax(std::fabs(a.l[i] - b.l[i]), std::fabs(a.r[i] - b.r[i])));
        CHECK(first.l.back() == 0.f && a.l.back() == 0.f && apart < 1e-9f && rmsOf(a.l, 96, 4800) > 1e-3);
        clickBoth(*turned, 3.0, 0.f, 0.f);
        turned->setParam(0, 0.2f);
        turned->setParam(1, 0.5f);
        turned->setParam(2, 0.7f);
        const Stereo c = clickBoth(*turned, 3.0, 0.5f, -0.25f);
        CHECK(c.l == b.l && c.r == b.r);
        slept->setParam(2, 0.f);
        Stereo faint(256);
        faint.l.assign(256, 1e-20f);
        through(*slept, faint);
        CHECK(faint.l[0] == 1e-20f && faint.l[255] == 1e-20f);
    }
    // MEMORY, each line its own length: ROOM 142 KB, HALL 245 KB a copy at 48 kHz (the old ROOM 58 KB, HALL 284 KB).
    // (Counted from the lines' lengths in fdn.hpp's voices, not asked of the effect: an Effect does not say.)
}

// ---- THE DRIVE FAMILY AND THE OLD FILTER, DELAY, CRUSH (2026-12-01, docs/plans/drive-quality.md) ------------
//
// What the rebuild was for, as bounds: the fold-back (aliasing) under the target the plan set, no offset, a sine
// at half scale held level across DRIVE, no click on a jumped setting, and the house rules (no number too small to
// hold, the same however cut, asleep after the tail and woken as a fresh one). tools/reverb_study --drive prints
// the same measures for the effects as they are, and the plan has the table before and after.

// One frequency's size in `n` samples (a whole number of its cycles), by a turning pointer in double.
static double sizeAtHz(const float* v, std::size_t n, double hz) {
    const double w = 2.0 * kPi * hz / 48000.0, c = std::cos(w), s = std::sin(w);
    double re = 1.0, im = 0.0, sr = 0.0, si = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        sr += v[i] * re, si += v[i] * im;
        const double nr = re * c - im * s;
        im = re * s + im * c, re = nr;
        if ((i & 4095) == 4095) {
            const double m = 1.0 / std::sqrt(re * re + im * im);
            re *= m, im *= m;
        }
    }
    return 2.0 * std::sqrt(sr * sr + si * si) / static_cast<double>(n);
}
// WHAT IS NOT A HARMONIC, UNDER 18 kHz, against the harmonics, in dB: two seconds out, low-passed at 18 kHz (an
// eight-pole Butterworth run forward and back, in double: what folds back above that is not heard, and the half-band
// stage only part way shuts there), then one second from 0.75 s, the mean taken off, every harmonic read exactly
// (`hz` whole) and taken away.
static double inharmonicUnder18k(const std::vector<float>& out, int hz) {
    std::vector<double> y(out.begin(), out.end());
    const double q[4] = {0.50979558, 0.60134489, 0.89997622, 2.56291545};
    const double w = 2.0 * kPi * 18000.0 / 48000.0, cw = std::cos(w), sw = std::sin(w);
    for (int pass = 0; pass < 2; ++pass) {
        for (double qq : q) {
            const double alpha = sw / (2.0 * qq), a0 = 1.0 + alpha;
            const double b0 = (1.0 - cw) / 2.0 / a0, b1 = (1.0 - cw) / a0, b2 = b0, a1 = -2.0 * cw / a0, a2 = (1.0 - alpha) / a0;
            double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
            for (double& v : y) {
                const double o = b0 * v + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
                x2 = x1, x1 = v, y2 = y1, y1 = o, v = o;
            }
        }
        std::reverse(y.begin(), y.end());
    }
    const std::vector<float> f(y.begin() + 36000, y.begin() + 84000);
    double mean = 0.0, total = 0.0, harmonic = 0.0;
    for (float v : f) mean += v;
    mean /= static_cast<double>(f.size());
    for (float v : f) total += (v - mean) * (v - mean);
    total /= static_cast<double>(f.size());
    for (int k = 1; k * hz < 24000; ++k) {
        const double a = sizeAtHz(f.data(), f.size(), static_cast<double>(k) * hz);
        harmonic += 0.5 * a * a;
    }
    const double rest = total - harmonic;
    return rest > 0.0 && harmonic > 0.0 ? 10.0 * std::log10(rest / harmonic) : -600.0;
}
// A sine at `hz` and `amp` for two seconds through `e`, read as above.
static double aliasOf(Effect& e, int hz, float amp) {
    Stereo io(96000);
    io.l = io.r = sineOf(hz, amp, 96000);
    through(e, io);
    return inharmonicUnder18k(io.l, hz);
}

// A CLICK ON A JUMPED SETTING (as a MOD's step or a scene change makes it): one setting jumped from `from` to `to`
// at 1 s, a chunk's start, under a 220 Hz sine at 0.5 faded in over 100 ms (so a DELAY's echo of the start is not
// read as the jump). The loudest 5 ms above 5 kHz (an eight-pole Butterworth high-pass, in double) in the 50 ms
// after, in dB over the louder of the steady sound before and after (`overSteady`), and against the sine's own
// power (`ofSine`). As tools/reverb_study --drive reads it.
struct ZipGot {
    double overSteady, ofSine;
};
static ZipGot zipOf(EffectKind kind, int param, float from, float to) {
    std::unique_ptr<Effect> e = fresh(kind);
    e->setParam(param, from);
    Stereo io(96000);
    io.l = io.r = sineOf(220.0, 0.5, 96000);
    for (std::size_t i = 0; i < 4800; ++i) {
        const float w = static_cast<float>(i) / 4800.f, g = w * w * (3.f - 2.f * w);
        io.l[i] *= g, io.r[i] *= g;
    }
    through(*e, io, 0, 48000);
    e->setParam(param, to);
    through(*e, io, 48000, 96000);
    std::vector<double> h(io.l.begin(), io.l.end());
    const double q[4] = {0.50979558, 0.60134489, 0.89997622, 2.56291545};
    const double w = 2.0 * kPi * 5000.0 / 48000.0, cw = std::cos(w), sw = std::sin(w);
    for (double qq : q) {
        const double alpha = sw / (2.0 * qq), a0 = 1.0 + alpha;
        const double b0 = (1.0 + cw) / 2.0 / a0, b1 = -(1.0 + cw) / a0, b2 = b0, a1 = -2.0 * cw / a0, a2 = (1.0 - alpha) / a0;
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        for (double& v : h) {
            const double o = b0 * v + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1, x1 = v, y2 = y1, y1 = o, v = o;
        }
    }
    const auto loudest = [&](double a, double b) {
        double most = 0.0;
        for (std::size_t at = static_cast<std::size_t>(a * 48000.0); at + 240 <= static_cast<std::size_t>(b * 48000.0); at += 240) {
            double sum = 0.0;
            for (std::size_t i = at; i < at + 240; ++i) sum += h[i] * h[i];
            most = std::fmax(most, sum / 240.0);
        }
        return most;
    };
    const double burst = loudest(1.0, 1.05), steady = std::fmax(loudest(0.4, 0.95), loudest(1.3, 1.9));
    return {10.0 * std::log10((burst + 1e-30) / std::fmax(steady, 1e-14)), 10.0 * std::log10((burst + 1e-30) / 0.125)};
}

static void testDriveQuality() {
    using K = EffectKind;
    // 1. THE FOLD-BACK, against the plan's target (drive-quality.md): with TONE fully up (FUZZ: GATE off), at DRIVE
    // (FUZZ) 0, 35, 70 and 100%,
    //   a 1009 Hz sine at 0.8 (a loud high lead):   55 dB under the harmonics or more, under 18 kHz;
    //   a 3011 Hz sine at 0.25 (a high note):        50 dB;
    // and at the usual settings (TONE as it comes) a 4987 Hz sine at 0.8 (the reverb study's test): 45 dB.
    // Today's worst of each (and the old one's, as it was until 2026-12-01):
    //                  1009 @ 0.8     3011 @ 0.25    4987 @ 0.8 usual
    //   DRIVE          -65 (-27)      -62 (-23)      -94 (-34)
    //   SATURATE TAPE  -91 (-92)      -94 (-90)     -103 (-97)
    //   SATURATE TUBE  -91 (-92)      -94 (-91)     -104 (-98)
    //   SATURATE FOLD -119 (-118)    -122 (-121)     -98 (-91)
    //   SATURATE HARD  -78 (-55)      -70 (-50)      -76 (-56)    (HARD's usual: DRIVE 40%)
    //   FOLD           -70 (-70)      -80 (-71)      -59 (-56)
    //   FOLD +50%      -71 (-70)      -74 (-69)      -60 (-57)
    //   FUZZ           -57 (-44)      -55 (-41)      -53 (-42)
    struct Type { const char* name; K kind; int other; float otherTo; int tone; };
    const Type types[] = {{"DRIVE", K::Drive, -1, 0.f, 1},          {"TAPE", K::Saturate, 1, 0.1f, 2}, {"TUBE", K::Saturate, 1, 0.35f, 2},
                          {"SAT FOLD", K::Saturate, 1, 0.6f, 2},    {"HARD", K::Saturate, 1, 0.9f, 2}, {"FOLD", K::Fold, -1, 0.f, 2},
                          {"FOLD +50%", K::Fold, 1, 0.75f, 2},      {"FUZZ", K::Fuzz, 2, 0.f, -1}};
    const auto make = [](const Type& t, float amount, bool open) {
        std::unique_ptr<Effect> e = fresh(t.kind);
        if (t.other >= 0) e->setParam(t.other, t.otherTo);
        if (t.kind == K::Fuzz && !open) e->setParam(2, effectInfo(K::Fuzz).defaults[2]);
        if (open && t.tone >= 0) e->setParam(t.tone, 1.f);
        if (amount >= 0.f) e->setParam(0, amount);
        return e;
    };
    for (const Type& t : types) {
        double low = -600.0, high = -600.0;
        for (float a : {0.f, 0.35f, 0.7f, 1.f}) {
            low = std::fmax(low, aliasOf(*make(t, a, true), 1009, 0.8f));
            high = std::fmax(high, aliasOf(*make(t, a, true), 3011, 0.25f));
        }
        const double usual = aliasOf(*make(t, -1.f, false), 4987, 0.8f);
        SAY("drivefam %-9s the worst fold-back under 18 kHz: 1009 Hz at 0.8 %.1f dB, 3011 Hz at 0.25 %.1f dB; 4987 Hz at 0.8, usual %.1f dB\n", t.name, low, high, usual);
        CHECK(low < -55.0 && high < -50.0 && usual < -45.0);
    }
    // 2. NO OFFSET: a 220 Hz sine at half scale, every type at 0, 50 and 100% (TUBE, FUZZ and FOLD off centre are
    // lopsided: their centring takes it off; the rest make none). The mean of the second second, under 1e-5.
    for (const Type& t : types)
        for (float a : {0.f, 0.5f, 1.f}) {
            Stereo io(96000);
            io.l = io.r = sineOf(220.0, 0.5, 96000);
            through(*make(t, a, false), io);
            double mean = 0.0;
            for (std::size_t i = 48000; i < 96000; ++i) mean += io.l[i];
            mean /= 48000.0;
            CHECK(std::fabs(mean) < 1e-5);
        }
    // 3. THE LEVEL RULE (bend.hpp's bendLevel): a sine at half scale comes out as loud as it went in, at every DRIVE,
    // to 0.3 dB (DRIVE until 2026-12-01: +1.4 dB down to -7.1). FUZZ matches a sine at 0.18 instead (testFuzz).
    for (const Type& t : types) {
        if (t.kind == K::Fuzz) continue;
        double low = 1e9, high = -1e9;
        for (int step = 0; step <= 10; ++step) {
            const double l = harmonicsOf(*make(t, 0.1f * static_cast<float>(step), true), 220, 0.5).level;
            low = std::fmin(low, l), high = std::fmax(high, l);
        }
        SAY("drivefam %-9s a sine at half scale comes out %+.2f to %+.2f dB over the whole of DRIVE\n", t.name, low, high);
        CHECK(low > -0.3 && high < 0.3);
    }
    // 4. NO CLICK ON A JUMPED SETTING: every setting of the family and of FILTER, DELAY and CRUSH jumped 10% <-> 90%
    // in one chunk (zipOf). What the jump adds above 5 kHz is within 3 dB of the steady sound there, or 90 dB under
    // the sine. Before 2026-12-01 (over the steady sound / against the sine): FILTER CUTOFF +93 / -39, TYPE +92 / -40,
    // MIX +88 / -43; DRIVE TONE +82 / -34, OUTPUT +70 / -42; DELAY TIME +63 / -68, MIX +74 / -57.
    for (K k : {K::Drive, K::Saturate, K::Fold, K::Fuzz, K::Filter, K::Delay, K::Crush}) {
        const EffectInfo& info = effectInfo(k);
        for (int p = 0; p < info.params; ++p) {
            const ZipGot up = zipOf(k, p, 0.1f, 0.9f), down = zipOf(k, p, 0.9f, 0.1f);
            const ZipGot& w = up.overSteady > down.overSteady ? up : down;
            SAY("drivefam %-8s %-9s jumped: %+.1f dB over the steady sound above 5 kHz, %.1f against the sine\n", info.name, info.paramNames[p], w.overSteady, w.ofSine);
            CHECK(w.overSteady < 3.0 || w.ofSine < -90.0);
        }
    }
    // 5. THE HOUSE RULES (holdsTheRules: the same however cut, asleep and woken as a fresh one, nothing too small
    // to hold, the same flushed or not, MIX 0 the sound untouched, every setting turned at once glides), for the
    // two rebuilt on the tick that had none (FOLD and FUZZ have theirs in their own tests), and FILTER.
    {
        const float set[4] = {0.8f, 0.6f, 0.7f, 0.5f}, other[4] = {0.2f, 1.f, 1.f, 0.4f};
        const RulesSeen seen = holdsTheRules(K::Drive, set, other, 2.0);
        SAY("drivefam DRIVE    the last sample that is not zero %.2f s after a click\n", seen.lastAfterClick);
        CHECK(seen.lastAfterClick < 0.5);
        for (int p = 0; p < 4; ++p) CHECK(seen.stepDown[p] < 1.5 && seen.stepUp[p] < 1.5 && seen.cornerDown[p] < 2.0 && seen.cornerUp[p] < 2.0);
        tickCountsAsleep(K::Drive, 0, 0.9f);
        turnedLands(K::Drive);
    }
    {
        const float set[4] = {0.8f, 0.35f, 0.6f, 0.7f}, other[4] = {0.2f, 0.9f, 1.f, 1.f};
        const RulesSeen seen = holdsTheRules(K::Saturate, set, other, 3.0);
        SAY("drivefam SATURATE the last sample that is not zero %.2f s after a click\n", seen.lastAfterClick);
        CHECK(seen.lastAfterClick > 0.3 && seen.lastAfterClick < 2.5);
        for (int p = 0; p < 4; ++p)
            if (p != 1) CHECK(seen.stepDown[p] < 1.5 && seen.stepUp[p] < 1.5 && seen.cornerDown[p] < 2.0 && seen.cornerUp[p] < 2.0);
        tickCountsAsleep(K::Saturate, 0, 0.9f);
        turnedLands(K::Saturate, 1); // (TYPE is a fade, not a slide)
    }
    {
        const float set[4] = {0.4f, 0.7f, 0.1f, 0.8f}, other[4] = {0.9f, 0.1f, 0.9f, 1.f};
        const RulesSeen seen = holdsTheRules(K::Filter, set, other, 2.0);
        SAY("drivefam FILTER   the last sample that is not zero %.2f s after a click\n", seen.lastAfterClick);
        CHECK(seen.lastAfterClick < 1.0);
        // (CUTOFF turned up at once sweeps the corner, with RESONANCE 70% a peak of Q 6, over the 100 Hz sine: it
        // rings louder as it passes, 3.0 times the steady step. A sweep, not a click: section 4 above reads none.)
        for (int p = 1; p < 4; ++p)
            if (p != 2) CHECK(seen.stepDown[p] < 1.5 && seen.stepUp[p] < 1.5 && seen.cornerDown[p] < 2.0 && seen.cornerUp[p] < 2.0);
        CHECK(seen.stepDown[0] < 1.5 && seen.stepUp[0] < 3.5);
        tickCountsAsleep(K::Filter, 0, 0.9f);
        // The DJ filter turned from one side to the other at once: it fades to nothing, turns, and comes in again, so
        // the largest step is about the steady sound's (and it does get there).
        std::unique_ptr<Effect> e = fresh(K::Filter, 0.2f, 0.f, 0.7f, 1.f); // (RESONANCE 0: no peak to ring as the HIGH side's corner passes the sine)
        Stereo io(96000);
        io.l = io.r = sineOf(100.0, 0.5, 96000);
        for (std::size_t i = 0; i < 4800; ++i) io.l[i] = io.r[i] = io.l[i] * static_cast<float>(i) / 4800.f;
        through(*e, io, 0, 48000);
        e->setParam(0, 0.8f);
        through(*e, io, 48000, 96000);
        const double steady = largestJump(io.l, 24000, 48000);
        SAY("drivefam FILTER   DJ turned from LOW to HIGH at once: the largest step %.2f of the steady one\n", largestJump(io.l, 48000, 96000) / steady);
        CHECK(largestJump(io.l, 48000, 96000) < 1.1 * steady); // (1.06: the high side comes in over 6 ms with its corner low, a little out of step with the sine)
        CHECK(rmsOf(io.l, 72000, 96000) < 0.1 * rmsOf(io.l, 24000, 48000)); // HIGH at 2.1 kHz: the 100 Hz sine is gone
    }
}

// FILTER, DELAY AND CRUSH: the old ones' rules (DELAY has a bus, and CRUSH's count is a clock that runs on, so
// holdsTheRules is not theirs).
static void testOldOnesGlide() {
    using K = EffectKind;
    // THE SAME HOWEVER IT IS CUT, settings turned while it sounds and the tempo changed (DELAY): 12 s four ways.
    for (K k : {K::Delay, K::Crush}) {
        std::vector<float> ways[4];
        const std::size_t sizes[4] = {64, 48, 0, 256}, turn = 3 * 48000 + 17;
        for (int way = 0; way < 4; ++way) {
            std::unique_ptr<Effect> e = fresh(k, 0.3f, 0.8f, 0.7f, 0.6f);
            Stereo io(12 * 48000);
            Noise noise(41u);
            for (std::size_t i = 0; i < 4 * 48000; ++i) io.l[i] = 0.3f * noise.next(), io.r[i] = -0.5f * io.l[i];
            bool turned = false;
            for (std::size_t at = 0, n = sizes[way] ? sizes[way] : 1; at < io.frames(); at += n, n = sizes[way] ? sizes[way] : n % 61 + 1) {
                if (at + n > io.frames()) n = io.frames() - at;
                if (!turned && at + n > turn) n = turn - at;
                e->process(io.l.data() + at, io.r.data() + at, static_cast<int>(n));
                if (!turned && at + n == turn) {
                    for (int p = 0; p < effectInfo(k).params; ++p) e->setParam(p, 0.9f - 0.2f * static_cast<float>(p));
                    e->setTempo(97.f);
                    turned = true;
                }
            }
            ways[way] = io.l;
            ways[way].insert(ways[way].end(), io.r.begin(), io.r.end());
        }
        CHECK(ways[1] == ways[0] && ways[2] == ways[0] && ways[3] == ways[0]);
    }
    // DELAY: AT REST AN ECHO IS THE SOUND ITSELF; A NEW TIME IS A 30 ms CROSSFADE. A click at 0 and another at
    // 0.75 s, TIME turned from 1/8 to 1/8 DOT at 0.5 s (120 BPM, FEEDBACK 0, MIX full): the first click's echo at
    // 12000 exactly; the second's at 18000 after it exactly (the fade is over by then), and nothing between.
    {
        std::unique_ptr<Effect> e = fresh(K::Delay, 0.2f, 0.f, 1.f, 1.f);
        Stereo io(96000);
        io.l[0] = io.r[0] = 1.f, io.l[36000] = io.r[36000] = 1.f;
        through(*e, io, 0, 24000);
        e->setParam(0, 0.4f); // 1/8 DOT
        through(*e, io, 24000, 96000);
        CHECK(io.l[12000] == 1.f && io.l[36000 + 18000] == 1.f);
        CHECK(echoAt(io.l, 0) == 12000 && echoAt(io.l, 12000) == 36000 && echoAt(io.l, 36000) == 54000);
    }
    // DELAY ASLEEP: after its tail (FEEDBACK 45%, every echo under 240 dB down by about 18 s, then a line's length of
    // zeros), exact zeros and no work; nothing too small to hold on the way (flush-to-zero off); woken, it plays as a
    // fresh one, to the bit, and a TIME turned while it slept is simply there. The same flushed or not.
    {
        std::unique_ptr<Effect> slept = fresh(K::Delay), box = fresh(K::Delay), turned = fresh(K::Delay, 0.9f);
        const TooSmall marks;
        const Stereo tail = clickBoth(*slept, 30.0);
        CHECK(!marks.seen());
        std::size_t last = 0;
        for (std::size_t i = 0; i < tail.frames(); ++i) last = tail.l[i] != 0.f || tail.r[i] != 0.f ? i : last;
        SAY("drivefam DELAY    a click's tail ends (exact zeros) at %.2f s\n", static_cast<double>(last) / 48000.0);
        CHECK(last > 10 * 48000 && last < 25 * 48000);
        const Stereo a = clickBoth(*slept, 2.0, 0.5f, -0.25f), b = clickBoth(*box, 2.0, 0.5f, -0.25f);
        CHECK(a.l == b.l && a.r == b.r && rmsOf(b.l) > 1e-3);
        clickBoth(*turned, 30.0);
        turned->setParam(0, effectInfo(K::Delay).defaults[0]);
        const Stereo c = clickBoth(*turned, 2.0, 0.5f, -0.25f);
        CHECK(c.l == b.l && c.r == b.r);
        CHECK(sameFlushed(K::Delay, 0.3f, 0.9f, 0.1f, 1.f, 30.0));
        // On a bus it puts out only its echoes, asleep too.
        std::unique_ptr<Effect> bus = fresh(K::Delay);
        bus->setOnBus(true);
        Stereo io(48000);
        io.l[0] = io.r[0] = 1.f;
        through(*bus, io);
        CHECK(io.l[0] == 0.f && io.l[24000] != 0.f);
    }
    // DELAY ASLEEP IS NEXT TO NOTHING, by the clock (flush-to-zero off): a block late in a tail, once the line is
    // zeros, costs far less than one early.
    {
        std::unique_ptr<Effect> e = fresh(K::Delay);
        const TailTimes took = tailTimes(*e, 25);
        SAY("drivefam DELAY    a block takes %.2f us early, %.2f us at the end (asleep)\n", took.early, took.late);
        CHECK(took.late < 0.5 * took.early + 0.05);
    }
    // FILTER NOT HEARD FORGETS: a sine at MIX 100%, then MIX 0 for a second (the sine going on), then MIX 100% again
    // comes out as one that was at MIX 0 all along, to the bit (it held nothing over from the first sound).
    {
        const auto run = [](bool heardFirst) {
            std::unique_ptr<Effect> e = fresh(K::Filter, 0.4f, 0.8f, 0.1f, heardFirst ? 1.f : 0.f);
            Stereo io(3 * 48000);
            io.l = io.r = sineOf(220.0, 0.5, io.frames());
            through(*e, io, 0, 24000);
            e->setParam(3, 0.f);
            through(*e, io, 24000, 96000);
            e->setParam(3, 1.f);
            through(*e, io, 96000, io.frames());
            return std::vector<float>(io.l.begin() + 96000, io.l.end());
        };
        CHECK(run(true) == run(false));
    }
    // CRUSH SLEEPS BY THE REST RULE (its count is a clock): 4 s after the last sound and not before; woken, a fresh one.
    {
        const auto burst = [](Effect& e, double silence) { // a tenth of a second of noise, then `silence` seconds of nothing
            Stereo io(static_cast<std::size_t>((0.1 + silence) * 48000.0));
            Noise noise(9u);
            for (std::size_t i = 0; i < 4800; ++i) io.l[i] = 0.4f * noise.next(), io.r[i] = -0.5f * io.l[i];
            through(e, io);
            return io;
        };
        std::unique_ptr<Effect> slept = fresh(K::Crush, 0.6f, 0.5f, 1.f), box = fresh(K::Crush, 0.6f, 0.5f, 1.f), soon = fresh(K::Crush, 0.6f, 0.5f, 1.f);
        burst(*slept, 4.5);
        burst(*soon, 3.0);
        const Stereo a = burst(*slept, 0.1), b = burst(*box, 0.1), c = burst(*soon, 0.1);
        CHECK(a.l == b.l && a.r == b.r && rmsOf(b.l) > 1e-2);
        // (Three seconds after, not asleep: its count ran on, so the same sound is held at other places.)
        CHECK(c.l != b.l);
        CHECK(sameFlushed(K::Crush, 0.6f, 0.5f, 1.f, 0.f, 6.0));
    }
}

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--print") {
        printPins();
        const std::vector<float> song = effectsSong(0);
        Sum sum;
        sum.add(song);
        std::printf("song: 0x%016llxull, rms %.9g\n", static_cast<unsigned long long>(sum.h), rmsOf(song, 0, song.size() - 1));
        return 0;
    }
    gMeasure = argc > 1 && std::string(argv[1]) == "--measure";
    // `effects_test --only testDuck testTape`: just those (for trying a change quickly; ctest runs them all).
    // `effects_test --measure --only testTape`: their numbers.
    struct Named {
        const char* name;
        void (*run)();
    };
    static const Named tests[] = {
        {"testPinnedSound", testPinnedSound},
        {"testWholeSong", testWholeSong},
        {"testTheTable", testTheTable},
        {"testEveryEffect", testEveryEffect},
        {"testFilterLevels", testFilterLevels},
        {"testDriveHarmonics", testDriveHarmonics},
        {"testChorus", testChorus},
        {"testDelayEchoes", testDelayEchoes},
        {"testReverbTail", testReverbTail},
        {"testTape", testTape},
        {"testHall", testHall},
        {"testFlushToZero", testFlushToZero},
        {"testReverbDoesNotSlowDown", testReverbDoesNotSlowDown},
        {"testSwapFade", testSwapFade},
        {"testComp", testComp},
        {"testHalfband", testHalfband},
        {"testSaturate", testSaturate},
        {"testSwapsOnAnyHelperCount", testSwapsOnAnyHelperCount},
        {"testEffectsOnABus", testEffectsOnABus},
        {"testSends", testSends},
        {"testSendLanes", testSendLanes},
        {"testBusRests", testBusRests},
        {"testBusEffectsInTheEngine", testBusEffectsInTheEngine},
        {"testThirdSlot", testThirdSlot},
        {"testHeldAutomation", testHeldAutomation},
        {"testSendsOnAnyHelperCount", testSendsOnAnyHelperCount},
        {"testFamiliesAndTypes", testFamiliesAndTypes},
        {"testTypeChangeCarriesSettings", testTypeChangeCarriesSettings},
        {"testGlideLands", testGlideLands},
        {"testNotSound", testNotSound},
        {"testABusTakesItsOwnKind", testABusTakesItsOwnKind},
        {"testBusLevel", testBusLevel},
        {"testBusRestNumbers", testBusRestNumbers},
        {"testDuck", testDuck},
        {"testATailAlwaysEnds", testATailAlwaysEnds},
        {"testTapeAlwaysEnds", testTapeAlwaysEnds},
        {"testPing", testPing},
        {"testSpring", testSpring},
        {"testPlate", testPlate},
        {"testComb", testComb},
        {"testResonator", testResonator},
        {"testVowel", testVowel},
        {"testEq", testEq},
        {"testFold", testFold},
        {"testFuzz", testFuzz},
        {"testRing", testRing},
        {"testCross", testCross},
        {"testWear", testWear},
        {"testLimiter", testLimiter},
        {"testSlidingMost", testSlidingMost},
        {"testSnap", testSnap},
        {"testFlanger", testFlanger},
        {"testEnsemble", testEnsemble},
        {"testPhaser", testPhaser},
        {"testTremolo", testTremolo},
        {"testDub", testDub},
        {"testReverse", testReverse},
        {"testStutter", testStutter},
        {"testBloom", testBloom},
        {"testShimmer", testShimmer},
        {"testWah", testWah},
        {"testBand", testBand},
        {"testBandMatched", testBandMatched},
        {"testPitch", testPitch},
        {"testPitchMatched", testPitchMatched},
        {"testPitchStaleSearch", testPitchStaleSearch},
        {"testRoom", testRoom},
        {"testReverbQuality", testReverbQuality},
        {"testDriveQuality", testDriveQuality},
        {"testOldOnesGlide", testOldOnesGlide},
        {"testBloomShimmerQuality", testBloomShimmerQuality},
        {"testMaster", testMaster},
    };
    // `effects_test --part 1` to `--part 3`: ctest runs it as three tests (effects1 to effects3), every third test
    // in each, so none comes near its two minutes on a busy machine (two halves came to 110 to 116 s, 2026-12-02).
    // A test added anywhere lands in one of them by its place.
    constexpr int kParts = 3;
    int part = 0;
    if (argc > 2 && std::string(argv[1]) == "--part") {
        part = std::atoi(argv[2]);
        if (part < 1 || part > kParts) {
            std::printf("effects_test: --part 1 to --part %d\n", kParts);
            return 1;
        }
    }
    const int first = gMeasure ? 2 : 1; // where "--only" would be
    const bool only = part == 0 && argc > first + 1 && std::string(argv[first]) == "--only";
    int ran = 0, index = 0;
    for (const Named& test : tests) {
        bool wanted = !only && (part == 0 || index % kParts == part - 1);
        ++index;
        for (int a = first + 1; a < argc && !wanted && only; ++a) wanted = std::string(argv[a]) == test.name;
        if (wanted) test.run(), ++ran;
    }
    if (ran == 0) {
        std::printf("effects_test: no such test\n");
        return 1;
    }
    if (failures == 0) std::printf("effects_test: all passed\n");
    return failures == 0 ? 0 : 1;
}
