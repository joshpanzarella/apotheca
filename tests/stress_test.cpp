// Live editing under play, fuzzed (the 2026-11-29 freeze: bass + drums + a
// multisampler playing, piano-roll editing, everything dead, the device
// rebooted with no trace). A song in that shape plays while random
// piano-roll and drum-grid work goes on: notes and chords placed, moved,
// deleted, lengthed, dice and glides, carries, undo, track and view
// switches, sample picks settled. A hang is the failure (ctest's TIMEOUT
// ends it; the log shows the last batch before it stopped); NaN or infinity
// out of the engine fails at once, as does a dropped engine command.
// Deterministic: `stress_test [seed] [batches]` (no arguments: the usual
// short run, well inside the timeout).

#include <SDL.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "apotheca/engine.hpp"
#include "app.hpp"
#include "samples.hpp"
#include "temp_folder.hpp"

using namespace apotheca;

static int failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                 \
        }                                                               \
    } while (0)

namespace {

const SDL_Keycode A = SDLK_x, B = SDLK_z, X = SDLK_s, Y = SDLK_a;
const SDL_Keycode L1 = SDLK_q, R1 = SDLK_w, L2 = SDLK_1, R2 = SDLK_2;
const SDL_Keycode UP = SDLK_UP, DOWN = SDLK_DOWN, LEFT = SDLK_LEFT, RIGHT = SDLK_RIGHT;
const SDL_Keycode START = SDLK_RETURN, SELECT = SDLK_BACKSPACE;
const SDL_Keycode kKeys[] = {A, B, X, Y, L1, R1, L2, R2, UP, DOWN, LEFT, RIGHT, START, SELECT};

struct Rig {
    std::unique_ptr<Engine> engine{new Engine};
    Input input;
    App app{*engine};
    Uint32 clock = 1000;
    std::string folder;
    bool held[14] = {};
    float peak = 0.f;

    explicit Rig(const char* name) : folder(tempFolder(name)) {
        Session& s = app.session();
        s.useSongFolder(folder + "/songs", 3);
        s.useSampleFolder(folder + "/samples");
        s.view = View::Pattern;
    }
    void key(SDL_Keycode code, bool down) {
        SDL_Event event = {};
        event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        event.key.keysym.sym = code;
        ButtonEvent press;
        if (input.handle(event, press)) app.onButton(press, input);
    }
    void frames(int count) {
        for (int i = 0; i < count; ++i) {
            clock += 16;
            app.update(input, clock);
            std::vector<float> out(2 * 256);
            engine->render(out.data(), 256);
            for (float v : out) {
                if (v != v || v > 1e10f || v < -1e10f) {
                    std::printf("FAIL not a sound (NaN/inf) at %u ms\n", clock);
                    ++failures;
                    return;
                }
                const float a = v < 0.f ? -v : v;
                if (a > peak) peak = a;
            }
        }
    }
    Session& session() { return app.session(); }
    Project& project() { return app.project(); }
};

std::uint32_t rng(std::uint32_t& state) {
    state = state * 1664525u + 1013904223u;
    return state >> 8;
}

} // namespace

int main(int argc, char** argv) {
    SDL_setenv("SDL_VIDEODRIVER", "offscreen", 1);
    std::uint32_t seed = argc > 1 ? static_cast<std::uint32_t>(std::strtoul(argv[1], nullptr, 10)) : 12345u;
    int batches = argc > 2 ? std::atoi(argv[2]) : 30000;
    if (batches < 1) batches = 1;
    std::uint32_t state = seed ? seed : 1u;

    // The shape of the crashed session: drums, a bass synth and a sampler
    // with a small multisample, a bar of each playing.
    Rig rig("stress");
    Session& session = rig.session();
    CHECK(session.addTrack(TrackKind::Phazed));
    CHECK(session.addTrack(TrackKind::Sampler));
    mkdir((rig.folder + "/samples").c_str(), 0755);
    mkdir((rig.folder + "/samples/set").c_str(), 0755);
    CHECK(writeWav(rig.folder + "/samples/set/P C3.wav", std::vector<float>(4800, 0.2f), 48000));
    CHECK(writeWav(rig.folder + "/samples/set/P C4.wav", std::vector<float>(4800, 0.2f), 48000));
    CHECK(writeWav(rig.folder + "/samples/set/P C5.wav", std::vector<float>(4800, 0.2f), 48000));
    session.setTrackSample(2, "set/P C3");
    session.finishStretching();
    for (int track = 0; track < 3; ++track) { // a bar of notes on each, through the UI
        rig.project().track = track;
        session.view = View::Pattern;
        rig.frames(2);
        for (int i = 0; i < 6; ++i) {
            rig.key(RIGHT, true);
            rig.key(RIGHT, false);
            rig.key(A, true);
            rig.key(A, false);
            rig.frames(1);
        }
    }
    session.togglePlay(false);
    rig.frames(4);

    std::printf("stress: seed %u, %d batches\n", seed, batches);
    for (int batch = 0; batch < batches && failures == 0; ++batch) {
        for (int op = 0; op < 10; ++op) {
            const unsigned r = rng(state);
            if (r % 11 == 0) { // a view or a track switched
                if (r % 2) session.view = r % 3 ? View::Pattern : (r % 2 ? View::Device : View::Song);
                else rig.project().track = static_cast<int>(r % 3);
            } else if (r % 29 == 0) { // undo (Select + B)
                rig.key(SELECT, true);
                rig.key(B, true);
                rig.key(B, false);
                rig.key(SELECT, false);
            } else if (r % 101 == 0) { // another sample settled (the multisampler re-picked)
                session.setTrackSample(2, r % 2 ? "set/P C4" : "set/P C5");
                session.finishStretching();
            } else { // a piano-roll or grid key, down or up
                const int k = static_cast<int>(r % 14);
                rig.held[k] = !rig.held[k] && (r % 3 != 0);
                rig.key(kKeys[k], rig.held[k]);
            }
            if (r % 3 == 0) rig.frames(1 + static_cast<int>(r % 3));
        }
        for (int k = 0; k < 14; ++k) // nothing held between batches
            if (rig.held[k]) {
                rig.held[k] = false;
                rig.key(kKeys[k], false);
            }
        rig.frames(2);
        if (batch % 50 == 49) std::printf("stress: batch %d/%d, peak %.2f\n", batch + 1, batches, rig.peak);
    }
    while (rig.project().trackCount() <= 2) session.addTrack(TrackKind::Phazed); // the fuzz may have deleted tracks
    writeWav(rig.folder + "/samples/set/P C3.wav", std::vector<float>(4800, 0.2f), 48000); // or the set's files (the picker deletes)
    writeWav(rig.folder + "/samples/set/P C4.wav", std::vector<float>(4800, 0.2f), 48000);
    writeWav(rig.folder + "/samples/set/P C5.wav", std::vector<float>(4800, 0.2f), 48000);
    session.setTrackKind(2, TrackKind::Sampler); // the fuzz may have made it anything: a sampler again
    session.setTrackSample(2, "set/P C3"); // the set goes back on after all that (undo may have taken it off)
    session.finishStretching();
    CHECK(session.trackSound(2).zones == 3);
    CHECK(rig.engine->dropped() == 0); // the audio thread never stood still
    std::printf("stress: seed %u done, peak %.2f\n", seed, rig.peak);
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("all passed\n");
    return 0;
}
