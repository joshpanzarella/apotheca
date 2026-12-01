// FILTER: state-variable filters.
// Five types (FilterType): a low-pass that falls 12 dB an octave (two poles),
// one that falls 24 (four poles: two of them in a row), band-pass, high-pass,
// and the DJ filter.
//
// Its settings glide (2026-12-01, docs/plans/drive-quality.md; the owner had lifted the pin on the old five):
// CUTOFF and RESONANCE set off gently (svf.hpp's Gentle) and are worked into the filter's numbers on the TICK
// (every 16 samples counted from its start), slid to sample by sample, so a CUTOFF jumped by a MOD's step or a
// scene change sweeps there in about 20 ms instead of clicking (+92 dB over the steady sound above 5 kHz, under
// a 220 Hz sine, before). MIX glides. A change of TYPE is a 10 ms fade from the old filter, as it stood, to the
// new one (which starts from the old one's memory), one fade at a time, the last asked for winning. The DJ
// filter turns from its low side to its high side only where it is not heard: its amount slides to 0 first.
// So the sound is the same to the bit however it is cut into blocks. Like every effect it takes bad numbers as
// silence (soundOnly), makes nothing too small to hold, and sleeps once nothing comes in and nothing is left.

#include <initializer_list>

#include "echo.hpp"
#include "svf.hpp"
#include "unit.hpp"

namespace apotheca {
namespace fx {

namespace {

constexpr float kSettle = 0.012f, kMixSettle = 0.02f;
constexpr float kTypeFade = 0.01f; // seconds
constexpr float kHeardSettle = 0.006f; // seconds: the DJ filter fading out to turn sides, and in again
enum { kA1, kA2, kA3, kK, kB1, kB2, kB3, kAmount, kNums }; // the two pairs' numbers, the damping, how much is heard (DJ)

// What comes out: 0 low, 1 band, 2 high, and the second pair of poles after it or not.
struct Way {
    int shape = 0;
    bool fourPole = false;
};
// One side's memory: the filter, and the second pair.
struct Poles {
    float ic1 = 0.f, ic2 = 0.f, jc1 = 0.f, jc2 = 0.f;
    float step(const float* n, Way way, float in) {
        const float v3 = in - ic2;
        const float v1 = n[kA1] * ic1 + n[kA2] * v3;
        const float v2 = ic2 + n[kA2] * ic1 + n[kA3] * v3;
        ic1 = 2.f * v1 - ic1;
        ic2 = 2.f * v2 - ic2;
        float out = way.shape == 0 ? v2 : (way.shape == 1 ? v1 * n[kK] : in - n[kK] * v1 - v2);
        if (way.fourPole) {
            // The second pair of poles: the same corner, no peak of its own.
            const float w3 = out - jc2;
            const float w1 = n[kB1] * jc1 + n[kB2] * w3;
            const float w2 = jc2 + n[kB2] * jc1 + n[kB3] * w3;
            jc1 = 2.f * w1 - jc1;
            jc2 = 2.f * w2 - jc2;
            out = w2;
        }
        return out;
    }
    void settle() {
        for (float* v : {&ic1, &ic2, &jc1, &jc2})
            if (std::fabs(*v) < kTiny) *v = 0.f;
    }
    float loudest() const { return std::fmax(std::fmax(std::fabs(ic1), std::fabs(ic2)), std::fmax(std::fabs(jc1), std::fabs(jc2))); }
};

class Filter : public Unit {
public:
    Filter() : Unit(kFilterInfo) {}
    void prepare(float sampleRate) override {
        sr_ = sampleRate;
        changed();
        reset();
    }
    void reset() override {
        for (int c = 0; c < 2; ++c) now_[c] = old_[c] = Poles();
        fade_ = 0;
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
            const float mix = mix_.next(), amount = heard_.next();
            nums_.next();
            if (!idle_) {
                const float* const n = nums_.now;
                const float heard = mix * amount;
                const bool fading = fade_ > 0;
                const float fade = fading ? echoCurve(static_cast<float>(--fade_) / static_cast<float>(fadeLength_)) : 0.f; // flat at both ends
                for (int c = 0; c < 2; ++c) {
                    float wet = heard * (now_[c].step(n, way_, x[c]) - x[c]); // what it adds to the sound
                    if (fading) wet += fade * (mix * oldHeard_ * (old_[c].step(oldNums_, oldWay_, x[c]) - x[c]) - wet);
                    if (heard != 0.f || fading) io[c][i] += wet; // (not heard: the sound as it came, -0 and all)
                }
            }
            quietIn_ = none ? quietIn_ + 1 : 0;
            if (++tick_ == kTick) endTick();
        }
    }

protected:
    void changed() override {
        cutoff_.first.to = p_[0];
        res_.first.to = p_[1];
        wanted_ = filterType(p_[2]);
        mix_.to = p_[3];
    }

public:
    static constexpr float kDjDead = 0.02f, kDjFade = 0.03f; // of the knob's travel, each side of the middle

private:
    // The numbers for `type` at the settings as they are now; `side` gets the DJ filter's side (-1 low, 0 the
    // middle, 1 high), and the shape and poles what comes out.
    void numbersFor(FilterType type, float* to, int& side, Way& way) const {
        const float v = cutoff_.now();
        float hz = 30.f * std::pow(2.f, v * 9.5f); // 30 Hz to about 21 kHz
        float amount = 1.f;
        way.fourPole = type == FilterType::LowPass4;
        way.shape = type == FilterType::BandPass ? 1 : type == FilterType::HighPass ? 2 : 0;
        side = 0;
        if (type == FilterType::Dj) {
            side = djFilter(v, hz);
            way.shape = side > 0 ? 2 : 0;
            // It comes in over the first little way out of the middle, so leaving the middle is not a click.
            const float out = std::fabs(v - 0.5f) - kDjDead;
            amount = side == 0 ? 0.f : (out > kDjFade ? 1.f : out / kDjFade);
            if (side == 0) hz = 20000.f; // (not heard: the numbers of a filter wide open)
        }
        if (hz > 0.45f * sr_) hz = 0.45f * sr_;
        const float g = std::tan(3.14159265f * hz / sr_);
        const float r = res_.now();
        const float k = 1.f / (0.5f + 11.5f * r * r); // Q from 0.5 to 12
        to[kA1] = 1.f / (1.f + g * (g + k));
        to[kA2] = g * to[kA1];
        to[kA3] = g * to[kA2];
        to[kK] = k;
        const float flat = 1.41421356f; // the second pair: as flat as can be
        to[kB1] = 1.f / (1.f + g * (g + flat));
        to[kB2] = g * to[kB1];
        to[kB3] = g * to[kB2];
        to[kAmount] = amount;
    }
    void beginTick() {
        const float k = glideK(kTick, kMixSettle, sr_);
        mix_.begin(kTick, k);
        bool reshape = turnPending_, fresh = false;
        turnPending_ = false;
        if (wanted_ != type_ && fade_ == 0) {
            // Another type: the old filter, as it stood, fades out under the new one, which starts from its memory.
            oldWay_ = way_;
            for (int n = 0; n < kNums; ++n) oldNums_[n] = nums_.now[n];
            oldHeard_ = heard_.now;
            for (int c = 0; c < 2; ++c) old_[c] = now_[c];
            fadeLength_ = fade_ = static_cast<int>(kTypeFade * sr_) > 0 ? static_cast<int>(kTypeFade * sr_) : 1;
            type_ = wanted_;
            reshape = fresh = true;
        }
        if (cutoff_.moving() || res_.moving()) {
            const float g = glideK(kTick, kSettle, sr_);
            for (Gentle* s : {&cutoff_, &res_}) s->tick(g);
            reshape = true;
        }
        if (reshape) {
            int side = 0;
            Way way;
            float to[kNums];
            numbersFor(type_, to, side, way);
            if (fresh) {
                way_ = way, side_ = side == 0 ? side_ : side;
                for (int n = 0; n < kNums; ++n) nums_.to[n] = to[n];
                nums_.snap();
                heard_.to = to[kAmount];
                heard_.snap();
            } else if (type_ == FilterType::Dj && side != side_) {
                // The DJ filter's other side (or its middle): only where it is not heard. How much is heard slides
                // to 0 first, the numbers held; then they jump (unheard) and it comes in again.
                heard_.to = 0.f;
                if (heard_.now == 0.f && side != 0) {
                    way_ = way, side_ = side;
                    for (int n = 0; n < kNums; ++n) nums_.to[n] = to[n];
                    nums_.snap();
                    heard_.to = to[kAmount];
                }
                turnPending_ = side != side_ && side != 0; // (look again next tick, moving or not)
            } else {
                way_ = way;
                for (int n = 0; n < kNums; ++n) nums_.to[n] = to[n];
                nums_.aim();
                heard_.to = side == 0 && type_ == FilterType::Dj ? 0.f : to[kAmount];
            }
        }
        heard_.begin(kTick, glideK(kTick, kHeardSettle, sr_));
        // Heard not at all, and staying so (the DJ filter in its middle, or MIX at 0): the sound goes by untouched,
        // and the filter forgets what it held.
        idle_ = fade_ == 0 && !nums_.moving && !mix_.moving() && !heard_.moving() && (mix_.now == 0.f || heard_.now == 0.f);
        if (idle_)
            for (Poles& p : now_) p = Poles();
    }
    void endTick() {
        tick_ = 0;
        mix_.done();
        heard_.done();
        nums_.land();
        float loudest = 0.f;
        for (int c = 0; c < 2; ++c) {
            now_[c].settle(), old_[c].settle();
            loudest = std::fmax(loudest, std::fmax(now_[c].loudest(), fade_ > 0 ? old_[c].loudest() : 0.f));
        }
        if (quietIn_ >= kTick && loudest < kQuiet && !turnPending_) { // nothing came in all this tick, and nothing is left in it
            for (int c = 0; c < 2; ++c) now_[c] = old_[c] = Poles();
            fade_ = 0;
            asleep_ = true;
        }
    }
    void wake() {
        asleep_ = false;
        quietIn_ = 0;
        arrive();
    }
    void arrive() { // settings where they are, with nothing to fade from
        cutoff_.snap(), res_.snap(), mix_.snap();
        type_ = wanted_;
        fade_ = 0;
        turnPending_ = false;
        float to[kNums];
        numbersFor(type_, to, side_, way_);
        if (side_ == 0) side_ = -1;
        for (int n = 0; n < kNums; ++n) nums_.to[n] = to[n];
        nums_.snap();
        heard_.to = to[kAmount];
        heard_.snap();
        idle_ = mix_.now == 0.f || heard_.now == 0.f; // (until the next tick: beginTick says again)
    }

    Poles now_[2], old_[2];
    Slide<kNums> nums_;
    float oldNums_[kNums] = {}, oldHeard_ = 1.f;
    Way way_, oldWay_;
    Gentle cutoff_, res_;
    Glide mix_, heard_; // heard_: how much of it is heard, 0 to 1 (the DJ filter's middle, and its turn from side to side)
    FilterType type_ = FilterType::LowPass2, wanted_ = FilterType::LowPass2;
    int side_ = -1, fade_ = 0, fadeLength_ = 1, tick_ = 0, quietIn_ = 0;
    bool asleep_ = true, idle_ = false, turnPending_ = false;
};

// "810 HZ", "LOW 24 DB", and for the DJ filter "LOW 2.1K" / "OPEN" / "HIGH 300" (with HZ it ran out of its box).
void reading(int index, float v, const float* all, char* out, int size) {
    const std::size_t n = static_cast<std::size_t>(size);
    if (index == 0 && all && filterType(all[2]) == FilterType::Dj) {
        float hz = 0.f;
        const int side = djFilter(v, hz);
        if (side == 0) std::snprintf(out, n, "OPEN");
        else if (hz >= 1000.f) std::snprintf(out, n, "%s %.1fK", side < 0 ? "LOW" : "HIGH", hz / 1000.f);
        else std::snprintf(out, n, "%s %d", side < 0 ? "LOW" : "HIGH", static_cast<int>(std::round(hz)));
    } else if (index == 0) {
        const float hz = 30.f * std::pow(2.f, v * 9.5f);
        if (hz >= 1000.f) std::snprintf(out, n, "%.1f KHZ", hz / 1000.f);
        else std::snprintf(out, n, "%d HZ", static_cast<int>(std::round(hz)));
    } else if (index == 2) {
        static const char* names[5] = {"LOW 12 DB", "LOW 24 DB", "BAND PASS", "DJ", "HIGH PASS"};
        std::snprintf(out, n, "%s", names[static_cast<int>(filterType(v))]);
    } else {
        readPercent(v, out, size);
    }
}

Effect* create() { return new Filter; }

} // namespace

const EffectInfo kFilterInfo = {
    "FILTER", 4, {"CUTOFF", "RESONANCE", "TYPE", "MIX"}, {0.6f, 0.2f, 0.f, 1.f},
    "filter", EffectFamily::Filter, {0, 0, 5, 0}, reading, create, "low, band, high, DJ",
};

} // namespace fx

int djFilter(float v, float& hz) {
    const float dead = 0.02f; // Filter::kDjDead
    if (v < 0.5f - dead) {
        // Low-pass: wide open (20 kHz) next to the middle, down to 60 Hz at the bottom.
        hz = 60.f * std::pow(20000.f / 60.f, v / (0.5f - dead));
        return -1;
    }
    if (v > 0.5f + dead) {
        // High-pass: from 20 Hz next to the middle up to 8 kHz at the top.
        hz = 20.f * std::pow(8000.f / 20.f, (v - 0.5f - dead) / (0.5f - dead));
        return 1;
    }
    hz = 0.f;
    return 0;
}

} // namespace apotheca
