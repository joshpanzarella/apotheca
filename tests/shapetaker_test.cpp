// THE SHAPETAKER PORTS (docs/plans/shapetaker-ports-plan.md): CLAIRAUDIENT, LEGION and TORSION (instruments) and
// INVOLUTION (a FILTER type), all PHONE ONLY (phone_only.hpp).
//
// How faithful they are to the owner's modules is measured by tools/shapetaker_compare/ (the modules' own
// code run beside the ports: it needs the Shapetaker checkout, so it is not a ctest). What it found is
// pinned here as checksums of the ports (--print makes them again), so a change to a port's sound shows.
// Then the house rules: the same however cut into blocks, silence costs nothing and sleeps, NaN in is
// silence, nothing allocates on the audio thread, the list offers them only where it should.
//
// NOBODY HAS HEARD THE PORTS IN APOTHECA. Since 2026-12-03 they run on the house's resamplers and 2^x
// (house.hpp, for the licence), not Rack's: the comparison says how far that moved them (the plan, "How
// faithful": every third-octave band below 16 kHz within 0.5 dB of the module's, MUTUAL sync aside).
//
//   shapetaker_test                 all of them
//   shapetaker_test testBlocks ...  just those
//   shapetaker_test --print         the checksums, to paste in (only from code known to be right)
//   shapetaker_test --measure       the costs

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "apotheca/clairaudient.hpp"
#include "apotheca/clairaudient_rule.hpp"
#include "apotheca/effects.hpp"
#include "apotheca/engine.hpp"
#include "apotheca/legion.hpp"
#include "apotheca/legion_rule.hpp"
#include "apotheca/morph.hpp"
#include "apotheca/phone_only.hpp"
#include "apotheca/torsion.hpp"
#include "apotheca/torsion_rule.hpp"
#include "measure.hpp"
#include "shapetaker/clairaudient_core.hpp"
#include "shapetaker/involution_core.hpp"
#include "shapetaker/legion_core.hpp"
#include "shapetaker/house.hpp"
#include "shapetaker/torsion_core.hpp"

using namespace apotheca;

// ---- counted new: nothing on the audio thread allocates --------------------------------------------------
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

static bool gPrint = false, gMeasure = false;

// The maths library's own last bits (tanh, exp, sin, cos, pow): the checksums hold only where these do.
static std::uint64_t mathsPrint() {
    Sum sum;
    std::vector<float> got;
    for (int i = 0; i < 300; ++i) {
        const float x = 0.0173f * static_cast<float>(i) - 2.6f;
        got.push_back(std::tanh(x));
        got.push_back(std::exp(-0.004f * static_cast<float>(i)));
        got.push_back(std::sin(x * 3.f));
        got.push_back(std::cos(x * 2.f));
        got.push_back(std::pow(0.3f + 0.002f * static_cast<float>(i), 0.65f));
        got.push_back(std::sqrt(0.01f * static_cast<float>(i)));
    }
    sum.add(got);
    return sum.h;
}
static const std::uint64_t kMathsPrint = 0x91da20c32303196cull; // --print (this desk, 2026-12-02)
static bool sameMaths() { return mathsPrint() == kMathsPrint; }

// ---- a sound to filter ----------------------------------------------------------------------------------
static void testSound(std::vector<float>& l, std::vector<float>& r, std::size_t frames, std::uint32_t seed = 7) {
    Noise n(seed);
    l.assign(frames, 0.f), r.assign(frames, 0.f);
    double p = 0.0;
    for (std::size_t i = 0; i < frames; ++i) {
        p += 110.0 / 48000.0;
        if (p >= 1.0) p -= 1.0;
        l[i] = static_cast<float>(0.6 * (2.0 * p - 1.0) + 0.1 * n.next());
        r[i] = static_cast<float>(0.5 * std::sin(2.0 * kPi * 3.0 * p) + 0.2 * n.next());
    }
}

static std::unique_ptr<Effect> involution(float cutoff = 0.7f, float res = 0.5f, float form = 0.f, float chaos = 0.25f) {
    std::unique_ptr<Effect> fx = makeEffect(EffectKind::Involution, 48000.f, 120.f);
    fx->setParam(0, cutoff), fx->setParam(1, res), fx->setParam(2, form), fx->setParam(3, chaos);
    fx->reset();
    return fx;
}
// Runs `fx` over the sound in blocks: `cut` 0 a fixed 64, else a roll of 1..97 from it.
static void runBlocks(Effect& fx, std::vector<float>& l, std::vector<float>& r, std::uint32_t cut) {
    std::size_t at = 0;
    while (at < l.size()) {
        int frames = 64;
        if (cut) {
            cut = cut * 1103515245u + 12345u;
            frames = 1 + static_cast<int>((cut >> 16) % 97);
        }
        if (at + static_cast<std::size_t>(frames) > l.size()) frames = static_cast<int>(l.size() - at);
        fx.process(&l[at], &r[at], frames);
        at += static_cast<std::size_t>(frames);
    }
}

// ---- the house's helpers (house.hpp: in place of Rack's, for the licence) --------------------------------
// A tone of `hz` at `rate`, 2^octaves times the plain rate, brought down: its level at the plain rate, in dB
// (the last 4800 samples, after the filters settle).
template <int OCTAVES>
static double downLevelDb(double hz) {
    using namespace apotheca::shapetaker;
    Downsampler<OCTAVES> d;
    const int f = 1 << OCTAVES;
    const double rate = 48000.0 * f;
    double sum = 0.0;
    float buf[8];
    long n = 0;
    for (long i = 0; i < 9600; ++i) {
        for (int j = 0; j < f; ++j, ++n) buf[j] = static_cast<float>(std::sin(6.283185307179586 * hz * static_cast<double>(n) / rate));
        const float y = d.process(buf);
        if (i >= 4800) sum += static_cast<double>(y) * y;
    }
    return 10.0 * std::log10(sum / 4800.0 / 0.5 + 1e-30);
}
// A tone of `hz` at the plain rate taken up: the level of what it puts out at `image` (2^octaves times the
// rate, a Goertzel), in dB against the tone.
template <int OCTAVES>
static double upLevelDb(double hz, double image) {
    using namespace apotheca::shapetaker;
    Upsampler<OCTAVES> u;
    const int f = 1 << OCTAVES;
    const double rate = 48000.0 * f, w = 6.283185307179586 * image / rate;
    double s1 = 0.0, s2 = 0.0;
    float out[8];
    long n = 0;
    for (long i = 0; i < 9600; ++i) {
        u.process(static_cast<float>(std::sin(6.283185307179586 * hz * static_cast<double>(i) / 48000.0)), out);
        for (int j = 0; j < f; ++j)
            if (i >= 4800) {
                const double s0 = out[j] + 2.0 * std::cos(w) * s1 - s2;
                s2 = s1, s1 = s0, ++n;
            }
    }
    const double power = s1 * s1 + s2 * s2 - 2.0 * std::cos(w) * s1 * s2;
    return 10.0 * std::log10(power / (0.25 * static_cast<double>(n) * static_cast<double>(n)) + 1e-30);
}
static void testHouseHelpers() {
    using namespace apotheca::shapetaker;
    float worst = 0.f;
    for (int i = 0; i <= 1000; ++i) {
        const float x = -5.f + 0.01f * static_cast<float>(i);
        worst = std::fmax(worst, std::fabs(exp2Octaves(x) / std::exp2(x) - 1.f));
    }
    CHECK(worst < 1e-6f);
    for (int k = -8; k <= 8; ++k) CHECK(exp2Octaves(static_cast<float>(k)) == std::ldexp(1.f, k));
    CHECK(clamp(std::nanf(""), 0.f, 1.f) == 1.f && clamp(std::nanf(""), -1.f, 0.5f) == 0.5f); // a NaN to the top
    CHECK(clamp(-3.f, 0.f, 1.f) == 0.f && clamp(0.25f, 0.f, 1.f) == 0.25f && clamp(3.f, 0.f, 1.f) == 1.f);
    CHECK(clamp(0.f, 0.f, 1.f) == 0.f && clamp(1.f, 0.f, 1.f) == 1.f);
    CHECK(clamp(-3, 0, 7) == 0 && clamp(9, 0, 7) == 7 && clamp(4, 0, 7) == 4);
    CHECK(crossfade(2.f, 4.f, 0.25f) == 2.5f);
    // ModuleTop: unity at DC; the modules' measured fall (-0.36 dB at 10 kHz, -2.0 at 16k, -4.6 at 20k) within
    // a tenth of a dB.
    {
        ModuleTop top;
        float y = 0.f;
        for (int i = 0; i < 16; ++i) y = top.process(1.f);
        CHECK(std::fabs(y - 1.f) < 1e-5f);
        const double want[4][2] = {{1000.0, -0.0}, {10000.0, -0.36}, {16000.0, -2.01}, {20000.0, -4.56}};
        for (const auto& w : want) {
            ModuleTop t;
            double sum = 0.0;
            for (int i = 0; i < 4800; ++i) {
                const float v = t.process(static_cast<float>(std::sin(6.283185307179586 * w[0] * i / 48000.0)));
                if (i >= 2400) sum += static_cast<double>(v) * v;
            }
            CHECK(std::fabs(10.0 * std::log10(sum / 2400.0 / 0.5) - w[1]) < 0.1);
        }
    }
    // Down: DC at unity; the modules' top (above); what would fold back into the plain band (above 28.8 kHz)
    // 70 dB down.
    {
        Downsampler<2> d;
        float ones[4] = {1.f, 1.f, 1.f, 1.f}, y = 0.f;
        for (int i = 0; i < 64; ++i) y = d.process(ones);
        CHECK(std::fabs(y - 1.f) < 1e-4f);
    }
    for (double hz : {100.0, 1000.0}) {
        CHECK(std::fabs(downLevelDb<1>(hz)) < 0.02);
        CHECK(std::fabs(downLevelDb<2>(hz)) < 0.02);
        CHECK(std::fabs(downLevelDb<3>(hz)) < 0.02);
    }
    for (int o = 1; o <= 3; ++o) {
        const double at16 = o == 1 ? downLevelDb<1>(16000.0) : (o == 2 ? downLevelDb<2>(16000.0) : downLevelDb<3>(16000.0));
        CHECK(std::fabs(at16 + 2.01) < 0.1); // the half-bands flat, the top's fall alone
    }
    for (double hz : {28900.0, 33000.0, 40000.0, 47000.0}) {
        CHECK(downLevelDb<1>(hz) < -68.0);
        CHECK(downLevelDb<2>(hz) < -68.0);
        CHECK(downLevelDb<3>(hz) < -68.0);
    }
    CHECK(downLevelDb<2>(60000.0) < -68.0 && downLevelDb<2>(90000.0) < -68.0); // the higher octave's own band
    CHECK(downLevelDb<3>(100000.0) < -68.0 && downLevelDb<3>(180000.0) < -68.0);
    // Up: DC at unity on every output; a 10 kHz tone's images (38 kHz, 58 kHz, 86 kHz) 68 dB down.
    {
        Upsampler<2> u;
        float out[4] = {};
        for (int i = 0; i < 64; ++i) u.process(1.f, out);
        for (float v : out) CHECK(std::fabs(v - 1.f) < 1e-4f);
    }
    CHECK(std::fabs(upLevelDb<2>(10000.0, 10000.0) + 0.36) < 0.1); // the top's fall, as down
    CHECK(std::fabs(upLevelDb<2>(1000.0, 1000.0)) < 0.02);
    CHECK(upLevelDb<2>(10000.0, 38000.0) < -68.0);
    CHECK(upLevelDb<2>(10000.0, 58000.0) < -68.0);
    CHECK(upLevelDb<2>(10000.0, 86000.0) < -68.0);
    // settle(): a stage rung down to the smallest numbers is let go to zero.
    {
        Downsampler<2> d;
        float tiny[4] = {1e-25f, -1e-25f, 1e-25f, 1e-25f};
        d.process(tiny);
        d.settle();
        for (const auto& st : d.stage) CHECK(st.loudest() == 0.f);
        Upsampler<2> u;
        float out[4];
        u.process(1e-25f, out);
        u.settle();
        for (const auto& st : u.stage) CHECK(st.loudest() == 0.f);
        u.process(0.5f, out);
        u.settle();
        CHECK(u.stage[0].loudest() > 0.f); // (and a real number kept)
    }
}

// ---- INVOLUTION -----------------------------------------------------------------------------------------
static void testInvolutionRow() {
    const EffectInfo& info = effectInfo(EffectKind::Involution);
    CHECK(static_cast<int>(EffectKind::Involution) == 37); // appended: never moves
    CHECK(std::strcmp(info.word, "involution") == 0 && effectFromWord("involution") == EffectKind::Involution);
    CHECK(info.family == EffectFamily::Filter && info.params == 4 && info.phoneOnly);
    CHECK(std::strcmp(info.paramNames[0], "CUTOFF") == 0 && std::strcmp(info.paramNames[1], "RESONANCE") == 0);
    char text[32];
    effectParamText(EffectKind::Involution, 0, 0.f, text, sizeof text);
    CHECK(std::strcmp(text, "20 HZ") == 0);
    effectParamText(EffectKind::Involution, 0, 1.f, text, sizeof text);
    CHECK(std::strcmp(text, "20.5 KHZ") == 0); // 20 Hz x 2^10
    effectParamText(EffectKind::Involution, 2, 0.5f, text, sizeof text);
    CHECK(std::strcmp(text, "BAND") == 0);
    effectParamText(EffectKind::Involution, 2, 1.f, text, sizeof text);
    CHECK(std::strcmp(text, "HIGH") == 0);
    effectParamText(EffectKind::Involution, 2, 0.f, text, sizeof text);
    CHECK(std::strcmp(text, "LOW") == 0);
    effectParamText(EffectKind::Involution, 3, 0.25f, text, sizeof text);
    CHECK(std::strcmp(text, "25%") == 0);
    // FILTER's CUTOFF carries over by its reading.
    CHECK(effectCarryFrom(EffectKind::Filter, EffectKind::Involution, 0) == 0);
}

// The list offers it only where offerPhoneOnly() says: not on the desk or the handheld by default.
static void testPhoneOnlyList() {
    CHECK(!offerPhoneOnly());
    const int types = effectTypes(EffectKind::Filter), size = effectListSize();
    CHECK(effectPlace(EffectKind::Involution) == 0);
    for (int place = 0; place < effectListSize(); ++place) CHECK(effectAt(place) != EffectKind::Involution);
    setOfferPhoneOnly(true);
    CHECK(offerPhoneOnly());
    CHECK(effectListSize() == size + 1 && effectTypes(EffectKind::Filter) == types + 1);
    CHECK(effectPlace(EffectKind::Involution) > 0 && effectAt(effectPlace(EffectKind::Involution)) == EffectKind::Involution);
    CHECK(effectTypeAt(EffectKind::Filter, effectTypeIndex(EffectKind::Involution)) == EffectKind::Involution);
    CHECK(effectInfo(effectAt(effectPlace(EffectKind::Involution) - 1)).family == EffectFamily::Filter); // beside its family
    setOfferPhoneOnly(false);
    CHECK(effectListSize() == size && effectTypes(EffectKind::Filter) == types);
    // Not offered is not gone: it is made, by number and by word, and plays.
    CHECK(makeEffect(EffectKind::Involution, 48000.f, 120.f) != nullptr);
}

// The effect is the core x5 in, /5 out, to the bit with any cut of blocks.
static void testInvolutionBlocks() {
    std::vector<float> l0, r0;
    testSound(l0, r0, 48000);
    std::vector<float> a = l0, b = r0, c = l0, d = r0, e = l0, f = r0;
    auto x = involution(0.6f, 0.8f, 0.3f, 0.7f), y = involution(0.6f, 0.8f, 0.3f, 0.7f), z = involution(0.6f, 0.8f, 0.3f, 0.7f);
    runBlocks(*x, a, b, 0);
    runBlocks(*y, c, d, 12345);
    for (std::size_t i = 0; i < e.size(); ++i) z->process(&e[i], &f[i], 1);
    CHECK(a == c && b == d && a == e && b == f);
    CHECK(rmsOf(a) > 0.01 && rmsOf(b) > 0.01);
    // The same through the core by hand.
    shapetaker::InvolutionCore core;
    core.setSampleRate(48000.f);
    shapetaker::InvolutionCore::Controls ctl;
    ctl.cutoffA = ctl.cutoffB = 0.6f;
    ctl.resonanceA = ctl.resonanceB = shapetaker::LiquidFilter::RESONANCE_MIN + 0.8f * (shapetaker::LiquidFilter::RESONANCE_MAX - shapetaker::LiquidFilter::RESONANCE_MIN);
    ctl.form = 0.3f, ctl.mod = 0.7f;
    core.reset(ctl);
    bool same = true;
    for (std::size_t i = 0; i < l0.size(); ++i) {
        float oa, ob;
        core.control(ctl);
        core.voice(ctl, l0[i] * 5.f, r0[i] * 5.f, oa, ob);
        same = same && oa * (1.f / 5.f) == a[i] && ob * (1.f / 5.f) == b[i]; // (the effect's own sum)
    }
    CHECK(same);
}

// Silence in: asleep, exact zeros, no filter work; sound wakes it; it sleeps again after the tail.
static void testInvolutionSleep() {
    auto fx = involution();
    CHECK(fx->asleep());
    std::vector<float> l(4800, 0.f), r(4800, 0.f);
    fx->process(l.data(), r.data(), 4800);
    CHECK(fx->asleep() && peakOf(l) == 0.f && peakOf(r) == 0.f);
    testSound(l, r, 4800);
    fx->process(l.data(), r.data(), 4800);
    CHECK(!fx->asleep());
    // Silence after: it sleeps 2 s after its tail falls under -120 dB (fx/involution.cpp). Within 12 s.
    int blocks = 0;
    while (!fx->asleep() && blocks < 12 * 48000 / 64) {
        std::vector<float> zl(64, 0.f), zr(64, 0.f);
        fx->process(zl.data(), zr.data(), 64);
        ++blocks;
    }
    CHECK(fx->asleep());
    if (gMeasure) std::printf("INVOLUTION sleeps %.2f s after the sound stops\n", blocks * 64 / 48000.0);
    // Self-oscillating (RESONANCE at the top): it rings by itself and never sleeps.
    auto sing = involution(0.5f, 1.f, 0.f, 0.f);
    testSound(l, r, 4800);
    sing->process(l.data(), r.data(), 4800);
    std::vector<float> tail(48000 * 3, 0.f), tail2(48000 * 3, 0.f);
    runBlocks(*sing, tail, tail2, 0);
    CHECK(!sing->asleep());
    CHECK(rmsOf(tail, tail.size() - 4800) > 1e-3); // still singing after three seconds
}

// Sound coming in keeps it awake even when what comes out is under -120 dB (a faint fade-out is still sound).
// With nothing coming in, the upsampler's half-band stages ring down and stick at the smallest number there is
// (a denormal: slow arithmetic where nothing flushes them); settle() lets them go to zero, and keeps a real
// number. The effect calls it once a tick.
static void testInvolutionSettles() {
    using apotheca::shapetaker::InvolutionCore;
    InvolutionCore core;
    core.setSampleRate(48000.f);
    InvolutionCore::Controls c;
    core.reset(c);
    float a = 0.f, b = 0.f;
    for (int i = 0; i < 4800; ++i) {
        core.control(c);
        core.voice(c, std::sin(0.05f * static_cast<float>(i)), 0.5f, a, b);
    }
    CHECK(core.upsamplerLoudest() > 0.01f);
    core.settle();
    CHECK(core.upsamplerLoudest() > 0.01f); // a real number kept
    for (int i = 0; i < 9600; ++i) {
        core.control(c);
        core.voice(c, 0.f, 0.f, a, b);
    }
    const float stuck = core.upsamplerLoudest();
    CHECK(stuck > 0.f && stuck < 1e-30f); // left to itself: the smallest numbers, never zero
    core.settle();
    CHECK(core.upsamplerLoudest() == 0.f);
}

static void testInvolutionFaintStaysAwake() {
    auto fx = involution(0.3f, 0.f, 0.f, 0.f);
    Noise n(5);
    std::vector<float> l(64), r(64);
    for (int b = 0; b < 4 * 48000 / 64; ++b) {
        for (int i = 0; i < 64; ++i) l[i] = 1e-9f * n.next(), r[i] = l[i];
        fx->process(l.data(), r.data(), 64);
    }
    CHECK(!fx->asleep() && peakOf(l) < 1e-6f);
}

// While asleep, restFor(n) is process() of n zeros: the chaos turns on the same, so what follows is the same.
static void testInvolutionRest() {
    auto a = involution(0.6f, 0.6f, 0.f, 1.f), b = involution(0.6f, 0.6f, 0.f, 1.f);
    std::vector<float> zl(3000, 0.f), zr(3000, 0.f);
    CHECK(a->asleep() && b->asleep());
    a->process(zl.data(), zr.data(), 3000);
    b->restFor(3000);
    std::vector<float> l1, r1, l2, r2;
    testSound(l1, r1, 9600);
    l2 = l1, r2 = r1;
    a->process(l1.data(), r1.data(), 9600);
    b->process(l2.data(), r2.data(), 9600);
    CHECK(l1 == l2 && r1 == r2);
    // And the chaos did move meanwhile (restFor is not a pause): a fresh one differs.
    auto c = involution(0.6f, 0.6f, 0.f, 1.f);
    std::vector<float> l3, r3;
    testSound(l3, r3, 9600);
    c->process(l3.data(), r3.data(), 9600);
    CHECK(l3 != l1);
}

// What the knobs do, in broad strokes: CUTOFF passes or holds back the top; FORM turns it into a high-pass;
// CHAOS moves it; RESONANCE rings at the cutoff.
static void testInvolutionKnobs() {
    std::vector<float> nl, nr;
    Noise n(3);
    nl.resize(48000), nr.resize(48000);
    for (std::size_t i = 0; i < nl.size(); ++i) nl[i] = 0.3f * n.next(), nr[i] = nl[i];
    auto through = [&](float cutoff, float res, float form, float chaos, std::vector<float>& out) {
        std::vector<float> l = nl, r = nr;
        auto fx = involution(cutoff, res, form, chaos);
        runBlocks(*fx, l, r, 0);
        out = l;
    };
    std::vector<float> low, open, high, chaos, still;
    through(0.45f, 0.f, 0.f, 0.f, low);   // about 330 Hz
    through(1.f, 0.f, 0.f, 0.f, open);
    through(0.45f, 0.f, 1.f, 0.f, high);
    const double lowTop = partNear(low.data() + 24000, 8192, 6000.0), openTop = partNear(open.data() + 24000, 8192, 6000.0);
    CHECK(lowTop < openTop * 0.01); // 40 dB down at 6 kHz with the cutoff at 330 Hz
    const double highBottom = partNear(high.data() + 24000, 8192, 60.0), lowBottom = partNear(low.data() + 24000, 8192, 60.0);
    CHECK(highBottom < lowBottom * 0.3); // FORM at the top keeps the bottom out
    through(0.5f, 0.6f, 0.f, 1.f, chaos);
    through(0.5f, 0.6f, 0.f, 0.f, still);
    CHECK(chaos != still);
    if (gMeasure) std::printf("INVOLUTION 6 kHz: %.1f dB at CUTOFF 45%%; 60 Hz at FORM HIGH %.1f dB\n", dB(lowTop / openTop), dB(highBottom / lowBottom));
}

static void testInvolutionNaN() {
    auto fx = involution();
    std::vector<float> l, r;
    testSound(l, r, 2000);
    l[100] = std::nanf(""), r[200] = INFINITY, l[300] = 1e30f;
    fx->process(l.data(), r.data(), 2000);
    bool finite = true;
    for (std::size_t i = 0; i < l.size(); ++i) finite = finite && std::isfinite(l[i]) && std::isfinite(r[i]);
    CHECK(finite && rmsOf(l, 1000) > 0.001);
    fx->setParam(0, std::nanf("")); // a NaN setting goes to 0 (unit.hpp)
    fx->process(l.data(), r.data(), 2000);
    finite = true;
    for (std::size_t i = 0; i < l.size(); ++i) finite = finite && std::isfinite(l[i]) && std::isfinite(r[i]);
    CHECK(finite);
}

static void testInvolutionSum() {
    std::vector<float> l, r;
    testSound(l, r, 96000);
    auto fx = involution(0.55f, 0.9f, 0.4f, 0.8f);
    runBlocks(*fx, l, r, 99);
    Sum sum;
    sum.add(l), sum.add(r);
    static const std::uint64_t kSum = 0x67a8036347b89b56ull; // --print (remade 2026-12-03: the house's resamplers, house.hpp)
    if (gPrint) std::printf("INVOLUTION sum 0x%016llxull  rms %.6f\n", static_cast<unsigned long long>(sum.h), rmsOf(l));
    else if (sameMaths()) CHECK(sum.h == kSum);
    else std::printf("(another maths library: INVOLUTION's sum not compared)\n");
}

// ---- CLAIRAUDIENT ---------------------------------------------------------------------------------------
static void testClairaudientRule() {
    using namespace clairaudient;
    CHECK(kSettings == 23 && kSettingRoom >= kSettings && Level == 22 && Oversample == 17);
    for (int id = 0; id < kSettings; ++id) {
        CHECK(settingMin(id) <= settingUsual(id) && settingUsual(id) <= settingMax(id));
        CHECK(settingHeld(id, -1000) == settingMin(id) && settingHeld(id, 1000) == settingMax(id));
    }
    // The module's own usual values.
    CHECK(settingUsual(VShape) == 50 && settingUsual(Xfade) == 50 && settingUsual(Chance) == 100);
    CHECK(settingUsual(Depth) == 50 && settingUsual(Ratio) == 3 && settingUsual(Asym) == 35 && settingUsual(Width) == 50);
    CHECK(settingUsual(Vintage) == 50 && settingUsual(Oversample) == 2 && oversampleOf(2) == 4 && oversampleOf(3) == 8);
    CHECK(std::strcmp(ratioName(3), "X2") == 0 && std::strcmp(syncName(kSyncMutual), "MUTUAL") == 0);
    CHECK(macroSetting(MacroVShape) == VShape && macroSetting(MacroRelease) == Release && macroSetting(MacroChance) == Chance);
    CHECK(macroBent(40.f, 0.5f, 0.f, 100.f) == 40.f && macroBent(40.f, 0.f, 0.f, 100.f) == 0.f && macroBent(40.f, 1.f, 0.f, 100.f) == 100.f);
    CHECK(voctOf(60) == 0.f && voctOf(72) == 1.f);
    for (int i = 0; i < Clairaudient::presetCount(); ++i) {
        const ClairaudientPatch p = Clairaudient::presetPatch(i);
        for (int id = 0; id < kSettings; ++id) CHECK(p.value[id] == settingHeld(id, p.value[id]));
        CHECK(Clairaudient::presetName(i)[0] != 0);
    }
    const ClairaudientPatch first = Clairaudient::presetPatch(0);
    for (int id = 0; id < kSettings; ++id) CHECK(first.value[id] == settingUsual(id));
}

static std::unique_ptr<Clairaudient> clairaudientSynth(int preset = 0) {
    std::unique_ptr<Clairaudient> s(new Clairaudient);
    s->prepare(48000.f);
    s->selectPreset(preset);
    return s;
}
static void renderBlocks(Instrument& s, std::vector<float>& l, std::vector<float>& r, std::size_t frames, std::uint32_t cut) {
    l.assign(frames, 0.f), r.assign(frames, 0.f);
    std::size_t at = 0;
    while (at < frames) {
        int n = 64;
        if (cut) {
            cut = cut * 1103515245u + 12345u;
            n = 1 + static_cast<int>((cut >> 16) % 97);
        }
        if (at + static_cast<std::size_t>(n) > frames) n = static_cast<int>(frames - at);
        s.render(&l[at], &r[at], n);
        at += static_cast<std::size_t>(n);
    }
}

// A key on a slot that had gone quiet starts as fresh as on a new synth: the same to the bit as a synth that was
// silent all that time (VINTAGE 0: no drift, nothing rolled).
static void testClairaudientFreshSlot() {
    auto a = clairaudientSynth(), b = clairaudientSynth();
    for (Clairaudient* s : {a.get(), b.get()}) s->setSetting(clairaudient::Vintage, 0), s->setSetting(clairaudient::Release, 0);
    std::vector<float> l(64), r(64), l2(64), r2(64);
    a->noteOn(57, 1.f);
    for (int i = 0; i < 100; ++i) a->render(l.data(), r.data(), 64), b->render(l2.data(), r2.data(), 64);
    a->noteOff(57);
    for (int i = 0; i < 100; ++i) a->render(l.data(), r.data(), 64), b->render(l2.data(), r2.data(), 64);
    CHECK(a->keysSounding() == 0);
    a->noteOn(64, 1.f), b->noteOn(64, 1.f);
    bool same = true;
    for (int i = 0; i < 50; ++i) {
        a->render(l.data(), r.data(), 64), b->render(l2.data(), r2.data(), 64);
        same = same && l == l2 && r == r2;
    }
    CHECK(same);
}

static void testClairaudientSilence() {
    auto s = clairaudientSynth();
    std::vector<float> l, r;
    renderBlocks(*s, l, r, 4800, 0);
    CHECK(peakOf(l) == 0.f && peakOf(r) == 0.f && s->samplesRendered() == 0 && s->keysSounding() == 0);
}

// A key sounds at its pitch (V and Z an octave apart at most here: both at the key with Z SEMI 0).
static void testClairaudientPitch() {
    auto s = clairaudientSynth();
    s->setSetting(clairaudient::Vintage, 0); // no drift, no character: the pitch exactly
    s->noteOn(69, 1.f);
    std::vector<float> l, r;
    renderBlocks(*s, l, r, 48000, 0);
    const double hz = pitchOf(bandOf(l, 440.0), 9600, 48000);
    CHECK(std::fabs(hz - 440.0) < 0.5);
    CHECK(rmsOf(l, 4800) > 0.05 && rmsOf(r, 4800) > 0.05);
    CHECK(l != r); // the two copies, a side each
    if (gMeasure) std::printf("CLAIRAUDIENT A4 reads %.3f Hz, rms %.3f\n", hz, rmsOf(l, 4800));
}

static void testClairaudientBlocks() {
    for (int preset = 0; preset < Clairaudient::presetCount(); ++preset) {
        std::vector<float> l1, r1, l2, r2;
        auto a = clairaudientSynth(preset), b = clairaudientSynth(preset);
        for (Clairaudient* s : {a.get(), b.get()}) {
            s->noteOn(48, 0.9f), s->noteOn(55, 0.8f), s->noteOn(64, 1.f);
            s->setMacro(clairaudient::MacroDepth, 0.8f);
        }
        renderBlocks(*a, l1, r1, 24000, 0);
        renderBlocks(*b, l2, r2, 24000, 4242);
        CHECK(l1 == l2 && r1 == r2);
    }
}

static void testClairaudientKeys() {
    using namespace clairaudient;
    auto s = clairaudientSynth();
    s->setSetting(Release, 10);
    std::vector<float> l(256), r(256);
    for (int k = 0; k < kKeys; ++k) s->noteOn(48 + k, 1.f);
    s->render(l.data(), r.data(), 256);
    CHECK(s->keysSounding() == kKeys);
    s->noteOff(55); // the newest let go: it is the one a ninth steals, not the oldest held
    s->noteOn(80, 1.f); // a ninth steals, after a 5 ms fade
    CHECK(s->sounding(80) && s->sounding(48) && !s->sounding(55));
    s->noteOff(80); // let go while its slot was still fading: it starts let go, and ends at once (nothing rose)
    s->render(l.data(), r.data(), 256);
    CHECK(s->keysSounding() == kKeys - 1 && !s->sounding(80) && s->sounding(48));
    for (int k = 0; k < kKeys; ++k) s->noteOff(48 + k);
    for (int i = 0; i < 48000 / 256 * 2; ++i) s->render(l.data(), r.data(), 256);
    CHECK(s->keysSounding() == 0);
    // allNotesOff: every key gone in 5 ms.
    s->noteOn(60, 1.f), s->noteOn(67, 1.f);
    s->render(l.data(), r.data(), 256);
    s->allNotesOff();
    s->render(l.data(), r.data(), 256); // 5.3 ms
    CHECK(s->keysSounding() == 0);
    // stopNotes: let go, the RELEASE rings on.
    s->setSetting(Release, 60);
    s->noteOn(60, 1.f);
    s->render(l.data(), r.data(), 256);
    s->stopNotes();
    s->render(l.data(), r.data(), 256);
    CHECK(s->keysSounding() == 1 && rmsOf(l) > 0.01);
}

// A macro at 0.5 is the patch to the bit; turned, it slides there (no step bigger than the sound's own).
static void testClairaudientMacros() {
    auto a = clairaudientSynth(), b = clairaudientSynth();
    for (int m = 0; m < clairaudient::kMacros; ++m) b->setMacro(m, 0.5f);
    a->noteOn(57, 1.f), b->noteOn(57, 1.f);
    std::vector<float> l1, r1, l2, r2;
    renderBlocks(*a, l1, r1, 9600, 0);
    renderBlocks(*b, l2, r2, 9600, 0);
    CHECK(l1 == l2 && r1 == r2);
    b->setMacro(clairaudient::MacroVShape, 1.f);
    b->setMacro(clairaudient::MacroXfade, 0.f);
    renderBlocks(*a, l1, r1, 9600, 0);
    renderBlocks(*b, l2, r2, 9600, 0);
    CHECK(l1 != l2);
    b->setMacro(0, std::nanf("")); // ignored
    renderBlocks(*b, l2, r2, 4800, 0);
    bool finite = true;
    for (float v : l2) finite = finite && std::isfinite(v);
    CHECK(finite);
}

// GLIDE: the pitch slides from the key before to the key, in the time given.
static void testClairaudientGlide() {
    auto s = clairaudientSynth();
    s->setSetting(clairaudient::Vintage, 0);
    s->noteOnFrom(69, 1.f, 57, 0.1f);
    std::vector<float> l, r;
    renderBlocks(*s, l, r, 48000, 0);
    const double end = pitchOf(bandOf(l, 440.0), 24000, 48000);
    CHECK(std::fabs(end - 440.0) < 0.5);
    std::vector<float> early(l.begin(), l.begin() + 2400);
    const double start = pitchOf(bandOf(early, 240.0), 200, 2200);
    CHECK(start < 300.0); // still near A3 in its first 50 ms
}

static void testClairaudientNoAllocation() {
    auto s = clairaudientSynth(4);
    std::vector<float> l(512), r(512);
    auto fx = involution();
    const long before = gNews;
    for (int i = 0; i < 40; ++i) {
        s->noteOn(40 + i % 30, 1.f);
        s->render(l.data(), r.data(), 512);
        fx->process(l.data(), r.data(), 512);
        if (i % 3 == 0) s->noteOff(40 + i % 30);
        s->setMacro(i % 8, 0.1f * static_cast<float>(i % 10));
        fx->setParam(i % 4, 0.1f * static_cast<float>(i % 10));
    }
    s->allNotesOff();
    s->render(l.data(), r.data(), 512);
    CHECK(gNews == before);
}

// Through the engine: a track made by SynthKind, notes in, sound out.
static void testClairaudientEngine() {
    std::unique_ptr<Engine> engine(new Engine);
    engine->prepare(48000.f);
    CHECK(engine->addSynthTrack(1, SynthKind::Clairaudient));
    std::vector<float> lr(512);
    engine->render(lr.data(), 256);
    Command c;
    c.type = Command::NoteOn;
    c.track = 1;
    c.a = 60;
    c.value = 1.f;
    CHECK(engine->send(c));
    double energy = 0.0;
    for (int i = 0; i < 40; ++i) {
        engine->render(lr.data(), 256);
        energy += rmsOf(lr);
    }
    CHECK(energy > 0.1);
}

// Fix 5, the level: eight keys at velocity 1, on a track at its usual LEVEL, stay under the master's soft
// ceiling (it bends from 0.8) in every preset, struck together (fresh oscillators start in step: the loudest).
static void testClairaudientLevel() {
    const int chords[2][8] = {{36, 43, 48, 52, 55, 60, 64, 67}, {24, 36, 48, 60, 72, 84, 96, 108}};
    float loudest = 0.f;
    for (int preset = 0; preset < Clairaudient::presetCount(); ++preset)
        for (const auto& chord : chords) {
            std::unique_ptr<Engine> engine(new Engine);
            engine->prepare(48000.f);
            CHECK(engine->addSynthTrack(1, SynthKind::Clairaudient));
            Command c;
            c.type = Command::SelectPreset, c.track = 1, c.a = preset;
            CHECK(engine->send(c));
            std::vector<float> lr(512);
            engine->render(lr.data(), 256);
            for (int note : chord) {
                c.type = Command::NoteOn, c.track = 1, c.a = note, c.value = 1.f;
                CHECK(engine->send(c));
            }
            for (int i = 0; i < 188; ++i) { // 1 s
                engine->render(lr.data(), 256);
                for (float v : lr) loudest = std::max(loudest, std::fabs(v));
            }
        }
    if (gMeasure) std::printf("CLAIRAUDIENT eight keys through the engine, every preset: loudest %.3f (the ceiling bends from 0.8)\n", loudest);
    CHECK(loudest < 0.8f);
    CHECK(loudest > 0.6f); // (not made quieter than the need: 0.15 already reaches the ceiling here)
}

static void testClairaudientSum() {
    auto s = clairaudientSynth(2);
    s->noteOn(45, 0.9f), s->noteOn(52, 0.7f), s->noteOn(61, 1.f);
    std::vector<float> l, r;
    renderBlocks(*s, l, r, 48000, 77);
    s->noteOff(52);
    std::vector<float> l2, r2;
    renderBlocks(*s, l2, r2, 24000, 0);
    Sum sum;
    sum.add(l), sum.add(r), sum.add(l2), sum.add(r2);
    static const std::uint64_t kSum = 0x43c03dad97a35e4full; // --print (remade 2026-12-03: section 7 fix 5, the level 0.25 to 0.14, then 0.13)
    if (gPrint) std::printf("CLAIRAUDIENT sum 0x%016llxull  rms %.6f\n", static_cast<unsigned long long>(sum.h), rmsOf(l));
    else if (sameMaths()) CHECK(sum.h == kSum);
    else std::printf("(another maths library: CLAIRAUDIENT's sum not compared)\n");
}

// ---- CLAIRAUDIENT's sound quality (the plan, section 7) ---------------------------------------------------
using shapetaker::ClairaudientCore;
// One key of the core (volts, left and right), VINTAGE 0 unless `k` says, after 0.25 s to settle.
static void clairCore(ClairaudientCore::Knobs k, int note, std::size_t frames, std::vector<float>& l, std::vector<float>& r) {
    std::unique_ptr<ClairaudientCore> core(new ClairaudientCore);
    const float voct = clairaudient::voctOf(note);
    l.assign(frames, 0.f), r.assign(frames, 0.f);
    const std::size_t settle = 12000;
    for (std::size_t i = 0; i < settle + frames; ++i) {
        float a = 0.f, b = 0.f;
        core->beginSample(k, 48000.f);
        core->voiceSample(0, voct, voct, a, b);
        if (i >= settle) l[i - settle] = a, r[i - settle] = b;
    }
}
static ClairaudientCore::Knobs clairKnobs(int oversample) {
    ClairaudientCore::Knobs k;
    k.oversample = oversample, k.vintage = 0.f;
    return k;
}
// Aliasing: everything from 20 Hz to 20 kHz that is not within 8 bins (12 Hz) of a harmonic of `hz`, against
// what is, in dB (flat), both sides. 32768 samples through spectrumOf's window (side lobes 92 dB down).
static double aliasDb(const std::vector<float>& l, const std::vector<float>& r, double hz) {
    double alias = 0.0, harmonic = 0.0;
    for (const std::vector<float>* v : {&l, &r}) {
        const std::vector<double> size = spectrumOf(v->data(), 32768);
        const double bin = 48000.0 / 32768.0;
        for (std::size_t i = 0; i < size.size(); ++i) {
            const double f = static_cast<double>(i) * bin;
            if (f < 20.0 || f > 20000.0) continue;
            const double k = std::floor(f / hz + 0.5);
            const bool near = k >= 1.0 && std::fabs(f - k * hz) <= 8.0 * bin;
            (near ? harmonic : alias) += size[i] * size[i];
        }
    }
    return 10.0 * std::log10(alias / harmonic);
}
static double clairAlias(ClairaudientCore::Knobs k, int note, double fundamentalHz = 0.0) {
    std::vector<float> l, r;
    clairCore(k, note, 32768, l, r);
    return aliasDb(l, r, fundamentalHz > 0.0 ? fundamentalHz : ClairaudientCore::MIDDLE_C_HZ * std::pow(2.0, (note - 60) / 12.0));
}

// 1X is the module's sums (the plan, section 7: only the level, the DC blocker after the bus colour and the
// macros' glide may move it). Pinned here in five settings, VINTAGE at its usual (the bus colour on).
static void testClairaudient1X() {
    Sum sum;
    const int notes[3] = {36, 72, 96};
    for (int setup = 0; setup < 5; ++setup) {
        ClairaudientCore::Knobs k = clairKnobs(1);
        k.vintage = 0.5f;
        if (setup == 1) k.sync1 = 1.f, k.freq2 = 7.f;
        if (setup == 2) k.sync2 = 1.f, k.freq2 = 12.f, k.revChance = 0.7f;
        if (setup == 3) k.sync2 = 2.f, k.freq2 = 12.f;
        if (setup == 4) k.waveformMode = 1, k.crossfadeMode = 1, k.noise = 0.3f;
        for (int note : notes) {
            std::vector<float> l, r;
            clairCore(k, note, 4800, l, r);
            sum.add(l), sum.add(r);
        }
    }
    static const std::uint64_t kSum = 0xb0ff2ecb4950f515ull; // --print (remade 2026-12-03: section 7 fix 3, the DC blocker after the bus colour)
    if (gPrint) std::printf("CLAIRAUDIENT 1X sum 0x%016llxull\n", static_cast<unsigned long long>(sum.h));
    else if (sameMaths()) CHECK(sum.h == kSum);
}

// Fix 1: at 2X and up, each jump is smoothed where it comes out of the output's tanh, at its true size. The
// module's way (smoothed, then through the tanh) leaves the saw at C6 -50 dB at 4X; this, under -75.
static void testClairaudientEdges() {
    ClairaudientCore::Knobs saw = clairKnobs(4);
    saw.shape1 = saw.shape2 = 0.f, saw.formantDepth = 0.f;
    const double sawAt4 = clairAlias(saw, 84);
    saw.oversample = 2;
    const double sawAt2 = clairAlias(saw, 84);
    ClairaudientCore::Knobs usual = clairKnobs(4); // as it comes: SHAPE 50, DEPTH 50, ratio x2
    const double usualAt4 = clairAlias(usual, 84);
    ClairaudientCore::Knobs swap = usual; // SWAP: every copy in both sides, four jumps at one moment
    swap.crossfadeMode = 1;
    const double swapAt4 = clairAlias(swap, 84);
    ClairaudientCore::Knobs pwm = usual; // PWM, its width moved by the formant
    pwm.waveformMode = 1;
    const double pwmAt4 = clairAlias(pwm, 84);
    ClairaudientCore::Knobs deep = usual; // DEPTH 100, SHAPE 35, x0.5: the jump at the formant's curve then
    deep.formantDepth = 1.f, deep.shape1 = deep.shape2 = 0.35f, deep.formantRatio = 0.f;
    const double deepAt4 = clairAlias(deep, 84);
    ClairaudientCore::Knobs half = usual; // FORMANT RATIO x0.5: B's shape jumps when A wraps
    half.formantRatio = 0.f, half.formantDepth = 1.f;
    const double halfAt4 = clairAlias(half, 72);
    if (gMeasure)
        std::printf("CLAIRAUDIENT aliasing, flat: saw C6 2X %.1f 4X %.1f; as it comes C6 4X %.1f; SWAP %.1f; PWM %.1f; ratio x0.5 C5 %.1f; DEPTH 100 C6 %.1f dB\n",
                    sawAt2, sawAt4, usualAt4, swapAt4, pwmAt4, halfAt4, deepAt4);
    CHECK(sawAt4 < -75.0);
    CHECK(sawAt2 < -58.0);
    CHECK(usualAt4 < -68.0);
    CHECK(swapAt4 < -70.0);
    CHECK(pwmAt4 < -48.0);
    CHECK(halfAt4 < -70.0);
    CHECK(deepAt4 < -70.0);
}

// Fix 2: at 2X and up a sync's reset or turn is put at the moment it was due, not on the next sample, and
// smoothed (CROSS's reset a PolyBLEP, REVERSE's and MUTUAL's turns a BLAMP). REVERSE and MUTUAL repeat every
// two cycles of V, so they are counted against half of it.
static void testClairaudientSync() {
    ClairaudientCore::Knobs cross = clairKnobs(4);
    cross.sync1 = 1.f, cross.freq2 = 7.f;
    const double crossAt4 = clairAlias(cross, 72);
    ClairaudientCore::Knobs octave = cross; // Z an octave up: its own wrap falls at V's (it does not happen: Z is reset)
    octave.freq2 = 12.f;
    const double octaveAt4 = clairAlias(octave, 84);
    ClairaudientCore::Knobs crossPwm = cross;
    crossPwm.waveformMode = 1;
    const double crossPwmAt4 = clairAlias(crossPwm, 72);
    const double c5 = ClairaudientCore::MIDDLE_C_HZ * 2.0;
    ClairaudientCore::Knobs reverse = clairKnobs(4);
    reverse.sync2 = 1.f, reverse.freq2 = 12.f;
    const double reverseAt4 = clairAlias(reverse, 72, c5 / 2.0);
    reverse.oversample = 2;
    const double reverseAt2 = clairAlias(reverse, 72, c5 / 2.0);
    ClairaudientCore::Knobs mutual = clairKnobs(4);
    mutual.sync2 = 2.f, mutual.freq2 = 12.f;
    const double mutualAt4 = clairAlias(mutual, 72, c5 / 2.0);
    if (gMeasure)
        std::printf("CLAIRAUDIENT sync aliasing, flat, C5: CROSS +7 4X %.1f (PWM %.1f, +12 C6 %.1f); REVERSE +12 2X %.1f 4X %.1f; MUTUAL +12 4X %.1f dB\n", crossAt4,
                    crossPwmAt4, octaveAt4, reverseAt2, reverseAt4, mutualAt4);
    CHECK(crossAt4 < -70.0);    // (the module's way: -43)
    CHECK(crossPwmAt4 < -50.0); // (-39)
    CHECK(octaveAt4 < -62.0);   // (Z's own wrap counted as well: -49)
    CHECK(reverseAt2 < -35.0);  // (-14)
    CHECK(reverseAt4 < -42.0);  // (-32)
    CHECK(mutualAt4 < -28.0);   // (-19)
    // The turns' BLAMPs: a change of slope smoothed over the two samples round it. At 2X and up most of what it
    // takes out is above the plain rate's top and the decimators take it out too, so the aliasing above does
    // not show it (it moves the sound by under -78 dB): it is pinned here with the rest of the syncs' sums.
    Sum sum;
    for (int setup = 0; setup < 3; ++setup) {
        ClairaudientCore::Knobs k = setup == 0 ? reverse : (setup == 1 ? mutual : crossPwm);
        k.oversample = 2, k.vintage = 0.5f;
        std::vector<float> l, r;
        clairCore(k, 84, 9600, l, r);
        sum.add(l), sum.add(r);
    }
    static const std::uint64_t kSum = 0x6be10c9ee21bd750ull; // --print (remade 2026-12-03: section 7 fix 3, the bus colour at 2X)
    if (gPrint) std::printf("CLAIRAUDIENT sync sum 0x%016llxull\n", static_cast<unsigned long long>(sum.h));
    else if (sameMaths()) CHECK(sum.h == kSum);
}

// Fix 3: at 2X and up VINTAGE's bus colour (a tanh) runs at twice the rate between two half-band filters, so
// what it adds above the top is taken out before it folds back; and at every setting, 1X too, a DC blocker at
// 2 Hz after it takes out the offset it bends the lopsided wave into.
// The offset: a Hann-weighted mean (whole cycles or not, the wave itself leaks into it under -100 dB).
static double meanOf(const std::vector<float>& v, std::size_t from) {
    double s = 0.0, w = 0.0;
    const double n = static_cast<double>(v.size() - from);
    for (std::size_t i = from; i < v.size(); ++i) {
        const double h = 0.5 - 0.5 * std::cos(2.0 * M_PI * (static_cast<double>(i - from) + 0.5) / n);
        s += h * v[i], w += h;
    }
    return s / w;
}
// Aliasing with VINTAGE on: it drifts the pitch and moves V and Z apart, so what is within 1% of a harmonic
// counts as the note (as tools/port_quality counts it).
static double driftAliasDb(const std::vector<float>& l, const std::vector<float>& r, double hz) {
    double alias = 0.0, harmonic = 0.0;
    for (const std::vector<float>* v : {&l, &r}) {
        const std::vector<double> size = spectrumOf(v->data(), 32768);
        const double bin = 48000.0 / 32768.0;
        for (std::size_t i = 0; i < size.size(); ++i) {
            const double f = static_cast<double>(i) * bin;
            if (f < 20.0 || f > 20000.0) continue;
            const double k = std::floor(f / hz + 0.5);
            const bool near = k >= 1.0 && std::fabs(f - k * hz) <= std::max(8.0 * bin, 0.01 * k * hz);
            (near ? harmonic : alias) += size[i] * size[i];
        }
    }
    return 10.0 * std::log10(alias / harmonic);
}
static void testClairaudientColor() {
    ClairaudientCore::Knobs usual = clairKnobs(2);
    usual.vintage = 0.5f;
    const double c6 = ClairaudientCore::MIDDLE_C_HZ * 4.0;
    std::vector<float> l, r;
    clairCore(usual, 84, 32768, l, r);
    const double at2 = driftAliasDb(l, r, c6);
    usual.oversample = 4;
    clairCore(usual, 84, 32768, l, r);
    const double at4 = driftAliasDb(l, r, c6);
    // The offset, at every setting: the last 1.5 s of 2 s, VINTAGE 100, a low key; against the wave's own size.
    // Without the blocker -27 to -30 dB; with it about -46, and what is left is the drift's slow wander (it
    // falls as the stretch grows), not an offset.
    double worstOffset = 0.0;
    for (int os : {1, 2, 4, 8}) {
        ClairaudientCore::Knobs k = clairKnobs(os);
        k.vintage = 1.f;
        clairCore(k, 36, 96000, l, r);
        const double offset = std::max(std::fabs(meanOf(l, 24000)), std::fabs(meanOf(r, 24000))) / rmsOf(l, 24000);
        worstOffset = std::max(worstOffset, offset);
        if (gMeasure) std::printf("CLAIRAUDIENT offset at %dX, VINTAGE 100, C2: %.1f dB of the wave\n", os, 20.0 * std::log10(offset + 1e-30));
    }
    // At 2X the half-bands are in the way at VINTAGE 0 too, so the first touch of VINTAGE does not move the
    // sound by their lateness or start them cold: VINTAGE 0 turned to a millionth mid-note, against VINTAGE 0 kept.
    double apart = 0.0;
    {
        std::unique_ptr<ClairaudientCore> kept(new ClairaudientCore), turned(new ClairaudientCore);
        ClairaudientCore::Knobs off = clairKnobs(2), touch = clairKnobs(2);
        touch.vintage = 1e-6f;
        const float voct = clairaudient::voctOf(60);
        for (int i = 0; i < 9600; ++i) {
            float a = 0.f, b = 0.f, c = 0.f, d = 0.f;
            kept->beginSample(off, 48000.f);
            kept->voiceSample(0, voct, voct, a, b);
            turned->beginSample(i < 4800 ? off : touch, 48000.f);
            turned->voiceSample(0, voct, voct, c, d);
            apart = std::max(apart, static_cast<double>(std::max(std::fabs(a - c), std::fabs(b - d))));
        }
    }
    if (gMeasure)
        std::printf("CLAIRAUDIENT colour aliasing, VINTAGE 50 C6: 2X %.1f 4X %.1f dB; worst offset %.1f dB; VINTAGE 0 to a millionth at 2X moves %.2e\n",
                    at2, at4, 20.0 * std::log10(worstOffset + 1e-30), apart);
    CHECK(at2 < -55.0); // (the tanh at the plain rate, the module's way: -52)
    CHECK(at4 < -55.0);
    CHECK(worstOffset < 0.0126); // -38 dB
    CHECK(apart < 1e-3);
}

// Fix 4, CLAIRAUDIENT: a macro's new value comes in a straight line over 512 samples (the engine's macro tick)
// from where its last line had got to, at every setting; RELEASE, and any macro with nothing sounding, at once.
static void testClairaudientMacroLine() {
    using namespace clairaudient;
    auto s = clairaudientSynth();
    std::vector<float> l, r;
    s->setMacro(MacroDepth, 0.25f); // nothing sounding: at once
    CHECK(s->macroNow(MacroDepth) == 0.25f);
    s->setMacro(MacroDepth, 0.5f);
    s->noteOn(48, 1.f);
    renderBlocks(*s, l, r, 4800, 0);
    s->setMacro(MacroDepth, 1.f);
    bool straight = true;
    float most = 0.f;
    for (int i = 1; i <= 512; ++i) {
        float a = 0.f, b = 0.f;
        s->render(&a, &b, 1);
        const float want = 0.5f + 0.5f * static_cast<float>(i) / 512.f;
        straight = straight && std::fabs(s->macroNow(MacroDepth) - want) < 1e-6f;
        if (i == 256) most = s->settingNow(Depth);
    }
    CHECK(straight);
    CHECK(s->macroNow(MacroDepth) == 1.f);
    CHECK(most > 55.f && most < 90.f); // DEPTH on its way (50 to 100), not there, not still
    // A new value mid-line: from where the line has got to.
    s->setMacro(MacroDepth, 0.f);
    renderBlocks(*s, l, r, 128, 0);
    s->setMacro(MacroDepth, 1.f);
    CHECK(std::fabs(s->macroNow(MacroDepth) - 0.75f) < 1e-6f);
    renderBlocks(*s, l, r, 2400, 0);
    CHECK(s->macroNow(MacroDepth) == 1.f && s->settingNow(Depth) == 100.f); // landed, and the glide after it
    s->setMacro(MacroRelease, 0.f); // RELEASE: at once (an envelope's time)
    CHECK(s->macroNow(MacroRelease) == 0.f);
    s->setMacro(MacroWidth, 0.f); // a new rate: every line landed
    s->prepare(48000.f);
    CHECK(s->macroNow(MacroWidth) == 0.f);
    // The same however the blocks are cut, with a macro given every 512 samples, as a MOD gives it.
    auto a = clairaudientSynth(2), b = clairaudientSynth(2);
    std::vector<float> l1, r1, l2, r2;
    for (Clairaudient* x : {a.get(), b.get()}) x->noteOn(50, 1.f), x->noteOn(57, 0.8f);
    std::uint32_t cut = 99;
    for (int tick = 0; tick < 40; ++tick) {
        const float v = 0.5f + 0.5f * std::sin(static_cast<float>(tick) * 0.3f);
        a->setMacro(MacroVShape, v), b->setMacro(MacroVShape, v);
        a->setMacro(MacroXfade, 1.f - v), b->setMacro(MacroXfade, 1.f - v);
        std::vector<float> p, q;
        renderBlocks(*a, p, q, 512, 0);
        l1.insert(l1.end(), p.begin(), p.end()), r1.insert(r1.end(), q.begin(), q.end());
        cut = cut * 1103515245u + 12345u;
        renderBlocks(*b, p, q, 512, cut | 1u);
        l2.insert(l2.end(), p.begin(), p.end()), r2.insert(r2.end(), q.begin(), q.end());
    }
    CHECK(l1 == l2 && r1 == r2);
    CHECK(rmsOf(l1) > 0.01);
}

// Fix 4, the core at 2X and up: the knobs read again the sample they move (the module reads them every 32,
// kept at 1X). SHAPE turned on a sample that is not one of the 32: at 2X the sound moves at once, at 1X on
// the next of the 32.
static void testClairaudientKnobsRead() {
    // What "moved" means: any knob the every-32 read takes, each by itself.
    {
        const ClairaudientCore::Knobs k;
        bool each = ClairaudientCore::sameKnobs(k, k);
        for (int f = 0; f < 16; ++f) {
            ClairaudientCore::Knobs m = k;
            float* v[14] = {&m.freq1, &m.freq2, &m.fine1, &m.fine2, &m.shape1, &m.shape2, &m.xfade, &m.sync1, &m.sync2, &m.revChance,
                            &m.formantDepth, &m.formantRatio, &m.formantAsym, &m.formantWidth};
            if (f < 14) *v[f] += 0.25f;
            else if (f == 14) m.quantizeV = !m.quantizeV;
            else m.quantizeZ = !m.quantizeZ;
            each = each && !ClairaudientCore::sameKnobs(k, m) && !ClairaudientCore::sameKnobs(m, k);
        }
        CHECK(each);
    }
    for (int os : {1, 2, 4}) {
        std::unique_ptr<ClairaudientCore> kept(new ClairaudientCore), turned(new ClairaudientCore);
        ClairaudientCore::Knobs k = clairKnobs(os), t = clairKnobs(os);
        t.shape1 = t.shape2 = 0.9f;
        const float voct = clairaudient::voctOf(60);
        const int at = 4801; // (4801 % 32 == 1)
        int first = -1;
        for (int i = 0; i < 4900; ++i) {
            float a = 0.f, b = 0.f, c = 0.f, d = 0.f;
            kept->beginSample(k, 48000.f);
            kept->voiceSample(0, voct, voct, a, b);
            turned->beginSample(i < at ? k : t, 48000.f);
            turned->voiceSample(0, voct, voct, c, d);
            if (first < 0 && (a != c || b != d)) first = i;
        }
        if (gMeasure) std::printf("CLAIRAUDIENT at %dX: SHAPE turned on sample %d is heard from sample %d\n", os, at, first);
        CHECK(first >= at);
        if (os == 1) CHECK(first >= 4832);
        else CHECK(first < at + 8); // (the decimator's lateness: a few samples)
    }
}

// Fix 4, INVOLUTION: each new setting comes in a straight line over 64 samples (a MOD's tick), so a MOD's
// staircase reaches the module's smoothers as a line. A sweep given every 64 samples is the module's own
// sums given the sweep every sample, 63 samples late, to float's rounding.
static void testInvolutionRamp() {
    std::vector<float> l0, r0;
    testSound(l0, r0, 9600);
    auto sweep = [](long i) { // CUTOFF from 0.3 to 0.9 over 3200 samples (50 ticks), from sample 1280
        const double t = static_cast<double>(i - 1280) / 3200.0;
        return static_cast<float>(0.3 + 0.6 * (t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t)));
    };
    auto fx = involution(sweep(0), 0.6f, 0.f, 0.f);
    std::vector<float> a = l0, b = r0;
    for (std::size_t at = 0; at < a.size(); at += 64) {
        fx->setParam(0, sweep(static_cast<long>(at)));
        fx->process(&a[at], &b[at], 64);
    }
    shapetaker::InvolutionCore core;
    core.setSampleRate(48000.f);
    shapetaker::InvolutionCore::Controls ctl;
    ctl.cutoffA = ctl.cutoffB = sweep(0);
    ctl.resonanceA = ctl.resonanceB = shapetaker::LiquidFilter::RESONANCE_MIN + 0.6f * (shapetaker::LiquidFilter::RESONANCE_MAX - shapetaker::LiquidFilter::RESONANCE_MIN);
    ctl.form = 0.f, ctl.mod = 0.f;
    core.reset(ctl);
    double worst = 0.0, loudest = 0.0;
    for (std::size_t i = 0; i < l0.size(); ++i) {
        float oa, ob;
        ctl.cutoffA = ctl.cutoffB = sweep(static_cast<long>(i) - 63);
        core.control(ctl);
        core.voice(ctl, l0[i] * 5.f, r0[i] * 5.f, oa, ob);
        worst = std::max(worst, static_cast<double>(std::max(std::fabs(oa / 5.f - a[i]), std::fabs(ob / 5.f - b[i]))));
        loudest = std::max(loudest, static_cast<double>(std::fabs(a[i])));
    }
    if (gMeasure) std::printf("INVOLUTION: a sweep in 64-sample ticks against the module's every sample, 63 late: %.2e (loudest %.2f)\n", worst, loudest);
    CHECK(loudest > 0.05);
    CHECK(worst < 1e-4); // (stepped, as before fix 4: about 1e-2)
    // Asleep, the line goes on as it would awake (restFor): a setting turned while asleep, then sound.
    {
        auto x = involution(0.3f, 0.6f, 0.f, 0.f), y = involution(0.3f, 0.6f, 0.f, 0.f);
        x->setParam(0, 0.9f), y->setParam(0, 0.9f);
        x->restFor(32);
        std::vector<float> zl(32, 0.f), zr(32, 0.f);
        y->process(zl.data(), zr.data(), 32);
        std::vector<float> c = l0, d = r0, e = l0, f = r0;
        runBlocks(*x, c, d, 0);
        runBlocks(*y, e, f, 0);
        CHECK(c == e && d == f);
    }
    // Reset lands it: no line after a reset.
    auto x = involution(0.3f, 0.6f, 0.f, 0.f), y = involution(0.9f, 0.6f, 0.f, 0.f);
    x->setParam(0, 0.9f);
    x->reset();
    std::vector<float> c = l0, d = r0, e = l0, f = r0;
    runBlocks(*x, c, d, 0);
    runBlocks(*y, e, f, 0);
    CHECK(c == e && d == f);
    // The same however the blocks are cut, a setting given between them (a MOD's tick need not be a block's).
    auto p = involution(), q = involution();
    std::vector<float> g = l0, h = r0, m = l0, n = r0;
    std::uint32_t cut = 5;
    for (std::size_t at = 0; at < g.size(); at += 480) {
        const float v = 0.2f + 0.7f * static_cast<float>((at / 480) % 7) / 6.f;
        p->setParam(0, v), q->setParam(0, v), p->setParam(1, 1.f - v), q->setParam(1, 1.f - v);
        p->process(&g[at], &h[at], 480);
        std::size_t done = 0;
        while (done < 480) {
            cut = cut * 1103515245u + 12345u;
            std::size_t frames = 1 + (cut >> 16) % 97;
            if (done + frames > 480) frames = 480 - done;
            q->process(&m[at + done], &n[at + done], static_cast<int>(frames));
            done += frames;
        }
    }
    CHECK(g == m && h == n);
}


// ---- LEGION (the plan, "LEGION") --------------------------------------------------------------------------
namespace lgc = apotheca::shapetaker::legion;

static void testLegionRule() {
    using namespace legion;
    CHECK(kSettings == 17 && kSettingRoom >= kSettings && Level == 16 && Oversample == 11 && Start == 9);
    for (int id = 0; id < kSettings; ++id) {
        CHECK(settingMin(id) <= settingUsual(id) && settingUsual(id) <= settingMax(id));
        CHECK(settingHeld(id, -1000) == settingMin(id) && settingHeld(id, 1000) == settingMax(id));
    }
    // The module's own usual values (DETUNE 62%, MIX 55%, WIDTH 80%, HIGHPASS on) and rate, OVERSAMPLE 1X; 2X the most
    // (the handheld's cut, 2026-12-14), and six keys.
    CHECK(settingUsual(Detune) == 62 && settingUsual(Mix) == 55 && settingUsual(Width) == 80 && settingUsual(Highpass) == 1);
    CHECK(settingUsual(Coupling) == 0 && settingMin(Coupling) == -100 && settingUsual(Oversample) == 0 && settingMax(Oversample) == 1);
    CHECK(oversampleOf(0) == 1 && oversampleOf(1) == 2 && oversampleOf(3) == 2 && oversampleOctaves(2) == 1 && kKeys == 6);
    CHECK(std::strcmp(startName(kStartAlign), "ALIGN") == 0 && settingIsChoice(Start) && settingIsChoice(Lock) && !settingIsChoice(Detune));
    CHECK(macroSetting(MacroDetune) == Detune && macroSetting(MacroFeedback) == Feedback && macroSetting(MacroRelease) == Release);
    CHECK(octavesOf(72, 0.f, 0.f) == 1.f && octavesOf(60, -1.f, 600.f) == -0.5f);
    CHECK(kC4Hz == lgc::kC4Hz);
    for (int i = 0; i < Legion::presetCount(); ++i) {
        const LegionPatch p = Legion::presetPatch(i);
        for (int id = 0; id < kSettings; ++id) CHECK(p.value[id] == settingHeld(id, p.value[id]));
        CHECK(Legion::presetName(i)[0] != 0 && Legion::presetCategory(i)[0] != 0);
    }
    const LegionPatch first = Legion::presetPatch(0);
    for (int id = 0; id < kSettings; ++id) CHECK(first.value[id] == settingUsual(id));
    // The readings, the module's own: DETUNE 62% about 28 cents (100%: 189), MIX 55% about -2.4 dB, DRIFT 100% 60 cents.
    CHECK(Legion::detuneCents(0) < 1.f && Legion::detuneCents(100) > Legion::detuneCents(62) && Legion::detuneCents(62) > Legion::detuneCents(30));
    CHECK(std::fabs(Legion::detuneCents(62) - 28.3f) < 0.1f && std::fabs(Legion::detuneCents(100) - 189.2f) < 0.1f);
    CHECK(std::fabs(Legion::mixDb(55) + 2.37f) < 0.01f && Legion::mixDb(100) > Legion::mixDb(55) && Legion::mixDb(0) < -25.f);
    CHECK(Legion::driftCents(0) == 0.f && Legion::driftCents(100) == 60.f);
    if (gMeasure) std::printf("LEGION reads: DETUNE 62 %.1f cents, 100 %.1f; MIX 55 %.2f dB, 100 %.2f\n", static_cast<double>(Legion::detuneCents(62)),
                              static_cast<double>(Legion::detuneCents(100)), static_cast<double>(Legion::mixDb(55)), static_cast<double>(Legion::mixDb(100)));
}

static std::unique_ptr<Legion> legionSynth(int preset = 0) {
    std::unique_ptr<Legion> s(new Legion);
    s->prepare(48000.f);
    s->selectPreset(preset);
    return s;
}

static void testLegionSilence() {
    auto s = legionSynth();
    std::vector<float> l, r;
    renderBlocks(*s, l, r, 4800, 0);
    CHECK(peakOf(l) == 0.f && peakOf(r) == 0.f && s->samplesRendered() == 0 && s->keysSounding() == 0);
    // And after a key has gone: exact zeros again, no work.
    s->setSetting(legion::Release, 0);
    s->noteOn(60, 1.f);
    renderBlocks(*s, l, r, 4800, 0);
    s->noteOff(60);
    renderBlocks(*s, l, r, 9600, 0);
    const long worked = s->samplesRendered();
    renderBlocks(*s, l, r, 4800, 0);
    CHECK(s->keysSounding() == 0 && peakOf(l) == 0.f && peakOf(r) == 0.f && s->samplesRendered() == worked);
    // At 2X the half-bands ring on a little after the last key (not cut off), then exact zeros.
    s->setSetting(legion::Oversample, 1);
    renderBlocks(*s, l, r, 960, 0);
    s->noteOn(60, 1.f);
    renderBlocks(*s, l, r, 4800, 0);
    s->noteOff(60);
    std::vector<float> one(1), two(1);
    int after = 0, ringing = 0;
    for (int i = 0; i < 9600; ++i) {
        s->render(one.data(), two.data(), 1);
        if (s->keysSounding() == 0) ringing += after < 32 && one[0] != 0.f, ++after;
    }
    CHECK(after > 0 && ringing > 8 && one[0] == 0.f);
}

// A key sounds at its pitch: one saw (DETUNE 0, MIX 0), and the seven locked (LOCK) at any DETUNE; OCTAVE and TUNE.
static void testLegionPitch() {
    for (int setup = 0; setup < 3; ++setup)
        for (int os = 0; os <= legion::kOversampleMost; ++os) {
            auto s = legionSynth();
            s->setSetting(legion::Oversample, os);
            if (setup == 0) s->setSetting(legion::Detune, 0), s->setSetting(legion::Mix, 0);
            if (setup == 1) s->setSetting(legion::Lock, 1);
            if (setup == 2) s->setSetting(legion::Detune, 0), s->setSetting(legion::Mix, 0), s->setSetting(legion::Octave, -1), s->setSetting(legion::Tune, 100);
            s->noteOn(setup == 2 ? 70 : 69, 1.f); // (setup 2: A#4 an octave down and a semitone up, B3: 70 - 12 + 1)
            std::vector<float> l, r;
            renderBlocks(*s, l, r, 48000, 0);
            const double want = setup == 2 ? 440.0 * std::pow(2.0, (59 - 69) / 12.0) : 440.0;
            const double hz = pitchOf(bandOf(l, want), 24000, 48000);
            CHECK(std::fabs(hz - want) < 0.5);
            CHECK(rmsOf(l, 4800) > 0.02 && rmsOf(r, 4800) > 0.02);
            if (gMeasure && os == 0) std::printf("LEGION setup %d reads %.3f Hz (want %.3f)\n", setup, hz, want);
        }
}

// The sound is the same however the block is cut: every preset, three keys, a macro moving, a key let go.
static void testLegionBlocks() {
    for (int preset = 0; preset < Legion::presetCount(); ++preset)
        for (int os = 0; os <= legion::kOversampleMost; ++os) {
            std::vector<float> l1, r1, l2, r2, l3, r3, l4, r4;
            auto a = legionSynth(preset), b = legionSynth(preset);
            for (Legion* s : {a.get(), b.get()}) {
                s->setSetting(legion::Oversample, os);
                s->noteSeed(11), s->noteOn(48, 0.9f), s->noteSeed(12), s->noteOn(55, 0.8f), s->noteSeed(13), s->noteOn(64, 1.f);
                s->setMacro(legion::MacroDetune, 0.8f), s->setMacro(legion::MacroCoupling, 0.7f);
            }
            renderBlocks(*a, l1, r1, 12000, 0);
            renderBlocks(*b, l2, r2, 12000, 4242);
            for (Legion* s : {a.get(), b.get()}) s->noteOff(55), s->setMacro(legion::MacroFeedback, 0.9f), s->noteSeed(14), s->noteOn(55, 1.f);
            renderBlocks(*a, l3, r3, 12000, 99);
            renderBlocks(*b, l4, r4, 12000, 0);
            CHECK(l1 == l2 && r1 == r2 && l3 == l4 && r3 == r4);
        }
}

static void testLegionKeys() {
    using namespace legion;
    auto s = legionSynth();
    s->setSetting(Release, 10);
    std::vector<float> l(256), r(256);
    for (int k = 0; k < kKeys; ++k) s->noteOn(48 + k, 1.f);
    s->render(l.data(), r.data(), 256);
    CHECK(s->keysSounding() == kKeys);
    s->noteOff(51);     // let go: it is the one a seventh steals, not the oldest held
    s->noteOn(80, 1.f); // a seventh steals, after a 5 ms fade
    CHECK(s->sounding(80) && s->sounding(48) && !s->sounding(51));
    s->noteOff(80); // let go while its slot was still fading: it starts let go, and ends at once
    s->render(l.data(), r.data(), 256);
    CHECK(s->keysSounding() == kKeys - 1 && !s->sounding(80) && s->sounding(48));
    s->noteOn(91, 1.f); // the free slot
    s->noteOn(90, 1.f); // all held: the oldest is stolen
    CHECK(s->sounding(91) && s->sounding(90) && !s->sounding(48));
    for (int k = 0; k < 100; ++k) s->noteOff(k);
    for (int i = 0; i < 48000 / 256 * 2; ++i) s->render(l.data(), r.data(), 256);
    CHECK(s->keysSounding() == 0);
    // allNotesOff: every key gone in 5 ms.
    s->noteOn(60, 1.f), s->noteOn(67, 1.f);
    s->render(l.data(), r.data(), 256);
    s->allNotesOff();
    s->render(l.data(), r.data(), 256); // 5.3 ms
    CHECK(s->keysSounding() == 0);
    // stopNotes: let go, the RELEASE rings on.
    s->setSetting(Release, 60);
    s->noteOn(60, 1.f);
    s->render(l.data(), r.data(), 256);
    s->stopNotes();
    s->render(l.data(), r.data(), 256);
    CHECK(s->keysSounding() == 1 && rmsOf(l) > 0.005);
    // A key struck again while it sounds keeps its slot.
    s->noteOn(60, 1.f);
    CHECK(s->keysSounding() == 1);
}

// THE DICE (a new roll goes through takeSeed): the saws' places come from the strike's seed. The same seed is the
// same sound to the bit; another seed another; a key with no seed rolls from its count, so two fresh synths
// played by hand agree, and a second strike differs from the first.
static void testLegionSeeds() {
    const auto play = [](std::uint32_t seed, bool given) {
        auto s = legionSynth();
        s->setSetting(legion::Oversample, 0);
        if (given) s->noteSeed(seed);
        s->noteOn(57, 1.f);
        std::vector<float> l, r;
        renderBlocks(*s, l, r, 4800, 0);
        return l;
    };
    CHECK(play(5, true) == play(5, true) && play(5, true) != play(6, true) && play(0, false) == play(0, false));
    auto s = legionSynth();
    std::vector<float> l1, r1, l2, r2;
    s->setSetting(legion::Release, 0);
    s->noteOn(57, 1.f);
    renderBlocks(*s, l1, r1, 4800, 0);
    s->noteOff(57);
    renderBlocks(*s, l2, r2, 9600, 0);
    s->noteOn(57, 1.f);
    renderBlocks(*s, l2, r2, 4800, 0);
    CHECK(s->keysSounding() == 1 && l1 != l2); // the second key, on a fresh slot, rolled again
    // START: FREE lets a key struck again run on; SCATTER and ALIGN move its saws (each a different sound after).
    std::vector<float> outs[3];
    for (int start = 0; start < 3; ++start) {
        auto k = legionSynth();
        k->setSetting(legion::Start, start);
        k->noteSeed(3), k->noteOn(57, 1.f);
        std::vector<float> l, r;
        renderBlocks(*k, l, r, 4800, 0);
        k->noteSeed(4), k->noteOn(57, 1.f);
        renderBlocks(*k, outs[start], r, 4800, 0);
    }
    CHECK(outs[0] != outs[1] && outs[0] != outs[2] && outs[1] != outs[2]);
    // ALIGN on a fresh slot: all seven start at zero, whatever the roll (DRIFT 0: nothing else rolled is heard).
    const auto aligned = [](std::uint32_t seed, int start) {
        auto k = legionSynth();
        k->setSetting(legion::Start, start), k->setSetting(legion::Oversample, 0);
        k->noteSeed(seed), k->noteOn(57, 1.f);
        std::vector<float> l, r;
        renderBlocks(*k, l, r, 2400, 0);
        return l;
    };
    // (The first sample is the module's: half the old saw's value, half the new; the highpass carries that a
    // little while, so the two are compared once it has gone.)
    const auto apart = [](const std::vector<float>& a, const std::vector<float>& b) {
        double worst = 0.0;
        for (std::size_t i = 1200; i < a.size(); ++i) worst = std::max(worst, std::fabs(static_cast<double>(a[i]) - b[i]));
        return worst;
    };
    const double alignedApart = apart(aligned(1, legion::kStartAlign), aligned(2, legion::kStartAlign));
    const double freeApart = apart(aligned(1, legion::kStartFree), aligned(2, legion::kStartFree));
    if (gMeasure) std::printf("LEGION two rolls apart: ALIGN %.3g, FREE %.3g\n", alignedApart, freeApart);
    CHECK(alignedApart < 1e-4 && freeApart > 1e-2);
    // A seed is for one strike: the next key with none rolls from its count.
    {
        auto a = legionSynth(), b = legionSynth();
        std::vector<float> la, ra, lb, rb;
        a->noteSeed(5), a->noteOn(57, 1.f), a->noteOn(64, 1.f);
        b->noteSeed(5), b->noteOn(57, 1.f), b->noteSeed(5), b->noteOn(64, 1.f);
        renderBlocks(*a, la, ra, 2400, 0);
        renderBlocks(*b, lb, rb, 2400, 0);
        CHECK(la != lb);
    }
    // allNotesOff starts the count again: a key played by hand after it is a fresh synth's first.
    {
        auto a = legionSynth(), b = legionSynth();
        std::vector<float> la, ra, lb, rb;
        a->noteOn(50, 1.f), a->noteOn(52, 1.f);
        renderBlocks(*a, la, ra, 960, 0);
        a->allNotesOff();
        renderBlocks(*a, la, ra, 9600, 0);
        CHECK(a->keysSounding() == 0);
        a->noteOn(57, 1.f), b->noteOn(57, 1.f);
        renderBlocks(*a, la, ra, 2400, 0);
        renderBlocks(*b, lb, rb, 2400, 0);
        CHECK(la == lb);
    }
}

// A macro at 0.5 is the patch to the bit; turned, it moves the sound; NaN is ignored.
static void testLegionMacros() {
    auto a = legionSynth(), b = legionSynth();
    for (int m = 0; m < legion::kMacros; ++m) b->setMacro(m, 0.5f);
    a->noteOn(57, 1.f), b->noteOn(57, 1.f);
    std::vector<float> l1, r1, l2, r2;
    renderBlocks(*a, l1, r1, 9600, 0);
    renderBlocks(*b, l2, r2, 9600, 0);
    CHECK(l1 == l2 && r1 == r2);
    for (int m = 0; m < legion::kMacros - 2; ++m) {
        auto c = legionSynth(), d = legionSynth();
        c->noteOn(57, 1.f), d->noteOn(57, 1.f);
        d->setMacro(m, m == legion::MacroDetune ? 0.1f : 0.9f);
        renderBlocks(*c, l1, r1, 9600, 0);
        renderBlocks(*d, l2, r2, 9600, 0);
        CHECK(l1 != l2 || r1 != r2);
        // and it has got there: the setting it moves reads the bent value
        const int id = legion::macroSetting(m);
        const float want = legion::macroBent(static_cast<float>(legion::settingUsual(id)), m == legion::MacroDetune ? 0.1f : 0.9f,
                                             static_cast<float>(legion::settingMin(id)), static_cast<float>(legion::settingMax(id)));
        CHECK(std::fabs(d->settingNow(id) - want) < 0.01f);
    }
    b->setMacro(0, std::nanf("")); // ignored
    renderBlocks(*b, l2, r2, 4800, 0);
    bool finite = true;
    for (float v : l2) finite = finite && std::isfinite(v);
    CHECK(finite);
}

// A macro's new value comes in a straight line over 512 samples, and a setting slides over about 10 ms.
static void testLegionKnobsSlide() {
    auto s = legionSynth();
    s->noteOn(57, 1.f);
    std::vector<float> l(64), r(64);
    s->render(l.data(), r.data(), 64);
    s->setMacro(legion::MacroMix, 1.f);
    s->render(l.data(), r.data(), 64);
    const float early = s->macroNow(legion::MacroMix);
    CHECK(early > 0.5f && early < 0.6f);
    for (int i = 0; i < 7; ++i) s->render(l.data(), r.data(), 64);
    CHECK(s->macroNow(legion::MacroMix) == 1.f);
    s->setSetting(legion::Width, 0), s->setSetting(legion::Tune, 60), s->setSetting(legion::Octave, 1);
    s->render(l.data(), r.data(), 64);
    CHECK(s->settingNow(legion::Width) > 30.f && s->settingNow(legion::Width) < 80.f);
    CHECK(s->settingNow(legion::Tune) > 10.f && s->settingNow(legion::Tune) < 50.f && s->settingNow(legion::Octave) == 1.f); // (OCTAVE a step)
    for (int i = 0; i < 40; ++i) s->render(l.data(), r.data(), 64);
    CHECK(s->settingNow(legion::Width) < 0.5f);
}

// GLIDE: the pitch slides from the key before to the key, in the time given.
static void testLegionGlide() {
    auto s = legionSynth();
    s->setSetting(legion::Detune, 0), s->setSetting(legion::Mix, 0);
    s->noteOnFrom(69, 1.f, 57, 0.1f);
    std::vector<float> l, r;
    renderBlocks(*s, l, r, 48000, 0);
    const double end = pitchOf(bandOf(l, 440.0), 24000, 48000);
    CHECK(std::fabs(end - 440.0) < 0.5);
    std::vector<float> early(l.begin(), l.begin() + 2400);
    const double start = pitchOf(bandOf(early, 240.0), 200, 2200);
    CHECK(start < 300.0 && start > 200.0); // still near A3 in its first 50 ms, on its way up
}

// LEVEL: -6 dB is half the sound (the same seed, the same saws).
static void testLegionLevelSetting() {
    auto a = legionSynth(), b = legionSynth();
    b->setSetting(legion::Level, -6);
    std::vector<float> la, ra, lb, rb;
    renderBlocks(*b, lb, rb, 960, 0);
    renderBlocks(*a, la, ra, 960, 0);
    a->noteSeed(9), a->noteOn(57, 1.f), b->noteSeed(9), b->noteOn(57, 1.f);
    renderBlocks(*a, la, ra, 4800, 0);
    renderBlocks(*b, lb, rb, 4800, 0);
    CHECK(std::fabs(rmsOf(lb) / rmsOf(la) - std::pow(10.0, -6.0 / 20.0)) < 1e-4);
}

// A ninth key steals the oldest: if it has sounded, it fades in 5 ms first; if it was struck this very moment
// (nothing out yet), the new key takes its slot at once. Against the same keys on a synth with room (the sum's
// order apart, the same).
static void testLegionStealFade() {
    for (int fresh = 0; fresh < 2; ++fresh) {
        auto a = legionSynth(), b = legionSynth();
        for (Legion* s : {a.get(), b.get()}) s->setSetting(legion::Oversample, 0), s->setSetting(legion::Attack, 0);
        std::vector<float> la, ra, lb, rb, l2, r2;
        for (int k = 0; k < legion::kKeys; ++k) a->noteSeed(100 + k), a->noteOn(48 + k, 1.f);
        for (int k = 1; k < legion::kKeys; ++k) b->noteSeed(100 + k), b->noteOn(48 + k, 1.f);
        if (!fresh) renderBlocks(*a, la, ra, 2400, 0), renderBlocks(*b, lb, rb, 2400, 0);
        a->noteSeed(7), a->noteOn(70, 1.f);
        if (fresh) b->noteSeed(7), b->noteOn(70, 1.f);
        renderBlocks(*a, la, ra, 2400, 0);
        renderBlocks(*b, lb, rb, 2400, 0);
        if (fresh) {
            double worst = 0.0;
            for (std::size_t i = 0; i < la.size(); ++i) worst = std::max(worst, std::fabs(static_cast<double>(la[i]) - lb[i]));
            CHECK(worst < 1e-5); // (the ninth at once, nothing of 48)
        } else {
            // The stolen key fades: what A has more than B in the first 5 ms is that key alone (C), going down in a
            // line to nothing: about 0.9 of it in the first 48 samples, 0.1 in the last 48.
            auto c = legionSynth();
            c->setSetting(legion::Oversample, 0), c->setSetting(legion::Attack, 0);
            c->noteSeed(100), c->noteOn(48, 1.f);
            std::vector<float> lc, rc;
            renderBlocks(*c, lc, rc, 2400, 0);
            renderBlocks(*c, lc, rc, 2400, 0);
            const auto share = [&](std::size_t from, std::size_t to) {
                double dc = 0.0, cc = 0.0;
                for (std::size_t i = from; i < to; ++i) dc += (static_cast<double>(la[i]) - lb[i]) * lc[i], cc += static_cast<double>(lc[i]) * lc[i];
                return dc / (cc + 1e-30);
            };
            const double first = share(0, 48), last = share(192, 240);
            if (gMeasure) std::printf("LEGION a stolen key: %.3f of it at first, %.3f at the end of its fade\n", first, last);
            CHECK(std::fabs(first - 0.9) < 0.06 && std::fabs(last - 0.1) < 0.06); // (weighted by the saws inside each window)
        }
    }
}

static void testLegionNoAllocation() {
    auto s = legionSynth(8);
    s->setSetting(legion::Oversample, legion::kOversampleMost);
    std::vector<float> l(512), r(512);
    const long before = gNews;
    for (int i = 0; i < 40; ++i) {
        s->noteSeed(static_cast<std::uint32_t>(i));
        s->noteOn(40 + i % 30, 1.f);
        s->render(l.data(), r.data(), 512);
        if (i % 3 == 0) s->noteOff(40 + i % 30);
        s->setMacro(i % 8, 0.1f * static_cast<float>(i % 10));
        s->setSetting(legion::Oversample, i % 2);
        s->setSetting(legion::Start, i % 3);
    }
    s->allNotesOff();
    s->render(l.data(), r.data(), 512);
    CHECK(gNews == before);
}

static void testLegionEngine() {
    std::unique_ptr<Engine> engine(new Engine);
    engine->prepare(48000.f);
    CHECK(engine->addSynthTrack(1, SynthKind::Legion));
    std::vector<float> lr(512);
    engine->render(lr.data(), 256);
    Command c;
    c.type = Command::NoteOn;
    c.track = 1;
    c.a = 60;
    c.value = 1.f;
    CHECK(engine->send(c));
    double energy = 0.0;
    for (int i = 0; i < 40; ++i) {
        engine->render(lr.data(), 256);
        energy += rmsOf(lr);
    }
    CHECK(energy > 0.1);
}

// The level: every key at velocity 1, on a track at its usual LEVEL, stays under the master's soft ceiling (it
// bends from 0.8) in every preset, struck together (ALIGN's presets start all the saws in step: the loudest). Eight
// notes, as when LEGION had eight keys: six sound, the first two struck are stolen.
static void testLegionLevel() {
    const int chords[2][8] = {{36, 43, 48, 52, 55, 60, 64, 67}, {24, 36, 48, 60, 72, 84, 96, 108}};
    float loudest = 0.f;
    int loudestPreset = 0;
    for (int preset = 0; preset < Legion::presetCount(); ++preset)
        for (const auto& chord : chords) {
            std::unique_ptr<Engine> engine(new Engine);
            engine->prepare(48000.f);
            CHECK(engine->addSynthTrack(1, SynthKind::Legion));
            Command c;
            c.type = Command::SelectPreset, c.track = 1, c.a = preset;
            CHECK(engine->send(c));
            std::vector<float> lr(512);
            engine->render(lr.data(), 256);
            for (int note : chord) {
                c.type = Command::NoteOn, c.track = 1, c.a = note, c.value = 1.f;
                CHECK(engine->send(c));
            }
            for (int i = 0; i < 188; ++i) { // 1 s
                engine->render(lr.data(), 256);
                for (float v : lr) if (std::fabs(v) > loudest) loudest = std::fabs(v), loudestPreset = preset;
            }
        }
    if (gMeasure) std::printf("LEGION every key through the engine, every preset (the loudest: %s): loudest", Legion::presetName(loudestPreset));
    if (gMeasure) std::printf(" %.3f (the ceiling bends from 0.8)\n", loudest);
    CHECK(loudest < 0.8f);
    CHECK(loudest > 0.4f); // (not made quieter than the need)
}

// 1X IS THE MODULE, BUT FOR THE DC BLOCKER: a key at 1X, ATTACK 0 and SUSTAIN 100, is the module's voice (the
// owner's code, the same seed) through the port's DC blocker (kDcBlockHz, owner 2026-12-04), times the envelope's
// level and kOutputGain, sample for sample (tools/shapetaker_compare/legion.sh: EQUAL to the module's own source
// with that blocker). Held here against the core, once the envelope is at its top. Setup 4 is FEEDBACK 100 with
// HIGHPASS off, where the blocker has the most to do.
static void testLegion1XIsTheCore() {
    for (int setup = 0; setup < 5; ++setup) {
        auto s = legionSynth();
        using namespace legion;
        s->setSetting(Oversample, 0), s->setSetting(Attack, 0), s->setSetting(Sustain, 100);
        lgc::VoiceInput in;
        in.detune = 0.62f, in.mix = 0.55f, in.width = 0.8f;
        if (setup == 1) s->setSetting(Drift, 70), in.drift = 0.7f;
        if (setup == 2) s->setSetting(Coupling, 40), s->setSetting(Feedback, 30), in.coupling = 0.4f, in.feedback = 0.3f;
        if (setup == 3) s->setSetting(Lock, 1), s->setSetting(Highpass, 0), in.lock = true;
        if (setup == 4) s->setSetting(Feedback, 100), s->setSetting(Highpass, 0), in.feedback = 1.f;
        const std::uint32_t seed = 0xBEEF + static_cast<std::uint32_t>(setup);
        std::vector<float> l, r;
        renderBlocks(*s, l, r, 9600, 0); // (the settings slid in, in silence: 0.2 s)
        s->noteSeed(seed), s->noteOn(57, 1.f);
        renderBlocks(*s, l, r, 9600, 0);
        std::unique_ptr<lgc::DetuneTable> table(new lgc::DetuneTable);
        lgc::EngineSettings es;
        es.sampleRate = 48000.f, es.sampleTime = 1.f / 48000.f, es.highpass = setup < 3;
        std::unique_ptr<lgc::Voice> v(new lgc::Voice);
        v->reset(seed);
        in.pitchHz = lgc::kC4Hz * std::pow(2.f, octavesOf(57, 0.f, 0.f));
        const float coeff = dcBlockCoeff(48000.f);
        float inL = 0.f, outL = 0.f, inR = 0.f, outR = 0.f;
        double worst = 0.0;
        for (std::size_t i = 0; i < l.size(); ++i) {
            const auto out = v->process(in, es, *table);
            const float bl = apotheca::shapetaker::processDCBlock(out.left, inL, outL, coeff);
            const float br = apotheca::shapetaker::processDCBlock(out.right, inR, outR, coeff);
            if (i < 4800) continue; // (the envelope at its top by then)
            worst = std::max(worst, std::fabs(static_cast<double>(l[i]) - static_cast<double>(bl) * kOutputGain));
            worst = std::max(worst, std::fabs(static_cast<double>(r[i]) - static_cast<double>(br) * kOutputGain));
        }
        if (gMeasure) std::printf("LEGION 1X against the core, setup %d: worst %.3g\n", setup, worst);
        CHECK(worst < 1e-6);
    }
}

// THE DC BLOCKER (owner, 2026-12-04). FEEDBACK 100 with HIGHPASS off leaves DC in the module's own voice (-33 dBFS
// here, -31 in the plan's measure); the port's blocker takes it out at every OVERSAMPLE: the mean of one key held
// (C2 and C4, seconds 1 to 3) stays under -50 dBFS (measured -61 to -79: what is left is the 2 s window cutting
// the wave, not DC), and from 0.3 s to 1.3 s under -50 too (the blocker settles in the same time at every rate:
// its coefficient is the working rate's). And it leaves the bass: one saw's fundamental at 30.9 Hz and 49 Hz is
// within 0.05 dB of the module's voice with no blocker (measured -0.02 and -0.01), at every OVERSAMPLE.
static double toneAt(const std::vector<float>& x, std::size_t from, std::size_t n, double hz) {
    double re = 0.0, im = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * std::cos(6.283185307179586 * static_cast<double>(i) / static_cast<double>(n));
        const double a = 6.283185307179586 * hz * static_cast<double>(from + i) / 48000.0;
        re += w * x[from + i] * std::cos(a), im += w * x[from + i] * std::sin(a);
    }
    return std::sqrt(re * re + im * im);
}
static void testLegionDcBlocked() {
    double worstHeld = -999.0, worstEarly = -999.0, worstTone = 0.0;
    for (int os = 0; os <= legion::kOversampleMost; ++os) {
        for (int note : {36, 60}) {
            auto s = legionSynth();
            s->setSetting(legion::Oversample, os), s->setSetting(legion::Feedback, 100), s->setSetting(legion::Highpass, 0);
            s->setSetting(legion::Attack, 0), s->setSetting(legion::Sustain, 100);
            s->noteSeed(7), s->noteOn(note, 1.f);
            std::vector<float> l, r;
            renderBlocks(*s, l, r, 48000 * 3, 0);
            const auto meanDb = [&](std::size_t a, std::size_t b) {
                double m = 0.0;
                for (std::size_t i = a; i < b; ++i) m += l[i] + r[i];
                return 20.0 * std::log10(std::fabs(m) / (2.0 * static_cast<double>(b - a)) + 1e-12);
            };
            worstHeld = std::max(worstHeld, meanDb(48000, 48000 * 3));
            worstEarly = std::max(worstEarly, meanDb(14400, 14400 + 48000));
        }
        // The low end: one saw (DETUNE 0, MIX 0), no highpass, no feedback, against the module's voice unblocked.
        for (int note : {23, 31}) {
            auto s = legionSynth();
            s->setSetting(legion::Oversample, os), s->setSetting(legion::Highpass, 0), s->setSetting(legion::Detune, 0), s->setSetting(legion::Mix, 0);
            s->setSetting(legion::Attack, 0), s->setSetting(legion::Sustain, 100);
            std::vector<float> l, r;
            renderBlocks(*s, l, r, 9600, 0); // (the settings slid in, in silence)
            s->noteSeed(9), s->noteOn(note, 1.f);
            renderBlocks(*s, l, r, 48000 * 4, 0);
            std::unique_ptr<lgc::DetuneTable> table(new lgc::DetuneTable);
            lgc::EngineSettings es;
            es.sampleRate = 48000.f, es.sampleTime = 1.f / 48000.f, es.highpass = false;
            std::unique_ptr<lgc::Voice> v(new lgc::Voice);
            v->reset(9);
            lgc::VoiceInput in;
            in.detune = 0.f, in.mix = 0.f, in.width = 0.8f;
            in.pitchHz = lgc::kC4Hz * std::pow(2.f, legion::octavesOf(note, 0.f, 0.f));
            std::vector<float> m(l.size());
            for (float& x : m) x = v->process(in, es, *table).left * legion::kOutputGain;
            const double hz = static_cast<double>(in.pitchHz);
            const double db = 20.0 * std::log10(toneAt(l, 48000, 48000 * 3, hz) / toneAt(m, 48000, 48000 * 3, hz));
            if (gMeasure) std::printf("LEGION %dX, %.1f Hz: %+.4f dB against the module unblocked\n", 1 << os, hz, db);
            worstTone = std::max(worstTone, std::fabs(db));
        }
    }
    if (gMeasure)
        std::printf("LEGION DC, FEEDBACK 100 HIGHPASS off: held %.1f dBFS, 0.3 to 1.3 s %.1f; low end within %.3f dB\n", worstHeld,
                    worstEarly, worstTone);
    CHECK(worstHeld < -50.0 && worstEarly < -50.0);
    CHECK(worstTone < 0.05);
}

// A key on a slot that had gone quiet starts as fresh as on a new synth, its DC blocker too: the same to the bit as
// a synth that was silent all that time (FEEDBACK 100, HIGHPASS off: the blocker full of the old key's offset). A key
// struck again on its own slot keeps it.
static void testLegionFreshSlot() {
    auto a = legionSynth(), b = legionSynth();
    for (Legion* s : {a.get(), b.get()})
        s->setSetting(legion::Oversample, 0), s->setSetting(legion::Feedback, 100), s->setSetting(legion::Highpass, 0), s->setSetting(legion::Release, 0);
    std::vector<float> la, ra, lb, rb;
    a->noteSeed(3), a->noteOn(57, 1.f);
    renderBlocks(*a, la, ra, 24000, 0), renderBlocks(*b, lb, rb, 24000, 0);
    a->noteOff(57);
    renderBlocks(*a, la, ra, 9600, 0), renderBlocks(*b, lb, rb, 9600, 0);
    CHECK(a->keysSounding() == 0);
    a->noteSeed(4), a->noteOn(64, 1.f), b->noteSeed(4), b->noteOn(64, 1.f);
    renderBlocks(*a, la, ra, 9600, 0), renderBlocks(*b, lb, rb, 9600, 0);
    CHECK(la == lb && ra == rb);
    // And a key struck again on its own slot (START FREE: its saws run on) keeps its blocker, as it keeps its saws:
    // the same to the bit as the key left alone (ATTACK 0, SUSTAIN 100: the envelope stays at its top). Emptied, it
    // would let the offset through again for 80 ms.
    for (Legion* s : {a.get(), b.get()}) s->setSetting(legion::Start, legion::kStartFree), s->setSetting(legion::Attack, 0), s->setSetting(legion::Sustain, 100);
    renderBlocks(*a, la, ra, 9600, 0), renderBlocks(*b, lb, rb, 9600, 0);
    a->noteSeed(5), a->noteOn(64, 1.f);
    renderBlocks(*a, la, ra, 9600, 0), renderBlocks(*b, lb, rb, 9600, 0);
    CHECK(a->keysSounding() == 1 && la == lb && ra == rb);
}

// OVERSAMPLE: one saw at C6 (HIGHPASS off: nothing but the saw) aliases less at 2X; and the tone of the
// harmonics is the module's (Top): every harmonic below 16 kHz within 0.5 dB of 1X's. (4X and 8X were cut for the
// handheld, 2026-12-14; anything above 2X is held to 2X.)
static void testLegionOversample() {
    double alias[3] = {}, worstTone = 0.0;
    std::vector<double> ones;
    for (int os = 0; os < 3; ++os) {
        auto s = legionSynth();
        s->setSetting(legion::Oversample, os), s->setSetting(legion::Detune, 0), s->setSetting(legion::Mix, 0), s->setSetting(legion::Highpass, 0);
        s->setSetting(legion::Attack, 0);
        s->noteSeed(1), s->noteOn(84, 1.f);
        std::vector<float> l, r;
        renderBlocks(*s, l, r, 9600 + 32768, 0);
        std::vector<float> tl(l.begin() + 9600, l.end()), tr(r.begin() + 9600, r.end());
        const double hz = legion::kC4Hz * 4.0;
        alias[os] = aliasDb(tl, tr, hz);
        const std::vector<double> size = spectrumOf(tl.data(), 32768);
        std::vector<double> parts;
        for (int k = 1; k * hz < 16000.0; ++k) {
            const std::size_t at = static_cast<std::size_t>(std::floor(k * hz / (48000.0 / 32768.0) + 0.5));
            double e = 0.0;
            for (std::size_t i = at - 8; i <= at + 8; ++i) e += size[i] * size[i];
            parts.push_back(e);
        }
        if (os == 0) ones = parts;
        else
            for (std::size_t k = 0; k < parts.size(); ++k) worstTone = std::max(worstTone, std::fabs(10.0 * std::log10(parts[k] / ones[k])));
    }
    if (gMeasure) std::printf("LEGION one saw at C6, alias: 1X %.1f, 2X %.1f dB; tone against 1X within %.2f dB\n", alias[0], alias[1], worstTone);
    CHECK(alias[1] < alias[0] - 15.0 && alias[2] == alias[1]); // (asked for 4X: 2X, the same to the bit)
    CHECK(worstTone < 0.5);
}

static void testLegionSum() {
    auto s = legionSynth(4);
    s->noteSeed(21), s->noteOn(45, 0.9f), s->noteSeed(22), s->noteOn(52, 0.7f), s->noteSeed(23), s->noteOn(61, 1.f);
    std::vector<float> l, r;
    renderBlocks(*s, l, r, 48000, 77);
    s->noteOff(52);
    s->setMacro(legion::MacroFeedback, 0.8f);
    std::vector<float> l2, r2;
    renderBlocks(*s, l2, r2, 24000, 0);
    Sum sum;
    sum.add(l), sum.add(r), sum.add(l2), sum.add(r2);
    static const std::uint64_t kSum = 0xac9b7c387287643dull; // --print (remade 2026-12-14: OVERSAMPLE 1X as it comes, for the handheld)
    if (gPrint) std::printf("LEGION sum 0x%016llxull  rms %.6f\n", static_cast<unsigned long long>(sum.h), rmsOf(l));
    else if (sameMaths()) CHECK(sum.h == kSum);
    else std::printf("(another maths library: LEGION's sum not compared)\n");
}

// ---- TORSION (the plan, "TORSION") ------------------------------------------------------------------------
namespace trc = apotheca::shapetaker::torsion;

static void testTorsionRule() {
    using namespace torsion;
    CHECK(kSettings == 37 && kSettingRoom >= kSettings && Level == 36 && Oversample == 35 && Depth == 8 && Stage1 == 16 && Rate1 == 25);
    for (int id = 0; id < kSettings; ++id) {
        CHECK(settingMin(id) <= settingUsual(id) && settingUsual(id) <= settingMax(id));
        CHECK(settingHeld(id, -1000) == settingMin(id) && settingHeld(id, 1000) == settingMax(id));
    }
    // The module's own usual values: line B 1:1, SYMMETRY 50%, the contour 100 100 50 50 0 0 on stage 6, FEEDBACK
    // CLASSIC, VINTAGE on, 4X.
    CHECK(settingUsual(Ratio) == 1 && settingUsual(Symmetry) == 50 && settingUsual(Stage1) == 100 && settingUsual(Stage3) == 50);
    CHECK(settingUsual(Stage5) == 0 && settingUsual(SustainStage) == 6 && settingUsual(EndStage) == 6 && settingUsual(FeedbackFrom) == 1);
    CHECK(settingUsual(Vintage) == 1 && settingUsual(Oversample) == 2 && oversampleOf(2) == 4 && oversampleOf(0) == 1 && settingUsual(Level) == 0);
    CHECK(settingMin(Time) == -100 && settingMin(Rate6) == -100 && settingMax(Sub) == 200 && settingMin(SustainStage) == 1);
    CHECK(settingIsChoice(ShapeA) && settingIsChoice(Phase) && settingIsChoice(EndStage) && !settingIsChoice(Depth) && !settingIsChoice(Rate3) && !settingIsChoice(Level));
    CHECK(std::strcmp(shapeName(kSawPulse), "SAW PULSE") == 0 && std::strcmp(ratioName(4), "3:1") == 0 && std::strcmp(syncName(kSyncBA), "B > A") == 0);
    CHECK(std::strcmp(interactionName(kRingMod), "RING MOD") == 0 && std::strcmp(relationName(kBOnly), "B ONLY") == 0);
    CHECK(macroSetting(MacroDepth) == Depth && macroSetting(MacroTime) == Time && macroSetting(MacroStage3) == Stage3 && macroSetting(MacroRate1) == Rate1);
    for (int m = 0; m < kMacros; ++m) CHECK(!settingIsChoice(macroSetting(m)));
    CHECK(octavesOf(72, 0.f) == 1.f && octavesOf(60, -600.f) == -0.5f);
    CHECK(gateVoltsOf(1.f) == 10.f && gateVoltsOf(0.5f) == 5.f && gateVoltsOf(0.01f) == 1.f);
    CHECK(detuneCents(100) == 20.f && std::fabs(timeTimes(100) - 4.f) < 1e-5f && std::fabs(rateTimes(-100) - 0.125f) < 1e-6f);
    CHECK(Torsion::presetCount() == 26);
    for (int i = 0; i < Torsion::presetCount(); ++i) {
        const TorsionPatch p = Torsion::presetPatch(i);
        for (int id = 0; id < kSettings; ++id) CHECK(p.value[id] == settingHeld(id, p.value[id]));
        CHECK(Torsion::presetName(i)[0] != 0 && Torsion::presetCategory(i)[0] != 0);
    }
    const TorsionPatch first = Torsion::presetPatch(0);
    for (int id = 0; id < kSettings; ++id) CHECK(first.value[id] == settingUsual(id));
    // The owner's first factory preset, as the module saved it (Wedge: COARSE -1, both lines SAW PULSE, A > B).
    const TorsionPatch wedge = Torsion::presetPatch(1);
    CHECK(std::strcmp(Torsion::presetName(1), "Wedge") == 0 && wedge.value[Octave] == -1 && wedge.value[ShapeA] == kSawPulse && wedge.value[Sync] == kSyncAB);
}

static std::unique_ptr<Torsion> torsionSynth(int preset = 0) {
    std::unique_ptr<Torsion> s(new Torsion);
    s->prepare(48000.f);
    s->selectPreset(preset);
    return s;
}
// A held tone: the contour held at stage 1 (100), VINTAGE off (no drift), TORSION 0: two sines at 1:1.
static void torsionHeldSine(Torsion& s) {
    s.setSetting(torsion::SustainStage, 1), s.setSetting(torsion::Vintage, 0);
}

static void testTorsionSilence() {
    auto s = torsionSynth();
    std::vector<float> l, r;
    renderBlocks(*s, l, r, 4800, 0);
    CHECK(peakOf(l) == 0.f && peakOf(r) == 0.f && s->samplesRendered() == 0 && s->keysSounding() == 0);
    // After a key has gone: exact zeros again, no work. (As it comes the contour falls to stage 6's 0 while held.)
    for (int os = 0; os < 3; ++os) {
        s->setSetting(torsion::Oversample, os);
        s->noteOn(60, 1.f);
        renderBlocks(*s, l, r, 4800, 0);
        CHECK(rmsOf(l) > 0.01);
        s->noteOff(60);
        renderBlocks(*s, l, r, 48000, 0);
        const long worked = s->samplesRendered();
        renderBlocks(*s, l, r, 4800, 0);
        CHECK(s->keysSounding() == 0 && peakOf(l) == 0.f && peakOf(r) == 0.f && s->samplesRendered() == worked);
    }
    // A key let go is not cut short: it is let go only after its release has gone silent and the tail has run.
    s->setSetting(torsion::SustainStage, 1);
    s->noteOn(60, 1.f);
    renderBlocks(*s, l, r, 4800, 0);
    s->noteOff(60);
    std::vector<float> one(1), two(1);
    int last = -1;
    for (int i = 0; i < 48000; ++i) {
        s->render(one.data(), two.data(), 1);
        if (one[0] != 0.f) last = i;
        if (s->keysSounding() == 0) break;
    }
    CHECK(s->keysSounding() == 0 && last > 480);
    if (gMeasure) std::printf("TORSION a key let go at stage 1: heard for %d samples after\n", last);
}

// A key sounds at its pitch (both sines at 1:1), at every OVERSAMPLE; OCTAVE and TUNE; line B's RATIO 2:1 alone.
static void testTorsionPitch() {
    for (int setup = 0; setup < 3; ++setup)
        for (int os = 0; os < 3; ++os) {
            auto s = torsionSynth();
            torsionHeldSine(*s);
            s->setSetting(torsion::Oversample, os);
            if (setup == 1) s->setSetting(torsion::Octave, -1), s->setSetting(torsion::Tune, 100);
            if (setup == 2) s->setSetting(torsion::Ratio, 3), s->setSetting(torsion::Relation, torsion::kBOnly);
            s->noteOn(setup == 1 ? 70 : 69, 1.f);
            std::vector<float> l, r;
            renderBlocks(*s, l, r, 48000, 0);
            const double want = setup == 1 ? 440.0 * std::pow(2.0, (59 - 69) / 12.0) : 440.0;
            const double hz = pitchOf(bandOf(l, want), 24000, 48000);
            CHECK(std::fabs(hz - want) < 0.5);
            if (setup == 2) CHECK(std::fabs(pitchOf(bandOf(l, 880.0), 24000, 48000) - 880.0) < 0.5);
            CHECK(rmsOf(l, 4800) > 0.02 && rmsOf(r, 4800) > 0.02);
            if (gMeasure && os == 0) std::printf("TORSION setup %d reads %.3f Hz (want %.3f)\n", setup, hz, want);
        }
}

// The sound is the same however the block is cut: every preset (its own OVERSAMPLE, VINTAGE and all), three keys,
// a macro moving, a key let go and struck again.
static void testTorsionBlocks() {
    for (int preset = 0; preset < Torsion::presetCount(); ++preset) {
        std::vector<float> l1, r1, l2, r2, l3, r3, l4, r4;
        auto a = torsionSynth(preset), b = torsionSynth(preset);
        for (Torsion* s : {a.get(), b.get()}) {
            s->noteSeed(11), s->noteOn(48, 0.9f), s->noteSeed(12), s->noteOn(55, 0.8f), s->noteSeed(13), s->noteOn(64, 1.f);
            s->setMacro(torsion::MacroDepth, 0.8f), s->setMacro(torsion::MacroFeedback, 0.7f);
        }
        renderBlocks(*a, l1, r1, 9600, 0);
        renderBlocks(*b, l2, r2, 9600, 4242);
        for (Torsion* s : {a.get(), b.get()}) s->noteOff(55), s->setMacro(torsion::MacroTime, 0.9f), s->noteSeed(14), s->noteOn(64, 1.f);
        renderBlocks(*a, l3, r3, 9600, 99);
        renderBlocks(*b, l4, r4, 9600, 0);
        CHECK(l1 == l2 && r1 == r2 && l3 == l4 && r3 == r4);
        CHECK(rmsOf(l1) > 1e-4);
    }
}

static void testTorsionKeys() {
    using namespace torsion;
    auto s = torsionSynth();
    std::vector<float> l(256), r(256);
    for (int k = 0; k < kKeys; ++k) s->noteOn(48 + k, 1.f);
    s->render(l.data(), r.data(), 256);
    CHECK(s->keysSounding() == kKeys);
    s->noteOff(55);     // let go: it is the one a ninth steals, not the oldest held
    s->noteOn(80, 1.f); // a ninth steals, after a 5 ms fade
    CHECK(s->sounding(80) && s->sounding(48) && !s->sounding(55));
    s->noteOff(80); // let go while its slot was still fading: it starts let go
    s->render(l.data(), r.data(), 256);
    CHECK(s->sounding(80) && s->contour(80) >= 0.f && s->sounding(48));
    s->noteOn(90, 1.f); // all held but 80 (let go, sounding): 80 is stolen
    CHECK(s->sounding(90) && !s->sounding(80) && s->sounding(48));
    s->noteOn(91, 1.f); // all held: the oldest is stolen
    CHECK(s->sounding(91) && !s->sounding(48));
    for (int k = 0; k < 128; ++k) s->noteOff(k);
    for (int i = 0; i < 48000 / 256 * 3; ++i) s->render(l.data(), r.data(), 256);
    CHECK(s->keysSounding() == 0);
    // allNotesOff: every key gone in 5 ms.
    s->noteOn(60, 1.f), s->noteOn(67, 1.f);
    s->render(l.data(), r.data(), 256);
    s->allNotesOff();
    s->render(l.data(), r.data(), 256); // 5.3 ms
    CHECK(s->keysSounding() == 0);
    // stopNotes: let go, the release rings on.
    s->setSetting(SustainStage, 1);
    s->noteOn(60, 1.f);
    s->render(l.data(), r.data(), 256);
    s->stopNotes();
    s->render(l.data(), r.data(), 256);
    CHECK(s->keysSounding() == 1 && rmsOf(l) > 0.005);
    // A key struck again while it sounds keeps its slot.
    s->noteOn(60, 1.f);
    CHECK(s->keysSounding() == 1);
}

// THE CONTOUR is the key's loudness: as it comes it rises to stage 1 and falls through 50 to stage 6's 0 while held;
// SUSTAIN STAGE holds it; a key struck again on its own slot starts it again (the module's STAGE TRIG).
static void testTorsionContour() {
    using namespace torsion;
    {
        auto s = torsionSynth();
        s->setSetting(Vintage, 0);
        s->noteOn(60, 1.f);
        std::vector<float> l, r;
        float top = 0.f;
        for (int i = 0; i < 20; ++i) renderBlocks(*s, l, r, 480, 0), top = std::max(top, s->contour(60));
        CHECK(top > 0.95f);
        renderBlocks(*s, l, r, 48000 * 2, 0);
        CHECK(s->keysSounding() == 1 && s->contour(60) < 1e-3f && rmsOf(l, 48000 * 2 - 4800) < 1e-4);
    }
    {
        auto s = torsionSynth();
        s->setSetting(Vintage, 0), s->setSetting(SustainStage, 3);
        s->noteOn(60, 1.f);
        std::vector<float> l, r;
        renderBlocks(*s, l, r, 48000, 0);
        const float held = s->contour(60);
        CHECK(std::fabs(held - 0.5f) < 0.01f);
        s->noteOn(60, 1.f); // struck again: up to stage 1 again
        float top = 0.f;
        for (int i = 0; i < 20; ++i) renderBlocks(*s, l, r, 240, 0), top = std::max(top, s->contour(60));
        CHECK(top > 0.9f && s->keysSounding() == 1);
        // Without the retrigger it stays.
        auto t = torsionSynth();
        t->setSetting(Vintage, 0), t->setSetting(SustainStage, 3);
        t->noteOn(60, 1.f);
        renderBlocks(*t, l, r, 48000, 0);
        float most = 0.f;
        for (int i = 0; i < 20; ++i) renderBlocks(*t, l, r, 240, 0), most = std::max(most, t->contour(60));
        CHECK(most < 0.52f);
    }
    // TIME: x4 slower, the contour's first fall takes longer.
    {
        float at[2];
        for (int slow = 0; slow < 2; ++slow) {
            auto s = torsionSynth();
            s->setSetting(Vintage, 0);
            if (slow) s->setSetting(Time, -100);
            s->noteOn(60, 1.f);
            std::vector<float> l, r;
            renderBlocks(*s, l, r, 24000, 0);
            at[slow] = s->contour(60);
        }
        CHECK(at[1] > at[0] + 0.2f);
    }
}

// THE DICE (a new roll goes through takeSeed): a fresh key's phases (PHASE FREE) and its vintage drift come from
// the strike's seed. The same seed, the same sound to the bit; another, another; PHASE RESET with VINTAGE off is the
// same whatever the seed.
static void testTorsionSeeds() {
    const auto play = [](std::uint32_t seed, bool given, int phase, int vintage) {
        auto s = torsionSynth();
        s->setSetting(torsion::Oversample, 0), s->setSetting(torsion::Phase, phase), s->setSetting(torsion::Vintage, vintage);
        s->setSetting(torsion::Ratio, 2), s->setSetting(torsion::Depth, 60);
        std::vector<float> l, r;
        renderBlocks(*s, l, r, 960, 0);
        if (given) s->noteSeed(seed);
        s->noteOn(57, 1.f);
        renderBlocks(*s, l, r, 4800, 0);
        return l;
    };
    CHECK(play(5, true, 0, 1) == play(5, true, 0, 1) && play(5, true, 0, 1) != play(6, true, 0, 1) && play(0, false, 0, 1) == play(0, false, 0, 1));
    CHECK(play(5, true, 0, 0) != play(6, true, 0, 0));  // FREE: the phases rolled
    CHECK(play(5, true, 1, 0) == play(6, true, 1, 0));  // RESET, no vintage: nothing rolled is heard
    CHECK(play(5, true, 1, 1) != play(6, true, 1, 1));  // RESET with vintage: the drift rolled
    // A seed is for one strike: the next key with none rolls from its count.
    {
        auto a = torsionSynth(), b = torsionSynth();
        std::vector<float> la, ra, lb, rb;
        a->noteSeed(5), a->noteOn(57, 1.f), a->noteOn(64, 1.f);
        b->noteSeed(5), b->noteOn(57, 1.f), b->noteSeed(5), b->noteOn(64, 1.f);
        renderBlocks(*a, la, ra, 2400, 0);
        renderBlocks(*b, lb, rb, 2400, 0);
        CHECK(la != lb);
    }
    // allNotesOff starts the count again (and the hiss): a key played by hand after it is a fresh synth's first.
    {
        auto a = torsionSynth(), b = torsionSynth();
        std::vector<float> la, ra, lb, rb;
        a->noteOn(50, 1.f), a->noteOn(52, 1.f);
        renderBlocks(*a, la, ra, 960, 0);
        a->allNotesOff();
        renderBlocks(*a, la, ra, 9600, 0);
        CHECK(a->keysSounding() == 0);
        a->noteOn(57, 1.f), b->noteOn(57, 1.f);
        renderBlocks(*a, la, ra, 2400, 0);
        renderBlocks(*b, lb, rb, 2400, 0);
        CHECK(la == lb);
    }
}

// A key on a slot that had gone quiet starts as fresh as on a new synth: the same to the bit as a synth that was
// silent all that time (FEEDBACK 100 and VINTAGE: the most left behind, the hiss included).
static void testTorsionFreshSlot() {
    auto a = torsionSynth(), b = torsionSynth();
    for (Torsion* s : {a.get(), b.get()}) s->setSetting(torsion::Feedback, 100), s->setSetting(torsion::Depth, 80);
    std::vector<float> la, ra, lb, rb;
    a->noteSeed(3), a->noteOn(57, 1.f);
    renderBlocks(*a, la, ra, 24000, 0), renderBlocks(*b, lb, rb, 24000, 0);
    a->noteOff(57);
    renderBlocks(*a, la, ra, 48000, 0), renderBlocks(*b, lb, rb, 48000, 0);
    CHECK(a->keysSounding() == 0);
    a->noteSeed(4), a->noteOn(64, 1.f), b->noteSeed(4), b->noteOn(64, 1.f);
    renderBlocks(*a, la, ra, 9600, 0), renderBlocks(*b, lb, rb, 9600, 0);
    CHECK(rmsOf(la) > 0.01 && la == lb && ra == rb);
}

// A macro at 0.5 is the patch to the bit; turned, it moves the sound and its setting gets there; NaN is ignored.
static void testTorsionMacros() {
    auto a = torsionSynth(), b = torsionSynth();
    for (int m = 0; m < torsion::kMacros; ++m) b->setMacro(m, 0.5f);
    a->noteOn(57, 1.f), b->noteOn(57, 1.f);
    std::vector<float> l1, r1, l2, r2;
    renderBlocks(*a, l1, r1, 9600, 0);
    renderBlocks(*b, l2, r2, 9600, 0);
    CHECK(l1 == l2 && r1 == r2);
    for (int m = 0; m < torsion::kMacros; ++m) {
        auto c = torsionSynth(), d = torsionSynth();
        for (Torsion* s : {c.get(), d.get()}) s->setSetting(torsion::SustainStage, 3), s->setSetting(torsion::Depth, 50);
        c->noteOn(57, 1.f), d->noteOn(57, 1.f);
        const float to = m == torsion::MacroSymmetry || m == torsion::MacroStage3 ? 0.1f : 0.9f;
        d->setMacro(m, to);
        renderBlocks(*c, l1, r1, 9600, 0);
        renderBlocks(*d, l2, r2, 9600, 0);
        CHECK(l1 != l2 || r1 != r2);
        const int id = torsion::macroSetting(m);
        const float patch = id == torsion::Depth ? 50.f : static_cast<float>(torsion::settingUsual(id));
        const float want = torsion::macroBent(patch, to, static_cast<float>(torsion::settingMin(id)),
                                              static_cast<float>(torsion::settingMax(id)));
        CHECK(std::fabs(d->settingNow(id) - want) < 0.01f);
    }
    b->setMacro(0, std::nanf("")); // ignored
    renderBlocks(*b, l2, r2, 4800, 0);
    bool finite = true;
    for (float v : l2) finite = finite && std::isfinite(v);
    CHECK(finite && b->macroNow(0) == 0.5f);
}

// A macro's new value comes in a straight line over 512 samples, and a setting slides over about 10 ms; a choice jumps.
static void testTorsionKnobsSlide() {
    auto s = torsionSynth();
    s->setSetting(torsion::SustainStage, 1);
    s->noteOn(57, 1.f);
    std::vector<float> l(64), r(64);
    s->render(l.data(), r.data(), 64);
    s->setMacro(torsion::MacroDepth, 1.f);
    s->render(l.data(), r.data(), 64);
    const float early = s->macroNow(torsion::MacroDepth);
    CHECK(early > 0.5f && early < 0.6f);
    for (int i = 0; i < 7; ++i) s->render(l.data(), r.data(), 64);
    if (gMeasure) std::printf("TORSION TORSION's macro at its end, the setting at %.3f\n", static_cast<double>(s->settingNow(torsion::Depth)));
    CHECK(s->macroNow(torsion::MacroDepth) == 1.f && s->settingNow(torsion::Depth) > 50.f && s->settingNow(torsion::Depth) < 100.f);
    s->setSetting(torsion::Symmetry, 0), s->setSetting(torsion::Tune, 60), s->setSetting(torsion::ShapeA, 2), s->setSetting(torsion::Level, -6);
    s->render(l.data(), r.data(), 64);
    CHECK(s->settingNow(torsion::Symmetry) > 10.f && s->settingNow(torsion::Symmetry) < 40.f);
    CHECK(s->settingNow(torsion::Tune) > 10.f && s->settingNow(torsion::Tune) < 50.f);
    CHECK(s->settingNow(torsion::ShapeA) == 2.f && s->settingNow(torsion::Level) == -6.f); // (a choice, and LEVEL, jump)
    for (int i = 0; i < 40; ++i) s->render(l.data(), r.data(), 64);
    CHECK(s->settingNow(torsion::Symmetry) == 0.f && s->settingNow(torsion::Tune) == 60.f && s->settingNow(torsion::Depth) == 100.f);
    // A slide lands exactly, high in a long range too (SUB 160: there a float step is smaller than the slide's last
    // steps, and it once hung a thousandth short, sliding for good).
    s->setSetting(torsion::Sub, 160);
    for (int i = 0; i < 40; ++i) s->render(l.data(), r.data(), 64);
    CHECK(s->settingNow(torsion::Sub) == 160.f);
}

// GLIDE: the pitch slides from the key before to the key, in the time given.
static void testTorsionGlide() {
    auto s = torsionSynth();
    torsionHeldSine(*s);
    s->noteOnFrom(69, 1.f, 57, 0.1f);
    std::vector<float> l, r;
    renderBlocks(*s, l, r, 48000, 0);
    const double end = pitchOf(bandOf(l, 440.0), 24000, 48000);
    CHECK(std::fabs(end - 440.0) < 0.5);
    std::vector<float> early(l.begin(), l.begin() + 2400);
    const double start = pitchOf(bandOf(early, 240.0), 200, 2200);
    CHECK(start < 300.0 && start > 200.0);
}

// LEVEL: -6 dB is half the sound; VELOCITY scales it (0.5: half).
static void testTorsionLevelSetting() {
    auto a = torsionSynth(), b = torsionSynth(), c = torsionSynth();
    b->setSetting(torsion::Level, -6);
    std::vector<float> la, ra, lb, rb, lc, rc;
    renderBlocks(*b, lb, rb, 960, 0);
    renderBlocks(*a, la, ra, 960, 0);
    a->noteSeed(9), a->noteOn(57, 1.f), b->noteSeed(9), b->noteOn(57, 1.f);
    renderBlocks(*a, la, ra, 4800, 0);
    renderBlocks(*b, lb, rb, 4800, 0);
    CHECK(std::fabs(rmsOf(lb) / rmsOf(la) - std::pow(10.0, -6.0 / 20.0)) < 1e-4);
    // VELOCITY (the menu item off, as it comes): only the loudness.
    c->noteSeed(9), c->noteOn(57, 0.5f);
    renderBlocks(*c, lc, rc, 4800, 0);
    CHECK(std::fabs(rmsOf(lc) / rmsOf(la) - 0.5) < 1e-4);
}

// A ninth key steals the oldest: it fades in 5 ms first, then the new key plays on that slot from fresh (its chorus
// emptied, as the module does). Against the same keys on a synth with room.
// CHORUS off and on: a stolen slot's chorus is emptied, so the stealing key is a fresh one either way.
// A slot stolen and fading for a key still held is not stolen again before that key sounds (the Torsion port's
// fault, found in LEGION and CLAIRAUDIENT too; owner's task, 2026-12-05): every key held, one more steals the oldest,
// and one more again must take another slot, so both new keys sound.
template <typename Synth>
static bool keepsTheWaitingKey(Synth& s, int keys) {
    std::vector<float> l, r;
    for (int k = 0; k < keys; ++k) s.noteSeed(100 + k), s.noteOn(48 + k, 1.f);
    renderBlocks(s, l, r, 2400, 0); // (every envelope up: a steal fades)
    s.noteSeed(7), s.noteOn(70, 1.f); // steals the oldest, 48, and waits out its fade
    s.noteSeed(8), s.noteOn(71, 1.f); // at once: must not take 70's slot
    const bool both = s.sounding(70) && s.sounding(71) && !s.sounding(48) && !s.sounding(49);
    renderBlocks(s, l, r, 2400, 0);
    return both && s.sounding(70) && s.sounding(71);
}
static void testStolenSlotKeepsItsWaitingKey() {
    auto legion = legionSynth();
    CHECK(keepsTheWaitingKey(*legion, legion::kKeys));
    auto clair = clairaudientSynth();
    CHECK(keepsTheWaitingKey(*clair, clairaudient::kKeys));
    auto torsion = torsionSynth();
    CHECK(keepsTheWaitingKey(*torsion, torsion::kKeys));
}

static void testTorsionStealFade(int chorus) {
    auto a = torsionSynth(), b = torsionSynth(), c = torsionSynth();
    for (Torsion* s : {a.get(), b.get(), c.get()})
        s->setSetting(torsion::Oversample, 0), s->setSetting(torsion::SustainStage, 1), s->setSetting(torsion::Vintage, 0),
            s->setSetting(torsion::Chorus, chorus);
    std::vector<float> la, ra, lb, rb, lc, rc;
    for (int k = 0; k < torsion::kKeys; ++k) a->noteSeed(100 + k), a->noteOn(48 + k, 1.f);
    for (int k = 1; k < torsion::kKeys; ++k) b->noteSeed(100 + k), b->noteOn(48 + k, 1.f);
    c->noteSeed(100), c->noteOn(48, 1.f);
    renderBlocks(*a, la, ra, 2400, 0), renderBlocks(*b, lb, rb, 2400, 0), renderBlocks(*c, lc, rc, 2400, 0);
    a->noteSeed(7), a->noteOn(70, 1.f);
    renderBlocks(*a, la, ra, 2400, 0), renderBlocks(*b, lb, rb, 2400, 0), renderBlocks(*c, lc, rc, 2400, 0);
    // What A has more than B in the first 5 ms is the stolen key alone (C), going down in a line to nothing.
    const auto share = [&](std::size_t from, std::size_t to) {
        double dc = 0.0, cc = 0.0;
        for (std::size_t i = from; i < to; ++i) dc += (static_cast<double>(la[i]) - lb[i]) * lc[i], cc += static_cast<double>(lc[i]) * lc[i];
        return dc / (cc + 1e-30);
    };
    const double first = share(0, 48), last = share(192, 240);
    if (gMeasure) std::printf("TORSION a stolen key (CHORUS %d): %.3f of it at first, %.3f at the end of its fade\n", chorus, first, last);
    if (chorus == 0) CHECK(std::fabs(first - 0.9) < 0.06 && std::fabs(last - 0.1) < 0.06);
    // Then the new key (70) is a fresh one: A less B is a key 70 alone, seed 7.
    auto d = torsionSynth();
    d->setSetting(torsion::Oversample, 0), d->setSetting(torsion::SustainStage, 1), d->setSetting(torsion::Vintage, 0);
    d->setSetting(torsion::Chorus, chorus);
    std::vector<float> ld, rd;
    renderBlocks(*d, ld, rd, 2400 + 241, 0);
    d->noteSeed(7), d->noteOn(70, 1.f);
    renderBlocks(*d, ld, rd, 2400 - 241, 0);
    double worst = 0.0;
    for (std::size_t i = 241; i < 2400; ++i) worst = std::max(worst, std::fabs(static_cast<double>(la[i]) - lb[i] - ld[i - 241]));
    if (gMeasure) std::printf("TORSION the stealing key against a fresh one (CHORUS %d): worst %.3g\n", chorus, worst);
    if (chorus == 0) CHECK(worst < 1e-5);
    // Nothing of the stolen key is left once its fade is done (its chorus emptied too): a stolen 47 and a stolen 48
    // sound the same from there, to the bit. (With CHORUS on, B's keys sit on other slots, so A less B is no oracle.)
    auto e = torsionSynth();
    e->setSetting(torsion::Oversample, 0), e->setSetting(torsion::SustainStage, 1), e->setSetting(torsion::Vintage, 0);
    e->setSetting(torsion::Chorus, chorus);
    std::vector<float> le, re;
    for (int k = 0; k < torsion::kKeys; ++k) e->noteSeed(100 + k), e->noteOn(k == 0 ? 47 : 48 + k, 1.f);
    renderBlocks(*e, le, re, 2400, 0);
    e->noteSeed(7), e->noteOn(70, 1.f);
    renderBlocks(*e, le, re, 2400, 0); // (as la, ra: the 2400 after the steal)
    double left = 0.0;
    for (std::size_t i = 241; i < 2400; ++i)
        left = std::max(left, std::fabs(static_cast<double>(la[i]) - le[i]) + std::fabs(static_cast<double>(ra[i]) - re[i]));
    if (gMeasure) std::printf("TORSION a stolen 47 against a stolen 48 (CHORUS %d), after the fade: worst %.3g\n", chorus, left);
    CHECK(left == 0.0);
}

static void testTorsionNoAllocation() {
    auto s = torsionSynth(12);
    std::vector<float> l(512), r(512);
    const long before = gNews;
    for (int i = 0; i < 40; ++i) {
        s->noteSeed(static_cast<std::uint32_t>(i));
        s->noteOn(40 + i % 30, 1.f);
        s->render(l.data(), r.data(), 512);
        if (i % 3 == 0) s->noteOff(40 + i % 30);
        s->setMacro(i % 8, 0.1f * static_cast<float>(i % 10));
        s->setSetting(torsion::Oversample, i % 3);
        s->setSetting(torsion::Chorus, i % 2);
        s->setSetting(torsion::FeedbackFrom, i % 2);
        s->selectPreset(i % Torsion::presetCount());
    }
    s->allNotesOff();
    s->render(l.data(), r.data(), 512);
    CHECK(gNews == before);
}

static void testTorsionEngine() {
    std::unique_ptr<Engine> engine(new Engine);
    engine->prepare(48000.f);
    CHECK(engine->addSynthTrack(1, SynthKind::Torsion));
    std::vector<float> lr(512);
    engine->render(lr.data(), 256);
    Command c;
    c.type = Command::NoteOn;
    c.track = 1;
    c.a = 60;
    c.value = 1.f;
    CHECK(engine->send(c));
    double energy = 0.0;
    for (int i = 0; i < 40; ++i) {
        engine->render(lr.data(), 256);
        energy += rmsOf(lr);
    }
    CHECK(energy > 0.1);
}

// The level: eight keys at velocity 1, on a track at its usual LEVEL, stay under the master's soft ceiling (it bends
// from 0.8) in every preset, struck together.
static void testTorsionLevel() {
    const int chords[2][8] = {{36, 43, 48, 52, 55, 60, 64, 67}, {24, 36, 48, 60, 72, 84, 96, 108}};
    float loudest = 0.f;
    int loudestPreset = 0;
    for (int preset = 0; preset < Torsion::presetCount(); ++preset)
        for (const auto& chord : chords) {
            std::unique_ptr<Engine> engine(new Engine);
            engine->prepare(48000.f);
            CHECK(engine->addSynthTrack(1, SynthKind::Torsion));
            Command c;
            c.type = Command::SelectPreset, c.track = 1, c.a = preset;
            CHECK(engine->send(c));
            std::vector<float> lr(512);
            engine->render(lr.data(), 256);
            for (int note : chord) {
                c.type = Command::NoteOn, c.track = 1, c.a = note, c.value = 1.f;
                CHECK(engine->send(c));
            }
            for (int i = 0; i < 188; ++i) { // 1 s
                engine->render(lr.data(), 256);
                for (float v : lr) if (std::fabs(v) > loudest) loudest = std::fabs(v), loudestPreset = preset;
            }
        }
    if (gMeasure) std::printf("TORSION eight keys through the engine, every preset (the loudest: %s): loudest %.3f (the ceiling bends from 0.8)\n",
                              Torsion::presetName(loudestPreset), loudest);
    CHECK(loudest < 0.8f);
    CHECK(loudest > 0.4f); // (not made quieter than the need)
}

// The module's knobs for a patch, as the instrument reads them (written out again here: a slip in the instrument's
// reading shows against it).
static trc::Knobs torsionKnobsOf(const TorsionPatch& p) {
    using namespace torsion;
    trc::Knobs k;
    const int* v = p.value;
    k.coarse = static_cast<float>(v[Octave]);
    k.detuneCents = static_cast<float>(v[Detune]) * 0.2f;
    k.lineBRatio = v[Ratio], k.hardSync = v[Sync];
    k.torsion = static_cast<float>(v[Depth]) / 100.f, k.symmetry = static_cast<float>(v[Symmetry]) / 100.f;
    k.warpA = v[ShapeA], k.warpB = v[ShapeB];
    k.stageTime = static_cast<float>(v[Time]) / 100.f;
    for (int s = 0; s < kStages; ++s) k.stageLevel[s] = static_cast<float>(v[Stage1 + s]) / 100.f, k.stageRate[s] = static_cast<float>(v[Rate1 + s]) / 100.f;
    k.feedback = static_cast<float>(v[Feedback]) / 100.f, k.sub = static_cast<float>(v[Sub]) / 100.f;
    k.interaction = v[Interaction], k.chorus = v[Chorus] != 0, k.sustainStage = v[SustainStage], k.endStage = v[EndStage];
    k.loop = v[Loop] != 0, k.relationship = v[Relation], k.keyTrack = v[KeyTrack] != 0, k.velocity = v[Velocity] != 0;
    k.phaseReset = v[Phase] != 0, k.oversample = oversampleOf(v[Oversample]), k.feedbackSource = v[FeedbackFrom], k.vintage = v[Vintage] != 0;
    return k;
}

// 1X... and every rate: A KEY IS THE MODULE'S CHANNEL. One key is the core's channel run with the same knobs and seed,
// times its velocity and kOutputGain, to the bit (tools/shapetaker_compare/torsion.sh holds the core to the module's
// own source). Every preset (its own OVERSAMPLE, chorus, vintage), struck again halfway (the module's STAGE TRIG),
// then let go. Every third with the menu's VELOCITY on and PHASE turned over, every other at velocity 0.6 (its GATE
// 6 V: what VELOCITY reads).
static void testTorsionIsTheCore() {
    double worstAll = 0.0;
    for (int preset = 0; preset < Torsion::presetCount(); ++preset) {
        auto s = torsionSynth(preset);
        TorsionPatch p = Torsion::presetPatch(preset);
        if (preset % 3 == 0) {
            p.value[torsion::Velocity] = 1, p.value[torsion::Phase] = 1 - p.value[torsion::Phase];
            s->setSetting(torsion::Velocity, 1), s->setSetting(torsion::Phase, p.value[torsion::Phase]);
        }
        const float velocity = preset % 2 ? 0.6f : 1.f;
        const std::uint32_t seed = 0xBEEF + static_cast<std::uint32_t>(preset);
        const int note = 48 + preset % 24;
        std::vector<float> l, r, l2, r2;
        renderBlocks(*s, l, r, 9600, 0); // (the settings slid in, in silence)
        s->noteSeed(seed), s->noteOn(note, velocity);
        renderBlocks(*s, l, r, 12000, 0);
        s->noteSeed(seed + 1), s->noteOn(note, velocity); // struck again on its own slot
        renderBlocks(*s, l2, r2, 12000, 0);
        l.insert(l.end(), l2.begin(), l2.end()), r.insert(r.end(), r2.begin(), r2.end());
        s->noteOff(note);
        renderBlocks(*s, l2, r2, 4800, 0);
        l.insert(l.end(), l2.begin(), l2.end()), r.insert(r.end(), r2.begin(), r2.end());
        std::unique_ptr<trc::Module> core(new trc::Module);
        core->prepare(48000.f);
        const trc::Knobs k = torsionKnobsOf(p);
        core->resetVoiceState(0, false);
        core->seedVoice(0, seed, p.value[torsion::Phase] == 0);
        long clock = 9600;
        double worst = 0.0;
        for (std::size_t i = 0; i < l.size(); ++i) {
            ++clock;
            core->beginSample(k);
            trc::VoiceIn in;
            in.voct = torsion::octavesOf(note, 0.f);
            in.gateVolts = i < 24000 ? velocity * 10.f : 0.f;
            in.retrig = i == 12000;
            const trc::Stereo out = core->voiceSample(0, in, k);
            if ((clock & 255) == 0) core->settle(0);
            worst = std::max(worst, std::fabs(static_cast<double>(l[i]) - static_cast<double>(out.left * velocity * torsion::kOutputGain)));
            worst = std::max(worst, std::fabs(static_cast<double>(r[i]) - static_cast<double>(out.right * velocity * torsion::kOutputGain)));
        }
        if (gMeasure && worst > 0.0) std::printf("TORSION %s against the core: %.3g\n", Torsion::presetName(preset), worst);
        CHECK(worst == 0.0 && rmsOf(l) > 1e-4);
        worstAll = std::max(worstAll, worst);
    }
    if (gMeasure) std::printf("TORSION a key against the core, every preset: worst %.3g\n", worstAll);
}

// OVERSAMPLE: a bright warp (RESONANT, TORSION 100) at C6 aliases less at each step up, and below 16 kHz the tone is
// 1X's (every harmonic within 0.5 dB).
static void testTorsionOversample() {
    double alias[3] = {}, worstTone = 0.0;
    std::vector<double> ones;
    for (int os = 0; os < 3; ++os) {
        auto s = torsionSynth();
        torsionHeldSine(*s);
        s->setSetting(torsion::Oversample, os), s->setSetting(torsion::ShapeA, torsion::kSawPulse), s->setSetting(torsion::ShapeB, torsion::kSawPulse);
        s->setSetting(torsion::Depth, 100), s->setSetting(torsion::Phase, 1);
        s->noteSeed(1), s->noteOn(84, 1.f);
        std::vector<float> l, r;
        renderBlocks(*s, l, r, 9600 + 32768, 0);
        std::vector<float> tl(l.begin() + 9600, l.end()), tr(r.begin() + 9600, r.end());
        const double hz = static_cast<double>(trc::kC4Hz) * 4.0;
        alias[os] = aliasDb(tl, tr, hz);
        const std::vector<double> size = spectrumOf(tl.data(), 32768);
        std::vector<double> parts;
        for (int k = 1; k * hz < 16000.0; ++k) {
            const std::size_t at = static_cast<std::size_t>(std::floor(k * hz / (48000.0 / 32768.0) + 0.5));
            double e = 0.0;
            for (std::size_t i = at - 8; i <= at + 8; ++i) e += size[i] * size[i];
            parts.push_back(e);
        }
        if (os == 1) ones = parts;
        if (os == 2)
            for (std::size_t k = 0; k < parts.size(); ++k) worstTone = std::max(worstTone, std::fabs(10.0 * std::log10(parts[k] / ones[k])));
    }
    if (gMeasure) std::printf("TORSION SAW PULSE at C6, alias: 1X %.1f, 2X %.1f, 4X %.1f dB; 4X's tone against 2X's within %.2f dB\n", alias[0], alias[1], alias[2], worstTone);
    CHECK(alias[1] < alias[0] - 6.0 && alias[2] < alias[1] - 6.0);
    CHECK(worstTone < 0.5);
}

static void testTorsionSum() {
    auto s = torsionSynth(21); // (Aurora: chorus, vintage, 4X)
    s->noteSeed(21), s->noteOn(45, 0.9f), s->noteSeed(22), s->noteOn(52, 0.7f), s->noteSeed(23), s->noteOn(61, 1.f);
    std::vector<float> l, r;
    renderBlocks(*s, l, r, 48000, 77);
    s->noteOff(52);
    s->setMacro(torsion::MacroDepth, 0.8f);
    std::vector<float> l2, r2;
    renderBlocks(*s, l2, r2, 24000, 0);
    Sum sum;
    sum.add(l), sum.add(r), sum.add(l2), sum.add(r2);
    static const std::uint64_t kSum = 0x303a0ecbfe773485ull; // --print (2026-12-04, the first)
    if (gPrint) std::printf("TORSION sum 0x%016llxull  rms %.6f\n", static_cast<unsigned long long>(sum.h), rmsOf(l));
    else if (sameMaths()) CHECK(sum.h == kSum);
    else std::printf("(another maths library: TORSION's sum not compared)\n");
}

// ---- costs (--measure) ----------------------------------------------------------------------------------
static void measureCost() {
    using clock = std::chrono::steady_clock;
    const int blocks = 750; // 1 s of 64-frame blocks
    std::vector<float> l(64), r(64);
    for (int os = 0; os < 4; ++os) {
        auto s = clairaudientSynth();
        s->setSetting(clairaudient::Oversample, os);
        for (int k = 0; k < 8; ++k) s->noteOn(48 + 3 * k, 1.f);
        double best = 1e9;
        for (int round = 0; round < 5; ++round) {
            const auto t0 = clock::now();
            for (int b = 0; b < blocks; ++b) s->render(l.data(), r.data(), 64);
            best = std::min(best, std::chrono::duration<double>(clock::now() - t0).count());
        }
        std::printf("CLAIRAUDIENT %dX: 8 keys, %.2f%% of a desk core for 1 s; %.3f%% a key\n", clairaudient::oversampleOf(os), best * 100.0,
                    best * 100.0 / 8.0);
    }
    for (int os = 0; os <= legion::kOversampleMost; ++os) {
        auto s = legionSynth();
        s->setSetting(legion::Oversample, os);
        for (int k = 0; k < legion::kKeys; ++k) s->noteOn(48 + 3 * k, 1.f);
        double best = 1e9;
        for (int round = 0; round < 5; ++round) {
            const auto t0 = clock::now();
            for (int b = 0; b < blocks; ++b) s->render(l.data(), r.data(), 64);
            best = std::min(best, std::chrono::duration<double>(clock::now() - t0).count());
        }
        std::printf("LEGION %dX: %d keys, %.2f%% of a desk core for 1 s; %.3f%% a key\n", legion::oversampleOf(os), legion::kKeys, best * 100.0,
                    best * 100.0 / legion::kKeys);
    }
    for (int os = 0; os < 3; ++os) {
        auto s = torsionSynth();
        s->setSetting(torsion::Oversample, os), s->setSetting(torsion::SustainStage, 1), s->setSetting(torsion::Depth, 60);
        for (int k = 0; k < 8; ++k) s->noteOn(48 + 3 * k, 1.f);
        double best = 1e9;
        for (int round = 0; round < 5; ++round) {
            const auto t0 = clock::now();
            for (int b = 0; b < blocks; ++b) s->render(l.data(), r.data(), 64);
            best = std::min(best, std::chrono::duration<double>(clock::now() - t0).count());
        }
        std::printf("TORSION %dX: 8 keys, %.2f%% of a desk core for 1 s; %.3f%% a key\n", torsion::oversampleOf(os), best * 100.0, best * 100.0 / 8.0);
    }
    {
        // MORPH, the handheld's own wavetable synth, 8 keys in the same way, for a scale the desk's load does not move.
        std::unique_ptr<Morph> m(new Morph);
        m->prepare(48000.f);
        m->selectPreset(0);
        for (int k = 0; k < 8; ++k) m->noteOn(48 + 3 * k, 1.f);
        double most = 1e9;
        for (int round = 0; round < 5; ++round) {
            const auto t0 = clock::now();
            for (int b = 0; b < blocks; ++b) m->render(l.data(), r.data(), 64);
            most = std::min(most, std::chrono::duration<double>(clock::now() - t0).count());
        }
        std::printf("MORPH (for scale): 8 keys, %.2f%% of a desk core for 1 s; %.3f%% a key\n", most * 100.0, most * 100.0 / 8.0);
    }
    auto fx = involution(0.6f, 0.7f, 0.3f, 0.6f);
    std::vector<float> nl, nr;
    testSound(nl, nr, 64);
    double best = 1e9;
    for (int round = 0; round < 5; ++round) {
        const auto t0 = clock::now();
        for (int b = 0; b < blocks; ++b) {
            l = nl, r = nr;
            fx->process(l.data(), r.data(), 64);
        }
        best = std::min(best, std::chrono::duration<double>(clock::now() - t0).count());
    }
    std::printf("INVOLUTION: %.2f%% of a desk core for 1 s of stereo\n", best * 100.0);
}

struct Named {
    const char* name;
    void (*run)();
};

int main(int argc, char** argv) {
    const Named tests[] = {
        {"testHouseHelpers", testHouseHelpers},
        {"testInvolutionRow", testInvolutionRow},
        {"testPhoneOnlyList", testPhoneOnlyList},
        {"testInvolutionBlocks", testInvolutionBlocks},
        {"testInvolutionSleep", testInvolutionSleep},
        {"testInvolutionSettles", testInvolutionSettles},
        {"testInvolutionRest", testInvolutionRest},
        {"testInvolutionFaintStaysAwake", testInvolutionFaintStaysAwake},
        {"testInvolutionKnobs", testInvolutionKnobs},
        {"testInvolutionNaN", testInvolutionNaN},
        {"testInvolutionSum", testInvolutionSum},
        {"testClairaudientRule", testClairaudientRule},
        {"testClairaudientSilence", testClairaudientSilence},
        {"testClairaudientPitch", testClairaudientPitch},
        {"testClairaudientBlocks", testClairaudientBlocks},
        {"testClairaudientKeys", testClairaudientKeys},
        {"testClairaudientFreshSlot", testClairaudientFreshSlot},
        {"testClairaudientMacros", testClairaudientMacros},
        {"testClairaudientGlide", testClairaudientGlide},
        {"testClairaudientNoAllocation", testClairaudientNoAllocation},
        {"testClairaudientEngine", testClairaudientEngine},
        {"testClairaudientLevel", testClairaudientLevel},
        {"testClairaudientSum", testClairaudientSum},
        {"testClairaudient1X", testClairaudient1X},
        {"testClairaudientEdges", testClairaudientEdges},
        {"testClairaudientSync", testClairaudientSync},
        {"testClairaudientColor", testClairaudientColor},
        {"testClairaudientMacroLine", testClairaudientMacroLine},
        {"testClairaudientKnobsRead", testClairaudientKnobsRead},
        {"testInvolutionRamp", testInvolutionRamp},
        {"testLegionRule", testLegionRule},
        {"testLegionSilence", testLegionSilence},
        {"testLegionPitch", testLegionPitch},
        {"testLegionBlocks", testLegionBlocks},
        {"testLegionKeys", testLegionKeys},
        {"testLegionSeeds", testLegionSeeds},
        {"testLegionMacros", testLegionMacros},
        {"testLegionKnobsSlide", testLegionKnobsSlide},
        {"testLegionGlide", testLegionGlide},
        {"testLegionNoAllocation", testLegionNoAllocation},
        {"testLegionEngine", testLegionEngine},
        {"testLegionLevel", testLegionLevel},
        {"testLegion1XIsTheCore", testLegion1XIsTheCore},
        {"testLegionDcBlocked", testLegionDcBlocked},
        {"testLegionFreshSlot", testLegionFreshSlot},
        {"testLegionOversample", testLegionOversample},
        {"testLegionSum", testLegionSum},
        {"testLegionLevelSetting", testLegionLevelSetting},
        {"testLegionStealFade", testLegionStealFade},
        {"testTorsionRule", testTorsionRule},
        {"testTorsionSilence", testTorsionSilence},
        {"testTorsionPitch", testTorsionPitch},
        {"testTorsionBlocks", testTorsionBlocks},
        {"testTorsionKeys", testTorsionKeys},
        {"testTorsionContour", testTorsionContour},
        {"testTorsionSeeds", testTorsionSeeds},
        {"testTorsionFreshSlot", testTorsionFreshSlot},
        {"testTorsionMacros", testTorsionMacros},
        {"testTorsionKnobsSlide", testTorsionKnobsSlide},
        {"testTorsionGlide", testTorsionGlide},
        {"testTorsionLevelSetting", testTorsionLevelSetting},
        {"testTorsionStealFade", [] { testTorsionStealFade(0), testTorsionStealFade(1); }},
        {"testStolenSlotKeepsItsWaitingKey", testStolenSlotKeepsItsWaitingKey},
        {"testTorsionNoAllocation", testTorsionNoAllocation},
        {"testTorsionEngine", testTorsionEngine},
        {"testTorsionLevel", testTorsionLevel},
        {"testTorsionIsTheCore", testTorsionIsTheCore},
        {"testTorsionOversample", testTorsionOversample},
        {"testTorsionSum", testTorsionSum},
    };
    std::vector<std::string> only;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--print") gPrint = true;
        else if (a == "--measure") gMeasure = true;
        else only.push_back(a);
    }
    if (gPrint) std::printf("maths 0x%016llxull\n", static_cast<unsigned long long>(mathsPrint()));
    for (const Named& t : tests) {
        if (!only.empty() && std::find(only.begin(), only.end(), t.name) == only.end()) continue;
        t.run();
    }
    if (gMeasure) measureCost();
    if (failures) std::printf("%d FAILED\n", failures);
    else std::printf("shapetaker_test: all passed\n");
    return failures ? 1 : 0;
}
