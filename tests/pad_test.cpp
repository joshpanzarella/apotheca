#include <algorithm>
// Tests for the pads: X on the piano roll and the drum grid as live input, and the
// PADS tab's eight. While recording (SET: RECORD ON, or L3: the stick pressed in) and playing,
// X on empty writes what it plays, as a MIDI key does; anywhere else (unarmed,
// stopped, on a note or a hit, a let-go missed while hidden) it only listens.

#include <SDL.h>

#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

#include "apotheca/engine.hpp"
#include "alchemy.hpp"
#include "app.hpp"
#include "canvas.hpp"
#include "pad_play.hpp"
#include "scales.hpp"
#include "song_file.hpp"
#include "textfit.hpp"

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
const SDL_Keycode UP = SDLK_UP, DOWN = SDLK_DOWN, LEFT = SDLK_LEFT, RIGHT = SDLK_RIGHT;
const SDL_Keycode L1 = SDLK_q, R1 = SDLK_w;
const SDL_Keycode L3 = SDLK_3; // (the stick pressed in)
const SDL_Keycode STICK_LEFT = SDLK_j, STICK_RIGHT = SDLK_l, STICK_UP = SDLK_i, STICK_DOWN = SDLK_k; // the stick's stand-ins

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
    rig.frames(10); // (in a step's second half it is written once the next step begins)
    CHECK(rig.notes().used() == 1);
    rig.frames(60); // still 700 ms: the burst settles into a step of undo
    rig.undo();
    CHECK(rig.notes().used() == 0);
}

// X let go on another screen: seen when the roll is back, it ends what X wrote, as long as X was held (it grew with
// the playhead meanwhile; 2026-12-06, the 100 ms window that kept it a step long also dropped a slow pass's let-go).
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
    rig.frames(60); // more than 100 ms elsewhere (and over two steps)
    rig.key(X, false);
    rig.frames(2);
    rig.session().view = View::Pattern;
    rig.frames(2);
    const float length = slot >= 0 ? rig.notes().notes[slot].length : -1.f;
    CHECK(length > 1.f && length <= 16.f);
    rig.frames(30); // ended: it grows no more
    if (slot >= 0) CHECK(rig.notes().notes[slot].length == length);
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

// The PADS tab on drums: each button its lane, heard and (armed, playing) written.
// The pads go round both diamonds the same way from the left (owner, 2026-12-04): Y X A B, then LEFT UP RIGHT
// DOWN; and each pad's chip names the button that plays it.
void testPadsGoRoundTheSameWay() {
    const Button order[PadsScreen::kPads] = {Button::Y, Button::X, Button::A, Button::B,
                                             Button::Left, Button::Up, Button::Right, Button::Down};
    const char* words[PadsScreen::kPads] = {"Y", "X", "A", "B", "LEFT", "UP", "RIGHT", "DOWN"};
    for (int pad = 0; pad < PadsScreen::kPads; ++pad) {
        CHECK(PadsScreen::padIndex(order[pad]) == pad);
        CHECK(std::string(PadsScreen::padKey(pad)) == words[pad]);
    }
}

void testControllerPadsDrums() {
    Rig rig(TrackKind::Drums);
    rig.app.session().view = View::Pads;
    rig.arm();
    rig.play();
    rig.frames(3);
    const SDL_Keycode keys[PadsScreen::kPads] = {Y, X, A, B, LEFT, UP, RIGHT, DOWN};
    for (int i = 0; i < PadsScreen::kPads; ++i) rig.tap(keys[i]);
    rig.frames(10); // (a hit in a step's second half is written once the next step begins: a step is 8 frames)
    for (int lane = 0; lane < kDrumLanes; ++lane) {
        bool hit = false;
        for (int step = 0; step < kSteps; ++step) hit = hit || rig.drums().level[lane][step] > 0.f;
        CHECK(hit);
    }
    // ...and sounded at once (stopped: only the pad plays, nothing written).
    rig.tap(START);
    CHECK(!rig.project().playing);
    rig.key(Y, true);
    std::vector<float> out(2 * 4000);
    rig.engine->render(out.data(), 4000);
    float peak = 0.f;
    for (float s : out) peak = std::fmax(peak, std::fabs(s));
    CHECK(peak > 0.1f);
    rig.key(Y, false);
    rig.frames(1);
    CHECK(rig.app.pads().heldCount() == 0);
}

// The PADS tab on a synth: eight notes up from C4, held as long as held.
void testControllerPadsMelodic() {
    Rig rig(TrackKind::Phazed);
    rig.app.session().view = View::Pads;
    rig.arm();
    rig.play();
    rig.frames(3);
    rig.tap(Y);
    int slot = findNote(rig.notes(), 60);
    CHECK(slot >= 0); // chromatic default: C4
    if (slot >= 0) CHECK(rig.notes().notes[slot].length == 1.f);
    rig.tap(X);
    CHECK(findNote(rig.notes(), 61) >= 0);
    CHECK(rig.app.pads().heldCount() == 0);
}

// ...in the song's scale where one is on: degrees, never a wrong note.
void testControllerPadsScale() {
    Rig rig(TrackKind::Phazed);
    rig.session().setScale(0, kScaleMajor); // C major
    rig.app.session().view = View::Pads;
    rig.arm();
    rig.play();
    rig.frames(3);
    rig.tap(Y);
    CHECK(findNote(rig.notes(), 60) >= 0); // C
    rig.tap(X);
    CHECK(findNote(rig.notes(), 62) >= 0); // D, not C#
}

// L1 / R1: the track before / after, stopping at the ends.
void testControllerPadsTrack() {
    Rig rig(TrackKind::Drums);
    rig.app.session().view = View::Pads;
    CHECK(rig.project().track == 1);
    rig.tap(L1);
    CHECK(rig.project().track == 0);
    rig.tap(L1);
    CHECK(rig.project().track == 0);
    rig.tap(R1);
    CHECK(rig.project().track == 1);
    rig.tap(R1);
    CHECK(rig.project().track == 1);
}

// A frozen track's pads write nothing (they say so); unarmed or stopped, silence.
void testControllerPadsFrozen() {
    Rig rig(TrackKind::Drums);
    rig.app.session().view = View::Pads;
    rig.arm();
    rig.play();
    rig.frames(3);
    rig.project().tracks[1].frozen = true;
    rig.tap(Y);
    bool hit = false;
    for (int step = 0; step < kSteps; ++step) hit = hit || rig.drums().level[0][step] > 0.f;
    CHECK(!hit && std::string(rig.session().saidText()) == "UNFREEZE FIRST");
}

void testControllerPadsSilent() {
    {
        Rig rig(TrackKind::Drums); // unarmed: nothing written
        rig.app.session().view = View::Pads;
        rig.play();
        rig.frames(3);
        rig.tap(Y);
        bool hit = false;
        for (int step = 0; step < kSteps; ++step) hit = hit || rig.drums().level[0][step] > 0.f;
        CHECK(!hit);
    }
    {
        Rig rig(TrackKind::Phazed); // armed but stopped: nothing written
        rig.app.session().view = View::Pads;
        rig.arm();
        rig.frames(3);
        rig.tap(Y);
        CHECK(findNote(rig.notes(), 60) < 0);
    }
}

// A hold let go on another tab still ends (the App polls the releases).
void testControllerPadsReleaseHidden() {
    Rig rig(TrackKind::Phazed);
    rig.app.session().view = View::Pads;
    rig.arm();
    rig.play();
    rig.frames(3);
    rig.key(Y, true);
    rig.frames(1);
    CHECK(rig.app.pads().heldCount() == 1);
    rig.app.session().view = View::Song;
    rig.key(Y, false);
    rig.frames(2);
    CHECK(rig.app.pads().heldCount() == 0);
    CHECK(findNote(rig.notes(), 60) >= 0);
}

// The tab's hints fit the bar, on drums and on a synth.
void testControllerPadsHintsFit() {
    Canvas canvas;
    CHECK(canvas.ok);
    if (!canvas.ok) return;
    for (TrackKind kind : {TrackKind::Drums, TrackKind::Phazed}) {
        Rig rig(kind);
        rig.app.session().view = View::Pads;
        rig.frames(1);
        canvas.clear();
        rig.app.draw(canvas.r, *canvas.fonts);
        CHECK(ui::gHintsOver == 0.f);
    }
}

// The PADS tab draws a whole screen of its own (owner, 2026-12-01, BUILD 1119: "it does not highlight the tab, and
// it shows remanence of the previous screen"): drawn over another tab's picture it is the same to the pixel as
// drawn on an empty screen, and its top bar is the bar every screen draws, with the PADS tab lit.
void testPadsDrawsAWholeScreen() {
    Canvas canvas;
    CHECK(canvas.ok);
    if (!canvas.ok) return;
    Rig rig(TrackKind::Phazed);
    rig.app.session().view = View::Mods;
    rig.frames(1);
    canvas.clear();
    rig.app.draw(canvas.r, *canvas.fonts); // MOD's picture left behind...
    rig.app.session().view = View::Pads;
    rig.frames(1);
    rig.app.draw(canvas.r, *canvas.fonts); // ...and PADS drawn over it
    const std::vector<Uint32> over = canvas.all();
    canvas.clear();
    rig.app.draw(canvas.r, *canvas.fonts);
    const std::vector<Uint32> fresh = canvas.all();
    CHECK(over == fresh);
    // Its top bar is topBar's, with PADS lit.
    char name[48];
    ui::trackName(rig.app.project(), rig.app.project().track, name, sizeof name);
    canvas.clear();
    ui::topBar(canvas.r, *canvas.fonts, View::Pads, name, rig.app.project());
    const std::vector<Uint32> bar = canvas.all();
    bool same = true;
    for (int i = 0; i < ui::kScreenW * (ui::kTopBarH + 1); ++i) same = same && bar[i] == fresh[i];
    CHECK(same);
}

// Melodic pads wear alchemical symbols (owner, 2026-12-04): the track's own shuffle of the forty, the same every frame
// and every run, never one twice on a page; drawn exactly as alchemy.cpp's rows say, in the row's colour (the ground's
// when held). A page further on in CHORDS brings others. Drum pads keep their own marks.
void testPadSymbols() {
    for (int track = 0; track < kNumTracks; ++track) {
        bool seen[alchemy::kSymbols] = {};
        for (int slot = 0; slot < alchemy::kSymbols; ++slot) {
            const int id = alchemy::padSymbol(track, slot);
            CHECK(id >= 0 && id < alchemy::kSymbols && id == alchemy::padSymbol(track, slot));
            if (id >= 0 && id < alchemy::kSymbols) {
                CHECK(!seen[id]);
                seen[id] = true;
            }
            CHECK(alchemy::padSymbol(track, slot + alchemy::kSymbols) == id);
        }
    }
    int differ = 0;
    for (int slot = 0; slot < 8; ++slot) differ += alchemy::padSymbol(0, slot) != alchemy::padSymbol(1, slot) ? 1 : 0;
    CHECK(differ >= 6); // two tracks, two sets
    // Each of the forty draws, inside its reach, at the pads' size; no two alike (Fire and Water are one turned over).
    Canvas canvas;
    CHECK(canvas.ok);
    if (!canvas.ok) return;
    const int radius = 25;
    std::vector<std::vector<Uint32>> looks;
    for (int id = 0; id < alchemy::kSymbols; ++id) {
        SDL_Rect box = {};
        const int pixels = alchemy::pixelsAt1x(id, radius, &box);
        CHECK(pixels >= 60);
        CHECK(box.x >= -34 && box.y >= -34 && box.x + box.w <= 34 && box.y + box.h <= 34);
        CHECK(box.w >= 12 && box.h >= 12);
        CHECK(alchemy::name(id)[0] != 0);
        canvas.clear();
        alchemy::draw(canvas.r, id, 100.f, 100.f, static_cast<float>(radius), ui::kText);
        looks.push_back(canvas.part(64, 64, 72, 72));
        int drawn = 0;
        for (Uint32 px : looks.back()) drawn += px == Canvas::colour(ui::kText) ? 1 : 0;
        CHECK(drawn == pixels); // all of it inside the box, as many as said
    }
    for (std::size_t i = 0; i < looks.size(); ++i)
        for (std::size_t j = i + 1; j < looks.size(); ++j) CHECK(looks[i] != looks[j]);
    // The strokes are kStrokeW wide at 1x (a line along an axis three pixels), not a thin hair: over the forty, the
    // pixels drawn are over four times the boxes' sides (measured 4.6; strokes three-fifths as wide, 2.7).
    long all = 0, sides = 0;
    for (int id = 0; id < alchemy::kSymbols; ++id) {
        SDL_Rect box = {};
        all += alchemy::pixelsAt1x(id, radius, &box);
        sides += box.w + box.h;
    }
    CHECK(all >= sides * 4);
    CHECK(alchemy::pixelsAt1x(-1, radius) == 0 && alchemy::pixelsAt1x(alchemy::kSymbols, radius) == 0 && alchemy::name(alchemy::kSymbols)[0] == 0);
    // On the screen.
    const auto inMark = [&](PadsScreen& pads, int pad, SDL_Color c) {
        const SDL_Rect rc = pads.padRect(pad);
        int n = 0;
        for (int y = rc.y + 1; y < rc.y + static_cast<int>(rc.h * 0.55f) - 8; ++y)
            for (int x = rc.x + 1; x < rc.x + rc.w - 1; ++x) n += canvas.is(x, y, c) ? 1 : 0;
        return n;
    };
    const auto markOf = [&](PadsScreen& pads, int pad) {
        const SDL_Rect rc = pads.padRect(pad);
        return canvas.part(rc.x, rc.y, rc.w, static_cast<int>(rc.h * 0.55f) - 8);
    };
    Rig rig(TrackKind::Phazed);
    rig.session().setScale(0, kScaleMajor);
    rig.app.session().view = View::Pads;
    rig.project().tracks[1].padPlay = kPadChords;
    rig.frames(1);
    canvas.clear();
    rig.app.draw(canvas.r, *canvas.fonts);
    PadsScreen& pads = rig.app.pads();
    const int r1x = static_cast<int>(std::lround(pads.padRect(0).h * 0.13f));
    for (int pad : {0, 3, 4, 6})
        CHECK(inMark(pads, pad, pad < 4 ? ui::kPurple : ui::kBrass) == alchemy::pixelsAt1x(alchemy::padSymbol(1, pad), r1x));
    const std::vector<Uint32> first = markOf(pads, 0);
    canvas.clear();
    rig.app.draw(canvas.r, *canvas.fonts);
    CHECK(markOf(pads, 0) == first); // the same from frame to frame
    rig.project().tracks[1].padPage = 1;
    canvas.clear();
    rig.app.draw(canvas.r, *canvas.fonts);
    CHECK(markOf(pads, 0) != first); // the second page: the pack's ninth chord's
    CHECK(inMark(pads, 0, ui::kPurple) == alchemy::pixelsAt1x(alchemy::padSymbol(1, 8), r1x));
    CHECK(inMark(pads, 7, ui::kBrass) == 0); // past the pack's end: silent, no mark
    // Held: the ground's colour on teal.
    rig.project().tracks[1].padPage = 0;
    rig.key(Y, true);
    rig.frames(1);
    canvas.clear();
    rig.app.draw(canvas.r, *canvas.fonts);
    CHECK(inMark(pads, 0, ui::kBg) == alchemy::pixelsAt1x(alchemy::padSymbol(1, 0), r1x));
    rig.key(Y, false);
    rig.frames(1);
    // NOTES: the same symbols, pad by pad.
    rig.project().tracks[1].padPlay = kPadNotes;
    canvas.clear();
    rig.app.draw(canvas.r, *canvas.fonts);
    CHECK(markOf(pads, 0) == first);
    // Drums: their own marks (pad 1's filled disc), never a symbol.
    Rig drums(TrackKind::Drums);
    drums.app.session().view = View::Pads;
    drums.frames(1);
    canvas.clear();
    drums.app.draw(canvas.r, *canvas.fonts);
    PadsScreen& kit = drums.app.pads();
    const SDL_Rect rc = kit.padRect(0);
    CHECK(canvas.is(rc.x + rc.w / 2, rc.y + static_cast<int>(rc.h * 0.3f), ui::kPurple));
    CHECK(inMark(kit, 0, ui::kPurple) != alchemy::pixelsAt1x(alchemy::padSymbol(1, 0), r1x));
}

// ---- PLAY modes (pad_play.hpp; owner, 2026-12-01; CHORDS from the song's pack, 2026-12-04) --------------------------

namespace {

PadSetup setupOf(int key, int kind, int play, int octave = kPadOctaveAsBuilt, int chord = -1, int page = 0, const ChordPack* pack = nullptr) {
    PadSetup s;
    s.key = key, s.kind = kind, s.play = play, s.octave = octave, s.chord = chord, s.page = page, s.pack = pack;
    return s;
}

const ChordPack& shipped(const char* name) {
    for (const ChordPack& p : shippedPacks())
        if (p.name == name) return p;
    std::printf("    no shipped pack %s\n", name);
    ++failures;
    return builtInPack();
}

// The pad plays exactly these keys, lowest first, under this name.
bool plays(const PadSound& s, std::initializer_list<int> keys, const char* name) {
    if (s.count != static_cast<int>(keys.size()) || std::string(s.name) != name) {
        std::printf("    played %s (%d keys:", s.name, s.count);
        for (int i = 0; i < s.count; ++i) std::printf(" %d", s.pitches[i]);
        std::printf("), not %s\n", name);
        return false;
    }
    int i = 0;
    for (int k : keys)
        if (s.pitches[i++] != k) {
            std::printf("    %s: key %d is %d, not %d\n", name, i, s.pitches[i - 1], k);
            return false;
        }
    return true;
}

struct Expect {
    std::initializer_list<int> keys;
    const char* name;
};
void eightAre(const PadSetup& setup, const Expect (&want)[8]) {
    for (int pad = 0; pad < 8; ++pad) CHECK(plays(padSound(setup, pad), want[pad].keys, want[pad].name));
}

} // namespace

// NOTES: as PADS always played. The scale's keys up from the octave's C (D major's first is C#), every semitone
// where SCALE is off, and an octave down or up the same.
void testPadPlayNotes() {
    eightAre(setupOf(0, kScaleOff, kPadNotes), {{{60}, "C4"}, {{61}, "C#4"}, {{62}, "D4"}, {{63}, "D#4"}, {{64}, "E4"}, {{65}, "F4"}, {{66}, "F#4"}, {{67}, "G4"}});
    eightAre(setupOf(0, kScaleMajor, kPadNotes), {{{60}, "C4"}, {{62}, "D4"}, {{64}, "E4"}, {{65}, "F4"}, {{67}, "G4"}, {{69}, "A4"}, {{71}, "B4"}, {{72}, "C5"}});
    eightAre(setupOf(2, kScaleMajor, kPadNotes), {{{61}, "C#4"}, {{62}, "D4"}, {{64}, "E4"}, {{66}, "F#4"}, {{67}, "G4"}, {{69}, "A4"}, {{71}, "B4"}, {{73}, "C#5"}});
    eightAre(setupOf(9, kScaleMinorPent, kPadNotes, 3), {{{48}, "C3"}, {{50}, "D3"}, {{52}, "E3"}, {{55}, "G3"}, {{57}, "A3"}, {{60}, "C4"}, {{62}, "D4"}, {{64}, "E4"}});
    eightAre(setupOf(0, kScaleOff, kPadNotes, 5), {{{72}, "C5"}, {{73}, "C#5"}, {{74}, "D5"}, {{75}, "D#5"}, {{76}, "E5"}, {{77}, "F5"}, {{78}, "F#5"}, {{79}, "G5"}});
    CHECK(padSound(setupOf(0, kScaleMajor, kPadNotes), 0).role[0] == 0); // (a key of NOTES says no role)
    CHECK(padSound(setupOf(0, kScaleMajor, kPadNotes), 8).count == 0);   // (no ninth pad)
    CHECK(padSound(setupOf(0, kScaleMajor, kPadNotes), -1).count == 0);
}

// CHORDS: the song's pack, eight to a page, in its order and voicing, moved into the KEY as the roll's Y is; the
// pads past its end silent. No pack chosen: the built-in Plain C (13 chords: two pages).
void testPadPlayChords() {
    eightAre(setupOf(0, kScaleMajor, kPadChords), {{{60, 64, 67}, "C"}, {{62, 65, 69}, "Dm"}, {{64, 67, 71}, "Em"}, {{65, 69, 72}, "F"},
                                                  {{67, 71, 74}, "G"}, {{69, 72, 76}, "Am"}, {{71, 74, 77}, "Bdim"}, {{60, 64, 67, 71}, "Cmaj7"}});
    const PadSetup second = setupOf(0, kScaleMajor, kPadChords, 4, -1, 1);
    CHECK(plays(padSound(second, 0), {62, 65, 69, 72}, "Dm7") && plays(padSound(second, 3), {67, 71, 74, 77}, "G7"));
    CHECK(plays(padSound(second, 4), {69, 72, 76, 79}, "Am7"));
    for (int pad = 5; pad < 8; ++pad) CHECK(padSound(second, pad).count == 0); // past the pack's thirteen
    CHECK(padPages(second) == 2 && padPage(second) == 1);
    CHECK(padPage(setupOf(0, kScaleMajor, kPadChords, 4, -1, 9)) == 1 && padPage(setupOf(0, kScaleMajor, kPadChords, 4, -1, -2)) == 0); // held to the pack
    CHECK(plays(padSound(setupOf(0, kScaleMajor, kPadChords, 4, -1, 9), 0), {62, 65, 69, 72}, "Dm7"));
    // A MINOR: the pack (major) sits on the relative major, so its chords keep their names; the roots climb from A.
    CHECK(plays(padSound(setupOf(9, kScaleMinor, kPadChords), 5), {69, 72, 76}, "Am"));
    CHECK(plays(padSound(setupOf(9, kScaleMinor, kPadChords), 0), {72, 76, 79}, "C"));
    CHECK(plays(padSound(setupOf(9, kScaleMinor, kPadChords), 6), {71, 74, 77}, "Bdim"));
    // D MAJOR: moved up a tone, names and all (spelled as the packs spell keys).
    eightAre(setupOf(2, kScaleMajor, kPadChords), {{{62, 66, 69}, "D"}, {{64, 67, 71}, "Em"}, {{66, 69, 73}, "F#m"}, {{67, 71, 74}, "G"},
                                                  {{69, 73, 76}, "A"}, {{71, 74, 78}, "Bm"}, {{73, 76, 79}, "C#dim"}, {{62, 66, 69, 73}, "Dmaj7"}});
    // SCALE off: the pack in its own key, whatever the KEY (as Y's chord on the roll).
    CHECK(plays(padSound(setupOf(3, kScaleOff, kPadChords), 0), {60, 64, 67}, "C"));
    CHECK(plays(padSound(setupOf(3, kScaleOff, kPadChords), 6), {71, 74, 77}, "Bdim"));
    // OCT 2.
    CHECK(plays(padSound(setupOf(0, kScaleMajor, kPadChords, 2), 4), {43, 47, 50}, "G"));
    // A shipped pack: Smoke's 23 chords are three pages, the last of seven; its voicings as written (Cmaj9's ninth,
    // the 6/9 spread over two octaves), lowest first.
    const ChordPack& smoke = shipped("Smoke");
    CHECK(smoke.chords.size() == 23);
    const PadSetup s0 = setupOf(0, kScaleMajor, kPadChords, 4, -1, 0, &smoke), s2 = setupOf(0, kScaleMajor, kPadChords, 4, -1, 2, &smoke);
    CHECK(padPages(s0) == 3);
    CHECK(plays(padSound(s0, 1), {60, 64, 67, 71, 74}, smoke.chords[1].name));
    CHECK(plays(padSound(s0, 2), {60, 64, 69, 74, 79}, smoke.chords[2].name));
    CHECK(plays(padSound(s0, 3), {61, 64, 67, 70}, smoke.chords[3].name)); // C#dim7: a root off the scale
    CHECK(plays(padSound(s2, 6), {71, 74, 77, 81}, smoke.chords[22].name)); // Bm7b5, the last
    CHECK(padSound(s2, 7).count == 0);
    // Every shipped pack, every chord, in C major: the pack's own names and keys (its root from C4 up, its notes in
    // the order of pitch), as the roll's chord would be built from the same shape.
    for (const ChordPack& pack : shippedPacks()) {
        const int count = static_cast<int>(pack.chords.size());
        for (int i = 0; i < count; ++i) {
            const PadSetup setup = setupOf(0, kScaleMajor, kPadChords, 4, -1, i / kPadsAPage, &pack);
            const PadSound sound = padSound(setup, i % kPadsAPage);
            const ChordShape shape = packChordInKey(pack, i, 0, kScaleMajor);
            CHECK(sound.count == shape.count && std::string(sound.name) == shape.name && sound.root == 60 + shape.rootKey);
            bool rising = true, all = true;
            for (int k = 1; k < sound.count; ++k) rising = rising && sound.pitches[k] > sound.pitches[k - 1];
            for (int k = 0; k < shape.count; ++k) {
                bool found = false;
                for (int j = 0; j < sound.count; ++j) found = found || sound.pitches[j] == sound.root + shape.intervals[k];
                all = all && found;
            }
            CHECK(rising && all);
        }
    }
    CHECK(padChord(second, -1, 4).count == 0 && padChord(second, 13, 4).count == 0 && padChord(second, 12, 4).count == 4);
}

// CHORD NOTES: the chord last played in CHORDS up the pads (lowest first, then all of them again an octave, or as
// many as the chord spans, up); the pack's first before any.
void testPadPlayChordNotes() {
    eightAre(setupOf(0, kScaleMajor, kPadChordNotes), {{{60}, "C4"}, {{64}, "E4"}, {{67}, "G4"}, {{72}, "C5"}, {{76}, "E5"}, {{79}, "G5"}, {{84}, "C6"}, {{88}, "E6"}});
    eightAre(setupOf(0, kScaleMajor, kPadChordNotes, 4, 5), {{{69}, "A4"}, {{72}, "C5"}, {{76}, "E5"}, {{81}, "A5"}, {{84}, "C6"}, {{88}, "E6"}, {{93}, "A6"}, {{96}, "C7"}});
    eightAre(setupOf(0, kScaleMajor, kPadChordNotes, 3, 7), {{{48}, "C3"}, {{52}, "E3"}, {{55}, "G3"}, {{59}, "B3"}, {{60}, "C4"}, {{64}, "E4"}, {{67}, "G4"}, {{71}, "B4"}});
    const char* roles[8] = {"ROOT", "3RD", "5TH", "7TH", "ROOT", "3RD", "5TH", "7TH"};
    for (int pad = 0; pad < 8; ++pad) CHECK(std::string(padSound(setupOf(0, kScaleMajor, kPadChordNotes, 3, 7), pad).role) == roles[pad]);
    CHECK(std::string(padSound(setupOf(0, kScaleMajor, kPadChordNotes), 3).role) == "ROOT"); // a triad: the 4th pad is the root again
    // A chord past the pack's end (another pack chosen since): its first.
    CHECK(plays(padSound(setupOf(0, kScaleMajor, kPadChordNotes, 4, 40), 0), {60}, "C4"));
    // Smoke's Cmaj9: five keys spanning a ninth, so the second round is two octaves up; its ninth said.
    const ChordPack& smoke = shipped("Smoke");
    eightAre(setupOf(0, kScaleMajor, kPadChordNotes, 3, 1, 0, &smoke), {{{48}, "C3"}, {{52}, "E3"}, {{55}, "G3"}, {{59}, "B3"}, {{62}, "D4"}, {{72}, "C5"}, {{76}, "E5"}, {{79}, "G5"}});
    const char* ninth[8] = {"ROOT", "3RD", "5TH", "7TH", "9TH", "ROOT", "3RD", "5TH"};
    for (int pad = 0; pad < 8; ++pad) CHECK(std::string(padSound(setupOf(0, kScaleMajor, kPadChordNotes, 3, 1, 0, &smoke), pad).role) == ninth[pad]);
    // The chord follows the key: Am in A minor, from A4.
    CHECK(plays(padSound(setupOf(9, kScaleMinor, kPadChordNotes, 4, 5), 0), {69}, "A4"));
    // A root that lands on the next octave's C (G of the pack, moved to F major: C) starts in the octave chosen: C4.
    CHECK(plays(padSound(setupOf(5, kScaleMajor, kPadChordNotes, 4, 4), 0), {60}, "C4"));
    CHECK(std::string(padSound(setupOf(5, kScaleMajor, kPadChordNotes, 4, 4), 2).role) == "5TH");
    // The roles by the distance from the root.
    CHECK(std::string(padRole(0)) == "ROOT" && std::string(padRole(3)) == "3RD" && std::string(padRole(4)) == "3RD" && std::string(padRole(10)) == "7TH");
    CHECK(std::string(padRole(14)) == "9TH" && std::string(padRole(17)) == "11TH" && std::string(padRole(21)) == "13TH" && std::string(padRole(13)) == "b9");
    CHECK(std::string(padRole(-5)) == "5TH" && std::string(padRole(-12)) == "ROOT" && std::string(padRole(12)) == "8VE" && std::string(padRole(6)) == "b5");
}

// A pack's own odd voicings (a hand-made pack): keys written out of order are played lowest first; CHORD NOTES' first
// round is the voicing as written, even past an octave's gap, and later rounds climb to the next key of each name
// (an octave doubled in the voicing climbs an octave, never stands still). A pack's index goes round it.
void testPadsOddVoicings() {
    ChordPack pack;
    pack.name = "Odd";
    ChordShape wide;
    std::snprintf(wide.name, sizeof wide.name, "C/wide");
    wide.rootKey = 0, wide.count = 3, wide.intervals[0] = 19, wide.intervals[1] = 0, wide.intervals[2] = 4;
    ChordShape eights;
    std::snprintf(eights.name, sizeof eights.name, "C5/8");
    eights.rootKey = 0, eights.count = 3, eights.intervals[0] = 0, eights.intervals[1] = 7, eights.intervals[2] = 12;
    pack.chords = {wide, eights};
    const PadSound chord = padSound(setupOf(0, kScaleMajor, kPadChords, 4, -1, 0, &pack), 0);
    CHECK(chord.count == 3 && chord.pitches[0] == 60 && chord.pitches[1] == 64 && chord.pitches[2] == 79);
    eightAre(setupOf(0, kScaleMajor, kPadChordNotes, 4, 0, 0, &pack), {{{60}, "C4"}, {{64}, "E4"}, {{79}, "G5"}, {{84}, "C6"}, {{88}, "E6"}, {{91}, "G6"}, {{96}, "C7"}, {{100}, "E7"}});
    eightAre(setupOf(0, kScaleMajor, kPadChordNotes, 3, 1, 0, &pack), {{{48}, "C3"}, {{55}, "G3"}, {{60}, "C4"}, {{72}, "C5"}, {{79}, "G5"}, {{84}, "C6"}, {{96}, "C7"}, {{103}, "G7"}});
    CHECK(std::string(padSound(setupOf(0, kScaleMajor, kPadChordNotes, 3, 1, 0, &pack), 2).role) == "8VE");
    CHECK(std::string(packChordInKey(pack, 2, 0, kScaleMajor).name) == "C/wide");
    CHECK(std::string(packChordInKey(pack, -1, 0, kScaleMajor).name) == "C5/8");
    CHECK(packChordInKey(ChordPack(), 0, 0, kScaleMajor).count == 0);
}

// The octave: from OCT 0 up to the highest where every pad's every key is on the roll (C0..C8), whatever the mode,
// key, scale and pack. One kept past it (another mode, another key) plays at the highest. A silent pad is no bar.
void testPadPlayOctaves() {
    CHECK(padOctaveMost(setupOf(0, kScaleOff, kPadNotes)) == 7);           // 96..103; at 8, 108..115
    CHECK(padOctaveMost(setupOf(0, kScaleMajor, kPadNotes)) == 7);         // 96..108: its last on C8 itself
    CHECK(padOctaveMost(setupOf(0, kScaleMajor, kPadChords)) == 6);        // Bdim's F at 101
    CHECK(padOctaveMost(setupOf(11, kScaleMajor, kPadChords)) == 5);       // B: A#dim's E at 88 + 12
    CHECK(padOctaveMost(setupOf(0, kScaleMajor, kPadChords, 4, -1, 1)) == 6); // the second page, three pads silent
    std::vector<const ChordPack*> packs{nullptr};
    for (const ChordPack& p : shippedPacks()) packs.push_back(&p);
    for (const ChordPack* pack : packs)
        for (int key : {0, 4, 9, 11})
            for (int kind : {kScaleOff, kScaleMajor, kScaleMinor, kScaleMinorPent, kScaleHarmonicMinor})
                for (int play = 0; play < kPadPlays; ++play)
                    for (int page = 0; page < 3; ++page) {
                        PadSetup s = setupOf(key, kind, play, 0, 6, page, pack);
                        const int most = padOctaveMost(s);
                        // Room to move: OCT 4, as built, always fits; but CHORD NOTES of a pack's widest voicing (Hearth's
                        // Em over two octaves, six keys, from B) climbs past C8 there, and starts at OCT 3.
                        CHECK(most >= (play == kPadChordNotes && pack ? 3 : 4));
                        if (most < 3) std::printf("    %s key %d scale %d play %d page %d: OCT %d at most\n", s.chords().name.c_str(), key, kind, play, page, most);
                        for (int octave = kPadOctaveLowest; octave <= kPadOctaveHighest; ++octave) {
                            s.octave = octave;
                            bool fits = true;
                            int sounding = 0;
                            for (int pad = 0; pad < 8; ++pad) {
                                const PadSound sound = padSound(s, pad);
                                sounding += sound.count > 0 ? 1 : 0;
                                for (int k = 0; k < sound.count; ++k) fits = fits && sound.pitches[k] >= kRollLowest && sound.pitches[k] <= kRollHighest;
                            }
                            CHECK(fits && sounding > 0);
                            CHECK(padOctave(s) == (octave > most ? most : octave));
                        }
                    }
    PadSetup low = setupOf(0, kScaleOff, kPadNotes, -3);
    CHECK(padOctave(low) == kPadOctaveLowest);
    CHECK(plays(padSound(setupOf(0, kScaleOff, kPadNotes, 0), 0), {12}, "C0"));
    CHECK(plays(padSound(setupOf(0, kScaleMajor, kPadNotes, 9), 7), {108}, "C8")); // kept at 9: played at 7
}

// The head line: the mode (CHORDS' page where the pack has more than one), the key, the pack or the chord, the octave.
void testPadPlayHeadLine() {
    const auto head = [](const PadSetup& s) {
        char text[64];
        padHeadLine(s, text, sizeof text);
        return std::string(text);
    };
    CHECK(head(setupOf(0, kScaleOff, kPadNotes)) == "NOTES - CHROMATIC - OCT 4");
    CHECK(head(setupOf(0, kScaleMajor, kPadNotes, 3)) == "NOTES - C MAJOR - OCT 3");
    CHECK(head(setupOf(0, kScaleMajor, kPadChords)) == "CHORDS 1-8 - Plain C - OCT 4");
    CHECK(head(setupOf(0, kScaleMajor, kPadChords, 4, -1, 1)) == "CHORDS 9-13 - Plain C - OCT 4");
    CHECK(head(setupOf(0, kScaleMajor, kPadChords7)) == "CHORDS 1-8 - Plain C - OCT 4"); // (CHORDS 7, retired: CHORDS)
    CHECK(head(setupOf(9, kScaleMinor, kPadChords, 4, -1, 2, &shipped("Smoke"))) == "CHORDS 17-23 - Smoke - OCT 4");
    CHECK(head(setupOf(9, kScaleMinor, kPadChords, 4, -1, 0, &shipped("Luminous"))) == "CHORDS - Luminous - OCT 4"); // one page
    CHECK(head(setupOf(0, kScaleMajor, kPadChordNotes)) == "CHORD NOTES - C - OCT 4");
    CHECK(head(setupOf(0, kScaleMajor, kPadChordNotes, 3, 8)) == "CHORD NOTES - Dm7 - OCT 3");
    CHECK(head(setupOf(0, kScaleMajor, kPadChords, 8)) == "CHORDS 1-8 - Plain C - OCT 6"); // the octave heard
    CHECK(head(setupOf(0, kScaleMajor, 9)) == "NOTES - C MAJOR - OCT 4");                   // a later program's mode
    CHECK(std::string(padPlayName(kPadChordNotes)) == "CHORD NOTES" && std::string(padPlayName(-1)) == "NOTES");
    CHECK(padPlayOf(kPadPlays) == kPadNotes && padPlayOf(kPadChordNotes) == kPadChordNotes && padPlayOf(-1) == kPadNotes);
    CHECK(padPlayOf(kPadChords7) == kPadChords && padPlayOf(kPadChords) == kPadChords);
    CHECK(std::string(padPlayName(kPadPlays)) == "NOTES");
}

// The stick on PADS: LEFT / RIGHT walk NOTES, CHORDS' pages and CHORD NOTES, UP / DOWN the octave, once a push however
// long it is held, stopping at the ends. A push already made when the tab comes up is no click. On drums: nothing.
void testPadsStickSteps() {
    Rig rig(TrackKind::Phazed);
    rig.app.session().view = View::Pads;
    rig.frames(2);
    TrackData& t = rig.project().tracks[1];
    const auto push = [&](SDL_Keycode way, int frames) {
        rig.key(way, true);
        rig.frames(frames);
        rig.key(way, false);
        rig.frames(1);
    };
    push(STICK_RIGHT, 30); // held half a second: one click
    CHECK(t.padPlay == kPadChords && t.padPage == 0);
    push(STICK_RIGHT, 1); // Plain C's second page
    CHECK(t.padPlay == kPadChords && t.padPage == 1);
    push(STICK_RIGHT, 1);
    CHECK(t.padPlay == kPadChordNotes);
    push(STICK_RIGHT, 1); // the end: it stops
    CHECK(t.padPlay == kPadChordNotes);
    push(STICK_LEFT, 30); // back in at the last page
    CHECK(t.padPlay == kPadChords && t.padPage == 1);
    push(STICK_LEFT, 1);
    CHECK(t.padPlay == kPadChords && t.padPage == 0);
    push(STICK_LEFT, 1);
    push(STICK_LEFT, 1);
    CHECK(t.padPlay == kPadNotes);
    push(STICK_UP, 30);
    CHECK(t.padOctave == 5);
    push(STICK_DOWN, 1);
    push(STICK_DOWN, 1);
    CHECK(t.padOctave == 3);
    for (int i = 0; i < 12; ++i) push(STICK_DOWN, 1);
    CHECK(t.padOctave == kPadOctaveLowest);
    for (int i = 0; i < 12; ++i) push(STICK_UP, 1);
    CHECK(t.padOctave == 7); // chromatic NOTES: the highest that fits
    CHECK(rig.app.pads().padPitch(0) == 96);
    // A mode where that is too high: it plays at its highest, and the next step keeps the octave heard.
    push(STICK_RIGHT, 1);
    CHECK(t.padPlay == kPadChords && t.padPage == 0 && t.padOctave == 7 && rig.app.pads().padPitch(0) == 84);
    push(STICK_RIGHT, 1);
    CHECK(t.padPlay == kPadChords && t.padPage == 1 && t.padOctave == 6);
    // Pushed on another tab and still pushed when PADS comes up: no click until it has been back to the middle.
    rig.app.session().view = View::Song;
    rig.frames(2);
    rig.key(STICK_LEFT, true);
    rig.frames(2);
    rig.app.session().view = View::Pads;
    rig.frames(10);
    CHECK(t.padPlay == kPadChords && t.padPage == 1);
    rig.key(STICK_LEFT, false);
    rig.frames(1);
    push(STICK_LEFT, 1);
    CHECK(t.padPlay == kPadChords && t.padPage == 0);
    // A sideways push that drifts up is the mode alone.
    rig.key(STICK_RIGHT, true);
    rig.key(STICK_UP, true);
    rig.frames(3);
    rig.key(STICK_UP, false);
    rig.key(STICK_RIGHT, false);
    rig.frames(1);
    CHECK(t.padPlay == kPadChords && t.padPage == 1 && t.padOctave == 6);
    // A pack of one page (Luminous): CHORDS is one stop.
    for (std::size_t i = 0; i < rig.session().packs.size(); ++i)
        if (rig.session().packs[i].name == "Luminous") rig.session().choosePack(static_cast<int>(i));
    CHECK(rig.session().packs[static_cast<std::size_t>(rig.session().packIndex())].name == "Luminous");
    push(STICK_RIGHT, 1);
    CHECK(t.padPlay == kPadChordNotes);
    push(STICK_LEFT, 1);
    CHECK(t.padPlay == kPadChords && t.padPage == 0);
    // A page kept past a smaller pack's end plays its last, and the walk goes on from there.
    rig.session().choosePack(0); // Plain C
    t.padPage = 7;
    push(STICK_LEFT, 1);
    CHECK(t.padPlay == kPadChords && t.padPage == 0);
    // Drums: nothing.
    Rig drums(TrackKind::Drums);
    drums.app.session().view = View::Pads;
    drums.frames(2);
    drums.key(STICK_RIGHT, true);
    drums.frames(2);
    drums.key(STICK_RIGHT, false);
    drums.key(STICK_UP, true);
    drums.frames(2);
    drums.key(STICK_UP, false);
    drums.frames(1);
    CHECK(drums.project().tracks[1].padPlay == kPadNotes && drums.project().tracks[1].padOctave == kPadOctaveAsBuilt);
}

// A chord pad, armed and playing: its keys written as loose notes on the step, as a keyboard's chord; the chord is
// the one CHORD NOTES then spreads (its place in the pack, the page counted).
void testPadsChordRecords() {
    Rig rig(TrackKind::Phazed);
    rig.session().setScale(0, kScaleMajor);
    rig.app.session().view = View::Pads;
    rig.project().tracks[1].padPlay = kPadChords;
    rig.arm();
    rig.play();
    rig.frames(3);
    rig.tap(UP); // pad 6: Am
    const int a = findNote(rig.notes(), 69), c = findNote(rig.notes(), 72), e = findNote(rig.notes(), 76);
    CHECK(a >= 0 && c >= 0 && e >= 0);
    CHECK(rig.notes().used() == 3);
    if (a >= 0 && c >= 0 && e >= 0) {
        CHECK(rig.notes().notes[a].step == rig.notes().notes[c].step && rig.notes().notes[c].step == rig.notes().notes[e].step);
        for (int slot : {a, c, e}) CHECK(rig.notes().notes[slot].length == 1.f && rig.notes().notes[slot].velocity == kPlacedLevel);
    }
    for (int i = 0; i < kMaxChords; ++i) CHECK(rig.notes().chords[i].velocity == 0.f); // loose notes, not a chord event
    CHECK(rig.project().tracks[1].padChord == 5);
    rig.project().tracks[1].padPlay = kPadChordNotes;
    CHECK(rig.app.pads().padPitch(0) == 69 && rig.app.pads().padPitch(1) == 72 && rig.app.pads().padPitch(3) == 81);
    rig.project().tracks[1].padPlay = kPadChords, rig.project().tracks[1].padPage = 1;
    rig.tap(LEFT); // pad 5 of the second page: the pack's 13th, Am7
    CHECK(rig.project().tracks[1].padChord == 12);
    const int used = rig.notes().used();
    rig.tap(RIGHT); // pad 7 of the second page: past the pack's end, silent
    CHECK(rig.project().tracks[1].padChord == 12 && rig.notes().used() == used);
    rig.project().tracks[1].padPlay = kPadChordNotes;
    CHECK(rig.app.pads().padPitch(3) == 67 + 12); // Am7's 7th, G5
    // NOTES and CHORD NOTES pads leave the chord as it is.
    rig.tap(Y);
    CHECK(rig.project().tracks[1].padChord == 12);
    rig.project().tracks[1].padPlay = kPadNotes;
    rig.tap(Y);
    CHECK(rig.project().tracks[1].padChord == 12);
    CHECK(rig.app.pads().heldCount() == 0);
}

// The song's pack, as SET chooses it: the pads play its chords at once (Smoke's maj9 on pad 2), and the roll's Y in hand
// and the pad are one chord.
void testPadsFollowThePack() {
    Rig rig(TrackKind::Phazed);
    rig.session().setScale(2, kScaleMajor); // D major: Smoke moved up a tone
    rig.app.session().view = View::Pads;
    rig.project().tracks[1].padPlay = kPadChords;
    rig.frames(1);
    CHECK(std::string(rig.app.pads().padSoundOf(0).name) == "D");
    int smoke = -1;
    for (std::size_t i = 0; i < rig.session().packs.size(); ++i)
        if (rig.session().packs[i].name == "Smoke") smoke = static_cast<int>(i);
    CHECK(smoke > 0);
    rig.session().choosePack(smoke);
    const PadSound pad = rig.app.pads().padSoundOf(1);
    const ChordShape shape = packChordInKey(rig.session().packs[static_cast<std::size_t>(smoke)], 1, 2, kScaleMajor);
    CHECK(std::string(pad.name) == shape.name && std::string(pad.name) == "Dmaj9");
    CHECK(plays(pad, {62, 66, 69, 73, 76}, "Dmaj9"));
    // Played, the keys sound and are written as the roll's chord's would be: the same notes.
    rig.arm();
    rig.play();
    rig.frames(3);
    rig.tap(X);
    for (int k : {62, 66, 69, 73, 76}) CHECK(findNote(rig.notes(), k) >= 0);
    CHECK(rig.project().tracks[1].padChord == 1);
}

// Two chord pads that share keys, held together: a shared key is struck once and ends only when the last pad holding
// it is let go (letting go of C keeps Em's E and G sounding, and written on).
void testPadsSharedKeys() {
    Rig rig(TrackKind::Phazed);
    rig.session().setScale(0, kScaleMajor);
    rig.app.session().view = View::Pads;
    rig.project().tracks[1].padPlay = kPadChords;
    rig.arm();
    rig.play();
    rig.frames(3);
    const int start = rig.project().playStep;
    rig.key(Y, true); // C: 60 64 67
    rig.key(A, true); // Em: 64 67 71
    rig.frames(1);
    CHECK(rig.app.pads().heldCount() == 2);
    CHECK(rig.notes().used() == 4); // 60 64 67 71: the shared two once
    for (int i = 0; i < 500 && rig.project().playStep < start + 2 && rig.project().playStep >= start; ++i) rig.frames(1);
    rig.key(Y, false);
    rig.frames(1);
    const int mid = rig.project().playStep;
    for (int i = 0; i < 500 && rig.project().playStep < mid + 2 && rig.project().playStep >= mid; ++i) rig.frames(1);
    rig.key(A, false);
    rig.frames(1);
    CHECK(rig.app.pads().heldCount() == 0);
    const auto length = [&](int pitch) {
        const int slot = findNote(rig.notes(), pitch);
        return slot >= 0 ? rig.notes().notes[slot].length : -1.f;
    };
    CHECK(length(60) >= 2.f);
    CHECK(length(64) > length(60));
    CHECK(length(67) == length(64) && length(71) == length(64));
    // The second pad pressed a step later: its shared keys are already sounding, so they are not struck again (a
    // second key-on would leave a voice the one key-off cannot end); but they ARE written again, from here, for the new
    // pad, the held pad's notes of them ending here (2026-12-06: the new chord was written without them).
    rig.key(Y, true);
    rig.frames(1);
    const int at = rig.project().playStep;
    for (int i = 0; i < 500 && rig.project().playStep == at; ++i) rig.frames(1);
    const int before = rig.notes().used();
    rig.key(A, true);
    rig.frames(1);
    CHECK(rig.notes().used() == before + 3); // Em whole: B, and E and G again from this step (C's end here)
    rig.key(Y, false);
    rig.key(A, false);
    rig.frames(1);
    CHECK(rig.app.pads().heldCount() == 0);
}

// Drums keep their eight lanes whatever the synth tracks are set to, and say no mode.
void testPadsDrumsUnaffected() {
    Rig rig(TrackKind::Drums);
    rig.project().tracks[1].padPlay = kPadChords; // (as a file could not write it: a drum track's is never read)
    rig.app.session().view = View::Pads;
    rig.arm();
    rig.play();
    rig.frames(3);
    rig.tap(X);
    bool hit = false;
    for (int step = 0; step < kSteps; ++step) hit = hit || rig.drums().level[1][step] > 0.f;
    CHECK(hit);
    CHECK(rig.notes().used() == 0);
    Canvas canvas;
    if (!canvas.ok) return;
    DrawLog log;
    gDrawLog = &log;
    rig.app.draw(canvas.r, *canvas.fonts);
    gDrawLog = nullptr;
    bool lanes = false, head = false;
    for (const DrawLog::Text& t : log.texts) {
        lanes = lanes || t.words == DrumKit::laneName(0);
        head = head || t.words.find(" - OCT ") != std::string::npos || t.words == "octave";
    }
    CHECK(lanes && !head);
}

// At XL (and LARGE) the head line stays clear of RECORD and on the screen, every pad's words stay in their pad,
// and the hints fit, in every mode and the widest settings.
void testPadsHeadFitsAtXl() {
    for (int size : {static_cast<int>(kTextLarge), static_cast<int>(kTextXl)}) {
        Canvas canvas;
        CHECK(canvas.ok);
        if (!canvas.ok) return;
        CHECK(canvas.fonts->load(canvas.r, loadFontFile(), size));
        struct Case { int key, kind, play, chord, page; const char* pack; };
        const Case cases[] = {{0, kScaleOff, kPadNotes, -1, 0, ""}, {0, kScaleMajor, kPadChords, -1, 0, ""}, {6, kScaleHarmonicMinor, kPadChords, -1, 1, ""},
                              {3, kScaleMinor, kPadChords, -1, 0, "Smoke"}, {3, kScaleMinor, kPadChords, -1, 1, "Smoke"}, {3, kScaleMinor, kPadChords, -1, 2, "Smoke"},
                              {6, kScaleHarmonicMinor, kPadChords, -1, 1, "Elegy"}, {6, kScaleOff, kPadChords, -1, 2, "Elegy"},
                              {1, kScaleHarmonicMinor, kPadChordNotes, 15, 0, "Smoke"}, {6, kScaleDorian, kPadChords, -1, 1, "Afterglow"}};
        for (const Case& k : cases) {
            Rig rig(TrackKind::Phazed);
            rig.session().setScale(k.key, k.kind);
            for (std::size_t i = 0; i < rig.session().packs.size(); ++i)
                if (rig.session().packs[i].name == k.pack) rig.session().choosePack(static_cast<int>(i));
            TrackData& t = rig.project().tracks[1];
            t.padPlay = static_cast<std::uint8_t>(k.play), t.padChord = static_cast<std::int8_t>(k.chord), t.padPage = static_cast<std::uint8_t>(k.page);
            rig.app.session().view = View::Pads;
            rig.arm();
            rig.frames(1);
            canvas.clear();
            DrawLog log;
            gDrawLog = &log;
            rig.app.draw(canvas.r, *canvas.fonts);
            gDrawLog = nullptr;
            CHECK(ui::gHintsOver == 0.f);
            if (ui::gHintsOver != 0.f) std::printf("    the hints are %.0f pixels over\n", ui::gHintsOver);
            textfit::Frame f = textfit::frameOf(log);
            const textfit::Text* head = nullptr;
            const textfit::Text* arm = nullptr;
            bool stickHint = false;
            for (const textfit::Text& x : f.texts) {
                stickHint = stickHint || x.words == "octave"; // (drawDoes draws "mode / octave" a part at a time)
                if (x.words.find(" - OCT ") != std::string::npos) head = &x;
                if (x.words == "RECORD") arm = &x;
                CHECK(textfit::onScreen(x));
            }
            CHECK(head && arm && stickHint);
            if (head && arm) {
                CHECK(textfit::clear(*head, *arm));
                if (!textfit::clear(*head, *arm)) std::printf("    at size %d \"%s\" runs into RECORD\n", size, head->words.c_str());
            }
            for (int pad = 0; pad < PadsScreen::kPads; ++pad) {
                const SDL_Rect rc = rig.app.pads().padRect(pad);
                const textfit::Box box = {0, true, static_cast<float>(rc.x), static_cast<float>(rc.y), static_cast<float>(rc.w), static_cast<float>(rc.h)};
                for (const textfit::Text& x : f.texts) {
                    const float cx = x.x + x.w / 2.f, cy = x.y + x.h / 2.f;
                    if (cx < box.x || cx > box.x + box.w || cy < box.y || cy > box.y + box.h) continue;
                    CHECK(textfit::inside(x, box));
                    if (!textfit::inside(x, box)) std::printf("    at size %d \"%s\" leaves pad %d\n", size, x.words.c_str(), pad + 1);
                    for (const textfit::Text& y : f.texts)
                        if (&x != &y && textfit::inside(y, box)) CHECK(textfit::clear(x, y));
                }
            }
        }
    }
}

// Kept with the song: `padplay MODE OCTAVE CHORD 0 PAGE`, left out at a new track's; an old song opens in NOTES at
// OCT 4; numbers held to their limits; a drum track's never read; the fourth (CHORDS 7's SEVENTH) written 0 and never
// read, and a line of four (from before the pages) on the first page. A KEY with SCALE off is kept too (`scale 3 0`).
void testPadPlaySongFile() {
    std::unique_ptr<Project> p(new Project);
    CHECK(parseSong("apotheca-song 1\ntrack drums\nscene 1\ntrack phazed\nscene 1\n", *p));
    CHECK(p->tracks[1].padPlay == kPadNotes && p->tracks[1].padOctave == kPadOctaveAsBuilt && p->tracks[1].padChord == -1 && p->tracks[1].padPage == 0);
    CHECK(songText(*p).find("padplay") == std::string::npos);
    p->tracks[1].padPlay = kPadChordNotes, p->tracks[1].padOctave = 3, p->tracks[1].padChord = 21, p->tracks[1].padPage = 2;
    const std::string text = songText(*p);
    CHECK(text.find("padplay 3 3 21 0 2\n") != std::string::npos);
    std::unique_ptr<Project> q(new Project);
    CHECK(parseSong(text, *q));
    CHECK(q->tracks[1].sameFields(p->tracks[1]));
    CHECK(songText(*q) == text);
    // Each field alone is written (none is taken for the rest's default).
    for (int field = 0; field < 4; ++field) {
        std::unique_ptr<Project> one(new Project);
        CHECK(parseSong("apotheca-song 1\ntrack phazed\n", *one));
        TrackData& t = one->tracks[0];
        if (field == 0) t.padPlay = kPadChords;
        if (field == 1) t.padOctave = 5;
        if (field == 2) t.padChord = 0;
        if (field == 3) t.padPage = 1;
        std::unique_ptr<Project> back(new Project);
        CHECK(parseSong(songText(*one), *back));
        CHECK(back->tracks[0].sameFields(t));
    }
    // Held to their limits; a mode nobody knows is NOTES, CHORDS 7 is CHORDS; a short line keeps the rest a new
    // track's; drums never.
    CHECK(parseSong("apotheca-song 1\ntrack phazed\npadplay 9 99 400 7 999\ntrack fm6\npadplay 2\ntrack drums\npadplay 1 3 2 1 1\ntrack phazed\npadplay -5 -9 -9 -1 -4\n"
                    "track phazed\npadplay 2 4 6 1\n", *q));
    CHECK(q->tracks[0].padPlay == kPadNotes && q->tracks[0].padOctave == kPadOctaveHighest && q->tracks[0].padChord == 127 && q->tracks[0].padPage == 255);
    CHECK(q->tracks[1].padPlay == kPadChords && q->tracks[1].padOctave == kPadOctaveAsBuilt && q->tracks[1].padChord == -1 && q->tracks[1].padPage == 0);
    CHECK(q->tracks[2].padPlay == kPadNotes && q->tracks[2].padOctave == kPadOctaveAsBuilt && q->tracks[2].padChord == -1 && q->tracks[2].padPage == 0);
    CHECK(q->tracks[3].padPlay == kPadNotes && q->tracks[3].padOctave == kPadOctaveLowest && q->tracks[3].padChord == -1 && q->tracks[3].padPage == 0);
    CHECK(q->tracks[4].padPlay == kPadChords && q->tracks[4].padOctave == 4 && q->tracks[4].padChord == 6 && q->tracks[4].padPage == 0);
    CHECK(songText(*q).find("padplay 1 3") == std::string::npos); // (the drum track's: not written)
    // The KEY with SCALE off.
    std::unique_ptr<Project> k(new Project);
    k->scaleKey = 3;
    CHECK(songText(*k).find("scale 3 0\n") != std::string::npos);
    std::unique_ptr<Project> kb(new Project);
    CHECK(parseSong(songText(*k), *kb));
    CHECK(kb->scaleKey == 3 && kb->scaleKind == kScaleOff);
    std::unique_ptr<Project> none(new Project);
    CHECK(songText(*none).find("scale") == std::string::npos); // C, OFF: as before
}

// A playing aid, not an edit: the stick makes no step of undo, and an undo leaves the mode and octave as they are.
void testPadsModeIsNotUndone() {
    Rig rig(TrackKind::Phazed);
    rig.app.session().view = View::Pads;
    rig.frames(60);
    rig.session().setScale(0, kScaleMajor); // an edit: a step of undo
    rig.frames(60);
    rig.key(STICK_RIGHT, true);
    rig.frames(2);
    rig.key(STICK_RIGHT, false);
    rig.frames(1);
    rig.key(STICK_UP, true);
    rig.frames(2);
    rig.key(STICK_UP, false);
    rig.frames(60);
    CHECK(rig.project().tracks[1].padPlay == kPadChords && rig.project().tracks[1].padOctave == 5);
    rig.undo();
    CHECK(rig.project().scaleKind == kScaleOff); // the edit went back...
    CHECK(rig.project().tracks[1].padPlay == kPadChords && rig.project().tracks[1].padOctave == 5); // ...the pads did not
}

// L3 is the stick pressed in, and pressing it tips the stick (owner, 2026-12-06: a take began an octave up). A light
// tip is no click; a click just before L3 is put back as L3 goes down; nothing the stick does while L3 is held counts.
void testPadsStickGuardsL3() {
    Rig rig(TrackKind::Phazed);
    rig.app.session().view = View::Pads;
    rig.frames(2);
    TrackData& t = rig.project().tracks[1];
    Session& session = rig.session();
    const auto axisY = [&](float v) { // the stick's up / down, as the handheld sends it (up is negative)
        SDL_Event event = {};
        event.type = SDL_CONTROLLERAXISMOTION;
        event.caxis.axis = SDL_CONTROLLER_AXIS_LEFTY;
        event.caxis.value = static_cast<Sint16>(v * 32767.f);
        ButtonEvent press;
        if (rig.input.handle(event, press)) rig.app.onButton(press, rig.input);
    };
    const int start = t.padOctave;
    // A light tip (past the dead zone, short of firm): nothing.
    axisY(-0.4f), rig.frames(5), axisY(0.f), rig.frames(2);
    CHECK(t.padOctave == start);
    // A firm push: one click.
    axisY(-0.9f), rig.frames(3), axisY(0.f), rig.frames(2);
    CHECK(t.padOctave == start + 1);
    // ...and L3 a moment after (the push WAS the stick tipping as it went in): put back, and the take begins.
    rig.frames(5);
    rig.key(L3, true);
    CHECK(t.padOctave == start && session.midiRecording() && rig.project().playing);
    rig.frames(2);
    rig.key(L3, false);
    rig.frames(2);
    CHECK(t.padOctave == start);
    // The tip in the same frame as L3 (seen, not acted on yet): never acted on.
    rig.tap(L3); // (disarmed, playing on)
    axisY(-0.9f), rig.frames(1);
    rig.key(L3, true);
    rig.frames(3);
    CHECK(t.padOctave == start && session.midiRecording());
    // Pushed while L3 is held, and still pushed when it is let go: nothing until the stick is back in the middle.
    rig.key(L3, false);
    rig.frames(3);
    CHECK(t.padOctave == start);
    axisY(0.f), rig.frames(2);
    axisY(-0.9f), rig.frames(2), axisY(0.f), rig.frames(2);
    CHECK(t.padOctave == start + 1);
    // Pushed from the middle while L3 is held: nothing, then or after.
    rig.frames(40); // (the click above long past: L3 keeps it)
    rig.key(L3, true);
    rig.frames(2);
    axisY(-0.9f), rig.frames(3), axisY(0.f), rig.frames(2);
    rig.key(L3, false);
    rig.frames(2);
    CHECK(t.padOctave == start + 1);
    // A click long enough before L3 (more than kClickBeforeL3Ms) was meant: kept.
    axisY(-0.9f), rig.frames(2), axisY(0.f), rig.frames(2);
    CHECK(t.padOctave == start + 2);
    rig.frames(40);
    rig.tap(L3);
    CHECK(t.padOctave == start + 2);
}

// L3 on PADS (owner, 2026-12-05: "the stick click to be record wherever there is a record function"; it was a held
// START). START plays and stops on its press, with no hold to wait for. L3 from stopped: RECORD for this take and
// then the song plays; L3 while playing arms or disarms, playing on.
void testPadsL3Records() {
    Rig rig(TrackKind::Drums);
    rig.app.session().view = View::Pads;
    rig.frames(1);
    Session& session = rig.session();
    CHECK(!session.midiRecording() && !rig.project().playing);
    // START: plays on its press (nothing waits for a let-go), nothing armed; again, it stops on its press.
    rig.key(START, true);
    CHECK(rig.project().playing && !session.midiRecording());
    rig.frames(40); // (held on: nothing more, no RECORD)
    CHECK(rig.project().playing && !session.midiRecording());
    rig.key(START, false);
    rig.frames(1);
    CHECK(rig.project().playing && !session.midiRecording());
    rig.key(START, true);
    CHECK(!rig.project().playing && !session.midiRecording());
    rig.key(START, false);
    rig.frames(1);
    CHECK(!rig.project().playing);
    // L3 from stopped: RECORD for this take, and the song plays, on its press.
    rig.key(L3, true);
    CHECK(rig.project().playing && session.midiRecording() && session.takeOnly());
    rig.frames(40); // held on: once only
    rig.key(L3, false);
    rig.frames(2);
    CHECK(rig.project().playing && session.midiRecording());
    // L3 while playing: disarms, and the song plays on; again: armed, playing on.
    rig.tap(L3);
    CHECK(rig.project().playing && !session.midiRecording());
    rig.tap(L3);
    CHECK(rig.project().playing && session.midiRecording());
    rig.frames(40); // (past the take's first steps)
    // Armed by L3, the pads write: a hit on lane 1 while playing.
    int before = 0, after = 0;
    for (int s = 0; s < kSteps; ++s) before += rig.drums().level[0][s] > 0.f ? 1 : 0;
    rig.tap(Y);
    rig.frames(10); // (written on the nearest step: in a step's second half, once the next begins)
    for (int s = 0; s < kSteps; ++s) after += rig.drums().level[0][s] > 0.f ? 1 : 0;
    CHECK(after == before + 1);
    rig.tap(START); // (stop)
    CHECK(!rig.project().playing);
    // SELECT + START is never this screen's: nothing plays, nothing is armed.
    session.setMidiRecording(false);
    rig.key(SELECT, true);
    rig.key(START, true);
    rig.frames(40);
    rig.key(START, false);
    rig.key(SELECT, false);
    rig.frames(2);
    CHECK(!session.midiRecording() && !rig.project().playing);
    // The hints name L3, and they fit (ui::gHintsOver), stopped and playing, a drum track and a synth's, at XL too.
    for (int size : {static_cast<int>(kTextLarge), static_cast<int>(kTextXl)}) {
        Canvas canvas;
        if (!canvas.ok) return;
        CHECK(canvas.fonts->load(canvas.r, loadFontFile(), size));
        for (TrackKind kind : {TrackKind::Drums, TrackKind::Phazed}) {
            Rig shown(kind);
            shown.app.session().view = View::Pads;
            shown.frames(1);
            for (int playing = 0; playing < 2; ++playing) {
                if (playing) shown.tap(START);
                DrawLog log;
                gDrawLog = &log;
                shown.app.draw(canvas.r, *canvas.fonts);
                gDrawLog = nullptr;
                bool l3 = false, hold = false;
                for (const DrawLog::Text& t : log.texts) l3 = l3 || t.words == "L3", hold = hold || t.words.find("hold") != std::string::npos;
                CHECK(l3 && !hold && ui::gHintsOver == 0.f);
            }
        }
    }
}

// L3 records wherever what is played is written: the drum grid and the piano roll do as PADS does (each plays as
// its own START does, the scene's loop). An empty track (nothing to write into) and the screens with nothing to
// record (SONG, FX, MOD, SET, a synth with no recording) do nothing with it: no MASTER, no tab turned.
void testL3RecordsOnTheGrids() {
    for (int roll = 0; roll < 2; ++roll) {
        Rig rig(roll ? TrackKind::Phazed : TrackKind::Drums);
        Session& session = rig.session();
        CHECK(session.view == View::Pattern && !rig.project().playing);
        rig.tap(L3);
        CHECK(session.view == View::Pattern && rig.project().playing && rig.project().playLoop && session.midiRecording() && session.takeOnly());
        rig.tap(L3);
        CHECK(rig.project().playing && !session.midiRecording());
        rig.tap(L3);
        CHECK(rig.project().playing && session.midiRecording());
        rig.frames(40);
        // Armed by L3, X on empty writes.
        if (roll) {
            const int was = rig.notes().used();
            rig.tap(X);
            rig.frames(10);
            CHECK(rig.notes().used() == was + 1);
        } else {
            int before = 0, after = 0;
            for (int s = 0; s < kSteps; ++s) before += rig.drums().level[0][s] > 0.f ? 1 : 0;
            rig.grid().moveCursorTo(0, 0);
            rig.tap(X);
            rig.frames(10);
            for (int s = 0; s < kSteps; ++s) after += rig.drums().level[0][s] > 0.f ? 1 : 0;
            CHECK(after == before + 1);
        }
        rig.tap(START);
        CHECK(!rig.project().playing && session.midiRecording() && !session.takeOnly()); // (armed while playing: it stays, as SET's)
        session.setMidiRecording(false);
        // A take from stopped is L3's: RECORD off again at the stop.
        rig.tap(L3);
        CHECK(rig.project().playing && session.takeOnly());
        rig.tap(START);
        CHECK(!rig.project().playing && !session.midiRecording());
    }
    // Nothing to record: nothing happens.
    Rig rig(TrackKind::Phazed);
    Session& session = rig.session();
    const auto nothing = [&](View view, int track) {
        rig.project().track = track;
        session.view = view;
        rig.frames(2);
        rig.tap(L3);
        rig.frames(2);
        const bool still = session.view == view && !rig.project().playing && !session.midiRecording() && !session.recordingNow();
        if (!still) std::printf("    L3 did something on view %d, track %d\n", static_cast<int>(view), track);
        return still;
    };
    CHECK(nothing(View::Song, 1));
    CHECK(nothing(View::Effects, 1));
    CHECK(nothing(View::Mods, 1));
    CHECK(nothing(View::Settings, 1));
    CHECK(nothing(View::Device, 1)); // (PHAZED: no recording)
    // A track with no instrument, on PADS and its PATTERN tab: nothing to write into.
    Rig empty(TrackKind::Drums);
    empty.project().tracks[1].kind = TrackKind::None; // (as a track is before an instrument is put on it)
    for (View view : {View::Pads, View::Pattern}) {
        empty.session().view = view;
        empty.frames(2);
        empty.tap(L3);
        CHECK(empty.session().view == view && !empty.project().playing && !empty.session().midiRecording());
    }
}

// The RECORD line (owner, 2026-12-02): where the pads write, BAR n/m, while the song plays (not stopped), clear of
// the head line; each pad's button as a chip; a chord's notes joined by dashes.
void testPadsRecordLine() {
    Rig rig(TrackKind::Drums);
    rig.app.session().view = View::Pads;
    rig.project().tracks[1].bars[rig.project().scene] = 2;
    rig.arm();
    Canvas canvas;
    if (!canvas.ok) return;
    const auto texts = [&]() {
        DrawLog log;
        gDrawLog = &log;
        rig.app.draw(canvas.r, *canvas.fonts);
        gDrawLog = nullptr;
        std::vector<std::string> out;
        for (const DrawLog::Text& t : log.texts) out.push_back(t.words);
        return out;
    };
    const auto has = [](const std::vector<std::string>& all, const std::string& w) { return std::find(all.begin(), all.end(), w) != all.end(); };
    std::vector<std::string> now = texts();
    CHECK(has(now, "RECORD") && !has(now, "BAR 1/2") && has(now, "B") && has(now, "LEFT"));
    rig.play();
    rig.frames(2);
    now = texts();
    CHECK(has(now, "BAR 1/2"));
    // A synth's chord pads: the notes joined by dashes.
    Rig synth(TrackKind::Phazed);
    synth.app.session().view = View::Pads;
    synth.project().tracks[1].padPlay = kPadChords;
    synth.frames(1);
    DrawLog log;
    gDrawLog = &log;
    synth.app.draw(canvas.r, *canvas.fonts);
    gDrawLog = nullptr;
    bool dashed = false;
    for (const DrawLog::Text& t : log.texts) dashed = dashed || t.words == "C-E-G";
    CHECK(dashed);
}

// A TAKE is one step of undo (owner, 2026-12-02: "a quick undo recording button on the PADS page"): hits far apart
// in one take (pauses longer than a burst's 0.7 s) all go with one SEL + B, and the line says so once it stops.
void testPadsTakeUndoesWhole() {
    Rig rig(TrackKind::Drums);
    rig.app.session().view = View::Pads;
    rig.frames(60);
    rig.arm();
    rig.play();
    rig.frames(3);
    const auto hits = [&]() {
        int n = 0;
        for (int lane = 0; lane < kDrumLanes; ++lane)
            for (int s = 0; s < kSteps; ++s) n += rig.drums().level[lane][s] > 0.f ? 1 : 0;
        return n;
    };
    const int before = hits();
    rig.tap(B);
    rig.frames(70); // more than a burst's 0.7 s: without the take these would be two steps
    rig.tap(A);
    rig.frames(70);
    CHECK(hits() == before + 2 && !rig.session().takeToUndo());
    rig.tap(START); // stop: the take ends
    rig.frames(2);
    CHECK(!rig.project().playing && rig.session().takeToUndo());
    Canvas canvas;
    if (canvas.ok) {
        DrawLog log;
        gDrawLog = &log;
        rig.app.draw(canvas.r, *canvas.fonts);
        gDrawLog = nullptr;
        bool said = false;
        for (const DrawLog::Text& t : log.texts) said = said || t.words == "SEL+B: UNDO TAKE";
        CHECK(said);
    }
    rig.undo();
    CHECK(hits() == before && !rig.session().takeToUndo());
    // A take that wrote nothing offers nothing.
    rig.play();
    rig.frames(30);
    rig.tap(START);
    rig.frames(2);
    CHECK(!rig.session().takeToUndo());
}

// ON THE NEAREST STEP (owner, 2026-12-02: "not start on the one for the next measure"): a hit in a step's first half
// is written on it at once; in its second half, on the next step, once that step has begun (not before: the engine
// would play it again on the way). A hit just before the bar's end lands on step 1 of the next bar.
void testPadsNearestStep() {
    Rig rig(TrackKind::Drums);
    rig.app.session().view = View::Pads;
    rig.arm();
    rig.play();
    const auto waitFor = [&](int step, bool secondHalf) {
        for (int i = 0; i < 2000; ++i) {
            rig.frames(1);
            const float part = rig.engine->playPart();
            if (rig.project().playStep == step && (secondHalf ? part > 0.6f : part < 0.4f)) return true;
        }
        return false;
    };
    const auto lane0 = [&]() {
        std::vector<int> at;
        for (int s = 0; s < kSteps; ++s) if (rig.drums().level[0][s] > 0.f) at.push_back(s);
        return at;
    };
    for (int s = 0; s < kSteps; ++s) rig.drums().level[0][s] = 0.f;
    // Early in step 5: on step 5, at once.
    CHECK(waitFor(5, false));
    rig.key(Y, true);
    rig.key(Y, false);
    CHECK(lane0() == std::vector<int>({5}));
    // Late in step 15, the bar's last: not on 15, and on step 1 (0) of the next bar once it begins.
    CHECK(waitFor(15, true));
    rig.key(Y, true);
    rig.key(Y, false);
    CHECK(lane0() == std::vector<int>({5})); // (its step has not begun yet)
    for (int i = 0; i < 20 && rig.project().playStep == 15; ++i) rig.frames(1);
    rig.frames(1);
    CHECK(lane0() == std::vector<int>({0, 5}));
    // A synth's key late in a step: its note on the next step, a step long when let go before it began.
    Rig synth(TrackKind::Phazed);
    synth.arm();
    synth.play();
    for (int i = 0; i < 2000; ++i) {
        synth.frames(1);
        if (synth.project().playStep == 7 && synth.engine->playPart() > 0.6f) break;
    }
    synth.session().padNoteOn(60, 0.8f);
    synth.session().padNoteOff(60);
    CHECK(findNote(synth.notes(), 60) < 0);
    for (int i = 0; i < 20 && synth.project().playStep == 7; ++i) synth.frames(1);
    synth.frames(1);
    const int at = findNote(synth.notes(), 60);
    CHECK(at >= 0 && synth.notes().notes[at].step == 8 && synth.notes().notes[at].length == 1.f);
}

// L3 from stopped with COUNT IN on: RECORD first, so the song is counted in (a bar of clicks before it plays).
void testPadsL3CountsIn() {
    Rig rig(TrackKind::Drums);
    rig.app.session().view = View::Pads;
    rig.session().setCountIn(1);
    rig.frames(1);
    rig.tap(L3);
    CHECK(rig.session().midiRecording() && rig.session().takeOnly() && rig.project().playing && rig.engine->countingIn() > 0);
    // START stops it, and the take ends: RECORD goes off, so the next START only listens (no count).
    rig.tap(START);
    CHECK(!rig.project().playing && !rig.session().midiRecording() && !rig.session().takeOnly());
    rig.tap(START);
    CHECK(rig.project().playing && rig.engine->countingIn() == 0 && rig.engine->playStep() >= 0);
    rig.tap(START);
    // RECORD turned on by hand (SET) stays on through L3's stop, and counts in each time.
    rig.session().setMidiRecording(true);
    rig.tap(L3);
    CHECK(rig.project().playing && !rig.session().takeOnly() && rig.engine->countingIn() > 0);
    rig.tap(START);
    CHECK(!rig.project().playing && rig.session().midiRecording());
    // START from stopped with RECORD off: no count, it plays.
    Rig plain(TrackKind::Drums);
    plain.app.session().view = View::Pads;
    plain.session().setCountIn(2);
    plain.frames(1);
    plain.tap(START);
    CHECK(plain.project().playing && plain.engine->countingIn() == 0);
}

int main() {
    testPadWritesNote();
    testPadHoldLengthens();
    testPadSilent();
    testPadOnNoteListens();
    testPadUndo();
    testPadStaleHold();
    testPadDrums();
    testPadDrumSilent();
    testPadsGoRoundTheSameWay();
    testControllerPadsDrums();
    testControllerPadsMelodic();
    testControllerPadsScale();
    testControllerPadsTrack();
    testControllerPadsFrozen();
    testControllerPadsSilent();
    testControllerPadsReleaseHidden();
    testControllerPadsHintsFit();
    testPadsDrawsAWholeScreen();
    testPadSymbols();
    testPadPlayNotes();
    testPadPlayChords();
    testPadPlayChordNotes();
    testPadsOddVoicings();
    testPadPlayOctaves();
    testPadPlayHeadLine();
    testPadsStickSteps();
    testPadsChordRecords();
    testPadsFollowThePack();
    testPadsSharedKeys();
    testPadsDrumsUnaffected();
    testPadsHeadFitsAtXl();
    testPadPlaySongFile();
    testPadsModeIsNotUndone();
    testPadsL3Records();
    testPadsStickGuardsL3();
    testL3RecordsOnTheGrids();
    testPadsRecordLine();
    testPadsTakeUndoesWhole();
    testPadsNearestStep();
    testPadsL3CountsIn();
    if (failures == 0) std::printf("pad: all passed\n");
    return failures == 0 ? 0 : 1;
}
