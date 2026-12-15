#include "fx_picture.hpp"
#include "draw_scale.hpp"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <utility>
#include <vector>

#include "knob_art.hpp"
#include "smooth_draw.hpp"
#include "ui.hpp"

namespace apotheca {

using namespace ui;

namespace {

constexpr float kPi = 3.14159265358979f;
constexpr int kVintagePitch = 3; // VINTAGE's dotted grid: a dot every 3 logical pixels

const FxLive* gLive = nullptr; // the picture being drawn's (drawEffectPicture sets it)
bool playing() { return gLive && gLive->playing; }

float held(float v) { return v != v ? 0.f : (v < 0.f ? 0.f : (v > 1.f ? 1.f : v)); }

// Rectangles gathered by colour and drawn in one call each (a call a pixel is slow on the handheld's renderer). One
// that goes on from the last along its row, as tall and at the same height, makes the last longer: the same pixels in
// far fewer rectangles (a dial's pixels come a row at a time; the handheld's GPU is given each rectangle as two
// triangles: docs/dev/screens.md, "FX drawing"). Touching, it is the same pixels drawn once each, as before; over
// the last's own end (a curve's two-pixel columns) only when the colour is solid, where a pixel drawn twice is the
// pixel drawn once (every theme colour is).
struct Ink {
    SDL_Color colour;
    std::vector<SDL_Rect> rects;
    explicit Ink(SDL_Color c) : colour(c) {}
    void add(int x, int y, int w, int h) {
        if (w <= 0 || h <= 0) return;
        if (!rects.empty()) {
            SDL_Rect& last = rects.back();
            const int end = last.x + last.w;
            if (last.y == y && last.h == h && (x == end || (colour.a == 255 && x >= last.x && x < end))) {
                if (x + w > end) last.w = x + w - last.x;
                return;
            }
        }
        rects.push_back({x, y, w, h});
    }
    void draw(SDL_Renderer* r) const {
        if (rects.empty()) return;
        SDL_SetRenderDrawColor(r, colour.r, colour.g, colour.b, colour.a);
        scaled::fillRects(r, rects.data(), static_cast<int>(rects.size()));
    }
};

// The plot: what is drawn in, inside the picture's box.
struct Plot {
    int x, y, w, h;
    int yOf(float v) const { return y + h - 1 - static_cast<int>(std::round(held(v) * static_cast<float>(h - 1))); }
    int xOf(float t) const { return x + static_cast<int>(std::round(held(t) * static_cast<float>(w - 1))); }
};

// A curve over the plot, `fn(t)` 0..1 bottom to top for t 0..1 along it, two pixels thick; with `under`, filled down to
// `floor` (0..1) under it first.
bool sameColour(SDL_Color a, SDL_Color b) { return a.r == b.r && a.g == b.g && a.b == b.b; }

// The phone's curve (above scale 1): `fn` read once a REAL pixel across, the line one smooth strip two wide through
// the middle of the 1x line's two pixels, the area under it one strip down to its floor, NEON's afterglow a second line
// kGlowDrop under it. The same places as the 1x picture's, at the real pixels: no steps on a slope.
constexpr float kCurveW = 2.f, kGlowDrop = 3.f;
struct CurvePoints { // kept from frame to frame: the app thread's alone, so no allocation a curve
    std::vector<float> xy, xs, tops, floors, glow;
};
CurvePoints& curvePoints() {
    static CurvePoints points;
    return points;
}
template <typename Fn>
void sharpCurve(SDL_Renderer* r, const Plot& p, Fn fn, SDL_Color line, const SDL_Color* under, float floor, bool afterglow) {
    CurvePoints& c = curvePoints();
    const int n = static_cast<int>(std::ceil(static_cast<float>(p.w) * scaled::gPlace.scale)) + 1;
    c.xy.resize(static_cast<std::size_t>(2 * n)), c.xs.resize(static_cast<std::size_t>(n)), c.tops.resize(static_cast<std::size_t>(n));
    c.floors.assign(static_cast<std::size_t>(n), static_cast<float>(p.yOf(floor)));
    c.glow.clear();
    // A height as the 1x picture's yOf, unrounded: the middle of its two-pixel line.
    const auto yOf = [&](float v) { return static_cast<float>(p.y + p.h - 1) - held(v) * static_cast<float>(p.h - 1) + 1.f; };
    for (int i = 0; i < n; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(n - 1);
        const float x = static_cast<float>(p.x) + 0.5f + t * static_cast<float>(p.w - 1), y = yOf(fn(t));
        c.xy[static_cast<std::size_t>(2 * i)] = x, c.xy[static_cast<std::size_t>(2 * i + 1)] = y;
        c.xs[static_cast<std::size_t>(i)] = x, c.tops[static_cast<std::size_t>(i)] = y;
    }
    if (under) smooth::band(r, c.xs.data(), c.tops.data(), c.floors.data(), n, *under);
    if (afterglow) { // (as the 1x glow: only where it stays inside the plot, in pieces)
        const float bottom = static_cast<float>(p.y + p.h) - kCurveW / 2.f;
        const auto flush = [&] {
            if (c.glow.size() >= 4) smooth::polyline(r, c.glow.data(), static_cast<int>(c.glow.size() / 2), kCurveW, kLine);
            c.glow.clear();
        };
        for (int i = 0; i < n; ++i) {
            const float y = c.xy[static_cast<std::size_t>(2 * i + 1)] + kGlowDrop;
            if (y < bottom) c.glow.push_back(c.xy[static_cast<std::size_t>(2 * i)]), c.glow.push_back(y);
            else flush();
        }
        flush();
    }
    smooth::polyline(r, c.xy.data(), n, kCurveW, line, 0.5f);
}

template <typename Fn>
void curve(SDL_Renderer* r, const Plot& p, Fn fn, SDL_Color line, const SDL_Color* under = nullptr, float floor = 0.f) {
    const bool afterglow = fxStyle() == FxStyle::Neon && !sameColour(line, kLine) && !sameColour(line, kDim);
    if (scaled::sharp()) {
        sharpCurve(r, p, fn, line, under, floor, afterglow);
        return;
    }
    Ink ink(line), fillInk(under ? *under : line), glow(kLine);
    int last = -1;
    for (int i = 0; i < p.w; ++i) {
        const float t = p.w > 1 ? static_cast<float>(i) / static_cast<float>(p.w - 1) : 0.f;
        const int yy = p.yOf(fn(t));
        if (under) {
            const int base = p.yOf(floor);
            if (yy < base) fillInk.add(p.x + i, yy, 1, base - yy);
            else if (yy > base) fillInk.add(p.x + i, base, 1, yy - base);
        }
        const int from = last < 0 ? yy : (last < yy ? last : yy), to = last < 0 ? yy : (last > yy ? last : yy);
        ink.add(p.x + i, from, i + 1 < p.w ? 2 : 1, to - from + 2);
        if (afterglow && to + 4 < p.y + p.h) glow.add(p.x + i, from + 3, 1, to - from + 2);
        last = yy;
    }
    if (under) fillInk.draw(r);
    glow.draw(r);
    ink.draw(r);
}

// The grid behind a plot: eight columns and its foot.
void grid(SDL_Renderer* r, const Plot& p, float baseline = 0.f) {
    Ink ink(kPanel2), base(kLine);
    const FxStyle style = fxStyle();
    for (int i = 1; i < 8 && style != FxStyle::Clean; ++i) {
        if (style == FxStyle::Vintage && scaled::sharp()) {
            // The phone: the dots at a pitch of whole real pixels (the 1x pitch made real and rounded), each a thin
            // line's width square, so the row keeps one rhythm (3 logical is 7 or 8 real pixels by turns).
            const float s = scaled::gPlace.scale;
            const int dot = scaled::thinPixels(s), pitch = static_cast<int>(std::lround(kVintagePitch * s));
            const int x = scaled::edgeX(scaled::gPlace, static_cast<float>(p.x + p.w * i / 8));
            const int top = scaled::edgeY(scaled::gPlace, static_cast<float>(p.y)), end = scaled::edgeY(scaled::gPlace, static_cast<float>(p.y + p.h));
            SDL_SetRenderDrawColor(r, kPanel2.r, kPanel2.g, kPanel2.b, kPanel2.a);
            for (int y = top; y + dot <= end; y += pitch) scaled::fillReal(r, x, y, dot, dot);
        } else if (style == FxStyle::Vintage) {
            for (int y = p.y; y < p.y + p.h; y += kVintagePitch) ink.add(p.x + p.w * i / 8, y, 1, 1); // engraved: dotted
        } else {
            ink.add(p.x + p.w * i / 8, p.y, 1, p.h);
        }
    }
    base.add(p.x, p.yOf(baseline), p.w, 1);
    ink.draw(r);
    base.draw(r);
}

// A number from what a setting reads: the first in it ("-34 DB" -34, "4:1" 4), or with `last` the last ("1 IN 6" 6).
float readNumber(EffectKind kind, int index, const float* shown, bool last = false) {
    char text[48];
    effectParamText(kind, index, shown[index], text, sizeof text, shown);
    float found = 0.f;
    for (const char* c = text; *c;) {
        if ((*c >= '0' && *c <= '9') || ((*c == '-' || *c == '+') && c[1] >= '0' && c[1] <= '9')) {
            char* end = nullptr;
            found = std::strtof(c, &end);
            if (!last) return found;
            c = end && end > c ? end : c + 1;
        } else {
            ++c;
        }
    }
    return found;
}

// A time as a setting reads it, in steps of the song: "1/8" 2, "1/8 DOT" 3, "1/8 T" 4/3, "2 BARS" 32. 0: not a note.
float stepsOfText(const char* text) {
    float steps = 0.f;
    const char* slash = std::strchr(text, '/');
    if (slash && slash > text && slash[1] >= '0' && slash[1] <= '9') {
        const char* a = slash;
        while (a > text && a[-1] >= '0' && a[-1] <= '9') --a;
        const float top = std::strtof(a, nullptr), under = std::strtof(slash + 1, nullptr);
        if (under > 0.f) steps = 16.f * top / under;
    } else if (std::strstr(text, "BAR")) {
        const float n = std::strtof(text, nullptr);
        steps = 16.f * (n > 0.f ? n : 1.f);
    }
    if (steps > 0.f && std::strstr(text, "DOT")) steps *= 1.5f;
    if (steps > 0.f && (std::strstr(text, "TRIP") || std::strstr(text, " T"))) steps *= 2.f / 3.f;
    return steps;
}

unsigned hashOf(unsigned v) {
    v ^= v >> 16;
    v *= 0x7feb352dU;
    v ^= v >> 15;
    v *= 0x846ca68bU;
    v ^= v >> 16;
    return v;
}
float noiseAt(int i) { return static_cast<float>(hashOf(static_cast<unsigned>(i) * 2654435761U) & 0xffff) / 65535.f; }

struct Settings {
    EffectKind kind;
    const EffectInfo& info;
    const float* shown;
    int index(const char* name) const {
        for (int i = 0; i < info.params; ++i)
            if (info.paramNames[i] && std::strcmp(info.paramNames[i], name) == 0) return i;
        return -1;
    }
    float operator()(const char* name, float otherwise) const {
        const int i = index(name);
        return i < 0 ? otherwise : held(shown[i]);
    }
    int choice(const char* name) const {
        const int i = index(name), n = i < 0 ? 0 : effectChoices(kind, i);
        if (n <= 0) return 0;
        const int which = static_cast<int>(held(shown[i]) * static_cast<float>(n));
        return which >= n ? n - 1 : which;
    }
};

// ---- FILTER: the response, quiet to loud, low to high ----
float dbToV(float db) { return (db + 30.f) / 48.f; } // -30..+18 dB
float freqAt(float t) { return 20.f * std::pow(1000.f, t); }
float bell(float f, float centre, float octaves) {
    const float d = std::log2(f / centre) / octaves;
    return std::exp(-d * d);
}

void filterPicture(SDL_Renderer* r, const Plot& p, const Settings& s) {
    grid(r, p, dbToV(0.f));
    const float mix = s("MIX", 1.f);
    const auto wet = [&](float gain) { // the mix of the effect's gain with the plain sound, as dB
        const float g = mix * gain + (1.f - mix);
        return dbToV(20.f * std::log10(g < 1e-4f ? 1e-4f : g));
    };
    float markT = -1.f;
    std::function<float(float)> fn, shut; // shut: WAH's at rest, faint behind it
    switch (s.kind) {
    case EffectKind::Wah: {
        // A resonant low pass whose corner the playing moves (wah.cpp's numbers): playing, where this track's level
        // opens it now; still, where a hit at -20 dB would, so turning SENSE moves it. Faint behind, where it rests.
        const float sense = s("SENSE", 0.5f), q = std::pow(12.f, s("RESONANCE", 0.5f)), makeUp = 1.f / std::sqrt(q);
        float open = (playing() ? held(gLive->level) : 0.1f) * (1.f + 39.f * sense * sense);
        open = open > 1.f ? 1.f : std::sqrt(open);
        const auto at = [=](float hz) {
            return [=](float t) {
                const float x = freqAt(t) / hz;
                return wet(makeUp / std::sqrt((1.f - x * x) * (1.f - x * x) + (x / q) * (x / q)));
            };
        };
        const float hz = 250.f * std::pow(3500.f / 250.f, open);
        fn = at(hz), shut = at(250.f);
        markT = std::log(hz / 20.f) / std::log(1000.f);
        break;
    }
    case EffectKind::Band: {
        // band.cpp's shapes as the textbook curves they are (H(s) = (b2 s^2 + b1 s + b0) / (a2 s^2 + a1 s + a0)).
        const float f0 = freqAt(s("FREQ", s.info.defaults[0])), db = (2.f * s("GAIN", 0.5f) - 1.f) * 12.f;
        const float q = 0.3f * std::pow(100.f, s("Q", 0.3495f)), a = std::pow(10.f, db / 40.f), r = std::sqrt(a);
        const int shape = s.choice("SHAPE");
        float b2 = 1.f, b1 = a / q, b0 = 1.f, a2 = 1.f, a1 = 1.f / (a * q), a0 = 1.f; // BELL
        if (shape == 1) b1 = 0.f, a1 = 1.f / q;                                         // NOTCH
        else if (shape == 2) b2 = a, b1 = a * r / q, b0 = a * a, a2 = a, a1 = r / q, a0 = 1.f; // LOW SHELF
        else if (shape == 3) b2 = a * a, b1 = a * r / q, b0 = a, a2 = 1.f, a1 = r / q, a0 = a; // HIGH SHELF
        fn = [=](float t) {
            const float w = freqAt(t) / f0, w2 = w * w;
            const float top = (b0 - b2 * w2) * (b0 - b2 * w2) + (b1 * w) * (b1 * w), under = (a0 - a2 * w2) * (a0 - a2 * w2) + (a1 * w) * (a1 * w);
            return dbToV(10.f * std::log10(std::fmax(top, 1e-12f) / std::fmax(under, 1e-12f)));
        };
        markT = s("FREQ", s.info.defaults[0]);
        break;
    }
    case EffectKind::Comb: {
        const float f0 = 40.f * std::pow(50.f, s("PITCH", 0.5f)), g = 0.95f * s("FEEDBACK", 0.5f);
        fn = [=](float t) {
            const float f = freqAt(t), c = std::cos(2.f * kPi * f / f0);
            return wet(1.f / std::sqrt(1.f + g * g - 2.f * g * c) * (1.f - g * 0.5f));
        };
        markT = std::log(f0 / 20.f) / std::log(1000.f);
        break;
    }
    case EffectKind::Resonator: {
        // Its first 24 partials where the engine puts them (resonatorPartials), each a peak, the higher ones lower
        // (they die sooner); DECAY narrows them. The partials past 24 are too faint to draw.
        struct Places {
            float hz[24];
            int n;
        } at;
        at.n = resonatorPartials(s.shown, at.hz, 24);
        const float width = 0.16f - 0.13f * s("DECAY", 0.5f);
        fn = [=](float t) {
            const float f = freqAt(t);
            float g = 0.f, h = 2.5f;
            for (int m = 0; m < at.n; ++m, h *= 0.82f) g += h * bell(f, at.hz[m], width);
            return wet(g);
        };
        if (at.n > 0) markT = std::log(at.hz[0] / 20.f) / std::log(1000.f);
        break;
    }
    case EffectKind::Vowel: {
        static const float kF1[5] = {800.f, 400.f, 300.f, 450.f, 330.f}, kF2[5] = {1150.f, 2000.f, 2300.f, 800.f, 900.f};
        const float at = s("VOWEL", 0.f) * 4.f;
        const int a = at >= 4.f ? 3 : static_cast<int>(at);
        const float part = at - static_cast<float>(a), shift = std::pow(2.f, (s("SHIFT", 0.5f) - 0.5f) * 2.f);
        const float f1 = (kF1[a] + (kF1[a + 1] - kF1[a]) * part) * shift, f2 = (kF2[a] + (kF2[a + 1] - kF2[a]) * part) * shift;
        const float width = 0.9f - 0.65f * s("RESONANCE", 0.5f);
        fn = [=](float t) {
            const float f = freqAt(t);
            return wet(0.08f + 2.2f * bell(f, f1, width) + 1.6f * bell(f, f2, width));
        };
        markT = std::log(f1 / 20.f) / std::log(1000.f);
        break;
    }
    case EffectKind::Eq: {
        const float low = (s("LOW", 0.5f) - 0.5f) * 24.f, mid = (s("MID", 0.5f) - 0.5f) * 24.f, high = (s("HIGH", 0.5f) - 0.5f) * 24.f;
        const float centre = 100.f * std::pow(80.f, s("MID FREQ", 0.5f));
        fn = [=](float t) {
            const float f = freqAt(t);
            const float lowPart = 1.f / (1.f + std::pow(f / 200.f, 2.f)), highPart = 1.f / (1.f + std::pow(5000.f / f, 2.f));
            return dbToV(low * lowPart + mid * bell(f, centre, 1.2f) + high * highPart);
        };
        markT = std::log(centre / 20.f) / std::log(1000.f);
        break;
    }
    case EffectKind::Involution: {
        // The module's three responses as textbook curves at its cutoff (fx/involution.cpp): FORM from a 6-pole low
        // pass through the band to a 2-pole high pass, blended on the module's own S; RESONANCE the peak. CHAOS: the
        // reach the attractor moves the cutoff, faint behind (the module's 0.15 of the knob each way).
        const float res = s("RESONANCE", 0.5f), form = s("FORM", 0.f), chaos = s("CHAOS", 0.f);
        const float q = 0.707f + 4.f * res * res;
        const auto smooth = [](float t) { return t * t * (3.f - 2.f * t); };
        const auto at = [=](float knob) {
            const float k = knob < 0.f ? 0.f : (knob > 1.f ? 1.f : knob);
            const float fc = 20.f * std::pow(2.f, 10.f * k * std::sqrt(k));
            return [=](float t) {
                const float x = freqAt(t) / fc;
                const float one = 1.f / std::sqrt((1.f - x * x) * (1.f - x * x) + (x / q) * (x / q));
                const float low = one * one * one / (q * q), band = (x / q) * one, high = x * x * one;
                const float g = form < 0.5f ? low + (band - low) * smooth(form * 2.f) : band + (high - band) * smooth(form * 2.f - 1.f);
                return wet(g);
            };
        };
        const float cut = s("CUTOFF", 0.7f);
        fn = at(cut);
        if (chaos > 0.f) shut = at(cut - 0.15f * chaos);
        markT = std::log(20.f * std::pow(2.f, 10.f * cut * std::sqrt(cut)) / 20.f) / std::log(1000.f);
        break;
    }
    default: { // FILTER: low 12, low 24, band, DJ, high (`int(v * 5)`)
        const int type = s.choice("TYPE");
        const float cut = s("CUTOFF", 0.5f), q = 0.7f + 7.f * s("RESONANCE", 0.f) * s("RESONANCE", 0.f);
        // DJ: below the middle a low pass closing, above it a high pass opening.
        const bool dj = type == 3, high = type == 4 || (dj && cut > 0.5f);
        const float place = dj ? (cut > 0.5f ? (cut - 0.5f) * 2.f : cut * 2.f) : cut;
        const float fc = 20.f * std::pow(1000.f, place);
        fn = [=](float t) {
            const float x = freqAt(t) / fc;
            const float lp = 1.f / std::sqrt((1.f - x * x) * (1.f - x * x) + (x / q) * (x / q));
            float g = lp;
            if (type == 1) g = lp * lp * (q > 1.f ? 1.f / q : 1.f);
            else if (type == 2) g = (x / q) * lp;
            else if (high) g = x * x * lp;
            return wet(g);
        };
        markT = place;
        break;
    }
    }
    if (shut) curve(r, p, shut, kLine);
    curve(r, p, fn, kText, &kPanel2, dbToV(-30.f));
    if (markT >= 0.f && markT <= 1.f) fill(r, p.xOf(markT) - 2, p.yOf(fn(markT)) - 2, 6, 6, kBrass); // where it is set
}

// ---- DRIVE and CRUSH: two cycles of a sine through it, the plain one under it ----
void wavePicture(SDL_Renderer* r, const Plot& p, const Settings& s) {
    grid(r, p, 0.5f);
    // Playing, the sine is as loud as the track comes out: a quiet part bends less than a loud one.
    const float loud = playing() ? 0.12f + 0.88f * held(gLive->level) : 0.9f;
    const auto plain = [=](float t) { return loud * std::sin(2.f * kPi * 2.f * t); };
    curve(r, p, [&](float t) { return 0.5f + 0.45f * plain(t); }, kLine);
    const float mix = s("MIX", 1.f);
    std::function<float(float)> bent;
    switch (s.kind) {
    case EffectKind::Saturate: {
        const float k = 1.f + 6.f * s("DRIVE", 0.5f);
        const float lean = (s.choice("TYPE") % 2) ? 0.3f : 0.f;
        bent = [=](float t) { return (std::tanh(k * (plain(t) + lean)) - std::tanh(k * lean)) / std::tanh(k); };
        break;
    }
    case EffectKind::Fold: {
        const float g = 1.f + 4.f * s("DRIVE", 0.5f), off = (s("SYMMETRY", 0.5f) - 0.5f) * 0.8f;
        bent = [=](float t) { return std::sin(0.5f * kPi * g * (plain(t) + off)); };
        break;
    }
    case EffectKind::Fuzz: {
        const float k = 1.f + 30.f * s("FUZZ", 0.5f), gate = 0.35f * s("GATE", 0.f);
        bent = [=](float t) {
            const float in = plain(t);
            const float out = std::fabs(in) < gate ? 0.f : k * in;
            return out > 0.95f ? 0.95f : (out < -0.95f ? -0.95f : out);
        };
        break;
    }
    case EffectKind::Crush: {
        const float bits = readNumber(s.kind, 0, s.shown), levels = std::pow(2.f, bits - 1.f);
        const float every = readNumber(s.kind, 1, s.shown, true), hold = every < 1.f ? 1.f : every;
        const float steps = 2.f * 48.f / hold; // samples across the picture, as many as a coarse rate keeps
        bent = [=](float t) {
            const float held = std::floor(t * steps) / steps;
            const float v = plain(held < 0.f ? 0.f : held);
            return std::round(v * levels) / levels;
        };
        break;
    }
    case EffectKind::Ring: {
        const float cycles = 2.f + 22.f * s("FREQ", 0.3f) * s("FREQ", 0.3f);
        const bool square = s.choice("WAVE") > 0;
        bent = [=](float t) {
            const float c = std::sin(2.f * kPi * cycles * t);
            return plain(t) * (square ? (c >= 0.f ? 1.f : -1.f) : c);
        };
        break;
    }
    case EffectKind::Cross: {
        // The sound joined with the tone by the engine's own sums, at the level it joins at (0.7) and given back.
        const float cycles = 5.f + 14.f * s("PITCH", 0.5f);
        float shown[kEffectParams];
        for (int i = 0; i < kEffectParams; ++i) shown[i] = held(s.shown[i]);
        bent = [=](float t) {
            const float v = crossJoined(shown, 0.7f * std::sin(2.f * kPi * 2.f * t), std::sin(2.f * kPi * cycles * t)) * (loud / 0.7f);
            return v > 1.f ? 1.f : (v < -1.f ? -1.f : v);
        };
        break;
    }
    case EffectKind::Wear: {
        const float wow = s("WOW", 0.3f), dirt = s("DIRT", 0.3f), drops = s("DROPS", 0.f);
        bent = [=](float t) {
            const float bend = t + 0.03f * wow * std::sin(2.f * kPi * 1.3f * t);
            float v = 0.9f * std::sin(2.f * kPi * 2.f * bend) + 0.25f * dirt * (noiseAt(static_cast<int>(t * 400.f)) - 0.5f);
            if (drops > 0.f && noiseAt(static_cast<int>(t * 12.f) + 99) < 0.35f * drops) v *= 0.15f;
            return v;
        };
        break;
    }
    default: { // DRIVE
        const float k = 1.f + 12.f * s("DRIVE", 0.5f), out = 0.4f + 0.6f * s("OUTPUT", 1.f);
        bent = [=](float t) { return out * std::tanh(k * plain(t)) / std::tanh(k * 0.9f); };
        break;
    }
    }
    curve(r, p, [&](float t) { return 0.5f + 0.45f * (mix * bent(t) + (1.f - mix) * plain(t)); }, kText);
}

// ---- PITCH: the sound (faint) and the sound shifted, over two of its cycles; under them the two heads over a
// third of a second, as pitch.cpp turns them: one plays a piece of GRAIN / |1 - speed| alone, then the other takes
// over in 5 ms, the two adding to one (at no shift one stands still, at full) ----
void pitchPicture(SDL_Renderer* r, const Plot& p, const Settings& s) {
    grid(r, p, 0.f);
    const float semis = static_cast<float>(s.choice("PITCH") - 12) + (s("FINE", 0.5f) - 0.5f);
    const float speed = std::pow(2.f, semis / 12.f), turn = std::fabs(1.f - speed);
    const float grain = 0.02f + 0.1f * s("GRAIN", 0.4f), mix = s("MIX", 0.5f);
    const float loud = playing() ? 0.12f + 0.88f * held(gLive->level) : 0.9f;
    const Plot waves{p.x, p.y, p.w, p.h * 7 / 10};
    curve(r, waves, [&](float t) { return 0.5f + 0.47f * loud * (0.3f + 0.7f * (1.f - mix)) * std::sin(2.f * kPi * 2.f * t); }, kLine);
    curve(r, waves, [&](float t) { return 0.5f + 0.47f * loud * (0.3f + 0.7f * mix) * std::sin(2.f * kPi * 2.f * speed * t); }, kText);
    const Plot fades{p.x, p.y + p.h * 4 / 5, p.w, p.h - p.h * 4 / 5};
    const float pieces = turn < 1e-4f ? 0.f : 0.3f * turn / grain, cross = 0.005f / 0.3f; // across the picture, and a crossing
    for (int head = 1; head >= 0; --head) {
        curve(r, fades, [&](float t) {
            const float at = pieces * t, k = std::floor(at); // in pieces
            const float into = pieces > 0.f ? (at - k) / pieces : 1.f, u = k > 0.f && into < cross ? into / cross : 1.f;
            const float in = u * u * (3.f - 2.f * u);                      // the one coming in (the first piece: head 1's)
            return (static_cast<int>(k) % 2 == 1 - head) ? in : 1.f - in; // (the other going out)
        }, head == 0 ? kText : kDim);
    }
}

// ---- MOD: how it moves over four seconds ----
void movePicture(SDL_Renderer* r, const Plot& p, const Settings& s) {
    if (s.kind == EffectKind::Pitch) {
        pitchPicture(r, p, s);
        return;
    }
    grid(r, p, 0.f);
    // Four seconds across, at the rate it reads (in Hz, or a note of the song).
    const float seconds = 4.f, step = gLive ? gLive->stepSeconds : 0.125f;
    float cycles = 0.6f + 9.f * s("RATE", 0.3f) * s("RATE", 0.3f);
    if (const int rate = s.index("RATE"); rate >= 0) {
        char text[48];
        effectParamText(s.kind, rate, s.shown[rate], text, sizeof text, s.shown);
        const float notes = stepsOfText(text);
        const float hz = std::strstr(text, "HZ") ? std::strtof(text, nullptr) : (notes > 0.f ? 1.f / (notes * step) : 0.f);
        if (hz > 0.f) cycles = hz * seconds > 40.f ? 40.f : hz * seconds;
    }
    const float depth = s("DEPTH", 0.5f);
    // Where it is now: a purple line where the song is, a brass dot on the sweep. (The effect's own wave starts where
    // the sound after a rest does, so this is its speed, not its place.)
    const float now = playing() ? std::fmod(static_cast<float>(gLive->steps * gLive->stepSeconds), seconds) / seconds : -1.f;
    if (s.kind == EffectKind::Tremolo) {
        const int shape = s.choice("SHAPE");
        const auto wave = [=](float t) {
            const float ph = cycles * t - std::floor(cycles * t);
            switch (shape) {
            case 1: return ph < 0.5f ? 1.f : -1.f;                                            // square
            case 2: return ph < 0.5f ? 4.f * ph - 1.f : 3.f - 4.f * ph;                         // triangle
            case 3: return 2.f * noiseAt(static_cast<int>(cycles * t) + 7) - 1.f;              // random
            default: return std::sin(2.f * kPi * ph);
            }
        };
        const float spread = s("SPREAD", 0.f);
        if (spread > 0.01f) curve(r, p, [&](float t) { return 0.9f - 0.8f * depth * (0.5f + 0.5f * wave(t + spread * 0.5f / cycles)); }, kLine);
        const auto level = [&](float t) { return 0.9f - 0.8f * depth * (0.5f + 0.5f * wave(t)); };
        curve(r, p, level, kText, &kPanel2, 0.f);
        if (now >= 0.f) {
            fill(r, p.xOf(now), p.y, 1, p.h, kPurple);
            fill(r, p.xOf(now) - 3, p.yOf(level(now)) - 3, 7, 7, kBrass);
        }
        return;
    }
    const float spread = s("SPREAD", s.kind == EffectKind::Ensemble ? 0.5f : 0.f), fb = s("FEEDBACK", 0.f);
    const int voices = s.kind == EffectKind::Ensemble ? 3 : 1;
    for (int v = voices - 1; v >= 0; --v) {
        const float lag = static_cast<float>(v) * (0.15f + 0.6f * spread) / static_cast<float>(voices);
        curve(r, p, [&](float t) {
            const float sw = std::sin(2.f * kPi * (cycles * t + lag));
            const float sharp = fb > 0.f ? sw * (1.f + fb) / (1.f + fb * std::fabs(sw)) : sw; // feedback: a peakier sweep
            return 0.5f + 0.42f * (0.15f + 0.85f * depth) * sharp;
        }, v == 0 ? kText : kDim);
    }
    if (now >= 0.f) {
        const float sw = std::sin(2.f * kPi * cycles * now);
        const float sharp = fb > 0.f ? sw * (1.f + fb) / (1.f + fb * std::fabs(sw)) : sw;
        fill(r, p.xOf(now), p.y, 1, p.h, kPurple);
        fill(r, p.xOf(now) - 3, p.yOf(0.5f + 0.42f * (0.15f + 0.85f * depth) * sharp) - 3, 7, 7, kBrass);
    }
}

// ---- DELAY: the sound and its echoes along two bars ----
void echoPicture(SDL_Renderer* r, const Plot& p, const Settings& s) {
    const bool ping = s.kind == EffectKind::Ping;
    grid(r, p, ping ? 0.5f : 0.f);
    const float time = s("TIME", s("LENGTH", 0.4f));
    // Two bars across: an echo stands where it comes, in steps of the song, where the TIME reads as a note.
    constexpr float kAcross = 32.f;
    float gap = static_cast<float>(p.w) * (0.05f + 0.22f * time);
    for (const char* name : {"TIME", "LENGTH"}) {
        if (const int i = s.index(name); i >= 0) {
            char text[48];
            effectParamText(s.kind, i, s.shown[i], text, sizeof text, s.shown);
            if (const float steps = stepsOfText(text); steps > 0.f) gap = static_cast<float>(p.w) * steps / kAcross;
        }
    }
    if (gap < 5.f) gap = 5.f;
    // Playing: a purple line goes across with the song, and what it passes lights up for a step (a hit on every
    // second bar's top and its echoes, as the picture has them).
    const float head = playing() ? static_cast<float>(std::fmod(gLive->steps, static_cast<double>(kAcross))) / kAcross : -1.f;
    const float flash = static_cast<float>(p.w) * 1.5f / kAcross;
    const auto lit = [&](float x) { const float hx = static_cast<float>(p.x) + head * static_cast<float>(p.w); return head >= 0.f && x <= hx && hx - x < flash; };
    float loss = 0.12f + 0.8f * s("FEEDBACK", 0.4f);
    if (loss > 0.94f) loss = 0.94f;
    const float mix = s("MIX", 0.5f), age = s("AGE", 0.f);
    Ink dry(kText), echo(kBrass), faint(kDim), ramp(kPanel2), now(kText);
    const auto put = [&](Ink& ink, float x, float amp, int width, int side) {
        const int hh = static_cast<int>(std::round(amp * static_cast<float>(ping ? p.h / 2 - 2 : p.h - 2)));
        const int left = static_cast<int>(x) - width / 2;
        if (ping) {
            if (side >= 0) ink.add(left, p.yOf(0.5f) - hh, width, hh);
            if (side <= 0) ink.add(left, p.yOf(0.5f) + 1, width, hh);
        } else {
            ink.add(left, p.y + p.h - 1 - hh, width, hh);
        }
        return hh;
    };
    float x = static_cast<float>(p.x) + 4.f;
    put(dry, x, 1.f, 4, 0);
    if (s.kind == EffectKind::Stutter) {
        // A slice caught and played again: REPEATS blocks, each the slice's length.
        const int repeats = 2 + static_cast<int>(6.f * s("REPEATS", 0.4f));
        const float chance = 0.25f + 0.75f * s("CHANCE", 1.f), width = 6.f + 26.f * time;
        x += gap * 0.6f;
        for (int k = 0; k < repeats && x + width < p.x + p.w; ++k, x += width + 3.f)
            put(lit(x + width / 2.f) ? now : (k % 3 == 2 && chance < 0.6f ? faint : echo), x + width / 2.f, (0.35f + 0.6f * mix) * (k == 0 ? 1.f : 0.95f), static_cast<int>(width), 0);
        dry.draw(r);
        faint.draw(r);
        echo.draw(r);
        now.draw(r);
        if (head >= 0.f) fill(r, p.xOf(head), p.y, 1, p.h, kPurple);
        return;
    }
    if (s.kind == EffectKind::Grains) {
        // A cloud of grains after the sound, each at a place of its own (the same every time it is drawn): as wide as
        // SIZE, as many as DENSITY reads, as tall as MIX; PITCH up lifts them off the floor, PITCH down makes them
        // smaller (never below the box). A grain forwards rises quickly and falls slowly, as a sound does; backwards
        // the other way round, and dimmer.
        const float size = s("SIZE", 0.65f), pitch = s("PITCH", 0.5f);
        const bool backwards = size < 1.f / 3.f;
        const float longness = backwards ? 1.f - 3.f * size : 1.5f * (size - 1.f / 3.f); // 0 the shortest, 1 the longest
        const int width = 3 + static_cast<int>(longness * 0.2f * static_cast<float>(p.w));
        const float each = readNumber(s.kind, s.index("DENSITY"), s.shown); // grains a second, as it reads
        const int count = 2 + static_cast<int>(std::round(22.f * std::log10(1.f + each) / std::log10(75.f)));
        const float shift = (pitch - 0.5f) * 0.4f; // -0.2 to 0.2 of the box
        const float tall = (0.25f + 0.45f * mix) * static_cast<float>(p.h - 2) * (shift < 0.f ? 1.f + 2.f * shift : 1.f);
        const float lift = shift > 0.f ? shift * static_cast<float>(p.h) : 0.f;
        const int from = static_cast<int>(x) + 6, room = p.x + p.w - width - from;
        Ink grain(kBrass), back(kDim);
        for (int k = 0; k < count && room > 0; ++k) {
            const int gx = from + static_cast<int>(noiseAt(k + 17) * static_cast<float>(room));
            const float up = backwards ? 0.67f : 0.33f;
            Ink& ink = lit(static_cast<float>(gx + width / 2)) ? now : (backwards ? back : grain);
            const float h = tall * (0.55f + 0.45f * noiseAt(k + 101));
            for (int c = 0; c < width; ++c) {
                const float t = (static_cast<float>(c) + 0.5f) / static_cast<float>(width);
                const float e = t < up ? t / up : (1.f - t) / (1.f - up);
                const int ih = static_cast<int>(std::round(h * e * e * (3.f - 2.f * e)));
                int top = p.y + p.h - 1 - static_cast<int>(std::round(lift)) - ih;
                top = top < p.y ? p.y : top;
                ink.add(gx + c, top, 1, p.y + p.h - 1 - static_cast<int>(std::round(lift)) - top);
            }
        }
        dry.draw(r);
        back.draw(r);
        grain.draw(r);
        now.draw(r);
        if (head >= 0.f) fill(r, p.xOf(head), p.y, 1, p.h, kPurple);
        return;
    }
    float amp = 0.3f + 0.65f * mix;
    for (int n = 1; n < 40 && amp > 0.03f; ++n) {
        x += gap;
        if (x > p.x + p.w - 4) break;
        const int width = 4 + static_cast<int>(age * static_cast<float>(n) * 1.5f);
        if (s.kind == EffectKind::Reverse) {
            // Played backwards: each echo swells up to its place.
            const int hh = static_cast<int>(amp * static_cast<float>(p.h - 2)), len = static_cast<int>(gap * 0.8f);
            for (int i = 0; i < len; ++i) {
                const int ih = hh * (i + 1) / len;
                ramp.add(static_cast<int>(x) - len + i, p.y + p.h - 1 - ih, 1, ih);
            }
        }
        put(lit(x) ? now : (n > 6 && age > 0.3f ? faint : echo), x, amp, width, ping ? (n % 2 ? -1 : 1) : 0);
        amp *= loss;
    }
    ramp.draw(r);
    dry.draw(r);
    faint.draw(r);
    echo.draw(r);
    now.draw(r);
    if (head >= 0.f) fill(r, p.xOf(head), p.y, 1, p.h, kPurple);
}

// ---- REVERB: the tail, the hit first ----
void tailPicture(SDL_Renderer* r, const Plot& p, const Settings& s) {
    grid(r, p, 0.f);
    const float decay = s("DECAY", s("SIZE", 0.5f));
    const float rate = 1.5f + 9.f * (1.f - decay) * (1.f - decay);
    const float pre = s.kind == EffectKind::Plate ? 0.12f * s("PRE", 0.f) : 0.02f;
    const float bloom = s.kind == EffectKind::Bloom ? s("BLOOM", 0.5f) : 0.f;
    const float drip = s.kind == EffectKind::Spring ? s("DRIP", 0.5f) : 0.f;
    const float density = s.kind == EffectKind::Reverb ? 0.4f + 0.6f * s("SIZE", 0.5f) : 1.f;
    const float mix = s("MIX", 0.5f);
    const auto envelope = [=](float t) {
        if (t < pre) return 0.f;
        const float u = t - pre;
        float e = std::exp(-u * rate);
        if (bloom > 0.f) {
            const float swell = 1.f - std::exp(-u * (40.f - 34.f * bloom));
            e *= swell;
        }
        if (drip > 0.f) e *= 1.f - 0.45f * drip * (0.5f + 0.5f * std::cos(2.f * kPi * 14.f * u));
        return (0.25f + 0.7f * mix) * e;
    };
    Ink body(kLine), sparkle(kBrass);
    for (int i = 6; i < p.w; i += 2) {
        const float t = static_cast<float>(i) / static_cast<float>(p.w - 1);
        if (noiseAt(i) > density) continue;
        const int hh = static_cast<int>(envelope(t) * (0.45f + 0.55f * noiseAt(i + 5000)) * static_cast<float>(p.h - 2));
        body.add(p.x + i, p.y + p.h - 1 - hh, 1, hh);
    }
    if (s.kind == EffectKind::Shimmer) {
        // The octaves climbing out of the tail.
        const float amount = s("SHIMMER", 0.5f);
        for (int k = 0; k < 60; ++k) {
            if (noiseAt(k + 900) > amount) continue;
            const float t = 0.08f + 0.9f * noiseAt(k + 1900);
            const int yy = p.yOf(envelope(t) + 0.08f + 0.5f * noiseAt(k + 2900) * (1.f - t));
            sparkle.add(p.xOf(t), yy, 2, 2);
        }
    }
    // The hit: playing, as loud as the track comes out now.
    const int hitH = playing() ? 2 + static_cast<int>(held(gLive->level) * static_cast<float>(p.h - 4)) : p.h - 2;
    fill(r, p.x + 1, p.y + p.h - 1 - hitH, 4, hitH, kText);
    body.draw(r);
    curve(r, Plot{p.x + 6, p.y, p.w - 6, p.h}, [&](float t) { return envelope(t * (1.f - 6.f / static_cast<float>(p.w)) + 6.f / static_cast<float>(p.w)); }, kText);
    sparkle.draw(r);
}

// ---- LEVEL: what it does to the level; COMP and LIMITER as a curve of sound in against sound out ----
void meterCells(SDL_Renderer* r, int x, int y, int w, int h, float dB) {
    const int cells = static_cast<int>(kMeterFullDb / 2.f), gap = 2;
    const int lit = static_cast<int>(std::floor((dB < 0.f ? 0.f : dB) / 2.f + 0.5f));
    if (scaled::sharp()) { // the phone: the cells shared out in real pixels, so every cell and gap is one size (within a pixel)
        const scaled::Place& at = scaled::gPlace;
        const int left = scaled::edgeX(at, static_cast<float>(x)), across = scaled::edgeX(at, static_cast<float>(x + w)) - left;
        const int foot = scaled::edgeY(at, static_cast<float>(y + h)), tall = foot - scaled::edgeY(at, static_cast<float>(y));
        const int realGap = scaled::pitchPixels(at, gap), on = lit < cells ? lit : cells;
        for (int pass = 0; pass < 2; ++pass) { // (the unlit first, as below)
            const SDL_Color c = pass ? kBrass : kPanel2;
            SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
            for (int k = pass ? 0 : on; k < (pass ? on : cells); ++k) {
                const int top = foot - (tall + realGap) * (k + 1) / cells, bottom = foot - (tall + realGap) * k / cells - realGap;
                scaled::fillReal(r, left, top, across, bottom - top);
            }
        }
        return;
    }
    Ink on(kBrass), off(kPanel2);
    for (int c = 0; c < cells; ++c) {
        // Up from the foot, as a level does: one cell a 2 dB.
        const int top = y + h - (h + gap) * (c + 1) / cells, bottom = y + h - (h + gap) * c / cells - gap;
        (c < lit ? on : off).add(x, top, w, bottom - top);
    }
    off.draw(r);
    on.draw(r);
}

void levelPicture(SDL_Renderer* r, const Plot& p, const Settings& s, float meterDb, float secondDb) {
    const bool meter = effectMeterParam(s.kind) >= 0;
    const int meterW = 22;
    Plot left{p.x, p.y, p.w - (meter ? meterW + 14 : 0), p.h};
    if (meter && effectSecondMeterParam(s.kind) >= 0) {
        // MASTER: two columns, the compressor's and the limiter's.
        meterCells(r, p.x + p.w - meterW, p.y, 10, p.h, meterDb);
        meterCells(r, p.x + p.w - 10, p.y, 10, p.h, secondDb);
    } else if (meter) {
        meterCells(r, p.x + p.w - meterW, p.y, meterW, p.h, meterDb);
    }
    if (s.kind == EffectKind::Comp || s.kind == EffectKind::Limiter || s.kind == EffectKind::Master) {
        // In and out, -60 to 0 dB each way, on a square.
        const int side = left.h;
        const Plot sq{left.x + (left.w - side) / 2, left.y, side, side};
        Ink lines(kPanel2);
        for (int i = 1; i < 4; ++i) {
            lines.add(sq.x + sq.w * i / 4, sq.y, 1, sq.h);
            lines.add(sq.x, sq.y + sq.h * i / 4, sq.w, 1);
        }
        lines.draw(r);
        curve(r, sq, [](float t) { return t; }, kLine); // nothing done
        float thr, ratio, gain = 0.f, top = 1000.f;
        if (s.kind == EffectKind::Master) {
            // The compressor's curve (its make-up follows the music, so it is left out), then LOUD and the CEILING.
            masterShape(s.shown, &thr, &ratio, &gain, &top);
            if (top > 0.f) top = 1000.f; // (OFF: no top)
        } else if (s.kind == EffectKind::Comp) {
            thr = readNumber(s.kind, 0, s.shown);
            ratio = readNumber(s.kind, 1, s.shown);
        } else {
            gain = readNumber(s.kind, 0, s.shown);
            thr = readNumber(s.kind, 1, s.shown); // the ceiling
            ratio = 1000.f;
        }
        if (ratio < 1.f) ratio = 1.f;
        const float mix = s("MIX", 1.f);
        const bool master = s.kind == EffectKind::Master;
        const auto out = [=](float in) {
            if (master) {
                const float c = in < thr ? in : thr + (in - thr) / ratio, g = c + gain;
                return g < top ? g : top;
            }
            const float g = in + gain, done = g < thr ? g : thr + (g - thr) / ratio;
            return mix * done + (1.f - mix) * in;
        };
        curve(r, sq, [&](float t) { return (out(-60.f + 60.f * t) + 60.f) / 60.f; }, kTeal);
        const float knee = master ? (ratio > 1.f ? thr : -100.f) : thr - gain;
        if (knee > -60.f && knee < 0.f) fill(r, sq.xOf((knee + 60.f) / 60.f) - 2, sq.yOf(((master ? knee + gain : thr) + 60.f) / 60.f) - 2, 6, 6, kLine);
        if (playing() && gLive->level > 0.001f) {
            // Where the track's sound is on the curve just now: in at its level, out where the curve takes it.
            float in = 20.f * std::log10(gLive->level);
            in = in < -60.f ? -60.f : (in > 0.f ? 0.f : in);
            const float o = out(in) < -60.f ? -60.f : (out(in) > 0.f ? 0.f : out(in));
            fill(r, sq.xOf((in + 60.f) / 60.f), sq.y, 1, sq.h, kPurple);
            fill(r, sq.xOf((in + 60.f) / 60.f) - 3, sq.yOf((o + 60.f) / 60.f) - 3, 7, 7, kBrass);
        }
        return;
    }
    grid(r, left, 0.f);
    if (s.kind == EffectKind::Duck) {
        // A bar of four hits: the level dips at each and comes back.
        const float amount = s("AMOUNT", 0.5f), release = 0.02f + 0.35f * s("RELEASE", 0.4f);
        curve(r, left, [=](float t) {
            const float since = t * 4.f - std::floor(t * 4.f);
            return 0.9f - 0.8f * amount * std::exp(-since / (release * 4.f));
        }, kText, &kPanel2, 0.f);
        Ink hits(kBrass);
        for (int k = 0; k < 4; ++k) hits.add(left.x + left.w * k / 4, left.y + left.h - 6, 3, 6);
        hits.draw(r);
        if (playing()) fill(r, left.xOf(static_cast<float>(std::fmod(gLive->steps, 16.0)) / 16.f), left.y, 1, left.h, kPurple); // a bar across
        return;
    }
    // SNAP: a hit's level, its front made sharper or softer and its tail longer or shorter.
    const float attack = s("ATTACK", 0.5f) - 0.5f, sustain = s("SUSTAIN", 0.5f) - 0.5f;
    curve(r, left, [](float t) { return 0.75f * std::exp(-t * 6.f) * (t < 0.02f ? t / 0.02f : 1.f); }, kLine);
    curve(r, left, [=](float t) {
        const float front = t < 0.02f ? t / 0.02f : 1.f;
        const float peak = 1.f + 0.9f * attack * std::exp(-t * 40.f);
        return 0.75f * front * peak * std::exp(-t * 6.f * (1.f - 0.8f * sustain));
    }, kText, &kPanel2, 0.f);
}

} // namespace

FxStyle fxStyle() {
    const char* name = gTheme.name ? gTheme.name : "";
    if (!std::strcmp(name, "BROWN") || !std::strcmp(name, "GRUVBOX")) return FxStyle::Vintage;
    if (!std::strcmp(name, "DRACULA") || !std::strcmp(name, "TOKYO") || !std::strcmp(name, "MONOKAI")) return FxStyle::Neon;
    return FxStyle::Clean;
}

void drawEffectPicture(SDL_Renderer* r, int x, int y, int w, int h, EffectKind kind, const float* shown, float meterDb, const FxLive& live, float secondDb) {
    box(r, x, y, w, h, kPanel, kLine);
    if (kind == EffectKind::None) return;
    gLive = &live;
    struct Done { ~Done() { gLive = nullptr; } } done;
    const Settings s{kind, effectInfo(kind), shown};
    const Plot p{x + 12, y + 12, w - 24, h - 24};
    switch (effectInfo(kind).family) {
    case EffectFamily::Filter: filterPicture(r, p, s); break;
    case EffectFamily::Drive:
    case EffectFamily::Crush: wavePicture(r, p, s); break;
    case EffectFamily::Mod: movePicture(r, p, s); break;
    case EffectFamily::Delay: echoPicture(r, p, s); break;
    case EffectFamily::Reverb: tailPicture(r, p, s); break;
    case EffectFamily::Level: levelPicture(r, p, s, meterDb, secondDb); break;
    default: break;
    }
}

SDL_Point dialPoint(int cx, int cy, float radius, float part) {
    const float a = (kDialFrom + kDialSweep * held(part)) * kPi / 180.f;
    return {cx + static_cast<int>(std::floor(radius * std::cos(a))), cy + static_cast<int>(std::floor(radius * std::sin(a)))};
}

namespace {

// A dial worked out is kept with everything it was worked out from (its place, size, setting, colours and the
// theme's style and colours): drawn again the same, it is the same rectangles, not 5,000 pixels' square roots and
// angles again. Anything different is worked out afresh, so a kept one is never out of date.
struct DialKey {
    int cx, cy, radius, ring, choices, which;
    float part, mark; // (mark: NaN kept as "none", so two of them are the same)
    bool marked, fromMiddle;
    FxStyle style;
    SDL_Color lit, line, panel, panel2, text, brass;
};
bool sameColour4(SDL_Color a, SDL_Color b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; }
bool sameBits(float a, float b) { return std::memcmp(&a, &b, sizeof a) == 0; }
bool sameDial(const DialKey& a, const DialKey& b) {
    return a.cx == b.cx && a.cy == b.cy && a.radius == b.radius && a.ring == b.ring && a.choices == b.choices && a.which == b.which &&
           sameBits(a.part, b.part) && a.marked == b.marked && (!a.marked || sameBits(a.mark, b.mark)) && a.fromMiddle == b.fromMiddle &&
           a.style == b.style && sameColour4(a.lit, b.lit) && sameColour4(a.line, b.line) && sameColour4(a.panel, b.panel) &&
           sameColour4(a.panel2, b.panel2) && sameColour4(a.text, b.text) && sameColour4(a.brass, b.brass);
}
struct KeptDial {
    DialKey key;
    std::vector<Ink> inks; // in the order drawn
};
constexpr std::size_t kDialsKept = 32; // a screen has at most a dozen; the rest is room for a turn
std::vector<KeptDial> gKeptDials;
std::size_t gNextKept = 0;
unsigned long gDialsWorkedOut = 0;

std::vector<Ink> workOutDial(int cx, int cy, int radius, int ring, float part, int choices, int which, SDL_Color lit, float mark, bool fromMiddle,
                             FxStyle style) {
    // Where a pixel's centre stands on the ring: how far round it is (0..1), or past the end (> 1, the gap at the foot).
    const auto round = [&](int px, int py, float* d) {
        const float dx = static_cast<float>(px - cx) + 0.5f, dy = static_cast<float>(py - cy) + 0.5f;
        *d = std::sqrt(dx * dx + dy * dy);
        float a = std::atan2(dy, dx) * 180.f / kPi - kDialFrom;
        while (a < 0.f) a += 360.f;
        return a / kDialSweep;
    };
    const float low = fromMiddle ? (part < 0.5f ? part : 0.5f) : 0.f, high = fromMiddle ? (part < 0.5f ? 0.5f : part) : part;
    const auto litAt = [&](float t) { return t >= low && t <= high && !(fromMiddle && high - low < 0.004f); };
    Ink on(lit), off(kLine), face(kPanel2), pointer(style == FxStyle::Neon ? lit : kText), brass(kBrass), engraved(kLine), knurl(kPanel);
    const float inner = static_cast<float>(radius - ring), faceR = static_cast<float>(radius - ring - 3);
    const int reach = radius + 6;
    for (int py = cy - reach; py <= cy + reach; ++py) {
        for (int px = cx - reach; px <= cx + reach; ++px) {
            float d;
            const float t = round(px, py, &d);
            if (d <= faceR) {
                // VINTAGE: the cap's knurled edge, a notch every twelve degrees.
                const bool notch = style == FxStyle::Vintage && d > faceR - 2.5f && static_cast<int>(std::floor(t * kDialSweep / 12.f + 100.f)) % 2 == 0;
                (notch ? knurl : face).add(px, py, 1, 1);
            } else if (choices <= 0 && d >= inner && d < static_cast<float>(radius) && t <= 1.f) {
                (litAt(t) ? on : off).add(px, py, 1, 1);
            } else if (style == FxStyle::Neon && choices <= 0 && d >= radius + 1.5f && d < radius + 2.5f && litAt(t)) {
                on.add(px, py, 1, 1); // NEON: a glow ring outside the lit arc
            }
        }
    }
    if (fromMiddle) {
        // The detent: a dim mark over the top, where the preset is as it was made.
        const SDL_Point at = dialPoint(cx, cy, static_cast<float>(radius) + 4.f, 0.5f);
        engraved.add(at.x - 1, at.y - 2, 2, 3);
    }
    if (style == FxStyle::Vintage) {
        // An engraved scale round the ring: eleven ticks, the ends and the middle longer.
        for (int k = 0; k <= 10; ++k) {
            const float t = static_cast<float>(k) / 10.f, out = static_cast<float>(radius) + (k % 5 == 0 ? 5.f : 3.5f);
            for (float d = static_cast<float>(radius) + 2.f; d <= out; d += 0.5f) {
                const SDL_Point at = dialPoint(cx, cy, d, t);
                engraved.add(at.x, at.y, 1, 1);
            }
        }
    }
    float shownPart = part;
    if (choices > 0) {
        // A dot a choice, round the ring's middle; the one it is, larger and lit.
        const float mid = static_cast<float>(radius) - static_cast<float>(ring) / 2.f;
        for (int c = 0; c < choices; ++c) {
            const float t = choices > 1 ? static_cast<float>(c) / static_cast<float>(choices - 1) : 0.5f;
            const SDL_Point at = dialPoint(cx, cy, mid, t);
            const int size = c == which ? 6 : 3;
            (c == which ? on : off).add(at.x - size / 2, at.y - size / 2, size, size);
        }
        shownPart = choices > 1 ? static_cast<float>(which) / static_cast<float>(choices - 1) : 0.5f;
    }
    if (style == FxStyle::Clean) {
        // CLEAN: the pointer is a dot near the cap's edge.
        const SDL_Point at = dialPoint(cx, cy, faceR - 5.f, shownPart);
        pointer.add(at.x - 2, at.y - 2, 4, 4);
    } else {
        // The pointer: from near the middle out to the cap's edge, two pixels wide.
        for (float k = faceR * 0.35f; k <= faceR - 1.f; k += 0.5f) {
            const SDL_Point at = dialPoint(cx, cy, k, shownPart);
            pointer.add(at.x, at.y, 2, 2);
        }
    }
    if (mark == mark && choices <= 0) {
        // A MOD runs on it: a brass tick across the ring, standing out past it, where the setting is given now.
        for (float k = inner - 3.f; k <= static_cast<float>(radius) + 3.f; k += 0.5f) {
            const SDL_Point at = dialPoint(cx, cy, k, mark);
            brass.add(at.x, at.y, 2, 2);
        }
    }
    // (The order they are drawn in.)
    return {face, knurl, engraved, off, on, pointer, brass};
}

// A dial above scale 1 (the phone): the same parts, drawn at the real pixels. The value's ring, the glow, the scale,
// the detent, the choices' dots and a MOD's brass tick are smooth shapes in the theme's colours; the knob inside the
// ring is the owner's art (knob_art.hpp: the house knob, or the attenuverter for a dial turned from the middle),
// turned to the value. Ring, dots and tick go round the art's own sweep, so the pointer and the lit end agree.
// Without the art (none loaded) the knob is a smooth face and pointer instead.
void drawDialAtScale(SDL_Renderer* r, int cx, int cy, int radius, int ring, float part, int choices, int which, SDL_Color lit, float mark,
                     bool fromMiddle, FxStyle style) {
    const KnobKind kind = fromMiddle ? KnobKind::Attenuverter : KnobKind::Vintage;
    const auto angle = [&](float t) { return knobScreenAngle(kind, t); };
    const auto along = [&](float t, float d, float* x, float* y) {
        const float a = angle(t) * kPi / 180.f;
        *x = static_cast<float>(cx) + d * std::cos(a), *y = static_cast<float>(cy) + d * std::sin(a);
    };
    const auto tick = [&](float t, float from, float to, float width, SDL_Color c) {
        float x0, y0, x1, y1;
        along(t, from, &x0, &y0), along(t, to, &x1, &y1);
        smooth::stroke(r, x0, y0, x1, y1, width, c);
    };
    const float x = static_cast<float>(cx), y = static_cast<float>(cy), outer = static_cast<float>(radius), inner = static_cast<float>(radius - ring);
    const float low = fromMiddle ? (part < 0.5f ? part : 0.5f) : 0.f, high = fromMiddle ? (part < 0.5f ? 0.5f : part) : part;
    const bool anyLit = !(fromMiddle && high - low < 0.004f) && high > low;
    if (choices <= 0) {
        smooth::arc(r, x, y, inner, outer, angle(0.f), angle(1.f), kLine);
        if (anyLit) smooth::arc(r, x, y, inner, outer, angle(low), angle(high), lit);
        if (anyLit && style == FxStyle::Neon) smooth::arc(r, x, y, outer + 1.5f, outer + 2.5f, angle(low), angle(high), lit); // the glow
    }
    if (fromMiddle) tick(0.5f, outer + 2.5f, outer + 5.f, 2.f, kLine); // the detent over the top
    if (style == FxStyle::Vintage)                                       // the engraved scale, the ends and the middle longer
        for (int k = 0; k <= 10; ++k) tick(static_cast<float>(k) / 10.f, outer + 2.f, outer + (k % 5 == 0 ? 5.f : 3.5f), 1.f, kLine);
    float shownPart = part;
    if (choices > 0) {
        const float mid = outer - static_cast<float>(ring) / 2.f;
        for (int c = 0; c < choices; ++c) {
            const float t = choices > 1 ? static_cast<float>(c) / static_cast<float>(choices - 1) : 0.5f;
            float dx, dy;
            along(t, mid, &dx, &dy);
            smooth::disc(r, dx, dy, c == which ? 3.f : 1.5f, c == which ? lit : kLine);
        }
        shownPart = choices > 1 ? static_cast<float>(which) / static_cast<float>(choices - 1) : 0.5f;
    }
    // The knob: inside the ring with a little room.
    const float knob = 2.f * (inner - 1.5f);
    if (!(gKnobArt && gKnobArt->draw(kind, x, y, knob, shownPart))) {
        const float faceR = inner - 3.f;
        smooth::disc(r, x, y, faceR, kPanel2);
        tick(shownPart, faceR * 0.35f, faceR - 1.f, 2.f, style == FxStyle::Neon ? lit : kText);
    }
    if (mark == mark && choices <= 0) tick(held(mark), inner - 3.f, outer + 3.f, 2.f, kBrass); // a MOD's brass tick
}

} // namespace

unsigned long dialsWorkedOut() { return gDialsWorkedOut; }
std::size_t dialsKept() { return gKeptDials.size(); }

void drawDial(SDL_Renderer* r, int cx, int cy, int radius, int ring, float part, int choices, int which, SDL_Color lit, float mark,
              bool fromMiddle) {
    part = held(part);
    const FxStyle style = fxStyle();
    if (style == FxStyle::Clean) ring = ring > 4 ? 4 : ring; // a thin ring
    if (scaled::gPlace.scale > 1.f) { // the phone: smooth, with the owner's knob art (nothing of it at the handheld's scale)
        drawDialAtScale(r, cx, cy, radius, ring, part, choices, which, lit, mark, fromMiddle, style);
        return;
    }
    const bool marked = mark == mark;
    const DialKey key{cx, cy, radius, ring, choices, which, part, marked ? mark : 0.f, marked, fromMiddle, style, lit, kLine, kPanel, kPanel2, kText, kBrass};
    const KeptDial* kept = nullptr;
    for (std::size_t i = 0; i < gKeptDials.size() && !kept; ++i)
        if (sameDial(gKeptDials[i].key, key)) kept = &gKeptDials[i];
    if (!kept) {
        ++gDialsWorkedOut;
        KeptDial made{key, workOutDial(cx, cy, radius, ring, part, choices, which, lit, mark, fromMiddle, style)};
        if (gKeptDials.size() < kDialsKept) {
            gKeptDials.push_back(std::move(made));
            kept = &gKeptDials.back();
        } else {
            gKeptDials[gNextKept] = std::move(made);
            kept = &gKeptDials[gNextKept];
            gNextKept = (gNextKept + 1) % kDialsKept;
        }
    }
    for (const Ink& ink : kept->inks) ink.draw(r);
}

} // namespace apotheca
