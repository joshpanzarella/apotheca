#pragma once
// LOCK mode's shared half (both grids): which automation lanes a track can lock, what they are
// called, where their knobs are, and the list the knob is picked from. Lanes 0..21, the MOD
// targets but never the mixer's LEVEL / PAN (32, 33: aimed from the MOD tab, not automated).

#include <cstdio>
#include <cstring>

#include <SDL.h>

#include "input.hpp"
#include "mods.hpp"
#include "text.hpp"
#include "ui.hpp"

namespace apotheca {

constexpr int kLockLanes = kModTargetLanes; // 0..21: macros, three effects' settings, two sends
constexpr int kLockPickNone = -1, kLockPickCancel = -2;

// The lanes that fit this track, in order. Returns how many (a send always fits).
inline int lockLanes(const TrackData& track, int* out) {
    int count = 0;
    for (int lane = 0; lane < kLockLanes; ++lane)
        if (modTargetFits(track, lane)) out[count++] = lane;
    return count;
}
inline int lockFirstLane(const TrackData& track) {
    int lanes[kLockLanes];
    return lockLanes(track, lanes) > 0 ? lanes[0] : -1;
}
// What the lane is called ("TONE", "CUTOFF, FX 1", "ECHO SEND"). Always set.
inline void lockName(const TrackData& track, int lane, char* out, int size) {
    const std::size_t n = size > 0 ? static_cast<std::size_t>(size) - 1 : 0;
    if (modTargetIsMacro(lane)) {
        const SynthSpec* spec = specFor(track.kind);
        std::snprintf(out, n + 1, "%s", spec ? spec->macroNames[lane - kModFirstMacro] : "MACRO");
    } else if (modTargetIsEffect(lane)) {
        const int kind = track.effects[modTargetSlot(lane)].kind;
        const char* name = kind > 0 && kind < static_cast<int>(kEffectKinds) ? effectInfo(static_cast<EffectKind>(kind)).paramNames[modTargetSetting(lane)] : "?";
        std::snprintf(out, n + 1, "%s, FX %d", name, modTargetSlot(lane) + 1);
    } else if (modTargetIsSend(lane)) {
        std::snprintf(out, n + 1, "%s SEND", lane == kModFirstSend ? "ECHO" : "SPACE");
    } else {
        std::snprintf(out, n + 1, "%s", "?");
    }
}
// Where the lane's knob is (0..1): a first lock starts from here, then turns.
inline float lockKnob(const TrackData& track, int lane) {
    float at = 0.5f;
    if (modTargetIsMacro(lane)) at = track.macro[lane - kModFirstMacro];
    else if (modTargetIsEffect(lane)) at = track.effects[modTargetSlot(lane)].param[modTargetSetting(lane)];
    else if (modTargetIsSend(lane)) at = track.send[lane - kModFirstSend];
    return at < 0.f ? 0.f : (at > 1.f ? 1.f : at);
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

    void toggle(const TrackData& track, int lane) {
        if (open) {
            open = false;
            return;
        }
        int lanes[kLockLanes];
        const int count = lockLanes(track, lanes);
        cursor = 0;
        for (int i = 0; i < count; ++i)
            if (lanes[i] == lane) cursor = i;
        first = cursor - kRows / 2 < 0 ? 0 : cursor - kRows / 2;
        if (first + kRows > count && count > kRows) first = count - kRows;
        open = true;
    }
    // A button down while open. The picked lane, kLockPickCancel, or kLockPickNone.
    int press(Button b, const TrackData& track) {
        int lanes[kLockLanes];
        const int count = lockLanes(track, lanes);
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
    void draw(SDL_Renderer* r, const Fonts& fonts, const TrackData& track) const {
        if (!open) return;
        using namespace ui;
        int lanes[kLockLanes];
        const int count = lockLanes(track, lanes);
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
            lockName(track, lanes[i], text, sizeof text);
            fonts.medium.draw(r, static_cast<float>(x) + 10.f, static_cast<float>(ry) + 2.f, text, i == cursor ? kBrass : kText);
        }
    }
};

} // namespace apotheca
