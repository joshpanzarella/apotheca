// LOCK mode (X on the BARS stop) on the grids: automation lanes dialed a step at a time.
// The mode toggle (no tabs on L2/R2 while in it), the knob picked from
// Y's list (only lanes that fit the track), L2/R2 dialing from the knob, B clearing, X
// rolling the lane across the bar, one step of undo each, the chip and the strip, and
// the song file. Playback is automation's own (covered where automation is tested).

#include <SDL.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "apotheca/engine.hpp"
#include "app.hpp"
#include "canvas.hpp"
#include "lock_pick.hpp"
#include "song_file.hpp"

using namespace apotheca;

static int failures = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);    \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

namespace {

const SDL_Keycode A = SDLK_x, B = SDLK_z, X = SDLK_s, Y = SDLK_a;
const SDL_Keycode L2 = SDLK_1, R2 = SDLK_2;
const SDL_Keycode UP = SDLK_UP, DOWN = SDLK_DOWN, LEFT = SDLK_LEFT, RIGHT = SDLK_RIGHT;

struct Rig {
    std::unique_ptr<Engine> engine{new Engine};
    Input input;
    App app{*engine};
    Uint32 clock = 1000;

    Rig() {
        app.session().view = View::Pattern;
        frames(2);
    }
    void key(SDL_Keycode code, bool down) {
        SDL_Event event = {};
        event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        event.key.keysym.sym = code;
        ButtonEvent press;
        if (input.handle(event, press)) app.onButton(press, input);
    }
    void tap(SDL_Keycode code, int times = 1) {
        for (int i = 0; i < times; ++i) {
            key(code, true);
            frames(1);
            key(code, false);
            frames(1);
        }
    }
    void frames(int count) {
        for (int i = 0; i < count; ++i) {
            clock += 16;
            app.update(input, clock);
            std::vector<float> out(2 * 256);
            engine->render(out.data(), 256);
        }
    }
    void bars() { // the cursor to the BARS stop, drums or roll
        if (project().track == 0) app.drums().moveCursorTo(0, 0);
        else app.notes().moveCursorTo(60, 0);
        tap(UP);
        tap(LEFT);
    }
    void lock() { // X on the BARS stop: the mode on or off again
        bars();
        tap(X);
    }
    Session& session() { return app.session(); }
    Project& project() { return app.project(); }
    std::string said() { return app.undoSaid(); }
    // The picked knob's lane, told by where a dial lands: only that lane has anything in this scene.
    int dialedLane(int track) {
        const TrackData& t = project().tracks[track];
        for (int lane = 0; lane < kAutoLanes; ++lane) {
            if (!t.automation.has(0)) break;
            for (int i = 0; i < kAutoSteps; ++i)
                if (t.automation[0][lane][i] >= 0.f) return lane;
        }
        return -1;
    }
};

// X on the BARS stop toggles the mode on either grid; X on the grid still hears.
// L2 / R2 dial in the mode instead of turning the tabs.
void testToggle() {
    {
        Rig rig;
        CHECK(!rig.session().locking());
        rig.app.drums().moveCursorTo(0, 0);
        rig.tap(X);
        CHECK(!rig.session().locking()); // on the grid it hears, as ever
        rig.lock();
        CHECK(rig.session().locking());
        rig.key(R2, true);
        rig.key(R2, false);
        rig.frames(1);
        CHECK(rig.session().view == View::Pattern); // the tabs stay where they are
        rig.lock();
        CHECK(!rig.session().locking());
        rig.tap(R2);
        CHECK(rig.session().view != View::Pattern); // ...and turn again outside it
    }
    {
        Rig rig;
        CHECK(rig.session().addTrack(TrackKind::Fm6));
        rig.project().track = 1;
        rig.frames(1);
        rig.app.notes().moveCursorTo(60, 0);
        rig.tap(X);
        CHECK(!rig.session().locking());
        rig.lock();
        CHECK(rig.session().locking());
        rig.lock();
        CHECK(!rig.session().locking());
    }
}

// Y picks the knob from the list: only lanes that fit the track. A takes it, B goes back.
void testPick() {
    Rig rig;
    CHECK(rig.session().addTrack(TrackKind::Fm6));
    rig.project().track = 1;
    NoteScreen& roll = rig.app.notes();
    rig.frames(1);
    rig.lock();
    roll.moveCursorTo(60, 2);
    const auto has = [&](int lane, int step) { return rig.project().tracks[1].automation[0][lane][step] >= 0.f; };
    // The first that fits is picked to begin with: macro 0 on a synth.
    rig.tap(R2);
    CHECK(has(0, 2));
    // Down the list: the second macro. Each dial at a fresh step, told apart.
    roll.moveCursorTo(60, 3);
    rig.tap(Y);
    rig.tap(DOWN);
    rig.tap(A);
    CHECK(rig.said().find("LOCK ") == 0);
    rig.tap(R2);
    CHECK(has(1, 3) && !has(0, 3) && !has(2, 3));
    // B goes back without picking: still the second macro, on another step.
    roll.moveCursorTo(60, 4);
    rig.tap(Y);
    rig.tap(DOWN);
    rig.tap(B);
    rig.tap(R2);
    CHECK(has(1, 4) && !has(2, 4));
    // Past the end it stops (empty slots offer nothing). Since auto-reach the track's own end with SPACE SEND, LEVEL and
    // PAN, and the scene's lanes follow: the last is a setting of what SPACE holds.
    roll.moveCursorTo(60, 5);
    rig.tap(Y);
    for (int i = 0; i < 40; ++i) rig.tap(DOWN);
    rig.tap(A);
    int picks[kLockLanes];
    const int last = picks[lockLanes(rig.project(), 1, picks) - 1];
    char name[48];
    lockName(rig.project(), 1, last, name, sizeof name);
    CHECK(last >= kLockScenePicks + kSceneBusLane + 4 && rig.said() == std::string("LOCK ") + name && std::string(name).find(", SPACE") != std::string::npos);
    rig.tap(R2);
    CHECK(rig.session().laneStep(lockAddress(1, last), 0, 5) >= 0.f);
    // ...and the track's own last three before the scene's: SPACE SEND, LEVEL, PAN.
    int at = 0;
    while (picks[at] != kAutoSendLane + 1) ++at;
    CHECK(picks[at + 1] == kAutoLevelLane && picks[at + 2] == kAutoPanLane && picks[at + 3] == kLockScenePicks + kSceneLevelLane);
}

// Drums have no macros and empty slots offer nothing: the first that fits is a send.
void testPickDrums() {
    Rig rig;
    rig.app.drums().moveCursorTo(0, 3);
    rig.frames(1);
    rig.lock();
    rig.app.drums().moveCursorTo(0, 3);
    CHECK(rig.said() == "LOCK ECHO SEND");
    rig.tap(R2);
    CHECK(rig.dialedLane(0) == 20);
    rig.tap(Y);
    rig.tap(DOWN);
    rig.tap(A);
    CHECK(rig.said() == "LOCK SPACE SEND");
}

// L2 / R2 dial the cursor step's value from the knob, a tenth a press, held at the ends.
// Rapid presses are one step of undo; B clears the step back to the knob.
void testDial() {
    Rig rig;
    CHECK(rig.session().addTrack(TrackKind::Fm6));
    rig.project().track = 1;
    NoteScreen& roll = rig.app.notes();
    rig.frames(1);
    rig.lock();
    roll.moveCursorTo(60, 2);
    const auto at = [&] { return rig.project().tracks[1].automation[0][0][2]; };
    rig.frames(60); // the setup's burst settles: the dials below are steps of their own
    CHECK(at() < 0.f); // nothing written yet
    rig.tap(R2);
    const float first = at();
    CHECK(first >= 0.f && first <= 1.f);
    rig.tap(R2);
    CHECK(std::fabs(at() - (first + 0.1f)) < 1e-6);
    // Rapid presses went in as one burst: a single undo takes them back, redo puts them back.
    CHECK(rig.session().undo());
    CHECK(at() < 0.f);
    CHECK(rig.session().redo());
    CHECK(std::fabs(at() - (first + 0.1f)) < 1e-6);
    CHECK(rig.session().undo());
    CHECK(at() < 0.f);
    // Held at the ends.
    for (int i = 0; i < 20; ++i) rig.tap(R2);
    CHECK(at() == 1.f);
    for (int i = 0; i < 20; ++i) rig.tap(L2);
    CHECK(at() == 0.f);
    // B clears the step; another B with nothing there is no step of undo.
    rig.tap(R2);
    rig.frames(60);
    CHECK(at() >= 0.f);
    const int steps = rig.session().undoSteps();
    rig.tap(B);
    CHECK(at() < 0.f && rig.said() == "LOCK OFF");
    rig.tap(B);
    CHECK(rig.session().undoSteps() == steps + 1);
    CHECK(rig.session().undo() && at() >= 0.f);
}

// Off the grid there is no step to dial: said, and nothing written.
void testOffGrid() {
    Rig rig;
    rig.app.drums().moveCursorTo(0, 0);
    rig.tap(UP);
    rig.tap(LEFT);
    rig.lock();
    rig.tap(R2);
    CHECK(rig.said() == "ON THE GRID FIRST");
    CHECK(!rig.project().tracks[0].automation.has(0));
}

// X rolls the knob's values across the bar shown: every step gets one, one step of undo.
void testRoll() {
    Rig rig;
    CHECK(rig.session().addTrack(TrackKind::Fm6));
    rig.project().track = 1;
    rig.frames(1);
    rig.lock();
    rig.app.notes().moveCursorTo(60, 2);
    rig.tap(X);
    const TrackData& t = rig.project().tracks[1];
    CHECK(t.automation.has(0));
    int set = 0;
    bool varied = false;
    for (int step = 0; step < 16; ++step) {
        const float v = t.automation[0][0][step];
        set += v >= 0.f && v <= 1.f;
        varied = varied || (step > 0 && v != t.automation[0][0][step - 1]);
    }
    CHECK(set == 16 && varied);
    CHECK(rig.said().find("ROLLED ") == 0);
    CHECK(rig.session().undo());
    for (int step = 0; step < 16; ++step) CHECK(t.automation[0][0][step] < 0.f);
    // The drums roll their own picked knob the same way.
    Rig kit;
    kit.frames(1);
    kit.lock();
    kit.app.drums().moveCursorTo(0, 3);
    kit.tap(X);
    const TrackData& d = kit.project().tracks[0];
    int echo = 0;
    for (int step = 0; step < 16; ++step) echo += d.automation[0][20][step] >= 0.f;
    CHECK(echo == 16);
    CHECK(kit.session().undo());
    for (int step = 0; step < 16; ++step) CHECK(d.automation[0][20][step] < 0.f);
}

// A lock is automation: the song file keeps it, and reads it back.
void testFile() {
    Rig rig;
    CHECK(rig.session().addTrack(TrackKind::Fm6));
    rig.project().track = 1;
    rig.frames(1);
    rig.lock();
    rig.app.notes().moveCursorTo(60, 2);
    for (int i = 0; i < 20; ++i) rig.tap(R2);
    const std::string text = songText(rig.project());
    CHECK(text.find("auto 1 0 2 1\n") != std::string::npos);
    std::unique_ptr<Project> song(new Project);
    CHECK(parseSong(text, *song));
    CHECK(song->tracks[1].automation[0][0][2] == 1.f);
}

// The chip and the strip: LOCK shows while the mode is on, with the knob and the step's value.
void testShown() {
    Canvas canvas;
    CHECK(canvas.ok);
    if (!canvas.ok) return;
    Rig rig;
    const auto words = [&] {
        DrawLog log;
        rig.frames(1);
        canvas.clear();
        gDrawLog = &log;
        rig.app.draw(canvas.r, *canvas.fonts);
        gDrawLog = nullptr;
        SDL_RenderPresent(canvas.r);
        std::string all;
        for (const DrawLog::Text& t : log.texts) all += t.words + "\n";
        return all;
    };
    CHECK(words().find("LOCK") == std::string::npos);
    rig.lock();
    rig.frames(150); // the said line goes out: what is left is the chip and the strip
    const std::string on = words();
    CHECK(on.find("LOCK") != std::string::npos && on.find("ECHO SEND") != std::string::npos);
    rig.lock();
    rig.frames(150); // the said line ("LOCK ...") goes out
    CHECK(words().find("LOCK") == std::string::npos);
}

} // namespace

int main(int argc, char** argv) {
    setenv("SDL_VIDEODRIVER", "dummy", 1);
    setenv("SDL_AUDIODRIVER", "dummy", 1);
    struct Named { const char* name; void (*run)(); };
    const Named all[] = {
        {"testToggle", testToggle}, {"testPick", testPick}, {"testPickDrums", testPickDrums}, {"testDial", testDial}, {"testOffGrid", testOffGrid}, {"testRoll", testRoll}, {"testFile", testFile}, {"testShown", testShown},
    };
    for (const Named& t : all) {
        bool wanted = argc < 2;
        for (int i = 1; i < argc; ++i) wanted = wanted || std::strcmp(argv[i], t.name) == 0;
        if (!wanted) continue;
        const int before = failures;
        t.run();
        if (failures != before) std::printf("  (in %s)\n", t.name);
    }
    if (failures == 0) std::printf("lock_test: all passed\n");
    return failures == 0 ? 0 : 1;
}
