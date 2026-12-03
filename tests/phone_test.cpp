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
#include "motion.hpp"
#include "phone_layout.hpp"
#include "platform.hpp"
#include "redraw.hpp"
#include "side_panel.hpp"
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
    // Boxes side by side meet with no seam and no overlap, any width, anywhere.
    bool seams = false, sizes = false;
    for (int x = -20; x < 200; ++x)
        for (int w = 2; w < 30; ++w) {
            const SDL_Rect a = scaled::rectFor(phone, x, 0, w, 10), b = scaled::rectFor(phone, x + w, 0, 7, 10);
            seams = seams || a.x + a.w != b.x;
            sizes = sizes || std::abs(a.w - static_cast<int>(w * 2.5f)) > 1;
        }
    CHECK(!seams);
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

// ---- a slanted line at 2.5: thin pixels thick all along it, at the real pixels (not stairs of boxes) ------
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
        bool three = true;
        for (int at : {10, 50, 95}) { // near its start, its middle, its end
            int n = 0;
            if (level) n = litDown(s, at);
            else
                for (int x = 0; x < 120; ++x) n += (s.at(x, at) & 0xff) > 0;
            three = three && n == 3;
        }
        CHECK(three);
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
            // A finger's size: Apple's 44 points, 132 real pixels on the 16 Pro, both ways.
            CHECK(c.w * f.scale >= 132.f && c.h * f.scale >= 132.f);
            for (int u = t + 1; u < tracks; ++u) CHECK(!overlap(c, l.fader[u]));
        }
        CHECK(l.sceneRows >= 8); // the map shows eight scenes or more, even at twelve tracks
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
// The LEVEL's motor (motion.hpp), held to the picture the same way: track 1's level is moved as a button would move it
// (the mixer card, undo), with no event on the pass, track 3 up; its cap travels over several passes by itself. Every
// pass the program would leave out shows the last picture; and without kStirMotion a pass goes wrong.
bool motionSession(const std::string& folder, unsigned ignored, int* travelling) {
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
    for (int i = 0; i < 120; ++i) {
        if (i == 20) session.setMix(0, kMixLeastDb, session.mixPan(0)); // a button: the cap travels down the whole way
        if (i == 70) session.setMix(0, 0, session.mixPan(0));           // ...and back up
        rig.pass();
        panel.update(session, rig.clock);
        const bool wanted = redraw.wanted(*rig.app, rig.input, false, rig.clock);
        if (redraw.stirs() == kStirMotion) alone = true;
        panel.motionReadouts(*rig.app, f.panelW, f.panelH, motion);
        if (!motion.empty() && motion[0] != static_cast<float>(std::lround(mixLaneOfDb(static_cast<float>(session.mixDb(0))) *
                                                                         (SidePanel::layout(f.panelW, f.panelH, rig.app->project().trackCount()).fader[0].w - 10))))
            ++*travelling; // drawn short of where the level is: on its way
        drawFrame(canvas.r, *canvas.fonts, *rig.app, f, panel, [&] { rig.app->draw(canvas.r, *canvas.fonts); });
        std::vector<Uint32> now = canvas.part(f.panelX, f.panelY, static_cast<int>(f.panelW * f.scale), static_cast<int>(f.panelH * f.scale));
        if (wanted) shown.swap(now);
        else if (now != shown) fine = false;
        if (i == 21) { // a pass after the button: the cap has only just set off, so its bar is still lit at its start
            const SDL_Rect& c = SidePanel::layout(f.panelW, f.panelH, rig.app->project().trackCount()).fader[0];
            const int barX = c.x + 5, barY = c.y + c.h - 5 - 3 - 2 - 7;
            const SDL_Rect at = scaled::rectFor(f.panelPlace(), barX + 1, barY + 3, 1, 1);
            CHECK(canvas.at(at.x + 1, at.y + 1) == argb(ui::kText));
        }
    }
    if (!ignored) CHECK(alone); // the motor, and nothing else, moved on some pass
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
    { // a lane open: the levels are not drawn, so nothing of them moves on the picture
        Rig lane(folder + "/motion-lane", "auto-lane");
        for (int i = 0; i < 6; ++i) lane.pass();
        CHECK(lane.app->openLane() != nullptr);
        SidePanel p;
        p.update(lane.app->session(), lane.clock);
        std::vector<float> out(3, 1.f);
        p.motionReadouts(*lane.app, 300, 480, out);
        CHECK(out.empty());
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
}

} // namespace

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
    testPanelRedraw(folder);
    testFaders(folder);
    testMotion(folder);
    testLaneDrawing(folder);
    std::printf(failures ? "phone_test: %d FAILED\n" : "phone_test: all passed\n", failures);
    return failures ? 1 : 0;
}
