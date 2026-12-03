#include "side_panel.hpp"

#include <cmath>
#include <cstdio>

#include "app.hpp"
#include "auto_editor.hpp"
#include "draw_scale.hpp"
#include "instruments.hpp"
#include "session.hpp"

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
    }
}

int SidePanel::meterHeight(int track, int across) const {
    const float part = (shownDb_[track] - kMeterFloorDb) / -kMeterFloorDb;
    const float p = part < 0.f ? 0.f : (part > 1.f ? 1.f : part);
    return static_cast<int>(p * static_cast<float>(across));
}

namespace {
// A cell's level bar and meter, inside a cell `c`: where they are.
struct CellParts {
    int barX, barY, barW, barH, meterY, meterH;
};
CellParts cellParts(const SDL_Rect& c) {
    CellParts p;
    p.barX = c.x + 5, p.barW = c.w - 10, p.barH = 7;
    p.meterH = 3;
    p.meterY = c.y + c.h - 5 - p.meterH;
    p.barY = p.meterY - 2 - p.barH;
    return p;
}
} // namespace

void SidePanel::readouts(const Session& session, int w, int h, std::vector<float>& out) const {
    const Project& project = session.project;
    const Layout l = layout(w, h, project.trackCount());
    out.clear();
    for (int t = 0; t < project.trackCount(); ++t) out.push_back(static_cast<float>(meterHeight(t, cellParts(l.fader[t]).barW)));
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
    const Layout l = layout(w, h, session.project.trackCount());
    for (int t = 0; t < session.project.trackCount(); ++t)
        out.push_back(static_cast<float>(std::lround(levelShown(session, t) * static_cast<float>(cellParts(l.fader[t]).barW))));
}

namespace {
// A heading's word: where it sits in its row.
float wordY(const SDL_Rect& at, const Font& f) { return at.y + (at.h - f.capHeight()) / 2.f - 2.f; }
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
    const auto heading = [&](const SDL_Rect& at, const char* word, const char* right, SDL_Color rightColour) {
        const Font& f = fonts.small;
        const float ty = wordY(at, f);
        if (!printed) f.draw(r, at.x, ty, word, kDim); // (on the faceplate the word and its rule are printed)
        if (right && *right) {
            const float room = at.w - f.width(word) - 12.f;
            const Font& rf = fonts.within(&Fonts::small, right, room);
            const std::string shown = cutToRoom(right, rf, room);
            rf.drawRight(r, at.x + at.w, ty, shown.c_str(), rightColour);
        }
        if (!printed) fill(r, at.x, at.y + at.h - 3, at.w, 1, kLine);
    };

    // LEVELS: each track's mixer level (its bar) and what it sounds now (the brass meter under it).
    const int dragTrack = fader_.id();
    const int said = dragTrack >= 0 && dragTrack < tracks ? dragTrack : up; // a finger's track, or the track up
    trackName(project, said, name, sizeof name);
    char upWords[64];
    std::snprintf(upWords, sizeof upWords, "%s  %+d DB", name, session.mixDb(said));
    if (session.mixDb(said) == 0) std::snprintf(upWords, sizeof upWords, "%s  0 DB", name);
    heading(l.levelsHead, "LEVELS", upWords, said == dragTrack ? kBrass : kText);
    for (int t = 0; t < tracks; ++t) {
        const SDL_Rect& c = l.fader[t];
        const bool here = t == up;
        const bool muted = project.tracks[t].muted;
        const bool held = t == dragTrack; // a finger on it: brass, as a held cursor
        box(r, c.x, c.y, c.w, c.h, here || held ? kPanel2 : kPanel, held ? kBrass : here ? kTeal : kLine);
        if (held) outline(r, c.x - 1, c.y - 1, c.w + 2, c.h + 2, kBrass);
        // Its number and name: the player's own, or the instrument's, or (narrow) SONG's short one.
        trackName(project, t, name, sizeof name);
        const InstrumentInfo* info = instrument(project.tracks[t].kind);
        if (!project.tracks[t].name[0] && info && fonts.small.width(name) > c.w - 10.f) std::snprintf(name, sizeof name, "%d %s", t + 1, info->shortName);
        const Font& f = fonts.within(&Fonts::small, name, c.w - 10.f);
        const std::string shown = cutToRoom(name, f, c.w - 10.f);
        f.draw(r, c.x + 5.f, c.y + 6.f, shown.c_str(), here ? kTeal : muted ? faded(kDim, 150) : kText);
        const CellParts p = cellParts(c);
        fill(r, p.barX, p.barY, p.barW, p.barH, kLine);
        const float level = levelShown(session, t); // (its motor's place: it travels when a button moves it)
        const int lit = static_cast<int>(std::lround(level * p.barW));
        if (lit > 0) fill(r, p.barX, p.barY, lit, p.barH, held ? kBrass : here ? kTeal : muted ? kDim : kText);
        const int usual = static_cast<int>(std::lround(mixLaneOfDb(0.f) * p.barW)); // 0 DB: a dim mark
        fill(r, p.barX + usual, p.barY - 2, 1, p.barH + 4, kDim);
        fill(r, p.barX, p.meterY, p.barW, p.meterH, kPanel2);
        const int sounding = meterHeight(t, p.barW);
        if (sounding > 0) fill(r, p.barX, p.meterY, sounding, p.meterH, muted ? kDim : kBrass);
    }

    // SCOPE: the track up's newest sound, as SIGNAL's line (the same samples, bent the same way).
    trackName(project, up, name, sizeof name);
    heading(l.scopeHead, "SCOPE", name, kText);
    const SDL_Rect& s = l.scope;
    box(r, s.x, s.y, s.w, s.h, kPanel, kLine);
    fill(r, s.x + 2, s.y + s.h / 2, s.w - 4, 1, kLine);
    float samples[kScopeSamples];
    session.engine.readScope(samples, kScopeSamples);
    SDL_SetRenderDrawColor(r, kTeal.r, kTeal.g, kTeal.b, 255);
    const float half = (s.h - 8) / 2.f;
    int lastX = s.x + 2, lastY = s.y + s.h / 2;
    for (int i = 0; i < kScopePoints; ++i) {
        const float sample = samples[kScopeSamples - kScopePoints + i];
        const int px = s.x + 2 + (s.w - 5) * i / (kScopePoints - 1);
        const int py = s.y + s.h / 2 - static_cast<int>(std::round(scopeBent(sample) * half));
        if (i > 0) scaled::line(r, lastX, lastY, px, py);
        lastX = px, lastY = py;
    }

    // SONG: scenes down, tracks across, as SONG draws them; a cell with something in it lit, the scene
    // and track up outlined in the cursor's colour, the cell playing in purple.
    const int scenes = project.sceneCount();
    const int playing = project.playing ? project.playScene : -1;
    char sceneWords[32];
    std::snprintf(sceneWords, sizeof sceneWords, "SCENE %d OF %d", project.scene + 1, scenes > project.scene + 1 ? scenes : project.scene + 1);
    heading(l.songHead, "SONG", sceneWords, kDim);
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
            const int x = l.song.x + t * l.cellW;
            const bool full = !project.tracks[t].sceneEmpty(scene);
            const SDL_Color inside = scene == playing && full ? kPurple : full ? (project.tracks[t].muted ? kPanel2 : kLine) : kPanel;
            fill(r, x, y, l.cellW - 1, l.cellH - 1, inside);
        }
        if (scene == playing) outline(r, l.song.x - 1, y - 1, tracks * l.cellW + 1, l.cellH + 1, kPurple);
    }
    if (project.scene >= first && project.scene < first + l.sceneRows)
        outline(r, l.song.x + up * l.cellW - 1, l.song.y + (project.scene - first) * l.cellH - 1, l.cellW + 1, l.cellH + 1, kTeal, 2);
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
