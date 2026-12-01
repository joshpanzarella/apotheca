// The PADS screen: the controller as an instrument (pad_screen.hpp).

#include "pad_screen.hpp"

#include <cmath>
#include <cstdio>

#include "project.hpp"
#include "scales.hpp"

namespace apotheca {
using namespace ui;

namespace {

constexpr int kPadsTop = 64, kPadGap = 8, kPadCols = 4, kPadRows = 2;
constexpr float kPadLevel = kPlacedLevel; // as loud as X's key (project.hpp)
constexpr int kBasePitch = 60;            // C4: the melodic pads start here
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

// A melodic pad's pitch: the scale's degrees up from C4 (every semitone where
// the scale is off). Past the piano roll's top: silent (-1).
int PadsScreen::padPitch(int pad) const {
    if (pad < 0 || pad >= kPads) return -1;
    if (project_.scaleKind == kScaleOff) {
        const int pitch = kBasePitch + pad;
        return pitch <= kRollHighest ? pitch : -1;
    }
    int found = 0;
    for (int p = kBasePitch; p <= kRollHighest; ++p) {
        if (!inScale(project_.scaleKey, project_.scaleKind, p)) continue;
        if (found == pad) return p;
        ++found;
    }
    return -1;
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
                h.pitch = -1;
                break;
            }
        return;
    }
    if (!isSynth(track.kind)) return;
    const int pitch = padPitch(pad);
    if (pitch < 0) return;
    Command c;
    c.type = Command::NoteOn;
    c.track = project_.track;
    c.a = pitch;
    c.value = kPadLevel;
    c.e = 1; // an audition's: the song never cuts it, and it never cuts the song (X's key)
    engine_.send(c);
    session_.padNoteOn(pitch, kPadLevel); // ...and while recording, written
    for (Held& h : held_)
        if (h.button == Button::None) {
            h.button = b;
            h.track = project_.track;
            h.pitch = pitch;
            break;
        }
}

void PadsScreen::releasePad(int slot, Uint32 nowMs) {
    Held& h = held_[slot];
    if (h.button == Button::None) return;
    if (h.pitch >= 0) {
        Command c;
        c.type = Command::NoteOff;
        c.track = h.track;
        c.a = h.pitch;
        c.e = 1;
        engine_.send(c);
        if (h.since == 0 || nowMs - h.since <= kLetGoWindowMs) session_.padNoteOff(h.pitch);
    }
    h = Held();
}

void PadsScreen::onButton(const ButtonEvent& event, const Input& input) {
    const Button b = event.button;
    if (input.held(Button::Select) || b == Button::Select) return; // the App's (combos, SONG)
    if (b == Button::Start) {
        if (event.down && !input.held(Button::Select)) session_.togglePlay(true); // (SELECT + START quits, elsewhere)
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
    const char* arm = track.kind == TrackKind::None ? "" : session_.frozenLocked(project_.track) ? "FROZEN" : session_.midiRecording() ? "PLAY + RECORD" : "PLAY ONLY";
    const SDL_Color armColour = track.kind == TrackKind::None ? kDim : session_.frozenLocked(project_.track) ? kPurple : session_.midiRecording() ? kText : kDim;
    fonts.small.drawRight(r, static_cast<float>(kScreenW - 8), static_cast<float>(kTopBarH + 8), arm, armColour);
    // The pads.
    for (int pad = 0; pad < kPads; ++pad) {
        const SDL_Rect rc = padRect(pad);
        bool held = false;
        for (const Held& h : held_) held = held || (h.button != Button::None && padIndex(h.button) == pad);
        const bool silent = track.kind == TrackKind::None || (!drums && !melodic) || (!drums && padPitch(pad) < 0);
        if (held) fill(r, rc.x, rc.y, rc.w, rc.h, kTeal);
        else box(r, rc.x, rc.y, rc.w, rc.h, silent ? kBg : kPanel2, kLine);
        if (drums) {
            std::snprintf(text, sizeof text, "%d", pad + 1);
            fonts.small.drawCentered(r, rc.x + rc.w / 2.f, rc.y + 8.f, text, held ? kBg : kDim);
            fonts.medium.drawCentered(r, rc.x + rc.w / 2.f, rc.y + rc.h / 2.f - 6.f, DrumKit::laneName(pad), held ? kBg : kText);
        } else if (!silent) {
            char key[8];
            noteName(padPitch(pad), key, sizeof key);
            fonts.medium.drawCentered(r, rc.x + rc.w / 2.f, rc.y + rc.h / 2.f - 6.f, key, held ? kBg : kText);
        } else {
            fonts.small.drawCentered(r, rc.x + rc.w / 2.f, rc.y + 8.f, "--", kDim);
        }
        fonts.small.drawCentered(r, rc.x + rc.w / 2.f, rc.y + rc.h - 20.f, kPadKeys[pad], held ? kBg : kDim);
    }
    // Hints.
    Hint list[4];
    int count = 0;
    const auto hint = [&](const char* key, const char* does) { list[count].key = key; list[count].does = does; ++count; };
    if (drums) {
        hint("A/B/X/Y", "lanes 1-4");
        hint("D-PAD", "lanes 5-8");
    } else {
        hint("A/B/X/Y", "notes 1-4");
        hint("D-PAD", "notes 5-8");
    }
    hint("L1/R1", "track");
    hints(r, fonts, list, count);
}

} // namespace apotheca
