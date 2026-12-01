#pragma once
// ROOM's and HALL's engine (2026-12-01, docs/plans/reverb-quality.md, R1 and R2): sixteen delay lines that
// feed each other through a 16 x 16 mixing matrix (a feedback delay network, "FDN": Jot 1991), with early
// echoes before it. One engine, voiced two ways (`FdnVoice`): ROOM's lines are short, HALL's long.
//
//   in L, R -> the gap (pre-delay) -> six smearing stages a side --+--> the early echoes: 8 taps a side
//                                                                   |    (each a burst; 2 of 8 the other side)-+
//                                                                   v                                         |
//        +--------- 16 lines, each its own length, all slowly bent, read between two samples (straight)     |
//        |   -> two shelves each (highs and lows each last their own share of the time)                     |
//        |   -> x the trip's share of the decay -> mixed 16 x 16 (Hadamard: energy in is energy out)         |
//        +---------- back in, with the smeared sound (L to the even lines, R to the odd, signs mixed)         |
//                                     |                                                                     |
//                    two rows of the mix (unrelated: the sides do not match) -> the tail ------------------(+)-> out
//
// What each part is for (the study's measures, section 2):
//   - THE SMEARING turns a click into a burst before anything else hears it: the echoes are dense from the
//     first millisecond (echo density, NED, 0.9 and over from the start; HALL's old start was 0.2).
//   - THE EARLY ECHOES are read AFTER the smearing, so each is a burst, not a click, and they are spread
//     over a time that follows SIZE: the room is heard to be its size from the first ms. They take the
//     place of the old HALL's half of the smeared sound sent straight out (its "slap").
//   - SIXTEEN LINES and a full mix: twice the old HALL's resonances, so no note rings out of the tail (the
//     tail's fine structure within a dB of noise's) with a smaller bend, so a held note smears less.
//   - THE SHELVES set how long the highs and the lows last against the middle (Jot 1991): each line's gain
//     is worked out from its length, so a time is a real RT60 whatever SIZE is.
//
// The house rules (docs/dev/engine.md, "an effect's house rules"):
//   - soundOnly() first; sound under kNothing is none.
//   - Every setting glides (Glide, a call at a time; SIZE over kSizeSettle) and what follows from it
//     (lengths, the gap, the early taps, every gain) slides sample by sample across the call. At rest every
//     length is a whole number of samples.
//   - Small numbers: a floor of kFloor (360 dB down) is fed in with the sound (HALL's way), so nothing in
//     here fades into numbers too small to hold, flush-to-zero on or off.
//   - Asleep after kRest seconds of nothing coming in and nothing over kQuiet going round, counted a sample
//     at a time; it wakes on the first sample of sound. Asleep it does no work and puts out exact zeros
//     (or the sound untouched at MIX 0). Woken, it starts as a fresh one does (the bends start again,
//     settings snap).
//   - The same to the bit however it is cut into blocks (settings at rest): the bends are worked out every
//     kBendEvery samples counted from waking; sleeping and waking are on their own sample.
//   - On a bus the dry sound is dropped and MIX is the level (Unit's `bus_`).
//
// HOW IT IS MADE CHEAP (docs/plans/speed-plan.md; measured in docs/dev/measured.md):
//   - The sixteen lines are worked four at a time (F4: four floats side by side, which the compiler turns
//     into one NEON instruction on the handheld and one SSE instruction on the desk). Every step on a line
//     is the same on each of the four (no sums across), so it is the same arithmetic as one at a time.
//   - The mix is the 4 x 4 Hadamard across the four groups, the groups turned over (a transpose, eight
//     shuffles), and the 4 x 4 again: 16 x 16 in 16 additions of four and 8 shuffles. Turned over it is
//     written back that way round (each line is written by itself anyway), so it is never turned back.
//   - Each line's ring is its own length (memory per line, not a power of two), and between two of the
//     bends' ticks (8 samples) a line is read and written through plain pointers: the ring's end is looked
//     for once a stretch, not every sample (a stretch ends where any ring would go round).
//   - The read is a straight line between two samples (the study: cubic changed nothing measured), and the
//     older of the two is the newer one of the sample before, so each line is read once a sample.

#include <cstdint>
#include <vector>

#include "glide.hpp"
#include "unit.hpp"

namespace apotheca {
namespace fx {

// Four floats worked side by side (GCC's and clang's vector types: NEON on the handheld, SSE on the desk).
typedef float F4 __attribute__((vector_size(16)));

constexpr int kFdnLines = 16;
constexpr int kFdnSmears = 6;  // smearing stages a side
constexpr int kFdnTaps = 8;    // early echoes a side
constexpr bool kFdnCrossed[8] = {false, false, true, false, false, true, false, false}; // which early echoes read the other side
constexpr int kFdnStretch = 64; // samples: the way in (gap, smearing, early echoes) is worked this many at a time
constexpr int kFdnBendEvery = 8;                       // samples: the bends are worked out this often, counted from waking
constexpr int kFdnBendRound = 4096 / kFdnBendEvery;    // each turning pair is put back on its circle this often
constexpr float kFdnSettle = 0.03f, kFdnSizeSettle = 0.05f; // seconds for a turned setting to arrive (SIZE: each of its two glides)
constexpr float kFdnRest = 0.25f;                      // seconds of nothing: asleep. Longer than the gap, the smearing and the longest line together
constexpr float kFdnLowHz = 250.f;                     // the low shelf's corner
constexpr float kFdnFloor = 1e-18f;                    // fed in with the sound (360 dB down): see the house rules above
constexpr float kFdnSmearMs[2][kFdnSmears] = {{1.31f, 2.27f, 3.53f, 5.21f, 0.83f, 7.93f}, {1.43f, 2.41f, 3.71f, 5.47f, 0.89f, 8.39f}};
constexpr float kFdnSmearGain = 0.65f;
// THE BENDS: every line its own slow rate, each a whole hundredth of a hertz (so the room comes round every
// 100 s exactly), none a whole multiple of another, and each from its own place on waking.
constexpr float kFdnBendHz[kFdnLines] = {0.31f, 0.67f, 0.43f, 0.79f, 0.37f, 0.89f, 0.53f, 0.71f, 0.41f, 0.97f, 0.59f, 0.83f, 0.47f, 0.73f, 0.61f, 1.01f};

// What makes a ROOM a room and a HALL a hall.
struct FdnVoice {
    float lineMs[kFdnLines]; // at SIZE full
    float leastSize;         // the lines at SIZE 0, as a share of full
    float gapMs[2];          // the gap before the room answers, at SIZE 0 and full
    float earlyMs;           // the early echoes are spread over this at SIZE full
    float early;             // and this loud (their gains' root of the sum of squares)
    float bendMs;            // each line bent this much either way
    float out;               // the tail's level
    float feed;              // how hard the lines are fed, for a 2 s time at SIZE full
    float feedSize;          // the feed times the lines' share of full to this power (a small room fed harder)
    int mixParam;            // which setting is MIX
    int secondParam;         // which setting is the third the shape reads (HALL's TONE), or -1 (ROOM)
};

// What the settings do at one moment: how long the tail lasts (RT60, s), above what corner the highs last
// `highs` of it, and how long the lows last (`lows` of it).
struct FdnShape {
    float seconds, cornerHz, highs, lows;
};
typedef FdnShape (*FdnShapeOf)(float size, float first, float second);

class Fdn : public Unit {
public:
    Fdn(const EffectInfo& info, const FdnVoice& voice, FdnShapeOf shape) : Unit(info), v_(voice), shape_(shape) {}

    void prepare(float sampleRate) override {
        sr_ = sampleRate;
        // Each line's ring: as long as it can be at SIZE full and bent, and four to spare.
        bendMost_ = v_.bendMs * 1e-3f * sampleRate;
        std::size_t total = 0;
        for (int i = 0; i < kFdnLines; ++i) {
            ringSize_[i] = static_cast<int>(v_.lineMs[i] * 1e-3f * sampleRate + bendMost_) + 4;
            total += static_cast<std::size_t>(ringSize_[i]);
        }
        lines_.assign(total, 0.f);
        // The gap's ring, the smeared sound's (the early echoes read it) and the smearing stages: powers of two
        // on one count (`at_`), so a place is the count masked.
        int smear = 16;
        for (int c = 0; c < 2; ++c)
            for (int k = 0; k < kFdnSmears; ++k) {
                smearLen_[c][k] = static_cast<int>(std::lround(kFdnSmearMs[c][k] * 1e-3f * sampleRate));
                while (smear < smearLen_[c][k] + 1) smear *= 2;
            }
        smearMask_ = smear - 1;
        smears_.assign(static_cast<std::size_t>(2 * kFdnSmears * smear), 0.f);
        int gapRing = 64, postRing = 64;
        while (gapRing < static_cast<int>(v_.gapMs[1] * 1e-3f * sampleRate) + kFdnStretch + 8) gapRing *= 2;
        while (postRing < static_cast<int>(v_.earlyMs * 1e-3f * sampleRate) + kFdnStretch + 8) postRing *= 2;
        gapMask_ = gapRing - 1, postMask_ = postRing - 1;
        countMask_ = (gapRing > postRing ? gapRing : postRing) > smear ? (gapRing > postRing ? gapRing : postRing) - 1 : smear - 1;
        gap_[0].assign(static_cast<std::size_t>(gapRing), 0.f), gap_[1].assign(static_cast<std::size_t>(gapRing), 0.f);
        post_[0].assign(static_cast<std::size_t>(postRing), 0.f), post_[1].assign(static_cast<std::size_t>(postRing), 0.f);
        // The early echoes: 8 a side over the spread, unevenly (later ones closer together), quieter the later
        // (1 / distance), signs mixed, the two sides at other places (they do not match). Six of each side's eight
        // read its own side and two the other (kFdnCrossed), so a sound on the left is heard first on the left.
        std::uint32_t h = 2026u;
        float sq = 0.f;
        for (int c = 0; c < 2; ++c)
            for (int k = 0; k < kFdnTaps; ++k) {
                h = h * 1664525u + 1013904223u;
                const float jitter = static_cast<float>(h >> 8) / 16777216.f;
                const float t = (static_cast<float>(k) + 0.3f + 0.6f * jitter) / static_cast<float>(kFdnTaps);
                tapAt_[c][k] = 0.9f * t * t + 0.1f * t; // a share of the spread
                tapGain_[c][k] = ((h >> 3) & 1u ? -1.f : 1.f) / (1.f + tapAt_[c][k] * 5.f);
                if (c == 0) sq += tapGain_[c][k] * tapGain_[c][k];
            }
        for (int c = 0; c < 2; ++c)
            for (int k = 0; k < kFdnTaps; ++k) tapGain_[c][k] *= v_.early / std::sqrt(sq);
        restAfter_ = static_cast<int>(kFdnRest * sampleRate);
        for (int i = 0; i < kFdnLines; ++i) {
            const double turn = 6.283185307179586 * kFdnBendHz[i] * kFdnBendEvery / sampleRate;
            turnCos_[i] = static_cast<float>(std::cos(turn)), turnSin_[i] = static_cast<float>(std::sin(turn));
            const double start = 6.283185307179586 * i / kFdnLines;
            startCos_[i] = static_cast<float>(std::cos(start)), startSin_[i] = static_cast<float>(std::sin(start));
        }
        changed();
        reset();
    }
    void reset() override {
        lines_.assign(lines_.size(), 0.f);
        for (int c = 0; c < 2; ++c) gap_[c].assign(gap_[c].size(), 0.f), post_[c].assign(post_[c].size(), 0.f);
        smears_.assign(smears_.size(), 0.f);
        for (int i = 0; i < kFdnLines; ++i) w_[i] = 0;
        for (int k = 0; k < 4; ++k) lp_[k] = lo_[k] = F4{0.f, 0.f, 0.f, 0.f};
        at_ = 0;
        quiet_ = 0;
        asleep_ = true; // nothing in the room
        startBends();
        arrive();
    }
    void process(float* left, float* right, int frames) override {
        if (lines_.empty() || frames <= 0) return;
        soundOnly(left, right, frames);
        int n = 0;
        while (n < frames) {
            if (asleep_) {
                // The room is empty: until a sound comes in, the sound as it is at MIX 0, else none. A sound wakes it
                // on its own sample, so where the blocks are cut does not matter.
                const bool keep = dry_.to == 1.f;
                for (; n < frames && std::fabs(left[n]) < kNothing && std::fabs(right[n]) < kNothing; ++n)
                    if (!keep) left[n] = right[n] = 0.f;
                if (n == frames) return;
                asleep_ = false;
                quiet_ = 0;
                startBends(); // an empty room starts as one fresh from the box does
                arrive();     // nothing is sounding: whatever was turned meanwhile is simply there
            }
            n += awake(left + n, right + n, frames - n);
        }
    }

protected:
    void changed() override {
        sizeTo_.to = p_[0];
        first_.to = p_[1];
        second_.to = v_.secondParam >= 0 ? p_[v_.secondParam] : 0.f;
        // MIX: the sound and the room swap over at equal power (they are unrelated sounds).
        const float mix = p_[v_.mixParam];
        dry_.to = bus_ ? 0.f : std::cos(1.5707963f * mix);
        wet_.to = bus_ ? mix : std::sin(1.5707963f * mix);
        if (mix >= 1.f && !bus_) dry_.to = 0.f, wet_.to = 1.f; // the room alone, exactly (and at 0 cos is 1 and sin is 0: the sound untouched, to the bit)
    }

private:
    static float onePole(float hz, float sr) { return 1.f - std::exp(-6.2831853f * (hz > 0.45f * sr ? 0.45f * sr : hz) / sr); }
    float factorOf(float size) const { return v_.leastSize + (1.f - v_.leastSize) * size; }

    // The room awake, from this sample to the call's end or to the sample it falls asleep on: says how many it did.
    int awake(float* left, float* right, int frames) {
        bool moved = false;
        if (sizeTo_.moving() || size_.moving()) { // (two glides one after the other: it sets off gently, as svf.hpp's Gentle)
            const float k = glideK(frames, kFdnSizeSettle, sr_);
            sizeTo_.begin(frames, k), sizeTo_.done();
            size_.to = sizeTo_.now;
            size_.begin(frames, k), size_.done();
            moved = true;
        }
        if (first_.moving()) first_.begin(frames, glideK(frames, kFdnSettle, sr_)), first_.done(), moved = true;
        if (second_.moving()) second_.begin(frames, glideK(frames, kFdnSettle, sr_)), second_.done(), moved = true;
        if (moved) follow();
        bool moving = moved || gapTo_ != gapLen_ || feedTo_ != feed_;
        for (int i = 0; i < kFdnLines && !moving; ++i) moving = lenTo_[i] != len_[i];
        for (int c = 0; c < 2; ++c)
            for (int t = 0; t < kFdnTaps && !moving; ++t) moving = tapTo_[c][t] != tap_[c][t];
        const int n = moving ? run<true>(left, right, frames) : run<false>(left, right, frames);
        // Everything that slid is where it was going.
        dry_.done(), wet_.done();
        feed_ = feedTo_, gapLen_ = gapTo_;
        for (int i = 0; i < kFdnLines; ++i) len_[i] = lenTo_[i];
        for (int c = 0; c < 2; ++c)
            for (int t = 0; t < kFdnTaps; ++t) tap_[c][t] = tapTo_[c][t];
        for (int k = 0; k < 4; ++k) gain_[k] = gainTo_[k], highs_[k] = highsTo_[k], lows_[k] = lowsTo_[k];
        return n;
    }

    // THE WAY IN, for `m` samples from place `at` (the gap, the smearing, the early echoes): it does not hear the
    // lines, so it is worked a stretch at a time, each stage over the whole stretch, before the lines are.
    // Ring places are the count masked; a stretch that would go round a ring is taken in two pieces.
    // Adds g x ring[from + i] to e[i], i < m.
    static void tapAdd(float* __restrict e, const float* __restrict ring, int mask, int from, int m, float g) {
        from &= mask;
        const int first = m < mask + 1 - from ? m : mask + 1 - from;
        for (int i = 0; i < first; ++i) e[i] += g * ring[from + i];
        for (int i = first; i < m; ++i) e[i] += g * ring[i - first];
    }
    static void ringWrite(float* __restrict ring, int mask, int from, const float* __restrict x, int m) {
        from &= mask;
        const int first = m < mask + 1 - from ? m : mask + 1 - from;
        for (int i = 0; i < first; ++i) ring[from + i] = x[i];
        for (int i = first; i < m; ++i) ring[i - first] = x[i];
    }
    // One smearing stage over x[0..m) in place: a short echo `len` samples back, fed back on itself, so a click
    // becomes a burst. In pieces no longer than `len` (what a piece reads was all written before it) that do not
    // go round the ring: then no sample of a piece waits on another, and the compiler works four at a time.
    static void smearStage(float* x, float* ring, int mask, int at, int m, int len) {
        for (int done = 0; done < m;) {
            const int r = (at + done - len) & mask, w = (at + done) & mask;
            int piece = m - done < len ? m - done : len;
            if (piece > mask + 1 - r) piece = mask + 1 - r;
            if (piece > mask + 1 - w) piece = mask + 1 - w;
            const float* __restrict was = ring + r;
            float* __restrict fed = ring + w;
            float* __restrict io = x + done;
            for (int i = 0; i < piece; ++i) {
                const float before = was[i], in = io[i] + kFdnSmearGain * before;
                fed[i] = in;
                io[i] = before - kFdnSmearGain * in;
            }
            done += piece;
        }
    }

    // The loop. kMoving: something slides this call (a length, the gap, a gain), so every length is read where
    // it is on each sample; else the lines are read through pointers between the bends' ticks.
    template <bool kMoving>
    int run(float* left, float* right, int frames) {
        const float k = glideK(frames, kFdnSettle, sr_), per = 1.f / static_cast<float>(frames);
        const float dDry = dry_.begin(frames, k), dWet = wet_.begin(frames, k);
        float dry = dry_.now, wet = wet_.now;
        const float dFeed = (feedTo_ - feed_) * per, dGap = (gapTo_ - gapLen_) * per;
        float feed = feed_, gapLen = gapLen_;
        float tap[2][kFdnTaps], dTap[2][kFdnTaps];
        int tapWhole[2][kFdnTaps];
        for (int c = 0; c < 2; ++c)
            for (int t = 0; t < kFdnTaps; ++t) tap[c][t] = tap_[c][t], dTap[c][t] = (tapTo_[c][t] - tap_[c][t]) * per, tapWhole[c][t] = static_cast<int>(tap_[c][t]); // (at rest a whole number)
        // Everything the loop touches, in its own hands (so the compiler can keep it in registers).
        F4 lp[4], lo[4], gain[4], highs[4], lows[4], dGain[4], dHighs[4], dLows[4];
        const F4 perV = {per, per, per, per};
        for (int q = 0; q < 4; ++q) {
            lp[q] = lp_[q], lo[q] = lo_[q], gain[q] = gain_[q], highs[q] = highs_[q], lows[q] = lows_[q];
            dGain[q] = (gainTo_[q] - gain_[q]) * perV, dHighs[q] = (highsTo_[q] - highs_[q]) * perV, dLows[q] = (lowsTo_[q] - lows_[q]) * perV;
        }
        float len[kFdnLines], dLen[kFdnLines];
        for (int i = 0; i < kFdnLines; ++i) len[i] = len_[i], dLen[i] = (lenTo_[i] - len_[i]) * per;
        float* base[kFdnLines];
        int w[kFdnLines], size[kFdnLines];
        {
            float* b = lines_.data();
            for (int i = 0; i < kFdnLines; ++i) base[i] = b, w[i] = w_[i], size[i] = ringSize_[i], b += ringSize_[i];
        }
        float* const gap[2] = {gap_[0].data(), gap_[1].data()};
        float* const post[2] = {post_[0].data(), post_[1].data()};
        const int gapMask = gapMask_, postMask = postMask_, smearMask = smearMask_, smearRing = smearMask_ + 1, gapWhole = static_cast<int>(gapLen_), restAfter = restAfter_;
        const F4 hc = {highCut_, highCut_, highCut_, highCut_}, lc = {lowCut_, lowCut_, lowCut_, lowCut_};
        // The sound in: the left to the even lines, the right to the odd, signs mixed (after the turn-over the
        // four groups are lines 4k + 0, 1, 2, 3: group 0 and 2 even, 1 and 3 odd).
        static const F4 kInSign[4] = {{1.f, -1.f, 1.f, -1.f}, {1.f, 1.f, -1.f, -1.f}, {-1.f, 1.f, 1.f, -1.f}, {-1.f, -1.f, -1.f, 1.f}};
        const float outGain = v_.out;
        int at = at_, tick = tick_, quiet = quiet_, n = 0;
        bool asleep = false;
        while (n < frames && !asleep) {
            // A stretch of the way in: no longer than kFdnStretch, nor than the room could go on before it might
            // fall asleep (so it falls asleep only on a stretch's last sample, and the way in has not gone past it).
            int m = frames - n < kFdnStretch ? frames - n : kFdnStretch;
            if (m > restAfter - quiet) m = restAfter - quiet;
            float in[2][kFdnStretch], s[2][kFdnStretch], e[2][kFdnStretch], gapAt[kFdnStretch];
            if (kMoving)
                for (int i = 0; i < m; ++i) gapAt[i] = gapLen += dGap; // (where it is on each sample)
            for (int i = 0; i < m; ++i) {
                // (Sound too faint to be sound is none: see kFdnFloor.)
                in[0][i] = std::fabs(left[n + i]) < kNothing ? 0.f : left[n + i];
                in[1][i] = std::fabs(right[n + i]) < kNothing ? 0.f : right[n + i];
            }
            for (int c = 0; c < 2; ++c) {
                // The gap before the room answers.
                ringWrite(gap[c], gapMask, at, in[c], m);
                if (kMoving) {
                    for (int i = 0; i < m; ++i) {
                        const int ago = static_cast<int>(gapAt[i]);
                        const float a = gap[c][(at + i - ago) & gapMask];
                        s[c][i] = a + (gapAt[i] - static_cast<float>(ago)) * (gap[c][(at + i - ago - 1) & gapMask] - a);
                    }
                } else {
                    for (int i = 0; i < m; ++i) s[c][i] = 0.f;
                    tapAdd(s[c], gap[c], gapMask, at - gapWhole, m, 1.f);
                }
                for (int i = 0; i < m; ++i) s[c][i] += kFdnFloor; // (see kFdnFloor)
                // Smeared: six stages a side.
                for (int t = 0; t < kFdnSmears; ++t) smearStage(s[c], smears_.data() + (c * kFdnSmears + t) * smearRing, smearMask, at, m, smearLen_[c][t]);
                ringWrite(post[c], postMask, at, s[c], m);
            }
            // The early echoes, read from the smeared sound (each a burst): six of each side's from its own side, two crossed.
            for (int c = 0; c < 2; ++c) {
                for (int i = 0; i < m; ++i) e[c][i] = 0.f;
                for (int t = 0; t < kFdnTaps; ++t) {
                    const float* src = post[kFdnCrossed[t] ? 1 - c : c];
                    if (kMoving) {
                        for (int i = 0; i < m; ++i) {
                            const float p = tap[c][t] += dTap[c][t];
                            const int whole = static_cast<int>(p);
                            const float a = src[(at + i - whole) & postMask];
                            e[c][i] += tapGain_[c][t] * (a + (p - static_cast<float>(whole)) * (src[(at + i - whole - 1) & postMask] - a));
                        }
                    } else {
                        tapAdd(e[c], src, postMask, at - tapWhole[c][t], m, tapGain_[c][t]);
                    }
                }
            }
            // The lines, a sample at a time, in stretches between the bends' ticks.
            const int stretchEnd = n + m;
            const int from0 = n;
            while (n < stretchEnd && !asleep) {
                if (tick == 0) bendTick();
                int end = stretchEnd - n < kFdnBendEvery - tick ? stretchEnd : n + kFdnBendEvery - tick;
                // At rest: each line is read at a whole number of samples plus this tick's fraction, through pointers.
                float* rd[kFdnLines];
                float* wr[kFdnLines];
                F4 older[4], frac[4];
                if (!kMoving) {
                    for (int i = 0; i < kFdnLines; ++i) {
                        const int whole = static_cast<int>(len[i]) + bendBelow_[i];
                        int ra = w[i] - whole;
                        if (ra < 0) ra += size[i];
                        const int rb = ra == 0 ? size[i] - 1 : ra - 1;
                        older[i >> 2][i & 3] = base[i][rb];
                        // The stretch ends where this ring would go round, for its write or its read.
                        const int room = size[i] - (w[i] > ra ? w[i] : ra);
                        if (n + room < end) end = n + room;
                        rd[i] = base[i] + ra;
                        wr[i] = base[i] + w[i];
                    }
                    for (int q = 0; q < 4; ++q) frac[q] = bendFrac_[q];
                }
                const int from = n;
                for (; n < end; ++n) {
                    const int x = n - from0; // (this sample's place in the way in's stretch)
                    dry += dDry, wet += dWet;
                    // What the sixteen lines hold from one trip ago, each read between two samples where it is bent.
                    F4 v[4];
                    if (kMoving) {
                        feed += dFeed;
                        for (int q = 0; q < 4; ++q) gain[q] += dGain[q], highs[q] += dHighs[q], lows[q] += dLows[q];
                        for (int i = 0; i < kFdnLines; ++i) {
                            len[i] += dLen[i];
                            const float pos = len[i] + bendNow_[i];
                            const int whole = static_cast<int>(pos);
                            int ra = w[i] - whole;
                            if (ra < 0) ra += size[i];
                            const int rb = ra == 0 ? size[i] - 1 : ra - 1;
                            const float a = base[i][ra];
                            v[i >> 2][i & 3] = a + (pos - static_cast<float>(whole)) * (base[i][rb] - a);
                        }
                    } else {
                        const int j = n - from;
                        for (int q = 0; q < 4; ++q) {
                            const F4 a = {rd[4 * q][j], rd[4 * q + 1][j], rd[4 * q + 2][j], rd[4 * q + 3][j]};
                            v[q] = a + frac[q] * (older[q] - a);
                            older[q] = a;
                        }
                    }
                    // Each line through its two shelves and turned down for its trip...
                    F4 u[4];
                    for (int q = 0; q < 4; ++q) {
                        lp[q] += hc * (v[q] - lp[q]);
                        const F4 kept = lp[q] + highs[q] * (v[q] - lp[q]); // the highs times `highs`
                        lo[q] += lc * (kept - lo[q]);
                        u[q] = gain[q] * kept + lows[q] * lo[q];          // the lows times their own share
                    }
                    // ...and mixed, each into all sixteen: the 4 x 4 across the groups, turned over, and again.
                    const F4 a0 = u[0] + u[1], a1 = u[0] - u[1], a2 = u[2] + u[3], a3 = u[2] - u[3];
                    const F4 b0 = a0 + a2, b1 = a1 + a3, b2 = a0 - a2, b3 = a1 - a3;
                    const F4 t0 = __builtin_shufflevector(b0, b1, 0, 4, 1, 5), t1 = __builtin_shufflevector(b0, b1, 2, 6, 3, 7);
                    const F4 t2 = __builtin_shufflevector(b2, b3, 0, 4, 1, 5), t3 = __builtin_shufflevector(b2, b3, 2, 6, 3, 7);
                    const F4 c0 = __builtin_shufflevector(t0, t2, 0, 1, 4, 5), c1 = __builtin_shufflevector(t0, t2, 2, 3, 6, 7);
                    const F4 c2 = __builtin_shufflevector(t1, t3, 0, 1, 4, 5), c3 = __builtin_shufflevector(t1, t3, 2, 3, 6, 7);
                    const F4 d0 = c0 + c1, d1 = c0 - c1, d2 = c2 + c3, d3 = c2 - c3;
                    F4 z[4] = {d0 + d2, d1 + d3, d0 - d2, d1 - d3}; // z[j][k] is line 4k + j
                    // The room's sound: two rows of the mix, unrelated (lines 5 and 10).
                    const float tailL = z[1][1], tailR = z[2][2];
                    // Back in, with what is arriving.
                    const float fL = s[0][x] * feed, fR = s[1][x] * feed;
                    const F4 fedL = {fL, fL, fL, fL}, fedR = {fR, fR, fR, fR};
                    z[0] += fedL * kInSign[0], z[2] += fedL * kInSign[2];
                    z[1] += fedR * kInSign[1], z[3] += fedR * kInSign[3];
                    if (kMoving) {
                        for (int i = 0; i < kFdnLines; ++i) {
                            base[i][w[i]] = z[i & 3][i >> 2];
                            if (++w[i] == size[i]) w[i] = 0;
                        }
                    } else {
                        const int j = n - from;
                        for (int i = 0; i < kFdnLines; ++i) wr[i][j] = z[i & 3][i >> 2];
                    }
                    // (At MIX 0 the sound as it came, so it is untouched to the bit, under kNothing too; else sound under
                    // kNothing is none here as everywhere in the room.)
                    left[n] = (dry == 1.f ? left[n] : in[0][x]) * dry + wet * (e[0][x] + outGain * tailL);
                    right[n] = (dry == 1.f ? right[n] : in[1][x]) * dry + wet * (e[1][x] + outGain * tailR);
                    // Asleep once nothing worth the name has come in or gone round for longer than the room remembers,
                    // counted a sample at a time (so it falls asleep on the same sample however the blocks are cut).
                    if (in[0][x] == 0.f && in[1][x] == 0.f) {
                        const F4 most = {kQuiet, kQuiet, kQuiet, kQuiet}, least = -most;
                        const auto loud = (z[0] > most) | (z[0] < least) | (z[1] > most) | (z[1] < least) | (z[2] > most) | (z[2] < least) | (z[3] > most) | (z[3] < least);
                        quiet = (loud[0] | loud[1] | loud[2] | loud[3]) ? 0 : quiet + 1;
                        asleep = quiet >= restAfter; // (only ever on the way in's last sample: see m)
                    } else {
                        quiet = 0;
                    }
                }
                if (!kMoving)
                    for (int i = 0; i < kFdnLines; ++i) {
                        w[i] += n - from;
                        if (w[i] >= size[i]) w[i] -= size[i];
                    }
                tick += n - from;
                if (tick == kFdnBendEvery) tick = 0;
            }
            at += m;
        }
        for (int q = 0; q < 4; ++q) lp_[q] = lp[q], lo_[q] = lo[q];
        for (int i = 0; i < kFdnLines; ++i) w_[i] = w[i];
        at_ = at & countMask_; // (every ring on the count is a power of two no larger than this: they go round in step)
        tick_ = tick, quiet_ = quiet, asleep_ = asleep;
        return n;
    }

    // The bends start where a fresh room's do (each line a sixteenth of a turn on from the last), and their count with them.
    void startBends() {
        for (int i = 0; i < kFdnLines; ++i) bendC_[i] = startCos_[i], bendS_[i] = startSin_[i];
        bendTicks_ = 0, tick_ = 0;
    }
    // The bends, every kFdnBendEvery samples: each line's, from its turning pair as it stands (the whole samples
    // below it and the fraction), then each pair turned on by kFdnBendEvery samples.
    void bendTick() {
        for (int i = 0; i < kFdnLines; ++i) {
            const float bend = bendMost_ * bendS_[i];
            int below = static_cast<int>(bend); // (the whole samples at or below it: floor, without a call)
            if (bend < static_cast<float>(below)) --below;
            bendNow_[i] = bend;
            bendBelow_[i] = below;
            bendFrac_[i >> 2][i & 3] = bend - static_cast<float>(below);
            const float c = bendC_[i] * turnCos_[i] - bendS_[i] * turnSin_[i], s = bendS_[i] * turnCos_[i] + bendC_[i] * turnSin_[i];
            bendC_[i] = c, bendS_[i] = s;
        }
        if (++bendTicks_ == kFdnBendRound) { // back on their circles (a float turned for ever drifts off it)
            bendTicks_ = 0;
            for (int i = 0; i < kFdnLines; ++i) {
                const float r = 1.f / std::sqrt(bendC_[i] * bendC_[i] + bendS_[i] * bendS_[i]);
                bendC_[i] *= r, bendS_[i] *= r;
            }
        }
    }
    // Everything that follows from the settings as they stand this call.
    void follow() {
        const float factor = factorOf(size_.now);
        const FdnShape shape = shape_(size_.now, first_.now, second_.now);
        const bool there = !size_.moving() && !sizeTo_.moving();
        const float gap = (v_.gapMs[0] + (v_.gapMs[1] - v_.gapMs[0]) * size_.now) * 1e-3f * sr_;
        gapTo_ = there ? std::round(gap) : gap;
        const float spread = v_.earlyMs * factor * 1e-3f * sr_;
        for (int c = 0; c < 2; ++c)
            for (int t = 0; t < kFdnTaps; ++t) tapTo_[c][t] = there ? std::round(tapAt_[c][t] * spread) : tapAt_[c][t] * spread;
        highCut_ = onePole(shape.cornerHz, sr_);
        lowCut_ = onePole(kFdnLowHz, sr_);
        for (int i = 0; i < kFdnLines; ++i) {
            const float length = v_.lineMs[i] * 1e-3f * sr_ * factor;
            lenTo_[i] = there ? std::round(length) : length;
            const float trip = -6.9077553f * lenTo_[i] / (sr_ * shape.seconds); // the natural log of what one trip leaves
            const float g = std::exp(trip) * 0.25f;                              // (with the mix's 1/4)
            gainTo_[i >> 2][i & 3] = g;
            highsTo_[i >> 2][i & 3] = std::exp(trip * (1.f / shape.highs - 1.f));
            lowsTo_[i >> 2][i & 3] = g * (std::exp(trip * (1.f / shape.lows - 1.f)) - 1.f);
        }
        feedTo_ = v_.feed * std::sqrt(2.f / shape.seconds) * std::pow(factor, v_.feedSize);
    }
    // Everything that glides is where it was turned to, at once.
    void arrive() {
        sizeTo_.snap(), size_.to = sizeTo_.now, size_.snap(), first_.snap(), second_.snap(), dry_.snap(), wet_.snap();
        follow();
        feed_ = feedTo_, gapLen_ = gapTo_;
        for (int i = 0; i < kFdnLines; ++i) len_[i] = lenTo_[i];
        for (int c = 0; c < 2; ++c)
            for (int t = 0; t < kFdnTaps; ++t) tap_[c][t] = tapTo_[c][t];
        for (int q = 0; q < 4; ++q) gain_[q] = gainTo_[q], highs_[q] = highsTo_[q], lows_[q] = lowsTo_[q];
    }

    const FdnVoice& v_;
    const FdnShapeOf shape_;
    std::vector<float> lines_, gap_[2], post_[2], smears_;
    int ringSize_[kFdnLines] = {}, w_[kFdnLines] = {};
    int smearLen_[2][kFdnSmears] = {};
    float tapAt_[2][kFdnTaps] = {}, tapGain_[2][kFdnTaps] = {};
    int gapMask_ = 0, postMask_ = 0, smearMask_ = 0, countMask_ = 0, at_ = 0, quiet_ = 0, restAfter_ = 12000;
    bool asleep_ = true;
    Glide sizeTo_, size_, first_, second_, dry_, wet_; // (SIZE: sizeTo_ glides to the setting, size_ to sizeTo_)
    float len_[kFdnLines] = {}, lenTo_[kFdnLines] = {};
    F4 gain_[4] = {}, highs_[4] = {}, lows_[4] = {}, gainTo_[4] = {}, highsTo_[4] = {}, lowsTo_[4] = {};
    F4 lp_[4] = {}, lo_[4] = {};
    float highCut_ = 1.f, lowCut_ = 0.f, feed_ = 0.f, feedTo_ = 0.f, gapLen_ = 2.f, gapTo_ = 2.f;
    float tap_[2][kFdnTaps] = {}, tapTo_[2][kFdnTaps] = {}; // where each early echo is read, in samples (whole at rest)
    // The bends (see bendTick).
    float bendMost_ = 0.f;
    float turnCos_[kFdnLines] = {}, turnSin_[kFdnLines] = {}, startCos_[kFdnLines] = {}, startSin_[kFdnLines] = {};
    float bendC_[kFdnLines] = {}, bendS_[kFdnLines] = {}, bendNow_[kFdnLines] = {};
    F4 bendFrac_[4] = {};
    int bendBelow_[kFdnLines] = {};
    int tick_ = 0, bendTicks_ = 0;
};

} // namespace fx
} // namespace apotheca
