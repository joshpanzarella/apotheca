// INVOLUTION: the owner's Shapetaker Involution (a released VCV Rack module) as a TYPE of FILTER. On the screen it is
// LIQUID (the module's own word: "dual morphable liquid filters"), as INVOLUTION, ten letters, is longer than the
// FX list's room for a type (eight: SATURATE's, held at every text size by textsize_test); in a song, "involution". A
// PHONE-ONLY kind (iphone-plan.md, section 4; docs/plans/shapetaker-ports-plan.md): it is in every build
// for the tests, and offered where offerPhoneOnly() says (phone_only.hpp).
//
// Two sixth-order "liquid" filters, one a side (left through A, right through B), with a Lorenz
// attractor's chaos moving their cutoffs, resonance, FORM and coupling. Its sound is the module's: the
// filter, the attractor and the module's sums for one voice are the module's own code
// (engine/src/shapetaker/), on the house's resamplers in place of Rack's (house.hpp: within 0.5 dB a third-octave
// band of the module, measured by tools/shapetaker_compare/); tests/shapetaker_test.cpp pins it.
//
//   CUTOFF     both filters' cutoff, the module's knob: 20 Hz to 20.5 kHz on its x^1.5 curve
//   RESONANCE  both filters', the module's knob: 0 to 100% (the top crosses into self-oscillation)
//   FORM       the module's FILTER FORM: a deep 6-pole low-pass, through band-pass, to a 2-pole high-pass
//   CHAOS      the module's CHAOS DEPTH: how far the attractor moves cutoff, resonance, FORM and coupling
//
// Four of the module's fifteen knobs (an effect has four settings). The rest sit at the module's own
// usual values: COUPLING 0, SPREAD 0, CHAOS RATE 0.5 Hz, the two LINKs on, routing PARALLEL, chaos to
// the FULL FIELD, character LIQUID. Which others to offer, and how, is open (the plan, "INVOLUTION").
//
// The module glides its knobs itself (1 ms then 2 ms for the cutoffs and resonances, 15 ms for FORM and
// CHAOS): a setting turned here goes through the same smoothers, a sample at a time, so the sound is the
// same however the block is cut. Before them each new setting comes in a straight line over kRamp samples
// (64, a MOD's tick: the plan, section 7, fix 4), so a MOD's staircase of values reaches the smoothers as a
// line and the 1 ms glide does not leave a ripple at the tick's rate. Levels: Rack's +-5 V is Apotheca's +-1
// (InvolutionCore::kVolts).
//
// GOING TO SLEEP. The module is never silent at rest: its drive stage carries a small bias (CHARACTER_BIAS),
// so with nothing in, each filter sits at a steady 0.012 V that the DC blocker takes out, and the chaos,
// moving the cutoff, stirs what is left at about 1e-6 V (-134 dB). So glide.hpp's rule (everything held
// under kQuiet) never comes, and this effect has its own: once nothing has come in for kRestSeconds and
// nothing over kHush has gone out in that time, it is asleep: exact zeros out, no filter work, the filters'
// state held as it was (it is the module's own resting state). Sound coming in wakes it from there, so no
// step is heard. What sleeping leaves out is under -120 dB. The attractor still turns while it sleeps
// (restFor too), so the chaos is where it would have been. Counted in TICKs (16 samples) from its reset, so
// it sleeps on the same sample however the blocks are cut. A filter singing by itself (RESONANCE at the
// top) puts out more than kHush and never sleeps.

#include "glide.hpp"
#include "svf.hpp"
#include "unit.hpp"

#include "../shapetaker/involution_core.hpp"

namespace apotheca {
namespace fx {

namespace {

using shapetaker::InvolutionCore;
using shapetaker::LiquidFilter;

constexpr float kRestSeconds = 2.f; // nothing in, and nothing over kHush out, for this long: asleep
constexpr float kHush = 1e-6f;      // -120 dB: what sleeping may leave out
constexpr int kRamp = 64;           // a new setting's line, in samples (mod_rule.hpp's kModTick)

class Involution : public Unit {
public:
    Involution() : Unit(kInvolutionInfo) {
        changed();
        snap();
        core_.setSampleRate(sr_);
        core_.reset(ctl_);
    }
    void prepare(float sampleRate) override {
        sr_ = sampleRate;
        restFor_ = static_cast<int>(kRestSeconds * sampleRate / kTick);
        changed();
        core_.setSampleRate(sampleRate);
        reset();
    }
    void reset() override {
        snap();
        core_.reset(ctl_);
        tick_ = 0;
        restTicks_ = 0;
        heard_ = false;
        asleep_ = true;
    }
    bool asleep() const override { return asleep_; }
    void restFor(int frames) override {
        for (int i = 0; i < frames; ++i) {
            if (rampLeft_ > 0) ramp();
            core_.control(ctl_);
            if (++tick_ == kTick) tick_ = 0;
        }
    }
    void process(float* left, float* right, int frames) override {
        soundOnly(left, right, frames);
        const float in = InvolutionCore::kVolts, out = 1.f / InvolutionCore::kVolts;
        for (int i = 0; i < frames; ++i) {
            if (rampLeft_ > 0) ramp();
            core_.control(ctl_);
            const bool silent = left[i] == 0.f && right[i] == 0.f;
            if (asleep_ && silent) {
                if (++tick_ == kTick) tick_ = 0; // what comes out is what came in: zeros
                continue;
            }
            asleep_ = false; // (woken: from the state it slept in)
            float a = 0.f, b = 0.f;
            core_.voice(ctl_, left[i] * in, right[i] * in, a, b);
            left[i] = a * out;
            right[i] = b * out;
            heard_ = heard_ || !silent || !(std::fabs(left[i]) < kHush && std::fabs(right[i]) < kHush);
            if (++tick_ == kTick) {
                tick_ = 0;
                core_.settle();
                restTicks_ = heard_ ? 0 : restTicks_ + 1;
                if (restTicks_ >= restFor_) asleep_ = true, restTicks_ = 0;
                heard_ = false;
            }
        }
    }

protected:
    // The settings in the module's units: where the line goes.
    void changed() override {
        aim_[0] = p_[0];
        aim_[1] = LiquidFilter::RESONANCE_MIN + p_[1] * (LiquidFilter::RESONANCE_MAX - LiquidFilter::RESONANCE_MIN);
        aim_[2] = p_[2];
        aim_[3] = p_[3];
        rampLeft_ = kRamp;
    }

private:
    // A sample along the line: an equal share of what is left each sample, so it is straight and lands exactly.
    void ramp() {
        for (int i = 0; i < 4; ++i) now_[i] += (aim_[i] - now_[i]) / static_cast<float>(rampLeft_);
        if (--rampLeft_ == 0)
            for (int i = 0; i < 4; ++i) now_[i] = aim_[i];
        toControls();
    }
    void snap() {
        for (int i = 0; i < 4; ++i) now_[i] = aim_[i];
        rampLeft_ = 0;
        toControls();
    }
    void toControls() {
        ctl_.cutoffA = ctl_.cutoffB = now_[0];
        ctl_.resonanceA = ctl_.resonanceB = now_[1];
        ctl_.form = now_[2];
        ctl_.mod = now_[3];
    }
    float aim_[4] = {}, now_[4] = {}; // CUTOFF, RESONANCE, FORM, CHAOS
    int rampLeft_ = 0;

    InvolutionCore core_;
    InvolutionCore::Controls ctl_;
    int tick_ = 0, restTicks_ = 0, restFor_ = static_cast<int>(kRestSeconds * 48000.f / kTick);
    bool heard_ = false, asleep_ = true;
};

void reading(int index, float v, const float* all, char* out, int size) {
    (void)all;
    const std::size_t n = static_cast<std::size_t>(size);
    if (index == 0) {
        const float hz = InvolutionCore::cutoffNormalizedToHz(clamp01(v));
        if (hz >= 1000.f) std::snprintf(out, n, "%.1f KHZ", hz / 1000.f);
        else std::snprintf(out, n, "%d HZ", static_cast<int>(std::round(hz)));
    } else if (index == 2) {
        // FORM as the module's sound goes: LOW, BAND at the middle, HIGH at the top; a percentage between.
        const int percent = static_cast<int>(std::round(clamp01(v) * 100.f));
        if (percent == 0) std::snprintf(out, n, "LOW");
        else if (percent == 50) std::snprintf(out, n, "BAND");
        else if (percent == 100) std::snprintf(out, n, "HIGH");
        else std::snprintf(out, n, "%d%%", percent);
    } else {
        readPercent(v, out, size);
    }
}

Effect* create() { return new Involution; }

} // namespace

const EffectInfo kInvolutionInfo = {
    "LIQUID", 4, {"CUTOFF", "RESONANCE", "FORM", "CHAOS"}, {0.7f, 0.5f, 0.f, 0.25f}, // 1.2 kHz, half, low-pass, a quarter
    "involution", EffectFamily::Filter, {0, 0, 0, 0}, reading, create,
    "Involution's two filters", // (the list's line: its name, LIQUID, is the module's own word for them)
    nullptr, nullptr, {}, true, // phone only
};

} // namespace fx
} // namespace apotheca
