#pragma once
// The bar count's flash (owner, 2026-12-05: "can we make the background of the total bar number flash when it is
// changed? there is no other reference to that change"). The drum grid and the roll watch the cell they show; when
// its count of bars changes (L1 + a direction, the BARS stop, undo, anything), the box behind the top bar's bar words
// lights brass and fades. Moving to another track or scene is not a change: nothing flashes.
#include <SDL.h>

class BarFlash {
public:
    static constexpr Uint32 kFullMs = 150; // held full, then
    static constexpr Uint32 kFadeMs = 550; // faded to nothing
    static constexpr Uint32 kAwayMs = 250; // frames further apart than this: the screen was not up

    // Once a frame, from the screen's update: the cell shown and its count of bars now.
    void watch(int track, int scene, int bars, Uint32 nowMs) {
        // (A gap in the frames: the screen was away, and a count changed elsewhere, on SONG, is not flashed on arrival.)
        const bool here = bars_ >= 0 && nowMs - nowMs_ <= kAwayMs;
        if (here && track == track_ && scene == scene_ && bars != bars_) startMs_ = nowMs, on_ = true;
        if (!here) on_ = false;
        track_ = track, scene_ = scene, bars_ = bars, nowMs_ = nowMs;
        if (on_ && nowMs - startMs_ >= kFullMs + kFadeMs) on_ = false;
    }
    // 1 to 0: how strong the flash is as of the last watch (0: none).
    float strength() const {
        if (!on_) return 0.f;
        const Uint32 since = nowMs_ - startMs_;
        if (since < kFullMs) return 1.f;
        return 1.f - static_cast<float>(since - kFullMs) / static_cast<float>(kFadeMs);
    }
    bool on() const { return on_; } // still to be drawn: the screen's stirring (redraw.hpp)

private:
    int track_ = -1, scene_ = -1, bars_ = -1;
    Uint32 startMs_ = 0, nowMs_ = 0;
    bool on_ = false;
};
