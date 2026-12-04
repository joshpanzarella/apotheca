#pragma once
// THE PHONE'S FACEPLATE (batch H3 of docs/plans/iphone-hardware-look.md; docs/dev/ios.md, "The faceplate"): the
// canvas round the screen made a piece of hardware. Material A, the owner's call (2026-12-03): the Shapetaker
// leather with brass. Under the side panel and both margins: the leather; round the screen a brass bezel; four brass
// slotted screws; and the panel's fixed words (LEVELS, SCOPE, SONG, LANE and their rules) printed on it.
//
// BAKED ONCE into a texture (the canvas's size) and drawn each frame with one copy: the material (leather, bezel,
// screws) baked on the CPU again only when the theme or the way round changes; the printed words put on a copy of it
// again when the text size or their places change (a lane opened, a row of level cells added). Only on a frame with a panel above scale
// 1: on the handheld's frame nothing here is read, baked or drawn (phone_test holds it, and the stills).
//
// THE THEME'S TEN NAMES colour all of it: a material is GRAIN TIMES A NAME (the leather's grey grain, a PNG of the
// owner's leather, times bg toward panel; on a light theme bg toward line, the grain softened), brass is kBrass made
// darker or lighter toward the theme's own darkest and lightest names, the printed words text toward brass. No colour
// has numbers of its own. Light comes from the upper left, and stays there when the phone is turned round.

#include <SDL.h>

#include <vector>

#include "phone_layout.hpp"

namespace apotheca {

class App;
struct Fonts;

namespace faceplate {

// ---- the numbers (real pixels of the 16 Pro's canvas) -----------------------------------------------------------
constexpr int kBezelSide = 18;  // the bezel left and right of the screen: in the island's margin, and over the 10-pixel
                                // gap into the panel's inset (20 real: nothing of the panel is drawn there)
constexpr int kBezelEnd = 3;    // over and under: all the room there is (the screen is 1200 of the 1206 rows)
constexpr int kLipW = 3;        // the dark lip round the screen, inside the brass
constexpr int kScrewRadius = 17;
constexpr int kScrewFromIslandEdge = 70; // the island's side: from the canvas's edge (its margin is 150)
constexpr int kScrewTopY = 230, kScrewFootY = 976; // clear of the rounded corners (about 165 round) and the island
constexpr int kShadowX = 5, kShadowY = 6, kShadowSoft = 7; // where a part's shadow falls (down and right) and how soft
constexpr float kLeatherLight = 0.12f;      // the light across the leather: +12% at the upper left, -12% at the lower right
constexpr float kLightGrainSoftened = 0.18f; // a light theme's grain: this much of the dark one's (pale leather)

struct Screw {
    float x, y, angle; // its middle (real pixels) and its slot's angle (degrees: each screw lands its own way)
};
struct Parts {
    SDL_Rect screen; // the screen, real pixels
    SDL_Rect bezel;  // the bezel's outside (the screen inside it)
    Screw screws[4];
};
// Where the parts are on a frame with a panel.
Parts partsFor(const CanvasFrame& frame);

// The grain: the leather's grey (assets/faceplate/leather_grain.png), as multipliers whose mean is 1.
struct Grain {
    int w = 0, h = 0;
    std::vector<float> m;
    bool empty() const { return m.empty(); }
    // At (u, v), 0..1 of the canvas: bilinear.
    float at(float u, float v) const;
    // From the PNG's grey bytes (its mean made 1). False for none.
    bool from(const std::vector<unsigned char>& grey, int w, int h);
};

// The leather's colour at a canvas pixel (x, y of w x h) for a grain multiplier, in the theme up now.
SDL_Color leather(float grain, int x, int y, int w, int h);
// The whole faceplate but its printed words, into `argb` (ARGB8888, `pitch` pixels a row) for the theme up now.
void bake(Uint32* argb, int pitch, const CanvasFrame& frame, const Grain& grain);

// How many times the material has been baked, the words printed on it, and the faceplate drawn, this run (the
// tests: none on the handheld's frame).
unsigned long baked();
unsigned long printed();
unsigned long drawn();

// The faceplate of a renderer: its texture, and its grain (read once, the first time it is wanted).
class Faceplate {
public:
    explicit Faceplate(SDL_Renderer* r) : r_(r) {}
    ~Faceplate();
    Faceplate(const Faceplate&) = delete;
    Faceplate& operator=(const Faceplate&) = delete;
    // Drawn over the whole canvas in real pixels, under the screen and the panel. False (nothing drawn) without a
    // panel, at scale 1, or where the grain cannot be read: the caller clears the canvas as before.
    bool draw(const CanvasFrame& frame, const Fonts& fonts, const App& app);
    // The renderer lost its textures (SDL_RENDER_TARGETS_RESET): baked again on the next draw.
    void forget() { materialKey_.clear(), wordsKey_.clear(); }
    bool legendsBaked() const { return legendsBaked_; }
    // What it last drew from (the canvas's size): what lies under the screen (screen_texture.hpp). Null before a draw.
    SDL_Texture* texture() const { return legendsBaked_ ? texture_ : material_; }

private:
    SDL_Renderer* r_;
    SDL_Texture* material_ = nullptr; // the leather, the bezel, the screws (baked on the CPU: tens of ms)
    SDL_Texture* texture_ = nullptr;  // ...with the printed words on it (a copy and three words: quick, as a lane opens)
    bool legendsBaked_ = false; // false: the renderer cannot draw into a texture, so the words are drawn each frame
    bool triedGrain_ = false;
    Grain grain_;
    std::vector<int> materialKey_, wordsKey_; // what each was made for
};

} // namespace faceplate

// The faceplate the frames draw with (nullptr: none, and the canvas is cleared to the theme's background as before).
// Owned with the renderer (main.cpp), the app thread's alone, as gKnobArt.
inline faceplate::Faceplate* gFaceplate = nullptr;

} // namespace apotheca
