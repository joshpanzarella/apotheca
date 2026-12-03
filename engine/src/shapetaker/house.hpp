#pragma once
// The small helpers the Shapetaker ports lean on, all Apotheca's own (docs/plans/shapetaker-ports-plan.md,
// section 1). The modules call VCV Rack's (a clamp, a crossfade, a quick 2^x, a sinc resampler up and down):
// those are GPL code that is not the owner's, so the ports do not use them. Nothing here is Rack's or written
// from Rack's: the clamp and the crossfade are one line each; 2^x is the house's `exp2Poly` (jx3p/ir3109.hpp);
// the resamplers are the house's `fx::Halfband` (fx/halfband.hpp, SATURATE's and the DRIVE family's), one per
// octave, then `ModuleTop`, a short filter that puts back the fall the modules' own resamplers give the top
// octave (measured, not copied: see it).
//
// So the ports are no longer the modules to the bit. How far, measured: the plan's "How faithful", and
// tools/shapetaker_compare/.
//
// Nothing here allocates.

#include "../fx/halfband.hpp"
#include "../jx3p/ir3109.hpp"

namespace apotheca {
namespace shapetaker {

constexpr float kPi = 3.14159265358979323846f;

// x held to lo..hi. A NaN goes to the top, as a knob's NaN should not open a filter to nothing or to the
// rate (the same answer the module's clamp gives a NaN; a zero's sign is not kept).
inline float clamp(float x, float lo, float hi) {
    if (x < lo) return lo;
    if (x <= hi) return x;
    return hi; // above, or NaN
}
inline int clamp(int x, int lo, int hi) { return x < lo ? lo : (x > hi ? hi : x); }
// From a (p = 0) to b (p = 1), in a straight line.
inline float crossfade(float a, float b, float p) { return a + (b - a) * p; }

// 2 to the x: the house's polynomial (exact to about 1e-9, no library call), to a float.
inline float exp2Octaves(float x) { return static_cast<float>(jx3p::exp2Poly(x)); }

// THE MODULES' TOP OCTAVE. The modules' resamplers (Rack's, at the cutoff the modules use) are not flat: at
// 48 kHz they let the top fall away, -0.4 dB at 10 kHz, -1.2 at 14k, -2.0 at 16k, -3.1 at 18k, -4.6 at 20k
// (the same within 0.1 dB at 2X, 4X and 8X; measured from their response, 2026-12-03). The half-band filters
// are flat to 19.2 kHz, so without this the ports are brighter than the modules up there (INVOLUTION, up and
// down, by 1.4 dB in the 12.5 kHz third-octave band, 3.4 dB in the 16 kHz). This puts the fall back: a
// 9-tap linear-phase filter at the plain rate, its taps fitted by least squares to that measured fall
// (within 0.09 dB of it to 16 kHz, 0.11 dB to 20 kHz; unity at DC). Four samples late, about as late as
// the modules' resamplers are.
struct ModuleTop {
    static constexpr float kTap[5] = {0.8388957f, 0.11613651f, -0.044231914f, 0.0113952095f, -0.002747642f}; // centre, then out
    float x[9] = {};
    void reset() {
        for (float& v : x) v = 0.f;
    }
    float process(float in) {
        for (int i = 8; i > 0; --i) x[i] = x[i - 1];
        x[0] = in;
        return kTap[0] * x[4] + kTap[1] * (x[3] + x[5]) + kTap[2] * (x[2] + x[6]) + kTap[3] * (x[1] + x[7]) + kTap[4] * (x[0] + x[8]);
    }
};

// OCTAVES octaves down: 2^OCTAVES samples in, one out, through a half-band filter an octave at a time
// (fx::Halfband: flat to 0.4 of the rate it lands on, 70 dB down from 0.6 of it), then the modules' top
// (ModuleTop). Where the modules' decimators were 32 taps (Q 8) a sample, these are 4 multiplies a sample an
// octave and 5 for the top.
template <int OCTAVES>
struct Downsampler {
    static constexpr int kFactor = 1 << OCTAVES;
    fx::Halfband stage[OCTAVES];
    ModuleTop top;
    void reset() {
        for (fx::Halfband& s : stage) s.reset();
        top.reset();
    }
    // Now and then (a block): a stage rung down to the smallest numbers is let go to zero.
    void settle() {
        for (fx::Halfband& s : stage) s.settle();
    }
    float process(const float* in) {
        float a[kFactor / 2 > 0 ? kFactor / 2 : 1], b[kFactor / 2 > 0 ? kFactor / 2 : 1];
        const float* from = in;
        float* to = a;
        int frames = kFactor / 2;
        for (int s = 0; s < OCTAVES; ++s) {
            stage[s].down(from, to, frames);
            from = to;
            to = (to == a) ? b : a;
            frames /= 2;
        }
        return top.process(from[0]);
    }
};

// OCTAVES octaves up: one sample in, 2^OCTAVES out: the modules' top first (ModuleTop, as their upsamplers
// fall as their decimators do), then the same half-band filter an octave at a time.
template <int OCTAVES>
struct Upsampler {
    static constexpr int kFactor = 1 << OCTAVES;
    fx::Halfband stage[OCTAVES];
    ModuleTop top;
    void reset() {
        for (fx::Halfband& s : stage) s.reset();
        top.reset();
    }
    void settle() {
        for (fx::Halfband& s : stage) s.settle();
    }
    void process(float in, float* out) {
        float a[kFactor], b[kFactor];
        a[0] = top.process(in);
        float* from = a;
        float* to = b;
        int frames = 1;
        for (int s = 0; s < OCTAVES; ++s) {
            stage[s].up(from, s == OCTAVES - 1 ? out : to, frames);
            float* t = from;
            from = to;
            to = t;
            frames *= 2;
        }
    }
};

} // namespace shapetaker
} // namespace apotheca
