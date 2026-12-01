// DRIVE: a soft clipper with a tone control after it, the DRIVE family's first type.
//
//   DRIVE   how hard the sound is pushed into the curve: 1 to 40 times
//   TONE    a low-pass after it: 500 Hz to 20 kHz
//   MIX     0 is the sound untouched, to the sample
//   OUTPUT  after it all: 0 to 200%, the middle "as it came in"
//
// The curve is tanh, nearly (bend.hpp's `soft`: within 0.34% of it, flat from 3.24), the same both ways, so
// odd harmonics only, and no offset to take off. Rebuilt 2026-12-01 (docs/plans/drive-quality.md; the owner had
// lifted the pin on the old five): until then it was std::tanh at the plain rate, whose fold-back (overtones
// too high for the rate folding back down as notes never played) was -34 dB under the harmonics at its usual
// settings for a 4987 Hz sine, and -22 at DRIVE 70% for a 3 kHz one. Now it is worked at twice the rate, each
// point there bent by the curve's average since the last (bend.hpp's Shaper), and the plain sound made as
// late to match.
//
// THE LEVEL (the family's rule, bend.hpp's bendLevel): a sine at half scale comes out as loud as it went in at
// every DRIVE, so turning DRIVE up changes the sound, not how loud it is. (It used to be made up by one over
// the square root of the push: a half-scale sine came out 7 dB quieter at full DRIVE, a quiet one 8 dB louder.)
//
// Every setting glides on the TICK (svf.hpp: worked out every 16 samples counted from its start, slid to sample
// by sample; DRIVE and TONE set off gently), so a setting turned at once is not a click (TONE jumped was +82 dB
// over the steady sound above 5 kHz), and the sound does not depend on how it is cut into blocks. With nothing
// coming in and nothing left in it over kQuiet it is asleep: no work, what comes out is what came in.

#include <initializer_list>

#include "bend.hpp"
#include "unit.hpp"

namespace apotheca {
namespace fx {

namespace {

constexpr float kSettle = 0.012f, kMixSettle = 0.02f;
enum { kPush, kLevel, kTone, kShapes };

// The curve as the Shaper averages it: pushed, the soft curve, made level.
struct Clip {
    float push, level, shape;
    float at(float u) const { return soft(u); }
    double area(double u) const { return softArea(u); }
};
float pushOf(float v) { return std::pow(40.f, clamp01(v)); } // 1 to 40 times

class Drive : public Unit {
public:
    Drive() : Unit(kDriveInfo) {}
    void prepare(float sampleRate) override {
        sr_ = sampleRate;
        changed();
        reset();
    }
    void reset() override {
        side_.reset();
        tone_[0] = tone_[1] = 0.f;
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
        float* io[2] = {left, right};
        for (int i = 0; i < frames; ++i) {
            const float x[2] = {heardIn(left[i]), heardIn(right[i])};
            const bool none = x[0] == 0.f && x[1] == 0.f;
            if (asleep_) {
                if (none) {
                    tick_ = (tick_ + 1) % kTick;
                    continue;
                }
                wake();
            }
            if (tick_ == 0) beginTick();
            const float mix = mix_.next(), late = late_.next(), out = out_.next();
            shape_.next();
            const float* const n = shape_.now;
            const Clip clip = {n[kPush], n[kLevel], 0.f};
            const float coeff = n[kTone];
            float wet[2], plain[2] = {0.f, 0.f};
            side_.bend(x[0], x[1], clip, 0.f, wet[0], wet[1]);
            if (plainOn_) side_.plain(x[0], x[1], plain[0], plain[1]);
            else side_.hold(x[0], x[1]);
            for (int c = 0; c < 2; ++c) {
                tone_[c] += coeff * (wet[c] - tone_[c]);
                const float dry = plainOn_ ? x[c] + late * (plain[c] - x[c]) : 0.f; // the plain sound, as late as the bent one once MIX has left 0
                if (!plainOn_) io[c][i] = tone_[c]; // (MIX 100% at rest: the plain sound is not heard)
                else if (mix != 0.f || late != 0.f) io[c][i] += (dry - x[c]) + mix * (tone_[c] - dry);
                io[c][i] *= out;
            }
            quietIn_ = none ? quietIn_ + 1 : 0;
            if (++tick_ == kTick) endTick();
        }
    }

protected:
    void changed() override {
        drive_.first.to = p_[0];
        toneSet_.first.to = p_[1];
        mix_.to = p_[2];
        late_.to = p_[2] > 0.f ? 1.f : 0.f; // at MIX 0 the plain sound is as it came in
        out_.to = 2.f * p_[3];              // the middle is "as it came in", exactly 1
    }

private:
    void beginTick() {
        const float k = glideK(kTick, kMixSettle, sr_);
        mix_.begin(kTick, k);
        late_.begin(kTick, k);
        const bool plainOn = !(mix_.now == 1.f && !mix_.moving() && late_.now == 1.f && !late_.moving());
        if (plainOn && !plainOn_) side_.warmPlain(); // MIX leaving 100%: the plain sound's memory made again
        plainOn_ = plainOn;
        out_.begin(kTick, k);
        if (!(drive_.moving() || toneSet_.moving())) return;
        const float g = glideK(kTick, kSettle, sr_);
        for (Gentle* s : {&drive_, &toneSet_}) s->tick(g);
        shape();
        shape_.aim();
    }
    void endTick() {
        tick_ = 0;
        mix_.done();
        late_.done();
        out_.done();
        shape_.land();
        side_.settle();
        float loudest = side_.loudest();
        for (int c = 0; c < 2; ++c) {
            if (std::fabs(tone_[c]) < kTiny) tone_[c] = 0.f;
            loudest = std::fmax(loudest, std::fabs(tone_[c]));
        }
        if (quietIn_ >= kTick && loudest < kQuiet) { // nothing came in all this tick, and nothing is left in it
            side_.reset();
            tone_[0] = tone_[1] = 0.f;
            asleep_ = true;
        }
    }
    void shape() {
        const float push = pushOf(drive_.now());
        float* const to = shape_.to;
        to[kPush] = push;
        to[kLevel] = bendLevel([push](float v) { return soft(v * push); });
        to[kTone] = onePole(500.f * std::pow(40.f, clamp01(toneSet_.now())), sr_);
    }
    void wake() {
        asleep_ = false;
        quietIn_ = 0;
        arrive();
    }
    void arrive() {
        drive_.snap(), toneSet_.snap(), mix_.snap(), late_.snap(), out_.snap();
        shape();
        shape_.snap();
        plainOn_ = !(mix_.now == 1.f && late_.now == 1.f); // (as beginTick says it: a woken one as a fresh one)
    }

    Shaper side_;
    float tone_[2] = {};
    Slide<kShapes> shape_;
    Gentle drive_, toneSet_;
    Glide mix_, late_, out_; // late_: 0 the plain sound as it came in (MIX 0), 1 made late to match the bent one
    int tick_ = 0, quietIn_ = 0;
    bool plainOn_ = true; // the plain sound worked out: not at MIX 100% at rest (bend.hpp, warmPlain)
    bool asleep_ = true;
};

void reading(int index, float v, const float*, char* out, int size) {
    // OUTPUT: the middle is 100%, as it came in.
    if (index == 3) std::snprintf(out, static_cast<std::size_t>(size), "%d%%", static_cast<int>(std::round(v * 100.f)) * 2);
    else readPercent(v, out, size);
}

Effect* create() { return new Drive; }

} // namespace

const EffectInfo kDriveInfo = {
    "DRIVE", 4, {"DRIVE", "TONE", "MIX", "OUTPUT"}, {0.35f, 0.7f, 1.f, 0.5f},
    "drive", EffectFamily::Drive, {0, 0, 0, 0}, reading, create, "hard edge",
};

} // namespace fx
} // namespace apotheca
