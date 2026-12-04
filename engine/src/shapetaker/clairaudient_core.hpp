#pragma once
// CLAIRAUDIENT's oscillators: Shapetaker's ClairaudientModule::process() (src/clairaudient.cpp), with its
// sums in the same order, split in two so an instrument can run it a key at a time:
//   beginSample()            what the module does once a sample for all its channels (the knobs read every
//                            32 samples, the shared drift every 64, the menu's oversampling);
//   voiceSample(ch, ...)     one channel's sample: V and Z, two copies each (A to the left, B to the right),
//                            oversampled and brought down by the house's half-band filters (house.hpp: the
//                            module's were Rack's sinc decimators), DC-blocked, the noise floor, the
//                            voice character and the bus colour. Volts out, as the module's jacks.
// The module, for channels 0..N-1, is beginSample() then voiceSample() for each. With the module's own
// resamplers it was the module to the bit; with the house's (for the licence, 2026-12-03) it is the module
// within what tools/shapetaker_compare/ measures (the plan's "How faithful"). tests/shapetaker_test.cpp pins it.
//
// What is left out (docs/plans/shapetaker-ports-plan.md, "CLAIRAUDIENT"): the CV jacks but V/OCT (a key's
// pitch is V's V/OCT, and Z follows V, as the module does with Z's jack empty: what a CV did, a macro does
// by turning the knob); the scope, the collars and the V/Z glow (pictures). Rack seeds each channel's dice
// (rngState) and the shared drift from rack::random; here they are fixed numbers, set by seed(), so a song
// plays the same every time.
//
// The owner's own code, licensed to Apotheca (owner, 2026-12-02: "Yes I license them").

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "osc_helper.hpp"
#include "house.hpp"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#ifndef M_PI_2
#define M_PI_2 1.57079632679489661923
#endif

namespace apotheca {
namespace shapetaker {

struct ClairaudientCore {
    // The module's constants, as they are.
    static constexpr float MIDDLE_C_HZ = 261.626f;
    static constexpr float OUTPUT_GAIN = 5.f;
    static constexpr float NOISE_V_PEAK = 0.45f;
    static constexpr float UINT32_NORM = 1.f / 4294967296.f;
    static constexpr float FREQ2_ST_RANGE = 24.f;
    static constexpr float SEMITONES_PER_OCTAVE = 12.f;
    static constexpr float DETUNE_HALF = 0.5f;
    static constexpr float NOISE_SHAPE_EXP = 0.65f;
    static constexpr float PHASE_NOISE_SCALE = 0.00005f;
    static constexpr float STEREO_SWAP_WIDTH_GAIN = 0.35f;
    static constexpr float VOICE_CHARACTER_PITCH_OCT = 0.0025f;
    static constexpr float VOICE_CHARACTER_SHAPE = 0.025f;
    static constexpr float VOICE_CHARACTER_LEVEL = 0.035f;
    static constexpr float VOICE_CHARACTER_PAN = 0.025f;
    static constexpr float BUS_COLOR_DRIVE = 0.25f;
    static constexpr float BUS_COLOR_CROSSTALK = 0.025f;
    static constexpr float BASE_DRIFT_SPEED = 0.00002f;
    static constexpr float COLOR_DC_HZ = 2.f; // this port's: the DC blocker after the bus colour (fix 3)
    static constexpr float DRIFT_LIMIT = 0.001f;
    static constexpr int kParamDecimation = 32;
    static constexpr int kDriftDecimation = 64;
    static constexpr int kChannels = 16; // Rack's polyphony; an instrument uses as many as it has keys

    enum CrossfadeMode { CROSSFADE_EQUAL_POWER = 0, CROSSFADE_STEREO_SWAP = 1 };
    enum WaveformMode { WAVEFORM_SIGMOID_SAW = 0, WAVEFORM_PWM = 1 };

    static float formantRatio(int index) {
        static const float ratios[8] = {0.5f, 1.f, 1.5f, 2.f, 3.f, 4.f, 5.f, 7.f};
        return ratios[clamp(index, 0, 7)];
    }

    // The knobs and the menu, in the module's own units. Usual values: the module's.
    struct Knobs {
        float freq1 = 0.f;      // V: octaves, -2..2 (snapped to whole ones, as the module's default)
        float freq2 = 0.f;      // Z: semitones, -24..24 (snapped to whole ones)
        float fine1 = 0.f, fine2 = 0.f; // semitones, -0.2..0.2: the split between each oscillator's copies
        float shape1 = 0.5f, shape2 = 0.5f, xfade = 0.5f;
        float sync1 = 0.f;      // cross sync: 0 off, 1 on
        float sync2 = 0.f;      // reverse sync: 0 off, 1 on, 2 mutual
        float revChance = 1.f;
        float formantDepth = 0.5f, formantRatio = 3.f, formantAsym = 0.35f, formantWidth = 0.5f;
        // The menu.
        bool quantizeV = true, quantizeZ = true;
        float noise = 0.f;
        int crossfadeMode = CROSSFADE_EQUAL_POWER;
        int waveformMode = WAVEFORM_SIGMOID_SAW;
        int oversample = 4;
        float vintage = 0.5f;
    };

    struct OscCopy {
        float phase = 0.f, dir = 1.f, drift = 0.f, noise = 0.f;
    };
    struct OscPairState {
        OscCopy a, b;
        float revTravel = 1.f;
    };
    struct DCBlockerState {
        float lastIn = 0.f, lastOut = 0.f;
    };
    struct VoiceState {
        OscPairState v, z;
        DCBlockerState dcL, dcR;
        // 2X and up (cleanLoop): the oversampled sample before this one, held back a sample so an edge found
        // now can smooth both samples round it; `held` is it out of the tanh (smoothed so far), `u` what went in.
        float heldL = 0.f, heldR = 0.f, uL = 0.f, uR = 0.f;
        // After the bus colour (every setting): a DC blocker of the module's own kind, for the offset the colour
        // makes of the lopsided wave.
        DCBlockerState dcColorL, dcColorR;
    };
    // 2X and up: the bus colour at twice the rate, a half-band filter up and one down round it, each side.
    struct ColorRate {
        fx::Halfband upL, upR, downL, downR;
        void reset() {
            upL.reset(), upR.reset(), downL.reset(), downR.reset();
        }
    };
    struct DecimatorSet {
        Downsampler<1> d2;
        Downsampler<2> d4;
        Downsampler<3> d8;
        float buf[8] = {};
        void reset() {
            d2.reset();
            d4.reset();
            d8.reset();
            for (float& sample : buf) sample = 0.f;
        }
    };
    struct WidthCoeffs {
        float width = 0.5f, phase = 0.25f, scaleA = 1.14f, scaleB = 0.86f, sideGain = 1.f;
    };
    struct OscillatorPairFrame {
        float freqA = 0.f, freqB = 0.f, deltaA = 0.f, deltaB = 0.f, shape = 0.5f, blend = 0.f, rangeBase = 2.2f, season = 0.f,
              lowShape = 0.f, pwmShape = 0.5f, airGainA = 0.f, airGainB = 0.f, wrapJump = 0.f;
    };

    ClairaudientCore() {
        for (int i = 0; i < kChannels; ++i) {
            rngState[i] = 0x6d2b79f5u ^ static_cast<uint32_t>((i + 1) * 0x9e3779b9u);
            for (int j = 0; j < 6; ++j) voiceOffsets[i][j] = stableVoiceOffset(i, j + 1);
        }
    }
    // The dice: channel `ch`'s, or (ch < 0) the shared drift's. Never 0 (a xorshift's one dead state).
    void seed(int ch, uint32_t value) {
        if (value == 0u) value = 0x6d2b79f5u;
        if (ch < 0) sharedDriftRngState = value;
        else if (ch < kChannels) rngState[ch] = value;
    }

    // A channel taken up fresh (a key on a silent voice): as the module's state when it is made, but for the
    // dice, which run on.
    void resetChannel(int ch) {
        voiceState[ch] = VoiceState();
        decimatorLeft[ch].reset();
        decimatorRight[ch].reset();
        colorRate[ch].reset();
    }

    static inline WidthCoeffs makeWidthCoeffs(float widthParam) {
        WidthCoeffs w;
        w.width = clamp(widthParam, 0.f, 1.f);
        w.phase = 0.5f * w.width;
        w.scaleA = 1.f + 0.28f * w.width;
        w.scaleB = 1.f - 0.28f * w.width;
        float t = 2.f * w.width;
        w.sideGain = (t <= 1.f) ? t * t : t;
        return w;
    }
    static inline float formantDepthCurve(float depth) {
        float d = clamp(depth, 0.f, 1.f);
        return d * std::sqrt(d);
    }
    static inline float formantAsymCurve(float asym) { return 0.9f * std::sqrt(clamp(asym, 0.f, 1.f)); }

    static inline void formantMod(float rangeBase, float wob, float asymWob, float baseAsym, float depth, float stereoScale, float& range, float& center) {
        float scale = 1.f + 3.f * depth * wob;
        scale = std::max(scale, 0.12f) * stereoScale;
        range = rangeBase * scale;
        float a = clamp(baseAsym + 0.7f * depth * asymWob, -0.9f, 0.9f);
        center = 0.5f + 0.22f * a;
    }
    static inline float skewedSin2Pi(float phase, float k) {
        float p = phase - std::floor(phase);
        float w = (p < k) ? 0.5f * p / k : 0.5f + 0.5f * (p - k) / (1.f - k);
        return OscillatorHelper::fastSin2Pi(w);
    }
    static inline float phaseWrapBlep(float phase, float dt) {
        if (dt <= 0.f) return 0.f;
        if (phase < dt) return OscillatorHelper::polyBLEP(phase / dt);
        if (phase > 1.f - dt) return OscillatorHelper::polyBLEP((phase - 1.f) / dt);
        return 0.f;
    }
    static inline float processDecimator(DecimatorSet& decimator, int oversample) {
        switch (oversample) {
        case 2: return decimator.d2.process(decimator.buf);
        case 4: return decimator.d4.process(decimator.buf);
        case 8: return decimator.d8.process(decimator.buf);
        default: return decimator.buf[0];
        }
    }
    static OscillatorPairFrame makeOscillatorPair(float pitch, float fineOctaves, float driftA, float driftB, float shape, float slopeAsym, float invSampleRate, float sampleRate) {
        float halfFine = fineOctaves * DETUNE_HALF;
        OscillatorPairFrame frame;
        frame.freqA = MIDDLE_C_HZ * exp2Octaves(pitch - halfFine + driftA);
        frame.freqB = MIDDLE_C_HZ * exp2Octaves(pitch + halfFine + driftB);
        frame.deltaA = frame.freqA * invSampleRate;
        frame.deltaB = frame.freqB * invSampleRate;
        frame.shape = shape;
        float softenedShape = OscillatorHelper::softenShapeEdges(shape);
        frame.season = softenedShape;
        float bt = clamp(softenedShape * 1.8f, 0.f, 1.f);
        frame.blend = bt * bt * (3.f - 2.f * bt);
        frame.rangeBase = 2.2f + softenedShape * softenedShape * 28.f;
        float ls = clamp(softenedShape * 500.f, 0.f, 1.f);
        frame.lowShape = ls * ls * (3.f - 2.f * ls);
        frame.pwmShape = clamp(shape, 0.05f, 0.95f);
        float nyquistThreshold = sampleRate * 0.175f;
        float airFadeWidth = std::max(sampleRate * 0.02f, 1.f);
        frame.airGainA = clamp((nyquistThreshold - frame.freqA) / airFadeWidth, 0.f, 1.f);
        frame.airGainB = clamp((nyquistThreshold - frame.freqB) / airFadeWidth, 0.f, 1.f);
        float aStat = clamp(slopeAsym, -0.9f, 0.9f);
        float center0 = 0.5f + 0.22f * aStat;
        float top = OscillatorHelper::voicedSigmoidSaw(0.9999f, frame.blend, frame.rangeBase, center0, frame.lowShape, 0.f, frame.season);
        float bot = OscillatorHelper::voicedSigmoidSaw(0.0001f, frame.blend, frame.rangeBase, center0, frame.lowShape, 0.f, frame.season);
        frame.wrapJump = (top - bot) * 0.5f;
        return frame;
    }
    static inline void wrapPhaseBidirectional(float& phase) {
        if (phase >= 1.f) phase -= 1.f;
        else if (phase < 0.f) phase += 1.f;
    }
    static inline uint32_t xorshift32(uint32_t& state) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    }
    static inline float fastUniform(uint32_t& state) { return xorshift32(state) * UINT32_NORM; }
    static inline float fastUniformSigned(uint32_t& state) { return fastUniform(state) * 2.f - 1.f; }
    static void randomWalkDrift(uint32_t& rng, float amount, float sampleTime, float& d1A, float& d1B, float& d2A, float& d2B) {
        float driftSpeed = BASE_DRIFT_SPEED * amount;
        d1A += fastUniformSigned(rng) * driftSpeed * sampleTime;
        d1B += fastUniformSigned(rng) * driftSpeed * sampleTime;
        d2A += fastUniformSigned(rng) * driftSpeed * sampleTime;
        d2B += fastUniformSigned(rng) * driftSpeed * sampleTime;
        float driftLimit = DRIFT_LIMIT * amount;
        d1A = clamp(d1A, -driftLimit, driftLimit);
        d1B = clamp(d1B, -driftLimit, driftLimit);
        d2A = clamp(d2A, -driftLimit, driftLimit);
        d2B = clamp(d2B, -driftLimit, driftLimit);
    }
    static float stableVoiceOffset(int voice, int salt) {
        uint32_t state = 0x9e3779b9u ^ (uint32_t)((voice + 1) * 0x85ebca6bu) ^ (uint32_t)((salt + 1) * 0xc2b2ae35u);
        if (state == 0u) state = 0x6d2b79f5u;
        return fastUniformSigned(state);
    }
    static float quantizeToOctave(float voltage) { return std::round(clamp(voltage, -2.f, 2.f)); }
    static float quantizeToSemitone(float semitones, float range) { return std::round(clamp(semitones, -range, range)); }

    // What the every-32 read takes, the same as when it last took it.
    static bool sameKnobs(const Knobs& a, const Knobs& b) {
        return a.freq1 == b.freq1 && a.freq2 == b.freq2 && a.fine1 == b.fine1 && a.fine2 == b.fine2 && a.shape1 == b.shape1 &&
               a.shape2 == b.shape2 && a.xfade == b.xfade && a.sync1 == b.sync1 && a.sync2 == b.sync2 && a.revChance == b.revChance &&
               a.formantDepth == b.formantDepth && a.formantRatio == b.formantRatio && a.formantAsym == b.formantAsym &&
               a.formantWidth == b.formantWidth && a.quantizeV == b.quantizeV && a.quantizeZ == b.quantizeZ;
    }

    // ---- once a sample ----------------------------------------------------------------------------
    void beginSample(const Knobs& k, float sampleRate) {
        sampleTime = 1.f / sampleRate;
        // Taken BEFORE this sample's knobs are read, as the module does (it reads these three at the top of
        // process(), then the knobs): they follow a turned knob one sample late, and its first sample has the
        // module's own starting values (ratio x2, asymmetry 35%, no mutual sync).
        formantRatioLocal = cachedFormantRatio;
        baseAsymLocal = cachedBaseAsym;
        mutualRevLocal = cachedMutualRev;
        oversample = std::max(1, k.oversample);
        if (oversample != lastAskedOversample) { // (the module: dataFromJson's pendingFilterReset)
            if (lastAskedOversample != 0) resetFilters();
            lastAskedOversample = oversample;
        }
        crossfadeModeLocal = k.crossfadeMode;
        waveformModeLocal = k.waveformMode;
        const float vintageLocal = k.vintage;
        const float vintageEff = (vintageLocal <= 0.5f) ? vintageLocal * 2.f : 1.f + (vintageLocal - 0.5f) * 6.f;
        driftAmountLocal = vintageEff;
        voiceCharacterLocal = vintageEff;
        outputColorLocal = vintageEff;
        oversampleRate = sampleRate * oversample;
        const float oscNoise = k.noise;
        if (oscNoise != cachedOscNoiseAmount) {
            cachedOscNoiseAmount = oscNoise;
            cachedShapedNoise = std::pow(clamp(oscNoise, 0.f, 1.f), NOISE_SHAPE_EXP);
        }
        shapedNoise = cachedShapedNoise;
        invOversampleRate = 1.f / oversampleRate;
        if (sampleRate != cachedSampleRate || oversample != cachedOversample) {
            cachedSampleRate = sampleRate;
            cachedOversample = oversample;
            resetFilters();
            cachedDCCoeff = 1.f - (2.f * float(M_PI) * 10.f / sampleRate);
            colorDCCoeff = 1.f - (2.f * float(M_PI) * COLOR_DC_HZ / sampleRate);
        }
        // FIX 4, 2X and up: the knobs read again the sample they move, not on the next of every 32 (the module's,
        // kept at 1X), so a glided knob is a line, not 32-sample steps. Unmoved, they read the same: nothing changes.
        if (paramDecimationCounter == 0 || (oversample > 1 && !sameKnobs(k, lastRead))) {
            lastRead = k;
            cachedBasePitch1 = k.freq1;
            if (k.quantizeV) cachedBasePitch1 = quantizeToOctave(cachedBasePitch1);
            cachedBaseSemitoneZ = k.freq2;
            if (k.quantizeZ) cachedBaseSemitoneZ = quantizeToSemitone(cachedBaseSemitoneZ, FREQ2_ST_RANGE);
            cachedFineTune1Oct = k.fine1 / SEMITONES_PER_OCTAVE;
            cachedFineTune2Oct = k.fine2 / SEMITONES_PER_OCTAVE;
            cachedShape1 = k.shape1;
            cachedShape2 = k.shape2;
            cachedXfade = k.xfade;
            cachedSync1 = k.sync1 > 0.5f;
            cachedSync2 = k.sync2 >= 0.5f;
            cachedMutualRev = k.sync2 >= 1.5f;
            cachedRevChance = k.revChance;
            cachedFormantDepth = k.formantDepth;
            cachedFormantRatio = formantRatio(static_cast<int>(std::lround(k.formantRatio)));
            cachedFormantAsym = k.formantAsym;
            cachedFormantWidth = k.formantWidth;
            cachedFormantDepthCurved = formantDepthCurve(cachedFormantDepth);
            cachedBaseAsym = formantAsymCurve(cachedFormantAsym);
            cachedWidthCoeffs = makeWidthCoeffs(cachedFormantWidth);
            cachedXfadeClamped = clamp(cachedXfade, 0.f, 1.f);
            float xfadeAngle = cachedXfadeClamped * (float)M_PI_2;
            cachedXfadeCos = std::cos(xfadeAngle);
            cachedXfadeSin = std::sin(xfadeAngle);
            cachedWidthBlend = std::sin(cachedXfadeClamped * (float)M_PI);
        }
        paramDecimationCounter = (paramDecimationCounter + 1) % kParamDecimation;
        updateDrift = (driftDecimationCounter == 0);
        driftSampleTime = updateDrift ? sampleTime * kDriftDecimation : sampleTime;
        driftDecimationCounter = (driftDecimationCounter + 1) % kDriftDecimation;
        updateSharedDrift(driftSampleTime, driftAmountLocal, updateDrift);
        colorDrive = 1.f;
        colorGainInvTanhDrive = 1.f;
        if (outputColorLocal > 0.f) {
            colorDrive = 1.f + BUS_COLOR_DRIVE * outputColorLocal;
            colorGainInvTanhDrive = OUTPUT_GAIN / std::tanh(colorDrive);
        }
    }

    // ---- one channel's sample, in volts -----------------------------------------------------------
    void voiceSample(int ch, float voct1, float voct2, float& outLeft, float& outRight) {
        VoiceState& vs = voiceState[ch];
        float finalLeft = 0.f, finalRight = 0.f;
        const float baseAsym = baseAsymLocal;
        const float driftCohesionLocal = 0.4f;

        float vcPitch0 = 0.f, vcPitch1 = 0.f, vcShape0 = 0.f, vcShape1 = 0.f, vcPanLeft = 0.f, vcPanRight = 0.f;
        if (voiceCharacterLocal > 0.f) {
            float pitchScale = VOICE_CHARACTER_PITCH_OCT * voiceCharacterLocal;
            float shapeScale = VOICE_CHARACTER_SHAPE * voiceCharacterLocal;
            float levelScale = VOICE_CHARACTER_LEVEL * voiceCharacterLocal;
            float panScale = VOICE_CHARACTER_PAN * voiceCharacterLocal;
            vcPitch0 = voiceOffsets[ch][0] * pitchScale;
            vcPitch1 = voiceOffsets[ch][1] * pitchScale;
            vcShape0 = voiceOffsets[ch][2] * shapeScale;
            vcShape1 = voiceOffsets[ch][3] * shapeScale;
            float level = 1.f + voiceOffsets[ch][4] * levelScale;
            float pan = voiceOffsets[ch][5] * panScale;
            vcPanLeft = level * (1.f - pan);
            vcPanRight = level * (1.f + pan);
        }

        float pitch1 = cachedBasePitch1 + voct1;
        float pitch2 = cachedBaseSemitoneZ / SEMITONES_PER_OCTAVE + voct2;
        if (voiceCharacterLocal > 0.f) {
            pitch1 += vcPitch0;
            pitch2 += vcPitch1;
        }
        const float fineTune1 = cachedFineTune1Oct;
        const float fineTune2 = cachedFineTune2Oct;
        const WidthCoeffs widthCoeffs = cachedWidthCoeffs;
        float shape1 = clamp(cachedShape1, 0.f, 1.f);
        float shape2 = clamp(cachedShape2, 0.f, 1.f);
        if (voiceCharacterLocal > 0.f) {
            shape1 = clamp(shape1 + vcShape0, 0.f, 1.f);
            shape2 = clamp(shape2 + vcShape1, 0.f, 1.f);
        }
        const float xfadeClamped = cachedXfadeClamped;
        const float revChanceLocal = clamp(cachedRevChance, 0.f, 1.f);

        updateOrganicVariation(vs, rngState[ch], driftSampleTime, driftAmountLocal, shapedNoise, updateDrift);

        float driftBlend = clamp(driftCohesionLocal, 0.f, 1.f);
        float vDriftA = vs.v.a.drift * (1.f - driftBlend) + sharedDrift1A * driftBlend;
        float vDriftB = vs.v.b.drift * (1.f - driftBlend) + sharedDrift1B * driftBlend;
        float zDriftA = vs.z.a.drift * (1.f - driftBlend) + sharedDrift2A * driftBlend;
        float zDriftB = vs.z.b.drift * (1.f - driftBlend) + sharedDrift2B * driftBlend;
        OscillatorPairFrame vOsc = makeOscillatorPair(pitch1, fineTune1, vDriftA, vDriftB, shape1, baseAsym, invOversampleRate, oversampleRate);
        OscillatorPairFrame zOsc = makeOscillatorPair(pitch2, fineTune2, zDriftA, zDriftB, shape2, baseAsym, invOversampleRate, oversampleRate);

        bool sync1 = cachedSync1;
        bool sync2 = cachedSync2;
        if (!sync1 && !sync2) {
            vs.z.a.dir = 1.f;
            vs.z.b.dir = 1.f;
            vs.v.revTravel = 1.f;
            vs.z.revTravel = 1.f;
        }
        if (!sync2 || !mutualRevLocal) {
            vs.v.a.dir = 1.f;
            vs.v.b.dir = 1.f;
        }

        float xfadeCos = cachedXfadeCos;
        float xfadeSin = cachedXfadeSin;
        bool stereoSwap = (crossfadeModeLocal == CROSSFADE_STEREO_SWAP);
        float widthBlend = cachedWidthBlend;
        float widthGain = STEREO_SWAP_WIDTH_GAIN * widthBlend;

        const float noiseScale = PHASE_NOISE_SCALE * shapedNoise;
        const float step1A = vOsc.deltaA + vs.v.a.noise * noiseScale;
        const float step1B = vOsc.deltaB + vs.v.b.noise * noiseScale;
        const float step2A_base = zOsc.deltaA + vs.z.a.noise * noiseScale;
        const float step2B_base = zOsc.deltaB + vs.z.b.noise * noiseScale;

        const float formantDepthLocal = cachedFormantDepthCurved;
        const bool formantActive = formantDepthLocal > 0.001f || baseAsym > 0.001f || widthCoeffs.width > 0.001f;
        const bool isPwm = (waveformModeLocal == WAVEFORM_PWM);

        if (oversample > 1) {
            cleanLoop(vs, ch, vOsc, zOsc, step1A, step1B, step2A_base, step2B_base, sync1, sync2, revChanceLocal, xfadeCos, xfadeSin, xfadeClamped,
                      stereoSwap, widthGain, widthCoeffs, formantDepthLocal, formantActive, isPwm, baseAsym); // (into the decimators' buffers)
        } else
        for (int os = 0; os < oversample; os++) { // 1X: the module's sums, as they are
            const float pre1A = vs.v.a.phase;
            const float pre2A = vs.z.a.phase;
            vs.v.a.phase += step1A * vs.v.a.dir;
            vs.v.b.phase += step1B * vs.v.b.dir;
            vs.z.a.phase += step2A_base * vs.z.a.dir;
            vs.z.b.phase += step2B_base * vs.z.b.dir;
            wrapPhaseBidirectional(vs.v.a.phase);
            wrapPhaseBidirectional(vs.v.b.phase);
            wrapPhaseBidirectional(vs.z.a.phase);
            wrapPhaseBidirectional(vs.z.b.phase);
            bool vCycleComplete = std::fabs(vs.v.a.phase - pre1A) > 0.5f;
            bool vHalfCross = !vCycleComplete && ((pre1A < 0.5f) != (vs.v.a.phase < 0.5f));
            vs.v.revTravel = std::min(vs.v.revTravel + step1A, 1.f);
            vs.z.revTravel = std::min(vs.z.revTravel + step2A_base, 1.f);

            if (sync1) {
                if (vCycleComplete) {
                    float phaseOffset = vs.z.b.phase - vs.z.a.phase;
                    vs.z.a.phase = vs.v.a.phase;
                    vs.z.b.phase = vs.v.a.phase + phaseOffset;
                    wrapPhaseBidirectional(vs.z.b.phase);
                    vs.z.a.dir = 1.f;
                    vs.z.b.dir = 1.f;
                }
            } else if (sync2) {
                if (vCycleComplete && vs.v.revTravel >= 0.25f && (revChanceLocal >= 1.f || fastUniform(rngState[ch]) < revChanceLocal)) {
                    vs.z.a.dir = -vs.z.a.dir;
                    vs.v.revTravel = 0.f;
                }
                if (vHalfCross && vs.v.revTravel >= 0.25f && (revChanceLocal >= 1.f || fastUniform(rngState[ch]) < revChanceLocal)) {
                    vs.z.b.dir = -vs.z.b.dir;
                    vs.v.revTravel = 0.f;
                }
                if (mutualRevLocal) {
                    bool zCycleComplete = std::fabs(vs.z.a.phase - pre2A) > 0.5f;
                    if (zCycleComplete && vs.z.revTravel >= 0.25f && (revChanceLocal >= 1.f || fastUniform(rngState[ch]) < revChanceLocal)) {
                        vs.v.a.dir = -vs.v.a.dir;
                        vs.v.b.dir = -vs.v.b.dir;
                        vs.z.revTravel = 0.f;
                    }
                }
            }

            float osc1A, osc1B, osc2A, osc2B;
            if (isPwm) {
                float pw1A = vOsc.pwmShape, pw1B = vOsc.pwmShape;
                float pw2A = zOsc.pwmShape, pw2B = zOsc.pwmShape;
                if (formantDepthLocal > 0.001f) {
                    float pwDepth = 0.45f * formantDepthLocal;
                    float pwSkewK = 0.5f + 0.44f * baseAsym;
                    pw1A = clamp(vOsc.pwmShape + pwDepth * skewedSin2Pi(vs.v.a.phase * formantRatioLocal, pwSkewK), 0.05f, 0.95f);
                    pw1B = clamp(vOsc.pwmShape + pwDepth * skewedSin2Pi(vs.v.a.phase * formantRatioLocal + widthCoeffs.phase, pwSkewK), 0.05f, 0.95f);
                    pw2A = clamp(zOsc.pwmShape + pwDepth * skewedSin2Pi(vs.z.a.phase * formantRatioLocal, pwSkewK), 0.05f, 0.95f);
                    pw2B = clamp(zOsc.pwmShape + pwDepth * skewedSin2Pi(vs.z.a.phase * formantRatioLocal + widthCoeffs.phase, pwSkewK), 0.05f, 0.95f);
                }
                osc1A = OscillatorHelper::pwmWithPolyBLEP(vs.v.a.phase, pw1A, vOsc.deltaA);
                osc1B = OscillatorHelper::pwmWithPolyBLEP(vs.v.b.phase, pw1B, vOsc.deltaB);
                osc2A = OscillatorHelper::pwmWithPolyBLEP(vs.z.a.phase, pw2A, zOsc.deltaA);
                osc2B = OscillatorHelper::pwmWithPolyBLEP(vs.z.b.phase, pw2B, zOsc.deltaB);
            } else {
                float r1A, c1A, r1B, c1B, r2A, c2A, r2B, c2B;
                if (formantActive) {
                    float base1 = vs.v.a.phase * formantRatioLocal;
                    float base2 = vs.z.a.phase * formantRatioLocal;
                    float mv = OscillatorHelper::fastSin2Pi(base1);
                    float qv = OscillatorHelper::fastSin2Pi(base1 + 0.25f);
                    float mvB = OscillatorHelper::fastSin2Pi(base1 + widthCoeffs.phase);
                    float qvB = OscillatorHelper::fastSin2Pi(base1 + 0.25f + widthCoeffs.phase);
                    float mz = OscillatorHelper::fastSin2Pi(base2);
                    float qz = OscillatorHelper::fastSin2Pi(base2 + 0.25f);
                    float mzB = OscillatorHelper::fastSin2Pi(base2 + widthCoeffs.phase);
                    float qzB = OscillatorHelper::fastSin2Pi(base2 + 0.25f + widthCoeffs.phase);
                    formantMod(vOsc.rangeBase, mv, qv, baseAsym, formantDepthLocal, widthCoeffs.scaleA, r1A, c1A);
                    formantMod(vOsc.rangeBase, mvB, qvB, baseAsym, formantDepthLocal, widthCoeffs.scaleB, r1B, c1B);
                    formantMod(zOsc.rangeBase, mz, qz, baseAsym, formantDepthLocal, widthCoeffs.scaleA, r2A, c2A);
                    formantMod(zOsc.rangeBase, mzB, qzB, baseAsym, formantDepthLocal, widthCoeffs.scaleB, r2B, c2B);
                } else {
                    r1A = r1B = vOsc.rangeBase;
                    r2A = r2B = zOsc.rangeBase;
                    c1A = c1B = c2A = c2B = 0.5f;
                }
                osc1A = OscillatorHelper::voicedSigmoidSaw(vs.v.a.phase, vOsc.blend, r1A, c1A, vOsc.lowShape, vOsc.airGainA, vOsc.season);
                osc1B = OscillatorHelper::voicedSigmoidSaw(vs.v.b.phase, vOsc.blend, r1B, c1B, vOsc.lowShape, vOsc.airGainB, vOsc.season);
                osc2A = OscillatorHelper::voicedSigmoidSaw(vs.z.a.phase, zOsc.blend, r2A, c2A, zOsc.lowShape, zOsc.airGainA, zOsc.season);
                osc2B = OscillatorHelper::voicedSigmoidSaw(vs.z.b.phase, zOsc.blend, r2B, c2B, zOsc.lowShape, zOsc.airGainB, zOsc.season);
                if (vs.v.a.dir > 0.f) osc1A -= vOsc.wrapJump * phaseWrapBlep(vs.v.a.phase, vOsc.deltaA);
                if (vs.v.b.dir > 0.f) osc1B -= vOsc.wrapJump * phaseWrapBlep(vs.v.b.phase, vOsc.deltaB);
                if (vs.z.a.dir > 0.f) osc2A -= zOsc.wrapJump * phaseWrapBlep(vs.z.a.phase, zOsc.deltaA);
                if (vs.z.b.dir > 0.f) osc2B -= zOsc.wrapJump * phaseWrapBlep(vs.z.b.phase, zOsc.deltaB);
            }

            float leftOutput, rightOutput;
            if (!stereoSwap) {
                leftOutput = osc1A * xfadeCos + osc2A * xfadeSin;
                rightOutput = osc1B * xfadeCos + osc2B * xfadeSin;
            } else {
                float baseLeft = osc1A * xfadeCos + osc2B * xfadeSin;
                float baseRight = osc1B * xfadeCos + osc2A * xfadeSin;
                float leftCross = -(osc1B * (1.f - xfadeClamped) + osc2A * xfadeClamped);
                float rightCross = -(osc1A * (1.f - xfadeClamped) + osc2B * xfadeClamped);
                leftOutput = baseLeft + widthGain * leftCross;
                rightOutput = baseRight + widthGain * rightCross;
            }
            if (widthCoeffs.sideGain != 1.f) {
                float mid = 0.5f * (leftOutput + rightOutput);
                float side = 0.5f * (leftOutput - rightOutput);
                leftOutput = mid + side * widthCoeffs.sideGain;
                rightOutput = mid - side * widthCoeffs.sideGain;
            }
            leftOutput = OscillatorHelper::fastTanh(leftOutput);
            rightOutput = OscillatorHelper::fastTanh(rightOutput);
            if (oversample > 1) {
                decimatorLeft[ch].buf[os] = leftOutput;
                decimatorRight[ch].buf[os] = rightOutput;
            } else {
                finalLeft = leftOutput;
                finalRight = rightOutput;
            }
        }
        if (oversample > 1) {
            finalLeft = processDecimator(decimatorLeft[ch], oversample);
            finalRight = processDecimator(decimatorRight[ch], oversample);
        }

        float outL = finalLeft * OUTPUT_GAIN;
        float outR = finalRight * OUTPUT_GAIN;
        outL = processDCBlock(outL, vs.dcL.lastIn, vs.dcL.lastOut, cachedDCCoeff);
        outR = processDCBlock(outR, vs.dcR.lastIn, vs.dcR.lastOut, cachedDCCoeff);
        if (shapedNoise > 0.f) {
            outL += fastUniformSigned(rngState[ch]) * NOISE_V_PEAK * shapedNoise;
            outR += fastUniformSigned(rngState[ch]) * NOISE_V_PEAK * shapedNoise;
        }
        if (voiceCharacterLocal > 0.f) {
            outL *= vcPanLeft;
            outR *= vcPanRight;
        }
        if (oversample > 1) {
            // FIX 3 (the plan, section 7): at 2X and up the bus colour's tanh runs at twice the rate, so what it
            // adds above the top is taken out before it folds back. Always through the half-bands at these
            // settings (VINTAGE 0 too), so turning VINTAGE up from 0 does not jump by their lateness.
            float crosstalk = std::min(BUS_COLOR_CROSSTALK * outputColorLocal, 0.15f);
            float colorMix = std::min(outputColorLocal, 1.f);
            float mixedLeft = outL * (1.f - crosstalk) + outR * crosstalk;
            float mixedRight = outR * (1.f - crosstalk) + outL * crosstalk;
            float twiceL[2], twiceR[2];
            ColorRate& cr = colorRate[ch];
            cr.upL.up(&mixedLeft, twiceL, 1);
            cr.upR.up(&mixedRight, twiceR, 1);
            if (outputColorLocal > 0.f) {
                for (int i = 0; i < 2; ++i) {
                    twiceL[i] = twiceL[i] * (1.f - colorMix) + colorGainInvTanhDrive * OscillatorHelper::fastTanh(twiceL[i] / OUTPUT_GAIN * colorDrive) * colorMix;
                    twiceR[i] = twiceR[i] * (1.f - colorMix) + colorGainInvTanhDrive * OscillatorHelper::fastTanh(twiceR[i] / OUTPUT_GAIN * colorDrive) * colorMix;
                }
            }
            cr.downL.down(twiceL, &outL, 1);
            cr.downR.down(twiceR, &outR, 1);
        } else if (outputColorLocal > 0.f) { // 1X: the module's
            float crosstalk = std::min(BUS_COLOR_CROSSTALK * outputColorLocal, 0.15f);
            float colorMix = std::min(outputColorLocal, 1.f);
            float mixedLeft = outL * (1.f - crosstalk) + outR * crosstalk;
            float mixedRight = outR * (1.f - crosstalk) + outL * crosstalk;
            float normL = mixedLeft / OUTPUT_GAIN;
            float normR = mixedRight / OUTPUT_GAIN;
            float coloredL = colorGainInvTanhDrive * OscillatorHelper::fastTanh(normL * colorDrive);
            float coloredR = colorGainInvTanhDrive * OscillatorHelper::fastTanh(normR * colorDrive);
            outL = mixedLeft * (1.f - colorMix) + coloredL * colorMix;
            outR = mixedRight * (1.f - colorMix) + coloredR * colorMix;
        }
        // FIX 3, at every setting (1X too): the colour runs after the module's DC blocker and bends the lopsided
        // wave into a new offset (the module's own, -45 dBFS a key at its usual). A second blocker of the module's
        // kind takes it out, at 2 Hz (COLOR_DC_HZ) where the module's is at 10, so it takes out the offset and
        // leaves the bass: under 0.03 dB from 25 Hz up.
        outL = processDCBlock(outL, vs.dcColorL.lastIn, vs.dcColorL.lastOut, colorDCCoeff);
        outR = processDCBlock(outR, vs.dcColorR.lastIn, vs.dcColorR.lastOut, colorDCCoeff);
        if (!std::isfinite(outL)) outL = 0.f;
        if (!std::isfinite(outR)) outR = 0.f;
        outLeft = outL;
        outRight = outR;
    }

    // ---- 2X and up: the edges smoothed where they come out (docs/plans/shapetaker-ports-plan.md, section 7) ----
    // The module smooths each oscillator's jump with a PolyBLEP (a small correction over the two samples round
    // a jump) and then puts V and Z, mixed, through a tanh: the tanh bends the smoothed jump into a shape the
    // correction no longer matches, and the jump is sharp again. Here the copies are mixed and put through the
    // tanh unsmoothed, and each jump is smoothed where it comes OUT of the tanh: its correction is scaled by the
    // jump the tanh makes of it, and its size is the true one (the curve as the formant has shaped it at that
    // moment, both sides of it). An edge is found on the sample after it, so the sample before is held back one
    // oversampled sample (VoiceState::held) to take its half of the correction. 1X keeps the module's sums.
    //
    // Copies: 0 V's A, 1 V's B, 2 Z's A, 3 Z's B. A copy's shape follows its pair's A copy (the formant).
    // Jumps that come at the same moment (V and Z at one pitch, a copy and its twin with no FINE between) are
    // one jump: through the tanh, two jumps taken apart do not add up to the two taken together.
    struct Edge {
        float since;  // how long ago it was, in oversampled samples (0..1)
        float jl, jr; // the jump in what goes into the left and the right tanh
    };
    static constexpr int kMostEdges = 12;
    static constexpr float kSameMoment = 1e-3f; // (of an oversampled sample)
    // The PolyBLEP's two halves for a jump of 1, `since` after it: on the sample after, and the sample before.
    static inline float blepAfter(float since) { return -0.5f * (1.f - since) * (1.f - since); }
    static inline float blepBefore(float since) { return 0.5f * since * since; }
    // A sync's turn (REVERSE, MUTUAL) is no jump but a sudden change of slope: the BLAMP, the PolyBLEP's sum over
    // time, smooths it (a change of 1 a sample, `since` after it: the sample after, and the sample before).
    // Through the tanh it is scaled by the tanh's slope there.
    static inline float blampAfter(float since) { return (1.f - since) * (1.f - since) * (1.f - since) * (1.f / 6.f); }
    static inline float blampBefore(float since) { return since * since * since * (1.f / 6.f); }

    void cleanLoop(VoiceState& vs, int ch, const OscillatorPairFrame& vOsc, const OscillatorPairFrame& zOsc, float step1A, float step1B, float step2A_base,
                   float step2B_base, bool sync1, bool sync2, float revChanceLocal, float xfadeCos, float xfadeSin, float xfadeClamped, bool stereoSwap,
                   float widthGain, const WidthCoeffs& widthCoeffs, float formantDepthLocal, bool formantActive, bool isPwm, float baseAsym) {
        const float ratio = formantRatioLocal;
        const bool pwFormant = formantDepthLocal > 0.001f;
        // Does a copy's B shape jump when its A copy wraps? Only where the formant's phase does not land where it
        // started (a ratio of 0.5 or 1.5).
        const bool bFollowsJump = ratio != std::floor(ratio) && (isPwm ? pwFormant : formantActive);
        const float pwDepth = 0.45f * formantDepthLocal;
        const float pwSkewK = 0.5f + 0.44f * baseAsym;
        const OscillatorPairFrame* pair[4] = {&vOsc, &vOsc, &zOsc, &zOsc};
        // Copy c's value with its own phase at `own` and its pair's A copy at `a`: the module's sums for one copy.
        auto valueOf = [&](int c, float own, float a) -> float {
            const OscillatorPairFrame& o = *pair[c];
            const bool isB = (c & 1) != 0;
            const float shift = isB ? widthCoeffs.phase : 0.f;
            if (isPwm) {
                float pw = o.pwmShape;
                if (pwFormant) pw = clamp(o.pwmShape + pwDepth * skewedSin2Pi(a * ratio + shift, pwSkewK), 0.05f, 0.95f);
                return own < pw ? 1.f : -1.f;
            }
            float r = o.rangeBase, c0 = 0.5f;
            if (formantActive) {
                const float base = a * ratio + shift;
                formantMod(o.rangeBase, OscillatorHelper::fastSin2Pi(base), OscillatorHelper::fastSin2Pi(base + 0.25f), baseAsym, formantDepthLocal,
                           isB ? widthCoeffs.scaleB : widthCoeffs.scaleA, r, c0);
            }
            return OscillatorHelper::voicedSigmoidSaw(own, o.blend, r, c0, o.lowShape, isB ? o.airGainB : o.airGainA, o.season);
        };
        auto pulseWidthOf = [&](int c, float a) -> float {
            const OscillatorPairFrame& o = *pair[c];
            if (!pwFormant) return o.pwmShape;
            return clamp(o.pwmShape + pwDepth * skewedSin2Pi(a * ratio + ((c & 1) ? widthCoeffs.phase : 0.f), pwSkewK), 0.05f, 0.95f);
        };
        OscCopy* copy[4] = {&vs.v.a, &vs.v.b, &vs.z.a, &vs.z.b};
        const float step[4] = {step1A, step1B, step2A_base, step2B_base};
        // Each copy's weight in what goes into the left and right tanh (the mix below is a sum of them).
        float wL[4], wR[4];
        if (!stereoSwap) {
            wL[0] = xfadeCos, wL[1] = 0.f, wL[2] = xfadeSin, wL[3] = 0.f;
            wR[0] = 0.f, wR[1] = xfadeCos, wR[2] = 0.f, wR[3] = xfadeSin;
        } else {
            wL[0] = xfadeCos, wL[1] = -widthGain * (1.f - xfadeClamped), wL[2] = -widthGain * xfadeClamped, wL[3] = xfadeSin;
            wR[0] = -widthGain * (1.f - xfadeClamped), wR[1] = xfadeCos, wR[2] = xfadeSin, wR[3] = -widthGain * xfadeClamped;
        }
        if (widthCoeffs.sideGain != 1.f) {
            const float sg = widthCoeffs.sideGain;
            for (int c = 0; c < 4; ++c) {
                const float l = wL[c], r = wR[c];
                wL[c] = 0.5f * (1.f + sg) * l + 0.5f * (1.f - sg) * r;
                wR[c] = 0.5f * (1.f + sg) * r + 0.5f * (1.f - sg) * l;
            }
        }

        for (int os = 0; os < oversample; os++) {
            float pre[4], dirWas[4];
            for (int c = 0; c < 4; ++c) pre[c] = copy[c]->phase, dirWas[c] = copy[c]->dir;
            const float pre1A = pre[0];
            vs.v.a.phase += step1A * vs.v.a.dir;
            vs.v.b.phase += step1B * vs.v.b.dir;
            vs.z.a.phase += step2A_base * vs.z.a.dir;
            vs.z.b.phase += step2B_base * vs.z.b.dir;
            wrapPhaseBidirectional(vs.v.a.phase);
            wrapPhaseBidirectional(vs.v.b.phase);
            wrapPhaseBidirectional(vs.z.a.phase);
            wrapPhaseBidirectional(vs.z.b.phase);
            // Which copies wrapped, and how long ago (in oversampled samples).
            bool wrapped[4];
            float since[4];
            for (int c = 0; c < 4; ++c) {
                wrapped[c] = std::fabs(copy[c]->phase - pre[c]) > 0.5f;
                since[c] = 0.f;
                if (wrapped[c] && step[c] > 0.f) {
                    const float s = (dirWas[c] > 0.f ? copy[c]->phase : 1.f - copy[c]->phase) / step[c];
                    since[c] = s < 0.f ? 0.f : (s > 0.999999f ? 0.999999f : s);
                }
            }
            Edge edge[kMostEdges], bend[kMostEdges]; // jumps, and changes of slope (a sample's change, in jl and jr)
            int edges = 0, bends = 0;
            auto put = [&](Edge* list, int& n, int c, float d, float size) {
                for (int e = 0; e < n; ++e)
                    if (std::fabs(list[e].since - d) < kSameMoment) {
                        list[e].jl += wL[c] * size, list[e].jr += wR[c] * size;
                        return;
                    }
                if (n < kMostEdges) list[n++] = Edge{d, wL[c] * size, wR[c] * size};
            };
            auto add = [&](int c, float d, float size) { put(edge, edges, c, d, size); };
            bool vCycleComplete = wrapped[0];
            bool vHalfCross = !vCycleComplete && ((pre1A < 0.5f) != (vs.v.a.phase < 0.5f));
            vs.v.revTravel = std::min(vs.v.revTravel + step1A, 1.f);
            vs.z.revTravel = std::min(vs.z.revTravel + step2A_base, 1.f);

            // THE SYNCS, AT THEIR MOMENT (fix 2): the module acts on the first oversampled sample after V's cycle
            // ended, so each reset or turn lands on the sample grid, wanders against it, and the pattern beats.
            // Here each is put where it was due (V's wrap, V's half, Z's wrap: a fraction of a sample back), the
            // copies moved on from there as they would have gone, and the step smoothed: CROSS's reset is a jump
            // (a PolyBLEP), a turn is a change of slope (a BLAMP). A wrap the old path made after that moment
            // never happened. The module's rolls (REV. CHANCE) are made as it makes them.
            bool reset[4] = {false, false, false, false};
            struct Turn {
                int copy;
                float since, own, change; // its phase at that moment, and how its phase's speed changed
            };
            Turn turn[4];
            int turns = 0;
            auto turnAround = [&](int c, float d) {
                const float was = copy[c]->dir, travel = was * step[c] * d; // (gone on the old path since the moment)
                float at = copy[c]->phase - travel;
                wrapPhaseBidirectional(at);
                copy[c]->phase -= 2.f * travel;
                wrapPhaseBidirectional(copy[c]->phase);
                copy[c]->dir = -was;
                if (wrapped[c] && since[c] < d) wrapped[c] = false; // (it wrapped after the moment: it did not)
                if (turns < 4) turn[turns++] = Turn{c, d, at, -2.f * was * step[c]};
            };
            if (sync1) {
                if (vCycleComplete) {
                    const float d = since[0];
                    // Z at the moment V's cycle ended, and after it: A from 0, B as far from A as it was (the module's).
                    for (int c = 2; c < 4; ++c)
                        if (wrapped[c] && since[c] < d) wrapped[c] = false;
                    float zaAt = pre[2] + dirWas[2] * step[2] * (1.f - d), zbAt = pre[3] + dirWas[3] * step[3] * (1.f - d);
                    wrapPhaseBidirectional(zaAt);
                    wrapPhaseBidirectional(zbAt);
                    float zbNew = zbAt - zaAt;
                    wrapPhaseBidirectional(zbNew);
                    add(2, d, valueOf(2, 0.f, 0.f) - valueOf(2, zaAt, zaAt));
                    add(3, d, valueOf(3, zbNew, 0.f) - valueOf(3, zbAt, zaAt));
                    vs.z.a.phase = step[2] * d;
                    vs.z.b.phase = zbNew + step[3] * d;
                    wrapPhaseBidirectional(vs.z.a.phase);
                    wrapPhaseBidirectional(vs.z.b.phase);
                    vs.z.a.dir = 1.f;
                    vs.z.b.dir = 1.f;
                    reset[2] = reset[3] = true;
                }
            } else if (sync2) {
                if (vCycleComplete && vs.v.revTravel >= 0.25f && (revChanceLocal >= 1.f || fastUniform(rngState[ch]) < revChanceLocal)) {
                    turnAround(2, since[0]);
                    vs.v.revTravel = 0.f;
                }
                if (vHalfCross && vs.v.revTravel >= 0.25f && (revChanceLocal >= 1.f || fastUniform(rngState[ch]) < revChanceLocal)) {
                    const float d = step[0] > 0.f ? std::fabs(vs.v.a.phase - 0.5f) / step[0] : 0.f;
                    turnAround(3, d > 0.999999f ? 0.999999f : d);
                    vs.v.revTravel = 0.f;
                }
                if (mutualRevLocal) {
                    const bool zCycleComplete = wrapped[2]; // (Z's A, on the path it took)
                    if (zCycleComplete && vs.z.revTravel >= 0.25f && (revChanceLocal >= 1.f || fastUniform(rngState[ch]) < revChanceLocal)) {
                        const float d = since[2];
                        turnAround(0, d);
                        turnAround(1, d);
                        vs.z.revTravel = 0.f;
                    }
                }
            }

            // The edges: each wrap (either way), with its true size; where the formant's phase jumps with an A
            // copy's wrap, its B copy's jump too; a pulse's edge where it crosses its width.
            for (int c = 0; c < 4; ++c) {
                if (!wrapped[c]) continue;
                const float d = since[c];
                const float before = dirWas[c] > 0.f ? 1.f : 0.f, after = 1.f - before;
                const int a = c & 2;
                // Where a copy and its twin wrap at one moment (no FINE between them: the usual), A's wrap is
                // taken first, so the two parts of B's jump add up to the whole of it.
                if (c == a) {
                    add(c, d, valueOf(c, after, after) - valueOf(c, before, before));
                    if (bFollowsJump) {
                        float b = pre[c + 1] + dirWas[c + 1] * step[c + 1] * (1.f - d); // B's phase at that moment
                        if (wrapped[c + 1] && since[c + 1] > d) wrapPhaseBidirectional(b); // (B wrapped before it)
                        add(c + 1, d, valueOf(c + 1, b, after) - valueOf(c + 1, b, before));
                    }
                } else {
                    float aAt = pre[a] + dirWas[a] * step[a] * (1.f - d); // A's phase at that moment
                    if (wrapped[a] && since[a] >= d) wrapPhaseBidirectional(aAt); // (A wrapped before it, or with it)
                    add(c, d, valueOf(c, after, aAt) - valueOf(c, before, aAt));
                }
            }
            if (isPwm) {
                // The width moves with the formant, often as fast as the phase: the edge is where the phase
                // less the width crosses zero, each taken in a straight line over the sample.
                for (int c = 0; c < 4; ++c) {
                    const int a = c & 2;
                    if (wrapped[c] || reset[c] || (c != a && wrapped[a] && bFollowsJump)) continue; // (those jumps are above)
                    const float was = pre[c] - pulseWidthOf(c, pre[a]), is = copy[c]->phase - pulseWidthOf(c, copy[a]->phase);
                    if ((was < 0.f) == (is < 0.f)) continue;
                    const float d = is / (is - was);
                    add(c, d < 0.f ? 0.f : (d > 0.999999f ? 0.999999f : d), is < 0.f ? 2.f : -2.f);
                }
            }

            // A turn changes its copy's slope and, for an A copy, its B copy's too (the formant follows A): how
            // much, a sample, from the curve at that moment (its slope along the change, by a small step each way).
            for (int t = 0; t < turns; ++t) {
                const Turn& x = turn[t];
                const int a = x.copy & 2, b = a + 1;
                const float k = 1e-3f / std::fabs(x.change);
                auto slopeOf = [&](int c, float own, float ownChange, float aAt, float aChange) {
                    return (valueOf(c, own + k * ownChange, aAt + k * aChange) - valueOf(c, own - k * ownChange, aAt - k * aChange)) * (0.5f / k);
                };
                if (!(x.change != 0.f)) continue;
                if (x.copy == a) {
                    float bAt = copy[b]->phase - copy[b]->dir * step[b] * x.since;
                    put(bend, bends, a, x.since, slopeOf(a, x.own, x.change, x.own, x.change));
                    if (formantActive || pwFormant) put(bend, bends, b, x.since, slopeOf(b, bAt, 0.f, x.own, x.change));
                } else {
                    float aAt = copy[a]->phase - copy[a]->dir * step[a] * x.since;
                    put(bend, bends, b, x.since, slopeOf(b, x.own, x.change, aAt, 0.f));
                }
            }

            float o[4];
            for (int c = 0; c < 4; ++c) o[c] = valueOf(c, copy[c]->phase, copy[c & 2]->phase);
            const float osc1A = o[0], osc1B = o[1], osc2A = o[2], osc2B = o[3];
            float leftOutput, rightOutput;
            if (!stereoSwap) {
                leftOutput = osc1A * xfadeCos + osc2A * xfadeSin;
                rightOutput = osc1B * xfadeCos + osc2B * xfadeSin;
            } else {
                float baseLeft = osc1A * xfadeCos + osc2B * xfadeSin;
                float baseRight = osc1B * xfadeCos + osc2A * xfadeSin;
                float leftCross = -(osc1B * (1.f - xfadeClamped) + osc2A * xfadeClamped);
                float rightCross = -(osc1A * (1.f - xfadeClamped) + osc2B * xfadeClamped);
                leftOutput = baseLeft + widthGain * leftCross;
                rightOutput = baseRight + widthGain * rightCross;
            }
            if (widthCoeffs.sideGain != 1.f) {
                float mid = 0.5f * (leftOutput + rightOutput);
                float side = 0.5f * (leftOutput - rightOutput);
                leftOutput = mid + side * widthCoeffs.sideGain;
                rightOutput = mid - side * widthCoeffs.sideGain;
            }
            const float yL = OscillatorHelper::fastTanh(leftOutput), yR = OscillatorHelper::fastTanh(rightOutput);
            float nowL = yL, nowR = yR;
            if (edges > 0 || bends > 0) {
                const float wasL = OscillatorHelper::fastTanh(vs.uL), wasR = OscillatorHelper::fastTanh(vs.uR);
                for (int e = 0; e < bends; ++e) {
                    const Edge& x = bend[e];
                    nowL += blampAfter(x.since) * x.jl * (1.f - yL * yL);
                    nowR += blampAfter(x.since) * x.jr * (1.f - yR * yR);
                    vs.heldL += blampBefore(x.since) * x.jl * (1.f - wasL * wasL);
                    vs.heldR += blampBefore(x.since) * x.jr * (1.f - wasR * wasR);
                }
                for (int e = 0; e < edges; ++e) {
                    const Edge& x = edge[e];
                    const float jl = x.jl, jr = x.jr;
                    // The jump as the tanh makes it, on each side of it.
                    nowL += blepAfter(x.since) * (yL - OscillatorHelper::fastTanh(leftOutput - jl));
                    nowR += blepAfter(x.since) * (yR - OscillatorHelper::fastTanh(rightOutput - jr));
                    vs.heldL += blepBefore(x.since) * (OscillatorHelper::fastTanh(vs.uL + jl) - wasL);
                    vs.heldR += blepBefore(x.since) * (OscillatorHelper::fastTanh(vs.uR + jr) - wasR);
                }
            }
            decimatorLeft[ch].buf[os] = vs.heldL;
            decimatorRight[ch].buf[os] = vs.heldR;
            vs.heldL = nowL, vs.heldR = nowR;
            vs.uL = leftOutput, vs.uR = rightOutput;
        }
    }

    void resetFilters() {
        for (auto& d : decimatorLeft) d.reset();
        for (auto& d : decimatorRight) d.reset();
        for (auto& c : colorRate) c.reset();
    }
    void updateSharedDrift(float st, float amount, bool update) {
        amount = clamp(amount, 0.f, 4.f);
        if (amount <= 0.f) {
            sharedDrift1A = sharedDrift1B = sharedDrift2A = sharedDrift2B = 0.f;
            return;
        }
        if (!update) return;
        randomWalkDrift(sharedDriftRngState, amount, st, sharedDrift1A, sharedDrift1B, sharedDrift2A, sharedDrift2B);
    }
    static void updateOrganicVariation(VoiceState& vs, uint32_t& rng, float st, float driftAmount, float noiseAmount, bool update) {
        driftAmount = clamp(driftAmount, 0.f, 4.f);
        noiseAmount = clamp(noiseAmount, 0.f, 1.f);
        if (driftAmount <= 0.f) {
            vs.v.a.drift = vs.v.b.drift = vs.z.a.drift = vs.z.b.drift = 0.f;
        } else if (update) {
            randomWalkDrift(rng, driftAmount, st, vs.v.a.drift, vs.v.b.drift, vs.z.a.drift, vs.z.b.drift);
        }
        if (noiseAmount > 0.f) {
            vs.v.a.noise = fastUniformSigned(rng) * noiseAmount;
            vs.v.b.noise = fastUniformSigned(rng) * noiseAmount;
            vs.z.a.noise = fastUniformSigned(rng) * noiseAmount;
            vs.z.b.noise = fastUniformSigned(rng) * noiseAmount;
        } else {
            vs.v.a.noise = vs.v.b.noise = vs.z.a.noise = vs.z.b.noise = 0.f;
        }
    }

    // ---- state ------------------------------------------------------------------------------------
    VoiceState voiceState[kChannels];
    DecimatorSet decimatorLeft[kChannels];
    DecimatorSet decimatorRight[kChannels];
    ColorRate colorRate[kChannels];
    uint32_t rngState[kChannels];
    float voiceOffsets[kChannels][6];
    uint32_t sharedDriftRngState = 0x6d2b79f5u;
    float sharedDrift1A = 0.f, sharedDrift1B = 0.f, sharedDrift2A = 0.f, sharedDrift2B = 0.f;

    int paramDecimationCounter = 0, driftDecimationCounter = 0;
    int oversample = 4, lastAskedOversample = 0, cachedOversample = 0;
    Knobs lastRead; // (what the knobs read last: 2X and up read them again when they move)
    int crossfadeModeLocal = 0, waveformModeLocal = 0;
    bool updateDrift = true;
    float sampleTime = 1.f / 48000.f, driftSampleTime = 1.f / 48000.f;
    float driftAmountLocal = 1.f, voiceCharacterLocal = 1.f, outputColorLocal = 1.f;
    float oversampleRate = 48000.f * 4, invOversampleRate = 1.f / (48000.f * 4);
    float cachedOscNoiseAmount = -1.f, cachedShapedNoise = 0.f, shapedNoise = 0.f;
    float cachedSampleRate = 0.f, cachedDCCoeff = 0.995f, colorDCCoeff = 0.99974f;
    float colorDrive = 1.f, colorGainInvTanhDrive = 1.f;
    float cachedBasePitch1 = 0.f, cachedBaseSemitoneZ = 0.f, cachedFineTune1Oct = 0.f, cachedFineTune2Oct = 0.f;
    float cachedShape1 = 0.5f, cachedShape2 = 0.5f, cachedXfade = 0.5f;
    float cachedXfadeClamped = 0.5f, cachedXfadeCos = 0.70710678f, cachedXfadeSin = 0.70710678f, cachedWidthBlend = 1.f;
    float cachedFormantDepth = 0.5f, cachedFormantRatio = 2.f, cachedFormantAsym = 0.35f, cachedFormantWidth = 0.5f;
    float cachedFormantDepthCurved = 0.5f * 0.70710678f, cachedBaseAsym = 0.9f * 0.59160798f;
    WidthCoeffs cachedWidthCoeffs;
    float cachedRevChance = 1.f;
    bool cachedSync1 = false, cachedSync2 = false, cachedMutualRev = false;
    float formantRatioLocal = 2.f, baseAsymLocal = 0.9f * 0.59160798f;
    bool mutualRevLocal = false;
};

} // namespace shapetaker
} // namespace apotheca
