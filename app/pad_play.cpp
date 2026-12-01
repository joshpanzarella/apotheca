// What a PADS pad plays on a synth track (pad_play.hpp).

#include "pad_play.hpp"

#include <cstdio>
#include <cstring>

namespace apotheca {

namespace {

// The seven notes of a scale of seven, as semitones above its key.
void sevenOf(int kind, int steps[7]) {
    const unsigned mask = scaleMask(kind);
    int n = 0;
    for (int s = 0; s < 12 && n < 7; ++s)
        if (mask & (1u << s)) steps[n++] = s;
}

// A key at `index` of the scale (any whole number of degrees up from the tonic).
int degreePitch(int tonic, const int steps[7], int index) { return tonic + steps[index % 7] + 12 * (index / 7); }

// A chord's name from its root and the semitones of its 3rd, 5th and 7th (-1: none).
void chordName(int root, int third, int fifth, int seventh, char out[16]) {
    const char* q = "";
    if (seventh < 0) {
        q = third == 4 && fifth == 8 ? "aug" : third == 3 && fifth == 6 ? "dim" : third == 3 ? "m" : "";
    } else if (third == 4) {
        q = fifth == 8 ? "maj7#5" : seventh == 11 ? "maj7" : "7";
    } else {
        q = fifth == 6 ? (seventh == 9 ? "dim7" : "m7b5") : seventh == 11 ? "mMaj7" : "m7";
    }
    std::snprintf(out, 16, "%s%s", keyName(root), q);
}

bool fits(const PadSound& s) {
    for (int i = 0; i < s.count; ++i)
        if (s.pitches[i] < kRollLowest || s.pitches[i] > kRollHighest) return false;
    return s.count > 0;
}

// What a pad plays at an octave, as kept (not brought to what fits).
PadSound soundAt(const PadSetup& setup, int pad, int octave) {
    PadSound out;
    if (pad < 0 || pad >= 8) return out;
    const int base = 12 * (octave + 1);
    const int play = padPlayOf(setup.play);
    if (play == kPadNotes) {
        int pitch = -1;
        if (setup.kind == kScaleOff) {
            pitch = base + pad;
        } else {
            int found = 0;
            for (int p = base; p <= base + 36; ++p) {
                if (!inScale(setup.key, setup.kind, p)) continue;
                if (found == pad) { pitch = p; break; }
                ++found;
            }
        }
        if (pitch < 0) return out;
        static const char* const sharps[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"}; // as PADS always named them (ui::noteName)
        out.count = 1;
        out.pitches[0] = pitch;
        std::snprintf(out.name, sizeof out.name, "%s%d", sharps[pitch % 12], pitch / 12 - 1);
        return out;
    }
    if (play == kPadChords || play == kPadChords7) return padChord(setup.key, setup.kind, pad, play == kPadChords7, octave);
    // CHORD NOTES: the chord's keys up the pads, then the next octave.
    PadSound chord = padChord(setup.key, setup.kind, setup.chord < 0 ? 0 : setup.chord % 7, setup.seventh, octave);
    if (chord.count == 0) return out;
    // Its root in the octave chosen (OCT 4: C4 to B4), not above the key's tonic: the octave says where it starts.
    while (chord.pitches[0] >= 12 * (octave + 2))
        for (int k = 0; k < chord.count; ++k) chord.pitches[k] -= 12;
    static const char* const roles[4] = {"ROOT", "3RD", "5TH", "7TH"};
    const int pitch = chord.pitches[pad % chord.count] + 12 * (pad / chord.count);
    out.count = 1;
    out.pitches[0] = pitch;
    std::snprintf(out.name, sizeof out.name, "%s%d", keyName(pitch), pitch / 12 - 1);
    std::snprintf(out.role, sizeof out.role, "%s", roles[pad % chord.count]);
    return out;
}

} // namespace

const char* padPlayName(int play) {
    static const char* const names[kPadPlays] = {"NOTES", "CHORDS", "CHORDS 7", "CHORD NOTES"};
    return names[padPlayOf(play)];
}

PadSetup padSetupOf(const Project& project, const TrackFields& track) {
    PadSetup s;
    s.key = project.scaleKey;
    s.kind = project.scaleKind;
    s.play = padPlayOf(track.padPlay);
    s.octave = track.padOctave;
    s.chord = track.padChord;
    s.seventh = track.padSeventh != 0;
    return s;
}

int padChordScale(int kind) {
    switch (kind) {
    case kScaleOff:
    case kScaleMajorPent: return kScaleMajor;
    case kScaleMinorPent:
    case kScaleBlues: return kScaleMinor;
    default: return scaleKindOf(kind);
    }
}

PadSound padChord(int key, int kind, int degree, bool seventh, int octave) {
    PadSound out;
    if (degree < 0 || degree > 7) return out;
    int steps[7];
    sevenOf(padChordScale(kind), steps);
    const int tonic = 12 * (octave + 1) + ((key % 12) + 12) % 12;
    out.count = seventh ? 4 : 3;
    for (int i = 0; i < out.count; ++i) out.pitches[i] = degreePitch(tonic, steps, degree + 2 * i);
    const int root = out.pitches[0];
    chordName(root, out.pitches[1] - root, out.pitches[2] - root, seventh ? out.pitches[3] - root : -1, out.name);
    return out;
}

int padOctaveMost(const PadSetup& setup) {
    for (int octave = kPadOctaveHighest; octave > kPadOctaveLowest; --octave) {
        bool all = true;
        for (int pad = 0; pad < 8 && all; ++pad) all = fits(soundAt(setup, pad, octave));
        if (all) return octave;
    }
    return kPadOctaveLowest;
}

int padOctave(const PadSetup& setup) {
    const int most = padOctaveMost(setup);
    return setup.octave < kPadOctaveLowest ? kPadOctaveLowest : setup.octave > most ? most : setup.octave;
}

PadSound padSound(const PadSetup& setup, int pad) {
    PadSound s = soundAt(setup, pad, padOctave(setup));
    if (!fits(s)) s = PadSound(); // (never, held to padOctave: a silent pad rather than a key off the roll)
    return s;
}

void padHeadLine(const PadSetup& setup, char* out, int size) {
    const int play = padPlayOf(setup.play), octave = padOctave(setup);
    char scale[40];
    if (play == kPadNotes) {
        if (setup.kind == kScaleOff) std::snprintf(scale, sizeof scale, "%s", scaleName(kScaleOff));
        else std::snprintf(scale, sizeof scale, "%s %s", keyName(setup.key), scaleName(setup.kind));
    } else if (play == kPadChordNotes) {
        const PadSound chord = padChord(setup.key, setup.kind, setup.chord < 0 ? 0 : setup.chord % 7, setup.seventh, octave);
        std::snprintf(scale, sizeof scale, "%s", chord.name);
    } else {
        std::snprintf(scale, sizeof scale, "%s %s%s", keyName(setup.key), scaleName(padChordScale(setup.kind)), setup.kind == kScaleOff ? " (SCALE OFF)" : "");
    }
    std::snprintf(out, static_cast<std::size_t>(size), "%s - %s - OCT %d", padPlayName(play), scale, octave);
}

} // namespace apotheca
