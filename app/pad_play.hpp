#pragma once
// What a PADS pad plays on a synth track: the PLAY modes (owner, 2026-12-01: "I think we also need a
// selection for melodic instruments. Chords or single notes. and maybe even notes within the chord or the
// key"). Plain arithmetic, no screen: pad_screen.cpp draws and plays it, pad_test.cpp holds it.
//
//   NOTES        the song's SCALE up from the octave's C (every semitone where SCALE is off): as PADS was
//   CHORDS       a triad on each degree of the key: I ii iii IV V vi vii and I an octave up (in C major),
//                closed, in root position, the tonic in the octave chosen
//   CHORDS 7     the same with the seventh
//   CHORD NOTES  the notes of one chord up the pads (root, 3rd, 5th, 7th if it has one, then the next
//                octave): the chord last played in CHORDS or CHORDS 7 on this track, or I of the key
//
// Chords are built in a scale of seven: the song's own where it has seven notes; MAJOR PENT's in MAJOR, MINOR
// PENT's and BLUES's in MINOR; with SCALE off, the song's KEY as a major key (the head line says SCALE OFF).
// Each track keeps its mode, octave and last chord (TrackFields::padPlay..., the song file's `padplay`).

#include "project.hpp"
#include "scales.hpp"

namespace apotheca {

// The modes, in song files by number: appended, never reordered.
enum PadPlay { kPadNotes, kPadChords, kPadChords7, kPadChordNotes, kPadPlays };
inline int padPlayOf(int number) { return number >= 0 && number < kPadPlays ? number : kPadNotes; } // a later program's: NOTES
const char* padPlayName(int play);

// The octave the pads start in: OCT 4 is C4 (60), as the pads always started. Held to what fits.
constexpr int kPadOctaveAsBuilt = 4, kPadOctaveLowest = 0, kPadOctaveHighest = 8;

// What the pads are set to: the song's KEY and SCALE, and the track's mode, octave and last chord.
struct PadSetup {
    int key = 0;                     // 0 C .. 11 B
    int kind = kScaleOff;            // the song's SCALE
    int play = kPadNotes;
    int octave = kPadOctaveAsBuilt;  // as kept: padSound and the head line use padOctave's
    int chord = -1;                  // the degree last played in CHORDS (0 I .. 6 vii), -1: none yet (I)
    bool seventh = false;            // ...and whether it was CHORDS 7
};
PadSetup padSetupOf(const Project& project, const TrackFields& track);

// What one pad plays: its keys, lowest first (none: silent), and its name (a chord's "Am"; a key's "A4").
struct PadSound {
    int count = 0;
    int pitches[kChordNotes] = {};
    char name[16] = {};
    char role[8] = {}; // CHORD NOTES: which note of the chord ("ROOT", "3RD", "5TH", "7TH"); else empty
};
PadSound padSound(const PadSetup& setup, int pad); // pad 0..7

// The scale chords are built in (always one of seven notes), and whether the KEY was taken as major for SCALE OFF.
int padChordScale(int kind);
// The chord on `degree` (0..7: 7 is I an octave up) of the key, its root in octave `octave`'s register.
PadSound padChord(int key, int kind, int degree, bool seventh, int octave);
// The octave the pads are in: `setup.octave` brought down (or up) to where every pad's every key fits the roll.
int padOctave(const PadSetup& setup);
int padOctaveMost(const PadSetup& setup); // the highest octave where everything fits
// The line under the top bar: "CHORDS - C MAJOR - OCT 4".
void padHeadLine(const PadSetup& setup, char* out, int size);

} // namespace apotheca
