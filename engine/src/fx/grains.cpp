// GRAIN: a TYPE of DELAY. The last second of the sound, cut into short
// pieces (grains) that are played back at random times, from random places,
// higher or lower, each one faded in and out: a cloud of what was just played.
// After the granular processors of the MIT eurorack modules (their newer
// one's grain, envelope and timing; the older one's reach of about a second).
//
//   SIZE     how long a grain is: 7.8 ms to 4 s. The left third plays them
//            BACKWARDS, longest at the far left and shortest at a third; from
//            a third on they play forwards, shortest to longest (the module's
//            own knob: "REV 120 MS" reads a backwards one)
//   PITCH    how much higher or lower each grain plays: 49 choices, -24 to
//            +24 semitones (a grain played higher is read faster)
//   DENSITY  how many grains a second, on average: 0.36 to 74, at random
//            times (the module's random side). Held so that no more than 10
//            sound at once on average: long grains come less often (2.48 s
//            grains 4 a second at the most), and it reads what comes
//   MIX      how loud the grains are beside the sound (which stays as it is)
//
// THE MODULE'S, SUM FOR SUM (testGrains writes each again from the module's
// code and holds GRAIN's to it): a grain's length from SIZE (its curve, the
// backwards third, 4 s at the most); the gaps between grains (each the mean
// gap times a roll's -1 / log(1 - x), x from 0.1 to 1); a grain's envelope (its
// SHAPE knob at two thirds, "bell": an S-curve up over half the grain and down
// over the other half, at least 0.5 ms up and 10 ms down); its loudness (one
// over the square root of the grains then sounding, itself counted) and its
// place left to right (the wider the more grains sound, a pan that keeps both
// sides of a stereo sound); how a grain reads the line (Hermite between
// samples, a grain started between two samples starts that far along, it is
// kept clear of the sound coming in and stops if it would cross it, and it
// fades out over the 256 samples next to it); and a grain about to be taken
// for a new one faded out first.
//
// THE HOUSE'S OWN (not the module's): there is no TIME. Each grain starts from
// a random place in the last second (the older module's whole memory, as if
// its POSITION were turned at random each grain), so the cloud is always of
// what was just played. No FEEDBACK, no reverb, no freezing. 16 grains at
// most (the module has 32): when all 16 sound, the one with least left fades
// out at once, over 5 ms or by when the next is due (the module guesses from
// the last gap; here the pulse train says), and the next takes its place. So
// that is rare, DENSITY is held to 10 grains sounding on average (its rate at
// most 10 over a grain's length): taken all the time, thick long grains were
// each cut early in its rise, and DENSITY full with 2.48 s grains came out
// 29 dB down. The dice are rolls for each
// grain's number since the sound woke it (never a generator walked), mixed
// with a bounce's TAKE (takeSeed): the same sound after a rest gets the same
// grains, in take 0 as live, and another take other grains.
//
// SIZE and PITCH are taken as each grain starts (a grain is its own fade, so
// they need no glide); DENSITY sets off gently on the TICK and slides, and so
// does MIX.
//
// It holds four seconds and nothing goes round, so its tail always ends: once
// nothing has come in for as long as it holds, every grain reads exact zeros
// and it sleeps. What wakes it starts the dice from the first grain again.
//
// ON A BUS: only the grains, MIX their level (Unit's `bus_`).

#include <cmath>
#include <cstdint>
#include <vector>

#include "apotheca/chord_rule.hpp"
#include "apotheca/hermite.hpp"
#include "glide.hpp"
#include "mod.hpp"

namespace apotheca {
namespace fx {

namespace {

constexpr int kSemis = 49;                   // PITCH's choices: -24 to +24
constexpr int kMostGrains = 16;              // grains sounding at once
constexpr float kMostSeconds = 4.f;          // the longest grain (the module's max_grain_duration)
constexpr float kLineSeconds = 4.f;          // what it holds (the module's line at its best quality, 192000 at 48 kHz)
constexpr float kReachSeconds = 1.f;         // how far back a grain may start
constexpr int kSafety = 256;                 // the module's head_crossing_safety_zone
constexpr float kMostHz = 130.81278f;        // the module's kMaxGrainFrequency (its random side runs at half)
constexpr float kStealSeconds = 0.005f;      // the module's kInstantCrossfadeTime
constexpr float kLeastUp = 0.0005f, kLeastDown = 0.010f; // the module's envelope's min_attack and min_release
// (kLeastUp never acts here: the shortest grain, 7.8 ms, rises over 3.9 ms. Kept as the module's.)
constexpr float kSettle = 0.012f;
constexpr float kMeanSounding = 10.f;        // DENSITY is held so that no more grains than this sound at once on average
constexpr int kChunk = 64;                   // samples worked at once (the grains are added from one start to the next)
// What each roll is for.
constexpr std::uint32_t kGapDice = 0x6a17u, kPlaceDice = 0x6a18u, kPanDice = 0x6a19u, kSpreadDice = 0x6a1au;

int semisOf(float v) {
    const int i = static_cast<int>(clamp01(v) * kSemis);
    return (i >= kSemis ? kSemis - 1 : i) - 24;
}
bool backwardsOf(float size) { return clamp01(size) < 0.3333333f; }
// The module's ComputeGrainDuration, as a share of the longest.
float lengthShare(float size) {
    const float d = clamp01(size);
    const bool reverse = d < 0.3333333f;
    const float clamped = reverse ? d * 3.f * (2.f - d * 3.f) : 1.f - 1.5f * (d - 0.3333333f);
    const float shortness = std::fmin(1.f, 1.025f * clamped);
    return std::exp2(shortness * -108.f / 12.f);
}
// The rate before the dice, a share of a sample (`perSecond`: the sample rate; 1 for hertz): the module's random
// side (its DENSITY from 0.52 to 1) over the whole setting, its sum in its own order.
float rateOf(float density, float perSecond) {
    const float d = 0.52f + 0.48f * clamp01(density);
    return 0.5f * (kMostHz / perSecond) * std::exp2(-(1.f - d) * 192.f / 12.f);
}
// The module's LogOneMinusX, and the gap's multiplier from a roll (0 to 1).
float logOneMinus(float x) { return -x * (1.f + x * (0.5f + x * (0.3333f + x * 0.25f))); }
float gapRatio(float roll) { return -1.f / logOneMinus(0.1f + 0.9f * roll); }
float smoothStep(float x) { return x * x * (3.f - 2.f * x); }
// The mean of a gap's 1 / multiplier, x even from 0.1 to 1 (worked out from logOneMinus's four terms): grains come
// 1 / 0.883129 = 1.132 times as often as the rate before the dice. DENSITY reads what comes.
constexpr float kMeanGap = 0.883129f;
// The rate a SIZE holds DENSITY to (a share of a sample, as rateOf): on average kMeanSounding grains at once.
float heldTo(float size, float perSecond) { return kMeanSounding * kMeanGap / (lengthShare(size) * kMostSeconds * perSecond); }

class Grains : public Unit {
public:
    Grains() : Unit(kGrainsInfo) {}
    void prepare(float sampleRate) override {
        sr_ = sampleRate;
        most_ = static_cast<int>(std::lround(kLineSeconds * sampleRate));
        int ring = 1;
        while (ring < most_ + 8) ring <<= 1;
        mask_ = ring - 1;
        for (auto& l : line_) l.assign(static_cast<std::size_t>(ring), 0.f);
        restAfter_ = most_ + 8;
        reach_ = kReachSeconds * sampleRate;
        steal_ = static_cast<int>(sampleRate * kStealSeconds);
        leastUp_ = kLeastUp * sampleRate;
        leastDown_ = kLeastDown * sampleRate;
        changed();
        reset();
    }
    void reset() override {
        for (auto& l : line_) l.assign(l.size(), 0.f);
        asleep_ = true;
        quietIn_ = 0;
        arrive();
    }
    void setTake(std::uint32_t take) override { take_ = take; }
    bool asleep() const override { return asleep_; }
    void restFor(int frames) override {
        if (line_[0].empty() || frames <= 0) return;
        tick_ = (tick_ + frames) % kTick;
    }
    void process(float* left, float* right, int frames) override {
        if (line_[0].empty() || frames <= 0) return;
        soundOnly(left, right, frames);
        for (int done = 0; done < frames; done += kChunk) {
            const int n = frames - done < kChunk ? frames - done : kChunk;
            chunk(left + done, right + done, n);
        }
    }

protected:
    void changed() override {
        density_.first.to = p_[2];
        mix_.first.to = p_[3];
    }

private:
    enum { kMixAt, kShapes };
    enum Stage { kUp, kHeld, kDown, kOver };
    struct Grain {
        double delay = 0.0; // how far back it reads, in samples
        double speed = 1.0; // how fast it reads (minus: backwards)
        float gain[2][2] = {}; // [to][from]
        float phase = 0.f, step[4] = {0.f, 0.f, 0.f, 0.f};
        float steal = 1.f, stealStep = 0.f;
        int stage = kOver, left = 0;
        bool on = false;
    };

    void chunk(float* left, float* right, int n) {
        float wet[2][kChunk] = {};
        float mixAt[kChunk];
        int headAt[kChunk];
        int from = 0; // the grains have been added up to here
        float* const lineL = line_[0].data();
        float* const lineR = line_[1].data();
        for (int i = 0; i < n; ++i) {
            const float inL = heardIn(left[i]), inR = heardIn(right[i]);
            const bool none = inL == 0.f && inR == 0.f;
            mixAt[i] = 0.f;
            headAt[i] = head_;
            if (asleep_) {
                if (none) {
                    tick_ = (tick_ + 1) % kTick;
                    from = i + 1;
                    continue;
                }
                wake();
            }
            if (tick_ == 0) beginTick();
            shape_.next();
            mixAt[i] = shape_.now[kMixAt];
            head_ = (head_ + 1) & mask_;
            headAt[i] = head_;
            lineL[head_] = inL, lineR[head_] = inR;
            // The module's pulse train, its random side: a grain each time the phase passes 1.
            float f = rate_ * ratio_;
            f = f < 0.000001f ? 0.000001f : (f > 0.25f ? 0.25f : f); // (the module's; neither end acts here: 3.6e-6 to 0.015)
            phase_ += f;
            if (phase_ >= 1.f) {
                phase_ -= 1.f;
                const float t = phase_ / f;
                ratio_ = gapRatio(roll(count_, kGapDice));
                add(wet, headAt, from, i);
                from = i;
                start(t);
            }
            quietIn_ = none ? quietIn_ + 1 : 0;
            if (++tick_ == kTick) {
                tick_ = 0;
                shape_.land();
                if (quietIn_ >= restAfter_) { // every grain reads exact zeros: nothing came in for all it holds
                    add(wet, headAt, from, i + 1);
                    from = i + 1;
                    asleep_ = true;
                    for (Grain& g : grains_) g.on = false;
                }
            }
        }
        add(wet, headAt, from, n);
        if (bus_) {
            for (int i = 0; i < n; ++i) left[i] = mixAt[i] * wet[0][i], right[i] = mixAt[i] * wet[1][i];
        } else {
            for (int i = 0; i < n; ++i)
                if (mixAt[i] != 0.f) left[i] += mixAt[i] * wet[0][i], right[i] += mixAt[i] * wet[1][i];
        }
    }

    // Every grain sounding, added in from `a` to `b` (the module's DelayGrain::Render, HEAD_CROSSING_POLICY_STOP
    // with its fade near the head).
    void add(float (*wet)[kChunk], const int* headAt, int a, int b) {
        if (a >= b) return;
        const float* const lineL = line_[0].data();
        const float* const lineR = line_[1].data();
        const double tail = static_cast<double>(most_);
        for (Grain& g : grains_) {
            if (!g.on) continue;
            for (int i = a; i < b; ++i) {
                g.delay += 1.0 - g.speed;
                if (g.delay < 0.0 || g.delay >= tail) {
                    g.delay = 0.0;
                    g.stage = kOver;
                }
                const double d = std::fabs(g.delay >= tail / 2 ? g.delay - tail : g.delay);
                const float ramp = d < kSafety ? static_cast<float>(d / kSafety) : 1.f;
                const int whole = static_cast<int>(g.delay);
                const float part = static_cast<float>(g.delay - whole);
                // Newer to older: the sample after (never past the newest), the two either side, the one before.
                const int h = headAt[i];
                const int at0 = (h - whole) & mask_, at1 = (h - whole - 1) & mask_, at2 = (h - whole - 2) & mask_;
                const int atm = whole > 0 ? (h - whole + 1) & mask_ : at0;
                float l = hermite(lineL[atm], lineL[at0], lineL[at1], lineL[at2], part);
                float r = hermite(lineR[atm], lineR[at0], lineR[at1], lineR[at2], part);
                const float e = envelope(g) * (ramp < 1.f ? smoothStep(ramp) : 1.f) * stealing(g);
                l *= e, r *= e;
                wet[0][i] += l * g.gain[0][0] + r * g.gain[0][1];
                wet[1][i] += l * g.gain[1][0] + r * g.gain[1][1];
                --g.left;
                if (g.stage == kOver || g.steal <= 0.f) {
                    g.on = false;
                    g.left = 0;
                    break;
                }
            }
        }
    }

    // The module's GrainEnvelope::Render, its SHAPE at the bell (smoothness 1: an S-curve up and down).
    static float envelope(Grain& g) {
        if (g.stage == kOver) return 0.f;
        float v = 1.f;
        if (g.stage != kHeld) v = smoothStep(g.stage == kUp ? g.phase : 1.f - g.phase);
        g.phase += g.step[g.stage];
        wrap(g);
        return v;
    }
    static void wrap(Grain& g) {
        if (g.phase >= 1.f) {
            const float t = (g.phase - 1.f) / g.step[g.stage];
            ++g.stage;
            g.phase = t * g.step[g.stage];
        }
    }
    // The module's VoiceStealingEnvelope.
    static float stealing(Grain& g) {
        g.steal -= g.stealStep;
        return g.steal > 0.f ? g.steal : 0.f;
    }
    static void fadeOut(Grain& g, int frames) {
        if (g.left > frames) {
            g.stealStep = 1.f / static_cast<float>(frames);
            g.left = static_cast<int>(g.steal * static_cast<float>(frames));
        }
    }

    float roll(std::uint32_t grain, std::uint32_t what) const { return modRoll(grain, takeSeed(what, take_)); }

    // A grain from here, `t` samples late (the module's DelayGranularPlayer::Render and DelayGrain::Start).
    void start(float t) {
        const std::uint32_t k = count_++;
        int active = 0, free = -1, least = -1;
        for (int i = 0; i < kMostGrains; ++i) {
            if (!grains_[i].on) {
                if (free < 0) free = i;
            } else {
                ++active;
                if (least < 0 || grains_[i].left < grains_[least].left) least = i;
            }
        }
        Grain& g = grains_[free >= 0 ? free : least]; // a free one, or the one with least left (already fading out)
        // Its loudness and its place left to right.
        const float sounding = static_cast<float>(active + 1);
        const float amplitude = 1.f / std::sqrt(sounding);
        const float spread = 0.5f * sounding;
        const float u = roll(k, kPanDice), v = roll(k, kSpreadDice);
        float pan = 0.5f + (u - 0.5f) * std::fmin(spread * v, 1.f);
        if (pan < 0.5f) {
            pan *= 2.f;
            g.gain[0][0] = amplitude, g.gain[1][0] = 0.f;
            g.gain[1][1] = pan * (2.f - pan) * amplitude, g.gain[0][1] = (1.f - pan) * (1.f + pan) * amplitude;
        } else {
            pan = 2.f * (1.f - pan);
            g.gain[1][1] = amplitude, g.gain[0][1] = 0.f;
            g.gain[0][0] = pan * (2.f - pan) * amplitude, g.gain[1][0] = (1.f - pan) * (1.f + pan) * amplitude;
        }
        // How long, how fast, from where.
        const bool backwards = backwardsOf(p_[0]);
        float duration = lengthShare(p_[0]) * kMostSeconds * sr_;
        const double speed = (backwards ? -1.0 : 1.0) * std::exp2(semisOf(p_[1]) / 12.0);
        double delay = static_cast<double>(kSafety + 1) + static_cast<double>(roll(k, kPlaceDice)) * reach_;
        const double eats = speed - 1.0;
        delay -= static_cast<double>(t) * eats;
        if (eats != 0.0) duration = static_cast<float>(std::fmin(static_cast<double>(duration), most_ / std::fabs(eats)));
        if (eats > 0.0) delay = std::fmax(delay, static_cast<double>(duration) * eats);
        else if (eats < 0.0) delay = std::fmin(delay, most_ + static_cast<double>(duration) * eats);
        g.delay = delay;
        g.speed = speed;
        // The envelope, at the bell: half up, none held, half down.
        const float up = std::fmax(duration * 0.5f, leastUp_), held = 2.f, down = std::fmax(duration * 0.5f, leastDown_); // (held: the module's max(duration * 0, 2))
        g.stage = kUp;
        g.phase = 0.f;
        g.step[kUp] = 1.f / up, g.step[kHeld] = 1.f / held, g.step[kDown] = 1.f / down, g.step[kOver] = 0.f;
        g.phase += g.step[kUp] * t;
        wrap(g);
        g.left = static_cast<int>(duration);
        g.steal = 1.f, g.stealStep = 0.f;
        g.on = true;
        // The next to be taken, if none is free, fades out now: over 5 ms, or by the time the next grain is due if that
        // is sooner (the pulse train says when: the module guesses from the last gap), so it is done and free by then.
        int next = -1;
        for (int i = 0; i < kMostGrains; ++i) {
            if (!grains_[i].on) return;
            if (next < 0 || grains_[i].left < grains_[next].left) next = i;
        }
        float f = rate_ * ratio_;
        f = f < 0.000001f ? 0.000001f : (f > 0.25f ? 0.25f : f);
        const float due = std::ceil((1.f - phase_) / f);
        if (&grains_[next] != &g) fadeOut(grains_[next], due < static_cast<float>(steal_) ? (due < 1.f ? 1 : static_cast<int>(due)) : steal_);
    }

    void beginTick() {
        if (density_.moving()) {
            density_.tick(glideK(kTick, kSettle, sr_));
            free_ = rateOf(density_.now(), sr_);
        }
        const float most = heldTo(p_[0], sr_);
        rate_ = free_ < most ? free_ : most;
        if (mix_.moving()) mix_.tick(glideK(kTick, kSettle, sr_));
        shape_.to[kMixAt] = mix_.now();
        shape_.aim();
    }
    void wake() {
        asleep_ = false;
        quietIn_ = 0;
        arrive();
    }
    void arrive() {
        density_.snap();
        mix_.snap();
        free_ = rateOf(density_.now(), sr_);
        const float most = heldTo(p_[0], sr_);
        rate_ = free_ < most ? free_ : most;
        phase_ = 0.f, ratio_ = 1.f;
        count_ = 0;
        for (Grain& g : grains_) g = Grain();
        shape_.to[kMixAt] = mix_.now();
        shape_.snap();
    }

    std::vector<float> line_[2];
    int mask_ = 0, head_ = 0, most_ = 1, steal_ = 240, tick_ = 0;
    double reach_ = 48000.0;
    float leastUp_ = 24.f, leastDown_ = 480.f;
    float free_ = 0.f, rate_ = 0.f, phase_ = 0.f, ratio_ = 1.f; // the rate DENSITY asks for, and as SIZE holds it
    std::uint32_t count_ = 0, take_ = 0;
    long quietIn_ = 0, restAfter_ = 1;
    bool asleep_ = true;
    Grain grains_[kMostGrains];
    Gentle density_, mix_;
    Slide<kShapes> shape_;
};

void reading(int index, float v, const float* all, char* out, int size) {
    const std::size_t n = static_cast<std::size_t>(size);
    if (index == 0) {
        const double s = static_cast<double>(lengthShare(v) * kMostSeconds);
        const char* const way = backwardsOf(v) ? "REV " : "";
        if (s < (way[0] ? 0.009995 : 0.09995)) std::snprintf(out, n, "%s%.1f MS", way, s * 1000.0); // (backwards, whole ms from 10: "REV 40.6 MS" is too wide for its box)
        else if (s < 0.9995) std::snprintf(out, n, "%s%.0f MS", way, s * 1000.0);
        else std::snprintf(out, n, "%s%.2f S", way, s);
    } else if (index == 1) {
        const int semis = semisOf(v);
        if (semis == 0) std::snprintf(out, n, "0 ST");
        else std::snprintf(out, n, "%+d ST", semis);
    } else if (index == 2) {
        const float free = rateOf(v, 1.f), most = heldTo(all ? all[0] : kGrainsInfo.defaults[0], 1.f); // (held by SIZE)
        const double hz = static_cast<double>((free < most ? free : most) / kMeanGap);
        std::snprintf(out, n, hz < 9.995 ? "%.2f HZ" : "%.1f HZ", hz);
    } else {
        readPercent(v, out, size);
    }
}

Effect* create() { return new Grains; }

} // namespace

const EffectInfo kGrainsInfo = {
    "GRAIN", 4, {"SIZE", "PITCH", "DENSITY", "MIX"}, {0.65f, (24.f + 0.5f) / kSemis, 0.6f, 0.35f}, // 140 ms grains, as played, 8.8 a second
    "grain", EffectFamily::Delay, {0, kSemis, 0, 0}, reading, create,
    "", "GRAIN",
};

float grainsSeconds(float size) { return lengthShare(size) * kMostSeconds; }
bool grainsBackwards(float size) { return backwardsOf(size); }
float grainsHz(float density) { return rateOf(density, 1.f); }
float grainsGap(float roll) { return gapRatio(roll); }
float grainsRoll(std::uint32_t grain, int what, std::uint32_t take) {
    static const std::uint32_t kWhat[4] = {kGapDice, kPlaceDice, kPanDice, kSpreadDice};
    return modRoll(grain, takeSeed(kWhat[what & 3], take));
}

} // namespace fx
} // namespace apotheca
