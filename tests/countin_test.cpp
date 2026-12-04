// A press aimed at the 1 lands on the 1 (owner, 2026-12-04: "when I hit record and I have a count in, when I
// press a button for a note to hit on the 1 it always misses"). Live recording puts a press on the NEAREST step:
// in a step's first half on it, in its second half on the next. The same holds across a COUNT IN's end (a press
// in the count's last half step is the song's step 1) and across a loop's wrap, and a press is judged by where
// the engine is when it is made, not by the frame's copy of it, which can be a step (or the whole count) behind.
//
// The rig renders in small pieces and updates the app every 256 samples, as the handheld's passes do, so a
// press can come between a step's start and the app's next look at it.

#include <SDL.h>

#include <cstdio>
#include <memory>
#include <vector>

#include "apotheca/engine.hpp"
#include "app.hpp"

using namespace apotheca;

static int failures = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);     \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

namespace {

const SDL_Keycode B = SDLK_z, START = SDLK_RETURN;
constexpr int kPiece = 16;  // samples rendered at a time
constexpr int kFrame = 256; // samples between the app's looks (a pass)

struct Rig {
    std::unique_ptr<Engine> engine{new Engine};
    Input input;
    App app{*engine};
    Uint32 clock = 1000;
    long sinceLook = 0;
    bool looking = true; // false: the app does not look meanwhile (a long pass)

    // Track 1 of `kind`, current, on the PADS tab, a cell of `bars` bars, RECORD on, COUNT IN `count` bars.
    Rig(TrackKind kind, int count, int bars = 1) {
        app.session().view = View::Pattern;
        frames(2);
        CHECK(app.session().addTrack(kind));
        project().track = 1;
        app.session().setCellBars(1, 0, bars);
        app.session().view = View::Pads;
        app.session().setCountIn(count);
        app.session().setMidiRecording(true);
        frames(2);
    }
    void key(SDL_Keycode code, bool down) {
        SDL_Event event = {};
        event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        event.key.keysym.sym = code;
        ButtonEvent press;
        if (input.handle(event, press)) app.onButton(press, input);
    }
    void look() {
        clock += 5;
        app.update(input, clock);
        sinceLook = 0;
    }
    void frames(int count) {
        for (int i = 0; i < count; ++i) run(kFrame);
    }
    // `samples` of sound, the app looking every kFrame of them.
    void run(long samples) {
        while (samples > 0) {
            const int n = samples < kPiece ? static_cast<int>(samples) : kPiece;
            std::vector<float> out(2 * n);
            engine->render(out.data(), n);
            samples -= n;
            sinceLook += n;
            if (looking && sinceLook >= kFrame) look();
        }
    }
    // START tapped: the song counted in. Runs on till the count is heard to begin; returns the samples it took.
    void start() {
        key(START, true);
        look();
        key(START, false);
        look();
        CHECK(project().playing);
    }
    // Runs till `done`, a piece at a time; the samples it took (-1: never).
    template <class F> long until(F done, long most = 48000 * 20) {
        long ran = 0;
        while (!done()) {
            if (ran > most) return -1;
            run(kPiece);
            ran += kPiece;
        }
        return ran;
    }
    Project& project() { return app.project(); }
    Session& session() { return app.session(); }
    DrumPattern& drums(int bar = 0) { return project().tracks[1].drums[0][bar]; }
    NotePattern& notes(int bar = 0) { return project().tracks[1].notes[0][bar]; }
    // Lane 0's hits in bar `bar`.
    std::vector<int> lane0(int bar = 0) {
        std::vector<int> at;
        for (int s = 0; s < kSteps; ++s)
            if (drums(bar).level[0][s] > 0.f) at.push_back(s);
        return at;
    }
    std::vector<int> noteSteps(int pitch, int bar = 0) {
        std::vector<int> at;
        for (int i = 0; i < kMaxNotes; ++i)
            if (notes(bar).notes[i].velocity > 0.f && notes(bar).notes[i].pitch == pitch) at.push_back(notes(bar).notes[i].step);
        return at;
    }
};

// A step's length in samples at the song's tempo.
long stepSamples(Rig& rig) {
    return static_cast<long>(rig.engine->sampleRate() * 60.0 / (rig.session().project.tempo * 4.0) + 0.5);
}

// The samples from the count's first click being heard to the song's step 1: measured once.
long countLength(TrackKind kind, int count) {
    Rig rig(kind, count);
    rig.start();
    rig.until([&] { return rig.engine->countingIn() > 0; });
    return rig.until([&] { return rig.engine->playStep() == 0; });
}

// The song counted in, and a press made `offset` samples from its step 1 (below 0: before it, in the count).
// `fresh`: the app has looked just before the press (otherwise the last look can be up to a pass old).
void pressAtTheOne(Rig& rig, long length, long offset, bool drums, bool fresh = false) {
    rig.start();
    rig.until([&] { return rig.engine->countingIn() > 0; });
    long to = length + offset;
    if (fresh) {
        rig.run(to);
        rig.look();
    } else {
        rig.run(to);
    }
    if (drums) {
        rig.key(B, true); // the PADS tab's first pad: lane 1
        rig.key(B, false);
    } else {
        rig.session().padNoteOn(60, 0.8f);
        rig.session().padNoteOff(60);
    }
    rig.frames(4 + static_cast<int>(stepSamples(rig) / kFrame) * 2); // a step or two on
}

// Pressed on the 1, a few ms early, a few tens of ms early, and late: step 1 of the first bar, every time, for
// 1 and 2 bars of count, drums and a synth, the app's copy of where playing is fresh or a pass old.
void testCountInLandsOnTheOne() {
    for (int count = 1; count <= 2; ++count)
        for (int kind = 0; kind < 2; ++kind) {
            const bool drums = kind == 0;
            const TrackKind trackKind = drums ? TrackKind::Drums : TrackKind::Phazed;
            const long length = countLength(trackKind, count);
            CHECK(length > 0);
            Rig probe(trackKind, count);
            const long step = stepSamples(probe);
            const double ms = probe.engine->sampleRate() / 1000.0;
            // early (in the count's last half step) .. on the 1 .. late (in step 1's first half)
            const long offsets[] = {-step / 2 + 2 * kPiece, -static_cast<long>(40 * ms), -static_cast<long>(20 * ms),
                                    -static_cast<long>(5 * ms), -kPiece, 0, kPiece, static_cast<long>(5 * ms),
                                    static_cast<long>(20 * ms), step / 2 - 2 * kPiece};
            for (long offset : offsets)
                for (int fresh = 0; fresh < 2; ++fresh) {
                    Rig rig(trackKind, count);
                    pressAtTheOne(rig, length, offset, drums, fresh != 0);
                    const std::vector<int> at = drums ? rig.lane0() : rig.noteSteps(60);
                    const bool ok = at == std::vector<int>({0});
                    if (!ok)
                        std::printf("  count %d %s, %+.1f ms from the 1%s: landed on %s%d\n", count, drums ? "drums" : "synth",
                                    offset / ms, fresh ? " (fresh)" : "", at.empty() ? "nothing " : "step ", at.empty() ? 0 : at[0] + 1);
                    CHECK(ok);
                }
        }
}

// More than half a step before the 1 is in the count: nothing to write it on (the nearest step is not the song's).
void testCountInEarlyIsNotWritten() {
    const long length = countLength(TrackKind::Drums, 1);
    Rig probe(TrackKind::Drums, 1);
    const long step = stepSamples(probe);
    Rig rig(TrackKind::Drums, 1);
    pressAtTheOne(rig, length, -step / 2 - 2 * kPiece, true, true);
    CHECK(rig.lane0().empty());
    // ...nor one in the second half of the count's step before its last.
    Rig before(TrackKind::Drums, 1);
    pressAtTheOne(before, length, -step - step / 4, true, true);
    CHECK(before.lane0().empty());
    // ...and a press in the count's last half step with the count called off (START) is not written either.
    Rig stop(TrackKind::Drums, 1);
    stop.start();
    stop.until([&] { return stop.engine->countingIn() > 0; });
    stop.run(length - step / 4);
    stop.look();
    stop.key(B, true);
    stop.key(B, false);
    stop.key(START, true);
    stop.look();
    stop.key(START, false);
    stop.frames(20);
    CHECK(!stop.project().playing);
    CHECK(stop.lane0().empty());
    // (and the engine says so: no step, no count)
    const Engine::Where where = stop.engine->where();
    CHECK(where.step == -1 && where.countLeft == -1);
}

// A loop wrapping back to bar 1: a press just after the 1 is on the 1, though the app last looked in step 16
// of the bar before (it was written on step 16, a step early); just before it, on the 1 too.
void testWrapLandsOnTheOne() {
    for (int bars = 1; bars <= 2; ++bars)
        for (int late = 0; late < 2; ++late)
            for (int kind = 0; kind < 2; ++kind) {
                const bool drums = kind == 0;
                Rig rig(drums ? TrackKind::Drums : TrackKind::Phazed, 0, bars);
                const long step = stepSamples(rig);
                rig.start();
                // the last bar's step 16, then its second half (early) or step 1 again, a moment in (late)
                CHECK(rig.until([&] { return rig.project().playBar == bars - 1 && rig.engine->playStep() == 15; }) >= 0);
                rig.look();
                rig.looking = false;
                if (late)
                    CHECK(rig.until([&] { return rig.engine->playStep() == 0; }) >= 0);
                else
                    rig.run(step * 3 / 4);
                if (drums) {
                    rig.key(B, true);
                    rig.key(B, false);
                } else {
                    rig.session().padNoteOn(60, 0.8f);
                    rig.session().padNoteOff(60);
                }
                rig.looking = true;
                rig.frames(4 + static_cast<int>(step / kFrame) * 2);
                const std::vector<int> at = drums ? rig.lane0() : rig.noteSteps(60);
                const bool ok = at == std::vector<int>({0});
                if (!ok) std::printf("  wrap, %d bars, %s, %s: landed elsewhere (%zu)\n", bars, drums ? "drums" : "synth", late ? "late" : "early", at.size());
                CHECK(ok);
                for (int b = 1; b < bars; ++b) CHECK((drums ? rig.lane0(b) : rig.noteSteps(60, b)).empty());
            }
}

// Ordinary recording in the middle of a bar, the app a pass behind: a press just after step 5 begins is on step 5.
void testMidBarStaleLook() {
    Rig rig(TrackKind::Drums, 0);
    rig.start();
    CHECK(rig.until([&] { return rig.engine->playStep() == 3; }) >= 0);
    rig.look();
    rig.looking = false;
    CHECK(rig.until([&] { return rig.engine->playStep() == 4; }) >= 0);
    rig.key(B, true);
    rig.key(B, false);
    rig.looking = true;
    rig.frames(20);
    CHECK(rig.lane0() == std::vector<int>({4}));
}

// A panic in the count or in the song: the engine's read-out says nothing plays (a press then lands nowhere).
void testPanicClearsWhere() {
    for (int counting = 0; counting < 2; ++counting) {
        Rig rig(TrackKind::Drums, counting);
        rig.start();
        CHECK(rig.until([&] { return counting ? rig.engine->where().countLeft >= 0 : rig.engine->where().step >= 0; }) >= 0);
        Command c;
        c.type = Command::Panic;
        c.a = 1;
        CHECK(rig.engine->send(c));
        rig.run(kPiece);
        const Engine::Where where = rig.engine->where();
        CHECK(where.step == -1 && where.countLeft == -1);
    }
}

} // namespace

int main() {
    testCountInLandsOnTheOne();
    testCountInEarlyIsNotWritten();
    testWrapLandsOnTheOne();
    testMidBarStaleLook();
    testPanicClearsWhere();
    if (failures == 0) std::printf("countin: all passed\n");
    return failures == 0 ? 0 : 1;
}
