// Automation's reach (auto-reach, 2026-12-02), the engine's half: a track's LEVEL and PAN as lanes (24, 25), and
// THE SCENE'S LANES (kSceneLanes: the master's two slots, its LEVEL and PAN, ECHO's and SPACE's effect). Each lane
// glides to a written step over the first half of it, rests at its knob where nothing is written (the knob's own
// value exactly, to the bit), a MOD on LEVEL moves about it, Stop puts it back, a scene move carries the scene's own,
// a FILL plays its own LEVEL lane, and the song without any is as it was.

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "apotheca/engine.hpp"
#include "apotheca/mod_rule.hpp"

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

const int kStep = 6000; // frames in a step at 120 BPM and 48 kHz

Command make(Command::Type type, int track = 0, int a = 0, int b = 0, float value = 0.f) {
    Command c;
    c.type = type;
    c.track = track;
    c.a = a;
    c.b = b;
    c.value = value;
    return c;
}

std::vector<float> render(Engine& engine, int frames, int block = 0) {
    std::vector<float> out(2 * static_cast<std::size_t>(frames));
    if (block <= 0) {
        engine.render(out.data(), frames);
        return out;
    }
    for (int at = 0; at < frames; at += block) engine.render(out.data() + 2 * at, at + block <= frames ? block : frames - at);
    return out;
}

void autoStep(Engine& engine, int track, int lane, int index, float value, int scene = 0) {
    Command c = make(Command::SetAutomation, track, lane, index, value);
    c.scene = scene;
    engine.send(c);
}

void sceneStep(Engine& engine, int lane, int index, float value, int scene = 0) {
    Command c = make(Command::SetSceneAutomation, 0, lane, index, value);
    c.scene = scene;
    engine.send(c);
}

bool near(float a, float b, float tolerance = 1e-5f) { return std::fabs(a - b) <= tolerance * (std::fabs(b) > 1.f ? std::fabs(b) : 1.f); }

// A synth track (1) holding one note all bar long, so a level or an effect is heard.
std::unique_ptr<Engine> noteRig() {
    std::unique_ptr<Engine> engine(new Engine);
    CHECK(engine->addSynthTrack(1, SynthKind::Phazed));
    Command note = make(Command::SetNote, 1, 0, 0, 0.8f);
    note.c = 45;
    note.d = 16;
    engine->send(note);
    return engine;
}

// ---- a track's LEVEL and PAN ----------------------------------------------------------------------

void testTrackLevelLane() {
    std::unique_ptr<Engine> engine = noteRig();
    const float knob = kUsualTrackLevel * std::pow(10.f, -6.f / 20.f);
    engine->send(make(Command::SetTrackLevel, 1, 0, 0, knob));
    render(*engine, 64);
    CHECK(engine->levelGiven(1) == knob && near(engine->laneCentre(1, kAutoLevelLane), mixLaneOfDb(-6.f)));
    autoStep(*engine, 1, kAutoLevelLane, 4, mixLaneOfDb(-20.f));
    engine->send(make(Command::Play));
    render(*engine, 3 * kStep + kStep / 2);
    CHECK(engine->levelGiven(1) == knob); // step 4 (index 3): nothing written, the knob's own gain to the bit
    render(*engine, kStep / 2 + kStep / 8);  // index 4, an eighth in: on its way down, not there yet
    const float target = kUsualTrackLevel * std::pow(10.f, -20.f / 20.f);
    CHECK(engine->levelGiven(1) < knob && engine->levelGiven(1) > target * 1.01f);
    render(*engine, kStep / 2);              // past its middle: there
    CHECK(near(engine->levelGiven(1), target, 1e-4f) && near(engine->laneCentre(1, kAutoLevelLane), mixLaneOfDb(-20.f)));
    render(*engine, kStep);                  // index 5: back up to the knob, exactly
    CHECK(engine->levelGiven(1) == knob);
    // Stopped part-way down: Stop puts the knob back, exactly.
    engine->send(make(Command::Stop));
    render(*engine, kStep);
    engine->send(make(Command::Play));
    render(*engine, 4 * kStep + 3 * kStep / 4);
    CHECK(near(engine->levelGiven(1), target, 1e-4f));
    engine->send(make(Command::Stop));
    render(*engine, 64);
    CHECK(engine->levelGiven(1) == knob && engine->laneCentre(1, kAutoLevelLane) == mixLaneOfGain(knob, kUsualTrackLevel));
    // A step written at the knob's own value gives the knob's gain exactly (not the lane's dB worked out again).
    autoStep(*engine, 1, kAutoLevelLane, 2, mixLaneOfGain(knob, kUsualTrackLevel));
    engine->send(make(Command::Play));
    render(*engine, 2 * kStep + 3 * kStep / 4);
    CHECK(engine->levelGiven(1) == knob);
    // The knob turned while it plays: the unwritten steps follow it, the written one stays.
    engine->send(make(Command::SetTrackLevel, 1, 0, 0, kUsualTrackLevel));
    render(*engine, kStep);
    CHECK(engine->levelGiven(1) == kUsualTrackLevel);
    render(*engine, kStep); // index 4
    CHECK(near(engine->levelGiven(1), target, 1e-4f));
    engine->send(make(Command::Stop));
    render(*engine, 64);
    CHECK(engine->levelGiven(1) == kUsualTrackLevel);
}

void testTrackPanLane() {
    std::unique_ptr<Engine> engine = noteRig();
    float left = 0.f, right = 0.f;
    autoStep(*engine, 1, kAutoPanLane, 1, 0.f);  // hard left
    autoStep(*engine, 1, kAutoPanLane, 2, 1.f);  // hard right
    engine->send(make(Command::Play));
    render(*engine, 3 * kStep / 4);
    engine->panGiven(1, left, right);
    CHECK(left == 1.f && right == 1.f); // the middle, untouched
    render(*engine, kStep);
    engine->panGiven(1, left, right);
    CHECK(right == 0.f && near(left, std::sqrt(2.f)));
    render(*engine, kStep);
    engine->panGiven(1, left, right);
    CHECK(left == 0.f && near(right, std::sqrt(2.f)));
    render(*engine, kStep);
    engine->panGiven(1, left, right);
    CHECK(left == 1.f && right == 1.f); // back in the middle, exactly
    // Heard: the hard-left step is on the left alone.
    engine->send(make(Command::Stop));
    render(*engine, 48000);
    engine->send(make(Command::Play));
    render(*engine, kStep + 3 * kStep / 4);
    const std::vector<float> out = render(*engine, kStep / 4);
    float l = 0.f, r = 0.f;
    for (std::size_t i = 0; i < out.size(); i += 2) l = std::fmax(l, std::fabs(out[i])), r = std::fmax(r, std::fabs(out[i + 1]));
    CHECK(l > 0.01f && r < l * 0.01f);
}

void testModOnTopOfLevel() {
    std::unique_ptr<Engine> engine = noteRig();
    ModSettings mod;
    mod.kind = kModStepper;
    mod.target = kModTargetLevel;
    mod.depth = 0.5f;
    for (float& s : mod.steps) s = 1.f;
    CHECK(engine->setMod(1, 0, mod));
    autoStep(*engine, 1, kAutoLevelLane, 2, mixLaneOfDb(-12.f));
    engine->send(make(Command::Play));
    render(*engine, 2 * kStep + 3 * kStep / 4);
    const float lane = mixGainOfLane(mixLaneOfDb(-12.f), kUsualTrackLevel), added = engine->modShown(1, 0);
    CHECK(added > 0.1f && near(engine->levelGiven(1), modLevelGiven(lane, added), 1e-4f)); // the MOD about the lane
    render(*engine, kStep);
    CHECK(near(engine->levelGiven(1), modLevelGiven(kUsualTrackLevel, engine->modShown(1, 0)), 1e-5f)); // about the knob
    engine->send(make(Command::Stop));
    render(*engine, 64);
    CHECK(engine->levelGiven(1) == kUsualTrackLevel); // Stop: the knob, nothing added
}

// A FILL plays its own LEVEL lane (bar kFillSlot), in the scene's last bar on its last time round.
void testTheFillsLevel() {
    std::unique_ptr<Engine> engine = noteRig();
    Command fill = make(Command::SetCellFill, 1, 1);
    engine->send(fill);
    autoStep(*engine, 1, kAutoLevelLane, kFillSlot * kSteps + 3, mixLaneOfDb(-30.f)); // the FILL's step 4
    autoStep(*engine, 1, kAutoLevelLane, 5, mixLaneOfDb(-10.f));                      // the cell's own step 6
    engine->send(make(Command::Play)); // one bar, played once a time round: every bar is the last, the FILL's
    render(*engine, 3 * kStep + 3 * kStep / 4);
    CHECK(near(engine->levelGiven(1), mixGainOfLane(mixLaneOfDb(-30.f), kUsualTrackLevel), 1e-4f));
    render(*engine, 2 * kStep);
    CHECK(engine->levelGiven(1) == kUsualTrackLevel); // the cell's own step 6 is not the FILL's
}

// ---- the scene's lanes ------------------------------------------------------------------------------

void testMasterLevelAndPan() {
    std::unique_ptr<Engine> engine = noteRig();
    render(*engine, 64);
    CHECK(engine->masterLevelGiven() == 1.f && near(engine->sceneLaneCentre(kSceneLevelLane), mixLaneOfDb(0.f)));
    sceneStep(*engine, kSceneLevelLane, 2, mixLaneOfDb(-12.f));
    sceneStep(*engine, kScenePanLane, 3, 1.f);
    engine->send(make(Command::Play));
    render(*engine, kStep + kStep / 2);
    CHECK(engine->masterLevelGiven() == 1.f);
    render(*engine, kStep + kStep / 4);
    CHECK(near(engine->masterLevelGiven(), std::pow(10.f, -12.f / 20.f), 1e-4f));
    float left = 0.f, right = 0.f;
    engine->masterPanGiven(left, right);
    CHECK(left == 1.f && right == 1.f);
    render(*engine, kStep);
    engine->masterPanGiven(left, right);
    CHECK(engine->masterLevelGiven() == 1.f && left == 0.f && near(right, std::sqrt(2.f)));
    render(*engine, kStep);
    engine->masterPanGiven(left, right);
    CHECK(left == 1.f && right == 1.f);
    // The knob moved: the master's LEVEL (SetTrackLevel on the master) is the rest, exactly.
    engine->send(make(Command::SetTrackLevel, kMasterTrack, 0, 0, 0.5f));
    render(*engine, kStep);
    CHECK(engine->masterLevelGiven() == 0.5f && near(engine->sceneLaneCentre(kSceneLevelLane), mixLaneOfGain(0.5f, 1.f)));
    // Stopped on the written step: back to the knob.
    engine->send(make(Command::Stop));
    render(*engine, kStep);
    engine->send(make(Command::Play));
    render(*engine, 2 * kStep + 3 * kStep / 4);
    CHECK(near(engine->masterLevelGiven(), std::pow(10.f, -12.f / 20.f), 1e-4f));
    engine->send(make(Command::Stop));
    render(*engine, 64);
    CHECK(engine->masterLevelGiven() == 0.5f);
    // The pan's knob, off the middle: back from a written step it is the knob's own gains, to the bit (0.1 there and
    // back through a lane's 0..1 is not 0.1).
    engine->send(make(Command::SetTrackPan, kMasterTrack, 0, 0, 0.1f));
    float el = 0.f, er = 0.f;
    panGains(0.1f, el, er);
    engine->send(make(Command::Play));
    render(*engine, 3 * kStep + 3 * kStep / 4);
    engine->masterPanGiven(left, right);
    CHECK(left == 0.f);
    render(*engine, kStep);
    engine->masterPanGiven(left, right);
    CHECK(left == el && right == er);
    engine->send(make(Command::Stop));
    render(*engine, 64);
}

void testABusLevel() {
    std::unique_ptr<Engine> engine = noteRig();
    CHECK(engine->setEffect(kEchoBus, 0, EffectKind::Tape));
    render(*engine, 64);
    const int mix = effectMixParam(EffectKind::Tape);
    CHECK(mix >= 0 && mix < 4);
    engine->send(make(Command::SetEffectParam, kEchoBus, 0, mix, 0.8f));
    render(*engine, 64);
    const int lane = sceneLaneOfEffect(kEchoBus, 0, mix);
    CHECK(lane == kSceneBusLane + mix && engine->busLevelGiven(0) == 0.8f && engine->sceneLaneCentre(lane) == 0.8f);
    sceneStep(*engine, lane, 2, 0.25f);
    engine->send(make(Command::Play));
    render(*engine, 2 * kStep + 3 * kStep / 4);
    CHECK(near(engine->busLevelGiven(0), 0.25f));
    render(*engine, kStep);
    CHECK(engine->busLevelGiven(0) == 0.8f);
    // Another effect put on the bus: its lanes rest where it starts (its usual settings), until a knob says.
    CHECK(engine->setEffect(kSpaceBus, 0, EffectKind::Hall));
    render(*engine, 64);
    const int spaceLane = sceneLaneOfEffect(kSpaceBus, 0, 0);
    CHECK(spaceLane == kSceneBusLane + 4);
    engine->send(make(Command::SetEffectParam, kSpaceBus, 0, 0, 0.3f));
    render(*engine, 64);
    CHECK(engine->sceneLaneCentre(spaceLane) == 0.3f);
    CHECK(engine->setEffect(kSpaceBus, 0, EffectKind::Plate));
    render(*engine, 64);
    CHECK(engine->sceneLaneCentre(spaceLane) == effectDefault(EffectKind::Plate, 0, true)); // (where the new one starts)
}

// The master's FILTER closed by its lane on steps 5 to 8 (index 4..7): heard darker there, open again after.
void testAMasterSettingIsHeard() {
    std::unique_ptr<Engine> engine = noteRig();
    CHECK(engine->setEffect(kMasterTrack, 0, EffectKind::Filter));
    engine->send(make(Command::SetEffectParam, kMasterTrack, 0, 0, 1.f)); // CUTOFF wide open, low-pass
    render(*engine, 64);
    CHECK(engine->sceneLaneCentre(0) == 1.f);
    for (int i = 4; i < 8; ++i) sceneStep(*engine, 0, i, 0.05f);
    engine->send(make(Command::Play));
    // How bright each step is: the energy of the change from one sample to the next.
    std::vector<double> bright;
    for (int s = 0; s < 12; ++s) {
        const std::vector<float> out = render(*engine, kStep);
        double e = 0.0;
        for (int i = kStep / 2; i < kStep; ++i) e += std::pow(out[2 * i] - out[2 * (i - 1)], 2.0);
        bright.push_back(e);
    }
    CHECK(bright[2] > 0.0 && bright[5] < bright[2] * 0.1 && bright[6] < bright[2] * 0.1);
    CHECK(bright[10] > bright[6] * 10.0 && bright[9] > bright[6] * 10.0); // open again
    CHECK(engine->sceneLaneCentre(0) == 1.f);
}

// The FX screen trying effects in a master slot holds its lanes: nothing moves the effect being tried.
void testAHeldSlotWaits() {
    std::unique_ptr<Engine> engine = noteRig();
    CHECK(engine->setEffect(kMasterTrack, 1, EffectKind::Filter));
    engine->send(make(Command::SetEffectParam, kMasterTrack, 1, 0, 0.7f));
    sceneStep(*engine, 4, 2, 0.1f); // the master's second slot, CUTOFF
    engine->send(make(Command::HoldEffectAutomation, kMasterTrack, 1, 1));
    render(*engine, 64);
    CHECK(engine->sceneLanesHeld() == 2);
    engine->send(make(Command::Play));
    render(*engine, 2 * kStep + 3 * kStep / 4);
    CHECK(engine->sceneLaneCentre(4) == 0.7f); // held: it waits
    engine->send(make(Command::HoldEffectAutomation, kMasterTrack, 1, 0));
    render(*engine, 64);
    CHECK(engine->sceneLanesHeld() == 0);
    engine->send(make(Command::Stop));
    render(*engine, 64);
    engine->send(make(Command::Play));
    render(*engine, 2 * kStep + 3 * kStep / 4);
    CHECK(near(engine->sceneLaneCentre(4), 0.1f)); // let go: it moves again
    // The buses' bits: ECHO 4, SPACE 8.
    engine->send(make(Command::HoldEffectAutomation, kSpaceBus, 0, 1));
    engine->send(make(Command::HoldEffectAutomation, kEchoBus, 0, 1));
    render(*engine, 64);
    CHECK(engine->sceneLanesHeld() == 12);
}

// A scene is read by its own bar and step: the second bar of a two-bar scene is index 16 on, whatever the cells.
void testTheScenesOwnBars() {
    std::unique_ptr<Engine> engine = noteRig();
    Command bars = make(Command::SetCellBars, 1, 2);
    engine->send(bars);
    sceneStep(*engine, kSceneLevelLane, kSteps + 1, mixLaneOfDb(-6.f));
    engine->send(make(Command::Play));
    render(*engine, kStep + 3 * kStep / 4);
    CHECK(engine->masterLevelGiven() == 1.f); // bar 1, step 2: nothing
    render(*engine, kSteps * kStep);
    CHECK(near(engine->masterLevelGiven(), std::pow(10.f, -6.f / 20.f), 1e-4f)); // bar 2, step 2
}

// A scene put in, or taken out: the scene's lanes go with their scenes, and the new one brings its own.
void testAScenesLanesMove() {
    std::unique_ptr<Engine> engine = noteRig();
    engine->send(make(Command::SetSceneCount, 0, 2));
    sceneStep(*engine, kSceneLevelLane, 1, mixLaneOfDb(-20.f), 0); // scene 1's
    std::vector<float> made(kSceneLanes * kAutoSteps, kAutoNone);
    made[kSceneLevelLane * kAutoSteps + 1] = mixLaneOfDb(-3.f);     // the new scene's
    std::unique_ptr<SceneImage> none[kNumTracks];
    CHECK(engine->moveScenes(0, 1, none, 3, 1, 0, made.data()));
    render(*engine, 64);
    const auto levelOn = [&](int scene) {
        engine->send(make(Command::Stop));
        render(*engine, 64);
        Command play = make(Command::Play, 0, scene, 1);
        engine->send(play);
        render(*engine, kStep + 3 * kStep / 4);
        return engine->masterLevelGiven();
    };
    CHECK(near(levelOn(0), std::pow(10.f, -3.f / 20.f), 1e-4f)); // the new one at 1
    CHECK(near(levelOn(1), std::pow(10.f, -20.f / 20.f), 1e-4f)); // the old scene 1, moved down
    CHECK(levelOn(2) == 1.f);
    // Taken out again (scene 1, the new one): the old one is back at 1, and the last scene is new with none.
    CHECK(engine->moveScenes(1, -1, none, 2, 1, 0, nullptr));
    render(*engine, 64);
    CHECK(near(levelOn(0), std::pow(10.f, -20.f / 20.f), 1e-4f));
    CHECK(levelOn(1) == 1.f);
    // Written into a scene after a move: it has a store of its own (the app thread's count followed the move).
    sceneStep(*engine, kSceneLevelLane, 1, mixLaneOfDb(-9.f), 1);
    CHECK(near(levelOn(1), std::pow(10.f, -9.f / 20.f), 1e-4f));
    // Moving while it plays carries the playing with it: the lanes it hears are its scene's.
    engine->send(make(Command::Stop));
    render(*engine, 64);
    engine->send(make(Command::Play, 0, 0, 1));
    render(*engine, kStep / 2);
    CHECK(engine->moveScenes(0, 1, none, 3, 1, 0, nullptr));
    render(*engine, kStep + kStep / 4);
    CHECK(near(engine->masterLevelGiven(), std::pow(10.f, -20.f / 20.f), 1e-4f)); // its old scene, now at 2
    // Which scenes have a store follows every move (the app thread's count): a scene left with none after a move is
    // given one on its next write, or the write would be lost.
    std::unique_ptr<Engine> fresh = noteRig();
    fresh->send(make(Command::SetSceneCount, 0, 3));
    sceneStep(*fresh, kSceneLevelLane, 1, mixLaneOfDb(-20.f), 1); // only scene 2 has a store
    CHECK(fresh->moveScenes(1, -1, none, 2, 1, 0, nullptr));       // scene 1 out: 2's store is 1's now, 2 has none
    sceneStep(*fresh, kSceneLevelLane, 1, mixLaneOfDb(-9.f), 1);
    fresh->send(make(Command::Play, 0, 1, 1));
    render(*fresh, kStep + 3 * kStep / 4);
    CHECK(near(fresh->masterLevelGiven(), std::pow(10.f, -9.f / 20.f), 1e-4f));
}

// Every scene's lanes at once (a song sent), and none (the next song).
void testSceneLanesSentWhole() {
    std::unique_ptr<Engine> engine = noteRig();
    std::vector<float> one(kSceneLanes * kAutoSteps, kAutoNone);
    one[kSceneLevelLane * kAutoSteps + 1] = mixLaneOfDb(-6.f);
    one[kScenePanLane * kAutoSteps + 1] = std::nanf(""); // (not a number: nothing there)
    const float* lanes[kMaxScenes] = {};
    lanes[0] = one.data();
    CHECK(engine->setSceneLanes(lanes));
    engine->send(make(Command::Play));
    render(*engine, kStep + 3 * kStep / 4);
    float left = 0.f, right = 0.f;
    engine->masterPanGiven(left, right);
    CHECK(near(engine->masterLevelGiven(), std::pow(10.f, -6.f / 20.f), 1e-4f) && left == 1.f && right == 1.f);
    engine->send(make(Command::Stop));
    render(*engine, 64);
    const float* none[kMaxScenes] = {};
    CHECK(engine->setSceneLanes(none));
    engine->send(make(Command::Play));
    render(*engine, kStep + 3 * kStep / 4);
    CHECK(engine->masterLevelGiven() == 1.f);
    // A write into a scene after that makes its store again.
    sceneStep(*engine, kSceneLevelLane, 3, mixLaneOfDb(-6.f));
    render(*engine, 2 * kStep);
    CHECK(near(engine->masterLevelGiven(), std::pow(10.f, -6.f / 20.f), 1e-4f));
    // Nonsense is passed over: no such lane, step or scene; not a number.
    sceneStep(*engine, kSceneLanes, 4, 0.5f);
    sceneStep(*engine, -1, 4, 0.5f);
    sceneStep(*engine, kSceneLevelLane, kAutoSteps, 0.5f);
    sceneStep(*engine, kSceneLevelLane, 4, 0.5f, kMaxScenes);
    sceneStep(*engine, kSceneLevelLane, 4, std::nanf(""));
    render(*engine, kStep);
    CHECK(engine->masterLevelGiven() == 1.f);
    // Cleared: one lane, then every one.
    engine->send(make(Command::ClearSceneAutomation, 0, kScenePanLane));
    engine->send(make(Command::Stop));
    render(*engine, 64);
    engine->send(make(Command::Play));
    render(*engine, 3 * kStep + 3 * kStep / 4);
    CHECK(near(engine->masterLevelGiven(), std::pow(10.f, -6.f / 20.f), 1e-4f));
    engine->send(make(Command::ClearSceneAutomation, 0, -1));
    engine->send(make(Command::Stop));
    render(*engine, 64);
    engine->send(make(Command::Play));
    render(*engine, 3 * kStep + 3 * kStep / 4);
    CHECK(engine->masterLevelGiven() == 1.f);
}

// However the sound is cut into blocks, every lane is where it was written by the middle of each step, the same
// in each (the glide's eight moves land on the chunk after each sixteenth of a step: as a track's lanes always
// have, so where in the first half they fall follows the cutting, never what is reached).
void testBlocks() {
    const auto song = [] {
        std::unique_ptr<Engine> engine = noteRig();
        engine->setEffect(kMasterTrack, 0, EffectKind::Filter);
        engine->setEffect(kEchoBus, 0, EffectKind::Tape);
        engine->send(make(Command::SetEffectParam, kMasterTrack, 0, 0, 0.9f));
        for (int i = 0; i < kSteps; ++i) {
            autoStep(*engine, 1, kAutoLevelLane, i, (i % 4) / 4.f);
            autoStep(*engine, 1, kAutoPanLane, i, ((i + 1) % 3) / 2.f);
            sceneStep(*engine, kSceneLevelLane, i, (i % 5) / 5.f);
            sceneStep(*engine, kScenePanLane, i, (i % 7) / 7.f);
            sceneStep(*engine, 0, i, (i % 3) / 3.f);
            sceneStep(*engine, kSceneBusLane + 1, i, (i % 2) / 2.f);
        }
        render(*engine, 64);
        engine->send(make(Command::Play));
        return engine;
    };
    const auto where = [](Engine& e) {
        std::vector<float> v;
        float l = 0.f, r = 0.f;
        e.panGiven(1, l, r);
        v.push_back(e.levelGiven(1)), v.push_back(l), v.push_back(r), v.push_back(e.masterLevelGiven());
        e.masterPanGiven(l, r);
        v.push_back(l), v.push_back(r);
        for (int lane = 0; lane < kSceneLanes; ++lane) v.push_back(e.sceneLaneCentre(lane));
        return v;
    };
    std::unique_ptr<Engine> engines[3] = {song(), song(), song()};
    const int blocks[3] = {0, 64, 1000};
    for (int s = 0; s < 2 * kSteps; ++s) {
        std::vector<float> at[3];
        for (int k = 0; k < 3; ++k) {
            render(*engines[k], 3 * kStep / 4, blocks[k]);
            at[k] = where(*engines[k]);
            render(*engines[k], kStep / 4, blocks[k]);
        }
        CHECK(at[0] == at[1] && at[0] == at[2]);
    }
    CHECK(where(*engines[0])[3] != 1.f); // (something did move)
}

// A song with no lanes written is as it was: a level and pan knob turned are given exactly, with no lane moving.
void testNothingWrittenIsAsItWas() {
    std::unique_ptr<Engine> engine = noteRig();
    engine->send(make(Command::SetTrackLevel, 1, 0, 0, 0.3f));
    engine->send(make(Command::SetTrackPan, 1, 0, 0, -0.4f));
    engine->send(make(Command::SetTrackLevel, kMasterTrack, 0, 0, 1.7f));
    engine->send(make(Command::Play));
    float l = 0.f, r = 0.f, el = 0.f, er = 0.f;
    panGains(-0.4f, el, er);
    for (int s = 0; s < 20; ++s) {
        render(*engine, kStep / 3);
        engine->panGiven(1, l, r);
        CHECK(engine->levelGiven(1) == 0.3f && l == el && r == er && engine->masterLevelGiven() == 1.7f);
    }
}

// `autoreach_test --measure`: what the lanes cost. Twelve synth tracks holding notes, the master's FILTER and the two
// buses' usual effects; once with nothing written, once with every new lane (each track's LEVEL and PAN, all eighteen
// of the scene's) written on every step to a new value. The best of five runs of 8 s of sound each, as % of a core.
double costOf(bool lanes) {
    double best = 1e9;
    for (int run = 0; run < 5; ++run) {
        std::unique_ptr<Engine> engine(new Engine);
        for (int t = 1; t < kNumTracks; ++t) {
            engine->addSynthTrack(t, SynthKind::Phazed);
            Command note = make(Command::SetNote, t, 0, 0, 0.5f);
            note.c = 40 + 2 * t;
            note.d = 16;
            engine->send(note);
        }
        engine->setEffect(kMasterTrack, 0, EffectKind::Filter);
        engine->setEffect(kMasterTrack, 1, EffectKind::Limiter);
        engine->setEffect(kEchoBus, 0, EffectKind::Tape);
        engine->setEffect(kSpaceBus, 0, EffectKind::Hall);
        render(*engine, 4800);
        for (int i = 0; lanes && i < kSteps; ++i) {
            for (int t = 1; t < kNumTracks; ++t) {
                autoStep(*engine, t, kAutoLevelLane, i, (i % 4) / 4.f);
                autoStep(*engine, t, kAutoPanLane, i, (i % 3) / 2.f);
            }
            for (int lane = 0; lane < kSceneLanes; ++lane)
                if (lane != 6) sceneStep(*engine, lane, i, ((i + lane) % 5) / 5.f); // (not the FILTER's TYPE)
            render(*engine, 64);
        }
        engine->send(make(Command::Play));
        const auto from = std::chrono::steady_clock::now();
        render(*engine, 8 * 48000, 256);
        const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count();
        best = took < best ? took : best;
    }
    return 100.0 * best / 8.0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--measure") == 0) {
        const double plain = costOf(false), moving = costOf(true);
        std::printf("twelve tracks, the master, the buses: nothing written %.2f%%, every new lane moving every step %.2f%% (+%.2f%%)\n", plain, moving, moving - plain);
        std::printf("Engine %zu bytes\n", sizeof(Engine));
        return 0;
    }
    testTrackLevelLane();
    testTrackPanLane();
    testModOnTopOfLevel();
    testTheFillsLevel();
    testMasterLevelAndPan();
    testABusLevel();
    testAMasterSettingIsHeard();
    testAHeldSlotWaits();
    testTheScenesOwnBars();
    testAScenesLanesMove();
    testSceneLanesSentWhole();
    testBlocks();
    testNothingWrittenIsAsItWas();
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("autoreach tests passed\n");
    return 0;
}
