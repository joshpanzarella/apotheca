#pragma once
// THE AUTOMATION STEP EDITOR (owner, 2026-12-02: "opened from the knob"). A tap of A on a knob that can be automated
// (INST: a synth's macro on MAIN; FX: a track effect's setting, a send, the master's and the buses' settings) opens a
// full-screen LANE for that knob; on SONG, Y with A held on a head opens its LEVEL's (or PAN's) lane. A track's lane
// is the cell being worked on (the track's current scene): every bar of the cell; a scene's lane (the master, the
// buses: auto-reach) is the scene's: every bar of the scene. One bar at a time, 16 steps a bar, each step's value a
// bar, an empty step a dim line at the knob's own value ("rests at the knob"). A tap of A again goes back where it
// was. docs/dev/notes-and-mods.md ("The automation step editor") has every key and why.
//
// The screen that shows the knob owns one, hands its buttons to it while it is open, and draws it instead of itself.
// The lane is named by an AutoLane and a scene (auto_lane.hpp, THE one way to name a lane): the editor asks only
// that file and the Session's lane calls, so a new kind of lane plugs in there.

#include <SDL.h>

#include "auto_lane.hpp"
#include "input.hpp"
#include "session.hpp"
#include "ui.hpp"

namespace apotheca {

struct Fonts;

class AutoEditor {
public:
    // A tap that opens it (on the knob) or goes back (in it): A down and up within this, nothing else pressed or
    // turned meanwhile. A longer press with nothing done is no tap: A held is "grab and turn" on every knob.
    static constexpr Uint32 kTapMs = 400;
    // The places it is drawn (the tests read them).
    static constexpr int kLaneX = 16, kColW = 38, kLaneW = kSteps * kColW; // 608: 16 to 624
    static constexpr int kLaneY = 132, kLaneH = 268;                      // the steps' bars, 132 to 400
    static constexpr int kMapY = 98, kMapH = 26, kMapBoxW = 72, kMapGap = 6; // every bar of the cell, small, above it
    static constexpr int kMapColW = 4;                                     // a step in a small bar
    static constexpr int kNameY = 34, kValueY = 64;
    static constexpr int kInset = 5; // a bar's room from its column's edges
    // The stick turning a value (as the FX screen's: a full turn in about a second), however far it is pushed.
    static constexpr float kTurnPerSecond = 0.9f;

    AutoEditor(Session& session, Project& project) : session_(session), project_(project) {}

    // Open it on a lane in a scene (false where the song has no such knob). `track` is the track the screen was on
    // (what X hears; below zero: nothing), `view` the tab it is drawn under, `owner` the screen (what X hears is that
    // screen's, so the App lets it go as it does the screen's own).
    bool open(const AutoLane& lane, int scene, int track, View view, const void* owner);
    void close();
    bool isOpen() const { return open_; }
    const AutoLane& lane() const { return lane_; }
    int scene() const { return scene_; }
    int track() const { return track_; } // the screen's track when it opened (the screens shut it when it changes)

    void onButton(const ButtonEvent& event, const Input& input);
    void update(const Input& input, Uint32 nowMs);
    void draw(SDL_Renderer* r, const Fonts& fonts) const;

    // Where the cursor is: its bar of the cell or the scene (a place in the store: 0.., or kFillSlot), its step, and both as the
    // lane's index (bar * 16 + step).
    int bar() const;
    int step() const { return step_; }
    int index() const { return bar() * kSteps + step_; }
    int barsShown() const;   // how many bars the cell has (its FILL too), or the scene
    int barAt() const { return barAt_; }
    bool drawing() const { return aHeld_; } // A held: the pen is down
    float deletePart() const { return deletePart_; }
    // What a step shows: its value, or the knob's where nothing is written.
    float shown(int index) const;
    void goTo(int barAt, int step); // (the tests and the stills)

    // THE PHONE'S SIDE PANEL (side_panel.hpp): a finger drawing on the bar shown, as A held and the stick draw here.
    // The stroke, however long, is ONE step of undo; each step it is given is written (the cursor goes with it), a
    // choice's step to the choice under the finger. Nothing written: no step.
    void strokeBegin();
    void strokeTo(int step, float value); // `step` 0..15 of the bar shown, `value` 0..1
    void strokeEnd();
    bool stroking() const { return stroking_; }

private:
    Session& session_;
    Project& project_;
    bool open_ = false;
    AutoLane lane_;
    int scene_ = 0, track_ = -1;
    View view_ = View::Device;
    const void* owner_ = nullptr;
    int barAt_ = 0, step_ = 0;

    // A: the pen. Down, it may be a tap (back) or the start of a pass; every step it writes until it is let go is one
    // step of undo.
    bool aHeld_ = false, aTap_ = false, penOn_ = false;
    Uint32 aDownAt_ = 0;
    float pen_ = 0.f;
    float before_[kAutoSteps]; // the lane as A found it: B with A held puts it back
    // B: a tap empties the step; held, the bar fills and the lane is emptied.
    bool bHeld_ = false, deleteTimed_ = false;
    Uint32 deleteSince_ = 0;
    float deletePart_ = 0.f;
    bool stepHeldOpen_ = false; // an undo step held open (A's pass or B's hold)
    bool stroking_ = false;     // the panel's finger is down on it

    Button repeating_ = Button::None;
    ui::Repeat repeat_;
    float stickX_ = 0.f, stickY_ = 0.f;
    bool stickWasX_ = false, stickWasY_ = false;
    bool stickWait_ = false; // pushed when it opened: it moves nothing until it is back in the middle
    Uint32 lastMs_ = 0;
    std::uint32_t dice_ = 0x2545f491u;

    bool there() const { return laneFits(project_, lane_); }
    float stepAt(int index) const { return laneStepIn(project_, lane_, scene_, index); }
    void clampCursor();
    void move(int by, bool pressed); // a step along the cell, across its bars; the ends stop
    void stepBar(int by);
    void write(int index, float value);
    void turnBy(int by);           // a D-pad push: a twentieth, landing on them, or the next choice
    void turnSmooth(float amount); // the stick
    void penDown();
    void penUp();
    void putBack(); // B with A held: the lane as A found it
    void roll();
    void hear();
    void holdStep();
    void letGoStep();
};

} // namespace apotheca
