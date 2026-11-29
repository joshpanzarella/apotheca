// Tests for the pads: X on the piano roll and the drum grid as live input. While
// recording (USB KEYBOARD at PLAY + RECORD) and playing, X on empty writes what
// it plays, as a MIDI key does; anywhere else (unarmed, stopped, on a note or a
// hit, a let-go missed while hidden) it only listens.

#include <SDL.h>

#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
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

const SDL_Keycode A = SDLK_x, B = SDLK_z, X = SDLK_s, Y = SDLK_a;
const SDL_Keycode SELECT = SDLK_BACKSPACE, START = SDLK_RETURN;

struct Rig {
    std::unique_ptr<Engine> engine{new Engine};
    Input input;
    App app{*engine};
    Uint32 clock = 1000;

    // Track 1 of `kind`, current, its pattern screen showing, the song stopped.
    explicit Rig(TrackKind kind) {
        app.session().view = View::Pattern;
        frames(2);
        CHECK(app.session().addTrack(kind));
        project().track = 1;
        project().tracks[1].bars[0] = 1;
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
    void undo() {
        key(SELECT, true);
        tap(B);
        key(SELECT, false);
        frames(1);
    }
    void arm() { app.session().setMidiRecording(true); }
    void play() {
        tap(START);
        CHECK(project().playing);
    }
    Project& project() { return app.project(); }
    Session& session() { return app.session(); }
    NoteScreen& roll() { return app.notes(); }
    PatternScreen& grid() { return app.drums(); }
    NotePattern& notes() { return project().tracks[1].notes[0][0]; }
    DrumPattern& drums() { return project().tracks[1].drums[0][0]; }
};

int findNote(const NotePattern& pattern, int pitch) {
    for (int i = 0; i < kMaxNotes; ++i)
        if (pattern.notes[i].velocity > 0.f && pattern.notes[i].pitch == pitch) return i;
    return -1;
}

// X on empty, armed and playing: the cursor's pitch written at the playhead, length 1 on a tap.
void testPadWritesNote() {
    Rig rig(TrackKind::Phazed);
    CHECK(rig.notes().used() == 0);
    rig.arm();
    rig.play();
    rig.frames(3);
    const int pitch = rig.roll().cursorPitch();
    CHECK(rig.notes().at(pitch, rig.roll().cursorStep()) < 0); // empty under the cursor
    const int step = rig.project().playStep;
    rig.tap(X);
    const int slot = findNote(rig.notes(), pitch);
    CHECK(slot >= 0);
    if (slot >= 0) {
        CHECK(rig.notes().notes[slot].step == step);
        CHECK(rig.notes().notes[slot].length == 1.f);
        CHECK(rig.notes().notes[slot].velocity == kPlacedLevel);
    }
}

// Held across steps, the note is as long as it was held; moving the cursor meanwhile changes nothing.
void testPadHoldLengthens() {
    Rig rig(TrackKind::Phazed);
    rig.arm();
    rig.play();
    rig.frames(3);
    const int pitch = rig.roll().cursorPitch();
    rig.key(X, true);
    rig.frames(2);
    const int slot = findNote(rig.notes(), pitch);
    CHECK(slot >= 0);
    if (slot < 0) {
        rig.key(X, false);
        return;
    }
    const int start = rig.notes().notes[slot].step;
    rig.tap(SDLK_RIGHT); // the cursor elsewhere, X still held
    CHECK(rig.roll().cursorPitch() == pitch); // (right moves steps, not keys)
    for (int i = 0; i < 500 && rig.project().playStep < start + 2 && rig.project().playStep >= start; ++i) rig.frames(1);
    rig.key(X, false);
    rig.frames(1);
    const int held = rig.project().playStep - start; // steps elapsed, at least 1: as MIDI's let-go counts
    CHECK(held >= 2);
    CHECK(rig.notes().notes[slot].length == static_cast<float>(held));
    CHECK(findNote(rig.notes(), rig.roll().cursorPitch()) == slot); // nothing at the moved cursor
}

// Unarmed, or armed but stopped: X only listens.
void testPadSilent() {
    {
        Rig rig(TrackKind::Phazed);
        rig.play();
        rig.frames(3);
        rig.tap(X);
        CHECK(rig.notes().used() == 0);
    }
    {
        Rig rig(TrackKind::Phazed);
        rig.arm();
        rig.tap(X);
        CHECK(rig.notes().used() == 0);
    }
}

// X on a note only listens: nothing new where it already plays.
void testPadOnNoteListens() {
    Rig rig(TrackKind::Phazed);
    rig.tap(A); // a note placed under the cursor
    CHECK(rig.notes().used() == 1);
    const int at = rig.notes().at(rig.roll().cursorPitch(), rig.roll().cursorStep());
    CHECK(at >= 0); // the cursor still on it
    rig.arm();
    rig.play();
    rig.frames(3);
    // The playhead off the cursor's step, so a write would be a second note, not the same one again.
    for (int i = 0; i < 500 && rig.project().playStep == rig.roll().cursorStep(); ++i) rig.frames(1);
    CHECK(rig.project().playStep != rig.roll().cursorStep());
    rig.tap(X);
    CHECK(rig.notes().used() == 1);
}

// What X wrote, SEL + B takes back.
void testPadUndo() {
    Rig rig(TrackKind::Phazed);
    rig.arm();
    rig.play();
    rig.frames(60); // the set-up still 700 ms: the note opens a burst of its own
    rig.tap(X);
    CHECK(rig.notes().used() == 1);
    rig.frames(60); // still 700 ms: the burst settles into a step of undo
    rig.undo();
    CHECK(rig.notes().used() == 0);
}

// A hold missed while hidden (X let go on another screen) ends nothing: length stays 1.
void testPadStaleHold() {
    Rig rig(TrackKind::Phazed);
    rig.arm();
    rig.play();
    rig.frames(3);
    const int pitch = rig.roll().cursorPitch();
    rig.key(X, true);
    rig.frames(2);
    const int slot = findNote(rig.notes(), pitch);
    CHECK(slot >= 0);
    rig.session().view = View::Song;
    rig.frames(20); // more than 100 ms elsewhere
    rig.key(X, false);
    rig.frames(2);
    rig.session().view = View::Pattern;
    rig.frames(2);
    if (slot >= 0) CHECK(rig.notes().notes[slot].length == 1.f);
}

// The drum grid: X on empty writes a hit at the playhead; on a hit it only listens.
void testPadDrums() {
    Rig rig(TrackKind::Drums);
    rig.arm();
    rig.play();
    rig.frames(3);
    const int lane = rig.grid().cursorLane();
    const int step = rig.project().playStep;
    CHECK(rig.drums().level[lane][step] == 0.f); // empty under the cursor
    rig.tap(X);
    CHECK(rig.drums().level[lane][step] == kPlacedLevel);
    CHECK(!rig.drums().fromDice[lane][step]);
    const int hits = [&] {
        int n = 0;
        for (int l = 0; l < kDrumLanes; ++l)
            for (int s = 0; s < kSteps; ++s) n += rig.drums().level[l][s] > 0.f ? 1 : 0;
        return n;
    }();
    CHECK(hits == 1);
    // A hit under the cursor, the playhead elsewhere: X only listens.
    rig.tap(A);
    int placed = 0;
    for (int l = 0; l < kDrumLanes; ++l)
        for (int s = 0; s < kSteps; ++s) placed += rig.drums().level[l][s] > 0.f ? 1 : 0;
    CHECK(rig.drums().level[rig.grid().cursorLane()][rig.grid().cursorStep()] > 0.f); // the cursor on a hit
    for (int i = 0; i < 500 && rig.project().playStep == rig.grid().cursorStep(); ++i) rig.frames(1);
    CHECK(rig.project().playStep != rig.grid().cursorStep());
    rig.tap(X);
    int after = 0;
    for (int l = 0; l < kDrumLanes; ++l)
        for (int s = 0; s < kSteps; ++s) after += rig.drums().level[l][s] > 0.f ? 1 : 0;
    CHECK(after == placed);
}

// Unarmed drums, and the session calls with nothing held or out of range: nothing, and no crash.
void testPadDrumSilent() {
    Rig rig(TrackKind::Drums);
    rig.play();
    rig.frames(3);
    rig.tap(X);
    for (int l = 0; l < kDrumLanes; ++l)
        for (int s = 0; s < kSteps; ++s) CHECK(rig.drums().level[l][s] == 0.f);
    rig.session().padNoteOff(60);
    rig.session().padNoteOn(-1, 1.f);
    rig.session().padNoteOn(128, 1.f);
    rig.session().padDrumHit(-1, 1.f);
    rig.session().padDrumHit(kDrumLanes, 1.f);
    rig.frames(2);
    CHECK(rig.notes().used() == 0);
}

} // namespace

int main() {
    testPadWritesNote();
    testPadHoldLengthens();
    testPadSilent();
    testPadOnNoteListens();
    testPadUndo();
    testPadStaleHold();
    testPadDrums();
    testPadDrumSilent();
    if (failures == 0) std::printf("pad: all passed\n");
    return failures == 0 ? 0 : 1;
}
