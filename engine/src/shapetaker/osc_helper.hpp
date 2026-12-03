#pragma once
// Shapetaker's OscillatorHelper (src/dsp/oscillators.hpp), the parts CLAIRAUDIENT and INVOLUTION use,
// copied with only rack::'s clamp and crossfade replaced by the house's (house.hpp). The owner's own code, licensed to Apotheca
// (owner, 2026-12-02: "Yes I license them"; docs/plans/shapetaker-ports-plan.md).
//
// SIGN: fastSin2Pi returns -sin(2 pi phase), as Shapetaker's OscillatorHelper does (its DistortionEngine's
// copy returns +sin). Kept: the ports sound as the modules do.

#include <cmath>
#include <cstdint>

#include "house.hpp"

namespace apotheca {
namespace shapetaker {

struct OscillatorHelper {
    static float softenShapeEdges(float shape) {
        constexpr float knee = 0.02f;
        if (shape < 0.f) {
            const float t = (shape + knee) / knee;
            if (t <= 0.f) return 0.f;
            return (-t * t * t + 2.f * t * t) * knee;
        }
        if (shape > 1.f) {
            const float t = (1.f + knee - shape) / knee;
            if (t <= 0.f) return 1.f;
            return 1.f - (-t * t * t + 2.f * t * t) * knee;
        }
        if (shape < knee) {
            const float t = shape / knee;
            return (-t * t * t + 2.f * t * t) * knee;
        }
        if (shape > 1.f - knee) {
            const float t = (1.f - shape) / knee;
            return 1.f - (-t * t * t + 2.f * t * t) * knee;
        }
        return shape;
    }

    static inline float fastTanh(float x) {
        const float x2 = x * x;
        if (x2 > 25.0f) return x > 0.0f ? 1.0f : -1.0f;
        const float a = x * (135135.0f + x2 * (17325.0f + x2 * (378.0f + x2)));
        const float b = 135135.0f + x2 * (62370.0f + x2 * (3150.0f + x2 * 28.0f));
        const float y = a / b;
        return y < -1.0f ? -1.0f : (y > 1.0f ? 1.0f : y);
    }

    static inline float fastSin2Pi(float phase) {
        const int32_t phaseInt = static_cast<int32_t>(phase);
        float frac = phase - static_cast<float>(phaseInt);
        if (frac < 0.f) frac += 1.f;
        const float x = frac * 2.f - 1.f;
        const float absX = x < 0.f ? -x : x;
        const float y = 4.f * x * (1.f - absX);
        const float absY = y < 0.f ? -y : y;
        return y * (0.225f * (absY - 1.f) + 1.f);
    }

    static float voicedSigmoidSaw(float phase, float blend, float range, float center, float lowShape, float airGain, float season) {
        const float linearSaw = 2.f * phase - 1.f;
        const float baseSaw = linearSaw * (1.f - 0.245f * linearSaw * linearSaw);
        float sigmoidInput = (phase - center) * range * 2.f;
        sigmoidInput += fastSin2Pi(phase * 3.f) * 0.03f * season;
        const float sigmoidOutput = fastTanh(sigmoidInput);
        float result = linearSaw * (1.f - blend) + sigmoidOutput * blend;
        if (airGain > 0.f) result += fastSin2Pi(phase * 7.f) * 0.008f * season * airGain;
        const float shaped = fastTanh(result * 1.05f) * 0.95f;
        return crossfade(baseSaw, shaped, lowShape);
    }

    static float polyBLEP(float t) {
        if (t >= 0.f && t < 1.f) return t + t - t * t - 1.f;
        if (t > -1.f && t < 0.f) return t + t + t * t + 1.f;
        return 0.f;
    }

    static float pwmWithPolyBLEP(float phase, float pulseWidth, float dt) {
        float output = (phase < pulseWidth) ? 1.f : -1.f;
        if (phase < dt) output += polyBLEP(phase / dt);
        if (phase > 1.f - dt) output += polyBLEP((phase - 1.f) / dt);
        if (phase > pulseWidth && phase < pulseWidth + dt) output -= polyBLEP((phase - pulseWidth) / dt);
        if (phase > pulseWidth - dt && phase < pulseWidth) output -= polyBLEP((phase - pulseWidth) / dt);
        return output;
    }
};

// Shapetaker's AudioProcessor::processDCBlock (src/dsp/audio.hpp).
inline float processDCBlock(float input, float& lastInput, float& lastOutput, float coefficient) {
    const float output = input - lastInput + coefficient * lastOutput;
    lastInput = input;
    lastOutput = output;
    return output;
}

// Shapetaker's FastSmoother (src/dsp/delays.hpp): a one-pole that takes its first target at once.
struct FastSmoother {
    float value = 0.f;
    bool initialized = false;
    float process(float target, float sampleTime, float timeConstant) {
        if (!initialized) {
            value = target;
            initialized = true;
            return value;
        }
        if (timeConstant < 1e-6f) timeConstant = 1e-6f;
        const float alpha = sampleTime / (timeConstant + sampleTime);
        value += alpha * (target - value);
        return value;
    }
    float process(float target, float sampleTime) { return process(target, sampleTime, 0.001f); }
    void reset(float initialValue = 0.f) {
        value = initialValue;
        initialized = false; // (as Shapetaker's: the next target is then taken at once)
    }
};

} // namespace shapetaker
} // namespace apotheca
