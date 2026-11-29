// X HELD hears a recording for as long as it is held (owner, 2026-11-14: "when you hold X the
// sample is played for the duration you are holding it until the end of the sample").
//
// The engine: Command::StopAudition fades what a held audition (a Trigger with e = 1) started on a
// drum lane, and nothing else there. The app: the SAMPLER page, the KIT page, the recordings
// list on both, the drum grid's lane name and empty step, the FX screen and the piano roll's
// empty place on a sampler track. A tap is heard Session::kAuditionMs; held, until let go or the
// recording ends; another screen or track, Play, a new song or panic let it go.
//
// The app's clock and the sound are run side by side: each 16 ms frame is followed by 16 ms of
// sound (768 frames at 48 kHz), so a length heard in the sound is a length on the clock.

#include <SDL.h>

#include <stdlib.h>
#include <sys/stat.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "apotheca/engine.hpp"
#include "app.hpp"
#include "chords.hpp"
#include "mod_knob.hpp"
#include "mods.hpp"
#include "samples.hpp"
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

const SDL_Keycode A = SDLK_x, X = SDLK_s, UP = SDLK_UP;
const int kFrameMs = 16, kFrameSound = 768; // one screen frame, and the sound it lasts
const float kQuiet = 1e-4f;

std::vector<float> tone(float seconds, float level) {
    std::vector<float> out(static_cast<std::size_t>(seconds * 48000.f));
    for (std::size_t i = 0; i < out.size(); ++i) out[i] = level * std::sin(0.5f + 6.2831853f * 220.f * static_cast<float>(i) / 48000.f);
    return out;
}

// A tone at one pitch, for telling a multisample's zones apart by ear.
std::vector<float> toneAt(float freq, float seconds) {
    std::vector<float> out(static_cast<std::size_t>(seconds * 48000.f));
    for (std::size_t i = 0; i < out.size(); ++i) out[i] = 0.25f * std::sin(0.5f + 6.2831853f * freq * static_cast<float>(i) / 48000.f);
    return out;
}

std::unique_ptr<SampleData> toneData(float seconds, float level) {
    std::unique_ptr<SampleData> s(new SampleData);
    s->data = tone(seconds, level);
    return s;
}

// The last sample of the left side above kQuiet, in ms from the start of `out` (-1: none).
int lastHeardMs(const std::vector<float>& out) {
    for (std::size_t i = out.size(); i >= 2; i -= 2)
        if (std::fabs(out[i - 2]) > kQuiet) return static_cast<int>((i - 2) / 2 / 48);
    return -1;
}

// The biggest step from one sample to the next, left side, from frame `from` to `to`.
float biggestStep(const std::vector<float>& out, int from, int to) {
    float most = 0.f;
    for (int i = from + 1; i < to && 2 * static_cast<std::size_t>(i) < out.size(); ++i) {
        const float step = std::fabs(out[2 * static_cast<std::size_t>(i)] - out[2 * static_cast<std::size_t>(i - 1)]);
        most = step > most ? step : most;
    }
    return most;
}

// The loudest sample, left side, between two times in ms.
float peakIn(const std::vector<float>& out, int fromMs, int toMs) {
    float most = 0.f;
    for (std::size_t i = static_cast<std::size_t>(fromMs) * 48; i < static_cast<std::size_t>(toMs) * 48 && 2 * i < out.size(); ++i)
        most = std::fabs(out[2 * i]) > most ? std::fabs(out[2 * i]) : most;
    return most;
}

std::vector<float> renderOf(Engine& engine, int frames) {
    std::vector<float> out(2 * static_cast<std::size_t>(frames));
    for (int at = 0; at < frames; at += 256) engine.render(out.data() + 2 * at, frames - at < 256 ? frames - at : 256);
    return out;
}

Command trigger(int lane, bool audition, int ratchet = 0) {
    Command c;
    c.type = Command::Trigger;
    c.track = 0;
    c.a = lane;
    c.value = 1.f;
    c.bar = ratchet;
    c.e = audition ? 1 : 0;
    return c;
}

Command stopAudition(int lane) {
    Command c;
    c.type = Command::StopAudition;
    c.track = 0;
    c.a = lane;
    return c;
}

// ---- the engine --------------------------------------------------------------------------

void testTheEngineStopsAHeldAudition() {
    std::unique_ptr<Engine> engine(new Engine);
    CHECK(engine->setLaneSample(0, 2, toneData(2.f, 0.5f)));
    renderOf(*engine, 256);
    // A held audition: still sounding at half a second (a tap's 0.35 s is the app's, not the engine's).
    engine->send(trigger(2, true));
    std::vector<float> out = renderOf(*engine, 24000);
    CHECK(lastHeardMs(out) >= 499);
    // Let go: gone within a few ms, by a fade, not a cut.
    engine->send(stopAudition(2));
    out = renderOf(*engine, 4800);
    const int gone = lastHeardMs(out);
    CHECK(gone >= 1 && gone <= 5);
    CHECK(biggestStep(out, 0, 400) < 0.02f); // a 220 Hz tone at this level moves 0.0075 a sample; a cut would be 0.3
    CHECK(biggestStep(out, 0, 400) > 0.f);

    // A hit that is not an audition (a tap from the list, a hit by hand) is not stopped.
    engine->send(trigger(2, false));
    renderOf(*engine, 4800);
    engine->send(stopAudition(2));
    out = renderOf(*engine, 24000);
    CHECK(lastHeardMs(out) >= 499);
    // An audition, then a hit on the same lane: the hit is not the audition's, and plays on.
    engine->send(trigger(2, true));
    renderOf(*engine, 4800);
    engine->send(trigger(2, false));
    renderOf(*engine, 480);
    engine->send(stopAudition(2));
    out = renderOf(*engine, 24000);
    CHECK(lastHeardMs(out) >= 499);
    // A hit that carries the audition's sound on (it starts where the sound has got to) takes it
    // over: the sound is the hit's now, and is not stopped.
    Command from = trigger(2, true);
    from.b = 2500; // a quarter in
    engine->send(from);
    Command on = trigger(2, false);
    on.b = 2500;
    engine->send(on);
    renderOf(*engine, 256);
    engine->send(stopAudition(2));
    out = renderOf(*engine, 24000);
    CHECK(lastHeardMs(out) >= 499);
    // Another lane's stop leaves it alone; another track's too.
    engine->send(trigger(2, true));
    renderOf(*engine, 480);
    engine->send(stopAudition(3));
    Command other = stopAudition(2);
    other.track = 5;
    engine->send(other);
    out = renderOf(*engine, 24000);
    CHECK(lastHeardMs(out) >= 499);
    engine->send(stopAudition(2));
    out = renderOf(*engine, 4800);
    CHECK(lastHeardMs(out) <= 5);
    // Nonsense is refused, not a crash.
    engine->send(stopAudition(-1));
    engine->send(stopAudition(kDrumLanes));
    Command away = stopAudition(0);
    away.track = kNumTracks;
    engine->send(away);
    renderOf(*engine, 256);
}

// A pattern's hit on the lane, the song playing, is not stopped by an audition let go.
void testAPatternHitIsNotStopped() {
    std::unique_ptr<Engine> engine(new Engine);
    CHECK(engine->setLaneSample(0, 2, toneData(1.5f, 0.5f)));
    Command step;
    step.type = Command::SetStep;
    step.track = 0;
    step.a = 2;
    step.b = 0;
    step.value = 1.f;
    engine->send(step);
    renderOf(*engine, 256);
    Command play;
    play.type = Command::Play;
    play.b = 1;
    engine->send(play);
    renderOf(*engine, 4800);
    engine->send(stopAudition(2));
    const std::vector<float> out = renderOf(*engine, 24000);
    CHECK(lastHeardMs(out) >= 499);
}

// A held audition with a ratchet: its pieces still waiting are not played once it is let go.
void testItsRatchetIsNotPlayedOn() {
    std::unique_ptr<Engine> engine(new Engine);
    CHECK(engine->setLaneSample(0, 2, toneData(0.02f, 0.5f))); // each piece is over in 20 ms
    renderOf(*engine, 256);
    engine->send(trigger(2, true, 4)); // four pieces in a step (6000 frames at 120): one every 1500
    renderOf(*engine, 256);
    engine->send(stopAudition(2));
    std::vector<float> out = renderOf(*engine, 12000);
    CHECK(lastHeardMs(out) <= 20);
    // ...and a plain hit's ratchet is played on: its last piece 93 ms on.
    engine->send(trigger(2, false, 4));
    renderOf(*engine, 256);
    engine->send(stopAudition(2));
    out = renderOf(*engine, 12000);
    CHECK(lastHeardMs(out) > 90);
}

// A drum lane plays one sound at a time: any new hit chokes the one before (as it always did), and
// X held is no different. So an audition always takes the lane's sound, whether it starts
// elsewhere (the hit fades at the press) or exactly where the hit's sound has got to (the slice
// join: the sound carries on as the audition's). Either way the let go leaves the lane quiet, and
// before it the lane sounds: the join is not a case where a hit is stopped that would otherwise play.
void testAnAuditionTakesTheLane() {
    for (int joined = 0; joined < 2; ++joined) {
        std::unique_ptr<Engine> engine(new Engine);
        CHECK(engine->setLaneSample(0, 2, toneData(2.f, 0.5f)));
        renderOf(*engine, 256);
        engine->send(trigger(2, false)); // a hit
        renderOf(*engine, 12000);
        Command from = trigger(2, true); // X: from where the hit has got to (a quarter in), or the middle
        from.b = joined ? 2500 : 5000;
        engine->send(from);
        std::vector<float> out = renderOf(*engine, 4800);
        CHECK(lastHeardMs(out) >= 99);
        CHECK(biggestStep(out, 0, 4800) < 0.05f); // no click either way
        engine->send(stopAudition(2));
        out = renderOf(*engine, 24000);
        CHECK(lastHeardMs(out) <= 5);
    }
}

// ---- the app -----------------------------------------------------------------------------

struct Rig {
    std::unique_ptr<Engine> engine{new Engine};
    Input input;
    App app{*engine};
    Uint32 clock = 1000;
    std::vector<float> heard; // the sound since the last listen()

    explicit Rig(const std::string& folder) { app.session().useSampleFolder(folder); }
    void key(SDL_Keycode code, bool down) {
        SDL_Event event = {};
        event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        event.key.keysym.sym = code;
        ButtonEvent press;
        if (input.handle(event, press)) app.onButton(press, input);
    }
    void tap(SDL_Keycode code) { key(code, true); key(code, false); }
    // `ms` of the program, a frame and its sound at a time.
    void run(int ms) {
        for (int at = 0; at < ms; at += kFrameMs) {
            clock += kFrameMs;
            app.update(input, clock);
            std::vector<float> out(2 * kFrameSound);
            engine->render(out.data(), kFrameSound);
            heard.insert(heard.end(), out.begin(), out.end());
        }
    }
    // Quiet first: what rang before has died away, and the sound kept from here.
    void listen() {
        run(4000);
        heard.clear();
    }
    int heardMs() const { return lastHeardMs(heard); }
    Session& session() { return app.session(); }
    Project& project() { return app.project(); }
};

bool near(int ms, int want, int within = 25) {
    const bool is = ms >= want - within && ms <= want + within;
    if (!is || std::getenv("HEAR_PRINT")) std::printf("    heard %d ms, wanted %d (within %d)\n", ms, want, within);
    return is;
}

// The gestures, the same on every page: a tap 350 ms, held 2 s two seconds, a short recording
// held to its end, held again from the top, a tap and then a hold, a screen change while held.
// `hold` presses X on the page (and lets go). `away` puts another screen up.
template <class Hold, class Away, class Back>
void theGestures(Rig& rig, const char* page, Hold hold, Away away, Back back, const std::function<void(const char*)>& useRecording) {
    std::printf("  %s\n", page);
    useRecording("long");
    rig.listen();
    // A tap: a moment, as before.
    hold(true);
    hold(false);
    rig.run(1500);
    CHECK(near(rig.heardMs(), static_cast<int>(Session::kAuditionMs)));
    // Held two seconds: two seconds.
    rig.listen();
    hold(true);
    rig.run(2000);
    CHECK(rig.session().hearingHeld());
    hold(false);
    rig.run(1500);
    CHECK(near(rig.heardMs(), 2000, 10)); // stopped in the frame X is seen let go, not the next
    CHECK(!rig.session().hearingHeld());
    // Held for longer than a 0.4 s recording: it ends by itself.
    useRecording("short");
    rig.listen();
    hold(true);
    rig.run(2000);
    hold(false);
    rig.run(500);
    CHECK(near(rig.heardMs(), 400));
    useRecording("long");
    // Held, let go, held again at once: from the top, and heard for the second hold.
    rig.listen();
    hold(true);
    rig.run(600);
    hold(false);
    rig.run(16);
    hold(true);
    rig.run(800);
    hold(false);
    rig.run(1500);
    CHECK(near(rig.heardMs(), 600 + 16 + 800, 40));
    // A tap, then a hold before the tap's moment is over: the tap's end does not cut the hold.
    rig.listen();
    hold(true);
    hold(false);
    rig.run(96);
    hold(true);
    rig.run(1000);
    hold(false);
    rig.run(1500);
    CHECK(near(rig.heardMs(), 96 + 1000, 40));
    // Another screen up while X is held: it stops there.
    rig.listen();
    hold(true);
    rig.run(800);
    away();
    rig.run(1500);
    CHECK(near(rig.heardMs(), 800, 40));
    CHECK(!rig.session().hearingHeld());
    hold(false);
    back();
    rig.run(32);
}

// The list's preview stops as soon as the cursor moves on (owner, 2026-11-15), onto a folder too,
// out of the folder, or with B: none of those puts another recording on to take the lane over.
void testThePreviewStopsWhenTheCursorMovesOn() {
    const std::string folder = tempFolder("hear");
    mkdir((folder + "/drums").c_str(), 0755);
    mkdir((folder + "/drums/inner").c_str(), 0755);
    writeWav(folder + "/drums/long.wav", tone(3.f, 0.25f), 48000);
    writeWav(folder + "/drums/inner/x.wav", tone(0.4f, 0.25f), 48000);
    writeWav(folder + "/drums/next.wav", tone(3.f, 0.25f), 48000);
    Rig rig(folder);
    Session& session = rig.session();
    session.view = View::Device;
    rig.project().track = 0;
    rig.app.kit().goTo(3, KitScreen::kSound);
    session.setLaneSample(0, 3, "drums/long");
    const SamplePicker& list = rig.app.kit().picker();
    const auto preview = [&] { // up onto INNER (a folder: nothing goes on), back down onto LONG: its preview
        rig.tap(UP);
        rig.listen();
        rig.tap(SDLK_DOWN);
        CHECK(list.under() && list.under()->name == "drums/long");
        rig.run(496);
    };
    rig.tap(A);
    CHECK(list.isOpen() && list.depth() == 1 && list.under() && list.under()->name == "drums/long");
    preview(); // up onto the folder: stopped
    rig.tap(UP);
    rig.run(3000);
    CHECK(near(rig.heardMs(), 496));
    rig.tap(SDLK_DOWN);
    preview(); // out to SAMPLES: stopped
    rig.tap(SDLK_LEFT);
    rig.run(3000);
    CHECK(near(rig.heardMs(), 496));
    rig.tap(SDLK_RIGHT); // (in again: back on LONG, which goes on and plays)
    // The song started meanwhile (Play lets it go), and the next row goes on to be heard in the beat
    // (nothing of it here: the lane has no hits).
    preview();
    rig.tap(SDLK_RETURN);
    rig.run(208);
    rig.tap(SDLK_DOWN);
    CHECK(list.under() && list.under()->name == "drums/next");
    rig.run(3000);
    rig.tap(SDLK_RETURN);
    CHECK(near(rig.heardMs(), 704));
    rig.tap(UP);
    preview(); // B: the list shut, what was on put back, and its preview stopped
    rig.tap(SDLK_z);
    rig.run(3000);
    CHECK(!list.isOpen() && near(rig.heardMs(), 496));
}

void testThePages() {
    const std::string folder = tempFolder("hear");
    writeWav(folder + "/long.wav", tone(3.f, 0.25f), 48000);
    writeWav(folder + "/short.wav", tone(0.4f, 0.25f), 48000);
    Rig rig(folder);
    Session& session = rig.session();
    const auto x = [&](bool down) { rig.key(X, down); };
    const auto pattern = [&] { session.view = View::Pattern; };
    const auto device = [&] { session.view = View::Device; };

    // The KIT page, lane 4.
    session.view = View::Device;
    rig.project().track = 0;
    rig.app.kit().goTo(3, KitScreen::kSound);
    theGestures(rig, "kit", x, pattern, device, [&](const char* name) { session.setLaneSample(0, 3, name); });

    // The kit's list of recordings: X there is the same.
    session.setLaneSample(0, 3, "long");
    rig.listen();
    rig.tap(A);
    CHECK(rig.app.kit().picker().isOpen());
    rig.listen();
    x(true);
    rig.run(1200);
    x(false);
    rig.run(1500);
    CHECK(near(rig.heardMs(), 1200));
    rig.listen();
    x(true);
    x(false);
    rig.run(1500);
    CHECK(near(rig.heardMs(), 350));
    // Arriving on a row (not X) plays HALF of it (owner, 2026-11-15; it played whole): up to the
    // built-in drum, down to "long" again: 1.5 s of its 3.
    rig.tap(UP);
    rig.listen();
    rig.tap(SDLK_DOWN);
    rig.run(4000);
    CHECK(near(rig.heardMs(), 1500));
    // ...and its line stops there too.
    rig.tap(UP);
    rig.listen();
    rig.tap(SDLK_DOWN);
    rig.run(1488);
    CHECK(rig.app.kit().playhead().at(rig.clock) > 0.45f);
    rig.run(48);
    CHECK(rig.app.kit().playhead().at(rig.clock) < 0.f);
    // X while it plays: on to its end, not begun again (a tap or held, the same).
    rig.tap(UP);
    rig.listen();
    rig.tap(SDLK_DOWN);
    rig.run(1000);
    x(true);
    rig.run(100);
    x(false);
    rig.run(4000);
    CHECK(near(rig.heardMs(), 3000));
    // The cursor moving on stops it at once: half a second of "long", then "short" (0.4 s: heard 0.35, a tap's moment at least).
    rig.tap(UP);
    rig.listen();
    rig.tap(SDLK_DOWN);
    rig.run(496);
    rig.tap(SDLK_DOWN);
    rig.run(3000);
    CHECK(near(rig.heardMs(), 496 + 350));
    // ...and moving up onto the first row stops it too (the built-in drum is then heard whole, as a tap of it always is).
    // Nothing playing any more: X is heard for as long as it is held, from the top.
    rig.listen();
    x(true);
    rig.run(300);
    x(false);
    rig.run(1500);
    CHECK(near(rig.heardMs(), 350)); // ("short": a tap's moment, from the top)
    rig.tap(UP);
    rig.tap(A);
    session.setLaneSample(0, 3, "long");

    // The kit's line across the picture stops where the sound does.
    rig.listen();
    x(true);
    rig.run(1504);
    CHECK(std::fabs(rig.app.kit().playhead().at(rig.clock) - 0.5f) < 0.02f);
    x(false);
    rig.run(32);
    CHECK(rig.app.kit().playhead().at(rig.clock) < 0.f);
    // A tap: 350 ms of it.
    rig.listen();
    x(true);
    x(false);
    rig.run(320);
    CHECK(rig.app.kit().playhead().at(rig.clock) > 0.f);
    rig.run(48);
    CHECK(rig.app.kit().playhead().at(rig.clock) < 0.f);

    // Two lanes tapped in a moment: each is stopped at its own 350 ms.
    session.setLaneSample(0, 4, "long");
    rig.listen();
    x(true);
    x(false);
    rig.run(96);
    rig.app.kit().goTo(4, KitScreen::kSound);
    x(true);
    x(false);
    rig.run(1500);
    CHECK(near(rig.heardMs(), 96 + 350));
    // ...the first not cut short by the second: both are heard together (two tones a little apart
    // in phase: near twice one's peak), then the second alone.
    CHECK(peakIn(rig.heard, 200, 300) > 1.5f * peakIn(rig.heard, 360, 420));
    // Five lanes tapped in a moment (four wait to stop at once): each stopped all the same.
    for (int lane = 0; lane < 5; ++lane) session.setLaneSample(0, lane, "long");
    rig.listen();
    for (int lane = 0; lane < 5; ++lane) {
        rig.app.kit().goTo(lane, KitScreen::kSound);
        x(true);
        x(false);
        rig.run(16);
    }
    rig.run(3500);
    CHECK(rig.heardMs() > 0 && rig.heardMs() < 64 + 350 + 25);
    for (int lane = 0; lane < 5; ++lane)
        if (lane != 3) session.setLaneSample(0, lane, "");
    rig.app.kit().goTo(3, KitScreen::kSound);

    // Another track picked while X is held (another drum track: the same page): it stops.
    CHECK(session.addTrack(TrackKind::Drums));
    session.setLaneSample(1, 3, "long");
    rig.project().track = 0;
    rig.listen();
    x(true);
    rig.run(800);
    rig.project().track = 1;
    rig.run(1500);
    CHECK(near(rig.heardMs(), 800, 40));
    x(false);
    rig.run(32);
    rig.project().track = 0;

    // Play while it is held: it stops (the song does not carry it on).
    rig.listen();
    x(true);
    rig.run(800);
    session.togglePlay(false);
    rig.run(1500);
    session.togglePlay(false);
    x(false);
    CHECK(near(rig.heardMs(), 800, 40));
    // Panic: let go, and nothing waits to stop.
    rig.listen();
    x(true);
    rig.run(800);
    session.panic(true);
    CHECK(!session.hearingHeld() && session.heardEnds() == rig.clock);
    session.panic(false);
    x(false);
    rig.run(32);

    // The drum grid: X on a lane's name, and on an empty step.
    session.view = View::Pattern;
    rig.app.drums().moveCursorTo(3, -1);
    theGestures(rig, "drum grid, lane name", x, device, pattern, [&](const char* name) { session.setLaneSample(0, 3, name); });
    session.setLaneSample(0, 3, "long");
    rig.app.drums().moveCursorTo(3, 6);
    CHECK(rig.app.drums().level(3, 6) == 0.f);
    theGestures(rig, "drum grid, empty step", x, device, pattern, [&](const char* name) { session.setLaneSample(0, 3, name); });
    // In the slice view, an empty step: its slice (a sixteenth of 9.6 s, 600 ms), for as long as X is held.
    writeWav(folder + "/break.wav", tone(9.6f, 0.25f), 48000);
    session.setLaneSample(0, 3, "break");
    rig.run(32);
    rig.app.drums().moveCursorTo(3, 6);
    rig.tap(SDLK_q); // L1: the slice view
    CHECK(rig.app.drums().slicing());
    rig.app.drums().moveCursorTo(3, 6);
    rig.listen();
    x(true);
    x(false);
    rig.run(1500);
    CHECK(near(rig.heardMs(), 350));
    rig.listen();
    x(true);
    rig.run(448);
    x(false);
    rig.run(1500);
    CHECK(near(rig.heardMs(), 448));
    rig.listen();
    x(true);
    rig.run(1500);
    x(false);
    rig.run(500);
    CHECK(near(rig.heardMs(), 600));
    rig.tap(SDLK_q);
    CHECK(!rig.app.drums().slicing());
    // On a hit X held is the step effects' hold, and the hit is heard as the pattern plays it: whole.
    session.setLaneSample(0, 3, "long");
    rig.app.drums().setStep(3, 6, 1.f);
    rig.app.drums().moveCursorTo(3, 6);
    rig.listen();
    x(true);
    rig.run(500);
    x(false);
    rig.run(3500);
    CHECK(rig.heardMs() > 2900);
    rig.app.drums().setStep(3, 6, 0.f);
    // Song change while held: it stops, nothing waits.
    rig.app.drums().moveCursorTo(3, -1);
    rig.listen();
    x(true);
    rig.run(800);
    session.newSong();
    CHECK(!session.hearingHeld());
    rig.run(1500);
    CHECK(near(rig.heardMs(), 800, 40));
    x(false);
    rig.run(32);
}

void testTheSampler() {
    const std::string folder = tempFolder("hear");
    writeWav(folder + "/long.wav", tone(3.f, 0.25f), 48000);
    writeWav(folder + "/short.wav", tone(0.4f, 0.25f), 48000);
    Rig rig(folder);
    Session& session = rig.session();
    CHECK(session.addTrack(TrackKind::Sampler));
    rig.project().track = 1;
    session.setSamplerSetting(1, sampler::Release, 0); // let go, it stops (in 2 ms)
    session.view = View::Device;
    const auto x = [&](bool down) { rig.key(X, down); };
    const auto use = [&](const char* name) { session.setTrackSample(1, name); session.finishStretching(); };
    theGestures(rig, "sampler", x, [&] { session.view = View::Pattern; }, [&] { session.view = View::Device; }, use);

    // Its list.
    use("long");
    rig.listen();
    rig.tap(A);
    CHECK(rig.app.sampler().picker().isOpen());
    rig.listen();
    x(true);
    rig.run(1200);
    x(false);
    rig.run(1500);
    CHECK(near(rig.heardMs(), 1200));
    // Arriving on it plays half of what a note plays (START to END at middle C: 1.5 s of 3); X while
    // it plays, on to END. With START at 50%: half of the half. Each arrival reads off the app thread, so
    // the preview is measured from where it lands.
    const auto landed = [&] {
        int at = -1;
        for (int i = 0; i < 500 && at < 0; ++i) {
            rig.run(16);
            SDL_Delay(2);
            if (!session.trackLoading(1)) at = static_cast<int>(rig.heard.size() / 2 / 48);
        }
        CHECK(at >= 0);
        return at;
    };
    rig.tap(UP); // NO RECORDING
    rig.listen();
    rig.tap(SDLK_DOWN);
    const int land1 = landed();
    rig.run(4000);
    CHECK(near(rig.heardMs(), land1 + 1500, 40));
    rig.tap(UP);
    rig.listen();
    rig.tap(SDLK_DOWN);
    const int land2 = landed();
    rig.run(800);
    x(true);
    x(false);
    rig.run(4000);
    CHECK(near(rig.heardMs(), land2 + 3000, 40));
    session.setSamplerSetting(1, sampler::Start, 50);
    rig.tap(UP);
    rig.listen();
    rig.tap(SDLK_DOWN);
    const int land3 = landed();
    rig.run(4000);
    CHECK(near(rig.heardMs(), land3 + 750, 40));
    session.setSamplerSetting(1, sampler::End, 60); // START to END is a tenth: 0.3 s, so a moment's 0.35 at least (it ends by itself at END)
    rig.tap(UP);
    rig.listen();
    rig.tap(SDLK_DOWN);
    const int land4 = landed();
    rig.run(4000);
    CHECK(near(rig.heardMs(), land4 + 300, 40));
    session.setSamplerSetting(1, sampler::Start, 0);
    session.setSamplerSetting(1, sampler::End, 100);
    rig.tap(A);

    // The line: on while held, past what a tap gave it; gone once let go and the release has run.
    use("long");
    rig.listen();
    x(true);
    rig.run(1504);
    CHECK(std::fabs(rig.app.sampler().playhead().at(rig.clock) - 0.5f) < 0.02f);
    x(false);
    rig.run(32);
    CHECK(rig.app.sampler().playhead().at(rig.clock) < 0.f);
    // A setting turned while X holds it is heard on the held note: it stays held.
    rig.listen();
    x(true);
    rig.run(500);
    session.setSamplerSetting(1, sampler::Tune, 5);
    rig.app.sampler().goTo(1 + sampler::Tune);
    rig.key(A, true);
    rig.key(UP, true);
    rig.key(UP, false);
    rig.key(A, false);
    rig.run(1000);
    CHECK(session.hearingHeld());
    CHECK(rig.app.sampler().playhead().at(rig.clock) > 0.f); // and so does its line
    x(false);
    rig.run(1500);
    CHECK(near(rig.heardMs(), 1500, 40));
    rig.app.sampler().goTo(0);

    // The FX screen and the piano roll's empty place, on a sampler track: the same.
    session.view = View::Effects;
    rig.run(32);
    theGestures(rig, "fx", x, [&] { session.view = View::Pattern; }, [&] { session.view = View::Effects; }, use);
    session.view = View::Pattern;
    rig.run(32);
    theGestures(rig, "piano roll, an empty place", x, [&] { session.view = View::Device; }, [&] { session.view = View::Pattern; }, use);
}

// The FX screen on a drum track: lane 1.
void testTheFxScreenOnDrums() {
    const std::string folder = tempFolder("hear");
    writeWav(folder + "/long.wav", tone(3.f, 0.25f), 48000);
    writeWav(folder + "/short.wav", tone(0.4f, 0.25f), 48000);
    Rig rig(folder);
    Session& session = rig.session();
    rig.project().track = 0;
    session.view = View::Effects;
    theGestures(rig, "fx, drums", [&](bool down) { rig.key(X, down); }, [&] { session.view = View::Pattern; }, [&] { session.view = View::Effects; },
                [&](const char* name) { session.setLaneSample(0, 0, name); });
}

// The built-in kit tapped is heard whole, as it always was (its cymbal is 1.8 s): the 350 ms tap is
// for a recording. Held and let go, it stops all the same.
void testTheBuiltInDrumTapped() {
    Rig rig(tempFolder("hear"));
    Session& session = rig.session();
    rig.project().track = 0;
    const auto x = [&](bool down) { rig.key(X, down); };
    const auto tapped = [&](const char* where, int lane) {
        std::printf("  %s\n", where);
        rig.listen();
        x(true);
        x(false);
        rig.run(16);
        CHECK(!session.hearingHeld() && session.heardEnds() == 0); // let go, and nothing stops it
        rig.run(2500);
        CHECK(rig.heardMs() > (lane == 7 ? 1700 : 500));
        rig.listen();
        x(true);
        rig.run(800);
        x(false);
        rig.run(2000);
        if (lane == 7) CHECK(near(rig.heardMs(), 800, 40));
    };
    session.view = View::Device;
    rig.app.kit().goTo(7, KitScreen::kSound);
    tapped("kit", 7);
    session.view = View::Pattern;
    rig.app.drums().moveCursorTo(7, -1);
    tapped("drum grid, lane name", 7);
    rig.app.drums().moveCursorTo(7, 5);
    tapped("drum grid, empty step", 7);
    session.view = View::Effects;
    tapped("fx (the kick, 0.6 s)", 0);
}

// X sounds for as long as it is held wherever it plays something, and over the song while it plays (gesture audit
// G33): the synth's DEVICE stops (a fixed moment before, and nothing while playing), FX and the MOD tab on a synth,
// the roll's note and chord (a chord was silent while playing; its keys are now held together). A tap is still a
// moment. A MOD held is still run only while stopped (call E, 2026-11-15). A on a drum lane's name is silent.
void testXHoldsWhatItPlays() {
    Rig rig(tempFolder("hear"));
    Session& session = rig.session();
    CHECK(session.addTrack(TrackKind::Phazed)); // track 1
    rig.project().track = 1;
    const auto x = [&](bool down) { rig.key(X, down); };
    // X held a second: still held, that many keys, and heard; let go: gone. A tap: it ends a moment after.
    const auto heldFor = [&](const char* where, int keys) {
        std::printf("  %s%s\n", where, rig.project().playing ? ", playing" : "");
        rig.run(400);
        rig.heard.clear();
        x(true);
        rig.run(1008);
        CHECK(session.hearingHeld() && session.keysHeld() == keys);
        CHECK(peakIn(rig.heard, 800, 1000) > 0.01f);
        x(false);
        rig.run(16);
        CHECK(!session.hearingHeld() && session.keysHeld() == 0);
        const Uint32 at = rig.clock;
        x(true);
        x(false);
        rig.run(16);
        CHECK(!session.hearingHeld() && session.heardEnds() == at + Session::kAuditionMs);
        rig.run(400);
    };
    const auto both = [&](const char* where, int keys) {
        heldFor(where, keys);
        session.togglePlay(false);
        rig.run(16);
        CHECK(rig.project().playing);
        heldFor(where, keys);
        session.togglePlay(false);
        rig.run(16);
        CHECK(!rig.project().playing);
    };
    // DEVICE: FOLDER, PRESET, a page.
    session.view = View::Device;
    rig.app.phazed().goTo(0, SynthScreen::kFolder);
    both("device, folder", 1);
    rig.app.phazed().goTo(0, SynthScreen::kPreset);
    both("device, preset", 1);
    rig.app.phazed().goTo(1, 0);
    both("device, a page", 1);
    // A macro with a MOD: held over the song too, but the MOD is run only while stopped.
    CHECK(session.setMod(1, 0, ModKnob::fresh(kModFirstMacro)));
    rig.app.phazed().goTo(0, SynthScreen::kFirstMacro);
    x(true);
    rig.run(32);
    CHECK(session.hearingHeld() && session.modsHeard(1) == 1u);
    x(false);
    rig.run(16);
    session.togglePlay(false);
    rig.run(16);
    x(true);
    rig.run(32);
    CHECK(session.hearingHeld() && session.keysHeld() == 1 && session.modsHeard(1) == 0);
    x(false);
    session.togglePlay(false);
    rig.run(16);
    session.setMod(1, 0, ModSettings());
    // FX: on the list, and on a slot's setting (a knob: X held there is also its MOD).
    session.setEffect(1, 0, EffectKind::Filter);
    session.view = View::Effects;
    rig.app.fx().goTo(0, 0);
    both("fx, the list", 1);
    rig.app.fx().goTo(0, 1);
    both("fx, a setting", 1);
    // The MOD tab.
    session.view = View::Mods;
    both("mod tab", 1);
    // The roll: an empty place, a note, a chord (its three keys).
    session.view = View::Pattern;
    rig.app.notes().moveCursorTo(64, 8);
    both("roll, an empty place", 1);
    NotePattern& cell = rig.project().tracks[1].notes[0][0];
    cell.notes[0].step = 8, cell.notes[0].pitch = 64, cell.notes[0].length = 2.f, cell.notes[0].velocity = 0.7f;
    session.sendNoteBar(1, 0, 0);
    rig.app.notes().moveCursorTo(64, 8);
    both("roll, a note", 1);
    cell.chords[0] = makeChord(builtInPack().chords[0], 60, 0, 4.f, 0.7f, 0);
    session.sendNoteBar(1, 0, 0);
    rig.app.notes().moveCursorTo(60, 0);
    int keys[kChordNotes];
    const int count = cell.chords[0].pitches(keys);
    CHECK(count == 3);
    both("roll, a chord", count);
    // Choosing a chord (Y held): X holds the chord in hand for as long as X is, playing or not, as X on a chord
    // placed (review of G33: it was hearChord's fixed moment a key). Its keys are none of the song's.
    {
        const SDL_Keycode Y = SDLK_a, B = SDLK_z;
        rig.app.notes().moveCursorTo(48, 12);
        rig.key(Y, true);
        for (int playing = 0; playing < 2; ++playing) {
            std::printf("  roll, choosing a chord%s\n", rig.project().playing ? ", playing" : "");
            rig.run(400);
            rig.heard.clear();
            x(true);
            rig.run(1008);
            CHECK(session.hearingHeld() && session.keysHeld() >= 3 && peakIn(rig.heard, 800, 1000) > 0.01f);
            x(false);
            rig.run(16);
            CHECK(!session.hearingHeld() && session.keysHeld() == 0);
            session.togglePlay(false);
            rig.run(16);
        }
        CHECK(!rig.project().playing);
        rig.key(B, true); // nothing lands
        rig.key(B, false);
        rig.key(Y, false);
        rig.run(400);
    }

    // The Session, no frame between: a key of a chord X holds, struck again (as a setting turned strikes a held
    // key), stays held; stopHeard lets every key of it go, not only the first.
    const int held3[3] = {60, 64, 67};
    session.auditionHeld(1, held3, 3, 0.7f, &rig);
    CHECK(session.keysHeld() == 3);
    session.audition(1, 67, 0.7f);
    CHECK(session.keysHeld() == 3 && session.hearingHeld());
    session.stopHeard(&rig);
    CHECK(session.keysHeld() == 0 && !session.hearingHeld());
    rig.run(400);

    // A on a drum lane's name is silent (it is held there for the lane's volume); X hears it.
    rig.project().track = 0;
    rig.app.drums().moveCursorTo(7, -1);
    rig.listen();
    rig.key(A, true);
    rig.run(500);
    rig.key(A, false);
    rig.run(1000);
    CHECK(rig.heardMs() < 0);
    rig.listen();
    x(true);
    rig.run(500);
    x(false);
    rig.run(500);
    CHECK(near(rig.heardMs(), 500, 40));
}

// X held past the orphan two seconds: still held and sounding (the app's heartbeat flows every
// frame; only its absence lets an audition go).
void testXHeldPastTwoSecondsStaysHeld() {
    Rig rig(tempFolder("hear"));
    Session& session = rig.session();
    CHECK(session.addTrack(TrackKind::Phazed));
    rig.project().track = 1;
    session.view = View::Device;
    rig.app.phazed().goTo(0, SynthScreen::kFolder);
    rig.listen();
    rig.key(X, true);
    rig.run(2600);
    CHECK(session.hearingHeld());
    CHECK(peakIn(rig.heard, 2400, 2600) > 0.01f);
    CHECK(rig.engine->heartbeats() >= 100u); // a heartbeat most frames, taken as they come
    rig.key(X, false);
    rig.run(500);
    CHECK(!session.hearingHeld());
}

// X held on a key the song plays too (review of G33). The two share the synth's keys, and the song's note ending let
// every voice on its key go, X's too; letting X go cut the song's note. The engine keeps a key an audition holds
// (Track::auditioned) until the audition's own NoteOff, and that NoteOff leaves a key the song still plays.
void testXHeldOverTheSongsOwnKey() {
    // The patch dies away by itself, so what is heard is held beside the song's note alone (no X): `alone`.
    float alone = 0.f;
    for (int part = 0; part < 4; ++part) {
        Rig rig(tempFolder("hear"));
        Session& session = rig.session();
        CHECK(session.addTrack(TrackKind::Phazed));
        rig.project().track = 1;
        NotePattern& cell = rig.project().tracks[1].notes[0][0];
        cell.notes[0].step = 0, cell.notes[0].pitch = 72, cell.notes[0].length = part == 0 || part == 3 ? 1.f : 8.f, cell.notes[0].velocity = 0.7f;
        session.sendNoteBar(1, 0, 0);
        session.view = View::Pattern;
        rig.app.notes().moveCursorTo(72, 0);
        rig.run(100);
        if (part == 3) { // an audition's key whose NoteOff never came (a full queue): Play lets it go for good
            Command c;
            c.type = Command::NoteOn, c.track = 1, c.a = 72, c.value = 0.7f, c.e = 1;
            CHECK(session.engine.send(c));
            rig.run(100);
        }
        session.togglePlay(false);
        rig.listen();
        rig.run(48);
        if (part == 1) {
            rig.run(1500);
            alone = peakIn(rig.heard, 800, 950);
            CHECK(alone > 1e-3f);
        } else if (part == 3) {
            std::printf("  an audition's key never let go, then Play\n");
            rig.run(1500);
            CHECK(peakIn(rig.heard, 300, 600) < 1e-3f); // (the song's note ended at 125 ms, and died away: the key is not held)
        } else if (part == 0) {
            // The song's note is an eighth of a second: X held on to 1.5 s is heard all the while.
            std::printf("  held past the song's note\n");
            rig.key(X, true);
            rig.run(1500);
            CHECK(session.hearingHeld() && peakIn(rig.heard, 1000, 1500) > 0.01f);
            rig.key(X, false);
            rig.run(1000);
            CHECK(peakIn(rig.heard, 2200, 2500) < peakIn(rig.heard, 1000, 1500)); // (let go, it ends)
        } else {
            // The song's note is a second: X let go at half a second, the song's note plays on to its end, as
            // loud as with no X at all at the least.
            std::printf("  let go during the song's note\n");
            rig.key(X, true);
            rig.run(500);
            rig.key(X, false);
            rig.run(1000);
            CHECK(!session.hearingHeld() && peakIn(rig.heard, 800, 950) > 0.9f * alone);
        }
        session.togglePlay(false);
        rig.run(100);
    }
}

// The list's preview waits for a set being read: nothing of the old sound is heard meanwhile, and the
// first preview plays when the set is in, the picked file at its own note.
void testThePreviewWaitsForTheSet() {
    const std::string folder = tempFolder("hear");
    mkdir((folder + "/set").c_str(), 0755);
    mkdir((folder + "/old").c_str(), 0755);
    mkdir((folder + "/duo").c_str(), 0755);
    writeWav(folder + "/set/P C3.wav", toneAt(200.f, 2.f), 48000);
    writeWav(folder + "/set/P C4.wav", toneAt(400.f, 2.f), 48000);
    writeWav(folder + "/duo/Q C3.wav", toneAt(300.f, 2.f), 48000);
    writeWav(folder + "/duo/Q C4.wav", toneAt(350.f, 2.f), 48000);
    mkdir((folder + "/trio").c_str(), 0755);
    writeWav(folder + "/trio/R C3.wav", toneAt(250.f, 2.f), 48000);
    writeWav(folder + "/trio/R C4.wav", toneAt(260.f, 2.f), 48000);
    writeWav(folder + "/old/solo.wav", toneAt(150.f, 2.f), 48000);
    Rig rig(folder);
    Session& session = rig.session();
    CHECK(session.addTrack(TrackKind::Sampler));
    rig.project().track = 1;
    session.setSamplerSetting(1, sampler::Release, 0);
    session.view = View::Device;
    SamplerScreen& screen = rig.app.sampler();
    session.setTrackSample(1, "old/solo");
    session.finishStretching();
    rig.tap(A); // the list, in old/ on the solo
    const SamplePicker& list = screen.picker();
    CHECK(list.isOpen() && list.under() && list.under()->name == "old/solo");
    rig.listen();
    CHECK(screen.timesHeard() == 0);
    rig.tap(SDLK_LEFT); // out to SAMPLES, on old
    CHECK(list.under() && list.under()->name == "old");
    rig.tap(SDLK_DOWN); // on set
    CHECK(list.under() && list.under()->name == "set");
    rig.tap(SDLK_RIGHT); // into set/, on P C3: on its way, and nothing heard of the solo
    CHECK(list.under() && list.under()->name == "set/P C3" && session.trackLoading(1));
    CHECK(screen.timesHeard() == 0 && !session.hearingOn(&screen));
    // Frames run as fast as they are computed, so the read is given wall time to land in (a frame and
    // a short wait at a time, as Rig::settle). ...the set lands, and its first preview plays: half of the
    // picked 2 s, the picked file at its own note (200 Hz), never the solo's 150.
    int landed = -1;
    for (int i = 0; i < 500 && landed < 0; ++i) {
        rig.run(16);
        SDL_Delay(2);
        if (!session.trackLoading(1)) landed = i;
    }
    CHECK(landed >= 0 && screen.timesHeard() == 1);
    const int landMs = (landed + 1) * 16;
    CHECK(peakIn(rig.heard, 0, landed * 16) < 0.001f); // silence until it lands: nothing stale
    rig.run(2000);
    CHECK(near(rig.heardMs(), landMs + 1000, 40));
    int crossings = 0;
    for (std::size_t i = 2 * static_cast<std::size_t>(landMs + 200) * 48; i < 2 * static_cast<std::size_t>(landMs + 700) * 48; i += 2)
        crossings += (rig.heard[i - 2] < 0.f) != (rig.heard[i] < 0.f);
    CHECK(std::fabs(crossings / 2.0 / 0.5 - 200.0) < 10.0);
    // X while a set is read: nothing until it lands, then held for as long as X is held.
    rig.tap(SDLK_LEFT); // out, on set
    rig.tap(UP);        // on old
    rig.tap(UP);        // on duo
    CHECK(list.under() && list.under()->name == "duo");
    rig.tap(SDLK_RIGHT); // into duo/, on Q C3
    CHECK(list.under() && list.under()->name == "duo/Q C3" && session.trackLoading(1));
    const int heardWas = screen.timesHeard();
    rig.key(X, true);
    CHECK(screen.timesHeard() == heardWas && !session.hearingHeld());
    int holdLandMs = -1;
    for (int i = 0; i < 500 && holdLandMs < 0; ++i) {
        rig.run(16);
        SDL_Delay(2);
        if (session.hearingHeld()) holdLandMs = static_cast<int>(rig.heard.size() / 2 / 48);
    }
    CHECK(holdLandMs >= 0 && screen.timesHeard() == heardWas + 1);
    rig.run(800); // held well past a tap's moment, then let go: ends there
    rig.key(X, false);
    const int upAtMs = static_cast<int>(rig.heard.size() / 2 / 48);
    rig.run(1500);
    CHECK(near(rig.heardMs(), upAtMs, 60));
    crossings = 0;
    for (std::size_t i = 2 * static_cast<std::size_t>(holdLandMs + 100) * 48; i < 2 * static_cast<std::size_t>(holdLandMs + 400) * 48; i += 2)
        crossings += (rig.heard[i - 2] < 0.f) != (rig.heard[i] < 0.f);
    CHECK(std::fabs(crossings / 2.0 / 0.3 - 300.0) < 10.0); // the Q C3 file, untransposed
    // X let go before the set lands: a tap's moment when it does, not held.
    rig.tap(SDLK_LEFT); // out, on duo
    rig.tap(SDLK_DOWN); // on old
    rig.tap(SDLK_DOWN); // on set
    rig.tap(SDLK_DOWN); // on trio
    CHECK(list.under() && list.under()->name == "trio");
    rig.tap(SDLK_RIGHT); // into trio/, on R C3
    CHECK(list.under() && list.under()->name == "trio/R C3" && session.trackLoading(1));
    rig.key(X, true);
    rig.key(X, false);
    CHECK(!session.hearingHeld());
    const int tapAt = static_cast<int>(rig.heard.size() / 2 / 48);
    landed = -1;
    for (int i = 0; i < 500 && landed < 0; ++i) {
        rig.run(16);
        SDL_Delay(2);
        if (!session.trackLoading(1)) landed = i;
    }
    CHECK(landed >= 0 && !session.hearingHeld());
    rig.run(1500);
    CHECK(near(rig.heardMs(), tapAt + (landed + 1) * 16 + 350, 60));
    crossings = 0;
    const int tapLandMs = tapAt + (landed + 1) * 16;
    for (std::size_t i = 2 * static_cast<std::size_t>(tapLandMs + 20) * 48; i < 2 * static_cast<std::size_t>(tapLandMs + 320) * 48; i += 2)
        crossings += (rig.heard[i - 2] < 0.f) != (rig.heard[i] < 0.f);
    CHECK(std::fabs(crossings / 2.0 / 0.3 - 250.0) < 10.0); // the R C3 file, untransposed
}

} // namespace

int main(int argc, char** argv) {
    SDL_setenv("SDL_VIDEODRIVER", "offscreen", 1);
    const bool only = argc > 1;
    const auto wanted = [&](const char* name) {
        if (!only) return true;
        for (int i = 1; i < argc; ++i)
            if (std::strcmp(argv[i], name) == 0) return true;
        return false;
    };
#define RUN(test)                          \
    if (wanted(#test)) {                   \
        std::printf("%s\n", #test);        \
        test();                            \
    }
    RUN(testTheEngineStopsAHeldAudition);
    RUN(testAPatternHitIsNotStopped);
    RUN(testItsRatchetIsNotPlayedOn);
    RUN(testAnAuditionTakesTheLane);
    RUN(testThePreviewStopsWhenTheCursorMovesOn);
    RUN(testThePages);
    RUN(testTheSampler);
    RUN(testTheFxScreenOnDrums);
    RUN(testTheBuiltInDrumTapped);
    RUN(testXHoldsWhatItPlays);
    RUN(testXHeldPastTwoSecondsStaysHeld);
    RUN(testXHeldOverTheSongsOwnKey);
    RUN(testThePreviewWaitsForTheSet);
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("all passed\n");
    return 0;
}
