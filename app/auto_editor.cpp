// The automation step editor: auto_editor.hpp says what it is; docs/dev/notes-and-mods.md every key and why.

#include "auto_editor.hpp"

#include <cmath>
#include <cstdio>

#include "apotheca/fill_rule.hpp"
#include "text.hpp"

namespace apotheca {

using namespace ui;

namespace {
constexpr int kMostBars = kMaxBars + 1; // a cell's own bars and its FILL
float held01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }
} // namespace

bool AutoEditor::open(const AutoLane& lane, int scene, int track, View view, const void* owner) {
    if (!laneFits(project_, lane) || scene < 0 || scene >= kMaxScenes) return false;
    open_ = true;
    lane_ = lane;
    scene_ = scene;
    track_ = track;
    view_ = view;
    owner_ = owner;
    barAt_ = 0;
    step_ = 0;
    // The cursor starts on the bar being worked on (the grids' bar), at its first step. (A scene's lane: the scene's
    // bar of that number.)
    int bars[kMostBars];
    const int n = laneBars(project_, lane_, scene_, bars, kMostBars);
    for (int i = 0; i < n; ++i)
        if (bars[i] == project_.bar) barAt_ = i;
    aHeld_ = aTap_ = penOn_ = bHeld_ = deleteTimed_ = false;
    deletePart_ = 0.f;
    repeating_ = Button::None;
    stickX_ = stickY_ = 0.f;
    stickWasX_ = stickWasY_ = false;
    stickWait_ = true; // (a stick still pushed from the knob moves nothing until it is back in the middle)
    return true;
}

void AutoEditor::close() {
    if (!open_) return;
    letGoStep();
    open_ = false;
    stroking_ = false;
    aHeld_ = aTap_ = penOn_ = bHeld_ = false;
    deletePart_ = 0.f;
}

int AutoEditor::barsShown() const {
    int bars[kMostBars];
    return laneBars(project_, lane_, scene_, bars, kMostBars);
}

int AutoEditor::bar() const {
    int bars[kMostBars];
    const int n = laneBars(project_, lane_, scene_, bars, kMostBars);
    if (n <= 0) return 0;
    return bars[barAt_ < 0 ? 0 : (barAt_ >= n ? n - 1 : barAt_)];
}

void AutoEditor::clampCursor() {
    const int n = barsShown();
    if (barAt_ >= n) barAt_ = n > 0 ? n - 1 : 0;
    if (barAt_ < 0) barAt_ = 0;
    if (step_ < 0) step_ = 0;
    if (step_ >= kSteps) step_ = kSteps - 1;
}

void AutoEditor::goTo(int barAt, int step) {
    barAt_ = barAt;
    step_ = step;
    clampCursor();
}

float AutoEditor::shown(int index) const {
    const float v = stepAt(index);
    return v >= 0.f ? v : laneKnob(project_, lane_);
}

// ---- undo: one step a gesture ------------------------------------------------------------------

void AutoEditor::holdStep() {
    if (stepHeldOpen_) return;
    session_.beginHeldUndoStep();
    stepHeldOpen_ = true;
}

void AutoEditor::letGoStep() {
    if (!stepHeldOpen_) return;
    session_.endHeldUndoStep();
    stepHeldOpen_ = false;
}

// ---- the panel's finger ------------------------------------------------------------------------

void AutoEditor::strokeBegin() {
    if (!open_) return;
    stroking_ = true;
    holdStep();
}

void AutoEditor::strokeTo(int step, float value) {
    if (!open_ || !stroking_) return;
    step = step < 0 ? 0 : (step >= kSteps ? kSteps - 1 : step);
    float v = held01(value);
    if (const int count = laneChoices(project_, lane_)) { // a choice: the one under the finger, at its middle
        int which = static_cast<int>(v * static_cast<float>(count));
        which = which >= count ? count - 1 : which;
        v = (static_cast<float>(which) + 0.5f) / static_cast<float>(count);
    }
    step_ = step;
    write(bar() * kSteps + step, v);
}

void AutoEditor::strokeEnd() {
    if (!stroking_) return;
    stroking_ = false;
    if (!aHeld_ && !bHeld_) letGoStep(); // (A's pass or B's hold, begun meanwhile, keeps its own)
}

// ---- editing ------------------------------------------------------------------------------------

// Through the Session (setLaneStep: the track's store or the scene's): undo, the engine, a frozen track refused.
void AutoEditor::write(int index, float value) {
    if (there()) session_.setLaneStep(lane_, scene_, index, value < 0.f ? kAutoNone : held01(value));
}

// A step along the cell: past the last step of a bar is the first of the next; the cell's ends stop (`pressed` or
// not: a cursor in a cell, as the drum grid's steps).
void AutoEditor::move(int by, bool pressed) {
    (void)pressed;
    const int n = barsShown();
    int s = step_ + by, b = barAt_;
    if (s >= kSteps) {
        if (b + 1 >= n) return;
        ++b, s = 0;
    } else if (s < 0) {
        if (b <= 0) return;
        --b, s = kSteps - 1;
    }
    barAt_ = b, step_ = s;
}

void AutoEditor::stepBar(int by) {
    const int to = barAt_ + by;
    if (to < 0 || to >= barsShown()) return;
    barAt_ = to;
}

// A push of the D-pad: the step's value a twentieth up or down (LEVEL: a dB, as the mixer's), landing on them, as a
// macro or an effect's amount turns with A held (an empty step starts from the knob's value, then moves); a choice
// clicks to the next.
void AutoEditor::turnBy(int by) {
    const int i = index();
    const float now = shown(i);
    float to;
    if (const int count = laneChoices(project_, lane_)) {
        int which = static_cast<int>(now * static_cast<float>(count));
        which = (which >= count ? count - 1 : which) + by;
        if (which < 0 || which >= count) return;
        to = (static_cast<float>(which) + 0.5f) / static_cast<float>(count);
    } else {
        const float notches = static_cast<float>(laneNotches(lane_));
        const float at = now * notches;
        to = held01((by > 0 ? std::floor(at + 1.001f) : std::ceil(at - 1.001f)) / notches);
    }
    write(i, to);
    pen_ = to;
}

// The stick up / down: the step's value turned smoothly (a choice: one click a push, at the list's pace held on).
void AutoEditor::turnSmooth(float amount) {
    if (amount == 0.f) return;
    const int i = index();
    pen_ = held01(shown(i) + amount);
    write(i, pen_);
}

// A down on the lane: the pen. Nothing is written until it moves (a tap of A goes back, a rest writes nothing).
void AutoEditor::penDown() {
    aHeld_ = true;
    penOn_ = false;
    pen_ = shown(index());
    for (int i = 0; i < kAutoSteps; ++i) before_[i] = stepAt(i);
    holdStep(); // the pass, however long, is one step of undo
}

void AutoEditor::penUp() {
    aHeld_ = false;
    penOn_ = false;
    letGoStep();
}

// B with A held (the standard's "B during a held pick puts back what the press found"): the lane as A found it, and A
// is spent until it is pressed again.
void AutoEditor::putBack() {
    for (int i = 0; i < kAutoSteps; ++i)
        if (stepAt(i) != before_[i]) write(i, before_[i]);
    aHeld_ = false;
    aTap_ = false;
    penOn_ = false;
    letGoStep();
    session_.say("AS IT WAS");
}

// Y: the dice, on every step of the bar shown (as LOCK's X rolls the bar). One step of undo.
void AutoEditor::roll() {
    const auto dice = [&](std::uint32_t outOf) {
        dice_ = dice_ * 1664525u + 1013904223u;
        return (dice_ >> 12) % outOf;
    };
    dice_ ^= lastMs_ * 2654435761u;
    const int count = laneChoices(project_, lane_);
    session_.beginOwnUndoStep();
    for (int s = 0; s < kSteps; ++s) {
        const float v = count > 0 ? (static_cast<float>(dice(static_cast<std::uint32_t>(count))) + 0.5f) / static_cast<float>(count) : static_cast<float>(dice(101)) / 100.f;
        write(bar() * kSteps + s, v);
    }
    session_.endOwnUndoStep();
    char name[40], text[64];
    laneName(project_, lane_, name, sizeof name);
    std::snprintf(text, sizeof text, "ROLLED %s", name);
    session_.say(text);
}

// X: the track heard as long as X is held (the App lets go when it is up), over the song too. A scene's lane: the
// track the screen was on (FX's); from the master's head on SONG, nothing (the song is what it moves).
void AutoEditor::hear() {
    const int t = track_;
    if (t < 0 || t >= kNumTracks) return;
    const TrackKind kind = project_.tracks[t].kind;
    if (kind == TrackKind::Drums) session_.hearLaneHeld(t, 0, kPlacedLevel, owner_);
    else if (isSynth(kind)) session_.auditionHeld(t, 60, kPlacedLevel, owner_);
}

// ---- buttons ------------------------------------------------------------------------------------

void AutoEditor::onButton(const ButtonEvent& event, const Input& input) {
    if (!open_) return;
    const Button b = event.button;
    if (event.down && b != Button::A) aTap_ = false; // anything else pressed: A's let go is no tap
    if (event.down && b != Button::B && bHeld_) bHeld_ = false, deletePart_ = 0.f, letGoStep(); // (any other press calls a delete off)
    if (b == Button::A) {
        if (event.down) {
            aTap_ = true;
            aDownAt_ = lastMs_;
            penDown();
        } else {
            const bool tap = aTap_ && aHeld_ && lastMs_ - aDownAt_ <= kTapMs;
            penUp();
            aTap_ = false;
            if (tap) close(); // back where it was opened
        }
        return;
    }
    if (!event.down) {
        if (b == repeating_) repeating_ = Button::None;
        if (b == Button::B && bHeld_) bHeld_ = false, deletePart_ = 0.f, letGoStep();
        return;
    }
    if (b == Button::X) {
        hear();
        return;
    }
    if (b == Button::B) {
        if (aHeld_) {
            putBack();
            return;
        }
        // A tap empties the step (back to the knob); held on, the bar fills and the whole lane in this cell is emptied
        // (half a second: SEL + B brings it back). The two are one step of undo.
        holdStep();
        write(index(), kAutoNone);
        bHeld_ = true;
        deleteTimed_ = false;
        deletePart_ = 0.f;
        return;
    }
    if (b == Button::Y) {
        if (!aHeld_) roll();
        return;
    }
    if (b == Button::L1 || b == Button::R1) {
        stepBar(b == Button::R1 ? 1 : -1);
        return;
    }
    if (b == Button::Start && !input.held(Button::Select)) {
        session_.togglePlay(false);
        return;
    }
    if (isDirection(b)) {
        if (b == Button::Left || b == Button::Right) {
            move(b == Button::Right ? 1 : -1, true);
            if (aHeld_) write(index(), pen_), penOn_ = true; // the pen carried to the next step
        } else {
            turnBy(b == Button::Up ? 1 : -1);
            if (aHeld_) penOn_ = true;
        }
        repeating_ = b;
        repeat_.restart();
    }
}

void AutoEditor::update(const Input& input, Uint32 nowMs) {
    if (!open_) return;
    float dt = lastMs_ == 0 ? 0.016f : static_cast<float>(nowMs - lastMs_) / 1000.f;
    if (dt > 0.05f) dt = 0.05f;
    dt *= gStickSpeed; // everything the stick does, slower or faster, from one number
    lastMs_ = nowMs;
    if (!there()) { // the knob went (its effect deleted, an undo, another instrument)
        close();
        return;
    }
    clampCursor(); // (an undo can make the cell shorter)
    // What is held is asked afresh each frame (screen.hpp's rule).
    if (aHeld_ && !input.held(Button::A)) penUp(), aTap_ = false;
    if (bHeld_ && !input.held(Button::B)) bHeld_ = false, deletePart_ = 0.f, letGoStep();
    if (bHeld_) {
        if (!deleteTimed_) deleteTimed_ = true, deleteSince_ = nowMs;
        deletePart_ = static_cast<float>(nowMs - deleteSince_) / static_cast<float>(kHoldUndoneMs);
        if (deletePart_ >= 1.f) {
            bool any = false;
            for (int i = 0; i < kAutoSteps && !any; ++i) any = stepAt(i) >= 0.f;
            session_.clearLane(lane_, scene_);
            bHeld_ = false;
            deletePart_ = 0.f;
            letGoStep();
            char name[40], text[112];
            laneName(project_, lane_, name, sizeof name);
            std::snprintf(text, sizeof text, "%s: LANE DELETED (SEL+B BRINGS IT BACK)", name);
            session_.say(any ? text : "NOTHING WRITTEN");
        }
    }

    const float x = input.stickX(), y = input.stickY();
    if (stickWait_ && x == 0.f && y == 0.f) stickWait_ = false;
    const StickAxes both = stickWait_ ? StickAxes{0.f, 0.f} : stickAxes(x, y);
    if (both.x != 0.f || both.y != 0.f) aTap_ = false; // (A held and the stick moved: a pass, not a tap)
    // Up / down turns the step (the pen's value, A held). A choice clicks once a push, then at the list's pace.
    if (both.y == 0.f) stickY_ = 0.f, stickWasY_ = false;
    else if (laneChoices(project_, lane_) > 0) {
        stickY_ += stickWasY_ ? stickPerSecond(Pace::List) * dt : 1.f;
        stickWasY_ = true;
        for (; stickY_ >= 1.f; stickY_ -= 1.f) turnBy(both.y < 0.f ? 1 : -1);
        if (aHeld_) penOn_ = true;
    } else {
        turnSmooth(-stickWay(both.y) * kTurnPerSecond * dt);
        if (aHeld_) penOn_ = true;
    }
    // Across: the cursor, at twice the held D-pad's pace; with A held every step it reaches is written at the pen's
    // value, so a push across draws a line and a push on the slant draws a ramp.
    if (both.x == 0.f) stickX_ = 0.f, stickWasX_ = false;
    else {
        stickX_ += stickWasX_ ? stickPerSecond(Pace::Cursor) * dt : 1.f;
        stickWasX_ = true;
        if (aHeld_ && !penOn_) write(index(), pen_), penOn_ = true; // (the step it starts on too)
        for (; stickX_ >= 1.f; stickX_ -= 1.f) {
            const int was = index();
            move(both.x > 0.f ? 1 : -1, false);
            if (aHeld_ && index() != was) write(index(), pen_);
        }
    }
    // A held D-pad: the cursor's pace for the cursor and a value turned; a choice the list's.
    const Pace pace = (repeating_ == Button::Up || repeating_ == Button::Down) && laneChoices(project_, lane_) > 0 ? Pace::List : Pace::Cursor;
    while (repeating_ != Button::None && repeat_.due(nowMs, input.held(repeating_), pace)) {
        if (repeating_ == Button::Left || repeating_ == Button::Right) {
            move(repeating_ == Button::Right ? 1 : -1, false);
            if (aHeld_) write(index(), pen_);
        } else {
            turnBy(repeating_ == Button::Up ? 1 : -1);
        }
    }
}

// ---- drawing ------------------------------------------------------------------------------------

void AutoEditor::draw(SDL_Renderer* r, const Fonts& fonts) const {
    if (!open_) return;
    char name[40], text[96], track[24];
    // A track's lane is its cell's; a scene's lane says whose it is: the scene's (the master, the buses).
    if (lane_.ofScene()) std::snprintf(track, sizeof track, "SCENE %d", scene_ + 1);
    else trackName(project_, lane_.owner, track, sizeof track);
    laneName(project_, lane_, name, sizeof name);
    std::snprintf(text, sizeof text, "%s / LANE", track);
    topBar(r, fonts, view_, text, project_);

    int bars[kMostBars];
    const int n = laneBars(project_, lane_, scene_, bars, kMostBars);
    const int here = barAt_ < n ? barAt_ : n - 1;
    const int meter = project_.meterOf(scene_);
    const float knob = laneKnob(project_, lane_);
    // The step playing: the cell's bar (its FILL where it plays), a scene's lane the scene's bar; in this scene only.
    const int playing = project_.playScene == scene_ ? session_.lanePlaying(lane_) : -1;
    const SDL_Color cursorColour = aHeld_ ? kBrass : kTeal; // a held cursor is brass

    // The knob's name, and which bar of the cell.
    const float right = static_cast<float>(kScreenW - 12);
    const bool onFill = n > 0 && bars[here] == kFillSlot;
    if (onFill) std::snprintf(text, sizeof text, "FILL");
    else std::snprintf(text, sizeof text, "BAR %d OF %d", here + 1, n - (n > 0 && bars[n - 1] == kFillSlot ? 1 : 0));
    const Font& barFont = fonts.within(&Fonts::medium, text, 170.f);
    barFont.drawRight(r, right, static_cast<float>(kNameY) + 4.f, text, kText);
    const float nameRoom = right - barFont.width(text) - 24.f;
    fonts.within(&Fonts::large, name, nameRoom).draw(r, 12.f, static_cast<float>(kNameY), name, kText);

    // The step under the cursor: its value (purple: written; dim: it rests at the knob), and the knob's own, dim.
    const int i = index();
    const float written = stepAt(i);
    char value[32], knobText[48];
    laneValueText(project_, lane_, written >= 0.f ? written : knob, value, sizeof value);
    std::snprintf(text, sizeof text, "STEP %d", step_ + 1);
    const Font& small = fonts.small;
    small.draw(r, 12.f, static_cast<float>(kValueY) + 6.f, text, kDim);
    const float valueX = 12.f + small.width("STEP 16") + 14.f;
    if (bHeld_) {
        fonts.within(&Fonts::medium, "HOLD B: DELETE THE LANE", right - valueX).draw(r, valueX, static_cast<float>(kValueY) + 2.f, "HOLD B: DELETE THE LANE", kStop);
    } else {
        fonts.medium.draw(r, valueX, static_cast<float>(kValueY) + 2.f, written >= 0.f ? value : "REST", written >= 0.f ? cursorColour : kDim);
        if (written < 0.f) fonts.medium.draw(r, valueX + fonts.medium.width("REST") + 10.f, static_cast<float>(kValueY) + 2.f, value, kDim);
    }
    char knobValue[32];
    laneValueText(project_, lane_, knob, knobValue, sizeof knobValue);
    std::snprintf(knobText, sizeof knobText, "KNOB %s", knobValue);
    small.drawRight(r, right, static_cast<float>(kValueY) + 6.f, knobText, kDim);

    tag("lane.name", 8, kNameY - 4, kScreenW - 16, kValueY - kNameY); // (the hot spots: ui.hpp's tag)
    tag("lane.value", 8, kValueY, kScreenW - 16, 26);
    tag("lane.bars", kLaneX - 2, kMapY - 2, n * (kMapBoxW + kMapGap) - kMapGap + 4, kMapH + 8);
    tag("lane.steps", kLaneX - 1, kLaneY - 1, kLaneW + 2, kLaneH + 24);

    // Every bar of the cell, small: written steps purple, the rest a dim line at the knob; the cursor's bar outlined,
    // the step playing a purple tick under it.
    for (int k = 0; k < n; ++k) {
        const int bx = kLaneX + k * (kMapBoxW + kMapGap);
        box(r, bx, kMapY, kMapBoxW, kMapH, kPanel, k == here ? cursorColour : kLine);
        if (k == here) outline(r, bx - 1, kMapY - 1, kMapBoxW + 2, kMapH + 2, cursorColour, 1);
        const int innerH = kMapH - 6;
        for (int s = 0; s < kSteps; ++s) {
            const int cx = bx + 4 + s * kMapColW;
            const float v = stepAt(bars[k] * kSteps + s);
            if (v >= 0.f) {
                const int h = 1 + static_cast<int>(v * static_cast<float>(innerH - 1));
                fill(r, cx, kMapY + 3 + innerH - h, kMapColW - 1, h, s < meter ? kPurple : kLine);
            } else {
                fill(r, cx, kMapY + 3 + innerH - 1 - static_cast<int>(knob * static_cast<float>(innerH - 1)), kMapColW - 1, 1, s < meter ? kDim : kLine);
            }
            if (playing == bars[k] * kSteps + s) fill(r, cx, kMapY + kMapH + 2, kMapColW - 1, 3, kPurple);
        }
    }

    // The steps of the bar under the cursor, large.
    box(r, kLaneX - 1, kLaneY - 1, kLaneW + 2, kLaneH + 2, kPanel, kLine);
    const int barPlace = n > 0 ? bars[here] : 0;
    const int top = kLaneY + 10, h = kLaneH - 12; // (10 at the top for the step playing)
    const int knobY = top + h - 1 - static_cast<int>(knob * static_cast<float>(h - 1));
    for (int s = 0; s < kSteps; ++s) {
        const int cx = kLaneX + s * kColW;
        const bool cursor = s == step_;
        const bool heard = s < meter;
        if (cursor) fill(r, cx, kLaneY, kColW, kLaneH, kPanel2);
        else if (!heard) fill(r, cx, kLaneY, kColW, kLaneH, kBg); // (past the scene's meter: kept, never heard)
        if (s > 0 && s % 4 == 0) fill(r, cx, kLaneY, 1, kLaneH, kLine); // the beats
        const float v = stepAt(barPlace * kSteps + s);
        if (v >= 0.f) {
            const int bh = 2 + static_cast<int>(v * static_cast<float>(h - 2));
            fill(r, cx + kInset, top + h - bh, kColW - 2 * kInset, bh, heard ? kPurple : kLine);
        } else {
            fill(r, cx + kInset, knobY - 1, kColW - 2 * kInset, 3, heard ? kDim : kLine); // rests at the knob
        }
        if (playing == barPlace * kSteps + s) fill(r, cx + 2, kLaneY + 2, kColW - 4, 5, kPurple);
        if (cursor) outline(r, cx, kLaneY, kColW, kLaneH, cursorColour, 2);
    }
    if (bHeld_ && deletePart_ > 0.f) fill(r, kLaneX, kLaneY + kLaneH - 6, static_cast<int>(static_cast<float>(kLaneW) * (deletePart_ > 1.f ? 1.f : deletePart_)), 6, kStop);
    // The steps' numbers under the beats.
    for (int s = 0; s < kSteps; s += 4) {
        std::snprintf(text, sizeof text, "%d", s + 1);
        fonts.fixed().small.draw(r, static_cast<float>(kLaneX + s * kColW + 4), static_cast<float>(kLaneY + kLaneH + 6), text, kDim);
    }

    Hint list[8];
    int count = 0;
    const auto hint = [&](const char* key, const char* does) { list[count].key = key, list[count].does = does, ++count; };
    if (aHeld_) {
        hint("STICK", "draw");
        hint("LEFT / RIGHT", "carry");
        hint("UP / DOWN", "value");
        hint("B", "as it was");
    } else if (bHeld_) {
        hint("HOLD B", "delete the lane");
    } else {
        hint("A", "back");
        hint("UP / DOWN", "value");
        hint("HOLD A", "draw");
        hint("B", "empty");
        if (n > 1) hint("L1 / R1", "bar");
        hint("Y", "dice");
        hint("HOLD B", "all"); // (after "B empty": the whole lane; 42 pixels over as "delete all" with L1 / R1 in)
    }
    hints(r, fonts, list, count);
}

} // namespace apotheca
