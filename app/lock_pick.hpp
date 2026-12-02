#pragma once
// LOCK mode's shared half (both grids): which automation lanes a track can lock, what they are
// called, where their knobs are, and the list the knob is picked from. A PICK is a number: below
// kLockScenePicks it is a lane of the track (0..21, the MOD targets; then LEVEL and PAN, 24 and 25:
// auto-reach), from kLockScenePicks on one of the scene's lanes (the master's settings, its LEVEL
// and PAN, ECHO's and SPACE's: kSceneLanes), locked on the scene's step under the cursor.

#include <cstdio>
#include <cstring>

#include <SDL.h>

#include "auto_lane.hpp"
#include "input.hpp"
#include "mods.hpp"
#include "text.hpp"
#include "ui.hpp"

namespace apotheca {

constexpr int kLockScenePicks = 100; // a pick from here on is the scene's lane (pick - kLockScenePicks)
constexpr int kLockLanes = kModTargetLanes + 2 + kSceneLanes; // the most a list holds
constexpr int kLockPickNone = -1, kLockPickCancel = -2;

// Where a pick lives (auto_lane.hpp): the track's lane, or the scene's.
inline AutoLane lockAddress(int track, int pick) { return pick >= kLockScenePicks ? sceneLane(pick - kLockScenePicks) : trackLane(track, pick); }
// Does it fit: the track's macros, effects' settings and sends as a MOD may be aimed (no choice), its LEVEL and PAN;
// the scene's lanes whose effect is there (no choice), and the master's LEVEL and PAN.
inline bool lockFits(const Project& song, int track, int pick) {
    if (pick < 0 || track < 0 || track >= kNumTracks) return false;
    if (pick < kModTargetLanes) return modTargetFits(song.tracks[track], pick);
    if (pick == kAutoLevelLane || pick == kAutoPanLane) return song.tracks[track].kind != TrackKind::None;
    if (pick >= kLockScenePicks && pick < kLockScenePicks + kSceneLanes) return song.tracks[track].kind != TrackKind::None && laneFits(song, lockAddress(track, pick), false);
    return false;
}
// The picks that fit this track, in order: its own, then the scene's. Returns how many (a send always fits).
inline int lockLanes(const Project& song, int track, int* out) {
    int count = 0;
    for (int pick = 0; pick < kModTargetLanes; ++pick)
        if (lockFits(song, track, pick)) out[count++] = pick;
    for (const int pick : {kAutoLevelLane, kAutoPanLane})
        if (lockFits(song, track, pick)) out[count++] = pick;
    for (int lane = 0; lane < kSceneLanes; ++lane)
        if (lockFits(song, track, kLockScenePicks + lane)) out[count++] = kLockScenePicks + lane;
    return count;
}
inline int lockFirstLane(const Project& song, int track) {
    int lanes[kLockLanes];
    return lockLanes(song, track, lanes) > 0 ? lanes[0] : -1;
}
// What the pick is called ("TONE", "CUTOFF, FX 1", "ECHO SEND", "LEVEL", "GLUE, MASTER 2"). Always set.
inline void lockName(const Project& song, int track, int pick, char* out, int size) { laneName(song, lockAddress(track, pick), out, size); }
// Where its knob is (0..1): a first lock starts from here, then turns.
inline float lockKnob(const Project& song, int track, int pick) { return laneKnob(song, lockAddress(track, pick)); }
// The step a lock on the grid's cursor lands on: the cell's bar * 16 + step for the track's lanes; for the scene's,
// the scene's bar that cell bar stands in (its FILL: the scene's last bar) * 16 + step.
inline int lockIndex(const Project& song, int track, int pick, int scene, int bar, int step) {
    return (pick >= kLockScenePicks ? song.sceneBarOf(track, scene, bar) : bar) * kSteps + step;
}

// The list the knob is picked from: up / down move, A picks, B goes back. One shape on both
// grids (ten rows shown, the rest scrolled to).
struct LockPick {
    bool open = false;
    int cursor = 0, first = 0;
    static constexpr int kRows = 10, kRowH = 20, kBoxW = 280;
    static int rowsShown(int count) { return count < kRows ? count : kRows; }
    static int boxH(int count) { return 30 + rowsShown(count) * kRowH; }
    static int boxX() { return (ui::kScreenW - kBoxW) / 2; }
    static int boxY(int count) { return (ui::kScreenH - boxH(count)) / 2; }

    void toggle(const Project& song, int track, int lane) {
        if (open) {
            open = false;
            return;
        }
        int lanes[kLockLanes];
        const int count = lockLanes(song, track, lanes);
        cursor = 0;
        for (int i = 0; i < count; ++i)
            if (lanes[i] == lane) cursor = i;
        first = cursor - kRows / 2 < 0 ? 0 : cursor - kRows / 2;
        if (first + kRows > count && count > kRows) first = count - kRows;
        open = true;
    }
    // A button down while open. The picked lane, kLockPickCancel, or kLockPickNone.
    int press(Button b, const Project& song, int track) {
        int lanes[kLockLanes];
        const int count = lockLanes(song, track, lanes);
        if (count <= 0) {
            open = false;
            return kLockPickCancel;
        }
        if (cursor >= count) cursor = count - 1;
        if (b == Button::Up || b == Button::Down) {
            const int to = cursor + (b == Button::Down ? 1 : -1);
            if (to < 0 || to >= count) return kLockPickNone;
            cursor = to;
            if (cursor < first) first = cursor;
            if (cursor >= first + kRows) first = cursor - kRows + 1;
            return kLockPickNone;
        }
        if (b == Button::A) {
            open = false;
            return lanes[cursor];
        }
        if (b == Button::B || b == Button::Y) {
            open = false;
            return kLockPickCancel;
        }
        return kLockPickNone;
    }
    void draw(SDL_Renderer* r, const Fonts& fonts, const Project& song, int track) const {
        if (!open) return;
        using namespace ui;
        int lanes[kLockLanes];
        const int count = lockLanes(song, track, lanes);
        const int x = boxX(), y = boxY(count);
        box(r, x, y, kBoxW, boxH(count), kPanel, kLine);
        outline(r, x, y, kBoxW, boxH(count), kBrass, 2);
        char text[64];
        std::snprintf(text, sizeof text, "LOCK %d OF %d", cursor + 1, count);
        fonts.small.draw(r, static_cast<float>(x) + 10.f, static_cast<float>(y) + 8.f, text, kDim);
        const int last = first + kRows < count ? first + kRows : count;
        for (int i = first; i < last; ++i) {
            const int ry = y + 30 + (i - first) * kRowH;
            if (i == cursor) fill(r, x + 4, ry, kBoxW - 8, kRowH, kPanel2);
            lockName(song, track, lanes[i], text, sizeof text);
            fonts.medium.draw(r, static_cast<float>(x) + 10.f, static_cast<float>(ry) + 2.f, text, i == cursor ? kBrass : kText);
        }
    }
};

} // namespace apotheca
