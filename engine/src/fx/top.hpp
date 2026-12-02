#pragma once
// THE TURN-DOWN OF A TOP THAT SEES AHEAD: what LIMITER and MASTER's limiter side share (2026-12-02).
//
// Each sample the caller says how many dB the sample just in needs to come down (`need`, 0 for none), and gets back
// how many dB to turn down the sample `look` back, the one going out now. Nothing is ever turned down less than it
// needs, and the turn-down sets off `look` samples before a peak and slides there along an S-curve:
//
//   1. the need is held at its most over the look ahead, one sample more and the hold (SlidingMost), so it is never
//      let go between the peaks of a low note (the hold: 10 ms; LIMITER's notes say what it buys);
//   2. it lets go at the release speed, in dB, with a least speed so it ARRIVES at 0;
//   3. it is averaged twice, over two boxes of half the look ahead each, one after the other. One box of the whole
//      look ahead (LIMITER until 2026-12-02) is a straight ramp with a corner at each end; two of half are a ramp
//      whose speed rises and falls (an S, the corners rounded off), over the same 3 ms. The two together reach
//      back a + b - 1 = look samples, as the one box did, so a peak is in every average that reaches it, at its
//      full need: the turn-down is never less than it needs. (Only a rounding can be: the caller puts what is still
//      over the top on it.)
//
// The memory is the class's own (made with the effect), never on the audio thread. `Ring` is a power of two, more
// than `look` + 2; `HoldRing` more than `look` + `hold` + 2 (SlidingMost's rule).

#include "most.hpp"

namespace apotheca {
namespace fx {

template <int Ring, int HoldRing>
class TopTurn {
    static_assert(Ring > 4 && (Ring & (Ring - 1)) == 0, "a power of two");

public:
    // How far it looks ahead and how long a peak is held after it has played, in samples. Clears it.
    void setup(int look, int hold) {
        if (look < 2) look = 2;
        if (look > Ring - 2) look = Ring - 2;
        if (hold < 0) hold = 0;
        if (look + hold > HoldRing - 2) hold = HoldRing - 2 - look;
        look_ = look, hold_ = hold;
        a_ = (look + 1) / 2, b_ = look + 1 - a_; // (a_ + b_ - 1 = look: reaching back as far as one box of look did)
        invA_ = 1.f / static_cast<float>(a_), invB_ = 1.f / static_cast<float>(b_);
        clear();
    }
    // `release`: what the turn-down is multiplied by each sample as it lets go; `least`: dB it lets go at the least.
    void speed(float release, float least) { release_ = release, least_ = least; }
    int look() const { return look_; }

    float step(float need) {
        const float held = held_.push(need, static_cast<unsigned>(look_ + hold_));
        const float fallen = down_ * release_ - least_;
        down_ = held > fallen ? held : (fallen > 0.f ? fallen : 0.f);
        // The first box: the turn-down over the last a_ samples.
        const float leavingA = boxA_[(at_ - a_) & (Ring - 1)];
        boxA_[at_] = down_;
        sumA_ += static_cast<double>(down_) - static_cast<double>(leavingA);
        busyA_ += (down_ != 0.f ? 1 : 0) - (leavingA != 0.f ? 1 : 0);
        if (busyA_ == 0) sumA_ = 0.0; // exactly nothing to turn down: no rounding left over from before
        const float first = sumA_ > 0.0 ? static_cast<float>(sumA_) * invA_ : 0.f;
        // The second: the first's, over the last b_.
        const float leavingB = boxB_[(at_ - b_) & (Ring - 1)];
        boxB_[at_] = first;
        sumB_ += static_cast<double>(first) - static_cast<double>(leavingB);
        busyB_ += (first != 0.f ? 1 : 0) - (leavingB != 0.f ? 1 : 0);
        if (busyB_ == 0) sumB_ = 0.0;
        at_ = (at_ + 1) & (Ring - 1);
        return sumB_ > 0.0 ? static_cast<float>(sumB_) * invB_ : 0.f;
    }
    // Let go entirely, both boxes empty: what it holds is then a fresh one's (the hold holds nothing more than down_).
    bool still() const { return down_ == 0.f && busyA_ == 0 && busyB_ == 0; }
    void clear() {
        for (float& v : boxA_) v = 0.f;
        for (float& v : boxB_) v = 0.f;
        sumA_ = sumB_ = 0.0, busyA_ = busyB_ = 0, down_ = 0.f, at_ = 0;
        held_.clear();
    }

private:
    float boxA_[Ring] = {}, boxB_[Ring] = {};
    SlidingMost<HoldRing> held_;
    double sumA_ = 0.0, sumB_ = 0.0;
    int busyA_ = 0, busyB_ = 0, at_ = 0, look_ = 144, hold_ = 480, a_ = 72, b_ = 72;
    float down_ = 0.f, release_ = 0.f, least_ = 0.f, invA_ = 1.f / 72.f, invB_ = 1.f / 72.f;
};

} // namespace fx
} // namespace apotheca
