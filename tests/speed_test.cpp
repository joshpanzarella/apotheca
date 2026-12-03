// The speed plan's changes (docs/plans/speed-plan.md): each makes the same sound with less work,
// so each is held here to the sound it made before, to the bit, beside the old way of working it
// out in the same run. Nothing here times anything: a slow machine passes.
//
//   speed_test              everything
//   speed_test NAME...      just those tests (by the names in main)

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "apotheca/chord_rule.hpp"
#include "apotheca/drums.hpp"
#include "apotheca/effects.hpp"
#include "apotheca/engine.hpp"
#include "apotheca/glide_rule.hpp"
#include "apotheca/phazed.hpp"
#include "apotheca/rate_converter.hpp"
#include "bench_run.hpp"
#include "fx/glide.hpp"

extern "C" {
#include "dsp/cz_output.h"
}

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

// Two runs the same to the bit (+0 and -0 told apart, as a checksum would).
bool sameBits(const std::vector<float>& a, const std::vector<float>& b) {
    return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0);
}
// Where they first part, for the message.
long firstApart(const std::vector<float>& a, const std::vector<float>& b) {
    for (std::size_t i = 0; i < a.size() && i < b.size(); ++i)
        if (std::memcmp(&a[i], &b[i], sizeof(float)) != 0) return static_cast<long>(i);
    return a.size() == b.size() ? -1 : static_cast<long>(std::min(a.size(), b.size()));
}
bool anySound(const std::vector<float>& a) {
    for (float v : a)
        if (v != 0.f) return true;
    return false;
}

// ---- batch 0: the heaviest track first ------------------------------------------------------

// The busiest song for `seconds`, on `helpers` helpers, taken in track order or heaviest first.
std::vector<float> busiest(int helpers, bool heaviest, double seconds) {
    std::unique_ptr<Engine> engine(new Engine);
    sendBusiestSong(*engine);
    if (helpers > 0) engine->useWorkers(helpers);
    engine->setHeaviestFirst(heaviest);
    const int blocks = static_cast<int>(seconds * 48000.0 / 256.0);
    std::vector<float> out(static_cast<std::size_t>(blocks) * 512), block(512);
    for (int b = 0; b < blocks; ++b) {
        engine->render(block.data(), 256);
        engine->collectGarbage();
        std::memcpy(&out[static_cast<std::size_t>(b) * 512], block.data(), 512 * sizeof(float));
    }
    CHECK(engine->dropped() == 0);
    return out;
}

// The helpers taking the heaviest track first change nothing in the sound: the mix is in track
// order whoever worked a track out (Engine::setHeaviestFirst; the SPEED TEST's rows).
void testHeaviestFirst() {
    const std::vector<float> alone = busiest(0, false, 3.0);
    CHECK(anySound(alone));
    for (int helpers : {2, 3}) {
        const std::vector<float> inOrder = busiest(helpers, false, 3.0), heaviest = busiest(helpers, true, 3.0);
        CHECK(sameBits(alone, inOrder));
        CHECK(sameBits(alone, heaviest));
        if (!sameBits(alone, heaviest)) std::printf("  %d helpers, heaviest first: apart from sample %ld\n", helpers, firstApart(alone, heaviest));
    }
}

// THE HAND-OFF (2026-12-03, docs/dev/engine.md): the helpers are woken once a block and stay awake between its chunks,
// where they were woken once a chunk (a system call each, and a wait for each helper's core: the MOD rows' extra chunks
// were the owner's last late blocks). Held here: the sound is the same to the bit with the MODs' chunks shared out; a
// block of the busiest song with 24 MODs (about seven chunks) wakes the helpers about once; a song of one track
// never wakes them (nothing is shared out); a second track brought in by a block's own commands is shared out in that
// very block (renderChunk's wake: the block began with one track, so render() woke no one).
std::vector<float> busiestModded(int helpers, double seconds, std::uint64_t* wakes, std::uint64_t* chunks) {
    std::unique_ptr<Engine> engine(new Engine);
    sendBusiestSong(*engine);
    sendBusiestMods(*engine, 24);
    if (helpers > 0) engine->useWorkers(helpers);
    const int blocks = static_cast<int>(seconds * 48000.0 / 256.0);
    std::vector<float> out(static_cast<std::size_t>(blocks) * 512), block(512);
    const std::uint64_t wakesBefore = engine->helperWakes(), chunksBefore = engine->chunksRendered();
    for (int b = 0; b < blocks; ++b) {
        engine->render(block.data(), 256);
        engine->collectGarbage();
        std::memcpy(&out[static_cast<std::size_t>(b) * 512], block.data(), 512 * sizeof(float));
    }
    *wakes = engine->helperWakes() - wakesBefore;
    // The helpers did take tracks (a wake that reached no one would leave it all to the audio thread: the same sound).
    CHECK((helpers > 0) == (engine->helperTracks() > 0));
    *chunks = engine->chunksRendered() - chunksBefore;
    CHECK(engine->dropped() == 0);
    return out;
}

void testHandOff() {
    std::uint64_t wakes = 0, chunks = 0, aloneWakes = 1;
    const std::vector<float> alone = busiestModded(0, 2.0, &aloneWakes, &chunks);
    CHECK(anySound(alone));
    CHECK(aloneWakes == 0);
    const int blocks = static_cast<int>(2.0 * 48000.0 / 256.0);
    for (int helpers : {1, 3}) {
        const std::vector<float> shared = busiestModded(helpers, 2.0, &wakes, &chunks);
        CHECK(sameBits(alone, shared));
        if (!sameBits(alone, shared)) std::printf("  %d helpers, 24 MODs: apart from sample %ld\n", helpers, firstApart(alone, shared));
        // Every chunk shares out (twelve tracks): once a chunk would be `chunks` wakes. A helper that waits past
        // kSpinMost (a busy machine) is woken again, so the bound is loose: under one in three chunks.
        CHECK(chunks > 5u * static_cast<std::uint64_t>(blocks));
        CHECK(wakes >= 1 && wakes * 3 < chunks && wakes <= static_cast<std::uint64_t>(2 * blocks));
        std::printf("  %d helpers, 24 MODs: %.2f chunks and %.2f wakes a block\n", helpers, double(chunks) / blocks, double(wakes) / blocks);
    }
    // One track: nothing is shared out, and no helper is woken.
    std::unique_ptr<Engine> one(new Engine);
    one->useWorkers(3);
    Command play;
    play.type = Command::Play;
    CHECK(one->send(play));
    std::vector<float> block(512);
    for (int b = 0; b < 40; ++b) one->render(block.data(), 256);
    CHECK(one->helperWakes() == 0);
    // A second track, brought by this block's own commands: shared out in this block. (The helpers are given time to
    // reach their sleep first: one not yet asleep is not woken, and comes by itself.)
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(one->addSynthTrack(1, SynthKind::Phazed));
    one->render(block.data(), 256);
    CHECK(one->helperWakes() >= 1);
}

// ---- batch 1: the step clock walks only what waits ------------------------------------------

// A synth that makes a little sound of its own and writes down what it is told, with the track.
struct Told {
    long frame;
    int track, pitch, on;
    float velocity;
    int from;
    float seconds;
    bool operator==(const Told& o) const {
        return frame == o.frame && track == o.track && pitch == o.pitch && on == o.on && std::memcmp(&velocity, &o.velocity, sizeof velocity) == 0 && from == o.from &&
               std::memcmp(&seconds, &o.seconds, sizeof seconds) == 0;
    }
};
struct Spy : Instrument {
    std::vector<Told>* log;
    int track;
    long frame = 0;
    int held = 0;
    Spy(std::vector<Told>* to, int t) : log(to), track(t) {}
    void prepare(float) override {}
    void selectPreset(int) override {}
    void setSetting(int, int) override {}
    void setMacro(int, float) override {}
    void noteOn(int note, float velocity) override { log->push_back({frame, track, note, 1, velocity, -1, 0.f}), ++held; }
    void noteOnFrom(int note, float velocity, int from, float seconds) override { log->push_back({frame, track, note, 1, velocity, from, seconds}), ++held; }
    void noteOff(int note) override { log->push_back({frame, track, note, 0, 0.f, -1, 0.f}), --held; }
    void allNotesOff() override { log->push_back({frame, track, -1, 0, 0.f, -1, 0.f}), held = 0; }
    void render(float* left, float* right, int frames) override {
        for (int i = 0; i < frames; ++i) left[i] = right[i] = 0.01f * static_cast<float>(held); // (so the mix hears what is held)
        frame += frames;
    }
};

Command make(Command::Type type, int track = 0, int a = 0, int b = 0, float value = 0.f) {
    Command c;
    c.type = type;
    c.track = track;
    c.a = a;
    c.b = b;
    c.value = value;
    return c;
}

// Everything that waits on the step clock: on eleven listening synth tracks, chords plain,
// strummed, as arpeggios, humanised and ratcheted, notes nudged early and late, ratchets, glides of
// every length (PAIRED on some tracks); on the drum track (0), hits on every other step, ratchets,
// nudges both ways, a lane with FEEL. Two scenes.
void stepClockSong(Engine& engine, std::vector<Told>* log) {
    for (int t = 1; t < kNumTracks; ++t) {
        Command c = make(Command::InstallSynth, t);
        c.pointer = new Spy(log, t);
        CHECK(engine.send(c));
    }
    std::vector<float> scratch(512);
    engine.render(scratch.data(), 64);
    for (int scene = 0; scene < 2; ++scene)
        for (int t = 1; t < kNumTracks; ++t) {
            int slot = 0;
            for (int chord = 0; chord < 4; ++chord) {
                const ChordPlay plays[6] = {ChordPlay(), chordPlayOf(kStrumWide, kOrderRandom, 100, 100, 100), chordPlayOf(kStrumQuarter, kOrderUpDown, 50, 0, 50),
                                            chordPlayOf(kStrumTight, kOrderDown, 0, 100, 0), chordPlayOf(kStrumHalf, kOrderUp, 100, 0, 0), chordPlayOf(kStrumStep, kOrderRandom, 100, 0, 100)};
                const ChordPlay play = plays[(t + chord + scene) % 6];
                for (int key = 0; key < 4; ++key) {
                    Command c = make(Command::SetNote, t, slot++, chord * 4, 0.7f + 0.05f * key);
                    c.scene = scene;
                    c.c = 40 + t + 3 * key + chord;
                    c.d = 2 + (t % 2);
                    c.e = (t % 3 == 0 ? 3 : 0) + (t % 4 == 1 ? 512 : 0);
                    c.play = play;
                    c.play.index = static_cast<std::uint8_t>(key);
                    c.play.count = 4;
                    CHECK(engine.send(c));
                }
            }
            for (int n = 0; n < 8; ++n) { // loose notes: nudged, ratcheted, gliding
                Command c = make(Command::SetNote, t, slot++, 3 + 4 * (n / 2), 0.8f); // (two on each of steps 3, 7, 11, 15)
                c.scene = scene;
                c.c = 60 + ((n * 7 + t) % 12);
                c.d = n % 3 == 0 ? 0 : 1;
                c.extra = n % 3 == 0 ? 0.5f : 0.25f;
                c.shift = n % 4 == 0 ? -0.4f : (n % 4 == 2 ? 0.3f : 0.f);
                c.e = (n % 5 == 1 ? 4 : 0) + (n % 2 ? 256 + (((n / 2) % 5 + 1) << 11) : 0);
                CHECK(engine.send(c));
            }
            for (int chord = 0; chord < 4; ++chord) { // a glide straight after each chord: from its keys (told when the chord's moment comes)
                Command c = make(Command::SetNote, t, slot++, chord * 4 + 2, 0.75f);
                c.scene = scene;
                c.c = 50 + t + chord;
                c.d = 1;
                c.e = 256 + ((chord % 5 + 1) << 11);
                CHECK(engine.send(c));
            }
            if (t % 3 == 2) CHECK(engine.send(make(Command::SetGlideFrom, t, kFromPaired)));
            if (t % 5 == 4) CHECK(engine.send(make(Command::SetGlideFrom, t, kFromRandom)));
            engine.render(scratch.data(), 64);
        }
    for (int lane = 0; lane < kDrumLanes; ++lane)
        for (int step = lane % 2; step < kSteps; step += 2) {
            CHECK(engine.send(make(Command::SetStep, 0, lane, step, 0.9f)));
            if (step % 4 == 1) CHECK(engine.send(make(Command::SetStepNudge, 0, lane, step, lane % 2 ? -0.35f : 0.4f)));
            if (lane < 3 && step % 4 < 2) {
                Command c = make(Command::SetStepFx, 0, lane, step);
                c.d = 2 + lane;
                CHECK(engine.send(c));
            }
            engine.render(scratch.data(), 64);
        }
    Command feel = make(Command::SetLaneFeel, 0, 2, 100);
    feel.c = 50;
    CHECK(engine.send(feel));
    CHECK(engine.send(make(Command::SetSceneCount, 0, 2)));
    engine.render(scratch.data(), 64);
}

// The step clock walking only the places that may hold something (PlaceBits) does exactly what
// walking every place did: the same notes, begun and let go on the same frames, the same sound.
// Two engines side by side, one walking every place (gWalkEveryPlace), in blocks of many lengths,
// through tempo changes, a Stop, Play again and a scene played alone.
void testStepClockPlaces() {
    std::vector<Told> logs[2];
    std::unique_ptr<Engine> engines[2] = {std::unique_ptr<Engine>(new Engine), std::unique_ptr<Engine>(new Engine)};
    for (int k = 0; k < 2; ++k) {
        logs[k].reserve(200000);
        gWalkEveryPlace = k == 1;
        stepClockSong(*engines[k], &logs[k]);
    }
    std::vector<float> outs[2], block(2 * 512);
    std::uint32_t dice = 12345u;
    long frames = 0;
    for (int round = 0; frames < 48000L * 14; ++round) {
        dice = dice * 1664525u + 1013904223u;
        const int length = 1 + static_cast<int>((dice >> 8) % 300);
        const long second = frames / 48000;
        for (int k = 0; k < 2; ++k) {
            Engine& engine = *engines[k];
            gWalkEveryPlace = k == 1;
            const long at = frames;
            const auto crossed = [&](double s) { return at <= static_cast<long>(s * 48000) && at + length > static_cast<long>(s * 48000); };
            if (round == 0) CHECK(engine.send(make(Command::Play)));
            if (crossed(2.0)) CHECK(engine.send(make(Command::SetTempo, 0, 0, 0, 133.f)));
            if (crossed(3.7)) CHECK(engine.send(make(Command::SetTempo, 0, 0, 0, 87.f)));
            if (crossed(6.1)) CHECK(engine.send(make(Command::Stop)));
            if (crossed(6.6)) CHECK(engine.send(make(Command::SetTempo, 0, 0, 0, 240.f)));
            if (crossed(6.9)) CHECK(engine.send(make(Command::Play, 0, 1, 1))); // scene 2, alone
            if (crossed(10.2)) CHECK(engine.send(make(Command::SetTempo, 0, 0, 0, 121.f)));
            engine.render(block.data(), length);
            outs[k].insert(outs[k].end(), block.begin(), block.begin() + 2 * length);
        }
        frames += length;
        (void)second;
    }
    gWalkEveryPlace = false;
    CHECK(logs[0].size() > 3000);
    CHECK(logs[0] == logs[1]);
    if (!(logs[0] == logs[1]))
        for (std::size_t i = 0; i < logs[0].size() && i < logs[1].size(); ++i)
            if (!(logs[0][i] == logs[1][i])) {
                std::printf("  the first told apart: %zu, frame %ld / %ld, track %d / %d, key %d / %d\n", i, logs[0][i].frame, logs[1][i].frame, logs[0][i].track, logs[1][i].track,
                            logs[0][i].pitch, logs[1][i].pitch);
                break;
            }
    CHECK(sameBits(outs[0], outs[1]));
    CHECK(anySound(outs[0]));
    CHECK(engines[0]->dropped() == 0 && engines[1]->dropped() == 0);
}

// The busiest song (real synths, every effect the song has) the same both ways too.
void testBusiestWalksAlike() {
    std::vector<float> outs[2];
    for (int k = 0; k < 2; ++k) {
        gWalkEveryPlace = k == 1;
        outs[k] = busiest(0, false, 4.0);
    }
    gWalkEveryPlace = false;
    CHECK(anySound(outs[0]));
    CHECK(sameBits(outs[0], outs[1]));
    if (!sameBits(outs[0], outs[1])) std::printf("  apart from sample %ld\n", firstApart(outs[0], outs[1]));
}

// ---- batch 1: Phazed rests in silence ------------------------------------------------------

// Two Phazeds, one that rests and one that never does, given the same things in the same blocks
// (lengths 1 to 300): notes, chords, silences long enough to rest, the volume and a macro turned
// while at rest (the volume glides on through it), another preset, notes let go one by one and all
// at once. They must be the same to the bit, every sample, and the one must have rested.
void phazedPair(float rate) {
    std::unique_ptr<Phazed> synths[2] = {std::unique_ptr<Phazed>(new Phazed), std::unique_ptr<Phazed>(new Phazed)};
    for (auto& synth : synths) synth->prepare(rate);
    std::vector<float> outs[2], left(300), right(300);
    std::uint32_t dice = 777u;
    long frames = 0, rested = 0;
    const long end = static_cast<long>(rate) * 26;
    for (int round = 0; frames < end; ++round) {
        dice = dice * 1664525u + 1013904223u;
        const int length = 1 + static_cast<int>((dice >> 8) % 300);
        for (int k = 0; k < 2; ++k) {
            Phazed& synth = *synths[k];
            Phazed::setRestingForTests(k == 0);
            const auto crossed = [&](double s) { return frames <= static_cast<long>(s * rate) && frames + length > static_cast<long>(s * rate); };
            if (crossed(0.1)) synth.noteOn(60, 0.8f);
            if (crossed(0.6)) synth.noteOff(60);
            if (crossed(3.0)) synth.setSetting(phazed::Level, -12); // at rest: the volume glides on
            if (crossed(3.2)) synth.setMacro(phazed::Tone, 0.8f);
            if (crossed(3.5)) synth.noteOn(64, 0.6f), synth.noteOn(67, 0.7f), synth.noteOn(71, 0.5f); // woken
            if (crossed(4.4)) synth.noteOff(64), synth.noteOff(67);
            if (crossed(4.9)) synth.noteOff(71);
            if (crossed(8.0)) synth.selectPreset(5); // at rest
            if (crossed(8.3)) synth.setSetting(phazed::Level, 3);
            if (crossed(8.31)) synth.noteOnFrom(55, 0.9f, 48, 0.2f); // woken while the volume glides
            if (crossed(9.0)) synth.allNotesOff();
            if (crossed(14.0)) synth.selectPreset(1), synth.setMacro(phazed::Chorus, 1.f);
            if (crossed(15.0)) synth.noteOn(48, 1.f);
            if (crossed(15.0005)) synth.noteOff(48); // a note of a few samples
            if (crossed(20.0)) synth.noteOn(72, 0.4f), synth.noteOn(72, 0.4f);
            if (crossed(21.0)) synth.allNotesOff();
            synth.render(left.data(), right.data(), length);
            for (int i = 0; i < length; ++i) outs[k].push_back(left[i]), outs[k].push_back(right[i]);
        }
        frames += length;
    }
    Phazed::setRestingForTests(true);
    rested = synths[0]->restedForTests();
    CHECK(anySound(outs[0]));
    CHECK(sameBits(outs[0], outs[1]));
    if (!sameBits(outs[0], outs[1])) std::printf("  at %.0f Hz: apart from sample %ld\n", rate, firstApart(outs[0], outs[1]));
    CHECK(synths[1]->restedForTests() == 0);
    CHECK(rested > static_cast<long>(rate) * 12); // most of the silences (they are 18 s of the 26)
    std::printf("  at %.0f Hz: rested %.1f s of %.1f\n", rate, static_cast<double>(rested) / rate, static_cast<double>(frames) / rate);
}
void testPhazedRests() {
    phazedPair(48000.f); // through the rate converter, as in the program
    phazedPair(44100.f); // the CZ's own rate: no converter
}

// In the engine: twelve Phazed tracks that play, fall silent, are played again: the same both ways.
void testPhazedRestsInTheEngine() {
    std::vector<float> outs[2];
    for (int k = 0; k < 2; ++k) {
        Phazed::setRestingForTests(k == 0);
        std::unique_ptr<Engine> engine(new Engine);
        for (int t = 0; t < kNumTracks; ++t) engine->addSynthTrack(t, SynthKind::Phazed);
        std::vector<float> block(512);
        engine->render(block.data(), 64);
        for (int t = 0; t < kNumTracks; ++t) {
            Command c = make(Command::SetNote, t, 0, t % 16, 0.8f);
            c.c = 48 + t;
            c.d = 1;
            CHECK(engine->send(c));
        }
        CHECK(engine->send(make(Command::Play)));
        for (int b = 0; b < 48000 * 12 / 256; ++b) {
            engine->render(block.data(), 256);
            engine->collectGarbage();
            outs[k].insert(outs[k].end(), block.begin(), block.end());
        }
    }
    Phazed::setRestingForTests(true);
    CHECK(anySound(outs[0]));
    CHECK(sameBits(outs[0], outs[1]));
}

// The tables are made once and shared, and are what each synth made for itself before.
void testPhazedTablesShared() {
    std::unique_ptr<Phazed> a(new Phazed), b(new Phazed);
    a->prepare(48000.f);
    b->prepare(48000.f);
    CHECK(a->czTableForTests() == b->czTableForTests());
    CHECK(a->converterTableForTests() == b->converterTableForTests());
    resampler_t own;
    CHECK(resampler_init(&own) == 0);
    CHECK(std::memcmp(own.coef[RS_ANALOG], a->czTableForTests(), sizeof(float) * RS_UP * RS_TAPS) == 0);
    resampler_free(&own);
    RateConverter same, other;
    same.prepare(44100.0, 48000.0);
    other.prepare(48000.0, 44100.0);
    CHECK(same.table() == a->converterTableForTests());
    CHECK(other.table() != same.table());
}

// The converter's own part of the rest: silent() is true only once every sample it keeps, on
// both sides, is a zero (it is a guard: a Phazed resting has fed it zeros for longer already), and
// skip() leaves it where render() of zeros would, so what comes after is the same to the bit.
void testConverterSkips() {
    for (int side = 0; side < 2; ++side) {
        RateConverter c;
        c.prepare(44100.0, 48000.0);
        CHECK(c.silent());
        float l[64], r[64];
        int n = 0;
        c.render([&](float& a, float& b) { a = side == 0 && n == 3 ? 0.5f : 0.f, b = side == 1 && n == 3 ? 0.5f : 0.f, ++n; }, l, r, 8);
        CHECK(!c.silent());
        c.render([](float& a, float& b) { a = b = 0.f; }, l, r, 21); // 24 pulls since the sound: one is still kept
        CHECK(!c.silent());
        c.render([](float& a, float& b) { a = b = 0.f; }, l, r, 2);
        CHECK(c.silent());
    }
    RateConverter a, b;
    a.prepare(44100.0, 48000.0);
    b.prepare(44100.0, 48000.0);
    std::vector<float> outs[2];
    float l[300], r[300];
    long pulled[2] = {};
    std::uint32_t dice = 5u;
    for (int round = 0; round < 400; ++round) {
        dice = dice * 1664525u + 1013904223u;
        const int frames = 1 + static_cast<int>((dice >> 8) % 300);
        const bool quiet = (round / 20) % 2 == 1; // twenty blocks of sound, twenty of zeros
        for (int k = 0; k < 2; ++k) {
            RateConverter& c = k == 0 ? a : b;
            if (quiet && k == 0 && c.silent()) {
                pulled[k] += c.skip(frames);
                for (int i = 0; i < frames; ++i) l[i] = r[i] = 0.f;
            } else {
                c.render([&](float& x, float& y) { x = quiet ? 0.f : std::sin(0.01f * static_cast<float>(pulled[k])), y = quiet ? 0.f : 0.3f, ++pulled[k]; }, l, r, frames);
            }
            outs[k].insert(outs[k].end(), l, l + frames);
            outs[k].insert(outs[k].end(), r, r + frames);
        }
    }
    CHECK(pulled[0] == pulled[1]);
    CHECK(sameBits(outs[0], outs[1]));
    CHECK(anySound(outs[0]));
}

// ---- batch 1: the effects' way in looks at a block before it mends one ---------------------

void testSoundOnly() {
    const float odd[] = {std::nanf(""), INFINITY, -INFINITY, 1.0000001e8f, -2e9f};
    const float fine[] = {0.f, -0.f, 1e-40f, -1e-42f, 1e8f, -1e8f, 0.25f, -0.7f};
    std::uint32_t dice = 99u;
    int tried = 0;
    for (int frames = 1; frames <= 70; ++frames)
        for (int bad = -1; bad < frames; ++bad) { // -1: none bad
            std::vector<float> block(static_cast<std::size_t>(frames)), was;
            for (float& v : block) dice = dice * 1664525u + 1013904223u, v = fine[(dice >> 8) % 8];
            if (bad >= 0) block[static_cast<std::size_t>(bad)] = odd[(dice >> 12) % 5];
            was = block;
            std::vector<float> want = block;
            for (float& v : want)
                if (!(std::fabs(v) <= fx::kLoudest)) v = 0.f; // the old way, a sample at a time
            fx::soundOnly(block.data(), frames);
            CHECK(sameBits(block, want));
            ++tried;
        }
    CHECK(tried > 2000);
}

// ---- batch 2: the drum voice loop in runs ----------------------------------------------------

// Two drum machines on the built-in kit, one working every sample the long way (setRunsForTests),
// given the same things at the same moments in blocks of 1 to 300 frames: hits plain, pitched up
// and down, backwards, started part-way in, a part of the sound (its fade at its end), cut short,
// on a lane's own recording shorter than a block; hits that carry a sound on (slices in order), at
// another level (it glides) and another THROW (the bus share glides); lane levels and parts set,
// held auditions let go, the buses' ways out given in some blocks and not in others. The same bits
// on both sides and both buses, and the same buses written.
void testDrumRuns() {
    const DrumKit& kit = DrumKit::builtIn(48000.f);
    std::vector<float> recording(5000);
    for (std::size_t i = 0; i < recording.size(); ++i) recording[i] = std::sin(0.03f * static_cast<float>(i)) * (1.f - static_cast<float>(i) / 5000.f);
    std::unique_ptr<DrumMachine> machines[2] = {std::unique_ptr<DrumMachine>(new DrumMachine), std::unique_ptr<DrumMachine>(new DrumMachine)};
    for (auto& m : machines) {
        m->setKit(&kit);
        m->prepare(48000.f);
        m->setLaneSample(6, recording.data(), static_cast<int>(recording.size()));
    }
    const int crash = static_cast<int>(kit.samples[7].size());
    std::vector<float> outs[2];
    std::vector<int> wrote[2];
    float left[300], right[300], echo[300], space[300];
    std::uint32_t dice = 2024u;
    const auto roll = [&](int n) { dice = dice * 1664525u + 1013904223u; return static_cast<int>((dice >> 8) % static_cast<std::uint32_t>(n)); };
    long frames = 0, sliceFrom = -1;
    int slices = 0;
    while (frames < 48000L * 30) {
        const int length = 1 + roll(300);
        // What happens at this block's start: rolled once, done to both.
        struct Hit { int lane; float velocity, start, part; HitPlay how; };
        std::vector<Hit> hits;
        if (roll(3) == 0) {
            Hit h;
            h.lane = roll(kDrumLanes);
            const float velocities[3] = {1.f, 0.8f, 0.45f};
            h.velocity = velocities[roll(3)];
            h.start = roll(4) == 0 ? static_cast<float>(roll(16)) / 16.f : 0.f;
            const float parts[4] = {-1.f, 0.f, 0.05f, 0.2f};
            h.part = parts[roll(4)];
            const float rates[4] = {1.f, 1.f, 1.5f, 0.75f};
            h.how.rate = rates[roll(4)];
            h.how.reverse = roll(6) == 0;
            h.how.life = roll(4) == 0 ? 100 + roll(3000) : 0;
            h.how.throwTo = roll(4);
            h.how.audition = roll(8) == 0;
            hits.push_back(h);
        }
        // Slices of the crash in order, every quarter second or so: each carries the sound on.
        if (sliceFrom < 0 && roll(40) == 0) {
            sliceFrom = frames, slices = 0;
            Hit h{7, 0.9f, 0.01f, 0.f, HitPlay()};
            hits.push_back(h);
        } else if (sliceFrom >= 0 && frames - sliceFrom > 12000L * (slices + 1)) {
            ++slices;
            Hit h{7, slices % 2 ? 0.5f : 1.f, static_cast<float>(0.01 + static_cast<double>(frames - sliceFrom) / crash), 0.f, HitPlay()};
            h.how.throwTo = slices % 3; // the bus share glides when it changes
            hits.push_back(h);
            if (slices == 5) sliceFrom = -1;
        }
        const int lane = roll(kDrumLanes), what = roll(30);
        const float level = static_cast<float>(roll(5)) / 4.f, part = static_cast<float>(roll(3)) / 8.f;
        const bool buses = roll(3) != 0;
        for (int k = 0; k < 2; ++k) {
            DrumMachine& m = *machines[k];
            DrumMachine::setRunsForTests(k == 0);
            for (const Hit& h : hits) m.trigger(h.lane, h.velocity, h.start, h.part, h.how);
            if (what == 0) m.setLaneLevel(lane, level);
            if (what == 1) m.setLanePart(lane, part);
            if (what == 2) m.letGo(lane);
            for (int i = 0; i < length; ++i) echo[i] = space[i] = 7.f; // (left as found when not written)
            wrote[k].push_back(m.render(left, right, length, buses ? echo : nullptr, buses ? space : nullptr));
            outs[k].insert(outs[k].end(), left, left + length);
            outs[k].insert(outs[k].end(), right, right + length);
            outs[k].insert(outs[k].end(), echo, echo + length);
            outs[k].insert(outs[k].end(), space, space + length);
        }
        frames += length;
    }
    DrumMachine::setRunsForTests(true);
    CHECK(anySound(outs[0]));
    CHECK(wrote[0] == wrote[1]);
    CHECK(sameBits(outs[0], outs[1]));
    if (!sameBits(outs[0], outs[1])) std::printf("  apart from sample %ld\n", firstApart(outs[0], outs[1]));
}

// The busiest song (six drum tracks, ratchets, every hit thrown) the same both ways.
void testDrumRunsInTheSong() {
    std::vector<float> outs[2];
    for (int k = 0; k < 2; ++k) {
        DrumMachine::setRunsForTests(k == 0);
        outs[k] = busiest(0, false, 4.0);
    }
    DrumMachine::setRunsForTests(true);
    CHECK(anySound(outs[0]));
    CHECK(sameBits(outs[0], outs[1]));
    if (!sameBits(outs[0], outs[1])) std::printf("  apart from sample %ld\n", firstApart(outs[0], outs[1]));
}

// ---- #13: a silent track costs nothing -------------------------------------------------------

// What the skip asks of a chunk: every sample on both sides an exact zero, +0 or -0. One sample
// that is anything else, on either side, anywhere in the chunk (the first, the last), is sound:
// the smallest denormal, not-a-number, an infinity.
void testExactZeros() {
    const float odd[] = {1e-45f, -1e-45f, 1e-30f, -0.5f, 3.f, std::nanf(""), INFINITY, -INFINITY};
    for (int frames = 1; frames <= 64; ++frames) {
        std::vector<float> l(frames, 0.f), r(frames, -0.f);
        CHECK(exactZeros(l.data(), r.data(), frames));
        CHECK(exactZeros(r.data(), l.data(), frames));
        for (int at = 0; at < frames; ++at)
            for (float v : odd)
                for (int side = 0; side < 2; ++side) {
                    std::vector<float>& s = side ? r : l;
                    const float was = s[at];
                    s[at] = v;
                    CHECK(!exactZeros(l.data(), r.data(), frames));
                    s[at] = was;
                }
    }
    float none = 1.f;
    CHECK(exactZeros(&none, &none, 0)); // (no samples: nothing in it)
}

// Every effect by itself: one that says asleep() and is given restFor() in place of a block of exact
// zeros is the same, to the bit, as one given the zeros, every block after and every meter reading:
// a sound, the silence it falls asleep in, a setting turned a moment before the next sound (where
// the TICK's grid falls shows then), that sound, silence, a short sound. Blocks of 1 to 300. Every
// kind but CHORUS (its waves run on for good) falls asleep, and is rested.
void testEffectsRestAsTheyWould() {
    std::uint32_t dice = 4242u;
    for (int k = 1; k < static_cast<int>(EffectKind::Count); ++k) {
        const EffectKind kind = static_cast<EffectKind>(k);
        std::unique_ptr<Effect> fx[2] = {makeEffect(kind, 48000.f, 120.f), makeEffect(kind, 48000.f, 120.f)};
        std::vector<float> outs[2], meters[2], inL(300), inR(300), l(300), r(300);
        std::uint32_t noise = 1u;
        long rested = 0, frames = 0;
        bool slept = false;
        // `seconds` of sound or of exact zeros; `untilAsleep`: zeros until the one given them all says asleep (40 s at
        // most); `hit`: a drum hit told at the start (DUCK's), before asleep() is asked.
        const auto run = [&](double seconds, bool sound, bool untilAsleep, bool hit) {
            const long end = frames + static_cast<long>(seconds * 48000.0);
            const long most = frames + 40L * 48000L;
            while (untilAsleep ? !fx[0]->asleep() && frames < most : frames < end) {
                dice = dice * 1664525u + 1013904223u;
                int n = 1 + static_cast<int>((dice >> 8) % 300);
                if (!untilAsleep && n > end - frames) n = static_cast<int>(end - frames);
                for (int i = 0; i < n; ++i) {
                    noise = noise * 1664525u + 1013904223u;
                    inL[i] = sound ? 0.4f * (static_cast<float>(noise >> 9) / 4194304.f - 1.f) : 0.f;
                    inR[i] = sound ? 0.7f * inL[i] : 0.f;
                }
                if (hit) fx[0]->drumHits(~0u), fx[1]->drumHits(~0u), hit = false; // (every lane: SOURCE is turned below)
                std::copy(inL.begin(), inL.begin() + n, l.begin()), std::copy(inR.begin(), inR.begin() + n, r.begin());
                fx[0]->process(l.data(), r.data(), n);
                for (int i = 0; i < n; ++i) outs[0].push_back(l[i]), outs[0].push_back(r[i]);
                const bool rest = !sound && fx[1]->asleep();
                if (rest) {
                    fx[1]->restFor(n);
                    rested += n;
                    bool zeros = true; // what the one given the zeros put out: zeros (the engine keeps the instrument's)
                    for (int i = 0; i < n; ++i) zeros = zeros && l[i] == 0.f && r[i] == 0.f;
                    CHECK(zeros);
                    for (int i = 0; i < n; ++i) outs[1].push_back(l[i]), outs[1].push_back(r[i]);
                } else {
                    std::copy(inL.begin(), inL.begin() + n, l.begin()), std::copy(inR.begin(), inR.begin() + n, r.begin());
                    fx[1]->process(l.data(), r.data(), n);
                    for (int i = 0; i < n; ++i) outs[1].push_back(l[i]), outs[1].push_back(r[i]);
                }
                meters[0].push_back(fx[0]->meter()), meters[1].push_back(fx[1]->meter());
                frames += n;
            }
            slept = slept || fx[0]->asleep();
        };
        const auto turn = [&](float to) {
            for (auto& f : fx)
                for (int i = 0; i < effectInfo(kind).params; ++i) f->setParam(i, to);
        };
        run(0.5, true, false, true);
        const long fell = frames;
        run(0.0, false, true, false);
        std::printf("  %s asleep %.2f s after the sound\n", effectInfo(kind).name, static_cast<double>(frames - fell) / 48000.0);
        // (Silences of an odd number of samples: a whole number of ticks would hide a tick not moved on.)
        run(1.3001, false, false, false);
        turn(0.3f); // a moment before the sound
        run(0.0041, false, false, false);
        run(0.5, true, false, true);
        run(0.0, false, true, false);
        run(0.2007, false, false, false);
        run(0.0503, false, false, true); // a hit while asleep: DUCK dips the silence
        run(0.002, true, false, false);
        turn(0.6f); // within a glide of waking: the TICK's grid (counted asleep too) shows here
        run(0.3, true, false, false);
        run(0.0, false, true, false);
        run(0.2, true, false, true);
        run(6.0, false, false, false);
        const bool same = sameBits(outs[0], outs[1]) && sameBits(meters[0], meters[1]);
        CHECK(same);
        if (!same) std::printf("  %s: apart from sample %ld, meters from block %ld\n", effectInfo(kind).name, firstApart(outs[0], outs[1]), firstApart(meters[0], meters[1]));
        CHECK(anySound(outs[0]));
        if (kind != EffectKind::Chorus) {
            CHECK(slept);
            CHECK(rested > 48000);
            if (!slept || rested <= 48000) std::printf("  %s: slept %d, rested %ld\n", effectInfo(kind).name, slept ? 1 : 0, rested);
        }
    }
}

// In the engine: twelve tracks (drums, every synth, a sampler with nothing to play), every effect in
// a slot somewhere, sends and both buses, a drum pattern (DUCK's hits): played, silent long enough
// for every effect to sleep (DUB takes 30 s), woken mid-song (once a moment after every setting was
// turned), muted and heard, a level and a pan turned, the scope and CATCH on a track, an effect
// swapped on a silent track, the drums back (a DUCK asleep on a skipped track is hit). The output,
// every track's peak and every slot's meter, block by block. 50 s.
std::vector<float> silentSong(int helpers, std::vector<float>* readouts, long* skipped) {
    std::unique_ptr<Engine> engine(new Engine);
    if (helpers > 0) engine->useWorkers(helpers);
    const SynthKind kinds[] = {SynthKind::Phazed, SynthKind::Jx3p, SynthKind::Fm6, SynthKind::Physic, SynthKind::Acid, SynthKind::Morph,
                               SynthKind::Phazed, SynthKind::Jx3p, SynthKind::Fm6, SynthKind::Physic, SynthKind::Sampler};
    for (int t = 1; t < kNumTracks; ++t) CHECK(engine->addSynthTrack(t, kinds[t - 1])); // (track 0 is the drum track a new engine has)
    const int count = static_cast<int>(EffectKind::Count) - 1;
    for (int t = 0; t < kNumTracks; ++t)
        for (int slot = 0; slot < kTrackSlots; ++slot) CHECK(engine->setEffect(t, slot, static_cast<EffectKind>(1 + (t * kTrackSlots + slot) % count)));
    CHECK(engine->setEffect(kEchoBus, 0, EffectKind::Delay));
    CHECK(engine->setEffect(kSpaceBus, 0, EffectKind::Hall));
    for (int t = 0; t < kNumTracks; ++t) {
        if (t % 3 == 0) CHECK(engine->send(make(Command::SetSend, t, 0, 0, 0.4f)));
        if (t % 4 == 1) CHECK(engine->send(make(Command::SetSend, t, 1, 0, 0.3f)));
    }
    for (int step = 0; step < kSteps; step += 4) CHECK(engine->send(make(Command::SetStep, 0, 0, step, 0.9f)));
    CHECK(engine->send(make(Command::Play)));
    const auto notes = [&](bool on, int from, int to) {
        for (int t = from; t <= to; ++t) CHECK(engine->send(make(on ? Command::NoteOn : Command::NoteOff, t, 48 + t, 0, 0.8f)));
    };
    std::vector<float> out, block(600);
    std::uint32_t dice = 31u;
    long frames = 0;
    const long end = 48000L * 50;
    while (frames < end) {
        dice = dice * 1664525u + 1013904223u;
        const int n = 1 + static_cast<int>((dice >> 8) % 300);
        const auto crossed = [&](double s) { return frames <= static_cast<long>(s * 48000.0) && frames + n > static_cast<long>(s * 48000.0); };
        if (crossed(0.0)) engine->setScopeTrack(7), engine->setCatchTrack(8); // from the start: their rings hold sound when they fall silent
        if (crossed(0.1)) notes(true, 1, 11);
        if (crossed(0.5)) notes(false, 1, 11);
        if (crossed(2.0)) // the drums stop (DUCK's hits with them), and come back with the song's last notes
            for (int step = 0; step < kSteps; step += 4) CHECK(engine->send(make(Command::SetStep, 0, 0, step, 0.f)));
        if (crossed(42.5))
            for (int step = 0; step < kSteps; step += 4) CHECK(engine->send(make(Command::SetStep, 0, 0, step, 0.9f)));
        if (crossed(39)) notes(true, 1, 3); // woken mid-song
        if (crossed(39.4)) notes(false, 1, 3);
        if (crossed(21.0)) { // CATCH of the track it followed, the ring gone round once (20 s): what came while it was silent
            const Engine::Caught caught = engine->lastBars(4, 8);
            readouts->insert(readouts->end(), caught.sound.begin(), caught.sound.end());
            readouts->insert(readouts->end(), caught.right.begin(), caught.right.end());
            engine->setScopeTrack(-1), engine->setCatchTrack(-1);
        }
        if (crossed(40)) CHECK(engine->send(make(Command::SetTrackHeard, 4, 0))); // muted while silent
        if (crossed(40.2)) notes(true, 4, 4);
        if (crossed(40.3)) notes(false, 4, 4);
        if (crossed(40.5)) CHECK(engine->send(make(Command::SetTrackHeard, 4, 1)));
        if (crossed(41)) CHECK(engine->send(make(Command::SetTrackLevel, 5, 0, 0, 0.5f)));
        if (crossed(41.2)) CHECK(engine->send(make(Command::SetTrackPan, 6, 0, 0, -0.5f)));
        if (crossed(41.3)) CHECK(engine->send(make(Command::SetTrackPan, 7, 0, 0, 0.5f))); // (the other side moves)
        if (crossed(42)) engine->setScopeTrack(7), engine->setCatchTrack(8);
        if (crossed(42.99))
            for (int t = 0; t < kNumTracks; ++t)
                for (int slot = 0; slot < kTrackSlots; ++slot) CHECK(engine->send(make(Command::SetEffectParam, t, slot, 0, 0.3f)));
        if (crossed(42.52)) notes(true, 3, 3); // just after a drum hit: the DUCK on it (asleep, skipped) was told
        if (crossed(42.7)) notes(false, 3, 3);
        if (crossed(43)) notes(true, 1, 11);
        if (crossed(43.4)) notes(false, 1, 11);
        if (crossed(45)) CHECK(engine->setEffect(10, 1, EffectKind::Filter)); // swapped on a silent track: it fades
        if (crossed(49)) engine->setScopeTrack(-1), engine->setCatchTrack(-1);
        if (crossed(48.9)) { // CATCH of the track it followed: what was caught while it was skipped too
            const Engine::Caught caught = engine->lastBars(4, 8);
            readouts->insert(readouts->end(), caught.sound.begin(), caught.sound.end());
            readouts->insert(readouts->end(), caught.right.begin(), caught.right.end());
        }
        if (crossed(47)) notes(true, 5, 6), notes(true, 10, 10); // (10: through the swapped slot)
        if (crossed(47.3)) notes(false, 5, 6), notes(false, 10, 10);
        engine->render(block.data(), n);
        engine->collectGarbage();
        out.insert(out.end(), block.begin(), block.begin() + 2 * n);
        for (int t = 0; t < kNumTracks; ++t) {
            readouts->push_back(engine->trackPeak(t));
            for (int slot = 0; slot < kTrackSlots; ++slot) readouts->push_back(engine->effectMeter(t, slot));
        }
        float scope[64];
        engine->readScope(scope, 64);
        readouts->insert(readouts->end(), scope, scope + 64);
        frames += n;
    }
    CHECK(engine->dropped() == 0);
    for (int t = 0; t < kNumTracks; ++t) skipped[t] = engine->skippedChunksForTests(t);
    return out;
}
void testSilentTracksSkipped() {
    std::vector<float> outs[3], readouts[3];
    long skipped[3][kNumTracks] = {};
    for (int k = 0; k < 3; ++k) {
        gSkipSilentTracks = k != 1;
        outs[k] = silentSong(k == 2 ? 2 : 0, &readouts[k], skipped[k]);
    }
    gSkipSilentTracks = true;
    CHECK(anySound(outs[0]));
    for (int k = 1; k < 3; ++k) {
        CHECK(sameBits(outs[0], outs[k]));
        if (!sameBits(outs[0], outs[k])) std::printf("  run %d: apart from sample %ld\n", k, firstApart(outs[0], outs[k]));
        CHECK(sameBits(readouts[0], readouts[k]));
        if (!sameBits(readouts[0], readouts[k])) std::printf("  run %d: readouts apart from %ld\n", k, firstApart(readouts[0], readouts[k]));
    }
    for (int t = 0; t < kNumTracks; ++t) {
        CHECK(skipped[1][t] == 0);
        std::printf("  track %d: skipped %ld chunks (%ld with helpers)\n", t, skipped[0][t], skipped[2][t]);
    }
    for (int t = 0; t < kNumTracks; ++t) // every track sleeps through its long silence but the one holding CHORUS (its waves run on)
        if (t != 2) CHECK(skipped[0][t] > 5000);
    CHECK(skipped[0][2] == 0);
}

// One track that wakes: a JX-3P behind a FILTER and a COMP, silent and skipped, given a note in the
// middle of a render: its sound is there from the note's first sample, as the track worked out whole
// gives it. Its peak falls to 0 in the render after the note is over and the track is skipped again.
// Then each thing that moves by itself on a silent track (its level, its pan either way, its mute
// and back) is turned while it is skipped, and a note follows: the move must have been made meanwhile.
void testSilentTrackWakes() {
    std::vector<float> outs[2];
    float peaks[2][3] = {};
    for (int k = 0; k < 2; ++k) {
        gSkipSilentTracks = k == 0;
        std::unique_ptr<Engine> engine(new Engine);
        CHECK(engine->addSynthTrack(1, SynthKind::Jx3p));
        CHECK(engine->setEffect(1, 0, EffectKind::Filter));
        CHECK(engine->setEffect(1, 1, EffectKind::Comp));
        std::vector<float> block(512);
        const auto play = [&](int blocks) { // the sound, and the slots' meters after each render (COMP's falls to 0 asleep)
            for (int b = 0; b < blocks; ++b) {
                engine->render(block.data(), 256);
                outs[k].insert(outs[k].end(), block.begin(), block.end());
                for (int slot = 0; slot < kTrackSlots; ++slot) outs[k].push_back(engine->effectMeter(1, slot));
            }
        };
        play(400); // two seconds: everything settled, asleep
        const long before = engine->skippedChunksForTests(1);
        if (k == 0) CHECK(before > 1000);
        CHECK(engine->send(make(Command::NoteOn, 1, 60, 0, 0.9f)));
        play(1);
        peaks[k][0] = engine->trackPeak(1);
        CHECK(block[0] != 0.f || block[1] != 0.f); // heard from its first sample
        CHECK(engine->skippedChunksForTests(1) == before); // and not skipped while it sounds
        play(40);
        CHECK(engine->send(make(Command::NoteOff, 1, 60)));
        play(1000);
        peaks[k][1] = engine->trackPeak(1);
        play(1);
        peaks[k][2] = engine->trackPeak(1);
        if (k == 0) CHECK(engine->skippedChunksForTests(1) > before + 100); // asleep again, skipped again
        // (Right of the middle only the left side's gain moves, left of it only the right's.)
        const Command turns[] = {make(Command::SetTrackLevel, 1, 0, 0, 0.4f), make(Command::SetTrackPan, 1, 0, 0, 0.7f), make(Command::SetTrackPan, 1, 0, 0, 0.f),
                                 make(Command::SetTrackPan, 1, 0, 0, -0.6f),
                                 make(Command::SetTrackHeard, 1, 0), make(Command::SetTrackHeard, 1, 1)};
        for (const Command& turn : turns) {
            CHECK(engine->send(turn));
            play(2); // 10.7 ms: past the 5 ms the move takes (worked out whole while it moves, then skipped)
            CHECK(engine->send(make(Command::NoteOn, 1, 62, 0, 0.9f)));
            play(20);
            CHECK(engine->send(make(Command::NoteOff, 1, 62)));
            play(1000);
        }
    }
    gSkipSilentTracks = true;
    CHECK(sameBits(outs[0], outs[1]));
    if (!sameBits(outs[0], outs[1])) std::printf("  apart from sample %ld\n", firstApart(outs[0], outs[1]));
    CHECK(peaks[0][0] > 0.f);
    CHECK(peaks[0][2] == 0.f); // the meter falls: nothing in the last render
    for (int i = 0; i < 3; ++i) CHECK(peaks[0][i] == peaks[1][i]);
}

// A DUCK asleep on a silent, skipped track is still told the drum hits: a chunk with a hit in it is
// worked out whole. A JX-3P with a DUCK, the drum track hit once a bar, notes 10 ms after hits.
void testSilentDuckIsHit() {
    std::vector<float> outs[2];
    for (int k = 0; k < 2; ++k) {
        gSkipSilentTracks = k == 0;
        std::unique_ptr<Engine> engine(new Engine);
        CHECK(engine->addSynthTrack(1, SynthKind::Jx3p));
        CHECK(engine->setEffect(1, 0, EffectKind::Duck));
        CHECK(engine->send(make(Command::SetStep, 0, 0, 0, 0.9f)));
        CHECK(engine->send(make(Command::Play)));
        std::vector<float> block(512);
        for (int b = 0; b < 2400; ++b) {
            if (b % 375 == 2) CHECK(engine->send(make(Command::NoteOn, 1, 64, 0, 0.9f))); // bars are 375 blocks (2 s at 120 BPM)
            if (b % 375 == 40) CHECK(engine->send(make(Command::NoteOff, 1, 64)));
            engine->render(block.data(), 256);
            outs[k].insert(outs[k].end(), block.begin(), block.end());
        }
        if (k == 0) CHECK(engine->skippedChunksForTests(1) > 3000); // (of about 9,600 chunks)
    }
    gSkipSilentTracks = true;
    CHECK(anySound(outs[0]));
    CHECK(sameBits(outs[0], outs[1]));
    if (!sameBits(outs[0], outs[1])) std::printf("  apart from sample %ld\n", firstApart(outs[0], outs[1]));
}

// A track taken away while it sounded fades out first (5 ms) and only then goes, and what was sent
// after it waits for that. Its instrument silent at once (a note let go with the removal), the fade
// must still run on the skipped track, or it never goes and the instrument put in its place never
// comes: a little synth that sounds while a key is held, taken away with its key let go, a JX-3P
// put in its place and played.
void testSilentTrackGoes() {
    std::vector<float> outs[2];
    for (int k = 0; k < 2; ++k) {
        gSkipSilentTracks = k == 0;
        std::vector<Told> log; // (before the engine: the little synth writes to it until it is freed)
        std::unique_ptr<Engine> engine(new Engine);
        Command c = make(Command::InstallSynth, 1);
        c.pointer = new Spy(&log, 1);
        CHECK(engine->send(c));
        std::vector<float> block(512);
        engine->render(block.data(), 64);
        CHECK(engine->send(make(Command::NoteOn, 1, 60, 0, 0.9f)));
        engine->render(block.data(), 256);
        CHECK(engine->trackPeak(1) > 0.f);
        CHECK(engine->send(make(Command::NoteOff, 1, 60)));
        CHECK(engine->send(make(Command::RemoveInstrument, 1))); // (as removeTrack sends: the little synth was put in by hand, not claimed)
        CHECK(engine->addSynthTrack(1, SynthKind::Jx3p));
        CHECK(engine->send(make(Command::NoteOn, 1, 62, 0, 0.9f)));
        for (int b = 0; b < 100; ++b) engine->render(block.data(), 256), outs[k].insert(outs[k].end(), block.begin(), block.end());
    }
    gSkipSilentTracks = true;
    CHECK(anySound(outs[0])); // the JX-3P came, and was heard
    CHECK(sameBits(outs[0], outs[1]));
}

// The scope and CATCH listen to a track sign and all, so their track is never skipped: a little synth
// that stops dead (its sound at once -0: no tail, no effects) with the scope and CATCH on it shows and
// catches its zeros, not the last of its sound. Then, let go of, it is skipped.
struct Dead : Instrument {
    int held = 0;
    void prepare(float) override {}
    void selectPreset(int) override {}
    void setSetting(int, int) override {}
    void setMacro(int, float) override {}
    void noteOn(int, float) override { ++held; }
    void noteOff(int) override { held = held > 0 ? held - 1 : 0; }
    void allNotesOff() override { held = 0; }
    void render(float* left, float* right, int frames) override {
        for (int i = 0; i < frames; ++i) left[i] = right[i] = held ? 0.3f : -0.f;
    }
};
void testSilentTrackHeardByScope() {
    std::vector<float> outs[2];
    long skipped[2] = {};
    for (int k = 0; k < 2; ++k) {
        gSkipSilentTracks = k == 0;
        std::unique_ptr<Engine> engine(new Engine);
        Command c = make(Command::InstallSynth, 1);
        c.pointer = new Dead;
        CHECK(engine->send(c));
        std::vector<float> block(512);
        float scope[64];
        for (int phase = 0; phase < 2; ++phase) { // the scope on it, then CATCH (each alone)
            engine->setScopeTrack(phase == 0 ? 1 : -1);
            engine->setCatchTrack(phase == 1 ? 1 : -1);
            CHECK(engine->send(make(Command::NoteOn, 1, 60, 0, 0.9f)));
            for (int b = 0; b < 200; ++b) {
                if (b == 10) CHECK(engine->send(make(Command::NoteOff, 1, 60)));
                engine->render(block.data(), 256);
                outs[k].insert(outs[k].end(), block.begin(), block.end());
                engine->readScope(scope, 64);
                outs[k].insert(outs[k].end(), scope, scope + 64);
                if (b == 9 || b == 12) CHECK(phase == 1 || (b == 9) == (scope[63] != 0.f)); // the scope shows the sound, then its zeros
            }
        }
        const Engine::Caught caught = engine->lastBars(1, 1);
        outs[k].insert(outs[k].end(), caught.sound.begin(), caught.sound.end());
        outs[k].insert(outs[k].end(), caught.right.begin(), caught.right.end());
        CHECK(!caught.sound.empty());
        skipped[k] = engine->skippedChunksForTests(1);
        engine->setScopeTrack(-1);
        engine->setCatchTrack(-1);
        for (int b = 0; b < 20; ++b) engine->render(block.data(), 256);
        if (k == 0) CHECK(engine->skippedChunksForTests(1) > skipped[k]);
    }
    gSkipSilentTracks = true;
    CHECK(skipped[0] == 0);
    CHECK(sameBits(outs[0], outs[1]));
    if (!sameBits(outs[0], outs[1])) std::printf("  apart from %ld\n", firstApart(outs[0], outs[1]));
}

// The busiest song the same with the skip and without.
void testSongsSkipAlike() {
    std::vector<float> outs[2];
    for (int k = 0; k < 2; ++k) {
        gSkipSilentTracks = k == 0;
        outs[k] = busiest(0, false, 4.0);
    }
    gSkipSilentTracks = true;
    CHECK(anySound(outs[0]));
    CHECK(sameBits(outs[0], outs[1]));
    if (!sameBits(outs[0], outs[1])) std::printf("  busiest: apart from sample %ld\n", firstApart(outs[0], outs[1]));
}
} // namespace

int main(int argc, char** argv) {
    const struct { const char* name; void (*run)(); } tests[] = {
        {"testHeaviestFirst", testHeaviestFirst},
        {"testHandOff", testHandOff},
        {"testStepClockPlaces", testStepClockPlaces},
        {"testBusiestWalksAlike", testBusiestWalksAlike},
        {"testPhazedRests", testPhazedRests},
        {"testPhazedRestsInTheEngine", testPhazedRestsInTheEngine},
        {"testPhazedTablesShared", testPhazedTablesShared},
        {"testConverterSkips", testConverterSkips},
        {"testSoundOnly", testSoundOnly},
        {"testDrumRuns", testDrumRuns},
        {"testDrumRunsInTheSong", testDrumRunsInTheSong},
        {"testExactZeros", testExactZeros},
        {"testEffectsRestAsTheyWould", testEffectsRestAsTheyWould},
        {"testSilentTracksSkipped", testSilentTracksSkipped},
        {"testSilentTrackWakes", testSilentTrackWakes},
        {"testSilentDuckIsHit", testSilentDuckIsHit},
        {"testSilentTrackGoes", testSilentTrackGoes},
        {"testSilentTrackHeardByScope", testSilentTrackHeardByScope},
        {"testSongsSkipAlike", testSongsSkipAlike},
    };
    for (const auto& test : tests) {
        bool wanted = argc < 2;
        for (int i = 1; i < argc; ++i) wanted = wanted || std::strcmp(argv[i], test.name) == 0;
        if (!wanted) continue;
        std::printf("%s\n", test.name);
        test.run();
    }
    if (failures) {
        std::printf("%d speed checks failed\n", failures);
        return 1;
    }
    std::printf("speed tests passed\n");
    return 0;
}
