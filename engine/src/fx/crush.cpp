// CRUSH: fewer bits, fewer samples.
//
//   BITS  16 bits down to 3: how finely each sample is kept
//   RATE  every sample, down to one in forty held
//   MIX   0 is the sound untouched
//
// Its settings glide (2026-12-01, docs/plans/drive-quality.md; the owner had lifted the pin on the old five):
// worked out on the TICK (every 16 samples counted from its start) and slid to sample by sample, BITS as how many
// steps (a number of steps between two whole bits is simply finer or coarser), so a turn is a sweep, not a step.
// A jumped setting measured no click even before (its sound is all steps: what a jump adds hides under them), but
// every effect glides. Bad numbers coming in are silence (soundOnly). It has no tail: silence in is silence out
// within a held sample. Its count of samples is a clock that runs on, so it sleeps by the rest rule (echo.hpp's
// kEchoRestSeconds: 4 s of nothing, with nothing held), and what wakes it finds it as a fresh one: settings where
// they are, its count from the start. It counts samples, never blocks, so it is the
// same however cut.

#include <initializer_list>

#include "echo.hpp"
#include "svf.hpp"
#include "unit.hpp"

namespace apotheca {
namespace fx {

namespace {

constexpr float kSettle = 0.02f;
enum { kLevels, kEvery, kMix, kNums };

class Crush : public Unit {
public:
    Crush() : Unit(kCrushInfo) {}
    void prepare(float sampleRate) override {
        sr_ = sampleRate;
        rest_ = static_cast<int>(kEchoRestSeconds * sampleRate);
        changed();
        reset();
    }
    void reset() override {
        held_[0] = held_[1] = 0.f;
        count_ = 0.f;
        quietIn_ = 0;
        settled_ = false; // asleep: the first sound starts where the settings are, with no slide
    }
    // A silent track (Effect::asleep): asleep, a block of exact zeros only moves the tick on.
    bool asleep() const override { return !settled_; }
    void restFor(int frames) override {
        if (frames <= 0) return;
        tick_ = (tick_ + frames) % kTick;
    }
    void process(float* left, float* right, int frames) override {
        if (frames <= 0) return;
        soundOnly(left, right, frames);
        for (int i = 0; i < frames; ++i) {
            const bool none = !(std::fabs(left[i]) >= kNothing) && !(std::fabs(right[i]) >= kNothing);
            if (!settled_) { // asleep: what comes out is what came in
                if (none) {
                    tick_ = (tick_ + 1) % kTick;
                    continue;
                }
                wake();
            }
            if (tick_ == 0) beginTick();
            nums_.next();
            const float levels = nums_.now[kLevels], every = nums_.now[kEvery], mix = nums_.now[kMix];
            count_ += 1.f;
            if (count_ >= every) {
                count_ -= every;
                if (count_ >= every) count_ = 0.f; // (RATE turned up fast: never more than one held a sample)
                held_[0] = std::round(left[i] * levels) / levels;
                held_[1] = std::round(right[i] * levels) / levels;
            }
            // Written so that MIX at full is the held value exactly, with no rounding left over from the sound underneath.
            left[i] = held_[0] * mix + left[i] * (1.f - mix);
            right[i] = held_[1] * mix + right[i] * (1.f - mix);
            quietIn_ = none ? quietIn_ + 1 : 0;
            if (++tick_ == kTick) {
                tick_ = 0;
                nums_.land();
                if (quietIn_ >= rest_ && held_[0] == 0.f && held_[1] == 0.f) settled_ = false; // the rest rule: 4 s of nothing, and nothing held: asleep
            }
        }
    }

protected:
    void changed() override {
        bits_.to = p_[0];
        rate_.to = p_[1];
        mix_.to = p_[2];
    }

private:
    void wake() { // as a fresh one: the settings where they are, the count from its start
        bits_.snap(), rate_.snap(), mix_.snap();
        numbers();
        nums_.snap();
        held_[0] = held_[1] = 0.f;
        count_ = 0.f;
        quietIn_ = 0;
        settled_ = true;
    }
    void beginTick() {
        if (!(bits_.moving() || rate_.moving() || mix_.moving())) return;
        const float k = glideK(kTick, kSettle, sr_);
        for (Glide* g : {&bits_, &rate_, &mix_}) g->begin(kTick, k), g->done();
        numbers();
        nums_.aim();
    }
    void numbers() {
        nums_.to[kLevels] = std::pow(2.f, 15.f - 13.f * bits_.now); // 16 bits down to 3
        nums_.to[kEvery] = std::pow(40.f, rate_.now);               // every sample, down to one in forty
        nums_.to[kMix] = mix_.now;
    }

    float held_[2] = {};
    float count_ = 0.f;
    Glide bits_, rate_, mix_;
    Slide<kNums> nums_;
    int tick_ = 0, quietIn_ = 0, rest_ = 192000;
    bool settled_ = false; // false: asleep (made, reset, or a tick of nothing with nothing held)
};

void reading(int index, float v, const float*, char* out, int size) {
    const std::size_t n = static_cast<std::size_t>(size);
    if (index == 0) {
        std::snprintf(out, n, "%d BITS", static_cast<int>(std::round(16.f - 13.f * v)));
    } else if (index == 1) {
        const int every = static_cast<int>(std::round(std::pow(40.f, v)));
        if (every <= 1) std::snprintf(out, n, "FULL");
        else std::snprintf(out, n, "1 IN %d", every);
    } else {
        readPercent(v, out, size);
    }
}

Effect* create() { return new Crush; }

} // namespace

const EffectInfo kCrushInfo = {
    "CRUSH", 3, {"BITS", "RATE", "MIX", ""}, {0.5f, 0.3f, 1.f, 0.f},
    "crush", EffectFamily::Crush, {0, 0, 0, 0}, reading, create, "fewer bits",
};

} // namespace fx
} // namespace apotheca
