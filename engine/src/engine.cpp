#include "apotheca/engine.hpp"
#include "apotheca/denormals.hpp"
#include "apotheca/fm6.hpp"
#include "apotheca/mod_rule.hpp"
#include "apotheca/physic.hpp"
#include "apotheca/acid.hpp"
#include "apotheca/clairaudient.hpp"
#include "apotheca/legion.hpp"
#include "apotheca/torsion.hpp"
#include "apotheca/weave.hpp"
#include "apotheca/cloud.hpp"
#include "apotheca/morph.hpp"
#include "apotheca/physic_rule.hpp"

#include <chrono>
#include <cmath>
#include <cstring>
#include <utility>

namespace apotheca {

static_assert(cloud::kPool == kGrainsShown, "the engine keeps every grain of a CLOUD for its picture");

void panGains(float pan, float& left, float& right) {
    if (!(pan == pan) || pan == 0.f) { // the middle (and not a number): untouched
        left = right = 1.f;
        return;
    }
    pan = pan < -1.f ? -1.f : (pan > 1.f ? 1.f : pan);
    const double angle = (pan + 1.0) * (3.14159265358979323846 / 4.0); // 0 hard left, a quarter turn hard right
    left = static_cast<float>(std::sqrt(2.0) * std::cos(angle));
    right = static_cast<float>(std::sqrt(2.0) * std::sin(angle));
    if (pan == -1.f) right = 0.f; // (exactly nothing, not 1e-17)
    if (pan == 1.f) left = 0.f;
}

float mixLaneOfGain(float gain, float usual) {
    if (!(gain > 0.f) || !(usual > 0.f)) return 0.f; // silence (and not a number): the lane's floor
    return mixLaneOfDb(static_cast<float>(20.0 * std::log10(static_cast<double>(gain) / usual)));
}

float mixGainOfLane(float v, float usual) { return static_cast<float>(usual * std::pow(10.0, mixDbOfLane(v) / 20.0)); }

namespace {
constexpr float kGoneQuiet = 1e-5f; // a track taken away that made nothing louder in its last block (-100 dB) goes at once
constexpr float kPresetMacro = 0.5f; // where Instrument::selectPreset puts every macro: "as the patch says"
bool validTrack(int track) { return track >= 0 && track < kNumTracks; }
// One step of a glide toward `to`, kSendGlideSeconds for the whole of 0 to 1 (as a send moves).
inline void glideToward(float& now, float to, float step) {
    if (now == to) return;
    const bool up = now < to;
    now += up ? step : -step;
    if ((now > to) == up) now = to; // arrived (or stepped past)
}
bool validScene(int scene) { return scene >= 0 && scene < kMaxScenes; }
// A bar of a scene, as the pattern commands name it. -1 if there is no such bar.
int slotFor(const Command& c) { return validScene(c.scene) && c.bar >= 0 && c.bar < kMaxBars ? c.scene * kMaxBars + c.bar : -1; }
bool validCell(int lane, int step) { return lane >= 0 && lane < kDrumLanes && step >= 0 && step < kSteps; }

// What an effect shows, kept where the screen can ask (Engine::effectMeter): nothing for none.
void showMeters(std::atomic<float>* meters, const Effect* effect) {
    meters[0].store(effect ? effect->meter() : 0.f, std::memory_order_relaxed);
    meters[1].store(effect ? effect->secondMeter() : 0.f, std::memory_order_relaxed);
}

// The top after a master LIMITER (Effect::topsOut): already under 1.0, so only a guard, never a bend.
float hardTop(float x) {
    if (x != x) return 0.f; // not a number: silence, never handed to the sound card
    return x > 1.f ? 1.f : (x < -1.f ? -1.f : x);
}

// The ceiling: untouched up to 0.8, then rounded off toward 1.0.
float ceiling(float x) {
    const float knee = 0.8f;
    const float a = std::fabs(x);
    if (a <= knee) return x;
    if (a != a) return 0.f; // not a number: silence, never handed to the sound card
    const float y = knee + (1.f - knee) * std::tanh((a - knee) / (1.f - knee));
    return x < 0.f ? -y : y;
}
} // namespace

Engine::Engine() : diceLoops_(new DiceLoops(kNumTracks)) {
    for (Track& track : tracks_)
        for (int slot = 0; slot < kPatternSlots; ++slot)
            for (auto& lane : track.drumScenes[slot].chance)
                for (float& c : lane) c = 1.f;
    for (int& r : repeats_) r = 1;
    for (int& n : steps_) n = 0;
    for (int& m : meter_) m = kSteps;
    caught_.reset(new std::atomic<float>[kCatchFrames]);
    trackCaught_.reset(new std::atomic<float>[kCatchFrames]);
    caughtR_.reset(new std::atomic<float>[kCatchFrames]);
    trackCaughtR_.reset(new std::atomic<float>[kCatchFrames]);
    for (int i = 0; i < kCatchFrames; ++i) caught_[i].store(0.f, std::memory_order_relaxed);
    for (int i = 0; i < kCatchFrames; ++i) trackCaught_[i].store(0.f, std::memory_order_relaxed);
    for (int i = 0; i < kCatchFrames; ++i) caughtR_[i].store(0.f, std::memory_order_relaxed);
    for (int i = 0; i < kCatchFrames; ++i) trackCaughtR_[i].store(0.f, std::memory_order_relaxed);
    for (auto& at : lineAt_) at.store(0, std::memory_order_relaxed);
    for (auto& n : lineSteps_) n.store(kSteps, std::memory_order_relaxed);
    for (auto& s : scope_) s.store(0.f, std::memory_order_relaxed);
    for (Track& track : tracks_) {
        for (auto& m : track.meters) m[0].store(0.f, std::memory_order_relaxed), m[1].store(0.f, std::memory_order_relaxed);
        for (auto& m : track.modShown) m.store(0.f, std::memory_order_relaxed);
        for (auto& m : track.modPlace) m.store(-1, std::memory_order_relaxed);
        for (auto& m : track.modAt) m.store(kModNotRunning, std::memory_order_relaxed);
    }
    for (Track& track : tracks_)
        for (auto& k : track.kinds) k.store(0, std::memory_order_relaxed);
    for (auto& m : masterMeters_) m[0].store(0.f, std::memory_order_relaxed), m[1].store(0.f, std::memory_order_relaxed);
    for (auto& k : masterKinds_) k.store(0, std::memory_order_relaxed);
    for (auto& k : busKinds_) k.store(0, std::memory_order_relaxed);
    tracks_[0].hasDrums = true;
    for (Track& track : tracks_) {
        for (int lane = 0; lane < kAutoLanes; ++lane) {
            // Macros start in the middle and sends at nothing; an effect says when it arrives.
            // A MOD's DEPTH lane (22, 23) at no depth until a MOD says (batch 7).
            track.autoBase[lane] = lane < 8 ? 0.5f : (lane >= kAutoSendLane && lane < kAutoSendLane + kBuses ? 0.f : (lane >= kModDepthLane ? modDepthToLane(0.f) : kAutoNone));
            // LEVEL and PAN (auto-reach): the usual level and the middle, as a track starts.
            if (lane == kAutoLevelLane) track.autoBase[lane] = mixLaneOfGain(kUsualTrackLevel, kUsualTrackLevel);
            if (lane == kAutoPanLane) track.autoBase[lane] = panLaneOf(0.f);
            track.autoNow[lane] = track.autoFrom[lane] = track.autoTo[lane] = track.autoBase[lane];
        }
    }
    // THE SCENE'S LANES: no scene has any; the master's LEVEL at 1 and the middle, the slots' settings not known
    // until their effects say (as a track's).
    for (SceneLaneStore*& lanes : sceneLanes_) lanes = blankLanes();
    for (int lane = 0; lane < kSceneLanes; ++lane) {
        sceneBase_[lane] = lane == kSceneLevelLane ? mixLaneOfGain(1.f, 1.f) : (lane == kScenePanLane ? panLaneOf(0.f) : kAutoNone);
        sceneNow_[lane] = sceneFrom_[lane] = sceneTo_[lane] = sceneBase_[lane];
    }
    claimed_[0] = true;
    claimedDrums_[0] = true;
    for (auto& awake : busAwake_) awake.store(false, std::memory_order_relaxed);
    prepare(48000.f);
}

Engine::~Engine() {
    useWorkers(0);
    // Anything sent but never taken up (no render() since) is still ours.
    Command command;
    while (commands_.pop(command)) {
        if (command.type == Command::InstallSynth) delete static_cast<Instrument*>(command.pointer);
        if (command.type == Command::SetTrackImage || command.type == Command::RemoveInstrument) delete static_cast<SceneSet*>(command.pointer);
        if (command.type == Command::GiveScene) delete static_cast<SceneStore*>(command.pointer);
        if (command.type == Command::SetLaneSample) delete static_cast<SampleData*>(command.pointer);
        if (command.type == Command::InstallEffect) delete static_cast<Effect*>(command.pointer);
        if (command.type == Command::SetTrackSample) delete static_cast<SampleData*>(command.pointer);
        if (command.type == Command::SetTrackZones) delete static_cast<sampler::SampleZoneSet*>(command.pointer);
        if (command.type == Command::SetTrackFrozen) delete static_cast<FrozenTake*>(command.pointer);
        if (command.type == Command::ScenesMoved) delete static_cast<SceneMove*>(command.pointer);
        if (command.type == Command::GiveSceneLanes) delete static_cast<SceneLaneStore*>(command.pointer);
        if (command.type == Command::SetSceneLanes) delete static_cast<SceneLaneSet*>(command.pointer);
        if (command.type == Command::SetTrackTable) delete static_cast<OwnTable*>(command.pointer);
    }
    if (holding_.load(std::memory_order_relaxed)) { // a command waiting for a fade that never ended
        if (held_.type == Command::InstallSynth) delete static_cast<Instrument*>(held_.pointer);
        if (held_.type == Command::SetTrackImage || held_.type == Command::RemoveInstrument) delete static_cast<SceneSet*>(held_.pointer);
        if (held_.type == Command::GiveScene) delete static_cast<SceneStore*>(held_.pointer);
        if (held_.type == Command::SetLaneSample || held_.type == Command::SetTrackSample) delete static_cast<SampleData*>(held_.pointer);
        if (held_.type == Command::InstallEffect) delete static_cast<Effect*>(held_.pointer);
        if (held_.type == Command::SetTrackZones) delete static_cast<sampler::SampleZoneSet*>(held_.pointer);
        if (held_.type == Command::SetTrackFrozen) delete static_cast<FrozenTake*>(held_.pointer);
        if (held_.type == Command::ScenesMoved) delete static_cast<SceneMove*>(held_.pointer);
        if (held_.type == Command::GiveSceneLanes) delete static_cast<SceneLaneStore*>(held_.pointer);
        if (held_.type == Command::SetSceneLanes) delete static_cast<SceneLaneSet*>(held_.pointer);
        if (held_.type == Command::SetTrackTable) delete static_cast<OwnTable*>(held_.pointer);
    }
    collectGarbage();
    freeBig((1LL << 62)); // a set freed in slices: the rest of it now (no frames to come)
    for (int i = 0; i < heldCount_; ++i) destroy(heldTrash_[i]);
    for (Track& track : tracks_)
        for (SampleData* sample : track.laneSamples) delete sample;
    for (Track& track : tracks_) delete track.trackSample;
    for (Track& track : tracks_) delete track.trackZones;
    for (Track& track : tracks_) delete track.trackTable;
    for (Track& track : tracks_) delete track.frozen_;
    for (SceneLaneStore* lanes : sceneLanes_) delete writtenLanes(lanes);
}

void Engine::destroy(const Trash& trash) {
    if (trash.isEffect) delete static_cast<Effect*>(trash.pointer);
    else if (trash.isSample) {
        const long long bytes = bytesOf(*static_cast<SampleData*>(trash.pointer));
        sampleBytes_.fetch_sub(bytes, std::memory_order_relaxed);
        sampleBytesFreed_.fetch_add(bytes, std::memory_order_relaxed);
        delete static_cast<SampleData*>(trash.pointer);
    } else if (trash.isZones) {
        const long long bytes = bytesOf(*static_cast<sampler::SampleZoneSet*>(trash.pointer));
        sampleBytes_.fetch_sub(bytes, std::memory_order_relaxed);
        sampleBytesFreed_.fetch_add(bytes, std::memory_order_relaxed);
        delete static_cast<sampler::SampleZoneSet*>(trash.pointer);
    } else if (trash.isTable) {
        const long long bytes = static_cast<OwnTable*>(trash.pointer)->bytes();
        sampleBytes_.fetch_sub(bytes, std::memory_order_relaxed);
        sampleBytesFreed_.fetch_add(bytes, std::memory_order_relaxed);
        delete static_cast<OwnTable*>(trash.pointer);
    } else if (trash.isFrozen) {
        const long long bytes = trash.pointer ? bytesOf(*static_cast<FrozenTake*>(trash.pointer)) : 0;
        sampleBytes_.fetch_sub(bytes, std::memory_order_relaxed);
        sampleBytesFreed_.fetch_add(bytes, std::memory_order_relaxed);
        delete static_cast<FrozenTake*>(trash.pointer);
    }
    else if (trash.isImage) delete static_cast<SceneSet*>(trash.pointer); // and the stores in it
    else if (trash.isStore) delete static_cast<SceneStore*>(trash.pointer);
    else if (trash.isMove) delete static_cast<SceneMove*>(trash.pointer); // and the scenes in it
    else if (trash.isLanes) delete static_cast<SceneLaneStore*>(trash.pointer);
    else if (trash.isLaneSet) delete static_cast<SceneLaneSet*>(trash.pointer); // and the stores in it
    else delete static_cast<Instrument*>(trash.pointer);
}

long long Engine::bytesOf(const SampleData& sample) {
    return static_cast<long long>((sample.data.capacity() + sample.right.capacity()) * sizeof(float));
}

long long Engine::bytesOf(const sampler::SampleZoneSet& zones) {
    long long bytes = 0;
    for (const sampler::SampleZone& zone : zones.zones) bytes += static_cast<long long>((zone.data.capacity() + zone.right.capacity()) * sizeof(float));
    return bytes;
}

long long Engine::bytesOf(const FrozenTake& froze) {
    return static_cast<long long>((froze.audio.data.capacity() + froze.audio.right.capacity()) * sizeof(float) + froze.table.capacity() * sizeof(long));
}

void Engine::collectGarbage() {
    Trash trash;
    while (trash_.pop(trash)) {
        // A big set: freed in slices across frames, below (a single recording never passes 20 s stereo,
        // 7.7 MB: under the threshold, freed at once as always).
        if (trash.isZones && bytesOf(*static_cast<sampler::SampleZoneSet*>(trash.pointer)) > kFreeAtOnceBytes) {
            big_.push_back(trash);
            continue;
        }
        destroy(trash);
    }
    freeBig(kFreeAtOnceBytes);
}

void Engine::freeBig(long long budget) {
    while (!big_.empty()) {
        sampler::SampleZoneSet* set = static_cast<sampler::SampleZoneSet*>(big_.front().pointer);
        if (set->zones.empty()) { // every zone gone: the set itself
            big_.erase(big_.begin());
            delete set;
            continue; // (no bytes in it: no budget spent)
        }
        const sampler::SampleZone& zone = set->zones.back();
        const long long bytes = static_cast<long long>((zone.data.capacity() + zone.right.capacity()) * sizeof(float));
        sampleBytes_.fetch_sub(bytes, std::memory_order_relaxed);
        sampleBytesFreed_.fetch_add(bytes, std::memory_order_relaxed);
        set->zones.pop_back();
        budget -= bytes;
        if (budget <= 0) break;
    }
}

void Engine::bin(const Trash& trash) {
    if (!trash.pointer) return;
    if (trash_.push(trash)) return;
    if (heldCount_ < kHeldTrash) {
        heldTrash_[heldCount_++] = trash;
        heldNow_.store(heldCount_, std::memory_order_relaxed);
        return;
    }
    trashLost_.fetch_add(1, std::memory_order_relaxed); // leaked rather than freed here
}

void Engine::binHeld() {
    if (heldCount_ == 0) return;
    int kept = 0;
    for (int i = 0; i < heldCount_; ++i)
        if (!trash_.push(heldTrash_[i])) heldTrash_[kept++] = heldTrash_[i];
    heldCount_ = kept;
    heldNow_.store(heldCount_, std::memory_order_relaxed);
}

// The slot a "track" number and a slot number name: a track's, the master's or a bus's.
std::unique_ptr<Effect>* Engine::effectPlace(int track, int slot, SlotFade** fade) {
    if (slot < 0 || slot >= slotsOf(track)) return nullptr;
    const int bus = busOfTrack(track);
    if (fade) *fade = bus >= 0 ? &busFades_[bus] : (track == kMasterTrack ? &masterFades_[slot] : &tracks_[track].fades[slot]);
    return bus >= 0 ? &busEffects_[bus] : (track == kMasterTrack ? &masterEffects_[slot] : &tracks_[track].effects[slot]);
}

bool Engine::setEffect(int track, int slot, EffectKind kind) {
    if (slot < 0 || slot >= slotsOf(track)) return false;
    // A bus holds its own kind (ECHO a delay, SPACE a reverb) or nothing. Anything
    // else there would give the track's sound back a second time: a FILTER has no
    // "what it adds" to give alone.
    if (busOfTrack(track) >= 0 && kind != EffectKind::None && effectBus(kind) != busOfTrack(track)) return false;
    std::unique_ptr<Effect> effect = makeEffect(kind, sampleRate_, 120.f); // the audio thread tells it the real tempo
    if (effect && busOfTrack(track) >= 0) {
        effect->setOnBus(true);
        for (int i = 0; i < effectInfo(kind).params; ++i) effect->setParam(i, effectDefault(kind, i, true)); // LEVEL at full
    }
    Command c;
    c.type = Command::InstallEffect;
    c.track = track;
    c.a = slot;
    c.b = busOfTrack(track) >= 0 ? effectMixParam(kind) : -1; // on a bus: which setting is its LEVEL (the engine's to apply)
    for (int i = 0; i < kEffectParams && kind != EffectKind::None; ++i)
        if (effectChoices(kind, i) > 0) c.c |= 1 << i; // which settings are choices: a MOD never moves one
    c.pointer = effect.get();
    if (!send(c)) return false; // counted: a loss is mended by sending the song again
    effect.release(); // the audio thread hands the old one back through the trash
    // Its settings as it starts, said out loud: automation needs to know where each knob rests.
    if (validTrack(track) && kind != EffectKind::None) {
        Command p;
        p.type = Command::SetEffectParam;
        p.track = track;
        p.a = slot;
        for (int i = 0; i < effectInfo(kind).params; ++i) {
            p.b = i;
            p.value = effectInfo(kind).defaults[i];
            send(p); // a loss here is counted too: where the knobs rest would be unknown
        }
    }
    return true;
}

bool Engine::setTrackSample(int track, std::unique_ptr<SampleData> sample) {
    if (track < 0 || track >= kNumTracks || !claimed_[track] || claimedDrums_[track]) return false;
    Command c;
    c.type = Command::SetTrackSample;
    c.track = track;
    c.pointer = sample.get();
    const long long bytes = sample ? bytesOf(*sample) : 0;
    if (!send(c)) return false; // counted: a loss is mended by sending the song again
    sample.release();
    sampleBytes_.fetch_add(bytes, std::memory_order_relaxed);
    return true;
}

bool Engine::setTrackTable(int track, std::unique_ptr<OwnTable> table) {
    if (track < 0 || track >= kNumTracks || !claimed_[track] || claimedDrums_[track]) return false;
    Command c;
    c.type = Command::SetTrackTable;
    c.track = track;
    c.pointer = table.get();
    const long long bytes = table ? table->bytes() : 0;
    if (!send(c)) return false; // counted: a loss is mended by sending the song again
    table.release();
    sampleBytes_.fetch_add(bytes, std::memory_order_relaxed);
    return true;
}

bool Engine::setTrackZones(int track, std::unique_ptr<sampler::SampleZoneSet> zones) {
    if (track < 0 || track >= kNumTracks || !claimed_[track] || claimedDrums_[track]) return false;
    Command c;
    c.type = Command::SetTrackZones;
    c.track = track;
    c.pointer = zones.get();
    const long long bytes = zones ? bytesOf(*zones) : 0;
    if (!send(c)) return false; // counted: a loss is mended by sending the song again
    zones.release();
    sampleBytes_.fetch_add(bytes, std::memory_order_relaxed);
    return true;
}

bool Engine::setLaneSample(int track, int lane, std::unique_ptr<SampleData> sample) {
    if (track < 0 || track >= kNumTracks || lane < 0 || lane >= kDrumLanes || !claimedDrums_[track]) return false;
    Command c;
    c.type = Command::SetLaneSample;
    c.track = track;
    c.a = lane;
    c.pointer = sample.get();
    const long long bytes = sample ? bytesOf(*sample) : 0;
    if (!send(c)) return false; // counted: a loss is mended by sending the song again
    sample.release(); // the audio thread hands the old one back through the trash
    sampleBytes_.fetch_add(bytes, std::memory_order_relaxed);
    return true;
}

bool Engine::setTrackFrozen(int track, std::unique_ptr<FrozenTake> froze) {
    if (track < 0 || track >= kNumTracks || (!claimed_[track] && !claimedDrums_[track])) return false;
    Command c;
    c.type = Command::SetTrackFrozen;
    c.track = track;
    c.pointer = froze.get();
    const long long bytes = froze ? bytesOf(*froze) : 0;
    if (!send(c)) return false; // counted: a loss is mended by sending the song again
    froze.release();
    sampleBytes_.fetch_add(bytes, std::memory_order_relaxed);
    return true;
}

std::vector<float> Engine::lastBar(int* steps) const {
    Caught caught = lastBars(1);
    if (steps) *steps = caught.steps;
    // Both sides mixed to one, as the one ring held it before STEREO (0.5 * (L + R), to the bit).
    for (std::size_t i = 0; i < caught.sound.size() && i < caught.right.size(); ++i) caught.sound[i] = 0.5f * (caught.sound[i] + caught.right[i]);
    return std::move(caught.sound);
}

Engine::Caught Engine::lastBars(int bars, int track) const {
    bars = bars < 1 ? 1 : (bars > kCatchMostBars ? kCatchMostBars : bars);
    const bool alone = track >= 0;
    const std::atomic<float>* ring = alone ? trackCaught_.get() : caught_.get();
    const std::atomic<float>* ringR = alone ? trackCaughtR_.get() : caughtR_.get();
    Caught out;
    std::uint64_t now = 0, lines[kCatchMostBars + 1] = {};
    int steps[kCatchMostBars + 1] = {};
    int whole = 0;
    std::uint64_t from = 0; // the first frame the ring holds of what is asked for
    // The bar lines of this run, read with a check: read again if the audio thread drew one meanwhile.
    for (int tries = 0; tries < 8; ++tries) {
        const std::uint64_t count = lineCount_.load(std::memory_order_acquire), run = runFrom_.load(std::memory_order_acquire);
        const int follows = following_.load(std::memory_order_acquire);
        const std::uint64_t followFrom = followFrom_.load(std::memory_order_relaxed);
        now = caughtCount_.load(std::memory_order_relaxed);
        const std::uint64_t have = count - run < static_cast<std::uint64_t>(kBarLinesKept) ? count - run : kBarLinesKept;
        whole = have >= 1 ? static_cast<int>(have) - 1 : 0;
        if (whole > bars) whole = bars;
        for (int j = 0; j <= whole; ++j) {
            const std::uint64_t n = count - 1 - static_cast<std::uint64_t>(whole) + static_cast<std::uint64_t>(j);
            lines[j] = lineAt_[n % kBarLinesKept].load(std::memory_order_relaxed);
            steps[j] = lineSteps_[n % kBarLinesKept].load(std::memory_order_relaxed);
        }
        from = now > static_cast<std::uint64_t>(kCatchFrames) ? now - kCatchFrames : 0;
        if (alone) {
            if (follows != track) return out; // the ring holds another track (or none): nothing of this one
            if (followFrom > from) from = followFrom;
        }
        if (lineCount_.load(std::memory_order_acquire) == count && runFrom_.load(std::memory_order_acquire) == run &&
            following_.load(std::memory_order_acquire) == follows)
            break;
    }
    // The most whole bars, up to `bars`, that the ring still holds (of the track: since it began following it).
    int b = whole;
    while (b > 0 && (lines[whole - b] < from || lines[whole] - lines[whole - b] > static_cast<std::uint64_t>(kCatchLongest))) --b;
    std::uint64_t end = now;
    int frames = 0;
    if (b > 0) {
        end = lines[whole];
        frames = static_cast<int>(end - lines[whole - b]);
        out.bars = b;
        out.steps = 0;
        for (int j = whole - b + 1; j <= whole; ++j) out.steps += steps[j];
    } else {
        // No whole bar: `bars` bars' worth up to now (no more than the ring holds of it).
        const int bar = barFramesNow_.load(std::memory_order_relaxed);
        // (Of the mix, from before the engine began is silence; of a track, only what was heard of it.)
        std::uint64_t most = alone ? now - from : static_cast<std::uint64_t>(kCatchLongest);
        if (most > static_cast<std::uint64_t>(kCatchLongest)) most = kCatchLongest;
        frames = bars * bar;
        if (static_cast<std::uint64_t>(frames) > most) frames = static_cast<int>(most);
        out.steps = frames == bars * bar ? kSteps * bars : static_cast<int>(std::lround(static_cast<double>(frames) * kSteps / (bar > 0 ? bar : 1)));
        if (out.steps < 1) out.steps = 1;
        if (alone && frames <= 0) return out;
    }
    out.sound.assign(static_cast<std::size_t>(frames), 0.f);
    out.right.assign(static_cast<std::size_t>(frames), 0.f);
    for (int i = 0; i < frames; ++i) {
        const std::uint64_t back = static_cast<std::uint64_t>(frames - i);
        if (back > end) continue; // before the engine began: silence
        out.sound[static_cast<std::size_t>(i)] = ring[(end - back) % kCatchFrames].load(std::memory_order_relaxed);
        out.right[static_cast<std::size_t>(i)] = ringR[(end - back) % kCatchFrames].load(std::memory_order_relaxed);
    }
    return out;
}

bool Engine::removeTrack(int track) {
    if (!validTrack(track) || !claimed_[track]) return false;
    Command c;
    c.type = Command::RemoveInstrument;
    c.track = track;
    if (!send(c)) return false;
    claimed_[track] = false;
    claimedDrums_[track] = false;
    return true;
}

bool Engine::setTrackImage(int track, std::unique_ptr<TrackImage> image) {
    if (!validTrack(track) || !image) return false;
    Command c;
    c.type = Command::SetTrackImage;
    c.track = track;
    c.pointer = image.get();
    if (!send(c)) return false;
    image.release(); // send() made it into stores, which the audio thread takes, and freed it
    return true;
}

Engine::SceneStore* Engine::blankScene() {
    static SceneStore blank;
    return &blank;
}

Engine::SceneLaneStore* Engine::blankLanes() {
    static SceneLaneStore blank;
    return &blank;
}

Engine::SceneMove::~SceneMove() {
    for (SceneStore* scene : scenes) delete scene;
    delete lanes;
}

Engine::SceneLaneSet::~SceneLaneSet() {
    for (SceneLaneStore* lanes : scenes) delete lanes;
}

bool Engine::blankStillBlank() {
    static const SceneStore fresh;
    const SceneStore& blank = *blankScene();
    if (blank.bars != 1 || std::memcmp(blank.drums, fresh.drums, sizeof fresh.drums) != 0 || // (DrumScene has no padding)
        std::memcmp(blank.automation, fresh.automation, sizeof fresh.automation) != 0) return false;
    for (int bar = 0; bar < kMaxBars; ++bar)
        for (int i = 0; i < kMaxNotes; ++i) {
            const Note& n = blank.notes[bar][i];
            if (n.velocity != 0.f || n.length != 0.f || n.nudge != 0.f || n.hold != 0.f || n.step || n.pitch || n.ratchet || n.glide || n.piece || n.throwTo || n.how ||
                std::memcmp(&n.play, &fresh.notes[bar][i].play, sizeof n.play) != 0) return false;
        }
    return true;
}

Engine::SceneStore* Engine::writable(const Command& c) {
    return validTrack(c.track) && validScene(c.scene) ? written(tracks_[c.track].scenes[c.scene]) : nullptr;
}

int Engine::scenesGiven(int track) const {
    if (!validTrack(track)) return 0;
    int count = 0;
    for (std::uint64_t bits = given_[track]; bits; bits &= bits - 1) ++count;
    return count;
}

// Would this write leave a scene with no store of its own as the blank one has it? (Then it needs
// none: the audio thread finds the blank store and leaves it be.) Each is exactly what the
// command's case in apply() would write: a step emptied, a nudge of 0, a chance of 1, a condition
// of 0, a start of 0, an empty note, a cell of one bar, a step of automation with nothing on it.
bool Engine::leavesBlank(const Command& c) {
    switch (c.type) {
    case Command::SetStep: return !(c.value > 0.f);
    case Command::SetStepNudge: return c.value == 0.f;
    case Command::SetStepChance: return c.value >= 1.f;
    case Command::SetStepCond: return c.value < 0.5f;
    case Command::SetStepStart: return c.value <= 0.f;
    case Command::SetNote: return !(c.value > 0.f);
    case Command::SetCellBars: return c.a <= 1;
    case Command::SetCellFill: return c.a == 0;
    case Command::SetAutomation: return c.value < 0.f;
    default: return false; // (SetStepFx: given a store, as the app sends it only for a hit that has some)
    }
}

bool Engine::send(const Command& command) {
    const auto push = [this](const Command& c) {
        if (commands_.push(c)) return true;
        dropped_.fetch_add(1, std::memory_order_relaxed);
        return false;
    };
    switch (command.type) {
    case Command::SetStep:
    case Command::SetStepNudge:
    case Command::SetStepChance:
    case Command::SetStepStart:
    case Command::SetStepFx:
    case Command::SetNote:
    case Command::SetNoteChance:
    case Command::SetCellBars:
    case Command::SetCellFill:
    case Command::SetAutomation: {
        const int t = command.track, scene = command.scene;
        if (validTrack(t) && validScene(scene) && !((given_[t] >> scene) & 1) && !leavesBlank(command)) {
            // The scene's store first, then the write into it: both go, or neither.
            if (!commands_.hasRoom(2)) {
                dropped_.fetch_add(1, std::memory_order_relaxed);
                return false;
            }
            Command give;
            give.type = Command::GiveScene;
            give.track = t;
            give.scene = scene;
            give.pointer = new SceneStore;
            if (!push(give)) {
                delete static_cast<SceneStore*>(give.pointer);
                return false;
            }
            given_[t] |= std::uint64_t(1) << scene;
        }
        return push(command);
    }
    case Command::RemoveInstrument: {
        Command c = command;
        // A holder for the track's stores to go back in, when it has any (one thing in the trash).
        std::unique_ptr<SceneSet> holder(validTrack(c.track) && given_[c.track] != 0 ? new SceneSet : nullptr);
        c.pointer = holder.get();
        if (!push(c)) return false;
        holder.release();
        if (validTrack(c.track)) given_[c.track] = 0;
        return true;
    }
    case Command::SetSceneAutomation: {
        // THE SCENE'S LANES: as a track's scene, the store first, then the write into it: both go, or neither.
        const int scene = command.scene;
        if (validScene(scene) && !((lanesGiven_ >> scene) & 1) && command.value >= 0.f) {
            if (!commands_.hasRoom(2)) {
                dropped_.fetch_add(1, std::memory_order_relaxed);
                return false;
            }
            Command give;
            give.type = Command::GiveSceneLanes;
            give.scene = scene;
            give.pointer = new SceneLaneStore;
            if (!push(give)) {
                delete static_cast<SceneLaneStore*>(give.pointer);
                return false;
            }
            lanesGiven_ |= std::uint64_t(1) << scene;
        }
        return push(command);
    }
    case Command::SetTrackImage: {
        // The image made into the engine's stores here, a store for each scene that holds something
        // (or whose cell is longer than a bar): the audio thread only swaps them in.
        if (!command.pointer) return push(command);
        const TrackImage& image = *static_cast<const TrackImage*>(command.pointer);
        std::unique_ptr<SceneSet> set(new SceneSet);
        std::uint64_t has = 0;
        for (int scene = 0; scene < kMaxScenes; ++scene) {
            const SceneImage* from = image.scenes[scene].get();
            if (!from && image.bars[scene] == 1 && !image.fill[scene]) continue;
            SceneStore* store = new SceneStore;
            set->scenes[scene] = store;
            if (from) {
                sceneIn(*store, from->level, from->nudge, from->chance, from->start, from->cond, from->fx, from->notes, image.bars[scene], image.fill[scene], from->automation);
            } else { // (nothing in it but its length, or its FILL on)
                store->bars = static_cast<std::uint8_t>(image.bars[scene] < 1 ? 1 : (image.bars[scene] > kMaxBars ? kMaxBars : image.bars[scene]));
                store->fill = image.fill[scene] ? 1 : 0;
            }
            has |= std::uint64_t(1) << scene;
        }
        for (int lane = 0; lane < kDrumLanes; ++lane) {
            set->laneLevel[lane] = image.laneLevel[lane];
            set->lanePart[lane] = image.lanePart[lane];
        }
        Command c = command;
        c.pointer = set.get();
        if (!push(c)) return false; // (the image is still the caller's)
        set.release();
        delete &image;
        if (validTrack(c.track)) given_[c.track] = has;
        return true;
    }
    default:
        return push(command);
    }
}

bool Engine::setSceneLanes(const float* const* lanes) {
    std::unique_ptr<SceneLaneSet> set(new SceneLaneSet);
    std::uint64_t has = 0;
    for (int scene = 0; lanes && scene < kMaxScenes; ++scene) {
        if (!lanes[scene]) continue;
        SceneLaneStore* store = new SceneLaneStore;
        set->scenes[scene] = store;
        for (int i = 0; i < kSceneLanes * kAutoSteps; ++i) {
            const float v = lanes[scene][i];
            store->automation[i] = v >= 0.f ? (v > 1.f ? 1.f : v) : kAutoNone; // (not a number: nothing there)
        }
        has |= std::uint64_t(1) << scene;
    }
    Command c;
    c.type = Command::SetSceneLanes;
    c.pointer = set.get();
    if (!send(c)) return false;
    set.release();
    lanesGiven_ = has;
    return true;
}

// The bits of given_ moved as ScenesMoved moves the stores (apply): the same scenes, the same way.
void Engine::moveGiven(int from, int by, const std::unique_ptr<SceneImage>* scenes, bool lanes) {
    const int last = kMaxScenes - 1;
    const bool in = by == 1 && validScene(from), out = by == -1 && from >= 1 && validScene(from);
    if (!in && !out) return;
    const int gone = in ? last : from - 1, made = in ? from : last;
    for (int scene = gone; scene != made; scene -= by) { // the scene's lanes, as a track's stores
        const std::uint64_t bit = std::uint64_t(1) << scene;
        lanesGiven_ = ((lanesGiven_ >> (scene - by)) & 1) ? (lanesGiven_ | bit) : (lanesGiven_ & ~bit);
    }
    lanesGiven_ = lanes ? (lanesGiven_ | (std::uint64_t(1) << made)) : (lanesGiven_ & ~(std::uint64_t(1) << made));
    for (int t = 0; t < kNumTracks; ++t) {
        std::uint64_t& bits = given_[t];
        for (int scene = gone; scene != made; scene -= by) {
            const std::uint64_t bit = std::uint64_t(1) << scene;
            bits = ((bits >> (scene - by)) & 1) ? (bits | bit) : (bits & ~bit);
        }
        const std::uint64_t bit = std::uint64_t(1) << made;
        bits = scenes && scenes[t] ? (bits | bit) : (bits & ~bit);
    }
}

bool Engine::moveScenes(int from, int by, const std::unique_ptr<SceneImage>* scenes, int sceneCount, int repeats, int steps, const float* sceneLanes) {
    std::unique_ptr<SceneMove> move(new SceneMove);
    if (sceneLanes) {
        move->lanes = new SceneLaneStore;
        for (int i = 0; i < kSceneLanes * kAutoSteps; ++i) {
            const float v = sceneLanes[i];
            move->lanes->automation[i] = v >= 0.f ? (v > 1.f ? 1.f : v) : kAutoNone;
        }
    }
    for (int t = 0; scenes && t < kNumTracks; ++t) {
        if (!scenes[t]) continue;
        const SceneImage& image = *scenes[t];
        move->scenes[t] = new SceneStore;
        sceneIn(*move->scenes[t], image.level, image.nudge, image.chance, image.start, image.cond, image.fx, image.notes, image.bars, image.fill, image.automation);
    }
    Command c;
    c.type = Command::ScenesMoved;
    c.a = from;
    c.b = by;
    c.c = repeats;
    c.d = steps;
    c.scene = sceneCount;
    c.pointer = move.get();
    if (!send(c)) return false;
    move.release(); // the audio thread hands it back through the trash, with the scenes that went
    moveGiven(from, by, scenes, sceneLanes != nullptr);
    return true;
}

void Engine::sceneIn(SceneStore& to, const float (*level)[kDrumLanes][kSteps], const float (*nudge)[kDrumLanes][kSteps], const float (*chance)[kDrumLanes][kSteps],
                     const float (*start)[kDrumLanes][kSteps], const std::uint8_t (*cond)[kDrumLanes][kSteps], const StepFx (*fx)[kDrumLanes][kSteps],
                     const TrackImage::Note (*notes)[kMaxNotes], int bars, bool fill, const float* automation) {
    to.bars = static_cast<std::uint8_t>(bars < 1 ? 1 : (bars > kMaxBars ? kMaxBars : bars));
    to.fill = fill ? 1 : 0;
    for (int bar = 0; bar < kMaxBars; ++bar) {
        for (int lane = 0; lane < kDrumLanes; ++lane)
            for (int step = 0; step < kSteps; ++step) {
                to.drums[bar].level[lane][step] = level[bar][lane][step];
                to.drums[bar].nudge[lane][step] = nudge[bar][lane][step];
                to.drums[bar].chance[lane][step] = chance[bar][lane][step];
                to.drums[bar].start[lane][step] = start[bar][lane][step];
                to.drums[bar].cond[lane][step] = cond[bar][lane][step] < kCondChoices ? cond[bar][lane][step] : kCondOff;
                to.drums[bar].fx[lane][step] = fx[bar][lane][step];
            }
        for (int slot = 0; slot < kMaxNotes; ++slot) {
            const TrackImage::Note& from = notes[bar][slot];
            Note& note = to.notes[bar][slot];
            // Held as SetNote holds one (review 2026-11-23: a pitch over 127 here wrote past a track's
            // `offIn` and `keysHeld`; the app holds them today, the engine did not).
            const bool sound = from.velocity > 0.f && std::isfinite(from.velocity) && from.step < kSteps && from.pitch <= 127 &&
                               std::isfinite(from.length) && from.length >= kShortestNote;
            note.step = sound ? from.step : 0;
            note.pitch = sound ? from.pitch : 0;
            note.length = sound ? (from.length > 255.f ? 255.f : from.length) : 0.f;
            note.nudge = sound && std::isfinite(from.nudge) ? (from.nudge < -0.5f ? -0.5f : (from.nudge > 0.5f ? 0.5f : from.nudge)) : 0.f;
            note.velocity = sound ? (from.velocity > 1.f ? 1.f : from.velocity) : 0.f;
            note.ratchet = static_cast<std::uint8_t>(sound ? (from.ratchet > kMaxRatchet ? kMaxRatchet : from.ratchet) : 0);
            note.glide = static_cast<std::uint8_t>(sound ? glideKind(from.glide) : kGlideOff);
            note.throwTo = static_cast<std::uint8_t>(sound ? from.throwTo & 3 : 0);
            note.chance = sound && std::isfinite(from.chance) ? (from.chance < 0.f ? 0.f : (from.chance > 1.f ? 1.f : from.chance)) : 1.f;
            note.cond = static_cast<std::uint8_t>(sound && from.cond < kCondChoices ? from.cond : kCondOff);
            note.play = chordPlayChecked(from.play, 8);
        }
    }
    for (int i = 0; i < kAutoLanes * kAutoSteps; ++i) to.automation[i] = automation ? automation[i] : kAutoNone;
}

void Engine::prepare(float sampleRate) {
    sampleRate_ = sampleRate;
    // The METRONOME's click: 30 ms of a sine, a beat at 1.5 kHz and a bar's first beat at 2.5 kHz and
    // louder, a 0.5 ms rise and a 6 ms fall to nothing by its end.
    clickLength_ = static_cast<int>(0.03f * sampleRate);
    if (clickLength_ > kClickMost) clickLength_ = kClickMost;
    clickAt_ = -1;
    for (int which = 0; which < 2; ++which) {
        const double hz = which ? 2500.0 : 1500.0, level = which ? 0.45 : 0.3;
        for (int i = 0; i < kClickMost; ++i) {
            const double t = i / static_cast<double>(sampleRate);
            const double rise = t < 0.0005 ? t / 0.0005 : 1.0, fall = std::exp(-t / 0.006) * (1.0 - static_cast<double>(i) / clickLength_);
            clickWave_[which][i] = i < clickLength_ ? static_cast<float>(level * rise * fall * std::sin(2.0 * 3.14159265358979 * hz * t)) : 0.f;
        }
    }
    samplesPerStep_ = static_cast<double>(sampleRate_) * 60.0 / tempo_ / 4.0;
    const DrumKit& kit = DrumKit::builtIn(sampleRate); // one for every engine at this rate
    for (int t = 0; t < kNumTracks; ++t) // a setup call: a track still fading out goes now
        if (tracks_[t].going) takeAway(t);
    going_ = 0;
    for (Track& track : tracks_) {
        track.drums.setKit(&kit);
        track.drums.prepare(sampleRate);
        if (track.synth) track.synth->prepare(sampleRate);
        for (auto& effect : track.effects) {
            if (effect) {
                effect->prepare(sampleRate);
                effect->reset();
            }
        }
        for (SlotFade& fade : track.fades) fade = SlotFade(); // a setup call: free to free
        for (int bus = 0; bus < kBuses; ++bus) {
            track.throwLeft[bus] = 0.0;
            track.throwNow[bus] = 0.f;
        }
    }
    for (auto& effect : masterEffects_) {
        if (effect) {
            effect->prepare(sampleRate);
            effect->reset();
        }
    }
    for (SlotFade& fade : masterFades_) fade = SlotFade();
    for (int bus = 0; bus < kBuses; ++bus) {
        if (busEffects_[bus]) {
            busEffects_[bus]->prepare(sampleRate);
            busEffects_[bus]->reset();
        }
        busFades_[bus] = SlotFade();
        busAwake_[bus].store(false, std::memory_order_relaxed);
        busQuietFrames_[bus] = 0;
        busLevelNow_[bus] = busLevel_[bus];
    }
}

void Engine::setBusEffect(int bus, std::unique_ptr<Effect> effect) {
    if (bus < 0 || bus >= kBuses) return;
    if (effect) {
        effect->prepare(sampleRate_);
        effect->setOnBus(true);
        effect->setTake(take_);
    }
    busEffects_[bus] = std::move(effect);
    busFades_[bus] = SlotFade();
    busMix_[bus] = -1; // an effect handed over whole keeps its own MIX
    busLevel_[bus] = busLevelNow_[bus] = 1.f;
}

void Engine::setTrackEffect(int track, int slot, std::unique_ptr<Effect> effect) {
    if (!validTrack(track) || slot < 0 || slot >= kTrackSlots) return;
    if (effect) effect->prepare(sampleRate_), effect->setTake(take_);
    tracks_[track].effects[slot] = std::move(effect);
    tracks_[track].fades[slot] = SlotFade();
}

void Engine::setMasterEffect(int slot, std::unique_ptr<Effect> effect) {
    if (slot < 0 || slot >= kMasterSlots) return;
    if (effect) effect->prepare(sampleRate_), effect->setTake(take_);
    masterEffects_[slot] = std::move(effect);
    masterFades_[slot] = SlotFade();
}

// ---- an effect goes into a slot, or out of it, without a click ----------------------------

// On the audio thread, between chunks. The one in the slot becomes the one
// that is leaving, and a fade starts. Nothing is freed here: the leaving one
// is handed to the trash when its fade is done (binLeaving).
void Engine::swapEffect(std::unique_ptr<Effect>& place, SlotFade& fade, Effect* incoming) {
    if (fade.leaving) {
        // Swapped again inside the 10 ms of the last swap. The one that was
        // still fading out goes now; the fade starts over from the one in the slot.
        Trash trash;
        trash.isEffect = true;
        trash.pointer = fade.leaving.release();
        bin(trash);
    }
    if (!place && !incoming) return; // empty, and still empty
    fade.leaving = std::move(place);
    place.reset(incoming);
    fade.total = static_cast<int>(kSwapFadeSeconds * sampleRate_);
    if (fade.total < 1) fade.total = 1;
    fade.left = fade.total;
}

// One slot's work on a chunk. With no fade under way this is the effect's own
// process() and nothing else, so a song sounds as it always did.
void Engine::runSlot(std::unique_ptr<Effect>& place, SlotFade& fade, float* left, float* right, int frames, bool bus, unsigned hits) {
    if (hits) {
        if (place) place->drumHits(hits);
        if (fade.leaving) fade.leaving->drumHits(hits);
    }
    const auto silence = [&](float* l, float* r) {
        for (int i = 0; i < frames; ++i) l[i] = r[i] = 0.f;
    };
    if (fade.left <= 0) {
        if (place) place->process(left, right, frames);
        return; // (a bus with no effect is not run at all: runBuses)
    }
    // Both run on the same sound coming in: `was` is the slot as it was.
    float wasL[kMaxBlock], wasR[kMaxBlock];
    for (int i = 0; i < frames; ++i) {
        wasL[i] = left[i];
        wasR[i] = right[i];
    }
    if (fade.leaving) fade.leaving->process(wasL, wasR, frames);
    else if (bus) silence(wasL, wasR);
    if (place) place->process(left, right, frames);
    else if (bus) silence(left, right);
    // A straight slide: the two are mostly the same sound, so they add in step.
    const float each = 1.f / static_cast<float>(fade.total);
    for (int i = 0; i < frames && fade.left > 0; ++i) {
        --fade.left;
        const float old = static_cast<float>(fade.left) * each; // 1 down to 0
        left[i] += old * (wasL[i] - left[i]);
        right[i] += old * (wasR[i] - right[i]);
    }
}

// A fade that has finished: its old effect goes to the trash, to be freed off
// the audio thread. Only the audio thread calls this and only when no helper
// is rendering, because the trash queue takes from one thread.
void Engine::binLeaving(SlotFade& fade) {
    if (fade.left > 0 || !fade.leaving) return;
    Trash trash;
    trash.isEffect = true;
    trash.pointer = fade.leaving.release();
    bin(trash); // if full: held, and tried again at the end of the chunk
}

bool Engine::addDrumTrack(int track) {
    if (!validTrack(track) || claimed_[track]) return false;
    Command c;
    c.type = Command::InstallDrums;
    c.track = track;
    if (!send(c)) return false;
    claimed_[track] = true;
    claimedDrums_[track] = true;
    return true;
}

bool Engine::addSynthTrack(int track, SynthKind kind) {
    if (!validTrack(track) || claimed_[track]) return false;
    std::unique_ptr<Instrument> synth;
    if (kind == SynthKind::Sampler) synth.reset(new Sampler);
    else if (kind == SynthKind::Jx3p) synth.reset(new Jx3p);
    else if (kind == SynthKind::Fm6) synth.reset(new Fm6);
    else if (kind == SynthKind::Physic) synth.reset(new Physic);
    else if (kind == SynthKind::Acid) synth.reset(new Acid);
    else if (kind == SynthKind::Cloud) synth.reset(new Cloud);
    else if (kind == SynthKind::Morph) synth.reset(new Morph);
    else if (kind == SynthKind::Clairaudient) synth.reset(new Clairaudient);
    else if (kind == SynthKind::Legion) synth.reset(new Legion);
    else if (kind == SynthKind::Torsion) synth.reset(new Torsion);
    else if (kind == SynthKind::Weave) synth.reset(new Weave);
    else synth.reset(new Phazed);
    if (!synth->ok()) return false;
    synth->prepare(sampleRate_);
    Command c;
    c.type = Command::InstallSynth;
    c.track = track;
    c.pointer = synth.get();
    if (!send(c)) return false;
    synth.release(); // the audio thread owns it from here
    claimed_[track] = true;
    return true;
}

int Engine::grainPlaces(int track, float* places, int most) const {
    if (!validTrack(track)) return -1;
    const Track& t = tracks_[track];
    int count = t.grainCount.load(std::memory_order_relaxed);
    if (count > most) count = most;
    for (int i = 0; i < count; ++i) places[i] = t.grainAt[i].load(std::memory_order_relaxed);
    return count;
}

float Engine::effectMeter(int track, int slot, int which) const {
    if (slot < 0 || slot >= slotsOf(track) || busOfTrack(track) >= 0 || which < 0 || which > 1) return 0.f; // a bus holds a delay or a reverb: nothing to show
    return (track == kMasterTrack ? masterMeters_[slot][which] : tracks_[track].meters[slot][which]).load(std::memory_order_relaxed);
}

int Engine::effectKindIn(int track, int slot) const {
    if (slot < 0 || slot >= slotsOf(track)) return 0;
    if (busOfTrack(track) >= 0) return busKinds_[busOfTrack(track)].load(std::memory_order_relaxed);
    return (track == kMasterTrack ? masterKinds_[slot] : tracks_[track].kinds[slot]).load(std::memory_order_relaxed);
}

float Engine::trackPeak(int track) const {
    return validTrack(track) ? tracks_[track].peak.load(std::memory_order_relaxed) : 0.f;
}

void Engine::readScope(float* out, int count) const {
    if (count > kScopeSize) count = kScopeSize;
    const unsigned written = scopeWritten_.load(std::memory_order_relaxed);
    for (int i = 0; i < count; ++i) {
        out[i] = scope_[(written - static_cast<unsigned>(count) + static_cast<unsigned>(i)) % kScopeSize].load(std::memory_order_relaxed);
    }
}

void Engine::letGoOfAuditions() {
    for (Track& track : tracks_) {
        if (!track.synth) continue;
        track.auditioned.each([&](int key) {
            track.auditioned.clear(key);
            if (track.offIn[key] < kNoNote) return; // the song's note on the key plays on (as an audition's NoteOff)
            track.synth->noteOff(key);
        });
    }
}

void Engine::letGoOfNotes(bool stopping) {
    for (Track& track : tracks_) {
        if (!track.synth) continue;
        if (stopping) track.synth->stopNotes(); // (every synth but PHYSIC: its allNotesOff, as always)
        else track.synth->allNotesOff();
        for (double& off : track.offIn) off = kNoNote;
        track.keysHeld.clearAll();
        track.auditioned.clearAll(); // (every key let go: an audition's NoteOff lost meanwhile cannot hold one for ever)
    }
    closeThrows();
}

// The notes are let go, so the sends their THROWs held open shut too: each slides down over
// kSendGlideSeconds from here (feedBuses). Nothing is left open by a Stop or a panic.
void Engine::closeThrows() {
    for (Track& track : tracks_)
        for (double& left : track.throwLeft) left = 0.0;
}

namespace {
constexpr std::uint8_t kLaterPiece = 255; // Note::piece of a ratchet's notes after its first
}

namespace {
// HUMAN LEVEL: a note's level this time, for the `which`-th roll of this playing of its chord.
// `share`: how much of its amount it plays (the track's FEEL is halved on a main beat: noteLevelShare).
float humanLevel(float level, const ChordPlay& play, std::uint32_t seed, int which, double share = 1.0) {
    if (play.level == 0) return level;
    const double to = level * (1.0 + play.level * share * 0.01 * kHumanLevelMost * chordSigned(seed, kRollLevel, which));
    return static_cast<float>(to > 1.0 ? 1.0 : (to < 0.02 ? 0.02 : to));
}
// HUMAN TIME in an arpeggio: how far its note `m` is moved, in samples (never more than a
// quarter of the way to the next note).
double arpMoved(const ChordPlay& play, std::uint32_t seed, long m, double samplesPerMs, double samplesPerStep) {
    if (play.time == 0) return 0.0;
    double most = play.time * 0.01 * kHumanTimeMs * samplesPerMs;
    const double room = kHumanMostOfGap * arpeggioGap(play.strum) * samplesPerStep;
    if (most > room) most = room;
    return most * chordSigned(seed, kRollTime, static_cast<int>(m));
}
}

// Play a pattern's note now, or set it waiting.
void Engine::startNote(Track& track, const Note& note, double delaySamples, double at, double strikeAt) {
    if (strikeAt == kSameStrike) strikeAt = at;
    // CLOCK DIVIDE (div_rule.hpp): a step of its own is this many of the song's (1: as ever, exactly).
    const double divScale = 1.0 / track.divRate_;
    // A CONDITIONAL TRIG (cond_rule.hpp): this pass plays it or not. Before the telling and the
    // chance: conditioned out is as if not there (its keys are no glide-from), and consumes no
    // dice, so the chance rolls after it are as they would have been.
    if (note.piece == 0 && !condFires(note.cond, condPass_, condFillNow_)) return;
    // A PAIRED track's step, the first time through: the note is only told as coming, so that
    // the first note of a moment to begin knows the whole moment (glide_rule.hpp).
    if (telling_) {
        track.trail.tellComing(note.pitch, at, asking_); // (only a pattern's own notes come here: never a ratchet's later piece, never a chord's spread key)
        return;
    }
    // CHANCE, as a drum hit's: one roll for the note. A ratchet's pieces come back through here;
    // they are not rolled again (piece: the note's own is 0), so a ratchet plays whole or not at all.
    if (note.piece == 0 && note.chance < 1.f) {
        dice_ = dice_ * 1664525u + 1013904223u;
        if (static_cast<float>(dice_ >> 8) * (1.f / 16777216.f) >= note.chance) return;
    }
    // A ratchet: the note several times over, evenly, inside its first step. Each is let go just
    // before the next, so it is heard to start again; the last is held for what is left of the
    // note. Only the first of them glides.
    if (note.ratchet >= 2) {
        const int hits = note.ratchet > kMaxRatchet ? kMaxRatchet : note.ratchet;
        const float apart = 1.f / static_cast<float>(hits); // in steps
        for (int k = 0; k < hits; ++k) {
            Note one = note;
            one.ratchet = 0;
            // THROW: the first piece opens the send for the whole note, so it does not shut
            // and open again in the gaps between the pieces.
            one.throwTo = k == 0 ? note.throwTo : 0;
            one.hold = note.hold > 0.f ? note.hold : note.length;
            // The first glides, and is there before the second begins. The rest are marked as pieces.
            one.piece = k > 0 ? kLaterPiece : static_cast<std::uint8_t>(hits);
            const float left = note.length - static_cast<float>(k) * apart;
            if (left < kShortestNote) break; // a note shorter than its ratchet: as many as fit
            one.length = k + 1 < hits && left > apart * 0.85f ? apart * 0.85f : left;
            double wait = delaySamples + static_cast<double>(k) * apart * samplesPerStep_ * divScale;
            // (No note reaches this today: the two that carry kWholeFrames, a chord's key and an
            // arpeggio's, come with ratchet 0, since startChordNote counts a chord's pieces itself.
            // An abort here passed every test, 2026-11-15. Kept as a guard, as aheadIsNow is.)
            if (note.how & kWholeFrames) wait = std::ceil(wait);
            startNote(track, one, wait, at, strikeAt + static_cast<double>(static_cast<float>(k) * apart)); // (each piece its own roll)
        }
        return;
    }
    if (delaySamples < 1.0) {
        // A ratchet's later piece finds its key held: another note has begun there since (the one
        // before it of the ratchet was let go in time). That note keeps the key, whole.
        if (note.piece == kLaterPiece && track.offIn[note.pitch] < kNoNote) return;
        if (track.offIn[note.pitch] < kNoNote) track.synth->noteOff(note.pitch); // the same key again
        // A glide: from the key the track last began, for as long as the note says, and no longer
        // than the first piece of a ratchet (glide_rule.hpp: the roll draws it from the same rule).
        // The first note after Play has none to come from.
        // Which key of that moment: the track's GLIDE FROM.
        const bool glides = note.glide != kGlideOff && note.piece != kLaterPiece;
        const int trackIndex = static_cast<int>(&track - tracks_);
        const GlideTrail::From from = glides ? track.trail.from(track.glideFrom, note.pitch, at, takeSeed(glideSeed(trackIndex, at), take_)) : GlideTrail::From();
        // The strike's roll (a synth with dice: PHYSIC), from where and which time it is struck.
        track.synth->noteSeed(takeSeed(physic::strikeSeed(trackIndex, note.pitch, strikeAt), take_));
        track.synth->noteStep(samplesPerStep_ * divScale / sampleRate_);
        // From the note's own key: a tie for a synth that asks for it (ACID), a plain note for the rest.
        if (glides && from.pitch >= 0 && (from.pitch != note.pitch || track.synth->tiesSameKey())) {
            const double steps = glideSteps(note.glide, (at - from.at) / divScale, note.piece) * divScale;
            track.synth->noteOnFrom(note.pitch, note.velocity, from.pitch, static_cast<float>(steps * samplesPerStep_ / sampleRate_));
        } else {
            track.synth->noteOn(note.pitch, note.velocity);
        }
        if (note.piece != kLaterPiece && !(note.how & kUntold)) track.trail.began(note.pitch, at); // (a ratchet's later pieces are the same note still)
        track.offIn[note.pitch] = static_cast<double>(note.length) * samplesPerStep_ * divScale;
        if (note.how & kWholeFrames) track.offIn[note.pitch] = std::ceil(track.offIn[note.pitch]);
        track.keysHeld.set(note.pitch);
        // THROW: the track's send to the bus is held open from here for as long as the note lasts.
        for (int bus = 0; bus < kBuses; ++bus) {
            if (!((note.throwTo >> bus) & 1)) continue;
            const double open = static_cast<double>(note.hold > 0.f ? note.hold : note.length) * samplesPerStep_ * divScale;
            if (open > track.throwLeft[bus]) track.throwLeft[bus] = open;
        }
        return;
    }
    for (int i = 0; i < kMaxNotes * kMaxRatchet; ++i) {
        Track::PendingNote& p = track.pendingNotes[i];
        if (p.velocity > 0.f) continue;
        track.notesWaiting.set(i);
        p.samplesLeft = delaySamples;
        p.pitch = note.pitch;
        p.glide = note.glide;
        p.piece = note.piece;
        p.at = at;
        p.strikeOff = static_cast<float>(strikeAt - at);
        p.velocity = note.velocity;
        p.length = note.length;
        p.throwTo = note.throwTo;
        p.hold = note.hold;
        p.how = note.how;
        p.ahead = asking_;
        return;
    }
    notesLost_.fetch_add(1, std::memory_order_relaxed); // the pool was full: the note is dropped, and counted
}

// DICE (dice_rule.hpp): the note's key moved by its step's roll, in the song's KEY and SCALE, as STEPS lets it;
// the step's every note by the same number of keys let in, so a chord moves as one. The dice at rest (SPREAD OFF):
// the note itself, by the very same path.
const Engine::Note& Engine::diced(Track& track, const Note& note, long key, Note& out) {
    const NoteDice& dice = track.noteDice;
    if (dice.atRest()) return note;
    const unsigned allowed = diceAllowed(scaleMask_, dice.steps);
    const float rolled = diceLoops_->roll(static_cast<int>(&track - tracks_), key, dice.dejaVu, dice.length);
    out = note;
    out.pitch = static_cast<std::uint8_t>(diceMove(note.pitch, scaleKey_, allowed, diceBy(diceShape(rolled, dice.spread, dice.bias), diceAllowedCount(allowed))));
    return out;
}

// A chord's note, when the chord has an effect set: where in the strum it comes, how far
// HUMAN TIME moves it, its level and its length this time round (chord_rule.hpp). Every
// roll is worked out from where the chord is and which time it is being played.
void Engine::startChordNote(Track& track, int slot, const Note& note, bool top, double stepAt, double wait) {
    // A CONDITIONAL TRIG, as a note's: the chord whole or not at all (every key carries its
    // condition, so pieces asked below answer alike). Before the telling, as a note's.
    if (!condFires(note.cond, condPass_, condFillNow_)) return;
    const double divScale = 1.0 / track.divRate_; // CLOCK DIVIDE (div_rule.hpp): its steps in the song's
    // Its chord's own effects, with the track's FEEL under those at OFF; a loose note (a chord of one,
    // count 0) the track's FEEL alone (feel_rule.hpp, notePlay).
    const ChordPlay play = notePlay(note.play, track.noteFeel);
    const bool loose = note.play.count == 0;
    const double nudge = top && note.nudge < 0.f ? 0.0 : static_cast<double>(note.nudge); // (nothing is before the top)
    const double at = stepAt + nudge;                  // the chord's own moment, in steps since Play
    if (telling_) { // (a PAIRED track's step, the first time through: see startNote)
        track.trail.tellComing(note.pitch, at, asking_);
        return;
    }
    // CHANCE, a loose note's, as startNote rolls it: once, here, so a ratchet plays whole or not at all
    // (its pieces below are not rolled again), and before the trail hears of it.
    float chance = note.chance;
    if (loose && chance < 1.f) {
        dice_ = dice_ * 1664525u + 1013904223u;
        if (static_cast<float>(dice_ >> 8) * (1.f / 16777216.f) >= chance) return;
        chance = 1.f;
    }
    // (The bar of its cell, not the scene's number: a scene put into the song or taken out moves
    // the scenes after it, and a chord that is playing must go on as the same chord.)
    // (A loose note's own key in it too: two on one step each go their own way. It is not a chord: no strum is counted.)
    const std::uint32_t seed = loose ? takeSeed(looseSeed(static_cast<int>(&track - tracks_), slot % kMaxBars, note.step, static_cast<long>(stepAt), note.pitch), take_)
                                     : takeSeed(chordSeed(static_cast<int>(&track - tracks_), slot % kMaxBars, note.step, static_cast<long>(stepAt)), take_);
    if (!loose && (seed != track.lastChord || track.strokes < 0)) { // the first of its notes: another chord has begun
        track.lastChord = seed;
        ++track.strokes;
    }
    // ...and how many samples off it is. A whole number, as is everything a chord effect times:
    // a part of a sample is played a sample sooner or later by how the sound is cut into blocks
    // (a nudged note always was), and a performance must not depend on that.
    const double own = std::ceil(wait + nudge * samplesPerStep_);
    // To a glide the chord is one moment, however its notes are spread: its keys are told to
    // the trail then, and say nothing when they sound.
    if (play.timed()) {
        if (own < 1.0) {
            track.trail.began(note.pitch, at);
        } else {
            for (int i = 0; i < kMaxNotes * kMaxRatchet; ++i) {
                Track::PendingNote& p = track.pendingNotes[i];
                if (p.velocity > 0.f) continue;
                track.notesWaiting.set(i);
                p = Track::PendingNote();
                p.samplesLeft = own;
                p.pitch = note.pitch;
                p.velocity = note.velocity;
                p.at = at;
                p.how = kTellOnly;
                p.ahead = asking_;
                break;
            }
        }
    }
    if (play.arpeggio()) {
        // The chord's one clock: this key joins it. (A ratchet is not played in an arpeggio.)
        Track::Arp* arp = nullptr;
        for (auto& a : track.arps)
            if (a.on && !a.begun && a.seed == seed) arp = &a;
        if (!arp) {
            // A clock that is free. (There is always one: at the most one arpeggio is playing,
            // one waits for its nudge and one has been asked a step ahead. If ever there were
            // none, the one playing gives way.)
            for (auto& a : track.arps)
                if (!a.on && !arp) arp = &a;
            for (auto& a : track.arps)
                if (a.begun && !arp) arp = &a;
            if (!arp) arp = &track.arps[0];
            *arp = Track::Arp();
            arp->slot = slot;
            arp->step = note.step;
            arp->on = true;
            arp->seed = seed;
            arp->play = play;
            arp->velocity = note.velocity;
            arp->length = note.length;
            arp->throwTo = note.throwTo;
            arp->glide = note.glide;
            arp->ahead = asking_;
            arp->at = at;
            arp->rate = track.divRate_;
            arp->moved = arpMoved(play, seed, 0, static_cast<double>(sampleRate_) / 1000.0, samplesPerStep_ / track.divRate_);
            if (own + arp->moved < 0.0) arp->moved = -own;
            arp->wait = own + arp->moved;
        }
        arp->pitch[play.index & 7] = note.pitch;
        arp->have |= 1u << (play.index & 7);
        return;
    }
    double late = 0.0; // how long after the chord's own moment this note begins, in samples (below zero: before it)
    const double perMs = static_cast<double>(sampleRate_) / 1000.0;
    { // (STRUM off: no time apart. One key: its place is the first, and it is not moved.)
        // One after another: never over more than half the chord, or half a ratchet's piece.
        const int hits = note.ratchet >= 2 ? (note.ratchet > kMaxRatchet ? kMaxRatchet : note.ratchet) : 1;
        double piece = note.length;
        if (hits > 1 && 1.0 / hits < piece) piece = 1.0 / hits;
        double gap = strumMs(play.strum) * perMs;
        const double room = kStrumMostOfChord * piece * samplesPerStep_ * divScale;
        if (gap * (play.count - 1) > room) gap = room / (play.count - 1);
        late = gap * strumPlace(play.order, play.index, play.count, seed, track.strokes);
    }
    late += play.time * noteTimeShare(play, note.step) * 0.01 * kHumanTimeMs * perMs * chordSigned(seed, kRollTime, play.index);
    if (own + late < 0.0) late = -own; // the song's first chord: its early notes are at the top
    { // Never so late that its last hit has no chord left to sound in (a short chord at a fast tempo).
        const int hits = note.ratchet >= 2 ? (note.ratchet > kMaxRatchet ? kMaxRatchet : note.ratchet) : 1;
        int lastHit = 0;
        while (lastHit + 1 < hits && note.length - static_cast<float>(lastHit + 1) / static_cast<float>(hits) >= kShortestNote) ++lastHit;
        const double room = (static_cast<double>(note.length - static_cast<float>(lastHit) / static_cast<float>(hits)) - kShortestNote) * samplesPerStep_ * divScale;
        if (late > room) late = room > 0.0 ? room : 0.0;
    }
    late = std::ceil(late);
    const double delay = own + late, off = late / samplesPerStep_ / divScale;
    Note one = note;
    one.how = static_cast<std::uint8_t>(kWholeFrames | (play.timed() ? kUntold : 0));
    one.ratchet = 0;
    one.chance = chance;
    one.velocity = humanLevel(note.velocity, play, seed, play.index, noteLevelShare(play, note.step));
    // It ends where the chord ends, wherever it began; LENGTHS lets it go sooner, never later.
    const double whole = static_cast<double>(note.length) - off;
    const double shorter = 1.0 - play.lengths * 0.01 * kLengthsMost * chordUnit(seed, kRollLengths, play.index);
    const float hold = static_cast<float>(whole > kShortestNote ? whole : kShortestNote); // THROW is for the whole chord
    if (one.throwTo) one.hold = hold;
    // A ratchet: as many hits as the chord has at rest, counted from the CHORD's length, not
    // from this key's (which is longer when it is early, shorter when it is late or LENGTHS
    // has let it go sooner: counted from that, keys of one chord played different numbers of
    // hits, another way each time). The pieces before the last are as they always are; the
    // last is held to the chord's end, and it is the one LENGTHS shortens.
    const int hits = note.ratchet >= 2 ? (note.ratchet > kMaxRatchet ? kMaxRatchet : note.ratchet) : 1;
    const float apart = 1.f / static_cast<float>(hits); // in steps
    for (int k = 0; k < hits; ++k) {
        const float left = note.length - static_cast<float>(k) * apart; // of the chord
        if (k > 0 && left < kShortestNote) break;
        const bool last = k + 1 == hits || note.length - static_cast<float>(k + 1) * apart < kShortestNote;
        const double length = !last ? apart * 0.85f : (whole - static_cast<double>(k) * apart) * shorter;
        one.length = static_cast<float>(length > kShortestNote ? length : kShortestNote);
        if (hits > 1) {
            one.throwTo = k == 0 ? note.throwTo : 0; // (the first piece opens the send for the whole chord)
            one.hold = hold;
            one.piece = k > 0 ? kLaterPiece : static_cast<std::uint8_t>(hits);
        }
        startNote(track, one, std::ceil(delay + static_cast<double>(k) * apart * samplesPerStep_ * divScale), at, at + static_cast<double>(static_cast<float>(k) * apart));
    }
}

// The arpeggios whose next note is due.
void Engine::fireArps() {
    for (Track& track : tracks_) {
        if (!track.synth) continue;
        for (auto& arp : track.arps) {
            if (!arp.on) continue;
            if (arp.look) {
                // Its bar has been written to since: is the chord still there, and still an arpeggio?
                arp.look = false;
                bool there = false;
                for (const Note& note : track.notes[arp.slot]) there = there || (note.velocity > 0.f && note.step == arp.step && note.play.count && note.play.arpeggio());
                if (!there) {
                    arp.on = false;
                    continue;
                }
            }
            if (arp.wait > 0.0) continue; // (on the first sample at or after its time, as a step is)
            if (!arp.begun) {
                arp.begun = true;
                for (int i = 0; i < 8; ++i)
                    if ((arp.have >> i) & 1) arp.pitch[arp.keys++] = arp.pitch[i];
                for (auto& other : track.arps) // chords do not overlap: the one before is over
                    if (&other != &arp && other.begun) other.on = false;
            }
            const double gap = arpeggioGap(arp.play.strum);
            const long m = arp.next++;
            const double left = arp.length - static_cast<double>(m) * gap; // of the chord
            Note one;
            one.pitch = arp.pitch[arpeggioKey(arp.play.order, m, arp.keys, arp.seed)];
            one.velocity = humanLevel(arp.velocity, arp.play, arp.seed, static_cast<int>(m));
            // Held until the next one's own moment (or the chord's end), wherever it began itself.
            double length = (left < gap ? left : gap) - arp.moved / samplesPerStep_ * arp.rate;
            length *= 1.0 - arp.play.lengths * 0.01 * kLengthsMost * chordUnit(arp.seed, kRollLengths, static_cast<int>(m));
            one.length = static_cast<float>(length > kShortestNote ? length : kShortestNote);
            one.throwTo = arp.throwTo;
            one.glide = arp.glide;
            one.hold = static_cast<float>(left);
            one.how = kUntold | kWholeFrames;
            startNote(track, one, 0.0, 0.0, arp.at + static_cast<double>(m) * gap); // (each note of it its own roll, every time round)
            if (static_cast<double>(m + 1) * gap > arp.length - kShortestNote) {
                arp.on = false;
            } else {
                const double moved = arpMoved(arp.play, arp.seed, m + 1, static_cast<double>(sampleRate_) / 1000.0, samplesPerStep_ / arp.rate);
                arp.wait += gap * samplesPerStep_ / arp.rate + moved - arp.moved;
                arp.moved = moved;
            }
        }
    }
}

void Engine::firePendingNotes() {
    for (Track& track : tracks_) {
        if (!track.synth) continue;
        track.notesWaiting.each([&](int i) {
            Track::PendingNote& p = track.pendingNotes[i];
            if (p.velocity <= 0.f) {
                track.notesWaiting.clear(i);
                return;
            }
            if (p.samplesLeft >= 1.0) return;
            track.notesWaiting.clear(i);
            if (p.how & kTellOnly) { // a spread chord's own moment: its key is what a glide comes from
                track.trail.began(p.pitch, p.at);
                p = Track::PendingNote();
                return;
            }
            Note note;
            note.pitch = p.pitch;
            note.velocity = p.velocity;
            note.length = p.length;
            note.glide = p.glide;
            note.piece = p.piece;
            note.throwTo = p.throwTo;
            note.hold = p.hold;
            note.how = p.how;
            const double at = p.at, strikeAt = p.at + static_cast<double>(p.strikeOff);
            p = Track::PendingNote();
            startNote(track, note, 0.0, at, strikeAt);
        });
    }
}

// Let go of the pattern's notes whose moment has come.
void Engine::fireNoteOffs() {
    for (Track& track : tracks_) {
        if (!track.synth) continue;
        track.keysHeld.each([&](int pitch) {
            if (track.offIn[pitch] < 1.0) {
                // A key X holds stays held: its audition's NoteOff lets it go (review of gesture audit G33: the
                // song's own note on that key ending silenced X, though X was still down).
                if (!track.auditioned.has(pitch)) track.synth->noteOff(pitch);
                track.offIn[pitch] = kNoNote;
            }
            if (track.offIn[pitch] >= kNoNote) track.keysHeld.clear(pitch);
        });
    }
}

namespace {
// A hit's cut and its THROW come in one number: the cut (0..3) plus 4 times the THROW (0..3).
void setCutAndThrow(StepFx& fx, float packed) {
    const int both = packed >= 0.f && packed < static_cast<float>(kCutChoices * kThrowChoices) ? static_cast<int>(packed) : 0; // nonsense (NaN too): neither
    fx.cut = static_cast<std::uint8_t>(both % kCutChoices);
    fx.throwTo = static_cast<std::uint8_t>(both / kCutChoices);
}
}

// Command::Play, at once or where its COUNT IN ends (render()).
void Engine::useTempo(float bpm) {
    if (!std::isfinite(bpm)) return;
    tempo_ = bpm < kMinTempo ? kMinTempo : (bpm > kMaxTempo ? kMaxTempo : bpm);
    const double was = samplesPerStep_;
    samplesPerStep_ = static_cast<double>(sampleRate_) * 60.0 / tempo_ / 4.0;
    // The step keeps its place: what is left of it is as much of a step as it was, so the
    // next step comes on the new tempo's beat. An arpeggio keeps its place in the step the
    // same way, so the two agree: its notes stay on the beat.
    // So does everything else that waits for a place in the steps: a note nudged or asked a
    // step ahead, a note's end, a drum hit late or a ratchet's next piece.
    if (was > 0.0 && countSteps_ > 0) untilCount_ *= samplesPerStep_ / was; // a COUNT IN keeps its place in the step too
    if (was > 0.0 && playing_) {
        const double by = samplesPerStep_ / was;
        untilStep_ *= by;
        for (Track& track : tracks_) {
            for (auto& arp : track.arps)
                if (arp.on) arp.wait *= by;
            for (auto& p : track.pendingNotes)
                if (p.velocity > 0.f) p.samplesLeft *= by;
            for (double& off : track.offIn)
                if (off < kNoNote) off *= by;
            for (auto& lane : track.pending)
                for (auto& p : lane)
                    if (p.velocity > 0.f) {
                        p.samplesLeft *= by, p.gap *= by;
                        // FEEL: a felt hit's wait and its ratchet's gap stay whole samples (a
                        // part of a sample plays a sample sooner or later by the block).
                        if (p.whole) {
                            p.samplesLeft = std::ceil(p.samplesLeft);
                            p.gap = std::floor(p.gap) < 1.0 ? 1.0 : std::floor(p.gap);
                        }
                    }
        }
    }
    // Effects that keep time (the delay) follow.
    for (Track& track : tracks_)
        for (auto& effect : track.effects)
            if (effect) effect->setTempo(tempo_);
    for (auto& effect : masterEffects_)
        if (effect) effect->setTempo(tempo_);
    for (auto& effect : busEffects_)
        if (effect) effect->setTempo(tempo_);
}

void Engine::startPlaying(const Command& c) {
    playing_ = true;
    askedFollowing_ = -1; // nothing asked ahead yet in this playing
    loopScene_ = c.b != 0;
    once_ = c.c == 1 && !loopScene_;
    scene_ = validScene(c.a) ? c.a : 0;
    if (!loopScene_ && scene_ >= sceneCount_) scene_ = 0;
    repeat_ = 0;
    loopPass_ = 0;
    bar_ = 0;
    nextStep_ = 0;
    untilStep_ = 0.0;
    firstStep_ = true;
    clearPending();
    letGoOfNotes();
    stepsFired_ = 0;
    sinceStep_ = 0; // (an audition gives way: every MOD runs from here, its first tick at once; Stop lets it go)
    playedFor_ = 0; // a FREE LFO's clock: samples since Play
    for (Track& track : tracks_) {
        track.trail.clear(); // the song's first note has nothing to glide from
        track.strokes = -1;  // ...and its first strum goes up
        track.chordAsked = -1;
        track.looseAsked = -1;
        for (long& asked : track.feelAsked) asked = -1;
        track.divStep_ = 0.0; // a divided track starts its cell from the top, nothing asked
        track.divDue_ = track.divAhead_ = -1;
        // DICE: the track's loop from the top, from its seed (a bounce's TAKE another set of rolls).
        diceLoops_->seed(static_cast<int>(&track - tracks_), takeSeed(diceSeed(track.noteDice.seed), take_));
    }
    useTempo(barTempoNow(scene_, 0)); // playing starts at the first bar's tempo (or the scene's, or the song's)
}

void Engine::apply(const Command& c) {
    // After a panic, with the buttons let go, the next thing asked for is heard.
    // Catch gives the last whole bar the song played. That bar stops being
    // "the last thing heard" when the song starts again, when something is
    // played by hand after it stopped, or on a panic.
    if (c.type == Command::Play || c.type == Command::Panic ||
        (!playing_ && (c.type == Command::Trigger || c.type == Command::NoteOn))) {
        runFrom_.store(lineCount_.load(std::memory_order_relaxed), std::memory_order_release); // (the lines before are another run)
    }
    if (gate_ == Gate::Shut && !panicHeld_ && !cutEverything_ &&
        (c.type == Command::Play || c.type == Command::Trigger || c.type == Command::NoteOn)) {
        gate_ = Gate::Opening;
    }
    // FROZEN: a track playing its file hears no change to the sound in it (the session locks those
    // edits and says UNFREEZE FIRST; this is the backstop behind every path missed). What stays live
    // on it (level, pan, mutes, a MOD on its level or pan) passes.
    if (c.track >= 0 && c.track < kNumTracks && tracks_[c.track].frozen_ != nullptr && frozenDrops(c)) return;
    if (applyDrums(c) || applySound(c) || applySong(c)) return;
    applyMix(c);
}

// A change to the sound a frozen file holds: unheard while it plays. (Level, pan, mutes, the buses'
// and the master's effects, and a MOD on the track's level or pan are not changes to it: heard.)
bool Engine::frozenDrops(const Command& c) const {
    switch (c.type) {
    case Command::SetStep:
    case Command::SetStepNudge:
    case Command::SetStepChance:
    case Command::SetStepStart:
    case Command::SetStepFx:
    case Command::SetStepCond:
    case Command::SetNote:
    case Command::SetNoteChance:
    case Command::SetNoteCond:
    case Command::SetAutomation: // (but LEVEL and PAN: the frozen file plays through them live, as a MOD on them)
        return c.a != kAutoLevelLane && c.a != kAutoPanLane;
    case Command::ClearAutomation:
        return c.a != kAutoLevelLane && c.a != kAutoPanLane;
    case Command::HoldEffectAutomation: // its held automation is of the sound in the file
    case Command::SetSend:
    case Command::SetLaneLevel:
    case Command::SetLaneFeel:
    case Command::SetLaneSwing:
    case Command::SetLaneChoke:
    case Command::SetLaneCuts:
    case Command::SetLanePart:
    case Command::SetLaneSample:
    case Command::SetTrackSample:
    case Command::SetTrackZones:
    case Command::SetTrackChop:
    case Command::SetSetting:
    case Command::SetMacro:
    case Command::SelectPreset:
    case Command::SetGlideFrom:
    case Command::SetTrackDivide:
    case Command::SetTrackFeel:
    case Command::SetNoteDice:
    case Command::SetCellFill:
    case Command::SetCellBars:
    case Command::SetTrackImage:
    case Command::GiveScene:
    case Command::ClearCell:
        return true;
    case Command::InstallEffect:
    case Command::SetEffectParam:
        return c.track >= 0; // a track's own slots; the buses' and the master's stay live
    case Command::SetMod:
        if (c.a < 0 || c.a >= kModsPerTrack || c.b == kModFieldTarget) return true;
        return !modTargetIsMix(tracks_[c.track].mods[c.a].target);
    case Command::SetModStep:
        if (c.a < 0 || c.a >= kModsPerTrack) return true;
        return !modTargetIsMix(tracks_[c.track].mods[c.a].target);
    default:
        return false;
    }
}

// The commands of one area (apply() above asks each in turn: false, not one of its own). Word for word as they were in
// apply()'s one switch (2026-11-24, the quality review: it was 592 lines). This one: a drum track's hits, steps, lanes and its kit.
bool Engine::applyDrums(const Command& c) {
    switch (c.type) {
    case Command::Trigger:
        if (validTrack(c.track) && tracks_[c.track].hasDrums && c.a >= 0 && c.a < kDrumLanes) {
            StepFx fx;
            fx.pitch = static_cast<std::int8_t>(c.d < -kMaxStepPitch ? -kMaxStepPitch : (c.d > kMaxStepPitch ? kMaxStepPitch : c.d));
            fx.ratchet = static_cast<std::uint8_t>(c.bar < 0 ? 0 : (c.bar > kMaxRatchet ? kMaxRatchet : c.bar));
            fx.reverse = c.scene == 1;
            setCutAndThrow(fx, c.extra);
            playHit(tracks_[c.track], c.a, c.value, static_cast<float>(c.b) * 1e-4f, c.c > 0 ? static_cast<float>(c.c) * 1e-4f : -1.f, fx, 0.0, c.e == 1);
        }
        break;
    case Command::StopAudition:
        if (validTrack(c.track) && tracks_[c.track].hasDrums && c.a >= 0 && c.a < kDrumLanes) {
            Track& track = tracks_[c.track];
            track.drums.letGo(c.a);
            for (auto& p : track.pending[c.a]) // a ratchet's pieces still to come of it: not played
                if (p.velocity > 0.f && p.how.audition) p.velocity = 0.f;
        }
        break;
    case Command::SetStepFx:
        if (validTrack(c.track) && slotFor(c) >= 0 && validCell(c.a, c.b) && writable(c)) {
            StepFx& fx = writable(c)->drums[c.bar].fx[c.a][c.b];
            fx.pitch = static_cast<std::int8_t>(c.c < -kMaxStepPitch ? -kMaxStepPitch : (c.c > kMaxStepPitch ? kMaxStepPitch : c.c));
            fx.ratchet = static_cast<std::uint8_t>(c.d < 0 ? 0 : (c.d > kMaxRatchet ? kMaxRatchet : c.d));
            fx.reverse = c.value == 1.f;
            setCutAndThrow(fx, c.extra);
        }
        break;
    case Command::SetStepStart:
        if (validTrack(c.track) && slotFor(c) >= 0 && validCell(c.a, c.b) && std::isfinite(c.value) && writable(c)) {
            writable(c)->drums[c.bar].start[c.a][c.b] = c.value < 0.f ? 0.f : (c.value > 1.f ? 1.f : c.value);
        }
        break;
    case Command::SetTrackChop:
        if (validTrack(c.track) && tracks_[c.track].synth) tracks_[c.track].synth->setChopped(c.a != 0);
        break;
    case Command::SetTrackZones: {
        sampler::SampleZoneSet* incoming = static_cast<sampler::SampleZoneSet*>(c.pointer);
        Trash trash;
        trash.isZones = true;
        if (validTrack(c.track) && tracks_[c.track].synth) {
            Track& track = tracks_[c.track];
            trash.pointer = track.trackZones;
            track.trackZones = incoming;
            if (track.trackSample) { // zones or one recording: the recording goes with the swap
                Trash one;
                one.isSample = true;
                one.pointer = track.trackSample;
                track.trackSample = nullptr;
                bin(one);
            }
            track.synth->setZones(incoming);
        } else {
            trash.pointer = incoming;
        }
        bin(trash);
        break;
    }
    case Command::SetLaneSample: {
        SampleData* incoming = static_cast<SampleData*>(c.pointer);
        Trash trash;
        trash.isSample = true;
        if (validTrack(c.track) && tracks_[c.track].hasDrums && c.a >= 0 && c.a < kDrumLanes) {
            Track& track = tracks_[c.track];
            trash.pointer = track.laneSamples[c.a];
            track.laneSamples[c.a] = incoming;
            track.drums.setLaneSample(c.a, incoming ? incoming->data.data() : nullptr, incoming ? static_cast<int>(incoming->data.size()) : 0, incoming && incoming->stereo() ? incoming->right.data() : nullptr);
        } else {
            trash.pointer = incoming; // nowhere to put it
        }
        bin(trash);
        break;
    }
    case Command::SetTrackFrozen: {
        FrozenTake* incoming = static_cast<FrozenTake*>(c.pointer);
        Trash trash;
        trash.isFrozen = true;
        if (validTrack(c.track)) {
            Track& track = tracks_[c.track];
            trash.pointer = track.frozen_;
            track.frozen_ = incoming; // (feedBuses skips a frozen track: its sends are in the file)
        } else {
            trash.pointer = incoming; // nowhere to put it
        }
        bin(trash);
        break;
    }
    case Command::SetStep:
        if (validTrack(c.track) && slotFor(c) >= 0 && validCell(c.a, c.b) && std::isfinite(c.value) && writable(c)) {
            writable(c)->drums[c.bar].level[c.a][c.b] = c.value < 0.f ? 0.f : (c.value > 1.f ? 1.f : c.value);
        }
        break;
    case Command::SetStepNudge:
        if (validTrack(c.track) && slotFor(c) >= 0 && validCell(c.a, c.b) && std::isfinite(c.value) && writable(c)) {
            writable(c)->drums[c.bar].nudge[c.a][c.b] = c.value < -0.5f ? -0.5f : (c.value > 0.5f ? 0.5f : c.value);
        }
        break;
    case Command::SetStepChance:
        if (validTrack(c.track) && slotFor(c) >= 0 && validCell(c.a, c.b) && std::isfinite(c.value) && writable(c)) {
            writable(c)->drums[c.bar].chance[c.a][c.b] = c.value < 0.f ? 0.f : (c.value > 1.f ? 1.f : c.value);
        }
        break;
    case Command::SetStepCond:
        if (validTrack(c.track) && slotFor(c) >= 0 && validCell(c.a, c.b) && std::isfinite(c.value) && writable(c)) {
            const float v = c.value < 0.f ? 0.f : (c.value > static_cast<float>(kCondChoices - 1) ? static_cast<float>(kCondChoices - 1) : c.value);
            writable(c)->drums[c.bar].cond[c.a][c.b] = static_cast<std::uint8_t>(v + 0.5f);
        }
        break;
    case Command::SetLaneFeel:
        if (validTrack(c.track) && c.a >= 0 && c.a < kDrumLanes) tracks_[c.track].feel[c.a] = laneFeelOf(c.b, c.c);
        break;
    case Command::SetLaneLevel:
        if (validTrack(c.track)) tracks_[c.track].drums.setLaneLevel(c.a, c.value);
        break;
    case Command::SetLanePart:
        if (validTrack(c.track)) tracks_[c.track].drums.setLanePart(c.a, c.value);
        break;
    case Command::SetLaneChoke:
        if (validTrack(c.track)) tracks_[c.track].drums.setLaneChoke(c.a, c.b);
        break;
    case Command::SetLaneCuts:
        if (validTrack(c.track)) {
            const float at[3] = {c.value, c.extra, c.shift};
            tracks_[c.track].drums.setLaneCuts(c.a, c.c, c.b, c.d, at);
        }
        break;
    case Command::SetLaneSwing:
        if (validTrack(c.track) && c.a >= 0 && c.a < kDrumLanes) tracks_[c.track].swing[c.a] = laneSwingOf(c.b);
        break;
    case Command::InstallDrums:
        if (validTrack(c.track) && !tracks_[c.track].hasInstrument()) tracks_[c.track].hasDrums = true;
        break;
    default:
        return false;
    }
    return true;
}

// The commands of one area (apply() above asks each in turn: false, not one of its own). Word for word as they were in
// apply()'s one switch (2026-11-24, the quality review: it was 592 lines). This one: notes, keys and a synth's sound (presets, macros, settings), a synth or a sampler put in.
bool Engine::applySound(const Command& c) {
    switch (c.type) {
    case Command::SetTrackTable: { // MORPH's own table: the synth reads the new one from here, the old one goes back
        OwnTable* incoming = static_cast<OwnTable*>(c.pointer);
        Trash trash;
        trash.isTable = true;
        if (validTrack(c.track) && tracks_[c.track].synth) {
            Track& track = tracks_[c.track];
            trash.pointer = track.trackTable;
            track.trackTable = incoming;
            track.synth->setTable(incoming ? &incoming->table() : nullptr);
        } else {
            trash.pointer = incoming; // nowhere to put it
        }
        bin(trash);
        break;
    }
    case Command::SetTrackSample: {
        SampleData* incoming = static_cast<SampleData*>(c.pointer);
        Trash trash;
        trash.isSample = true;
        if (validTrack(c.track) && tracks_[c.track].synth) {
            Track& track = tracks_[c.track];
            trash.pointer = track.trackSample;
            track.trackSample = incoming;
            if (track.trackZones) { // one recording or zones: the zones go with the swap
                Trash zones;
                zones.isZones = true;
                zones.pointer = track.trackZones;
                track.trackZones = nullptr;
                bin(zones);
            }
            track.synth->setSample(incoming ? incoming->data.data() : nullptr, incoming ? static_cast<int>(incoming->data.size()) : 0, incoming && incoming->stereo() ? incoming->right.data() : nullptr);
        } else {
            trash.pointer = incoming;
        }
        bin(trash);
        break;
    }
    case Command::SetNote:
        if (validTrack(c.track) && slotFor(c) >= 0 && c.a >= 0 && c.a < kMaxNotes && std::isfinite(c.value) && writable(c)) {
            Note& note = writable(c)->notes[c.bar][c.a];
            float length = static_cast<float>(c.d) + (std::isfinite(c.extra) ? c.extra : 0.f);
            if (length > 255.f) length = 255.f;
            const bool sound = c.value > 0.f && c.b >= 0 && c.b < kSteps && c.c >= 0 && c.c <= 127 && c.d >= 0 && length >= kShortestNote;
            note.velocity = sound ? (c.value > 1.f ? 1.f : c.value) : 0.f;
            note.step = static_cast<std::uint8_t>(sound ? c.b : 0);
            note.pitch = static_cast<std::uint8_t>(sound ? c.c : 0);
            note.length = sound ? length : 0.f;
            note.nudge = sound && std::isfinite(c.shift) ? (c.shift < -0.5f ? -0.5f : (c.shift > 0.5f ? 0.5f : c.shift)) : 0.f;
            const int hits = c.e & 0xFF;
            note.ratchet = static_cast<std::uint8_t>(sound && hits >= 2 ? (hits > kMaxRatchet ? kMaxRatchet : hits) : 0);
            // 256: it glides. For how long is above THROW's two bits; nothing there is half a step, as it was.
            note.glide = static_cast<std::uint8_t>(sound && (c.e & 256) != 0 ? ((c.e >> 11) & 7 ? glideKind((c.e >> 11) & 7) : kGlideHalf) : kGlideOff);
            note.throwTo = static_cast<std::uint8_t>(sound ? (c.e >> 9) & 3 : 0);
            note.chance = 1.f; // (a SetNoteChance follows for a note with less: SetNote writes the slot whole)
            note.cond = kCondOff; // (a SetNoteCond follows for a trig with one)
            note.play = chordPlayChecked(c.play, 8);
            // An arpeggio of this bar looks, before its next note, whether its chord is still there.
            for (auto& arp : tracks_[c.track].arps)
                if (arp.on && arp.slot == slotFor(c)) arp.look = true;
        }
        break;
    case Command::SetNoteChance:
        if (validTrack(c.track) && slotFor(c) >= 0 && c.a >= 0 && c.a < kMaxNotes && std::isfinite(c.value) && writable(c)) {
            writable(c)->notes[c.bar][c.a].chance = c.value < 0.f ? 0.f : (c.value > 1.f ? 1.f : c.value);
        }
        break;
    case Command::SetNoteCond:
        if (validTrack(c.track) && slotFor(c) >= 0 && c.a >= 0 && c.a < kMaxNotes && std::isfinite(c.value) && writable(c)) {
            const float v = c.value < 0.f ? 0.f : (c.value > static_cast<float>(kCondChoices - 1) ? static_cast<float>(kCondChoices - 1) : c.value);
            writable(c)->notes[c.bar][c.a].cond = static_cast<std::uint8_t>(v + 0.5f);
        }
        break;
    case Command::SetSongSwing:
        if (std::isfinite(c.value)) songSwing_ = laneSwingOf(static_cast<int>(c.value + 0.5f));
        break;
    case Command::SetTrackDivide:
        if (validTrack(c.track) && std::isfinite(c.value)) {
            Track& track = tracks_[c.track];
            track.divRate_ = divSnap(c.value);
            // Its phase continues in place (the steps since Play, at the new rate: seamless across song
            // loops, where the bar and step start over); what is ahead is asked again under it, and the
            // old asks' marks are nobody's.
            track.divStep_ = static_cast<double>(stepsFired_) * track.divRate_;
            track.divDue_ = track.divAhead_ = static_cast<long>(std::floor(track.divStep_)) - 1;
            track.chordAsked = -1;
            track.looseAsked = -1;
            for (long& asked : track.feelAsked) asked = -1;
        }
        break;
    case Command::SetGlideFrom:
        if (validTrack(c.track)) tracks_[c.track].glideFrom = static_cast<std::uint8_t>(glideFromKind(c.a));
        break;
    case Command::SetTrackFeel:
        if (validTrack(c.track)) tracks_[c.track].noteFeel = trackFeelOf(c.a, c.b, c.c);
        break;
    case Command::SetSongScale:
        scaleKey_ = ((c.a % 12) + 12) % 12;
        scaleMask_ = static_cast<unsigned>(c.b) & 0xFFFu;
        if (scaleMask_ == 0u) scaleMask_ = 0xFFFu;
        break;
    case Command::SetNoteDice:
        if (validTrack(c.track)) {
            const NoteDice dice = noteDiceOf(c.a, c.b, c.c, c.d, c.e, std::isfinite(c.value) ? std::lround(c.value) : 0L);
            NoteDice& now = tracks_[c.track].noteDice;
            // Another seed while playing: the track's loop starts again from it (Play starts every loop from its own).
            if (dice.seed != now.seed && playing_) diceLoops_->seed(c.track, takeSeed(diceSeed(dice.seed), take_));
            now = dice;
        }
        break;
    case Command::NoteOn:
        if (validTrack(c.track) && tracks_[c.track].synth) {
            // An audition's key (X held: e = 1) is the player's until its own NoteOff (fireNoteOffs passes it by).
            if (c.e == 1 && c.a >= 0 && c.a < 128) tracks_[c.track].auditioned.set(c.a);
            tracks_[c.track].synth->noteOn(c.a, c.value);
        }
        break;
    case Command::NoteOff:
        if (validTrack(c.track) && tracks_[c.track].synth) {
            Track& track = tracks_[c.track];
            // An audition's let go, on a key the song is playing too: the song's note plays on, and its own
            // note-off lets the key go (review of gesture audit G33: X let go cut the song's note).
            if (c.e == 1 && c.a >= 0 && c.a < 128) {
                track.auditioned.clear(c.a);
                if (track.offIn[c.a] < kNoNote) break;
            }
            track.synth->noteOff(c.a);
        }
        break;
    case Command::SelectPreset:
        if (validTrack(c.track) && tracks_[c.track].synth) {
            Track& track = tracks_[c.track];
            track.synth->selectPreset(c.a);
            // The preset puts its macros back to the middle (Instrument::selectPreset), so that is where
            // they rest now, as the project's are. Left as they were, a scene with nothing written on a
            // macro's lane took the OLD sound's knob back. A MOD on a macro is given about it at once,
            // not left at the bare middle until its offset next changes, nor moved about the knob the
            // old sound had. With nothing added no macro is given: the synth already has it (a song
            // with no MOD is the same to the bit; applyProject sends every macro after the preset anyway).
            for (int lane = 0; lane < 8; ++lane) {
                track.autoBase[lane] = track.autoNow[lane] = track.autoFrom[lane] = track.autoTo[lane] = kPresetMacro;
                track.autoGliding[lane] = false;
                if (track.modOffset[lane] != 0.f) giveLane(track, lane);
            }
        }
        break;
    case Command::SetMacro:
        if (validTrack(c.track) && tracks_[c.track].synth && c.value == c.value) {
            Track& track = tracks_[c.track];
            if (c.a >= 0 && c.a < 8) { // the knob itself: where the setting rests when nothing automates it
                track.autoBase[c.a] = track.autoNow[c.a] = c.value;
                track.autoGliding[c.a] = false;
                giveLane(track, c.a);
            } else {
                track.synth->setMacro(c.a, c.value);
            }
        }
        break;
    case Command::SetSetting:
        if (validTrack(c.track) && tracks_[c.track].synth) tracks_[c.track].synth->setSetting(c.a, c.b);
        break;
    case Command::InstallSynth: {
        // addSynthTrack() only sends this for a track it found empty.
        if (validTrack(c.track) && !tracks_[c.track].hasInstrument()) tracks_[c.track].synth.reset(static_cast<Instrument*>(c.pointer));
        else {
            Trash trash; // nowhere to put it (no flags: an Instrument)
            trash.pointer = c.pointer;
            bin(trash);
        }
        break;
    }
    default:
        return false;
    }
    return true;
}

// The commands of one area (apply() above asks each in turn: false, not one of its own). Word for word as they were in
// apply()'s one switch (2026-11-24, the quality review: it was 592 lines). This one: the song: scenes and their cells, Play, Stop, the tempo, the volume, a track's image, a track taken away.
bool Engine::applySong(const Command& c) {
    switch (c.type) {
    case Command::SetSceneCount:
        sceneCount_ = c.a < 1 ? 1 : (c.a > kMaxScenes ? kMaxScenes : c.a);
        break;
    case Command::ScenesMoved:
        ++movesHeard_; // every one is counted, moved by it or not: the app counts what it sent
        if (c.pointer) {
            // The patterns go with their scenes: pointers moved, nothing copied. The scene that
            // is new comes in from the command, and the one the song has lost goes back in it.
            SceneMove& move = *static_cast<SceneMove*>(c.pointer);
            const int last = kMaxScenes - 1;
            const bool in = c.b == 1 && validScene(c.a), out = c.b == -1 && c.a >= 1 && validScene(c.a);
            if (in || out) {
                const int gone = in ? last : c.a - 1, made = in ? c.a : last; // the scene that goes, and where the new one is
                for (int t = 0; t < kNumTracks; ++t) {
                    Track& track = tracks_[t];
                    SceneStore* const leaving = track.scenes[gone];
                    for (int scene = gone; scene != made; scene -= c.b) track.scenes[scene] = track.scenes[scene - c.b];
                    track.scenes[made] = move.scenes[t] ? move.scenes[t] : blankScene(); // (nothing in it: the blank one)
                    move.scenes[t] = written(leaving); // back through the trash (the blank one stays)
                    // An arpeggio that is playing goes with its scene, as the playing does (below). One
                    // whose scene has no place to go to stays, and looks whether its chord is still there.
                    for (auto& arp : track.arps) {
                        if (!arp.on) continue;
                        const int at = arp.slot / kMaxBars;
                        if (at >= c.a && validScene(at + c.b)) arp.slot += c.b * kMaxBars;
                        else if (at == gone) arp.look = true;
                    }
                }
                { // THE SCENE'S LANES go with their scenes too: the new one's in, the one the song lost back in the move
                    SceneLaneStore* const leaving = sceneLanes_[gone];
                    for (int scene = gone; scene != made; scene -= c.b) sceneLanes_[scene] = sceneLanes_[scene - c.b];
                    sceneLanes_[made] = move.lanes ? move.lanes : blankLanes();
                    move.lanes = writtenLanes(leaving);
                }
                for (int scene = gone; scene != made; scene -= c.b) {
                    repeats_[scene] = repeats_[scene - c.b];
                    steps_[scene] = steps_[scene - c.b];
                    sceneTempo_[scene] = sceneTempo_[scene - c.b];
                    meter_[scene] = meter_[scene - c.b];
                    for (int bar = 0; bar < kMaxBars; ++bar) {
                        barTempo_[scene][bar] = barTempo_[scene - c.b][bar];
                        barMeter_[scene][bar] = barMeter_[scene - c.b][bar];
                    }
                }
                repeats_[made] = c.c < 1 ? 1 : (c.c > kMaxRepeats ? kMaxRepeats : c.c);
                steps_[made] = c.d < 0 ? 0 : (c.d > kMaxBars * kSteps ? kMaxBars * kSteps : c.d);
                sceneCount_ = c.scene < 1 ? 1 : (c.scene > kMaxScenes ? kMaxScenes : c.scene);
            }
            Trash trash;
            trash.isMove = true;
            trash.pointer = c.pointer;
            bin(trash);
        }
        if (playing_ && (c.b == 1 || c.b == -1) && validScene(c.a) && scene_ >= c.a && validScene(scene_ + c.b)) {
            scene_ += c.b;
            tellScene(scene_); // told now, not at the next step: what is recorded goes where the playing is
        } else {
            tellScene(playScene()); // the same scene, and the count with it
        }
        // The step playing asked ahead for the step after it. If that is another scene's now (the
        // copy taken back while the last step of the scene it was copied from plays: the bar that
        // follows is the next scene's, not the copy's), what was asked is asked again from it.
        askAgain();
        break;
    case Command::SetSceneRepeats:
        if (validScene(c.scene)) repeats_[c.scene] = c.a < 1 ? 1 : (c.a > kMaxRepeats ? kMaxRepeats : c.a);
        // Changed on a bar's last step: what follows may be another time round (the scene again, or the next
        // scene), and the next bar the FILL or not. What the step asked ahead for is asked again (askAgain
        // asks nothing where it is the same bar of the same store).
        askAgain();
        break;
    case Command::SetSceneSteps:
        if (validScene(c.scene)) steps_[c.scene] = c.a < 0 ? 0 : (c.a > kMaxBars * kSteps ? kMaxBars * kSteps : c.a);
        break;
    case Command::ClearCell:
        if (SceneStore* store = writable(c)) { // (a scene with nothing in it has nothing to empty)
            for (int bar = 0; bar < kMaxBars; ++bar) {
                DrumScene& scene = store->drums[bar];
                for (int lane = 0; lane < kDrumLanes; ++lane)
                    for (int step = 0; step < kSteps; ++step) {
                        scene.level[lane][step] = scene.nudge[lane][step] = scene.start[lane][step] = 0.f;
                        scene.chance[lane][step] = 1.f;
                        scene.cond[lane][step] = kCondOff;
                        scene.fx[lane][step] = StepFx();
                    }
                for (Note& note : store->notes[bar]) note = Note();
            }
            // An arpeggio of this cell looks, before its next note, whether its chord is still there
            // (review 2026-11-23: only SetNote told it, so a cell emptied played its chord on).
            if (validTrack(c.track))
                for (auto& arp : tracks_[c.track].arps)
                    if (arp.on && arp.slot / kMaxBars == c.scene) arp.look = true;
        }
        break;
    case Command::SetCellBars:
        if (SceneStore* store = writable(c)) store->bars = static_cast<std::uint8_t>(c.a < 1 ? 1 : (c.a > kMaxBars ? kMaxBars : c.a));
        break;
    case Command::SetCellFill:
        if (SceneStore* store = writable(c)) store->fill = c.a != 0 ? 1 : 0;
        askAgain(); // (switched on the last step before the FILL's bar, or of it: the bar that follows is another)
        break;
    case Command::Play:
        ++playsTaken_; // (songEnded says which one stopped at its end; a Play counted in is taken now)
        if (c.d > 0) {
            // A COUNT IN: the song waits for it (render()), and nothing of it plays meanwhile.
            if (playing_) stopPlaying(false);
            countPlay_ = c;
            countPlay_.d = 0;
            countSteps_ = c.d;
            countAt_ = 0;
            untilCount_ = 0.0;
            const int at = validScene(c.a) ? c.a : 0; // it counts at the tempo it is counting into
            useTempo(barTempoNow(c.b == 0 && at >= sceneCount_ ? 0 : at, 0));
            break;
        }
        countSteps_ = 0; // (a Play straight after one counting in starts at once)
        startPlaying(c);
        break;
    case Command::SetClick:
        clickOn_ = c.a != 0;
        break;
    case Command::Stop:
        stopPlaying(c.b != 0);
        break;
    case Command::SetSongEnd: {
        // Switched while the song's last step plays: that step has asked a step ahead for the early
        // hits and notes of the song's top (LOOP), or for nothing (STOP). It is asked again, as
        // after a scene move, so the round that follows is LOOP's, or the end STOP's.
        const bool was = playsOnce();
        songStop_ = c.a == 1;
        if (playsOnce() != was) askAgain(true);
        break;
    }
    case Command::Panic:
        panicHeld_ = c.a != 0;
        if (!panicHeld_) break;
        playing_ = false;
        countSteps_ = 0; // (a COUNT IN too)
        countShown_.store(0, std::memory_order_relaxed);
        clickAt_ = -1;
        landHeard(); // as Stop: a mute waiting for a bar line that will not come lands now (review 2026-11-23)
        clearPending();
        letGoOfNotes();
        for (Track& track : tracks_) stillMods(track); // as Stop: no MOD runs (automation is not put back: mod_test holds that)
        heardTrack_ = -1;
        heardMask_ = 0;
        playStep_.store(-1, std::memory_order_relaxed);
        tellWhere(-1, 0.0, -1);
        tellScene(-1);
        if (gate_ != Gate::Shut) gate_ = Gate::Closing;
        silenced_.store(true, std::memory_order_relaxed);
        break;
    case Command::SetVolume:
        if (std::isfinite(c.value)) volume_ = c.value < 0.f ? 0.f : (c.value > 1.f ? 1.f : c.value);
        break;
    case Command::SetTempo:
        if (std::isfinite(c.value)) {
            songTempo_ = c.value < kMinTempo ? kMinTempo : (c.value > kMaxTempo ? kMaxTempo : c.value);
            useTempo(barTempoNow(scene_, bar_));
        }
        break;
    case Command::SetSceneTempo:
        if (validScene(c.scene) && std::isfinite(c.value)) {
            sceneTempo_[c.scene] = c.value < 1.f ? 0.f : (c.value > kMaxTempo ? kMaxTempo : c.value);
            if (c.scene == scene_) useTempo(barTempoNow(scene_, bar_));
        }
        break;
    case Command::SetSceneMeter:
        if (validScene(c.scene)) meter_[c.scene] = c.a < 1 ? kSteps : (c.a > kSteps ? kSteps : c.a);
        break;
    case Command::SetBarTempo:
        if (validScene(c.scene) && c.a >= 0 && c.a < kMaxBars && std::isfinite(c.value)) {
            barTempo_[c.scene][c.a] = c.value < 1.f ? 0.f : (c.value > kMaxTempo ? kMaxTempo : c.value);
            if (c.scene == scene_ && c.a == bar_) useTempo(barTempoNow(scene_, bar_));
        }
        break;
    case Command::SetBarMeter:
        if (validScene(c.scene) && c.a >= 0 && c.a < kMaxBars) barMeter_[c.scene][c.a] = c.b < 0 ? 0 : (c.b > kSteps ? kSteps : c.b);
        break;
    case Command::RemoveInstrument:
        if (validTrack(c.track)) {
            Track& track = tracks_[c.track];
            track.autoHeld = 0; // (a track taken away, or the whole song sent again, holds nothing back)
            // The holder its stores go back in (send() gives every RemoveInstrument one). A track
            // already on its way has the first one's; this one goes back empty.
            SceneSet* holder = static_cast<SceneSet*>(c.pointer);
            if (!holder) {
                // (none: it has no stores, or they go back one by one in takeAway)
            } else if (track.going || track.goneSet) {
                Trash trash;
                trash.isImage = true;
                trash.pointer = holder;
                bin(trash);
            } else {
                track.goneSet = holder;
            }
            if (track.going) break; // already on its way
            // Still sounding (the last block it made): it fades first, and is taken away at the end
            // of the fade (renderChunk). Silent: at once, as it always was.
            if (track.hasInstrument() && track.peak.load(std::memory_order_relaxed) > kGoneQuiet) {
                track.going = true;
                track.goingGain = 1.f;
                ++going_;
                break;
            }
            takeAway(c.track);
        } else if (c.pointer) {
            Trash trash;
            trash.isImage = true;
            trash.pointer = c.pointer;
            bin(trash);
        }
        break;
    case Command::GiveScene:
        if (c.pointer) {
            // A scene that had nothing in it gets its own store (send() sends this before the
            // first write into it). One there already (never, by send()'s count) keeps its own.
            SceneStore* const given = static_cast<SceneStore*>(c.pointer);
            if (validTrack(c.track) && validScene(c.scene) && tracks_[c.track].scenes[c.scene] == blankScene()) {
                tracks_[c.track].scenes[c.scene] = given;
            } else {
                Trash trash;
                trash.isStore = true;
                trash.pointer = given;
                bin(trash);
            }
        }
        break;
    case Command::GiveSceneLanes:
        if (c.pointer) { // as GiveScene: a scene with no lanes gets its own store; one there already keeps its own
            SceneLaneStore* const given = static_cast<SceneLaneStore*>(c.pointer);
            if (validScene(c.scene) && sceneLanes_[c.scene] == blankLanes()) {
                sceneLanes_[c.scene] = given;
            } else {
                Trash trash;
                trash.isLanes = true;
                trash.pointer = given;
                bin(trash);
            }
        }
        break;
    case Command::SetSceneLanes:
        if (c.pointer) { // every scene's lanes: pointers swapped, the old ones back in the set
            SceneLaneSet& set = *static_cast<SceneLaneSet*>(c.pointer);
            for (int scene = 0; scene < kMaxScenes; ++scene) {
                SceneLaneStore* const leaving = sceneLanes_[scene];
                sceneLanes_[scene] = set.scenes[scene] ? set.scenes[scene] : blankLanes();
                set.scenes[scene] = writtenLanes(leaving);
            }
            Trash trash;
            trash.isLaneSet = true;
            trash.pointer = c.pointer;
            bin(trash);
        }
        break;
    case Command::SetTrackImage:
        if (c.pointer) {
            // Pointers swapped, nothing copied: the stores were made from the image by send().
            SceneSet& set = *static_cast<SceneSet*>(c.pointer);
            if (validTrack(c.track)) {
                Track& track = tracks_[c.track];
                for (int scene = 0; scene < kMaxScenes; ++scene) {
                    SceneStore* const leaving = track.scenes[scene];
                    track.scenes[scene] = set.scenes[scene] ? set.scenes[scene] : blankScene();
                    set.scenes[scene] = written(leaving);
                }
                for (int lane = 0; lane < kDrumLanes; ++lane) {
                    track.drums.setLaneLevel(lane, set.laneLevel[lane]);
                    track.drums.setLanePart(lane, set.lanePart[lane]);
                }
                // Every pattern of the track is new: an arpeggio looks, before its next note, whether its
                // chord is still there (review 2026-11-23: a cell pasted over played the old chord on).
                for (auto& arp : track.arps)
                    if (arp.on) arp.look = true;
            }
            Trash trash;
            trash.isImage = true;
            trash.pointer = c.pointer;
            bin(trash);
        }
        break;
    default:
        return false;
    }
    return true;
}

// The commands of one area (apply() above asks each in turn: false, not one of its own). Word for word as they were in
// apply()'s one switch (2026-11-24, the quality review: it was 592 lines). This one: effects, their automation, MODs, sends, level, pan and mute.
bool Engine::applyMix(const Command& c) {
    switch (c.type) {
    case Command::InstallEffect: {
        Trash trash;
        trash.isEffect = true;
        SlotFade* fade = nullptr;
        std::unique_ptr<Effect>* found = effectPlace(c.track, c.a, &fade);
        if (!found) {
            trash.pointer = c.pointer; // nowhere to put it
            bin(trash);
            break;
        }
        std::unique_ptr<Effect>& place = *found;
        if (validTrack(c.track)) {
            // Another effect in the slot: where its knobs rest is not known until it says, and what a
            // MOD added to the one before is not carried over (the next tick works it out again).
            for (int i = 0; i < 4; ++i) {
                const int lane = autoLaneOfEffect(c.a, i);
                tracks_[c.track].autoBase[lane] = tracks_[c.track].autoNow[lane] = kAutoNone;
                tracks_[c.track].autoGliding[lane] = false;
                tracks_[c.track].modOffset[lane] = 0.f;
            }
            tracks_[c.track].slotChoices[c.a] = static_cast<std::uint8_t>(c.c & 15);
        } else {
            // The master's or a bus's slot (auto-reach): its scene lanes rest where the new effect starts, its
            // usual settings (a bus's LEVEL at full: Engine::setEffect set them so), until a knob says otherwise.
            // (A track's are said out loud by setEffect's commands; here no command is added, so no sound moves.)
            const Effect* in = static_cast<const Effect*>(c.pointer);
            const EffectKind kind = in && in->madeAs > 0 && in->madeAs < kEffectKinds ? static_cast<EffectKind>(in->madeAs) : EffectKind::None;
            for (int i = 0; i < 4; ++i) {
                const int lane = sceneLaneOfEffect(c.track, c.a, i);
                if (lane < 0) continue;
                sceneBase_[lane] = sceneNow_[lane] = kind != EffectKind::None && i < effectInfo(kind).params ? effectDefault(kind, i, busOfTrack(c.track) >= 0) : kAutoNone;
                sceneGliding_[lane] = false;
            }
        }
        swapEffect(place, *fade, static_cast<Effect*>(c.pointer));
        // On a bus at rest there is no sound to fade: the new one is simply there, and the old one goes.
        if (busOfTrack(c.track) >= 0 && !busAwake_[busOfTrack(c.track)].load(std::memory_order_relaxed)) fade->left = 0;
        if (busOfTrack(c.track) >= 0) {
            busMix_[busOfTrack(c.track)] = place ? c.b : -1;
            // As the effect starts: LEVEL at full, until it is said. That is where the
            // level is GOING: while the one leaving fades out it stays where it was
            // (runBuses), or a bus turned down would be turned up under its old tail.
            busLevel_[busOfTrack(c.track)] = 1.f;
        }
        if (place) place->setTempo(tempo_), place->setTake(take_);
        break;
    }
    case Command::HoldEffectAutomation:
        if (validTrack(c.track) && c.a >= 0 && c.a < kTrackSlots) {
            Track& track = tracks_[c.track];
            if (c.b) track.autoHeld = static_cast<std::uint8_t>(track.autoHeld | (1 << c.a));
            else track.autoHeld = static_cast<std::uint8_t>(track.autoHeld & ~(1 << c.a));
            for (int i = 0; i < 4 && c.b; ++i) {
                track.autoGliding[autoLaneOfEffect(c.a, i)] = false; // a glide under way stops where it is
                stillLane(track, autoLaneOfEffect(c.a, i));          // and a MOD on it waits too (runMods passes it by)
            }
        } else if (sceneLaneOfEffect(c.track, c.a, 0) >= 0) {
            // The master's slots (bits 0, 1) and the buses' (2, 3): their scene lanes wait the same way (auto-reach).
            const int bit = c.track == kMasterTrack ? c.a : 2 + busOfTrack(c.track);
            if (c.b) sceneHeld_ = static_cast<std::uint8_t>(sceneHeld_ | (1 << bit));
            else sceneHeld_ = static_cast<std::uint8_t>(sceneHeld_ & ~(1 << bit));
            for (int i = 0; i < 4 && c.b; ++i) sceneGliding_[sceneLaneOfEffect(c.track, c.a, i)] = false; // a glide under way stops where it is
        }
        break;
    case Command::SetMod:
    case Command::SetModStep:
        if (validTrack(c.track) && c.a >= 0 && c.a < kModsPerTrack) {
            Track& track = tracks_[c.track];
            ModSettings& mod = track.mods[c.a];
            const int was = mod.runs() ? mod.target : kModTargetNone;
            if (c.type == Command::SetMod) modSet(mod, c.b, c.value);
            else modSetStep(mod, c.b, c.value);
            if (c.type == Command::SetMod && c.b == kModFieldDepth) {
                // Its DEPTH is the knob of its DEPTH lane (batch 7): where the lane rests when a scene
                // has nothing written on it, and where it is now, as SetMacro sets a macro's.
                const int lane = modDepthLane(c.a);
                track.autoBase[lane] = track.autoNow[lane] = modDepthToLane(mod.depth);
                track.autoGliding[lane] = false;
                // Turned to no depth: what it added goes at once, not at its next tick (it still
                // runs, at 0, so a scene whose DEPTH lane is written moves it).
                if (mod.depth == 0.f && mod.runs()) {
                    stillLane(track, mod.target);
                    track.modShown[c.a].store(0.f, std::memory_order_relaxed);
                }
            }
            // Aimed somewhere else now, or off: what it added to the lane it left goes (the other
            // MOD, if it is aimed there too, is added again at its next tick).
            if (was != kModTargetNone && was != (mod.runs() ? mod.target : kModTargetNone)) stillLane(track, was);
            if (!mod.runs()) {
                track.modShown[c.a].store(0.f, std::memory_order_relaxed);
                track.modPlace[c.a].store(-1, std::memory_order_relaxed);
                track.modAt[c.a].store(kModNotRunning, std::memory_order_relaxed);
            }
            modsChanged();
        }
        break;
    case Command::ModAudition:
        if (playing_) break; // the song's MODs run while it plays
        if (heardTrack_ >= 0) stillMods(tracks_[heardTrack_]);
        heardTrack_ = validTrack(c.track) && (c.a & 3) ? c.track : -1;
        heardMask_ = heardTrack_ >= 0 ? static_cast<unsigned>(c.a & 3) : 0u;
        heardFor_ = 0; // counted from X going down, as from Play
        break;
    case Command::SetSend:
        if (validTrack(c.track) && c.a >= 0 && c.a < kBuses && c.value == c.value) {
            Track& track = tracks_[c.track];
            const int lane = autoLaneOfSend(c.a);
            track.autoBase[lane] = track.autoNow[lane] = c.value < 0.f ? 0.f : (c.value > 1.f ? 1.f : c.value); // the knob itself: where it rests when nothing automates it
            track.autoGliding[lane] = false;
            giveLane(track, lane); // a MOD's wobble about it, held to 0..1; the centre kept as it is
        }
        break;
    case Command::SetTrackLevel:
        if (!std::isfinite(c.value)) break;
        if (validTrack(c.track)) {
            Track& track = tracks_[c.track];
            track.levelSet = track.levelKnob = c.value < 0.f ? 0.f : (c.value > 4.f ? 4.f : c.value);
            // The knob is the LEVEL lane's rest (auto-reach), and where it is now, as SetSend sets a send's.
            track.autoBase[kAutoLevelLane] = track.autoNow[kAutoLevelLane] = mixLaneOfGain(track.levelKnob, kUsualTrackLevel);
            track.autoGliding[kAutoLevelLane] = false;
            giveMix(track); // (a MOD on LEVEL moves about it; with none, the level is this exactly)
        } else if (c.track == kMasterTrack) {
            masterLevel_ = masterLevelKnob_ = c.value < 0.f ? 0.f : (c.value > 4.f ? 4.f : c.value);
            sceneBase_[kSceneLevelLane] = sceneNow_[kSceneLevelLane] = mixLaneOfGain(masterLevelKnob_, 1.f); // (the scene's LEVEL lane rests here)
            sceneGliding_[kSceneLevelLane] = false;
        }
        break;
    case Command::SetTrackPan:
        if (!std::isfinite(c.value)) break;
        if (validTrack(c.track)) {
            Track& track = tracks_[c.track];
            track.panSet = track.panKnob = c.value < -1.f ? -1.f : (c.value > 1.f ? 1.f : c.value); // (panGains holds it the same)
            track.autoBase[kAutoPanLane] = track.autoNow[kAutoPanLane] = panLaneOf(track.panKnob);
            track.autoGliding[kAutoPanLane] = false;
            giveMix(track);
        } else if (c.track == kMasterTrack) {
            panGains(c.value, masterPanL_, masterPanR_);
            masterPanKnob_ = c.value < -1.f ? -1.f : (c.value > 1.f ? 1.f : c.value);
            sceneBase_[kScenePanLane] = sceneNow_[kScenePanLane] = panLaneOf(masterPanKnob_);
            sceneGliding_[kScenePanLane] = false;
        }
        break;
    case Command::SetTrackHeard:
        if (validTrack(c.track)) {
            Track& track = tracks_[c.track];
            const bool want = c.a != 0;
            // QUEUED MUTES: while playing it may wait for the bar line. Told what it is already, nothing waits.
            if (c.b != 0 && playing_ && want != track.heard) track.heardNext = want ? 1 : 0;
            else track.heard = want, track.heardNext = -1;
        }
        if (c.c > 0) heardAsked_ = c.c;
        tellHeardDone();
        break;
    case Command::SetSceneAutomation:
        if (validScene(c.scene) && c.a >= 0 && c.a < kSceneLanes && c.b >= 0 && c.b < kAutoSteps && c.value == c.value) {
            SceneLaneStore* const store = writtenLanes(sceneLanes_[c.scene]);
            if (store) store->automation[c.a * kAutoSteps + c.b] = c.value < 0.f ? kAutoNone : (c.value > 1.f ? 1.f : c.value);
        }
        break;
    case Command::ClearSceneAutomation:
        if (SceneLaneStore* store = validScene(c.scene) ? writtenLanes(sceneLanes_[c.scene]) : nullptr)
            for (int lane = 0; lane < kSceneLanes; ++lane)
                if (c.a < 0 || c.a == lane)
                    for (int i = 0; i < kAutoSteps; ++i) store->automation[lane * kAutoSteps + i] = kAutoNone;
        break;
    case Command::SetAutomation:
        if (c.a >= 0 && c.a < kAutoLanes && c.b >= 0 && c.b < kAutoSteps && c.value == c.value && writable(c))
            writable(c)->automation[c.a * kAutoSteps + c.b] = c.value < 0.f ? kAutoNone : (c.value > 1.f ? 1.f : c.value);
        break;
    case Command::ClearAutomation:
        if (SceneStore* store = writable(c))
            for (int lane = 0; lane < kAutoLanes; ++lane)
                if (c.a < 0 || c.a == lane)
                    for (int i = 0; i < kAutoSteps; ++i) store->automation[lane * kAutoSteps + i] = kAutoNone;
        break;
    case Command::SetEffectParam: {
        if (c.value != c.value) break; // never valid: drop it (as SetAutomation drops its NaNs)
        std::unique_ptr<Effect>* place = effectPlace(c.track, c.a);
        if (!place) break;
        const int bus = busOfTrack(c.track);
        if (bus >= 0 && busMix_[bus] >= 0 && c.b == busMix_[bus]) {
            // A bus's LEVEL: kept here and applied after the rest rule has listened (runBuses).
            if (c.value == c.value) busLevel_[bus] = c.value < 0.f ? 0.f : (c.value > 1.f ? 1.f : c.value);
            sceneKnob(sceneLaneOfEffect(c.track, c.a, c.b), busLevel_[bus]); // (its lane rests here: auto-reach)
            break;
        }
        if (validTrack(c.track) && c.b >= 0 && c.b < 4) {
            Track& track = tracks_[c.track];
            const int lane = autoLaneOfEffect(c.a, c.b);
            track.autoBase[lane] = track.autoNow[lane] = c.value;
            track.autoGliding[lane] = false;
            giveLane(track, lane);
        } else if (*place) {
            (*place)->setParam(c.b, c.value); // the master's, or a bus's (or a setting no lane has)
            sceneKnob(sceneLaneOfEffect(c.track, c.a, c.b), c.value); // ...whose scene lane rests here (auto-reach)
        }
        break;
    }
    default:
        return false;
    }
    return true;
}

void Engine::clearPending() {
    for (Track& track : tracks_) {
        for (auto& p : track.pendingNotes) p = Track::PendingNote();
        track.notesWaiting.clearAll();
        for (auto& arp : track.arps) arp = Track::Arp();
    }
    for (Track& track : tracks_) {
        for (auto& lane : track.pending)
            for (auto& p : lane) p = Track::Pending();
        track.hitsWaiting.clearAll();
    }
}

// Roll for the hit, then play it now or put it in a waiting slot.
//
// FEEL (feel_rule.hpp): a lane with HUMAN TIME or HUMAN LEVEL set moves the hit a little, another
// way every time it plays, by a roll worked out from where the hit is and which time this is. A
// lane with SWING plays every second sixteenth late. A lane with none of them goes exactly the way
// it always did.
bool Engine::schedule(Track& track, int lane, const DrumScene& scene, int step, double delaySamples, int bar, long stepAt, bool ahead, bool fill,
                      int swingStep) {
    const LaneFeel feel = track.feel[lane];
    const int swing = laneSwingOf(track.swing[lane] + songSwing_); // the lane's own, and the song's under it
    bool whole = false;
    double late = 0.0; // SWING's part of the wait
    if (feel.time != 0 || swing != 0) {
        // The time of the hit its run begins with (a run of slices moves as one, and still
        // carries the sound on), and a whole number of samples: a part of a sample plays a
        // sample sooner or later by how the sound is cut into blocks.
        // (`scene` is bar `bar` of its cell, and a cell's bars stand in a row: `&scene - bar` is
        // the cell's first. The run may begin bars back: a break longer than a bar, in order.)
        const int back = fill ? feelRunBack(&scene, 0, lane, step) : feelRunBack(&scene - bar, bar, lane, step); // (a FILL: a cell of its own)
        const int headAt = bar * kSteps + step - back; // steps from the cell's top
        const int head = headAt % kSteps;
        double moved = delaySamples;
        if (feel.time != 0) {
            const std::uint32_t seed = takeSeed(feelSeed(static_cast<int>(&track - tracks_), lane, headAt / kSteps, head, stepAt - back), take_);
            moved += feelSamples(feel.time, head, seed, static_cast<double>(sampleRate_) / 1000.0, samplesPerStep_);
        }
        // SWING: by the run's first hit too, so a break in order is one sound, swung or not as a whole
        // (a divided track's ask-global instead: its swing is the song's grid, half-time landing straight).
        late = swingSamples(swing, swingStep >= 0 ? swingStep : head, samplesPerStep_);
        delaySamples = std::ceil(moved + late);
        if (delaySamples < 0.0) {
            if (ahead) return false; // (asked again after a scene move, and its moment has gone by)
            delaySamples = 0.0; // nothing is before the top, and a hit not asked ahead is not before its step
        }
        whole = true;
    }
    // A CONDITIONAL TRIG (cond_rule.hpp): this pass plays it or not. Before CHANCE: a trig that is
    // out consumes no dice, so the chance rolls after it are as they would have been.
    if (!condFires(scene.cond[lane][step], condPass_, condFillNow_)) return true;
    const float chance = scene.chance[lane][step];
    if (chance < 1.f) {
        dice_ = dice_ * 1664525u + 1013904223u;
        if (static_cast<float>(dice_ >> 8) * (1.f / 16777216.f) >= chance) return true;
    }
    float velocity = scene.level[lane][step];
    if (feel.level != 0) velocity = feelLevel(velocity, feel.level, step, takeSeed(feelSeed(static_cast<int>(&track - tracks_), lane, bar, step, stepAt), take_));
    playHit(track, lane, velocity, scene.start[lane][step], -1.f, scene.fx[lane][step], delaySamples, false, whole, late);
    return true;
}

// One hit, with its step effects, now or after a wait. A ratchet is the same
// hit several times across the step; each of its hits is cut by the next, and
// a hit that is CUT stops when its time is up, or when the next of the ratchet
// comes, whichever is first.
void Engine::playHit(Track& track, int lane, float velocity, float start, float part, const StepFx& fx, double delaySamples, bool audition, bool whole, double late) {
    const int hits = fx.hits();
    // CLOCK DIVIDE (div_rule.hpp): its ratchet spans its step, its cut lasts its steps (1: as ever, exactly).
    const double divScale = 1.0 / track.divRate_;
    // (`whole`, a lane with HUMAN TIME or SWING: a ratchet's pieces are whole samples apart, as its wait
    // is. A swung one is squeezed into what is left of its step, `late` less: so its last piece ends
    // on the next step line, as an unswung ratchet's does, and does not cut the next step's hit.)
    const double span = samplesPerStep_ * divScale - late;
    const double gap = whole && hits > 1 ? (std::floor(span / hits) < 1.0 ? 1.0 : std::floor(span / hits)) : samplesPerStep_ * divScale / hits;
    HitPlay how;
    how.audition = audition;
    how.rate = fx.pitch == 0 ? 1.f : std::exp2(static_cast<float>(fx.pitch) / 12.f);
    how.reverse = fx.reverse != 0;
    how.throwTo = fx.throwTo & 3; // every hit of a ratchet is thrown: they are all this one hit
    if (fx.cut != 0) {
        const double life = static_cast<double>(fx.cutSteps()) * samplesPerStep_ * divScale;
        how.life = static_cast<int>(life < gap ? life : gap);
        if (how.life < 1) how.life = 1;
    }
    int more = hits - 1;
    bool begun = false;
    if (delaySamples < 1.0) {
        track.drums.trigger(lane, velocity, start, part, how);
        track.hitsNow |= 1u << lane;
        if (more == 0) return;
        delaySamples += gap; // the rest of the ratchet waits its turn
        --more;
        begun = true;
    }
    for (int k = 0; k < 3; ++k) {
        Track::Pending& p = track.pending[lane][k];
        if (p.velocity <= 0.f) {
            track.hitsWaiting.set(lane * 3 + k);
            p.samplesLeft = delaySamples;
            p.gap = gap;
            p.more = more;
            p.velocity = velocity;
            p.start = start;
            p.part = part;
            p.how = how;
            p.ahead = asking_;
            p.begun = begun;
            p.whole = whole;
            return;
        }
    }
    hitsLost_.fetch_add(1, std::memory_order_relaxed); // the lane's slots were full: the hit is dropped, and counted
}

void Engine::firePending() {
    for (Track& track : tracks_) {
        if (!track.hasDrums) continue;
        track.hitsWaiting.each([&](int i) {
            const int lane = i / 3;
            Track::Pending& p = track.pending[lane][i % 3];
            if (p.velocity > 0.f && p.samplesLeft < 1.0) {
                track.drums.trigger(lane, p.velocity, p.start, p.part, p.how);
                track.hitsNow |= 1u << lane;
                if (p.more > 0) { // a ratchet: the same again, a part of a step on
                    --p.more;
                    p.begun = true;
                    p.samplesLeft += p.gap;
                } else {
                    p = Track::Pending();
                }
            }
            if (!(p.velocity > 0.f)) track.hitsWaiting.clear(i);
        });
    }
}

// Where the song is once the bar now playing ends.
// A scene is as long as the longest cell in it.
int Engine::sceneBars(int scene) const {
    int bars = 1;
    for (const Track& track : tracks_)
        if (track.hasInstrument() && track.bars[scene] > bars) bars = track.bars[scene];
    return bars;
}

// How many steps a scene lasts: every step of its longest cell, or fewer if it has been cut short.
int Engine::sceneSteps(int scene) const {
    const int whole = barStartsAt(scene, sceneBars(scene));
    return steps_[scene] > 0 && steps_[scene] < whole ? steps_[scene] : whole;
}

// The FILL's moment (fill_rule.hpp): the scene's last bar, its last time round; in a scene played alone,
// the last of each REPEATS of its rounds (loopPass_).
bool Engine::fillTimeAt(const Position& at) const {
    if (!validScene(at.scene)) return false; // (never so; it tells GCC, which warned of steps_[] past its end)
    return fillTimeSpan(barStartsAt(at.scene, at.bar), barMeterOf(at.scene, at.bar), sceneSteps(at.scene), loopScene_ ? at.pass : at.repeat,
                        repeats_[at.scene]);
}

// A bar line, for Catch: the bar that has just ended is the last whole bar (where it began and
// ended), and the next begins here. Called where a bar's first step fires, and where a song that
// stops at its end stops (no step fires there, and its last bar is a whole bar all the same).
// Each line is kept (the last kBarLinesKept), so CATCH can take 1, 2 or 4 bars (batch S3); the first of a
// run (Play's first step: a Play always begins a run, apply) only marks where its first bar begins.
void Engine::logFrozenLines(bool on) {
    frozenLog_ = on;
    if (on) {
        frozenBase_ = caughtCount_.load(std::memory_order_relaxed);
        frozenLines_.clear();
    }
}

void Engine::barLine() {
    const std::uint64_t now = caughtCount_.load(std::memory_order_relaxed);
    if (frozenLog_) { // the bar beginning here (Play's first step: this one; after: the next one's).
        // (A song that stops at its end logs one past it, wrapped to its start: first stamped
        // wins when the table is made, so the run's own line for that bar stands.)
        const Position p = firstStep_ ? Position{scene_, repeat_, bar_, loopPass_} : afterThisBar();
        FrozenLine line;
        line.scene = p.scene;
        line.pass = loopScene_ ? p.pass : p.repeat;
        line.bar = p.bar;
        line.at = static_cast<long long>(now - frozenBase_);
        frozenLines_.push_back(line);
    }
    const long long steps = stepsFired_ - barBeganStep_; // (a scene of 3/4: 12; a short last bar: fewer)
    const std::uint64_t n = lineCount_.load(std::memory_order_relaxed);
    lineAt_[n % kBarLinesKept].store(now, std::memory_order_relaxed);
    lineSteps_[n % kBarLinesKept].store(!firstStep_ && steps >= 1 && steps <= kSteps ? static_cast<int>(steps) : kSteps, std::memory_order_relaxed);
    lineCount_.store(n + 1, std::memory_order_release);
    barBeganStep_ = stepsFired_;
}

// QUEUED MUTES: every gate that waited is set (a bar's first sample, or Stop).
void Engine::landHeard() {
    for (Track& track : tracks_) {
        if (track.heardNext >= 0) track.heard = track.heardNext != 0;
        track.heardNext = -1;
    }
    tellHeardDone();
}

void Engine::tellHeardDone() {
    for (const Track& track : tracks_)
        if (track.heardNext >= 0) return;
    heardDone_.store(heardAsked_, std::memory_order_relaxed);
}

void Engine::stopPlaying(bool byHand) {
    playing_ = false;
    landHeard(); // a mute waiting for a bar line that will not come
    countSteps_ = 0; // a COUNT IN under way is called off
    countShown_.store(0, std::memory_order_relaxed);
    clearPending(); // a hit that was waiting for its moment does not come after the song has stopped
    letGoOfNotes(true); // (Stop: a note that rings after let go rings on, so a bounce's tail keeps it)
    if (byHand)
        for (Track& track : tracks_) {
            track.drums.chokeAll();
            if (track.synth) track.synth->chokeAll();
        }
    for (Track& track : tracks_) stillMods(track); // no MOD runs while stopped: every knob is given its centre
    heardTrack_ = -1;
    heardMask_ = 0;
    settleAutomation(); // every automated setting back to where its knob was left
    playStep_.store(-1, std::memory_order_relaxed);
    tellWhere(-1, 0.0, -1);
    tellScene(-1);
}

// AT END STOP: the step about to begin is the one after the song's last (the last scene's last
// bar, its last time round). Not for a scene alone, and not for a bounce, which stops itself.
bool Engine::songEndsNow() const {
    return songStop_ && !loopScene_ && !once_ && !firstStep_ && nextStep_ == 0 && barStartsAt(scene_, bar_ + 1) >= sceneSteps(scene_) &&
           repeat_ + 1 >= repeats_[scene_] && scene_ + 1 >= sceneCount_;
}

Engine::Position Engine::afterThisBar() const {
    if (barStartsAt(scene_, bar_ + 1) < sceneSteps(scene_)) return {scene_, repeat_, bar_ + 1, loopPass_}; // further into the scene
    if (loopScene_) return {scene_, repeat_, 0, loopPass_ + 1 >= repeats_[scene_] ? 0 : loopPass_ + 1}; // (round its REPEATS, for the FILL)
    if (repeat_ + 1 < repeats_[scene_]) return {scene_, repeat_ + 1, 0, 0};
    return {(scene_ + 1) % sceneCount_, 0, 0, 0};
}

// The early hits of step `following` of `then`, set waiting. `elapsed`: how far into the step
// playing this is asked (0 from fireStep; more when a scene move asks again): a hit whose moment
// has gone by then is not asked.
//
// A lane with HUMAN TIME: every hit of it is asked here, a step ahead, since the roll may bring it
// early; and the track keeps that it was (`feelAsked`), so the hit is not begun again on its own
// step if the lane's feel is turned between the two askings.
void Engine::askAheadHits(Track& track, const DrumScene& then, int bar, int following, double elapsed, bool fill) {
    asking_ = true;
    for (int lane = 0; lane < kDrumLanes; ++lane) {
        if (then.level[lane][following] <= 0.f) continue;
        const bool felt = track.feel[lane].time != 0;
        if (then.nudge[lane][following] < 0.f || felt) {
            // (A felt or swung hit counts in whole samples from the sample its asking step began on, so
            // asked again part way through the step it comes on the very sample it would have.)
            const bool whole = felt || track.swing[lane] != 0 || songSwing_ != 0;
            const double wait = (1.0 + then.nudge[lane][following]) * samplesPerStep_ - (whole ? std::floor(elapsed) : elapsed);
            if (!felt && wait < 0.0) continue;
            // Taken: not begun again on its own step. (Asked again too late for its early moment,
            // it is not taken, and comes on its step with the hits that are not early.)
            if (schedule(track, lane, then, following, wait, bar, stepsFired_, true, fill) && felt) track.feelAsked[lane] = stepsFired_; // (stepsFired_: the number the step after this one will have)
        }
    }
    asking_ = false;
}

// CLOCK DIVIDE (div_rule.hpp): the slot a divided track's ahead step reads. Its track bar, in the
// sounding scene: the scene's, or the next scene's when it sounds a global or more past a scene
// line. The FILL where the FILL's time says (the next bar's, past a line).
int Engine::divAheadSlot(Track& track, long sAhead, double start, int scene, bool fillThen, int following) {
    const double soundOut = (static_cast<double>(sAhead) - start) / track.divRate_;
    const Position after = afterThisBar();
    const bool crossed = following == 0 && soundOut >= 1.0 && after.scene != scene;
    const int useScene = crossed ? after.scene : scene;
    const bool useFill = crossed ? fillTimeAt(after) : fillThen;
    return slotOf(track, useScene, static_cast<int>(sAhead / kSteps), useFill);
}

// CLOCK DIVIDE (div_rule.hpp): a divided drum track's asks for this global step. Its phase counts
// its steps; the whole ones this global spans are asked (their early hits were asked ahead), and
// the next one ahead for its early hits. A hit sounds in globals after now; its swing is the
// ask-global's (half-time lands on straight eighths).
void Engine::askDividedDrums(Track& track, int scene, bool fillNow, bool fillThen, int following, bool veryFirst, bool pastEnd, bool advancePhase, bool aheadOnly,
                             double elapsed) {
    const double rate = track.divRate_, scale = 1.0 / rate;
    // This global's window of its steps (a telling pass reads the same window it will not store;
    // asked again, the step's window again).
    const double start = aheadOnly ? track.divStep_ - rate : track.divStep_;
    const double end = start + rate;
    if (advancePhase) track.divStep_ = end;
    if (!aheadOnly) {
        for (long s = track.divDue_ + 1; static_cast<double>(s) < end; ++s) {
            const int divStep = static_cast<int>(s % kSteps);
            const int slot = slotOf(track, scene, static_cast<int>(s / kSteps), fillNow);
            const DrumScene& at = track.drumScenes[slot];
            const double atGlobal = (static_cast<double>(s) - start) * scale;
            for (int lane = 0; lane < kDrumLanes; ++lane) {
                if (at.level[lane][divStep] <= 0.f) continue;
                const float nudge = at.nudge[lane][divStep];
                const bool felt = track.feel[lane].time != 0; // HUMAN TIME may bring it early: asked ahead
                if ((nudge < 0.f || felt) && !(veryFirst && s == 0)) continue;
                double wait = (atGlobal + nudge * scale) * samplesPerStep_; // (its swing is schedule's, by the ask-global)
                if (veryFirst && s == 0 && wait < 0.0) wait = 0.0; // nothing is before the top
                schedule(track, lane, at, divStep, wait, slot % kMaxBars, stepsFired_ - 1 + static_cast<long>(atGlobal), false, fillSlot(track, slot), nextStep_);
            }
            if (!telling_) track.divDue_ = s; // (a telling pass tells what the real one will ask)
        }
    }
    // The next one ahead: its early hits (and HUMAN TIME's), or nothing yet. Played once through,
    // the song's last step asks for nothing past its end (as askAheadHits is not called then).
    const long sAhead = static_cast<long>(std::floor(end + 0.5));
    const int aheadSlot = divAheadSlot(track, sAhead, start, scene, fillThen, following);
    if (!pastEnd && sAhead > track.divDue_ && (aheadOnly || sAhead > track.divAhead_)) {
        const int divStep = static_cast<int>(sAhead % kSteps);
        const DrumScene& at = track.drumScenes[aheadSlot];
        asking_ = true;
        for (int lane = 0; lane < kDrumLanes; ++lane) {
            if (at.level[lane][divStep] <= 0.f) continue;
            if (at.nudge[lane][divStep] >= 0.f && track.feel[lane].time == 0) continue;
            const double wait = ((static_cast<double>(sAhead) - start) * scale + at.nudge[lane][divStep] * scale) * samplesPerStep_ - elapsed;
            if (wait < 0.0) continue; // asked again after a scene move, and its moment has gone by
            schedule(track, lane, at, divStep, wait, aheadSlot % kMaxBars, stepsFired_ + static_cast<long>((static_cast<double>(sAhead) - start) * scale), true,
                     fillSlot(track, aheadSlot), following);
        }
        asking_ = false;
        if (!telling_) track.divAhead_ = sAhead;
    }
    track.askedFrom = track.scenes[aheadSlot / kMaxBars];
    track.askedBar = aheadSlot % kMaxBars;
}

// CLOCK DIVIDE (div_rule.hpp): a divided synth track's asks, one telling pass of them (the caller
// loops the passes, as for askAheadNotes). Due first, then ahead, as the drums'.
void Engine::askDividedNotes(Track& track, int scene, bool fillNow, bool fillThen, int following, bool veryFirst, bool pastEnd, bool advancePhase, bool aheadOnly,
                             double elapsed) {
    const double rate = track.divRate_, scale = 1.0 / rate;
    // This global's window of its steps (a telling pass reads the same window it will not store;
    // asked again, the step's window again).
    const double start = aheadOnly ? track.divStep_ - rate : track.divStep_;
    const double end = start + rate;
    if (advancePhase) track.divStep_ = end;
    const double now = static_cast<double>(stepsFired_ - 1); // this step, counted from Play
    if (!aheadOnly) {
        for (long s = track.divDue_ + 1; static_cast<double>(s) < end; ++s) {
            const int divStep = static_cast<int>(s % kSteps);
            const int slot = slotOf(track, scene, static_cast<int>(s / kSteps), fillNow);
            const double atGlobal = (static_cast<double>(s) - start) * scale;
            for (const Note& note : track.notes[slot]) {
                if (note.velocity <= 0.f || note.step != divStep) continue;
                const ChordPlay play = notePlay(note.play, track.noteFeel); // (the track's FEEL: a loose note as a chord of one)
                const bool chordFx = !play.atRest();
                const bool chordAhead = chordFx && (note.nudge < 0.f || play.time > 0);
                if ((note.nudge < 0.f || chordAhead) && !(veryFirst && s == 0)) continue; // asked ahead (at the top: with the rest)
                double wait = (atGlobal + note.nudge * scale) * samplesPerStep_ + swingSamples(songSwing_, nextStep_, samplesPerStep_);
                if (veryFirst && s == 0 && wait < 0.0) wait = 0.0; // nothing is before the top
                const double at = now + atGlobal + note.nudge * scale;
                Note moved;
                const Note& played = diced(track, note, -1 - s, moved); // (a divided track's own steps: below zero)
                if (chordFx) startChordNote(track, slot, played, true, now + atGlobal, wait);
                else startNote(track, played, wait, at);
            }
            if (!telling_) track.divDue_ = s; // (a telling pass tells what the real one will ask)
        }
        if (!telling_) { // (what the asking ahead changes, kept, in case a scene move takes it back)
            track.strokesBefore = track.strokes;
            track.lastChordBefore = track.lastChord;
            track.chordAskedBefore = track.chordAsked;
            track.looseAskedBefore = track.looseAsked;
            track.looseAskedAllBefore = track.looseAskedAll;
        }
    }
    const long sAhead = static_cast<long>(std::floor(end + 0.5));
    const int aheadSlot = divAheadSlot(track, sAhead, start, scene, fillThen, following);
    if (!pastEnd && sAhead > track.divDue_ && (aheadOnly || sAhead > track.divAhead_)) {
        const int divStep = static_cast<int>(sAhead % kSteps);
        asking_ = true;
        for (const Note& note : track.notes[aheadSlot]) {
            if (note.velocity <= 0.f || note.step != divStep) continue;
            const ChordPlay play = notePlay(note.play, track.noteFeel);
            const bool chordAhead = !play.atRest() && (note.nudge < 0.f || play.time > 0);
            const bool early = note.nudge < 0.f && play.atRest();
            if (!chordAhead && !early) continue;
            const double wait = ((static_cast<double>(sAhead) - start) * scale + note.nudge * scale) * samplesPerStep_ - elapsed +
                                swingSamples(songSwing_, following, samplesPerStep_);
            if (wait < 0.0) continue; // asked again after a scene move, and its moment has gone by
            Note moved;
            const Note& played = diced(track, note, -1 - sAhead, moved);
            if (chordAhead) startChordNote(track, aheadSlot, played, false, now + (static_cast<double>(sAhead) - start) * scale, wait);
            else startNote(track, played, wait, now + (static_cast<double>(sAhead) - start) * scale + note.nudge * scale);
        }
        asking_ = false;
        if (!telling_) track.divAhead_ = sAhead;
    }
    track.askedFrom = track.scenes[aheadSlot / kMaxBars];
    track.askedBar = aheadSlot % kMaxBars;
}

// The early notes and the chords asked ahead of step `following` of the cell bar `slotThen`.
void Engine::askAheadNotes(Track& track, int slotThen, int following, double now, double elapsed) {
    asking_ = true;
    for (const Note& note : track.notes[slotThen]) {
        if (note.velocity <= 0.f || note.step != following) continue;
        const ChordPlay play = notePlay(note.play, track.noteFeel); // (the track's FEEL: a loose note as a chord of one)
        const bool chordAhead = !play.atRest() && (note.nudge < 0.f || play.time > 0);
        if (chordAhead) {
            if (elapsed > 0.0 && (1.0 + (note.nudge < 0.f ? note.nudge : 0.f)) * samplesPerStep_ < elapsed) continue; // (its moment has gone by)
            Note moved;
            startChordNote(track, slotThen, diced(track, note, std::lround(now) + 1, moved), false, now + 1.0,
                           samplesPerStep_ - elapsed + swingSamples(songSwing_, following, samplesPerStep_));
        } else if (note.nudge < 0.f && play.atRest()) {
            // SONG SWING, as a drum hit's: the step after's, this one asked ahead for it.
            const double wait = (1.0 + note.nudge) * samplesPerStep_ - elapsed + swingSamples(songSwing_, following, samplesPerStep_);
            if (wait < 0.0) continue;
            Note moved;
            startNote(track, diced(track, note, std::lround(now) + 1, moved), wait, (now + 1.0) + note.nudge);
        } else {
            continue;
        }
        if (note.play.count && !telling_) track.chordAsked = stepsFired_; // (stepsFired_: the number the step after this one will have)
        if (!note.play.count && !telling_) {
            if (track.looseAsked != stepsFired_) track.looseAskedAll = false;
            track.looseAsked = stepsFired_;
            track.looseAskedAll = track.looseAskedAll || play.time > 0; // (HUMAN TIME on: every loose note of the step went ahead)
        }
    }
    asking_ = false;
}

// After a scene move. The step playing asked a step ahead for the early notes, hits and chords of
// the step after it, from the bar that followed then. If another scene's bar follows now, what was
// asked from the old one is dropped, what the asking changed is put back (the strokes, the chord
// asked), and it is asked again from the new one, as far into the step as the playing is.
void Engine::askAgain(bool endChanged) {
    if (!playing_ || askedFollowing_ < 0) return;
    const int following = askedFollowing_;
    const Position after = afterThisBar();
    const int followingScene = following == 0 ? after.scene : scene_;
    const int followingBar = following == 0 ? after.bar : bar_;
    const bool fillThen = fillTimeAt(following == 0 ? after : Position{scene_, repeat_, bar_, loopPass_});
    const bool lastStep = following == 0 && barStartsAt(scene_, bar_ + 1) >= sceneSteps(scene_) && repeat_ + 1 >= repeats_[scene_] && scene_ + 1 >= sceneCount_;
    const bool pastEnd = playsOnce() && lastStep;
    if (endChanged && !lastStep) return; // (AT END switched anywhere else: nothing asked depends on it)
    const double elapsed = samplesPerStep_ - untilStep_ > 0.0 ? samplesPerStep_ - untilStep_ : 0.0;
    const double now = static_cast<double>(stepsFired_ - 1); // the step playing
    condPass_ = following == 0 ? (loopScene_ ? after.pass : after.repeat) : (loopScene_ ? loopPass_ : repeat_); // the asks ahead read the step after's
    condFillNow_ = fillThen;
    for (Track& track : tracks_) {
        if (!track.hasInstrument()) continue;
        const bool divided = track.divRate_ != 1.f; // CLOCK DIVIDE: its ahead step, not the step after
        const int slotThen = divided ? divAheadSlot(track, static_cast<long>(std::floor(track.divStep_ + 0.5)), track.divStep_ - track.divRate_, scene_, fillThen, following)
                                     : slotOf(track, followingScene, followingBar, fillThen);
        if (!endChanged && track.askedFrom == track.scenes[slotThen / kMaxBars] && track.askedBar == slotThen % kMaxBars) continue; // the same bar: as asked
        for (auto& p : track.pendingNotes)
            if (p.ahead) p = Track::PendingNote();
        for (auto& arp : track.arps)
            if (arp.ahead && !arp.begun) arp = Track::Arp();
        for (int lane = 0; lane < kDrumLanes; ++lane)
            for (auto& p : track.pending[lane]) {
                if (!p.ahead) continue;
                // (FEEL: a hit asked ahead that has not sounded is asked again, or comes on its step. One
                // that has sounded stays "asked": it is not begun a second time on its step.)
                if (!p.begun && track.feelAsked[lane] == stepsFired_) track.feelAsked[lane] = -1;
                p = Track::Pending();
            }
        track.trail.forgetAhead();
        if (track.synth) {
            track.strokes = track.strokesBefore;
            track.lastChord = track.lastChordBefore;
            track.chordAsked = track.chordAskedBefore;
            track.looseAsked = track.looseAskedBefore;
            track.looseAskedAll = track.looseAskedAllBefore;
        }
        track.askedFrom = track.scenes[slotThen / kMaxBars];
        track.askedBar = slotThen % kMaxBars;
        if (pastEnd) continue;
        if (track.hasDrums && !divided) {
            askAheadHits(track, track.drumScenes[slotThen], slotThen % kMaxBars, following, elapsed, fillSlot(track, slotThen));
        } else if (track.hasDrums) {
            askDividedDrums(track, scene_, false, fillThen, following, false, pastEnd, false, true, elapsed);
        } else if (track.synth) {
            for (int pass = track.glideFrom == kFromPaired ? 0 : 1; pass < 2; ++pass) {
                telling_ = pass == 0;
                if (divided) askDividedNotes(track, scene_, false, fillThen, following, false, pastEnd, false, true, elapsed);
                else askAheadNotes(track, slotThen, following, now, elapsed);
            }
            telling_ = false;
        }
    }
}

// Called on the first sample of step `nextStep_`. Hits on the grid play now.
// A late hit of this step, and an early hit of the next step, are both
// somewhere inside the step that is starting, so they are set to wait.
void Engine::fireStep() {
    // Step 1 of a new bar: move on through the song (not on the very first
    // step after Play, which is where the song starts).
    // Bar lines, for Catch: where the bar that has just ended began and ended.
    if (nextStep_ == 0) barLine();
    if (nextStep_ == 0) landHeard(); // QUEUED MUTES land on the bar's first sample
    if (clickOn_ && nextStep_ % 4 == 0) startClick(nextStep_ == 0); // the METRONOME: on the beat, from this step's first sample
    if (nextStep_ == 0 && !firstStep_) {
        const Position next = afterThisBar();
        scene_ = next.scene;
        repeat_ = next.repeat;
        bar_ = next.bar;
        loopPass_ = next.pass;
        const float now = barTempoNow(scene_, bar_);
        if (now != tempo_) useTempo(now); // a scene or a bar with its own tempo
    }
    // The very first step after Play. A hit or note on step 1 that is pushed
    // EARLY would have started just before the bar, and there was no
    // "before": so it starts now, at the top, and is not missed.
    // What the step before asked a step ahead is this step's now: a scene move from here on does
    // not take it back (askAgain).
    for (Track& track : tracks_) {
        track.notesWaiting.each([&](int i) { track.pendingNotes[i].ahead = false; }); // (an empty place's is false)
        for (auto& arp : track.arps) arp.ahead = false;
        track.hitsWaiting.each([&](int i) { track.pending[i / 3][i % 3].ahead = false; });
        track.trail.aheadIsNow();
    }
    const bool veryFirst = firstStep_; // (only ever set for step 1)
    firstStep_ = false;
    const double now = static_cast<double>(stepsFired_++); // this step, counted from Play

    // A scene may be cut short, to any number of steps: its last bar then ends early.
    const int meter = barMeterOf(scene_, bar_);
    const int left = sceneSteps(scene_) - barStartsAt(scene_, bar_); // steps this bar has (at least one: the bar would not have begun otherwise)
    const int following = (nextStep_ + 1) % (left >= meter ? meter : (left < 1 ? 1 : left));
    // An early hit on step 1 belongs to whichever scene the next bar plays.
    const Position after = afterThisBar();
    const int followingScene = following == 0 ? after.scene : scene_;
    const int followingBar = following == 0 ? after.bar : bar_;
    // The FILL (fill_rule.hpp): a cell that has one on plays it in the scene's last bar, its last time round.
    const bool fillNow = fillTimeAt(Position{scene_, repeat_, bar_, loopPass_});
    const bool fillThen = following == 0 ? fillTimeAt(after) : fillNow;
    // The trig conditions' pass (cond_rule.hpp): this step's, and the step after's (past a bar line, the
    // next bar's: the asks ahead read it, as they read its FILL).
    const int passNow = loopScene_ ? loopPass_ : repeat_;
    const int passThen = following == 0 ? (loopScene_ ? after.pass : after.repeat) : passNow;
    // Played once through (a bounce, or a song that stops at its end), the song's last step asks for nothing of its first: an
    // early hit or note there would sound in the song's last moments, and ring on after them.
    const bool pastEnd = playsOnce() && following == 0 && barStartsAt(scene_, bar_ + 1) >= sceneSteps(scene_) && repeat_ + 1 >= repeats_[scene_] &&
                         scene_ + 1 >= sceneCount_;

    for (Track& track : tracks_) {
        condPass_ = passNow; // this step's asks read this step's pass and FILL (the asks ahead set the step after's)
        condFillNow_ = fillNow;
        const bool divided = track.divRate_ != 1.f; // CLOCK DIVIDE: its own steps (asks nothing the same)
        if (track.hasDrums && !divided) {
            const int slotNow = slotOf(track, scene_, bar_, fillNow), barNow = slotNow % kMaxBars;
            const int slotThen = slotOf(track, followingScene, followingBar, fillThen);
            const DrumScene& now = track.drumScenes[slotNow];
            const DrumScene& then = track.drumScenes[slotThen];
            const bool fillNowHere = fillSlot(track, slotNow); // (its slices' runs begin in it: schedule)
            for (int lane = 0; lane < kDrumLanes; ++lane) {
                if (track.feelAsked[lane] == stepsFired_ - 1) continue; // FEEL: this step's hit was asked for a step ago
                if (now.level[lane][nextStep_] > 0.f && now.nudge[lane][nextStep_] >= 0.f) {
                    schedule(track, lane, now, nextStep_, now.nudge[lane][nextStep_] * samplesPerStep_, barNow, stepsFired_ - 1, false, fillNowHere);
                } else if (veryFirst && now.level[lane][0] > 0.f) {
                    schedule(track, lane, now, 0, 0.0, barNow, stepsFired_ - 1, false, fillNowHere);
                }
            }
            track.askedFrom = track.scenes[slotThen / kMaxBars];
            track.askedBar = slotThen % kMaxBars;
            condPass_ = passThen; // the asks ahead read the step after's
            condFillNow_ = fillThen;
            if (!pastEnd) askAheadHits(track, then, slotThen % kMaxBars, following, 0.0, fillSlot(track, slotThen));
        } else if (track.hasDrums) {
            askDividedDrums(track, scene_, fillNow, fillThen, following, veryFirst, pastEnd, true, false, 0.0);
        } else if (track.synth && !divided) {
            // The notes whose time was up have been let go already
            // (fireNoteOffs). Start this step's.
            // A late note waits; an early one belongs to the step after
            // this and is set waiting now, as a drum hit is.
            // A chord's note with a chord effect set goes its own way (startChordNote): with
            // HUMAN TIME it may be early, so it is asked for a step ahead, as an early note is.
            // Which of the two askings takes a chord's note is read from its values (early: the
            // step before), and they may be turned between the two (X held on a playing chord).
            // So the track keeps which step's chord it has asked ahead for (`chordAsked`): that
            // chord is not begun again on its own step, whatever it says now, and one that says
            // "early" now but was not asked begins on its step, its early keys with the step.
            // (Only the step is kept, not the bar: NEXT SCENE moves the playing to another
            // scene's number between the two askings, and the chord is the same chord.)
            // The track's FEEL (feel_rule.hpp) takes its loose notes the same way: each a chord of one.
            // Which went ahead is kept as a chord's is (`looseAsked`): all of them when HUMAN TIME was
            // on then, else only the early ones.
            const int slotNow = slotOf(track, scene_, bar_, fillNow);
            const bool asked = track.chordAsked == stepsFired_ - 1;
            const bool looseAsked = track.looseAsked == stepsFired_ - 1, looseAll = looseAsked && track.looseAskedAll;
            const int slotThen = slotOf(track, followingScene, followingBar, fillThen);
            // GLIDE FROM PAIRED: a note's key comes from its place among the notes of its own
            // moment, so the step's notes are gone through twice, by the one set of conditions:
            // first only told to the trail as coming (`telling_`: startNote and startChordNote
            // then begin nothing and change nothing), then begun. Any other track: once, as ever.
            const bool paired = track.glideFrom == kFromPaired;
            if (paired) track.trail.window(now);
            for (int pass = paired ? 0 : 1; pass < 2; ++pass) {
                telling_ = pass == 0;
                condPass_ = passNow; // each pass asks this step's notes anew (the asks ahead below set the step after's)
                condFillNow_ = fillNow;
                for (const Note& note : track.notes[slotNow]) {
                    if (note.play.count && asked) continue; // (begun a step ago, or waiting since)
                    if (!note.play.count && (looseAll || (looseAsked && note.nudge < 0.f))) continue; // (the same, a loose note)
                    Note moved; // (DICE: the note with its key rolled, the track's dice on; this step's roll)
                    if (!notePlay(note.play, track.noteFeel).atRest()) {
                        // SONG SWING, as a drum hit's: every second sixteenth late, on this step's count.
                        if (note.velocity > 0.f && note.step == nextStep_)
                            startChordNote(track, slotNow, diced(track, note, std::lround(now), moved), true, now, swingSamples(songSwing_, nextStep_, samplesPerStep_));
                        continue;
                    }
                    if (note.velocity > 0.f && note.step == nextStep_ && note.nudge >= 0.f)
                        startNote(track, diced(track, note, std::lround(now), moved), note.nudge * samplesPerStep_ + swingSamples(songSwing_, nextStep_, samplesPerStep_), now + note.nudge);
                    else if (veryFirst && note.velocity > 0.f && note.step == 0) startNote(track, diced(track, note, std::lround(now), moved), 0.0, now);
                }
                if (!telling_) { // (what the asking ahead changes, kept, in case a scene move takes it back)
                    track.strokesBefore = track.strokes;
                    track.lastChordBefore = track.lastChord;
                    track.chordAskedBefore = track.chordAsked;
                    track.looseAskedBefore = track.looseAsked;
                    track.looseAskedAllBefore = track.looseAskedAll;
                }
                condPass_ = passThen; // the asks ahead read the step after's
                condFillNow_ = fillThen;
                if (!pastEnd) askAheadNotes(track, slotThen, following, now, 0.0);
            }
            track.askedFrom = track.scenes[slotThen / kMaxBars];
            track.askedBar = slotThen % kMaxBars;
            // (`telling_` is false again here: the last time through is the real one.)
        } else if (track.synth) {
            // CLOCK DIVIDE: its own steps, told first for a PAIRED track as ever (the phase moves once).
            const bool paired = track.glideFrom == kFromPaired;
            if (paired) track.trail.window(now);
            for (int pass = paired ? 0 : 1; pass < 2; ++pass) {
                telling_ = pass == 0;
                condPass_ = passNow;
                condFillNow_ = fillNow;
                askDividedNotes(track, scene_, fillNow, fillThen, following, veryFirst, pastEnd, pass == 1, false, 0.0); // the phase moves on the real pass
                condPass_ = passThen;
                condFillNow_ = fillThen;
            }
            // (`telling_` is false again here: the last time through is the real one.)
        }
    }
    // Automation: where each lane is to be by the middle of this step.
    autoPhase_ = 0.0;
    for (Track& track : tracks_) {
        if (!track.hasInstrument()) continue;
        // CLOCK DIVIDE: a divided track's locks move with its notes (its automation is its steps too).
        const int at = track.divRate_ != 1.f && track.divDue_ >= 0
                           ? (slotOf(track, scene_, static_cast<int>(track.divDue_ / kSteps), fillNow) % kMaxBars) * kSteps + static_cast<int>(track.divDue_ % kSteps)
                           : (slotOf(track, scene_, bar_, fillNow) % kMaxBars) * kSteps + nextStep_;
        for (int lane = 0; lane < kAutoLanes; ++lane) {
            if (track.autoWaits(lane)) { // the FX screen is trying another effect in the slot
                track.autoGliding[lane] = false;
                continue;
            }
            const float written = track.autoAt(scene_, lane)[at];
            const float to = written >= 0.f ? written : track.autoBase[lane];
            if (to < 0.f || to == track.autoNow[lane]) {
                track.autoGliding[lane] = false;
                continue;
            }
            track.autoFrom[lane] = track.autoNow[lane] < 0.f ? to : track.autoNow[lane];
            track.autoTo[lane] = to;
            track.autoGliding[lane] = true;
        }
    }
    // THE SCENE'S LANES (auto-reach): by the scene's own bar and step, never a cell's (no FILL, no divide).
    const float* const sceneAuto = sceneLanes_[scene_]->automation;
    const int sceneAt = bar_ * kSteps + nextStep_;
    for (int lane = 0; lane < kSceneLanes; ++lane) {
        if (sceneWaits(lane)) { // the FX screen is trying another effect in the slot
            sceneGliding_[lane] = false;
            continue;
        }
        const float written = sceneAt >= 0 && sceneAt < kAutoSteps ? sceneAuto[lane * kAutoSteps + sceneAt] : kAutoNone;
        const float to = written >= 0.f ? written : sceneBase_[lane];
        if (to < 0.f || to == sceneNow_[lane]) {
            sceneGliding_[lane] = false;
            continue;
        }
        sceneFrom_[lane] = sceneNow_[lane] < 0.f ? to : sceneNow_[lane];
        sceneTo_[lane] = to;
        sceneGliding_[lane] = true;
    }
    askedFollowing_ = following;
    playStep_.store(nextStep_, std::memory_order_relaxed);
    tellWhere(nextStep_, 0.0, -1);
    tellScene(scene_);
    playRepeat_.store(repeat_, std::memory_order_relaxed);
    playPass_.store(loopPass_, std::memory_order_relaxed);
    playBar_.store(bar_, std::memory_order_relaxed);
    nextStep_ = following;
}

// A track's instrument taken away, and everything it was waiting to play. On the audio thread.
void Engine::takeAway(int t) {
    Track& track = tracks_[t];
    track.going = false;
    track.goingGain = 1.f;
    if (track.synth) {
        // Freeing is not for this thread: hand it back. Always: a synth
        // kept here would play the next song's notes in place of its instrument.
        Trash trash;
        trash.pointer = track.synth.release();
        bin(trash);
    }
    if (track.trackSample) { // the synth that read it has gone
        Trash trash;
        trash.isSample = true;
        trash.pointer = track.trackSample;
        track.trackSample = nullptr;
        bin(trash);
    }
    if (track.trackZones) { // ...and its zones, if it had them
        Trash trash;
        trash.isZones = true;
        trash.pointer = track.trackZones;
        track.trackZones = nullptr;
        bin(trash);
    }
    if (track.trackTable) { // ...and MORPH's own table
        Trash trash;
        trash.isTable = true;
        trash.pointer = track.trackTable;
        track.trackTable = nullptr;
        bin(trash);
    }
    if (track.frozen_) { // FROZEN: the file goes with the instrument (a new one plays no stranger's take)
        Trash trash;
        trash.isFrozen = true;
        trash.pointer = track.frozen_;
        track.frozen_ = nullptr;
        bin(trash);
    }
    track.hasDrums = false;
    track.grainCount.store(-1, std::memory_order_relaxed);
    track.glideFrom = kFromTop;
    track.heardNext = -1; // (a mute that waited for the bar line: the track is gone)
    // Its MODs go OFF, as GLIDE FROM goes back to TOP: the effects stay, so what was added to
    // their settings and the sends is taken off first.
    stillMods(track);
    for (int m = 0; m < kModsPerTrack; ++m) {
        track.mods[m] = ModSettings();
        const int lane = modDepthLane(m); // (its DEPTH lane back at no depth, with it)
        track.autoBase[lane] = track.autoNow[lane] = track.autoFrom[lane] = track.autoTo[lane] = modDepthToLane(0.f);
        track.autoGliding[lane] = false;
    }
    if (heardTrack_ == t) heardTrack_ = -1, heardMask_ = 0;
    modsChanged();
    for (LaneFeel& feel : track.feel) feel = LaneFeel(); // the next kit here plays plain until it is told
    track.noteFeel = TrackFeel();                         // ...and the next synth's notes
    track.noteDice = NoteDice();                          // ...its dice too
    track.looseAsked = -1;
    for (std::uint8_t& swing : track.swing) swing = 0;
    for (long& asked : track.feelAsked) asked = -1;
    track.level = track.levelNow = track.levelSet = kUsualTrackLevel; // a track that comes back starts at its usual level and pan
    track.panL = track.panR = track.panLNow = track.panRNow = 1.f;
    track.panSet = track.modMix[0] = track.modMix[1] = 0.f;
    track.levelKnob = kUsualTrackLevel, track.panKnob = 0.f; // ...and its LEVEL and PAN lanes rest there
    track.autoBase[kAutoLevelLane] = track.autoNow[kAutoLevelLane] = mixLaneOfGain(kUsualTrackLevel, kUsualTrackLevel);
    track.autoBase[kAutoPanLane] = track.autoNow[kAutoPanLane] = panLaneOf(0.f);
    track.autoGliding[kAutoLevelLane] = track.autoGliding[kAutoPanLane] = false;
    track.drums.reset();
    for (int lane = 0; lane < kDrumLanes; ++lane) {
        if (!track.laneSamples[lane]) continue;
        Trash trash;
        trash.isSample = true;
        trash.pointer = track.laneSamples[lane];
        track.drums.setLaneSample(lane, nullptr, 0);
        track.laneSamples[lane] = nullptr;
        bin(trash);
    }
    for (int lane = 0; lane < kDrumLanes; ++lane) track.drums.setLaneLevel(lane, 1.f), track.drums.setLaneChoke(lane, kChokeNone); // (the next kit here is in no group until told)
    for (int lane = 0; lane < kDrumLanes; ++lane) track.drums.setLaneCuts(lane, 0, 0, 0, nullptr); // ...and has no cuts of its own (SLICES AT THE HITS)
    // Its patterns: every scene back to the blank store, nothing written, nothing copied. The stores
    // go back in the holder RemoveInstrument brought (one thing in the trash), or one by one.
    SceneSet* const holder = track.goneSet;
    track.goneSet = nullptr;
    for (int scene = 0; scene < kMaxScenes; ++scene) {
        SceneStore* const leaving = written(track.scenes[scene]);
        track.scenes[scene] = blankScene();
        if (!leaving) continue;
        if (holder) {
            holder->scenes[scene] = leaving;
        } else {
            Trash trash;
            trash.isStore = true;
            trash.pointer = leaving;
            bin(trash);
        }
    }
    if (holder) {
        Trash trash;
        trash.isImage = true;
        trash.pointer = holder;
        bin(trash);
    }
    for (double& off : track.offIn) off = kNoNote;
    for (auto& p : track.pendingNotes) p = Track::PendingNote();
    for (auto& arp : track.arps) arp = Track::Arp();
    for (auto& lane : track.pending)
        for (auto& p : lane) p = Track::Pending();
    track.keysHeld.clearAll();
    track.auditioned.clearAll();
    track.notesWaiting.clearAll();
    track.hitsWaiting.clearAll();
    for (int bus = 0; bus < kBuses; ++bus) { // the next instrument here starts with its sends as they are set
        track.throwLeft[bus] = 0.0;
        track.throwNow[bus] = 0.f;
    }
}

// The commands sent, in order. A track taken away while it sounded fades first (renderTrack,
// renderChunk): what was sent after it waits for the end of the fade, so it still comes in the
// order it was sent. Other takings away go on fading beside it (a new song takes every track away
// at once). Called at the start of render(), and again at the end of a chunk that ends a fade.
void Engine::takeCommands() {
    const bool pinged = mainPinged_.exchange(false, std::memory_order_relaxed);
    bool tookAny = pinged;
    if (holding_.load(std::memory_order_relaxed)) {
        if (going_ > 0) return;
        apply(held_);
        holding_.store(false, std::memory_order_release);
    }
    Command command;
    while (!holding_.load(std::memory_order_relaxed) && commands_.pop(command)) {
        tookAny = true;
        if (going_ > 0 && command.type != Command::RemoveInstrument) {
            held_ = command;
            holding_.store(true, std::memory_order_release);
        } else {
            apply(command);
        }
    }
    // Signs of life from the app: a heartbeat, or anything it sent (a sender that sends is alive).
    // heardMain_ latches on heartbeats alone, so an engine that never hears one (a bounce, an old
    // test) never lets anything go.
    if (tookAny) heardMainAt_ = renderedFrames_;
    if (pinged) heardMain_ = true;
}

void Engine::render(float* interleaved, int frames) {
    const LoadMeter::Timing timed(load_, frames / static_cast<double>(sampleRate_)); // how long this call takes, against how long its sound lasts
    const FlushDenormals flushed(flush_.load(std::memory_order_relaxed)); // if asked for: on for this call, then the thread is as it was
    // THE HAND-OFF: the helpers are woken now, once for the block, so they are awake by its first chunk and stay so
    // until it ends (workerLoop). Only where tracks will be shared out (two or more: renderChunk); a track the
    // commands below bring is met by renderChunk's own wake.
    if (!workers_.empty()) {
        int sounding = 0;
        for (const Track& track : tracks_) sounding += track.hasInstrument() ? 1 : 0;
        if (sounding >= 2) {
            inBlock_.store(true, std::memory_order_release);
            if (asleep_.load(std::memory_order_relaxed) > 0) wakeHelpers();
        }
    }
    takeCommands();
    Command command;
    if (going_ == 0) while (live_.pop(command)) apply(command); // after everything sent: held while a track fades out, as those are

    float peaks[kNumTracks] = {};
    while (frames > 0) {
        int chunk = frames < kMaxBlock ? frames : kMaxBlock;
        // A step starts on its exact sample: the chunk ends where the next
        // step begins. Drum hits that are waiting come on theirs whether
        // the song is playing or not (a ratchet heard by hand has its later
        // hits waiting).
        // A song that stops at its end stops on the first sample of the step after its last, exactly
        // as a Stop taken there would (before anything of that sample: a Stop is taken first).
        if (playing_ && untilStep_ <= 0.0 && songEndsNow()) {
            barLine(); // Catch: the song's last bar is the last bar it played
            stopPlaying(false);
            songEnded_.store(playsTaken_, std::memory_order_relaxed);
        }
        // A COUNT IN: a click on each beat of it; where it ends the song begins, on that very sample.
        if (countSteps_ > 0 && untilCount_ <= 0.0) {
            if (countAt_ >= countSteps_) {
                countSteps_ = 0;
                countShown_.store(0, std::memory_order_relaxed);
                startPlaying(countPlay_);
            } else {
                if (countAt_ % 4 == 0) startClick(countAt_ == 0);
                countShown_.store((countSteps_ - countAt_ + 3) / 4, std::memory_order_relaxed);
                ++countAt_;
                untilCount_ += samplesPerStep_;
            }
        }
        firePending();
        double next = 1e18;
        if (countSteps_ > 0 && untilCount_ < next) next = untilCount_;
        if (playing_) {
            fireNoteOffs(); // before the step, so a note that ends where the next begins is let go first
            firePendingNotes();
            if (untilStep_ <= 0.0) {
                fireStep();
                untilStep_ += samplesPerStep_;
                sinceStep_ = 0; // a MOD's ticks count from here
            }
            fireArps(); // after the step: a chord that begins now has its first note now
            next = untilStep_;
        }
        // Stop the chunk at whichever comes first: the next step, the next
        // waiting hit, or the next note to be let go.
        for (Track& track : tracks_) {
            if (track.synth && playing_) {
                track.keysHeld.each([&](int pitch) {
                    if (track.offIn[pitch] < next) next = track.offIn[pitch];
                });
                track.notesWaiting.each([&](int i) {
                    const Track::PendingNote& p = track.pendingNotes[i];
                    if (p.velocity > 0.f && p.samplesLeft < next) next = p.samplesLeft;
                });
                for (const auto& arp : track.arps)
                    if (arp.on && arp.wait < next) next = arp.wait;
            }
            if (!track.hasDrums) continue;
            track.hitsWaiting.each([&](int i) {
                const Track::Pending& p = track.pending[i / 3][i % 3];
                if (p.velocity > 0.f && p.samplesLeft < next) next = p.samplesLeft;
            });
        }
        if (next < chunk) {
            const int toNext = static_cast<int>(std::ceil(next));
            if (toNext < chunk) chunk = toNext < 1 ? 1 : toNext;
        }
        // A chunk ends where a fade of a track taken away does. Here, with the other cuts and before
        // anything is moved on by the chunk's length: cut after the clock had moved, a step, its notes
        // and its hits came up to a chunk early (review 2026-11-23).
        if (going_ > 0) {
            const double down = 1.0 / (kGoneFadeSeconds * sampleRate_);
            for (const Track& track : tracks_)
                if (track.going) {
                    const int left = static_cast<int>(std::ceil(track.goingGain / down - 1e-6));
                    if (left >= 1 && left < chunk) chunk = left;
                }
        }
        // MOD: a tick every kModTick samples, counted from the first sample of the step playing (or,
        // stopped, from X going down on a modulated knob). The chunk is cut on the next tick, but
        // only while some MOD runs: a song with none is cut as it always was, to the bit.
        if (playing_ ? anyMod_ : heardMask_ != 0) {
            const long since = playing_ ? sinceStep_ : heardFor_;
            const int into = static_cast<int>(since % kModTick);
            if (into == 0) {
                // Where the song is at this chunk's first sample: read BEFORE the chunk is taken off
                // untilStep_ (after, it would be the chunk's end, a chunk late).
                const double at = playing_ ? modPosition(stepsFired_, samplesPerStep_, untilStep_) : static_cast<double>(heardFor_) / samplesPerStep_;
                // A FREE LFO's: seconds since Play (or X), whole samples counted, so no tempo moves it.
                const double seconds = static_cast<double>(playing_ ? playedFor_ : heardFor_) / static_cast<double>(sampleRate_);
                runMods(at, seconds, (since / kModTick) % kModMacroTicks == 0);
            }
            if (kModTick - into < chunk) chunk = kModTick - into;
        }
        if (playing_) {
            untilStep_ -= chunk;
            tellWhere(playStep_.load(std::memory_order_relaxed), samplesPerStep_ > 0.0 ? 1.0 - untilStep_ / samplesPerStep_ : 0.0, -1);
        }
        if (countSteps_ > 0) {
            untilCount_ -= chunk;
            tellWhere(-1, samplesPerStep_ > 0.0 ? 1.0 - untilCount_ / samplesPerStep_ : 0.0, countSteps_ - countAt_);
        }
        for (Track& track : tracks_) {
            if (track.synth && playing_) {
                track.keysHeld.each([&](int pitch) {
                    if (track.offIn[pitch] < kNoNote) track.offIn[pitch] -= chunk;
                });
                track.notesWaiting.each([&](int i) {
                    Track::PendingNote& p = track.pendingNotes[i];
                    if (p.velocity > 0.f) p.samplesLeft -= chunk;
                });
                for (auto& arp : track.arps)
                    if (arp.on) arp.wait -= chunk;
            }
            if (!track.hasDrums) continue;
            track.hitsWaiting.each([&](int i) {
                Track::Pending& p = track.pending[i / 3][i % 3];
                if (p.velocity > 0.f) p.samplesLeft -= chunk;
            });
        }
        if (playing_) sinceStep_ += chunk, playedFor_ += chunk;
        else if (heardMask_) heardFor_ += chunk;
        ++chunks_;
        renderedFrames_ += static_cast<std::uint64_t>(chunk);
        // Auditions outliving the app (its heartbeat over kOrphanAuditionMs ago): let go, as their NoteOffs would.
        // (Before any heartbeat ever arrived, as in the tests that send none and a bounce: as always.)
        if (heardMain_ && renderedFrames_ - heardMainAt_ > static_cast<std::uint64_t>(kOrphanAuditionMs) * static_cast<std::uint64_t>(sampleRate_) / 1000u) letGoOfAuditions();
        renderChunk(interleaved, chunk, peaks);
        interleaved += 2 * chunk;
        frames -= chunk;
        // The fade has ended: what was sent after the taking away comes now, not a block later.
        if (holding_.load(std::memory_order_relaxed) && going_ == 0) takeCommands();
    }
    for (int t = 0; t < kNumTracks; ++t) tracks_[t].peak.store(peaks[t], std::memory_order_relaxed);
    chunksShown_.store(chunks_, std::memory_order_relaxed);
    wakesShown_.store(wakes_, std::memory_order_relaxed);
    inBlock_.store(false, std::memory_order_release); // the helpers go back to sleep
}

// A lane's centre moves (automation, Stop): give it on.
void Engine::applyAuto(Track& track, int lane, float value) {
    track.autoNow[lane] = value;
    giveLane(track, lane);
}

// Give a lane to what it belongs to: a macro of the synth, a setting of an effect, or a send.
// The one way a lane's value goes out (automation, Stop, a knob's own command, a MOD's tick):
// its centre plus what the MODs add, held to 0..1 (modGiven). With nothing added it is the
// centre as it is, in the same call as before there were MODs: a song with no MOD is the same
// to the bit. The centre itself is never changed here, so automation and Stop still compare
// with the knob's value, never the wobble.
void Engine::giveLane(Track& track, int lane) {
    const float offset = track.modOffset[lane], centre = track.autoNow[lane];
    if (offset != 0.f && !(centre >= 0.f)) return; // a centre not known yet (an effect not told its settings): nothing to move about
    const float value = modGiven(centre, offset);
    if (lane < 8) {
        if (track.synth) track.synth->setMacro(lane, value);
    } else if (lane < 8 + kTrackSlots * 4) {
        if (track.effects[(lane - 8) / 4]) track.effects[(lane - 8) / 4]->setParam((lane - 8) % 4, value);
    } else if (lane < kAutoSendLane + kBuses) {
        track.send[lane - kAutoSendLane] = value < 0.f ? 0.f : (value > 1.f ? 1.f : value); // it glides from there by itself (feedBuses)
    } else if (lane == kAutoLevelLane) {
        // LEVEL (auto-reach): at its knob exactly the knob's gain, else the lane's dB; a MOD on LEVEL moves about it (giveMix).
        track.levelSet = centre == track.autoBase[lane] ? track.levelKnob : mixGainOfLane(centre, kUsualTrackLevel);
        giveMix(track);
    } else if (lane == kAutoPanLane) {
        track.panSet = centre == track.autoBase[lane] ? track.panKnob : panOfLane(centre);
        giveMix(track);
    } // (lanes 22, 23 are the MODs' DEPTH: runMods reads them at each tick, nothing is given)
}

// THE SCENE'S LANES (auto-reach): a lane's centre given to what it belongs to. The master's LEVEL and PAN (at
// their knob, exactly the knob), a bus's LEVEL (its effect's MIX: the engine's own, busLevel_), or a setting of
// the master's or a bus's effect. No MOD reaches these: the centre is what is given.
void Engine::giveSceneLane(int lane) {
    const float v = sceneNow_[lane];
    if (!(v >= 0.f)) return; // not known yet (an effect not told its settings)
    const bool atKnob = v == sceneBase_[lane];
    if (lane == kSceneLevelLane) {
        const float level = atKnob ? masterLevelKnob_ : mixGainOfLane(v, 1.f);
        masterLevel_ = level > 4.f ? 4.f : level;
        return;
    }
    if (lane == kScenePanLane) {
        panGains(atKnob ? masterPanKnob_ : panOfLane(v), masterPanL_, masterPanR_);
        return;
    }
    const int track = sceneLaneTrack(lane), setting = sceneLaneSetting(lane), bus = busOfTrack(track);
    if (bus >= 0 && busMix_[bus] >= 0 && setting == busMix_[bus]) {
        busLevel_[bus] = v > 1.f ? 1.f : v;
        return;
    }
    std::unique_ptr<Effect>* place = effectPlace(track, sceneLaneSlot(lane));
    if (place && *place) (*place)->setParam(setting, v);
}

// A knob of the master or a bus turned (SetEffectParam, a bus's LEVEL): its scene lane rests there, and is there now.
void Engine::sceneKnob(int lane, float value) {
    if (lane < 0 || lane >= kSceneLanes) return;
    sceneBase_[lane] = sceneNow_[lane] = value;
    sceneGliding_[lane] = false;
}

bool Engine::sceneWaits(int lane) const {
    if (!sceneLaneIsEffect(lane)) return false;
    const int bit = lane < kSceneLevelLane ? lane / 4 : 2 + (lane - kSceneBusLane) / 4;
    return ((sceneHeld_ >> bit) & 1) != 0;
}

// LEVEL and PAN given (batch 8): the mixer's own (levelSet, panSet), with what the MODs on them add
// (modLevelGiven, modPanGiven). With nothing added, exactly what SetTrackLevel and SetTrackPan gave
// before there were MODs: the render's at-rest path is taken as it always was.
void Engine::giveMix(Track& track) {
    const float level = modLevelGiven(track.levelSet, track.modMix[0]);
    track.level = level > 4.f ? 4.f : level;
    panGains(modPanGiven(track.panSet, track.modMix[1]), track.panL, track.panR);
}

// ---- MOD: a track's two modulators (mod_rule.hpp) -------------------------------------------

// One tick, on the audio thread, before the tracks are shared out (the helpers only read what it
// sets). Each MOD that runs works out what it adds at `position` (mod_rule.hpp: from where the song
// is, never from the tick before), two on one lane add, and the lane is given only if that
// changed: a held STEPPER value costs a compare. A synth's macros are given on `macros` ticks only
// (every kModMacroTicks'th: each change works a whole tone out again). A lane whose slot the FX
// screen is trying effects in waits (its offset was put back to 0 by the hold), and a setting that
// is a choice is never moved.
void Engine::runMods(double steps, double seconds, bool macros) {
    for (int t = 0; t < kNumTracks; ++t) {
        Track& track = tracks_[t];
        const unsigned mask = playing_ ? 3u : (t == heardTrack_ ? heardMask_ : 0u);
        if (!mask || !track.hasInstrument()) continue;
        float added[kModsPerTrack] = {};
        bool runs[kModsPerTrack] = {};
        for (int m = 0; m < kModsPerTrack; ++m) {
            const ModSettings& mod = track.mods[m];
            if (!((mask >> m) & 1u) || !mod.runs() || (modTargetIsMacro(mod.target) && !macros)) continue;
            runs[m] = true;
            const double position = modPositionFor(mod, steps, seconds); // (a FREE LFO's: seconds)
            // At the depth its DEPTH lane has now (batch 7): where the scene's automation has it, or,
            // where the lane rests on its knob, the MOD's own DEPTH exactly (0..1 and back is not
            // always the same float).
            const int l = modDepthLane(m);
            const float lane = track.autoNow[l];
            added[m] = modOffsetAt(mod, position, t, m, lane >= 0.f && lane != track.autoBase[l] ? modDepthFromLane(lane) : mod.depth, take_);
            track.modShown[m].store(added[m], std::memory_order_relaxed);
            track.modPlace[m].store(stepperPlace(mod, position), std::memory_order_relaxed);
            track.modAt[m].store(position, std::memory_order_relaxed);
        }
        for (int m = 0; m < kModsPerTrack; ++m) {
            if (!runs[m]) continue;
            const int lane = track.mods[m].target;
            if (m == 1 && runs[0] && track.mods[0].target == lane) continue; // added in with MOD 1's
            if (modTargetIsMix(lane)) { // LEVEL or PAN: not a lane
                float sum = added[m];
                if (m == 0 && runs[1] && track.mods[1].target == lane) sum += added[1];
                float& now = track.modMix[lane - kModTargetLevel];
                if (sum == now) continue;
                now = sum;
                giveMix(track);
                continue;
            }
            if (track.autoWaits(lane)) continue;
            const int slot = autoSlotOfLane(lane);
            if (slot >= 0 && ((track.slotChoices[slot] >> ((lane - 8) % 4)) & 1)) continue;
            float sum = added[m];
            if (m == 0 && runs[1] && track.mods[1].target == lane) sum += added[1];
            if (sum == track.modOffset[lane]) continue;
            track.modOffset[lane] = sum;
            giveLane(track, lane);
        }
    }
}

// A lane's offset back to nothing, and the lane given its centre (where the centre is known).
void Engine::stillLane(Track& track, int lane) {
    if (modTargetIsMix(lane)) { // LEVEL or PAN: the mixer's own given again
        float& now = track.modMix[lane - kModTargetLevel];
        if (now == 0.f) return;
        now = 0.f;
        giveMix(track);
        return;
    }
    if (lane < 0 || lane >= kAutoLanes || track.modOffset[lane] == 0.f) return;
    track.modOffset[lane] = 0.f;
    if (track.autoNow[lane] >= 0.f) giveLane(track, lane);
}

void Engine::stillMods(Track& track) {
    for (int lane = 0; lane < kAutoLanes; ++lane) stillLane(track, lane);
    stillLane(track, kModTargetLevel);
    stillLane(track, kModTargetPan);
    for (int m = 0; m < kModsPerTrack; ++m) {
        track.modShown[m].store(0.f, std::memory_order_relaxed);
        track.modPlace[m].store(-1, std::memory_order_relaxed);
        track.modAt[m].store(kModNotRunning, std::memory_order_relaxed);
    }
}

void Engine::modsChanged() {
    anyMod_ = false;
    for (const Track& track : tracks_)
        for (const ModSettings& mod : track.mods) anyMod_ = anyMod_ || mod.runs();
}

bool Engine::setMod(int track, int mod, const ModSettings& settings) {
    if (!validTrack(track) || mod < 0 || mod >= kModsPerTrack) return false;
    bool sent = true;
    Command c;
    c.track = track;
    c.a = mod;
    c.type = Command::SetModStep;
    for (int step = 0; step < kModSteps; ++step) { // the row first: a MOD turned on by the last field plays it at once
        c.b = step;
        c.value = settings.steps[step];
        sent = send(c) && sent;
    }
    c.type = Command::SetMod;
    for (int field = kModFields - 1; field >= 0; --field) { // KIND last, so it comes on with the rest in place
        c.b = field;
        c.value = modGet(settings, field);
        sent = send(c) && sent;
    }
    return sent;
}

float Engine::modShown(int track, int mod) const {
    return validTrack(track) && mod >= 0 && mod < kModsPerTrack ? tracks_[track].modShown[mod].load(std::memory_order_relaxed) : 0.f;
}

int Engine::modPlace(int track, int mod) const {
    return validTrack(track) && mod >= 0 && mod < kModsPerTrack ? tracks_[track].modPlace[mod].load(std::memory_order_relaxed) : -1;
}

double Engine::modNow(int track, int mod) const {
    return validTrack(track) && mod >= 0 && mod < kModsPerTrack ? tracks_[track].modAt[mod].load(std::memory_order_relaxed) : kModNotRunning;
}

// Move every gliding lane on. The glide takes the first half of a step, in
// eight moves: smooth to the ear, and few enough that a synth which works a
// lot out again at each change (Phazed) is not asked to too often.
void Engine::glideAutomation(int frames) {
    const double before = autoPhase_;
    autoPhase_ += frames / samplesPerStep_;
    const int was = static_cast<int>(before * 16.0), now = static_cast<int>(autoPhase_ * 16.0);
    if (now == was && before > 0.0) return;
    const float part = autoPhase_ >= 0.5 ? 1.f : static_cast<float>((now < 8 ? now : 8)) / 8.f;
    for (Track& track : tracks_) {
        if (!track.hasInstrument()) continue;
        for (int lane = 0; lane < kAutoLanes; ++lane) {
            if (!track.autoGliding[lane]) continue;
            applyAuto(track, lane, track.autoFrom[lane] + (track.autoTo[lane] - track.autoFrom[lane]) * part);
            if (part >= 1.f) track.autoGliding[lane] = false;
        }
    }
    for (int lane = 0; lane < kSceneLanes; ++lane) {
        if (!sceneGliding_[lane]) continue;
        applySceneAuto(lane, sceneFrom_[lane] + (sceneTo_[lane] - sceneFrom_[lane]) * part);
        if (part >= 1.f) sceneGliding_[lane] = false;
    }
}

// Stopped: every setting that automation had moved goes back to its knob.
void Engine::settleAutomation() {
    for (Track& track : tracks_)
        for (int lane = 0; lane < kAutoLanes; ++lane) {
            track.autoGliding[lane] = false;
            if (track.autoBase[lane] >= 0.f && track.autoNow[lane] != track.autoBase[lane] && !track.autoWaits(lane)) applyAuto(track, lane, track.autoBase[lane]);
        }
    for (int lane = 0; lane < kSceneLanes; ++lane) {
        sceneGliding_[lane] = false;
        if (sceneBase_[lane] >= 0.f && sceneNow_[lane] != sceneBase_[lane] && !sceneWaits(lane)) applySceneAuto(lane, sceneBase_[lane]);
    }
}

// One track's part of the chunk: its instrument, its effects, its level and its mute, into the
// track's own buffers. It touches nothing but that track, so several can run at once.
// FROZEN: the track's file at the song position. Chunks end at step lines, so the position
// (scene, pass, bar, step, into the step) holds for the whole chunk: the bar's table offset,
// plus the steps and samples into it. Loops and plays-from re-anchor through the table by
// themselves; a change of tempo or shape unfreezes (the session's poll), so file time and
// song time never drift.
void Engine::renderFrozen(Track& track, float* left, float* right, int frames) {
    FrozenTake* froze = track.frozen_;
    const int pass = loopScene_ ? loopPass_ : repeat_;
    long base = -1;
    if (scene_ >= 0 && scene_ < kMaxScenes && pass >= 0 && pass < kMaxRepeats && bar_ >= 0 && bar_ < kMaxBars) {
        const std::size_t at = frozenAt(scene_, pass, bar_);
        if (at < froze->table.size()) base = froze->table[at];
    }
    if (base < 0) { // no table for here (a scene the run never played): silence, never a crash
        for (int i = 0; i < frames; ++i) left[i] = right[i] = 0.f;
        return;
    }
    const double sps = samplesPerStep_;
    // Into the step at the chunk's first sample. untilStep_ is read here AFTER the chunk was taken
    // off it (the clock moves before renderChunk), so the chunk's own length goes back on: without
    // it the file would play a chunk late (as a MOD's position would, modPosition's warning).
    const double elapsed = sps - untilStep_ - frames > 0.0 ? sps - untilStep_ - frames : 0.0;
    // The step sounding (nextStep_ is already the next to fire; stepsFired_ counts from Play, and
    // barBeganStep_ is its count where this bar began).
    const double step = static_cast<double>(stepsFired_ - 1 - barBeganStep_);
    const double at = static_cast<double>(base) + step * sps + elapsed;
    const float* L = froze->audio.data.data();
    const float* R = froze->audio.stereo() ? froze->audio.right.data() : nullptr;
    const double len = static_cast<double>(froze->audio.data.size());
    for (int i = 0; i < frames; ++i) {
        const double p = at + i;
        if (p >= len || p < 0.0) {
            left[i] = right[i] = 0.f; // past what was rendered: silence, never a crash
            continue;
        }
        const long a = static_cast<long>(p);
        const float f = static_cast<float>(p - a);
        const float next = a + 1 < len ? L[a + 1] : L[a]; // the file's last frame has no neighbour after it
        left[i] = L[a] + f * (next - L[a]);
        right[i] = R ? R[a] + f * ((a + 1 < len ? R[a + 1] : R[a]) - R[a]) : left[i];
    }
}

// May a track whose instrument gave exact zeros this chunk be skipped (speed plan #13)? Only if
// nothing but its sound could come of working it out: no hit thrown to a bus, not fading out as it
// goes, not the track the scope or CATCH listens to (they write what it gives, sign and all), its mute
// arrived, its level and pan still (a MOD on LEVEL or PAN moves them, and then it is run), and every
// slot empty or asleep with no swap fading and no drum hit for a DUCK to be told. A frozen track's
// live slots are not run at all.
bool Engine::quietChunk(const Track& track, int t, int thrown, bool froze) const {
    if (thrown || track.going || t == chunkScope_ || t == chunkCatch_) return false;
    if (track.gate != (track.heard ? 1.f : 0.f) || track.levelNow != track.level || track.panLNow != track.panL || track.panRNow != track.panR) return false;
    if (froze) return true;
    for (int slot = 0; slot < kTrackSlots; ++slot) {
        const Effect* effect = track.effects[slot].get();
        if (track.fades[slot].left > 0) return false;
        if (chunkHits_ && (effect || track.fades[slot].leaving)) return false;
        if (effect && !effect->asleep()) return false;
    }
    return true;
}

void Engine::renderTrack(int t) {
    Track& track = tracks_[t];
    const int frames = chunkFrames_;
    float* left = trackL_[t];
    float* right = trackR_[t];
    int thrown = 0; // THROW: which buses a drum hit was written out for, this chunk
    // FROZEN: its file at the song position, with its effects and sends in it already (stopped:
    // live, for auditions). Past the effects, like the effected song: only level, pan and mutes
    // stay live on it.
    const bool froze = track.frozen_ != nullptr && playing_;
    if (froze) {
        renderFrozen(track, left, right, frames);
    } else if (track.synth) {
        track.synth->render(left, right, frames);
        // CLOUD's grains, for the picture (grainPlaces): kept as of the end of each chunk.
        float places[kGrainsShown];
        const int shown = track.synth->grainPlaces(places, kGrainsShown);
        for (int i = 0; i < shown; ++i) track.grainAt[i].store(places[i], std::memory_order_relaxed);
        track.grainCount.store(shown, std::memory_order_relaxed);
    } else thrown = track.drums.render(left, right, frames, thrown_[t][0], thrown_[t][1]);
    thrownMask_[t] = thrown;
    skipped_[t] = false;
    if (gSkipSilentTracks && quietChunk(track, t, thrown, froze) && exactZeros(left, right, frames)) {
        // A SILENT TRACK COSTS NOTHING (speed plan #13): its slots would give back the zeros and change
        // nothing but what restFor changes, its level loop would make zeros of zeros and move nothing, and
        // its peak would stay where it is. So none of it is run, and renderChunk adds nothing of it to the
        // mix (adding a zero changes no sum: the mix starts at +0, so it is never -0).
        for (int slot = 0; slot < kTrackSlots; ++slot) {
            if (froze) {
                showMeters(track.meters[slot], nullptr);
                continue;
            }
            if (track.effects[slot]) track.effects[slot]->restFor(frames);
            showMeters(track.meters[slot], track.effects[slot].get());
            track.kinds[slot].store(track.effects[slot] ? track.effects[slot]->madeAs : 0, std::memory_order_relaxed);
        }
        skipped_[t] = true;
        ++skippedChunks_[t];
        return;
    }
    for (int slot = 0; slot < kTrackSlots; ++slot) {
        if (froze) { // its effects are in its file: the live ones rest, their meters dark
            showMeters(track.meters[slot], nullptr);
            continue;
        }
        runSlot(track.effects[slot], track.fades[slot], left, right, frames, false, chunkHits_);
        showMeters(track.meters[slot], track.effects[slot].get());
        track.kinds[slot].store(track.effects[slot] ? track.effects[slot]->madeAs : 0, std::memory_order_relaxed);
    }
    if (t == chunkScope_) {
        unsigned written = scopeWritten_.load(std::memory_order_relaxed);
        for (int i = 0; i < frames; ++i) {
            scope_[written++ % kScopeSize].store(0.5f * (left[i] + right[i]) * track.level, std::memory_order_relaxed);
        }
        scopeWritten_.store(written, std::memory_order_relaxed);
    }
    if (t == chunkCatch_) { // CATCH of this track alone: as the scope hears it (after its effects and level)
        for (int i = 0; i < frames; ++i) {
            const std::uint64_t at = (chunkAt_ + static_cast<std::uint64_t>(i)) % kCatchFrames;
            trackCaught_[at].store(left[i] * track.level, std::memory_order_relaxed); // STEREO: each side to its own ring
            trackCaughtR_[at].store(right[i] * track.level, std::memory_order_relaxed);
        }
        chunkTapped_ = true;
    }
    float peak = chunkPeaks_[t];
    const float gateTo = track.heard ? 1.f : 0.f, gateStep = 1.f / (0.005f * sampleRate_);
    const float glide = 1.f / (kSendGlideSeconds * sampleRate_);
    // The mixer's level and pan: at rest and in the middle, the loop below is the one there always was.
    const bool mixed = track.levelNow != track.level || track.panL != 1.f || track.panR != 1.f || track.panLNow != 1.f || track.panRNow != 1.f;
    if (thrown) {
        // A thrown hit goes to the bus at the track's level, and not at all from a muted track:
        // the same level and the same gate as the loop below gives the track, sample for sample.
        // (A loop of its own, so that a track that throws nothing runs the one below as it was.)
        // Not its pan: a thrown hit is one sound for both sides of the bus.
        float gate = track.gate, level = track.levelNow;
        for (int i = 0; i < frames; ++i) {
            if (gate != gateTo) {
                gate += gate < gateTo ? gateStep : -gateStep;
                if ((gate > gateTo) == track.heard) gate = gateTo;
            }
            glideToward(level, track.level, glide);
            if (thrown & 1) thrown_[t][0][i] *= level * gate;
            if (thrown & 2) thrown_[t][1][i] *= level * gate;
        }
    }
    if (track.going) {
        // Taken away while it sounded: down to nothing, its effects' tails and its thrown hits
        // with it, and then it is taken away (renderChunk). A loop of its own, so a track that is
        // staying runs the one below as it was.
        const float down = 1.f / (kGoneFadeSeconds * sampleRate_);
        float g = track.goingGain;
        for (int i = 0; i < frames; ++i) {
            g = g > down ? g - down : 0.f;
            left[i] *= g;
            right[i] *= g;
            if (thrown & 1) thrown_[t][0][i] *= g;
            if (thrown & 2) thrown_[t][1][i] *= g;
        }
        track.goingGain = g;
    }
    if (mixed) {
        float level = track.levelNow, panL = track.panLNow, panR = track.panRNow;
        for (int i = 0; i < frames; ++i) {
            if (track.gate != gateTo) {
                track.gate += track.gate < gateTo ? gateStep : -gateStep;
                if ((track.gate > gateTo) == track.heard) track.gate = gateTo;
            }
            glideToward(level, track.level, glide);
            glideToward(panL, track.panL, glide);
            glideToward(panR, track.panR, glide);
            left[i] *= level * track.gate * panL;
            right[i] *= level * track.gate * panR;
            const float a = std::fabs(left[i]) > std::fabs(right[i]) ? std::fabs(left[i]) : std::fabs(right[i]);
            if (a > peak) peak = a;
        }
        track.levelNow = level;
        track.panLNow = panL;
        track.panRNow = panR;
        chunkPeaks_[t] = peak;
        return;
    }
    for (int i = 0; i < frames; ++i) {
        if (track.gate != gateTo) {
            track.gate += track.gate < gateTo ? gateStep : -gateStep;
            if ((track.gate > gateTo) == track.heard) track.gate = gateTo; // arrived (or stepped past)
        }
        left[i] *= track.level * track.gate;
        right[i] *= track.level * track.gate;
        const float a = std::fabs(left[i]) > std::fabs(right[i]) ? std::fabs(left[i]) : std::fabs(right[i]);
        if (a > peak) peak = a;
    }
    chunkPeaks_[t] = peak;
}

int Engine::shareOutTracks() {
    for (int took = 0;; ++took) {
        const std::uint32_t claim = claims_.fetch_add(1, std::memory_order_acq_rel);
        const int i = static_cast<int>(claim & 0xffffu);
        if (i >= static_cast<int>(claim >> 16)) return took; // past this chunk's list, or shut
        const int t = taken_[i];
        if (heaviestFirst_) { // (timed only when it is asked for: two clock reads a track a chunk)
            const auto t0 = std::chrono::steady_clock::now();
            renderTrack(t);
            tookNs_[t] = static_cast<long>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
        } else {
            renderTrack(t);
        }
        finished_.fetch_add(1, std::memory_order_release);
    }
}

// A moment's rest in a loop that waits on another core: tells the processor so (less power, and the other thread of
// a shared core runs). Nothing where there is no such instruction.
static inline void restAMoment() {
#if defined(__x86_64__) || defined(__i386__)
    __builtin_ia32_pause();
#elif defined(__aarch64__) || defined(__arm__)
    asm volatile("yield");
#endif
}

// How long an awake helper looks for the next chunk's list with none coming before it sleeps (THE HAND-OFF). Between
// two chunks of a block the audio thread mixes, runs the buses and the master and starts the next: tens of
// microseconds on the desk, under a millisecond on the handheld. Past this the block has stalled, and the helper
// gives its core back; renderChunk wakes it for the next list.
constexpr auto kSpinMost = std::chrono::milliseconds(1);

void Engine::workerLoop(void (*atStart)()) {
    if (atStart) atStart();
    std::uint64_t seen = 0;
    bool flushing = flush_.load(std::memory_order_relaxed);
    flushDenormals(flushing);
    for (;;) {
        {
            std::unique_lock<std::mutex> lock(wakeMutex_);
            if (wakeGen_ == seen && !quitWorkers_.load()) {
                asleep_.fetch_add(1, std::memory_order_relaxed);
                wake_.wait(lock, [this, seen] { return wakeGen_ != seen || quitWorkers_.load(); });
            }
            if (quitWorkers_.load()) return;
            seen = wakeGen_;
        }
        // Awake for the block: every list that opens is taken from at once, with no wake; asleep again when the block
        // ends (inBlock_), or when nothing has come for kSpinMost.
        auto since = std::chrono::steady_clock::now();
        for (unsigned spins = 1;; ++spins) {
            const std::uint32_t claim = claims_.load(std::memory_order_acquire);
            if ((claim & 0xffffu) < (claim >> 16)) { // open, with a place left
                // Flush-to-zero as the engine is set now, each list (this thread only renders; awake across blocks, it
                // would otherwise keep a setting from before it was changed: effects_test holds "from the next chunk").
                const bool flush = flush_.load(std::memory_order_relaxed);
                if (flush != flushing) flushDenormals(flushing = flush);
                helperTracks_.fetch_add(static_cast<std::uint64_t>(shareOutTracks()), std::memory_order_relaxed);
                since = std::chrono::steady_clock::now();
                spins = 0;
                continue;
            }
            if (!inBlock_.load(std::memory_order_acquire) || quitWorkers_.load(std::memory_order_relaxed)) break;
            restAMoment();
            if (spins % 256 == 0) {
                if (std::chrono::steady_clock::now() - since > kSpinMost) break;
                std::this_thread::yield(); // (a helper that shares its core: the other thread gets it now and then)
            }
        }
    }
}

// Every sleeping helper woken: a system call, so once a block (render()), not once a chunk.
void Engine::wakeHelpers() {
    {
        std::lock_guard<std::mutex> lock(wakeMutex_);
        ++wakeGen_;
        asleep_.store(0, std::memory_order_relaxed);
    }
    wake_.notify_all();
    ++wakes_;
}

// A take's own start for the chance dice, and its number for every per-note roll (takeSeed). TAKE 0 is the
// start the dice have always had.
void Engine::setTake(std::uint32_t take) {
    take_ = take;
    dice_ = takeSeed(kDiceStart, take);
    for (Track& track : tracks_)
        for (auto& effect : track.effects)
            if (effect) effect->setTake(take_);
    for (auto& effect : masterEffects_)
        if (effect) effect->setTake(take_);
    for (auto& effect : busEffects_)
        if (effect) effect->setTake(take_);
}

void Engine::useWorkers(int count, void (*atStart)()) {
    // Stop the ones there are. The flag is set with the lock held: a helper
    // checks it with the lock held and then goes to sleep, and a flag set in
    // between (with no lock) is a wake-up it never hears. It then sleeps for
    // good, and join() below waits for it for good. (That happened: about one
    // run in a few hundred of the test below, and it would have been a quit
    // that hangs on the handheld.)
    {
        std::lock_guard<std::mutex> lock(wakeMutex_);
        quitWorkers_.store(true);
    }
    wake_.notify_all();
    for (std::thread& worker : workers_) worker.join();
    workers_.clear();
    quitWorkers_.store(false);
    {
        std::lock_guard<std::mutex> lock(wakeMutex_);
        asleep_.store(0, std::memory_order_relaxed);
    }
    count = count < 0 ? 0 : (count > kNumTracks - 1 ? kNumTracks - 1 : count);
    for (int i = 0; i < count; ++i) workers_.emplace_back([this, atStart] { workerLoop(atStart); });
}

// What each track sends, into the two buses. On the audio thread, after the
// helpers are done, in track order: so the sum is the same however the tracks
// were shared out. A track that sends nothing is not looked at, and a bus
// nothing was sent to is left untouched (`fed` false).
void Engine::feedBuses(const int* active, int count, int frames, float busL[][kMaxBlock], float busR[][kMaxBlock], bool* fed) {
    const float glide = 1.f / (kSendGlideSeconds * sampleRate_);
    for (int bus = 0; bus < kBuses; ++bus) {
        fed[bus] = false;
        for (int i = 0; i < count; ++i) {
            Track& track = tracks_[active[i]];
            if (track.frozen_ != nullptr) continue; // FROZEN: its sends are in the file already
            const float to = track.send[bus];
            // THROW: a drum hit written out for this bus, or a note holding the send open.
            const float* hit = (thrownMask_[active[i]] >> bus) & 1 ? thrown_[active[i]][bus] : nullptr;
            const bool held = track.throwLeft[bus] > 0.0 || track.throwNow[bus] != 0.f;
            if (to == 0.f && track.sendNow[bus] == 0.f && !hit && !held) continue;
            if (skipped_[active[i]] && track.sendNow[bus] == to && !hit && !held) continue; // silent, its send still: zeros change no bus
            if (!fed[bus]) {
                for (int f = 0; f < frames; ++f) busL[bus][f] = busR[bus][f] = 0.f;
                fed[bus] = true;
            }
            const float* left = trackL_[active[i]];
            const float* right = trackR_[active[i]];
            float now = track.sendNow[bus];
            if (hit || held) {
                // With a THROW. "In full" is a send of 1: what the knob already sends is topped
                // up to that, never added to. So a thrown note gets now + open * (1 - now) of
                // the track, and a thrown hit, which is in the track's own sound as well, the
                // (1 - now) the knob leaves.
                float open = track.throwNow[bus];
                double holdLeft = track.throwLeft[bus];
                for (int f = 0; f < frames; ++f) {
                    if (now != to) {
                        now += now < to ? glide : -glide;
                        if ((now > to) == (track.sendNow[bus] < to)) now = to; // arrived (or stepped past)
                    }
                    const float openTo = holdLeft > 0.0 ? 1.f : 0.f;
                    if (holdLeft > 0.0) holdLeft -= 1.0;
                    if (open != openTo) {
                        open += open < openTo ? glide : -glide;
                        if (open > 1.f) open = 1.f;
                        if (open < 0.f) open = 0.f;
                    }
                    const float amount = now + open * (1.f - now);
                    busL[bus][f] += left[f] * amount;
                    busR[bus][f] += right[f] * amount;
                    if (hit) {
                        const float more = hit[f] * (1.f - now);
                        busL[bus][f] += more;
                        busR[bus][f] += more;
                    }
                }
                track.throwNow[bus] = open;
                track.throwLeft[bus] = holdLeft > 0.0 ? holdLeft : 0.0;
                track.sendNow[bus] = now;
                continue;
            }
            for (int f = 0; f < frames; ++f) {
                if (now != to) {
                    now += now < to ? glide : -glide;
                    if ((now > to) == (track.sendNow[bus] < to)) now = to; // arrived (or stepped past)
                }
                busL[bus][f] += left[f] * now;
                busR[bus][f] += right[f] * now;
            }
            track.sendNow[bus] = now;
        }
        if (!fed[bus]) continue;
        // What is not sound (not a number, infinite, absurdly loud) is not sent on: one
        // such sample would stay in a delay or a reverb for good, and in the mix with it.
        for (int f = 0; f < frames; ++f) {
            if (!(std::fabs(busL[bus][f]) <= kBusLoudest)) busL[bus][f] = 0.f;
            if (!(std::fabs(busR[bus][f]) <= kBusLoudest)) busR[bus][f] = 0.f;
        }
        // Sent, but was any of it sound? A silent track with its send up wakes nothing.
        bool any = false;
        for (int f = 0; f < frames && !any; ++f) any = busL[bus][f] != 0.f || busR[bus][f] != 0.f;
        fed[bus] = any;
    }
}

// Each bus through its effect and into the mix. A bus at rest is skipped
// whole: nothing is added, not even zeros, so a song that sends nothing comes
// out as it did before there were buses, to the last bit.
void Engine::runBuses(int frames, float busL[][kMaxBlock], float busR[][kMaxBlock], const bool* fed, float* mixL, float* mixR) {
    const int rest = static_cast<int>(kBusRestSeconds * sampleRate_);
    const float glide = 1.f / (kSendGlideSeconds * sampleRate_);
    for (int bus = 0; bus < kBuses; ++bus) {
        bool awake = busAwake_[bus].load(std::memory_order_relaxed);
        if (!awake) busLevelNow_[bus] = busLevel_[bus]; // nothing is sounding: LEVEL is simply where it is set
        if (fed[bus]) {
            awake = true;
            busQuietFrames_[bus] = 0;
        }
        busKinds_[bus].store(busEffects_[bus] ? busEffects_[bus]->madeAs : 0, std::memory_order_relaxed); // (at rest too)
        const bool fading = busFades_[bus].left > 0;
        if (!busEffects_[bus] && !fading) awake = false; // it holds no effect: it gives nothing back, and is not run
        if (!awake) {
            busAwake_[bus].store(false, std::memory_order_relaxed);
            continue;
        }
        if (!fed[bus])
            for (int f = 0; f < frames; ++f) busL[bus][f] = busR[bus][f] = 0.f;
        const int held = busFades_[bus].left; // frames of this chunk still inside a swap's fade: LEVEL waits for them
        runSlot(busEffects_[bus], busFades_[bus], busL[bus], busR[bus], frames, true);
        // The rest rule listens HERE, to what the effect gives, before the bus's
        // LEVEL: a bus turned right down still has its echoes, and they must be
        // there when it is turned up again.
        bool quiet = true; // (written so that "not a number" is not quiet: a broken effect is not hidden by resting it)
        for (int f = 0; f < frames; ++f) quiet = quiet && std::fabs(busL[bus][f]) < kBusQuiet && std::fabs(busR[bus][f]) < kBusQuiet;
        const float to = busLevel_[bus];
        float now = busLevelNow_[bus];
        if (now == to && to == 1.f) {
            for (int f = 0; f < frames; ++f) {
                mixL[f] += busL[bus][f];
                mixR[f] += busR[bus][f];
            }
        } else {
            for (int f = 0; f < frames; ++f) {
                if (now != to && f >= held) {
                    now += now < to ? glide : -glide;
                    if ((now > to) == (busLevelNow_[bus] < to)) now = to; // arrived (or stepped past)
                }
                mixL[f] += busL[bus][f] * now;
                mixR[f] += busR[bus][f] * now;
            }
            busLevelNow_[bus] = now;
        }
        if (!fed[bus] && !fading) {
            // Sent nothing: has its tail gone?
            busQuietFrames_[bus] = quiet ? busQuietFrames_[bus] + frames : 0;
            if (busQuietFrames_[bus] >= rest) {
                awake = false;
                busQuietFrames_[bus] = 0;
                if (busEffects_[bus]) busEffects_[bus]->reset(); // what is left in it is under kBusQuiet: gone, so it wakes clean
            }
        }
        busAwake_[bus].store(awake, std::memory_order_relaxed);
    }
}

// The master's level and pan, before its slots. At its usual (1, the middle) and still, it is not run.
void Engine::runMaster(float* mixL, float* mixR, int frames) {
    if (masterLevel_ == 1.f && masterLevelNow_ == 1.f && masterPanL_ == 1.f && masterPanR_ == 1.f && masterPanLNow_ == 1.f && masterPanRNow_ == 1.f) return;
    const float glide = 1.f / (kSendGlideSeconds * sampleRate_);
    for (int f = 0; f < frames; ++f) {
        glideToward(masterLevelNow_, masterLevel_, glide);
        glideToward(masterPanLNow_, masterPanL_, glide);
        glideToward(masterPanRNow_, masterPanR_, glide);
        mixL[f] *= masterLevelNow_ * masterPanLNow_;
        mixR[f] *= masterLevelNow_ * masterPanRNow_;
    }
}

// The METRONOME's click (and the COUNT IN's), added to both sides from where it has got to.
void Engine::addClick(float* interleaved, int frames) {
    if (clickAt_ < 0) return; // (nothing sounding: the output as it always was)
    for (int i = 0; i < frames && clickAt_ < clickLength_; ++i, ++clickAt_) {
        const float v = clickWave_[clickWhich_][clickAt_];
        interleaved[2 * i] += v;
        interleaved[2 * i + 1] += v;
    }
    if (clickAt_ >= clickLength_) clickAt_ = -1;
}

void Engine::renderChunk(float* interleaved, int frames, float* peaks) {
    if (playing_) glideAutomation(frames);
    float mixL[kMaxBlock] = {};
    float mixR[kMaxBlock] = {};
    // Which tracks there are to work out, and what the workers need for this chunk.
    int count = 0;
    for (int t = 0; t < kNumTracks; ++t)
        if (tracks_[t].hasInstrument()) active_[count++] = t; // an empty track costs nothing
        else
            for (auto& m : tracks_[t].meters) showMeters(m, nullptr); // and its effects, not run, show nothing
    chunkFrames_ = frames;
    chunkPeaks_ = peaks;
    // DUCK's key: what was hit on the first drum track, on this chunk's first
    // sample. Taken here, on the audio thread, before any track is worked on;
    // the hits themselves were all made before this chunk began (render()).
    chunkHits_ = 0;
    for (int t = kNumTracks - 1; t >= 0; --t) {
        if (tracks_[t].hasDrums) chunkHits_ = tracks_[t].hitsNow;
        tracks_[t].hitsNow = 0;
    }
    chunkScope_ = scopeTrack_.load(std::memory_order_relaxed);
    // CATCH of one track: the ring follows the track the app names (from this chunk, if it is another).
    chunkAt_ = caughtCount_.load(std::memory_order_relaxed);
    int follow = catchTrack_.load(std::memory_order_relaxed);
    if (follow < 0 || follow >= kNumTracks) follow = -1;
    if (follow != chunkCatch_) {
        following_.store(-1, std::memory_order_relaxed);
        followFrom_.store(chunkAt_, std::memory_order_relaxed);
        following_.store(follow, std::memory_order_release);
        chunkCatch_ = follow;
    }
    chunkTapped_ = false;
    if (workers_.empty() || count < 2) {
        for (int i = 0; i < count; ++i) renderTrack(active_[i]);
    } else {
        // Shared out. Everything above is set before the list is opened (claims_), so a
        // helper arriving late for the chunk before finds nothing, or this chunk whole.
        // Taken in track order, or heaviest first (by last chunk's times; equal ones in track order).
        for (int i = 0; i < count; ++i) {
            int at = i;
            if (heaviestFirst_)
                while (at > 0 && tookNs_[taken_[at - 1]] < tookNs_[active_[i]]) taken_[at] = taken_[at - 1], --at;
            taken_[at] = active_[i];
        }
        finished_.store(0, std::memory_order_relaxed);
        claims_.store(static_cast<std::uint32_t>(count) << 16, std::memory_order_release); // open: place 0 of `count`
        // The helpers are awake already (render() woke them for the block) and come for it by themselves. One that
        // went to sleep meanwhile (a track came mid-block, or it waited past kSpinMost) is woken here.
        if (!inBlock_.load(std::memory_order_relaxed)) inBlock_.store(true, std::memory_order_release);
        if (asleep_.load(std::memory_order_relaxed) > 0) wakeHelpers();
        shareOutTracks(); // the audio thread does its share
        while (finished_.load(std::memory_order_acquire) < count) std::this_thread::yield();
        claims_.store(0, std::memory_order_release); // the list is shut again
    }
    // Mixed in track order, always, so the sum is the same however the work was shared.
    for (int i = 0; i < count; ++i) {
        const int t = active_[i];
        if (skipped_[t]) continue; // a silent track skipped: its zeros would change no sum
        for (int f = 0; f < frames; ++f) {
            mixL[f] += trackL_[t][f];
            mixR[f] += trackR_[t][f];
        }
    }

    // The sends: what each track gives the two buses, their effects, and back into the mix
    // before the master's slots.
    float busL[kBuses][kMaxBlock], busR[kBuses][kMaxBlock];
    bool fed[kBuses];
    feedBuses(active_, count, frames, busL, busR, fed);
    runBuses(frames, busL, busR, fed, mixL, mixR);

    // What reaches the master's slots is sound or silence, as what is sent to a bus: one sample that
    // was not a number, from any track, stayed in an old DELAY or REVERB there for good, and the song
    // was silent until the effect was changed (review 2026-11-23).
    for (int f = 0; f < frames; ++f) {
        if (!(std::fabs(mixL[f]) <= kBusLoudest)) mixL[f] = 0.f;
        if (!(std::fabs(mixR[f]) <= kBusLoudest)) mixR[f] = 0.f;
    }
    // The master's LEVEL and pan go BEFORE its slots (2026-12-02): after them, LEVEL up to x4 pushed a LIMITER's
    // held peaks back over its CEILING, into the soft ceiling's tanh. A LIMITER there now has the last word.
    runMaster(mixL, mixR, frames);
    bool topped = false; // what leaves the slots is never over 1.0 (topsOut): no soft ceiling after it
    for (int slot = 0; slot < kMasterSlots; ++slot) {
        const Effect* in = masterEffects_[slot].get();
        const Effect* leaving = masterFades_[slot].left > 0 ? masterFades_[slot].leaving.get() : nullptr;
        const bool inTops = in ? in->topsOut() : topped; // (an empty slot passes on what came in)
        topped = masterFades_[slot].left > 0 ? inTops && (leaving ? leaving->topsOut() : topped) : inTops;
        runSlot(masterEffects_[slot], masterFades_[slot], mixL, mixR, frames, false, chunkHits_);
        showMeters(masterMeters_[slot], masterEffects_[slot].get());
        masterKinds_[slot].store(masterEffects_[slot] ? masterEffects_[slot]->madeAs : 0, std::memory_order_relaxed);
    }
    masterTopped_ = topped;
    // Effects whose fade out has ended go to the trash. Here, not in
    // renderTrack: the helpers are done, and the trash takes from this thread alone.
    for (int i = 0; i < count; ++i)
        for (SlotFade& fade : tracks_[active_[i]].fades) binLeaving(fade);
    for (SlotFade& fade : masterFades_) binLeaving(fade);
    for (SlotFade& fade : busFades_) binLeaving(fade);
    // Tracks taken away whose fade has ended: taken away now (here: the helpers are done, and the
    // trash takes from this thread alone).
    if (going_ > 0)
        for (int t = 0; t < kNumTracks; ++t)
            if (tracks_[t].going && tracks_[t].goingGain <= 0.f) {
                takeAway(t);
                --going_;
            }
    binHeld(); // what found the trash full, handed on now the app may have emptied it

    // Remember what goes out, for Catch.
    // The volume: after everything, Catch included. It glides to a new
    // setting over a few milliseconds.
    const auto turnDown = [&] {
        if (volume_ == 1.f && volumeNow_ == 1.f) return;
        for (int i = 0; i < frames; ++i) {
            volumeNow_ += (volume_ - volumeNow_) * 0.005f;
            if (std::fabs(volume_ - volumeNow_) < 1e-5f) volumeNow_ = volume_;
            interleaved[2 * i] *= volumeNow_;
            interleaved[2 * i + 1] *= volumeNow_;
        }
    };
    const auto remember = [&] {
        std::uint64_t at = caughtCount_.load(std::memory_order_relaxed);
        for (int i = 0; i < frames; ++i, ++at) {
            caught_[at % kCatchFrames].store(interleaved[2 * i], std::memory_order_relaxed); // STEREO: each side to its own ring
            caughtR_[at % kCatchFrames].store(interleaved[2 * i + 1], std::memory_order_relaxed);
        }
        if (chunkCatch_ >= 0 && !chunkTapped_) // the track followed was not worked out (none there): silence
            for (int i = 0; i < frames; ++i) {
                trackCaught_[(chunkAt_ + static_cast<std::uint64_t>(i)) % kCatchFrames].store(0.f, std::memory_order_relaxed);
                trackCaughtR_[(chunkAt_ + static_cast<std::uint64_t>(i)) % kCatchFrames].store(0.f, std::memory_order_relaxed);
            }
        caughtCount_.store(at, std::memory_order_relaxed);
        barFramesNow_.store(static_cast<int>(samplesPerStep_ * barMeterOf(scene_, bar_)), std::memory_order_relaxed);
    };
    if (gate_ == Gate::Open) {
        for (int i = 0; i < frames; ++i) {
            interleaved[2 * i] = ceilingOn_ ? (masterTopped_ ? hardTop(mixL[i]) : ceiling(mixL[i])) : mixL[i];
            interleaved[2 * i + 1] = ceilingOn_ ? (masterTopped_ ? hardTop(mixR[i]) : ceiling(mixR[i])) : mixR[i];
        }
        remember();
        addClick(interleaved, frames); // after Catch, before the volume
        turnDown();
        return;
    }
    // The panic gate: shut in 5 ms, so even a wall of noise does not click;
    // open again in 30 ms, once what was sounding has died away (or after
    // three seconds whatever is left).
    const float closeStep = 1.f / (0.005f * sampleRate_), openStep = 1.f / (0.03f * sampleRate_);
    for (int i = 0; i < frames; ++i) {
        if (gate_ == Gate::Closing) {
            gateGain_ -= closeStep;
            if (gateGain_ <= 0.f) {
                gateGain_ = 0.f;
                gate_ = Gate::Shut;
                cutEverything_ = true;
                shutFrames_ = quietFrames_ = 0;
            }
        } else if (gate_ == Gate::Shut) {
            const float loud = std::fabs(mixL[i]) > std::fabs(mixR[i]) ? std::fabs(mixL[i]) : std::fabs(mixR[i]);
            quietFrames_ = loud < 1e-3f ? quietFrames_ + 1 : 0;
            ++shutFrames_;
            const bool died = static_cast<float>(quietFrames_) >= 0.1f * sampleRate_ || static_cast<float>(shutFrames_) >= 3.f * sampleRate_;
            if (!panicHeld_ && !cutEverything_ && died) gate_ = Gate::Opening;
        } else if (gate_ == Gate::Opening) {
            gateGain_ += openStep;
            if (gateGain_ >= 1.f) {
                gateGain_ = 1.f;
                gate_ = Gate::Open;
                silenced_.store(false, std::memory_order_relaxed);
            }
        }
        interleaved[2 * i] = (ceilingOn_ ? (masterTopped_ ? hardTop(mixL[i]) : ceiling(mixL[i])) : mixL[i]) * gateGain_;
        interleaved[2 * i + 1] = (ceilingOn_ ? (masterTopped_ ? hardTop(mixR[i]) : ceiling(mixR[i])) : mixR[i]) * gateGain_;
    }
    remember();
    addClick(interleaved, frames);
    turnDown();
    if (cutEverything_) {
        // Behind the shut gate: stop what rings by itself.
        cutEverything_ = false;
        for (Track& track : tracks_) {
            track.drums.reset();
            for (auto& effect : track.effects)
                if (effect) effect->reset();
        }
        for (auto& effect : masterEffects_)
            if (effect) effect->reset();
        for (int bus = 0; bus < kBuses; ++bus) {
            if (busEffects_[bus]) busEffects_[bus]->reset();
            busAwake_[bus].store(false, std::memory_order_relaxed);
            busQuietFrames_[bus] = 0;
        }
        // (An effect part way through its 10 ms fade out is left alone: the
        // gate stays shut far longer than that, so it is never heard again.)
    }
}

} // namespace apotheca
