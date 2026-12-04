#include "text.hpp"

#include "draw_scale.hpp"
#include "smooth_draw.hpp"

#include <cmath>
#include <string>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "stb_truetype.h"

namespace apotheca {

namespace {
constexpr int kAtlasW = 512;
constexpr int kAtlasH = 256;
// The mockups set this face a little larger than its nominal size and
// letterspaced, to match the engraved look of the panels. Same numbers here.
constexpr float kSizeScale = 1.125f;
constexpr float kLetterSpacing = 0.06f; // of the nominal size
constexpr float kCapHeight = 736.f / 1024.f; // of the em, from the font's own tables
} // namespace

namespace {
int gLetterSheets = 0; // (the app thread's alone)
}
int Font::sheets() { return gLetterSheets; }

Font::~Font() { unload(); }

void Font::unload() {
    if (texture_) SDL_DestroyTexture(texture_), texture_ = nullptr, --gLetterSheets;
}

bool Font::load(SDL_Renderer* renderer, const std::vector<unsigned char>& ttf, float size, float scale) {
    if (ttf.empty()) return false;
    if (!(scale > 0.f)) scale = 1.f;
    const float em = size * kSizeScale;

    // The sheet: 512 x 256 holds every letter at the sizes the handheld uses. At a scale they are
    // made bigger, on a sheet doubled until they fit.
    int sheetW = kAtlasW, sheetH = kAtlasH;
    std::vector<unsigned char> alpha;
    stbtt_packedchar packed[95];
    for (;;) {
        alpha.assign(static_cast<std::size_t>(sheetW) * sheetH, 0);
        stbtt_pack_context context;
        if (!stbtt_PackBegin(&context, alpha.data(), sheetW, sheetH, 0, 1, nullptr)) return false;
        const int ok = stbtt_PackFontRange(&context, ttf.data(), 0, STBTT_POINT_SIZE(em * scale), 32, 95, packed);
        stbtt_PackEnd(&context);
        if (ok) break;
        if (scale == 1.f || sheetW >= 4096) return false; // (at 1: as it always was, one sheet or none)
        if (sheetW == sheetH * 2) sheetH *= 2;
        else sheetW *= 2;
    }
    unload(); // loaded before, at another size

    // White letters with the coverage in the alpha channel; the colour is
    // applied when drawing.
    std::vector<unsigned char> rgba(static_cast<std::size_t>(sheetW) * sheetH * 4);
    for (int i = 0; i < sheetW * sheetH; ++i) {
        rgba[4 * i] = rgba[4 * i + 1] = rgba[4 * i + 2] = 255;
        rgba[4 * i + 3] = alpha[i];
    }
    texture_ = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, sheetW, sheetH);
    if (!texture_) return false;
    ++gLetterSheets;
    SDL_UpdateTexture(texture_, nullptr, rgba.data(), sheetW * 4);
    SDL_SetTextureBlendMode(texture_, SDL_BLENDMODE_BLEND);

    // A letter's place on the sheet and from the pen are real pixels; how far the pen moves is logical,
    // so every width a screen measures is the same at any scale.
    for (int i = 0; i < 95; ++i) {
        const stbtt_packedchar& p = packed[i];
        glyphs_[i].source = {p.x0, p.y0, p.x1 - p.x0, p.y1 - p.y0};
        glyphs_[i].offsetX = p.xoff;
        glyphs_[i].offsetY = p.yoff; // from the baseline, negative is up
        glyphs_[i].advance = scale == 1.f ? p.xadvance : p.xadvance / scale;
        if (i == '1' - 32) glyphs_[i].offsetX += scale, glyphs_[i].advance += 1.f; // room for its flag (see draw)
    }
    capHeight_ = std::round(em * kCapHeight);
    spacing_ = size * kLetterSpacing;
    scale_ = scale;
    if (scale != 1.f) {
        // Where the 1's stem is in its letter, and how thick (at a scale its flag is drawn to meet it).
        const SDL_Rect& one = glyphs_['1' - 32].source;
        oneStemX_ = oneStemW_ = oneTopY_ = 0;
        bool found = false;
        for (int y = 0; y < one.h && !found; ++y)
            for (int x = 0; x < one.w; ++x)
                if (alpha[static_cast<std::size_t>(one.y + y) * sheetW + one.x + x] > 127) {
                    oneTopY_ = y, found = true;
                    break;
                }
        const int middle = one.y + one.h / 2;
        for (int x = 0; x < one.w; ++x) {
            const bool inked = alpha[static_cast<std::size_t>(middle) * sheetW + one.x + x] > 127;
            if (inked && oneStemW_ == 0) oneStemX_ = x;
            if (inked) ++oneStemW_;
        }
    }
    return true;
}

float Font::width(const char* text) const {
    float w = 0.f;
    for (const char* c = text; *c; ++c) {
        if (*c < 32 || *c > 126) continue;
        w += glyphs_[*c - 32].advance + spacing_;
    }
    return w > 0.f ? w - spacing_ : 0.f;
}

void Font::draw(SDL_Renderer* renderer, float x, float y, const char* text, SDL_Color color) const {
    if (!texture_) return;
    if (gDrawLog && *text) gDrawLog->texts.push_back({gDrawLog->drawn++, this, x, y, width(text), capHeight_, text});
    SDL_SetTextureColorMod(texture_, color.r, color.g, color.b);
    SDL_SetTextureAlphaMod(texture_, color.a);
    const float baseline = y + capHeight_;
    if (scale_ != 1.f || !scaled::gPlace.plain()) {
        drawScaled(renderer, x, baseline, text, color);
        return;
    }
    for (const char* c = text; *c; ++c) {
        if (*c < 32 || *c > 126) continue;
        const Glyph& g = glyphs_[*c - 32];
        SDL_Rect target = {static_cast<int>(std::round(x + g.offsetX)), static_cast<int>(std::round(baseline + g.offsetY)),
                           g.source.w, g.source.h};
        SDL_RenderCopy(renderer, texture_, &g.source, &target);
        if (*c == '1') {
            // This face's 1 is a bare stroke, the same as its capital I and
            // small l. Give it the flag a 1 has: a short stroke falling away
            // to the left from the top of the stem. (The glyph was given one
            // pixel more room for it when the face was loaded.)
            const int n = capHeight_ >= 12.f ? 2 : 1; // small: the owner found a longer one strange
            const int stem = target.x + (target.w > 2 ? 1 : 0), top = target.y + (target.h > 4 ? 1 : 0);
            SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
            for (int k = 0; k <= n; ++k) SDL_RenderDrawLine(renderer, stem - k, top + k, stem - k, top + k + 1);
        }
        x += g.advance + spacing_;
    }
}

// At a scale (draw_scale.hpp): the same letters made bigger, each put where its logical place falls
// on the canvas, and the 1's flag as the handheld's, one logical pixel a step.
void Font::drawScaled(SDL_Renderer* renderer, float x, float baseline, const char* text, SDL_Color color) const {
    const scaled::Place& place = scaled::gPlace;
    const float s = place.scale;
    for (const char* c = text; *c; ++c) {
        if (*c < 32 || *c > 126) continue;
        const Glyph& g = glyphs_[*c - 32];
        SDL_Rect target = {place.x + static_cast<int>(std::round(x * s + g.offsetX)), place.y + static_cast<int>(std::round(baseline * s + g.offsetY)),
                           g.source.w, g.source.h};
        SDL_RenderCopy(renderer, texture_, &g.source, &target);
        if (*c == '1' && s == 1.f) { // (at 1, moved: the handheld's own flag, pixel for pixel)
            const int n = capHeight_ >= 12.f ? 2 : 1;
            const int stem = target.x + (target.w > 2 ? 1 : 0), top = target.y + (target.h > 4 ? 1 : 0);
            SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
            for (int k = 0; k <= n; ++k) scaled::fillReal(renderer, stem - k, top + k, 1, 2);
        } else if (*c == '1') {
            // The flag: from the top of the stem, falling away to the left as far as the handheld's
            // (n logical pixels), as thick as the stem: one smooth slanted stroke (batch 8 of
            // docs/plans/iphone-sharp-drawing.md), the shape the real rows of it made, its edges feathered.
            const int n = capHeight_ >= 12.f ? 2 : 1;
            const int run = static_cast<int>(std::round(n * s)), thick = oneStemW_ > 0 ? oneStemW_ : 1;
            const int stem = target.x + oneStemX_, top = target.y + oneTopY_;
            const auto lx = [&](float real) { return (real - static_cast<float>(place.x)) / s; };
            const auto ly = [&](float real) { return (real - static_cast<float>(place.y)) / s; };
            const float fs = static_cast<float>(stem), ft = static_cast<float>(top), fr = static_cast<float>(run);
            const float fk = static_cast<float>(thick < run + 1 ? thick : run + 1); // (a stem wider than the flag is long: as far as it goes)
            // Its outline, run a pixel into the stem so the two join with no seam where their soft edges meet.
            const float flag[10] = {lx(fs), ly(ft), lx(fs + 1.f), ly(ft), lx(fs + 1.f), ly(ft + fk - 1.f), lx(fs - fr - 1.f + fk), ly(ft + fr + 1.f), lx(fs - fr - 1.f), ly(ft + fr + 1.f)};
            smooth::polygon(renderer, flag, 5, color);
        }
        x += g.advance + spacing_;
    }
}

void Font::drawCentered(SDL_Renderer* renderer, float centerX, float y, const char* text, SDL_Color color) const {
    draw(renderer, centerX - width(text) / 2.f, y, text, color);
}

void Font::drawRight(SDL_Renderer* renderer, float rightX, float y, const char* text, SDL_Color color) const {
    draw(renderer, rightX - width(text), y, text, color);
}

std::vector<unsigned char> loadFontFile() {
    char* base = SDL_GetBasePath();
    const std::string root = base ? base : "";
    if (base) SDL_free(base);
    // Beside the program in the port; under assets/ when run from the build folder.
    const char* places[] = {"routed-gothic-narrow.ttf", "assets/fonts/routed-gothic-narrow.ttf",
                            "../assets/fonts/routed-gothic-narrow.ttf"};
    for (const char* place : places) {
        SDL_RWops* file = SDL_RWFromFile((root + place).c_str(), "rb");
        if (!file) continue;
        const Sint64 size = SDL_RWsize(file);
        std::vector<unsigned char> data(size > 0 ? static_cast<std::size_t>(size) : 0);
        const std::size_t got = data.empty() ? 0 : SDL_RWread(file, data.data(), 1, data.size());
        SDL_RWclose(file);
        if (got == data.size() && !data.empty()) return data;
    }
    return {};
}

} // namespace apotheca
