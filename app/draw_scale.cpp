#include "draw_scale.hpp"

#include <cmath>
#include <cstdlib>

#include "smooth_draw.hpp"

namespace apotheca {
namespace scaled {

int thinPixels(float scale) {
    const int t = static_cast<int>(std::ceil(scale - 1e-4f));
    return t < 1 ? 1 : t;
}

// (floor of v + 0.5, not lround: the same rounding on either side of 0, so a box moved by a whole
// number of logical pixels comes out the same shape wherever it is)
int edgeX(const Place& place, float x) { return place.x + static_cast<int>(std::floor(x * place.scale + 0.5f)); }
int edgeY(const Place& place, float y) { return place.y + static_cast<int>(std::floor(y * place.scale + 0.5f)); }

float logicalX(const Place& place, float realX) { return (realX - static_cast<float>(place.x)) / place.scale; }
float logicalY(const Place& place, float realY) { return (realY - static_cast<float>(place.y)) / place.scale; }

SDL_Rect rectFor(const Place& place, int x, int y, int w, int h) {
    // A side of 0 or less is drawn one pixel thick, as SDL's own fill draws it (a meter at nothing still
    // shows its hairline on the handheld), so it is a thin side here.
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    const int thin = thinPixels(place.scale);
    const int x0 = edgeX(place, static_cast<float>(x)), y0 = edgeY(place, static_cast<float>(y));
    // A small mark keeps its own size above scale 1 (ceil, as a thin line: never narrower than its edges' space).
    const auto own = [&](int side) { return static_cast<int>(std::ceil(static_cast<float>(side) * place.scale - 1e-4f)); };
    const bool marks = place.scale > 1.f;
    const int rw = w == 1 ? thin : marks && w <= kMarkMost ? own(w) : edgeX(place, static_cast<float>(x + w)) - x0;
    const int rh = h == 1 ? thin : marks && h <= kMarkMost ? own(h) : edgeY(place, static_cast<float>(y + h)) - y0;
    return {x0, y0, rw, rh};
}

int pitchPixels(const Place& place, int logical) { return static_cast<int>(std::lround(static_cast<float>(logical) * place.scale)); }

void fillAtPitch(SDL_Renderer* r, int x, int y, int w, int h, int stepX, int stepY, int count) {
    if (count <= 0) return;
    if (!sharp()) {
        for (int i = 0; i < count; ++i) fillRect(r, x + i * stepX, y + i * stepY, w, h);
        return;
    }
    // As many as fit, at the whole pitch, in the real span the 1x run covers (first box's start to last box's end), and
    // the set centred in it: a whole pitch runs a little long or short, so the count can be one or two off the 1x one.
    const SDL_Rect first = rectFor(gPlace, x, y, w, h), last = rectFor(gPlace, x + (count - 1) * stepX, y + (count - 1) * stepY, w, h);
    const int px = pitchPixels(gPlace, stepX), py = pitchPixels(gPlace, stepY);
    const int along = px > py ? px : py, size = px > py ? first.w : first.h;
    const int span = px > py ? last.x + last.w - first.x : last.y + last.h - first.y;
    int n = along > 0 ? (span - size) / along + 1 : 1;
    if (n > count) n = count;
    const int shift = (span - ((n - 1) * along + size)) / 2;
    for (int i = 0; i < n; ++i) {
        const SDL_Rect rect = {first.x + i * px + (px > py ? shift : 0), first.y + i * py + (px > py ? 0 : shift), first.w, first.h};
        SDL_RenderFillRect(r, &rect);
    }
}

void fillRect(SDL_Renderer* r, int x, int y, int w, int h) {
    if (gPlace.plain()) {
        SDL_Rect rect = {x, y, w, h};
        SDL_RenderFillRect(r, &rect);
        return;
    }
    const SDL_Rect rect = rectFor(gPlace, x, y, w, h);
    SDL_RenderFillRect(r, &rect);
}

void fillRects(SDL_Renderer* r, const SDL_Rect* rects, int count) {
    if (gPlace.plain()) {
        SDL_RenderFillRects(r, rects, count);
        return;
    }
    constexpr int kAtOnce = 256;
    SDL_Rect real[kAtOnce];
    int held = 0;
    for (int i = 0; i < count; ++i) {
        real[held++] = rectFor(gPlace, rects[i].x, rects[i].y, rects[i].w, rects[i].h);
        if (held == kAtOnce) SDL_RenderFillRects(r, real, held), held = 0;
    }
    if (held) SDL_RenderFillRects(r, real, held);
}

void drawRect(SDL_Renderer* r, int x, int y, int w, int h) {
    if (gPlace.plain()) {
        SDL_Rect rect = {x, y, w, h};
        SDL_RenderDrawRect(r, &rect);
        return;
    }
    if (w <= 0 || h <= 0) return;
    const SDL_Rect outer = rectFor(gPlace, x, y, w, h);
    const int t = thinPixels(gPlace.scale);
    if (outer.w <= 2 * t || outer.h <= 2 * t) {
        SDL_RenderFillRect(r, &outer);
        return;
    }
    // Four sides, none over another (a shade drawn as an outline is the same shade all round).
    const SDL_Rect sides[4] = {{outer.x, outer.y, outer.w, t},
                               {outer.x, outer.y + outer.h - t, outer.w, t},
                               {outer.x, outer.y + t, t, outer.h - 2 * t},
                               {outer.x + outer.w - t, outer.y + t, t, outer.h - 2 * t}};
    SDL_RenderFillRects(r, sides, 4);
}

void line(SDL_Renderer* r, int x1, int y1, int x2, int y2) {
    if (gPlace.plain()) {
        SDL_RenderDrawLine(r, x1, y1, x2, y2);
        return;
    }
    if (x1 == x2 && y1 == y2) return; // (SDL's own draws nothing for a line of no length: the top bar's arrows' tips)
    if (x1 == x2 || y1 == y2) { // along an axis: the logical pixels it covers, as a box
        const int x = x1 < x2 ? x1 : x2, y = y1 < y2 ? y1 : y2;
        const SDL_Rect rect = rectFor(gPlace, x, y, std::abs(x2 - x1) + 1, std::abs(y2 - y1) + 1);
        SDL_RenderFillRect(r, &rect);
        return;
    }
    // Slanted, above scale 1: a smooth stroke from the middle of the first logical pixel to the middle of the last,
    // thin pixels wide, its ends half a pixel on (to the far side of the end pixels, as the 1x line covers them).
    const float s = gPlace.scale;
    if (sharp()) {
        const float xy[4] = {x1 + 0.5f, y1 + 0.5f, x2 + 0.5f, y2 + 0.5f};
        polyline(r, xy, 2, static_cast<float>(thinPixels(s)) / s, 0.5f);
        return;
    }
    // Slanted, at scale 1 moved: from the middle of the first logical pixel to the middle of the last, thin pixels
    // thick across its run (a mostly level line is thickened up and down).
    const int ax = gPlace.x + static_cast<int>(std::floor((x1 + 0.5f) * s)), ay = gPlace.y + static_cast<int>(std::floor((y1 + 0.5f) * s));
    const int bx = gPlace.x + static_cast<int>(std::floor((x2 + 0.5f) * s)), by = gPlace.y + static_cast<int>(std::floor((y2 + 0.5f) * s));
    const int t = thinPixels(s);
    const bool level = std::abs(bx - ax) >= std::abs(by - ay);
    for (int k = -(t - 1) / 2; k <= t / 2; ++k) {
        if (level) SDL_RenderDrawLine(r, ax, ay + k, bx, by + k);
        else SDL_RenderDrawLine(r, ax + k, ay, bx + k, by);
    }
}

void polyline(SDL_Renderer* r, const float* xy, int count, float width, float cap) {
    if (sharp()) {
        SDL_Color c = {255, 255, 255, 255};
        SDL_GetRenderDrawColor(r, &c.r, &c.g, &c.b, &c.a);
        smooth::polyline(r, xy, count, width, c, cap);
        return;
    }
    for (int i = 0; i + 1 < count; ++i)
        line(r, static_cast<int>(std::floor(xy[2 * i])), static_cast<int>(std::floor(xy[2 * i + 1])), static_cast<int>(std::floor(xy[2 * i + 2])),
             static_cast<int>(std::floor(xy[2 * i + 3])));
}

void fillReal(SDL_Renderer* r, int x, int y, int w, int h) {
    SDL_Rect rect = {x, y, w, h};
    SDL_RenderFillRect(r, &rect);
}

} // namespace scaled
} // namespace apotheca
