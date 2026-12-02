#include <algorithm>
// Tests for the pads: X on the piano roll and the drum grid as live input, and the
// PADS tab's eight. While recording (SET: RECORD ON, or START held on PADS) and playing,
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

// The PADS tab on drums: each button its lane, heard and (armed, playing) written.
void testControllerPadsDrums() {
    Rig rig(TrackKind::Drums);
    rig.app.session().view = View::Pads;
    rig.arm();
    rig.play();
    rig.frames(3);
    const SDL_Keycode keys[PadsScreen::kPads] = {B, Y, A, X, UP, RIGHT, DOWN, LEFT};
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
    rig.key(B, true);
    std::vector<float> out(2 * 4000);
    rig.engine->render(out.data(), 4000);
    float peak = 0.f;
    for (float s : out) peak = std::fmax(peak, std::fabs(s));
    CHECK(peak > 0.1f);
    rig.key(B, false);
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
    rig.tap(B);
    int slot = findNote(rig.notes(), 60);
    CHECK(slot >= 0); // chromatic default: C4
    if (slot >= 0) CHECK(rig.notes().notes[slot].length == 1.f);
    rig.tap(Y);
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
    rig.tap(B);
    CHECK(findNote(rig.notes(), 60) >= 0); // C
    rig.tap(Y);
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
    rig.tap(B);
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
        rig.tap(B);
        bool hit = false;
        for (int step = 0; step < kSteps; ++step) hit = hit || rig.drums().level[0][step] > 0.f;
        CHECK(!hit);
    }
    {
        Rig rig(TrackKind::Phazed); // armed but stopped: nothing written
        rig.app.session().view = View::Pads;
        rig.arm();
        rig.frames(3);
        rig.tap(B);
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
    rig.key(B, true);
    rig.frames(1);
    CHECK(rig.app.pads().heldCount() == 1);
    rig.app.session().view = View::Song;
    rig.key(B, false);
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

// ---- PLAY modes (pad_play.hpp; owner, 2026-12-01) ----------------------------------------------------------

namespace {

PadSetup setupOf(int key, int kind, int play, int octave = kPadOctaveAsBuilt, int chord = -1, bool seventh = false) {
    PadSetup s;
    s.key = key, s.kind = kind, s.play = play, s.octave = octave, s.chord = chord, s.seventh = seventh;
    return s;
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

// CHORDS and CHORDS 7: a chord on each degree, closed, root position, the tonic in the octave; pad 8 is I up.
void testPadPlayChords() {
    eightAre(setupOf(0, kScaleMajor, kPadChords), {{{60, 64, 67}, "C"}, {{62, 65, 69}, "Dm"}, {{64, 67, 71}, "Em"}, {{65, 69, 72}, "F"},
                                                  {{67, 71, 74}, "G"}, {{69, 72, 76}, "Am"}, {{71, 74, 77}, "Bdim"}, {{72, 76, 79}, "C"}});
    eightAre(setupOf(0, kScaleMajor, kPadChords7), {{{60, 64, 67, 71}, "Cmaj7"}, {{62, 65, 69, 72}, "Dm7"}, {{64, 67, 71, 74}, "Em7"}, {{65, 69, 72, 76}, "Fmaj7"},
                                                   {{67, 71, 74, 77}, "G7"}, {{69, 72, 76, 79}, "Am7"}, {{71, 74, 77, 81}, "Bm7b5"}, {{72, 76, 79, 83}, "Cmaj7"}});
    // A minor: the tonic A4.
    eightAre(setupOf(9, kScaleMinor, kPadChords), {{{69, 72, 76}, "Am"}, {{71, 74, 77}, "Bdim"}, {{72, 76, 79}, "C"}, {{74, 77, 81}, "Dm"},
                                                  {{76, 79, 83}, "Em"}, {{77, 81, 84}, "F"}, {{79, 83, 86}, "G"}, {{81, 84, 88}, "Am"}});
    // Harmonic minor: the augmented III, the major V, the diminished seventh (spelled as SET spells keys: Ab).
    eightAre(setupOf(9, kScaleHarmonicMinor, kPadChords7), {{{69, 72, 76, 80}, "AmMaj7"}, {{71, 74, 77, 81}, "Bm7b5"}, {{72, 76, 80, 83}, "Cmaj7#5"}, {{74, 77, 81, 84}, "Dm7"},
                                                           {{76, 80, 83, 86}, "E7"}, {{77, 81, 84, 88}, "Fmaj7"}, {{80, 83, 86, 89}, "Abdim7"}, {{81, 84, 88, 92}, "AmMaj7"}});
    CHECK(plays(padSound(setupOf(9, kScaleHarmonicMinor, kPadChords), 2), {72, 76, 80}, "Caug"));
    // DORIAN on D: its own degrees.
    CHECK(plays(padSound(setupOf(2, kScaleDorian, kPadChords), 0), {62, 65, 69}, "Dm"));
    CHECK(plays(padSound(setupOf(2, kScaleDorian, kPadChords), 3), {67, 71, 74}, "G"));
    // SCALE off: the KEY as a major key (Eb).
    eightAre(setupOf(3, kScaleOff, kPadChords), {{{63, 67, 70}, "Eb"}, {{65, 68, 72}, "Fm"}, {{67, 70, 74}, "Gm"}, {{68, 72, 75}, "Ab"},
                                                {{70, 74, 77}, "Bb"}, {{72, 75, 79}, "Cm"}, {{74, 77, 80}, "Ddim"}, {{75, 79, 82}, "Eb"}});
    // The scales of five and six: MAJOR PENT in MAJOR, MINOR PENT and BLUES in MINOR.
    CHECK(padChordScale(kScaleOff) == kScaleMajor && padChordScale(kScaleMajorPent) == kScaleMajor);
    CHECK(padChordScale(kScaleMinorPent) == kScaleMinor && padChordScale(kScaleBlues) == kScaleMinor);
    CHECK(padChordScale(kScaleLocrian) == kScaleLocrian && padChordScale(kScaleHarmonicMinor) == kScaleHarmonicMinor);
    CHECK(plays(padSound(setupOf(9, kScaleBlues, kPadChords), 2), {72, 76, 79}, "C"));
    CHECK(plays(padSound(setupOf(7, kScaleMajorPent, kPadChords), 1), {69, 72, 76}, "Am"));
    CHECK(plays(padSound(setupOf(0, kScaleMajor, kPadChords, 2), 4), {43, 47, 50}, "G")); // OCT 2
    CHECK(padChord(0, kScaleMajor, 8, false, 4).count == 0 && padChord(0, kScaleMajor, -1, false, 4).count == 0);
}

// CHORD NOTES: the chord last played in CHORDS up the pads (root, 3rd, 5th, 7th, then the next octave); I before any.
void testPadPlayChordNotes() {
    eightAre(setupOf(0, kScaleMajor, kPadChordNotes), {{{60}, "C4"}, {{64}, "E4"}, {{67}, "G4"}, {{72}, "C5"}, {{76}, "E5"}, {{79}, "G5"}, {{84}, "C6"}, {{88}, "E6"}});
    eightAre(setupOf(0, kScaleMajor, kPadChordNotes, 4, 5), {{{69}, "A4"}, {{72}, "C5"}, {{76}, "E5"}, {{81}, "A5"}, {{84}, "C6"}, {{88}, "E6"}, {{93}, "A6"}, {{96}, "C7"}});
    eightAre(setupOf(0, kScaleMajor, kPadChordNotes, 3, 4, true), {{{55}, "G3"}, {{59}, "B3"}, {{62}, "D4"}, {{65}, "F4"}, {{67}, "G4"}, {{71}, "B4"}, {{74}, "D5"}, {{77}, "F5"}});
    const char* roles[8] = {"ROOT", "3RD", "5TH", "7TH", "ROOT", "3RD", "5TH", "7TH"};
    for (int pad = 0; pad < 8; ++pad) CHECK(std::string(padSound(setupOf(0, kScaleMajor, kPadChordNotes, 3, 4, true), pad).role) == roles[pad]);
    CHECK(std::string(padSound(setupOf(0, kScaleMajor, kPadChordNotes), 3).role) == "ROOT"); // a triad: the 4th pad is the root again
    // The chord follows the key: the same degree in A minor is F.
    CHECK(plays(padSound(setupOf(9, kScaleMinor, kPadChordNotes, 4, 5), 0), {65}, "F4"));
    CHECK(std::string(padChord(9, kScaleMinor, 5, false, 4).name) == "F");
    // A root that lands on the next octave's C (V of F major) starts in the octave chosen: C4, not C5.
    CHECK(plays(padSound(setupOf(5, kScaleMajor, kPadChordNotes, 4, 4), 0), {60}, "C4"));
}

// The octave: from OCT 0 up to the highest where every pad's every key is on the roll (C0..C8), whatever the mode,
// key and scale. One kept past it (another mode, another key) plays at the highest.
void testPadPlayOctaves() {
    CHECK(padOctaveMost(setupOf(0, kScaleOff, kPadNotes)) == 7);         // 96..103; at 8, 108..115
    CHECK(padOctaveMost(setupOf(0, kScaleMajor, kPadNotes)) == 7);       // 96..108: its last on C8 itself
    CHECK(padOctaveMost(setupOf(0, kScaleMajor, kPadChords7)) == 6);     // 84..107
    CHECK(padOctaveMost(setupOf(11, kScaleMajor, kPadChords7)) == 5);    // B: higher keys come down sooner
    for (int key : {0, 4, 9, 11})
        for (int kind : {kScaleOff, kScaleMajor, kScaleMinor, kScaleMinorPent, kScaleBlues, kScaleHarmonicMinor})
            for (int play = 0; play < kPadPlays; ++play)
                for (int seventh = 0; seventh < 2; ++seventh) {
                    PadSetup s = setupOf(key, kind, play, 0, 6, seventh != 0);
                    const int most = padOctaveMost(s);
                    CHECK(most >= 4); // room to move: OCT 4, as built, always fits (CHORD NOTES' triad spans 28 keys)
                    if (most < 4) std::printf("    key %d scale %d play %d seventh %d: OCT %d at most\n", key, kind, play, seventh, most);
                    for (int octave = kPadOctaveLowest; octave <= kPadOctaveHighest; ++octave) {
                        s.octave = octave;
                        bool fits = true;
                        for (int pad = 0; pad < 8; ++pad) {
                            const PadSound sound = padSound(s, pad);
                            fits = fits && sound.count > 0;
                            for (int k = 0; k < sound.count; ++k) fits = fits && sound.pitches[k] >= kRollLowest && sound.pitches[k] <= kRollHighest;
                        }
                        CHECK(fits);
                        CHECK(padOctave(s) == (octave > most ? most : octave));
                    }
                }
    PadSetup low = setupOf(0, kScaleOff, kPadNotes, -3);
    CHECK(padOctave(low) == kPadOctaveLowest);
    CHECK(plays(padSound(setupOf(0, kScaleOff, kPadNotes, 0), 0), {12}, "C0"));
    CHECK(plays(padSound(setupOf(0, kScaleMajor, kPadNotes, 9), 7), {108}, "C8")); // kept at 9: played at 7
}

// The head line: the mode, the key (the chord, in CHORD NOTES) and the octave heard.
void testPadPlayHeadLine() {
    const auto head = [](const PadSetup& s) {
        char text[64];
        padHeadLine(s, text, sizeof text);
        return std::string(text);
    };
    CHECK(head(setupOf(0, kScaleOff, kPadNotes)) == "NOTES - CHROMATIC - OCT 4");
    CHECK(head(setupOf(0, kScaleMajor, kPadNotes, 3)) == "NOTES - C MAJOR - OCT 3");
    CHECK(head(setupOf(0, kScaleMajor, kPadChords)) == "CHORDS - C MAJOR - OCT 4");
    CHECK(head(setupOf(9, kScaleHarmonicMinor, kPadChords7)) == "CHORDS 7 - A HARMONIC MINOR - OCT 4");
    CHECK(head(setupOf(3, kScaleOff, kPadChords)) == "CHORDS - Eb MAJOR (SCALE OFF) - OCT 4");
    CHECK(head(setupOf(9, kScaleMinorPent, kPadChords)) == "CHORDS - A MINOR - OCT 4");
    CHECK(head(setupOf(0, kScaleMajor, kPadChordNotes)) == "CHORD NOTES - C - OCT 4");
    CHECK(head(setupOf(0, kScaleMajor, kPadChordNotes, 3, 5, true)) == "CHORD NOTES - Am7 - OCT 3");
    CHECK(head(setupOf(0, kScaleMajor, kPadChords7, 8)) == "CHORDS 7 - C MAJOR - OCT 6"); // the octave heard
    CHECK(head(setupOf(0, kScaleMajor, 9)) == "NOTES - C MAJOR - OCT 4");                   // a later program's mode
    CHECK(std::string(padPlayName(kPadChordNotes)) == "CHORD NOTES" && std::string(padPlayName(-1)) == "NOTES");
    CHECK(padPlayOf(kPadPlays) == kPadNotes && padPlayOf(kPadChordNotes) == kPadChordNotes && padPlayOf(-1) == kPadNotes);
    CHECK(std::string(padPlayName(kPadPlays)) == "NOTES");
}

// The stick on PADS: LEFT / RIGHT the mode, UP / DOWN the octave, once a push however long it is held, stopping at the
// ends. A push already made when the tab comes up is no click. On drums it does nothing.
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
    CHECK(t.padPlay == kPadChords);
    push(STICK_RIGHT, 1);
    CHECK(t.padPlay == kPadChords7);
    push(STICK_RIGHT, 1);
    CHECK(t.padPlay == kPadChordNotes);
    push(STICK_RIGHT, 1); // the end: it stops
    CHECK(t.padPlay == kPadChordNotes);
    push(STICK_LEFT, 30);
    CHECK(t.padPlay == kPadChords7);
    push(STICK_LEFT, 1);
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
    // A mode where that is too high: the octave heard is the one kept.
    push(STICK_RIGHT, 1);
    push(STICK_RIGHT, 1);
    CHECK(t.padPlay == kPadChords7 && t.padOctave == 6);
    // Pushed on another tab and still pushed when PADS comes up: no click until it has been back to the middle.
    rig.app.session().view = View::Song;
    rig.frames(2);
    rig.key(STICK_LEFT, true);
    rig.frames(2);
    rig.app.session().view = View::Pads;
    rig.frames(10);
    CHECK(t.padPlay == kPadChords7);
    rig.key(STICK_LEFT, false);
    rig.frames(1);
    push(STICK_LEFT, 1);
    CHECK(t.padPlay == kPadChords);
    // A sideways push that drifts up is the mode alone.
    rig.key(STICK_RIGHT, true);
    rig.key(STICK_UP, true);
    rig.frames(3);
    rig.key(STICK_UP, false);
    rig.key(STICK_RIGHT, false);
    rig.frames(1);
    CHECK(t.padPlay == kPadChords7 && t.padOctave == 6);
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
// the one CHORD NOTES then spreads. CHORDS 7 remembers the seventh.
void testPadsChordRecords() {
    Rig rig(TrackKind::Phazed);
    rig.session().setScale(0, kScaleMajor);
    rig.app.session().view = View::Pads;
    rig.project().tracks[1].padPlay = kPadChords;
    rig.arm();
    rig.play();
    rig.frames(3);
    rig.tap(RIGHT); // pad 6: Am
    const int a = findNote(rig.notes(), 69), c = findNote(rig.notes(), 72), e = findNote(rig.notes(), 76);
    CHECK(a >= 0 && c >= 0 && e >= 0);
    CHECK(rig.notes().used() == 3);
    if (a >= 0 && c >= 0 && e >= 0) {
        CHECK(rig.notes().notes[a].step == rig.notes().notes[c].step && rig.notes().notes[c].step == rig.notes().notes[e].step);
        for (int slot : {a, c, e}) CHECK(rig.notes().notes[slot].length == 1.f && rig.notes().notes[slot].velocity == kPlacedLevel);
    }
    for (int i = 0; i < kMaxChords; ++i) CHECK(rig.notes().chords[i].velocity == 0.f); // loose notes, not a chord event
    CHECK(rig.project().tracks[1].padChord == 5 && rig.project().tracks[1].padSeventh == 0);
    rig.project().tracks[1].padPlay = kPadChordNotes;
    CHECK(rig.app.pads().padPitch(0) == 69 && rig.app.pads().padPitch(1) == 72 && rig.app.pads().padPitch(3) == 81);
    rig.project().tracks[1].padPlay = kPadChords7;
    rig.tap(DOWN); // pad 7: Bm7b5
    CHECK(rig.project().tracks[1].padChord == 6 && rig.project().tracks[1].padSeventh == 1);
    rig.tap(LEFT); // pad 8: I up: the chord is I
    CHECK(rig.project().tracks[1].padChord == 0);
    rig.project().tracks[1].padPlay = kPadChordNotes;
    CHECK(rig.app.pads().padPitch(3) == 71); // Cmaj7's 7th
    // NOTES and CHORD NOTES pads leave the chord as it is.
    rig.tap(B);
    CHECK(rig.project().tracks[1].padChord == 0 && rig.project().tracks[1].padSeventh == 1);
    CHECK(rig.app.pads().heldCount() == 0);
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
    rig.key(B, true); // C: 60 64 67
    rig.key(A, true); // Em: 64 67 71
    rig.frames(1);
    CHECK(rig.app.pads().heldCount() == 2);
    CHECK(rig.notes().used() == 4); // 60 64 67 71: the shared two once
    for (int i = 0; i < 500 && rig.project().playStep < start + 2 && rig.project().playStep >= start; ++i) rig.frames(1);
    rig.key(B, false);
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
    // The second pad pressed a step later: its shared keys are already sounding and written, so nothing is struck or
    // written again (a second key-on would leave a voice the one key-off cannot end).
    rig.key(B, true);
    rig.frames(1);
    const int at = rig.project().playStep;
    for (int i = 0; i < 500 && rig.project().playStep == at; ++i) rig.frames(1);
    const int before = rig.notes().used();
    rig.key(A, true);
    rig.frames(1);
    CHECK(rig.notes().used() == before + 1); // Em's B alone: its E and G are C's, still held
    rig.key(B, false);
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
    rig.tap(Y);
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
        struct Case { int key, kind, play, chord; bool seventh; };
        const Case cases[] = {{0, kScaleOff, kPadNotes, -1, false}, {0, kScaleMajor, kPadChords, -1, false}, {9, kScaleHarmonicMinor, kPadChords7, -1, false},
                              {3, kScaleOff, kPadChords, -1, false}, {9, kScaleHarmonicMinor, kPadChords7, 2, true}, {1, kScaleHarmonicMinor, kPadChordNotes, 6, true},
                              {6, kScaleHarmonicMinor, kPadChords7, -1, false}};
        for (const Case& k : cases) {
            Rig rig(TrackKind::Phazed);
            rig.session().setScale(k.key, k.kind);
            TrackData& t = rig.project().tracks[1];
            t.padPlay = static_cast<std::uint8_t>(k.play), t.padChord = static_cast<std::int8_t>(k.chord), t.padSeventh = k.seventh;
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

// Kept with the song: `padplay MODE OCTAVE CHORD SEVENTH`, left out at a new track's; an old song opens in NOTES at
// OCT 4; numbers held to their limits; a drum track's never read. A KEY with SCALE off is kept too (`scale 3 0`).
void testPadPlaySongFile() {
    std::unique_ptr<Project> p(new Project);
    CHECK(parseSong("apotheca-song 1\ntrack drums\nscene 1\ntrack phazed\nscene 1\n", *p));
    CHECK(p->tracks[1].padPlay == kPadNotes && p->tracks[1].padOctave == kPadOctaveAsBuilt && p->tracks[1].padChord == -1 && p->tracks[1].padSeventh == 0);
    CHECK(songText(*p).find("padplay") == std::string::npos);
    p->tracks[1].padPlay = kPadChordNotes, p->tracks[1].padOctave = 3, p->tracks[1].padChord = 5, p->tracks[1].padSeventh = 1;
    const std::string text = songText(*p);
    CHECK(text.find("padplay 3 3 5 1\n") != std::string::npos);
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
        if (field == 3) t.padSeventh = 1;
        std::unique_ptr<Project> back(new Project);
        CHECK(parseSong(songText(*one), *back));
        CHECK(back->tracks[0].sameFields(t));
    }
    // Held to their limits; a mode nobody knows is NOTES; a short line keeps the rest a new track's; drums never.
    CHECK(parseSong("apotheca-song 1\ntrack phazed\npadplay 9 99 40 7\ntrack fm6\npadplay 2\ntrack drums\npadplay 1 3 2 1\ntrack phazed\npadplay -5 -9 -9 -1\n", *q));
    CHECK(q->tracks[0].padPlay == kPadNotes && q->tracks[0].padOctave == kPadOctaveHighest && q->tracks[0].padChord == 6 && q->tracks[0].padSeventh == 1);
    CHECK(q->tracks[1].padPlay == kPadChords7 && q->tracks[1].padOctave == kPadOctaveAsBuilt && q->tracks[1].padChord == -1 && q->tracks[1].padSeventh == 0);
    CHECK(q->tracks[2].padPlay == kPadNotes && q->tracks[2].padOctave == kPadOctaveAsBuilt && q->tracks[2].padChord == -1);
    CHECK(q->tracks[3].padPlay == kPadNotes && q->tracks[3].padOctave == kPadOctaveLowest && q->tracks[3].padChord == -1 && q->tracks[3].padSeventh == 0);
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

// START on PADS (owner, 2026-12-01): a tap plays and stops as ever; held half a second it turns RECORD on or off.
// From stopped the press plays at once, so holding on is "play and record"; while playing a hold arms or disarms
// without stopping (the stop waits for a short let-go). Frames are 16 ms: 31 of them is 496 ms, 32 is 512.
void testPadsStartHoldRecords() {
    Rig rig(TrackKind::Drums);
    rig.app.session().view = View::Pads;
    rig.frames(1);
    Session& session = rig.session();
    CHECK(!session.midiRecording() && !rig.project().playing);
    // A tap: plays, nothing armed. Another: stops.
    rig.tap(START);
    CHECK(rig.project().playing && !session.midiRecording());
    rig.tap(START);
    CHECK(!rig.project().playing && !session.midiRecording());
    // Held from stopped (owner, 2026-12-02: it "starts then stops, then takes another start to count in"): nothing
    // plays on the press; at half a second RECORD goes on and THEN the song plays, so COUNT IN counts it in.
    rig.key(START, true);
    rig.frames(1);
    CHECK(!rig.project().playing && !session.midiRecording());
    rig.frames(15);
    CHECK(!rig.project().playing && !session.midiRecording() && rig.app.pads().recordHoldPart() > 0.4f && rig.app.pads().recordHoldPart() < 0.6f);
    rig.frames(15);
    CHECK(!rig.project().playing && !session.midiRecording()); // (496 ms)
    rig.frames(2);
    CHECK(rig.project().playing && session.midiRecording() && rig.app.pads().recordHoldPart() == 0.f);
    rig.frames(40); // held on: once only
    CHECK(session.midiRecording());
    rig.key(START, false);
    rig.frames(2);
    CHECK(rig.project().playing && session.midiRecording()); // let go after the hold: still playing
    // Held while playing: disarms, and the song plays on.
    rig.key(START, true);
    rig.frames(34);
    CHECK(rig.project().playing && !session.midiRecording());
    rig.key(START, false);
    rig.frames(2);
    CHECK(rig.project().playing && !session.midiRecording());
    // A short press while playing stops on the let-go, not on the press.
    rig.key(START, true);
    rig.frames(3);
    CHECK(rig.project().playing);
    rig.key(START, false);
    rig.frames(1);
    CHECK(!rig.project().playing && !session.midiRecording());
    // Armed by the hold, the pads write: a hit on lane 1 while playing.
    rig.key(START, true);
    rig.frames(34);
    rig.key(START, false);
    rig.frames(2);
    CHECK(rig.project().playing && session.midiRecording());
    rig.frames(40); // (past the take's first steps)
    int before = 0, after = 0;
    for (int s = 0; s < kSteps; ++s) before += rig.drums().level[0][s] > 0.f ? 1 : 0;
    rig.tap(B);
    rig.frames(10); // (written on the nearest step: in a step's second half, once the next begins)
    for (int s = 0; s < kSteps; ++s) after += rig.drums().level[0][s] > 0.f ? 1 : 0;
    CHECK(after == before + 1);
    // SELECT + START is never this screen's.
    rig.tap(START); // (stop)
    rig.key(SELECT, true);
    rig.key(START, true);
    rig.frames(40);
    rig.key(START, false);
    rig.key(SELECT, false);
    rig.frames(2);
    CHECK(!session.midiRecording() && !rig.project().playing); // (untouched: the take ended at its stop, and SEL + START did not start one)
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
    rig.key(B, true);
    rig.key(B, false);
    CHECK(lane0() == std::vector<int>({5}));
    // Late in step 15, the bar's last: not on 15, and on step 1 (0) of the next bar once it begins.
    CHECK(waitFor(15, true));
    rig.key(B, true);
    rig.key(B, false);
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

// Held from stopped with COUNT IN on: RECORD first, so the song is counted in (a bar of clicks before it plays).
void testPadsHoldCountsIn() {
    Rig rig(TrackKind::Drums);
    rig.app.session().view = View::Pads;
    rig.session().setCountIn(1);
    rig.frames(1);
    rig.key(START, true);
    rig.frames(34);
    rig.key(START, false);
    rig.frames(2);
    CHECK(rig.session().midiRecording() && rig.session().takeOnly() && rig.project().playing && rig.engine->countingIn() > 0);
    // A tap stops it, and the take ends: RECORD goes off, so the next tap only listens (no count).
    rig.key(START, true);
    rig.frames(2);
    rig.key(START, false);
    rig.frames(2);
    CHECK(!rig.project().playing && !rig.session().midiRecording() && !rig.session().takeOnly());
    rig.key(START, true);
    rig.frames(2);
    rig.key(START, false);
    rig.frames(2);
    CHECK(rig.project().playing && rig.engine->countingIn() == 0 && rig.engine->playStep() >= 0);
    rig.key(START, true);
    rig.frames(2);
    rig.key(START, false);
    rig.frames(2);
    // RECORD turned on by hand (SET) stays on through a held START's stop, and counts in each time.
    rig.session().setMidiRecording(true);
    rig.key(START, true);
    rig.frames(34);
    rig.key(START, false);
    rig.frames(2);
    CHECK(rig.project().playing && !rig.session().takeOnly() && rig.engine->countingIn() > 0);
    rig.key(START, true);
    rig.frames(2);
    rig.key(START, false);
    rig.frames(2);
    CHECK(!rig.project().playing && rig.session().midiRecording());
    // A tap from stopped with RECORD off: no count, it plays (on the let-go).
    Rig plain(TrackKind::Drums);
    plain.app.session().view = View::Pads;
    plain.session().setCountIn(2);
    plain.frames(1);
    plain.key(START, true);
    plain.frames(2);
    CHECK(!plain.project().playing);
    plain.key(START, false);
    plain.frames(2);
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
    testControllerPadsDrums();
    testControllerPadsMelodic();
    testControllerPadsScale();
    testControllerPadsTrack();
    testControllerPadsFrozen();
    testControllerPadsSilent();
    testControllerPadsReleaseHidden();
    testControllerPadsHintsFit();
    testPadsDrawsAWholeScreen();
    testPadPlayNotes();
    testPadPlayChords();
    testPadPlayChordNotes();
    testPadPlayOctaves();
    testPadPlayHeadLine();
    testPadsStickSteps();
    testPadsChordRecords();
    testPadsSharedKeys();
    testPadsDrumsUnaffected();
    testPadsHeadFitsAtXl();
    testPadPlaySongFile();
    testPadsModeIsNotUndone();
    testPadsStartHoldRecords();
    testPadsRecordLine();
    testPadsTakeUndoesWhole();
    testPadsNearestStep();
    testPadsHoldCountsIn();
    if (failures == 0) std::printf("pad: all passed\n");
    return failures == 0 ? 0 : 1;
}
