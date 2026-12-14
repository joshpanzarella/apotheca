#include "song_screen.hpp"
#include "draw_scale.hpp"
#include "smooth_draw.hpp"

#include <algorithm>
#include "instruments.hpp"
#include "lane_feel.hpp"
#include "scales.hpp"
#include "synth_spec.hpp"

#include <cstring>

#include <cmath>
#include <cstdio>

namespace apotheca {

using namespace ui;

namespace {
constexpr Uint32 kDeleteHoldMs = ui::kHoldForGoodMs; // B held this long on a song deletes it

constexpr int kGridTop = 34, kHeadH = 40, kRowH = 44, kRowsTop = kGridTop + kHeadH + 6;
constexpr int kNumberW = 26, kRepeatW = 38, kColumnsLeft = 8 + kNumberW + kRepeatW; // (kRepeatW was 34: the column's word, REPEATS, is 67 wide at LARGE)
// The stick's own rates, where a held D-pad does not run the same thing or it is a value turned (owner, 2026-11-25:
// however far it is pushed; times STICK SPEED, in dt). The rest is twice the held D-pad's pace (ui::stickPerSecond).
constexpr float kSceneTempoPerSecond = 90.f; // L1 held on a repeat count: BPM a second (the drum grid's tempo row's)
constexpr float kSceneStepsPerSecond = 3.f;  // A held on a repeat count, sideways, after the first click: the scene's steps
constexpr float kCellBarsPerSecond = 3.f, kTransposesPerSecond = 2.f; // A held on a cell, after the first: its length, an octave
constexpr float kCellDotR = 1.13f; // SONG's drum dots on the phone: round, the 2 x 2 box's area (batch 8 of docs/plans/iphone-sharp-drawing.md)


// The columns share the width of the screen: few tracks, wide columns. The
// "+ TRACK" column (there until all twelve are used) is one of them, and so is MASTER, last.
} // namespace

const char* const kTrackNames[] = {"(ITS INSTRUMENT)", "DRUMS", "KICK", "SNARE", "HATS", "PERC", "BREAK", "BASS", "SUB", "LEAD", "MELODY", "CHORDS", "PAD",
                                   "KEYS",             "PLUCK", "ARP",  "BELL",  "STRINGS", "BRASS", "ORGAN", "VOX", "FX",  "NOISE", "TEXTURE", "DRONE", "HOOK"};
const int kTrackNameCount = static_cast<int>(sizeof kTrackNames / sizeof kTrackNames[0]);

namespace {
// "+" (the word TRACK went for room, owner 2026-12-05) has a thin column of its own; the tracks and MASTER share the rest.
// MASTER is a head and no cells: no wider than its word needs (owner, 2026-12-05), and no wider than a track's.
constexpr int kAddW = 30, kMasterW = 66;
int columnsRoom(int tracks) { return kScreenW - 8 - kColumnsLeft - (tracks < kNumTracks ? kAddW + 1 : 0); }
int masterWidth(int tracks) {
    const int even = columnsRoom(tracks) / (tracks + 1) - 1; // every column the same
    return even < kMasterW ? even : kMasterW;
}
int columnWidth(int tracks) {
    if (tracks < 1) return masterWidth(tracks);
    return (columnsRoom(tracks) - masterWidth(tracks) - 1) / tracks - 1;
}

} // namespace

void mixLevelWords(int db, char* out, int size) { std::snprintf(out, static_cast<std::size_t>(size), db > 0 ? "+%d DB" : "%d DB", db); }
void mixPanWords(int pan, char* out, int size) {
    if (pan == 0) std::snprintf(out, static_cast<std::size_t>(size), "MIDDLE");
    else std::snprintf(out, static_cast<std::size_t>(size), "%c %d", pan < 0 ? 'L' : 'R', pan < 0 ? -pan : pan);
}

int SongScreen::masterX() const {
    const int tracks = project_.trackCount();
    return kColumnsLeft + tracks * (columnWidth(tracks) + 1) + (addColumn() >= 0 ? kAddW + 1 : 0);
}

SDL_Rect SongScreen::headRect(int track) const {
    const int colW = columnWidth(project_.trackCount());
    if (track == kMasterTrack) return {masterX(), kGridTop, masterWidth(project_.trackCount()), kHeadH};
    return {kColumnsLeft + track * (colW + 1), kGridTop, colW, kHeadH};
}

SongScreen::Place SongScreen::mixCard() const {
    const int colW = columnWidth(project_.trackCount());
    const int x = onMaster_ ? masterX() : kColumnsLeft + column_ * (colW + 1);
    int left = x + (onMaster_ ? masterWidth(project_.trackCount()) : colW) / 2 - kMixCardW / 2;
    if (left < 4) left = 4;
    if (left + kMixCardW > kScreenW - 4) left = kScreenW - 4 - kMixCardW;
    return {left, kGridTop + kHeadH + 3};
}

void SongScreen::mixStep(Button direction) {
    const int track = mixTrack();
    int db = session_.mixDb(track), pan = session_.mixPan(track);
    if (direction == Button::Up) ++db;
    if (direction == Button::Down) --db;
    if (direction == Button::Right) ++pan;
    if (direction == Button::Left) --pan;
    session_.recordMix(track, direction == Button::Up || direction == Button::Down, db, pan); // WRITE (auto-reach)
    session_.setMix(track, db, pan);
    mixTurned_ = true;
}

// The card's FEEL page: A held on a synth track's head, R1 pressed (owner, 2026-12-05; it was X held on the roll's
// TEMPO for a day). Its keys, while A is held:
//   UP / DOWN     which of HUMAN TIME, HUMAN LEVEL, LENGTHS (it stops at each end)
//   LEFT / RIGHT  that one a click: OFF, 10, 25, 50, 75, 100%
//   Y             the dice: a small feel, never what it was
//   B             all three OFF: one step of undo
//   R1            back to LEVEL / PAN (and again to FEEL)
// Letting go of A closes the card; the next hold opens on LEVEL / PAN.
void SongScreen::feelTurn(Button direction) {
    if (!feelHere()) return;
    if (direction == Button::Up || direction == Button::Down) {
        const int to = feelPick_ + (direction == Button::Down ? 1 : -1);
        if (to >= 0 && to < kTrackFeelKinds) feelPick_ = to; // (it stops at each end)
        return;
    }
    TrackFeel feel = project_.tracks[column_].noteFeel;
    std::uint8_t& amount = trackFeelAmount(feel, feelPick_);
    amount = static_cast<std::uint8_t>(feelAmountStep(amount, direction == Button::Right ? 1 : -1));
    session_.setTrackFeel(column_, feel.time, feel.level, feel.lengths);
}

void SongScreen::feelRoll() {
    if (!feelHere()) return;
    const TrackFeel feel = trackFeelDice(project_.tracks[column_].noteFeel, dice_);
    session_.setTrackFeel(column_, feel.time, feel.level, feel.lengths);
}

// The card's DICE page (docs/plans/marbles-plan.md): R1 again from FEEL. Its keys, while A is held, are FEEL's:
//   UP / DOWN     which of SPREAD, BIAS, STEPS, DEJA VU, LENGTH (it stops at each end)
//   LEFT / RIGHT  that one a click (dice_page.hpp, diceStep)
//   Y             a new roll: another seed, so another loop
//   B             all five usual: one step of undo
//   R1            back to LEVEL / PAN
void SongScreen::diceTurn(Button direction) {
    if (!feelHere()) return;
    if (direction == Button::Up || direction == Button::Down) {
        const int to = dicePick_ + (direction == Button::Down ? 1 : -1);
        if (to >= 0 && to < kDiceRows) dicePick_ = to; // (it stops at each end)
        return;
    }
    session_.setNoteDice(column_, diceFirstSeed(project_.tracks[column_].noteDice, diceStep(project_.tracks[column_].noteDice, dicePick_, direction == Button::Right ? 1 : -1), dice_));
}

void SongScreen::diceRoll() {
    if (!feelHere()) return;
    if (session_.frozenLocked(column_)) { session_.say("UNFREEZE FIRST"); return; }
    session_.setNoteDice(column_, diceNewRoll(project_.tracks[column_].noteDice, dice_));
    session_.say("NEW ROLL");
}

// B: all five back to usual (the seed kept), a step of undo of its own; usual already, nothing and no step.
void SongScreen::diceOff() {
    if (!feelHere()) return;
    const NoteDice usual = diceUsual(project_.tracks[column_].noteDice);
    if (usual == project_.tracks[column_].noteDice) return;
    if (session_.frozenLocked(column_)) { session_.say("UNFREEZE FIRST"); return; }
    session_.beginOwnUndoStep();
    session_.setNoteDice(column_, usual);
    session_.endOwnUndoStep();
}

// B: all three back to OFF, a step of undo of its own; at OFF already, nothing and no step.
void SongScreen::feelOff() {
    if (!feelHere() || project_.tracks[column_].noteFeel.atRest()) return;
    if (session_.frozenLocked(column_)) { session_.say("UNFREEZE FIRST"); return; }
    session_.beginOwnUndoStep();
    session_.setTrackFeel(column_, 0, 0, 0);
    session_.endOwnUndoStep();
}

// The stick on the FEEL page (and the DICE page): it clicks, as a choice does. One way a push (the first way it leans); a click at once,
// then at twice the held D-pad's pace (the clicks'), however far it is pushed. Pushed already when the page came:
// nothing until it is let go.
void SongScreen::feelStick(float x, float y, float dt) {
    if (x == 0.f && y == 0.f) {
        feelAxis_ = 0;
        feelSaved_ = 0.f;
        feelWas_ = feelWait_ = false;
        return;
    }
    if (feelWait_) return;
    if (feelAxis_ == 0) feelAxis_ = std::fabs(y) >= std::fabs(x) ? 1 : 2;
    const float push = feelAxis_ == 1 ? -y : x;
    if (push == 0.f) return;
    feelSaved_ += feelWas_ ? stickPerSecond(Pace::Click) * dt : 1.f;
    feelWas_ = true;
    for (; feelSaved_ >= 1.f; feelSaved_ -= 1.f)
        pageTurn(feelAxis_ == 1 ? (push > 0.f ? Button::Up : Button::Down) : (push > 0.f ? Button::Right : Button::Left));
}

void SongScreen::moveCursorTo(int scene, int column) {
    movedThisVisit_ = true;
    onHead_ = onMaster_ = addFromHeads_ = false;
    scene_ = scene < 0 ? 0 : (scene >= kMaxScenes ? kMaxScenes - 1 : scene);
    column_ = column < kRepeatColumn ? kRepeatColumn : (column > lastColumn() ? lastColumn() : column);
    keepInView();
}

void SongScreen::openOnWorkingCell() {
    moveCursorTo(project_.scene, project_.track);
    movedThisVisit_ = false;
}

bool SongScreen::movedToCell(int* track, int* scene) const {
    if (!movedThisVisit_ || !onCell() || onHead_) return false;
    *track = column_;
    *scene = scene_;
    return true;
}

// The scenes from `from` on are one place further down the song (by = 1) or back up it (-1).
void SongScreen::scenesMoved(int from, int by) {
    // The copied cell goes with its scene, as the scene copy does (Session::scenesMoved): the copy is a snapshot,
    // only its brass mark and R1's "clear" move (G23 review, 2026-11-25: the copy went, so a cell copied before
    // a NEXT SCENE copied again where it should paste). Its scene fallen off the end, the copy goes.
    if (cellCopied_ && sceneFallsOff(copyScene_, from, by)) cellCopied_ = false, cellCopy_.has = false;
    copyScene_ = movedScene(copyScene_, from, by);
    // A paste waiting for R1's let go lands on the cell or scene R1 went down on, where it is now.
    cellPasteScene_ = movedScene(cellPasteScene_, from, by);
    scenePaste_ = movedScene(scenePaste_, from, by);
    if (scene_ < from || scene_ + by < 0 || scene_ + by >= kMaxScenes) return;
    scene_ += by;
    keepInView();
}

void SongScreen::moveCursor(Button direction, bool pressed) {
    if (listing_) {
        // A press of the D-pad at either end goes round to the other; a run (held, or the stick) stops there (G35).
        int& cursor = revsOpen_ ? revCursor_ : listCursor_;
        const int last = static_cast<int>(revsOpen_ ? revs_.size() + kRevsFirst - 1 : songs_.size());
        if (direction == Button::Up || direction == Button::Down) cursor = ui::listStep(cursor, direction == Button::Down ? 1 : -1, last + 1, pressed);
        return;
    }
    if (choosing_) {
        // Round the ends on every move, a press, a held run (G08) or the stick (G35 left this list going round).
        const int count = offeredInstrumentCount(); // (a phone-only kind only where it is offered: instruments.hpp)
        if (direction == Button::Up) choice_ = (choice_ + count - 1) % count;
        if (direction == Button::Down) choice_ = (choice_ + 1) % count;
        return;
    }
    movedThisVisit_ = true; // (G46: a tab off SONG takes the cell it is on now)
    // MASTER, the head at the right-hand end: back left to + TRACK, or the last track's head.
    if (onMaster_) {
        if (direction == Button::Left) {
            if (addColumn() >= 0) moveCursorTo(scene_, addColumn()), addFromHeads_ = true;
            else {
                onMaster_ = false;
                onHead_ = true;
                column_ = project_.trackCount() - 1;
            }
        }
        return;
    }
    // Up from the top scene is the track's head: its name. R1 there types a new one.
    if (onHead_) {
        if (direction == Button::Down) onHead_ = false;
        // Along the heads. Off either end is what is drawn beside them: + TRACK on the right
        // (when there is room for another track), the PLAYS column on the left.
        if (direction == Button::Left) {
            if (column_ > 0) --column_;
            else moveCursorTo(scene_, kRepeatColumn);
        }
        if (direction == Button::Right) {
            if (column_ + 1 < project_.trackCount()) ++column_;
            else if (addColumn() >= 0) moveCursorTo(scene_, addColumn()), addFromHeads_ = true;
            else moveToMaster(); // twelve tracks: no + TRACK between
        }
        return;
    }
    // Right of + TRACK (drawn at the heads' height) is MASTER.
    if (direction == Button::Right && column_ == addColumn()) {
        moveToMaster();
        return;
    }
    // Left of + TRACK, come to from the heads (MASTER or the last head): back along the heads, not down into
    // the last track's cell (owner, 2026-11-14). Come to from a cell, left goes back to that cell's row.
    if (direction == Button::Left && column_ == addColumn() && addFromHeads_ && project_.trackCount() > 0) {
        onHead_ = true;
        column_ = project_.trackCount() - 1;
        addFromHeads_ = false;
        return;
    }
    // Only by a press of the D-pad: the stick, or a held D-pad, running up the scenes stops at the top one.
    if (direction == Button::Up && scene_ == 0 && onCell() && pressed) {
        onHead_ = true;
        return;
    }
    if (direction == Button::Up) moveCursorTo(scene_ - 1, column_);
    if (direction == Button::Down) moveCursorTo(scene_ + 1, column_);
    if (direction == Button::Left) moveCursorTo(scene_, column_ - 1);
    if (direction == Button::Right) moveCursorTo(scene_, column_ + 1);
}

// TRANSPOSE: the cell's notes and chords `by` semitones (Session::transposeCell), said in the box above the bar.
void SongScreen::transpose(int by) {
    turned_ = true; // (letting go of A does not open the cell)
    const Session::Transposed done = session_.transposeCell(column_, scene_, by);
    char text[48];
    if (done == Session::kTransposed) {
        transposed_ += by;
        std::snprintf(text, sizeof text, "%s %+d SEMITONE%s", transposed_ == 0 ? "BACK:" : "MOVED", transposed_, transposed_ == 1 || transposed_ == -1 ? "" : "S");
        if (transposed_ == 0) std::snprintf(text, sizeof text, "BACK WHERE IT WAS");
    } else if (done == Session::kOutOfRange) {
        std::snprintf(text, sizeof text, "NO ROOM: C0 TO C8 ONLY");
    } else if (done == Session::kLocked) {
        std::snprintf(text, sizeof text, "UNFREEZE FIRST");
    } else {
        std::snprintf(text, sizeof text, "%s", project_.tracks[column_].kind == TrackKind::Drums ? "DRUMS DO NOT TRANSPOSE" : "NO NOTES TO MOVE");
    }
    session_.say(text);
}

// A cell's length: 1, 2, 4 or 8 bars. One step along that row each time.
void SongScreen::stepBars(int by) {
    static const int lengths[4] = {1, 2, 4, 8};
    int now = 0;
    for (int i = 0; i < 4; ++i)
        if (lengths[i] <= project_.tracks[column_].bars[scene_]) now = i;
    const int to = now + by;
    if (to < 0 || to > 3) return;
    session_.setCellBars(column_, scene_, lengths[to]);
}

void SongScreen::stepSceneTempo(int scene, int by) {
    const float from = project_.sceneTempo[scene] > 0.f ? project_.sceneTempo[scene] : project_.tempo;
    session_.setSceneTempo(scene, from + by);
    char text[48];
    std::snprintf(text, sizeof text, "SCENE TEMPO %d", static_cast<int>(project_.sceneTempo[scene]));
    session_.say(text);
}

void SongScreen::stepSceneMeter(int scene, int by) {
    session_.setSceneMeter(scene, project_.meterOf(scene) + by);
    char text[48];
    std::snprintf(text, sizeof text, "%d STEPS IN A BAR", project_.meterOf(scene));
    session_.say(text);
}

// The strip's bar, X held on the scene's repeats: its tempo a beat (from the scene's, first), its
// meter a step (from the scene's), each stopping at its end; X + B back to following the scene.
void SongScreen::stepBarTempo(int scene, int bar, int by) {
    const float from = project_.barTempo[scene][bar] > 0.f ? project_.barTempo[scene][bar]
                     : project_.sceneTempo[scene] > 0.f     ? project_.sceneTempo[scene]
                                                            : project_.tempo;
    session_.setBarTempo(scene, bar, from + by);
    char text[48];
    std::snprintf(text, sizeof text, "BAR %d TEMPO %d", bar + 1, static_cast<int>(project_.barTempo[scene][bar]));
    session_.say(text);
}

void SongScreen::stepBarMeter(int scene, int bar, int by) {
    const int to = project_.barMeterOf(scene, bar) + by;
    if (to < 1 || to > kSteps) return; // (following the scene again is X + B's)
    session_.setBarMeter(scene, bar, to);
    char text[48];
    std::snprintf(text, sizeof text, "BAR %d: %d STEPS", bar + 1, project_.barMeterOf(scene, bar));
    session_.say(text);
}

void SongScreen::clearBarTiming(int scene, int bar) {
    session_.setBarTempo(scene, bar, 0.f);
    session_.setBarMeter(scene, bar, 0);
    char text[48];
    std::snprintf(text, sizeof text, "BAR %d FOLLOWS THE SCENE", bar + 1);
    session_.say(text);
}

// A or L1 held on a repeat count: the stick does what the D-pad does there (gesture audit G14, 2026-11-24),
// one job a push, however far it is pushed (owner, 2026-11-25). A: up / down the repeat count (at twice the
// held D-pad's pace, the cursor's), left / right the scene's steps (a click at once, then kSceneStepsPerSecond:
// a held D-pad does not run them). L1: up / down the scene's own tempo (a beat at a time, as fast as the drum
// grid's tempo row), left / right the steps in its bars (a click at once, then twice the held D-pad's pace).
void SongScreen::repeatStick(float x, float y, float dt) {
    if (x == 0.f && y == 0.f) repeatAxis_ = RepeatAxis::None;
    else if (repeatAxis_ == RepeatAxis::None) repeatAxis_ = std::fabs(y) >= std::fabs(x) ? RepeatAxis::UpDown : RepeatAxis::Sideways;
    const bool tempo = !holding_; // (L1 held, not A)
    if (repeatAxis_ == RepeatAxis::UpDown) {
        const float push = -y;
        saved_ += stickWay(push) * (tempo ? kSceneTempoPerSecond : stickPerSecond(Pace::Cursor)) * dt;
        for (; saved_ >= 1.f; saved_ -= 1.f) {
            if (tempo) stepSceneTempo(scene_, 1);
            else setRepeats(project_.repeats[scene_] + 1), turned_ = true;
        }
        for (; saved_ <= -1.f; saved_ += 1.f) {
            if (tempo) stepSceneTempo(scene_, -1);
            else setRepeats(project_.repeats[scene_] - 1), turned_ = true;
        }
    } else {
        saved_ = 0.f;
    }
    if (repeatAxis_ != RepeatAxis::Sideways || x == 0.f) {
        repeatSideSaved_ = 0.f, repeatSideWas_ = false;
    } else {
        repeatSideSaved_ += repeatSideWas_ ? (tempo ? stickPerSecond(Pace::Cursor) : kSceneStepsPerSecond) * dt : 1.f;
        repeatSideWas_ = true;
        for (; repeatSideSaved_ >= 1.f; repeatSideSaved_ -= 1.f) {
            const int by = x > 0.f ? 1 : -1;
            if (tempo) stepSceneMeter(scene_, by);
            else session_.setSceneSteps(scene_, project_.sceneSteps(scene_) + by), turned_ = true;
        }
    }
    stickX_ = stickY_ = 0.f;
    stickWasX_ = stickWasY_ = false;
}

void SongScreen::setRepeats(int count) {
    count = count < 1 ? 1 : (count > kMaxRepeats ? kMaxRepeats : count);
    if (count == project_.repeats[scene_]) return;
    project_.repeats[scene_] = count;
    session_.noteEdit(); // a step of undo
    Command c;
    c.type = Command::SetSceneRepeats;
    c.scene = scene_;
    c.a = count;
    session_.engine.send(c);
}

void SongScreen::clearCell(int track, int scene) {
    if (session_.frozenLocked(track)) { session_.say("UNFREEZE FIRST"); return; }
    // Already empty: nothing to do, and no step of undo that does nothing. (Read through a const track:
    // a scene with no pieces is not given any.)
    const TrackData& seen = project_.tracks[track];
    bool any = seen.bars[scene] != 1 || seen.fill[scene] != kFillNone;
    if (!any && seen.holdsPieces(scene)) {
        for (int bar = 0; bar < kMaxBars && !any; ++bar) any = !seen.drums[scene][bar].empty() || !seen.notes[scene][bar].empty();
        for (const auto& lane : seen.automation[scene])
            for (float v : lane) any = any || v >= 0.f;
    }
    if (!any) return;
    // A step of undo of its own (review 2026-11-23: a cell that was not the one open was emptied with
    // none: the cell's mark only watches the open cell, and the image sent is no edit).
    session_.beginOwnUndoStep();
    TrackData& t = project_.tracks[track];
    // Every bar of it, and it is one bar long again. Its automation goes too: an emptied cell
    // must not keep running lanes (as Session::clearScene).
    t.bars[scene] = 1;
    t.fill[scene] = kFillNone; // (its FILL too: an emptied cell has none)
    if (track == project_.track && scene == project_.scene) project_.bar = 0;
    if (t.kind == TrackKind::Drums) {
        for (DrumPattern& bar : t.drums[scene]) bar = DrumPattern();
    } else if (isSynth(t.kind)) {
        for (NotePattern& bar : t.notes[scene]) bar = NotePattern();
    }
    session_.clearAutomation(track, scene, -1);
    session_.sendTrackImage(track); // patterns and automation, in one piece (as pasteBar)
    session_.endOwnUndoStep();
}

void SongScreen::copyCell(const CellCopy& from, int toTrack, int toScene) {
    TrackData& to = project_.tracks[toTrack];
    if (!pasteKindsFit(from.kind, to.kind)) return; // a drum bar cannot go on a synth
    to.bars[toScene] = from.bars; // the whole cell: its length and every bar, its FILL with them
    to.fill[toScene] = from.fill;
    if (toTrack == project_.track && toScene == project_.scene) project_.bar = 0;
    if (to.kind == TrackKind::Drums) {
        for (int bar = 0; bar < kMaxBars; ++bar) to.drums[toScene][bar] = from.drums[bar];
    } else if (isSynth(to.kind)) {
        for (int bar = 0; bar < kMaxBars; ++bar) to.notes[toScene][bar] = from.notes[bar];
    }
    // Its automation with it (as pasteBar's): the destination's stale lanes go first.
    session_.clearAutomation(toTrack, toScene, -1);
    for (int lane = 0; lane < kAutoLanes; ++lane)
        for (int step = 0; step < kAutoSteps; ++step)
            if (from.automation[lane][step] >= 0.f) to.automation[toScene][lane][step] = from.automation[lane][step];
    session_.sendTrackImage(toTrack); // patterns and automation, in one piece (as pasteBar)
}

void SongScreen::rememberCellClip() {
    cellBeforeCopy_->copied = cellCopied_;
    cellBeforeCopy_->copy = cellCopy_;
    cellBeforeCopy_->track = copyTrack_;
    cellBeforeCopy_->scene = copyScene_;
    ++cellCopies_;
}

void SongScreen::takeBackCellCopy() {
    cellCopied_ = cellBeforeCopy_->copied;
    cellCopy_ = cellBeforeCopy_->copy;
    copyTrack_ = cellBeforeCopy_->track;
    copyScene_ = cellBeforeCopy_->scene;
}

void SongScreen::pasteCellHere(int toTrack, int toScene) {
    if (!cellCopy_.has) return; // armed, then the copy went (tracks came or went mid-hold)
    if (session_.frozenLocked(toTrack)) { session_.say("UNFREEZE FIRST"); return; }
    if (!pasteKindsFit(cellCopy_.kind, project_.tracks[toTrack].kind)) {
        session_.say("NO PASTE: OTHER KIND"); // the copy is kept: it pastes elsewhere
        return;
    }
    session_.beginOwnUndoStep();
    copyCell(cellCopy_, toTrack, toScene);
    // Spent: a paste clears the copy and its brass mark, so the next R1 copies afresh, wherever the cursor is
    // (the owner, 2026-11-25, reversing gesture audit G23's kept copy: "you don't have to go all the way
    // back to the thing you originally copied").
    cellCopied_ = false;
    cellCopy_.has = false;
    session_.endOwnUndoStep();
    session_.say("CELL PASTED");
}

void SongScreen::openRevList() {
    revsOpen_ = true;
    revs_ = session_.revs();
    revCursor_ = 0;
}

void SongScreen::armTrackHold() {
    trackHold_ = true;
    trackHoldTimed_ = false;
    trackHoldPart_ = 0.f;
    trackHoldColumn_ = column_;
    trackHoldScene_ = scene_;
    trackHoldOnHead_ = onHead_;
}

void SongScreen::dropTrackHold(bool tap) {
    // B's quiet half second is a tap of B, however it ends: B let go, the cursor moved (the D-pad, the stick),
    // any other press (B, DOWN, B, DOWN down a column with two thumbs: the next press comes before B's let go).
    // Not A: A pressed while B is down calls the delete off and keeps the cell (owner, 2026-11-14). Once the
    // bar shows, giving up changes nothing.
    if (trackHold_ && tap && trackHoldPart_ <= 0.f && !trackHoldOnHead_ && trackHoldColumn_ < project_.trackCount())
        clearCell(trackHoldColumn_, trackHoldScene_);
    trackHold_ = false, trackHoldPart_ = 0.f;
}

void SongScreen::onButton(const ButtonEvent& event, const Input& input) {
    const Button b = event.button;
    // B kept held on a track: any other press calls its delete off, as on FX (and A's is then no tap: below).
    const bool deleteCalledOff = event.down && b != Button::B && trackHold_ && input.held(Button::B);
    if (event.down && b != Button::B) dropTrackHold(b != Button::A); // (before the bar, a tap of B: the cell is emptied first)
    if (event.down && b != Button::L1 && input.held(Button::L1)) l1DownHead_ = false; // L1 put to another use: let go, it freezes nothing

    // SELECT, pressed and let go with nothing else in between, opens and
    // closes the list of songs. (SELECT with START is "quit", elsewhere.)
    if (b == Button::Select) {
        if (event.down) {
            selectAlone_ = true;
        } else if (selectAlone_ && !choosing_) {
            listing_ = !listing_;
            revsOpen_ = false;
            savedRev_ = 0;
            if (listing_) {
                session_.saveNow(); // so a song made a moment ago is in its own list
                songs_ = session_.songNames();
                listCursor_ = 0;
            }
        }
        return;
    }
    if (event.down) selectAlone_ = false;

    if (listing_) {
        listButton(event, input);
        return;
    }

    if (choosing_) {
        choosingButton(event, input);
        return;
    }

    if (xOnRepeat_ && event.down && (b == Button::L1 || b == Button::R1)) { // the picked bar's meter, a step
        stepBarMeter(scene_, barPick_, b == Button::R1 ? 1 : -1);
        return;
    }
    if (xOnRepeat_ && b == Button::A) return; // A does nothing in the strip (no hold armed)
    if (xOnRepeat_ && b == Button::B) {       // X + B empties the picked bar, as it empties what X shows
        if (event.down) clearBarTiming(scene_, barPick_);
        return;
    }
    if (mixerButton(event, input, deleteCalledOff)) return;
    if (headButton(event, input)) return;
    if (b == Button::A) {
        aButton(event, deleteCalledOff);
        return;
    }
    // On a track: Y mutes it and X solos it, each a tap, at once, playing or not (owner, 2026-11-15: solo was
    // L1 held, and "Y for mute is just a one tap"). X does not hear the track here: its DEVICE page does.
    // L1 does nothing on a track.
    if (onCell() && event.down && !holding_ && (b == Button::X || b == Button::Y)) {
        if (b == Button::Y) session_.setMuted(column_, !project_.tracks[column_].muted);
        if (b == Button::X) session_.setSolo(column_, !project_.tracks[column_].solo);
        return;
    }
    if (b == Button::X && !onCell()) {
        // X on a repeat count: held, the scene's bars' own tempo and meter (the strip). Not with
        // another hold: A or L1 already held keep their job. Anywhere else X does nothing, as ever.
        xOnRepeat_ = event.down && column_ == kRepeatColumn && !onSongEnd() && !holding_ && !input.held(Button::L1);
        if (event.down && xOnRepeat_) {
            dropTrackHold(false); // (as any other press: a B held somewhere is called off)
            sceneHold_ = false;
            sceneHoldPart_ = 0.f;
            if (barPick_ >= project_.sceneBars(scene_)) barPick_ = project_.sceneBars(scene_) - 1;
            if (barPick_ < 0) barPick_ = 0;
        }
        return;
    }
    if (b == Button::R1) {
        r1Button(event);
        return;
    }
    // B let go on a cell before its bar began to fill: a tap, and the cell B went down on is emptied (the
    // cursor may have left it this frame, even for the REPEATS box: so this comes first). Let go later:
    // nothing, so a delete given up changes nothing.
    if (b == Button::B && !event.down && trackHold_) {
        dropTrackHold(true);
        return;
    }
    if (b == Button::B && !input.held(Button::A) && column_ == kRepeatColumn && !onSongEnd()) {
        // On a repeat count: the press arms the hold (update() empties the scene at half a second, G29),
        // and letting go first is a tap back to 1. Above the early return for a let go, as R1's paste.
        // With L1 held it puts the scene's own tempo back to the song's instead.
        if (event.down && l1OnRepeat_) {
            session_.setSceneTempo(scene_, 0.f);
            session_.setSceneMeter(scene_, kSteps);
            session_.say("TEMPO FOLLOWS THE SONG, 16 STEPS");
            return;
        }
        if (event.down) {
            sceneHold_ = true;
            sceneHoldTimed_ = false;
            sceneHoldScene_ = scene_;
        } else if (sceneHold_ && scene_ == sceneHoldScene_) {
            setRepeats(1);
        }
        return;
    }
    if (!event.down) {
        if (b == repeating_) repeating_ = Button::None;
        return;
    }

    if (isDirection(b)) {
        directionButton(b);
        return;
    }
    if (b == Button::B && !input.held(Button::A)) {
        // On a cell the press arms the hold: kept held, it deletes the whole track (update()); let go
        // before the bar begins, it is a tap and empties the cell (above).
        if (onCell()) armTrackHold();
        else if (onSongEnd()) session_.setSongEnd(kSongLoop); // back to the usual
        // (A repeat count returns earlier, above: a tap back to 1, a hold the whole scene.)
    } else if (b == Button::Start && !input.held(Button::Select)) {
        playFromCursor();
    }
}

// The list of songs is open (SELECT), and its revs.
void SongScreen::listButton(const ButtonEvent& event, const Input& input) {
    const Button b = event.button;
    if (!event.down) {
        if (b == repeating_) repeating_ = Button::None;
        // B let go before the second was up: only a tap. It closes the list.
        if (b == Button::B && bHeld_) {
            bHeld_ = false;
            listing_ = false;
        }
        return;
    }
    bHeld_ = false; // any other press calls a held B off
    if (b == Button::Start && !input.held(Button::Select)) { // play / stop with the list open, as everywhere (SEL + START quits)
        playFromCursor();
        return;
    }
    if (isDirection(b)) {
        moveCursor(b, true); // (a press: round the ends)
        repeating_ = b;
        repeat_.restart();
    }
    if (b == Button::L1) {
        session_.toggleTransfer(lastMs_ * 2654435761u + 12345u); // files over WiFi, on or off
        return;
    }
    if (b == Button::Y) {
        // Anywhere in the list: keep the song as it is now. (Y, not X: X hears, everywhere.)
        savedRev_ = session_.saveRev();
        if (revsOpen_) openRevList();
        return;
    }
    if (revsOpen_) {
        if (b == Button::B) revsOpen_ = false; // back to the songs
        if (b == Button::A && revCursor_ == 0) {
            savedRev_ = session_.saveRev();
            openRevList();
        } else if (b == Button::A && revCursor_ == kNewNameRow) {
            // Another two words; again for another (the revs go with it). The songs behind say it too.
            const std::string renamed = session_.renameSong();
            songs_ = session_.songNames();
            for (std::size_t i = 0; i < songs_.size(); ++i)
                if (songs_[i] == renamed) listCursor_ = static_cast<int>(i) + 1;
        } else if (b == Button::A) {
            // THE LOADING MARK: a rev with long recordings is drawn LOADING SONG first, and opened on the next pass.
            const int rev = revs_[static_cast<std::size_t>(revCursor_ - kRevsFirst)];
            session_.loadWithMark("SONG", session_.revLoadMs(rev), [this, rev] {
                if (!session_.openRev(rev)) return;
                listing_ = revsOpen_ = false;
                scene_ = column_ = top_ = 0;
                cellCopied_ = false; // another song: its cells are gone with the old one
                cellCopy_.has = false;
            });
        }
        return;
    }
    if (b == Button::B) {
        // On a song: held for a second it deletes; let go sooner it closes.
        if (listCursor_ > 0) {
            bHeld_ = true;
            bDownAt_ = 0; // update() starts the clock, on its own time
            bRow_ = listCursor_;
        } else {
            listing_ = false;
        }
    }
    if (b == Button::A) {
        if (listCursor_ > 0 && songs_[static_cast<std::size_t>(listCursor_ - 1)] == session_.songName()) {
            openRevList(); // the song that is open: its revs
            return;
        }
        // Not made or not opened (the song open could not be saved: said; or the file would not
        // read): the list stays, and so does the song.
        const auto went = [this] {
            listing_ = false;
            scene_ = column_ = top_ = 0; // a different song: start at its top
            cellCopied_ = false;         // ...and its copied cell is gone with the old one
            cellCopy_.has = false;
        };
        if (listCursor_ == 0) {
            if (session_.newSong()) went(); // (a new song reads nothing: never long)
            return;
        }
        // THE LOADING MARK: a song with long recordings (or many voices to make) is drawn LOADING SONG first, and
        // opened on the next pass (Session::loadWithMark); a short one at once, as before.
        const std::string name = songs_[static_cast<std::size_t>(listCursor_ - 1)];
        session_.loadWithMark("SONG", session_.songLoadMs(name), [this, name, went] {
            if (session_.openSong(name)) went();
        });
    }
    return;
}

// The list of instruments is open.
void SongScreen::choosingButton(const ButtonEvent& event, const Input& input) {
    const Button b = event.button;
    if (!event.down) {
        if (b == repeating_) repeating_ = Button::None;
        return;
    }
    if (b == Button::Start && !input.held(Button::Select)) playFromCursor(); // as everywhere (SEL + START quits)
    if (isDirection(b)) {
        moveCursor(b, true); // (a press: round the ends)
        repeating_ = b; // held, it runs on at the list's pace (update())
        repeat_.restart();
    }
    if (b == Button::A || b == Button::B) repeating_ = Button::None; // (the list closes: a direction still held does not run on over the cells)
    if (b == Button::B) choosing_ = false;
    if (b == Button::A) {
        choosing_ = false;
        if (changing_ >= 0) {
            // Another instrument for a track that is there. The song goes to the engine again, every recording read
            // again: THE LOADING MARK first where that is long (Session::loadWithMark).
            const int track = changing_;
            const TrackKind kind = offeredInstrument(choice_).kind;
            session_.loadWithMark("", session_.projectLoadMs(project_), [this, track, kind] { session_.setTrackKind(track, kind); });
        } else if (session_.addTrack(offeredInstrument(choice_).kind)) {
            moveCursorTo(scene_, project_.trackCount() - 1); // onto the new track
        }
    }
}

// A held on a head (a track's or MASTER's), and what it leaves to the other buttons. True when the press was the mixer's.
bool SongScreen::mixerButton(const ButtonEvent& event, const Input& input, bool deleteCalledOff) {
    const Button b = event.button;
    // The mixer: A held on a head (a track's, or MASTER's). The directions turn its level (up, down) and
    // its pan (left, right); B puts both back to the usual. A let go having turned nothing is a tap:
    // on a track's head that opens the list of instruments, to change this track's.
    if ((onHead_ || onMaster_) && b == Button::A) {
        if (event.down) {
            mixing_ = true;
            mixTurned_ = deleteCalledOff; // A pressed while B was deleting the track calls the delete off (above), and is no tap
            mixSavedDb_ = mixSavedPan_ = 0.f;
            mixShown_ = mixTimed_ = false;
        } else {
            if (mixing_ && !mixTurned_ && !mixShown_ && onHead_ && !input.held(Button::R1)) { // a tap: let go before the card came up (R1 held: naming or duplicating is on its way, not this)
                choosing_ = true;
                changing_ = column_;
                for (int i = 0; i < offeredInstrumentCount(); ++i)
                    if (offeredInstrument(i).kind == project_.tracks[column_].kind) choice_ = i;
            }
            mixing_ = false;
            mixFeel_ = mixDice_ = false; // (every hold opens on LEVEL / PAN; update() does it too, a frame late)
        }
        return true;
    }
    // R1 with A held: on a synth track's head it turns the card to the track's FEEL page, its DICE page and back to
    // LEVEL / PAN; on a drum track's or MASTER nothing. Its let go is the card's too, so it never names the track
    // (headButton is not reached).
    if (mixing_ && b == Button::R1) {
        if (event.down) {
            mixTurned_ = true; // (letting go of A is no tap)
            if (feelHere()) {
                const bool toDice = mixFeel_;
                mixFeel_ = !mixFeel_ && !mixDice_;
                mixDice_ = toDice;
                mixSavedDb_ = mixSavedPan_ = 0.f;
                feelSaved_ = 0.f, feelWas_ = false, feelAxis_ = 0;
                feelWait_ = input.stickX() != 0.f || input.stickY() != 0.f; // (a push already there turns nothing)
                repeating_ = Button::None;
            }
        }
        return true;
    }
    if (mixing_ && onPage() && b == Button::Y) {
        if (event.down) mixDice_ ? diceRoll() : feelRoll();
        return true;
    }
    if (mixing_ && isDirection(b)) {
        if (event.down) {
            if (onPage()) pageTurn(b);
            else mixStep(b);
            repeating_ = b;
            repeat_.restart();
        } else if (b == repeating_) {
            repeating_ = Button::None;
        }
        return true;
    }
    if (mixing_ && b == Button::B) {
        if (event.down && onPage()) mixDice_ ? diceOff() : feelOff();
        else if (event.down) session_.resetMix(mixTrack()), mixTurned_ = true; // back to the usual: 0 DB, the middle (and its automation in the cell cleared)
        return true;
    }
    // Any other button with A held on a head: letting go of A is then no tap (no instrument list),
    // and only START does its job (Y and X would mute or solo the track under the card). (Y opened LEVEL's lane from
    // here for a day, auto-join; fx-mix, owner 2026-12-02, put LEVEL and PAN on FX, where a tap of A opens their
    // lanes as on any knob, and Y does nothing here again.)
    if (mixing_ && event.down) mixTurned_ = true;
    if (mixing_ && b != Button::Start) return true;
    if (onMaster_ && (b == Button::B || b == Button::R1)) return true; // nothing to empty, delete or change there
    return false;
}

// On a track's head: L1 + R1 duplicates it, B held deletes it, R1 names it. True when the press was the head's.
bool SongScreen::headButton(const ButtonEvent& event, const Input& input) {
    const Button b = event.button;
    // DUPLICATE A TRACK: L1 held on its head, R1 pressed and let go.
    // L1 tapped on a head (down and up there, nothing in between): it freezes (or, frozen, unfreezes).
    if (b == Button::L1 && !mixing_) {
        l1OnHead_ = event.down && onHead_;
        l1OnRepeat_ = event.down && column_ == kRepeatColumn && !onSongEnd();
        if (l1OnRepeat_) saved_ = 0.f, repeatAxis_ = RepeatAxis::None; // a new hold: a new choice of job for the stick
        if (event.down) {
            l1DownHead_ = onHead_ && !onMaster_;
            l1DownColumn_ = column_;
        } else {
            if (l1DownHead_ && onHead_ && !onMaster_ && column_ == l1DownColumn_ && column_ >= 0 && column_ < project_.trackCount() && !dupArmed_ && !nameArmed_) {
                if (session_.freezeTrack() == column_) session_.stopFreeze(); // under way: called off (as a bounce, silently)
                else session_.toggleFreeze(column_);
            }
            l1DownHead_ = false;
            dupArmed_ = false;
        }
        return true;
    }
    if (onHead_ && b == Button::R1 && l1OnHead_ && input.held(Button::L1)) {
        if (event.down) {
            dupArmed_ = true;
        } else if (dupArmed_) {
            dupArmed_ = false;
            // (The song goes to the engine again, every recording read again: THE LOADING MARK first where that is long.)
            const int column = column_;
            session_.loadWithMark("", session_.projectLoadMs(project_), [this, column] {
                const int made = session_.duplicateTrack(column);
                char text[48];
                if (made >= 0) {
                    std::snprintf(text, sizeof text, "TRACK %d: COPY OF %d", made + 1, made);
                    moveCursorTo(scene_, made);
                    onHead_ = true;
                } else {
                    std::snprintf(text, sizeof text, "NO ROOM: %d TRACKS", kNumTracks);
                }
                session_.say(text);
            });
        }
        return true;
    }
    if (onHead_ && (b == Button::B || b == Button::R1)) {
        // On a track's head: B held deletes the track, as it does on a cell; a tap of it empties nothing here.
        if (b == Button::B && event.down && !input.held(Button::A)) armTrackHold();
        // R1: its name. It happens when R1 is LET GO (as DUPLICATE A TRACK's: on the way to a
        // panic nothing is named), if the cursor never left the heads meanwhile. The keyboard is on
        // the SET tab; it comes back here.
        if (b == Button::R1 && !mixing_) {
            if (event.down) nameArmed_ = true;
            else if (nameArmed_) {
                nameArmed_ = false;
                project_.track = column_;
                session_.wantTrackName = true;
                session_.view = View::Settings;
            }
        }
        return true;
    }
    return false;
}

// A on a cell (held: its bars; tapped: open it), + TRACK, AT END or a repeat count.
void SongScreen::aButton(const ButtonEvent& event, bool deleteCalledOff) {
    if (event.down) {
        if (onCell()) {
            // Held, the stick sets how many bars long it is. Let go
            // without doing that, and it opens. (Pressed while B was deleting the track, it calls the delete off and opens nothing.)
            holding_ = true;
            turned_ = deleteCalledOff;
            saved_ = 0.f;
            savedY_ = 0.f, stickWasYHeld_ = false;
            transposed_ = 0;
        } else if (column_ == addColumn()) {
            choosing_ = true;
            changing_ = -1;
            choice_ = 1; // Phazed: the likelier second track
        } else if (onSongEnd()) {
            session_.setSongEnd(project_.songEnd == kSongStop ? kSongLoop : kSongStop); // at once; nothing held
        } else if (column_ == kRepeatColumn) {
            holding_ = true;
            turned_ = false;
            saved_ = 0.f;
            repeatAxis_ = RepeatAxis::None; // a new hold: a new choice of job for the stick
        }
    } else {
        if (holding_ && !turned_ && onCell()) {
            project_.track = column_;
            project_.scene = scene_;
            project_.bar = 0;
            session_.view = View::Pattern;
        } else if (holding_ && !turned_) {
            // A plain tap on a repeat count: 1, 2, 4, 8, and round again.
            const int now = project_.repeats[scene_];
            setRepeats(now < 2 ? 2 : now < 4 ? 4 : now < 8 ? 8 : 1);
        }
        holding_ = false;
    }
}

// R1: copy, clear or paste a cell or a scene.
void SongScreen::r1Button(const ButtonEvent& event) {
    if (event.down && onCell() && cellCopied_ && copyTrack_ == column_ && copyScene_ == scene_) {
        // The copied cell again: the copy is cleared.
        rememberCellClip();
        cellCopied_ = false;
        cellCopy_.has = false;
        session_.say("COPY CLEARED");
    } else if (event.down && onCell() && !cellCopied_) {
        // COPY A CELL, as a scene is copied: nothing copied, and it copies now. A snapshot:
        // edits after COPY never leak into the paste (as a scene copy's).
        const TrackData& from = project_.tracks[column_];
        rememberCellClip();
        copyTrack_ = column_;
        copyScene_ = scene_;
        cellCopy_.has = true;
        cellCopy_.kind = from.kind;
        cellCopy_.bars = from.bars[scene_];
        cellCopy_.fill = from.fill[scene_]; // (its FILL, kept in its eighth bar, comes with every bar)
        for (int bar = 0; bar < kMaxBars; ++bar) {
            cellCopy_.drums[bar] = from.drums[scene_][bar];
            cellCopy_.notes[bar] = from.notes[scene_][bar];
        }
        for (int lane = 0; lane < kAutoLanes; ++lane)
            for (int step = 0; step < kAutoSteps; ++step) cellCopy_.automation[lane][step] = kAutoNone;
        if (from.automation.has(scene_))
            for (int lane = 0; lane < kAutoLanes; ++lane)
                for (int step = 0; step < kAutoSteps; ++step) cellCopy_.automation[lane][step] = from.automation[scene_][lane][step];
        cellCopied_ = true;
        session_.say("CELL COPIED");
    } else if (event.down && onCell()) {
        // ...else the paste waits for R1's let go (as the scene's: on the way to a panic nothing pastes).
        cellPasteArmed_ = true;
        cellPasteTrack_ = column_;
        cellPasteScene_ = scene_;
    } else if (event.down && column_ == kRepeatColumn) {
        // COPY A SCENE: nothing copied, and it copies now (the AT END row too: it is an empty scene
        // like any). The copied scene again: the copy is cleared, as a cell's (G23, 2026-11-25: it
        // copied it again; kept when the owner put back the paste that spends the copy, the same day,
        // so R1 on the copied one means one thing for both). Else the paste waits for R1's let go
        // (as DUPLICATE A TRACK's: on the way to a panic nothing pastes), and spends the copy.
        if (session_.copiedScene() < 0) session_.copySceneHere(scene_);
        else if (session_.copiedScene() == scene_) {
            session_.clearSceneCopy();
            session_.say("COPY CLEARED");
        } else {
            scenePasteArmed_ = true;
            scenePaste_ = scene_;
        }
    } else if (!event.down && cellPasteArmed_) {
        cellPasteArmed_ = false;
        pasteCellHere(cellPasteTrack_, cellPasteScene_);
    } else if (!event.down && scenePasteArmed_) {
        scenePasteArmed_ = false;
        session_.pasteSceneHere(scenePaste_);
    }
}

// A direction pressed: with A held on a cell its bars and TRANSPOSE, on a repeat count the count and the steps,
// with L1 held there the scene's tempo and meter; else the cursor.
void SongScreen::directionButton(Button b) {
    if (holding_ && onCell()) {
        // A held on a cell: left and right make it shorter or longer.
        if (b == Button::Right) stepBars(1), turned_ = true;
        if (b == Button::Left) stepBars(-1), turned_ = true;
        // ...and up and down move its notes a semitone (TRANSPOSE).
        if (b == Button::Up) transpose(1);
        if (b == Button::Down) transpose(-1);
    } else if (holding_) {
        // A held on a repeat count: up and down change it by one.
        if (b == Button::Up) setRepeats(project_.repeats[scene_] + 1), turned_ = true;
        if (b == Button::Down) setRepeats(project_.repeats[scene_] - 1), turned_ = true;
        // ...and left and right, how many steps the scene's bars have: 16, or fewer.
        if (b == Button::Right) session_.setSceneSteps(scene_, project_.sceneSteps(scene_) + 1), turned_ = true;
        if (b == Button::Left) session_.setSceneSteps(scene_, project_.sceneSteps(scene_) - 1), turned_ = true;
    } else if (l1OnRepeat_ && column_ == kRepeatColumn && !onSongEnd()) {
        // L1 held on a repeat count: up and down are the scene's own tempo (from the song's,
        // first), left and right the steps in its bars (a bar of 12 is 3/4).
        if (b == Button::Up) stepSceneTempo(scene_, 1);
        else if (b == Button::Down) stepSceneTempo(scene_, -1);
        else if (b == Button::Right) stepSceneMeter(scene_, 1);
        else if (b == Button::Left) stepSceneMeter(scene_, -1);
    } else if (xOnRepeat_ && column_ == kRepeatColumn && !onSongEnd()) {
        // X held there: left and right pick one of the scene's bars, up and down its tempo.
        const int bars = project_.sceneBars(scene_) < 1 ? 1 : project_.sceneBars(scene_);
        if (b == Button::Left) barPick_ = barPick_ > 0 ? barPick_ - 1 : 0;
        else if (b == Button::Right) barPick_ = barPick_ + 1 < bars ? barPick_ + 1 : bars - 1;
        else if (b == Button::Up) stepBarTempo(scene_, barPick_, 1);
        else if (b == Button::Down) stepBarTempo(scene_, barPick_, -1);
    } else {
        moveCursor(b, true);
    }
    repeating_ = b;
    repeat_.restart();
    return;
}

void SongScreen::playFromCursor() {
    project_.scene = scene_;
    // Past the song's end (an empty scene below the AT END row): that scene alone, looped, as the other tabs play
    // one. The song from there would start again at its top (the engine's rule), and what played made no sense.
    const bool pastEnd = !project_.playing && scene_ >= project_.sceneCount();
    session_.togglePlay(!pastEnd); // the song, from this scene
}

void SongScreen::update(const Input& input, Uint32 nowMs) {
    keepInView(); // (a scene emptied or filled moves what there is to show)
    // A button let go while another screen was showing (a song opened, a tab turned) never told this
    // screen so. What is held is asked afresh each frame, so nothing can stay "held" by mistake.
    if (!input.held(Button::A)) holding_ = false;
    if (!input.held(Button::A) || (!onHead_ && !onMaster_) || listing_ || choosing_) mixing_ = false;
    if (!mixing_ || !feelHere()) mixFeel_ = mixDice_ = false; // (the track became drums under it: back to LEVEL / PAN)
    if (mixing_ && !mixTimed_) mixTimed_ = true, mixSince_ = nowMs; // (the hold's clock starts on the frame after A)
    if (mixing_ && mixTimed_ && nowMs - mixSince_ >= kMixCardMs) mixShown_ = true;
    if (!input.held(Button::R1)) cellPasteArmed_ = false; // (one it never saw pastes nothing either)
    if (!input.held(Button::L1) || !onHead_) l1OnHead_ = false;
    if (!input.held(Button::L1) || column_ != kRepeatColumn || onSongEnd()) l1OnRepeat_ = false;
    if (!input.held(Button::X) || column_ != kRepeatColumn || onSongEnd()) xOnRepeat_ = false;
    if (!l1OnHead_ || !input.held(Button::R1)) dupArmed_ = false; // (a let go this screen never saw copies nothing)
    if (!input.held(Button::R1)) scenePasteArmed_ = false; // (one it never saw pastes nothing either)
    if (!input.held(Button::R1) || !onHead_) nameArmed_ = false; // (one it never saw names nothing; nor does one that left the heads)
    if (!onCell()) onHead_ = false; // the track under it went
    if (onMaster_ && (listing_ || choosing_)) onMaster_ = false; // (a song opened: start at its top)
    if (!input.held(Button::B)) bHeld_ = false;
    if (tracksSeen_ < 0) tracksSeen_ = project_.trackCount();
    else if (tracksSeen_ != project_.trackCount()) { // tracks came or went: the copied cell moved, so the copy goes
        cellCopied_ = false;
        cellCopy_.has = false;
        tracksSeen_ = project_.trackCount();
    }
    // B kept held on a track: after a moment a bar begins to fill on its head, and when it is full the track is deleted.
    // It is the track where B went down: the cursor leaving that place (the D-pad, the stick; off a head too) calls
    // it off, as A or any other press does (onButton), as on the FX screen. Left before the bar began, B was a tap.
    const bool leftHold = !onCell() || !atTrackHold();
    if (!input.held(Button::B) || input.held(Button::A) || leftHold || listing_ || choosing_)
        dropTrackHold(leftHold && input.held(Button::B) && !input.held(Button::A) && !listing_ && !choosing_);
    if (trackHold_) {
        if (!trackHoldTimed_) trackHoldTimed_ = true, trackHoldSince_ = nowMs;
        const Uint32 held = nowMs - trackHoldSince_;
        trackHoldPart_ = held < kTrackHoldWaitMs ? 0.f : static_cast<float>(held - kTrackHoldWaitMs) / static_cast<float>(kTrackHoldMs - kTrackHoldWaitMs);
        if (held >= kTrackHoldMs) {
            trackHold_ = false;
            trackHoldPart_ = 0.f;
            // (The song goes to the engine again, every recording read again: THE LOADING MARK first where that is long.)
            const int column = column_;
            session_.loadWithMark("", session_.projectLoadMs(project_), [this, column] {
                if (session_.removeTrack(column)) moveCursorTo(scene_, column >= project_.trackCount() ? project_.trackCount() - 1 : column);
            });
        }
    }
    // B kept held on a repeat count: the box fills red, and at half a second (G29) the whole scene is emptied.
    if (!input.held(Button::B) || input.held(Button::A) || column_ != kRepeatColumn || scene_ != sceneHoldScene_ || listing_ || choosing_) sceneHold_ = false, sceneHoldPart_ = 0.f;
    if (sceneHold_) {
        if (!sceneHoldTimed_) sceneHoldTimed_ = true, sceneHoldSince_ = nowMs;
        sceneHoldPart_ = static_cast<float>(nowMs - sceneHoldSince_) / static_cast<float>(kSceneHoldMs);
        if (nowMs - sceneHoldSince_ >= kSceneHoldMs) {
            sceneHold_ = false;
            sceneHoldPart_ = 0.f;
            session_.clearSceneHere(scene_);
        }
    }

    float dt = lastMs_ == 0 ? 0.016f : static_cast<float>(nowMs - lastMs_) / 1000.f;
    if (dt > 0.05f) dt = 0.05f;
    dt *= ui::gStickSpeed; // everything the stick does, slower or faster, from one number
    lastMs_ = nowMs;
    const float x = input.stickX(), y = input.stickY();

    // A held D-pad (and the stick, at twice it): the cursor's pace; the list of instruments at the list's (gesture
    // audit G08: it did not run at all). The list of songs keeps the cursor's: the standard would put it at the
    // list's, but no held run was made slower than it was.
    const Pace runs = choosing_ ? Pace::List : mixing_ && onPage() ? Pace::Click : Pace::Cursor; // (the FEEL and DICE pages click)

    // Songs sent, restored or deleted on the WiFi page while the list is open: it reads the card again, the
    // cursor on the song it was on. A delete held on a row is called off: that row may be another song now.
    if (session_.songsArrived() != songsSeen_) {
        songsSeen_ = session_.songsArrived();
        if (listing_) {
            const std::string was = listCursor_ > 0 && listCursor_ <= static_cast<int>(songs_.size()) ? songs_[static_cast<std::size_t>(listCursor_ - 1)] : "";
            songs_ = session_.songNames();
            if (listCursor_ > static_cast<int>(songs_.size())) listCursor_ = static_cast<int>(songs_.size());
            for (std::size_t i = 0; i < songs_.size() && !was.empty(); ++i)
                if (songs_[i] == was) listCursor_ = static_cast<int>(i) + 1;
            bHeld_ = false;
        }
    }
    // B held on a song for a second: it is deleted.
    if (!listing_ || bRow_ != listCursor_ || revsOpen_) bHeld_ = false; // the cursor moved off it
    if (bHeld_ && bDownAt_ == 0) bDownAt_ = nowMs;
    if (bHeld_ && nowMs - bDownAt_ >= kDeleteHoldMs) {
        bHeld_ = false;
        const bool wasOpen = songs_[static_cast<std::size_t>(listCursor_ - 1)] == session_.songName();
        session_.deleteSong(songs_[static_cast<std::size_t>(listCursor_ - 1)]);
        songs_ = session_.songNames();
        if (listCursor_ > static_cast<int>(songs_.size())) listCursor_ = static_cast<int>(songs_.size());
        if (wasOpen) {
            scene_ = column_ = top_ = 0;
            cellCopied_ = false; // the open song went with it
            cellCopy_.has = false;
        }
    }

    // Where both axes are read, a slight drift off one is not the other (ui::stickAxes).
    const StickAxes both = stickAxes(x, y);
    if (mixing_ && onPage()) {
        feelStick(both.x, both.y, dt);
        stickX_ = stickY_ = 0.f;
        stickWasX_ = stickWasY_ = false;
    } else if (mixing_) {
        // A held on a head: the stick turns its level (up, down) and pan (left, right), for big moves, however far
        // it is pushed.
        const auto turn = [&](float push, float perSecond, float& saved, Button up, Button down) {
            saved += stickWay(push) * perSecond * dt;
            for (; saved >= 1.f; saved -= 1.f) mixStep(up);
            for (; saved <= -1.f; saved += 1.f) mixStep(down);
        };
        turn(-both.y, kMixDbPerSecond, mixSavedDb_, Button::Up, Button::Down);
        turn(both.x, kMixPanPerSecond, mixSavedPan_, Button::Right, Button::Left);
        stickX_ = stickY_ = 0.f;
        stickWasX_ = stickWasY_ = false;
    } else if (holding_ && onCell()) {
        // The stick sets the cell's length: one move at once, then slowly (there are only four; a held D-pad does
        // not run it), however far it is pushed.
        if (both.x == 0.f) saved_ = 0.f, stickWasX_ = false;
        else {
            saved_ += stickWasX_ ? kCellBarsPerSecond * dt : 1.f;
            stickWasX_ = true;
            for (; saved_ >= 1.f; saved_ -= 1.f) stepBars(both.x > 0.f ? 1 : -1), turned_ = true;
        }
        // ...and up / down an octave (TRANSPOSE): one at once, then slowly.
        if (both.y == 0.f) savedY_ = 0.f, stickWasYHeld_ = false;
        else {
            savedY_ += stickWasYHeld_ ? kTransposesPerSecond * dt : 1.f;
            stickWasYHeld_ = true;
            for (; savedY_ >= 1.f; savedY_ -= 1.f) transpose(both.y < 0.f ? 12 : -12);
        }
        stickX_ = stickY_ = 0.f;
        stickWasY_ = false;
    } else if (holding_ || (l1OnRepeat_ && column_ == kRepeatColumn && !onSongEnd())) {
        // A held on a repeat count: the stick turns the count, and sideways the scene's steps. L1 held
        // there: its own tempo, and sideways its meter. (L1's stick moved the cursor off the count.)
        repeatStick(x, y, dt);
    } else {
        // The cells, the list of songs and the list of instruments: one at once, then at twice the held D-pad's pace
        // for each (runs, below), however far it is pushed.
        if (both.x == 0.f) stickX_ = 0.f, stickWasX_ = false;
        else {
            stickX_ += stickWasX_ ? stickPerSecond(runs) * dt : 1.f;
            stickWasX_ = true;
            for (; stickX_ >= 1.f; stickX_ -= 1.f) moveCursor(both.x > 0.f ? Button::Right : Button::Left);
        }
        if (both.y == 0.f) stickY_ = 0.f, stickWasY_ = false;
        else {
            stickY_ += stickWasY_ ? stickPerSecond(runs) * dt : 1.f;
            stickWasY_ = true;
            for (; stickY_ >= 1.f; stickY_ -= 1.f) moveCursor(both.y > 0.f ? Button::Down : Button::Up);
        }
    }

    while (repeating_ != Button::None && repeat_.due(nowMs, input.held(repeating_), runs)) {
        if (mixing_ && onPage()) {
            pageTurn(repeating_); // clicks, not a run
        } else if (mixing_) {
            mixStep(repeating_);
        } else if (holding_ && onCell()) {
            // (A held on a cell: a D-pad held does not run on. TRANSPOSE is a semitone a press, the stick an octave.)
        } else if (holding_) {
            if (repeating_ == Button::Up) setRepeats(project_.repeats[scene_] + 1);
            if (repeating_ == Button::Down) setRepeats(project_.repeats[scene_] - 1);
        } else if (l1OnRepeat_ && column_ == kRepeatColumn && !onSongEnd()) {
            if (repeating_ == Button::Up) stepSceneTempo(scene_, 1);
            else if (repeating_ == Button::Down) stepSceneTempo(scene_, -1);
            else if (repeating_ == Button::Right) stepSceneMeter(scene_, 1);
            else if (repeating_ == Button::Left) stepSceneMeter(scene_, -1);
        } else {
            moveCursor(repeating_);
        }
    }
}

// The rows shown: the song's scenes and the next free row (where AT END stands), and the cursor's row if it went
// further; nothing past them (owner, 2026-12-05: "you only have to show the next available row"). Up to eight, and
// fewer rows are taller, up to twice the height: bigger cells.
int SongScreen::rowsShown() const {
    int rows = project_.sceneCount() + 1;
    if (scene_ + 1 > rows) rows = scene_ + 1;
    return rows > kMaxScenes ? kMaxScenes : rows;
}
int SongScreen::visibleRows() const { return rowsShown() < kMostRows ? rowsShown() : kMostRows; }
int SongScreen::rowH() const {
    const int h = kMostRows * kRowH / visibleRows();
    return h > 2 * kRowH ? 2 * kRowH : h;
}
void SongScreen::keepInView() {
    if (scene_ < top_) top_ = scene_;
    if (scene_ >= top_ + visibleRows()) top_ = scene_ - visibleRows() + 1;
    const int most = rowsShown() - visibleRows(); // (no empty rows hanging below the last shown)
    if (top_ > most) top_ = most < 0 ? 0 : most;
}

SDL_Rect SongScreen::repeatBox(int scene) const {
    if (scene < top_ || scene >= top_ + visibleRows()) return SDL_Rect{0, 0, 0, 0};
    return SDL_Rect{8 + kNumberW, kRowsTop + (scene - top_) * rowH(), kRepeatW - 4, rowH() - 4};
}

SDL_Rect SongScreen::cellBox(int track, int scene) const {
    if (scene < top_ || scene >= top_ + visibleRows()) return SDL_Rect{0, 0, 0, 0};
    const int colW = columnWidth(project_.trackCount());
    return SDL_Rect{kColumnsLeft + track * (colW + 1), kRowsTop + (scene - top_) * rowH(), colW, rowH() - 4};
}

// LOOP: a ring that goes round to an arrowhead (the song goes round to its top). STOP: a square,
// the stop key's own mark. Plain filled shapes, in the one colour: they read at every theme.
void SongScreen::drawSongEnd(SDL_Renderer* r, int cx, int cy, int end, SDL_Color color) {
    if (end == kSongStop) {
        fill(r, cx - 6, cy - 6, 12, 12, color);
        return;
    }
    outline(r, cx - 9, cy - 5, 18, 12, color, 2);
    fill(r, cx + 1, cy - 5, 6, 2, kBg); // a gap in the ring's top, where it comes round...
    if (scaled::sharp()) { // the phone: the arrowhead its columns make, smooth
        const float head[6] = {cx + 1.f, cy - 8.5f, cx + 6.f, cy - 3.5f, cx + 1.f, cy + 1.5f};
        smooth::polygon(r, head, 3, color);
        return;
    }
    for (int i = 0; i < 5; ++i) fill(r, cx + 1 + i, cy - 8 + i, 1, 9 - 2 * i, color); // ...to an arrowhead pointing on
}

// How wide a head's M or S mark is: its letter, at the lettering the heads were laid out at, 2 pixels clear each side.
int SongScreen::headMarkWidth(const Fonts& fonts, const char* letter) { return static_cast<int>(std::ceil(fonts.fixed().small.width(letter))) + 4; }

void SongScreen::draw(SDL_Renderer* r, const Fonts& fonts) const {
    char text[96];
    const int tracks = project_.trackCount();
    const int songScenes = project_.sceneCount();
    char title[40];
    std::snprintf(title, sizeof title, "%s", session_.songName().c_str());
    for (char* c = title; *c; ++c) *c = static_cast<char>(*c >= 'a' && *c <= 'z' ? *c - 32 : *c);
    std::snprintf(text, sizeof text, "%s", title); // the song's name; the tracks can be counted by looking
    topBar(r, fonts, View::Song, text, project_);

    const int colW = columnWidth(tracks);
    const bool held = holding_ || mixCardUp();
    const SDL_Color cursorColor = held ? kBrass : kTeal;

    drawHeads(r, fonts, colW, cursorColor);

    // ---- rows ---------------------------------------------------------------------
    for (int row = 0; row < visibleRows(); ++row) {
        drawSceneRow(r, fonts, row, colW, cursorColor);
    }
    // Where the song ends and comes round.
    if (songScenes > top_ && songScenes <= top_ + visibleRows()) {
        const int y = kRowsTop + (songScenes - top_) * rowH() - 3;
        fill(r, 8, y, kColumnsLeft + tracks * (colW + 1) - 10, 1, kPurple);
    }
    if (top_ > 0) fonts.small.draw(r, 10.f, kGridTop + 28.f, "^", kDim);
    if (ui::tagging()) {
        // The parts, for the interactive manual's hot spots (ui.hpp's tag; docs/manual-hotspots.json has their words).
        const int rowsH = visibleRows() * rowH() - 4;
        tag("song.heads", kColumnsLeft, kGridTop, tracks * (colW + 1) - 1, kHeadH);
        if (addColumn() >= 0) tag("song.add-track", kColumnsLeft + tracks * (colW + 1), kGridTop, kAddW, kHeadH);
        tag("song.master", masterX(), kGridTop, masterWidth(tracks), kHeadH);
        tag("song.scenes", 8, kRowsTop, kNumberW - 2, rowsH);
        tag("song.repeats", 8 + kNumberW, kRowsTop, kRepeatW - 4, rowsH);
        const int endRow = songEndRow() - top_;
        if (songEndRow() >= 0 && endRow >= 0 && endRow < visibleRows()) tag("song.song-end", 8 + kNumberW, kRowsTop + endRow * rowH(), kRepeatW - 4, rowH() - 4);
        tag("song.cells", kColumnsLeft, kRowsTop, tracks * (colW + 1) - 1, rowsH);
    }

    drawMixCard(r, fonts);

    // ---- the bars' own tempo and meter -------------------------------------------
    if (xOnRepeat_ && column_ == kRepeatColumn && !onSongEnd() && !listing_ && !choosing_) drawBarStrip(r, fonts);

    // ---- the list of songs --------------------------------------------------------
    if (listing_) {
        drawSongList(r, fonts);
        return;
    }

    // ---- the instrument list -----------------------------------------------------
    if (choosing_) {
        drawInstrumentList(r, fonts);
        return;
    }

    drawHints(r, fonts);
}

void SongScreen::drawHeads(SDL_Renderer* r, const Fonts& fonts, int colW, SDL_Color cursorColor) const {
    char text[96];
    const int tracks = project_.trackCount();
    // ---- column heads ----------------------------------------------------------
    // (REPEATS, it was PLAYS: owner, 2026-11-18. Low in the heads' row, nearer the boxes it names; held at LARGE where it would leave the screen.)
    fonts.within(&Fonts::small, kRepeatsWord, kColumnsLeft - 5.f).drawRight(r, kColumnsLeft - 2.f, static_cast<float>(kRepeatsWordY), kRepeatsWord, kDim);
    for (int t = 0; t < tracks; ++t) {
        const int x = kColumnsLeft + t * (colW + 1);
        box(r, x, kGridTop, colW, kHeadH, kPanel2, kLine);
        const bool sounding = session_.heardNow(t); // (QUEUED MUTES: as it still sounds until the bar line)
        // B held on this track: its head fills red and says what is coming, and
        // nothing else: the number and the name come back if B is let go. The
        // words flash slowly, three times in the two seconds.
        const bool deleting = trackHoldPart_ > 0.f && t == column_;
        // The mixer: while A is held on this head, its box fills with the level, as a lane's name
        // does on the drum grid (the card's scale: from the bottom of the dB range).
        if (mixing_ && !onMaster_ && t == column_ && !deleting) {
            const int db = session_.mixDb(t);
            fill(r, x + 1, kGridTop + 1, static_cast<int>(colW - 2) * (db - kMixLeastDb) / (kMixMostDb - kMixLeastDb), kHeadH - 2, faded(kBrass, 110));
        }
        if (deleting) {
            const float part = trackHoldPart_ > 1.f ? 1.f : trackHoldPart_;
            fill(r, x + 1, kGridTop + 1, static_cast<int>((colW - 2) * part), kHeadH - 2, faded(kStop, 170));
            // One word, so it never leaves its column (owner, 2026-11-13); DEL where even that is too wide.
            // (Which one is asked at LARGE, so the word is the same at every size: one too wide at XL is held at LARGE.)
            const char* words = fonts.fixed().small.width("DELETING") <= colW - 8.f ? "DELETING" : "DEL";
            if (std::fmod(part * 3.f, 1.f) < 0.65f) fonts.within(&Fonts::small, words, colW - 8.f).drawCentered(r, x + colW / 2.f, kGridTop + 13.f, words, kText);
        } else {
            std::snprintf(text, sizeof text, "%d", t + 1);
            // (In the narrow columns at LARGE, as the name under it: beside the M or S mark there is no room to grow.)
            // Where the mark would stand on the number (11 and 12 in the narrowest heads), the number is centred
            // in the room left of it instead, clear of the mixer's mark at the other corner.
            const Font& numberFont = (colW > 60 ? fonts : fonts.fixed()).small;
            const char waiting = session_.muteWaits(t); // (a mark that waits for the bar line stands there too)
            const char* letter = project_.tracks[t].solo || waiting == 'S' ? "S" : (project_.tracks[t].muted || waiting == 'M' ? "M" : nullptr);
            const bool froze = project_.tracks[t].frozen || session_.freezeTrack() == t; // frozen, or freezing: an F mark beside the M or S
            float numberX = x + colW / 2.f;
            if (letter || froze) {
                float markLeft = x + colW - 2.f;
                if (letter) markLeft -= headMarkWidth(fonts, letter);
                if (froze) markLeft -= headMarkWidth(fonts, "F") + 1;
                if (numberX + numberFont.width(text) / 2.f + 1.f > markLeft) {
                    const bool mixed = project_.tracks[t].mixDb != 0 || project_.tracks[t].mixPan != 0;
                    const float from = mixed ? x + kMixMarkInset + kMixMarkSize + 1.f : x + 1.f;
                    numberX = (from + markLeft - 1.f) / 2.f;
                }
            }
            numberFont.drawCentered(r, numberX, kGridTop + 5.f, text, kDim);
            const InstrumentInfo* info = instrument(project_.tracks[t].kind);
            const char* name = !info ? "" : colW > 60 ? info->name : info->shortName;
            // Freezing: how far along, in place of the name (as a bounce's percentage on SET).
            char freezing[8] = "";
            if (session_.freezeTrack() == t) std::snprintf(freezing, sizeof freezing, "%d%%", static_cast<int>(session_.freezeProgress() * 100.f));
            // The player's own name for it, cut to fit a narrow column.
            char own[12];
            std::snprintf(own, sizeof own, "%s", freezing[0] ? freezing : project_.tracks[t].name);
            // (At XL a name that does not fit whole is held at LARGE, and cut as it is cut at LARGE: never shorter.)
            // In the narrow columns (the short names: nine tracks and up) the heads are side by side with no room to spare: always at LARGE.
            const Font& headFont = fonts.within(&Fonts::small, own[0] ? own : name, colW > 60 ? colW - 6.f : 0.f);
            for (std::size_t n = std::strlen(own); n > 0 && headFont.width(own) > colW - 6; --n) own[n - 1] = 0;
            // An instrument's short name is cut only where it would run past its head's edge into the next
            // (DRUMS in the narrowest columns, since MASTER took one: DRUM).
            char shown[12];
            std::snprintf(shown, sizeof shown, "%s", name);
            for (std::size_t n = std::strlen(shown); n > 0 && colW <= 60 && headFont.width(shown) > colW - 1; --n) shown[n - 1] = 0;
            headFont.drawCentered(r, x + colW / 2.f, kGridTop + 22.f, own[0] ? own : shown, sounding ? kText : kDim);
        }
        // Muted, or soloed: a mark in the corner of the head, and a silent track's head goes dark.
        if (!sounding && !deleting) fill(r, x + 1, kGridTop + 1, colW - 2, kHeadH - 2, faded(kBg, 150));
        // The cursor after the dark wash (its inside pixel is in the head), before the marks (they stand on it).
        if (onHead_ && t == column_ && !listing_ && !choosing_) outline(r, x - 1, kGridTop - 1, colW + 2, kHeadH + 2, cursorColor, kCursorPx);
        // LIGHT COLOUR at TRACK: the track's ring colour along the head's foot (drawn after the dark wash: a muted track's is as bright).
        if (!deleting && session_.trackColoursShown()) {
            const Rgb hue = ringTrackColour(t);
            const int my = kGridTop + kHeadH - kHueMarkFoot - kHueMarkH;
            fill(r, x + kHueMarkInset, my - 1, colW - 2 * kHueMarkInset, 1, kDim);
            fill(r, x + kHueMarkInset, my, colW - 2 * kHueMarkInset, kHueMarkH, SDL_Color{hue.r, hue.g, hue.b, 255});
        }
        // Not at its usual level or pan (the mixer): a brass mark in the other corner.
        if (!deleting && (project_.tracks[t].mixDb != 0 || project_.tracks[t].mixPan != 0)) fill(r, x + kMixMarkInset, kGridTop + kMixMarkInset, kMixMarkSize, kMixMarkSize, kBrass);
        // The mark's box is made to its letter (2 pixels clear all round), in the lettering every head was
        // laid out at: at a fixed 11 by 11 the letter stood out of it, below and at the sides (owner, 2026-11-14).
        // QUEUED MUTES: a mark that waits for the bar line is hollow (its box an outline, its letter in the
        // colour), whether it is going on or coming off.
        const auto mark = [&](const char* letter, SDL_Color colour, bool waits, int right) {
            const Font& font = fonts.fixed().small;
            const int w = headMarkWidth(fonts, letter), h = static_cast<int>(std::ceil(font.capHeight())) + 4;
            const int left = right - w;
            fill(r, left, kGridTop + 2, w, h, waits ? kBg : colour);
            if (waits) outline(r, left, kGridTop + 2, w, h, colour);
            font.drawCentered(r, left + w / 2.f, kGridTop + 4.f, letter, waits ? colour : kBg);
            return left - 1; // beside it, to the left: the next mark's right edge
        };
        const char waits = session_.muteWaits(t);
        int markRight = x + colW - 2;
        if (project_.tracks[t].solo || waits == 'S') {
            markRight = mark("S", kTeal, waits == 'S', markRight);
            if (project_.tracks[t].solo) outline(r, x, kGridTop, colW, kHeadH, kTeal);
        } else if (project_.tracks[t].muted || waits == 'M') {
            markRight = mark("M", kBrass, waits == 'M', markRight);
        }
        // FROZEN: an F mark beside the M or S (hollow while it is still being made, as a mark that waits is).
        if (project_.tracks[t].frozen) mark("F", kPurple, false, markRight);
        else if (session_.freezeTrack() == t) mark("F", kPurple, true, markRight);
    }
    if (addColumn() >= 0) {
        const int x = kColumnsLeft + tracks * (colW + 1);
        outline(r, x, kGridTop, kAddW, kHeadH, kLine);
        fonts.small.drawCentered(r, x + kAddW / 2.f, kGridTop + 14.f, "+", kDim);
        if (column_ == addColumn() && !onMaster_) outline(r, x - 1, kGridTop - 1, kAddW + 2, kHeadH + 2, cursorColor, kCursorPx);
    }
    {
        // MASTER, at the right-hand end: everything, after the tracks are mixed. A head and no cells.
        const int x = masterX(), colW = masterWidth(tracks); // (its own width)
        box(r, x, kGridTop, colW, kHeadH, kPanel2, kLine);
        if (mixing_ && onMaster_) {
            const int db = session_.mixDb(kMasterTrack);
            fill(r, x + 1, kGridTop + 1, static_cast<int>(colW - 2) * (db - kMixLeastDb) / (kMixMostDb - kMixLeastDb), kHeadH - 2, faded(kBrass, 110));
        }
        const char* name = fonts.fixed().small.width("MASTER") <= colW - 6.f ? "MASTER" : "MSTR"; // (as a head's name: the narrow columns at LARGE)
        fonts.within(&Fonts::small, name, colW > 60 ? colW - 6.f : 0.f).drawCentered(r, x + colW / 2.f, kGridTop + 14.f, name, kText);
        if (project_.masterDb != 0 || project_.masterPan != 0) fill(r, x + kMixMarkInset, kGridTop + kMixMarkInset, kMixMarkSize, kMixMarkSize, kBrass);
        if (onMaster_ && !listing_ && !choosing_) outline(r, x - 1, kGridTop - 1, colW + 2, kHeadH + 2, cursorColor, kCursorPx);
    }
}

// A scene's row: its number, its REPEATS box, and a cell for each track.
void SongScreen::drawSceneRow(SDL_Renderer* r, const Fonts& fonts, int row, int colW, SDL_Color cursorColor) const {
    char text[96];
    const int tracks = project_.trackCount();
    const int songScenes = project_.sceneCount();
    const int playScene = project_.playScene, playStep = project_.playStep;
    const int scene = top_ + row;
    const int y = kRowsTop + row * rowH();
    const bool inSong = scene < songScenes;
    const bool playingHere = scene == playScene;

    std::snprintf(text, sizeof text, "%d", scene + 1);
    fonts.small.drawRight(r, 8.f + kNumberW - 6.f, y + 15.f, text, playingHere ? kPurple : (inSong ? kText : kDim));

    // How many times the scene plays, and how far through it is.
    const int rx = 8 + kNumberW;
    box(r, rx, y, kRepeatW - 4, rowH() - 4, kBg, inSong ? kLine : kPanel);
    const int repeats = project_.repeats[scene];
    std::snprintf(text, sizeof text, "x%d", repeats);
    const bool odd = project_.sceneSteps(scene) != project_.barStartsAt(scene, project_.sceneBars(scene)); // a scene cut short says how many steps it lasts, under its count
    const bool end = scene == songEndRow(); // where the song ends: what it does there, not a count
    // A held on its count is setting its steps: it says how many, whatever they are, instead of
    // how far through it is (owner, 2026-11-28: cut to 63 steps while playing, and the row said only x1).
    const bool setting = !end && holding_ && column_ == kRepeatColumn && scene == scene_;
    if (end) drawSongEnd(r, rx + (kRepeatW - 4) / 2, y + (rowH() - 4) / 2, project_.songEnd, project_.songEnd == kSongStop ? kBrass : kDim);
    else fonts.small.drawCentered(r, rx + (kRepeatW - 4) / 2.f, y + (playingHere || odd || setting ? 6.f : 15.f), text, inSong ? kText : kDim);
    if (!end && ((odd && !playingHere) || setting)) {
        std::snprintf(text, sizeof text, "%d", project_.sceneSteps(scene));
        fonts.small.drawCentered(r, rx + (kRepeatW - 4) / 2.f, y + 22.f, text, kBrass);
    }
    bool barTiming = false; // a bar with its own tempo or meter: a brass corner, as a value changed from its usual
    for (int bar = 0; bar < kMaxBars && !barTiming; ++bar)
        barTiming = project_.barTempo[scene][bar] > 0.f || project_.barMeter[scene][bar] > 0;
    if (barTiming && !end) fill(r, rx + kRepeatW - 4 - 6, y + 2, 4, 4, kBrass);
    if (playingHere && !setting) {
        // One block per pass, filling as the bar goes by.
            sceneProgress(r, rx + 4, y + rowH() - 14, kRepeatW - 12, 6, repeats, project_.roundPlaying(), // (looped too)
                      project_.barStartsAt(scene, project_.playBar) + playStep, project_.sceneSteps(scene));
    }
    if (column_ == kRepeatColumn && scene == scene_ && !onMaster_) {
        if (holding_) fill(r, rx + 1, y + 1, (kRepeatW - 6) * repeats / kMaxRepeats, rowH() - 6, faded(kBrass, 110));
        outline(r, rx - 1, y - 1, kRepeatW - 2, rowH() - 2, cursorColor, kCursorPx);
    }
    if (session_.copiedScene() == scene && !end) // the copied scene
        outline(r, rx + kCopiedInset, y + kCopiedInset, kRepeatW - 4 - 2 * kCopiedInset, rowH() - 4 - 2 * kCopiedInset, kBrass);
    if (sceneHold_ && scene == scene_ && sceneHoldPart_ > 0.f) { // emptying it: red, as a track being deleted
        const float part = sceneHoldPart_ > 1.f ? 1.f : sceneHoldPart_;
        fill(r, rx + 1, y + 1, static_cast<int>((kRepeatW - 6) * part), rowH() - 6, faded(kStop, 170));
    }

    for (int t = 0; t < tracks; ++t) {
        drawCell(r, fonts, t, scene, y, colW, cursorColor, inSong, playingHere);
    }
}

void SongScreen::drawCell(SDL_Renderer* r, const Fonts& fonts, int t, int scene, int y, int colW, SDL_Color cursorColor, bool inSong, bool playingHere) const {
    const int playStep = project_.playStep;
    const TrackData& track = project_.tracks[t];
    const int x = kColumnsLeft + t * (colW + 1);
    const bool empty = track.sceneEmpty(scene);
    if (empty) outline(r, x, y, colW, rowH() - 4, inSong ? kLine : kPanel);
    else box(r, x, y, colW, rowH() - 4, kPanel, playingHere ? kPurple : kLine);

    // A small picture of the cell across the whole scene. A cell shorter than
    // the scene goes round, so it is drawn again for each pass, a little
    // dimmer, with a line where it starts over.
    const int cellBars = track.bars[scene] < 1 ? 1 : track.bars[scene], sceneBars = project_.sceneBars(scene);
    const float stepW = static_cast<float>(colW - 6) / (16.f * sceneBars);
    int low = 127, high = 0; // the notes' range, for the piano-roll kind
    if (track.kind != TrackKind::Drums) {
        for (int bar = 0; bar < cellBars; ++bar) {
            NoteEvent notes[kMaxNotes]; // chords drawn as their notes
            track.notes[scene][bar].render(notes);
            for (const NoteEvent& n : notes)
                if (n.velocity > 0.f) { low = n.pitch < low ? n.pitch : low; high = n.pitch > high ? n.pitch : high; }
        }
    }
    const int span = high - low < 7 ? 7 : high - low;
    for (int at = 0; at < sceneBars; ++at) {
        const int bar = at % cellBars;
        const bool again = at >= cellBars; // a later pass
        // This pass ends where the cell starts over, or where the scene ends.
        const int passEnd = static_cast<int>(16.f * stepW * std::min(sceneBars, (at / cellBars + 1) * cellBars));
        if (empty) continue; // an empty cell is blank: no bar lines, no starts-over line (owner, 2026-12-04)
        if (again && bar == 0) fill(r, x + 3 + static_cast<int>(at * kSteps * stepW), y + 3, 1, rowH() - 10, faded(kPurple, 150)); // fainter than the line that shows where it is playing
        if (track.kind == TrackKind::Drums) {
            const DrumPattern& p = track.drums[scene][bar];
            for (int lane = 0; lane < kDrumLanes; ++lane)
                for (int step = 0; step < kSteps; ++step)
                    if (p.level[lane][step] > 0.f) {
                        const int alpha = 90 + static_cast<int>(165 * p.level[lane][step]);
                        if (scaled::sharp()) // the phone: a round dot, the 2 x 2 box's size, on the real pixel of the step's own place (every dot one picture)
                            smooth::dot(r, x + 3.f + (at * kSteps + step) * stepW + 1.f, y + 5.f + lane * 4, kCellDotR, faded(kText, again ? alpha * 6 / 10 : alpha));
                        else
                            fill(r, x + 3 + static_cast<int>((at * kSteps + step) * stepW), y + 4 + lane * 4, 2, 2, faded(kText, again ? alpha * 6 / 10 : alpha));
                    }
        } else {
            NoteEvent notes[kMaxNotes];
            track.notes[scene][bar].render(notes);
            for (const NoteEvent& n : notes) {
                if (n.velocity <= 0.f) continue;
                const int ny = y + 4 + (rowH() - 14) * (high - n.pitch) / span;
                const int from = static_cast<int>((at * kSteps + n.step) * stepW);
                int w = static_cast<int>(n.length * stepW) - 1;
                if (from + w > passEnd) w = passEnd - from; // it runs to the end of the pass at most
                fill(r, x + 3 + from, ny, w < 2 ? 2 : w, 2, again ? faded(kText, 150) : kText);
            }
        }
    }
    // (No bar count in the corner of a cell with something in it: it hid the notes. Owner, 2026-11-14.)
    // An empty cell longer than a bar says how long, in its middle, dim: with its bar lines gone (2026-12-04)
    // nothing else did (owner, 2026-12-05). One bar, the usual, says nothing. "2 BARS", or "2" where that is too wide.
    if (empty && cellBars > 1) {
        char words[16];
        const Font& font = fonts.fixed().small;
        std::snprintf(words, sizeof words, "%d BARS", cellBars);
        if (font.width(words) > colW - 6.f) std::snprintf(words, sizeof words, "%d", cellBars);
        font.drawCentered(r, x + colW / 2.f, y + (rowH() - 4 - font.capHeight()) / 2.f, words, kDim);
    }
    // Where the cell has got to: a short one goes round under a long scene.
    if (playingHere && playStep >= 0) {
        const int at = project_.playBar * kSteps + playStep; // 16-coords, as the cell is drawn
        fill(r, x + 3 + static_cast<int>(at * stepW), y + 2, 2, rowH() - 8, kPurple);
    }
    if (cellCopied_ && t == copyTrack_ && scene == copyScene_) outline(r, x + kCopiedInset, y + kCopiedInset, colW - 2 * kCopiedInset, rowH() - 4 - 2 * kCopiedInset, kBrass); // the copied cell
    if (t == column_ && scene == scene_ && !onHead_ && !onMaster_) outline(r, x - 1, y - 1, colW + 2, rowH() - 2, cursorColor, kCursorPx);
}

// The mixer card: A held on a head.
void SongScreen::drawMixCard(SDL_Renderer* r, const Fonts& fonts) const {
    char text[96];
    // ---- the mixer card: A held on a head --------------------------------------------
    // Under the head, over the top scene: the level and the pan, in words and as two bars. In the
    // fixed lettering (it sits on the grid's rows, to the pixel), brass where it is not the usual.
    if (mixCardUp() && !listing_ && !choosing_ && mixDice_) {
        // R1 again: the track's DICE page, as FEEL's, five rows (the card taller). Each row's words, its value (brass
        // away from its usual) and a bar: SPREAD, DEJA VU and LENGTH filled to their amount (DEJA VU's LOOP marked),
        // BIAS from the middle out, STEPS to the share of the twelve keys it lets in, in the song's scale.
        const Place card = mixCard();
        const Fonts& tight = fonts.fixed();
        const NoteDice dice = project_.tracks[column_].noteDice;
        box(r, card.x, card.y, kMixCardW, kDiceCardH, kPanel, kBrass);
        const float left = card.x + 8.f, right = card.x + kMixCardW - 8.f;
        const int barX = card.x + 8, barW = kMixCardW - 16;
        for (int row = 0; row < kDiceRows; ++row) {
            const int rowY = card.y + 4 + row * kFeelRowPitch, barY = rowY + kFeelBarY;
            const bool picked = row == dicePick_, set = diceRowSet(dice, row);
            if (picked) fill(r, card.x + 3, rowY, 2, kFeelRowPitch - 3, kBrass);
            diceRowText(dice, row, text, sizeof text);
            tight.small.draw(r, left, static_cast<float>(rowY), diceRowName(row), picked ? kText : kDim);
            tight.small.drawRight(r, right, static_cast<float>(rowY), text, set ? kBrass : kText);
            fill(r, barX, barY, barW, 3, kLine);
            const SDL_Color bar = set ? kBrass : kDim;
            if (row == kDiceBiasRow) {
                const int middle = barX + barW / 2, at = middle + (barW / 2) * dice.bias / 100;
                if (dice.bias != 0) fill(r, at < middle ? at : middle, barY, at < middle ? middle - at : at - middle, 3, bar);
                fill(r, middle, barY - 1, 1, 5, kText);
            } else {
                int part = 0; // of 1000
                if (row == kDiceSpreadRow) part = dice.spread * 10;
                if (row == kDiceDejaVuRow) part = dice.dejaVu * 10;
                if (row == kDiceLengthRow) part = dice.length * 1000 / kDiceMostLength;
                if (row == kDiceStepsRow) part = diceAllowedCount(diceAllowed(scaleMask(project_.scaleKind), dice.steps)) * 1000 / 12;
                if (part) fill(r, barX, barY, barW * part / 1000, 3, bar);
                if (row == kDiceDejaVuRow) fill(r, barX + barW / 2, barY - 1, 1, 5, kText); // (LOOP)
            }
        }
        const int tagTop = card.y > kRowsTop ? card.y : kRowsTop;
        tag("song.mixer", card.x, tagTop, kMixCardW, card.y + kDiceCardH - tagTop);
    } else if (mixCardUp() && !listing_ && !choosing_ && mixFeel_) {
        // R1 turned it to the track's FEEL page: the same card, its three in rows as LEVEL's and PAN's, each in words
        // and a bar filled to its amount. The row picked is marked at the left (a brass edge) and its name lit.
        const Place card = mixCard();
        const Fonts& tight = fonts.fixed();
        const TrackFeel feel = project_.tracks[column_].noteFeel;
        box(r, card.x, card.y, kMixCardW, kMixCardH, kPanel, kBrass);
        const float left = card.x + 8.f, right = card.x + kMixCardW - 8.f;
        const int barX = card.x + 8, barW = kMixCardW - 16;
        for (int which = 0; which < kTrackFeelKinds; ++which) {
            const int rowY = card.y + 4 + which * kFeelRowPitch;
            const int amount = trackFeelAmount(feel, which);
            const bool picked = which == feelPick_;
            if (picked) fill(r, card.x + 3, rowY, 2, kFeelRowPitch - 3, kBrass);
            feelAmountText(amount, text, sizeof text);
            tight.small.draw(r, left, static_cast<float>(rowY), trackFeelCardName(which), picked ? kText : kDim);
            tight.small.drawRight(r, right, static_cast<float>(rowY), text, amount ? kBrass : kText);
            fill(r, barX, rowY + kFeelBarY, barW, 3, kLine);
            if (amount) fill(r, barX, rowY + kFeelBarY, barW * amount / 100, 3, kBrass);
        }
        const int tagTop = card.y > kRowsTop ? card.y : kRowsTop;
        tag("song.mixer", card.x, tagTop, kMixCardW, card.y + kMixCardH - tagTop);
    } else if (mixCardUp() && !listing_ && !choosing_) {
        const Place card = mixCard();
        const Fonts& tight = fonts.fixed();
        const int track = mixTrack();
        // LEVEL and PAN are lanes (auto-reach): while the song plays, the card shows where the pattern has them (as FX's
        // boxes do), and a purple line under each that is automated in the cell worked on (the master's: the scene's).
        const AutoLane levelLane = track == kMasterTrack ? sceneLane(kSceneLevelLane) : trackLane(track, kAutoLevelLane);
        const AutoLane panLane = track == kMasterTrack ? sceneLane(kScenePanLane) : trackLane(track, kAutoPanLane);
        const int ownDb = session_.mixDb(track), ownPan = session_.mixPan(track);
        const float dbLane = session_.laneNow(levelLane, -1.f), panLaneValue = session_.laneNow(panLane, -1.f);
        const int db = dbLane >= 0.f ? static_cast<int>(std::lround(mixDbOfLane(dbLane))) : ownDb;
        const int pan = panLaneValue >= 0.f ? static_cast<int>(std::lround(panOfLane(panLaneValue) * kPanMost)) : ownPan;
        const bool levelMoves = session_.laneWritten(levelLane, project_.scene), panMoves = session_.laneWritten(panLane, project_.scene);
        box(r, card.x, card.y, kMixCardW, kMixCardH, kPanel, kBrass);
        if (levelMoves) fill(r, card.x + 8, card.y + 18, 28, 2, kPurple);
        if (panMoves) fill(r, card.x + 8, card.y + 46, 20, 2, kPurple);
        const float left = card.x + 8.f, right = card.x + kMixCardW - 8.f;
        const int barX = card.x + 8, barW = kMixCardW - 16;
        mixLevelWords(db, text, sizeof text);
        tight.small.draw(r, left, card.y + 6.f, "LEVEL", levelMoves ? kPurple : kDim);
        tight.small.drawRight(r, right, card.y + 6.f, text, db != 0 ? kBrass : kText);
        // LEVEL: filled from the bottom of its range, with a mark where the usual is.
        const int usualAt = barW * (0 - kMixLeastDb) / (kMixMostDb - kMixLeastDb);
        fill(r, barX, card.y + 24, barW, 5, kLine);
        fill(r, barX, card.y + 24, barW * (db - kMixLeastDb) / (kMixMostDb - kMixLeastDb), 5, db != 0 ? kBrass : kDim);
        fill(r, barX + usualAt, card.y + 22, 1, 9, kText);
        mixPanWords(pan, text, sizeof text);
        tight.small.draw(r, left, card.y + 34.f, "PAN", panMoves ? kPurple : kDim);
        tight.small.drawRight(r, right, card.y + 34.f, text, pan != 0 ? kBrass : kText);
        // PAN: a line with the middle marked, filled from the middle out to where it stands.
        const int middle = barX + barW / 2, at = middle + (barW / 2) * pan / kPanMost;
        fill(r, barX, card.y + 52, barW, 5, kLine);
        if (pan != 0) fill(r, at < middle ? at : middle, card.y + 52, at < middle ? middle - at : at - middle, 5, kBrass);
        fill(r, middle, card.y + 50, 1, 9, kText);
        // (The hot spots: over the cells it covers, from their top: it reaches 3 pixels into the heads' gap.)
        const int tagTop = card.y > kRowsTop ? card.y : kRowsTop;
        tag("song.mixer", card.x, tagTop, kMixCardW, card.y + kMixCardH - tagTop);
    }
}

// The list of songs (SELECT), and a song's revs.
void SongScreen::drawSongList(SDL_Renderer* r, const Fonts& fonts) const {
    // (Our firmware names the page on the network, apotheca.local: it is said as well as the
    // address, on a line of its own, and the list shows a row fewer for it. The box is as it was.)
    const std::string pageName = session_.transferName();
    const int w = 360, rowH = 34, room = 9, shown = pageName.empty() ? room : room - 1, x = (kScreenW - w) / 2, y = 60;
    fill(r, 0, kTopBarH + 1, kScreenW, kScreenH - kTopBarH - kHintsH - 1, faded(kBg, 200));
    box(r, x, y, w, 80 + room * rowH, kPanel, kLine);
    if (tagging()) {
        // The hot spots: the song's parts are faded out of reach; the list and its WiFi line are the parts.
        untag(0, kTopBarH + 1, kScreenW, kScreenH - kTopBarH - kHintsH - 1);
        tag("songs.list", x, y, w, 32 + shown * rowH);
        tag("songs.wifi", x, y + 32 + shown * rowH, w, 80 + room * rowH - 32 - shown * rowH);
    }
    {
        // Files over WiFi: off, or the address to type into a browser.
        const int ty = y + 42 + shown * rowH;
        fill(r, x + 12, ty - 6, w - 24, 1, kLine);
        const bool on = session_.transferOn();
        fonts.small.draw(r, x + 12.f, static_cast<float>(ty), "L1", kDim);
        fonts.small.draw(r, x + 34.f, static_cast<float>(ty), on ? "FILES OVER WIFI: ON" : "FILES OVER WIFI: OFF", on ? kTeal : kText);
        if (on) {
            const std::string address = session_.transferAddress();
            // (These run the panel's width: one too wide at XL is held at LARGE.)
            const std::string open = address[0] == ':' ? (session_.wifiHere() ? "NOT ON A NETWORK. JOIN ONE: SET, NETWORK." : "NOT ON A NETWORK. JOIN WIFI IN THE FIRMWARE FIRST.")
                                                           : pageName.empty() ? "OPEN IN A BROWSER:  " + address : "OPEN  " + pageName;
            fonts.within(&Fonts::small, open.c_str(), w - 24.f).draw(r, x + 12.f, ty + 16.f, open.c_str(), kBrass);
            if (!pageName.empty() && address[0] != ':') {
                const std::string also = "OR  " + address;
                fonts.within(&Fonts::small, also.c_str(), w - 24.f).draw(r, x + 12.f, ty + 32.f, also.c_str(), kBrass);
            }
        } else {
            const char* from = "Recordings, chord packs, songs: from a browser.";
            fonts.within(&Fonts::small, from, w - 24.f).draw(r, x + 12.f, ty + 16.f, from, kDim);
        }
    }
    char saved[32] = "";
    if (savedRev_ > 0) std::snprintf(saved, sizeof saved, "REV %d SAVED", savedRev_);
    if (revsOpen_) {
        drawRevList(r, fonts, x, y, w, rowH, shown, saved);
        return;
    }
    const int rows = static_cast<int>(songs_.size()) + 1;
    const int first = listCursor_ < shown ? 0 : listCursor_ - shown + 1;
    // (The heading and what is said beside it share a line: where they would meet at XL, what is said is held at LARGE.)
    const char* said = saved[0] ? saved : "KEPT AS YOU GO. NOTHING TO SAVE.";
    fonts.small.draw(r, x + 12.f, y + 12.f, "SONGS", kDim);
    fonts.within(&Fonts::small, said, w - 24.f - fonts.small.width("SONGS") - 8.f).drawRight(r, x + w - 12.f, y + 12.f, said, saved[0] ? kBrass : kDim);
    for (int i = first; i < rows && i < first + shown; ++i) {
        const int by = y + 32 + (i - first) * rowH;
        box(r, x + 12, by, w - 24, rowH - 4, kPanel2, kLine);
        if (i == 0) {
            fonts.medium.draw(r, x + 22.f, by + 9.f, "+ NEW SONG", i == listCursor_ ? kTeal : kText);
        } else {
            const std::string& name = songs_[static_cast<std::size_t>(i - 1)];
            char upper[40];
            std::snprintf(upper, sizeof upper, "%s", name.c_str());
            for (char* c = upper; *c; ++c) *c = static_cast<char>(*c >= 'a' && *c <= 'z' ? *c - 32 : *c);
            // The open song's name shares its row with OPEN NOW > REVS. Where the two would meet at XL
            // (MERCURY WINDOW: a name the program gives), both are held at LARGE (Fonts::within).
            const bool open = name == session_.songName();
            const char* const openSays = "OPEN NOW  >  REVS";
            const Font& nameFont = fonts.within(&Fonts::medium, upper, w - 44.f - (open ? fonts.small.width(openSays) + 8.f : 0.f));
            nameFont.draw(r, x + 22.f, by + 9.f, upper, i == listCursor_ ? kTeal : kText);
            const bool deleting = bHeld_ && bDownAt_ != 0 && i == bRow_;
            if (open && !deleting) (&nameFont == &fonts.medium ? fonts : fonts.fixed()).small.drawRight(r, x + w - 22.f, by + 10.f, openSays, kPurple);
            // B held on it: the row fills, and at full the song is deleted.
            if (bHeld_ && bDownAt_ != 0 && i == bRow_) {
                const float part = static_cast<float>(lastMs_ - bDownAt_) / static_cast<float>(kDeleteHoldMs);
                fill(r, x + 13, by + 1, static_cast<int>((w - 26) * (part > 1.f ? 1.f : part)), rowH - 6, faded(kBrass, 120));
                // On a patch of its own, so it is never written over the song's name. It says it cannot be
                // undone: nothing on the handheld brings it back (it goes to "deleted" on the card).
                const Font& font = fonts.within(&Fonts::small, kSongDeletingWords, w - 44.f);
                const float tw = font.width(kSongDeletingWords);
                fill(r, static_cast<int>(x + w - 22.f - tw - 8.f), by + 3, static_cast<int>(tw + 14.f), rowH - 10, kPanel);
                font.drawRight(r, x + w - 22.f, by + 10.f, kSongDeletingWords, kBrass);
            }
        }
        if (i == listCursor_) outline(r, x + 11, by - 1, w - 22, rowH - 2, kTeal, 2);
    }
    const bool onOpen = listCursor_ > 0 && songs_[static_cast<std::size_t>(listCursor_ - 1)] == session_.songName();
    const Hint list[] = {{"A", listCursor_ == 0 ? "new song" : onOpen ? "its revs" : "open"}, {"Y", "save a rev"},
                         {"B", "close"}, {"HOLD B", listCursor_ > 0 ? "delete" : nullptr}};
    hints(r, fonts, list, 4);
    return;
}

void SongScreen::drawRevList(SDL_Renderer* r, const Fonts& fonts, int x, int y, int w, int rowH, int shown, const char* saved) const {
    char text[96];
    char upper[48];
    std::snprintf(upper, sizeof upper, "REVS OF %s", session_.songName().c_str());
    for (char* c = upper; *c; ++c) *c = static_cast<char>(*c >= 'a' && *c <= 'z' ? *c - 32 : *c);
    fonts.small.draw(r, x + 12.f, y + 12.f, upper, kDim);
    fonts.small.drawRight(r, x + w - 12.f, y + 12.f, saved, kBrass);
    const int rows = static_cast<int>(revs_.size()) + kRevsFirst;
    const int first = revCursor_ < shown ? 0 : revCursor_ - shown + 1;
    for (int i = first; i < rows && i < first + shown; ++i) {
        const int by = y + 32 + (i - first) * rowH;
        box(r, x + 12, by, w - 24, rowH - 4, kPanel2, kLine);
        if (i == 0) {
            fonts.medium.draw(r, x + 22.f, by + 9.f, "+ SAVE A REV", i == revCursor_ ? kTeal : kText);
            const char* what = "THE SONG AS IT IS NOW"; // (clear of "+ SAVE A REV" beside it: at XL it is held at LARGE)
            fonts.within(&Fonts::small, what, w - 44.f - fonts.medium.width("+ SAVE A REV") - 12.f).drawRight(r, x + w - 22.f, by + 10.f, what, kDim);
        } else if (i == kNewNameRow) {
            fonts.medium.draw(r, x + 22.f, by + 9.f, "+ NEW NAME", i == revCursor_ ? kTeal : kText);
            const char* what = "TWO OTHER WORDS"; // (as THE SONG AS IT IS NOW beside SAVE A REV)
            fonts.within(&Fonts::small, what, w - 44.f - fonts.medium.width("+ NEW NAME") - 12.f).drawRight(r, x + w - 22.f, by + 10.f, what, kDim);
        } else {
            const int rev = revs_[static_cast<std::size_t>(i - kRevsFirst)];
            std::snprintf(text, sizeof text, "REV %d", rev);
            fonts.medium.draw(r, x + 22.f, by + 9.f, text, i == revCursor_ ? kTeal : kText);
            fonts.small.drawRight(r, x + w - 22.f, by + 10.f, session_.revWhen(rev).c_str(), kDim);
        }
        if (i == revCursor_) outline(r, x + 11, by - 1, w - 22, rowH - 2, kTeal, 2);
    }
    const Hint list[] = {{"A", revCursor_ == 0 ? "save a rev" : revCursor_ == kNewNameRow ? "new name" : "go back to this rev"}, {"Y", "save a rev"}, {"B", "songs"}};
    hints(r, fonts, list, 3);
}

// The list of instruments: a track added, or another instrument for one.
void SongScreen::drawInstrumentList(SDL_Renderer* r, const Fonts& fonts) const {
    char text[96];
    const int tracks = project_.trackCount();
    // Another instrument for a track that is there: what goes is said under the list (it cannot be undone).
    const int count = offeredInstrumentCount();
    const bool oneLine = listOneLine(count, changing_ >= 0);
    const int w = listW(count, changing_ >= 0), h = listH(count, changing_ >= 0), x = (kScreenW - w) / 2, y = listTop(count, changing_ >= 0);
    // One line a row: the names in a column as wide as the widest, in the small lettering (LARGE's, as the tight rows').
    float nameColumn = 0.f;
    if (oneLine)
        for (int i = 0; i < count; ++i) {
            const float named = fonts.fixed().small.width(offeredInstrument(i).listName);
            nameColumn = named > nameColumn ? named : nameColumn;
        }
    fill(r, 0, kTopBarH + 1, kScreenW, kScreenH - kTopBarH - kHintsH - 1, faded(kBg, 200));
    box(r, x, y, w, h, kPanel, kLine);
    if (changing_ >= 0) std::snprintf(text, sizeof text, "TRACK %d: CHANGE ITS INSTRUMENT", changing_ + 1);
    else std::snprintf(text, sizeof text, "TRACK %d: PICK AN INSTRUMENT", tracks + 1);
    fonts.small.draw(r, x + 12.f, y + 12.f, text, kDim);
    for (int i = 0; i < count; ++i) {
        const InstrumentInfo& info = offeredInstrument(i);
        const int by = y + 36 + i * listPitch(count, changing_ >= 0), bh = rowH(count, changing_ >= 0);
        char about[64];
        if (info.countPresets) std::snprintf(about, sizeof about, "%s, %d presets", info.about, builtInPresets(info.kind));
        else std::snprintf(about, sizeof about, "%s", info.about);
        box(r, x + 12, by, w - 24, bh, kPanel2, kLine);
        if (oneLine) {
            const Font& font = fonts.fixed().small;
            const float top = by + (bh - kListTailRoom - font.capHeight()) / 2.f + 1.f;
            font.draw(r, x + 24.f, top, info.listName, i == choice_ ? kTeal : kText);
            font.draw(r, x + 24.f + nameColumn + 16.f, top, about, kDim);
        } else if (bh >= 44) { // (the usual box: as it always was)
            fonts.large.draw(r, x + 24.f, by + 9.f * bh / 46.f, info.listName, i == choice_ ? kTeal : kText);
            fonts.within(&Fonts::small, about, w - 48.f).draw(r, x + 24.f, by + bh - 17.f, about, kDim); // (the longest at XL: held at LARGE)
        } else {
            // Nine instruments (MORPH's) close the rows up to 40 adding a track and 35 with the words under
            // them: the name in the medium lettering, both lines placed by their own heights in the box's
            // middle, each held at LARGE's where the size chosen would not fit (the box is a tight row).
            const Font& about2 = fonts.within(&Fonts::small, about, w - 48.f);
            const Font* name = &fonts.medium;
            if (name->capHeight() + about2.capHeight() + kListLineGap > bh - kListTailRoom) name = &fonts.fixed().medium;
            // Ten (the phone's, CLAIRAUDIENT's) close them to 32 with the words under them: the name in the small
            // lettering, as LARGE's, where the medium would not fit.
            if (name->capHeight() + fonts.fixed().small.capHeight() + kListLineGap > bh - kListTailRoom) name = &fonts.fixed().small;
            const Font& aboutFont = name == &fonts.medium ? about2 : fonts.fixed().small;
            // (Ten: a pixel closer, so both fit. Eleven, the phone's since LEGION, changing a track: closer by as much
            // again as the box needs, never under a pixel.)
            float gap = name == &fonts.fixed().small ? kListLineGap - 1.f : kListLineGap;
            const float spare = bh - kListTailRoom - name->capHeight() - aboutFont.capHeight();
            if (name == &fonts.fixed().small && spare < gap) gap = spare < 1.f ? 1.f : spare;
            const float used = name->capHeight() + gap + aboutFont.capHeight();
            const float top = by + (bh - kListTailRoom - used) / 2.f + 1.f; // (the second line's tails, "g" and "p", stay inside)
            name->draw(r, x + 24.f, top, info.listName, i == choice_ ? kTeal : kText);
            aboutFont.draw(r, x + 24.f, top + name->capHeight() + gap, about, kDim);
        }
        if (i == choice_) outline(r, x + 11, by - 1, w - 22, bh + 2, kTeal, 2);
    }
    if (changing_ >= 0 && offeredInstrument(choice_).kind != project_.tracks[changing_].kind) { // (A on the one it has changes nothing)
        const float ly = y + 36.f + count * static_cast<float>(listPitch(count, true)) + 4.f;
        for (int line = 0; line < 2; ++line)
            fonts.within(&Fonts::small, kChangeLostWords[line], w - 24.f).draw(r, x + 12.f, ly + line * 20.f, kChangeLostWords[line], kBrass);
    }
    const Hint list[] = {{"A", changing_ >= 0 ? "change to it" : "add the track"}, {"B", "cancel"}};
    hints(r, fonts, list, 2);
    return;
}

// X held on a repeat count: the scene's bars, each its tempo over its meter (dim where it follows
// the scene's), the picked one brass-edged and named above with its values.
void SongScreen::drawBarStrip(SDL_Renderer* r, const Fonts& fonts) const {
    const int scene = scene_;
    const int bars = project_.sceneBars(scene) < 1 ? 1 : project_.sceneBars(scene);
    const int pick = barPick_ < bars ? barPick_ : bars - 1;
    const int x0 = 8, w0 = 624, h0 = 58, y0 = ui::kScreenH - ui::kHintsH - 4 - h0;
    box(r, x0, y0, w0, h0, kPanel, kLine);
    char text[64];
    std::snprintf(text, sizeof text, "SCENE %d  BAR %d OF %d", scene + 1, pick + 1, bars);
    fonts.small.draw(r, x0 + 8.f, y0 + 4.f, text, kDim);
    const bool ownTempo = project_.barTempo[scene][pick] > 0.f, ownMeter = project_.barMeter[scene][pick] > 0;
    if (ownTempo) std::snprintf(text, sizeof text, "TEMPO %d", static_cast<int>(project_.barTempo[scene][pick]));
    else std::snprintf(text, sizeof text, "TEMPO FOLLOW");
    fonts.small.draw(r, x0 + 210.f, y0 + 4.f, text, ownTempo ? kText : kDim);
    if (ownMeter) std::snprintf(text, sizeof text, "%d STEPS", project_.barMeter[scene][pick]);
    else std::snprintf(text, sizeof text, "METER FOLLOW");
    fonts.small.draw(r, x0 + 370.f, y0 + 4.f, text, ownMeter ? kText : kDim);
    const int cw = (w0 - 16 - (bars - 1) * 4) / bars, cy = y0 + 18, ch = h0 - 23;
    for (int b = 0; b < bars; ++b) {
        const int cx = x0 + 8 + b * (cw + 4);
        box(r, cx, cy, cw, ch, b == pick ? kPanel2 : kPanel, kLine);
        std::snprintf(text, sizeof text, "%d", b + 1);
        fonts.small.draw(r, cx + 4.f, cy + 2.f, text, kDim);
        const bool tempo = project_.barTempo[scene][b] > 0.f, meter = project_.barMeter[scene][b] > 0;
        std::snprintf(text, sizeof text, "%.0f", tempo ? project_.barTempo[scene][b] : project_.barTempoNow(scene, b));
        fonts.small.drawCentered(r, cx + cw / 2.f, cy + 3.f, text, tempo ? kText : kDim);
        std::snprintf(text, sizeof text, "%d", meter ? project_.barMeter[scene][b] : project_.barMeterOf(scene, b));
        fonts.small.drawCentered(r, cx + cw / 2.f, cy + 3.f + fonts.small.capHeight() + 2.f, text, meter ? kText : kDim);
        if (b == pick) outline(r, cx - 1, cy - 1, cw + 2, ch + 2, kBrass, 2);
    }
}

void SongScreen::drawHints(SDL_Renderer* r, const Fonts& fonts) const {
    // ---- hints -------------------------------------------------------------------
    Hint list[8];
    int count = 0;
    const auto hint = [&](const char* key, const char* does) { list[count].key = key; list[count].does = does; ++count; };
    if (trackHoldPart_ > 0.f) {
        // B held on a track, its head filling: what is coming, said where it is confirmed.
        hint("HOLD B", kTrackDeletingWords);
    } else if (mixCardUp() && mixDice_) {
        hint("UP / DOWN", "pick");
        hint("LEFT / RIGHT", "set");
        hint("Y", "new roll");
        hint("B", "usual");
        hint("R1", "mix");
    } else if (mixCardUp() && mixFeel_) {
        hint("UP / DOWN", "pick");
        hint("LEFT / RIGHT", "set");
        hint("Y", "dice");
        hint("B", "all off");
        hint("R1", "dice page");
    } else if (mixCardUp()) {
        hint("UP / DOWN", "level");
        hint("LEFT / RIGHT", "pan");
        hint("B", "back to 0 DB, middle");
        if (feelHere()) hint("R1", "feel"); // the card's FEEL page (a synth track's)
    } else if (onMaster_) {
        hint("HOLD A", "level and pan of everything");
        hint("START", project_.playing ? "stop" : "play song");
    } else if (onHead_) {
        if (l1OnHead_) {
            hint("R1", project_.trackCount() < kNumTracks ? "copy this track" : "no room for a copy");
            hints(r, fonts, list, count);
            return;
        }
        hint("A", "instrument");
        hint("HOLD A", "mix");
        hint("R1", "name");
        hint("HOLD B", "delete");
        hint("Y", "mute");
        hint("X", "solo"); // (X does not hear the track on SONG: its DEVICE page does)
        hint("L1", session_.freezeTrack() == column_ ? "stop" : column_ >= 0 && column_ < project_.trackCount() && project_.tracks[column_].frozen ? "thaw" : "freeze");
    } else if (holding_ && onCell()) {
        hint("LEFT / RIGHT", "bars: 1, 2, 4, 8");
        if (isSynth(project_.tracks[column_].kind)) hint("UP / DOWN", "transpose"); // (the stick: an octave)
    } else if (holding_) {
        hint("UP / DOWN", "times the scene plays");
        hint("TAP A", "1 > 2 > 4 > 8");
        hint("LEFT / RIGHT", "steps in a bar");
    } else if (l1OnRepeat_ && column_ == kRepeatColumn && !onSongEnd()) {
        hint("UP / DOWN", "scene tempo");
        hint("LEFT / RIGHT", "steps in a bar");
        hint("B", "usual tempo, 16");
    } else if (xOnRepeat_ && column_ == kRepeatColumn && !onSongEnd()) {
        hint("LEFT / RIGHT", "bar");
        hint("UP / DOWN", "tempo");
        hint("L1 / R1", "meter");
        hint("X + B", "follow");
    } else if (onSongEnd() || column_ == kRepeatColumn) {
        if (onSongEnd()) hint("A", project_.songEnd == kSongStop ? "song end: stop" : "song end: loop");
        else {
            hint("HOLD A", "repeats");
            hint("TAP A", "1 > 2 > 4 > 8");
        }
        hint("R1", session_.copiedScene() < 0 ? "copy" : session_.copiedScene() == scene_ ? "clear" : "paste"); // (which scene: its brass mark)
        if (!onSongEnd()) hint("HOLD B", "empty"); // the scene's cells are emptied, one step of undo (no START: with it the bar runs over, as on a cell)
    } else if (column_ == addColumn()) {
        hint("A", "add a track");
        hint("START", project_.playing ? "stop" : "play song");
    } else {
        // All of these fit, with the help at the end (the bar is not left to drop any). Mute and solo
        // are the head's, where its hints say them (X solo here too ran 20 pixels over, 2026-11-15); "hold A + a direction changes it" is the help card's.
        hint("A", "open");
        hint("B", "empty");
        hint("HOLD B", "delete track");
        hint("R1", !cellCopied_ ? "copy" : copyTrack_ == column_ && copyScene_ == scene_ ? "clear" : "paste"); // (which cell: its brass mark)
        hint("SELECT", "songs");
    }
    hints(r, fonts, list, count);
}

} // namespace apotheca
