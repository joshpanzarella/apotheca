#pragma once
// THE PHONE'S TOUCH, ONE STANDARD A KIND (docs/plans/iphone-hardware-look.md section 2; docs/dev/ios.md, "Touch on
// the panel"). The rules a finger follows on each kind of part, with no SDL: each part is fed Down, Move (and, for a
// switch, the time passing) and Up, with a place in the panel's LOGICAL pixels and the time in ms, and gives back what
// changed and the CUES it would be felt by (platform::feel turns them into the Taptic Engine's clicks).
//
// The first rule: A PLAIN TAP NEVER CHANGES A SWITCH, A FADER, A KNOB OR A SELECTOR. Only a button acts on a tap,
// because a real button does. (Owner, 2026-12-03: "a click and hold for a switch that you then push up or down, no
// single click to toggle".)
//
//   kind       grab                         move                                  let go           tap / double tap
//   switch     down and still for kSwitchHoldMs  push up (on) or down (off); past     before the middle:  nothing / nothing
//                                           kSwitchThrowPoints it snaps over       springs back
//   fader      down: the cap lifts, it      sideways, kLogicalPerDb a step, from   it stays         nothing / the usual value
//              never jumps to the finger    where the cap was; holds at the usual
//   knob       down                         up is more, a sweep in kKnobSweepPoints; it stays         nothing / the usual value
//                                           sideways past kKnobFineAwayPoints: a quarter
//   selector   down                         up and down, a stop every kSelectorStopPoints   it stays  nothing / nothing
//   button     down: it ACTS on the way down                                       it rises         presses / two presses
//
// The finger owns what it holds: when a button changes the same value mid-hold (the mixer card, automation playing),
// the change takes effect and the drag carries on from the new value, so nothing jumps (each Move is told the value
// as it stands now).
//
// The numbers the owner has not settled (the plan's section 6, question 5) are the plan's defaults, each one constant.

#include <cmath>
#include <cstdint>

namespace apotheca {
namespace gesture {

using Ms = std::uint32_t;
// The time from `then` to `now`; a clock that reads behind it (a still's clock is behind SDL's, which stamps the touch)
// is no time at all, never a wrap to 49 days.
inline Ms since(Ms now, Ms then) { return now >= then ? now - then : 0; }

// What a finger feels. In the order of platform::Feel (platform.hpp).
enum class Cue : unsigned char { Grab, Detent, Throw, EndStop, Press, Release };
constexpr int kCueKinds = 6;

// The cues of one event (a handful at most: no allocation).
struct Cues {
    static constexpr int kMost = 8;
    Cue list[kMost] = {};
    int count = 0;
    void add(Cue c) {
        if (count < kMost) list[count++] = c;
    }
    int countOf(Cue c) const {
        int n = 0;
        for (int i = 0; i < count; ++i) n += list[i] == c ? 1 : 0;
        return n;
    }
    bool has(Cue c) const { return countOf(c) > 0; }
};

// ---- the numbers ---------------------------------------------------------------------------------------------------
// The 16 Pro has 3 real pixels a point (iOS's unit for a finger's room); the panel has 2.5 a logical pixel.
constexpr float kLogicalPerPoint = 3.f / 2.5f;
constexpr float points(float p) { return p * kLogicalPerPoint; }

constexpr float kTapSlop = 4.f;          // logical: a finger moved further is a drag (or a swipe), not a tap
constexpr Ms kDoubleTapMs = 350;         // between two taps' downs
constexpr Ms kSwitchHoldMs = 150;        // OPEN (q5): a switch is in hand after this long down and still
constexpr float kSwitchThrowPoints = 12.f; // OPEN (q5): the push that snaps a switch over (the lever's middle)
constexpr float kSelectorStopPoints = 24.f; // OPEN (q5): a selector's stop (Rack's 50 pixels are ~70 points: too far for a thumb)
constexpr float kKnobSweepPoints = 200.f;   // a knob's whole sweep, up and down
constexpr float kKnobFineAwayPoints = 40.f; // the finger this far sideways from where it went down: the fine move
constexpr float kKnobFineSpeed = 0.25f;     // ...at a quarter of the speed
constexpr float kFaderDetentHold = 3.f;     // logical: a fader's cap holds at its usual value for this much more travel
constexpr Ms kDetentGapMs = 25;             // at most one detent felt in this long (faster ones are mush)

// Two taps on the same thing (`id`) within kDoubleTapMs of each other's downs.
struct DoubleTap {
    int lastId = -1;
    Ms lastAt = 0;
    // A tap went down at `downAt` on `id` and came up a tap: true if it is the second of two (then forgotten).
    bool tapped(int id, Ms downAt) {
        if (lastId == id && downAt - lastAt <= kDoubleTapMs) {
            lastId = -1;
            return true;
        }
        lastId = id, lastAt = downAt;
        return false;
    }
    void forget() { lastId = -1; }
};

// At most one detent each kDetentGapMs (the rest are let through as they are: a throw is never lost).
struct FeelPacer {
    bool any = false;
    Ms lastDetent = 0;
    bool allow(Cue c, Ms now) {
        if (c != Cue::Detent) return true;
        if (any && now - lastDetent < kDetentGapMs) return false;
        any = true, lastDetent = now;
        return true;
    }
};

inline float distance(float dx, float dy) { return std::sqrt(dx * dx + dy * dy); }

// ---- a fader: a whole number of steps (the mixer's dB), dragged sideways ----------------------------------------------
class FaderGesture {
public:
    struct Result {
        bool changed = false;
        int value = 0;
        Cues cues;
    };
    float perStep = 5.f;                // logical a step
    int least = -40, most = 6, usual = 0; // its ends and its usual value (a double tap; the detent)
    float detentHold = kFaderDetentHold;

    bool held() const { return held_; }
    int id() const { return held_ ? id_ : -1; }

    Result down(int id, float x, float y, Ms now, int value) {
        Result r;
        held_ = true, moved_ = false, id_ = id;
        downX_ = x, downY_ = y, downAt_ = now;
        rebase(value, x);
        r.value = value;
        r.cues.add(Cue::Grab); // the cap lifts
        return r;
    }
    // `value`: the fader's value as it stands now (a button may have moved it mid-hold).
    Result move(float x, float y, int value) {
        Result r;
        r.value = value;
        if (!held_) return r;
        if (value != last_) rebase(value, x); // the finger owns it: the drag carries on from the new value
        if (std::fabs(x - downX_) > kTapSlop || std::fabs(y - downY_) > kTapSlop) moved_ = true;
        if (!moved_) return r;
        int v = valueAt(startPos_ + (x - startX_));
        v = v < least ? least : (v > most ? most : v);
        if (v != value) {
            r.changed = true;
            if (v == usual || (v - usual) * (value - usual) < 0) r.cues.add(Cue::Detent); // landed on the usual value, or crossed it
            if (v == least || v == most) r.cues.add(Cue::EndStop);
        }
        r.value = last_ = v;
        return r;
    }
    Result up(float x, float y, int value) {
        Result r = move(x, y, value);
        if (!held_) return r;
        held_ = false;
        if (moved_) {
            taps_.forget();
        } else if (taps_.tapped(id_, downAt_) && value != usual) { // a double tap: the usual value
            r.changed = true, r.value = last_ = usual;
            r.cues.add(Cue::Detent);
        }
        return r;
    }
    void cancel() { held_ = false; }

    // Where a value sits on the cap's travel (logical, the usual value at 0), and back: the usual value holds for
    // `detentHold` more travel above it.
    float positionOf(int v) const {
        const float p = static_cast<float>(v - usual) * perStep;
        return v > usual ? p + detentHold : p;
    }
    int valueAt(float pos) const {
        float steps = pos < 0.f ? pos / perStep : (pos <= detentHold ? 0.f : (pos - detentHold) / perStep);
        return usual + static_cast<int>(std::lround(steps));
    }

private:
    bool held_ = false, moved_ = false;
    int id_ = -1, last_ = 0;
    float downX_ = 0.f, downY_ = 0.f, startX_ = 0.f, startPos_ = 0.f;
    Ms downAt_ = 0;
    DoubleTap taps_;
    void rebase(int value, float x) { last_ = value, startPos_ = positionOf(value), startX_ = x; }
};

// ---- a switch: held, then pushed up (on) or down (off) ---------------------------------------------------------------
class SwitchGesture {
public:
    struct Result {
        bool changed = false;
        bool on = false;
        Cues cues;
    };
    enum class State { Idle, Waiting, Held, Swiped };

    State state() const { return state_; }
    bool held() const { return state_ == State::Held; }
    bool on() const { return on_; }
    // Where the lever is drawn: -1 down (off) to 1 up (on); while held it follows the finger to the middle (0).
    float lever() const {
        if (state_ != State::Held) return on_ ? 1.f : -1.f;
        // (Never past the middle: a push that far has thrown it, and the throw moves the anchor to the finger.)
        const float throwL = points(kSwitchThrowPoints), off = anchorY_ - lastY_; // up is more
        if (on_) return 1.f + (off > 0.f ? 0.f : off) / throwL;
        return -1.f + (off < 0.f ? 0.f : off) / throwL;
    }

    Result down(float x, float y, Ms now, bool on) {
        Result r;
        state_ = State::Waiting, on_ = on;
        downX_ = x, downY_ = y, downAt_ = now, anchorY_ = lastY_ = y;
        r.on = on;
        return r;
    }
    // The time passing with the finger still (a pass with no event): it may be in hand now.
    Result tick(Ms now) {
        Result r;
        grabIfDue(now, r);
        r.on = on_;
        return r;
    }
    Result move(float x, float y, Ms now) {
        Result r;
        if (state_ == State::Waiting) {
            if (distance(x - downX_, y - downY_) > kTapSlop && since(now, downAt_) < kSwitchHoldMs) state_ = State::Swiped; // a swipe: nothing
            else grabIfDue(now, r);
        }
        if (state_ == State::Held) {
            lastY_ = y;
            const float throwL = points(kSwitchThrowPoints), off = anchorY_ - y;
            if ((!on_ && off >= throwL) || (on_ && -off >= throwL)) { // past the middle: it snaps over
                on_ = !on_, anchorY_ = y;
                r.changed = true;
                r.cues.add(Cue::Throw);
            }
        }
        r.on = on_;
        return r;
    }
    // Let go: short of the middle it springs back; a tap, a swipe: nothing.
    Result up(float x, float y, Ms now) {
        Result r = move(x, y, now);
        state_ = State::Idle;
        r.on = on_;
        return r;
    }
    void adopt(bool on) { // a button threw it mid-hold
        if (on != on_) on_ = on, anchorY_ = lastY_;
    }

private:
    State state_ = State::Idle;
    bool on_ = false;
    float downX_ = 0.f, downY_ = 0.f, anchorY_ = 0.f, lastY_ = 0.f;
    Ms downAt_ = 0;
    void grabIfDue(Ms now, Result& r) {
        if (state_ == State::Waiting && since(now, downAt_) >= kSwitchHoldMs) {
            state_ = State::Held;
            r.cues.add(Cue::Grab);
        }
    }
};

// ---- a knob: up and down, a fine move sideways ----------------------------------------------------------------------
class KnobGesture {
public:
    struct Result {
        bool changed = false;
        float value = 0.f; // 0..1 (a stepped knob: one of its steps, k / (steps - 1))
        Cues cues;
    };
    int steps = 0;     // 0: smooth; 2 or more: that many values
    float usual = 0.f; // its usual value (a double tap; a smooth knob's detent)

    bool held() const { return held_; }

    Result down(int id, float x, float y, Ms now, float value) {
        Result r;
        held_ = true, moved_ = false, id_ = id;
        downX_ = x, downY_ = y, lastY_ = y, downAt_ = now;
        part_ = shown_ = held01(value);
        r.value = shown_;
        r.cues.add(Cue::Grab);
        return r;
    }
    Result move(float x, float y, float value) {
        Result r;
        r.value = value;
        if (!held_) return r;
        if (value != shown_) part_ = shown_ = held01(value); // the finger owns it: on from the new value
        if (std::fabs(x - downX_) > kTapSlop || std::fabs(y - downY_) > kTapSlop) moved_ = true;
        const float speed = std::fabs(x - downX_) > points(kKnobFineAwayPoints) ? kKnobFineSpeed : 1.f;
        const float was = part_;
        part_ += (lastY_ - y) * speed / points(kKnobSweepPoints); // up is more
        lastY_ = y;
        if (part_ <= 0.f || part_ >= 1.f) {
            part_ = part_ <= 0.f ? 0.f : 1.f;
            if (was != part_) r.cues.add(Cue::EndStop);
        }
        const float v = valueOf(part_);
        if (v != shown_) {
            r.changed = true;
            if (steps >= 2) {
                const int a = stepOf(shown_), b = stepOf(v);
                for (int k = a < b ? b - a : a - b; k > 0; --k) r.cues.add(Cue::Detent); // a tick a step
            } else if ((shown_ < usual) != (v < usual) || v == usual) {
                r.cues.add(Cue::Detent); // a smooth one: a tick at the usual value
            }
        }
        r.value = shown_ = v;
        return r;
    }
    Result up(float x, float y, float value) {
        Result r = move(x, y, value);
        if (!held_) return r;
        held_ = false;
        if (moved_) {
            taps_.forget();
        } else if (taps_.tapped(id_, downAt_) && shown_ != valueOf(usual)) {
            r.changed = true, r.value = shown_ = part_ = valueOf(usual);
            r.cues.add(Cue::Detent);
        }
        return r;
    }

    float valueOf(float part) const {
        if (steps < 2) return held01(part);
        return static_cast<float>(stepOf(part)) / static_cast<float>(steps - 1);
    }
    int stepOf(float part) const { return static_cast<int>(std::lround(held01(part) * static_cast<float>(steps - 1))); }

private:
    bool held_ = false, moved_ = false;
    int id_ = -1;
    float downX_ = 0.f, downY_ = 0.f, lastY_ = 0.f, part_ = 0.f, shown_ = 0.f;
    Ms downAt_ = 0;
    DoubleTap taps_;
    static float held01(float v) { return v != v ? 0.f : (v < 0.f ? 0.f : (v > 1.f ? 1.f : v)); }
};

// ---- a selector (the Shapetaker bar selector): up and down, a stop every kSelectorStopPoints ----------------------
class SelectorGesture {
public:
    struct Result {
        bool changed = false;
        int at = 0;
        Cues cues;
    };
    int stops = 2;

    bool held() const { return held_; }

    Result down(float y, int at) {
        Result r;
        held_ = true;
        rebase(at, y);
        r.at = at;
        return r;
    }
    Result move(float y, int at) {
        Result r;
        r.at = at;
        if (!held_) return r;
        if (at != at_) rebase(at, y);
        const float stop = points(kSelectorStopPoints);
        const int wanted = start_ + static_cast<int>((startY_ - y) / stop); // up is the next stop; a whole stop to move
        int to = wanted < 0 ? 0 : (wanted > stops - 1 ? stops - 1 : wanted);
        const bool past = wanted != to;
        if (past && !pastEnd_) r.cues.add(Cue::EndStop); // a bump at the end, once a push
        pastEnd_ = past;
        for (int k = to > at_ ? to - at_ : at_ - to; k > 0; --k) r.cues.add(Cue::Detent); // a click a stop
        r.changed = to != at_;
        r.at = at_ = to;
        return r;
    }
    Result up(float y, int at) {
        Result r = move(y, at);
        held_ = false;
        return r;
    }

private:
    bool held_ = false, pastEnd_ = false;
    int start_ = 0, at_ = 0;
    float startY_ = 0.f;
    void rebase(int at, float y) { start_ = at_ = at, startY_ = y, pastEnd_ = false; }
};

// ---- a button with travel: it acts on the way down, as the controller's own keys do ---------------------------------
class ButtonGesture {
public:
    struct Result {
        bool pressed = false, released = false;
        Cues cues;
    };
    bool down() const { return down_; }
    Result press() {
        Result r;
        if (down_) return r;
        down_ = true, r.pressed = true;
        r.cues.add(Cue::Press);
        return r;
    }
    Result release() {
        Result r;
        if (!down_) return r;
        down_ = false, r.released = true;
        r.cues.add(Cue::Release);
        return r;
    }

private:
    bool down_ = false;
};

} // namespace gesture
} // namespace apotheca
