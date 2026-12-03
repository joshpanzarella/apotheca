// The timings' own song (app/bench_run.cpp: `bench`, `apotheca --bench`, the WiFi page's SPEED
// TEST). The figures are read by a person; what is held here is that the song they time is the
// song the docs say it is, and that the real-time rows count what they say. Nothing here times
// anything: a slow machine passes.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <thread>
#if defined(__linux__)
#include <pthread.h>
#include <sched.h>
#endif
#include <string>
#include <vector>

#include "apotheca/engine.hpp"
#include "apotheca/effects.hpp"
#include "apotheca/mod_rule.hpp"
#include "bench_run.hpp"
#include "realtime.hpp"

using namespace apotheca;

static int failures = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);    \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

namespace {

// The song, then `preset` chosen on the two JAX-EP tracks (6 and 7) and `fm6` on the two FM-6
// tracks (8 and 9; -1: left as the song has them), then a second of it. Engines are 1.4 MB each:
// on the heap.
std::vector<float> aSecond(int preset, Engine** kept = nullptr, int fm6 = -1) {
    Engine* engine = new Engine;
    sendBusiestSong(*engine);
    for (int track : {6, 7, 8, 9}) {
        const int which = track < 8 ? preset : fm6;
        if (which < 0) continue;
        Command c;
        c.type = Command::SelectPreset;
        c.track = track;
        c.a = which;
        CHECK(engine->send(c));
    }
    std::vector<float> out(2 * 48000), block(512);
    for (int at = 0; at + 256 <= 48000; at += 256) {
        engine->render(block.data(), 256);
        engine->collectGarbage();
        std::memcpy(&out[2 * static_cast<std::size_t>(at)], block.data(), 512 * sizeof(float));
    }
    CHECK(engine->dropped() == 0);
    if (kept) *kept = engine;
    else delete engine;
    return out;
}

float apart(const std::vector<float>& a, const std::vector<float>& b) {
    float most = 0.f;
    for (std::size_t i = 0; i < a.size(); ++i) most = std::max(most, std::fabs(a[i] - b[i]));
    return most;
}

// The two JAX-EP tracks are on A1, as a new track in the program is (and the two FM-6 on E.PIANO 1):
// choosing A1 on them once
// more changes nothing, to the bit. (The engine makes the synth on its start patch, which is not
// a preset: a song that forgot to choose would be timing a plain saw.) And the song is what the
// comment over it, README and CLAUDE.md say: twelve tracks, three effects each, the buses, the
// master, and it sounds.
void testTheSongIsWhatItSays() {
    Engine* engine = nullptr;
    const std::vector<float> song = aSecond(-1, &engine);
    float peak = 0.f;
    bool sound = true;
    for (float v : song) {
        if (!std::isfinite(v)) sound = false;
        peak = std::max(peak, std::fabs(v));
    }
    CHECK(sound);
    CHECK(peak > 0.05f);
    std::printf("the busiest song: a second of it, peak %.3f\n", peak);

    CHECK(engine->playStep() >= 0); // playing
    CHECK(engine->flushesDenormals()); // as in the program
    for (int t = 0; t < kNumTracks; ++t) {
        CHECK(engine->trackPeak(t) > 0.f); // every one of the twelve sounds
        CHECK(engine->effectKindIn(t, 0) == static_cast<int>(EffectKind::Comp));
        CHECK(engine->effectKindIn(t, 1) == static_cast<int>(t % 2 ? EffectKind::Chorus : EffectKind::Saturate));
        CHECK(engine->effectKindIn(t, 2) == static_cast<int>(t % 2 ? EffectKind::Plate : EffectKind::Hall));
    }
    CHECK(engine->effectKindIn(kMasterTrack, 0) == static_cast<int>(EffectKind::Comp));
    CHECK(engine->effectKindIn(kMasterTrack, 1) == static_cast<int>(EffectKind::Saturate));
    CHECK(engine->effectKindIn(kEchoBus, 0) == static_cast<int>(EffectKind::Tape));
    CHECK(engine->effectKindIn(kSpaceBus, 0) == static_cast<int>(EffectKind::Plate));
    CHECK(engine->busAwake(0) && engine->busAwake(1));
    delete engine;

    const float again = apart(song, aSecond(-1));
    CHECK(again == 0.f); // (the song is the same song twice: or nothing below means anything)
    const float onA1 = apart(song, aSecond(0));
    CHECK(onA1 == 0.f);
    const float onAnother = apart(song, aSecond(5)); // (the check can see: another preset is another sound)
    CHECK(onAnother > 1e-3f);
    std::printf("  A1 chosen again: %.3g apart; another preset: %.3g apart\n", onA1, onAnother);
    // The two FM-6 tracks (where QMOD's were until 2026-11-15) are on E.PIANO 1, the same way.
    CHECK(kBusiestFm6Preset == 10 && std::string(Fm6::presetName(kBusiestFm6Preset)) == "E.PIANO 1");
    const float onEpiano = apart(song, aSecond(-1, nullptr, kBusiestFm6Preset));
    const float fm6Another = apart(song, aSecond(-1, nullptr, 3));
    CHECK(onEpiano == 0.f && fm6Another > 1e-3f);
    std::printf("  E.PIANO 1 chosen again: %.3g apart; another: %.3g apart\n", onEpiano, fm6Another);
}

// The real-time rows: the blocks asked for are the blocks timed, it was playing, and the
// helpers asked for are the helpers it had.
void testTheRowsCountWhatTheySay() {
    const WholeSongTimes alone = timeWholeSong(0, 0.25);
    CHECK(alone.blocks == 46); // a quarter of a second in blocks of 256 at 48 kHz
    CHECK(alone.helpers == 0);
    CHECK(alone.peak > 0.05f);
    CHECK(alone.meanMs > 0.0 && alone.worstMs >= alone.p99Ms && alone.p99Ms >= 0.0);
    CHECK(alone.over >= 0 && alone.over <= alone.blocks);
    const WholeSongTimes helped = timeWholeSong(2, 0.25);
    CHECK(helped.blocks == 46);
    CHECK(helped.helpers == 2);
    CHECK(helped.peak > 0.05f);
    // Four cores: three helpers (the owner's SPEED TEST, 0.573); two cores: one; one: none.
    CHECK(helpersFor(4) == 3 && helpersFor(8) == 3 && helpersFor(2) == 1 && helpersFor(1) == 0);
}


// Pinning (realtime.hpp, 2026-12-02): on four cores the sound alone on the last, the helpers on the
// others in turn; on fewer, nothing pinned. And on Linux the calls do what they say: a thread pinned
// runs on that core alone, one kept off a core may run on every other, one let go on all of them.
static std::vector<int> coresOf() {
    std::vector<int> cores;
#if defined(__linux__)
    cpu_set_t set;
    CPU_ZERO(&set);
    if (pthread_getaffinity_np(pthread_self(), sizeof set, &set) == 0)
        for (int c = 0; c < CPU_SETSIZE; ++c)
            if (CPU_ISSET(c, &set)) cores.push_back(c);
#endif
    return cores;
}
void testPinning() {
    CHECK(audioCoreFor(4) == 3 && audioCoreFor(8) == 7 && audioCoreFor(3) == -1 && audioCoreFor(1) == -1);
    CHECK(helperCoreFor(0, 4) == 0 && helperCoreFor(1, 4) == 1 && helperCoreFor(2, 4) == 2 && helperCoreFor(3, 4) == 0);
    CHECK(helperCoreFor(0, 2) == -1 && helperCoreFor(-1, 4) == -1);
    CHECK(!pinThisThread(-1) && !pinThisThread(100000) && !keepThisThreadOff(-1));
#if defined(__linux__)
    const unsigned online = std::thread::hardware_concurrency();
    std::thread([online] {
        CHECK(pinThisThread(0));
        CHECK(coresOf() == std::vector<int>{0});
        CHECK(unpinThisThread());
        CHECK(static_cast<unsigned>(coresOf().size()) == online);
        if (online >= 2) {
            CHECK(keepThisThreadOff(static_cast<int>(online) - 1));
            const std::vector<int> left = coresOf();
            CHECK(static_cast<unsigned>(left.size()) == online - 1);
            CHECK(std::find(left.begin(), left.end(), static_cast<int>(online) - 1) == left.end());
            std::vector<int> inherited; // a thread started now inherits it
            std::thread([&inherited] { inherited = coresOf(); }).join();
            CHECK(inherited == left);
        }
    }).join();
    // The SPEED TEST's pinned run: every helper reached its own core and the timing thread the audio core
    // (BUILD 1242: pinned first, the helpers started on the audio core behind a thread that never rested).
    if (audioCoreFor(online) >= 0) {
        const WholeSongTimes pinned = timeWholeSongPinned(3, 0.25);
        CHECK(pinned.helpers == 3 && pinned.pinned == 4);
        CHECK(pinned.helpersStartedOnAudioCore == 0);
    }
    std::printf("  pinning: %u cores; the sound on core %d\n", online, audioCoreFor(online));
#endif
}

// The 24 MODs the timing rows run on the busiest song (batch 9): two on every track, every kind of
// target a MOD takes, the DEPTH lanes written. Each runs; LEVEL and PAN move; the DEPTH lanes take
// their written values; and the rows count the chunks the tick cuts.
void testTheModsAreWhatTheySay() {
    std::unique_ptr<Engine> engine(new Engine);
    sendBusiestSong(*engine);
    sendBusiestMods(*engine, 24);
    std::vector<float> block(512);
    bool levelMoved[kNumTracks] = {}, panMoved[kNumTracks] = {}, deeper[kNumTracks] = {}, shallower[kNumTracks] = {};
    for (int at = 0; at + 256 <= 2 * 48000; at += 256) {
        engine->render(block.data(), 256);
        engine->collectGarbage();
        for (int t = 0; t < kNumTracks; ++t) {
            float l = 0.f, r = 0.f;
            engine->panGiven(t, l, r);
            levelMoved[t] = levelMoved[t] || engine->levelGiven(t) != kUsualTrackLevel;
            panMoved[t] = panMoved[t] || l != 1.f || r != 1.f;
            const float depth = engine->laneCentre(t, modDepthLane(0));
            deeper[t] = deeper[t] || depth == modDepthToLane(0.6f);
            shallower[t] = shallower[t] || depth == modDepthToLane(-0.3f);
        }
    }
    CHECK(engine->dropped() == 0);
    int running = 0;
    for (int t = 0; t < kNumTracks; ++t) {
        for (int m = 0; m < kModsPerTrack; ++m) running += !std::isnan(engine->modNow(t, m));
        CHECK(levelMoved[t] == (t == 4 || t == 10));
        CHECK(panMoved[t] == (t == 5 || t == 11));
        CHECK(deeper[t] && shallower[t]);
    }
    CHECK(running == 24);
    // The rows: the 24 MODs cut more chunks than the song alone.
    const WholeSongTimes plain = timeWholeSong(0, 0.25), modded = timeWholeSong(0, 0.25, 24), one = timeWholeSong(0, 0.25, 1);
    CHECK(modded.blocks == 46 && modded.peak > 0.05f && one.blocks == 46);
    CHECK(modded.chunksPerSecond > plain.chunksPerSecond && one.chunksPerSecond > plain.chunksPerSecond);
    std::printf("the busiest song's chunks a second: %.0f plain, %.0f with 1 MOD, %.0f with 24\n", plain.chunksPerSecond, one.chunksPerSecond, modded.chunksPerSecond);
}
}

int main() {
    testTheSongIsWhatItSays();
    testTheRowsCountWhatTheySay();
    testPinning();
    testTheModsAreWhatTheySay();
    if (failures) {
        std::printf("%d bench test failure(s)\n", failures);
        return 1;
    }
    std::printf("bench tests passed\n");
    return 0;
}
