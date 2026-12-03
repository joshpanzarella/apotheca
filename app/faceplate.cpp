#include "faceplate.hpp"

#include <cmath>
#include <cstring>
#include <initializer_list>

#include "app.hpp"
#include "draw_scale.hpp"
#include "knob_art.hpp"
#include "session.hpp"
#include "side_panel.hpp"
#include "ui.hpp"

namespace apotheca {
namespace faceplate {

namespace {
unsigned long gBaked = 0, gDrawn = 0, gPrinted = 0;

float held01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }
Uint8 byte(float v) { return static_cast<Uint8>(v < 0.f ? 0.f : (v > 255.f ? 255.f : v + 0.5f)); }

struct Rgb {
    float r, g, b;
};
Rgb rgb(SDL_Color c) { return {static_cast<float>(c.r), static_cast<float>(c.g), static_cast<float>(c.b)}; }
Rgb mix(Rgb a, Rgb b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
Rgb times(Rgb a, float k) { return {a.r * k, a.g * k, a.b * k}; }
float sum(SDL_Color c) { return static_cast<float>(c.r + c.g + c.b); }
// The theme's darkest and lightest of its names (bg and text, one way round or the other): shading goes toward them.
Rgb darkest() { return rgb(sum(ui::kBg) < sum(ui::kText) ? ui::kBg : ui::kText); }
Rgb lightest() { return rgb(sum(ui::kBg) < sum(ui::kText) ? ui::kText : ui::kBg); }

Uint32 pack(Rgb c) { return 0xff000000u | (Uint32(byte(c.r)) << 16) | (Uint32(byte(c.g)) << 8) | Uint32(byte(c.b)); }
Rgb unpack(Uint32 p) { return {static_cast<float>((p >> 16) & 255), static_cast<float>((p >> 8) & 255), static_cast<float>(p & 255)}; }

// The light from the upper left: 1 + kLeatherLight there, 1 - kLeatherLight at the lower right.
float lightAt(int x, int y, int w, int h) {
    const float d = (static_cast<float>(x) / static_cast<float>(w) + static_cast<float>(y) / static_cast<float>(h)) / 2.f;
    return 1.f + kLeatherLight * (0.5f - d) * 2.f;
}

// A soft edge: 0 well outside, 1 well inside, over `soft` pixels round the edge `at` (inside is above it).
float ramp(float v, float at, float soft) { return held01((v - at) / (2.f * soft) + 0.5f); }

// The bezel's colour `d` pixels out from the screen (1 the first), toward the light by `light`.
Rgb bezelAt(int d, float light) {
    const Rgb brass = rgb(ui::kBrass);
    if (d <= kLipW) return times(darkest(), 0.5f); // the lip: the screen sits in a dark recess
    if (d <= 11) return times(brass, 0.7f * light);
    if (d <= 14) return times(mix(brass, lightest(), 0.25f), light); // the bright bevel, catching the light
    if (d <= 16) return times(brass, light);
    return times(brass, 0.55f); // the outer rim, in its own shadow
}

// One screw over the pixels round it: its shadow, its rim, its face, a highlight toward the light, the slot.
void screw(Uint32* argb, int pitch, int w, int h, const Screw& s) {
    const float r = static_cast<float>(kScrewRadius);
    const Rgb brass = rgb(ui::kBrass), rim = times(brass, 0.55f), hi = mix(brass, lightest(), 0.45f), slot = times(darkest(), 0.6f);
    const float a = s.angle * 3.14159265f / 180.f, ca = std::cos(a), sa = std::sin(a);
    const float slotHalf = r * 0.78f, slotHalfW = r * 0.11f;
    const int x0 = static_cast<int>(s.x - r) - 10, x1 = static_cast<int>(s.x + r) + 10;
    const int y0 = static_cast<int>(s.y - r) - 10, y1 = static_cast<int>(s.y + r) + 10;
    for (int y = y0 < 0 ? 0 : y0; y <= y1 && y < h; ++y)
        for (int x = x0 < 0 ? 0 : x0; x <= x1 && x < w; ++x) {
            Uint32& p = argb[y * pitch + x];
            // The shadow, down and right, soft.
            const float sd = std::sqrt((x + 0.5f - s.x - 2.f) * (x + 0.5f - s.x - 2.f) + (y + 0.5f - s.y - 3.f) * (y + 0.5f - s.y - 3.f));
            const Rgb ground = times(unpack(p), 1.f - 0.8f * (1.f - ramp(sd, r + 1.f, 3.f)));
            // The screw itself, four by four samples a pixel (its edge smooth).
            Rgb acc = {0.f, 0.f, 0.f};
            for (int sy = 0; sy < 4; ++sy)
                for (int sx = 0; sx < 4; ++sx) {
                    const float px = x + (sx + 0.5f) / 4.f - s.x, py = y + (sy + 0.5f) / 4.f - s.y;
                    Rgb c = ground;
                    if (px * px + py * py <= r * r) c = rim;
                    const float fx = px + 0.6f, fy = py + 0.6f, fr = r - 1.6f;
                    if (fx * fx + fy * fy <= fr * fr) {
                        c = brass;
                        const float hx = (px + r * 0.35f) / (r * 0.38f), hy = (py + r * 0.35f) / (r * 0.30f);
                        if (hx * hx + hy * hy <= 1.f) c = mix(c, hi, 0.43f);
                        const float along = px * ca + py * sa, across = -px * sa + py * ca;
                        if (std::fabs(along) <= slotHalf && std::fabs(across) <= slotHalfW) c = slot;
                    }
                    acc = {acc.r + c.r, acc.g + c.g, acc.b + c.b};
                }
            p = pack(times(acc, 1.f / 16.f));
        }
}
} // namespace

Parts partsFor(const CanvasFrame& f) {
    Parts p;
    const int sw = static_cast<int>(std::lround(640.f * f.scale)), sh = static_cast<int>(std::lround(480.f * f.scale));
    p.screen = {f.screenX, f.screenY, sw, sh};
    p.bezel = {f.screenX - kBezelSide, f.screenY - kBezelEnd, sw + 2 * kBezelSide, sh + 2 * kBezelEnd};
    // Two in the island's margin, two beyond the panel (the middle of its margin), whichever way round.
    const bool islandLeft = f.screenX < f.panelX;
    const int panelEnd = f.panelX + static_cast<int>(std::lround(static_cast<float>(f.panelW) * f.scale));
    const float islandX = islandLeft ? static_cast<float>(kScrewFromIslandEdge) : static_cast<float>(f.canvasW - kScrewFromIslandEdge);
    const float farX = islandLeft ? (static_cast<float>(panelEnd) + static_cast<float>(f.canvasW)) / 2.f : static_cast<float>(f.panelX) / 2.f;
    p.screws[0] = {islandX, static_cast<float>(kScrewTopY), 28.f};
    p.screws[1] = {islandX, static_cast<float>(kScrewFootY), -41.f};
    p.screws[2] = {farX, static_cast<float>(kScrewTopY), 63.f};
    p.screws[3] = {farX, static_cast<float>(kScrewFootY), 12.f};
    return p;
}

float Grain::at(float u, float v) const {
    if (m.empty()) return 1.f;
    const float x = held01(u) * static_cast<float>(w - 1), y = held01(v) * static_cast<float>(h - 1);
    const int x0 = static_cast<int>(x), y0 = static_cast<int>(y);
    const int x1 = x0 + 1 < w ? x0 + 1 : x0, y1 = y0 + 1 < h ? y0 + 1 : y0;
    const float fx = x - static_cast<float>(x0), fy = y - static_cast<float>(y0);
    const float top = m[y0 * w + x0] + (m[y0 * w + x1] - m[y0 * w + x0]) * fx;
    const float foot = m[y1 * w + x0] + (m[y1 * w + x1] - m[y1 * w + x0]) * fx;
    return top + (foot - top) * fy;
}

bool Grain::from(const std::vector<unsigned char>& grey, int gw, int gh) {
    m.clear();
    if (gw <= 0 || gh <= 0 || grey.size() < static_cast<std::size_t>(gw) * static_cast<std::size_t>(gh)) return false;
    double total = 0.0;
    for (int i = 0; i < gw * gh; ++i) total += grey[i];
    const double mean = total / (static_cast<double>(gw) * gh);
    if (!(mean > 0.0)) return false;
    w = gw, h = gh;
    m.resize(static_cast<std::size_t>(gw) * gh);
    for (int i = 0; i < gw * gh; ++i) m[i] = static_cast<float>(grey[i] / mean);
    return true;
}

SDL_Color leather(float grain, int x, int y, int w, int h) {
    Rgb base;
    float g = grain;
    if (ui::lightTheme()) { // pale leather: its grain softened, its colour bg toward line
        g = 1.f + (g - 1.f) * kLightGrainSoftened;
        base = mix(rgb(ui::kBg), rgb(ui::kLine), 0.25f);
    } else {
        base = mix(rgb(ui::kBg), rgb(ui::kPanel), 0.3f);
    }
    const Rgb c = times(base, g * lightAt(x, y, w, h));
    return {byte(c.r), byte(c.g), byte(c.b), 255};
}

void bake(Uint32* argb, int pitch, const CanvasFrame& frame, const Grain& grain) {
    const int w = frame.canvasW, h = frame.canvasH;
    const Parts parts = partsFor(frame);
    const SDL_Rect& b = parts.bezel;
    const SDL_Rect& s = parts.screen;
    // The leather, with the bezel's shadow fallen on it (down and right, soft).
    const float bx0 = static_cast<float>(b.x + kShadowX), bx1 = static_cast<float>(b.x + b.w + kShadowX);
    const float by0 = static_cast<float>(b.y + kShadowY), by1 = static_cast<float>(b.y + b.h + kShadowY);
    const float soft = static_cast<float>(kShadowSoft);
    for (int y = 0; y < h; ++y) {
        const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(h);
        const float inY = ramp(y + 0.5f, by0, soft) * (1.f - ramp(y + 0.5f, by1, soft));
        for (int x = 0; x < w; ++x) {
            const SDL_Color c = leather(grain.at((static_cast<float>(x) + 0.5f) / static_cast<float>(w), v), x, y, w, h);
            const bool screen = x >= s.x && x < s.x + s.w && y >= s.y && y < s.y + s.h; // (no shadow under the screen)
            const float shade = screen ? 0.f : 0.75f * inY * ramp(x + 0.5f, bx0, soft) * (1.f - ramp(x + 0.5f, bx1, soft));
            argb[y * pitch + x] = pack(times(rgb(c), 1.f - shade));
        }
    }
    // The bezel: bands of brass, from its dark outer rim to the dark lip the screen sits in. (The screen's own
    // pixels are left: the screen draws them.)
    for (int y = b.y < 0 ? 0 : b.y; y < b.y + b.h && y < h; ++y)
        for (int x = b.x < 0 ? 0 : b.x; x < b.x + b.w && x < w; ++x) {
            const int dx = x < s.x ? s.x - x : (x >= s.x + s.w ? x - (s.x + s.w) + 1 : 0);
            const int dy = y < s.y ? s.y - y : (y >= s.y + s.h ? y - (s.y + s.h) + 1 : 0);
            const int d = dx > dy ? dx : dy;
            if (d == 0) continue;
            argb[y * pitch + x] = pack(bezelAt(d, lightAt(x, y, w, h)));
        }
    for (const Screw& sc : parts.screws) screw(argb, pitch, w, h, sc);
}

unsigned long baked() { return gBaked; }
unsigned long drawn() { return gDrawn; }
unsigned long printed() { return gPrinted; }

Faceplate::~Faceplate() {
    if (texture_) SDL_DestroyTexture(texture_);
    if (material_) SDL_DestroyTexture(material_);
}

bool Faceplate::draw(const CanvasFrame& frame, const Fonts& fonts, const App& app) {
    if (!frame.panel || frame.scale <= 1.f || !r_) return false;
    if (!triedGrain_) {
        triedGrain_ = true;
        std::vector<unsigned char> grey;
        int w = 0, h = 0;
        if (readArtPng("faceplate", "leather_grain.png", 1, grey, &w, &h)) grain_.from(grey, w, h);
    }
    if (grain_.empty()) return false;
    // The material's key: the theme's ten names, the canvas and the way round. The printed words' key adds the text
    // size and where they are (a lane open, the rows of level cells): those only print the words again on the material.
    std::vector<int> key;
    const Theme& t = ui::gTheme;
    for (const SDL_Color* c : {&t.bg, &t.panel, &t.panel2, &t.line, &t.text, &t.dim, &t.teal, &t.purple, &t.brass, &t.stop})
        key.push_back((c->r << 16) | (c->g << 8) | c->b);
    for (int v : {frame.canvasW, frame.canvasH, frame.screenX, frame.screenY, frame.panelX, frame.panelY, frame.panelW, frame.panelH})
        key.push_back(v);
    key.push_back(static_cast<int>(frame.scale * 1000.f));
    std::vector<int> words = key;
    words.push_back(app.session().textSize());
    words.push_back(SidePanel::legendKey(app, frame.panelW, frame.panelH));
    if (key != materialKey_ || !material_) {
        if (material_) SDL_DestroyTexture(material_), material_ = nullptr;
        if (texture_) SDL_DestroyTexture(texture_), texture_ = nullptr; // (its size may have changed with it)
        materialKey_.clear(), wordsKey_.clear();
        std::vector<Uint32> pixels(static_cast<std::size_t>(frame.canvasW) * frame.canvasH);
        bake(pixels.data(), frame.canvasW, frame, grain_);
        material_ = SDL_CreateTexture(r_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, frame.canvasW, frame.canvasH);
        if (!material_) return false;
        SDL_UpdateTexture(material_, nullptr, pixels.data(), frame.canvasW * 4);
        materialKey_ = key;
        ++gBaked;
    }
    if (words != wordsKey_) {
        // The printed words on a copy of the material, where the renderer can draw into a texture (SDL's software
        // one and Metal can); where it cannot, they are drawn over the material each frame.
        if (!texture_ && SDL_RenderTargetSupported(r_))
            texture_ = SDL_CreateTexture(r_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, frame.canvasW, frame.canvasH);
        legendsBaked_ = false;
        if (texture_ && SDL_SetRenderTarget(r_, texture_) == 0) {
            SDL_RenderCopy(r_, material_, nullptr, nullptr);
            scaled::gPlace = frame.panelPlace();
            SidePanel::drawLegends(r_, fonts, app, frame.panelW, frame.panelH);
            scaled::gPlace = scaled::Place();
            SDL_SetRenderTarget(r_, nullptr);
            legendsBaked_ = true;
            ++gPrinted;
        }
        wordsKey_ = words;
    }
    scaled::gPlace = scaled::Place();
    const SDL_Rect all = {0, 0, frame.canvasW, frame.canvasH};
    SDL_RenderCopy(r_, legendsBaked_ ? texture_ : material_, nullptr, &all);
    if (!legendsBaked_) {
        scaled::gPlace = frame.panelPlace();
        SidePanel::drawLegends(r_, fonts, app, frame.panelW, frame.panelH);
        scaled::gPlace = scaled::Place();
    }
    ++gDrawn;
    return true;
}

} // namespace faceplate
} // namespace apotheca
