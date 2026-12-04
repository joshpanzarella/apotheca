#pragma once
// What a PADS pad plays on a synth track: the PLAY modes (owner, 2026-12-01: "I think we also need a
// selection for melodic instruments. Chords or single notes. and maybe even notes within the chord or the
// key"). Plain arithmetic, no screen: pad_screen.cpp draws and plays it, pad_test.cpp holds it.
//
//   NOTES        the song's SCALE up from the octave's C (every semitone where SCALE is off): as PADS was
//   CHORDS       the song's chord PACK (SET's CHORD PACK; owner, 2026-12-04: "can we make it so the chords that show
//                up on the pads are part of the pack that you have selected?"), eight to a page, in the pack's own
//                order and voicing, moved into the song's KEY as Y's chord on the roll is (packChordInKey). Pads past
//                the pack's end are silent. The stick walks the pages as it walks the modes: NOTES, CHORDS 1-8,
//                CHORDS 9-16 ..., CHORD NOTES
//   CHORD NOTES  the notes of one chord up the pads (lowest first, then the same an octave or more up): the chord
//                last played in CHORDS on this track, or the pack's first
//
// CHORDS 7 (a triad on each degree with its seventh, 2026-12-01) is retired: a pack writes its own sevenths. Its
// number (2) is kept and reads as CHORDS. Each track keeps its mode, octave, page and last chord
// (TrackFields::padPlay..., the song file's `padplay`).

#include "chords.hpp"
#include "project.hpp"
#include "scales.hpp"

namespace apotheca {

// The modes, in song files by number: appended, never reordered. kPadChords7 is retired (2026-12-04): it reads as CHORDS.
enum PadPlay { kPadNotes, kPadChords, kPadChords7, kPadChordNotes, kPadPlays };
inline int padPlayOf(int number) { return number == kPadChords7 ? kPadChords : number >= 0 && number < kPadPlays ? number : kPadNotes; } // a later program's: NOTES
const char* padPlayName(int play);

// The octave the pads start in: OCT 4 is C4 (60), as the pads always started. Held to what fits.
constexpr int kPadOctaveAsBuilt = 4, kPadOctaveLowest = 0, kPadOctaveHighest = 8;

constexpr int kPadsAPage = 8; // a page of CHORDS: one chord a pad

// What the pads are set to: the song's KEY, SCALE and chord pack, and the track's mode, octave, page and last chord.
struct PadSetup {
    int key = 0;                     // 0 C .. 11 B
    int kind = kScaleOff;            // the song's SCALE
    const ChordPack* pack = nullptr; // the song's pack (Session::packIndex); none: the built-in one (builtInPack)
    int play = kPadNotes;
    int octave = kPadOctaveAsBuilt;  // as kept: padSound and the head line use padOctave's
    int page = 0;                    // CHORDS' page, as kept: padPage brings it into the pack
    int chord = -1;                  // the pack's chord last played in CHORDS (its place in the pack), -1: none yet (the first)
    const ChordPack& chords() const { return pack ? *pack : builtInPack(); }
};
PadSetup padSetupOf(const Project& project, const TrackFields& track, const ChordPack* pack);

// CHORDS' pages: as many as the pack fills, eight chords each (one at least); the page shown, held to them.
int padPages(const PadSetup& setup);
int padPage(const PadSetup& setup);

// What one pad plays: its keys, lowest first (none: silent), and its name (a chord's "Am"; a key's "A4").
struct PadSound {
    int count = 0;
    int pitches[kChordNotes] = {};
    char name[16] = {};
    int root = -1;     // a chord's root key (the pack's chord: its notes are counted from it), else -1
    char role[8] = {}; // CHORD NOTES: which note of the chord ("ROOT", "3RD", "5TH", "7TH", "9TH"...); else empty
};
PadSound padSound(const PadSetup& setup, int pad); // pad 0..7

// The pack's chord `index` (none past its end), moved into the key, its root the first of its key at or above the
// tonic in octave `octave`'s register (the song's KEY with a SCALE on; the pack's own tonic with SCALE off), its notes
// the pack's, lowest first.
PadSound padChord(const PadSetup& setup, int index, int octave);
// A note of a chord by its distance from the root in semitones: "ROOT", "3RD", "5TH", "7TH", "9TH", "11TH", "13TH"...
const char* padRole(int semitones);
// The octave the pads are in: `setup.octave` brought down (or up) to where every pad's every key fits the roll.
int padOctave(const PadSetup& setup);
int padOctaveMost(const PadSetup& setup); // the highest octave where everything fits
// The line under the top bar: "NOTES - C MAJOR - OCT 4", "CHORDS 1-8 - Smoke - OCT 4", "CHORD NOTES - Am7 - OCT 3".
void padHeadLine(const PadSetup& setup, char* out, int size);

} // namespace apotheca
