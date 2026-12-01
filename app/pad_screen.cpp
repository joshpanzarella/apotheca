// The PADS screen: the controller as an instrument (pad_screen.hpp).

#include "pad_screen.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "project.hpp"
#include "scales.hpp"

namespace apotheca {
using namespace ui;

namespace {

constexpr int kPadsTop = 64, kPadGap = 8, kPadCols = 4, kPadRows = 2;
constexpr float kPadLevel = kPlacedLevel; // as loud as X's key (project.hpp)
constexpr Uint32 kLetGoWindowMs = 100;    // a let-go missed while hidden ends no note (the roll's X)

const char* kPadKeys[PadsScreen::kPads] = {"A", "B", "X", "Y", "UP", "RIGHT", "DOWN", "LEFT"};

} // namespace

PadsScreen::PadsScreen(Session& session) : session_(session), engine_(session.engine), project_(session.project) {}

int PadsScreen::padIndex(Button b) {
    switch (b) {
    case Button::A: return 0;
    case Button::B: return 1;
    case Button::X: return 2;
    case Button::Y: return 3;
    case Button::Up: return 4;
    case Button::Right: return 5;
    case Button::Down: return 6;
    case Button::Left: return 7;
    default: return -1;
    }
}

SDL_Rect PadsScreen::padRect(int pad) const {
    const int w = (kScreenW - 16 - (kPadCols - 1) * kPadGap) / kPadCols;
    const int h = (kScreenH - kTopBarH - kHintsH - kPadsTop - 8 - (kPadRows - 1) * kPadGap) / kPadRows;
    return {8 + (pad % kPadCols) * (w + kPadGap), kTopBarH + kPadsTop + (pad / kPadCols) * (h + kPadGap), w, h};
}

int PadsScreen::heldCount() const {
    int n = 0;
    for (const Held& h : held_) n += h.button != Button::None ? 1 : 0;
    return n;
}

// What a melodic pad plays: its track's PLAY mode in the song's KEY and SCALE (pad_play.hpp).
PadSound PadsScreen::padSoundOf(int pad) const { return padSound(padSetupOf(project_, project_.current()), pad); }

int PadsScreen::padPitch(int pad) const {
    const PadSound s = padSoundOf(pad);
    return s.count > 0 ? s.pitches[0] : -1;
}

bool PadsScreen::sounding(int track, int pitch, int except) const {
    for (int i = 0; i < kPads; ++i) {
        const Held& h = held_[i];
        if (i == except || h.button == Button::None || h.track != track) continue;
        for (int k = 0; k < h.count; ++k)
            if (h.pitches[k] == pitch) return true;
    }
    return false;
}

void PadsScreen::pressPad(int pad, Button b) {
    for (Held& h : held_)
        if (h.button == b) releasePad(static_cast<int>(&h - held_), h.since); // re-struck: the old one ends first
    TrackData& track = project_.current();
    if (track.kind == TrackKind::Drums) {
        Command c;
        c.type = Command::Trigger; // polyphonic, as MIDI's: one-shots ring, no let-go kept
        c.track = project_.track;
        c.a = pad;
        c.value = kPadLevel;
        engine_.send(c);
        session_.padDrumHit(pad, kPadLevel); // ...and while recording, written
        for (Held& h : held_)
            if (h.button == Button::None) {
                h.button = b;
                h.track = project_.track;
                h.count = 0;
                break;
            }
        return;
    }
    if (!isSynth(track.kind)) return;
    const PadSound sound = padSoundOf(pad);
    if (sound.count == 0) return;
    // CHORDS: the chord is the one CHORD NOTES spreads, from now on (kept with the song; not an edit).
    const int play = padPlayOf(track.padPlay);
    if (play == kPadChords || play == kPadChords7) {
        track.padChord = static_cast<std::int8_t>(pad % 7);
        track.padSeventh = play == kPadChords7 ? 1 : 0;
    }
    Held* slot = nullptr;
    for (Held& h : held_)
        if (h.button == Button::None) {
            slot = &h;
            break;
        }
    const int here = slot ? static_cast<int>(slot - held_) : -1;
    // Every key of a chord at the pad's one level, as a chord on the roll plays (ChordEvent::velocity). A key another
    // held pad already sounds is left to it: it is not struck twice, and its let-go waits for the last pad to go.
    for (int k = 0; k < sound.count; ++k) {
        const int pitch = sound.pitches[k];
        if (sounding(project_.track, pitch, here)) continue;
        Command c;
        c.type = Command::NoteOn;
        c.track = project_.track;
        c.a = pitch;
        c.value = kPadLevel;
        c.e = 1; // an audition's: the song never cuts it, and it never cuts the song (X's key)
        engine_.send(c);
        session_.padNoteOn(pitch, kPadLevel); // ...and while recording, written: loose notes, as a keyboard's chord
    }
    if (slot) {
        slot->button = b;
        slot->track = project_.track;
        slot->count = sound.count;
        for (int k = 0; k < sound.count; ++k) slot->pitches[k] = sound.pitches[k];
    }
}

void PadsScreen::releasePad(int slot, Uint32 nowMs) {
    Held& h = held_[slot];
    if (h.button == Button::None) return;
    for (int k = 0; k < h.count; ++k) {
        const int pitch = h.pitches[k];
        if (sounding(h.track, pitch, slot)) continue; // another held pad still holds it
        Command c;
        c.type = Command::NoteOff;
        c.track = h.track;
        c.a = pitch;
        c.e = 1;
        engine_.send(c);
        if (h.since == 0 || nowMs - h.since <= kLetGoWindowMs) session_.padNoteOff(pitch);
    }
    h = Held();
}

void PadsScreen::onButton(const ButtonEvent& event, const Input& input) {
    const Button b = event.button;
    if (input.held(Button::Select) || b == Button::Select) return; // the App's (combos, SONG)
    if (b == Button::Start) {
        // (SELECT + START turns the handheld off, elsewhere: never seen here, above.) The let-go is update()'s.
        if (event.down && !startDown_) {
            startDown_ = true, startActed_ = false, startTimed_ = false;
            startPlayed_ = !project_.playing;
            if (startPlayed_) session_.togglePlay(true); // stopped: it plays at once
        }
        return;
    }
    if (b == Button::L1 || b == Button::R1) { // the track before / after (FX: stops at the ends)
        if (event.down) {
            const int to = project_.track + (b == Button::R1 ? 1 : -1);
            if (to >= 0 && to < project_.trackCount()) project_.track = to;
        }
        return;
    }
    const int pad = padIndex(b);
    if (pad < 0 || !event.down) return; // let-go: update() releases, asked afresh (nothing stuck)
    pressPad(pad, b);
}

void PadsScreen::update(const Input& input, Uint32 nowMs) {
    pollReleases(input, nowMs);
    watchStart(input, nowMs);
    stick(input);
}

// START held: RECORD turned once at kRecordHoldMs. Let go before that: a stop, if the press did not play.
void PadsScreen::watchStart(const Input& input, Uint32 nowMs) {
    startNow_ = nowMs;
    if (!startDown_) return;
    if (!startTimed_) startTimed_ = true, startAt_ = nowMs;
    if (input.held(Button::Start)) {
        if (!startActed_ && nowMs - startAt_ >= kRecordHoldMs) {
            startActed_ = true;
            session_.setMidiRecording(!session_.midiRecording());
        }
        return;
    }
    if (!startActed_ && !startPlayed_ && project_.playing) session_.togglePlay(true); // a tap while playing: stop
    startDown_ = false;
}

float PadsScreen::recordHoldPart() const {
    if (!startDown_ || startActed_ || !startTimed_) return 0.f;
    const float part = static_cast<float>(startNow_ - startAt_) / static_cast<float>(kRecordHoldMs);
    return part < 0.f ? 0.f : (part > 1.f ? 1.f : part);
}

void PadsScreen::watchStick(const Input& input) {
    const StickAxes s = stickAxes(input.stickX(), input.stickY());
    const bool pushed = s.x != 0.f || s.y != 0.f;
    stickClick_ = pushed && !stickPushed_;
    stickPushed_ = pushed;
}

// The stick on a synth track: LEFT / RIGHT the PLAY mode, UP / DOWN the octave, each a choice: one click a push,
// however far and however long (CLAUDE.md), stopping at the ends. watchStick sees it every frame, so a push made on
// another tab and still held when PADS comes up is no click: it must come back to the middle first.
void PadsScreen::stick(const Input& input) {
    const bool click = stickClick_;
    stickClick_ = false;
    const StickAxes s = stickAxes(input.stickX(), input.stickY());
    TrackData& track = project_.current();
    if (!click || !isSynth(track.kind)) return;
    if (std::fabs(s.x) >= std::fabs(s.y)) {
        const int to = padPlayOf(track.padPlay) + (s.x > 0.f ? 1 : -1);
        if (to < 0 || to >= kPadPlays) return;
        const int octave = padOctave(padSetupOf(project_, track)); // the octave heard stays the octave kept
        track.padPlay = static_cast<std::uint8_t>(to);
        track.padOctave = static_cast<std::int8_t>(octave);
    } else {
        PadSetup setup = padSetupOf(project_, track);
        const int to = padOctave(setup) + (s.y < 0.f ? 1 : -1); // (up is negative)
        if (to < kPadOctaveLowest || to > padOctaveMost(setup)) return;
        track.padOctave = static_cast<std::int8_t>(to);
    }
}

void PadsScreen::pollReleases(const Input& input, Uint32 nowMs) {
    for (int i = 0; i < kPads; ++i) {
        Held& h = held_[i];
        if (h.button == Button::None) continue;
        if (input.held(h.button)) h.since = nowMs;
        else releasePad(i, nowMs);
    }
}

void PadsScreen::draw(SDL_Renderer* r, const Fonts& fonts) const {
    char text[48];
    const TrackData& track = project_.current();
    const bool drums = track.kind == TrackKind::Drums;
    const bool melodic = isSynth(track.kind);
    // The top bar, as every screen draws it first: it clears the whole screen and lights the PADS tab (owner,
    // 2026-12-01, BUILD 1119: "it does not highlight the tab, and it shows remanence of the previous screen": this
    // screen drew straight over the last one's picture and left the top bar as it was). The track's name is the
    // bar's, as on every other screen; the head below says only whether what is played is written.
    trackName(project_, project_.track, text, sizeof text);
    topBar(r, fonts, View::Pads, text, project_);
    const char* arm = track.kind == TrackKind::None ? "" : session_.frozenLocked(project_.track) ? "FROZEN" : session_.midiRecording() ? "RECORD" : "PLAY ONLY";
    const SDL_Color armColour = track.kind == TrackKind::None ? kDim : session_.frozenLocked(project_.track) ? kPurple : session_.midiRecording() ? kText : kDim;
    fonts.small.drawRight(r, static_cast<float>(kScreenW - 8), static_cast<float>(kTopBarH + 8), arm, armColour);
    // START held towards RECORD: a bar under the word fills (the house's hold bar).
    const float hold = recordHoldPart();
    if (hold > 0.f && *arm) {
        const int w = static_cast<int>(fonts.small.width(arm)), x = kScreenW - 8 - w, y = kTopBarH + 8 + static_cast<int>(fonts.small.capHeight()) + 3;
        fill(r, x, y, w, 2, kDim);
        fill(r, x, y, static_cast<int>(static_cast<float>(w) * hold), 2, kText);
    }
    // On a synth track, what the pads play: the PLAY mode, the key (or the chord CHORD NOTES spreads) and the octave.
    const PadSetup setup = padSetupOf(project_, track);
    if (melodic) {
        char head[64];
        padHeadLine(setup, head, sizeof head);
        fonts.small.draw(r, 8.f, static_cast<float>(kTopBarH + 8), head, kText);
    }
    // The pads.
    for (int pad = 0; pad < kPads; ++pad) {
        const SDL_Rect rc = padRect(pad);
        bool held = false;
        for (const Held& h : held_) held = held || (h.button != Button::None && padIndex(h.button) == pad);
        const PadSound sound = melodic ? padSound(setup, pad) : PadSound();
        const bool silent = track.kind == TrackKind::None || (!drums && !melodic) || (!drums && sound.count == 0);
        if (held) fill(r, rc.x, rc.y, rc.w, rc.h, kTeal);
        else box(r, rc.x, rc.y, rc.w, rc.h, silent ? kBg : kPanel2, kLine);
        if (drums) {
            std::snprintf(text, sizeof text, "%d", pad + 1);
            fonts.small.drawCentered(r, rc.x + rc.w / 2.f, rc.y + 8.f, text, held ? kBg : kDim);
            fonts.medium.drawCentered(r, rc.x + rc.w / 2.f, rc.y + rc.h / 2.f - 6.f, DrumKit::laneName(pad), held ? kBg : kText);
        } else if (!silent) {
            // A key's name ("C4"), or a chord's ("Am") with its keys small under it ("A C E"), or under a key of CHORD
            // NOTES which one of the chord it is ("3RD").
            fonts.medium.drawCentered(r, rc.x + rc.w / 2.f, rc.y + rc.h / 2.f - 6.f, sound.name, held ? kBg : kText);
            char under[40] = {};
            if (sound.count > 1) {
                for (int k = 0; k < sound.count; ++k) {
                    if (k) std::strncat(under, " ", sizeof under - std::strlen(under) - 1);
                    std::strncat(under, keyName(sound.pitches[k]), sizeof under - std::strlen(under) - 1);
                }
            } else {
                std::snprintf(under, sizeof under, "%s", sound.role);
            }
            if (under[0]) fonts.small.drawCentered(r, rc.x + rc.w / 2.f, rc.y + rc.h / 2.f + 26.f, under, held ? kBg : kDim);
        } else {
            fonts.small.drawCentered(r, rc.x + rc.w / 2.f, rc.y + 8.f, "--", kDim);
        }
        fonts.small.drawCentered(r, rc.x + rc.w / 2.f, rc.y + rc.h - 20.f, kPadKeys[pad], held ? kBg : kDim);
    }
    if (tagging()) {
        // The parts, for the interactive manual's hot spots (ui.hpp's tag; docs/manual-hotspots.json has their words).
        const SDL_Rect first = padRect(0), last = padRect(kPads - 1);
        tag("pads.face", first.x, first.y, last.x + last.w - first.x, first.h);
        tag("pads.dpad", first.x, last.y, last.x + last.w - first.x, last.h);
        const int lineY = kTopBarH + 4, lineH = static_cast<int>(fonts.small.capHeight()) + 10;
        if (*arm) {
            const int w = static_cast<int>(fonts.small.width(arm)) + 8;
            tag("pads.record", kScreenW - 8 - w + 4, lineY, w, lineH);
        }
        if (melodic) {
            char head[64];
            padHeadLine(setup, head, sizeof head);
            tag("pads.mode", 4, lineY, static_cast<int>(fonts.small.width(head)) + 8, lineH);
        }
    }
    // Hints.
    Hint list[5];
    int count = 0;
    const auto hint = [&](const char* key, const char* does) { list[count].key = key; list[count].does = does; ++count; };
    // (No hint for the pads themselves: each pad says its button under it. So START's and the stick's fit at XL.)
    hint("L1/R1", "track");
    hint("START", "hold: record");
    if (melodic) hint("STICK", "mode / octave");
    hints(r, fonts, list, count);
}

} // namespace apotheca
