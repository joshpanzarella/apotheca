#pragma once
// The PADS screen: the controller as an instrument, for playing right on the
// device. Eight pads: A B X Y on the top row, the D-pad's Up Right Down Left
// below. A drum track's eight lanes, in order; on a synth track what its PLAY
// mode says (pad_play.hpp): NOTES (the scale's keys up from the octave's C,
// semitones where the scale is off), CHORDS and CHORDS 7 (a chord on each
// degree of the key), CHORD NOTES (the last chord's notes up the pads). What is held sounds;
// with recording on (SET: RECORD ON, or L3 here) and the song playing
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
//   START            the song plays and stops, on its press
//   L3               RECORD (the stick pressed in; owner, 2026-12-05): stopped, RECORD for this take and then
//                    play, so COUNT IN counts it in; playing, armed or disarmed, playing on (Session::recordKey)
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
    void recordKey() override; // L3: RECORD (on a track with an instrument)
    void update(const Input& input, Uint32 nowMs) override;
    void draw(SDL_Renderer* renderer, const Fonts& fonts) const override;
    void pollReleases(const Input& input, Uint32 nowMs); // held pads let go, on this tab or another
    void watchStick(const Input& input, Uint32 nowMs);   // every frame, on this tab or another: a push already made
                                                         // when PADS comes up is no click

    // L3 is the stick pressed in, and pressing it can tip the stick (2026-12-06, the owner: a take began an
    // octave up). So a click needs a FIRM push (kStickFirm of the way, past the dead zone), nothing the stick
    // does while L3 is held counts (it must come back to the middle first), and a click made in the last
    // kClickBeforeL3Ms before L3 is put back as L3 goes down.
    static constexpr float kStickFirm = 0.6f;
    static constexpr Uint32 kClickBeforeL3Ms = 400;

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
        bool owns[kChordNotes] = {}; // its recording of each key is its own (a key shared goes to the pad pressed last)
        Uint32 since = 0;
    };
    Held held_[kPads];
    bool stickArmed_ = true;   // the stick has been in the middle since its last click (watchStick)
    bool stickClick_ = false;  // ...and was pushed firmly this frame: one click, if PADS is up
    Uint32 nowMs_ = 0;         // as of watchStick
    struct Clicked {           // the last click, and what it changed: put back by an L3 just after it
        bool made = false;
        int track = -1;
        Uint32 atMs = 0;
        std::uint8_t padPlay = 0, padPage = 0;
        std::int8_t padOctave = 0;
    } clicked_;
};

} // namespace apotheca
