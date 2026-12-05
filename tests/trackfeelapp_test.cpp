// A SYNTH TRACK'S FEEL in the app (owner, 2026-12-05): the gesture (X held on the piano roll's
// TEMPO stop), the strip's chips off the drawn screen, the dice, B back to OFF, undo, the song
// file, a song without it, and the TEMPO stop's own keys still doing what they did. X held there
// neither sounds nor writes a note. The engine's side is tests/trackfeel_test.cpp.

#include <SDL.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "apotheca/engine.hpp"
#include "apotheca/feel_rule.hpp"
#include "app.hpp"
#include "canvas.hpp"
#include "lane_feel.hpp"
#include "note_marks.hpp"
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

const SDL_Keycode X = SDLK_s, A = SDLK_x, Y = SDLK_a, B = SDLK_z, UP = SDLK_UP, DOWN = SDLK_DOWN, LEFT = SDLK_LEFT, RIGHT = SDLK_RIGHT;
const int kBarTop = ui::kScreenH - ui::kHintsH, kChipTop = kBarTop + 5;
using Chips = std::vector<std::pair<int, int>>; // (left edge, width)

struct Rig {
    std::unique_ptr<Engine> engine{new Engine};
    Input input;
    App app{*engine};
    Uint32 clock = 1000;
    Canvas canvas;

    Rig() {
        CHECK(app.session().addTrack(TrackKind::Phazed));
        app.project().track = 1;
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
    void stick(float x, float y) {
        for (int axis = 0; axis < 2; ++axis) {
            SDL_Event event = {};
            event.type = SDL_CONTROLLERAXISMOTION;
            event.caxis.axis = static_cast<Uint8>(axis == 0 ? SDL_CONTROLLER_AXIS_LEFTX : SDL_CONTROLLER_AXIS_LEFTY);
            event.caxis.value = static_cast<Sint16>((axis == 0 ? x : y) * 32767.f);
            ButtonEvent press;
            if (input.handle(event, press)) app.onButton(press, input);
        }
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
    void settle() { frames(50); }
    Project& project() { return app.project(); }
    Session& session() { return app.session(); }
    NoteScreen& roll() { return app.notes(); }
    TrackFeel feel() { return project().tracks[1].noteFeel; }
    void toTempo() {
        project().bar = 0;
        roll().moveCursorTo(60, 0);
        frames(1);
        tap(UP);
        CHECK(roll().cursorOnTempo());
    }
    int notesWritten() {
        int n = 0;
        for (int bar = 0; bar < kMaxBars; ++bar)
            for (const NoteEvent& e : project().tracks[1].notes[0][bar].notes) n += e.velocity > 0.f;
        return n;
    }
    void draw() {
        frames(1);
        canvas.clear();
        app.draw(canvas.r, *canvas.fonts);
        SDL_RenderPresent(canvas.r);
    }
    Chips chips() const {
        Chips found;
        for (int x = 0; x < ui::kScreenW;) {
            const int w = canvas.run(x, kChipTop, ui::kText);
            if (w > 0) found.push_back({x, w});
            x += w > 0 ? w : 1;
        }
        return found;
    }
    int chipW(const char* key) const { return static_cast<int>(ui::keyWidth(*canvas.fonts, key) + 8.f); }
};

bool same(const TrackFeel& f, int time, int level, int lengths) { return f.time == time && f.level == level && f.lengths == lengths; }

// ---- the gesture ------------------------------------------------------------------------------

void testTheGesture() {
    Rig rig;
    rig.toTempo();
    CHECK(rig.feel().atRest()); // a new track plays plain
    rig.key(X, true);
    rig.frames(1);
    CHECK(rig.roll().feeling() && rig.roll().feelPicked() == kTrackFeelTime);
    // RIGHT: HUMAN TIME up a click through the six, and it stops at 100.
    const int amounts[6] = {0, 10, 25, 50, 75, 100};
    for (int i = 1; i <= 7; ++i) {
        rig.tap(RIGHT);
        CHECK(same(rig.feel(), amounts[i > 5 ? 5 : i], 0, 0));
    }
    rig.tap(LEFT);
    CHECK(same(rig.feel(), 75, 0, 0));
    // DOWN picks HUMAN LEVEL, then LENGTHS, and stops there; UP back, and stops at HUMAN TIME.
    rig.tap(DOWN);
    CHECK(rig.roll().feelPicked() == kTrackFeelLevel);
    rig.tap(RIGHT);
    CHECK(same(rig.feel(), 75, 10, 0));
    rig.tap(DOWN, 3);
    CHECK(rig.roll().feelPicked() == kTrackFeelLengths);
    rig.tap(RIGHT, 2);
    CHECK(same(rig.feel(), 75, 10, 25));
    rig.tap(UP, 4);
    CHECK(rig.roll().feelPicked() == kTrackFeelTime);
    // The cursor stayed on TEMPO, and the tempo where it was: the directions were the feel's.
    CHECK(rig.roll().cursorOnTempo() && rig.project().tempo == 120.f);
    // The stick: one click a push, sideways sets, up / down picks.
    rig.stick(1.f, 0.f);
    rig.frames(1);
    rig.stick(0.f, 0.f);
    rig.frames(1);
    CHECK(same(rig.feel(), 100, 10, 25));
    rig.stick(0.f, 1.f);
    rig.frames(1);
    rig.stick(0.f, 0.f);
    rig.frames(1);
    CHECK(rig.roll().feelPicked() == kTrackFeelLevel);
    rig.key(X, false);
    rig.frames(1);
    CHECK(!rig.roll().feeling() && rig.roll().cursorOnTempo());
    // Let go, the directions are the cursor's again; the pick is kept for the next hold.
    rig.key(X, true);
    rig.frames(1);
    CHECK(rig.roll().feelPicked() == kTrackFeelLevel);
    rig.key(X, false);
    rig.frames(1);
    rig.tap(DOWN);
    CHECK(!rig.roll().cursorOnTempo());
    CHECK(same(rig.feel(), 100, 10, 25));
    // Off TEMPO, X is a key again (on an empty step), and holds no feel.
    rig.key(X, true);
    rig.frames(1);
    CHECK(!rig.roll().feeling() && rig.session().hearingHeld());
    rig.key(X, false);
    rig.frames(2);
}

// X held on TEMPO neither sounds nor writes a note, with RECORD on and the song playing; on an empty
// step of the grid the same press does both (so the check can tell).
void testNothingSoundsOrIsWritten() {
    Rig rig;
    rig.session().setMidiRecording(true);
    rig.session().togglePlay(false);
    rig.frames(4);
    rig.toTempo();
    rig.key(X, true);
    rig.frames(20);
    CHECK(rig.roll().feeling() && !rig.session().hearingHeld());
    rig.key(X, false);
    rig.frames(20);
    CHECK(rig.notesWritten() == 0);
    // The grid's empty step: X is a key, heard, and written while recording.
    rig.tap(DOWN);
    rig.roll().moveCursorTo(64, 3);
    rig.key(X, true);
    rig.frames(20);
    CHECK(rig.session().hearingHeld());
    rig.key(X, false);
    rig.frames(20);
    CHECK(rig.notesWritten() >= 1);
    rig.session().togglePlay(false);
    rig.frames(4);
}

// TEMPO's own keys are as they were: hold A + UP the tempo, hold Y + UP the song's swing, A taps
// (none while X is held: A is nothing then).
void testTheTemposKeysStill() {
    Rig rig;
    rig.toTempo();
    rig.key(A, true);
    rig.frames(1);
    rig.tap(UP);
    rig.key(A, false);
    rig.frames(1);
    CHECK(rig.project().tempo == 121.f);
    rig.key(Y, true);
    rig.frames(1);
    rig.tap(UP);
    rig.key(Y, false);
    rig.frames(1);
    CHECK(rig.project().songSwing == 10 && rig.feel().atRest());
    // X held, A: nothing (no tap, no tempo turned by the directions after it).
    rig.key(X, true);
    rig.frames(1);
    rig.key(A, true);
    rig.frames(1);
    rig.tap(UP);
    rig.key(A, false);
    rig.frames(1);
    CHECK(rig.project().tempo == 121.f && rig.roll().feelPicked() == kTrackFeelTime);
    rig.key(X, false);
    rig.frames(1);
    // Y held first, then X: Y's (the swing), not the feel's.
    rig.key(Y, true);
    rig.frames(1);
    rig.key(X, true);
    rig.frames(1);
    CHECK(!rig.roll().feeling());
    rig.key(X, false);
    rig.key(Y, false);
    rig.frames(1);
    // A tapped in time still sets the tempo (TAP TEMPO), X not held.
    for (int i = 0; i < 5; ++i) {
        rig.key(A, true);
        rig.frames(1);
        rig.key(A, false);
        rig.frames(25); // 26 frames of 16 ms: 416 ms a beat, 144 BPM
    }
    CHECK(rig.project().tempo == 144.f);
}

// ---- the dice, B, undo --------------------------------------------------------------------------

void testTheDiceAndB() {
    Rig rig;
    rig.toTempo();
    rig.settle();
    rig.key(X, true);
    rig.frames(1);
    TrackFeel before = rig.feel();
    for (int roll = 0; roll < 40; ++roll) {
        rig.tap(Y);
        const TrackFeel now = rig.feel();
        CHECK(!now.atRest() && now != before); // always something, never what it was
        for (int which = 0; which < kTrackFeelKinds; ++which) {
            const int amount = trackFeelAmount(now, which);
            CHECK(amount == 0 || amount == 10 || amount == 25); // a small feel
        }
        before = now;
    }
    rig.key(X, false);
    rig.settle();
    // B with X held: all three OFF, one step of undo.
    const TrackFeel rolled = rig.feel();
    rig.key(X, true);
    rig.frames(1);
    rig.tap(B);
    CHECK(rig.feel().atRest());
    CHECK(rig.roll().cursorOnTempo());
    rig.key(X, false);
    rig.settle();
    CHECK(rig.session().undo());
    rig.frames(2);
    CHECK(rig.feel() == rolled);
    // At OFF already, B is nothing: no step of undo of its own.
    rig.session().setTrackFeel(1, 0, 0, 0);
    rig.settle();
    rig.session().setTrackFeel(1, 50, 0, 0);
    rig.settle();
    rig.session().setTrackFeel(1, 0, 0, 0);
    rig.settle();
    rig.key(X, true);
    rig.frames(1);
    rig.tap(B);
    rig.key(X, false);
    rig.settle();
    CHECK(rig.session().undo()); // (the one before: back to 50)
    rig.frames(2);
    CHECK(same(rig.feel(), 50, 0, 0));
    // A turn is undone, as a lane's FEEL is.
    rig.key(X, true);
    rig.frames(1);
    rig.tap(DOWN, 2);
    rig.tap(RIGHT, 6);
    rig.key(X, false);
    rig.settle();
    CHECK(same(rig.feel(), 50, 0, 100));
    CHECK(rig.session().undo());
    rig.frames(2);
    CHECK(same(rig.feel(), 50, 0, 0));
    // B is a step of its own, even straight after a turn: undo puts back what B found.
    rig.key(X, true);
    rig.frames(1);
    rig.tap(RIGHT);
    rig.tap(B);
    rig.key(X, false);
    rig.settle();
    CHECK(rig.feel().atRest());
    CHECK(rig.session().undo());
    rig.frames(2);
    CHECK(same(rig.feel(), 50, 0, 10)); // (LENGTHS was still the one picked)
}

// A kit has no track FEEL (its lanes have theirs); numbers from outside are held to 0..100.
void testDrumsHaveNone() {
    Rig rig;
    rig.session().setTrackFeel(0, 50, 50, 50); // track 0 is the kit
    CHECK(rig.project().tracks[0].noteFeel.atRest());
    rig.session().setTrackFeel(1, 50, 300, -4);
    CHECK(same(rig.feel(), 50, 100, 0)); // held to 0..100
}

// ---- the strip --------------------------------------------------------------------------------

void testTheStrip() {
    Rig rig;
    CHECK(rig.canvas.ok);
    if (!rig.canvas.ok) return;
    rig.toTempo();
    rig.draw();
    CHECK(ui::gHintsOver == 0);
    rig.session().setTrackFeel(1, 100, 100, 100);
    rig.key(X, true);
    for (int pick = 0; pick < kTrackFeelKinds; ++pick) {
        rig.draw();
        // UP / DOWN under TRACK FEEL at the left, LEFT / RIGHT under the one picked, the dice (Y) at the end.
        const Chips chips = rig.chips();
        CHECK(chips.size() == 3);
        if (chips.size() == 3) {
            CHECK(chips[0] == std::make_pair(static_cast<int>(kStripFeelTitleX), rig.chipW("UP / DOWN")));
            CHECK(chips[1] == std::make_pair(static_cast<int>(kStripFeelX[pick]), rig.chipW("LEFT / RIGHT")));
            CHECK(chips[2].second == rig.chipW("Y"));
        }
        CHECK(ui::gHintsOver == 0);
        rig.tap(DOWN);
    }
    rig.key(X, false);
    rig.frames(1);
}

// ---- the song file ----------------------------------------------------------------------------

void testTheSongFile() {
    std::unique_ptr<Project> song(new Project);
    song->tracks[0].kind = TrackKind::Drums;
    song->tracks[1].kind = TrackKind::Fm6;
    const std::string plain = songText(*song);
    CHECK(plain.find("trackfeel") == std::string::npos); // at rest: not a word, the file as it was
    song->tracks[1].noteFeel = trackFeelOf(25, 0, 100);
    const std::string text = songText(*song);
    CHECK(text.find("\ntrackfeel 25 0 100\n") != std::string::npos);
    std::unique_ptr<Project> back(new Project);
    CHECK(parseSong(text, *back));
    CHECK(back->tracks[1].noteFeel == trackFeelOf(25, 0, 100) && back->tracks[0].noteFeel.atRest());
    CHECK(songText(*back) == text);
    // A song from before: every track plain.
    std::unique_ptr<Project> old(new Project);
    CHECK(parseSong(plain, *old) && old->tracks[1].noteFeel.atRest());
    // What a file may say: too much is the most, a missing number OFF, and a kit has none.
    std::string odd = text;
    odd.replace(odd.find("trackfeel 25 0 100"), 18, "trackfeel 400 -3");
    std::unique_ptr<Project> held(new Project);
    CHECK(parseSong(odd, *held) && held->tracks[1].noteFeel == trackFeelOf(100, 0, 0));
    std::string onKit = plain;
    const std::size_t kit = onKit.find("track drums\n");
    CHECK(kit != std::string::npos);
    if (kit != std::string::npos) onKit.insert(kit + 12, "trackfeel 50 50 50\n");
    std::unique_ptr<Project> drums(new Project);
    CHECK(parseSong(onKit, *drums) && drums->tracks[0].noteFeel.atRest());
}

// A duplicated track keeps its feel; a song saved and opened has it again.
void testDuplicate() {
    Rig rig;
    rig.session().setTrackFeel(1, 10, 25, 50);
    const int copy = rig.session().duplicateTrack(1);
    CHECK(copy == 2 && rig.project().tracks[2].noteFeel == trackFeelOf(10, 25, 50));
}

} // namespace

int main(int argc, char** argv) {
    SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
    struct Named { const char* name; void (*run)(); };
    const Named all[] = {
        {"testTheGesture", testTheGesture}, {"testNothingSoundsOrIsWritten", testNothingSoundsOrIsWritten}, {"testTheTemposKeysStill", testTheTemposKeysStill},
        {"testTheDiceAndB", testTheDiceAndB}, {"testDrumsHaveNone", testDrumsHaveNone}, {"testTheStrip", testTheStrip}, {"testTheSongFile", testTheSongFile},
        {"testDuplicate", testDuplicate},
    };
    for (const Named& t : all) {
        bool wanted = argc < 2;
        for (int i = 1; i < argc; ++i) wanted = wanted || std::strcmp(argv[i], t.name) == 0;
        if (!wanted) continue;
        const int before = failures;
        t.run();
        if (failures != before) std::printf("  (in %s)\n", t.name);
    }
    if (failures == 0) std::printf("trackfeelapp_test: all passed\n");
    return failures == 0 ? 0 : 1;
}
