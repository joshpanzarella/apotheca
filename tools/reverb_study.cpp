// The reverb study (docs/plans/reverb-quality.md): renders every REVERB type through the real engine code,
// and a candidate (`Candidate`, below, in this file only: nothing in the program uses it), so their impulse
// responses and test sounds can be measured (tools/reverb_metrics.py) and heard on a computer.
//
//   reverb_study --render DIR [NAME...]   the renders, 32-bit float stereo WAVs at 48 kHz, into DIR (only the
//                               subjects whose names start with a NAME given, and then none of section 4's)
//   reverb_study --time         what each costs on the desk, as bench times an effect (% of one core)
//   reverb_study --try DIR NAME key=value...   one candidate with its settings given as words (see tryCandidate)
//   reverb_study --one NAME     one second of noise through one of them (for callgrind: --toggle-collect='*process*')
//   reverb_study --drive ...    the drive family (DRIVE, SATURATE, FOLD, FUZZ; FILTER, DELAY and CRUSH's clicks): see that section
//   reverb_study --check        quick sanity: every render finite, sounding, and falling away (ctest: reverb_study)
//
// Changes no sound in the program: it only calls makeEffect, setOnBus, setParam and process.

#include <algorithm>
#include <cfenv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "apotheca/denormals.hpp"
#include "apotheca/effect.hpp"
#include "apotheca/effects.hpp"

using namespace apotheca;

namespace {

constexpr float kRate = 48000.f;
constexpr int kBlock = 64;

// ---- the candidate: a 16-line FDN with early echoes ------------------------------------------------------
//
//   in L, R -> pre-delay -> early echoes (8 taps a side, unrelated sides) ---------------------------+-> out
//                     \-> four short smearing stages a side -> into the 16 lines (L the even, R the odd) |
//   16 lines (each its own length, all slowly bent, read between samples) -> two shelves (highs and lows |
//   die at their own rate) -> x DECAY's share -> mixed 16 x 16 (Hadamard, energy in is energy out) -> back
//   out: left and right each all 16 lines, by two unrelated rows of signs ----------------------------+
//
// Every gain is set from the trip's length so DECAY is a real RT60 (Jot 1991), the highs above TONE's
// corner last HIGHS of it, the lows under 250 Hz LOWS of it.
struct CandidateSettings {
    int lines = 16;          // 8 or 16
    float shortestMs = 31.f; // line lengths, spread evenly on a log scale, each made a prime number of samples
    float longestMs = 113.f;
    float decay = 2.f;       // RT60, seconds, in the middle
    float cornerHz = 4000.f; // above this the tail lasts `highs` of DECAY
    float highs = 0.5f;
    float lows = 1.2f;       // under 250 Hz
    float preMs = 12.f;
    float early = 0.6f;      // early echoes' level (0: none)
    float earlyMs = 60.f;    // the early echoes are spread over this
    float bendMs = 0.25f;    // each line bent this much either way (0: none)
    float bendHz = 0.5f;     // about this fast (each line its own rate, 0.6 to 1.4 of it)
    int smears = 4;          // smearing stages a side (up to 6)
    float smearGain = 0.6f;
    bool earlyDiffused = false; // the early echoes read after the smearing (each a burst), not before it (each a click)
    bool linearReads = true; // between samples: straight lines (cheaper) or cubic
};

bool isPrime(int n) {
    if (n < 2) return false;
    for (int d = 2; d * d <= n; ++d)
        if (n % d == 0) return false;
    return true;
}

class Candidate : public Effect {
public:
    explicit Candidate(const CandidateSettings& s) : s_(s) {}
    void prepare(float sr) override {
        sr_ = sr;
        const int n = s_.lines;
        mask_ = 0;
        int ring = 64;
        const float most = s_.longestMs * 1e-3f * sr + 2.f * s_.bendMs * 1e-3f * sr + 8.f;
        while (ring < most) ring *= 2;
        mask_ = ring - 1;
        for (int i = 0; i < n; ++i) {
            const float ms = s_.shortestMs * std::pow(s_.longestMs / s_.shortestMs, n > 1 ? float(i) / float(n - 1) : 0.f);
            int len = static_cast<int>(std::lround(ms * 1e-3f * sr));
            while (!isPrime(len)) ++len;
            len_[i] = len;
            line_[i].assign(static_cast<std::size_t>(ring), 0.f);
            const double rate = 6.283185307179586 * s_.bendHz * (0.6 + 0.8 * double(i) / double(n)) / sr;
            turnC_[i] = float(std::cos(rate)), turnS_[i] = float(std::sin(rate));
            c_[i] = float(std::cos(2.3999632 * i)), sN_[i] = float(std::sin(2.3999632 * i)); // golden-angle starts
        }
        // Shuffle the lengths so neighbours in the matrix are unrelated in length (not needed for Hadamard, harmless).
        int pre = 64;
        while (pre < (100.f + s_.earlyMs) * 1e-3f * sr + 8.f) pre *= 2;
        preMask_ = pre - 1;
        for (auto& p : pre_) p.assign(static_cast<std::size_t>(pre), 0.f);
        static const float smearMs[2][6] = {{1.31f, 2.27f, 3.53f, 5.21f, 0.83f, 7.93f}, {1.43f, 2.41f, 3.71f, 5.47f, 0.89f, 8.39f}};
        for (auto& p : post_) p.assign(static_cast<std::size_t>(pre), 0.f);
        for (int c = 0; c < 2; ++c)
            for (int k = 0; k < 6; ++k) {
                smearLen_[c][k] = static_cast<int>(std::lround(smearMs[c][k] * 1e-3f * sr));
                smear_[c][k].assign(static_cast<std::size_t>(smearLen_[c][k]), 0.f);
            }
        // Early echoes: 8 taps a side over earlyMs, unevenly spread, falling off as 1/distance, signs mixed.
        std::uint32_t h = 2026u;
        for (int c = 0; c < 2; ++c)
            for (int k = 0; k < 8; ++k) {
                h = h * 1664525u + 1013904223u;
                const float jitter = float(h >> 8) / 16777216.f;
                const float t = (k + 0.3f + 0.6f * jitter) / 8.f; // 0..1
                const float ms = (s_.earlyDiffused ? 0.f : 3.f) + s_.earlyMs * t * t * 0.9f + s_.earlyMs * 0.1f * t;
                erAt_[c][k] = static_cast<int>(std::lround(((s_.earlyDiffused ? 0.f : s_.preMs) + ms) * 1e-3f * sr));
                erGain_[c][k] = ((h >> 3) & 1u ? -1.f : 1.f) * (0.9f / (1.f + ms / 8.f));
            }
        float sq = 0.f;
        for (int k = 0; k < 8; ++k) sq += erGain_[0][k] * erGain_[0][k];
        for (int c = 0; c < 2; ++c)
            for (int k = 0; k < 8; ++k) erGain_[c][k] *= s_.early / std::sqrt(sq);
        preAt_ = static_cast<int>(std::lround(s_.preMs * 1e-3f * sr));
        bendMost_ = s_.bendMs * 1e-3f * sr;
        set();
        reset();
    }
    void reset() override {
        for (int i = 0; i < s_.lines; ++i) line_[i].assign(line_[i].size(), 0.f), lp_[i] = lo_[i] = 0.f;
        for (auto& p : pre_) p.assign(p.size(), 0.f);
        for (auto& p : post_) p.assign(p.size(), 0.f);
        for (auto& side : smear_)
            for (auto& l : side) l.assign(l.size(), 0.f);
        for (auto& side : smearAt_)
            for (int& a : side) a = 0;
        at_ = 0;
    }
    void setParam(int, float) override {}
    void process(float* left, float* right, int frames) override {
        const int n = s_.lines;
        const float norm = 1.f / std::sqrt(float(n)), inGain = 1.f / std::sqrt(0.5f * float(n));
        for (int f = 0; f < frames; ++f) {
            const float inL = left[f], inR = right[f];
            pre_[0][at_ & preMask_] = inL, pre_[1][at_ & preMask_] = inR;
            float s[2] = {pre_[0][(at_ - preAt_) & preMask_], pre_[1][(at_ - preAt_) & preMask_]};
            float er[2] = {0.f, 0.f};
            if (s_.early > 0.f && !s_.earlyDiffused)
                for (int c = 0; c < 2; ++c)
                    for (int k = 0; k < 8; ++k) er[c] += erGain_[c][k] * pre_[c ^ (k & 1)][(at_ - erAt_[c][k]) & preMask_];
            const float g = s_.smearGain;
            for (int c = 0; c < 2; ++c)
                for (int k = 0; k < s_.smears; ++k) {
                    float& was = smear_[c][k][static_cast<std::size_t>(smearAt_[c][k])];
                    const float delayed = was, fed = s[c] + g * delayed;
                    was = fed;
                    s[c] = delayed - g * fed;
                    if (++smearAt_[c][k] >= smearLen_[c][k]) smearAt_[c][k] = 0;
                }
            if (s_.early > 0.f && s_.earlyDiffused) {
                post_[0][at_ & preMask_] = s[0], post_[1][at_ & preMask_] = s[1];
                for (int c = 0; c < 2; ++c)
                    for (int k = 0; k < 8; ++k) er[c] += erGain_[c][k] * post_[c ^ (k & 1)][(at_ - erAt_[c][k]) & preMask_];
            }
            float v[16];
            for (int i = 0; i < n; ++i) {
                float ago = float(len_[i]);
                if (bendMost_ > 0.f) {
                    const float c = c_[i] * turnC_[i] - sN_[i] * turnS_[i], sn = sN_[i] * turnC_[i] + c_[i] * turnS_[i];
                    c_[i] = c, sN_[i] = sn;
                    ago += bendMost_ * sn;
                }
                const int whole = static_cast<int>(ago);
                const float fr = ago - float(whole);
                const float* l = line_[i].data();
                if (s_.linearReads) {
                    const float a = l[(at_ - whole) & mask_], b = l[(at_ - whole - 1) & mask_];
                    v[i] = a + fr * (b - a);
                } else {
                    const float xm1 = l[(at_ - whole + 1) & mask_], x0 = l[(at_ - whole) & mask_], x1 = l[(at_ - whole - 1) & mask_], x2 = l[(at_ - whole - 2) & mask_];
                    const float c1 = 0.5f * (x1 - xm1), c2 = xm1 - 2.5f * x0 + 2.f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
                    v[i] = ((c3 * fr + c2) * fr + c1) * fr + x0;
                }
            }
            float outL = 0.f, outR = 0.f;
            for (int i = 0; i < n; ++i) {
                outL += kRowL[i] * v[i];
                outR += kRowR[i] * v[i];
            }
            // The two shelves and DECAY's share, each line.
            for (int i = 0; i < n; ++i) {
                lp_[i] += hiCoef_ * (v[i] - lp_[i]);
                float u = lp_[i] + hiGain_[i] * (v[i] - lp_[i]);
                lo_[i] += loCoef_ * (u - lo_[i]);
                u += (loGain_[i] - 1.f) * lo_[i];
                v[i] = u * gain_[i];
            }
            // Hadamard, in place (log2 n butterflies).
            for (int span = 1; span < n; span *= 2)
                for (int i = 0; i < n; i += 2 * span)
                    for (int j = i; j < i + span; ++j) {
                        const float a = v[j], b = v[j + span];
                        v[j] = a + b, v[j + span] = a - b;
                    }
            for (int i = 0; i < n; ++i) {
                const float fed = (i & 1 ? s[1] : s[0]) * inGain * kInSign[i];
                line_[i][at_ & mask_] = v[i] * norm + fed;
            }
            ++at_;
            if ((at_ & 4095) == 0)
                for (int i = 0; i < n; ++i) {
                    const float r = 1.f / std::sqrt(c_[i] * c_[i] + sN_[i] * sN_[i]);
                    c_[i] *= r, sN_[i] *= r;
                }
            left[f] = er[0] + outGain_ * outL * norm;
            right[f] = er[1] + outGain_ * outR * norm;
        }
    }

private:
    void set() {
        const float lowHz = 250.f;
        hiCoef_ = 1.f - std::exp(-6.2831853f * s_.cornerHz / sr_);
        loCoef_ = 1.f - std::exp(-6.2831853f * lowHz / sr_);
        for (int i = 0; i < s_.lines; ++i) {
            const float trip = -6.9077553f * float(len_[i]) / (sr_ * s_.decay);
            gain_[i] = std::exp(trip);
            hiGain_[i] = std::exp(trip * (1.f / s_.highs - 1.f));
            loGain_[i] = std::exp(trip * (1.f / s_.lows - 1.f));
        }
        outGain_ = 0.7f * std::pow(2.f / s_.decay, 0.5f); // a held sound about as loud at any DECAY (by ear of the maths, not tuned)
    }
    static constexpr float kRowL[16] = {1, 1, 1, 1, 1, 1, 1, 1, -1, -1, -1, -1, -1, -1, -1, -1};
    static constexpr float kRowR[16] = {1, -1, 1, -1, -1, 1, -1, 1, 1, -1, 1, -1, -1, 1, -1, 1};
    static constexpr float kInSign[16] = {1, 1, -1, -1, 1, -1, 1, -1, -1, 1, 1, -1, -1, -1, 1, 1};
    CandidateSettings s_;
    float sr_ = 48000.f;
    std::vector<float> line_[16], pre_[2], post_[2], smear_[2][6];
    int len_[16] = {}, mask_ = 0, preMask_ = 0, preAt_ = 0, at_ = 0;
    int smearLen_[2][6] = {}, smearAt_[2][6] = {};
    int erAt_[2][8] = {};
    float erGain_[2][8] = {};
    float lp_[16] = {}, lo_[16] = {}, gain_[16] = {}, hiGain_[16] = {}, loGain_[16] = {};
    float hiCoef_ = 0.f, loCoef_ = 0.f, outGain_ = 1.f, bendMost_ = 0.f;
    float c_[16] = {}, sN_[16] = {}, turnC_[16] = {}, turnS_[16] = {};
};
constexpr float Candidate::kRowL[16];
constexpr float Candidate::kRowR[16];
constexpr float Candidate::kInSign[16];

// ---- what is rendered -----------------------------------------------------------------------------------

struct Subject {
    std::string name;                         // file name stem
    std::function<std::unique_ptr<Effect>()> make; // a fresh one, on a bus (wet only, MIX full)
};

std::unique_ptr<Effect> engineReverb(EffectKind kind, std::vector<std::pair<int, float>> settings, bool bus = true) {
    std::unique_ptr<Effect> fx = makeEffect(kind, kRate, 120.f);
    if (bus) fx->setOnBus(true);
    const int mix = effectMixParam(kind);
    if (bus && mix >= 0) fx->setParam(mix, 1.f);
    for (const auto& s : settings) fx->setParam(s.first, s.second);
    return fx;
}

std::unique_ptr<Effect> candidate(const CandidateSettings& s) {
    std::unique_ptr<Effect> fx(new Candidate(s));
    fx->prepare(kRate);
    return fx;
}

// The settings below were found with --try (docs/plans/reverb-quality.md, "The candidate"): six smearing stages
// before the lines, the early echoes read after them, bends of 0.15 ms.
CandidateSettings candHall() {
    CandidateSettings s;
    s.shortestMs = 19.f, s.longestMs = 89.f, s.smears = 6, s.smearGain = 0.65f, s.earlyDiffused = true;
    s.early = 0.15f, s.earlyMs = 40.f, s.bendMs = 0.15f;
    return s;
}
CandidateSettings candRoom() {
    CandidateSettings s;
    s.shortestMs = 11.f, s.longestMs = 47.f, s.decay = 0.8f, s.cornerHz = 5000.f, s.highs = 0.6f, s.lows = 1.1f;
    s.preMs = 3.f, s.early = 0.25f, s.earlyMs = 25.f, s.bendMs = 0.2f, s.smears = 6, s.smearGain = 0.65f, s.earlyDiffused = true;
    return s;
}
CandidateSettings candHall8() {
    CandidateSettings s = candHall();
    s.lines = 8;
    return s;
}

std::vector<Subject> subjects() {
    using K = EffectKind;
    std::vector<Subject> out;
    // ROOM (REVERB): SIZE, DAMPING, MIX. (Until 2026-12-01 the old Schroeder REVERB, whose SIZE was only how long it rang.)
    out.push_back({"room_default", [] { return engineReverb(K::Reverb, {}); }});
    out.push_back({"room_size0", [] { return engineReverb(K::Reverb, {{0, 0.f}}); }});
    out.push_back({"room_size30", [] { return engineReverb(K::Reverb, {{0, 0.3f}}); }});
    out.push_back({"room_size100", [] { return engineReverb(K::Reverb, {{0, 1.f}}); }});
    out.push_back({"room_damp0", [] { return engineReverb(K::Reverb, {{1, 0.f}}); }});
    out.push_back({"room_damp100", [] { return engineReverb(K::Reverb, {{1, 1.f}}); }});
    // HALL: SIZE, DECAY, TONE, MIX. Its default DECAY reads 2.0 S.
    out.push_back({"hall_default", [] { return engineReverb(K::Hall, {}); }});
    out.push_back({"hall_size0", [] { return engineReverb(K::Hall, {{0, 0.f}}); }});
    out.push_back({"hall_size20", [] { return engineReverb(K::Hall, {{0, 0.2f}}); }});
    out.push_back({"hall_size100", [] { return engineReverb(K::Hall, {{0, 1.f}}); }});
    out.push_back({"hall_tone0", [] { return engineReverb(K::Hall, {{2, 0.f}}); }});
    out.push_back({"hall_tone80", [] { return engineReverb(K::Hall, {{2, 0.8f}}); }});
    out.push_back({"hall_tone100", [] { return engineReverb(K::Hall, {{2, 1.f}}); }});
    out.push_back({"hall_decay6s", [] { return engineReverb(K::Hall, {{1, 0.7088f}}); }}); // 0.3 * 66.7^0.7088 = 5.9 s
    // The rest of the family, at their usual settings.
    out.push_back({"plate_default", [] { return engineReverb(K::Plate, {}); }});
    out.push_back({"spring_default", [] { return engineReverb(K::Spring, {}); }});
    out.push_back({"bloom_default", [] { return engineReverb(K::Bloom, {}); }});
    out.push_back({"shimmer_default", [] { return engineReverb(K::Shimmer, {}); }});
    // BLOOM's swell at its corners (BLOOM 0.05, 0.27, 1.7 and 4 s; DECAY 3.0 s) and its tail at a long DECAY, and
    // SHIMMER at none, full, full and bright (for the fold-back), and long (2026-12-01, docs/plans/reverb-quality.md,
    // "BLOOM and SHIMMER as built").
    out.push_back({"bloom_b0", [] { return engineReverb(K::Bloom, {{0, 0.f}}); }});
    out.push_back({"bloom_b40", [] { return engineReverb(K::Bloom, {{0, 0.4f}}); }});
    out.push_back({"bloom_b80", [] { return engineReverb(K::Bloom, {{0, 0.8f}}); }});
    out.push_back({"bloom_b100", [] { return engineReverb(K::Bloom, {{0, 1.f}}); }});
    out.push_back({"bloom_decay8s", [] { return engineReverb(K::Bloom, {{0, 0.2f}, {1, 0.8f}}); }});
    out.push_back({"shimmer_s0", [] { return engineReverb(K::Shimmer, {{0, 0.f}}); }});
    out.push_back({"shimmer_s100", [] { return engineReverb(K::Shimmer, {{0, 1.f}}); }});
    out.push_back({"shimmer_bright", [] { return engineReverb(K::Shimmer, {{0, 1.f}, {2, 1.f}}); }});
    out.push_back({"shimmer_decay8s", [] { return engineReverb(K::Shimmer, {{1, 0.8f}}); }});
    // The candidate, in this file only.
    out.push_back({"cand_hall16", [] { return candidate(candHall()); }});
    out.push_back({"cand_room16", [] { return candidate(candRoom()); }});
    out.push_back({"cand_hall8", [] { return candidate(candHall8()); }});
    return out;
}

// ---- the sounds -----------------------------------------------------------------------------------------

struct Stereo {
    std::vector<float> l, r;
    explicit Stereo(std::size_t n = 0) : l(n, 0.f), r(n, 0.f) {}
};

std::uint32_t gSeed = 1u;
float noise() {
    gSeed = gSeed * 1664525u + 1013904223u;
    return static_cast<float>(static_cast<std::int32_t>(gSeed >> 8) - 8388608) / 8388608.f;
}

Stereo impulse(double seconds) {
    Stereo s(static_cast<std::size_t>(seconds * kRate));
    s.l[0] = s.r[0] = 1.f;
    return s;
}
Stereo snare(double seconds) { // a body of 185 and 330 Hz and a noise burst, centred, 0.8 at its peak
    Stereo s(static_cast<std::size_t>(seconds * kRate));
    gSeed = 77u;
    for (std::size_t i = 0; i < static_cast<std::size_t>(0.4 * kRate); ++i) {
        const double t = i / double(kRate);
        const double body = 0.5 * std::exp(-t / 0.045) * (std::sin(6.2831853 * 185 * t) + 0.6 * std::sin(6.2831853 * 330 * t));
        const double rattle = 0.45 * std::exp(-t / 0.09) * noise();
        const float v = static_cast<float>(0.8 * (body + rattle) * (i < 48 ? i / 48.0 : 1.0));
        s.l[i] = s.r[i] = v;
    }
    return s;
}
Stereo chord(double seconds) { // C3 E3 G3 C4, band-limited saws, held 2 s then let go (5 ms fades), centred
    Stereo s(static_cast<std::size_t>(seconds * kRate));
    const double notes[4] = {130.81, 164.81, 196.0, 261.63};
    const std::size_t held = static_cast<std::size_t>(2.0 * kRate), fade = static_cast<std::size_t>(0.005 * kRate);
    for (std::size_t i = 0; i < held + fade && i < s.l.size(); ++i) {
        const double t = i / double(kRate);
        double v = 0.0;
        for (double f : notes)
            for (int h = 1; h * f < 18000.0; ++h) v += std::sin(6.2831853 * h * f * t) / h;
        double env = 1.0;
        if (i < fade) env = double(i) / fade;
        if (i >= held) env = 1.0 - double(i - held) / fade;
        s.l[i] = s.r[i] = static_cast<float>(0.09 * v * env);
    }
    return s;
}
Stereo sine(double seconds, double hz, double held, float level) {
    Stereo s(static_cast<std::size_t>(seconds * kRate));
    for (std::size_t i = 0; i < static_cast<std::size_t>(held * kRate) && i < s.l.size(); ++i)
        s.l[i] = s.r[i] = level * static_cast<float>(std::sin(6.283185307179586 * hz * i / kRate));
    return s;
}
Stereo whiteNoise(double seconds, double held, float level) {
    Stereo s(static_cast<std::size_t>(seconds * kRate));
    gSeed = 5u;
    for (std::size_t i = 0; i < static_cast<std::size_t>(held * kRate) && i < s.l.size(); ++i) s.l[i] = s.r[i] = level * noise();
    return s;
}

Stereo run(Effect& fx, const Stereo& in) {
    Stereo out = in;
    for (std::size_t at = 0; at < out.l.size(); at += kBlock) {
        const int n = static_cast<int>(out.l.size() - at < std::size_t(kBlock) ? out.l.size() - at : std::size_t(kBlock));
        fx.process(out.l.data() + at, out.r.data() + at, n);
    }
    return out;
}

bool writeWav(const std::string& path, const Stereo& s) {
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const std::uint32_t frames = static_cast<std::uint32_t>(s.l.size()), data = frames * 8;
    auto u32 = [&](std::uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](std::uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f), u32(36 + data), std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16), u16(3), u16(2), u32(48000), u32(48000 * 8), u16(8), u16(32);
    std::fwrite("data", 1, 4, f), u32(data);
    for (std::uint32_t i = 0; i < frames; ++i) std::fwrite(&s.l[i], 4, 1, f), std::fwrite(&s.r[i], 4, 1, f);
    return std::fclose(f) == 0;
}

// ---- the other effects: what tools/reverb_metrics.py measures for the quick pass (section 4) --------------

struct Other {
    std::string name;
    EffectKind kind;
    std::vector<std::pair<int, float>> settings;
    std::string test; // "alias" (a 4987 Hz sine at 0.8), "spur" (a 1 kHz sine at 0.5, wet), "zip" (a setting jumped), "hf" (white noise: the top's loss)
    int jump = -1;
    float from = 0.f, to = 0.f;
};

std::vector<Other> others() {
    using K = EffectKind;
    std::vector<Other> out;
    for (K k : {K::Drive, K::Saturate, K::Fold, K::Fuzz, K::Crush, K::Wear}) out.push_back({std::string("alias_") + effectInfo(k).word, k, {}, "alias"});
    out.push_back({"alias_drive_full", K::Drive, {{0, 1.f}}, "alias"});
    out.push_back({"alias_saturate_hard", K::Saturate, {{1, 0.9f}, {0, 0.8f}}, "alias"});
    for (K k : {K::Chorus, K::Flanger, K::Phaser, K::Ensemble, K::Tremolo, K::Tape, K::Ping, K::Delay, K::Dub, K::Pitch, K::Wah})
        out.push_back({std::string("spur_") + effectInfo(k).word, k, {}, "spur"});
    for (K k : {K::Tape, K::Ping, K::Delay, K::Chorus, K::Flanger, K::Ensemble, K::Dub}) out.push_back({std::string("hf_") + effectInfo(k).word, k, {}, "hf"});
    // A setting jumped from one end to the other in one block (as a MOD's step or a scene change can), under a held sine.
    out.push_back({"zip_filter_cutoff", K::Filter, {}, "zip", 0, 0.3f, 0.8f});
    out.push_back({"zip_drive_drive", K::Drive, {}, "zip", 0, 0.1f, 0.8f});
    out.push_back({"zip_delay_mix", K::Delay, {}, "zip", 3, 0.f, 1.f});
    out.push_back({"zip_reverb_mix", K::Reverb, {}, "zip", 2, 0.f, 1.f});
    out.push_back({"zip_reverb_size", K::Reverb, {}, "zip", 0, 0.1f, 0.9f});
    out.push_back({"zip_reverb_damping", K::Reverb, {}, "zip", 1, 0.1f, 0.9f});
    out.push_back({"zip_hall_size", K::Hall, {}, "zip", 0, 0.1f, 0.9f});
    out.push_back({"zip_hall_decay", K::Hall, {}, "zip", 1, 0.1f, 0.9f});
    out.push_back({"zip_hall_mix", K::Hall, {}, "zip", 3, 0.f, 1.f});
    out.push_back({"zip_crush_bits", K::Crush, {}, "zip", 0, 0.2f, 0.9f});
    out.push_back({"zip_hall_tone", K::Hall, {}, "zip", 2, 0.2f, 0.9f});
    for (int p = 0; p < 4; ++p) {
        const char* bloom[4] = {"bloom", "decay", "tone", "mix"};
        const char* shimmer[4] = {"shimmer", "decay", "tone", "mix"};
        out.push_back({std::string("zip_bloom_") + bloom[p], K::Bloom, {}, "zip", p, p == 3 ? 0.f : 0.1f, p == 3 ? 1.f : 0.9f});
        out.push_back({std::string("zip_shimmer_") + shimmer[p], K::Shimmer, {}, "zip", p, p == 3 ? 0.f : 0.1f, p == 3 ? 1.f : 0.9f});
    }
    out.push_back({"zip_eq_low", K::Eq, {}, "zip", 0, 0.2f, 0.9f});
    out.push_back({"zip_band_gain", K::Band, {}, "zip", 1, 0.2f, 0.9f});
    out.push_back({"zip_tremolo_depth", K::Tremolo, {}, "zip", 1, 0.1f, 0.9f});
    out.push_back({"zip_comp_amount", K::Comp, {}, "zip", 0, 0.1f, 0.9f});
    out.push_back({"zip_chorus_depth", K::Chorus, {}, "zip", 1, 0.1f, 0.9f});
    out.push_back({"zip_saturate_drive", K::Saturate, {}, "zip", 0, 0.1f, 0.9f});
    return out;
}

Stereo renderOther(const Other& o) {
    std::unique_ptr<Effect> fx = makeEffect(o.kind, kRate, 120.f);
    const int mix = effectMixParam(o.kind);
    const bool wet = o.test == "spur" || o.test == "hf";
    if (wet && mix >= 0) fx->setParam(mix, 1.f);
    for (const auto& s : o.settings) fx->setParam(s.first, s.second);
    if (o.test == "zip") fx->setParam(o.jump, o.from);
    Stereo in = o.test == "alias" ? sine(2.0, 4987.0, 2.0, 0.8f) : o.test == "hf" ? whiteNoise(4.0, 4.0, 0.3f) : sine(o.test == "zip" ? 2.0 : 4.0, o.test == "zip" ? 220.0 : 1000.0, 9.0, 0.5f);
    Stereo out = in;
    const std::size_t jumpAt = static_cast<std::size_t>(1.0 * kRate);
    for (std::size_t at = 0; at < out.l.size(); at += kBlock) {
        if (o.test == "zip" && at == jumpAt) fx->setParam(o.jump, o.to);
        const int n = static_cast<int>(out.l.size() - at < std::size_t(kBlock) ? out.l.size() - at : std::size_t(kBlock));
        fx->process(out.l.data() + at, out.r.data() + at, n);
    }
    return out;
}

// ---- the drive family (docs/plans/drive-quality.md) -----------------------------------------------------
//
//   reverb_study --drive               the drive family's table: aliasing, DC, level, clicks, small numbers, block
//                                      cuts, sleep and cost; FILTER, DELAY and CRUSH for the clicks and the rules
//   reverb_study --drive-heard DIR TAG a bass line, a guitar-like chord and a drum loop through each type at three
//                                      amounts, one file each, as DIR/NAME_SOUND_TAG.wav (16-bit, 6 dB down: TAG old or new)
//   reverb_study --drive-one NAME      four seconds of the bass line through one (callgrind, the whole run: less `none`'s count)
//
// Aliasing is read as a waveshaper's tones that are not its sine's harmonics, added up, against the harmonics
// added up ("inharmonic", dB): a sine of a whole number of hertz, one second of it read once it has settled, so
// every harmonic is measured exactly. The pitches are primes, so what folds back lands between the harmonics.

struct DriveSubject {
    std::string name;
    EffectKind kind;
    std::vector<std::pair<int, float>> settings; // on top of its usual settings
    int amount;                                   // the setting that says how hard: DRIVE, FUZZ
    int tone;                                     // the setting opened for the aliasing table (-1: none)
};

std::vector<DriveSubject> driveSubjects() {
    using K = EffectKind;
    return {
        {"drive", K::Drive, {}, 0, 1},
        {"saturate_tape", K::Saturate, {{1, 0.1f}}, 0, 2},
        {"saturate_tube", K::Saturate, {{1, 0.35f}}, 0, 2},
        {"saturate_fold", K::Saturate, {{1, 0.6f}}, 0, 2},
        {"saturate_hard", K::Saturate, {{1, 0.9f}}, 0, 2},
        {"fold", K::Fold, {}, 0, 2},
        {"fold_sym50", K::Fold, {{1, 0.75f}}, 0, 2},
        {"fuzz", K::Fuzz, {}, 0, -1},
    };
}

// `open`: TONE all the way up (FUZZ: GATE off), so the table reads the curve, not the tone after it.
std::unique_ptr<Effect> driveMake(const DriveSubject& s, float amount, bool open) {
    std::unique_ptr<Effect> fx = makeEffect(s.kind, kRate, 120.f);
    for (const auto& p : s.settings) fx->setParam(p.first, p.second);
    if (open && s.tone >= 0) fx->setParam(s.tone, 1.f);
    if (open && s.kind == EffectKind::Fuzz) fx->setParam(2, 0.f);
    if (amount >= 0.f) fx->setParam(s.amount, amount);
    return fx;
}

// One frequency's size in `n` samples (a whole number of its cycles), by a turning pointer in double.
double sizeAtHz(const float* v, std::size_t n, double hz) {
    const double w = 6.283185307179586 * hz / kRate, c = std::cos(w), s = std::sin(w);
    double re = 1.0, im = 0.0, sr = 0.0, si = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        sr += v[i] * re, si += v[i] * im;
        const double nr = re * c - im * s;
        im = re * s + im * c, re = nr;
        if ((i & 4095) == 4095) { // keep it on the circle
            const double m = 1.0 / std::sqrt(re * re + im * im);
            re *= m, im *= m;
        }
    }
    return 2.0 * std::sqrt(sr * sr + si * si) / static_cast<double>(n);
}
double dbOf(double ratio) { return ratio > 1e-30 ? 20.0 * std::log10(ratio) : -600.0; }
// What is not a harmonic of `hz`, against the harmonics, in dB (the mean taken off first).
double inharmonicDb(const float* v, std::size_t n, int hz) {
    double mean = 0.0, total = 0.0, harmonic = 0.0;
    for (std::size_t i = 0; i < n; ++i) mean += v[i];
    mean /= static_cast<double>(n);
    for (std::size_t i = 0; i < n; ++i) total += (v[i] - mean) * (v[i] - mean);
    total /= static_cast<double>(n);
    for (int k = 1; k * hz < 24000; ++k) {
        const double a = sizeAtHz(v, n, static_cast<double>(k) * hz);
        harmonic += 0.5 * a * a;
    }
    const double rest = total - harmonic;
    return rest > 0.0 && harmonic > 0.0 ? 10.0 * std::log10(rest / harmonic) : -600.0;
}

// Below 18 kHz only: an eight-pole Butterworth low-pass run forward and back (sixteen poles, no lateness), in
// double. What folds back above 18 kHz is not heard (and the half-band stage only partly stops it there).
std::vector<float> under18k(const float* v, std::size_t n) {
    std::vector<double> y(v, v + n);
    const double q[4] = {0.50979558, 0.60134489, 0.89997622, 2.56291545};
    const double w = 6.283185307179586 * 18000.0 / kRate, cw = std::cos(w), sw = std::sin(w);
    for (int pass = 0; pass < 2; ++pass) {
        for (double qq : q) {
            const double alpha = sw / (2.0 * qq), a0 = 1.0 + alpha;
            const double b0 = (1.0 - cw) / 2.0 / a0, b1 = (1.0 - cw) / a0, b2 = b0, a1 = -2.0 * cw / a0, a2 = (1.0 - alpha) / a0;
            double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
            for (double& s : y) {
                const double o = b0 * s + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
                x2 = x1, x1 = s, y2 = y1, y1 = o, s = o;
            }
        }
        std::reverse(y.begin(), y.end());
    }
    return std::vector<float>(y.begin(), y.end());
}
// inharmonicDb, below 18 kHz: a second of a two-second render from 0.75 s, filtered whole first (so its edges are far).
double inharmonicUnder18k(const std::vector<float>& out, int hz) {
    const std::vector<float> f = under18k(out.data(), out.size());
    return inharmonicDb(f.data() + 36000, 48000, hz); // (0.75 to 1.75 s: away from both ends, where the filter starts)
}

Stereo runCut(Effect& fx, const Stereo& in, int block = kBlock) { // as run(), any block length
    Stereo out = in;
    for (std::size_t at = 0; at < out.l.size(); at += static_cast<std::size_t>(block)) {
        const int n = static_cast<int>(out.l.size() - at < std::size_t(block) ? out.l.size() - at : std::size_t(block));
        fx.process(out.l.data() + at, out.r.data() + at, n);
    }
    return out;
}

// ---- the musical sounds: a bass line, a guitar-like chord, a drum loop (120 BPM, 4 s: two bars) ----

double rmsOf(const std::vector<float>& v, std::size_t from = 0, std::size_t to = static_cast<std::size_t>(-1)) {
    if (to > v.size()) to = v.size();
    double e = 0.0;
    for (std::size_t i = from; i < to; ++i) e += double(v[i]) * v[i];
    return to > from ? std::sqrt(e / double(to - from)) : 0.0;
}

Stereo bassLine(double seconds = 4.0) { // eighths of a saw bass (polyBLEP), A minor, a low-pass at 1.5 kHz, 0.5 at its peak
    Stereo s(static_cast<std::size_t>(seconds * kRate));
    const double notes[16] = {55.0, 55.0, 65.41, 55.0, 82.41, 55.0, 49.0, 55.0, 55.0, 55.0, 65.41, 73.42, 82.41, 73.42, 65.41, 49.0};
    const std::size_t eighth = static_cast<std::size_t>(0.25 * kRate);
    double phase = 0.0, lp = 0.0;
    const double k = 1.0 - std::exp(-6.283185307179586 * 1500.0 / kRate);
    for (std::size_t i = 0; i < s.l.size(); ++i) {
        const std::size_t n = i / eighth, into = i % eighth;
        const double dt = notes[n % 16] / kRate;
        phase += dt;
        if (phase >= 1.0) phase -= 1.0;
        double v = 2.0 * phase - 1.0;
        if (phase < dt) { const double t = phase / dt; v -= t + t - t * t - 1.0; }
        else if (phase > 1.0 - dt) { const double t = (phase - 1.0) / dt; v -= t * t + t + t + 1.0; }
        const double t = into / kRate, env = (into < 48 ? into / 48.0 : 1.0) * std::exp(-t / 0.35) * (into > eighth - 96 ? double(eighth - into) / 96.0 : 1.0);
        lp += k * (v * env - lp);
        s.l[i] = s.r[i] = static_cast<float>(0.55 * lp);
    }
    return s;
}
Stereo guitarChord(double seconds = 4.0) { // E major strummed down on each bar's first beat and third (Karplus-Strong strings)
    Stereo s(static_cast<std::size_t>(seconds * kRate));
    const double strings[6] = {82.41, 123.47, 164.81, 207.65, 246.94, 329.63};
    std::uint32_t seed = 31u;
    for (int strum = 0; strum < static_cast<int>(seconds); ++strum)
        for (int k = 0; k < 6; ++k) {
            const std::size_t start = static_cast<std::size_t>((strum + 0.012 * k) * kRate);
            const double len = kRate / strings[k];
            const int whole = static_cast<int>(len);
            const double frac = len - whole;
            std::vector<double> line(static_cast<std::size_t>(whole) + 2);
            for (double& v : line) { seed = seed * 1664525u + 1013904223u; v = (static_cast<double>(seed >> 8) / 8388608.0 - 1.0); }
            double was = 0.0;
            std::size_t at = 0;
            for (std::size_t i = start; i < s.l.size() && i < start + static_cast<std::size_t>(0.98 * kRate); ++i) {
                const std::size_t a = at, b = (at + 1) % line.size();
                const double out = line[a] * (1.0 - frac) + line[b] * frac;
                const double next = 0.4985 * (out + was);
                was = out;
                line[at] = next;
                at = b;
                const double tail = i > start + static_cast<std::size_t>(0.9 * kRate) ? double(start + static_cast<std::size_t>(0.98 * kRate) - i) / (0.08 * kRate) : 1.0;
                s.l[i] += static_cast<float>(0.11 * out * tail);
            }
        }
    for (std::size_t i = 0; i < s.l.size(); ++i) s.r[i] = s.l[i];
    return s;
}
Stereo drumLoop(double seconds = 4.0) { // kick on 1 and 3, snare on 2 and 4, a closed hat on every eighth
    Stereo s(static_cast<std::size_t>(seconds * kRate));
    gSeed = 909u;
    const std::size_t beat = static_cast<std::size_t>(0.5 * kRate);
    for (std::size_t b = 0; b * beat < s.l.size(); ++b) {
        for (std::size_t i = 0; i < beat && b * beat + i < s.l.size(); ++i) {
            const double t = i / kRate;
            double v = 0.0;
            if (b % 2 == 0) v += 0.8 * std::exp(-t / 0.22) * std::sin(6.283185307179586 * (50.0 * t + 100.0 * 0.03 * (1.0 - std::exp(-t / 0.03))));
            else v += 0.5 * std::exp(-t / 0.06) * std::sin(6.283185307179586 * 185.0 * t) + 0.35 * std::exp(-t / 0.09) * noise();
            const std::size_t half = i % (beat / 2);
            static double hatWas = 0.0;
            const double n = noise(), hat = n - hatWas;
            hatWas = n;
            v += 0.12 * std::exp(-(half / kRate) / 0.018) * hat;
            s.l[b * beat + i] += static_cast<float>(v * (i < 24 ? i / 24.0 : 1.0));
        }
    }
    for (std::size_t i = 0; i < s.l.size(); ++i) s.r[i] = s.l[i];
    return s;
}

bool writeWav16(const std::string& path, const Stereo& s, float gain = 0.5f) {
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const std::uint32_t frames = static_cast<std::uint32_t>(s.l.size()), data = frames * 4;
    auto u32 = [&](std::uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](std::uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f), u32(36 + data), std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16), u16(1), u16(2), u32(48000), u32(48000 * 4), u16(4), u16(16);
    std::fwrite("data", 1, 4, f), u32(data);
    for (std::uint32_t i = 0; i < frames; ++i)
        for (float v : {s.l[i], s.r[i]}) {
            const float x = std::fmax(-1.f, std::fmin(1.f, v * gain));
            const std::int16_t q = static_cast<std::int16_t>(std::lround(x * 32767.f));
            std::fwrite(&q, 2, 1, f);
        }
    return std::fclose(f) == 0;
}

// ---- the readers ----

// A high-pass at 5 kHz (eight poles, Butterworth, in double): what a click is heard as.
std::vector<double> above5k(const std::vector<float>& x) {
    std::vector<double> y(x.begin(), x.end());
    const double q[4] = {0.50979558, 0.60134489, 0.89997622, 2.56291545};
    const double w = 6.283185307179586 * 5000.0 / kRate, cw = std::cos(w), sw = std::sin(w);
    for (double qq : q) {
        const double alpha = sw / (2.0 * qq), a0 = 1.0 + alpha;
        const double b0 = (1.0 + cw) / 2.0 / a0, b1 = -(1.0 + cw) / a0, b2 = b0, a1 = -2.0 * cw / a0, a2 = (1.0 - alpha) / a0;
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        for (double& v : y) {
            const double o = b0 * v + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1, x1 = v, y2 = y1, y1 = o, v = o;
        }
    }
    return y;
}
// The loudest 5 ms above 5 kHz in [a, b) seconds, as a mean square.
double loudest5ms(const std::vector<double>& h, double a, double b) {
    const std::size_t w = static_cast<std::size_t>(0.005 * kRate);
    double most = 0.0;
    for (std::size_t at = static_cast<std::size_t>(a * kRate); at + w <= static_cast<std::size_t>(b * kRate) && at + w <= h.size(); at += w) {
        double e = 0.0;
        for (std::size_t i = at; i < at + w; ++i) e += h[i] * h[i];
        most = std::fmax(most, e / double(w));
    }
    return most;
}
struct Zip { double overSteady, ofSine; };
// One setting jumped from `from` to `to` at 1 s (a block's start), under a 220 Hz sine at 0.5: the loudest 5 ms
// above 5 kHz in the 50 ms after, in dB over the louder of the steady sound before and after (as reverb_metrics'
// other_zip), and against the sine's own power.
Zip zipOf(EffectKind kind, int param, float from, float to) {
    std::unique_ptr<Effect> fx = makeEffect(kind, kRate, 120.f);
    fx->setParam(param, from);
    Stereo io = sine(2.0, 220.0, 2.0, 0.5f);
    for (std::size_t i = 0; i < 4800; ++i) { // faded in over 100 ms: a DELAY's echo of the start is not a click of the jump
        const float w = static_cast<float>(i) / 4800.f, g = w * w * (3.f - 2.f * w);
        io.l[i] *= g, io.r[i] *= g;
    }
    for (std::size_t at = 0; at < io.l.size(); at += kBlock) {
        if (at == 48000) fx->setParam(param, to);
        fx->process(io.l.data() + at, io.r.data() + at, kBlock);
    }
    const std::vector<double> h = above5k(io.l);
    const double burst = loudest5ms(h, 1.0, 1.05), steady = std::fmax(loudest5ms(h, 0.4, 0.95), loudest5ms(h, 1.3, 1.9));
    return {10.0 * std::log10((burst + 1e-30) / std::fmax(steady, 1e-14)), 10.0 * std::log10((burst + 1e-30) / 0.125)};
}

// Numbers too small to hold, with flush-to-zero off: a click, then a burst of the bass line, then silence; seen or not.
bool makesTooSmall(const std::function<std::unique_ptr<Effect>()>& make) {
    const bool was = flushDenormals(false);
    std::unique_ptr<Effect> fx = make();
    Stereo io(static_cast<std::size_t>(12.0 * kRate));
    io.l[0] = io.r[0] = 1.f;
    const Stereo bass = bassLine(1.0);
    for (std::size_t i = 0; i < bass.l.size(); ++i) io.l[48000 + i] = bass.l[i], io.r[48000 + i] = -bass.r[i];
    std::feclearexcept(FE_UNDERFLOW);
    io = runCut(*fx, io);
    const bool seen = std::fetestexcept(FE_UNDERFLOW) != 0;
    flushDenormals(was);
    return seen;
}
// The same to the bit however it is cut into blocks (64 against 1 to 61 in turn), a setting jumped part way.
bool sameCut(EffectKind kind, int param, float to) {
    const Stereo in = bassLine(3.0);
    Stereo outs[2];
    for (int way = 0; way < 2; ++way) {
        std::unique_ptr<Effect> fx = makeEffect(kind, kRate, 120.f);
        Stereo io = in;
        const std::size_t turn = 72017;
        bool turned = false;
        for (std::size_t at = 0, n = way ? 1 : 64; at < io.l.size(); at += n, n = way ? n % 61 + 1 : 64) {
            if (at + n > io.l.size()) n = io.l.size() - at;
            if (!turned && at + n > turn) n = turn - at;
            fx->process(io.l.data() + at, io.r.data() + at, static_cast<int>(n));
            if (!turned && at + n == turn) fx->setParam(param, to), turned = true;
        }
        outs[way] = io;
    }
    return outs[0].l == outs[1].l && outs[0].r == outs[1].r;
}
// Seconds after the end of a 1 s burst of the bass line until what comes out is exact zeros for good (up to 30 s).
double silentAfter(EffectKind kind) {
    std::unique_ptr<Effect> fx = makeEffect(kind, kRate, 120.f);
    Stereo io(static_cast<std::size_t>(31.0 * kRate));
    const Stereo bass = bassLine(1.0);
    for (std::size_t i = 0; i < bass.l.size(); ++i) io.l[i] = bass.l[i], io.r[i] = bass.r[i];
    io = runCut(*fx, io);
    std::size_t last = 0;
    for (std::size_t i = 0; i < io.l.size(); ++i)
        if (io.l[i] != 0.f || io.r[i] != 0.f) last = i;
    return last + 1 >= io.l.size() ? 99.0 : (static_cast<double>(last) - kRate) / kRate;
}

double percentOfCore(Effect& fx, int blocks);
// As percentOfCore, a setting swept up and down all the while.
double percentTurning(Effect& fx, int param, int blocks = 7500) {
    std::vector<float> noiseBlock(64 * 64);
    gSeed = 12345u;
    for (float& v : noiseBlock) v = 0.5f * noise();
    float left[64], right[64];
    double best = 1e30;
    for (int r = 0; r < 5; ++r) {
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b) {
            fx.setParam(param, static_cast<float>(b % 400 < 200 ? b % 200 : 200 - b % 200) / 200.f);
            const float* in = noiseBlock.data() + 64 * (b % 63);
            for (int i = 0; i < 64; ++i) left[i] = in[i], right[i] = in[i + 1];
            fx.process(left, right, 64);
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / blocks;
        best = ms < best ? ms : best;
    }
    return 100.0 * best / (64.0 / 48.0);
}

int driveTable() {
    FlushDenormals ftz;
    const float amounts[4] = {0.f, 0.35f, 0.7f, 1.f};
    const int pitches[4] = {1009, 3011, 4987, 7993};
    const float levels[2] = {0.25f, 0.8f};
    std::printf("ALIASING: inharmonic against the harmonics, dB, all / under 18 kHz (TONE fully up; FUZZ with GATE off). A sine at each pitch and level.\n");
    std::printf("%-15s %6s", "", "amount");
    for (int p : pitches)
        for (float lv : levels) std::printf(" %5d@%.2f", p, static_cast<double>(lv));
    std::printf("\n");
    for (const DriveSubject& s : driveSubjects())
        for (float a : amounts) {
            std::printf("%-15s %5.0f%%", s.name.c_str(), 100.0 * a);
            for (int p : pitches)
                for (float lv : levels) {
                    std::unique_ptr<Effect> fx = driveMake(s, a, true);
                    const Stereo out = run(*fx, sine(2.0, p, 2.0, lv));
                    std::printf(" %4.0f/%5.1f", inharmonicDb(out.l.data() + 48000, 48000, p), inharmonicUnder18k(out.l, p));
                }
            std::printf("\n");
        }
    std::printf("\nTHE SAME AT THE USUAL TONE (what is heard; FUZZ at its usual GATE): 4987 Hz at 0.8 (all, under 18 kHz), and 3011 Hz at 0.25 (under 18 kHz)\n");
    for (const DriveSubject& s : driveSubjects()) {
        std::printf("%-15s", s.name.c_str());
        for (float a : {-1.f, amounts[0], amounts[1], amounts[2], amounts[3]}) { // -1: its usual DRIVE
            std::unique_ptr<Effect> fx = driveMake(s, a, false), fy = driveMake(s, a, false);
            const Stereo o1 = run(*fx, sine(2.0, 4987, 2.0, 0.8f)), o2 = run(*fy, sine(2.0, 3011, 2.0, 0.25f));
            if (a < 0.f) {
                std::printf("  usual: %6.1f %6.1f %6.1f |", inharmonicDb(o1.l.data() + 48000, 48000, 4987), inharmonicUnder18k(o1.l, 4987), inharmonicUnder18k(o2.l, 3011));
                continue;
            }
            std::printf("  %3.0f%%: %6.1f %6.1f %6.1f", 100.0 * a, inharmonicDb(o1.l.data() + 48000, 48000, 4987), inharmonicUnder18k(o1.l, 4987), inharmonicUnder18k(o2.l, 3011));
        }
        std::printf("\n");
    }
    std::printf("\nDC (the mean of the second second, dB of full scale; usual settings): a 220 Hz sine at 0.5, and the bass line\n");
    for (const DriveSubject& s : driveSubjects()) {
        std::printf("%-15s", s.name.c_str());
        for (float a : amounts) {
            std::unique_ptr<Effect> fx = driveMake(s, a, false), fy = driveMake(s, a, false);
            const Stereo o1 = run(*fx, sine(2.0, 220, 2.0, 0.5f)), o2 = run(*fy, bassLine(4.0));
            double m1 = 0.0, m2 = 0.0;
            for (std::size_t i = 48000; i < 96000; ++i) m1 += o1.l[i];
            for (std::size_t i = 0; i < o2.l.size(); ++i) m2 += o2.l[i];
            std::printf("  %3.0f%%: %7.1f %7.1f", 100.0 * a, dbOf(std::fabs(m1 / 48000.0)), dbOf(std::fabs(m2 / double(o2.l.size()))));
        }
        std::printf("\n");
    }
    std::printf("\nLEVEL, out against in (dB; usual settings) at DRIVE 0, 25, 50, 75, 100%%, and the spread (most - least)\n");
    {
        const Stereo sounds[5] = {sine(2.0, 220, 2.0, 0.5f), sine(2.0, 220, 2.0, 0.1f), bassLine(), guitarChord(), drumLoop()};
        const char* names[5] = {"sine 0.5", "sine 0.1", "bass", "guitar", "drums"};
        for (const DriveSubject& s : driveSubjects()) {
            for (int k = 0; k < 5; ++k) {
                std::printf("%-15s %-9s (in %5.1f dB rms)", s.name.c_str(), names[k], dbOf(rmsOf(sounds[k].l)));
                double lo = 1e9, hi = -1e9;
                for (int a = 0; a <= 4; ++a) {
                    std::unique_ptr<Effect> fx = driveMake(s, 0.25f * a, false);
                    const Stereo out = run(*fx, sounds[k]);
                    const std::size_t from = k < 2 ? 24000 : 0;
                    const double d = dbOf(rmsOf(out.l, from) / rmsOf(sounds[k].l, from));
                    lo = std::fmin(lo, d), hi = std::fmax(hi, d);
                    std::printf(" %6.1f", d);
                }
                std::printf("   spread %4.1f\n", hi - lo);
            }
        }
    }
    std::printf("\nCLICKS: each setting jumped 10%%<->90%% in one block under a 220 Hz sine at 0.5 (the worse way): the loudest 5 ms above 5 kHz\n"
                "        in dB over the steady sound, and [in dB against the sine]\n");
    for (EffectKind k : {EffectKind::Drive, EffectKind::Saturate, EffectKind::Fold, EffectKind::Fuzz, EffectKind::Filter, EffectKind::Delay, EffectKind::Crush}) {
        const EffectInfo& info = effectInfo(k);
        std::printf("%-9s", info.name);
        for (int p = 0; p < info.params; ++p) {
            const Zip up = zipOf(k, p, 0.1f, 0.9f), down = zipOf(k, p, 0.9f, 0.1f);
            const Zip& w = up.overSteady > down.overSteady ? up : down;
            std::printf("  %-9s %+6.1f [%6.1f]", info.paramNames[p], w.overSteady, w.ofSine);
        }
        std::printf("\n");
    }
    std::printf("\nTHE RULES: numbers too small to hold (flush-to-zero off), the same however cut, exact zeros after (s)\n");
    for (EffectKind k : {EffectKind::Drive, EffectKind::Saturate, EffectKind::Fold, EffectKind::Fuzz, EffectKind::Filter, EffectKind::Delay, EffectKind::Crush}) {
        const EffectInfo& info = effectInfo(k);
        bool cut = true;
        for (int p = 0; p < info.params; ++p) cut = cut && sameCut(k, p, 0.9f);
        std::printf("%-9s too small %-3s  same cut %-3s  silent after %5.2f s\n", info.name, makesTooSmall([k] { return makeEffect(k, kRate, 120.f); }) ? "yes" : "no", cut ? "yes" : "no", silentAfter(k));
    }
    std::printf("\nCOST (desk, %% of a core, best of 5 runs of 10 s of noise at 0.5 in 64-sample blocks, as bench): usual settings / DRIVE turning\n");
    for (const DriveSubject& s : driveSubjects()) {
        std::unique_ptr<Effect> fx = driveMake(s, -1.f, false), fy = driveMake(s, -1.f, false);
        std::printf("%-15s %7.3f %7.3f\n", s.name.c_str(), percentOfCore(*fx, 7500), percentTurning(*fy, s.amount));
    }
    for (EffectKind k : {EffectKind::Filter, EffectKind::Delay, EffectKind::Crush}) {
        std::unique_ptr<Effect> fx = makeEffect(k, kRate, 120.f), fy = makeEffect(k, kRate, 120.f);
        std::printf("%-15s %7.3f %7.3f\n", effectInfo(k).word, percentOfCore(*fx, 7500), percentTurning(*fy, 0));
    }
    return 0;
}

// The heard files: each type at DRIVE (FUZZ) 30%, 70% and 100%, one after another with half a second between.
int driveHeard(const std::string& dir, const std::string& tag) {
    FlushDenormals ftz;
    const Stereo sounds[3] = {bassLine(), guitarChord(), drumLoop()};
    const char* names[3] = {"bass", "guitar", "drums"};
    const float amounts[3] = {0.3f, 0.7f, 1.f};
    int written = 0;
    for (const DriveSubject& s : driveSubjects()) {
        if (s.name == "fold_sym50") continue;
        for (int k = 0; k < 3; ++k) {
            Stereo all;
            for (float a : amounts) {
                std::unique_ptr<Effect> fx = driveMake(s, a, false);
                const Stereo out = run(*fx, sounds[k]);
                all.l.insert(all.l.end(), out.l.begin(), out.l.end());
                all.r.insert(all.r.end(), out.r.begin(), out.r.end());
                all.l.insert(all.l.end(), 24000, 0.f);
                all.r.insert(all.r.end(), 24000, 0.f);
            }
            if (!writeWav16(dir + "/" + s.name + "_" + names[k] + "_" + tag + ".wav", all)) return 1;
            ++written;
        }
    }
    // The dry sounds, once.
    for (int k = 0; k < 3; ++k) written += writeWav16(dir + "/dry_" + names[k] + ".wav", sounds[k]) ? 1 : 0;
    // Settings jumped (as a MOD's step or a scene change does): FILTER's CUTOFF every quarter second on the bass,
    // DELAY's MIX and TIME every half second on the drums, CRUSH's BITS every quarter second on the guitar.
    struct Jumps { const char* name; EffectKind kind; int sound; int param; float a, b; std::size_t every; };
    const Jumps jumps[] = {{"filter_cutoff_jumps", EffectKind::Filter, 0, 0, 0.35f, 0.75f, 12000}, {"filter_type_jumps", EffectKind::Filter, 0, 2, 0.1f, 0.9f, 24000},
                           {"delay_mix_jumps", EffectKind::Delay, 2, 3, 0.f, 0.8f, 24000}, {"delay_time_jumps", EffectKind::Delay, 2, 0, 0.3f, 0.7f, 24000},
                           {"crush_bits_jumps", EffectKind::Crush, 1, 0, 0.3f, 0.8f, 12000}, {"drive_drive_jumps", EffectKind::Drive, 1, 0, 0.1f, 0.9f, 12000}};
    for (const Jumps& j : jumps) {
        std::unique_ptr<Effect> fx = makeEffect(j.kind, kRate, 120.f);
        Stereo io = sounds[j.sound];
        for (std::size_t at = 0; at < io.l.size(); at += kBlock) {
            if (at % j.every == 0) fx->setParam(j.param, (at / j.every) % 2 ? j.b : j.a);
            fx->process(io.l.data() + at, io.r.data() + at, kBlock);
        }
        if (!writeWav16(dir + "/" + j.name + "_" + names[j.sound] + "_" + tag + ".wav", io)) return 1;
        ++written;
    }
    std::printf("%d files in %s\n", written, dir.c_str());
    return 0;
}

int driveOne(const std::string& name) {
    FlushDenormals ftz;
    if (name == "none") return bassLine(4.0).l.empty() ? 1 : 0; // what the rest costs: take it from the others' counts
    for (const DriveSubject& s : driveSubjects())
        if (s.name == name) {
            std::unique_ptr<Effect> fx = driveMake(s, -1.f, false);
            const Stereo out = run(*fx, bassLine(4.0));
            return out.l.empty() ? 1 : 0;
        }
    for (EffectKind k : {EffectKind::Filter, EffectKind::Delay, EffectKind::Crush})
        if (name == effectInfo(k).word) {
            std::unique_ptr<Effect> fx = makeEffect(k, kRate, 120.f);
            const Stereo out = run(*fx, bassLine(4.0));
            return out.l.empty() ? 1 : 0;
        }
    return 2;
}

// ---- the modes ------------------------------------------------------------------------------------------

// Only the subjects whose names start with one of `only` (all when it is empty): for trying a change quickly.
bool wanted(const std::string& name, const std::vector<std::string>& only) {
    for (const std::string& o : only)
        if (name.compare(0, o.size(), o) == 0) return true;
    return only.empty();
}

int render(const std::string& dir, const std::vector<std::string>& only = {}) {
    FlushDenormals ftz; // as the program runs
    int written = 0;
    for (const Subject& s : subjects()) {
        if (!wanted(s.name, only)) continue;
        const struct { const char* what; Stereo in; } sounds[] = {
            {"ir", impulse(8.0)}, {"snare", snare(4.0)}, {"chord", chord(6.0)}, {"sine1k", sine(7.0, 1000.0, 4.0, 0.5f)}, {"noise", whiteNoise(6.0, 4.0, 0.25f)}};
        for (const auto& sound : sounds) {
            std::unique_ptr<Effect> fx = s.make();
            const Stereo out = run(*fx, sound.in);
            if (!writeWav(dir + "/" + s.name + "_" + sound.what + ".wav", out)) return -1;
            ++written;
        }
        if (s.name.compare(0, 7, "shimmer") == 0) {
            // SHIMMER's own: half a second of 440 Hz then nothing (the octaves building in the tail), 330, 440, 554 and 659 Hz
            // each held 5 s (the shifter's grains on a held tone: how rough depends on the pitch, so four), and steady 9, 14
            // and 15 kHz (what folds back from the shifter).
            Stereo burst = sine(6.0, 440.0, 0.5, 0.3f);
            for (std::size_t i = 0; i < 480; ++i) burst.l[i] *= i / 480.f, burst.r[i] *= i / 480.f, burst.l[24000 - 1 - i] *= i / 480.f, burst.r[24000 - 1 - i] *= i / 480.f;
            const struct { const char* what; Stereo in; } own[] = {
                {"oct440", burst}, {"held330", sine(5.0, 330.0, 5.0, 0.3f)}, {"held440", sine(5.0, 440.0, 5.0, 0.3f)}, {"held554", sine(5.0, 554.37, 5.0, 0.3f)},
                {"held659", sine(5.0, 659.25, 5.0, 0.3f)}, {"hf9k", sine(4.0, 9000.0, 4.0, 0.3f)}, {"hf14k", sine(4.0, 14000.0, 4.0, 0.3f)}, {"hf15k", sine(4.0, 15000.0, 4.0, 0.3f)}};
            for (const auto& sound : own) {
                std::unique_ptr<Effect> fx = s.make();
                if (!writeWav(dir + "/" + s.name + "_" + sound.what + ".wav", run(*fx, sound.in))) return -1;
                ++written;
            }
        }
        std::fprintf(stderr, "rendered %s\n", s.name.c_str());
    }
    // As heard in a track's slot at the usual MIX (dry and wet together), for listening.
    for (EffectKind k : {EffectKind::Reverb, EffectKind::Hall, EffectKind::Plate, EffectKind::Bloom, EffectKind::Shimmer}) {
        for (int which = 0; which < 2; ++which) {
            std::unique_ptr<Effect> fx = makeEffect(k, kRate, 120.f);
            const Stereo out = run(*fx, which ? chord(6.0) : snare(4.0));
            if (!writeWav(dir + "/heard_" + effectInfo(k).word + (which ? "_chord" : "_snare") + ".wav", out)) return -1;
            ++written;
        }
    }
    // The candidate at the usual MIX 0.3, equal power, for the same listening.
    for (int which = 0; which < 2; ++which)
        for (int c = 0; c < 2; ++c) {
            std::unique_ptr<Effect> fx = candidate(c ? candRoom() : candHall());
            const Stereo in = which ? chord(6.0) : snare(4.0);
            Stereo out = run(*fx, in);
            const float dry = std::cos(1.5707963f * 0.3f), wet = std::sin(1.5707963f * 0.3f);
            for (std::size_t i = 0; i < out.l.size(); ++i) out.l[i] = dry * in.l[i] + wet * out.l[i], out.r[i] = dry * in.r[i] + wet * out.r[i];
            if (!writeWav(dir + "/heard_" + (c ? "candroom" : "candhall") + (which ? "_chord" : "_snare") + ".wav", out)) return -1;
            ++written;
        }
    // The dry sounds, for the measurements that compare against what went in.
    if (!writeWav(dir + "/dry_snare.wav", snare(4.0)) || !writeWav(dir + "/dry_chord.wav", chord(6.0)) || !writeWav(dir + "/dry_noise.wav", whiteNoise(6.0, 4.0, 0.25f)) ||
        !writeWav(dir + "/dry_hf.wav", whiteNoise(4.0, 4.0, 0.3f)))
        return -1;
    written += 4;
    for (const Other& o : others()) {
        if (!only.empty()) break;
        if (!writeWav(dir + "/other_" + o.name + ".wav", renderOther(o))) return -1;
        ++written;
    }
    {   // Small numbers: an impulse's tail through each engine reverb with flush-to-zero OFF, counted.
        flushDenormals(false);
        std::FILE* f = std::fopen((dir + "/subnormals.txt").c_str(), "w");
        for (const Subject& s : subjects()) {
            if (!wanted(s.name, only)) continue;
            std::unique_ptr<Effect> fx = s.make();
            const Stereo out = run(*fx, impulse(30.0));
            long tiny = 0, zero = 0;
            for (std::size_t i = 0; i < out.l.size(); ++i)
                for (float v : {out.l[i], out.r[i]}) {
                    if (v != 0.f && std::fabs(v) < 1.17549435e-38f) ++tiny;
                    if (v == 0.f) ++zero;
                }
            std::fprintf(f, "%s %ld %ld %zu\n", s.name.c_str(), tiny, zero, 2 * out.l.size());
        }
        std::fclose(f);
        flushDenormals(true);
    }
    std::printf("%d files in %s\n", written, dir.c_str());
    return written;
}

// As bench's effect(): 64-sample blocks of noise, the best of five runs, % of one core at 48 kHz.
double percentOfCore(Effect& fx, int blocks = 7500) {
    std::vector<float> noiseBlock(64 * 64);
    gSeed = 12345u;
    for (float& v : noiseBlock) v = 0.5f * noise();
    float left[64], right[64];
    double best = 1e30;
    for (int r = 0; r < 5; ++r) {
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b) {
            const float* in = noiseBlock.data() + 64 * (b % 63);
            for (int i = 0; i < 64; ++i) left[i] = in[i], right[i] = in[i + 1];
            fx.process(left, right, 64);
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / blocks;
        best = ms < best ? ms : best;
    }
    return 100.0 * best / (64.0 / 48.0);
}

int timeAll() {
    FlushDenormals ftz;
    std::printf("%-22s %8s   (desk; best of 5 runs of 10 s of noise in 64-sample blocks, as bench)\n", "", "% core");
    for (const Subject& s : subjects()) {
        std::unique_ptr<Effect> fx = s.make();
        std::printf("%-22s %8.3f\n", s.name.c_str(), percentOfCore(*fx));
    }
    // The candidate's parts, one at a time.
    struct { const char* name; CandidateSettings s; } parts[] = {
        {"cand16 no bends", [] { CandidateSettings s = candHall(); s.bendMs = 0.f; return s; }()},
        {"cand16 cubic reads", [] { CandidateSettings s = candHall(); s.linearReads = false; return s; }()},
        {"cand16 no early", [] { CandidateSettings s = candHall(); s.early = 0.f; return s; }()},
        {"cand16 4 smears", [] { CandidateSettings s = candHall(); s.smears = 4; return s; }()},
        {"cand8 no bends", [] { CandidateSettings s = candHall8(); s.bendMs = 0.f; return s; }()},
    };
    for (auto& p : parts) {
        std::unique_ptr<Effect> fx = candidate(p.s);
        std::printf("%-22s %8.3f\n", p.name, percentOfCore(*fx));
    }
    return 0;
}

// A candidate with its settings given as words (lines=16 decay=2 early=0.5 ...), rendered as `NAME_ir.wav`,
// `NAME_sine1k.wav` and `NAME_noise.wav` into DIR, for trying settings without building again.
int tryCandidate(const std::string& dir, const std::string& name, int argc, char** argv, int from) {
    FlushDenormals ftz;
    CandidateSettings s;
    for (int i = from; i < argc; ++i) {
        const std::string a = argv[i];
        const std::size_t eq = a.find('=');
        if (eq == std::string::npos) return 2;
        const std::string k = a.substr(0, eq);
        const float v = std::stof(a.substr(eq + 1));
        if (k == "lines") s.lines = int(v);
        else if (k == "shortest") s.shortestMs = v;
        else if (k == "longest") s.longestMs = v;
        else if (k == "decay") s.decay = v;
        else if (k == "corner") s.cornerHz = v;
        else if (k == "highs") s.highs = v;
        else if (k == "lows") s.lows = v;
        else if (k == "pre") s.preMs = v;
        else if (k == "early") s.early = v;
        else if (k == "earlyms") s.earlyMs = v;
        else if (k == "bend") s.bendMs = v;
        else if (k == "bendhz") s.bendHz = v;
        else if (k == "smears") s.smears = int(v);
        else if (k == "smeargain") s.smearGain = v;
        else if (k == "diffused") s.earlyDiffused = v != 0.f;
        else if (k == "linear") s.linearReads = v != 0.f;
        else return 2;
    }
    const struct { const char* what; Stereo in; } sounds[] = {{"ir", impulse(8.0)}, {"sine1k", sine(7.0, 1000.0, 4.0, 0.5f)}, {"noise", whiteNoise(6.0, 4.0, 0.25f)}, {"snare", snare(4.0)}};
    for (const auto& sound : sounds) {
        std::unique_ptr<Effect> fx = candidate(s);
        if (!writeWav(dir + "/" + name + "_" + sound.what + ".wav", run(*fx, sound.in))) return 1;
    }
    std::unique_ptr<Effect> fx = candidate(s);
    std::printf("%s: %.3f%% of a desk core\n", name.c_str(), percentOfCore(*fx, 2000));
    return 0;
}

int check() {
    FlushDenormals ftz;
    int failed = 0;
    for (const Subject& s : subjects()) {
        std::unique_ptr<Effect> fx = s.make();
        // (BLOOM swells for up to 4 s before it falls: 12 s, and its first half against its last quarter.)
        const bool swells = s.name.compare(0, 5, "bloom") == 0;
        const Stereo out = run(*fx, impulse(swells ? 12.0 : 4.0));
        double early = 0.0, late = 0.0;
        bool finite = true;
        const std::size_t n = out.l.size();
        for (std::size_t i = 0; i < n; ++i) {
            finite = finite && std::isfinite(out.l[i]) && std::isfinite(out.r[i]);
            const double e = double(out.l[i]) * out.l[i] + double(out.r[i]) * out.r[i];
            (i < (swells ? n / 2 : n / 4) ? early : late) += e;
            if (i >= 3 * n / 4) late += 0.0;
        }
        double last = 0.0;
        for (std::size_t i = 3 * n / 4; i < n; ++i) last += double(out.l[i]) * out.l[i] + double(out.r[i]) * out.r[i];
        const bool ok = finite && early > 1e-6 && last < early;
        if (!ok) ++failed;
        std::printf("%-18s %s (first second %.3g, last second %.3g)\n", s.name.c_str(), ok ? "ok" : "FAILED", early, last);
    }
    for (const Other& o : others()) {
        const Stereo out = renderOther(o);
        bool finite = true;
        for (std::size_t i = 0; i < out.l.size(); ++i) finite = finite && std::isfinite(out.l[i]) && std::isfinite(out.r[i]);
        if (!finite) ++failed, std::printf("%-18s FAILED (not finite)\n", o.name.c_str());
    }
    std::printf(failed ? "%d FAILED\n" : "all ok\n", failed);
    return failed ? 1 : 0;
}

} // namespace

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "--check";
    if (mode == "--render" && argc > 2) return render(argv[2], std::vector<std::string>(argv + 3, argv + argc)) < 0 ? 1 : 0;
    if (mode == "--time") return timeAll();
    if (mode == "--try" && argc > 3) return tryCandidate(argv[2], argv[3], argc, argv, 4);
    if (mode == "--check") return check();
    if (mode == "--drive") return driveTable();
    if (mode == "--drive-heard" && argc > 3) return driveHeard(argv[2], argv[3]);
    if (mode == "--drive-one" && argc > 2) return driveOne(argv[2]);
    if (mode == "--others" && argc > 2) { // section 4's renders whose names start with argv[3] (all without), into argv[2]
        FlushDenormals ftz;
        for (const Other& o : others())
            if (argc < 4 || o.name.compare(0, std::strlen(argv[3]), argv[3]) == 0)
                if (!writeWav(std::string(argv[2]) + "/other_" + o.name + ".wav", renderOther(o))) return 1;
        return 0;
    }
    if (mode == "--takes" && argc > 4) { // DIR NAME N [chord]: N clicks through NAME, each woken earlier by a sound 180 dB down (so its bends are elsewhere), DIR/NAME_takeK.wav
        FlushDenormals ftz;
        for (const Subject& s : subjects())
            if (s.name == argv[3])
                for (int k = 0; k < std::atoi(argv[4]); ++k) {
                    const std::size_t before = static_cast<std::size_t>(k * 0.37 * kRate);
                    const bool withChord = argc > 5 && std::string(argv[5]) == "chord"; // (or the study's chord in place of the click)
                    Stereo in(before + static_cast<std::size_t>(8.0 * kRate));
                    for (std::size_t i = 0; i < before; ++i) in.l[i] = in.r[i] = 1e-9f;
                    in.l[before] = in.r[before] = 1.f;
                    if (withChord) {
                        const Stereo c = chord(6.0);
                        for (std::size_t i = 0; i < c.l.size(); ++i) in.l[before + i] = c.l[i], in.r[before + i] = c.r[i];
                    }
                    std::unique_ptr<Effect> fx = s.make();
                    Stereo out = run(*fx, in);
                    out.l.erase(out.l.begin(), out.l.begin() + static_cast<std::ptrdiff_t>(before)), out.r.erase(out.r.begin(), out.r.begin() + static_cast<std::ptrdiff_t>(before));
                    if (!writeWav(std::string(argv[2]) + "/" + s.name + "_take" + std::to_string(k) + ".wav", out)) return 1;
                }
        return 0;
    }
    if (mode == "--one" && argc > 2) { // one subject, one second of noise: for callgrind (--toggle-collect='*process*')
        FlushDenormals ftz;
        for (const Subject& s : subjects())
            if (s.name == argv[2]) {
                std::unique_ptr<Effect> fx = s.make();
                const Stereo out = run(*fx, whiteNoise(1.0, 1.0, 0.25f));
                return out.l.empty() ? 1 : 0;
            }
        return 2;
    }
    std::fprintf(stderr, "reverb_study --render DIR | --time | --check\n");
    return 2;
}
