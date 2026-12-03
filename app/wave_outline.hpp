#pragma once
// A recording's outline on the phone (docs/plans/iphone-sharp-drawing.md, batch 5): above scale 1, the peaks drawn
// as smooth bands, a point every real pixel across, mirrored about the middle, in place of one 1x bar a peak. The
// outline climbs by parts of a pixel (no 2.5-pixel steps) and no dark seam opens where the bars' widths round down.
// At scale 1 the callers keep their own bars, the same to the pixel.
#include <SDL.h>

#include <cmath>
#include <vector>

#include "draw_scale.hpp"
#include "smooth_draw.hpp"

namespace apotheca {

// How a point between two peaks gets its height (open question 3 of the plan; the default taken, the owner's to
// change): Interpolated, a straight line from one peak to the next (smooth, but a lone spike is softened over its
// neighbours); Held, each peak flat across its own share (the 1x bars' outline, at the real pixels).
enum class WaveBetween { Interpolated, Held };
constexpr WaveBetween kWaveBetween = WaveBetween::Interpolated;

struct WaveBands { // kept from frame to frame: the app thread's alone, so a picture allocates nothing once warm
    std::vector<float> xs, tops, bottoms;
};
inline WaveBands& waveBands() {
    static WaveBands bands;
    return bands;
}

// `count` peaks across x .. x + w (logical), each `heightAt(i)` logical pixels tall (its whole height, about `mid`),
// in `colourAt(i)`. A run of one colour is one band; two runs meet at the same x, so no seam and no overlap.
template <class Height, class Colour>
void waveOutline(SDL_Renderer* r, int count, float x, float w, float mid, Height heightAt, Colour colourAt) {
    if (count <= 0 || w <= 0.f) return;
    WaveBands& b = waveBands();
    const int n = static_cast<int>(std::ceil(w * scaled::gPlace.scale)) + 1;
    const auto same = [](SDL_Color a, SDL_Color c) { return a.r == c.r && a.g == c.g && a.b == c.b && a.a == c.a; };
    const auto flush = [&](SDL_Color c) {
        if (b.xs.size() >= 2) smooth::band(r, b.xs.data(), b.tops.data(), b.bottoms.data(), static_cast<int>(b.xs.size()), c);
        b.xs.clear(), b.tops.clear(), b.bottoms.clear();
    };
    b.xs.clear(), b.tops.clear(), b.bottoms.clear();
    SDL_Color run = colourAt(0);
    for (int k = 0; k < n; ++k) {
        const float t = static_cast<float>(k) / static_cast<float>(n - 1), at = t * static_cast<float>(count);
        int i = static_cast<int>(at);
        i = i < 0 ? 0 : (i >= count ? count - 1 : i);
        float tall = heightAt(i);
        if (kWaveBetween == WaveBetween::Interpolated) { // between the middles of two peaks' shares
            const float f = at - 0.5f;
            int i0 = static_cast<int>(std::floor(f));
            const float part = f - static_cast<float>(i0);
            int i1 = i0 + 1;
            i0 = i0 < 0 ? 0 : (i0 >= count ? count - 1 : i0);
            i1 = i1 < 0 ? 0 : (i1 >= count ? count - 1 : i1);
            tall = heightAt(i0) + (heightAt(i1) - heightAt(i0)) * part;
        }
        const SDL_Color c = colourAt(i);
        const float px = x + t * w;
        if (!same(c, run)) { // the run ends here, and the next starts at the same x
            b.xs.push_back(px), b.tops.push_back(mid - tall / 2.f), b.bottoms.push_back(mid + tall / 2.f);
            flush(run);
            run = c;
        }
        b.xs.push_back(px), b.tops.push_back(mid - tall / 2.f), b.bottoms.push_back(mid + tall / 2.f);
    }
    flush(run);
}

} // namespace apotheca
