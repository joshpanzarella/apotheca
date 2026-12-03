// How the phone's parts move by themselves (app/motion.hpp; docs/plans/iphone-hardware-look.md section 4). No SDL.
//
//   - the motor: adopts the first value; lands exactly and never overshoots, from any distance, at any pass length;
//     the whole throw in about 280 ms and a tenth in about 50; one speed in the middle; a finger's jump;
//   - an ease: its two paces, never past its target, turned round mid-way it carries on from where it is (a lamp
//     under fast changes holds its light);
//   - a travel (batch H5: a lever, a button's cap, a selector's bar): put at once, or sent at a pace; lands exactly,
//     never past, turned round mid-way from where it is;
//   - the scope's ring (scope_ring.hpp, the SCOPE's MASTER and INPUT): the newest samples, oldest first, the mean of a
//     frame's channels, round the end of the ring.

#include <cmath>
#include <cstdio>
#include <initializer_list>

#include "motion.hpp"
#include "scope_ring.hpp"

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

void testTravel() {
    Travel t;
    CHECK(t.at() == 0.f && t.target() == 0.f && !t.moving());
    t.toward(1.f, kSnapMs);
    CHECK(t.moving() && t.at() == 0.f && t.target() == 1.f);
    t.advance(10.f);
    CHECK(near(t.at(), 0.25f)); // a quarter of the snap's 40 ms
    t.advance(0.f), t.advance(-3.f), t.advance(std::nanf(""));
    CHECK(near(t.at(), 0.25f)); // no time, or no sense: no move
    t.advance(100.f);
    CHECK(t.at() == 1.f && !t.moving()); // lands exactly, never past
    t.toward(0.f, kSpringBackMs);
    t.advance(20.f);
    CHECK(near(t.at(), 0.75f)); // the spring back's 80 ms, downward
    t.toward(1.f, kSnapMs); // turned round: from where it is
    t.advance(5.f);
    CHECK(near(t.at(), 0.875f));
    t.advance(1000.f);
    CHECK(t.at() == 1.f);
    t.put(0.4f);
    CHECK(t.at() == 0.4f && !t.moving());
    t.toward(2.f, kSelectorTurnMs); // a selector's bar: more than one unit (a stop each)
    t.advance(90.f);
    CHECK(near(t.at(), 1.9f));
    t.advance(60.f);
    CHECK(t.at() == 2.f);
    t.toward(0.f, 0.f); // no pace: there at the next advance
    CHECK(t.at() == 2.f);
    t.advance(1.f);
    CHECK(t.at() == 0.f);
    Travel up(1.f);
    CHECK(up.at() == 1.f && !up.moving());
}

void testScopeRing() {
    apotheca::ScopeRing ring;
    float out[8];
    ring.read(out, 8);
    for (float v : out) CHECK(v == 0.f); // nothing written: silence
    CHECK(ring.written() == 0u);
    const float stereo[] = {1.f, 3.f, -2.f, 0.f, 0.5f, 0.5f};
    ring.write(stereo, 3, 2);
    CHECK(ring.written() == 3u);
    ring.read(out, 3);
    CHECK(out[0] == 2.f && out[1] == -1.f && out[2] == 0.5f); // a frame's mean, oldest first
    ring.read(out, 4);
    CHECK(out[0] == 0.f && out[1] == 2.f && out[3] == 0.5f); // (before the first: silence)
    const float mono[] = {7.f, 8.f};
    ring.write(mono, 2, 1);
    ring.read(out, 2);
    CHECK(out[0] == 7.f && out[1] == 8.f);
    ring.write(nullptr, 4, 1), ring.write(mono, 0, 1), ring.write(mono, 2, 0);
    CHECK(ring.written() == 5u); // (nothing to write: nothing written)
    // Round the ring's end: the newest kSize, the oldest gone.
    static float many[apotheca::ScopeRing::kSize + 100];
    for (int i = 0; i < apotheca::ScopeRing::kSize + 100; ++i) many[i] = static_cast<float>(i);
    ring.write(many, apotheca::ScopeRing::kSize + 100, 1);
    static float back[apotheca::ScopeRing::kSize + 50];
    ring.read(back, apotheca::ScopeRing::kSize + 50); // (asked for more than it keeps: it gives what it keeps)
    CHECK(back[0] == 100.f && back[apotheca::ScopeRing::kSize - 1] == static_cast<float>(apotheca::ScopeRing::kSize + 99));
    ring.read(out, 2);
    CHECK(out[0] == static_cast<float>(apotheca::ScopeRing::kSize + 98) && out[1] == static_cast<float>(apotheca::ScopeRing::kSize + 99));
    ring.clear();
    ring.read(out, 2);
    CHECK(out[0] == 0.f && out[1] == 0.f);
}

} // namespace

int main() {
    testMotor();
    testEase();
    testTravel();
    testScopeRing();
    std::printf(failures ? "motion_test: %d FAILED\n" : "motion_test: all passed\n", failures);
    return failures ? 1 : 0;
}
