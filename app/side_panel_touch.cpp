// The side panel's touch (side_panel.hpp): its LEVELS dragged, and an open automation lane drawn by a finger.
// And the lane as the panel draws it.

#include "side_panel.hpp"

#include <cmath>
#include <cstdio>

#include "app.hpp"
#include "auto_editor.hpp"
#include "auto_lane.hpp"
#include "draw_scale.hpp"
#include "platform.hpp"
#include "session.hpp"

namespace apotheca {
using namespace ui;

SidePanel::LaneLayout SidePanel::laneLayout(int w, int h) {
    LaneLayout l;
    const int innerW = w - 2 * kInset;
    l.head = {kInset, kInset, innerW, kHeadH};
    l.colW = innerW / kSteps;
    const int stepsW = l.colW * kSteps;
    const int top = kInset + kHeadH + 22; // under the heading: the bars' map line
    const int footH = 30;
    const int bottom = h - kInset - kStripH - kGap; // (the controls' strip stays under it)
    l.steps = {kInset + (innerW - stepsW) / 2, top, stepsW, bottom - footH - top};
    l.foot = {kInset, l.steps.y + l.steps.h + 6, innerW, footH - 6};
    return l;
}

bool SidePanel::laneAt(const LaneLayout& l, float x, float y, bool hold, int* step, float* value) {
    const SDL_Rect& s = l.steps;
    const bool in = x >= s.x && x < s.x + s.w && y >= s.y && y < s.y + s.h;
    if (!in && !hold) return false;
    int at = static_cast<int>(std::floor((x - static_cast<float>(s.x)) / static_cast<float>(l.colW)));
    *step = at < 0 ? 0 : (at >= kSteps ? kSteps - 1 : at);
    const float v = 1.f - (y - static_cast<float>(s.y)) / static_cast<float>(s.h); // the top is full, the foot nothing
    *value = v < 0.f ? 0.f : (v > 1.f ? 1.f : v);
    return true;
}

// The lane, large: its name and the bar shown in the heading, the cell's bars as a row of marks (the one shown lit),
// the bar's sixteen steps as columns (a written step a bar to its value in purple, as the screen draws it (brass while a finger draws); an empty one a dim
// line at the knob's value, "rests at the knob"), the cursor's step outlined, the step playing marked in purple, and
// the value under the cursor in words at the foot.
void SidePanel::drawLane(SDL_Renderer* r, const Fonts& fonts, const App& app, const AutoEditor& lane, int w, int h, bool printed) const {
    const Project& project = app.session().project;
    const LaneLayout l = laneLayout(w, h);
    if (!printed) fill(r, 0, 0, w, h, kBg); // (on the faceplate: the leather shows)
    char name[48];
    laneName(project, lane.lane(), name, sizeof name);
    const Font& small = fonts.small;
    const float ty = l.head.y + (l.head.h - small.capHeight()) / 2.f - 2.f;
    if (!printed) small.draw(r, l.head.x, ty, "LANE", kDim); // (on the faceplate it is printed)
    const float room = l.head.w - small.width("LANE") - 12.f;
    const Font& nf = fonts.within(&Fonts::small, name, room);
    nf.drawRight(r, l.head.x + l.head.w, ty, cutToRoom(name, nf, room).c_str(), kPurple);
    if (!printed) fill(r, l.head.x, l.head.y + l.head.h - 3, l.head.w, 1, kLine);
    // The cell's bars: a mark each, the one shown lit.
    const int bars = lane.barsShown() < 1 ? 1 : lane.barsShown();
    char barWords[24];
    std::snprintf(barWords, sizeof barWords, "BAR %d OF %d", lane.barAt() + 1, bars);
    const float by = l.head.y + l.head.h + 4.f;
    fonts.fixed().small.draw(r, l.head.x, by, barWords, kDim);
    const int markW = 14, markX0 = l.head.x + l.head.w - bars * (markW + 3);
    for (int b = 0; b < bars; ++b) fill(r, markX0 + b * (markW + 3), static_cast<int>(by) + 2, markW, 6, b == lane.barAt() ? kTeal : kLine);
    // The steps.
    const SDL_Rect& s = l.steps;
    box(r, s.x - 2, s.y - 2, s.w + 4, s.h + 4, kPanel, kLine);
    const float knob = laneKnob(project, lane.lane());
    const int bar = lane.bar();
    const int playing = project.playing && project.playScene == lane.scene() && lane.track() >= 0 && project.cellBarPlaying(lane.track()) == bar ? project.playStep : -1;
    for (int k = 0; k < kSteps; ++k) {
        const int x = s.x + k * l.colW;
        if (k % 4 == 0 && k > 0) fill(r, x, s.y, 1, s.h, kLine); // the beats
        const float v = laneStepIn(project, lane.lane(), lane.scene(), bar * kSteps + k);
        if (v >= 0.f) {
            const int hgt = static_cast<int>(std::lround(v * static_cast<float>(s.h - 4)));
            if (hgt > 0) fill(r, x + 2, s.y + s.h - 2 - hgt, l.colW - 4, hgt, lane.stroking() ? kBrass : kPurple); // (automation: purple, as the screen draws it)
            fill(r, x + 2, s.y + s.h - 2 - (hgt > 1 ? hgt : 1), l.colW - 4, 1, kText); // its top edge
        } else {
            const int at = s.y + s.h - 2 - static_cast<int>(std::lround(knob * static_cast<float>(s.h - 4)));
            fill(r, x + 3, at, l.colW - 6, 1, kDim);
        }
        if (k == playing) fill(r, x + 1, s.y + s.h - 4, l.colW - 2, 3, kPurple);
    }
    outline(r, s.x + lane.step() * l.colW, s.y, l.colW, s.h, lane.stroking() ? kBrass : kTeal, 2);
    // The value under the cursor.
    char value[40];
    laneValueText(project, lane.lane(), lane.shown(bar * kSteps + lane.step()), value, sizeof value);
    char words[64];
    std::snprintf(words, sizeof words, "STEP %d  %s", lane.step() + 1, value);
    const Font& vf = fonts.within(&Fonts::medium, words, static_cast<float>(l.foot.w));
    vf.draw(r, l.foot.x, l.foot.y + (l.foot.h - vf.capHeight()) / 2.f, cutToRoom(words, vf, static_cast<float>(l.foot.w)).c_str(), kText);
}

bool SidePanel::takeKey(bool* down) {
    if (keyCount_ == 0) return false;
    *down = keys_[0];
    for (int i = 1; i < keyCount_; ++i) keys_[i - 1] = keys_[i];
    --keyCount_;
    return true;
}

// A switch thrown by the finger: what its keys do, by their own path. Refused (WRITE in a panic, a mute on a track
// with nothing on it), or already so (a key threw it since the last pass): nothing; the next pass's update puts the
// switch back to how things are (it adopts them before the lever is drawn).
void SidePanel::switchThrown(App& app, bool on) {
    Session& session = app.session();
    if (switchFor_ == kSwitchWrite) {
        if (on != session.writing()) app.toggleWrite();
        return;
    }
    const int t = switchFor_;
    if (t < 0 || t >= session.project.trackCount()) return;
    session.setMuted(t, !on); // (up: it sounds)
}

void SidePanel::feelAll(const gesture::Cues& cues, Uint32 nowMs) {
    for (int i = 0; i < cues.count; ++i)
        if (pacer_.allow(cues.list[i], nowMs)) platform::feel(static_cast<platform::Feel>(cues.list[i]));
}

bool SidePanel::touch(Touch what, float realX, float realY, App& app, const CanvasFrame& frame, Uint32 nowMs) {
    if (!frame.panel) return false;
    const scaled::Place place = frame.panelPlace();
    const float x = scaled::logicalX(place, realX), y = scaled::logicalY(place, realY);
    Session& session = app.session();
    AutoEditor* lane = app.openLane();
    if (what == Touch::Down) {
        if (x < 0.f || y < 0.f || x >= static_cast<float>(frame.panelW) || y >= static_cast<float>(frame.panelH)) return false; // the screen: buttons only
        platform::feelSoon(); // (the phone: the first click not late)
        const int tracks = session.project.trackCount();
        const Layout l = layout(frame.panelW, frame.panelH, tracks);
        const auto in = [&](const SDL_Rect& c) { return x >= c.x && x < c.x + c.w && y >= c.y && y < c.y + c.h; };
        // The controls' strip, whether a lane is open or not.
        if (in(l.play)) {
            const gesture::ButtonGesture::Result r = play_.press();
            if (r.pressed) key(true);
            feelAll(r.cues, nowMs);
            return true;
        }
        if (in(l.write)) {
            switchFor_ = kSwitchWrite;
            feelAll(switch_.down(x, y, nowMs, session.writing()).cues, nowMs);
            return true;
        }
        if (in(l.source)) {
            selector_.stops = kSources;
            selecting_ = true;
            gesture::Cues grab;
            grab.add(gesture::Cue::Grab);
            feelAll(grab, nowMs);
            selector_.down(y, source_);
            return true;
        }
        if (lane) {
            int step;
            float value;
            if (!laneAt(laneLayout(frame.panelW, frame.panelH), x, y, false, &step, &value)) return true;
            stroke_ = true;
            lane->strokeBegin();
            lane->strokeTo(step, value);
            lastStep_ = step, lastValue_ = value;
            gesture::Cues tick;
            tick.add(gesture::Cue::Grab); // a tick as a stroke starts; none a step (too many)
            feelAll(tick, nowMs);
            return true;
        }
        for (int t = 0; t < tracks; ++t) {
            if (in(l.mute[t])) { // the foot: its mute switch
                switchFor_ = t;
                feelAll(switch_.down(x, y, nowMs, !session.project.tracks[t].muted).cues, nowMs);
                return true;
            }
            if (!in(l.fader[t])) continue;
            fader_.perStep = kLogicalPerDb, fader_.least = kMixLeastDb, fader_.most = kMixMostDb, fader_.usual = 0;
            feelAll(fader_.down(t, x, y, nowMs, session.mixDb(t)).cues, nowMs);
            session.beginHeldUndoStep(); // the drag, however long, is one step of undo
            return true;
        }
        return true; // the panel's, with nothing under it
    }
    if (play_.down()) { // held while the finger is; let go, START is let go
        if (what == Touch::Up) {
            const gesture::ButtonGesture::Result r = play_.release();
            if (r.released) key(false);
            feelAll(r.cues, nowMs);
        }
        return true;
    }
    if (switchFor_ >= 0) {
        const gesture::SwitchGesture::Result r = what == Touch::Up ? switch_.up(x, y, nowMs) : switch_.move(x, y, nowMs);
        if (r.changed) switchThrown(app, r.on);
        feelAll(r.cues, nowMs);
        if (what == Touch::Up) switchFor_ = -1;
        return true;
    }
    if (selecting_) {
        const gesture::SelectorGesture::Result r = what == Touch::Up ? selector_.up(y, source_) : selector_.move(y, source_);
        if (r.changed) source_ = r.at;
        feelAll(r.cues, nowMs);
        if (what == Touch::Up) selecting_ = false;
        return true;
    }
    if (stroke_) {
        int step;
        float value;
        if (!lane || !lane->stroking()) { // the lane went (a button on the screen): the stroke with it
            stroke_ = false;
            return true;
        }
        laneAt(laneLayout(frame.panelW, frame.panelH), x, y, true, &step, &value);
        // Every step between the last one and this one, so a quick stroke leaves no gaps: the values in a line.
        const int from = lastStep_ < 0 ? step : lastStep_, by = step >= from ? 1 : -1;
        for (int k = from; k != step + by; k += by) {
            const float part = step == from ? 1.f : static_cast<float>(k - from) / static_cast<float>(step - from);
            if (k != from || step == from) lane->strokeTo(k, lastValue_ + (value - lastValue_) * part);
        }
        lastStep_ = step, lastValue_ = value;
        if (what == Touch::Up) lane->strokeEnd(), stroke_ = false, lastStep_ = -1;
        return true;
    }
    if (!fader_.held()) return false;
    const int t = fader_.id();
    if (t >= session.project.trackCount()) { // the track went from under the finger
        fader_.cancel();
        session.endHeldUndoStep();
        return true;
    }
    const gesture::FaderGesture::Result r = what == Touch::Up ? fader_.up(x, y, session.mixDb(t)) : fader_.move(x, y, session.mixDb(t));
    if (r.changed) {
        const int pan = session.mixPan(t);
        session.recordMix(t, true, r.value, pan); // WRITE on and the song playing: into the LEVEL lane, as the mixer card
        session.setMix(t, r.value, pan);
    }
    feelAll(r.cues, nowMs);
    if (what == Touch::Up) session.endHeldUndoStep();
    return true;
}

bool SidePanel::handle(const SDL_Event& event, App& app, const CanvasFrame& frame, Uint32 nowMs) {
    if (!frame.panel) return false;
    switch (event.type) {
    case SDL_FINGERDOWN:
        if (fingerDown_ || mouseDown_) return false; // one at a time
        if (!touch(Touch::Down, event.tfinger.x * frame.canvasW, event.tfinger.y * frame.canvasH, app, frame, nowMs)) return false;
        fingerDown_ = true, finger_ = event.tfinger.fingerId;
        return true;
    case SDL_FINGERMOTION:
    case SDL_FINGERUP:
        if (!fingerDown_ || event.tfinger.fingerId != finger_) return false;
        if (event.type == SDL_FINGERUP) fingerDown_ = false;
        return touch(event.type == SDL_FINGERUP ? Touch::Up : Touch::Move, event.tfinger.x * frame.canvasW, event.tfinger.y * frame.canvasH, app, frame, nowMs);
    case SDL_MOUSEBUTTONDOWN:
        if (event.button.which == SDL_TOUCH_MOUSEID || event.button.button != SDL_BUTTON_LEFT || fingerDown_ || mouseDown_) return false;
        if (!touch(Touch::Down, static_cast<float>(event.button.x), static_cast<float>(event.button.y), app, frame, nowMs)) return false;
        mouseDown_ = true;
        return true;
    case SDL_MOUSEMOTION:
        if (event.motion.which == SDL_TOUCH_MOUSEID || !mouseDown_) return false;
        return touch(Touch::Move, static_cast<float>(event.motion.x), static_cast<float>(event.motion.y), app, frame, nowMs);
    case SDL_MOUSEBUTTONUP:
        if (event.button.which == SDL_TOUCH_MOUSEID || event.button.button != SDL_BUTTON_LEFT || !mouseDown_) return false;
        mouseDown_ = false;
        return touch(Touch::Up, static_cast<float>(event.button.x), static_cast<float>(event.button.y), app, frame, nowMs);
    default:
        return false;
    }
}

} // namespace apotheca
