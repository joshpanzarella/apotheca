#pragma once
// THE SIDE PANEL (the iPhone's layout B, docs/plans/iphone-plan.md section 2; docs/dev/ios.md "The look"):
// beside the 640 x 480 screen, in the width the phone has to spare. It shows what is otherwise a tab
// away: LEVELS (each track's mixer level and what it sounds now, the track up lit), a SCOPE of the
// track up, and the SONG's map (scenes down, tracks across, as SONG draws them; the cell playing
// marked). It draws at the same scale as the screen, in the theme's ten colours and the app's font.
//
// It moves by itself (the meters, the scope, the cell playing): `readouts` gives what it draws that
// can move with no button, and the redraw compares it each pass (redraw.hpp, kStirPanel).

#include <SDL.h>

#include <vector>

#include "faceplate.hpp"
#include "motion.hpp"
#include "phone_layout.hpp"
#include "touch_gesture.hpp"
#include "ui.hpp"

namespace apotheca {

class App;
class AutoEditor;
class Session;

class SidePanel {
public:
    // Where its parts are, in its own logical pixels (0, 0 its top left), for a panel `w` x `h` with
    // `tracks` tracks. Pure arithmetic: the tests read it.
    static constexpr int kInset = 8;         // from its edges
    static constexpr int kHeadH = 20;        // a part's heading
    static constexpr int kFaderRowH = 56;    // a row of level cells: each cell 53 tall, 132 real pixels: Apple's 44 points for a finger
    static constexpr int kFadersPerRow = 4;  // ...four to a row (68 wide: 57 points, room for a name); three rows hold twelve
    static constexpr int kScopeH = 64;
    static constexpr int kSceneNumberW = 18; // the scenes' numbers, left of the map
    static constexpr int kGap = 8;           // between the parts
    struct Layout {
        SDL_Rect levelsHead, levels, scopeHead, scope, songHead, song;
        int faderRows = 1, faderCols = 1;
        SDL_Rect fader[kNumTracks]; // each track's cell (the first `tracks`; the rest empty)
        int sceneRows = 1;          // how many scenes the map has room for
        int cellW = 1, cellH = 1;   // a cell of the map, its gap of 1 included
    };
    static Layout layout(int w, int h, int tracks);
    // The scenes the map shows: from `first`, `rows` of them, so the scene up (and while playing, the one
    // playing) is in sight. `count` is the song's scenes.
    static int firstScene(int sceneUp, int playing, int count, int rows);
    // A meter's height for a peak (0..1 of full scale): -48 dB to 0 dB from the bottom to the top.
    static constexpr float kMeterFloorDb = -48.f;
    static float meterPart(float peak);
    // The meters fall back this many dB a second, so a hit is seen (the peak is one block of sound).
    static constexpr float kFallDbPerSecond = 36.f;
    // A meter `seconds` after it stood at `shownDb`, the block just made peaking at `peak` (0..1).
    static float nextDb(float shownDb, float peak, float seconds);

    // ---- the parts dressed as hardware (batch H4, docs/plans/iphone-hardware-look.md 1.1) -------------------------
    // A level cell: its name on label tape, a fader's slot and cap, and a meter of kLenses lenses under it (brass, the
    // last one `stop`). In its own logical pixels from the cell's top left.
    static constexpr int kLenses = 12;
    static constexpr int kLensSteps = 8; // a lens lights in this many steps (so the redraw sees each one: readouts)
    struct CellParts {
        float tapeX, tapeY, tapeW, tapeH; // the label tape
        float slotX, slotW, slotY;        // the fader's slot: its left end, its length, its middle
        float capW, capH;                 // the cap
        float lensY, lensR, lensGap;      // the lenses: their middle's row, their radius, middle to middle
    };
    static CellParts cellParts(const SDL_Rect& cell);
    // How much of a meter is lit, in lenses (0..kLenses, in kLensSteps steps a lens), for a part 0..1 of its scale.
    static float lensesLit(float part);
    // How bright lens `i` is (0..1) with `lit` lenses lit.
    static float lensLight(float lit, int i);

    SidePanel() {
        for (float& db : shownDb_) db = kMeterFloorDb;
    }
    // Once a pass, before the redraw asks: reads the meters (the engine's peaks: no lock).
    void update(const Session& session, Uint32 nowMs);
    // Drawn at the place set (draw_scale.hpp), `w` x `h` logical. `printed`: on the phone's faceplate (faceplate.hpp),
    // which carries the background and the fixed words (drawLegends), so they are left out here.
    void draw(SDL_Renderer* r, const Fonts& fonts, const App& app, int w, int h, bool printed = false) const;
    // The words that never change (LEVELS, SCOPE, SONG; LANE while a lane is open) and the rules under them, in the
    // faceplate's printed colour (legendColour): drawn into the faceplate once (faceplate.hpp), at the place set.
    static void drawLegends(SDL_Renderer* r, const Fonts& fonts, const App& app, int w, int h);
    // Where they are, as a number (the faceplate is baked again when it changes): the rows of level cells, or -1
    // while a lane is open.
    static int legendKey(const App& app, int w, int h);
    static SDL_Color legendColour(); // printed cream: text toward brass
    // What it draws that moves with no button: each meter's height in its pixels, then the scope's
    // pixels (redraw.hpp compares them to the last picture's).
    void readouts(const Session& session, int w, int h, std::vector<float>& out) const;
    // What moves by itself as a part does (motion.hpp): each LEVEL's cap where its motor has it, in its pixels (none
    // while a lane is open: the levels are not drawn). The redraw compares them (kStirMotion).
    void motionReadouts(const App& app, int w, int h, std::vector<float>& out) const;
    // Where a track's LEVEL is drawn, 0..1 of its bar: the motor's place (a button, undo or automation moved it: it
    // travels), or the finger's (a finger holds it: it goes where the finger takes it).
    float levelShown(const Session& session, int track) const;

    // ---- touch (owner, 2026-12-02: the panel is new, so it has no handheld habits to keep; the screen stays the
    // buttons'). A finger, or the desk's mouse, in REAL canvas pixels; one at a time.
    //  - LEVELS: a track's cell dragged sideways sets its LEVEL (the mixer's own: the FX MIX line and the mixer card
    //    agree), kLogicalPerDb a dB from where the cap was (it never jumps to the finger), wherever the finger goes once
    //    down, holding at 0 DB for gesture::kFaderDetentHold more; one step of undo a drag; WRITE on and the song
    //    playing, it is written into the LEVEL lane as the mixer card's turn is. A double tap: 0 DB. The rules are
    //    touch_gesture.hpp's FaderGesture; what it cues is felt (platform::feel).
    //  - An automation lane open on the screen (a tap of A on a knob): the panel shows it large and a finger draws
    //    the bar shown, every step it crosses (AutoEditor::strokeTo); one step of undo a stroke.
    enum class Touch { Down, Move, Up };
    bool touch(Touch what, float realX, float realY, App& app, const CanvasFrame& frame, Uint32 nowMs);
    // SDL's events: a finger (its 0..1 place on the canvas) or the mouse's left button (canvas pixels: SDL's logical
    // size). The mouse SDL makes from a finger is passed over (it would be the same touch twice). True: the panel took it.
    bool handle(const SDL_Event& event, App& app, const CanvasFrame& frame, Uint32 nowMs);
    int dragging() const { return fader_.id(); } // the track whose LEVEL a finger holds (-1: none)
    static constexpr float kLogicalPerDb = 5.f;  // 46 dB across 230 logical: 575 real pixels, 3.2 cm on a 16 Pro
    // The lane, when one is open: its heading, the bar's sixteen steps (the finger's room), and a line under them.
    struct LaneLayout {
        SDL_Rect head, steps, foot;
        int colW = 1;
    };
    static LaneLayout laneLayout(int w, int h);
    // Which step and value a logical point is on the lane (false: outside its room); held to the room's edges
    // when `hold` (a stroke that wanders out keeps drawing at the edge).
    static bool laneAt(const LaneLayout& l, float x, float y, bool hold, int* step, float* value);

private:
    gesture::FaderGesture fader_; // a finger on a LEVEL
    gesture::FeelPacer pacer_;
    void feelAll(const gesture::Cues& cues, Uint32 nowMs);
    bool stroke_ = false;
    int lastStep_ = -1;
    float lastValue_ = 0.f;
    bool fingerDown_ = false, mouseDown_ = false;
    SDL_FingerID finger_ = 0;
    void drawLane(SDL_Renderer* r, const Fonts& fonts, const App& app, const AutoEditor& lane, int w, int h, bool printed) const;

    float shownDb_[kNumTracks] = {}; // each meter as it stands, dB (kMeterFloorDb: silent)
    motion::Motor level_[kNumTracks]; // each LEVEL's cap
    motion::Ease lift_[kNumTracks];   // ...lifted while a finger holds it (its shadow grows)
    bool started_ = false;
    Uint32 lastMs_ = 0;
    float meterLit(int track) const; // lensesLit for the meter as it stands
    void drawCell(SDL_Renderer* r, const Fonts& fonts, const App& app, int t, const SDL_Rect& c) const;
    void drawScope(SDL_Renderer* r, const SDL_Rect& s, const float* samples, int count) const;
};

// A whole frame on the canvas: the app's screen at the frame's place and, where the frame has one,
// the side panel beside it (the canvas cleared to the theme's background first). On the handheld's
// frame it is app.draw and nothing else. `screen`: draws the screen (app.draw, or the controls setup).
void drawPanelPart(SDL_Renderer* r, const Fonts& fonts, const App& app, const CanvasFrame& frame, const SidePanel& panel, bool printed = false);
void clearCanvas(SDL_Renderer* r, const CanvasFrame& frame);

template <class DrawScreen>
void drawFrame(SDL_Renderer* r, const Fonts& fonts, const App& app, const CanvasFrame& frame, const SidePanel& panel, DrawScreen screen) {
    if (!frame.panel && frame.scale == 1.f && frame.screenX == 0 && frame.screenY == 0) {
        screen();
        return;
    }
    // The phone's faceplate (faceplate.hpp: only with a panel, above scale 1), or the theme's background.
    const bool plate = gFaceplate && gFaceplate->draw(frame, fonts, app);
    if (!plate) clearCanvas(r, frame);
    scaled::gPlace = frame.screenPlace();
    screen();
    drawPanelPart(r, fonts, app, frame, panel, plate);
    scaled::gPlace = scaled::Place();
}

} // namespace apotheca

