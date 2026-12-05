#pragma once
// Recording QUANTIZE (owner, 2026-12-04: "quantize on by default, the player can change how strict it is, and turn it
// off"): how far a live press (the PADS tab, X on the roll and the grid, a USB keyboard) is pulled onto its step. One
// setting for the whole handheld (settings.txt, `quantize`), on the SET page's PLAYING rows: OFF, 25%, 50%, 75% or
// 100%, the usual 100%.
//
// A press always lands on its NEAREST step (Session::pressLands: as at 100%, so the step a press is written on never
// changes with the setting). Below 100% it also keeps part of how far it was from that step, as the note's or the
// hit's NUDGE (-0.5..0.5 of a step): nudge = (place - step) * (1 - Q) (docs/plans/big-features-plan.md, D step 5).
// No SDL here: tests/countin_test.cpp checks the sums alone too.

#include "late_blocks.hpp"

namespace apotheca {

constexpr int kQuantizeStep = 25;     // the setting's steps: OFF (0), 25, 50, 75, 100
constexpr int kQuantizeAsBuilt = 100; // the usual: every press onto its step, as recording was before the setting

// A press is heard LATE: the engine's place, read at the press, is ahead of the sound the player heard by the sound
// card's buffer. Below 100% one block (late_blocks.hpp's kCardBlockFrames, 384 frames at 48 kHz: 8 ms) is taken back
// off the press's place before its nudge is worked out (never before its step is chosen, so 100% is as it was).
// One block, not the card's two: the card is between a block and two full when a press is read.
// NOT MEASURED ON THE HANDHELD: a guess from the buffer's size. The buttons and the USB keyboard are also read once
// a pass (about 16 ms), which this does not take back (that delay varies, press to press).
constexpr double kPressLateSeconds = static_cast<double>(kCardBlockFrames) / 48000.0;

// The nudge a press keeps. `from`: where it was pressed, in steps from the step it lands on (-0.5..0.5: below 0
// early, before it); `percent`: QUANTIZE; `lateSteps`: kPressLateSeconds in steps at the tempo playing.
inline float pressNudge(float from, int percent, float lateSteps) {
    if (percent >= 100) return 0.f; // (a plain 0: (from - late) x 0 would be -0 for an early press)
    const float loose = static_cast<float>(100 - (percent < 0 ? 0 : percent)) / 100.f;
    const float nudge = (from - lateSteps) * loose;
    return nudge < -0.5f ? -0.5f : (nudge > 0.5f ? 0.5f : nudge);
}

// THE 1 IS LEANED TO (owner, 2026-12-05: "I might be a little too early and it is pushing it to the end of the bar,
// not the beginning. is there a way that we can make that prefer the 1"). A press goes to the NEXT step from halfway
// through the step playing; in a bar's LAST step (and a COUNT IN's last), the step before a 1, from a quarter of the
// way in. So a press may be up to three quarters of a step early and still land on the 1 (94 ms at 120 BPM), and the
// bar's last step still takes a press in its first quarter (one aimed at it, on time or a little late).
constexpr float kNextFrom = 0.5f, kNextFromBeforeTheOne = 0.25f;
inline bool pressGoesNext(float part, bool beforeTheOne) { return part >= (beforeTheOne ? kNextFromBeforeTheOne : kNextFrom); }

// kPressLateSeconds in steps (sixteenths) at `bpm`.
inline float lateStepsAt(float bpm) { return static_cast<float>(kPressLateSeconds * (bpm > 0.f ? bpm : 120.f) / 15.0); }

} // namespace apotheca
