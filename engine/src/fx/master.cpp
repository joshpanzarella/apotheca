// MASTER: a glue compressor into a limiter, in ONE slot, a TYPE of LEVEL (owner, 2026-12-02: "master comp would be
// cool, but would be nice to turn either side on or off"). Made for the master; as good on a track (which it puts
// 3 ms behind the others, as LIMITER does).
//
//   GLUE     how much the compressor holds the whole together: OFF, then 5% (a gentle 1.1:1 from -5 dB) up to 100%
//            (4:1 from -24 dB). Threshold and ratio move together on one curve. OFF is the compressor out, to the bit
//   PUNCH    how long the compressor lets a hit through before it acts (its attack): 0.3 ms (it catches every hit)
//            to 30 ms (the front of each hit gets through: punchier). It lets go by itself (below)
//   LOUD     how hard the limiter is pushed: 0 to +12 dB (each D-pad push half a dB). The only setting meant to make
//            it louder. With CEILING OFF it does nothing (it is the limiter's)
//   CEILING  the top: OFF, -3, -2, -1, -0.5 or -0.3 dB (a choice). Nothing comes out over it, to the sample. OFF is
//            the limiter out, to the bit
//
// No MIX: the sound is always EXACTLY 3 ms late (kLookSeconds, as LIMITER), whichever side is on, so turning a side
// on or off never moves the timing. With GLUE and CEILING both OFF it comes out as it went in, to the bit, 3 ms later.
//
// THE COMPRESSOR SIDE. The level is read as COMP reads it (the louder of left and right, the bottom under 60 Hz taken
// out first, so a kick does not pump the whole mix), in dB, over a 10 dB knee. It reads the sound as it comes IN and
// turns down what goes OUT 3 ms later: the limiter's look ahead is the compressor's too, so at a short PUNCH a hit is
// caught before it plays, never after (no overshoot for the limiter to clip). A top's turn-down is held 15 ms before
// it falls (COMP's hold, longer: a low note down to 33 Hz is not let go between its tops, so it is not bent). Then two followers, the
// larger of which is the turn-down: a FAST one (it eases in at PUNCH and lets go in 60 ms) follows the hits, and a
// SLOW one (in over 1.5 s, out over a second) follows held loudness. So a lone hit is let go quickly, and a loud
// passage is held steady without pumping: the release follows the music ("auto release").
//
// LEVEL MATCHED. The compressor makes up what it takes: how loud the sound is going into it against coming out of it,
// each over about a second and a half (only while there is sound: a rest is not quiet music), and its make-up glides
// toward the difference (at most 12 dB). So turning GLUE up makes the sound held together, not louder; LOUD is what
// makes it louder. The make-up goes in at the front, with LOUD, so the limiter sees it.
//
// THE LIMITER SIDE is LIMITER's TopTurn (top.hpp): the need held 10 ms after a peak, let go in 100 ms, smoothed along
// an S over the 3 ms ahead, and a last clip at the ceiling for a rounding. Its need for a sample is worked out as it
// comes in, against the least the compressor can be turning it down by when it goes out (its followers let go at most
// so fast: `surely`), so the limiter never counts on a turn-down that is not there. While the compressor is letting go
// the limiter turns down a hair more than it must (under 0.3 dB, only then), never less.
//
// topsOut() is true only while the limiter side is on (and has been for the 3 ms the sound takes to come through):
// last on the master, the engine then puts no soft ceiling after it.
//
// meter() is how many dB the compressor is turning down, secondMeter() the limiter's (Engine::effectMeter): the FX
// screen's heading reads both (GLUE 3 DB  LIMIT 1 DB), GLUE's box the first, LOUD's the second.
//
// Every setting glides on the TICK (svf.hpp), counted from the effect's start, so the sound is the same to the bit
// however it is cut into blocks. Asleep once nothing has come in for the 3 ms and both sides have let go: what it
// holds is then a fresh one's (but the make-up, which a rest leaves where it was), so waking is exact.

#include "glide.hpp"
#include "svf.hpp"
#include "top.hpp"
#include "unit.hpp"

namespace apotheca {
namespace fx {

namespace {

constexpr float kLookSeconds = 0.003f;
constexpr float kCompHoldSeconds = 0.015f; // COMP holds 12 ms; the master 15, so a 33 Hz note (C1) is held too
constexpr float kLimitHoldSeconds = 0.010f; // as LIMITER's
constexpr float kLimitRelease = 0.1f;      // seconds
constexpr float kFastRelease = 0.06f, kSlowAttack = 1.5f, kSlowRelease = 1.f; // seconds
constexpr float kFollowLeastDb = 0.5f;     // dB: the followers let go their last half dB in at most one release
constexpr float kKnee = 10.f;              // dB, centred on the threshold
constexpr float kIgnoreBelow = 60.f;       // Hz
constexpr float kLoudSeconds = 1.5f;       // how long the make-up's loudness is read over
constexpr float kMatchSeconds = 1.f;       // how long the make-up takes to get most of the way
constexpr float kMaxMakeUp = 12.f;         // dB
constexpr float kMatchLeast = 1.f;         // dB a second: the make-up's least speed, so it lands
constexpr float kHeard = 1e-8f;            // a loudness (a mean square) under this (-80 dB) says nothing
constexpr int kRing = 1024;                // room for 3 ms at up to 340 kHz; a power of two
constexpr int kHoldRing = 4096;
constexpr float kDbPerLog = 8.6858896f;    // 20 / ln(10)
constexpr float kSettle = 0.02f;           // seconds for a turned setting to get most of the way
constexpr float kLeastDb = 0.01f;          // dB: the last stretch of letting go takes at most one release
constexpr float kNoTop = 1e30f;            // a sample put in while the limiter was off: nothing to clip it to
constexpr int kCeilings = 6;
constexpr float kCeilingDb[kCeilings] = {0.f, -3.f, -2.f, -1.f, -0.5f, -0.3f}; // the first is OFF

bool glueOff(float v) { return clamp01(v) < 0.005f; } // reads OFF (0%)
float glueThresholdDb(float v) { return -4.f - 20.f * clamp01(v); }
float glueSlope(float v) { return 0.75f * std::pow(clamp01(v), 0.6f); } // 1 - 1 / ratio: 0 (nothing) to 0.75 (4:1)
float punchMs(float v) { return 0.3f * std::pow(100.f, clamp01(v)); }
float loudDb(float v) { return 12.f * clamp01(v); }
int ceilingOf(float v) {
    const int i = static_cast<int>(clamp01(v) * kCeilings);
    return i >= kCeilings ? kCeilings - 1 : i;
}
float perSample(float seconds, float sr) { return std::exp(-1.f / (seconds * sr)); }

class Master : public Unit {
public:
    Master() : Unit(kMasterInfo) {}
    void prepare(float sampleRate) override {
        sr_ = sampleRate;
        look_ = static_cast<int>(std::round(kLookSeconds * sr_));
        if (look_ < 2) look_ = 2;
        if (look_ > kRing - 2) look_ = kRing - 2;
        turn_.setup(look_, static_cast<int>(std::round(kLimitHoldSeconds * sr_)));
        const float limitSamples = kLimitRelease * sr_;
        turn_.speed(std::exp(-1.f / limitSamples), kLeastDb / limitSamples);
        holdFor_ = static_cast<int>(std::round(kCompHoldSeconds * sr_));
        fastRelease_ = perSample(kFastRelease, sr_), fastLeast_ = kFollowLeastDb / (kFastRelease * sr_);
        slowRelease_ = perSample(kSlowRelease, sr_), slowLeast_ = kFollowLeastDb / (kSlowRelease * sr_);
        slowAttack_ = perSample(kSlowAttack, sr_);
        // What each follower has surely kept, the look ahead from now: let go every sample of it, at most.
        const float n = static_cast<float>(look_);
        fastKept_ = std::pow(fastRelease_, n), fastGone_ = n * fastLeast_;
        slowKept_ = std::pow(slowRelease_, n), slowGone_ = n * slowLeast_;
        loudK_ = 1.f - perSample(kLoudSeconds, sr_);
        matchK_ = glideK(kTick, kMatchSeconds, sr_);
        const float g = std::tan(3.14159265f * kIgnoreBelow / sr_);
        a1_ = 1.f / (1.f + g * (g + 1.41421356f));
        a2_ = g * a1_;
        a3_ = g * a2_;
        changed();
        reset();
    }
    void reset() override {
        quietIn_ = 0;
        asleep_ = true;
        clear();
        loudIn_ = loudOut_ = 0.f;
        makeUpDb_ = makeUpWant_ = 0.f, makeUp_.to = 1.f, makeUp_.snap();
        arrive();
        meter_ = meterLimit_ = 0.f;
    }
    bool asleep() const override { return asleep_; }
    void restFor(int frames) override {
        if (frames <= 0) return;
        tick_ = (tick_ + frames) % kTick;
        meter_ = meterLimit_ = 0.f;
    }
    void process(float* left, float* right, int frames) override {
        if (frames <= 0) return;
        soundOnly(left, right, frames);
        float most = 0.f, mostLimit = 0.f;
        for (int i = 0; i < frames; ++i) {
            const float x0 = heardIn(left[i]), x1 = heardIn(right[i]);
            const bool none = x0 == 0.f && x1 == 0.f;
            if (asleep_) {
                if (none) {
                    tick_ = (tick_ + 1) % kTick;
                    continue;
                }
                wake();
            }
            if (tick_ == 0) beginTick();
            // THE COMPRESSOR, reading the sound as it comes in.
            if (glueOn_ || peak_ > 0.f || fast_ > 0.f || slow_ > 0.f) compress(x0, x1);
            const float down = fast_ > slow_ ? fast_ : slow_;
            most = down > most ? down : most;
            // The make-up and LOUD go in at the front.
            const float in = makeUp_.next() * loud_.next();
            const float s0 = x0 * in, s1 = x1 * in;
            const int at = at_, out = (at_ - look_) & (kRing - 1);
            line_[0][at] = s0, line_[1][at] = s1;
            // THE LIMITER: what this sample needs, against the least the compressor will be turning it down by.
            float turn = 0.f;
            if (limitOn_) {
                const float ceiling = ceiling_.next();
                top_[at] = ceiling;
                const float peak = std::fmax(std::fabs(s0), std::fabs(s1));
                float need = 0.f;
                if (peak > ceiling) {
                    const float fast = fast_ * fastKept_ - fastGone_, slow = slow_ * slowKept_ - slowGone_;
                    const float surely = fast > slow ? fast : slow; // (under 0: none)
                    need = kDbPerLog * std::log(peak / ceiling) - (surely > 0.f ? surely : 0.f);
                    if (need < 0.f) need = 0.f;
                }
                turn = turn_.step(need);
            } else {
                top_[at] = kNoTop;
                if (!turn_.still()) turn = turn_.step(0.f);
            }
            mostLimit = turn > mostLimit ? turn : mostLimit;
            // Out: the sound 3 ms ago, turned down by both.
            const float l = line_[0][out], r = line_[1][out];
            const float both = down + turn; // (one exp for the two: their turn-downs add in dB)
            const float g = both > 0.f ? std::exp(both * (-1.f / kDbPerLog)) : 1.f;
            float y0 = l * g, y1 = r * g;
            const float top = top_[out];
            if (std::fabs(y0) > top) y0 = std::copysign(top, y0);
            if (std::fabs(y1) > top) y1 = std::copysign(top, y1);
            left[i] = y0, right[i] = y1;
            // How loud into the compressor and out of it, while there is sound (the make-up's reading).
            const float e = l * l + r * r;
            if (glueOn_ && e > 0.f) {
                loudIn_ += loudK_ * (e - loudIn_);
                loudOut_ += loudK_ * (e * squared_ - loudOut_); // (the compressor's gain squared as of the tick: a reading over 1.5 s)
            }
            at_ = (at_ + 1) & (kRing - 1);
            quietIn_ = none ? quietIn_ + 1 : 0;
            if (onFor_ <= look_) ++onFor_;
            if (++tick_ == kTick) endTick();
        }
        meter_ = most;
        meterLimit_ = mostLimit;
    }
    float meter() const override { return meter_; }
    float secondMeter() const override { return meterLimit_; }
    // Nothing over the CEILING, at most -0.3 dB: true while the limiter side is on, and once the sound put in before
    // it came on has gone out. (A CEILING turned OFF says false at once: the engine asks before the block.)
    bool topsOut() const override { return limitOn_ && onFor_ > look_ && ceilingOf(p_[3]) > 0; }

protected:
    void changed() override {
        glueSet_ = p_[0];
        punchSet_ = p_[1];
        loudSet_ = std::exp(loudDb(p_[2]) / kDbPerLog);
        const int c = ceilingOf(p_[3]);
        ceilingSet_ = c > 0 ? std::exp(kCeilingDb[c] / kDbPerLog) : 0.f;
    }

private:
    // One sample of the compressor: the level, what it wants, the hold, the two followers.
    void compress(float x0, float x1) {
        const float l = std::fabs(above(x0, hp_[0])), r = std::fabs(above(x1, hp_[1]));
        const float level = l > r ? l : r;
        float want = 0.f;
        if (glueOn_ && level > kneeFloor_) {
            const float over = kDbPerLog * std::log(level) - threshold_ + 0.5f * kKnee;
            want = over >= kKnee ? slope_ * (over - 0.5f * kKnee) : slope_ * over * over / (2.f * kKnee);
        }
        if (want >= peak_) peak_ = want, holding_ = holdFor_;
        else if (holding_ > 0) --holding_;
        else peak_ = want;
        if (peak_ > fast_) {
            fast_ = peak_ + attack_ * (fast_ - peak_);
        } else {
            const float fallen = fast_ * fastRelease_ - fastLeast_;
            fast_ = fallen > peak_ ? fallen : peak_;
        }
        if (peak_ > slow_) {
            slow_ = peak_ + slowAttack_ * (slow_ - peak_);
        } else {
            const float fallen = slow_ * slowRelease_ - slowLeast_;
            slow_ = fallen > peak_ ? fallen : peak_;
        }
        if (fast_ < 1e-6f && slow_ < 1e-6f && peak_ == 0.f) fast_ = slow_ = 0.f; // let go entirely
    }
    // The level's high-pass: what is left of `in` with the bottom taken out (COMP's).
    float above(float in, float* s) const {
        const float v3 = in - s[1];
        const float v1 = a1_ * s[0] + a2_ * v3;
        const float v2 = s[1] + a2_ * s[0] + a3_ * v3;
        s[0] = 2.f * v1 - s[0];
        s[1] = 2.f * v2 - s[1];
        return in - 1.41421356f * v1 - v2;
    }
    void beginTick() {
        const float k = glideK(kTick, kSettle, sr_);
        glue_.to = glueSet_, punch_.to = punchSet_;
        glue_.begin(kTick, k), glue_.done();
        punch_.begin(kTick, k), punch_.done();
        shape();
        // The make-up: toward what the loudness in and out say, while there is any; gliding, and landing.
        float want = makeUpWant_;
        if (!glueOn_) want = 0.f;
        else if (loudIn_ > kHeard && loudOut_ > 0.f) want = 4.3429448f * std::log(loudIn_ / loudOut_);
        makeUpWant_ = want = want < 0.f ? 0.f : (want > kMaxMakeUp ? kMaxMakeUp : want);
        const float left = want - makeUpDb_, least = kMatchLeast * kTick / sr_; // (it moves at least so fast: it lands)
        float move = matchK_ * left;
        if (std::fabs(move) < least) move = left < 0.f ? -least : least;
        makeUpDb_ = std::fabs(move) >= std::fabs(left) ? want : makeUpDb_ + move;
        makeUp_.to = makeUpDb_ == 0.f ? 1.f : std::exp(makeUpDb_ / kDbPerLog);
        makeUp_.begin(kTick, 1.f); // (a straight line to it over the tick)
        const float down = fast_ > slow_ ? fast_ : slow_;
        squared_ = down > 0.f ? std::exp(down * (-2.f / kDbPerLog)) : 1.f;
        // The limiter side on or off.
        const bool on = ceilingSet_ > 0.f;
        if (on && !limitOn_) ceiling_.to = ceilingSet_, ceiling_.snap(), onFor_ = 0;
        limitOn_ = on;
        loud_.to = on ? loudSet_ : 1.f;
        loud_.begin(kTick, k);
        if (on) ceiling_.to = ceilingSet_, ceiling_.begin(kTick, k);
    }
    // What the compressor does, from GLUE and PUNCH as they are now. GLUE OFF is the compressor out: nothing wanted
    // from then on (what it was turning down lets go as it would), the make-up back to nothing.
    void shape() {
        glueOn_ = !glueOff(glueSet_);
        threshold_ = glueThresholdDb(glue_.now);
        slope_ = glueSlope(glue_.now);
        kneeFloor_ = std::exp((threshold_ - 0.5f * kKnee) / kDbPerLog); // under this level nothing is wanted
        attack_ = perSample(punchMs(punch_.now) * 0.001f, sr_);
    }
    void endTick() {
        tick_ = 0;
        makeUp_.done();
        loud_.done();
        if (limitOn_) ceiling_.done();
        const bool resting = !glueOn_ && peak_ == 0.f && fast_ == 0.f && slow_ == 0.f; // (compress() is not called)
        for (auto& side : hp_)
            for (float& s : side)
                if (resting || std::fabs(s) < 1e-20f) s = 0.f;
        // Asleep once nothing has come in for the look ahead (the line holds silence), both sides have let go and
        // nothing glides: everything it holds is then a fresh one's (the make-up apart: a rest keeps it).
        if (quietIn_ > look_ && turn_.still() && peak_ == 0.f && fast_ == 0.f && slow_ == 0.f && hp_[0][0] == 0.f && hp_[0][1] == 0.f &&
            hp_[1][0] == 0.f && hp_[1][1] == 0.f && makeUpDb_ == makeUpWant_ && !loud_.moving() && (!limitOn_ || !ceiling_.moving()) &&
            !glue_.moving() && !punch_.moving()) {
            clear();
            asleep_ = true;
        }
    }
    void clear() {
        for (int c = 0; c < 2; ++c)
            for (float& v : line_[c]) v = 0.f;
        for (float& v : top_) v = kNoTop;
        for (auto& side : hp_) side[0] = side[1] = 0.f;
        turn_.clear(), at_ = 0;
        peak_ = fast_ = slow_ = 0.f, holding_ = holdFor_, squared_ = 1.f;
    }
    void wake() {
        asleep_ = false;
        quietIn_ = 0;
        arrive();
    }
    // Settings there at once: before the first sound, and on waking.
    void arrive() {
        glue_.to = glueSet_, punch_.to = punchSet_, ceiling_.to = ceilingSet_ > 0.f ? ceilingSet_ : 1.f;
        glue_.snap(), punch_.snap(), ceiling_.snap();
        limitOn_ = ceilingSet_ > 0.f, onFor_ = look_ + 1; // (the line is silence)
        loud_.to = limitOn_ ? loudSet_ : 1.f;
        loud_.snap();
        makeUp_.snap();
        shape();
    }

    float line_[2][kRing] = {}, top_[kRing] = {};
    TopTurn<kRing, kHoldRing> turn_;
    float hp_[2][2] = {};
    int at_ = 0, look_ = 144, holdFor_ = 576, holding_ = 576, tick_ = 0, quietIn_ = 0, onFor_ = 145;
    float peak_ = 0.f, fast_ = 0.f, slow_ = 0.f;
    float threshold_ = -10.f, slope_ = 0.f, kneeFloor_ = 1.f, attack_ = 0.f;
    float fastRelease_ = 0.f, fastLeast_ = 0.f, slowRelease_ = 0.f, slowLeast_ = 0.f, slowAttack_ = 0.f;
    float fastKept_ = 1.f, fastGone_ = 0.f, slowKept_ = 1.f, slowGone_ = 0.f;
    float a1_ = 0.f, a2_ = 0.f, a3_ = 0.f;
    float loudIn_ = 0.f, loudOut_ = 0.f, loudK_ = 0.f, matchK_ = 0.f, makeUpDb_ = 0.f, makeUpWant_ = 0.f;
    float meter_ = 0.f, meterLimit_ = 0.f, squared_ = 1.f;
    float glueSet_ = 0.f, punchSet_ = 0.f, loudSet_ = 1.f, ceilingSet_ = 0.f;
    Glide glue_, punch_, loud_, ceiling_, makeUp_;
    bool asleep_ = true, glueOn_ = false, limitOn_ = false;
};

void reading(int index, float v, const float* all, char* out, int size) {
    const std::size_t n = static_cast<std::size_t>(size);
    if (index == 0) {
        if (glueOff(v)) std::snprintf(out, n, "OFF");
        else readPercent(v, out, size);
    } else if (index == 1) {
        const float ms = punchMs(v);
        if (ms < 9.95f) std::snprintf(out, n, "%.1f MS", static_cast<double>(ms));
        else std::snprintf(out, n, "%d MS", static_cast<int>(std::round(ms)));
    } else if (index == 2) {
        if (all && ceilingOf(all[3]) == 0) {
            std::snprintf(out, n, "OFF"); // (the limiter's: nothing with CEILING OFF)
            return;
        }
        const float db = std::round(loudDb(v) * 2.f) / 2.f;
        if (db == 0.f) std::snprintf(out, n, "0 DB");
        else if (db == std::round(db)) std::snprintf(out, n, "+%d DB", static_cast<int>(db));
        else std::snprintf(out, n, "+%.1f DB", static_cast<double>(db));
    } else {
        const int c = ceilingOf(v);
        if (c == 0) std::snprintf(out, n, "OFF");
        else if (kCeilingDb[c] == std::round(kCeilingDb[c])) std::snprintf(out, n, "%d DB", static_cast<int>(kCeilingDb[c]));
        else std::snprintf(out, n, "%.1f DB", static_cast<double>(kCeilingDb[c]));
    }
}

Effect* create() { return new Master; }

} // namespace

const EffectInfo kMasterInfo = {
    "MASTER", 4, {"GLUE", "PUNCH", "LOUD", "CEILING"}, {0.3f, 0.5f, 0.25f, 3.5f / 6.f}, // 30%, 3.0 MS, +3 DB, -1 DB
    "mastercomp", EffectFamily::Level, {0, 0, 0, kCeilings}, reading, create, "glue and a top",
    nullptr, nullptr, {0, 0, 24, 0}, // (LOUD: half a dB a push)
};

} // namespace fx

void masterShape(const float* settings, float* thresholdDb, float* ratio, float* loudDbOut, float* ceilingDbOut) {
    const float glue = settings ? settings[0] : 0.f, loud = settings ? settings[2] : 0.f, ceiling = settings ? settings[3] : 0.f;
    const int c = fx::ceilingOf(ceiling);
    if (thresholdDb) *thresholdDb = fx::glueThresholdDb(glue);
    if (ratio) *ratio = fx::glueOff(glue) ? 1.f : 1.f / (1.f - fx::glueSlope(glue));
    if (loudDbOut) *loudDbOut = c > 0 ? fx::loudDb(loud) : 0.f;
    if (ceilingDbOut) *ceilingDbOut = c > 0 ? fx::kCeilingDb[c] : 1.f;
}

} // namespace apotheca
