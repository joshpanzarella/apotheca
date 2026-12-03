#include "side_panel.hpp"

#include <cmath>
#include <cstdio>

#include "app.hpp"
#include "auto_editor.hpp"
#include "draw_scale.hpp"
#include "instruments.hpp"
#include "session.hpp"
#include "smooth_draw.hpp"

namespace apotheca {
using namespace ui;

namespace {
constexpr int kMapRowH = 16; // a scene's row on the map, its gap of 1 included
constexpr int kMapMostCellW = 40;
constexpr int kScopePoints = 256; // of the scope's newest kScopeSamples: one a pixel or so at 2.5x
} // namespace

SidePanel::Layout SidePanel::layout(int w, int h, int tracks) {
    Layout l;
    if (tracks < 1) tracks = 1;
    if (tracks > kNumTracks) tracks = kNumTracks;
    const int innerW = w - 2 * kInset;
    int y = kInset;
    l.levelsHead = {kInset, y, innerW, kHeadH};
    y += kHeadH;
    l.faderCols = tracks < kFadersPerRow ? tracks : kFadersPerRow;
    l.faderRows = (tracks + kFadersPerRow - 1) / kFadersPerRow;
    l.levels = {kInset, y, innerW, l.faderRows * kFaderRowH};
    for (int t = 0; t < kNumTracks; ++t) {
        if (t >= tracks) {
            l.fader[t] = {0, 0, 0, 0};
            continue;
        }
        const int row = t / kFadersPerRow, col = t % kFadersPerRow;
        // Four to a row whatever the count, so a track's cell stays where it was as tracks are added.
        const int x0 = kInset + innerW * col / kFadersPerRow, x1 = kInset + innerW * (col + 1) / kFadersPerRow;
        l.fader[t] = {x0, y + row * kFaderRowH, x1 - x0 - 3, kFaderRowH - 3};
    }
    y += l.levels.h + kGap;
    l.scopeHead = {kInset, y, innerW, kHeadH};
    y += kHeadH;
    l.scope = {kInset, y, innerW, kScopeH};
    y += kScopeH + kGap;
    l.songHead = {kInset, y, innerW, kHeadH};
    y += kHeadH;
    const int mapH = h - kInset - y;
    l.sceneRows = mapH / kMapRowH < 1 ? 1 : mapH / kMapRowH;
    const int mapW = innerW - kSceneNumberW;
    l.cellW = mapW / tracks > kMapMostCellW ? kMapMostCellW : mapW / tracks;
    l.cellH = kMapRowH;
    l.song = {kInset + kSceneNumberW, y, l.cellW * tracks, l.sceneRows * kMapRowH};
    return l;
}

int SidePanel::firstScene(int sceneUp, int playing, int count, int rows) {
    if (rows < 1) rows = 1;
    const int last = count > sceneUp + 1 ? count : sceneUp + 1; // the scene up is in sight even past the song's end
    int first = sceneUp - rows / 2;
    // While playing, the scene playing too, if both fit; if not, the one playing.
    if (playing >= 0) {
        const int lo = playing < sceneUp ? playing : sceneUp, hi = playing < sceneUp ? sceneUp : playing;
        first = hi - lo < rows ? lo - (rows - 1 - (hi - lo)) / 2 : playing - rows / 2;
    }
    if (first > last - rows) first = last - rows;
    if (first < 0) first = 0;
    return first;
}

float SidePanel::meterPart(float peak) {
    if (!(peak > 0.f)) return 0.f;
    const float db = 20.f * std::log10(peak);
    const float part = (db - kMeterFloorDb) / -kMeterFloorDb;
    return part < 0.f ? 0.f : (part > 1.f ? 1.f : part);
}

float SidePanel::nextDb(float shownDb, float peak, float seconds) {
    const float db = peak > 0.f ? 20.f * std::log10(peak) : kMeterFloorDb; // (not a number: the floor)
    float fallen = shownDb - kFallDbPerSecond * (seconds > 0.f ? seconds : 0.f);
    if (fallen < kMeterFloorDb) fallen = kMeterFloorDb;
    return db > fallen ? db : fallen;
}

void SidePanel::update(const Session& session, Uint32 nowMs) {
    const float gone = started_ && nowMs > lastMs_ ? static_cast<float>(nowMs - lastMs_) / 1000.f : 0.f;
    started_ = true;
    lastMs_ = nowMs;
    for (int t = 0; t < kNumTracks; ++t) shownDb_[t] = nextDb(shownDb_[t], session.engine.trackPeak(t), gone);
    // The caps: a finger's goes where the finger takes it; the rest travel on their motors (the first value is taken).
    const int tracks = session.project.trackCount();
    for (int t = 0; t < kNumTracks; ++t) {
        if (t >= tracks) continue; // (a track added later takes its value where it stands, as a fresh motor does)
        const float target = mixLaneOfDb(static_cast<float>(session.mixDb(t)));
        if (fader_.id() == t) {
            level_[t].jump(target);
        } else {
            level_[t].set(target);
            level_[t].advance(gone);
        }
        lift_[t].advance(fader_.id() == t ? 1.f : 0.f, gone * 1000.f); // a held cap lifts, a let-go one settles
    }
}

float SidePanel::lensesLit(float part) {
    const float p = part > 0.f ? (part < 1.f ? part : 1.f) : 0.f; // (not a number: none)
    return std::floor(p * static_cast<float>(kLenses * kLensSteps) + 0.5f) / static_cast<float>(kLensSteps);
}

float SidePanel::lensLight(float lit, int i) {
    const float l = lit - static_cast<float>(i);
    return l <= 0.f ? 0.f : (l >= 1.f ? 1.f : l);
}

float SidePanel::meterLit(int track) const { return lensesLit((shownDb_[track] - kMeterFloorDb) / -kMeterFloorDb); }

SidePanel::CellParts SidePanel::cellParts(const SDL_Rect& c) {
    CellParts p;
    p.tapeX = c.x + 3.f, p.tapeY = c.y + 4.f, p.tapeW = c.w - 6.f, p.tapeH = 12.f;
    p.slotX = c.x + 8.f, p.slotW = c.w - 16.f, p.slotY = c.y + 27.f;
    p.capW = 7.f, p.capH = 13.f;
    p.lensR = 1.6f, p.lensGap = (c.w - 12.f) / static_cast<float>(kLenses), p.lensY = c.y + 41.f;
    return p;
}

void SidePanel::readouts(const Session& session, int w, int h, std::vector<float>& out) const {
    const Project& project = session.project;
    out.clear();
    (void)w, (void)h;
    for (int t = 0; t < project.trackCount(); ++t) out.push_back(meterLit(t)); // the lenses as drawn
    // (The scope's line is the screen's own SIGNAL samples, already compared: Readouts::scope.)
}

float SidePanel::levelShown(const Session& session, int track) const {
    if (track >= 0 && track < kNumTracks && level_[track].started()) return level_[track].at();
    return mixLaneOfDb(static_cast<float>(session.mixDb(track))); // (not updated yet: where it stands)
}

void SidePanel::motionReadouts(const App& app, int w, int h, std::vector<float>& out) const {
    out.clear();
    if (app.openLane()) return;
    const Session& session = app.session();
    (void)w, (void)h;
    for (int t = 0; t < session.project.trackCount(); ++t) {
        out.push_back(levelShown(session, t)); // the cap's place along its slot, as drawn
        out.push_back(lift_[t].at());          // ...and its lift
    }
}

namespace {
// A heading's word: where it sits in its row.
float wordY(const SDL_Rect& at, const Font& f) { return at.y + (at.h - f.capHeight()) / 2.f - 2.f; }

// Colours made from the theme's names, never numbers of their own.
SDL_Color mixed(SDL_Color a, SDL_Color b, float t) {
    const auto m = [t](Uint8 x, Uint8 y) { return static_cast<Uint8>(std::lround(x + (y - x) * t)); };
    return {m(a.r, b.r), m(a.g, b.g), m(a.b, b.b), 255};
}
SDL_Color withAlpha(SDL_Color c, float a) {
    c.a = static_cast<Uint8>(std::lround(255.f * (a < 0.f ? 0.f : (a > 1.f ? 1.f : a))));
    return c;
}
int sum(SDL_Color c) { return c.r + c.g + c.b; }
SDL_Color darkest() { return sum(kBg) < sum(kText) ? kBg : kText; }   // shading goes toward it (faceplate.cpp's rule)
SDL_Color lightest() { return sum(kBg) < sum(kText) ? kText : kBg; }
SDL_Color glassOf(SDL_Color c) { return mixed(c, darkest(), 0.68f); } // an unlit lens: dark glass in its colour
SDL_Color windowGlass() { return mixed(kBg, darkest(), lightTheme() ? 0.1f : 0.35f); }       // a readout's window: kText reads on it in every theme

// A lens: dark glass unlit; lit, a bright lens and a glow that screens (plain alpha), never adds.
void lens(SDL_Renderer* r, float cx, float cy, float radius, SDL_Color c, float light) {
    if (light > 0.f) smooth::glow(r, cx, cy, radius * 2.6f, c, 0.4f * light);
    smooth::disc(r, cx, cy, radius, light >= 1.f ? c : mixed(glassOf(c), c, light));
    if (light > 0.f) smooth::disc(r, cx - radius * 0.3f, cy - radius * 0.3f, radius * 0.4f, withAlpha(lightest(), 0.55f * light)); // its catch-light
}

// A window cut into the panel for words that change: recessed glass, a brass rim, the words right-aligned in it.
void readoutWindow(SDL_Renderer* r, const Fonts& fonts, float x, float y, float w, float h, const char* words, SDL_Color colour) {
    smooth::roundRect(r, x, y, w, h, 2.f, mixed(kBrass, darkest(), 0.35f));
    smooth::roundRect(r, x + 0.8f, y + 0.8f, w - 1.6f, h - 1.6f, 1.5f, windowGlass());
    smooth::roundRect(r, x + 0.8f, y + 0.8f, w - 1.6f, 1.2f, 0.6f, withAlpha(darkest(), 0.5f)); // the recess's shadow under its top
    if (!words || !*words) return;
    const float room = w - 8.f;
    const Font& f = fonts.within(&Fonts::small, words, room);
    const std::string shown = cutToRoom(words, f, room);
    f.drawRight(r, x + w - 4.f, y + (h - f.capHeight()) / 2.f, shown.c_str(), colour);
}
} // namespace

SDL_Color SidePanel::legendColour() {
    return {static_cast<Uint8>(kText.r + (kBrass.r - kText.r) / 4), static_cast<Uint8>(kText.g + (kBrass.g - kText.g) / 4),
            static_cast<Uint8>(kText.b + (kBrass.b - kText.b) / 4), 255};
}

int SidePanel::legendKey(const App& app, int w, int h) {
    if (app.openLane()) return -1;
    return layout(w, h, app.session().project.trackCount()).faderRows;
}

void SidePanel::drawLegends(SDL_Renderer* r, const Fonts& fonts, const App& app, int w, int h) {
    const Font& f = fonts.small;
    const SDL_Color printed = legendColour();
    const auto legend = [&](const SDL_Rect& at, const char* word) {
        f.draw(r, at.x, wordY(at, f), word, printed);
        fill(r, at.x, at.y + at.h - 3, at.w, 1, kLine);
    };
    if (app.openLane()) {
        legend(laneLayout(w, h).head, "LANE");
        return;
    }
    const Layout l = layout(w, h, app.session().project.trackCount());
    legend(l.levelsHead, "LEVELS");
    legend(l.scopeHead, "SCOPE");
    legend(l.songHead, "SONG");
}

// One track's level cell, dressed: a plate with a light pipe round it (lit in the cursor's colour on the track up,
// brass while a finger holds it), the name on label tape, the fader's slot and its cap (lifted while held, its shadow
// grown), the 0 DB mark printed over the slot, and the meter's lenses.
void SidePanel::drawCell(SDL_Renderer* r, const Fonts& fonts, const App& app, int t, const SDL_Rect& c) const {
    const Session& session = app.session();
    const Project& project = session.project;
    const int up = project.track >= 0 && project.track < project.trackCount() ? project.track : 0;
    const bool here = t == up, muted = project.tracks[t].muted, held = t == fader_.id();
    const float x = static_cast<float>(c.x), y = static_cast<float>(c.y), w = static_cast<float>(c.w), h = static_cast<float>(c.h);
    // The plate, and its edge: a light pipe on the track up (and a held one), a plain edge on the rest.
    const SDL_Color pipe = held ? kBrass : kTeal;
    if (here || held) {
        smooth::roundFrame(r, x - 2.f, y - 2.f, w + 4.f, h + 4.f, 5.f, 1.2f, withAlpha(pipe, 0.18f)); // its light, spilling
        smooth::roundFrame(r, x - 1.f, y - 1.f, w + 2.f, h + 2.f, 4.f, 1.f, withAlpha(pipe, 0.4f));
    }
    smooth::roundRect(r, x, y, w, h, 3.f, here || held ? kPanel2 : kPanel);
    smooth::roundFrame(r, x, y, w, h, 3.f, here || held ? 1.2f : 0.8f, here || held ? pipe : kLine);
    const CellParts p = cellParts(c);
    // The name, on label tape: the player's own, or the instrument's, or (narrow) SONG's short one.
    char name[48];
    trackName(project, t, name, sizeof name);
    const InstrumentInfo* info = instrument(project.tracks[t].kind);
    const float room = p.tapeW - 4.f;
    if (!project.tracks[t].name[0] && info && fonts.fixed().small.width(name) > room) std::snprintf(name, sizeof name, "%d %s", t + 1, info->shortName);
    const SDL_Color tape = mixed(lightest(), kBrass, 0.18f);
    smooth::roundRect(r, p.tapeX + 0.6f, p.tapeY + 0.8f, p.tapeW, p.tapeH, 1.2f, withAlpha(darkest(), 0.35f)); // its shadow
    smooth::roundRect(r, p.tapeX, p.tapeY, p.tapeW, p.tapeH, 1.2f, muted ? mixed(tape, kPanel, 0.4f) : tape);
    const Font& f = fonts.fixed().small; // (a tight row: the tape is the same height at every TEXT SIZE)
    const std::string shown = cutToRoom(name, f, room);
    f.draw(r, p.tapeX + 2.f, p.tapeY + (p.tapeH - f.capHeight()) / 2.f, shown.c_str(), muted ? mixed(darkest(), tape, 0.3f) : darkest());
    // The slot, the 0 DB mark over it, the level lit along it, and the cap.
    const float slotH = 3.f;
    smooth::roundRect(r, p.slotX - 1.f, p.slotY - slotH / 2.f - 0.6f, p.slotW + 2.f, slotH + 1.2f, 2.f, withAlpha(lightest(), 0.12f)); // its lit lower lip
    smooth::roundRect(r, p.slotX - 1.f, p.slotY - slotH / 2.f, p.slotW + 2.f, slotH, 1.5f, mixed(darkest(), kPanel, 0.15f));
    const float usual = p.slotX + mixLaneOfDb(0.f) * p.slotW;
    smooth::stroke(r, usual, p.slotY - 6.5f, usual, p.slotY - 3.f, 0.8f, legendColour());
    const float level = levelShown(session, t); // (its motor's place: it travels when a button moves it)
    const float capX = p.slotX + level * p.slotW;
    const SDL_Color lit = held ? kBrass : here ? kTeal : muted ? kDim : kText;
    if (capX - p.slotX > 0.5f) smooth::roundRect(r, p.slotX, p.slotY - 0.5f, capX - p.slotX, 1.f, 0.5f, withAlpha(lit, 0.85f));
    const float lift = lift_[t].at();
    const float sx = capX - p.capW / 2.f, sy = p.slotY - p.capH / 2.f;
    smooth::roundRect(r, sx + 0.8f + 1.2f * lift, sy + 1.f + 1.6f * lift, p.capW + lift, p.capH + lift, 1.8f, withAlpha(darkest(), 0.45f - 0.12f * lift)); // its shadow
    const float lx = sx - 0.5f * lift, ly = sy - 0.8f * lift; // lifted: toward the light, up and left
    smooth::roundRect(r, lx, ly, p.capW, p.capH, 1.8f, mixed(darkest(), kPanel2, 0.35f));     // bakelite
    smooth::roundRect(r, lx + 0.8f, ly + 0.8f, p.capW - 1.6f, 1.6f, 0.8f, withAlpha(lightest(), 0.16f)); // its top catching the light
    smooth::stroke(r, lx + p.capW / 2.f, ly + 2.f, lx + p.capW / 2.f, ly + p.capH - 2.f, 1.2f, held ? mixed(kBrass, lightest(), 0.35f) : kBrass); // the brass line
    // The meter: a lens a step, brass, the last `stop`.
    const float litLenses = meterLit(t);
    for (int i = 0; i < kLenses; ++i) {
        const float cx = x + 6.f + p.lensGap * (static_cast<float>(i) + 0.5f);
        lens(r, cx, p.lensY, p.lensR, i == kLenses - 1 ? kStop : (muted ? kDim : kBrass), lensLight(litLenses, i));
    }
}

// The scope's window: a brass rim, dark glass with a faint graticule, the trace with a phosphor's glow.
void SidePanel::drawScope(SDL_Renderer* r, const SDL_Rect& s, const float* samples, int count) const {
    const float x = static_cast<float>(s.x), y = static_cast<float>(s.y), w = static_cast<float>(s.w), h = static_cast<float>(s.h);
    smooth::roundRect(r, x + 1.f, y + 1.4f, w, h, 4.f, withAlpha(darkest(), 0.4f)); // its shadow
    smooth::roundRect(r, x, y, w, h, 4.f, kBrass);
    smooth::roundFrame(r, x + 0.6f, y + 0.6f, w - 1.2f, h - 1.2f, 3.5f, 0.7f, withAlpha(lightest(), 0.3f)); // the rim's bevel
    const float gx = x + 2.f, gy = y + 2.f, gw = w - 4.f, gh = h - 4.f;
    smooth::roundRect(r, gx, gy, gw, gh, 2.5f, mixed(kBg, darkest(), lightTheme() ? 0.15f : 0.5f));
    smooth::roundRect(r, gx, gy, gw, 2.f, 1.f, withAlpha(darkest(), 0.45f)); // the recess's shadow under its top
    const SDL_Color grid = withAlpha(kLine, 0.55f);
    for (int k = 1; k < 8; ++k) smooth::stroke(r, gx + gw * k / 8.f, gy + 1.f, gx + gw * k / 8.f, gy + gh - 1.f, 0.45f, grid);
    for (int k = 1; k < 4; ++k) smooth::stroke(r, gx + 1.f, gy + gh * k / 4.f, gx + gw - 1.f, gy + gh * k / 4.f, k == 2 ? 0.7f : 0.45f, grid);
    std::vector<float> xy(static_cast<std::size_t>(count) * 2);
    const float half = (gh - 6.f) / 2.f, mid = gy + gh / 2.f;
    for (int i = 0; i < count; ++i) {
        xy[2 * i] = gx + 1.5f + (gw - 3.f) * static_cast<float>(i) / static_cast<float>(count - 1);
        xy[2 * i + 1] = mid - scopeBent(samples[i]) * half;
    }
    smooth::polyline(r, xy.data(), count, 3.4f, withAlpha(kTeal, 0.22f)); // the phosphor's glow
    smooth::polyline(r, xy.data(), count, 1.1f, kTeal);
}

void SidePanel::draw(SDL_Renderer* r, const Fonts& fonts, const App& app, int w, int h, bool printed) const {
    if (const AutoEditor* lane = app.openLane()) {
        drawLane(r, fonts, app, *lane, w, h, printed);
        return;
    }
    const Session& session = app.session();
    const Project& project = session.project;
    const int tracks = project.trackCount();
    const Layout l = layout(w, h, tracks);
    if (!printed) fill(r, 0, 0, w, h, kBg); // (on the faceplate: the leather shows)
    const int up = project.track >= 0 && project.track < tracks ? project.track : 0;
    char name[48];
    // A heading: its word printed (on the faceplate; drawn here without one), and a window for the words that change.
    const auto heading = [&](const SDL_Rect& at, const char* word, const char* right, SDL_Color rightColour) {
        const Font& f = fonts.small;
        if (!printed) {
            f.draw(r, at.x, wordY(at, f), word, kDim);
            fill(r, at.x, at.y + at.h - 3, at.w, 1, kLine);
        }
        const float wx = at.x + f.width(word) + 10.f;
        readoutWindow(r, fonts, wx, at.y + 1.f, at.x + at.w - wx, at.h - 6.f, right, rightColour);
    };

    // LEVELS: each track's mixer level (its fader) and what it sounds now (the lenses under it).
    const int dragTrack = fader_.id();
    const int said = dragTrack >= 0 && dragTrack < tracks ? dragTrack : up; // a finger's track, or the track up
    trackName(project, said, name, sizeof name);
    char upWords[64];
    std::snprintf(upWords, sizeof upWords, "%s  %+d DB", name, session.mixDb(said));
    if (session.mixDb(said) == 0) std::snprintf(upWords, sizeof upWords, "%s  0 DB", name);
    heading(l.levelsHead, "LEVELS", upWords, said == dragTrack ? kBrass : kText);
    for (int t = 0; t < tracks; ++t) drawCell(r, fonts, app, t, l.fader[t]);

    // SCOPE: the track up's newest sound, as SIGNAL's line (the same samples, bent the same way).
    trackName(project, up, name, sizeof name);
    heading(l.scopeHead, "SCOPE", name, kText);
    float samples[kScopeSamples];
    session.engine.readScope(samples, kScopeSamples);
    drawScope(r, l.scope, samples + (kScopeSamples - kScopePoints), kScopePoints);

    // SONG: scenes down, tracks across, as SONG draws them, each cell a lens: one with something in it lit warm, the
    // cell playing purple (and glowing), the scene playing ringed in purple, the scene and track up ringed in the
    // cursor's colour.
    const int scenes = project.sceneCount();
    const int playing = project.playing ? project.playScene : -1;
    char sceneWords[32];
    std::snprintf(sceneWords, sizeof sceneWords, "SCENE %d OF %d", project.scene + 1, scenes > project.scene + 1 ? scenes : project.scene + 1);
    heading(l.songHead, "SONG", sceneWords, kText);
    const int first = firstScene(project.scene, playing, scenes, l.sceneRows);
    for (int row = 0; row < l.sceneRows; ++row) {
        const int scene = first + row;
        if (scene >= kMaxScenes || (scene >= scenes && scene > project.scene)) break; // past the song's end: nothing
        const int y = l.song.y + row * l.cellH;
        char number[8];
        std::snprintf(number, sizeof number, "%d", scene + 1);
        const Font& nf = fonts.fixed().small;
        if (nf.capHeight() <= l.cellH - 2) nf.drawRight(r, l.song.x - 4.f, y + (l.cellH - 1 - nf.capHeight()) / 2.f, number,
                                                         scene == playing ? kPurple : scene == project.scene ? kTeal : kDim);
        for (int t = 0; t < tracks; ++t) {
            const float x = static_cast<float>(l.song.x + t * l.cellW);
            const bool full = !project.tracks[t].sceneEmpty(scene);
            const bool on = scene == playing && full;
            const SDL_Color inside = on ? kPurple : full ? (project.tracks[t].muted ? kPanel2 : mixed(kLine, kBrass, 0.2f)) : glassOf(kPanel);
            const float lw = static_cast<float>(l.cellW) - 1.f, lh = static_cast<float>(l.cellH) - 1.f;
            if (on) smooth::glow(r, x + lw / 2.f, y + lh / 2.f, lw * 0.75f, kPurple, 0.35f);
            smooth::roundRect(r, x, static_cast<float>(y), lw, lh, 2.f, inside);
            smooth::roundRect(r, x + 1.f, y + 1.f, lw - 2.f, lh * 0.35f, 1.5f, withAlpha(lightest(), on ? 0.28f : full ? 0.12f : 0.05f)); // the lens's sheen
        }
        if (scene == playing) smooth::roundFrame(r, l.song.x - 1.5f, y - 1.5f, tracks * l.cellW + 2.f, l.cellH + 2.f, 3.f, 1.f, kPurple);
    }
    if (project.scene >= first && project.scene < first + l.sceneRows)
        smooth::roundFrame(r, l.song.x + up * l.cellW - 1.5f, l.song.y + (project.scene - first) * l.cellH - 1.5f, l.cellW + 2.f, l.cellH + 2.f, 3.f, 1.6f, kTeal);
}

void clearCanvas(SDL_Renderer* r, const CanvasFrame& frame) {
    // The whole canvas in the theme's background (beside the island and round the corners: the phone's
    // own black edge is outside it). In real pixels: nothing of the screen's numbers.
    scaled::gPlace = scaled::Place();
    SDL_SetRenderDrawColor(r, kBg.r, kBg.g, kBg.b, 255);
    SDL_Rect all = {0, 0, frame.canvasW, frame.canvasH};
    SDL_RenderFillRect(r, &all);
}

void drawPanelPart(SDL_Renderer* r, const Fonts& fonts, const App& app, const CanvasFrame& frame, const SidePanel& panel, bool printed) {
    if (!frame.panel) return;
    scaled::gPlace = frame.panelPlace();
    panel.draw(r, fonts, app, frame.panelW, frame.panelH, printed);
}

} // namespace apotheca
