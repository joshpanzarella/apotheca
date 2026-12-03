#pragma once
// The handheld's controls, and nothing else.
//
// The rest of the app only ever sees these buttons and the one stick, named the way
// they are printed on the Anbernic RG40XXV. The keyboard is a stand-in for
// testing on a desk: each key presses one handheld button, so the keyboard
// can do nothing the handheld cannot.

#include <SDL.h>

namespace apotheca {

enum class Button {
    Up, Down, Left, Right,   // D-pad
    A, B, X, Y,              // face buttons, by their printed letters
    L1, R1, L2, R2,          // shoulder buttons
    Start, Select, Menu,
    L3, R3,                  // pressing the stick in (either SDL name)
    Count,
    None = Count
};

// One of the four on the D-pad. (The stick is turned into these too.)
inline bool isDirection(Button b) { return b == Button::Up || b == Button::Down || b == Button::Left || b == Button::Right; }

struct ButtonEvent {
    Button button = Button::None;
    bool down = false;
    // When it came: the SDL event's own time (SDL_GetTicks's clock, stamped as SDL queued it; main.cpp
    // pumps every 4 ms, pass_wait.hpp), or 0 for one made up (a let-go for a gamepad gone, a test's).
    // TAP TEMPO times a tap by it (gesture audit G06): the pass's clock is up to a whole pass out.
    Uint32 ms = 0;
};
// When a press came: its own time, or the pass's clock `passMs` for one that has none.
inline Uint32 whenPressed(const ButtonEvent& event, Uint32 passMs) { return event.ms ? event.ms : passMs; }

class Input {
public:
    // Feed every SDL event through here. Returns true and fills `out` when
    // the event was a handheld button going down or up.
    bool handle(const SDL_Event& event, ButtonEvent& out);
    // One event reports one button; a hat that moved two at once (a diagonal let go, or one way
    // straight to another) has the rest waiting here. Asked after every event until false (review
    // 2026-11-23: RIGHT stayed held after UP + RIGHT to the middle, and UP to RIGHT lost the RIGHT).
    bool pending(ButtonEvent& out);
    // Every button let go, the stick at rest: for a gamepad gone or come back, whose let-gos were
    // never sent. Each button that was held is in `out`, to hand on as any let-go.
    void letGoOfAll(ButtonEvent* out, int& count);

    // Use controls learned from this device (controls.hpp) in place of
    // SDL's own idea of a gamepad. The keyboard stand-ins still work. (A map
    // may name SDL's gamepad buttons itself, by position: the phone's.)
    void useMap(const struct ControlMap* map) { map_ = map; }

    // A key pressed or let go from the phone's panel (its PLAY button is START: side_panel.hpp): held as the controller's
    // would be, so a screen that asks what is held sees it. True and `out` filled when it changed (already held by the
    // controller: nothing).
    bool touchKey(Button button, bool down, ButtonEvent& out) {
        eventMs_ = 0; // (made up: the pass's clock times it)
        return set(button, down, out);
    }

    bool held(Button button) const { return held_[static_cast<int>(button)]; }
    bool anyHeld() const {
        for (bool down : held_)
            if (down) return true;
        return false;
    }
    // Does this device have the button at all? (MENU is kept by some firmwares, and then it was left out of the setup.)
    bool has(Button button) const;

    // THE stick. The RG40XXV has one. Each axis is -1..1 with a dead zone
    // already taken out; up and left are negative. Firmwares differ on
    // whether they report it as SDL's left or right stick, so both are read
    // and whichever is pushed further counts.
    float stickX() const { return shaped(further(axes_[0], axes_[2])); }
    float stickY() const { return shaped(further(axes_[1], axes_[3])); }

private:
    bool set(Button button, bool down, ButtonEvent& out);
    static float shaped(float v);
    static float further(float a, float b) { return (a < 0 ? -a : a) >= (b < 0 ? -b : b) ? a : b; }

    bool handleMapped(const SDL_Event& event, ButtonEvent& out);
    bool mappedAxis(int kind, int axis, int value, ButtonEvent& out); // (kind: RawControl::JoyAxis or PadAxis)
    const struct ControlMap* map_ = nullptr;
    Uint32 eventMs_ = 0; // the time of the event read last: what it moved (and pending()'s rest of a hat) came then
    int hat_[8] = {};
    bool held_[static_cast<int>(Button::Count)] = {};
    float axes_[4] = {};
};

// What is printed on the handheld for a button, for hints on screen.
const char* buttonName(Button button);
// The same as the screen writes it: SELECT is "SEL" there, everywhere (the
// owner's, 2026-11-12). buttonName is also the word in controls.txt, which
// does not change.
const char* buttonLabel(Button button);

} // namespace apotheca
