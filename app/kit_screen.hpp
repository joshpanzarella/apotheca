#pragma once
// The Device screen for a drum track: the kit, a lane to a row.
//
// Each lane plays its built-in drum, or a recording (a WAV file from the
// "samples" folder). A recording can be FITTED: stretched, at the same pitch,
// to last a number of steps at the song's tempo, so a loop stays in time
// whatever the tempo is.
//
//   the stick or D-pad moves: up / down through the lanes, left / right
//   between SOUND, FIT, CHOKE, SOURCE and EDIT (round the ends).
//   SOUND   tap A: the list of recordings (sample_picker.hpp), to pick one
//           quickly; on a lane with a synth voice, its VOICE view (below). Or
//           hold A + up / down: from the built-in drum UP each recording, one at
//           a time, and DOWN the twelve synth models (KICK ... NOISE, each at its
//           usual knobs). B: the drum back. B with A still held: the lane as it was when A went down
//           (Session::keepSound, as the KIT stop's), heard; A then does nothing more until pressed again.
//   FIT     hold A + up / down: OFF, 1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64 steps (read as bars of the
//           scene's meter where they are whole: 12 in 3/4 is 1 BAR).
//           A tap of A on a recording: the bars it fills at the tempo (laneFitFor). B: off.
//           Hold A + LEFT / RIGHT on a recording: THE TEMPO FROM THIS LOOP (loopTempo): the song's tempo
//           so it fills 1, 2 or 4 bars, the nearest first, then RIGHT more bars (faster), LEFT fewer;
//           FIT goes to those bars. One step of undo, the tempo with it.
//   CHOKE   hold A + up / down: NONE, 1, 2. A hit on a lane in a group cuts
//           the other lanes of that group (the closed hat cuts the open one:
//           a new kit has its two hats in 1). B: none.
//   SOURCE  where the lane's sound comes from (owner, 2026-11-28: "nothing to suggest I can even change that
//           lane"): BUILT IN (brass), SYNTH (teal) or SAMPLE (purple). Hold A + up / down: one a push (a
//           choice: the D-pad does not run on, the stick clicks once a push), the ends stop, in SOUND's
//           order: DOWN from BUILT IN the SYNTH, UP the SAMPLE.
//             BUILT IN  the lane's own drum (setLaneSample "").
//             SYNTH     the DRUM SYNTH model for the lane's place at its usual knobs (sourceModel: lane 1's KICK,
//                       CRASH's the CYMBAL).
//             SAMPLE    a sample needs a file: the list of recordings opens (A held or not), as A on SOUND opens
//                       it. B in it puts the lane back as A's press found it (Session::putSoundBack).
//           B with A held: as it was (putBack). B: the built-in drum. A tap of A does nothing.
//   EDIT    the sound's picture: tap A opens the lane's EDIT view (below).
//   KIT     up from lane 1 (easywins batch 7, kit presets): the kit's own stop, where SOUND's heading
//           stood: a box like a lane's with KIT, the kit the track's is (a built-in, one of your own, or
//           YOUR OWN) and two arrows (owner, 2026-11-28: a player did not see a kit could be picked).
//           LEFT / RIGHT, A held or not: the kit before / after, one a press (a choice), the stick once a push.
//           hold A + up / down: the kit after / before in the list (the built-in kits, then your
//           own, then the samples folders: batch S1, a folder's recordings on the lanes by name,
//           Session::loadFolderKit), put on at once; B with A still held: the kit as it was when A went down, heard.
//           Y: SAVE the kit as it is now as KIT 1, KIT 2... Hold B a second on one of your own:
//           delete its file (the track keeps its sound).
//   Y       CATCH (on its let go): the last bars the song played become a recording on this lane, fitted
//           to their steps. Hold Y + LEFT / RIGHT: 1, 2 or 4 bars; hold Y + UP / DOWN: of THE MIX (as it
//           was heard) or one track alone (batch S3; catch_key.hpp). The line says what a let go catches.
//   R1      RECORD from a USB microphone or interface onto this lane: once
//           to start (it waits for sound), again to stop. Twenty seconds at most.
//           While a take waits or runs, R1 on any lane or column stops it, and on the KIT stop
//           (not in the EDIT and VOICE views, where the recording line is not shown).
//   L1      SLICES: the PATTERN tab, zoomed into this lane's recording cut
//           into slices, for chopping a break (pattern_screen.hpp)
//   X       hear the lane, for as long as X is held (to the recording's end);
//           let go, it fades. A tap is heard for a moment (Session::kAuditionMs).
//   START   play / stop
//
// The EDIT view (owner, 2026-11-16: "rudimentary sample editing"): the lane's sound in the shared view
// (edit_view.hpp, which the SAMPLER's EDIT is too), every box of it. The file on the card is never written.
//   R1 in it: SAVE A COPY (batch S1): what the lane plays, as EDIT and FIT make it, written as a new
//           recording beside its file ("amen 1"); the lane keeps its sound (Session::saveLaneSound)
//
// The VOICE view (DRUM SYNTH, docs/plans/drumsynth-plan.md; apotheca/drum_synth.hpp): laid out as the
// EDIT view. The top box is the MODEL, with the made sound's picture; under it the eight knob places,
// two rows of four (a place the model does not use is an empty box the cursor passes by).
//   the stick or D-pad moves among the boxes (up from the first row: the MODEL)
//   hold A + up / down: turns the box by a step (the stick through its range in about a second, however
//           far it is pushed). On MODEL: the model before / after, at its usual knobs (the stick one at
//           once, then at twice the held D-pad's pace).
//           Hold A + left / right on MODEL: the model's named voice before / after (drum_voices.hpp:
//           CLASSIC, then the built-in data's), written in brass after the model while the dials are its
//   B       the box to its usual value; on a box already there, on MODEL, or straight after Y, back to the kit.
//           HELD: every knob to the model's usual, as the bar fills (undo brings them back)
//   Y       ROLL: the knobs shown rolled, each inside the middle of its range (25 to 75); the model stays
//   L1 / R1 the synth lane before / after (the ends stop)
//   X       hear the lane (held: to its end). A knob turned is heard, with the song stopped

#include "redraw.hpp"
#include "screen.hpp"
#include <SDL.h>

#include <memory>
#include <string>
#include <vector>

#include "edit_view.hpp"
#include "catch_key.hpp"
#include "input.hpp"
#include "sample_picker.hpp"
#include "session.hpp"
#include "ui.hpp"

namespace apotheca {

// FIT's stops, and how FIT and CHOKE read (on this screen and on the sound designer's page). 3, 6, 12, 24
// and 48 came in with batch S1 (2026-11-25, sampling-gaps.md), so a 3/4 bar (12) and its 2 and 4 bars are
// stops: a 3/4 CATCH stepped away from 12 could not get back to it.
constexpr int kLaneFits[] = {0, 1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64};
constexpr int kLaneFitCount = sizeof kLaneFits / sizeof kLaneFits[0];
// "OFF", "4 STEPS", "1 BAR", "2 BARS": bars of the scene's meter, `meter` steps a bar (12 in 3/4 reads 1 BAR;
// batch S1: it counted 16-step bars, so 12 read 12 STEPS and 48 read 3 BARS in 3/4).
void laneFitText(int steps, int meter, char* text, std::size_t size);
// ...where bars differ: 1, 2 and 4 bars are `s1`, `s2` and `s4` steps. A fit that is none of them
// reads STEPS (in a regular scene the multiples read BARS, as above).
void laneFitTextBars(int steps, int s1, int s2, int s4, char* text, std::size_t size);
// A tap of A on FIT (gesture audit G45): the steps a sound `seconds` long fills at `tempo` (a step is
// 15 / tempo seconds), rounded to FIT's stops in a meter of `meter` steps a bar: a stop under a bar (1,
// 2, 3, 4, 6, 8 or 12 steps), or 1, 2 or 4 bars; the nearest by ratio, since a stretch is one (24 steps in
// 4/4 are 2 bars, not 1). 0 where any of the three is not above 0.
int laneFitFor(float seconds, float tempo, int meter);
// ...where 1, 2 and 4 bars are `s1`, `s2` and `s4` steps (a stop under the first bar stays under it).
int laneFitForBars(float seconds, float tempo, int s1, int s2, int s4);
// THE TEMPO FROM THIS LOOP (batch S1; hold A + LEFT / RIGHT on FIT): the whole tempo at which a loop
// `seconds` long fills 1, 2 or 4 bars of `meter` steps, within kMinTempo..kMaxTempo. `by` 0: the one
// nearest `tempo` by ratio. `by` +1 / -1: from a tempo that is one of them already, the one with twice /
// half the bars (faster / slower); from any other tempo, the nearest. Writes the bars into `bars`. 0 where
// none is in the tempo's range, or past the end (4 bars and +1, 1 bar and -1: nothing changes).
float loopTempo(float seconds, float tempo, int meter, int by, int* bars = nullptr);
// ...where 1, 2 and 4 bars are `s1`, `s2` and `s4` steps.
float loopTempoBars(float seconds, float tempo, int s1, int s2, int s4, int by, int* bars = nullptr);
const char* laneChokeText(int group);                      // "NONE", "1", "2"

class KitScreen : public Screen {
public:
    explicit KitScreen(Session& session) : session_(session), project_(session.project) {}

    void onButton(const ButtonEvent& event, const Input& input) override;
    void recordKey() override; // L3: R1's recording, from a lane or the list of recordings
    void update(const Input& input, Uint32 nowMs) override;
    void draw(SDL_Renderer* renderer, const Fonts& fonts) const override;
    unsigned stirring() const override { // (redraw.hpp)
        return (!said_.empty() && lastMs_ < saidUntil_ ? kStirScreenSaid : 0u) | (head_.at(lastMs_) >= 0.f ? kStirPlayhead : 0u) | picker_.stirring();
    }

    // For tests and stills.
    void goTo(int lane, int column) { lane_ = lane; column_ = column; }
    int cursorLane() const { return lane_; }
    int cursorColumn() const { return column_; }
    bool fitsByTap() const;
    bool choosingCatch() const { return catchKey_.held(); } // Y held: CATCH's choice (for tests) // a recording on the lane, found: a tap of A on FIT fits it to its bars (G45)
    const std::string& said() const { return said_; }
    const ui::Playhead& playhead() const { return head_; }
    enum { kSound, kFit, kChoke, kSource, kEdit, kColumns }; // (kEdit: the sound's picture)
    // SOURCE's three, in its order (hold A + UP goes right along it).
    enum Source { kSourceSynth, kSourceBuiltIn, kSourceSample, kSources };
    Source sourceOf(int lane) const;
    static const char* sourceText(Source source); // "SYNTH", "BUILT IN", "SAMPLE"
    static int sourceModel(int lane);             // the DRUM SYNTH model for a lane's place: KICK, SNARE, CL HAT, OP HAT, CLAP, TOM, RIM, CYMBAL
    // The lanes' rows, from under the column heads down to the SIGNAL strip (ui::kAboveScope).
    static constexpr int kLaneTop = 50, kLaneGap = 4;
    static constexpr int kKitBoxY = 29, kKitBoxH = 18; // the KIT stop's box, between the top bar and lane 1
    static constexpr int kLaneRowH = (ui::kAboveScope + kLaneGap - kLaneTop) / kDrumLanes;
    // The columns at the right of SOUND: FIT TO, CHOKE, SOURCE, the sound's picture (to the screen's edge, 8 in).
    // SOURCE stands where THE RECORDING's heading was (owner, 2026-11-28); the picture is narrower for it.
    static constexpr int kSoundX = 8, kSoundW = 190; // (was 250: the drum names left a lot of room; EDIT takes it)
    static constexpr int kFitX = kSoundX + kSoundW + 4, kFitW = 96, kChokeX = kFitX + kFitW + 4, kChokeW = 70, kSourceX = kChokeX + kChokeW + 4, kSourceW = 86;
    static constexpr int kWaveX = kSourceX + kSourceW + 4, kWaveW = ui::kScreenW - 8 - kWaveX;
    SamplePicker& picker() { return picker_; }
    const SamplePicker& picker() const { return picker_; }

    // The EDIT view. Laid out as the sampler's page: the sound's box at the top (its picture as tall
    // as the box allows), then two rows of four boxes down to the SIGNAL strip.
    bool editing() const { return edit_.isOpen(); }
    void openEdit(int row = 0);
    int editRow() const { return edit_.row(); }
    float deletePart() const { return edit_.isOpen() ? edit_.deletePart() : deletePart_; } // the hold-B bar, 0..1
    static constexpr int kEditY = EditView::kY, kEditH = EditView::kH, kEditWaveY = EditView::kWaveY, kEditWaveH = EditView::kWaveH;
    static constexpr int kEditRowY = EditView::kRowY, kEditRowGap = EditView::kRowGap, kEditRowH = EditView::kRowH;
    static constexpr int kEditBoxX = EditView::kBoxX, kEditBoxStep = EditView::kBoxStep, kEditBoxW = EditView::kBoxW;
    static constexpr Uint32 kDeleteHoldMs = EditView::kDeleteHoldMs; // EDIT's and VOICE's every box back: undo brings them back (G29)
    static constexpr const char* kDeletingWords = EditView::kDeletingWords; // in the heading while the bar fills
    // A box turned is heard ONCE, when the turning is done (owner, 2026-11-17: heard at every step it
    // "sounds odd and you can't really hear what has changed"): A let go, the D-pad and the stick at
    // rest, kHearAfterMs since the last change, and the new sound made (not MAKING IT...). X hears at once.
    static constexpr Uint32 kHearAfterMs = EditView::kHearAfterMs;
    bool hearOwed() const { return hearOwed_ || edit_.hearOwed(); }
    int hears() const { return hears_; } // sounds this screen has begun (for the tests)

    // The VOICE view: on a synth lane, its model and knobs (the EDIT view's layout). A place of -1 is
    // the MODEL box; 0 to 7 the knobs (drumsynth::Place).
    bool voicing() const { return voicing_; }
    void openVoice(int place = -1);
    int voicePlace() const { return voicePlace_; }
    static constexpr int kVoiceModel = -1;
    static constexpr const char* kVoiceDeletingWords = "PUTTING EVERY KNOB BACK TO ITS USUAL";
    static constexpr int kRollLow = 25, kRollHigh = 75; // ROLL: each knob somewhere in here
    // KIT PRESETS: the kit's stop, for tests and stills.
    bool onKit() const { return onKit_; }
    void goToKit() { onKit_ = true, lane_ = 0; }
    float kitDeletePart() const { return kitDeletePart_; }
    static constexpr Uint32 kKitDeleteMs = ui::kHoldForGoodMs; // (a kit's file: for good)
    static constexpr const char* kKitDeletingWords = "DELETING THE KIT: CANNOT BE UNDONE";
    // A hold of B that never saw its let go (L2 / R2 turned the tab, SELECT went to SONG): called off, so the
    // bar does not come back full (App::update, while another screen is up): the kit's, EDIT's and VOICE's
    // and the list of recordings'.
    void callOffDelete();

private:
    TrackData& trk() { return project_.current(); }
    const TrackData& trk() const { return project_.current(); }
    void press(Button direction);
    void stepSound(int by);
    void stepFit(int by);
    void stepChoke(int by);
    void stepSource(int by);
    bool sourcePushed_ = false; // SOURCE with A held: the stick is pushed (it clicks once a push)
    void voiceButton(const ButtonEvent& event, const Input& input);
    void voicePress(Button direction);
    void voiceUpdate(const Input& input, Uint32 nowMs, float dt);
    void setVoice(const drumsynth::Voice& voice); // kept, and heard if the song is stopped
    void drawVoice(SDL_Renderer* r, const Fonts& fonts) const;
    // draw(), in its parts (kit_screen.cpp).
    void drawVoicePage(SDL_Renderer* r, const Fonts& fonts, const char* name) const;
    void drawLaneRow(SDL_Renderer* r, const Fonts& fonts, int lane, SDL_Color cursorColor) const;
    void drawHints(SDL_Renderer* r, const Fonts& fonts) const;
    void hear(bool held = false); // held: X is down, and it sounds until X is let go
    void hearFromList(SamplePicker::Hear how); // the list of recordings' preview (SamplePicker::Hear)

    Session& session_;
    Project& project_;
    int lane_ = 0, column_ = kSound;
    // The KIT stop (up from lane 1).
    bool onKit_ = false;
    bool kitPushed_ = false; // the stick pushed sideways on the KIT stop: one kit a push (a choice)
    bool kitDeleting_ = false, kitDeleteTimed_ = false;
    Uint32 kitDeleteSince_ = 0;
    float kitDeletePart_ = 0.f;
    void stepKit(int by);
    std::vector<std::string> folders_; // the samples folders as kits, after the kits (batch S1), as they were when A went down
    unsigned foldersSeen_ = 0;         // sampleFiles() folders_ was read at: behind, the next step reads it again
    bool holding_ = false; // A is held
    bool stepped_ = false; // ...and something was changed with it, so letting go is not a tap
    void putBack(const Input& input); // B with A held on SOUND or the KIT stop: the sound as A went down (G12)
    bool stickWait_ = false; // ...the stick still pushed then: it moves nothing until it comes back to the middle
    void fitToItsBars();
    void tempoFromLoop(int by); // hold A + LEFT / RIGHT on FIT: THE TEMPO FROM THIS LOOP (batch S1)
    void saveSound();           // R1 in the EDIT view: what the lane plays, as a new recording (batch S1)
    SamplePicker picker_;
    void openPicker(bool bySource = false);
    void catchBar(); // Y: the last bars the song played, onto this lane (the list of recordings with nothing in it asks too)
    CatchKey catchKey_; // Y's tap and its held choice (catch_key.hpp)
    void record();   // R1: record from the input onto this lane, or stop
    unsigned sampleFilesSeen_ = 0; // sampleFiles() the picker's lists were read at: behind, it reads them again
    std::vector<std::string> names_; // the recordings there were when A went down
    unsigned namesSeen_ = 0;         // sampleFiles() names_ was read at: behind, the next step reads it again
    ui::Playhead head_; // where the lane last heard has got to
    int headLane_ = -1;
    bool headHeld_ = false; // head_ runs for as long as X holds the sound
    std::string said_; // what the last catch came to, shown for a moment
    Uint32 saidUntil_ = 0;
    bool wasRecording_ = false;
    float saved_ = 0.f;
    bool stickWas_ = false;
    Button repeating_ = Button::None;
    ui::Repeat repeat_; // the held direction's repeats (ui.hpp)
    Uint32 lastMs_ = 0;
    EditView edit_{session_, project_}; // the EDIT view (edit_view.hpp)
    bool reversePushed_ = false; // VOICE: the stick is pushed on MODEL's up / down: it clicks once a push
    bool deleting_ = false, deleteTimed_ = false, bBack_ = false; // B held; bBack_: its tap goes back to the kit
    // Y (VOICE's roll) was the last press, on this box: a B straight after it goes back
    // to the kit and keeps what Y set (gesture audit G16, 2026-11-25: it put the box under the cursor back).
    bool yJust_ = false;
    int yBox_ = 0;
    bool bLeavesAfterY(int box) const { return yJust_ && yBox_ == box; }
    Uint32 deleteSince_ = 0, changedAt_ = 0;
    bool hearOwed_ = false; // a box was turned and its sound is not heard yet
    int hears_ = 0;
    void hearWhenDone(const Input& input, Uint32 nowMs);
    float deletePart_ = 0.f;
    bool voicing_ = false;
    int voicePlace_ = kVoiceModel;
    unsigned rolls_ = 0; // ROLL's count: the next roll is another
    int voicePicked_ = 0; // the named voice last picked on MODEL (where LEFT / RIGHT go on from when the dials are turned)
    float turnedVoice_ = 0.f; // the stick's part-turned knob
};

} // namespace apotheca
