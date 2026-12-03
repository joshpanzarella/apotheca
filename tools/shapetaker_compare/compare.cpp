// THE PORTS AGAINST THE MODULES (docs/plans/shapetaker-ports-plan.md, "How faithful").
//
// Runs Shapetaker's own ClairaudientModule and Involution structs (their source copied unchanged out of the
// owner's checkout by run.sh, the widgets cut off) beside Apotheca's ports, sample for sample, and says how
// far apart they are. A desk tool, not a ctest: it needs the Shapetaker checkout and Rack's DSP helpers.
// tests/shapetaker_test.cpp pins the ports (checksums) so the suite holds them without either.
//
//   tools/shapetaker_compare/run.sh /path/to/shapetaker RACK_DSP_HEADER [build dir]
//
// The module runs on Rack's helpers (RACK_DSP_HEADER), the port on the house's (house.hpp: half-band
// resamplers, the house's 2^x and clamp), so they are no longer equal to the bit (they were until
// 2026-12-03, when the port ran a copy of Rack's). For each case it says:
//   apart     the difference's level against the module's, in dB (RMS of port - module over RMS of the
//             module). The resamplers are not linear-phase as Rack's are, so this counts a shift in TIME
//             at the top of the band as a difference that nobody hears: read it with "bands".
//   bands     the most a third-octave band's level differs (dB), up to 16 kHz and 16 to 20 kHz: what the ear
//             goes by (a Hann-windowed spectrum, 8192 points, averaged).
//   most      the largest single sample's difference, in the output's own units.
// A case FAILs if a band below 16 kHz differs by more than its allowance.

#include <complex>

#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <memory>
#include <vector>

#include "clairaudient_module.inc"
#include "involution_module.inc"

#include "apotheca/clairaudient.hpp"
#include "apotheca/effects.hpp"
#include "shapetaker/clairaudient_core.hpp"
#include "shapetaker/involution_core.hpp"

namespace {

int failures = 0;
// A third-octave band below 16 kHz may be this far from the module's (dB): about the least a band's level
// is heard to move by.
constexpr double kAllowedDb = 0.5;
// Bands more than this under the loudest band are left out of `bands` (ST_BANDS=1 prints every band).
constexpr double kBandFloorDb = 60.0;

void fft(std::vector<std::complex<double>>& x) {
    const std::size_t n = x.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(x[i], x[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        const double ang = -6.283185307179586 / static_cast<double>(len);
        const std::complex<double> wl(std::cos(ang), std::sin(ang));
        for (std::size_t i = 0; i < n; i += len) {
            std::complex<double> w(1.0, 0.0);
            for (std::size_t k = 0; k < len / 2; ++k) {
                const std::complex<double> u = x[i + k], v = x[i + k + len / 2] * w;
                x[i + k] = u + v, x[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}
// Power in each third-octave band from 20 Hz (centre 25 Hz) up to 20 kHz, of a signal at 48 kHz.
std::vector<double> bandPowers(const std::vector<float>& sig, std::vector<double>& centres) {
    const std::size_t n = 8192;
    std::vector<double> power(n / 2, 0.0);
    std::vector<std::complex<double>> x(n);
    for (std::size_t at = 0; at + n <= sig.size(); at += n / 2) {
        for (std::size_t i = 0; i < n; ++i) {
            const double w = 0.5 - 0.5 * std::cos(6.283185307179586 * static_cast<double>(i) / static_cast<double>(n));
            x[i] = std::complex<double>(w * sig[at + i], 0.0);
        }
        fft(x);
        for (std::size_t i = 0; i < n / 2; ++i) power[i] += std::norm(x[i]);
    }
    centres.clear();
    std::vector<double> bands;
    for (double c = 25.0; c < 20000.0; c *= std::pow(2.0, 1.0 / 3.0)) {
        const double lo = c / std::pow(2.0, 1.0 / 6.0), hi = std::fmin(c * std::pow(2.0, 1.0 / 6.0), 20000.0);
        double sum = 0.0;
        for (std::size_t i = 1; i < n / 2; ++i) {
            const double hz = 48000.0 * static_cast<double>(i) / static_cast<double>(n);
            if (hz >= lo && hz < hi) sum += power[i];
        }
        centres.push_back(c);
        bands.push_back(sum);
    }
    return bands;
}

struct Diff {
    double most = 0.0, err = 0.0, ref = 0.0;
    long samples = 0;
    std::vector<float> port, module; // one side (the left) for the spectrum
    void see(float got, float want, bool keep = false) {
        ++samples;
        const double d = static_cast<double>(got) - want;
        most = std::fmax(most, std::fabs(d));
        err += d * d, ref += static_cast<double>(want) * want;
        if (keep) port.push_back(got), module.push_back(want);
    }
};
void report(const char* what, const Diff& d, double allowedDb) {
    const double apart = 10.0 * std::log10((d.err + 1e-30) / (d.ref + 1e-30));
    std::vector<double> centres;
    const std::vector<double> p = bandPowers(d.port, centres), m = bandPowers(d.module, centres);
    double loudest = 0.0;
    for (double v : m) loudest = std::fmax(loudest, v);
    double low = 0.0, high = 0.0;
    for (std::size_t i = 0; i < m.size(); ++i) {
        const double level = 10.0 * std::log10((m[i] + 1e-30) / (loudest + 1e-30));
        if (std::getenv("ST_BANDS"))
            std::printf("    %7.0f Hz  module %6.1f dB  port %+6.2f dB\n", centres[i], level, 10.0 * std::log10((p[i] + 1e-30) / (m[i] + 1e-30)));
        if (level < -kBandFloorDb) continue; // a band this far under the loudest: not what is heard
        const double db = std::fabs(10.0 * std::log10((p[i] + 1e-30) / (m[i] + 1e-30)));
        (centres[i] < 16000.0 ? low : high) = std::fmax(centres[i] < 16000.0 ? low : high, db);
    }
    const bool ok = low <= allowedDb;
    std::printf("%-56s apart %6.1f dB   bands %5.2f dB (<16k) %5.2f dB (16-20k)   most %.3g  %s\n", what, apart, low, high, d.most,
                ok ? "ok" : "FAIL");
    failures += ok ? 0 : 1;
}

// A test sound in volts: a saw, a sine an octave and a fifth up, and a little noise, the left and right apart.
struct Source {
    uint32_t n = 0x2468aceu;
    double p = 0.0, q = 0.0;
    void next(float& a, float& b) {
        p += 110.0 / 48000.0, q += 330.0 / 48000.0;
        if (p >= 1.0) p -= 1.0;
        if (q >= 1.0) q -= 1.0;
        n ^= n << 13, n ^= n >> 17, n ^= n << 5;
        const float noise = (n >> 8) * (1.f / 16777216.f) - 0.5f;
        a = static_cast<float>(4.0 * (2.0 * p - 1.0) + 0.3 * noise);
        b = static_cast<float>(3.0 * std::sin(6.283185307179586 * q) + 2.0 * (2.0 * p - 1.0));
    }
};

// ---- INVOLUTION ------------------------------------------------------------------------------------------
struct InvSetting {
    long at;
    float cutoff, resonance01, form, chaos;
};

void involution(const char* name, const std::vector<InvSetting>& plan, long samples) {
    using apotheca::shapetaker::InvolutionCore;
    using apotheca::shapetaker::LiquidFilter;
    std::unique_ptr<Involution> m(new Involution);
    m->inputs[Involution::AUDIO_A_INPUT].channels = 1;
    m->inputs[Involution::AUDIO_B_INPUT].channels = 1;
    InvolutionCore core;
    core.setSampleRate(48000.f);
    InvolutionCore::Controls c;
    std::unique_ptr<apotheca::Effect> fx = apotheca::makeEffect(apotheca::EffectKind::Involution, 48000.f, 120.f);
    Module::ProcessArgs args;
    Source src;
    Diff coreDiff, fxDiff;
    std::size_t next = 0;
    std::vector<float> l, r, ml, mr;
    long at = 0;
    uint32_t cut = 7;
    bool first = true;
    while (at < samples) {
        // The effect runs in blocks of 1 to 97 samples; a setting lands where the plan says, at a block's start.
        cut = cut * 1103515245u + 12345u;
        long frames = 1 + static_cast<long>((cut >> 16) % 97);
        if (next < plan.size() && plan[next].at > at && plan[next].at - at < frames) frames = plan[next].at - at;
        if (at + frames > samples) frames = samples - at;
        if (next < plan.size() && plan[next].at == at) {
            const InvSetting& s = plan[next++];
            const float q = LiquidFilter::RESONANCE_MIN + s.resonance01 * (LiquidFilter::RESONANCE_MAX - LiquidFilter::RESONANCE_MIN);
            m->params[Involution::CUTOFF_A_PARAM].setValue(s.cutoff);
            m->params[Involution::CUTOFF_B_PARAM].setValue(s.cutoff);
            m->params[Involution::RESONANCE_A_PARAM].setValue(q);
            m->params[Involution::RESONANCE_B_PARAM].setValue(q);
            m->params[Involution::SHIMMER_PARAM].setValue(s.form);
            m->params[Involution::MOD_PARAM].setValue(s.chaos);
            c.cutoffA = c.cutoffB = s.cutoff;
            c.resonanceA = c.resonanceB = q;
            c.form = s.form;
            c.mod = s.chaos;
            fx->setParam(0, s.cutoff), fx->setParam(1, s.resonance01), fx->setParam(2, s.form), fx->setParam(3, s.chaos);
            if (first) core.reset(c), fx->reset(), first = false;
        }
        l.resize(frames), r.resize(frames), ml.resize(frames), mr.resize(frames);
        for (long i = 0; i < frames; ++i) {
            float a, b;
            src.next(a, b);
            // What the effect will hear of it (its own x5 of what it is given): the module and the core hear that.
            l[i] = a / InvolutionCore::kVolts, r[i] = b / InvolutionCore::kVolts;
            a = l[i] * InvolutionCore::kVolts, b = r[i] * InvolutionCore::kVolts;
            m->inputs[Involution::AUDIO_A_INPUT].setVoltage(a);
            m->inputs[Involution::AUDIO_B_INPUT].setVoltage(b);
            m->process(args);
            ml[i] = m->outputs[Involution::AUDIO_A_OUTPUT].getVoltage(0);
            mr[i] = m->outputs[Involution::AUDIO_B_OUTPUT].getVoltage(0);
            float ca, cb;
            core.control(c);
            core.voice(c, a, b, ca, cb);
            coreDiff.see(ca, ml[i], true);
            coreDiff.see(cb, mr[i]);
        }
        fx->process(l.data(), r.data(), static_cast<int>(frames));
        for (long i = 0; i < frames; ++i) {
            fxDiff.see(l[i], ml[i] * (1.f / InvolutionCore::kVolts), true); // the effect's own /5
            fxDiff.see(r[i], mr[i] * (1.f / InvolutionCore::kVolts));
        }
        at += frames;
    }
    char what[96];
    std::snprintf(what, sizeof what, "INVOLUTION %s: the core, volts", name);
    report(what, coreDiff, kAllowedDb);
    std::snprintf(what, sizeof what, "INVOLUTION %s: the effect, in blocks of 1 to 97", name);
    report(what, fxDiff, kAllowedDb);
}

// ---- CLAIRAUDIENT ----------------------------------------------------------------------------------------
struct ClairSetup {
    const char* name;
    int channels;
    float shape1, shape2, xfade, sync1, sync2, chance, depth, ratio, asym, width, fine1, fine2;
    int wave, fade, oversample;
    float vintage, noise;
    float freq1, freq2;
};

void clairaudient(const ClairSetup& s, long samples) {
    using apotheca::shapetaker::ClairaudientCore;
    std::unique_ptr<ClairaudientModule> m(new ClairaudientModule);
    using M = ClairaudientModule;
    m->params[M::FREQ1_PARAM].setValue(s.freq1);
    m->params[M::FREQ2_PARAM].setValue(s.freq2);
    m->params[M::FINE1_PARAM].setValue(s.fine1);
    m->params[M::FINE2_PARAM].setValue(s.fine2);
    m->params[M::SHAPE1_PARAM].setValue(s.shape1);
    m->params[M::SHAPE2_PARAM].setValue(s.shape2);
    m->params[M::XFADE_PARAM].setValue(s.xfade);
    m->params[M::SYNC1_PARAM].setValue(s.sync1);
    m->params[M::SYNC2_PARAM].setValue(s.sync2);
    m->params[M::REV_CHANCE_PARAM].setValue(s.chance);
    m->params[M::FORMANT_DEPTH_PARAM].setValue(s.depth);
    m->params[M::FORMANT_RATIO_PARAM].setValue(s.ratio);
    m->params[M::FORMANT_ASYM_PARAM].setValue(s.asym);
    m->params[M::FORMANT_WIDTH_PARAM].setValue(s.width);
    m->waveformMode = s.wave;
    m->crossfadeMode = s.fade;
    m->oversampleFactor = s.oversample;
    m->vintageAmount = s.vintage;
    m->oscNoiseAmount = s.noise;
    m->inputs[M::VOCT1_INPUT].channels = s.channels;
    m->outputs[M::LEFT_OUTPUT].channels = s.channels;

    ClairaudientCore core;
    for (int ch = 0; ch < ClairaudientCore::kChannels; ++ch) core.seed(ch, m->rngState[ch]);
    core.seed(-1, m->sharedDriftRngState);
    ClairaudientCore::Knobs k;
    k.freq1 = s.freq1, k.freq2 = s.freq2, k.fine1 = s.fine1, k.fine2 = s.fine2, k.shape1 = s.shape1, k.shape2 = s.shape2;
    k.xfade = s.xfade, k.sync1 = s.sync1, k.sync2 = s.sync2, k.revChance = s.chance, k.formantDepth = s.depth;
    k.formantRatio = s.ratio, k.formantAsym = s.asym, k.formantWidth = s.width, k.waveformMode = s.wave, k.crossfadeMode = s.fade;
    k.oversample = s.oversample, k.vintage = s.vintage, k.noise = s.noise;

    Module::ProcessArgs args;
    const float voct[6] = {0.f, -1.f, 7.f / 12.f, 4.f / 12.f, 1.25f, -0.5f};
    for (int ch = 0; ch < s.channels; ++ch) m->inputs[M::VOCT1_INPUT].setVoltage(voct[ch], ch);
    Diff d;
    for (long i = 0; i < samples; ++i) {
        m->process(args);
        core.beginSample(k, 48000.f);
        float sumL = 0.f, sumR = 0.f, modL = 0.f, modR = 0.f;
        for (int ch = 0; ch < s.channels; ++ch) {
            float l, r;
            core.voiceSample(ch, voct[ch], voct[ch], l, r);
            sumL += l, sumR += r;
            modL += m->outputs[M::LEFT_OUTPUT].getVoltage(ch), modR += m->outputs[M::RIGHT_OUTPUT].getVoltage(ch);
        }
        d.see(sumL, modL, true); // the channels mixed, as a synth's keys are
        d.see(sumR, modR);
    }
    char what[96];
    std::snprintf(what, sizeof what, "CLAIRAUDIENT %s: the core, volts", s.name);
    report(what, d, kAllowedDb);
}

// The instrument (envelope, slots, macros) against the module with the same keys held: after the attack, the
// instrument's sum is the module's channels summed times kOutputGain (the envelope sits at exactly 1).
void clairaudientInstrument(long samples, int oversampleSetting) {
    using apotheca::shapetaker::ClairaudientCore;
    using M = ClairaudientModule;
    std::unique_ptr<ClairaudientModule> m(new ClairaudientModule);
    ClairaudientCore seeds; // the instrument's dice are a fresh core's
    for (int ch = 0; ch < ClairaudientCore::kChannels; ++ch) m->rngState[ch] = seeds.rngState[ch];
    m->sharedDriftRngState = seeds.sharedDriftRngState;
    const int keys[3] = {60, 64, 67};
    m->inputs[M::VOCT1_INPUT].channels = 3;
    m->outputs[M::LEFT_OUTPUT].channels = 3;
    for (int ch = 0; ch < 3; ++ch) m->inputs[M::VOCT1_INPUT].setVoltage((keys[ch] - 60) / 12.f, ch);
    apotheca::Clairaudient synth;
    synth.prepare(48000.f);
    synth.selectPreset(0);
    synth.setSetting(apotheca::clairaudient::Attack, 0);
    synth.setSetting(apotheca::clairaudient::Sustain, 100);
    synth.setSetting(apotheca::clairaudient::Oversample, oversampleSetting);
    m->oversampleFactor = apotheca::clairaudient::oversampleOf(oversampleSetting);
    for (int key : keys) synth.noteOn(key, 1.f);
    Module::ProcessArgs args;
    Diff d;
    std::vector<float> l(64), r(64);
    for (long at = 0; at < samples; at += 64) {
        synth.render(l.data(), r.data(), 64);
        for (int i = 0; i < 64; ++i) {
            m->process(args);
            float ml = 0.f, mr = 0.f;
            for (int ch = 0; ch < 3; ++ch) ml += m->outputs[M::LEFT_OUTPUT].getVoltage(ch), mr += m->outputs[M::RIGHT_OUTPUT].getVoltage(ch);
            if (at + i < 480) continue; // the attack (1 ms) and a little after
            d.see(l[i], ml * (apotheca::clairaudient::kOutputGain / 5.f), true);
            d.see(r[i], mr * (apotheca::clairaudient::kOutputGain / 5.f));
        }
    }
    char what[96];
    std::snprintf(what, sizeof what, "CLAIRAUDIENT the instrument at %dX, three keys held, after 10 ms",
                  apotheca::clairaudient::oversampleOf(oversampleSetting));
    report(what, d, kAllowedDb);
}

} // namespace

int main() {
    // The engine's sample rate, as Rack gives it to a module it adds (the modules read APP->engine).
    static rack::AppStub app;
    static rack::AppStub::EngineStub engine;
    app.engine = &engine;
    rack::appStub() = &app;
    const long kSeconds = 48000;
    involution("as it comes (CUTOFF 1, RES 0)", {{0, 1.f, 0.f, 0.f, 0.f}}, 2 * kSeconds);
    involution("the slot's usual", {{0, 0.7f, 0.5f, 0.f, 0.25f}}, 3 * kSeconds);
    involution("swept: cutoff, form, chaos, resonance to the top",
               {{0, 0.4f, 0.3f, 0.f, 0.f}, {12000, 0.8f, 0.6f, 0.3f, 0.5f}, {40001, 0.55f, 1.f, 0.7f, 1.f}, {90000, 0.3f, 0.95f, 1.f, 0.8f}, {130000, 0.9f, 0.2f, 0.5f, 0.f}},
               4 * kSeconds);

    //                    name                   ch sh1  sh2  xf   s1 s2 chance dep  rat asym wid  f1    f2     wave fade os vint noise fr1 fr2
    const ClairSetup setups[] = {
        {"as it comes, one key", 1, .5f, .5f, .5f, 0, 0, 1.f, .5f, 3, .35f, .5f, 0.f, 0.f, 0, 0, 4, .5f, 0.f, 0.f, 0.f},
        {"six keys, formant", 6, .3f, .8f, .4f, 0, 0, 1.f, .9f, 5, .7f, .8f, .1f, -.15f, 0, 0, 4, .5f, 0.f, 0.f, 7.f},
        {"reverse sync, chance", 3, .6f, .2f, .6f, 0, 1, .6f, .4f, 2, .2f, .3f, .05f, .05f, 0, 0, 4, .7f, 0.f, -1.f, 12.f},
        {"mutual sync", 2, .5f, .5f, .5f, 0, 2, 1.f, .5f, 3, .35f, .5f, 0.f, 0.f, 0, 0, 2, .5f, 0.f, 0.f, 5.f},
        {"cross sync, 8x", 2, .7f, .4f, .7f, 1, 0, 1.f, .5f, 3, .35f, .5f, 0.f, 0.f, 0, 0, 8, .5f, 0.f, 1.f, 19.f},
        {"PWM, swap, noise", 4, .4f, .6f, .5f, 0, 0, 1.f, .6f, 1, .5f, .9f, .12f, -.12f, 1, 1, 4, 1.f, .3f, 0.f, 12.f},
        {"1x, clean (vintage 0)", 3, .5f, .9f, .2f, 0, 0, 1.f, 0.f, 0, 0.f, 0.f, 0.f, 0.f, 0, 0, 1, 0.f, 0.f, -2.f, -24.f},
        // At 1X the port keeps the module's sums (the plan, section 7): the settings above again, at 1X.
        {"1x as it comes, one key", 1, .5f, .5f, .5f, 0, 0, 1.f, .5f, 3, .35f, .5f, 0.f, 0.f, 0, 0, 1, .5f, 0.f, 0.f, 0.f},
        {"1x six keys, formant", 6, .3f, .8f, .4f, 0, 0, 1.f, .9f, 5, .7f, .8f, .1f, -.15f, 0, 0, 1, .5f, 0.f, 0.f, 7.f},
        {"1x reverse sync, chance", 3, .6f, .2f, .6f, 0, 1, .6f, .4f, 2, .2f, .3f, .05f, .05f, 0, 0, 1, .7f, 0.f, -1.f, 12.f},
        {"1x mutual sync", 2, .5f, .5f, .5f, 0, 2, 1.f, .5f, 3, .35f, .5f, 0.f, 0.f, 0, 0, 1, .5f, 0.f, 0.f, 5.f},
        {"1x cross sync", 2, .7f, .4f, .7f, 1, 0, 1.f, .5f, 3, .35f, .5f, 0.f, 0.f, 0, 0, 1, .5f, 0.f, 1.f, 19.f},
        {"1x PWM, swap, noise", 4, .4f, .6f, .5f, 0, 0, 1.f, .6f, 1, .5f, .9f, .12f, -.12f, 1, 1, 1, 1.f, .3f, 0.f, 12.f},
    };
    for (const ClairSetup& s : setups) clairaudient(s, kSeconds);
    clairaudientInstrument(kSeconds, 2); // 4X, its usual
    clairaudientInstrument(kSeconds, 0); // 1X

    std::printf("%s\n", failures ? "SOME DIFFER MORE THAN ALLOWED" : "ALL WITHIN WHAT IS ALLOWED");
    return failures ? 1 : 0;
}
