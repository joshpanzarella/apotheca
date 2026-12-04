// TORSION AGAINST THE MODULE (docs/plans/shapetaker-ports-plan.md, "TORSION").
//
// torsion.sh copies the owner's Torsion module struct out of the Shapetaker checkout unchanged (everything before the
// widgets in src/torsion.cpp), compiles it headless against fake/rack.hpp (ports and params, no window) and Rack's
// own DSP helpers (the header given: the module's decimators are Rack's sinc filters, its 2^x Rack's polynomial),
// and runs it beside Apotheca's TORSION instrument, one key against one channel. A desk tool, not a ctest: it needs
// the checkout. tests/shapetaker_test.cpp pins the port (checksums) so the suite holds it without one.
//
//   tools/shapetaker_compare/torsion.sh /path/to/shapetaker RACK_DSP_HEADER [build dir]
//
// Each case is a whole TORSION patch (torsion_rule.hpp's units); the module's knobs and menu are set from it, its
// V/OCT to the key and its GATE to 10 V (velocity 1; one case 0.4, so 4 V) for a second, then 0 V for half a second.
// The instrument's output over its gain times the velocity (LEVEL 0) is the module's volts. PHASE is RESET in every
// case (the module's phases then start at 0, as the port's) and VINTAGE off (its drift and hiss are dice: Rack's and
// the port's are different dice), but in the cases that say so, whose bands are told, not judged.
//
// For each case: apart (the difference's RMS over the module's, dB), most (the largest single sample's difference,
// volts), and the third-octave bands' largest difference below and above 16 kHz (bands within 60 dB of the loudest).
// Judged: below 16 kHz within 0.5 dB. At 1X only the 2^x differs (the house's exact one against Rack's 1e-6
// polynomial), and what the port's slot does after its tail (exact zeros, where the module's idle channel runs on).

#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "torsion_module.inc" // the owner's module (struct Torsion, global)

#include "apotheca/torsion.hpp"
#include "apotheca/torsion_rule.hpp"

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
    std::vector<float> port, module;
    void see(float got, float want, bool keep) {
        const double d = static_cast<double>(got) - want;
        most = std::fmax(most, std::fabs(d));
        err += d * d, ref += static_cast<double>(want) * want;
        if (keep) port.push_back(got), module.push_back(want);
    }
};
void report(const char* what, const Diff& d, const char* told) {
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
    const bool ok = told || low <= kAllowedDb;
    if (!ok) ++failures;
    std::printf("%-46s apart %7.1f dB  most %.3g V  bands <16k %.2f dB, 16-20k %.2f dB  %s\n", what, apart, d.most, low, high,
                ok ? (told ? told : "ok") : "FAIL");
}

// The module's knobs and menu from a TORSION patch (the inverse of torsion.cpp's toKnobs).
void configure(::Torsion& m, const int* v) {
    using namespace apotheca::torsion;
    m.params[::Torsion::COARSE_PARAM].setValue(static_cast<float>(v[Octave]));
    m.params[::Torsion::DETUNE_PARAM].setValue(detuneCents(static_cast<float>(v[Detune])));
    m.params[::Torsion::LINE_B_RATIO_PARAM].setValue(static_cast<float>(v[Ratio]));
    m.params[::Torsion::HARD_SYNC_PARAM].setValue(static_cast<float>(v[Sync]));
    m.params[::Torsion::TORSION_PARAM].setValue(v[Depth] / 100.f);
    m.params[::Torsion::SYMMETRY_PARAM].setValue(v[Symmetry] / 100.f);
    m.params[::Torsion::LINE_A_WARP_PARAM].setValue(static_cast<float>(v[ShapeA]));
    m.params[::Torsion::LINE_B_WARP_PARAM].setValue(static_cast<float>(v[ShapeB]));
    m.params[::Torsion::STAGE_RATE_PARAM].setValue(v[Time] / 100.f);
    for (int s = 0; s < kStages; ++s) {
        m.params[::Torsion::STAGE1_PARAM + s].setValue(v[Stage1 + s] / 100.f);
        m.params[::Torsion::STAGE1_RATE_PARAM + s].setValue(v[Rate1 + s] / 100.f);
    }
    m.params[::Torsion::FEEDBACK_PARAM].setValue(v[Feedback] / 100.f);
    m.params[::Torsion::SUB_LEVEL_PARAM].setValue(v[Sub] / 100.f);
    m.params[::Torsion::OSC_INTERACTION_PARAM].setValue(static_cast<float>(v[Interaction]));
    m.params[::Torsion::CHORUS_PARAM].setValue(static_cast<float>(v[Chorus]));
    m.sustainStage.store(v[SustainStage]);
    m.endStage.store(v[EndStage]);
    m.stageLoop.store(v[Loop] != 0);
    m.dcwRelationship.store(v[Relation]);
    m.dcwKeyTrackEnabled.store(v[KeyTrack] != 0);
    m.dcwVelocityEnabled.store(v[Velocity] != 0);
    m.phaseResetEnabled.store(v[Phase] != 0);
    m.setOversampleFactor(oversampleOf(v[Oversample]));
    m.feedbackSourceMode.store(v[FeedbackFrom]);
    m.vintageMode.store(v[Vintage] != 0);
}

struct Change {
    int id, value;
};
struct Case {
    const char* name;
    int note;
    std::vector<Change> changes;
    const char* told = nullptr; // bands told, not judged, and why
    float velocity = 1.f;       // the GATE's volts are gateVoltsOf(velocity); the port's output is over velocity too
};

void runCase(const char* name, int note, std::vector<int> v, const char* told, float velocity = 1.f) {
    using namespace apotheca::torsion;
    const long held = 48000, frames = 72000;
    apotheca::Torsion port;
    for (int id = 0; id < kSettings; ++id) port.setSetting(id, v[id]);
    port.prepare(48000.f);
    port.noteOn(note, velocity);

    ::Torsion m;
    configure(m, v.data());
    m.inputs[::Torsion::VOCT_INPUT].setChannels(1);
    m.inputs[::Torsion::GATE_INPUT].setChannels(1);
    m.inputs[::Torsion::VOCT_INPUT].setVoltage(octavesOf(note, 0.f));
    ::Torsion::ProcessArgs args;
    Diff d;
    for (long i = 0; i < frames; ++i) {
        if (i == held) port.noteOff(note);
        m.inputs[::Torsion::GATE_INPUT].setVoltage(i < held ? gateVoltsOf(velocity) : 0.f);
        m.process(args);
        float pl, pr;
        port.render(&pl, &pr, 1);
        d.see(pl / (kOutputGain * velocity), m.outputs[::Torsion::MAIN_L_OUTPUT].getVoltage(0), true);
        d.see(pr / (kOutputGain * velocity), m.outputs[::Torsion::MAIN_R_OUTPUT].getVoltage(0), false);
    }
    char what[128];
    std::snprintf(what, sizeof what, "%dX %s", oversampleOf(v[Oversample]), name);
    report(what, d, told);
}

std::vector<int> usual() {
    std::vector<int> v(apotheca::torsion::kSettings);
    for (int id = 0; id < apotheca::torsion::kSettings; ++id) v[id] = apotheca::torsion::settingUsual(id);
    v[apotheca::torsion::Phase] = 1;   // RESET: the phases start at 0 on both sides
    v[apotheca::torsion::Vintage] = 0; // the dice differ
    return v;
}

} // namespace

int main() {
    using namespace apotheca::torsion;
    const std::vector<Case> cases = {
        {"as it comes (no vintage)", 60, {}},
        {"as it comes, C2", 36, {}},
        {"TORSION 80, SAW PULSE both, sustain 3", 57, {{Depth, 80}, {ShapeA, kSawPulse}, {ShapeB, kSawPulse}, {SustainStage, 3}}},
        {"RESONANT, TORSION 100, C5", 72, {{Depth, 100}, {ShapeA, kResonant}, {ShapeB, kResonant}, {SustainStage, 2}}},
        {"DOUBLE / PULSE, 3:2, A > B, TORSION 70", 55, {{Depth, 70}, {ShapeA, kDouble}, {ShapeB, kPulse}, {Ratio, 2}, {Sync, kSyncAB}, {SustainStage, 4}}},
        {"B > A, 2:1, SYMMETRY 20", 50, {{Depth, 60}, {Sync, kSyncBA}, {Ratio, 3}, {Symmetry, 20}, {SustainStage, 3}}},
        {"FEEDBACK 60 (classic), TORSION 50", 48, {{Depth, 50}, {Feedback, 60}, {SustainStage, 3}}},
        {"FEEDBACK 100 (clean), SAW PULSE", 45, {{Depth, 70}, {Feedback, 100}, {FeedbackFrom, 0}, {ShapeA, kSawPulse}, {SustainStage, 3}}},
        {"CROSS MOD, OPPOSED", 60, {{Depth, 75}, {Interaction, kCrossMod}, {Relation, kOpposed}, {SustainStage, 4}}},
        {"B FOLLOWS A, A ONLY, DOUBLE", 52, {{Depth, 65}, {Interaction, kFollow}, {Relation, kAOnly}, {ShapeB, kDouble}, {SustainStage, 4}}},
        {"RING MOD, SUB 150, 3:1", 43, {{Depth, 55}, {Interaction, kRingMod}, {Sub, 150}, {Ratio, 4}, {SustainStage, 4}}},
        {"KEY TRACK, VELOCITY, B ONLY", 67, {{Depth, 85}, {KeyTrack, 1}, {Velocity, 1}, {Relation, kBOnly}, {SustainStage, 3}}},
        {"VELOCITY at 0.4, SAW PULSE", 60, {{Depth, 90}, {Velocity, 1}, {ShapeA, kSawPulse}, {SustainStage, 3}}, nullptr, 0.4f},
        {"LOOP, stage rates, TIME -40", 53, {{Depth, 90}, {Loop, 1}, {SustainStage, 4}, {Time, -40}, {Rate1, 60}, {Rate2, -30}, {Stage2, 20}}},
        {"CHORUS, DETUNE 50, SUB 60", 57, {{Depth, 60}, {Chorus, 1}, {Detune, 50}, {Sub, 60}, {SustainStage, 4}}},
        {"VINTAGE on (dice)", 60, {{Depth, 60}, {Vintage, 1}, {SustainStage, 4}}, "dice"},
    };
    for (int os = 0; os < 3; ++os)
        for (const Case& c : cases) {
            std::vector<int> v = usual();
            for (const Change& ch : c.changes) v[ch.id] = ch.value;
            v[Oversample] = os;
            runCase(c.name, c.note, v, c.told, c.velocity);
        }
    // Every preset, at its own OVERSAMPLE, PHASE RESET; VINTAGE as the preset has it (told, where on: dice).
    for (int p = 0; p < apotheca::Torsion::presetCount(); ++p) {
        const apotheca::TorsionPatch patch = apotheca::Torsion::presetPatch(p);
        std::vector<int> v(patch.value, patch.value + kSettings);
        v[Phase] = 1;
        char name[96];
        std::snprintf(name, sizeof name, "preset %s", apotheca::Torsion::presetName(p));
        runCase(name, 48, v, v[Vintage] ? "dice" : nullptr);
        v[Vintage] = 0;
        std::snprintf(name, sizeof name, "preset %s, no vintage", apotheca::Torsion::presetName(p));
        if (patch.value[Vintage]) runCase(name, 48, v, nullptr);
    }
    if (failures) std::printf("%d FAILED\n", failures);
    else std::printf("torsion: all within\n");
    return failures ? 1 : 0;
}
