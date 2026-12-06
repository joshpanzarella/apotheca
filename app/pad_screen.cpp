// The PADS screen: the controller as an instrument (pad_screen.hpp).

#include "pad_screen.hpp"
#include "alchemy.hpp"
#include "draw_scale.hpp"
#include "smooth_draw.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "project.hpp"
#include "scales.hpp"

namespace apotheca {
using namespace ui;

namespace {

constexpr int kPadsTop = 34, kPadGap = 8, kPadCols = 4, kPadRows = 2; // (64 until 2026-12-02: owner, "a solid amount of blank space above the pads")
constexpr float kPadLevel = kPlacedLevel; // as loud as X's key (project.hpp)
constexpr float kSymbolPart = 0.13f;      // a melodic pad's symbol reaches this part of the pad's height from its middle

// Pads 1 to 4 are Y, X, A, B and 5 to 8 LEFT, UP, RIGHT, DOWN: both diamonds round the same way from the left
// (owner, 2026-12-04, "so all the directions match"; it was B, Y, A, X for a right thumb from 2026-12-02).
const char* kPadKeys[PadsScreen::kPads] = {"Y", "X", "A", "B", "LEFT", "UP", "RIGHT", "DOWN"};

// ---- each pad's mark (owner, 2026-12-02: "a more abstract kind of looking icon for each of the pads") -------------
// Eight plain shapes, one a pad, whatever the track plays: a filled circle, a ring round a dot, a small diamond, an
// open diamond, a triangle, a square ring, three bars, a star of four points. Drawn in rows of one pixel (the
// handheld's SDL 2.0.10 has no geometry call), about 30 fills a pad: nothing next to the letters a frame draws.
void row(SDL_Renderer* r, float cx, int y, float half, SDL_Color c) {
    if (half < 0.5f) return;
    const int x0 = static_cast<int>(std::lround(cx - half)), x1 = static_cast<int>(std::lround(cx + half));
    fill(r, x0, y, x1 - x0, 1, c);
}
void disc(SDL_Renderer* r, float cx, float cy, float rad, SDL_Color c) {
    for (int y = static_cast<int>(cy - rad); y <= static_cast<int>(cy + rad); ++y) {
        const float dy = static_cast<float>(y) + 0.5f - cy;
        if (std::fabs(dy) <= rad) row(r, cx, y, std::sqrt(rad * rad - dy * dy), c);
    }
}
void ringShape(SDL_Renderer* r, float cx, float cy, float rad, float thick, SDL_Color c) {
    for (int y = static_cast<int>(cy - rad); y <= static_cast<int>(cy + rad); ++y) {
        const float dy = static_cast<float>(y) + 0.5f - cy;
        if (std::fabs(dy) > rad) continue;
        const float outer = std::sqrt(rad * rad - dy * dy), in = rad - thick;
        if (std::fabs(dy) >= in) {
            row(r, cx, y, outer, c);
            continue;
        }
        const float inner = std::sqrt(in * in - dy * dy);
        row(r, cx - (outer + inner) / 2.f, y, (outer - inner) / 2.f, c);
        row(r, cx + (outer + inner) / 2.f, y, (outer - inner) / 2.f, c);
    }
}
void diamond(SDL_Renderer* r, float cx, float cy, float rad, float thick, SDL_Color c) { // thick 0: filled
    for (int y = static_cast<int>(cy - rad); y <= static_cast<int>(cy + rad); ++y) {
        const float dy = std::fabs(static_cast<float>(y) + 0.5f - cy), outer = rad - dy;
        if (outer < 0.f) continue;
        const float inner = thick > 0.f ? outer - thick * 1.4f : -1.f;
        if (inner <= 0.f) {
            row(r, cx, y, outer, c);
            continue;
        }
        row(r, cx - (outer + inner) / 2.f, y, (outer - inner) / 2.f, c);
        row(r, cx + (outer + inner) / 2.f, y, (outer - inner) / 2.f, c);
    }
}
void triangle(SDL_Renderer* r, float cx, float cy, float rad, SDL_Color c) {
    const int top = static_cast<int>(cy - rad), bottom = static_cast<int>(cy + rad * 0.8f);
    for (int y = top; y <= bottom; ++y) row(r, cx, y, (static_cast<float>(y - top) + 0.5f) * rad / static_cast<float>(bottom - top + 1) * 1.15f, c);
}
void padMark(SDL_Renderer* r, int pad, float cx, float cy, float size, SDL_Color c, SDL_Color ground) {
    const float rad = size / 2.f, thick = size > 30.f ? 4.f : 3.f;
    if (scaled::sharp() && pad != 5 && pad != 6) { // the phone: the same shapes, smooth (5 and 6 are boxes: sharp already)
        const auto diamondAt = [&](float rx, float ry, SDL_Color colour) {
            const float d[8] = {cx, cy - ry, cx + rx, cy, cx, cy + ry, cx - rx, cy};
            smooth::polygon(r, d, 4, colour);
        };
        switch (pad) {
        case 0: smooth::disc(r, cx, cy, rad, c); break;
        case 1:
            smooth::arc(r, cx, cy, rad - thick, rad, 0.f, 360.f, c);
            smooth::disc(r, cx, cy, rad * 0.28f, c);
            break;
        case 2: diamondAt(rad * 0.62f, rad * 0.62f, c); break;
        case 3:
            diamondAt(rad, rad, c);
            diamondAt(rad - thick * 1.4f, rad - thick * 1.4f, ground);
            break;
        case 4: {
            const float top = static_cast<float>(static_cast<int>(cy - rad)), foot = static_cast<float>(static_cast<int>(cy + rad * 0.8f)) + 1.f;
            const float t[6] = {cx, top, cx + rad * 1.15f, foot, cx - rad * 1.15f, foot};
            smooth::polygon(r, t, 3, c);
            break;
        }
        default: // a star of four points: two thin diamonds across
            diamondAt(rad * 0.22f, rad, c);
            diamondAt(rad * 1.22f, 2.f, c);
            break;
        }
        return;
    }
    switch (pad) {
    case 0: disc(r, cx, cy, rad, c); break;
    case 1:
        ringShape(r, cx, cy, rad, thick, c);
        disc(r, cx, cy, rad * 0.28f, c);
        break;
    case 2: diamond(r, cx, cy, rad * 0.62f, 0.f, c); break;
    case 3: diamond(r, cx, cy, rad, thick, c); break;
    case 4: triangle(r, cx, cy, rad, c); break;
    case 5: {
        const int side = static_cast<int>(size * 0.8f), x = static_cast<int>(cx) - side / 2, y = static_cast<int>(cy) - side / 2;
        fill(r, x, y, side, side, c);
        fill(r, x + static_cast<int>(thick), y + static_cast<int>(thick), side - 2 * static_cast<int>(thick), side - 2 * static_cast<int>(thick), ground);
        break;
    }
    case 6: {
        const int w = static_cast<int>(size / 5.f), gap = w / 2 + 1, x = static_cast<int>(cx) - (3 * w + 2 * gap) / 2;
        const float heights[3] = {0.55f, 1.f, 0.75f};
        for (int i = 0; i < 3; ++i) {
            const int h = static_cast<int>(size * heights[i]);
            fill(r, x + i * (w + gap), static_cast<int>(cy + rad) - h, w, h, c);
        }
        break;
    }
    default: // a star of four points: two thin diamonds across
        for (int y = static_cast<int>(cy - rad); y <= static_cast<int>(cy + rad); ++y) {
            const float dy = std::fabs(static_cast<float>(y) + 0.5f - cy);
            row(r, cx, y, (rad - dy) * 0.22f + (dy < 2.f ? rad * (1.f - dy / 2.f) : 0.f), c);
        }
        break;
    }
}


} // namespace

PadsScreen::PadsScreen(Session& session) : session_(session), engine_(session.engine), project_(session.project) {}

int PadsScreen::padIndex(Button b) {
    switch (b) {
    // Round the diamond, the buttons and the D-pad the same way (owner, 2026-12-04: "so all the directions match"):
    // the left one first, then the top, the right, the bottom. Y is the face buttons' left, as LEFT is the D-pad's.
    case Button::Y: return 0; // the kick
    case Button::X: return 1; // the snare
    case Button::A: return 2; // the closed hat
    case Button::B: return 3; // the open hat
    case Button::Left: return 4;
    case Button::Up: return 5;
    case Button::Right: return 6;
    case Button::Down: return 7;
    default: return -1;
    }
}

const char* PadsScreen::padKey(int pad) { return pad >= 0 && pad < kPads ? kPadKeys[pad] : ""; }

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
PadSound PadsScreen::padSoundOf(int pad) const { return padSound(setupOf(project_.current()), pad); }

// The track's pads with the song's chord pack (SET's CHORD PACK; the built-in one where the song's is not here).
PadSetup PadsScreen::setupOf(const TrackFields& track) const {
    const ChordPack* pack = session_.packs.empty() ? nullptr : &session_.packs[static_cast<std::size_t>(session_.packIndex())];
    return padSetupOf(project_, track, pack);
}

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
    // CHORDS: the chord is the one CHORD NOTES spreads, from now on (kept with the song; not an edit): its place in the pack.
    if (padPlayOf(track.padPlay) == kPadChords) {
        const int index = padPage(setupOf(track)) * kPadsAPage + pad;
        track.padChord = static_cast<std::int8_t>(index < 127 ? index : 127);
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
    // RECORDING is the pad's own, though (2026-12-06: C held, then Em, lost Em's E and G): a key shared with a pad
    // still held is written again for this pad, from here (its note before ends here), and this pad owns it: only
    // the owner's let-go ends what is written.
    bool owns[kChordNotes] = {};
    for (int k = 0; k < sound.count; ++k) {
        const int pitch = sound.pitches[k];
        owns[k] = true;
        if (sounding(project_.track, pitch, here)) {
            for (int i = 0; i < kPads; ++i) {
                Held& other = held_[i];
                if (i == here || other.button == Button::None || other.track != project_.track) continue;
                for (int j = 0; j < other.count; ++j)
                    if (other.pitches[j] == pitch) other.owns[j] = false;
            }
            session_.padNoteOn(pitch, kPadLevel);
            continue;
        }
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
        for (int k = 0; k < sound.count; ++k) slot->pitches[k] = sound.pitches[k], slot->owns[k] = owns[k];
    }
}

void PadsScreen::releasePad(int slot, Uint32 nowMs) {
    Held& h = held_[slot];
    if (h.button == Button::None) return;
    for (int k = 0; k < h.count; ++k) {
        const int pitch = h.pitches[k];
        // Let go: what this pad wrote ends, however long the pass that saw it (a 100 ms window here once dropped
        // the let-go of a slow pass, and the note stayed a step long).
        if (h.owns[k]) session_.padNoteOff(pitch);
        if (sounding(h.track, pitch, slot)) continue; // another held pad still holds it
        Command c;
        c.type = Command::NoteOff;
        c.track = h.track;
        c.a = pitch;
        c.e = 1;
        engine_.send(c);
    }
    (void)nowMs;
    h = Held();
}

void PadsScreen::onButton(const ButtonEvent& event, const Input& input) {
    const Button b = event.button;
    if (input.held(Button::Select) || b == Button::Select) return; // the App's (combos, SONG)
    if (b == Button::Start) {
        // (SELECT + START turns the handheld off, elsewhere: never seen here, above.) Plays or stops on its press: RECORD
        // is L3's now (owner, 2026-12-05), so there is no hold to wait for, and nothing starts and then stops.
        if (event.down) session_.togglePlay(true);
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
    stick(input);
}

// L3: RECORD, as on the grids (Session::recordKey). An empty track has nothing to write into. A click of the stick
// just before it was the stick tipping as it was pressed in: put back first, so the take is in the octave and
// mode that were chosen.
void PadsScreen::recordKey() {
    if (clicked_.made && clicked_.track == project_.track && nowMs_ - clicked_.atMs <= kClickBeforeL3Ms) {
        TrackData& track = project_.current();
        track.padPlay = clicked_.padPlay, track.padPage = clicked_.padPage, track.padOctave = clicked_.padOctave;
    }
    clicked_.made = false;
    if (project_.current().kind != TrackKind::None) session_.recordKey(true);
}

void PadsScreen::watchStick(const Input& input, Uint32 nowMs) {
    nowMs_ = nowMs;
    const StickAxes s = stickAxes(input.stickX(), input.stickY());
    const float most = std::fabs(s.x) > std::fabs(s.y) ? std::fabs(s.x) : std::fabs(s.y);
    if (most == 0.f) stickArmed_ = true; // back in the middle (the dead zone is Input's)
    if (input.held(Button::L3)) stickArmed_ = false, stickClick_ = false; // pressed in: nothing it tips counts
    stickClick_ = stickArmed_ && most >= kStickFirm;
    if (stickClick_) stickArmed_ = false;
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
    clicked_.made = true, clicked_.track = project_.track, clicked_.atMs = nowMs_;
    clicked_.padPlay = track.padPlay, clicked_.padPage = track.padPage, clicked_.padOctave = track.padOctave;
    if (std::fabs(s.x) >= std::fabs(s.y)) {
        // The walk: NOTES, CHORDS' pages one by one (1-8, 9-16 ...: the pack's), CHORD NOTES; stopping at the ends.
        const PadSetup setup = setupOf(track);
        const int way = s.x > 0.f ? 1 : -1, play = padPlayOf(track.padPlay), page = padPage(setup), pages = padPages(setup);
        const int octave = padOctave(setup); // the octave heard stays the octave kept
        if (play == kPadChords && page + way >= 0 && page + way < pages) {
            track.padPage = static_cast<std::uint8_t>(page + way);
        } else {
            const int to = play == kPadNotes ? (way > 0 ? kPadChords : -1) : play == kPadChords ? (way > 0 ? kPadChordNotes : kPadNotes) : (way > 0 ? -1 : kPadChords);
            if (to < 0) return;
            track.padPlay = static_cast<std::uint8_t>(to);
            if (to == kPadChords) track.padPage = static_cast<std::uint8_t>(way > 0 ? 0 : pages - 1); // in at its near end
        }
        track.padOctave = static_cast<std::int8_t>(octave);
    } else {
        PadSetup setup = setupOf(track);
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
    // The RECORD line (owner, 2026-12-02: "is there any useful information we can put on the RECORD line?"): a red dot
    // before RECORD that beats with the song while it plays (lit on each beat's first step), and where in the cell the
    // pads are writing, BAR 2/4 (the FILL's bar says FILL), left of it where the head line leaves room.
    const float lineY = static_cast<float>(kTopBarH + 8), capH = fonts.small.capHeight();
    float leftOf = static_cast<float>(kScreenW - 8) - fonts.small.width(arm);
    const bool recording = *arm && !session_.frozenLocked(project_.track) && session_.midiRecording();
    if (recording) {
        const bool beat = project_.playing && project_.playStep >= 0 && project_.playStep % 4 == 0;
        const int d = static_cast<int>(capH) - 2;
        leftOf -= static_cast<float>(d) + 6.f;
        fill(r, static_cast<int>(leftOf), static_cast<int>(lineY) + 1, d, d, project_.playing && !beat ? kLine : kStop);
    }
    const int barNow = project_.playing ? project_.cellBarPlaying(project_.track) : -1;
    // Stopped after a take that wrote something: how to take it back (owner, 2026-12-02: "a quick undo recording
    // button"; the take is one step of undo, Session::takeToUndo).
    const bool undoTake = !project_.playing && session_.takeToUndo() && *arm;
    if ((barNow >= 0 && *arm && project_.playScene >= 0) || undoTake) {
        char where[24];
        const int bars = barNow < 0 ? 1 : (track.bars[project_.playScene] < 1 ? 1 : track.bars[project_.playScene]);
        if (undoTake) std::snprintf(where, sizeof where, "SEL+B: UNDO TAKE");
        else if (barNow >= bars) std::snprintf(where, sizeof where, "FILL");
        else std::snprintf(where, sizeof where, "BAR %d/%d", barNow + 1, bars);
        const float w = fonts.small.width(where), x = leftOf - 14.f - w;
        float headEnd = 8.f;
        if (isSynth(track.kind)) {
            char headNow[64];
            padHeadLine(setupOf(track), headNow, sizeof headNow);
            headEnd += fonts.small.width(headNow);
        }
        if (x > headEnd + 14.f) fonts.small.draw(r, x, lineY, where, undoTake ? kBrass : kDim);
    }
    // On a synth track, what the pads play: the PLAY mode, the key (or the chord CHORD NOTES spreads) and the octave.
    const PadSetup setup = setupOf(track);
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
        // The pad's mark, above its words: the top row purple, the D-pad's brass; the ground's colour when held. A drum
        // pad's is its own shape; a melodic pad's an alchemical symbol (owner, 2026-12-04), the track's "random" one for
        // that pad (in CHORDS, for that chord of the pack: a page further on brings others).
        const float cx = rc.x + rc.w / 2.f, markSize = static_cast<float>(rc.h) * 0.2f, markY = rc.y + rc.h * 0.3f;
        const SDL_Color markColour = held ? kBg : (pad < kPadCols ? kPurple : kBrass);
        if (!silent && melodic) {
            const int slot = padPlayOf(setup.play) == kPadChords ? padPage(setup) * kPadsAPage + pad : pad;
            alchemy::draw(r, alchemy::padSymbol(project_.track, slot), cx, markY, static_cast<float>(rc.h) * kSymbolPart, markColour);
        } else if (!silent) {
            padMark(r, pad, cx, markY, markSize, markColour, held ? kTeal : kPanel2);
        }
        const float wordsY = rc.y + rc.h * 0.55f - 6.f;
        if (drums) {
            std::snprintf(text, sizeof text, "%d", pad + 1);
            fonts.small.drawCentered(r, cx, rc.y + 8.f, text, held ? kBg : kDim);
            fonts.medium.drawCentered(r, cx, wordsY, DrumKit::laneName(pad), held ? kBg : kText);
        } else if (!silent) {
            // A key's name ("C4"), or a chord's ("Am") with its keys small under it ("A C E"), or under a key of CHORD
            // NOTES which one of the chord it is ("3RD").
            // (A pack's long name, Ebmaj7#11, at XL: the small letters where the medium would not fit the pad.)
            const Font& nameFont = fonts.medium.width(sound.name) <= static_cast<float>(rc.w - 8) ? fonts.medium : fonts.small;
            nameFont.drawCentered(r, cx, wordsY, sound.name, held ? kBg : kText);
            char under[40] = {};
            if (sound.count > 1) {
                for (int k = 0; k < sound.count; ++k) {
                    if (k) std::strncat(under, "-", sizeof under - std::strlen(under) - 1); // (A-C-E: owner, 2026-12-02)
                    std::strncat(under, keyName(sound.pitches[k]), sizeof under - std::strlen(under) - 1);
                }
            } else {
                std::snprintf(under, sizeof under, "%s", sound.role);
            }
            // A pack's chord of five or six keys may not fit its keys across the pad: then how many notes it has.
            if (sound.count > 1 && fonts.small.width(under) > static_cast<float>(rc.w - 8)) std::snprintf(under, sizeof under, "%d NOTES", sound.count);
            if (under[0]) fonts.small.drawCentered(r, cx, wordsY + 32.f, under, held ? kBg : kDim);
        } else {
            fonts.small.drawCentered(r, rc.x + rc.w / 2.f, rc.y + 8.f, "--", kDim);
        }
        // The button that plays it, as a chip in the row's colour (owner, 2026-12-02: "a little more prominent"): the
        // medium letters on the purple or brass, the ground's colour on it; held, the chip turns the ground's colour.
        {
            const SDL_Color chip = pad < kPadCols ? kPurple : kBrass;
            const float keyW = fonts.medium.width(kPadKeys[pad]), capH = fonts.medium.capHeight();
            const int cw = static_cast<int>(keyW) + 14, ch = static_cast<int>(capH) + 10;
            const int chipX = static_cast<int>(cx) - cw / 2, chipY = rc.y + rc.h - ch - 10;
            fill(r, chipX, chipY, cw, ch, held ? kBg : chip);
            fonts.medium.drawCentered(r, cx, static_cast<float>(chipY + 5), kPadKeys[pad], held ? kTeal : kBg);
        }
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
    // (No hint for the pads themselves: each pad says its button under it. So START's, L3's and the stick's fit at XL.)
    hint("L1/R1", "track");
    hint("START", project_.playing ? "stop" : "play");
    if (*arm) hint("L3", "record"); // (the stick pressed in: owner, 2026-12-05)
    if (melodic) hint("STICK", "mode / octave");
    hints(r, fonts, list, count);
}

} // namespace apotheca
