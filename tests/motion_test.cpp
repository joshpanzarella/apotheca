// How the phone's parts move by themselves (app/motion.hpp; docs/plans/iphone-hardware-look.md section 4). No SDL.
//
//   - the motor: adopts the first value; lands exactly and never overshoots, from any distance, at any pass length;
//     the whole throw in about 280 ms and a tenth in about 50; one speed in the middle; a finger's jump;
//   - an ease: its two paces, never past its target, turned round mid-way it carries on from where it is (a lamp
//     under fast changes holds its light).

#include <cmath>
#include <cstdio>
#include <initializer_list>

#include "motion.hpp"

using namespace apotheca::motion;

static int failures = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);    \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

namespace {

bool near(float a, float b, float within = 1e-5f) { return std::fabs(a - b) <= within; }

// How long (ms, in passes of `stepMs`) the motor takes from `from` to `to`; checks it never overshoots on the way.
int travel(float from, float to, float stepMs, bool* overshot) {
    Motor m;
    m.set(from);
    m.set(to);
    int ms = 0;
    float last = from;
    while (m.moving() && ms < 10000) {
        m.advance(stepMs / 1000.f);
        ms += static_cast<int>(stepMs);
        const float a = m.at();
        if ((to > from && (a > to || a < last)) || (to < from && (a < to || a > last))) *overshot = true;
        last = a;
    }
    if (m.at() != to) *overshot = true; // (landed exactly, to the bit)
    return ms;
}

void testMotor() {
    CHECK(near(kMotorTopSpeed, 4.f) && near(kMotorBrakeSeconds, 0.02f) && near(kMotorLeastSpeed, 1.f));
    { // the first value seen is adopted, not travelled to
        Motor m;
        CHECK(!m.started() && !m.moving());
        m.advance(0.1f); // nothing before it has a value
        CHECK(!m.started() && m.at() == 0.f);
        m.set(0.7f);
        CHECK(m.started() && m.at() == 0.7f && !m.moving());
        m.set(0.2f); // the next one is travelled to
        CHECK(m.moving() && m.at() == 0.7f && m.target() == 0.2f);
        m.advance(0.f);
        m.advance(-1.f);
        m.advance(std::nanf(""));
        CHECK(m.at() == 0.7f); // no time, or no sense: no move
        m.advance(0.01f);
        CHECK(near(m.at(), 0.66f)); // top speed: 4 a second
        m.jump(0.5f); // a finger: there at once
        CHECK(m.at() == 0.5f && m.target() == 0.5f && !m.moving());
        Motor fresh;
        fresh.jump(0.3f);
        CHECK(fresh.started() && fresh.at() == 0.3f);
    }
    { // how long: the whole throw in about 280 ms, a tenth in about 50 (1 ms passes)
        bool over = false;
        const int whole = travel(0.f, 1.f, 1.f, &over), down = travel(1.f, 0.f, 1.f, &over), tenth = travel(0.4f, 0.5f, 1.f, &over);
        std::printf("  the motor: the whole throw %d ms, a tenth %d ms\n", whole, tenth);
        CHECK(whole >= 260 && whole <= 300);
        CHECK(down == whole);
        CHECK(tenth >= 40 && tenth <= 60);
        CHECK(!over);
    }
    { // never past it, and exactly there, whatever the pass (the phone's 8 ms, the desk's 16, a slow one's 100)
        bool over = false;
        for (float step : {1.f, 8.f, 16.f, 33.f, 100.f, 500.f})
            for (float from : {0.f, 0.13f, 0.5f, 0.97f, 1.f})
                for (float to : {0.f, 0.0001f, 0.33f, 0.5f, 1.f})
                    if (from != to) travel(from, to, step, &over);
        CHECK(!over);
    }
    { // the brake: slower as it nears, but one speed through the middle
        Motor m;
        m.set(0.f), m.set(1.f);
        m.advance(0.05f);
        CHECK(near(m.at(), 0.2f));
        m.advance(0.05f);
        CHECK(near(m.at(), 0.4f)); // the same in each 50 ms in the middle
        Motor b;
        b.set(0.f), b.set(0.05f);
        b.advance(0.001f);
        CHECK(near(b.at(), 0.0025f)); // 0.05 left: 2.5 a second
        Motor c;
        c.set(0.f), c.set(0.01f);
        c.advance(0.001f);
        CHECK(near(c.at(), 0.001f)); // 0.01 left: never under 1 a second
    }
}

void testEase() {
    CHECK(near(kLampUpMs, 35.f) && near(kLampDownMs, 180.f) && near(kSnapMs, 40.f) && near(kSpringBackMs, 80.f));
    CHECK(near(kLiftMs, 60.f) && near(kButtonUpMs, 50.f) && near(kSelectorTurnMs, 60.f));
    Ease l = lamp();
    CHECK(l.at() == 0.f);
    l.advance(1.f, 17.5f);
    CHECK(near(l.at(), 0.5f)); // half way up in half its 35 ms
    l.advance(1.f, 100.f);
    CHECK(l.at() == 1.f); // never past
    l.advance(0.f, 90.f);
    CHECK(near(l.at(), 0.5f)); // down in 180
    // turned round mid-way: from where it is, never a jump (it holds its light)
    l.advance(1.f, 7.f);
    CHECK(near(l.at(), 0.7f));
    l.advance(0.f, 0.f);
    l.advance(0.f, -5.f);
    l.advance(0.f, std::nanf(""));
    CHECK(near(l.at(), 0.7f));
    l.advance(0.f, 400.f);
    CHECK(l.at() == 0.f);
    // toward a middle target from either side
    Ease e(100.f, 200.f);
    e.advance(0.3f, 1000.f);
    CHECK(near(e.at(), 0.3f));
    e.put(1.f);
    e.advance(0.3f, 1000.f);
    CHECK(near(e.at(), 0.3f));
    e.put(5.f);
    CHECK(e.at() == 1.f);
    e.put(-5.f);
    CHECK(e.at() == 0.f);
    Ease now(0.f, 0.f);
    now.advance(1.f, 1.f);
    CHECK(now.at() == 1.f); // no pace: at once
    now.advance(0.f, 1.f);
    CHECK(now.at() == 0.f);
    Ease lift;
    lift.advance(1.f, 30.f);
    CHECK(near(lift.at(), 0.5f)); // the lift's 60 ms
}

} // namespace

int main() {
    testMotor();
    testEase();
    std::printf(failures ? "motion_test: %d FAILED\n" : "motion_test: all passed\n", failures);
    return failures ? 1 : 0;
}
