#pragma once
// THE LOADING MARK (owner, 2026-12-04: "something to indicate that a song is loading ... something that is
// semi-universal to indicate loading"; docs/dev/screens.md, "The loading mark"). One mark wherever the player waits:
// the word LOADING (and what, where it helps), and under it a bar: filled as far as the load has got where that is
// known (files read of files to read), else a piece of it running along it. Drawn by `ui::loadingMark` (ui.hpp).
//
// What a wait is, kept apart from the drawing so the Session can say it (no SDL drawing here).

#include <SDL.h>

namespace apotheca {

struct Loading {
    const char* what = "";   // what is loading, upper case ("SONG"): "LOADING SONG"; "" for LOADING alone
    int done = 0, total = 0; // how far, where known: the bar fills done / total. Under 2: not known, a piece runs
    Uint32 since = 0;        // when the wait began, on the App's clock (0: no wait)
    bool waiting() const { return since != 0; }
};

// A wait in the background is shown only once it has gone on this long, so a fast load never flickers (a frame
// of LOADING and then the sound). A load that holds the screen's thread cannot wait for it: no frame can be drawn
// while it runs, so it is shown at once, and only where it is guessed long enough to be seen (Session::markWorth).
constexpr Uint32 kLoadingAfterMs = 250;
inline bool loadingDue(const Loading& l, Uint32 nowMs) { return l.since != 0 && nowMs >= l.since && nowMs - l.since >= kLoadingAfterMs; }

// The running piece: a fifth of the bar, across and back in kLoadingSweepMs (whole pixels: it moves by itself, so
// whatever shows it stirs the redraw, kStirLoading).
constexpr Uint32 kLoadingSweepMs = 1400;
constexpr int kLoadingPieceParts = 5;

} // namespace apotheca
