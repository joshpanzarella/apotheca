// CONDITIONAL TRIGS (cond_rule.hpp): a hit, a note or a chord that plays only on some passes.
// The engine's side.
//
// Nobody listens to these: they are measured. A lane is given a recording that is one sample of 1 and
// then silence, so every hit is one sample in the output: where it is says when the hit came. Notes
// are told to a spy synth: which key, on which frame.
//
//   1. the rule by hand
//   2. drums 1:2 / 2:2 across a song's repeats
//   3. drums 1:4 ... 4:4
//   4. FILL / -FILL with no fill made: the fill's moment, last bar of the last pass
//   5. an early hit is gated by the pass it belongs to (the asks ahead read the step after's)
//   6. a looped scene counts round its REPEATS
//   7. a synth's notes
//   8. a chord with effects: whole or not at all
//   9. a trig that is out consumes no dice (the chance rolls after it are as they would have been)
//  10. out-of-range conditions are held
//  11. on the FILL bar, with a fill made: the FILL condition plays on the fill's pass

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

// Told the notes a synth track plays: which key, on which frame.
struct Told {
    long frame;
    int pitch;
};
struct Spy : Instrument {
    std::vector<Told>* log;
    long frame = 0;
    explicit Spy(std::vector<Told>* to) : log(to) {}
    void prepare(float) override {}
    void selectPreset(int) override {}
    void setSetting(int, int) override {}
    void setMacro(int, float) override {}
    void noteOn(int note, float) override { log->push_back({frame, note}); }
    void noteOff(int) override {}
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
    void hit(int lane, int step, std::uint8_t cond = kCondOff, int bar = 0, float nudge = 0.f, int scene = 0, int track = 0) {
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
        if (cond != kCondOff) {
            c = make(Command::SetStepCond, track, lane, step, static_cast<float>(cond));
            c.bar = bar;
            c.scene = scene;
            send(c);
        }
    }
    void fill(bool on, int scene = 0, int track = 0) {
        Command c = make(Command::SetCellFill, track, on ? 1 : 0);
        c.scene = scene;
        send(c);
    }
    void repeats(int count, int scene = 0) {
        Command c = make(Command::SetSceneRepeats, 0, count);
        c.scene = scene;
        send(c);
    }
    void play(bool loop = false) { send(make(Command::Play, 0, 0, loop ? 1 : 0)); }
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
    for (int pass = 0; pass < 8; ++pass) {
        CHECK(condFires(kCondOff, pass, false) && condFires(kCondOff, pass, true));
        CHECK(condFires(kCond1of2, pass, false) == (pass % 2 == 0));
        CHECK(condFires(kCond2of2, pass, false) == (pass % 2 == 1));
        CHECK(condFires(kCond1of4, pass, false) == (pass % 4 == 0));
        CHECK(condFires(kCond2of4, pass, false) == (pass % 4 == 1));
        CHECK(condFires(kCond3of4, pass, false) == (pass % 4 == 2));
        CHECK(condFires(kCond4of4, pass, false) == (pass % 4 == 3));
        CHECK(condFires(kCondFill, pass, false) == false && condFires(kCondFill, pass, true) == true);
        CHECK(condFires(kCondNoFill, pass, false) == true && condFires(kCondNoFill, pass, true) == false);
        CHECK(condFires(9, pass, false) && condFires(255, pass, true)); // past the end: always
    }
    CHECK(std::strcmp(condName(kCondOff), "ALWAYS") == 0);
    CHECK(std::strcmp(condName(kCond1of2), "1:2") == 0);
    CHECK(std::strcmp(condName(kCond2of2), "2:2") == 0);
    CHECK(std::strcmp(condName(kCond1of4), "1:4") == 0);
    CHECK(std::strcmp(condName(kCond2of4), "2:4") == 0);
    CHECK(std::strcmp(condName(kCond3of4), "3:4") == 0);
    CHECK(std::strcmp(condName(kCond4of4), "4:4") == 0);
    CHECK(std::strcmp(condName(kCondFill), "FILL") == 0);
    CHECK(std::strcmp(condName(kCondNoFill), "-FILL") == 0);
}

// ---- 2 -------------------------------------------------------------------------------------------

static void testHalves() {
    Rig rig;
    rig.clicks(0);
    rig.hit(0, 0, kCond1of2);
    rig.hit(1, 1, kCond2of2);
    rig.repeats(4);
    rig.play();
    rig.bars(4);
    CHECK_ONSETS(rig, 0, kBar + kStep, 2 * kBar, 3 * kBar + kStep);
}

// ---- 3 -------------------------------------------------------------------------------------------

static void testQuarters() {
    Rig rig;
    rig.clicks(0);
    rig.hit(0, 0, kCond1of4);
    rig.hit(0, 1, kCond2of4);
    rig.hit(0, 2, kCond3of4);
    rig.hit(0, 3, kCond4of4);
    rig.repeats(4);
    rig.play();
    rig.bars(4);
    CHECK_ONSETS(rig, 0, kBar + kStep, 2 * kBar + 2 * kStep, 3 * kBar + 3 * kStep);
}

// ---- 4 -------------------------------------------------------------------------------------------

static void testFillMoment() {
    Rig rig;
    rig.clicks(0);
    rig.hit(0, 4, kCondFill);   // the last pass only, though no fill is made
    rig.hit(1, 5, kCondNoFill); // ...and everything but the last pass
    rig.repeats(4);
    rig.play();
    rig.bars(4);
    CHECK_ONSETS(rig, 5 * kStep, kBar + 5 * kStep, 2 * kBar + 5 * kStep, 3 * kBar + 4 * kStep);
}

// ---- 5 -------------------------------------------------------------------------------------------

static void testEarlyHit() {
    Rig rig;
    rig.clicks(0);
    rig.hit(2, 0, kCond1of2, 0, -0.5f); // early: asked from the step before, gated by its own pass
    rig.repeats(2);
    rig.play();
    rig.bars(3);
    // The first pass only (the second pass's is asked at the first pass's end, and held); then the
    // song round again, its first hit early as ever (half a step before the third bar: the loop's pass 0).
    CHECK_ONSETS(rig, 0, 2 * kBar - kStep / 2);
}

// ---- 6 -------------------------------------------------------------------------------------------

static void testLooped() {
    Rig rig;
    rig.clicks(0);
    rig.hit(0, 0, kCond2of2);
    rig.repeats(4);
    rig.play(true); // the scene alone, round its REPEATS
    rig.bars(8);
    CHECK_ONSETS(rig, kBar, 3 * kBar, 5 * kBar, 7 * kBar);
}

// ---- 7 -------------------------------------------------------------------------------------------

static void testNotes() {
    Rig rig;
    std::vector<Told> told;
    told.reserve(64);
    Command install = make(Command::InstallSynth, 1);
    install.pointer = new Spy(&told);
    rig.send(install);
    Command c = make(Command::SetNote, 1, 0, 0, 0.8f);
    c.c = 60;
    c.d = 1;
    rig.send(c);
    c = make(Command::SetNoteCond, 1, 0, 0, static_cast<float>(kCond2of2));
    c.bar = 0;
    rig.send(c);
    rig.repeats(4);
    rig.play();
    rig.bars(4);
    CHECK(told.size() == 2);
    if (told.size() == 2) CHECK(told[0].frame == kBar && told[0].pitch == 60 && told[1].frame == 3 * kBar && told[1].pitch == 60);
}

// ---- 8 -------------------------------------------------------------------------------------------

static void testChordWhole() {
    Rig rig;
    std::vector<Told> told;
    told.reserve(64);
    Command install = make(Command::InstallSynth, 1);
    install.pointer = new Spy(&told);
    rig.send(install);
    const std::vector<int> keys = {60, 64, 67};
    const ChordPlay play = chordPlayOf(kStrumTight, 0, 0, 0, 0);
    for (std::size_t k = 0; k < keys.size(); ++k) {
        Command c = make(Command::SetNote, 1, static_cast<int>(k), 0, 0.8f);
        c.c = keys[k];
        c.d = 1;
        c.play = play;
        c.play.index = static_cast<std::uint8_t>(k);
        c.play.count = static_cast<std::uint8_t>(keys.size());
        rig.send(c);
        c = make(Command::SetNoteCond, 1, static_cast<int>(k), 0, static_cast<float>(kCond2of2));
        c.bar = 0;
        rig.send(c);
    }
    rig.repeats(2);
    rig.play();
    rig.bars(2);
    CHECK(told.size() == 3); // the second pass only, and whole: no key without the others
    for (const Told& t : told) CHECK(t.frame >= kBar && t.frame < 2 * kBar);
}

// ---- 9 -------------------------------------------------------------------------------------------

static void testNoDice() {
    const auto step8 = [](bool conditioned) {
        Rig rig;
        rig.clicks(0);
        if (conditioned) rig.hit(0, 0, kCond2of2); // out on the first pass: it must roll nothing
        rig.hit(1, 8);
        Command c = make(Command::SetStepChance, 0, 1, 8, 0.5f);
        c.bar = 0;
        rig.send(c);
        rig.repeats(2);
        rig.play();
        rig.bars(2);
        std::vector<long> at;
        for (long o : rig.onsets())
            if (o % kBar == 8 * kStep) at.push_back(o);
        return at;
    };
    CHECK(step8(true) == step8(false));
}

// ---- 10 ------------------------------------------------------------------------------------------

static void testHeld() {
    Rig rig;
    rig.clicks(0);
    Command c = make(Command::SetStep, 0, 0, 0, 0.8f); // past the end: held to -FILL (every pass but the last)
    c.bar = 0;
    rig.send(c);
    c = make(Command::SetStepCond, 0, 0, 0, 99.f);
    c.bar = 0;
    rig.send(c);
    c = make(Command::SetStep, 0, 1, 1, 0.8f); // below it: held to ALWAYS
    c.bar = 0;
    rig.send(c);
    c = make(Command::SetStepCond, 0, 1, 1, -5.f);
    c.bar = 0;
    rig.send(c);
    rig.repeats(2);
    rig.play();
    rig.bars(2);
    CHECK_ONSETS(rig, 0, kStep, kBar + kStep); // (the -FILL hit sits the last pass out, as it should)
}

// ---- 11 ------------------------------------------------------------------------------------------

static void testFillBar() {
    Rig rig;
    rig.clicks(0);
    rig.hit(0, 0);                          // the cell's own bar: the passes before the fill's
    rig.hit(1, 4, kCondFill, kFillSlot);    // the FILL bar: the fill's pass
    rig.repeats(2);
    rig.fill(true, 0, 0);
    rig.play();
    rig.bars(2);
    CHECK_ONSETS(rig, 0, kBar + 4 * kStep);
}

int main() {
    testRule();
    testHalves();
    testQuarters();
    testFillMoment();
    testEarlyHit();
    testLooped();
    testNotes();
    testChordWhole();
    testNoDice();
    testHeld();
    testFillBar();
    if (failures == 0) std::printf("cond_test: all passed\n");
    return failures ? 1 : 0;
}
