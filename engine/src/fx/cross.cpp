// CROSS: the sound tangled with a tone, a TYPE of CRUSH. A steady tone at PITCH (the carrier) and the sound
// are put through one of six ways of joining two waves, and ALGORITHM moves smoothly from each to the next.
// After the cross-modulator of a well-known open-source module (MIT; docs/plans/eurorack-effects-plan.md),
// with its internal oscillator as the carrier and the sound as what it modulates.
//
//   PITCH      the tone's note: 49 choices, C2 to C6, a semitone a push; it swoops to a new one (COMB's
//              glide). It does not follow the notes played (an effect is not told them).
//   ALGORITHM  how the two are joined, a smooth sweep through six (the module's order):
//                BLEND    the two side by side: TIMBRE from all tone to all sound
//                FOLD     the two added (and a little of their product) and folded over, harder with TIMBRE
//                DIODE    a ring modulator of diodes, as in an old analogue one: the sound bleeds through
//                         under a threshold, harsher with TIMBRE
//                RING     a clean ring modulator (the two multiplied), driven into a soft top by TIMBRE
//                GLITCH   the two as 16-bit numbers, their bits crossed (XOR): TIMBRE from the two added
//                         to all crossed bits, a broken digital buzz
//                COMPARE  whichever of the two is lower, louder, or over a line: TIMBRE steps through four
//                         such rules
//              Between two it is both, faded, and reads their first letters and how far along (VOWEL's way:
//              F-D 40% is 60% FOLD's and 40% DIODE's; spelt out, it did not fit the dial).
//   TIMBRE     each algorithm's own amount, as above. As the module does, the further along ALGORITHM is, the
//              more of TIMBRE's travel is spent on its low end.
//   MIX        0 is the sound untouched, to the sample.
//
// AT ONE LEVEL, AND AS LOUD AS IT CAME. The module's joins sound different at every level that comes in, and
// its tone never stops (BLEND and FOLD would play it over silence). Here the sound is followed by the module's
// own input level (it rises at once and falls in about a tenth of a second), joined as if its peaks were at
// kHeld, and what comes out is given back at the sound's own level; under -40 dB it is turned down further (the
// module's gate). So silence in is silence out, the tone dies away with the sound, and a quiet sound is joined
// as a loud one is. A table (kLevelDb) evens the joins out: noise or a sine comes out within about 3 dB of how
// loud it went in, whatever the setting and however loud it came (testCross).
//
// Worked out at four times the sample rate (twice twice: halfband.hpp's filters, two up and two down), the
// sound mixed with the joined one up there, so MIX never puts the plain sound beside a late copy of itself.
// The join is held to full scale (as the module's output is), given back at the sound's level, and what the module
// makes off centre (GLITCH and COMPARE are lopsided) is taken off it (a 5 Hz high-pass, a side). The tone starts at
// its top whenever it wakes (so a drum hit after a rest is not swallowed: RING's rule), and it rests after four
// seconds of nothing in (kRestSeconds, RING's). PITCH, ALGORITHM and TIMBRE set off gently (svf.hpp's Gentle) and
// slide sample by sample on the TICK, MIX glides, so it sounds the same however it is cut into blocks. The six
// joins are the module's sum for sum (testCross holds them to its code, written again there).

#include <cmath>
#include <cstdint>
#include <initializer_list>

#include "bend.hpp"
#include "glide.hpp"
#include "svf.hpp"
#include "unit.hpp"
#include "warps/resources.h"

namespace apotheca {
namespace fx {

namespace {

constexpr int kNotes = 49;            // C2 to C6
constexpr int kLowestKey = 36;        // C2
constexpr int kAlgorithms = 6;
const char* const kAlgorithmNames[kAlgorithms] = {"BLEND", "FOLD", "DIODE", "RING", "GLITCH", "COMPARE"}; // (each its own first letter)
constexpr int kTimes = 4;             // the rate it is worked out at
constexpr float kCarrierGain = 0.5f;  // the module's, for its internal oscillator
constexpr float kGateLevel = 1e-4f;   // the module's input gate: a mean square of 1e-4 (-40 dB)
constexpr float kFloor = 0.01f;       // its square root: under it the sound is no longer brought up
constexpr float kHeld = 0.7f;         // the level (of the held peaks) every sound is joined at
constexpr double kGateRise = 0.1, kGateFall = 0.0001, kGateRate = 96000.0; // a sample's share, at the module's rate
constexpr float kStart = 0.25f;       // where the tone starts: its top
constexpr float kRestSeconds = 4.f;   // RING's
constexpr float kDcHz = 5.f;
constexpr float kSettle = 0.012f, kMixSettle = 0.02f, kPitchSettle = 0.03f;
// FOLD's table: the module's sum at its loudest, (1 + 1 + 0.25) * 1.02, across half of it.
constexpr float kFoldScale = 2048.f / ((1.f + 1.f + 0.25f) * 1.02f);
const char* const kKeyNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
enum { kStepOf, kAt, kTimbre, kIn, kOut, kGain, kShapes };
// AS LOUD AS IT CAME: how much each join is turned down (or up), in dB, so white noise at -15 dB comes out about as
// loud as it went in (at MIX 100%, PITCH C4). Rows ALGORITHM's place 0 to 5 by halves (BLEND, BLEND-FOLD 50%,
// FOLD...), columns TIMBRE 0 to 100% by eighths; between them, in a straight line. Measured through the effect
// itself (testCross remeasures it: remake it if a sum changes).
constexpr int kLevelRows = 11, kLevelColumns = 9;
constexpr float kLevelDb[kLevelRows][kLevelColumns] = {
    {4.4f, 4.4f, 4.2f, 4.0f, 3.7f, 3.5f, 3.2f, 3.1f, 3.0f},
    {8.9f, 7.1f, 6.0f, 6.4f, 4.7f, 2.8f, 1.8f, 1.3f, 0.9f},
    {0.4f, 4.3f, 4.4f, 5.1f, 3.6f, 1.5f, 0.1f, -1.0f, -1.8f},
    {7.7f, 7.0f, 3.9f, 4.2f, 2.1f, 0.5f, -0.5f, -1.2f, -1.7f},
    {6.0f, 2.5f, 0.3f, -0.8f, -1.7f, -2.3f, -2.7f, -3.1f, -3.4f},
    {7.9f, 5.0f, 3.1f, 1.8f, 0.9f, 0.3f, -0.1f, -0.5f, -0.8f},
    {2.7f, 0.4f, -1.0f, -1.9f, -2.6f, -3.1f, -3.5f, -3.9f, -4.2f},
    {5.0f, 3.9f, 2.8f, 1.8f, 0.9f, 0.1f, -0.6f, -1.4f, -2.2f},
    {0.8f, 1.4f, 2.1f, 3.0f, 3.7f, 3.9f, 3.0f, 1.6f, -0.1f},
    {1.9f, 2.3f, 2.8f, 3.3f, 3.7f, 3.5f, 2.5f, 5.4f, 3.9f},
    {2.8f, 3.3f, 3.7f, 3.0f, 1.4f, 1.0f, -0.4f, 2.8f, 0.5f},
};

int noteOf(float v) {
    const int i = static_cast<int>(clamp01(v) * kNotes);
    return i > kNotes - 1 ? kNotes - 1 : i;
}
float placeOf(float v) { return clamp01(v) * static_cast<float>(kAlgorithms - 1); } // 0 BLEND .. 5 COMPARE
// TIMBRE as the module bends it: the further along, the more of the travel spent low (its knob is at an eighth
// of an algorithm a unit).
float skewed(float timbre, float place) {
    const float skew = place / 8.f, p = clamp01(timbre);
    return p * (1.f + skew * (p - 1.f));
}

inline float clampOne(float x) { // (written as the processor's own min and max: no branch to guess)
    x = x > -1.f ? x : -1.f;
    return x < 1.f ? x : 1.f;
}
inline float softLimit(float x) { return x * (27.f + x * x) / (27.f + 9.f * x * x); }
// A diode's bend: nothing under 0.667, then a square (the module's, from Julian Parker's ring modulator).
inline float diode(float x) {
    const float over = std::fabs(x) - 0.667f, on = over > 0.f ? 2.f * over : 0.f;
    return std::copysign(0.04324765822726063f * on * on, x);
}
inline int to16(float x) {
    const int v = static_cast<int>(x * 32768.f);
    return v < -32768 ? -32768 : (v > 32767 ? 32767 : v);
}
// Read as the module reads it: from the middle, the whole part toward 0, so under the middle it goes on past the
// point along the next step's line (the table is a measured shape, a little uneven: read between its points the
// plain way, FOLD came out up to 0.2% from the module's). Held inside the table, which the sum never leaves.
inline float foldTable(float sum) {
    float at = sum * kFoldScale;
    at = at < -2047.f ? -2047.f : (at > 2047.f ? 2047.f : at);
    const int i = static_cast<int>(at);
    const float* const t = warps::lut_bipolar_fold + 2048;
    return t[i] + (t[i + 1] - t[i]) * (at - static_cast<float>(i));
}
// One of the six: m the sound (to full scale), c the tone, p TIMBRE as bent; in and out BLEND's two amounts.
__attribute__((always_inline)) inline float joined(int which, float m, float c, float p, float in, float out) {
    switch (which) {
    case 0: return m * in + c * out;
    case 1: return foldTable((m + c + m * c * 0.25f) * (0.02f + p));
    case 2: {
        const float c2 = 2.f * c;
        return softLimit((diode(m + c2) + diode(m - c2)) * (4.f + 24.f * p));
    }
    case 3: {
        const float ring = 4.f * m * c * (1.f + 8.f * p);
        return ring / (1.f + std::fabs(ring));
    }
    case 4: {
        const float crossed = static_cast<float>(to16(m) ^ to16(c)) * (1.f / 32768.f), sum = (m + c) * 0.7f;
        return sum + (crossed - sum) * p;
    }
    default: {
        const float x = p * 2.995f;
        const int step = static_cast<int>(x);
        const bool louder = std::fabs(m) > std::fabs(c);
        const float rules[4] = {m < c ? m : c, c > 0.05f ? c : m, louder ? m : c, louder ? std::fabs(m) : -std::fabs(c)};
        return rules[step] + (rules[step + 1] - rules[step]) * (x - static_cast<float>(step));
    }
    }
}
// A sample's eight points (both sides, four times) joined at once, by a function made for the pair it is between
// (the module's way): no choosing at each point, and the compiler can work several points together. On a name
// (none of the next), that one alone: a + (b - a) * 0 is a, to the bit.
struct Joining {
    float p, in, out, part, gain;
};
template <int A, int B>
void joinAll(const float* m, const float* c, const Joining& j, float* w) {
    for (int k = 0; k < 8; ++k) {
        const float a = joined(A, m[k], c[k >> 1], j.p, j.in, j.out);
        if (A == B) {
            w[k] = clampOne(j.gain * a);
        } else {
            const float b = joined(B, m[k], c[k >> 1], j.p, j.in, j.out);
            w[k] = clampOne(j.gain * (a + (b - a) * j.part));
        }
    }
}
using JoinAll = void (*)(const float*, const float*, const Joining&, float*);
const JoinAll kBetween[5] = {joinAll<0, 1>, joinAll<1, 2>, joinAll<2, 3>, joinAll<3, 4>, joinAll<4, 5>};
const JoinAll kOn[6] = {joinAll<0, 0>, joinAll<1, 1>, joinAll<2, 2>, joinAll<3, 3>, joinAll<4, 4>, joinAll<5, 5>};

// Where along: the pair it is between and how far.
inline void pairOf(float place, int& first, float& part) {
    first = static_cast<int>(place);
    first = first > kAlgorithms - 2 ? kAlgorithms - 2 : (first < 0 ? 0 : first);
    part = place - static_cast<float>(first);
}
void blendOf(float p, float& in, float& out) {
    float t = 1.04f * p - 0.02f;
    t = (t < 0.f ? 0.f : (t > 1.f ? 1.f : t)) * 1.5707963f;
    in = std::sin(t) * 0.70710678f;
    out = std::cos(t) * 0.70710678f;
}
float gainOf(float place, float timbre) {
    const float r = clamp01(place / 5.f) * (kLevelRows - 1), c = clamp01(timbre) * (kLevelColumns - 1);
    const int r0 = r >= kLevelRows - 1 ? kLevelRows - 2 : static_cast<int>(r), c0 = c >= kLevelColumns - 1 ? kLevelColumns - 2 : static_cast<int>(c);
    const float fr = r - static_cast<float>(r0), fc = c - static_cast<float>(c0);
    const float top = kLevelDb[r0][c0] + (kLevelDb[r0][c0 + 1] - kLevelDb[r0][c0]) * fc;
    const float under = kLevelDb[r0 + 1][c0] + (kLevelDb[r0 + 1][c0 + 1] - kLevelDb[r0 + 1][c0]) * fc;
    return std::pow(10.f, (top + (under - top) * fr) / 20.f);
}
float hzOf(float key) { return 440.f * std::exp2((key - 69.f) / 12.f); }
// sin(2 pi at), at in 0..1: a polynomial on the triangle (RING's carrier).
inline float sineAt(float at) {
    const float u = at < 0.25f ? 4.f * at : (at < 0.75f ? 2.f - 4.f * at : 4.f * at - 4.f), u2 = u * u;
    return u * (1.5707963f + u2 * (-0.64596410f + u2 * (0.079692626f + u2 * (-0.0046817541f + u2 * 0.00016044118f))));
}

// Both sides up to four times and down again, four lanes at a time (bend.hpp's: FOLD's and FUZZ's way), and each
// side's centring.
struct Sides {
    BendF4 upX[2] = {}, upY[2] = {}, up2X[2] = {}, up2Y[2] = {}, downX[2] = {}, downY[2] = {}, down2X[2] = {}, down2Y[2] = {};
    float off[2] = {}; // what the joined one, given back, is off centre, a side (a 5 Hz low-pass of it, taken off)
    void reset() { *this = Sides(); }
    // The first stage of each pair every sample, the second on the tick (bend.hpp's settleStages and settle).
    void settleFirst() {
        bendSettle(upY[0]), bendSettle(downY[0]), bendSettle(up2Y[0]), bendSettle(down2Y[0]);
    }
    void settle() {
        for (BendF4* v : {&upY[1], &downY[1], &up2Y[1], &down2Y[1]}) bendSettle(*v);
        for (float& o : off)
            if (std::fabs(o) < kTiny) o = 0.f;
    }
    float loudest() const {
        float most = 0.f;
        for (int s = 0; s < 2; ++s)
            most = std::fmax(most, std::fmax(std::fmax(bendLoudest(upY[s]), bendLoudest(downY[s])), std::fmax(bendLoudest(up2Y[s]), bendLoudest(down2Y[s]))));
        for (float o : off) most = std::fmax(most, std::fabs(o));
        return most;
    }
};

class Cross : public Unit {
public:
    Cross() : Unit(kCrossInfo) {}
    void prepare(float sampleRate) override {
        sr_ = sampleRate;
        restAfter_ = static_cast<int>(kRestSeconds * sr_);
        const double per = kGateRate / static_cast<double>(sr_); // the module's samples in one of these
        rise_ = static_cast<float>(1.0 - std::pow(1.0 - kGateRise, per));
        fall_ = static_cast<float>(1.0 - std::pow(1.0 - kGateFall, per));
        centre_ = 1.f - std::exp(-6.2831853f * kDcHz / sr_);
        changed();
        reset();
    }
    void reset() override {
        quietIn_ = 0;
        asleep_ = true;
        clear();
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
            int first;
            float part;
            pairOf(n[kAt], first, part);
            const float p = n[kTimbre], in = n[kIn], out = n[kOut], dt = n[kStepOf], gain = n[kGain];
            // The module's input level, a side: it rises at once and falls slowly. The sound is joined as if at
            // kHeld (into), and given back at its own level (back); under -40 dB it is turned down (the module's
            // gate). Each side its own, so a sound on one side alone leaves the other silent.
            float into[2], back[2];
            for (int s = 0; s < 2; ++s) {
                const float error = x[s] * x[s] - level_[s];
                level_[s] += error * (error > 0.f ? rise_ : fall_);
                const float root = std::sqrt(level_[s]), held = root > kFloor ? root : kFloor;
                const float gate = level_[s] < kGateLevel ? level_[s] * (1.f / kGateLevel) : 1.f;
                into[s] = kHeld / held, back[s] = gate * held / kHeld;
            }
            float c[kTimes];
            for (int k = 0; k < kTimes; ++k) {
                c[k] = kCarrierGain * sineAt(at_);
                at_ += dt;
                if (at_ >= 1.f) at_ -= 1.f;
            }
            float pt[2 * kTimes], m[2 * kTimes], w[2 * kTimes]; // {L, R, L, R...} in time, at four times the rate
            Shaper4::up(x[0], x[1], pt, sides_.upX, sides_.upY, sides_.up2X, sides_.up2Y);
            for (int j = 0; j < 2 * kTimes; ++j) m[j] = clampOne(into[j & 1] * pt[j]);
            const Joining joining = {p, in, out, part, gain};
            (part == 0.f ? kOn[first] : kBetween[first])(m, c, joining, w);
            // The joined one back at the sound's level and on centre: what it holds off centre, from each side's
            // average over the sample. (Followed as given back, so it dies with the sound: followed at the joined
            // level, the tone that BLEND and FOLD make out of nothing kept it from ever coming to rest.)
            for (int j = 0; j < 2 * kTimes; ++j) w[j] *= back[j & 1];
            for (int s = 0; s < 2; ++s) sides_.off[s] += centre_ * (0.25f * (w[s] + w[s + 2] + w[s + 4] + w[s + 6]) - sides_.off[s]);
            for (int j = 0; j < 2 * kTimes; ++j) pt[j] += mix * (w[j] - sides_.off[j & 1] - pt[j]);
            float y[2];
            Shaper4::down(pt, y[0], y[1], sides_.downX, sides_.downY, sides_.down2X, sides_.down2Y);
            sides_.settleFirst();
            if (late != 0.f)
                for (int s = 0; s < 2; ++s) io[s][i] = x[s] + late * (y[s] - x[s]);
            quietIn_ = none ? quietIn_ + 1 : 0;
            if (++tick_ == kTick) endTick();
        }
    }

protected:
    void changed() override {
        pitch_.first.to = static_cast<float>(kLowestKey + noteOf(p_[0]));
        place_.first.to = placeOf(p_[1]);
        timbre_.first.to = p_[2];
        mix_.to = p_[3];
        late_.to = p_[3] > 0.f ? 1.f : 0.f; // at MIX 0 the sound as it came in, not through the four-times rate
    }

private:
    void beginTick() {
        const float k = glideK(kTick, kMixSettle, sr_);
        mix_.begin(kTick, k);
        late_.begin(kTick, k);
        if (!(pitch_.moving() || place_.moving() || timbre_.moving())) return;
        pitch_.tick(glideK(kTick, kPitchSettle, sr_));
        const float g = glideK(kTick, kSettle, sr_);
        for (Gentle* s : {&place_, &timbre_}) s->tick(g);
        shape(shape_.to);
        shape_.aim();
    }
    void endTick() {
        tick_ = 0;
        mix_.done();
        late_.done();
        shape_.land();
        sides_.settle();
        const float loudest = std::fmax(std::fmax(level_[0], level_[1]), sides_.loudest());
        for (float& l : level_)
            if (l < kTiny) l = 0.f;
        if (quietIn_ >= restAfter_ && loudest < kQuiet) { // nothing in for kRestSeconds, and nothing left in it
            clear();
            asleep_ = true;
        }
    }
    void shape(float* to) {
        const float place = place_.now(), p = skewed(timbre_.now(), place);
        to[kStepOf] = hzOf(pitch_.now()) / (sr_ * kTimes);
        to[kAt] = place;
        to[kTimbre] = p;
        blendOf(p, to[kIn], to[kOut]);
        to[kGain] = gainOf(place, timbre_.now());
    }
    void clear() {
        sides_.reset();
        level_[0] = level_[1] = 0.f;
    }
    void wake() {
        asleep_ = false;
        quietIn_ = 0;
        arrive();
    }
    void arrive() {
        pitch_.snap(), place_.snap(), timbre_.snap(), mix_.snap(), late_.snap();
        at_ = kStart;
        shape(shape_.to);
        shape_.snap();
    }

    Sides sides_;
    Slide<kShapes> shape_;
    Gentle pitch_, place_, timbre_;
    Glide mix_, late_;
    float at_ = kStart; // where the tone is in its turn, 0 to 1
    float level_[2] = {}, rise_ = 0.f, fall_ = 0.f, centre_ = 0.f; // level_: a side's, as the module follows it
    int tick_ = 0, quietIn_ = 0, restAfter_ = 1;
    bool asleep_ = true;
};

void reading(int index, float v, const float*, char* out, int size) {
    const std::size_t n = static_cast<std::size_t>(size);
    if (index == 0) {
        const int key = kLowestKey + noteOf(v);
        std::snprintf(out, n, "%s%d", kKeyNames[key % 12], key / 12 - 1);
    } else if (index == 1) {
        const float at = placeOf(v);
        const int from = static_cast<int>(at), part = static_cast<int>(std::round((at - static_cast<float>(from)) * 100.f));
        if (from >= kAlgorithms - 1 || part == 0) std::snprintf(out, n, "%s", kAlgorithmNames[from > kAlgorithms - 1 ? kAlgorithms - 1 : from]);
        else if (part == 100) std::snprintf(out, n, "%s", kAlgorithmNames[from + 1]);
        else std::snprintf(out, n, "%c-%c %d%%", kAlgorithmNames[from][0], kAlgorithmNames[from + 1][0], part);
    } else {
        readPercent(v, out, size);
    }
}

Effect* create() { return new Cross; }

} // namespace

const EffectInfo kCrossInfo = {
    "CROSS", 4, {"PITCH", "ALGORITHM", "TIMBRE", "MIX"}, {24.5f / 49.f, 0.4f, 0.5f, 1.f}, // C4, DIODE, half, all of it
    "cross", EffectFamily::Crush, {kNotes, 0, 0, 0}, reading, create,
    "a tone tangled into the sound",
};

} // namespace fx

float crossJoined(const float* settings, float sound, float tone) {
    const float place = fx::placeOf(settings[1]), p = fx::skewed(settings[2], place);
    int first;
    float part, in, out;
    fx::pairOf(place, first, part);
    fx::blendOf(p, in, out);
    const float m = fx::clampOne(sound), c = fx::kCarrierGain * tone;
    const float a = fx::joined(first, m, c, p, in, out), b = fx::joined(first + 1, m, c, p, in, out);
    return fx::clampOne(fx::gainOf(place, settings[2]) * (a + (b - a) * part));
}

} // namespace apotheca
