// Keys and chords recorded live, as they were played (2026-12-06, the owner: "I am still having a hard time catching
// the chord that I am trying to play on the pads in a piano roll on the one", and "it doesn't always catch right, it
// repeats randomly, and some of the lengths are much shorter than I played them, even as I was monitoring them back").
//
//   - a note is as long as it was held, to the nearest step, however the loop came round meanwhile and however long
//     the pass that saw the let-go was (Session::growRecording);
//   - a note still held is in the bar as long as it has sounded, not a step (so a let-go never seen leaves it right,
//     and the next time round plays it so);
//   - a key struck again on a note of its own begun before writes a new note there, the old one ending there; it is
//     never moved (pass 2's key took pass 1's note away);
//   - a chord's keys land together: the latest key's landing takes the chord (Session::chordKey), so a chord aimed
//     at the 1 does not leave its first key on the bar's last step, nor fall in a COUNT IN's early part;
//   - on PADS in CHORDS, a chord changed legato writes the new chord whole, keys shared with the chord held included.
//
// The rig is countin_test's: the engine rendered in small pieces, the app looking every 256 samples, as the
// handheld's passes do.

#include <SDL.h>

#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "apotheca/engine.hpp"
#include "app.hpp"
#include "pad_play.hpp"
#include "temp_folder.hpp"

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

const SDL_Keycode A = SDLK_x, Y = SDLK_a, START = SDLK_RETURN;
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
    void start() {
        key(START, true);
        look();
        key(START, false);
        look();
        CHECK(project().playing);
    }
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
    NotePattern& notes(int bar = 0) { return project().tracks[1].notes[0][bar]; }
};

long stepSamples(Rig& rig) { return static_cast<long>(rig.engine->sampleRate() * 60.0 / (rig.session().project.tempo * 4.0) + 0.5); }

struct N {
    int step;
    float length;
};
std::vector<N> notesOf(Rig& r, int pitch, int bar = 0) {
    std::vector<N> v;
    for (int i = 0; i < kMaxNotes; ++i) {
        const NoteEvent& n = r.notes(bar).notes[i];
        if (n.velocity > 0.f && n.pitch == pitch) v.push_back({n.step, n.length});
    }
    return v;
}
bool one(Rig& r, int pitch, int step, float length, int bar = 0) {
    const std::vector<N> v = notesOf(r, pitch, bar);
    const bool ok = v.size() == 1 && v[0].step == step && v[0].length == length;
    if (!ok) {
        std::printf("  pitch %d bar %d: wanted step %d length %.0f, have", pitch, bar + 1, step + 1, length);
        for (const N& n : v) std::printf(" (step %d length %.1f)", n.step + 1, n.length);
        std::printf("\n");
    }
    return ok;
}
// Runs to `step` of the cell's `bar` (0-based), then `part` of a step into it.
void toStep(Rig& r, int bar, int step, float part = 0.f) {
    CHECK(r.until([&] { return r.project().playBar == bar && r.engine->playStep() == step; }) >= 0);
    r.run(static_cast<long>(stepSamples(r) * part));
}

} // namespace

// Held across the loop's wrap: a whole bar, not a step (the let-go was judged by where the cell was, modulo its length).
void testHeldAcrossTheWrap() {
    Rig r(TrackKind::Phazed, 0);
    r.start();
    toStep(r, 0, 0, 0.1f);
    r.session().padNoteOn(60, 0.8f);
    r.frames(2);
    toStep(r, 0, 15, 0.5f);
    CHECK(r.until([&] { return r.engine->playStep() == 0; }) >= 0);
    r.run(stepSamples(r) / 5);
    r.look();
    r.session().padNoteOff(60);
    r.frames(4);
    CHECK(one(r, 60, 0, 16.f));
    // Let go just before the next 1: to the bar's end too (the nearest step).
    Rig q(TrackKind::Phazed, 0);
    q.start();
    toStep(q, 0, 0, 0.1f);
    q.session().padNoteOn(60, 0.8f);
    q.frames(2);
    toStep(q, 0, 15, 0.8f);
    q.look();
    q.session().padNoteOff(60);
    q.frames(4);
    CHECK(one(q, 60, 0, 16.f));
}

// To the nearest step, judged where the engine is at the let-go (the frame's copy can be a pass behind).
void testTheNearestStep() {
    Rig r(TrackKind::Phazed, 0);
    r.start();
    toStep(r, 0, 0, 0.1f);
    r.session().padNoteOn(60, 0.8f);
    r.looking = false; // a long pass: the frame's copy is still where the press was
    toStep(r, 0, 3, 0.9f);
    r.session().padNoteOff(60);
    r.looking = true;
    r.frames(4);
    CHECK(one(r, 60, 0, 4.f));
    // A short tap is a step.
    Rig t(TrackKind::Phazed, 0);
    t.start();
    toStep(t, 0, 2, 0.1f);
    t.session().padNoteOn(62, 0.8f);
    t.run(stepSamples(t) / 5);
    t.session().padNoteOff(62);
    t.frames(4);
    CHECK(one(t, 62, 2, 1.f));
    // Pressed half a step early for bar 2's 1 (the lean), held 4.4 steps: four steps from the 1.
    Rig q(TrackKind::Phazed, 0, 2);
    q.start();
    toStep(q, 0, 15, 0.5f);
    q.session().padNoteOn(60, 0.8f);
    toStep(q, 1, 3, 0.9f);
    q.look();
    q.session().padNoteOff(60);
    q.frames(4);
    CHECK(one(q, 60, 0, 4.f, 1) && notesOf(q, 60, 0).empty());
}

// The same key again on pass 2, inside pass 1's note: a note of its own there, pass 1's kept (it was moved and cut to a
// step). And struck again on its own note's step: that note played over, not a second.
void testStruckAgain() {
    Rig r(TrackKind::Phazed, 0);
    r.start();
    toStep(r, 0, 0, 0.1f);
    r.session().padNoteOn(60, 0.8f);
    toStep(r, 0, 15, 0.1f);
    r.look();
    r.session().padNoteOff(60);
    CHECK(r.until([&] { return r.engine->playStep() == 0; }) >= 0);
    toStep(r, 0, 8, 0.1f);
    r.session().padNoteOn(60, 0.8f);
    toStep(r, 0, 10, 0.1f);
    r.look();
    r.session().padNoteOff(60);
    r.frames(4);
    const std::vector<N> v = notesOf(r, 60);
    CHECK(v.size() == 2);
    bool first = false, second = false;
    for (const N& n : v) first = first || (n.step == 0 && n.length == 8.f), second = second || (n.step == 8 && n.length == 2.f);
    CHECK(first && second);
    // Pass 3 on the 1 again: pass 1's note played over (one note there, as long as this one).
    CHECK(r.until([&] { return r.engine->playStep() == 0; }) >= 0);
    r.run(stepSamples(r) / 10);
    r.session().padNoteOn(60, 0.8f);
    toStep(r, 0, 2, 0.1f);
    r.look();
    r.session().padNoteOff(60);
    r.frames(4);
    int onTheOne = 0;
    for (const N& n : notesOf(r, 60)) onTheOne += n.step == 0 ? 1 : 0;
    CHECK(onTheOne == 1 && notesOf(r, 60).size() == 2);
}

// A chord's keys 15 ms apart, aimed at bar 2's 1 about 90 ms early: the first key's own landing was bar 1's last step,
// the second's the 1. Both on the 1.
void testAChordLandsTogether() {
    Rig r(TrackKind::Phazed, 0, 2);
    r.start();
    toStep(r, 0, 15, 0.2f);
    r.session().padNoteOn(60, 0.8f);
    r.run(48 * 15);
    r.session().padNoteOn(64, 0.8f);
    r.frames(60);
    r.session().padNoteOff(60);
    r.session().padNoteOff(64);
    r.frames(10);
    CHECK(notesOf(r, 60, 0).empty() && notesOf(r, 64, 0).empty());
    CHECK(notesOf(r, 60, 1).size() == 1 && notesOf(r, 60, 1)[0].step == 0);
    CHECK(notesOf(r, 64, 1).size() == 1 && notesOf(r, 64, 1)[0].step == 0);
    // ...and in the middle of a bar a chord split by a step's half way goes to the later step, whole.
    Rig m(TrackKind::Phazed, 0);
    m.start();
    toStep(m, 0, 5, 0.42f);
    m.session().padNoteOn(60, 0.8f);
    m.run(48 * 20);
    m.session().padNoteOn(64, 0.8f);
    m.frames(30);
    m.session().padNoteOff(60);
    m.session().padNoteOff(64);
    m.frames(10);
    CHECK(notesOf(m, 60).size() == 1 && notesOf(m, 60)[0].step == 6);
    CHECK(notesOf(m, 64).size() == 1 && notesOf(m, 64)[0].step == 6);
    // Keys further apart than the window are two: each where it was played.
    Rig w(TrackKind::Phazed, 0);
    w.start();
    toStep(w, 0, 5, 0.1f);
    w.session().padNoteOn(60, 0.8f);
    w.run(48 * 60);
    w.session().padNoteOn(64, 0.8f);
    w.frames(30);
    w.session().padNoteOff(60);
    w.session().padNoteOff(64);
    w.frames(10);
    CHECK(notesOf(w, 60).size() == 1 && notesOf(w, 60)[0].step == 5);
    CHECK(notesOf(w, 64).size() == 1 && notesOf(w, 64)[0].step == 6);
}

// A chord straddling a COUNT IN's early part and its last quarter step: the whole chord on the song's 1 (its first key
// alone would not have been written at all).
void testAChordOverTheCountsEnd() {
    Rig r(TrackKind::Phazed, 1);
    r.start();
    CHECK(r.until([&] { const Engine::Where w = r.engine->where(); return w.countLeft == 0 && w.part >= 0.2f; }) >= 0);
    r.session().padNoteOn(60, 0.8f);
    r.run(48 * 15);
    r.session().padNoteOn(64, 0.8f);
    CHECK(r.until([&] { return r.engine->playStep() == 2; }) >= 0);
    r.look();
    r.session().padNoteOff(60);
    r.session().padNoteOff(64);
    r.frames(4);
    CHECK(notesOf(r, 60).size() == 1 && notesOf(r, 60)[0].step == 0);
    CHECK(notesOf(r, 64).size() == 1 && notesOf(r, 64)[0].step == 0);
}

// PADS in CHORDS: C (Y) held from the 1, Em (A) pressed on step 9 before C is let go, let go on step 15. C's keys end
// where Em begins; Em is whole on step 9, the keys it shares with C included.
void testChordsLegato() {
    Rig r(TrackKind::Phazed, 0);
    r.project().tracks[1].padPlay = kPadChords;
    r.start();
    toStep(r, 0, 0, 0.1f);
    r.key(Y, true);
    r.look();
    toStep(r, 0, 8, 0.1f);
    r.key(A, true);
    r.look();
    r.run(48 * 30);
    r.key(Y, false);
    r.look();
    toStep(r, 0, 14, 0.1f);
    r.key(A, false);
    r.look();
    r.frames(4);
    CHECK(one(r, 60, 0, 8.f));
    for (int pitch : {64, 67}) {
        const std::vector<N> v = notesOf(r, pitch);
        bool c = false, e = false;
        for (const N& n : v) c = c || (n.step == 0 && n.length == 8.f), e = e || (n.step == 8 && n.length == 6.f);
        CHECK(v.size() == 2 && c && e);
        if (!(c && e)) std::printf("  pitch %d: %d notes\n", pitch, static_cast<int>(v.size()));
    }
    CHECK(one(r, 71, 8, 6.f));
}

// A pad's let-go seen only after a pass of 150 ms (the handheld can be that slow): written as long as it was held.
void testASlowPassKeepsTheLetGo() {
    Rig r(TrackKind::Phazed, 0);
    r.project().tracks[1].padPlay = kPadNotes;
    r.start();
    toStep(r, 0, 0, 0.1f);
    r.key(Y, true);
    r.look();
    r.looking = false;
    toStep(r, 0, 6, 0.1f);
    r.key(Y, false);
    r.clock += 150;
    r.look();
    r.looking = true;
    r.frames(4);
    int found = 0;
    for (int pitch = 0; pitch < 128; ++pitch)
        for (const N& n : notesOf(r, pitch)) {
            ++found;
            CHECK(n.step == 0 && n.length == 6.f);
        }
    CHECK(found == 1);
}

// Still held: the note in the bar is as long as it has sounded (a step long, the engine struck it again on the next
// time round, and a let-go never seen left it so for good). Held past the bar's end: to the end, and its let-go after
// changes nothing.
void testHeldIsAsLongAsHeard() {
    Rig r(TrackKind::Phazed, 0);
    r.start();
    toStep(r, 0, 0, 0.1f);
    r.session().padNoteOn(60, 0.8f);
    toStep(r, 0, 9, 0.5f);
    r.look();
    CHECK(one(r, 60, 0, 10.f));
    toStep(r, 0, 15, 0.9f);
    r.look();
    CHECK(one(r, 60, 0, 16.f));
    CHECK(r.until([&] { return r.engine->playStep() == 3; }) >= 0);
    r.look();
    CHECK(one(r, 60, 0, 16.f));
    r.session().padNoteOff(60);
    r.frames(4);
    CHECK(one(r, 60, 0, 16.f));
}

int main() {
    testHeldAcrossTheWrap();
    testTheNearestStep();
    testStruckAgain();
    testAChordLandsTogether();
    testAChordOverTheCountsEnd();
    testChordsLegato();
    testASlowPassKeepsTheLetGo();
    testHeldIsAsLongAsHeard();
    std::printf(failures ? "padrec_test: %d failed\n" : "padrec_test: ok\n", failures);
    return failures ? 1 : 0;
}
