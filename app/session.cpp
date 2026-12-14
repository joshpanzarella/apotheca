// Session, part one of four (see session_parts.hpp for what is where).
#include "mods.hpp"
#include "session.hpp"
#include "scales.hpp"
#include "redraw.hpp"
#include "instruments.hpp"
#include "ui.hpp"

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <cstdlib>
#include <ctime>
#include <memory>

#include "samples.hpp"
#include "session_parts.hpp"
#include "song_file.hpp"
#include "stretch.hpp"
#include "synth_spec.hpp"

namespace apotheca {

namespace {
constexpr Uint32 kSaveEveryMs = 2000;
constexpr Uint32 kTempoSettleMs = 250;
}

void Session::togglePlay(bool song) {
    letGoHeard(); // X held is a sound alone; the song does not carry it on
    project.playing = !project.playing;
    Command c;
    c.type = project.playing ? Command::Play : Command::Stop;
    c.a = project.scene;
    c.b = project.playing ? (song ? 0 : 1) : 1; // a stop by hand (not a bounce, not the song's end): its samples fade out fast
    if (c.type == Command::Play && countsIn()) c.d = project.barMeterOf(project.scene, 0) * countIn_; // COUNT IN: the first bar's clicks, once or twice
    syncClick(); // (CLICK at RECORDING: on before the Play, so its first beat clicks)
    if (engine.send(c) && c.type == Command::Play) ++playsSent_;
    project.playLoop = !song;
}

// The METRONOME: the engine told whenever what is wanted changes (lost to a full queue: told again).
void Session::syncClick() {
    if (static_cast<int>(clickWanted()) == sentClick_) return;
    Command c;
    c.type = Command::SetClick;
    c.a = clickWanted() ? 1 : 0;
    if (engine.send(c)) sentClick_ = c.a;
}

void Session::setScale(int key, int kind) {
    key = ((key % 12) + 12) % 12;
    kind = kind < kScaleOff ? kScaleOff : (kind >= kScaleKinds ? kScaleKinds - 1 : kind);
    if (key == project.scaleKey && kind == project.scaleKind) return;
    project.scaleKey = key;
    project.scaleKind = kind;
    noteEdit(); // a step of undo: it is a line of the song
    sendScale();
}

// The song's KEY and SCALE, to the engine: the melody dice's keys (dice_rule.hpp). CHROMATIC is all twelve.
void Session::sendScale() {
    Command c;
    c.type = Command::SetSongScale;
    c.a = project.scaleKey;
    c.b = static_cast<int>(scaleMask(project.scaleKind));
    engine.send(c); // (lost to a full queue: the whole song is sent again, this with it)
}

void Session::setSongEnd(int end) {
    end = songEndKind(end);
    if (end == project.songEnd) return;
    project.songEnd = end;
    noteEdit(); // a step of undo: it is a line of the song (the engine is told by update's syncSong, this frame)
}

void Session::panic(bool held) {
    Command c;
    c.type = Command::Panic;
    c.a = held ? 1 : 0;
    engine.send(c);
    if (!held) return;
    dropHearing(); // the engine has cut it
    project.playing = false;
    project.silenced = true;
}

void Session::syncSong() {
    if (project.songEnd != sentSongEnd_) {
        Command c;
        c.type = Command::SetSongEnd;
        c.a = project.songEnd;
        if (engine.send(c)) sentSongEnd_ = project.songEnd; // (lost to a full queue: not sent, so sent again)
    }
    const int count = project.sceneCount();
    if (count == sentSceneCount_) return;
    Command c;
    c.type = Command::SetSceneCount;
    c.a = count;
    if (engine.send(c)) sentSceneCount_ = count; // lost to a full queue: not sent, so the song sent again sends it
}

// A recording under way goes onto the track it began on (recTrack_): it follows that track when tracks
// move, and is called off when its track goes, changes instrument, or another song comes (review
// 2026-11-23: it landed on whichever track took the number, or in the other song).
void Session::dropRecording() {
    if (rec_ != Rec::Waiting && rec_ != Rec::Recording) return;
    if (input_) input_->stop();
    recorder_.finish(); // (thrown away)
    rec_ = Rec::Idle;
    lastRecorded_.clear();
}

bool Session::removeTrack(int track) {
    const int count = project.trackCount();
    if (track < 0 || track >= count || count <= 1) return false;
    if (rec_ == Rec::Waiting || rec_ == Rec::Recording) {
        if (recTrack_ == track) dropRecording();
        else if (recTrack_ > track) --recTrack_;
    }
    for (int t = track; t + 1 < kNumTracks; ++t) project.tracks[t] = project.tracks[t + 1];
    kept_.track = -1; // (what B with A held puts back was for a track by its number)
    for (int t = track; t < kNumTracks; ++t) { // the types each slot remembers move with their tracks, and what a preset found
        for (int s = 0; s < kTrackSlots; ++s) typeMemory_[t * kTrackSlots + s] = t + 1 < kNumTracks ? typeMemory_[(t + 1) * kTrackSlots + s] : TypeMemory();
        presetSounds_[t] = t + 1 < kNumTracks ? presetSounds_[t + 1] : PresetSoundMemory();
    }
    if (clip_.has) { // the bar copy tracks its track, or goes with it
        if (clip_.track == track) clip_.has = false;
        else if (clip_.track > track) --clip_.track;
    }
    if (sceneClip_->has) { // the scene copy's tracks move up with the song's
        for (int t = track; t + 1 < kNumTracks; ++t) sceneClip_->tracks[t] = sceneClip_->tracks[t + 1];
        sceneClip_->tracks[kNumTracks - 1] = SceneClip::Track();
    }
    {
        std::unique_ptr<TrackData> blank(new TrackData); // large: not on the stack
        project.tracks[kNumTracks - 1] = *blank;
    }
    if (project.track > track || project.track >= count - 1) project.track = project.track > 0 ? project.track - 1 : 0;
    project.bar = 0;
    sendSong(); // every track told to the engine afresh, in its new place
    resendFrozen(); // ...and the frozen files with it (sendSong sends no frozen files)
    // Undo keeps what the other tracks did: each step loses the track, and the ones after it move
    // up a place with it. (The delete itself is not undone: the steps no longer hold the track.)
    for (UndoStep& step : undo_) dropTrackText(step.text, track);
    for (UndoStep& step : redo_) dropTrackText(step.text, track);
    if (undoReady_) {
        if (editing_) settled_ = patternsNow(); // the burst of edits ends here
        else dropTrackText(settled_, track);
        editing_ = false;
        cellMark_ = cellMark();
        soundMark_ = soundMark(); // the tracks after it moved up: not an edit
    }
    return true;
}

int Session::duplicateTrack(int track) {
    const int count = project.trackCount();
    if (track < 0 || track >= count || count >= kNumTracks) return -1;
    if ((rec_ == Rec::Waiting || rec_ == Rec::Recording) && recTrack_ > track) ++recTrack_;
    kept_.track = -1; // (what B with A held puts back was for a track by its number)
    for (int t = count; t > track + 1; --t) { // the tracks after it, a place down (from the end)
        project.tracks[t] = project.tracks[t - 1];
        for (int s = 0; s < kTrackSlots; ++s) typeMemory_[t * kTrackSlots + s] = typeMemory_[(t - 1) * kTrackSlots + s];
        presetSounds_[t] = presetSounds_[t - 1];
    }
    project.tracks[track + 1] = project.tracks[track];
    project.tracks[track + 1].solo = false; // (two soloed tracks where there was one: the copy is heard with the rest)
    for (int s = 0; s < kTrackSlots; ++s) typeMemory_[(track + 1) * kTrackSlots + s] = typeMemory_[track * kTrackSlots + s];
    presetSounds_[track + 1] = presetSounds_[track];
    if (clip_.has && clip_.track > track) ++clip_.track; // the bar copy tracks its track
    if (sceneClip_->has) { // the scene copy's tracks move down with the song's (the copy, like its track, is its source's)
        for (int t = kNumTracks - 1; t > track + 1; --t) sceneClip_->tracks[t] = sceneClip_->tracks[t - 1];
        sceneClip_->tracks[track + 1] = sceneClip_->tracks[track];
    }
    if (project.track > track) ++project.track;
    sendSong(); // every track told to the engine afresh, in its new place
    resendFrozen(); // ...and the frozen files with it (a duplicate plays its source's file till it freezes its own)
    for (UndoStep& step : undo_) doubleTrackText(step.text, track);
    for (UndoStep& step : redo_) doubleTrackText(step.text, track);
    if (undoReady_) {
        if (editing_) settled_ = patternsNow(); // the burst of edits ends here
        else doubleTrackText(settled_, track);
        editing_ = false;
        cellMark_ = cellMark();
        soundMark_ = soundMark(); // not an edit
    }
    return track + 1;
}

bool Session::addTrack(TrackKind kind) {
    const int track = project.trackCount();
    if (track >= kNumTracks || kind == TrackKind::None) return false;
    if (kind == TrackKind::Drums) {
        if (!engine.addDrumTrack(track)) return false;
    } else {
        if (!engine.addSynthTrack(track, instrument(kind)->synth)) return false;
        project.tracks[track].preset = 0;
        if (const SynthSpec* spec = specFor(kind)) spec->loadPreset(project.tracks[track], 0);
    }
    project.tracks[track].kind = kind;
    if (kind == TrackKind::Drums) chokeNewKit(track); // (its hats in CHOKE 1)
    if (kind == TrackKind::Drums)
        for (int lane = 0; lane < kDrumLanes; ++lane) loadLane(track, lane); // (the built-in drums: what EDIT starts from)
    // The engine makes a synth on its start patch, which is no preset (JAX-EP's plain saw, FM-6's one
    // sine): it is told the sound the track shows, its first preset, as a song sent is. (QMOD made
    // itself on its first preset; JAX-EP and FM-6 played their start patch until a preset was picked.)
    if (specFor(kind)) sendSynthPatch(track);
    forgetTrackTypes(track); // (what a preset found there went with the track taken away: removeTrack)
    if (undoReady_) soundMark_ = soundMark(); // a track added is not a step of undo (as before): nor is its first sound
    return true;
}

bool Session::setTrackKind(int track, TrackKind kind) {
    if (track < 0 || track >= project.trackCount() || kind == TrackKind::None || project.tracks[track].kind == kind) return false;
    if (recTrack_ == track) dropRecording(); // (its take was for the instrument that is going)
    TrackData& t = project.tracks[track];
    forgetTrackTypes(track); // (its effects stay; what they were switched from is forgotten)
    presetSounds_[track] = PresetSoundMemory();
    t.frozen = false; // another instrument: its frozen file was the last one's (kept on the card, no longer its)
    t.frozenFile.clear();
    t.kind = kind;
    t.preset = 0;
    for (float& m : t.macro) m = 0.5f;
    if (const SynthSpec* spec = specFor(kind)) spec->loadPreset(t, 0);
    for (int scene = 0; scene < kMaxScenes; ++scene)
        for (int lane = 0; lane < kSynthMacros && t.automation.has(scene); ++lane) // the macros' lanes; the effects' are still the same effects
            for (float& v : t.automation[scene][lane]) v = kAutoNone;
    for (ModSettings& m : t.mods) // a MOD on a macro goes with the macros; one on an effect or a send stays
        if (modTargetIsMacro(m.target)) m = ModSettings();
    if (!holdsRecording(kind)) t.sample[0] = '\0'; // (a sampler and a CLOUD pass theirs to each other; nothing else keeps one)
    if (kind == TrackKind::Drums) chokeTheHats(t); // a new kit (told with the song, next)
    if (kind == TrackKind::Drums) t.noteFeel = TrackFeel(), t.noteDice = NoteDice(); // (a kit's feel is its lanes'; a synth's, and its DICE, carry over to another synth)
    sendSong(); // the engine is given the song afresh, with the new instrument in its place
    resendFrozen(); // ...and the frozen files with it (not the new instrument's: it has none)
    // Undo keeps its steps: they put back the other tracks, and pass this one by (it is another kind now).
    if (undoReady_) cellMark_ = cellMark(), soundMark_ = soundMark(); // (its new sound is not a step either)
    return true;
}

void Session::audition(int track, int pitch, float velocity) {
    // Reuse the slot already holding this key, else the one that ends soonest.
    Sounding* slot = &sounding_[0];
    for (Sounding& s : sounding_) {
        if (s.track == track && s.pitch == pitch) { slot = &s; break; }
        if (s.track < 0 || (slot->track >= 0 && s.until < slot->until)) slot = &s;
    }
    Command c;
    c.track = slot->track;
    c.a = slot->pitch;
    c.e = 1; // an audition's: the song's own note on the key plays on, and the song's note-off leaves it (engine)
    c.type = Command::NoteOff;
    if (slot->track >= 0) engine.send(c);
    c.type = Command::NoteOn;
    c.track = track;
    c.a = pitch;
    c.value = velocity;
    engine.send(c);
    // (A setting turned while X holds this very key is heard on the held note: it stays held. A key of a
    // chord X holds, too: its slot is held, not only the key heard_ names.)
    const bool held = hearingHeld() && heard_.lane < 0 && heard_.track == track && slot->track == track && slot->pitch == pitch && slot->until == kHeldOn;
    slot->track = track;
    slot->pitch = pitch;
    slot->until = held ? kHeldOn : now_ + kAuditionMs;
}

void Session::auditionHeld(int track, int pitch, float velocity, const void* owner) { auditionHeld(track, &pitch, 1, velocity, owner); }

void Session::auditionHeld(int track, const int* pitches, int count, float velocity, const void* owner) {
    if (!pitches || count <= 0) return;
    letGoHeard();
    for (int i = 0; i < count; ++i) {
        audition(track, pitches[i], velocity);
        for (Sounding& s : sounding_) // held at once, so the chord's next key does not take this one's slot
            if (s.track == track && s.pitch == pitches[i]) s.until = kHeldOn;
    }
    heard_ = Heard();
    heard_.track = track;
    heard_.pitch = pitches[0];
    heard_.since = now_;
    heard_.owner = owner;
    heard_.held = true;
}

void Session::hearLaneHeld(int track, int lane, float level, const void* owner, float start, float part) {
    if (track < 0 || track >= kNumTracks || lane < 0 || lane >= kDrumLanes) return;
    letGoHeard();
    for (LaneStop& stop : laneStops_)
        if (stop.track == track && stop.lane == lane) stop.track = -1; // a tap just before: not this one's stop
    Command c;
    c.type = Command::Trigger;
    c.track = track;
    c.a = lane;
    c.b = static_cast<int>(std::round(start * 10000.f));
    c.c = static_cast<int>(std::round(part * 10000.f));
    c.value = level;
    c.e = 1; // StopAudition fades this one, and nothing else on the lane
    engine.send(c);
    heard_ = Heard();
    heard_.track = track;
    heard_.lane = lane;
    heard_.since = now_;
    heard_.owner = owner;
    heard_.held = true;
}

void Session::letGoHeard(Uint32 lasts) {
    if (!hearingHeld()) return;
    heard_.held = false;
    const Uint32 least = heard_.since + lasts; // a tap is heard as it always was
    heard_.ends = now_ > least ? now_ : least;
    if (heard_.lane < 0) {
        for (Sounding& s : sounding_)
            if (s.track == heard_.track && s.until == kHeldOn) s.until = heard_.ends; // (every key of a chord held)
    } else if (now_ < least && !project.tracks[heard_.track].laneSample[heard_.lane][0]) {
        heard_.ends = 0; // the built-in drum tapped: heard whole, as it always was (at most 1.8 s)
    } else {
        LaneStop* free = &laneStops_[0];
        for (LaneStop& stop : laneStops_)
            if (stop.track < 0 || (free->track >= 0 && stop.at < free->at)) free = &stop;
        if (free->track >= 0) stopLane(free->track, free->lane); // all four waiting: the soonest goes now
        free->track = heard_.track;
        free->lane = heard_.lane;
        free->at = heard_.ends;
    }
    endHearing();
}

void Session::hearFor(Uint32 ms) {
    if (heard_.track < 0) return;
    if (hearingHeld()) {
        letGoHeard(ms);
        return;
    }
    if (heard_.ends == 0 || now_ >= heard_.ends) return; // heard whole, or stopped already
    const Uint32 was = heard_.ends;
    heard_.ends = heard_.since + ms > now_ ? heard_.since + ms : now_;
    if (heard_.lane >= 0) {
        for (LaneStop& stop : laneStops_)
            if (stop.track == heard_.track && stop.lane == heard_.lane) stop.at = heard_.ends;
    } else {
        for (Sounding& s : sounding_)
            if (s.track == heard_.track && s.pitch == heard_.pitch && s.until == was) s.until = heard_.ends;
    }
    endHearing();
}

void Session::stopHeard(const void* owner) {
    if (!hearingOn(owner)) return;
    heard_.held = false;
    heard_.ends = now_;
    if (heard_.lane >= 0) {
        for (LaneStop& stop : laneStops_)
            if (stop.track == heard_.track && stop.lane == heard_.lane) stop.track = -1;
        stopLane(heard_.track, heard_.lane);
    } else {
        for (Sounding& s : sounding_)
            if (s.track == heard_.track && (s.pitch == heard_.pitch || s.until == kHeldOn)) s.until = now_; // (a chord's other keys held)
    }
    endHearing();
}

void Session::keepHearing(bool xHeld, const void* screen) {
    if (!hearingHeld()) return;
    // A lane the sound designer's page holds is let go by the page (serveKit), or when it goes away
    // (serveDesigner), or here when the handheld moves to another track: never by X or a screen.
    if (heard_.owner == &designer_) {
        if (project.track != heard_.track) letGoHeard();
        return;
    }
    if (!xHeld || screen != heard_.owner || project.track != heard_.track) letGoHeard();
}

void Session::stopLane(int track, int lane) {
    Command c;
    c.type = Command::StopAudition;
    c.track = track;
    c.a = lane;
    engine.send(c);
}

void Session::endHearing() {
    for (LaneStop& stop : laneStops_) {
        if (stop.track < 0 || now_ < stop.at) continue;
        stopLane(stop.track, stop.lane);
        stop.track = -1;
    }
    for (Sounding& s : sounding_) {
        if (s.track < 0 || now_ < s.until) continue;
        Command c;
        c.type = Command::NoteOff;
        c.track = s.track;
        c.a = s.pitch;
        c.e = 1; // (an audition's)
        engine.send(c);
        s.track = -1;
    }
}

void Session::dropHearing() {
    modsHeard_ = ModsHeard(); // (the engine has let go: a new song takes every track away, panic stops)
    if (heard_.track >= 0 && heard_.held) heard_.ends = now_;
    heard_.held = false;
    for (LaneStop& stop : laneStops_) stop.track = -1;
    for (Sounding& s : sounding_)
        if (s.until == kHeldOn) s.until = now_; // (its NoteOff, next update, finds it let go already)
}

void Session::update(Uint32 nowMs) {
    engine.noteMainAlive(); // first: the engine lets go of auditions outliving these (kOrphanAuditionMs)
    // QUEUED MUTES: the engine has set (or called off) every gate of the last asking.
    if (mutesWaiting_ && engine.heardDone() == mutesAsked_) mutesWaiting_ = false;
    now_ = nowMs;
    engine.setCatchTrack(catchFrom()); // CATCH of one track: the engine remembers the one chosen (-1: none, nothing spent)
    if (bounce_ && bounce_->done.load() && bounce_->what == Bounce::ToSamples && !bounce_->seen) { // a bounce into samples: open lists see it
        bounce_->seen = true;
        if (bounce_->files > 0) ++sampleFiles_;
    }
    if (bounce_ && bounce_->done.load() && bounce_->noMemory.load() && !bounce_->noMemorySaid) { // THE MEMORY GUARD
        bounce_->noMemorySaid = true;
        say(kNoMemoryToBounce);
    }
    collectFreeze(); // a done freeze installed (its take, its flag, FROZEN said)
    checkFrozenShape(); // ...and a frozen song whose shape moved unfrozen (every file stale together)
    if (wifi_.here()) wifi_.update(nowMs, transferOn(), view == View::Settings && wifiLooking); // (each call on the WiFi's own thread)
    engine.collectGarbage();
    {
        unsigned heard = 0;
        engine.playScene(&heard);
        const std::size_t done = moves_.size() - movesUnheard(heard); // the moves the engine has heard are done with
        if (done > 0) moves_.erase(moves_.begin(), moves_.begin() + static_cast<std::ptrdiff_t>(done));
    }
    readPlayhead();
    writePending(); // hits and keys played in a step's second half, for the step that has now begun
    growRecordings(); // ...and the notes held, as long as they have sounded
    // AT END STOP: the engine has stopped the playing it was last sent, by itself, at the song's end.
    if (project.playing && playsSent_ != 0 && engine.songEnded() == playsSent_) project.playing = false;
    if (takeOnly_ && !project.playing) setMidiRecording(false); // L3's take ends however it stopped (its end, a load)
    syncClick();
    project.silenced = engine.silenced();
    // The screen's brightness and the light round the stick (nothing, where they are not the program's).
    if (lights_.screenHere() || lights_.ringHere()) lights_.update(nowMs, brightness_, ringNow());

    // A full queue loses commands, and then the engine and the song no longer
    // agree (a note on the screen that never plays). It takes the audio thread
    // standing still for seconds, so it is rare; when it has happened, wait
    // for the queue to empty and send the whole song again. If that overflows
    // too, dropped() moves again and this comes round once more.
    if (const unsigned lost = engine.dropped(); lost != droppedSeen_ && engine.caughtUp()) {
        droppedSeen_ = lost;
        sendSong(); // the same song: undo and redo are kept
        resendFrozen(); // ...and the frozen flags with it (sendSong sends no frozen files)
        ++resyncs_;
    }

    hearMidi();
    serveDesigner();

    // Undo's bookkeeping. The cell being worked on is watched directly (the
    // grids change it hit by hit); everything else that changes a pattern
    // says so itself (noteEdit). When things have been still for a while,
    // that stillness is what the next step of undo will return to.
    if (!undoReady_) {
        undoReady_ = true;
        settled_ = patternsNow();
        cellMark_ = cellMark();
        soundMark_ = soundMark();
    }
    if (const std::uint64_t mark = cellMark(); mark != cellMark_) {
        cellMark_ = mark;
        noteEdit();
    }
    // A list of recordings open: what it puts on is looked at when it closes, and a burst of edits it
    // was opened in goes on till then (browsingRecordings).
    if (const std::uint64_t mark = soundMark(); !browsing_ && mark != soundMark_) {
        soundMark_ = mark;
        noteEdit();
    }
    // A TAKE (takeToUndo): its start closes what was being edited before it, it is not closed by a pause, and its end
    // closes it, so the take is its own step of undo.
    const bool taking = undoReady_ && midiRecord_ && project.playing;
    if (taking != taking_) {
        if (taking) {
            if (editing_) settled_ = patternsNow(); // (what was being edited before it: its own step, ended here)
            editing_ = false;
            takeToUndo_ = false;
        } else {
            takeToUndo_ = editing_; // it wrote something: that step is the take
            if (editing_) settled_ = patternsNow();
            editing_ = false;
        }
        taking_ = taking;
    }
    if (editing_ && !browsing_ && !taking_ && !heldStep_ && nowMs - editedAt_ >= 700) {
        editing_ = false;
        settled_ = patternsNow();
    }

    // The WiFi page refuses a song sent under the open one's name: it is told which that is.
    if (songName_ != toldOpenSong_) {
        toldOpenSong_ = songName_;
        transfer_.setOpenSong(songName_);
    }
    // BACK UP on the page asks for what is owed before it reads the card: the open song (and what a
    // rename still owes the shut ones), and the settings. Written here, the thread that has them; the
    // server waits for the answer (Transfer::saveWaitMs).
    if (const unsigned asked = transfer_.saveAsked(); asked != saveAnswered_) {
        followNow();
        saveNow();
        keepSettingsNow();
        saveAnswered_ = asked;
        transfer_.savedFor(asked);
    }
    // A new program has arrived: ask whoever is holding the handheld.
    if (transfer_.updatesArrived() != seenUpdates_) {
        seenUpdates_ = transfer_.updatesArrived();
        struct stat info;
        updateWaiting_ = stat((programFolder_ + "/apotheca.pending").c_str(), &info) == 0;
        updateMegabytes_ = updateWaiting_ ? static_cast<float>(info.st_size) / (1024.f * 1024.f) : 0.f;
    }
    // A chord pack that has just arrived over WiFi is there to pick from at once. (Only for a pack: every
    // pack was read again for any file sent, a recording too, until review 2026-11-23.)
    if (transfer_.chordsReceived() != seenChords_) {
        seenChords_ = transfer_.chordsReceived();
        if (!chordFolder_.empty()) packs = loadChordPacks(chordFolder_);
    }
    // RESTORE on the page: settings set as SET sets them (and kept once they stand still), the player's
    // presets and kits read again, and an open list of recordings shows a folder made.
    if (transfer_.settingsArrived() != seenSettings_) {
        seenSettings_ = transfer_.settingsArrived();
        for (const Transfer::SettingsSent& sent : transfer_.takeSettings()) {
            if (sent.file == "settings.txt") applySettings(sent.text);
            if (sent.file == "volume.txt") setVolume(static_cast<float>(std::atoi(sent.text.c_str())) / 100.f);
        }
    }
    if (transfer_.presetsReceived() != seenPresets_) {
        seenPresets_ = transfer_.presetsReceived();
        if (!presetFolder_.empty()) usePresetFolder(presetFolder_);
    }
    if (transfer_.foldersReceived() != seenFolders_) {
        seenFolders_ = transfer_.foldersReceived();
        ++sampleFiles_;
    }
    // And a recording renamed, moved, deleted or sent from the page: the open song follows.
    // The songs that are shut follow a rename or a move too, on this thread: the one that autosaves.
    // Open lists of recordings read the card again (sampleFiles_).
    const std::vector<Transfer::Change> changes = transfer_.takeChanges();
    if (!changes.empty()) {
        ++sampleFiles_;
        std::vector<std::pair<std::string, std::string>> renames, moved;
        for (const Transfer::Change& change : changes) {
            recordingChanged(change.from, change.to, false);
            renames.push_back({change.from, change.to}); // one sent or deleted has no name on one side, and is passed over there
            if (!change.from.empty() && !change.to.empty() && sampleNameOk(change.from) && sampleNameOk(change.to)) moved.push_back(renames.back());
        }
        // Every step of undo follows the frame's renames in one pass over its text, in order (a folder sent
        // whole is many: a pass for each was twenty-one songs' texts gone through again each time).
        undoFollows(moved);
        followLater(renames); // a few files a frame, below (it was all at once: a freeze)
        // The open song is written now, not at the next autosave: its revs will have the new
        // name, and a flat battery in between would leave the song itself with the old one.
        for (const auto& rename : renames)
            if (!rename.first.empty() && !rename.second.empty()) { saveNow(); break; }
    }

    // Saved songs following a rename (a carry, the WiFi page): a few files a frame.
    followSome();

    // What has come in from the input goes to the recorder.
    if (rec_ == Rec::Waiting || rec_ == Rec::Recording) {
        float block[2048];
        for (int got = input_->read(block, 2048); got > 0; got = input_->read(block, 2048)) recorder_.feed(block, got), inputScope_.write(block, got, 1); // (and the phone's SCOPE at INPUT)
        if (recorder_.state() == Recorder::Recording) rec_ = Rec::Recording;
        if (recorder_.full()) finishRecording(); // twenty seconds
    }

    // Fitted recordings follow the tempo, once it has stopped moving for a
    // quarter of a second: no point stretching for every number on the way.
    if (project.tempo != seenTempo_) {
        seenTempo_ = project.tempo;
        tempoMovedAt_ = nowMs;
    }
    if (nowMs - tempoMovedAt_ >= kTempoSettleMs) steadyTempo_ = seenTempo_;
    collectJob(false);
    reapJobs(false);
    collectLoadJob(false); // a read lands whole, while its track still wants it
    reapLoads(false);
    keepTables(false); // MORPH's own tables: what is made handed in, what is owed started
    finishCarry();
    finishHits(false); // a lane's hits found: its SENSITIVITY put on (SLICES AT THE HITS)
    if (!job_ && steadyTempo_ > 0.f) {
        for (int track = 0; track < kNumTracks && !job_; ++track)
            for (int lane = 0; lane < kDrumLanes && !job_; ++lane)
                if (wantsFitting(track, lane)) startJob(track, lane);
    }
    if (nowMs >= nextSaveAt_) {
        nextSaveAt_ = nowMs + kSaveEveryMs;
        saveNow();
    }
    if (settingsOwed() && nowMs - keepAfter_ >= kKeepRestMs) keepSettingsNow(); // (stood still a second: G43)
    endHearing();
    syncSong();
}

unsigned Session::stirring() const {
    unsigned stirs = 0;
    if (stretchingBesidesReads() || hits_) stirs |= kStirFitting; // (a fit starts in update() when the tempo has settled: stretching() from that pass; a lane's hits being found land by themselves too)
    if (loadJob_ || marked_.waiting()) stirs |= kStirLoading; // THE LOADING MARK: a read lands by itself, its mark comes after kLoadingAfterMs and its piece runs
    if (rec_ == Rec::Waiting || rec_ == Rec::Recording) stirs |= kStirRecording;
    if (bouncing()) stirs |= kStirBouncing;
    if (transferOn()) stirs |= kStirWifi;
    return stirs;
}

void Session::setSceneSteps(int scene, int steps) {
    if (scene < 0 || scene >= kMaxScenes) return;
    // Any number from one step to every step of its longest cell; "all of them" is kept as 0,
    // so the scene grows again if a cell in it is made longer.
    const int whole = project.barStartsAt(scene, project.sceneBars(scene));
    steps = steps < 1 ? 1 : (steps >= whole ? 0 : steps);
    if (project.steps[scene] == steps) return;
    project.steps[scene] = steps;
    noteEdit();
    Command c;
    c.type = Command::SetSceneSteps;
    c.scene = scene;
    c.a = steps;
    engine.send(c);
}

void Session::setCellBars(int track, int scene, int bars) {
    if (track < 0 || track >= kNumTracks || scene < 0 || scene >= kMaxScenes) return;
    if (frozenLocked(track)) { say("UNFREEZE FIRST"); return; }
    bars = bars < 2 ? 1 : (bars < 4 ? 2 : (bars < 8 ? 4 : 8));
    TrackData& t = project.tracks[track];
    const int was = t.bars[scene] < 1 ? 1 : t.bars[scene];
    if (bars == was) return;
    // A FILL made (on or off) in a cell made eight bars long becomes its eighth bar, as it is (an emptied
    // one empty: not filled in below), and the cell has no FILL any more (fill_rule.hpp; owner, 2026-11-25).
    const bool fillIsBar8 = bars >= kMaxBars && t.fillMade(scene);
    t.bars[scene] = bars;
    if (fillIsBar8) t.fill[scene] = kFillNone;
    // Made longer: the new bars are filled with what the cell already plays, round and round, so a
    // one-bar loop made two bars long is the loop twice, ready to be changed in its second half.
    // Only bars with nothing in them: a bar that was written, then hidden by shortening the cell,
    // comes back as it was.
    bool filled = false;
    for (int bar = was; bar < bars && t.kind != TrackKind::None; ++bar) {
        if (bar == kFillSlot && fillIsBar8) continue;
        const int from = bar % was;
        bool automated = false;
        for (int lane = 0; lane < kAutoLanes; ++lane)
            for (int step = 0; step < kSteps; ++step) automated = automated || t.automation[scene][lane][bar * kSteps + step] >= 0.f;
        if (!t.drums[scene][bar].empty() || !t.notes[scene][bar].empty() || automated) continue;
        t.drums[scene][bar] = t.drums[scene][from];
        t.notes[scene][bar] = t.notes[scene][from];
        for (int lane = 0; lane < kAutoLanes; ++lane)
            for (int step = 0; step < kSteps; ++step) t.automation[scene][lane][bar * kSteps + step] = t.automation[scene][lane][from * kSteps + step];
        filled = true;
    }
    noteEdit();
    if (filled) sendTrackImage(track); // every bar of it, in one piece
    if (track == project.track && scene == project.scene && !t.barThere(scene, project.bar)) project.bar = bars - 1;
    Command c;
    c.type = Command::SetCellBars;
    c.track = track;
    c.scene = scene;
    c.a = bars;
    engine.send(c);
    if (fillIsBar8) {
        c.type = Command::SetCellFill; // (an eighth bar plays as the cell's own; made shorter again, it is no FILL)
        c.a = 0;
        engine.send(c);
    }
}

// ---- copy a bar ---------------------------------------------------------------------------

namespace {
bool sameDrumBar(const DrumPattern& a, const DrumPattern& b) {
    return std::memcmp(a.level, b.level, sizeof a.level) == 0 && std::memcmp(a.nudge, b.nudge, sizeof a.nudge) == 0 &&
           std::memcmp(a.chance, b.chance, sizeof a.chance) == 0 && std::memcmp(a.start, b.start, sizeof a.start) == 0 &&
           std::memcmp(a.fromDice, b.fromDice, sizeof a.fromDice) == 0 && std::memcmp(a.fx, b.fx, sizeof a.fx) == 0 &&
           std::memcmp(a.diceSeed, b.diceSeed, sizeof a.diceSeed) == 0;
}
// (A note and a chord have no bytes that are not set: they are compared whole, as cellMark hashes them.)
bool sameNoteBar(const NotePattern& a, const NotePattern& b) { return std::memcmp(a.notes, b.notes, sizeof a.notes) == 0 && std::memcmp(a.chords, b.chords, sizeof a.chords) == 0; }
} // namespace

Session::BarCopy Session::copyBar(int track, int scene, int bar) {
    if (track < 0 || track >= kNumTracks || scene < 0 || scene >= kMaxScenes || bar < 0 || bar >= kMaxBars) return BarCopy::NoTrack;
    const TrackData& t = project.tracks[track];
    if (t.kind == TrackKind::None) return BarCopy::NoTrack;
    clipBeforeCopy_ = clip_;
    clip_.has = true;
    clip_.drums = t.kind == TrackKind::Drums;
    clip_.track = track;
    clip_.scene = scene;
    clip_.bar = bar;
    clip_.drumBar = clip_.drums ? t.drums[scene][bar] : DrumPattern();
    clip_.noteBar = clip_.drums ? NotePattern() : t.notes[scene][bar];
    for (int lane = 0; lane < kAutoLanes; ++lane)
        for (int step = 0; step < kSteps; ++step) clip_.automation[lane][step] = t.automation[scene][lane][bar * kSteps + step];
    ++barCopies_;
    return BarCopy::Done;
}

Session::BarCopy Session::pasteBar(int track, int scene, int bar) {
    if (track < 0 || track >= kNumTracks || scene < 0 || scene >= kMaxScenes || bar < 0 || bar >= kMaxBars) return BarCopy::NoTrack;
    if (frozenLocked(track)) return BarCopy::Locked;
    TrackData& t = project.tracks[track];
    if (t.kind == TrackKind::None) return BarCopy::NoTrack;
    if (!clip_.has) return BarCopy::NothingCopied;
    if (clip_.drums && t.kind != TrackKind::Drums) return BarCopy::DrumsOnDrums;
    if (!clip_.drums && !isSynth(t.kind)) return BarCopy::NotesOnNotes;

    // What goes on: the bar as copied, a note that runs over the bar line held to the end of THIS cell
    // (as the roll holds a length: a note may run on over the bar lines, not past the cell).
    NotePattern notes = clip_.noteBar;
    const int bars = t.bars[scene] < 1 ? 1 : (t.bars[scene] > kMaxBars ? kMaxBars : t.bars[scene]);
    if (!t.barThere(scene, bar)) return BarCopy::NoTrack; // (a bar the cell does not have, nor its FILL: the grids never show one)
    const int room = ((bar < bars ? bars : kMaxBars) - bar) * kSteps; // (the FILL: to its own end, as longestFrom has it)
    for (NoteEvent& n : notes.notes)
        if (n.velocity > 0.f && n.length > static_cast<float>(room - n.step)) n.length = static_cast<float>(room - n.step);
    for (ChordEvent& c : notes.chords)
        if (c.velocity > 0.f && c.length > static_cast<float>(room - c.step)) c.length = static_cast<float>(room - c.step);
    // Automation only onto the track it came from: another track's lanes are other knobs.
    const bool lanes = track == clip_.track;
    bool same = clip_.drums ? sameDrumBar(t.drums[scene][bar], clip_.drumBar) : sameNoteBar(t.notes[scene][bar], notes);
    for (int lane = 0; lane < kAutoLanes && lanes && same; ++lane)
        same = std::memcmp(&t.automation[scene][lane][bar * kSteps], clip_.automation[lane], sizeof clip_.automation[lane]) == 0;
    if (same) return BarCopy::Same; // nothing to do, and no step of undo

    // A step of undo of its own, as NEXT SCENE's: whatever was being edited just before ends here.
    beginOwnUndoStep();
    if (clip_.drums) t.drums[scene][bar] = clip_.drumBar;
    else t.notes[scene][bar] = notes;
    if (lanes)
        for (int lane = 0; lane < kAutoLanes; ++lane)
            for (int step = 0; step < kSteps; ++step) t.automation[scene][lane][bar * kSteps + step] = clip_.automation[lane][step];
    sendTrackImage(track); // every bar of it, in one piece (as setCellBars)
    endOwnUndoStep();
    // Spent: a paste clears the copy (a Same, or a refusal, keeps it). The owner, 2026-11-25, reversing gesture
    // audit G23's kept copy of that morning, for a bar as for a cell and a scene (song-screen.md).
    clip_.has = false;
    return BarCopy::Done;
}

Session::BarCopy Session::copyBarHere() {
    const BarCopy answer = copyBar(project.track, project.scene, project.bar);
    say(barCopyWords(answer, false, project.bar, project.current().onFill(project.scene, project.bar)).c_str());
    return answer;
}

Session::BarCopy Session::pasteBarHere() {
    const BarCopy answer = pasteBar(project.track, project.scene, project.bar);
    say(barCopyWords(answer, true, project.bar, project.current().onFill(project.scene, project.bar)).c_str());
    return answer;
}

std::string Session::barCopyWords(BarCopy answer, bool paste, int bar, bool fill) {
    char text[64];
    if (fill && answer == BarCopy::Done) return paste ? "PASTED ON THE FILL" : "FILL COPIED"; // (the bar is a cell's FILL)
    if (fill && answer == BarCopy::Same) return "THE FILL IS THE SAME";
    switch (answer) {
    case BarCopy::Done: std::snprintf(text, sizeof text, paste ? "PASTED ON BAR %d" : "BAR %d COPIED", bar + 1); break;
    case BarCopy::Same: std::snprintf(text, sizeof text, "BAR %d IS THE SAME ALREADY", bar + 1); break;
    case BarCopy::NothingCopied: return "NOTHING COPIED YET";
    case BarCopy::DrumsOnDrums: return "DRUMS GO ON A DRUM TRACK";
    case BarCopy::NotesOnNotes: return "NOTES GO ON A NOTE TRACK";
    case BarCopy::NoTrack: return "NO BAR HERE";
    case BarCopy::Locked: return "UNFREEZE FIRST";
    }
    return text;
}

Session::SceneCopy Session::copyScene(int scene) {
    if (scene < 0 || scene >= kMaxScenes) return SceneCopy::NoScene;
    *sceneClipBeforeCopy_ = *sceneClip_;
    sceneClip_->has = true;
    sceneClip_->scene = scene;
    for (int t = 0; t < kNumTracks; ++t) {
        const TrackData& from = project.tracks[t];
        SceneClip::Track& to = sceneClip_->tracks[t];
        to.kind = from.kind;
        to.bars = from.bars[scene];
        to.fill = from.fill[scene];
        std::memcpy(to.drums, from.drums[scene], sizeof to.drums);
        std::memcpy(to.notes, from.notes[scene], sizeof to.notes);
        std::memcpy(to.automation, from.automation[scene], sizeof to.automation);
    }
    std::memcpy(sceneClip_->lanes, static_cast<const ProjectHead&>(project).sceneAuto[scene], sizeof sceneClip_->lanes); // THE SCENE'S LANES (auto-reach; none: blank)
    sceneClip_->repeats = project.repeats[scene];
    sceneClip_->steps = project.steps[scene];
    sceneClip_->tempo = project.sceneTempo[scene];
    sceneClip_->meter = project.meterOf(scene);
    std::memcpy(sceneClip_->barTempo, project.barTempo[scene], sizeof sceneClip_->barTempo);
    std::memcpy(sceneClip_->barMeter, project.barMeter[scene], sizeof sceneClip_->barMeter);
    ++sceneCopies_;
    return SceneCopy::Done;
}

Session::SceneCopy Session::pasteScene(int scene) {
    if (scene < 0 || scene >= kMaxScenes) return SceneCopy::NoScene;
    if (!sceneClip_->has) return SceneCopy::NothingCopied;
    // Only what would be pasted counts: a track whose instrument changed since to another kind is skipped below.
    bool same = project.repeats[scene] == sceneClip_->repeats && project.steps[scene] == sceneClip_->steps && project.sceneTempo[scene] == sceneClip_->tempo && project.meterOf(scene) == sceneClip_->meter &&
                std::memcmp(project.barTempo[scene], sceneClip_->barTempo, sizeof sceneClip_->barTempo) == 0 &&
                std::memcmp(project.barMeter[scene], sceneClip_->barMeter, sizeof sceneClip_->barMeter) == 0 &&
                std::memcmp(static_cast<const ProjectHead&>(project).sceneAuto[scene], sceneClip_->lanes, sizeof sceneClip_->lanes) == 0;
    for (int t = 0; t < kNumTracks && same; ++t) {
        const TrackData& target = project.tracks[t];
        const SceneClip::Track& clip = sceneClip_->tracks[t];
        if (!pasteKindsFit(clip.kind, target.kind)) continue;
        same = target.bars[scene] == clip.bars && target.fill[scene] == clip.fill && std::memcmp(&target.drums[scene], clip.drums, sizeof clip.drums) == 0 &&
               std::memcmp(&target.notes[scene], clip.notes, sizeof clip.notes) == 0 &&
               std::memcmp(&target.automation[scene], clip.automation, sizeof clip.automation) == 0;
    }
    if (same) return SceneCopy::Same; // nothing to do, and no step of undo

    // A step of undo of its own, as pasteBar's: whatever was being edited just before ends here.
    beginOwnUndoStep();
    unfreezeAll("UNFROZEN"); // the pasted cells are another song: frozen files stale together
    for (int t = 0; t < kNumTracks; ++t) {
        TrackData& target = project.tracks[t];
        const SceneClip::Track& clip = sceneClip_->tracks[t];
        if (!pasteKindsFit(clip.kind, target.kind)) continue; // another kind now: a drum bar cannot go on a synth
        target.bars[scene] = clip.bars;
        target.fill[scene] = clip.fill;
        std::memcpy(target.drums[scene], clip.drums, sizeof clip.drums);
        std::memcpy(target.notes[scene], clip.notes, sizeof clip.notes);
        if (target.kind == TrackKind::Drums) sendDrumPattern(t, scene);
        else if (isSynth(target.kind)) sendNotePattern(t, scene);
        clearAutomation(t, scene, -1);
        for (int lane = 0; lane < kAutoLanes; ++lane)
            for (int step = 0; step < kAutoSteps; ++step)
                if (clip.automation[lane][step] >= 0.f) setAutomation(t, scene, lane, step, clip.automation[lane][step]);
    }
    clearSceneAutomation(scene, -1); // THE SCENE'S LANES (auto-reach): the scene's own replaced by the copy's
    for (int lane = 0; lane < kSceneLanes; ++lane)
        for (int step = 0; step < kAutoSteps; ++step)
            if (sceneClip_->lanes[lane][step] >= 0.f) setSceneAutomation(scene, lane, step, sceneClip_->lanes[lane][step]);
    project.repeats[scene] = sceneClip_->repeats;
    project.steps[scene] = sceneClip_->steps;
    project.sceneTempo[scene] = sceneClip_->tempo;
    project.sceneMeter[scene] = sceneClip_->meter;
    std::memcpy(project.barTempo[scene], sceneClip_->barTempo, sizeof sceneClip_->barTempo);
    std::memcpy(project.barMeter[scene], sceneClip_->barMeter, sizeof sceneClip_->barMeter);
    Command c;
    c.type = Command::SetSceneRepeats;
    c.scene = scene;
    c.a = sceneClip_->repeats;
    engine.send(c);
    c.type = Command::SetSceneSteps;
    c.a = sceneClip_->steps;
    engine.send(c);
    c.type = Command::SetSceneTempo;
    c.value = sceneClip_->tempo;
    engine.send(c);
    c.type = Command::SetSceneMeter;
    c.a = sceneClip_->meter;
    engine.send(c);
    for (int bar = 0; bar < kMaxBars; ++bar) {
        c.type = Command::SetBarTempo;
        c.a = bar;
        c.value = sceneClip_->barTempo[bar];
        engine.send(c);
        c.type = Command::SetBarMeter;
        c.value = 0.f;
        c.b = sceneClip_->barMeter[bar];
        engine.send(c);
    }
    if (scene == project.scene) project.bar = 0;
    endOwnUndoStep();
    // Spent: a paste clears the copy, and its brass mark with it (a Same, or a refusal, keeps it; the owner,
    // 2026-11-25, reversing gesture audit G23's kept copy). R1 on the copied scene clears it unpasted.
    sceneClip_->has = false;
    return SceneCopy::Done;
}

void Session::clearSceneCopy() {
    if (!sceneClip_->has) return;
    *sceneClipBeforeCopy_ = *sceneClip_;
    sceneClip_->has = false;
    ++sceneCopies_; // (the clipboard changed: a panic begun with this R1 puts it back, as it does a copy)
}

Session::SceneCopy Session::copySceneHere(int scene) {
    const SceneCopy answer = copyScene(scene);
    say(sceneCopyWords(answer, false, scene).c_str());
    return answer;
}

Session::SceneCopy Session::pasteSceneHere(int scene) {
    const SceneCopy answer = pasteScene(scene);
    say(sceneCopyWords(answer, true, scene).c_str());
    return answer;
}

std::string Session::sceneCopyWords(SceneCopy answer, bool paste, int scene) {
    char text[64];
    switch (answer) {
    case SceneCopy::Done: std::snprintf(text, sizeof text, paste ? "PASTED ON SCENE %d" : "SCENE %d COPIED", scene + 1); break;
    case SceneCopy::Same: std::snprintf(text, sizeof text, "SCENE %d IS THE SAME", scene + 1); break;
    case SceneCopy::NothingCopied: return "NOTHING COPIED YET";
    case SceneCopy::NoScene: return "NO SCENE HERE";
    }
    return text;
}

Session::SceneClear Session::clearScene(int scene) {
    if (scene < 0 || scene >= kMaxScenes) return SceneClear::NoScene;
    bool empty = project.repeats[scene] == 1 && project.steps[scene] == 0 && project.sceneTempo[scene] <= 0.f && project.meterOf(scene) == kSteps;
    for (int bar = 0; bar < kMaxBars && empty; ++bar) empty = project.barTempo[scene][bar] <= 0.f && project.barMeter[scene][bar] <= 0;
    for (int t = 0; t < kNumTracks && empty; ++t)
        empty = project.tracks[t].bars[scene] == 1 && !project.tracks[t].holdsPieces(scene) && project.tracks[t].fill[scene] == kFillNone;
    for (int lane = 0; lane < kSceneLanes && empty; ++lane) empty = !hasSceneAutomation(scene, lane); // (THE SCENE'S LANES, auto-reach)
    if (empty) return SceneClear::AlreadyEmpty; // nothing to do, and no step of undo

    // A step of undo of its own, as pasteScene's.
    beginOwnUndoStep();
    unfreezeAll("UNFROZEN"); // the emptied cells are another song: frozen files stale together
    for (int t = 0; t < kNumTracks; ++t) {
        TrackData& target = project.tracks[t];
        if (target.bars[scene] == 1 && !target.holdsPieces(scene) && target.fill[scene] == kFillNone) continue;
        target.bars[scene] = 1;
        target.fill[scene] = kFillNone; // (its FILL goes with the rest: an emptied scene has none)
        // Blank, not dropped: undo restores into the pieces (a dropped one stays dropped).
        if (target.drums.has(scene))
            for (int bar = 0; bar < kMaxBars; ++bar) target.drums[scene][bar] = DrumPattern();
        if (target.notes.has(scene))
            for (int bar = 0; bar < kMaxBars; ++bar) target.notes[scene][bar] = NotePattern();
        clearAutomation(t, scene, -1);
        Command c; // what sendDrumPattern/sendNotePattern send for a blank cell (which read back pieces into being)
        c.track = t;
        c.scene = scene;
        c.type = Command::ClearCell;
        engine.send(c);
        c.type = Command::SetCellBars;
        c.a = 1;
        engine.send(c);
        c.type = Command::SetCellFill;
        c.a = 0;
        engine.send(c);
    }
    clearSceneAutomation(scene, -1); // THE SCENE'S LANES (auto-reach) go with the scene
    project.repeats[scene] = 1;
    project.steps[scene] = 0;
    project.sceneTempo[scene] = 0.f;
    project.sceneMeter[scene] = kSteps;
    std::memset(project.barTempo[scene], 0, sizeof project.barTempo[scene]);
    std::memset(project.barMeter[scene], 0, sizeof project.barMeter[scene]);
    Command r;
    r.type = Command::SetSceneRepeats;
    r.scene = scene;
    r.a = 1;
    engine.send(r);
    r.type = Command::SetSceneSteps;
    r.a = 0;
    engine.send(r);
    r.type = Command::SetSceneTempo;
    r.value = 0.f;
    engine.send(r);
    r.type = Command::SetSceneMeter;
    r.a = kSteps;
    engine.send(r);
    for (int bar = 0; bar < kMaxBars; ++bar) {
        r.type = Command::SetBarTempo;
        r.a = bar;
        r.value = 0.f;
        engine.send(r);
        r.type = Command::SetBarMeter;
        r.value = 0.f;
        r.b = 0;
        engine.send(r);
    }
    if (scene == project.scene) project.bar = 0;
    endOwnUndoStep();
    return SceneClear::Done;
}

Session::SceneClear Session::clearSceneHere(int scene) {
    const SceneClear answer = clearScene(scene);
    say(sceneClearWords(answer, scene).c_str());
    return answer;
}

std::string Session::sceneClearWords(SceneClear answer, int scene) {
    char text[64];
    switch (answer) {
    case SceneClear::Done: std::snprintf(text, sizeof text, "SCENE %d EMPTIED", scene + 1); break;
    case SceneClear::AlreadyEmpty: std::snprintf(text, sizeof text, "SCENE %d IS EMPTY", scene + 1); break;
    case SceneClear::NoScene: return "NO SCENE HERE";
    }
    return text;
}

// ---- the FILL ---------------------------------------------------------------------------------

Session::Fill Session::makeFill(int track, int scene, int from) {
    if (track < 0 || track >= kNumTracks || scene < 0 || scene >= kMaxScenes) return Fill::NoTrack;
    if (frozenLocked(track)) return Fill::Locked;
    TrackData& t = project.tracks[track];
    if (t.kind == TrackKind::None) return Fill::NoTrack;
    if (t.bars[scene] >= kMaxBars) return Fill::EightBars; // (its eighth bar is its own)
    if (t.fill[scene] == kFillOn) return Fill::AlreadyOn;
    beginOwnUndoStep(); // a step of undo of its own, as pasteBar's
    const bool make = t.fill[scene] == kFillNone;
    if (make) {
        // A copy of the bar it plays instead of: the cell's own bar in the scene's last bar (so it starts as
        // what would have played, and is changed from there), with that bar's automation. Notes and chords
        // that run over the bar line are held to the FILL's end, as a pasted bar's to its cell's.
        const int bars = t.bars[scene] < 1 ? 1 : t.bars[scene];
        if (from < 0 || from >= bars) from = project.lastBar(scene) % bars; // (none given: the bar it plays instead of)
        if (t.kind == TrackKind::Drums) {
            t.drums[scene][kFillSlot] = t.drums[scene][from];
        } else {
            NotePattern notes = t.notes[scene][from];
            for (NoteEvent& n : notes.notes)
                if (n.velocity > 0.f && n.length > static_cast<float>(kSteps - n.step)) n.length = static_cast<float>(kSteps - n.step);
            for (ChordEvent& c : notes.chords)
                if (c.velocity > 0.f && c.length > static_cast<float>(kSteps - c.step)) c.length = static_cast<float>(kSteps - c.step);
            t.notes[scene][kFillSlot] = notes;
        }
        if (t.automation.has(scene))
            for (int lane = 0; lane < kAutoLanes; ++lane)
                for (int step = 0; step < kSteps; ++step) t.automation[scene][lane][kFillSlot * kSteps + step] = t.automation[scene][lane][from * kSteps + step];
    }
    t.fill[scene] = kFillOn;
    if (make) {
        sendTrackImage(track); // its bar and the flag, in one piece (as pasteBar)
    } else {
        Command c;
        c.type = Command::SetCellFill;
        c.track = track;
        c.scene = scene;
        c.a = 1;
        engine.send(c);
    }
    endOwnUndoStep();
    return make ? Fill::Made : Fill::On;
}

Session::Fill Session::fillOff(int track, int scene) {
    if (track < 0 || track >= kNumTracks || scene < 0 || scene >= kMaxScenes || project.tracks[track].kind == TrackKind::None) return Fill::NoTrack;
    if (frozenLocked(track)) return Fill::Locked;
    TrackData& t = project.tracks[track];
    if (!t.fillMade(scene)) return Fill::NoFill;
    if (t.fill[scene] == kFillOff) return Fill::AlreadyOff;
    beginOwnUndoStep();
    t.fill[scene] = kFillOff; // (its bar is kept: on again, it is as it was)
    Command c;
    c.type = Command::SetCellFill;
    c.track = track;
    c.scene = scene;
    c.a = 0;
    engine.send(c);
    endOwnUndoStep();
    return Fill::Off;
}

Session::Fill Session::emptyFill(int track, int scene) {
    if (track < 0 || track >= kNumTracks || scene < 0 || scene >= kMaxScenes || project.tracks[track].kind == TrackKind::None) return Fill::NoTrack;
    if (frozenLocked(track)) return Fill::Locked;
    const TrackData& seen = project.tracks[track]; // (read through a const track: looking makes no piece)
    if (!seen.fillMade(scene)) return Fill::NoFill;
    const bool drums = seen.kind == TrackKind::Drums;
    bool empty = drums ? seen.drums[scene][kFillSlot].empty() : seen.notes[scene][kFillSlot].empty();
    for (int lane = 0; lane < kAutoLanes && empty && seen.automation.has(scene); ++lane)
        for (int step = 0; step < kSteps; ++step) empty = empty && seen.automation[scene][lane][kFillSlot * kSteps + step] < 0.f;
    if (empty) return Fill::AlreadyEmpty; // nothing plays in it already: no step of undo that does nothing
    beginOwnUndoStep();
    TrackData& t = project.tracks[track];
    if (drums) t.drums[scene][kFillSlot] = DrumPattern();
    else t.notes[scene][kFillSlot] = NotePattern();
    if (t.automation.has(scene))
        for (int lane = 0; lane < kAutoLanes; ++lane)
            for (int step = 0; step < kSteps; ++step) t.automation[scene][lane][kFillSlot * kSteps + step] = kAutoNone;
    sendTrackImage(track); // (it stays made, on or off: an emptied FILL is a drop, and is not made again as a copy)
    endOwnUndoStep();
    return Fill::Emptied;
}

bool Session::goToFill(int track, int scene) {
    if (track < 0 || track >= kNumTracks || scene < 0 || scene >= kMaxScenes || !project.tracks[track].fillMade(scene)) return false;
    project.track = track;
    project.scene = scene;
    project.bar = kFillSlot;
    return true;
}

Session::Fill Session::makeFillHere() {
    const Fill answer = makeFill(project.track, project.scene, project.bar);
    say(fillWords(answer).c_str());
    return answer;
}

Session::Fill Session::fillKeyHere() {
    const int track = project.track, scene = project.scene;
    if (track < 0 || track >= kNumTracks || scene < 0 || scene >= kMaxScenes || project.tracks[track].kind == TrackKind::None) {
        say(fillWords(Fill::NoTrack).c_str());
        return Fill::NoTrack;
    }
    const TrackData& t = project.tracks[track];
    Fill answer;
    if (!t.fillMade(scene)) {
        answer = makeFill(track, scene, project.bar); // (a cell of eight bars: EightBars, said)
        if (answer == Fill::Made) goToFill(track, scene);
    } else if (project.bar != kFillSlot) {
        goToFill(track, scene);
        return Fill::Shown; // (nothing said: the top bar reads FILL or FILL OFF)
    } else {
        answer = t.fillOn(scene) ? fillOff(track, scene) : makeFill(track, scene);
    }
    say(fillWords(answer).c_str());
    return answer;
}

Session::Fill Session::fillOffHere() {
    const Fill answer = fillOff(project.track, project.scene);
    say(fillWords(answer).c_str());
    return answer;
}

Session::Fill Session::emptyFillHere() {
    const Fill answer = emptyFill(project.track, project.scene);
    say(fillWords(answer).c_str());
    return answer;
}

std::string Session::fillWords(Fill answer) {
    switch (answer) {
    case Fill::Made: return "FILL MADE";
    case Fill::On: return "FILL ON";
    case Fill::Off: return "FILL OFF";
    case Fill::Emptied: return "FILL EMPTIED";
    case Fill::AlreadyOn: return "THE FILL IS ON";
    case Fill::AlreadyOff: return "THE FILL IS OFF";
    case Fill::AlreadyEmpty: return "THE FILL IS EMPTY";
    case Fill::NoFill: return "NO FILL HERE";
    case Fill::EightBars: return "NO FILL ON 8 BARS";
    case Fill::NoTrack: return "NO TRACK HERE";
    case Fill::Locked: return "UNFREEZE FIRST";
    case Fill::Shown: return "";
    }
    return "";
}

std::string Session::cellBarWords(const TrackData& track, int scene, int bar) {
    if (scene < 0 || scene >= kMaxScenes) return "";
    if (bar == kFillSlot && track.fillMade(scene)) return track.fillOn(scene) ? "FILL" : "FILL OFF";
    char text[32];
    std::snprintf(text, sizeof text, "BAR %d OF %d", bar + 1, track.bars[scene]);
    return text;
}

std::string Session::cellBarShort(const TrackData& track, int scene, int bar) {
    if (scene < 0 || scene >= kMaxScenes) return "";
    if (bar == kFillSlot && track.fillMade(scene)) return track.fillOn(scene) ? "FILL" : "FILL OFF";
    char text[32];
    std::snprintf(text, sizeof text, "BAR %d/%d", bar + 1, track.bars[scene]);
    return text;
}

const char* Session::fillKeyHint(const TrackData& track, int scene, int bar) {
    if (scene < 0 || scene >= kMaxScenes || track.bars[scene] >= kMaxBars) return nullptr;
    if (!track.fillMade(scene)) return "make fill";
    if (bar != kFillSlot) return "go to fill";
    return track.fillOn(scene) ? "fill off" : "fill on";
}

void Session::say(const char* text) {
    std::snprintf(saidText_, sizeof saidText_, "%s", text);
    ++saidCount_;
}

// A whole cell to the engine: emptied there in one command, then only what
// is in it. (Every step of eight bars would be four thousand commands.)
// A hit's step effects, as the engine is told them.
Command stepFxCommand(int track, int scene, int bar, int lane, int step, const StepFx& fx) {
    Command c;
    c.type = Command::SetStepFx;
    c.track = track;
    c.scene = scene;
    c.bar = bar;
    c.a = lane;
    c.b = step;
    c.c = fx.pitch;
    c.d = fx.ratchet;
    c.value = fx.reverse ? 1.f : 0.f;
    c.extra = fx.cutAndThrow();
    return c;
}

void Session::sendDrumPattern(int track, int scene) {
    noteEdit();
    Command c;
    c.track = track;
    c.scene = scene;
    c.type = Command::ClearCell;
    engine.send(c);
    c.type = Command::SetCellBars;
    c.a = project.tracks[track].bars[scene];
    engine.send(c);
    c.type = Command::SetCellFill;
    c.a = project.tracks[track].fillOn(scene) ? 1 : 0;
    engine.send(c);
    for (int bar = 0; bar < kMaxBars; ++bar) {
        const DrumPattern& p = project.tracks[track].drums[scene][bar];
        c.bar = bar;
        for (int lane = 0; lane < kDrumLanes; ++lane) {
            for (int step = 0; step < kSteps; ++step) {
                if (p.level[lane][step] <= 0.f) continue;
                c.a = lane;
                c.b = step;
                c.type = Command::SetStep;
                c.value = p.level[lane][step];
                engine.send(c);
                c.type = Command::SetStepNudge;
                c.value = p.nudge[lane][step];
                engine.send(c);
                c.type = Command::SetStepChance;
                c.value = p.chance[lane][step];
                engine.send(c);
                c.type = Command::SetStepCond;
                c.value = static_cast<float>(p.cond[lane][step]);
                engine.send(c);
                c.type = Command::SetStepStart;
                c.value = p.start[lane][step];
                engine.send(c);
                if (p.fx[lane][step].any()) engine.send(stepFxCommand(track, scene, bar, lane, step, p.fx[lane][step]));
            }
        }
    }
}

// One hit, as the drum grid sends one: its level and everything else it carries. A keyboard
// recording drums sends this, not the whole cell: eight pads at once on a busy eight-bar cell
// were sixteen thousand commands, the queue filled, and the song was stopped and sent again.
void Session::sendDrumHit(int track, int scene, int bar, int lane, int step) {
    if (track < 0 || track >= kNumTracks || scene < 0 || scene >= kMaxScenes || bar < 0 || bar >= kMaxBars || lane < 0 || lane >= kDrumLanes ||
        step < 0 || step >= kSteps)
        return;
    noteEdit();
    const DrumPattern& p = project.tracks[track].drums[scene][bar];
    Command c;
    c.track = track;
    c.scene = scene;
    c.bar = bar;
    c.a = lane;
    c.b = step;
    c.type = Command::SetStep;
    c.value = p.level[lane][step];
    engine.send(c);
    c.type = Command::SetStepNudge;
    c.value = p.nudge[lane][step];
    engine.send(c);
    c.type = Command::SetStepChance;
    c.value = p.chance[lane][step];
    engine.send(c);
    c.type = Command::SetStepCond;
    c.value = static_cast<float>(p.cond[lane][step]);
    engine.send(c);
    c.type = Command::SetStepStart;
    c.value = p.start[lane][step];
    engine.send(c);
    engine.send(stepFxCommand(track, scene, bar, lane, step, p.fx[lane][step]));
}

void Session::sendNotePattern(int track, int scene) {
    noteEdit();
    Command c;
    c.track = track;
    c.scene = scene;
    c.type = Command::ClearCell;
    engine.send(c);
    c.type = Command::SetCellBars;
    c.a = project.tracks[track].bars[scene];
    engine.send(c);
    c.type = Command::SetCellFill;
    c.a = project.tracks[track].fillOn(scene) ? 1 : 0;
    engine.send(c);
    for (int bar = 0; bar < kMaxBars; ++bar)
        if (!project.tracks[track].notes[scene][bar].empty()) sendNoteBar(track, scene, bar);
}

Session::Transposed Session::transposeCell(int track, int scene, int by) {
    if (track < 0 || track >= kNumTracks || scene < 0 || scene >= kMaxScenes || by == 0) return kNothingToMove;
    if (frozenLocked(track)) return kLocked;
    const TrackData& t = project.tracks[track];
    if (!isSynth(t.kind) || !t.notes.has(scene)) return kNothingToMove; // (asked of a scene with none: none is made)
    int lo = 1000, hi = -1000;
    for (int bar = 0; bar < kMaxBars; ++bar) {
        const NotePattern& p = t.notes[scene][bar];
        for (const NoteEvent& n : p.notes)
            if (n.velocity > 0.f) lo = n.pitch < lo ? n.pitch : lo, hi = n.pitch > hi ? n.pitch : hi;
        for (const ChordEvent& c : p.chords) {
            if (c.velocity <= 0.f) continue;
            int keys[kChordNotes];
            const int count = c.pitches(keys);
            for (int i = 0; i < count; ++i) lo = keys[i] < lo ? keys[i] : lo, hi = keys[i] > hi ? keys[i] : hi;
        }
    }
    if (hi < lo) return kNothingToMove;
    if (lo + by < kRollLowest || hi + by > kRollHighest) return kOutOfRange;
    TrackData& w = project.tracks[track];
    for (int bar = 0; bar < kMaxBars; ++bar) {
        NotePattern& p = w.notes[scene][bar];
        for (NoteEvent& n : p.notes)
            if (n.velocity > 0.f) n.pitch += by;
        for (ChordEvent& c : p.chords)
            if (c.velocity > 0.f) c.root += by, transposeChordName(c.name, by);
    }
    sendNotePattern(track, scene); // (and a step of undo)
    return kTransposed;
}

void Session::sendNoteBar(int track, int scene, int bar) {
    noteEdit();
    NoteEvent notes[kMaxNotes]; // chords written out as their notes
    project.tracks[track].notes[scene][bar].render(notes);
    Command c;
    c.type = Command::SetNote;
    c.track = track;
    c.scene = scene;
    c.bar = bar;
    for (int slot = 0; slot < kMaxNotes; ++slot) {
        c.a = slot;
        c.b = notes[slot].step;
        c.c = notes[slot].pitch;
        c.d = static_cast<int>(std::floor(notes[slot].length));
        c.extra = notes[slot].length - static_cast<float>(c.d);
        c.shift = notes[slot].nudge;
        c.value = notes[slot].velocity;
        c.play = notes[slot].play;
        c.e = (notes[slot].ratchet >= 2 ? notes[slot].ratchet : 0) + (notes[slot].glide ? 256 : 0) + ((notes[slot].throwTo & 3) << 9) + (notes[slot].glide >= 2 ? glideKind(notes[slot].glide) << 11 : 0);
        engine.send(c);
        if (notes[slot].velocity > 0.f && notes[slot].chance < 1.f) {
            Command chance; // (SetNote writes the slot whole, its chance back to 1)
            chance.type = Command::SetNoteChance;
            chance.track = track;
            chance.scene = scene;
            chance.bar = bar;
            chance.a = slot;
            chance.value = notes[slot].chance;
            engine.send(chance);
        }
        if (notes[slot].velocity > 0.f && notes[slot].cond != kCondOff) {
            Command cond; // (its condition back to 0, the same: a chord's keys carry their chord's)
            cond.type = Command::SetNoteCond;
            cond.track = track;
            cond.scene = scene;
            cond.bar = bar;
            cond.a = slot;
            cond.value = static_cast<float>(notes[slot].cond);
            engine.send(cond);
        }
    }
}

int Session::packIndex() const {
    for (std::size_t i = 0; i < packs.size(); ++i)
        if (packs[i].name == project.chordPack) return static_cast<int>(i);
    return 0;
}

void Session::choosePack(int index) {
    const int count = static_cast<int>(packs.size());
    index = ((index % count) + count) % count;
    std::snprintf(project.chordPack, sizeof project.chordPack, "%s", packs[static_cast<std::size_t>(index)].name.c_str());
}



void Session::setVolume(float volume) {
    volume = std::round((volume != volume ? volume_ : volume) * 20.f) / 20.f; // in twentieths
    volume_ = volume < 0.f ? 0.f : (volume > 1.f ? 1.f : volume);
    Command c;
    c.type = Command::SetVolume;
    c.value = volume_ * volume_; // squared: even steps to the ear
    engine.send(c);
    if (programFolder_.empty()) return;
    volumeOwed_ = volumeText() != volumeKept_; // (written once it has stood still: update)
    if (volumeOwed_) keepAfter_ = now_;
}

// ---- automation ---------------------------------------------------------------------------

void Session::setAutomation(int track, int scene, int lane, int index, float value) {
    if (track < 0 || track >= kNumTracks || scene < 0 || scene >= kMaxScenes || lane < 0 || lane >= kAutoLanes || index < 0 || index >= kAutoSteps || value != value) return;
    // (LEVEL and PAN stay live on a frozen track: the file plays through them, as through a MOD on them.)
    if (lane != kAutoLevelLane && lane != kAutoPanLane && frozenLocked(track)) { say("UNFREEZE FIRST"); return; }
    value = value < 0.f ? kAutoNone : (value > 1.f ? 1.f : value);
    if (value < 0.f && !project.tracks[track].automation.has(scene)) return; // nothing there to empty (and no piece made for it)
    float& now = project.tracks[track].automation[scene][lane][index];
    if (now == value) return;
    now = value;
    noteEdit(); // a step of undo
    Command c;
    c.type = Command::SetAutomation;
    c.track = track;
    c.scene = scene;
    c.a = lane;
    c.b = index;
    c.value = value;
    engine.send(c);
}

void Session::clearAutomation(int track, int scene, int lane) {
    if (track < 0 || track >= kNumTracks || scene < 0 || scene >= kMaxScenes || lane >= kAutoLanes) return;
    if (lane != kAutoLevelLane && lane != kAutoPanLane && frozenLocked(track)) { say("UNFREEZE FIRST"); return; }
    if (!project.tracks[track].automation.has(scene)) return; // nothing written in that scene
    bool any = false;
    for (int l = 0; l < kAutoLanes; ++l)
        if (lane < 0 || lane == l)
            for (float& v : project.tracks[track].automation[scene][l]) any = any || v >= 0.f, v = kAutoNone;
    if (!any) return;
    noteEdit();
    Command c;
    c.type = Command::ClearAutomation;
    c.track = track;
    c.scene = scene;
    c.a = lane < 0 ? -1 : lane;
    engine.send(c);
}

bool Session::hasAutomation(int track, int scene, int lane) const {
    if (track < 0 || track >= kNumTracks || scene < 0 || scene >= kMaxScenes || lane < 0 || lane >= kAutoLanes) return false;
    for (float v : project.tracks[track].automation[scene][lane])
        if (v >= 0.f) return true;
    return false;
}

float Session::automated(int track, int lane, float resting) const {
    const int scene = project.playScene, step = project.playStep;
    if (!project.playing || scene < 0 || step < 0 || track < 0 || track >= kNumTracks || lane < 0 || lane >= kAutoLanes) return resting;
    const TrackData& t = project.tracks[track];
    const float written = t.automation[scene][lane][project.cellBarPlaying(track) * kSteps + step]; // (the FILL's, where it plays)
    return written >= 0.f ? written : resting;
}

// A knob was moved. With WRITE on and the song playing, that is written into the pattern where the song is.
void Session::recordAutomation(int track, int lane, float value) {
    const int scene = project.playScene, step = project.playStep;
    if (!project.writing || !project.playing || scene < 0 || step < 0) return;
    setAutomation(track, scene, lane, project.cellBarPlaying(track) * kSteps + step, value); // (into the FILL, where it plays)
}

// ---- the scene's lanes (auto-reach) ---------------------------------------------------------

void Session::setSceneAutomation(int scene, int lane, int index, float value) {
    if (scene < 0 || scene >= kMaxScenes || lane < 0 || lane >= kSceneLanes || index < 0 || index >= kAutoSteps || value != value) return;
    value = value < 0.f ? kAutoNone : (value > 1.f ? 1.f : value);
    if (value < 0.f && !project.sceneAuto.has(scene)) return; // nothing there to empty (and no piece made for it)
    float& now = project.sceneAuto[scene][lane][index];
    if (now == value) return;
    now = value;
    noteEdit(); // a step of undo
    Command c;
    c.type = Command::SetSceneAutomation;
    c.scene = scene;
    c.a = lane;
    c.b = index;
    c.value = value;
    engine.send(c); // (lost to a full queue: the whole song is sent again, this with it)
}

void Session::clearSceneAutomation(int scene, int lane) {
    if (scene < 0 || scene >= kMaxScenes || lane >= kSceneLanes || !project.sceneAuto.has(scene)) return;
    bool any = false;
    for (int l = 0; l < kSceneLanes; ++l)
        if (lane < 0 || lane == l)
            for (float& v : project.sceneAuto[scene][l]) any = any || v >= 0.f, v = kAutoNone;
    if (!any) return;
    noteEdit();
    Command c;
    c.type = Command::ClearSceneAutomation;
    c.scene = scene;
    c.a = lane < 0 ? -1 : lane;
    engine.send(c);
}

bool Session::hasSceneAutomation(int scene, int lane) const {
    if (scene < 0 || scene >= kMaxScenes || lane < 0 || lane >= kSceneLanes || !project.sceneAuto.has(scene)) return false;
    for (float v : project.sceneAuto[scene][lane])
        if (v >= 0.f) return true;
    return false;
}

// By the scene's own bar and step: what the engine reads (never a cell's FILL).
float Session::sceneAutomated(int lane, float resting) const {
    const int scene = project.playScene, step = project.playStep, bar = project.playBar;
    if (!project.playing || scene < 0 || scene >= kMaxScenes || step < 0 || bar < 0 || bar >= kMaxBars || lane < 0 || lane >= kSceneLanes || !project.sceneAuto.has(scene)) return resting;
    const float written = project.sceneAuto[scene][lane][bar * kSteps + step];
    return written >= 0.f ? written : resting;
}

void Session::recordSceneAutomation(int lane, float value) {
    const int scene = project.playScene, step = project.playStep, bar = project.playBar;
    if (!project.writing || !project.playing || scene < 0 || step < 0 || bar < 0 || bar >= kMaxBars || lane < 0) return;
    setSceneAutomation(scene, lane, bar * kSteps + step, value);
}

void Session::sendSceneLanes() {
    const float* lanes[kMaxScenes] = {};
    for (int scene = 0; scene < kMaxScenes; ++scene)
        if (project.sceneAuto.has(scene)) lanes[scene] = &project.sceneAuto[scene][0][0];
    engine.setSceneLanes(lanes); // (lost to a full queue: the whole song is sent again, this with it)
}

// ---- the lane address (auto_lane.hpp) -------------------------------------------------------

void Session::setLaneStep(const AutoLane& lane, int scene, int index, float value) {
    if (!laneKnown(lane)) return;
    if (lane.ofScene()) setSceneAutomation(scene, lane.lane, index, value);
    else setAutomation(lane.owner, scene, lane.lane, index, value);
}

void Session::clearLane(const AutoLane& lane, int scene) {
    if (!laneKnown(lane)) return;
    if (lane.ofScene()) clearSceneAutomation(scene, lane.lane);
    else clearAutomation(lane.owner, scene, lane.lane);
}

float Session::laneNow(const AutoLane& lane, float resting) const {
    if (!laneKnown(lane)) return resting;
    return lane.ofScene() ? sceneAutomated(lane.lane, resting) : automated(lane.owner, lane.lane, resting);
}

int Session::lanePlaying(const AutoLane& lane) const {
    if (!project.playing || !laneKnown(lane) || project.playScene < 0 || project.playStep < 0) return -1;
    const int bar = lane.ofScene() ? project.playBar : project.cellBarPlaying(lane.owner);
    return bar < 0 || bar >= kMaxBars ? -1 : bar * kSteps + project.playStep;
}

void Session::recordLane(const AutoLane& lane, float value) {
    if (!laneKnown(lane)) return;
    if (lane.ofScene()) recordSceneAutomation(lane.lane, value);
    else recordAutomation(lane.owner, lane.lane, value);
}

// The mixer card's LEVEL or PAN turned (auto-reach): with WRITE on and the song playing, the turned one is written,
// on every press (at its end too, as a knob held on FX writes its setting), into the track's lane or the scene's.
void Session::recordMix(int track, bool level, int db, int pan) {
    if (!writing() || !project.playing || (track != kMasterTrack && (track < 0 || track >= kNumTracks))) return;
    db = db < kMixLeastDb ? kMixLeastDb : (db > kMixMostDb ? kMixMostDb : db);
    pan = pan < -kPanMost ? -kPanMost : (pan > kPanMost ? kPanMost : pan);
    const AutoLane lane = track == kMasterTrack ? sceneLane(level ? kSceneLevelLane : kScenePanLane) : trackLane(track, level ? kAutoLevelLane : kAutoPanLane);
    recordLane(lane, level ? mixLaneOfDb(static_cast<float>(db)) : panLaneOf(static_cast<float>(pan) / static_cast<float>(kPanMost)));
}

// B on the mixer card: LEVEL and PAN back to the usual, and their automation in the cell worked on (the master's:
// the scene's) cleared, as B on a knob on FX clears its own.
void Session::resetMix(int track) {
    if (track == kMasterTrack) {
        clearSceneAutomation(project.scene, kSceneLevelLane);
        clearSceneAutomation(project.scene, kScenePanLane);
    } else if (track >= 0 && track < kNumTracks) {
        clearAutomation(track, project.scene, kAutoLevelLane);
        clearAutomation(track, project.scene, kAutoPanLane);
    }
    setMix(track, 0, 0);
}

// ---- undo -----------------------------------------------------------------------------------

// The patterns, as the song file writes them. (The whole song's text: only
// the patterns are taken back out of it.)
std::string Session::patternsNow() const { return textNow(); }

namespace {
// Bytes mixed into an undo mark, eight at a time (a byte at a time, the two marks cost about 0.1 ms of
// every frame on the desk over some 50 KB, a dozen times that on the handheld: review 2026-11-23).
// Only ever compared with a mark made the same way, in memory: never kept anywhere.
void markMix(std::uint64_t& h, const void* data, std::size_t size) {
    const unsigned char* p = static_cast<const unsigned char*>(data);
    for (; size >= 8; p += 8, size -= 8) {
        std::uint64_t w;
        std::memcpy(&w, p, 8);
        h = (h ^ w) * 0x9e3779b97f4a7c15ull;
        h ^= h >> 31;
    }
    for (; size > 0; ++p, --size) h = (h ^ *p) * 0x100000001b3ull;
}
} // namespace

std::uint64_t Session::cellMark() const {
    const TrackData& t = project.current();
    std::uint64_t h = 0xcbf29ce484222325ull + static_cast<std::uint64_t>(project.track * 131 + project.scene);
    const auto mix = [&](const void* data, std::size_t size) { markMix(h, data, size); };
    if (t.kind == TrackKind::Drums) {
        for (int bar = 0; bar < kMaxBars; ++bar) {
            const DrumPattern& p = t.drums[project.scene][bar];
            mix(p.level, sizeof p.level);
            mix(p.nudge, sizeof p.nudge);
            mix(p.chance, sizeof p.chance);
            mix(p.cond, sizeof p.cond);
            mix(p.start, sizeof p.start);
            mix(p.fx, sizeof p.fx);
            mix(p.fromDice, sizeof p.fromDice);
            mix(p.diceSeed, sizeof p.diceSeed);
        }
    } else if (isSynth(t.kind)) {
        for (int bar = 0; bar < kMaxBars; ++bar) {
            const NotePattern& p = t.notes[project.scene][bar];
            for (const NoteEvent& n : p.notes)
                if (n.velocity > 0.f) mix(&n, sizeof n);
            for (const ChordEvent& c : p.chords)
                if (c.velocity > 0.f) mix(&c, sizeof c);
        }
    }
    if (t.kind == TrackKind::Drums || isSynth(t.kind)) mix(t.automation[project.scene], sizeof t.automation[project.scene]);
    return h;
}

// Everything undo covers besides the patterns (see soundMark_ in session.hpp), as one number.
std::uint64_t Session::soundMark() const {
    std::uint64_t h = 0xcbf29ce484222325ull;
    const auto mix = [&](const void* data, std::size_t size) { markMix(h, data, size); };
    for (int t = 0; t < kNumTracks; ++t) {
        const TrackData& track = project.tracks[t];
        if (track.kind == TrackKind::None) continue;
        mix(track.effects, sizeof track.effects);
        mix(track.send, sizeof track.send);
        mix(&track.glideFrom, sizeof track.glideFrom);
        mix(&track.noteFeel, sizeof track.noteFeel);
        mix(&track.noteDice, sizeof track.noteDice);
        mix(&track.divide, sizeof track.divide);
        mix(&track.frozen, sizeof track.frozen);
        mix(track.frozenFile.c_str(), track.frozenFile.size() + 1);
        mix(track.mods, sizeof track.mods);
        if (track.kind == TrackKind::Drums) mix(track.laneFeel, sizeof track.laneFeel), mix(track.laneSwing, sizeof track.laneSwing), mix(track.laneChoke, sizeof track.laneChoke), mix(track.laneEdit, sizeof track.laneEdit), mix(track.laneSynth, sizeof track.laneSynth), mix(track.laneLevel, sizeof track.laneLevel), mix(track.laneFit, sizeof track.laneFit), mix(track.laneOneSlice, sizeof track.laneOneSlice), mix(track.laneCuts, sizeof track.laneCuts);
        // A recording's name, to its end (what lies past it is whatever a longer name left there): a lane's
        // with its FIT, cut and voice above, and a sampler's or a CLOUD's (gesture audit G04).
        if (track.kind == TrackKind::Drums)
            for (const char* name : track.laneSample) mix(name, std::strlen(name) + 1);
        if (holdsRecording(track.kind)) mix(track.sample, std::strlen(track.sample) + 1);
        if (const SynthSpec* spec = specFor(track.kind)) {
            mix(&track.preset, sizeof track.preset);
            mix(spec->values(const_cast<TrackData&>(track)), sizeof(int) * static_cast<std::size_t>(settingCount(track.kind)));
            mix(track.macro, sizeof track.macro);
        }
        if (track.kind == TrackKind::Sampler) mix(track.sampler, sizeof track.sampler), mix(&track.samplerChop, sizeof track.samplerChop), mix(&track.samplerEdit, sizeof track.samplerEdit);
    }
    mix(project.masterEffects, sizeof project.masterEffects);
    mix(project.busEffects, sizeof project.busEffects);
    return h;
}

namespace {
// Two values the same as the song file writes them (" %.6g"). A step of undo is read back from
// text, and a value the text cannot hold (a third) reads back a hair off: compared as numbers, every
// undo found it changed, rounded it and told the engine (a synth's whole patch, the master, the buses).
bool sameAsText(float a, float b) {
    if (a == b) return true;
    char x[32], y[32];
    std::snprintf(x, sizeof x, "%.6g", a);
    std::snprintf(y, sizeof y, "%.6g", b);
    return std::strcmp(x, y) == 0;
}
bool knownEffect(int kind) { return kind >= 0 && kind < static_cast<int>(kEffectKinds); }
// A slot the same as the song file writes it: its kind, and the settings that kind has.
bool effectSameAsText(const EffectData& a, const EffectData& b) {
    if (a.kind != b.kind) return false;
    if (!knownEffect(a.kind)) return true;
    for (int i = 0; i < effectInfo(static_cast<EffectKind>(a.kind)).params; ++i)
        if (!sameAsText(a.param[i], b.param[i])) return false;
    return true;
}
} // namespace

// One slot as it was in a step of undo: another kind goes in (with its settings as they were), the
// same kind has only the settings that differ as the text writes them told (and changed: one the
// text only rounds keeps its own number). Nothing here touches automation: that is in the
// patterns, put back with them (so a TYPE change taken back has its old lanes again too).
void Session::restoreEffect(int track, int slot, const EffectData& then) {
    EffectData& now = effectData(track, slot);
    const EffectKind kind = knownEffect(then.kind) ? static_cast<EffectKind>(then.kind) : EffectKind::None;
    const bool other = now.kind != static_cast<int>(kind);
    if (other && !engine.setEffect(track, slot, kind)) return;
    Command c;
    c.type = Command::SetEffectParam;
    c.track = track;
    c.a = slot;
    for (int i = 0; i < kEffectParams; ++i) {
        const bool has = i < effectInfo(kind).params;
        if (!other && (!has || sameAsText(now.param[i], then.param[i]))) continue;
        now.param[i] = then.param[i];
        if (!has) continue;
        c.b = i;
        c.value = then.param[i];
        engine.send(c);
    }
    now.kind = static_cast<int>(kind);
}

void Session::putTrackSound(int track, const TrackSound& sound) {
    if (track < 0 || track >= kNumTracks || project.tracks[track].kind == TrackKind::None) return;
    TrackData& t = project.tracks[track];
    for (int slot = 0; slot < kTrackSlots; ++slot) {
        const EffectData& then = sound.effects[slot];
        if (effectSameAsText(t.effects[slot], then)) continue;
        // Another kind: in through setEffect (the fade; the slot's automation and any MOD aimed at it
        // go, as for any effect put in), then its settings where they are not its usual.
        if (t.effects[slot].kind != then.kind) setEffect(track, slot, knownEffect(then.kind) ? static_cast<EffectKind>(then.kind) : EffectKind::None);
        if (t.effects[slot].kind == then.kind) restoreEffect(track, slot, then);
    }
    for (int bus = 0; bus < kBuses; ++bus) {
        if (sameAsText(t.send[bus], sound.send[bus])) continue;
        t.send[bus] = sound.send[bus];
        Command c;
        c.type = Command::SetSend;
        c.track = track;
        c.a = bus;
        c.value = sound.send[bus];
        engine.send(c);
    }
    setGlideFrom(track, sound.glideFrom);
    // (After the slots: a MOD may be aimed at one. Only what differs is told: setMod sends the fields that changed.)
    for (int m = 0; m < kModsPerTrack; ++m)
        if (modText(t.mods[m], m) != modText(sound.mods[m], m)) setMod(track, m, sound.mods[m], false);
}

// The rest of a step of undo: what undo covers besides the patterns, put back where it differs as
// the song file writes it (sameAsText). A track whose text is the step's (same[t]) is as it was,
// and is not looked at.
void Session::restoreSounds(const StepRead& was, const bool same[kNumTracks]) {
    LoadAll all(*this); // (THE MEMORY GUARD: a recording put back that does not fit is NOT LOADED, its name kept)
    for (int t = 0; t < kNumTracks; ++t) {
        TrackData& now = project.tracks[t];
        if (same[t] || now.kind == TrackKind::None || now.kind != was.kind[t] || !was.read[t]) continue;
        const TrackData& then = was.track(t);
        for (int slot = 0; slot < kTrackSlots; ++slot)
            if (!effectSameAsText(now.effects[slot], then.effects[slot])) restoreEffect(t, slot, then.effects[slot]);
        for (int bus = 0; bus < kBuses; ++bus) {
            if (sameAsText(now.send[bus], then.send[bus])) continue;
            now.send[bus] = then.send[bus];
            Command c;
            c.type = Command::SetSend;
            c.track = t;
            c.a = bus;
            c.value = then.send[bus];
            engine.send(c);
        }
        if (now.glideFrom != then.glideFrom) setGlideFrom(t, then.glideFrom);
        if (now.noteFeel != then.noteFeel) setTrackFeel(t, then.noteFeel.time, then.noteFeel.level, then.noteFeel.lengths);
        if (now.noteDice != then.noteDice) setNoteDice(t, then.noteDice);
        if (now.divide != then.divide) setTrackDivide(t, then.divide);
        if (now.frozen != then.frozen || now.frozenFile != then.frozenFile) setFrozen(t, then.frozen, then.frozenFile);
        if (now.kind == TrackKind::Drums)
            for (int lane = 0; lane < kDrumLanes; ++lane)
                if (now.laneFeel[lane] != then.laneFeel[lane]) setLaneFeel(t, lane, then.laneFeel[lane].time, then.laneFeel[lane].level);
        if (now.kind == TrackKind::Drums)
            for (int lane = 0; lane < kDrumLanes; ++lane)
                if (now.laneSwing[lane] != then.laneSwing[lane]) setLaneSwing(t, lane, then.laneSwing[lane]);
        if (now.kind == TrackKind::Drums)
            for (int lane = 0; lane < kDrumLanes; ++lane)
                if (now.laneChoke[lane] != then.laneChoke[lane]) setLaneChoke(t, lane, then.laneChoke[lane]);
        if (now.kind == TrackKind::Drums)
            for (int lane = 0; lane < kDrumLanes; ++lane) {
                // The sound first, as a kit is put on (putKit): a voice, or a recording or the built-in drum
                // (which takes a voice off). Another sound puts START and END back to the whole, so the
                // step's EDIT goes in after it: the sound and its cut come back together. A recording
                // is read from its file again, as a pick reads it (one deleted since is missing, as in a
                // song opened); a step keeps only its name.
                if (then.laneSynth[lane].on()) {
                    if (now.laneSynth[lane] != then.laneSynth[lane]) setLaneSynth(t, lane, then.laneSynth[lane]);
                } else if (now.laneSynth[lane].on() || std::strcmp(now.laneSample[lane], then.laneSample[lane]) != 0) {
                    setLaneSample(t, lane, then.laneSample[lane]);
                }
                if (now.laneEdit[lane] != then.laneEdit[lane]) setLaneEdit(t, lane, then.laneEdit[lane]);
                if (!sameAsText(now.laneLevel[lane], then.laneLevel[lane])) setLaneLevel(t, lane, then.laneLevel[lane]);
                if (now.laneFit[lane] != then.laneFit[lane]) setLaneFit(t, lane, then.laneFit[lane]);
                if (now.laneOneSlice[lane] != then.laneOneSlice[lane]) setLaneOneSlice(t, lane, then.laneOneSlice[lane]);
                if (now.laneCuts[lane] != then.laneCuts[lane]) setLaneCuts(t, lane, then.laneCuts[lane]); // (the hits are the patterns', put back with them)
            }
        // (After the slots: the step's MODs fit the step's effects. Compared as the file writes them.)
        for (int m = 0; m < kModsPerTrack; ++m) {
            if (modText(now.mods[m], m) == modText(then.mods[m], m)) continue;
            now.mods[m] = then.mods[m];
            sendMod(t, m);
        }
        if (const SynthSpec* spec = specFor(now.kind)) {
            const int count = settingCount(now.kind);
            TrackData& thenData = const_cast<TrackData&>(then);
            bool macros = true;
            for (int m = 0; m < kSynthMacros; ++m) macros = macros && sameAsText(now.macro[m], then.macro[m]);
            if (now.preset != then.preset || std::memcmp(spec->values(now), spec->values(thenData), sizeof(int) * static_cast<std::size_t>(count)) != 0 || !macros) {
                now.preset = then.preset;
                std::memcpy(spec->values(now), spec->values(thenData), sizeof(int) * static_cast<std::size_t>(count));
                for (int m = 0; m < kSynthMacros; ++m)
                    if (!sameAsText(now.macro[m], then.macro[m])) now.macro[m] = then.macro[m];
                sendSynthPatch(t); // every setting and macro: the engine's sound is the step's, whatever preset it was on
            }
        }
        // A sampler's or a CLOUD's recording, read again from its file (gesture audit G04).
        if (holdsRecording(now.kind) && std::strcmp(now.sample, then.sample) != 0) setTrackSample(t, then.sample);
        if (now.kind == TrackKind::Sampler) {
            for (int id = 0; id < sampler::kSettings; ++id)
                if (now.sampler[id] != then.sampler[id]) setSamplerSetting(t, id, then.sampler[id]);
            if (now.samplerChop != then.samplerChop) setSamplerChop(t, then.samplerChop);
            if (now.samplerEdit != then.samplerEdit) setSamplerEdit(t, then.samplerEdit); // (after the recording: its cut with it)
        }
    }
    for (int slot = 0; slot < kMasterSlots; ++slot)
        if (!effectSameAsText(project.masterEffects[slot], was.head.masterEffects[slot])) restoreEffect(kMasterTrack, slot, was.head.masterEffects[slot]);
    for (int bus = 0; bus < kBuses; ++bus)
        if (!effectSameAsText(project.busEffects[bus], was.head.busEffects[bus])) restoreEffect(busTrack(bus), 0, was.head.busEffects[bus]);
}

// Called when a pattern has just changed. The first change after a still
// moment begins a step: what there was at that still moment goes on the pile.
void Session::noteEdit() {
    if (restoring_ || !undoReady_) return;
    if (!taking_) takeToUndo_ = false; // (an edit since the take: SEL + B would take back that one first)
    if (!editing_) {
        editing_ = true;
        undo_.push_back({settled_, -1});
        if (static_cast<int>(undo_.size()) > kUndoLevels) undo_.erase(undo_.begin());
        redo_.clear(); // a new change: there is no "forward" any more
    }
    editedAt_ = now_;
}

void Session::beginOwnUndoStep() {
    if (undoReady_ && (cellMark() != cellMark_ || soundMark() != soundMark_)) noteEdit();
    if (editing_ || !undoReady_) settled_ = patternsNow();
    editing_ = false;
    noteEdit();
}

void Session::beginHeldUndoStep() {
    if (undoReady_ && (cellMark() != cellMark_ || soundMark() != soundMark_)) noteEdit();
    if (editing_) settled_ = patternsNow(); // (what was being edited before it: its own step, ended here)
    editing_ = false;
    heldStep_ = true;
}

void Session::endHeldUndoStep() {
    if (!heldStep_) return;
    heldStep_ = false;
    if (editing_) endOwnUndoStep(); // (it wrote something: that is the step, and nothing after it joins)
}

void Session::endOwnUndoStep() {
    if (undoReady_) {
        settled_ = patternsNow(); // ...and nothing after it joins its step
        editing_ = false;
        cellMark_ = cellMark();
        soundMark_ = soundMark();
    }
}

// ---- next scene -----------------------------------------------------------------------------

// The scenes from `from` on are one place further down the song (by = 1) or back up it (-1).
// The engine's playing goes with them, and so does what was read from it this frame, a
// keyboard note that is still held and being recorded, and the scene copy's place (movedScene).
void Session::scenesMoved(int from, int by) {
    lastMove_ = {from, by};
    ++sceneMoves_;
    project.playScene = movedScene(project.playScene, from, by); // (-1 when nothing is playing: no scene, and it stays so)
    for (Recording& rec : recordingNote_)
        if (rec.on) rec.scene = movedScene(rec.scene, from, by);
    // The scene copy is a snapshot: only where it came from moves, and its brass mark and R1's "clear" with it
    // (G23 review, 2026-11-25: they stayed on the number, so after a NEXT SCENE before it they sat on the wrong
    // scene, and R1 on the real one pasted). Its scene fallen off the end, the copy goes: nothing could mark it.
    if (sceneClip_->has && sceneFallsOff(sceneClip_->scene, from, by)) sceneClip_->has = false;
    else if (sceneClip_->has) sceneClip_->scene = movedScene(sceneClip_->scene, from, by);
}

// The song itself: a copy of scene `from` put in after it (by = 1), or the scene before `from`
// taken out (by = -1) and the sixteenth, which is new then, as it is in `last` (a track that
// is another kind there, or with no `last`: with nothing in it).
void Session::moveScenesHere(int from, int by, const StepRead* last) {
    unfreezeAll("UNFROZEN"); // the scenes' order is in the files: moved, they are stale together
    // Each scene's pieces move with it (pointers: nothing copied); its length, repeats and steps too.
    const auto carry = [this](int to, int scene) {
        for (TrackData& t : project.tracks) {
            t.bars[to] = t.bars[scene];
            t.fill[to] = t.fill[scene];
            t.drums.take(to, scene);
            t.notes.take(to, scene);
            t.automation.take(to, scene);
        }
        project.sceneAuto.take(to, scene); // THE SCENE'S LANES go with it (auto-reach)
        project.repeats[to] = project.repeats[scene];
        project.steps[to] = project.steps[scene];
        project.sceneTempo[to] = project.sceneTempo[scene];
        project.sceneMeter[to] = project.sceneMeter[scene];
        std::memcpy(project.barTempo[to], project.barTempo[scene], sizeof project.barTempo[to]);
        std::memcpy(project.barMeter[to], project.barMeter[scene], sizeof project.barMeter[to]);
    };
    if (by > 0) {
        // Everything a scene holds, moved down one from the end (the last falls off); then `from` is
        // made what `from + 1` is now, a copy.
        for (int scene = kMaxScenes - 1; scene > from; --scene) carry(scene, scene - 1); // (the last's pieces freed as they are written over)
        for (TrackData& t : project.tracks) {
            t.bars[from] = t.bars[from + 1];
            t.fill[from] = t.fill[from + 1];
            if (t.drums.has(from + 1)) std::memcpy(t.drums[from], t.drums[from + 1], sizeof t.drums[from]);
            if (t.notes.has(from + 1)) std::memcpy(t.notes[from], t.notes[from + 1], sizeof t.notes[from]);
            if (t.automation.has(from + 1)) std::memcpy(t.automation[from], t.automation[from + 1], sizeof t.automation[from]);
        }
        if (project.sceneAuto.has(from + 1)) std::memcpy(project.sceneAuto[from], project.sceneAuto[from + 1], sizeof project.sceneAuto[from]); // (the copy's lanes)
        return;
    }
    const int end = kMaxScenes - 1;
    for (int scene = from - 1; scene < end; ++scene) carry(scene, scene + 1); // (the pieces of the one taken out freed as they are written over)
    for (int t = 0; t < kNumTracks; ++t) {
        TrackData& now = project.tracks[t];
        const bool has = last && last->kind[t] == now.kind && last->read[t]; // (a scene move reads the step whole)
        now.bars[end] = has ? last->track(t).bars[end] : 1;
        now.fill[end] = has ? last->track(t).fill[end] : kFillNone;
        if (!has) continue; // (nothing in it: no piece)
        const TrackData& then = last->track(t);
        if (then.drums.has(end)) std::memcpy(now.drums[end], then.drums[end], sizeof now.drums[end]);
        if (then.notes.has(end)) std::memcpy(now.notes[end], then.notes[end], sizeof now.notes[end]);
        if (then.automation.has(end)) std::memcpy(now.automation[end], then.automation[end], sizeof now.automation[end]);
    }
    if (last && last->head.sceneAuto.has(end)) std::memcpy(project.sceneAuto[end], last->head.sceneAuto[end], sizeof project.sceneAuto[end]);
    project.repeats[end] = last ? last->head.repeats[end] : 1;
    project.steps[end] = last ? last->head.steps[end] : 0;
    project.sceneTempo[end] = last ? last->head.sceneTempo[end] : 0.f;
    project.sceneMeter[end] = last ? last->head.sceneMeter[end] : kSteps;
    if (last) {
        std::memcpy(project.barTempo[end], last->head.barTempo[end], sizeof project.barTempo[end]);
        std::memcpy(project.barMeter[end], last->head.barMeter[end], sizeof project.barMeter[end]);
    } else {
        std::memset(project.barTempo[end], 0, sizeof project.barTempo[end]);
        std::memset(project.barMeter[end], 0, sizeof project.barMeter[end]);
    }
}

// ...and the engine, told in one command (Engine::moveScenes): which scene is which, the one
// scene that is new (the copy, or the sixteenth), how long the song is, and that the playing
// goes with a scene that moved. It is all there in one block of sound or none of it is, so a
// song that is playing never hears a scene half moved; and the audio thread copies nothing.
void Session::tellScenesMoved(int from, int by) {
    const int made = by > 0 ? from : kMaxScenes - 1;
    std::unique_ptr<SceneImage> scenes[kNumTracks];
    for (int t = 0; t < project.trackCount(); ++t) scenes[t] = sceneImage(t, made);
    const int count = project.sceneCount();
    const float* lanes = project.sceneAuto.has(made) ? &project.sceneAuto[made][0][0] : nullptr; // the made scene's own lanes (auto-reach)
    if (!engine.moveScenes(from, by, scenes, count, project.repeats[made], project.steps[made], lanes)) return; // lost: update() sees it and sends the whole song again
    Command madeTempo;
    madeTempo.type = Command::SetSceneTempo; // the made scene's own (the move command has no field to spare)
    madeTempo.scene = made;
    madeTempo.value = project.sceneTempo[made];
    engine.send(madeTempo);
    madeTempo.type = Command::SetSceneMeter;
    madeTempo.value = 0.f;
    madeTempo.a = project.meterOf(made);
    engine.send(madeTempo);
    for (int bar = 0; bar < kMaxBars; ++bar) { // the made scene's bars, as its tempo and meter
        madeTempo.type = Command::SetBarTempo;
        madeTempo.a = bar;
        madeTempo.value = project.barTempo[made][bar];
        engine.send(madeTempo);
        madeTempo.type = Command::SetBarMeter;
        madeTempo.value = 0.f;
        madeTempo.b = project.barMeter[made][bar];
        engine.send(madeTempo);
    }
    sentSceneCount_ = count;
    ++movesSent_;
    moves_.push_back({from, by});
}

// How many of moves_ (its last ones) the engine had not taken when it said `heard`.
std::size_t Session::movesUnheard(unsigned heard) const {
    const std::size_t unheard = (movesSent_ - heard) % Engine::kMovesHeardRound;
    return unheard < moves_.size() ? unheard : moves_.size();
}

// One consistent snapshot of where playing is, for every screen to draw from: the audio thread
// stores step/scene/repeat/bar separately as it advances, so read the step around the rest and
// try again while it moved under us (steps are milliseconds apart; this is nanoseconds). The step
// and how far into it come in one read (Engine::where), so they never disagree.
void Session::readPlayhead() {
    for (;;) {
        const int step = engine.where().step;
        project.playScene = playScene();
        project.playRepeat = engine.playRepeat();
        project.playPass = engine.playPass();
        project.playBar = engine.playBar();
        const Engine::Where again = engine.where();
        if (again.step == step) {
            project.playStep = step;
            where_ = again;
            break;
        }
    }
    // Where the song is in steps, running on across bars (the chord window's clock: chordKey). A COUNT IN's steps
    // count up to the song's 0; a bar left is counted to its end.
    if (project.playStep < 0) {
        songStepsKnown_ = false;
        if (where_.countLeft >= 0) songSteps_ = -static_cast<double>(where_.countLeft + 1) + where_.part;
        else chord_.on = false; // stopped: no chord runs on into the next playing
        return;
    }
    const float pos = static_cast<float>(project.playStep) + where_.part;
    const bool sameBar = songStepsKnown_ && project.playScene == songStepsScene_ && project.playBar == songStepsBar_ &&
                         project.playRepeat == songStepsRepeat_ && project.playPass == songStepsPass_ && pos >= songStepsPos_;
    if (!songStepsKnown_) songSteps_ = pos; // (after a COUNT IN's steps, which ended at 0)
    else if (sameBar) songSteps_ += pos - songStepsPos_;
    else songSteps_ += (songStepsBarLen_ - songStepsPos_ > 0.f ? songStepsBarLen_ - songStepsPos_ : 0.f) + pos;
    songStepsKnown_ = true;
    songStepsScene_ = project.playScene, songStepsBar_ = project.playBar, songStepsRepeat_ = project.playRepeat, songStepsPass_ = project.playPass;
    songStepsPos_ = pos;
    songStepsBarLen_ = project.playScene >= 0 ? static_cast<float>(project.barSteps(project.playScene, project.playBar)) : 16.f;
}

int Session::playScene() const {
    unsigned heard = 0;
    int scene = engine.playScene(&heard); // the scene and the count in one read: never one from before a move and the other from after
    for (std::size_t i = moves_.size() - movesUnheard(heard); i < moves_.size(); ++i) scene = movedScene(scene, moves_[i].from, moves_[i].by);
    return scene;
}

int Session::nextScene(int scene) {
    const int from = scene, to = from + 1;
    if (from < 0 || to >= kMaxScenes || project.sceneCount() >= kMaxScenes) return -1; // no room: the last scene would fall off the end
    // A step of undo of its own. Whatever was being edited just before is a step already; it ends here.
    if (undoReady_ && cellMark() != cellMark_) noteEdit(); // a hit placed this very frame: its own step, not part of this one (on the cell worked on until now)
    if (editing_ || !undoReady_) settled_ = patternsNow(); // (not ready: before the first frame of a song just opened)
    editing_ = false;
    undo_.push_back({settled_, from});
    if (static_cast<int>(undo_.size()) > kUndoLevels) undo_.erase(undo_.begin());
    redo_.clear();

    moveScenesHere(from, 1, nullptr);
    project.scene = to; // the same track and bar: the cell there is as long as the one left...
    if (!project.current().barThere(to, project.bar)) project.bar = 0; // ...where it is the one left (another, from SONG: a bar it has, or its FILL)
    tellScenesMoved(from, 1);
    scenesMoved(from, 1);

    settled_ = patternsNow();
    cellMark_ = cellMark();
    soundMark_ = soundMark();
    return to;
}

// Are the patterns here the ones in `was`, as a song file would hold them? (`was` with the patterns
// that are here now, written as songText writes it, against `was` written so: its own lines with the
// repeats and lengths here, then each track: patternsSameAsText. `was` is read whole.)
bool Session::patternsAre(const StepRead& was) const {
    ProjectHead here = was.head;
    std::memcpy(here.repeats, project.repeats, sizeof here.repeats);
    std::memcpy(here.steps, project.steps, sizeof here.steps);
    if (songHeadText(here) != songHeadText(was.head)) return false;
    if (sceneLanesText(project) != sceneLanesText(was.head)) return false; // (THE SCENE'S LANES here, not `was`'s own: auto-reach)
    for (int t = 0; t < was.count; ++t)
        if (!was.read[t] || !patternsSameAsText(project.tracks[t], was.track(t))) return false;
    return true;
}

// Are the patterns of `now` those of `then` (a track read from a song's text), as the song file writes them?
// That is: is `then` with the patterns of `now` written as `then` is? Of one kind, only the patterns'
// own lines can differ (patternText: no 1 MB copy, no whole track written twice).
bool Session::patternsSameAsText(const TrackData& now, const TrackData& then) {
    if (now.kind == then.kind) return patternText(now) == patternText(then);
    std::unique_ptr<TrackData> here(new TrackData(then)); // `then`, with the patterns of `now`
    std::memcpy(here->bars, now.bars, sizeof here->bars);
    std::memcpy(here->fill, now.fill, sizeof here->fill);
    here->drums = now.drums;
    here->notes = now.notes;
    here->automation = now.automation;
    return trackText(*here) == trackText(then);
}

int Session::undoSteps() const { return static_cast<int>(undo_.size()); }


// A step of undo read back into `was`. A track whose text in the step is its text now (most are:
// an edit is to one track) is not read: `was` has only its kind, and `same` says so. The rest is
// read where it lies, a part at a time (SongReader: as parseSong reads it whole), into tracks made
// once and kept: no Project is built. (Read whole, a 2.5 MB song's step took 80 ms on the desk to
// give back one track; built as a Project, a 32 KB song's undo and redo took 200 ms on the handheld.)
// A scene move reads it whole: it takes the sixteenth scene from it.
bool Session::readStep(const std::string& text, StepRead& was, bool same[kNumTracks], bool whole) {
    for (int t = 0; t < kNumTracks; ++t) {
        same[t] = false;
        was.read[t] = false;
        was.kind[t] = TrackKind::None;
    }
    was.count = 0;
    const auto room = [&](int t) -> TrackData& {
        if (!was.tracks[t]) was.tracks[t].reset(new TrackData);
        return *was.tracks[t];
    };
    if (!cutSongAt(text, stepStarts_) || stepStarts_.empty()) {
        // Text that will not cut (no step of undo is such: songText's always cuts), or a song with
        // no track: read whole, as a song is.
        std::unique_ptr<Project> all(new Project);
        if (!parseSong(text, *all)) return false;
        was.head = *all;
        was.count = all->trackCount();
        for (int t = 0; t < was.count; ++t) {
            room(t) = all->tracks[t];
            was.kind[t] = all->tracks[t].kind;
            was.read[t] = true;
        }
        return true;
    }
    TrackData* slots[kNumTracks];
    for (int t = 0; t < kNumTracks; ++t) slots[t] = nullptr;
    SongReader reader(text, was.head, slots);
    reader.readHead(stepStarts_[0]);
    was.count = static_cast<int>(stepStarts_.size());
    int bars[kMaxScenes];
    for (int& b : bars) b = 1;
    for (int t = 0; t < was.count; ++t) {
        const std::size_t from = stepStarts_[t], to = t + 1 < was.count ? stepStarts_[t + 1] : text.size();
        const std::string& now = textNow_.track(t);
        const TrackData* read = &project.tracks[t];
        if (!whole && !readUndoWhole_ && now.size() == to - from && text.compare(from, to - from, now) == 0) {
            same[t] = true; // (not read: its kind is left None, and nothing looks at it)
        } else {
            slots[t] = &room(t);
            reader.readTrack(t, from, to);
            was.kind[t] = slots[t]->kind;
            was.read[t] = true;
            read = slots[t];
        }
        // Each scene's length, as the whole read would find it (a track the same as now has its
        // bars as its text writes them, and as parseSong reads them back: 1, 2, 4 or 8).
        for (int s = 0; s < kMaxScenes; ++s) {
            const int b = read->bars[s], asRead = b < 2 ? 1 : (b < 4 ? 2 : (b < 8 ? 4 : 8));
            if (asRead > bars[s]) bars[s] = asRead;
        }
    }
    reader.finish(bars);
    return true;
}

// FROZEN: the step's track text against the track's now, but for its live controls (the `mix`
// line, `muted`): same, the step moves nothing the file holds, and the track stays frozen.
bool Session::frozenSameButLive(int track, int tracks, const std::string& text) const {
    if (track < 0 || track >= tracks || track >= static_cast<int>(stepStarts_.size())) return false;
    const std::size_t from = stepStarts_[track];
    const std::size_t to = track + 1 < tracks ? stepStarts_[track + 1] : text.size();
    if (from > to || to > text.size()) return false;
    const auto sounding = [](const std::string& lines) {
        std::string kept;
        std::size_t at = 0;
        while (at < lines.size()) {
            const std::size_t end = lines.find('\n', at);
            const std::string line = lines.substr(at, end == std::string::npos ? end : end - at);
            if (line != "muted" && line.compare(0, 4, "mix ") != 0) {
                kept += line;
                kept += '\n';
            }
            if (end == std::string::npos) break;
            at = end + 1;
        }
        return kept;
    };
    return sounding(text.substr(from, to - from)) == sounding(textNow_.track(track));
}

void Session::restorePatterns(const std::string& text, int movedFrom, int movedBy) {
    StepRead& was = step_;
    bool same[kNumTracks];
    if (!readStep(text, was, same, movedBy != 0)) return;
    restoring_ = true;
    // FROZEN: a frozen track the step changes plays live from here (its file is of another text),
    // BEFORE anything is put back: the engine hears the restored song whole, not dropped frozen.
    // Only its live controls moved (the mixer's level and pan, a mute: heard on a frozen track):
    // it stays frozen. (A step whose frozen flag is itself the change is put back by setFrozen, below.)
    bool unfroze = false;
    for (int t = 0; t < kNumTracks; ++t) {
        TrackData& now = project.tracks[t];
        if (!now.frozen || same[t] || now.kind == TrackKind::None || now.kind != was.kind[t] || !was.read[t]) continue;
        if (frozenSameButLive(t, was.count, text)) continue;
        engine.setTrackFrozen(t, nullptr);
        now.frozen = false; // its file kept, for the redo that freezes it again
        unfroze = true;
    }
    if (unfroze) say("UNFROZEN");
    if (movedBy != 0) {
        // A "next scene" taken back or put back: the scenes move, here and in the engine, and
        // that is all of it. (Below, each track is then found to be as it was, and left alone.)
        moveScenesHere(movedFrom, movedBy, &was);
        tellScenesMoved(movedFrom, movedBy);
    }
    // ...and that is told by the patterns as text, not by the numbers: a value of automation
    // read back from text is not the number it was written from to the last bit, and a track
    // found different for that alone would have its every pattern sent, a megabyte for the
    // audio thread to copy. (The patterns alone: a knob turned since is in the song's text too.)
    const bool asItWas = movedBy != 0 && patternsAre(was);
    // The mixer: the master's level and pan (the song's own lines are always read), and each track's
    // whose text was read. A track whose text is the step's has them as they were already.
    const auto mixBack = [this](int track, int db, int pan) {
        if (db == mixDb(track) && pan == mixPan(track)) return;
        (track == kMasterTrack ? project.masterDb : project.tracks[track].mixDb) = db;
        (track == kMasterTrack ? project.masterPan : project.tracks[track].mixPan) = pan;
        sendMix(track);
    };
    mixBack(kMasterTrack, was.head.masterDb, was.head.masterPan);
    project.songEnd = was.head.songEnd; // (the song's own lines are always read; the engine is told by update's syncSong)
    if (project.scaleKey != was.head.scaleKey || project.scaleKind != was.head.scaleKind) {
        project.scaleKey = was.head.scaleKey, project.scaleKind = was.head.scaleKind;
        sendScale(); // (the melody dice's keys)
    }
    for (int t = 0; t < kNumTracks; ++t)
        if (!same[t] && project.tracks[t].kind != TrackKind::None && project.tracks[t].kind == was.kind[t] && was.read[t]) mixBack(t, was.track(t).mixDb, was.track(t).mixPan);
    for (int t = 0; t < kNumTracks && !asItWas; ++t) {
        TrackData& now = project.tracks[t];
        if (now.kind == TrackKind::None || now.kind != was.kind[t]) continue; // a track added since stays as it is
        if (same[t] || !was.read[t]) continue; // its text is the step's: as it was (and not read)
        const TrackData& then = was.track(t);
        // A track that is the same then as now is left alone. Most are: an edit is
        // to one track, and sending a track's every pattern again is the costly part.
        if (std::memcmp(now.bars, then.bars, sizeof now.bars) == 0 && std::memcmp(now.fill, then.fill, sizeof now.fill) == 0 && now.samePatternsAs(then)) continue;
        // Numbers that differ only as the text rounds them (a keyboard's 90/127, a setting
        // written with WRITE on) are the same patterns: the track is as it was, and is left
        // alone, unrounded. Compared as above, every such track was sent whole on an undo
        // of one hit on another, and its values rounded.
        if (patternsSameAsText(now, then)) continue;
        std::memcpy(now.bars, then.bars, sizeof now.bars);
        std::memcpy(now.fill, then.fill, sizeof now.fill);
        now.drums = then.drums;
        now.notes = then.notes;
        now.automation = then.automation;
        sendTrackImage(t);
    }
    Command c;
    c.type = Command::SetSceneRepeats;
    for (int scene = 0; scene < kMaxScenes && !asItWas; ++scene) {
        project.repeats[scene] = was.head.repeats[scene];
        c.scene = scene;
        c.a = project.repeats[scene];
        engine.send(c);
    }
    c.type = Command::SetSceneSteps;
    for (int scene = 0; scene < kMaxScenes && !asItWas; ++scene) {
        project.steps[scene] = was.head.steps[scene];
        c.scene = scene;
        c.a = project.steps[scene];
        engine.send(c);
    }
    c.type = Command::SetSceneTempo;
    for (int scene = 0; scene < kMaxScenes && !asItWas; ++scene) {
        project.sceneTempo[scene] = was.head.sceneTempo[scene];
        c.scene = scene;
        c.value = project.sceneTempo[scene];
        engine.send(c);
    }
    c.type = Command::SetSceneMeter;
    for (int scene = 0; scene < kMaxScenes && !asItWas; ++scene) {
        project.sceneMeter[scene] = was.head.sceneMeter[scene];
        c.scene = scene;
        c.a = project.sceneMeter[scene];
        engine.send(c);
    }
    for (int scene = 0; scene < kMaxScenes && !asItWas; ++scene) // a bar's own, where it was not already that
        for (int bar = 0; bar < kMaxBars; ++bar) {
            if (project.barTempo[scene][bar] != was.head.barTempo[scene][bar]) {
                project.barTempo[scene][bar] = was.head.barTempo[scene][bar];
                c.type = Command::SetBarTempo;
                c.scene = scene;
                c.a = bar;
                c.value = project.barTempo[scene][bar];
                engine.send(c);
            }
            if (project.barMeter[scene][bar] != was.head.barMeter[scene][bar]) {
                project.barMeter[scene][bar] = was.head.barMeter[scene][bar];
                c.type = Command::SetBarMeter;
                c.scene = scene;
                c.a = bar;
                c.value = 0.f;
                c.b = project.barMeter[scene][bar];
                engine.send(c);
            }
        }
    // THE SCENE'S LANES (auto-reach): read with the song's own lines, and put back where they differ as the song file
    // writes them (a value read back from text is not the number to the bit: as the tracks' patterns), all at once.
    if (!asItWas && sceneLanesText(project) != sceneLanesText(was.head)) {
        project.sceneAuto = was.head.sceneAuto;
        sendSceneLanes();
    }
    restoreSounds(was, same); // effects, sends, sounds, GLIDE FROM, the master and the buses
    if (!project.current().barThere(project.scene, project.bar)) project.bar = 0;
    syncSong();
    restoring_ = false;
    settled_ = text;
    editing_ = false;
    cellMark_ = cellMark();
    soundMark_ = soundMark(); // what was put back is not an edit
}

bool Session::undo() {
    if (undo_.empty()) return false;
    takeToUndo_ = false;
    const UndoStep back = undo_.back();
    undo_.pop_back();
    hitsSense_ = 0; // an AT HITS still being found is called off: what is put back stands when the hits land
    redo_.push_back({patternsNow(), back.nextScene, back.tempo > 0.f ? project.tempo : 0.f}); // as things are, to come forward to again
    if (back.nextScene < 0) {
        restorePatterns(back.text);
        if (back.tempo > 0.f) setTempo(back.tempo); // (THE TEMPO FROM THIS LOOP: the tempo it stood at)
        return true;
    }
    // A "next scene" taken back: the scene goes, the playing leaves it for the one it was
    // copied from (the two are the same), and the player goes too.
    const int from = back.nextScene, bar = project.bar;
    restorePatterns(back.text, from + 1, -1);
    scenesMoved(from + 1, -1);
    project.bar = bar; // (the bar shown on the copy, its FILL too, if the scene stood on has it: standOn)
    standOn(from);
    return true;
}

bool Session::redo() {
    if (redo_.empty()) return false;
    const UndoStep forward = redo_.back();
    redo_.pop_back();
    hitsSense_ = 0; // (as undo)
    undo_.push_back({patternsNow(), forward.nextScene, forward.tempo > 0.f ? project.tempo : 0.f});
    if (forward.nextScene < 0) {
        restorePatterns(forward.text);
        if (forward.tempo > 0.f) setTempo(forward.tempo);
        return true;
    }
    // A "next scene" put back.
    const int from = forward.nextScene; // (the bar shown, a FILL too, is kept: the scene stood on has it, a copy of this one)
    restorePatterns(forward.text, from, 1);
    scenesMoved(from, 1);
    standOn(from + 1);
    return true;
}

// Put the player on a scene, on a bar its cell has.
void Session::standOn(int scene) {
    project.scene = scene;
    if (!project.current().barThere(scene, project.bar)) project.bar = 0; // (a FILL is a bar to stand on: barThere)
    cellMark_ = cellMark(); // going there is not an edit
}

// ---- mute, solo, names ---------------------------------------------------------------------

bool Session::heard(int track) const {
    if (track < 0 || track >= kNumTracks) return false;
    bool anySolo = false;
    for (const TrackData& t : project.tracks) anySolo = anySolo || (t.kind != TrackKind::None && t.solo);
    return anySolo ? project.tracks[track].solo : !project.tracks[track].muted;
}

void Session::sendMutes(bool wait) {
    Command c;
    c.type = Command::SetTrackHeard;
    c.b = wait ? 1 : 0;
    for (int t = 0; t < kNumTracks; ++t) {
        // (The asking's number rides on the LAST track's command: the engine gives it back once nothing
        // waits, and before the last it has not heard the whole asking.)
        c.c = t == kNumTracks - 1 ? mutesAsked_ : 0;
        c.track = t;
        c.a = heard(t) ? 1 : 0;
        engine.send(c);
    }
}

// A mute or a solo pressed. QUEUED MUTES: with MUTES at NEXT BAR and the song playing, the engine sets
// the gates on the next bar line; the project says what was asked at once (the mark, the song file).
void Session::pressedMute(int track, bool solo, bool on) {
    if (track < 0 || track >= kNumTracks || project.tracks[track].kind == TrackKind::None) return;
    bool before[kNumTracks], changes = false;
    for (int t = 0; t < kNumTracks; ++t) before[t] = heard(t);
    (solo ? project.tracks[track].solo : project.tracks[track].muted) = on;
    for (int t = 0; t < kNumTracks; ++t) changes = changes || heard(t) != before[t];
    const bool wait = mutes_ == kMutesNextBar && project.playing && (changes || mutesWaiting_);
    if (wait) {
        // (A press while another waits: what sounds now is still what sounded before the first.)
        if (!mutesWaiting_) std::memcpy(heardBefore_, before, sizeof heardBefore_), std::memset(muteMark_, 0, sizeof muteMark_);
        mutesWaiting_ = true;
        muteMark_[track] = solo ? 'S' : 'M';
        mutesAsked_ = mutesAsked_ >= 1000000 ? 1 : mutesAsked_ + 1;
    }
    sendMutes(wait);
}

void Session::setMuted(int track, bool muted) { pressedMute(track, false, muted); }

void Session::setSolo(int track, bool solo) { pressedMute(track, true, solo); }

void Session::setMutes(int mode) {
    mode = mode < 0 ? 0 : (mode >= kMutesModes ? kMutesModes - 1 : mode);
    if (mode == mutes_) return;
    mutes_ = mode;
    if (mode == kMutesAtOnce && mutesWaiting_) sendMutes(); // what waited lands now
    keepSettings();
}

// ---- the mixer -----------------------------------------------------------------------

void Session::setMix(int track, int db, int pan) {
    const bool master = track == kMasterTrack;
    if (!master && (track < 0 || track >= kNumTracks || project.tracks[track].kind == TrackKind::None)) return;
    db = db < kMixLeastDb ? kMixLeastDb : (db > kMixMostDb ? kMixMostDb : db);
    pan = pan < -kPanMost ? -kPanMost : (pan > kPanMost ? kPanMost : pan);
    int& nowDb = master ? project.masterDb : project.tracks[track].mixDb;
    int& nowPan = master ? project.masterPan : project.tracks[track].mixPan;
    if (db == nowDb && pan == nowPan) return;
    nowDb = db;
    nowPan = pan;
    noteEdit(); // a step of undo, as an edit to a pattern is
    sendMix(track);
}

void Session::sendMix(int track) {
    if (track != kMasterTrack && (track < 0 || track >= kNumTracks)) return;
    Command c;
    c.type = Command::SetTrackLevel;
    c.track = track;
    c.value = mixGain(mixDb(track), track == kMasterTrack);
    engine.send(c); // (lost to a full queue: the whole song is sent again, this with it)
    c.type = Command::SetTrackPan;
    c.value = panAmount(mixPan(track));
    engine.send(c);
}

void Session::setTrackName(int track, const std::string& name) {
    if (track < 0 || track >= kNumTracks || project.tracks[track].kind == TrackKind::None) return;
    std::string safe = presetNameFrom(name).substr(0, sizeof project.tracks[track].name - 1);
    while (!safe.empty() && safe.back() == ' ') safe.pop_back(); // the cut may have landed after a space
    std::snprintf(project.tracks[track].name, sizeof project.tracks[track].name, "%s", safe.c_str());
}


// ---- effects ------------------------------------------------------------------------

void Session::setEffect(int track, int slot, EffectKind kind) {
    if (slot < 0 || slot >= slotsOf(track)) return;
    if (track >= 0 && frozenLocked(track)) { say("UNFREEZE FIRST"); return; } // the buses' and the master's stay live
    if (static_cast<int>(kind) < 0 || static_cast<int>(kind) >= kEffectKinds) kind = EffectKind::None;
    const int bus = busOfTrack(track);
    if (bus >= 0 && kind != EffectKind::None && effectBus(kind) != bus) return; // ECHO holds a delay, SPACE a reverb
    if (!engine.setEffect(track, slot, kind)) return;
    // Another family (or nothing): the types the slot remembered were of the one that went.
    const EffectKind was = static_cast<EffectKind>(effectData(track, slot).kind);
    if (std::strcmp(effectFamily(kind), effectFamily(was)) != 0) forgetTypes(track, slot); // (EMPTY is a family of its own, "NONE")
    // Another effect in the slot: automation written for the old one's settings means nothing now.
    if (track >= 0)
        for (int scene = 0; scene < kMaxScenes; ++scene)
            for (int p = 0; p < 4; ++p) clearAutomation(track, scene, autoLaneOfEffect(slot, p));
    else // (the master's and a bus's: their scene lanes, auto-reach; a scene with none is passed at once)
        for (int scene = 0; scene < kMaxScenes; ++scene)
            for (int p = 0; p < 4 && project.sceneAuto.has(scene); ++p)
                if (sceneLaneOfEffect(track, slot, p) >= 0) clearSceneAutomation(scene, sceneLaneOfEffect(track, slot, p));
    EffectData& data = effectData(track, slot);
    data.kind = static_cast<int>(kind);
    for (int i = 0; i < kEffectParams; ++i) data.param[i] = effectDefault(kind, i, bus >= 0); // on a bus, LEVEL at full
    // ...and so does a MOD aimed at one of them: it goes OFF. (Another TYPE of the same family
    // carries it to the setting of the same name: changeEffectType, which sets it again after this.)
    if (track >= 0)
        for (int m = 0; m < kModsPerTrack; ++m)
            if (modTargetSlot(project.tracks[track].mods[m].target) == slot) setMod(track, m, ModSettings());
}

const ModSettings& Session::modData(int track, int mod) const {
    static const ModSettings none;
    return track >= 0 && track < kNumTracks && mod >= 0 && mod < kModsPerTrack ? project.tracks[track].mods[mod] : none;
}

float Session::modDepthShown(int track, int mod) const {
    const float own = modData(track, mod).depth;
    if (track < 0 || track >= kNumTracks || mod < 0 || mod >= kModsPerTrack) return own;
    const float rests = modDepthToLane(own), lane = automated(track, modDepthLane(mod), rests);
    return lane == rests ? own : modDepthFromLane(lane);
}

bool Session::setMod(int track, int mod, const ModSettings& settings, bool record) {
    if (track < 0 || track >= kNumTracks || mod < 0 || mod >= kModsPerTrack || project.tracks[track].kind == TrackKind::None) return false;
    const ModSettings held = modHeldFor(project.tracks[track], settings);
    // FROZEN: a MOD on the track's level or pan stays live (heard); any other is in its file (locked).
    if (frozenLocked(track) && (!modTargetIsMix(project.tracks[track].mods[mod].target) || !modTargetIsMix(held.target))) {
        say("UNFREEZE FIRST");
        return false;
    }
    const bool taken = held.kind != kModOff || settings.kind == kModOff; // (asked for OFF and OFF: taken)
    ModSettings& now = project.tracks[track].mods[mod];
    if (std::memcmp(&now, &held, sizeof now) == 0) return taken;
    const ModSettings was = now;
    now = held;
    if (was.kind == kModOff || held.kind == kModOff) {
        sendMod(track, mod); // (lost to a full queue: the whole song is sent again, this with it)
        return taken;
    }
    // Its DEPTH turned: with WRITE on and the song playing, written into its DEPTH lane where the song
    // is (batch 7), as a macro's or a send's turn is. (Made or deleted is not a turn of DEPTH.)
    if (record && held.depth != was.depth) recordAutomation(track, modDepthLane(mod), modDepthToLane(held.depth));
    // One on, still on (a knob's MOD turned while X is held, every frame): only what changed, so a
    // turn is one or two commands, not twenty-six. The engine's MOD is the project's before this.
    Command c;
    c.track = track;
    c.a = mod;
    for (int field = 0; field < kModFields; ++field) {
        if (modGet(was, field) == modGet(held, field)) continue;
        c.type = Command::SetMod;
        c.b = field;
        c.value = modGet(held, field);
        engine.send(c);
    }
    for (int step = 0; step < kModSteps; ++step) {
        if (was.steps[step] == held.steps[step]) continue;
        c.type = Command::SetModStep;
        c.b = step;
        c.value = held.steps[step];
        engine.send(c);
    }
    return taken;
}

void Session::hearMods(int track, unsigned mask, const void* owner) {
    if (project.playing) {
        modsHeard_ = ModsHeard(); // the song's MODs run (and Stop lets the engine's audition go): asked again after it
        return;
    }
    if (track < 0 || track >= kNumTracks) mask = 0;
    mask &= 3u;
    if (mask == 0) {
        letGoOfMods();
        return;
    }
    if (track == modsHeard_.track && mask == modsHeard_.mask) {
        modsHeard_.owner = owner;
        return;
    }
    Command c;
    c.type = Command::ModAudition;
    c.track = track;
    c.a = static_cast<int>(mask);
    if (!engine.send(c)) return; // (lost: asked again next frame)
    modsHeard_.track = track;
    modsHeard_.mask = mask;
    modsHeard_.owner = owner;
}

void Session::letGoOfMods() {
    if (modsHeard_.track < 0) return;
    Command c;
    c.type = Command::ModAudition;
    c.track = modsHeard_.track;
    c.a = 0;
    if (engine.send(c)) modsHeard_ = ModsHeard(); // (lost: let go again next frame)
}

void Session::keepModsHeard(bool xHeld, const void* screen) {
    if (modsHeard_.track >= 0 && (!xHeld || screen != modsHeard_.owner || project.track != modsHeard_.track || project.playing)) {
        if (project.playing) modsHeard_ = ModsHeard(); // (Play: the engine runs the song's; Stop lets go)
        else letGoOfMods();
    }
}

void Session::sendMod(int track, int mod) {
    const ModSettings& m = project.tracks[track].mods[mod];
    if (m.kind != kModOff) {
        engine.setMod(track, mod, m);
        return;
    }
    Command c; // OFF: the one field says it
    c.type = Command::SetMod;
    c.track = track;
    c.a = mod;
    c.b = kModFieldKind;
    c.value = static_cast<float>(kModOff);
    engine.send(c);
}

int Session::memorySlot(int track, int slot) {
    if (slot < 0 || slot >= slotsOf(track)) return -1;
    if (track >= 0) return track * kTrackSlots + slot;
    if (track == kMasterTrack) return kNumTracks * kTrackSlots + slot;
    return kNumTracks * kTrackSlots + kMasterSlots + busOfTrack(track);
}

void Session::rememberType(int track, int slot, const EffectData& settings) {
    const int at = memorySlot(track, slot), kind = settings.kind;
    if (at < 0 || kind <= static_cast<int>(EffectKind::None) || kind >= kEffectKinds) return;
    typeMemory_[at].has[kind] = true;
    for (int i = 0; i < kEffectParams; ++i) typeMemory_[at].param[kind][i] = settings.param[i];
}

bool Session::rememberedType(int track, int slot, EffectKind kind, float out[kEffectParams]) const {
    const int at = memorySlot(track, slot), k = static_cast<int>(kind);
    if (at < 0 || k <= static_cast<int>(EffectKind::None) || k >= kEffectKinds || !typeMemory_[at].has[k]) return false;
    for (int i = 0; i < kEffectParams; ++i) out[i] = typeMemory_[at].param[k][i];
    return true;
}

void Session::forgetTypes(int track, int slot) {
    const int at = memorySlot(track, slot);
    if (at >= 0) typeMemory_[at] = TypeMemory();
}

void Session::setEffectParam(int track, int slot, int index, float value) {
    if (slot < 0 || slot >= slotsOf(track)) return;
    if (track >= 0 && frozenLocked(track)) { say("UNFREEZE FIRST"); return; } // the buses' and the master's stay live
    EffectData& data = effectData(track, slot);
    if (index < 0 || index >= effectInfo(static_cast<EffectKind>(data.kind)).params) return;
    value = value != value ? 0.f : (value < 0.f ? 0.f : (value > 1.f ? 1.f : value));
    if (track >= 0) recordAutomation(track, autoLaneOfEffect(slot, index), value);
    else recordSceneAutomation(sceneLaneOfEffect(track, slot, index), value); // the master's, a bus's: the scene's lane (auto-reach)
    if (value == data.param[index]) return;
    data.param[index] = value;
    Command c;
    c.type = Command::SetEffectParam;
    c.track = track;
    c.a = slot;
    c.b = index;
    c.value = value;
    engine.send(c);
}

void Session::setGlideFrom(int track, int type) {
    if (track < 0 || track >= kNumTracks || !isSynth(project.tracks[track].kind)) return;
    if (frozenLocked(track)) { say("UNFREEZE FIRST"); return; }
    type = glideFromKind(type);
    if (type == project.tracks[track].glideFrom) return;
    project.tracks[track].glideFrom = static_cast<std::uint8_t>(type);
    Command c;
    c.type = Command::SetGlideFrom;
    c.track = track;
    c.a = type;
    engine.send(c); // (lost to a full queue: the whole song is sent again, this with it)
}

void Session::setTrackFeel(int track, int time, int level, int lengths) {
    if (track < 0 || track >= kNumTracks || !isSynth(project.tracks[track].kind)) return;
    if (frozenLocked(track)) { say("UNFREEZE FIRST"); return; }
    const TrackFeel feel = trackFeelOf(time, level, lengths);
    if (feel == project.tracks[track].noteFeel) return;
    project.tracks[track].noteFeel = feel;
    Command c;
    c.type = Command::SetTrackFeel;
    c.track = track;
    c.a = feel.time;
    c.b = feel.level;
    c.c = feel.lengths;
    engine.send(c); // (lost to a full queue: the whole song is sent again, this with it)
}

void Session::setNoteDice(int track, const NoteDice& wanted) {
    if (track < 0 || track >= kNumTracks || !isSynth(project.tracks[track].kind)) return;
    if (frozenLocked(track)) { say("UNFREEZE FIRST"); return; }
    const NoteDice dice = noteDiceOf(wanted.spread, wanted.bias, wanted.steps, wanted.dejaVu, wanted.length, wanted.seed);
    if (dice == project.tracks[track].noteDice) return;
    project.tracks[track].noteDice = dice;
    sendDice(track);
}

void Session::sendDice(int track) {
    const NoteDice& dice = project.tracks[track].noteDice;
    Command c;
    c.type = Command::SetNoteDice;
    c.track = track;
    c.a = dice.spread;
    c.b = dice.bias;
    c.c = dice.steps;
    c.d = dice.dejaVu;
    c.e = dice.length;
    c.value = static_cast<float>(dice.seed);
    engine.send(c); // (lost to a full queue: the whole song is sent again, this with it)
}

void Session::setLaneFeel(int track, int lane, int time, int level) {
    if (track < 0 || track >= kNumTracks || lane < 0 || lane >= kDrumLanes || project.tracks[track].kind != TrackKind::Drums) return;
    if (frozenLocked(track)) { say("UNFREEZE FIRST"); return; }
    const LaneFeel feel = laneFeelOf(time, level);
    if (feel == project.tracks[track].laneFeel[lane]) return;
    project.tracks[track].laneFeel[lane] = feel;
    Command c;
    c.type = Command::SetLaneFeel;
    c.track = track;
    c.a = lane;
    c.b = feel.time;
    c.c = feel.level;
    engine.send(c); // (lost to a full queue: the whole song is sent again, this with it)
}

void Session::setLaneSwing(int track, int lane, int amount) {
    if (track < 0 || track >= kNumTracks || lane < 0 || lane >= kDrumLanes || project.tracks[track].kind != TrackKind::Drums) return;
    if (frozenLocked(track)) { say("UNFREEZE FIRST"); return; }
    const std::uint8_t swing = laneSwingOf(amount);
    if (swing == project.tracks[track].laneSwing[lane]) return;
    project.tracks[track].laneSwing[lane] = swing;
    Command c;
    c.type = Command::SetLaneSwing;
    c.track = track;
    c.a = lane;
    c.b = swing;
    engine.send(c); // (lost to a full queue: the whole song is sent again, this with it)
}

void Session::setSongSwing(int amount) {
    const int swing = laneSwingOf(amount);
    if (swing == project.songSwing) return;
    project.songSwing = swing;
    Command c;
    c.type = Command::SetSongSwing;
    c.value = static_cast<float>(swing);
    engine.send(c); // (no step of undo, as the tempo: it is the song's time, not its patterns)
}

void Session::setTrackDivide(int track, float rate) {
    if (track < 0 || track >= kNumTracks || project.tracks[track].kind == TrackKind::None) return;
    if (frozenLocked(track)) { say("UNFREEZE FIRST"); return; }
    const float snapped = divSnap(rate);
    if (snapped == project.tracks[track].divide) return;
    project.tracks[track].divide = snapped;
    Command c;
    c.type = Command::SetTrackDivide;
    c.track = track;
    c.value = snapped;
    engine.send(c);
}

void Session::setLaneLevel(int track, int lane, float level) {
    if (track < 0 || track >= kNumTracks || lane < 0 || lane >= kDrumLanes || project.tracks[track].kind != TrackKind::Drums || level != level) return;
    if (frozenLocked(track)) { say("UNFREEZE FIRST"); return; }
    level = level < 0.f ? 0.f : (level > 1.f ? 1.f : level);
    if (level == project.tracks[track].laneLevel[lane]) return;
    project.tracks[track].laneLevel[lane] = level;
    Command c;
    c.type = Command::SetLaneLevel;
    c.track = track;
    c.a = lane;
    c.value = level;
    engine.send(c);
}

void Session::setLaneChoke(int track, int lane, int group) {
    if (track < 0 || track >= kNumTracks || lane < 0 || lane >= kDrumLanes || project.tracks[track].kind != TrackKind::Drums) return;
    if (frozenLocked(track)) { say("UNFREEZE FIRST"); return; }
    group = chokeGroupOf(group);
    if (project.tracks[track].laneChoke[lane] == group) return;
    project.tracks[track].laneChoke[lane] = static_cast<std::uint8_t>(group);
    Command c;
    c.type = Command::SetLaneChoke;
    c.track = track;
    c.a = lane;
    c.b = group;
    engine.send(c); // (lost to a full queue: the whole song is sent again, this with it)
}

void Session::chokeNewKit(int track) {
    for (int lane = 0; lane < kDrumLanes; ++lane) setLaneChoke(track, lane, newKitChoke(lane));
}

void Session::setSend(int track, int bus, float value) {
    if (track < 0 || track >= kNumTracks || bus < 0 || bus >= kBuses) return;
    if (frozenLocked(track)) { say("UNFREEZE FIRST"); return; }
    value = value != value ? 0.f : (value < 0.f ? 0.f : (value > 1.f ? 1.f : value));
    recordAutomation(track, autoLaneOfSend(bus), value);
    float& amount = project.tracks[track].send[bus];
    if (value == amount) return;
    amount = value;
    Command c;
    c.type = Command::SetSend;
    c.track = track;
    c.a = bus;
    c.value = value;
    engine.send(c);
}

// ---- recordings on drum lanes -------------------------------------------------------

Session::~Session() {
    holdLoads_.store(false); // (a read held back: let go, so it can be joined)
    keepSettingsNow(); // (main.cpp has written them already; a Session that goes another way keeps them too)
    cancelBounce();
    if (input_ && rec_ != Rec::Idle && rec_ != Rec::NoInput) input_->stop();
    if (job_ && job_->thread.joinable()) job_->thread.join();
    if (loadJob_ && loadJob_->thread.joinable()) loadJob_->thread.join(); // (a recording being read: let finish, not kept)
    if (hits_ && hits_->thread.joinable()) hits_->thread.join(); // (a sound's hits being found: let finish, not kept)
    for (auto& table : tableJobs_)
        if (table && table->thread.joinable()) table->thread.join(); // (MORPH's own table being made: let finish, not kept)
    for (auto& table : leftTables_)
        if (table->thread.joinable()) table->thread.join();
    reapJobs(true);
    reapLoads(true);
    if (carry_ && carry_->thread.joinable()) {
        carry_->thread.join(); // a copy under way is let finish (the file is whole, or not there)...
        carry_->done.store(true);
        finishCarry(); // ...and the open song and the saved ones follow it (what is owed is written first)
    }
}


void Session::sendTrackImage(int t) {
    ++imagesSent_;
    engine.setTrackImage(t, trackImage(t));
}

namespace {
// Does a scene of a track hold anything the engine plays: a hit, a note or a step of automation, in
// any of its bars (the hidden ones too)?
bool sceneHolds(const TrackData& track, int scene) {
    if (!track.holdsPieces(scene)) return false;
    for (int bar = 0; bar < kMaxBars; ++bar)
        if (!track.drums[scene][bar].empty() || !track.notes[scene][bar].empty()) return true;
    for (const auto& lane : track.automation[scene])
        for (float v : lane)
            if (v >= 0.f) return true;
    return false;
}

// The bars of one scene of a track, as the engine is handed them: into a TrackImage's place for that scene, or a SceneImage.
void sceneInto(const TrackData& track, int scene, float (*level)[kDrumLanes][kSteps], float (*nudge)[kDrumLanes][kSteps], float (*chance)[kDrumLanes][kSteps],
               float (*start)[kDrumLanes][kSteps], std::uint8_t (*cond)[kDrumLanes][kSteps], StepFx (*fx)[kDrumLanes][kSteps], TrackImage::Note (*to)[kMaxNotes]) {
    for (int bar = 0; bar < kMaxBars; ++bar) {
        const DrumPattern& drums = track.drums[scene][bar];
        for (int lane = 0; lane < kDrumLanes; ++lane)
            for (int step = 0; step < kSteps; ++step) {
                level[bar][lane][step] = drums.level[lane][step];
                nudge[bar][lane][step] = drums.nudge[lane][step];
                chance[bar][lane][step] = drums.chance[lane][step];
                start[bar][lane][step] = drums.start[lane][step];
                cond[bar][lane][step] = drums.cond[lane][step];
                fx[bar][lane][step] = drums.fx[lane][step];
            }
        NoteEvent notes[kMaxNotes];
        track.notes[scene][bar].render(notes);
        for (int i = 0; i < kMaxNotes; ++i) {
            const NoteEvent& n = notes[i];
            if (n.velocity <= 0.f) continue;
            to[bar][i].step = static_cast<std::uint8_t>(n.step);
            to[bar][i].pitch = static_cast<std::uint8_t>(n.pitch);
            to[bar][i].length = n.length;
            to[bar][i].nudge = n.nudge;
            to[bar][i].velocity = n.velocity;
            to[bar][i].ratchet = n.ratchet;
            to[bar][i].glide = n.glide;
            to[bar][i].throwTo = n.throwTo;
            to[bar][i].chance = n.chance;
            to[bar][i].cond = n.cond;
            to[bar][i].play = n.play;
        }
    }
}
} // namespace

// One scene of a track, for a scene move (Engine::moveScenes); nullptr when it holds nothing (the
// engine's blank store goes in its place) and its cell is a bar long.
std::unique_ptr<SceneImage> Session::sceneImage(int t, int scene) const {
    const TrackData& track = project.tracks[t];
    if (track.bars[scene] == 1 && !track.fillOn(scene) && !sceneHolds(track, scene)) return nullptr;
    std::unique_ptr<SceneImage> image(new SceneImage);
    image->bars = track.bars[scene];
    image->fill = track.fillOn(scene);
    sceneInto(track, scene, image->level, image->nudge, image->chance, image->start, image->cond, image->fx, image->notes);
    std::memcpy(image->automation, track.automation[scene], sizeof track.automation[scene]);
    return image;
}

std::unique_ptr<TrackImage> Session::trackImage(int t) const {
    const TrackData& track = project.tracks[t];
    std::unique_ptr<TrackImage> image(new TrackImage);
    for (int scene = 0; scene < kMaxScenes; ++scene) {
        image->bars[scene] = track.bars[scene];
        image->fill[scene] = track.fillOn(scene);
        if (!sceneHolds(track, scene)) continue; // nothing in it: no scene for the engine to keep (scenes-plan.md)
        SceneImage& to = image->scene(scene);
        sceneInto(track, scene, to.level, to.nudge, to.chance, to.start, to.cond, to.fx, to.notes);
        std::memcpy(to.automation, track.automation[scene], sizeof to.automation);
    }
    for (int lane = 0; lane < kDrumLanes; ++lane) {
        image->laneLevel[lane] = track.laneLevel[lane];
        image->lanePart[lane] = track.laneOneSlice[lane] ? 1.f / static_cast<float>(laneSlices(t, lane)) : 0.f;
    }
    return image;
}

// A new handheld's engine is a new song but for the two buses, which hold nothing until they are told.
Session::Session(Engine& engine, Project& project) : engine(engine), project(project), packs(loadChordPacks("")), sceneClip_(new SceneClip), sceneClipBeforeCopy_(new SceneClip) {
    for (int bus = 0; bus < kBuses; ++bus) sendEffects(busTrack(bus));
}

// Tell the engine what every slot of a track (or the master, or a bus) holds, and how each is set.
void Session::sendEffects(int track) {
    for (int slot = 0; slot < slotsOf(track); ++slot) {
        const EffectData data = effectData(track, slot);
        const EffectKind kind = static_cast<EffectKind>(data.kind);
        engine.setEffect(track, slot, kind);
        Command c;
        c.type = Command::SetEffectParam;
        c.track = track;
        c.a = slot;
        for (int i = 0; i < effectInfo(kind).params; ++i) {
            c.b = i;
            c.value = data.param[i];
            engine.send(c);
        }
    }
}

void Session::applyProject() {
    dropRecording(); // another song: a take under way was for the one that went
    sendSong();
    // Another song: nothing of the last one to go back to.
    for (TypeMemory& m : typeMemory_) m = TypeMemory();
    for (PresetSoundMemory& m : presetSounds_) m = PresetSoundMemory();
    kept_.track = -1;
    bounceTakePicked_ = 0; // another song: BOUNCE's row on its next new take
    undo_.clear();
    redo_.clear();
    editing_ = false;
    undoReady_ = false;
}

void Session::reapJobs(bool wait) {
    for (auto it = leftJobs_.begin(); it != leftJobs_.end();) {
        if (!wait && !(*it)->done.load()) {
            ++it;
            continue;
        }
        if ((*it)->thread.joinable()) (*it)->thread.join();
        it = leftJobs_.erase(it);
    }
}

// One track whole to the engine: its patterns, sounds, effects, sends, mix and the rest.
// An unfreeze sends it again, without its sounds (locked while frozen, they never went stale;
// reading them from the card again would take seconds for nothing).
void Session::sendTrack(int t, bool samples) {
    if (t < 0 || t >= kNumTracks || project.tracks[t].kind == TrackKind::None) return;
    const TrackData& track = project.tracks[t];
    Command c;
    sendTrackImage(t); // every pattern on the track, in one piece
    if (samples && track.kind == TrackKind::Drums)
        for (int lane = 0; lane < kDrumLanes; ++lane) loadLane(t, lane);
    if (track.kind == TrackKind::Sampler) {
        c = Command();
        c.type = Command::SetSetting;
        c.track = t;
        for (int id = 0; id < sampler::kSettings; ++id) {
            c.a = id;
            c.b = track.sampler[id];
            engine.send(c);
        }
        c.type = Command::SetTrackChop;
        c.a = track.samplerChop ? 1 : 0;
        engine.send(c);
    }
    if (samples && holdsRecording(track.kind)) loadTrackSample(t); // (CLOUD's too: none, and it plays its TONE)

    if (const SynthSpec* spec = specFor(track.kind)) {
        c = Command();
        c.track = t;
        c.type = Command::SelectPreset;
        c.a = track.preset;
        engine.send(c);
        const int* values = spec->values(const_cast<TrackData&>(track));
        const int count = settingCount(track.kind);
        c.type = Command::SetSetting;
        for (int id = 0; id < count; ++id) {
            c.a = id;
            c.b = values[id];
            engine.send(c);
        }
        c.type = Command::SetMacro;
        for (int m = 0; m < kSynthMacros; ++m) {
            c.a = m;
            c.value = track.macro[m];
            engine.send(c);
        }
    }
    sendEffects(t); // every slot, the empty ones too
    for (int bus = 0; bus < kBuses; ++bus) { // every send, the ones at nothing too
        c = Command();
        c.type = Command::SetSend;
        c.track = t;
        c.a = bus;
        c.value = track.send[bus];
        engine.send(c);
    }
    sendMix(t); // its level and pan, the usual ones too
    c = Command(); // its GLIDE FROM, TOP too. (A drum track has none.)
    c.type = Command::SetGlideFrom;
    c.track = t;
    c.a = isSynth(track.kind) ? track.glideFrom : 0;
    engine.send(c);
    if (isSynth(track.kind)) { // its FEEL, at rest too
        c = Command();
        c.type = Command::SetTrackFeel;
        c.track = t;
        c.a = track.noteFeel.time;
        c.b = track.noteFeel.level;
        c.c = track.noteFeel.lengths;
        engine.send(c);
        sendDice(t); // ...and its DICE, at rest too
    }
    if (track.kind == TrackKind::Drums) // every drum lane's FEEL, SWING and CHOKE group, at rest too
        for (int lane = 0; lane < kDrumLanes; ++lane) {
            c = Command();
            c.type = Command::SetLaneFeel;
            c.track = t;
            c.a = lane;
            c.b = track.laneFeel[lane].time;
            c.c = track.laneFeel[lane].level;
            engine.send(c);
            c = Command();
            c.type = Command::SetLaneSwing;
            c.track = t;
            c.a = lane;
            c.b = track.laneSwing[lane];
            engine.send(c);
            c = Command();
            c.type = Command::SetLaneChoke;
            c.track = t;
            c.a = lane;
            c.b = track.laneChoke[lane];
            engine.send(c);
        }
    c = Command(); // its clock divide, x1 too
    c.type = Command::SetTrackDivide;
    c.track = t;
    c.value = track.divide;
    engine.send(c);
    if (track.kind == TrackKind::Drums) // every drum lane's own cuts (SLICES AT THE HITS), none too
        for (int lane = 0; lane < kDrumLanes; ++lane) sendLaneCuts(t, lane);
    for (int m = 0; m < kModsPerTrack; ++m) sendMod(t, m); // its two MODs, the ones that are OFF too
}

void Session::sendSong() {
    // Nothing half-made carries over: every lane is made again below (a new version), so a job under
    // way is for nothing. Done: collected (and not taken). Running: handed off, never waited for.
    if (job_ && !job_->done.load()) leftJobs_.push_back(std::move(job_));
    collectJob(true);
    dropTables(); // MORPH's own tables: made again for the song sent (keepTables)
    // A recording being read (done or not): handed off and dropped, never installed (installed, the song made again
    // below would throw it straight back out through the trash; the FIT jobs' collect-done frees into the reset).
    if (loadJob_) {
        loadJob_->dropped.store(true);
        leftLoads_.push_back(std::move(loadJob_));
    }
    Command c;
    c.type = Command::Stop;
    engine.send(c);
    project.playing = false;
    for (Sounding& sounding : sounding_) sounding.track = -1;
    dropHearing();

    for (int track = 0; track < kNumTracks; ++track) engine.removeTrack(track); // those with nothing say so; fine
    LoadAll all(*this); // THE MEMORY GUARD: every recording that fits, the rest NOT LOADED, said once
    settleBy_ = engine.sampleBytes() > 0 ? engine.sampleBytesFreed() + engine.sampleBytes() : 0; // (the old song's, on their way)
    for (auto& track : sounds_)
        for (LaneSound& sound : track) {
            const unsigned version = sound.version + 1;
            sound = LaneSound();
            sound.version = version;
        }
    // THE MARK MOVES: every lane and every recording of a track is a step (markStep, in loadLane and loadTrackSample).
    {
        int steps = 0;
        for (int t = 0; t < project.trackCount(); ++t) {
            const TrackData& track = project.tracks[t];
            if (track.kind == TrackKind::Drums) steps += kDrumLanes;
            else if (holdsRecording(track.kind)) ++steps;
        }
        markSteps(steps);
    }
    for (int t = 0; t < project.trackCount(); ++t) {
        const TrackData& track = project.tracks[t];
        if (track.kind == TrackKind::Drums) engine.addDrumTrack(t);
        else engine.addSynthTrack(t, instrument(track.kind)->synth);
        sendTrack(t);
    }
    // Every slot of the buses and the master, the empty ones too: what the last song left there goes.
    for (int track = busTrack(kBuses - 1); track < 0; ++track) sendEffects(track);
    sendMix(kMasterTrack); // the master's level and pan, the usual ones too
    sendSceneLanes();      // THE SCENE'S LANES: every scene's at once (none: the last song's go)
    for (int scene = 0; scene < kMaxScenes; ++scene) {
        c = Command();
        c.type = Command::SetSceneRepeats;
        c.scene = scene;
        c.a = project.repeats[scene];
        engine.send(c);
        c.type = Command::SetSceneSteps;
        c.a = project.steps[scene];
        engine.send(c);
        c.type = Command::SetSceneTempo;
        c.value = project.sceneTempo[scene];
        engine.send(c);
        c.type = Command::SetSceneMeter;
        c.a = project.sceneMeter[scene];
        engine.send(c);
        for (int bar = 0; bar < kMaxBars; ++bar) { // every one, zeros too: the last song's bars must not linger
            c.type = Command::SetBarTempo;
            c.a = bar;
            c.value = project.barTempo[scene][bar];
            engine.send(c);
            c.type = Command::SetBarMeter;
            c.value = 0.f;
            c.b = project.barMeter[scene][bar];
            engine.send(c);
        }
    }
    c = Command();
    c.type = Command::SetTempo;
    c.value = project.tempo;
    engine.send(c);
    c.type = Command::SetSongSwing;
    c.value = static_cast<float>(project.songSwing);
    engine.send(c);
    sendScale(); // (the melody dice's keys)
    syncSong(); // the song's length, if it differs from the last one's
    sendMutes(); // the song's mutes; nothing is soloed in a song just opened
    settleBy_ = 0; // (a load refused from now on does not wait for the old song's)
}

} // namespace apotheca
