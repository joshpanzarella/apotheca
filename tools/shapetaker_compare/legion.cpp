// LEGION AGAINST THE MODULE (docs/plans/shapetaker-ports-plan.md, "LEGION").
//
// The module's voice is Rack-free (the owner's src/legion/swarm.hpp and supersaw.hpp), so no stand-in for Rack
// is needed: the owner's headers are included straight from the Shapetaker checkout (legion.sh gives the path)
// and run beside Apotheca's port, sample for sample. A desk tool, not a ctest: it needs the checkout.
// tests/shapetaker_test.cpp pins the port (checksums) so the suite holds it without one.
//
//   tools/shapetaker_compare/legion.sh /path/to/shapetaker [build dir]
//
// Two comparisons:
//   core        the port's voice (legion_core.hpp) against the module's, the same inputs and seed: must be
//               EQUAL to the bit (the same code)
//   instrument  the LEGION instrument (one key, its envelope at once, LEVEL 0) against the module's voice
//               driven as the module's process() drives it (V/OCT, the knobs), times the same envelope and
//               gain. At 1X: equal to the bit, once the port's one departure is put on the module's voice too:
//               the DC blocker (owner, 2026-12-04; kDcBlockHz in legion_rule.hpp), the module's own kind at 2 Hz,
//               on the voice before the envelope. Each 1X case is also told against the bare module, judged by
//               its bands below 16 kHz (as 2X and up): that is what the blocker changes, and only that.
//               At 2X and up: against the bare module, the third-octave bands, which differ only where the
//               module's own aliasing was (the top) or the half-bands' fall (above 19 kHz).
// For each case: apart (the difference's RMS over the module's, dB), most (the largest single sample's
// difference), and the third-octave bands' largest difference below and above 16 kHz (as compare.cpp).

#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "legion/swarm.hpp" // the owner's (shapetaker::legion)

#include "apotheca/envelope.hpp"
#include "apotheca/legion.hpp"
#include "apotheca/legion_rule.hpp"
#include "shapetaker/legion_core.hpp" // the port's (apotheca::shapetaker::legion)
#include "shapetaker/osc_helper.hpp"  // processDCBlock: the port's blocker, put on the module's voice at 1X

namespace {

int failures = 0;
constexpr double kAllowedDb = 0.5;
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
    std::vector<float> port, module; // the left side, for the spectrum
    void see(float got, float want, bool keep) {
        const double d = static_cast<double>(got) - want;
        most = std::fmax(most, std::fabs(d));
        err += d * d, ref += static_cast<double>(want) * want;
        if (keep) port.push_back(got), module.push_back(want);
    }
};
// `equal`: the case must be the same to the bit. `told`: the bands are told, not judged, and why (a word).
void report(const char* what, const Diff& d, bool equal, bool chaos = false, const char* told = nullptr) {
    if (told) chaos = true;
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
        if (level < -kBandFloorDb) continue;
        const double db = std::fabs(10.0 * std::log10((p[i] + 1e-30) / (m[i] + 1e-30)));
        (centres[i] < 16000.0 ? low : high) = std::fmax(centres[i] < 16000.0 ? low : high, db);
    }
    const bool ok = equal ? d.err == 0.0 : (chaos || low <= kAllowedDb);
    if (!ok) ++failures;
    std::printf("%-44s apart %7.1f dB  most %.3g  bands <16k %.2f dB, 16-20k %.2f dB  %s\n", what, apart, d.most, low, high,
                ok ? (d.err == 0.0 ? "EQUAL" : (chaos ? (told ? told : "chaos") : "ok")) : "FAIL");
}

struct Case {
    const char* name;
    int note;
    float detune, mix, width, drift, coupling, feedback;
    bool lock, highpass;
    bool chaos = false; // FEEDBACK this high is chaos: worked at another rate it is another take (the module's own
                        // at 96 kHz parts from its own at 48 kHz the same way), so its bands are told, not judged
    bool dc = false;    // the module leaves DC here: against the bare module at 1X the lowest bands (25 and 31 Hz,
                        // 46 to 54 dB down) are that DC leaking through the window, which the port's blocker takes out
                        // (-3.3 and -0.2 dB there, 0.01 dB from 40 Hz up), so they are told, not judged
};
const Case kCases[] = {
    {"as it comes, C4", 60, 0.62f, 0.55f, 0.8f, 0.f, 0.f, 0.f, false, true},
    {"as it comes, A5", 81, 0.62f, 0.55f, 0.8f, 0.f, 0.f, 0.f, false, true},
    {"as it comes, C2, no highpass", 36, 0.62f, 0.55f, 0.8f, 0.f, 0.f, 0.f, false, false},
    {"DETUNE 100, MIX 90", 57, 1.f, 0.9f, 1.f, 0.f, 0.f, 0.f, false, true},
    {"DRIFT 70", 52, 0.62f, 0.55f, 0.8f, 0.7f, 0.f, 0.f, false, true},
    {"COUPLING +60 (five lock)", 60, 0.7f, 0.55f, 0.8f, 0.f, 0.6f, 0.f, false, true},
    {"COUPLING -80 (pushed apart)", 60, 0.62f, 0.55f, 0.8f, 0.f, -0.8f, 0.f, false, true},
    {"LOCK, DRIFT 40", 48, 0.9f, 0.55f, 0.8f, 0.4f, 0.f, 0.f, true, true},
    {"FEEDBACK 60", 45, 0.4f, 0.55f, 0.8f, 0.f, 0.f, 0.6f, false, true},
    {"FEEDBACK 100, COUPLING +30 (chaos)", 57, 0.55f, 0.55f, 0.8f, 0.f, 0.3f, 1.f, false, true, true},
    {"everything: DRIFT 50 COUPLING 40 FEEDBACK 50", 64, 0.7f, 0.6f, 0.9f, 0.5f, 0.4f, 0.5f, false, true},
    // Where the module leaves DC (-31 dBFS) and the port's blocker takes it out (owner, 2026-12-04).
    {"FEEDBACK 100, no highpass (the DC)", 36, 0.62f, 0.55f, 0.8f, 0.f, 0.f, 1.f, false, false, true, true},
};

template <typename Voice, typename Input, typename Settings, typename Table>
void drive(Voice& v, const Case& c, Settings& s, const Table& t, float pitchHz, float& l, float& r) {
    Input in;
    in.pitchHz = pitchHz;
    in.detune = c.detune, in.mix = c.mix, in.width = c.width, in.drift = c.drift, in.coupling = c.coupling, in.feedback = c.feedback;
    in.lock = c.lock;
    const auto f = v.process(in, s, t);
    l = f.left, r = f.right;
}

void coreCase(const Case& c) {
    const long frames = 48000 * 2;
    shapetaker::legion::DetuneTable mt;
    shapetaker::legion::EngineSettings ms;
    ms.highpass = c.highpass;
    shapetaker::legion::Voice mv;
    mv.reset(0x1E6104u);
    apotheca::shapetaker::legion::DetuneTable pt;
    apotheca::shapetaker::legion::EngineSettings ps;
    ps.highpass = c.highpass;
    apotheca::shapetaker::legion::Voice pv;
    pv.reset(0x1E6104u);
    const float hz = shapetaker::legion::kC4Hz * std::pow(2.f, (c.note - 60) / 12.f);
    Diff d;
    for (long i = 0; i < frames; ++i) {
        float ml, mr, pl, pr;
        drive<shapetaker::legion::Voice, shapetaker::legion::VoiceInput>(mv, c, ms, mt, hz, ml, mr);
        drive<apotheca::shapetaker::legion::Voice, apotheca::shapetaker::legion::VoiceInput>(pv, c, ps, pt, hz, pl, pr);
        d.see(pl, ml, true), d.see(pr, mr, false);
    }
    char what[96];
    std::snprintf(what, sizeof what, "core: %s", c.name);
    report(what, d, true);
}

// The instrument at OVERSAMPLE `os` (0..3) against the module's voice at 48 kHz, enveloped and scaled alike.
void instrumentCase(const Case& c, int os) {
    using namespace apotheca::legion;
    const long frames = 48000 * 2;
    const std::uint32_t seed = 0xA11CE5u;
    apotheca::Legion s;
    s.prepare(48000.f);
    s.setSetting(Oversample, os);
    s.setSetting(Detune, static_cast<int>(std::lround(c.detune * 100))), s.setSetting(Mix, static_cast<int>(std::lround(c.mix * 100)));
    s.setSetting(Width, static_cast<int>(std::lround(c.width * 100))), s.setSetting(Drift, static_cast<int>(std::lround(c.drift * 100)));
    s.setSetting(Coupling, static_cast<int>(std::lround(c.coupling * 100))), s.setSetting(Feedback, static_cast<int>(std::lround(c.feedback * 100)));
    s.setSetting(Lock, c.lock ? 1 : 0), s.setSetting(Highpass, c.highpass ? 1 : 0);
    s.setSetting(Attack, 30), s.setSetting(Sustain, 100), s.setSetting(Level, 0);
    s.prepare(48000.f);
    s.noteSeed(seed);
    s.noteOn(c.note, 0.9f);
    // The module: its process() for one channel (legion.cpp: V/OCT plus FREQ 0, clamped, std::pow; the knobs as
    // they are), the same seed; times the instrument's envelope and gain, in the instrument's order.
    shapetaker::legion::DetuneTable mt;
    shapetaker::legion::EngineSettings ms;
    ms.highpass = c.highpass;
    shapetaker::legion::Voice mv;
    mv.reset(seed);
    const float octaves = static_cast<float>((c.note - 60.0) / 12.0) + 0.f + 0.f / 1200.f;
    const float hz = shapetaker::legion::kC4Hz * std::pow(2.f, octaves);
    apotheca::envelope::Shape shape;
    shape.setFrom(30.f, 50.f, 100.f, 30.f, 48000.f);
    apotheca::envelope::Envelope env;
    env.on();
    const float coeff = dcBlockCoeff(48000.f);
    float inL = 0.f, outL = 0.f, inR = 0.f, outR = 0.f;
    Diff d, bare;
    for (long i = 0; i < frames; ++i) {
        float pl, pr, ml, mr;
        s.render(&pl, &pr, 1);
        drive<shapetaker::legion::Voice, shapetaker::legion::VoiceInput>(mv, c, ms, mt, hz, ml, mr);
        const float level = env.next(shape) * 0.9f;
        const float bl = apotheca::shapetaker::processDCBlock(ml, inL, outL, coeff);
        const float br = apotheca::shapetaker::processDCBlock(mr, inR, outR, coeff);
        if (os == 0) d.see(pl, bl * level * kOutputGain, true), d.see(pr, br * level * kOutputGain, false);
        else d.see(pl, ml * level * kOutputGain, true), d.see(pr, mr * level * kOutputGain, false);
        bare.see(pl, ml * level * kOutputGain, true), bare.see(pr, mr * level * kOutputGain, false);
    }
    char what[96];
    if (os == 0) {
        std::snprintf(what, sizeof what, "1X + the blocker: %s", c.name);
        report(what, d, true);
        std::snprintf(what, sizeof what, "1X, bare module: %s", c.name);
        // (No chaos at 1X: the blocker is after the voice and feeds nothing back. Only the DC case is told.)
        report(what, bare, false, false, c.dc ? "DC out" : nullptr);
        return;
    }
    std::snprintf(what, sizeof what, "%dX: %s", 1 << os, c.name);
    report(what, d, false, c.chaos);
}

} // namespace

int main() {
    for (const Case& c : kCases) coreCase(c);
    for (int os = 0; os < 4; ++os)
        for (const Case& c : kCases) instrumentCase(c, os);
    if (failures) std::printf("%d FAILED\n", failures);
    else std::printf("legion: all within\n");
    return failures ? 1 : 0;
}
