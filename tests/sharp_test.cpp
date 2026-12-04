// Nothing pixelated on the phone (owner, 2026-12-03; docs/plans/iphone-sharp-drawing.md): above scale 1 the lines,
// icons, scopes and curves are drawn at the real pixels with feathered edges (app/smooth_draw.hpp); at scale 1 nothing
// of it is drawn.
//
//   sharp_test          the smooth shapes: one buffer, no allocation once warm; every slanted or curved edge has
//                       partial pixels (no hard staircase) and no full pixel more than a pixel outside the true shape;
//                       a see-through line is one shade (no pixel covered twice); an icon drawn faded is one shade, in
//                       one pass, two wide; a scope's line at each sample's own height; an effect's curve rises by
//                       part pixels, not in 1x steps; the VINTAGE grid's dots at one pitch; a recording's outline
//                       one band with no seam; a key's arrow the 1x shape, smooth
//   sharp_test views    every still of tests/stills.hpp at scale 1 (plain and moved) draws no smooth shape, and a
//                       few at 2.5 do

#include <SDL.h>
#include <sys/stat.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "apotheca/engine.hpp"
#include "app.hpp"
#include "draw_scale.hpp"
#include "fx_picture.hpp"
#include "icons.hpp"
#include "mod_screen.hpp"
#include "synth_screen.hpp"
#include "phone_layout.hpp"
#include "smooth_draw.hpp"
#include "../app/stills.hpp" // (tests/ has a stills.hpp of its own: the list of views)
#include "stills.hpp"
#include "temp_folder.hpp"
#include "text.hpp"
#include "ui.hpp"

// Every allocation counted while `gCounting` (the shapes' buffers are kept: none once warm).
static bool gCounting = false;
static long gNews = 0;
void* operator new(std::size_t n) {
    if (gCounting) ++gNews;
    void* p = std::malloc(n ? n : 1);
    if (!p) throw std::bad_alloc();
    return p;
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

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

const std::vector<unsigned char>& ttf() {
    static const std::vector<unsigned char> font = loadFontFile();
    return font;
}

struct Surface {
    SDL_Surface* surface = nullptr;
    SDL_Renderer* r = nullptr;
    std::unique_ptr<Fonts> fixed{new Fonts}, fonts{new Fonts};
    Surface(int w, int h, float scale = 1.f, bool letters = false) {
        surface = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
        r = surface ? SDL_CreateSoftwareRenderer(surface) : nullptr;
        if (!r || !letters) return;
        fixed->scale = fonts->scale = scale;
        fonts->fixedSet = fixed.get();
        fixed->load(r, ttf(), kTextLarge);
        fonts->load(r, ttf(), kTextLarge);
    }
    ~Surface() {
        fixed.reset(), fonts.reset();
        if (r) SDL_DestroyRenderer(r);
        if (surface) SDL_FreeSurface(surface);
    }
    Uint32 at(int x, int y) const { return 0xffffffu & static_cast<const Uint32*>(surface->pixels)[y * (surface->pitch / 4) + x]; }
    int red(int x, int y) const { return static_cast<int>((at(x, y) >> 16) & 0xff); }
    int green(int x, int y) const { return static_cast<int>((at(x, y) >> 8) & 0xff); }
    int blue(int x, int y) const { return static_cast<int>(at(x, y) & 0xff); }
    void clear(Uint32 argb = 0xff000000u) { SDL_FillRect(surface, nullptr, argb); }
    int w() const { return surface->w; }
    int h() const { return surface->h; }
};

const SDL_Color kWhite = {255, 255, 255, 255};

struct AtScale { // the place set for a block, and put back
    explicit AtScale(float s, int x = 0, int y = 0) { scaled::gPlace = scaled::Place{s, x, y}; }
    ~AtScale() { scaled::gPlace = scaled::Place(); }
};

// Every column from x0 to x1 that has something lit in it: is its top edge feathered (a pixel part lit above the first
// fully lit one, or no fully lit one at all)? A hard staircase has none.
struct Edge {
    int columns = 0, feathered = 0;
};
Edge topEdges(const Surface& s, int x0, int x1, int y0, int y1) {
    Edge e;
    for (int x = x0; x < x1; ++x) {
        int first = -1, full = -1;
        for (int y = y0; y < y1 && full < 0; ++y) {
            const int v = s.red(x, y);
            if (v > 0 && first < 0) first = y;
            if (v == 255) full = y;
        }
        if (first < 0) continue;
        ++e.columns;
        if (full < 0 || first < full) ++e.feathered;
    }
    return e;
}

double distanceToSegment(double px, double py, double ax, double ay, double bx, double by) {
    const double dx = bx - ax, dy = by - ay, len2 = dx * dx + dy * dy;
    double t = len2 > 0 ? ((px - ax) * dx + (py - ay) * dy) / len2 : 0;
    t = t < 0 ? 0 : (t > 1 ? 1 : t);
    const double qx = ax + t * dx - px, qy = ay + t * dy - py;
    return std::sqrt(qx * qx + qy * qy);
}

// ---- the shapes ----------------------------------------------------------------------------------
void testNoAllocationOnceWarm() {
    Surface s(400, 300);
    AtScale at(2.5f);
    std::vector<float> line(2 * 600), xs(300), tops(300), floors(300);
    for (int i = 0; i < 600; ++i) line[2 * i] = 2.f + i * 0.25f, line[2 * i + 1] = 60.f + 40.f * std::sin(i * 0.05f);
    for (int i = 0; i < 300; ++i) xs[i] = 2.f + i * 0.5f, tops[i] = 50.f + 20.f * std::sin(i * 0.1f), floors[i] = 100.f;
    const float tri[] = {10.f, 10.f, 40.f, 20.f, 10.f, 40.f};
    const auto all = [&] {
        smooth::polyline(s.r, line.data(), 600, 2.f, kWhite, 0.5f);
        smooth::band(s.r, xs.data(), tops.data(), floors.data(), 300, kWhite);
        smooth::polygon(s.r, tri, 3, kWhite);
        smooth::disc(s.r, 50.f, 50.f, 12.f, kWhite);
        smooth::arc(s.r, 50.f, 50.f, 10.f, 14.f, 0.f, 300.f, kWhite);
        smooth::stroke(s.r, 1.f, 1.f, 90.f, 30.f, 1.2f, kWhite);
        smooth::roundRect(s.r, 5.f, 5.f, 60.f, 30.f, 6.f, kWhite);
        smooth::roundFrame(s.r, 5.f, 5.f, 60.f, 30.f, 6.f, 1.f, kWhite);
        smooth::glow(s.r, 60.f, 60.f, 20.f, kWhite, 0.5f);
        const float zig[] = {0.f, 7.f, 3.f, 2.f, 6.f, 7.f, 9.f, 12.f};
        scaled::polyline(s.r, zig, 4, 2.f, 0.5f);
    };
    all(); // warm: the buffers grow to the biggest
    const unsigned long shapes = smooth::shapesDrawn();
    gNews = 0, gCounting = true;
    all();
    all();
    gCounting = false;
    CHECK(gNews == 0);
    CHECK(smooth::shapesDrawn() == shapes + 20);
}

void testLineEdges() {
    // A slanted line, two wide, white on black at 2.5: every column's top edge feathered, and no full pixel more than
    // a pixel outside the true line.
    Surface s(300, 200);
    s.clear();
    const float xy[] = {10.f, 20.f, 100.f, 50.f};
    {
        AtScale at(2.5f);
        smooth::polyline(s.r, xy, 2, 2.f, kWhite);
    }
    const Edge e = topEdges(s, 40, 240, 0, 200);
    CHECK(e.columns > 150);
    // (Three in five, not all: the desk's software renderer shades a triangle's inside in thirds, so the faintest pixel
    // of a feather comes out 0 on some columns. A hard staircase has none.)
    CHECK(e.feathered * 5 >= e.columns * 3);
    double worst = 0;
    int full = 0;
    for (int y = 0; y < 200; ++y)
        for (int x = 0; x < 300; ++x)
            if (s.red(x, y) == 255) {
                ++full;
                const double d = distanceToSegment(x + 0.5, y + 0.5, 25.0, 50.0, 250.0, 125.0);
                worst = d > worst ? d : worst;
            }
    CHECK(full > 200);
    CHECK(worst <= 2.5 + 1.0); // half its 5 real pixels, and a pixel
    // A hard staircase for contrast: the same line as 1x boxes made bigger has no feathered column.
    Surface b(300, 200);
    b.clear();
    {
        AtScale at(2.5f);
        SDL_SetRenderDrawColor(b.r, 255, 255, 255, 255);
        for (int x = 10; x < 100; ++x) scaled::fillRect(b.r, x, 19 + (x - 10) / 3, 1, 2);
    }
    const Edge hard = topEdges(b, 40, 240, 0, 200);
    CHECK(hard.columns > 150 && hard.feathered == 0);
}

void testLineOneShade() {
    // A see-through line with corners: no pixel covered twice, so none brighter than the colour's alpha over black.
    Surface s(300, 200);
    s.clear();
    const float zig[] = {5.f, 40.f, 25.f, 10.f, 45.f, 40.f, 65.f, 10.f, 85.f, 40.f, 85.f, 70.f, 20.f, 70.f};
    const SDL_Color c = {255, 255, 255, 110};
    {
        AtScale at(2.5f);
        smooth::polyline(s.r, zig, 7, 2.f, c, 0.5f);
    }
    int most = 0, lit = 0;
    for (int y = 0; y < 200; ++y)
        for (int x = 0; x < 300; ++x) {
            most = s.red(x, y) > most ? s.red(x, y) : most;
            lit += s.red(x, y) >= 108;
        }
    CHECK(most <= 111);  // 255 * 110 / 255, and a step of rounding
    CHECK(lit > 1000);   // ...and the line is there, at its full shade along it
    // A loop (back to its first point) has no ends: its start is mitred, not two ends over each other.
    Surface l(200, 200);
    l.clear();
    const float box[] = {10.f, 10.f, 60.f, 10.f, 60.f, 50.f, 10.f, 50.f, 10.f, 10.f};
    {
        AtScale at(2.5f);
        smooth::polyline(l.r, box, 5, 2.f, c);
    }
    int loopMost = 0;
    for (int y = 0; y < 200; ++y)
        for (int x = 0; x < 200; ++x) loopMost = l.red(x, y) > loopMost ? l.red(x, y) : loopMost;
    CHECK(loopMost <= 111);
    CHECK(l.red(25, 25) >= 108); // the corner where it starts and ends: drawn, once
}

void testSharpCorner() {
    // A corner sharper than kMitreMost is not mitred: no spike runs on past the point (a hairpin's mitre would reach
    // about 40 pixels past it); the two pieces end square, about a half width past.
    Surface s(300, 200);
    s.clear();
    const float hairpin[] = {10.f, 30.f, 60.f, 32.f, 10.f, 34.f};
    {
        AtScale at(2.5f);
        smooth::polyline(s.r, hairpin, 3, 2.f, kWhite);
    }
    int right = -1;
    for (int y = 0; y < s.h(); ++y)
        for (int x = 0; x < s.w(); ++x)
            if (s.red(x, y) > 0) right = x > right ? x : right;
    CHECK(right >= 148 && right <= 156); // the point at 150
}

void testBand() {
    // The area between two lines: filled, its top feathered on a slope, its edges at the logical numbers.
    Surface s(300, 200);
    s.clear();
    std::vector<float> xs(101), tops(101), floors(101, 70.f);
    for (int i = 0; i <= 100; ++i) xs[i] = 10.f + i, tops[i] = 20.f + i * 0.3f;
    {
        AtScale at(2.5f);
        smooth::band(s.r, xs.data(), tops.data(), floors.data(), 101, kWhite);
    }
    const Edge e = topEdges(s, 30, 270, 0, 200);
    CHECK(e.columns > 200 && e.feathered * 5 >= e.columns * 3);
    CHECK(s.red(100, 150) == 255);                  // inside
    CHECK(s.red(100, 180) == 0 && s.red(100, 40) == 0); // under its floor (175), over its top
    CHECK(s.red(100, 173) == 255);
}

// ---- the callers ---------------------------------------------------------------------------------
void testIcons() {
    ui::useTheme(kThemeBrown);
    const Icon* fall = iconFor("RELEASE"); // one stroke with corners
    CHECK(fall != nullptr);
    if (!fall) return;
    // Faded at 2.5 over black: one shade, in one pass (two 1x passes overlapped a band darker than the rest).
    Surface s(100, 60);
    s.clear();
    {
        AtScale at(2.5f);
        drawIcon(s.r, *fall, 4, 4, false);
    }
    const int top = ui::kText.r * 110 / 255;
    int most = 0, atTop = 0;
    for (int y = 0; y < 60; ++y)
        for (int x = 0; x < 100; ++x) {
            most = s.red(x, y) > most ? s.red(x, y) : most;
            atTop += s.red(x, y) >= top - 1;
        }
    CHECK(most <= top + 1);
    CHECK(atTop > 150);
    // Two wide: across its first level piece (1x rows 5 and 6, a pixel at 2.5 is 2.5 rows) about 5 real pixels lit.
    int across = 0;
    for (int y = 0; y < 60; ++y) across += s.red(20, y);
    CHECK(std::abs(across - 5 * top) <= top);
    // ...its slant feathered: the piece from (6, 1) down to (9, 8) of the 20 x 14 grid.
    const Edge e = topEdges(s, 30, 38, 10, 40);
    CHECK(e.columns >= 6 && e.feathered * 4 >= e.columns * 3);
    // At scale 1 it is the 1x drawing: two passes of SDL's line, nothing smooth.
    Surface one(40, 30), plain(40, 30);
    one.clear(), plain.clear();
    const unsigned long shapes = smooth::shapesDrawn();
    {
        AtScale at(1.f, 0, 0);
        drawIcon(one.r, *fall, 4, 4, true);
    }
    SDL_SetRenderDrawColor(plain.r, ui::kText.r, ui::kText.g, ui::kText.b, 255);
    const IconStroke& st = fall->strokes[0];
    for (int i = 0; i + 1 < st.n; ++i)
        for (int k = 0; k < 2; ++k) SDL_RenderDrawLine(plain.r, 4 + st.p[2 * i], 4 + st.p[2 * i + 1] + k, 4 + st.p[2 * i + 2], 4 + st.p[2 * i + 3] + k);
    bool same = true;
    for (int y = 0; y < 30; ++y)
        for (int x = 0; x < 40; ++x) same = same && one.at(x, y) == plain.at(x, y);
    CHECK(same);
    CHECK(smooth::shapesDrawn() == shapes);
}

void testScaledLine() {
    // scaled::line slanted at 2.5: a smooth stroke a thin line wide (its weight across about 3 pixels), feathered.
    Surface s(160, 120);
    s.clear();
    SDL_SetRenderDrawColor(s.r, 255, 255, 255, 255);
    {
        AtScale at(2.5f);
        scaled::line(s.r, 2, 4, 50, 20);
    }
    const Edge e = topEdges(s, 15, 115, 0, 120);
    CHECK(e.columns > 90 && e.feathered * 5 >= e.columns * 3);
    for (int x : {30, 60, 100}) {
        int sum = 0;
        for (int y = 0; y < 120; ++y) sum += s.red(x, y);
        CHECK(std::abs(sum - 3 * 255 * 1.054) <= 0.4 * 255); // 3 real pixels across the line, measured down a column
    }
    // ...from the middle of its first 1x pixel to the middle of its last, and half a pixel on.
    // (2.5 x 2.5 + 1.25 = 6.25, less its half-pixel end; 50.5 x 2.5 = 126.25, and its end.)
    int left = 999, right = -1;
    for (int y = 0; y < 120; ++y)
        for (int x = 0; x < 160; ++x)
            if (s.red(x, y) > 0) left = x < left ? x : left, right = x > right ? x : right;
    CHECK(left >= 4 && left <= 6);
    CHECK(right >= 126 && right <= 128);
}

void testCurve() {
    // FILTER's picture at 2.5 (its response over the plot): its top edge feathered in nearly every column, and where the
    // slope is under 45 degrees it climbs by a part of a pixel a column, never a 1x step (2 or 3 pixels at once).
    ui::useTheme(kThemeBrown);
    const EffectInfo& info = effectInfo(EffectKind::Filter);
    std::vector<float> shown(static_cast<std::size_t>(info.params), 0.5f);
    Surface s(1000, 500);
    s.clear();
    {
        AtScale at(2.5f);
        drawEffectPicture(s.r, 10, 10, 360, 160, EffectKind::Filter, shown.data(), 0.f);
    }
    if (const char* keep = std::getenv("SHARP_KEEP")) SDL_SaveBMP(s.surface, keep); // (to look at)
    // The line is the brightest thing in the picture: kText (or a dial's colour); its top edge, column by column.
    const int line = ui::kText.r;
    std::vector<double> edge;
    int columns = 0, feathered = 0, hardSteps = 0, gentle = 0;
    for (int x = 60; x < 900; ++x) {
        double e = -1;
        int partial = 0;
        for (int y = 40; y < 420; ++y) {
            const int v = s.red(x, y);
            if (v >= line - 2) {
                e = y - static_cast<double>(partial) / line; // the edge, to a part of a pixel
                break;
            }
            if (v > 60 && v < line - 2) partial = v - 30;
        }
        edge.push_back(e);
        if (e >= 0) ++columns, feathered += partial > 0;
    }
    for (std::size_t i = 4; i + 4 < edge.size(); ++i) {
        if (edge[i - 4] < 0 || edge[i + 4] < 0 || edge[i] < 0 || edge[i + 1] < 0) continue;
        if (std::fabs(edge[i + 4] - edge[i - 4]) > 8.0) continue; // steeper than 45 degrees
        ++gentle;
        if (std::fabs(std::floor(edge[i + 1]) - std::floor(edge[i])) > 1.0) ++hardSteps;
    }
    CHECK(columns > 700);
    CHECK(feathered * 10 >= columns * 8);
    CHECK(gentle > 100);
    CHECK(hardSteps == 0);
}

void testVintageDots() {
    // BROWN is VINTAGE: the grid's dotted columns at one pitch of whole real pixels, every dot the same size.
    ui::useTheme(kThemeBrown);
    const EffectInfo& info = effectInfo(EffectKind::Delay);
    std::vector<float> shown(static_cast<std::size_t>(info.params), 0.5f);
    Surface s(1000, 500);
    s.clear();
    {
        AtScale at(2.5f);
        drawEffectPicture(s.r, 10, 10, 360, 160, EffectKind::Delay, shown.data(), 0.f);
    }
    const SDL_Color dot = ui::kPanel2;
    const Uint32 want = (Uint32(dot.r) << 16) | (Uint32(dot.g) << 8) | dot.b;
    // Find a column of dots: the x with the most panel2 pixels, outside the picture's box sides.
    int bestX = -1, best = 0;
    for (int x = 100; x < 900; ++x) {
        int n = 0;
        for (int y = 60; y < 380; ++y) n += s.at(x, y) == want;
        if (n > best) best = n, bestX = x;
    }
    CHECK(bestX >= 0 && best > 60);
    if (bestX < 0) return;
    std::vector<int> starts, sizes;
    for (int y = 40; y < 420; ++y)
        if (s.at(bestX, y) == want && s.at(bestX, y - 1) != want) {
            int n = 0;
            while (s.at(bestX, y + n) == want) ++n;
            starts.push_back(y), sizes.push_back(n);
        }
    CHECK(starts.size() > 20);
    bool even = true;
    for (std::size_t i = 1; i + 1 < starts.size(); ++i) even = even && starts[i + 1] - starts[i] == starts[1] - starts[0] && sizes[i] == sizes[0];
    CHECK(even);
}

void testWavePicture() {
    // A recording's outline at 2.5 (batch 5): one smooth band, no dark seam down its middle where a peak's share or a
    // colour ends (37 peaks across 200: the 1x bars' widths round down), its slopes feathered.
    ui::useTheme(kThemeBrown);
    std::vector<float> peaks(37);
    for (std::size_t i = 0; i < peaks.size(); ++i) peaks[i] = 0.5f + 0.4f * std::sin(0.45f * static_cast<float>(i));
    Surface s(700, 200);
    s.clear();
    const unsigned long shapes = smooth::shapesDrawn();
    {
        AtScale at(2.5f);
        ui::wavePicture(s.r, peaks, 20, 20, 200, 40, 0.3f, 0.7f);
    }
    CHECK(smooth::shapesDrawn() > shapes);
    const auto most = [&](int x, int y) {
        const int a = s.red(x, y) > s.green(x, y) ? s.red(x, y) : s.green(x, y);
        return a > s.blue(x, y) ? a : s.blue(x, y);
    };
    const auto bright = [](SDL_Color c) { return c.r > c.g ? (c.r > c.b ? c.r : c.b) : (c.g > c.b ? c.g : c.b); };
    const int dimmer = bright(ui::kLine) < bright(ui::kText) ? bright(ui::kLine) : bright(ui::kText);
    const int mid = static_cast<int>(40 * 2.5f); // the middle row, (20 + 20) x 2.5
    int columns = 0, seams = 0;
    for (int x = 52; x < 548; ++x) { // inside, clear of the two ends
        const int startMark = static_cast<int>((20 + 0.3f * 200) * 2.5f), endMark = static_cast<int>((20 + ui::waveEndMarkX(0.7f, 200)) * 2.5f);
        if (std::abs(x - startMark) < 8 || std::abs(x - endMark) < 8) continue; // the purple marks
        ++columns;
        seams += most(x, mid) < dimmer * 6 / 10;
    }
    CHECK(columns > 400);
    CHECK(seams == 0);
    int edged = 0, lit = 0;
    for (int x = 52; x < 548; ++x) {
        int first = -1, full = -1;
        const int own = most(x, mid); // this column's colour, fully lit
        for (int y = 30; y < mid && full < 0; ++y) {
            if (most(x, y) > 0 && first < 0) first = y;
            if (most(x, y) >= own - 1) full = y;
        }
        if (first < 0) continue;
        ++lit, edged += full < 0 || first < full;
    }
    CHECK(lit > 400 && edged * 2 >= lit);
}

void testKeyArrows() {
    // The hint keys' arrows at 2.5 (batch 4): smooth, each the 1x shape's outline (its area about the same,
    // its box the 1x one's, out to the corners of its steps), slants feathered.
    ui::useTheme(kThemeBrown);
    Surface s(400, 200, 2.5f, true);
    for (const char* key : {"UP", "DOWN", "LEFT", "RIGHT"}) {
        s.clear();
        const unsigned long shapes = smooth::shapesDrawn();
        {
            AtScale at(2.5f);
            ui::drawKey(s.r, *s.fonts, 20.f, 30.f, key, kWhite);
        }
        CHECK(smooth::shapesDrawn() > shapes);
        long sum = 0;
        double sumX = 0, sumY = 0; // its weight's middle: toward the base, away from the point
        int partial = 0, left = 999, right = -1, top = 999, bottom = -1;
        for (int y = 0; y < s.h(); ++y)
            for (int x = 0; x < s.w(); ++x) {
                const int v = s.red(x, y);
                sum += v, partial += v > 0 && v < 255, sumX += double(v) * x, sumY += double(v) * y;
                if (v > 0) left = x < left ? x : left, right = x > right ? x : right, top = y < top ? y : top, bottom = y > bottom ? y : bottom;
            }
        const double area = sum / 255.0 / 6.25; // in 1x pixels: the 1x arrow is 25 (1 + 3 + 5 + 7 + 9)
        if (std::fabs(area - 25.0) > 4.0) std::printf("    %s: %.1f 1x pixels\n", key, area);
        CHECK(std::fabs(area - 25.0) <= 4.0);
        CHECK(partial > 12);
        const bool upDown = key[0] == 'U' || key[0] == 'D';
        const double across = (right - left + 1) / 2.5, along = (bottom - top + 1) / 2.5;
        CHECK((upDown ? across : along) >= 9.0 && (upDown ? across : along) <= 10.6); // the 1x nine, out to its steps' corners
        CHECK(std::fabs((upDown ? along : across) - 5.0) <= 1.0); // five deep
        const double cx = sumX / sum - (left + right) / 2.0, cy = sumY / sum - (top + bottom) / 2.0;
        CHECK(key[0] == 'U' ? cy > 1 : key[0] == 'D' ? cy < -1 : key[0] == 'L' ? cx > 1 : cx < -1); // pointing the way
    }
}

void testSmallMarks() {
    // Batch 6: a mark 2 to kMarkMost logical keeps its own size above scale 1 (3 is 8 at 2.5, wherever it falls, not 7
    // or 8 by turns); never a seam with a box that starts at its right edge, at most one pixel over it; at scale 1 moved
    // the box is what its edges make.
    const scaled::Place phone{2.5f, 150, 3}, moved{1.f, 7, 5};
    bool same = true, seams = false, over = false;
    for (int x = -10; x < 120; ++x)
        for (int w = 2; w <= scaled::kMarkMost; ++w) {
            const SDL_Rect a = scaled::rectFor(phone, x, x, w, w), b = scaled::rectFor(phone, x + w, x + w, 9, 9);
            same = same && a.w == static_cast<int>(std::ceil(w * 2.5f)) && a.h == a.w;
            seams = seams || a.x + a.w < b.x || a.y + a.h < b.y;
            over = over || a.x + a.w > b.x + 1;
            const SDL_Rect one = scaled::rectFor(moved, x, x, w, w);
            same = same && one.w == w && one.h == w && one.x == x + 7 && one.y == x + 5;
        }
    CHECK(same);
    CHECK(!seams);
    CHECK(!over);
    // The numbers themselves (not through kMarkMost): a 3 is always 8 at 2.5, a 5 is its edges' 12 or 13.
    bool three = true, fives = true;
    for (int x = 0; x < 40; ++x) {
        three = three && scaled::rectFor(phone, x, x, 3, 3).w == 8 && scaled::rectFor(phone, x, x, 3, 3).h == 8;
        fives = fives && scaled::rectFor(phone, x, 0, 5, 9).w == scaled::edgeX(phone, x + 5.f) - scaled::edgeX(phone, static_cast<float>(x));
    }
    CHECK(three && fives);
    CHECK(scaled::rectFor(phone, 1, 0, 5, 1).w == 12 && scaled::rectFor(phone, 0, 0, 5, 1).w == 13);
    // fillAtPitch: at scale 1 moved, the fills; at 2.5, one size, a whole-pixel pitch, none past the 1x run's end.
    Surface a(200, 200), b(200, 200);
    a.clear(), b.clear();
    SDL_SetRenderDrawColor(a.r, 255, 255, 255, 255);
    SDL_SetRenderDrawColor(b.r, 255, 255, 255, 255);
    {
        AtScale at(1.f, 3, 4);
        scaled::fillAtPitch(a.r, 10, 10, 6, 1, 0, 3, 20);
        for (int i = 0; i < 20; ++i) scaled::fillRect(b.r, 10, 10 + 3 * i, 6, 1);
    }
    bool equal = true;
    for (int y = 0; y < 200; ++y)
        for (int x = 0; x < 200; ++x) equal = equal && a.at(x, y) == b.at(x, y);
    CHECK(equal);
    Surface c(200, 300);
    c.clear();
    SDL_SetRenderDrawColor(c.r, 255, 255, 255, 255);
    {
        AtScale at(2.5f);
        scaled::fillAtPitch(c.r, 10, 10, 6, 1, 0, 3, 20);
    }
    std::vector<int> starts, sizes;
    for (int y = 1; y < 300; ++y)
        if (c.red(30, y) && !c.red(30, y - 1)) {
            int n = 0;
            while (y + n < 300 && c.red(30, y + n)) ++n;
            starts.push_back(y), sizes.push_back(n);
        }
    CHECK(starts.size() >= 18 && starts.size() <= 20);
    bool even = !starts.empty();
    for (std::size_t i = 1; i < starts.size(); ++i) even = even && starts[i] - starts[i - 1] == 8 && sizes[i] == 3;
    CHECK(even);
    const int from = scaled::edgeY(scaled::Place{2.5f, 0, 0}, 10.f), to = scaled::edgeY(scaled::Place{2.5f, 0, 0}, 10 + 3 * 19.f) + 3; // the 1x run's span
    CHECK(!starts.empty() && starts.front() >= from && starts.back() + sizes.back() <= to);
    CHECK(!starts.empty() && std::abs((starts.front() - from) - (to - starts.back() - sizes.back())) <= 1); // (centred in it)
}

void testScanLines() {
    // A display box's scan lines at 2.5: one every 8 real pixels, each 3 tall (the 1x 3 made real: 7 and 8 by turns).
    ui::useTheme(kThemeBrown);
    Surface s(500, 300, 2.5f, true);
    s.clear();
    {
        AtScale at(2.5f);
        ui::displayBox(s.r, *s.fonts, 4, 4, 150, 90, "", "", false, false);
    }
    const Uint32 want = (Uint32(ui::kPanel.r) << 16) | (Uint32(ui::kPanel.g) << 8) | ui::kPanel.b;
    std::vector<int> starts, sizes;
    for (int y = 1; y < 300; ++y)
        if (s.at(300, y) == want && s.at(300, y - 1) != want) {
            int n = 0;
            while (s.at(300, y + n) == want) ++n;
            starts.push_back(y), sizes.push_back(n);
        }
    CHECK(starts.size() > 20);
    bool even = !starts.empty();
    for (std::size_t i = 1; i < starts.size(); ++i) even = even && starts[i] - starts[i - 1] == 8 && sizes[i] == 3;
    CHECK(even);
}

void testMeterCells() {
    // COMP's meter at 2.5: its cells shared out in real pixels, every cell within a pixel of the others, every gap one.
    ui::useTheme(kThemeBrown);
    const EffectInfo& info = effectInfo(EffectKind::Comp);
    std::vector<float> shown(static_cast<std::size_t>(info.params), 0.5f);
    Surface s(1000, 500);
    s.clear();
    {
        AtScale at(2.5f);
        drawEffectPicture(s.r, 10, 10, 360, 160, EffectKind::Comp, shown.data(), 9.f);
    }
    const auto is = [&](int x, int y, SDL_Color c) { return s.at(x, y) == ((Uint32(c.r) << 16) | (Uint32(c.g) << 8) | c.b); };
    int column = -1; // the meter's: the column with the most brass and unlit cells
    for (int x = 600, most = 0; x < 950; ++x) {
        int n = 0;
        for (int y = 20; y < 440; ++y) n += is(x, y, ui::kBrass) || is(x, y, ui::kPanel2);
        if (n > most) most = n, column = x;
    }
    CHECK(column >= 0);
    if (column < 0) return;
    std::vector<int> cells, gaps;
    int run = 0, gap = 0, lit = 0;
    for (int y = 20; y < 445; ++y) {
        const bool on = is(column, y, ui::kBrass) || is(column, y, ui::kPanel2);
        lit += is(column, y, ui::kBrass);
        if (on) {
            if (gap && run == 0 && !cells.empty()) gaps.push_back(gap);
            ++run, gap = 0;
        } else {
            if (run) cells.push_back(run);
            run = 0, ++gap;
        }
    }
    CHECK(cells.size() > 10 && lit > 0);
    int least = 999, biggest = 0;
    for (int c : cells) least = c < least ? c : least, biggest = c > biggest ? c : biggest;
    CHECK(biggest - least <= 1);
    bool oneGap = !gaps.empty();
    for (int g : gaps) oneGap = oneGap && g == gaps[0];
    CHECK(oneGap);
}

// A row of small round marks (smooth::dot: SONG's drum dots): every one the same picture, wherever its point falls in a
// real pixel, and round and soft (not a box). A disc at the point's own fraction is not: its width and its blur go by
// where it falls. At two places (moved) and three scales, the same. (Not held: symmetry. The desk's software renderer
// samples a pixel at its corner, Metal at its middle, so the one picture is 6 wide here and may be 5 or 7 there.)
void testDots() {
    for (int moveX : {0, 7})
        for (float scale : {2.5f, 2.25f, 3.f}) {
            Surface s(400, 120);
            s.clear();
            AtScale at(scale, moveX, 3);
            const SDL_Color c = {230, 220, 200, 255};
            std::vector<Uint32> first;
            int same = 0, made = 0;
            std::vector<int> discWidths;
            for (int k = 0; k < 12; ++k) {
                const float x = 6.f + k * 9.37f, y = 8.f + k * 0.29f; // (each a different fraction of a pixel)
                smooth::dot(s.r, x, y, 1.13f, c);
                smooth::disc(s.r, x, y + 22.f, 1.13f, c);
                // The dot's own box: round its real middle, as it was put.
                const int mx = static_cast<int>(std::floor(moveX + x * scale)), my = static_cast<int>(std::floor(3 + y * scale));
                std::vector<Uint32> box;
                for (int yy = my - 5; yy <= my + 5; ++yy)
                    for (int xx = mx - 5; xx <= mx + 5; ++xx) box.push_back(s.at(xx, yy));
                ++made;
                if (first.empty()) first = box;
                else same += box == first ? 1 : 0;
                // The disc's width on its middle row (the old way): it varies.
                const int dy = static_cast<int>(std::floor(3 + (y + 22.f) * scale));
                int w = 0;
                for (int xx = mx - 6; xx <= mx + 6; ++xx) w += s.at(xx, dy) != 0 ? 1 : 0;
                discWidths.push_back(w);
            }
            CHECK(same == made - 1);
            // Round and soft: the middle row is fully lit in the middle, part lit at its ends; the corners of its box dark.
            const int n = 11, mid = 5 * n + 5;
            CHECK(first[mid] == (0xffffffu & ((Uint32(c.r) << 16) | (Uint32(c.g) << 8) | c.b)));
            int lit = 0, part = 0;
            for (int i = 0; i < n * n; ++i) {
                if (first[i] == first[mid]) ++lit;
                else if (first[i] != 0) ++part;
            }
            CHECK(first[0] == 0 && first[n - 1] == 0 && first[n * (n - 1)] == 0 && first[n * n - 1] == 0);
            CHECK(lit > 4 && part > 4);
            if (scale == 2.5f && moveX == 0) { // (the disc, by contrast: not all one width)
                bool varies = false;
                for (int w : discWidths) varies = varies || w != discWidths[0];
                CHECK(varies);
            }
        }
    // dotX and dotY: the middle of the real pixel the point is in, as a logical number.
    AtScale at(2.5f, 150, 3);
    CHECK(std::fabs(smooth::dotX(0.f) - 0.2f) < 1e-5f);   // real 150 -> 150.5
    CHECK(std::fabs(smooth::dotX(0.39f) - 0.2f) < 1e-5f); // real 150.975 -> 150.5
    CHECK(std::fabs(smooth::dotX(0.4f) - 0.6f) < 1e-5f);  // real 151 -> 151.5
    CHECK(std::fabs(smooth::dotY(2.f) - 2.2f) < 1e-5f);   // real 8 -> 8.5
}

void testLevelBar() {
    // Batch 8: a value box's bar at 2.5 ends where its value does, to a part of a pixel (its end pixel part lit), and
    // moves when the value moves by less than a 1x pixel.
    ui::useTheme(kThemeBrown);
    const auto lit = [](float part, int* partial) {
        Surface s(500, 200, 2.5f, true);
        s.clear();
        {
            AtScale at(2.5f);
            ui::valueBox(s.r, *s.fonts, 4, 4, 150, 60, "", "", part, false, false, false, nullptr);
        }
        const int row = static_cast<int>((4 + 60 - 10 + 2) * 2.5f); // the bar's middle row
        double sum = 0;
        *partial = 0;
        const int dim = ui::kDim.r, line = ui::kLine.r;
        for (int x = 0; x < 500; ++x) {
            const int v = s.red(x, row);
            sum += v > line ? double(v - line) / (dim - line) : 0.0;
            *partial += v > line + 4 && v < dim - 4;
        }
        return sum / 2.5; // in logical pixels
    };
    int partial = 0, partial2 = 0;
    const double a = lit(0.4021f, &partial), b = lit(0.4047f, &partial2); // 54.69 and 55.06 logical of 136
    CHECK(std::fabs(a - 136 * 0.4021) <= 0.3);
    CHECK(std::fabs(b - 136 * 0.4047) <= 0.3);
    CHECK(b - a > 0.2);
    if (partial != 1 || partial2 != 1) std::printf("    level bar: %d and %d part-lit pixels, %.2f and %.2f long\n", partial, partial2, a, b);
    CHECK(partial == 1 && partial2 == 1);
    // At scale 1 the 1x bar: a whole number of pixels.
    Surface one(200, 100, 1.f, true);
    one.clear();
    {
        AtScale at(1.f);
        ui::valueBox(one.r, *one.fonts, 4, 4, 150, 60, "", "", 0.4021f, false, false, false, nullptr);
    }
    int n = 0;
    for (int x = 0; x < 200; ++x) n += one.at(x, 4 + 60 - 10 + 2) == ((Uint32(ui::kDim.r) << 16) | (Uint32(ui::kDim.g) << 8) | ui::kDim.b);
    CHECK(n == static_cast<int>(std::round(136 * 0.4021f)));
}

void testOneFlag() {
    // Batch 8: the 1's flag at 2.5 is one smooth shape (its edge part lit), not real rows: a "1" draws a smooth shape, a
    // "7" none, and the flag's slant has partial pixels left of the stem.
    ui::useTheme(kThemeBrown);
    Surface s(200, 120, 2.5f, true);
    s.clear();
    const unsigned long before = smooth::shapesDrawn();
    {
        AtScale at(2.5f);
        s.fonts->large.draw(s.r, 10.f, 10.f, "7", kWhite);
    }
    CHECK(smooth::shapesDrawn() == before);
    s.clear();
    {
        AtScale at(2.5f);
        s.fonts->large.draw(s.r, 10.f, 10.f, "1", kWhite);
    }
    CHECK(smooth::shapesDrawn() == before + 1);
    int leftmost = 999, stemLeft = 999, top = -1;
    for (int y = 0; y < 120 && top < 0; ++y)
        for (int x = 0; x < 200; ++x)
            if (s.red(x, y) > 0) top = y;
    for (int y = top + 12; y < top + 20; ++y) // well below the flag: the stem alone
        for (int x = 0; x < 200; ++x)
            if (s.red(x, y) > 200) stemLeft = x < stemLeft ? x : stemLeft;
    int partial = 0;
    for (int y = top; y < top + 9; ++y)
        for (int x = 0; x < stemLeft - 1; ++x) {
            if (s.red(x, y) > 0) leftmost = x < leftmost ? x : leftmost;
            partial += s.red(x, y) > 10 && s.red(x, y) < 245;
        }
    CHECK(top >= 0 && stemLeft < 999);
    CHECK(leftmost <= stemLeft - 4); // the flag reaches out to the left
    CHECK(partial >= 4);             // ...along a soft edge
}

void testPhoneFrames() {
    // Batch 7: the canvas from the phone's own output size. The 16 Pro's is phoneFrame(); another phone's has a tidy
    // scale (kScaleStep), and its screen and panel fit, apart, inside the canvas with the 16 Pro's margins in proportion.
    for (bool left : {true, false}) {
        const CanvasFrame a = phoneFrameFor(kPhoneW, kPhoneH, left), b = phoneFrame(left);
        CHECK(a.canvasW == b.canvasW && a.canvasH == b.canvasH && a.scale == b.scale && a.screenX == b.screenX && a.screenY == b.screenY &&
              a.panelX == b.panelX && a.panelY == b.panelY && a.panelW == b.panelW && a.panelH == b.panelH && a.panel == b.panel);
        const CanvasFrame up = phoneFrameFor(kPhoneH, kPhoneW, left); // (reported upright: turned)
        CHECK(up.canvasW == kPhoneW && up.screenX == b.screenX && up.panelX == b.panelX);
    }
    const int sizes[][2] = {{2556, 1179}, {2796, 1290}, {2868, 1320}, {2532, 1170}, {2340, 1080}, {2778, 1284}, {1334, 750}, {2436, 1125}};
    for (const auto& size : sizes)
        for (bool left : {true, false}) {
            const CanvasFrame f = phoneFrameFor(size[0], size[1], left);
            const float steps = f.scale / kScaleStep;
            CHECK(f.canvasW == size[0] && f.canvasH == size[1]);
            CHECK(std::fabs(steps - std::round(steps)) < 1e-4f && f.scale >= 1.f);
            const int screenW = static_cast<int>(640 * f.scale + 0.5f), screenH = static_cast<int>(480 * f.scale + 0.5f), panelW = static_cast<int>(300 * f.scale + 0.5f);
            const float k = size[1] / static_cast<float>(kPhoneH);
            const int island = static_cast<int>(kIslandRoom * k + 0.5f);
            CHECK(f.screenY >= 0 && f.screenY + screenH <= f.canvasH);
            if (left) {
                CHECK(f.screenX >= island && f.panelX >= f.screenX + screenW && f.panelX + panelW <= f.canvasW - static_cast<int>(100 * k));
            } else {
                CHECK(f.screenX + screenW <= f.canvasW - island && f.panelX + panelW <= f.screenX && f.panelX >= static_cast<int>(100 * k));
            }
            const int far = left ? f.canvasW - (f.panelX + panelW) - static_cast<int>(112 * k + 0.5f) : f.panelX - static_cast<int>(112 * k + 0.5f);
            const int near = left ? f.screenX - island : f.canvasW - island - (f.screenX + screenW);
            CHECK(std::abs(far - near) <= 2); // (what is left over: shared out, half each side)
            CHECK(f.scale + kScaleStep > (f.canvasH - 6) / 480.f || f.scale + kScaleStep > (f.canvasW - island - 10 * k - 112 * k) / 940.f); // (the biggest that fits)
        }
}

// ---- every still at scale 1 ----------------------------------------------------------------------
void fillLittleSong(App& app) {
    Project& project = app.project();
    Session& session = app.session();
    for (int scene = 0; scene < 3; ++scene) {
        project.scene = scene;
        for (int step : {0, 4, 8, 12}) app.drums().setStep(0, step, 1.f);
        for (int step : {4, 12}) app.drums().setStep(1, step, .8f);
    }
    project.scene = 0;
    session.addTrack(TrackKind::Phazed);
    for (int scene = 0; scene < 3; ++scene) {
        NotePattern& p = project.tracks[1].notes[scene][0];
        for (int step = 0; step < 16; step += 4) {
            const int slot = p.freeSlot();
            if (slot < 0) break;
            p.notes[slot].step = step, p.notes[slot].pitch = 45 + scene, p.notes[slot].length = 2, p.notes[slot].velocity = .8f;
        }
        session.sendNotePattern(1, scene);
    }
}

struct Rig {
    std::unique_ptr<Engine> engine{new Engine};
    std::unique_ptr<App> app{new App(*engine)};
    Input input;
    Uint32 clock = 1000;
    Rig(const std::string& songs, const std::string& spec) {
        mkdir(songs.c_str(), 0755);
        app->useBatteryFolder(songs);
        app->session().useSongFolder(songs, 1);
        fillLittleSong(*app);
        const std::string name = spec.substr(0, spec.find(' '));
        ControlMap map;
        StillOptions o;
        o.view = name.c_str(), o.demo = true, o.shot = "x", o.songs = songs.c_str();
        o.holdA = spec.find("--hold-a") != std::string::npos, o.holdY = spec.find("--hold-y") != std::string::npos;
        o.dice = spec.find("--dice") != std::string::npos, o.noMenu = spec.find("--no-menu") != std::string::npos;
        o.onName = spec.find("--on-name") != std::string::npos, o.onTempo = spec.find("--on-tempo") != std::string::npos;
        o.paint = spec.find("--paint-random") != std::string::npos ? 2 : spec.find("--paint") != std::string::npos ? 1 : 0;
        int ms = 250;
        setUpStill(*app, o, input, map, ms);
        SDL_Event event; // (the keys a still pushes: not wanted here, and not to be left for the next view)
        while (SDL_PollEvent(&event)) {
        }
    }
    void pass() {
        std::vector<float> out(2 * 256);
        engine->render(out.data(), 256);
        clock += 16;
        app->update(input, clock);
    }
};

void testEveryViewAtOne(const std::string& folder) {
    int views = 0, smoothAtOne = 0;
    for (int v = 0; v < stills::kViewCount; ++v) {
        Rig rig(folder + "/v" + std::to_string(v), stills::kViews[v]);
        for (int i = 0; i < 4; ++i) rig.pass();
        Surface plain(640, 480, 1.f, true), moved(660, 500, 1.f, true);
        const unsigned long before = smooth::shapesDrawn();
        {
            AtScale at(1.f, 0, 0);
            rig.app->draw(plain.r, *plain.fonts);
        }
        {
            AtScale at(1.f, 7, 5);
            rig.app->draw(moved.r, *moved.fonts);
        }
        ++views;
        if (smooth::shapesDrawn() != before) {
            ++smoothAtOne;
            std::printf("    %s: %lu smooth shapes at scale 1\n", stills::kViews[v], smooth::shapesDrawn() - before);
        }
    }
    CHECK(views == stills::kViewCount && views > 400);
    CHECK(smoothAtOne == 0);
    // ...and the same screens at 2.5 do draw them (the count is not zero by being blind).
    for (const char* view : {"fx", "fx-kind-tremolo", "mod-lfo", "phazed", "page4"}) {
        Rig rig(folder + "/sharp-" + view, view);
        for (int i = 0; i < 4; ++i) rig.pass();
        Surface phone(1700, 1300, 2.5f, true);
        const unsigned long before = smooth::shapesDrawn();
        {
            AtScale at(2.5f, 10, 10);
            rig.app->draw(phone.r, *phone.fonts);
        }
        const bool drew = smooth::shapesDrawn() > before;
        if (!drew) std::printf("    %s: no smooth shape at 2.5\n", view);
        CHECK(drew);
    }
}


// ---- each smooth shape's own pixels, in its view at 2.5 --------------------------------------------------------
// Batches 1 to 5 left five places where turning the smooth path off went unseen (each view draws other smooth shapes,
// and the old path's slanted pieces go through scaled::line, smooth too). The old path's pieces along an axis are
// boxes on whole pixels, and its points sit on 1x pixels; the smooth line is one strip at each point's own height,
// feathered all along. So: in the shape's own box, how many of the line's pixels are part lit (a blend of the line's
// colour and what is under it), against how many are fully lit.
struct LineInk {
    int full = 0, part = 0, columns = 0, hard = 0; // hard: a column whose first line pixel from the top is fully lit
};
LineInk lineInk(const Surface& s, int x0, int y0, int x1, int y1, SDL_Color line) {
    // What is under it: the commonest colour in the box.
    std::vector<std::pair<Uint32, int>> seen;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            const Uint32 v = s.at(x, y);
            bool found = false;
            for (auto& p : seen)
                if (p.first == v) ++p.second, found = true;
            if (!found && seen.size() < 64) seen.push_back({v, 1});
        }
    Uint32 under = 0;
    for (int i = 0, most = 0; i < static_cast<int>(seen.size()); ++i)
        if (seen[static_cast<std::size_t>(i)].second > most) most = seen[static_cast<std::size_t>(i)].second, under = seen[static_cast<std::size_t>(i)].first;
    const int ur = static_cast<int>((under >> 16) & 0xff), ug = static_cast<int>((under >> 8) & 0xff), ub = static_cast<int>(under & 0xff);
    const auto partOf = [&](int x, int y) { // 0 under, 1 the line, -1 neither
        const int c[3] = {s.red(x, y), s.green(x, y), s.blue(x, y)}, u[3] = {ur, ug, ub}, l[3] = {line.r, line.g, line.b};
        float t = -1.f;
        for (int k = 0; k < 3; ++k) {
            if (std::abs(l[k] - u[k]) < 40) {
                if (std::abs(c[k] - u[k]) > 12 && std::abs(c[k] - l[k]) > 12) return -1.f;
                continue;
            }
            const float tk = static_cast<float>(c[k] - u[k]) / static_cast<float>(l[k] - u[k]);
            if (t < 0.f) t = tk;
            else if (std::fabs(tk - t) > 0.15f) return -1.f;
        }
        return t < -0.05f || t > 1.05f ? -1.f : (t < 0.f ? 0.f : (t > 1.f ? 1.f : t));
    };
    LineInk ink;
    for (int x = x0; x < x1; ++x) {
        int first = -1;
        for (int y = y0; y < y1; ++y) {
            const float t = partOf(x, y);
            if (t >= 0.95f) ++ink.full;
            else if (t >= 0.1f) ++ink.part;
            if (t >= 0.1f && first < 0) first = y, ++ink.columns, ink.hard += t >= 0.95f;
        }
    }
    return ink;
}

struct PhoneView {
    Rig rig;
    Surface s{1600, 1200, 2.5f, true};
    PhoneView(const std::string& folder, const char* view) : rig(folder + "/own-" + view, view) {
        for (int i = 0; i < 4; ++i) rig.pass();
        s.clear();
        AtScale at(2.5f);
        rig.app->draw(s.r, *s.fonts);
        if (const char* keep = std::getenv("SHARP_KEEP_VIEWS")) SDL_SaveBMP(s.surface, (std::string(keep) + view + ".bmp").c_str());
    }
    LineInk ink(int x, int y, int w, int h, SDL_Color line) const { // a logical box
        return lineInk(s, static_cast<int>(x * 2.5f), static_cast<int>(y * 2.5f), static_cast<int>((x + w) * 2.5f), static_cast<int>((y + h) * 2.5f), line);
    }
};

void say(const char* what, const LineInk& k) {
    if (std::getenv("SHARP_SAY")) std::printf("    %s: full %d, part %d, columns %d, hard %d\n", what, k.full, k.part, k.columns, k.hard);
}

void testOwnShapes(const std::string& folder) {
    {
        PhoneView v(folder, "mod-lfo");
        const LineInk k = v.ink(ModScreen::kPicX, ModScreen::kPicY, ModScreen::kPicW, ModScreen::kPicH, ui::kText);
        say("mod lfo", k);
        // The old path is a 1x column a logical pixel, 3 real pixels wide on whole pixels: half its columns' tops hard.
        // The smooth line: about a quarter (the desk's renderer drops the faintest part of a feather; tests above).
        CHECK(k.columns > 300 && k.hard * 100 < k.columns * 40);
    }
    {
        PhoneView v(folder, "page1");
        const LineInk k = v.ink(ui::kScopeX + ui::kScopeLabelW + 2, ui::kScopeY + 2, ui::kScopeW - ui::kScopeLabelW - 4, ui::kScopeH - 4, ui::kTeal);
        say("scope strip", k);
        // Quiet (the song stopped): a level line. The old path draws it as a box on whole pixels, nothing part lit; the
        // smooth one sits at the sample's own height, half a 1x pixel down, so its edges fall inside pixels.
        CHECK(k.columns > 1000 && k.part * 2 > k.full && k.hard * 10 < k.columns);
    }
    {
        PhoneView v(folder, "phazed");
        const LineInk k = v.ink(SynthScreen::kMainScopeX + 2, SynthScreen::kAdvancedY + 24, SynthScreen::kMainScopeW - 4,
                                ui::kScopeY + ui::kScopeH - SynthScreen::kAdvancedY - 28, ui::kTeal);
        say("signal box", k);
        // One smooth line two wide against the old two 1x passes: the passes' strokes overlap, so more of the line is
        // fully lit for its edge (about 1.8 part-lit pixels to one fully lit, against 3 for the smooth line).
        CHECK(k.columns > 1000 && k.part * 10 > k.full * 25);
    }
    {
        PhoneView v(folder, "page4");
        const LineInk k = v.ink(10, 62, 620, 134, ui::kText);
        say("envelope", k);
        // The old path's level pieces are boxes on whole pixels: their columns' tops hard (15% of them, against 7%).
        CHECK(k.columns > 1000 && k.hard * 100 < k.columns * 10);
    }
    {
        PhoneView v(folder, "morph");
        const LineInk k = v.ink(10, SynthScreen::kPictureY + 3, 620, SynthScreen::kPictureH - 30, ui::kTeal);
        say("morph", k);
        // The old path joins 1x points: its level runs (the wave's tops) are hard boxes, over half the columns.
        CHECK(k.columns > 1000 && k.hard * 100 < k.columns * 30);
    }
    {
        // Batch 8: SONG's drum dots are round on the phone. A 1x box is 5 x 5 whole pixels in one shade a hit; a disc
        // has a soft edge, so the first drum cell holds many shades.
        PhoneView v(folder, "song");
        std::vector<Uint32> shades;
        for (int y = static_cast<int>(84 * 2.5f); y < static_cast<int>(118 * 2.5f); ++y)
            for (int x = static_cast<int>(76 * 2.5f); x < static_cast<int>(176 * 2.5f); ++x) {
                const Uint32 c = v.s.at(x, y);
                bool known = false;
                for (Uint32 seen : shades) known = known || seen == c;
                if (!known && shades.size() < 500) shades.push_back(c);
            }
        if (std::getenv("SHARP_SAY")) std::printf("    song dots: %d shades\n", static_cast<int>(shades.size()));
        CHECK(shades.size() > 4); // (boxes: 3 here, the ground and two hit levels; dots: a lit middle and a soft edge each)
    }
    {
        // Every dot one picture (smooth::dot): on twelve tracks (the narrowest cells), each lit run across a lone dot's
        // middle row the same width. (A disc at the step's own fraction: 6 or 7 by where it falls. Runs past 8 are two
        // hits a step apart, overlapping, as the 2 x 2 boxes do at 1x.)
        PhoneView v(folder, "song-mixer-12");
        const Uint32 ground = v.s.at(static_cast<int>(73 * 2.5f) + 3, static_cast<int>(80 * 2.5f) + 3);
        std::vector<int> widths;
        for (int lane = 0; lane < kDrumLanes; ++lane) {
            const int y = static_cast<int>(std::floor(2.5f * (80 + 5 + lane * 4))); // (the first scene's cells: y 80, a dot at y + 5 + lane 4)
            for (int t : {0, 5, 8, 11}) { // (the drum tracks: 1, 6, 9, 12; a cell is 39 wide from 72 + 40 t)
                const int x0 = static_cast<int>((72 + 40 * t + 3) * 2.5f), x1 = static_cast<int>((72 + 40 * t + 36) * 2.5f);
                for (int x = x0; x < x1; ++x) {
                    if (v.s.at(x, y) == ground || v.s.at(x - 1, y) != ground) continue;
                    int w = 0;
                    bool cream = true; // (the text's shades; not the purple line where a cell starts over)
                    while (v.s.at(x + w, y) != ground && w < 40) cream = cream && v.s.red(x + w, y) >= v.s.blue(x + w, y), ++w;
                    if (w <= 8 && cream) widths.push_back(w);
                }
            }
        }
        if (std::getenv("SHARP_SAY"))
            for (int w : widths) std::printf("    song dot width %d\n", w);
        bool oneWidth = widths.size() >= 5;
        for (int w : widths) oneWidth = oneWidth && w == widths[0];
        CHECK(oneWidth);
    }
}
} // namespace

int main(int argc, char** argv) {
    SDL_Init(SDL_INIT_EVENTS);
    if (argc > 1 && std::strcmp(argv[1], "views") == 0) {
        if (ttf().empty()) {
            std::printf("sharp_test: the lettering was not found\n");
            return 1;
        }
        testEveryViewAtOne(tempFolder("sharp"));
    } else {
        testNoAllocationOnceWarm();
        testLineEdges();
        testLineOneShade();
        testSharpCorner();
        testBand();
        testIcons();
        testScaledLine();
        testCurve();
        testVintageDots();
        testWavePicture();
        testKeyArrows();
        testSmallMarks();
        testScanLines();
        testMeterCells();
        testLevelBar();
        testDots();
        testOneFlag();
        testPhoneFrames();
        if (!ttf().empty()) testOwnShapes(tempFolder("sharp"));
        else std::printf("sharp_test: the lettering was not found\n"), ++failures;
    }
    std::printf(failures ? "sharp_test: %d FAILED\n" : "sharp_test: all passed\n", failures);
    return failures ? 1 : 0;
}
