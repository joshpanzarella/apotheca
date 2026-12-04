// What a PADS pad plays on a synth track (pad_play.hpp).

#include "pad_play.hpp"

#include <cstdio>
#include <cstring>

namespace apotheca {

namespace {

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
    if (play == kPadChords) return padChord(setup, padPage(setup) * kPadsAPage + pad, octave);
    // CHORD NOTES: the chord's keys up the pads as the pack voices it, lowest first; then round again, each the next key
    // of its name above the one before (so the pads always climb, and a wide voicing does not leap two octaves).
    const int count = static_cast<int>(setup.chords().chords.size());
    PadSound chord = padChord(setup, setup.chord >= 0 && setup.chord < count ? setup.chord : 0, octave);
    if (chord.count == 0) return out;
    // Its root in the octave chosen (OCT 4: C4 to B4), not above the key's tonic: the octave says where it starts.
    while (chord.pitches[0] >= 12 * (octave + 2)) {
        for (int k = 0; k < chord.count; ++k) chord.pitches[k] -= 12;
        chord.root -= 12;
    }
    int pitch = chord.pitches[0];
    for (int p = 1; p <= pad; ++p) {
        const int next = chord.pitches[p % chord.count];
        if (p < chord.count) pitch = next;
        else pitch += ((next - pitch) % 12 + 12) % 12 == 0 ? 12 : ((next - pitch) % 12 + 12) % 12;
    }
    out.count = 1;
    out.pitches[0] = pitch;
    std::snprintf(out.name, sizeof out.name, "%s%d", keyName(pitch), pitch / 12 - 1);
    std::snprintf(out.role, sizeof out.role, "%s", padRole(chord.pitches[pad % chord.count] - chord.root));
    return out;
}

} // namespace

const char* padPlayName(int play) {
    static const char* const names[kPadPlays] = {"NOTES", "CHORDS", "CHORDS", "CHORD NOTES"}; // (2, CHORDS 7, retired: CHORDS)
    return names[padPlayOf(play)];
}

PadSetup padSetupOf(const Project& project, const TrackFields& track, const ChordPack* pack) {
    PadSetup s;
    s.key = project.scaleKey;
    s.kind = project.scaleKind;
    s.pack = pack;
    s.play = padPlayOf(track.padPlay);
    s.octave = track.padOctave;
    s.page = track.padPage;
    s.chord = track.padChord;
    return s;
}

int padPages(const PadSetup& setup) {
    const int count = static_cast<int>(setup.chords().chords.size());
    return count <= kPadsAPage ? 1 : (count + kPadsAPage - 1) / kPadsAPage;
}

int padPage(const PadSetup& setup) {
    const int pages = padPages(setup);
    return setup.page < 0 ? 0 : setup.page >= pages ? pages - 1 : setup.page;
}

PadSound padChord(const PadSetup& setup, int index, int octave) {
    PadSound out;
    const ChordPack& pack = setup.chords();
    if (index < 0 || index >= static_cast<int>(pack.chords.size())) return out;
    const ChordShape shape = packChordInKey(pack, index, setup.key, setup.kind);
    if (shape.count <= 0) return out;
    // The tonic the roots climb from: the song's KEY with a SCALE on (the pack is moved into it); with SCALE off the
    // pack is in its own key, and its own tonic leads.
    const int tonicKey = setup.kind == kScaleOff ? ((pack.tonic % 12) + 12) % 12 : ((setup.key % 12) + 12) % 12;
    const int root = 12 * (octave + 1) + tonicKey + (((shape.rootKey - tonicKey) % 12) + 12) % 12;
    out.count = shape.count < kChordNotes ? shape.count : kChordNotes;
    out.root = root;
    for (int i = 0; i < out.count; ++i) out.pitches[i] = root + shape.intervals[i];
    for (int i = 1; i < out.count; ++i) // lowest first, whatever order the pack wrote them in
        for (int j = i; j > 0 && out.pitches[j] < out.pitches[j - 1]; --j) {
            const int t = out.pitches[j];
            out.pitches[j] = out.pitches[j - 1], out.pitches[j - 1] = t;
        }
    std::snprintf(out.name, sizeof out.name, "%s", shape.name);
    return out;
}

const char* padRole(int semitones) {
    static const char* const low[12] = {"ROOT", "b2", "2ND", "3RD", "3RD", "4TH", "b5", "5TH", "#5", "6TH", "7TH", "7TH"};
    static const char* const high[12] = {"8VE", "b9", "9TH", "#9", "3RD", "11TH", "#11", "5TH", "b13", "13TH", "7TH", "7TH"};
    if (semitones < 0) return low[((semitones % 12) + 12) % 12]; // a bass under the root (a slash chord's): its key
    return semitones < 12 ? low[semitones] : high[semitones % 12];
}

int padOctaveMost(const PadSetup& setup) {
    for (int octave = kPadOctaveHighest; octave > kPadOctaveLowest; --octave) {
        bool all = true;
        for (int pad = 0; pad < 8 && all; ++pad) {
            const PadSound s = soundAt(setup, pad, octave);
            all = s.count == 0 || fits(s); // (a pad past the pack's end is silent at every octave)
        }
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
    char mode[24], what[48];
    std::snprintf(mode, sizeof mode, "%s", padPlayName(play));
    if (play == kPadNotes) {
        if (setup.kind == kScaleOff) std::snprintf(what, sizeof what, "%s", scaleName(kScaleOff));
        else std::snprintf(what, sizeof what, "%s %s", keyName(setup.key), scaleName(setup.kind));
    } else if (play == kPadChordNotes) {
        const int count = static_cast<int>(setup.chords().chords.size());
        const PadSound chord = padChord(setup, setup.chord >= 0 && setup.chord < count ? setup.chord : 0, octave);
        std::snprintf(what, sizeof what, "%s", chord.name);
    } else {
        const int pages = padPages(setup), page = padPage(setup), count = static_cast<int>(setup.chords().chords.size());
        if (pages > 1) {
            const int first = page * kPadsAPage + 1, last = first + kPadsAPage - 1 < count ? first + kPadsAPage - 1 : count;
            std::snprintf(mode, sizeof mode, "%s %d-%d", padPlayName(play), first, last);
        }
        std::snprintf(what, sizeof what, "%s", setup.chords().name.c_str());
    }
    std::snprintf(out, static_cast<std::size_t>(size), "%s - %s - OCT %d", mode, what, octave);
}

} // namespace apotheca
