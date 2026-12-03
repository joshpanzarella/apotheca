#pragma once
// HOW THE PHONE'S PARTS MOVE BY THEMSELVES (docs/plans/iphone-hardware-look.md section 4; docs/dev/ios.md, "Motion").
// No SDL: each is a little state stepped by the time gone, so a test feeds it the clock.
//
//   Motor   a fader's cap moved by anything but the finger (a button, undo, automation playing): ONE SPEED, BRAKING
//           BY THE DISTANCE LEFT, LANDING EXACTLY, NEVER OVERSHOOTING; the first value seen is adopted, not travelled
//           to (the owner's motorised fader rules, written fresh here). The whole throw in about 280 ms, a tenth in 50.
//   Ease    anything that goes from where it is toward a target at a set pace, and never jumps: a lamp's warm-up and
//           fade (35 ms up, 180 down: an incandescent's), a switch's snap (40 ms) and spring back (80), a cap's lift
//           (60), a button's rise (50), a selector's turn (60). Turned the other way mid-way it carries on from where it
//           is, so a lamp under fast changes holds its light.
//
// Whatever moves by itself says so to the redraw: its drawn place is in SidePanel::readouts' motion (kStirMotion).

namespace apotheca {
namespace motion {

// A part of the throw (0..1) a second.
constexpr float kMotorTopSpeed = 4.f;     // the whole throw in a quarter of a second, before the brake
constexpr float kMotorBrakeSeconds = 0.02f; // near the end the speed is the distance left over this
constexpr float kMotorLeastSpeed = 1.f;   // ...but never slower: it lands
// The paces of the rest, in ms for the whole way (0 to 1).
constexpr float kLampUpMs = 35.f, kLampDownMs = 180.f;
constexpr float kSnapMs = 40.f, kSpringBackMs = 80.f;
constexpr float kLiftMs = 60.f, kButtonUpMs = 50.f, kSelectorTurnMs = 60.f;

class Motor {
public:
    bool started() const { return started_; }
    float at() const { return at_; }
    float target() const { return target_; }
    bool moving() const { return at_ != target_; }
    // Where it is to go. The first value it is ever given it simply takes.
    void set(float target) {
        if (!started_) started_ = true, at_ = target;
        target_ = target;
    }
    // Put there at once (a finger holds the cap: it goes where the finger takes it).
    void jump(float to) { started_ = true, at_ = target_ = to; }
    // `seconds` gone: toward the target at its speed, never past it.
    void advance(float seconds) {
        if (!(seconds > 0.f)) return; // (before a value: at 0, going to 0)
        const float left = target_ - at_, distance = left < 0.f ? -left : left;
        float speed = distance / kMotorBrakeSeconds;
        speed = speed > kMotorTopSpeed ? kMotorTopSpeed : (speed < kMotorLeastSpeed ? kMotorLeastSpeed : speed);
        const float step = speed * seconds;
        if (step >= distance) at_ = target_; // lands exactly
        else at_ += left < 0.f ? -step : step;
    }

private:
    bool started_ = false;
    float at_ = 0.f, target_ = 0.f;
};

// From where it is toward 0 or 1, the whole way in `upMs` going up and `downMs` going down.
class Ease {
public:
    explicit Ease(float upMs = kLiftMs, float downMs = kLiftMs, float at = 0.f) : upMs_(upMs), downMs_(downMs), at_(at) {}
    float at() const { return at_; }
    void put(float at) { at_ = at < 0.f ? 0.f : (at > 1.f ? 1.f : at); }
    // `ms` gone, going toward `target` (0..1).
    void advance(float target, float ms) {
        if (!(ms > 0.f)) return;
        if (target > at_) {
            at_ += ms / upMs_; // (no pace: infinite, held to the target)
            if (at_ > target) at_ = target;
        } else {
            at_ -= ms / downMs_;
            if (at_ < target) at_ = target;
        }
    }

private:
    float upMs_, downMs_, at_;
};

inline Ease lamp() { return Ease(kLampUpMs, kLampDownMs); }

// A part that is put somewhere at once (a finger has it) or sent travelling at a pace chosen for the move: a switch's
// lever (0 down, 1 up) snapping over (kSnapMs) or springing back (kSpringBackMs), a button's travel (1 down) rising
// (kButtonUpMs), a selector's bar turning a stop (kSelectorTurnMs a stop: its place is in stops). It never passes
// where it is going and lands there exactly; sent elsewhere mid-way it carries on from where it is.
class Travel {
public:
    explicit Travel(float at = 0.f) : at_(at), target_(at) {}
    float at() const { return at_; }
    float target() const { return target_; }
    bool moving() const { return at_ != target_; }
    void put(float at) { at_ = target_ = at; }
    // Toward `target`, a whole unit of travel in `paceMs` (0 or less: there at the next advance).
    void toward(float target, float paceMs) { target_ = target, paceMs_ = paceMs; }
    void advance(float ms) {
        if (!(ms > 0.f) || at_ == target_) return;
        const float step = paceMs_ > 0.f ? ms / paceMs_ : 1e9f;
        if (target_ > at_) at_ = at_ + step >= target_ ? target_ : at_ + step;
        else at_ = at_ - step <= target_ ? target_ : at_ - step;
    }

private:
    float at_, target_;
    float paceMs_ = 0.f;
};

} // namespace motion
} // namespace apotheca
