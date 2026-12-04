// The alchemical symbols on PADS' melodic pads (alchemy.hpp).

#include "alchemy.hpp"

#include <cmath>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>

#include "draw_scale.hpp"
#include "smooth_draw.hpp"

namespace apotheca {
namespace alchemy {

namespace {

constexpr float kPi = 3.14159265f;

struct Pt {
    float x, y;
};
// A symbol: strokes (each a line through its points; a closed one comes back to its first) and filled dots.
struct Shape {
    std::vector<std::vector<Pt>> strokes;
    struct Dot {
        float x, y, r;
    };
    std::vector<Dot> dots;

    void line(float x0, float y0, float x1, float y1) { strokes.push_back({{x0, y0}, {x1, y1}}); }
    void path(std::initializer_list<Pt> p, bool closed = false) {
        strokes.emplace_back(p);
        if (closed) strokes.back().push_back(strokes.back().front());
    }
    // An arc from angle `from` to `to` (radians, y down: increasing turns clockwise on the screen).
    void arc(float cx, float cy, float rad, float from, float to) {
        std::vector<Pt> p;
        const int n = 8 + static_cast<int>(std::fabs(to - from) / (2.f * kPi) * 56.f);
        for (int i = 0; i <= n; ++i) {
            const float a = from + (to - from) * static_cast<float>(i) / static_cast<float>(n);
            p.push_back({cx + rad * std::cos(a), cy + rad * std::sin(a)});
        }
        strokes.push_back(p);
    }
    void circle(float cx, float cy, float rad) {
        arc(cx, cy, rad, 0.f, 2.f * kPi);
        strokes.back().back() = strokes.back().front(); // closed exactly: a loop, no ends
    }
    // A cubic curve, appended to the last stroke (which it continues from) or begun at (x0, y0).
    void curve(Pt p0, Pt c0, Pt c1, Pt p1, bool continues = false) {
        if (!continues) strokes.push_back({p0});
        std::vector<Pt>& s = strokes.back();
        for (int i = 1; i <= 16; ++i) {
            const float t = static_cast<float>(i) / 16.f, u = 1.f - t;
            s.push_back({u * u * u * p0.x + 3 * u * u * t * c0.x + 3 * u * t * t * c1.x + t * t * t * p1.x,
                         u * u * u * p0.y + 3 * u * u * t * c0.y + 3 * u * t * t * c1.y + t * t * t * p1.y});
        }
    }
    void dot(float x, float y, float r) { dots.push_back({x, y, r}); }
};

const char* const kNames[kSymbols] = {"SOL",       "LUNA",       "MERCURY",     "VENUS",     "MARS",         "JUPITER",     "SATURN",
                                      "FIRE",      "WATER",      "AIR",         "EARTH",     "QUINTESSENCE", "PENTAGRAM",   "AMALGAM",
                                      "ANKH",      "EYE",        "OUROBOROS",   "TRISKELE",  "CADUCEUS",     "YIN YANG",    "CINNABAR",
                                      "SULFUR",    "SALT",       "ANTIMONY",    "PHOSPHORUS", "ARSENIC",     "PLATINUM",    "VINEGAR",
                                      "SALTPETER", "VITRIOL",    "NITRE",       "ALUM",      "OIL OF VITRIOL", "SAL AMMONIAC", "SPIRIT",
                                      "OIL",       "AQUA VITAE", "EARTH OF FIRE", "TARTAR",  "LEVIATHAN"};

// The forty, as the plugin draws them (its numbers: the owner's design), on -1..1.
Shape shapeOf(int id) {
    Shape s;
    const auto fire = [&] { s.path({{0, -1}, {-0.8f, 0.6f}, {0.8f, 0.6f}}, true); };
    const auto water = [&] { s.path({{0, 1}, {-0.8f, -0.6f}, {0.8f, -0.6f}}, true); };
    switch (id) {
    case 0: s.circle(0, 0, 1), s.dot(0, 0, 0.3f); break;                       // Sol
    case 1: s.arc(0, 0, 1, 0.3f * kPi, 1.7f * kPi); break;                    // Luna
    case 2:                                                                    // Mercury
        s.circle(0, -0.3f, 0.4f);
        s.path({{-0.6f, -0.8f}, {0, -0.6f}, {0.6f, -0.8f}});
        s.line(0, 0.2f, 0, 0.8f), s.line(-0.3f, 0.5f, 0.3f, 0.5f);
        break;
    case 3: s.circle(0, -0.3f, 0.5f), s.line(0, 0.2f, 0, 0.8f), s.line(-0.3f, 0.5f, 0.3f, 0.5f); break; // Venus
    case 4:                                                                                               // Mars
        s.circle(-0.2f, 0.2f, 0.4f);
        s.path({{0.2f, -0.2f}, {0.7f, -0.7f}, {0.4f, -0.7f}});
        s.line(0.7f, -0.7f, 0.7f, -0.4f);
        break;
    case 5: s.line(-0.6f, 0, 0.2f, 0), s.line(0, -0.6f, 0, 0.6f), s.arc(0.4f, -0.3f, 0.3f, 0.5f * kPi, -0.5f * kPi); break; // Jupiter
    case 6: s.line(-0.2f, 0, 0.6f, 0), s.line(0, -0.6f, 0, 0.6f), s.arc(-0.4f, -0.3f, 0.3f, 1.5f * kPi, 0.5f * kPi); break; // Saturn
    case 7: fire(); break;
    case 8: water(); break;
    case 9: fire(), s.line(-0.4f, 0, 0.4f, 0); break;   // Air
    case 10: water(), s.line(-0.4f, 0, 0.4f, 0); break; // Earth
    case 11: s.circle(-0.3f, 0, 0.4f), s.circle(0.3f, 0, 0.4f); break; // Quintessence
    case 12: {                                                          // Pentagram
        std::vector<Pt> p;
        for (int i = 0; i <= 5; ++i) {
            const float a = static_cast<float>((i * 2) % 5) * 2.f * kPi / 5.f - kPi / 2.f;
            p.push_back({std::cos(a), std::sin(a)});
        }
        s.strokes.push_back(p);
        break;
    }
    case 13: // Amalgam
        s.circle(0, -0.2f, 0.4f);
        s.line(-0.6f, -0.2f, 0.6f, -0.2f), s.line(0, 0.2f, 0, 0.9f), s.line(-0.3f, 0.6f, 0.3f, 0.6f);
        break;
    case 14: s.line(0, -0.2f, 0, 1), s.line(-0.5f, 0.2f, 0.5f, 0.2f), s.arc(0, -0.4f, 0.3f, 0, kPi); break; // Ankh
    case 15:                                                                                                  // Eye
        s.curve({-0.8f, 0}, {-0.8f, -0.5f}, {0.8f, -0.5f}, {0.8f, 0});
        s.curve({0.8f, 0}, {0.8f, 0.5f}, {-0.8f, 0.5f}, {-0.8f, 0}, true);
        s.dot(0, 0, 0.2f);
        s.line(-0.3f, 0.2f, -0.3f, 0.8f);
        break;
    case 16: s.circle(0, 0, 0.8f), s.circle(0.8f, 0, 0.15f), s.line(0.65f, 0, 0.5f, 0); break; // Ouroboros
    case 17:                                                                                    // Triskele
        for (int i = 0; i < 3; ++i) {
            std::vector<Pt> p{{0, 0}};
            for (int j = 1; j <= 8; ++j) {
                const float t = static_cast<float>(j) / 8.f, a = static_cast<float>(i) * 2.f * kPi / 3.f + t * kPi;
                p.push_back({std::cos(a) * t, std::sin(a) * t});
            }
            s.strokes.push_back(p);
        }
        break;
    case 18: // Caduceus
        s.line(0, -1, 0, 1);
        s.curve({0, -0.6f}, {-0.4f, -0.2f}, {-0.4f, 0.2f}, {0, 0.6f});
        s.curve({0, -0.6f}, {0.4f, -0.2f}, {0.4f, 0.2f}, {0, 0.6f});
        s.path({{-0.3f, -0.8f}, {0, -0.6f}, {0.3f, -0.8f}});
        break;
    case 19: // Yin Yang: the ring, the S through it, a dot and a ring in its halves
        s.circle(0, 0, 1);
        s.arc(0, -0.5f, 0.5f, -0.5f * kPi, 0.5f * kPi);
        s.arc(0, 0.5f, 0.5f, -0.5f * kPi, -1.5f * kPi);
        s.dot(0, -0.5f, 0.15f);
        s.circle(0, 0.5f, 0.15f);
        break;
    case 20: // Cinnabar
        s.circle(0, 0.2f, 0.5f);
        s.line(-0.35f, -0.15f, 0.35f, 0.55f), s.line(-0.35f, 0.55f, 0.35f, -0.15f);
        s.line(0, -0.3f, 0, -0.9f), s.line(-0.3f, -0.6f, 0.3f, -0.6f);
        break;
    case 21: s.path({{0, -0.5f}, {-0.6f, 0.1f}, {0.6f, 0.1f}}, true), s.line(0, 0.1f, 0, 0.8f), s.line(-0.3f, 0.45f, 0.3f, 0.45f); break; // Sulfur
    case 22: s.circle(0, 0, 0.6f), s.line(-0.8f, 0, 0.8f, 0); break;                                   // Salt
    case 23: s.circle(0, -0.4f, 0.3f), s.line(0, -0.1f, 0, 1); break;                                  // Antimony
    case 24: s.line(0, -1, 0, 1), s.line(-0.6f, 0, 0.6f, 0); break;                                    // Phosphorus
    case 25: s.line(-0.6f, 0.6f, 0.6f, -0.6f), s.line(-0.6f, -0.6f, 0.6f, 0.6f); break;               // Arsenic
    case 26: s.circle(0.2f, 0, 0.5f), s.arc(-0.2f, 0, 0.6f, 0.2f * kPi, 1.8f * kPi); break;          // Platinum
    case 27:                                                                                           // Vinegar
        s.path({{0, -0.8f}, {-0.6f, 0.4f}, {0.6f, 0.4f}}, true);
        s.line(-0.7f, 0, 0.7f, 0);
        s.arc(0, 0.2f, 0.9f, kPi, 0);
        break;
    case 28: s.circle(0, 0, 1), s.line(-0.8f, 0, 0.8f, 0); break;                                       // Saltpeter
    case 29: s.circle(0, 0, 1), s.dot(0, 0, 0.22f), s.line(0, -1, 0, 1), s.line(-1, 0, 1, 0); break;    // Vitriol
    case 30: s.path({{0, -0.75f}, {0.75f, 0.75f}, {-0.75f, 0.75f}}, true); break;                       // Nitre
    case 31: s.line(-1, -1, 1, 1), s.line(1, -1, -1, 1); break;                                         // Alum
    case 32: s.line(0, -0.6f, 0, 0.6f), s.line(-0.6f, 0, 0.6f, 0); break;                               // Oil of vitriol
    case 33: s.circle(0, 0, 1), s.line(-0.4f, -1, -0.4f, 1), s.line(0.4f, -1, 0.4f, 1); break;          // Sal Ammoniac
    case 34: {                                                                                          // Spirit
        std::vector<Pt> p;
        for (int i = 0; i <= 40; ++i) {
            const float t = static_cast<float>(i) / 40.f, a = -kPi / 2.f + t * 4.f * kPi;
            p.push_back({t * std::cos(a), t * std::sin(a)});
        }
        s.strokes.push_back(p);
        break;
    }
    case 35: // Oil
        s.curve({0, -1}, {0.8f, -0.3f}, {0.8f, 0.6f}, {0, 0.9f});
        s.curve({0, 0.9f}, {-0.8f, 0.6f}, {-0.8f, -0.3f}, {0, -1}, true);
        break;
    case 36: s.circle(0, 0, 1), s.path({{0, -0.65f}, {0.65f, 0.65f}, {-0.65f, 0.65f}}, true); break; // Aqua Vitae
    case 37: s.path({{-1, -1}, {1, -1}, {1, 1}, {-1, 1}}, true), water(); break;                       // Earth of Fire
    case 38: s.path({{-1, -0.2f}, {-0.5f, 0.5f}, {0, -0.2f}, {0.5f, 0.5f}, {1, -0.2f}}); break;        // Tartar
    case 39: {                                                                                         // Leviathan Cross
        s.line(0, -0.8f, 0, 0.4f), s.line(-0.6f, -0.2f, 0.6f, -0.2f), s.line(-0.4f, -0.5f, 0.4f, -0.5f);
        std::vector<Pt> p;
        for (int i = 0; i <= 48; ++i) {
            const float t = static_cast<float>(i) / 48.f * 2.f * kPi, d = 1.f + std::cos(t) * std::cos(t);
            p.push_back({0.4f * std::sin(t) / d, 0.6f + 0.2f * std::sin(t) * std::cos(t) / d});
        }
        s.strokes.push_back(p);
        break;
    }
    default: break;
    }
    return s;
}

// ---- scale 1: the pixels, worked out once a symbol and size --------------------------------------------------------

float segmentDistance(float px, float py, Pt a, Pt b) {
    const float dx = b.x - a.x, dy = b.y - a.y, len = dx * dx + dy * dy;
    float t = len > 0.f ? ((px - a.x) * dx + (py - a.y) * dy) / len : 0.f;
    t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    const float ex = a.x + t * dx - px, ey = a.y + t * dy - py;
    return std::sqrt(ex * ex + ey * ey);
}

// The rows a symbol covers, from its middle (the middle of a pixel, so a stroke along an axis is a whole number of
// pixels wide, the same on both sides): x, y, w (h 1).
const std::vector<SDL_Rect>& rowsOf(int id, int radius) {
    static std::map<std::pair<int, int>, std::vector<SDL_Rect>> made;
    const auto key = std::make_pair(id, radius);
    auto found = made.find(key);
    if (found != made.end()) return found->second;
    const Shape shape = shapeOf(id);
    const float rad = static_cast<float>(radius), half = kStrokeW / 2.f;
    const int reach = static_cast<int>(std::ceil(rad * 1.25f + kStrokeW)), side = 2 * reach;
    std::vector<std::uint8_t> on(static_cast<std::size_t>(side * side), 0);
    const auto mark = [&](int x, int y) {
        if (x >= -reach && x < reach && y >= -reach && y < reach) on[static_cast<std::size_t>((y + reach) * side + x + reach)] = 1;
    };
    for (const auto& stroke : shape.strokes)
        for (std::size_t i = 0; i + 1 < stroke.size(); ++i) {
            const Pt a{stroke[i].x * rad, stroke[i].y * rad}, b{stroke[i + 1].x * rad, stroke[i + 1].y * rad};
            const int x0 = static_cast<int>(std::floor(std::fmin(a.x, b.x) - half - 1)), x1 = static_cast<int>(std::ceil(std::fmax(a.x, b.x) + half + 1));
            const int y0 = static_cast<int>(std::floor(std::fmin(a.y, b.y) - half - 1)), y1 = static_cast<int>(std::ceil(std::fmax(a.y, b.y) + half + 1));
            for (int y = y0; y <= y1; ++y)
                for (int x = x0; x <= x1; ++x)
                    if (segmentDistance(static_cast<float>(x), static_cast<float>(y), a, b) <= half) mark(x, y);
        }
    for (const Shape::Dot& d : shape.dots) {
        const float dr = std::fmax(d.r * rad, half);
        for (int y = static_cast<int>(std::floor(d.y * rad - dr)); y <= static_cast<int>(std::ceil(d.y * rad + dr)); ++y)
            for (int x = static_cast<int>(std::floor(d.x * rad - dr)); x <= static_cast<int>(std::ceil(d.x * rad + dr)); ++x) {
                const float ex = static_cast<float>(x) - d.x * rad, ey = static_cast<float>(y) - d.y * rad;
                if (ex * ex + ey * ey <= dr * dr) mark(x, y);
            }
    }
    std::vector<SDL_Rect> rows;
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side;) {
            if (!on[static_cast<std::size_t>(y * side + x)]) {
                ++x;
                continue;
            }
            int end = x;
            while (end < side && on[static_cast<std::size_t>(y * side + end)]) ++end;
            rows.push_back({x - reach, y - reach, end - x, 1});
            x = end;
        }
    return made.emplace(key, std::move(rows)).first->second;
}

} // namespace

const char* name(int id) { return id >= 0 && id < kSymbols ? kNames[id] : ""; }

void draw(SDL_Renderer* r, int id, float cx, float cy, float radius, SDL_Color colour) {
    if (id < 0 || id >= kSymbols || radius < 2.f) return;
    if (scaled::sharp()) {
        // The phone: each stroke one smooth line, each dot a smooth disc, at the real pixels.
        const Shape shape = shapeOf(id);
        std::vector<float> xy;
        for (const auto& stroke : shape.strokes) {
            xy.clear();
            for (const Pt& p : stroke) xy.push_back(cx + p.x * radius), xy.push_back(cy + p.y * radius);
            const bool loop = stroke.size() > 2 && stroke.front().x == stroke.back().x && stroke.front().y == stroke.back().y;
            smooth::polyline(r, xy.data(), static_cast<int>(stroke.size()), kStrokeW, colour, loop ? 0.f : kStrokeW / 2.f);
        }
        for (const Shape::Dot& d : shape.dots) smooth::disc(r, cx + d.x * radius, cy + d.y * radius, std::fmax(d.r * radius, kStrokeW / 2.f), colour);
        return;
    }
    const std::vector<SDL_Rect>& rows = rowsOf(id, static_cast<int>(std::lround(radius)));
    const int x = static_cast<int>(std::floor(cx)), y = static_cast<int>(std::floor(cy)); // (the pixel the middle is in)
    static std::vector<SDL_Rect> placed; // (the app thread's alone)
    placed.assign(rows.begin(), rows.end());
    for (SDL_Rect& row : placed) row.x += x, row.y += y;
    SDL_SetRenderDrawColor(r, colour.r, colour.g, colour.b, colour.a);
    scaled::fillRects(r, placed.data(), static_cast<int>(placed.size()));
}

int padSymbol(int track, int slot) {
    int order[kSymbols];
    for (int i = 0; i < kSymbols; ++i) order[i] = i;
    // The track's shuffle: a fixed mix of its number (splitmix64's), never the clock.
    std::uint64_t state = 0x9E3779B97F4A7C15ull * static_cast<std::uint64_t>(track + 1);
    const auto next = [&] {
        std::uint64_t z = (state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    };
    for (int i = kSymbols - 1; i > 0; --i) {
        const int j = static_cast<int>(next() % static_cast<std::uint64_t>(i + 1));
        const int t = order[i];
        order[i] = order[j], order[j] = t;
    }
    return order[((slot % kSymbols) + kSymbols) % kSymbols];
}

int pixelsAt1x(int id, int radius, SDL_Rect* bounds) {
    if (id < 0 || id >= kSymbols) return 0;
    const std::vector<SDL_Rect>& rows = rowsOf(id, radius);
    int count = 0, x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const SDL_Rect& row = rows[i];
        count += row.w;
        if (i == 0) x0 = row.x, y0 = row.y, x1 = row.x + row.w, y1 = row.y + 1;
        x0 = row.x < x0 ? row.x : x0, x1 = row.x + row.w > x1 ? row.x + row.w : x1;
        y0 = row.y < y0 ? row.y : y0, y1 = row.y + 1 > y1 ? row.y + 1 : y1;
    }
    if (bounds) *bounds = {x0, y0, x1 - x0, y1 - y0};
    return count;
}

} // namespace alchemy
} // namespace apotheca
