#pragma once
// The Song screen: tracks across, scenes down. Each cell is one bar of one
// track. The song plays scene 1 its number of times, then scene 2, and so
// on to the last scene with anything in it, then comes round.
//
// The same rule as everywhere: the stick moves, A acts, hold A and the stick
// turns the thing under the cursor, B deletes or empties.
//
//   on a cell          A opens it on the Pattern screen. B empties it (on its let go; held, it deletes the track).
//                      Hold A + stick left / right: how long it is, 1, 2, 4
//                      or 8 bars. Hold A + UP / DOWN: TRANSPOSE its notes a semitone
//                      (the stick up / down: an octave; Session::transposeCell). The scene lasts as long as its longest
//                      cell; a shorter one goes round under it, and is
//                      drawn once with a LOOPS mark.
//                      R1 copies it (brass); R1 on another cell pastes it there (on its let go), and
//                      the paste spends the copy; R1 on the copied cell clears it unpasted.
//   on a repeat count  (the column left of the tracks) hold A + stick up /
//                      down: how many times the scene plays. Tap A: 1, 2, 4, 8.
//                      R1 copies the whole scene; R1 on another row pastes it there (on its let go),
//                      and the paste spends the copy, as a cell's. Hold B half a second (G29): empty
//                      the whole scene (one step of undo).
//   on + TRACK         A, then pick the instrument: drums, Phazed, JAX-EP...
//   on a track's head  (up from the top scene) tap A: its instrument. R1, on its let go: its name.
//                      Hold B: delete it.
//                      Hold A + UP / DOWN: its LEVEL, a dB a press; + LEFT / RIGHT: its PAN.
//                      The stick, with A held, for big moves. B with A held: back to the usual
//                      level and pan (0 DB, the middle). A changed one has a brass mark on its head.
//   on MASTER          (the head at the right-hand end) the same: hold A, the master's level and pan.
//   START              play the song from the cursor's scene
//   SELECT             the list of songs: start a new one, or open another.
//                      There is no "save": the song is kept as you go.
//     L1 in the list   files over WiFi, on or off. On, it shows an address to
//                      open in a browser on the same network.
//     Y in the list    save a rev: the song as it is now, to come back to (X hears).
//     NEW NAME         (the open song's revs, second row) A: a new name for it (two words, rolled
//                      again each press)
//     hold B on a song     delete it: hold for a second while the row fills.
//                      It goes to a "deleted" folder on the card, not to nothing.
//                      A tap of B only closes the list. START plays and stops with it open (G39).
//     A on the open song   its revs. A on one goes back to it; where the
//                      song was is kept as a rev first.

#include "screen.hpp"
#include <SDL.h>

#include <memory>
#include <string>
#include <vector>

#include "auto_lane.hpp"
#include "dice_page.hpp"
#include "input.hpp"
#include "session.hpp"
#include "ui.hpp"

namespace apotheca {

// Names to give a track, picked on the SETUP screen (the handheld has no
// keyboard; any other name can be typed on the sound-designer page). The
// first puts the instrument's own name back.
extern const char* const kTrackNames[];
extern const int kTrackNameCount;

// What the mixer card says: "-6 DB", "0 DB", "+3 DB"; "L 30", "MIDDLE", "R 12".
void mixLevelWords(int db, char* out, int size);
void mixPanWords(int pan, char* out, int size);
// The stick turning LEVEL and PAN (A held on a head here, or on FX's MIX line): whole dB, and pan steps, a second,
// however far it is pushed (times STICK SPEED).
constexpr float kMixDbPerSecond = 24.f, kMixPanPerSecond = 60.f;

class SongScreen : public Screen {
public:
    // A head not at its usual level or pan: a brass square this big, this far in from its top left corner.
    static constexpr int kMixMarkSize = 6, kMixMarkInset = 3;
    // LIGHT COLOUR at TRACK (Session::trackColoursShown): a bar of the track's ring colour along the foot of
    // its head, kHueMarkH high and ending kHueMarkFoot above the head's lower edge, kHueMarkInset in from each
    // side, a line of the dim lettering over it (so it has an edge on a light theme). Under the name, clear
    // of the M / S mark and the mixer's mark, which are at the head's top.
    static constexpr int kHueMarkH = 2, kHueMarkFoot = 1, kHueMarkInset = 3;
    // The cursor's edge on the grid (a cell, a REPEATS box, a head, + TRACK, MASTER): kCursorPx pixels, from one
    // outside the box to one inside it (owner, 2026-11-28: "difficult to see what cell you have selected"; it
    // was 2, one outside and the box's own edge). One outside is all there is: the columns are one pixel apart.
    // The copied cell's and scene's brass ring stands kCopiedInset in, clear inside it.
    static constexpr int kCursorPx = 3, kCopiedInset = 2;
    // B held this long on a track deletes it; the warning bar starts after the wait.
    static constexpr Uint32 kTrackHoldWaitMs = 500, kTrackHoldMs = 2000;
    static constexpr Uint32 kSceneHoldMs = ui::kHoldUndoneMs; // B held this long on a repeat count empties the whole scene (one step of undo: G29)
    // A held this long on a head is the mixer, not a tap: its card comes up, and letting go then never
    // taps, turned or not (owner, 2026-11-14: a look at the level must not tap).
    static constexpr Uint32 kMixCardMs = 300;
    // What the hints bar says while the head fills (the head has room for one word).
    static constexpr const char* kTrackDeletingWords = "deleting the track: cannot be undone";
    // Under the list of instruments when a track's is being changed: what goes with the old one.
    static constexpr const char* kChangeLostWords[2] = {"UNSAVED PATCHES WILL BE LOST.", "THIS CANNOT BE UNDONE."};
    static constexpr int kChangeLostH = 44;
    // The list of instruments: a box of rows kInstrumentPitch apart, its top at kListY, or higher where it
    // would reach the hints bar (six instruments since PHYSIC, with what goes said under them: 46 higher).
    static constexpr int kListY = 70, kInstrumentPitch = 52, kListBottom = ui::kScreenH - ui::kHintsH - 8;
    // Seven instruments (ACID's, 2026-11-16) and the words under them do not fit at the usual pitch even
    // standing as high as the top bar lets: only then the rows close up (47, a pixel between boxes).
    static constexpr int kListRoom = kListBottom - ui::kTopBarH - 1;
    static constexpr int listPitch(int instruments, bool changing) {
        return 46 + instruments * kInstrumentPitch + (changing ? kChangeLostH : 0) <= kListRoom ? kInstrumentPitch : (kListRoom - 46 - (changing ? kChangeLostH : 0)) / instruments;
    }
    // A row's box: 46 high, or a pixel short of the pitch where the rows close up (eight since CLOUD:
    // 46 adding a track, 41 with the words under them), its two lines placed within it.
    // Between a closed-up row's two lines (the name, in capitals, and what it is), and the room the second
    // line's tails and the outline take (3 and a pixel either end): both lines fit a box of their sum.
    static constexpr float kListLineGap = 4.f;
    static constexpr float kListTailRoom = 5.f;
    // (Eleven, the phone's since LEGION, changing a track: a pitch of 30, where the boxes share their edge instead,
    // so the two lines keep a pixel between them.)
    static constexpr int rowH(int instruments, bool changing) {
        return listPitch(instruments, changing) <= 30 ? listPitch(instruments, changing) : listPitch(instruments, changing) - 1 < 46 ? listPitch(instruments, changing) - 1 : 46;
    }
    // (Twelve, the phone's since TORSION, changing a track: a pitch of 27, where two lines no longer fit a box. There
    // the box is wider and each row is one line, the name and then what it is, beside it.)
    static constexpr int kOneLineUnder = 30, kListW = 340, kListWideW = 600;
    static constexpr bool listOneLine(int instruments, bool changing) { return rowH(instruments, changing) < kOneLineUnder; }
    static constexpr int listW(int instruments, bool changing) { return listOneLine(instruments, changing) ? kListWideW : kListW; }
    static constexpr int listH(int instruments, bool changing) { return 46 + instruments * listPitch(instruments, changing) + (changing ? kChangeLostH : 0); }
    static constexpr int listTop(int instruments, bool changing) {
        return kListBottom - listH(instruments, changing) < kListY ? kListBottom - listH(instruments, changing) : kListY;
    }
    // On a song's row while B is held on it.
    static constexpr const char* kSongDeletingWords = "CANNOT BE UNDONE"; // (short: the song's name shares the row)
    float trackDeletePart() const { return trackHoldPart_; }
    explicit SongScreen(Session& session) : session_(session), project_(session.project), cellBeforeCopy_(new CellClip) {}

    void onButton(const ButtonEvent& event, const Input& input) override;
    void update(const Input& input, Uint32 nowMs) override;
    void draw(SDL_Renderer* renderer, const Fonts& fonts) const override;

    // For tests and stills.
    void moveCursorTo(int scene, int column); // column -1 is the repeat count; trackCount() is + TRACK
    int cursorScene() const { return scene_; }
    int topScene() const { return top_; } // the first scene shown
    int cursorColumn() const { return column_; }
    bool cursorOnHead() const { return onHead_; }
    bool cursorOnMaster() const { return onMaster_; }
    void shouldersPressed() { l1OnHead_ = l1DownHead_ = dupArmed_ = nameArmed_ = scenePasteArmed_ = cellPasteArmed_ = false; } // (the App: all four shoulders, a panic: R1 let go copies and pastes nothing, L1 let go freezes nothing)
    // The copied cell (the App, a panic begun with R1, as the Session's scene and bar): how many times R1 has copied
    // or cleared one, and that R1's copy or clear taken back, the cell as copied just before it.
    unsigned cellCopies() const { return cellCopies_; }
    void takeBackCellCopy();
    bool copyKeyHeld() const { return l1OnHead_; }             // L1 is held on a track's head: R1 copies the track
    static int headMarkWidth(const Fonts& fonts, const char* letter); // a head's M or S mark, made to its letter
    bool mixing() const { return mixing_; } // A is held on a head (a track's or MASTER): the directions are the mixer's
    void showMixCardForStill() { mixShown_ = mixTimed_ = true; } // (a still is taken before kMixCardMs has gone by)
    bool mixCardUp() const { return mixing_ && (mixShown_ || mixTurned_); } // ...and its card is drawn: held kMixCardMs, or something turned
    bool mixOnFeel() const { return mixing_ && mixFeel_; } // ...turned by R1 to the track's FEEL page (a synth track's head)
    int feelPicked() const { return feelPick_; }             // ...the one of its three UP / DOWN picked (kTrackFeelTime..)
    bool mixOnDice() const { return mixing_ && mixDice_; } // ...turned by R1 again to its DICE page (dice_page.hpp)
    int dicePicked() const { return dicePick_; }             // ...the one of its five UP / DOWN picked (kDiceSpreadRow..)
    void moveToMaster() { onHead_ = false, onMaster_ = true; }
    // The tabs (G46, the App): SONG opens with the cursor on the cell being worked on (project track and
    // scene). movedToCell: the cell the cursor is on, if the cursor was moved on this visit (a direction,
    // the stick, or moveCursorTo) and is on a cell (not a head, + TRACK, MASTER or REPEATS). (L3 opens on
    // MASTER: a cell is reached from there only by a move, so it needs nothing of its own.)
    void openOnWorkingCell();
    bool movedToCell(int* track, int* scene) const;
    // Where the cursor is and whether it moved: the App keeps it at a panic's first shoulder, whose L2 / R2 on
    // the way may open SONG (and move its cursor), and puts it back with the tab.
    struct Visit { int scene, column, top; bool onHead, onMaster, moved; };
    Visit visit() const { return {scene_, column_, top_, onHead_, onMaster_, movedThisVisit_}; }
    void putBack(const Visit& p) { scene_ = p.scene, column_ = p.column, top_ = p.top, onHead_ = p.onHead, onMaster_ = p.onMaster, movedThisVisit_ = p.moved; }
    // The mixer card while A is held on a head: placed under the head (for the tests to read).
    static constexpr int kMixCardW = 136, kMixCardH = 62;
    // Its FEEL page: three rows kFeelRowPitch apart from 4 down, each the words and, kFeelBarY under them, a bar.
    static constexpr int kFeelRowPitch = 19, kFeelBarY = 14;
    // Its DICE page: the same rows, five, so the card is taller there.
    static constexpr int kDiceCardH = 4 + kDiceRows * kFeelRowPitch + 2;
    struct Place { int x, y; };
    Place mixCard() const;
    SDL_Rect headRect(int track) const; // a track's head (or MASTER's, kMasterTrack) as it is drawn
    bool choosing() const { return choosing_; }
    bool listingSongs() const { return listing_; }
    bool barTimingOpen() const { return xOnRepeat_; } // X held on a repeat count: the bars' strip (for tests)
    int barPicked() const { return barPick_; }         // ...the bar picked in it (for tests)
    bool listingRevs() const { return listing_ && revsOpen_; }
    int listCursor() const { return revsOpen_ ? revCursor_ : listCursor_; }
    const std::vector<std::string>& listedSongs() const { return songs_; }
    void scenesMoved(int from, int by); // a scene put in or taken out (NEXT SCENE): the cursor, the copied cell and a paste on its way stay on the scene they were on
    // The scene the cursor is on: a cell's row or its REPEATS box (the song end's empty row too); -1 off the
    // scenes (a track's head, + TRACK, MASTER). SELECT + Y and SELECT + L2 / R2 act on it here (the App).
    int sceneUnderCursor() const { return onHead_ || onMaster_ || column_ == addColumn() ? -1 : scene_; }
    void selectWasUsed() { cancelSelectTap(); } // SELECT did something else: letting go is not a tap
    void callOffDelete() { dropTrackHold(true); } // (the App, while another screen is up: B held through a tab and back deletes nothing; a quick tap then a tab is a tap)
    // AT END: the REPEATS box of the first empty row, just past the song's last scene, is where the
    // song ends. It shows a loop (LOOP) or a stop square (STOP), and A there switches them.
    int songEndRow() const { return project_.sceneCount() < kMaxScenes ? project_.sceneCount() : -1; } // -1: every row is a scene
    bool onSongEnd() const { return !onMaster_ && column_ == kRepeatColumn && scene_ == songEndRow(); }
    static constexpr const char* kRepeatsWord = "REPEATS"; // the column's word, over the boxes
    static constexpr int kRepeatsWordY = 34 + 24;          // (kGridTop + 24: 10 above the first box; it stood 20 above)
    SDL_Rect repeatBox(int scene) const; // a scene's REPEATS box as it is drawn (w 0: not in view)
    SDL_Rect cellBox(int track, int scene) const; // a cell's box as it is drawn (w 0: not in view)
    static void drawSongEnd(SDL_Renderer* r, int cx, int cy, int end, SDL_Color color); // the mark, centred on (cx, cy)

private:
    static constexpr int kRepeatColumn = -1;
    static constexpr int kMostRows = 8;
    int rowsShown() const;   // the rows there are to show (the song's, the next free one, the cursor's)
    int visibleRows() const; // ...of them on the screen at once
    int rowH() const;        // a row's height: fewer rows, taller
    void keepInView();       // top_ moved to show the cursor, and no empty rows below the last

    int addColumn() const { return project_.trackCount() < kNumTracks ? project_.trackCount() : -2; } // -2: no such column
    int lastColumn() const { return project_.trackCount() < kNumTracks ? project_.trackCount() : kNumTracks - 1; }
    bool onCell() const { return !onMaster_ && column_ >= 0 && column_ < project_.trackCount(); }
    int masterX() const; // where the MASTER head starts
    int mixTrack() const { return onMaster_ ? kMasterTrack : column_; }
    void mixStep(Button direction); // A held on a head: a dB up or down, a step of pan left or right
    // The card's FEEL page (owner, 2026-12-05): A held on a SYNTH track's head, R1 turns the card to the track's FEEL
    // (feel_rule.hpp, TrackFeel) and back. UP / DOWN pick, LEFT / RIGHT set, Y the dice, B all three OFF.
    bool feelHere() const { return onHead_ && !onMaster_ && column_ >= 0 && column_ < project_.trackCount() && isSynth(project_.tracks[column_].kind); }
    void feelTurn(Button direction);
    void feelRoll();
    void feelOff();
    void feelStick(float x, float y, float dt); // the stick on the FEEL page (and DICE's): one way a push, clicks
    void diceTurn(Button direction);
    void diceRoll();
    void diceOff();
    bool onPage() const { return mixFeel_ || mixDice_; } // (FEEL or DICE: the card's pages that click)
    void pageTurn(Button direction) { if (mixDice_) diceTurn(direction); else feelTurn(direction); }
    void moveCursor(Button direction, bool pressed = false); // pressed: a press of the D-pad itself, not a run of it or the stick
    void setRepeats(int count);
    void playFromCursor(); // START: the song from the cursor's scene, or stop it

    // onButton(), in its parts (song_screen.cpp). Those that return a bool: true when the press was theirs.
    void listButton(const ButtonEvent& event, const Input& input);
    void choosingButton(const ButtonEvent& event, const Input& input);
    bool mixerButton(const ButtonEvent& event, const Input& input, bool deleteCalledOff);
    bool headButton(const ButtonEvent& event, const Input& input);
    void aButton(const ButtonEvent& event, bool deleteCalledOff);
    void r1Button(const ButtonEvent& event);
    void directionButton(Button b);
    // draw(), in its parts (song_screen.cpp).
    void drawHeads(SDL_Renderer* r, const Fonts& fonts, int colW, SDL_Color cursorColor) const; // the tracks', + TRACK and MASTER
    void drawSceneRow(SDL_Renderer* r, const Fonts& fonts, int row, int colW, SDL_Color cursorColor) const;
    void drawCell(SDL_Renderer* r, const Fonts& fonts, int t, int scene, int y, int colW, SDL_Color cursorColor, bool inSong, bool playingHere) const;
    void drawMixCard(SDL_Renderer* r, const Fonts& fonts) const;
    void drawSongList(SDL_Renderer* r, const Fonts& fonts) const;
    void drawRevList(SDL_Renderer* r, const Fonts& fonts, int x, int y, int w, int rowH, int shown, const char* saved) const;
    void drawInstrumentList(SDL_Renderer* r, const Fonts& fonts) const;
    void drawHints(SDL_Renderer* r, const Fonts& fonts) const;
    void stepBars(int by);
    void stepSceneTempo(int scene, int by);
    void stepSceneMeter(int scene, int by);
    void clearCell(int track, int scene);
    struct CellCopy { // R1's cell, as it was copied: edits after COPY never leak into the paste
        bool has = false;
        TrackKind kind = TrackKind::None;
        int bars = 1;
        std::uint8_t fill = kFillNone; // its FILL (fill_rule.hpp): its bar is drums / notes [kFillSlot]
        DrumPattern drums[kMaxBars];
        NotePattern notes[kMaxBars];
        float automation[kAutoLanes][kAutoSteps];
    };
    void copyCell(const CellCopy& from, int toTrack, int toScene);
    struct CellClip { // the copied cell, all of it: whether one is, the copy, and where it came from
        bool copied = false;
        CellCopy copy;
        int track = 0, scene = 0;
    };
    void rememberCellClip(); // just before R1 copies or clears a cell: what takeBackCellCopy puts back
    void pasteCellHere(int toTrack, int toScene);

    Session& session_;
    Project& project_;
    int changing_ = -1;   // the instrument list is up to change this track's (-1: to add a track)
    bool onHead_ = false; // the cursor is on a track's head (its name), above the top scene
    bool onMaster_ = false; // ...or on MASTER, the head at the right-hand end
    bool addFromHeads_ = false; // on + TRACK, come to along the heads: left goes back to the last head, not its cell
    bool mixing_ = false;   // A is held on a head: the directions turn its level and pan
    bool mixTurned_ = false; // ...and something was turned, so letting go is not a tap (a tap on a track's head names it)
    bool mixShown_ = false, mixTimed_ = false; // ...held kMixCardMs: the card is up, and letting go is not a tap either
    Uint32 mixSince_ = 0;
    float mixSavedDb_ = 0.f, mixSavedPan_ = 0.f; // the stick's part-steps saved up
    bool mixFeel_ = false; // ...and R1 turned the card to the track's FEEL page (let go of A: the next hold opens on LEVEL / PAN)
    int feelPick_ = 0;     // the FEEL page's row picked; kept from one hold to the next
    bool mixDice_ = false; // ...R1 again: the track's DICE page (R1 once more: LEVEL / PAN)
    int dicePick_ = 0;     // the DICE page's row picked; kept from one hold to the next
    std::uint32_t dice_ = 0x9E3779B9u; // the FEEL page's Y
    float feelSaved_ = 0.f;            // the stick's clicks on the FEEL page, saved up
    bool feelWas_ = false, feelWait_ = false; // ...pushed last frame; pushed already when the page came (it does nothing until let go)
    int feelAxis_ = 0;                 // ...the way this push took: 0 none yet, 1 up / down, 2 sideways
    int scene_ = 0;
    int column_ = 0;
    int top_ = 0; // first scene shown
    bool movedThisVisit_ = false; // the cursor was moved since SONG was opened on the cell worked on (G46)
    bool choosing_ = false; // the instrument list is open
    int choice_ = 0;        // its place in kInstruments

    bool holding_ = false;  // A is held on a repeat count
    bool turned_ = false;   // ...and the stick or D-pad changed it, so letting go is not a tap
    float saved_ = 0.f;     // part-steps of the repeat count saved up
    // The stick on a repeat count, A or L1 held (gesture audit G14): one job a push, as on the grids.
    enum class RepeatAxis { None, UpDown, Sideways };
    RepeatAxis repeatAxis_ = RepeatAxis::None;
    float repeatSideSaved_ = 0.f; // part-steps of the scene's steps (A) or its meter (L1) saved up
    bool repeatSideWas_ = false;  // ...and the stick was over last frame
    void repeatStick(float x, float y, float dt); // A or L1 held on a repeat count: the stick does what the D-pad does
    // TRANSPOSE (easywins batch 3): A held on a cell, UP / DOWN a semitone, the stick up / down an octave.
    int transposed_ = 0;    // how far this hold has moved the cell, for what is said
    float savedY_ = 0.f;
    bool stickWasYHeld_ = false;
    void transpose(int by);

    bool listing_ = false;  // the list of songs is open
    std::vector<std::string> songs_; // as it was when the list opened (or a song came from the WiFi page), newest first
    unsigned songsSeen_ = 0;         // Session::songsArrived() when songs_ was last read for it
    int listCursor_ = 0;    // 0 is NEW SONG
    bool bHeld_ = false;    // B is down on a song's row
    Uint32 bDownAt_ = 0;    // ...since when
    int bRow_ = 0;
    void cancelSelectTap() { selectAlone_ = false; }
    bool revsOpen_ = false; // ...and inside it, the open song's revs
    std::vector<int> revs_; // newest first
    int revCursor_ = 0;     // 0 is SAVE A REV, 1 NEW NAME, then the revs
    static constexpr int kNewNameRow = 1, kRevsFirst = 2;
    int savedRev_ = 0;      // the rev Y just saved, to say so
    void openRevList();
    bool selectAlone_ = false; // SELECT went down and nothing else has since

    bool trackHold_ = false, trackHoldTimed_ = false; // B is being kept held on a track
    Uint32 trackHoldSince_ = 0;
    int trackHoldColumn_ = 0, trackHoldScene_ = 0; // ...where it went down: the stick leaving it calls it off, as the scene's
    bool trackHoldOnHead_ = false;                 // ...on the track's head or on its cell (the stick's DOWN leaves a head with no press)
    void armTrackHold();
    bool atTrackHold() const { return column_ == trackHoldColumn_ && scene_ == trackHoldScene_ && onHead_ == trackHoldOnHead_; }
    // The hold ends. `tap`: what ended it (B let go, a move, any other press but A) came while the bar had not
    // begun, so it was a tap of B, and a tap on a cell empties the cell B went down on (on a head, nothing).
    void dropTrackHold(bool tap);
    bool sceneHold_ = false, sceneHoldTimed_ = false; // B is being kept held on a repeat count
    Uint32 sceneHoldSince_ = 0;
    float sceneHoldPart_ = 0.f;
    int sceneHoldScene_ = 0; // ...on this scene (leaving it calls it off)
    float trackHoldPart_ = 0.f;
    bool cellCopied_ = false; // R1 copied a cell: the clipboard carries it (cellCopy_)
    CellCopy cellCopy_;
    int tracksSeen_ = -1; // track count last frame: a change clears the copy (its cell moved)
    bool cellPasteArmed_ = false; // R1 went down on another cell with one copied: let go, it pastes there
    int cellPasteTrack_ = 0, cellPasteScene_ = 0; // ...on this cell (where it went down, wherever the cursor is now)
    // DUPLICATE A TRACK: L1 held on a track's head, then R1 (COPY A BAR's keys). It is done when R1 is LET
    // GO with L1 still held, so all four shoulders (a panic) never copy a track on the way.
    bool l1OnHead_ = false; // L1 went down on a track's head, and is held
    bool l1DownHead_ = false; // ...on this head (let go there, tapped nothing else: it freezes)
    int l1DownColumn_ = -1;
    bool l1OnRepeat_ = false; // L1 went down on a repeat count, and is held: up and down its tempo, left and right its meter
    bool xOnRepeat_ = false;  // X went down on a repeat count, and is held: the scene's bars' own tempo and meter (the strip)
    int barPick_ = 0;         // ...the bar picked in it (kept from one hold to the next)
    void stepBarTempo(int scene, int bar, int by);
    void stepBarMeter(int scene, int bar, int by);
    void clearBarTiming(int scene, int bar);
    void drawBarStrip(SDL_Renderer* r, const Fonts& fonts) const;
    bool dupArmed_ = false; // ...and R1 went down after it
    bool nameArmed_ = false; // R1 went down on a track's head: let go, it names the track (unless the cursor left the heads)
    bool scenePasteArmed_ = false; // R1 went down on a repeat count with a scene copied: let go, it pastes there
    int scenePaste_ = 0;           // ...on this scene (where it went down, wherever the cursor is now)
    int copyTrack_ = 0, copyScene_ = 0;
    std::unique_ptr<CellClip> cellBeforeCopy_; // (on the heap: eight bars of a cell)
    unsigned cellCopies_ = 0;

    Button repeating_ = Button::None;
    ui::Repeat repeat_; // the held direction's repeats (ui.hpp)
    Uint32 lastMs_ = 0;
    float stickX_ = 0.f, stickY_ = 0.f;
    bool stickWasX_ = false, stickWasY_ = false;
};

} // namespace apotheca
