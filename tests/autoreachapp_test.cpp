// Automation's reach (auto-reach, 2026-12-02), the app's half: WRITE from the mixer card (a track's LEVEL and PAN,
// the master's) and from FX's master and bus lines (the scene's lanes), the purple marks, B clearing, undo, COPY A
// BAR, NEXT SCENE, a scene copied and emptied, LOCK on the new lanes, the lane address (auto_lane.hpp), and the song
// file (new words appended; an old song read and written as it was).

#include <SDL.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "apotheca/engine.hpp"
#include "app.hpp"
#include "auto_lane.hpp"
#include "canvas.hpp"
#include "lock_pick.hpp"
#include "song_file.hpp"
#include "song_screen.hpp"

using namespace apotheca;

static int failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                 \
        }                                                               \
    } while (0)

namespace {

const int kStep = 6000; // at 120 BPM, 48 kHz
const SDL_Keycode A = SDLK_x, B = SDLK_z, X = SDLK_s, Y = SDLK_a, START = SDLK_RETURN, SELECT = SDLK_BACKSPACE;
const SDL_Keycode L2 = SDLK_1, R2 = SDLK_2;
const SDL_Keycode UP = SDLK_UP, DOWN = SDLK_DOWN, LEFT = SDLK_LEFT, RIGHT = SDLK_RIGHT;

struct Rig {
    std::unique_ptr<Engine> engine{new Engine};
    Input input;
    App app{*engine};
    Uint32 clock = 1000;

    void key(SDL_Keycode code, bool down) {
        SDL_Event event = {};
        event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        event.key.keysym.sym = code;
        ButtonEvent press;
        if (input.handle(event, press)) app.onButton(press, input);
    }
    void tap(SDL_Keycode code, int times = 1) { for (int i = 0; i < times; ++i) { key(code, true); key(code, false); } }
    void frames(int count) { for (int i = 0; i < count; ++i) { clock += 16; app.update(input, clock); } }
    void render(int audioFrames) {
        std::vector<float> out(2 * static_cast<std::size_t>(audioFrames));
        engine->render(out.data(), audioFrames);
    }
    // Playing, `steps` steps in and half one more: the frame's copy of where the song is taken.
    void playTo(int steps) {
        if (!project().playing) session().togglePlay(false);
        render(steps * kStep + kStep / 2);
        frames(1);
    }
    void stop() {
        if (project().playing) session().togglePlay(false);
        render(kStep);
        frames(1);
    }
    void settle() { frames(50); } // a burst of edits ends: a step of undo
    Session& session() { return app.session(); }
    Project& project() { return app.project(); }
    SongScreen& song() { return app.song(); }
};

bool near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

int writtenOn(const Project& p, const AutoLane& lane, int scene = 0) {
    int n = 0;
    for (int i = 0; i < kAutoSteps; ++i) n += laneStepIn(p, lane, scene, i) >= 0.f ? 1 : 0;
    return n;
}

// ---- the lane address ----------------------------------------------------------------------------

void testTheLaneAddress() {
    Rig rig;
    Session& session = rig.session();
    session.addTrack(TrackKind::Phazed);
    session.setEffect(kMasterTrack, 1, EffectKind::Filter);
    rig.frames(2);
    const Project& p = rig.project();
    char name[48];
    const auto named = [&](const AutoLane& l) { laneName(p, l, name, sizeof name); return std::string(name); };
    CHECK(named(trackLane(1, kAutoLevelLane)) == "LEVEL" && named(trackLane(1, kAutoPanLane)) == "PAN");
    CHECK(named(trackLane(1, kAutoSendLane)) == "ECHO SEND" && named(trackLane(1, kModDepthLane + 1)) == "MOD 2 DEPTH");
    CHECK(named(sceneLane(kSceneLevelLane)) == "MASTER LEVEL" && named(sceneLane(kScenePanLane)) == "MASTER PAN");
    CHECK(named(sceneLane(4)) == "CUTOFF, MASTER 2" && named(sceneLane(sceneLaneOfEffect(kSpaceBus, 0, 0))).find(", SPACE") != std::string::npos);
    CHECK(named(sceneLane(sceneLaneOfEffect(kEchoBus, 0, 0))).find(", ECHO") != std::string::npos);
    // What fits: an empty master slot's settings do not; LEVEL and PAN always; a MOD's DEPTH only with a MOD.
    CHECK(laneFits(p, sceneLane(4)) && !laneFits(p, sceneLane(0)) && laneFits(p, sceneLane(kSceneLevelLane)));
    CHECK(laneFits(p, sceneLane(6)) && !laneFits(p, sceneLane(6), false)); // the FILTER's TYPE: a choice
    CHECK(laneFits(p, trackLane(1, kAutoLevelLane)) && !laneFits(p, trackLane(1, kModDepthLane)) && !laneFits(p, trackLane(5, kAutoLevelLane)));
    CHECK(!laneKnown(sceneLane(kSceneLanes)) && !laneKnown(trackLane(kNumTracks, 0)) && !laneKnown(trackLane(1, kAutoLanes)) && !laneKnown(AutoLane{kMasterTrack, 0}));
    // The knobs: the mixer's as lane values, the master's settings as they are.
    session.setMix(1, -6, 25);
    session.setMix(kMasterTrack, 6, -50);
    CHECK(near(laneKnob(p, trackLane(1, kAutoLevelLane)), mixLaneOfDb(-6.f)) && near(laneKnob(p, trackLane(1, kAutoPanLane)), 0.75f));
    CHECK(near(laneKnob(p, sceneLane(kSceneLevelLane)), 1.f) && laneKnob(p, sceneLane(kScenePanLane)) == 0.f);
    CHECK(near(laneKnob(p, sceneLane(4)), session.effectData(kMasterTrack, 1).param[0]));
    // Its width: a cell's bars on a track, the scene's longest cell on the scene.
    session.setCellBars(1, 0, 4);
    CHECK(laneSteps(p, trackLane(0, 0), 0) == kSteps && laneSteps(p, trackLane(1, 0), 0) == 4 * kSteps && laneSteps(p, sceneLane(0), 0) == 4 * kSteps);
    // Written and read through it, a step of undo each; the same store as the old calls.
    rig.settle();
    const int steps = session.undoSteps();
    session.setLaneStep(sceneLane(4), 2, 17, 0.25f);
    session.setLaneStep(trackLane(1, kAutoPanLane), 2, 5, 0.75f);
    CHECK(session.laneStep(sceneLane(4), 2, 17) == 0.25f && rig.project().sceneAuto[2][4][17] == 0.25f && session.laneWritten(sceneLane(4), 2) && !session.laneWritten(sceneLane(4), 1));
    CHECK(rig.project().tracks[1].automation[2][kAutoPanLane][5] == 0.75f && session.hasAutomation(1, 2, kAutoPanLane) && session.hasSceneAutomation(2, 4));
    rig.settle();
    CHECK(session.undoSteps() == steps + 1);
    session.clearLane(sceneLane(4), 2);
    CHECK(!session.laneWritten(sceneLane(4), 2) && session.laneWritten(trackLane(1, kAutoPanLane), 2));
    // Nonsense through it is nothing.
    session.setLaneStep(sceneLane(kSceneLanes), 0, 0, 0.5f);
    session.setLaneStep(sceneLane(-1), 0, 0, 0.5f);
    session.setLaneStep(sceneLane(0), 0, kAutoSteps, 0.5f);
    session.setLaneStep(sceneLane(0), kMaxScenes, 0, 0.5f);
    session.clearLane(sceneLane(-1), 2); // (never "every lane")
    CHECK(!session.laneWritten(sceneLane(0), 0) && session.laneWritten(trackLane(1, kAutoPanLane), 2));
    session.setSceneAutomation(0, 3, 0, 7.f);
    CHECK(rig.project().sceneAuto[0][3][0] == 1.f);
}

// ---- WRITE from the mixer card -------------------------------------------------------------------

void testWriteFromTheMixerCard() {
    Rig rig;
    Session& session = rig.session();
    SongScreen& song = rig.song();
    session.addTrack(TrackKind::Phazed);
    rig.frames(2);
    session.view = View::Song;
    song.moveCursorTo(0, 1);
    rig.tap(UP);
    CHECK(song.cursorOnHead() && song.cursorColumn() == 1);
    const AutoLane level = trackLane(1, kAutoLevelLane), pan = trackLane(1, kAutoPanLane);
    // Stopped, or WRITE off: a turn is only a turn.
    rig.key(A, true);
    rig.tap(UP, 2);
    rig.key(A, false);
    CHECK(session.mixDb(1) == 2 && writtenOn(rig.project(), level) == 0);
    session.setWriting(true);
    rig.playTo(3);
    CHECK(rig.project().playStep == 3);
    // Playing with WRITE on: UP writes the LEVEL lane where the cell plays, LEFT the PAN lane.
    rig.key(A, true);
    rig.tap(UP);
    CHECK(session.mixDb(1) == 3 && writtenOn(rig.project(), level) == 1 && near(rig.project().tracks[1].automation[0][kAutoLevelLane][3], mixLaneOfDb(3.f)));
    CHECK(writtenOn(rig.project(), pan) == 0);
    rig.render(kStep);
    rig.frames(1);
    rig.tap(LEFT, 10);
    CHECK(writtenOn(rig.project(), pan) == 1 && near(rig.project().tracks[1].automation[0][kAutoPanLane][4], panLaneOf(-10.f / kPanMost)) && writtenOn(rig.project(), level) == 1);
    // At its end, held there: each press still writes (as a knob held on FX writes its setting).
    rig.tap(UP, 10);
    rig.render(kStep);
    rig.frames(1);
    rig.tap(UP);
    CHECK(session.mixDb(1) == kMixMostDb && near(rig.project().tracks[1].automation[0][kAutoLevelLane][5], 1.f));
    rig.key(A, false);
    // The engine plays what was written: step 4's level (+3 dB) is heard there.
    rig.stop();
    session.setMix(1, 0, 0);
    rig.playTo(3);
    rig.render(kStep / 4);
    CHECK(near(rig.engine->levelGiven(1), mixGain(3, false)));
    rig.stop();
    CHECK(rig.engine->levelGiven(1) == kUsualTrackLevel); // stopped: the knob
    // The master: the scene's lanes, by the scene's bar and step.
    song.moveCursorTo(0, rig.project().trackCount());
    rig.tap(RIGHT);
    CHECK(song.cursorOnMaster());
    rig.playTo(2);
    rig.key(A, true);
    rig.tap(DOWN);
    rig.tap(RIGHT);
    rig.key(A, false);
    CHECK(session.mixDb(kMasterTrack) == -1 && session.mixPan(kMasterTrack) == 1);
    CHECK(near(rig.project().sceneAuto[0][kSceneLevelLane][2], mixLaneOfDb(-1.f)) && near(rig.project().sceneAuto[0][kScenePanLane][2], panLaneOf(1.f / kPanMost)));
    CHECK(writtenOn(rig.project(), sceneLane(kSceneLevelLane)) == 1 && writtenOn(rig.project(), sceneLane(kScenePanLane)) == 1);
    rig.stop();
    // WRITE off: moves are moves.
    session.setWriting(false);
    rig.playTo(6);
    rig.key(A, true);
    rig.tap(DOWN);
    rig.key(A, false);
    CHECK(writtenOn(rig.project(), sceneLane(kSceneLevelLane)) == 1);
    rig.stop();
}

// The card while it plays shows the pattern's value; a purple name on what is automated; B clears it, a step of undo.
void testTheCardShowsAndClears() {
    Canvas canvas;
    CHECK(canvas.ok);
    if (!canvas.ok) return;
    Rig rig;
    Session& session = rig.session();
    SongScreen& song = rig.song();
    session.addTrack(TrackKind::Phazed);
    rig.frames(2);
    session.view = View::Song;
    song.moveCursorTo(0, 1);
    rig.tap(UP);
    session.setMix(1, -6, 0);
    session.setAutomation(1, 0, kAutoLevelLane, 2, mixLaneOfDb(-20.f));
    rig.settle();
    const int steps = session.undoSteps();
    rig.key(A, true);
    rig.frames(SongScreen::kMixCardMs / 16 + 2);
    const auto draw = [&] {
        rig.frames(1);
        canvas.clear();
        rig.app.draw(canvas.r, *canvas.fonts);
    };
    draw();
    const SongScreen::Place card = song.mixCard();
    const auto purpleIn = [&](int x0, int y0, int w, int h) {
        for (int y = y0; y < y0 + h; ++y)
            for (int x = x0; x < x0 + w; ++x)
                if (canvas.is(x, y, ui::kPurple)) return true;
        return false;
    };
    CHECK(purpleIn(card.x + 8, card.y + 4, 40, 12) && !purpleIn(card.x + 8, card.y + 32, 40, 12)); // the name LEVEL purple, PAN not
    CHECK(canvas.is(card.x + 10, card.y + 18, ui::kPurple) && !canvas.is(card.x + 10, card.y + 46, ui::kPurple)); // ...and its line
    CHECK(song.mixCardUp());
    // Playing on the written step: the card reads -20 DB, the knob is still -6.
    session.togglePlay(false);
    rig.render(2 * kStep + kStep / 2);
    draw();
    CHECK(session.mixDb(1) == -6 && near(session.laneNow(trackLane(1, kAutoLevelLane), -1.f), mixLaneOfDb(-20.f)));
    session.togglePlay(false);
    rig.render(kStep);
    rig.frames(1);
    // B on the card: 0 DB, the middle, and the LEVEL lane in this cell cleared. One step of undo.
    rig.tap(B);
    rig.key(A, false);
    CHECK(session.mixDb(1) == 0 && !session.hasAutomation(1, 0, kAutoLevelLane));
    rig.settle();
    CHECK(session.undoSteps() == steps + 1);
    CHECK(session.undo());
    CHECK(session.mixDb(1) == -6 && session.hasAutomation(1, 0, kAutoLevelLane) && near(rig.project().tracks[1].automation[0][kAutoLevelLane][2], mixLaneOfDb(-20.f)));
    // ...and the engine has it back: heard on step 3.
    session.togglePlay(false);
    rig.render(2 * kStep + 3 * kStep / 4);
    CHECK(near(rig.engine->levelGiven(1), mixGain(-20, false)));
    session.togglePlay(false);
    rig.render(kStep);
    // The master's card: B clears the scene's LEVEL and PAN in the scene worked on (not another's).
    session.setSceneAutomation(0, kSceneLevelLane, 1, 0.3f);
    session.setSceneAutomation(1, kSceneLevelLane, 1, 0.3f);
    song.moveCursorTo(0, rig.project().trackCount());
    rig.tap(RIGHT);
    rig.key(A, true);
    rig.tap(B);
    rig.key(A, false);
    CHECK(!session.hasSceneAutomation(0, kSceneLevelLane) && session.hasSceneAutomation(1, kSceneLevelLane));
}

// ---- WRITE from FX's master and bus lines ---------------------------------------------------------

void testWriteFromTheFxLines() {
    Canvas canvas;
    Rig rig;
    Session& session = rig.session();
    session.addTrack(TrackKind::Phazed);
    session.setEffect(kMasterTrack, 0, EffectKind::Filter);
    rig.frames(2);
    session.view = View::Effects;
    FxScreen& fx = rig.app.fx();
    session.setWriting(true);
    rig.playTo(5);
    // The master's first slot, CUTOFF: hold A, UP.
    fx.goTo(FxScreen::kMasterRow, 1);
    rig.frames(1);
    const float before = session.effectData(kMasterTrack, 0).param[0];
    rig.key(A, true);
    rig.tap(UP);
    rig.key(A, false);
    const float now = session.effectData(kMasterTrack, 0).param[0];
    CHECK(now != before && near(rig.project().sceneAuto[0][0][5], now) && writtenOn(rig.project(), sceneLane(0)) == 1);
    // ECHO's line: its second setting.
    fx.goTo(FxScreen::kBusRow, 2);
    rig.frames(1);
    rig.key(A, true);
    rig.tap(DOWN);
    rig.key(A, false);
    const int echoLane = sceneLaneOfEffect(kEchoBus, 0, 1);
    CHECK(near(rig.project().sceneAuto[0][echoLane][5], session.effectData(kEchoBus, 0).param[1]));
    // ...the second bar of a two-bar scene is index 16 on (the scene's bar, whatever the cell worked on).
    session.setCellBars(1, 0, 2);
    rig.stop();
    session.togglePlay(false);
    rig.render(kSteps * kStep + 2 * kStep + kStep / 2);
    rig.frames(1);
    CHECK(rig.project().playBar == 1 && rig.project().playStep == 2);
    fx.goTo(FxScreen::kMasterRow, 1);
    rig.key(A, true);
    rig.tap(UP);
    rig.key(A, false);
    CHECK(near(rig.project().sceneAuto[0][0][kSteps + 2], session.effectData(kMasterTrack, 0).param[0]));
    CHECK(near(session.laneNow(sceneLane(0), -1.f), rig.project().sceneAuto[0][0][kSteps + 2]) && session.lanePlaying(sceneLane(0)) == kSteps + 2); // shown as written
    // The screen shows the scene's lanes: the master's line has the purple line, the CUTOFF dial a purple name,
    // and while it plays the setting reads as the lane has it on the step.
    if (canvas.ok) {
        rig.frames(1);
        canvas.clear();
        rig.app.draw(canvas.r, *canvas.fonts);
        CHECK(canvas.is(FxScreen::kListX + 20, FxScreen::lineY(FxScreen::kMasterRow) + FxScreen::kLineH - 2, ui::kPurple));
        CHECK(!canvas.is(FxScreen::kListX + 20, FxScreen::lineY(FxScreen::kMasterRow + 1) + FxScreen::kLineH - 2, ui::kPurple));
        CHECK(canvas.is(FxScreen::kListX + 20, FxScreen::lineY(FxScreen::kBusRow) + FxScreen::kLineH - 2, ui::kPurple));
        bool purple = false;
        for (int y = FxScreen::kDialNameY; y < FxScreen::kDialNameY + 14; ++y)
            for (int x = FxScreen::dialX(0); x < FxScreen::dialX(0) + FxScreen::kDialW; ++x) purple = purple || canvas.is(x, y, ui::kPurple);
        CHECK(purple);
    }
    rig.render(kStep);
    rig.frames(1);
    CHECK(session.laneNow(sceneLane(0), -1.f) == -1.f && session.lanePlaying(sceneLane(0)) == kSteps + 3); // the next step: nothing written, the knob
    // B on the master's CUTOFF: its default, and its lane in this scene goes (WRITE on: not written again).
    rig.stop();
    session.setSceneAutomation(1, 0, 0, 0.4f); // another scene's: kept
    fx.goTo(FxScreen::kMasterRow, 1);
    rig.frames(1);
    rig.tap(B);
    CHECK(!session.hasSceneAutomation(0, 0) && session.hasSceneAutomation(1, 0) && session.hasSceneAutomation(0, echoLane));
    // Another effect in the master's slot: what was written for the old one goes, in every scene.
    session.setEffect(kMasterTrack, 0, EffectKind::Drive);
    CHECK(!session.hasSceneAutomation(1, 0) && session.hasSceneAutomation(0, echoLane));
    // Another TYPE of the same family: the lanes go with the settings by name (as a track's).
    session.setEffect(kSpaceBus, 0, EffectKind::Hall);
    for (int p = 0; p < effectInfo(EffectKind::Hall).params; ++p) session.setSceneAutomation(3, sceneLaneOfEffect(kSpaceBus, 0, p), 7, 0.6f);
    CHECK(changeEffectType(session, kSpaceBus, 0, EffectKind::Plate));
    CHECK(session.effectData(kSpaceBus, 0).kind == static_cast<int>(EffectKind::Plate));
    int carried = 0, kept = 0;
    for (int p = 0; p < 4; ++p) {
        carried += session.laneStep(sceneLane(sceneLaneOfEffect(kSpaceBus, 0, p)), 3, 7) >= 0.f ? 1 : 0;
        kept += p < effectInfo(EffectKind::Plate).params && effectCarryFrom(EffectKind::Hall, EffectKind::Plate, p) >= 0 ? 1 : 0;
    }
    CHECK(kept > 0 && carried == kept);
    session.setWriting(false);
}

// ---- undo, COPY A BAR, NEXT SCENE, a scene copied and emptied --------------------------------------

void testUndoAndScenes() {
    Rig rig;
    Session& session = rig.session();
    session.addTrack(TrackKind::Phazed);
    session.setEffect(kMasterTrack, 0, EffectKind::Filter);
    rig.frames(2);
    rig.settle();
    int steps = session.undoSteps();
    session.setSceneAutomation(0, 0, 3, 0.2f);
    session.setAutomation(1, 0, kAutoLevelLane, 3, 0.4f);
    rig.settle();
    CHECK(session.undoSteps() == steps + 1);
    CHECK(session.undo());
    CHECK(!session.hasSceneAutomation(0, 0) && !session.hasAutomation(1, 0, kAutoLevelLane));
    // ...and the engine with it: nothing moves on step 4.
    session.togglePlay(false);
    rig.render(3 * kStep + 3 * kStep / 4);

    CHECK(rig.engine->sceneLaneCentre(0) == session.effectData(kMasterTrack, 0).param[0]);
    session.togglePlay(false);
    rig.render(kStep);
    CHECK(session.redo());
    CHECK(session.hasSceneAutomation(0, 0) && near(rig.project().sceneAuto[0][0][3], 0.2f) && session.hasAutomation(1, 0, kAutoLevelLane));
    session.togglePlay(false);
    rig.render(3 * kStep + 3 * kStep / 4);
    CHECK(near(rig.engine->sceneLaneCentre(0), 0.2f));
    session.togglePlay(false);
    rig.render(kStep);
    rig.frames(1);

    // COPY A BAR carries a track's LEVEL and PAN (its own lanes); the scene's lanes are the scene's, not a cell's.
    session.setCellBars(1, 0, 2);
    session.setAutomation(1, 0, kAutoPanLane, 2, 0.9f);
    CHECK(session.copyBar(1, 0, 0) == Session::BarCopy::Done);
    CHECK(session.pasteBar(1, 0, 1) == Session::BarCopy::Done);
    CHECK(near(rig.project().tracks[1].automation[0][kAutoPanLane][kSteps + 2], 0.9f) && near(rig.project().tracks[1].automation[0][kAutoLevelLane][kSteps + 3], 0.4f));
    CHECK(rig.project().sceneAuto[0][0][kSteps + 3] < 0.f);

    // NEXT SCENE: the copy has the scene's lanes too; the scenes after it move with theirs.
    session.setSceneAutomation(1, kSceneLevelLane, 0, 0.7f);
    rig.settle();
    steps = session.undoSteps();
    CHECK(session.nextScene(0) == 1);
    CHECK(near(rig.project().sceneAuto[1][0][3], 0.2f) && near(rig.project().sceneAuto[0][0][3], 0.2f));
    CHECK(near(rig.project().sceneAuto[2][kSceneLevelLane][0], 0.7f) && !session.hasSceneAutomation(1, kSceneLevelLane));
    CHECK(near(rig.project().tracks[1].automation[1][kAutoPanLane][2], 0.9f));
    // The engine moved with it: scene 3 (the old 2) plays its LEVEL lane.
    {
        Command play;
        play.type = Command::Play;
        play.a = 2;
        play.b = 1;
        rig.engine->send(play);
        rig.render(3 * kStep / 4);
        CHECK(near(rig.engine->masterLevelGiven(), mixGainOfLane(0.7f, 1.f)));
        Command stop;
        stop.type = Command::Stop;
        rig.engine->send(stop);
        rig.render(kStep);
        play.a = 0; // the copy (made at 0, the scene it was copied from moved to 1): the engine was given its lanes with the move
        rig.engine->send(play);
        rig.render(3 * kStep + 3 * kStep / 4);
        CHECK(near(rig.engine->sceneLaneCentre(0), 0.2f));
        rig.engine->send(stop);
        rig.render(kStep);
        rig.frames(1);
    }
    CHECK(session.undo()); // the copy taken back: the lanes back where they were
    CHECK(near(rig.project().sceneAuto[1][kSceneLevelLane][0], 0.7f) && !session.hasSceneAutomation(2, kSceneLevelLane));
    {
        Command play;
        play.type = Command::Play;
        play.a = 1;
        play.b = 1;
        rig.engine->send(play);
        rig.render(3 * kStep / 4);
        CHECK(near(rig.engine->masterLevelGiven(), mixGainOfLane(0.7f, 1.f)));
        Command stop;
        stop.type = Command::Stop;
        rig.engine->send(stop);
        rig.render(kStep);
        rig.frames(1);
    }
    // A scene copied (R1 on SONG) and pasted on another takes the scene's lanes with it, over the other's own.
    session.setSceneAutomation(4, kScenePanLane, 9, 0.1f);
    CHECK(session.copyScene(0) == Session::SceneCopy::Done);
    CHECK(session.pasteScene(4) == Session::SceneCopy::Done);
    CHECK(near(rig.project().sceneAuto[4][0][3], 0.2f) && !session.hasSceneAutomation(4, kScenePanLane));
    CHECK(session.copyScene(4) == Session::SceneCopy::Done && session.pasteScene(4) == Session::SceneCopy::Same);
    // A scene emptied (hold B on REPEATS): its lanes go, a step of undo.
    rig.settle();
    steps = session.undoSteps();
    CHECK(session.clearScene(4) == Session::SceneClear::Done && !session.hasSceneAutomation(4, 0));
    rig.settle();
    CHECK(session.undoSteps() == steps + 1 && session.undo() && session.hasSceneAutomation(4, 0));
    // A scene with only scene lanes is not empty to emptying (it has something to take).
    session.clearScene(4);
    session.setSceneAutomation(6, 2, 0, 0.5f);
    CHECK(session.clearScene(6) == Session::SceneClear::Done && session.clearScene(6) == Session::SceneClear::AlreadyEmpty);
}

// ---- LOCK on the new lanes ----------------------------------------------------------------------

void testLocks() {
    Rig rig;
    Session& session = rig.session();
    session.setEffect(kEchoBus, 0, EffectKind::Tape);
    session.view = View::Pattern;
    rig.frames(2);
    const Project& p = rig.project();
    int picks[kLockLanes];
    const int count = lockLanes(p, 0, picks);
    bool level = false, pan = false, masterLevel = false, echo = false, masterSlot = false;
    for (int i = 0; i < count; ++i) {
        level = level || picks[i] == kAutoLevelLane;
        pan = pan || picks[i] == kAutoPanLane;
        masterLevel = masterLevel || picks[i] == kLockScenePicks + kSceneLevelLane;
        echo = echo || (picks[i] >= kLockScenePicks + kSceneBusLane && picks[i] < kLockScenePicks + kSceneBusLane + 4);
        masterSlot = masterSlot || (picks[i] >= kLockScenePicks && picks[i] < kLockScenePicks + kSceneLevelLane);
    }

    CHECK(level && pan && masterLevel && echo && !masterSlot); // (no effect on the master: none of its settings)
    // A lock on the master's LEVEL, through the list: X on BARS, Y opens it, DOWN to the pick, A takes it.
    int at = -1;
    for (int i = 0; i < count; ++i)
        if (picks[i] == kLockScenePicks + kSceneLevelLane) at = i;
    rig.app.drums().moveCursorTo(0, 0);
    rig.tap(UP);
    rig.tap(LEFT);
    rig.tap(X);
    CHECK(session.locking());
    rig.app.drums().moveCursorTo(0, 5);
    rig.tap(Y);
    rig.tap(DOWN, at);
    rig.tap(A);
    rig.tap(R2); // up a tenth from the knob (0 dB: 40/46), to the tenth: 1.0
    CHECK(near(p.sceneAuto[0][kSceneLevelLane][5], std::round((mixLaneOfDb(0.f) + 0.1f) * 10.f) / 10.f));
    CHECK(std::string(rig.app.undoSaid()).find("MASTER LEVEL") != std::string::npos);
    rig.tap(B);
    CHECK(!session.hasSceneAutomation(0, kSceneLevelLane));
    // Its step is the scene's: on a one-bar cell in a two-bar scene, bar 1 of the grid is the scene's bar 1.
    CHECK(lockIndex(p, 0, kLockScenePicks, 0, 0, 5) == 5 && lockIndex(p, 0, kAutoLevelLane, 0, 0, 5) == 5);
    session.setCellBars(0, 0, 1);
    rig.project().tracks[0].fill[0] = kFillOn; // the cell's FILL stands in the scene's last bar
    CHECK(lockIndex(p, 0, kLockScenePicks, 0, kFillSlot, 5) == p.lastBar(0) * kSteps + 5 && lockIndex(p, 0, kAutoLevelLane, 0, kFillSlot, 5) == kFillSlot * kSteps + 5);
    rig.tap(X); // the dice across the bar
    int rolled = 0;
    for (int s = 0; s < kSteps; ++s) rolled += p.sceneAuto[0][kSceneLevelLane][s] >= 0.f ? 1 : 0;
    CHECK(rolled == kSteps);
}

// ---- the song file ----------------------------------------------------------------------------

void testTheSongFile() {
    std::unique_ptr<Project> song(new Project), back(new Project);
    song->tracks[1].kind = TrackKind::Phazed;
    // None written: no new word.
    std::string text = songText(*song);
    CHECK(text.find("sceneauto") == std::string::npos);
    song->tracks[1].automation[2][kAutoLevelLane][5] = 0.25f;
    song->tracks[1].automation[2][kAutoPanLane][kFillSlot * kSteps] = 1.f;
    song->sceneAuto[0][kSceneLevelLane][17] = 0.5f;
    song->sceneAuto[40][kSceneBusLane + 7][127] = 0.125f;
    text = songText(*song);
    CHECK(text.find("\nsceneauto 1 8 17 0.5\n") != std::string::npos && text.find("\nsceneauto 41 17 127 0.125\n") != std::string::npos);
    CHECK(text.find("\nauto 3 24 5 0.25\n") != std::string::npos && text.find("\nauto 3 25 112 1\n") != std::string::npos);
    CHECK(text.find("sceneauto") < text.find("\ntrack ")); // among the song's own lines
    CHECK(parseSong(text, *back));
    CHECK(back->sceneAuto[0][kSceneLevelLane][17] == 0.5f && back->sceneAuto[40][kSceneBusLane + 7][127] == 0.125f && !back->sceneAuto.has(1));
    CHECK(back->tracks[1].automation[2][kAutoLevelLane][5] == 0.25f && back->tracks[1].automation[2][kAutoPanLane][kFillSlot * kSteps] == 1.f);
    const std::string again = songText(*back); // (read, a synth track has its preset: written again, it is stable)
    CHECK(again.find("\nsceneauto 1 8 17 0.5\n") != std::string::npos && parseSong(again, *back) && songText(*back) == again);
    // Undo reads the song a part at a time: `sceneauto` is the song's own line.
    std::string head;
    std::vector<std::string> parts;
    CHECK(cutSong(text, head, parts) && head.find("sceneauto 1 8 17 0.5") != std::string::npos);
    CHECK(!cutSong(text + "sceneauto 1 0 0 0.5\n", head, parts));
    CHECK(sceneLanesText(*back).find("sceneauto 1 8") == 0 && sceneLanesText(ProjectHead()).empty());
    // Nonsense is passed over: a lane, a scene, a step not there; a value below 0; held to 1.
    CHECK(parseSong("apotheca-song 1\nsceneauto 1 18 0 0.5\nsceneauto 2 -1 0 0.5\ntrack drums\n", *back) && !back->sceneAuto.has(0) && !back->sceneAuto.has(1)); // no such lane: no piece made
    CHECK(parseSong("apotheca-song 1\nsceneauto 1 18 0 0.5\nsceneauto 0 1 0 0.5\nsceneauto 65 1 0 0.5\nsceneauto 1 1 128 0.5 3 -2 4 9 5.5 0.5\ntrack drums\n", *back));
    CHECK(!back->sceneAuto.has(0) || (back->sceneAuto[0][1][3] < 0.f && back->sceneAuto[0][1][4] == 1.f));
    CHECK(back->sceneAuto[0][1][4] == 1.f && back->sceneAuto[0][1][0] < 0.f);
    // An old song (no new words, an old lane): read and written again to the byte.
    const std::string old = "apotheca-song 1\ntempo 100\nrepeats 2 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\nbusfx 1 tape 0.5 0.5 0.5 1\nbusfx 2 hall 0.5 0.5 0.5 1\n";
    std::unique_ptr<Project> before(new Project);
    CHECK(parseSong(old + "track drums\nauto 1 3 0 0.5 4 0.25\n", *before));
    const std::string written = songText(*before);
    CHECK(written.find("sceneauto") == std::string::npos && written.find("\nauto 1 3 0 0.5 4 0.25\n") != std::string::npos);
    CHECK(parseSong(written, *back) && songText(*back) == written);
    // A song opened: the engine has its scene lanes (sent whole: Engine::setSceneLanes).
    Rig rig;
    song->sceneAuto[0][kSceneLevelLane][1] = 0.25f;
    rig.project() = *song;
    rig.session().applyProject();
    rig.frames(2);
    rig.session().togglePlay(false);
    rig.render(kStep + 3 * kStep / 4);
    CHECK(near(rig.engine->masterLevelGiven(), mixGainOfLane(0.25f, 1.f)));
    rig.render(kStep);
    CHECK(rig.engine->masterLevelGiven() == 1.f);
}

} // namespace

// ---- LEVEL and PAN on FX's MIX lines (fx-mix, owner 2026-12-02) --------------------------------------------------
//
// The track's MIX line (ECHO, SPACE, LEVEL, PAN) and the master's (LEVEL, PAN) behave as the sends: the cursor reaches
// them, hold A turns them (the SONG mixer's own values: the card and FX show one), the engine is told, B gives the
// usual (0 DB, the middle) and empties its lane here, a tap of A opens the lane, WRITE records, the purple marks, X held
// is the MOD (a track's; the master's takes none), L1 / R1 keeps the grip.
void testFxMixLines() {
    Canvas canvas, scratch;
    Rig rig;
    Session& session = rig.session();
    Project& project = rig.project();
    session.addTrack(TrackKind::Phazed);
    rig.frames(2);
    session.view = View::Effects;
    FxScreen& fx = rig.app.fx();
    const int S = FxScreen::kSendsRow, M = FxScreen::kMasterMixRow;
    rig.frames(1);
    const int t = project.track;
    const AutoLane level = trackLane(t, kAutoLevelLane), pan = trackLane(t, kAutoPanLane);
    const AutoLane masterLevel = sceneLane(kSceneLevelLane), masterPan = sceneLane(kScenePanLane);
    const auto at = [&](int row, int column) { return fx.cursorRow() == row && fx.cursorColumn() == column; };

    // The cursor: RIGHT from the MIX line is ECHO, DOWN SPACE, LEVEL, PAN, and it stops; LEFT the list. The master's
    // MIX is the list's last line (round from the top), RIGHT its LEVEL, DOWN its PAN.
    fx.goTo(S, 0);
    rig.tap(RIGHT);
    rig.tap(DOWN, 2);
    CHECK(at(S, 3) && fx.laneHere() == level && fx.knobHere() == kModTargetLevel);
    rig.tap(DOWN);
    CHECK(at(S, 4) && fx.laneHere() == pan && fx.knobHere() == kModTargetPan);
    rig.tap(DOWN);
    CHECK(at(S, 4));
    rig.tap(LEFT);
    CHECK(at(S, 0));
    fx.goTo(0, 0);
    rig.tap(UP);
    CHECK(at(M, 0) && fx.settings(M) == 2);
    rig.tap(RIGHT);
    CHECK(at(M, 1) && fx.laneHere() == masterLevel && fx.knobHere() == -1);
    rig.tap(DOWN);
    CHECK(at(M, 2) && fx.laneHere() == masterPan);
    rig.tap(DOWN);
    CHECK(at(M, 2));

    // Hold A + UP / DOWN: LEVEL a whole dB, PAN a step (UP to the right); the mixer's values, and the engine is told.
    fx.goTo(S, 3);
    rig.key(A, true);
    rig.tap(UP, 3);
    CHECK(session.mixDb(t) == 3 && session.mixPan(t) == 0);
    rig.tap(DOWN, 5);
    rig.key(A, false);
    rig.frames(1);
    CHECK(session.mixDb(t) == -2 && !fx.lane().isOpen()); // (turned: A's let go is no tap)
    rig.render(kStep);
    CHECK(near(rig.engine->levelGiven(t), mixGain(-2, false)));
    fx.goTo(S, 4);
    rig.key(A, true);
    rig.tap(DOWN, 4);
    CHECK(session.mixPan(t) == -4 && session.mixDb(t) == -2);
    rig.tap(LEFT), rig.tap(RIGHT); // (A + LEFT / RIGHT: nothing here, no TYPE)
    CHECK(session.mixPan(t) == -4 && at(S, 4));
    rig.key(A, false);
    // The stick, A held: the mixer card's pace (60 a second), and the end stops it: hard left.
    rig.key(A, true);
    rig.key(SDLK_k, true); // (the stick down)
    rig.frames(90);
    rig.key(SDLK_k, false);
    rig.key(A, false);
    rig.frames(1);
    CHECK(session.mixPan(t) == -kPanMost && session.mixDb(t) == -2);
    rig.render(kStep);
    float left = 0.f, right = 0.f;
    rig.engine->panGiven(t, left, right);
    CHECK(left > 0.9f && right < 1e-3f);
    // ...and a quarter of a second of it: the card's pace, from where it was.
    session.setMix(t, -2, 0);
    rig.key(A, true);
    rig.key(SDLK_i, true); // (the stick up: to the right)
    rig.frames(16);
    rig.key(SDLK_i, false);
    rig.key(A, false);
    rig.frames(1);
    const float expected = kMixPanPerSecond * ui::gStickSpeed * 16.f * 0.016f; // (times STICK SPEED, as every stick pace)
    CHECK(std::fabs(static_cast<float>(session.mixPan(t)) - expected) <= 2.f);
    // The part of a step the stick has not yet given is let go with the stick (and with another track): two pushes
    // of most of a step each, the stick let go between, turn nothing; held on, the same two give a step.
    const float frame = kMixPanPerSecond * ui::gStickSpeed * 0.016f; // (what a frame of the stick gives)
    CHECK(frame > 0.5f && frame < 1.f);
    const int panWas = session.mixPan(t);
    rig.key(A, true);
    rig.key(SDLK_i, true), rig.frames(1), rig.key(SDLK_i, false), rig.frames(1);
    rig.key(SDLK_i, true), rig.frames(1), rig.key(SDLK_i, false), rig.frames(1);
    CHECK(session.mixPan(t) == panWas);
    rig.key(SDLK_i, true), rig.frames(2), rig.key(SDLK_i, false), rig.frames(1);
    CHECK(session.mixPan(t) == panWas + 1);
    rig.key(A, false);
    rig.frames(1);
    // The master's: hold A + UP on its LEVEL, DOWN on its PAN.
    fx.goTo(M, 1);
    rig.key(A, true);
    rig.tap(UP, 2);
    rig.key(A, false);
    fx.goTo(M, 2);
    rig.key(A, true);
    rig.tap(DOWN, 3);
    rig.key(A, false);
    CHECK(session.mixDb(kMasterTrack) == 2 && session.mixPan(kMasterTrack) == -3 && project.masterDb == 2);

    // The card and FX show one value: turned on SONG's card, FX reads it (drawn on the LEVEL row).
    session.view = View::Song;
    rig.frames(1);
    rig.song().moveCursorTo(0, t);
    rig.tap(UP);
    rig.key(A, true);
    rig.tap(UP);
    rig.key(A, false);
    CHECK(session.mixDb(t) == -1);
    session.view = View::Effects;
    fx.goTo(S, 3);
    if (canvas.ok) {
        rig.frames(1);
        canvas.clear();
        rig.app.draw(canvas.r, *canvas.fonts);
        const float y = static_cast<float>(FxScreen::mixRowY(S, 2) + FxScreen::sendValueY(FxScreen::kMixH));
        CHECK(inked(canvas, scratch, 2, FxScreen::kPaneX + 12.f, y, "-1 DB", ui::kTeal));
        const float py = static_cast<float>(FxScreen::mixRowY(S, 3) + FxScreen::sendValueY(FxScreen::kMixH));
        char words[16];
        mixPanWords(session.mixPan(t), words, sizeof words);
        CHECK(session.mixPan(t) > 0 && inked(canvas, scratch, 2, FxScreen::kPaneX + 12.f, py, words, ui::kText));
        CHECK(inked(canvas, scratch, 0, FxScreen::kPaneX + 12.f, FxScreen::mixRowY(S, 2) + 12.f, "LEVEL", ui::kDim));
    }

    // B: its usual, and its lane in this cell emptied (another scene's kept); the other of the two is left.
    session.setLaneStep(level, 0, 3, 0.2f);
    session.setLaneStep(level, 1, 3, 0.2f);
    session.setLaneStep(pan, 0, 3, 0.2f);
    fx.goTo(S, 3);
    rig.tap(B);
    CHECK(session.mixDb(t) == 0 && session.mixPan(t) != 0 && writtenOn(project, level) == 0 && writtenOn(project, level, 1) == 1 && writtenOn(project, pan) == 1);
    fx.goTo(S, 4);
    rig.tap(B);
    CHECK(session.mixPan(t) == 0 && writtenOn(project, pan) == 0);
    session.setLaneStep(masterPan, 0, 3, 0.2f);
    fx.goTo(M, 2);
    rig.tap(B);
    CHECK(session.mixPan(kMasterTrack) == 0 && session.mixDb(kMasterTrack) == 2 && writtenOn(project, masterPan) == 0);
    fx.goTo(M, 1);
    rig.tap(B);
    CHECK(session.mixDb(kMasterTrack) == 0);
    // B on the MIX line in the list: the sends emptied, LEVEL and PAN left; on the master's line, nothing.
    session.setSend(t, 0, 0.4f);
    session.setMix(t, -3, 5);
    fx.goTo(S, 0);
    rig.tap(B);
    CHECK(project.tracks[t].send[0] == 0.f && session.mixDb(t) == -3 && session.mixPan(t) == 5);
    session.setMix(kMasterTrack, -3, 5);
    session.setSend(t, 0, 0.4f);
    fx.goTo(M, 0);
    rig.tap(B);
    CHECK(session.mixDb(kMasterTrack) == -3 && session.mixPan(kMasterTrack) == 5 && project.tracks[t].send[0] == 0.4f);
    session.setSend(t, 0, 0.f);
    session.setMix(t, 0, 0);
    session.setMix(kMasterTrack, 0, 0);

    // A tap of A: the lane (a track's 24 and 25 in its cell; the master's the scene's), as on any knob.
    for (int c = 3; c <= 4; ++c) {
        fx.goTo(S, c);
        rig.frames(1);
        rig.tap(A);
        CHECK(fx.lane().isOpen() && fx.lane().lane() == (c == 3 ? level : pan));
        rig.tap(A);
        CHECK(!fx.lane().isOpen() && at(S, c));
    }
    for (int c = 1; c <= 2; ++c) {
        fx.goTo(M, c);
        rig.frames(1);
        rig.tap(A);
        CHECK(fx.lane().isOpen() && fx.lane().lane() == (c == 1 ? masterLevel : masterPan) && fx.lane().scene() == 0);
        rig.tap(A);
        CHECK(!fx.lane().isOpen());
    }

    // WRITE, playing: a turn writes where the cell plays (a track's), where the scene plays (the master's).
    session.setWriting(true);
    rig.playTo(3);
    fx.goTo(S, 3);
    rig.key(A, true);
    rig.tap(UP);
    rig.key(A, false);
    CHECK(writtenOn(project, level) == 1 && near(project.tracks[t].automation[0][kAutoLevelLane][3], mixLaneOfDb(1.f)));
    fx.goTo(S, 4);
    rig.key(A, true);
    rig.tap(UP, 2);
    rig.key(A, false);
    CHECK(writtenOn(project, pan) == 1 && near(project.tracks[t].automation[0][kAutoPanLane][3], panLaneOf(2.f / kPanMost)));
    fx.goTo(M, 1);
    rig.key(A, true);
    rig.tap(DOWN);
    rig.key(A, false);
    CHECK(writtenOn(project, masterLevel) == 1 && near(project.sceneAuto[0][kSceneLevelLane][3], mixLaneOfDb(-1.f)) && writtenOn(project, masterPan) == 0);
    rig.stop();
    session.setWriting(false);
    // The purple marks: the line in the list, the row's line under its bar and its words; none on PAN of the master.
    if (canvas.ok) {
        const auto draw = [&] {
            rig.frames(1);
            canvas.clear();
            rig.app.draw(canvas.r, *canvas.fonts);
        };
        fx.goTo(S, 3);
        draw();
        CHECK(canvas.is(FxScreen::kListX + 20, FxScreen::lineY(S) + FxScreen::kLineH - 2, ui::kPurple));
        CHECK(canvas.is(FxScreen::kPaneX + 50, FxScreen::mixRowY(S, 2) + FxScreen::sendLineY(FxScreen::kMixH), ui::kPurple));
        CHECK(canvas.is(FxScreen::kPaneX + 50, FxScreen::mixRowY(S, 3) + FxScreen::sendLineY(FxScreen::kMixH), ui::kPurple));
        CHECK(!canvas.is(FxScreen::kPaneX + 50, FxScreen::mixRowY(S, 0) + FxScreen::sendLineY(FxScreen::kMixH), ui::kPurple));
        fx.goTo(M, 1);
        draw();
        CHECK(canvas.is(FxScreen::kListX + 20, FxScreen::lineY(M) + FxScreen::kLineH - 2, ui::kPurple));
        CHECK(canvas.is(FxScreen::kPaneX + 50, FxScreen::mixRowY(M, 0) + FxScreen::sendLineY(FxScreen::kSendH), ui::kPurple));
        CHECK(!canvas.is(FxScreen::kPaneX + 50, FxScreen::mixRowY(M, 1) + FxScreen::sendLineY(FxScreen::kSendH), ui::kPurple));
        CHECK(inked(canvas, scratch, 0, FxScreen::kPaneX + 12.f, FxScreen::mixRowY(M, 0) + static_cast<float>(FxScreen::kSendWordsY), "moves with the pattern", ui::kPurple));
        // Nothing written on the track's LEVEL in the cell worked on: no purple there (another scene's is not this one's).
        session.clearLane(level, 0);
        session.clearLane(pan, 0);
        fx.goTo(S, 3);
        draw();
        CHECK(!canvas.is(FxScreen::kPaneX + 50, FxScreen::mixRowY(S, 2) + FxScreen::sendLineY(FxScreen::kMixH), ui::kPurple));
        CHECK(!canvas.is(FxScreen::kListX + 20, FxScreen::lineY(S) + FxScreen::kLineH - 2, ui::kPurple));
    }

    // What is drawn, off the screen: the list's little bars (LEVEL from the bottom of its range, PAN from the middle out,
    // each with its tick), the pane's PAN bar from the middle the way it stands, the purple line for PAN alone, and
    // while the song plays the pattern's LEVEL in words (as the card).
    if (canvas.ok) {
        const auto draw = [&] {
            rig.frames(1);
            canvas.clear();
            rig.app.draw(canvas.r, *canvas.fonts);
        };
        session.setMix(t, -40, -kPanMost); // LEVEL at the bottom of its range, PAN hard left
        fx.goTo(S, 4);
        draw();
        const int lowY = FxScreen::littleBarY(*canvas.fonts, S, false) + 2;
        CHECK(FxScreen::littleBarY(*canvas.fonts, S, true) + 8 <= FxScreen::littleBarY(*canvas.fonts, S, false)); // E S over L P
        const int lx = FxScreen::kNameX + FxScreen::kLittleBarX, px = lx + FxScreen::kLittleStep, w = FxScreen::kLittleW;
        CHECK(canvas.run(lx, lowY, ui::kText) == 0 && canvas.run(px, lowY, ui::kText) == w / 2 + 1); // (PAN: the left half lit, up to its tick)
        session.setMix(t, kMixMostDb, kPanMost);
        draw();
        CHECK(canvas.run(lx, lowY, ui::kText) == w && canvas.run(px, lowY, ui::kText) == 0 && canvas.run(px + w / 2 + 1, lowY, ui::kText) == w / 2 - 1);
        // The pane's PAN bar: hard right, lit from the middle to the right end; nothing left of the middle.
        const int barY = FxScreen::mixRowY(S, 3) + FxScreen::sendBarY(FxScreen::kMixH) + 6, barX = FxScreen::kPaneX + 12, barW = FxScreen::kPaneW - 24;
        CHECK(canvas.run(barX, barY, ui::kLine) == barW / 2 && canvas.run(barX + barW / 2 + 1, barY, ui::kTeal) == barW / 2 - 1);
        session.setMix(t, 0, 0);
        // PAN alone written: the list's line purple, and PAN's row.
        session.setLaneStep(pan, 0, 5, 0.3f);
        draw();
        CHECK(canvas.is(FxScreen::kListX + 20, FxScreen::lineY(S) + FxScreen::kLineH - 2, ui::kPurple));
        CHECK(canvas.is(FxScreen::kPaneX + 50, FxScreen::mixRowY(S, 3) + FxScreen::sendLineY(FxScreen::kMixH), ui::kPurple) && !canvas.is(FxScreen::kPaneX + 50, FxScreen::mixRowY(S, 2) + FxScreen::sendLineY(FxScreen::kMixH), ui::kPurple));
        session.clearLane(pan, 0);
        // Playing: LEVEL reads the pattern's value on its step (written -12 DB on step 2; the knob 0 DB).
        session.setLaneStep(level, 0, 2, mixLaneOfDb(-12.f));
        rig.playTo(2);
        fx.goTo(S, 3);
        draw();
        CHECK(inked(canvas, scratch, 2, FxScreen::kPaneX + 12.f, FxScreen::mixRowY(S, 2) + static_cast<float>(FxScreen::sendValueY(FxScreen::kMixH)), "-12 DB", ui::kTeal));
        rig.stop();
        draw();
        CHECK(inked(canvas, scratch, 2, FxScreen::kPaneX + 12.f, FxScreen::mixRowY(S, 2) + static_cast<float>(FxScreen::sendValueY(FxScreen::kMixH)), "0 DB", ui::kTeal));
        session.clearLane(level, 0);
        // ...and PAN the pattern's (R 20 written on step 2; the knob the middle).
        session.setLaneStep(pan, 0, 2, panLaneOf(20.f / kPanMost));
        rig.playTo(2);
        fx.goTo(S, 4);
        draw();
        CHECK(inked(canvas, scratch, 2, FxScreen::kPaneX + 12.f, FxScreen::mixRowY(S, 3) + static_cast<float>(FxScreen::sendValueY(FxScreen::kMixH)), "R 20", ui::kTeal));
        rig.stop();
        session.clearLane(pan, 0);
    }
    // WRITE on, playing: B on LEVEL empties its lane in the cell, and the 0 DB it gives is not written back.
    session.setWriting(true);
    rig.playTo(4);
    fx.goTo(S, 3);
    rig.key(A, true);
    rig.tap(UP);
    rig.key(A, false);
    CHECK(writtenOn(project, level) == 1);
    rig.tap(B);
    CHECK(writtenOn(project, level) == 0 && session.mixDb(t) == 0 && session.writing());
    rig.stop();
    session.setWriting(false);
    // A held on a MIX line in the list opens no list of effects and tries nothing (the master's too: it is no slot).
    for (int row : {S, M}) {
        fx.goTo(row, 0);
        rig.key(A, true);
        rig.frames(1);
        CHECK(!fx.picking() && !fx.trying());
        rig.tap(DOWN);
        rig.tap(RIGHT);
        rig.key(A, false);
        rig.frames(1);
        CHECK(at(row, 0) && project.masterEffects[1].kind == 0 && session.mixDb(t) == 0 && session.mixPan(t) == 0);
    }

    // X held on LEVEL: its MOD (target kModTargetLevel), the fields in PAN's row; on PAN in LEVEL's; the master's: none.
    fx.goTo(S, 3);
    rig.frames(1);
    rig.key(X, true);
    rig.frames(1);
    CHECK(fx.modKnob().held() && fx.modKnob().target() == kModTargetLevel && fx.modPanelY() == FxScreen::mixRowY(S, 3) && fx.modPanelH() == FxScreen::kMixH);
    rig.tap(UP); // the first UP makes one
    CHECK(session.modData(t, 0).kind != kModOff && session.modData(t, 0).target == kModTargetLevel);
    if (canvas.ok) {
        rig.frames(1);
        canvas.clear();
        rig.app.draw(canvas.r, *canvas.fonts);
        const ModPlaces& p = kFxModPlaces;
        CHECK(inked(canvas, scratch, 0, p.lead, FxScreen::mixRowY(S, 3) + p.leadY, "LEVEL", ui::kDim));
    }
    rig.key(X, false);
    rig.frames(1);
    fx.goTo(S, 4);
    rig.frames(1);
    rig.key(X, true);
    rig.frames(1);
    CHECK(fx.modKnob().held() && fx.modKnob().target() == kModTargetPan && fx.modPanelY() == FxScreen::mixRowY(S, 2));
    rig.key(X, false);
    rig.frames(1);
    fx.goTo(M, 1);
    rig.frames(1);
    rig.key(X, true);
    rig.frames(1);
    CHECK(!fx.modKnob().held());
    rig.key(X, false);
    rig.frames(1);

    // L1 / R1 with A held on LEVEL keeps the grip (a MIX line is the same on every track): the next track's turns.
    session.addTrack(TrackKind::Phazed);
    project.track = 0;
    rig.frames(1);
    fx.goTo(S, 3);
    const int before = session.mixDb(1);
    rig.key(A, true);
    rig.tap(SDLK_w); // R1
    rig.tap(UP);
    rig.key(A, false);
    CHECK(project.track == 1 && session.mixDb(1) == before + 1 && at(S, 3));
    // ...and the part of a step the stick had on one track is not carried to the next: most of a step of PAN on
    // track 2 (the stick held), R1, one frame more on track 1's... nothing there yet.
    project.track = 0;
    rig.frames(1);
    fx.goTo(S, 4);
    const int pan0 = session.mixPan(0), pan1 = session.mixPan(1);
    rig.key(A, true);
    rig.key(SDLK_i, true);
    rig.frames(1);
    rig.tap(SDLK_w); // R1, the stick still held
    rig.frames(1);
    rig.key(SDLK_i, false);
    rig.key(A, false);
    rig.frames(1);
    CHECK(project.track == 1 && session.mixPan(0) == pan0 && session.mixPan(1) == pan1);
}

int main() {
    SDL_SetHint(SDL_HINT_VIDEODRIVER, "offscreen");
    SDL_Init(0);
    testTheLaneAddress();
    testWriteFromTheMixerCard();
    testTheCardShowsAndClears();
    testWriteFromTheFxLines();
    testFxMixLines();
    testUndoAndScenes();
    testLocks();
    testTheSongFile();
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("autoreachapp tests passed\n");
    return 0;
}
