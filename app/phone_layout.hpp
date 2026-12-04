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

// Any phone, from the renderer's real output size (batch 7 of docs/plans/iphone-sharp-drawing.md): the canvas is the
// phone's own pixels, 1:1, so nothing is resampled (a canvas of the 16 Pro's size stretched to another phone's drawable
// would be resampled nearest: every line uneven). The 16 Pro's own size gives phoneFrame() exactly. Another phone keeps
// the 16 Pro's margins in proportion to its height, and the biggest scale that fits, rounded DOWN to kScaleStep (a
// tidy scale keeps the marks regular: 2.5 makes every 2 logical pixels 5 real ones); what is left over is shared out
// on both sides. A size reported upright is turned (the app is landscape only).
constexpr float kScaleStep = 0.25f;
inline CanvasFrame phoneFrameFor(int outW, int outH, bool islandLeft = true) {
    if (outW < outH) {
        const int t = outW;
        outW = outH, outH = t;
    }
    if (outW == kPhoneW && outH == kPhoneH) return phoneFrame(islandLeft);
    const float k = static_cast<float>(outH) / static_cast<float>(kPhoneH); // (this phone's size against the 16 Pro's)
    const auto near = [](float v) { return static_cast<int>(v + 0.5f); };
    const int island = near(kIslandRoom * k), gap = near(kPanelGap * k), far = near((kPhoneW - kIslandRoom - kPanelGap - 940 * kPhoneScale) * k);
    const float byH = static_cast<float>(outH - (kPhoneH - 480 * kPhoneScale)) / 480.f; // (3 over and under, as the 16 Pro)
    const float byW = static_cast<float>(outW - island - gap - far) / static_cast<float>(640 + kPanelLogicalW);
    float scale = static_cast<float>(static_cast<int>((byH < byW ? byH : byW) / kScaleStep)) * kScaleStep;
    if (scale < 1.f) scale = 1.f;
    CanvasFrame f;
    f.canvasW = outW, f.canvasH = outH, f.scale = scale;
    const int screenW = near(640 * scale), screenH = near(480 * scale), panelW = near(kPanelLogicalW * scale);
    const int spare = outW - island - far - (screenW + gap + panelW); // (shared out: half each side)
    f.screenY = f.panelY = (outH - screenH) / 2;
    f.panel = true, f.panelW = kPanelLogicalW, f.panelH = 480;
    if (islandLeft) {
        f.screenX = island + spare / 2;
        f.panelX = f.screenX + screenW + gap;
    } else {
        f.screenX = outW - island - spare / 2 - screenW;
        f.panelX = f.screenX - gap - panelW;
    }
    return f;
}

} // namespace apotheca
