#pragma once
// THE SCREEN'S OWN TEXTURE AND THE GLASS OVER IT (batch H6 of docs/plans/iphone-hardware-look.md; docs/dev/ios.md,
// "The screen's own texture and the glass"). The phone only: on a frame with a panel above scale 1.
//
// The 640 x 480 screen is drawn into a texture of its own (1600 x 1200 on the 16 Pro), and only when the screen's
// redraw wants it (Redraw::screenWanted: a pass whose only stirs are the panel's own, its meters and its moving parts,
// leaves the screen as it was). Each frame drawn is then the faceplate's copy, ONE COPY OF THIS TEXTURE, and the panel:
// the panel can move on its own without the screen's drawing (17 ms at 2.5x on the desk's software renderer).
//
// THE GLASS is laid over the screen in the same texture, once each time the screen is drawn into it: the plan's
// section 1.1, as mocked (`docs/plans/iphone/hw-mocks/mock.py`, `finish`): a faint diagonal sheen toward the theme's
// lightest name, and a shade in from the left and top edges toward its darkest, where the bezel would shadow it (the
// light is from the upper left). Baked once on the CPU into a see-through texture (plain alpha: the same picture on
// the desk's software renderer and the phone's Metal), again only when the theme or the screen's size changes.
//
// The handheld is untouched: on its frame nothing here is made, read or drawn (phone_test holds it).

#include <SDL.h>

#include <vector>

#include "draw_scale.hpp"
#include "phone_layout.hpp"

namespace apotheca {
namespace glass {

// ---- the numbers: open question 6 of the plan (faint as mocked, fainter, or none) is these ------------------------
constexpr float kSheen = 0.035f * 0.9f;  // the sheen at its brightest, of the way to the lightest name (the mock's)
constexpr float kSheenAt = 0.35f;        // where the band lies: u * kSheenU + v * kSheenV (u, v: 0..1 across, down)
constexpr float kSheenU = 0.9f, kSheenV = 0.6f;
constexpr float kSheenHalf = 0.18f;      // ...and how far either side of it the sheen fades out
constexpr float kShadeLeft = 0.30f;      // the shade at the left edge, of the way to the darkest name
constexpr float kShadeLeftFall = 5.6f;   // ...falling to 1/e this many LOGICAL pixels in (14 real at 2.5)
constexpr float kShadeTop = 0.20f;       // the same from the top edge
constexpr float kShadeTopFall = 4.f;     // (10 real at 2.5)

// How much of the shade and the sheen a real pixel of the screen gets, (x, y) its middle, of a w x h screen at `scale`.
struct Cover {
    float shade = 0.f, sheen = 0.f;
};
Cover at(float x, float y, int w, int h, float scale);
// The glass for a w x h screen at `scale` in the theme up now: ARGB8888, plain (not premultiplied) alpha, `pitch`
// pixels a row. Laid over the screen with plain alpha blending it gives the shade, then the sheen over it.
void bake(Uint32* argb, int pitch, int w, int h, float scale);

} // namespace glass

class ScreenTexture {
public:
    explicit ScreenTexture(SDL_Renderer* r) : r_(r) {}
    ~ScreenTexture();
    ScreenTexture(const ScreenTexture&) = delete;
    ScreenTexture& operator=(const ScreenTexture&) = delete;

    // The screen at its place on the canvas: drawn by `screen` into the texture first when `fresh` (or the texture is
    // new or lost, the glass changed, or the screen was drawn straight last time), with the glass over it; then one
    // copy. `under`: the faceplate's texture (the canvas's size), what lies under the screen, as when it was drawn
    // straight onto the canvas (null: the theme's background). Where the renderer cannot draw into a texture, the
    // screen is drawn straight and the glass over it, every frame. False, nothing done: not the phone's frame (no
    // panel, or scale 1): the caller draws the screen as before.
    template <class Draw>
    bool draw(const CanvasFrame& f, SDL_Texture* under, bool fresh, Draw screen) {
        if (!ready(f)) return false;
        if (!target_) { // (no render targets: straight, the glass over it, each frame)
            scaled::gPlace = f.screenPlace();
            screen();
            scaled::gPlace = scaled::Place();
            overlay(f, false);
            valid_ = false;
            ++gDrawnStraight;
            return true;
        }
        if (fresh || !valid_) {
            if (!begin(f, under)) return false;
            screen();
            end();
        }
        overlay(f, true);
        return true;
    }
    // The renderer lost its textures (SDL_RENDER_TARGETS_RESET): made and drawn again on the next frame.
    void forget();
    // For the tests and the owner's open question 6: false, no glass is laid (the texture is made again).
    void useGlass(bool on);
    bool holds() const { return valid_; } // the texture holds the screen as last drawn

    // This run: the screen drawn into the texture, drawn straight (no render targets), the texture copied, the glass
    // baked. (The tests: none of them on the handheld's frame.)
    static unsigned long drawnInto() { return gDrawnInto; }
    static unsigned long drawnStraight() { return gDrawnStraight; }
    static unsigned long copied() { return gCopied; }
    static unsigned long glassBaked() { return gGlassBaked; }

private:
    SDL_Renderer* r_;
    SDL_Texture* target_ = nullptr; // the screen (and its glass), drawn into
    SDL_Texture* glass_ = nullptr;  // the glass, see-through
    std::vector<int> key_;          // what they were made for: the screen's size, the scale, the theme's names, glass on
    bool valid_ = false;
    bool glassOn_ = true;
    bool ready(const CanvasFrame& f);
    bool begin(const CanvasFrame& f, SDL_Texture* under);
    void end();
    void overlay(const CanvasFrame& f, bool copyTarget);
    static unsigned long gDrawnInto, gDrawnStraight, gCopied, gGlassBaked;
};

// The screen's texture the frames draw with (nullptr: none, the screen drawn straight as before). Owned with the
// renderer (main.cpp), the app thread's alone, as gFaceplate.
inline ScreenTexture* gScreenTexture = nullptr;

} // namespace apotheca
