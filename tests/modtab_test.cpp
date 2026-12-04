// THE MOD TAB (app/mod_screen.hpp; docs/plans/modulation-plan.md, section 7, batch 5): a tab after FX
// with both of a track's MODs. The tabs and the top bar's room; the list and its settings; the list
// of targets (A held: only tries, let go aims, B calls it off, another track or screen calls it
// off); each setting turned, its ends, B's usual value; a STEPPER's row written by hand in one grip,
// SLEW and CHANCE; the dice; hold B deletes; L1 / R1; X held runs a MOD while stopped; undo; the
// hints at 0 over in every place; and what is DRAWN (tests/canvas.hpp): the dot at now on the shape
// while the song plays and none when stopped, the step playing lit, the cursor's step.
//
//   modtab_test            all of it
//   modtab_test --print    also the top bar's figures

#include <SDL.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <strings.h>
#include <memory>
#include <vector>

#include "apotheca/engine.hpp"
#include "app.hpp"
#include "canvas.hpp"
#include "mod_knob.hpp"
#include "mod_screen.hpp"
#include "mods.hpp"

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

bool printing = false;

const SDL_Keycode X = SDLK_s, A = SDLK_x, B = SDLK_z, Y = SDLK_a, L1 = SDLK_q, R1 = SDLK_w, L2 = SDLK_1, R2 = SDLK_2;
const SDL_Keycode UP = SDLK_UP, DOWN = SDLK_DOWN, LEFT = SDLK_LEFT, RIGHT = SDLK_RIGHT, START = SDLK_RETURN, SELECT = SDLK_BACKSPACE;
const SDL_Keycode StickUp = SDLK_i, StickDown = SDLK_k;
using S = ModScreen;

struct Rig {
    std::unique_ptr<Engine> engine{new Engine};
    Input input;
    App app{*engine};
    Uint32 clock = 1000;
    Canvas canvas;
    int phazed = -1, fm6 = -1;

    Rig() {
        CHECK(app.session().addTrack(TrackKind::Phazed));
        phazed = app.project().trackCount() - 1;
        CHECK(app.session().addTrack(TrackKind::Fm6));
        fm6 = app.project().trackCount() - 1;
        frames(2);
    }
    Session& session() { return app.session(); }
    Project& project() { return app.project(); }
    ModScreen& tab() { return app.mods(); }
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
    // The MOD tab on `track`, the cursor at (row, column).
    ModScreen& at(int track, int row, int column) {
        project().track = track;
        session().view = View::Mods;
        frames(1);
        tab().goTo(row, column);
        frames(1);
        return tab();
    }
    const ModSettings& mod(int track, int m) { return session().modData(track, m); }
    void draw() {
        canvas.clear();
        app.draw(canvas.r, *canvas.fonts);
        SDL_RenderPresent(canvas.r);
    }
    void undo() { key(SELECT, true), tap(B), key(SELECT, false), frames(2); }
    // How many pixels of a colour in a part of the screen.
    int count(int x, int y, int w, int h, SDL_Color c) const {
        int n = 0;
        for (int py = y; py < y + h; ++py)
            for (int px = x; px < x + w; ++px) n += canvas.is(px, py, c);
        return n;
    }
};

ModSettings lfo(int target, float depth = 0.5f) {
    ModSettings m = ModKnob::fresh(target);
    m.depth = depth;
    return m;
}

ModSettings stepper(int target) {
    ModSettings m = ModKnob::fresh(target);
    m.kind = kModStepper, m.depth = 0.5f, m.rate = kModRateStep, m.length = 4;
    for (int i = 0; i < kModSteps; ++i) m.steps[i] = i % 2 ? 0.5f : -0.5f;
    return m;
}

// ---- the tab and the top bar -----------------------------------------------------------------

void testTheTabAndTheTopBar() {
    Rig rig;
    rig.session().view = View::Effects;
    rig.tap(R2);
    CHECK(rig.session().view == View::Mods);
    rig.tap(R2);
    CHECK(rig.session().view == View::Device); // INST after MOD (owner, 2026-12-04: PADS and INST swapped)
    rig.tap(R2);
    CHECK(rig.session().view == View::Settings);
    rig.tap(L2);
    CHECK(rig.session().view == View::Device);
    rig.tap(L2);
    CHECK(rig.session().view == View::Mods);
    rig.tap(L2);
    CHECK(rig.session().view == View::Effects);
    rig.tap(L2);
    CHECK(rig.session().view == View::Pads); // PADS right of PTRN
    rig.tap(L2);
    CHECK(rig.session().view == View::Pattern);

    // Seven tabs in the top bar, at LARGE: the bar is a tight row, the same at every TEXT SIZE (textviews holds
    // that for every still). The tabs and the chips end where the screen's words begin, and those words keep room.
    Canvas c;
    const char* const* tabs = ui::kTabNames;
    // The instrument's tab reads INST (owner, 2026-11-28; it was DVICE), and every tab keeps its word.
    CHECK(std::strcmp(tabs[static_cast<int>(View::Device)], "INST") == 0);
    CHECK(std::strcmp(tabs[static_cast<int>(View::Pattern)], "PTRN") == 0 && std::strcmp(tabs[static_cast<int>(View::Pads)], "PADS") == 0 && std::strcmp(tabs[static_cast<int>(View::Settings)], "SET") == 0);
    // The order, left to right (owner, 2026-12-04: "put the PADS view directly next to the PTRN view (on the right)").
    const char* const order[7] = {"SONG", "PTRN", "PADS", "FX", "MOD", "INST", "SET"};
    for (int i = 0; i < 7; ++i) CHECK(std::strcmp(tabs[i], order[i]) == 0);
    CHECK(static_cast<int>(View::Pads) == static_cast<int>(View::Pattern) + 1 && static_cast<int>(View::Device) + 1 == static_cast<int>(View::Settings));
    for (int i = 0; i < 7; ++i) CHECK(std::strncmp(ui::kTabTags[i], "tab.", 4) == 0 && strcasecmp(ui::kTabTags[i] + 4, tabs[i]) == 0);
    for (int v = 0; v <= static_cast<int>(View::Settings); ++v) {
        c.clear();
        const ui::TopBar bar = ui::topBar(c.r, *c.fonts, static_cast<View>(v), "", rig.project());
        // The tab that is up is filled in its accent (teal on PTRN and FX: theme_test pins each), under its word.
        float x = 4.f + 8.f + c.fonts->small.width("L2") + 8.f + 4.f;
        for (int i = 0; i < v; ++i) x += c.fonts->small.width(tabs[i]) + 2.f * ui::kTabPad + 2.f;
        CHECK(c.is(static_cast<int>(x) + 1, 3, ui::tabAccent(static_cast<View>(v))));
        CHECK(bar.wordsX > x && bar.wordsRoom > 0.f);
    }
    // The room the words have: stopped, playing (the scene's blocks), and with WRITE on. A track's name
    // ("12 PHAZED") must fit stopped and playing; the longest a player can type is cut, as before.
    Project& p = rig.project();
    c.clear();
    const ui::TopBar stopped = ui::topBar(c.r, *c.fonts, View::Mods, "", p);
    p.playing = true, p.playScene = 0;
    c.clear();
    const ui::TopBar playing = ui::topBar(c.r, *c.fonts, View::Mods, "", p);
    p.writing = true;
    c.clear();
    const ui::TopBar writing = ui::topBar(c.r, *c.fonts, View::Mods, "", p);
    p.playing = false, p.writing = false;
    const float name = c.fonts->small.width("12 PHAZED"), mod = c.fonts->small.width("MOD") + 12.f;
    if (printing)
        std::printf("top bar: the words start at %.0f; room stopped %.0f, playing %.0f, playing with WRITE %.0f (\"12 PHAZED\" is %.0f; the tab took %.0f)\n",
                    static_cast<double>(stopped.wordsX), static_cast<double>(stopped.wordsRoom), static_cast<double>(playing.wordsRoom),
                    static_cast<double>(writing.wordsRoom), static_cast<double>(name), static_cast<double>(mod));
    CHECK(stopped.wordsRoom >= name && playing.wordsRoom >= name);
}

// ---- the list and its settings ------------------------------------------------------------------

void testTheListAndItsSettings() {
    Rig rig;
    const int t = rig.phazed;
    ModScreen& tab = rig.at(t, 0, 0);
    // Up / down go round the four lines; an OFF MOD has TARGET only, and its STEPS nothing.
    rig.tap(UP);
    CHECK(tab.cursorRow() == 3 && tab.cursorColumn() == 0);
    rig.tap(DOWN, 2);
    CHECK(tab.cursorRow() == 1);
    rig.tap(RIGHT);
    CHECK(tab.cursorColumn() == 0); // (an OFF MOD's STEPS: nothing to go into)
    rig.tap(UP);
    rig.tap(RIGHT);
    CHECK(tab.cursorColumn() == S::kTarget && tab.settings(0) == 1);
    rig.tap(DOWN);
    CHECK(tab.cursorColumn() == S::kTarget);
    rig.tap(LEFT);
    CHECK(tab.cursorColumn() == 0);
    // With a MOD on: five rows, the ends stop, RIGHT comes back to the one last used.
    CHECK(rig.session().setMod(t, 0, lfo(kModFirstMacro)));
    rig.tap(RIGHT);
    rig.tap(DOWN, 6);
    CHECK(tab.cursorColumn() == S::kMore);
    rig.tap(UP, 2);
    CHECK(tab.cursorColumn() == S::kDepth);
    rig.tap(LEFT);
    rig.tap(DOWN), rig.tap(UP);
    rig.tap(RIGHT);
    CHECK(tab.cursorColumn() == S::kDepth && tab.remembered(0) == S::kDepth);
    // The MOD goes OFF under the cursor (deleted elsewhere): the cursor is pulled in to TARGET.
    rig.session().setMod(t, 0, ModSettings());
    rig.frames(1);
    CHECK(tab.cursorColumn() == S::kTarget);
}

void testTurningEachSetting() {
    Rig rig;
    const int t = rig.phazed;
    rig.session().setMod(t, 0, lfo(kModFirstMacro, 0.25f));
    ModScreen& tab = rig.at(t, 0, S::kDepth);
    const auto turn = [&](SDL_Keycode d, int times) { rig.key(A, true), rig.frames(1), rig.tap(d, times), rig.key(A, false), rig.frames(1); };
    turn(UP, 3);
    CHECK(std::fabs(rig.mod(t, 0).depth - 0.28f) < 1e-5f);
    turn(DOWN, 130);
    CHECK(rig.mod(t, 0).depth == -1.f); // the end stops
    rig.tap(B);
    CHECK(rig.mod(t, 0).depth == 0.25f); // the usual
    // The stick with A held: smoothly, squared.
    rig.key(A, true), rig.key(StickUp, true), rig.frames(10), rig.key(StickUp, false), rig.key(A, false), rig.frames(1);
    const float d = rig.mod(t, 0).depth;
    CHECK(d > 0.4f && d < 0.7f);
    // RATE: a click a push, in the list's order, the ends stop; B: 1 BAR.
    tab.goTo(0, S::kRate);
    turn(UP, 1);
    CHECK(rig.mod(t, 0).rate == kModRateTwoBars);
    turn(UP, 20);
    CHECK(rig.mod(t, 0).rate == kModRateFree); // an LFO's last: FREE
    turn(DOWN, 1);
    CHECK(rig.mod(t, 0).rate == kModRateEightBars);
    turn(DOWN, 30);
    CHECK(rig.mod(t, 0).rate == kModRateHalfStep);
    rig.tap(B);
    CHECK(rig.mod(t, 0).rate == kModRateBar);
    // The stick with A held on a choice clicks, at the list's pace, never slides past.
    rig.key(A, true), rig.key(StickDown, true), rig.frames(1), rig.key(StickDown, false), rig.key(A, false), rig.frames(1);
    CHECK(rig.mod(t, 0).rate == kModRateHalf);
    rig.tap(B);
    // PHASE: quarters, the ends stop.
    tab.goTo(0, S::kMore);
    turn(UP, 6);
    CHECK(rig.mod(t, 0).phase == 3);
    rig.tap(B);
    CHECK(rig.mod(t, 0).phase == 0);
    // SHAPE: SINE ... DRIFT, STEPPER: the ends stop. A STEPPER whose row was never written comes in rolled.
    tab.goTo(0, S::kShape);
    turn(DOWN, 1);
    CHECK(rig.mod(t, 0).kind == kModLfo && rig.mod(t, 0).shape == kModSine);
    turn(UP, 6);
    CHECK(rig.mod(t, 0).kind == kModLfo && rig.mod(t, 0).shape == kModDrift);
    turn(UP, 3);
    CHECK(rig.mod(t, 0).kind == kModStepper);
    bool any = false;
    for (int i = 0; i < kModSteps; ++i) any = any || rig.mod(t, 0).steps[i] != 0.f;
    CHECK(any);
    // A STEPPER's fifth row is LENGTH, 1 to 16.
    tab.goTo(0, S::kMore);
    turn(DOWN, 20);
    CHECK(rig.mod(t, 0).length == 1);
    rig.tap(B);
    CHECK(rig.mod(t, 0).length == kModSteps);
    tab.goTo(0, S::kShape);
    rig.tap(B);
    CHECK(rig.mod(t, 0).kind == kModLfo && rig.mod(t, 0).shape == kModSine);
    // B on TARGET does nothing (hold B on the line deletes).
    tab.goTo(0, S::kTarget);
    rig.tap(B);
    CHECK(rig.mod(t, 0).kind == kModLfo && rig.mod(t, 0).target == kModFirstMacro);
}

// ---- the list of targets ------------------------------------------------------------------------

void testTheListOfTargets() {
    Rig rig;
    const int t = rig.phazed;
    rig.session().setEffect(t, 1, EffectKind::Filter);
    ModScreen& tab = rig.at(t, 0, S::kTarget);
    // What is offered on each line: what a MOD may move on this track, in order.
    int targets[8], count = 0;
    ModScreen::pickLineTargets(rig.project().tracks[t], S::kPickMacros, targets, &count);
    CHECK(count == 6 && targets[0] == 0 && targets[5] == 5); // (CHORUS and OCTAVE are choices)
    ModScreen::pickLineTargets(rig.project().tracks[t], S::kPickFx1, targets, &count);
    CHECK(count == 0);
    ModScreen::pickLineTargets(rig.project().tracks[t], S::kPickFx2, targets, &count);
    CHECK(count == 3 && targets[0] == kModFirstEffect + 4); // FILTER: CUTOFF, RESONANCE, MIX (TYPE a choice)
    ModScreen::pickLineTargets(rig.project().tracks[t], S::kPickSends, targets, &count);
    CHECK(count == 2 && targets[1] == kModFirstSend + 1);
    ModScreen::pickLineTargets(rig.project().tracks[t], S::kPickMixer, targets, &count);
    CHECK(count == 2 && targets[0] == kModTargetLevel && targets[1] == kModTargetPan); // (batch 8: every track)
    ModScreen::pickLineTargets(rig.project().tracks[0], S::kPickMixer, targets, &count);
    CHECK(count == 2); // the drums too
    char said[40];
    ModScreen::targetText(rig.project().tracks[t], kModTargetLevel, said, sizeof said);
    CHECK(std::strcmp(said, "LEVEL") == 0);
    ModScreen::targetText(rig.project().tracks[t], kModTargetPan, said, sizeof said);
    CHECK(std::strcmp(said, "PAN") == 0);
    // A held: the list opens on the first line with something; up / down skip what has nothing; nothing kept yet.
    rig.key(A, true), rig.frames(1);
    CHECK(tab.picking() && tab.pickLine() == S::kPickMacros && tab.pickItem() == 0);
    rig.tap(DOWN);
    CHECK(tab.pickLine() == S::kPickFx2 && tab.pickItem() == 0);
    rig.tap(RIGHT, 5);
    CHECK(tab.pickItem() == 2); // the end stops
    rig.tap(UP);
    CHECK(tab.pickLine() == S::kPickMacros && tab.pickItem() == 2); // the place kept where it can be
    rig.tap(DOWN, 4);
    CHECK(tab.pickLine() == S::kPickMixer && tab.pickItem() == 1); // MIXER, the last line: PAN (the end stops)
    rig.tap(UP);
    CHECK(tab.pickLine() == S::kPickSends && tab.pickItem() == 1);
    CHECK(rig.mod(t, 0).kind == kModOff); // only tried: nothing in the song yet
    rig.key(A, false), rig.frames(1);
    // Let go: aimed there, an OFF MOD made as the knob's first (call C).
    CHECK(!tab.picking());
    ModSettings made = ModKnob::fresh(kModFirstSend + 1);
    CHECK(std::memcmp(&rig.mod(t, 0), &made, sizeof made) == 0);
    // Opened again: on its own target. Moved and B with A held: as it was, and A does nothing more.
    rig.key(A, true), rig.frames(1);
    CHECK(tab.pickLine() == S::kPickSends && tab.pickItem() == 1);
    rig.tap(UP);
    rig.tap(B);
    CHECK(!tab.picking());
    rig.key(A, false), rig.frames(1);
    CHECK(rig.mod(t, 0).target == kModFirstSend + 1);
    // Another target for a MOD that is on keeps the rest of it.
    ModSettings tuned = rig.mod(t, 0);
    tuned.depth = -0.7f, tuned.rate = kModRateHalf;
    rig.session().setMod(t, 0, tuned);
    rig.key(A, true), rig.frames(1);
    rig.tap(UP);
    rig.key(A, false), rig.frames(1);
    CHECK(rig.mod(t, 0).target == kModFirstEffect + 5 && rig.mod(t, 0).depth == -0.7f && rig.mod(t, 0).rate == kModRateHalf);
    // A held on the MOD's own line in the list opens it too; on its STEPS it does not.
    tab.goTo(0, 0);
    rig.key(A, true), rig.frames(1);
    CHECK(tab.picking());
    // Another screen up while A is held: called off (nothing without a let go that was seen).
    rig.tap(RIGHT);
    rig.session().view = View::Effects;
    rig.frames(1);
    rig.key(A, false), rig.frames(1);
    rig.session().view = View::Mods;
    rig.frames(1);
    CHECK(!tab.picking() && rig.mod(t, 0).target == kModFirstEffect + 5);
    tab.goTo(1, 0);
    rig.key(A, true), rig.frames(1);
    CHECK(!tab.picking());
    rig.key(A, false), rig.frames(1);
    // Another track while A is held (L1 / R1): called off.
    tab.goTo(0, 0);
    rig.key(A, true), rig.frames(1);
    rig.tap(DOWN);
    rig.tap(R1);
    CHECK(!tab.picking() && rig.project().track == t + 1);
    rig.key(A, false), rig.frames(1);
    CHECK(rig.mod(t, 0).target == kModFirstEffect + 5 && rig.mod(t + 1, 0).kind == kModOff);
    // Another track up by some other way while A is held (not L1 / R1): called off too.
    rig.at(t, 0, 0);
    rig.key(A, true), rig.frames(1);
    CHECK(rig.tab().picking());
    rig.project().track = rig.fm6;
    rig.frames(1);
    CHECK(!rig.tab().picking());
    rig.key(A, false), rig.frames(1);
    CHECK(rig.mod(rig.fm6, 0).kind == kModOff);
    // The drum track: no macros, so the list opens on the sends.
    rig.at(0, 2, S::kTarget);
    rig.key(A, true), rig.frames(1);
    CHECK(rig.tab().pickLine() == S::kPickSends);
    rig.tap(UP);
    CHECK(rig.tab().pickLine() == S::kPickSends); // (nothing above it has anything)
    rig.key(A, false), rig.frames(1);
    CHECK(rig.mod(0, 1).kind == kModLfo && rig.mod(0, 1).target == kModFirstSend);
}

// ---- a STEPPER's row ----------------------------------------------------------------------------

void testTheRowWrittenByHand() {
    Rig rig;
    const int t = rig.phazed;
    ModSettings m = ModKnob::fresh(kModFirstSend);
    m.kind = kModStepper;
    rig.session().setMod(t, 1, m);
    ModScreen& tab = rig.at(t, 3, 0);
    rig.tap(RIGHT);
    CHECK(tab.cursorColumn() == S::kFirstStep);
    // In one grip: UP twice, RIGHT, DOWN once, RIGHT, UP 20 (the end stops at +100%).
    rig.key(A, true), rig.frames(1);
    rig.tap(UP, 2);
    rig.tap(RIGHT);
    rig.tap(DOWN);
    rig.tap(RIGHT);
    rig.tap(UP, 25);
    rig.tap(LEFT, 5);
    CHECK(tab.cursorColumn() == S::kFirstStep); // (A held: the row's end stops, it does not leave it)
    rig.tap(RIGHT, 20);
    CHECK(tab.cursorColumn() == S::kFirstStep + kModSteps - 1); // (nor at the other end)
    rig.tap(LEFT, kModSteps - 1);
    rig.key(A, false), rig.frames(1);
    const ModSettings& s = rig.mod(t, 1);
    CHECK(std::fabs(s.steps[0] - 0.1f) < 1e-5f && std::fabs(s.steps[1] + 0.05f) < 1e-5f && s.steps[2] == 1.f && s.steps[3] == 0.f);
    // B: a step to 0.
    tab.goTo(3, S::kFirstStep + 2);
    rig.tap(B);
    CHECK(rig.mod(t, 1).steps[2] == 0.f);
    // Along the row without A; LEFT from the first is the list; DOWN to LENGTH, UP back to the step left.
    rig.tap(RIGHT, 20);
    CHECK(tab.cursorColumn() == S::kFirstStep + kModSteps - 1);
    rig.tap(DOWN);
    CHECK(tab.cursorColumn() == S::kLength);
    rig.tap(DOWN, 5);
    CHECK(tab.cursorColumn() == S::kChance);
    rig.tap(UP, 2);
    CHECK(tab.cursorColumn() == S::kLength);
    rig.tap(UP);
    CHECK(tab.cursorColumn() == S::kFirstStep + kModSteps - 1);
    tab.goTo(3, S::kFirstStep + 6);
    rig.tap(DOWN);
    rig.tap(UP);
    CHECK(tab.cursorColumn() == S::kFirstStep + 6); // back to the step it came down from
    tab.goTo(3, S::kFirstStep);
    rig.tap(LEFT);
    CHECK(tab.cursorColumn() == 0);
    // LENGTH, SLEW, CHANCE: a click, a twentieth, a twentieth; B the usual.
    tab.goTo(3, S::kLength);
    rig.key(A, true), rig.frames(1), rig.tap(DOWN, 3), rig.key(A, false), rig.frames(1);
    CHECK(rig.mod(t, 1).length == 13);
    tab.goTo(3, S::kSlew);
    rig.key(A, true), rig.frames(1), rig.tap(UP, 3), rig.key(A, false), rig.frames(1);
    CHECK(std::fabs(rig.mod(t, 1).slew - 0.15f) < 1e-5f);
    tab.goTo(3, S::kChance);
    rig.key(A, true), rig.frames(1), rig.tap(UP, 30), rig.key(A, false), rig.frames(1);
    CHECK(rig.mod(t, 1).chance == 1.f);
    rig.tap(B);
    CHECK(rig.mod(t, 1).chance == 0.f && rig.mod(t, 1).length == 13);
    tab.goTo(3, S::kLength);
    rig.tap(B);
    CHECK(rig.mod(t, 1).length == kModSteps);
    // The stick with A held on a step: smoothly.
    tab.goTo(3, S::kFirstStep + 5);
    rig.key(A, true), rig.key(StickUp, true), rig.frames(10), rig.key(StickUp, false), rig.key(A, false), rig.frames(1);
    CHECK(rig.mod(t, 1).steps[5] > 0.2f && rig.mod(t, 1).steps[5] < 0.8f);
    // An LFO's STEPS can be written too (kept for when it is a STEPPER); an OFF MOD's cannot be reached.
    rig.session().setMod(t, 0, lfo(kModFirstMacro));
    tab.goTo(1, S::kFirstStep);
    rig.key(A, true), rig.frames(1), rig.tap(UP), rig.key(A, false), rig.frames(1);
    CHECK(rig.mod(t, 0).kind == kModLfo && std::fabs(rig.mod(t, 0).steps[0] - 0.05f) < 1e-5f);
}

void testTheDiceAndUndo() {
    Rig rig;
    const int t = rig.phazed;
    rig.session().setMod(t, 1, stepper(kModFirstSend));
    rig.at(t, 3, 0);
    const ModSettings before = rig.mod(t, 1);
    rig.frames(60); // (a still moment ends a step of undo: 700 ms)
    rig.tap(Y);
    rig.frames(60);
    const ModSettings rolled = rig.mod(t, 1);
    bool differ = false;
    for (int i = 0; i < kModSteps; ++i) differ = differ || rolled.steps[i] != before.steps[i];
    CHECK(differ && rolled.kind == kModStepper && rolled.length == before.length && rolled.depth == before.depth);
    rig.undo();
    CHECK(std::memcmp(&rig.mod(t, 1), &before, sizeof before) == 0); // the dice are a step of undo
    // On a MOD's line the dice are the knob's: an LFO's shape, rate and depth.
    rig.session().setMod(t, 0, lfo(kModFirstMacro, -0.3f));
    rig.tab().goTo(0, 0);
    rig.tap(Y);
    CHECK((rig.mod(t, 0).shape != kModSine || rig.mod(t, 0).rate != kModRateBar || rig.mod(t, 0).depth != -0.3f));
    CHECK(std::fabs(rig.mod(t, 0).depth) >= 0.2f && std::fabs(rig.mod(t, 0).depth) <= 1.f);
    // The STEPS of an LFO: its row rolled, the LFO still an LFO.
    rig.tab().goTo(1, 0);
    rig.tap(Y);
    CHECK(rig.mod(t, 0).kind == kModLfo);
    bool any = false;
    for (int i = 0; i < kModSteps; ++i) any = any || rig.mod(t, 0).steps[i] != 0.f;
    CHECK(any);
    // An OFF MOD: the dice do nothing.
    rig.session().setMod(t, 0, ModSettings());
    rig.tap(Y);
    CHECK(rig.mod(t, 0).kind == kModOff);
    // A turn made on the tab is a step of undo too.
    rig.frames(60);
    rig.tab().goTo(2, S::kDepth);
    rig.key(A, true), rig.frames(1), rig.tap(UP, 4), rig.key(A, false), rig.frames(60);
    CHECK(std::fabs(rig.mod(t, 1).depth - 0.54f) < 1e-5f);
    rig.undo();
    CHECK(rig.mod(t, 1).depth == 0.5f);
}

// ---- deleting, L1 / R1, X ------------------------------------------------------------------------

void testHoldBDeletes() {
    Rig rig;
    const int t = rig.phazed;
    rig.session().setMod(t, 1, stepper(kModFirstSend));
    ModScreen& tab = rig.at(t, 2, 0);
    // A tap does nothing; another press calls it off.
    rig.tap(B);
    rig.frames(80);
    CHECK(rig.mod(t, 1).kind == kModStepper);
    rig.key(B, true), rig.frames(15); // 240 ms of the half second (G29)
    CHECK(tab.deletePart() > 0.2f && tab.deletePart() < 0.8f);
    rig.tap(Y);
    rig.frames(50);
    rig.key(B, false), rig.frames(1);
    CHECK(rig.mod(t, 1).kind == kModStepper && tab.deletePart() == 0.f);
    // Held a second on its STEPS line too: deleted.
    tab.goTo(3, 0);
    rig.key(B, true), rig.frames(70), rig.key(B, false), rig.frames(30);
    CHECK(rig.mod(t, 1).kind == kModOff);
    rig.undo();
    CHECK(rig.mod(t, 1).kind == kModStepper); // undo brings it back
    // Moved off the line while held: nothing goes.
    rig.key(B, true), rig.frames(20);
    rig.tap(UP);
    rig.frames(60);
    rig.key(B, false), rig.frames(1);
    CHECK(rig.mod(t, 1).kind == kModStepper);
    // Moved off by the stick (no press calls it off): nothing goes, on either MOD.
    rig.session().setMod(t, 0, lfo(kModFirstMacro));
    tab.goTo(2, 0);
    rig.key(B, true), rig.frames(10);
    rig.key(StickUp, true), rig.frames(2), rig.key(StickUp, false);
    CHECK(tab.cursorRow() == 1);
    rig.frames(70);
    rig.key(B, false), rig.frames(1);
    CHECK(rig.mod(t, 1).kind == kModStepper && rig.mod(t, 0).kind == kModLfo);
    rig.session().setMod(t, 0, ModSettings());
    // An OFF MOD: no bar.
    tab.goTo(0, 0);
    rig.key(B, true), rig.frames(10);
    CHECK(tab.deletePart() == 0.f);
    rig.key(B, false), rig.frames(1);
}

void testL1R1AndX() {
    Rig rig;
    const int t = rig.phazed;
    ModScreen& tab = rig.at(t, 2, S::kTarget);
    rig.tap(R1);
    CHECK(rig.project().track == rig.fm6 && tab.cursorRow() == 2);
    rig.tap(R1);
    CHECK(rig.project().track == rig.fm6); // the last stops
    rig.tap(L1, 5);
    CHECK(rig.project().track == 0);
    // X held on a MOD's line while stopped: that MOD runs (and only it); let go, it stops.
    rig.session().setMod(t, 0, lfo(kModFirstMacro));
    rig.session().setMod(t, 1, lfo(kModFirstSend));
    rig.at(t, 3, 0);
    rig.key(X, true), rig.frames(20);
    CHECK(rig.session().modsHeard(t) == 2u);
    CHECK(std::isfinite(rig.engine->modNow(t, 1)) && !std::isfinite(rig.engine->modNow(t, 0)));
    rig.key(X, false), rig.frames(3);
    CHECK(rig.session().modsHeard(t) == 0u && !std::isfinite(rig.engine->modNow(t, 1)));
    // On an OFF MOD: nothing runs. While playing: the song's MODs run, nothing is asked.
    rig.session().setMod(t, 1, ModSettings());
    rig.key(X, true), rig.frames(5);
    CHECK(rig.session().modsHeard(t) == 0u);
    rig.key(X, false), rig.frames(2);
    rig.session().setMod(t, 1, lfo(kModFirstSend));
    rig.tap(START);
    rig.key(X, true), rig.frames(5);
    CHECK(rig.session().modsHeard(t) == 0u && std::isfinite(rig.engine->modNow(t, 1)));
    rig.key(X, false), rig.frames(2);
    rig.tap(START);
    rig.frames(2);
    CHECK(!std::isfinite(rig.engine->modNow(t, 1)) && !std::isfinite(rig.engine->modNow(t, 0)));
    // X held, then another screen: let go (App's keepModsHeard).
    rig.key(X, true), rig.frames(5);
    CHECK(rig.session().modsHeard(t) == 2u);
    rig.session().view = View::Effects;
    rig.frames(3);
    CHECK(rig.session().modsHeard(t) == 0u);
    rig.key(X, false), rig.frames(1);
}

// ---- the hints ---------------------------------------------------------------------------------

void testTheHintsFit() {
    Rig rig;
    for (int t : {0, rig.phazed, rig.fm6}) {
        rig.session().setEffect(t, 0, EffectKind::Filter);
        for (int on = 0; on < 4; ++on) {
            ModSettings free = lfo(kModFirstSend);
            free.rate = kModRateFree, free.speed = 0.025f; // (its SPEED row)
            rig.session().setMod(t, 0, on == 0 ? ModSettings() : (on == 1 ? lfo(kModFirstSend) : (on == 2 ? stepper(kModFirstSend) : free)));
            rig.session().setMod(t, 1, on == 0 ? ModSettings() : stepper(kModFirstEffect));
            for (int row = 0; row < S::kRows; ++row)
                for (int column = 0; column <= S::kStepsColumns; ++column)
                    for (int held = 0; held < 2; ++held) {
                        ModScreen& tab = rig.at(t, row, column);
                        if (tab.cursorColumn() != column) continue;
                        if (held) rig.key(A, true), rig.frames(1);
                        rig.draw();
                        if (ui::gHintsOver > 0.f) std::printf("  over by %.0f: track %d, MODs %d, line %d, column %d, A %d\n", static_cast<double>(ui::gHintsOver), t, on, row, column, held);
                        CHECK(ui::gHintsOver == 0.f);
                        if (held) rig.key(A, false), rig.frames(1);
                    }
        }
    }
}

// ---- what is drawn ------------------------------------------------------------------------------

void testTheDotAndTheStepPlaying() {
    Rig rig;
    if (!rig.canvas.ok) return;
    const int t = rig.phazed;
    ModSettings m = lfo(kModFirstSend, 0.8f);
    m.shape = kModRampUp, m.rate = kModRateBar;
    rig.session().setMod(t, 0, m);
    rig.session().setMod(t, 1, stepper(kModFirstSend + 1));
    rig.at(t, 0, 0);
    // Stopped: no dot on either picture, no step lit.
    rig.draw();
    CHECK(rig.count(S::kPicX - 4, S::kPicY - 4, S::kPicW + 8, S::kPicH + 8, ui::kPurple) == 0);
    CHECK(rig.count(S::kListX, S::lineY(0), S::kListW, S::kLineH, ui::kPurple) == 0);
    CHECK(rig.count(S::kListX, S::lineY(3), S::kListW, S::kLineH, ui::kPurple) == 0);
    // Playing: the dot is where the ramp is now (x by the place in its cycle, y by its value).
    rig.tap(START);
    for (int round = 0; round < 6; ++round) {
        rig.frames(17);
        rig.draw();
        const double at = rig.engine->modNow(t, 0);
        CHECK(std::isfinite(at));
        CHECK(modOffsetAt(m, at, t, 0) == rig.engine->modShown(t, 0)); // the engine's position is the one its value is from
        const double cycles = lfoCycles(m, at), place = cycles - std::floor(cycles);
        const int dotX = S::kPicX + static_cast<int>(place * S::kPicW);
        const int dotY = S::kPicY + S::kPicH / 2 - static_cast<int>(std::lround(lfoValue(m, at, t, 0) * (S::kPicH / 2 - 2)));
        CHECK(rig.canvas.is(dotX, dotY, ui::kPurple) && rig.count(dotX - 3, dotY - 3, 7, 7, ui::kPurple) == 49);
        CHECK(rig.count(S::kPicX - 4, S::kPicY - 4, S::kPicW + 8, S::kPicH + 8, ui::kPurple) == 49); // the one dot
        // The STEPS line in the list: the step playing lit, and only it.
        const int place4 = rig.engine->modPlace(t, 1);
        CHECK(place4 >= 0 && place4 < 4);
        const int px = S::kListX + 10, pw = S::kListW - 20;
        const int from = px + pw * place4 / 4, to = px + pw * (place4 + 1) / 4;
        CHECK(rig.count(from, S::lineY(3), to - from, S::kLineH, ui::kPurple) > 20);
        CHECK(rig.count(S::kListX, S::lineY(3), S::kListW, S::kLineH, ui::kPurple) == rig.count(from, S::lineY(3), to - from, S::kLineH, ui::kPurple));
    }
    // The STEPS pane: the step playing purple, the cursor's outlined.
    rig.tab().goTo(3, S::kFirstStep + 6);
    rig.frames(1);
    rig.draw();
    const int playing = rig.engine->modPlace(t, 1);
    const int stepX = S::kStepX + playing * S::kStepW;
    CHECK(rig.count(stepX, S::kStepsTop, S::kStepBarW, 2 * S::kStepsHalf + 1, ui::kPurple) > 40);
    CHECK(rig.canvas.is(S::kStepX + 6 * S::kStepW - 2, S::kStepsTop + 10, ui::kTeal));
    // Stopped again: the dot goes on the very pass START is pressed (before the engine has heard it).
    rig.tab().goTo(0, 0);
    rig.key(START, true);
    rig.draw();
    CHECK(rig.count(S::kPicX - 4, S::kPicY - 4, S::kPicW + 8, S::kPicH + 8, ui::kPurple) == 0);
    CHECK(rig.engine->modPlace(t, 1) >= 0 && rig.count(S::kListX, S::lineY(3), S::kListW, S::kLineH, ui::kPurple) == 0); // (the engine has not heard it yet)
    rig.key(START, false);
    // X held while stopped: the dot again, from where X went down.
    rig.key(X, true), rig.frames(20);
    rig.draw();
    CHECK(rig.count(S::kPicX - 4, S::kPicY - 4, S::kPicW + 8, S::kPicH + 8, ui::kPurple) == 49);
    rig.key(X, false), rig.frames(2);
    rig.draw();
    CHECK(rig.count(S::kPicX - 4, S::kPicY - 4, S::kPicW + 8, S::kPicH + 8, ui::kPurple) == 0);
    // A negative DEPTH turns the picture over: a ramp up drawn falling.
    m.depth = -0.8f;
    rig.session().setMod(t, 0, m);
    rig.frames(1);
    rig.draw();
    const auto lineAt = [&](int px) {
        for (int py = S::kPicY; py < S::kPicY + S::kPicH; ++py)
            if (rig.canvas.is(px, py, ui::kText)) return py;
        return -1;
    };
    CHECK(lineAt(S::kPicX + 10) >= 0 && lineAt(S::kPicX + 10) < lineAt(S::kPicX + S::kPicW - 10));
    m.depth = 0.8f;
    rig.session().setMod(t, 0, m);
    rig.frames(1);
    rig.draw();
    CHECK(lineAt(S::kPicX + 10) > lineAt(S::kPicX + S::kPicW - 10));
}


// ---- the review of batch 5 (mended) ---------------------------------------------------------------

bool same(const ModSettings& a, const ModSettings& b) { return std::memcmp(&a, &b, sizeof a) == 0; }

bool hinted(const ModScreen& tab, const char* key, const char* does) {
    ui::Hint list[6];
    const int n = tab.hintsNow(list);
    for (int i = 0; i < n; ++i)
        if (std::strcmp(list[i].key, key) == 0 && (!does || std::strcmp(list[i].does, does) == 0)) return true;
    return false;
}

// The list's small STEPS row is the row as written, as the pane beside it, whatever the DEPTH's sign
// (the MOD's own picture is what the target does, and turns over).
void testTheListRowAsThePane() {
    Rig rig;
    if (!rig.canvas.ok) return;
    const int t = rig.phazed;
    for (float depth : {0.6f, -0.6f}) {
        ModSettings s = stepper(kModFirstSend);
        s.depth = depth, s.length = 4;
        for (int i = 0; i < 4; ++i) s.steps[i] = 0.8f;
        rig.session().setMod(t, 0, s);
        rig.at(t, 1, S::kFirstStep + 3); // (step 1 drawn plain in the pane)
        rig.draw();
        int paneAbove = 0, paneBelow = 0, listAbove = 0, listBelow = 0;
        for (int y = S::kStepsTop; y < S::kStepsMiddle; ++y) paneAbove += rig.canvas.is(S::kStepX + 1, y, ui::kText);
        for (int y = S::kStepsMiddle + 1; y < S::kStepsMiddle + S::kStepsHalf; ++y) paneBelow += rig.canvas.is(S::kStepX + 1, y, ui::kText);
        const int ly = S::lineY(1) + 30, lh = S::kLineH - 38, lmid = ly + lh / 2, lx = S::kListX + 13;
        for (int y = ly; y < lmid; ++y) listAbove += rig.canvas.is(lx, y, ui::kText);
        for (int y = lmid + 1; y < ly + lh; ++y) listBelow += rig.canvas.is(lx, y, ui::kText);
        CHECK(paneAbove > 20 && paneBelow == 0);
        CHECK(listAbove > 10 && listBelow == 0);
        // The MOD's own picture (on its line) turns over with the sign: step 1 above for +, below for -.
        const int py = S::lineY(0) + (S::kLineH - S::kSmallPicH) / 2, pmid = py + S::kSmallPicH / 2;
        int picAbove = 0, picBelow = 0;
        for (int y = py; y < pmid; ++y) picAbove += rig.canvas.is(S::kSmallPicX + 3, y, ui::kDim);
        for (int y = pmid + 1; y < py + S::kSmallPicH; ++y) picBelow += rig.canvas.is(S::kSmallPicX + 3, y, ui::kDim);
        CHECK(depth > 0.f ? (picAbove > 5 && picBelow == 0) : (picBelow > 5 && picAbove == 0));
    }
}

// A held on a STEPS line in the list does nothing but L1 / R1 (and START): the hints say only that.
void testAHeldOnAStepsLine() {
    Rig rig;
    const int t = rig.phazed;
    rig.session().setMod(t, 0, stepper(kModFirstSend));
    ModScreen& tab = rig.at(t, 1, 0);
    CHECK(hinted(tab, "RIGHT", "steps") && hinted(tab, "Y", "dice") && hinted(tab, "HOLD B", "delete"));
    rig.key(A, true), rig.frames(1);
    CHECK(!tab.picking());
    CHECK(!hinted(tab, "RIGHT", nullptr) && !hinted(tab, "Y", nullptr) && !hinted(tab, "HOLD B", nullptr));
    CHECK(hinted(tab, "L1 / R1", "track"));
    const ModSettings before = rig.mod(t, 0);
    rig.tap(RIGHT);
    rig.tap(Y);
    CHECK(tab.cursorColumn() == 0 && same(before, rig.mod(t, 0)));
    rig.key(A, false), rig.frames(1);
    // A setting's hints: Y dice while the MOD is on, never on an OFF one.
    tab.goTo(0, S::kDepth);
    CHECK(hinted(tab, "Y", "dice") && hinted(tab, "B", "default") && hinted(tab, "LEFT", "list"));
    // Y with A held on a setting: nothing is rolled.
    rig.key(A, true), rig.frames(1);
    rig.tap(Y);
    rig.key(A, false), rig.frames(1);
    CHECK(same(before, rig.mod(t, 0)));
    rig.session().setMod(t, 0, ModSettings());
    rig.frames(1);
    CHECK(!hinted(tab, "Y", nullptr));
}

// L1 / R1 with A held on a setting (gesture audit G44, as on FX): A is kept where the new track's MOD on that line is
// the same kind, so one DEPTH is turned across the tracks in one grip. A STEPPER there, an OFF MOD, or a fifth setting
// with another job (a FREE LFO's SPEED against PHASE) lets A go. On STEPS a step is a step, whatever the RATE. At the
// first or the last track nothing changes, and A stays held.
void testAHeldThroughTheTracks() {
    Rig rig;
    const int a = 0, p = rig.phazed, f = rig.fm6;
    CHECK(rig.project().trackCount() == 3 && a != p && p != f && f == 2);
    rig.session().setMod(a, 0, lfo(kModFirstSend, 0.5f));
    rig.session().setMod(p, 0, lfo(kModFirstSend, 0.2f));
    rig.session().setMod(f, 0, stepper(kModFirstSend));
    ModScreen& tab = rig.at(a, 0, S::kDepth);
    rig.key(A, true), rig.frames(1);
    rig.tap(L1); // the first: nothing changes
    rig.tap(UP);
    CHECK(rig.project().track == a && tab.cursorColumn() == S::kDepth && std::fabs(rig.mod(a, 0).depth - 0.51f) < 1e-5f);
    rig.tap(R1);
    rig.tap(UP);
    CHECK(rig.project().track == p && tab.cursorColumn() == S::kDepth && std::fabs(rig.mod(p, 0).depth - 0.21f) < 1e-5f);
    // A STEPPER on the next: A is let go. UP moves the cursor; nothing of the STEPPER is turned.
    const ModSettings stepping = rig.mod(f, 0);
    rig.tap(R1);
    rig.tap(UP);
    CHECK(rig.project().track == f && tab.cursorColumn() == S::kShape && same(stepping, rig.mod(f, 0)));
    rig.key(A, false), rig.frames(1);
    // An OFF MOD on the next: let go (the cursor comes back to its TARGET, and stays let go back on an LFO).
    rig.session().setMod(f, 0, ModSettings());
    rig.at(p, 0, S::kDepth);
    rig.key(A, true), rig.frames(1);
    rig.tap(R1);
    CHECK(rig.project().track == f && tab.cursorColumn() == S::kTarget && !tab.picking());
    rig.tap(L1);
    rig.tap(DOWN);
    CHECK(rig.project().track == p && tab.cursorColumn() == S::kShape);
    rig.key(A, false), rig.frames(1);
    // The fifth setting: PHASE and PHASE, kept; PHASE and a FREE LFO's SPEED, let go.
    rig.at(a, 0, S::kMore);
    rig.key(A, true), rig.frames(1);
    rig.tap(R1);
    rig.tap(UP);
    CHECK(rig.project().track == p && tab.cursorColumn() == S::kMore && rig.mod(p, 0).phase == 1);
    rig.key(A, false), rig.frames(1);
    ModSettings free = rig.mod(p, 0);
    free.rate = kModRateFree;
    rig.session().setMod(p, 0, free);
    rig.at(a, 0, S::kMore);
    rig.key(A, true), rig.frames(1);
    rig.tap(R1);
    rig.tap(UP);
    CHECK(rig.project().track == p && tab.cursorColumn() == S::kRate && same(free, rig.mod(p, 0)));
    rig.key(A, false), rig.frames(1);
    // ...but DEPTH is DEPTH, free or not: kept.
    rig.at(a, 0, S::kDepth);
    rig.key(A, true), rig.frames(1);
    rig.tap(R1);
    rig.tap(UP);
    CHECK(rig.project().track == p && tab.cursorColumn() == S::kDepth && std::fabs(rig.mod(p, 0).depth - 0.22f) < 1e-5f);
    rig.key(A, false), rig.frames(1);
    // STEPS: the fifth step, from an LFO's row to a FREE LFO's: kept.
    const int fifth = S::kFirstStep + 4;
    rig.at(a, 1, fifth);
    rig.key(A, true), rig.frames(1);
    rig.tap(UP);
    rig.tap(R1);
    rig.tap(UP);
    CHECK(rig.project().track == p && tab.cursorColumn() == fifth && std::fabs(rig.mod(a, 0).steps[4] - 0.05f) < 1e-5f && std::fabs(rig.mod(p, 0).steps[4] - 0.05f) < 1e-5f);
    rig.key(A, false), rig.frames(1);
}

// Hold B deletes at half a second, not sooner (gesture audit G29, 2026-11-25: undo brings a MOD back, so it is
// the shorter hold; it was a second).
void testHoldBTakesASecond() {
    Rig rig;
    const int t = rig.phazed;
    rig.session().setMod(t, 0, lfo(kModFirstMacro));
    ModScreen& tab = rig.at(t, 0, 0);
    CHECK(ModScreen::kDeleteHoldMs == 500);
    rig.key(B, true), rig.frames(26); // 400 ms (the clock starts on the frame after the press)
    CHECK(rig.mod(t, 0).kind == kModLfo && tab.deletePart() > 0.7f && tab.deletePart() < 0.95f);
    rig.frames(8);
    CHECK(rig.mod(t, 0).kind == kModOff);
    rig.key(B, false), rig.frames(1);
}

// The stick on SLEW turns half as fast as on DEPTH; a click held repeats at the list's pace.
void testTheStickAndTheRepeat() {
    Rig rig;
    const int t = rig.phazed;
    rig.session().setMod(t, 1, stepper(kModFirstSend));
    ModScreen& tab = rig.at(t, 3, S::kSlew);
    rig.key(A, true), rig.key(StickUp, true), rig.frames(10), rig.key(StickUp, false), rig.key(A, false), rig.frames(1);
    const float slew = rig.mod(t, 1).slew;
    CHECK(slew > 0.05f && slew < 0.2f);
    // LENGTH from 1, A + UP held for about a second: one, then one each kListEveryMs.
    ModSettings s = rig.mod(t, 1);
    s.length = 1;
    rig.session().setMod(t, 1, s);
    tab.goTo(3, S::kLength);
    rig.key(A, true), rig.frames(1);
    rig.key(UP, true), rig.frames(60), rig.key(UP, false);
    rig.key(A, false), rig.frames(1);
    const int expected = 1 + 1 + static_cast<int>((60 * 16 - 170) / ui::kListEveryMs);
    CHECK(std::abs(rig.mod(t, 1).length - expected) <= 1);
}

// FREE (owner, 2026-11-15): RATE's last choice, an LFO's only. Its fifth row is then SPEED in Hz: A +
// UP / DOWN a click of the list, the stick smoothly on its log scale, B its usual 1 Hz, the ends stop.
// A STEPPER's RATE stops at 8 BARS, and an LFO made a STEPPER while FREE is at 1 BAR. The row says
// SPEED and the Hz, with a bar filled on the log scale; the list's line says the Hz; the picture's
// dot is where seconds since Play put it.
void testFree() {
    Rig rig;
    const int t = rig.phazed;
    rig.session().setMod(t, 0, lfo(kModFirstSend, 0.6f));
    ModScreen& tab = rig.at(t, 0, S::kRate);
    const auto turn = [&](SDL_Keycode d, int times) { rig.key(A, true), rig.frames(1), rig.tap(d, times), rig.key(A, false), rig.frames(1); };
    turn(UP, 4);
    CHECK(rig.mod(t, 0).rate == kModRateFree && modFree(rig.mod(t, 0)) && rig.mod(t, 0).speed == kModSpeedUsual && rig.mod(t, 0).phase == 0);
    CHECK(std::strcmp(ModKnob::moreName(rig.mod(t, 0)), "SPEED") == 0);
    turn(UP, 1);
    CHECK(rig.mod(t, 0).rate == kModRateFree); // the end stops
    // SPEED: a click of the list; between two, the next; the ends stop; B: 1 Hz.
    tab.goTo(0, S::kMore);
    turn(UP, 2);
    CHECK(rig.mod(t, 0).speed == 1.5f);
    turn(DOWN, 3);
    CHECK(rig.mod(t, 0).speed == 0.8f);
    turn(UP, 40);
    CHECK(rig.mod(t, 0).speed == 20.f);
    turn(DOWN, 40);
    CHECK(rig.mod(t, 0).speed == 0.02f);
    rig.tap(B);
    CHECK(rig.mod(t, 0).speed == 1.f && rig.mod(t, 0).rate == kModRateFree);
    // The stick, A held: smoothly, faster up, a number between the clicks; B gives the usual.
    rig.key(A, true), rig.key(StickUp, true), rig.frames(10), rig.key(StickUp, false), rig.key(A, false), rig.frames(1);
    const float up = rig.mod(t, 0).speed;
    CHECK(up > 1.5f && up < 6.f && modSpeedStep(modSpeedStep(up, -1), 1) != up); // (not a click)
    turn(DOWN, 1);
    CHECK(rig.mod(t, 0).speed == modSpeedStep(up, -1) && rig.mod(t, 0).speed < up);
    rig.key(A, true), rig.key(StickDown, true), rig.frames(400), rig.key(StickDown, false), rig.key(A, false), rig.frames(1);
    CHECK(rig.mod(t, 0).speed == 0.02f); // held at its end
    rig.tap(B);
    // A STEPPER: its RATE stops at 8 BARS, and one made from a FREE LFO is at 1 BAR.
    ModSettings m = rig.mod(t, 0);
    m.speed = 3.f;
    rig.session().setMod(t, 0, m);
    tab.goTo(0, S::kShape);
    turn(UP, 10);
    CHECK(rig.mod(t, 0).kind == kModStepper && rig.mod(t, 0).rate == kModRateBar && rig.mod(t, 0).speed == 3.f); // (SPEED kept, for when it is an LFO again)
    tab.goTo(0, S::kRate);
    turn(UP, 10);
    CHECK(rig.mod(t, 0).rate == kModRateEightBars);
    CHECK(std::strcmp(ModKnob::moreName(rig.mod(t, 0)), "LENGTH") == 0);
    // Back to an LFO, FREE again: its SPEED as it was; RATE DOWN leaves FREE for 8 BARS, PHASE again.
    tab.goTo(0, S::kShape);
    turn(DOWN, 10);
    tab.goTo(0, S::kRate);
    turn(UP, 1);
    CHECK(modFree(rig.mod(t, 0)) && rig.mod(t, 0).speed == 3.f);
    turn(DOWN, 1);
    CHECK(rig.mod(t, 0).rate == kModRateEightBars && std::strcmp(ModKnob::moreName(rig.mod(t, 0)), "PHASE") == 0);
    turn(UP, 1);
    // Undo takes a SPEED turn back (Session::setMod: soundMark sees it).
    rig.frames(60);
    tab.goTo(0, S::kMore);
    turn(UP, 1);
    CHECK(rig.mod(t, 0).speed == 4.f);
    rig.frames(60);
    rig.undo();
    CHECK(rig.mod(t, 0).speed == 3.f && modFree(rig.mod(t, 0)));
    // What is drawn: the row says SPEED and its Hz, its bar filled on the log scale (not pieces).
    if (!rig.canvas.ok) return;
    tab.goTo(0, S::kMore);
    rig.frames(200); // (UNDONE's toast gone)
    rig.draw();
    const auto has = [&](int x, int y, int w, int h, SDL_Color c) { return rig.count(x, y, w, h, c) > 0; };
    const int y = S::rowY(4);
    CHECK(has(S::kPaneX + 12, y + 8, 60, 14, ui::kDim));
    {
        Canvas want;
        want.clear();
        want.fonts->small.draw(want.r, S::kPaneX + 12.f, y + 8.f, "SPEED", ui::kDim);
        const Font& font = want.fonts->fit("3 HZ", static_cast<float>(S::kValueRoom));
        font.draw(want.r, static_cast<float>(S::kValueX), y + S::kRowH - 10.f - font.capHeight(), "3 HZ", ui::kTeal);
        int body = 0, missing = 0;
        for (int py = y; py < y + S::kRowH; ++py)
            for (int px = S::kPaneX; px < S::kBarX - 4; ++px)
                for (SDL_Color c : {ui::kDim, ui::kTeal})
                    if (want.is(px, py, c)) ++body, missing += !rig.canvas.is(px, py, c);
        CHECK(body > 40 && missing == 0);
        if (printing || missing) std::printf("SPEED row: %d pixels, %d missing; speed %g\n", body, missing, static_cast<double>(rig.mod(t, 0).speed));
    }
    {
        // The list's line: its DEPTH and its SPEED (FREE: how fast).
        Canvas want;
        want.clear();
        const float x = S::kListX + 10.f, room = static_cast<float>(S::kSmallPicX - 6) - x;
        want.fonts->within(&Fonts::small, "+60%  3 HZ", room).draw(want.r, x, S::lineY(0) + 62.f, "+60%  3 HZ", ui::kDim);
        int body = 0, missing = 0;
        for (int py = S::lineY(0); py < S::lineY(0) + S::kLineH; ++py)
            for (int px = S::kListX; px < S::kSmallPicX - 4; ++px)
                if (want.is(px, py, ui::kDim)) ++body, missing += !rig.canvas.is(px, py, ui::kDim);
        CHECK(body > 40 && missing == 0);
    }
    const int barY = y + S::kRowH / 2 - S::kBarH / 2;
    const int lit = rig.canvas.run(S::kBarX, barY + 2, ui::kTeal);
    CHECK(std::abs(lit - static_cast<int>(std::lround(S::kBarW * modSpeedPart(3.f)))) <= 1);
    if (printing) std::printf("SPEED bar: %d lit of %d\n", lit, S::kBarW);
    // RATE's bar: 13 pieces for an LFO, FREE the last and lit.
    {
        const int ry = S::rowY(3) + S::kRowH / 2;
        int pieces = 0, lastLit = -1;
        bool in = false;
        for (int px = S::kBarX; px < S::kBarX + S::kBarW; ++px) {
            const bool line = rig.canvas.is(px, ry, ui::kLine), dim = rig.canvas.is(px, ry, ui::kDim);
            if ((line || dim) && !in) ++pieces;
            if (dim) lastLit = pieces;
            in = line || dim;
        }
        CHECK(pieces == kModRates && lastLit == kModRates);
    }
    char words[32];
    ModKnob::speedText(3.f, words, sizeof words);
    CHECK(std::strcmp(words, "3 HZ") == 0);
    ModKnob::speedText(0.025f, words, sizeof words);
    CHECK(std::strcmp(words, "0.025 HZ") == 0);
    ModKnob::speedText(0.0234f, words, sizeof words);
    CHECK(std::strcmp(words, "0.023 HZ") == 0);
    ModKnob::speedText(15.7f, words, sizeof words);
    CHECK(std::strcmp(words, "16 HZ") == 0);
    // Playing: the dot where seconds since Play put it, the same as the engine's value.
    rig.tap(START);
    for (int round = 0; round < 4; ++round) {
        rig.frames(23);
        rig.draw();
        const ModSettings& now = rig.mod(t, 0);
        const double at = rig.engine->modNow(t, 0);
        CHECK(std::isfinite(at) && modOffsetAt(now, at, t, 0) == rig.engine->modShown(t, 0));
        const double cycles = at * 3.0, place = cycles - std::floor(cycles); // seconds x 3 Hz
        const int dotX = S::kPicX + static_cast<int>(place * S::kPicW);
        const int dotY = S::kPicY + S::kPicH / 2 - static_cast<int>(std::lround(lfoValue(now, at, t, 0) * (S::kPicH / 2 - 2)));
        CHECK(rig.count(dotX - 3, dotY - 3, 7, 7, ui::kPurple) == 49);
    }
    rig.tap(START);
}

// X on a drum track hears its first lane.
void testXOnTheDrums() {
    Rig rig;
    CHECK(rig.project().tracks[0].kind == TrackKind::Drums);
    rig.at(0, 0, 0);
    rig.key(X, true), rig.frames(2);
    CHECK(rig.session().hearingHeld() && rig.session().heardLane() == 0);
    rig.key(X, false), rig.frames(2);
}
// ---- batch 7: a MOD's DEPTH lane on the tab ----------------------------------------------------

// Written in the scene worked on, DEPTH's row has the purple line (as an automated FX setting); while
// the song plays it reads where the lane has it; B there gives the usual DEPTH and empties the lane
// in this scene, and one undo puts both back. MOD 2's lane is MOD 2's row's only.
void testTheDepthLane() {
    Rig rig;
    const int t = rig.phazed;
    CHECK(rig.session().setMod(t, 0, lfo(kModFirstMacro, 0.3f)));
    CHECK(rig.session().setMod(t, 1, lfo(kModFirstMacro + 1, 0.4f)));
    rig.at(t, 0, S::kDepth);
    rig.frames(30);
    const int y = S::rowY(2), line = 2 * (S::kPaneW - 2);
    rig.draw();
    CHECK(rig.count(S::kPaneX + 1, y + S::kRowH - 3, S::kPaneW - 2, 2, ui::kPurple) == 0);
    for (int i = 0; i < kSteps; ++i) rig.session().setAutomation(t, rig.project().scene, modDepthLane(0), i, modDepthToLane(-0.5f));
    rig.frames(30);
    rig.draw();
    CHECK(rig.count(S::kPaneX + 1, y + S::kRowH - 3, S::kPaneW - 2, 2, ui::kPurple) == line);
    CHECK(rig.count(S::kBarX, y + 8, S::kBarW, 14, ui::kPurple) > 20); // "moves with the pattern"
    rig.tab().goTo(2, S::kDepth); // MOD 2: its lane is not written
    rig.frames(1);
    rig.draw();
    CHECK(rig.count(S::kPaneX + 1, y + S::kRowH - 3, S::kPaneW - 2, 2, ui::kPurple) == 0);
    rig.tab().goTo(0, S::kDepth);
    CHECK(rig.session().modDepthShown(t, 0) == 0.3f);
    rig.tap(START);
    rig.frames(20);
    CHECK(rig.project().playing && std::fabs(rig.session().modDepthShown(t, 0) + 0.5f) < 1e-6f && rig.session().modDepthShown(t, 1) == 0.4f);
    rig.tap(START);
    rig.frames(30);
    const int steps = rig.session().undoSteps();
    rig.tap(B);
    rig.frames(30);
    CHECK(rig.mod(t, 0).depth == 0.25f && !rig.session().hasAutomation(t, rig.project().scene, modDepthLane(0)));
    CHECK(rig.session().undoSteps() == steps + 1);
    rig.undo();
    rig.frames(30);
    CHECK(rig.mod(t, 0).depth == 0.3f && rig.session().hasAutomation(t, rig.project().scene, modDepthLane(0)));
}

// B on DEPTH with WRITE on while the song plays empties the lane and leaves it empty, as B on a
// macro or an FX setting does: the reset is not a turn to record (review, 2026-11-15: one step of
// the lane was written back at +25%). WRITE is still on after it.
void testBOnDepthWhileWriting() {
    Rig rig;
    const int t = rig.phazed;
    CHECK(rig.session().setMod(t, 0, lfo(kModFirstMacro, 0.6f)));
    for (int i = 0; i < kSteps; ++i) rig.session().setAutomation(t, rig.project().scene, modDepthLane(0), i, modDepthToLane(-0.5f));
    rig.at(t, 0, S::kDepth);
    rig.tap(START);
    rig.frames(20);
    rig.session().setWriting(true);
    CHECK(rig.project().playing && rig.session().writing());
    rig.tap(B);
    rig.frames(30);
    CHECK(rig.mod(t, 0).depth == 0.25f);
    CHECK(!rig.session().hasAutomation(t, rig.project().scene, modDepthLane(0)));
    CHECK(rig.project().playing && rig.session().writing());
    // A turn after it is still written (WRITE was put back, not left off).
    rig.key(A, true), rig.frames(1);
    rig.tap(UP);
    rig.key(A, false);
    rig.frames(2);
    CHECK(rig.mod(t, 0).depth > 0.25f && rig.session().hasAutomation(t, rig.project().scene, modDepthLane(0)));
    rig.tap(START);
    rig.frames(5);
}

// While the song plays, a MOD whose DEPTH lane says -50% is drawn as a MOD whose own DEPTH is -50%:
// its line in the list (the DEPTH it reads, its picture turned over) and the heading's picture, pixel
// for pixel, on the same pass of two rigs that played alike.
void testTheLaneIsDrawnAsTheDepth() {
    Rig a, b;
    for (Rig* rig : {&a, &b}) {
        const int t = rig->phazed;
        CHECK(rig->session().setMod(t, 0, lfo(kModFirstMacro, rig == &a ? 0.3f : -0.5f)));
        if (rig == &a)
            for (int i = 0; i < kSteps; ++i) rig->session().setAutomation(t, rig->project().scene, modDepthLane(0), i, modDepthToLane(-0.5f));
        rig->at(t, 0, S::kRate);
        rig->frames(5);
        rig->tap(START);
        rig->frames(40);
        rig->draw();
    }
    CHECK(a.project().playing && b.project().playing);
    const int y = S::lineY(0);
    CHECK(a.canvas.part(S::kListX, y, S::kListW, S::kLineH) == b.canvas.part(S::kListX, y, S::kListW, S::kLineH));
    CHECK(a.canvas.part(S::kPaneX, S::kPaneY, S::kPaneW, S::kHeadH) == b.canvas.part(S::kPaneX, S::kPaneY, S::kPaneW, S::kHeadH));
    // DEPTH's row: its value and its bar (not the purple line and its words, which say a lane is written).
    const int row = S::rowY(2), barTop = row + S::kRowH / 2 - S::kBarH / 2;
    CHECK(a.canvas.part(S::kPaneX, row, S::kBarX - S::kPaneX, S::kRowH - 4) == b.canvas.part(S::kPaneX, row, S::kBarX - S::kPaneX, S::kRowH - 4));
    CHECK(a.canvas.part(S::kBarX, barTop, S::kBarW, S::kBarH) == b.canvas.part(S::kBarX, barTop, S::kBarW, S::kBarH));
    // ...and stopped, each its own (+30% against -50%): the lane is the song's, not the MOD's.
    for (Rig* rig : {&a, &b}) {
        rig->tap(START);
        rig->frames(5);
        rig->draw();
    }
    CHECK(a.canvas.part(S::kListX, y, S::kListW, S::kLineH) != b.canvas.part(S::kListX, y, S::kListW, S::kLineH));
}

} // namespace


// The other MOD's target is marked in the list of targets (owner, 2026-11-15): purple, underlined, from
// either MOD, and not at all when the other is OFF.
void testTheOtherModsTargetIsMarked() {
    Rig rig;
    const int t = rig.phazed;
    rig.session().setMod(t, 0, lfo(kModFirstMacro + 0));
    rig.session().setMod(t, 1, lfo(kModFirstMacro + 2));
    const auto purpleOnMacros = [&](int row) {
        ModScreen& tab = rig.at(t, row, S::kTarget);
        rig.key(A, true), rig.frames(1);
        CHECK(tab.picking());
        rig.draw();
        const int n = rig.count(S::kPickItemsX - 4, S::pickLineY(S::kPickMacros), S::kPaneW - (S::kPickItemsX - S::kPaneX), S::kPickLineH, ui::kPurple);
        const int other = tab.otherTarget();
        rig.key(B, true), rig.frames(1), rig.key(B, false), rig.key(A, false), rig.frames(2); // called off
        CHECK(!tab.picking());
        return std::make_pair(other, n);
    };
    auto from1 = purpleOnMacros(0), from2 = purpleOnMacros(2);
    CHECK(from1.first == kModFirstMacro + 2 && from1.second > 20);
    CHECK(from2.first == kModFirstMacro + 0 && from2.second > 20);
    rig.session().setMod(t, 1, ModSettings()); // MOD 2 OFF: nothing marked from MOD 1
    auto off = purpleOnMacros(0);
    CHECK(off.first == kModTargetNone && off.second == 0);
    CHECK(rig.mod(t, 0).target == kModFirstMacro + 0); // looking changed nothing
}

int main(int argc, char** argv) {
    SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
    for (int i = 1; i < argc; ++i) printing = printing || std::strcmp(argv[i], "--print") == 0;
    testTheTabAndTheTopBar();
    testTheListAndItsSettings();
    testTurningEachSetting();
    testTheListOfTargets();
    testTheRowWrittenByHand();
    testTheDiceAndUndo();
    testHoldBDeletes();
    testL1R1AndX();
    testAHeldThroughTheTracks();
    testTheHintsFit();
    testTheDotAndTheStepPlaying();
    testTheListRowAsThePane();
    testAHeldOnAStepsLine();
    testHoldBTakesASecond();
    testTheStickAndTheRepeat();
    testFree();
    testXOnTheDrums();
    testTheDepthLane();
    testBOnDepthWhileWriting();
    testTheLaneIsDrawnAsTheDepth();
    testTheOtherModsTargetIsMarked();
    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("the MOD tab: tests passed\n");
    return 0;
}
