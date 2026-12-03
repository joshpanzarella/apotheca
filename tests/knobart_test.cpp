// The dials on the phone (docs/dev/ios.md, "The knobs' art"): the owner's knob art and the smooth rings.
//
//   - the art's angles: Shapetaker's sweeps (the house knob +-0.83 pi, the attenuverter +-0.75 pi), the part held;
//   - which PNG a size takes, and that every layer of every knob is there and reads;
//   - at scale 1, plain or moved, a dial draws nothing new: no art read or drawn, no smooth shape (the handheld's
//     picture is the one it was: the stills' tests hold the pixels);
//   - at 2.5 the art is read once and drawn, its pointer where the value says (min, middle, max, both knobs);
//   - the ring at real pixels: lit to the value round the art's sweep, the rest in the line colour, a feathered
//     (anti-aliased) edge; a dial turned from the middle lit from the top; a choice's dot; a MOD's brass tick.

#include <SDL.h>

#include <cmath>
#include <cstdio>
#include <vector>

#include "draw_scale.hpp"
#include "fx_picture.hpp"
#include "knob_art.hpp"
#include "smooth_draw.hpp"
#include "ui.hpp"

using namespace apotheca;

static int failures = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);    \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

namespace {

constexpr float kPi = 3.14159265358979f;
bool near(float a, float b, float within = 0.01f) { return std::fabs(a - b) <= within; }

struct Canvas {
    SDL_Surface* surface = nullptr;
    SDL_Renderer* r = nullptr;
    Canvas(int w, int h) {
        surface = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
        r = surface ? SDL_CreateSoftwareRenderer(surface) : nullptr;
    }
    ~Canvas() {
        if (r) SDL_DestroyRenderer(r);
        if (surface) SDL_FreeSurface(surface);
    }
    SDL_Color at(int x, int y) const {
        const Uint32 p = static_cast<const Uint32*>(surface->pixels)[y * (surface->pitch / 4) + x];
        return {static_cast<Uint8>(p >> 16), static_cast<Uint8>(p >> 8), static_cast<Uint8>(p), 255};
    }
    void clear(SDL_Color c) { SDL_FillRect(surface, nullptr, SDL_MapRGB(surface->format, c.r, c.g, c.b)); }
    std::vector<Uint32> all() const {
        const Uint32* p = static_cast<const Uint32*>(surface->pixels);
        return std::vector<Uint32>(p, p + surface->h * (surface->pitch / 4));
    }
};

bool same(SDL_Color a, SDL_Color b, int within = 0) {
    return std::abs(a.r - b.r) <= within && std::abs(a.g - b.g) <= within && std::abs(a.b - b.b) <= within;
}

// The real pixel at a screen angle (degrees) and logical distance from a dial's middle, at a place.
SDL_Color atAngle(const Canvas& c, const scaled::Place& p, int cx, int cy, float degrees, float d) {
    const float a = degrees * kPi / 180.f;
    const float x = static_cast<float>(p.x) + (static_cast<float>(cx) + d * std::cos(a)) * p.scale;
    const float y = static_cast<float>(p.y) + (static_cast<float>(cy) + d * std::sin(a)) * p.scale;
    return c.at(static_cast<int>(std::floor(x)), static_cast<int>(std::floor(y)));
}

// ---- the angles ------------------------------------------------------------------------------------------------
void testAngles() {
    CHECK(near(knobSwing(KnobKind::Vintage), 149.4f));
    CHECK(near(knobSwing(KnobKind::Attenuverter), 135.f));
    CHECK(near(knobTurn(KnobKind::Vintage, 0.f), -149.4f));
    CHECK(near(knobTurn(KnobKind::Vintage, 0.5f), 0.f));
    CHECK(near(knobTurn(KnobKind::Vintage, 1.f), 149.4f));
    CHECK(near(knobTurn(KnobKind::Vintage, 0.25f), -74.7f));
    CHECK(near(knobTurn(KnobKind::Attenuverter, 0.f), -135.f));
    CHECK(near(knobTurn(KnobKind::Attenuverter, 0.5f), 0.f));
    CHECK(near(knobTurn(KnobKind::Attenuverter, 1.f), 135.f));
    CHECK(near(knobTurn(KnobKind::Attenuverter, 2.f), 135.f));  // held to the end
    CHECK(near(knobTurn(KnobKind::Attenuverter, -1.f), -135.f));
    CHECK(near(knobTurn(KnobKind::Vintage, std::nanf("")), -149.4f)); // NaN is the start
    CHECK(near(knobScreenAngle(KnobKind::Vintage, 0.5f), -90.f));       // the top
    CHECK(near(knobScreenAngle(KnobKind::Attenuverter, 0.f), -225.f));  // down and to the left
    CHECK(near(knobScreenAngle(KnobKind::Attenuverter, 1.f), 45.f));    // down and to the right
    CHECK(knobArtSize(10.f) == 64);
    CHECK(knobArtSize(64.f) == 64);
    CHECK(knobArtSize(64.5f) == 128);
    CHECK(knobArtSize(110.f) == 128);
    CHECK(knobArtSize(129.f) == 256);
    CHECK(knobArtSize(256.f) == 256);
    CHECK(knobArtSize(900.f) == 256);
}

// ---- every layer is there and reads -------------------------------------------------------------------------------
void testLayersRead() {
    Canvas c(64, 64);
    KnobArt art(c.r);
    for (int k = 0; k < kKnobKinds; ++k)
        for (int l = 0; l < kKnobLayers; ++l)
            for (int s = 0; s < kKnobArtSizeCount; ++s) {
                SDL_Texture* t = art.layer(static_cast<KnobKind>(k), l, kKnobArtSizes[s]);
                CHECK(t != nullptr);
                int w = 0, h = 0;
                if (t) SDL_QueryTexture(t, nullptr, nullptr, &w, &h);
                CHECK(w == kKnobArtSizes[s] && h == kKnobArtSizes[s]);
                CHECK(art.layer(static_cast<KnobKind>(k), l, kKnobArtSizes[s]) == t); // read once, kept
            }
    CHECK(art.filesRead() == kKnobKinds * kKnobLayers * kKnobArtSizeCount);
    CHECK(art.layer(KnobKind::Vintage, 0, 100) == nullptr); // no such size
    CHECK(art.layer(KnobKind::Vintage, 3, 64) == nullptr);  // no such layer
}

// ---- at scale 1 nothing of it -----------------------------------------------------------------------------------
void testNothingAtScaleOne() {
    Canvas c(200, 200);
    KnobArt art(c.r);
    gKnobArt = &art;
    const unsigned long shapes = smooth::shapesDrawn(), drawn = knobArtDrawn();
    for (const scaled::Place place : {scaled::Place{1.f, 0, 0}, scaled::Place{1.f, 17, 9}}) {
        scaled::gPlace = place;
        drawDial(c.r, 60, 60, 30, 6, 0.4f, 0, 0, ui::kText, 0.3f);
        drawDial(c.r, 60, 60, 24, 6, 0.8f, 0, 0, ui::kText, std::nanf(""), true);
        drawDial(c.r, 60, 60, 30, 6, 0.5f, 4, 2, ui::kText, std::nanf(""));
        CHECK(!art.draw(KnobKind::Vintage, 60.f, 60.f, 40.f, 0.5f)); // asked straight, it says no
    }
    CHECK(art.filesRead() == 0);
    CHECK(smooth::shapesDrawn() == shapes);
    CHECK(knobArtDrawn() == drawn);
    // And at scale 1 the picture is the same with the art or without it.
    scaled::gPlace = scaled::Place();
    c.clear(ui::kBg);
    drawDial(c.r, 100, 100, 30, 6, 0.65f, 0, 0, ui::kText, 0.2f);
    const std::vector<Uint32> with = c.all();
    gKnobArt = nullptr;
    c.clear(ui::kBg);
    drawDial(c.r, 100, 100, 30, 6, 0.65f, 0, 0, ui::kText, 0.2f);
    CHECK(c.all() == with);
    scaled::gPlace = scaled::Place();
}

// The middle of the art's brightest pixels (the pointer's dot is the only near-white in it), as a screen angle.
float pointerAngle(KnobKind kind, float part) {
    Canvas c(300, 300);
    KnobArt art(c.r);
    scaled::gPlace = scaled::Place{2.5f, 0, 0};
    c.clear({128, 0, 0, 255});
    CHECK(art.draw(kind, 60.f, 60.f, 44.f, part)); // 110 real pixels: the 128 PNGs
    CHECK(art.filesRead() == 3);
    scaled::gPlace = scaled::Place();
    // The body is drawn under the turning layer: at the foot, where the turning layer has nothing at the middle of its
    // turn, the knob's body is there (dark), not the ground.
    if (part == 0.5f) {
        const int foot = kind == KnobKind::Attenuverter ? 150 + 43 : 150 + 52;
        CHECK(c.at(150, foot).r < 90 && c.at(150, foot).g < 90);
    }
    // (The pointer is the lightest grey in the art: its lightest pixels, within a little of the lightest. The
    // attenuverter's body has a still cream tick at its rim: only the pixels within 33 real pixels of the middle,
    // where its pointer's dot is, are looked at.)
    const float within = kind == KnobKind::Attenuverter ? 33.f : 60.f;
    const auto inside = [&](int x, int y) { return std::hypot(x + 0.5f - 150.f, y + 0.5f - 150.f) <= within; };
    const auto grey = [](SDL_Color p) { return p.r < p.g ? (p.r < p.b ? p.r : p.b) : (p.g < p.b ? p.g : p.b); };
    int lightest = 0;
    for (int y = 0; y < 300; ++y)
        for (int x = 0; x < 300; ++x)
            if (inside(x, y)) lightest = grey(c.at(x, y)) > lightest ? grey(c.at(x, y)) : lightest;
    if (lightest <= 120) std::printf("  %s at %.2f: lightest %d\n", knobKindName(kind), part, lightest);
    CHECK(lightest > 120);
    double sx = 0, sy = 0, n = 0;
    for (int y = 0; y < 300; ++y)
        for (int x = 0; x < 300; ++x)
            if (inside(x, y) && grey(c.at(x, y)) >= lightest - 35) sx += x + 0.5, sy += y + 0.5, n += 1;
    CHECK(n >= 3);
    if (n <= 0) return 1000.f;
    float a = static_cast<float>(std::atan2(sy / n - 150.0, sx / n - 150.0) * 180.0 / kPi);
    return a;
}

float apart(float a, float b) {
    float d = std::fmod(std::fabs(a - b), 360.f);
    return d > 180.f ? 360.f - d : d;
}

// ---- the art at 2.5: drawn, turned to the value -----------------------------------------------------------------
void testPointer() {
    for (const KnobKind kind : {KnobKind::Vintage, KnobKind::Attenuverter})
        for (const float part : {0.f, 0.5f, 1.f, 0.2f}) {
            const float got = pointerAngle(kind, part), want = knobScreenAngle(kind, part);
            if (apart(got, want) > 6.f) std::printf("  %s at %.2f: the pointer at %.1f, wanted %.1f\n", knobKindName(kind), part, got, want);
            CHECK(apart(got, want) <= 6.f);
        }
}

// ---- the dial at 2.5: art drawn, ring smooth ---------------------------------------------------------------------
void testDialAtScale() {
    Canvas c(400, 400);
    KnobArt art(c.r);
    gKnobArt = &art;
    const scaled::Place place{2.5f, 10, 5};
    const SDL_Color lit = {230, 20, 20, 255};
    const int cx = 70, cy = 70, radius = 30, ring = 6;
    const float mid = radius - ring / 2.f;
    const unsigned long drawn = knobArtDrawn(), shapes = smooth::shapesDrawn();
    scaled::gPlace = place;
    c.clear(ui::kBg);
    drawDial(c.r, cx, cy, radius, ring, 0.6f, 0, 0, lit, 0.33f);
    scaled::gPlace = scaled::Place();
    CHECK(knobArtDrawn() == drawn + 1);
    CHECK(smooth::shapesDrawn() > shapes);
    CHECK(art.filesRead() == 3); // one knob, one size: three layers
    const KnobKind v = KnobKind::Vintage;
    CHECK(same(atAngle(c, place, cx, cy, knobScreenAngle(v, 0.3f), mid), lit, 2));       // lit up to the value
    CHECK(same(atAngle(c, place, cx, cy, knobScreenAngle(v, 0.59f), mid), lit, 2));
    CHECK(same(atAngle(c, place, cx, cy, knobScreenAngle(v, 0.75f), mid), ui::kLine, 2)); // the rest in the line colour
    CHECK(same(atAngle(c, place, cx, cy, knobScreenAngle(v, 0.99f), mid), ui::kLine, 2));
    // Round the art's sweep, not the handheld's: lit just past the art's start, where the 270-degree ring has its gap.
    CHECK(same(atAngle(c, place, cx, cy, knobScreenAngle(v, 0.01f), mid), lit, 2));
    CHECK(same(atAngle(c, place, cx, cy, 90.f, mid), ui::kBg, 2)); // the gap at the foot
    // A MOD's brass tick, standing out past the ring.
    CHECK(same(atAngle(c, place, cx, cy, knobScreenAngle(v, 0.33f), radius + 2.f), ui::kBrass, 12));
    // A feathered edge: across the ring's outside edge, a shade between the lit colour and the ground.
    bool between = false;
    for (float d = radius - 1.f; d <= radius + 1.f; d += 0.05f) {
        const SDL_Color p = atAngle(c, place, cx, cy, knobScreenAngle(v, 0.3f), d);
        between = between || (!same(p, lit, 8) && !same(p, ui::kBg, 8) && p.r > ui::kBg.r + 10);
    }
    CHECK(between);
    // The knob is drawn inside the ring: not the ground at the middle.
    CHECK(!same(atAngle(c, place, cx, cy, 0.f, 0.f), ui::kBg, 2));
    CHECK(!same(atAngle(c, place, cx, cy, 45.f, 0.f), ui::kBg, 2));

    // Turned from the middle (a macro): lit from the top to the value, the attenuverter's sweep.
    scaled::gPlace = place;
    c.clear(ui::kBg);
    drawDial(c.r, cx, cy, 24, 6, 0.25f, 0, 0, lit, std::nanf(""), true);
    scaled::gPlace = scaled::Place();
    const KnobKind a = KnobKind::Attenuverter;
    CHECK(art.filesRead() == 6); // the attenuverter's three now too
    CHECK(same(atAngle(c, place, cx, cy, knobScreenAngle(a, 0.4f), 21.f), lit, 2));
    CHECK(same(atAngle(c, place, cx, cy, knobScreenAngle(a, 0.3f), 21.f), lit, 2));
    CHECK(same(atAngle(c, place, cx, cy, knobScreenAngle(a, 0.15f), 21.f), ui::kLine, 2));
    CHECK(same(atAngle(c, place, cx, cy, knobScreenAngle(a, 0.7f), 21.f), ui::kLine, 2));
    CHECK(same(atAngle(c, place, cx, cy, -90.f, 27.5f), ui::kLine, 12)); // the detent over the top

    // A choice: the one it is a lit dot, the others the line colour, round the ring's middle; no ring.
    scaled::gPlace = place;
    c.clear(ui::kBg);
    drawDial(c.r, cx, cy, radius, ring, 0.f, 5, 3, lit, std::nanf(""));
    scaled::gPlace = scaled::Place();
    CHECK(same(atAngle(c, place, cx, cy, knobScreenAngle(v, 0.75f), mid), lit, 2));
    CHECK(same(atAngle(c, place, cx, cy, knobScreenAngle(v, 0.25f), mid), ui::kLine, 20));
    CHECK(same(atAngle(c, place, cx, cy, knobScreenAngle(v, 0.6f), mid), ui::kBg, 2)); // between the dots
    // The knob's pointer at the choice (its dot 0.45 of the knob out: 20 logical pixels here), not at `part`.
    const auto lightNear = [&](float t) {
        for (float d = 18.5f; d <= 21.5f; d += 0.25f) {
            const SDL_Color p = atAngle(c, place, cx, cy, knobScreenAngle(v, t), d);
            if (p.r > 170 && p.g > 170 && p.b > 150) return true;
        }
        return false;
    };
    CHECK(lightNear(0.75f));
    CHECK(!lightNear(0.f));

    // Without the art: a smooth face and pointer of the theme's.
    gKnobArt = nullptr;
    const unsigned long drawnNow = knobArtDrawn();
    scaled::gPlace = place;
    c.clear(ui::kBg);
    drawDial(c.r, cx, cy, radius, ring, 0.5f, 0, 0, lit, std::nanf(""));
    scaled::gPlace = scaled::Place();
    CHECK(knobArtDrawn() == drawnNow);
    CHECK(same(atAngle(c, place, cx, cy, 0.f, 10.f), ui::kPanel2, 2));
    CHECK(same(atAngle(c, place, cx, cy, -90.f, 12.f), ui::kText, 2)); // the pointer, up at the middle
}

// ---- the smooth shapes themselves ---------------------------------------------------------------------------------
void testShapes() {
    Canvas c(100, 100);
    scaled::gPlace = scaled::Place{2.5f, 0, 0};
    const SDL_Color white = {255, 255, 255, 255};
    c.clear({0, 0, 0, 255});
    smooth::disc(c.r, 20.f, 20.f, 8.f, white); // 20 real pixels across, its middle at (50, 50)
    CHECK(same(c.at(50, 50), white));
    CHECK(same(c.at(50, 32), white));  // 18 from the middle: inside
    CHECK(same(c.at(50, 22), {0, 0, 0, 255}));  // 28: outside
    int soft = 0;
    for (int x = 50; x < 80; ++x) soft += c.at(x, 50).r > 10 && c.at(x, 50).r < 245;
    CHECK(soft >= 1 && soft <= 2); // one feathered pixel on the edge, maybe two
    c.clear({0, 0, 0, 255});
    smooth::stroke(c.r, 4.f, 10.f, 36.f, 10.f, 2.f, white); // 5 real pixels thick, along y = 25
    CHECK(same(c.at(50, 25), white));
    CHECK(c.at(50, 19).r == 0 && c.at(50, 31).r == 0);
    c.clear({0, 0, 0, 255});
    smooth::arc(c.r, 20.f, 20.f, 12.f, 16.f, 0.f, 90.f, white); // the bottom right quarter
    CHECK(same(c.at(50 + 35, 50 + 2), white));  // just below the right: inside the quarter
    CHECK(c.at(50 + 35, 50 - 4).r < 30);         // above it: outside
    CHECK(same(c.at(50 + 2, 50 + 35), white));
    CHECK(c.at(50 - 4, 50 + 35).r < 30);
    scaled::gPlace = scaled::Place();
}

} // namespace

int main() {
    if (SDL_Init(0) != 0) return 1;
    testAngles();
    testLayersRead();
    testNothingAtScaleOne();
    testPointer();
    testDialAtScale();
    testShapes();
    SDL_Quit();
    if (failures) std::printf("%d failed\n", failures);
    else std::printf("knobart: all passed\n");
    return failures ? 1 : 0;
}
