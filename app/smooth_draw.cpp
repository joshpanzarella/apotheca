#include "smooth_draw.hpp"

#include <cmath>
#include <vector>

#include "draw_scale.hpp"

// SDL_Vertex and SDL_RenderGeometry came in SDL 2.0.18; the handheld's sysroot has 2.0.10. The handheld draws at
// scale 1 only, where nothing here is ever called, so on an older SDL a shape is simply not drawn (the type is
// stood in for so the rest still compiles).
#if !SDL_VERSION_ATLEAST(2, 0, 18)
struct SDL_Vertex {
    SDL_FPoint position;
    SDL_Color color;
    SDL_FPoint tex_coord;
};
#endif

namespace apotheca {
namespace smooth {

namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kFeather = 0.5f; // real pixels either side of an edge: the edge fades over one pixel
unsigned long gShapes = 0;

float realX(float x) { return static_cast<float>(scaled::gPlace.x) + x * scaled::gPlace.scale; }
float realY(float y) { return static_cast<float>(scaled::gPlace.y) + y * scaled::gPlace.scale; }

SDL_Vertex vertex(float x, float y, SDL_Color c, float alpha) {
    SDL_Vertex v;
    v.position = {x, y};
    v.color = c;
    const float a = alpha < 0.f ? 0.f : (alpha > 1.f ? 1.f : alpha);
    v.color.a = static_cast<Uint8>(std::lround(static_cast<float>(c.a) * a));
    v.tex_coord = {0.f, 0.f};
    return v;
}

// The renderer's blend mode is what the shapes' see-through edges need; put back as it was.
void put(SDL_Renderer* r, const std::vector<SDL_Vertex>& v, const std::vector<int>& i) {
    if (v.empty() || i.empty()) return;
    SDL_BlendMode was = SDL_BLENDMODE_NONE;
    SDL_GetRenderDrawBlendMode(r, &was);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
#if SDL_VERSION_ATLEAST(2, 0, 18)
    SDL_RenderGeometry(r, nullptr, v.data(), static_cast<int>(v.size()), i.data(), static_cast<int>(i.size()));
#endif
    SDL_SetRenderDrawBlendMode(r, was);
    ++gShapes;
}

// Two triangles over the quad a b c d (in order round it).
void quad(std::vector<int>& i, int a, int b, int c, int d) {
    i.push_back(a), i.push_back(b), i.push_back(c);
    i.push_back(a), i.push_back(c), i.push_back(d);
}

} // namespace

unsigned long shapesDrawn() { return gShapes; }

void arc(SDL_Renderer* r, float cx, float cy, float inner, float outer, float from, float to, SDL_Color colour) {
    if (to <= from || outer <= inner) return;
    const float s = scaled::gPlace.scale;
    const float x = realX(cx), y = realY(cy), in = inner * s, out = outer * s;
    // Four radii a slice: faded, full, full, faded. A ring thinner than its two feathers is fainter, not thinner.
    const float width = out - in, cover = width < 2.f * kFeather ? width / (2.f * kFeather) : 1.f;
    const float mid = (in + out) / 2.f;
    const float radii[4] = {in - kFeather, width < 2.f * kFeather ? mid : in + kFeather,
                            width < 2.f * kFeather ? mid : out - kFeather, out + kFeather};
    const float alphas[4] = {0.f, cover, cover, 0.f};
    // A slice every 2 real pixels round the outside; the ends fade over one pixel along the ring.
    const float a0 = from * kPi / 180.f, a1 = to * kPi / 180.f, endFade = kFeather / (mid > 1.f ? mid : 1.f);
    int slices = static_cast<int>(std::ceil((a1 - a0) * (out + kFeather) / 2.f));
    slices = slices < 2 ? 2 : (slices > 720 ? 720 : slices);
    std::vector<SDL_Vertex> v;
    std::vector<int> idx;
    v.reserve(static_cast<std::size_t>(slices + 3) * 4);
    const auto ring = [&](float a, float fade) {
        const float c = std::cos(a), sn = std::sin(a);
        for (int k = 0; k < 4; ++k) v.push_back(vertex(x + radii[k] * c, y + radii[k] * sn, colour, alphas[k] * fade));
    };
    ring(a0 - endFade, 0.f);
    for (int k = 0; k <= slices; ++k) ring(a0 + (a1 - a0) * static_cast<float>(k) / static_cast<float>(slices), 1.f);
    ring(a1 + endFade, 0.f);
    const int rings = static_cast<int>(v.size() / 4);
    for (int k = 0; k + 1 < rings; ++k)
        for (int b = 0; b < 3; ++b) quad(idx, k * 4 + b, k * 4 + b + 1, (k + 1) * 4 + b + 1, (k + 1) * 4 + b);
    put(r, v, idx);
}

void stroke(SDL_Renderer* r, float x0, float y0, float x1, float y1, float width, SDL_Color colour) {
    const float s = scaled::gPlace.scale;
    const float ax = realX(x0), ay = realY(y0), bx = realX(x1), by = realY(y1);
    const float dx = bx - ax, dy = by - ay, length = std::sqrt(dx * dx + dy * dy);
    if (length < 1e-3f) return;
    const float ux = dx / length, uy = dy / length, nx = -uy, ny = ux; // along it, and across it
    const float half = width * s / 2.f;
    const float cover = half < kFeather ? half / kFeather : 1.f;
    const float core = half < kFeather ? 0.f : half - kFeather, edge = half < kFeather ? kFeather : half + kFeather;
    // Inside: full; outside: faded. Each a box round the line, the ends feathered along it as the sides across it.
    const float in = length / 2.f < kFeather ? length / 2.f : kFeather;
    const float sx = ax + ux * in, sy = ay + uy * in, ex = bx - ux * in, ey = by - uy * in;                     // the core's ends
    const float fx = ax - ux * kFeather, fy = ay - uy * kFeather, gx = bx + ux * kFeather, gy = by + uy * kFeather; // the edge's
    std::vector<SDL_Vertex> v = {vertex(sx - nx * core, sy - ny * core, colour, cover), vertex(ex - nx * core, ey - ny * core, colour, cover),
                                 vertex(ex + nx * core, ey + ny * core, colour, cover), vertex(sx + nx * core, sy + ny * core, colour, cover),
                                 vertex(fx - nx * edge, fy - ny * edge, colour, 0.f),   vertex(gx - nx * edge, gy - ny * edge, colour, 0.f),
                                 vertex(gx + nx * edge, gy + ny * edge, colour, 0.f),   vertex(fx + nx * edge, fy + ny * edge, colour, 0.f)};
    std::vector<int> idx;
    quad(idx, 0, 1, 2, 3);
    quad(idx, 4, 5, 1, 0);
    quad(idx, 1, 5, 6, 2);
    quad(idx, 2, 6, 7, 3);
    quad(idx, 3, 7, 4, 0);
    put(r, v, idx);
}

void disc(SDL_Renderer* r, float cx, float cy, float radius, SDL_Color colour) {
    const float s = scaled::gPlace.scale;
    const float x = realX(cx), y = realY(cy), rad = radius * s;
    if (rad <= 0.f) return;
    const float cover = rad < kFeather ? rad / kFeather : 1.f;
    const float core = rad < kFeather ? 0.f : rad - kFeather, edge = rad + kFeather;
    int slices = static_cast<int>(std::ceil(2.f * kPi * edge / 2.f));
    slices = slices < 12 ? 12 : (slices > 720 ? 720 : slices);
    std::vector<SDL_Vertex> v;
    std::vector<int> idx;
    v.push_back(vertex(x, y, colour, cover));
    for (int k = 0; k < slices; ++k) {
        const float a = 2.f * kPi * static_cast<float>(k) / static_cast<float>(slices);
        v.push_back(vertex(x + core * std::cos(a), y + core * std::sin(a), colour, cover));
        v.push_back(vertex(x + edge * std::cos(a), y + edge * std::sin(a), colour, 0.f));
    }
    for (int k = 0; k < slices; ++k) {
        const int a = 1 + 2 * k, b = 1 + 2 * ((k + 1) % slices);
        idx.push_back(0), idx.push_back(a), idx.push_back(b);
        quad(idx, a, a + 1, b + 1, b);
    }
    put(r, v, idx);
}

} // namespace smooth
} // namespace apotheca
