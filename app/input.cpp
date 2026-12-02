#include "input.hpp"

#include "controls.hpp"

namespace apotheca {

namespace {

// SDL names gamepad buttons by POSITION, using the Xbox layout: its "A" is the
// bottom button. Anbernic prints the Nintendo layout: A is on the right, B at
// the bottom, X on top, Y on the left. So the letters swap here, once.
Button fromPad(Uint8 b) {
    switch (b) {
    case SDL_CONTROLLER_BUTTON_DPAD_UP: return Button::Up;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return Button::Down;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return Button::Left;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return Button::Right;
    case SDL_CONTROLLER_BUTTON_B: return Button::A; // right
    case SDL_CONTROLLER_BUTTON_A: return Button::B; // bottom
    case SDL_CONTROLLER_BUTTON_Y: return Button::X; // top
    case SDL_CONTROLLER_BUTTON_X: return Button::Y; // left
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return Button::L1;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return Button::R1;
    case SDL_CONTROLLER_BUTTON_START: return Button::Start;
    case SDL_CONTROLLER_BUTTON_BACK: return Button::Select;
    case SDL_CONTROLLER_BUTTON_GUIDE: return Button::Menu;
    case SDL_CONTROLLER_BUTTON_LEFTSTICK: return Button::L3;
    case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return Button::R3;
    default: return Button::None;
    }
}

// Keyboard stand-ins, for testing without the handheld.
Button fromKey(SDL_Keycode k) {
    switch (k) {
    case SDLK_UP: return Button::Up;
    case SDLK_DOWN: return Button::Down;
    case SDLK_LEFT: return Button::Left;
    case SDLK_RIGHT: return Button::Right;
    case SDLK_x: return Button::A;
    case SDLK_z: return Button::B;
    case SDLK_s: return Button::X;
    case SDLK_a: return Button::Y;
    case SDLK_q: return Button::L1;
    case SDLK_w: return Button::R1;
    case SDLK_1: return Button::L2;
    case SDLK_2: return Button::R2;
    case SDLK_3: return Button::L3; // (the stick pressed in: on the desk, 3)
    case SDLK_RETURN: return Button::Start;
    case SDLK_BACKSPACE: return Button::Select;
    case SDLK_TAB: return Button::Menu;
    default: return Button::None;
    }
}

// The stick on I J K L. Returns the axis index (0 = x, 1 = y) or -1.
int stickKey(SDL_Keycode k, float& direction) {
    switch (k) {
    case SDLK_j: direction = -1.f; return 0;
    case SDLK_l: direction = 1.f; return 0;
    case SDLK_i: direction = -1.f; return 1;
    case SDLK_k: direction = 1.f; return 1;
    default: return -1;
    }
}

} // namespace

bool Input::set(Button button, bool down, ButtonEvent& out) {
    if (button == Button::None) return false;
    bool& state = held_[static_cast<int>(button)];
    if (state == down) return false;
    state = down;
    out.button = button;
    out.down = down;
    out.ms = eventMs_;
    return true;
}

float Input::shaped(float v) {
    const float dead = 0.2f;
    if (v > dead) return (v - dead) / (1.f - dead);
    if (v < -dead) return (v + dead) / (1.f - dead);
    return 0.f;
}

// With learned controls: whatever the device sends is looked up in the map.
// One event can only report one button changing, so the screens get the
// first that changed; a hat moving from one direction straight to another
// lets go of the old one first and presses the new one on the next event.
bool Input::handleMapped(const SDL_Event& e, ButtonEvent& out) {
    const ControlMap& m = *map_;
    const int count = static_cast<int>(Button::Count);
    if (e.type == SDL_JOYBUTTONDOWN || e.type == SDL_JOYBUTTONUP) {
        for (int i = 0; i < count; ++i)
            if (m.button[i].kind == RawControl::JoyButton && m.button[i].index == e.jbutton.button)
                return set(static_cast<Button>(i), e.type == SDL_JOYBUTTONDOWN, out);
        return false;
    }
    if (e.type == SDL_JOYHATMOTION) {
        if (e.jhat.hat < 8) hat_[e.jhat.hat] = e.jhat.value;
        bool changed = false;
        for (int i = 0; i < count && !changed; ++i)
            if (m.button[i].kind == RawControl::JoyHat && m.button[i].index == e.jhat.hat && !(e.jhat.value & m.button[i].value))
                changed = set(static_cast<Button>(i), false, out); // let go first
        for (int i = 0; i < count && !changed; ++i)
            if (m.button[i].kind == RawControl::JoyHat && m.button[i].index == e.jhat.hat && (e.jhat.value & m.button[i].value))
                changed = set(static_cast<Button>(i), true, out);
        return changed;
    }
    if (e.type == SDL_JOYAXISMOTION) return mappedAxis(RawControl::JoyAxis, e.jaxis.axis, e.jaxis.value, out);
    // SDL's gamepad reading, by position (the phone's controller: ControlMap::byPosition).
    if (e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_CONTROLLERBUTTONUP) {
        for (int i = 0; i < count; ++i)
            if (m.button[i].kind == RawControl::PadButton && m.button[i].index == e.cbutton.button)
                return set(static_cast<Button>(i), e.type == SDL_CONTROLLERBUTTONDOWN, out);
        return false;
    }
    if (e.type == SDL_CONTROLLERAXISMOTION) return mappedAxis(RawControl::PadAxis, e.caxis.axis, e.caxis.value, out);
    if (e.type == SDL_KEYDOWN || e.type == SDL_KEYUP) {
        if (e.key.repeat) return false;
        for (int i = 0; i < count; ++i)
            if (m.button[i].kind == RawControl::Key && m.button[i].index == static_cast<int>(e.key.keysym.sym))
                return set(static_cast<Button>(i), e.type == SDL_KEYDOWN, out);
    }
    return false;
}

// An axis moved, a joystick's (JoyAxis) or a gamepad's (PadAxis): the stick, or an axis that is a button (a trigger,
// or a D-pad that reports as two axes).
bool Input::mappedAxis(int kind, int axis, int value, ButtonEvent& out) {
    const ControlMap& m = *map_;
    if (m.stickRight.kind == kind && m.stickRight.index == axis) axes_[0] = static_cast<float>(value - m.stickRight.rest) / 32767.f * static_cast<float>(m.stickRight.value);
    if (m.stickDown.kind == kind && m.stickDown.index == axis) axes_[1] = static_cast<float>(value - m.stickDown.rest) / 32767.f * static_cast<float>(m.stickDown.value);
    bool changed = false;
    for (int i = 0; i < static_cast<int>(Button::Count) && !changed; ++i) {
        const RawControl& c = m.button[i];
        if (c.kind != kind || c.index != axis) continue;
        const int moved = (value - c.rest) * c.value;
        const Button b = static_cast<Button>(i);
        changed = set(b, held(b) ? moved > 9000 : moved > 16000, out); // two thresholds, so a half press cannot chatter
    }
    return changed;
}

bool Input::pending(ButtonEvent& out) {
    if (!map_) return false;
    const ControlMap& m = *map_;
    const int count = static_cast<int>(Button::Count);
    for (int pass = 0; pass < 2; ++pass) // let go first, then press, as one event does
        for (int i = 0; i < count; ++i) {
            const RawControl& c = m.button[i];
            if (c.kind != RawControl::JoyHat || c.index < 0 || c.index >= 8) continue;
            const bool want = (hat_[c.index] & c.value) != 0;
            if (want == (pass == 1) && held(static_cast<Button>(i)) != want && set(static_cast<Button>(i), want, out)) return true;
        }
    return false;
}

void Input::letGoOfAll(ButtonEvent* out, int& count) {
    count = 0;
    for (int i = 0; i < static_cast<int>(Button::Count); ++i)
        if (held_[i]) {
            held_[i] = false;
            out[count].button = static_cast<Button>(i);
            out[count].down = false;
            out[count].ms = 0; // (made up: no event of the device's says when)
            ++count;
        }
    for (int& h : hat_) h = 0;
    for (float& a : axes_) a = 0.f;
}

bool Input::handle(const SDL_Event& event, ButtonEvent& out) {
    eventMs_ = event.common.timestamp;
    if (map_) {
        if (handleMapped(event, out)) return true;
        // Nothing learned for it. SDL's own gamepad reading is ignored now
        // (it would press things twice); the keyboard stand-ins still work.
        if (event.type != SDL_KEYDOWN && event.type != SDL_KEYUP) return false;
    }
    switch (event.type) {
    case SDL_CONTROLLERBUTTONDOWN:
    case SDL_CONTROLLERBUTTONUP:
        return set(fromPad(event.cbutton.button), event.type == SDL_CONTROLLERBUTTONDOWN, out);

    case SDL_CONTROLLERAXISMOTION: {
        const float v = event.caxis.value / 32767.f;
        switch (event.caxis.axis) {
        case SDL_CONTROLLER_AXIS_LEFTX: axes_[0] = v; break;
        case SDL_CONTROLLER_AXIS_LEFTY: axes_[1] = v; break;
        case SDL_CONTROLLER_AXIS_RIGHTX: axes_[2] = v; break;
        case SDL_CONTROLLER_AXIS_RIGHTY: axes_[3] = v; break;
        // L2 and R2 arrive as axes. Two thresholds so a half press cannot chatter.
        case SDL_CONTROLLER_AXIS_TRIGGERLEFT:
            return set(Button::L2, held(Button::L2) ? v > 0.3f : v > 0.6f, out);
        case SDL_CONTROLLER_AXIS_TRIGGERRIGHT:
            return set(Button::R2, held(Button::R2) ? v > 0.3f : v > 0.6f, out);
        default: break;
        }
        return false;
    }

    case SDL_KEYDOWN:
    case SDL_KEYUP: {
        if (event.key.repeat) return false;
        const bool down = event.type == SDL_KEYDOWN;
        float direction = 0.f;
        const int axis = stickKey(event.key.keysym.sym, direction);
        if (axis >= 0) {
            if (down) axes_[axis] = direction;
            else if (axes_[axis] == direction) axes_[axis] = 0.f;
            return false;
        }
        return set(fromKey(event.key.keysym.sym), down, out);
    }

    default:
        return false;
    }
}

bool Input::has(Button button) const {
    if (!map_) return true; // SDL's own gamepad reading and the keyboard stand-ins have them all
    return map_->button[static_cast<int>(button)].kind != RawControl::None;
}

// The one place a button's name is shortened for the screen.
const char* buttonLabel(Button button) { return button == Button::Select ? "SEL" : buttonName(button); }

const char* buttonName(Button button) {
    switch (button) {
    case Button::Up: return "UP";
    case Button::Down: return "DOWN";
    case Button::Left: return "LEFT";
    case Button::Right: return "RIGHT";
    case Button::A: return "A";
    case Button::B: return "B";
    case Button::X: return "X";
    case Button::Y: return "Y";
    case Button::L1: return "L1";
    case Button::R1: return "R1";
    case Button::L2: return "L2";
    case Button::R2: return "R2";
    case Button::Start: return "START";
    case Button::Select: return "SELECT";
    case Button::Menu: return "MENU";
    case Button::L3: return "L3";
    case Button::R3: return "R3";
    default: return "";
    }
}

} // namespace apotheca
