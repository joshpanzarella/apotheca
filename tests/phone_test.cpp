// The look on the phone (docs/dev/ios.md, "The look"): drawing at a scale (app/draw_scale.hpp), the
// phone's canvas (app/phone_layout.hpp) and the side panel (app/side_panel.hpp).
//
//   - the scale's maths: edges, thin lines, a finger's real pixel back to the logical one;
//   - at scale 1 with no move every drawing call is SDL's own; and at scale 1 MOVED, the drawing path
//     a scale takes gives the handheld's picture pixel for pixel, moved (every screen drawn both ways);
//   - at 2.5 boxes side by side meet with no seam, a thin line is 3 pixels wherever it falls, the
//     letters measure what they measure at 1 (so no layout moves);
//   - the phone's frame: inside the canvas, the island's edge kept clear, the panel never over the screen;
//   - the panel's layout: every part inside it, none over another, each level cell a finger's size;
//   - the redraw's rule for the panel (as idle_test holds it for the screen): every pass the program
//     would leave out shows the last picture drawn, pixel for pixel; and without the panel's reason
//     (kStirPanel) a pass goes wrong.

#include <SDL.h>
#include <sys/stat.h>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "apotheca/engine.hpp"
#include "app.hpp"
#include "auto_editor.hpp"
#include "auto_lane.hpp"
#include "draw_scale.hpp"
#include "faceplate.hpp"
#include "knob_art.hpp"
#include "motion.hpp"
#include "phone_layout.hpp"
#include "platform.hpp"
#include "redraw.hpp"
#include "screen_texture.hpp"
#include "side_panel.hpp"
#include "smooth_draw.hpp"
#include "../app/stills.hpp" // (tests/ has a stills.hpp of its own: the list of views)
#include "temp_folder.hpp"
#include "text.hpp"
#include "ui.hpp"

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

// A canvas in memory of any size, with the program's lettering made at a scale.
struct Surface {
    SDL_Surface* surface = nullptr;
    SDL_Renderer* r = nullptr;
    std::unique_ptr<Fonts> fixed{new Fonts}, fonts{new Fonts};
    Surface(int w, int h, float scale = 1.f, int size = kTextLarge) {
        surface = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
        r = surface ? SDL_CreateSoftwareRenderer(surface) : nullptr;
        if (!r) return;
        fixed->scale = fonts->scale = scale;
        fonts->fixedSet = fixed.get();
        fixed->load(r, ttf(), kTextLarge);
        fonts->load(r, ttf(), size);
    }
    ~Surface() {
        fixed.reset(), fonts.reset();
        if (r) SDL_DestroyRenderer(r);
        if (surface) SDL_FreeSurface(surface);
    }
    Uint32 at(int x, int y) const { return 0xff000000u | static_cast<const Uint32*>(surface->pixels)[y * (surface->pitch / 4) + x]; }
    void clear(Uint32 argb) { SDL_FillRect(surface, nullptr, argb); }
    std::vector<Uint32> part(int x, int y, int w, int h) const {
        std::vector<Uint32> out;
        for (int row = y; row < y + h; ++row)
            for (int col = x; col < x + w; ++col) out.push_back(at(col, row));
        return out;
    }
};

Uint32 argb(SDL_Color c) { return 0xff000000u | (Uint32(c.r) << 16) | (Uint32(c.g) << 8) | Uint32(c.b); }

// ---- the scale's maths ---------------------------------------------------------------------------
void testMaths() {
    CHECK(scaled::thinPixels(1.f) == 1);
    CHECK(scaled::thinPixels(2.f) == 2);
    CHECK(scaled::thinPixels(2.5f) == 3);
    CHECK(scaled::thinPixels(3.f) == 3);
    const scaled::Place phone{2.5f, 150, 3};
    CHECK(scaled::edgeX(phone, 0.f) == 150);
    CHECK(scaled::edgeX(phone, 1.f) == 153);  // 2.5 rounds up
    CHECK(scaled::edgeX(phone, 2.f) == 155);
    CHECK(scaled::edgeX(phone, 640.f) == 1750);
    CHECK(scaled::edgeY(phone, 480.f) == 1203);
    CHECK(scaled::edgeX(phone, -1.f) == 148); // (-2.5 rounds up too: the same rounding either side of 0)
    // Boxes side by side meet with no seam and no overlap, any width past a small mark's, anywhere. A small mark (2 to
    // kMarkMost: it keeps its own size, sharp_test) leaves no seam either, and covers at most one pixel of the next.
    bool seams = false, sizes = false, over = false;
    for (int x = -20; x < 200; ++x)
        for (int w = 2; w < 30; ++w) {
            const SDL_Rect a = scaled::rectFor(phone, x, 0, w, 10), b = scaled::rectFor(phone, x + w, 0, 7, 10);
            seams = seams || (w > scaled::kMarkMost ? a.x + a.w != b.x : a.x + a.w < b.x);
            over = over || a.x + a.w > b.x + 1;
            sizes = sizes || std::abs(a.w - static_cast<int>(w * 2.5f)) > 1;
        }
    CHECK(!seams);
    CHECK(!over);
    CHECK(!sizes);
    // A thin line is 3 wherever it falls, along either axis; never thinner than its two edges' space.
    bool thin = true;
    for (int x = 0; x < 50; ++x) {
        const SDL_Rect v = scaled::rectFor(phone, x, 0, 1, 40), h = scaled::rectFor(phone, 0, x, 40, 1);
        thin = thin && v.w == 3 && h.h == 3 && v.w >= scaled::edgeX(phone, x + 1.f) - scaled::edgeX(phone, static_cast<float>(x));
    }
    CHECK(thin);
    CHECK(scaled::rectFor(phone, 4, 4, 0, 9).w == 3); // (a side of none: a hairline, as SDL draws it)
    CHECK(scaled::rectFor(phone, 4, 4, 9, -1).h == 3);
    // A box at 16 wide is 40 pixels (the drum grid's cells keep one size).
    CHECK(scaled::rectFor(phone, 7, 0, 16, 1).w == 40);
    // A real pixel back to its logical number: inside the logical pixel it was drawn for.
    bool back = true;
    for (int x = 0; x < 640; ++x) {
        const SDL_Rect cell = scaled::rectFor(phone, x, x % 480, 2, 2);
        back = back && static_cast<int>(std::floor(scaled::logicalX(phone, static_cast<float>(cell.x)))) == x &&
               static_cast<int>(std::floor(scaled::logicalY(phone, static_cast<float>(cell.y)))) == x % 480;
    }
    CHECK(back);
}

// ---- a slanted line at 2.5: a thin line's weight all along it, at the real pixels, feathered (not stairs) ------
int litDown(const Surface& s, int x) {
    int n = 0;
    for (int y = 0; y < s.surface->h; ++y) n += (s.at(x, y) & 0xff) > 0;
    return n;
}

void testSlantedLine() {
    for (bool level : {true, false}) {
        Surface s(120, 120);
        s.clear(0xff000000u);
        SDL_SetRenderDrawColor(s.r, 255, 255, 255, 255);
        scaled::gPlace = scaled::Place{2.5f, 0, 0};
        if (level) scaled::line(s.r, 2, 4, 40, 14); // mostly level: thickened up and down
        else scaled::line(s.r, 4, 2, 14, 40);       // mostly upright: thickened sideways
        scaled::gPlace = scaled::Place();
        // A smooth stroke (iphone-sharp-drawing.md batch 2): about thin pixels' worth of light across it wherever it is,
        // spread over 3 to 5 pixels with part-lit ones at its edges (the weight, not stairs of 3-pixel runs).
        bool three = true, soft = false;
        for (int at : {10, 50, 95}) { // near its start, its middle, its end
            int n = 0, sum = 0;
            for (int k = 0; k < 120; ++k) {
                const int v = static_cast<int>(level ? s.at(at, k) & 0xff : s.at(k, at) & 0xff);
                n += v > 0, sum += v;
                soft = soft || (v > 0 && v < 255);
            }
            three = three && n >= 3 && n <= 5 && sum >= 2 * 255 && sum <= 4 * 255;
        }
        CHECK(three && soft);
        CHECK(litDown(s, 0) == 0);
        // From the middle of its first logical pixel (2.5 x 2.5 + 1.25) to the middle of its last.
        CHECK(level ? (s.at(6, 11) & 0xff) > 0 && (s.at(101, 36) & 0xff) > 0 : (s.at(11, 6) & 0xff) > 0 && (s.at(36, 101) & 0xff) > 0);
    }
}

// ---- scale 1, plain: SDL's own calls ------------------------------------------------------------
void drawSome(SDL_Renderer* r, bool throughScaled) {
    SDL_SetRenderDrawColor(r, 200, 100, 50, 255);
    const SDL_Rect rects[3] = {{3, 4, 10, 11}, {30, 2, 1, 40}, {50, 50, 0, 5}};
    for (const SDL_Rect& rc : rects) {
        if (throughScaled) scaled::fillRect(r, rc.x, rc.y, rc.w, rc.h);
        else SDL_RenderFillRect(r, &rc);
    }
    SDL_SetRenderDrawColor(r, 10, 200, 90, 128);
    if (throughScaled) scaled::fillRects(r, rects, 3);
    else SDL_RenderFillRects(r, rects, 3);
    SDL_SetRenderDrawColor(r, 90, 90, 250, 255);
    const int lines[5][4] = {{0, 0, 60, 37}, {5, 70, 5, 20}, {9, 60, 90, 60}, {100, 3, 80, 77}, {40, 40, 40, 40}};
    for (const auto& l : lines) {
        if (throughScaled) scaled::line(r, l[0], l[1], l[2], l[3]);
        else SDL_RenderDrawLine(r, l[0], l[1], l[2], l[3]);
    }
    const SDL_Rect box = {20, 20, 33, 21};
    if (throughScaled) scaled::drawRect(r, box.x, box.y, box.w, box.h);
    else SDL_RenderDrawRect(r, &box);
}

void testPlainIsSdl() {
    Surface a(120, 90), b(120, 90);
    a.clear(0xff000000u), b.clear(0xff000000u);
    scaled::gPlace = scaled::Place();
    drawSome(a.r, true);
    drawSome(b.r, false);
    CHECK(a.part(0, 0, 120, 90) == b.part(0, 0, 120, 90));
}

// A little song (as main.cpp's demo, smaller): hits on the drums, a bass and a pad, three scenes, through
// the calls the buttons make.
void fillLittleSong(App& app) {
    Project& project = app.project();
    Session& session = app.session();
    for (int scene = 0; scene < 3; ++scene) {
        project.scene = scene;
        for (int step : {0, 4, 8, 12}) app.drums().setStep(0, step, 1.f);
        for (int step : {4, 12}) app.drums().setStep(1, step, .8f);
        for (int step = 0; step < 16; step += 2) app.drums().setStep(2, step, .5f);
    }
    project.scene = 0;
    session.addTrack(TrackKind::Phazed);
    session.addTrack(TrackKind::Phazed);
    for (int track = 1; track <= 2; ++track)
        for (int scene = 0; scene < 3; ++scene) {
            NotePattern& p = project.tracks[track].notes[scene][0];
            for (int step = 0; step < 16; step += 4) {
                const int slot = p.freeSlot();
                if (slot < 0) break;
                p.notes[slot].step = step, p.notes[slot].pitch = 45 + 12 * (track - 1) + scene, p.notes[slot].length = 2, p.notes[slot].velocity = .8f;
            }
            session.sendNotePattern(track, scene);
        }
    for (int track = 0; track < 3; ++track) session.setMix(track, -2 - 4 * track, 0);
}

// ---- the stills: at 1, moved, the scaled path gives the plain picture moved --------------------------
struct Rig {
    std::string songs;
    std::unique_ptr<Engine> engine{new Engine};
    std::unique_ptr<App> app{new App(*engine)};
    Input input;
    Uint32 clock = 1000;
    explicit Rig(const std::string& folder, const char* view) : songs(folder) {
        mkdir(songs.c_str(), 0755);
        app->useBatteryFolder(songs); // (no battery here)
        app->session().useSongFolder(songs, 1);
        fillLittleSong(*app);
        ControlMap map;
        StillOptions o;
        o.view = view, o.demo = true, o.shot = "x", o.songs = songs.c_str();
        int ms = 250;
        setUpStill(*app, o, input, map, ms);
    }
    void pass() {
        std::vector<float> out(2 * 256);
        engine->render(out.data(), 256);
        clock += 16;
        app->update(input, clock);
    }
};

void testMovedAtOneIsTheHandheld(const std::string& folder) {
    const char* views[] = {"", "song", "notes", "fx", "phazed", "kit", "mod", "pads", "song-mixer-12", "fx-comp", "help", "fm6-wiring", "chordfx-worst"};
    int same = 0, drawn = 0;
    for (const char* view : views) {
        Rig rig(folder + "/" + (*view ? view : "grid"), view);
        for (int i = 0; i < 20; ++i) rig.pass();
        Surface plain(640, 480), moved(660, 500);
        plain.clear(0xff000000u), moved.clear(0xff000000u);
        scaled::gPlace = scaled::Place();
        rig.app->draw(plain.r, *plain.fonts);
        scaled::gPlace = scaled::Place{1.f, 7, 5};
        rig.app->draw(moved.r, *moved.fonts);
        scaled::gPlace = scaled::Place();
        ++drawn;
        const bool equal = plain.part(0, 0, 640, 480) == moved.part(7, 5, 640, 480);
        // ...and nothing drawn outside the screen's 640 x 480.
        bool clean = true;
        for (int y = 0; y < 500; ++y)
            for (int x = 0; x < 660; ++x)
                if ((x < 7 || x >= 647 || y < 5 || y >= 485) && moved.at(x, y) != 0xff000000u) clean = false;
        if (!equal) { // the first pixels that differ, to start from
            int n = 0;
            for (int y = 0; y < 480 && n < 4; ++y)
                for (int x = 0; x < 640 && n < 4; ++x)
                    if (plain.at(x, y) != moved.at(x + 7, y + 5)) std::printf("      at %d, %d: %08x moved %08x\n", x, y, plain.at(x, y), moved.at(x + 7, y + 5)), ++n;
        }
        if (equal && clean) ++same;
        else std::printf("    %s: moved at scale 1 is not the handheld's picture moved%s\n", *view ? view : "(the drum grid)", clean ? "" : " (drawn outside it)");
    }
    CHECK(drawn == static_cast<int>(sizeof views / sizeof *views));
    CHECK(same == drawn);
}

// ---- 2.5: the letters measure the same; text is made at the size, not stretched --------------------
void testLetters() {
    Surface one(64, 64, 1.f), phone(64, 64, 2.5f);
    const char* words[] = {"KICK", "2 PHAZED", "120 BPM", "SCENE 11 OF 64", "HLD-A level/length", "-12 DB", "1111"};
    float worst = 0.f;
    for (int size = 0; size < kTextSizes; ++size) {
        one.fonts->load(one.r, ttf(), size), phone.fonts->load(phone.r, ttf(), size);
        CHECK(one.fonts->small.capHeight() == phone.fonts->small.capHeight());
        CHECK(one.fonts->large.capHeight() == phone.fonts->large.capHeight());
        for (const char* w : words) {
            const float d = std::fabs(one.fonts->medium.width(w) - phone.fonts->medium.width(w));
            if (d > worst) worst = d;
        }
    }
    CHECK(worst < 0.25f); // a quarter of a logical pixel at most, over a whole line
    // Made at the size: at 2.5 the capital I is about 2.5 times as tall in real pixels, with real edges.
    Surface big(200, 100, 2.5f);
    big.clear(0xff000000u);
    scaled::gPlace = scaled::Place{2.5f, 0, 0};
    big.fonts->large.draw(big.r, 4.f, 4.f, "I", SDL_Color{255, 255, 255, 255});
    scaled::gPlace = scaled::Place();
    int top = -1, bottom = -1;
    for (int y = 0; y < 100; ++y)
        for (int x = 0; x < 200; ++x)
            if ((big.at(x, y) & 0xff) > 127) {
                if (top < 0) top = y;
                bottom = y;
            }
    const float cap = big.fonts->large.capHeight() * 2.5f;
    CHECK(top >= 9 && top <= 11);
    CHECK(std::fabs((bottom - top + 1) - cap) <= 2.f);
}

// ---- the phone's frame ------------------------------------------------------------------------
bool meets(int ax, int aw, int bx, int bw) { return ax < bx + bw && bx < ax + aw; }

void testFrame() {
    // Which way round the phone is held: LANDSCAPE, the island left; LANDSCAPE_FLIPPED, right; not known or
    // portrait, left. (SDL's own names: islandLeftFor takes its numbers without SDL.)
    CHECK(islandLeftFor(SDL_ORIENTATION_LANDSCAPE) && !islandLeftFor(SDL_ORIENTATION_LANDSCAPE_FLIPPED));
    CHECK(islandLeftFor(SDL_ORIENTATION_UNKNOWN) && islandLeftFor(SDL_ORIENTATION_PORTRAIT) && islandLeftFor(SDL_ORIENTATION_PORTRAIT_FLIPPED));
    const CanvasFrame hand = handheldFrame();
    CHECK(hand.canvasW == 640 && hand.canvasH == 480 && hand.scale == 1.f && !hand.panel);
    CHECK(hand.screenPlace().plain());
    for (bool left : {true, false}) {
        const CanvasFrame f = phoneFrame(left);
        CHECK(f.canvasW == 2622 && f.canvasH == 1206 && f.scale == 2.5f && f.panel);
        const int sw = static_cast<int>(640 * f.scale), sh = static_cast<int>(480 * f.scale);
        const int pw = static_cast<int>(f.panelW * f.scale), ph = static_cast<int>(f.panelH * f.scale);
        CHECK(f.screenX >= 0 && f.screenX + sw <= f.canvasW && f.screenY >= 0 && f.screenY + sh <= f.canvasH);
        CHECK(f.panelX >= 0 && f.panelX + pw <= f.canvasW && f.panelY >= 0 && f.panelY + ph <= f.canvasH);
        CHECK(!meets(f.screenX, sw, f.panelX, pw)); // the panel never over the screen
        // The island's edge: nothing within kIslandRoom of it.
        if (left) CHECK(f.screenX >= kIslandRoom && f.panelX > f.screenX);
        else CHECK(f.screenX + sw <= f.canvasW - kIslandRoom && f.panelX < f.screenX);
        // The far edge: the rounded corners need 100 real pixels or more.
        CHECK(left ? f.canvasW - (f.panelX + pw) >= 100 : f.panelX >= 100);
        CHECK(f.screenY == (f.canvasH - sh) / 2);
    }
}

// ---- the panel's layout -----------------------------------------------------------------------
bool inside(const SDL_Rect& a, const SDL_Rect& b) { return a.x >= b.x && a.y >= b.y && a.x + a.w <= b.x + b.w && a.y + a.h <= b.y + b.h; }
bool overlap(const SDL_Rect& a, const SDL_Rect& b) { return meets(a.x, a.w, b.x, b.w) && meets(a.y, a.h, b.y, b.h); }

void testPanelLayout() {
    const CanvasFrame f = phoneFrame();
    const SDL_Rect whole = {0, 0, f.panelW, f.panelH};
    for (int tracks = 1; tracks <= kNumTracks; ++tracks) {
        const SidePanel::Layout l = SidePanel::layout(f.panelW, f.panelH, tracks);
        const SDL_Rect parts[6] = {l.levelsHead, l.levels, l.scopeHead, l.scope, l.songHead, l.song};
        for (int i = 0; i < 6; ++i) {
            CHECK(inside(parts[i], whole));
            for (int j = i + 1; j < 6; ++j) CHECK(!overlap(parts[i], parts[j]));
            if (i > 0) CHECK(parts[i].y >= parts[i - 1].y + parts[i - 1].h); // top to bottom, in order
        }
        CHECK(l.faderRows == (tracks + SidePanel::kFadersPerRow - 1) / SidePanel::kFadersPerRow);
        for (int t = 0; t < kNumTracks; ++t) {
            const SDL_Rect& c = l.fader[t];
            if (t >= tracks) {
                CHECK(c.w == 0 && c.h == 0);
                continue;
            }
            CHECK(inside(c, l.levels));
            // A finger's size: Apple's 44 points, 132 real pixels on the 16 Pro, both ways, for the cell.
            CHECK(c.w * f.scale >= 132.f && c.h * f.scale >= 132.f);
            for (int u = t + 1; u < tracks; ++u) CHECK(!overlap(c, l.fader[u]));
            // Its mute switch (batch H5) under its fader, at every count: the cell's foot, the whole width. The fader
            // keeps 31 points over it and the switch has 20 (under Apple's 44 both ways: a hold, not a tap, throws it).
            const SDL_Rect& m = l.mute[t];
            CHECK(inside(m, c) && m.w == c.w && m.y + m.h == c.y + c.h && m.h == SidePanel::kMuteH);
            CHECK((c.h - m.h) * f.scale >= 90.f && m.h * f.scale >= 60.f);
        }
        // The map: eight scenes or more up to eight tracks; at nine to twelve the strip of controls takes its room and
        // it shows four (it follows the scene up, firstScene).
        CHECK(l.sceneRows >= (tracks <= 8 ? 8 : 4));
        // The controls' strip at the foot, under the map: PLAY, WRITE and the source side by side, each a finger's size.
        CHECK(inside(l.strip, whole) && l.strip.y >= l.song.y + l.song.h && l.strip.y + l.strip.h == f.panelH - SidePanel::kInset);
        const SDL_Rect controls[3] = {l.play, l.write, l.source};
        for (int i = 0; i < 3; ++i) {
            CHECK(inside(controls[i], l.strip));
            CHECK(controls[i].w * f.scale >= 132.f && controls[i].h * f.scale >= 132.f);
            for (int j = i + 1; j < 3; ++j) CHECK(!overlap(controls[i], controls[j]));
        }
        CHECK(l.play.x < l.write.x && l.write.x < l.source.x);
        const SidePanel::LaneLayout lane = SidePanel::laneLayout(f.panelW, f.panelH); // an open lane: over the strip, never on it
        CHECK(lane.foot.y + lane.foot.h <= l.strip.y && lane.steps.y + lane.steps.h <= lane.foot.y);
        CHECK(l.song.y + l.song.h <= f.panelH - SidePanel::kInset); // clear of the panel's foot, as of its other edges
        CHECK(l.cellW >= 4 && l.song.w <= l.songHead.w);
    }
    // A track's cell stays where it was as tracks are added.
    CHECK(SidePanel::layout(f.panelW, f.panelH, 3).fader[2].x == SidePanel::layout(f.panelW, f.panelH, 12).fader[2].x);
    // The map's scenes: the scene up in sight; the one playing too when both fit; never past the start.
    CHECK(SidePanel::firstScene(0, -1, 3, 9) == 0);
    CHECK(SidePanel::firstScene(30, -1, 48, 9) == 26);
    CHECK(SidePanel::firstScene(47, -1, 48, 9) == 39);
    for (int up = 0; up < 64; ++up)
        for (int playing = -1; playing < 64; playing += 7) {
            const int first = SidePanel::firstScene(up, playing, 64, 9);
            const bool both = playing < 0 || std::abs(playing - up) < 9;
            CHECK(first >= 0);
            if (both) CHECK(up >= first && up < first + 9);
            if (playing >= 0) CHECK(playing >= first && playing < first + 9);
        }
    CHECK(SidePanel::meterPart(0.f) == 0.f);
    CHECK(SidePanel::meterPart(1.f) == 1.f);
    CHECK(std::fabs(SidePanel::meterPart(std::pow(10.f, -24.f / 20.f)) - 0.5f) < 1e-4f);
    CHECK(SidePanel::meterPart(std::nanf("")) == 0.f);
    // The meters: up at once to a peak, down at 36 dB a second, never under the floor.
    CHECK(std::fabs(SidePanel::nextDb(0.f, 0.f, 0.5f) + 18.f) < 1e-4f);
    CHECK(std::fabs(SidePanel::nextDb(-40.f, 1.f, 0.5f)) < 1e-4f);
    CHECK(std::fabs(SidePanel::nextDb(-10.f, 0.1f, 0.1f) + 13.6f) < 1e-4f); // the fall is above the -20 dB peak
    CHECK(SidePanel::nextDb(-47.f, 0.f, 1.f) == SidePanel::kMeterFloorDb);
    CHECK(SidePanel::nextDb(-20.f, std::nanf(""), 0.f) == -20.f);
}

// ---- the panel on the canvas: beside the screen, never over it --------------------------------------
void testPanelBesideScreen(const std::string& folder) {
    for (bool left : {true, false}) {
        Rig rig(folder + (left ? "/beside" : "/beside-right"), "song");
        for (int i = 0; i < 20; ++i) rig.pass();
        const CanvasFrame f = phoneFrame(left);
        SidePanel panel;
        panel.update(rig.app->session(), rig.clock);
        Surface whole(f.canvasW, f.canvasH, f.scale), alone(f.canvasW, f.canvasH, f.scale);
        whole.clear(0xff123456u), alone.clear(0xff123456u);
        drawFrame(whole.r, *whole.fonts, *rig.app, f, panel, [&] { rig.app->draw(whole.r, *whole.fonts); });
        scaled::gPlace = f.screenPlace();
        rig.app->draw(alone.r, *alone.fonts);
        scaled::gPlace = scaled::Place();
        const int sw = 1600, sh = 1200;
        CHECK(whole.part(f.screenX, f.screenY, sw, sh) == alone.part(f.screenX, f.screenY, sw, sh));
        // The rest of the canvas is the theme's background, or the panel's.
        const Uint32 bg = argb(ui::kBg);
        bool rest = true;
        const int px0 = f.panelX, px1 = f.panelX + static_cast<int>(f.panelW * f.scale);
        for (int y = 0; y < f.canvasH; y += 3)
            for (int x = 0; x < f.canvasW; x += 3) {
                const bool screen = x >= f.screenX && x < f.screenX + sw && y >= f.screenY && y < f.screenY + sh;
                const bool inPanel = x >= px0 && x < px1 && y >= f.panelY && y < f.panelY + 1200;
                if (!screen && !inPanel && whole.at(x, y) != bg) rest = false;
            }
        CHECK(rest);
        // The panel drew something of its own: its level cell for the track up is outlined in the cursor's colour.
        const SidePanel::Layout l = SidePanel::layout(f.panelW, f.panelH, rig.app->project().trackCount());
        const SDL_Rect cell = scaled::rectFor(f.panelPlace(), l.fader[0].x, l.fader[0].y, l.fader[0].w, l.fader[0].h);
        CHECK(whole.at(cell.x + 1, cell.y + cell.h / 2) == argb(ui::kTeal));
    }
}

// ---- the faceplate (faceplate.hpp: batch H3) --------------------------------------------------------------------
// Its parts' places; its colours from the theme's names; baked once and again only when its key changes; the printed
// words baked in; the screen's pixels untouched; and on the handheld's frame nothing of it read, baked or drawn.
SDL_Color pixel(const Surface& s, int x, int y) {
    const Uint32 p = s.at(x, y);
    return {static_cast<Uint8>(p >> 16), static_cast<Uint8>(p >> 8), static_cast<Uint8>(p), 255};
}
bool brassish(SDL_Color c) { // a shade of the theme's brass: its three in the same proportion, near enough
    const SDL_Color b = ui::kBrass;
    const float k = (c.r + c.g + c.b + 1.f) / (b.r + b.g + b.b + 1.f);
    return std::fabs(c.r - b.r * k) < 14.f && std::fabs(c.g - b.g * k) < 14.f && std::fabs(c.b - b.b * k) < 14.f && k > 0.3f && k < 1.6f;
}

void testFaceplateParts() {
    for (bool left : {true, false}) {
        const CanvasFrame f = phoneFrame(left);
        const faceplate::Parts p = faceplate::partsFor(f);
        const SDL_Rect canvas = {0, 0, f.canvasW, f.canvasH};
        CHECK(p.screen.x == f.screenX && p.screen.y == f.screenY && p.screen.w == 1600 && p.screen.h == 1200);
        CHECK(inside(p.bezel, canvas) && inside(p.screen, p.bezel));
        CHECK(p.bezel.x == p.screen.x - faceplate::kBezelSide && p.bezel.w == p.screen.w + 2 * faceplate::kBezelSide);
        CHECK(p.bezel.y == 0 && p.bezel.h == f.canvasH); // over and under: all the room there is
        // The bezel goes into the panel's inset, never as far as its parts.
        const SDL_Rect panel = scaled::rectFor(f.panelPlace(), SidePanel::kInset, 0, f.panelW - 2 * SidePanel::kInset, f.panelH);
        CHECK(!overlap(p.bezel, panel));
        const SDL_Rect panelAll = scaled::rectFor(f.panelPlace(), 0, 0, f.panelW, f.panelH);
        for (int i = 0; i < 4; ++i) {
            const faceplate::Screw& s = p.screws[i];
            const int r = faceplate::kScrewRadius;
            const SDL_Rect box = {static_cast<int>(s.x) - r, static_cast<int>(s.y) - r, 2 * r, 2 * r};
            CHECK(inside(box, canvas));
            CHECK(!overlap(box, p.bezel) && !overlap(box, panelAll)); // in the margins
            // Clear of the rounded corners (about 165 round): in a corner's square, inside its circle.
            for (float cx : {165.f, f.canvasW - 165.f})
                for (float cy : {165.f, f.canvasH - 165.f}) {
                    const bool inSquare = (cx < 1000.f ? s.x - r < cx : s.x + r > cx) && (cy < 600.f ? s.y - r < cy : s.y + r > cy);
                    if (inSquare) CHECK(std::hypot(s.x - cx, s.y - cy) + r <= 165.f);
                }
            // Clear of the island (about 126 x 380 real, at the island's edge, in the middle).
            const SDL_Rect island = {left ? 0 : f.canvasW - 130, f.canvasH / 2 - 200, 130, 400};
            CHECK(!overlap(box, island));
        }
        // Turned round, the same parts mirrored.
        const faceplate::Parts q = faceplate::partsFor(phoneFrame(!left));
        for (int i = 0; i < 4; ++i) CHECK(std::fabs(q.screws[i].x - (f.canvasW - p.screws[i].x)) < 1.f && q.screws[i].y == p.screws[i].y);
        CHECK(q.bezel.x == f.canvasW - (p.bezel.x + p.bezel.w));
    }
}

void testFaceplateColours() {
    faceplate::Grain g;
    CHECK(!g.from({}, 0, 0) && g.empty() && g.at(0.5f, 0.5f) == 1.f);
    CHECK(!g.from(std::vector<unsigned char>(4, 0), 2, 2)); // no grain in black
    CHECK(!g.from(std::vector<unsigned char>(3, 9), 2, 2)); // too few
    CHECK(g.from({10, 30, 30, 10}, 2, 2));
    CHECK(std::fabs(g.at(0.f, 0.f) - 0.5f) < 1e-5f && std::fabs(g.at(1.f, 0.f) - 1.5f) < 1e-5f);
    CHECK(std::fabs(g.at(0.f, 1.f) - 1.5f) < 1e-5f && std::fabs(g.at(1.f, 1.f) - 0.5f) < 1e-5f);
    CHECK(std::fabs(g.at(0.5f, 0.5f) - 1.f) < 1e-5f); // bilinear, the middle
    CHECK(std::fabs(g.at(0.25f, 0.f) - 0.75f) < 1e-5f && std::fabs(g.at(0.f, 0.25f) - 0.75f) < 1e-5f);
    CHECK(std::fabs(g.at(-3.f, 7.f) - 1.5f) < 1e-5f); // held to its edges
    // The real grain: read, its mean 1.
    std::vector<unsigned char> grey;
    int w = 0, h = 0;
    CHECK(readArtPng("faceplate", "leather_grain.png", 1, grey, &w, &h));
    CHECK(w == 1311 && h == 603);
    faceplate::Grain leatherGrain;
    CHECK(leatherGrain.from(grey, w, h));
    double sum = 0.0;
    for (float v : leatherGrain.m) sum += v;
    CHECK(std::fabs(sum / leatherGrain.m.size() - 1.0) < 1e-3);
    // A material is grain times a name: a dark theme's leather is bg toward panel; a light theme's bg toward line, its
    // grain softened. The light from the upper left.
    for (int theme = 0; theme < kThemes; ++theme) {
        ui::useTheme(theme);
        const SDL_Color mid = faceplate::leather(1.f, 1311, 603, 2622, 1206); // the middle: no light, no grain
        const SDL_Color& bg = ui::kBg;
        const SDL_Color toward = ui::lightTheme() ? ui::kLine : ui::kPanel;
        const float t = ui::lightTheme() ? 0.25f : 0.3f;
        CHECK(std::abs(mid.r - static_cast<int>(std::lround(bg.r + (toward.r - bg.r) * t))) <= 1);
        CHECK(std::abs(mid.g - static_cast<int>(std::lround(bg.g + (toward.g - bg.g) * t))) <= 1);
        CHECK(std::abs(mid.b - static_cast<int>(std::lround(bg.b + (toward.b - bg.b) * t))) <= 1);
        const SDL_Color upLeft = faceplate::leather(1.f, 0, 0, 2622, 1206), downRight = faceplate::leather(1.f, 2621, 1205, 2622, 1206);
        const float lit = (upLeft.r + upLeft.g + upLeft.b) / static_cast<float>(mid.r + mid.g + mid.b + 1);
        CHECK(lit > 1.06f && lit < 1.16f);
        CHECK(downRight.r + downRight.g + downRight.b < mid.r + mid.g + mid.b);
        const SDL_Color grained = faceplate::leather(1.5f, 1311, 603, 2622, 1206);
        const float rise = (grained.r + grained.g + grained.b) / static_cast<float>(mid.r + mid.g + mid.b + 1);
        if (ui::lightTheme()) CHECK(rise > 1.03f && rise < 1.15f); // softened
        else CHECK(rise > 1.3f);
    }
    ui::useTheme(kThemeBrown);
    // Baked: the bezel's bands are brass, the lip dark, the screws brass with a dark slot, the leather the leather.
    const CanvasFrame f = phoneFrame();
    std::vector<Uint32> px(static_cast<std::size_t>(f.canvasW) * f.canvasH, 0xff123456u);
    const auto began = std::chrono::steady_clock::now();
    faceplate::bake(px.data(), f.canvasW, f, leatherGrain);
    std::printf("  the faceplate baked on this desk in %.1f ms (2622 x 1206, the CPU)\n",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count());
    const auto colourAt = [&](int x, int y) {
        const Uint32 p = px[y * f.canvasW + x];
        return SDL_Color{static_cast<Uint8>(p >> 16), static_cast<Uint8>(p >> 8), static_cast<Uint8>(p), 255};
    };
    const faceplate::Parts parts = faceplate::partsFor(f);
    for (int d : {5, 15, 17}) { // (the bevel, 12 to 14 out, is brass toward the lightest: checked below)
        CHECK(brassish(colourAt(parts.screen.x - d, 600)));
        CHECK(brassish(colourAt(parts.screen.x + parts.screen.w - 1 + d, 600)));
    }
    const SDL_Color lip = colourAt(parts.screen.x - 2, 600), lipTop = colourAt(800, parts.screen.y - 1);
    CHECK(lip.r + lip.g + lip.b < (ui::kBg.r + ui::kBg.g + ui::kBg.b)); // darker than the theme's darkest
    CHECK(lip.r == lipTop.r && lip.g == lipTop.g && lip.b == lipTop.b);
    CHECK(px[600 * f.canvasW + parts.screen.x + 800] != 0xff123456u); // (under the screen: leather; the screen covers it)
    const SDL_Color outer = colourAt(parts.screen.x - 17, 600), bevel = colourAt(parts.screen.x - 13, 600), inner = colourAt(parts.screen.x - 8, 600);
    CHECK(bevel.r > outer.r && bevel.r > inner.r); // the bevel catches the light; the rim is in its own shadow
    const SDL_Color band = colourAt(parts.screen.x - 15, 600);
    CHECK(inner.r < band.r);
    CHECK(bevel.b > band.b + 10); // the bevel is brass toward the lightest name, not plain brass
    CHECK(outer.r * 10 < band.r * 7); // the rim darker than the brass band by more than a shade
    // Under the screen: the leather, not the bezel's lip (the screen covers it, but the bezel stops at its edge).
    const SDL_Color under = colourAt(parts.screen.x + 1, 600);
    const SDL_Color underWant = faceplate::leather(leatherGrain.at((parts.screen.x + 1.5f) / f.canvasW, 600.5f / f.canvasH), parts.screen.x + 1, 600, f.canvasW, f.canvasH);
    CHECK(std::abs(under.r - underWant.r) <= 1 && std::abs(under.g - underWant.g) <= 1 && std::abs(under.b - underWant.b) <= 1);
    for (const faceplate::Screw& s : parts.screws) {
        const float a = (s.angle + 90.f) * 3.14159f / 180.f; // across the slot
        CHECK(brassish(colourAt(static_cast<int>(s.x + 9.f * std::cos(a)), static_cast<int>(s.y + 9.f * std::sin(a)))));
        const SDL_Color slot = colourAt(static_cast<int>(s.x), static_cast<int>(s.y));
        CHECK(slot.r + slot.g + slot.b < 60);
        const SDL_Color rim = colourAt(static_cast<int>(s.x + faceplate::kScrewRadius - 1), static_cast<int>(s.y));
        CHECK(brassish(rim) && rim.r < colourAt(static_cast<int>(s.x + 9.f * std::cos(a)), static_cast<int>(s.y + 9.f * std::sin(a))).r);
        // Its shadow: down and right of it, darker than the same spot's leather; up and left, not.
        const int sx = static_cast<int>(s.x) + 10, sy = static_cast<int>(s.y) + 10; // (+3 each: just past its rim, down and right)
        const SDL_Color sh = colourAt(sx + 3, sy + 3);
        const SDL_Color shWant = faceplate::leather(leatherGrain.at((sx + 3 + 0.5f) / f.canvasW, (sy + 3 + 0.5f) / f.canvasH), sx + 3, sy + 3, f.canvasW, f.canvasH);
        CHECK(sh.r + 2 < shWant.r);
    }
    // Far from every part: the leather, as leather() says.
    const SDL_Color away = colourAt(2560, 600);
    const SDL_Color want = faceplate::leather(leatherGrain.at((2560 + 0.5f) / f.canvasW, (600 + 0.5f) / f.canvasH), 2560, 600, f.canvasW, f.canvasH);
    CHECK(std::abs(away.r - want.r) <= 1 && std::abs(away.g - want.g) <= 1 && std::abs(away.b - want.b) <= 1);
    // The bezel's shadow falls right of its right edge (on the panel's inset), not left of its left one.
    const int rightOut = parts.bezel.x + parts.bezel.w + 1, leftOut = parts.bezel.x - 3;
    const SDL_Color shaded = colourAt(rightOut, 600), plain = colourAt(leftOut, 600);
    const SDL_Color shadedWant = faceplate::leather(leatherGrain.at((rightOut + 0.5f) / f.canvasW, (600 + 0.5f) / f.canvasH), rightOut, 600, f.canvasW, f.canvasH);
    const SDL_Color plainWant = faceplate::leather(leatherGrain.at((leftOut + 0.5f) / f.canvasW, (600 + 0.5f) / f.canvasH), leftOut, 600, f.canvasW, f.canvasH);
    CHECK(shaded.r + 3 < shadedWant.r);
    CHECK(std::abs(plain.r - plainWant.r) <= 1);
}

void testFaceplateDrawn(const std::string& folder) {
    Rig rig(folder + "/plate", "song");
    for (int i = 0; i < 20; ++i) rig.pass();
    const CanvasFrame f = phoneFrame();
    SidePanel panel;
    panel.update(rig.app->session(), rig.clock);
    { // the handheld's frame (and any frame with no panel, or at scale 1): nothing of it baked or drawn, the picture as before
        Surface with(640, 480), without(640, 480);
        faceplate::Faceplate plate(with.r);
        const unsigned long baked = faceplate::baked(), drawn = faceplate::drawn();
        gFaceplate = &plate;
        drawFrame(with.r, *with.fonts, *rig.app, handheldFrame(), panel, [&] { rig.app->draw(with.r, *with.fonts); });
        CHECK(!plate.draw(handheldFrame(), *with.fonts, *rig.app));
        CanvasFrame moved = handheldFrame();
        moved.canvasW = 660, moved.screenX = 10; // scale 1, moved, no panel
        CHECK(!plate.draw(moved, *with.fonts, *rig.app));
        CanvasFrame noPanel = phoneFrame();
        noPanel.panel = false;
        CHECK(!plate.draw(noPanel, *with.fonts, *rig.app));
        CanvasFrame flat = phoneFrame();
        flat.scale = 1.f;
        CHECK(!plate.draw(flat, *with.fonts, *rig.app));
        gFaceplate = nullptr;
        rig.app->draw(without.r, *without.fonts);
        CHECK(with.part(0, 0, 640, 480) == without.part(0, 0, 640, 480));
        CHECK(faceplate::baked() == baked && faceplate::drawn() == drawn);
    }
    Surface canvas(f.canvasW, f.canvasH, f.scale), alone(f.canvasW, f.canvasH, f.scale);
    faceplate::Faceplate plate(canvas.r);
    gFaceplate = &plate;
    const unsigned long baked = faceplate::baked(), drawn = faceplate::drawn(), printed = faceplate::printed();
    canvas.clear(0xff123456u);
    drawFrame(canvas.r, *canvas.fonts, *rig.app, f, panel, [&] { rig.app->draw(canvas.r, *canvas.fonts); });
    CHECK(faceplate::baked() == baked + 1 && faceplate::drawn() == drawn + 1 && faceplate::printed() == printed + 1);
    CHECK(plate.legendsBaked()); // (the software renderer draws into a texture)
    // The screen's pixels are the screen's: the same as it drawn alone.
    scaled::gPlace = f.screenPlace();
    rig.app->draw(alone.r, *alone.fonts);
    scaled::gPlace = scaled::Place();
    CHECK(canvas.part(f.screenX, f.screenY, 1600, 1200) == alone.part(f.screenX, f.screenY, 1600, 1200));
    // Nothing of the cleared colour is left: the faceplate covers the canvas.
    bool covered = true;
    for (int y = 0; y < f.canvasH; y += 7)
        for (int x = 0; x < f.canvasW; x += 7)
            if (canvas.at(x, y) == 0xff123456u) covered = false;
    CHECK(covered);
    // LEVELS is printed: some of its pixels are the printed colour, none the old dim one.
    const SidePanel::Layout l = SidePanel::layout(f.panelW, f.panelH, rig.app->project().trackCount());
    const auto countIn = [&](const SDL_Rect& logical, SDL_Color c) {
        const SDL_Rect at = scaled::rectFor(f.panelPlace(), logical.x, logical.y, logical.w, logical.h);
        int n = 0;
        for (int y = at.y; y < at.y + at.h; ++y)
            for (int x = at.x; x < at.x + at.w; ++x) n += canvas.at(x, y) == argb(c) ? 1 : 0;
        return n;
    };
    const SDL_Rect levelsWord = {l.levelsHead.x, l.levelsHead.y, 60, l.levelsHead.h - 4};
    CHECK(countIn(levelsWord, SidePanel::legendColour()) > 40 && countIn(levelsWord, ui::kDim) == 0);
    CHECK(countIn({l.scopeHead.x, l.scopeHead.y, 60, l.scopeHead.h - 4}, SidePanel::legendColour()) > 40);
    CHECK(countIn({l.songHead.x, l.songHead.y, 50, l.songHead.h - 4}, SidePanel::legendColour()) > 40);
    CHECK(countIn({l.levelsHead.x, l.levelsHead.y + l.levelsHead.h - 3, l.levelsHead.w, 1}, ui::kLine) > 1000); // its rule
    // The leather shows through the panel: no background filled over it (under the map: bare leather, never bg).
    CHECK(countIn({150, 440, 40, 20}, ui::kBg) < 500); // (of 5000: a grain may meet bg's own colour here and there)
    // Drawn again: not baked again. A new theme, the way round, a lane open or forgotten: baked again.
    drawFrame(canvas.r, *canvas.fonts, *rig.app, f, panel, [&] { rig.app->draw(canvas.r, *canvas.fonts); });
    CHECK(faceplate::baked() == baked + 1 && faceplate::drawn() == drawn + 2 && faceplate::printed() == printed + 1);
    ui::useTheme(kThemeLatte);
    CHECK(plate.draw(f, *canvas.fonts, *rig.app));
    CHECK(faceplate::baked() == baked + 2);
    const SDL_Color pale = pixel(canvas, 2560, 600);
    CHECK(pale.r + pale.g + pale.b > 400); // pale leather on a light theme
    ui::useTheme(kThemeBrown);
    CHECK(plate.draw(phoneFrame(false), *canvas.fonts, *rig.app));
    CHECK(faceplate::baked() == baked + 3);
    plate.forget();
    CHECK(plate.draw(phoneFrame(false), *canvas.fonts, *rig.app));
    CHECK(faceplate::baked() == baked + 4);
    CHECK(SidePanel::legendKey(*rig.app, f.panelW, f.panelH) == 1);
    { // a canvas of another size (none yet, but a phone could have one): baked at its size, drawn at its size
        CanvasFrame narrow = phoneFrame();
        narrow.canvasW = 2560;
        CHECK(plate.draw(narrow, *canvas.fonts, *rig.app));
        const faceplate::Screw far = faceplate::partsFor(narrow).screws[2];
        CHECK(std::fabs(far.x - (narrow.panelX + 750 + 2560) / 2.f) < 1.f);
        const SDL_Color slot = pixel(canvas, static_cast<int>(far.x), static_cast<int>(far.y));
        CHECK(slot.r + slot.g + slot.b < 60);
        // To the pixel, as baked at its size: the far margin, every pixel.
        std::vector<unsigned char> grey;
        int gw = 0, gh = 0;
        faceplate::Grain grain;
        CHECK(readArtPng("faceplate", "leather_grain.png", 1, grey, &gw, &gh) && grain.from(grey, gw, gh));
        std::vector<Uint32> want(static_cast<std::size_t>(narrow.canvasW) * narrow.canvasH);
        faceplate::bake(want.data(), narrow.canvasW, narrow, grain);
        int differ = 0;
        for (int y = 0; y < narrow.canvasH; y += 3)
            for (int x = 2512; x < narrow.canvasW; ++x) differ += canvas.at(x, y) != want[y * narrow.canvasW + x] ? 1 : 0;
        CHECK(differ == 0);
        CHECK(faceplate::baked() == baked + 5);
        CHECK(plate.draw(phoneFrame(false), *canvas.fonts, *rig.app)); // (back as it was)
    }
    Rig twelve(folder + "/plate12", "song-mixer-12");
    for (int i = 0; i < 4; ++i) twelve.pass();
    CHECK(SidePanel::legendKey(*twelve.app, f.panelW, f.panelH) == 3);
    Rig lane(folder + "/plate-lane", "auto-lane");
    for (int i = 0; i < 6; ++i) lane.pass();
    CHECK(SidePanel::legendKey(*lane.app, f.panelW, f.panelH) == -1);
    CHECK(plate.draw(phoneFrame(false), *canvas.fonts, *lane.app));
    CHECK(faceplate::baked() == baked + 6); // a lane open: the words printed again, the material kept
    CHECK(faceplate::printed() == printed + 7);
    CHECK(plate.draw(phoneFrame(false), *canvas.fonts, *rig.app));
    CHECK(faceplate::printed() == printed + 8);
    rig.app->session().setTextSize(kTextXl); // the text size alone: the words printed again
    CHECK(plate.draw(phoneFrame(false), *canvas.fonts, *rig.app));
    CHECK(faceplate::baked() == baked + 6 && faceplate::printed() == printed + 9);
    rig.app->session().setTextSize(kTextLarge);
    gFaceplate = nullptr;
}

// ---- the redraw's rule, held to the picture (as idle_test holds it for the screen) -------------------
// A drum is hit by hand (no button, the song stopped) on track 1 while track 3 is up (its SCOPE silent):
// only the panel's meter moves, rises and falls. Every pass is drawn here; a pass the program would
// leave out must show the last picture drawn.
bool panelSession(const std::string& folder, unsigned ignored, int* drawn, int* passes) {
    Rig rig(folder, "song");
    for (int i = 0; i < 10; ++i) rig.pass();
    rig.app->project().track = 2;
    const CanvasFrame f = phoneFrame();
    SidePanel panel;
    Redraw redraw(0);
    redraw.ignore(ignored);
    redraw.watchPanel(&panel, f.panelW, f.panelH);
    Surface canvas(f.canvasW, f.canvasH, f.scale);
    std::vector<Uint32> shown;
    bool fine = true;
    *drawn = *passes = 0;
    bool panelAlone = false;
    for (int i = 0; i < 160; ++i) {
        if (i == 20 || i == 70) {
            Command hit;
            hit.type = Command::Trigger, hit.track = 0, hit.a = 0, hit.value = 1.f;
            rig.engine->send(hit);
        }
        rig.pass();
        panel.update(rig.app->session(), rig.clock);
        const bool wanted = redraw.wanted(*rig.app, rig.input, false, rig.clock);
        if (redraw.stirs() == kStirPanel) panelAlone = true;
        ++*passes;
        drawFrame(canvas.r, *canvas.fonts, *rig.app, f, panel, [&] { rig.app->draw(canvas.r, *canvas.fonts); });
        // (The panel's part is what moves; the screen's part was held to this by idle_test.)
        std::vector<Uint32> now = canvas.part(f.panelX, f.panelY, static_cast<int>(f.panelW * f.scale), static_cast<int>(f.panelH * f.scale));
        if (wanted) {
            shown.swap(now);
            ++*drawn;
        } else if (now != shown) {
            fine = false;
        }
    }
    if (!ignored) CHECK(panelAlone); // the meter, and nothing else, moved on some pass
    return fine;
}

void testPanelRedraw(const std::string& folder) {
    int drawn = 0, passes = 0;
    CHECK(panelSession(folder + "/idle", 0, &drawn, &passes));
    CHECK(drawn > 10 && drawn < passes - 20); // drawn while the meter moves, left alone once it has fallen
    std::printf("  the panel's session: %d passes, %d drawn\n", passes, drawn);
    int drawn2 = 0, passes2 = 0;
    CHECK(!panelSession(folder + "/idle-without", kStirPanel, &drawn2, &passes2)); // without its reason: a wrong picture
    // The meter falls at its rate: from full scale to the floor in 48 / 36 of a second.
    Rig rig(folder + "/fall", "song");
    SidePanel panel;
    std::vector<float> heights;
    panel.update(rig.app->session(), 1000);
    panel.readouts(rig.app->session(), 300, 480, heights);
    CHECK(!heights.empty() && heights[0] == 0.f);
}


// ---- the screen's own texture and the glass (screen_texture.hpp: batch H6) -----------------------------------------
// The glass's sums: the shade in from the left and top edges, the diagonal sheen, laid as one see-through colour.
SDL_Color unpackRgb(Uint32 p) { return {static_cast<Uint8>(p >> 16), static_cast<Uint8>(p >> 8), static_cast<Uint8>(p), 255}; }
// What plain alpha blending makes of `over` (ARGB, not premultiplied) laid on `under`.
SDL_Color laid(SDL_Color under, Uint32 over) {
    const float a = static_cast<float>(over >> 24) / 255.f;
    const SDL_Color o = unpackRgb(over);
    const auto one = [&](Uint8 u, Uint8 c) { return static_cast<Uint8>(u * (1.f - a) + c * a + 0.5f); };
    return {one(under.r, o.r), one(under.g, o.g), one(under.b, o.b), 255};
}
bool nearRgb(SDL_Color a, SDL_Color b, int by) { return std::abs(a.r - b.r) <= by && std::abs(a.g - b.g) <= by && std::abs(a.b - b.b) <= by; }

void testGlass() {
    const int w = 1600, h = 1200;
    const float s = 2.5f;
    // The shade: at the left edge (the middle of the screen's height, past the top's reach) kShadeLeft; 1/e of it 14
    // real pixels in (5.6 logical); nothing to speak of past 100. The top's the same, 10 real.
    CHECK(std::fabs(glass::at(0.f, 600.f, w, h, s).shade - glass::kShadeLeft) < 1e-4f);
    CHECK(std::fabs(glass::at(14.f, 600.f, w, h, s).shade - glass::kShadeLeft / 2.7182818f) < 1e-4f);
    CHECK(std::fabs(glass::at(800.f, 0.f, w, h, s).shade - glass::kShadeTop) < 1e-4f);
    CHECK(std::fabs(glass::at(800.f, 10.f, w, h, s).shade - glass::kShadeTop / 2.7182818f) < 1e-4f);
    CHECK(std::fabs(glass::at(7.f, 5.f, w, h, s).shade - (glass::kShadeLeft / std::sqrt(2.7182818f) + glass::kShadeTop / std::sqrt(2.7182818f))) < 1e-4f);
    CHECK(glass::at(120.f, 120.f, w, h, s).shade < 0.0005f);
    CHECK(glass::at(1599.f, 1199.f, w, h, s).shade < 1e-6f);
    // At another scale the shade's reach goes with it (in logical pixels).
    CHECK(std::fabs(glass::at(5.6f * 2.f, 600.f, 1280, 960, 2.f).shade - glass::kShadeLeft / 2.7182818f) < 1e-4f);
    // The sheen: kSheen on its line (u 0.9 + v 0.6 = 0.35), half of it kSheenHalf / 2 off it, none past kSheenHalf.
    const float u0 = 0.35f / 0.9f; // (v = 0)
    CHECK(std::fabs(glass::at(u0 * w, 0.f, w, h, s).sheen - glass::kSheen) < 1e-5f);
    const float v0 = 0.35f / 0.6f; // (u = 0)
    CHECK(std::fabs(glass::at(0.f, v0 * h, w, h, s).sheen - glass::kSheen) < 1e-5f);
    CHECK(std::fabs(glass::at((u0 + 0.09f / 0.9f) * w, 0.f, w, h, s).sheen - glass::kSheen / 2.f) < 1e-5f);
    CHECK(std::fabs(glass::at((u0 - 0.09f / 0.9f) * w, 0.f, w, h, s).sheen - glass::kSheen / 2.f) < 1e-5f);
    CHECK(glass::at((u0 + 0.19f / 0.9f) * w, 0.f, w, h, s).sheen == 0.f);
    CHECK(glass::at(800.f, 900.f, w, h, s).sheen == 0.f); // (the lower right: clear glass)
    CHECK(glass::at(1600.f, 0.f, w, h, s).sheen == 0.f);
    // Baked: laid over any colour, it is the shade toward the darkest name and then the sheen toward the lightest.
    for (int theme : {static_cast<int>(kThemeBrown), static_cast<int>(kThemeLatte)}) {
        ui::useTheme(theme);
        const bool bgDark = ui::kBg.r + ui::kBg.g + ui::kBg.b < ui::kText.r + ui::kText.g + ui::kText.b;
        const SDL_Color dark = bgDark ? ui::kBg : ui::kText, light = bgDark ? ui::kText : ui::kBg;
        std::vector<Uint32> g(static_cast<std::size_t>(w) * h);
        glass::bake(g.data(), w, w, h, s);
        const int places[][2] = {{0, 600}, {3, 2}, {13, 400}, {622, 0}, {300, 300}, {0, 699}, {40, 40}, {1000, 1000}, {1599, 1199}};
        for (const SDL_Color under : {SDL_Color{0, 0, 0, 255}, SDL_Color{255, 255, 255, 255}, SDL_Color{40, 120, 200, 255}, ui::kTeal})
            for (const auto& p : places) {
                const glass::Cover c = glass::at(p[0] + 0.5f, p[1] + 0.5f, w, h, s);
                const auto toward = [](Uint8 from, Uint8 to, float k) { return from + (to - from) * k; };
                const float r = toward(static_cast<Uint8>(std::lround(toward(under.r, dark.r, c.shade))), light.r, c.sheen);
                const float gg = toward(static_cast<Uint8>(std::lround(toward(under.g, dark.g, c.shade))), light.g, c.sheen);
                const float b = toward(static_cast<Uint8>(std::lround(toward(under.b, dark.b, c.shade))), light.b, c.sheen);
                const SDL_Color want = {static_cast<Uint8>(std::lround(r)), static_cast<Uint8>(std::lround(gg)), static_cast<Uint8>(std::lround(b)), 255};
                const SDL_Color got = laid(under, g[p[1] * w + p[0]]);
                if (!nearRgb(got, want, 2)) std::printf("    the glass at %d, %d over %d %d %d: %d %d %d, want %d %d %d\n", p[0], p[1], under.r, under.g, under.b, got.r, got.g, got.b, want.r, want.g, want.b);
                CHECK(nearRgb(got, want, 2));
            }
        CHECK(g[1000 * w + 1000] == 0u); // clear glass: nothing over it at all
        CHECK((g[600 * w] >> 24) == static_cast<Uint32>(std::lround(255.f * (1.f - (1.f - glass::at(0.5f, 600.5f, w, h, s).shade) * (1.f - glass::at(0.5f, 600.5f, w, h, s).sheen)))));
    }
    { // The colour exactly (to a byte), on a pair of names far from black, where the shade and the sheen meet.
        ui::useTheme(kThemeBrown);
        ui::gTheme.bg = {200, 190, 180, 255}, ui::gTheme.text = {255, 250, 240, 255}; // (the darkest is bg here)
        std::vector<Uint32> g(static_cast<std::size_t>(w) * h);
        glass::bake(g.data(), w, w, h, s);
        int checked = 0;
        for (int y = 400; y < 900; y += 50) {
            const glass::Cover c = glass::at(0.5f, y + 0.5f, w, h, s);
            if (c.sheen <= 0.f) continue;
            const float e = c.shade, sh = c.sheen, a = 1.f - (1.f - e) * (1.f - sh);
            const float want = (200.f * e * (1.f - sh) + 255.f * sh) / a;
            const Uint32 p = g[static_cast<std::size_t>(y) * w];
            CHECK(std::abs(static_cast<int>((p >> 16) & 255) - static_cast<int>(std::lround(want))) <= 1);
            CHECK(std::abs(static_cast<int>(p >> 24) - static_cast<int>(std::lround(a * 255.f))) <= 1);
            ++checked;
        }
        CHECK(checked >= 3);
    }
    ui::useTheme(kThemeBrown);
}

// A phone frame drawn with the screen through its own texture, against the same drawn straight.
void testScreenTexture(const std::string& folder) {
    Rig rig(folder + "/screen-texture", "song");
    for (int i = 0; i < 20; ++i) rig.pass();
    const CanvasFrame f = phoneFrame();
    SidePanel panel;
    panel.update(rig.app->session(), rig.clock);
    int screens = 0; // the screen drawn: how many times
    const auto drawWith = [&](const Surface& s, bool fresh) {
        drawFrame(s.r, *s.fonts, *rig.app, f, panel, [&] { ++screens, rig.app->draw(s.r, *s.fonts); }, fresh);
    };
    { // the handheld's frame, and any frame that is not the phone's: nothing of it made, drawn or copied
        Surface hand(640, 480), plain(640, 480);
        ScreenTexture st(hand.r);
        gScreenTexture = &st;
        const unsigned long into = ScreenTexture::drawnInto(), copied = ScreenTexture::copied(), baked = ScreenTexture::glassBaked(), straight = ScreenTexture::drawnStraight();
        // (asked not to draw the screen: the handheld draws it all the same)
        drawFrame(hand.r, *hand.fonts, *rig.app, handheldFrame(), panel, [&] { ++screens, rig.app->draw(hand.r, *hand.fonts); }, false);
        CHECK(screens == 1);
        int calls = 0;
        CHECK(!st.draw(handheldFrame(), nullptr, true, [&] { ++calls; }));
        CanvasFrame noPanel = phoneFrame();
        noPanel.panel = false;
        CHECK(!st.draw(noPanel, nullptr, true, [&] { ++calls; }));
        CanvasFrame flat = phoneFrame();
        flat.scale = 1.f;
        CHECK(!st.draw(flat, nullptr, true, [&] { ++calls; }));
        CHECK(calls == 0);
        gScreenTexture = nullptr;
        rig.app->draw(plain.r, *plain.fonts);
        CHECK(hand.part(0, 0, 640, 480) == plain.part(0, 0, 640, 480));
        CHECK(ScreenTexture::drawnInto() == into && ScreenTexture::copied() == copied && ScreenTexture::glassBaked() == baked && ScreenTexture::drawnStraight() == straight);
    }
    Surface straight(f.canvasW, f.canvasH, f.scale), through(f.canvasW, f.canvasH, f.scale);
    faceplate::Faceplate plateA(straight.r), plateB(through.r);
    ScreenTexture st(through.r);
    // Without the glass, through the texture is the picture drawn straight, every pixel of the canvas.
    st.useGlass(false);
    gFaceplate = &plateA;
    drawWith(straight, true);
    gFaceplate = &plateB, gScreenTexture = &st;
    unsigned long into = ScreenTexture::drawnInto(), copied = ScreenTexture::copied();
    drawWith(through, true);
    CHECK(ScreenTexture::drawnInto() == into + 1 && ScreenTexture::copied() == copied + 1);
    CHECK(st.holds());
    CHECK(through.part(0, 0, f.canvasW, f.canvasH) == straight.part(0, 0, f.canvasW, f.canvasH));
    // The same without a faceplate (the theme's background under it).
    gFaceplate = nullptr, gScreenTexture = nullptr;
    drawWith(straight, true);
    gScreenTexture = &st;
    drawWith(through, true);
    CHECK(through.part(0, 0, f.canvasW, f.canvasH) == straight.part(0, 0, f.canvasW, f.canvasH));
    // A screen that draws only part of its room (none does now; a belt): what shows through is what lay under it on
    // the canvas, the faceplate's leather, as when drawn straight.
    {
        const auto partly = [&](const Surface& s) {
            drawFrame(s.r, *s.fonts, *rig.app, f, panel, [&] { ui::fill(s.r, 100, 100, 200, 120, ui::kTeal); }, true);
        };
        gFaceplate = &plateA, gScreenTexture = nullptr;
        partly(straight);
        gFaceplate = &plateB, gScreenTexture = &st;
        partly(through);
        CHECK(through.part(0, 0, f.canvasW, f.canvasH) == straight.part(0, 0, f.canvasW, f.canvasH));
    }
    // With the glass: the screen's every pixel is the straight one with the glass laid on it; the rest untouched.
    st.useGlass(true);
    CHECK(!st.holds()); // (made again)
    gFaceplate = &plateA, gScreenTexture = nullptr;
    drawWith(straight, true);
    gFaceplate = &plateB, gScreenTexture = &st;
    const unsigned long baked = ScreenTexture::glassBaked();
    drawWith(through, true);
    CHECK(ScreenTexture::glassBaked() == baked + 1);
    std::vector<Uint32> g(1600u * 1200u);
    glass::bake(g.data(), 1600, 1600, 1200, f.scale);
    int off = 0, shaded = 0;
    for (int y = 0; y < 1200; ++y)
        for (int x = 0; x < 1600; ++x) {
            const SDL_Color want = laid(pixel(straight, f.screenX + x, f.screenY + y), g[y * 1600 + x]);
            const SDL_Color got = pixel(through, f.screenX + x, f.screenY + y);
            if (!nearRgb(got, want, 3) && off < 5)
                std::printf("    the glass at %d, %d: %d %d %d, want %d %d %d (straight %08x, glass %08x)\n", x, y, got.r, got.g, got.b, want.r, want.g, want.b, straight.at(f.screenX + x, f.screenY + y), g[y * 1600 + x]);
            off += nearRgb(got, want, 3) ? 0 : 1; // (3: the software renderer blends by 256ths, not 255ths: up to 3 low on a bright pixel)
            shaded += got.r != pixel(straight, f.screenX + x, f.screenY + y).r ? 1 : 0;
        }
    CHECK(off == 0);
    CHECK(shaded > 20000); // (the left and top edges and the sheen's band)
    const auto outside = [&](const Surface& s) {
        std::vector<Uint32> out = s.part(0, 0, f.screenX, f.canvasH);
        const std::vector<Uint32> right = s.part(f.screenX + 1600, 0, f.canvasW - f.screenX - 1600, f.canvasH);
        out.insert(out.end(), right.begin(), right.end());
        const std::vector<Uint32> top = s.part(f.screenX, 0, 1600, f.screenY), foot = s.part(f.screenX, f.screenY + 1200, 1600, f.canvasH - f.screenY - 1200);
        out.insert(out.end(), top.begin(), top.end());
        out.insert(out.end(), foot.begin(), foot.end());
        return out;
    };
    CHECK(outside(through) == outside(straight));
    // Not drawn again (only the panel moved): the screen is copied as it was, the picture the same.
    const std::vector<Uint32> was = through.part(0, 0, f.canvasW, f.canvasH);
    screens = 0;
    into = ScreenTexture::drawnInto(), copied = ScreenTexture::copied();
    through.clear(0xff123456u);
    drawWith(through, false);
    CHECK(screens == 0 && ScreenTexture::drawnInto() == into && ScreenTexture::copied() == copied + 1);
    CHECK(through.part(0, 0, f.canvasW, f.canvasH) == was);
    // ...even when what the screen shows has changed meanwhile: the texture holds the LAST picture drawn (the redraw
    // asks for a fresh one when the screen changed: Redraw::screenWanted).
    ButtonEvent e;
    rig.input.touchKey(Button::Right, true, e), rig.app->onButton(e, rig.input);
    rig.input.touchKey(Button::Right, false, e), rig.app->onButton(e, rig.input);
    rig.pass();
    drawWith(through, false);
    {
        std::vector<Uint32> screenWas, screenNow = through.part(f.screenX, f.screenY, 1600, 1200);
        for (int y = 0; y < 1200; ++y)
            for (int x = 0; x < 1600; ++x) screenWas.push_back(was[(f.screenY + y) * f.canvasW + f.screenX + x]);
        CHECK(screenNow == screenWas);
        drawWith(through, true); // asked: drawn, and it shows the cursor moved
        CHECK(through.part(f.screenX, f.screenY, 1600, 1200) != screenWas);
    }
    // Forgotten (the renderer lost its textures), a new theme, another size: drawn again though not asked.
    screens = 0;
    st.forget();
    drawWith(through, false);
    CHECK(screens == 1);
    drawWith(through, false);
    CHECK(screens == 1);
    rig.app->session().setTheme(kThemeLatte);
    ui::useTheme(kThemeLatte);
    drawWith(through, false);
    CHECK(screens == 2 && ScreenTexture::glassBaked() == baked + 3); // (forgotten: baked again; a new theme: again)
    { // LATTE: the left edge's shade goes toward text (its darkest), and a pixel there is the glass over the straight one
        gFaceplate = &plateA, gScreenTexture = nullptr;
        drawWith(straight, true);
        gFaceplate = &plateB, gScreenTexture = &st;
        drawWith(through, true);
        glass::bake(g.data(), 1600, 1600, 1200, f.scale);
        const SDL_Color dark = ui::kText;
        const Uint32 edge = g[1100 * 1600]; // (low on the left edge: no sheen there)
        CHECK(nearRgb(unpackRgb(edge), dark, 3));
        CHECK(nearRgb(pixel(through, f.screenX, f.screenY + 1100), laid(pixel(straight, f.screenX, f.screenY + 1100), edge), 2));
    }
    rig.app->session().setTheme(kThemeBrown);
    ui::useTheme(kThemeBrown);
    drawWith(through, false);
    CHECK(screens == 5);
    CanvasFrame small = phoneFrameFor(2556, 1179, true); // (a 16: 2.25, a smaller screen)
    Surface other(small.canvasW, small.canvasH, small.scale);
    ScreenTexture st2(other.r);
    gScreenTexture = &st2, gFaceplate = nullptr;
    drawFrame(other.r, *other.fonts, *rig.app, small, panel, [&] { ++screens, rig.app->draw(other.r, *other.fonts); }, false);
    CHECK(screens == 6 && st2.holds());
    gScreenTexture = nullptr, gFaceplate = nullptr;
}

// The redraw's rule for the screen (Redraw::screenWanted): the panel's own stirs leave the screen as it was; anything
// else, and its "after", "margin" and "first", draw it.
void testScreenWanted(const std::string& folder) {
    Rig rig(folder + "/screen-wanted", "song");
    for (int i = 0; i < 10; ++i) rig.pass();
    rig.app->project().track = 2;
    const CanvasFrame f = phoneFrame();
    SidePanel panel;
    Redraw redraw(300);
    redraw.watchPanel(&panel, f.panelW, f.panelH);
    const auto pass = [&](bool stirred) {
        rig.pass();
        panel.update(rig.app->session(), rig.clock);
        return redraw.wanted(*rig.app, rig.input, stirred, rig.clock);
    };
    CHECK(pass(false) && redraw.screenWanted() && (redraw.screenWhy() & kStirFirst));
    for (int i = 0; i < 40; ++i) pass(false);
    CHECK(!pass(false) && !redraw.screenWanted()); // (at rest)
    const auto hit = [&] {
        Command c;
        c.type = Command::Trigger, c.track = 0, c.a = 0, c.value = 1.f;
        rig.engine->send(c);
    };
    hit();
    int panelAlone = 0, both = 0;
    for (int i = 0; i < 30; ++i) {
        const bool wanted = pass(false);
        CHECK(!redraw.screenWanted() || wanted); // (never the screen without the frame)
        if (wanted && !redraw.screenWanted()) ++panelAlone;
        if (redraw.screenWanted()) ++both;
    }
    CHECK(panelAlone >= 25 && both == 0); // the meter alone: the frame drawn, the screen kept
    hit();
    for (int i = 0; i < 3; ++i) pass(false);
    CHECK(pass(true) && redraw.screenWanted() && (redraw.screenWhy() & kStirEvent)); // an event: the screen too
    CHECK(pass(false) && redraw.screenWanted() && (redraw.screenWhy() & kStirAfter) && !(redraw.screenWhy() & kStirEvent));
    CHECK(pass(false) && redraw.screenWanted() && redraw.screenWhy() == kStirMargin); // within the margin
    int margin = 2;
    while (pass(false) && redraw.screenWanted() && margin < 100) ++margin;
    CHECK(margin >= 17 && margin <= 20); // 300 ms of 16 ms passes
    CHECK(redraw.why() & (kStirPanel | kStirMargin)); // (the meter's fall, or the margin it left: the frame drawn, the screen not)
    CHECK(!redraw.screenWanted());
    redraw.forget();
    CHECK(pass(false) && (redraw.screenWhy() & kStirFirst));
    // A cap travelling by itself (a level set as a button would, no event): the panel's motion alone keeps the screen.
    for (int i = 0; i < 150; ++i) pass(false); // (the meter and the margin gone)
    rig.app->session().setMix(0, kMixLeastDb, rig.app->session().mixPan(0));
    int motionAlone = 0;
    for (int i = 0; i < 20; ++i)
        if (pass(false) && (redraw.why() & kStirMotion) && !redraw.screenWanted()) ++motionAlone;
    CHECK(motionAlone >= 5);
    // Without a panel (the handheld) the screen's answer is the frame's.
    Redraw alone(300);
    for (int i = 0; i < 60; ++i) {
        if (i == 20) hit();
        const bool w = alone.wanted(*rig.app, rig.input, i == 30, rig.clock + i * 16);
        CHECK(w == alone.screenWanted() && alone.why() == alone.screenWhy());
    }
}

// The redraw's rule held to the picture with the screen kept in its texture (as panelSession does for the panel): a
// drum hit by hand (only the panel's meter moves), then a press (the screen moves). Each pass drawn as main.cpp draws
// it (the screen fresh only when screenWanted) is the whole canvas drawn afresh, pixel for pixel.
bool keptSession(const std::string& folder, unsigned ignored, int* kept) {
    Rig rig(folder, "song");
    for (int i = 0; i < 10; ++i) rig.pass();
    rig.app->project().track = 2;
    const CanvasFrame f = phoneFrame();
    SidePanel panel;
    Redraw redraw(0);
    redraw.ignore(ignored);
    redraw.watchPanel(&panel, f.panelW, f.panelH);
    Surface canvas(f.canvasW, f.canvasH, f.scale), fresh(f.canvasW, f.canvasH, f.scale);
    faceplate::Faceplate plateA(canvas.r), plateB(fresh.r);
    ScreenTexture stA(canvas.r), stB(fresh.r);
    bool fine = true;
    *kept = 0;
    for (int i = 0; i < 64 && fine; ++i) { // (stops at the first wrong picture)
        if (i == 8 || i == 36) {
            Command hit;
            hit.type = Command::Trigger, hit.track = 0, hit.a = 0, hit.value = 1.f;
            rig.engine->send(hit);
        }
        bool stirred = false;
        if (i == 20 || i == 48) { // RIGHT on SONG: the cursor moves (on the screen alone)
            ButtonEvent e;
            rig.input.touchKey(Button::Right, true, e), rig.app->onButton(e, rig.input);
            rig.input.touchKey(Button::Right, false, e), rig.app->onButton(e, rig.input);
            stirred = true;
        }
        rig.pass();
        panel.update(rig.app->session(), rig.clock);
        if (!redraw.wanted(*rig.app, rig.input, stirred, rig.clock)) continue;
        if (!redraw.screenWanted()) ++*kept;
        gFaceplate = &plateA, gScreenTexture = &stA;
        drawFrame(canvas.r, *canvas.fonts, *rig.app, f, panel, [&] { rig.app->draw(canvas.r, *canvas.fonts); }, redraw.screenWanted());
        gFaceplate = &plateB, gScreenTexture = &stB;
        drawFrame(fresh.r, *fresh.fonts, *rig.app, f, panel, [&] { rig.app->draw(fresh.r, *fresh.fonts); }, true);
        if (canvas.part(0, 0, f.canvasW, f.canvasH) != fresh.part(0, 0, f.canvasW, f.canvasH)) fine = false;
    }
    gFaceplate = nullptr, gScreenTexture = nullptr;
    return fine;
}

void testScreenKept(const std::string& folder) {
    int kept = 0;
    CHECK(keptSession(folder + "/kept", 0, &kept));
    CHECK(kept > 20); // the meter's fall drawn with the screen kept
    std::printf("  the screen kept on %d frames of the panel's session\n", kept);
    int kept2 = 0; // without the press's reason the screen is kept when it moved: a wrong picture
    CHECK(!keptSession(folder + "/kept-without", kStirEvent, &kept2));
}

// ---- touch: synthetic fingers (and the desk's mouse) on the panel -----------------------------------
// A finger event at a LOGICAL point of the panel, through SDL's own event as the program gets it.
struct Finger {
    SidePanel& panel;
    App& app;
    CanvasFrame frame = phoneFrame();
    Uint32 clock = 5000;
    SDL_FingerID id = 7;
    float realX(float x) const { return static_cast<float>(scaled::edgeX(frame.panelPlace(), x)) + 1.f; }
    float realY(float y) const { return static_cast<float>(scaled::edgeY(frame.panelPlace(), y)) + 1.f; }
    bool send(Uint32 type, float x, float y) {
        SDL_Event e = {};
        e.type = type;
        e.tfinger.fingerId = id;
        e.tfinger.x = realX(x) / static_cast<float>(frame.canvasW);
        e.tfinger.y = realY(y) / static_cast<float>(frame.canvasH);
        clock += 16;
        return panel.handle(e, app, frame, clock);
    }
    bool down(float x, float y) { return send(SDL_FINGERDOWN, x, y); }
    bool move(float x, float y) { return send(SDL_FINGERMOTION, x, y); }
    bool up(float x, float y) { return send(SDL_FINGERUP, x, y); }
    bool mouse(Uint32 type, float x, float y, Uint32 which = 0) {
        SDL_Event e = {};
        e.type = type;
        if (type == SDL_MOUSEMOTION) e.motion.which = which, e.motion.x = static_cast<int>(realX(x)), e.motion.y = static_cast<int>(realY(y));
        else e.button.which = which, e.button.button = SDL_BUTTON_LEFT, e.button.x = static_cast<int>(realX(x)), e.button.y = static_cast<int>(realY(y));
        clock += 16;
        return panel.handle(e, app, frame, clock);
    }
};

void testFaders(const std::string& folder) {
    Rig rig(folder + "/faders", "song");
    for (int i = 0; i < 10; ++i) rig.pass();
    Session& session = rig.app->session();
    SidePanel panel;
    Finger finger{panel, *rig.app};
    const SidePanel::Layout l = SidePanel::layout(finger.frame.panelW, finger.frame.panelH, rig.app->project().trackCount());
    const SDL_Rect& c = l.fader[1];
    const float cx = c.x + c.w / 2.f, cy = c.y + c.h / 2.f;
    const int before = session.mixDb(1);
    CHECK(before == -6);
    const unsigned long grabs = platform::felt(platform::Feel::Grab), stops = platform::felt(platform::Feel::EndStop),
                        detents = platform::felt(platform::Feel::Detent);
    // A drag: a dB every kLogicalPerDb sideways, wherever the finger goes once down; the cell shows it held.
    CHECK(finger.down(cx, cy));
    CHECK(panel.dragging() == 1);
    CHECK(finger.move(cx + 2.f, cy));                  // within a tap's slop: nothing yet
    CHECK(session.mixDb(1) == before);
    CHECK(finger.move(cx + 20.f, cy + 30.f));          // 4 dB up, the finger off the cell (it keeps the track)
    CHECK(session.mixDb(1) == before + 4);
    CHECK(finger.move(cx - 15.f, cy + 200.f));         // 3 dB down from where it went down
    CHECK(session.mixDb(1) == before - 3);
    CHECK(finger.move(cx + 2000.f, cy));               // never past the mixer's ends
    CHECK(session.mixDb(1) == kMixMostDb);
    CHECK(finger.up(cx + 2000.f, cy));
    CHECK(panel.dragging() == -1);
    // What it was felt by (platform::feel: the phone's clicks; counted here): the cap lifted, 0 DB crossed, the top.
    // (and at most one detent each 25 ms: below, 0 DB crossed twice on two events 16 ms apart is felt once)
    CHECK(platform::felt(platform::Feel::Grab) == grabs + 1);
    CHECK(platform::felt(platform::Feel::EndStop) == stops + 1);
    CHECK(platform::felt(platform::Feel::Detent) == detents + 1);
    CHECK(session.project.tracks[1].mixDb == kMixMostDb); // the mixer's own value: the FX MIX line and the card read it
    { // the pacer: 0 DB crossed up and straight back down, 16 ms apart: one detent felt
        CHECK(finger.down(cx, cy)); // at +6: 33 logical above 0 DB (30, and the 3 it holds there)
        finger.move(cx - 38.f, cy);  // -1 DB
        const unsigned long was = platform::felt(platform::Feel::Detent);
        finger.move(cx - 25.f, cy); // +1 DB: 0 crossed, felt
        finger.move(cx - 38.f, cy); // -1 DB again 16 ms later: crossed, not felt
        CHECK(session.mixDb(1) == -1);
        CHECK(platform::felt(platform::Feel::Detent) == was + 1);
        finger.up(cx - 38.f, cy);
        CHECK(session.undo());
        CHECK(session.mixDb(1) == kMixMostDb);
    }
    // A second drag; each is ONE step of undo. (Across 0 DB the cap holds for gesture::kFaderDetentHold: 50 logical
    // down from +6 is 9 dB, not 10.)
    CHECK(finger.down(cx, cy));
    finger.move(cx - 25.f, cy), finger.move(cx - 50.f, cy), finger.up(cx - 50.f, cy);
    CHECK(session.mixDb(1) == kMixMostDb - 9);
    CHECK(session.undo());
    CHECK(session.mixDb(1) == kMixMostDb);
    CHECK(session.undo());
    CHECK(session.mixDb(1) == before);
    // A double tap: 0 DB. Two taps too far apart: nothing.
    finger.down(cx, cy), finger.up(cx, cy);
    finger.clock += 600;
    finger.down(cx, cy), finger.up(cx, cy);
    CHECK(session.mixDb(1) == before);
    finger.down(cx, cy), finger.up(cx, cy);
    CHECK(session.mixDb(1) == 0);
    CHECK(session.undo()); // (one step)
    CHECK(session.mixDb(1) == before);
    // Another track's cell, and the desk's mouse: the same.
    const SDL_Rect& c0 = l.fader[0];
    CHECK(finger.mouse(SDL_MOUSEBUTTONDOWN, c0.x + 10.f, c0.y + 10.f));
    CHECK(finger.mouse(SDL_MOUSEMOTION, c0.x + 20.f, c0.y + 10.f));
    CHECK(finger.mouse(SDL_MOUSEBUTTONUP, c0.x + 20.f, c0.y + 10.f));
    CHECK(session.mixDb(0) == -2 + 2);
    // The mouse SDL makes from a finger is passed over (it would be the same touch twice).
    CHECK(!finger.mouse(SDL_MOUSEBUTTONDOWN, c0.x + 10.f, c0.y + 10.f, SDL_TOUCH_MOUSEID));
    CHECK(panel.dragging() == -1);
    // The screen is the buttons': a finger on it is not the panel's.
    Finger onScreen{panel, *rig.app};
    CHECK(!onScreen.down(-200.f, 100.f));
    CHECK(panel.dragging() == -1);
    // WRITE on and the song playing: the drag is written into the LEVEL lane, as the mixer card's turn.
    const AutoLane level = trackLane(2, kAutoLevelLane);
    CHECK(!laneWrittenIn(session.project, level, 0));
    session.setWriting(true);
    session.togglePlay(true);
    for (int i = 0; i < 6; ++i) rig.pass();
    const SDL_Rect& c2 = l.fader[2];
    finger.down(c2.x + 10.f, c2.y + 10.f), finger.move(c2.x + 40.f, c2.y + 10.f), finger.up(c2.x + 40.f, c2.y + 10.f);
    CHECK(laneWrittenIn(session.project, level, session.project.playScene >= 0 ? session.project.playScene : 0));
    session.togglePlay(true);
}
// The panel's parts that move by themselves (motion.hpp), held to the picture the same way, track 3 up and no button
// on the passes between:
//   what 0: track 1's LEVEL moved as a button would move it (the mixer card, undo): its cap travels over several passes;
//   what 1: a finger down on track 1's cap and held still: the cap lifts over several passes (its shadow grows), and
//           settles when let go.
//   what 2: WRITE thrown by its key (SEL + X: App::toggleWrite) and back: the switch's lever snaps over and its red
//           lamp warms up and fades, over passes with no button.
//   what 3: a finger down on WRITE and held still: in hand after kSwitchHoldMs with no event (its brass ring), pushed
//           up (thrown: the snap), let go.
//   what 4: the SCOPE's source turned a stop by a finger: the bar turns over passes after the event.
//   what 5: track 1 muted by its key (SONG's Y) and back: its mute's lever snaps and its lamp warms and fades.
//   what 6: PLAY tapped by a finger: its cap rises after the let-go (50 ms). (Its START is not handed on here.)
// Every pass the program would leave out shows the last picture; and without kStirMotion a pass goes wrong. (A touch is
// an event, as main.cpp counts one: its own pass is stirred.)
bool motionSession(const std::string& folder, unsigned ignored, int* travelling, int what = 0) {
    Rig rig(folder, "song");
    for (int i = 0; i < 10; ++i) rig.pass();
    rig.app->project().track = 2;
    const CanvasFrame f = phoneFrame();
    SidePanel panel;
    Redraw redraw(0);
    redraw.ignore(ignored);
    redraw.watchPanel(&panel, f.panelW, f.panelH);
    Surface canvas(f.canvasW, f.canvasH, f.scale);
    std::vector<Uint32> shown;
    std::vector<float> motion;
    bool fine = true, alone = false;
    *travelling = 0;
    Session& session = rig.app->session();
    const SDL_Rect c = SidePanel::layout(f.panelW, f.panelH, rig.app->project().trackCount()).fader[0];
    Finger finger{panel, *rig.app};
    float lastShown = -1.f;
    for (int i = 0; i < 120; ++i) {
        bool event = false;
        if (what == 0 && i == 20) session.setMix(0, kMixLeastDb, session.mixPan(0)); // a button: the cap travels down the whole way
        if (what == 0 && i == 70) session.setMix(0, 0, session.mixPan(0));           // ...and back up
        if (what == 1 && i == 20) finger.clock = rig.clock + 16, event = finger.down(c.x + c.w / 2.f, c.y + c.h / 2.f);
        if (what == 1 && i == 70) finger.clock = rig.clock + 16, event = finger.up(c.x + c.w / 2.f, c.y + c.h / 2.f);
        const SidePanel::Layout pl = SidePanel::layout(f.panelW, f.panelH, rig.app->project().trackCount());
        const float wx = pl.write.x + pl.write.w / 2.f, wy = pl.write.y + pl.write.h / 2.f;
        if (what == 2 && (i == 20 || i == 70)) session.setWriting(!session.writing()), event = true; // (its line said is the screen's: left out)
        if (what == 3 && i == 20) finger.clock = rig.clock + 16, event = finger.down(wx, wy);
        if (what == 3 && i == 50) finger.clock = rig.clock + 16, event = finger.move(wx, wy - 20.f);
        if (what == 3 && i == 70) finger.clock = rig.clock + 16, event = finger.up(wx, wy - 20.f);
        const float sx = pl.source.x + pl.source.w / 2.f, sy = pl.source.y + pl.source.h / 2.f;
        if (what == 4 && i == 20) finger.clock = rig.clock + 16, event = finger.down(sx, sy);
        if (what == 4 && i == 21) finger.clock = rig.clock + 16, event = finger.move(sx, sy - 30.f);
        if (what == 4 && i == 22) finger.clock = rig.clock + 16, event = finger.up(sx, sy - 30.f);
        if (what == 5 && (i == 20 || i == 70)) session.setMuted(0, !rig.app->project().tracks[0].muted), event = true;
        const float px = pl.play.x + pl.play.w / 2.f, py = pl.play.y + pl.play.h / 2.f;
        if (what == 6 && i == 20) finger.clock = rig.clock + 16, event = finger.down(px, py);
        if (what == 6 && i == 22) finger.clock = rig.clock + 16, event = finger.up(px, py);
        rig.pass();
        panel.update(session, rig.clock);
        const bool wanted = redraw.wanted(*rig.app, rig.input, event, rig.clock);
        if (redraw.stirs() == kStirMotion) alone = true;
        panel.motionReadouts(*rig.app, f.panelW, f.panelH, motion);
        if (what == 0 && !motion.empty() && motion[0] != mixLaneOfDb(static_cast<float>(session.mixDb(0)))) ++*travelling; // drawn short of where the level is
        if (what == 1 && motion.size() > 1 && motion[1] > 0.f && motion[1] < 1.f) ++*travelling; // the cap on its way up or down
        const std::size_t tail = 4 * static_cast<std::size_t>(rig.app->project().trackCount()); // the strip's parts in the motion
        if ((what == 2 || what == 3) && motion.size() > tail + 1) {
            const float lever = motion[tail], lamp = motion[tail + 1];
            if ((lever > 0.f && lever < 1.f) || (lamp > 0.f && lamp < 1.f)) ++*travelling; // the lever or the lamp on its way
        }
        if (what == 3 && i == 40) CHECK(panel.switchHeld() && motion.back() == static_cast<float>(SidePanel::kSwitchWrite));
        const std::size_t mutes = 2 * static_cast<std::size_t>(rig.app->project().trackCount()); // track 1's mute lever, then its lamp
        if (what == 5 && motion.size() > mutes + 1 && motion[mutes + 1] > 0.f && motion[mutes + 1] < 1.f) ++*travelling; // (the lamp: the lever's snap is in what 2's)
        if (what == 6 && motion.size() > tail + 2 && motion[tail + 2] > 0.f && motion[tail + 2] < 1.f) ++*travelling;
        if (what == 4 && motion.size() > tail + 4) {
            const float turn = motion[tail + 4];
            if (turn > 0.f && turn < 1.f) ++*travelling;
        }
        if (what == 0 && i == 21) CHECK(motion[0] < lastShown && motion[0] > mixLaneOfDb(static_cast<float>(kMixLeastDb))); // only just set off
        if (!motion.empty()) lastShown = motion[0];
        drawFrame(canvas.r, *canvas.fonts, *rig.app, f, panel, [&] { rig.app->draw(canvas.r, *canvas.fonts); });
        std::vector<Uint32> now = canvas.part(f.panelX, f.panelY, static_cast<int>(f.panelW * f.scale), static_cast<int>(f.panelH * f.scale));
        if (wanted) shown.swap(now);
        else if (now != shown) fine = false;
    }
    if (!ignored) CHECK(alone); // the part, and nothing else, moved on some pass
    return fine;
}

void testMotion(const std::string& folder) {
    int travelling = 0;
    CHECK(motionSession(folder + "/motion", 0, &travelling));
    // The whole throw takes about 280 ms (17 passes of 16 ms); -2 DB to -40 and back to 0 DB are most of it each way.
    std::printf("  the motor's session: %d passes with the cap on its way\n", travelling);
    CHECK(travelling >= 20 && travelling <= 40);
    int ignoredTravel = 0;
    CHECK(!motionSession(folder + "/motion-without", kStirMotion, &ignoredTravel)); // without its reason: a wrong picture
    // The cap's lift (60 ms up, and down again when let go): a few passes each way, every one drawn.
    int lifting = 0;
    CHECK(motionSession(folder + "/lift", 0, &lifting, 1));
    std::printf("  the lift's session: %d passes with the cap on its way up or down\n", lifting);
    CHECK(lifting >= 4 && lifting <= 10);
    CHECK(!motionSession(folder + "/lift-without", kStirMotion, &ignoredTravel, 1));
    // The controls (batch H5): WRITE thrown by its key (the lever's 40 ms snap, the lamp's 35 up and 180 down), held by
    // a finger, and the source turned; every pass drawn that moved, and each wrong without kStirMotion.
    for (int what : {2, 3, 4, 5, 6}) {
        int moving = 0;
        CHECK(motionSession(folder + "/controls-motion" + std::to_string(what), 0, &moving, what));
        std::printf("  the controls' session %d: %d passes with a part on its way\n", what, moving);
        CHECK(moving >= (what == 2 ? 4 : what == 5 ? 11 : 2) && moving <= 20); // (5: the lamp's 35 ms up and 180 down, an incandescent's) // (3: the snap and the lamp, 40 and 35 ms, overlap)
        CHECK(!motionSession(folder + "/controls-motion-without" + std::to_string(what), kStirMotion, &ignoredTravel, what));
    }
    { // a lane open: the levels are not drawn, so nothing of them moves on the picture
        Rig lane(folder + "/motion-lane", "auto-lane");
        for (int i = 0; i < 6; ++i) lane.pass();
        CHECK(lane.app->openLane() != nullptr);
        SidePanel p;
        p.update(lane.app->session(), lane.clock);
        std::vector<float> out(3, 1.f);
        p.motionReadouts(*lane.app, 300, 480, out);
        CHECK(out.size() == static_cast<std::size_t>(2 * lane.app->project().trackCount() + 6)); // the strip's parts alone: it stays
    }
    // A finger's cap goes where the finger takes it, at once (no travel under the finger).
    Rig rig(folder + "/motion-finger", "song");
    for (int i = 0; i < 10; ++i) rig.pass();
    SidePanel panel;
    panel.update(rig.app->session(), rig.clock);
    Finger finger{panel, *rig.app};
    const SidePanel::Layout l = SidePanel::layout(finger.frame.panelW, finger.frame.panelH, rig.app->project().trackCount());
    const SDL_Rect& c = l.fader[1];
    finger.down(c.x + 10.f, c.y + 10.f);
    finger.move(c.x + 60.f, c.y + 10.f);
    panel.update(rig.app->session(), rig.clock + 16);
    CHECK(panel.levelShown(rig.app->session(), 1) == mixLaneOfDb(static_cast<float>(rig.app->session().mixDb(1))));
    // ...and a double tap's 0 DB travels (it is let go by then).
    finger.up(c.x + 60.f, c.y + 10.f);
    finger.clock += 600;
    finger.down(c.x + 10.f, c.y + 10.f), finger.up(c.x + 10.f, c.y + 10.f);
    finger.down(c.x + 10.f, c.y + 10.f), finger.up(c.x + 10.f, c.y + 10.f);
    CHECK(rig.app->session().mixDb(1) == 0);
    panel.update(rig.app->session(), rig.clock + 32);
    CHECK(panel.levelShown(rig.app->session(), 1) != mixLaneOfDb(0.f));
    panel.update(rig.app->session(), rig.clock + 1032);
    CHECK(panel.levelShown(rig.app->session(), 1) == mixLaneOfDb(0.f));
}


void testLaneDrawing(const std::string& folder) {
    { // FX's step editor counts as well as a synth's (a tap of A on an effect's setting)
        Rig fx(folder + "/lane-fx", "auto-lane-fx");
        for (int i = 0; i < 4; ++i) fx.pass();
        CHECK(fx.app->openLane() == &fx.app->fx().lane());
    }
    Rig rig(folder + "/lane", "");
    for (int i = 0; i < 6; ++i) rig.pass();
    App& app = *rig.app;
    Session& session = app.session();
    SidePanel panel;
    Finger finger{panel, app};
    CHECK(app.openLane() == nullptr);
    // A tap of A on Phazed's first macro, as the stills open it: the lane is open on the screen shown.
    session.view = View::Device;
    app.project().track = 1;
    for (int i = 0; i < 2; ++i) rig.pass();
    const AutoLane tone = trackLane(1, 0);
    CHECK(app.phazed().lane().open(tone, 0, 1, View::Device, &app.phazed()));
    CHECK(app.openLane() == &app.phazed().lane());
    const SidePanel::LaneLayout l = SidePanel::laneLayout(finger.frame.panelW, finger.frame.panelH);
    CHECK(!laneWrittenIn(app.project(), tone, 0));
    // The panel draws the lane, not LEVELS: a written step is a purple bar, as the screen draws automation.
    const auto purple = [&] {
        const CanvasFrame f = finger.frame;
        Surface canvas(f.canvasW, f.canvasH, f.scale);
        drawFrame(canvas.r, *canvas.fonts, app, f, panel, [&] { app.draw(canvas.r, *canvas.fonts); });
        int n = 0;
        const SDL_Rect s = scaled::rectFor(f.panelPlace(), l.steps.x, l.steps.y, l.steps.w, l.steps.h);
        for (int y = s.y; y < s.y + s.h; y += 2)
            for (int x = s.x; x < s.x + s.w; x += 2) n += canvas.at(x, y) == argb(ui::kPurple);
        return n;
    };
    const int purpleBefore = purple();
    // A stroke from the first step at the top to the last at the foot, quickly (three moves): every step written,
    // falling in a line, none missed.
    const float top = l.steps.y + 2.f, foot = l.steps.y + l.steps.h - 2.f;
    const auto colX = [&](int k) { return l.steps.x + (k + 0.5f) * l.colW; };
    CHECK(finger.down(colX(0), top));
    CHECK(app.phazed().lane().stroking());
    finger.move(colX(5), top + (foot - top) * 5.f / 15.f);
    finger.move(colX(11), top + (foot - top) * 11.f / 15.f);
    finger.move(colX(15), foot);
    bool all = true, falling = true;
    float last = 2.f;
    for (int k = 0; k < kSteps; ++k) {
        const float v = laneStepIn(app.project(), tone, 0, k);
        all = all && v >= 0.f;
        falling = falling && v <= last + 1e-4f;
        last = v;
    }
    CHECK(all);
    CHECK(falling);
    CHECK(laneStepIn(app.project(), tone, 0, 0) > 0.95f);
    CHECK(laneStepIn(app.project(), tone, 0, 15) < 0.05f);
    CHECK(std::fabs(laneStepIn(app.project(), tone, 0, 8) - (1.f - 8.f / 15.f)) < 0.05f); // in a line between the moves
    CHECK(app.phazed().lane().step() == 15); // the cursor went with it
    CHECK(finger.up(colX(15), foot));
    CHECK(!app.phazed().lane().stroking());
    CHECK(purple() > purpleBefore + 100);
    // One step of undo a stroke.
    CHECK(session.undo());
    CHECK(!laneWrittenIn(app.project(), tone, 0));
    // A stroke that leaves the lane's room keeps drawing at its edge; one that starts outside it draws nothing.
    finger.down(colX(3), l.steps.y + l.steps.h / 2.f);
    finger.move(colX(3), l.steps.y - 50.f);
    finger.up(colX(3), l.steps.y - 50.f);
    CHECK(laneStepIn(app.project(), tone, 0, 3) > 0.99f);
    finger.down(colX(6), l.foot.y + l.foot.h / 2.f), finger.up(colX(6), l.foot.y + l.foot.h / 2.f);
    CHECK(laneStepIn(app.project(), tone, 0, 6) < 0.f);
    // A slow stroke, resting longer than an edit burst (0.7 s) between its moves, is still ONE step of undo.
    CHECK(session.undo()); // (the stroke off the edge above; the one from outside wrote nothing)
    CHECK(!laneWrittenIn(app.project(), tone, 0));
    finger.down(colX(1), top);
    for (int i = 0; i < 80; ++i) rig.pass(); // 1.3 s
    finger.move(colX(4), foot);
    for (int i = 0; i < 80; ++i) rig.pass();
    finger.up(colX(4), foot);
    for (int i = 0; i < 10; ++i) rig.pass();
    CHECK(laneWrittenIn(app.project(), tone, 0));
    CHECK(session.undo());
    CHECK(!laneWrittenIn(app.project(), tone, 0));
    // The lane closed under a stroke (a button on the screen): the stroke ends with it.
    finger.down(colX(9), top);
    app.phazed().lane().close();
    CHECK(app.openLane() == nullptr);
    finger.move(colX(10), top), finger.up(colX(10), top);
    CHECK(laneStepIn(app.project(), tone, 0, 10) < 0.f);
    CHECK(panel.dragging() == -1);
}

// ---- what the panel costs to draw ------------------------------------------------------------------
void measure(const std::string& folder) {
    Rig rig(folder + "/measure", "song-mixer-12");
    for (int i = 0; i < 20; ++i) rig.pass();
    const CanvasFrame f = phoneFrame();
    SidePanel panel;
    Surface canvas(f.canvasW, f.canvasH, f.scale);
    const int rounds = 30;
    const auto time = [&](const std::function<void()>& what) {
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < rounds; ++i) what();
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / rounds;
    };
    const double screen = time([&] {
        scaled::gPlace = f.screenPlace();
        rig.app->draw(canvas.r, *canvas.fonts);
        scaled::gPlace = scaled::Place();
    });
    const double side = time([&] { panel.update(rig.app->session(), rig.clock), drawPanelPart(canvas.r, *canvas.fonts, *rig.app, f, panel); scaled::gPlace = scaled::Place(); });
    std::vector<float> out;
    const double read = time([&] { panel.readouts(rig.app->session(), f.panelW, f.panelH, out); });
    Surface hand(640, 480);
    const double one = time([&] { rig.app->draw(hand.r, *hand.fonts); });
    std::printf("  a frame on this desk (software drawing): the screen %.2f ms at 1x, %.2f ms at 2.5x; the panel %.2f ms; its readouts %.4f ms\n", one, screen, side, read);
    // A whole phone frame as main.cpp draws it (the faceplate, the screen, the glass, the panel): the screen drawn into
    // its texture, and the screen kept there, only the panel drawn (batch H6).
    faceplate::Faceplate plate(canvas.r);
    ScreenTexture kept(canvas.r);
    gFaceplate = &plate, gScreenTexture = &kept;
    const auto frameOf = [&](bool fresh) { drawFrame(canvas.r, *canvas.fonts, *rig.app, f, panel, [&] { rig.app->draw(canvas.r, *canvas.fonts); }, fresh); };
    frameOf(true); // (baked first)
    const double drawnFrame = time([&] { frameOf(true); });
    const double keptFrame = time([&] { frameOf(false); });
    gFaceplate = nullptr, gScreenTexture = nullptr;
    // ...and straight, as before H6 (the faceplate, the screen onto the canvas, the panel).
    gFaceplate = &plate;
    const double straightFrame = time([&] { frameOf(true); });
    gFaceplate = nullptr;
    std::printf("  a whole phone frame: %.2f ms the screen drawn straight (before H6), %.2f ms drawn into its texture with the glass, %.2f ms the screen kept (the panel alone moved)\n", straightFrame, drawnFrame, keptFrame);
}

} // namespace

// ---- nothing pixelated (owner, 2026-12-03): a curved part's edge has no hard staircase ------------------------------
// In the box (x0..x1, y0..y1) of real pixels: the rows where a run of `fg` starts or ends straight against the
// background (the colour at the box's own edge on that row), with no pixel between them. A shape drawn at 1x and made
// bigger, or drawn at the real pixels with no feathered edge, has such rows on every curve; a feathered one none.
int hardRows(const Surface& s, int x0, int x1, int y0, int y1, Uint32 fg) {
    int hard = 0;
    for (int y = y0; y < y1; ++y) {
        int first = -1, last = -1;
        for (int x = x0; x < x1; ++x)
            if (s.at(x, y) == fg) last = x, first = first < 0 ? x : first;
        if (first < 0) continue;
        if (first > x0 && s.at(first - 1, y) == s.at(x0, y)) ++hard;
        if (last + 1 < x1 && s.at(last + 1, y) == s.at(x1 - 1, y)) ++hard;
    }
    return hard;
}
// The rows of the box that have `fg` in them at all.
int rowsWith(const Surface& s, int x0, int x1, int y0, int y1, Uint32 fg) {
    int n = 0;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
            if (s.at(x, y) == fg) {
                ++n;
                break;
            }
    return n;
}


// ---- the controls (batch H5): PLAY, WRITE, a mute under each LEVEL, the SCOPE's source --------------------------
// The panel's keys handed on as main.cpp hands them: through the Input, to App::onButton.
int handPanelKeys(SidePanel& panel, Rig& rig) {
    return pressPanelKeys(panel, rig.input, [&](const ButtonEvent& e) { rig.app->onButton(e, rig.input); });
}
float midX(const SDL_Rect& c) { return c.x + c.w / 2.f; }
float midY(const SDL_Rect& c) { return c.y + c.h / 2.f; }

// Held long enough to be in hand (a pass with the finger still), then pushed `by` logical up (less) or down (more).
void holdAndPush(Finger& finger, SidePanel& panel, Session& session, float x, float y, float by, bool letGo = true) {
    finger.down(x, y);
    finger.clock += gesture::kSwitchHoldMs + 10;
    panel.update(session, finger.clock);
    finger.move(x, y + by / 2.f);
    finger.move(x, y + by);
    if (letGo) finger.up(x, y + by);
}

void testControls(const std::string& folder) {
    Rig rig(folder + "/controls", "song");
    for (int i = 0; i < 10; ++i) rig.pass();
    Session& session = rig.app->session();
    Project& project = rig.app->project();
    SidePanel panel;
    Finger finger{panel, *rig.app};
    finger.clock = rig.clock;
    panel.update(session, finger.clock);
    const SidePanel::Layout l = SidePanel::layout(finger.frame.panelW, finger.frame.panelH, project.trackCount());

    // PLAY is START: down, the song plays (SONG: from its cursor) and START is held as the controller's would be;
    // let go, START is let go. A press and a let-go are felt.
    CHECK(!project.playing);
    unsigned long presses = platform::felt(platform::Feel::Press), releases = platform::felt(platform::Feel::Release);
    CHECK(finger.down(midX(l.play), midY(l.play)));
    CHECK(panel.playDown());
    CHECK(handPanelKeys(panel, rig) == 1);
    CHECK(rig.input.held(Button::Start) && project.playing);
    CHECK(platform::felt(platform::Feel::Press) == presses + 1);
    finger.move(midX(l.play) + 30.f, midY(l.play) - 30.f); // (a finger that wanders: still held)
    CHECK(handPanelKeys(panel, rig) == 0 && rig.input.held(Button::Start));
    CHECK(finger.up(midX(l.play) + 30.f, midY(l.play) - 30.f));
    CHECK(handPanelKeys(panel, rig) == 1);
    CHECK(!rig.input.held(Button::Start) && project.playing && !panel.playDown());
    CHECK(platform::felt(platform::Feel::Release) == releases + 1);
    finger.down(midX(l.play), midY(l.play)), finger.up(midX(l.play), midY(l.play));
    CHECK(handPanelKeys(panel, rig) == 2 && !project.playing); // again: it stops, as START does
    // ...the same as the controller's START on that screen: a twin pressed by its Input plays alike.
    {
        Rig twin(folder + "/controls-twin", "song");
        for (int i = 0; i < 10; ++i) twin.pass();
        ButtonEvent e;
        CHECK(twin.input.touchKey(Button::Start, true, e));
        twin.app->onButton(e, twin.input);
        finger.down(midX(l.play), midY(l.play));
        handPanelKeys(panel, rig);
        CHECK(twin.app->project().playing == project.playing && twin.app->project().playScene == project.playScene);
        CHECK(twin.input.touchKey(Button::Start, false, e));
        twin.app->onButton(e, twin.input);
        finger.up(midX(l.play), midY(l.play));
        handPanelKeys(panel, rig);
        finger.down(midX(l.play), midY(l.play)), finger.up(midX(l.play), midY(l.play));
        handPanelKeys(panel, rig);
        CHECK(!project.playing);
    }
    // START already held on the controller: PLAY presses nothing more.
    ButtonEvent held;
    CHECK(rig.input.touchKey(Button::Start, true, held));
    finger.down(midX(l.play), midY(l.play));
    CHECK(handPanelKeys(panel, rig) == 0);
    finger.up(midX(l.play), midY(l.play));
    CHECK(handPanelKeys(panel, rig) == 1 && !rig.input.held(Button::Start)); // (its let-go is START's let-go)

    // WRITE: a tap does nothing, a swipe does nothing; held, then pushed up: on, with SEL + X's line; down: off.
    const float wx = midX(l.write), wy = midY(l.write), throwL = gesture::points(gesture::kSwitchThrowPoints);
    CHECK(!session.writing());
    finger.down(wx, wy), finger.up(wx, wy);
    CHECK(!session.writing() && panel.switchFor() == -1);
    finger.down(wx, wy), finger.move(wx, wy - 20.f), finger.move(wx, wy - 40.f), finger.up(wx, wy - 40.f); // a swipe
    CHECK(!session.writing());
    const unsigned long grabs = platform::felt(platform::Feel::Grab), throws = platform::felt(platform::Feel::Throw);
    finger.down(wx, wy);
    CHECK(panel.switchFor() == SidePanel::kSwitchWrite && !panel.switchHeld());
    finger.clock += gesture::kSwitchHoldMs + 10;
    panel.update(session, finger.clock); // in hand with the finger still: a tick
    CHECK(panel.switchHeld() && platform::felt(platform::Feel::Grab) == grabs + 1);
    finger.move(wx, wy - throwL * 0.5f);
    CHECK(!session.writing()); // short of the middle
    finger.move(wx, wy - throwL - 1.f);
    CHECK(session.writing() && platform::felt(platform::Feel::Throw) == throws + 1);
    CHECK(std::strcmp(rig.app->undoSaid(), "WRITE ON: MOVES ARE RECORDED") == 0);
    finger.up(wx, wy - throwL - 1.f);
    CHECK(session.writing() && panel.switchFor() == -1);
    holdAndPush(finger, panel, session, wx, wy, throwL * 0.6f); // let go short of the middle: it springs back
    CHECK(session.writing());
    holdAndPush(finger, panel, session, wx, wy, -throwL - 4.f); // pushed up when on: nothing (it is up)
    CHECK(session.writing());
    holdAndPush(finger, panel, session, wx, wy, throwL + 1.f);
    CHECK(!session.writing() && std::strcmp(rig.app->undoSaid(), "WRITE OFF") == 0);
    // A key throws it mid-hold (SEL + X): the switch carries on from there; one push back puts it back.
    holdAndPush(finger, panel, session, wx, wy, 0.f, false);
    CHECK(rig.app->toggleWrite() && session.writing());
    panel.update(session, finger.clock);
    finger.move(wx, wy + throwL + 1.f), finger.up(wx, wy + throwL + 1.f);
    CHECK(!session.writing());
    // ...and a key that threw it since the last pass (the same pass's SEL + X), then a push the same way: nothing more.
    holdAndPush(finger, panel, session, wx, wy, 0.f, false);
    CHECK(rig.app->toggleWrite() && session.writing());
    finger.move(wx, wy - throwL - 1.f), finger.up(wx, wy - throwL - 1.f);
    CHECK(session.writing());
    CHECK(rig.app->toggleWrite() && !session.writing());
    // Let go short of the middle, the lever springs back at its own pace (80 ms), not the snap's (40).
    {
        std::vector<float> m;
        const std::size_t tail = 4 * static_cast<std::size_t>(project.trackCount());
        holdAndPush(finger, panel, session, wx, wy, -throwL * 0.6f, false);
        panel.update(session, finger.clock);
        panel.motionReadouts(*rig.app, finger.frame.panelW, finger.frame.panelH, m);
        const float held = m[tail];
        CHECK(held > 0.2f && held < 0.5f); // up toward the middle with the finger
        finger.up(wx, wy - throwL * 0.6f); // (its event 16 ms on)
        panel.update(session, finger.clock);
        panel.motionReadouts(*rig.app, finger.frame.panelW, finger.frame.panelH, m);
        CHECK(std::fabs(m[tail] - (held - 16.f / motion::kSpringBackMs)) < 1e-3f);
        panel.update(session, finger.clock + 400);
        panel.motionReadouts(*rig.app, finger.frame.panelW, finger.frame.panelH, m);
        CHECK(m[tail] == 0.f && !session.writing());
        finger.clock += 400;
    }
    // The four shoulders down (a panic): WRITE is not thrown, as SEL + X is not.
    ButtonEvent e;
    for (Button b : {Button::L1, Button::R1, Button::L2, Button::R2}) rig.input.touchKey(b, true, e), rig.app->onButton(e, rig.input);
    holdAndPush(finger, panel, session, wx, wy, -throwL - 1.f);
    CHECK(!session.writing());
    for (Button b : {Button::L1, Button::R1, Button::L2, Button::R2}) rig.input.touchKey(b, false, e), rig.app->onButton(e, rig.input);
    for (int i = 0; i < 300; ++i) rig.pass(); // (the panic's note goes)
    finger.clock = rig.clock;
    holdAndPush(finger, panel, session, wx, wy, -throwL - 1.f);
    CHECK(session.writing());
    holdAndPush(finger, panel, session, wx, wy, throwL + 1.f);
    CHECK(!session.writing());

    // A MUTE under each LEVEL: held and pushed down, the track is muted, as SONG's Y mutes it; up, it sounds. A tap:
    // nothing. The cell's upper part is still its fader.
    for (int t : {1, project.trackCount() - 1}) {
        const SDL_Rect& m = l.mute[t];
        const bool was = project.tracks[t].muted;
        finger.down(midX(m), midY(m)), finger.up(midX(m), midY(m));
        CHECK(project.tracks[t].muted == was && panel.dragging() == -1);
        holdAndPush(finger, panel, session, midX(m), midY(m), was ? -throwL - 1.f : throwL + 1.f);
        CHECK(project.tracks[t].muted == !was);
        holdAndPush(finger, panel, session, midX(m), midY(m), was ? throwL + 1.f : -throwL - 1.f);
        CHECK(project.tracks[t].muted == was);
    }
    finger.down(midX(l.fader[2]), l.fader[2].y + 10.f);
    CHECK(panel.dragging() == 2 && panel.switchFor() == -1);
    finger.up(midX(l.fader[2]), l.fader[2].y + 10.f);
    // QUEUED MUTES: at NEXT BAR with the song playing the mute waits for the bar line, as Y's does.
    {
        Rig queued(folder + "/controls-queued", "song");
        for (int i = 0; i < 10; ++i) queued.pass();
        Rig keyed(folder + "/controls-keyed", "song");
        for (int i = 0; i < 10; ++i) keyed.pass();
        for (Rig* r : {&queued, &keyed}) r->app->session().setMutes(Session::kMutesNextBar), r->app->session().togglePlay(true), r->pass();
        SidePanel qp;
        Finger qf{qp, *queued.app};
        qf.clock = queued.clock;
        qp.update(queued.app->session(), qf.clock);
        const bool was = queued.app->project().tracks[1].muted;
        holdAndPush(qf, qp, queued.app->session(), midX(l.mute[1]), midY(l.mute[1]), was ? -throwL - 1.f : throwL + 1.f);
        keyed.app->session().setMuted(1, !was); // SONG's Y
        CHECK(queued.app->project().tracks[1].muted == keyed.app->project().tracks[1].muted);
        CHECK(queued.app->session().mutesWaiting() && keyed.app->session().mutesWaiting());
    }

    // The SCOPE's source: a selector, a stop every kSelectorStopPoints up; a bump past the end; a tap: nothing.
    const float sx = midX(l.source), sy = midY(l.source), stop = gesture::points(gesture::kSelectorStopPoints);
    CHECK(panel.source() == SidePanel::kSourceTrack);
    finger.down(sx, sy), finger.up(sx, sy);
    CHECK(panel.source() == SidePanel::kSourceTrack);
    const unsigned long detents = platform::felt(platform::Feel::Detent), bumps = platform::felt(platform::Feel::EndStop);
    finger.down(sx, sy);
    finger.move(sx, sy - stop - 1.f);
    CHECK(panel.source() == SidePanel::kSourceMaster);
    finger.clock += 100;
    finger.move(sx, sy - 2.f * stop - 1.f);
    CHECK(panel.source() == SidePanel::kSourceInput);
    finger.clock += 100;
    finger.move(sx, sy - 4.f * stop);
    CHECK(panel.source() == SidePanel::kSourceInput && platform::felt(platform::Feel::EndStop) == bumps + 1);
    finger.up(sx, sy - 4.f * stop);
    CHECK(platform::felt(platform::Feel::Detent) == detents + 2);
    // MASTER shows the master's ring; INPUT, with no recording open, a flat line (and says so).
    ScopeRing ring;
    float stereo[512];
    for (int i = 0; i < 256; ++i) stereo[2 * i] = std::sin(i * 0.1f), stereo[2 * i + 1] = std::sin(i * 0.1f) * 0.5f;
    ring.write(stereo, 256, 2);
    panel.listenTo(&ring);
    std::vector<float> out;
    panel.update(session, finger.clock + 16);
    panel.readouts(session, finger.frame.panelW, finger.frame.panelH, out);
    CHECK(out.size() >= 257u && out[out.size() - 257] == 0.f); // INPUT: not open
    for (std::size_t i = out.size() - 256; i < out.size(); ++i) CHECK(out[i] == 0.f);
    finger.down(sx, sy), finger.move(sx, sy + stop + 1.f), finger.up(sx, sy + stop + 1.f);
    CHECK(panel.source() == SidePanel::kSourceMaster);
    panel.readouts(session, finger.frame.panelW, finger.frame.panelH, out);
    CHECK(out[out.size() - 257] == 1.f);
    CHECK(std::fabs(out.back() - std::sin(255 * 0.1f) * 0.75f) < 1e-6f); // (the mean of the two sides)
    finger.down(sx, sy), finger.move(sx, sy + stop + 1.f), finger.up(sx, sy + stop + 1.f);
    CHECK(panel.source() == SidePanel::kSourceTrack);
    std::vector<float> trackOut;
    panel.readouts(session, finger.frame.panelW, finger.frame.panelH, trackOut);
    CHECK(trackOut.size() + 257 == out.size()); // TRACK: the screen's own SIGNAL samples, compared there
    panel.listenTo(nullptr);
    // INPUT while a recording is open: what the input hears, as handed to the recorder.
    {
        struct Mic : AudioInput {
            bool start() override { return true; }
            void stop() override {}
            int read(float* out, int most) override {
                if (gave) return gave = false, 0; // (a block a pass: the Session reads until nothing comes)
                const int n = most < 512 ? most : 512;
                for (int i = 0; i < n; ++i) out[i] = 0.25f;
                gave = true;
                return n;
            }
            bool gave = false;
        } mic;
        const std::string samples = folder + "/controls-samples";
        mkdir(samples.c_str(), 0755);
        session.useSampleFolder(samples);
        session.useAudioInput(&mic);
        finger.down(sx, sy), finger.move(sx, sy - 2.f * stop - 1.f), finger.up(sx, sy - 2.f * stop - 1.f);
        CHECK(panel.source() == SidePanel::kSourceInput);
        session.toggleRecording(0, 0);
        CHECK(session.recording() == Session::Rec::Waiting || session.recording() == Session::Rec::Recording);
        for (int i = 0; i < 4; ++i) rig.pass();
        panel.readouts(session, finger.frame.panelW, finger.frame.panelH, out);
        CHECK(out[out.size() - 257] == 1.f && out.back() == 0.25f);
        session.dropRecording();
        session.useAudioInput(nullptr);
        for (int i = 0; i < 2; ++i) rig.pass();
        finger.down(sx, sy), finger.move(sx, sy + 2.f * stop + 1.f), finger.up(sx, sy + 2.f * stop + 1.f);
        CHECK(panel.source() == SidePanel::kSourceTrack);
    }

    // Drawn: the toggles' nuts smooth at 2.5x (no staircase on the round edge), and each lamp lit when on.
    session.setMuted(1, false);
    holdAndPush(finger, panel, session, wx, wy, -throwL - 1.f);
    for (int i = 0; i < 20; ++i) panel.update(session, finger.clock += 16);
    const CanvasFrame f = phoneFrame();
    Surface canvas(f.canvasW, f.canvasH, f.scale);
    drawFrame(canvas.r, *canvas.fonts, *rig.app, f, panel, [&] { rig.app->draw(canvas.r, *canvas.fonts); });
    const SidePanel::Knobs k = SidePanel::knobs(l);
    const float s = f.scale;
    const int nx = scaled::edgeX(f.panelPlace(), k.writeX), ny = scaled::edgeY(f.panelPlace(), k.writeY);
    const Uint32 nickel = canvas.at(nx - static_cast<int>(SidePanel::kSwitchNutR * 0.8f * s), ny);
    const int r0 = static_cast<int>((SidePanel::kSwitchNutR + 2.f) * s);
    const int rows = rowsWith(canvas, nx - r0, nx, ny - r0, ny + r0, nickel);
    CHECK(rows >= 10);
    CHECK(hardRows(canvas, nx - r0, nx, ny - r0, ny + r0, nickel) * 4 <= rows);
    // In hand, a brass ring round the nut.
    const int ringX = nx - static_cast<int>(std::lround((SidePanel::kSwitchNutR + 1.2f) * s));
    CHECK(canvas.at(ringX, ny) != argb(ui::kBrass));
    finger.down(midX(l.write), midY(l.write));
    finger.clock += gesture::kSwitchHoldMs + 10;
    panel.update(session, finger.clock);
    CHECK(panel.switchHeld());
    drawFrame(canvas.r, *canvas.fonts, *rig.app, f, panel, [&] { rig.app->draw(canvas.r, *canvas.fonts); });
    CHECK(canvas.at(ringX, ny) == argb(ui::kBrass));
    finger.up(midX(l.write), midY(l.write));
    session.setWriting(false);
}

// ---- the panel's parts dressed (batch H4) ------------------------------------------------------------------------
void testDressed(const std::string& folder) {
    // The lenses: a meter lights them in kLensSteps steps a lens, each lens from dark to full in turn.
    CHECK(SidePanel::lensesLit(0.f) == 0.f);
    CHECK(SidePanel::lensesLit(1.f) == static_cast<float>(SidePanel::kLenses));
    CHECK(SidePanel::lensesLit(2.f) == static_cast<float>(SidePanel::kLenses));
    CHECK(SidePanel::lensesLit(-1.f) == 0.f);
    CHECK(SidePanel::lensesLit(std::nanf("")) == 0.f);
    CHECK(SidePanel::lensesLit(0.5f) == SidePanel::kLenses / 2.f);
    CHECK(SidePanel::lensesLit(1.f / 96.f) == 1.f / SidePanel::kLensSteps); // the smallest step
    CHECK(SidePanel::lensesLit(0.4f / 96.f) == 0.f);                        // ...rounded, not cut
    CHECK(SidePanel::lensesLit(0.6f / 96.f) == 1.f / SidePanel::kLensSteps);
    CHECK(SidePanel::lensLight(0.f, 0) == 0.f);
    CHECK(SidePanel::lensLight(2.5f, 0) == 1.f && SidePanel::lensLight(2.5f, 1) == 1.f);
    CHECK(SidePanel::lensLight(2.5f, 2) == 0.5f && SidePanel::lensLight(2.5f, 3) == 0.f);
    CHECK(SidePanel::lensLight(12.f, 11) == 1.f);
    // The cell's parts inside it, the lenses across the slot's width.
    const CanvasFrame f = phoneFrame();
    const SidePanel::Layout l = SidePanel::layout(f.panelW, f.panelH, 12);
    for (int t = 0; t < 12; ++t) {
        const SDL_Rect& c = l.fader[t];
        const SidePanel::CellParts p = SidePanel::cellParts(c);
        CHECK(p.tapeX >= c.x && p.tapeX + p.tapeW <= c.x + c.w && p.tapeY >= c.y);
        CHECK(p.slotY - p.capH / 2.f > p.tapeY + p.tapeH); // the cap clear of the tape
        CHECK(p.lensY - p.lensR > p.slotY + p.capH / 2.f); // the lenses clear of the cap
        CHECK(p.lensY + p.lensR < c.y + c.h - SidePanel::kMuteH); // ...and of the mute under them
        CHECK(p.muteY - SidePanel::kMuteNutR - 1.f >= c.y + c.h - SidePanel::kMuteH && p.muteY + SidePanel::kMuteNutR < c.y + c.h);
        CHECK(c.x + 6.f + p.lensGap * SidePanel::kLenses <= c.x + c.w - 5.f);
    }
    // The smooth shapes the parts are made of: at 2.5 every curved edge is feathered (no hard row).
    {
        Surface s(200, 200, 2.5f);
        s.clear(0xff000000u);
        scaled::gPlace = scaled::Place{2.5f, 0, 0};
        const SDL_Color white = {255, 255, 255, 255};
        smooth::disc(s.r, 20.f, 20.f, 8.f, white);
        smooth::roundRect(s.r, 40.f, 4.f, 30.f, 30.f, 6.f, white);
        const float tri[] = {10.f, 40.f, 34.f, 52.f, 10.f, 64.f}; // PLAY's mark: slanted edges, feathered as well
        smooth::polygon(s.r, tri, 3, white);
        scaled::gPlace = scaled::Place();
        CHECK(rowsWith(s, 20, 90, 96, 164, 0xffffffffu) > 40);
        CHECK(hardRows(s, 20, 90, 96, 164, 0xffffffffu) * 4 <= rowsWith(s, 20, 90, 96, 164, 0xffffffffu));
        CHECK(rowsWith(s, 20, 80, 20, 80, 0xffffffffu) > 30);
        // (A row in four at most: the desk's software renderer drops the faintest pixel of a feather here and there on a
        // shape's right side, its fill rule between two triangles; Metal does not. A 1x shape made bigger: every row, both sides.)
        const int discRows = rowsWith(s, 20, 80, 20, 80, 0xffffffffu);
        CHECK(hardRows(s, 20, 80, 20, 80, 0xffffffffu) * 4 <= discRows);   // the disc
        CHECK(hardRows(s, 95, 120, 5, 30, 0xffffffffu) * 4 <= rowsWith(s, 95, 120, 5, 30, 0xffffffffu)); // the box's round top left corner
        // ...and the same disc filled by plain boxes at 1x made bigger (what the owner does not want) has hard rows.
        Surface b(200, 200, 2.5f);
        b.clear(0xff000000u);
        scaled::gPlace = scaled::Place{2.5f, 0, 0};
        for (int y = -8; y < 8; ++y)
            for (int x = -8; x < 8; ++x)
                if ((x + 0.5f) * (x + 0.5f) + (y + 0.5f) * (y + 0.5f) <= 64.f) ui::fill(b.r, 20 + x, 20 + y, 1, 1, white);
        scaled::gPlace = scaled::Place();
        CHECK(hardRows(b, 20, 80, 20, 80, 0xffffffffu) >= 2 * rowsWith(b, 20, 80, 20, 80, 0xffffffffu) - 2);
    }
    // On the panel as drawn: a meter's lens (unlit: the song stopped, nothing heard) has no hard row, nor the map's lens.
    Rig rig(folder + "/dressed", "song");
    for (int i = 0; i < 10; ++i) rig.pass();
    SidePanel panel;
    panel.update(rig.app->session(), rig.clock);
    Surface canvas(f.canvasW, f.canvasH, f.scale);
    const unsigned long shapes = smooth::shapesDrawn();
    drawFrame(canvas.r, *canvas.fonts, *rig.app, f, panel, [&] { rig.app->draw(canvas.r, *canvas.fonts); });
    CHECK(smooth::shapesDrawn() > shapes + 100); // drawn of smooth shapes, at the real pixels
    const SDL_Rect& c = SidePanel::layout(f.panelW, f.panelH, rig.app->project().trackCount()).fader[1];
    const SidePanel::CellParts p = SidePanel::cellParts(c);
    const scaled::Place at = f.panelPlace();
    const int lx = scaled::edgeX(at, c.x + 6.f + p.lensGap * 6.5f), ly = scaled::edgeY(at, p.lensY);
    const Uint32 glass = canvas.at(lx, ly);
    CHECK(glass != canvas.at(lx + 5, ly) && glass != canvas.at(lx - 5, ly)); // a lens there, on its plate (the next 11 pixels on)
    CHECK(rowsWith(canvas, lx - 7, lx + 6, ly - 6, ly + 7, glass) >= 4);
    CHECK(hardRows(canvas, lx - 7, lx + 6, ly - 6, ly + 7, glass) * 4 <= rowsWith(canvas, lx - 7, lx + 6, ly - 6, ly + 7, glass));
    // The handheld's frame draws none of it: no smooth shape, the screen's picture as app.draw's alone.
    Surface hand(640, 480), alone(640, 480);
    const unsigned long before = smooth::shapesDrawn();
    drawFrame(hand.r, *hand.fonts, *rig.app, handheldFrame(), panel, [&] { rig.app->draw(hand.r, *hand.fonts); });
    rig.app->draw(alone.r, *alone.fonts);
    CHECK(smooth::shapesDrawn() == before);
    CHECK(hand.part(0, 0, 640, 480) == alone.part(0, 0, 640, 480));
}

int main(int argc, char** argv) {
    SDL_Init(0);
    if (ttf().empty()) {
        std::printf("phone_test: the lettering was not found\n");
        return 1;
    }
    const std::string folder = tempFolder("phone");
    if (argc > 1 && std::strcmp(argv[1], "--measure") == 0) {
        measure(folder);
        return 0;
    }
    testMaths();
    testPlainIsSdl();
    testSlantedLine();
    testLetters();
    testFrame();
    testPanelLayout();
    testMovedAtOneIsTheHandheld(folder);
    testPanelBesideScreen(folder);
    testFaceplateParts();
    testFaceplateColours();
    testFaceplateDrawn(folder);
    testPanelRedraw(folder);
    testGlass();
    testScreenTexture(folder);
    testScreenWanted(folder);
    testScreenKept(folder);
    testFaders(folder);
    testMotion(folder);
    testLaneDrawing(folder);
    testDressed(folder);
    testControls(folder);
    std::printf(failures ? "phone_test: %d FAILED\n" : "phone_test: all passed\n", failures);
    return failures ? 1 : 0;
}
