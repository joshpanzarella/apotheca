// CHORD EFFECTS in the app: the gesture on the piano roll (hold X on a chord: up / down pick
// one of seven, left / right set it), the strip, the dice, the song file, undo, swap, break,
// drag, NEXT SCENE, a scene copied, and that the engine plays what the roll holds. The engine's
// side is tests/chordfx_test.cpp.

#include <SDL.h>
#include <unistd.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "apotheca/engine.hpp"
#include "app.hpp"
#include "canvas.hpp"
#include "chord_effects.hpp"
#include "chords.hpp"
#include "note_marks.hpp"
#include "song_file.hpp"
#include "temp_folder.hpp"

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

const int kStep = 6000, kBar = 16 * kStep; // at 120 BPM, 48 kHz
const int kTight = 432;                   // kStrumMs, in frames

// A synth that makes no sound and writes down the notes it is told to begin.
struct Began {
    long frame;
    int pitch;
    float velocity;
};
struct Spy : Instrument {
    std::vector<Began>* log;
    long frame = 0;
    explicit Spy(std::vector<Began>* to) : log(to) {}
    void prepare(float) override {}
    void selectPreset(int) override {}
    void setSetting(int, int) override {}
    void setMacro(int, float) override {}
    void noteOn(int note, float velocity) override { log->push_back({frame, note, velocity}); }
    void noteOff(int) override {}
    void allNotesOff() override {}
    void render(float* left, float* right, int frames) override {
        for (int i = 0; i < frames; ++i) left[i] = right[i] = 0.f;
        frame += frames;
    }
};

// Keyboard stand-ins (see app/input.cpp).
const SDL_Keycode A = SDLK_x, B = SDLK_z, X = SDLK_s, Y = SDLK_a;
const SDL_Keycode L1 = SDLK_q, R1 = SDLK_w, L2 = SDLK_1, R2 = SDLK_2, SELECT = SDLK_BACKSPACE;
const SDL_Keycode UP = SDLK_UP, DOWN = SDLK_DOWN, LEFT = SDLK_LEFT, RIGHT = SDLK_RIGHT;
const SDL_Keycode STICK_LEFT = SDLK_j, STICK_RIGHT = SDLK_l, STICK_UP = SDLK_i, STICK_DOWN = SDLK_k;

struct Rig {
    std::unique_ptr<Engine> engine{new Engine};
    Input input;
    App app{*engine};
    Uint32 clock = 1000;
    std::vector<Began> log;
    Spy* spy = nullptr;

    void key(SDL_Keycode code, bool down) {
        SDL_Event event = {};
        event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        event.key.keysym.sym = code;
        ButtonEvent press;
        if (input.handle(event, press)) app.onButton(press, input);
    }
    void tap(SDL_Keycode code, int times = 1) { for (int i = 0; i < times; ++i) { key(code, true); key(code, false); } }
    void frames(int count) { for (int i = 0; i < count; ++i) { clock += 16; app.update(input, clock); } }
    void render(long audioFrames) {
        std::vector<float> out(2 * 1000);
        for (; audioFrames > 0; audioFrames -= 1000) engine->render(out.data(), audioFrames < 1000 ? static_cast<int>(audioFrames) : 1000);
    }
    Project& project() { return app.project(); }
    NotePattern& pattern(int scene = 0, int bar = 0) { return project().tracks[1].notes[scene][bar]; }
    // A synth track (track 2) with the piano roll showing.
    void roll() {
        CHECK(app.session().addTrack(TrackKind::Fm6));
        project().track = 1;
        app.session().view = View::Pattern;
        frames(2);
        render(2000);
    }
    // The synth on track 2 taken out of the engine, and one that only listens put there.
    void listen() {
        log.reserve(100000);
        frames(2);
        render(2000);
        Command c;
        c.type = Command::RemoveInstrument;
        c.track = 1;
        CHECK(engine->send(c));
        render(1000);
        spy = new Spy(&log);
        c.type = Command::InstallSynth;
        c.pointer = spy;
        CHECK(engine->send(c));
        render(1000);
        engine->collectGarbage();
        app.session().sendNotePattern(1, 0); // (taking the synth out emptied the engine's patterns)
        frames(1);
        render(1000);
    }
    // One bar of the song from the top: the notes begun, their frames counted from Play.
    std::vector<Began> playBar(long audioFrames = kBar - 2000, bool song = false) {
        frames(2);
        render(2000);
        log.clear();
        const long began = spy->frame;
        app.session().togglePlay(song);
        frames(1);
        render(audioFrames);
        app.session().togglePlay(song);
        frames(1);
        render(2000);
        std::vector<Began> heard = log;
        for (Began& b : heard) b.frame -= began;
        return heard;
    }
    // A chord of the built-in pack in the first bar, and the cursor on its root.
    ChordEvent& chord(int slot, int root, int step, float length = 4.f) {
        pattern().chords[slot] = makeChord(builtInPack().chords[0], root, step, length, 0.7f, 0);
        app.session().sendNoteBar(1, 0, 0);
        app.notes().moveCursorTo(root, step);
        return pattern().chords[slot];
    }
};

bool samePlay(const ChordPlay& a, const ChordPlay& b) { return std::memcmp(&a, &b, sizeof a) == 0; }

// ---- the list, a click, the words (chord_effects.hpp) ----------------------------------------------

void testTheList() {
    const char* names[] = {"RATCHET", "GLIDE", "STRUM", "ORDER", "HUMAN TIME", "HUMAN LEVEL", "LENGTHS"};
    CHECK(kChordEffects == 7 && kFxRatchet == 0 && kFxGlide == 1 && kFxStrum == 2 && kFxOrder == 3 && kFxTime == 4 && kFxLevel == 5 && kFxLengths == 6);
    for (int e = 0; e < kChordEffects; ++e) CHECK(std::string(chordEffectName(e)) == names[e]);
    CHECK(std::string(chordEffectName(-1)) == "RATCHET" && std::string(chordEffectName(7)) == "RATCHET");

    ChordEvent c = makeChord(builtInPack().chords[0], 60, 0, 4.f, 0.7f, 0);
    char text[32];
    const auto value = [&](int effect) {
        chordEffectValue(c, effect, text, sizeof text);
        return std::string(text);
    };
    for (int e = 0; e < kChordEffects; ++e) CHECK(!chordEffectSet(c, e) && value(e) == (e == kFxOrder ? "UP" : "OFF"));
    CHECK(!chordPlays(c) && value(99) == "-");
    CHECK(chordEffectWaits(c, kFxOrder)); // ORDER is the way STRUM runs: nothing to do with no STRUM
    for (int e : {kFxRatchet, kFxStrum, kFxTime, kFxLevel, kFxLengths}) CHECK(!chordEffectWaits(c, e));

    // RATCHET: x1 (kept as 0) to x8, a click at a time, and it stops at each end.
    CHECK(!chordEffectStep(c, kFxRatchet, -1) && c.ratchet == 0);
    for (int hits = 2; hits <= 8; ++hits) {
        CHECK(chordEffectStep(c, kFxRatchet, 1) && c.ratchet == hits && chordEffectSet(c, kFxRatchet));
        CHECK(value(kFxRatchet) == std::string("x") + static_cast<char>('0' + hits));
    }
    CHECK(!chordEffectStep(c, kFxRatchet, 1) && c.ratchet == 8);
    CHECK(!chordPlays(c)); // a ratchet is not one of the five that are a chord's alone
    for (int hits = 7; hits >= 2; --hits) CHECK(chordEffectStep(c, kFxRatchet, -1) && c.ratchet == hits);
    CHECK(chordEffectStep(c, kFxRatchet, -1) && c.ratchet == 0 && value(kFxRatchet) == "OFF" && !chordEffectSet(c, kFxRatchet));

    // STRUM: OFF, STRUM, WIDE STRUM, then the three that make an arpeggio.
    const char* strums[] = {"OFF", "STRUM", "WIDE STRUM", "1/4 STEP", "1/2 STEP", "1 STEP"};
    CHECK(!chordEffectStep(c, kFxStrum, -1));
    for (int s = 1; s < 6; ++s) {
        CHECK(chordEffectStep(c, kFxStrum, 1) && c.play.strum == s && value(kFxStrum) == strums[s] && chordEffectSet(c, kFxStrum) && chordPlays(c));
        CHECK(!chordEffectWaits(c, kFxOrder));
        CHECK(chordEffectWaits(c, kFxRatchet) == (s >= 3)); // a ratchet is not played in an arpeggio
    }
    CHECK(!chordEffectStep(c, kFxStrum, 1) && c.play.strum == 5);
    CHECK(chordEffectStep(c, kFxStrum, -1) && c.play.strum == 4);

    // ORDER.
    const char* orders[] = {"UP", "DOWN", "UP-DOWN", "RANDOM"};
    CHECK(!chordEffectStep(c, kFxOrder, -1) && !chordEffectSet(c, kFxOrder));
    for (int o = 1; o < 4; ++o) CHECK(chordEffectStep(c, kFxOrder, 1) && c.play.order == o && value(kFxOrder) == orders[o] && chordEffectSet(c, kFxOrder));
    CHECK(!chordEffectStep(c, kFxOrder, 1) && c.play.order == 3);
    CHECK(chordEffectStep(c, kFxOrder, -1) && c.play.order == 2);

    // The three amounts: 0, 10, 25, 50, 75, 100, and no further.
    const int clicks[] = {0, 10, 25, 50, 75, 100};
    std::uint8_t* amounts[] = {&c.play.time, &c.play.level, &c.play.lengths};
    for (int which = 0; which < 3; ++which) {
        const int effect = kFxTime + which;
        CHECK(!chordEffectStep(c, effect, -1) && *amounts[which] == 0);
        for (int i = 1; i < 6; ++i) {
            CHECK(chordEffectStep(c, effect, 1) && *amounts[which] == clicks[i] && chordEffectSet(c, effect));
            CHECK(value(effect) == std::to_string(clicks[i]) + "%");
        }
        CHECK(!chordEffectStep(c, effect, 1) && *amounts[which] == 100);
        CHECK(chordEffectStep(c, effect, -1) && *amounts[which] == 75);
        *amounts[which] = 100;
    }
    // An amount from a file that is between two clicks steps to the next one either way.
    c.play.time = 30;
    CHECK(chordEffectStep(c, kFxTime, 1) && c.play.time == 50);
    c.play.time = 30;
    CHECK(chordEffectStep(c, kFxTime, -1) && c.play.time == 10);
    CHECK(!chordEffectStep(c, 99, 1));

    // HUMAN TIME alone is a chord effect; so is each of the others.
    for (int which = 0; which < 5; ++which) {
        ChordEvent one = makeChord(builtInPack().chords[0], 60, 0, 4.f, 0.7f, 0);
        CHECK(!chordPlays(one));
        CHECK(chordEffectStep(one, kFxStrum + which, 1));
        CHECK(chordPlays(one) == (which != 1)); // (ORDER alone does nothing)
    }
}

// The strip's one line, with X let go.
void testTheLine() {
    ChordEvent c = makeChord(builtInPack().chords[0], 60, 0, 4.f, 0.7f, 0);
    char text[32];
    const auto line = [&] {
        chordEffectLine(c, text, sizeof text);
        return std::string(text);
    };
    CHECK(line().empty());
    c.play.strum = kStrumWide;
    CHECK(line() == "WIDE STRUM");
    c.play.order = kOrderDown;
    CHECK(line() == "WIDE STRUM +1");
    c.play.lengths = 25;
    CHECK(line() == "WIDE STRUM +2");
    c.ratchet = 3;
    CHECK(line() == "x3 +3");
    c.play.strum = kStrumHalf; // an arpeggio: the ratchet waits, and is not counted
    CHECK(line() == "1/2 STEP +2");
    c = makeChord(builtInPack().chords[0], 60, 0, 4.f, 0.7f, 0);
    c.play.order = kOrderRandom; // ORDER with no STRUM: nothing is on
    CHECK(line().empty());
    c.play.time = 10;
    CHECK(line() == "TIME 10%");
    c.play.level = 25;
    CHECK(line() == "TIME 10% +1");
    c.play.time = 0;
    CHECK(line() == "LEVEL 25%");
    c.play.level = 0;
    c.play.lengths = 100;
    CHECK(line() == "LENGTHS 100%");
    c.glide = kGlideHalf;
    CHECK(line() == "GLIDE 1/2 STEP +1"); // GLIDE stands before LENGTHS in the list
}

// ---- the dice ----------------------------------------------------------------------------------------

void testTheDice() {
    std::uint32_t seed = 12345u;
    const auto roll = [&](std::uint32_t outOf) {
        seed = seed * 1664525u + 1013904223u;
        return (seed >> 12) % outOf;
    };
    ChordEvent c = makeChord(builtInPack().chords[0], 60, 0, 4.f, 0.7f, 0);
    c.throwTo = 2;
    const ChordEvent plain = c;
    const int rolls = 6000;
    int ratchets = 0, strums = 0, arps = 0, off = 0, orders[4] = {}, times = 0, levels = 0, lengths = 0, glides = 0, big = 0, kinds[kStrumKinds] = {}, hits[5] = {};
    for (int i = 0; i < rolls; ++i) {
        const ChordEvent was = c;
        chordEffectRoll(c, roll);
        // Always something, never what it was.
        CHECK(c.ratchet >= 2 || c.glide != kGlideOff || chordPlays(c));
        CHECK(c.ratchet != was.ratchet || c.glide != was.glide || !samePlay(c.play, was.play));
        // Nothing but the seven is touched: not its THROW, its notes, its level, its place.
        ChordEvent rest = c;
        rest.ratchet = plain.ratchet;
        rest.glide = plain.glide;
        rest.play = plain.play;
        CHECK(std::memcmp(&rest, &plain, sizeof rest) == 0);
        CHECK(c.ratchet == 0 || (c.ratchet >= 2 && c.ratchet <= 4));
        CHECK(c.glide == kGlideOff || (c.glide >= kGlideHalf && c.glide <= kGlideFull));
        CHECK(c.play.strum < kStrumKinds && c.play.order < kOrderKinds && c.play.index == 0 && c.play.count == 0);
        CHECK(!(c.play.arpeggio() && c.ratchet)); // an arpeggio takes no ratchet
        if (c.play.strum == kStrumOff) CHECK(c.play.order == kOrderUp);
        for (std::uint8_t amount : {c.play.time, c.play.level, c.play.lengths}) {
            CHECK(amount == 0 || amount == 10 || amount == 25); // the human amounts are small
            big += amount == 25;
        }
        ratchets += c.ratchet >= 2;
        ++kinds[c.play.strum];
        ++hits[c.ratchet];
        strums += c.play.strum == kStrumTight || c.play.strum == kStrumWide;
        arps += c.play.arpeggio();
        off += c.play.strum == kStrumOff;
        if (c.play.strum != kStrumOff) ++orders[c.play.order];
        times += c.play.time != 0;
        levels += c.play.level != 0;
        lengths += c.play.lengths != 0;
        glides += c.glide != kGlideOff;
    }
    // The odds (chord_effects.hpp), within what six thousand rolls can show.
    const auto near = [&](int count, double share) { return std::fabs(static_cast<double>(count) / rolls - share) < 0.03; };
    CHECK(near(strums, 0.50) && near(arps, 0.15) && near(off, 0.35));
    CHECK(strums > 3 * arps); // a strum far more often than an arpeggio
    CHECK(near(kinds[kStrumTight], 0.30) && near(kinds[kStrumWide], 0.20) && near(kinds[kStrumQuarter], 0.05) && near(kinds[kStrumHalf], 0.05) && near(kinds[kStrumStep], 0.05));
    CHECK(hits[1] == 0 && near(hits[2], 0.15 * 0.85) && near(hits[3], 0.075 * 0.85) && near(hits[4], 0.075 * 0.85)); // x2 half the time
    CHECK(near(ratchets, 0.30 * 0.85)); // (30 in 100, less those an arpeggio took)
    CHECK(near(times, 0.50) && near(levels, 0.50) && near(lengths, 0.30));
    CHECK(near(glides, 0.40));
    CHECK(near(big, 1.30 / 3.0));
    const int ordered = orders[0] + orders[1] + orders[2] + orders[3];
    CHECK(std::fabs(orders[0] / static_cast<double>(ordered) - 0.50) < 0.04 && std::fabs(orders[1] / static_cast<double>(ordered) - 0.20) < 0.04);
    CHECK(std::fabs(orders[2] / static_cast<double>(ordered) - 0.15) < 0.04 && std::fabs(orders[3] / static_cast<double>(ordered) - 0.15) < 0.04);
    // "Never what it was" is about what is PLAYED. An ORDER set by hand under a STRUM that is
    // off does nothing: a roll that changes only that has changed nothing, and is rolled again.
    {
        ChordEvent d = plain;
        d.ratchet = 2;
        d.play.order = kOrderDown; // (dim on the strip: STRUM is off)
        const std::uint32_t script[] = {0, 0, 0, 0, 99, 99, 99, 99,        // x2, STRUM OFF, nothing else: as it plays now
                                        99, 40, 60, 99, 99, 99, 0, 0};     // then: no ratchet, STRUM, DOWN, a glide
        std::size_t at = 0;
        const auto scripted = [&](std::uint32_t outOf) { return script[at++ % (sizeof script / sizeof script[0])] % outOf; };
        chordEffectRoll(d, scripted);
        CHECK(d.play.strum == kStrumTight && d.play.order == kOrderDown && d.ratchet == 0 && d.glide == kGlideQuarter && at == 16);
    }
    // ...but under a STRUM the ORDER is heard: a roll that changes only that is a roll.
    {
        ChordEvent d = plain;
        d.play.strum = kStrumTight;
        const std::uint32_t script[] = {99, 40, 60, 99, 99, 99, 99}; // no ratchet, STRUM, DOWN, nothing else
        std::size_t at = 0;
        const auto scripted = [&](std::uint32_t outOf) { return script[at++ % 7] % outOf; };
        chordEffectRoll(d, scripted);
        CHECK(d.play.strum == kStrumTight && d.play.order == kOrderDown && d.glide == kGlideOff && at == 7);
    }
}

// ---- the gesture ---------------------------------------------------------------------------------------

// Y tapped on the BARS stop: the dice for every note's and chord's effects, as X + Y rolls one's.
// Each gets something, and something else on a second tap; THROWs, pitches, places and levels are
// kept; one step of undo takes it back. An empty bar is left alone.
void testRollTheBar() {
    {
        Rig rig;
        rig.roll();
        NoteScreen& roll = rig.app.notes();
        roll.moveCursorTo(60, 0);
        rig.tap(UP);
        rig.tap(LEFT);
        rig.tap(Y);
        rig.frames(2);
        CHECK(rig.pattern().notes[0].velocity <= 0.f);
    }
    Rig rig;
    rig.roll();
    NoteScreen& roll = rig.app.notes();
    Session& session = rig.app.session();
    NoteEvent first, second;
    first.step = 0, first.pitch = 60, first.length = 2.f, first.velocity = 0.9f;
    second.step = 8, second.pitch = 64, second.length = 1.f, second.velocity = 0.8f, second.throwTo = 2;
    rig.pattern().notes[0] = first;
    rig.pattern().notes[1] = second;
    ChordEvent& c = rig.chord(0, 72, 4);
    c.throwTo = 1;
    session.sendNoteBar(1, 0, 0);
    rig.frames(2);
    const ChordEvent plain = c;
    roll.moveCursorTo(60, 0);
    rig.tap(UP);
    rig.tap(LEFT);
    rig.tap(Y);
    rig.frames(2);
    NotePattern& bar = rig.pattern();
    const auto noteRolled = [](const NoteEvent& n) { return n.ratchet >= 2 || n.glide != kGlideOff; };
    CHECK(noteRolled(bar.notes[0]) && noteRolled(bar.notes[1]));
    CHECK(bar.chords[0].ratchet >= 2 || bar.chords[0].glide != kGlideOff || chordPlays(bar.chords[0]));
    CHECK(bar.notes[1].throwTo == 2 && bar.chords[0].throwTo == 1); // the dice do not throw
    CHECK(bar.notes[0].step == 0 && bar.notes[0].pitch == 60 && bar.notes[0].length == 2.f && bar.notes[0].velocity == 0.9f);
    CHECK(bar.notes[1].step == 8 && bar.notes[1].pitch == 64 && bar.notes[1].length == 1.f && bar.notes[1].velocity == 0.8f);
    ChordEvent rest = bar.chords[0];
    rest.ratchet = plain.ratchet, rest.glide = plain.glide, rest.play = plain.play;
    CHECK(std::memcmp(&rest, &plain, sizeof rest) == 0);
    const NoteEvent rolled0 = bar.notes[0], rolled1 = bar.notes[1];
    const ChordEvent rolledC = bar.chords[0];
    // Again: something else than it was, on every note and the chord.
    rig.tap(Y);
    rig.frames(2);
    const auto noteSame = [](const NoteEvent& a, const NoteEvent& b) { return a.ratchet == b.ratchet && a.glide == b.glide; };
    CHECK(noteRolled(bar.notes[0]) && !noteSame(bar.notes[0], rolled0) && noteRolled(bar.notes[1]) && !noteSame(bar.notes[1], rolled1));
    CHECK(bar.chords[0].ratchet != rolledC.ratchet || bar.chords[0].glide != rolledC.glide || !samePlay(bar.chords[0].play, rolledC.play));
    // One step of undo takes the second roll back, another the first.
    CHECK(session.undo());
    CHECK(noteSame(bar.notes[0], rolled0) && noteSame(bar.notes[1], rolled1) && bar.chords[0].ratchet == rolledC.ratchet && samePlay(bar.chords[0].play, rolledC.play));
    CHECK(session.undo());
    CHECK(!noteRolled(bar.notes[0]) && !noteRolled(bar.notes[1]));
    CHECK(bar.chords[0].ratchet == plain.ratchet && bar.chords[0].glide == plain.glide && samePlay(bar.chords[0].play, plain.play));
}

// Hold A, tap Y: the note's (or chord's) chance a step down, 100, 75, 50, 25 and round
// again, as a drum hit's. Said, drawn as a ghost (its edge kept), heard by the engine, one
// step of undo a tap, and kept in the song file. On an empty step the note A places gets it.
void testChance() {
    Rig rig;
    rig.roll();
    NoteScreen& roll = rig.app.notes();
    Session& session = rig.app.session();
    roll.moveCursorTo(60, 0);
    rig.key(A, true);
    rig.key(A, false); // a note, through the screen: the undo steps below start from it
    rig.frames(60);
    roll.moveCursorTo(72, 4);
    rig.key(Y, true);
    rig.key(Y, false); // a C chord the same way
    rig.frames(60);
    CHECK(rig.pattern().notes[0].velocity > 0.f && rig.pattern().chords[0].velocity > 0.f);
    const auto chanceTap = [&] {
        rig.key(A, true);
        rig.frames(1);
        rig.key(Y, true);
        rig.key(Y, false);
        rig.key(A, false);
        rig.frames(60); // a burst of its own: one step of undo a tap
    };
    // A note: 100, 75, 50, 25 and round again, said each time.
    roll.moveCursorTo(60, 0);
    chanceTap();
    CHECK(rig.pattern().notes[0].chance == 0.75f && std::strcmp(rig.app.undoSaid(), "CHANCE 75%") == 0);
    chanceTap();
    CHECK(rig.pattern().notes[0].chance == 0.5f && std::strcmp(rig.app.undoSaid(), "CHANCE 50%") == 0);
    chanceTap();
    chanceTap();
    CHECK(rig.pattern().notes[0].chance == 1.f && std::strcmp(rig.app.undoSaid(), "CHANCE 100%") == 0);
    // ...and back with undo, a tap at a time.
    CHECK(session.undo() && rig.pattern().notes[0].chance == 0.25f);
    CHECK(session.undo() && rig.pattern().notes[0].chance == 0.5f);
    CHECK(session.undo() && rig.pattern().notes[0].chance == 0.75f);
    CHECK(session.undo() && rig.pattern().notes[0].chance == 1.f);
    // A chord: the same, the whole chord.
    roll.moveCursorTo(72, 4);
    chanceTap();
    CHECK(rig.pattern().chords[0].chance == 0.75f && std::strcmp(rig.app.undoSaid(), "CHANCE 75%") == 0);
    chanceTap();
    CHECK(rig.pattern().chords[0].chance == 0.5f);
    CHECK(session.undo() && rig.pattern().chords[0].chance == 0.75f);
    CHECK(session.undo() && rig.pattern().chords[0].chance == 1.f);
    // On an empty step: the note A places gets the chance.
    roll.moveCursorTo(64, 8);
    chanceTap();
    const NoteEvent* placed = nullptr;
    for (const NoteEvent& n : rig.pattern().notes)
        if (n.velocity > 0.f && n.step == 8 && n.pitch == 64) placed = &n;
    CHECK(placed && placed->chance == 0.75f);
    // The song file: the note's seventh number, the chord's "chance" word; and back.
    rig.pattern().notes[0].chance = 0.5f;
    rig.pattern().chords[0].chance = 0.25f;
    const std::string text = songText(rig.project());
    CHECK(text.find("note 1 60 1 0.9 0 0 0.5\n") != std::string::npos);
    CHECK(text.find(" chance 0.25\n") != std::string::npos);
    std::unique_ptr<Project> song(new Project);
    CHECK(parseSong(text, *song));
    CHECK(song->tracks[1].notes[0][0].notes[0].chance == 0.5f && song->tracks[1].notes[0][0].chords[0].chance == 0.25f);
    // ...and a song from before them reads as always.
    CHECK(parseSong("apotheca-song 1\ntrack fm6\nscene 1\nnote 1 60 2 0.9\n", *song));
    CHECK(song->tracks[0].notes[0][0].notes[0].chance == 1.f);
    // Drawn as a ghost: the body's shade changes, and it is still there to find.
    {
        Canvas canvas;
        CHECK(canvas.ok);
        if (!canvas.ok) return;
        Rig seen;
        seen.roll();
        seen.app.notes().moveCursorTo(60, 0);
        NoteEvent g;
        g.step = 0, g.pitch = 60, g.length = 4.f, g.velocity = 0.9f;
        seen.pattern().notes[0] = g;
        const auto shot = [&] {
            seen.frames(1);
            canvas.clear();
            seen.app.draw(canvas.r, *canvas.fonts);
            SDL_RenderPresent(canvas.r);
            return canvas.all();
        };
        const auto differ = [&](const std::vector<Uint32>& a, const std::vector<Uint32>& b) {
            int n = 0;
            for (int y = 0; y < 404; ++y)
                for (int x = 0; x < 640; ++x) n += a[static_cast<std::size_t>(y * 640 + x)] != b[static_cast<std::size_t>(y * 640 + x)];
            return n;
        };
        const std::vector<Uint32> full = shot();
        seen.pattern().notes[0].chance = 0.25f;
        const std::vector<Uint32> ghost = shot();
        seen.pattern().notes[0].velocity = 0.f;
        const std::vector<Uint32> empty = shot();
        const int drawn = differ(full, empty);
        CHECK(drawn > 100 && differ(ghost, full) > drawn / 2 && differ(ghost, empty) > drawn / 2);
    }
    // Heard by the engine: a note at half chance over forty bars, a chord's keys thinning on their own.
    {
        Rig heard;
        heard.roll();
        NoteEvent h;
        h.step = 0, h.pitch = 60, h.length = 1.f, h.velocity = 0.9f, h.chance = 0.5f;
        heard.pattern().notes[0] = h;
        heard.listen();
        heard.log.clear();
        heard.app.session().togglePlay(false);
        heard.render(40L * kBar);
        heard.app.session().togglePlay(false);
        CHECK(heard.log.size() > 8 && heard.log.size() < 32); // (the spy logs begun notes only)
    }
    {
        Rig heard;
        heard.roll();
        ChordEvent& thin = heard.chord(0, 60, 0);
        thin.length = 1.f;
        thin.chance = 0.25f;
        heard.listen();
        int keys[kChordNotes];
        const int n = thin.pitches(keys);
        heard.app.session().togglePlay(false);
        int partial = 0, total = 0;
        for (int bar = 0; bar < 20; ++bar) {
            heard.log.clear();
            heard.render(kBar);
            const int on = static_cast<int>(heard.log.size());
            total += on;
            partial += on > 0 && on < n ? 1 : 0;
        }
        heard.app.session().togglePlay(false);
        CHECK(n >= 3 && total > 5 && total < 35 && partial > 0);
    }
}

// Hold A, R1 / L1: the note's (or chord's) trig condition one on or back, round the ends
// (ALWAYS, 1:2, 2:2, 1:4 ... 4:4, FILL, -FILL), as a drum hit's. Said, one step of undo a
// tap, and heard by the engine whole (a chord's keys together: the condition is deterministic).
void testCond() {
    Rig rig;
    rig.roll();
    NoteScreen& roll = rig.app.notes();
    Session& session = rig.app.session();
    roll.moveCursorTo(60, 0);
    rig.key(A, true);
    rig.key(A, false); // a note, through the screen: the undo steps below start from it
    rig.frames(60);
    roll.moveCursorTo(72, 4);
    rig.key(Y, true);
    rig.key(Y, false); // a C chord the same way
    rig.frames(60);
    CHECK(rig.pattern().notes[0].velocity > 0.f && rig.pattern().chords[0].velocity > 0.f);
    const auto condTap = [&](SDL_Keycode b) {
        rig.key(A, true);
        rig.frames(1);
        rig.key(b, true);
        rig.key(b, false);
        rig.key(A, false);
        rig.frames(60); // a burst of its own: one step of undo a tap
    };
    // A note: ALWAYS, 1:2, 2:2, said each time; L1 back.
    roll.moveCursorTo(60, 0);
    condTap(R1);
    CHECK(rig.pattern().notes[0].cond == kCond1of2 && std::strcmp(rig.app.undoSaid(), "COND 1:2") == 0);
    condTap(R1);
    CHECK(rig.pattern().notes[0].cond == kCond2of2 && std::strcmp(rig.app.undoSaid(), "COND 2:2") == 0);
    condTap(L1);
    CHECK(rig.pattern().notes[0].cond == kCond1of2);
    // ...and back with undo, a tap at a time.
    CHECK(session.undo() && rig.pattern().notes[0].cond == kCond2of2);
    CHECK(session.undo() && rig.pattern().notes[0].cond == kCond1of2);
    CHECK(session.undo() && rig.pattern().notes[0].cond == kCondOff);
    // A chord: the same, the whole chord.
    roll.moveCursorTo(72, 4);
    condTap(R1);
    CHECK(rig.pattern().chords[0].cond == kCond1of2 && std::strcmp(rig.app.undoSaid(), "COND 1:2") == 0);
    // Heard by the engine: over two passes a 2:2 note sounds the second, an ALWAYS chord both, whole.
    {
        Rig heard;
        heard.roll();
        NoteEvent h;
        h.step = 0, h.pitch = 60, h.length = 1.f, h.velocity = 0.9f, h.cond = kCond2of2;
        heard.pattern().notes[0] = h;
        ChordEvent& c = heard.chord(0, 60, 4);
        c.length = 1.f;
        int keys[kChordNotes];
        const int n = c.pitches(keys);
        heard.listen();
        heard.project().repeats[0] = 2;
        Command rep;
        rep.type = Command::SetSceneRepeats;
        rep.scene = 0;
        rep.a = 2;
        CHECK(heard.engine->send(rep));
        const std::vector<Began> on = heard.playBar(2 * kBar - 2000);
        CHECK(static_cast<int>(on.size()) == 2 * n + 1);
        int note = 0, chordFirst = 0, chordSecond = 0;
        for (const Began& b : on) {
            if (b.pitch == 60 && b.frame == kBar) ++note;
            else if (b.frame == 4 * kStep) ++chordFirst;
            else if (b.frame == kBar + 4 * kStep) ++chordSecond;
            else CHECK(false); // nothing anywhere else
        }
        CHECK(note == 1 && chordFirst == n && chordSecond == n);
    }
}

// X held on a note, right: the ratchet up a click at a time, to eight, and it stops.
void testNoteRatchetTo8() {
    Rig rig;
    rig.roll();
    NoteScreen& roll = rig.app.notes();
    roll.moveCursorTo(60, 0);
    rig.key(A, true);
    rig.key(A, false);
    rig.frames(1);
    CHECK(rig.pattern().notes[0].velocity > 0.f);
    rig.key(X, true);
    rig.frames(1);
    for (int hits = 2; hits <= 8; ++hits) {
        rig.tap(RIGHT);
        CHECK(rig.pattern().notes[0].ratchet == hits);
    }
    rig.tap(RIGHT);
    CHECK(rig.pattern().notes[0].ratchet == 8);
    rig.key(X, false);
    rig.frames(1);
}

// Y held on TEMPO, up / down: the song's swing a click through the six amounts, said each
// time, as the drum grid's. The cursor stays; letting go picks no chord.
void testSongSwing() {
    Rig rig;
    rig.roll();
    NoteScreen& roll = rig.app.notes();
    roll.moveCursorTo(60, 0);
    rig.tap(UP); // the TEMPO stop
    const int amounts[6] = {0, 10, 25, 50, 75, 100};
    rig.key(Y, true);
    rig.frames(1);
    for (int i = 1; i <= 6; ++i) {
        rig.tap(UP);
        CHECK(rig.project().songSwing == amounts[i > 5 ? 5 : i]);
        CHECK(roll.cursorPitch() == 60 && roll.cursorStep() == 0);
    }
    CHECK(std::strcmp(rig.app.undoSaid(), "SWING 100%") == 0);
    rig.tap(DOWN, 2);
    CHECK(rig.project().songSwing == 50);
    rig.key(Y, false);
    rig.frames(1);
    CHECK(rig.pattern().used() == 0); // no chord picked, nothing placed
}

// Y held on TEMPO, left / right: this track's divide a click (/4, /2, x1, x2), said each
// time, as the drum grid's. The cursor stays; letting go picks no chord.
void testDivide() {
    Rig rig;
    rig.roll();
    NoteScreen& roll = rig.app.notes();
    roll.moveCursorTo(60, 0);
    rig.tap(UP); // the TEMPO stop
    rig.key(Y, true);
    rig.frames(1);
    rig.tap(RIGHT);
    CHECK(rig.project().tracks[1].divide == 2.f && std::strcmp(rig.app.undoSaid(), "DIVIDE x2") == 0);
    rig.tap(LEFT);
    CHECK(rig.project().tracks[1].divide == 1.f);
    rig.tap(LEFT);
    CHECK(rig.project().tracks[1].divide == 0.5f && std::strcmp(rig.app.undoSaid(), "DIVIDE /2") == 0);
    CHECK(roll.cursorPitch() == 60 && roll.cursorStep() == 0);
    rig.key(Y, false);
    rig.frames(1);
    CHECK(rig.pattern().used() == 0); // no chord picked, nothing placed
}

// R1 tapped on a note or chord selects it, one tap at a time (again: out); R1 held on one
// of the set carries the whole set, rigid. Said, drawn brass, undone whole, put back with B.
void testSelectAndMove() {
    Rig rig;
    rig.roll();
    NoteScreen& roll = rig.app.notes();
    Session& session = rig.app.session();
    roll.moveCursorTo(60, 0);
    rig.tap(A);
    roll.moveCursorTo(64, 4);
    rig.tap(A);
    roll.moveCursorTo(67, 8);
    rig.tap(A);
    roll.moveCursorTo(72, 12);
    rig.key(Y, true);
    rig.key(Y, false);
    rig.frames(60);
    CHECK(rig.pattern().used() == 6); // three notes and a three-key chord
    const auto at = [&](int pitch, int step) {
        for (const NoteEvent& n : rig.pattern().notes)
            if (n.velocity > 0.f && n.pitch == pitch && n.step == step) return true;
        return false;
    };
    // Tap to build the set, tap again to take one out, tap empty to clear (placing nothing).
    roll.moveCursorTo(60, 0);
    rig.tap(R1);
    CHECK(roll.selectedCount() == 1 && std::strcmp(rig.app.undoSaid(), "1 SELECTED") == 0);
    roll.moveCursorTo(64, 4);
    rig.tap(R1);
    CHECK(roll.selectedCount() == 2 && std::strcmp(rig.app.undoSaid(), "2 SELECTED") == 0);
    roll.moveCursorTo(60, 0);
    rig.tap(R1);
    CHECK(roll.selectedCount() == 1);
    roll.moveCursorTo(60, 2);
    rig.tap(R1);
    CHECK(roll.selectedCount() == 0 && std::strcmp(rig.app.undoSaid(), "SELECTION CLEARED") == 0);
    CHECK(rig.pattern().used() == 6); // (a tap paints nothing: A places)
    // Hold on one of two and move: both go, rigid; drop, and one undo puts both back.
    roll.moveCursorTo(60, 0);
    rig.tap(R1);
    roll.moveCursorTo(64, 4);
    rig.tap(R1);
    roll.moveCursorTo(60, 0);
    rig.key(R1, true);
    rig.frames(1);
    rig.tap(RIGHT, 2);
    rig.tap(DOWN, 1);
    CHECK(at(62, 1) && at(66, 5) && at(67, 8));
    rig.key(R1, false);
    rig.frames(1);
    CHECK(roll.selectedCount() == 0);
    CHECK(session.undo());
    CHECK(at(60, 0) && at(64, 4) && at(67, 8));
    // A note and a chord together.
    roll.moveCursorTo(64, 4);
    rig.tap(R1);
    roll.moveCursorTo(72, 12);
    rig.tap(R1);
    CHECK(roll.selectedCount() == 2);
    roll.moveCursorTo(64, 4);
    rig.key(R1, true);
    rig.frames(1);
    rig.tap(UP, 1);
    rig.key(R1, false);
    rig.frames(1);
    CHECK(at(64, 3) && rig.pattern().chords[0].step == 11 && rig.pattern().chords[0].root == 72);
    CHECK(session.undo());
    CHECK(at(64, 4) && rig.pattern().chords[0].step == 12);
    // Blocked: a note on the last step goes nowhere down, and stays selected.
    roll.moveCursorTo(60, 15);
    rig.tap(A);
    rig.frames(60);
    roll.moveCursorTo(60, 15);
    rig.tap(R1);
    rig.key(R1, true);
    rig.frames(1);
    rig.tap(DOWN, 1);
    CHECK(at(60, 15) && roll.selectedCount() == 1);
    rig.key(R1, false);
    rig.frames(1);
    // B puts the set back as R1 found it.
    roll.moveCursorTo(60, 0);
    rig.tap(R1);
    roll.moveCursorTo(64, 4);
    rig.tap(R1);
    roll.moveCursorTo(60, 0);
    rig.key(R1, true);
    rig.frames(1);
    rig.tap(RIGHT, 1);
    CHECK(at(61, 0) && at(65, 4));
    rig.tap(B);
    CHECK(at(60, 0) && at(64, 4) && roll.selectedCount() == 0);
    rig.key(R1, false);
    rig.frames(1);
    // Drawn brass while selected, plain again after.
    {
        Canvas canvas;
        CHECK(canvas.ok);
        if (!canvas.ok) return;
        Rig seen;
        seen.roll();
        seen.app.notes().moveCursorTo(60, 0);
        seen.tap(A);
        seen.frames(1);
        const auto shot = [&] {
            seen.frames(1);
            canvas.clear();
            seen.app.draw(canvas.r, *canvas.fonts);
            SDL_RenderPresent(canvas.r);
            return canvas.all();
        };
        const auto differ = [&](const std::vector<Uint32>& a, const std::vector<Uint32>& b) {
            int n = 0;
            for (int y = 0; y < 404; ++y)
                for (int x = 0; x < 640; ++x) n += a[static_cast<std::size_t>(y * 640 + x)] != b[static_cast<std::size_t>(y * 640 + x)];
            return n;
        };
        seen.app.notes().moveCursorTo(64, 4); // off the note: the cursor's own teal is elsewhere
        seen.frames(200); // past anything said (the said line draws on the strip)
        const std::vector<Uint32> plain = shot();
        seen.app.notes().moveCursorTo(60, 0);
        seen.tap(R1);
        seen.app.notes().moveCursorTo(64, 4);
        seen.frames(200);
        const std::vector<Uint32> picked = shot();
        seen.app.notes().moveCursorTo(60, 0);
        seen.tap(R1);
        seen.app.notes().moveCursorTo(64, 4);
        seen.frames(200);
        CHECK(differ(picked, plain) > 10 && differ(shot(), plain) == 0); // brass edge on, brass edge off
    }
}

// Two notes in one step (32nds of different pitches): both placed on the step, one held
// with A and slid with R2 to half a step late. The engine plays them half a step apart
// (chordfx_test's testOffGridPair); the file keeps the nudge.
void testOffGridPair() {
    Rig rig;
    rig.roll();
    NoteScreen& roll = rig.app.notes();
    roll.moveCursorTo(60, 0);
    rig.tap(A);
    roll.moveCursorTo(64, 0);
    rig.tap(A);
    const NotePattern& bar = rig.pattern();
    int at = 0;
    for (const NoteEvent& n : bar.notes) at += n.velocity > 0.f && n.step == 0;
    CHECK(at == 2);
    roll.moveCursorTo(64, 0);
    rig.key(A, true);
    for (int i = 0; i < 5; ++i) rig.tap(R2);
    rig.key(A, false);
    rig.frames(2);
    int slot = -1;
    for (int i = 0; i < kMaxNotes; ++i)
        if (bar.notes[i].velocity > 0.f && bar.notes[i].pitch == 64) slot = i;
    CHECK(slot >= 0 && bar.notes[slot].nudge == 0.5f && bar.notes[slot].step == 0);
    const std::string text = songText(rig.project());
    CHECK(text.find("note 1 64 1 0.9 0.5\n") != std::string::npos);
    std::unique_ptr<Project> song(new Project);
    CHECK(parseSong(text, *song));
    const NotePattern& back = song->tracks[1].notes[0][0];
    bool kept = false;
    for (const NoteEvent& n : back.notes) kept = kept || (n.velocity > 0.f && n.pitch == 64 && n.step == 0 && n.nudge == 0.5f);
    CHECK(kept);
}

void testTheGesture() {
    Rig rig;
    rig.roll();
    NoteScreen& roll = rig.app.notes();
    ChordEvent& c = rig.chord(0, 60, 2);
    const ChordEvent plain = c;
    CHECK(roll.chordHere() != nullptr && roll.effectPicked() == kFxRatchet);

    rig.key(X, true);
    CHECK(roll.effecting());
    // Up / down pick the effect, a click a push; it stops at each end. Nothing of the chord changes.
    rig.tap(UP);
    CHECK(roll.effectPicked() == kFxRatchet);
    for (int e = 1; e < kChordEffects; ++e) {
        rig.tap(DOWN);
        CHECK(roll.effectPicked() == e);
    }
    rig.tap(DOWN);
    CHECK(roll.effectPicked() == kFxLengths); // it stops at the end: LENGTHS, past the scroll
    for (int e = kChordEffects - 2; e >= 0; --e) {
        rig.tap(UP);
        CHECK(roll.effectPicked() == e);
    }
    CHECK(std::memcmp(&c, &plain, sizeof c) == 0 && roll.cursorPitch() == 60 && roll.cursorStep() == 2);

    // Left / right set the one picked.
    rig.tap(RIGHT);
    CHECK(c.ratchet == 2);
    rig.tap(LEFT, 3);
    CHECK(c.ratchet == 0);
    rig.tap(DOWN, 2); // past GLIDE, to STRUM
    rig.tap(RIGHT, 2);
    CHECK(c.play.strum == kStrumWide && c.ratchet == 0);
    rig.tap(DOWN);
    rig.tap(RIGHT);
    CHECK(c.play.order == kOrderDown && c.play.strum == kStrumWide);
    rig.tap(DOWN);
    rig.tap(RIGHT, 3);
    CHECK(c.play.time == 50);
    rig.tap(LEFT);
    CHECK(c.play.time == 25);
    rig.tap(DOWN);
    rig.tap(RIGHT);
    CHECK(c.play.level == 10 && c.play.time == 25);
    rig.tap(DOWN);
    rig.tap(RIGHT, 9);
    CHECK(c.play.lengths == 100 && c.play.level == 10);
    // The chord is still where and what it was: nothing but its effects moved.
    ChordEvent rest = c;
    rest.play = plain.play;
    CHECK(std::memcmp(&rest, &plain, sizeof rest) == 0 && rig.pattern().used() == plain.count && roll.cursorPitch() == 60 && roll.cursorStep() == 2);

    // X + A is still THROW, a step round; X + Y still the dice.
    for (int expected : {1, 2, 3, 0, 1}) {
        rig.tap(A);
        CHECK(c.throwTo == expected);
    }
    CHECK(c.play.lengths == 100 && rig.pattern().used() == plain.count && rig.pattern().freeSlot() == 0); // (A placed no note)
    for (int i = 0; i < 30; ++i) {
        const ChordEvent before = c;
        rig.tap(Y);
        CHECK(c.ratchet >= 2 || chordPlays(c));
        CHECK(c.ratchet != before.ratchet || !samePlay(c.play, before.play));
        CHECK(c.throwTo == 1); // the dice do not throw
    }
    CHECK(rig.pattern().chords[1].velocity <= 0.f); // (Y placed no chord)
    rig.key(X, false);
    CHECK(!roll.effecting());
    rig.frames(2);

    // The one picked is kept from one hold to the next: the same thing on chord after chord is quick.
    CHECK(roll.effectPicked() == kFxLengths);
    c.play = ChordPlay();
    c.ratchet = 0;
    rig.key(X, true);
    rig.tap(RIGHT);
    CHECK(c.play.lengths == 10 && roll.effectPicked() == kFxLengths);
    rig.key(X, false);

    // A held D-pad: a click at once, then clicks, not a run; and they stop when it is let go.
    c.play = ChordPlay();
    rig.key(X, true);
    rig.tap(UP, 2); // HUMAN TIME
    CHECK(roll.effectPicked() == kFxTime);
    rig.key(RIGHT, true);
    CHECK(c.play.time == 10);
    rig.frames(4);
    CHECK(c.play.time == 10);
    rig.frames(120);
    CHECK(c.play.time > 10);
    rig.key(RIGHT, false);
    const int at = c.play.time;
    rig.frames(60);
    CHECK(c.play.time == at);
    rig.key(X, false);
    rig.frames(2);

    // The stick does as the D-pad does: one click a push, at once.
    c.play = ChordPlay();
    roll.pickEffect(kFxRatchet);
    rig.key(X, true);
    rig.frames(1);
    rig.key(STICK_DOWN, true);
    rig.frames(1);
    CHECK(roll.effectPicked() == kFxGlide);
    rig.frames(3);
    CHECK(roll.effectPicked() == kFxGlide); // a click, not a run
    rig.key(STICK_DOWN, false);
    rig.frames(1);
    rig.key(STICK_RIGHT, true);
    rig.frames(1);
    CHECK(c.glide == kGlideQuarter);
    rig.key(STICK_RIGHT, false);
    rig.frames(1);
    rig.key(STICK_UP, true);
    rig.frames(1);
    CHECK(roll.effectPicked() == kFxRatchet);
    rig.key(STICK_UP, false);
    rig.frames(1);
    rig.key(STICK_LEFT, true);
    rig.frames(1);
    CHECK(c.ratchet == 0 && c.glide == kGlideQuarter); // (a ratchet is already at its least)
    rig.key(STICK_LEFT, false);
    rig.key(X, false);
    rig.frames(2);
    // A stick already pushed over when X goes down does nothing until it has been let go.
    c.play = ChordPlay();
    roll.pickEffect(kFxStrum);
    rig.key(STICK_RIGHT, true);
    roll.moveCursorTo(60, 2);
    rig.key(X, true);
    rig.frames(20);
    CHECK(c.play.strum == kStrumOff && roll.cursorPitch() == 60);
    rig.key(STICK_RIGHT, false);
    rig.frames(1);
    rig.key(STICK_RIGHT, true);
    rig.frames(1);
    CHECK(c.play.strum == kStrumTight);
    rig.key(STICK_RIGHT, false);
    rig.key(X, false);
    rig.frames(2);

    // A plain note keeps its own directions, whatever is picked for chords: left / right its
    // ratchet, up / down its glide's length.
    roll.pickEffect(kFxLengths);
    roll.moveCursorTo(80, 9);
    rig.tap(A);
    const int slot = rig.pattern().at(80, 9);
    CHECK(slot >= 0);
    if (slot < 0) return;
    rig.key(X, true);
    rig.tap(RIGHT);
    CHECK(rig.pattern().notes[slot].ratchet == 2);
    rig.tap(UP);
    CHECK(rig.pattern().notes[slot].glide == kGlideQuarter);
    rig.tap(DOWN);
    CHECK(rig.pattern().notes[slot].glide == kGlideOff);
    rig.tap(LEFT);
    CHECK(rig.pattern().notes[slot].ratchet == 0);
    CHECK(roll.effectPicked() == kFxLengths && samePlay(rig.pattern().notes[slot].play, ChordPlay()));
    rig.key(X, false);
}

// ---- the engine plays what the roll holds ------------------------------------------------------------

void testThroughTheSession() {
    Rig rig;
    rig.roll();
    rig.listen();
    NoteScreen& roll = rig.app.notes();
    ChordEvent& c = rig.chord(0, 60, 2);
    int keys[kChordNotes];
    const int n = c.pitches(keys);
    CHECK(n >= 3);
    // Plain: every key on the step.
    std::vector<Began> heard = rig.playBar();
    CHECK(static_cast<int>(heard.size()) == n);
    for (const Began& b : heard) CHECK(b.frame == 2 * kStep && b.velocity == c.velocity);
    // STRUM, set with the gesture: one after another, lowest first.
    rig.key(X, true);
    roll.pickEffect(kFxStrum);
    rig.tap(RIGHT);
    rig.key(X, false);
    CHECK(c.play.strum == kStrumTight);
    heard = rig.playBar();
    CHECK(static_cast<int>(heard.size()) == n);
    for (std::size_t k = 0; k < heard.size(); ++k) CHECK(heard[k].pitch == keys[k] && heard[k].frame == 2 * kStep + static_cast<long>(k) * kTight);
    // ORDER, the same way: DOWN.
    rig.key(X, true);
    rig.tap(DOWN);
    rig.tap(RIGHT);
    rig.key(X, false);
    CHECK(c.play.order == kOrderDown);
    heard = rig.playBar();
    for (std::size_t k = 0; k < heard.size(); ++k) CHECK(heard[k].pitch == keys[static_cast<std::size_t>(n) - 1 - k] && heard[k].frame == 2 * kStep + static_cast<long>(k) * kTight);
    // HUMAN LEVEL: the levels move, the times do not.
    c.play = chordPlayOf(0, 0, 0, 100, 0);
    rig.app.session().sendNoteBar(1, 0, 0);
    heard = rig.playBar();
    int moved = 0;
    for (const Began& b : heard) {
        CHECK(b.frame == 2 * kStep && std::fabs(b.velocity - c.velocity) <= 0.15f * c.velocity + 1e-6f);
        moved += b.velocity != c.velocity;
    }
    CHECK(moved >= n - 1);
    // An arpeggio.
    c.play = chordPlayOf(kStrumStep, 0, 0, 0, 0);
    rig.app.session().sendNoteBar(1, 0, 0);
    heard = rig.playBar();
    CHECK(heard.size() == 4);
    for (std::size_t m = 0; m < heard.size(); ++m) CHECK(heard[m].pitch == keys[m % static_cast<std::size_t>(n)] && heard[m].frame == static_cast<long>(2 + m) * kStep);

    // The dice's roll is what plays next: the engine is told at once, not at the next edit.
    for (int i = 0; i < 6; ++i) {
        rig.key(X, true);
        rig.tap(Y);
        rig.key(X, false);
        const std::vector<Began> rolled = rig.playBar();
        rig.app.session().sendNoteBar(1, 0, 0); // (told again: nothing may change)
        const std::vector<Began> told = rig.playBar();
        CHECK(rolled.size() == told.size() && !rolled.empty());
        for (std::size_t k = 0; k < rolled.size() && k < told.size(); ++k) CHECK(rolled[k].frame == told[k].frame && rolled[k].pitch == told[k].pitch && rolled[k].velocity == told[k].velocity);
    }
    c.ratchet = 0;
    // The track handed over whole (a cell made longer: its second bar is filled from the first,
    // and every pattern goes in one piece) carries them too, and the copy has them.
    c.play = chordPlayOf(kStrumTight, 0, 0, 0, 0);
    rig.app.session().setCellBars(1, 0, 2);
    CHECK(rig.project().tracks[1].bars[0] == 2 && samePlay(rig.pattern(0, 1).chords[0].play, c.play));
    heard = rig.playBar(2L * kBar - 2000);
    CHECK(static_cast<int>(heard.size()) == 2 * n && rig.app.session().engine.dropped() == 0);
    for (std::size_t k = 0; k < heard.size(); ++k) {
        const std::size_t key = k % static_cast<std::size_t>(n), bar = k / static_cast<std::size_t>(n);
        CHECK(heard[k].pitch == keys[key] && heard[k].frame == static_cast<long>(bar) * kBar + 2 * kStep + static_cast<long>(key) * kTight);
    }
}

// ---- the song file --------------------------------------------------------------------------------------

int count(const std::string& text, const std::string& word) {
    int n = 0;
    for (std::size_t at = text.find(word); at != std::string::npos; at = text.find(word, at + 1)) ++n;
    return n;
}

void testTheSongFile() {
    std::unique_ptr<Project> song(new Project);
    song->tracks[1].kind = TrackKind::Fm6;
    NotePattern& p = song->tracks[1].notes[0][0];
    p.chords[0] = makeChord(builtInPack().chords[0], 60, 2, 3.f, 0.7f, 0);
    p.chords[1] = makeChord(builtInPack().chords[1], 62, 8, 3.f, 0.7f, 0);
    // No effect set: not a word about them, and the file is what it was before there were any.
    const std::string plain = songText(*song);
    CHECK(count(plain, "chordplay") == 0 && count(plain, "chord ") == 2);
    p.chords[0].ratchet = 3;
    p.chords[0].throwTo = 2;
    CHECK(count(songText(*song), "chordplay") == 0 && count(songText(*song), "chordfx 3 3 2\n") == 1);
    p.chords[0].ratchet = 0;
    p.chords[0].throwTo = 0;

    // Set: a line of its own, after the chord's.
    p.chords[1].play = chordPlayOf(kStrumWide, kOrderRandom, 25, 10, 100);
    std::string text = songText(*song);
    CHECK(count(text, "chordplay") == 1 && count(text, "chordplay 9 2 3 25 10 100\n") == 1);
    CHECK(text.find("chordplay") > text.find("chord 9 "));
    CHECK(count(text, "chordfx") == 0); // the old line is not written for it
    // Each of the five alone is enough to write the line, ORDER too (it is the player's setting).
    for (int which = 0; which < 5; ++which) {
        p.chords[0].play = chordPlayOf(which == 0 ? 1 : 0, which == 1 ? 1 : 0, which == 2 ? 10 : 0, which == 3 ? 10 : 0, which == 4 ? 10 : 0);
        CHECK(count(songText(*song), "chordplay 3 ") == 1);
    }
    p.chords[0].play = chordPlayOf(kStrumHalf, kOrderUpDown, 0, 0, 50);
    p.chords[0].ratchet = 2;
    p.chords[0].throwTo = 1;
    text = songText(*song);
    CHECK(count(text, "chordfx 3 2 1\nchordplay 3 4 2 0 0 50\n") == 1);

    // And back.
    std::unique_ptr<Project> back(new Project);
    CHECK(parseSong(text, *back));
    const NotePattern& q = back->tracks[1].notes[0][0];
    for (int i = 0; i < 2; ++i) {
        CHECK(q.chords[i].velocity > 0.f && samePlay(q.chords[i].play, p.chords[i].play));
        CHECK(q.chords[i].ratchet == p.chords[i].ratchet && q.chords[i].throwTo == p.chords[i].throwTo && q.chords[i].step == p.chords[i].step);
    }
    // (and what is written from what was read reads back the same again)
    const std::string again = songText(*back);
    std::unique_ptr<Project> twice(new Project);
    CHECK(parseSong(again, *twice) && songText(*twice) == again && count(again, "chordfx 3 2 1\nchordplay 3 4 2 0 0 50\n") == 1 && count(again, "chordplay 9 2 3 25 10 100\n") == 1);

    // What a file may say. Each line is for the chord that starts on its step, in its bar.
    const auto read = [&](const std::string& line) {
        std::string with = plain;
        const std::size_t at = with.find("chord 9 ");
        const std::size_t end = with.find('\n', at);
        with.insert(end + 1, line + "\n");
        std::unique_ptr<Project> loaded(new Project);
        CHECK(parseSong(with, *loaded));
        CHECK(loaded->tracks[1].notes[0][0].chords[0].velocity > 0.f && loaded->tracks[1].notes[0][0].chords[1].velocity > 0.f);
        CHECK(samePlay(loaded->tracks[1].notes[0][0].chords[0].play, ChordPlay())); // the other chord is not touched
        return loaded->tracks[1].notes[0][0].chords[1].play;
    };
    CHECK(samePlay(read("chordplay 9 1 2 10 25 50"), chordPlayOf(1, 2, 10, 25, 50)));
    CHECK(samePlay(read("chordplay 9 2"), chordPlayOf(2, 0, 0, 0, 0)));           // numbers left off are 0
    CHECK(samePlay(read("chordplay 9 0 0 0 0 30"), chordPlayOf(0, 0, 0, 0, 30))); // an amount between the clicks is kept
    CHECK(samePlay(read("chordplay 9 6 4 101 5000 1e12"), chordPlayOf(0, 0, 100, 100, 100))); // not known: off. Too much: the most
    CHECK(samePlay(read("chordplay 9 -1 -1 -5 -5 -5"), ChordPlay()));
    CHECK(samePlay(read("chordplay 9 5 3 100 100 100 7 7 7"), chordPlayOf(5, 3, 100, 100, 100))); // more numbers than there are: left
    CHECK(samePlay(read("chordplay 9 x 3 10"), ChordPlay()));       // not a number: that and the rest are 0
    CHECK(samePlay(read("chordplay 9 1 x 10"), chordPlayOf(1, 0, 0, 0, 0)));
    CHECK(samePlay(read("chordplay 9 nan 1 1 1 1"), ChordPlay()));
    CHECK(samePlay(read("chordplay 9"), ChordPlay()));
    CHECK(samePlay(read("chordplay"), ChordPlay()));
    CHECK(samePlay(read("chordplay 0 1 1 10 10 10"), ChordPlay()));  // no such step
    CHECK(samePlay(read("chordplay 17 1 1 10 10 10"), ChordPlay()));
    CHECK(samePlay(read("chordplay 5 1 1 10 10 10"), ChordPlay()));  // no chord starts there
    CHECK(samePlay(read("chordplay 10 1 1 10 10 10"), ChordPlay())); // (the chord sounds on step 10; it starts on 9)
    CHECK(samePlay(read("chordplay 9 1.9 1.9 10.9 0.9 99.9"), chordPlayOf(1, 1, 10, 0, 99)));
    // A program from before chord effects skips the line whole (it does not know the word), and
    // so does this one for a word IT does not know: the chord beside it is as it was.
    CHECK(samePlay(read("chordsomething 9 1 1 10 10 10"), ChordPlay()));
    // Before its chord, the line finds none.
    {
        std::string with = plain;
        with.insert(with.find("chord 9 "), "chordplay 9 1 1 10 10 10\n");
        std::unique_ptr<Project> loaded(new Project);
        CHECK(parseSong(with, *loaded) && samePlay(loaded->tracks[1].notes[0][0].chords[1].play, ChordPlay()) && loaded->tracks[1].notes[0][0].chords[1].velocity > 0.f);
    }
    // A loose note takes none (the line is a chord's).
    {
        std::unique_ptr<Project> notes(new Project);
        notes->tracks[1].kind = TrackKind::Fm6;
        notes->tracks[1].notes[0][0].notes[0] = NoteEvent{8, 62, 1.f, 0.f, 0.8f};
        std::string with = songText(*notes);
        with += "chordplay 9 1 1 10 10 10\n";
        std::unique_ptr<Project> loaded(new Project);
        CHECK(parseSong(with, *loaded) && loaded->tracks[1].notes[0][0].notes[0].velocity > 0.f && samePlay(loaded->tracks[1].notes[0][0].notes[0].play, ChordPlay()));
    }
}

// ---- glide -------------------------------------------------------------------------------------------

void testGlide() {
    Rig rig;
    rig.roll();
    Session& session = rig.app.session();
    NoteScreen& roll = rig.app.notes();
    ChordEvent& c = rig.chord(0, 60, 2);
    // One down from RATCHET: GLIDE, set like a note's, shortest first.
    rig.key(X, true);
    CHECK(roll.effectPicked() == kFxRatchet);
    rig.tap(DOWN);
    CHECK(roll.effectPicked() == kFxGlide);
    rig.tap(DOWN, 5);
    CHECK(roll.effectPicked() == kFxLengths); // five more: LENGTHS, the one past the scroll
    rig.tap(UP, 5);
    CHECK(roll.effectPicked() == kFxGlide);
    rig.tap(RIGHT);
    CHECK(c.glide == kGlideQuarter);
    rig.tap(RIGHT, 4);
    CHECK(c.glide == kGlideFull);
    rig.tap(RIGHT);
    CHECK(c.glide == kGlideFull); // stops at the end
    char line[48];
    chordEffectLine(c, line, sizeof line);
    CHECK(std::string(line) == "GLIDE FULL");
    rig.key(X, false);
    // Undone like any other change.
    rig.frames(50);
    const int steps = session.undoSteps();
    rig.key(X, true);
    rig.tap(LEFT, 2);
    rig.key(X, false);
    CHECK(c.glide == kGlideOne);
    rig.frames(50);
    CHECK(session.undoSteps() == steps + 1 && session.undo() && c.glide == kGlideFull);
    // B with X held empties it with the rest.
    rig.key(X, true);
    rig.tap(B);
    rig.key(X, false);
    CHECK(c.glide == kGlideOff && c.velocity > 0.f);
    // Broken up, the loose notes keep it: they play as the chord did.
    c.glide = kGlideHalf;
    session.sendNoteBar(1, 0, 0);
    {
        NoteEvent out[kMaxNotes];
        rig.pattern().render(out);
        int keys = 0, gliding = 0;
        for (int i = 0; i < kMaxNotes; ++i)
            if (out[i].velocity > 0.f) {
                ++keys;
                gliding += out[i].glide == kGlideHalf;
            }
        int pitches[kChordNotes];
        CHECK(keys == c.pitches(pitches) && gliding == keys); // rendered for the engine: every key carries it
    }
    rig.key(Y, true);
    rig.tap(A);
    rig.key(Y, false);
    rig.frames(1);
    CHECK(roll.chordCount() == 0 && roll.noteCount() > 0);
    for (int i = 0; i < kMaxNotes; ++i)
        if (rig.pattern().notes[i].velocity > 0.f) CHECK(rig.pattern().notes[i].glide == kGlideHalf);
    // The song file: chordfx carries it fourth (THROW written as 0 where it follows); unknown is on.
    {
        std::unique_ptr<Project> song(new Project);
        song->tracks[1].kind = TrackKind::Fm6;
        song->tracks[1].notes[0][0].chords[0] = makeChord(builtInPack().chords[0], 60, 2, 4.f, 0.7f, 0);
        song->tracks[1].notes[0][0].chords[0].glide = kGlideQuarter;
        const std::string text = songText(*song);
        CHECK(text.find("\nchordfx 3 1 0 2\n") != std::string::npos);
        std::unique_ptr<Project> back(new Project);
        CHECK(parseSong(text, *back) && back->tracks[1].notes[0][0].chords[0].glide == kGlideQuarter);
        std::string odd = text;
        odd.replace(odd.find("chordfx 3 1 0 2"), 15, "chordfx 3 1 0 99");
        std::unique_ptr<Project> held(new Project);
        CHECK(parseSong(odd, *held) && held->tracks[1].notes[0][0].chords[0].glide == kGlideHalf);
    }
}

// ---- undo, swap, break, drag, scenes -------------------------------------------------------------------

void testUndo() {
    Rig rig;
    rig.roll();
    Session& session = rig.app.session();
    NoteScreen& roll = rig.app.notes();
    const auto settle = [&] { rig.frames(50); };
    ChordEvent& c = rig.chord(0, 60, 2);
    session.noteEdit();
    settle();
    const int steps = session.undoSteps();
    rig.key(X, true);
    roll.pickEffect(kFxStrum);
    rig.tap(RIGHT, 2);
    rig.tap(DOWN, 2);
    rig.tap(RIGHT);
    rig.key(X, false);
    settle();
    CHECK(c.play.strum == kStrumWide && c.play.time == 10 && session.undoSteps() == steps + 1);
    rig.key(X, true);
    rig.tap(Y); // the dice: a step of their own
    rig.key(X, false);
    const ChordPlay rolled = c.play;
    const int rolledRatchet = c.ratchet;
    settle();
    CHECK(session.undoSteps() == steps + 2);
    CHECK(session.undo());
    CHECK(c.velocity > 0.f && samePlay(c.play, chordPlayOf(kStrumWide, 0, 10, 0, 0)) && c.ratchet == 0);
    CHECK(session.undo());
    CHECK(c.velocity > 0.f && samePlay(c.play, ChordPlay()));
    CHECK(session.redo());
    CHECK(samePlay(c.play, chordPlayOf(kStrumWide, 0, 10, 0, 0)));
    CHECK(session.redo());
    CHECK(samePlay(c.play, rolled) && c.ratchet == rolledRatchet);
}

void testSwapBreakAndDrag() {
    Rig rig;
    rig.roll();
    rig.listen();
    NoteScreen& roll = rig.app.notes();
    ChordEvent& c = rig.chord(0, 60, 2);
    const ChordPlay set = chordPlayOf(kStrumTight, kOrderDown, 25, 10, 50);
    c.play = set;
    c.ratchet = 2;
    c.throwTo = 1;
    rig.app.session().sendNoteBar(1, 0, 0);
    // Swapped for another chord (hold Y on it, left / right): what it does stays.
    const std::string was = c.name;
    rig.key(Y, true);
    rig.tap(RIGHT);
    rig.key(Y, false);
    CHECK(was != c.name && c.velocity > 0.f && c.step == 2);
    CHECK(samePlay(c.play, set) && c.ratchet == 2 && c.throwTo == 1);
    // Dragged (hold R1 and move): it goes with it, to another step and to another key.
    int keys[kChordNotes];
    c.pitches(keys);
    const int root = c.root;
    roll.moveCursorTo(keys[0], 2); // (the other chord's keys are other keys)
    rig.key(R1, true);
    rig.tap(DOWN, 3);
    rig.tap(RIGHT, 2);
    rig.key(R1, false);
    CHECK(c.step == 5 && c.root == root + 2 && rig.pattern().used() == c.pitches(keys) && samePlay(c.play, set) && c.ratchet == 2 && c.throwTo == 1);
    // Broken into notes (hold Y, A; it was B until G26): the notes are plain notes. A strum is the chord's; they keep
    // its ratchet, its THROW and its nudge, as they always did, and nothing of the five.
    const int n = c.pitches(keys);
    c.play = chordPlayOf(kStrumWide, 0, 0, 0, 0);
    c.ratchet = 0;
    rig.app.session().sendNoteBar(1, 0, 0);
    std::vector<Began> heard = rig.playBar();
    CHECK(static_cast<int>(heard.size()) == n && heard.back().frame > heard.front().frame); // strummed
    rig.key(Y, true);
    rig.tap(A);
    rig.key(Y, false);
    NotePattern& p = rig.pattern();
    CHECK(p.chords[0].velocity <= 0.f && p.used() == n);
    int found = 0;
    for (const NoteEvent& note : p.notes) {
        if (note.velocity <= 0.f) continue;
        ++found;
        CHECK(note.step == 5 && note.throwTo == 1 && samePlay(note.play, ChordPlay()));
    }
    CHECK(found == n);
    heard = rig.playBar();
    CHECK(static_cast<int>(heard.size()) == n);
    for (const Began& b : heard) CHECK(b.frame == 5 * kStep); // all at once now
}

// B while Y is held on a chord puts it back as Y found it (gesture audit G26, 2026-11-25: B broke it into
// notes): its shape, inversion and length, the song's pack and the chord in hand, its effects untouched,
// nothing broken. Y held + A breaks it up now. A new chord's B still only calls it off.
void testBPutsTheChordBack() {
    Rig rig;
    rig.roll();
    Session& session = rig.app.session();
    NoteScreen& roll = rig.app.notes();
    ChordEvent& c = rig.chord(0, 60, 2);
    c.play = chordPlayOf(kStrumTight, kOrderDown, 25, 10, 50);
    c.ratchet = 2;
    session.sendNoteBar(1, 0, 0);
    rig.frames(50);
    const ChordEvent was = c;
    const int pack = session.packIndex(), hand = roll.handIndex(), inversion = roll.handInversion();
    const float handLength = roll.handLength();
    const int steps = session.undoSteps();
    // Swapped, turned over, another pack, twice as long: each heard and seen as it goes.
    rig.key(Y, true);
    rig.frames(1);
    rig.tap(RIGHT, 2);
    rig.tap(UP);
    rig.tap(R1);
    rig.tap(R2); // (the App sends L2 / R2 to the roll while Y is held)
    rig.frames(1);
    CHECK(std::memcmp(&c, &was, sizeof c) != 0 && session.packIndex() != pack);
    // The hints say so, and fit at XL.
    Canvas canvas, scratch;
    if (canvas.ok && scratch.ok) {
        canvas.clear();
        rig.app.draw(canvas.r, *canvas.fonts);
        CHECK(barSays(canvas, scratch, "as it was") && barSays(canvas, scratch, "notes") && !barSays(canvas, scratch, "cancel"));
        const std::vector<unsigned char> ttf = loadFontFile();
        Fonts xl;
        xl.fixedSet = canvas.fonts.get();
        CHECK(xl.load(canvas.r, ttf, kTextXl));
        canvas.clear();
        rig.app.draw(canvas.r, xl);
        CHECK(ui::gHintsOver == 0.f);
    }
    rig.tap(B);
    CHECK(!roll.picking());
    rig.key(Y, false);
    rig.frames(1);
    CHECK(std::memcmp(&rig.pattern().chords[0], &was, sizeof was) == 0); // as it was, to the byte: shape, inversion, length, effects
    int keys[kChordNotes];
    CHECK(rig.pattern().used() == was.pitches(keys) && roll.chordCount() == 1 && roll.noteCount() == 0); // not broken up
    CHECK(session.packIndex() == pack && roll.handIndex() == hand && roll.handInversion() == inversion && roll.handLength() == handLength);
    // The swaps were live, so undo has a step for them (as the KIT stop's put back leaves one); undone,
    // it changes nothing.
    rig.frames(50);
    CHECK(session.undoSteps() <= steps + 1);
    if (session.undoSteps() > steps) CHECK(session.undo() && std::memcmp(&rig.pattern().chords[0], &was, sizeof was) == 0);
    // B straight away (nothing stepped): still the chord.
    rig.key(Y, true);
    rig.tap(B);
    rig.key(Y, false);
    rig.frames(1);
    CHECK(std::memcmp(&rig.pattern().chords[0], &was, sizeof was) == 0);
    // Y held + A breaks it into loose notes, as the chord is now (a swap first: the swapped chord's keys).
    rig.key(Y, true);
    rig.tap(RIGHT);
    const ChordEvent swapped = rig.pattern().chords[0];
    rig.tap(A);
    CHECK(!roll.picking());
    rig.key(Y, false);
    rig.frames(1);
    const int n = swapped.pitches(keys);
    CHECK(rig.pattern().chords[0].velocity <= 0.f && roll.chordCount() == 0 && roll.noteCount() == n);
    for (int i = 0; i < n; ++i) CHECK(rig.pattern().at(keys[i], swapped.step) >= 0);
    // On a new chord (no chord at the cursor): A does nothing, B calls it off and the pack stepped stays.
    roll.moveCursorTo(60, 10);
    const int before = rig.pattern().used();
    rig.key(Y, true);
    rig.tap(A);
    CHECK(roll.picking());
    if (canvas.ok && scratch.ok) {
        canvas.clear();
        rig.app.draw(canvas.r, *canvas.fonts);
        CHECK(barSays(canvas, scratch, "cancel") && !barSays(canvas, scratch, "notes") && !barSays(canvas, scratch, "as it was"));
    }
    rig.tap(R1);
    const int stepped = session.packIndex();
    rig.tap(B);
    rig.key(Y, false);
    rig.frames(1);
    CHECK(rig.pattern().used() == before && session.packIndex() == stepped && stepped != pack);
}

void testScenes() {
    Rig rig;
    rig.roll();
    rig.listen();
    Session& session = rig.app.session();
    ChordEvent& c = rig.chord(0, 60, 2);
    const ChordPlay set = chordPlayOf(kStrumTight, kOrderDown, 0, 0, 0);
    c.play = set;
    session.sendNoteBar(1, 0, 0);
    int keys[kChordNotes];
    const int n = c.pitches(keys);
    // NEXT SCENE: the copy has them, and so has the scene left behind.
    rig.frames(2);
    rig.render(2000);
    CHECK(session.nextScene() == 1);
    rig.frames(30);
    rig.render(4000);
    CHECK(rig.project().scene == 1 && samePlay(rig.pattern(1).chords[0].play, set) && samePlay(rig.pattern(0).chords[0].play, set));
    // Taken back and made again: one scene, then two, the chord as it was each time.
    CHECK(session.undo());
    rig.frames(30);
    rig.render(4000);
    CHECK(rig.project().sceneCount() == 1 && samePlay(rig.pattern(0).chords[0].play, set));
    CHECK(session.redo());
    rig.frames(30);
    rig.render(4000);
    CHECK(rig.project().sceneCount() == 2 && samePlay(rig.pattern(1).chords[0].play, set));
    // Scene 1's are taken off, so only the copy can strum; the song plays through both.
    rig.pattern(0).chords[0].play = ChordPlay();
    session.sendNotePattern(1, 0);
    rig.project().scene = 0;
    std::vector<Began> heard = rig.playBar(2L * kBar - 2000, true);
    CHECK(static_cast<int>(heard.size()) == 2 * n);
    for (std::size_t k = 0; k < heard.size() && static_cast<int>(heard.size()) == 2 * n; ++k) {
        const std::size_t un = static_cast<std::size_t>(n);
        if (k < un) CHECK(heard[k].frame == 2 * kStep);
        else CHECK(heard[k].frame == kBar + 2 * kStep + static_cast<long>(k - un) * kTight && heard[k].pitch == keys[2 * un - 1 - k]);
    }
    // A cell copied on the SONG screen (tap R1 to copy, tap R1 to paste) takes them too.
    rig.pattern(0).chords[0].play = chordPlayOf(kStrumHalf, kOrderRandom, 10, 25, 50);
    session.sendNotePattern(1, 0);
    session.view = View::Song;
    rig.app.song().moveCursorTo(0, 1);
    rig.tap(R1); // copy
    rig.app.song().moveCursorTo(2, 1);
    rig.tap(R1); // paste
    CHECK(rig.pattern(2).chords[0].velocity > 0.f && samePlay(rig.pattern(2).chords[0].play, chordPlayOf(kStrumHalf, kOrderRandom, 10, 25, 50)));
}

// ---- a bounce ----------------------------------------------------------------------------------------------

// A bounce plays the song once. With HUMAN TIME on the song's first chord its early keys were
// asked for on the song's last step, sounded in its last 12 ms and rang on into the file's tail.
void testABounce() {
    const std::string folder = tempFolder("chordfx");
    const auto read = [&](const std::string& name) {
        std::vector<float> left;
        std::string bytes;
        if (!readTextFile(folder + "/" + name, bytes) || bytes.size() < 44) return left;
        for (std::size_t at = 44; at + 3 < bytes.size(); at += 4) {
            const int low = static_cast<unsigned char>(bytes[at]), high = static_cast<signed char>(bytes[at + 1]);
            left.push_back(static_cast<float>(high * 256 + low) / 32767.f);
        }
        return left;
    };
    const auto loudest = [](const std::vector<float>& v, std::size_t from, std::size_t to) {
        float p = 0.f;
        for (std::size_t i = from; i < to && i < v.size(); ++i) p = std::fmax(p, std::fabs(v[i]));
        return p;
    };
    Rig rig;
    CHECK(rig.app.session().addTrack(TrackKind::Phazed));
    rig.project().track = 1;
    rig.frames(2);
    rig.render(2000);
    Session& session = rig.app.session();
    session.useBounceFolder(folder);
    ChordEvent& c = rig.chord(0, 60, 0, 2.f);
    std::vector<float> made[2];
    for (int time = 0; time < 2; ++time) {
        c.play.time = static_cast<std::uint8_t>(time * 100);
        session.sendNoteBar(1, 0, 0);
        rig.frames(2);
        rig.render(2000);
        if (time) sleep(1); // the files are named by the second
        CHECK(session.startBounce(Session::Bounce::Song));
        session.finishBounce();
        made[time] = read(session.bounceLast());
    }
    const std::size_t bar = static_cast<std::size_t>(kBar);
    CHECK(made[0].size() > bar && made[1].size() == made[0].size()); // no longer for it
    CHECK(loudest(made[0], 0, 3 * kStep) > 0.02f && loudest(made[1], 0, 3 * kStep) > 0.02f);
    CHECK(loudest(made[1], bar - 4 * kStep, made[1].size()) <= loudest(made[0], bar - 4 * kStep, made[0].size()) + 1e-4f); // and nothing at its end that the plain one has not
}

// ---- what is drawn -----------------------------------------------------------------------------------------

// The strip and the hints with X held on a chord, and the chord's mark on the roll: read off
// the drawn screen (a software renderer and the program's own lettering).
void testTheScreen() {
    Rig rig;
    Canvas canvas;
    CHECK(canvas.ok);
    if (!canvas.ok) return;
    rig.roll();
    NoteScreen& roll = rig.app.notes();
    ChordEvent& c = rig.chord(0, 60, 2);
    const auto shot = [&] {
        rig.frames(1);
        canvas.clear();
        rig.app.draw(canvas.r, *canvas.fonts);
        SDL_RenderPresent(canvas.r);
        return canvas.all();
    };
    const auto differ = [&](const std::vector<Uint32>& a, const std::vector<Uint32>& b, int x0, int y0, int x1, int y1) {
        int n = 0;
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) n += a[static_cast<std::size_t>(y * 640 + x)] != b[static_cast<std::size_t>(y * 640 + x)];
        return n;
    };
    const int stripTop = 404, hintsTop = 456; // (the strip's rows and the hints bar, as the stills show them)
    // Where the chord's keys are on the screen: the columns its blocks' last rows are in.
    c.velocity = 0.f;
    const std::vector<Uint32> empty = shot();
    c.velocity = 0.7f;
    const auto columns = [&](const std::vector<Uint32>& with) {
        int bottom = 0;
        for (int y = 0; y < stripTop; ++y)
            if (differ(with, empty, 0, y, 640, y + 1)) bottom = y;
        std::vector<std::pair<int, int>> runs;
        for (int x = 0; x < 640; ++x) {
            if (!differ(with, empty, x, bottom - 6, x + 1, bottom + 1)) continue;
            if (!runs.empty() && runs.back().second == x) runs.back().second = x + 1;
            else runs.push_back({x, x + 1});
        }
        return runs;
    };
    // The mark: a chord with a chord effect set has ONE light corner, on its lowest key (the one
    // under its name); without, none. Its other keys carry no mark.
    const std::vector<Uint32> plain = shot();
    const std::vector<std::pair<int, int>> key = columns(plain);
    int keys[kChordNotes];
    const int n = c.pitches(keys);
    CHECK(n >= 3 && static_cast<int>(key.size()) == n);
    if (static_cast<int>(key.size()) != n) return;
    c.play.time = 10;
    const std::vector<Uint32> marked = shot();
    int light = 0, other = 0;
    for (int y = 0; y < stripTop; ++y)
        for (int x = 0; x < 640; ++x) {
            const std::size_t i = static_cast<std::size_t>(y * 640 + x);
            if (marked[i] == plain[i]) continue;
            ++(marked[i] == Canvas::colour(ui::kText) ? light : other);
        }
    CHECK(light >= 20 && light <= 60); // a corner ten across, once
    CHECK(other > 0 && other <= 12);   // ...and the dark edge beside it
    CHECK(differ(marked, plain, key[0].first, 0, key[0].second, stripTop) == light + other); // all of it on the lowest key
    CHECK(differ(marked, plain, 0, stripTop, 640, 480) > 0); // the strip says so too ("EFFECTS")
    // A ratchet's mark is another thing: lines and a purple edge, no light corner. It too is
    // drawn once, on the key under the name, and the chord's other keys are as a plain chord's.
    c.play = ChordPlay();
    c.ratchet = 3;
    const std::vector<Uint32> ratcheted = shot();
    int lightToo = 0;
    for (int y = 0; y < stripTop; ++y)
        for (int x = 0; x < 640; ++x) {
            const std::size_t i = static_cast<std::size_t>(y * 640 + x);
            lightToo += ratcheted[i] != plain[i] && ratcheted[i] == Canvas::colour(ui::kText);
        }
    CHECK(lightToo == 0 && differ(ratcheted, plain, 0, 0, 640, stripTop) > 0);
    CHECK(differ(ratcheted, plain, key[0].first, 0, key[0].second, stripTop) >= 2 * (key[0].second - key[0].first - 4)); // two lines across the key
    CHECK(differ(ratcheted, plain, 0, 0, key[0].first, stripTop) == 0);
    CHECK(differ(ratcheted, plain, key[0].second, 0, 640, stripTop) == 0); // nothing on any other key
    // THROW's foot stays on every key.
    c.throwTo = 1;
    const std::vector<Uint32> thrownToo = shot();
    for (int i = 0; i < n; ++i) CHECK(differ(thrownToo, ratcheted, key[static_cast<std::size_t>(i)].first, 0, key[static_cast<std::size_t>(i)].second, stripTop) > 0);
    c.throwTo = 0;
    // Nothing writes over the name. Nudged early the chord's lowest key is under its name: the
    // marks go on the next key, and the name's own key is as a plain chord's.
    for (int way = 0; way < 2; ++way) {
        c.ratchet = 0;
        c.play = ChordPlay();
        if (way == 0) c.nudge = -0.45f;
        else c.nudge = 0.f, c.step = 0; // ...as it is on the first step, where the name is inside the top
        const std::vector<Uint32> bare = shot();
        c.ratchet = 4;
        c.play.strum = kStrumTight;
        const std::vector<Uint32> full = shot();
        CHECK(differ(full, bare, 0, 0, key[1].first, stripTop) == 0); // (the name and the lowest key)
        CHECK(differ(full, bare, key[1].first, 0, key[1].second, stripTop) > 40);
        CHECK(differ(full, bare, key[1].second, 0, 640, stripTop) == 0);
    }
    // A chord of one key on the first step: the name is on its only key. The marks are there
    // too, and the name is on top of them, whole.
    {
        const int count = c.count;
        c.count = 1;
        c.ratchet = 0;
        c.play = ChordPlay();
        const std::vector<Uint32> bare = shot();
        int top = 0;
        while (top < stripTop && !differ(bare, empty, key[0].first, top, key[0].second, top + 1)) ++top;
        c.ratchet = 4;
        c.play.time = 10;
        const std::vector<Uint32> full = shot();
        // (the name's letter: what is not purple at the block's top left, and one pixel round it)
        int x0 = 640, x1 = 0, y0 = 480, y1 = 0;
        for (int y = top + 1; y < top + 13; ++y)
            for (int x = key[0].first + 1; x < key[0].first + 12; ++x)
                if (bare[static_cast<std::size_t>(y * 640 + x)] != Canvas::colour(ui::kPurple)) {
                    x0 = x < x0 ? x : x0, x1 = x > x1 ? x : x1, y0 = y < y0 ? y : y0, y1 = y > y1 ? y : y1;
                }
        CHECK(x1 - x0 >= 3 && y1 - y0 >= 5);
        CHECK(differ(full, bare, x0 - 1, y0 - 1, x1 + 2, y1 + 2) == 0);
        CHECK(differ(full, bare, key[0].first, top + 14, key[0].second, stripTop) > 0);
        c.count = count;
    }
    c.step = 2;
    // A ratchet that is not played (the chord is an arpeggio) is not drawn on the roll.
    c.ratchet = 0;
    c.play.strum = kStrumHalf;
    const std::vector<Uint32> arp = shot();
    c.ratchet = 2;
    CHECK(differ(shot(), arp, 0, 0, 640, stripTop) == 0);
    c.play.strum = kStrumTight;
    CHECK(differ(shot(), arp, 0, 0, 640, stripTop) > 0); // (and is, as soon as it would be)
    c.play = ChordPlay();
    c.ratchet = 0;
    // GLIDE's purple corner is on every key, as a note's; the light one stays off (the corner is one).
    c.glide = kGlideQuarter;
    const std::vector<Uint32> gliding = shot();
    int purpleNew = 0, lightNew = 0;
    for (int y = 0; y < stripTop; ++y)
        for (int x = 0; x < 640; ++x) {
            const std::size_t i = static_cast<std::size_t>(y * 640 + x);
            if (gliding[i] == plain[i]) continue;
            purpleNew += gliding[i] == Canvas::colour(ui::kPurple);
            lightNew += gliding[i] == Canvas::colour(ui::kText);
        }
    CHECK(purpleNew > 0 && lightNew == 0);
    for (int i = 0; i < n; ++i) CHECK(differ(gliding, plain, key[static_cast<std::size_t>(i)].first, 0, key[static_cast<std::size_t>(i)].second, stripTop) > 0);
    c.glide = kGlideOff;
    // A chord's glide draws its lines too: each key's slides in from the note before, starting
    // rows above anything the chord draws itself.
    rig.pattern().notes[0] = NoteEvent{0, 60, 1.f, 0.f, 0.8f};
    c.step = 8;
    const std::vector<Uint32> still = shot();
    c.velocity = 0.f;
    const std::vector<Uint32> noChord = shot();
    c.velocity = 0.7f;
    int chordTop = stripTop;
    for (int y = 0; y < stripTop && chordTop == stripTop; ++y)
        if (differ(still, noChord, 0, y, 640, y + 1)) chordTop = y;
    c.glide = kGlideFull;
    const std::vector<Uint32> sliding = shot();
    int trailTop = stripTop;
    for (int y = 0; y < stripTop && trailTop == stripTop; ++y)
        for (int x = 0; x < 640; ++x) {
            const std::size_t i = static_cast<std::size_t>(y * 640 + x);
            if (sliding[i] != still[i] && sliding[i] == Canvas::colour(ui::kPurple)) { trailTop = y; break; }
        }
    CHECK(chordTop < stripTop && trailTop + 40 < chordTop);
    rig.pattern().notes[0] = NoteEvent();
    c.step = 2;
    c.glide = kGlideOff;

    // X held: the strip is the six, and each one picked reads differently; nothing is drawn
    // past the right margin, at its fullest.
    c.play = chordPlayOf(kStrumWide, kOrderUpDown, 100, 100, 100);
    c.ratchet = 4;
    c.throwTo = 2; // SPACE: THROW's widest
    const std::vector<Uint32> letGo = shot();
    rig.key(X, true);
    std::vector<std::vector<Uint32>> strips;
    for (int effect = 0; effect < kChordEffects; ++effect) {
        roll.pickEffect(effect);
        strips.push_back(shot());
        CHECK(differ(strips.back(), letGo, 0, stripTop, 640, hintsTop) > 200);
        for (int before = 0; before < effect; ++before) CHECK(differ(strips[static_cast<std::size_t>(before)], strips.back(), 0, stripTop, 640, hintsTop) > 40);
        // The marker: a brass bar left of the picked row, in its column (six shown; past LEVEL it scrolls).
        const int pos = effect - (effect <= 5 ? 0 : effect - 5);
        const int x = static_cast<int>(kChordFxListX + (pos / 3) * kChordFxColumn) - 8, y = 400 + kChordFxRowTop + (pos % 3) * kChordFxRowH;
        int brass = 0;
        for (int row = y - 3; row < y + 16; ++row)
            for (int col = x; col < x + 3; ++col) brass += canvas.is(col, row, ui::kBrass);
        CHECK(brass >= 20);
        // The margin: nothing in the strip from 633 on.
        int past = 0;
        for (int row = stripTop; row < hintsTop; ++row)
            for (int col = 633; col < 640; ++col) past += !canvas.is(col, row, ui::kBg) && strips.back()[static_cast<std::size_t>(row * 640 + col)] != plain[static_cast<std::size_t>(row * 640 + col)];
        CHECK(past == 0);
    }
    // THROW is on the strip too, at the right: OFF and SPACE read differently there, and nowhere else.
    {
        roll.pickEffect(kFxStrum);
        const std::vector<Uint32> thrown = shot();
        c.throwTo = 0;
        const std::vector<Uint32> notThrown = shot();
        c.throwTo = 2;
        CHECK(differ(thrown, notThrown, static_cast<int>(kChordFxThrowX), stripTop, 640, hintsTop) > 40);
        CHECK(differ(thrown, notThrown, 0, stripTop, static_cast<int>(kChordFxThrowX), hintsTop) == 0);
        roll.pickEffect(kFxLengths);
        strips.back() = shot();
    }
    // The hints with X held on a chord are not a note's, and all four are there: UP / DOWN under
    // the list is the last before THROW's, and the bar's last key (Y, the dice) is at its end.
    const std::vector<Uint32> held = strips.back();
    CHECK(differ(held, letGo, 0, hintsTop, 640, 480) > 100);
    int lastInk = 0;
    for (int x = 0; x < 520; ++x)
        for (int y = hintsTop + 4; y < 478; ++y)
            if (held[static_cast<std::size_t>(y * 640 + x)] == Canvas::colour(ui::kText)) lastInk = x;
    CHECK(lastInk > 160 && lastInk < 236);
    int endInk = 0;
    for (int x = 560; x < 640; ++x)
        for (int y = hintsTop + 4; y < 478; ++y)
            if (held[static_cast<std::size_t>(y * 640 + x)] == Canvas::colour(ui::kText)) endInk = x;
    CHECK(endInk > 600 && endInk < 634);
    rig.key(X, false);
    // On a plain note the hints are the note's own.
    roll.moveCursorTo(80, 9);
    rig.tap(A);
    rig.key(X, true);
    const std::vector<Uint32> onNote = shot();
    CHECK(differ(onNote, held, 0, hintsTop, 640, 480) > 100);
    rig.key(X, false);
}

// The strip's edges, off the drawn screen: what no check held (a review's mutants lived).
void testTheStripsEdges() {
    Rig rig;
    Canvas canvas;
    CHECK(canvas.ok);
    if (!canvas.ok) return;
    rig.roll();
    NoteScreen& roll = rig.app.notes();
    ChordEvent& c = rig.chord(0, 60, 2);
    const auto shot = [&] {
        rig.frames(1);
        canvas.clear();
        rig.app.draw(canvas.r, *canvas.fonts);
        SDL_RenderPresent(canvas.r);
        return canvas.all();
    };
    const int stripTop = 404, hintsTop = 456;
    const auto ink = [&](const std::vector<Uint32>& with, const std::vector<Uint32>& bare, int x0, int x1) {
        int n = 0;
        for (int y = stripTop; y < hintsTop; ++y)
            for (int x = x0; x < x1; ++x) n += with[static_cast<std::size_t>(y * 640 + x)] != bare[static_cast<std::size_t>(y * 640 + x)];
        return n;
    };
    const std::vector<Uint32> bare = shot(); // a plain chord: nothing right of LENGTH
    CHECK(ink(bare, bare, 0, 640) == 0);
    // X let go, thrown to SPACE: what the chord does is said in the room THROW leaves, and where
    // the words do not fit ("LENGTHS 100%") it says how many are on. Nothing runs into THROW.
    c.throwTo = 2;
    const int effectX = static_cast<int>(stripEffectX(true));
    // (Where THROW stands: its label is the last thing on the strip's upper line, and its value begins under it.)
    const auto throwAt = [&](const std::vector<Uint32>& s) {
        int at = 640, last = 640;
        for (int x = 639; x >= effectX; --x) {
            int n = 0;
            for (int y = stripTop; y < stripTop + 22; ++y) n += s[static_cast<std::size_t>(y * 640 + x)] != bare[static_cast<std::size_t>(y * 640 + x)];
            if (n) at = last = x;
            else if (last - x > 6 && at < 640) break;
        }
        return at;
    };
    const auto valueInk = [&](const std::vector<Uint32>& s, int x0, int x1) {
        int n = 0;
        for (int y = stripTop + 24; y < hintsTop; ++y)
            for (int x = x0; x < x1; ++x) n += s[static_cast<std::size_t>(y * 640 + x)] != bare[static_cast<std::size_t>(y * 640 + x)];
        return n;
    };
    for (const ChordPlay& play : {chordPlayOf(0, 0, 0, 0, 100), chordPlayOf(0, 0, 0, 100, 0), chordPlayOf(kStrumWide, kOrderRandom, 100, 100, 100), chordPlayOf(kStrumWide, 0, 0, 0, 0)}) {
        c.play = play;
        const std::vector<Uint32> s = shot();
        const int at = throwAt(s);
        CHECK(at > effectX + 40 && at <= static_cast<int>(kStripThrowX));
        CHECK(valueInk(s, effectX, at - 7) > 30); // it is said
        CHECK(valueInk(s, at - 7, at - 1) == 0);  // ...and stops short of THROW
        CHECK(ink(s, bare, 633, 640) == 0);
    }
    // A nudge's value keeps clear of EFFECTS, as it does of a note's effect: "45% EARLY" is
    // drawn smaller beside it.
    c.play = chordPlayOf(kStrumWide, 0, 0, 0, 0);
    c.nudge = -0.45f;
    for (int thrown = 0; thrown < 2; ++thrown) {
        c.throwTo = static_cast<std::uint8_t>(thrown ? 2 : 0);
        const std::vector<Uint32> s = shot();
        const int x = static_cast<int>(stripEffectX(thrown != 0));
        CHECK(ink(s, bare, static_cast<int>(kStripNudgeX), x - static_cast<int>(kStripSpace)) > 30);
        CHECK(ink(s, bare, x - static_cast<int>(kStripSpace) + 2, x - 1) == 0);
    }
    c.nudge = 0.f;
    c.throwTo = 0;
    // X held, an effect that waits on another (ORDER with STRUM off): picked it is dim, as a
    // value at rest is; not picked it is dimmer still. Never dark where the cursor is.
    c.play = ChordPlay();
    rig.key(X, true);
    const auto letters = [&](const std::vector<Uint32>& s, SDL_Color colour) {
        const int pos = kFxOrder; // first is 0 either way: ORDER stands in the open six, second column
        const int x0 = static_cast<int>(kChordFxListX + (pos / 3) * kChordFxColumn), y0 = stripTop + kChordFxRowTop + (pos % 3) * kChordFxRowH;
        int n = 0;
        for (int y = y0 + 1; y < y0 + kChordFxRowH - 3; ++y)
            for (int x = x0; x < x0 + static_cast<int>(kChordFxColumn) - 12; ++x) n += s[static_cast<std::size_t>(y * 640 + x)] == Canvas::colour(colour);
        return n;
    };
    roll.pickEffect(kFxOrder);
    const std::vector<Uint32> picked = shot();
    roll.pickEffect(kFxRatchet);
    const std::vector<Uint32> notPicked = shot();
    if (getenv("DBG")) std::printf("picked dim %d line %d; not picked dim %d line %d\n", letters(picked, ui::kDim), letters(picked, ui::kLine), letters(notPicked, ui::kDim), letters(notPicked, ui::kLine));
    CHECK(letters(picked, ui::kDim) >= 15 && letters(picked, ui::kLine) == 0);
    CHECK(letters(notPicked, ui::kLine) >= 15 && letters(notPicked, ui::kDim) == 0);
    rig.key(X, false);
}

} // namespace

int main(int argc, char** argv) {
    setenv("SDL_VIDEODRIVER", "dummy", 1);
    setenv("SDL_AUDIODRIVER", "dummy", 1);
    struct Named { const char* name; void (*run)(); };
    const Named all[] = {
        {"testTheList", testTheList}, {"testTheLine", testTheLine}, {"testTheDice", testTheDice}, {"testTheGesture", testTheGesture}, {"testGlide", testGlide},
        {"testThroughTheSession", testThroughTheSession}, {"testTheSongFile", testTheSongFile}, {"testUndo", testUndo},
        {"testSwapBreakAndDrag", testSwapBreakAndDrag}, {"testBPutsTheChordBack", testBPutsTheChordBack}, {"testScenes", testScenes}, {"testTheScreen", testTheScreen}, {"testABounce", testABounce}, {"testTheStripsEdges", testTheStripsEdges},
        {"testRollTheBar", testRollTheBar}, {"testChance", testChance}, {"testCond", testCond}, {"testNoteRatchetTo8", testNoteRatchetTo8},
        {"testSongSwing", testSongSwing}, {"testDivide", testDivide}, {"testSelectAndMove", testSelectAndMove}, {"testOffGridPair", testOffGridPair},
    };
    for (const Named& t : all) {
        bool wanted = argc < 2;
        for (int i = 1; i < argc; ++i) wanted = wanted || std::strcmp(argv[i], t.name) == 0;
        if (!wanted) continue;
        const int before = failures;
        t.run();
        if (failures != before) std::printf("  (in %s)\n", t.name);
    }
    if (failures == 0) std::printf("chordfxapp_test: all passed\n");
    return failures == 0 ? 0 : 1;
}
