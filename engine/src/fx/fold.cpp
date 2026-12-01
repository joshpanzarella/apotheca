// FOLD: a wavefolder, a TYPE of DRIVE. Past the top the wave is folded back
// down, and pushed harder it folds again and again: a plain sound grows
// bright, hollow, buzzing overtones that move as it gets louder or softer
// (the "west coast" sound of a Buchla or Serge).
//
//   DRIVE     how hard the sound is pushed into the folder: 1.5 to 12 times (a
//             sine at half scale folds once at about 30%, five times at full).
//             Named as SATURATE's DRIVE, which is what pushes SATURATE's FOLD:
//             changing TYPE keeps it.
//   SYMMETRY  -100% to +100%: the folds moved off centre, so the wave folds
//             sooner one way than the other. At 0 only odd overtones (hollow);
//             off 0 the even ones come in too (fuller, more vocal), and a
//             quiet sound comes out thinner. Turning it while a note holds is
//             a sweep, like a filter's.
//   TONE      a low-pass after it: 500 Hz to 20 kHz (SATURATE's, so TYPE keeps it to the bit)
//   MIX       0 is the sound untouched, to the sample.
//
// HOW IT DIFFERS FROM SATURATE'S FOLD. SATURATE's FOLD is a sine of the input
// (sin(x pi / 2)): every turn rounded all the way, so it stays smooth and
// sounds like a soft bell. This is a triangle with only its corners rounded
// (the last 30% of each fold is a curve): straight, steep sides between the
// folds, so at the same push it has far more high overtones (effects_test,
// testFold: harmonics 10 to 40 of a 220 Hz sine, 40 dB and more over
// SATURATE's FOLD at every push). It also goes twice as far (12 times against
// six), and it has SYMMETRY, which SATURATE has not.
//
// Worked out at twice the sample rate, each point there folded by the
// folder's AVERAGE since the point before (bend.hpp's Shaper: first-order
// antiderivative anti-aliasing; the folder's area, foldArea, is as periodic as
// the folder, so it stays small however hard it is pushed), with the plain
// sound made as late to match. Since 2026-12-01 (docs/plans/drive-quality.md):
// until then it was the folder itself at FOUR times the rate, as much fold-back
// or more (a 4987 Hz sine at 0.8 at full DRIVE: -23 dB under 18 kHz there, -34
// now) at three times the cost. Bent plainly at twice the rate, as first built,
// full DRIVE on a note above about 2.5 kHz came out mostly as notes that were
// never played (testFold has what is left). The loudness is held level as DRIVE and
// SYMMETRY move, as SATURATE's is (a sine at half scale comes out as loud as
// it went in), and the bias SYMMETRY adds is taken off again, so silence in is
// silence out. Every setting glides on the TICK (svf.hpp: worked out every 16
// samples counted from its start, slid to sample by sample; DRIVE, SYMMETRY
// and TONE set off gently), so the sound does not depend on how it is cut
// into blocks, even while a setting moves. With nothing coming in and nothing
// left in it over kQuiet it is asleep: no work, what comes out is what came in.

#include <initializer_list>

#include "bend.hpp"
#include "unit.hpp"

namespace apotheca {
namespace fx {

namespace {

constexpr float kCorner = 0.3f;    // how much of the top of each fold is rounded
constexpr float kMostBias = 0.75f; // SYMMETRY at either end: three quarters of the way to the first fold
constexpr float kSettle = 0.012f, kMixSettle = 0.02f;
enum { kPush, kBias, kOffset, kLevel, kTone, kShapes };

// A triangle: x up to 1, back down to -1 at 3, up again... (period 4). Written without a branch to guess:
// a folder pushed hard turns every few samples, and a guessed branch cost it twice SATURATE's time.
inline float triangle(float x) {
    if (!(std::fabs(x) < 4e6f)) return 0.f; // too far round to count the turns (and a cast of it to int would be anything at all)
    const float m = 0.25f * (x + 1.f);                                 // turns, from the trough before 0
    float whole = static_cast<float>(static_cast<int>(m));
    whole -= whole > m ? 1.f : 0.f;                                    // down, for a turn below 0
    return 1.f - std::fabs(4.f * (m - whole) - 2.f);
}
// The triangle with its corners rounded: straight to 1 - kCorner, then a curve that is flat where it turns.
inline float fold(float x) {
    const float u = triangle(x), a = std::fabs(u), over = std::fmax(a - (1.f - kCorner), 0.f);
    return std::copysign(a - over * over * (0.5f / kCorner), u);
}
// Its area from 0 (the antiderivative: what the Shaper averages it by, bend.hpp), in double. Over a rising stretch
// of the triangle (from a trough to a peak) the area is Q(T), T the triangle there; over a falling stretch,
// 2 Q(1) - Q(T); Q(T) = T^2 / 2 less the corner's (|T| - 0.7)^3 / (6 kCorner). So the area is as periodic as the
// folder (the triangle is as much below 0 as above it in a turn) and never bigger than Q(1), 0.485: in double the
// difference of two areas is good to 1e-16.
constexpr double kCornerD = kCorner;
inline double cornerQ(double t) {
    const double a = std::fabs(t), over = a > 1.0 - kCornerD ? a - (1.0 - kCornerD) : 0.0;
    return 0.5 * a * a - over * over * over / (6.0 * kCornerD);
}
const double kTopQ = cornerQ(1.0);
inline double foldArea(double x) {
    if (!(std::fabs(x) < 4e12)) return 0.0;
    const double m = 0.25 * (x + 1.0);
    double whole = static_cast<double>(static_cast<long long>(m));
    whole -= whole > m ? 1.0 : 0.0;
    const double q = 4.0 * (m - whole); // 0..4 from the trough: rising to 2, falling after
    return q < 2.0 ? cornerQ(q - 1.0) : 2.0 * kTopQ - cornerQ(3.0 - q);
}
// The folder as the Shaper averages it: pushed, moved off centre, back on centre, made level.
struct Folder {
    float push, level, shape; // shape: the bias (SYMMETRY), which is all that changes the curve itself
    float offset;             // what silence comes out as (fold(bias)), taken off
    float at(float u) const { return fold(u + shape) - offset; }
    double area(double u) const { return foldArea(u + static_cast<double>(shape)) - static_cast<double>(offset) * u; } // (not 0 at 0 off centre: the Shaper takes its area again when the shape is new)
};
float pushOf(float v) { return 1.5f * std::pow(8.f, clamp01(v)); }
float biasOf(float v) { return (2.f * clamp01(v) - 1.f) * kMostBias; }

class Fold : public Unit {
public:
    Fold() : Unit(kFoldInfo) {}
    void prepare(float sampleRate) override {
        sr_ = sampleRate;
        keep_ = dcKeep(sr_);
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
            const float mix = mix_.next(), late = late_.next();
            shape_.next();
            const float* const n = shape_.now;
            const float push = n[kPush], bias = n[kBias], offset = n[kOffset], level = n[kLevel], coeff = n[kTone];
            const Folder folder = {push, level, bias, offset};
            float wetLR[2], plainLR[2] = {0.f, 0.f};
            side_.bend(x[0], x[1], folder, keep_, wetLR[0], wetLR[1]);
            if (plainOn_) side_.plain(x[0], x[1], plainLR[0], plainLR[1]);
            else side_.hold(x[0], x[1]);
            for (int c = 0; c < 2; ++c) {
                tone_[c] += coeff * (wetLR[c] - tone_[c]);
                if (!plainOn_) { // (MIX 100% at rest: the plain sound is not heard)
                    io[c][i] = tone_[c];
                    continue;
                }
                const float plain = plainLR[c];
                const float dry = x[c] + late * (plain - x[c]); // the plain sound, as late as the bent one once MIX has left 0
                if (mix != 0.f || late != 0.f) io[c][i] += (dry - x[c]) + mix * (tone_[c] - dry);
            }
            quietIn_ = none ? quietIn_ + 1 : 0;
            if (++tick_ == kTick) endTick();
        }
    }

protected:
    void changed() override {
        drive_.first.to = p_[0];
        symmetry_.first.to = p_[1];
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
        if (!(drive_.moving() || symmetry_.moving() || toneSet_.moving())) return;
        const float g = glideK(kTick, kSettle, sr_);
        for (Gentle* s : {&drive_, &symmetry_, &toneSet_}) s->tick(g);
        shape();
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
            asleep_ = true;
        }
    }
    // Where the folder is: how hard, how far off centre, what silence comes out as, how loud; and the tone.
    void shape() {
        const float push = pushOf(drive_.now()), bias = biasOf(symmetry_.now()), offset = fold(bias);
        float* const to = shape_.to;
        to[kPush] = push, to[kBias] = bias, to[kOffset] = offset;
        to[kLevel] = bendLevel([push, bias, offset](float v) { return fold(v * push + bias) - offset; });
        to[kTone] = onePole(500.f * std::pow(40.f, clamp01(toneSet_.now())), sr_);
    }
    void wake() {
        asleep_ = false;
        quietIn_ = 0;
        arrive();
    }
    void arrive() {
        drive_.snap(), symmetry_.snap(), toneSet_.snap(), mix_.snap(), late_.snap();
        shape();
        shape_.snap();
        plainOn_ = !(mix_.now == 1.f && late_.now == 1.f); // (as beginTick says it: a woken one as a fresh one)
    }

    Shaper side_; // both sides, at twice the rate, averaged
    float tone_[2] = {}, keep_ = 1.f;
    Slide<kShapes> shape_;
    Gentle drive_, symmetry_, toneSet_;
    Glide mix_, late_; // late_: 0 the plain sound as it came in (MIX 0), 1 made late to match the bent one
    int tick_ = 0, quietIn_ = 0;
    bool plainOn_ = true; // the plain sound worked out: not at MIX 100% at rest (bend.hpp, warmPlain)
    bool asleep_ = true;
};

void reading(int index, float v, const float*, char* out, int size) {
    if (index == 1) {
        const int at = static_cast<int>(std::round((2.f * clamp01(v) - 1.f) * 100.f));
        if (at == 0) std::snprintf(out, static_cast<std::size_t>(size), "0%%");
        else std::snprintf(out, static_cast<std::size_t>(size), "%+d%%", at);
    } else {
        readPercent(v, out, size);
    }
}

Effect* create() { return new Fold; }

} // namespace

const EffectInfo kFoldInfo = {
    "FOLD", 4, {"DRIVE", "SYMMETRY", "TONE", "MIX"}, {0.35f, 0.5f, 0.8f, 1.f},
    "fold", EffectFamily::Drive, {0, 0, 0, 0}, reading, create, "folds the wave over",
};

float foldCurve(float x) { return fold(x); }

} // namespace fx
} // namespace apotheca
