// THE AUTOMATION STEP EDITOR (app/auto_editor.hpp, app/auto_lane.hpp; owner, 2026-12-02: "opened from the knob").
// A tap of A on a knob opens its lane in the cell being worked on; a tap of A goes back. Pinned here: what opens it
// and what does not (a hold, a turn, a TYPE switch, the list, a bus), nothing written by looking, the cursor across a
// two-bar cell and its FILL, UP / DOWN from the knob, a choice clicking, B empties a step, hold B the lane and SEL + B
// bringing it back, the pen (hold A + the stick: a line, a ramp; A + LEFT / RIGHT carrying; B with A held putting
// back), one step of undo a gesture, the dice, the step playing drawn, the editor shut on another tab or track, the
// lane interface's own answers, and the bars it draws (hints that fit, the knob's line, the written steps).
//
//   autolane_test            all of it

#include <SDL.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "apotheca/engine.hpp"
#include "apotheca/fill_rule.hpp"
#include "app.hpp"
#include "auto_editor.hpp"
#include "auto_lane.hpp"
#include "canvas.hpp"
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

const SDL_Keycode X = SDLK_s, A = SDLK_x, B = SDLK_z, Y = SDLK_a, L1 = SDLK_q, R1 = SDLK_w, Sel = SDLK_BACKSPACE, Start = SDLK_RETURN;

struct Rig {
    std::unique_ptr<Engine> engine{new Engine};
    Input input;
    App app{*engine};
    Uint32 clock = 1000;
    Canvas canvas;
    int phazed = -1;

    Rig() {
        CHECK(app.session().addTrack(TrackKind::Phazed));
        phazed = app.project().trackCount() - 1;
        app.session().setEffect(0, 0, EffectKind::Tape);
        app.session().setEffect(0, 1, EffectKind::Delay);
        frames(50); // (what was set up is a step of undo of its own, before anything here)
    }
    Session& session() { return app.session(); }
    Project& project() { return app.project(); }
    void key(SDL_Keycode code, bool down) {
        SDL_Event event = {};
        event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        event.key.keysym.sym = code;
        ButtonEvent press;
        if (input.handle(event, press)) app.onButton(press, input);
    }
    void tap(SDL_Keycode code, int times = 1) {
        for (int i = 0; i < times; ++i) key(code, true), frames(1), key(code, false), frames(1);
    }
    void frames(int count) {
        for (int i = 0; i < count; ++i) {
            clock += 16;
            app.update(input, clock);
            std::vector<float> out(2 * 256);
            engine->render(out.data(), 256);
        }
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
    SynthScreen& device(int m) {
        project().track = phazed;
        session().view = View::Device;
        frames(1);
        app.phazed().goTo(0, SynthScreen::kFirstMacro + m);
        frames(1);
        return app.phazed();
    }
    FxScreen& fx(int row, int column) {
        project().track = 0;
        session().view = View::Effects;
        frames(1);
        app.fx().goTo(row, column);
        frames(1);
        return app.fx();
    }
    AutoEditor& lane() { return app.phazed().lane(); }
    float step(int track, int lane, int index) { return project().tracks[track].automation.has(0) ? project().tracks[track].automation[0][lane][index] : kAutoNone; }
    int written(int track, int lane) {
        int n = 0;
        for (int i = 0; i < kAutoSteps; ++i) n += step(track, lane, i) >= 0.f;
        return n;
    }
    void undo() { key(Sel, true), tap(B), key(Sel, false), frames(1); }
    void rest() { frames(50); } // (0.8 s: a burst of edits ends)
    void draw() {
        frames(1);
        canvas.clear();
        app.draw(canvas.r, *canvas.fonts);
    }
};

bool near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

// ---- the lane interface -------------------------------------------------------------------------

void testTheLaneInterface() {
    Rig rig;
    const Project& p = rig.project();
    const int t = rig.phazed;
    char text[48];
    // A macro: its synth's name, the knob where the macro is, the synth's own reading.
    const LaneAddress tone = trackLane(t, 0, 0);
    CHECK(laneThere(p, tone));
    laneName(p, tone, text, sizeof text);
    CHECK(std::strcmp(text, "TONE") == 0);
    CHECK(near(laneKnob(p, tone), p.tracks[t].macro[0]));
    CHECK(laneChoices(p, tone) == 0);
    // An effect's setting: the effect's name for it and its slot; a choice says how many.
    const LaneAddress time = trackLane(0, 0, autoLaneOfEffect(1, 0));
    laneName(p, time, text, sizeof text);
    CHECK(std::strstr(text, "FX 2") != nullptr);
    CHECK(laneChoices(p, time) == effectChoices(EffectKind::Delay, 0) && laneChoices(p, time) > 1);
    laneValueText(p, time, 0.01f, text, sizeof text);
    char own[48];
    effectParamText(EffectKind::Delay, 0, 0.01f, own, sizeof own, p.tracks[0].effects[1].param);
    CHECK(std::strcmp(text, own) == 0);
    // A send: every track has it. An empty slot's setting, a macro on a drum track, a track not there, or no store: none.
    CHECK(laneThere(p, trackLane(0, 0, autoLaneOfSend(1))));
    laneName(p, trackLane(0, 0, autoLaneOfSend(0)), text, sizeof text);
    CHECK(std::strcmp(text, "ECHO SEND") == 0);
    CHECK(!laneThere(p, trackLane(0, 0, autoLaneOfEffect(2, 0))));
    CHECK(!laneThere(p, trackLane(0, 0, 0)));
    CHECK(!laneThere(p, trackLane(5, 0, autoLaneOfSend(0))));
    CHECK(!laneThere(p, trackLane(-1, 0, autoLaneOfSend(0))));
    CHECK(!laneThere(p, LaneAddress()));
    // The bars: the cell's own, then its FILL where it has one on.
    int bars[9];
    CHECK(laneBars(p, tone, bars, 9) == 1 && bars[0] == 0);
    rig.session().setCellBars(t, 0, 2);
    CHECK(laneBars(p, tone, bars, 9) == 2 && bars[1] == 1);
    rig.project().tracks[t].fill[0] = kFillOn;
    CHECK(laneBars(p, tone, bars, 9) == 3 && bars[2] == kFillSlot);
    rig.project().tracks[t].fill[0] = kFillNone;
    // Written and read back through the Session, and emptied.
    laneWrite(rig.session(), tone, 17, 0.25f);
    CHECK(near(laneStep(p, tone, 17), 0.25f) && near(rig.step(t, 0, 17), 0.25f));
    laneWrite(rig.session(), tone, 17, -1.f);
    CHECK(laneStep(p, tone, 17) < 0.f);
    laneWrite(rig.session(), tone, 3, 2.f); // held to 1
    CHECK(near(laneStep(p, tone, 3), 1.f));
    laneClear(rig.session(), tone);
    CHECK(rig.written(t, 0) == 0);
    // Nothing plays while stopped.
    CHECK(lanePlaying(p, tone) == -1);
}

// ---- opening it -----------------------------------------------------------------------------------

void testATapOpensAndGoesBack() {
    Rig rig;
    const int t = rig.phazed;
    SynthScreen& s = rig.device(2);
    const int undoBefore = rig.session().undoSteps();
    const std::string before = songText(rig.project());
    rig.tap(A);
    CHECK(s.lane().isOpen());
    CHECK(s.lane().at() == trackLane(t, 0, 2));
    CHECK(s.lane().index() == 0);
    // Looking writes nothing: the cursor about, the bars, the dice not pressed.
    rig.tap(SDLK_RIGHT, 5);
    rig.tap(SDLK_LEFT, 2);
    rig.tap(L1), rig.tap(R1);
    CHECK(s.lane().step() == 3);
    rig.stick(1.f, 0.f), rig.frames(5), rig.stick(0.f, 0.f), rig.frames(1);
    CHECK(s.lane().step() > 3);
    rig.tap(A); // back
    CHECK(!s.lane().isOpen());
    rig.rest();
    CHECK(rig.session().undoSteps() == undoBefore);
    CHECK(songText(rig.project()) == before);
    CHECK(!rig.session().hasAutomation(t, 0, 2));
    CHECK(s.cursor() == SynthScreen::kFirstMacro + 2); // back on the knob
    // A held and let go after a while is no tap: A held is "grab and turn".
    rig.key(A, true), rig.frames(30), rig.key(A, false), rig.frames(1);
    CHECK(!s.lane().isOpen());
    // A held and the knob turned (D-pad or stick): no tap.
    rig.key(A, true), rig.tap(SDLK_UP), rig.key(A, false), rig.frames(1);
    CHECK(!s.lane().isOpen());
    rig.key(A, true), rig.frames(1), rig.stick(0.f, -1.f), rig.frames(2), rig.stick(0.f, 0.f), rig.key(A, false), rig.frames(1);
    CHECK(!s.lane().isOpen());
    // Not off a macro: PRESET, ADVANCED.
    s.goTo(0, SynthScreen::kPreset);
    rig.frames(1);
    rig.tap(A);
    CHECK(!s.lane().isOpen());
    // X held on a macro is its MOD as ever, and Y does what it did.
    s.goTo(0, SynthScreen::kFirstMacro);
    rig.frames(1);
    rig.key(X, true), rig.frames(1);
    rig.tap(A);
    rig.key(X, false), rig.frames(1);
    CHECK(!s.lane().isOpen());
    // Another tab shuts it (back on the knob when the tab comes back).
    rig.tap(A);
    CHECK(s.lane().isOpen());
    rig.tap(SDLK_2); // R2: FX
    rig.frames(2);
    rig.tap(SDLK_1); // L2: back to INST
    rig.frames(2);
    CHECK(!s.lane().isOpen());
    // Another track picked while it is open shuts it.
    rig.tap(A);
    CHECK(s.lane().isOpen());
    rig.project().track = 0;
    rig.frames(1);
    rig.project().track = t;
    rig.frames(1);
    CHECK(!s.lane().isOpen());
    // ...and so does another scene, with the screen still up.
    rig.tap(A);
    CHECK(s.lane().isOpen());
    rig.project().scene = 1;
    rig.frames(1);
    CHECK(!s.lane().isOpen());
    rig.project().scene = 0;
    rig.frames(1);
}

void testOpensOnFx() {
    Rig rig;
    // A setting of the TAPE in slot 1: its lane.
    FxScreen& f = rig.fx(0, 2);
    rig.tap(A);
    CHECK(f.lane().isOpen() && f.lane().at() == trackLane(0, 0, autoLaneOfEffect(0, 1)));
    rig.tap(A);
    CHECK(!f.lane().isOpen());
    // A send.
    rig.fx(FxScreen::kSendsRow, 2);
    rig.tap(A);
    CHECK(f.lane().isOpen() && f.lane().at() == trackLane(0, 0, autoLaneOfSend(1)));
    rig.tap(A);
    // A + RIGHT on a dial switches the TYPE: no tap.
    rig.fx(1, 1);
    rig.key(A, true), rig.tap(SDLK_RIGHT), rig.key(A, false), rig.frames(1);
    CHECK(!f.lane().isOpen());
    // The list (A there is the list of effects), a bus's setting and the master's: nothing automated there yet.
    rig.fx(0, 0);
    rig.tap(A);
    CHECK(!f.lane().isOpen());
    rig.fx(FxScreen::kBusRow, 1);
    CHECK(f.laneHere().store == LaneStore::None);
    rig.tap(A);
    CHECK(!f.lane().isOpen());
    rig.fx(FxScreen::kMasterRow, 1);
    rig.tap(A);
    CHECK(!f.lane().isOpen());
    // L1 / R1 in the editor are its bars, not the track.
    rig.fx(0, 1);
    rig.tap(A);
    rig.tap(R1);
    CHECK(f.lane().isOpen() && rig.project().track == 0);
    // Another scene shuts it; so does another tab.
    rig.project().scene = 1;
    rig.frames(1);
    CHECK(!f.lane().isOpen());
    rig.project().scene = 0;
    rig.frames(1);
    rig.tap(A);
    CHECK(f.lane().isOpen());
    rig.tap(SDLK_2); // R2: MOD
    rig.frames(2);
    rig.tap(SDLK_1); // L2: back to FX
    rig.frames(2);
    CHECK(!f.lane().isOpen());
}

// ---- editing --------------------------------------------------------------------------------------

void testTurnAndEmpty() {
    Rig rig;
    const int t = rig.phazed;
    rig.project().tracks[t].macro[1] = 0.42f;
    SynthScreen& s = rig.device(1);
    rig.tap(A);
    rig.tap(SDLK_RIGHT, 3);
    // The first push writes it at the knob's value and moves it a twentieth, landing on them.
    rig.tap(SDLK_UP);
    CHECK(near(rig.step(t, 1, 3), 0.45f));
    rig.tap(SDLK_UP);
    CHECK(near(rig.step(t, 1, 3), 0.5f));
    rig.tap(SDLK_DOWN, 3);
    CHECK(near(rig.step(t, 1, 3), 0.35f));
    CHECK(rig.written(t, 1) == 1);
    CHECK(near(s.lane().shown(3), 0.35f) && near(s.lane().shown(4), 0.42f)); // (an empty step shows the knob)
    // It stops at the ends.
    rig.tap(SDLK_DOWN, 10);
    CHECK(near(rig.step(t, 1, 3), 0.f));
    rig.tap(SDLK_UP, 30);
    CHECK(near(rig.step(t, 1, 3), 1.f));
    // An empty step pushed down starts from the knob too.
    rig.tap(SDLK_RIGHT);
    rig.tap(SDLK_DOWN);
    CHECK(near(rig.step(t, 1, 4), 0.4f));
    // The engine was told.
    CHECK(rig.session().hasAutomation(t, 0, 1));
    // B empties the step: back to the knob.
    rig.tap(B);
    CHECK(rig.step(t, 1, 4) < 0.f && rig.written(t, 1) == 1);
    // The stick up turns smoothly, from the knob on an empty step.
    rig.tap(SDLK_RIGHT);
    rig.stick(0.f, -1.f), rig.frames(10), rig.stick(0.f, 0.f), rig.frames(1);
    CHECK(rig.step(t, 1, 5) > 0.42f + 0.05f && rig.step(t, 1, 5) < 0.9f);
    // The knob itself never moved.
    CHECK(near(rig.project().tracks[t].macro[1], 0.42f));
}

void testAChoiceClicks() {
    Rig rig;
    FxScreen& f = rig.fx(1, 1); // DELAY's TIME
    rig.tap(A);
    CHECK(f.lane().isOpen());
    const int count = effectChoices(EffectKind::Delay, 0);
    const int lane = autoLaneOfEffect(1, 0);
    const float knob = rig.project().tracks[0].effects[1].param[0];
    const int at = static_cast<int>(knob * count);
    rig.tap(SDLK_UP);
    CHECK(near(rig.step(0, lane, 0), (static_cast<float>(at + 1) + 0.5f) / count));
    rig.tap(SDLK_DOWN, 2);
    CHECK(near(rig.step(0, lane, 0), (static_cast<float>(at - 1) + 0.5f) / count));
}

void testATwoBarCell() {
    Rig rig;
    const int t = rig.phazed;
    rig.session().setCellBars(t, 0, 2);
    rig.project().tracks[t].fill[0] = kFillOn;
    rig.device(0);
    rig.tap(A);
    AutoEditor& e = rig.lane();
    CHECK(e.barsShown() == 3); // two bars and the FILL
    rig.tap(SDLK_RIGHT, 15);
    CHECK(e.bar() == 0 && e.step() == 15);
    rig.tap(SDLK_RIGHT); // over the bar line
    CHECK(e.bar() == 1 && e.step() == 0 && e.index() == 16);
    rig.tap(SDLK_UP);
    CHECK(rig.step(t, 0, 16) >= 0.f);
    rig.tap(R1); // the FILL, kept in the eighth bar
    CHECK(e.bar() == kFillSlot && e.step() == 0);
    rig.tap(SDLK_UP);
    CHECK(rig.step(t, 0, kFillSlot * kSteps) >= 0.f);
    rig.tap(R1); // the end stops
    CHECK(e.bar() == kFillSlot);
    rig.tap(SDLK_RIGHT, 20);
    CHECK(e.step() == 15);
    rig.tap(L1, 2);
    CHECK(e.bar() == 0 && e.step() == 15);
    rig.tap(SDLK_LEFT, 20);
    CHECK(e.bar() == 0 && e.step() == 0);
    rig.tap(SDLK_LEFT); // the start stops
    CHECK(e.bar() == 0 && e.step() == 0);
    // It opens on the bar the grids are on.
    rig.tap(A);
    rig.project().bar = 1;
    rig.tap(A);
    CHECK(e.isOpen() && e.bar() == 1);
}

// ---- drawing with the pen ---------------------------------------------------------------------------

void testThePen() {
    Rig rig;
    const int t = rig.phazed;
    rig.project().tracks[t].macro[0] = 0.5f;
    rig.device(0);
    rig.tap(A);
    AutoEditor& e = rig.lane();
    const int undoBefore = rig.session().undoSteps();
    // Hold A + the stick across: a line at the step's value, every step it passes.
    rig.key(A, true), rig.frames(1);
    CHECK(e.drawing());
    rig.stick(1.f, 0.f);
    for (int i = 0; i < 40 && e.step() < 6; ++i) rig.frames(1);
    rig.stick(0.f, 0.f), rig.frames(1);
    const int reached = e.step();
    CHECK(reached >= 6);
    for (int i = 0; i <= reached; ++i) CHECK(near(rig.step(t, 0, i), 0.5f));
    CHECK(rig.step(t, 0, reached + 1) < 0.f);
    // A rest of more than 0.7 s with A still held, then a ramp: the stick on the slant, up and across.
    rig.frames(60);
    rig.stick(1.f, -1.f);
    for (int i = 0; i < 60 && e.step() < 14; ++i) rig.frames(1);
    rig.stick(0.f, 0.f), rig.frames(1);
    rig.key(A, false), rig.frames(1);
    CHECK(e.isOpen()); // (a pass, not a tap)
    CHECK(!e.drawing());
    bool rising = true;
    for (int i = reached + 1; i < e.step(); ++i) rising = rising && rig.step(t, 0, i) >= rig.step(t, 0, i - 1);
    CHECK(rising && rig.step(t, 0, e.step()) > 0.6f);
    rig.rest();
    // The whole pass is ONE step of undo, rest and all.
    CHECK(rig.session().undoSteps() == undoBefore + 1);
    rig.undo();
    CHECK(rig.written(t, 0) == 0);
    // A held + LEFT / RIGHT carries the pen, step by step (exact).
    e.goTo(0, 0);
    rig.key(A, true), rig.frames(1);
    rig.tap(SDLK_UP); // 0.55
    rig.tap(SDLK_RIGHT, 3);
    rig.key(A, false), rig.frames(1);
    for (int i = 0; i <= 3; ++i) CHECK(near(rig.step(t, 0, i), 0.55f));
    CHECK(e.isOpen());
    rig.rest();
    // B with A held: the lane as A found it, and A spent (its let go is no tap).
    const int before = rig.written(t, 0);
    rig.key(A, true), rig.frames(1);
    rig.stick(1.f, 1.f);
    rig.frames(8);
    rig.stick(0.f, 0.f), rig.frames(1);
    CHECK(rig.written(t, 0) > before);
    rig.tap(B);
    CHECK(rig.written(t, 0) == before && !e.drawing());
    for (int i = 0; i <= 3; ++i) CHECK(near(rig.step(t, 0, i), 0.55f));
    rig.key(A, false), rig.frames(1);
    CHECK(e.isOpen());
}

// ---- deleting, undo, dice --------------------------------------------------------------------------

void testHoldBDeletesTheLane() {
    Rig rig;
    const int t = rig.phazed;
    rig.device(3);
    rig.tap(A);
    AutoEditor& e = rig.lane();
    for (int i = 0; i < 6; ++i) rig.tap(SDLK_UP), rig.tap(SDLK_RIGHT);
    CHECK(rig.written(t, 3) == 6);
    rig.rest();
    const int undoBefore = rig.session().undoSteps();
    // A tap of B: only the step under the cursor (an empty one: nothing).
    rig.tap(SDLK_LEFT);
    rig.tap(B);
    CHECK(rig.written(t, 3) == 5);
    rig.rest();
    CHECK(rig.session().undoSteps() == undoBefore + 1);
    // Held, the bar fills; at half a second the lane is emptied.
    rig.tap(SDLK_LEFT);
    rig.key(B, true);
    rig.frames(15);
    CHECK(e.deletePart() > 0.3f && e.deletePart() < 1.f && rig.written(t, 3) == 4);
    rig.frames(25);
    CHECK(rig.written(t, 3) == 0 && e.deletePart() == 0.f);
    rig.key(B, false), rig.frames(1);
    CHECK(e.isOpen());
    rig.rest();
    // The hold (the step its press emptied and the lane) is one step of undo: SEL + B brings back all of it.
    CHECK(rig.session().undoSteps() == undoBefore + 2);
    rig.undo();
    CHECK(rig.written(t, 3) == 5);
    // Let go early: only the step.
    rig.rest();
    e.goTo(0, 0);
    rig.key(B, true), rig.frames(10), rig.key(B, false), rig.frames(40);
    CHECK(rig.written(t, 3) == 4);
    // Another press calls the hold off.
    rig.key(B, true), rig.frames(10);
    rig.tap(SDLK_RIGHT);
    rig.frames(40);
    rig.key(B, false), rig.frames(1);
    CHECK(rig.written(t, 3) == 4);
}

void testUndoAGestureAtATime() {
    Rig rig;
    const int t = rig.phazed;
    rig.device(0);
    rig.tap(A);
    const int undoBefore = rig.session().undoSteps();
    // Two passes, close together: two steps (the second pass closes the first).
    rig.key(A, true), rig.tap(SDLK_UP), rig.key(A, false), rig.frames(1);
    rig.key(A, true), rig.tap(SDLK_RIGHT), rig.tap(SDLK_UP), rig.key(A, false), rig.frames(1);
    rig.rest();
    CHECK(rig.session().undoSteps() == undoBefore + 2);
    rig.undo();
    CHECK(rig.written(t, 0) == 1);
    rig.undo();
    CHECK(rig.written(t, 0) == 0);
    // A pass let go ends its step: a push straight after it is a step of its own.
    rig.rest();
    const int pass = rig.session().undoSteps();
    rig.key(A, true), rig.tap(SDLK_UP), rig.key(A, false), rig.frames(1);
    rig.tap(SDLK_RIGHT), rig.tap(SDLK_UP);
    rig.rest();
    CHECK(rig.session().undoSteps() == pass + 2);
    rig.undo(), rig.undo();
    CHECK(rig.written(t, 0) == 0);
    // The dice: every step of the bar shown, one step of undo.
    rig.rest();
    const int dice = rig.session().undoSteps();
    rig.tap(Y);
    CHECK(rig.written(t, 0) == kSteps);
    rig.rest();
    CHECK(rig.session().undoSteps() == dice + 1);
    bool differ = false;
    for (int i = 1; i < kSteps; ++i) differ = differ || rig.step(t, 0, i) != rig.step(t, 0, 0);
    CHECK(differ);
    rig.undo();
    CHECK(rig.written(t, 0) == 0);
    // Rolled straight after a push: still its own step.
    rig.rest();
    const int pushed = rig.session().undoSteps();
    rig.tap(SDLK_UP), rig.tap(Y);
    rig.rest();
    CHECK(rig.session().undoSteps() == pushed + 2);
}

// ---- playing, and what is drawn ---------------------------------------------------------------------

void testThePlayingStepIsDrawn() {
    Rig rig;
    const int t = rig.phazed;
    rig.device(0);
    rig.tap(A);
    AutoEditor& e = rig.lane();
    rig.tap(Start); // START plays from the editor
    rig.frames(20);
    CHECK(rig.project().playing);
    const int playing = lanePlaying(rig.project(), e.at());
    CHECK(playing >= 0 && playing < kSteps && playing == rig.project().playStep); // (a cell of one bar)
    rig.draw();
    const int col = playing % kSteps;
    CHECK(rig.canvas.is(AutoEditor::kLaneX + col * AutoEditor::kColW + AutoEditor::kColW / 2, AutoEditor::kLaneY + 4, ui::kPurple));
    rig.frames(30); // it moves
    const int later = lanePlaying(rig.project(), e.at());
    CHECK(later != playing);
    rig.draw();
    CHECK(rig.canvas.is(AutoEditor::kLaneX + (later % kSteps) * AutoEditor::kColW + AutoEditor::kColW / 2, AutoEditor::kLaneY + 4, ui::kPurple));
    CHECK(!rig.canvas.is(AutoEditor::kLaneX + col * AutoEditor::kColW + AutoEditor::kColW / 2, AutoEditor::kLaneY + 4, ui::kPurple) || col == later % kSteps);
    rig.tap(Start);
    CHECK(!rig.project().playing && e.isOpen());
    (void)t;
}

void testWhatIsDrawn() {
    Rig rig;
    const int t = rig.phazed;
    rig.project().tracks[t].macro[0] = 0.5f;
    rig.device(0);
    rig.tap(A);
    AutoEditor& e = rig.lane();
    rig.tap(SDLK_RIGHT, 2);
    rig.tap(SDLK_UP, 6); // 0.8 on step 3
    e.goTo(0, 9);
    rig.draw();
    // Every hint fits, with either help, on a cell of one bar and of two (L1 / R1 said).
    for (int bars = 1; bars <= 2; ++bars) {
        rig.session().setCellBars(t, 0, bars);
        for (int menu = 0; menu < 2; ++menu) {
            ui::gHelpHint = menu ? "MENU: HELP" : "HLD SEL: HELP";
            rig.draw();
            if (ui::gHintsOver != 0.f) std::printf("    the lane, %d bar(s), help %d: %.0f over\n", bars, menu, static_cast<double>(ui::gHintsOver));
            CHECK(ui::gHintsOver == 0.f);
        }
    }
    rig.session().setCellBars(t, 0, 1);
    ui::gHelpHint = "MENU: HELP";
    rig.draw();
    // A written step: a purple bar from the foot; an empty one: a dim line at the knob, nothing purple.
    const int x2 = AutoEditor::kLaneX + 2 * AutoEditor::kColW + AutoEditor::kColW / 2;
    const int foot = AutoEditor::kLaneY + AutoEditor::kLaneH - 3;
    CHECK(rig.canvas.is(x2, foot, ui::kPurple));
    CHECK(rig.canvas.is(x2, AutoEditor::kLaneY + AutoEditor::kLaneH / 3, ui::kPurple));
    const int x5 = AutoEditor::kLaneX + 5 * AutoEditor::kColW + AutoEditor::kColW / 2;
    CHECK(!rig.canvas.is(x5, foot, ui::kPurple));
    int dimAt = -1;
    for (int y = AutoEditor::kLaneY; y < AutoEditor::kLaneY + AutoEditor::kLaneH; ++y)
        if (rig.canvas.is(x5, y, ui::kDim)) dimAt = y;
    const int middle = AutoEditor::kLaneY + 10 + (AutoEditor::kLaneH - 12) / 2;
    CHECK(dimAt > middle - 4 && dimAt < middle + 4);
    // The cursor's column outlined teal; A held: brass.
    const int x9 = AutoEditor::kLaneX + 9 * AutoEditor::kColW;
    CHECK(rig.canvas.is(x9, AutoEditor::kLaneY + 100, ui::kTeal));
    rig.key(A, true);
    rig.draw();
    CHECK(rig.canvas.is(x9, AutoEditor::kLaneY + 100, ui::kBrass));
    CHECK(ui::gHintsOver == 0.f);
    rig.frames(30), rig.key(A, false), rig.frames(1); // (held past a tap: nothing done, it stays)
    CHECK(e.isOpen());
    // B held: the bar along the foot, red.
    rig.key(B, true), rig.frames(10);
    rig.draw();
    CHECK(rig.canvas.is(AutoEditor::kLaneX + 4, AutoEditor::kLaneY + AutoEditor::kLaneH - 3, ui::kStop));
    CHECK(ui::gHintsOver == 0.f);
    rig.key(B, false), rig.frames(1);
    // The knob's own bars and the FX dials still fit their hints with "A lane" in them.
    rig.tap(A); // back
    CHECK(!e.isOpen());
    rig.draw();
    if (ui::gHintsOver != 0.f) std::printf("    macro: %.0f over\n", static_cast<double>(ui::gHintsOver));
    CHECK(ui::gHintsOver == 0.f);
    for (int column = 1; column <= 4; ++column) {
        rig.fx(0, column);
        rig.draw();
        if (ui::gHintsOver != 0.f) std::printf("    FX dial %d: %.0f over\n", column, static_cast<double>(ui::gHintsOver));
        CHECK(ui::gHintsOver == 0.f);
    }
    for (int column = 1; column <= 2; ++column) {
        rig.fx(FxScreen::kSendsRow, column);
        rig.draw();
        if (ui::gHintsOver != 0.f) std::printf("    send %d: %.0f over\n", column, static_cast<double>(ui::gHintsOver));
        CHECK(ui::gHintsOver == 0.f);
    }
}

} // namespace

int main() {
    SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
    testTheLaneInterface();
    testATapOpensAndGoesBack();
    testOpensOnFx();
    testTurnAndEmpty();
    testAChoiceClicks();
    testATwoBarCell();
    testThePen();
    testHoldBDeletesTheLane();
    testUndoAGestureAtATime();
    testThePlayingStepIsDrawn();
    testWhatIsDrawn();
    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("the automation step editor: tests passed\n");
    return 0;
}
