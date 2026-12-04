#pragma once
// INVOLUTION's module, one voice, with no jack patched but the two audio inputs: Shapetaker's
// Involution::process() (src/involution.cpp) for channel 0, its sums in the same order, so it sounds as
// the released module does with its knobs where `Controls` says. What a jack would do in Rack a MOD or
// an automation lane does here, by turning the knob (a setting), which glides through the module's own
// smoothers as a knob turned by hand does.
//
// What is left out, and why (docs/plans/shapetaker-ports-plan.md, "INVOLUTION"):
//   - the CV jacks and their attenuverters (no CV in Apotheca: MODs turn the knobs instead);
//   - 1 V/oct cutoff tracking (it follows a CV only);
//   - voices 1 to 15 (Rack's polyphony: an effect here has one stereo sound), so the per-voice cutoff
//     spread (voice 0 has none) and the polarity flip of voices 3 and up never apply;
//   - the CRT, the collars, the input-activity reading (pictures, not sound).
// Rack draws each voice's per-voice spread with rack::random; voice 0's is exactly 1, so nothing random
// is left: the same settings and the same sound in give the same sound out, every time.
//
// Levels: Rack's audio is +-5 V where Apotheca's is +-1, and the filter's drive and envelopes read
// volts, so the effect multiplies by kVolts on the way in and divides on the way out.
//
// The owner's own code, licensed to Apotheca (owner, 2026-12-02: "Yes I license them").

#include <algorithm>
#include <cmath>

#include "liquid_filter.hpp"
#include "lorenz.hpp"
#include "osc_helper.hpp"
#include "house.hpp"

namespace apotheca {
namespace shapetaker {

struct InvolutionCore {
    enum Routing { kParallel, kSerialAB, kSerialBA, kMidSide };
    enum ChaosDestination { kChaosCutoff, kChaosCutoffResonance, kChaosFullField };
    enum Character { kStill, kLiquid, kVolatile };

    static constexpr float kVolts = 5.f; // Rack's audio level for Apotheca's full scale

    // The module's constants (Involution, src/involution.cpp), as they are.
    static constexpr float MOD_RATE_MIN_HZ = 0.01f;
    static constexpr float MOD_RATE_MAX_HZ = 10.f;
    static constexpr float MOD_RATE_DEFAULT_HZ = 0.5f;
    static constexpr float PARAM_SMOOTH_TC = 0.015f;
    static constexpr float CUTOFF_CV_SMOOTH_TC = 0.002f;
    static constexpr float RESONANCE_CV_SMOOTH_TC = 0.002f;
    static constexpr float CUTOFF_HZ_BASE = 20.f;
    static constexpr float CUTOFF_HZ_OCTAVES = 10.f;
    static constexpr float CHAOS_CUTOFF_RANGE = 0.15f;
    static constexpr float NYQUIST_HEADROOM_RATIO = 0.45f;
    static constexpr float COUPLE_MAX_GAIN = 0.78f;
    static constexpr float COUPLE_SAT_SCALE = 0.20f;
    static constexpr float COUPLE_SAT_SWING = 5.f;
    static constexpr float SPREAD_MAX_OCTAVES = 3.f;
    static constexpr float CHAOS_RESONANCE_RANGE = 0.11f;
    static constexpr float CHAOS_COUPLE_RANGE = 0.16f;
    static constexpr float CHAOS_FORM_RANGE = 0.12f;
    static constexpr float OUTPUT_SOFT_KNEE = 10.f;
    static constexpr float OUTPUT_SOFT_LIMIT = 12.f;
    static constexpr float FILTER_INPUT_DRIVE = 2.0f;
    static constexpr float DRIFT_RATE_HZ = 0.17f;
    static constexpr float DRIFT_AMOUNT = 0.0015f;

    // The knobs and the menu, as the module holds them (params in their own units: RESONANCE is the Q,
    // 0.707 to 1.6; the cutoffs 0..1 of the knob; MOD RATE in Hz). The usual values are the module's.
    struct Controls {
        float cutoffA = 1.f, cutoffB = 1.f;
        float resonanceA = LiquidFilter::RESONANCE_MIN, resonanceB = LiquidFilter::RESONANCE_MIN;
        float couple = 0.f, mod = 0.f, form = 0.f, spread = 0.f;
        float modRate = MOD_RATE_DEFAULT_HZ;
        int routing = kParallel;
        int chaosDestination = kChaosFullField;
        int character = kLiquid;
        bool opposedForm = false;
        bool frozen = false;
    };

    void setSampleRate(float sr) {
        sampleRate = sr;
        sampleTime = 1.f / sr;
        dcCoeff = 1.f - (2.f * float(M_PI) * 10.f / sr);
        a.filter.setSampleRate(sr);
        b.filter.setSampleRate(sr);
    }

    // onReset() for what sounds: the attractors, the filters and every smoother. The smoothers take the
    // knobs where `c` has them (the module's resetGlobalSmoothers and resetVoiceState read the params).
    void reset(const Controls& c) {
        lorenzGen.reset();
        driftGen.reset();
        resetFilters();
        cutoffASmooth.reset(c.cutoffA), cutoffBSmooth.reset(c.cutoffB);
        resonanceASmooth.reset(c.resonanceA), resonanceBSmooth.reset(c.resonanceB);
        coupleSmooth.reset(c.couple), modSmooth.reset(c.mod), formSmooth.reset(c.form), spreadSmooth.reset(c.spread);
        modRateSmooth.reset(c.modRate);
        a.cutoffSmoother.reset(c.cutoffA), b.cutoffSmoother.reset(c.cutoffB);
        a.resonanceSmoother.reset(c.resonanceA), b.resonanceSmoother.reset(c.resonanceB);
        coupleSmoother.reset(c.couple), modSmoother.reset(c.mod), formSmoother.reset(c.form);
    }
    // Now and then: the resamplers' smallest numbers to zero (house.hpp). Not the module's (its were FIRs).
    void settle() {
        a.filter.settle();
        b.filter.settle();
    }
    float upsamplerLoudest() const { return std::fmax(a.filter.upsamplerLoudest(), b.filter.upsamplerLoudest()); } // (tests)
    // The voice alone (resetVoiceState for channel 0, without its smoothers): what sleeping lets go of.
    void resetFilters() {
        for (Lane* lane : {&a, &b}) {
            lane->filter.reset();
            lane->dcLastIn = lane->dcLastOut = 0.f;
            lane->pitchOctSmoother.reset(0.f);
        }
        coupledOutputA = coupledOutputB = 0.f;
    }

    // What runs every sample whatever the sound: the knobs' smoothers and the two attractors. A sample
    // of process() is this, then voice(). (Split so that a sleeping effect still moves its chaos on, to
    // the bit, as process() of silence would.)
    void control(const Controls& c) {
        cutoffA = cutoffASmooth.process(c.cutoffA, sampleTime);
        cutoffB = cutoffBSmooth.process(c.cutoffB, sampleTime);
        resonanceA = resonanceASmooth.process(c.resonanceA, sampleTime);
        resonanceB = resonanceBSmooth.process(c.resonanceB, sampleTime);
        coupleSmooth.process(clamp(c.couple, 0.f, 1.f), sampleTime, PARAM_SMOOTH_TC);
        modSmooth.process(clamp(c.mod, 0.f, 1.f), sampleTime, PARAM_SMOOTH_TC);
        formSmooth.process(clamp(c.form, 0.f, 1.f), sampleTime, PARAM_SMOOTH_TC);
        spreadAmount = spreadSmooth.process(clamp(c.spread, 0.f, 1.f), sampleTime, PARAM_SMOOTH_TC);
        const float modRateTarget = clamp(c.modRate, MOD_RATE_MIN_HZ, MOD_RATE_MAX_HZ);
        const float modRate = modRateSmooth.process(modRateTarget, sampleTime);
        if (!c.frozen) {
            lorenzGen.process(modRate, sampleTime);
            driftGen.process(DRIFT_RATE_HZ, sampleTime);
        }
    }

    // One sample of voice 0, after control(): `inA`, `inB` in volts; the two outputs in volts.
    void voice(const Controls& c, float inA, float inB, float& outA, float& outB) {
        float audioA = inA, audioB = inB;
        if (!std::isfinite(audioA)) audioA = 0.f;
        if (!std::isfinite(audioB)) audioB = 0.f;

        const float lorenzAxes[3] = {clamp(lorenzGen.getX(), -1.f, 1.f), clamp(lorenzGen.getY(), -1.f, 1.f), clamp(lorenzGen.getZ(), -1.f, 1.f)};
        const float driftAxes[3] = {clamp(driftGen.getX(), -1.f, 1.f), clamp(driftGen.getY(), -1.f, 1.f), clamp(driftGen.getZ(), -1.f, 1.f)};
        const float spreadOctaves = spreadAmount * SPREAD_MAX_OCTAVES;
        const float stereoSpreadRatio = exp2Octaves(spreadOctaves * 0.5f);
        const float resonanceChaosSpan = (LiquidFilter::RESONANCE_MAX - LiquidFilter::RESONANCE_MIN) * CHAOS_RESONANCE_RANGE;
        const float character = characterScale(c.character);

        float voiceCouple = coupleSmoother.process(clamp(c.couple, 0.f, 1.f), sampleTime, PARAM_SMOOTH_TC);
        const float voiceMod = modSmoother.process(clamp(c.mod, 0.f, 1.f), sampleTime, PARAM_SMOOTH_TC);
        float voiceForm = formSmoother.process(clamp(c.form, 0.f, 1.f), sampleTime, PARAM_SMOOTH_TC);

        const float polarity = 1.f; // (c >= 3 ? -1 : 1), c = 0
        const float chaosA = lorenzAxes[0] * polarity * voiceMod;
        const float chaosB = lorenzAxes[1] * polarity * voiceMod;
        const float chaosField = lorenzAxes[2] * polarity * voiceMod;
        const float voiceDrift = driftAxes[0] * polarity;

        float cutoffAHz = laneCutoffHz(a, cutoffA, chaosA);
        float cutoffBHz = laneCutoffHz(b, cutoffB, chaosB);
        float voiceResA = a.resonanceSmoother.process(clamp(resonanceA, LiquidFilter::RESONANCE_MIN, LiquidFilter::RESONANCE_MAX), sampleTime, RESONANCE_CV_SMOOTH_TC);
        float voiceResB = b.resonanceSmoother.process(clamp(resonanceB, LiquidFilter::RESONANCE_MIN, LiquidFilter::RESONANCE_MAX), sampleTime, RESONANCE_CV_SMOOTH_TC);

        if (c.chaosDestination >= kChaosCutoffResonance) {
            voiceResA = clamp(voiceResA + chaosField * resonanceChaosSpan, LiquidFilter::RESONANCE_MIN, LiquidFilter::RESONANCE_MAX);
            voiceResB = clamp(voiceResB - chaosField * resonanceChaosSpan, LiquidFilter::RESONANCE_MIN, LiquidFilter::RESONANCE_MAX);
        }
        if (c.chaosDestination == kChaosFullField) {
            voiceForm = clamp(voiceForm + chaosField * CHAOS_FORM_RANGE, 0.f, 1.f);
            voiceCouple = clamp(voiceCouple + chaosField * CHAOS_COUPLE_RANGE * voiceCouple, 0.f, 1.f);
        }
        const float voiceFormA = voiceForm;
        const float voiceFormB = c.opposedForm ? 1.f - voiceForm : voiceForm;

        const float microSpread = 1.f; // voiceCutoffSpreadMult[0]
        const float driftMult = 1.f + voiceDrift * DRIFT_AMOUNT;
        cutoffAHz = clamp(cutoffAHz * microSpread * driftMult / stereoSpreadRatio, CUTOFF_HZ_BASE, sampleRate * NYQUIST_HEADROOM_RATIO);
        cutoffBHz = clamp(cutoffBHz * microSpread * driftMult * stereoSpreadRatio, CUTOFF_HZ_BASE, sampleRate * NYQUIST_HEADROOM_RATIO);

        if (c.routing == kMidSide) {
            const float mid = (audioA + audioB) * 0.5f;
            const float side = (audioA - audioB) * 0.5f;
            audioA = mid;
            audioB = side;
        }

        const float couplingGain = COUPLE_MAX_GAIN * smoothstep01(voiceCouple);
        const float inputA = audioA + saturateCoupling(coupledOutputB) * couplingGain;
        const float inputB = audioB + saturateCoupling(coupledOutputA) * couplingGain;
        float processedA = 0.f, processedB = 0.f;
        if (c.routing == kSerialAB) {
            processedA = a.filter.process(inputA, cutoffAHz, voiceResA, FILTER_INPUT_DRIVE, voiceFormA, character);
            processedB = b.filter.process(inputB + processedA * 0.72f, cutoffBHz, voiceResB, FILTER_INPUT_DRIVE, voiceFormB, character);
        } else if (c.routing == kSerialBA) {
            processedB = b.filter.process(inputB, cutoffBHz, voiceResB, FILTER_INPUT_DRIVE, voiceFormB, character);
            processedA = a.filter.process(inputA + processedB * 0.72f, cutoffAHz, voiceResA, FILTER_INPUT_DRIVE, voiceFormA, character);
        } else {
            processedA = a.filter.process(inputA, cutoffAHz, voiceResA, FILTER_INPUT_DRIVE, voiceFormA, character);
            processedB = b.filter.process(inputB, cutoffBHz, voiceResB, FILTER_INPUT_DRIVE, voiceFormB, character);
        }
        processedA = processDCBlock(processedA, a.dcLastIn, a.dcLastOut, dcCoeff);
        processedB = processDCBlock(processedB, b.dcLastIn, b.dcLastOut, dcCoeff);
        processedA = softOutputGuard(processedA);
        processedB = softOutputGuard(processedB);
        coupledOutputA = processedA;
        coupledOutputB = processedB;
        if (c.routing == kMidSide) {
            const float mid = processedA, side = processedB;
            processedA = softOutputGuard(mid + side);
            processedB = softOutputGuard(mid - side);
        }
        outA = processedA;
        outB = processedB;
    }

    // The module's helpers, as they are.
    static float characterScale(int character) { return character == kStill ? 0.f : (character == kVolatile ? 1.65f : 1.f); }
    static inline float smoothstep01(float x) {
        x = clamp(x, 0.f, 1.f);
        return x * x * (3.f - 2.f * x);
    }
    static inline float softOutputGuard(float x) {
        if (!std::isfinite(x)) return 0.f;
        const float ax = std::abs(x);
        if (ax <= OUTPUT_SOFT_KNEE) return x;
        const float range = std::max(OUTPUT_SOFT_LIMIT - OUTPUT_SOFT_KNEE, 0.1f);
        const float limited = OUTPUT_SOFT_KNEE + range * OscillatorHelper::fastTanh((ax - OUTPUT_SOFT_KNEE) / range);
        return std::copysign(limited, x);
    }
    static inline float cutoffNormalizedToHz(float cutoff) {
        const float c = clamp(cutoff, 0.f, 1.f);
        const float shaped = c * std::sqrt(c);
        return CUTOFF_HZ_BASE * exp2Octaves(shaped * CUTOFF_HZ_OCTAVES);
    }
    static inline float saturateCoupling(float x) { return OscillatorHelper::fastTanh(x * COUPLE_SAT_SCALE) * COUPLE_SAT_SWING; }

    struct Lane {
        LiquidFilter filter;
        FastSmoother cutoffSmoother, resonanceSmoother, pitchOctSmoother;
        float dcLastIn = 0.f, dcLastOut = 0.f;
    };

    float laneCutoffHz(Lane& lane, float baseCutoff, float chaos) {
        float cutoffNorm = clamp(baseCutoff + chaos * CHAOS_CUTOFF_RANGE, 0.f, 1.f);
        cutoffNorm = lane.cutoffSmoother.process(cutoffNorm, sampleTime, CUTOFF_CV_SMOOTH_TC);
        const float hz = cutoffNormalizedToHz(cutoffNorm);
        lane.pitchOctSmoother.process(0.f, sampleTime, CUTOFF_CV_SMOOTH_TC); // (moved on, unused: no tracking)
        return hz;
    }

    Lane a, b;
    LorenzAttractor lorenzGen, driftGen;
    FastSmoother cutoffASmooth, cutoffBSmooth, resonanceASmooth, resonanceBSmooth;
    FastSmoother coupleSmooth, modSmooth, formSmooth, spreadSmooth, modRateSmooth;
    FastSmoother coupleSmoother, modSmoother, formSmoother; // voice 0's own
    float cutoffA = 1.f, cutoffB = 1.f, resonanceA = 0.707f, resonanceB = 0.707f, spreadAmount = 0.f;
    float coupledOutputA = 0.f, coupledOutputB = 0.f;
    float sampleRate = 48000.f, sampleTime = 1.f / 48000.f, dcCoeff = 0.995f;
};

} // namespace shapetaker
} // namespace apotheca
