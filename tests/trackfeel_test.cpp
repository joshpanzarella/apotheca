// A SYNTH TRACK'S FEEL, through the engine (feel_rule.hpp, TrackFeel; owner, 2026-12-05): HUMAN TIME,
// HUMAN LEVEL and LENGTHS for every note of the track, live, as a drum lane's FEEL. A listening synth
// writes down every note it is told to begin and to let go, to the frame; the checks read that.
// The app's side (the gesture on the roll's TEMPO stop, the strip, the song file, undo) is
// tests/trackfeelapp_test.cpp. No framework: each CHECK prints its line on failure.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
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
static const int kHuman = 576; // kHumanTimeMs, in frames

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

struct Sounded {
    long on, off;
    int pitch;
    float velocity;
};

struct Rig {
    std::unique_ptr<Engine> engine{new Engine};
    std::vector<Told> log;
    Rig() {
        log.reserve(200000);
        Command c = make(Command::InstallSynth, 1);
        c.pointer = new Spy(&log);
        CHECK(engine->send(c));
    }
    void send(const Command& c) { CHECK(engine->send(c)); }
    void feel(int time, int level, int lengths, int track = 1) {
        Command c = make(Command::SetTrackFeel, track, time, level);
        c.c = lengths;
        send(c);
    }
    void note(int slot, int step, int pitch, float length, float nudge = 0.f, int ratchet = 0, int bar = 0) {
        Command c = make(Command::SetNote, 1, slot, step, 0.8f);
        c.c = pitch;
        c.d = static_cast<int>(length);
        c.extra = length - static_cast<float>(c.d);
        c.e = ratchet >= 2 ? ratchet : 0;
        c.shift = nudge;
        c.bar = bar;
        send(c);
    }
    void chord(int slot, int step, const std::vector<int>& keys, float length, ChordPlay play) {
        for (std::size_t k = 0; k < keys.size(); ++k) {
            Command c = make(Command::SetNote, 1, slot + static_cast<int>(k), step, 0.8f);
            c.c = keys[k];
            c.d = static_cast<int>(length);
            c.extra = length - static_cast<float>(c.d);
            c.play = play;
            c.play.index = static_cast<std::uint8_t>(k);
            c.play.count = static_cast<std::uint8_t>(keys.size());
            send(c);
        }
    }
    void play() { send(make(Command::Play, 0, 0, 1)); }
    void stop() { send(make(Command::Stop)); }
    void run(long frames, int block = 1000) {
        std::vector<float> out(static_cast<std::size_t>(2 * block));
        for (long left = frames; left > 0; left -= block) engine->render(out.data(), left < block ? static_cast<int>(left) : block);
    }
    std::vector<Sounded> notes() const {
        std::vector<Sounded> all;
        for (const Told& t : log) {
            if (t.on) {
                all.push_back({t.frame, -1, t.pitch, t.velocity});
                continue;
            }
            for (std::size_t i = all.size(); i-- > 0;)
                if ((all[i].pitch == t.pitch || t.pitch < 0) && all[i].off < 0) {
                    all[i].off = t.frame;
                    if (t.pitch >= 0) break;
                }
        }
        return all;
    }
};

// How far a note begun at `on` is from `want` within a bar (-bar/2 .. bar/2).
static long offFrom(long on, long want) {
    long d = (on - want) % kBar;
    if (d > kBar / 2) d -= kBar;
    if (d < -kBar / 2) d += kBar;
    return d;
}

// A song of every kind of note: loose notes on and off the beat, early and late, a ratchet, and
// chords with and without their own effects. `how`: 0 never told, 1 told OFF, 2 turned on and back off.
static std::vector<Told> restSong(int how) {
    Rig rig;
    rig.note(0, 2, 60, 1.f);
    rig.note(1, 4, 62, 2.f, 0.3f);
    rig.note(2, 6, 64, 1.5f, -0.3f);
    rig.note(3, 9, 65, 1.f, 0.f, 3);
    rig.note(4, 0, 67, 1.f, -0.2f);
    rig.chord(8, 11, {48, 52, 55}, 2.f, ChordPlay());
    rig.chord(12, 14, {50, 53, 57}, 1.f, chordPlayOf(kStrumTight, 0, 50, 25, 25));
    if (how == 1) rig.feel(0, 0, 0);
    if (how == 2) {
        rig.feel(100, 100, 100);
        rig.feel(0, 0, 0);
    }
    rig.play();
    rig.run(6L * kBar, 333);
    return rig.log;
}

// OFF is the old path, to the frame and the bit.
static void testAtRest() {
    const std::vector<Told> plain = restSong(0);
    CHECK(plain.size() > 50);
    CHECK(restSong(1) == plain);
    CHECK(restSong(2) == plain);
    CHECK(trackFeelOf(0, 0, 0).atRest() && !trackFeelOf(0, 0, 10).atRest());
    CHECK(trackFeelOf(-5, 400, 50) == trackFeelOf(0, 100, 50)); // held to 0..100
    // A loose note at rest: nothing of a chord's (even one its own play would say, with no count).
    ChordPlay stray = chordPlayOf(kStrumWide, 0, 100, 100, 100);
    CHECK(notePlay(stray, TrackFeel()).atRest());
    CHECK(notePlay(stray, trackFeelOf(10, 0, 0)).time == 10 && notePlay(stray, trackFeelOf(10, 0, 0)).strum == 0);
}

// One loose note on an off step (2) and one on a main beat (4), HUMAN TIME at `percent`, `loops` bars:
// how far each began from its step, a bar each.
static void timeOffsets(int percent, int loops, std::vector<long>& off, std::vector<long>& on, std::vector<Sounded>* all = nullptr) {
    Rig rig;
    rig.note(0, 2, 60, 1.f);
    rig.note(1, 4, 62, 1.f);
    rig.feel(percent, 0, 0);
    rig.play();
    rig.run(static_cast<long>(loops) * kBar + kStep);
    for (const Sounded& s : rig.notes()) {
        if (s.pitch == 60) off.push_back(offFrom(s.on, 2 * kStep));
        if (s.pitch == 62) on.push_back(offFrom(s.on, 4 * kStep));
    }
    if (all) *all = rig.notes();
}

static void testHumanTime() {
    for (int percent : {100, 50, 10}) {
        const int loops = 200;
        std::vector<long> off, on;
        std::vector<Sounded> all;
        timeOffsets(percent, loops, off, on, &all);
        CHECK(off.size() == static_cast<std::size_t>(loops) && on.size() == static_cast<std::size_t>(loops));
        const long most = kHuman * percent / 100, half = most / 2;
        long least = 0, greatest = 0, leastOn = 0, greatestOn = 0;
        double sum = 0.0;
        int same = 0;
        for (std::size_t i = 0; i < off.size(); ++i) {
            CHECK(off[i] >= -most - 1 && off[i] <= most + 1);
            CHECK(on[i] >= -half - 1 && on[i] <= half + 1); // a main beat: half as far
            least = std::min(least, off[i]);
            greatest = std::max(greatest, off[i]);
            leastOn = std::min(leastOn, on[i]);
            greatestOn = std::max(greatestOn, on[i]);
            sum += static_cast<double>(off[i]);
            if (i > 0) same += off[i] == off[i - 1];
        }
        CHECK(least < -0.85 * most && greatest > 0.85 * most);       // it reaches the figure
        CHECK(leastOn < -0.85 * half && greatestOn > 0.85 * half);   // ...the main beat its half
        CHECK(std::fabs(sum / loops) < 0.08 * most + 1.0);           // centred
        CHECK(same <= (percent == 10 ? 8 : 3));                      // fresh every time round (two rolls in 1153 may meet)
        // It ends where it was written to end (as a chord's key): early, a little longer; late, a little shorter.
        for (const Sounded& s : all)
            if (s.off >= 0 && s.pitch == 60) CHECK(std::labs(offFrom(s.off, 3 * kStep)) <= 2);
    }
    // Two loose notes on one step go each their own way.
    {
        Rig rig;
        rig.note(0, 6, 60, 1.f);
        rig.note(1, 6, 64, 1.f);
        rig.feel(100, 0, 0);
        rig.play();
        rig.run(50L * kBar);
        const std::vector<Sounded> n = rig.notes();
        CHECK(n.size() == 100);
        int together = 0;
        long a = -1;
        for (const Sounded& s : n) {
            if (s.pitch == 60) a = s.on;
            else if (a >= 0) together += s.on == a;
        }
        CHECK(together <= 2);
    }
    // The song's first note cannot be early: on step 1 it is at the top the first time, early after.
    {
        Rig rig;
        rig.note(0, 1, 60, 1.f, -0.95f); // nearly a whole step early: on step 1 of the bar
        rig.note(1, 0, 62, 1.f);
        rig.feel(100, 0, 0);
        rig.play();
        rig.run(100L * kBar);
        const std::vector<Sounded> n = rig.notes();
        bool firstFound = false;
        int earlyLater = 0;
        for (const Sounded& s : n) {
            CHECK(s.on >= 0);
            if (s.pitch != 62) continue;
            if (!firstFound) {
                CHECK(s.on >= 0 && s.on <= kHuman / 2 + 1); // at the top, or late
                firstFound = true;
            } else {
                earlyLater += offFrom(s.on, 0) < 0;
            }
        }
        CHECK(firstFound && earlyLater > 25 && earlyLater < 75);
    }
}

static void testHumanLevel() {
    Rig rig;
    rig.note(0, 2, 60, 1.f);
    rig.note(1, 8, 62, 1.f);
    rig.feel(0, 100, 0);
    rig.play();
    rig.run(200L * kBar);
    const std::vector<Sounded> n = rig.notes();
    CHECK(n.size() == 400);
    float least = 1.f, most = 0.f, leastOn = 1.f, mostOn = 0.f;
    for (const Sounded& s : n) {
        CHECK(offFrom(s.on, s.pitch == 60 ? 2 * kStep : 8 * kStep) == 0); // HUMAN LEVEL alone moves nothing in time
        if (s.pitch == 60) least = std::min(least, s.velocity), most = std::max(most, s.velocity);
        else leastOn = std::min(leastOn, s.velocity), mostOn = std::max(mostOn, s.velocity);
    }
    CHECK(least >= 0.8f * 0.85f - 1e-4f && most <= 0.8f * 1.15f + 1e-4f);
    CHECK(least < 0.8f * 0.87f && most > 0.8f * 1.13f);
    CHECK(leastOn >= 0.8f * 0.925f - 1e-4f && mostOn <= 0.8f * 1.075f + 1e-4f); // a main beat: half
    CHECK(leastOn < 0.8f * 0.94f && mostOn > 0.8f * 1.06f);
}

static void testLengths() {
    Rig rig;
    rig.note(0, 0, 60, 2.f);
    rig.note(1, 8, 62, 4.f);
    rig.feel(0, 0, 100);
    rig.play();
    rig.run(200L * kBar);
    const std::vector<Sounded> n = rig.notes();
    CHECK(n.size() == 400);
    long shortest = 4 * kStep, longest = 0;
    for (const Sounded& s : n) {
        const long whole = (s.pitch == 60 ? 2 : 4) * kStep;
        const long held = s.off - s.on;
        CHECK(s.off >= 0 && held <= whole + 1 && held >= whole / 2 - 1); // shorter only, never under half
        CHECK(offFrom(s.on, s.pitch == 60 ? 0 : 8 * kStep) == 0 && s.velocity == 0.8f);
        if (s.pitch == 62) shortest = std::min(shortest, held), longest = std::max(longest, held);
    }
    CHECK(shortest < 4 * kStep * 0.55 && longest > 4 * kStep * 0.95);
}

// Play from the top is the same performance; a bounce's TAKE is another, the same every time.
static std::vector<Told> takeSong(std::uint32_t take, bool twice) {
    Rig rig;
    if (take) rig.engine->setTake(take);
    rig.note(0, 2, 60, 1.f);
    rig.note(1, 5, 64, 2.f, -0.2f);
    rig.chord(4, 9, {48, 52, 55}, 2.f, ChordPlay());
    rig.feel(50, 50, 50);
    rig.play();
    rig.run(4L * kBar);
    if (twice) {
        rig.stop();
        rig.run(kBar);
        rig.log.clear();
        rig.play();
        rig.run(4L * kBar);
        for (Told& t : rig.log) t.frame -= 5L * kBar;
    }
    std::vector<Told> mine;
    for (const Told& t : rig.log)
        if (t.pitch >= 0) mine.push_back(t);
    return mine;
}

static void testTheSamePerformance() {
    const std::vector<Told> first = takeSong(0, false);
    CHECK(first.size() > 20);
    const std::vector<Told> again = takeSong(0, true);
    CHECK(again.size() >= first.size());
    CHECK(std::equal(first.begin(), first.end(), again.begin())); // from the top: the same again
    const std::vector<Told> take1 = takeSong(1, false), take2 = takeSong(2, false);
    CHECK(take1 == takeSong(1, false)); // a take is the same take every time
    CHECK(take1.size() == first.size()); // the same notes, played another way
    // ...the loose notes too, not only the chord: each take moves them its own way.
    const auto loose = [](const std::vector<Told>& all) {
        std::vector<Told> out;
        for (const Told& t : all)
            if (t.pitch == 60 || t.pitch == 64) out.push_back(t);
        return out;
    };
    CHECK(loose(first).size() > 10);
    CHECK(loose(take1) != loose(first) && loose(take2) != loose(first) && loose(take1) != loose(take2));
}

// A chord takes the track's feel for each of the three it has at OFF itself; its own wins.
static void testTheChordsOwnWins() {
    const std::vector<int> keys = {60, 64, 67};
    const auto spread = [&](ChordPlay own, TrackFeel feel, long& least, long& greatest, float& quietest, float& loudest) {
        Rig rig;
        rig.chord(0, 6, keys, 2.f, own);
        rig.feel(feel.time, feel.level, feel.lengths);
        rig.play();
        rig.run(150L * kBar);
        least = greatest = 0;
        quietest = 1.f;
        loudest = 0.f;
        for (const Sounded& s : rig.notes()) {
            const long o = offFrom(s.on, 6 * kStep);
            least = std::min(least, o);
            greatest = std::max(greatest, o);
            quietest = std::min(quietest, s.velocity);
            loudest = std::max(loudest, s.velocity);
        }
    };
    long least, greatest;
    float quietest, loudest;
    // Plain chord, the track at 100: it is moved, and its level spread.
    spread(ChordPlay(), trackFeelOf(100, 100, 0), least, greatest, quietest, loudest);
    CHECK(least < -0.85 * kHuman && greatest > 0.85 * kHuman && greatest <= kHuman + 1);
    CHECK(quietest < 0.8f * 0.88f && loudest > 0.8f * 1.12f);
    // Its own HUMAN TIME 10 wins over the track's 100; its HUMAN LEVEL at OFF takes the track's.
    spread(chordPlayOf(0, 0, 10, 0, 0), trackFeelOf(100, 100, 0), least, greatest, quietest, loudest);
    CHECK(least >= -kHuman / 10 - 1 && greatest <= kHuman / 10 + 1 && greatest > 0);
    CHECK(quietest < 0.8f * 0.88f && loudest > 0.8f * 1.12f);
    // Its own HUMAN LEVEL 10 wins; its time at OFF takes the track's.
    spread(chordPlayOf(0, 0, 0, 10, 0), trackFeelOf(100, 100, 0), least, greatest, quietest, loudest);
    CHECK(least < -0.85 * kHuman && greatest > 0.85 * kHuman);
    CHECK(quietest >= 0.8f * 0.985f - 1e-4f && loudest <= 0.8f * 1.015f + 1e-4f);
    // The track at OFF: the chord as it always was (its own only).
    spread(chordPlayOf(0, 0, 10, 0, 0), TrackFeel(), least, greatest, quietest, loudest);
    CHECK(greatest <= kHuman / 10 + 1 && quietest == 0.8f && loudest == 0.8f);
}

// A loose note's CHANCE and ratchet under the feel: one roll, the ratchet whole or not at all.
static void testChanceAndRatchet() {
    Rig rig;
    rig.note(0, 2, 60, 1.f, 0.f, 3);
    Command c = make(Command::SetNoteChance, 1, 0, 0, 0.5f);
    rig.send(c);
    rig.feel(50, 50, 0);
    rig.play();
    int none = 0, whole = 0;
    for (int bar = 0; bar < 120; ++bar) {
        rig.log.clear();
        rig.run(kBar);
        int on = 0;
        for (const Told& t : rig.log) on += t.on;
        CHECK(on == 0 || on == 3);
        none += on == 0;
        whole += on == 3;
    }
    CHECK(none > 30 && whole > 30);
}

// CLOCK DIVIDE: a track at x2 or /2 takes its feel too, within the figure.
static void testDivided() {
    for (float rate : {2.f, 0.5f}) {
        Rig rig;
        Command d = make(Command::SetTrackDivide, 1);
        d.value = rate;
        rig.send(d);
        rig.note(0, 2, 60, 1.f);
        rig.feel(100, 0, 0);
        rig.play();
        const int bars = 40;
        rig.run(static_cast<long>(bars) * kBar);
        const std::vector<Sounded> n = rig.notes();
        const long stepFrames = static_cast<long>(kStep / rate), cell = 16 * stepFrames;
        CHECK(n.size() >= static_cast<std::size_t>(bars * kBar / cell) - 1);
        int moved = 0;
        for (const Sounded& s : n) {
            long o = (s.on - 2 * stepFrames) % cell;
            if (o > cell / 2) o -= cell;
            if (o < -cell / 2) o += cell;
            CHECK(std::labs(o) <= kHuman + 1);
            moved += o != 0;
        }
        CHECK(moved > static_cast<int>(n.size()) / 2);
    }
}

// Turned while playing, either way: no note is played twice, none is lost.
static void testTurnedWhilePlaying() {
    for (int way = 0; way < 2; ++way) {
        Rig rig;
        for (int s = 0; s < 16; ++s) rig.note(s, s, 60 + s, 0.5f, s % 3 == 0 ? -0.2f : 0.f);
        if (way == 1) rig.feel(100, 0, 0);
        rig.play();
        long done = 0;
        for (int turn = 0; turn < 60; ++turn) { // turned at odd places in the steps
            const long next = done + 3 * kStep + 1777;
            rig.run(next - done, 250);
            done = next;
            rig.feel(turn % 2 == way ? 100 : 0, 0, 0);
        }
        rig.run(kBar - done % kBar + kBar, 250); // to a bar line, and one more
        const long end = done + kBar - done % kBar + kBar, bars = end / kBar;
        long counted = 0; // (the next bar's first note is early: it has begun by the end, and is not counted)
        std::vector<int> each(16, 0);
        for (const Sounded& s : rig.notes())
            if (s.on < end - 2000) ++counted, ++each[static_cast<std::size_t>(s.pitch - 60)];
        CHECK(counted == bars * 16);
        for (int k : each) CHECK(k == bars);
    }
}

// A loose note is not a chord: it counts no strum, so a chord's UP-DOWN goes up, then down, as ever.
static void testLooseNotesCountNoStrum() {
    for (int felt = 0; felt < 2; ++felt) {
        Rig rig;
        const ChordPlay updown = chordPlayOf(kStrumWide, kOrderUpDown, 0, 0, 0);
        rig.chord(0, 0, {60, 64, 67}, 2.f, updown);
        rig.chord(4, 8, {60, 64, 67}, 2.f, updown);
        rig.note(8, 4, 72, 1.f); // (one: two would count two strums, and the chord after them would go down all the same)
        if (felt) rig.feel(0, 50, 0); // (HUMAN LEVEL alone: the notes stay on their steps)
        rig.play();
        rig.run(2L * kBar);
        std::vector<int> order;
        for (const Sounded& s : rig.notes())
            if (s.pitch < 70) order.push_back(s.pitch);
        CHECK((order == std::vector<int>{60, 64, 67, 67, 64, 60, 60, 64, 67, 67, 64, 60}));
    }
}

// A scene move after the step asked ahead (the scene's repeats turned on its last step): what was
// asked is dropped and asked again from the bar that follows now, and what the asking kept is put
// back. Here scene 1's note went ahead (HUMAN TIME on); HUMAN TIME is then turned off, and the bar
// that follows is scene 0's again: its note, not asked for, comes on its own step, and scene 1's not at all.
static void testAskedAgain() {
    Rig rig;
    rig.send(make(Command::SetSceneCount, 0, 2));
    for (int scene = 0; scene < 2; ++scene) {
        Command steps = make(Command::SetSceneSteps, 0, kSteps);
        steps.scene = scene;
        rig.send(steps);
    }
    Command c = make(Command::SetNote, 1, 0, 0, 0.8f); // scene 1: a note on step 1
    c.scene = 1;
    c.c = 70;
    c.d = 1;
    rig.send(c);
    rig.note(0, 0, 60, 1.f); // scene 0: one on step 1 too
    rig.feel(100, 0, 50);
    rig.send(make(Command::Play)); // the song, not the scene alone
    rig.run(kBar - kStep / 2, 250); // half way through scene 0's last step: scene 1's note has been asked for
    rig.feel(0, 0, 50);
    Command again = make(Command::SetSceneRepeats, 0, 2);
    again.scene = 0;
    rig.send(again);
    rig.run(kStep, 250);
    int scene0 = 0, scene1 = 0;
    for (const Sounded& s : rig.notes()) {
        if (s.on < kBar / 2) continue; // (the first time round)
        scene0 += s.pitch == 60 && s.on == kBar;
        scene1 += s.pitch == 70;
    }
    CHECK(scene0 == 1 && scene1 == 0);
}

// A track taken away and another put in plays plain.
static void testCommands() {
    Rig rig;
    CHECK(rig.engine->addSynthTrack(2));
    rig.run(4000);
    rig.feel(100, 100, 100, 2);
    CHECK(rig.engine->removeTrack(2));
    rig.run(4000);
    Command c = make(Command::InstallSynth, 2);
    c.pointer = new Spy(&rig.log);
    rig.send(c);
    c = make(Command::SetNote, 2, 0, 2, 0.8f);
    c.c = 60;
    c.d = 1;
    rig.send(c);
    rig.play();
    rig.run(20L * kBar);
    const std::vector<Sounded> n = rig.notes();
    CHECK(n.size() >= 19);
    for (const Sounded& s : n) CHECK(offFrom(s.on, 2 * kStep) == 0 && s.velocity == 0.8f && s.off - s.on == kStep);
    // A track that is not there: nothing happens.
    rig.send(make(Command::SetTrackFeel, 99, 100, 100));
    rig.send(make(Command::SetTrackFeel, -1, 100, 100));
    rig.run(kBar);
}

int main(int argc, char** argv) {
    struct Named { const char* name; void (*run)(); };
    const Named all[] = {
        {"testAtRest", testAtRest}, {"testHumanTime", testHumanTime}, {"testHumanLevel", testHumanLevel}, {"testLengths", testLengths},
        {"testTheSamePerformance", testTheSamePerformance}, {"testTheChordsOwnWins", testTheChordsOwnWins}, {"testChanceAndRatchet", testChanceAndRatchet},
        {"testDivided", testDivided}, {"testLooseNotesCountNoStrum", testLooseNotesCountNoStrum}, {"testAskedAgain", testAskedAgain}, {"testTurnedWhilePlaying", testTurnedWhilePlaying}, {"testCommands", testCommands},
    };
    for (const Named& t : all) {
        bool wanted = argc < 2;
        for (int i = 1; i < argc; ++i) wanted = wanted || std::strcmp(argv[i], t.name) == 0;
        if (!wanted) continue;
        const int before = failures;
        t.run();
        if (failures != before) std::printf("  (in %s)\n", t.name);
    }
    if (failures == 0) std::printf("trackfeel_test: all passed\n");
    return failures == 0 ? 0 : 1;
}
