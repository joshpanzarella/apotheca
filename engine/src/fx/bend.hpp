#pragma once
// What the DRIVE family shares (DRIVE, SATURATE, FOLD, FUZZ; docs/plans/drive-quality.md): both sides of an
// effect that bends the wave, worked at twice the sample rate (halfband.hpp), each point there bent by the
// curve's AVERAGE since the point before (first-order antiderivative anti-aliasing, ADAA), brought back on
// centre, and the plain sound kept as late as the bent one, so the two can be mixed without cancelling up high
// (CLAUDE.md: a wet sound that comes out late is never mixed with the plain sound as it came in).
//
// WHY THE AVERAGE. A curve that turns a corner (a clip's flat top, a fold's turn) makes overtones far past the
// top of the rate, and they fold back down as notes that were never played ("aliasing", heard as a fizz that
// does not follow the note). Twice the rate gives them an octave of room; the average meets each corner as a
// slope as wide as the sound moved, so far fewer are made at all. The target (docs/plans/drive-quality.md, with
// its reasons): under 18 kHz, a 1009 Hz sine at 0.8 at least 55 dB under the harmonics and a 3011 Hz one at 0.25
// at least 50, at every DRIVE, and the reverb study's 4987 Hz sine at 0.8 at least 45 at the usual settings. Every
// type meets it averaged at twice the rate but FUZZ, whose push of up to 250 makes a square of anything: it is
// worked at four times (Shaper4). Before (2026-12-01), DRIVE at full was -27 and -23, HARD -55 and -50, FUZZ -44
// and -41.
//
// THE AREAS. Each curve comes with its area from 0 (its antiderivative), in double: the average between two
// points is the difference of their areas over the distance, and in float that difference is lost to rounding
// where the points are near (the area far out is as big as the push, up to 375; double holds it to 1e-13).
// Every curve here is a polynomial in pieces, so its area is too: no `log` or `exp` a point (`soft` below is
// tanh within 0.34%, made of a polynomial so that its area is one; std::tanh's is log(cosh), two calls a point).
// Nearer than kBendNear the average is the curve at the middle (as good there, to 1e-9).
//
// BOTH SIDES AT ONCE. The way up and the way down are the half-band's two chains of all-pass stages; the left
// and right sides' chains are worked side by side, four floats at a time (GCC's and clang's vector type: SSE
// on the desk, NEON on the handheld), lanes {left even, right even, left odd, right odd}. The same arithmetic
// as halfband.hpp's, to the bit.
//
// A SAMPLE AT A TIME, so an effect built on it keeps the TICK (svf.hpp): what glides is worked out every 16
// samples counted from its start, and the sound is the same to the bit however it is cut into blocks, even
// while a setting moves. Its memory is looked after the newer way: settle() each tick makes what is under
// kTiny an exact zero, and loudest() says when it is all quiet enough to sleep.

#include <cmath>
#include <initializer_list>

#include "glide.hpp"
#include "halfband.hpp"
#include "svf.hpp"

namespace apotheca {
namespace fx {

constexpr float kBendDcHz = 5.f;   // a lopsided bend leaves the wave off centre: this brings it back
constexpr double kBendNear = 1e-4; // nearer than this, in the curve's own units, the average is the curve at the middle

// ---- the soft curve: DRIVE's, SATURATE's TAPE and TUBE, FUZZ's lower side ----------------------------------
//
// tanh, nearly: x - x^3/3 + ... (odd, to x^13), within 0.0034 of tanh everywhere, flat (exactly 1) from 3.24,
// where it arrives with no slope and no bend (its first two derivatives 0: no corner to make overtones). Fitted
// to tanh by least squares on 0 to 3.24 with those three ends held (drive-quality.md). Its area to |x| <= 3.24
// is x^2/2 - x^4/(3*4) + ...; beyond, the area at 3.24 and a straight line.
constexpr double kSoftEnd = 3.24;
constexpr double kSoft[6] = {-0.3079039771449137, 0.08570495866851863, -0.015493472472049352, 0.0016421006059917506, -9.196843915592199e-05, 2.094018201149345e-06};
constexpr double softAreaWithin(double a) { // a in 0..kSoftEnd
    const double a2 = a * a;
    return a2 * (0.5 + a2 * (kSoft[0] / 4.0 + a2 * (kSoft[1] / 6.0 + a2 * (kSoft[2] / 8.0 + a2 * (kSoft[3] / 10.0 + a2 * (kSoft[4] / 12.0 + a2 * (kSoft[5] / 14.0)))))));
}
constexpr double kSoftEndArea = softAreaWithin(kSoftEnd);
inline double softArea(double x) {
    const double a = std::fabs(x), in = a < kSoftEnd ? a : kSoftEnd;
    return softAreaWithin(in) + (a - in);
}
// The curve, worked in double (in float the polynomial's large terms near 3.24 cancel to a few millionths, and it
// came out a hair over 1 and not quite rising; it is only worked out where two points are too near for their
// areas, and for the level): never over 1, and rising wherever it is not flat.
inline double softD(double x) {
    const double a = std::fabs(x);
    if (!(a < kSoftEnd)) return x != x ? 0.0 : std::copysign(1.0, x);
    if (a < 1e-5) return x; // (x^3 / 3 is under 1e-10 of x here; and x cubed would be too small to hold under 1e-13 in float)
    const double x2 = x * x;
    const double y = x + x * x2 * (kSoft[0] + x2 * (kSoft[1] + x2 * (kSoft[2] + x2 * (kSoft[3] + x2 * (kSoft[4] + x2 * kSoft[5])))));
    return y > 1.0 ? 1.0 : (y < -1.0 ? -1.0 : y);
}
inline float soft(float x) { return static_cast<float>(softD(x)); }

// ---- both sides, at twice the rate -------------------------------------------------------------------------

typedef float BendF4 __attribute__((vector_size(16)));
typedef int BendI4 __attribute__((vector_size(16)));

// One all-pass stage on four lanes: halfband.hpp's stage, four at once.
inline BendF4 bendStage(BendF4 in, BendF4& x, BendF4& y, BendF4 k) {
    const BendF4 out = k * (in - y) + x;
    x = in;
    y = out;
    return out;
}
// What is under kTiny is an exact zero.
inline void bendSettle(BendF4& v) {
    const BendF4 tiny = {kTiny, kTiny, kTiny, kTiny};
    const BendI4 mask = (BendF4)((BendI4)v & 0x7fffffff) >= tiny;
    v = (BendF4)((BendI4)v & mask);
}
inline float bendLoudest(BendF4 v) {
    const BendF4 a = (BendF4)((BendI4)v & 0x7fffffff);
    return std::fmax(std::fmax(a[0], a[1]), std::fmax(a[2], a[3]));
}

// The curve is handed in as a `Curve`: `push` (what the sound is scaled by first), `level` (what comes out is
// scaled by after), `shape` (a number that says which curve it is, where it can change: FOLD's SYMMETRY, FUZZ's
// GATE; 0 for a curve that cannot), `at(u)` the curve and `area(u)` its area from 0, in double.
//
// `Times` is 2 (Shaper: twice the rate) or 4 (Shaper4: twice that again inside it, for FUZZ, whose push of up to
// 250 makes a square of anything: averaged at twice the rate its fold-back stayed at -40 dB under the harmonics
// whatever the note; drive-quality.md).
template <int Times>
struct ShaperT {
    static_assert(Times == 2 || Times == 4, "twice or four times the rate");
    // The way up and down, a stage pair each: {left even, right even, left odd, right odd}.
    BendF4 upX[2] = {}, upY[2] = {}, downX[2] = {}, downY[2] = {};
    BendF4 lateUpX[2] = {}, lateUpY[2] = {}, lateDownX[2] = {}, lateDownY[2] = {}; // the plain sound's own
    // At four times: the inner way up and down, {left's chain A, right's A, left's B, right's B}, the plain sound's own too.
    BendF4 up2X[2] = {}, up2Y[2] = {}, down2X[2] = {}, down2Y[2] = {};
    BendF4 lateUp2X[2] = {}, lateUp2Y[2] = {}, lateDown2X[2] = {}, lateDown2Y[2] = {};
    float halfIn[2] = {}, halfOut[2] = {}; // the plain sound's half-sample all-pass, a side
    float dcIn[2] = {}, dcOut[2] = {};
    float was[2] = {};          // the curve's last input (after the push), a side, at the inner rate
    double wasArea[2] = {};     // the curve's area to `was`, for the shape `wasShape`
    float wasShape = 0.f;
    float raw[2] = {};          // each side's last point at the inner rate, before the push (what bendFading's old curve reads from)
    static constexpr float kHalfLate = 1.f / 3.f;
    static constexpr int kPoints = 2 * Times; // a sample's points at the inner rate, both sides: {L, R, L, R...} in time

    void reset() { *this = ShaperT(); } // (the area to 0 is 0 for every shape)

    static BendF4 upK(int stage) { return stage == 0 ? BendF4{kHalfbandStage[0], kHalfbandStage[0], kHalfbandStage[2], kHalfbandStage[2]} : BendF4{kHalfbandStage[1], kHalfbandStage[1], kHalfbandStage[3], kHalfbandStage[3]}; }
    static BendF4 downK(int stage) { return stage == 0 ? BendF4{kHalfbandStage[2], kHalfbandStage[2], kHalfbandStage[0], kHalfbandStage[0]} : BendF4{kHalfbandStage[3], kHalfbandStage[3], kHalfbandStage[1], kHalfbandStage[1]}; }

    // The curve's average from `was[side]` to `u` (both after the push). A curve turned since the last sample
    // (FUZZ's GATE gliding) has the area to `was` taken again on the new curve: the two areas must be of one
    // curve, or a difference over a small distance is anything. The difference is taken in double and divided in
    // float. What is under kNothing at the middle is nothing (FUZZ's lower side squares what it is given).
    template <class Curve>
    float average(int side, const Curve& curve, float u) {
        if (curve.shape != wasShape) {
            wasShape = curve.shape;
            wasArea[0] = curve.area(was[0]), wasArea[1] = curve.area(was[1]);
        }
        const double area = curve.area(u), apart = static_cast<double>(u) - static_cast<double>(was[side]);
        const float y = std::fabs(apart) > kBendNear ? static_cast<float>(area - wasArea[side]) / static_cast<float>(apart) : curve.at(something(0.5f * (u + was[side])));
        was[side] = u, wasArea[side] = area;
        return y;
    }
    static float something(float v) { return std::fabs(v) >= kNothing ? v : 0.f; }
    // average() for a sample's points at once (each side's in time), what comes out made `level`: the same
    // arithmetic, written so the compiler works the areas and the divisions several at a time. Every difference
    // is divided (in double: a difference of two areas near 0 can be under what a float holds), and the few
    // nearer than kBendNear are then taken as the curve at their middle.
    template <class Curve>
    void averages(const Curve& curve, float* p) {
        if (curve.shape != wasShape) {
            wasShape = curve.shape;
            wasArea[0] = curve.area(was[0]), wasArea[1] = curve.area(was[1]);
        }
        double u[kPoints + 2], area[kPoints + 2], y[kPoints];
        u[0] = was[0], u[1] = was[1], area[0] = wasArea[0], area[1] = wasArea[1];
        for (int i = 0; i < kPoints; ++i) u[i + 2] = static_cast<double>(p[i] * curve.push);
        for (int i = 0; i < kPoints; ++i) area[i + 2] = curve.area(u[i + 2]);
        // ONE DIVISION A SIDE, NOT ONE A POINT (speed audit, 2026-12-01): a division in double is the slowest sum the
        // handheld's cores do, and does not overlap the next. 1/a and 1/b from 1/(ab): the products before each point,
        // one division, then back down the line. It moves the answer in the last bits of a double, under a float's
        // grain. A side at a time, so each side is still its own to the bit; and only when none of that side's points
        // are near (a division by nearly nothing would spoil the rest).
        double apart[kPoints];
        bool near[2] = {false, false};
        for (int i = 0; i < kPoints; ++i) {
            apart[i] = u[i + 2] - u[i];
            near[i & 1] |= !(std::fabs(apart[i]) > kBendNear);
        }
        for (int c = 0; c < 2; ++c) {
            if (!near[c]) {
                double before[kPoints];
                double product = 1.0;
                for (int i = c; i < kPoints; i += 2) before[i] = product, product *= apart[i];
                double inverse = 1.0 / product; // 1 / (this side's points up to i), going back
                for (int i = kPoints - 2 + c; i >= 0; i -= 2) {
                    y[i] = (area[i + 2] - area[i]) * (inverse * before[i]);
                    inverse *= apart[i];
                }
            } else {
                for (int i = c; i < kPoints; i += 2)
                    y[i] = !(std::fabs(apart[i]) > kBendNear) ? static_cast<double>(curve.at(something(0.5f * (static_cast<float>(u[i + 2]) + static_cast<float>(u[i])))))
                                                              : (area[i + 2] - area[i]) / apart[i];
            }
        }
        for (int i = 0; i < kPoints; ++i) p[i] = curve.level * static_cast<float>(y[i]);
        was[0] = static_cast<float>(u[kPoints]), was[1] = static_cast<float>(u[kPoints + 1]);
        wasArea[0] = area[kPoints], wasArea[1] = area[kPoints + 1];
    }

    // One sample a side in (as heard), bent at the inner rate, back down; centred when `keep` (dcKeep(rate)) is
    // not 0, otherwise as it comes (a curve the same both ways makes no offset of its own: DRIVE).
    template <class Curve>
    void bend(float l, float r, const Curve& curve, float keep, float& outL, float& outR) {
        float p[kPoints];
        up(l, r, p, upX, upY, up2X, up2Y);
        raw[0] = p[kPoints - 2], raw[1] = p[kPoints - 1];
        averages(curve, p);
        down(p, outL, outR, downX, downY, down2X, down2Y);
        if (keep != 0.f) centre(outL, outR, keep);
        settleStages();
    }
    // The same, `fade` (0 to 1) of the way from `now` to `old` (SATURATE's TYPE turned: the old curve fades out
    // under the new). The old curve reads from `raw`, each side's last point before the push (its own area is
    // taken at both ends each point: a fade is 10 ms).
    template <class Curve, class Old>
    void bendFading(float l, float r, const Curve& now, const Old& old, float fade, float keep, float& outL, float& outR) {
        float p[kPoints], q[kPoints];
        up(l, r, q, upX, upY, up2X, up2Y);
        for (int i = 0; i < kPoints; ++i) {
            const int side = i & 1;
            const float from = (i < 2 ? raw[side] : q[i - 2]) * old.push, to = q[i] * old.push;
            const double apart = static_cast<double>(to) - static_cast<double>(from);
            const float o = std::fabs(apart) > kBendNear ? static_cast<float>(old.area(to) - old.area(from)) / static_cast<float>(apart) : old.at(something(0.5f * (to + from)));
            const float n = now.level * average(side, now, q[i] * now.push);
            p[i] = n + fade * (old.level * o - n);
        }
        raw[0] = q[kPoints - 2], raw[1] = q[kPoints - 1];
        down(p, outL, outR, downX, downY, down2X, down2Y);
        if (keep != 0.f) centre(outL, outR, keep);
        settleStages();
    }

    // The plain sound, as late as bend() makes the bent one: up, half a sample late at the inner rate, down. Of
    // a straight line the average is the middle of the two points, half a sample late, but quieter up high (a
    // cosine: 0.7 dB down at 12 kHz, 2 dB at 20 kHz, at twice the rate); the plain sound is kept as loud at every
    // pitch by an all-pass half a sample late instead (Thiran's, kHalfLate), as late as the average within a
    // degree at 12 kHz and 4.5 at 20 kHz. So at MIX 50% the two add in step, and the plain half is the sound as it came.
    void plain(float l, float r, float& outL, float& outR) {
        hold(l, r);
        plainOnly(l, r, outL, outR);
    }
    // THE PLAIN SOUND ONLY WHEN IT IS HEARD. At MIX 100%, at rest (every type's usual), nothing of the plain sound
    // is heard, and working it out was a sixth of SATURATE's cost: hold() keeps the last kRing samples in, and
    // warmPlain() makes the plain sound's memory again from them when MIX leaves 100% (from nothing, through kRing
    // samples: at 64 it came out up to 3e-6 off, 105 dB down; at 128 the same as one worked out all along, to the
    // bit, in testFuzz's case). When is decided on the tick, so it is the same however cut.
    static constexpr int kRing = 128;
    float ring[2][kRing] = {};
    int ringAt = 0;
    void hold(float l, float r) {
        ring[0][ringAt] = l, ring[1][ringAt] = r;
        ringAt = (ringAt + 1) & (kRing - 1);
    }
    void warmPlain() {
        for (int st = 0; st < 2; ++st) lateUpX[st] = lateUpY[st] = lateDownX[st] = lateDownY[st] = lateUp2X[st] = lateUp2Y[st] = lateDown2X[st] = lateDown2Y[st] = BendF4{0.f, 0.f, 0.f, 0.f};
        halfIn[0] = halfIn[1] = halfOut[0] = halfOut[1] = 0.f;
        float a, b;
        for (int k = 0; k < kRing; ++k) plainOnly(ring[0][(ringAt + k) & (kRing - 1)], ring[1][(ringAt + k) & (kRing - 1)], a, b);
    }
    void plainOnly(float l, float r, float& outL, float& outR) {
        float p[kPoints];
        up(l, r, p, lateUpX, lateUpY, lateUp2X, lateUp2Y);
        for (int i = 0; i < kPoints; ++i) { // each side's points in time
            const int side = i & 1;
            const float out = kHalfLate * (p[i] - halfOut[side]) + halfIn[side];
            halfIn[side] = p[i], halfOut[side] = out;
            p[i] = out;
        }
        down(p, outL, outR, lateDownX, lateDownY, lateDown2X, lateDown2Y);
        bendSettle(lateUpY[0]), bendSettle(lateDownY[0]);
        if (Times == 4) bendSettle(lateUp2Y[0]), bendSettle(lateDown2Y[0]);
        for (int c = 0; c < 2; ++c)
            if (std::fabs(halfOut[c]) < kTiny) halfOut[c] = 0.f;
    }

    // The first stage of each pair is settled every SAMPLE (bend(), plain()), not on the tick: its lanes hold the
    // stages whose numbers are small (0.08 and 0.28), and with nothing coming in a stage shrinks what it holds by
    // its number a step, so 32 steps (a tick at twice the rate) from 1e-20 at 0.08 is far under the smallest
    // number a float holds (settled on the tick, the plain sound's way down was handed such a number: TooSmall saw
    // it). The second stages (0.55 and 0.83) shrink by 2e-9 a tick at most, 64 steps at four times: the tick is
    // soon enough for them. A mask and an and, four lanes at a time.
    void settleStages() {
        bendSettle(upY[0]), bendSettle(downY[0]);
        if (Times == 4) bendSettle(up2Y[0]), bendSettle(down2Y[0]);
    }

    // Once a tick: the second stages, and the centring, rung down to nearly nothing, are nothing. (Each stage's
    // other memory is the stage before it's output or the sound coming in, so the outputs are all that need
    // looking at.)
    void settle() {
        for (BendF4* v : {&upY[1], &downY[1], &lateUpY[1], &lateDownY[1]}) bendSettle(*v);
        if (Times == 4)
            for (BendF4* v : {&up2Y[1], &down2Y[1], &lateUp2Y[1], &lateDown2Y[1]}) bendSettle(*v);
        for (int c = 0; c < 2; ++c) {
            if (std::fabs(dcOut[c]) < kTiny) dcOut[c] = 0.f;
            if (std::fabs(dcIn[c]) < kTiny) dcIn[c] = 0.f;
        }
    }
    float loudest() const {
        float most = 0.f;
        for (int s = 0; s < 2; ++s) {
            most = std::fmax(most, std::fmax(std::fmax(bendLoudest(upY[s]), bendLoudest(downY[s])), std::fmax(bendLoudest(lateUpY[s]), bendLoudest(lateDownY[s]))));
            if (Times == 4)
                most = std::fmax(most, std::fmax(std::fmax(bendLoudest(up2Y[s]), bendLoudest(down2Y[s])), std::fmax(bendLoudest(lateUp2Y[s]), bendLoudest(lateDown2Y[s]))));
        }
        for (int c = 0; c < 2; ++c) most = std::fmax(most, std::fmax(std::fmax(std::fabs(dcIn[c]), std::fabs(dcOut[c])), std::fabs(halfOut[c])));
        return most;
    }

    // Up to the inner rate: {L, R, L, R...} in time. Twice: one stage pair on {l, r, l, r} (halfband.hpp's two
    // chains, side by side). Four times: each of those two points again through the inner pair, one after the other.
    // (Public for CROSS, which joins two waves up there: cross.cpp.)
    static void up(float l, float r, float* p, BendF4* x, BendF4* y, BendF4* x2, BendF4* y2) {
        const BendF4 two = bendStage(bendStage(BendF4{l, r, l, r}, x[0], y[0], upK(0)), x[1], y[1], upK(1));
        if (Times == 2) {
            p[0] = two[0], p[1] = two[1], p[2] = two[2], p[3] = two[3];
            return;
        }
        for (int k = 0; k < 2; ++k) {
            const BendF4 four = bendStage(bendStage(BendF4{two[2 * k], two[2 * k + 1], two[2 * k], two[2 * k + 1]}, x2[0], y2[0], upK(0)), x2[1], y2[1], upK(1));
            p[4 * k] = four[0], p[4 * k + 1] = four[1], p[4 * k + 2] = four[2], p[4 * k + 3] = four[3];
        }
    }
    static void down(const float* p, float& outL, float& outR, BendF4* x, BendF4* y, BendF4* x2, BendF4* y2) {
        BendF4 two;
        if (Times == 2) {
            two = BendF4{p[0], p[1], p[2], p[3]};
        } else {
            for (int k = 0; k < 2; ++k) {
                const BendF4 a = bendStage(bendStage(BendF4{p[4 * k], p[4 * k + 1], p[4 * k + 2], p[4 * k + 3]}, x2[0], y2[0], downK(0)), x2[1], y2[1], downK(1));
                two[2 * k] = 0.5f * (a[0] + a[2]), two[2 * k + 1] = 0.5f * (a[1] + a[3]);
            }
        }
        const BendF4 a = bendStage(bendStage(two, x[0], y[0], downK(0)), x[1], y[1], downK(1));
        outL = 0.5f * (a[0] + a[2]), outR = 0.5f * (a[1] + a[3]);
    }

private:
    void centre(float& l, float& r, float keep) {
        dcOut[0] = l - dcIn[0] + keep * dcOut[0], dcIn[0] = l, l = dcOut[0];
        dcOut[1] = r - dcIn[1] + keep * dcOut[1], dcIn[1] = r, r = dcOut[1];
    }
};
using Shaper = ShaperT<2>;
using Shaper4 = ShaperT<4>;
inline float dcKeep(float rate) { return 1.f - 6.2831853f * kBendDcHz / rate; }

// A sine, 32 points: what a curve's level is evened out by.
struct BendSines {
    float v[32];
    BendSines() {
        for (int k = 0; k < 32; ++k) v[k] = std::sin(6.2831853f * (static_cast<float>(k) + 0.5f) / 32.f);
    }
};
inline const BendSines kBendSines;
// THE FAMILY'S LEVEL RULE (drive-quality.md): a sine at kBendReference comes out as loud as it went in, at every
// DRIVE (and TYPE, SYMMETRY), once it is back on centre. FUZZ matches a smaller one (kFuzzReference): a fuzz
// brings everything to about one level, so the level it brings it to is where it is matched.
constexpr float kBendReference = 0.5f;

// What to scale `bend`'s output by so that the reference sine comes out as loud as it went in (once it is
// back on centre). Never more than kBendMostLevel (a curve that lets almost nothing of it through, FUZZ's
// GATE at its top, is not made up from nothing), and 1 if it comes out as nothing at all.
constexpr float kBendMostLevel = 4.f;
template <class Bend>
float bendLevel(const Bend& bend, float reference = kBendReference) {
    float sum = 0.f, squares = 0.f;
    for (float s : kBendSines.v) {
        const float y = bend(reference * s);
        sum += y;
        squares += y * y;
    }
    const float mean = sum / 32.f, power = squares / 32.f - mean * mean;
    if (!(power > 1e-8f)) return 1.f;
    const float level = reference * 0.70710678f / std::sqrt(power);
    return level < kBendMostLevel ? level : kBendMostLevel;
}

// A one-pole low-pass's number for a corner in hertz (held under 0.45 of the rate).
inline float onePole(float hz, float rate) { return 1.f - std::exp(-6.2831853f * (hz > 0.45f * rate ? 0.45f * rate : hz) / rate); }

} // namespace fx
} // namespace apotheca
