// Session: recordings. The lanes' sounds, recording, catching, fitting to tempo, the WiFi page and updates.
#include "session.hpp"
#include "instruments.hpp"
#include "text.hpp"
#include "ui.hpp"

#include <map>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <cstdlib>
#include <ctime>
#include <functional>
#include <memory>

#include "memory.hpp"
#include "samples.hpp"
#include "session_parts.hpp"
#include "song_file.hpp"
#include "stretch.hpp"
#include "synth_spec.hpp"

namespace apotheca {

namespace {
constexpr int kPeaks = 512;      // points in a recording's outline (the slice view draws it 512 wide)
constexpr int kMaxFitSteps = 64; // four bars
const char* const kCatchFolder = "catches";    // where a caught bar is kept, inside the samples folder
const char* const kRecordedFolder = "recorded"; // and a take from a microphone

// A recording's file may end .wav or .WAV (the list shows both by the one name, the page takes
// both): whichever is there, as deleteSample does. On a card that tells them apart, one ending
// .WAV was listed and never played.
bool readRecording(const std::string& folder, const std::string& name, Clip& out) {
    return readWav(folder + "/" + name + ".wav", out) || readWav(folder + "/" + name + ".WAV", out);
}
bool recordingThere(const std::string& folder, const std::string& name) {
    return fileExists(folder + "/" + name + ".wav") || fileExists(folder + "/" + name + ".WAV");
}
}

std::vector<std::string> Session::sampleNames() const { return wavNames(sampleFolder_); }
std::vector<std::string> Session::sampleFolders() const { return wavFolders(sampleFolder_); }

int Session::sampleUses(const std::string& name) const {
    int uses = 0;
    if (name.empty()) return 0;
    for (int t = 0; t < kNumTracks; ++t) {
        const TrackData& track = project.tracks[t];
        for (int lane = 0; lane < kDrumLanes; ++lane) uses += track.kind == TrackKind::Drums && name == track.laneSample[lane];
        uses += holdsRecording(track.kind) && name == track.sample;
        uses += track.frozen && name == track.frozenFile; // a frozen file in use is not deleted from under its song
    }
    return uses;
}

bool Session::deleteSample(const std::string& name) {
    if (sampleFolder_.empty() || !sampleNameOk(name)) return false;
    bool there = false;
    for (const std::string& have : sampleNames()) there = there || have == name;
    if (!there) return false;
    // The file may end .wav or .WAV: whichever is there.
    bool gone = std::remove((sampleFolder_ + "/" + name + ".wav").c_str()) == 0;
    gone = std::remove((sampleFolder_ + "/" + name + ".WAV").c_str()) == 0 || gone;
    if (!gone) return false;
    // The lanes and tracks that played it go back to their drum, and that is no step of undo: undo
    // would only put back a name whose file is gone (it is deleted for good). Steps that name it
    // find it missing, as a song opened would.
    const bool unmarked = undoReady_ && soundMark() == soundMark_;
    for (int t = 0; t < kNumTracks; ++t) {
        TrackData& track = project.tracks[t];
        for (int lane = 0; lane < kDrumLanes; ++lane)
            if (track.kind == TrackKind::Drums && name == track.laneSample[lane]) setLaneSample(t, lane, "");
        if (holdsRecording(track.kind) && name == track.sample) setTrackSample(t, "");
    }
    if (unmarked) soundMark_ = soundMark();
    return true;
}

namespace {
// A folder of the samples folder that is really there, as itself: no part of it a link. "" is the samples folder.
bool realFolder(const std::string& folder, const std::string& name) {
    struct stat info;
    for (std::size_t slash = name.find('/'); !name.empty(); slash = name.find('/', slash + 1)) {
        if (lstat((folder + "/" + name.substr(0, slash)).c_str(), &info) != 0 || !S_ISDIR(info.st_mode)) return false;
        if (slash == std::string::npos) break;
    }
    return true;
}
std::string lowered(std::string text) {
    for (char& c : text) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    return text;
}
}

Session::FileJob Session::moveSample(const std::string& from, const std::string& to) {
    // One copy at a time, and a move asked meanwhile is told so before anything else: it is not looked at
    // (the copy under way stays under way until finishCarry, on this thread, so the answer is certain).
    if (carry_) return FileJob::Busy;
    if (sampleFolder_.empty() || !sampleNameOk(from)) return FileJob::Failed;
    if (from == to) return FileJob::Same;
    if (to.size() >= static_cast<std::size_t>(kSampleNameRoom)) return FileJob::TooLong;
    if (!sampleNameOk(to) || !realFolder(sampleFolder_, sampleFolderOf(from)) || !realFolder(sampleFolder_, sampleFolderOf(to))) return FileJob::Failed;
    // Its file, whichever way it ends; it keeps that ending.
    struct stat info;
    const char* ending = nullptr;
    for (const char* end : {".wav", ".WAV"})
        if (!ending && lstat((sampleFolder_ + "/" + from + end).c_str(), &info) == 0 && S_ISREG(info.st_mode)) ending = end;
    if (!ending) return FileJob::Failed;
    // Nothing is written over, and no two names that differ only in capitals (a card may not tell them apart).
    for (const std::string& have : sampleNames())
        if (have != from && lowered(have) == lowered(to)) return FileJob::Taken;
    const std::string file = sampleFolder_ + "/" + from + ending, target = sampleFolder_ + "/" + to + ending;
    if (lstat(target.c_str(), &info) == 0) return FileJob::Taken;
    // Some cards will not rename a file from one folder into another (the handheld's own refused):
    // then it is written again where it goes, and the old one taken away once the new one is safely
    // there, on a thread of its own (seconds for a large one); finishCarry does the rest. Until then
    // nothing has changed: the old file is there, and the new one only appears whole (writeTextFile).
    if (Transfer::renameBroken || std::rename(file.c_str(), target.c_str()) != 0) { // (renameBroken: the tests' card that will not)
        carry_.reset(new CarryJob);
        CarryJob* job = carry_.get();
        job->from = from, job->to = to, job->file = file, job->target = target;
        job->thread = std::thread([job] {
            std::string contents;
            const bool copied = readTextFile(job->file, contents) && writeTextFile(job->target, contents);
            job->ok = copied && std::remove(job->file.c_str()) == 0;
            if (copied && !job->ok) std::remove(job->target.c_str()); // the old one would not go: do not leave two
            job->done.store(true);
        });
        return FileJob::Copying;
    }
    recordingChanged(from, to);
    const bool saved = saveNow(); // the open song now, not at the next autosave: its revs will have the new name
    followLater({{from, to}});    // the saved songs and revs, a few a frame (Moving until they are done)
    // The file HAS moved. A song that could not be written (a full card) still names the old place:
    // said, since opened later it is mended only if no other recording has that last name.
    return !saved ? FileJob::NotSaved : following() ? FileJob::Moving : FileJob::Done;
}

void Session::finishCarry() {
    if (!carry_ || !carry_->done.load()) return;
    if (carry_->thread.joinable()) carry_->thread.join();
    const std::string from = carry_->from, to = carry_->to;
    const bool ok = carry_->ok;
    carry_.reset();
    if (ok) {
        recordingChanged(from, to);
        const bool saved = saveNow();
        followLater({{from, to}});
        carryResult_ = !saved ? FileJob::NotSaved : following() ? FileJob::Moving : FileJob::Done;
    } else {
        carryResult_ = FileJob::Failed;
    }
    ++sampleFiles_; // open lists of recordings read the card again
    ++carriesDone_;
}

Session::FileJob Session::makeSampleFolder(const std::string& name) {
    if (sampleFolder_.empty() || name.empty()) return FileJob::Failed;
    if (name.size() + 2 >= static_cast<std::size_t>(kSampleNameRoom)) return FileJob::TooLong; // no recording's name would fit in it
    if (!sampleNameOk(name + "/x") || !realFolder(sampleFolder_, sampleFolderOf(name))) return FileJob::Failed;
    for (const std::string& have : sampleFolders())
        if (lowered(have) == lowered(name)) return FileJob::Taken;
    struct stat info;
    if (lstat((sampleFolder_ + "/" + name).c_str(), &info) == 0) return FileJob::Taken;
    return mkdir((sampleFolder_ + "/" + name).c_str(), 0755) == 0 ? FileJob::Done : FileJob::Failed;
}

Session::FileJob Session::deleteSampleFolder(const std::string& name) {
    if (sampleFolder_.empty() || !sampleNameOk(name + "/x") || !realFolder(sampleFolder_, name)) return FileJob::Failed;
    if (rmdir((sampleFolder_ + "/" + name).c_str()) == 0) return FileJob::Done; // (it goes only if nothing is in it)
    return errno == ENOTEMPTY || errno == EEXIST ? FileJob::NotEmpty : FileJob::Failed;
}

// Undo follows a recording renamed or moved (gesture audit G04): every step's text, the redo steps'
// and the one undo goes back to next (settled_) name it where it is now, as the saved songs do
// (renameRecordings). A step that named the old place would put back a name whose file is gone.
// Only a text that has the name in it is gone through (a plain search first, as followFile).
void Session::undoFollows(const std::vector<std::pair<std::string, std::string>>& renames) {
    if (renames.empty()) return;
    const auto follow = [&](std::string& text) {
        bool named = false;
        for (const auto& rename : renames) named = named || text.find(rename.first) != std::string::npos;
        if (named) renameRecordings(text, renames);
    };
    for (UndoStep& step : undo_) follow(step.text);
    for (UndoStep& step : redo_) follow(step.text);
    follow(settled_);
}

void Session::recordingChanged(const std::string& from, const std::string& to, bool stepsFollow) {
    if ((from.empty() && to.empty()) || (!from.empty() && !sampleNameOk(from)) || (!to.empty() && !sampleNameOk(to))) return;
    // The new name is no step of undo (nothing was done to the song), and the steps follow it.
    const bool unmarked = undoReady_ && soundMark() == soundMark_;
    if (stepsFollow && !from.empty() && !to.empty()) undoFollows({{from, to}});
    LoadAll all(*this); // (THE MEMORY GUARD: said once)
    for (int t = 0; t < kNumTracks; ++t) {
        TrackData& track = project.tracks[t];
        const bool sampler = holdsRecording(track.kind); // (a sampler or a CLOUD: one recording)
        if (!sampler && track.kind != TrackKind::Drums) continue;
        for (int lane = 0; lane < (sampler ? 1 : kDrumLanes); ++lane) { // a sampler has one recording, kept where lane 0's sound is
            char* name = sampler ? track.sample : track.laneSample[lane];
            const auto read = [&] { sampler ? loadTrackSample(t) : loadLane(t, lane); };
            if (!from.empty() && from == name) {
                if (to.empty()) {
                    read(); // its file has gone: it is missing from now on, not from the next time the song is opened
                    continue;
                }
                std::snprintf(name, kSampleNameRoom, "%s", to.c_str()); // the sound in the engine is the same one: it plays on
            }
            // The file it was waiting for is here; or one was sent from the page in place of the one it
            // plays, and the new sound plays from now on (a rename leaves the sound as it is: the same file).
            if (!to.empty() && to == name && (from.empty() || sounds_[t][lane].missing)) read();
        }
    }
    if (!to.empty()) findMissing(sampleLabel(to)); // or one of its base name, in another folder
    if (unmarked) soundMark_ = soundMark();
}

int Session::findMissing(const std::string& label) {
    struct Lost { int track, lane; };
    std::vector<Lost> lost;
    for (int t = 0; t < kNumTracks; ++t) {
        const TrackData& track = project.tracks[t];
        const bool sampler = holdsRecording(track.kind); // (a sampler or a CLOUD: one recording)
        if (!sampler && track.kind != TrackKind::Drums) continue;
        for (int lane = 0; lane < (sampler ? 1 : kDrumLanes); ++lane) {
            const char* name = sampler ? track.sample : track.laneSample[lane];
            if (sounds_[t][lane].missing && sampleNameOk(name) && (label.empty() || sampleLabel(name) == label)) lost.push_back({t, lane});
        }
    }
    if (lost.empty() || sampleFolder_.empty()) return 0; // nothing missing: the folder is not looked at
    LoadAll all(*this); // (THE MEMORY GUARD: said once)
    ++lookups_;
    const std::vector<std::string> have = wavNames(sampleFolder_); // once, however many are missing
    int found = 0;
    // A recording found is no step of undo (the song names where it is now), and the steps follow it.
    const bool unmarked = undoReady_ && soundMark() == soundMark_;
    std::vector<std::pair<std::string, std::string>> renames;
    for (const Lost& one : lost) {
        const bool sampler = holdsRecording(project.tracks[one.track].kind);
        char* name = sampler ? project.tracks[one.track].sample : project.tracks[one.track].laneSample[one.lane];
        const auto read = [&] { sampler ? loadTrackSample(one.track) : loadLane(one.track, one.lane); };
        const std::string was = name, base = sampleLabel(was);
        std::string at;
        int count = 0;
        bool there = false; // a file of its own name that will not read: it is not swapped for another
        for (const std::string& other : have) {
            if (other == was) there = true;
            else if (sampleLabel(other) == base && sampleNameOk(other) && ++count == 1) at = other;
        }
        if (there || count != 1) continue; // none, or two: never a guess
        std::snprintf(name, kSampleNameRoom, "%s", at.c_str());
        read();
        if (!sounds_[one.track][one.lane].missing) {
            ++found;
            renames.push_back({was, at});
            continue;
        }
        std::snprintf(name, kSampleNameRoom, "%s", was.c_str()); // it would not read: as it was
        read();
    }
    undoFollows(renames);
    if (unmarked) soundMark_ = soundMark();
    return found;
}

void Session::install(int track, int lane, const Clip& samples) {
    std::unique_ptr<SampleData> data(new SampleData);
    data->data = samples.left();
    if (samples.stereo()) data->right = samples.right; // STEREO: both sides to the engine
    engine.setLaneSample(track, lane, std::move(data));
}

namespace {
// An outline of a sound, kPeaks points of its loudest (of either side, a stereo one's: STEREO keeps the one picture).
void outlineOf(const std::vector<float>& sound, std::vector<float>& peaks, const std::vector<float>* right = nullptr) {
    peaks.assign(kPeaks, 0.f);
    if (right && right->size() != sound.size()) right = nullptr;
    for (std::size_t i = 0; i < sound.size(); ++i) {
        float& peak = peaks[i * kPeaks / sound.size()];
        float v = std::fabs(sound[i]);
        if (right && std::fabs((*right)[i]) > v) v = std::fabs((*right)[i]);
        if (v > peak) peak = v;
    }
}
void outlineOf(const Clip& sound, std::vector<float>& peaks) { outlineOf(sound.left(), peaks, sound.stereo() ? &sound.right : nullptr); }
void outlineOf(const SampleData& sound, std::vector<float>& peaks) { outlineOf(sound.data, peaks, sound.stereo() ? &sound.right : nullptr); }
} // namespace

const std::vector<float>& Session::builtInOutline(int lane, float* seconds) {
    static std::vector<float> outlines[kDrumLanes];
    static float lengths[kDrumLanes] = {};
    static const std::vector<float> none;
    if (lane < 0 || lane >= kDrumLanes) return none;
    if (outlines[lane].empty()) {
        const std::vector<float>& sound = DrumKit::builtIn(kSampleRate).samples[lane];
        if (!sound.empty()) {
            outlineOf(sound, outlines[lane]);
            lengths[lane] = static_cast<float>(sound.size()) / kSampleRate;
        }
    }
    if (seconds) *seconds = lengths[lane];
    return outlines[lane];
}

namespace {
// Each zone's picture, from the set just built (peaks only: the samples stay the engine's).
void zoneViewsOf(const sampler::SampleZoneSet& set, std::vector<Session::ZoneView>& views) {
    views.clear();
    for (const sampler::SampleZone& zone : set.zones) {
        Session::ZoneView view;
        view.name = zone.name;
        outlineOf(zone.data, view.peaks, zone.right.empty() ? nullptr : &zone.right);
        view.seconds = static_cast<float>(zone.data.size()) / kSampleRate;
        views.push_back(std::move(view));
    }
}
// The built-in drums as Waves (mono), made once and kept for as long as the program runs, as the kit is.
const Clip& builtInDrum(int lane) {
    static const Clip* const* drums = [] {
        static const Clip* made[kDrumLanes];
        for (int l = 0; l < kDrumLanes; ++l) made[l] = new Clip(DrumKit::builtIn(kSampleRate).samples[l]);
        return made;
    }();
    return *drums[lane];
}
}


// ---- the memory guard (drums-and-samples.md, "The memory guard") ---------------------------------

namespace {
long long bytesOf(const Clip& clip) { return static_cast<long long>((clip.capacity() + clip.right.capacity()) * sizeof(float)); }
bool builtIn(const Clip* clip) {
    for (int l = 0; l < kDrumLanes; ++l)
        if (clip == &builtInDrum(l)) return true;
    return false;
}
}

const char* const Session::kNoMemoryToBounce = "NO MEMORY TO BOUNCE";
const char* const Session::kNoMemoryToFreeze = "NO MEMORY TO FREEZE";

std::string Session::noMemoryWords(long long need) {
    char text[48];
    std::snprintf(text, sizeof text, "NO MEMORY: NEEDS %d MB", memory::megabytes(need));
    return text;
}

std::string Session::notLoadedWords(int count) {
    char text[48];
    std::snprintf(text, sizeof text, "NO MEMORY: %d NOT LOADED", count);
    return text;
}

long long Session::recordingBytes() const {
    std::vector<const Clip*> held;
    for (const auto& track : sounds_)
        for (const LaneSound& sound : track)
            for (const std::shared_ptr<const Clip>* one : {&sound.recording, &sound.source, &sound.shaped, &sound.fitted, &sound.hitsOf})
                if (*one && !builtIn(one->get())) held.push_back(one->get());
    std::sort(held.begin(), held.end());
    held.erase(std::unique(held.begin(), held.end()), held.end()); // a copy shared is one copy
    long long bytes = building_ + engine.sampleBytes();
    if (loadJob_) bytes += loadJob_->bytes; // a read holds up to this (its handed-off elders too)
    for (const auto& left : leftLoads_) bytes += left->bytes;
    for (const auto& job : tableJobs_) bytes += job ? OwnTable::bytesOfOne() : 0; // MORPH's own tables being made (the engine counts its own)
    bytes += static_cast<long long>(leftTables_.size()) * OwnTable::bytesOfOne();
    for (const Clip* clip : held) bytes += bytesOf(*clip);
    return bytes;
}

int Session::notLoaded() const {
    int count = 0;
    for (const auto& track : sounds_)
        for (const LaneSound& sound : track) count += sound.noMemory;
    return count;
}

std::string Session::memoryLine() const {
    char text[64];
    const long long room = memory::room();
    if (room < 0) std::snprintf(text, sizeof text, "RECORDINGS %d MB", memory::megabytes(recordingBytes()));
    else std::snprintf(text, sizeof text, "RECORDINGS %d MB, %d MB FREE", memory::megabytes(recordingBytes()), static_cast<int>(room / memory::kMegabyte));
    return text;
}

const std::string& Session::imageBuild() {
    if (!imageBuildRead_) {
        imageBuildRead_ = true;
        std::string text;
        if (readTextFile(imageBuildFile_, text)) {
            const std::size_t end = text.find_first_of("\r\n");
            text = text.substr(0, end);
            const std::size_t first = text.find_first_not_of(" \t"), last = text.find_last_not_of(" \t");
            imageBuild_ = first == std::string::npos ? "" : text.substr(first, last - first + 1);
            if (imageBuild_.empty() || imageBuild_.find_first_not_of("0123456789") != std::string::npos) imageBuild_.clear();
        }
    }
    return imageBuild_;
}

void Session::useImageBuildFile(const std::string& path) {
    imageBuildFile_ = path;
    imageBuildRead_ = false;
    imageBuild_.clear();
}

long long Session::laneNeeds(std::size_t frames, int channels, const LaneEdit& edit, int fitSteps, Make make) const {
    const double side = static_cast<double>(sizeof(float));
    // The shape: START to END, at the speed PITCH plays it (makeShape), MONO's sides mixed to one.
    double shaped = static_cast<double>(frames);
    int shapedSides = channels;
    if (edit.shapes()) {
        const double cut = static_cast<double>(edit.end - edit.start) / kEditUnits;
        shaped = static_cast<double>(frames) * (cut > 0.0 ? cut : 0.0) / static_cast<double>(edit.speed()) + 1.0;
        if (edit.mono) shapedSides = 1;
    }
    // Its FIT: the steps at the tempo now (startJob's frames).
    const double fitted = fitSteps > 0 && project.tempo > 0.f ? fitSteps * 15.0 / project.tempo * kSampleRate + 1.0 : 0.0;
    const double played = make.fit && fitted > 0.0 ? fitted : shaped; // what the engine is given
    double bytes = 0.0;
    if (make.source) bytes += static_cast<double>(frames) * channels * side;
    if (make.shape && edit.shapes()) bytes += shaped * shapedSides * side;
    if (make.fit) bytes += fitted * shapedSides * side;
    if (make.install) bytes += played * shapedSides * side * (edit.levelAtRest() ? 1.0 : 2.0); // (the level made, then copied in)
    return static_cast<long long>(bytes);
}

long long Session::loadNeeds(const WavSize& file, const LaneEdit& edit, int fitSteps) const {
    return static_cast<long long>(file.readingBytes()) + laneNeeds(file.frames, file.channels, edit, fitSteps, Make());
}

long long Session::heldBy(int track, int lane) const {
    const LaneSound& sound = sounds_[track][lane];
    const std::shared_ptr<const Clip>* parts[] = {&sound.recording, &sound.source, &sound.shaped, &sound.fitted, &sound.hitsOf};
    long long bytes = 0;
    for (std::size_t i = 0; i < 5; ++i) {
        const Clip* clip = parts[i]->get();
        if (!clip || builtIn(clip)) continue;
        bool before = false;
        long refs = 0;
        for (std::size_t k = 0; k < 5; ++k) {
            refs += parts[k]->get() == clip;
            before = before || (k < i && parts[k]->get() == clip);
        }
        if (!before && refs == parts[i]->use_count()) bytes += bytesOf(*clip); // held here alone: freed with the lane's sound
    }
    return bytes;
}

bool Session::recordingSize(const std::string& name, WavSize& out) const {
    return !sampleFolder_.empty() && (wavSize(sampleFolder_ + "/" + name + ".wav", out) || wavSize(sampleFolder_ + "/" + name + ".WAV", out));
}

bool Session::roomFor(long long need, long long credit) {
    long long room = memory::room();
    if (room < 0 || need <= room + credit) return true;
    if (settleBy_ > 0) { // a song sent afresh: the old one's recordings first given back (once, and not for long)
        const Uint32 until = SDL_GetTicks() + kSettleMs;
        engine.collectGarbage();
        while (engine.sampleBytesFreed() < settleBy_ && SDL_GetTicks() < until) {
            SDL_Delay(2);
            engine.collectGarbage();
        }
        settleBy_ = 0;
        room = memory::room();
        if (need <= room + credit) return true;
    }
    ++refusals_;
    if (loadAllRefused_ >= 0) ++loadAllRefused_; // said once, at the end of the song, kit or step put on
    else say(noMemoryWords(need).c_str());
    return false;
}

void Session::unloadLane(int track, int lane) {
    LaneSound& sound = sounds_[track][lane];
    const unsigned version = sound.version + 1;
    sound = LaneSound();
    sound.version = version;
    sound.missing = sound.noMemory = true; // the drum plays in its place (a sampler or a CLOUD: silent, or its TONE)
    if (project.tracks[track].kind == TrackKind::Drums) engine.setLaneSample(track, lane, nullptr);
    else engine.setTrackSample(track, nullptr);
}

Session::LoadAll::LoadAll(Session& session) : session(session), outer(session.loadAllRefused_ < 0) {
    if (outer) session.loadAllRefused_ = 0;
    ++session.keepNames_;
}

Session::LoadAll::~LoadAll() {
    --session.keepNames_;
    if (!outer) return;
    if (session.loadAllRefused_ > 0) session.say(notLoadedWords(session.loadAllRefused_).c_str());
    session.loadAllRefused_ = -1;
}

// Read the lane's file (or take the built-in drum) and make the lane's sound from it: as recorded,
// or as its edits make it. If the lane is fitted, update() will follow with the stretched version.
void Session::loadLane(int track, int lane) {
    markStep(); // (a marked load: its box counted on and drawn again, when due)
    LaneSound& sound = sounds_[track][lane];
    const unsigned version = sound.version + 1;
    sound = LaneSound();
    sound.version = version;
    const char* name = project.tracks[track].laneSample[lane];
    const drumsynth::Voice& voice = project.tracks[track].laneSynth[lane];
    const LaneEdit& edit = project.tracks[track].laneEdit[lane];
    const int fit = project.tracks[track].laneFit[lane];
    if (voice.on()) {
        // THE MEMORY GUARD: a voice is never longer than drumsynth::kLongestSeconds, one side.
        if (!roomFor(laneNeeds(static_cast<std::size_t>(drumsynth::kLongestSeconds * kSampleRate), 1, edit, 0, Make()))) {
            unloadLane(track, lane);
            return;
        }
        // DRUM SYNTH: the voice made, and from then on it is the lane's recording (FIT, EDIT, the picture).
        // Too costly for a frame, it is made on the helper thread, and the lane plays what it had till then.
        if (drumsynth::work(voice, kSampleRate) > drumsynth::kWorkInAFrame) {
            sound.making = sound.shaping = sound.waiting = true;
            return;
        }
        madeLane(track, lane, drumsynth::make(voice, kSampleRate));
        return;
    }
    if (!name[0]) {
        // The built-in drum: the kit's own sound, never copied unless an edit makes something of it.
        const Clip& drum = builtInDrum(lane);
        sound.source = std::shared_ptr<const Clip>(&drum, [](const Clip*) {}); // (kept for as long as the program runs)
    } else {
        // THE MEMORY GUARD: what it will take, from its file's header, before a byte of its sound is read.
        WavSize file;
        if (recordingSize(name, file) && !roomFor(loadNeeds(file, edit, fit))) {
            unloadLane(track, lane); // NOT LOADED: the song keeps the name
            return;
        }
        std::shared_ptr<Clip> recording(new Clip);
        if (sampleFolder_.empty() || !readRecording(sampleFolder_, name, *recording) || recording->empty()) {
            sound.missing = true; // the drum plays in its place, and the song keeps the name
            engine.setLaneSample(track, lane, nullptr);
            return;
        }
        sound.recording = sound.source = recording;
    }
    sound.sourceSeconds = static_cast<float>(sound.source->size()) / kSampleRate;
    outlineOf(*sound.source, sound.sourcePeaks);
    shapeLane(track, lane);
}

void Session::madeLane(int track, int lane, std::vector<float> made) {
    LaneSound& sound = sounds_[track][lane];
    sound.making = sound.shaping = sound.waiting = false;
    sound.recording = sound.source = std::make_shared<const Clip>(std::move(made));
    sound.sourceSeconds = static_cast<float>(sound.source->size()) / kSampleRate;
    outlineOf(*sound.source, sound.sourcePeaks);
    shapeLane(track, lane);
}

void Session::shapeLane(int track, int lane) {
    LaneSound& sound = sounds_[track][lane];
    if (!sound.source) return; // missing: the drum plays, and nothing is made
    const LaneEdit& edit = project.tracks[track].laneEdit[lane];
    ++sound.version; // a stretch on its way is for the sound as it was
    sound.noFit = false; // (another shape: its FIT is asked again)
    // PITCH on a long sound is too much for one frame of the handheld (a 10 s file two octaves down
    // is 0.1 s on the desk): it is made on the helper thread, as a FIT is, and until it is ready the
    // lane plays what it had (or, freshly read, the file as it is).
    if (shapeCost(sound.source->size(), edit) > kShapeInAFrame) {
        sound.shaping = sound.waiting = true;
        if (!sound.shaped) {
            sound.shaped = sound.source;
            sound.seconds = static_cast<float>(sound.shaped->size()) / kSampleRate;
        }
        installLane(track, lane); // (the level, made at once, on what it has)
        return;
    }
    sound.shaping = false;
    sound.shaped = edit.shapes() ? std::make_shared<const Clip>(makeShape(*sound.source, edit, kSampleRate)) : sound.source;
    sound.seconds = static_cast<float>(sound.shaped->size()) / kSampleRate;
    sound.fitted.reset();
    sound.fittedTempo = 0.f;
    sound.fittedSteps = 0;
    sound.waiting = sound.recording && project.tracks[track].laneFit[lane] > 0;
    installLane(track, lane);
}

void Session::installLane(int track, int lane) {
    LaneSound& sound = sounds_[track][lane];
    const std::shared_ptr<const Clip>& made = sound.fitted ? sound.fitted : sound.shaped;
    if (!made) return;
    const LaneEdit& edit = project.tracks[track].laneEdit[lane];
    if (edit.levelAtRest()) { // (MONO alone is a shape: its sides mixed, and no guard)
        if (edit.atRest() && !sound.recording) { // the built-in drum as it is: the kit's, in the engine too
            sound.peaks.clear();
            engine.setLaneSample(track, lane, nullptr);
            return;
        }
        outlineOf(*made, sound.peaks);
        install(track, lane, *made); // as recorded (or fitted), to the bit
        return;
    }
    Clip level;
    makeLevel(*made, edit, kSampleRate, level);
    outlineOf(level, sound.peaks);
    install(track, lane, level);
}

void Session::setLaneSample(int track, int lane, const std::string& name) {
    if (track < 0 || track >= kNumTracks || lane < 0 || lane >= kDrumLanes || project.tracks[track].kind != TrackKind::Drums) return;
    if (frozenLocked(track)) { say("UNFREEZE FIRST"); return; }
    TrackData& t = project.tracks[track];
    // THE MEMORY GUARD: a recording picked that would not fit is not put on, and nothing changes (NO MEMORY said).
    // What this lane alone holds is freed before it is read, so it counts as room. (A song, a kit or a step of
    // undo put back keeps the name: loadLane leaves it NOT LOADED.)
    if (!keepNames_ && !name.empty() && name != t.laneSample[lane]) {
        LaneEdit edit = t.laneEdit[lane];
        edit.start = 0;
        edit.end = kEditUnits;
        WavSize file;
        if (recordingSize(name, file) && !roomFor(loadNeeds(file, edit, t.laneFit[lane]), heldBy(track, lane))) return;
    }
    std::snprintf(t.laneSample[lane], sizeof t.laneSample[lane], "%s", name.c_str());
    // Another sound: START and END were parts of the last one, and go back to the whole. The rest of
    // the lane's edits stay. A synth voice goes with it (a recording or the drum in its place). All of
    // it is one step of undo with the name (soundMark sees the name: gesture audit G04), so undo puts
    // the old sound back with its own cut and voice, never the old cut on the new sound.
    LaneEdit& edit = t.laneEdit[lane];
    edit.start = 0;
    edit.end = kEditUnits;
    t.laneSynth[lane] = drumsynth::Voice();
    // Its own cuts were the last sound's: EVEN again (SLICES AT THE HITS; in the same step of undo, as the cut).
    setLaneCuts(track, lane, LaneCuts());
    loadLane(track, lane);
}

void Session::setLaneSynth(int track, int lane, const drumsynth::Voice& wanted) {
    if (track < 0 || track >= kNumTracks || lane < 0 || lane >= kDrumLanes || project.tracks[track].kind != TrackKind::Drums) return;
    if (frozenLocked(track)) { say("UNFREEZE FIRST"); return; }
    TrackData& t = project.tracks[track];
    const drumsynth::Voice now = drumsynth::voiceHeld(wanted), was = t.laneSynth[lane];
    if (now == was && (now.on() || !t.laneSample[lane][0])) return;
    t.laneSynth[lane] = now;
    t.laneSample[lane][0] = 0; // a synth, or the built-in drum: no recording
    setLaneCuts(track, lane, LaneCuts()); // (no recording, no slices: SLICES AT THE HITS)
    if (now.model != was.model) { // another sound: START and END go back to the whole (the rest of EDIT stays)
        t.laneEdit[lane].start = 0;
        t.laneEdit[lane].end = kEditUnits;
    }
    loadLane(track, lane);
}

void Session::setLaneEdit(int track, int lane, const LaneEdit& wanted) {
    if (track < 0 || track >= kNumTracks || lane < 0 || lane >= kDrumLanes || project.tracks[track].kind != TrackKind::Drums) return;
    if (frozenLocked(track)) { say("UNFREEZE FIRST"); return; }
    readyLane(track, lane);
    LaneEdit& edit = project.tracks[track].laneEdit[lane];
    const LaneSound& sound = sounds_[track][lane];
    const LaneEdit was = edit, now = laneEditHeld(wanted, sound.sourceSeconds);
    if (now == was) return;
    edit = now;
    LaneEdit shapeWas = was, shapeNow = now; // what is cut, turned round or pitched: made again, and fitted again
    shapeWas.gain = shapeNow.gain = shapeWas.fadeIn = shapeNow.fadeIn = shapeWas.fadeOut = shapeNow.fadeOut = 0;
    // THE MEMORY GUARD: the copies the edit makes (a shape, and the engine's), before any is made. Refused, the
    // edit is not made (NO MEMORY said); put back by a kit or undo, it is made and the lane left NOT LOADED.
    if (sound.source && !builtIn(sound.source.get())) {
        long long need = 0;
        if (shapeWas != shapeNow) { // the shape and the engine's copy of it (a FIT is made again on the helper thread, and asked there: startJob)
            Make make;
            make.source = make.fit = false;
            need = laneNeeds(sound.source->size(), sound.source->stereo() ? 2 : 1, now, 0, make);
        } else { // the level alone, on what is made already, and the engine's copy of it
            const std::shared_ptr<const Clip>& made = sound.fitted ? sound.fitted : sound.shaped;
            need = made ? static_cast<long long>(made->size() * (made->stereo() ? 2 : 1) * sizeof(float)) * (now.levelAtRest() ? 1 : 2) : 0;
        }
        if (!roomFor(need)) {
            if (!keepNames_) {
                edit = was;
                return;
            }
            unloadLane(track, lane);
            return;
        }
    }
    if (shapeWas != shapeNow) shapeLane(track, lane);
    else installLane(track, lane); // the fades and GAIN alone: on what is made already
}

void Session::readyLane(int track, int lane) {
    if (track < 0 || track >= kNumTracks || lane < 0 || lane >= kDrumLanes || project.tracks[track].kind != TrackKind::Drums) return;
    const LaneSound& sound = sounds_[track][lane];
    if (!sound.source && !sound.missing && !sound.making) loadLane(track, lane); // (a synth voice on its way has no source yet: read again, it was never let land) // (a synth voice on its way has no source yet: read again, it was never let land)
}

bool Session::normalizeLane(int track, int lane) {
    if (track < 0 || track >= kNumTracks || lane < 0 || lane >= kDrumLanes || project.tracks[track].kind != TrackKind::Drums) return false;
    const LaneSound& sound = sounds_[track][lane];
    const std::shared_ptr<const Clip>& made = sound.fitted ? sound.fitted : sound.shaped;
    int gain = 0;
    if (!made || !normalGain(*made, gain)) return false;
    LaneEdit edit = project.tracks[track].laneEdit[lane];
    edit.gain = gain;
    setLaneEdit(track, lane, edit);
    return true;
}

bool Session::trimLaneSilence(int track, int lane) {
    if (track < 0 || track >= kNumTracks || lane < 0 || lane >= kDrumLanes || project.tracks[track].kind != TrackKind::Drums) return false;
    const LaneSound& sound = sounds_[track][lane];
    LaneEdit edit = project.tracks[track].laneEdit[lane];
    if (!sound.source || !silenceEnds(*sound.source, kSampleRate, edit.start, edit.end)) return false;
    setLaneEdit(track, lane, edit);
    return true;
}

// ---- files over WiFi --------------------------------------------------------------------

std::string Session::transferName() const {
    if (!transferOn() || !wifi_.here()) return "";
    const WifiStatus status = wifi_.now().status;
    if ((status.state != WifiState::Joined && status.state != WifiState::Hotspot) || status.hostname.empty()) return "";
    const std::string address = transferAddress();
    const std::size_t tail = address.find_first_of(":/"); // (no colon on port 80: from the number's slash)
    return status.hostname + (tail == std::string::npos ? "" : address.substr(tail));
}

bool Session::toggleTransfer(unsigned seed) {
    hotspotOwnsTransfer_ = false; // a hand on the WIFI PAGE: HOTSPOT owns nothing now (setHotspot says when it does)
    addressAsked_ = false;        // another port and PIN: the address is asked again at once
    if (transfer_.running()) {
        transfer_.stop();
        discardUpdate(); // an update nobody answered goes when WiFi is turned off
        wifi_.down();    // (our firmware: the radio off. On its own thread; nothing where there is no such program)
        return false;
    }
    if (folder_.empty() || sampleFolder_.empty()) return false; // nowhere for files to go
    const std::string chords = chordFolder_.empty() ? folder_ + "/../chords" : chordFolder_;
    // 80 if it binds (no port to type; needs root: our firmware), else 8080 if it is free, else whatever is.
    transfer_.setDesk(&designer_);
    if (!transfer_.hasLettering()) { // the pages' lettering: read from the card once, the first time the page goes on
        const std::vector<unsigned char> ttf = loadFontFile();
        transfer_.setLettering(std::string(ttf.begin(), ttf.end()));
    }
    transfer_.setBounceFolder(bounceFolder_);
    transfer_.setPresetFolder(presetFolder_); // (only read: BACK UP)
    transfer_.setOpenSong(songName_); // (and again from update() whenever it changes)
    toldOpenSong_ = songName_;
    const bool on = transfer_.start(sampleFolder_, folder_, chords, 80, seed) || transfer_.start(sampleFolder_, folder_, chords, 8080, seed) ||
                    transfer_.start(sampleFolder_, folder_, chords, 0, seed);
    if (on) std::printf("files over wifi: http://%s\n", transfer_.address().c_str()); // in the log too, for whoever is setting it up
    if (on) wifi_.up(); // (our firmware: the radio on, and a saved network joined by itself)
    return on;
}

bool Session::setHotspot(bool on, unsigned seed) {
    if (on) {
        const bool was = transferOn();
        if (!was && !toggleTransfer(seed)) return false; // nowhere for files to go: the radio stays off
        if (!transfer_.running()) return false;          // (a still: the page is only pretended on)
        if (!was) hotspotOwnsTransfer_ = true;
        wifi_.hotspot();
        return true;
    }
    if (hotspotOwnsTransfer_) {
        if (transferOn()) toggleTransfer(seed); // the radio off with it: down stops the hotspot too
    } else if (transferOn()) {
        wifi_.down();
        wifi_.up(); // back to joining (a saved network rejoins by itself)
    }
    return true;
}

// ---- updating Apotheca over WiFi ---------------------------------------------------------

void Session::useProgramFolder(const std::string& folder) {
    keepSettingsNow(); // (what is owed to the folder before)
    settingsKept_.clear(), volumeKept_.clear(); // what this one has is not known yet (loadSettings, loadVolume)
    programFolder_ = folder;
    transfer_.setProgramFolder(folder);
    // One that was sent but never answered, last time: it does not linger.
    std::remove((folder + "/apotheca.pending").c_str());
}

bool Session::acceptUpdate() {
    if (!updateWaiting_) return false;
    updateWaiting_ = false;
    if (std::rename((programFolder_ + "/apotheca.pending").c_str(), (programFolder_ + "/apotheca.new").c_str()) != 0) return false;
    updateReady_ = true;
    return true;
}

void Session::discardUpdate() {
    if (!updateWaiting_) return;
    updateWaiting_ = false;
    std::remove((programFolder_ + "/apotheca.pending").c_str());
}

void Session::startedFine() {
    if (!programFolder_.empty()) std::remove((programFolder_ + "/update-trying").c_str());
}

// ---- recording ------------------------------------------------------------------------

Session::Rec Session::toggleRecording(int track, int lane) {
    if (rec_ == Rec::Waiting || rec_ == Rec::Recording) {
        finishRecording();
        return rec_;
    }
    rec_ = Rec::Idle;
    lastRecorded_.clear();
    if (track < 0 || track >= kNumTracks || lane < 0 || lane >= kDrumLanes) return rec_;
    const TrackKind kind = project.tracks[track].kind;
    if (kind != TrackKind::Drums && !holdsRecording(kind)) return rec_;
    if (frozenLocked(track)) { say("UNFREEZE FIRST"); return rec_; }
    if (sampleFolder_.empty() || !input_ || !input_->start()) return rec_ = Rec::NoInput;
    recTrack_ = track;
    recLane_ = lane;
    recorder_.arm(kSampleRate);
    return rec_ = Rec::Waiting;
}

std::string Session::recordingLine() const {
    char text[64] = {};
    if (rec_ == Rec::Waiting) std::snprintf(text, sizeof text, "WAITING FOR SOUND...  L3 TO CANCEL");
    else if (rec_ == Rec::Recording) std::snprintf(text, sizeof text, "RECORDING  %.1f S OF %d  L3 TO STOP", static_cast<double>(recordSeconds()), static_cast<int>(Recorder::kMaxSeconds));
    return text;
}

void Session::finishRecording() {
    if (input_) input_->stop();
    rec_ = Rec::Idle;
    lastRecorded_.clear();
    const std::vector<float> take = recorder_.finish();
    if (take.empty()) return; // no sound came
    // Takes go in a folder of their own, so they do not pile up among everything else.
    mkdir(sampleFolder_.c_str(), 0755);
    mkdir((sampleFolder_ + "/" + kRecordedFolder).c_str(), 0755);
    std::string name;
    for (int number = 1; number < 10000; ++number) {
        name = std::string(kRecordedFolder) + "/rec " + std::to_string(number);
        if (!recordingThere(sampleFolder_, name)) break;
    }
    if (!writeWav(sampleFolder_ + "/" + name + ".wav", take, static_cast<int>(kSampleRate))) return;
    lastRecorded_ = name;
    if (holdsRecording(project.tracks[recTrack_].kind)) setTrackSample(recTrack_, name);
    else if (project.tracks[recTrack_].kind == TrackKind::Drums) setLaneSample(recTrack_, recLane_, name);
}

// A multisample's plan from the names alone (Session::ZonePlan): the files beside the picked one in `have` that
// spell notes (sampleNote), each round its own note, and the layers of a note (sampleLayer), each played by its
// share of the velocities, softest first. A file that spells no note but a layer, and is the picked one's name
// otherwise (sampleLayerStem), is a layer of the picked one's note. The picked one plays at its spelled note, or
// where ROOT says where it spells none (its root is 60, which ROOT moves as it moves the set). At most
// kMaxZoneNotes notes, the nearest to the picked one's; as many layers on each as kMaxZones leaves room for, up to
// kMaxLayers, spread from the softest to the loudest; the picked one always among them. multisampleOf and
// startLoadJob share it, so a pick plans the same set whichever way it is read.
std::string Session::multisampleFrom(const std::vector<std::string>& have, const std::string& folder) {
    // Played from the folder's note nearest middle C (a lower one first on a tie): the kept
    // window sits in the middle, where it is played, not off one end.
    std::string from;
    int nearest = -1;
    for (const std::string& name : have) {
        if (sampleFolderOf(name) != folder) continue;
        const int note = sampleNote(name);
        if (note < 0 || note > 127) continue;
        if (nearest < 0 || std::abs(note - 60) < std::abs(nearest - 60) || (std::abs(note - 60) == std::abs(nearest - 60) && note < nearest)) {
            nearest = note;
            from = name;
        }
    }
    return from;
}

std::string Session::multisampleCount(const ZonePlan& plan) {
    const int notes = static_cast<int>(plan.notes.size());
    int layers = 0;
    for (const std::vector<ZoneCandidate>& note : plan.notes)
        layers = static_cast<int>(note.size()) > layers ? static_cast<int>(note.size()) : layers;
    char text[32];
    if (layers > 1) std::snprintf(text, sizeof text, "%d NOTE%s, %d LAYERS", notes, notes == 1 ? "" : "S", layers);
    else std::snprintf(text, sizeof text, "%d NOTE%s", notes, notes == 1 ? "" : "S");
    return text;
}

Session::ZonePlan Session::planMultisample(const std::vector<std::string>& have, const std::string& name) {
    const std::string folder = sampleFolderOf(name), stem = sampleLayerStem(name);
    const int mainNote = sampleNote(name), mainRoot = mainNote >= 0 ? mainNote : 60;
    // A layer's place among a note's: its number; none spelled sits with MF (between SOFT and HARD).
    const auto layerOf = [](const std::string& n) {
        const int layer = sampleLayer(n);
        return layer >= 0 ? layer : 5;
    };
    std::vector<Session::ZoneCandidate> files{{name, mainRoot, layerOf(name)}}; // the picked one first: it wins a tie
    for (const std::string& one : have) {
        if (one == name || sampleFolderOf(one) != folder) continue;
        const int note = sampleNote(one);
        if (note >= 0 && note <= 127) files.push_back({one, note, layerOf(one)});
        else if (note < 0 && mainNote < 0 && sampleLayer(one) >= 0 && sampleLayerStem(one) == stem)
            files.push_back({one, mainRoot, layerOf(one)});
    }
    // By note, a note's layers softest first; one note and layer twice keeps the first (the picked one, else the
    // first by name).
    std::stable_sort(files.begin() + 1, files.end(), [](const Session::ZoneCandidate& a, const Session::ZoneCandidate& b) { return a.name < b.name; });
    std::stable_sort(files.begin(), files.end(), [](const Session::ZoneCandidate& a, const Session::ZoneCandidate& b) {
        return a.note != b.note ? a.note < b.note : a.layer < b.layer;
    });
    Session::ZonePlan plan;
    for (const Session::ZoneCandidate& c : files) {
        if (!plan.notes.empty() && plan.notes.back().front().note == c.note) {
            if (plan.notes.back().back().layer != c.layer) plan.notes.back().push_back(c); // (the picked one sorts first of a pair)
        } else {
            plan.notes.push_back({c});
        }
    }
    if (plan.notes.size() == 1 && plan.notes.front().size() == 1) return plan; // the picked one alone
    plan.single = false;
    // The nearest notes to the picked one's (a lower one first where two are as near), then by note again.
    std::stable_sort(plan.notes.begin(), plan.notes.end(), [&](const std::vector<Session::ZoneCandidate>& a, const std::vector<Session::ZoneCandidate>& b) {
        const int da = std::abs(a.front().note - mainRoot), db = std::abs(b.front().note - mainRoot);
        return da != db ? da < db : a.front().note < b.front().note;
    });
    if (plan.notes.size() > static_cast<std::size_t>(sampler::kMaxZoneNotes)) plan.notes.resize(sampler::kMaxZoneNotes);
    std::stable_sort(plan.notes.begin(), plan.notes.end(),
                     [](const std::vector<Session::ZoneCandidate>& a, const std::vector<Session::ZoneCandidate>& b) { return a.front().note < b.front().note; });
    int room = sampler::kMaxZones / static_cast<int>(plan.notes.size());
    room = room < 1 ? 1 : (room > sampler::kMaxLayers ? sampler::kMaxLayers : room);
    for (std::vector<Session::ZoneCandidate>& layers : plan.notes) {
        const int n = static_cast<int>(layers.size());
        if (n <= room) continue; // spread from the softest to the loudest, the picked one kept in place of the nearest to it
        std::vector<Session::ZoneCandidate> kept;
        for (int k = 0; k < room; ++k) kept.push_back(layers[static_cast<std::size_t>(room == 1 ? n - 1 : (k * (n - 1) + (room - 1) / 2) / (room - 1))]);
        for (int k = 0; k < n; ++k) {
            if (layers[static_cast<std::size_t>(k)].name != name) continue;
            std::size_t nearest = 0;
            for (std::size_t q = 1; q < kept.size(); ++q)
                if (std::abs(kept[q].layer - layers[static_cast<std::size_t>(k)].layer) < std::abs(kept[nearest].layer - layers[static_cast<std::size_t>(k)].layer)) nearest = q;
            kept[nearest] = layers[static_cast<std::size_t>(k)];
        }
        layers = std::move(kept);
    }
    return plan;
}

namespace {
// A note's zones read (softest first) into the set, an even share of the velocities each.
void pushNoteZones(sampler::SampleZoneSet& set, std::vector<sampler::SampleZone>& read) {
    for (std::size_t k = 0; k < read.size(); ++k) {
        read[k].top = k + 1 == read.size() ? 1.f : static_cast<float>(k + 1) / static_cast<float>(read.size());
        set.zones.push_back(std::move(read[k]));
    }
}

// Each note's keys reach halfway to its neighbours'; its layers share them.
void finishZones(sampler::SampleZoneSet& set) {
    std::vector<int> roots;
    for (const sampler::SampleZone& z : set.zones)
        if (roots.empty() || roots.back() != z.root) roots.push_back(z.root);
    for (sampler::SampleZone& z : set.zones) {
        const std::size_t i = static_cast<std::size_t>(std::find(roots.begin(), roots.end(), z.root) - roots.begin());
        z.lo = i == 0 ? 0 : (roots[i - 1] + z.root) / 2 + 1;
        z.hi = i + 1 == roots.size() ? 127 : (z.root + roots[i + 1]) / 2;
    }
}
} // namespace

// A multisample (sampler.hpp): the picked file's set from its plan (planMultisample), read here. Null where that
// is the picked one alone; else `main` has been moved into it.
std::unique_ptr<sampler::SampleZoneSet> Session::multisampleOf(const std::string& name, Clip& main) {
    const ZonePlan plan = planMultisample(sampleNames(), name);
    if (plan.single) return nullptr; // the picked one alone
    std::unique_ptr<sampler::SampleZoneSet> set(new sampler::SampleZoneSet);
    // THE MEMORY GUARD: each other note's file asked before it is read; one that does not fit is left out, as one
    // that will not read is, and the notes left out are said once ("NO MEMORY: 5 NOT LOADED").
    LoadAll all(*this);
    building_ = bytesOf(main); // (held meanwhile, as the notes read: recordingBytes counts them)
    struct Built { // ...until they are the engine's, or let go
        long long& bytes;
        ~Built() { bytes = 0; }
    } built{building_};
    for (const std::vector<ZoneCandidate>& layers : plan.notes) {
        std::vector<sampler::SampleZone> read;
        for (const ZoneCandidate& c : layers) {
            Clip data;
            WavSize file;
            if (c.name == name) data = std::move(main); // (given back below if it ends up alone)
            else if (recordingSize(c.name, file) && !roomFor(static_cast<long long>(file.readingBytes() + file.clipBytes()))) continue; // no memory: left out
            else if (!readRecording(sampleFolder_, c.name, data) || data.empty()) continue; // gone or broken: skipped
            else building_ += bytesOf(data);
            read.push_back(sampler::SampleZone());
            if (data.stereo()) read.back().right = std::move(data.right); // STEREO: each note as its file has it
            read.back().data = std::move(data.left());
            read.back().root = c.note;
            read.back().name = c.name;
        }
        pushNoteZones(*set, read);
    }
    if (set->zones.size() < 2) { // one after all (nothing readable beside it): the picked one alone, given back
        if (!set->zones.empty()) main = Clip(std::move(set->zones.front().data), std::move(set->zones.front().right));
        return nullptr;
    }
    finishZones(*set);
    return set;
}

// A sampler track's recording, read from its file and handed to the engine.
// A multisample: where the files beside it spell notes in their names, they
// play too, each round its own note (sampler.hpp); the song still names only
// the one picked, and the set is found again whenever it is read.
void Session::loadTrackSample(int track) {
    markStep();
    LaneSound& sound = sounds_[track][0];
    const unsigned version = sound.version + 1;
    sound = LaneSound();
    sound.version = version;
    const char* name = project.tracks[track].sample;
    if (!name[0]) {
        engine.setTrackSample(track, nullptr);
        return;
    }
    // THE MEMORY GUARD: what it will take, from its file's header (as one recording EDIT works on: a CLOUD's or a
    // multisample's picked file takes less; a multisample's other notes are asked one by one, multisampleOf; a
    // MORPH's: the file and its own table, morphNeeds).
    WavSize file;
    const bool isMorph = project.tracks[track].kind == TrackKind::Morph;
    if (recordingSize(name, file) && !roomFor(isMorph ? morphNeeds(file) : loadNeeds(file, project.tracks[track].samplerEdit, 0))) {
        unloadLane(track, 0); // NOT LOADED: the song keeps the name
        return;
    }
    Clip main;
    if (sampleFolder_.empty() || !readRecording(sampleFolder_, name, main) || main.empty()) {
        sound.missing = true;
        engine.setTrackSample(track, nullptr);
        return;
    }
    sound.seconds = static_cast<float>(main.size()) / kSampleRate;
    outlineOf(main, sound.peaks);
    if (project.tracks[track].kind == TrackKind::Sampler) {
        std::unique_ptr<sampler::SampleZoneSet> set = multisampleOf(name, main);
        if (set) {
            sound.zones = static_cast<int>(set->zones.size());
            sound.layers = 1;
            for (std::size_t i = 0, run = 1; i < set->zones.size(); ++i) {
                run = i > 0 && set->zones[i].root == set->zones[i - 1].root ? run + 1 : 1;
                if (static_cast<int>(run) > sound.layers) sound.layers = static_cast<int>(run);
            }
            zoneViewsOf(*set, sound.zoneViews);
            engine.setTrackZones(track, std::move(set));
            return;
        }
    }
    if (project.tracks[track].kind == TrackKind::Sampler) {
        // One recording: EDIT works on it (S4). Kept as it came off the card, and made from that.
        sound.recording = sound.source = std::make_shared<const Clip>(std::move(main));
        sound.sourceSeconds = sound.seconds;
        sound.sourcePeaks = sound.peaks;
        shapeSampler(track);
        return;
    }
    if (isMorph) { // MORPH: kept here, its own table made from it on a helper thread (keepTables); the engine never plays it
        sound.recording = std::make_shared<const Clip>(std::move(main));
        sound.sourceSeconds = sound.seconds;
        return;
    }
    std::unique_ptr<SampleData> data(new SampleData); // (a CLOUD: the file as it is, stereo or not)
    if (main.stereo()) data->right = std::move(main.right);
    data->data = std::move(main.left());
    engine.setTrackSample(track, std::move(data));
}

// ---- MORPH's own table (batch 6; wavetable-plan.md section 2) ---------------------------------------------------
// The track's recording, START to END, cut into 64 frames (OwnTable::make, about 40 ms for 20 s on the desk, a guess of
// half a second on the handheld): made on a thread of its own, never the app's or the audio thread, whenever a MORPH
// track is on OWN with its recording read and its table is not the one for that recording, START and END. The engine
// is handed it whole (Engine::setTrackTable) and the old one comes back through its trash. Until it lands the track
// plays what it had (the table before, or ANALOG). Polled each frame, so a pick, a song opened, undo, a preset, START
// or END turned all come the same way.

long long Session::morphNeeds(const WavSize& file) {
    return static_cast<long long>(file.readingBytes() + file.clipBytes()) + OwnTable::bytesOfOne();
}

bool Session::tableWanted(int track, OwnWant& want) const {
    const TrackData& t = project.tracks[track];
    const LaneSound& sound = sounds_[track][0];
    if (t.kind != TrackKind::Morph || !sound.recording) return false;
    const int* v = t.morph.value;
    if (v[morph::TableA] != morph::kOwnTable && morph::tableOfB(v[morph::TableB]) != morph::kOwnTable) return false;
    want.version = sound.version;
    want.start = v[morph::Start];
    want.end = v[morph::End];
    want.any = true;
    return true;
}

void Session::startTableJob(int track, const OwnWant& want) {
    tableJobs_[track].reset(new TableJob);
    TableJob* job = tableJobs_[track].get();
    job->track = track;
    job->want = want;
    job->in = sounds_[track][0].recording;
    job->thread = std::thread([job] {
        const Clip& clip = *job->in;
        job->out = OwnTable::make(clip.data(), clip.stereo() ? clip.right.data() : nullptr, static_cast<long>(clip.size()), job->want.start, job->want.end);
        if (job->out) { // the picture's outline, every frame at kOwnOutlinePoints points (made here: 16 000 reads)
            const int frames = job->out->frames();
            job->outline.resize(static_cast<std::size_t>(frames) * kOwnOutlinePoints);
            for (int f = 0; f < frames; ++f)
                for (int i = 0; i < kOwnOutlinePoints; ++i)
                    job->outline[static_cast<std::size_t>(f) * kOwnOutlinePoints + i] = job->out->read(f, static_cast<double>(i) / kOwnOutlinePoints);
        }
        job->done.store(true);
    });
}

void Session::keepTables(bool wait) {
    for (auto it = leftTables_.begin(); it != leftTables_.end();) { // handed off: joined once done, never installed
        if (!wait && !(*it)->done.load()) {
            ++it;
            continue;
        }
        if ((*it)->thread.joinable()) (*it)->thread.join();
        it = leftTables_.erase(it);
    }
    for (int track = 0; track < kNumTracks; ++track) {
        OwnWant want;
        const bool wanted = tableWanted(track, want);
        std::unique_ptr<TableJob>& job = tableJobs_[track];
        if (job && (wait || job->done.load())) {
            job->thread.join();
            LaneSound& sound = sounds_[track][0];
            if (wanted && job->want == want && job->out) { // still what the track wants: into the engine
                sound.ownFrames = job->out->frames();
                if (engine.setTrackTable(track, std::move(job->out))) {
                    sound.ownOutline = std::move(job->outline);
                    sound.ownNoMemory = false;
                    engineHasTable_[track] = true;
                } else {
                    ownMade_[track] = OwnWant(); // (the queue full: asked again next frame)
                }
            } else {
                ownMade_[track] = OwnWant(); // what it was made for has changed: the newer is started below
            }
            job.reset();
        }
        if (!wanted) {
            // No recording (none, gone, not loaded): the table goes with it, and OWN plays ANALOG. A recording with
            // OWN off keeps its table (OWN turned on again plays at once).
            if (project.tracks[track].kind == TrackKind::Morph && !sounds_[track][0].recording && engineHasTable_[track]) {
                engine.setTrackTable(track, nullptr);
                engineHasTable_[track] = false;
                sounds_[track][0].ownOutline.clear();
            }
            if (!sounds_[track][0].recording) ownMade_[track] = OwnWant();
            continue;
        }
        if (job || ownMade_[track] == want) continue; // being made, made, or refused for this very want
        if (!roomFor(OwnTable::bytesOfOne())) { // THE MEMORY GUARD: OWN plays what it had (ANALOG at first)
            ownMade_[track] = want;
            sounds_[track][0].ownNoMemory = true;
            continue;
        }
        ownMade_[track] = want;
        startTableJob(track, want);
        if (wait) --track; // (a bounce, a test: made and handed in before going on)
    }
}

void Session::dropTables() {
    for (int track = 0; track < kNumTracks; ++track) {
        if (tableJobs_[track]) leftTables_.push_back(std::move(tableJobs_[track]));
        ownMade_[track] = OwnWant();
        engineHasTable_[track] = false; // (sendSong takes every instrument away: its table with it)
    }
}

void Session::ownTableOn(int track) {
    if (track < 0 || track >= kNumTracks || project.tracks[track].kind != TrackKind::Morph || !project.tracks[track].sample[0]) return;
    const int* v = project.tracks[track].morph.value;
    if (v[morph::TableA] == morph::kOwnTable || morph::tableOfB(v[morph::TableB]) == morph::kOwnTable) return;
    setSynthSetting(track, morph::TableA, morph::kOwnTable);
}

void Session::shapeSampler(int track) {
    LaneSound& sound = sounds_[track][0];
    if (!sound.source) return;
    const LaneEdit& edit = project.tracks[track].samplerEdit;
    sound.shaped = edit.shapes() ? std::make_shared<const Clip>(makeShape(*sound.source, edit, kSampleRate)) : sound.source;
    installSampler(track);
}

void Session::installSampler(int track) {
    LaneSound& sound = sounds_[track][0];
    if (!sound.shaped) return;
    const LaneEdit& edit = project.tracks[track].samplerEdit;
    std::unique_ptr<SampleData> data(new SampleData);
    if (edit.levelAtRest()) {
        data->data = sound.shaped->left(); // the file as it is, to the bit (MONO alone: its sides mixed)
        if (sound.shaped->stereo()) data->right = sound.shaped->right;
    } else {
        Clip level;
        makeLevel(*sound.shaped, edit, kSampleRate, level);
        if (level.stereo()) data->right = std::move(level.right);
        data->data = std::move(level.left());
    }
    sound.seconds = static_cast<float>(data->data.size()) / kSampleRate;
    outlineOf(*data, sound.peaks);
    engine.setTrackSample(track, std::move(data));
}

bool Session::samplerEdits(int track) const {
    return track >= 0 && track < kNumTracks && project.tracks[track].kind == TrackKind::Sampler && sounds_[track][0].source != nullptr;
}

void Session::setSamplerEdit(int track, const LaneEdit& wanted) {
    if (track < 0 || track >= kNumTracks || project.tracks[track].kind != TrackKind::Sampler) return;
    LaneEdit& edit = project.tracks[track].samplerEdit;
    LaneEdit now = laneEditHeld(wanted, sounds_[track][0].sourceSeconds);
    now.pitch = now.fine = 0; // (the page's PITCH and TUNE do that)
    const LaneEdit was = edit;
    if (now == was) return;
    edit = now;
    LaneEdit shapeWas = was, shapeNow = now; // what is cut or turned round: made again
    shapeWas.gain = shapeNow.gain = shapeWas.fadeIn = shapeNow.fadeIn = shapeWas.fadeOut = shapeNow.fadeOut = 0;
    // THE MEMORY GUARD, as a lane's EDIT (setLaneEdit).
    const LaneSound& sound = sounds_[track][0];
    if (sound.source) {
        Make make;
        make.source = make.fit = false;
        make.shape = shapeWas != shapeNow;
        const Clip& from = make.shape ? *sound.source : (sound.shaped ? *sound.shaped : *sound.source);
        LaneEdit level = now;
        if (!make.shape) level.start = 0, level.end = kEditUnits, level.reverse = false, level.mono = false; // (on what is made: no shape again)
        if (!roomFor(laneNeeds(from.size(), from.stereo() ? 2 : 1, level, 0, make))) {
            if (!keepNames_) {
                edit = was;
                return;
            }
            unloadLane(track, 0);
            return;
        }
    }
    if (shapeWas != shapeNow) shapeSampler(track);
    else installSampler(track); // the fades and GAIN alone: on what is made already
    ++sounds_[track][0].version; // (its picture changed: the designer page draws it again)
}

bool Session::normalizeSampler(int track) {
    if (!samplerEdits(track)) return false;
    const LaneSound& sound = sounds_[track][0];
    int gain = 0;
    if (!sound.shaped || !normalGain(*sound.shaped, gain)) return false;
    LaneEdit edit = project.tracks[track].samplerEdit;
    edit.gain = gain;
    setSamplerEdit(track, edit);
    return true;
}

bool Session::trimSamplerSilence(int track) {
    if (!samplerEdits(track)) return false;
    LaneEdit edit = project.tracks[track].samplerEdit;
    if (!silenceEnds(*sounds_[track][0].source, kSampleRate, edit.start, edit.end)) return false;
    setSamplerEdit(track, edit);
    return true;
}

bool Session::putPresetRecording(int track, const std::string& name) {
    if (track < 0 || track >= kNumTracks || !holdsRecording(project.tracks[track].kind) || !sampleNameOk(name)) return false;
    if (name == project.tracks[track].sample) return true;
    std::string found;
    int alike = 0;
    for (const std::string& have : sampleNames()) {
        if (have == name) {
            found = have;
            alike = 1;
            break;
        }
        if (sampleLabel(have) == sampleLabel(name) && ++alike == 1) found = have;
    }
    if (alike != 1) { // none, or two of its base name: never a guess
        say("RECORDING NOT FOUND");
        return false;
    }
    setTrackSample(track, found);
    return true;
}

// Another note of the multisample the track already plays: is it the same set? It is where both spell notes, are in
// one folder, and every note file of that folder is in the set (no more notes than kMaxZoneNotes, no note with more
// layers than it is given room for): multisampleOf then builds the very same set, whichever note is picked.
bool Session::sameMultisample(int track, const std::string& name) const {
    const TrackData& t = project.tracks[track];
    const LaneSound& now = sounds_[track][0];
    if (now.zones <= 0 || now.missing || now.noMemory || !t.sample[0]) return false;
    const std::string was = t.sample, folder = sampleFolderOf(name);
    if (sampleFolderOf(was) != folder || sampleNote(was) < 0 || sampleNote(name) < 0) return false;
    std::map<int, int> layers; // note -> its files
    for (const std::string& have : sampleNames())
        if (sampleFolderOf(have) == folder) {
            const int note = sampleNote(have);
            if (note >= 0 && note <= 127) ++layers[note];
        }
    const int notes = static_cast<int>(layers.size());
    if (notes > sampler::kMaxZoneNotes || notes == 0) return false;
    int room = sampler::kMaxZones / notes;
    room = room > sampler::kMaxLayers ? sampler::kMaxLayers : room;
    for (const auto& note : layers)
        if (note.second > room) return false;
    return true;
}

void Session::startLoadJob(int track, const std::string& name, ZonePlan plan) {
    // A newer pick wins: the stale result is dropped, never installed (its thread stops after its file).
    if (loadJob_) {
        loadJob_->dropped.store(true);
        leftLoads_.push_back(std::move(loadJob_));
    }
    LaneSound& sound = sounds_[track][0];
    ++sound.version; // the track plays what it had until the sound lands (its sound is untouched)
    std::snprintf(project.tracks[track].sample, sizeof project.tracks[track].sample, "%s", name.c_str());
    // Another recording: EDIT's START and END were parts of the last one, and go back to the whole; the rest stay
    // (a lane's rule). One step of undo with the name, as a lane's.
    project.tracks[track].samplerEdit.start = 0;
    project.tracks[track].samplerEdit.end = kEditUnits;
    // THE MEMORY GUARD, as multisampleOf asks them: each other note's file asked before it is read; one that does
    // not fit is left out of the plan, said once at the end ("NO MEMORY: 5 NOT LOADED"). The job is made first, so
    // each ask sees the notes approved so far (its bytes, counted by recordingBytes), as multisampleOf's see what
    // it has read (building_); counted is each note's clip, the ask holding room for its read's transient bytes too.
    loadJob_.reset(new LoadJob);
    LoadJob* job = loadJob_.get();
    job->track = track;
    job->version = sound.version;
    job->name = name;
    job->folder = sampleFolder_;
    job->began = now_ != 0 ? now_ : 1; // (the mark's wait starts now)
    job->held = &holdLoads_;
    LoadAll all(*this);
    WavSize main;
    if (recordingSize(name, main)) job->bytes += static_cast<long long>(main.clipBytes());
    for (std::vector<ZoneCandidate>& layers : plan.notes) {
        std::vector<ZoneCandidate> kept;
        for (const ZoneCandidate& c : layers) {
            if (c.name == name) { // the picked one: asked already, setTrackSample
                kept.push_back(c);
                continue;
            }
            WavSize file;
            const bool sized = recordingSize(c.name, file);
            if (sized && !roomFor(static_cast<long long>(file.readingBytes() + file.clipBytes()))) continue; // no memory: left out
            if (sized) job->bytes += static_cast<long long>(file.clipBytes());
            kept.push_back(c);
        }
        layers = std::move(kept);
    }
    plan.notes.erase(std::remove_if(plan.notes.begin(), plan.notes.end(),
                                    [](const std::vector<ZoneCandidate>& layers) { return layers.empty(); }),
                     plan.notes.end());
    job->plan = std::move(plan);
    job->filesTotal = 1; // the picked one, then each other note's file (the picked one among them is that same read)
    for (const std::vector<ZoneCandidate>& layers : job->plan.notes)
        for (const ZoneCandidate& c : layers) job->filesTotal += c.name != name;
    job->thread = std::thread([job] {
        Clip main;
        if (!readRecording(job->folder, job->name, main) || main.empty()) { // gone or broken: missing
            job->missing = true;
            job->done.store(true);
            return;
        }
        ++job->filesDone;
        job->seconds = static_cast<float>(main.size()) / kSampleRate;
        outlineOf(main, job->peaks);
        std::unique_ptr<sampler::SampleZoneSet> set(new sampler::SampleZoneSet);
        for (const std::vector<Session::ZoneCandidate>& layers : job->plan.notes) {
            std::vector<sampler::SampleZone> read;
            for (const Session::ZoneCandidate& c : layers) {
                if (job->dropped.load()) { // handed off meanwhile: wanted no more, stop reading
                    job->done.store(true);
                    return;
                }
                Clip data;
                if (c.name == job->name) data = std::move(main); // (given back below if it ends up alone)
                else {
                    const bool ok = readRecording(job->folder, c.name, data) && !data.empty();
                    ++job->filesDone;
                    if (!ok) continue; // gone or broken: skipped
                }
                read.push_back(sampler::SampleZone());
                if (data.stereo()) read.back().right = std::move(data.right); // STEREO: each note as its file has it
                read.back().data = std::move(data.left());
                read.back().root = c.note;
                read.back().name = c.name;
            }
            pushNoteZones(*set, read);
        }
        if (set->zones.size() < 2) { // one after all (nothing readable beside it): the picked one alone
            if (!set->zones.empty()) job->single = Clip(std::move(set->zones.front().data), std::move(set->zones.front().right));
        } else {
            finishZones(*set);
            zoneViewsOf(*set, job->views);
            job->set = std::move(set);
        }
        while (job->held && job->held->load() && !job->dropped.load()) std::this_thread::sleep_for(std::chrono::milliseconds(2)); // (holdLoads)
        job->done.store(true);
    });
}

void Session::collectLoadJob(bool wait) {
    if (!loadJob_ || (!wait && !loadJob_->done.load())) return;
    loadJob_->thread.join();
    const int track = loadJob_->track;
    LaneSound& sound = sounds_[track][0];
    // Installed only while the track still wants it: the pick's version, kind and name. A newer pick, an undo, a
    // song sent again, another kind or no track there any more (sendSong makes every sound again): dropped.
    if (sound.version == loadJob_->version && project.tracks[track].kind == TrackKind::Sampler && loadJob_->name == project.tracks[track].sample) {
        const unsigned version = sound.version + 1; // the sound changes again here (the designer page's pictures follow the version)
        sound = LaneSound();
        sound.version = version;
        if (loadJob_->missing) {
            sound.missing = true;
            engine.setTrackSample(track, nullptr);
        } else if (loadJob_->set) {
            sound.seconds = loadJob_->seconds;
            sound.peaks = std::move(loadJob_->peaks);
            sound.zoneViews = std::move(loadJob_->views);
            sound.zones = static_cast<int>(loadJob_->set->zones.size());
            sound.layers = 1;
            for (std::size_t i = 0, run = 1; i < loadJob_->set->zones.size(); ++i) {
                run = i > 0 && loadJob_->set->zones[i].root == loadJob_->set->zones[i - 1].root ? run + 1 : 1;
                if (static_cast<int>(run) > sound.layers) sound.layers = static_cast<int>(run);
            }
            engine.setTrackZones(track, std::move(loadJob_->set));
        } else { // the set collapsed to the picked one alone: as one recording (loadTrackSample)
            sound.recording = sound.source = std::make_shared<const Clip>(std::move(loadJob_->single));
            sound.sourceSeconds = loadJob_->seconds;
            sound.sourcePeaks = std::move(loadJob_->peaks);
            shapeSampler(track);
        }
    }
    loadJob_.reset();
}

void Session::reapLoads(bool wait) {
    for (auto it = leftLoads_.begin(); it != leftLoads_.end();) {
        if (!wait && !(*it)->done.load()) {
            ++it;
            continue;
        }
        if ((*it)->thread.joinable()) (*it)->thread.join();
        it = leftLoads_.erase(it);
    }
}

void Session::setTrackSample(int track, const std::string& name) {
    if (track < 0 || track >= kNumTracks || !holdsRecording(project.tracks[track].kind)) return;
    if (frozenLocked(track)) { say("UNFREEZE FIRST"); return; }
    // Stepping through the notes of the multisample already on (the list's cursor, one note after another): the set
    // is the same, so nothing is read or freed again; only the picked note changes (it is what is previewed, at its
    // own note: samplerHearKey). It was read whole, every note, and the last set freed, on every step, on the app
    // thread: 3 s with no frame and no button on the handheld for a 12-note stereo set, twice in a row, and the
    // system stuck after (owner, 2026-11-29: crash.txt, multisampleOf / readWav, then collectGarbage / free).
    // Not while a set is read for the track: the sound is what was picked before it, not the set this step is
    // one of, so a rename alone would strand it (the read dropped for its name); the step starts its own read.
    if (!keepNames_ && !name.empty() && name != project.tracks[track].sample && project.tracks[track].kind == TrackKind::Sampler &&
        !trackLoading(track) && sameMultisample(track, name)) {
        std::snprintf(project.tracks[track].sample, sizeof project.tracks[track].sample, "%s", name.c_str());
        // The picture follows the picked note: its zone's, kept when the set was built (no file read).
        // A note with no zone (left out for memory, unreadable) keeps the picture it had.
        LaneSound& sound = sounds_[track][0];
        for (const ZoneView& view : sound.zoneViews)
            if (view.name == name) {
                sound.peaks = view.peaks;
                sound.seconds = view.seconds;
                break; // the set plays on: no version (nothing read or freed again)
            }
        return;
    }
    // THE MEMORY GUARD, as a lane's (setLaneSample): a pick that would not fit changes nothing. (MORPH's: the file
    // and its own table.)
    if (!keepNames_ && !name.empty() && name != project.tracks[track].sample) {
        LaneEdit edit = project.tracks[track].samplerEdit;
        edit.start = 0;
        edit.end = kEditUnits;
        WavSize file;
        const long long need = project.tracks[track].kind == TrackKind::Morph ? (recordingSize(name, file) ? morphNeeds(file) : 0) : (recordingSize(name, file) ? loadNeeds(file, edit, 0) : 0);
        if (need > 0 && !roomFor(need, heldBy(track, 0))) return;
    }
    // A recording picked outside a LoadAll (the list, the SOUND stepping, a preset, B putting the old sound
    // back): read off the app thread, one file or a set (a cold card reads a single note in some 250 ms on the
    // handheld: multisampleOf / readWav, crash.txt). The name is on at once; the track plays what it had until
    // the sound lands whole. (A song opened or sent again, undo and a file found keep reading in place: the song
    // is whole when they return. A CLOUD reads in place too: it takes no multisample.)
    if (keepNames_ == 0 && project.tracks[track].kind == TrackKind::Sampler && !name.empty() && name != project.tracks[track].sample) {
        startLoadJob(track, name, planMultisample(sampleNames(), name));
        return;
    }
    std::snprintf(project.tracks[track].sample, sizeof project.tracks[track].sample, "%s", name.c_str());
    // Another recording: EDIT's START and END were parts of the last one, and go back to the whole; the rest stay
    // (a lane's rule). One step of undo with the name, as a lane's.
    project.tracks[track].samplerEdit.start = 0;
    project.tracks[track].samplerEdit.end = kEditUnits;
    loadTrackSample(track);
}

void Session::setSamplerSetting(int track, int id, int value) {
    if (track < 0 || track >= kNumTracks || id < 0 || id >= sampler::kSettings || project.tracks[track].kind != TrackKind::Sampler) return;
    if (frozenLocked(track)) { say("UNFREEZE FIRST"); return; }
    value = value < sampler::settingMin(id) ? sampler::settingMin(id) : (value > sampler::settingMax(id) ? sampler::settingMax(id) : value);
    if (value == project.tracks[track].sampler[id]) return;
    project.tracks[track].sampler[id] = value;
    Command c;
    c.type = Command::SetSetting;
    c.track = track;
    c.a = id;
    c.b = value;
    engine.send(c);
}

std::string Session::catchLastBar(int track, int lane) {
    if (sampleFolder_.empty() || track < 0 || track >= kNumTracks || lane < 0 || lane >= kDrumLanes) return "";
    const bool sampler = holdsRecording(project.tracks[track].kind); // its one recording; the lane does not matter
    if (!sampler && project.tracks[track].kind != TrackKind::Drums) return "";
    const int from = catchFrom();
    const Engine::Caught caught = engine.lastBars(catchBars_, from);
    caughtBars_ = caught.bars, caughtFrom_ = from;
    // One track with no whole bar heard since it was chosen: what there is is only that since (a step, or half a
    // bar), not a bar; caught, it was fitted to a step or two and said as a bar (review fix, 2026-11-25). Nothing,
    // and the line says to let a bar go by. (The mix is always heard: no whole bar there is a bar's worth, as ever.)
    caughtNoBar_ = from >= 0 && caught.bars == 0;
    if (caughtNoBar_) return "";
    Clip bar(caught.sound, caught.right); // STEREO: both sides, as heard (a WAV of two channels), even where they are
                                          // the same (owner, 2026-11-28: every catch stereo; it was one channel then)
    const int barSteps = caught.steps;
    float peak = 0.f;
    for (float v : bar) peak = std::fabs(v) > peak ? std::fabs(v) : peak;
    for (float v : bar.right) peak = std::fabs(v) > peak ? std::fabs(v) : peak;
    if (peak < 1e-4f) return ""; // nothing was playing
    // Catches go in a folder of their own, so they do not pile up among everything else.
    mkdir(sampleFolder_.c_str(), 0755); // fine if it is already there
    mkdir((sampleFolder_ + "/" + kCatchFolder).c_str(), 0755);
    std::string name;
    for (int number = 1; number < 10000; ++number) {
        name = std::string(kCatchFolder) + "/catch " + std::to_string(number);
        if (!recordingThere(sampleFolder_, name)) break;
    }
    if (!writeWav(sampleFolder_ + "/" + name + ".wav", bar, static_cast<int>(kSampleRate))) return "";
    if (sampler) {
        setTrackSample(track, name);
    } else {
        setLaneSample(track, lane, name);
        setLaneFit(track, lane, barSteps); // it is its bars' steps long (12 a bar in 3/4: review 2026-11-23, it was always 16), and stays so when the tempo moves
    }
    return name;
}

void Session::stepCatchBars(int by) {
    static const int stops[3] = {1, 2, 4};
    int at = catchBars_ >= 4 ? 2 : catchBars_ - 1;
    at += by > 0 ? 1 : (by < 0 ? -1 : 0);
    catchBars_ = stops[at < 0 ? 0 : (at > 2 ? 2 : at)];
}

void Session::stepCatchFrom(int by) {
    const int to = catchFrom() + (by > 0 ? 1 : (by < 0 ? -1 : 0));
    catchFrom_ = to < -1 ? -1 : (to >= project.trackCount() ? project.trackCount() - 1 : to);
    engine.setCatchTrack(catchFrom()); // (and every frame, update)
}

namespace {
// "breaks/amen" and 2: "breaks/amen 2", its name cut where the whole would not be a name (sampleNameOk: under 64).
std::string numbered(const std::string& folder, std::string stem, int number, const std::string& after = "") {
    const std::string tail = " " + std::to_string(number) + after, head = folder.empty() ? "" : folder + "/";
    const std::size_t room = static_cast<std::size_t>(kSampleNameRoom - 1) - head.size() - tail.size();
    if (stem.size() > room) stem.resize(room);
    while (!stem.empty() && stem.back() == ' ') stem.pop_back();
    return head + (stem.empty() ? "sound" : stem) + tail;
}
}

Session::SaveSound Session::saveLaneSound(int track, int lane, float start, float part, std::string& name) {
    name.clear();
    if (sampleFolder_.empty() || track < 0 || track >= kNumTracks || lane < 0 || lane >= kDrumLanes || project.tracks[track].kind != TrackKind::Drums) return SaveSound::Failed;
    readyLane(track, lane);
    const TrackData& t = project.tracks[track];
    const LaneSound& sound = sounds_[track][lane];
    if (sound.missing) return SaveSound::Missing;
    // What the engine plays is still on its way (a shape or a voice on the helper thread, a FIT for this tempo or
    // this length not made yet): saved now, it would be what the lane played before.
    const int fit = t.laneFit[lane];
    const bool fitOwed = sound.recording && fit > 0 && (!sound.fitted || sound.fittedTempo != project.tempo || sound.fittedSteps != fit);
    if (sound.waiting || sound.shaping || sound.making || fitOwed) return SaveSound::Making;
    const std::shared_ptr<const Clip>& made = sound.fitted ? sound.fitted : sound.shaped;
    if (!made || made->empty()) return SaveSound::Failed;
    // As installLane hands it to the engine: at rest the sound itself (the built-in drum's is the kit's), else
    // with its fades, GAIN and guard. STEREO: as it plays, two sides or one (MONO mixed).
    Clip plays;
    if (t.laneEdit[lane].levelAtRest()) plays = *made;
    else makeLevel(*made, t.laneEdit[lane], kSampleRate, plays);
    // A part of it, as DrumMachine::trigger takes one: from start * length, part * length long.
    const int length = static_cast<int>(plays.size());
    if (!(start > 0.f)) start = 0.f;
    const int from = start < 1.f ? static_cast<int>(start * static_cast<float>(length)) : length;
    int end = part > 0.f && part < 1.f ? from + static_cast<int>(part * static_cast<float>(length)) : length;
    if (end > length) end = length;
    if (from >= end) return SaveSound::Failed;
    Clip out(std::vector<float>(plays.begin() + from, plays.begin() + end),
             plays.stereo() ? std::vector<float>(plays.right.begin() + from, plays.right.begin() + end) : std::vector<float>());
    if (end < length) { // cut short: it ends with the quick fade the engine ends a part with, so the file never clicks
        const int fade = std::min(static_cast<int>(kEdgeMs * kSampleRate / 1000.f), static_cast<int>(out.size()));
        for (int i = 0; i < fade; ++i) {
            const float g = static_cast<float>(i) / static_cast<float>(fade);
            out[out.size() - 1 - static_cast<std::size_t>(i)] *= g;
            if (out.stereo()) out.right[out.size() - 1 - static_cast<std::size_t>(i)] *= g;
        }
    }
    // Its name: after its source, in its folder; a voice or the built-in drum in the samples folder.
    std::string folder, stem;
    if (t.laneSample[lane][0]) folder = sampleFolderOf(t.laneSample[lane]), stem = sampleLabel(t.laneSample[lane]);
    else stem = t.laneSynth[lane].on() ? drumsynth::modelName(t.laneSynth[lane].model) : DrumKit::laneName(lane);
    for (char& c : stem) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c); // (a model's or a drum's name is in capitals)
    std::vector<std::string> taken = sampleNames(); // capitals not counted: a card may not tell them apart
    for (std::string& have : taken) have = lowered(have);
    for (int number = 1; number < 10000; ++number) {
        const std::string candidate = numbered(folder, stem, number);
        if (!sampleNameOk(candidate) || recordingThere(sampleFolder_, candidate)) continue;
        if (std::find(taken.begin(), taken.end(), lowered(candidate)) != taken.end()) continue;
        if (!writeWav(sampleFolder_ + "/" + candidate + ".wav", out, static_cast<int>(kSampleRate))) return SaveSound::Failed;
        name = candidate;
        return SaveSound::Saved;
    }
    return SaveSound::Failed;
}

std::string Session::freeSampleName(const std::string& folder, const std::string& stem, const std::string& after) const {
    if (sampleFolder_.empty()) return "";
    std::vector<std::string> taken = sampleNames(); // capitals not counted: a card may not tell them apart
    for (std::string& have : taken) have = lowered(have);
    for (int number = 1; number < 10000; ++number) {
        const std::string candidate = numbered(folder, lowered(stem), number, after);
        if (!sampleNameOk(candidate) || recordingThere(sampleFolder_, candidate)) continue;
        if (std::find(taken.begin(), taken.end(), lowered(candidate)) != taken.end()) continue;
        // With something after the number (a bounce's " take 2"), the number is the track's count of them: one
        // that any "drums 1" or "drums 1 take ..." has is taken, whichever take ("drums 1 take 1", "drums 2 take 2").
        if (!after.empty()) {
            const std::string plain = lowered(candidate.substr(0, candidate.size() - after.size()));
            bool used = recordingThere(sampleFolder_, plain);
            for (const std::string& have : taken) used = used || have == plain || have.compare(0, plain.size() + 1, plain + " ") == 0;
            if (used) continue;
        }
        return candidate;
    }
    return "";
}

std::string Session::savedLine(SaveSound how, const std::string& name) {
    std::string said;
    if (how == SaveSound::Saved) said = "SAVED \"" + sampleLabel(name) + "\""; // (in its source's folder: the name is enough)
    else if (how == SaveSound::Missing) said = "NOT SAVED: ITS FILE IS NOT FOUND";
    else if (how == SaveSound::Making) said = "NOT SAVED: IT IS STILL BEING MADE. AGAIN IN A MOMENT";
    else said = "NOT SAVED: THE CARD REFUSED IT";
    for (char& c : said) c = static_cast<char>(c >= 'a' && c <= 'z' ? c - 32 : c);
    return said;
}

int Session::evenSlices(int track, int lane) const {
    if (track < 0 || track >= kNumTracks || lane < 0 || lane >= kDrumLanes) return kSteps;
    // A slice a step of the fitted sound once FIT is over half a bar of 16: a 3/4 bar (12) is cut into 12, not 16
    // (integration review, 2026-11-25: at 16 a 3/4 break painted in order never reached slices 13 to 16). Under
    // that, 16, as it always was.
    const int fit = project.tracks[track].laneFit[lane];
    return fit > kSteps / 2 ? fit : kSteps;
}

int Session::laneSlices(int track, int lane) const {
    if (track < 0 || track >= kNumTracks || lane < 0 || lane >= kDrumLanes) return kSteps;
    return slices::count(project.tracks[track].laneCuts[lane], evenSlices(track, lane));
}

// ---- SLICES AT THE HITS (batch S2; slice_rule.hpp) ----------------------------------------------

namespace {
bool laneThere(int track, int lane) { return track >= 0 && track < kNumTracks && lane >= 0 && lane < kDrumLanes; }
// The hits in a sound, found on its two sides mixed to one where it has two (STEREO: one set of cuts for both).
std::vector<slices::Found> hitsIn(const Clip& sound) {
    if (!sound.stereo()) return slices::findHits(sound.data(), static_cast<int>(sound.size()), kSampleRate);
    const std::vector<float> mixed = sound.mono();
    return slices::findHits(mixed.data(), static_cast<int>(mixed.size()), kSampleRate);
}
} // namespace

float Session::laneCutAt(int track, int lane, int k) const {
    if (!laneThere(track, lane)) return 0.f;
    return slices::cutStart(project.tracks[track].laneCuts[lane], evenSlices(track, lane), k);
}

int Session::laneSliceAt(int track, int lane, float start) const {
    if (!laneThere(track, lane)) return 0;
    return slices::sliceAt(project.tracks[track].laneCuts[lane], evenSlices(track, lane), start);
}

float Session::lanePartAt(int track, int lane, float start) const {
    if (!laneThere(track, lane)) return 1.f / kSteps;
    return slices::partAt(project.tracks[track].laneCuts[lane], evenSlices(track, lane), start);
}

float Session::laneCutStep(int track, int lane, float start, int by) const {
    if (!laneThere(track, lane)) return start;
    return slices::stepCut(project.tracks[track].laneCuts[lane], evenSlices(track, lane), start, by);
}

// The cuts to the engine, three a command (Command::SetLaneCuts); none is one command saying so.
void Session::sendLaneCuts(int track, int lane) {
    const LaneCuts& cuts = project.tracks[track].laneCuts[lane];
    Command c;
    c.type = Command::SetLaneCuts;
    c.track = track;
    c.a = lane;
    c.c = cuts.count;
    if (cuts.count == 0) {
        engine.send(c);
        return;
    }
    for (int from = 0; from < cuts.count; from += 3) {
        c.b = from;
        c.d = cuts.count - from < 3 ? cuts.count - from : 3;
        c.value = cuts.at[from];
        c.extra = c.d > 1 ? cuts.at[from + 1] : 0.f;
        c.shift = c.d > 2 ? cuts.at[from + 2] : 0.f;
        engine.send(c);
    }
}

void Session::setLaneCuts(int track, int lane, const LaneCuts& cuts) {
    if (!laneThere(track, lane) || project.tracks[track].kind != TrackKind::Drums) return;
    if (frozenLocked(track)) { say("UNFREEZE FIRST"); return; }
    const LaneCuts held = slices::cutsHeld(cuts); // (rising, the rest 0: alike byte for byte)
    LaneCuts& now = project.tracks[track].laneCuts[lane];
    if (now == held && std::memcmp(&now, &held, sizeof held) == 0) return;
    now = held;
    sendLaneCuts(track, lane);
    sendLanePart(track, lane); // ONE SLICE's share goes by how many there are
}

void Session::moveLaneHits(int t, int lane, const std::function<float(int, int, int, float)>& to) {
    TrackData& track = project.tracks[t];
    struct Moved {
        int scene, bar, step;
        float start;
    };
    std::vector<Moved> moved;
    for (int scene = 0; scene < kMaxScenes; ++scene) {
        if (!track.drums.has(scene)) continue; // (a scene with nothing written: no hit, and no piece made for it)
        for (int bar = 0; bar < kMaxBars; ++bar) {
            DrumPattern& p = track.drums[scene][bar];
            for (int step = 0; step < kSteps; ++step) {
                if (!(p.level[lane][step] > 0.f)) continue;
                const float was = p.start[lane][step], now = to(scene, bar, step, was);
                if (now == was) continue;
                p.start[lane][step] = now;
                moved.push_back({scene, bar, step, now});
            }
        }
    }
    if (moved.empty()) return;
    noteEdit();
    if (moved.size() > 64) { // (a command a hit could fill the queue: the track's image, once)
        sendTrackImage(t);
        return;
    }
    for (const Moved& m : moved) {
        Command c;
        c.type = Command::SetStepStart;
        c.track = t;
        c.scene = m.scene;
        c.bar = m.bar;
        c.a = lane;
        c.b = m.step;
        c.value = m.start;
        engine.send(c);
    }
}

// The lane's hits as found in the shape it plays now: kept, or looked at now when `atOnce` and short enough
// for a frame (kFindInAFrame), or when `atOnce` is "whatever it takes".
const std::vector<slices::Found>* Session::foundHits(int track, int lane, bool atOnce) {
    LaneSound& sound = sounds_[track][lane];
    if (!sound.shaped || sound.shaping) return nullptr;
    if (sound.hitsOf == sound.shaped) return &sound.hits;
    if (hits_ && hits_->track == track && hits_->lane == lane) return nullptr; // (on its way)
    if (!atOnce || static_cast<int>(sound.shaped->size()) > kFindInAFrame) return nullptr;
    sound.hits = hitsIn(*sound.shaped);
    sound.hitsOf = sound.shaped;
    return &sound.hits;
}

bool Session::findingHits(int track, int lane) const { return hits_ && hits_->track == track && hits_->lane == lane; }

int Session::senseShown(int track, int lane) const {
    if (findingHits(track, lane)) return hitsSense_;
    return laneThere(track, lane) ? project.tracks[track].laneCuts[lane].sense : 0;
}

Session::Cut Session::cutLaneAtHits(int track, int lane, int sense) {
    if (!laneThere(track, lane) || project.tracks[track].kind != TrackKind::Drums) return Cut::NoSound;
    const LaneSound& sound = sounds_[track][lane];
    if (!sound.recording || sound.missing || !sound.shaped || sound.shaping) return Cut::NoSound;
    sense = sense < 0 ? 0 : (sense > kSenseMost ? kSenseMost : sense);
    // EVEN asked while this lane's hits are still being found: the job, when it lands, only keeps the hits (review
    // fix, 2026-11-25: it put on the SENSITIVITY asked before, over the EVEN asked after).
    if (sense == 0 && findingHits(track, lane)) hitsSense_ = 0;
    const LaneCuts was = project.tracks[track].laneCuts[lane];
    const int even = evenSlices(track, lane);
    LaneCuts now; // EVEN
    if (sense > 0) {
        if (hits_ && !(hits_->track == track && hits_->lane == lane)) finishHits(true); // (another lane's on its way: let it land first)
        const std::vector<slices::Found>* found = foundHits(track, lane, true);
        if (!found) {
            // Too long for a frame: looked at on a thread of its own, and put on when it lands (finishHits).
            hitsSense_ = sense;
            if (!hits_) {
                hits_.reset(new HitsJob);
                HitsJob* job = hits_.get();
                job->track = track;
                job->lane = lane;
                job->of = sound.shaped;
                job->thread = std::thread([job] {
                    job->found = hitsIn(*job->of);
                    job->done.store(true);
                });
            }
            return Cut::Finding;
        }
        now = slices::cutsAt(*found, static_cast<int>(sound.shaped->size()), sense, kSampleRate);
    }
    if (now == was) return Cut::Same;
    // A hit in order stays in order (a break painted in order: each step its own slice, now on a hit); any other
    // to the cut at or before where it starts (it plays from the hit it was in). In order is by the hit's place in
    // the lane's FIT (`even` steps: a bar, or 2 or 4), so every bar painted in order is the same bar: the whole
    // break hit at the top of bar 2, 3 or 4 is slice 1 there, not slice 17, 33 or 49 (review fix, 2026-11-25:
    // round past the count, those came to a cut in the middle of the break).
    // Counted in the scene's meter (a 3/4 bar is 12 steps: bar 2 of a 2-bar break at FIT 24 is slices 13 to 24),
    // and a FILL by the bar it plays instead of, as the slice view lays it out (PatternScreen::ownStart; integration
    // review, 2026-11-25: the stored eighth bar put a 1-bar cell's FILL at FIT 32 on slices 17 to 32).
    moveLaneHits(track, lane, [&](int scene, int bar, int step, float start) {
        const int ownBar = project.ownBarOf(track, scene, bar);
        const int own = (project.barStartsAt(scene, ownBar) + step) % even;
        if (std::fabs(start - slices::cutStart(was, even, own)) <= slices::kHair) return slices::cutStart(now, even, own);
        return slices::cutStart(now, even, slices::sliceAt(now, even, start));
    });
    setLaneCuts(track, lane, now);
    return Cut::Done;
}

void Session::finishHits(bool wait) {
    if (!hits_ || (!wait && !hits_->done.load())) return;
    if (hits_->thread.joinable()) hits_->thread.join();
    std::unique_ptr<HitsJob> job = std::move(hits_);
    LaneSound& sound = sounds_[job->track][job->lane];
    if (sound.shaped != job->of) return; // the lane has moved on: looked at again when asked
    sound.hits = std::move(job->found);
    sound.hitsOf = job->of;
    const int sense = hitsSense_;
    hitsSense_ = 0;
    if (sense > 0) cutLaneAtHits(job->track, job->lane, sense); // (0: EVEN or an undo came after the ask: kept only)
}

Session::Cut Session::moveLaneCut(int track, int lane, int k, float to) {
    if (!laneThere(track, lane) || project.tracks[track].kind != TrackKind::Drums) return Cut::NoSound;
    const LaneSound& sound = sounds_[track][lane];
    if (!(sound.seconds > 0.f)) return Cut::NoSound;
    LaneCuts own = slices::ownCuts(project.tracks[track].laneCuts[lane], evenSlices(track, lane));
    if (k <= 0) return Cut::Top;
    if (k >= own.count) return Cut::NoRoom;
    const float gap = static_cast<float>(slices::kHandGapSeconds / sound.seconds);
    const float low = own.at[k - 1] + gap, high = (k + 1 < own.count ? own.at[k + 1] : 1.f) - gap;
    if (!(low <= high)) return Cut::NoRoom;
    to = to < low ? low : (to > high ? high : to);
    const float was = own.at[k];
    if (to == was) return Cut::Same;
    own.at[k] = to;
    moveLaneHits(track, lane, [&](int, int, int, float start) { return std::fabs(start - was) <= slices::kHair ? to : start; });
    setLaneCuts(track, lane, own);
    return Cut::Done;
}

Session::Cut Session::addLaneCut(int track, int lane, int k) {
    if (!laneThere(track, lane) || project.tracks[track].kind != TrackKind::Drums) return Cut::NoSound;
    const LaneSound& sound = sounds_[track][lane];
    if (!(sound.seconds > 0.f) || !sound.shaped) return Cut::NoSound;
    LaneCuts own = slices::ownCuts(project.tracks[track].laneCuts[lane], evenSlices(track, lane));
    if (own.count >= kMaxLaneCuts) return Cut::Full;
    if (k < 0 || k >= own.count) return Cut::NoRoom;
    const float from = own.at[k], to = k + 1 < own.count ? own.at[k + 1] : 1.f;
    const float gap = static_cast<float>(slices::kHandGapSeconds / sound.seconds);
    if (!(to - from > 2.f * gap)) return Cut::NoRoom;
    // At the strongest hit found inside the slice (any SENSITIVITY: what a cut at the hits passed by), else its middle.
    float at = -1.f;
    if (const std::vector<slices::Found>* found = foundHits(track, lane, true)) at = slices::strongestBetween(*found, static_cast<int>(sound.shaped->size()), from, to, kSampleRate);
    if (at < 0.f) at = (from + to) / 2.f;
    for (int i = own.count; i > k + 1; --i) own.at[i] = own.at[i - 1];
    own.at[k + 1] = at;
    ++own.count;
    setLaneCuts(track, lane, own);
    return Cut::Done;
}

Session::Cut Session::deleteLaneCut(int track, int lane, int k) {
    if (!laneThere(track, lane) || project.tracks[track].kind != TrackKind::Drums) return Cut::NoSound;
    LaneCuts own = slices::ownCuts(project.tracks[track].laneCuts[lane], evenSlices(track, lane));
    if (k <= 0) return Cut::Top;
    if (k >= own.count) return Cut::NoRoom;
    const float was = own.at[k], before = own.at[k - 1];
    for (int i = k; i + 1 < own.count; ++i) own.at[i] = own.at[i + 1];
    own.at[--own.count] = 0.f;
    moveLaneHits(track, lane, [&](int, int, int, float start) { return std::fabs(start - was) <= slices::kHair ? before : start; });
    setLaneCuts(track, lane, own);
    return Cut::Done;
}

void Session::sendLanePart(int track, int lane) {
    Command c;
    c.type = Command::SetLanePart;
    c.track = track;
    c.a = lane;
    c.value = project.tracks[track].laneOneSlice[lane] ? 1.f / static_cast<float>(laneSlices(track, lane)) : 0.f; // (with cuts of its own: above 0 says ONE SLICE, the engine ends it at the next cut)
    engine.send(c);
}

void Session::setLaneOneSlice(int track, int lane, bool on) {
    if (track < 0 || track >= kNumTracks || lane < 0 || lane >= kDrumLanes || project.tracks[track].kind != TrackKind::Drums) return;
    if (frozenLocked(track)) { say("UNFREEZE FIRST"); return; }
    project.tracks[track].laneOneSlice[lane] = on;
    sendLanePart(track, lane);
}

void Session::setSamplerChop(int track, bool on) {
    if (track < 0 || track >= kNumTracks || project.tracks[track].kind != TrackKind::Sampler) return;
    if (frozenLocked(track)) { say("UNFREEZE FIRST"); return; }
    project.tracks[track].samplerChop = on;
    Command c;
    c.type = Command::SetTrackChop;
    c.track = track;
    c.a = on ? 1 : 0;
    engine.send(c);
}

void Session::setLaneFit(int track, int lane, int steps) {
    if (track < 0 || track >= kNumTracks || lane < 0 || lane >= kDrumLanes) return;
    if (frozenLocked(track)) { say("UNFREEZE FIRST"); return; }
    steps = steps < 0 ? 0 : (steps > kMaxFitSteps ? kMaxFitSteps : steps);
    if (project.tracks[track].laneFit[lane] == steps) return;
    project.tracks[track].laneFit[lane] = steps;
    sendLanePart(track, lane); // a slice is a different share of a recording fitted to a different length
    LaneSound& sound = sounds_[track][lane];
    sound.noFit = false; // (another FIT: asked again)
    if (!sound.recording) return;
    ++sound.version; // a stretch on its way is for the old length
    sound.waiting = steps > 0;
    if (steps == 0) {
        sound.fittedTempo = 0.f;
        sound.fittedSteps = 0;
        sound.fitted.reset();
        installLane(track, lane); // back to as recorded (and edited)
    }
}

bool Session::setTempoFromLoop(int track, int lane, float bpm, int bars) {
    if (track < 0 || track >= kNumTracks || lane < 0 || lane >= kDrumLanes || project.tracks[track].kind != TrackKind::Drums) return false;
    if (!(bpm >= kMinTempo && bpm <= kMaxTempo) || bars < 1) return false;
    const int fit = project.barStartsAt(project.scene, bars);
    if (bpm == project.tempo && project.tracks[track].laneFit[lane] == fit) return true; // (as it is: no step)
    // Its own step: what was being edited just before is a step already, and nothing after joins this one. The
    // step keeps the tempo to put back (no other tempo change is undone: songs-and-undo.md); only FIT moving,
    // it keeps none, so its undo leaves the tempo where it is then.
    beginOwnUndoStep();
    if (undoReady_ && !undo_.empty() && bpm != project.tempo) undo_.back().tempo = project.tempo;
    setTempo(bpm);
    setLaneFit(track, lane, fit);
    endOwnUndoStep();
    return true;
}

// A lane wants work on the helper thread: a shape too costly for a frame (shapeLane), or its FIT
// for the tempo now.
bool Session::wantsFitting(int track, int lane) const {
    const LaneSound& sound = sounds_[track][lane];
    if (sound.noFit) return false; // refused for memory: not asked again until the lane's FIT or shape changes
    if (sound.shaping) return true; // (a synth voice to be made too)
    const int steps = project.tracks[track].laneFit[lane];
    return sound.recording && sound.shaped && steps > 0 && (sound.fittedTempo != steadyTempo_ || sound.fittedSteps != steps);
}

void Session::startJob(int track, int lane) {
    LaneSound& sound = sounds_[track][lane];
    // THE MEMORY GUARD: what the job will make (the shape, the FIT) and the engine's copy after, before it starts.
    // Refused: the lane plays what it has (the file, or its shape) and is not asked again until it changes.
    if (!sound.making && (sound.shaping ? sound.source : sound.shaped)) {
        const Clip& in = sound.shaping ? *sound.source : *sound.shaped;
        const LaneEdit& edit = project.tracks[track].laneEdit[lane];
        const int steps = sound.recording ? project.tracks[track].laneFit[lane] : 0;
        Make make;
        make.source = false;
        make.shape = sound.shaping;
        make.fit = steps > 0;
        LaneEdit as = edit;
        if (!sound.shaping) as.start = 0, as.end = kEditUnits, as.reverse = false, as.pitch = as.fine = 0, as.mono = false; // (shaped already: no shape again)
        if (!roomFor(laneNeeds(in.size(), in.stereo() ? 2 : 1, as, steps, make))) {
            sound.noFit = true;
            sound.waiting = sound.shaping = false;
            return;
        }
    }
    sound.waiting = true;
    job_.reset(new Job);
    Job* job = job_.get();
    job->track = track;
    job->lane = lane;
    job->version = sound.version;
    job->tempo = steadyTempo_;
    job->make = sound.making;
    job->voice = project.tracks[track].laneSynth[lane];
    job->shape = sound.shaping && !sound.making;
    job->edit = project.tracks[track].laneEdit[lane];
    job->in = sound.shaping ? sound.source : sound.shaped; // the edited sound is what is fitted
    // A step is a sixteenth note: a quarter of a beat. (A shape is fitted in the same go once the tempo is known.)
    const int steps = sound.recording ? project.tracks[track].laneFit[lane] : 0;
    job->frames = steps > 0 && steadyTempo_ > 0.f ? static_cast<int>(std::lround(steps * 15.0 / steadyTempo_ * kSampleRate)) : 0;
    job->thread = std::thread([job] {
        if (job->make) { // a synth voice: made, and the rest is the app's (collectJob)
            job->out = Clip(drumsynth::make(job->voice, kSampleRate));
            job->done.store(true);
            return;
        }
        if (job->shape) job->shaped = makeShape(*job->in, job->edit, kSampleRate);
        const Clip& from = job->shape ? job->shaped : *job->in; // (STEREO: both sides fitted together)
        // As good as the right length already (a bar caught at this tempo): leave it be.
        const int have = static_cast<int>(from.size());
        if (job->frames > 0) job->out = std::abs(have - job->frames) <= 8 ? from : fitTo(from, job->frames, kSampleRate);
        job->done.store(true);
    });
}

void Session::collectJob(bool wait) {
    if (!job_ || (!wait && !job_->done.load())) return;
    job_->thread.join();
    LaneSound& sound = sounds_[job_->track][job_->lane];
    const int track = job_->track, lane = job_->lane;
    if (job_->make) { // a synth voice made: the lane's recording, then shaped as any (it may want the thread again)
        if (sound.version == job_->version && sound.making && project.tracks[track].laneSynth[lane] == job_->voice) madeLane(track, lane, std::move(job_->out));
        job_.reset();
        return;
    }
    if (sound.version == job_->version && (job_->shape ? sound.source : sound.shaped) == job_->in) { // else the lane has moved on
        if (job_->shape) {
            sound.shaping = false;
            sound.shaped = std::make_shared<const Clip>(std::move(job_->shaped));
            sound.seconds = static_cast<float>(sound.shaped->size()) / kSampleRate;
            sound.fitted.reset();
            sound.fittedTempo = 0.f;
            sound.fittedSteps = 0;
        }
        if (job_->frames > 0) {
            sound.fittedTempo = job_->tempo;
            sound.fittedSteps = project.tracks[track].laneFit[lane];
            sound.fitted = std::make_shared<const Clip>(std::move(job_->out));
        }
        sound.waiting = false; // (a shape and its FIT are made in the one go: a job starts only once the tempo is known)
        installLane(track, lane);
    }
    job_.reset();
}

bool Session::stretching() const { return loadJob_ || stretchingBesidesReads(); } // (a read lands by itself too)

bool Session::stretchingBesidesReads() const {
    if (job_) return true;
    for (const auto& table : tableJobs_)
        if (table) return true; // (and MORPH's own table)
    for (const auto& track : sounds_)
        for (const LaneSound& sound : track)
            if (sound.waiting) return true;
    return false;
}

Loading Session::trackLoad(int track) const {
    Loading l;
    if (!trackLoading(track)) return l;
    l.since = loadJob_->began;
    l.done = loadJob_->filesDone.load();
    l.total = loadJob_->filesTotal;
    return l;
}

void Session::finishStretching() {
    holdLoads_.store(false); // (a read held back for a test or a still: let go, or this would wait for ever)
    steadyTempo_ = seenTempo_ = project.tempo; // no waiting for it to settle
    for (;;) {
        collectJob(true);
        bool started = false;
        for (int track = 0; track < kNumTracks && !started; ++track)
            for (int lane = 0; lane < kDrumLanes && !started; ++lane)
                if (wantsFitting(track, lane)) { startJob(track, lane); started = true; }
        if (!started) break;
    }
    collectLoadJob(true); // a read: landed (or dropped, where the track moved on)
    reapLoads(true);
    keepTables(true); // MORPH's own tables: made and handed in
}

} // namespace apotheca
