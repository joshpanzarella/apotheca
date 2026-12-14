// DICE in the app (docs/plans/marbles-plan.md): the mixer card's DICE page (A held on a synth track's head on SONG,
// R1 twice), its keys and hints, Y's new roll, B back to usual, undo, the engine told (and the song's KEY and SCALE
// with it), a kit without it, the song file, a song without it. The engine's side is tests/dice_test.cpp.

#include <SDL.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "apotheca/dice_rule.hpp"
#include "apotheca/engine.hpp"
#include "app.hpp"
#include "canvas.hpp"
#include "dice_page.hpp"
#include "scales.hpp"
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

const SDL_Keycode A = SDLK_x, Y = SDLK_a, B = SDLK_z, R1 = SDLK_w, UP = SDLK_UP, DOWN = SDLK_DOWN, LEFT = SDLK_LEFT, RIGHT = SDLK_RIGHT;

struct Rig {
    std::unique_ptr<Engine> engine{new Engine};
    Input input;
    App app{*engine};
    Uint32 clock = 1000;
    Canvas canvas;
    Canvas scratch;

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
    NoteDice dice(int track = 1) { return project().tracks[track].noteDice; }
    void toHead(int track) { // SONG, the cursor on a track's head
        session().view = View::Song;
        frames(1);
        song().moveCursorTo(0, track);
        frames(1);
        tap(UP);
        CHECK(song().cursorOnHead() && song().cursorColumn() == track);
    }
    void toPage() { // A held on the head, R1 twice: the DICE page
        key(A, true);
        frames(25);
        tap(R1);
        tap(R1);
        CHECK(song().mixOnDice() && !song().mixOnFeel());
    }
    void draw() {
        frames(1);
        canvas.clear();
        app.draw(canvas.r, *canvas.fonts);
        SDL_RenderPresent(canvas.r);
    }
    bool barIs(const ui::Hint* list, int count) {
        const int top = ui::kScreenH - ui::kHintsH;
        scratch.clear();
        ui::hints(scratch.r, *scratch.fonts, list, count);
        return canvas.part(0, top, ui::kScreenW, ui::kHintsH) == scratch.part(0, top, ui::kScreenW, ui::kHintsH);
    }
};

bool same(const NoteDice& d, int spread, int bias, int steps, int dejaVu, int length) {
    return d.spread == spread && d.bias == bias && d.steps == steps && d.dejaVu == dejaVu && d.length == length;
}

// ---- the page ----------------------------------------------------------------------------------

void testThePage() {
    Rig rig;
    rig.toHead(1);
    CHECK(rig.dice().usual()); // a new track plays as written
    rig.toPage();
    CHECK(rig.song().dicePicked() == kDiceSpreadRow);
    // RIGHT: SPREAD up a click through the six, and it stops at 100. The level, pan and feel stay.
    const int amounts[6] = {0, 10, 25, 50, 75, 100};
    std::uint16_t seed = 0;
    for (int i = 1; i <= 7; ++i) {
        rig.tap(RIGHT);
        CHECK(rig.dice().spread == amounts[i > 5 ? 5 : i]);
        if (i == 1) seed = rig.dice().seed;
        CHECK(rig.dice().seed == seed); // the first turn gave the track a seed of its own; the rest keep it
    }
    CHECK(seed != 0);
    rig.tap(LEFT, 2);
    CHECK(same(rig.dice(), 50, 0, kDiceScale, 0, 8));
    // BIAS: seven clicks, stopping at each end.
    rig.tap(DOWN);
    CHECK(rig.song().dicePicked() == kDiceBiasRow);
    rig.tap(LEFT, 5);
    CHECK(rig.dice().bias == -100);
    rig.tap(RIGHT, 2);
    CHECK(rig.dice().bias == -25);
    // STEPS: the six, stopping at each end.
    rig.tap(DOWN);
    rig.tap(RIGHT, 9);
    CHECK(rig.dice().steps == kDiceRoot);
    rig.tap(LEFT, 9);
    CHECK(rig.dice().steps == kDiceAll);
    rig.tap(RIGHT, 3);
    CHECK(rig.dice().steps == kDiceThree);
    // DEJA VU: the six; LENGTH: the module's ten, stopping at 1 and 16.
    rig.tap(DOWN);
    rig.tap(RIGHT, 3);
    CHECK(rig.dice().dejaVu == 50);
    rig.tap(DOWN);
    rig.tap(RIGHT, 12);
    CHECK(rig.dice().length == 16);
    rig.tap(LEFT, 12);
    CHECK(rig.dice().length == 1);
    rig.tap(RIGHT, 6);
    CHECK(rig.dice().length == 8);
    rig.tap(DOWN, 2);
    CHECK(rig.song().dicePicked() == kDiceLengthRow); // (it stops at the end)
    rig.tap(UP, 9);
    CHECK(rig.song().dicePicked() == kDiceSpreadRow);
    CHECK(same(rig.dice(), 50, -25, kDiceThree, 50, 8));
    CHECK(rig.session().mixDb(1) == 0 && rig.session().mixPan(1) == 0 && rig.project().tracks[1].noteFeel.atRest());
    // The engine has it.
    rig.frames(2);
    CHECK(rig.engine->noteDiceForTests(1) == rig.dice());
    // The stick: one click a push, sideways sets, up / down picks.
    rig.stick(1.f, 0.f);
    rig.frames(1);
    rig.stick(0.f, 0.f);
    rig.frames(1);
    CHECK(rig.dice().spread == 75);
    rig.stick(0.f, 1.f);
    rig.frames(1);
    rig.stick(0.f, 0.f);
    rig.frames(1);
    CHECK(rig.song().dicePicked() == kDiceBiasRow);
    // A held D-pad clicks at the clicks' pace: a press, then more, never past the end.
    rig.key(LEFT, true);
    rig.frames(60);
    rig.key(LEFT, false);
    rig.frames(1);
    CHECK(rig.dice().bias == -100);
    // R1 once more: LEVEL / PAN, whose keys are the mixer's.
    rig.tap(R1);
    CHECK(rig.song().mixCardUp() && !rig.song().mixOnDice() && !rig.song().mixOnFeel());
    rig.tap(UP);
    CHECK(rig.session().mixDb(1) == 1 && rig.dice().bias == -100);
    // Let go of A: the card goes. The next hold opens on LEVEL / PAN; the row picked is kept for the page.
    rig.key(A, false);
    rig.frames(1);
    CHECK(!rig.song().mixing() && !rig.song().mixOnDice() && !rig.song().choosing());
    rig.key(A, true);
    rig.frames(25);
    CHECK(rig.song().mixCardUp() && !rig.song().mixOnDice());
    rig.tap(R1);
    rig.tap(R1);
    CHECK(rig.song().mixOnDice() && rig.song().dicePicked() == kDiceBiasRow);
    rig.key(A, false);
    rig.frames(1);
    CHECK(!rig.song().choosing());
    // Another track turned on gets a seed of its own: the two roll apart. A duplicate keeps its source's: the same notes.
    CHECK(rig.session().addTrack(TrackKind::Fm6));
    rig.toHead(2);
    rig.toPage();
    rig.tap(UP, 5); // (the row picked is the page's, kept from track 2's: BIAS)
    rig.tap(RIGHT);
    rig.key(A, false);
    rig.frames(1);
    CHECK(rig.dice(2).spread == 10 && rig.dice(2).seed != 0 && rig.dice(2).seed != rig.dice(1).seed);
    const int copy = rig.session().duplicateTrack(1);
    CHECK(copy == 2 && rig.dice(2) == rig.dice(1));
}

// Y: a new seed every time, never the one it had, the five as they were. B: the five usual, the seed kept, one step
// of undo; usual already, nothing. A turn is undone.
void testNewRollAndB() {
    Rig rig;
    rig.toHead(1);
    rig.settle();
    rig.session().setNoteDice(1, noteDiceOf(50, 25, kDiceFive, 10, 4, 0));
    rig.settle();
    rig.toPage();
    NoteDice before = rig.dice();
    for (int roll = 0; roll < 30; ++roll) {
        rig.tap(Y);
        const NoteDice now = rig.dice();
        CHECK(now.seed != before.seed && same(now, 50, 25, kDiceFive, 10, 4));
        before = now;
    }
    CHECK(!rig.project().tracks[1].muted); // (Y is the dice's here, not mute)
    rig.frames(2);
    CHECK(rig.engine->noteDiceForTests(1).seed == before.seed);
    rig.key(A, false);
    rig.settle();
    const NoteDice rolled = rig.dice();
    rig.toPage();
    rig.tap(B);
    CHECK(same(rig.dice(), 0, 0, kDiceScale, 0, 8) && rig.dice().seed == rolled.seed);
    rig.key(A, false);
    rig.settle();
    CHECK(rig.session().undo());
    rig.frames(2);
    CHECK(rig.dice() == rolled);
    CHECK(rig.engine->noteDiceForTests(1) == rolled); // (undo tells the engine)
    // Usual already: B is nothing, no step of its own.
    rig.session().setNoteDice(1, diceUsual(rolled));
    rig.settle();
    rig.session().setNoteDice(1, noteDiceOf(25, 0, kDiceScale, 0, 8, rolled.seed));
    rig.settle();
    rig.session().setNoteDice(1, diceUsual(rolled));
    rig.settle();
    rig.toPage();
    rig.tap(B);
    rig.key(A, false);
    rig.settle();
    CHECK(rig.session().undo()); // (the one before: SPREAD 25)
    rig.frames(2);
    CHECK(rig.dice().spread == 25);
    // A turn is a step of undo.
    rig.toPage();
    rig.tap(DOWN, 2);
    rig.tap(RIGHT);
    rig.key(A, false);
    rig.settle();
    CHECK(rig.dice().steps == kDiceFive);
    CHECK(rig.session().undo());
    rig.frames(2);
    CHECK(rig.dice().steps == kDiceScale && rig.dice().spread == 25);
}

// A kit has no DICE: the session will not set it, a track made a kit loses it, another synth keeps it, and the
// page is not offered on a kit's head (R1 does nothing there).
void testKits() {
    Rig rig;
    rig.session().setNoteDice(0, noteDiceOf(50, 0, kDiceScale, 0, 8, 0)); // track 0 is the kit
    CHECK(rig.dice(0).usual());
    rig.session().setNoteDice(1, noteDiceOf(75, 0, kDiceRoot, 50, 4, 9));
    CHECK(rig.session().setTrackKind(1, TrackKind::Fm6));
    CHECK(same(rig.dice(), 75, 0, kDiceRoot, 50, 4) && rig.dice().seed == 9);
    rig.frames(2);
    CHECK(rig.engine->noteDiceForTests(1) == rig.dice()); // (the song sent afresh: told again)
    CHECK(rig.session().setTrackKind(1, TrackKind::Drums));
    CHECK(rig.dice().usual());
    rig.toHead(0);
    rig.key(A, true);
    rig.frames(25);
    rig.tap(R1, 2);
    CHECK(rig.song().mixCardUp() && !rig.song().mixOnDice() && !rig.song().mixOnFeel());
    rig.key(A, false);
    rig.frames(1);
}

// The song's KEY and SCALE reach the engine: set, undone, and with a song opened.
void testTheScaleIsTold() {
    Rig rig;
    rig.frames(2);
    CHECK(rig.engine->scaleMaskForTests() == 0xFFFu); // CHROMATIC
    rig.session().setScale(9, kScaleMinor);
    rig.frames(2);
    CHECK(rig.engine->scaleKeyForTests() == 9 && rig.engine->scaleMaskForTests() == scaleMask(kScaleMinor));
    rig.settle();
    rig.session().setScale(2, kScaleBlues);
    rig.settle();
    CHECK(rig.engine->scaleKeyForTests() == 2 && rig.engine->scaleMaskForTests() == scaleMask(kScaleBlues));
    CHECK(rig.session().undo());
    rig.frames(2);
    CHECK(rig.project().scaleKey == 9 && rig.engine->scaleKeyForTests() == 9 && rig.engine->scaleMaskForTests() == scaleMask(kScaleMinor));
    // A song given whole (sendSong) tells it too.
    std::unique_ptr<Engine> other(new Engine);
    rig.session().setNoteDice(1, noteDiceOf(50, 0, kDiceThree, 0, 8, 3));
    {
        std::unique_ptr<App> fresh(new App(*other));
        fresh->project() = rig.project();
        fresh->session().applyProject();
        std::vector<float> out(2 * 256);
        other->render(out.data(), 256);
        CHECK(other->scaleKeyForTests() == 9 && other->scaleMaskForTests() == scaleMask(kScaleMinor));
        CHECK(other->noteDiceForTests(1) == noteDiceOf(50, 0, kDiceThree, 0, 8, 3));
    }
}

// ---- the card drawn -----------------------------------------------------------------------------

// The hints on the page, and they fit; every row's widest value fits beside its name.
void testTheCardDrawn() {
    Rig rig;
    CHECK(rig.canvas.ok && rig.scratch.ok);
    if (!rig.canvas.ok || !rig.scratch.ok) return;
    const ui::Hint page[] = {{"UP / DOWN", "pick"}, {"LEFT / RIGHT", "set"}, {"Y", "new roll"}, {"B", "usual"}, {"R1", "mix"}};
    rig.toHead(1);
    rig.session().setNoteDice(1, noteDiceOf(100, -100, kDiceRootFifth, 100, 16, 5));
    rig.toPage();
    for (int pick = 0; pick < kDiceRows; ++pick) {
        rig.draw();
        CHECK(rig.barIs(page, 5) && ui::gHintsOver == 0);
        rig.tap(DOWN);
    }
    rig.key(A, false);
    rig.frames(1);
    // The widest of each row (in the card's fixed lettering): its name, a space, its value, inside the card.
    const Font& small = rig.canvas.fonts->fixed().small;
    const float room = static_cast<float>(SongScreen::kMixCardW - 16);
    for (int row = 0; row < kDiceRows; ++row) {
        float widest = 0.f;
        for (int v = 0; v < 6; ++v) {
            NoteDice d;
            d.spread = static_cast<std::uint8_t>(kAmountAt[v]);
            d.dejaVu = static_cast<std::uint8_t>(kAmountAt[v]);
            d.bias = static_cast<std::int8_t>(kDiceBiasAt[v]);
            d.steps = static_cast<std::uint8_t>(v);
            d.length = static_cast<std::uint8_t>(kDiceLengthAt[v + 4]);
            char text[32];
            diceRowText(d, row, text, sizeof text);
            const float w = small.width(text);
            if (w > widest) widest = w;
        }
        CHECK(small.width(diceRowName(row)) + small.width(" ") + widest <= room);
    }
    // The words as they read.
    char text[32];
    diceRowText(noteDiceOf(0, -50, kDiceRootFifth, 50, 8, 0), kDiceBiasRow, text, sizeof text);
    CHECK(std::strcmp(text, "DOWN 50") == 0);
    diceRowText(noteDiceOf(0, 25, kDiceRootFifth, 50, 8, 0), kDiceBiasRow, text, sizeof text);
    CHECK(std::strcmp(text, "UP 25") == 0);
    diceRowText(noteDiceOf(0, 0, kDiceRootFifth, 50, 8, 0), kDiceDejaVuRow, text, sizeof text);
    CHECK(std::strcmp(text, "LOOP") == 0);
    diceRowText(noteDiceOf(0, 0, kDiceRootFifth, 0, 8, 0), kDiceSpreadRow, text, sizeof text);
    CHECK(std::strcmp(text, "OFF") == 0);
}

// ---- the song file ----------------------------------------------------------------------------

void testTheSongFile() {
    std::unique_ptr<Project> song(new Project);
    song->tracks[0].kind = TrackKind::Drums;
    song->tracks[1].kind = TrackKind::Fm6;
    const std::string plain = songText(*song);
    CHECK(plain.find("notedice") == std::string::npos); // usual: not a word, the file as it was
    song->tracks[1].noteDice = noteDiceOf(50, -25, kDiceThree, 50, 4, 1234);
    const std::string text = songText(*song);
    CHECK(text.find("\nnotedice 50 -25 3 50 4 1234\n") != std::string::npos);
    std::unique_ptr<Project> back(new Project);
    CHECK(parseSong(text, *back));
    CHECK(back->tracks[1].noteDice == noteDiceOf(50, -25, kDiceThree, 50, 4, 1234) && back->tracks[0].noteDice.usual());
    CHECK(songText(*back) == text);
    // Only a seed, the dice off: still written, so a new roll is kept.
    song->tracks[1].noteDice = noteDiceOf(0, 0, kDiceScale, 0, 8, 7);
    CHECK(songText(*song).find("\nnotedice 0 0 1 0 8 7\n") != std::string::npos);
    // A song from before: every track as written.
    std::unique_ptr<Project> old(new Project);
    CHECK(parseSong(plain, *old) && old->tracks[1].noteDice.usual());
    // What a file may say: too much is the most, the missing usual, and a kit has none.
    std::string odd = text;
    odd.replace(odd.find("notedice 50 -25 3 50 4 1234"), 27, "notedice 400 -300");
    std::unique_ptr<Project> held(new Project);
    CHECK(parseSong(odd, *held) && held->tracks[1].noteDice == noteDiceOf(100, -100, kDiceScale, 0, 8, 0));
    std::string onKit = plain;
    const std::size_t kit = onKit.find("track drums\n");
    CHECK(kit != std::string::npos);
    if (kit != std::string::npos) onKit.insert(kit + 12, "notedice 50 0 1 0 8 0\n");
    std::unique_ptr<Project> drums(new Project);
    CHECK(parseSong(onKit, *drums) && drums->tracks[0].noteDice.usual());
}

} // namespace

int main(int argc, char** argv) {
    SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
    struct Named { const char* name; void (*run)(); };
    const Named all[] = {
        {"testThePage", testThePage}, {"testNewRollAndB", testNewRollAndB}, {"testKits", testKits},
        {"testTheScaleIsTold", testTheScaleIsTold}, {"testTheCardDrawn", testTheCardDrawn}, {"testTheSongFile", testTheSongFile},
    };
    for (const Named& t : all) {
        bool wanted = argc < 2;
        for (int i = 1; i < argc; ++i) wanted = wanted || std::strcmp(argv[i], t.name) == 0;
        if (!wanted) continue;
        const int before = failures;
        t.run();
        if (failures != before) std::printf("  (in %s)\n", t.name);
    }
    if (failures == 0) std::printf("diceapp_test: all passed\n");
    return failures == 0 ? 0 : 1;
}
