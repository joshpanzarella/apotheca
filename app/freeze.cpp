// Freezing: a track's song worked out once, played as a file instead of its instrument.
//
// As heard soloed, minus the master: the track at unity and centred, with its own echoes,
// the file played back through the live level and pan (everything past the instrument is
// linear, so the knobs on the file are the knobs on the song, to the bit but the floating
// point's last). Made by a second engine nobody hears, as a bounce is, so the song plays
// on while it is made; take 0, the live song's own rolls, so its dice are the dice playing.
// No tail: the loop wraps at the body's end.
//
// The file is 32-bit FLOAT stereo WAV at the engine's rate (48 kHz; 16-bit before 2026-12-02, still read: a 16-bit file
// clipped a hot track at 1.0 and cut a quiet tail to 16 bits, so a frozen track did not sound as it played) in the samples folder's "frozen"
// folder, kept with the song (undo and a song opened play it again). Past the sound it carries a `frzt` chunk:
// every bar line of the run, which bar begins there and on which frame, the frozen voice's
// table (FrozenTake, engine.hpp).

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include <dirent.h>
#include <sys/stat.h>

#include "freeze_file.hpp"
#include "instruments.hpp"
#include "memory.hpp"
#include "session.hpp"

namespace apotheca {

namespace {

// ---- the frozen file's `frzt` chunk ------------------------------------------------------
// A version, the sample rate, the song's shape as frozen (its songFrames, scale and swing: a file
// whose rate or shape is no longer the song's is stale, and not played), a count, and one line
// each: which scene, pass and bar begins here, and on which frame of the file. Numbers as
// little-endian 32-bit (frames: 64).

constexpr std::uint32_t kFrozenChunkVersion = 1;

void put16(std::FILE* file, std::uint32_t v) {
    std::fputc(static_cast<int>(v & 255), file);
    std::fputc(static_cast<int>((v >> 8) & 255), file);
}
void put32(std::FILE* file, std::uint32_t v) {
    put16(file, v & 0xffffu);
    put16(file, v >> 16);
}
void put64(std::FILE* file, std::uint64_t v) {
    put32(file, static_cast<std::uint32_t>(v & 0xffffffffu));
    put32(file, static_cast<std::uint32_t>(v >> 32));
}
bool get32(std::FILE* file, std::uint32_t& v) {
    const int a = std::fgetc(file), b = std::fgetc(file), c = std::fgetc(file), d = std::fgetc(file);
    if (d == EOF) return false;
    v = static_cast<std::uint32_t>(a) | (static_cast<std::uint32_t>(b) << 8) | (static_cast<std::uint32_t>(c) << 16) | (static_cast<std::uint32_t>(d) << 24);
    return true;
}
bool get16(std::FILE* file, std::uint32_t& v) {
    const int a = std::fgetc(file), b = std::fgetc(file);
    if (b == EOF) return false;
    v = static_cast<std::uint32_t>(a) | (static_cast<std::uint32_t>(b) << 8);
    return true;
}

} // namespace

// The take's sound and lines written whole (a freeze's is in memory already): a WAV file with
// its `frzt` chunk between the format and the sound. Under a ".part" name until whole, as a
// bounce is (a killed freeze leaves nothing half-named).
bool writeFrozenWav(const std::string& path, const std::vector<float>& left, const std::vector<float>& right, const std::vector<FrozenLine>& lines, int rate, long long songFrames, int scaleKey, int scaleKind, int swing) {
    const std::uint64_t frames = left.size() < right.size() ? left.size() : right.size();
    if (frames == 0 || frames > 0xffffffffu / 8u || rate <= 0) return false;
    const std::uint64_t table = 32 + 20 * lines.size();
    if (table > 0xffffffffu) return false;
    std::FILE* file = std::fopen((path + ".part").c_str(), "wb");
    if (!file) return false;
    bool ok = true;
    std::fputs("RIFF", file);
    put32(file, static_cast<std::uint32_t>(36 + table + 8 + frames * 8));
    std::fputs("WAVEfmt ", file);
    put32(file, 16);
    put16(file, 3); // floating point
    put16(file, 2); // two channels
    put32(file, static_cast<std::uint32_t>(rate));
    put32(file, static_cast<std::uint32_t>(rate) * 8);
    put16(file, 8);
    put16(file, 32);
    std::fputs("frzt", file);
    put32(file, static_cast<std::uint32_t>(table));
    put32(file, kFrozenChunkVersion);
    put32(file, static_cast<std::uint32_t>(rate));
    put64(file, static_cast<std::uint64_t>(songFrames));
    put32(file, static_cast<std::uint32_t>(scaleKey));
    put32(file, static_cast<std::uint32_t>(scaleKind));
    put32(file, static_cast<std::uint32_t>(swing));
    put32(file, static_cast<std::uint32_t>(lines.size()));
    for (const FrozenLine& line : lines) {
        put32(file, static_cast<std::uint32_t>(line.scene));
        put32(file, static_cast<std::uint32_t>(line.pass));
        put32(file, static_cast<std::uint32_t>(line.bar));
        put64(file, static_cast<std::uint64_t>(line.at));
    }
    if (table & 1) std::fputc(0, file);
    std::fputs("data", file);
    put32(file, static_cast<std::uint32_t>(frames * 8));
    const auto putFloat = [&](float v) {
        if (!std::isfinite(v)) v = 0.f; // never a number that is not one: silence
        std::uint32_t bits = 0;
        std::memcpy(&bits, &v, 4);
        put32(file, bits);
    };
    for (std::uint64_t i = 0; i < frames; ++i) { // as it played: nothing clipped, nothing rounded
        putFloat(left[i]);
        putFloat(right[i]);
    }
    const bool wrote = std::ferror(file) == 0;
    ok = std::fclose(file) == 0 && wrote; // a card gone in the middle: nothing kept
    if (ok) ok = std::rename((path + ".part").c_str(), path.c_str()) == 0;
    if (!ok) std::remove((path + ".part").c_str());
    return ok;
}

// ...and read back: the sound as floats, the lines as logged. Anything not a frozen file (not
// 16-bit or 32-bit float stereo, no `frzt` chunk, a line past the sound) is refused: never a file half-understood.
bool readFrozenWav(const std::string& path, std::vector<float>& left, std::vector<float>& right, std::vector<FrozenLine>& lines, int& rate, long long& songFrames, int& scaleKey, int& scaleKind, int& swing) {
    left.clear();
    right.clear();
    lines.clear();
    rate = 0;
    songFrames = -1;
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (!file) return false;
    char tag[4];
    if (std::fread(tag, 1, 4, file) != 4 || std::memcmp(tag, "RIFF", 4) != 0) {
        std::fclose(file);
        return false;
    }
    std::uint32_t skip = 0;
    if (!get32(file, skip)) {
        std::fclose(file);
        return false;
    }
    if (std::fread(tag, 1, 4, file) != 4 || std::memcmp(tag, "WAVE", 4) != 0) {
        std::fclose(file);
        return false;
    }
    bool format = false, sound = false, table = false;
    long long frames = 0;
    std::uint32_t fmtRate = 0;
    bool floats = false; // 32-bit float (since 2026-12-02); else 16-bit
    for (;;) {
        if (std::fread(tag, 1, 4, file) != 4) break;
        std::uint32_t size = 0;
        if (!get32(file, size)) break;
        if (std::memcmp(tag, "fmt ", 4) == 0) {
            std::uint32_t kind = 0, channels = 0, hz = 0, bits = 0, ignored = 0;
            if (!get16(file, kind) || !get16(file, channels) || !get32(file, hz) || !get32(file, ignored) || !get16(file, ignored) || !get16(file, bits)) break;
            const bool asFloat = kind == 3 && bits == 32, asShort = kind == 1 && bits == 16;
            if (!(asFloat || asShort) || channels != 2 || hz < 4000 || hz > 192000) break;
            floats = asFloat;
            if (std::fseek(file, size > 16 ? size - 16 : 0, SEEK_CUR) != 0) break;
            fmtRate = hz;
            format = true;
        } else if (std::memcmp(tag, "frzt", 4) == 0) {
            std::uint32_t version = 0, count = 0, lo = 0, hi = 0, key = 0, kind = 0, sw = 0, hz = 0;
            if (!get32(file, version) || !get32(file, hz) || !get32(file, lo) || !get32(file, hi) || !get32(file, key) || !get32(file, kind) || !get32(file, sw) || !get32(file, count)) break;
            if (version != kFrozenChunkVersion || size < 32 || count > (size - 32) / 20) break;
            rate = static_cast<int>(hz);
            songFrames = static_cast<long long>((static_cast<std::uint64_t>(hi) << 32) | lo);
            scaleKey = static_cast<int>(key);
            scaleKind = static_cast<int>(kind);
            swing = static_cast<int>(sw);
            for (std::uint32_t i = 0; i < count; ++i) {
                std::uint32_t scene = 0, pass = 0, bar = 0;
                if (!get32(file, scene) || !get32(file, pass) || !get32(file, bar) || !get32(file, lo) || !get32(file, hi)) break;
                FrozenLine line;
                line.scene = static_cast<int>(scene);
                line.pass = static_cast<int>(pass);
                line.bar = static_cast<int>(bar);
                line.at = static_cast<long long>((static_cast<std::uint64_t>(hi) << 32) | lo);
                lines.push_back(line);
            }
            if (lines.size() != count) break;
            if (std::fseek(file, static_cast<long>(size) - static_cast<long>(32 + 20 * count), SEEK_CUR) != 0) break;
            table = true;
        } else if (std::memcmp(tag, "data", 4) == 0) {
            if (!format) break; // (the format says how to read it: it comes first)
            frames = size / (floats ? 8 : 4);
            // THE MEMORY GUARD: a corrupt length must not reserve gigabytes (what is really there is read below).
            if (frames > 0 && memory::room() >= 0 && frames * 8 > memory::room()) break;
            left.reserve(static_cast<std::size_t>(frames));
            right.reserve(static_cast<std::size_t>(frames));
            for (long long i = 0; i < frames; ++i) {
                std::uint32_t l = 0, r = 0;
                if (floats) {
                    if (!get32(file, l) || !get32(file, r)) break;
                    float lf = 0.f, rf = 0.f;
                    std::memcpy(&lf, &l, 4);
                    std::memcpy(&rf, &r, 4);
                    left.push_back(std::isfinite(lf) ? lf : 0.f);
                    right.push_back(std::isfinite(rf) ? rf : 0.f);
                    continue;
                }
                if (!get16(file, l) || !get16(file, r)) break;
                left.push_back(static_cast<float>(static_cast<std::int16_t>(l)) / 32768.f);
                right.push_back(static_cast<float>(static_cast<std::int16_t>(r)) / 32768.f);
            }
            if (static_cast<long long>(left.size()) != frames) break;
            if (size & 1) std::fgetc(file);
            sound = true;
        } else if (std::fseek(file, size + (size & 1), SEEK_CUR) != 0) {
            break; // some other chunk: past it, pad byte and all
        }
        if (sound && table) break;
    }
    std::fclose(file);
    if (!format || !sound || !table || frames <= 0 || frames != songFrames || rate != static_cast<int>(fmtRate)) {
        left.clear();
        right.clear();
        lines.clear();
        return false;
    }
    for (const FrozenLine& line : lines)
        if (line.scene < 0 || line.scene >= kMaxScenes || line.pass < 0 || line.pass >= kMaxRepeats || line.bar < 0 || line.bar >= kMaxBars || line.at < 0 || line.at >= frames) {
            left.clear();
            right.clear();
            lines.clear();
            return false;
        }
    return true;
}


bool Session::toggleFreeze(int track) {
    if (track < 0 || track >= kNumTracks) return false;
    if (project.tracks[track].frozen) {
        unfreeze(track);
        return true;
    }
    if (project.tracks[track].kind == TrackKind::None) {
        say("NOTHING TO FREEZE");
        return false;
    }
    if ((freeze_ && !freeze_->installed) || bouncing()) {
        say("BUSY");
        return false;
    }
    if (sampleFolder_.empty()) return false;
    mkdir(sampleFolder_.c_str(), 0755);
    mkdir((sampleFolder_ + "/" + kFrozenInSamples).c_str(), 0755);
    const TrackData& t = project.tracks[track];
    const std::string file = freeSampleName(kFrozenInSamples, t.name[0] ? t.name : instrumentName(t.kind));
    if (file.empty()) return false;
    const float rate = freezeRate();
    const long long body = songFrames(project, rate);
    if (body <= 0) {
        say("NOTHING TO FREEZE");
        return false;
    }
    const long long need = body * 8 + static_cast<long long>(kMaxScenes) * kMaxRepeats * kMaxBars * 8;
    if (memory::room() >= 0 && need > memory::room()) {
        say(kNoMemoryToFreeze);
        return false;
    }
    std::shared_ptr<FreezeJob> job(new FreezeJob);
    job->song.reset(new Project(project)); // as the song is this moment
    job->track = track;
    job->rate = rate;
    job->frames = songFrames(project, rate);
    job->scaleKey = project.scaleKey;
    job->scaleKind = project.scaleKind;
    job->swing = project.songSwing;
    job->sampleFolder = sampleFolder_;
    job->file = file;
    for (TrackData& m : job->song->tracks) m.solo = false;
    job->song->playing = false;
    freeze_ = job;
    say("FREEZING");
    job->thread = std::thread([job] {
        Project& song = *job->song;
        const int track = job->track;
        for (int t = 0; t < kNumTracks; ++t) song.tracks[t].muted = t != track; // that track alone, muted or not
        for (auto& fx : song.masterEffects) fx = EffectData(); // minus the master: its effects, level and pan
        song.masterDb = 0;
        song.masterPan = 0;
        // At unity and centred: the live level and pan play the file, so they must not be in it. A
        // MOD on them would be in it twice (they move the live knobs too): OFF in the copy.
        for (int m = 0; m < kModsPerTrack; ++m)
            if (modTargetIsMix(song.tracks[track].mods[m].target)) song.tracks[track].mods[m].kind = kModOff;
        // ...and their automation (auto-reach): the track's LEVEL and PAN lanes, and the master's (the scene's lanes
        // 0..9: its slots, LEVEL and PAN). The buses' lanes stay: the bus is in the file, as it is live.
        for (int s = 0; s < kMaxScenes; ++s) {
            if (song.tracks[track].automation.has(s))
                for (const int lane : {kAutoLevelLane, kAutoPanLane})
                    for (float& v : song.tracks[track].automation[s][lane]) v = kAutoNone;
            if (song.sceneAuto.has(s))
                for (int lane = 0; lane < kSceneBusLane; ++lane)
                    for (float& v : song.sceneAuto[s][lane]) v = kAutoNone;
        }
        const float rate = job->rate;
        const long long body = songFrames(song, rate);
        std::unique_ptr<Engine> engine(new Engine);
        engine->prepare(rate);
        engine->setFlushDenormals(true); // as the program plays it
        engine->setCeiling(false);       // ...but no soft limit: the file is limited live, once, with the rest
        engine->useWorkers(2);           // a freeze is quicker for it too
        // Take 0: the live song's own rolls (take_ starts there, and only bounces move it). The
        // frozen dice are the dice playing.
        Session offline(*engine, song);
        if (!job->sampleFolder.empty()) offline.useSampleFolder(job->sampleFolder);
        offline.applyProject();
        { // the queue drained (sendSong floods it: the two overrides below must land, not drop)
            std::vector<float> drain(2 * 1024);
            engine->render(drain.data(), 1024);
        }
        Command c; // ...at unity and centred (overriding the song's knobs, past their glide below)
        c.type = Command::SetTrackLevel;
        c.track = track;
        c.value = 1.f;
        engine->send(c);
        c.type = Command::SetTrackPan;
        c.value = 0.f;
        engine->send(c);
        offline.finishStretching();
        if (offline.refusals() > 0) job->noMemory.store(true); // THE MEMORY GUARD: a recording not loaded would freeze as silence
        if (job->cancel.load() || job->noMemory.load()) {
            job->progress.store(1.f);
            job->done.store(true);
            return;
        }
        {
            std::vector<float> settle(2 * 1024);
            engine->render(settle.data(), 1024); // the mutes and the unity glide finished before the first note
        }
        engine->logFrozenLines(true); // every bar line from here: the table
        c = Command();
        c.type = Command::Play;
        c.c = 1; // once through
        engine->send(c);
        const int block = 256;
        std::vector<float> out(static_cast<std::size_t>(2 * block));
        std::vector<float> left, right;
        left.reserve(static_cast<std::size_t>(body));
        right.reserve(static_cast<std::size_t>(body));
        for (long long at = 0; at < body && !job->cancel.load();) {
            const int frames = static_cast<int>(body - at < block ? body - at : block);
            engine->render(out.data(), frames);
            for (int i = 0; i < frames; ++i) {
                left.push_back(out[2 * static_cast<std::size_t>(i)]);
                right.push_back(out[2 * static_cast<std::size_t>(i) + 1]);
            }
            at += frames;
            job->progress.store(static_cast<float>(at) / static_cast<float>(body));
        }
        engine->logFrozenLines(false);
        if (job->cancel.load()) {
            job->progress.store(1.f);
            job->done.store(true);
            return;
        }
        c = Command();
        c.type = Command::Stop;
        engine->send(c); // (no tail: the loop wraps at the body's end)
        const std::string path = job->sampleFolder + "/" + job->file + ".wav";
        if (!writeFrozenWav(path, left, right, engine->frozenLines(), static_cast<int>(job->rate), job->frames, job->scaleKey, job->scaleKind, job->swing)) {
            job->progress.store(1.f);
            job->done.store(true);
            return; // the card refused it: nothing installed (no take)
        }
        std::unique_ptr<FrozenTake> take(new FrozenTake);
        take->audio.data = std::move(left);
        take->audio.right = std::move(right);
        take->table.assign(static_cast<std::size_t>(kMaxScenes) * kMaxRepeats * kMaxBars, -1);
        for (const FrozenLine& line : engine->frozenLines()) { // each bar once (once through): first stamped wins
            if (line.scene < 0 || line.scene >= kMaxScenes || line.pass < 0 || line.pass >= kMaxRepeats || line.bar < 0 || line.bar >= kMaxBars) continue;
            long& at = take->table[Engine::frozenAt(line.scene, line.pass, line.bar)];
            if (at < 0) at = static_cast<long>(line.at);
        }
        job->take = std::move(take);
        job->progress.store(1.f);
        job->done.store(true);
    });
    return true;
}

void Session::unfreeze(int track) {
    if (track < 0 || track >= kNumTracks || !project.tracks[track].frozen) return;
    engine.setTrackFrozen(track, nullptr);
    sendTrack(track, false); // its instrument whole again (edits made no sound while it played its file)
    project.tracks[track].frozen = false; // its file kept, for undo and for the song
    say("UNFROZEN");
}

bool Session::freezing() const { return freeze_ && !freeze_->installed; }

float Session::freezeProgress() const { return freeze_ && !freeze_->installed ? freeze_->progress.load() : 0.f; }

int Session::freezeTrack() const { return freezing() ? freeze_->track : -1; }

void Session::finishFreeze() {
    if (!freeze_) return;
    if (freeze_->thread.joinable()) freeze_->thread.join();
}

void Session::stopFreeze() {
    if (freeze_) freeze_->cancel.store(true); // (the thread looks once a block, and after loading)
}

void Session::collectFreeze() {
    if (!freeze_ || !freeze_->done.load() || freeze_->installed) return;
    if (freeze_->thread.joinable()) freeze_->thread.join(); // done: it has returned, and this is at once
    if (freeze_->noMemory.load()) {
        freeze_->installed = true;
        if (!freeze_->noMemorySaid) {
            freeze_->noMemorySaid = true;
            say(kNoMemoryToFreeze);
        }
        return;
    }
    if (freeze_->cancel.load() || !freeze_->take) {
        freeze_->installed = true; // stopped, or the card refused its file: nothing installed, nothing said
        return;
    }
    const int track = freeze_->track;
    if (track < 0 || track >= kNumTracks || project.tracks[track].kind == TrackKind::None || project.tracks[track].frozen) {
        freeze_->installed = true; // gone, or frozen again since: its file is on the card, and nothing is installed
        return;
    }
    if (songFrames(project, freezeRate()) != freeze_->frames || project.scaleKey != freeze_->scaleKey || project.scaleKind != freeze_->scaleKind || project.songSwing != freeze_->swing) {
        freeze_->installed = true; // the song's shape moved under it: its file is of another song, and not installed
        say("SONG CHANGED: NOT FROZEN");
        return;
    }
    engine.setTrackFrozen(track, std::move(freeze_->take)); // (lost to a full queue: the resync sends it again, from its file)
    project.tracks[track].frozen = true;
    project.tracks[track].frozenFile = freeze_->file;
    frozenFrames_ = freeze_->frames;
    frozenScaleKey_ = freeze_->scaleKey;
    frozenScaleKind_ = freeze_->scaleKind;
    frozenSwing_ = freeze_->swing;
    freeze_->installed = true;
    say("FROZEN");
}

void Session::checkFrozenShape() {
    bool frozen = false;
    for (int t = 0; t < kNumTracks; ++t) frozen = frozen || project.tracks[t].frozen;
    if (!frozen || frozenFrames_ < 0) return;
    if (songFrames(project, freezeRate()) == frozenFrames_ && project.scaleKey == frozenScaleKey_ && project.scaleKind == frozenScaleKind_ && project.songSwing == frozenSwing_) return;
    unfreezeAll("UNFROZEN"); // the song is no longer the frozen one's shape: every file stale together
}

void Session::setFrozen(int track, bool on, const std::string& file) {
    if (track < 0 || track >= kNumTracks || project.tracks[track].kind == TrackKind::None) return;
    if (on) {
        std::vector<float> left, right;
        std::vector<FrozenLine> lines;
        int hz = 0;
        long long frames = -1;
        int key = 0, kind = 0, swing = 0;
        const bool read = !sampleFolder_.empty() && readFrozenWav(sampleFolder_ + "/" + file + ".wav", left, right, lines, hz, frames, key, kind, swing);
        if (!read || left.empty()) { // its file gone, or never a frozen file: heard live, its name kept
            project.tracks[track].frozen = false;
            project.tracks[track].frozenFile = file;
            return;
        }
        if (hz != static_cast<int>(freezeRate()) || frames != songFrames(project, freezeRate()) || key != project.scaleKey || kind != project.scaleKind || swing != project.songSwing) {
            project.tracks[track].frozen = false; // of another shape (the song moved on): heard live, its name kept
            project.tracks[track].frozenFile = file;
            say("FROZEN FILE STALE");
            return;
        }
        std::unique_ptr<FrozenTake> take(new FrozenTake);
        take->audio.data = std::move(left);
        take->audio.right = std::move(right);
        take->table.assign(static_cast<std::size_t>(kMaxScenes) * kMaxRepeats * kMaxBars, -1);
        for (const FrozenLine& line : lines) {
            long& at = take->table[Engine::frozenAt(line.scene, line.pass, line.bar)];
            if (at < 0) at = static_cast<long>(line.at);
        }
        engine.setTrackFrozen(track, std::move(take)); // (lost to a full queue: the resync sends it again)
        project.tracks[track].frozen = true;
        project.tracks[track].frozenFile = file;
        return;
    }
    engine.setTrackFrozen(track, nullptr);
    sendTrack(track, false);
    project.tracks[track].frozen = false;
    project.tracks[track].frozenFile = file;
}

void Session::unfreezeAll(const char* said) {
    bool any = false;
    for (int t = 0; t < kNumTracks; ++t) {
        if (!project.tracks[t].frozen) continue;
        engine.setTrackFrozen(t, nullptr);
        sendTrack(t, false);
        project.tracks[t].frozen = false; // its file kept, for undo and for the song
        any = true;
    }
    if (any) say(said);
}

void Session::resendFrozen() {
    engine.collectGarbage(); // the binned takes freed first (never twice the frozen files in memory)
    bool frozen = false;
    for (int t = 0; t < kNumTracks; ++t)
        if (project.tracks[t].frozen && !project.tracks[t].frozenFile.empty()) {
            setFrozen(t, true, project.tracks[t].frozenFile);
            frozen = frozen || project.tracks[t].frozen;
        } else if (project.tracks[t].kind != TrackKind::None && !project.tracks[t].frozen) {
            engine.setTrackFrozen(t, nullptr); // ...and what is not frozen is told so (an unfreeze lost to a full queue)
        }
    if (frozen) { // the shape the files were heard for (a song opened trusts its files: setFrozen checks them)
        frozenFrames_ = songFrames(project, freezeRate());
        frozenScaleKey_ = project.scaleKey;
        frozenScaleKind_ = project.scaleKind;
        frozenSwing_ = project.songSwing;
    }
}

} // namespace apotheca
