#pragma once
// LEGION's seven saws: the owner's Shapetaker module Legion (src/legion/supersaw.hpp and src/legion/swarm.hpp),
// copied here word for word but for the namespace (apotheca::shapetaker::legion) and these comments. The
// owner's own code, licensed to Apotheca (owner, 2026-12-02: "Yes I license them";
// docs/plans/shapetaker-ports-plan.md). Neither header used VCV Rack: the owner wrote them Rack-free (the
// module's `make test-legion`), so nothing of Rack's had to be replaced.
//
// Do not "tidy" the sums: the module is the reference (tools/shapetaker_compare/legion.sh runs the owner's
// headers beside this one; at 1X the instrument's saws are the module's to the bit, but for the DC blocker after
// them, owner 2026-12-04). What LEGION adds round them (keys, the DC blocker, the envelope, the oversampling at 2X
// and up) is engine/src/legion.cpp.

// ==== supersaw.hpp ====
#include <algorithm>
#include <array>
#include <cmath>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace apotheca {
namespace shapetaker {
namespace legion {

namespace detail {
// Matches rack::math::clamp EXACTLY, NaN included: fmin/fmax return their
// non-NaN operand, so clamp(NaN, a, b) is b. A ternary reads the same and
// propagates NaN instead. Named in `detail` so `using namespace` in legion.cpp
// cannot make an unqualified clamp() ambiguous against Rack's.
inline float clamp(float x, float a, float b) { return std::fmax(std::fmin(x, b), a); }
inline int   clamp(int x, int a, int b)       { return std::max(std::min(x, b), a); }
}

constexpr int kSaws = 7;
constexpr int kCentre = 3;
constexpr int kMaxVoices = 16;
constexpr float kC4Hz = 261.6256f;

/** Adam Szabo, "How to Emulate the Super Saw" (2010): each saw's frequency
    offset at full detune, as a fraction of the played pitch. The spacing is
    UNEVEN on purpose -- that is what keeps the beating from ever repeating, and
    it is the single biggest audible difference from a symmetric detune. A
    function with a local constexpr table, not a namespace-scope array, so an
    inline caller does not ODR-use a per-translation-unit copy. */
inline float sawOffset(int saw) {
    static constexpr float kOffsets[kSaws] = {
        -0.11002313f, -0.06288439f, -0.01952356f, 0.f,
        0.01991221f, 0.06216538f, 0.10745242f
    };
    return kOffsets[saw];
}

/** Outer-to-outer spread at full detune: the width COUPLING is normalised by. */
inline float offsetSpan() { return sawOffset(kSaws - 1) - sawOffset(0); }

/** Szabo's 11th-order fit of the DETUNE knob to the amount of detune. Kept
    only to build DetuneTable from; do not call it on the audio path. */
inline double szaboDetuneCurve(double x) {
    static constexpr double kCoefficients[12] = {
        10028.7312891634, -50818.8652045924, 111363.4808729368, -138150.6761080548,
        106649.6679158292, -53046.9642751875, 17019.9518580080, -3425.0836591318,
        404.2703938388, -24.1878824391, 0.6717417634, 0.0030115596
    };
    double y = 0.0;
    for (double c : kCoefficients)
        y = y * x + c;
    return y;
}

/** The DETUNE curve, resampled from Szabo's polynomial and forced monotone.

    The polynomial runs 0.00301 at 0 to 0.99995 at 1 as claimed, but it runs
    BACKWARDS between 3.2% and 4.6% of the knob -- a fitting wiggle, 0.00012 in
    the curve and about 0.02 cents at the outer saws. Inaudible, but a knob that
    reverses anywhere is a bug waiting for a test to find, so each entry is held
    a hair above the one before it. The test asserts strict monotonicity. */
struct DetuneTable {
    static constexpr int SIZE = 1024;
    std::array<float, SIZE + 1> values = {};

    DetuneTable() {
        float previous = -1.f;
        for (int i = 0; i <= SIZE; ++i) {
            float v = (float) szaboDetuneCurve((double) i / SIZE);
            if (i > 0 && v <= previous)
                v = previous + 1e-7f;
            values[i] = v;
            previous = v;
        }
    }

    float lookup(float knob) const {
        float position = detail::clamp(knob, 0.f, 1.f) * SIZE;
        int index = std::min((int) position, SIZE - 1);
        float frac = position - (float) index;
        return values[index] + (values[index + 1] - values[index]) * frac;
    }
};

/** Szabo's measured mix law. As MIX rises the centre saw fades and the six side
    saws come up: at 0 it is centre 0.998 / sides 0.044, at 1 it is 0.444 / 0.591.
    `sum` and `sumSquares` are what the level stage needs, so they are carried
    here rather than recomputed per sample. */
struct MixGains {
    float centre = 1.f;
    float side = 0.f;
    float sum = 1.f;
    float sumSquares = 1.f;
};

inline MixGains mixGains(float mix) {
    float x = detail::clamp(mix, 0.f, 1.f);
    MixGains g;
    g.centre = -0.55366f * x + 0.99785f;
    g.side = -0.73764f * x * x + 1.2841f * x + 0.044372f;
    g.sum = g.centre + 6.f * g.side;
    g.sumSquares = g.centre * g.centre + 6.f * g.side * g.side;
    return g;
}

/** Where each saw sits in the stereo field at full WIDTH. The six side saws pan
    in interleaved pairs so each side gets flat AND sharp saws and neither
    side's pitch leans:  L -0.110 (full) +0.062 (2/3) -0.020 (1/3)
                         R +0.107 (full) -0.063 (2/3) +0.020 (1/3) */
inline float panPosition(int saw) {
    static constexpr float kPan[kSaws] = {
        -1.f, 2.f / 3.f, -1.f / 3.f, 0.f, 1.f / 3.f, -2.f / 3.f, 1.f
    };
    return kPan[saw];
}

struct PanGains {
    float left[kSaws] = {};
    float right[kSaws] = {};
};

/** Constant power. The right gain is written as cos((1 - p) * pi/4) rather than
    sin((1 + p) * pi/4): the two are equal, but only the cos form makes WIDTH 0
    give bit-identical sides, because both then evaluate the same expression.
    sin(pi/4) and cos(pi/4) differ in the last bit of a float. */
inline PanGains panGains(float width) {
    PanGains g;
    float w = detail::clamp(width, 0.f, 1.f);
    const float quarterPi = (float) (M_PI * 0.25);
    for (int i = 0; i < kSaws; ++i) {
        float p = panPosition(i) * w;
        g.left[i] = std::cos((1.f + p) * quarterPi);
        g.right[i] = std::cos((1.f - p) * quarterPi);
    }
    return g;
}

/** The polyBLEP residual for a saw's reset, `t` the phase just past (or just
    before) the wrap. Subtract it from the naive 2p - 1. */
inline float polyBlep(float phase, float increment) {
    if (phase < increment) {
        float t = phase / increment;
        return t + t - t * t - 1.f;
    }
    if (phase > 1.f - increment) {
        float t = (phase - 1.f) / increment;
        return t * t + t + t + 1.f;
    }
    return 0.f;
}

inline float bandlimitedSaw(float phase, float increment) {
    return 2.f * phase - 1.f - polyBlep(phase, increment);
}

/** tan(pi * fc / fs) for the highpass. The series is exact to 0.2% below
    x = 0.3 (about 4.6 kHz at 48k), which covers every fundamental anyone plays;
    above it the real tan runs. V/OCT FM changes the cutoff every sample, so this
    is on the audio path. */
inline float prewarp(float x) {
    if (x < 0.3f) {
        float x2 = x * x;
        return x * (1.f + x2 * (1.f / 3.f + x2 * (2.f / 15.f)));
    }
    return std::tan(x);
}

/** Topology-preserving one-pole highpass: stable under a cutoff that moves
    every sample, which is exactly what a pitch-tracking filter gets. */
struct OnePoleHighpass {
    float state = 0.f;

    void reset() { state = 0.f; }

    float process(float input, float g) {
        float G = g / (1.f + g);
        float v = (input - state) * G;
        float lowpass = v + state;
        state = lowpass + v;
        return input - lowpass;
    }
};

/** Transparent below 10 V, then bent into +/-12 V, like a mixer's op-amp rail.

    Seven saws that drift into alignment add like one saw seven times over, so
    the plain super saw's crest factor is huge: at the level below it measured
    peaks of 16 V with the highpass on, against 2.3 V RMS. Those peaks are brief
    -- 0.03 to 0.06% of samples cross 10 V at any pitch, MIX or DETUNE (a test
    holds it under 0.1%) -- so bending them costs nothing audible, where scaling
    the whole output down to fit them would cost 6 dB of level against every
    other VCO in the rack. FEEDBACK is the only thing that lives up here. */
inline float softLimit(float x) {
    float a = std::fabs(x);
    if (a <= 10.f)
        return x;
    float bent = 10.f + 2.f * std::tanh((a - 10.f) / 2.f);
    return x < 0.f ? -bent : bent;
}

}  // namespace legion
}  // namespace shapetaker
}  // namespace apotheca

// ==== swarm.hpp ====
#include <cstdint>

// (Voice::process fills sn[] and cs[] only when it needs the phases, and reads them only then: GCC cannot see
// that and warns. Quietened here, not by changing the owner's code.)
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif

namespace apotheca {
namespace shapetaker {
namespace legion {

/** A +sin table. Entanglement's returns -sin; this one does not, and the
    coupling below depends on the sign, so it is its own type rather than a
    borrowed one.

    A static data member of a class template, not a file-scope or function-
    local static: C++11 has no inline variables, a per-TU copy referenced from
    an inline function is an ODR violation, and a function-local static tests a
    thread-safe-init guard on each of the hundreds of lookups per host sample. */
struct CouplingSineTable {
    static constexpr int SIZE = 2048;
    std::array<float, SIZE + 1> values = {};

    CouplingSineTable() {
        for (int i = 0; i <= SIZE; ++i)
            values[i] = (float) std::sin(2.0 * M_PI * (double) i / SIZE);
    }

    /** sin(2 pi phase), phase already in [0, 1). */
    float sinOf(float phase) const {
        float position = phase * SIZE;
        int index = std::min((int) position, SIZE - 1);
        float frac = position - (float) index;
        return values[index] + (values[index + 1] - values[index]) * frac;
    }

    float cosOf(float phase) const {
        float shifted = phase + 0.25f;
        if (shifted >= 1.f)
            shifted -= 1.f;
        return sinOf(shifted);
    }
};

namespace detail {
template <typename Tag> struct CouplingSineHolder { static const CouplingSineTable table; };
template <typename Tag> const CouplingSineTable CouplingSineHolder<Tag>::table;
}

inline const CouplingSineTable& couplingSine() { return detail::CouplingSineHolder<void>::table; }

/** COUPLING knob (-1..1) to the Kuramoto strength kappa, in units of the detune
    span. Measured in a 7-saw simulation of this exact model:

      kappa 0 - 0.35   nothing audible, identical to free-running
            ~0.40      the inner three saws lock
       0.40 - 0.60     three locked, four slipping: the unstable band
            ~0.625     five lock
            >= 0.70    all seven lock, and tighten from there

    The positive half starts at 0.30 so the knob does not spend a third of its
    travel on nothing; the jump at +0 is inaudible because coherence is the same
    at 0 and 0.30 (a test pins that). Pushing apart is ~6x weaker than pulling
    together, hence the larger negative range. */
inline float couplingKappa(float coupling) {
    if (coupling > 0.f)
        return 0.30f + 0.60f * coupling;
    return 3.f * coupling;
}

/** Everything one voice needs for one sample, after knob + CV. */
struct VoiceInput {
    float pitchHz = kC4Hz;
    float detune = 0.f;     // 0..1, the DETUNE knob (the table is applied inside)
    float mix = 0.5f;       // 0..1
    float coupling = 0.f;   // -1..1
    float drift = 0.f;      // 0..1
    float feedback = 0.f;   // 0..1
    float width = 1.f;      // 0..1
    bool scatter = false;   // a SCATTER edge arrived on this sample
    bool lock = false;      // LOCK gate held: pull the saws into one saw
};

struct EngineSettings {
    float sampleRate = 48000.f;
    float sampleTime = 1.f / 48000.f;
    bool highpass = true;
    bool scatterAligned = false;   // SCATTER zeroes the phases (hard sync) instead of scrambling
    bool measureInStep = false;    // someone is listening to the IN STEP output
};

struct StereoFrame {
    float left = 0.f;
    float right = 0.f;
};

class Voice {
public:
    /** Samples between DRIFT updates. The wander is at most ~8 Hz, so 32
        samples of linear interpolation is far inside it. */
    static constexpr int kControlBlock = 32;
    /** Per-side output RMS of the plain super saw, in volts: a +/-5 V saw's RMS,
        so Legion sits at the level of any other VCO. */
    static constexpr float kOutputRmsVolts = 5.f / 1.7320508f;
    /** How far the span floor reaches, as a fraction of the pitch. */
    static constexpr float kSpanFloor = 0.005f;
    /** How long a random SCATTER crossfades from the old phases to the new. */
    static constexpr float kScatterFadeSeconds = 0.006f;

    /** Kuramoto strength while LOCK is held. All seven saws lock from 0.70, so
        this is well past it: the swarm snaps into one saw rather than
        drifting there, and holds it against DRIFT. */
    static constexpr float kLockKappa = 3.f;
    /** The kappa above which every saw is locked and nothing beats. */
    static constexpr float kFullLockKappa = 0.70f;

    /** Exponential FM depth at full FEEDBACK, in octaves either way. Chosen
        by ear: 4 kept the top of the knob as wild as it was before the pitch
        was pinned, but the owner heard it severely detuned from about 70%. */
    static constexpr float kFeedbackOctaves = 3.f;
    /** The feedback loop's lowpass, as a multiple of the played pitch. */
    static constexpr float kFeedbackLoopRatio = 1.f;

    Voice() { reset(1u); }

    void reset(uint32_t seed) {
        rng = seed ? seed : 0x9E3779B9u;
        for (int i = 0; i < kSaws; ++i) {
            phase[i] = nextUnit();
            driftCents[i] = 0.f;
            driftTarget[i] = 0.f;
            driftTimer[i] = 0.f;
            driftRatio[i] = 1.f;
            driftRatioStep[i] = 0.f;
            net[i] = 0.0;
            path[i] = 0.0;
        }
        controlCounter = 0;
        feedbackHistory[0] = feedbackHistory[1] = 0.f;
        powerRatio = 1.f;
        levelEngaged = false;
        fastFollow = 0.f;
        scatterFade = 1.f;
        inStep = 0.f;
        feedbackDepth = 0.f;
        feedbackLow = 0.f;
        bendMean = 1.f;
        cachedFeedbackX = -1.f;
        highpassLeft.reset();
        highpassRight.reset();
        cachedDetune = -1.f;
        cachedMix = -1.f;
        cachedWidth = -1.f;
        cachedHighpassX = -1.f;
    }

    StereoFrame process(const VoiceInput& in, const EngineSettings& s, const DetuneTable& table) {
        const float dt = s.sampleTime;

        // Pitch. Clamped before anything else sees it: an unclamped V/OCT of a
        // few hundred volts overflows to inf, and inf - floor(inf) is NaN
        // (Entanglement's latched-NaN voice).
        float f0 = in.pitchHz;
        if (!std::isfinite(f0))
            f0 = kC4Hz;
        f0 = detail::clamp(f0, 0.001f, s.sampleRate * 0.45f);

        if (in.detune != cachedDetune) {
            cachedDetune = in.detune;
            detuneAmount = table.lookup(in.detune);
        }
        if (in.mix != cachedMix) {
            cachedMix = in.mix;
            gains = mixGains(in.mix);
            invIncoherent = 1.f / std::sqrt(gains.sumSquares);
        }
        if (in.width != cachedWidth) {
            cachedWidth = in.width;
            pan = panGains(in.width);
        }

        // DRIFT, at control rate, interpolated per sample.
        if (--controlCounter <= 0) {
            controlCounter = kControlBlock;
            updateDrift(in.drift, dt * kControlBlock);
        }

        // FEEDBACK: the voice's own output bends every saw's frequency, through
        // a one-pole lowpass at the played pitch. Two designs came before this
        // one, and both were measured wrong:
        //
        //  - Plain exponential FM from the output only warps each saw's ramp.
        //    The map stays invertible, so it never goes chaotic: at full depth
        //    the output still repeated cycle to cycle with a correlation of 0.5.
        //  - Phase modulation did go chaotic, but ONCE PER SAMPLE. The read
        //    phase jumped further than Nyquist allows and the output was
        //    aliasing: 57% of the energy above 8 kHz at 60% FEEDBACK (the plain
        //    saw has 0.5%), heard as static. It also sounded different at every
        //    sample rate, because the chaos was clocked by the sample.
        //
        // The lowpass is what makes FM go chaotic: it puts lag in the loop, so
        // the output no longer maps one-to-one onto the phase. The chaos then
        // runs in continuous time, at the pitch, so it growls instead of
        // hissing; energy above 8 kHz stays at the plain saw's level all the
        // way up, and 48k and 96k measure the same. The polyBLEP stays exact
        // because only the increment moves.
        //
        // The fed-back signal is the average of the last two outputs, the DX7's
        // feedback trick, before the lowpass.
        float fmRatio = 1.f;
        if (in.feedback > 0.f) {
            float x = std::min(f0 * kFeedbackLoopRatio, s.sampleRate * 0.2f) * dt;
            if (x != cachedFeedbackX) {
                cachedFeedbackX = x;
                feedbackCoefficient = 1.f - std::exp(-2.f * (float) M_PI * x);
            }
            float raw = 0.5f * (feedbackHistory[0] + feedbackHistory[1]);
            feedbackLow += (raw - feedbackLow) * feedbackCoefficient;
            float octaves = kFeedbackOctaves * in.feedback * in.feedback * feedbackLow;
            float bend = std::exp(0.6931472f * octaves);
            // Hold the AVERAGE pitch on the note. Left alone the voice sagged
            // flat as FEEDBACK rose -- 52 cents at 60%, 430 at 100%, which the
            // owner heard as everything detuning -- from two effects pulling
            // opposite ways: the warped saws stop averaging to zero, which
            // biased the bend about 9 semitones flat, and a bend in octaves is
            // uneven in Hz (up a fifth adds more than down a fifth takes away),
            // which pulled about 5 back sharp. Dividing by the running mean of
            // the bend cancels both, and a test holds the average within 20
            // cents. The mean follows over ~16 periods. It also damps the slow
            // wander that used to count as chaos. A DC blocker plus an analytic correction
            // for the uneven bend was measured too: it left full FEEDBACK 24
            // cents sharp for the same chaos.
            float tau = detail::clamp(16.f / f0, 0.05f, 0.5f);
            bendMean += (bend - bendMean) * detail::clamp(dt / tau, 0.f, 1.f);
            fmRatio = bend / bendMean;
            feedbackDepth += (std::fabs(octaves) - feedbackDepth) * detail::clamp(dt / 0.05f, 0.f, 1.f);
        } else {
            feedbackLow = 0.f;
            bendMean = 1.f;
            feedbackDepth *= 1.f - detail::clamp(dt / 0.05f, 0.f, 1.f);
        }

        // COUPLING. Kuramoto on the saws' phases, via the mean field so it is
        // O(7) rather than O(49). K is normalised by the detune span in Hz,
        // which is what makes each lock stage land on the same knob position at
        // every pitch and every detune; the floor keeps it acting at DETUNE 0.
        // DRIFT is deliberately NOT in the span: it fights COUPLING, and that
        // tug-of-war is the module.
        //
        // LOCK overrides the knob and its CV with a pull well past full lock.
        float push[kSaws] = {};
        const bool coupled = in.lock || in.coupling != 0.f;
        const float kappa = in.lock ? kLockKappa : couplingKappa(in.coupling);
        const bool needPhases = coupled || levelEngaged || s.measureInStep;
        float span = std::max(f0 * detuneAmount * offsetSpan(), kSpanFloor * f0);
        lastSpan = span;
        float sn[kSaws], cs[kSaws];
        if (needPhases) {
            const CouplingSineTable& sine = couplingSine();
            float re = 0.f, im = 0.f;
            for (int i = 0; i < kSaws; ++i) {
                sn[i] = sine.sinOf(phase[i]);
                cs[i] = sine.cosOf(phase[i]);
                re += cs[i];
                im += sn[i];
            }
            re /= (float) kSaws;
            im /= (float) kSaws;
            if (coupled) {
                float K = span * kappa;
                const float pushMax = 0.45f * f0;
                for (int i = 0; i < kSaws; ++i)
                    push[i] = detail::clamp(K * (im * cs[i] - re * sn[i]), -pushMax, pushMax);
            }
            // IN STEP: how in phase the seven saws are, 0 spread to 1 aligned.
            // Smoothed over 20 ms, so a filter following it moves with the
            // swells of the beating rather than buzzing at the beat rate.
            if (s.measureInStep)
                inStep += (std::sqrt(re * re + im * im) - inStep) * detail::clamp(dt / 0.02f, 0.f, 1.f);
        }

        // One clamp on the final increment, after every stage has had its say:
        // a stalled or reversed saw breaks polyBLEP.
        float inc[kSaws];
        for (int i = 0; i < kSaws; ++i) {
            driftRatio[i] += driftRatioStep[i];
            float hz = f0 * (1.f + sawOffset(i) * detuneAmount) * driftRatio[i] * fmRatio + push[i];
            inc[i] = detail::clamp(hz * dt, 1e-9f, 0.45f);
            lastIncrement[i] = inc[i];
        }

        // The saws.
        //
        // A random SCATTER crossfades from the old phases to the new over 6 ms,
        // equal-power because the two sets are uncorrelated. It used to jump
        // all seven saws on one sample with half a BLEP (a trigger cannot be
        // predicted, so only the half after the step exists), and with the
        // saws partly locked that step measured 3.7 V -- 60% over the biggest
        // edge the waveform makes on its own -- a click once per LFO cycle.
        // Aligned SCATTER is hard sync, where the edge IS the sound, so it
        // keeps the sharp step.
        const bool scatterRandom = in.scatter && !s.scatterAligned;
        if (scatterRandom)
            scatterFade = 0.f;
        else if (in.scatter)
            scatterFade = 1.f;
        const bool fading = scatterFade < 1.f;
        const float fadeIn = fading ? std::sin(0.5f * (float) M_PI * scatterFade) : 1.f;
        const float fadeOut = fading ? std::cos(0.5f * (float) M_PI * scatterFade) : 0.f;

        float sumMono = 0.f, sumLeft = 0.f, sumRight = 0.f;
        for (int i = 0; i < kSaws; ++i) {
            float p = phase[i] + inc[i];
            if (p >= 1.f)
                p -= 1.f;
            float value;
            if (in.scatter && s.scatterAligned) {
                float oldValue = bandlimitedSaw(p, inc[i]);
                p = 0.f;
                float newValue = bandlimitedSaw(p, inc[i]);
                value = 0.5f * (oldValue + newValue);
            } else {
                if (scatterRandom) {
                    fadeFrom[i] = p;
                    p = nextUnit();
                } else if (fading) {
                    float q = fadeFrom[i] + inc[i];
                    if (q >= 1.f)
                        q -= 1.f;
                    fadeFrom[i] = q;
                }
                value = bandlimitedSaw(p, inc[i]);
                if (fading)
                    value = value * fadeIn + bandlimitedSaw(fadeFrom[i], inc[i]) * fadeOut;
            }
            phase[i] = p;

            float g = (i == kCentre) ? gains.centre : gains.side;
            float v = g * value;
            sumMono += v;
            sumLeft += v * pan.left[i];
            sumRight += v * pan.right[i];
        }

        if (fading)
            scatterFade = std::min(1.f, scatterFade + dt / kScatterFadeSeconds);

        // The synchroscope's accumulators: travel of each saw relative to the
        // centre saw, summed from INCREMENTS. Differencing wrapped phases would
        // drop whole revolutions, which is exactly what the screen's smear is
        // made of. Monotonic, never reset: the screen differences reads.
        for (int i = 0; i < kSaws; ++i) {
            double d = (double) inc[i] - (double) inc[kCentre];
            net[i] += d;
            path[i] += std::fabs(d);
        }

        // Level. Locking the saws makes them add coherently -- up to ~8 dB
        // louder -- and uncompensated, COUPLING would mostly read as a volume
        // knob. The stage is bypassed at COUPLING 0, but only once the swarm
        // has actually let go (`levelEngaged`): switching it off the instant
        // the knob reached 0 left a locked swarm uncompensated, and a fast
        // COUPLING move from full to 0 measured +8.5 dB until the saws drifted
        // apart.
        //
        // The estimate is the power of the first THREE harmonics of the weighted
        // sum, from the phases the coupling block already has (Chebyshev, so no
        // extra lookups), with the tail assumed incoherent. The fundamental
        // alone is not enough, and it was tried: harmonics decohere faster than
        // the fundamental in a lock and cohere where it cancels in a splay, so a
        // fundamental-only estimate overcorrected both ends -- 1.4 dB too quiet
        // locked, 2.8 dB too loud splayed. It is smoothed over ~20 outer beat
        // periods so it follows locking without flattening the beating that IS
        // the super saw -- except in a full lock and for ~8 beat periods after
        // one. A locked swarm does not beat, so there the estimate follows
        // within 10 ms: LOCK's snap measured +5.6 dB with the slow estimate and
        // +1.0 dB with this. Released saws start in phase and swell deeply for
        // their first few beats (an aligned SCATTER swings -7 to +9 dB with no
        // level stage at all); following fast through that window turns the
        // swells into an even fade, -1.3 to +1.5 dB over the first second,
        // where a slower 250 ms follower pumped against them to -10 dB.
        float level = 1.f;
        if (coupled || levelEngaged) {
            float c1 = 0.f, s1 = 0.f, c2 = 0.f, s2 = 0.f, c3 = 0.f, s3 = 0.f;
            for (int i = 0; i < kSaws; ++i) {
                float g = (i == kCentre) ? gains.centre : gains.side;
                float c = cs[i], sv = sn[i];
                c1 += g * c;
                s1 += g * sv;
                c2 += g * (2.f * c * c - 1.f);
                s2 += g * (2.f * sv * c);
                c3 += g * c * (4.f * c * c - 3.f);
                s3 += g * sv * (3.f - 4.f * sv * sv);
            }
            static constexpr float kBasel = 1.6449341f;          // sum of 1/k^2
            static constexpr float kTail = kBasel - 1.f - 0.25f - 1.f / 9.f;
            float power = (c1 * c1 + s1 * s1) + (c2 * c2 + s2 * s2) * 0.25f
                        + (c3 * c3 + s3 * s3) / 9.f + gains.sumSquares * kTail;
            float ratio = power / (gains.sumSquares * kBasel);
            if (coupled && kappa >= kFullLockKappa) {
                fastFollow = detail::clamp(8.f / span, 0.1f, 3.f);   // covers the saws drifting apart
            } else if (in.scatter) {
                // SCATTER breaks whatever lock there was on one sample, and the
                // slow estimate stayed on the old, louder swarm: at COUPLING
                // +60% the level sagged 5.6 dB for over a second. Follow fast
                // while the saws re-gather. Resetting the estimate to "free" on
                // the scatter sample was tried and is wrong: it steps the gain
                // on one sample, which is a 3 V click of its own.
                fastFollow = std::max(fastFollow, detail::clamp(8.f / span, 0.1f, 3.f));
            } else {
                fastFollow = std::max(0.f, fastFollow - dt);
            }
            float tau = fastFollow > 0.f ? 0.01f : detail::clamp(20.f / span, 0.05f, 4.f);
            powerRatio += (ratio - powerRatio) * detail::clamp(dt / tau, 0.f, 1.f);
            level = detail::clamp(1.f / std::sqrt(std::max(powerRatio, 0.25f)), 0.3162f, 2.f);
            if (coupled) {
                levelEngaged = true;
            } else if (fastFollow <= 0.f && std::fabs(powerRatio - 1.f) < 0.1f) {
                levelEngaged = false;
                powerRatio = 1.f;
            }
        }

        // MIX is level-matched: normalising by the incoherent amplitude keeps
        // the centre saw alone and all seven at the same loudness.
        const float scale = level * invIncoherent;
        float fed = detail::clamp(sumMono * scale, -2.f, 2.f);
        feedbackHistory[1] = feedbackHistory[0];
        feedbackHistory[0] = fed;

        // sqrt(2) restores a side's half of the power; sqrt(3) is the saw's crest.
        const float volts = scale * kOutputRmsVolts * 1.7320508f * 1.4142136f;
        float left = sumLeft * volts;
        float right = sumRight * volts;

        if (s.highpass) {
            // Keyed on the normalised cutoff, not the pitch, so a sample-rate
            // change retunes it even when the note has not moved.
            float x = (float) M_PI * std::min(f0, s.sampleRate * 0.4f) * dt;
            if (x != cachedHighpassX) {
                cachedHighpassX = x;
                highpassG = prewarp(x);
            }
            left = highpassLeft.process(left, highpassG);
            right = highpassRight.process(right, highpassG);
        }

        StereoFrame out;
        out.left = legion::softLimit(left);
        out.right = legion::softLimit(right);

        // A NaN latched in the feedback history or a filter would never clear.
        if (!std::isfinite(out.left) || !std::isfinite(out.right)) {
            reset(rng);
            return StereoFrame();
        }
        return out;
    }

    // --- read by the synchroscope and the tests --------------------------------
    double travelNet(int saw) const { return net[saw]; }
    double travelPath(int saw) const { return path[saw]; }
    /** Phase of `saw` relative to the centre saw, in cycles, [-0.5, 0.5). */
    float relativePhase(int saw) const {
        float d = phase[saw] - phase[kCentre];
        d -= std::floor(d + 0.5f);
        return d;
    }
    /** How far FEEDBACK is currently bending the pitch, in octaves, smoothed
        over 50 ms. The screen defocuses the beam by it. */
    float feedbackThrow() const { return feedbackDepth; }
    /** IN STEP, 0..1: how in phase the seven saws are, smoothed over 20 ms.
        Only measured while EngineSettings::measureInStep is set. */
    float inStepAmount() const { return inStep; }
    /** The detune spread COUPLING is normalised by, in Hz. The screen scales
        its motion by it. */
    float spanHz() const { return lastSpan; }
    const MixGains& mixGainsNow() const { return gains; }
    float sawPhase(int saw) const { return phase[saw]; }
    float increment(int saw) const { return lastIncrement[saw]; }

private:
    float nextUnit() {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return (float) (rng >> 8) / 16777216.f;
    }

    /** One random walk per saw. One knob sets both depth and rate, because a
        swarm is both faster and wider than drift. */
    void updateDrift(float drift, float blockSeconds) {
        float d = detail::clamp(drift, 0.f, 1.f);
        if (d <= 0.f) {
            for (int i = 0; i < kSaws; ++i) {
                driftCents[i] *= 0.9f;
                if (std::fabs(driftCents[i]) < 1e-4f)
                    driftCents[i] = 0.f;
                setRatioTarget(i, driftCents[i]);
            }
            return;
        }
        float depthCents = 2.f + 58.f * d * d;
        float rateHz = 0.1f * std::pow(80.f, d);
        float follow = 1.f - std::exp(-blockSeconds * 2.f * (float) M_PI * rateHz);
        for (int i = 0; i < kSaws; ++i) {
            driftTimer[i] -= blockSeconds;
            if (driftTimer[i] <= 0.f) {
                driftTarget[i] = (nextUnit() * 2.f - 1.f) * depthCents;
                driftTimer[i] = (0.5f + nextUnit()) / rateHz;
            }
            driftTarget[i] = detail::clamp(driftTarget[i], -depthCents, depthCents);
            driftCents[i] += (driftTarget[i] - driftCents[i]) * follow;
            setRatioTarget(i, driftCents[i]);
        }
    }

    void setRatioTarget(int saw, float cents) {
        float target = cents == 0.f ? 1.f : std::pow(2.f, cents / 1200.f);
        if (target == 1.f && driftRatio[saw] == 1.f) {
            driftRatioStep[saw] = 0.f;
            return;
        }
        // Land exactly on 1 when the wander has died away, so an idle DRIFT
        // really is bit-identical to no DRIFT.
        if (target == 1.f && std::fabs(driftRatio[saw] - 1.f) < 1e-6f) {
            driftRatio[saw] = 1.f;
            driftRatioStep[saw] = 0.f;
            return;
        }
        driftRatioStep[saw] = (target - driftRatio[saw]) / (float) kControlBlock;
    }

    float phase[kSaws] = {};
    float driftCents[kSaws] = {};
    float driftTarget[kSaws] = {};
    float driftTimer[kSaws] = {};
    float driftRatio[kSaws] = {};
    float driftRatioStep[kSaws] = {};
    double net[kSaws] = {};
    double path[kSaws] = {};
    int controlCounter = 0;
    uint32_t rng = 1u;
    float feedbackHistory[2] = {};
    float powerRatio = 1.f;
    bool levelEngaged = false;
    float fastFollow = 0.f;
    float scatterFade = 1.f;
    float fadeFrom[kSaws] = {};
    float inStep = 0.f;
    float lastSpan = 1.f;
    float feedbackDepth = 0.f;
    float feedbackLow = 0.f;
    float bendMean = 1.f;
    float feedbackCoefficient = 0.f;
    float cachedFeedbackX = -1.f;
    OnePoleHighpass highpassLeft, highpassRight;
    float highpassG = 0.f;

    float cachedDetune = -1.f;
    float detuneAmount = 0.f;
    float cachedMix = -1.f;
    MixGains gains;
    float invIncoherent = 1.f;
    float cachedWidth = -1.f;
    PanGains pan;
    float cachedHighpassX = -1.f;
    float lastIncrement[kSaws] = {};
};

}  // namespace legion
}  // namespace shapetaker
}  // namespace apotheca

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif
