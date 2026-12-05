#include "pattern_screen.hpp"
#include "pattern_layout.hpp"
#include "lane_feel.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace apotheca {

namespace {

using namespace ui;

using namespace pattern_layout;

constexpr float kNewHitLevel = kPlacedLevel; // a hit placed on an empty step (project.hpp)
constexpr float kMinHitLevel = 0.05f; // B deletes; the stick cannot
constexpr float kMinChance = 0.05f;   // likewise
constexpr float kMaybe = 0.5f;        // the chance of a hit placed with Y
constexpr float kRandomLow = 0.25f;   // R2 paints levels from here up to full
constexpr int kFirstRoll = 4;         // hits a tap of Y gives an empty lane
constexpr int kFullRoll = 8;          // ...and a full one (half the steps)
constexpr Uint32 kHearStartEveryMs = 90;  // a sliding start is played this often
constexpr const char* kCutDeletingWords = "DELETING THE CUT..."; // hold B with Y on a hit in the slice view
constexpr float kCutNudgeSeconds = 0.001f; // the slice view: Y + LEFT / RIGHT moves a hit's cut this much (SLICES AT THE HITS)
constexpr float kCutSlideSeconds = 0.25f;  // ...and Y + the stick this much of the sound a second, however far it is pushed


float clampTo(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

// To the next tenth in a direction: 0.05 goes up to 0.1, 0.5 to 0.6.
float nextTenth(float now, float sign) {
    const float tenths = now * 10.f;
    return (sign > 0.f ? std::floor(tenths + 1.001f) : std::ceil(tenths - 1.001f)) / 10.f;
}

} // namespace

PatternScreen::PatternScreen(Session& session)
    : session_(session), engine_(session.engine), project_(session.project), tempoExact_(session.project.tempo) {}

// ---- writing values --------------------------------------------------------

void PatternScreen::setStep(int lane, int step, float level) {
    if (lane < 0 || lane >= kDrumLanes || step < 0 || step >= kSteps) return;
    if (session_.frozenLocked(project_.track)) { session_.say("UNFREEZE FIRST"); return; }
    pat().fromDice[lane][step] = false; // any write makes the hit the player's; the dice re-mark their own
    pat().level[lane][step] = level;
    Command c;
    c.type = Command::SetStep;
    c.track = project_.track;
    c.scene = project_.scene;
    c.bar = project_.bar;
    c.a = lane;
    c.b = step;
    c.value = level;
    engine_.send(c);
    // A removed hit leaves nothing behind for the next one placed there.
    if (level <= 0.f) {
        setNudge(lane, step, 0.f);
        setChance(lane, step, 1.f);
        setCond(lane, step, kCondOff);
        setStart(lane, step, 0.f);
        setFx(lane, step, StepFx());
    }
}

// A hit's step effects, held to what there is.
void PatternScreen::setFx(int lane, int step, StepFx fx) {
    if (lane < 0 || lane >= kDrumLanes || step < 0 || step >= kSteps) return;
    if (session_.frozenLocked(project_.track)) { session_.say("UNFREEZE FIRST"); return; }
    fx.pitch = static_cast<std::int8_t>(fx.pitch < -kMaxStepPitch ? -kMaxStepPitch : (fx.pitch > kMaxStepPitch ? kMaxStepPitch : fx.pitch));
    fx.ratchet = static_cast<std::uint8_t>(fx.ratchet < 2 ? 0 : (fx.ratchet > kMaxRatchet ? kMaxRatchet : fx.ratchet)); // "one hit" is written one way: 0
    fx.reverse = fx.reverse ? 1 : 0;
    fx.cut = static_cast<std::uint8_t>(fx.cut < kCutChoices ? fx.cut : 0);
    fx.throwTo = static_cast<std::uint8_t>(fx.throwTo < kThrowChoices ? fx.throwTo : 0);
    StepFx& now = pat().fx[lane][step];
    if (now.pitch == fx.pitch && now.ratchet == fx.ratchet && now.reverse == fx.reverse && now.cut == fx.cut && now.throwTo == fx.throwTo) return;
    now = fx;
    engine_.send(stepFxCommand(project_.track, project_.scene, project_.bar, lane, step, fx));
}

// With X held on a hit, one click. Up and down: its pitch, a semitone. Left
// and right: how many times it is played inside its step. Heard at once.
void PatternScreen::fxTurn(Button direction) {
    if (!hitHere()) return;
    StepFx fx = pat().fx[lane_][step_];
    if (direction == Button::Up && fx.pitch < kMaxStepPitch) ++fx.pitch;
    if (direction == Button::Down && fx.pitch > -kMaxStepPitch) --fx.pitch;
    if (direction == Button::Right && fx.hits() < kMaxRatchet) fx.ratchet = static_cast<std::uint8_t>(fx.hits() + 1);
    if (direction == Button::Left && fx.hits() > 1) fx.ratchet = static_cast<std::uint8_t>(fx.hits() - 1);
    const StepFx before = pat().fx[lane_][step_];
    setFx(lane_, step_, fx);
    const StepFx& after = pat().fx[lane_][step_];
    if ((after.pitch != before.pitch || after.ratchet != before.ratchet) && !project_.playing) hearHit();
}

// With X held on a hit, A steps its THROW round: OFF, ECHO, SPACE, BOTH. That hit alone is then
// sent in full to the bus, whatever the track's sends say. Heard at once.
void PatternScreen::fxThrow() {
    if (!hitHere()) return;
    StepFx fx = pat().fx[lane_][step_];
    fx.throwTo = static_cast<std::uint8_t>(fx.throwTo + 1); // past the last, setFx makes it "off" again
    setFx(lane_, step_, fx);
    if (!project_.playing) hearHit();
}

// With X held on a hit, Y rolls the dice for what it does: each roll is something, and
// something else than it was. Mostly one effect, sometimes two; small pitches more often than big.
// The dice do not throw: a hit's THROW is left as the player set it.
StepFx PatternScreen::rollStepFx(const StepFx& before) {
    const auto roll = [&](std::uint32_t outOf) {
        dice_ = dice_ * 1664525u + 1013904223u;
        return (dice_ >> 12) % outOf;
    };
    static const std::int8_t pitches[] = {-12, -7, -5, -3, -2, -1, 1, 2, 3, 5, 7, 12};
    static const std::uint8_t ratchets[] = {2, 2, 3, 4};
    StepFx fx;
    for (;;) { // (there is always another roll to be had, so this ends)
        fx = StepFx();
        if (roll(100) < 45) fx.ratchet = ratchets[roll(4)];
        if (roll(100) < 40) fx.pitch = pitches[roll(12)];
        if (roll(100) < 15) fx.reverse = 1;
        if (roll(100) < 25) fx.cut = static_cast<std::uint8_t>(1 + roll(kCutChoices - 1));
        const bool same = fx.pitch == before.pitch && fx.hits() == before.hits() && fx.reverse == before.reverse && fx.cut == before.cut;
        if (fx.any() && !same) break;
    }
    fx.throwTo = before.throwTo;
    return fx;
}

void PatternScreen::fxRoll() {
    if (!hitHere()) return;
    setFx(lane_, step_, rollStepFx(pat().fx[lane_][step_]));
    if (!project_.playing) hearHit();
}

// Y tapped on the BARS stop: the dice for every hit's step effects, as X + Y rolls one hit's.
// One step of undo; a bar with no hits is left alone.
// Y tapped on the TEMPO stop: every lane's hits rolled, as a tap on a lane's name rolls
// that lane's. One step of undo; the new lanes come quietly.
void PatternScreen::rollKit() {
    if (session_.frozenLocked(project_.track)) { session_.say("UNFREEZE FIRST"); return; }
    const bool wasPlaying = project_.playing;
    project_.playing = true; // the dice hear only stopped (diceAdd): nothing sounds until it is over
    session_.beginOwnUndoStep();
    const int laneWas = lane_;
    for (lane_ = 0; lane_ < kDrumLanes; ++lane_) diceReshuffle();
    lane_ = laneWas;
    session_.endOwnUndoStep();
    project_.playing = wasPlaying;
}

void PatternScreen::rollBar() {
    if (session_.frozenLocked(project_.track)) { session_.say("UNFREEZE FIRST"); return; }
    bool any = false;
    for (int lane = 0; lane < kDrumLanes && !any; ++lane)
        for (int step = 0; step < kSteps && !any; ++step) any = pat().level[lane][step] > 0.f;
    if (!any) return;
    session_.beginOwnUndoStep();
    for (int lane = 0; lane < kDrumLanes; ++lane)
        for (int step = 0; step < kSteps; ++step)
            if (pat().level[lane][step] > 0.f) setFx(lane, step, rollStepFx(pat().fx[lane][step]));
    session_.endOwnUndoStep();
}

// Y tapped on the BARS stop while the FILL shows: a new fill from the dice. A kick and backbeat
// that always land, hats that always tick, then sixteenths across the snares and toms, loudest
// last, in a new order every roll, every hit with fresh step effects. Re-rollable, one step of
// undo; the bar the FILL was made from is untouched.
void PatternScreen::rollFill() {
    if (session_.frozenLocked(project_.track)) { session_.say("UNFREEZE FIRST"); return; }
    static const int kick = 0, snare = 1, hat = 2, clap = 4, tom = 5;
    const auto roll = [&](std::uint32_t outOf) {
        dice_ = dice_ * 1664525u + 1013904223u;
        return (dice_ >> 12) % outOf;
    };
    struct Hit {
        int lane, step;
        float level;
    };
    const Hit fixed[] = {{kick, 0, 0.9f},  {hat, 0, 0.45f}, {hat, 2, 0.45f}, {snare, 4, 0.85f}, {hat, 4, 0.45f}, {hat, 6, 0.45f},
                         {kick, 8, 0.85f}, {hat, 8, 0.4f},  {snare, 10, 0.8f}, {hat, 10, 0.4f}, {kick, 12, 0.85f}};
    int run[4] = {snare, snare, clap, tom};
    for (int i = 3; i > 0; --i) {
        const int j = static_cast<int>(roll(i + 1)), t = run[i];
        run[i] = run[j];
        run[j] = t;
    }
    const auto place = [&](int lane, int step, float level) {
        setStep(lane, step, level);
        pat().fromDice[lane][step] = true;
        setFx(lane, step, rollStepFx(StepFx()));
    };
    session_.beginOwnUndoStep();
    for (int lane = 0; lane < kDrumLanes; ++lane)
        for (int step = 0; step < kSteps; ++step)
            if (pat().level[lane][step] > 0.f) setStep(lane, step, 0.f); // cleared first (a removal leaves nothing behind)
    for (const Hit& h : fixed) place(h.lane, h.step, h.level);
    for (int i = 0; i < 4; ++i) {
        const float loud = 0.7f + i * 0.1f + (static_cast<float>(roll(5)) - 2.f) / 100.f;
        place(run[i], 12 + i, loud > 1.f ? 1.f : loud);
    }
    session_.endOwnUndoStep();
}

// LOCK mode (X on the BARS stop): automation lanes dialed a step at a time. True when the press was locks'.
bool PatternScreen::lockButton(const ButtonEvent& event, const Input& input) {
    const Button b = event.button;
    // X on the BARS stop toggles the mode, in or out (as Y there rolls the bar). The list goes with it.
    (void)input;
    if (event.down && b == Button::X && onBars_) {
        toggleLock();
        return true;
    }
    if (!session_.locking()) return false;
    if (lockPick_.open) {
        if (!event.down) return false;
        if (b == Button::A || b == Button::B || b == Button::Y || isDirection(b)) {
            const int picked = lockPick_.press(b, project_, project_.track);
            if (picked >= 0) {
                lockLane_ = picked;
                sayLock(-1.f);
            }
            return true;
        }
        lockPick_.open = false; // called off, as MOD's list
        return false;
    }
    if (!event.down) return false;
    if (b == Button::Y) {
        lockPick_.toggle(project_, project_.track, lockLane_);
        yDidSomething_ = true; // let go: no dice, no chance (it opened the list)
        return true;
    }
    if (b == Button::B) {
        lockClear();
        return true;
    }
    if (b == Button::X) {
        lockRoll();
        return true;
    }
    if (b == Button::L2 || b == Button::R2) {
        lockDial(b == Button::R2 ? 1 : -1);
        return true;
    }
    return false;
}

void PatternScreen::toggleLock() {
    l1Used_ = true; // L1 held underneath is no tap on the way out (no slices)
    if (session_.frozenLocked(project_.track)) { session_.say("UNFREEZE FIRST"); return; }
    lockPick_.open = false;
    session_.setLocking(!session_.locking());
    if (!session_.locking()) return;
    if (ensureLockLane() < 0) session_.setLocking(false); // nothing fits: back out (a send always fits, so never)
    else sayLock(-1.f);
}

int PatternScreen::ensureLockLane() {
    if (lockFits(project_, project_.track, lockLane_)) return lockLane_;
    return lockLane_ = lockFirstLane(project_, project_.track);
}

void PatternScreen::sayLock(float value) const {
    char name[32], text[64];
    if (lockLane_ >= 0) lockName(project_, project_.track, lockLane_, name, sizeof name);
    else std::snprintf(name, sizeof name, "-");
    if (value >= 0.f) std::snprintf(text, sizeof text, "LOCK %s %d%%", name, static_cast<int>(std::round(value * 100.f)));
    else std::snprintf(text, sizeof text, "LOCK %s", name);
    session_.say(text);
}

void PatternScreen::lockDial(int by) {
    if (!onStep()) {
        session_.say("ON THE GRID FIRST");
        return;
    }
    const int lane = ensureLockLane();
    if (lane < 0) return;
    const AutoLane at = lockAddress(project_.track, lane); // (the track's lane, or the scene's: auto-reach)
    const int index = lockIndex(project_, project_.track, lane, project_.scene, project_.bar, step_);
    const float now = session_.laneStep(at, project_.scene, index);
    const float from = now >= 0.f ? now : lockKnob(project_, project_.track, lane);
    float to = std::round((from + by * 0.1f) * 10.f) / 10.f;
    to = to < 0.f ? 0.f : (to > 1.f ? 1.f : to);
    session_.setLaneStep(at, project_.scene, index, to);
    sayLock(to);
}

void PatternScreen::lockClear() {
    if (!onStep()) {
        session_.say("ON THE GRID FIRST");
        return;
    }
    const int lane = ensureLockLane();
    if (lane < 0) return;
    const AutoLane at = lockAddress(project_.track, lane);
    const int index = lockIndex(project_, project_.track, lane, project_.scene, project_.bar, step_);
    if (session_.laneStep(at, project_.scene, index) < 0.f) return; // nothing there
    session_.setLaneStep(at, project_.scene, index, kAutoNone);
    session_.say("LOCK OFF");
}

void PatternScreen::lockRoll() {
    const int lane = ensureLockLane();
    if (lane < 0) return;
    const auto roll = [&](std::uint32_t outOf) {
        dice_ = dice_ * 1664525u + 1013904223u;
        return (dice_ >> 12) % outOf;
    };
    session_.beginOwnUndoStep();
    const AutoLane at = lockAddress(project_.track, lane);
    for (int step = 0; step < kSteps; ++step) session_.setLaneStep(at, project_.scene, lockIndex(project_, project_.track, lane, project_.scene, project_.bar, step), roll(101) / 100.f);
    session_.endOwnUndoStep();
    char name[32], text[64];
    lockName(project_, project_.track, lane, name, sizeof name);
    std::snprintf(text, sizeof text, "ROLLED %s", name);
    session_.say(text);
}

// With X held on a lane's name, one click of its FEEL. Left and right: HUMAN TIME. Up and down:
// HUMAN LEVEL. It stops at each end. Nothing is heard for it: the feel is the playing pattern's.
void PatternScreen::feelTurn(Button direction) {
    if (onTempo_ || onBars_ || step_ != kLaneName) return;
    LaneFeel feel = trk().laneFeel[lane_];
    if (direction == Button::Right || direction == Button::Left) feel.time = static_cast<std::uint8_t>(feelAmountStep(feel.time, direction == Button::Right ? 1 : -1));
    else feel.level = static_cast<std::uint8_t>(feelAmountStep(feel.level, direction == Button::Up ? 1 : -1));
    session_.setLaneFeel(project_.track, lane_, feel.time, feel.level);
}

// ...Y rolls the dice for it: a small feel, never none and never what it was.
void PatternScreen::feelRoll() {
    if (onTempo_ || onBars_ || step_ != kLaneName) return;
    const LaneFeel feel = feelDice(trk().laneFeel[lane_], dice_);
    session_.setLaneFeel(project_.track, lane_, feel.time, feel.level);
}

// ...A puts this lane's feel on every lane of the kit, its SWING with it (a lane at OFF: every lane
// plays plain again).
void PatternScreen::feelToAll() {
    if (onTempo_ || onBars_ || step_ != kLaneName) return;
    const LaneFeel feel = trk().laneFeel[lane_];
    const int swing = trk().laneSwing[lane_];
    for (int lane = 0; lane < kDrumLanes; ++lane) {
        session_.setLaneFeel(project_.track, lane, feel.time, feel.level);
        session_.setLaneSwing(project_.track, lane, swing);
    }
}

// With X held, B empties what X shows (gesture audit G11, 2026-11-24). On a hit: its pitch, ratchet,
// reverse, cut and THROW. The hit stays, its level, nudge, chance and start as they were (plain B still
// deletes it, once X is let go), and it is heard plain. On a lane's name: its HUMAN TIME, HUMAN LEVEL and
// SWING back to OFF, that lane only (X + A from a lane at OFF does every lane). One step of undo of its
// own; with nothing to empty, nothing happens and there is no step.
void PatternScreen::fxEmpty() {
    if (feelHeld_) {
        if (onTempo_ || onBars_ || step_ != kLaneName) return;
        const LaneFeel feel = trk().laneFeel[lane_];
        if (feel.time == 0 && feel.level == 0 && trk().laneSwing[lane_] == 0) return;
        session_.beginOwnUndoStep();
        session_.setLaneFeel(project_.track, lane_, 0, 0);
        session_.setLaneSwing(project_.track, lane_, 0);
        session_.endOwnUndoStep();
        return;
    }
    if (!hitHere() || !pat().fx[lane_][step_].any()) return;
    session_.beginOwnUndoStep();
    setFx(lane_, step_, StepFx());
    session_.endOwnUndoStep();
    if (!project_.playing) hearHit();
}

// ...L1 and R1: one click of its SWING, less and more, through the six amounts; it stops at each end.
void PatternScreen::swingTurn(int by) {
    if (onTempo_ || onBars_ || step_ != kLaneName) return;
    session_.setLaneSwing(project_.track, lane_, feelAmountStep(trk().laneSwing[lane_], by));
}

// The slice view, Y held on a hit, R1 (batch S1): the hit's slice, as it plays it (from its start, one slice long,
// of what the lane plays), saved as a new recording (Session::saveLaneSound), and said in the strip.
void PatternScreen::saveSlice() {
    if (!hitHere()) return;
    std::string name;
    const Session::SaveSound how = session_.saveLaneSound(project_.track, lane_, pat().start[lane_][step_], slicePart(pat().start[lane_][step_]), name);
    std::snprintf(said_, sizeof said_, "%s", Session::savedLine(how, name).c_str());
    saidUntil_ = lastMs_ + 2500;
}

void PatternScreen::hearHit() {
    if (!hitHere()) return;
    audition(lane_, pat().level[lane_][step_], pat().start[lane_][step_], slicing_ ? slicePart(pat().start[lane_][step_]) : 0.f, pat().fx[lane_][step_]);
}

// What ONE SLICE plays from a start, of the cursor's lane: an EVEN slice's share, or to the next of its own cuts.
float PatternScreen::slicePart(float start) const { return session_.lanePartAt(project_.track, lane_, start); }

void PatternScreen::setNudge(int lane, int step, float nudge) {
    if (lane < 0 || lane >= kDrumLanes || step < 0 || step >= kSteps) return;
    if (session_.frozenLocked(project_.track)) { session_.say("UNFREEZE FIRST"); return; }
    nudge = clampTo(nudge, -0.5f, 0.5f);
    if (nudge == pat().nudge[lane][step]) return;
    pat().fromDice[lane][step] = false;
    pat().nudge[lane][step] = nudge;
    Command c;
    c.type = Command::SetStepNudge;
    c.track = project_.track;
    c.scene = project_.scene;
    c.bar = project_.bar;
    c.a = lane;
    c.b = step;
    c.value = nudge;
    engine_.send(c);
}

void PatternScreen::setChance(int lane, int step, float chance) {
    if (lane < 0 || lane >= kDrumLanes || step < 0 || step >= kSteps) return;
    if (session_.frozenLocked(project_.track)) { session_.say("UNFREEZE FIRST"); return; }
    chance = clampTo(chance, kMinChance, 1.f);
    if (chance == pat().chance[lane][step]) return;
    pat().fromDice[lane][step] = false;
    pat().chance[lane][step] = chance;
    Command c;
    c.type = Command::SetStepChance;
    c.track = project_.track;
    c.scene = project_.scene;
    c.bar = project_.bar;
    c.a = lane;
    c.b = step;
    c.value = chance;
    engine_.send(c);
}

void PatternScreen::setCond(int lane, int step, std::uint8_t cond) {
    if (lane < 0 || lane >= kDrumLanes || step < 0 || step >= kSteps) return;
    if (session_.frozenLocked(project_.track)) { session_.say("UNFREEZE FIRST"); return; }
    if (cond >= kCondChoices) cond = kCondOff;
    if (cond == pat().cond[lane][step]) return;
    pat().fromDice[lane][step] = false;
    pat().cond[lane][step] = cond;
    Command c;
    c.type = Command::SetStepCond;
    c.track = project_.track;
    c.scene = project_.scene;
    c.bar = project_.bar;
    c.a = lane;
    c.b = step;
    c.value = static_cast<float>(cond);
    engine_.send(c);
}

// Y held on a hit, R1 / L1: its trig condition one on or back, round the ends (as EVEN's hits
// are on a lane's name, and a tap of Y steps the chance). Said, since the bar has no room to hint it.
void PatternScreen::stepCond(int dir) {
    if (!hitHere()) return;
    const std::uint8_t now = pat().cond[lane_][step_];
    const std::uint8_t to = static_cast<std::uint8_t>((now + kCondChoices + (dir > 0 ? 1 : -1)) % kCondChoices);
    if (to == now) return;
    setCond(lane_, step_, to);
    char text[32];
    std::snprintf(text, sizeof text, "COND %s", condName(to));
    session_.say(text);
}

void PatternScreen::setLaneLevel(float level) { session_.setLaneLevel(project_.track, lane_, clampTo(level, 0.f, 1.f)); }

void PatternScreen::setTempo(float bpm) {
    tempoExact_ = clampTo(bpm, kMinTempo, kMaxTempo);
    const float whole = std::round(tempoExact_);
    if (whole == project_.tempo) return;
    project_.tempo = whole;
    Command c;
    c.type = Command::SetTempo;
    c.value = project_.tempo;
    engine_.send(c);
}

// Y held on TEMPO, up / down: the song's swing a click through the six amounts (as a lane's
// SWING is with X held on its name), said each time. No step of undo, as the tempo.
void PatternScreen::songSwing(int by) {
    if (!onTempo_) return;
    session_.setSongSwing(feelAmountStep(project_.songSwing, by));
    char amount[8], text[32];
    feelAmountText(project_.songSwing, amount, sizeof amount);
    std::snprintf(text, sizeof text, "SWING %s", amount);
    session_.say(text);
}

// Y held on TEMPO, left / right: this track's divide a click (/4, /2, x1, x2), said each time.
// Undone, as a track's setting is.
void PatternScreen::stepDivide(int by) {
    if (!onTempo_) return;
    session_.setTrackDivide(project_.track, divStep(trk().divide, by));
    char text[32];
    std::snprintf(text, sizeof text, "DIVIDE %s", divName(trk().divide));
    session_.say(text);
}

void PatternScreen::audition(int lane, float level, float start, float part, const StepFx& fx) {
    Command c;
    c.type = Command::Trigger;
    c.track = project_.track;
    c.a = lane;
    c.b = static_cast<int>(std::round(start * 10000.f));
    c.c = static_cast<int>(std::round(part * 10000.f));
    c.d = fx.pitch; // and its step effects, so it is heard as the pattern will play it
    c.bar = fx.hits() > 1 ? fx.hits() : 0;
    c.scene = fx.reverse ? 1 : 0;
    c.extra = fx.cutAndThrow();
    c.value = level;
    engine_.send(c);
}

// Where in the lane's sound a hit begins. Never so late that nothing is left.
void PatternScreen::setStart(int lane, int step, float start) {
    if (lane < 0 || lane >= kDrumLanes || step < 0 || step >= kSteps) return;
    if (session_.frozenLocked(project_.track)) { session_.say("UNFREEZE FIRST"); return; }
    // The last slice is always left to hear: a sixteenth, or less of a recording cut finer (or the last of its own cuts).
    start = clampTo(start, 0.f, session_.laneCutAt(project_.track, lane, session_.laneSlices(project_.track, lane) - 1));
    if (start == pat().start[lane][step]) return;
    pat().start[lane][step] = start;
    Command c;
    c.type = Command::SetStepStart;
    c.track = project_.track;
    c.scene = project_.scene;
    c.bar = project_.bar;
    c.a = lane;
    c.b = step;
    c.value = start;
    engine_.send(c);
}

// With Y, sideways. On a hit: slide its start, hearing it on the way. On a
// lane's name: right rolls a new start for every hit on the lane, on the
// slices of the sound; left puts them all back at the beginning (in the
// slice view: back in order, each on its own slice).
void PatternScreen::turnStart(float amount) {
    if (amount == 0.f || onTempo_) return;
    if (step_ == kLaneName) {
        if (rolled_) return; // one roll per push
        rolled_ = true;
        yDidSomething_ = true;
        for (int step = 0; step < kSteps; ++step) {
            if (pat().level[lane_][step] <= 0.f) continue;
            dice_ = dice_ * 1664525u + 1013904223u;
            const std::uint32_t count = static_cast<std::uint32_t>(slices());
            setStart(lane_, step, amount > 0.f ? cutAt(static_cast<int>((dice_ >> 12) % count)) : slicing_ ? ownStart(step) : 0.f);
        }
        return;
    }
    if (!hitHere()) return;
    const float before = pat().start[lane_][step_];
    setStart(lane_, step_, before + amount);
    turning_ = Turning::Start;
    yDidSomething_ = true;
    if (pat().start[lane_][step_] != before && !project_.playing && lastMs_ - heardStartAt_ >= kHearStartEveryMs) {
        heardStartAt_ = lastMs_;
        hearHit();
    }
}

// ---- the slice view --------------------------------------------------------------

bool PatternScreen::canSlice(int lane) const {
    if (lane < 0 || lane >= kDrumLanes || trk().kind != TrackKind::Drums) return false;
    const Session::LaneSound& sound = session_.laneSound(project_.track, lane);
    return trk().laneSample[lane][0] && !sound.missing && !sound.peaks.empty();
}

void PatternScreen::setSlicing(bool on) {
    if (on && session_.frozenLocked(project_.track)) { session_.say("UNFREEZE FIRST"); return; }
    if (!on) {
        slicing_ = false;
        return;
    }
    if (onTempo_) return;
    if (canSlice(lane_)) {
        slicing_ = true;
        said_[0] = 0;
        return;
    }
    std::snprintf(said_, sizeof said_, "LANE %d IS A BUILT-IN DRUM. PUT A RECORDING ON IT TO SLICE IT.", lane_ + 1);
    saidUntil_ = lastMs_ + 3000;
}

float PatternScreen::ownStart(int step) const {
    const int bar = project_.ownBarOf(project_.track, project_.scene, project_.bar); // (the FILL: the bar it plays instead of)
    return cutAt(project_.barStartsAt(project_.scene, bar) + step); // (each bar lasts its own meter; round again past the last)
}

float PatternScreen::cutAt(int k) const { return session_.laneCutAt(project_.track, lane_, k); }

// SLICES AT THE HITS (batch S2): the slice under a hit, its cut moved by `by` (parts of the sound), every hit on
// that cut with it (Session::moveLaneCut), heard as it goes. The first is the top, and stays there.
void PatternScreen::moveCut(float by) {
    if (!hitHere() || by == 0.f) return;
    if (session_.frozenLocked(project_.track)) { session_.say("UNFREEZE FIRST"); return; }
    const int k = sliceOf(step_);
    const Session::Cut done = session_.moveLaneCut(project_.track, lane_, k, cutAt(k) + by);
    turning_ = Turning::Start;
    yDidSomething_ = true;
    if (done != Session::Cut::Done && done != Session::Cut::Same) sayCut(done);
    if (done == Session::Cut::Done && !project_.playing && lastMs_ - heardStartAt_ >= kHearStartEveryMs) {
        heardStartAt_ = lastMs_;
        hearHit();
    }
}

// ...Y held on a hit, A: a cut added inside its slice (at the strongest hit there, else its middle); hold B: its own
// cut deleted when the bar has filled (update), the slice joined to the one before (its hits with it).
void PatternScreen::addCut() {
    if (!hitHere()) return;
    sayCut(session_.addLaneCut(project_.track, lane_, sliceOf(step_)));
}

void PatternScreen::deleteCut() {
    if (!hitHere()) return;
    const Session::Cut done = session_.deleteLaneCut(project_.track, lane_, sliceOf(step_));
    sayCut(done);
    if (done == Session::Cut::Done && !project_.playing) hearHit();
}

// ...hold A on the lane's name, LEFT / RIGHT: EVEN, then AT HITS 1 to 10 (the SENSITIVITY), a click each; the ends
// stop. From BY HAND, LEFT is EVEN. The lane's hits follow (Session::cutLaneAtHits: in order stays in order).
void PatternScreen::senseTurn(int by) {
    if (!slicing_ || onTempo_ || onBars_ || step_ != kLaneName) return;
    const int now = session_.senseShown(project_.track, lane_);
    int to = now + by;
    to = to < 0 ? 0 : (to > kSenseMost ? kSenseMost : to);
    const bool byHand = now == 0 && !trk().laneCuts[lane_].even() && !session_.findingHits(project_.track, lane_);
    if (to == now && !(to == 0 && by < 0 && byHand)) return;
    sayCut(session_.cutLaneAtHits(project_.track, lane_, to));
}

// Why a cut was not made, for a moment on the strip's line (nothing when it was).
void PatternScreen::sayCut(Session::Cut why) {
    const char* words = why == Session::Cut::Top ? "SLICE 1 ALWAYS STARTS AT THE TOP"
                        : why == Session::Cut::Full ? "64 SLICES ARE THE MOST"
                        : why == Session::Cut::NoRoom ? "NO ROOM FOR A CUT THERE"
                        : why == Session::Cut::NoSound ? "ITS SOUND IS STILL BEING MADE. AGAIN IN A MOMENT"
                                                       : nullptr;
    if (!words) return;
    std::snprintf(said_, sizeof said_, "%s", words);
    saidUntil_ = lastMs_ + 2500;
}

// The word for a lane's slices: EVEN, AT HITS 5 (its SENSITIVITY), BY HAND, or FINDING... while its hits are found.
const char* PatternScreen::cutsWord(char* text, int size) const {
    const LaneCuts& cuts = trk().laneCuts[lane_];
    if (session_.findingHits(project_.track, lane_) && session_.senseShown(project_.track, lane_) > 0) std::snprintf(text, static_cast<std::size_t>(size), "FINDING..."); // (EVEN asked meanwhile: EVEN)
    else if (cuts.even()) std::snprintf(text, static_cast<std::size_t>(size), "EVEN");
    else if (cuts.sense == 0) std::snprintf(text, static_cast<std::size_t>(size), "BY HAND");
    else std::snprintf(text, static_cast<std::size_t>(size), "AT HITS %d", cuts.sense);
    return text;
}

void PatternScreen::stepBars(int by) {
    static const int lengths[4] = {1, 2, 4, 8};
    const int bars = trk().bars[project_.scene] < 1 ? 1 : trk().bars[project_.scene];
    int now = 0;
    for (int i = 0; i < 4; ++i)
        if (lengths[i] <= bars) now = i;
    const int to = now + by;
    if (to < 0 || to > 3) return;
    session_.setCellBars(project_.track, project_.scene, lengths[to]);
}

void PatternScreen::moveBar(int by) {
    project_.bar = trk().barAfter(project_.scene, project_.bar, by); // the cell's bars, then its FILL, round the ends
}

int PatternScreen::sliceOf(int step) const { return session_.laneSliceAt(project_.track, lane_, pat().start[lane_][step]); } // (EVEN: exact, 16, 32 or 64)

// Up and down in the slice view. On a hit: the next slice, or the one before,
// round and round, heard as it goes. On the lane's name: UP sets ONE SLICE (a hit plays
// its slice and stops), DOWN sets RUNS ON (gesture audit G09: either flipped it, so a
// held key or the stick, which run on, left it where luck had it). Set, not flipped, a
// run sets it again and changes nothing; already so, nothing is sent.
void PatternScreen::sliceUpDown(int by) {
    if (step_ == kLaneName) {
        const bool one = by > 0;
        if (trk().laneOneSlice[lane_] != one) session_.setLaneOneSlice(project_.track, lane_, one);
        return;
    }
    if (!hitHere()) return;
    // From between two cuts, up is the next cut and down is the one just passed; round the ends.
    setStart(lane_, step_, session_.laneCutStep(project_.track, lane_, pat().start[lane_][step_], by));
    if (!project_.playing && lastMs_ - heardStartAt_ >= kHearStartEveryMs) {
        heardStartAt_ = lastMs_;
        hearHit();
    }
}

const char* PatternScreen::laneLabel(int lane) const {
    const char* file = trk().laneSample[lane];
    if (!file[0]) return DrumKit::laneName(lane);
    static char labels[kDrumLanes][12];
    if (const char* slash = std::strrchr(file, '/')) file = slash + 1; // its own name, not the folder it is in
    int n = 0;
    for (; file[n] && n < 9; ++n) labels[lane][n] = static_cast<char>(file[n] >= 'a' && file[n] <= 'z' ? file[n] - 32 : file[n]);
    labels[lane][n] = 0;
    return labels[lane];
}

void PatternScreen::placeHit(float chance) {
    setStep(lane_, step_, kNewHitLevel);
    setChance(lane_, step_, chance);
    // In the slice view a new hit plays its step's own slice: step 5, slice 5.
    if (slicing_) setStart(lane_, step_, ownStart(step_));
    if (!project_.playing) audition(lane_, kNewHitLevel, pat().start[lane_][step_], slicing_ ? slicePart(pat().start[lane_][step_]) : 0.f);
}

// ---- painting ----------------------------------------------------------------

float PatternScreen::randomLevel() {
    dice_ = dice_ * 1664525u + 1013904223u;
    const float roll = static_cast<float>(dice_ >> 8) * (1.f / 16777216.f); // 0..1
    return kRandomLow + (1.f - kRandomLow) * roll;
}

// Put a hit under the cursor, or re-level the one that is there.
void PatternScreen::paintHere() {
    if (paint_ == Paint::None || !onStep()) return; // the brush skips the lane names and the tempo
    if (slicing_) {
        // The slice view's brushes: every step crossed gets a hit on its own slice
        // (the break, in order), or with R2 on a slice picked at random (the break,
        // shuffled). A hit that is there keeps its level.
        const float level = hitHere() ? pat().level[lane_][step_] : brush_;
        dice_ = dice_ * 1664525u + 1013904223u;
        const float start = paint_ == Paint::OneLevel ? ownStart(step_) : cutAt(static_cast<int>((dice_ >> 12) % static_cast<std::uint32_t>(slices())));
        if (!hitHere()) setStep(lane_, step_, level);
        setStart(lane_, step_, start);
        if (!project_.playing) audition(lane_, level, pat().start[lane_][step_], slicePart(pat().start[lane_][step_]));
        return;
    }
    const float level = paint_ == Paint::OneLevel ? brush_ : randomLevel();
    setStep(lane_, step_, level);
    if (!project_.playing) audition(lane_, level);
}

// ---- lane dice ---------------------------------------------------------------

int PatternScreen::diceHits(int lane) const {
    int count = 0;
    for (int step = 0; step < kSteps; ++step) count += pat().fromDice[lane][step] ? 1 : 0;
    return count;
}

// The order hits arrive in: a shuffle of the sixteen steps that leans toward
// the beat. Quarter notes are four times as likely to come early as the
// off-sixteenths, eighths twice. The same seed always gives the same order,
// so turning up and back down retraces its steps.
void PatternScreen::diceOrder(int lane, int order[kSteps]) const {
    std::uint32_t state = pat().diceSeed[lane];
    int weight[kSteps], total = 0;
    for (int step = 0; step < kSteps; ++step) total += weight[step] = step % 4 == 0 ? 4 : (step % 2 == 0 ? 2 : 1);
    for (int i = 0; i < kSteps; ++i) {
        state = state * 1664525u + 1013904223u;
        int pick = static_cast<int>((state >> 8) % static_cast<std::uint32_t>(total));
        int step = 0;
        while (weight[step] == 0 || pick >= weight[step]) pick -= weight[step++];
        order[i] = step;
        total -= weight[step];
        weight[step] = 0;
    }
}

// A dice hit's level, 50% to 100%, fixed by the shuffle and the step.
float PatternScreen::diceLevel(int lane, int step) const {
    std::uint32_t h = pat().diceSeed[lane] ^ (0x9E3779B9u * static_cast<std::uint32_t>(step + 1));
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return 0.5f + 0.5f * static_cast<float>(h >> 8) * (1.f / 16777216.f);
}

// One more hit: the first step in the order that is still empty.
bool PatternScreen::diceAdd() {
    int order[kSteps];
    diceOrder(lane_, order);
    for (int i = 0; i < kSteps; ++i) {
        const int step = order[i];
        if (pat().level[lane_][step] > 0.f) continue;
        const float level = diceLevel(lane_, step);
        setStep(lane_, step, level);
        pat().fromDice[lane_][step] = true;
        if (!project_.playing) audition(lane_, level);
        return true;
    }
    return false; // the lane is full
}

// One fewer: the last hit in the order, the player's too (owner, 2026-11-17: "we should be able to
// write over user notes because there is an undo function"). On a lane the dice filled it is the
// last they placed, so turning down retraces turning up.
bool PatternScreen::diceRemove() {
    int order[kSteps];
    diceOrder(lane_, order);
    for (int i = kSteps - 1; i >= 0; --i) {
        if (pat().level[lane_][order[i]] <= 0.f) continue;
        pat().fromDice[lane_][order[i]] = false;
        setStep(lane_, order[i], 0.f);
        return true;
    }
    return false;
}

void PatternScreen::diceTurn(float hits) {
    diceSaved_ += hits;
    while (diceSaved_ >= 1.f) {
        diceSaved_ -= 1.f;
        if (!diceAdd()) { diceSaved_ = 0.f; session_.say("THE LANE IS FULL"); break; } // nothing saved up against the stop
    }
    while (diceSaved_ <= -1.f) {
        diceSaved_ += 1.f;
        if (!diceRemove()) { diceSaved_ = 0.f; session_.say("THE LANE IS EMPTY"); break; }
    }
}

int PatternScreen::laneHits() const {
    int count = 0;
    for (int step = 0; step < kSteps; ++step) count += pat().level[lane_][step] > 0.f ? 1 : 0;
    return count;
}

// EVEN: `hits` spread evenly over the bar shown (euclidHit), turned `turn` steps later. Every step of the
// lane is written (the player's hits too: undo puts them back), as the dice do; a hit that stays where one
// was keeps all it had, a new one is placed at 90%. The first heard, stopped, as the dice's are.
void PatternScreen::evenLane(int hits, int turn) {
    hits = hits < 0 ? 0 : (hits > kSteps ? kSteps : hits);
    turn = ((turn % kSteps) + kSteps) % kSteps;
    evenHits_ = hits, evenTurn_ = turn;
    for (int step = 0; step < kSteps; ++step) {
        const bool hit = euclidHit(hits, (step - turn + kSteps) % kSteps);
        const bool there = pat().level[lane_][step] > 0.f;
        if (hit && !there) setStep(lane_, step, kNewHitLevel);
        else if (!hit && there) setStep(lane_, step, 0.f);
    }
    yDidSomething_ = true;
    char text[40];
    if (hits == 0) std::snprintf(text, sizeof text, "EVEN: NO HITS");
    else std::snprintf(text, sizeof text, "EVEN: %d HIT%s%s", hits, hits == 1 ? "" : "S", turn ? "," : "");
    if (hits > 0 && turn) std::snprintf(text + std::strlen(text), sizeof text - std::strlen(text), " TURNED %d", turn);
    session_.say(text);
    if (!project_.playing && hits > 0) audition(lane_, kNewHitLevel);
}

// The lane's hits, every one of them (the player's too: undo puts them back), as many again in a
// new shuffle. An empty lane gets kFirstRoll; a full one kFullRoll, or a roll would change nothing.
void PatternScreen::diceReshuffle() {
    int count = 0;
    for (int step = 0; step < kSteps; ++step) count += pat().level[lane_][step] > 0.f ? 1 : 0;
    while (diceRemove()) {}
    pat().diceSeed[lane_] = pat().diceSeed[lane_] * 1664525u + 1013904223u;
    if (count == 0) count = kFirstRoll;
    if (count == kSteps) count = kFullRoll;
    const bool wasPlaying = project_.playing;
    project_.playing = true; // sound only the last of the new hits, not all of them at once
    for (int i = 0; i < count; ++i) {
        if (i == count - 1) project_.playing = wasPlaying;
        if (!diceAdd()) break;
    }
    project_.playing = wasPlaying;
}

// ---- the cursor ------------------------------------------------------------

void PatternScreen::moveCursorTo(int lane, int step) {
    onTempo_ = false;
    onBars_ = false;
    lane_ = (lane % kDrumLanes + kDrumLanes) % kDrumLanes;
    // Seventeen stops across: the lane's name, then the sixteen steps.
    step_ = ((step + 1) % (kSteps + 1) + (kSteps + 1)) % (kSteps + 1) - 1;
}

void PatternScreen::moveCursor(Button direction) {
    if (slicing_ && (direction == Button::Up || direction == Button::Down)) {
        sliceUpDown(direction == Button::Up ? 1 : -1); // one lane is showing: up and down are the slice
        return;
    }
    if (onBars_ || onTempo_) {
        // BARS and TEMPO are one row above the top lane, side by side as the top bar draws them: BARS left of the
        // BPM box (owner, 2026-11-28: "moving between the tempo and bar is up down, when the intuitive move is left
        // right"; TEMPO was above the top lane and BARS above that). LEFT is BARS, RIGHT TEMPO, the ends stop.
        // Down is the top lane, up comes round to the bottom one (the column stays a ring, G35). The bar before or
        // after, which LEFT / RIGHT showed on BARS, is A or Y held + LEFT / RIGHT there (direction()), or L1 + UP / DOWN.
        if (direction == Button::Left) onTempo_ = false, onBars_ = true;
        if (direction == Button::Right) onBars_ = false, onTempo_ = true;
        if (direction == Button::Down) onTempo_ = onBars_ = false, lane_ = 0;
        if (direction == Button::Up) onTempo_ = onBars_ = false, lane_ = kDrumLanes - 1;
        return;
    }
    // Up from the top lane is the tempo (BARS is LEFT of it); down from the bottom lane is the tempo too, the row
    // being one stop of the column (G35: it skipped them, so the column was a ring one way only).
    if (direction == Button::Up) {
        if (lane_ == 0) onTempo_ = true;
        else --lane_;
    }
    if (direction == Button::Down) {
        if (lane_ == kDrumLanes - 1) onTempo_ = true;
        else ++lane_;
    }
    // Sideways: the lane's name, then the bar's sixteen steps. Off the right
    // of step 16 is the next bar of the cell (its FILL after its last, once made);
    // after the last of them, the name again. The name is always one left of step 1,
    // whichever bar is showing.
    if (direction == Button::Right) {
        const int next = trk().barAfter(project_.scene, project_.bar, 1);
        if (step_ < kSteps - 1) ++step_; // from the name too: it is -1
        else if (next != 0) project_.bar = next, step_ = 0;
        else project_.bar = 0, step_ = kLaneName;
    }
    if (direction == Button::Left) {
        if (step_ >= 0) --step_; // step 1 goes to the name
        else project_.bar = trk().barAfter(project_.scene, project_.bar, -1), step_ = kSteps - 1;
    }
}

void PatternScreen::dragCursor(Button direction) {
    if (slicing_ && (direction == Button::Up || direction == Button::Down)) {
        moveCursor(direction); // a slice picked: nothing is painted or deleted by that
        return;
    }
    moveCursor(direction);
    if (erasing_ && hitHere()) setStep(lane_, step_, 0.f); // B is held: the cursor rubs hits away
    paintHere(); // does nothing unless a brush is down
}

// ---- the stick, with a button held ---------------------------------------------

void PatternScreen::turnUpDown(float amount) {
    if (amount == 0.f) return;
    if (onBars_) return; // (BARS: a choice, once a push: update())
    if (onTempo_) {
        setTempo(tempoExact_ + amount * (feel.tempoPerSecond / feel.fillPerSecond));
    } else if (step_ == kLaneName) {
        setLaneLevel(trk().laneLevel[lane_] + amount);
    } else if (hitHere()) {
        setStep(lane_, step_, clampTo(pat().level[lane_][step_] + amount, kMinHitLevel, 1.f));
        turning_ = Turning::Level;
    }
}

void PatternScreen::turnSideways(float amount) {
    if (amount == 0.f || !hitHere()) return;
    setNudge(lane_, step_, pat().nudge[lane_][step_] + amount);
    turning_ = Turning::Nudge;
}

void PatternScreen::turnChance(float amount) {
    if (amount == 0.f) return;
    if (!onTempo_ && !onBars_ && step_ == kLaneName) {
        // On a lane's name, Y is the dice: more hits or fewer, at twice the held D-pad's pace (the cursor's).
        diceTurn(amount / feel.fillPerSecond * ui::stickPerSecond(Pace::Cursor));
        yDidSomething_ = true;
        return;
    }
    if (!hitHere()) return;
    setChance(lane_, step_, pat().chance[lane_][step_] + amount);
    turning_ = Turning::Chance;
    yDidSomething_ = true;
}

// The D-pad with A or Y held: the same values, in exact steps.
void PatternScreen::nudgeExact(Button direction, bool withY) {
    const float sign = direction == Button::Up || direction == Button::Right ? 1.f : -1.f;
    const bool vertical = direction == Button::Up || direction == Button::Down;
    if (withY) {
        if (vertical && onTempo_) {
            songSwing(sign > 0.f ? 1 : -1); // Y held on TEMPO, up / down: the song's swing, a click
            yDidSomething_ = true;
        } else if (!vertical && onTempo_) {
            stepDivide(sign > 0.f ? 1 : -1); // ...left / right: this track's divide, a click
            yDidSomething_ = true;
        } else if (vertical && !onTempo_ && !onBars_ && step_ == kLaneName) {
            if (sign > 0.f) diceAdd(); // exactly one hit more, or one fewer
            else diceRemove();
            yDidSomething_ = true;
        } else if (vertical && hitHere()) {
            setChance(lane_, step_, nextTenth(pat().chance[lane_][step_], sign));
            turning_ = Turning::Chance;
            yDidSomething_ = true;
        } else if (!vertical && !onTempo_ && !onBars_ && step_ == kLaneName && evening_) {
            evenLane(evenHits_, evenTurn_ + (sign > 0.f ? 1 : -1)); // EVEN: the pattern a step later or earlier
        } else if (!vertical && !onTempo_ && !onBars_ && step_ == kLaneName) {
            rolled_ = false;
            turnStart(sign); // roll the lane's starts, or put them back
            rolled_ = false; // each press of the D-pad is its own roll
        } else if (!vertical && hitHere() && slicing_) {
            // The slice view, sideways: its slice's cut a millisecond earlier or later (SLICES AT THE HITS), every
            // hit on it with it. (UP / DOWN already step to the next slice there.)
            const float seconds = session_.laneSound(project_.track, lane_).seconds;
            heardStartAt_ = 0;
            if (seconds > 0.f) moveCut(sign * kCutNudgeSeconds / seconds);
        } else if (!vertical && hitHere()) {
            // Sideways: the next slice of the sound, exactly (the next of its own cuts, where it has them). The
            // ends stop (UP / DOWN in the slice view go round).
            const float now = pat().start[lane_][step_];
            float to = session_.laneCutStep(project_.track, lane_, now, sign > 0.f ? 1 : -1);
            if (sign > 0.f && to <= now) to = 1.f; // (setStart holds it to the last cut)
            if (sign < 0.f && to >= now) to = 0.f;
            heardStartAt_ = 0;
            turnStart(to - now);
        }
    } else if (onTempo_) {
        setTempo(project_.tempo + sign * (vertical ? 1.f : 10.f));
    } else if (onBars_) {
        if (vertical) stepBars(sign > 0.f ? 1 : -1); // (sideways never reaches: the bar moves instead)
    } else if (step_ == kLaneName) {
        if (vertical) setLaneLevel(nextTenth(trk().laneLevel[lane_], sign));
        else senseTurn(sign > 0.f ? 1 : -1); // (the slice view: SLICES AT THE HITS' SENSITIVITY)
    } else if (hitHere()) {
        if (vertical) {
            setStep(lane_, step_, clampTo(nextTenth(pat().level[lane_][step_], sign), kMinHitLevel, 1.f));
            turning_ = Turning::Level;
        } else {
            // Sideways: a tenth of a step, early or late.
            setNudge(lane_, step_, nextTenth(pat().nudge[lane_][step_] + 0.5f, sign) - 0.5f);
            turning_ = Turning::Nudge;
        }
    }
}

// ---- buttons -------------------------------------------------------------------

void PatternScreen::onButton(const ButtonEvent& event, const Input& input) {
    const Button b = event.button;

    if (lockButton(event, input)) return;
    if (b == Button::L2 || b == Button::R2) {
        triggerButton(event);
        return;
    }
    if (sliceDiceButton(event, input)) return;
    if (effectsButton(event)) return;
    if (barKeyButton(event, input)) return;
    if (b == Button::X) {
        xButton(event, input);
        return;
    }
    if (b == Button::L1) {
        // Into the cursor's lane, as slices; and back out to the whole grid. On the let go of a tap:
        // held, L1 is the key R1 copies and A pastes a bar with.
        if (event.down) {
            l1First_ = !shaping_ && !dicing_ && paint_ == Paint::None;
            l1Used_ = false;
        } else {
            if (l1First_ && !l1Used_ && !onBars_) setSlicing(!slicing_);
            l1First_ = false;
        }
        return;
    }
    if (b == Button::A) {
        // On a lane's name A is silent (gesture audit G33: it sounded the drum each time A was held for the
        // lane's volume); X hears it. On an empty step it places a hit.
        if (event.down && !onTempo_ && !onBars_ && step_ != kLaneName && !hitHere()) placeHit(1.f);
        if (event.down && onTempo_) session_.tapTempo(whenPressed(event, lastMs_)); // TAP TEMPO: A in time, by the press's own time (held, with a direction, it still turns)
        shaping_ = event.down;
        axis_ = Axis::None; // a new hold is a new choice of job for the stick
        barsPushed_ = false; // (...and a push already there is a click on BARS)
        if (!event.down && !dicing_) turning_ = Turning::Nothing;
        return;
    }
    if (b == Button::Y) {
        yButton(event);
        return;
    }
    if (b == Button::R1) {
        const Paint mine = Paint::OneLevel;
        if (!event.down) {
            paint_ = Paint::None; // whichever brush it was
        } else if (!shaping_ && !dicing_ && paint_ == Paint::None && !onBars_) {
            paint_ = mine;
            // The brush takes the level of the hit it starts on, or 90%.
            brush_ = hitHere() ? pat().level[lane_][step_] : kNewHitLevel;
            paintHere();
        }
        return;
    }
    if (!event.down) {
        if (b == repeating_) repeating_ = Button::None;
        if (b == Button::B) erasing_ = false;
        return;
    }

    if (isDirection(b)) {
        direction(b, input);
        repeating_ = b;
        repeat_.restart(); // update() starts the wait, on its own clock
        return;
    }

    const bool busy = input.held(Button::A) || input.held(Button::Y);
    if (b == Button::B && !busy && !onBars_) {
        // Deletes the hit under the cursor and, held, every hit the cursor is dragged over.
        erasing_ = true;
        if (hitHere()) setStep(lane_, step_, 0.f);
    } else if (b == Button::Start && !input.held(Button::Select)) {
        session_.togglePlay(false); // loop this scene
    }
}

// L3, on the drum grid (and its slices): RECORD, as on PADS (Session::recordKey). A drum track's only: an empty
// track has nothing to write into.
void PatternScreen::recordKey() {
    if (project_.current().kind == TrackKind::Drums) session_.recordKey(false); // (plays as START does here: the scene's loop)
}

// L2 / R2: the App sends them here only while A is held (a nudge) or R1 paints (random levels).
void PatternScreen::triggerButton(const ButtonEvent& event) {
    const Button b = event.button;
    // The app sends these here only while A is held: nudge, early or late,
    // a tenth of a step. The same as A with the D-pad sideways.
    if (shaping_) {
        if (event.down && hitHere()) nudgeExact(b == Button::R2 ? Button::Right : Button::Left, false);
        return;
    }
    // R2 while R1 is painting: the brush paints random levels for as
    // long as R2 is held too. (R2 by itself is "next screen"; the app
    // only sends it here with R1 down.)
    if (b != Button::R2) return;
    if (event.down && paint_ == Paint::OneLevel) {
        paint_ = Paint::Random;
        paintHere();
    } else if (!event.down && paint_ == Paint::Random) {
        paint_ = Paint::OneLevel;
    }
}

// With X held on a hit or Y held (the dice, a slice's cut): L1 / R1, A and B. True when the press was theirs.
bool PatternScreen::sliceDiceButton(const ButtonEvent& event, const Input& input) {
    const Button b = event.button;
    if (fxHeld_ && (b == Button::L1 || b == Button::R1)) {
        // With X held on a hit: L1 turns it backwards and back, R1 steps its cut round.
        if (event.down && hitHere()) {
            StepFx fx = pat().fx[lane_][step_];
            if (b == Button::L1) fx.reverse = fx.reverse ? 0 : 1;
            else fx.cut = static_cast<std::uint8_t>(fx.cut + 1); // past the last, setFx makes it "off" again
            setFx(lane_, step_, fx);
            if (!project_.playing) hearHit();
        }
        return true;
    }
    if (dicing_ && !ySpent_ && !onTempo_ && step_ == kLaneName && !feelHeld_ && (b == Button::L1 || b == Button::R1)) {
        // EVEN: one hit more (R1) or fewer (L1), spread evenly. Its own turn kept while Y stays held.
        if (event.down) {
            const int now = evening_ ? evenHits_ : laneHits();
            if (!evening_) evenTurn_ = 0;
            evening_ = true;
            evenLane(now + (b == Button::R1 ? 1 : -1), evenTurn_);
        }
        return true;
    }
    if (dicing_ && !ySpent_ && !onTempo_ && !onBars_ && !slicing_ && !feelHeld_ && hitHere() && (b == Button::L1 || b == Button::R1)) {
        // CONDITIONAL TRIGS: with Y held on a hit (where the chance is Y's), R1 steps its condition
        // on and L1 back, round the ends. Y's let go is then no tap: the hit's chance stays. (In the
        // slice view R1 saves the slice instead, so neither steps there.)
        if (event.down) {
            stepCond(b == Button::R1 ? 1 : -1);
            yDidSomething_ = true;
            l1Used_ = true; // (L1 held first: its let go toggles no slices)
        }
        return true;
    }
    if (slicing_ && dicing_ && hitHere() && b == Button::R1 && !input.held(Button::L1)) { // (X held: R1 is CUT, above; Y spent on X's dice is no dicing_)
        // SAVE A SLICE (batch S1, 2026-11-25): with Y held on a hit (where its sound starts is Y's), R1 saves the
        // slice it plays as a new recording (R1 saves, as in a lane's EDIT view and on the preset stops). Y's let
        // go is then no tap: the hit's chance stays.
        if (event.down) {
            saveSlice();
            yDidSomething_ = true;
        }
        return true;
    }
    if (event.down && b != Button::B) cutDeleting_ = false; // any other press calls a held B off
    if (!event.down && b == Button::B && cutDeleting_) { // let go before the bar filled: nothing deleted
        cutDeleting_ = false;
        std::snprintf(said_, sizeof said_, "HOLD B TO DELETE THE CUT");
        saidUntil_ = lastMs_ + 2500;
        return true;
    }
    if (slicing_ && dicing_ && !ySpent_ && hitHere() && (b == Button::A || b == Button::B) && !input.held(Button::L1)) {
        // SLICES AT THE HITS (batch S2): with Y held on a hit (where its sound starts is Y's), A adds a cut inside
        // its slice and a held B deletes the cut its slice begins at, once its bar has filled (review fix,
        // 2026-11-25: it was a tap, "never another button" in the buttons' standards). Y's let go is then no tap:
        // the hit's chance stays. A's press is spent (its hold shapes nothing).
        if (event.down) {
            if (b == Button::A) {
                addCut(), aSpent_ = true;
            } else {
                cutDeleting_ = true;
                cutDeleteSince_ = lastMs_;
                cutDeletePart_ = 0.f;
                cutDeleteLane_ = lane_, cutDeleteStep_ = step_;
            }
            yDidSomething_ = true;
        }
        return true;
    }
    return false;
}

// With X held on a lane's name (its FEEL) or on a hit (its step effects): their own L1 / R1, Y, B and A.
// True when the press was theirs.
bool PatternScreen::effectsButton(const ButtonEvent& event) {
    const Button b = event.button;
    if (feelHeld_ && (b == Button::L1 || b == Button::R1)) {
        // SWING, a click less or more. (The slices and the brush wait until X is let go.)
        if (event.down) swingTurn(b == Button::R1 ? 1 : -1);
        return true;
    }
    if ((fxHeld_ || feelHeld_) && b == Button::Y) {
        // The dice, for what this hit does, or for the lane's feel. (Y's own jobs wait until X is let go;
        // and if X is let go first, Y coming up after it is not a tap: it rolls nothing and steps no chance.)
        // Nor is it Y's hold if X is let go first and Y stays down: `ySpent_`, until Y comes up.)
        if (event.down) {
            yDidSomething_ = true;
            ySpent_ = true;
            if (feelHeld_) feelRoll();
            else fxRoll();
        }
        return true;
    }
    if ((fxHeld_ || feelHeld_) && b == Button::B) {
        if (event.down) fxEmpty(); // what X shows, emptied. (B's own delete waits until X is let go.)
        return true;
    }
    if (feelHeld_ && b == Button::A) {
        // This lane's feel onto every lane. (A's own jobs wait until X is let go, and this press of A
        // does none of them even then: `aSpent_`. It was pressed for the feel.)
        if (event.down) feelToAll(), aSpent_ = true;
        return true;
    }
    if (fxHeld_ && b == Button::A) {
        if (event.down) fxThrow(), aSpent_ = true; // THROW, a step round. (A's own jobs, placing and shaping, wait until X is let go and A is pressed again.)
        return true;
    }
    return false;
}

// Hold L1 (pressed first): the bar key. True when the press was its.
bool PatternScreen::barKeyButton(const ButtonEvent& event, const Input& input) {
    const Button b = event.button;
    // L1 held (pressed first): R1 copies the bar shown, A pastes over it. Nothing else of R1's or A's.
    if (event.down && b != Button::L1 && l1First_) l1Used_ = true; // L1 let go is then no tap
    if (event.down && l1First_ && input.held(Button::L1) && !input.held(Button::X) && (b == Button::R1 || b == Button::A)) {
        if (b == Button::R1) session_.copyBarHere();
        else session_.pasteBarHere(), aSpent_ = true; // (A's hold does nothing either: no nudge with the D-pad)
        return true;
    }
    // L1 held (pressed first) + Y: the FILL (Session::fillKeyHere): made from the bar shown and gone to, gone to,
    // or on it, off and on. Y was pressed for that: its let go rolls no dice and steps no chance, and its hold is
    // not the dice (no "maybe" hit on its press either).
    if (event.down && l1First_ && input.held(Button::L1) && !input.held(Button::X) && b == Button::Y) {
        session_.fillKeyHere();
        yDidSomething_ = true;
        ySpent_ = true;
        return true;
    }
    // (The bar shown and the cell's count live on the BARS stop too, left of the tempo.)
    // Hold L1, up / down: the bar before or after, round the ends (as on the roll). Left / right:
    // the cell's bars, more or fewer. Only with L1 held first and nothing else going: shaping,
    // painting, the dice, the step effects and the feel keep the keys, and R1 or A held is a bar
    // copy or paste on its way.
    if (event.down && l1First_ && input.held(Button::L1) && !input.held(Button::X) && !shaping_ && paint_ == Paint::None && !dicing_ && !fxHeld_ && !feelHeld_ && !onTempo_ && !onBars_ &&
        !input.held(Button::R1) && !input.held(Button::A)) {
        if (b == Button::Up || b == Button::Down) {
            moveBar(b == Button::Down ? 1 : -1); // (1 ... the last bar, then the FILL once made, then 1)
            return true;
        }
        if (b == Button::Left || b == Button::Right) {
            stepBars(b == Button::Right ? 1 : -1);
            return true;
        }
    }
    return false;
}

// X: hears what is under the cursor; held on a hit, its step effects; on a lane's name, its FEEL.
void PatternScreen::xButton(const ButtonEvent& event, const Input& input) {
    // X let go with the stick still pushed for the effects or the feel: the stick moves nothing until it
    // has come back, as on FX and DEVICE (gesture audit G14), so the cursor does not jump off.
    if (!event.down && (fxHeld_ || feelHeld_)) stickWait_ = input.stickX() != 0.f || input.stickY() != 0.f;
    // Hears what is under the cursor, as everywhere. On a hit it is also a hold: the stick then sets its step effects.
    fxHeld_ = event.down && hitHere() && !shaping_ && !dicing_ && paint_ == Paint::None;
    // On a lane's name it is the same hold for the lane's FEEL, and the drum is heard as ever
    // (for as long as X is held: a recording to its end; the Session lets it go).
    feelHeld_ = event.down && !onTempo_ && !onBars_ && step_ == kLaneName && !shaping_ && !dicing_ && paint_ == Paint::None;
    fxSaved_ = 0.f;
    fxWas_ = false;
    // A direction that was already held (the cursor was on its way here) is not a turn of the
    // effect: X only heard the hit. It must be let go and pushed again.
    fxWait_ = input.stickX() != 0.f || input.stickY() != 0.f;
    if (fxHeld_ || feelHeld_) repeating_ = Button::None;
    axis_ = Axis::None;
    if (!event.down || onTempo_ || onBars_) return;
    // On the lane's name or an empty step it sounds for as long as X is held (the Session lets it
    // go). A hit is heard as the pattern plays it: X held there is the step effects' hold.
    if (hitHere()) hearHit();
    else {
        if (slicing_ && onStep()) session_.hearLaneHeld(project_.track, lane_, kNewHitLevel, this, ownStart(step_), slicePart(ownStart(step_))); // the slice a hit placed here would play
        else session_.hearLaneHeld(project_.track, lane_, kNewHitLevel, this);
        session_.padDrumHit(lane_, kNewHitLevel); // empty: X is a key, and while recording it writes
    }
}

// Y: a "maybe" hit on its press; a tap rolls a lane's dice or steps a hit's chance; held, the dice.
void PatternScreen::yButton(const ButtonEvent& event) {
    if (event.down) {
        yDidSomething_ = false;
        if (onStep() && !hitHere()) {
            placeHit(kMaybe); // a "maybe" hit
            yDidSomething_ = true;
        }
    } else if (!yDidSomething_ && !onTempo_ && !onBars_ && step_ == kLaneName) {
        diceReshuffle(); // a plain tap on a lane's name rolls the dice
    } else if (!yDidSomething_ && onBars_) {
        if (project_.bar == kFillSlot && trk().fillMade(project_.scene)) rollFill(); // ...on the FILL, a new fill
        else rollBar(); // ...and on a bar, every hit's step effects
    } else if (!yDidSomething_ && onTempo_) {
        rollKit(); // ...and on TEMPO, every lane's hits
    } else if (!yDidSomething_ && hitHere()) {
        // A plain tap on a hit steps its chance down a quarter, and round again.
        const float now = pat().chance[lane_][step_];
        setChance(lane_, step_, now > 0.76f ? 0.75f : now > 0.51f ? 0.5f : now > 0.26f ? 0.25f : 1.f);
    }
    dicing_ = event.down && !onBars_;
    diceSaved_ = 0.f;
    axis_ = Axis::None;
    if (!event.down && !shaping_) turning_ = Turning::Nothing;
}

void PatternScreen::update(const Input& input, Uint32 nowMs) {
    barFlash_.watch(project_.track, project_.scene, trk().bars[project_.scene], nowMs);
    // A button let go while another screen was showing (a song opened, a tab turned) never told this
    // screen so. What is held is asked afresh each frame, so nothing can stay "held" by mistake.
    if (!input.held(Button::A)) shaping_ = false;
    if (!input.held(Button::Y)) dicing_ = false, evening_ = false;
    if (!input.held(Button::R1)) paint_ = Paint::None;
    if (!input.held(Button::B)) erasing_ = false;
    if (!input.held(Button::X) || !hitHere()) fxHeld_ = false;
    if (!input.held(Button::X) || onTempo_ || onBars_ || step_ != kLaneName) feelHeld_ = false;
    if (!input.held(Button::A)) aSpent_ = false;
    if (!input.held(Button::Y)) ySpent_ = false;
    if (!input.held(Button::L1)) l1First_ = false;

    updateCutDelete(input, nowMs);

    float dt = lastMs_ == 0 ? 0.016f : static_cast<float>(nowMs - lastMs_) / 1000.f;
    if (dt > 0.05f) dt = 0.05f;
    dt *= ui::gStickSpeed; // everything the stick does, slower or faster, from one number // a stalled frame must not fling anything
    lastMs_ = nowMs;

    float x = input.stickX(), y = input.stickY();
    if (!project_.current().barThere(project_.scene, project_.bar)) project_.bar = 0; // the cell was shortened, or it is another cell (its FILL is a bar to stand on)
    {
        // The view follows the bar playing, unless the player is at the controls (follow_bar.hpp); the FILL
        // played is one of its bars, and the FILL looked at by hand holds the view.
        const TrackData& cell = project_.current();
        const bool here = project_.playing && project_.playScene == project_.scene && project_.playStep >= 0 && cell.bars[project_.scene] > 0;
        const int at = follow_.step(here, here ? project_.cellBarPlaying(project_.track) : -1, input.anyHeld() || x != 0.f || y != 0.f, nowMs,
                                    project_.bar, cell.onFill(project_.scene, project_.bar));
        if (at >= 0) project_.bar = at;
    }
    // The hit went from under X (an undo) with the stick pushed for it: the same wait as X let go (onButton).
    if (fxLastFrame_ && !fxHeld_ && !feelHeld_ && input.held(Button::X) && (x != 0.f || y != 0.f)) stickWait_ = true;
    fxLastFrame_ = fxHeld_ || feelHeld_;
    if (stickWait_ && x == 0.f && y == 0.f) stickWait_ = false;
    if (stickWait_) x = y = 0.f;
    // A stick move with L1 held first is a use of L1, as a button is: its let go opens no slices (gesture audit G31).
    if (l1First_ && (x != 0.f || y != 0.f)) l1Used_ = true;
    // Another screen (the kit's) asked for a lane's slices.
    if (session_.wantSlices >= 0) {
        moveCursorTo(session_.wantSlices, step_ < 0 ? 0 : step_);
        session_.wantSlices = -1;
        setSlicing(true);
    }
    if (slicing_ && !canSlice(lane_)) slicing_ = false; // the recording went, or this is another track
    // The tempo can be set from elsewhere (SELECT + D-pad, or a song opened).
    if (std::round(tempoExact_) != project_.tempo) tempoExact_ = project_.tempo;

    if (fxHeld_ || feelHeld_) {
        stickTurnsEffects(x, y, dt);
    } else if (shaping_ || dicing_) {
        stickShapes(x, y, dt);
    } else {
        stickRunsCursor(x, y, dt);
    }

    // A held D-pad direction repeats what its press did: the cursor's pace, and with X held the clicks' (clicks,
    // not a slide: slower than the cursor runs).
    // (The SENSITIVITY of SLICES AT THE HITS, A held on the slice view's lane name, is a choice: a list's pace.)
    const bool choosing = slicing_ && shaping_ && !onTempo_ && !onBars_ && step_ == kLaneName && (repeating_ == Button::Left || repeating_ == Button::Right);
    while (repeating_ != Button::None && repeat_.due(nowMs, input.held(repeating_), feelHeld_ || fxHeld_ ? Pace::Click : choosing ? Pace::List : Pace::Cursor)) direction(repeating_, input);
}

// Y held on a hit in the slice view, B held: the bar fills, and at full the slice's cut is deleted.
void PatternScreen::updateCutDelete(const Input& input, Uint32 nowMs) {
    // Y held on a hit in the slice view, B held: the bar fills, then the slice's cut is deleted. B let go early is
    // said by onButton; Y let go, the cursor or the view moved: called off without a word.
    if (cutDeleting_ && (!input.held(Button::Y) || !slicing_ || lane_ != cutDeleteLane_ || step_ != cutDeleteStep_ || !hitHere())) cutDeleting_ = false;
    if (cutDeleting_ && !input.held(Button::B)) { // let go before the bar filled (whichever this screen hears first)
        cutDeleting_ = false;
        std::snprintf(said_, sizeof said_, "HOLD B TO DELETE THE CUT");
        saidUntil_ = nowMs + 2500;
    }
    if (!cutDeleting_) {
        cutDeletePart_ = 0.f;
    } else {
        cutDeletePart_ = static_cast<float>(nowMs - cutDeleteSince_) / static_cast<float>(kCutDeleteMs);
        if (cutDeletePart_ >= 1.f) {
            cutDeleting_ = false;
            cutDeletePart_ = 0.f;
            deleteCut();
        }
    }
}

// X held on a hit or a lane's name: the stick clicks its step effects, or the lane's feel.
void PatternScreen::stickTurnsEffects(float x, float y, float dt) {
    // X is held on a hit: the stick clicks its step effects. One way per push (up / down is the
    // pitch, sideways the ratchet); a click at once, then a steady run while it is held over.
    // On a lane's name it clicks the lane's feel the same way (sideways HUMAN TIME, up / down
    // HUMAN LEVEL): six clicks end to end. All at twice the held D-pad's pace for clicks (gesture audit G32), however
    // far it is pushed.
    if (x == 0.f && y == 0.f) {
        axis_ = Axis::None;
        fxSaved_ = 0.f;
        fxWas_ = false;
        fxWait_ = false;
    } else if (!fxWait_) {
        if (axis_ == Axis::None) axis_ = std::fabs(y) >= std::fabs(x) ? Axis::UpDown : Axis::Sideways;
        const float push = axis_ == Axis::UpDown ? -y : x;
        if (push != 0.f) {
            fxSaved_ += fxWas_ ? ui::stickPerSecond(Pace::Click) * dt : 1.f; // (G32: the clicks' pace, every way)
            fxWas_ = true;
            for (; fxSaved_ >= 1.f; fxSaved_ -= 1.f) {
                const Button way = axis_ == Axis::UpDown ? (push > 0.f ? Button::Up : Button::Down) : (push > 0.f ? Button::Right : Button::Left);
                if (feelHeld_) feelTurn(way);
                else fxTurn(way);
            }
        }
    }
    stickX_ = stickY_ = 0.f;
    stickWasX_ = stickWasY_ = false;
}

// A or Y held: the stick shapes what is under the cursor, one job per push.
void PatternScreen::stickShapes(float x, float y, float dt) {
    // The stick does one job per push. Whichever way it leaves the centre
    // is the job until it comes back, so setting a level cannot also
    // slide the hit sideways.
    if (x == 0.f && y == 0.f) axis_ = Axis::None, rolled_ = false;
    else if (axis_ == Axis::None) axis_ = std::fabs(y) >= std::fabs(x) ? Axis::UpDown : Axis::Sideways;

    // However far it is pushed (owner, 2026-11-25: the D-pad for a fine adjustment; it was by the square of the push).
    const float up = -stickWay(y) * feel.fillPerSecond * dt;
    const float right = stickWay(x) * feel.fillPerSecond * dt;
    // BARS with A held, a choice (1, 2, 4, 8): a bar more or fewer once for each push up or down, however far it is
    // pushed, as on the roll (CLAUDE.md: choices click once per push; it was a slow fill, 2.25 bars a second).
    const bool barsPush = shaping_ && !dicing_ && onBars_ && axis_ == Axis::UpDown && y != 0.f;
    if (barsPush && !barsPushed_) stepBars(y < 0.f ? 1 : -1);
    barsPushed_ = barsPush;
    if (dicing_) {
        const float seconds = session_.laneSound(project_.track, lane_).seconds;
        if (axis_ == Axis::UpDown) turnChance(up);
        else if (axis_ == Axis::Sideways && slicing_ && hitHere()) { // the slice view: its cut slides (SLICES AT THE HITS)
            if (seconds > 0.f) moveCut(stickWay(x) * kCutSlideSeconds * dt / seconds); // (however far it is pushed: the D-pad's millisecond is the fine move)
        } else if (axis_ == Axis::Sideways) turnStart(right * 0.5f);
    } else if (axis_ == Axis::UpDown) {
        turnUpDown(up);
    } else if (axis_ == Axis::Sideways && slicing_ && !onTempo_ && !onBars_ && step_ == kLaneName) {
        // The slice view's lane name: SLICES AT THE HITS' SENSITIVITY, a click at once and then at twice the list's
        // pace while pushed, however far (ui::stickPerSecond; a choice, not a slider: each is the hits found again).
        senseSaved_ += senseWas_ ? ui::stickPerSecond(Pace::List) * dt : 1.f;
        senseWas_ = true;
        for (; senseSaved_ >= 1.f; senseSaved_ -= 1.f) senseTurn(x > 0.f ? 1 : -1);
    } else if (axis_ == Axis::Sideways) {
        turnSideways(right * 0.5f); // the whole range is one step wide: half the speed is plenty
    }
    if (axis_ != Axis::Sideways) senseSaved_ = 0.f, senseWas_ = false;
    stickX_ = stickY_ = 0.f;
    stickWasX_ = stickWasY_ = false;
}

// Nothing held: the stick runs the cursor.
void PatternScreen::stickRunsCursor(float x, float y, float dt) {
    axis_ = Axis::None;
    // Nothing held: the stick runs the cursor. One move at once, then at twice the held D-pad's pace (the
    // cursor's), however far it is pushed; a slight drift off one axis is not the other (ui::stickAxes).
    const StickAxes both = stickAxes(x, y);
    if (both.x == 0.f) stickX_ = 0.f, stickWasX_ = false;
    else {
        stickX_ += stickWasX_ ? ui::stickPerSecond(Pace::Cursor) * dt : 1.f;
        stickWasX_ = true;
        for (; stickX_ >= 1.f; stickX_ -= 1.f) dragCursor(both.x > 0.f ? Button::Right : Button::Left);
    }
    if (both.y == 0.f) stickY_ = 0.f, stickWasY_ = false;
    else {
        stickY_ += stickWasY_ ? ui::stickPerSecond(Pace::Cursor) * dt : 1.f;
        stickWasY_ = true;
        for (; stickY_ >= 1.f; stickY_ -= 1.f) dragCursor(both.y > 0.f ? Button::Down : Button::Up);
    }
}

// A press of the D-pad, and each of its held repeats: the same job (gesture audit G21: on BARS, A or Y held +
// LEFT / RIGHT moved the bar on the press, and the repeat went to nudgeExact, which on BARS takes only up / down).
// On BARS with A or Y held, LEFT / RIGHT show the bar before or after; without, they go between BARS and TEMPO.
void PatternScreen::direction(Button b, const Input& input) {
    if (onBars_ && (b == Button::Left || b == Button::Right) && (input.held(Button::A) || input.held(Button::Y))) moveBar(b == Button::Right ? 1 : -1);
    else if (feelHeld_) feelTurn(b);
    else if (fxHeld_) fxTurn(b);
    else if (input.held(Button::Y) && !ySpent_) nudgeExact(b, true);
    else if (input.held(Button::A) && !aSpent_) nudgeExact(b, false);
    else dragCursor(b);
}

// ---- drawing ---------------------------------------------------------------------

// A lane with a feel: a purple mark at the left of its name, the upper piece for HUMAN TIME,
// the lower for HUMAN LEVEL. `nameY`: the top of the name's box.
void PatternScreen::drawFeelMark(SDL_Renderer* r, int nameY, LaneFeel feel) {
    if (feel.time) fill(r, kFeelMarkX, nameY + kFeelMarkInset, kFeelMarkW, kFeelMarkH, kPurple);
    if (feel.level) fill(r, kFeelMarkX, nameY + kCellH - kFeelMarkInset - kFeelMarkH, kFeelMarkW, kFeelMarkH, kPurple);
}

// A swung lane: a purple mark at the top right of its name, a long piece and a short one, as the
// eighth is played. `nameY`: the top of the name's box.
void PatternScreen::drawSwingMark(SDL_Renderer* r, int nameY, int swing) {
    if (swing <= 0) return;
    const int y = nameY + kSwingMarkInset, shortX = kSwingMarkRight - kSwingMarkShort;
    fill(r, shortX - kSwingMarkGap - kSwingMarkLong, y, kSwingMarkLong, kSwingMarkH, kPurple);
    fill(r, shortX, y, kSwingMarkShort, kSwingMarkH, kPurple);
}

// A lane in a CHOKE group: a brass mark at the bottom right of its name, a piece for each of the
// group's number. `nameY`: the top of the name's box.
void PatternScreen::drawChokeMark(SDL_Renderer* r, int nameY, int group) {
    for (int piece = 0; piece < group && piece < kChokeGroups; ++piece)
        fill(r, kChokeMarkRight - kChokeMarkW - piece * (kChokeMarkW + kChokeMarkGap), nameY + kCellH - kChokeMarkInset - kChokeMarkH, kChokeMarkW, kChokeMarkH, kBrass);
}

void PatternScreen::draw(SDL_Renderer* r, const Fonts& fonts) const {
    const bool onName = !onTempo_ && !onBars_ && step_ == kLaneName;
    const bool held = shaping_ || dicing_;
    const SDL_Color cursorColor = held || paint_ != Paint::None ? kBrass : kTeal;

    // ---- top bar -----------------------------------------------------------
    char context[96], name[24];
    trackName(project_, project_.track, name, sizeof name);
    // Always: which bar is shown reads at a glance, one bar or eight (or the FILL: DRUMS / FILL / SCENE 1).
    const std::string barWords = Session::cellBarWords(trk(), project_.scene, project_.bar);
    std::snprintf(context, sizeof context, "%s / %s%s / SCENE %d", name, slicing_ ? "SLICES / " : "", barWords.c_str(), project_.scene + 1);
    // Too tight (the song playing): the bar, short, in place of the name.
    const TopBar top = topBar(r, fonts, View::Pattern, context, project_, barWords.c_str(), Session::cellBarShort(trk(), project_.scene, project_.bar).c_str(),
                              barFlash_.strength());
    // The tight rows are always at LARGE, whatever TEXT SIZE is: the tempo's box in the top bar
    // and the strip under the grid, whose fields stand at fixed places with a chip under each.
    const Fonts& tight = fonts.fixed();
    if (onTempo_) tempoCursor(r, fonts, top, tempoExact_, project_.tempo, cursorColor); // the tempo fills too: its box is a bar from the slowest to the fastest (the roll's the same)
    if (onBars_) {
        // BARS is the readout itself, outlined where it drew (it shortens while playing).
        outline(r, static_cast<int>(top.wordsX) - 4, 2, static_cast<int>(top.wordsWidth) + 8, kTopBarH - 4, cursorColor, 2);
    }

    if (slicing_) {
        drawSlices(r, fonts); // one lane, with its recording cut into slices (pattern_slices.cpp)
    } else {
        drawGrid(r, fonts, onName, held, cursorColor);
    }

    // ---- what is under the cursor, spelled out -----------------------------------
    // A scene of fewer than sixteen steps: the steps past its end are never played, and are shaded.
    if (const int steps = project_.barSteps(project_.scene, sceneBar()); steps < kSteps && !slicing_)
        fill(r, kGridLeft + steps * kStepW - 1, kGridTop - 14, (kSteps - steps) * kStepW, kDrumLanes * kLaneH + 12, faded(kBg, 185));
    drawStrip(r, tight, onName, cursorColor);
    drawHints(r, fonts, onName, held);
    lockPick_.draw(r, tight, project_, project_.track);
}

// The drum grid: the step numbers, the lanes' names and cells, the hits, the cursor and the play line.
void PatternScreen::drawGrid(SDL_Renderer* r, const Fonts& fonts, bool onName, bool held, SDL_Color cursorColor) const {
    char text[64];
    // ---- step numbers --------------------------------------------------------
    for (int s = 0; s < kSteps; ++s) {
        // Counted through the cell, as the piano roll counts: bar 2 reads 17 to 32; past the scene's end, "-".
        // The FILL counts as the scene's last bar, where it plays (sceneBar).
        if (s < project_.barSteps(project_.scene, sceneBar())) std::snprintf(text, sizeof text, "%d", project_.barStartsAt(project_.scene, sceneBar()) + s + 1);
        else std::snprintf(text, sizeof text, "-");
        fonts.small.drawCentered(r, kGridLeft + s * kStepW + kCellW / 2.f, 36.f, text, s % 4 == 0 ? kText : kDim);
    }

    // ---- lane names and empty cells ----------------------------------------------
    for (int lane = 0; lane < kDrumLanes; ++lane) {
        const int y = kGridTop + lane * kLaneH;
        const bool nameHere = onName && lane == lane_;

        // The lane's name is also its volume: the box is filled as far as the
        // drum is turned up.
        box(r, kNameX, y, kNameW, kCellH, kBg, kLine);
        const int filled = static_cast<int>(std::round((kNameW - 2) * trk().laneLevel[lane]));
        if (nameHere && shaping_) {
            SDL_Color bar = kBrass;
            bar.a = 110;
            fillSpan(r, kNameX + 1, y + 1, filled, kCellH - 2, kNameX + 1.f, kNameX + 1.f + (kNameW - 2) * trk().laneLevel[lane], bar);
        } else {
            // (The lightest surface: panel on bg could not be seen in BLACK, 1.08 to 1. No edge where
            // it ends: the two pieces confused. Owner, 2026-11-18/19.)
            fillSpan(r, kNameX + 1, y + 1, filled, kCellH - 2, kNameX + 1.f, kNameX + 1.f + (kNameW - 2) * trk().laneLevel[lane], kPanel2);
        }
        if (nameHere) outline(r, kNameX - 1, y - 1, kNameW + 2, kCellH + 2, cursorColor, 2);
        const Font& nameFont = fonts.within(&Fonts::medium, laneLabel(lane), kNameW - 13.f); // (a long recording's name at XL: held at LARGE)
        nameFont.draw(r, static_cast<float>(kNameTextX), y + (kCellH - nameFont.capHeight()) / 2.f, laneLabel(lane), !onTempo_ && !onBars_ && lane == lane_ ? kTeal : kText);
        drawFeelMark(r, y, trk().laneFeel[lane]);
        drawSwingMark(r, y, trk().laneSwing[lane]);
        drawChokeMark(r, y, trk().laneChoke[lane]);

        for (int s = 0; s < kSteps; ++s) {
            box(r, kGridLeft + s * kStepW, y, kCellW, kCellH, s % 4 == 0 ? kPanel2 : kPanel, kLine);
        }
    }

    // The parts, for the interactive manual's hot spots (ui.hpp's tag; docs/manual-hotspots.json has their words).
    tag("grid.step-numbers", kGridLeft, kTopBarH + 3, kSteps * kStepW - 2, kGridTop - kTopBarH - 6);
    tag("grid.lane-names", kNameX, kGridTop, kNameW, kDrumLanes * kLaneH - 3);
    tag("grid.steps", kGridLeft, kGridTop, kSteps * kStepW - 2, kDrumLanes * kLaneH - 3);
    tag("grid.strip", kNameX, kStripY - 4, kScreenW - 2 * kNameX, kScreenH - kHintsH - 2 - (kStripY - 4));

    drawHits(r, onName, held);
    if (onStep()) {
        outline(r, kGridLeft + step_ * kStepW - 1, kGridTop + lane_ * kLaneH - 1, kCellW + 2, kCellH + 2, cursorColor, 2);
    }
    // The play line shows when the bar on screen is the one sounding: a short cell goes round under a long scene.
    const int playStep = project_.playScene == project_.scene && project_.cellBarPlaying(project_.track) == project_.bar ? project_.playStep : -1;
    if (playStep >= 0) {
        SDL_Color glow = kPurple;
        glow.a = 76;
        fill(r, kGridLeft + playStep * kStepW, kGridTop, kCellW, kDrumLanes * kLaneH - 3, glow);
    }
}

void PatternScreen::drawHits(SDL_Renderer* r, bool onName, bool held) const {
    // ---- hits ------------------------------------------------------------------------
    // Drawn after every cell, because a nudged hit sits across a cell's edge.
    // One block says three things: how tall is how loud, where it sits is
    // when it plays, and how solid is how likely.
    const int gridRight = kGridLeft + kSteps * kStepW - 2;
    for (int lane = 0; lane < kDrumLanes; ++lane) {
        const int y = kGridTop + lane * kLaneH;
        for (int s = 0; s < kSteps; ++s) {
            const float level = pat().level[lane][s];
            if (level <= 0.f) continue;
            const bool live = held && onStep() && lane == lane_ && s == step_;
            int bx = kGridLeft + s * kStepW + 4 + static_cast<int>(std::round(pat().nudge[lane][s] * kStepW));
            if (bx < kGridLeft) bx = kGridLeft;
            if (bx + kBlockW > gridRight) bx = gridRight - kBlockW;
            int h = static_cast<int>(std::round(level * kBlockFull));
            if (h < 1) h = 1;

            SDL_Color body = live ? kTeal : kText;
            const float chance = pat().chance[lane][s];
            body.a = static_cast<Uint8>(std::round(255.f * (0.12f + 0.88f * chance * chance)));
            if (live) outline(r, bx, y + 4, kBlockW, kBlockFull, kDim); // the vessel being filled
            fill(r, bx, y + 4 + kBlockFull - h, kBlockW, h, body);
            // A hit that might not play keeps its edge, so a ghost is still findable.
            if (chance < 1.f) outline(r, bx, y + 4 + kBlockFull - h, kBlockW, h, live ? kTeal : kText);
            // On a lane's name, the dice's own hits wear a brass cap: those are
            // the ones the stick will take away again.
            if (onName && lane == lane_ && pat().fromDice[lane][s]) fill(r, bx, y + 4 + kBlockFull - h, kBlockW, 3, kBrass);
            // A conditioned hit wears a purple corner, so the sometimes-hits are findable (the strip spells it).
            if (pat().cond[lane][s]) fill(r, bx, y + 4 + kBlockFull - h, 3, 3, kPurple);
            // A hit that starts part-way into its sound: a line under the
            // block for the whole sound, and a mark where this hit comes in.
            const float start = pat().start[lane][s];
            if (start > 0.f) {
                const SDL_Color mark = live && turning_ == Turning::Start ? kBrass : kPurple;
                fill(r, bx, y + kCellH - 3, kBlockW, 1, kDim);
                fill(r, bx + static_cast<int>(std::round(start * (kBlockW - 3))), y + kCellH - 5, 3, 4, mark);
            }
            drawFxMarks(r, pat().fx[lane][s], bx, y + 4 + kBlockFull - h, kBlockW, h, y + kCellH / 2, 1.1f);
        }
    }
}

// The strip under the grid: what is under the cursor, spelled out, and anything said for a moment.
void PatternScreen::drawStrip(SDL_Renderer* r, const Fonts& tight, bool onName, SDL_Color cursorColor) const {
    char text[64];
    const int stripY = kStripY;
    const auto field = [&](float fx, const char* name, const char* value, SDL_Color color) {
        tight.small.draw(r, fx, stripY, name, kDim);
        tight.large.draw(r, fx, stripY + 16.f, value, color);
    };
    const auto bar = [&](int bx, float part, SDL_Color color) {
        fill(r, bx, stripY + 20, 150, 6, kLine);
        if (part > 0.f) fill(r, bx, stripY + 20, static_cast<int>(std::round(150 * part)), 6, color);
    };
    if (session_.locking()) {
        // LOCK mode: the knob and this step's value (or none yet).
        char name[32];
        const int lane = lockFits(project_, project_.track, lockLane_) ? lockLane_ : lockFirstLane(project_, project_.track);
        if (lane >= 0) lockName(project_, project_.track, lane, name, sizeof name);
        else std::snprintf(name, sizeof name, "-");
        tight.fit(name, 110.f).draw(r, 8.f, stripY + 16.f, name, kPurple);
        tight.small.draw(r, 8.f, stripY, "LOCK", kDim);
        float at = kAutoNone;
        if (lane >= 0 && onStep()) at = session_.laneStep(lockAddress(project_.track, lane), project_.scene, lockIndex(project_, project_.track, lane, project_.scene, project_.bar, step_));
        if (at >= 0.f) {
            std::snprintf(text, sizeof text, "%d%%", static_cast<int>(std::round(at * 100.f)));
            field(134.f, "VALUE", text, kBrass);
        } else {
            field(134.f, "VALUE", "-", kDim);
        }
    } else if (onBars_) {
        field(8.f, "CELL", "BARS", kText);
        if (trk().onFill(project_.scene, project_.bar)) std::snprintf(text, sizeof text, "%s", trk().fillOn(project_.scene) ? "FILL" : "FILL OFF");
        else std::snprintf(text, sizeof text, "%d OF %d", project_.bar + 1, trk().bars[project_.scene]);
        field(134.f, "BAR", text, cursorColor);
    } else if (onTempo_) {
        field(8.f, "SONG", "TEMPO", kText);
        std::snprintf(text, sizeof text, "%d", static_cast<int>(project_.tempo));
        field(134.f, "BPM", text, cursorColor);
        bar(244, (tempoExact_ - kMinTempo) / (kMaxTempo - kMinTempo), cursorColor);
        char amount[8];
        feelAmountText(project_.songSwing, amount, sizeof amount);
        field(420.f, "SWING", amount, dicing_ ? kBrass : cursorColor); // Y held: the one being turned
        field(520.f, "DIV", divName(trk().divide), trk().divide != 1.f ? kBrass : kText); // this track's divide
    } else if (onName && feelHeld_) {
        // X is held: the strip is the lane's feel, and nothing else.
        const LaneFeel feel = trk().laneFeel[lane_];
        const int swing = trk().laneSwing[lane_];
        tight.small.draw(r, 8.f, stripY, "LANE", kDim);
        tight.fit(laneLabel(lane_), 104.f).draw(r, 8.f, stripY + 16.f, laneLabel(lane_), kText);
        feelAmountText(swing, text, sizeof text);
        field(kFeelSwingX, "SWING", text, swing ? kBrass : kText);
        feelAmountText(feel.time, text, sizeof text);
        field(kFeelTimeX, "HUMAN TIME", text, feel.time ? kBrass : kText);
        feelAmountText(feel.level, text, sizeof text);
        field(kFeelLevelX, "HUMAN LEVEL", text, feel.level ? kBrass : kText);
        bool all = true;
        for (int lane = 0; lane < kDrumLanes; ++lane) all = all && trk().laneFeel[lane] == feel && trk().laneSwing[lane] == swing;
        field(kFeelAllX, "EVERY LANE", all ? "THE SAME" : "COPY", all ? kDim : kText);
    } else if (onName) {
        tight.small.draw(r, 8.f, stripY, "LANE", kDim);
        tight.fit(laneLabel(lane_), 104.f).draw(r, 8.f, stripY + 16.f, laneLabel(lane_), kText);
        // Its feel, in a line: what X held would show in full.
        // (Not while something is being said on that row: why L1 did not open the slices.)
        if (const LaneFeel feel = trk().laneFeel[lane_]; (!feel.atRest() || trk().laneSwing[lane_]) && !said()[0]) {
            char swing[8], time[8], level[8], summary[64];
            feelAmountText(trk().laneSwing[lane_], swing, sizeof swing);
            feelAmountText(feel.time, time, sizeof time);
            feelAmountText(feel.level, level, sizeof level);
            std::snprintf(summary, sizeof summary, "SWING %s   HUMAN TIME %s   HUMAN LEVEL %s", swing, time, level);
            tight.small.drawRight(r, 632.f, stripY + 44.f, summary, kPurple);
        }
        std::snprintf(text, sizeof text, "%d%%", static_cast<int>(std::round(trk().laneLevel[lane_] * 100.f)));
        field(134.f, "DRUM VOLUME", text, dicing_ ? kText : cursorColor);
        bar(244, trk().laneLevel[lane_], dicing_ ? kDim : cursorColor);
        if (slicing_ && shaping_) {
            // A held: what it turns here, the volume (UP / DOWN) and how the slices are cut (LEFT / RIGHT: SLICES AT THE HITS).
            field(430.f, "SLICES", cutsWord(text, sizeof text), cursorColor);
        } else if (slicing_) {
            field(430.f, "EACH HIT PLAYS", trk().laneOneSlice[lane_] ? "ONE SLICE" : "RUNS ON", trk().laneOneSlice[lane_] ? kPurple : kText);
        } else {
            std::snprintf(text, sizeof text, "%d", diceHits(lane_));
            field(430.f, "DICE HITS", text, dicing_ ? kBrass : kText);
        }
    } else {
        drawHitStrip(r, tight);
    }

    // Something said for a moment (why L1 did not open the slices).
    // (SAVED with a long name: its stem cut to the strip, its number kept, as the kit's EDIT does)
    if (cutDeletePart_ > 0.f) { // hold B on a slice's cut: the words, and the bar filling under them
        tight.small.draw(r, 8.f, stripY + 44.f, kCutDeletingWords, kText);
        fill(r, 8, stripY + 60, static_cast<int>(624.f * (cutDeletePart_ > 1.f ? 1.f : cutDeletePart_)), 3, faded(kStop, 150));
    } else if (said()[0]) {
        tight.small.draw(r, 8.f, stripY + 44.f, cutToRoom(said(), tight.small, 624.f).c_str(), kBrass);
    }
}

// The strip on a step: its hit's level, nudge, chance and start (or, X held, its step effects).
void PatternScreen::drawHitStrip(SDL_Renderer* r, const Fonts& tight) const {
    char text[64];
    const int stripY = kStripY;
    const auto field = [&](float fx, const char* name, const char* value, SDL_Color color) {
        tight.small.draw(r, fx, stripY, name, kDim);
        tight.large.draw(r, fx, stripY + 16.f, value, color);
    };
    tight.small.draw(r, 8.f, stripY, "LANE", kDim);
    tight.fit(laneLabel(lane_), 104.f).draw(r, 8.f, stripY + 16.f, laneLabel(lane_), kText);
    std::snprintf(text, sizeof text, "%d", project_.barStartsAt(project_.scene, sceneBar()) + step_ + 1);
    field(120.f, "STEP", text, kText);
    if (!hitHere()) {
        field(190.f, "LEVEL", "-", kDim);
        field(290.f, "NUDGE", "-", kDim);
        field(420.f, "CHANCE", "-", kDim);
        field(520.f, slicing_ ? "SLICE" : "START", "-", kDim);
    } else if (fxHeld_) {
        // X is held: the strip is the hit's step effects, and nothing else.
        const StepFx& fx = pat().fx[lane_][step_];
        if (fx.pitch == 0) std::snprintf(text, sizeof text, "0");
        else std::snprintf(text, sizeof text, "%+d", fx.pitch);
        // (Five of them: closer together than the four a hit has when X is not held.)
        field(kFxPitchX, "PITCH", text, fx.pitch ? kBrass : kText);
        std::snprintf(text, sizeof text, fx.hits() > 1 ? "x%d" : "OFF", fx.hits());
        field(kFxRatchetX, "RATCHET", text, fx.hits() > 1 ? kBrass : kText);
        field(kFxReverseX, "REVERSE", fx.reverse ? "ON" : "OFF", fx.reverse ? kBrass : kText);
        field(kFxCutX, "CUT", fx.cut == 1 ? "1 STEP" : fx.cut == 2 ? "1/2 STEP" : fx.cut == 3 ? "1/4 STEP" : "OFF", fx.cut ? kBrass : kText);
        field(kFxThrowX, "THROW", throwName(fx.throwTo), fx.throwTo ? kBrass : kText);
    } else {
        // The one the stick has hold of is brass; the others are quiet.
        const auto shade = [&](Turning t) { return turning_ == t ? kBrass : (turning_ == Turning::Nothing ? kTeal : kText); };
        std::snprintf(text, sizeof text, "%d%%", static_cast<int>(std::round(pat().level[lane_][step_] * 100.f)));
        field(190.f, "LEVEL", text, shade(Turning::Level));
        const int n = static_cast<int>(std::round(pat().nudge[lane_][step_] * 100.f));
        if (n == 0) std::snprintf(text, sizeof text, "ON GRID");
        else std::snprintf(text, sizeof text, "%d%% %s", std::abs(n), n < 0 ? "EARLY" : "LATE");
        field(290.f, "NUDGE", text, shade(Turning::Nudge));
        std::snprintf(text, sizeof text, "%d%%", static_cast<int>(std::round(pat().chance[lane_][step_] * 100.f)));
        field(420.f, "CHANCE", text, shade(Turning::Chance));
        // Where in the sound it begins, with a picture of the sound when there is one.
        const float start = pat().start[lane_][step_];
        if (slicing_) {
            // Which slice, and how far past its cut if the start has been slid off it (a share of the slice).
            const float into = trk().laneCuts[lane_].even() ? start * slices() - sliceOf(step_) : (start - cutAt(sliceOf(step_))) / slicePart(cutAt(sliceOf(step_)));
            if (into > 0.01f) std::snprintf(text, sizeof text, "%d + %d%%", sliceOf(step_) + 1, static_cast<int>(std::round(into * 100.f)));
            else std::snprintf(text, sizeof text, "%d OF %d", sliceOf(step_) + 1, slices());
        } else if (start <= 0.f) std::snprintf(text, sizeof text, "THE TOP");
        else std::snprintf(text, sizeof text, "%d%% IN", static_cast<int>(std::round(start * 100.f)));
        field(520.f, slicing_ ? "SLICE" : "START", text, shade(Turning::Start));
        // Its step effects, in a line: what X held would show in full.
        const StepFx& fx = pat().fx[lane_][step_];
        const std::uint8_t cond = pat().cond[lane_][step_];
        if ((fx.any() || cond) && !said()[0]) { // (the said line has the row while it shows: SAVED, as the feel's summary)
            std::string summary;
            const auto add = [&](const char* word) { summary += (summary.empty() ? "" : "   ") + std::string(word); };
            if (cond) add(condName(cond)); // the trig condition first: whether it plays, before what it does
            if (fx.pitch) std::snprintf(text, sizeof text, "PITCH %+d", fx.pitch), add(text);
            if (fx.hits() > 1) std::snprintf(text, sizeof text, "RATCHET x%d", fx.hits()), add(text);
            if (fx.reverse) add("REVERSE");
            if (fx.cut) add(fx.cut == 1 ? "CUT 1 STEP" : fx.cut == 2 ? "CUT 1/2" : "CUT 1/4");
            if (fx.throwTo) std::snprintf(text, sizeof text, "THROW %s", throwName(fx.throwTo)), add(text);
            tight.small.drawRight(r, 632.f, stripY + 44.f, summary.c_str(), kPurple);
        }
        const Session::LaneSound& sound = session_.laneSound(project_.track, lane_);
        if (!slicing_ && !sound.peaks.empty() && (turning_ == Turning::Start || start > 0.f)) {
            const int wx = 8, wy = stripY + 38, ww = fx.any() ? 300 : 624, wh = 20; // narrower, to leave the effects their room
            const int count = static_cast<int>(sound.peaks.size());
            for (int i = 0; i < count; ++i) {
                const int px = wx + ww * i / count, ph = 1 + static_cast<int>(sound.peaks[static_cast<std::size_t>(i)] * (wh - 1));
                const bool played = static_cast<float>(i) / count >= start;
                fill(r, px, wy + (wh - ph) / 2, ww / count, ph, played ? kText : kLine);
            }
            fill(r, wx + static_cast<int>(start * ww), wy - 2, 2, wh + 4, turning_ == Turning::Start ? kBrass : kPurple);
        }
    }
}

void PatternScreen::drawHints(SDL_Renderer* r, const Fonts& fonts, bool onName, bool held) const {
    // ---- hints -------------------------------------------------------------------
    // Only what does something here, and what the ONE stick does right now.
    Hint hints[7];
    int count = 0;
    const auto hint = [&](const char* key, const char* does) { hints[count].key = key; hints[count].does = does; ++count; };
    char brushText[40];
    if (lockPick_.open) {
        hint("UP / DOWN", "move");
        hint("A", "pick");
        hint("B", "back");
    } else if (session_.locking() && onBars_) {
        hint("Y", "knob");
        hint("TAP X", "done");
    } else if (session_.locking()) {
        hint("Y", "knob");
        hint("L2 / R2", "value");
        hint("X", "roll");
        hint("B", "clear");
    } else if (feelHeld_ && onName) {
        // As on a hit: each button under the field it sets, the dice alone at the left.
        const HintUnder under[] = {{kFeelSwingX, "L1 / R1"}, {kFeelTimeX, "LEFT / RIGHT"}, {kFeelLevelX, "UP / DOWN"}, {kFeelAllX, "A"}};
        ui::hintsUnder(r, fonts, "Y", under, 4);
        return;
    } else if (fxHeld_ && hitHere()) { // (as the strip above: its fields are there only on a hit)
        // Each button under the field it sets, with no word: the field's name is right above it.
        // The dice roll all of it and stand alone at the left. (THROW is so far right that the
        // bar has no room left to say how the help is opened; the help card says it.)
        const HintUnder under[] = {{kFxPitchX, "UP / DOWN"}, {kFxRatchetX, "LEFT / RIGHT"}, {kFxReverseX, "L1"}, {kFxCutX, "R1"}, {kFxThrowX, "A"}};
        ui::hintsUnder(r, fonts, "Y", under, 5);
        return;
    } else if (l1First_ && !held && paint_ == Paint::None && !onBars_ && !onTempo_) {
        hint("UP / DOWN", "change bar");
        hint("LEFT / RIGHT", "bar count");
        hint("R1", "copy bar");
        hint("A", "paste bar");
        if (const char* fill = Session::fillKeyHint(trk(), project_.scene, project_.bar)) hint("Y", fill); // the FILL
    } else if (slicing_ && paint_ == Paint::OneLevel) {
        hint("DRAG", "lay the break out in order");
        hint("+ R2", "shuffled");
    } else if (slicing_ && paint_ == Paint::Random) {
        hint("DRAG", "a random slice on every step");
    } else if (slicing_ && dicing_ && onName) {
        hint("UP / DOWN", "more / fewer hits");
        hint("RIGHT", "roll the slices");
        hint("LEFT", "back in order");
        hint("TAP Y", "reshuffle");
    } else if (slicing_ && !held && onName) {
        hint("UP / DOWN", "one slice / runs on");
        hint("HOLD A", "volume");
        hint("HOLD Y", "dice");
        hint("HOLD X", "feel");
        hint("L1", "grid");
    } else if (slicing_ && !held) {
        if (hitHere()) hint("UP / DOWN", "slice");
        hint(hitHere() ? "HOLD A" : "A", hitHere() ? "level / nudge" : "place"); // (a tap of A on a hit does nothing)
        if (hitHere()) hint("Y", "chance");
        if (hitHere()) hint("HOLD X", "effects");
        hint("HOLD R1", "in order");
        hint("L1", "grid");
        if (!hitHere()) hint("R1 + R2", "shuffle");
    } else if (paint_ == Paint::OneLevel) {
        std::snprintf(brushText, sizeof brushText, "paint hits at %d%%", static_cast<int>(std::round(brush_ * 100.f)));
        hint("DRAG", brushText);
        hint("+ R2", "random levels");
    } else if (paint_ == Paint::Random) {
        hint("DRAG", "paint hits at random levels");
    } else if (shaping_ && onStep()) {
        hint("UP / DOWN", "level");
        hint("LEFT / RIGHT", "nudge");
        hint("L2 / R2", "nudge early / late");
    } else if (dicing_ && onStep() && slicing_ && hitHere()) {
        // The slice view, Y held on a hit: its slice's cut (SLICES AT THE HITS, batch S2) and SAVE THE SLICE (S1).
        hint("UP / DOWN", "chance");
        hint("LEFT / RIGHT", "move cut");
        hint("A", "add cut");
        hint("HOLD B", "delete it"); // (the cut: "delete cut" ran 6 pixels over)
        hint("R1", "save slice");
    } else if (dicing_ && onStep()) {
        hint("UP / DOWN", "chance");
        hint("LEFT / RIGHT", "where the sound starts");
        hint("TAP Y", "100 > 75 > 50 > 25");
    } else if (dicing_ && onName && evening_) {
        hint("R1 / L1", "more / fewer, even");
        hint("LEFT / RIGHT", "turn it a step");
    } else if (dicing_ && onName) {
        hint("UP / DOWN", "hits");
        hint("RIGHT", "roll starts");
        hint("LEFT", "to the top");
        hint("R1 / L1", "even");
        hint("TAP Y", "reshuffle");
    } else if (shaping_ && !dicing_) { // (with Y held too, Y has the directions: its bar shows)
        hint("UP / DOWN", onTempo_ ? "tempo" : onBars_ ? "more / fewer" : "drum volume");
        if (onBars_) hint("LEFT / RIGHT", "bar");
        if (slicing_ && onName) hint("LEFT / RIGHT", "cut at the hits"); // (SLICES AT THE HITS: EVEN, AT HITS 1..10)
    } else if (onBars_) {
        hint("HOLD A", "more / fewer");
        hint("START", project_.playing ? "stop" : "play");
        hint("RIGHT", "tempo"); // TEMPO is right of BARS (owner, 2026-11-28; LEFT / RIGHT showed the bar: hold A now)
        hint("TAP Y", project_.bar == kFillSlot && trk().fillMade(project_.scene) ? "roll fill" : "roll bar");
        hint("TAP X", "locks");
    } else if (dicing_ && onTempo_) {
        // Y held on TEMPO: what it turns. The bar unheld has no room for both: holding Y for the
        // swing shows the divide too.
        hint("UP / DOWN", "swing");
        hint("LEFT / RIGHT", "divide");
    } else if (onTempo_) {
        hint("A", "tap");
        hint("HOLD A", "tempo");
        hint("START", project_.playing ? "stop" : "play");
        hint("LEFT", "bars"); // BARS is left of the tempo (owner, 2026-11-28: it was UP)
        hint("TAP Y", "roll kit");
        hint("HOLD Y", "swing");
    } else if (onName) {
        hint("HOLD A", "volume");
        hint("HOLD Y", "dice");
        hint("TAP Y", "roll");
        hint("HOLD X", "feel");
        if (canSlice(lane_)) hint("L1", "slices");
    } else {
        // As on the piano roll: on a hit, what is done to it (a tap of B deletes it, HOLD R1 paints at its
        // level); on an empty step, the brushes, which start there, and HOLD B, which deletes what it is
        // dragged over. Every list here fits with the help at the end, HLD SEL: HELP too: on a hit that
        // takes "fx" for "effects" (34 pixels: with "effects" the list was 14 over).
        // On a hit A turns only held (a tap does nothing there), and Y's tap steps the chance; where the sound
        // starts is hold Y + LEFT / RIGHT, which the held bar says (hint audit, 2026-11-28).
        if (hitHere()) {
            hint("HOLD A", "level / nudge");
            hint("Y", "chance");
            hint("HOLD X", "fx");
            hint("B", "delete");
            hint("HOLD R1", "paint");
        } else {
            hint("A", "place");
            hint("Y", "maybe");
            hint("HOLD B", "delete");
            hint("HOLD R1", "paint");
            if (canSlice(lane_)) hint("L1", "slices"); // on a recording, this is worth more room than the random brush
            else hint("R1 + R2", "random");
        }
    }
    ui::hints(r, fonts, hints, count);
}

} // namespace apotheca
