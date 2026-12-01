#pragma once
// The PADS screen: the controller as an instrument, for playing right on the
// device. Eight pads: A B X Y on the top row, the D-pad's Up Right Down Left
// below. A drum track's eight lanes, in order; a synth track's eight scale
// degrees up from C4 (semitones where the scale is off). What is held sounds;
// with recording on (SET: USB KEYBOARD at PLAY + RECORD) and the song playing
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
//   START            the song plays and stops
// SELECT is the App's here, as everywhere (its tap goes to SONG); L2 / R2
// turn the tabs.
#include "screen.hpp"

#include <SDL.h>

#include "input.hpp"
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

    static constexpr int kPads = 8;
    int padPitch(int pad) const;              // a melodic pad's pitch (-1: past the top, silent)
    static int padIndex(Button b);            // A B X Y, Up Right Down Left: 0..7 (-1: no pad)
    SDL_Rect padRect(int pad) const;          // a pad's box, for the tests' pixels
    int heldCount() const;                    // pads sounding now (the tests')

private:
    void pressPad(int pad, Button b);
    void releasePad(int slot, Uint32 nowMs);

    Session& session_;
    Engine& engine_;
    Project& project_;
    struct Held {
        Button button = Button::None;
        int track = -1;
        int pitch = -1; // melodic pads: drums need no let-go (one-shots ring)
        Uint32 since = 0;
    };
    Held held_[kPads];
};

} // namespace apotheca
