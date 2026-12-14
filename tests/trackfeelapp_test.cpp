// A SYNTH TRACK'S FEEL in the app (owner, 2026-12-05): the mixer card's FEEL page (A held on a synth
// track's head on SONG, R1 turns the card), its keys and hints, the dice, B back to OFF, undo, R1 with A
// held never naming the track, a kit and MASTER without the page, the song file, a song without it.
// (It was X held on the roll's TEMPO for a day; that is gone.) The engine's side is tests/trackfeel_test.cpp.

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

const SDL_Keycode X = SDLK_s, A = SDLK_x, Y = SDLK_a, B = SDLK_z, R1 = SDLK_w, UP = SDLK_UP, DOWN = SDLK_DOWN, LEFT = SDLK_LEFT, RIGHT = SDLK_RIGHT;

struct Rig {
    std::unique_ptr<Engine> engine{new Engine};
    Input input;
    App app{*engine};
    Uint32 clock = 1000;
    Canvas canvas;

    Rig() {
        CHECK(app.session().addTrack(TrackKind::Phazed));
        app.project().track = 1;
        app.session().view = View::Song;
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
    SongScreen& song() { return app.song(); }
    TrackFeel feel() { return project().tracks[1].noteFeel; }
    void toHead(int track) { // SONG, the cursor on a track's head
        session().view = View::Song;
        frames(1);
        song().moveCursorTo(0, track);
        frames(1);
        tap(UP);
        CHECK(song().cursorOnHead() && song().cursorColumn() == track);
    }
    void draw() {
        frames(1);
        canvas.clear();
        app.draw(canvas.r, *canvas.fonts);
        SDL_RenderPresent(canvas.r);
    }
    Canvas scratch;
    // The hints bar drawn last is these, and only these.
    bool barIs(const ui::Hint* list, int count) {
        const int top = ui::kScreenH - ui::kHintsH;
        scratch.clear();
        ui::hints(scratch.r, *scratch.fonts, list, count);
        return canvas.part(0, top, ui::kScreenW, ui::kHintsH) == scratch.part(0, top, ui::kScreenW, ui::kHintsH);
    }
};

bool same(const TrackFeel& f, int time, int level, int lengths) { return f.time == time && f.level == level && f.lengths == lengths; }

// ---- the card's FEEL page ----------------------------------------------------------------------

void testTheCard() {
    Rig rig;
    rig.toHead(1);
    CHECK(rig.feel().atRest()); // a new track plays plain
    rig.key(A, true);
    rig.frames(25); // (the card comes up at kMixCardMs)
    CHECK(rig.song().mixCardUp() && !rig.song().mixOnFeel());
    rig.tap(R1);
    CHECK(rig.song().mixOnFeel() && rig.song().feelPicked() == kTrackFeelTime);
    // RIGHT: HUMAN TIME up a click through the six, and it stops at 100. The level and pan stay.
    const int amounts[6] = {0, 10, 25, 50, 75, 100};
    for (int i = 1; i <= 7; ++i) {
        rig.tap(RIGHT);
        CHECK(same(rig.feel(), amounts[i > 5 ? 5 : i], 0, 0));
    }
    rig.tap(LEFT);
    CHECK(same(rig.feel(), 75, 0, 0));
    // DOWN picks HUMAN LEVEL, then LENGTHS, and stops there; UP back, and stops at HUMAN TIME.
    rig.tap(DOWN);
    CHECK(rig.song().feelPicked() == kTrackFeelLevel);
    rig.tap(RIGHT);
    CHECK(same(rig.feel(), 75, 10, 0));
    rig.tap(DOWN, 3);
    CHECK(rig.song().feelPicked() == kTrackFeelLengths);
    rig.tap(RIGHT, 2);
    CHECK(same(rig.feel(), 75, 10, 25));
    rig.tap(UP, 4);
    CHECK(rig.song().feelPicked() == kTrackFeelTime);
    CHECK(rig.session().mixDb(1) == 0 && rig.session().mixPan(1) == 0);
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
    CHECK(rig.song().feelPicked() == kTrackFeelLevel);
    CHECK(rig.session().mixDb(1) == 0 && rig.session().mixPan(1) == 0);
    // A held D-pad clicks at the clicks' pace: a press, then more, never a run past the end.
    rig.key(LEFT, true);
    rig.frames(60);
    rig.key(LEFT, false);
    rig.frames(1);
    CHECK(same(rig.feel(), 100, 0, 25));
    // ...at the clicks' pace (a click, another at 170 ms, then one each 125 ms), not the cursor's (each 30 ms).
    rig.key(RIGHT, true);
    rig.frames(16); // 256 ms
    rig.key(RIGHT, false);
    rig.frames(1);
    CHECK(same(rig.feel(), 100, 25, 25));
    rig.tap(LEFT, 2);
    CHECK(same(rig.feel(), 100, 0, 25));
    // R1 again: the DICE page (diceapp_test); R1 once more: LEVEL / PAN, whose keys are the mixer's as ever.
    rig.tap(R1);
    CHECK(rig.song().mixCardUp() && !rig.song().mixOnFeel() && rig.song().mixOnDice());
    rig.tap(R1);
    CHECK(rig.song().mixCardUp() && !rig.song().mixOnFeel() && !rig.song().mixOnDice());
    rig.tap(UP);
    rig.tap(LEFT);
    CHECK(rig.session().mixDb(1) == 1 && rig.session().mixPan(1) == -1 && same(rig.feel(), 100, 0, 25));
    rig.tap(R1);
    CHECK(rig.song().mixOnFeel());
    // Let go of A: the card goes, no list of instruments, the cursor on the head.
    rig.key(A, false);
    rig.frames(1);
    CHECK(!rig.song().mixing() && !rig.song().mixOnFeel() && !rig.song().choosing() && rig.song().cursorOnHead());
    // The next hold opens on LEVEL / PAN; the row picked is kept for the page.
    rig.key(A, true);
    rig.frames(25);
    CHECK(rig.song().mixCardUp() && !rig.song().mixOnFeel());
    rig.tap(R1);
    CHECK(rig.song().mixOnFeel() && rig.song().feelPicked() == kTrackFeelLevel);
    rig.key(A, false);
    rig.frames(1);
    // Let go and held again in one frame: LEVEL / PAN too.
    rig.key(A, true);
    rig.frames(1);
    rig.tap(R1);
    CHECK(rig.song().mixOnFeel());
    rig.key(A, false);
    rig.key(A, true);
    CHECK(rig.song().mixing() && !rig.song().mixOnFeel());
    rig.frames(1);
    rig.key(A, false);
    rig.frames(1);
    rig.tap(B); // (that A held a frame and let go was a tap: the list of instruments, put away)
    CHECK(!rig.song().choosing());
    // R1 before the card has come up turns it too (and the card is up at once).
    rig.key(A, true);
    rig.frames(1);
    rig.tap(R1);
    CHECK(rig.song().mixCardUp() && rig.song().mixOnFeel());
    rig.key(A, false);
    rig.frames(1);
    CHECK(!rig.song().choosing());
    // The stick already pushed when the page comes turns nothing until it is let go.
    rig.key(A, true);
    rig.frames(1);
    rig.stick(1.f, 0.f);
    rig.frames(1);
    const int panBefore = rig.session().mixPan(1);
    rig.tap(R1);
    const TrackFeel was = rig.feel();
    rig.frames(30);
    CHECK(rig.feel() == was);
    rig.stick(0.f, 0.f);
    rig.frames(1);
    rig.stick(1.f, 0.f);
    rig.frames(1);
    rig.stick(0.f, 0.f);
    rig.frames(1);
    CHECK(rig.feel() != was && rig.session().mixPan(1) >= panBefore);
    rig.key(A, false);
    rig.frames(1);
}

// R1 with A held is the card's: its let go never opens the name keys, whichever is let go first. Alone, R1 on a
// head still names the track.
void testR1WithANeverNames() {
    Rig rig;
    rig.toHead(1);
    rig.key(A, true);
    rig.frames(1);
    rig.key(R1, true);
    rig.frames(1);
    rig.key(A, false);
    rig.frames(1);
    rig.key(R1, false);
    rig.frames(2);
    CHECK(!rig.session().wantTrackName && rig.session().view == View::Song && !rig.song().choosing());
    rig.key(A, true);
    rig.frames(1);
    rig.tap(R1);
    rig.key(A, false);
    rig.frames(2);
    CHECK(!rig.session().wantTrackName && rig.session().view == View::Song && !rig.song().choosing());
    // R1 first, then A: still no name (the press was on its way to naming; A held calls it off).
    rig.key(R1, true);
    rig.frames(1);
    rig.key(A, true);
    rig.frames(1);
    rig.key(R1, false);
    rig.frames(1);
    rig.key(A, false);
    rig.frames(2);
    CHECK(!rig.session().wantTrackName && rig.session().view == View::Song);
    if (rig.song().choosing()) rig.tap(B); // (A let go with nothing pressed meanwhile is a tap, as it was: the list of instruments)
    // A drum track's head: the same.
    rig.toHead(0);
    rig.key(A, true);
    rig.frames(1);
    rig.key(R1, true);
    rig.frames(1);
    rig.key(A, false);
    rig.frames(1);
    rig.key(R1, false);
    rig.frames(2);
    CHECK(!rig.session().wantTrackName && rig.session().view == View::Song);
    // R1 alone on the head: the name keys, as ever.
    rig.toHead(1);
    rig.tap(R1);
    CHECK(rig.session().view == View::Settings && rig.app.settings().typing());
}

// A drum track and MASTER have no FEEL page: R1 with A held does nothing there, and the card stays LEVEL / PAN.
void testDrumsAndMasterHaveNoPage() {
    Rig rig;
    rig.toHead(0); // the kit
    rig.key(A, true);
    rig.frames(25);
    rig.tap(R1);
    CHECK(rig.song().mixCardUp() && !rig.song().mixOnFeel());
    rig.tap(UP);
    CHECK(rig.session().mixDb(0) == 1 && rig.project().tracks[0].noteFeel.atRest());
    rig.tap(Y);
    CHECK(rig.project().tracks[0].noteFeel.atRest() && !rig.project().tracks[0].muted);
    rig.key(A, false);
    rig.frames(1);
    rig.song().moveToMaster();
    rig.key(A, true);
    rig.frames(25);
    rig.tap(R1);
    CHECK(rig.song().mixCardUp() && !rig.song().mixOnFeel());
    rig.tap(UP);
    CHECK(rig.session().mixDb(kMasterTrack) == 1);
    rig.key(A, false);
    rig.frames(1);
    CHECK(rig.feel().atRest());
}

// Nothing else on SONG moves for the page: the cursor stays, X and Y neither solo nor mute, and with the page
// gone the head's keys are as they were. A track made a kit under the page closes the page.
void testNothingElseChanges() {
    Rig rig;
    rig.toHead(1);
    rig.key(A, true);
    rig.frames(25);
    rig.tap(R1);
    rig.tap(X);
    rig.tap(UP);
    rig.tap(RIGHT);
    CHECK(rig.song().cursorOnHead() && rig.song().cursorColumn() == 1);
    CHECK(!rig.project().tracks[1].muted && !rig.project().tracks[1].solo);
    CHECK(rig.session().mixDb(1) == 0 && rig.session().mixPan(1) == 0);
    rig.session().setTrackKind(1, TrackKind::Drums);
    rig.frames(2);
    CHECK(!rig.song().mixOnFeel());
    rig.key(A, false);
    rig.frames(1);
    // X held on the roll's TEMPO is no FEEL any more: the directions there are the cursor's.
    rig.session().setTrackKind(1, TrackKind::Phazed);
    rig.session().view = View::Pattern;
    rig.frames(2);
    rig.project().bar = 0;
    rig.app.notes().moveCursorTo(60, 0);
    rig.frames(1);
    rig.tap(UP);
    CHECK(rig.app.notes().cursorOnTempo());
    rig.key(X, true);
    rig.frames(1);
    rig.tap(RIGHT);
    rig.key(X, false);
    rig.frames(1);
    CHECK(rig.feel().atRest());
}

// ---- the dice, B, undo --------------------------------------------------------------------------

void testTheDiceAndB() {
    Rig rig;
    rig.toHead(1);
    rig.settle();
    rig.key(A, true);
    rig.frames(25);
    rig.tap(R1);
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
    CHECK(!rig.project().tracks[1].muted); // (Y is the dice here, not mute)
    rig.key(A, false);
    rig.settle();
    // B on the page: all three OFF, one step of undo; the level and pan untouched.
    rig.session().setMix(1, -6, 20);
    rig.settle();
    const TrackFeel rolled = rig.feel();
    rig.key(A, true);
    rig.frames(25);
    rig.tap(R1);
    rig.tap(B);
    CHECK(rig.feel().atRest() && rig.session().mixDb(1) == -6 && rig.session().mixPan(1) == 20);
    rig.key(A, false);
    rig.settle();
    CHECK(rig.session().undo());
    rig.frames(2);
    CHECK(rig.feel() == rolled);
    // B on LEVEL / PAN: the mix back to the usual, the feel untouched.
    rig.key(A, true);
    rig.frames(25);
    rig.tap(B);
    CHECK(rig.session().mixDb(1) == 0 && rig.session().mixPan(1) == 0 && rig.feel() == rolled);
    rig.key(A, false);
    rig.settle();
    // At OFF already, B is nothing: no step of undo of its own.
    rig.session().setTrackFeel(1, 0, 0, 0);
    rig.settle();
    rig.session().setTrackFeel(1, 50, 0, 0);
    rig.settle();
    rig.session().setTrackFeel(1, 0, 0, 0);
    rig.settle();
    rig.key(A, true);
    rig.frames(1);
    rig.tap(R1);
    rig.tap(B);
    rig.key(A, false);
    rig.settle();
    CHECK(rig.session().undo()); // (the one before: back to 50)
    rig.frames(2);
    CHECK(same(rig.feel(), 50, 0, 0));
    // A turn is undone, as a lane's FEEL is.
    rig.key(A, true);
    rig.frames(1);
    rig.tap(R1);
    rig.tap(DOWN, 2);
    rig.tap(RIGHT, 6);
    rig.key(A, false);
    rig.settle();
    CHECK(same(rig.feel(), 50, 0, 100));
    CHECK(rig.session().undo());
    rig.frames(2);
    CHECK(same(rig.feel(), 50, 0, 0));
    // B is a step of its own, even straight after a turn: undo puts back what B found.
    rig.key(A, true);
    rig.frames(1);
    rig.tap(R1);
    rig.tap(RIGHT);
    rig.tap(B);
    rig.key(A, false);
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

// ---- the card drawn -----------------------------------------------------------------------------

// The hints on each page (R1 FEEL on a synth track's LEVEL / PAN, R1 DICE PAGE on FEEL; none on a kit's), and they fit.
void testTheCardDrawn() {
    Rig rig;
    CHECK(rig.canvas.ok && rig.scratch.ok);
    if (!rig.canvas.ok || !rig.scratch.ok) return;
    const ui::Hint mix[] = {{"UP / DOWN", "level"}, {"LEFT / RIGHT", "pan"}, {"B", "back to 0 DB, middle"}, {"R1", "feel"}};
    const ui::Hint page[] = {{"UP / DOWN", "pick"}, {"LEFT / RIGHT", "set"}, {"Y", "dice"}, {"B", "all off"}, {"R1", "dice page"}};
    rig.toHead(1);
    rig.key(A, true);
    rig.frames(25);
    rig.draw();
    CHECK(rig.barIs(mix, 4) && ui::gHintsOver == 0);
    rig.session().setTrackFeel(1, 100, 100, 100);
    rig.tap(R1);
    for (int pick = 0; pick < kTrackFeelKinds; ++pick) {
        rig.draw();
        CHECK(rig.barIs(page, 5) && ui::gHintsOver == 0);
        rig.tap(DOWN);
    }
    rig.key(A, false);
    rig.frames(1);
    rig.toHead(0); // a kit: no R1
    rig.key(A, true);
    rig.frames(25);
    rig.draw();
    CHECK(rig.barIs(mix, 3) && ui::gHintsOver == 0);
    rig.key(A, false);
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
        {"testTheCard", testTheCard}, {"testR1WithANeverNames", testR1WithANeverNames}, {"testDrumsAndMasterHaveNoPage", testDrumsAndMasterHaveNoPage},
        {"testNothingElseChanges", testNothingElseChanges}, {"testTheDiceAndB", testTheDiceAndB}, {"testDrumsHaveNone", testDrumsHaveNone},
        {"testTheCardDrawn", testTheCardDrawn}, {"testTheSongFile", testTheSongFile},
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
