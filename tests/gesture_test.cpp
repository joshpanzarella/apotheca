// The phone's touch rules (app/touch_gesture.hpp; docs/plans/iphone-hardware-look.md section 2): one standard a kind.
// No SDL: the header is pure rules, so this program is built without it.
//
//   - a plain tap never changes a switch, a fader, a knob or a selector; a button acts on the way down;
//   - a switch: held still for kSwitchHoldMs, then pushed past kSwitchThrowPoints; a swipe before the hold does
//     nothing; short of the middle it springs back; the lever follows the finger to the middle;
//   - a fader: from where the cap was, never jumping; a hold at the usual value; its ends; a double tap; the finger
//     carries on from a value a button changed mid-hold;
//   - a knob: up is more, a sweep in kKnobSweepPoints, a quarter as fast sideways; a stepped one ticks a step;
//   - a selector: a stop every kSelectorStopPoints, a click each, a bump at an end once a push;
//   - the cues each gives, and the pacer that lets one detent through each kDetentGapMs.

#include <cmath>
#include <cstdio>

#include "touch_gesture.hpp"

using namespace apotheca::gesture;

static int failures = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);    \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

namespace {

bool near(float a, float b, float within = 1e-4f) { return std::fabs(a - b) <= within; }

void testNumbers() {
    CHECK(near(kLogicalPerPoint, 1.2f));
    CHECK(near(points(10.f), 12.f));
    CHECK(kSwitchHoldMs == 150);
    CHECK(near(kSwitchThrowPoints, 12.f));
    CHECK(near(kSelectorStopPoints, 24.f));
    CHECK(near(kKnobSweepPoints, 200.f));
    CHECK(kDoubleTapMs == 350);
    CHECK(near(kTapSlop, 4.f) && near(kKnobFineSpeed, 0.25f) && near(kKnobFineAwayPoints, 40.f) && near(kFaderDetentHold, 3.f));
    CHECK(kDetentGapMs == 25);
    Cues c;
    CHECK(c.count == 0 && !c.has(Cue::Grab));
    c.add(Cue::Detent), c.add(Cue::Detent), c.add(Cue::Throw);
    CHECK(c.count == 3 && c.countOf(Cue::Detent) == 2 && c.has(Cue::Throw) && !c.has(Cue::Grab));
    for (int i = 0; i < 20; ++i) c.add(Cue::Press);
    CHECK(c.count == Cues::kMost); // never past its room
}

// ---- a switch -------------------------------------------------------------------------------------------------------
void testSwitch() {
    const float throwL = points(kSwitchThrowPoints);
    { // a tap: nothing, however long ago the last one was
        SwitchGesture s;
        CHECK(!s.down(50.f, 100.f, 1000, false).changed);
        CHECK(s.state() == SwitchGesture::State::Waiting);
        const SwitchGesture::Result r = s.up(50.f, 100.f, 1040);
        CHECK(!r.changed && !r.on && r.cues.count == 0);
        CHECK(!s.on() && s.state() == SwitchGesture::State::Idle);
    }
    { // a swipe (moved before it is held): nothing, even when pushed far and held on
        SwitchGesture s;
        s.down(50.f, 100.f, 1000, false);
        SwitchGesture::Result r = s.move(50.f, 100.f - kTapSlop - 1.f, 1050);
        CHECK(s.state() == SwitchGesture::State::Swiped && !r.changed);
        r = s.move(50.f, 100.f - 3.f * throwL, 1400);
        CHECK(!r.changed && !s.on() && r.cues.count == 0);
        CHECK(near(s.lever(), -1.f));
        s.up(50.f, 60.f, 1500);
        CHECK(!s.on());
    }
    { // a little wobble within the slop is still "still"
        SwitchGesture s;
        s.down(50.f, 100.f, 1000, false);
        CHECK(s.move(50.f + kTapSlop, 100.f, 1050).cues.count == 0);
        CHECK(s.state() == SwitchGesture::State::Waiting);
    }
    { // a clock that reads behind the touch's (a still's): no time gone, never a wrap to 49 days
        SwitchGesture s;
        s.down(50.f, 100.f, 1000, false);
        CHECK(!s.tick(990).cues.has(Cue::Grab) && !s.held());
        CHECK(s.tick(1000 + kSwitchHoldMs).cues.has(Cue::Grab));
        SwitchGesture w;
        w.down(50.f, 100.f, 1000, false);
        w.move(50.f, 100.f - kTapSlop - 1.f, 980);
        CHECK(w.state() == SwitchGesture::State::Swiped); // a quick move is a swipe, however the clocks read
        CHECK(since(990, 1000) == 0 && since(1000, 990) == 10 && since(5, 5) == 0);
    }
    { // held: the grab comes at kSwitchHoldMs, by the clock alone, once
        SwitchGesture s;
        s.down(50.f, 100.f, 1000, false);
        CHECK(!s.tick(1000 + kSwitchHoldMs - 1).cues.has(Cue::Grab));
        CHECK(!s.held());
        const SwitchGesture::Result g = s.tick(1000 + kSwitchHoldMs);
        CHECK(g.cues.countOf(Cue::Grab) == 1 && s.held());
        CHECK(!s.tick(1000 + kSwitchHoldMs + 50).cues.has(Cue::Grab));
        // pushed up toward the middle: the lever follows, nothing thrown yet
        SwitchGesture::Result r = s.move(50.f, 100.f - throwL / 2.f, 1200);
        CHECK(!r.changed && !s.on());
        CHECK(near(s.lever(), -0.5f));
        r = s.move(50.f, 100.f - (throwL - 0.01f), 1210);
        CHECK(!r.changed);
        // past the middle: it snaps over, a firm click
        r = s.move(50.f, 100.f - throwL, 1220);
        CHECK(r.changed && r.on && s.on());
        CHECK(r.cues.countOf(Cue::Throw) == 1);
        CHECK(near(s.lever(), 1.f));
        // further up: nothing more (it is thrown)
        r = s.move(50.f, 100.f - 3.f * throwL, 1230);
        CHECK(!r.changed && r.cues.count == 0 && near(s.lever(), 1.f));
        // back down within the same hold: nothing until the finger is back where it threw it (as a lever under a
        // finger that went on past it), then it follows, and throws back past the middle
        r = s.move(50.f, 100.f - 2.f * throwL, 1235);
        CHECK(!r.changed && near(s.lever(), 1.f));
        r = s.move(50.f, 100.f - throwL + throwL / 4.f, 1240);
        CHECK(!r.changed && near(s.lever(), 0.75f));
        r = s.move(50.f, 100.f, 1250);
        CHECK(r.changed && !r.on && r.cues.has(Cue::Throw));
        r = s.up(50.f, 100.f, 1260);
        CHECK(!r.changed && !s.on() && !s.held());
    }
    { // exactly a throw, from 0 (no rounding): it throws
        SwitchGesture s;
        s.down(0.f, 0.f, 1000, false);
        s.tick(1200);
        CHECK(s.move(0.f, -throwL, 1210).changed);
    }
    { // a swipe stays a swipe: held still afterwards it is never grabbed
        SwitchGesture s;
        s.down(0.f, 0.f, 1000, false);
        s.move(0.f, -10.f, 1010);
        CHECK(!s.tick(1000 + 10 * kSwitchHoldMs).cues.has(Cue::Grab) && !s.held());
        CHECK(!s.move(0.f, -40.f, 1000 + 10 * kSwitchHoldMs).changed);
    }
    { // grabbed by a move that comes after the hold (no pass in between), and pushed down from on
        SwitchGesture s;
        s.down(50.f, 100.f, 1000, true);
        SwitchGesture::Result r = s.move(50.f, 100.f + throwL, 1000 + kSwitchHoldMs);
        CHECK(r.cues.has(Cue::Grab) && r.cues.has(Cue::Throw) && r.changed && !r.on);
    }
    { // let go short of the middle: it springs back
        SwitchGesture s;
        s.down(50.f, 100.f, 1000, false);
        s.tick(1200);
        s.move(50.f, 100.f - throwL * 0.9f, 1250);
        CHECK(near(s.lever(), -0.1f, 1e-3f));
        const SwitchGesture::Result r = s.up(50.f, 100.f - throwL * 0.9f, 1260);
        CHECK(!r.changed && !s.on() && near(s.lever(), -1.f));
        // pushed the wrong way (down, already off): nothing, the lever stays at its end
        s.down(50.f, 100.f, 2000, false);
        s.tick(2200);
        s.move(50.f, 100.f + 5.f * throwL, 2250);
        CHECK(!s.on() && near(s.lever(), -1.f));
        s.up(50.f, 100.f + 5.f * throwL, 2260);
    }
    { // on, held, nudged down a little: the lever comes down toward the middle
        SwitchGesture s;
        s.down(50.f, 100.f, 1000, true);
        s.tick(1200);
        s.move(50.f, 100.f + throwL / 4.f, 1250);
        CHECK(near(s.lever(), 0.75f));
        s.move(50.f, 100.f - throwL, 1260); // up, already on: stays at its end
        CHECK(near(s.lever(), 1.f) && s.on());
    }
    { // a button threw it mid-hold: the finger carries on from there
        SwitchGesture s;
        s.down(50.f, 100.f, 1000, false);
        s.tick(1200);
        s.move(50.f, 100.f - throwL / 2.f, 1210);
        s.adopt(true);
        CHECK(s.on() && near(s.lever(), 1.f));
        const SwitchGesture::Result r = s.move(50.f, 100.f - throwL / 2.f + throwL, 1220); // a whole throw down from there
        CHECK(r.changed && !r.on);
    }
}

// ---- a fader --------------------------------------------------------------------------------------------------------
FaderGesture mixer() {
    FaderGesture f;
    f.perStep = 5.f, f.least = -40, f.most = 6, f.usual = 0;
    return f;
}

void testFader() {
    { // where values sit: the usual one holds for kFaderDetentHold more
        const FaderGesture f = mixer();
        CHECK(near(f.positionOf(0), 0.f));
        CHECK(near(f.positionOf(-1), -5.f));
        CHECK(near(f.positionOf(1), 5.f + kFaderDetentHold));
        CHECK(f.valueAt(0.f) == 0 && f.valueAt(kFaderDetentHold) == 0);
        CHECK(f.valueAt(kFaderDetentHold + 2.4f) == 0 && f.valueAt(kFaderDetentHold + 2.6f) == 1);
        CHECK(f.valueAt(-2.4f) == 0 && f.valueAt(-2.6f) == -1);
        for (int v = -40; v <= 6; ++v) CHECK(f.valueAt(f.positionOf(v)) == v);
    }
    FaderGesture f = mixer();
    { // a tap: nothing; the cap lifts on the down
        const FaderGesture::Result d = f.down(1, 10.f, 10.f, 1000, -6);
        CHECK(d.cues.countOf(Cue::Grab) == 1 && !d.changed && f.held() && f.id() == 1);
        const FaderGesture::Result u = f.up(10.f + kTapSlop, 10.f, -6);
        CHECK(!u.changed && u.value == -6 && !f.held() && f.id() == -1);
    }
    { // a second tap soon after: the usual value, with a detent
        f.down(1, 10.f, 10.f, 1000 + kDoubleTapMs, -6);
        const FaderGesture::Result u = f.up(10.f, 10.f, -6);
        CHECK(u.changed && u.value == 0 && u.cues.has(Cue::Detent));
    }
    { // two taps too far apart: nothing
        f.down(2, 10.f, 10.f, 3000, -6), f.up(10.f, 10.f, -6);
        f.down(2, 10.f, 10.f, 3000 + kDoubleTapMs + 1, -6);
        CHECK(!f.up(10.f, 10.f, -6).changed);
        // a tap on another fader does not make a double with this one
        f.down(3, 10.f, 10.f, 3500, -6);
        CHECK(!f.up(10.f, 10.f, -6).changed);
        // nor does a double tap at the usual value change anything
        f.down(3, 10.f, 10.f, 3600, 0);
        CHECK(!f.up(10.f, 10.f, 0).changed);
        f.down(3, 10.f, 10.f, 3700, 0), f.up(10.f, 10.f, 0);
        f.down(3, 10.f, 10.f, 3750, 0);
        CHECK(!f.up(10.f, 10.f, 0).changed);
    }
    { // a finger moved up or down (not sideways) and let go is not a tap either
        f.down(5, 10.f, 10.f, 6000, -6);
        f.move(10.f, 10.f + kTapSlop + 1.f, -6);
        f.up(10.f, 10.f + kTapSlop + 1.f, -6);
        f.down(5, 10.f, 10.f, 6100, -6);
        CHECK(!f.up(10.f, 10.f, -6).changed);
    }
    { // a drag, then a tap: no double tap across a drag
        f.down(4, 10.f, 10.f, 5000, -6), f.up(10.f, 10.f, -6); // tap
        f.down(4, 10.f, 10.f, 5100, -6);
        f.move(30.f, 10.f, -6);
        f.up(30.f, 10.f, -2);
        f.down(4, 10.f, 10.f, 5200, -2);
        CHECK(!f.up(10.f, 10.f, -2).changed);
    }
    { // a drag: from where the cap was, never a jump; vertical moves change nothing
        f.down(1, 100.f, 50.f, 8000, -6);
        FaderGesture::Result r = f.move(100.f + kTapSlop, 50.f, -6);
        CHECK(!r.changed);
        r = f.move(100.f, 50.f + 40.f, -6);
        CHECK(!r.changed && r.value == -6); // moved (a drag now), but not sideways
        r = f.move(120.f, 80.f, -6);
        CHECK(r.changed && r.value == -2 && r.cues.count == 0);
        r = f.move(115.f, 80.f, -2); // back
        CHECK(r.changed && r.value == -3);
        // up to 0: a detent; through it: the hold
        r = f.move(130.f, 80.f, -3);
        CHECK(r.value == 0 && r.cues.countOf(Cue::Detent) == 1);
        r = f.move(130.f + kFaderDetentHold, 80.f, 0);
        CHECK(!r.changed && r.value == 0);
        r = f.move(130.f + kFaderDetentHold + 5.f, 80.f, 0);
        CHECK(r.changed && r.value == 1 && r.cues.count == 0);
        // to the top: a bump, and never past it
        r = f.move(500.f, 80.f, 1);
        CHECK(r.value == 6 && r.cues.countOf(Cue::EndStop) == 1);
        r = f.move(900.f, 80.f, 6);
        CHECK(!r.changed && r.value == 6 && r.cues.count == 0);
        // and down across 0 in one move: a detent (crossed), to the bottom: a bump
        r = f.move(100.f, 80.f, 6);
        CHECK(r.value == -6 && r.cues.countOf(Cue::Detent) == 1);
        r = f.move(-900.f, 80.f, -6);
        CHECK(r.value == -40 && r.cues.countOf(Cue::EndStop) == 1);
        r = f.up(-900.f, 80.f, -40);
        CHECK(!r.changed && !f.held());
    }
    { // a button changes the value mid-hold: it takes effect, and the drag carries on from it
        f.down(1, 100.f, 50.f, 9000, -6);
        f.move(110.f, 50.f, -6); // -4
        FaderGesture::Result r = f.move(110.f, 50.f, -20); // the mixer card moved it to -20
        CHECK(!r.changed && r.value == -20);
        r = f.move(120.f, 50.f, -20);
        CHECK(r.changed && r.value == -18);
        f.up(120.f, 50.f, -18);
    }
    { // a gesture not held: nothing
        FaderGesture g = mixer();
        CHECK(!g.move(500.f, 0.f, -3).changed);
        CHECK(!g.up(500.f, 0.f, -3).changed);
        g.down(0, 0.f, 0.f, 0, -3);
        g.cancel();
        CHECK(!g.held() && !g.move(500.f, 0.f, -3).changed);
    }
}

// ---- a knob ---------------------------------------------------------------------------------------------------------
void testKnob() {
    const float sweep = points(kKnobSweepPoints);
    { // a tap: nothing; up is more, a whole sweep in kKnobSweepPoints
        KnobGesture k;
        CHECK(k.down(0, 50.f, 300.f, 1000, 0.5f).cues.has(Cue::Grab));
        CHECK(!k.up(50.f, 300.f, 0.5f).changed);
        k.down(0, 50.f, 300.f, 3000, 0.5f);
        KnobGesture::Result r = k.move(50.f, 300.f - sweep / 4.f, 0.5f);
        CHECK(r.changed && near(r.value, 0.75f));
        r = k.move(50.f, 300.f, 0.75f);
        CHECK(near(r.value, 0.5f) && r.cues.countOf(Cue::Detent) == 0); // (usual 0: no tick in the middle)
        // sideways past kKnobFineAwayPoints: a quarter of the speed
        r = k.move(50.f + points(kKnobFineAwayPoints) + 1.f, 300.f - sweep / 4.f, 0.5f);
        CHECK(near(r.value, 0.5f + 0.25f * kKnobFineSpeed));
        // to the LEFT past it: a quarter too
        KnobGesture::Result left = k.move(50.f - points(kKnobFineAwayPoints) - 1.f, 300.f - sweep / 2.f, r.value);
        CHECK(near(left.value, 0.5f + 0.5f * kKnobFineSpeed));
        r = k.move(50.f + points(kKnobFineAwayPoints) + 1.f, 300.f - sweep / 4.f, left.value);
        CHECK(near(r.value, 0.5f + 0.25f * kKnobFineSpeed));
        // just inside it: full speed again
        r = k.move(50.f + points(kKnobFineAwayPoints) - 1.f, 300.f - sweep / 2.f, r.value);
        CHECK(near(r.value, 0.5f + 0.25f * kKnobFineSpeed + 0.25f));
        // to the top: a bump, once
        r = k.move(50.f, -2000.f, r.value);
        CHECK(near(r.value, 1.f) && r.cues.countOf(Cue::EndStop) == 1);
        r = k.move(50.f, -2100.f, 1.f);
        CHECK(!r.changed && r.cues.count == 0);
        // down to the bottom (the usual, 0): a bump and a tick
        r = k.move(50.f, 4000.f, 1.f);
        CHECK(near(r.value, 0.f) && r.cues.has(Cue::EndStop) && r.cues.has(Cue::Detent));
        k.up(50.f, 4000.f, 0.f);
        CHECK(!k.held());
    }
    { // a smooth knob ticks as it crosses its usual value, either way
        KnobGesture k;
        k.usual = 0.5f;
        k.down(0, 0.f, 0.f, 1000, 0.4f);
        KnobGesture::Result r = k.move(0.f, -sweep * 0.05f, 0.4f);
        CHECK(near(r.value, 0.45f) && r.cues.count == 0);
        r = k.move(0.f, -sweep * 0.2f, r.value);
        CHECK(near(r.value, 0.6f) && r.cues.countOf(Cue::Detent) == 1);
        r = k.move(0.f, sweep * 0.1f, r.value);
        CHECK(near(r.value, 0.3f) && r.cues.countOf(Cue::Detent) == 1);
        k.up(0.f, sweep * 0.1f, r.value);
        // a double tap: the usual value, with a tick
        k.down(0, 0.f, 0.f, 2000, 0.3f), k.up(0.f, 0.f, 0.3f);
        k.down(0, 0.f, 0.f, 2100, 0.3f);
        r = k.up(0.f, 0.f, 0.3f);
        CHECK(r.changed && near(r.value, 0.5f) && r.cues.has(Cue::Detent));
        // ...and not when it is there already, nor after a drag
        k.down(0, 0.f, 0.f, 3000, 0.5f), k.up(0.f, 0.f, 0.5f);
        k.down(0, 0.f, 0.f, 3100, 0.5f);
        CHECK(!k.up(0.f, 0.f, 0.5f).changed);
        k.down(0, 0.f, 0.f, 4000, 0.3f), k.up(0.f, 0.f, 0.3f); // a tap
        k.down(0, 0.f, 0.f, 4100, 0.3f);
        k.move(0.f, -sweep * 0.1f, 0.3f);
        k.up(0.f, -sweep * 0.1f, 0.4f);
        k.down(0, 0.f, 0.f, 4200, 0.4f);
        CHECK(!k.up(0.f, 0.f, 0.4f).changed);
        // a tap on another knob between: no double
        k.down(1, 0.f, 0.f, 5000, 0.3f), k.up(0.f, 0.f, 0.3f);
        k.down(2, 0.f, 0.f, 5100, 0.3f);
        CHECK(!k.up(0.f, 0.f, 0.3f).changed);
    }
    { // a stepped knob: its values, a tick a step
        KnobGesture k;
        k.steps = 5; // 0, .25, .5, .75, 1
        CHECK(near(k.valueOf(0.3f), 0.25f) && near(k.valueOf(0.4f), 0.5f) && k.stepOf(0.9f) == 4);
        CHECK(near(k.valueOf(std::nanf("")), 0.f) && near(k.valueOf(-3.f), 0.f) && near(k.valueOf(7.f), 1.f));
        k.down(0, 0.f, 0.f, 1000, 0.25f);
        KnobGesture::Result r = k.move(0.f, -sweep * 0.1f, 0.25f); // .35: still the second step
        CHECK(!r.changed && near(r.value, 0.25f));
        r = k.move(0.f, -sweep * 0.2f, 0.25f); // .45: the third
        CHECK(r.changed && near(r.value, 0.5f) && r.cues.countOf(Cue::Detent) == 1);
        r = k.move(0.f, -sweep * 0.7f, 0.5f); // .95: two steps at once, two ticks
        CHECK(near(r.value, 1.f) && r.cues.countOf(Cue::Detent) == 2);
        r = k.move(0.f, sweep * 0.3f, 1.f); // down to .0 (the part was .95, -.95 - ... held): four ticks and a bump
        CHECK(near(r.value, 0.f) && r.cues.countOf(Cue::Detent) == 4 && r.cues.countOf(Cue::EndStop) == 1);
    }
    { // one step is no steps: smooth; a value that is not a number is the start
        KnobGesture k;
        k.steps = 1;
        CHECK(near(k.valueOf(0.3f), 0.3f));
        CHECK(near(k.down(0, 0.f, 0.f, 1000, std::nanf("")).value, 0.f));
    }
    { // a button changed it mid-hold: on from there
        KnobGesture k;
        k.down(0, 0.f, 0.f, 1000, 0.2f);
        k.move(0.f, -sweep * 0.1f, 0.2f); // .3
        KnobGesture::Result r = k.move(0.f, -sweep * 0.1f, 0.8f);
        CHECK(near(r.value, 0.8f));
        r = k.move(0.f, -sweep * 0.2f, 0.8f);
        CHECK(near(r.value, 0.9f));
    }
    { // not held: nothing
        KnobGesture k;
        CHECK(!k.move(0.f, -500.f, 0.2f).changed && !k.up(0.f, -500.f, 0.2f).changed);
    }
}

// ---- a selector -----------------------------------------------------------------------------------------------------
void testSelector() {
    const float stop = points(kSelectorStopPoints);
    SelectorGesture s;
    s.stops = 3;
    CHECK(s.down(100.f, 0).cues.count == 0 && s.held());
    SelectorGesture::Result r = s.move(100.f - stop + 0.5f, 0); // not a whole stop
    CHECK(!r.changed && r.at == 0 && r.cues.count == 0);
    r = s.move(100.f - stop, 0);
    CHECK(r.changed && r.at == 1 && r.cues.countOf(Cue::Detent) == 1);
    r = s.move(100.f - 2.f * stop, 1);
    CHECK(r.at == 2 && r.cues.countOf(Cue::Detent) == 1 && !r.cues.has(Cue::EndStop));
    r = s.move(100.f - 3.f * stop, 2); // past the end: a bump, once
    CHECK(!r.changed && r.at == 2 && r.cues.countOf(Cue::EndStop) == 1);
    r = s.move(100.f - 5.f * stop, 2);
    CHECK(r.cues.count == 0);
    r = s.move(100.f, 2); // back down two stops at once: two clicks
    CHECK(r.at == 0 && r.cues.countOf(Cue::Detent) == 2);
    r = s.move(100.f + stop, 0); // past the other end
    CHECK(r.at == 0 && r.cues.countOf(Cue::EndStop) == 1);
    r = s.move(100.f, 0); // back in: and out again is a bump again
    r = s.move(100.f + stop, 0);
    CHECK(r.cues.countOf(Cue::EndStop) == 1);
    r = s.up(100.f + stop, 0);
    CHECK(!s.held() && r.at == 0);
    // a tap: nothing
    s.down(100.f, 1);
    r = s.up(100.f, 1);
    CHECK(!r.changed && r.at == 1 && r.cues.count == 0);
    // a value changed under the finger: on from there
    s.down(100.f, 0);
    s.move(100.f - stop, 0);
    r = s.move(100.f - stop, 2);
    CHECK(r.at == 2 && !r.changed);
    r = s.move(100.f - 2.01f * stop, 2);
    CHECK(r.at == 2 && r.cues.has(Cue::EndStop));
    s.up(0.f, 2);
    // not held: nothing
    CHECK(!s.move(-500.f, 0).changed);
}

// ---- a button -------------------------------------------------------------------------------------------------------
void testButton() {
    ButtonGesture b;
    CHECK(!b.down());
    ButtonGesture::Result r = b.press();
    CHECK(r.pressed && !r.released && b.down() && r.cues.countOf(Cue::Press) == 1); // on the way down
    r = b.press();
    CHECK(!r.pressed && r.cues.count == 0); // held: once
    r = b.release();
    CHECK(r.released && !r.pressed && !b.down() && r.cues.countOf(Cue::Release) == 1);
    r = b.release();
    CHECK(!r.released && r.cues.count == 0);
}

// ---- the pacer and the double tap -----------------------------------------------------------------------------------
void testPacer() {
    FeelPacer p;
    CHECK(p.allow(Cue::Detent, 0)); // the first, even at time 0
    CHECK(!p.allow(Cue::Detent, kDetentGapMs - 1));
    CHECK(p.allow(Cue::Throw, 1) && p.allow(Cue::EndStop, 2) && p.allow(Cue::Grab, 3)); // never held back
    CHECK(p.allow(Cue::Detent, kDetentGapMs));
    CHECK(!p.allow(Cue::Detent, kDetentGapMs + 10));
    CHECK(p.allow(Cue::Detent, 2 * kDetentGapMs + 10)); // from the last one let through
    DoubleTap d;
    CHECK(!d.tapped(1, 100));
    CHECK(d.tapped(1, 200));
    CHECK(!d.tapped(1, 300)); // after a pair, a third is a first
    CHECK(d.tapped(1, 400));
    CHECK(!d.tapped(1, 100));
    CHECK(d.tapped(1, 100 + kDoubleTapMs));
    CHECK(!d.tapped(1, 100 + kDoubleTapMs + 1)); // the pair forgotten: a third is a first
    CHECK(!d.tapped(2, 1000) && !d.tapped(3, 1010) && d.tapped(3, 1020));
    d.tapped(4, 2000);
    d.forget();
    CHECK(!d.tapped(4, 2010));
}

} // namespace

int main() {
    testNumbers();
    testSwitch();
    testFader();
    testKnob();
    testSelector();
    testButton();
    testPacer();
    std::printf(failures ? "gesture_test: %d FAILED\n" : "gesture_test: all passed\n", failures);
    return failures ? 1 : 0;
}
