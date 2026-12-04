#pragma once
// The PADS screen: the controller as an instrument, for playing right on the
// device. Eight pads: A B X Y on the top row, the D-pad's Up Right Down Left
// below. A drum track's eight lanes, in order; on a synth track what its PLAY
// mode says (pad_play.hpp): NOTES (the scale's keys up from the octave's C,
// semitones where the scale is off), CHORDS and CHORDS 7 (a chord on each
// degree of the key), CHORD NOTES (the last chord's notes up the pads). What is held sounds;
// with recording on (SET: RECORD ON, or hold START here) and the song playing
// it is written into the cell that is playing, as a MIDI key's is (a drum hit
// at once; a note as long as it is held).
//
// The pads play through the live path, polyphonic: holding one does not cut
// the others. Letting go ends its own sound, asked afresh every frame (even
// with another tab showing: the App polls the releases), so nothing can stick.
// A frozen track's pads say UNFREEZE FIRST instead of writing; they still
// sound while stopped, as X does.
//
//   A B X Y, arrows  the pads, while held
//   L1 / R1          the track before / after (it stops at the first and the
//                    last, as the FX screen's do)
//   the stick        on a synth track: LEFT / RIGHT the PLAY mode, UP / DOWN the octave, one a push (a
//                    choice clicks); each stops at its ends. The track's own, kept with the song, not undone
//   START            the song plays and stops
// SELECT is the App's here, as everywhere (its tap goes to SONG); L2 / R2
// turn the tabs.
#include "screen.hpp"

#include <SDL.h>

#include "input.hpp"
#include "pad_play.hpp"
#include "session.hpp"
#include "ui.hpp"

namespace apotheca {

class PadsScreen : public Screen {
public:
    explicit PadsScreen(Session& session);

    void onButton(const ButtonEvent& event, const Input& input) override;
    void update(const Input& input, Uint32 nowMs) override;
    void draw(SDL_Renderer* renderer, const Fonts& fonts) const override;
    void pollReleases(const Input& input, Uint32 nowMs); // held pads let go, on this tab or another
    void watchStick(const Input& input);                 // every frame, on this tab or another: a push already made
                                                         // when PADS comes up is no click

    static constexpr int kPads = 8;
    int padPitch(int pad) const;              // a melodic pad's lowest key (-1: silent)
    PadSound padSoundOf(int pad) const;       // ...all it plays, and its name
    static int padIndex(Button b);            // Y X A B, Left Up Right Down: 0..7 (-1: no pad)
    static const char* padKey(int pad);       // the chip's word on a pad: the button that plays it
    SDL_Rect padRect(int pad) const;          // a pad's box, for the tests' pixels
    int heldCount() const;                    // pads sounding now (the tests')

private:
    PadSetup setupOf(const TrackFields& track) const; // its pads, with the song's chord pack
    void pressPad(int pad, Button b);
    void releasePad(int slot, Uint32 nowMs);
    bool sounding(int track, int pitch, int except) const; // a key another held pad of `track` still holds
    void stick(const Input& input);

    Session& session_;
    Engine& engine_;
    Project& project_;
    struct Held {
        Button button = Button::None;
        int track = -1;
        int count = 0; // melodic pads: its keys (a chord's several); drums need no let-go (one-shots ring)
        int pitches[kChordNotes] = {};
        Uint32 since = 0;
    };
    Held held_[kPads];
    bool stickPushed_ = false; // the stick is away from the middle (as of this frame: watchStick)
    bool stickClick_ = false;  // ...and it left the middle this frame: one click, if PADS is up
    // START: a tap plays / stops, on its let-go; held kRecordHoldMs it is RECORD (owner, 2026-12-01 and -02). Stopped, a
    // hold turns RECORD on and then plays, so COUNT IN counts it in; playing, a hold arms or disarms, playing on.
public:
    static constexpr Uint32 kRecordHoldMs = 500; // (as ui::kHoldUndoneMs: the house's half-second hold)
    float recordHoldPart() const;                 // 0..1 while START is held towards the toggle (its bar); else 0
private:
    void watchStart(const Input& input, Uint32 nowMs);
    bool startDown_ = false;    // START is down, pressed on this tab
    bool startActed_ = false;   // ...and it was held long enough: RECORD turned
    bool startTimed_ = false;   // startAt_ is set (the press is seen in onButton, the time in update)
    Uint32 startAt_ = 0, startNow_ = 0;
};

} // namespace apotheca
