// RESONATOR: a body that rings at a note, a TYPE of FILTER. The sound strikes it: a drum loop played
// through it rings like a string, a wooden bar or a bell tuned to PITCH. After the modal resonator of a
// well-known open-source module (MIT; docs/plans/eurorack-effects-plan.md): sixty band-pass filters side by
// side, one for each of the body's partials, the sound going into all of them at once.
//
//   PITCH     the note it rings at: 25 choices, C2 to C4, a semitone a push, as COMB's (so changing TYPE
//             between the two keeps the note).
//   STRETCH   where the partials sit. Low, they are squeezed together under the harmonics (a gong, a dull
//             clank); from 25% to 30% they are the harmonics themselves (a string); above, stretched apart
//             more and more (a bar, then a bell); the top quarter of its travel, a clang of metal.
//   DECAY     how long the note rings: 50 ms to 30 seconds (the time to fall 60 dB, at PITCH itself; the
//             higher partials die sooner, as they do in a struck thing).
//   MIX       0 is the sound untouched, to the sample.
//
// Its brightness (how much of the high partials there is) is the module's at about six tenths of its
// knob: fixed, not a setting (four settings and MIX is one: the plan's owner's call). What goes in is
// the two sides together, low-passed at 7 kHz first as the module does; what comes out is wide: the
// partials of even place lean left, the others right (the module's two outputs), each side carrying
// all of them.
//
// AS LOUD AS IT CAME. The partials' sum is turned up or down so that noise comes out at the loudness
// it went in at, whatever PITCH, STRETCH and DECAY (worked out from the partials' places and Qs once a
// tick: noise through a band-pass of peak Q at f is Q * f of it). A single tone on a partial comes out
// louder, more so the longer DECAY; the module's own limiter (a fast rise, a second's fall, then a soft
// top) holds the loudest to about full scale.
//
// The rest is VOWEL's pattern: the partials' numbers are worked out on the TICK (svf.hpp) while PITCH,
// STRETCH or DECAY moves, and slid to sample by sample; PITCH sets off gently and swoops (about 60 ms),
// STRETCH and DECAY in about 30 ms, MIX glides every sample. A filter state under 1e-20 is made zero on a
// tick; with nothing coming in and nothing left ringing over kQuiet it is asleep (what comes out is
// what came in), and it wakes as a fresh one, to the bit.

#include <cmath>

#include "glide.hpp"
#include "svf.hpp"
#include "unit.hpp"

namespace apotheca {
namespace fx {

namespace {

constexpr int kModes = 60;         // the module's own for one voice (64 / 1 - 4); a multiple of four
constexpr int kNotes = 25;         // C2 to C4, as COMB
constexpr int kLowestKey = 36;     // C2
constexpr float kShortest = 0.05f, kLongest = 30.f; // DECAY, seconds to fall 60 dB
constexpr float kBrightness = 0.36f;  // the module's knob at 0.6, squared as its voice does
constexpr float kInCutHz = 7070.f;    // the module's input low-pass at that brightness (0.147 of 48 kHz)
constexpr float kInQ = 0.8f;
constexpr float kTop = 0.49f;      // a partial at or past this share of the rate is not heard (the module's)
constexpr float kWide = 0.5f;      // how much of the other side's partials each side has
constexpr float kLevel = 1.5f;     // noise in, noise out at about the loudness it went in (testResonator)
constexpr float kSettle = 0.015f, kMixSettle = 0.02f, kPitchSettle = 0.03f;
const char* const kKeyNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

int noteOf(float v) {
    const int i = static_cast<int>(clamp01(v) * kNotes);
    return i > kNotes - 1 ? kNotes - 1 : i;
}
float secondsOf(float v) { return kShortest * std::pow(kLongest / kShortest, clamp01(v)); }

// How far each partial is pushed past the one before, for STRETCH (the module's table, from its maker's formula).
float stiffnessOf(float s) {
    if (s < 0.25f) return -(0.25f - s) * 0.25f;
    if (s < 0.3f) return 0.f;
    if (s < 0.9f) return 0.01f * std::pow(10.f, (s - 0.3f) / 0.6f * 2.005f) - 0.01f;
    const float g = (s - 0.9f) / 0.1f;
    return s >= 1.f ? 2.f : 1.5f - std::cos(g * g * 3.14159265f) * 0.5f;
}
// Where each partial rings, for a lowest `f0` (in any unit: the rest come out in it): the module's sums.
void placesOf(float f0, float structure, float* f) {
    float stiffness = stiffnessOf(structure), harmonic = f0, stretch = 1.f;
    for (int m = 0; m < kModes; ++m) {
        f[m] = harmonic * stretch;
        stretch += stiffness;
        stiffness *= stiffness < 0.f ? 0.93f : 0.98f; // so the partials never fold back under 0, and a few more fit up high
        harmonic += f0;
    }
}
float hzOf(float note) { return 440.f * std::pow(2.f, (static_cast<float>(kLowestKey) + note - 69.f) / 12.f); }

// tan(pi * f), f a share of the rate: the module's fast one (good from 16 Hz to 16 kHz at 48 kHz).
float fastTan(float f) {
    const float a = 3.260e-01f * 31.00627668f, b = 1.823e-01f * 306.0196848f; // pi^3, pi^5
    const float f2 = f * f;
    return f * (3.14159265f + f2 * (a + b * f2));
}

// The module's limiter: the loudest of left, right and their difference, followed fast up and slowly down;
// above full scale the sound is turned down by it, then 0.8 of it through a soft top.
struct Limiter {
    float peak = 0.5f, rise = 0.05f, fall = 0.00002f;
    void at(float rate) {
        rise = 1.f - std::pow(1.f - 0.05f, 48000.f / rate);
        fall = 1.f - std::pow(1.f - 0.00002f, 48000.f / rate);
    }
    static float softTop(float x) { return x * (27.f + x * x) / (27.f + 9.f * x * x); }
    void step(float& l, float& r) {
        const float p = std::fmax(std::fmax(std::fabs(l), std::fabs(r)), std::fabs(r - l));
        const float e = p - peak;
        peak += (e > 0.f ? rise : fall) * e;
        const float g = (peak <= 1.f ? 1.f : 1.f / peak) * 0.8f;
        l = softTop(l * g), r = softTop(r * g);
    }
};

enum { kA1, kA2, kA3, kWeight, kNumbers };

class Resonator : public Unit {
public:
    Resonator() : Unit(kResonatorInfo) {}
    void prepare(float sampleRate) override {
        sr_ = sampleRate;
        inG_ = svfG(kInCutHz, sr_);
        inShape_.set(inG_, 1.f / kInQ);
        limiter_.at(sr_);
        changed();
        reset();
    }
    void reset() override {
        clear();
        quietIn_ = 0;
        asleep_ = true;
        arrive();
    }
    // A silent track (Effect::asleep): asleep, a block of exact zeros only moves the tick on.
    bool asleep() const override { return asleep_; }
    void restFor(int frames) override {
        if (frames <= 0) return;
        tick_ = (tick_ + frames) % kTick;
    }
    void process(float* left, float* right, int frames) override {
        if (frames <= 0) return;
        soundOnly(left, right, frames);
        float* const a1 = now_[kA1];
        float* const a2 = now_[kA2];
        float* const a3 = now_[kA3];
        float* const w = now_[kWeight];
        for (int i = 0; i < frames; ++i) {
            const float inL = left[i], inR = right[i];
            const float xl = heardIn(inL), xr = heardIn(inR);
            const bool none = xl == 0.f && xr == 0.f;
            if (asleep_) {
                if (none) {
                    tick_ = (tick_ + 1) % kTick;
                    continue;
                }
                wake();
            }
            if (tick_ == 0) beginTick();
            const float mix = mix_.next();
            if (sliding_) slide();
            float v1, v2;
            in_.step(inShape_, 0.5f * (xl + xr), v1, v2);
            const float x = v2;
            // Every partial, four at a time side by side (each of the four sums its own: the same sums in the
            // same order on any machine): places 0, 2, 4... lean left, 1, 3, 5... right.
            float sum[4] = {0.f, 0.f, 0.f, 0.f};
            for (int m = 0; m < kModes; m += 4) {
                for (int j = 0; j < 4; ++j) {
                    const int k = m + j;
                    const float v3 = x - ic2_[k];
                    const float b = a1[k] * ic1_[k] + a2[k] * v3;
                    const float l = ic2_[k] + a2[k] * ic1_[k] + a3[k] * v3;
                    ic1_[k] = 2.f * b - ic1_[k];
                    ic2_[k] = 2.f * l - ic2_[k];
                    sum[j] += w[k] * b;
                }
            }
            const float even = sum[0] + sum[2], odd = sum[1] + sum[3];
            float l = even + kWide * odd, r = kWide * even + odd;
            limiter_.step(l, r);
            if (mix != 0.f) {
                left[i] = inL + mix * (l - xl);
                right[i] = inR + mix * (r - xr);
            }
            quietIn_ = none ? quietIn_ + 1 : 0;
            if (++tick_ == kTick) endTick();
        }
    }

protected:
    void changed() override {
        note_.first.to = static_cast<float>(noteOf(p_[0]));
        stretch_.first.to = clamp01(p_[1]);
        decay_.first.to = clamp01(p_[2]);
        mix_.to = p_[3];
    }

private:
    void beginTick() {
        mix_.begin(kTick, glideK(kTick, kMixSettle, sr_));
        if (!(note_.moving() || stretch_.moving() || decay_.moving())) return;
        const float k = glideK(kTick, kSettle, sr_);
        note_.tick(glideK(kTick, kPitchSettle, sr_)), stretch_.tick(k), decay_.tick(k);
        shape(to_);
        for (int n = 0; n < kNumbers; ++n)
            for (int m = 0; m < kModes; ++m) step_[n][m] = (to_[n][m] - now_[n][m]) * (1.f / kTick);
        sliding_ = true;
    }
    void slide() {
        for (int n = 0; n < kNumbers; ++n)
            for (int m = 0; m < kModes; ++m) now_[n][m] += step_[n][m];
    }
    void endTick() {
        tick_ = 0;
        mix_.done();
        if (sliding_) land();
        float loudest = 0.f;
        for (int m = 0; m < kModes; ++m) {
            if (std::fabs(ic1_[m]) < kTiny) ic1_[m] = 0.f;
            if (std::fabs(ic2_[m]) < kTiny) ic2_[m] = 0.f;
            loudest = std::fmax(loudest, std::fmax(std::fabs(ic1_[m]), std::fabs(ic2_[m])));
        }
        in_.settle();
        loudest = std::fmax(loudest, in_.loudest());
        if (quietIn_ >= kTick && loudest < kQuiet) { // nothing came in all this tick, and nothing is left ringing
            clear();
            asleep_ = true;
        }
    }
    void land() {
        for (int n = 0; n < kNumbers; ++n)
            for (int m = 0; m < kModes; ++m) now_[n][m] = to_[n][m], step_[n][m] = 0.f;
        sliding_ = false;
    }
    // The partials' numbers from where PITCH, STRETCH and DECAY are now: the module's sums (its
    // ComputeFilters), with DECAY in seconds and the level that keeps noise as loud as it came.
    void shape(float (*out)[kModes]) const {
        const float structure = stretch_.now();
        float place[kModes];
        placesOf(hzOf(note_.now()) / sr_, structure, place); // shares of the rate
        // q: a partial at f (a share of the rate) has Q = 1 + f * q, so each rings about DECAY.
        float q = secondsOf(decay_.now()) * 3.14159265f * sr_ / 6.9077553f;
        float fade = 1.f - structure;
        fade *= fade, fade *= fade, fade *= fade; // brightness is held back a little where STRETCH is low
        const float bright = kBrightness * (1.f - 0.2f * fade);
        float qLoss = bright * (2.f - bright) * 0.85f + 0.15f;
        const float qLossRate = structure * (2.f - structure) * 0.1f;
        double heard = 0.0; // noise through them all: the sum of Q * f, each through the low-pass in front
        for (int m = 0; m < kModes; ++m) {
            float f = place[m];
            const bool over = f >= kTop;
            if (over) f = kTop;
            const float Q = 1.f + f * q;
            SvfShape s;
            const float g = fastTan(f);
            s.set(g, 1.f / Q);
            out[kA1][m] = s.a1, out[kA2][m] = s.a2, out[kA3][m] = s.a3;
            out[kWeight][m] = over ? 0.f : 1.f;
            if (!over) {
                const float u = g / inG_, u2 = u * u; // the low-pass in front, at this partial
                const float through = 1.f / ((1.f - u2) * (1.f - u2) + u2 / (kInQ * kInQ));
                // Partials whose bands overlap (wide ones close together: a short DECAY, the high ones) add
                // up more than their shares: counted as (1 + overlap) to the 3/4 times, the overlap a band's
                // width (f / Q) against the partials' average spacing up to it (f / (m + 1)). Never the gap to the
                // one below: squeezed partials pass each other, and a gap near 0 jumped the level (a click).
                // Noise then comes out within 5 dB of the same loudness everywhere (testResonator).
                const float o = 1.f + static_cast<float>(m + 1) / Q, root = std::sqrt(o);
                heard += static_cast<double>(Q) * f * through * root * std::sqrt(root);
            }
            qLoss += qLossRate * (1.f - qLoss); // so the highest do not die too fast
            q *= qLoss;
        }
        // Noise through a band of peak Q at f (a share of the rate) is pi * Q * f of it.
        const float level = heard > 0.0 ? kLevel / static_cast<float>(std::sqrt(3.14159265 * heard)) : 0.f;
        for (int m = 0; m < kModes; ++m) out[kWeight][m] *= level;
    }
    void clear() {
        for (int m = 0; m < kModes; ++m) ic1_[m] = ic2_[m] = 0.f;
        in_.reset();
        limiter_.peak = 0.5f;
    }
    void wake() {
        asleep_ = false;
        quietIn_ = 0;
        arrive();
    }
    void arrive() {
        note_.snap(), stretch_.snap(), decay_.snap(), mix_.snap();
        shape(to_);
        land();
    }

    float now_[kNumbers][kModes] = {}, to_[kNumbers][kModes] = {}, step_[kNumbers][kModes] = {};
    float ic1_[kModes] = {}, ic2_[kModes] = {};
    SvfShape inShape_;
    float inG_ = 0.f;
    Svf in_;
    Limiter limiter_;
    Gentle note_, stretch_, decay_;
    Glide mix_;
    int tick_ = 0, quietIn_ = 0;
    bool asleep_ = true, sliding_ = false;
};

void reading(int index, float v, const float*, char* out, int size) {
    const std::size_t n = static_cast<std::size_t>(size);
    if (index == 0) {
        const int key = kLowestKey + noteOf(v);
        std::snprintf(out, n, "%s%d", kKeyNames[key % 12], key / 12 - 1);
    } else if (index == 2) {
        const float s = secondsOf(v);
        if (s < 0.995f) std::snprintf(out, n, "%d MS", static_cast<int>(std::round(s * 100.f)) * 10);
        else std::snprintf(out, n, s < 9.95f ? "%.1f S" : "%.0f S", static_cast<double>(s));
    } else {
        readPercent(v, out, size);
    }
}

Effect* create() { return new Resonator; }

} // namespace

const EffectInfo kResonatorInfo = {
    "RESONATOR", 4, {"PITCH", "STRETCH", "DECAY", "MIX"}, {12.5f / 25.f, 0.5f, 0.5f, 0.5f}, // C3, a bar, 1.2 s, half
    "resonator", EffectFamily::Filter, {kNotes, 0, 0, 0}, reading, create,
    "a body that rings",
};

} // namespace fx

int resonatorPartials(const float* settings, float* hz, int most) {
    float place[fx::kModes];
    fx::placesOf(fx::hzOf(static_cast<float>(fx::noteOf(settings[0]))), fx::clamp01(settings[1]), place);
    int heard = 0;
    for (int m = 0; m < fx::kModes; ++m) {
        if (m < most) hz[m] = place[m];
        if (place[m] < fx::kTop * 48000.f) heard = m + 1;
    }
    return heard < most ? heard : most;
}

} // namespace apotheca
