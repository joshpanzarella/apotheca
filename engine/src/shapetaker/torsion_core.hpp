#pragma once
// TORSION's voice: the owner's Shapetaker module Torsion (src/torsion.cpp, its process(), and src/torsion/dsp.hpp),
// its sums in the module's order, split so an instrument can run it a key at a time:
//   beginSample()          what the module does once a sample for all its channels (the menu's oversampling and
//                          feedback source, the chorus's incremental clear, the vintage clock bleed, the
//                          chorus's on/off ramp);
//   voiceSample(ch, ...)   one channel's sample: the six-stage DCW contour (the module's stage envelope, which is
//                          both the brightness and the loudness), the two phase-distortion lines A and B, the sub,
//                          the feedback, the interaction, the output saturation, brought down by the house's
//                          half-band filters (house.hpp's Downsampler: the module's were Rack's sinc decimators),
//                          the vintage hiss, the DC blocker and the chorus. Volts out, as the module's jacks.
// The module, for channels 0..N-1, is beginSample() then voiceSample() for each.
//
// What is the module's and what is not (docs/plans/shapetaker-ports-plan.md, "TORSION"):
//   - VCV Rack's helpers are the house's (house.hpp: clamp, crossfade, 2^x, the decimators); eucMod and rescale are
//     one line each, written here. So the port is the module within what tools/shapetaker_compare/torsion.sh
//     measures, not to the bit.
//   - Rack's dice (rack::random, for the vintage drift and the hiss table) are fixed numbers here: the hiss table
//     from a fixed seed, each channel's drift from seedVoice() (the instrument hands it the strike's seed).
//   - The GATE jack is always patched: a key is a gate. So the module's free-running contour (no gate, no trigger)
//     and its trigger-only one-shot are not here; STAGE TRIG with GATE (a retrigger) is a key struck again
//     (VoiceIn::retrig). The TORSION, FEEDBACK and STAGE RATE CV jacks are not here either: a macro turns the knob
//     itself (so the two CV attenuverters have nothing to do), and the knob's own path is the one the module runs
//     with nothing patched.
//   - The stage lights, the collars, the EDGE output and the panel theme are pictures and are not here.
// Nothing here allocates; Module is large (the chorus's delay lines), so it lives on the heap (the instrument's
// State). The owner's own code, licensed to Apotheca (owner, 2026-12-02: "Yes I license them").

#include <cmath>
#include <cstdint>
#include <initializer_list>

#include "house.hpp"
#include "osc_helper.hpp"

namespace apotheca {
namespace shapetaker {
namespace torsion {

// ==== src/torsion/dsp.hpp (the owner's, Rack-free: its own clamp is the house's here) ====

inline float wrap01(float phase) {
    if (!std::isfinite(phase)) return 0.f;
    phase -= std::floor(phase);
    return phase < 0.f ? phase + 1.f : phase;
}

enum class SyncMode { Off, AResetsB, BResetsA };

struct PhaseState {
    float a = 0.f;
    float b = 0.f;
    float sub = 0.f;
};

// Advances both audible phases and the sub oscillator by one (possibly oversampled) step. Keeping this
// independent of envelope amplitude ensures that non-reset voices genuinely free-run while silent.
inline void advancePhases(PhaseState& phase, float freqA, float freqB, float sampleTime, SyncMode syncMode) {
    phase.a += freqA * sampleTime;
    const bool wrappedA = phase.a >= 1.f || phase.a < 0.f;
    if (wrappedA) phase.a = wrap01(phase.a);
    phase.b += freqB * sampleTime;
    const bool wrappedB = phase.b >= 1.f || phase.b < 0.f;
    if (wrappedB) phase.b = wrap01(phase.b);
    // Preserve the fractional time following the source oscillator's wrap.
    if (syncMode == SyncMode::AResetsB && wrappedA) {
        phase.b = wrap01(phase.a * (freqB / std::fmax(freqA, 1e-6f)));
    } else if (syncMode == SyncMode::BResetsA && wrappedB) {
        phase.a = wrap01(phase.b * (freqA / std::fmax(freqB, 1e-6f)));
    }
    phase.sub = wrap01(phase.sub + freqA * 0.5f * sampleTime);
}

struct Stereo {
    float left = 0.f;
    float right = 0.f;
};

// Decode center/difference before saturation and decimation so both stereo paths receive precisely the same
// gain, nonlinear, and anti-alias treatment.
inline Stereo makeStereoDrive(float center, float difference, float spread, float outputGain) {
    spread = clamp(spread, 0.f, 1.f);
    return Stereo{(center + difference * spread) * outputGain, (center - difference * spread) * outputGain};
}
inline float symmetryOffset(float symmetry) { return clamp(symmetry, 0.f, 1.f) - 0.5f; }
inline float approach(float current, float target, float retained) {
    retained = clamp(retained, 0.f, 1.f);
    return current + (target - current) * (1.f - retained);
}
// A gate release must finish the configured stage walk even if its current stage is at zero.
inline bool releaseHasWork(bool stageWasActive, float envelope, float silenceThreshold = 1e-4f) {
    return stageWasActive || envelope > silenceThreshold;
}

// ==== src/torsion.cpp, before the module struct ====

inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
// Euclidean remainder (0 <= r < b for b > 0) and a straight-line map: one line each, the house's.
inline float eucMod(float a, float b) {
    const float m = std::fmod(a, b);
    return m < 0.f ? m + b : m;
}
inline float rescale(float x, float xa, float xb, float ya, float yb) { return ya + (x - xa) / (xb - xa) * (yb - ya); }

constexpr float kC4Hz = 261.6256f; // the module's 0 V

// 1-pole high-pass DC blocker: y[n] = x[n] - x[n-1] + coeff * y[n-1]
struct DcBlocker {
    float x1 = 0.f, y1 = 0.f;
    float process(float x, float coeff) {
        const float y = x - x1 + coeff * y1;
        x1 = x;
        y1 = y;
        return y;
    }
    void reset() { x1 = y1 = 0.f; }
};

inline float softWarpAmount(float amount) {
    // Gentle knee near zero to avoid audible "kick" when torsion leaves 0%
    constexpr float knee = 0.04f;
    if (amount <= knee) return (amount * amount) / knee; // quadratic fade-in, continuous at knee
    return amount;
}

enum class CZWarpShape { Single, Resonant, Double, SawPulse, Pulse, Count };

inline float shapeBias(float symmetry, float amount) {
    symmetry = clamp(symmetry, 0.f, 1.f);
    amount = clamp(amount, 0.f, 1.f);
    const float centered = symmetryOffset(symmetry);
    return centered * (0.35f + 0.25f * amount);
}

// The module's pow() table for the curve shaping: built once (powTableBuild(), on the app thread: the instrument's
// constructor), read on the audio thread.
constexpr int kFastPowTSize = 256;
constexpr int kFastPowExpSize = 128;
constexpr float kFastPowExpMin = 0.05f;
constexpr float kFastPowExpMax = 5.f;
struct PowTable {
    float v[kFastPowExpSize][kFastPowTSize];
    PowTable() {
        for (int ei = 0; ei < kFastPowExpSize; ++ei) {
            const float expVal = kFastPowExpMin + (kFastPowExpMax - kFastPowExpMin) * ((float)ei / (kFastPowExpSize - 1));
            for (int ti = 0; ti < kFastPowTSize; ++ti) {
                const float tVal = (float)ti / (kFastPowTSize - 1);
                v[ei][ti] = std::pow(tVal, expVal);
            }
        }
    }
};
inline const PowTable& powTable() {
    static const PowTable table; // (C++11: built once, the first call)
    return table;
}
inline void powTableBuild() { (void)powTable(); }

inline float fastPowLookup(float t, float exponent) {
    t = clamp(t, 0.f, 1.f);
    exponent = clamp(exponent, kFastPowExpMin, kFastPowExpMax);
    if (t <= 0.f) return 0.f;
    if (t >= 1.f) return 1.f;
    const PowTable& table = powTable();
    const float ePos = (exponent - kFastPowExpMin) * (kFastPowExpSize - 1) / (kFastPowExpMax - kFastPowExpMin);
    const int eIdx = clamp((int)ePos, 0, kFastPowExpSize - 2);
    const float eFrac = ePos - (float)eIdx;
    const float tPos = t * (kFastPowTSize - 1);
    const int tIdx = clamp((int)tPos, 0, kFastPowTSize - 2);
    const float tFrac = tPos - (float)tIdx;
    const float v00 = table.v[eIdx][tIdx];
    const float v01 = table.v[eIdx][tIdx + 1];
    const float v10 = table.v[eIdx + 1][tIdx];
    const float v11 = table.v[eIdx + 1][tIdx + 1];
    const float v0 = crossfade(v00, v01, tFrac);
    const float v1 = crossfade(v10, v11, tFrac);
    return crossfade(v0, v1, eFrac);
}

inline float fastTanh(float x) { return OscillatorHelper::fastTanh(x); }
inline float fastSin2Pi(float x) { return OscillatorHelper::fastSin2Pi(x); }
// Shapetaker's OscillatorHelper::accurateSin2Pi (src/dsp/oscillators.hpp): -sin(2 pi phase), as fastSin2Pi.
inline float accurateSin2Pi(float phase) {
    const int32_t phaseInt = static_cast<int32_t>(phase);
    float frac = phase - static_cast<float>(phaseInt);
    if (frac < 0.f) frac += 1.f;
    float x = 4.f * frac;
    if (x > 3.f) x -= 4.f;
    else if (x > 1.f) x = 2.f - x;
    const float z = x * 1.57079632679f;
    const float z2 = z * z;
    const float s = z * (1.f + z2 * (-1.66666667e-1f + z2 * (8.33333333e-3f + z2 * (-1.98412698e-4f + z2 * 2.75573192e-6f))));
    return -s;
}
constexpr float kInv2Pi = 0.15915494309189535f;
// Shapetaker's AudioProcessor::softLimit (src/dsp/audio.hpp): a plain tanh.
inline float softLimit(float input, float limit) {
    if (limit <= 0.f) return 0.f;
    return limit * std::tanh(input / limit);
}

constexpr float kSawPulseCurve = 0.45f;

inline float warpSegment(float phase, float breakPoint, float attackCurve, float releaseCurve) {
    const float minBreak = 0.02f;
    const float maxBreak = 0.98f;
    breakPoint = clamp(breakPoint, minBreak, maxBreak);
    attackCurve = clamp(attackCurve, 0.05f, 4.f);
    releaseCurve = clamp(releaseCurve, 0.05f, 4.f);
    if (phase < breakPoint) {
        float t = breakPoint <= 0.f ? 0.f : phase / breakPoint;
        t = clamp(t, 0.f, 1.f);
        return 0.5f * fastPowLookup(t, attackCurve);
    }
    const float denom = 1.f - breakPoint;
    float t = denom <= 0.f ? 1.f : (phase - breakPoint) / denom;
    t = clamp(t, 0.f, 1.f);
    return 0.5f + 0.5f * (1.f - fastPowLookup(1.f - t, releaseCurve));
}

// DCW 0 sits at a break point of 0.5 (a pure sine); the sweep runs 0.5 -> 0.02 (the module's note says why).
inline float computeBreakPoint(float amount, float bias) {
    const float baseBreak = clamp(0.5f - amount * 0.48f, 0.02f, 0.98f);
    return clamp(baseBreak + bias, 0.02f, 0.98f);
}

inline float applyCZWarp(float phase, float amount, float bias, CZWarpShape shape) {
    amount = clamp(amount, 0.f, 1.f);
    phase = eucMod(phase, 1.f);
    if (amount <= 1e-5f) return phase;
    const float breakPoint = computeBreakPoint(amount, bias);
    switch (shape) {
    case CZWarpShape::Single: return warpSegment(phase, breakPoint, 1.f, 1.f);
    case CZWarpShape::Resonant: {
        const float attackCurve = lerp(1.f, 0.22f, amount);
        const float releaseCurve = lerp(1.f, 2.8f, amount);
        return warpSegment(phase, breakPoint, attackCurve, releaseCurve);
    }
    case CZWarpShape::Double: {
        const float localPhase = (phase < 0.5f) ? phase * 2.f : (phase - 0.5f) * 2.f;
        const float localBreak = clamp(breakPoint * lerp(1.f, 0.55f, amount), 0.02f, 0.98f);
        const float warped = warpSegment(localPhase, localBreak, 1.f, 1.f);
        return (phase < 0.5f) ? warped * 0.5f : 0.5f + warped * 0.5f;
    }
    case CZWarpShape::SawPulse: {
        const float t = fastPowLookup(amount, kSawPulseCurve);
        const float sawBreak = clamp(breakPoint * lerp(1.f, 0.28f, t), 0.02f, 0.95f);
        const float attackCurve = lerp(1.f, 0.25f, t);
        const float releaseCurve = lerp(1.f, 0.12f, t);
        return warpSegment(phase, sawBreak, attackCurve, releaseCurve);
    }
    case CZWarpShape::Pulse: {
        const float pulseBreak = clamp(breakPoint * lerp(1.f, 0.18f, amount), 0.02f, 0.9f);
        const float attackCurve = lerp(1.f, 0.6f, amount);
        const float releaseCurve = lerp(1.f, 2.2f, amount);
        return warpSegment(phase, pulseBreak, attackCurve, releaseCurve);
    }
    default: break;
    }
    return phase;
}

struct WarpVoiceCompensation {
    float gain = 1.f;
    float bodyBlend = 0.f;
};
inline WarpVoiceCompensation warpVoiceCompensation(CZWarpShape shape) {
    switch (shape) {
    case CZWarpShape::Resonant: return {0.93f, 0.035f};
    case CZWarpShape::Double: return {0.97f, 0.02f};
    case CZWarpShape::SawPulse: return {0.91f, 0.05f};
    case CZWarpShape::Pulse: return {0.89f, 0.065f};
    case CZWarpShape::Single:
    default: return {1.f, 0.f};
    }
}

inline float czResonantPartial(float phase, float amount, float harmonicRestraint) {
    amount = clamp(amount, 0.f, 1.f);
    if (amount <= 1e-5f) return 0.f;
    phase = eucMod(phase, 1.f);
    // Resonance sweeps to 16x: a synced high-ratio sine windowed by the fundamental.
    const float resonanceRatio = crossfade(1.75f, 16.f, amount);
    const float partial = accurateSin2Pi(phase * resonanceRatio);
    const float rise = clamp(phase * 2.4f, 0.f, 1.f);
    const float fall = clamp((1.f - phase) * 3.2f, 0.f, 1.f);
    float window = std::fmin(rise, fall);
    window = window * window * (3.f - 2.f * window);
    const float resonantLevel = 0.85f * amount * harmonicRestraint;
    return partial * window * resonantLevel;
}

// ==== the module (struct Torsion) ====

enum InteractionMode { kIndependent, kCrossPhaseMod, kDcwFollow, kRingMod, kInteractions };
enum DcwRelationship { kParallel, kOpposed, kAEnvelopeBFixed, kAFixedBEnvelope, kRelationships };
enum FeedbackSource { kFeedbackClean, kFeedbackClassic, kFeedbackSources };

constexpr int kNumStages = 6;
constexpr int kVoices = 8;  // the instrument's keys (the module's 16 channels: an Apotheca track has 8 keys)
constexpr float kOutputScale = 5.f;
constexpr float kVoiceSumGain = 0.6f;
constexpr float kOutputDrive = 1.2f;
constexpr float kOutputTrim = 0.9f;
constexpr float kStageRateBase = 10.f;
constexpr float kStageTimeOctaves = 2.f;
constexpr int kChorusMaxDelaySamples = 4096;
constexpr float kChorusBaseDelayMs = 14.f;
constexpr float kChorusDepthMs = 4.2f;
constexpr float kChorusRateHz = 0.42f;
constexpr float kChorusMix = 0.35f;
constexpr float kChorusCrossMix = 0.25f;
constexpr float kVintageHissLevel = 0.00115f;
constexpr float kVintageClockLevel = 0.0007f;
constexpr float kVintageClockFreq = 9000.f;
constexpr float kVintageDriftRange = 0.0045f; // +/- octaves (~5.5 cents)
constexpr float kVintageDriftHoldMin = 0.18f;
constexpr float kVintageDriftHoldMax = 0.45f;
constexpr float kVintageIdleHissLevel = 0.00055f;
constexpr int kReleaseTableSize = 64;
constexpr int kVintageNoiseBufferSize = 8192;

// The knobs and the menu, in the module's own units (its params' values, its menu's numbers). Built once a sample
// and shared by every voice (the house's Controls).
struct Knobs {
    float coarse = 0.f;       // COARSE, octaves (-2..2)
    float detuneCents = 0.f;  // DETUNE (0..20): line B's
    int lineBRatio = 1;       // 0..4: 1:2, 1:1, 3:2, 2:1, 3:1
    int hardSync = 0;         // 0 off, 1 A resets B, 2 B resets A
    float torsion = 0.f;      // TORSION (0..1)
    float symmetry = 0.5f;    // SYMMETRY (0..1)
    int warpA = 0, warpB = 0; // CZWarpShape
    float stageTime = 0.f;    // STAGE TIME SCALE (-1..1: 4^v)
    float stageLevel[kNumStages] = {1.f, 1.f, 0.5f, 0.5f, 0.f, 0.f};
    float stageRate[kNumStages] = {0.f, 0.f, 0.f, 0.f, 0.f, 0.f}; // -1..1: 8^v
    float feedback = 0.f;     // FEEDBACK (0..1)
    float sub = 0.f;          // SUB (0..2)
    int interaction = kIndependent;
    bool chorus = false;
    // The menu.
    int sustainStage = 6, endStage = 6; // 1..6
    bool loop = false;
    int relationship = kParallel;
    bool keyTrack = false, velocity = false, phaseReset = false;
    int oversample = 4;                 // 1, 2, 4
    int feedbackSource = kFeedbackClassic;
    bool vintage = true;
};

struct VoiceIn {
    float voct = 0.f;      // the V/OCT jack: octaves from C4
    float gateVolts = 0.f; // the GATE jack (high from 1 V; its tenth is the velocity the menu's VELOCITY reads)
    bool retrig = false;   // the STAGE TRIG jack's rising edge with GATE patched: the contour starts again
};

class Module {
public:
    Module() {
        powTableBuild();
        for (int ch = 0; ch < kVoices; ++ch) resetVoiceState(ch), chorus[ch].clearAll();
        // The hiss: Rack fills it from its own dice; here from a fixed seed (the same hiss every time).
        std::uint32_t s = 0x7051u;
        for (int i = 0; i < kVintageNoiseBufferSize; ++i) vintageNoiseBuffer[i] = uniform(s) * 2.f - 1.f;
        for (int i = 0; i < kNumStages; ++i) cachedStageRateParam[i] = NAN, cachedStageRateMul[i] = 1.f;
    }

    // The module's onSampleRateChange (and its first process()). Not on the audio thread, so the chorus's delay lines
    // are emptied at once (the module asks its audio thread to, a little a sample).
    void prepare(float sampleRate) {
        updateCachedCoefficients(1.f / (sampleRate > 0.f ? sampleRate : 48000.f));
        resetDecimators();
        for (ChorusVoiceState& c : chorus) c.scheduleReset(), c.clearAll();
        chorusClearVoice = 0;
    }
    float sampleTime() const { return sampleTime_; }

    // A channel back to the module's fresh state (the module's resetVoiceState: a voice the channel count dropped).
    // `clearChorus`: its chorus's delay lines emptied too, a little a sample as the module does (dry until then). The
    // instrument leaves them when a slot it let go after its tail is used again (they hold only that silence).
    void resetVoiceState(int ch, bool clearChorus = true) {
        Voice& v = voiceOf(ch);
        v.phase = PhaseState();
        v.feedbackSignal = v.feedbackSlew = v.torsionSlew = 0.f;
        v.stagePos = 0.f;
        v.stageActive = false;
        v.stageEnvelope = 0.f;
        v.gateHeld = false;
        v.vintageDrift = v.vintageDriftTarget = v.vintageDriftTimer = 0.f;
        v.velocityHold = 1.f;
        v.clickSuppressor = 1.f;
        v.subDuckEnv = 0.f;
        v.dcL.reset(), v.dcR.reset(), v.feedbackDc.reset();
        v.downs.reset();
        if (clearChorus) chorus[ch].scheduleReset();
    }
    // Where a fresh channel starts (the port's: Rack's free-running phases and dice, from a seed). As a module channel
    // that has gone silent: its silent path leaves the click suppressor at 0, so a note on it fades in over about
    // 1.4 ms (a channel never yet played, the module's own fresh state, starts there too).
    void seedVoice(int ch, std::uint32_t seed, bool phasesFromSeed) {
        Voice& v = voiceOf(ch);
        v.clickSuppressor = 0.f;
        v.rng = seed ? seed : 0x9e3779b9u;
        if (phasesFromSeed) {
            v.phase.a = uniform(v.rng);
            v.phase.b = uniform(v.rng);
            v.phase.sub = uniform(v.rng);
        }
    }
    // The module's idle test: nothing left to hear (the voice then runs its silent path).
    bool silent(int ch) const { return voices[ch].stageEnvelope <= 1e-6f && voices[ch].clickSuppressor <= 1e-6f; }
    float envelope(int ch) const { return voices[ch].stageEnvelope; }
    float stagePosition(int ch) const { return voices[ch].stagePos; }
    // Whether the chorus may still be ringing on this channel (its delay holds what came before).
    int chorusTailSamples() const { return cachedChorusBaseSamples + cachedChorusDepthSamples + 4; }
    // Now and then: the half-bands rung down to the smallest numbers let go to zero.
    void settle(int ch) {
        voiceOf(ch).downs.settle();
    }
    void resetNoise() { vintageNoiseIndex = 0, vintageClockPhase = 0.f; }

    // ---- once a sample, before the voices ----
    void beginSample(const Knobs& k) {
        applyPendingEngineSettings(k);
        serviceChorusClearWork();
        const bool chorusEnabled = k.chorus;
        if (chorusEnabled) chorusClearedWhenOff = false;
        // Per-stage multipliers change only while their controls move.
        for (int i = 0; i < kNumStages; ++i) {
            const float value = k.stageRate[i];
            if (value != cachedStageRateParam[i]) {
                cachedStageRateParam[i] = value;
                cachedStageRateMul[i] = std::exp2(3.f * value);
            }
        }
        if (k.stageTime != cachedStageTimeParam) {
            cachedStageTimeParam = k.stageTime;
            cachedStageBaseRate = kStageRateBase * std::exp2(clamp(k.stageTime, -1.5f, 1.5f) * kStageTimeOctaves);
        }
        clockSignal = 0.f;
        if (k.vintage) {
            vintageClockPhase += sampleTime_ * kVintageClockFreq;
            if (vintageClockPhase >= 1.f) vintageClockPhase -= std::floor(vintageClockPhase);
            clockSignal = fastSin2Pi(vintageClockPhase) * kVintageClockLevel;
        }
        const float chorusTarget = chorusEnabled ? 1.f : 0.f;
        chorusRamp += (chorusTarget - chorusRamp) * (1.f - cachedChorusRampCoeff);
        if (chorusRamp < 1e-4f) {
            chorusRamp = 0.f;
            if (!chorusEnabled && !chorusClearedWhenOff) {
                scheduleChorusReset();
                chorusClearedWhenOff = true;
            }
        } else if (chorusRamp > 0.9999f) {
            chorusRamp = 1.f;
        }
    }

    // ---- one channel's sample (the module's loop body, GATE patched) ----
    Stereo voiceSample(int ch, const VoiceIn& in, const Knobs& k) {
        Voice& v = voices[ch];
        const float detuneOct = k.detuneCents / 1200.f;
        const int lineBRatio = clamp(k.lineBRatio, 0, 4);
        const int hardSyncMode = clamp(k.hardSync, 0, 2);
        static const float lineBRatioOctaves[5] = {-1.f, 0.f, 0.5849625007f, 1.f, 1.5849625007f};
        const float lineBRatioOct = lineBRatioOctaves[lineBRatio];
        const CZWarpShape warpShapeA = (CZWarpShape)clamp(k.warpA, 0, (int)CZWarpShape::Count - 1);
        const CZWarpShape warpShapeB = (CZWarpShape)clamp(k.warpB, 0, (int)CZWarpShape::Count - 1);
        const WarpVoiceCompensation warpCompA = warpVoiceCompensation(warpShapeA);
        const WarpVoiceCompensation warpCompB = warpVoiceCompensation(warpShapeB);
        const int sustainStageLocal = clamp(k.sustainStage, 1, kNumStages);
        const int endStageLocal = clamp(k.endStage, 1, kNumStages);
        const DcwRelationship relationship = (DcwRelationship)clamp(k.relationship, 0, kRelationships - 1);
        const float endPos = (float)(endStageLocal - 1);
        const float sustainPos = std::fmin((float)(sustainStageLocal - 1), endPos);
        const InteractionMode activeInteraction = (InteractionMode)clamp(k.interaction, 0, kInteractions - 1);
        const int activeOversample = appliedOversampleFactor;
        const float subSampleTime = sampleTime_ / (float)activeOversample;
        const float subFeedbackDcCoeff = cachedSubFeedbackDcCoeff[activeOversample];
        const float subFeedbackSlewCoeff = cachedSubFeedbackSlewCoeff[activeOversample];
        const float subDuckAttackCoeff = cachedSubDuckAttackCoeff[activeOversample];
        const float subDuckReleaseCoeff = cachedSubDuckReleaseCoeff[activeOversample];

        float rate = cachedStageBaseRate;

        // GATE (always patched here); a retrigger is STAGE TRIG's edge while the gate is high.
        const float gateVolt = in.gateVolts;
        bool gateHigh = gateVolt >= 1.f;
        const bool gateRetrig = in.retrig && gateHigh;

        float drift = 0.f;
        if (k.vintage) {
            float timer = v.vintageDriftTimer - sampleTime_;
            if (timer <= 0.f) {
                v.vintageDriftTarget = (uniform(v.rng) * 2.f - 1.f) * kVintageDriftRange;
                float hold = uniform(v.rng);
                hold = lerp(kVintageDriftHoldMin, kVintageDriftHoldMax, hold);
                timer = hold;
            }
            v.vintageDriftTimer = timer;
            v.vintageDrift = approach(v.vintageDrift, v.vintageDriftTarget, cachedVintageDriftCoeff);
            drift = v.vintageDrift;
        }

        float pitch = k.coarse;
        pitch += drift;
        pitch += in.voct;

        if (k.keyTrack) {
            const float follow = clamp(pitch, -3.f, 4.f);
            const float envelopeFollow = clamp(1.f + follow * 0.085f, 0.78f, 1.38f);
            rate *= envelopeFollow;
        }

        const float freqA = kC4Hz * exp2Octaves(clamp(pitch, -8.f, 8.f));
        const float freqB = kC4Hz * exp2Octaves(clamp(pitch + lineBRatioOct + detuneOct, -8.f, 8.f));

        const bool retriggered = (gateHigh && !v.gateHeld) || gateRetrig;
        if (k.phaseReset && retriggered) v.phase = PhaseState();

        PhaseState phase = v.phase;
        const SyncMode syncMode = (SyncMode)hardSyncMode;
        float stagePos = v.stagePos;

        auto advanceStage = [&](float pos) {
            const int idx = clamp((int)pos, 0, kNumStages - 1);
            return pos + rate * cachedStageRateMul[idx] * sampleTime_;
        };

        {
            gateHigh = gateVolt >= 1.f;
            const bool prevGate = v.gateHeld;
            if (gateHigh) {
                if (!prevGate || gateRetrig) {
                    stagePos = 0.f;
                    v.velocityHold = clamp(gateVolt / 10.f, 0.f, 1.f);
                }
                stagePos = advanceStage(stagePos);
                if (k.loop && sustainPos > 0.f) {
                    if (stagePos >= sustainPos) stagePos -= sustainPos; // loop the attack span while held
                } else if (stagePos >= sustainPos) {
                    stagePos = sustainPos; // hold at the sustain stage's level
                }
                v.stageActive = true;
            } else {
                const bool tailAlive = releaseHasWork(v.stageActive, v.stageEnvelope);
                if (prevGate) {
                    v.clickSuppressor = 1.f;
                    if (stagePos < sustainPos) stagePos = sustainPos; // key-off jumps to the release portion
                }
                if (tailAlive && stagePos < endPos) {
                    stagePos = std::fmin(advanceStage(stagePos), endPos);
                } else if (!tailAlive) {
                    stagePos = endPos;
                }
                v.stageActive = tailAlive;
            }
            v.gateHeld = gateHigh;
        }

        // The exponential fade-to-zero only takes over once the release walk has arrived at the end stage.
        const bool releasing = !gateHigh && stagePos >= endPos - 1e-4f;
        if (!std::isfinite(stagePos)) stagePos = 0.f;
        else stagePos = clamp(stagePos, 0.f, (float)kNumStages);
        v.stagePos = stagePos;

        float torsionA = k.torsion;
        if (k.keyTrack) {
            const float offset = clamp(pitch, -3.f, 3.f);
            float keyFactor = 1.f + offset * 0.18f;
            keyFactor = clamp(keyFactor, 0.25f, 1.75f);
            torsionA *= keyFactor;
        }
        if (k.velocity) {
            const float velocityFactor = lerp(0.35f, 1.f, v.velocityHold);
            torsionA *= velocityFactor;
        }
        float torsionTarget = clamp(torsionA, 0.f, 1.f);
        torsionTarget = softWarpAmount(torsionTarget);
        const float torsionSmoothed = v.torsionSlew + (torsionTarget - v.torsionSlew) * (1.f - cachedTorsionSlewCoeff);
        v.torsionSlew = torsionSmoothed;
        torsionA = torsionSmoothed;

        const float symmetry = clamp(k.symmetry, 0.f, 1.f);

        float targetStageValue = 0.f;
        if (!releasing) { // (the module's `stageActive || !trigConnected`: the trigger jack is never patched here)
            const float shownPos = std::fmin(stagePos, endPos);
            const int stageIndex = clamp((int)shownPos, 0, kNumStages - 1);
            const int nextStage = clamp(stageIndex + 1, 0, kNumStages - 1);
            float stagePhase = shownPos - stageIndex;
            stagePhase = stagePhase * stagePhase * (3.f - 2.f * stagePhase);
            targetStageValue = crossfade(k.stageLevel[stageIndex], k.stageLevel[nextStage], stagePhase);
        }

        float env = v.stageEnvelope;
        if (releasing) {
            const float releaseRate = clamp(22.f + rate * 2.8f, 22.f, 80.f);
            const float tableIndex = (releaseRate - 22.f) * (kReleaseTableSize - 1) / 58.f;
            int idx = (int)tableIndex;
            idx = clamp(idx, 0, kReleaseTableSize - 2);
            const float frac = tableIndex - (float)idx;
            const float releaseCoeff = crossfade(releaseCoeffTable[idx], releaseCoeffTable[idx + 1], frac);
            env *= releaseCoeff;
        } else {
            const float stageCoeff = (targetStageValue >= env) ? cachedSlewCoeff : cachedStageFallCoeff;
            env = env + (targetStageValue - env) * (1.f - stageCoeff);
        }
        v.stageEnvelope = env;
        if (releasing && env <= 1e-4f) v.stageActive = false;

        // Click suppression: fade out dying release tails, never mute a voice that is being driven.
        const float clickSuppressionThreshold = 0.05f;
        const bool voiceDriving = gateHigh;
        if (voiceDriving || env >= clickSuppressionThreshold) {
            const float rise = 1.f - cachedSuppressorRise;
            v.clickSuppressor += (1.f - v.clickSuppressor) * rise;
        } else {
            v.clickSuppressor *= cachedSuppressorDecay;
        }

        Downs& down = v.downs;
        if (env <= 1e-6f && v.clickSuppressor <= 1e-6f) {
            // Silent: the phases and the feedback's conditioning run on (the module's sleep path).
            v.feedbackSignal = 0.f;
            float bufL[4] = {}, bufR[4] = {};
            for (int os = 0; os < activeOversample; ++os) {
                advancePhases(phase, freqA, freqB, subSampleTime, syncMode);
                const float conditionedFeedback = v.feedbackDc.process(0.f, subFeedbackDcCoeff);
                v.feedbackSlew = approach(v.feedbackSlew, conditionedFeedback, subFeedbackSlewCoeff);
                v.subDuckEnv *= subDuckReleaseCoeff;
            }
            (void)down.process(bufL, bufR, activeOversample);
            v.phase = phase;
            float idleSignal = 0.f;
            if (k.vintage) {
                const int noisePosition = (vintageNoiseIndex + ch * 977) & (kVintageNoiseBufferSize - 1);
                idleSignal = vintageNoiseBuffer[noisePosition] * kVintageIdleHissLevel + clockSignal;
                vintageNoiseIndex = (vintageNoiseIndex + 1) & (kVintageNoiseBufferSize - 1);
            }
            const float dryLeft = v.dcL.process(idleSignal, cachedDcBlockCoeff);
            const float dryRight = v.dcR.process(idleSignal, cachedDcBlockCoeff);
            const Stereo stereo = processChorus(ch, dryLeft, dryRight);
            v.stageEnvelope = 0.f;
            v.clickSuppressor = 0.f;
            return Stereo{softLimit(stereo.left * kOutputScale, 10.f), softLimit(stereo.right * kOutputScale, 10.f)};
        }

        const float envelopeAmount = clamp(env, 0.f, 1.f);
        float dcwTargetA = envelopeAmount * torsionA;
        float dcwTargetB = dcwTargetA;
        switch (relationship) {
        case kOpposed: dcwTargetB = (1.f - envelopeAmount) * torsionA; break;
        case kAEnvelopeBFixed: dcwTargetB = torsionA; break;
        case kAFixedBEnvelope: dcwTargetA = torsionA; break;
        case kParallel:
        default: break;
        }
        dcwTargetA = clamp(dcwTargetA, 0.f, 1.f);
        dcwTargetB = clamp(dcwTargetB, 0.f, 1.f);
        const float dcwActivity = std::fmax(dcwTargetA, dcwTargetB);
        const float sqrtDcwActivity = std::sqrt(dcwActivity);
        const float feedbackAmount = clamp(k.feedback, 0.f, 1.f);
        const float harmonicRestraint = clamp(rescale(std::fmax(freqA, freqB), 1800.f, 9000.f, 1.f, 0.55f), 0.55f, 1.f);
        float bodyAmount = clamp(rescale(freqA, 65.f, 520.f, 0.11f, 0.f), 0.f, 0.11f);
        bodyAmount *= clamp(0.35f + dcwActivity * 0.65f, 0.f, 1.f);

        const bool baseNeededA = (dcwTargetA < 0.999f) || (bodyAmount > 1e-4f) || (warpCompA.bodyBlend > 1e-5f);
        const bool baseNeededB = (dcwTargetB < 0.999f) || (bodyAmount > 1e-4f) || (warpCompB.bodyBlend > 1e-5f) ||
                                 (activeInteraction == kDcwFollow);
        const float compAmountA = std::sqrt(dcwTargetA);
        const float fixedCompAmountB = std::sqrt(dcwTargetB);
        const float gainA = crossfade(1.f, warpCompA.gain, compAmountA);
        const float bodyA = warpCompA.bodyBlend * compAmountA;
        const float spread = clamp(std::fabs(k.detuneCents) / 20.f, 0.f, 1.f) * 0.08f;
        const float feedbackTorsionScale = crossfade(0.55f, 1.f, sqrtDcwActivity);

        // Pure sine carrier read through the warped phase: all timbre comes from the phase distortion.
        auto buildWarpedVoice = [](float warpedPhase, float amount) -> float {
            const float s = accurateSin2Pi(warpedPhase);
            const float loudness = 1.f + amount * 1.2f;
            return clamp(s * loudness, -3.f, 3.f);
        };

        float bufL[4], bufR[4];
        for (int os = 0; os < activeOversample; ++os) {
            advancePhases(phase, freqA, freqB, subSampleTime, syncMode);
            const float dcwA = dcwTargetA;
            float dcwB = dcwTargetB;
            if (activeInteraction == kDcwFollow) {
                const float influence = std::fabs(accurateSin2Pi(phase.a));
                dcwB = clamp(dcwTargetB * influence, 0.f, 1.f);
            }
            // Conditioned feedback into the phase at the oversampled rate.
            const float conditionedFeedback = v.feedbackDc.process(v.feedbackSignal, subFeedbackDcCoeff);
            v.feedbackSlew = approach(v.feedbackSlew, conditionedFeedback, subFeedbackSlewCoeff);
            const float feedbackMod = v.feedbackSlew * feedbackAmount * feedbackTorsionScale * 0.28f;
            float phaseAFinal = wrap01(phase.a + feedbackMod);
            float phaseBFinal = phase.b;

            if (activeInteraction == kCrossPhaseMod) {
                float crossDepth = 0.018f + 0.095f * sqrtDcwActivity;
                crossDepth *= crossfade(1.f, 0.72f, 1.f - harmonicRestraint);
                const float symmetrySkew = symmetryOffset(symmetry) * 0.16f;
                const float modFromB = accurateSin2Pi(phase.b + symmetrySkew);
                const float modFromA = accurateSin2Pi(phaseAFinal - symmetrySkew);
                phaseAFinal += modFromB * crossDepth;
                phaseBFinal += modFromA * crossDepth * 0.55f;
                phaseAFinal = wrap01(phaseAFinal);
                phaseBFinal = wrap01(phaseBFinal);
            }

            const float biasA = shapeBias(symmetry, dcwA);
            const float biasB = shapeBias(symmetry, dcwB);
            const float warpedA = applyCZWarp(phaseAFinal, dcwA, biasA, warpShapeA);
            const float warpedB = applyCZWarp(phaseBFinal, dcwB, biasB, warpShapeB);
            float shapedA = buildWarpedVoice(warpedA, dcwA);
            float shapedB = buildWarpedVoice(warpedB, dcwB);
            if (warpShapeA == CZWarpShape::Resonant) shapedA += czResonantPartial(phaseAFinal, dcwA, harmonicRestraint);
            if (warpShapeB == CZWarpShape::Resonant) shapedB += czResonantPartial(phaseBFinal, dcwB, harmonicRestraint);

            float cleanFeedbackTap = 0.5f * (shapedA + shapedB);
            float baseA = 0.f, baseB = 0.f;
            if (baseNeededA) {
                baseA = buildWarpedVoice(phaseAFinal, 0.f);
                shapedA = crossfade(baseA, shapedA, dcwA);
            }
            if (baseNeededB) {
                baseB = buildWarpedVoice(phaseBFinal, 0.f);
                shapedB = crossfade(baseB, shapedB, dcwB);
            }
            const float compAmountB = activeInteraction == kDcwFollow ? std::sqrt(dcwB) : fixedCompAmountB;
            const float gainB = crossfade(1.f, warpCompB.gain, compAmountB);
            const float bodyB = warpCompB.bodyBlend * compAmountB;
            if (baseNeededA && bodyA > 1e-5f) shapedA = crossfade(shapedA, baseA, bodyA);
            if (baseNeededB && bodyB > 1e-5f) shapedB = crossfade(shapedB, baseB, bodyB);
            shapedA *= gainA;
            shapedB *= gainB;

            float interactionGain = 1.f;
            float interactionSpread = 1.f;
            if (activeInteraction == kDcwFollow) {
                shapedB = crossfade(shapedB, baseB, 0.18f);
                interactionGain = 1.08f;
            } else if (activeInteraction == kCrossPhaseMod) {
                interactionGain = 1.04f;
                interactionSpread = 1.1f;
            } else if (activeInteraction == kRingMod) {
                const float ring = shapedA * shapedB;
                const float metallic = fastTanh(ring * (1.25f + dcwActivity * 0.6f));
                shapedB = crossfade(ring * 0.68f, metallic, 0.42f);
                shapedA *= 0.62f;
                interactionGain = 1.28f;
                interactionSpread = 1.18f;
            }

            float subSignal = accurateSin2Pi(phase.sub) * k.sub;
            const float primaryActivity = 0.5f * (std::fabs(shapedA) + std::fabs(shapedB));
            const float duckCoeff = (primaryActivity > v.subDuckEnv) ? subDuckAttackCoeff : subDuckReleaseCoeff;
            v.subDuckEnv += (primaryActivity - v.subDuckEnv) * (1.f - duckCoeff);
            const float subTrim = 1.f / (1.f + v.subDuckEnv * 0.9f);
            subSignal *= subTrim;

            float centerSignal = env * interactionGain * kVoiceSumGain * (shapedA + shapedB) + subSignal * env;
            const float differenceSignal = env * interactionGain * interactionSpread * 0.5f * (shapedA - shapedB);
            if (bodyAmount > 1e-4f && baseNeededA && baseNeededB) centerSignal += env * bodyAmount * 0.5f * (baseA + baseB);

            Stereo drive = makeStereoDrive(centerSignal, differenceSignal, spread, v.clickSuppressor);
            if (!std::isfinite(drive.left) || !std::isfinite(drive.right)) drive = Stereo();
            // Driven saturation, not a transparent limiter: much of the bite comes from here.
            const float leftOut = fastTanh(drive.left * kOutputDrive) * kOutputTrim;
            const float rightOut = fastTanh(drive.right * kOutputDrive) * kOutputTrim;
            v.feedbackSignal = appliedFeedbackSourceMode == kFeedbackClean ? cleanFeedbackTap : 0.5f * (leftOut + rightOut);
            bufL[os] = leftOut;
            bufR[os] = rightOut;
        }
        v.phase = phase;

        const Stereo decimated = down.process(bufL, bufR, activeOversample);
        float leftOut = decimated.left, rightOut = decimated.right;

        if (k.vintage) {
            const float hiss = vintageNoiseBuffer[vintageNoiseIndex] * kVintageHissLevel;
            vintageNoiseIndex = (vintageNoiseIndex + 1) & (kVintageNoiseBufferSize - 1);
            const float idleHiss = vintageNoiseBuffer[(vintageNoiseIndex + ch * 977) & (kVintageNoiseBufferSize - 1)] * kVintageIdleHissLevel;
            const float vintageSignal = hiss + idleHiss + clockSignal;
            leftOut += vintageSignal;
            rightOut += vintageSignal;
        }
        if (!std::isfinite(leftOut) || !std::isfinite(rightOut)) leftOut = rightOut = 0.f;

        // DC blocking filter: 20 Hz.
        const float dryLeft = v.dcL.process(leftOut, cachedDcBlockCoeff);
        const float dryRight = v.dcR.process(rightOut, cachedDcBlockCoeff);
        const Stereo stereo = processChorus(ch, dryLeft, dryRight);
        return Stereo{softLimit(stereo.left * kOutputScale, 10.f), softLimit(stereo.right * kOutputScale, 10.f)};
    }

private:
    static inline std::uint32_t xorshift32(std::uint32_t& s) {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }
    static inline float uniform(std::uint32_t& s) { return static_cast<float>(xorshift32(s) >> 8) * (1.f / 16777216.f); }

    // The module's two decimators a side (Rack's Decimator<2> and <4>, here the house's half-bands and ModuleTop).
    struct Downs {
        Downsampler<1> d2L, d2R;
        Downsampler<2> d4L, d4R;
        void reset() { d2L.reset(), d2R.reset(), d4L.reset(), d4R.reset(); }
        void settle() { d2L.settle(), d2R.settle(), d4L.settle(), d4R.settle(); }
        Stereo process(float* l, float* r, int oversample) {
            if (oversample == 2) return Stereo{d2L.process(l), d2R.process(r)};
            if (oversample == 4) return Stereo{d4L.process(l), d4R.process(r)};
            return Stereo{l[0], r[0]};
        }
    };
    struct Voice {
        PhaseState phase;
        float feedbackSignal = 0.f, feedbackSlew = 0.f, torsionSlew = 0.f, subDuckEnv = 0.f;
        float stagePos = 0.f;
        bool stageActive = false;
        float stageEnvelope = 0.f;
        bool gateHeld = false;
        float vintageDrift = 0.f, vintageDriftTarget = 0.f, vintageDriftTimer = 0.f;
        float velocityHold = 1.f;
        float clickSuppressor = 1.f;
        DcBlocker dcL, dcR, feedbackDc;
        Downs downs; // the module's decimators[ch] and rightDecimators[ch]
        std::uint32_t rng = 0x9e3779b9u; // the vintage drift's dice (Rack's: rack::random)
    };
    Voice& voiceOf(int ch) { return voices[ch]; }

    struct ChorusDelayLine {
        float buffer[kChorusMaxDelaySamples] = {};
        int writePos = 0;
        int clearCursor = -1;
        float processHermite(float input, float fracDelay) {
            fracDelay = clamp(fracDelay, 1.f, (float)(kChorusMaxDelaySamples - 3));
            const int d0 = (int)fracDelay;
            const float frac = fracDelay - (float)d0;
            buffer[writePos] = input;
            const int rpNewer = (writePos - d0 + 1 + kChorusMaxDelaySamples) % kChorusMaxDelaySamples;
            const int rpBase = (writePos - d0 + kChorusMaxDelaySamples) % kChorusMaxDelaySamples;
            const int rpOlder = (writePos - d0 - 1 + kChorusMaxDelaySamples) % kChorusMaxDelaySamples;
            const int rpOldest = (writePos - d0 - 2 + kChorusMaxDelaySamples) % kChorusMaxDelaySamples;
            const float y0 = buffer[rpNewer];
            const float y1 = buffer[rpBase];
            const float y2 = buffer[rpOlder];
            const float y3 = buffer[rpOldest];
            const float c0 = y1;
            const float c1 = 0.5f * (y2 - y0);
            const float c2 = y0 - 2.5f * y1 + 2.f * y2 - 0.5f * y3;
            const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
            writePos = (writePos + 1) % kChorusMaxDelaySamples;
            return ((c3 * frac + c2) * frac + c1) * frac + c0;
        }
        void scheduleClear() {
            clearCursor = 0;
            writePos = 0;
        }
        int clearSome(int budget) {
            if (clearCursor < 0 || budget <= 0) return 0;
            const int end = clearCursor + budget < kChorusMaxDelaySamples ? clearCursor + budget : kChorusMaxDelaySamples;
            for (int i = clearCursor; i < end; ++i) buffer[i] = 0.f;
            const int cleared = end - clearCursor;
            clearCursor = end >= kChorusMaxDelaySamples ? -1 : end;
            return cleared;
        }
        bool ready() const { return clearCursor < 0; }
    };
    struct ChorusVoiceState {
        ChorusDelayLine delayL, delayR;
        float phase = 0.f;
        void scheduleReset() {
            delayL.scheduleClear();
            delayR.scheduleClear();
            phase = 0.f;
        }
        void clearAll() {
            while (clearSome(kChorusMaxDelaySamples) > 0) {
            }
        }
        int clearSome(int budget) {
            int cleared = delayL.clearSome(budget);
            cleared += delayR.clearSome(budget - cleared);
            return cleared;
        }
        bool ready() const { return delayL.ready() && delayR.ready(); }
    };

    void scheduleChorusReset() {
        for (ChorusVoiceState& c : chorus) c.scheduleReset();
        chorusClearVoice = 0;
    }
    void serviceChorusClearWork(int budget = 128) {
        int visited = 0;
        while (budget > 0 && visited < kVoices) {
            ChorusVoiceState& c = chorus[chorusClearVoice];
            const int cleared = c.clearSome(budget);
            budget -= cleared;
            if (c.ready() || cleared == 0) {
                chorusClearVoice = (chorusClearVoice + 1) % kVoices;
                ++visited;
            }
        }
    }
    void resetDecimators() {
        for (Voice& v : voices) v.downs.reset();
    }
    void applyPendingEngineSettings(const Knobs& k) {
        int requested = clamp(k.oversample, 1, 4);
        if (requested != 1 && requested != 2 && requested != 4) requested = 4;
        if (requested != appliedOversampleFactor) {
            appliedOversampleFactor = requested;
            resetDecimators();
        }
        const int source = clamp(k.feedbackSource, 0, kFeedbackSources - 1);
        if (source != appliedFeedbackSourceMode) {
            appliedFeedbackSourceMode = source;
            for (Voice& v : voices) v.feedbackSignal = 0.f, v.feedbackSlew = 0.f, v.feedbackDc.reset();
        }
    }
    void updateCachedCoefficients(float sampleTime) {
        if (!std::isfinite(sampleTime) || sampleTime <= 0.f) sampleTime = 1.f / 44100.f;
        sampleTime_ = sampleTime;
        cachedDcBlockCoeff = clamp(1.f - (2.f * kPi * 20.f * sampleTime), 0.f, 0.9999f);
        cachedSlewCoeff = std::exp(-sampleTime * 500.f);
        cachedStageFallCoeff = std::exp(-sampleTime * 260.f);
        cachedSuppressorDecay = std::exp(-sampleTime * 100.f);
        cachedSuppressorRise = std::exp(-sampleTime * 700.f);
        cachedTorsionSlewCoeff = std::exp(-sampleTime * 400.f);
        cachedVintageDriftCoeff = std::exp(-sampleTime * 4.f);
        const float subDuckAttack = std::exp(-sampleTime * 600.f);
        const float subDuckRelease = std::exp(-sampleTime * 80.f);
        cachedChorusRampCoeff = std::exp(-sampleTime * 50.f);
        for (int factor : {1, 2, 4}) {
            const float subSampleTime = sampleTime / (float)factor;
            cachedSubFeedbackDcCoeff[factor] = clamp(1.f - (2.f * kPi * 20.f * subSampleTime), 0.f, 0.9999f);
            cachedSubFeedbackSlewCoeff[factor] = std::exp(-subSampleTime * 1200.f);
            cachedSubDuckAttackCoeff[factor] = std::pow(subDuckAttack, 1.f / (float)factor);
            cachedSubDuckReleaseCoeff[factor] = std::pow(subDuckRelease, 1.f / (float)factor);
        }
        const float sampleRate = 1.f / sampleTime;
        cachedChorusPhaseInc = kChorusRateHz * sampleTime;
        cachedChorusBaseSamples = clamp((int)std::round(kChorusBaseDelayMs * 0.001f * sampleRate), 1, kChorusMaxDelaySamples - 3);
        const int maxChorusDepth = kChorusMaxDelaySamples - cachedChorusBaseSamples - 3 > 0 ? kChorusMaxDelaySamples - cachedChorusBaseSamples - 3 : 0;
        cachedChorusDepthSamples = clamp((int)std::round(kChorusDepthMs * 0.001f * sampleRate), 0, maxChorusDepth);
        cachedChorusDryMix = std::cos(kChorusMix * kPi * 0.5f);
        cachedChorusWetMix = std::sin(kChorusMix * kPi * 0.5f);
        cachedChorusCrossMix = kChorusCrossMix * cachedChorusWetMix;
        for (int i = 0; i < kReleaseTableSize; ++i) {
            const float rate = 22.f + (58.f / (kReleaseTableSize - 1)) * i;
            releaseCoeffTable[i] = std::exp(-sampleTime * rate);
        }
    }
    Stereo processChorus(int ch, float dryLeft, float dryRight) {
        Stereo stereo{dryLeft, dryRight};
        if (chorusRamp <= 0.f) return stereo;
        ChorusVoiceState& state = chorus[ch];
        if (!state.ready()) return stereo; // cleared incrementally: dry until both lines are ready
        state.phase = wrap01(state.phase + cachedChorusPhaseInc);
        const float voiceOffset = (float)ch * (0.73f * kInv2Pi);
        const float modA = fastSin2Pi(state.phase + voiceOffset);
        const float modB = fastSin2Pi(state.phase + voiceOffset + (1.f / 3.f));
        const float delayA = (float)cachedChorusBaseSamples + (float)cachedChorusDepthSamples * ((modA + 1.f) * 0.5f);
        const float delayB = (float)cachedChorusBaseSamples + (float)cachedChorusDepthSamples * ((modB + 1.f) * 0.5f);
        const float wetLeft = state.delayL.processHermite(dryLeft, delayA);
        const float wetRight = state.delayR.processHermite(dryRight, delayB);
        const float chorusLeft = dryLeft * cachedChorusDryMix + wetLeft * cachedChorusWetMix + wetRight * cachedChorusCrossMix;
        const float chorusRight = dryRight * cachedChorusDryMix + wetRight * cachedChorusWetMix + wetLeft * cachedChorusCrossMix;
        stereo.left = crossfade(dryLeft, chorusLeft, chorusRamp);
        stereo.right = crossfade(dryRight, chorusRight, chorusRamp);
        return stereo;
    }

    Voice voices[kVoices];
    ChorusVoiceState chorus[kVoices];
    float sampleTime_ = 1.f / 48000.f;
    int appliedOversampleFactor = 4;
    int appliedFeedbackSourceMode = kFeedbackClassic;
    float vintageClockPhase = 0.f, clockSignal = 0.f;
    float chorusRamp = 0.f;
    bool chorusClearedWhenOff = true;
    int chorusClearVoice = 0;
    float cachedDcBlockCoeff = 0.f, cachedSlewCoeff = 0.f, cachedStageFallCoeff = 0.f, cachedSuppressorDecay = 0.f,
          cachedSuppressorRise = 0.f, cachedTorsionSlewCoeff = 0.f, cachedVintageDriftCoeff = 0.f, cachedChorusRampCoeff = 0.f;
    float cachedSubFeedbackDcCoeff[5] = {}, cachedSubFeedbackSlewCoeff[5] = {}, cachedSubDuckAttackCoeff[5] = {},
          cachedSubDuckReleaseCoeff[5] = {};
    float cachedStageRateParam[kNumStages] = {}, cachedStageRateMul[kNumStages] = {};
    float cachedStageTimeParam = NAN;
    float cachedStageBaseRate = kStageRateBase;
    float cachedChorusPhaseInc = 0.f;
    int cachedChorusBaseSamples = 1, cachedChorusDepthSamples = 1;
    float cachedChorusDryMix = 1.f, cachedChorusWetMix = 0.f, cachedChorusCrossMix = 0.f;
    float releaseCoeffTable[kReleaseTableSize] = {};
    float vintageNoiseBuffer[kVintageNoiseBufferSize] = {};
    int vintageNoiseIndex = 0;
};

} // namespace torsion
} // namespace shapetaker
} // namespace apotheca
