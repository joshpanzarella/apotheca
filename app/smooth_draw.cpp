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

namespace {
// The outline of a box with round corners, `offset` real pixels out from its edge (in, below 0), as points round it
// (clockwise on the screen). A corner whose radius comes to nothing is a sharp corner, its points all at it.
void roundPath(std::vector<SDL_Vertex>& v, float x0, float y0, float x1, float y1, float radius, float offset, SDL_Color c, float alpha, int perCorner) {
    const float cx[4] = {x1 - radius, x1 - radius, x0 + radius, x0 + radius}, cy[4] = {y0 + radius, y1 - radius, y1 - radius, y0 + radius};
    const float start[4] = {-0.5f * kPi, 0.f, 0.5f * kPi, kPi};
    const float rad = radius + offset;
    for (int k = 0; k < 4; ++k) {
        if (rad <= 0.f) { // (the corner itself, moved in along both sides)
            const float sx = k == 0 || k == 1 ? 1.f : -1.f, sy = k == 1 || k == 2 ? 1.f : -1.f;
            for (int j = 0; j <= perCorner; ++j) v.push_back(vertex(cx[k] + sx * rad, cy[k] + sy * rad, c, alpha));
            continue;
        }
        for (int j = 0; j <= perCorner; ++j) {
            const float a = start[k] + 0.5f * kPi * static_cast<float>(j) / static_cast<float>(perCorner);
            v.push_back(vertex(cx[k] + rad * std::cos(a), cy[k] + rad * std::sin(a), c, alpha));
        }
    }
}
// Bands between rings of the same number of points `n`, one after another in the vertices from `first`.
void bands(std::vector<int>& idx, int first, int rings, int n) {
    for (int k = 0; k + 1 < rings; ++k)
        for (int j = 0; j < n; ++j) {
            const int a = first + k * n + j, b = first + k * n + (j + 1) % n;
            quad(idx, a, b, b + n, a + n);
        }
}
struct Box {
    float x0, y0, x1, y1, radius;
    int perCorner;
};
Box realBox(float x, float y, float w, float h, float radius) {
    const float s = scaled::gPlace.scale;
    Box b{realX(x), realY(y), realX(x + w), realY(y + h), radius * s, 1};
    const float most = (b.x1 - b.x0 < b.y1 - b.y0 ? b.x1 - b.x0 : b.y1 - b.y0) / 2.f;
    if (b.radius > most) b.radius = most;
    if (b.radius < 0.f) b.radius = 0.f;
    b.perCorner = static_cast<int>(std::ceil(0.5f * kPi * (b.radius + kFeather) / 2.f)); // a point every 2 real pixels
    b.perCorner = b.perCorner < 1 ? 1 : (b.perCorner > 64 ? 64 : b.perCorner);
    return b;
}
} // namespace

void roundRect(SDL_Renderer* r, float x, float y, float w, float h, float radius, SDL_Color colour) {
    if (w <= 0.f || h <= 0.f) return;
    const Box b = realBox(x, y, w, h, radius);
    std::vector<SDL_Vertex> v;
    std::vector<int> idx;
    const int n = 4 * (b.perCorner + 1);
    v.push_back(vertex((b.x0 + b.x1) / 2.f, (b.y0 + b.y1) / 2.f, colour, 1.f)); // the middle: a fan to the inner ring
    roundPath(v, b.x0, b.y0, b.x1, b.y1, b.radius, -kFeather, colour, 1.f, b.perCorner);
    roundPath(v, b.x0, b.y0, b.x1, b.y1, b.radius, kFeather, colour, 0.f, b.perCorner);
    for (int j = 0; j < n; ++j) idx.push_back(0), idx.push_back(1 + j), idx.push_back(1 + (j + 1) % n);
    bands(idx, 1, 2, n);
    put(r, v, idx);
}

void roundFrame(SDL_Renderer* r, float x, float y, float w, float h, float radius, float thickness, SDL_Color colour) {
    if (w <= 0.f || h <= 0.f || thickness <= 0.f) return;
    const Box b = realBox(x, y, w, h, radius);
    const float t = thickness * scaled::gPlace.scale;
    const float cover = t < 2.f * kFeather ? t / (2.f * kFeather) : 1.f;
    const float outer = t < 2.f * kFeather ? -t / 2.f : -kFeather, inner = t < 2.f * kFeather ? -t / 2.f : -t + kFeather;
    std::vector<SDL_Vertex> v;
    std::vector<int> idx;
    const int n = 4 * (b.perCorner + 1);
    roundPath(v, b.x0, b.y0, b.x1, b.y1, b.radius, kFeather, colour, 0.f, b.perCorner);
    roundPath(v, b.x0, b.y0, b.x1, b.y1, b.radius, outer, colour, cover, b.perCorner);
    roundPath(v, b.x0, b.y0, b.x1, b.y1, b.radius, inner, colour, cover, b.perCorner);
    roundPath(v, b.x0, b.y0, b.x1, b.y1, b.radius, -t - kFeather, colour, 0.f, b.perCorner);
    bands(idx, 0, 4, n);
    put(r, v, idx);
}

void glow(SDL_Renderer* r, float cx, float cy, float radius, SDL_Color colour, float alpha) {
    const float s = scaled::gPlace.scale;
    const float x = realX(cx), y = realY(cy), rad = radius * s;
    if (rad <= 0.f || !(alpha > 0.f)) return;
    int slices = static_cast<int>(std::ceil(2.f * kPi * rad / 3.f));
    slices = slices < 16 ? 16 : (slices > 360 ? 360 : slices);
    // Rings a quarter of the way apart: the light falls off as (1 - d)^2, to nothing at the edge.
    constexpr int kRings = 4;
    std::vector<SDL_Vertex> v;
    std::vector<int> idx;
    v.push_back(vertex(x, y, colour, alpha));
    for (int ring = 1; ring <= kRings; ++ring) {
        const float d = static_cast<float>(ring) / kRings, a = alpha * (1.f - d) * (1.f - d);
        for (int k = 0; k < slices; ++k) {
            const float ang = 2.f * kPi * static_cast<float>(k) / static_cast<float>(slices);
            v.push_back(vertex(x + rad * d * std::cos(ang), y + rad * d * std::sin(ang), colour, a));
        }
    }
    for (int k = 0; k < slices; ++k) idx.push_back(0), idx.push_back(1 + k), idx.push_back(1 + (k + 1) % slices);
    bands(idx, 1, kRings, slices);
    put(r, v, idx);
}

void polygon(SDL_Renderer* r, const float* xy, int count, SDL_Color colour) {
    if (count < 3) return;
    // Its middle, and each corner moved half a feather in and half out along the corner's own bisector.
    float mx = 0.f, my = 0.f;
    for (int i = 0; i < count; ++i) mx += realX(xy[2 * i]), my += realY(xy[2 * i + 1]);
    mx /= static_cast<float>(count), my /= static_cast<float>(count);
    std::vector<SDL_Vertex> v;
    std::vector<int> idx;
    v.push_back(vertex(mx, my, colour, 1.f));
    for (int ring = 0; ring < 2; ++ring)
        for (int i = 0; i < count; ++i) {
            const int a = (i + count - 1) % count, b = (i + 1) % count;
            const float px = realX(xy[2 * i]), py = realY(xy[2 * i + 1]);
            // The outward normals of the two sides at this corner (outward: away from the middle).
            float n[2][2];
            const float ends[2][2] = {{realX(xy[2 * a]), realY(xy[2 * a + 1])}, {realX(xy[2 * b]), realY(xy[2 * b + 1])}};
            for (int k = 0; k < 2; ++k) {
                const float dx = px - ends[k][0], dy = py - ends[k][1], len = std::sqrt(dx * dx + dy * dy);
                float nx = len > 0.f ? -dy / len : 0.f, ny = len > 0.f ? dx / len : 0.f;
                if (nx * ((px + ends[k][0]) / 2.f - mx) + ny * ((py + ends[k][1]) / 2.f - my) < 0.f) nx = -nx, ny = -ny;
                n[k][0] = nx, n[k][1] = ny;
            }
            float bx = n[0][0] + n[1][0], by = n[0][1] + n[1][1];
            const float dot = bx * n[0][0] + by * n[0][1]; // the bisector made long enough to move each side by the feather
            if (dot > 1e-4f) bx /= dot, by /= dot;
            const float d = ring == 0 ? -kFeather : kFeather;
            v.push_back(vertex(px + bx * d, py + by * d, colour, ring == 0 ? 1.f : 0.f));
        }
    for (int i = 0; i < count; ++i) idx.push_back(0), idx.push_back(1 + i), idx.push_back(1 + (i + 1) % count);
    bands(idx, 1, 2, count);
    put(r, v, idx);
}

void polyline(SDL_Renderer* r, const float* xy, int count, float width, SDL_Color colour) {
    if (count < 2) return;
    const float s = scaled::gPlace.scale;
    const float half = width * s / 2.f;
    const float cover = half < kFeather ? half / kFeather : 1.f;
    const float core = half < kFeather ? 0.f : half - kFeather, edge = half < kFeather ? kFeather : half + kFeather;
    std::vector<SDL_Vertex> v;
    std::vector<int> idx;
    v.reserve(static_cast<std::size_t>(count) * 8);
    for (int i = 0; i + 1 < count; ++i) {
        const float ax = realX(xy[2 * i]), ay = realY(xy[2 * i + 1]), bx = realX(xy[2 * i + 2]), by = realY(xy[2 * i + 3]);
        const float dx = bx - ax, dy = by - ay, length = std::sqrt(dx * dx + dy * dy);
        if (length < 1e-3f) continue;
        const float ux = dx / length, uy = dy / length, nx = -uy, ny = ux;
        // Each piece runs a feather past its ends, so the joins close; its sides feathered as a stroke's.
        const float fx = ax - ux * kFeather, fy = ay - uy * kFeather, gx = bx + ux * kFeather, gy = by + uy * kFeather;
        const int o = static_cast<int>(v.size());
        v.push_back(vertex(fx - nx * core, fy - ny * core, colour, cover)), v.push_back(vertex(gx - nx * core, gy - ny * core, colour, cover));
        v.push_back(vertex(gx + nx * core, gy + ny * core, colour, cover)), v.push_back(vertex(fx + nx * core, fy + ny * core, colour, cover));
        v.push_back(vertex(fx - nx * edge, fy - ny * edge, colour, 0.f)), v.push_back(vertex(gx - nx * edge, gy - ny * edge, colour, 0.f));
        v.push_back(vertex(gx + nx * edge, gy + ny * edge, colour, 0.f)), v.push_back(vertex(fx + nx * edge, fy + ny * edge, colour, 0.f));
        quad(idx, o, o + 1, o + 2, o + 3);
        quad(idx, o + 4, o + 5, o + 1, o);
        quad(idx, o + 3, o + 2, o + 6, o + 7);
    }
    put(r, v, idx);
}

} // namespace smooth
} // namespace apotheca
