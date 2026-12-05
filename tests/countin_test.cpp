// A press aimed at the 1 lands on the 1 (owner, 2026-12-04: "when I hit record and I have a count in, when I
// press a button for a note to hit on the 1 it always misses"). Live recording puts a press on the NEAREST step:
// in a step's first half on it, in its second half on the next. The same holds across a COUNT IN's end (a press
// in the count's last half step is the song's step 1) and across a loop's wrap, and a press is judged by where
// the engine is when it is made, not by the frame's copy of it, which can be a step (or the whole count) behind.
//
// The rig renders in small pieces and updates the app every 256 samples, as the handheld's passes do, so a
// press can come between a step's start and the app's next look at it.
//
// QUANTIZE (owner, 2026-12-04; app/record_quantize.hpp) is here too: below 100% the press keeps its nearest step and
// part of how far from it it was, as its nudge. Everything above runs at the usual 100%, as recording was before.

#include <SDL.h>

#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "apotheca/engine.hpp"
#include "app.hpp"
#include "record_quantize.hpp"
#include "settings_screen.hpp"
#include "song_file.hpp"
#include "temp_folder.hpp"

using namespace apotheca;

static int failures = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);     \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

namespace {

const SDL_Keycode B = SDLK_z, Y = SDLK_a, START = SDLK_RETURN;
constexpr int kPiece = 16;  // samples rendered at a time
constexpr int kFrame = 256; // samples between the app's looks (a pass)

struct Rig {
    std::unique_ptr<Engine> engine{new Engine};
    Input input;
    App app{*engine};
    Uint32 clock = 1000;
    long sinceLook = 0;
    bool looking = true; // false: the app does not look meanwhile (a long pass)

    // Track 1 of `kind`, current, on the PADS tab, a cell of `bars` bars, RECORD on, COUNT IN `count` bars.
    Rig(TrackKind kind, int count, int bars = 1) {
        app.session().view = View::Pattern;
        frames(2);
        CHECK(app.session().addTrack(kind));
        project().track = 1;
        app.session().setCellBars(1, 0, bars);
        app.session().view = View::Pads;
        app.session().setCountIn(count);
        app.session().setMidiRecording(true);
        frames(2);
    }
    void key(SDL_Keycode code, bool down) {
        SDL_Event event = {};
        event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        event.key.keysym.sym = code;
        ButtonEvent press;
        if (input.handle(event, press)) app.onButton(press, input);
    }
    void look() {
        clock += 5;
        app.update(input, clock);
        sinceLook = 0;
    }
    void frames(int count) {
        for (int i = 0; i < count; ++i) run(kFrame);
    }
    // `samples` of sound, the app looking every kFrame of them.
    void run(long samples) {
        while (samples > 0) {
            const int n = samples < kPiece ? static_cast<int>(samples) : kPiece;
            std::vector<float> out(2 * n);
            engine->render(out.data(), n);
            samples -= n;
            sinceLook += n;
            if (looking && sinceLook >= kFrame) look();
        }
    }
    // START tapped: the song counted in. Runs on till the count is heard to begin; returns the samples it took.
    void start() {
        key(START, true);
        look();
        key(START, false);
        look();
        CHECK(project().playing);
    }
    // Runs till `done`, a piece at a time; the samples it took (-1: never).
    template <class F> long until(F done, long most = 48000 * 20) {
        long ran = 0;
        while (!done()) {
            if (ran > most) return -1;
            run(kPiece);
            ran += kPiece;
        }
        return ran;
    }
    Project& project() { return app.project(); }
    Session& session() { return app.session(); }
    DrumPattern& drums(int bar = 0) { return project().tracks[1].drums[0][bar]; }
    NotePattern& notes(int bar = 0) { return project().tracks[1].notes[0][bar]; }
    // Lane 0's hits in bar `bar`.
    std::vector<int> lane0(int bar = 0) {
        std::vector<int> at;
        for (int s = 0; s < kSteps; ++s)
            if (drums(bar).level[0][s] > 0.f) at.push_back(s);
        return at;
    }
    std::vector<int> noteSteps(int pitch, int bar = 0) {
        std::vector<int> at;
        for (int i = 0; i < kMaxNotes; ++i)
            if (notes(bar).notes[i].velocity > 0.f && notes(bar).notes[i].pitch == pitch) at.push_back(notes(bar).notes[i].step);
        return at;
    }
};

// A step's length in samples at the song's tempo.
long stepSamples(Rig& rig) {
    return static_cast<long>(rig.engine->sampleRate() * 60.0 / (rig.session().project.tempo * 4.0) + 0.5);
}

// The samples from the count's first click being heard to the song's step 1: measured once.
long countLength(TrackKind kind, int count) {
    Rig rig(kind, count);
    rig.start();
    rig.until([&] { return rig.engine->countingIn() > 0; });
    return rig.until([&] { return rig.engine->playStep() == 0; });
}

// The song counted in, and a press made `offset` samples from its step 1 (below 0: before it, in the count).
// `fresh`: the app has looked just before the press (otherwise the last look can be up to a pass old).
void pressAtTheOne(Rig& rig, long length, long offset, bool drums, bool fresh = false) {
    rig.start();
    rig.until([&] { return rig.engine->countingIn() > 0; });
    long to = length + offset;
    if (fresh) {
        rig.run(to);
        rig.look();
    } else {
        rig.run(to);
    }
    if (drums) {
        rig.key(Y, true); // the PADS tab's first pad: lane 1
        rig.key(Y, false);
    } else {
        rig.session().padNoteOn(60, 0.8f);
        rig.session().padNoteOff(60);
    }
    rig.frames(4 + static_cast<int>(stepSamples(rig) / kFrame) * 2); // a step or two on
}

// Pressed on the 1, a few ms early, a few tens of ms early, and late: step 1 of the first bar, every time, for
// 1 and 2 bars of count, drums and a synth, the app's copy of where playing is fresh or a pass old.
void testCountInLandsOnTheOne() {
    for (int count = 1; count <= 2; ++count)
        for (int kind = 0; kind < 2; ++kind) {
            const bool drums = kind == 0;
            const TrackKind trackKind = drums ? TrackKind::Drums : TrackKind::Phazed;
            const long length = countLength(trackKind, count);
            CHECK(length > 0);
            Rig probe(trackKind, count);
            const long step = stepSamples(probe);
            const double ms = probe.engine->sampleRate() / 1000.0;
            // early (in the count's last step, from a quarter in: leaning to the 1) .. on the 1 .. late (in step 1's
            // first half)
            const long offsets[] = {-step * 3 / 4 + 2 * kPiece, -step / 2 + 2 * kPiece, -static_cast<long>(40 * ms), -static_cast<long>(20 * ms),
                                    -static_cast<long>(5 * ms), -kPiece, 0, kPiece, static_cast<long>(5 * ms),
                                    static_cast<long>(20 * ms), step / 2 - 2 * kPiece};
            for (long offset : offsets)
                for (int fresh = 0; fresh < 2; ++fresh) {
                    Rig rig(trackKind, count);
                    pressAtTheOne(rig, length, offset, drums, fresh != 0);
                    const std::vector<int> at = drums ? rig.lane0() : rig.noteSteps(60);
                    const bool ok = at == std::vector<int>({0});
                    if (!ok)
                        std::printf("  count %d %s, %+.1f ms from the 1%s: landed on %s%d\n", count, drums ? "drums" : "synth",
                                    offset / ms, fresh ? " (fresh)" : "", at.empty() ? "nothing " : "step ", at.empty() ? 0 : at[0] + 1);
                    CHECK(ok);
                }
        }
}

// More than three quarters of a step before the 1 is in the count: nothing to write it on.
void testCountInEarlyIsNotWritten() {
    const long length = countLength(TrackKind::Drums, 1);
    Rig probe(TrackKind::Drums, 1);
    const long step = stepSamples(probe);
    Rig rig(TrackKind::Drums, 1);
    pressAtTheOne(rig, length, -step * 3 / 4 - 2 * kPiece, true, true);
    CHECK(rig.lane0().empty());
    // ...nor one in the second half of the count's step before its last.
    Rig before(TrackKind::Drums, 1);
    pressAtTheOne(before, length, -step - step / 4, true, true);
    CHECK(before.lane0().empty());
    // ...and a press in the count's last half step with the count called off (START) is not written either.
    Rig stop(TrackKind::Drums, 1);
    stop.start();
    stop.until([&] { return stop.engine->countingIn() > 0; });
    stop.run(length - step / 4);
    stop.look();
    stop.key(Y, true);
    stop.key(Y, false);
    stop.key(START, true);
    stop.look();
    stop.key(START, false);
    stop.frames(20);
    CHECK(!stop.project().playing);
    CHECK(stop.lane0().empty());
    // (and the engine says so: no step, no count)
    const Engine::Where where = stop.engine->where();
    CHECK(where.step == -1 && where.countLeft == -1);
}

// A loop wrapping back to bar 1: a press just after the 1 is on the 1, though the app last looked in step 16
// of the bar before (it was written on step 16, a step early); just before it, on the 1 too.
void testWrapLandsOnTheOne() {
    for (int bars = 1; bars <= 2; ++bars)
        for (int late = 0; late < 3; ++late) // 0: three quarters in; 1: step 1 again; 2: three tenths in (leaning)
            for (int kind = 0; kind < 2; ++kind) {
                const bool drums = kind == 0;
                Rig rig(drums ? TrackKind::Drums : TrackKind::Phazed, 0, bars);
                const long step = stepSamples(rig);
                rig.start();
                // the last bar's step 16, then its second half (early) or step 1 again, a moment in (late)
                CHECK(rig.until([&] { return rig.project().playBar == bars - 1 && rig.engine->playStep() == 15; }) >= 0);
                rig.look();
                rig.looking = false;
                if (late == 1)
                    CHECK(rig.until([&] { return rig.engine->playStep() == 0; }) >= 0);
                else
                    rig.run(late == 2 ? step * 3 / 10 : step * 3 / 4);
                if (drums) {
                    rig.key(Y, true);
                    rig.key(Y, false);
                } else {
                    rig.session().padNoteOn(60, 0.8f);
                    rig.session().padNoteOff(60);
                }
                rig.looking = true;
                rig.frames(4 + static_cast<int>(step / kFrame) * 2);
                const std::vector<int> at = drums ? rig.lane0() : rig.noteSteps(60);
                const bool ok = at == std::vector<int>({0});
                if (!ok) std::printf("  wrap, %d bars, %s, %s: landed elsewhere (%zu)\n", bars, drums ? "drums" : "synth", late == 1 ? "late" : "early", at.size());
                CHECK(ok);
                for (int b = 1; b < bars; ++b) CHECK((drums ? rig.lane0(b) : rig.noteSteps(60, b)).empty());
            }
}

// The lean to the 1 (owner, 2026-12-05: "make that prefer the 1"): only the step before a 1 gives way early. In a
// bar's last step a press a fifth of the way in stays on it (step 16 can still be played); at three tenths it is the
// next bar's 1, inside a two-bar cell too (bar 1's end: bar 2's step 1). In the middle of a bar, three tenths in
// stays on its step.
void testTheLeanToTheOne() {
    for (int drums = 0; drums < 2; ++drums) {
        const auto pressAt = [&](int bar, int at, float part, int bars) {
            Rig rig(drums ? TrackKind::Drums : TrackKind::Phazed, 0, bars);
            const long step = stepSamples(rig);
            rig.start();
            CHECK(rig.until([&] { return rig.project().playBar == bar && rig.engine->playStep() == at; }) >= 0);
            rig.run(static_cast<long>(step * part));
            if (drums) {
                rig.key(Y, true);
                rig.key(Y, false);
            } else {
                rig.session().padNoteOn(60, 0.8f);
                rig.session().padNoteOff(60);
            }
            rig.frames(4 + static_cast<int>(step / kFrame) * 2);
            std::vector<std::vector<int>> out;
            for (int b = 0; b < bars; ++b) out.push_back(drums ? rig.lane0(b) : rig.noteSteps(60, b));
            return out;
        };
        CHECK(pressAt(0, 15, 0.2f, 1) == std::vector<std::vector<int>>({{15}}));
        CHECK(pressAt(0, 15, 0.3f, 1) == std::vector<std::vector<int>>({{0}}));
        CHECK(pressAt(0, 15, 0.3f, 2) == std::vector<std::vector<int>>({{}, {0}}));
        CHECK(pressAt(0, 7, 0.3f, 1) == std::vector<std::vector<int>>({{7}}));
        CHECK(pressAt(0, 7, 0.6f, 1) == std::vector<std::vector<int>>({{8}}));
    }
}

// Ordinary recording in the middle of a bar, the app a pass behind: a press just after step 5 begins is on step 5.
void testMidBarStaleLook() {
    Rig rig(TrackKind::Drums, 0);
    rig.start();
    CHECK(rig.until([&] { return rig.engine->playStep() == 3; }) >= 0);
    rig.look();
    rig.looking = false;
    CHECK(rig.until([&] { return rig.engine->playStep() == 4; }) >= 0);
    rig.key(Y, true);
    rig.key(Y, false);
    rig.looking = true;
    rig.frames(20);
    CHECK(rig.lane0() == std::vector<int>({4}));
}

// A panic in the count or in the song: the engine's read-out says nothing plays (a press then lands nowhere).
void testPanicClearsWhere() {
    for (int counting = 0; counting < 2; ++counting) {
        Rig rig(TrackKind::Drums, counting);
        rig.start();
        CHECK(rig.until([&] { return counting ? rig.engine->where().countLeft >= 0 : rig.engine->where().step >= 0; }) >= 0);
        Command c;
        c.type = Command::Panic;
        c.a = 1;
        CHECK(rig.engine->send(c));
        rig.run(kPiece);
        const Engine::Where where = rig.engine->where();
        CHECK(where.step == -1 && where.countLeft == -1);
    }
}

// ---- QUANTIZE ---------------------------------------------------------------------------------------------

bool near(float a, float b, float within = 0.0005f) { return std::fabs(a - b) <= within; }

// The sums alone. A press 30% of a step late: 0 / .075 / .15 / .225 / .30 at 100 / 75 / 50 / 25 / OFF, before the
// sound card's block is taken back; with it, at 120 BPM (8 ms = 0.064 of a step), (.30 - .064) of each.
void testQuantizeSums() {
    const int strengths[] = {100, 75, 50, 25, 0};
    const float late[] = {0.f, 0.075f, 0.15f, 0.225f, 0.30f};
    CHECK(near(static_cast<float>(kPressLateSeconds), 0.008f, 0.00001f)); // 384 frames at 48 kHz
    const float block = lateStepsAt(120.f);
    CHECK(near(block, 0.064f, 0.00001f));
    CHECK(near(lateStepsAt(60.f), 0.032f, 0.00001f)); // (half the tempo, half the step's share)
    for (int i = 0; i < 5; ++i) {
        CHECK(near(pressNudge(0.30f, strengths[i], 0.f), late[i]));
        CHECK(near(pressNudge(-0.30f, strengths[i], 0.f), -late[i])); // early: before the step
        const float keep = (100.f - strengths[i]) / 100.f;
        CHECK(near(pressNudge(0.30f, strengths[i], block), (0.30f - 0.064f) * keep));
        CHECK(near(pressNudge(-0.30f, strengths[i], block), (-0.30f - 0.064f) * keep));
    }
    // 100% is always on the step, however late or early; never past half a step either way.
    CHECK(pressNudge(0.49f, 100, block) == 0.f && pressNudge(-0.5f, 100, block) == 0.f);
    // ...a plain 0, never -0 (an early press times nothing): a song keeps what 100% writes the same as ever.
    CHECK(!std::signbit(pressNudge(-0.3f, 100, block)) && !std::signbit(pressNudge(0.3f, 100, block)));
    CHECK(pressNudge(-0.5f, 0, block) == -0.5f && pressNudge(0.5f, 0, -0.2f) == 0.5f);
    CHECK(near(pressNudge(0.2f, 0, block), 0.2f - 0.064f) && pressNudge(0.2f, -25, 0.f) == pressNudge(0.2f, 0, 0.f));
}

// The SET row and settings.txt: OFF..100% in 25s, a choice with ends, B its usual 100%; written only when not 100%,
// and read back at the next start. Nonsense in the file is not believed.
void testQuantizeSetting() {
    const std::string folder = tempFolder("quantize");
    {
        Rig rig(TrackKind::Drums, 0);
        Session& session = rig.session();
        session.useProgramFolder(folder);
        CHECK(session.quantize() == 100 && kQuantizeAsBuilt == 100);
        session.setQuantize(125);
        CHECK(session.quantize() == 100);
        session.setQuantize(60); // (to the nearest of its steps)
        CHECK(session.quantize() == 50);
        session.setQuantize(-100);
        CHECK(session.quantize() == 0);
        session.setQuantize(50);
        session.setQuantize(-25);
        CHECK(session.quantize() == 0);
        // The row: RIGHT from OFF to 25, 50, 75, 100 and no further; LEFT back down to OFF; B is 100%.
        session.view = View::Settings;
        SettingsScreen& setup = rig.app.settings();
        setup.goTo(SettingsScreen::kQuantize);
        CHECK(setup.cursorRow() == SettingsScreen::kQuantize && SettingsScreen::groupOf(SettingsScreen::kQuantize) == SettingsScreen::kPlaying);
        CHECK(SettingsScreen::hasUsual(SettingsScreen::kQuantize));
        const int up[] = {25, 50, 75, 100, 100};
        for (int want : up) {
            rig.key(SDLK_RIGHT, true);
            rig.look();
            rig.key(SDLK_RIGHT, false);
            rig.look();
            CHECK(session.quantize() == want);
        }
        const int down[] = {75, 50, 25, 0, 0};
        for (int want : down) {
            rig.key(SDLK_LEFT, true);
            rig.look();
            rig.key(SDLK_LEFT, false);
            rig.look();
            CHECK(session.quantize() == want);
        }
        rig.key(B, true);
        rig.look();
        rig.key(B, false);
        rig.look();
        CHECK(session.quantize() == 100);
        session.setQuantize(75);
        session.keepSettingsNow();
        std::string kept;
        CHECK(readTextFile(folder + "/settings.txt", kept) && kept.find("quantize 75\n") != std::string::npos);
    }
    {
        Rig later(TrackKind::Drums, 0);
        later.session().useProgramFolder(folder);
        later.session().loadSettings();
        CHECK(later.session().quantize() == 75);
        writeTextFile(folder + "/settings.txt", "quantize 30\nquantize 140\n");
        later.session().loadSettings();
        CHECK(later.session().quantize() == 75);
        writeTextFile(folder + "/settings.txt", "quantize 0\n");
        later.session().loadSettings();
        CHECK(later.session().quantize() == 0);
        // Back to 100%: no line at all (a file from before the setting reads as 100%).
        later.session().setQuantize(100);
        later.session().keepSettingsNow();
        std::string kept;
        CHECK(readTextFile(folder + "/settings.txt", kept) && kept.find("quantize") == std::string::npos);
        writeTextFile(folder + "/settings.txt", "stick 80\n");
        later.session().setQuantize(25);
        later.session().loadSettings();
        CHECK(later.session().quantize() == 25); // (no line: what it was is kept, as every setting)
    }
}

// What the last pad press found: the engine's place then, for the sums the test expects.
struct Press {
    float part = 0.f;
    int step = -1;
};

// A press `into` of a step after step 5 (lane 1, or note 60) begins, at `percent`; its place as the engine had it.
Press pressInStep5(Rig& rig, float into, bool drums) {
    const long step = stepSamples(rig);
    rig.start();
    CHECK(rig.until([&] { return rig.engine->playStep() == 4; }) >= 0);
    rig.run(static_cast<long>(step * into));
    Press press;
    press.part = rig.engine->where().part;
    press.step = rig.engine->where().step;
    if (drums) {
        rig.key(Y, true);
        rig.key(Y, false);
    } else {
        rig.session().padNoteOn(60, 0.8f);
        rig.session().padNoteOff(60);
    }
    rig.frames(4 + static_cast<int>(step / kFrame) * 2);
    return press;
}

float noteNudge(Rig& rig, int step) {
    for (int i = 0; i < kMaxNotes; ++i)
        if (rig.notes().notes[i].velocity > 0.f && rig.notes().notes[i].pitch == 60 && rig.notes().notes[i].step == step) return rig.notes().notes[i].nudge;
    return 99.f;
}

// Live, through the pads (a USB keyboard is the same path: hearMidi calls padDrumHit and padNoteOn): late in step 5
// is on step 5, nudged late; early in step 6 (its second half of step 5) on step 6, nudged early (the pending path).
// At 100% no nudge at all, as before.
void testQuantizeLive() {
    const int strengths[] = {100, 75, 50, 25, 0};
    const float block = lateStepsAt(120.f);
    for (int kind = 0; kind < 2; ++kind) {
        const bool drums = kind == 0;
        const TrackKind trackKind = drums ? TrackKind::Drums : TrackKind::Phazed;
        for (int s = 0; s < 5; ++s)
            for (int early = 0; early < 2; ++early) {
                const int percent = strengths[s];
                Rig rig(trackKind, 0);
                rig.session().setQuantize(percent);
                CHECK(rig.project().tempo == 120.f);
                const Press press = pressInStep5(rig, early ? 0.70f : 0.30f, drums);
                CHECK(press.step == 4);
                const int lands = early ? 5 : 4;
                const std::vector<int> at = drums ? rig.lane0() : rig.noteSteps(60);
                CHECK(at == std::vector<int>({lands}));
                const float got = drums ? rig.drums().nudge[0][lands] : noteNudge(rig, lands);
                const float keep = (100.f - percent) / 100.f;
                const float want = ((early ? press.part - 1.f : press.part) - block) * keep;
                // ...which is the plan's 30% late (or early) give or take a piece of rendering.
                const float plan = ((early ? -0.30f : 0.30f) - block) * keep;
                const bool ok = near(got, want, 0.0001f) && near(got, plan, 0.01f);
                if (!ok) std::printf("  QUANTIZE %d%% %s %s: nudge %.4f, wanted %.4f (plan %.4f)\n", percent, drums ? "drums" : "synth", early ? "early" : "late", got, want, plan);
                CHECK(ok);
                if (percent == 100) CHECK(got == 0.f && !std::signbit(got));
                if (percent < 100) CHECK(early ? got < 0.f : got > 0.f);
            }
    }
}

// Another tempo: the block taken back is the same 8 ms, so a larger share of a step at a faster tempo (180 BPM:
// 0.096 of a step) and a smaller at a slower (90: 0.048). OFF, so all of it shows.
void testQuantizeAtAnotherTempo() {
    const float tempos[] = {90.f, 180.f};
    for (float bpm : tempos) {
        Rig rig(TrackKind::Drums, 0);
        rig.session().setTempo(bpm);
        rig.frames(2);
        rig.session().setQuantize(0);
        const Press press = pressInStep5(rig, 0.30f, true);
        CHECK(rig.lane0() == std::vector<int>({4}));
        const float got = rig.drums().nudge[0][4];
        const float block = bpm == 90.f ? 0.048f : 0.096f;
        const bool ok = near(got, press.part - block, 0.0001f);
        if (!ok) std::printf("  QUANTIZE OFF at %.0f BPM: nudge %.4f, wanted %.4f\n", bpm, got, press.part - block);
        CHECK(ok);
    }
}

// A press in a COUNT IN's last half step: on the song's step 1, at QUANTIZE below 100% nudged early by how far
// before it it was (the count plays at the tempo it counts into).
void testQuantizeCountIn() {
    const float block = lateStepsAt(120.f);
    for (int kind = 0; kind < 2; ++kind) {
        const bool drums = kind == 0;
        const TrackKind trackKind = drums ? TrackKind::Drums : TrackKind::Phazed;
        const long length = countLength(trackKind, 1);
        for (int percent = 0; percent <= 100; percent += 50) {
            Rig rig(trackKind, 1);
            rig.session().setQuantize(percent);
            const long step = stepSamples(rig);
            rig.start();
            rig.until([&] { return rig.engine->countingIn() > 0; });
            rig.run(length - step * 3 / 10);
            const Engine::Where where = rig.engine->where();
            CHECK(where.countLeft == 0 && where.step == -1);
            if (drums) {
                rig.key(Y, true);
                rig.key(Y, false);
            } else {
                rig.session().padNoteOn(60, 0.8f);
                rig.session().padNoteOff(60);
            }
            rig.frames(4 + static_cast<int>(step / kFrame) * 2);
            CHECK((drums ? rig.lane0() : rig.noteSteps(60)) == std::vector<int>({0}));
            const float got = drums ? rig.drums().nudge[0][0] : noteNudge(rig, 0);
            const float keep = (100.f - percent) / 100.f;
            const bool ok = near(got, (where.part - 1.f - block) * keep, 0.0001f) && near(got, (-0.30f - block) * keep, 0.01f);
            if (!ok) std::printf("  QUANTIZE %d%% count in, %s: nudge %.4f\n", percent, drums ? "drums" : "synth", got);
            CHECK(ok);
        }
    }
}

// A hit played over one nudged by hand: at 100% the hand's nudge stays (as recording always did); below, the
// press's own.
void testQuantizeOverAHandNudge() {
    for (int percent = 50; percent <= 100; percent += 50) {
        Rig rig(TrackKind::Drums, 0);
        rig.session().setQuantize(percent);
        rig.drums().level[0][4] = 0.8f;
        rig.drums().nudge[0][4] = -0.2f;
        rig.session().sendDrumPattern(1, 0);
        pressInStep5(rig, 0.30f, true);
        CHECK(rig.lane0() == std::vector<int>({4}));
        if (percent == 100) CHECK(rig.drums().nudge[0][4] == -0.2f);
        else CHECK(rig.drums().nudge[0][4] > 0.f);
    }
}

} // namespace

int main() {
    testCountInLandsOnTheOne();
    testCountInEarlyIsNotWritten();
    testWrapLandsOnTheOne();
    testTheLeanToTheOne();
    testMidBarStaleLook();
    testPanicClearsWhere();
    testQuantizeSums();
    testQuantizeSetting();
    testQuantizeLive();
    testQuantizeAtAnotherTempo();
    testQuantizeCountIn();
    testQuantizeOverAHandNudge();
    if (failures == 0) std::printf("countin: all passed\n");
    return failures == 0 ? 0 : 1;
}
