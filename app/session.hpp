#pragma once
// What every screen shares: the engine, the project, which screen is showing,
// and the few actions that are the same everywhere.

#include <SDL.h>

#include <atomic>
#include <functional>
#include <cstdint>
#include <memory>
#include <thread>
#include <string>
#include <vector>

#include "apotheca/engine.hpp"
#include "chords.hpp"
#include "recorder.hpp"
#include "scope_ring.hpp"
#include "samples.hpp"
#include "song_file.hpp"
#include "synth_spec.hpp"
#include "transfer.hpp"
#include "wifi.hpp"
#include "midi.hpp"
#include "designer.hpp"
#include "lights.hpp"
#include "turbo.hpp"
#include "project.hpp"
#include "auto_lane.hpp"
#include "tap_tempo.hpp"
#include "loading.hpp"
#include "record_quantize.hpp"

namespace apotheca {

struct Project;
// How many frames the song lasts once through, at this sample rate (bounce.cpp).
long long songFrames(const Project& project, float sampleRate);
// The song as a Standard MIDI file (Type 1): every scene as many times as it plays, one track per
// track, drums as General MIDI on channel 10 (bounce.cpp). For the tests as well as the bounce.
std::string midiFileBytes(const Project& song, const std::string& title);

// WHERE A BOUNCE ENDS (bounce.cpp). After the song's last step the bounce
// runs on for as long as there is sound: echoes, a hall, drums ringing out.
//   - Sound is anything at or over kBounceFloor: one step of a 16-bit file,
//     90 dB under full. Less than that is not in the file anyway.
//   - It is over when there has been none for kBounceQuietSeconds. That must
//     stay longer than the longest gap between two echoes
//     (kLongestEchoGapSeconds, 6 seconds: REVERSE at a half note and 40 BPM
//     gives a hit back two windows later; DELAY and TAPE wait 3 at most), or a
//     sparse echo would be taken for the end. It was 4 until REVERSE came.
//   - The file ends kBounceAfterSeconds after the last sound.
//   - A tail never runs past kBounceCapSeconds: the last kBounceFadeSeconds
//     before the cap are faded out, so it is not a click. The cap is longer
//     than any delay or reverb takes to die away at any setting
//     (kLongestTailSeconds in the engine: effects_test measures it).
constexpr float kBounceFloor = 3.1e-5f;
constexpr float kBounceQuietSeconds = 7.f;
constexpr float kBounceAfterSeconds = 0.5f;
constexpr float kBounceCapSeconds = 480.f;
constexpr float kBounceFadeSeconds = 1.f;
constexpr const char* kBouncesInSamples = "bounces"; // a ToSamples bounce's folder, inside the samples folder
constexpr const char* kFrozenInSamples = "frozen";   // a freeze's folder, inside the samples folder ("frozen/BASS 1")
// A ToSamples bounce's length in steps: 4, 2 or 1 whole bars of the scene's meter, the most it has within twenty
// seconds (kCatchLongest); a scene under a bar, all of it (bounce.cpp).
int samplesBounceSteps(const Project& song, int scene, float rate);

// Listens to a bounce's tail, block by block, and says when it is over and
// how much of it belongs in the file. No engine, no file: it can be tested
// with made-up sound.
class BounceTail {
public:
    explicit BounceTail(float sampleRate, float capSeconds = kBounceCapSeconds);
    // The next block of the tail: interleaved stereo, `frames` of it. The fade
    // before the cap is put on the block here (and nothing is left past the
    // cap). False: that was the last block; do not render another.
    bool take(float* block, int frames);
    long long seen() const { return seen_; } // frames taken so far
    // How many of them belong in the file, as far as is known yet: up to
    // kBounceAfterSeconds past the last sound, and never past the cap.
    long long keep() const;
    bool capped() const { return seen_ >= cap_; } // it ran into the cap, and was faded out

private:
    long long seen_ = 0, lastSound_ = 0, cap_, fade_, quiet_, after_;
};

enum class View { Song, Pattern, Pads, Effects, Mods, Device, Settings }; // (the order of the tabs; never saved by number. PADS
                                                                          // and INST swapped places: owner, 2026-12-04)

// Somewhere to record from: a USB microphone or interface. The app gives the
// session one (main.cpp, through SDL); the tests give it a made-up one.
struct AudioInput {
    virtual ~AudioInput() = default;
    virtual bool start() = 0;                     // false: nothing to record from
    virtual void stop() = 0;
    virtual int read(float* out, int most) = 0;   // mono samples at 48 kHz that have come in since last asked
};

// A hit's step effects, as the engine is told them (Command::SetStepFx).
Command stepFxCommand(int track, int scene, int bar, int lane, int step, const StepFx& fx);

// Where a scene is after the ones from `from` on have moved one place (a NEXT SCENE put in, by = 1;
// taken back, -1), as the engine works it out: never off the song. Whatever holds a scene's number
// follows it so (the playing, a recording, the copies and the SONG screen's cursor).
inline int movedScene(int scene, int from, int by) { return scene >= from && scene + by >= 0 && scene + by < kMaxScenes ? scene + by : scene; }
// ...and is it the one that falls off the end (the last, when one is put in)? A copy of it goes: its scene is gone.
inline bool sceneFallsOff(int scene, int from, int by) { return scene >= from && (scene + by < 0 || scene + by >= kMaxScenes); }

class Session {
public:
    Session(Engine& engine, Project& project);
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    Engine& engine;
    Project& project;
    View view = View::Pattern;

    // START. `song` plays the scenes in order from `project.scene`; otherwise
    // that one scene loops.
    void togglePlay(bool song);

    // Too loud, and no time to find out why: everything stops and the
    // output shuts, at once, for as long as `held`. Let go, and it opens
    // again when what was sounding has died away.
    void panic(bool held);

    // Tell the engine how long the song is, if that has changed.
    void syncSong();

    // Give the next free track an instrument. False when all twelve are used.
    bool addTrack(TrackKind kind);
    // DUPLICATE A TRACK (easywins batch 6): a copy of `track` (its instrument, sound, effects, sends,
    // MODs, mixer, mute, every scene's patterns and automation, its name) put right after it, the
    // tracks after a place down. Returns the copy's place, or -1 (no such track, or twelve already).
    // The song is sent to the engine again, as when a track is deleted; undo keeps its steps (each has
    // the track twice from then: doubleTrackText). The copy itself is not undone: hold B deletes it.
    int duplicateTrack(int track);
    // Another instrument on a track that is there. Its patterns stay: notes carry over between the
    // instruments played from the keys, and a drum pattern waits untouched under a synth (and the
    // other way about). The new instrument starts on its first sound; the track's effects, name and
    // mute stay; its automation goes (the knobs it moved are not the new instrument's). The song stops.
    bool setTrackKind(int track, TrackKind kind);
    // Take a track out of the song, with everything on it; the tracks after it move down one.
    // The song stops. It cannot be undone, and the last track cannot be removed.
    bool removeTrack(int track);

    // Hear a synth note for a moment. update() lets go of it.
    void audition(int track, int pitch, float velocity);

    // X HELD (owner, 2026-11-14): a recording is heard for as long as X is held, to its end, and
    // stops when X is let go: the sampler's note is let go (its RELEASE runs), a drum lane's
    // audition fades in 3 ms (Command::StopAudition). A tap still sounds kAuditionMs. Pressed
    // again, it starts again from the top. `owner` is the screen that asked: App lets go when
    // X is not held, when another screen is up or another track is picked (keepHearing), and
    // Play, a new song and panic let go too.
    static constexpr Uint32 kAuditionMs = 350;
    void auditionHeld(int track, int pitch, float velocity, const void* owner);  // a synth track (the sampler): this key
    // A chord's keys, held as one and let go together (the roll's X on a chord, gesture audit G33). heard_ names
    // the first; every key is held in its Sounding (kHeldOn).
    void auditionHeld(int track, const int* pitches, int count, float velocity, const void* owner);
    int keysHeld() const { int n = 0; for (const Sounding& s : sounding_) n += s.track >= 0 && s.until == kHeldOn ? 1 : 0; return n; } // (for the tests)
    void hearLaneHeld(int track, int lane, float level, const void* owner, float start = 0.f, float part = 0.f); // a drum lane
    void letGoHeard(Uint32 lasts = kAuditionMs); // X let go: it stops `lasts` after it began (a tap: kAuditionMs), or now if that has gone by
    void keepHearing(bool xHeld, const void* screen);
    // The list of recordings' preview (owner, 2026-11-15): what was begun held is let go to stop
    // `ms` after it began (half the recording), or, let go already and still sounding, its stop
    // is moved there (X: on to its end). The built-in drum, heard whole, has no stop to move.
    void hearFor(Uint32 ms);
    // What `owner` began is still heard: X still holds it, or it was let go and has not stopped.
    bool hearingOn(const void* owner) const { return heard_.track >= 0 && heard_.owner == owner && (heard_.held || (heard_.ends != 0 && now_ < heard_.ends)); }
    // What `owner` began stops now (the list's cursor moved on). Nothing else is touched.
    void stopHeard(const void* owner);
    bool hearingHeld() const { return heard_.track >= 0 && heard_.held; }
    int heardLane() const { return heard_.lane; } // the drum lane last heard (-1: a synth's key, or none)
    // When what X held stops, or stopped (now, for one cut by panic or a new song); 0 while X is
    // still held, when nothing has been heard, or when nothing stops it (the built-in drum tapped:
    // heard whole). The line across a recording's picture ends there.
    Uint32 heardEnds() const { return heard_.held ? 0 : heard_.ends; }
    void update(Uint32 nowMs);

    // ---- chord packs ----------------------------------------------------------------
    // There is always at least the built-in pack. The song remembers which
    // one it picks from, by name.
    std::vector<ChordPack> packs;
    void useChordFolder(const std::string& folder) { chordFolder_ = folder; packs = loadChordPacks(folder); }
    int packIndex() const;       // the song's pack; the built-in one if it is not here
    void choosePack(int index);  // wraps round

    // ---- effects ---------------------------------------------------------------------
    // Two slots on every track and two on the master (track kMasterTrack).
    // `track` may be kMasterTrack, or kEchoBus / kSpaceBus (one slot each: what the bus holds).
    EffectData& effectData(int track, int slot) { return busOfTrack(track) >= 0 ? project.busEffects[busOfTrack(track)] : (track == kMasterTrack ? project.masterEffects[slot] : project.tracks[track].effects[slot]); }
    const EffectData& effectData(int track, int slot) const { return busOfTrack(track) >= 0 ? project.busEffects[busOfTrack(track)] : (track == kMasterTrack ? project.masterEffects[slot] : project.tracks[track].effects[slot]); }
    void setEffect(int track, int slot, EffectKind kind); // goes in at its usual settings
    void setEffectParam(int track, int slot, int index, float value); // 0..1
    // EACH TYPE'S OWN SETTINGS (owner, 2026-11-14): a slot remembers the settings of each type of its family it
    // has been switched away from (COMP -> DUCK -> COMP gives the COMP back as it was left, to the bit). Kept
    // in memory only, never in the song file: forgotten when another family or EMPTY goes in the slot
    // (setEffect), when another song opens (applyProject), when the track is given another instrument, and
    // with the track when it is deleted (the tracks after it take theirs with them). The FX screen asks it
    // (switchEffectType in fx_screen.hpp). `track` as effectData's: a track, kMasterTrack, or a bus.
    void rememberType(int track, int slot, const EffectData& settings); // under settings.kind
    bool rememberedType(int track, int slot, EffectKind kind, float out[kEffectParams]) const; // false: none kept
    void forgetTypes(int track, int slot);
    // How much of a track goes to a bus (0 ECHO, 1 SPACE), 0..1. Written as automation like any setting.
    void setSend(int track, int bus, float value);
    // GLIDE FROM, a synth track's: which key of the moment before its glides come from (kFromTop and
    // the rest, apotheca/glide_rule.hpp). A step of undo, as a send or a sound is.
    void setGlideFrom(int track, int type);
    // FEEL: a drum lane's HUMAN TIME and HUMAN LEVEL, each 0..100 (feel_rule.hpp). Live: the engine is told at
    // once, and hits asked for from then on go by it. A step of undo (seen by soundMark, as GLIDE FROM is).
    void setLaneFeel(int track, int lane, int time, int level);
    // FEEL, a synth track's: HUMAN TIME, HUMAN LEVEL and LENGTHS for every note, each 0..100 (feel_rule.hpp,
    // TrackFeel). Live, as a lane's; undone (soundMark sees it). Not on a drum track; frozen: UNFREEZE FIRST.
    void setTrackFeel(int track, int time, int level, int lengths);
    // DICE, a synth track's (dice_rule.hpp): its notes' keys rolled, live. Kept in the song, not in a preset; a step
    // of undo by the usual marks (soundMark). A track made a kit loses it.
    void setNoteDice(int track, const NoteDice& dice);
    void setLaneSwing(int track, int lane, int amount); // SWING, 0..100 (held there)
    void setSongSwing(int amount);                     // the song's swing, 0..100 (no undo, as the tempo)
    void setTrackDivide(int track, float rate);        // its clock divide (held to the four rates; undone)
    // A drum lane's volume, 0..1 (the drum grid's lane name, and the sound designer's page). Not a step
    // of undo, as it never was.
    void setLaneLevel(int track, int lane, float level);
    // CHOKE: a drum lane's group, kChokeNone, 1 or 2 (drums.hpp; anything else is NONE). The engine is told
    // at once. A step of undo (seen by soundMark, as FEEL is).
    void setLaneChoke(int track, int lane, int group);
    // A new kit's groups: its two hats in CHOKE 1 (the closed hat cuts the open one), the rest in none.
    // A drum track added, a new song's first track, a track given the kit, the first song on a card.
    void chokeNewKit(int track);
    // MOD 1 or 2 of a track (mod 0 or 1): the whole of it, held to what it can be. One that is OFF,
    // or aimed at something that does not fit the track (mods.hpp: an empty slot, a choice, a macro
    // on a track with none), is stored OFF, blank. A step of undo, as GLIDE FROM is. True if the
    // track holds what was asked for (false: it was put OFF, or there is no such track or MOD).
    // `record` false: never written into its DEPTH lane, WRITE on or not (a preset putting its MODs in).
    bool setMod(int track, int mod, const ModSettings& settings, bool record = true);
    const ModSettings& modData(int track, int mod) const;
    // A MOD's DEPTH as it is now: while the song plays, where its DEPTH lane's automation has it in
    // the scene playing (batch 7), else its own (exactly).
    float modDepthShown(int track, int mod) const;
    // X HELD on a knob with a MOD while the song is stopped (owner's call E): the engine runs the
    // MODs in `mask` (bit 0 MOD 1, bit 1 MOD 2) of `track`, counted from now as from Play
    // (Command::ModAudition), so the gesture is heard. The screen asks every frame X is held there;
    // a command goes only when what runs changes. Mask 0 lets go. While the song plays nothing is
    // sent (its MODs run), and after it stops the next ask starts it again. `owner` is the screen:
    // App lets go when X is up, another screen is up or another track picked (keepModsHeard), and
    // a new song and panic let go too.
    void hearMods(int track, unsigned mask, const void* owner);
    void keepModsHeard(bool xHeld, const void* screen);
    unsigned modsHeard(int track) const { return track == modsHeard_.track ? modsHeard_.mask : 0u; } // for the tests

    // ---- recordings on drum lanes ----------------------------------------------------
    // A lane of a drum track plays the built-in drum, or a WAV file from the
    // sample folder. A lane can be FITTED: stretched, at the same pitch, to
    // last a number of steps at the song's tempo. That is worked out on
    // another thread and swapped in when ready; when the tempo changes it is
    // worked out again.
    void useSampleFolder(const std::string& folder) { sampleFolder_ = folder; }
    std::vector<std::string> sampleNames() const;
    unsigned sampleFiles() const { return sampleFiles_; } // how many times the card's sample lists changed (WiFi): open pickers read them again
    unsigned songsArrived() const { return transfer_.songsReceived(); } // songs sent, restored or deleted from the page: an open song list reads the card again
    // Delete a recording's file from the samples folder. Lanes that were playing it go back to
    // their built-in drum (a sampler: to none). False if there is no such recording.
    std::vector<std::string> sampleFolders() const; // the folders in the samples folder, two levels, the empty ones too
    // A multisample's plan: the picked file's set as its names spell it (planMultisample), the notes nearest
    // the picked one's capped to kMaxZoneNotes, each note's layers softest first culled to what kMaxZones leaves
    // room for. Pure names: the app thread plans, the guard asks, and a job thread (or the LoadAll path in place)
    // reads. The sampler's list plans from it too, so its marks say what a pick would play.
    struct ZoneCandidate {
        std::string name;
        int note = 60, layer = 5;
    };
    struct ZonePlan {
        std::vector<std::vector<ZoneCandidate>> notes; // each note's layers, culled
        bool single = true;                            // one note of one layer: no set, one recording
    };
    static ZonePlan planMultisample(const std::vector<std::string>& have, const std::string& name);
    // A folder's set as the sampler's list and the designer page mark it: played from the folder's
    // note nearest middle C (a lower one first on a tie; "": no noted file), counted "12 NOTES"
    // (", 3 LAYERS" past one layer).
    static std::string multisampleFrom(const std::vector<std::string>& have, const std::string& folder);
    static std::string multisampleCount(const ZonePlan& plan);
    int sampleUses(const std::string& name) const; // how many drum lanes and sampler tracks of the open song have it on
    bool deleteSample(const std::string& name); // for good: the lanes and tracks it was on go back to their drum, no step of undo
    // What the handheld does to the samples folder itself (the list of recordings: carry, + NEW FOLDER,
    // hold B on an empty folder), and how it went.
    enum class FileJob { Done, Same, TooLong, Taken, NotEmpty, Failed, NotSaved, Moving, Copying, Busy }; // NotSaved: done, but a song that names it could not be written (a full card). Moving: done, and the saved songs are following (following()). Copying: a card that will not rename, so it is being written again in its new place, off the screen's thread: nothing has changed yet, and carryDone() then says how it went. Busy: another is being copied.
    // Move a recording to another folder (or out of every folder), under the name `to`: its file is
    // renamed (the long way where the card will not), the open song follows (recordingChanged: the
    // name only, the sound plays on), the open song is written, and every saved song and rev that
    // names it follows, a few a frame (followLater: Moving while they do). Nothing is written over (Taken, case not
    // counted); the folder it goes to must be there already; `to` must fit kSampleNameRoom (TooLong).
    FileJob moveSample(const std::string& from, const std::string& to);
    // A carry being copied (Copying): true until Session::update has taken the copy's end. Then
    // carryResult() is how the whole move went (Done, NotSaved, Moving or Failed), once, counted by carriesDone().
    bool carryCopying() const { return carry_ != nullptr; }
    FileJob carryResult() const { return carryResult_; }
    unsigned carriesDone() const { return carriesDone_; }
    // A new, empty folder: "name", or "folder/name" inside one of the first level.
    FileJob makeSampleFolder(const std::string& name);
    // Only an EMPTY folder is deleted: NotEmpty if anything at all is in it (a file that is no recording too).
    FileJob deleteSampleFolder(const std::string& name);
    // A recording's file was changed from outside (the WiFi page), and the open song follows.
    // Renamed or moved (`from` and `to`): every lane and sampler track that used the old name
    // uses the new one, and goes on playing the sound it has: nothing is read again. Deleted
    // (`to` empty): they keep the name and are marked missing, as they would be the next time
    // the song was opened. Sent (`from` empty): one that was missing by that name is read.
    // A recording of that base name that turns up anywhere (`to` in another folder) is taken by
    // one that was missing, if it is the only one (findMissing). None of it is a step of undo, and
    // every step of undo follows a rename or a move (undoFollows), as the saved songs do. `stepsFollow`
    // false: the caller has them follow itself (Session::update, every change of a frame in one pass).
    void recordingChanged(const std::string& from, const std::string& to, bool stepsFollow = true);
    // Recordings that were renamed or moved while a song was shut. A lane or sampler track whose
    // recording is not where the song says takes the one of the same base name (the part after
    // the folder) from the root of the samples folder or one of its folders, if there is EXACTLY
    // ONE and it reads. None, or two: it stays missing, never a guess. Run when a song or a rev
    // is opened; the changed name is saved as any change is. `label`: only those of that base
    // name. Returns how many were found. The folder is listed once, and only if something is missing.
    // A recording found is no step of undo, and the steps of undo name it where it was found.
    int findMissing(const std::string& label = "");
    int sampleLookups() const { return lookups_; } // how many times findMissing has listed the folder (tests)
    // The page renamed or moved recordings (`first` to `second`, in order): every saved song and
    // rev in the song folder that names one names the new one (renameRecordings), written beside
    // itself and moved into place, with the date it had. Pairs with a name that is no
    // recording's (one sent or deleted has an empty side) are passed over. The open song's own file is left to
    // recordingChanged and the autosave. Returns how many files were written.
    int savedSongsFollow(const std::vector<std::pair<std::string, std::string>>& renames, int* failed = nullptr); // failed: those that name one and could not be written
    // THE SAME, A FEW FILES A FRAME (owner, 2026-11-15: a carry let go froze the screen while every
    // saved song and rev was read and written; on the handheld, a recording in forty songs with
    // their revs, seconds). `followLater` lists the files now and goes through them in `update`:
    // up to kFollowReadsAFrame read, and no more after one is written (a write waits for the card).
    // BEFORE any file is touched it writes what is still owed (`kOwedFile` in the song folder, with
    // writeTextFile), rewrites that as each batch of renames is done and deletes it at the end; a
    // program stopped part-way finishes it the next time the song folder is opened, before any
    // song is (useSongFolder). A file gone through twice is no harm: it no longer names the old
    // place. Anything that reads or renames a saved song first finishes what is owed (followNow).
    // If the list cannot be written, it is all done at once, as before.
    void followLater(const std::vector<std::pair<std::string, std::string>>& renames);
    void followNow();                                   // finish what is owed, at once
    bool following() const { return !follows_.empty(); } // saved songs are still being gone through
    int followFailures() const { return followFailures_; } // files that named one and could not be written, since the program started
    static constexpr int kFollowReadsAFrame = 8;
    static const char* const kOwedFile;                 // "renames-owed.txt"
    // "" brings the drum back (and takes a synth voice off); START and END go back to the whole. A step of
    // undo with the name (soundMark): undo puts the old sound back with its own cut and voice.
    // THE MEMORY GUARD: a recording that would not fit in memory is not put on (nothing changes, NO MEMORY said);
    // while a song, a kit or a step of undo is put back (LoadAll), the name is kept and the lane left NOT LOADED.
    void setLaneSample(int track, int lane, const std::string& name);
    // DRUM SYNTH (apotheca/drum_synth.hpp): the lane's sound made from a voice, in place of a recording
    // (its name is emptied) or the built-in drum. Made here, or on the helper thread past
    // drumsynth::kWorkInAFrame, and handed to the engine as a recording is. A voice that is not on puts
    // the built-in drum back. Another model (or a voice where there was none) puts START and END back
    // to the whole, as another recording does; a knob turned keeps them. A step of undo (soundMark).
    void setLaneSynth(int track, int lane, const drumsynth::Voice& voice);
    void setLaneFit(int track, int lane, int steps);                  // 0: as recorded
    // THE TEMPO FROM THIS LOOP (batch S1, 2026-11-25; KitScreen, loopTempo): the song's tempo to `bpm` and the lane's
    // FIT to `bars` bars of the scene's meter, as ONE step of undo, and that step puts the tempo back too (no
    // other change of tempo is undone). False: not a drum lane, or a tempo out of range.
    bool setTempoFromLoop(int track, int lane, float bpm, int bars);
    // A lane's sound as slices, for chopping a break. How many there are: sixteen,
    // or one to a step if the recording is fitted to more than a bar (32 for two
    // bars, 64 for four), EVEN; or its own cuts (below). And whether a hit plays just its
    // slice and stops, or runs on until the next hit on the lane.
    int laneSlices(int track, int lane) const;
    int evenSlices(int track, int lane) const; // ...as EVEN: FIT's steps past half a bar (12 is 12), else 16
    void setLaneOneSlice(int track, int lane, bool on);
    // SLICES AT THE HITS (batch S2, sampling-gaps.md #2; apotheca/slice_rule.hpp): a lane's own cuts in
    // place of its EVEN slices, found where its hits land or moved, added and deleted by hand. Parts of
    // what the lane plays (0..1), as a hit's start is; the first is the top. laneSlices counts them.
    float laneCutAt(int track, int lane, int k) const;        // where slice k begins (round again past the last)
    int laneSliceAt(int track, int lane, float start) const;  // the slice a start falls in
    float lanePartAt(int track, int lane, float start) const; // what ONE SLICE plays from a start
    float laneCutStep(int track, int lane, float start, int by) const; // the next cut up (by > 0) or down, round the ends
    // As they are, no hit moved (a song read, undo, a kit put on): the engine told, and ONE SLICE's share.
    void setLaneCuts(int track, int lane, const LaneCuts& cuts);
    enum class Cut { Done, Same, Finding, NoSound, Top, Full, NoRoom };
    // The SENSITIVITY: 0 EVEN, 1..10 cut where the lane's hits land. Every hit of the lane (each scene, each
    // bar) follows: one in order (its step's own slice) stays in order, each step its own slice of the new cuts
    // (round again past the last); any other goes to the cut at or before where it starts (a hit, if it was
    // playing one). The hits are found once a sound
    // (a shape): at once on a short one, else on a thread of their own (Finding: put on, at the SENSITIVITY
    // last asked, when found; `update` collects it). NoSound: no recording there, or its shape still made.
    Cut cutLaneAtHits(int track, int lane, int sense);
    bool findingHits(int track, int lane) const; // the lane's hits are being found meanwhile
    int senseShown(int track, int lane) const;   // ...the SENSITIVITY last asked for then, else the lane's
    static constexpr int kFindInAFrame = 192000; // a sound this long (4 s) or shorter is looked at at once (about 1.4 ms on the desk)
    // By hand. Cut k moved to `to` (held kHandGapSeconds inside its neighbours), every hit on it with it; a
    // cut added in slice k (at the strongest hit found there, else its middle), no hit moved; cut k deleted,
    // its slice joined to the one before and the hits on it moved to that one's cut. EVEN slices become the
    // lane's own first. The first cut is the top: never moved or deleted (Top). Full: 64 already. NoRoom: no
    // room inside its neighbours. Each a change like any (soundMark sees the cuts: undo).
    Cut moveLaneCut(int track, int lane, int k, float to);
    Cut addLaneCut(int track, int lane, int k);
    Cut deleteLaneCut(int track, int lane, int k);
    void setSamplerChop(int track, bool on); // chopped or whole: 16 even slices from C1 up, or the one recording
    // Asked for from another screen (the kit's): the drum grid opens on this lane's slices.
    int wantSlices = -1; // a lane, or -1
    // Asked for from the SONG screen: the keyboard for the current track's name (it lives on the SET tab).
    // When it is done, the SONG screen comes back.
    bool wantTrackName = false;
    // Catch: the last bars the song played become a recording, "catch 1", "catch 2"..., and go on this lane
    // fitted to their steps (on a sampler or CLOUD: its recording). Returns its name, or "" if there was only
    // silence to catch or nowhere to keep it. What is caught is CATCH's choice (batch S3, 2026-11-25; it was
    // always one bar of everything): 1, 2 or 4 bars (Engine::lastBars: fewer where fewer were played, or 4
    // would pass twenty seconds), of the whole mix as it was heard, or of one track alone (after its effects
    // and level; muted or not, no soloing). The choice is the session's, not the song's (Claude's pick,
    // 2026-11-25, open to the owner), and the app hands catchFrom() to the engine every frame
    // (Engine::setCatchTrack), so the engine remembers that track from when it was chosen.
    std::string catchLastBar(int track, int lane);
    // The next free name "folder/stem N" in the samples folder (N from 1; capitals not counted), or "" if none.
    std::string freeSampleName(const std::string& folder, const std::string& stem, const std::string& after = "") const; // (`after` follows the number: " take 2")
    int catchBars() const { return catchBars_; } // 1, 2 or 4
    int catchFrom() const { return catchFrom_ < project.trackCount() ? catchFrom_ : -1; } // -1: the mix; else a track there is
    void stepCatchBars(int by);  // 1, 2, 4: the ends stop
    void stepCatchFrom(int by);  // the mix, then track 1, 2... to the last there is: the ends stop
    int caughtBars() const { return caughtBars_; } // the last catch: its whole bars (0: a bar's worth up to now)
    int caughtFrom() const { return caughtFrom_; } // ...and what it was of (-1: the mix)
    bool caughtNoWholeBar() const { return caughtNoBar_; } // ...nothing: one track, no whole bar heard since it was chosen
    // SAVE AS A RECORDING (batch S1, 2026-11-25; sampling-gaps.md 1): what the lane plays, as EDIT and FIT make it (a
    // DRUM SYNTH voice, the built-in drum too: not its VOLUME, a hit's level or step effects, or the track's
    // effects), written as a new recording, 16-bit 48 kHz as CATCH writes, stereo where what it plays is (STEREO), on this (the app) thread. Of it,
    // from `start` (0..1 of it) for `part` of it (1: to its end): one slice, from the slice view, with the 1 ms
    // fade a hit's part ends with where it is cut short. Named after its source with the next free number
    // ("breaks/amen 1", "amen 2"...: never over a file, capitals not counted), in its folder; a voice or the
    // built-in drum after its model or drum ("kick 1") in the samples folder. Nothing else changes (the lane
    // keeps its sound). `name` is what it was saved as.
    enum class SaveSound { Saved, Missing, Making, Failed };
    SaveSound saveLaneSound(int track, int lane, float start, float part, std::string& name);
    static std::string savedLine(SaveSound how, const std::string& name); // what the screen says: SAVED "AMEN 1" (its name, not its folder)...
    // EDIT (lane_edit.hpp): what a lane does to its sound, made from the file (or the built-in drum)
    // here and handed to the engine. The file is never written. START and END go back to the whole of
    // it when the lane is given another sound (setLaneSample); the rest stay.
    void setLaneEdit(int track, int lane, const LaneEdit& edit); // held to its limits (laneEditHeld)
    void readyLane(int track, int lane);     // its sound read, if it has not been yet (the edit view draws it)
    bool normalizeLane(int track, int lane); // GAIN so the part played peaks at kNormalDb. False: silence
    bool trimLaneSilence(int track, int lane); // START and END at the first and last sound. False: silence
    struct ZoneView { // one zone's picture: the sampler's picture follows the picked note without rereading it
        std::string name;            // the file it was read from
        std::vector<float> peaks;    // its outline, as peaks are
        float seconds = 0.f;         // ...and how long it lasts
    };
    struct LaneSound {
        // Each as its file has it (STEREO, 2026-11-28): a stereo recording keeps its two sides all the way to the engine,
        // unless MONO mixes them to one (in the shape).
        std::shared_ptr<const Clip> recording; // as it came off the card; null on a built-in lane
        std::shared_ptr<const Clip> source;    // what the edits start from: the recording, or the built-in drum
        std::shared_ptr<const Clip> shaped;    // ...cut, turned round and pitched (the source itself if nothing does)
        std::shared_ptr<const Clip> fitted;    // ...and FIT to its steps, once that is made
        std::vector<float> sourcePeaks; // the source's outline (the edit view draws all of it)
        float sourceSeconds = 0.f;
        std::vector<float> peaks; // the outline of what the lane plays, for drawing (none for a built-in drum left as it is)
        float seconds = 0.f;      // ...and how long it lasts, unfitted
        bool missing = false;     // the song names a file that is not here
        bool noMemory = false;    // ...or one that was not loaded: there was not the memory for it (missing too; NOT LOADED)
        bool noFit = false;       // its FIT (or a shape on the helper thread) was refused for memory: not asked again until it changes
        bool waiting = false;     // a fitted (or shaped) version is wanted and not yet in the engine
        bool shaping = false;     // its shape is wanted from the helper thread (too costly for a frame)
        bool making = false;      // ...and before that its synth voice is made there (DRUM SYNTH: shaping is set too)
        float fittedTempo = 0.f;  // the tempo the one in the engine was made for
        int fittedSteps = 0;
        int zones = 0;            // a sampler's multisample: how many recordings play (0: one, as always)
        int layers = 0;           // ...and the most velocity layers on one of its notes (1: none)
        std::vector<ZoneView> zoneViews; // ...each zone's picture, for the picked note (peaks only: the guard counts clips, not these)
        unsigned version = 0;     // goes up whenever the lane's sound changes
        // SLICES AT THE HITS: its hits as found (slice_rule.hpp), once a shape: `hitsOf` is the shape they were found in.
        std::vector<slices::Found> hits;
        std::shared_ptr<const Clip> hitsOf;
        // MORPH's own table (batch 6), made from `recording` on a helper thread (keepTables): what the engine
        // plays, drawn as kOwnOutlinePoints points of each of its frames (empty: none yet), and whether the last
        // one asked for was refused for memory (OWN plays ANALOG; asked again when the recording, START or END
        // changes).
        std::vector<float> ownOutline;
        int ownFrames = 0;
        bool ownNoMemory = false;
    };
    static constexpr int kOwnOutlinePoints = 256; // a frame's points in MORPH's picture of its own table
    const LaneSound& laneSound(int track, int lane) const { return sounds_[track][lane]; }
    // A built-in drum's outline and length (owner, 2026-12-02: "a waveform in the EDIT section of the KIT screen so
    // it's not just blank"): a built-in drum left as it is has no peaks of its own (LaneSound::peaks), so the KIT
    // screen draws this one. Made the first time a lane asks, from DrumKit::builtIn, and kept. App thread only.
    static const std::vector<float>& builtInOutline(int lane, float* seconds = nullptr);
    // THE MEMORY GUARD (2026-11-28; drums-and-samples.md, "The memory guard"; memory.hpp). What the recordings take
    // now: every copy this session holds (the file as read, its shape, its FIT, a multisample's notes being read;
    // each counted once however many hold it) and the engine's own (Engine::sampleBytes, those on their way back to
    // be freed too). Not the built-in drums, which are the program's.
    long long recordingBytes() const;
    int notLoaded() const;                   // lanes, samplers and CLOUDs left NOT LOADED for want of memory
    unsigned refusals() const { return refusals_; } // loads and copies refused for memory, ever (a bounce stops on one)
    static std::string noMemoryWords(long long need); // "NO MEMORY: NEEDS 180 MB": a pick, an edit or a FIT refused
    static long long morphNeeds(const WavSize& file); // a MORPH's recording: its file read and kept, and its own table made from it
    static std::string notLoadedWords(int count);     // "NO MEMORY: 3 NOT LOADED": a song, a kit, a multisample
    static const char* const kNoMemoryToBounce;      // "NO MEMORY TO BOUNCE"
    static const char* const kNoMemoryToFreeze;      // "NO MEMORY TO FREEZE"
    // The HELP card's line: "RECORDINGS 412 MB, 300 MB FREE", FREE being what a load may still take (the margin
    // kept); "RECORDINGS 412 MB" where the system's figure is not known.
    std::string memoryLine() const;
    const std::string& imageBuild();         // the card image's build ("1020"), "" where not known (stock firmware, desk)
    void useImageBuildFile(const std::string& path); // tests: read it from here instead of /etc/apotheca-image-build
    // A sampler track's one recording, and its settings (sampler.hpp).
    void setTrackSample(int track, const std::string& name); // "" for none
    void setSamplerSetting(int track, int id, int value);
    const LaneSound& trackSound(int track) const { return sounds_[track][0]; }
    // MORPH's own table (batch 6): one being made for the track now (the picture says MAKING THE TABLE).
    bool tableMaking(int track) const { return track >= 0 && track < kNumTracks && tableJobs_[track] != nullptr; }
    bool tableDone(int track) const { return tableMaking(track) && tableJobs_[track]->done.load(); } // (for tests: made, not yet collected)
    // A recording picked on MORPH's SOURCE puts TABLE A on OWN unless A or B is on it (one step of undo with the
    // pick): the screen's, after the pick (Claude's pick, open to the owner).
    void ownTableOn(int track);
    // The SAMPLER's EDIT (S4, 2026-11-25): the lane EDIT's tools on its one recording (START and END to the
    // millisecond, the fades, GAIN, REVERSE; never PITCH or FINE, which its page has), made here from the file and
    // handed to the engine as its recording, so CHOP's slices are of the edited sound. The file is never written.
    // Another recording puts START and END back to the whole, as on a lane. Not for a multisample (each note is its
    // own file) or a CLOUD: there it is kept and does nothing.
    bool samplerEdits(int track) const; // EDIT is offered: a sampler track whose one recording was found
    void setSamplerEdit(int track, const LaneEdit& edit); // held to its limits (laneEditHeld; PITCH and FINE 0)
    bool normalizeSampler(int track);   // GAIN so what is played peaks at kNormalDb. False: silence (or no EDIT)
    bool trimSamplerSilence(int track); // START and END at the first and last sound. False: silence (or no EDIT)
    bool stretching() const;  // some lane is still waiting for its fitted version
    bool stretchingBesidesReads() const; // ...not counting a recording being read (its own stir: kStirLoading)
    void finishStretching();  // wait for them all. For tests, and before leaving.

    // ---- files over WiFi -------------------------------------------------------------
    // A web page in a browser on the same network: recordings, chord packs
    // and songs go on and come off (transfer.hpp). Off until turned on.
    bool toggleTransfer(unsigned seed);  // true if it is now on
    bool transferOn() const { return transfer_.running() || !pretendAddress_.empty(); }
    // HOTSPOT on the SET page: our own network, with or without the WIFI PAGE. Turning it on starts
    // the page too when it is off (the network exists for the page); turning it off stops the page
    // again only when HOTSPOT started it, else the radio joins again. True if it is now as asked.
    bool setHotspot(bool on, unsigned seed);
    Transfer& transfer() { return transfer_; } // (tests put a WiFi change in by hand: noteChange)
    // WiFi on our own firmware (wifi.hpp): joining a network. Here only where the system gives the
    // program its `apotheca-wifi` (APOTHECA_WIFI); elsewhere nothing of it shows or runs.
    Wifi& wifi() { return wifi_; }
    const Wifi& wifi() const { return wifi_; }
    bool wifiHere() const { return wifi_.here(); }
    // The NETWORK row is up on the SET page (set by it each frame): `update` then asks for a scan
    // every 10 s as well as the status every second (wifi.hpp), which it asks for on every screen.
    bool wifiLooking = false;
    std::string transferAddress() const { // what to type into the browser
        if (!pretendAddress_.empty()) return pretendAddress_;
        if (!addressAsked_ || now_ - addressAt_ >= 1000 || now_ < addressAt_) addressKept_ = transfer_.address(), addressAt_ = now_, addressAsked_ = true;
        return addressKept_;
    }
    // The page's address by NAME ("apotheca.local/4821": the name our firmware says, with the
    // address's port, unless it is 80, and number), or "" where no name is said (the port; not joined; an older system).
    std::string transferName() const;
    // For a still: the WIFI PAGE as if on at this address, and our firmware's WiFi saying this.
    void pretendWifi(const Wifi::Now& now, const std::string& address) { wifi_.pretend(now), pretendAddress_ = address; }
    std::mutex& songFiles() { return transfer_.songFiles(); } // held while a song file is written (saveNow) or sent
    // BACK UP going out from the page: how far, 0 to 1; -1 when none is (the WIFI PAGE row's line).
    float backupPart() const { return pretendBackup_ >= 0.f ? pretendBackup_ : transfer_.backupPart(); }
    void pretendBackup(float part) { pretendBackup_ = part; } // a still

    // ---- updating Apotheca over WiFi ----------------------------------------------------
    // A new program sent to the page is only set aside. It is installed
    // when someone accepts it on the handheld, and used at the next start;
    // the launcher keeps the old one and goes back to it if the new one
    // does not get going (scripts/Apotheca.sh).
    void useProgramFolder(const std::string& folder);
    // The phone (places.hpp): the folder above holds the settings only. No program is put in place there, and none
    // is run again by itself, so the WiFi page has no UPDATE and no SPEED TEST (Transfer::setProgramParts).
    void noProgramParts() { transfer_.setProgramParts(false); }
    bool updateWaiting() const { return updateWaiting_; }   // one has arrived and wants an answer
    float updateMegabytes() const { return updateMegabytes_; }
    bool acceptUpdate();   // true if it is now in place for the next start
    bool updateReady() const { return updateReady_; } // accepted: used when Apotheca next starts
    void markUpdateReadyForStill() { updateReady_ = true; } // (--view update-ready: no file is touched)
    void discardUpdate();
    void startedFine();    // call once the program has been running a few seconds: this start worked

    // ---- recording -------------------------------------------------------------------
    // Record from the input onto a drum lane, or onto a sampler track (the
    // lane is then ignored). The first call starts it waiting for sound; the
    // next stops it. It also stops by itself at twenty seconds. What was
    // recorded is saved as "rec 1", "rec 2"... in the sample folder.
    enum class Rec { Idle, NoInput, Waiting, Recording };
    void useAudioInput(AudioInput* input) { input_ = input; }
    Rec toggleRecording(int track, int lane); // what it is doing now
    Rec recording() const { return rec_; }
    void dropRecording(); // a recording under way called off, its take thrown away (another song, the track changed)
    float recordSeconds() const { return recorder_.seconds(); }
    float recordLevel() const { return recorder_.level(); }
    // What the input has heard, newest last (the phone's SCOPE at INPUT): only while a recording is open (waiting or
    // recording), the one time the input is open at all.
    const ScopeRing& inputScope() const { return inputScope_; }
    const std::string& lastRecorded() const { return lastRecorded_; } // "" if the last one came to nothing
    // A take waits for sound or runs. While it does, R1 stops it from any stop of a screen that records
    // (the kit's lanes and its KIT stop, the sampler, CLOUD's every page: gesture audit G34), before
    // R1's own job there (SAVE, a page turned).
    bool recordingNow() const { return rec_ == Rec::Waiting || rec_ == Rec::Recording; }
    // The line a screen that records says meanwhile, the limit as Recorder::kMaxSeconds has it (it said
    // OF 10 after the limit went to 20). Empty when no take waits or runs.
    std::string recordingLine() const;

    // ---- songs on disk ------------------------------------------------------------
    // Nothing here needs asking for. The song being worked on is written to
    // its file a couple of seconds after any change, and again on the way
    // out; the last one open comes back at the next start.

    // Turn saving on: songs live in this folder. Opens the last song, or
    // starts a new one. `seed` picks the names new songs are given.
    void useSongFolder(const std::string& folder, std::uint32_t seed);
    const std::string& songName() const { return songName_; }
    std::vector<std::string> songNames() const; // most recently saved first
    bool newSong();                             // saves the current one first; false (and said) if it could not be saved: nothing changes
    bool openSong(const std::string& name);     // likewise (false too if the file could not be read)
    bool saveNow();                             // only writes if something changed; false: it had to and could not
    // Give the open song a new two-word name (there is no keyboard to type
    // one). Its file and its revs follow. Returns the new name.
    std::string renameSong();
    // Take a song off the list. Its file and revs are not destroyed: they
    // are moved to a "deleted" folder inside the song folder. Deleting the
    // open song starts a new one.
    bool deleteSong(const std::string& name);
    // How loud Apotheca is, 0..1, as on a volume knob (half-way is a good
    // deal quieter than full, the way ears hear it). Kept beside the
    // program, so it is the same at the next start.
    float volume() const { return volume_; }
    void setVolume(float volume);
    void loadVolume(float ifNone); // at start: what was kept, or this
    // volume.txt and settings.txt are written once what they would say has stood still for
    // kKeepRestMs (Session::update), never when it is what the card has already (G43: a held RIGHT on
    // a SET row wrote a file and two fsyncs nine times a second, at an end too), and on the way out.
    static constexpr Uint32 kKeepRestMs = 1000;
    void keepSettingsNow(); // what is owed, written now (main.cpp on the way out; the destructor too)
    bool settingsOwed() const { return settingsOwed_ || volumeOwed_; }
    // Two more things about the handheld, kept in "settings.txt" beside the
    // program: how fast the stick is (1 is as first built) and how many
    // octaves the piano roll shows (1, 2 or 3).
    static constexpr float kStickSlowest = 0.25f, kStickFastest = 1.5f;
    float stickSpeed() const { return ui_stickSpeed(); }
    void setStickSpeed(float speed);
    int octavesShown() const { return octaves_; }
    void setOctavesShown(int octaves);
    // And how big the lettering is: 0 SMALL, 1 MEDIUM, 2 LARGE (what the screens were laid out
    // at, and what a handheld with nothing kept gets), 3 XL. Only the number is held here: the
    // program loads the fonts again when it sees it change (main.cpp), between two frames.
    static constexpr int kTextSizeCount = 4, kTextSizeAsBuilt = 2;
    static constexpr float kVolumeAsBuilt = 1.f;
    static constexpr int kOctavesAsBuilt = 2; // PIANO ROLL's usual
    int textSize() const { return textSize_; }
    void setTextSize(int size);
    // And the colours: a THEME (ui.hpp's kThemeTable; 0 is the look as it was built, and what a
    // handheld with nothing kept gets). Only the number is held here: App::draw puts it to use,
    // so it takes effect between two frames.
    static constexpr int kThemeCount = 10, kThemeAsBuilt = 0;
    int theme() const { return theme_; }
    void setTheme(int theme);
    // The screen's BRIGHTNESS (a percent, kBrightLeast..100 in fives) and the STICK LIGHT (RingMode),
    // on our own firmware only (lights.hpp: the system says the files are the program's). Kept in
    // "settings.txt" everywhere; used only where `lightsHere`. Put to use by update(), once a frame.
    void useLights(Lights lights) { lights_ = std::move(lights); }
    const Lights& lights() const { return lights_; }
    bool screenHere() const { return lights_.screenHere(); }
    bool ringHere() const { return lights_.ringHere(); }
    int brightness() const { return brightness_; }
    void setBrightness(int percent);
    int stickLight() const { return stickLight_; }
    int lightColour() const { return lightColour_; } // LIGHT COLOUR (lights.hpp: LightColour)
    int ringLevel() const { return ringLevel_; }          // RING LEVEL: the ring's own brightness, percent
    // LIGHT COLOUR is TRACK on a ring that is here and lit: the SONG screen marks each head with its track's colour.
    bool trackColoursShown() const { return ringHere() && stickLight_ != kRingOff && lightColour_ == kLightTrack; }
    void setLightColour(int which);
    void setStickLight(int mode);
    void setRingLevel(int percent);
    // TURBO: the processor's 1512 MHz step let in (turbo.hpp), on our own firmware only. OFF unless turned on
    // (owner, 2026-12-01); kept in settings.txt only when ON. The switch is written as it is turned and when
    // useTurbo is given it (the setting read from settings.txt before that is put to use then).
    void useTurbo(Turbo turbo) {
        turbo_ = turbo;
        turboTaken_ = turbo_.set(turboOn_);
    }
    // Whether the kernel took the switch as last written (false: it refused, so ON changes nothing), and the step
    // it holds back (MHz; 0: none listed). The SET row says which, so ON never reads as working when it is not.
    bool turboTaken() const { return turboTaken_; }
    int turboStepMhz() const { return turbo_.boostMhz(); }
    bool turboHere() const { return turbo_.here(); }
    bool turbo() const { return turboOn_; }
    void setTurbo(bool on);
    int clockMhz() const { return turbo_.mhz(); } // the first core's clock now, MHz (0: not told)
    // What the ring shows now (ringPicture with the song's step and the theme's colours).
    RingFrame ringNow() const;
    void loadSettings();
    // settings.txt's text set as if each line were set on SET (written once it has stood still): what a RESTORE
    // from the WiFi page sends (the server never sets anything; Session::update hands it here).
    void applySettings(const std::string& text);

    // ---- bouncing (bounce.cpp) ---------------------------------------------------------
    // The song, or its tracks, written out as WAV files (or the song as one MIDI file) in the
    // "bounces" folder. Worked out off to one side, not recorded as it plays, so it is
    // whole whatever the handheld could keep up with.
    // ToSamples (batch S3, 2026-11-25; sampling-gaps.md 4): BOUNCE THIS TRACK INTO SAMPLES. The track alone (muted
    // or not), the scene being worked on played round as a loop, the second time round kept (so what rings
    // past its end is in its start, as when it loops), 1, 2 or 4 whole bars of it (the most it has, within 20
    // s; a scene under a bar, all of it), one channel, 16-bit 48 kHz as CATCH writes, in the samples folder's
    // "bounces" folder ("bounces/bass 1") where the list of recordings sees it. A tap of A on a lane's FIT then
    // fits it to its bars (G45). bounceSample() and bounceSampleSteps() say what it made.
    enum class Bounce { Song, EachTrack, ThisTrack, MidiFile, ToSamples };
    void useBounceFolder(const std::string& folder); // (and what a killed bounce left there is removed)
    // A TAKE (owner, 2026-11-28): each bounce plays the song's chance and dice afresh (Engine::setTake), and its
    // file says which ("song take 3.wav"). `take` 0, or past the song's last (project.takes), is a new one: the
    // next, kept in the song. Another of 1..takes makes that one again, the same to the bit if the song is.
    // A MIDI FILE has no take (no chance in it): none is spent and its name is as it was.
    bool startBounce(Bounce what, int take = 0); // false if one is under way, or there is nowhere to put it
    // SET's BOUNCE row: the take A will make, the one picked (hold A + UP / DOWN) or else the next new one
    // (project.takes + 1). Another song, or a bounce started, puts it back to the new one.
    int bounceTake() const { return bounceTakePicked_ > 0 && bounceTakePicked_ <= project.takes ? bounceTakePicked_ : project.takes + 1; }
    bool bounceTakeIsNew() const { return bounceTake() > project.takes; }
    void pickBounceTake(int by); // up or down, stopping at 1 and at the new one
    int bounceTakeMade() const; // once done: the take the last bounce made (0: a MIDI file, or none)
    bool bouncing() const;
    float bounceProgress() const;  // 0..1: how much of the playing of the song is done (the tails are not counted: nobody knows how long they will be)
    // While a tail is being worked out: how many seconds of it there are so
    // far. Below zero the rest of the time. The screen says this in place of
    // a percentage, since a tail has no known end to be a part of.
    float bounceTail() const;
    void useBounceCap(float seconds) { bounceCap_ = seconds; } // the longest tail (kBounceCapSeconds unless told otherwise: the tests)
    void pretendBounce(float progress, float tailSeconds);    // as if one were under way, this far along: for a still of the screen
    int bounceFiles() const;       // once done: how many files were written
    bool bounceNoMemory() const;   // ...none: its song's recordings did not all fit in memory beside the open song's
    std::string bounceLast() const; // ...and the name of the last one
    std::string bounceSample() const; // a ToSamples bounce, once done: the recording's name ("bounces/bass 1"); "" if none
    int bounceSampleSteps() const;    // ...and its steps (what FIT fits it to)
    void finishBounce();           // wait for it (the tests, and closing down)
    // Hold B on SET's BOUNCE: told to stop, nothing kept, and NOT waited for (the thread may be loading the
    // song, its samples read and its FIT lanes stretched, which it cannot leave half-way): bouncing() until it
    // has stopped, and bounceStopping() meanwhile. cancelBounce stops it and waits (closing down, a still).
    void stopBounce();
    bool bounceStopping() const;
    void cancelBounce();

    // ---- freeze -------------------------------------------------------------------------
    // FROZEN: a track's song worked out once, played as a file instead of its instrument (freeze.cpp).
    // As heard soloed, minus the master: the track at unity and centred, its own echoes in, the file
    // played through the live level and pan. The song keeps playing (and can be worked on) while it is
    // made, by a second engine nobody hears, as a bounce is. One at a time, and none beside a bounce.
    bool toggleFreeze(int track);  // a frozen track: unfreezes; false if one is under way, or there is nowhere to put it
    void unfreeze(int track);      // back to its instrument (its file kept, for undo and for the song)
    bool frozenLocked(int track) const { // its sound must not be changed while it plays its file (say UNFREEZE FIRST)
        return track >= 0 && track < kNumTracks && project.tracks[track].frozen;
    }
    bool freezing() const;
    float freezeProgress() const;  // 0..1 of the song worked out (a freeze has no tail: the loop wraps at the body's end)
    int freezeTrack() const;       // the track under way (-1: none)
    void finishFreeze();           // wait for it (the tests, and closing down)
    void stopFreeze();             // told to stop, nothing kept, and NOT waited for (as a bounce)
    void setFrozen(int track, bool on, const std::string& file); // undo and a song opened: the flag back as it was

    // ---- automation -------------------------------------------------------------------
    // With WRITE on and the song playing, moving a macro or a track effect's
    // setting records it: its value goes into the cell that is playing, on
    // the step that is playing. From then on the pattern moves it. A lane is
    // one of the track's twenty-four (the engine's kAutoLanes).
    void setWriting(bool on) { project.writing = on; }
    bool writing() const { return project.writing; }
    void setLocking(bool on) { project.locking = on; }
    bool locking() const { return project.locking; }
    void setAutomation(int track, int scene, int lane, int index, float value); // below 0: nothing there
    void clearAutomation(int track, int scene, int lane);                       // -1: every lane of the cell
    bool hasAutomation(int track, int scene, int lane) const;
    // What the lane's setting is just now: the value written on the step that is playing, or `resting`.
    float automated(int track, int lane, float resting) const;
    // THE SCENE'S LANES (auto-reach; the engine's kSceneLanes): the master's effects, LEVEL and PAN, ECHO's and
    // SPACE's effect, automated by the scene. A step is the scene's bar * 16 + step. As a track's, each a step of undo.
    void setSceneAutomation(int scene, int lane, int index, float value); // below 0: nothing there
    void clearSceneAutomation(int scene, int lane);                       // -1: every lane of the scene
    bool hasSceneAutomation(int scene, int lane) const;
    float sceneAutomated(int lane, float resting) const;
    // THE LANE ADDRESS (auto_lane.hpp): any lane, a track's or the scene's, one way. For the step editor and LOCK.
    float laneStep(const AutoLane& lane, int scene, int index) const { return laneStepIn(project, lane, scene, index); }
    void setLaneStep(const AutoLane& lane, int scene, int index, float value); // a step of undo; below 0: nothing there
    void clearLane(const AutoLane& lane, int scene);                           // its every step in the scene
    bool laneWritten(const AutoLane& lane, int scene) const { return laneWrittenIn(project, lane, scene); }
    float laneKnobNow(const AutoLane& lane) const { return laneKnob(project, lane); }
    float laneNow(const AutoLane& lane, float resting) const; // as `automated`: the playing step's value, or `resting`
    int lanePlaying(const AutoLane& lane) const;               // the step of it playing now (-1: none)
    void recordLane(const AutoLane& lane, float value);       // WRITE: with it on and the song playing, into the lane where it plays

    // ---- undo ---------------------------------------------------------------------------
    // What is in the patterns (hits, notes, chords, how long each cell is,
    // how often each scene plays) can be taken back, twenty steps deep, and
    // put forward again. One step is one burst of editing: everything
    // changed until nothing has changed for seven tenths of a second (a
    // whole paint stroke, a roll of the dice, a cell emptied). The song
    // keeps playing. It covers the patterns and each track's effects, sends, sound (a recording on a
    // lane, a sampler or a CLOUD with it) and GLIDE FROM, the master's effects and the buses'
    // (soundMark_, restoreSounds).
    static constexpr int kUndoLevels = 20;
    bool undo();
    bool redo();
    int undoSteps() const;
    int redoSteps() const { return static_cast<int>(redo_.size()); }
    void noteEdit(); // something in a pattern has just changed
    // A TAKE (owner, 2026-12-02: "a quick undo recording button on the PADS page"): from the moment the song plays
    // with RECORD on to the moment it stops or RECORD goes off, everything written is ONE step of undo, however long
    // the pauses between hits (a burst otherwise ends after 0.7 s still). SEL + B then takes the whole take back.
    // takeToUndo: a take just ended having written something, and nothing has been edited or undone since (the PADS
    // line says SEL+B UNDOES THE TAKE).
    bool takeToUndo() const { return takeToUndo_ && !taking_; }
    // A list of recordings is open on the screen shown (the App says so each frame, before update). What
    // it puts on as the cursor goes is not watched for undo until it closes, however long it rests on
    // each: a visit is one step of undo (from before it opened to what A kept), or none where the sound
    // is as it was (B: what was there put back). Gesture audit G04, as a pick became a step of undo.
    void browsingRecordings(bool on) { browsing_ = on; }
    // An edit's own step of undo, from outside (SongScreen::pasteCellHere): whatever was being
    // edited just before ends here, and nothing after it joins the step (as pasteBar's inline).
    void beginOwnUndoStep();
    void endOwnUndoStep();
    // A gesture held down that writes as it goes (the automation step editor's pen, A held; its hold of B): what was
    // being edited before it ends here, and everything it writes until endHeldUndoStep is ONE step of undo, however
    // long it rests between moves (a burst otherwise ends after 0.7 s still). Nothing written: no step at all.
    void beginHeldUndoStep();
    void endHeldUndoStep();
    bool undoStepHeld() const { return heldStep_; }
    void readUndoWhole(bool on) { readUndoWhole_ = on; } // the tests: every step of undo read back whole, as it was before (to hold the two the same)

    // ---- next scene ---------------------------------------------------------------------
    // The scene being worked on, copied whole (every track's cell with its length, the
    // scene's own length, how often it plays, its automation) into a new scene put in
    // right after it. The scenes after it move down one; nothing is written over. The
    // player is then on the new one, same track and bar. A song that is playing goes
    // with them and does not miss a step: the two scenes are the same. One step of
    // undo, which also takes the player (and the playing) back.
    // Returns the new scene, or -1 when there is no room (the song's sixteenth scene has
    // something in it, or the scene worked on is the sixteenth), and then nothing is changed.
    int nextScene() { return nextScene(project.scene); }
    // ...of another scene (the SONG screen: the one under its cursor). The player goes to its copy, on a bar
    // that cell has; with no room nothing changes, the player neither.
    int nextScene(int scene);
    // The scene that is playing (-1: none), as it is once the engine has heard every scene
    // move sent to it. For the block or so until it has, the engine still says the old number;
    // this is what to ask, not engine.playScene(). (project.playScene is this, once a frame.)
    int playScene() const;
    unsigned imagesSent() const { return imagesSent_; } // how many times a track's every pattern has gone to the engine in one piece (for tests: a scene move sends none)
    // For a screen that holds a scene's number: how many times scenes have moved, and the last time
    // (the scenes from `from` on went `by` places: 1 or -1). One call here moves them once at most.
    unsigned sceneMoves() const { return sceneMoves_; }
    int sceneMoveFrom() const { return lastMove_.from; }
    int sceneMoveBy() const { return lastMove_.by; }
    int sceneMovesUnheard() const { return static_cast<int>(moves_.size()); } // as of the last frame (for tests)

    // ---- mute, solo, names -----------------------------------------------------------
    // A muted track is silent. While any track is soloed, only soloed ones
    // are heard, muted or not. Both act at once; the song keeps mutes only.
    void setMuted(int track, bool muted);
    void setSolo(int track, bool solo);
    bool heard(int track) const; // as things stand, does this track sound?
    // QUEUED MUTES (easywins batch 8): SET's MUTES at NEXT BAR, a mute or a solo pressed while the song
    // plays lands on the next bar line. Until the engine says it has, the track's mark waits ('M' or
    // 'S': drawn hollow) and heardNow is what still sounds.
    enum { kMutesAtOnce, kMutesNextBar, kMutesModes };
    int mutes() const { return mutes_; }
    void setMutes(int mode);
    char muteWaits(int track) const { return track >= 0 && track < kNumTracks && mutesWaiting_ ? muteMark_[track] : 0; }
    bool mutesWaiting() const { return mutesWaiting_; }
    // For a still: this track's mark as if it waited for a bar line that never comes.
    void pretendMuteWaits(int track, char mark) {
        for (int t = 0; t < kNumTracks; ++t) heardBefore_[t] = t == track ? true : heard(t);
        mutesWaiting_ = true, mutesAsked_ = -1, muteMark_[track] = mark;
    }
    bool heardNow(int track) const { return mutesWaiting_ && track >= 0 && track < kNumTracks ? heardBefore_[track] : heard(track); }
    // What the player calls a track: capitals, digits, spaces, - and _, ten
    // at most. Empty puts back its instrument's name.
    void setTrackName(int track, const std::string& name);

    // ---- the mixer (the SONG screen's heads) -----------------------------------------
    // A track's level, in whole dB from its usual (kMixLeastDb..kMixMostDb), and its pan
    // (-kPanMost..kPanMost); `track` may be kMasterTrack. Held to their limits; a step of undo.
    // Nothing else below zero is a track: a bus or a number past the tracks does nothing.
    void setMix(int track, int db, int pan);
    // WRITE from the mixer card (auto-reach): LEVEL (`level`) or PAN turned to db / pan, written into its lane where
    // the song plays (a track's LEVEL / PAN lane; the master's, the scene's). Nothing unless WRITE is on and the song
    // plays. resetMix is B on the card: 0 DB and the middle, and their automation in the cell worked on cleared.
    void recordMix(int track, bool level, int db, int pan);
    void resetMix(int track);
    // AT END (kSongLoop, kSongStop): what the song does at its end, played as a song. A step of
    // undo; the engine is told by syncSong. The engine says when a song stopped by itself, and
    // update() then takes project.playing down (songEnded, playsSent_).
    void setSongEnd(int end);
    // SCALE LOCK (scales.hpp): the song's KEY (0..11, round) and SCALE (a choice with ends). A step of undo.
    void setScale(int key, int kind);
    int mixDb(int track) const { return track == kMasterTrack ? project.masterDb : (track >= 0 && track < kNumTracks ? project.tracks[track].mixDb : 0); }
    int mixPan(int track) const { return track == kMasterTrack ? project.masterPan : (track >= 0 && track < kNumTracks ? project.tracks[track].mixPan : 0); }
    void sendMix(int track); // what the engine is told for it: its level and its pan
    void sendEffects(int track); // every slot of a track, the master or a bus, to the engine
    void sendMutes(bool wait = false); // tell the engine how things stand (after a song is opened); wait: at the next bar line

    // ---- a synth's sound ---------------------------------------------------------------
    // One place for changing a synth track's patch, used by the Device screen
    // and by the sound-designer page alike.
    void setSynthSetting(int track, int id, int value);
    void setSynthMacro(int track, int macro, float value);
    // A built-in preset or one of the player's own. The macros go back to the middle (or to the
    // preset's own, where the app holds them). A preset that holds the track's whole sound puts its
    // effects, sends, GLIDE FROM and MODs in too (putPresetSound); a plain one leaves them. One step
    // of undo brings back what was there (soundMark sees it all).
    void chooseSynthPreset(int track, int index);
    // A player's own CLOUD preset names the recording it was saved with: put in if the card has it, by
    // its name, else by its base name where exactly one has it (as findMissing); else the track keeps
    // its own and the App says RECORDING NOT FOUND. True if it went in (or was in already).
    bool putPresetRecording(int track, const std::string& name);
    // A track sound put in as a preset puts it: each slot, send, GLIDE FROM and MOD that differs (as
    // the song file writes it) and nothing else, through the engine's usual commands (another kind of
    // effect: Session::setEffect, its 10 ms fade, its slot's automation cleared). Nothing is written
    // into automation, WRITE on or not.
    void putTrackSound(int track, const TrackSound& sound);
    // B with A held puts the sound back (gesture audit G12). Where hold A steps through sounds (the KIT
    // stop, a lane's SOUND, the sampler's SOUND and PRESET, a synth's FOLDER and PRESET, CLOUD's
    // RECORDING) the screen keeps the track's whole sound as A goes down (keepSound), and B with A still
    // held puts it back: the preset, its settings and macros, the recording, the sampler's settings and
    // CHOP, every lane's kit fields, the effects, sends, GLIDE FROM and MODs, and what a whole preset
    // found (PresetSoundMemory), each only where it differs, as a change like any other (a step of undo;
    // a recording, as ever, is not). One kept at a time, in memory only, for its track by number:
    // forgotten when the tracks move or another song comes, never put on another instrument.
    // putSoundBack is false where nothing is kept for this track.
    void keepSound(int track);
    bool putSoundBack(int track);
    // Y on MAIN: a new sound from the dice, on a synth that has such a thing (PHYSIC: SynthSpec::roll).
    // The engine is told the whole patch. False on the others, and nothing changes.
    bool rollSynth(int track, unsigned seed);
    void sendSynthPatch(int track);
    // The player's own presets: files in this folder, "NAME.phazed", "NAME.jaxep" (JAX-EP's), "NAME.fm6", "NAME.physic", "NAME.acid", "NAME.cloud", "NAME.morph", "NAME.clairaudient", "NAME.legion", "NAME.torsion" and "NAME.weave" (instruments.cpp: each row's presetEnding).
    // (An old "NAME.twin" or "NAME.qmod", of the synths that went, is left on the card and not listed.)
    void usePresetFolder(const std::string& folder);
    // Keep the track's sound, as it is now with its macros, under a name.
    // The track is then on that preset. False if the name is no good or it could not be written.
    bool savePreset(int track, const std::string& name);
    // The player's own preset the track is on: its file deleted, for good (hold B on PRESET). The track keeps
    // its sound, and every track of that synth stays on its own preset (the numbers past it move up one).
    // False if the track is not on one of the player's own, or the file could not be deleted.
    bool deleteSynthPreset(int track);
    // KIT PRESETS (easywins batch 7; kits.cpp). The list: the built-in kits (recipes of DRUM SYNTH's named
    // voices), then the player's own ("NAME.kit" in the preset folder, written by SAVE as KIT 1, KIT 2...).
    // A kit is a drum track's every lane: its recording or synth voice, EDIT, FIT, one-slice, level,
    // FEEL, SWING and CHOKE; never its patterns, effects or mixer.
    static constexpr std::size_t kKitNameMost = 12;
    struct Kit {
        std::string name, text; // its text is a kit file's (kitText)
        bool own = false;
        std::string file;       // an own kit's file in the preset folder
    };
    const std::vector<Kit>& kits();
    int kitOf(int track);                          // which kit of the list the track's kit is now, or -1 (its own)
    bool loadKit(int track, int index);            // put on the track: every lane told to the engine. One step of undo, the whole kit back (recordings with it)
    bool putKit(int track, const TrackData& kit);  // ...the kit fields of `kit` (copyKit's)
    std::string saveKit(int track);                // as the next free "KIT n": its name, or "" (no folder, or the card refused)
    bool deleteKit(int index);                     // an own kit's file, for good
    // A FOLDER AS A KIT (batch S1, 2026-11-25; sampling-gaps.md 3): on the KIT stop the samples folders come after the
    // kits. The folders with a recording in them (not in a folder inside), as wavFolders lists them.
    std::vector<std::string> kitFolders() const;
    // Its first recordings on the 8 lanes, by name where it helps (folderKitLanes): each lane's sound with nothing
    // done to it (EDIT, FIT, FEEL, SWING at rest, VOLUME full), a hat on lane 3 or 4 in CHOKE 1, a lane left over
    // the built-in drum. Through putKit: one step of undo, and what B with A held puts back (keepSound). False:
    // not a drum track, or no recording there.
    bool loadFolderKit(int track, const std::string& folder);
    // The folder the track's kit was put on from, while the kit is still as it was put on (its text then); "" if
    // none. Memory only: a song opened again reads YOUR OWN (which kit a track has is worked out, never kept).
    std::string folderKitOf(int track) const;
    // SAMPLER PRESETS (sampler_presets.cpp): a sampler track's sound kept as a file of its own, "NAME.sampler"
    // in the preset folder. A preset is its recording, its settings, chopped or whole; and the track's whole
    // sound (effects, sends, MODs), as a new synth preset's. There are no built-in ones: the list is the
    // player's own, or empty.
    static constexpr std::size_t kSamplerPresetNameMost = 24;
    struct SamplerPreset {
        std::string name, file, sample;
        int settings[sampler::kSettings];
        bool chop = false;
        LaneEdit edit;    // its EDIT (S4; none in a file that has no `edit` line)
        TrackSound sound; // the whole sound, when the file holds it
    };
    const std::vector<SamplerPreset>& samplerPresets();
    int samplerPresetOf(int track);                             // which one the track's sound is now, or -1
    bool loadSamplerPreset(int track, int index);               // put on the track (its settings take a step back; as a kit's, the recording stays)
    bool saveSamplerPreset(int track, const std::string& name); // under this name (made a file's); false if no good or not written
    bool deleteSamplerPreset(int index);                        // its file, for good
    // The sound-designer page's way in (see designer.hpp); the WiFi page serves it.
    Designer& designer() { return designer_; }

    // ---- a USB keyboard ---------------------------------------------------------------
    // Keys play the track being worked on (midi.hpp). With recording on, and
    // the song playing, what is played is also written into the cell that is
    // playing: on the step it was played in, as long as it was held.
    void startMidi(const std::string& folder = "/dev/snd") { midi_.start(&engine, folder); }
    // Keyboards plugged in, as of the last frame (hearMidi): the redraw check and the SET page read
    // the same number (the thread's own count may change between the check and the drawing).
    int midiKeyboards() const { return midiKeyboards_; }
    bool midiRecording() const { return midiRecord_; }
    void setMidiRecording(bool on);
    // Pads (X held on the piano roll and the drum grid): live input like MIDI's, into the same slots.
    // padNoteOn writes a synth note started (length 1); padNoteOff lengthens it to how long it was held;
    // padDrumHit writes a hit at once. Only with recording on (SET: RECORD ON) and playing;
    // otherwise nothing (X still hears). hearMidi is these for MIDI events.
    void padNoteOn(int pitch, float velocity);
    void padNoteOff(int pitch);
    void padDrumHit(int lane, float velocity);
    // The METRONOME and the COUNT IN (easywins batch 2), the handheld's own (settings.txt). CLICK: OFF,
    // ON (a click on every beat while the song plays), or RECORDING (only while it plays with
    // RECORD ON). COUNT IN: OFF, or ONE BAR of clicks before START plays the song with
    // RECORD on. Never in a bounce (its engine is never told).
    enum { kClickOff, kClickOn, kClickRecording, kClickModes };
    int click() const { return click_; }
    void setClick(int mode);
    // COUNT IN: OFF, or the bars of clicks (1 or 2) before a play that records. Never before a play that only
    // listens: RECORD off, or left on by L3's take (which ends at its stop).
    static constexpr int kCountInBarsMost = 2;
    int countIn() const { return countIn_; }
    void setCountIn(int bars);
    bool clickWanted() const { return click_ == kClickOn || (click_ == kClickRecording && midiRecord_ && project.playing); }
    bool countsIn() const { return countIn_ > 0 && midiRecord_; } // START counts in first
    // QUANTIZE (owner, 2026-12-04; record_quantize.hpp): how far a live press is pulled onto its step, in percent:
    // 0 (OFF), 25, 50, 75 or 100 (the usual). The handheld's own (settings.txt). A choice with ends.
    int quantize() const { return quantize_; }
    void setQuantize(int percent);
    // L3's take (PADS, the drum grid, the piano roll): RECORD for one take, off again at the stop (so a plain START
    // after it listens).
    void recordTake();
    // L3 where what is played is written (PADS, the drum grid, the piano roll; owner, 2026-12-05). Stopped: RECORD
    // for this take, THEN play (`song`: as the screen's START plays), so COUNT IN counts it in. Playing: RECORD armed
    // or disarmed, playing on.
    void recordKey(bool song);
    bool takeOnly() const { return takeOnly_; }
    void syncClick(); // tell the engine what clickWanted() says now, if it has changed (update() does, every frame)
    // The last key played and not yet asked about, or -1. The piano roll's cursor goes to it.
    int takeMidiKey() { const int key = midiKey_; midiKey_ = -1; return key; }
    // The tempo, from anywhere. Held to what the engine can play.
    void setTempo(float bpm);
    // One scene's own tempo (0: the song's). Like the song's tempo, no step of undo.
    void setSceneTempo(int scene, float bpm);
    // Steps in one scene's bars, 1..16. No step of undo either.
    void setSceneMeter(int scene, int steps);
    // One bar's own tempo (0: its scene's), and steps in it (0: its scene's). As their scene's.
    void setBarTempo(int scene, int bar, float bpm);
    void setBarMeter(int scene, int bar, int steps);
    // TAP TEMPO (tap_tempo.hpp): A tapped on a TEMPO row, `ms` the frame's clock. The second tap of a
    // run on sets the tempo; each from the second says what it did in the App's box (TAPPED: 120 BPM).
    void tapTempo(Uint32 ms);

    // ---- revs -------------------------------------------------------------------------
    // A rev is the song as it was at one moment, kept beside it and never
    // written to again. Saving is still automatic; a rev is a place to come
    // back to.
    int saveRev();                      // returns the new rev's number, or 0 if it could not be kept
    std::vector<int> revs() const;      // of the open song, newest first
    std::string revWhen(int rev) const; // "12 NOV 14:05", or "" if it is not there
    // Go back to a rev. If no rev holds the song as it is now, it is kept
    // as a new rev first, so going back loses nothing.
    bool openRev(int rev);

    // Tell the engine everything in the project, from nothing. Another song: undo starts again.
    void applyProject();
    // The engine half of it: the song is the same song (a resync, a track deleted or given
    // another instrument), so undo and redo are kept.
    void sendSong();
    // How many times the engine fell behind (a full command queue) and was sent the whole song again.
    int resyncs() const { return resyncs_; }
    // What the Session does by itself that can change the screen (the Stir bits of redraw.hpp):
    // fitting a recording to the tempo (or the tempo settling first), recording, a bounce, WiFi.
    unsigned stirring() const;
    unsigned midiHeard() const { return midiHeard_; } // MIDI events taken so far (redraw.hpp's readouts)

    // Write a whole cell to the engine (every bar of it, and its length),
    // replacing what it had.
    void sendDrumPattern(int track, int scene);
    void sendDrumHit(int track, int scene, int bar, int lane, int step); // one hit of it, all of what it is: what a keyboard records
    void sendNotePattern(int track, int scene);
    void sendTrackImage(int track); // every pattern of a track to the engine, in one piece (patterns and automation)
    // TRANSPOSE (easywins batch 3): every note and chord of a synth or sampler track's cell in a scene
    // (every bar of it, hidden ones too) `by` semitones, a chord's name with it (transposeChordName).
    // All or nothing: kTransposed, kNothingToMove (a drum track, an empty cell, no track), or
    // kOutOfRange (a key would pass C0 or C8: nothing moves). A step of undo, as any edit.
    enum Transposed { kTransposed, kNothingToMove, kOutOfRange, kLocked };
    Transposed transposeCell(int track, int scene, int by);
    void sendNoteBar(int track, int scene, int bar); // one bar of it: what the piano roll changes
    // How long a track's cell is in a scene: 1, 2, 4 or 8 bars.
    // How many steps a bar of a scene has, 1 to 16, for every track. Thirteen makes a thirteen-step loop.
    void setSceneSteps(int scene, int steps);
    void setCellBars(int track, int scene, int bars);

    // ---- copy a bar ----------------------------------------------------------------------
    // One bar of a cell (16 steps) held to be put on another bar: of the same cell, another cell,
    // scene or track (on the grids: hold L1, R1 copies the bar shown, A pastes over it). In memory
    // only, never in the song file; a new song keeps it. A drum bar holds every hit with all it is
    // (level, nudge, chance, start, step effects, THROW); a note bar its notes and chords (a note
    // that runs over the bar line keeps its length, held to the end of the cell it lands in). Its
    // 16 steps of every automation lane go too, but only onto the SAME track: another track's lanes
    // are other knobs. A paste REPLACES the bar and is one step of undo; onto a bar that is already
    // the same, nothing is done and it is no step.
    enum class BarCopy { Done, Same, NothingCopied, DrumsOnDrums, NotesOnNotes, NoTrack, Locked };
    struct BarClip {
        bool has = false;
        bool drums = false;              // a drum bar (else notes)
        int track = -1, scene = 0, bar = 0; // where it came from
        DrumPattern drumBar;
        NotePattern noteBar;
        float automation[kAutoLanes][kSteps] = {};
    };
    BarCopy copyBar(int track, int scene, int bar);
    BarCopy pasteBar(int track, int scene, int bar);
    // ...on the bar the grids show (project.track, scene, bar), and what was done said (say()):
    // BAR 1 COPIED, PASTED ON BAR 2, and why not.
    BarCopy copyBarHere();
    BarCopy pasteBarHere();
    static std::string barCopyWords(BarCopy answer, bool paste, int bar, bool fill = false); // (bar from 0; fill: it is the cell's FILL)
    enum class SceneCopy { Done, Same, NothingCopied, NoScene };
    struct SceneClip {
        bool has = false;
        int scene = 0; // where it came from
        struct Track {
            TrackKind kind = TrackKind::None;
            int bars = 1;
            std::uint8_t fill = kFillNone; // its FILL (kept in drums / notes [kFillSlot], with its automation)
            DrumPattern drums[kMaxBars];
            NotePattern notes[kMaxBars];
            float automation[kAutoLanes][kAutoSteps];
        };
        Track tracks[kNumTracks];
        int repeats = 1, steps = 0;
        float tempo = 0.f; // the scene's own (0: the song's)
        int meter = kSteps;
        float barTempo[kMaxBars] = {}; // ...and its bars' (0: the scene's)
        int barMeter[kMaxBars] = {};
        float lanes[kSceneLanes][kAutoSteps]; // THE SCENE'S LANES (auto-reach): the master's and the buses' automation
    };
    SceneCopy copyScene(int scene);
    SceneCopy pasteScene(int scene);
    // ...on a scene of the SONG screen, and what was done said (say()):
    // SCENE 1 COPIED, PASTED ON SCENE 2, and why not.
    SceneCopy copySceneHere(int scene);
    SceneCopy pasteSceneHere(int scene);
    void clearSceneCopy(); // nothing copied any more (R1 on the copied scene)
    static std::string sceneCopyWords(SceneCopy answer, bool paste, int scene); // (scene from 0)
    enum class SceneClear { Done, AlreadyEmpty, NoScene };
    SceneClear clearScene(int scene);
    SceneClear clearSceneHere(int scene);
    static std::string sceneClearWords(SceneClear answer, int scene); // (scene from 0)
    int copiedScene() const { return sceneClip_->has ? sceneClip_->scene : -1; }
    const SceneClip& sceneClip() const { return *sceneClip_; }
    unsigned sceneCopies() const { return sceneCopies_; }           // how many copies have been made or cleared (the App: did one come in a panic?)
    const BarClip& barClip() const { return clip_; }
    void setBarClip(const BarClip& clip) { clip_ = clip; }
    unsigned barCopies() const { return barCopies_; }      // how many copies have been made (the App: did one come in a panic?)
    // A panic begun with R1 (the App): the copy or clear that R1's press made is taken back, the clipboard put
    // as it was just before it. Not as it was when the first shoulder went down: a paste made since then (L1
    // held, A on a grid; R1 tapped on SONG) spent the copy, and it stays spent.
    void takeBackBarCopy() { clip_ = clipBeforeCopy_; }
    void takeBackSceneCopy() { *sceneClip_ = *sceneClipBeforeCopy_; }
    // ---- the FILL (apotheca/fill_rule.hpp; docs/dev/songs-and-undo.md) ----------------------------
    // A cell's one extra bar, kept in its eighth bar (kFillSlot): it plays INSTEAD of the cell's own bar in
    // the scene's last bar, on the scene's last time round (a scene played alone: the last of each
    // REPEATS of its rounds). Not on a cell of eight bars. Each change is one step of undo; one that
    // changes nothing is none (AlreadyOn, AlreadyOff, AlreadyEmpty). The screens (the next batch) make the gesture; these are what it calls.
    // (Shown: fillKeyHere put the view on a FILL already made, nothing changed.)
    enum class Fill { Made, On, Off, Emptied, AlreadyOn, AlreadyOff, AlreadyEmpty, NoFill, EightBars, NoTrack, Shown, Locked };
    // On. Never made: made as a copy of bar `from` of the cell (the grids' gesture: the bar on screen) or, with
    // none given, of the bar it plays instead of, so it starts as what would have played (with that bar's
    // automation; Made). Made and off: on again as it was kept, an emptied one empty (On).
    Fill makeFill(int track, int scene, int from = -1);
    Fill fillOff(int track, int scene);   // off; its bar is kept (Off). None made: NoFill
    Fill emptyFill(int track, int scene); // its hits or notes and its automation emptied: a drop. On stays on (Emptied)
    // The grids' view onto the FILL (project.track, scene and bar = kFillSlot); false where none is made.
    bool goToFill(int track, int scene);
    // ...on the cell the grids show, and what was done said (say()): FILL MADE, FILL ON, FILL OFF...
    Fill makeFillHere(); // (made from the bar on screen)
    Fill fillOffHere();
    Fill emptyFillHere();
    // HOLD L1 + Y on the drum grid and the roll, the FILL's one gesture (docs/dev/songs-and-undo.md, "The FILL's
    // screens"): on a cell with none, a FILL made as a copy of the bar on screen and the view put on it (FILL
    // MADE); from another bar, the view put on the FILL (Shown, nothing said: the top bar reads FILL or FILL
    // OFF); on the FILL, it turned off (FILL OFF: its bar kept, the view stays) or on again (FILL ON). A cell of
    // eight bars says why it has none (NO FILL ON 8 BARS).
    Fill fillKeyHere();
    static std::string fillWords(Fill answer);
    // What the grids' top bar names a bar of a cell: "BAR 2 OF 4", or "FILL" (on), or "FILL OFF".
    static std::string cellBarWords(const TrackData& track, int scene, int bar);
    static std::string cellBarShort(const TrackData& track, int scene, int bar); // BAR 2/4 (FILL, FILL OFF): the top bar's when tight
    // What Y does with L1 held there (the grids' hints): "make fill", "go to fill", "fill off", "fill on"; on a cell
    // of eight bars nothing (it would only say why there is none).
    static const char* fillKeyHint(const TrackData& track, int scene, int bar);

    // A line for the App to say for a moment (its box above the hints bar): what a copy or a paste did.
    void say(const char* text);
    unsigned saidCount() const { return saidCount_; }
    const char* saidText() const { return saidText_; }

private:
    // What rememberType keeps: for each slot (every track's, the master's, the buses'), each kind's settings.
    struct TypeMemory {
        bool has[kEffectKinds] = {};
        float param[kEffectKinds][kEffectParams] = {};
    };
    static constexpr int kMemorySlots = kNumTracks * kTrackSlots + kMasterSlots + kBuses;
    static int memorySlot(int track, int slot); // -1: no such slot
    TypeMemory typeMemory_[kMemorySlots];
    void forgetTrackTypes(int track) { for (int s = 0; s < kTrackSlots; ++s) forgetTypes(track, s); }
    // What a whole preset found on the track when it came (`before`), and what it left (`put`, as the
    // song file writes it): a plain preset picked while the track still holds `put` puts `before`
    // back (putPresetSound). Forgotten when anything else changed them, as the slots' types are.
    struct PresetSoundMemory {
        bool held = false;
        TrackSound before;
        std::string put;
    };
    PresetSoundMemory presetSounds_[kNumTracks];
    void putPresetSound(int track, const TrackSound* sound); // null: a plain preset
    // What keepSound kept: the track's fields as A went down (no patterns: none are copied), and what a
    // whole preset had found there then. track -1: nothing.
    // The effects' automation is in the patterns, not the fields, so it is kept beside them: setEffect clears a
    // slot's lanes in every scene (and forgets the TYPEs it remembered) when a whole preset passed over puts
    // another effect in it, and the put-back puts the old effect in again with nothing written for it.
    struct KeptPoint { int scene, lane, step; float value; };
    struct KeptSound {
        int track = -1;
        std::unique_ptr<TrackData> was;
        PresetSoundMemory memory;
        std::vector<KeptPoint> lanes;     // every step written in the effects' lanes (8..19), any scene
        TypeMemory types[kTrackSlots];    // what each slot remembered of the TYPEs of its family
    };
    void putEffectLanesBack(int track); // the kept lanes and TYPEs, on each slot that holds its kept effect again
    KeptSound kept_;
    struct Sounding { int track = -1, pitch = 0; Uint32 until = 0; };
    Sounding sounding_[8];
    static constexpr Uint32 kHeldOn = 0xffffffffu; // a Sounding's `until` while X holds it
    // What X holds (or last held). lane -1: a synth key (`pitch`; a chord's first), its Sounding (a chord's: each
    // key's) held at kHeldOn. Only what X holds now is ever at kHeldOn: letGoHeard lets every one go.
    struct Heard { int track = -1, lane = -1, pitch = 0; Uint32 since = 0, ends = 0; const void* owner = nullptr; bool held = false; };
    Heard heard_;
    struct LaneStop { int track = -1, lane = 0; Uint32 at = 0; }; // a drum lane's audition, let go, to be stopped at `at`
    LaneStop laneStops_[4]; // taps on four lanes in a moment; a fifth stops the soonest now
    void stopLane(int track, int lane);
    void endHearing();  // what is due to stop now, stopped
    void dropHearing(); // panic, a new song: nothing held, nothing waiting to stop
    struct ModsHeard { int track = -1; unsigned mask = 0; const void* owner = nullptr; };
    ModsHeard modsHeard_; // what the engine was told to run while stopped (hearMods); track -1: nothing
    void letGoOfMods();
    Uint32 now_ = 0;
    unsigned droppedSeen_ = 0; // engine.dropped() when the song was last sent whole
    int resyncs_ = 0;
    BarClip clip_;           // what copyBar holds (memory only)
    BarClip clipBeforeCopy_; // ...and what it held just before the last copy (takeBackBarCopy)
    unsigned barCopies_ = 0;
    std::unique_ptr<SceneClip> sceneClip_; // what copyScene holds (memory only; itself on the heap: a whole scene)
    std::unique_ptr<SceneClip> sceneClipBeforeCopy_; // ...and what it held just before the last copy or clear (takeBackSceneCopy)
    unsigned sceneCopies_ = 0;
    char saidText_[64] = "";
    unsigned saidCount_ = 0;
    TapTempo taps_;
    int sentSceneCount_ = 1;
    int sentSongEnd_ = -1;    // what the engine was last told of AT END (-1: nothing yet)
    unsigned playsSent_ = 0;  // Command::Play sent and taken into the queue (Engine::songEnded)

    std::string pathOf(const std::string& name) const;
    std::string revPath(int rev) const;
    std::string freshName();
    std::string folder_, songName_ = "untitled", savedText_;
    std::string lastSaid_;  // what last.txt says (rememberLast writes it only when the song open is another)
    void rememberLast();
    // The address the WiFi page is at, asked of the system at most once a second (it was asked two or
    // three times a frame where it is shown: review 2026-11-23).
    mutable std::string addressKept_;
    mutable Uint32 addressAt_ = 0;
    mutable bool addressAsked_ = false;
    // The song's text as it is now (songText(project), to the byte), made again a track at a time
    // where a track has changed since it was last asked. Valid until it is asked again.
    const std::string& textNow() const { return textNow_.text(project); }
    mutable SongTextCache textNow_;
    std::uint32_t nameSeed_ = 1;
    Uint32 nextSaveAt_ = 0;

    void loadLane(int track, int lane);
    void sendLanePart(int track, int lane); // tell the engine how much of its sound a hit on the lane plays
    void finishRecording();
    float volume_ = kVolumeAsBuilt;
    int octaves_ = kOctavesAsBuilt;
    int textSize_ = kTextSizeAsBuilt;
    int theme_ = kThemeAsBuilt;
    Lights lights_;
    int brightness_ = kBrightUsual;
    int stickLight_ = kRingOn;
    int lightColour_ = kLightTheme;
    int ringLevel_ = kBrightUsual; // the ring's own brightness (70: as the screen until it is turned)
    Turbo turbo_;          // TURBO's switch: not the program's unless useTurbo says
    bool turboOn_ = false; // TURBO: OFF until turned on
    bool turboTaken_ = true; // the kernel took the last write
    struct BounceJob {
        std::unique_ptr<Project> song;
        Bounce what = Bounce::Song;
        int track = 0, files = 0;
        std::string sampleFolder, base, last;
        std::string sample; // ToSamples: the recording's name, chosen when it starts
        int scene = 0, sampleSteps = 0;
        int take = 0;       // its TAKE (Engine::setTake); 0 for a MIDI file
        bool seen = false;  // ...its being done told to the open lists (the app thread's)
        float cap = kBounceCapSeconds;
        std::atomic<float> progress{0.f}, tail{-1.f};
        std::atomic<bool> done{false}, cancel{false};
        std::atomic<bool> noMemory{false}; // stopped: the song's recordings did not all fit (nothing written)
        bool noMemorySaid = false;         // ...and said (the app thread's)
        std::thread thread;
    };
    std::shared_ptr<BounceJob> bounce_;
    int bounceTakePicked_ = 0; // 0: the next new take (bounceTake)
    static void bounceToSamples(BounceJob& job); // (on the bounce's thread)
    struct FreezeJob {
        std::unique_ptr<Project> song;
        int track = 0;
        float rate = 48000.f;
        long long frames = 0; // the song's shape as the freeze began (its copy's): changed since, it is not installed
        int scaleKey = 0, scaleKind = 0, swing = 0;
        std::string sampleFolder, file; // file: its name in frozen/ ("frozen/BASS 1"), picked when it starts
        std::unique_ptr<FrozenTake> take; // worked out on the freeze's thread, installed by collectFreeze
        std::atomic<float> progress{0.f};
        std::atomic<bool> done{false}, cancel{false};
        std::atomic<bool> noMemory{false}; // stopped: the song's recordings did not all fit (nothing written)
        bool noMemorySaid = false;         // ...and said (the app thread's)
        bool installed = false;            // ...and installed, or given up on (the app thread's)
        std::thread thread;
    };
    std::shared_ptr<FreezeJob> freeze_;
    long long frozenFrames_ = -1;          // the song's shape as frozen (songFrames, scale, swing): changed, it unfreezes
    int frozenScaleKey_ = 0, frozenScaleKind_ = 0, frozenSwing_ = 0;
    void collectFreeze();                  // a done freeze installed (every frame, update)
    void checkFrozenShape();               // ...and unfrozen, if the song's shape is no longer its frozen one's
    float freezeRate() const { return engine.sampleRate() > 0.f ? engine.sampleRate() : 48000.f; } // a frozen file's rate: the live engine's (48000 everywhere SDL is asked for it)
    void unfreezeAll(const char* said);    // a change of the song's shape: every frozen track back to its instrument, said once
    void resendFrozen();                   // the frozen flags heard again (a song opened, a resync: the engine alone is stale)
    void sendTrack(int track, bool samples = true); // one track whole to the engine (sendSong's per-track part; an unfreeze sends it again, without its sounds)
    void sendDice(int track); // its DICE, as the project has it
    void sendScale();         // the song's KEY and SCALE (the melody dice's keys)
    std::string bounceFolder_;
    float bounceCap_ = kBounceCapSeconds;
    int catchBars_ = 1, catchFrom_ = -1; // CATCH's choice (catchLastBar)
    int caughtBars_ = 0, caughtFrom_ = -1;
    bool caughtNoBar_ = false;
    std::string patternsNow() const;                 // the patterns as text: a step of undo
    // (moved: a "next scene" lies between; see moveScenesHere). Only undo and redo call it, each just
    // after patternsNow(): readStep takes the text of each track now from what that made.
    void restorePatterns(const std::string& text, int movedFrom = 0, int movedBy = 0);
    bool frozenSameButLive(int track, int tracks, const std::string& text) const; // its step moves only its live controls (the mix, a mute)
    std::unique_ptr<TrackImage> trackImage(int track) const; // ...made, not yet sent
    std::unique_ptr<SceneImage> sceneImage(int track, int scene) const; // one scene of a track
    unsigned imagesSent_ = 0;
    void standOn(int scene);                         // the player, put on a scene by undo
    // A scene put into the song or taken out. Three things, in this order: the song here
    // (moveScenesHere), the engine (tellScenesMoved: one command, which holds everything), and
    // whatever here holds the number of a scene that is playing (scenesMoved).
    struct StepRead;
    void moveScenesHere(int from, int by, const StepRead* last);
    bool patternsAre(const StepRead& was) const;
    void tellScenesMoved(int from, int by);
    void scenesMoved(int from, int by);
    // Scene moves told to the engine and not yet known to be heard, oldest first, and how many were
    // sent in all: the engine says how many it has taken with the scene it is on (Engine::playScene).
    struct SceneMove { int from = 0, by = 0; };
    std::vector<SceneMove> moves_;
    SceneMove lastMove_;
    unsigned sceneMoves_ = 0;
    unsigned movesSent_ = 0;
    std::size_t movesUnheard(unsigned heard) const;
    std::uint64_t cellMark() const;                  // changes when the cell being worked on does
    // A step of undo: the patterns as text. `nextScene` is -1, or the scene a "next scene" was
    // made from, when that is what lies between this text and the one it is swapped for: taking
    // it back or putting it forward moves the player and the playing as well as the patterns.
    static bool patternsSameAsText(const TrackData& now, const TrackData& then);
    // A step of undo as read back (readStep): the song's own lines, and the tracks whose text is not
    // the track's text now (`read`). Never a Project: its tracks are made once, the first time a step
    // needs each, and kept (a megabyte a track; most undos read one). Speed plan batch 4: building
    // and copying whole 12 MB Projects was most of an undo's 200 ms on the handheld.
    struct StepRead {
        ProjectHead head;
        int count = 0;                       // how many tracks the step has
        TrackKind kind[kNumTracks] = {};     // each read track's kind (None past `count`, and for one not read)
        bool read[kNumTracks] = {};          // read into tracks[t]; false: its text is the track's now, and it was not read
        std::unique_ptr<TrackData> tracks[kNumTracks];
        const TrackData& track(int t) const { return *tracks[t]; }
    };
    StepRead step_;
    std::vector<std::size_t> stepStarts_;
    // `textNow_` must be as the project is (undo and redo have just made it: patternsNow).
    bool readStep(const std::string& text, StepRead& was, bool same[kNumTracks], bool whole);
    bool readUndoWhole_ = false;
    // Undo covers more than the patterns: each track's effects, sends, sound (preset, settings,
    // macros, a sampler's settings, a kit's lanes, and a recording's NAME: a lane's, a sampler's,
    // a CLOUD's) and GLIDE FROM, the master's effects and the buses' (their LEVEL with them).
    // Whatever changes them is seen here, as the cell is (cellMark): no screen has to say so.
    // restoreSounds puts them back from a step, through the engine's usual commands.
    std::uint64_t soundMark() const;
    std::uint64_t soundMark_ = 0;
    void restoreSounds(const StepRead& was, const bool same[kNumTracks]);
    void restoreEffect(int track, int slot, const EffectData& then);
    void sendMod(int track, int mod); // the project's MOD told to the engine (OFF: one command)
    // `tempo`: the step puts this tempo back as well (THE TEMPO FROM THIS LOOP: setTempoFromLoop); 0 leaves
    // the tempo alone. Kept in the step, not read from its text: a tempo change is not an edit, so the text's
    // tempo is whatever stood at the last settle.
    struct UndoStep { std::string text; int nextScene = -1; float tempo = 0.f; };
    std::vector<UndoStep> undo_, redo_;
    // A recording renamed, moved or found elsewhere (recordingChanged, findMissing): every step of
    // undo and redo, and settled_, name it where it is now (renameRecordings).
    void undoFollows(const std::vector<std::pair<std::string, std::string>>& renames);
    std::string settled_;                            // the patterns when things were last still
    bool editing_ = false, restoring_ = false, undoReady_ = false;
    bool browsing_ = false; // a list of recordings is open on the screen shown
    bool heldStep_ = false; // beginHeldUndoStep: the burst is not ended by a rest
    Uint32 editedAt_ = 0;
    bool taking_ = false;      // a TAKE: RECORD on and the song playing (its edits are one step of undo)
    bool takeToUndo_ = false;  // the last take wrote something, and SEL + B would take back exactly it
    std::uint64_t cellMark_ = 0;
    void serveDesigner();
    void serveKit(const DesignRequest& r); // a KIT's requests (serveDesigner)
    void serveFx(const DesignRequest& r);  // an EFFECTS request (any instrument: serveDesigner)
    void serveMod(const DesignRequest& r); // a MOD's request (any instrument: serveDesigner)
    std::string designSpec(int track) const;  // what the page builds itself from (a synth's, a sampler's or a kit's)
    std::string kitSpec(int track) const;
    std::string samplerSpec(int track) const;
    std::string designFxSpec(int track) const;   // ...and its EFFECTS (every instrument's page carries it)
    std::string designModsSpec(int track) const; // ...and its MODs (the same)
    std::string designFxState(int track) const;  // their values, for the state
    std::string designModsState(int track) const;
    std::string designState() const;
    Designer designer_;
    std::string presetFolder_;
    std::vector<Kit> kits_;
    void readKits();
    struct FolderKit { std::string folder, text; } folderKits_[kNumTracks]; // what loadFolderKit put on each track last
    std::vector<SamplerPreset> samplerPresets_;
    bool samplerPresetsRead_ = false; // (empty is usual: no built-ins)
    void readSamplerPresets();
    bool designHeld_[128] = {}; // keys the page is holding down
    int designHeldTrack_ = 0;
    unsigned designLooks_ = 0;
    Uint32 designSeenAt_ = 0;
    TrackKind designSpecKind_ = TrackKind::None;
    int designSpecPresets_ = -1, designSpecTrack_ = -1;
    unsigned designSpecSound_ = 0;  // the sampler's recording's version (LaneSound::version) it was made from
    unsigned designSpecFx_ = 0;     // the slots', buses' and master's effects it was made from (their kinds, hashed)
    int designSpecBars_[3] = {0, 0, 0}; // 1, 2 and 4 bars' steps the spec was made in (FIT TO reads bars of them)
    std::string designSpecText_ = "{}";
    unsigned designSpecSerial_ = 0; // goes up whenever designSpecText_ changes: the page asks for it again
    // The recordings a sampler's page is offered: read from the card on this thread, when the page
    // first looks, when the WiFi page has taken something, and every kDesignListEveryMs while it looks.
    std::vector<std::string> designRecordings_;
    Uint32 designListAt_ = 0;
    unsigned designReceived_ = 0;
    bool designListed_ = false;

    void recordAutomation(int track, int lane, float value);
    void recordSceneAutomation(int lane, float value); // WRITE into the scene playing (the master's and the buses' knobs)
    void sendSceneLanes();                             // every scene's lanes to the engine, at once (Engine::setSceneLanes)
    void hearMidi();
    MidiInput midi_;
    bool midiRecord_ = false;
    int mutes_ = kMutesAtOnce;
    bool mutesWaiting_ = false;       // an asking the engine has not said is done
    int mutesAsked_ = 0;              // ...its number (Command::SetTrackHeard's c)
    char muteMark_[kNumTracks] = {};  // ...the mark that waits on each track
    bool heardBefore_[kNumTracks] = {}; // ...and what each sounded as before it
    void pressedMute(int track, bool solo, bool on);
    Wifi wifi_;
    std::string pretendAddress_;
    int click_ = kClickOff;
    int countIn_ = 0;
    int quantize_ = kQuantizeAsBuilt;
    bool takeOnly_ = false; // RECORD is L3's take: off at the stop, and never saved on
    int sentClick_ = -1; // what the engine was last told (SetClick); -1: nothing yet
    int midiKey_ = -1;
    unsigned midiHeard_ = 0;
    int midiKeyboards_ = 0; // the thread's count, as of the last frame (hearMidi)
    enum Lands { kLandsNowhere = -1, kLandsNow = 0, kLandsNext = 1 };
    // Notes being recorded: where each was written, until its key is let go.
    // HOW LONG (2026-12-06, "some of the lengths are much shorter than I played them"): a held note grows with the
    // playhead, judged once a frame and at the let-go (growRecording), never from where the cell is at the let-go
    // (a let-go after the loop came round read as a step long). `reached`: the furthest place in its bar the playhead
    // was seen at while it was held; the length is that, to the nearest step, from the note's step. Its bar is known
    // by where the song was (`playBar`, `repeat`, `pass`): once the song is in another bar, or the same bar again,
    // the note ends at its bar's end (the most it can be), and its key's let-go has nothing more to do.
    struct Recording {
        bool on = false;
        int track = 0, scene = 0, bar = 0, slot = 0, startedAt = 0;
        int songBar = 0, repeat = 0, pass = 0; // where the song was when it was written: its bar's time round
        float reached = 0.f;
        // Played in the second half of a step: written on the next, once it begins (writePending).
        bool pending = false, letGo = false;
        int pendingStep = 0, pendingScene = 0;
        float velocity = 0.f, nudge = 0.f; // (nudge: QUANTIZE's, kept for the step it waits for)
    };
    Recording recordingNote_[128];
    void growRecording(int pitch, bool letGo); // the held note's length, as far as the playhead has gone (see above)
    void growRecordings();                     // once a frame, every note held
    // A CHORD's keys land together (2026-12-06, "it doesn't always catch right"): keys pressed within kChordWindowMs
    // of the chord's first, on one track, are one chord, and the chord lands where its LATEST key lands. Each key is
    // judged where it is pressed, so a chord aimed at the 1 could put its first key on the bar's last step and the
    // rest on the 1: those first keys are moved to the 1 with it (and keys the COUNT IN's early part let fall are
    // written with it). `songSteps_`: where the song is, in steps, running on across bars (readPlayhead), so a
    // press's time is the sound's, not the frame's.
    static constexpr float kChordWindowMs = 35.f;
    struct Chord {
        bool on = false;
        int track = -1, step = -1, scene = -1, count = 0;
        double at = 0.0;
        Lands lands = kLandsNowhere;
        int pitches[16] = {};
        float velocities[16] = {}, nudges[16] = {};
    };
    Chord chord_;
    double songSteps_ = 0.0;
    bool songStepsKnown_ = false;
    int songStepsScene_ = -1, songStepsBar_ = 0, songStepsRepeat_ = 0, songStepsPass_ = 0;
    float songStepsPos_ = 0.f, songStepsBarLen_ = 16.f;
    void chordKey(int pitch, float velocity, float nudge, Lands lands); // a key into chord_, moving its keys if it must
    // A drum hit played in the second half of a step, for the next (as a note's pending).
    struct PendingHit { int track = 0, lane = 0, step = 0, scene = 0; float velocity = 0.f, nudge = 0.f; };
    static constexpr int kPendingHits = 16;
    PendingHit pendingHits_[kPendingHits];
    int pendingHitCount_ = 0, pendingNotes_ = 0;
    // Recording ON THE NEAREST STEP (owner, 2026-12-02: "it doesn't start on the one for the next measure"): a hit or
    // a key played in the first half of a step is written on it; in the second half, on the step after, written
    // once that step has begun (so the engine does not play it a second time on the way: it was heard as played).
    // ACROSS A COUNT IN's END the same (owner, 2026-12-04: "it never registers directly on the 1"): a press in the
    // count's last half step is the song's step 1. Judged by where the engine is at the press (readPlayhead
    // again first), never the frame's copy, which can be a step, or the whole count, behind.
    // `nudge`: what QUANTIZE keeps of how far from that step the press was (record_quantize.hpp); 0 at 100%.
    Lands pressLands(float* nudge);
    // Where playing is, read again from the engine into project.playStep and the rest, and where_: one
    // consistent snapshot (update's, once a frame; and a live press's own).
    void readPlayhead();
    Engine::Where where_;
    void writeDrumHit(int track, int lane, float velocity, float nudge);
    void writeNoteOn(int track, int pitch, float velocity, float nudge);
    void writePending(); // once a frame: what waits for its step, written once the step has begun (or let go if stopped)
    static float ui_stickSpeed();
    void keepSettings(); // settings.txt is owed, if what it would say is not what the card has
    std::string settingsText() const;
    std::string volumeText() const;
    std::string settingsKept_, volumeKept_; // what the card has (written or read; "" not known)
    bool settingsOwed_ = false, volumeOwed_ = false;
    Uint32 keepAfter_ = 0; // the last change owed: written kKeepRestMs after it
    Transfer transfer_;
    bool hotspotOwnsTransfer_ = false; // HOTSPOT turned the page on: turning it off turns it off again
    std::string programFolder_;
    unsigned seenUpdates_ = 0;
    unsigned saveAnswered_ = 0; // the last BACK UP's ask to save that was answered (Transfer::saveAsked)
    float pretendBackup_ = -1.f; // a still: a backup going out, this far
    bool updateWaiting_ = false;
    bool updateReady_ = false; // accepted this run; the bar says so until the next start
    float updateMegabytes_ = 0.f;
    unsigned seenChords_ = 0; // Transfer::chordsReceived() when the packs were last read
    unsigned seenSettings_ = 0, seenPresets_ = 0, seenFolders_ = 0; // Transfer's settingsArrived, presetsReceived, foldersReceived, as last taken
    unsigned sampleFiles_ = 0;
    // A carry the long way (a card that will not rename into another folder), on its own thread: the
    // file written again in its new place and the old one taken away; Session::update does the rest
    // (review 2026-11-23: a large recording held the screen for the whole copy, seconds on the card).
    struct CarryJob {
        std::string from, to, file, target;
        std::atomic<bool> done{false};
        bool ok = false;
        std::thread thread;
    };
    std::unique_ptr<CarryJob> carry_;
    // SLICES AT THE HITS: a long sound's hits found on a thread of their own (cutLaneAtHits), one at a time.
    struct HitsJob {
        int track = 0, lane = 0;
        std::shared_ptr<const Clip> of; // the shape looked at
        std::vector<slices::Found> found;
        std::atomic<bool> done{false};
        std::thread thread;
    };
    std::unique_ptr<HitsJob> hits_;
    int hitsSense_ = 0; // the SENSITIVITY last asked for while it runs: put on when it lands (0: EVEN or an undo came after: none)
    void finishHits(bool wait); // a job done (or waited for) is kept as its lane's hits, and its SENSITIVITY put on
    const std::vector<slices::Found>* foundHits(int track, int lane, bool atOnce); // the lane's, found for its shape now (nullptr: not yet)
    void sendLaneCuts(int track, int lane);
    // Every hit of a lane, each scene and bar, its start through `to(scene, bar, step, start)`; the engine told (a start a
    // command, or the track's image when many moved). Undo sees it with the cuts.
    void moveLaneHits(int track, int lane, const std::function<float(int scene, int bar, int step, float start)>& to);
    FileJob carryResult_ = FileJob::Done;
    unsigned carriesDone_ = 0;
    void finishCarry(); // the copy has ended: the open song follows, as a rename does
    // Saved songs still to follow a rename (followLater): each batch of renames with the files it
    // goes through, in order.
    struct Follow {
        std::vector<std::pair<std::string, std::string>> renames;
        std::vector<std::string> files;
        std::size_t next = 0;
    };
    std::vector<Follow> follows_;
    int followFailures_ = 0;
    std::vector<std::string> songFilesToFollow() const;  // every saved song and rev but the open song
    // One file through the renames: 1 written, 0 nothing to do (or gone), -1 it names one and could not be written.
    int followFile(const std::string& file, const std::vector<std::pair<std::string, std::string>>& renames);
    void followSome();                                  // a frame's share
    bool writeOwed() const;                             // what is owed, or the file deleted when nothing is
    void finishOwed();                                  // a program stopped part-way: done now
    std::string toldOpenSong_; // the song name the WiFi page was last told (it refuses one sent under it)
    std::string chordFolder_;
    AudioInput* input_ = nullptr;
    Recorder recorder_;
    ScopeRing inputScope_;
    Rec rec_ = Rec::Idle;
    int recTrack_ = 0, recLane_ = 0;
    std::string lastRecorded_;
    void loadTrackSample(int track);
    std::unique_ptr<sampler::SampleZoneSet> multisampleOf(const std::string& name, Clip& main);
    // THE MEMORY GUARD. What a lane's sound will take, in bytes, of `frames` frames of `channels` sides as the
    // program keeps them: the copies asked for (`Make`) as EDIT and FIT make them, and the engine's (with the
    // level's while it is made). A load adds what reading the file holds (WavSize::readingBytes).
    struct Make { bool source = true, shape = true, fit = true, install = true; };
    long long laneNeeds(std::size_t frames, int channels, const LaneEdit& edit, int fitSteps, Make make) const;
    long long loadNeeds(const WavSize& file, const LaneEdit& edit, int fitSteps) const; // a lane's, or a sampler's, from its file
    long long heldBy(int track, int lane) const; // copies only this lane (or sampler) holds: freed when it is given another
    bool recordingSize(const std::string& name, WavSize& out) const; // its file's WavSize (.wav or .WAV)
    bool sameMultisample(int track, const std::string& name) const; // another note of the set the sampler plays, the same set
    // Room for `need` more bytes, with `credit` about to be freed first? No: said (NO MEMORY: NEEDS...), or counted
    // in the LoadAll under way and said once at its end, and false. Room, or no figure known: true.
    bool roomFor(long long need, long long credit = 0);
    void unloadLane(int track, int lane); // NOT LOADED: its sound let go, missing for want of memory (the drum plays)
    // A song, a kit, a step of undo or a multisample put on: the names are kept and what does not fit is left NOT
    // LOADED, said once at the end ("NO MEMORY: 3 NOT LOADED"). They nest; the outer one says.
    struct LoadAll {
        explicit LoadAll(Session& session);
        ~LoadAll();
        LoadAll(const LoadAll&) = delete;
        LoadAll& operator=(const LoadAll&) = delete;
        Session& session;
        bool outer;
    };
    int loadAllRefused_ = -1;  // refusals in the LoadAll under way (-1: none under way)
    int keepNames_ = 0;        // LoadAlls under way
    unsigned refusals_ = 0;
    long long building_ = 0;   // a multisample's notes read so far, not yet the engine's (recordingBytes counts them)
    // A song sent afresh (sendSong): the engine's old recordings are on their way back to be freed, a few
    // milliseconds after (the audio thread hands them back). A load refused meanwhile waits for them first, once,
    // at most kSettleMs: Engine::sampleBytesFreed reaches this when they all are. 0: nothing on its way.
    long long settleBy_ = 0;
    static constexpr int kSettleMs = 150;
    void install(int track, int lane, const Clip& samples);
    void madeLane(int track, int lane, std::vector<float> made); // a synth voice made: the lane's recording, then shapeLane
    void shapeLane(int track, int lane);   // the lane's sound made again from its source, from the cut on (then FIT, then installLane)
    void installLane(int track, int lane); // the fades, GAIN and the guard on what is shaped (or fitted), into the engine
    void shapeSampler(int track);   // the sampler's sound made again from its source (EDIT's cut and REVERSE), then installSampler
    void installSampler(int track); // ...its fades, GAIN and the guard, into the engine (at rest: the file, to the bit)
    bool wantsFitting(int track, int lane) const;
    void startJob(int track, int lane);
    void collectJob(bool wait);
    struct Job {
        int track = 0, lane = 0, frames = 0; // frames: what to FIT it to (0: no fit)
        unsigned version = 0;
        float tempo = 0.f;
        bool shape = false; // made from the source first (a costly shape: shapeLane)
        bool make = false;  // the lane's synth voice made, and nothing more (collectJob then shapes it)
        drumsynth::Voice voice;
        LaneEdit edit;
        std::shared_ptr<const Clip> in;
        Clip shaped, out;
        std::atomic<bool> done{false};
        std::thread thread;
    };
    std::string sampleFolder_;
    std::string imageBuild_, imageBuildFile_ = "/etc/apotheca-image-build";
    bool imageBuildRead_ = false;
    int lookups_ = 0;
    LaneSound sounds_[kNumTracks][kDrumLanes];
    std::unique_ptr<Job> job_;
    // Jobs handed off by a song sent whole (sendSong): their sound is for lanes made again since, so it
    // is never taken; each is joined once it is done (reapJobs, every frame) or as the Session ends.
    // (sendSong waited for the job, seconds of a long FIT or PITCH on the handheld, only to throw it
    // away: review 2026-11-23.)
    std::vector<std::unique_ptr<Job>> leftJobs_;
    void reapJobs(bool wait);
    // A sampler track's recording being read off the app thread (startLoadJob, collected in update): one
    // file or a multisample's set. The pick's name is on at once and the track plays what it had until the
    // sound lands whole. A newer pick hands it off (leftLoads_, joined when done, never installed): the stale
    // result is dropped. The thread touches only the job (names in, sounds out); the guard is asked first.
    struct LoadJob {
        int track = 0;
        unsigned version = 0;  // the sound's, at the pick: installed only while it still is
        std::string name;      // the picked recording: installed only while the track still names it
        std::string folder;    // the samples folder, to read by whole path
        ZonePlan plan;         // the set's notes and layers, guard-approved
        long long bytes = 0;   // the approved notes' clips, counted by recordingBytes until it lands or is dropped
        std::unique_ptr<sampler::SampleZoneSet> set; // the set, built on the thread (null: one recording, or none)
        Clip single;           // ...the picked one alone, where the set collapsed to it (or is missing: empty)
        std::vector<float> peaks; // the picked one's outline, for drawing
        std::vector<ZoneView> views; // each zone's, drawn from the set on the thread (installing outlines on the app thread: 48 files' worth)
        float seconds = 0.f;
        bool missing = false; // the picked file would not read
        std::atomic<bool> dropped{false}; // handed off: no longer wanted (the thread stops after its file)
        std::atomic<bool> done{false};
        std::atomic<int> filesDone{0}; // read so far, for LOADING's count (attempted: one unreadable counts too)
        Uint32 began = 0;              // the App's clock when it was asked for (the mark waits kLoadingAfterMs)
        const std::atomic<bool>* held = nullptr; // (holdLoads: it waits before it lands while this is so)
        int filesTotal = 0;            // ...of this many (set before the thread starts; the app thread reads it)
        std::thread thread;
    };
    std::unique_ptr<LoadJob> loadJob_;
    std::atomic<bool> holdLoads_{false}; // (holdLoads)
    Loading marked_;                     // the load waiting for its mark to be drawn (loadWithMark)
    std::function<void()> markedLoad_;
    double trackLoadMs(const TrackData& track, const TrackData* was, std::vector<std::string>& names, bool& listed) const;
    mutable bool markDrawn_ = false;     // ...and its mark has been drawn: it may run
    bool markRunning_ = false;           // a marked load is running now (its box stays up: paintMarkWith)
    std::function<void(Uint32)> markPaint_;
    std::function<Uint32()> markClock_;
    Uint32 markPaintedAt_ = 0;
    void markStep();            // a recording read or a voice made, in a marked load: counted, and painted when due
    void markSteps(int total);  // how many there will be (sendSong), where it is known
    std::vector<std::unique_ptr<LoadJob>> leftLoads_;
    void startLoadJob(int track, const std::string& name, ZonePlan plan);
    void collectLoadJob(bool wait);
    void reapLoads(bool wait);
    // MORPH's own tables (batch 6; session_samples.cpp, "MORPH's own table"): a track on OWN (A or B) with its
    // recording read gets a table made from it on a thread of its own, as its recording, START and END are; one
    // at a time a track. Every frame (update) and before a bounce (finishStretching) keepTables collects what is
    // done, hands it to the engine while it is still what the track wants, and starts what is owed. Asked of the
    // memory guard first. A newer want while one is made: that one is dropped when done and the newer started.
    struct OwnWant {
        unsigned version = 0; // the recording's (LaneSound::version)
        int start = 0, end = 0;
        bool any = false;
        bool operator==(const OwnWant& o) const { return any == o.any && version == o.version && start == o.start && end == o.end; }
        bool operator!=(const OwnWant& o) const { return !(*this == o); }
    };
    struct TableJob {
        int track = 0;
        OwnWant want;
        std::shared_ptr<const Clip> in;
        std::unique_ptr<OwnTable> out;
        std::vector<float> outline;
        std::atomic<bool> done{false};
        std::thread thread;
    };
    std::unique_ptr<TableJob> tableJobs_[kNumTracks];
    std::vector<std::unique_ptr<TableJob>> leftTables_; // handed off by a song sent again: joined when done, never installed
    OwnWant ownMade_[kNumTracks];      // what the engine's table (or the one being made, or refused) is for
    bool engineHasTable_[kNumTracks] = {};
    bool tableWanted(int track, OwnWant& want) const;
    void startTableJob(int track, const OwnWant& want);
    void dropTables(); // (sendSong: every one made again)
public:
    void keepTables(bool wait); // (for tests: wait = every job done and installed)
private:
public:
    std::size_t jobsLeftRunning() const { return leftJobs_.size(); } // (for tests)
    bool jobUnderWay() const { return job_ != nullptr; }              // (for tests)
    // A recording being read for this track, its sound not yet in (the screens wait with it: LOADING).
    bool trackLoading(int track) const { return loadJob_ != nullptr && loadJob_->track == track; }
    // How far that read has got (files read of files to read): LOADING's count. False: none under way.
    bool trackLoadCount(int track, int& done, int& total) const {
        if (!trackLoading(track)) return false;
        done = loadJob_->filesDone.load();
        total = loadJob_->filesTotal;
        return true;
    }
    std::size_t loadsLeftRunning() const { return leftLoads_.size(); } // (for tests)
    // THE LOADING MARK (loading.hpp; screens.md, "The loading mark"). That read as a wait: since it began, and the
    // files read of the files to read (since 0: none for this track).
    Loading trackLoad(int track) const;
    // For the tests and the stills: a read is held back before it lands, until let go (so a wait can be looked at).
    void holdLoads(bool hold) { holdLoads_.store(hold); }
    // A load that holds the screen's thread (a song opened): no frame can be drawn while it runs, so where it is
    // guessed long enough to be seen (`markWorth`: the desk's guess in ms) the mark is drawn first and the load is
    // run on the next pass (App::update calls runMarkedLoad first thing; App::draw draws `markedLoad`). Otherwise it
    // is run at once. One at a time: one asked while another waits runs that one first.
    void loadWithMark(const char* what, double deskMs, std::function<void()> load);
    const Loading& markedLoad() const { return marked_; }
    bool runMarkedLoad();                                     // true: one was waiting, its mark was drawn, and it is done
    void markDrawn() const { markDrawn_ = marked_.waiting(); } // (App::draw: the picture with the mark is on the screen)
    void pretendMarkedLoad(const Loading& l) { marked_ = l, markedLoad_ = nullptr; } // (a still: shown, never run)
    static constexpr double kMarkHandheldTimes = 20.0;     // the handheld is 13 to 20 times slower (measured.md): the worst
    static bool markWorth(double deskMs) { return deskMs * kMarkHandheldTimes >= kLoadingAfterMs; }
    // What opening a song holds the screen's thread for, as a guess in ms on the desk (measured, loading_test
    // --measure): its recordings read (from their headers: the bytes on the card) and its DRUM SYNTH voices made on
    // this thread (drumsynth::work), over what any song costs. A song that will not read: 0.
    double songLoadMs(const std::string& name) const;
    double revLoadMs(int rev) const; // ...a rev of the song open
    double projectLoadMs(const Project& song) const;
    double kitLoadMs(int track, const TrackData& kit) const; // ...a kit put on the track (the lanes it changes)
    // A kit of the list, or a folder as a kit, as loadKit / loadFolderKit would put it on (false: none such).
    bool kitData(int index, TrackData& kit);
    bool folderKitData(const std::string& folder, TrackData& kit) const;
    bool runMarkedLoadNow() { markDrawn_ = markedLoad_ != nullptr; return runMarkedLoad(); } // (its mark drawn or not)
    void dropMarkedLoad() { marked_ = Loading(), markedLoad_ = nullptr, markDrawn_ = false; } // (called off: never run)
    // THE MARK MOVES WHILE THE LOAD RUNS (owner, 2026-12-05: "it looks like it draws the loading bar, but there is no
    // movement or anything. it makes it look frozen"). A marked load holds this thread, so no pass draws meanwhile:
    // each recording read (or voice made) is a step, and on a step the painter given here draws and shows a frame
    // there and then (main.cpp: the app's picture with the box, presented), at most every kMarkPaintMs. A song sent
    // whole (sendSong) knows how many steps it has, so the bar fills (3/8); a kit put on does not, so the piece runs.
    // `nowMs`: the clock the painter is given (SDL_GetTicks on the handheld; the tests' own).
    void paintMarkWith(std::function<void(Uint32)> painter, std::function<Uint32()> clock) { markPaint_ = std::move(painter), markClock_ = std::move(clock); }
    bool markRunning() const { return markRunning_; }
    static constexpr Uint32 kMarkPaintMs = 40;
private:
    float steadyTempo_ = 0.f;  // the tempo, once it has stopped moving
    float seenTempo_ = 0.f;
    Uint32 tempoMovedAt_ = 0;
};

// A built-in kit's recipe naming a voice the data does not have ("TIGHT: no voice kick TIGHT"): the tests fail on one.
std::vector<std::string> builtInKitProblems();
// A FOLDER AS A KIT (batch S1): which of `recordings` (a folder's, in name order) goes on each lane ("" none). By
// the words of each one's name (letters and numbers apart, capitals not counted: "808_BD01" is 808 BD 01): lane 1
// the first KICK or BD, lane 2 the first SNARE or SD (else a CLAP), lane 3 the first closed hat (CH, HH, CLOSED
// with a hat word, or a hat word not OPEN), lane 4 the first open hat (OH, or OPEN with a hat word); then every
// lane still empty, in order, the rest in name order. At most 8.
void folderKitLanes(const std::vector<std::string>& recordings, std::string lanes[kDrumLanes]);
bool folderKitHat(const std::string& recording); // a hat by its name, closed or open (lanes 3 and 4 go in CHOKE 1)

} // namespace apotheca
