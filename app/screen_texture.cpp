#include "screen_texture.hpp"

#include <cmath>
#include <initializer_list>

#include "ui.hpp"

namespace apotheca {
namespace glass {

namespace {
float held01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }
Uint8 byte(float v) { return static_cast<Uint8>(v < 0.f ? 0.f : (v > 255.f ? 255.f : v + 0.5f)); }
float sum(SDL_Color c) { return static_cast<float>(c.r + c.g + c.b); }
} // namespace

Cover at(float x, float y, int w, int h, float scale) {
    Cover c;
    const float u = x / static_cast<float>(w), v = y / static_cast<float>(h);
    c.sheen = kSheen * held01(1.f - std::fabs(u * kSheenU + v * kSheenV - kSheenAt) / kSheenHalf);
    c.shade = held01(kShadeLeft * std::exp(-x / (kShadeLeftFall * scale)) + kShadeTop * std::exp(-y / (kShadeTopFall * scale)));
    return c;
}

void bake(Uint32* argb, int pitch, int w, int h, float scale) {
    // The theme's darkest and lightest names (bg and text, one way round or the other), as the faceplate's shading.
    const bool bgDark = sum(ui::kBg) < sum(ui::kText);
    const SDL_Color d = bgDark ? ui::kBg : ui::kText, l = bgDark ? ui::kText : ui::kBg;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const Cover c = at(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f, w, h, scale);
            // The shade (toward d) then the sheen (toward l), as one see-through colour: what is under it, p, becomes
            // p (1 - e)(1 - s) + d e (1 - s) + l s, which is p (1 - a) + colour a.
            const float e = c.shade, s = c.sheen;
            const float a = 1.f - (1.f - e) * (1.f - s);
            Uint32 px = 0; // (nothing over it: see-through)
            if (a > 0.f) {
                const float de = e * (1.f - s) / a, ls = s / a;
                const float r = d.r * de + l.r * ls, g = d.g * de + l.g * ls, b = d.b * de + l.b * ls;
                px = (Uint32(byte(a * 255.f)) << 24) | (Uint32(byte(r)) << 16) | (Uint32(byte(g)) << 8) | Uint32(byte(b));
            }
            argb[y * pitch + x] = px;
        }
}

} // namespace glass

unsigned long ScreenTexture::gDrawnInto = 0, ScreenTexture::gDrawnStraight = 0, ScreenTexture::gCopied = 0, ScreenTexture::gGlassBaked = 0;

ScreenTexture::~ScreenTexture() {
    if (target_) SDL_DestroyTexture(target_);
    if (glass_) SDL_DestroyTexture(glass_);
}

void ScreenTexture::forget() {
    key_.clear();
    valid_ = false;
}

void ScreenTexture::useGlass(bool on) {
    if (on != glassOn_) glassOn_ = on, forget();
}

bool ScreenTexture::ready(const CanvasFrame& f) {
    if (!f.panel || f.scale <= 1.f || !r_) return false;
    const int w = static_cast<int>(std::lround(640.f * f.scale)), h = static_cast<int>(std::lround(480.f * f.scale));
    std::vector<int> key = {w, h, static_cast<int>(f.scale * 1000.f), glassOn_ ? 1 : 0};
    for (const SDL_Color* c : {&ui::kBg, &ui::kText}) key.push_back((c->r << 16) | (c->g << 8) | c->b); // (the glass's two names)
    if (key == key_) return true;
    if (target_) SDL_DestroyTexture(target_), target_ = nullptr;
    if (glass_) SDL_DestroyTexture(glass_), glass_ = nullptr;
    valid_ = false;
    key_.clear();
    if (glassOn_) {
        std::vector<Uint32> pixels(static_cast<std::size_t>(w) * h);
        glass::bake(pixels.data(), w, w, h, f.scale);
        glass_ = SDL_CreateTexture(r_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h);
        if (!glass_) return false;
        SDL_UpdateTexture(glass_, nullptr, pixels.data(), w * 4);
        SDL_SetTextureBlendMode(glass_, SDL_BLENDMODE_BLEND);
        ++gGlassBaked;
    }
    if (SDL_RenderTargetSupported(r_)) {
        target_ = SDL_CreateTexture(r_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, w, h);
        if (target_) SDL_SetTextureBlendMode(target_, SDL_BLENDMODE_NONE); // (copied as it is: the screen is opaque)
    }
    key_ = key;
    return true;
}

bool ScreenTexture::begin(const CanvasFrame& f, SDL_Texture* under) {
    if (SDL_SetRenderTarget(r_, target_) != 0) return false;
    // What lies under the screen on the canvas, so the screen drawn here is the screen drawn there.
    const SDL_Rect place = {f.screenX, f.screenY, static_cast<int>(std::lround(640.f * f.scale)), static_cast<int>(std::lround(480.f * f.scale))};
    if (under) {
        SDL_BlendMode was = SDL_BLENDMODE_NONE;
        SDL_GetTextureBlendMode(under, &was);
        SDL_SetTextureBlendMode(under, SDL_BLENDMODE_NONE);
        SDL_RenderCopy(r_, under, &place, nullptr);
        SDL_SetTextureBlendMode(under, was);
    } else {
        SDL_SetRenderDrawColor(r_, ui::kBg.r, ui::kBg.g, ui::kBg.b, 255);
        SDL_RenderClear(r_);
    }
    scaled::gPlace = scaled::Place{f.scale, 0, 0};
    return true;
}

void ScreenTexture::end() {
    scaled::gPlace = scaled::Place();
    if (glass_) SDL_RenderCopy(r_, glass_, nullptr, nullptr);
    SDL_SetRenderTarget(r_, nullptr);
    valid_ = true;
    ++gDrawnInto;
}

void ScreenTexture::overlay(const CanvasFrame& f, bool copyTarget) {
    scaled::gPlace = scaled::Place();
    const SDL_Rect place = {f.screenX, f.screenY, static_cast<int>(std::lround(640.f * f.scale)), static_cast<int>(std::lround(480.f * f.scale))};
    if (copyTarget) {
        SDL_RenderCopy(r_, target_, nullptr, &place);
        ++gCopied;
    } else if (glass_) {
        SDL_RenderCopy(r_, glass_, nullptr, &place);
    }
}

} // namespace apotheca
