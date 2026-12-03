#pragma once
// Where things go on the canvas: the handheld's (640 x 480, the screen and nothing else) or a phone's
// (the iPhone 16 Pro held sideways: the screen at 2.5x beside the side panel, layout B of
// docs/plans/iphone-plan.md). The numbers and why: docs/dev/ios.md, "The look".

#include "draw_scale.hpp"

namespace apotheca {

struct CanvasFrame {
    int canvasW = 640, canvasH = 480; // the whole canvas, real pixels
    float scale = 1.f;                // the screen's and the panel's logical pixel, in real ones
    int screenX = 0, screenY = 0;     // where the 640 x 480 screen's (0, 0) is, real pixels
    bool panel = false;               // a side panel beside it
    int panelX = 0, panelY = 0;       // ...its (0, 0), real pixels
    int panelW = 0, panelH = 0;       // ...its size, LOGICAL (it is drawn at `scale` as the screen is)
    scaled::Place screenPlace() const { return {scale, screenX, screenY}; }
    scaled::Place panelPlace() const { return {scale, panelX, panelY}; }
};

// The iPhone 16 Pro: 2622 x 1206 real pixels held sideways (460 to the inch).
constexpr int kPhoneW = 2622, kPhoneH = 1206;
constexpr float kPhoneScale = 2.5f; // the owner's call: 640 x 480 is 1600 x 1200, 3.5 in wide (the RG40XXV's 3.2)
constexpr int kIslandRoom = 150;    // the Dynamic Island's short edge: nothing drawn under it
constexpr int kPanelGap = 10;       // between the screen and the panel (4 logical)
constexpr int kPanelLogicalW = 300; // 750 real: it ends 112 from the far edge, clear of the rounded corners

// The handheld: the screen fills the canvas; no panel.
constexpr CanvasFrame handheldFrame() { return CanvasFrame{}; }

// The phone, the island on the left (`islandLeft`) or turned round, on the right: the screen keeps
// the island's side, the panel the other. Both are 480 logical tall, centred top to bottom (3 real
// pixels over and under: the home bar is over the screen's hints bar, so the iOS shell hides it).
// Which way round the phone is held, from SDL's display orientation (SDL_DisplayOrientation's numbers, so this
// header needs no SDL; phone_test holds them to SDL's): LANDSCAPE (1) is the phone turned with its top to the left,
// so the island is on the left; LANDSCAPE_FLIPPED (2) puts it on the right. Anything else (not known yet, or portrait, which the app does not
// allow) keeps the island on the left. Not yet seen on a phone: if the panel lands under the island, swap these.
constexpr bool islandLeftFor(int sdlOrientation) { return sdlOrientation != 2; }

constexpr CanvasFrame phoneFrame(bool islandLeft = true) {
    CanvasFrame f;
    f.canvasW = kPhoneW, f.canvasH = kPhoneH, f.scale = kPhoneScale;
    const int screenW = static_cast<int>(640 * kPhoneScale), screenH = static_cast<int>(480 * kPhoneScale);
    const int panelW = static_cast<int>(kPanelLogicalW * kPhoneScale);
    f.screenY = f.panelY = (kPhoneH - screenH) / 2;
    f.panel = true, f.panelW = kPanelLogicalW, f.panelH = 480;
    if (islandLeft) {
        f.screenX = kIslandRoom;
        f.panelX = f.screenX + screenW + kPanelGap;
    } else {
        f.screenX = kPhoneW - kIslandRoom - screenW;
        f.panelX = f.screenX - kPanelGap - panelW;
    }
    return f;
}

} // namespace apotheca
