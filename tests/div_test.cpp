// TRACK CLOCK DIVIDE (div_rule.hpp): a track at its own speed under the song's clock.
//
// Nobody listens to these: they are measured. A lane is given a recording that is one sample of 1 and
// then silence, so every hit is one sample in the output: where it is says when the hit came. Notes
// are told to a spy synth: which key, on which frame, and when each is let go.
//
//   1. the rule by hand: the four rates, held and stepped
//   2. drums at half speed: the pattern whole over two bars, nothing cut
//   3. drums at quarter and double speed
//   4. a synth's notes: lengths in their steps (a half-speed note sounds twice as long)
//   5. a chord at half speed: whole, and held twice as long
//   6. a ratchet at half speed spans its step
//   7. the FILL at half speed: its bar, slowed, on the fill's pass
//   8. conditions count the song's passes, whatever the speed
//   9. swing is the song's grid: half-time lands on straight eighths
//  10. scenes go by at the song's speed; the phase plays on through them
//  11. automation moves with the notes: its locks are the track's steps
//  12. the divide turned while the song plays: its phase continues in place
//  13. nudge is the track's grid: half a step early is a whole one at half speed
//  14. out-of-range rates are held to the four

#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "apotheca/engine.hpp"

using namespace apotheca;

static int failures = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);    \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

static const long kStep = 6000; // a step at 120 BPM, 48 kHz
static const long kBar = 16 * kStep;

static Command make(Command::Type type, int track = 0, int a = 0, int b = 0, float value = 0.f) {
    Command c;
    c.type = type;
    c.track = track;
    c.a = a;
    c.b = b;
    c.value = value;
    return c;
}

// Told the notes a synth track plays: which key, on which frame, and when each is let go.
struct Told {
    long frame;
    int pitch;
};
struct Spy : Instrument {
    std::vector<Told>* on;
    std::vector<Told>* off;
    long frame = 0;
    Spy(std::vector<Told>* onTo, std::vector<Told>* offTo) : on(onTo), off(offTo) {}
    void prepare(float) override {}
    void selectPreset(int) override {}
    void setSetting(int, int) override {}
    void setMacro(int, float) override {}
    void noteOn(int note, float) override { on->push_back({frame, note}); }
    void noteOff(int note) override { off->push_back({frame, note}); }
    void allNotesOff() override {}
    void render(float* left, float* right, int frames) override {
        for (int i = 0; i < frames; ++i) left[i] = right[i] = 0.f;
        frame += frames;
    }
};

struct Rig {
    std::unique_ptr<Engine> engine{new Engine};
    std::vector<float> out; // the left side of everything rendered
    void send(const Command& c) { CHECK(engine->send(c)); }
    void render(long frames, int block = 256) {
        std::vector<float> both(static_cast<std::size_t>(2 * block));
        while (frames > 0) {
            const int n = frames < block ? static_cast<int>(frames) : block;
            engine->render(both.data(), n);
            for (int i = 0; i < n; ++i) out.push_back(both[static_cast<std::size_t>(2 * i)]);
            frames -= n;
        }
    }
    void bars(int count) {
        for (int i = 0; i < count; ++i) render(kBar);
    }
    // One sample of 1 and then nothing, on a lane.
    void click(int track, int lane) {
        std::unique_ptr<SampleData> s(new SampleData);
        s->data.assign(4, 0.f);
        s->data[0] = 1.f;
        CHECK(engine->setLaneSample(track, lane, std::move(s)));
    }
    void clicks(int track) {
        for (int lane = 0; lane < kDrumLanes; ++lane) click(track, lane);
    }
    void hit(int lane, int step, int bar = 0, float nudge = 0.f, int scene = 0, int track = 0) {
        Command c = make(Command::SetStep, track, lane, step, 0.8f);
        c.bar = bar;
        c.scene = scene;
        send(c);
        if (nudge != 0.f) {
            c = make(Command::SetStepNudge, track, lane, step, nudge);
            c.bar = bar;
            c.scene = scene;
            send(c);
        }
    }
    void divide(int track, float rate) {
        Command c = make(Command::SetTrackDivide, track);
        c.value = rate;
        send(c);
    }
    void repeats(int count, int scene = 0) {
        Command c = make(Command::SetSceneRepeats, 0, count);
        c.scene = scene;
        send(c);
    }
    void cellBars(int bars, int scene = 0, int track = 0) {
        Command c = make(Command::SetCellBars, track, bars);
        c.scene = scene;
        send(c);
    }
    void fill(bool on, int scene = 0, int track = 0) {
        Command c = make(Command::SetCellFill, track, on ? 1 : 0);
        c.scene = scene;
        send(c);
    }
    void play(bool loop = false) { send(make(Command::Play, 0, 0, loop ? 1 : 0)); }
    void note(int slot, int step, int pitch, float length, int track = 1, int bar = 0) {
        Command c = make(Command::SetNote, track, slot, step, 0.8f);
        c.c = pitch;
        c.d = static_cast<int>(length);
        c.extra = length - static_cast<float>(c.d);
        c.bar = bar;
        send(c);
    }
    // Where the output is not silent.
    std::vector<long> onsets() const {
        std::vector<long> at;
        for (std::size_t i = 0; i < out.size(); ++i)
            if (out[i] != 0.f) at.push_back(static_cast<long>(i));
        return at;
    }
};

static void show(const char* what, const std::vector<long>& at) {
    std::printf("  %s:", what);
    for (long a : at) std::printf(" %ld (bar %ld step %.2f)", a, a / kBar, static_cast<double>(a % kBar) / kStep);
    std::printf("\n");
}
#define CHECK_ONSETS(rig, ...)                              \
    do {                                                    \
        const std::vector<long> want = {__VA_ARGS__};       \
        const std::vector<long> got = (rig).onsets();       \
        CHECK(got == want);                                 \
        if (got != want) show("heard", got), show("wanted", want); \
    } while (0)

// ---- 1 -------------------------------------------------------------------------------------------

static void testRule() {
    CHECK(std::strcmp(divName(0.25f), "/4") == 0 && std::strcmp(divName(0.5f), "/2") == 0);
    CHECK(std::strcmp(divName(1.f), "x1") == 0 && std::strcmp(divName(2.f), "x2") == 0);
    CHECK(divSnap(0.f) == 0.25f && divSnap(0.3f) == 0.25f && divSnap(0.4f) == 0.5f);
    CHECK(divSnap(0.7f) == 0.5f && divSnap(0.8f) == 1.f && divSnap(1.f) == 1.f);
    CHECK(divSnap(1.4f) == 1.f && divSnap(1.6f) == 2.f && divSnap(9.f) == 2.f);
    CHECK(divStep(1.f, -1) == 0.5f && divStep(0.5f, -1) == 0.25f && divStep(0.25f, -1) == 0.25f);
    CHECK(divStep(1.f, 1) == 2.f && divStep(2.f, 1) == 2.f && divStep(0.25f, 1) == 0.5f);
}

// ---- 2 -------------------------------------------------------------------------------------------

static void testHalfSpeed() {
    Rig rig;
    rig.clicks(0);
    for (int step = 0; step < 8; ++step) rig.hit(0, step);
    rig.divide(0, 0.5f);
    rig.play();
    rig.bars(2);
    CHECK_ONSETS(rig, 0, 2 * kStep, 4 * kStep, 6 * kStep, 8 * kStep, 10 * kStep, 12 * kStep, 14 * kStep);
}

// ---- 3 -------------------------------------------------------------------------------------------

static void testQuarterAndDouble() {
    {
        Rig rig;
        rig.clicks(0);
        rig.hit(0, 0);
        rig.hit(0, 1);
        rig.divide(0, 0.25f);
        rig.play();
        rig.bars(2);
        CHECK_ONSETS(rig, 0, 4 * kStep);
    }
    {
        Rig rig;
        rig.clicks(0);
        for (int step = 0; step < 4; ++step) rig.hit(0, step);
        rig.divide(0, 2.f);
        rig.play();
        rig.bars(1);
        // Twice through the pattern in the bar: steps 0..3, then 0..3 again halfway on.
        CHECK_ONSETS(rig, 0, kStep / 2, kStep, 3 * kStep / 2, 8 * kStep, 8 * kStep + kStep / 2, 9 * kStep, 9 * kStep + kStep / 2);
    }
}

// ---- 4 -------------------------------------------------------------------------------------------

static void testNoteLengths() {
    Rig rig;
    std::vector<Told> on, off;
    on.reserve(64);
    off.reserve(64);
    Command install = make(Command::InstallSynth, 1);
    install.pointer = new Spy(&on, &off);
    rig.send(install);
    rig.note(0, 0, 60, 1.f);
    rig.note(1, 1, 62, 1.f);
    rig.divide(1, 0.5f);
    rig.play();
    rig.bars(2);
    CHECK(on.size() == 2 && off.size() == 2);
    if (on.size() == 2 && off.size() == 2) {
        CHECK(on[0].frame == 0 && on[0].pitch == 60 && off[0].frame == 2 * kStep && off[0].pitch == 60);
        CHECK(on[1].frame == 2 * kStep && on[1].pitch == 62 && off[1].frame == 4 * kStep && off[1].pitch == 62);
    }
    // Double speed: half as long.
    Rig fast;
    std::vector<Told> on2, off2;
    on2.reserve(64);
    off2.reserve(64);
    install = make(Command::InstallSynth, 1);
    install.pointer = new Spy(&on2, &off2);
    fast.send(install);
    fast.note(0, 0, 60, 2.f);
    fast.divide(1, 2.f);
    fast.play();
    fast.bars(1);
    CHECK(on2.size() == 2 && off2.size() == 2); // twice through the pattern in the bar
    if (on2.size() == 2 && off2.size() == 2) {
        CHECK(on2[0].frame == 0 && off2[0].frame == kStep);
        CHECK(on2[1].frame == 8 * kStep && off2[1].frame == 9 * kStep);
    }
}

// ---- 5 -------------------------------------------------------------------------------------------

static void testChordWhole() {
    Rig rig;
    std::vector<Told> on, off;
    on.reserve(64);
    off.reserve(64);
    Command install = make(Command::InstallSynth, 1);
    install.pointer = new Spy(&on, &off);
    rig.send(install);
    const int keys[] = {60, 64, 67};
    const ChordPlay play = chordPlayOf(0, 0, 0, 50, 0); // HUMAN LEVEL: a chord effect, but no spread in time
    for (int k = 0; k < 3; ++k) {
        Command c = make(Command::SetNote, 1, k, 0, 0.8f);
        c.c = keys[k];
        c.d = 1;
        c.play = play;
        c.play.count = 3;
        c.play.index = static_cast<std::uint8_t>(k);
        rig.send(c);
    }
    rig.divide(1, 0.5f);
    rig.play();
    rig.bars(2);
    CHECK(on.size() == 3 && off.size() == 3);
    for (const Told& t : on) CHECK(t.frame == 0);
    for (const Told& t : off) CHECK(t.frame == 2 * kStep);
}

// ---- 6 -------------------------------------------------------------------------------------------

static void testRatchet() {
    Rig rig;
    rig.clicks(0);
    rig.hit(0, 0);
    Command c = make(Command::SetStepFx, 0, 0, 0, 0.f);
    c.bar = 0;
    c.d = 4;
    rig.send(c);
    rig.divide(0, 0.5f);
    rig.play();
    rig.bars(1);
    CHECK_ONSETS(rig, 0, 3000, 6000, 9000); // four pieces over two globals, not one
}

// ---- 7 -------------------------------------------------------------------------------------------

static void testFill() {
    Rig rig;
    rig.clicks(0);
    rig.hit(1, 8, kFillSlot); // the fill bar's step 8: the track's step 8, on the fill's pass
    rig.repeats(2);
    rig.fill(true, 0, 0);
    rig.divide(0, 0.5f);
    rig.play();
    rig.bars(2);
    CHECK_ONSETS(rig, kBar); // the second pass plays the fill bar, slowed: step 8 at its top
}

// ---- 8 -------------------------------------------------------------------------------------------

static void testConditions() {
    Rig rig;
    rig.clicks(0);
    for (int step = 8; step < 16; ++step) {
        rig.hit(0, step);
        Command c = make(Command::SetStepCond, 0, 0, step, static_cast<float>(kCond2of2));
        c.bar = 0;
        rig.send(c);
    }
    rig.repeats(2);
    rig.divide(0, 0.5f);
    rig.play();
    rig.bars(2);
    // The first pass skipped whole (its condition); the second plays the track's steps 8..15.
    CHECK_ONSETS(rig, kBar, kBar + 2 * kStep, kBar + 4 * kStep, kBar + 6 * kStep, kBar + 8 * kStep, kBar + 10 * kStep, kBar + 12 * kStep,
                 kBar + 14 * kStep);
}

// ---- 9 -------------------------------------------------------------------------------------------

static void testSwing() {
    // Half speed: its step 1 lands on the song's step 2, a main beat, never swung.
    {
        Rig rig;
        rig.clicks(0);
        rig.hit(0, 1);
        rig.divide(0, 0.5f);
        Command c = make(Command::SetSongSwing);
        c.value = 50.f;
        rig.send(c);
        rig.play();
        rig.bars(1);
        CHECK_ONSETS(rig, 2 * kStep);
    }
    // Double speed: each step swings with the global it is asked in (a 32nd rolls with its 16th).
    {
        Rig rig;
        rig.clicks(0);
        rig.hit(0, 1);
        rig.hit(0, 2);
        rig.hit(0, 3);
        rig.divide(0, 2.f);
        Command c = make(Command::SetSongSwing);
        c.value = 50.f;
        rig.send(c);
        rig.play();
        rig.bars(1);
        // Asked in global 0 (straight): step 1. In global 1 (1000 late): steps 2 and 3. Then again halfway on.
        CHECK_ONSETS(rig, kStep / 2, kStep + 1000, kStep + 1000 + kStep / 2, 8 * kStep + kStep / 2, 9 * kStep + 1000, 9 * kStep + 1000 + kStep / 2);
    }
}

// ---- 10 ------------------------------------------------------------------------------------------

static void testScenes() {
    Rig rig;
    rig.clicks(0);
    rig.send(make(Command::SetSceneCount, 0, 2));
    rig.hit(0, 0, 0, 0.f, 0);
    rig.hit(0, 8, 0, 0.f, 1); // scene 2's step 8: the track's step 8, a bar on
    rig.divide(0, 0.5f);
    rig.play();
    rig.bars(2);
    CHECK_ONSETS(rig, 0, kBar);
}

// ---- 11 ------------------------------------------------------------------------------------------

static void testAutomation() {
    Rig rig;
    rig.clicks(0);
    rig.hit(0, 0);
    rig.cellBars(2, 0, 0);
    for (int step = 0; step < kSteps; ++step) {
        rig.send(make(Command::SetAutomation, 0, kAutoSendLane, step, 0.2f));
        rig.send(make(Command::SetAutomation, 0, kAutoSendLane, kSteps + step, 0.9f));
    }
    rig.divide(0, 0.5f);
    rig.play();
    std::vector<float> seen;
    for (int bar = 0; bar < 3; ++bar) {
        rig.render(kBar / 2);
        seen.push_back(rig.engine->laneCentre(0, kAutoSendLane));
        rig.render(kBar / 2);
    }
    CHECK((seen == std::vector<float>{0.2f, 0.2f, 0.9f})); // its second bar's locks a bar late, with its steps
}

// ---- 12 ------------------------------------------------------------------------------------------

static void testTurnedWhilePlaying() {
    Rig rig;
    rig.clicks(0);
    for (int step = 0; step < 16; ++step) rig.hit(0, step);
    rig.play();
    rig.bars(1); // full speed: steps 0..15 on globals 0..15
    rig.divide(0, 0.5f); // at the bar line: its phase continues in place, at half speed from step 8
    rig.bars(2);
    std::vector<long> want;
    for (int step = 0; step < 16; ++step) want.push_back(step * kStep);
    for (int step = 8; step < 16; ++step) want.push_back(kBar + (step - 8) * 2 * kStep);
    for (int step = 0; step < 8; ++step) want.push_back(kBar + 16 * kStep + step * 2 * kStep);
    CHECK(rig.onsets() == want);
    if (rig.onsets() != want) show("heard", rig.onsets()), show("wanted", want);
}

// ---- 13 ------------------------------------------------------------------------------------------

static void testNudge() {
    Rig rig;
    rig.clicks(0);
    rig.hit(0, 1, 0, 0.5f);  // half its step late: a whole global late
    rig.hit(1, 3, 0, -0.5f); // half its step early: a whole global early
    rig.divide(0, 0.5f);
    rig.play();
    rig.bars(2);
    CHECK_ONSETS(rig, 3 * kStep, 5 * kStep);
}

// ---- 14 ------------------------------------------------------------------------------------------

static void testHeld() {
    Rig rig;
    rig.clicks(0);
    rig.hit(0, 1);
    rig.divide(0, 0.9f); // nearest x1: as ever
    rig.play();
    rig.bars(1);
    CHECK_ONSETS(rig, kStep);
    Rig slow;
    slow.clicks(0);
    slow.hit(0, 1);
    slow.divide(0, 9.f); // nearest x2
    slow.play();
    slow.bars(1);
    CHECK_ONSETS(slow, kStep / 2, 8 * kStep + kStep / 2);
}

int main() {
    testRule();
    testHalfSpeed();
    testQuarterAndDouble();
    testNoteLengths();
    testChordWhole();
    testRatchet();
    testFill();
    testConditions();
    testSwing();
    testScenes();
    testAutomation();
    testTurnedWhilePlaying();
    testNudge();
    testHeld();
    if (failures == 0) std::printf("div_test: all passed\n");
    return failures ? 1 : 0;
}
