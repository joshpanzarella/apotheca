// DICE: melody dice on a synth track's notes, through the engine (dice_rule.hpp, dice_loop.hpp;
// docs/plans/marbles-plan.md). A listening synth writes down every note it is told to begin and to let go,
// to the frame; the checks read that. The app's side (the mixer card's DICE page, the song file, undo) is
// tests/diceapp_test.cpp. No framework: each CHECK prints its line on failure.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <vector>

#include "apotheca/engine.hpp"

using namespace apotheca;

static int failures = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);    \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

static const int kStep = 6000; // frames in one step at 120 BPM and 48 kHz
static const int kBar = 16 * kStep;

// The scales the tests use, twelve bits above the key (as app/scales.hpp has them).
static const unsigned kMajor = (1u << 0) | (1u << 2) | (1u << 4) | (1u << 5) | (1u << 7) | (1u << 9) | (1u << 11);
static const unsigned kMinor = (1u << 0) | (1u << 2) | (1u << 3) | (1u << 5) | (1u << 7) | (1u << 8) | (1u << 10);
static const unsigned kBlues = (1u << 0) | (1u << 3) | (1u << 5) | (1u << 6) | (1u << 7) | (1u << 10);
static const unsigned kLocrian = (1u << 0) | (1u << 1) | (1u << 3) | (1u << 5) | (1u << 6) | (1u << 8) | (1u << 10);

struct Told {
    long frame;
    int pitch; // -1: every note let go at once
    bool on;
    float velocity;
    bool operator==(const Told& o) const { return frame == o.frame && pitch == o.pitch && on == o.on && velocity == o.velocity; }
};
struct Spy : Instrument {
    std::vector<Told>* log;
    long frame = 0;
    explicit Spy(std::vector<Told>* to) : log(to) {}
    void prepare(float) override {}
    void selectPreset(int) override {}
    void setSetting(int, int) override {}
    void setMacro(int, float) override {}
    void noteOn(int note, float velocity) override { log->push_back({frame, note, true, velocity}); }
    void noteOnFrom(int note, float velocity, int, float) override { log->push_back({frame, note, true, velocity}); }
    void noteOff(int note) override { log->push_back({frame, note, false, 0.f}); }
    void allNotesOff() override { log->push_back({frame, -1, false, 0.f}); }
    void render(float* left, float* right, int frames) override {
        for (int i = 0; i < frames; ++i) left[i] = right[i] = 0.f;
        frame += frames;
    }
};

static Command make(Command::Type type, int track = 0, int a = 0, int b = 0, float value = 0.f) {
    Command c;
    c.type = type;
    c.track = track;
    c.a = a;
    c.b = b;
    c.value = value;
    return c;
}

struct Rig {
    std::unique_ptr<Engine> engine{new Engine};
    std::vector<Told> log;
    int t = 1; // the track its synth is on
    explicit Rig(int track = 1) : t(track) {
        log.reserve(100000);
        install();
    }
    void install() {
        Command c = make(Command::InstallSynth, t);
        c.pointer = new Spy(&log);
        CHECK(engine->send(c));
    }
    void send(const Command& c) { CHECK(engine->send(c)); }
    void dice(int spread, int bias = 0, int steps = kDiceScale, int dejaVu = 0, int length = kDiceUsualLength, int seed = 0, int track = -1) {
        Command c = make(Command::SetNoteDice, track == -1 ? t : track, spread, bias, static_cast<float>(seed));
        c.c = steps;
        c.d = dejaVu;
        c.e = length;
        send(c);
    }
    void scale(int key, unsigned mask) { send(make(Command::SetSongScale, 0, key, static_cast<int>(mask))); }
    void note(int slot, int step, int pitch, float length, float nudge = 0.f, int ratchet = 0) {
        Command c = make(Command::SetNote, t, slot, step, 0.8f);
        c.c = pitch;
        c.d = static_cast<int>(length);
        c.extra = length - static_cast<float>(c.d);
        c.e = ratchet >= 2 ? ratchet : 0;
        c.shift = nudge;
        send(c);
    }
    void chord(int slot, int step, const std::vector<int>& keys, float length, ChordPlay play) {
        for (std::size_t k = 0; k < keys.size(); ++k) {
            Command c = make(Command::SetNote, t, slot + static_cast<int>(k), step, 0.8f);
            c.c = keys[k];
            c.d = static_cast<int>(length);
            c.extra = length - static_cast<float>(c.d);
            c.play = play;
            c.play.index = static_cast<std::uint8_t>(k);
            c.play.count = static_cast<std::uint8_t>(keys.size());
            send(c);
        }
    }
    // A note on every step of the bar, each `pitch`.
    void everyStep(int pitch, float length = 0.5f) {
        for (int s = 0; s < kSteps; ++s) note(s, s, pitch, length);
    }
    void glideFrom(int kind) { send(make(Command::SetGlideFrom, t, kind)); }
    void divide(float rate) {
        Command d = make(Command::SetTrackDivide, t);
        d.value = rate;
        send(d);
    }
    void play() { send(make(Command::Play, 0, 0, 1)); }
    void run(long frames, int block = 1000) {
        std::vector<float> out(static_cast<std::size_t>(2 * block));
        for (long left = frames; left > 0; left -= block) engine->render(out.data(), left < block ? static_cast<int>(left) : block);
    }
    // The keys begun, in order.
    std::vector<int> pitches() const {
        std::vector<int> all;
        for (const Told& t : log)
            if (t.on) all.push_back(t.pitch);
        return all;
    }
    // The keys begun, by the frame they began on.
    std::map<long, std::vector<int>> byFrame() const {
        std::map<long, std::vector<int>> all;
        for (const Told& t : log)
            if (t.on) all[t.frame].push_back(t.pitch);
        for (auto& f : all) std::sort(f.second.begin(), f.second.end());
        return all;
    }
};

// Where a key is among those let in, counted from KEY's lowest (so two keys' places differ by the keys let in
// between them).
static int placeOf(int pitch, int key, unsigned allowed) {
    int n = 0;
    for (int p = 0; p < pitch; ++p) n += diceLets(p, key, allowed) ? 1 : 0;
    return n;
}

// ---- the rule ----------------------------------------------------------------------------------

static void testRule() {
    std::uint8_t w[12];
    // C major: the root, the fifth, the third, the pentatonic's second and sixth, then the fourth and seventh.
    diceWeights(kMajor, w);
    CHECK(w[0] == 255 && w[7] == 192 && w[4] == 128 && w[2] == 96 && w[9] == 96 && w[5] == 80 && w[11] == 80);
    CHECK(w[1] == 8 && w[3] == 8 && w[6] == 8 && w[8] == 8 && w[10] == 8);
    CHECK(diceAllowed(kMajor, kDiceAll) == 0xFFFu);
    CHECK(diceAllowed(kMajor, kDiceScale) == kMajor);
    CHECK(diceAllowed(kMajor, kDiceFive) == ((1u << 0) | (1u << 2) | (1u << 4) | (1u << 7) | (1u << 9))); // the major pentatonic
    CHECK(diceAllowed(kMajor, kDiceThree) == ((1u << 0) | (1u << 4) | (1u << 7)));
    CHECK(diceAllowed(kMajor, kDiceRootFifth) == ((1u << 0) | (1u << 7)));
    CHECK(diceAllowed(kMajor, kDiceRoot) == 1u);
    // A minor scale: its pentatonic is the minor one, its triad minor.
    CHECK(diceAllowed(kMinor, kDiceFive) == ((1u << 0) | (1u << 3) | (1u << 5) | (1u << 7) | (1u << 10)));
    CHECK(diceAllowed(kMinor, kDiceThree) == ((1u << 0) | (1u << 3) | (1u << 7)));
    CHECK(diceAllowed(kMinor, kDiceScale) == kMinor);
    // The blues: its flat fifth is in the scale, not in its pentatonic.
    CHECK(diceAllowed(kBlues, kDiceFive) == ((1u << 0) | (1u << 3) | (1u << 5) | (1u << 7) | (1u << 10)));
    CHECK(diceAllowed(kBlues, kDiceScale) == kBlues);
    // No fifth: the flat one stands for it.
    CHECK(diceAllowed(kLocrian, kDiceRootFifth) == ((1u << 0) | (1u << 6)));
    // CHROMATIC (all twelve, or none told): SCALE lets every key in; the rest as the major scale's.
    CHECK(diceAllowed(0xFFFu, kDiceScale) == 0xFFFu && diceAllowed(0u, kDiceScale) == 0xFFFu);
    CHECK(diceAllowed(0xFFFu, kDiceThree) == ((1u << 0) | (1u << 4) | (1u << 7)));
    CHECK(diceAllowedCount(kMajor) == 7 && diceAllowedCount(1u) == 1);
    // Every scale and STEPS lets the root in, and fewer keys as STEPS goes on.
    for (unsigned mask : {kMajor, kMinor, kBlues, kLocrian, 0xFFFu, 0x891u})
        for (int steps = 0; steps < kDiceStepsKinds; ++steps) {
            const unsigned a = diceAllowed(mask, steps);
            CHECK((a & 1u) != 0u);
            if (steps > 0) CHECK((a & ~diceAllowed(mask, steps - 1)) == 0u);
        }

    // The move: to the nearest key let in (the lower on a tie), then that many keys let in.
    const unsigned triad = diceAllowed(kMajor, kDiceThree); // C E G
    CHECK(diceMove(60, 0, triad, 0) == 60);
    CHECK(diceMove(62, 0, triad, 0) == 60); // D: as near C as E, the lower
    CHECK(diceMove(63, 0, triad, 0) == 64);
    CHECK(diceMove(66, 0, triad, 0) == 67);
    CHECK(diceMove(60, 0, triad, 1) == 64 && diceMove(60, 0, triad, 2) == 67 && diceMove(60, 0, triad, 3) == 72);
    CHECK(diceMove(60, 0, triad, -1) == 55 && diceMove(60, 0, triad, -3) == 48);
    CHECK(diceMove(61, 0, triad, -1) == 55); // C# goes to C, then one down
    CHECK(diceMove(60, 2, diceAllowed(kMinor, kDiceRoot), 0) == 62); // D minor's root: D is the nearest
    CHECK(diceMove(60, 0, 0xFFFu, 5) == 65);
    // At the ends of the keys it stops at the last one let in.
    CHECK(diceMove(126, 0, triad, 5) == 127); // F#: G is the nearest, and nothing is let in above it
    CHECK(diceMove(2, 0, triad, -9) == 0);
    CHECK(diceMove(127, 0, 1u, 0) == 120 && diceMove(0, 0, 1u, -1) == 0);

    // The values from outside are held to their ranges.
    const NoteDice wild = noteDiceOf(400, -300, 9, -1, 99, 100000);
    CHECK(wild.spread == 100 && wild.bias == -100 && wild.steps == kDiceScale && wild.dejaVu == 0 && wild.length == 16 && wild.seed == 65535);
    CHECK(noteDiceOf(0, 0, kDiceScale, 0, 8, 0).usual() && noteDiceOf(0, 0, kDiceScale, 0, 8, 0).atRest());
    CHECK(!noteDiceOf(0, 0, kDiceScale, 0, 8, 1).usual() && noteDiceOf(0, 0, kDiceScale, 0, 8, 1).atRest());
    CHECK(!noteDiceOf(10, 0, kDiceScale, 0, 8, 0).atRest());
    CHECK(std::strcmp(diceStepsName(kDiceThree), "3 NOTES") == 0 && std::strcmp(diceStepsName(77), "SCALE") == 0);

    // The shape: a narrow bell at BIAS for a small SPREAD; the two ends only at 100; BIAS leans it.
    int ends = 0, high = 0, near = 0, low = 0;
    for (int i = 0; i < 1000; ++i) {
        const float u = (static_cast<float>(i) + 0.5f) / 1000.f;
        const float coin = diceShape(u, 100, 0);
        ends += coin < 0.01f || coin > 0.99f;
        high += coin > 0.5f;
        const float bell = diceShape(u, 10, 0);
        near += std::fabs(bell - 0.5f) < 0.15f;
        CHECK(bell >= 0.f && bell < 1.f);
        low += diceShape(u, 50, -100) < 0.5f;
    }
    CHECK(ends == 1000 && high > 450 && high < 550);
    CHECK(near > 950);
    CHECK(low > 800);
    CHECK(std::fabs(diceShape(0.5f, 50, 0) - 0.5f) < 0.02f);
    CHECK(diceShape(0.9f, 50, 0) > diceShape(0.6f, 50, 0)); // it rises with the roll
    // As keys let in: an octave of them at the most either way.
    CHECK(diceBy(0.5f, 7) == 0 && diceBy(0.f, 7) == -7 && diceBy(0.999999f, 7) == 7 && diceBy(0.6f, 7) == 1);
    CHECK(diceBy(0.f, 1) == -1 && diceBy(0.999999f, 3) == 3);
}

// ---- in the engine -------------------------------------------------------------------------------

// A song of every kind of note (as trackfeel_test's): loose notes on and off the beat, early and late, a ratchet,
// and chords with and without their own effects. `how`: 0 never told, 1 told every setting but SPREAD (OFF) and a
// scale, 2 turned on and back off, 3 a scale only.
static std::vector<Told> restSong(int how) {
    Rig rig;
    rig.note(0, 2, 60, 1.f);
    rig.note(1, 4, 62, 2.f, 0.3f);
    rig.note(2, 6, 64, 1.5f, -0.3f);
    rig.note(3, 9, 65, 1.f, 0.f, 3);
    rig.note(4, 0, 67, 1.f, -0.2f);
    rig.chord(8, 11, {48, 52, 55}, 2.f, ChordPlay());
    rig.chord(12, 14, {50, 53, 57}, 1.f, chordPlayOf(kStrumTight, 0, 50, 25, 25));
    if (how == 1) {
        rig.scale(9, kMinor);
        rig.dice(0, 50, kDiceRoot, 50, 3, 77);
    }
    if (how == 2) {
        rig.dice(100, 0, kDiceRoot);
        rig.dice(0);
    }
    if (how == 3) rig.scale(2, kBlues);
    rig.play();
    rig.run(6L * kBar, 333);
    return rig.log;
}

// SPREAD OFF is the old path, to the frame and the bit, whatever else is set.
static void testAtRest() {
    const std::vector<Told> plain = restSong(0);
    CHECK(plain.size() > 50);
    CHECK(restSong(1) == plain);
    CHECK(restSong(2) == plain);
    CHECK(restSong(3) == plain);
}

// Every key played is in the song's scale, within an octave of the key written, and they are many.
static void testInScale() {
    Rig rig;
    rig.scale(9, kMinor); // A minor
    rig.everyStep(60);
    rig.dice(50);
    rig.play();
    rig.run(8L * kBar);
    const std::vector<int> keys = rig.pitches();
    CHECK(keys.size() == 128);
    std::set<int> seen;
    for (int k : keys) {
        CHECK(diceLets(k, 9, kMinor));
        CHECK(k >= 48 && k <= 72);
        seen.insert(k);
    }
    CHECK(seen.size() >= 8);
    // On the steps they were written on, as long as written.
    const auto frames = rig.byFrame();
    CHECK(frames.size() == 128);
    for (const auto& f : frames) CHECK(f.first % kStep == 0 && f.second.size() == 1);
}

// Each STEPS lets in its keys only.
static void testStepsLetIn() {
    for (int steps = 0; steps < kDiceStepsKinds; ++steps) {
        Rig rig;
        rig.scale(9, kMinor);
        rig.everyStep(60);
        rig.dice(75, 0, steps);
        rig.play();
        rig.run(4L * kBar);
        const unsigned allowed = diceAllowed(kMinor, steps);
        std::set<int> seen;
        for (int k : rig.pitches()) {
            CHECK(diceLets(k, 9, allowed));
            seen.insert(k);
        }
        CHECK(rig.pitches().size() == 64);
        if (steps == kDiceRoot) CHECK(seen.size() <= 3 && seen.size() >= 2); // A below, at, above 57
        if (steps == kDiceScale) CHECK(seen.size() >= 6);
    }
}

// A chord moves as one: each step's keys are the same number of keys let in apart as the chord written.
static void testChordMovesTogether() {
    for (int effects = 0; effects < 2; ++effects) {
        Rig rig;
        rig.scale(0, kMajor);
        const ChordPlay play = effects ? chordPlayOf(kStrumOff, 0, 0, 50, 0) : ChordPlay(); // HUMAN LEVEL: by startChordNote
        for (int s = 0; s < kSteps; ++s) rig.chord(s * 3, s, {60, 64, 67}, 0.5f, play);
        rig.dice(50, 0, kDiceThree);
        rig.play();
        rig.run(6L * kBar);
        const unsigned allowed = diceAllowed(kMajor, kDiceThree);
        const auto frames = rig.byFrame();
        CHECK(frames.size() == 96);
        std::set<int> lows;
        for (const auto& f : frames) {
            CHECK(f.second.size() == 3);
            if (f.second.size() != 3) continue;
            const int p0 = placeOf(f.second[0], 0, allowed);
            CHECK(placeOf(f.second[1], 0, allowed) == p0 + 1 && placeOf(f.second[2], 0, allowed) == p0 + 2);
            lows.insert(f.second[0]);
        }
        CHECK(lows.size() >= 4);
    }
}

// DEJA VU: at 50 the last LENGTH rolls go round, the same every time; at 0 they never do; at 100 the loop is jumped
// about in, its keys only.
static void testDejaVu() {
    std::vector<int> looped;
    for (int length : {4, 5, 16}) {
        Rig rig;
        rig.scale(0, kMajor);
        rig.everyStep(60);
        rig.dice(50, 0, kDiceScale, 50, length, 3);
        rig.play();
        rig.run(8L * kBar);
        const std::vector<int> keys = rig.pitches();
        CHECK(keys.size() == 128);
        for (std::size_t i = 0; i + length < keys.size(); ++i) CHECK(keys[i] == keys[i + length]);
        if (length == 4) looped = keys;
        std::set<int> seen(keys.begin(), keys.end());
        CHECK(seen.size() >= 2);
    }
    { // OFF: new every time
        Rig rig;
        rig.scale(0, kMajor);
        rig.everyStep(60);
        rig.dice(50, 0, kDiceScale, 0, 4, 3);
        rig.play();
        rig.run(8L * kBar);
        const std::vector<int> keys = rig.pitches();
        int same = 0;
        for (std::size_t i = 0; i + 4 < keys.size(); ++i) same += keys[i] == keys[i + 4];
        CHECK(same < static_cast<int>(keys.size()) / 2);
    }
    { // 100: jumps about the same loop, never a key it does not have
        Rig rig;
        rig.scale(0, kMajor);
        rig.everyStep(60);
        rig.dice(50, 0, kDiceScale, 100, 4, 3);
        rig.play();
        rig.run(8L * kBar);
        const std::set<int> loop(looped.begin(), looped.begin() + 4);
        const std::vector<int> keys = rig.pitches();
        int same = 0;
        for (std::size_t i = 0; i < keys.size(); ++i) {
            CHECK(loop.count(keys[i]) == 1);
            if (i + 4 < keys.size()) same += keys[i] == keys[i + 4];
        }
        CHECK(same < static_cast<int>(keys.size()) - 4); // (not going round in order)
    }
}

// Play from the top plays the same notes again; another seed, or a bounce's other TAKE, others; take 0 is the song.
// (`plain`: a note on every step and nothing else, and only the keys given back: no other roll can change them.)
static std::vector<int> seeded(int seed, int take, int block = 1000, bool playTwice = false, bool plain = false) {
    Rig rig;
    if (take >= 0) rig.engine->setTake(static_cast<std::uint32_t>(take));
    rig.scale(0, kMajor);
    rig.everyStep(60);
    if (!plain) {
        rig.note(16, 3, 64, 0.5f, -0.3f); // an early one, asked ahead
        rig.chord(20, 8, {60, 64, 67}, 1.f, chordPlayOf(kStrumTight, 0, 50, 0, 0)); // a strummed chord with HUMAN TIME
    }
    rig.dice(50, 25, kDiceScale, 25, 8, seed);
    if (playTwice) {
        rig.play();
        rig.run(3L * kBar + 777, block);
        rig.send(make(Command::Stop));
        rig.run(kBar, block);
        rig.log.clear();
    }
    rig.play();
    rig.run(6L * kBar, block);
    if (plain) return rig.pitches();
    std::vector<int> out;
    for (const Told& t : rig.log) {
        if (!t.on) continue;
        out.push_back(static_cast<int>(t.frame - rig.log.front().frame));
        out.push_back(t.pitch);
    }
    return out;
}
static void testTheSamePerformance() {
    const std::vector<int> a = seeded(5, -1);
    CHECK(a.size() > 200);
    CHECK(seeded(5, -1) == a);
    CHECK(seeded(5, -1, 64) == a);  // however it is cut into blocks
    CHECK(seeded(5, -1, 333) == a);
    CHECK(seeded(5, -1, 1000, true) == a); // Play again
    CHECK(seeded(5, 0) == a);       // take 0 is the live song
    const std::vector<int> keys = seeded(5, -1, 1000, false, true);
    CHECK(keys.size() == 96);
    CHECK(seeded(5, 0, 1000, false, true) == keys);
    CHECK(seeded(5, 3, 1000, false, true) != keys); // another take, other rolls
    CHECK(seeded(5, 3, 1000, false, true) == seeded(5, 3, 1000, false, true));
    CHECK(seeded(6, -1, 1000, false, true) != keys); // another seed, other rolls
    // The seed alone says the rolls, not the track's number: a track moved (one put in before it) plays the same.
    for (int track : {1, 4}) {
        Rig rig(track);
        rig.scale(0, kMajor);
        rig.everyStep(60);
        rig.dice(50, 25, kDiceScale, 25, 8, 5);
        rig.play();
        rig.run(6L * kBar);
        CHECK(rig.pitches() == keys);
    }
}

// One roll a step, however the step is asked: an early note asked ahead and one on time move by as many keys let
// in; a PAIRED track (each step gone through twice) plays the keys a TOP one does.
static void testOneRollAStep() {
    for (float rate : {1.f, 2.f, 0.5f}) { // (a divided track's too: its own steps, asked ahead its own way)
        Rig rig;
        rig.scale(0, kMajor);
        if (rate != 1.f) rig.divide(rate);
        for (int s = 0; s < kSteps; s += 2) { // (the even steps: a x2 track asks ahead only those)
            rig.note(s, s, 60, 0.5f, -0.25f); // C, early
            rig.note(s + 1, s, 64, 0.5f);     // E, on time: two keys of the scale above
        }
        rig.dice(50);
        rig.play();
        rig.run(8L * kBar);
        const long step = static_cast<long>(kStep / rate);
        const auto frames = rig.byFrame();
        int pairs = 0;
        for (const auto& f : frames) {
            if (f.first % step != 0 || f.first == 0) continue; // the ones on time (the very first step's early note is at the top)
            const auto early = frames.find(f.first - step / 4);
            CHECK(early != frames.end());
            if (early == frames.end()) continue;
            CHECK(placeOf(f.second[0], 0, kMajor) == placeOf(early->second[0], 0, kMajor) + 2);
            ++pairs;
        }
        CHECK(pairs >= static_cast<int>(64 * rate) - 2);
    }

    for (float rate : {1.f, 2.f, 0.5f}) {
        std::vector<int> keys[2];
        for (int paired = 0; paired < 2; ++paired) {
            Rig r;
            r.scale(0, kMajor);
            if (rate != 1.f) r.divide(rate);
            r.everyStep(60, 0.4f);
            r.note(16, 6, 64, 0.4f, -0.3f); // (on an even step: a x2 track asks it ahead with two steps due)
            r.chord(17, 10, {60, 64, 67}, 0.5f, chordPlayOf(kStrumTight, 0, 50, 0, 0));
            r.glideFrom(paired ? kFromPaired : kFromTop);
            r.dice(75, 0, kDiceScale, 0, 8, 11);
            r.play();
            r.run(6L * kBar);
            keys[paired] = r.pitches();
        }
        CHECK(keys[0].size() > 40);
        CHECK(keys[0] == keys[1]);
    }
}

// A divided track rolls on its own steps: in the scale, looping at DEJA VU 50.
static void testDivided() {
    for (float rate : {2.f, 0.5f}) {
        Rig rig;
        rig.scale(9, kMinor);
        rig.divide(rate);
        rig.everyStep(60, 0.4f);
        rig.dice(50, 0, kDiceScale, 50, 4, 2);
        rig.play();
        rig.run(8L * kBar);
        const std::vector<int> keys = rig.pitches();
        CHECK(keys.size() >= static_cast<std::size_t>(rate * 128) - 2);
        for (std::size_t i = 0; i < keys.size(); ++i) {
            CHECK(diceLets(keys[i], 9, kMinor));
            if (i + 4 < keys.size()) CHECK(keys[i] == keys[i + 4]);
        }
    }
}

// Another seed while playing starts the loop again from it: the notes after are a song's that began with it.
static void testNewSeed() {
    Rig fresh;
    fresh.scale(0, kMajor);
    fresh.everyStep(60);
    fresh.dice(75, 0, kDiceScale, 0, 8, 9);
    fresh.play();
    fresh.run(2L * kBar);
    const std::vector<int> want = fresh.pitches();

    Rig rig;
    rig.scale(0, kMajor);
    rig.everyStep(60);
    rig.dice(75, 0, kDiceScale, 0, 8, 1);
    rig.play();
    rig.run(2L * kBar + kStep / 2);
    const std::size_t before = rig.pitches().size();
    rig.dice(75, 0, kDiceScale, 0, 8, 9);
    rig.run(2L * kBar);
    const std::vector<int> keys = rig.pitches();
    CHECK(keys.size() > before + 20);
    for (std::size_t i = before; i < keys.size() && i - before < want.size(); ++i) CHECK(keys[i] == want[i - before]);
    // Turned while playing, nothing else is lost or doubled: one key a step.
    for (const auto& f : rig.byFrame()) CHECK(f.second.size() == 1);
}

// Notes played by hand are never rolled; a track taken away forgets its dice; commands for no track are dropped.
static void testHandsAndCommands() {
    Rig rig;
    rig.scale(0, kMajor);
    rig.dice(100, 0, kDiceRoot);
    rig.send(make(Command::NoteOn, 1, 61, 0, 0.8f));
    rig.run(2000);
    CHECK(rig.pitches() == std::vector<int>{61});

    rig.dice(100, 0, kDiceRoot, 0, 8, 0, 99); // no such track: nothing
    rig.dice(100, 0, kDiceRoot, 0, 8, 0, -1);
    rig.send(make(Command::SetSongScale, 0, -15, 0)); // any KEY, as 0..11; no keys: CHROMATIC
    rig.send(make(Command::RemoveInstrument, 1)); // (as removeTrack sends it: the rig's synth was put in by hand)
    rig.run(48000);
    rig.log.clear();
    rig.install();
    rig.everyStep(61);
    rig.play();
    rig.run(2L * kBar);
    const std::vector<int> keys = rig.pitches();
    CHECK(keys.size() == 32);
    for (int k : keys) CHECK(k == 61);
}

int main(int argc, char** argv) {
    struct Named { const char* name; void (*run)(); };
    const Named all[] = {
        {"testRule", testRule}, {"testAtRest", testAtRest}, {"testInScale", testInScale}, {"testStepsLetIn", testStepsLetIn},
        {"testChordMovesTogether", testChordMovesTogether}, {"testDejaVu", testDejaVu}, {"testTheSamePerformance", testTheSamePerformance},
        {"testOneRollAStep", testOneRollAStep}, {"testDivided", testDivided}, {"testNewSeed", testNewSeed}, {"testHandsAndCommands", testHandsAndCommands},
    };
    for (const Named& t : all) {
        bool wanted = argc < 2;
        for (int i = 1; i < argc; ++i) wanted = wanted || std::strcmp(argv[i], t.name) == 0;
        if (!wanted) continue;
        const int before = failures;
        t.run();
        if (failures != before) std::printf("  (in %s)\n", t.name);
    }
    if (failures == 0) std::printf("dice_test: all passed\n");
    return failures == 0 ? 0 : 1;
}
