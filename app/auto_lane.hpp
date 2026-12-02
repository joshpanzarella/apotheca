#pragma once
// ONE AUTOMATION LANE, as the step editor sees it (app/auto_editor.hpp; owner, 2026-12-02: "an automation step
// editor, opened from the knob"). A LaneAddress names the lane: which store it is kept in, which lane of that store,
// and the cell (track, scene) being worked on. The editor asks ONLY the functions below, so a new kind of lane (the
// mixer's LEVEL and PAN, the master's effects, the buses' ECHO and SPACE) is plugged in by:
//   1. a new LaneStore value;
//   2. a case for it in each function in auto_lane.cpp (where it is kept, what it is called, where its knob is,
//      how a value reads, how a step is written and the lane emptied: through the Session, so undo and
//      Engine::send come with it);
//   3. the screen that shows the knob opening the editor with that address (AutoEditor::open).
// Nothing in the editor itself changes.
//
// A lane holds one value a step (0..1), kAutoNone where nothing is written (the knob's own value plays there), for
// every bar of the cell, 16 steps a bar (index = bar * 16 + step), the FILL kept in bar kFillSlot (fill_rule.hpp).

#include "project.hpp"

namespace apotheca {

class Session;

enum class LaneStore {
    None,      // no lane: the editor does not open
    TrackLane, // TrackData::automation: lanes 0..23 (8 macros, 3 slots x 4 settings, 2 sends, 2 MOD DEPTHs)
    // (appended here: the mixer, the master's effects, the buses)
};

struct LaneAddress {
    LaneStore store = LaneStore::None;
    int track = -1; // the cell's track (>= 0: anything below zero is not a track)
    int scene = 0;  // ...and its scene
    int lane = -1;  // which lane of the store
    bool operator==(const LaneAddress& o) const { return store == o.store && track == o.track && scene == o.scene && lane == o.lane; }
    bool operator!=(const LaneAddress& o) const { return !(*this == o); }
};

// The lane of a track's automation (TrackData::automation) in the cell `track`, `scene`.
inline LaneAddress trackLane(int track, int scene, int lane) {
    LaneAddress a;
    a.store = LaneStore::TrackLane;
    a.track = track;
    a.scene = scene;
    a.lane = lane;
    return a;
}

// Is it there to edit (the track exists and has the knob: a slot's setting needs an effect in the slot)?
bool laneThere(const Project& project, const LaneAddress& at);
// What it is called, as the knob's own label: "TONE", "FEEDBACK, FX 2", "ECHO SEND".
void laneName(const Project& project, const LaneAddress& at, char* out, int size);
// Where its knob is, 0..1: an empty step plays this.
float laneKnob(const Project& project, const LaneAddress& at);
// How many choices it clicks through (a filter's TYPE: 4), or 0 for an amount.
int laneChoices(const Project& project, const LaneAddress& at);
// How a value of it reads, as the knob reads it: "35%", "810 HZ", "1/8 DOT".
void laneValueText(const Project& project, const LaneAddress& at, float value, char* out, int size);
// The bars of the cell, in order, each a place in the store (0, 1, ... and kFillSlot for its FILL). Returns how many.
int laneBars(const Project& project, const LaneAddress& at, int* bars, int most);
// Steps in a bar that play (the scene's meter: a bar of 12 is 3/4). Steps after them are kept, never heard.
int laneMeter(const Project& project, const LaneAddress& at);
// The value written on one step (index = bar * 16 + step), or kAutoNone.
float laneStep(const Project& project, const LaneAddress& at, int index);
// The step playing in this cell just now (bar * 16 + step, the FILL's where it plays), or -1.
int lanePlaying(const Project& project, const LaneAddress& at);
// Write one step (below 0: empty it, back to the knob). Through the Session: undo, the engine, a frozen track refused.
void laneWrite(Session& session, const LaneAddress& at, int index, float value);
// Empty every step of the lane in this cell.
void laneClear(Session& session, const LaneAddress& at);

} // namespace apotheca
