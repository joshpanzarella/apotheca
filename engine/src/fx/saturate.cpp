// SATURATE: clean drive, four characters.
//
//   DRIVE   how hard the sound is pushed into the curve: up to 24 dB, sixteen times (FOLD: up to six times)
//   TYPE    TAPE   soft, the same both ways: odd harmonics only
//           TUBE   the same curve off centre, so one way bends before the other: even harmonics too
//           FOLD   past the top the wave folds back down (a wavefolder)
//           HARD   straight, then flat: a clipper with a small round corner
//   TONE    a low-pass after it: 500 Hz to 20 kHz
//   MIX     0 is the sound untouched, to the sample
//
// It is worked out at twice the sample rate, each point there bent by the curve's AVERAGE since the point
// before (bend.hpp's Shaper: first-order antiderivative anti-aliasing, 2026-12-01; docs/plans/drive-quality.md
// has the before and after). Each curve comes with its area for that, a polynomial in pieces: TAPE's and
// TUBE's curve is bend.hpp's `soft` (tanh within 0.34%; it was the rational x (27 + x^2) / (27 + 9 x^2), flat
// from 3 with a corner there, whose area has a logarithm in it), FOLD's a polynomial sine (its area a
// polynomial cosine), HARD's two pieces of polynomial and a flat top.
//
// The loudness is held level as DRIVE rises (the family's rule, bend.hpp's bendLevel): for each DRIVE and TYPE
// the output is scaled so that a sine at half scale comes out as loud as it went in. Quieter sounds come up and
// louder ones come down, which is what drive is.
//
// The 2x stage makes the bent sound about 2 samples late, so at a part-way MIX the plain sound is made as late
// to match before the two are added (mixed as it came in, they cancelled up high: 25 dB gone at 12 kHz at MIX
// 50%). At MIX 0 exactly the plain sound is not made late: it is the sound untouched. Leaving 0, or coming back
// to it, the plain sound slides from the one to the other in about 20 ms, like any setting.
//
// Every setting glides on the TICK (svf.hpp: worked out every 16 samples counted from its start, slid to sample
// by sample; DRIVE and TONE set off gently), so the sound is the same to the bit however it is cut into blocks,
// even while a setting moves (until 2026-12-01 it worked in blocks of 64, and was the same only at rest). A
// change of TYPE is a 10 ms fade from one curve to the other, one fade at a time, the last asked for winning.
// With nothing coming in and nothing left in it over kQuiet it is asleep (it made numbers too small to hold
// with flush-to-zero off until then).

#include <initializer_list>

#include "bend.hpp"
#include "unit.hpp"

namespace apotheca {
namespace fx {

namespace {

constexpr float kBias = 0.5f; // TUBE: how far off centre
constexpr float kSettle = 0.012f, kMixSettle = 0.02f;
constexpr float kTypeFade = 0.01f; // seconds
enum { kPush, kLevel, kTone, kShapes };

const float kSoftAtBias = soft(kBias);
const double kSoftAtBiasD = softD(kBias);
inline float tape(float x) { return soft(x); }
inline float tube(float x) { return soft(x + kBias) - kSoftAtBias; }
// sin(x * pi / 2): 1 at x = 1, back to 0 at 2, -1 at 3... A polynomial on -1..1, the rest by turns.
constexpr double kSine[5] = {1.5707963, -0.64596410, 0.079692626, -0.0046817541, 0.00016044118};
inline float fold(float x) {
    float t = 0.25f * x;
    if (!(std::fabs(t) < 1e6f)) return 0.f; // too far round to count the turns (and a cast of it to int would be anything at all)
    t -= static_cast<float>(static_cast<int>(t + (t < 0.f ? -0.5f : 0.5f))); // -0.5..0.5 of a turn
    float u = 4.f * t;
    if (u > 1.f) u = 2.f - u;
    else if (u < -1.f) u = -2.f - u;
    const float u2 = u * u;
    return u * (static_cast<float>(kSine[0]) + u2 * (static_cast<float>(kSine[1]) + u2 * (static_cast<float>(kSine[2]) + u2 * (static_cast<float>(kSine[3]) + u2 * static_cast<float>(kSine[4])))));
}
// The same sine in double (no limit to the turns but a double's).
inline double sineD(double x) {
    double t = 0.25 * x;
    if (!(std::fabs(t) < 1e12)) return 0.0;
    t -= static_cast<double>(static_cast<long long>(t + (t < 0.0 ? -0.5 : 0.5)));
    double u = 4.0 * t;
    if (u > 1.0) u = 2.0 - u;
    else if (u < -1.0) u = -2.0 - u;
    const double u2 = u * u;
    return u * (kSine[0] + u2 * (kSine[1] + u2 * (kSine[2] + u2 * (kSine[3] + u2 * kSine[4]))));
}
// FOLD's area: -cos(x pi / 2) 2 / pi, the sine a quarter turn on, from its value at 0 (so exactly 0 at 0).
constexpr double kTwoOverPi = 0.63661977236758134;
const double kSineAtOne = sineD(1.0);
inline double foldArea(double x) { return kTwoOverPi * (kSineAtOne - sineD(x + 1.0)); }
// Straight to 0.75, flat from 1.25, a curve between.
inline float hard(float x) {
    const float a = std::fabs(x);
    if (a <= 0.75f) return x;
    const float y = a >= 1.25f ? 1.f : a - (a - 0.75f) * (a - 0.75f);
    return x < 0.f ? -y : y;
}
inline double hardArea(double x) {
    const double a = std::fabs(x), in = a < 1.25 ? a : 1.25, b = in > 0.75 ? in - 0.75 : 0.0;
    return 0.5 * in * in - b * b * b * (1.0 / 3.0) + (a - in);
}
inline float curve(int type, float x) { return type == 0 ? tape(x) : type == 1 ? tube(x) : type == 2 ? fold(x) : hard(x); }
inline double curveArea(int type, double x) {
    return type == 0 ? softArea(x) : type == 1 ? softArea(x + kBias) - softArea(kBias) - kSoftAtBiasD * x : type == 2 ? foldArea(x) : hardArea(x);
}

// A curve as the Shaper averages it.
struct Curve {
    float push, level, shape; // shape: which (0 TAPE, 1 TUBE, 2 FOLD, 3 HARD), as a number
    int type;
    float at(float u) const { return curve(type, u); }
    double area(double u) const { return curveArea(type, u); }
};

const char* const kNames[4] = {"TAPE", "TUBE", "FOLD", "HARD"};
int typeOf(float v) {
    const int i = static_cast<int>(clamp01(v) * 4.f);
    return i > 3 ? 3 : i;
}
// How many times louder the sound goes into the curve.
float pushOf(int type, float drive) { return type == 2 ? 1.f + 5.f * drive : std::pow(10.f, 1.2f * drive); }
float levelFor(int type, float push) { return bendLevel([type, push](float v) { return curve(type, v * push); }); }

class Saturate : public Unit {
public:
    Saturate() : Unit(kSaturateInfo) {}
    void prepare(float sampleRate) override {
        sr_ = sampleRate;
        keep_ = dcKeep(sr_);
        changed();
        reset();
    }
    void reset() override {
        side_.reset();
        tone_[0] = tone_[1] = 0.f;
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
            const float mix = mix_.next(), late = late_.next();
            shape_.next();
            const float* const n = shape_.now;
            const Curve now = {n[kPush], n[kLevel], static_cast<float>(type_), type_};
            const float coeff = n[kTone];
            float wet[2], plain[2] = {0.f, 0.f};
            if (fade_ > 0) {
                const Curve old = {oldPush_, oldLevel_, static_cast<float>(oldType_), oldType_};
                side_.bendFading(x[0], x[1], now, old, static_cast<float>(--fade_) / static_cast<float>(fadeLength_), keep_, wet[0], wet[1]);
            } else {
                side_.bend(x[0], x[1], now, keep_, wet[0], wet[1]);
            }
            if (plainOn_) side_.plain(x[0], x[1], plain[0], plain[1]);
            else side_.hold(x[0], x[1]);
            for (int c = 0; c < 2; ++c) {
                tone_[c] += coeff * (wet[c] - tone_[c]);
                if (!plainOn_) { // (MIX 100% at rest: the plain sound is not heard)
                    io[c][i] = tone_[c];
                    continue;
                }
                const float dry = x[c] + late * (plain[c] - x[c]); // `x` itself while MIX rests at 0
                if (mix != 0.f || late != 0.f) io[c][i] += (dry - x[c]) + mix * (tone_[c] - dry);
            }
            quietIn_ = none ? quietIn_ + 1 : 0;
            if (++tick_ == kTick) endTick();
        }
    }

protected:
    void changed() override {
        // Another curve fades in over the one that is there (beginTick). Not from here: a fade may be under way,
        // and one at a time is the rule.
        wanted_ = typeOf(p_[1]);
        drive_.first.to = p_[0];
        toneSet_.first.to = p_[2];
        mix_.to = p_[3];
        late_.to = p_[3] > 0.f ? 1.f : 0.f; // at MIX 0 the plain sound is as it came in
    }

private:
    void beginTick() {
        const float k = glideK(kTick, kMixSettle, sr_);
        mix_.begin(kTick, k);
        late_.begin(kTick, k);
        const bool plainOn = !(mix_.now == 1.f && !mix_.moving() && late_.now == 1.f && !late_.moving());
        if (plainOn && !plainOn_) side_.warmPlain(); // MIX leaving 100%: the plain sound's memory made again
        plainOn_ = plainOn;
        bool reshape = false;
        if (wanted_ != type_ && fade_ == 0) {
            // Another curve: the old one, as it stood, fades out under the new one. Only once the last fade is
            // over: started part way through one, the curve still fading out would be cut off (a click of up to
            // 11.6 times the steady step, measured). A change asked for meanwhile waits here, and only the last one
            // asked for is ever gone to.
            oldType_ = type_, oldPush_ = shape_.now[kPush], oldLevel_ = shape_.now[kLevel];
            fadeLength_ = fade_ = static_cast<int>(kTypeFade * sr_) > 0 ? static_cast<int>(kTypeFade * sr_) : 1;
            type_ = wanted_;
            reshape = true;
        }
        if (drive_.moving() || toneSet_.moving()) {
            const float g = glideK(kTick, kSettle, sr_);
            for (Gentle* s : {&drive_, &toneSet_}) s->tick(g);
            reshape = true;
        }
        if (!reshape) return;
        shape();
        if (fade_ == fadeLength_ && fade_ > 0) { // the new curve starts where it is, not slid to from the old one's numbers
            shape_.snap();
            return;
        }
        shape_.aim();
    }
    void endTick() {
        tick_ = 0;
        mix_.done();
        late_.done();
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
            fade_ = 0;
            asleep_ = true;
        }
    }
    void shape() {
        const float push = pushOf(type_, drive_.now());
        float* const to = shape_.to;
        to[kPush] = push;
        to[kLevel] = levelFor(type_, push);
        to[kTone] = onePole(500.f * std::pow(40.f, clamp01(toneSet_.now())), sr_);
    }
    void wake() {
        asleep_ = false;
        quietIn_ = 0;
        arrive();
    }
    void arrive() { // the first sound, or the first after a reset or a sleep: nothing to fade from
        type_ = wanted_;
        fade_ = 0;
        drive_.snap(), toneSet_.snap(), mix_.snap(), late_.snap();
        shape();
        shape_.snap();
        plainOn_ = !(mix_.now == 1.f && late_.now == 1.f); // (as beginTick says it: a woken one as a fresh one)
    }

    Shaper side_;
    float tone_[2] = {}, keep_ = 1.f;
    Slide<kShapes> shape_;
    Gentle drive_, toneSet_;
    Glide mix_, late_; // late_: 0 the plain sound as it came in (MIX 0), 1 made late to match the bent one
    int type_ = 0, wanted_ = 0, oldType_ = 0, fade_ = 0, fadeLength_ = 1;
    float oldPush_ = 1.f, oldLevel_ = 1.f;
    int tick_ = 0, quietIn_ = 0;
    bool plainOn_ = true; // the plain sound worked out: not at MIX 100% at rest (bend.hpp, warmPlain)
    bool asleep_ = true;
};

void reading(int index, float v, const float*, char* out, int size) {
    if (index == 1) std::snprintf(out, static_cast<std::size_t>(size), "%s", kNames[typeOf(v)]);
    else readPercent(v, out, size);
}

Effect* create() { return new Saturate; }

} // namespace

const EffectInfo kSaturateInfo = {
    "SATURATE", 4, {"DRIVE", "TYPE", "TONE", "MIX"}, {0.4f, 0.f, 0.8f, 1.f},
    "saturate", EffectFamily::Drive, {0, 4, 0, 0}, reading, create, "warm to hot",
};

float saturateCurve(int type, float x) { return curve(type, x); }
double saturateCurveArea(int type, double x) { return curveArea(type, x); }

} // namespace fx
} // namespace apotheca
