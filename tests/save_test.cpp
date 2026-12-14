// Tests for songs on disk: the file format, saving as you go, opening, and
// the engine being told everything when a song comes back.

#include <SDL.h>

#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "apotheca/engine.hpp"
#include "app.hpp"
#include "line_in.hpp"
#include "song_file.hpp"
#include "synth_spec.hpp"
#include "temp_folder.hpp"
#include "canvas.hpp"

#ifdef __linux__
#include <fcntl.h>
#include <limits.h>
#include <mutex>
#include <sys/syscall.h>

// What reaches the card, in order: fsync and rename are caught here on their way to the
// kernel (a definition in the program is the one the program's own code calls).
static std::mutex gDiskMutex;
static std::vector<std::string> gDisk;
static std::string fdPath(int fd) {
    char buf[PATH_MAX];
    const ssize_t n = readlink(("/proc/self/fd/" + std::to_string(fd)).c_str(), buf, sizeof buf - 1);
    return n > 0 ? std::string(buf, static_cast<std::size_t>(n)) : "?";
}
extern "C" int fsync(int fd) {
    {
        std::lock_guard<std::mutex> hold(gDiskMutex);
        gDisk.push_back("fsync " + fdPath(fd));
    }
    return static_cast<int>(syscall(SYS_fsync, fd));
}
extern "C" int rename(const char* from, const char* to) {
    {
        std::lock_guard<std::mutex> hold(gDiskMutex);
        gDisk.push_back(std::string("rename ") + from + " > " + to);
    }
    return static_cast<int>(syscall(SYS_renameat, AT_FDCWD, from, AT_FDCWD, to));
}
#endif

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

const int kStep = 6000, kBar = 16 * kStep;
const SDL_Keycode X = SDLK_s, Y = SDLK_a;
const SDL_Keycode A = SDLK_x, B = SDLK_z, START = SDLK_RETURN, SELECT = SDLK_BACKSPACE, L2 = SDLK_1, UP = SDLK_UP, DOWN = SDLK_DOWN;

bool exists(const std::string& path) {
    struct stat info;
    return stat(path.c_str(), &info) == 0;
}

struct Rig {
    std::unique_ptr<Engine> engine{new Engine};
    Input input;
    App app{*engine};
    Uint32 clock = 1000;

    explicit Rig(const std::string& folder = "", std::uint32_t seed = 7) {
        if (!folder.empty()) app.session().useSongFolder(folder, seed);
    }
    void key(SDL_Keycode code, bool down) {
        SDL_Event event = {};
        event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        event.key.keysym.sym = code;
        ButtonEvent press;
        if (input.handle(event, press)) app.onButton(press, input);
    }
    void tap(SDL_Keycode code, int times = 1) { for (int i = 0; i < times; ++i) { key(code, true); key(code, false); } }
    void frames(int count) { for (int i = 0; i < count; ++i) { clock += 16; app.update(input, clock); } }
    // A direction held: it runs, and a run stops at a list's end (a press there goes round: G35).
    void run(SDL_Keycode code, int count = 60) { key(code, true); frames(count); key(code, false); }
    std::vector<float> render(int n) {
        std::vector<float> out(2 * n);
        engine->render(out.data(), n);
        return out;
    }
    Project& project() { return app.project(); }
    Session& session() { return app.session(); }
};

float peakOf(const std::vector<float>& v) {
    float p = 0.f;
    for (float s : v) p = std::fabs(s) > p ? std::fabs(s) : p;
    return p;
}

// A song with something of everything in it, made without a sound (as if the
// song were playing, so nothing is auditioned and the engine stays untouched
// until it is asked to play).
void fillSong(Rig& rig) {
    Project& p = rig.project();
    p.playing = true;
    PatternScreen& drums = rig.app.drums();
    drums.setStep(0, 0, 1.f);
    drums.setStep(0, 8, 0.7f);
    drums.setStep(1, 4, 0.9f);
    drums.setStep(2, 2, 0.5f);
    drums.setNudge(2, 2, 0.3f);
    drums.setNudge(1, 4, -0.2f);
    p.scene = 2;
    drums.setStep(6, 5, 0.6f);
    p.scene = 0;
    drums.moveCursorTo(3, -1); // a drum's volume, the way the buttons set it
    rig.key(A, true);
    rig.tap(DOWN, 4);
    rig.key(A, false);
    drums.moveCursorTo(0, 0);

    rig.session().addTrack(TrackKind::Phazed);
    rig.session().addTrack(TrackKind::Jx3p);
    p.track = 1;
    rig.app.notes().moveCursorTo(48, 0);
    rig.tap(A);
    rig.key(A, true);
    rig.tap(SDLK_DOWN, 3);
    rig.key(A, false);
    rig.app.notes().moveCursorTo(55, 8);
    rig.tap(A);
    rig.session().view = View::Device;
    rig.app.phazed().goTo(0, SynthScreen::kPreset);
    rig.key(A, true);
    rig.tap(UP, 9);
    rig.key(A, false);
    rig.app.phazed().goTo(0, SynthScreen::kFirstMacro + phazed::Tone);
    rig.key(A, true);
    rig.tap(UP, 4);
    rig.key(A, false);
    rig.app.phazed().goTo(1, phazed::Level);
    rig.key(A, true);
    rig.tap(DOWN, 3);
    rig.key(A, false);

    p.track = 2;
    p.scene = 1;
    rig.session().view = View::Pattern;
    rig.app.notes().moveCursorTo(60, 0);
    rig.tap(A);
    rig.app.notes().moveCursorTo(64, 0);
    rig.tap(A);
    rig.session().view = View::Device;
    rig.app.jaxep().goTo(0, SynthScreen::kPreset);
    rig.key(A, true);
    rig.tap(UP, 4);
    rig.key(A, false);
    rig.app.jaxep().goTo(3, 3); // RESONANCE
    rig.key(A, true);
    rig.tap(UP, 7);
    rig.key(A, false);
    rig.app.jaxep().goTo(5, 4); // BRILLIANCE, the track's own
    rig.key(A, true);
    rig.tap(DOWN, 4);
    rig.key(A, false);
    rig.app.jaxep().goTo(5, 5); // VELOCITY, the same
    rig.key(A, true);
    rig.tap(DOWN, 1);
    rig.key(A, false);

    p.scene = 0;
    p.track = 0;
    rig.session().view = View::Song;
    rig.app.song().moveCursorTo(0, -1);
    rig.tap(A); // scene 1 plays twice
    rig.app.song().moveCursorTo(0, 0);
    p.playing = false;
    p.tempo = 97.f;
    Command tempo;
    tempo.type = Command::SetTempo;
    tempo.value = 97.f;
    rig.engine->send(tempo);
}

void testTextRoundTrip() {
    Rig rig;
    fillSong(rig);
    rig.project().tracks[0].drums[0][0].fromDice[2][2] = true;
    rig.project().tracks[0].drums[0][0].diceSeed[2] = 123456789u;
    const std::string text = songText(rig.project());
    CHECK(text.compare(0, 16, "apotheca-song 1\n") == 0);
    CHECK(text.find("track drums") != std::string::npos && text.find("track phazed") != std::string::npos && text.find("track jaxep") != std::string::npos && text.find("twin") == std::string::npos);
    CHECK(text.find("tempo 97") != std::string::npos);

    std::unique_ptr<Project> back(new Project);
    CHECK(parseSong(text, *back));
    CHECK(songText(*back) == text); // nothing lost, nothing added
    // And spot checks, in case reading and writing were wrong in the same way.
    CHECK(back->trackCount() == 3);
    CHECK(back->tempo == 97.f && back->repeats[0] == 2 && back->repeats[1] == 1);
    const TrackData& drums = back->tracks[0];
    CHECK(drums.kind == TrackKind::Drums);
    CHECK(drums.drums[0][0].level[0][0] == 1.f && std::fabs(drums.drums[0][0].level[0][8] - 0.7f) < 1e-5f);
    CHECK(std::fabs(drums.drums[0][0].nudge[2][2] - 0.3f) < 1e-5f && std::fabs(drums.drums[0][0].nudge[1][4] + 0.2f) < 1e-5f);
    CHECK(drums.drums[0][0].fromDice[2][2] && !drums.drums[0][0].fromDice[0][0] && drums.drums[0][0].diceSeed[2] == 123456789u);
    CHECK(std::fabs(drums.drums[2][0].level[6][5] - 0.6f) < 1e-5f && drums.drums[1][0].empty());
    CHECK(std::fabs(drums.laneLevel[3] - 0.6f) < 1e-5f && drums.laneLevel[0] == 1.f);
    const TrackData& one = back->tracks[1];
    CHECK(one.kind == TrackKind::Phazed && one.preset == 9);
    CHECK(std::fabs(one.macro[phazed::Tone] - 0.7f) < 1e-5f && one.macro[phazed::Motion] == 0.5f);
    CHECK(one.patch.value[phazed::Level] == Phazed::presetPatch(9).value[phazed::Level] - 3);
    CHECK(one.notes[0][0].at(48, 3) >= 0 && one.notes[0][0].at(48, 4) < 0 && one.notes[0][0].at(55, 8) >= 0);
    const TrackData& two = back->tracks[2];
    const int preset = 4 % Jx3p::presetCount(); // (one preset until the plan's batch 7: round to the first)
    CHECK(two.kind == TrackKind::Jx3p && two.preset == preset);
    CHECK(two.jx3p.value[jx3p::Resonance] == rig.project().tracks[2].jx3p.value[jx3p::Resonance]);
    CHECK(two.jx3p.value[jx3p::Resonance] != Jx3p::presetPatch(preset).value[jx3p::Resonance]);
    // The track's own two are in the song, after the patch's 32 on its settings line: BRILLIANCE and VELOCITY, both turned.
    CHECK(two.jx3p.value[jx3p::Brilliance] == rig.project().tracks[2].jx3p.value[jx3p::Brilliance] && two.jx3p.value[jx3p::Brilliance] < 50 && two.jx3p.value[jx3p::Velocity] == 0);
    {
        const std::size_t at = text.find("settings", text.find("track jaxep"));
        std::istringstream in(text.substr(at + 8, text.find('\n', at) - at - 8));
        int v = 0, n = 0, last = -1, lastButOne = -1;
        while (in >> v) lastButOne = last, last = v, ++n;
        CHECK(n == jx3p::kSettings && last == two.jx3p.value[jx3p::Brilliance] && lastButOne == 0);
    }
    CHECK(two.notes[1][0].at(60, 0) >= 0 && two.notes[1][0].at(64, 0) >= 0 && two.notes[0][0].empty());
}

// Conditional trigs in the song file: a hit's and a note's eighth number, a chord's "cond"
// word; and back. Songs from before them read as always (ALWAYS).
void testCondRoundTrip() {
    std::unique_ptr<Project> p(new Project);
    CHECK(parseSong("apotheca-song 1\n"
                    "track drums\nscene 1\n"
                    "hit 1 1 0.8 0 1 0 0 2\n"   // cond 2:2, the start written for it
                    "hit 2 2 0.8\n"              // short: ALWAYS
                    "track fm6\nscene 1\n"
                    "note 1 60 1 0.9 0 0 1 3\n" // cond 1:4
                    "note 2 62 1 0.9\n"         // short: ALWAYS
                    "chord 5 2 0.9 0 60 Cmaj 0 4 7 cond 7\n"
                    "chord 9 2 0.9 0 60 Cmaj 0 4 7\n",
                    *p));
    CHECK(p->trackCount() == 2);
    const DrumPattern& d = p->tracks[0].drums[0][0];
    CHECK(d.cond[0][0] == kCond2of2 && d.cond[1][1] == kCondOff);
    const NotePattern& n = p->tracks[1].notes[0][0];
    const NoteEvent* first = nullptr;
    const NoteEvent* second = nullptr;
    for (const NoteEvent& e : n.notes) {
        if (e.velocity <= 0.f) continue;
        if (e.step == 0 && e.pitch == 60) first = &e;
        if (e.step == 1 && e.pitch == 62) second = &e;
    }
    CHECK(first && first->cond == kCond1of4 && second && second->cond == kCondOff);
    const ChordEvent* fifth = nullptr;
    const ChordEvent* ninth = nullptr;
    for (const ChordEvent& e : n.chords) {
        if (e.velocity <= 0.f) continue;
        if (e.step == 4) fifth = &e;
        if (e.step == 8) ninth = &e;
    }
    CHECK(fifth && fifth->cond == kCondFill && ninth && ninth->cond == kCondOff);
    // And back: what is written reads again as it was.
    std::unique_ptr<Project> q(new Project);
    CHECK(parseSong(songText(*p), *q));
    CHECK(q->tracks[0].drums[0][0].cond[0][0] == kCond2of2 && q->tracks[0].drums[0][0].cond[1][1] == kCondOff);
    const NotePattern& m = q->tracks[1].notes[0][0];
    const NoteEvent* r1 = nullptr;
    const NoteEvent* r2 = nullptr;
    for (const NoteEvent& e : m.notes) {
        if (e.velocity <= 0.f) continue;
        if (e.step == 0 && e.pitch == 60) r1 = &e;
        if (e.step == 1 && e.pitch == 62) r2 = &e;
    }
    CHECK(r1 && r1->cond == kCond1of4 && r2 && r2->cond == kCondOff);
    const ChordEvent* r5 = nullptr;
    const ChordEvent* r9 = nullptr;
    for (const ChordEvent& e : m.chords) {
        if (e.velocity <= 0.f) continue;
        if (e.step == 4) r5 = &e;
        if (e.step == 8) r9 = &e;
    }
    CHECK(r5 && r5->cond == kCondFill && r9 && r9->cond == kCondOff);
}

// A ratchet of eight travels in the song file, on a hit, a note and a chord; nine is held to eight.
void testRatchet8File() {
    std::unique_ptr<Project> p(new Project);
    CHECK(parseSong("apotheca-song 1\n"
                    "track drums\nscene 1\n"
                    "hit 1 1 0.8\nstepfx 1 1 0 8 0 0\n"
                    "hit 2 2 0.8\nstepfx 2 2 0 9 0 0\n"
                    "track fm6\nscene 1\n"
                    "note 1 60 1 0.9\nnotefx 1 60 8 0\n"
                    "note 2 62 1 0.9\nnotefx 2 62 9 0\n"
                    "chord 5 2 0.9 0 60 Cmaj 0 4 7\nchordfx 5 8\n"
                    "chord 9 2 0.9 0 60 Cmaj 0 4 7\nchordfx 9 9\n",
                    *p));
    CHECK(p->tracks[0].drums[0][0].fx[0][0].ratchet == 8 && p->tracks[0].drums[0][0].fx[1][1].ratchet == 8);
    const NotePattern& n = p->tracks[1].notes[0][0];
    const NoteEvent* first = nullptr;
    const NoteEvent* second = nullptr;
    for (const NoteEvent& e : n.notes) {
        if (e.velocity <= 0.f) continue;
        if (e.step == 0) first = &e;
        if (e.step == 1) second = &e;
    }
    CHECK(first && first->ratchet == 8 && second && second->ratchet == 8);
    const ChordEvent* fifth = nullptr;
    const ChordEvent* ninth = nullptr;
    for (const ChordEvent& e : n.chords) {
        if (e.velocity <= 0.f) continue;
        if (e.step == 4) fifth = &e;
        if (e.step == 8) ninth = &e;
    }
    CHECK(fifth && fifth->ratchet == 8 && ninth && ninth->ratchet == 8);
}

// The song's swing in the head: a "songswing" line, and back. Songs from before it read as 0.
void testSongSwingFile() {
    std::unique_ptr<Project> p(new Project);
    CHECK(parseSong("apotheca-song 1\ntempo 120\nsongswing 50\ntrack drums\nscene 1\nhit 1 1 0.8\n", *p));
    CHECK(p->songSwing == 50);
    std::unique_ptr<Project> q(new Project);
    CHECK(parseSong("apotheca-song 1\ntempo 120\ntrack drums\nscene 1\nhit 1 1 0.8\n", *q));
    CHECK(q->songSwing == 0);
    p->songSwing = 75;
    const std::string text = songText(*p);
    CHECK(text.find("songswing 75\n") != std::string::npos);
    std::unique_ptr<Project> r(new Project);
    CHECK(parseSong(text, *r));
    CHECK(r->songSwing == 75);
}

// A track's divide in its lines, and back. Songs from before it read as x1; nonsense holds.
void testDivideFile() {
    std::unique_ptr<Project> p(new Project);
    CHECK(parseSong("apotheca-song 1\ntrack drums\ndivide 0.5\nscene 1\nhit 1 1 0.8\ntrack fm6\ndivide 9\nscene 1\nnote 1 60 1 0.9\n", *p));
    CHECK(p->tracks[0].divide == 0.5f && p->tracks[1].divide == 2.f);
    std::unique_ptr<Project> q(new Project);
    CHECK(parseSong("apotheca-song 1\ntrack drums\nscene 1\nhit 1 1 0.8\n", *q));
    CHECK(q->tracks[0].divide == 1.f);
    p->tracks[0].divide = 0.25f;
    const std::string text = songText(*p);
    CHECK(text.find("divide 0.25\n") != std::string::npos);
    std::unique_ptr<Project> r(new Project);
    CHECK(parseSong(text, *r));
    CHECK(r->tracks[0].divide == 0.25f && r->tracks[1].divide == 2.f);
}

void testFrozenFile() {
    std::unique_ptr<Project> p(new Project);
    CHECK(parseSong("apotheca-song 1\ntrack drums\nfrozen frozen/drums 1\nscene 1\nhit 1 1 0.8\ntrack fm6\nscene 1\nnote 1 60 1 0.9\n", *p));
    CHECK(p->tracks[0].frozen && p->tracks[0].frozenFile == "frozen/drums 1");
    CHECK(!p->tracks[1].frozen && p->tracks[1].frozenFile.empty());
    const std::string text = songText(*p); // written where it plays, left out where it does not
    CHECK(text.find("frozen frozen/drums 1\n") != std::string::npos);
    std::unique_ptr<Project> q(new Project);
    CHECK(parseSong(text, *q));
    CHECK(q->tracks[0].frozen && q->tracks[0].frozenFile == "frozen/drums 1" && !q->tracks[1].frozen);
    // Nonsense: no file named, or never frozen (older songs have no line at all).
    std::unique_ptr<Project> bad(new Project), old(new Project);
    CHECK(parseSong("apotheca-song 1\ntrack drums\nfrozen\nscene 1\nhit 1 1 0.8\n", *bad));
    CHECK(!bad->tracks[0].frozen && bad->tracks[0].frozenFile.empty());
    CHECK(parseSong("apotheca-song 1\ntrack drums\nscene 1\nhit 1 1 0.8\n", *old));
    CHECK(!old->tracks[0].frozen && old->tracks[0].frozenFile.empty());
}

void testBadFiles() {
    std::unique_ptr<Project> p(new Project);
    p->tempo = 133.f;
    // Not a song: refused, and the project is left alone.
    CHECK(!parseSong("", *p));
    CHECK(!parseSong("hello\ntempo 90\n", *p));
    CHECK(p->tempo == 133.f);
    // A song with nonsense in it: the nonsense is skipped or held to limits.
    const std::string odd =
        "apotheca-song 1\n"
        "tempo 9999\n"
        "repeats 0 99 3\n"
        "hit 1 1 1\n"                      // before any track
        "track kazoo\n"                    // an instrument this version does not have
        "scene 1\nhit 1 1 1\n"             // ...so its lines are skipped
        "track drums\n"
        "lanes 5 -1 nonsense\n"
        "scene 0\nhit 1 1 1\n"             // no such scene
        "scene 99\nhit 1 2 1\n"
        "scene 1\n"
        "hit 0 1 1\nhit 9 1 1\nhit 1 0 1\nhit 1 17 1\nhit 1 3 0\nhit 1 4 nan\n" // none of these
        "hit 2 5 7 -9 0 1\n"               // held to limits
        "hit 3 6 0.5\n"                    // short: the rest take their usual values
        "note 1 60 1 1\n"                  // a note on a drum track
        "something new 1 2 3\n"            // a line from a later version
        "track phazed\n"
        "preset 9999\n"
        "macros 7 -7\n"
        "settings 999 -999\n"
        "scene 1\n"
        "note 16 60 9 0.5\nnote 0 60 1 1\nnote 1 128 1 1\nnote 1 60 1 0\n"
        "hit 1 1 1\n";                     // a hit on a synth track
    CHECK(parseSong(odd, *p));
    CHECK(p->tempo == kMaxTempo);
    CHECK(p->repeats[0] == 1 && p->repeats[1] == kMaxRepeats && p->repeats[2] == 3 && p->repeats[3] == 1);
    CHECK(p->trackCount() == 2 && p->tracks[0].kind == TrackKind::Drums && p->tracks[1].kind == TrackKind::Phazed);
    const DrumPattern& d = p->tracks[0].drums[0][0];
    int hits = 0;
    for (int lane = 0; lane < kDrumLanes; ++lane) for (int step = 0; step < kSteps; ++step) hits += d.level[lane][step] > 0.f ? 1 : 0;
    CHECK(hits == 2);
    CHECK(d.level[1][4] == 1.f && d.nudge[1][4] == -0.5f && std::fabs(d.chance[1][4] - 0.05f) < 1e-6f && d.fromDice[1][4]);
    CHECK(d.level[2][5] == 0.5f && d.nudge[2][5] == 0.f && d.chance[2][5] == 1.f);
    CHECK(p->tracks[0].laneLevel[0] == 1.f && p->tracks[0].laneLevel[1] == 0.f && p->tracks[0].laneLevel[2] == 1.f);
    CHECK(p->tracks[0].notes[0][0].empty());
    const TrackData& synth = p->tracks[1];
    CHECK(synth.preset == specFor(TrackKind::Phazed)->presetCount() - 1); // held to the last listed (the added ones too)
    CHECK(synth.macro[0] == 1.f && synth.macro[1] == 0.f && synth.macro[2] == 0.5f);
    CHECK(synth.patch.value[0] == phazed::settingMax(0) && synth.patch.value[1] == phazed::settingMin(1));
    int notes = 0;
    for (const NoteEvent& n : synth.notes[0][0].notes) notes += n.velocity > 0.f ? 1 : 0;
    CHECK(notes == 1);
    CHECK(synth.notes[0][0].notes[0].step == 15 && synth.notes[0][0].notes[0].length == 1); // cut to the end of the bar
    CHECK(synth.drums[0][0].empty());

    // More than twelve tracks: twelve. More than 64 notes in a bar: 64. No tracks: one drum track.
    std::string many = "apotheca-song 1\n";
    for (int i = 0; i < 15; ++i) many += "track drums\n";
    CHECK(parseSong(many, *p) && p->trackCount() == kNumTracks);
    std::string crowded = "apotheca-song 1\ntrack jaxep\nscene 1\n";
    for (int i = 0; i < 80; ++i) crowded += "note " + std::to_string(i % 16 + 1) + " " + std::to_string(30 + i) + " 1 1\n";
    CHECK(parseSong(crowded, *p));
    int kept = 0;
    for (const NoteEvent& n : p->tracks[0].notes[0][0].notes) kept += n.velocity > 0.f ? 1 : 0;
    CHECK(kept == kMaxNotes);
    CHECK(parseSong("apotheca-song 1\n", *p) && p->trackCount() == 1 && p->tracks[0].kind == TrackKind::Drums);
    // A file from a later version still opens.
    CHECK(parseSong("apotheca-song 7\ntempo 100\n", *p) && p->tempo == 100.f);
}

void testSavedAsYouGoAndBackAtTheNextStart() {
    const std::string folder = tempFolder("test");
    std::string name, text;
    {
        Rig rig(folder);
        name = rig.session().songName();
        CHECK(!name.empty() && name.find(' ') != std::string::npos); // two words
        rig.frames(200);
        CHECK(!exists(folder + "/" + name + ".song")); // an empty song is not worth a file
        fillSong(rig);
        rig.frames(10);
        CHECK(!exists(folder + "/" + name + ".song")); // not yet: two seconds have not passed
        rig.frames(140);
        CHECK(exists(folder + "/" + name + ".song"));
        CHECK(exists(folder + "/last.txt"));
        text = songText(rig.project());
        std::string onDisk;
        CHECK(readTextFile(folder + "/" + name + ".song", onDisk) && onDisk == text);
        // Nothing changed: nothing is written. (Take the file away and see it stay away.)
        std::remove((folder + "/" + name + ".song").c_str());
        rig.frames(300);
        CHECK(!exists(folder + "/" + name + ".song"));
        // One more hit, and it is back with the hit in it.
        rig.app.drums().setStep(7, 7, 1.f);
        rig.frames(140);
        CHECK(readTextFile(folder + "/" + name + ".song", onDisk) && onDisk.find("hit 8 8 1") != std::string::npos);
        // A change in the last moments is caught on the way out.
        rig.app.drums().setStep(7, 9, 1.f);
        rig.session().saveNow();
        CHECK(readTextFile(folder + "/" + name + ".song", onDisk) && onDisk.find("hit 8 10 1") != std::string::npos);
        text = songText(rig.project());
    }
    // The next start: the same song, by name, with everything in it.
    Rig next(folder, 99);
    CHECK(next.session().songName() == name);
    CHECK(songText(next.project()) == text);
    CHECK(next.project().trackCount() == 3);
    // No half-written file is left about.
    CHECK(!exists(folder + "/" + name + ".song.part"));
}

void testAnOpenedSongSoundsLikeTheOneSaved() {
    const std::string folder = tempFolder("test");
    Rig made(folder);
    fillSong(made);
    made.session().saveNow();
    Rig opened(folder, 99);
    CHECK(songText(opened.project()) == songText(made.project()));

    // Play both from the top: every sample must match. The first has been
    // told each thing as it was done; the second, everything at once from the file.
    for (Rig* rig : {&made, &opened}) {
        rig->session().view = View::Song;
        rig->frames(1);
        rig->render(96000); // making the song played a drum by hand once; let that ring out
        rig->tap(START);
    }
    const std::vector<float> a = made.render(6 * kBar), b = opened.render(6 * kBar);
    CHECK(peakOf(a) > 0.05f);
    CHECK(a == b);
    for (int track = 0; track < 3; ++track) CHECK(opened.engine->trackPeak(track) > 0.f || made.engine->trackPeak(track) == 0.f);
    CHECK(opened.engine->playScene() == made.engine->playScene());
}

void testNewSongAndTheList() {
    const std::string folder = tempFolder("test");
    Rig rig(folder);
    fillSong(rig);
    rig.session().saveNow();
    const std::string first = rig.session().songName();

    rig.session().newSong();
    const std::string second = rig.session().songName();
    CHECK(second != first);
    CHECK(rig.project().trackCount() == 1 && rig.project().tracks[0].drums[0][0].empty() && rig.project().tempo == 120.f);
    // The engine was emptied with it: playing makes no sound, and the two synths are gone.
    rig.tap(L2);
    rig.tap(START);
    CHECK(peakOf(rig.render(2 * kBar)) == 0.f);
    rig.tap(START);
    Command note;
    note.type = Command::NoteOn;
    note.track = 1;
    note.a = 60;
    note.value = 1.f;
    rig.engine->send(note);
    CHECK(peakOf(rig.render(4000)) == 0.f);
    // And its tracks can be used again.
    CHECK(rig.session().addTrack(TrackKind::Jx3p));
    rig.engine->send(note);
    CHECK(peakOf(rig.render(4000)) > 0.f);
    rig.project().playing = true; // silent placing
    rig.app.drums().setStep(4, 4, 1.f);
    rig.project().playing = false;
    rig.session().saveNow();

    // The list: both, the one just saved first.
    const std::vector<std::string> names = rig.session().songNames();
    CHECK(names.size() == 2);
    CHECK(names.size() == 2 && names[0] == second && names[1] == first);

    // Opening the first brings all of it back, and saves the second on the
    // way, with a change made a moment ago and not yet written.
    rig.project().playing = true;
    rig.app.drums().setStep(5, 5, 1.f);
    rig.project().playing = false;
    CHECK(rig.session().openSong(first));
    CHECK(rig.session().songName() == first && rig.project().trackCount() == 3);
    CHECK(rig.project().tracks[1].kind == TrackKind::Phazed); // track 2 is Phazed again, not the JAX-EP just added
    CHECK(!rig.session().openSong("no such song"));
    CHECK(rig.session().songName() == first);
    std::string onDisk;
    CHECK(readTextFile(folder + "/" + second + ".song", onDisk) && onDisk.find("track jaxep") != std::string::npos);
    CHECK(onDisk.find("hit 6 6 1") != std::string::npos);
    // The next start opens the one that was open last.
    Rig next(folder, 5);
    CHECK(next.session().songName() == first);
}

void testTheSongListOnScreen() {
    const std::string folder = tempFolder("test");
    Rig rig(folder);
    fillSong(rig);
    rig.session().saveNow();
    const std::string first = rig.session().songName();
    rig.session().view = View::Song;

    // SELECT, alone, opens the list. B closes it.
    rig.tap(SELECT);
    CHECK(rig.app.song().listingSongs());
    rig.tap(B);
    CHECK(!rig.app.song().listingSongs());
    rig.tap(SELECT);
    rig.tap(SELECT);
    CHECK(!rig.app.song().listingSongs());
    // SELECT held with something else is not "alone".
    rig.key(SELECT, true);
    rig.tap(DOWN);
    rig.key(SELECT, false);
    CHECK(!rig.app.song().listingSongs());

    // The top row starts a new song.
    rig.tap(SELECT);
    rig.tap(A);
    CHECK(!rig.app.song().listingSongs());
    const std::string second = rig.session().songName();
    CHECK(second != first && rig.project().trackCount() == 1);
    rig.project().playing = true;
    rig.app.drums().setStep(1, 1, 1.f);
    rig.project().playing = false;

    // Below it, the saved songs. The first one made is there to open.
    rig.tap(SELECT);
    rig.tap(UP); // at the top: a press goes round to the bottom (G35)...
    CHECK(rig.app.song().listCursor() == static_cast<int>(rig.app.song().listedSongs().size()));
    rig.tap(DOWN); // ...and back round to the top
    CHECK(rig.app.song().listCursor() == 0);
    rig.tap(DOWN);
    rig.tap(A);
    CHECK(rig.session().songName() == first || rig.session().songName() == second);
    if (rig.app.song().listingRevs()) rig.tap(SELECT); // it was the open song: A showed its revs. Close them.
    CHECK(!rig.app.song().listingSongs());
    if (rig.session().songName() == second) { // the new one was listed first; the old one is next
        rig.tap(SELECT);
        rig.tap(DOWN, 2);
        rig.tap(A);
    }
    CHECK(rig.session().songName() == first && rig.project().trackCount() == 3);
    CHECK(rig.app.song().cursorScene() == 0 && rig.app.song().cursorColumn() == 0);
    // While the list is open the buttons do nothing else, but START: it plays and stops, as on every
    // screen (gesture audit G39; it did nothing here).
    rig.tap(SELECT);
    rig.tap(START);
    CHECK(rig.project().playing && rig.app.song().listingSongs());
    rig.tap(START);
    CHECK(!rig.project().playing && rig.app.song().listingSongs());
    rig.tap(B);
    // Without a folder (as in the other tests) the list still offers a new song.
    Rig bare;
    bare.session().view = View::Song;
    bare.app.drums().setStep(0, 0, 1.f);
    bare.tap(SELECT);
    bare.tap(A);
    CHECK(bare.project().tracks[0].drums[0][0].empty());
}

void testFreeNoteLengthsAreKept() {
    std::unique_ptr<Project> song(new Project);
    CHECK(parseSong("apotheca-song 1\ntrack phazed\nscene 1\nnote 3 60 2.375 0.8\nnote 16 61 9 0.8\nnote 1 62 0.001 0.8\nchord 5 1.5 0.8 0 60 C 0 4 7\n", *song));
    const NotePattern& p = song->tracks[0].notes[0][0];
    CHECK(p.notes[0].length == 2.375f);
    CHECK(p.notes[1].length == 1.f);              // not past the end of the bar
    CHECK(p.notes[2].length == kShortestNote);    // nor shorter than the engine will play
    CHECK(p.chords[0].length == 1.5f);
    const std::string text = songText(*song);
    CHECK(text.find("note 3 60 2.375 0.8\n") != std::string::npos && text.find("chord 5 1.5 0.8 ") != std::string::npos);
    std::unique_ptr<Project> again(new Project);
    CHECK(parseSong(text, *again) && songText(*again) == text);
}

// Chords end to end: one ends on the step the next begins. The writer goes through the slots in
// order and the reader puts each in the first free slot, so a chord placed at step 5 and then one at
// step 1 is written later-chord-first. Both must come back.
void testChordsEndToEndLoadBack() {
    NotePattern bar;
    bar.chords[0].step = 4; // step 5
    bar.chords[1].step = 0; // step 1, ending where the other begins
    for (int i = 0; i < 2; ++i) {
        ChordEvent& c = bar.chords[i];
        c.length = 4.f;
        c.velocity = 0.8f;
        c.root = 60;
        c.count = 3;
        c.intervals[1] = 4;
        c.intervals[2] = 7;
    }
    std::unique_ptr<Project> song(new Project);
    song->tracks[1].kind = TrackKind::Phazed;
    song->tracks[1].notes[0][0] = bar;
    const std::string text = songText(*song);
    CHECK(text.find("chord 5 4 ") < text.find("chord 1 4 "));
    std::unique_ptr<Project> again(new Project);
    CHECK(parseSong(text, *again));
    const NotePattern& back = again->tracks[1].notes[0][0];
    int found = 0;
    for (const ChordEvent& c : back.chords)
        if (c.velocity > 0.f) found += (c.step == 0 || c.step == 4) && c.length == 4.f ? 1 : 100;
    CHECK(found == 2);
}

void testRevs() {
    const std::string folder = tempFolder("test");
    Rig rig(folder);
    Session& session = rig.session();
    fillSong(rig);
    rig.project().playing = false;
    session.saveNow();
    const std::string name = session.songName();
    const std::string first = songText(rig.project());
    const float firstTempo = rig.project().tempo;
    CHECK(firstTempo != 90.f && firstTempo != 150.f && firstTempo != 77.f);

    // A rev is the song as it is now, in a file of its own.
    CHECK(session.revs().empty());
    CHECK(session.saveRev() == 1);
    CHECK(exists(folder + "/" + name + ".1.rev"));
    std::string text;
    CHECK(readTextFile(folder + "/" + name + ".1.rev", text) && text == first);
    CHECK(!session.revWhen(1).empty() && session.revWhen(2).empty());
    rig.project().tempo = 90.f;
    CHECK(session.saveRev() == 2);
    CHECK(session.revs() == std::vector<int>({2, 1})); // newest first
    CHECK(readTextFile(folder + "/" + name + ".song", text) && text.find("tempo 90") != std::string::npos); // saving a rev saves the song too
    CHECK(session.songNames().size() == 1); // revs are not songs
    // Files that only look like revs are not listed.
    writeTextFile(folder + "/" + name + ".x.rev", first);
    writeTextFile(folder + "/" + name + ".0.rev", first);
    writeTextFile(folder + "/" + name + "..rev", first);
    writeTextFile(folder + "/" + name + ".1234567.rev", first);
    writeTextFile(folder + "/someone else.7.rev", first);
    writeTextFile(folder + "/" + name + ".5.song", first);
    writeTextFile(folder + "/" + name + ".7.txt", first);
    CHECK(session.revs() == std::vector<int>({2, 1}));
    std::remove((folder + "/" + name + ".5.song").c_str());

    // Going back: where the song was is kept first, because no rev holds it.
    rig.project().tempo = 150.f;
    const std::string third = songText(rig.project());
    CHECK(session.openRev(1));
    CHECK(session.revs() == std::vector<int>({3, 2, 1}));
    CHECK(readTextFile(folder + "/" + name + ".3.rev", text) && text == third);
    CHECK(songText(rig.project()) == first && rig.project().tempo == firstTempo);
    CHECK(readTextFile(folder + "/" + name + ".song", text) && text == first); // and the song file follows
    CHECK(readTextFile(folder + "/" + name + ".1.rev", text) && text == first); // the rev itself is never rewritten
    CHECK(session.songName() == name);
    // Now the song is what rev 1 holds: going elsewhere needs no new rev.
    CHECK(session.openRev(2));
    CHECK(session.revs().size() == 3 && rig.project().tempo == 90.f);
    CHECK(session.openRev(2)); // to where it already is
    CHECK(session.revs().size() == 3);
    // A rev that is not there, or is not a song: nothing happens.
    CHECK(!session.openRev(99));
    writeTextFile(folder + "/" + name + ".9.rev", "not a song");
    rig.project().tempo = 101.f;
    CHECK(!session.openRev(9));
    CHECK(rig.project().tempo == 101.f && session.revs().size() == 4);
    std::remove((folder + "/" + name + ".9.rev").c_str());

    // The engine goes back too: empty the song, hear nothing, go back, hear them.
    {
        std::unique_ptr<Project> blank(new Project);
        rig.project() = *blank;
    }
    session.applyProject();
    rig.session().view = View::Pattern;
    rig.tap(START);
    CHECK(peakOf(rig.render(24000)) < 1e-5f);
    rig.tap(START);
    CHECK(session.openRev(1));
    rig.tap(START);
    CHECK(peakOf(rig.render(24000)) > 0.01f);
    rig.tap(START);

    // ---- on screen: SELECT, then Y saves one (X hears, everywhere: it saves nothing) ----
    rig.session().view = View::Song;
    const int before = static_cast<int>(session.revs().size());
    rig.tap(SELECT);
    rig.tap(X);
    CHECK(static_cast<int>(session.revs().size()) == before && rig.app.song().listingSongs());
    rig.tap(Y);
    CHECK(static_cast<int>(session.revs().size()) == before + 1 && rig.app.song().listingSongs());
    // SELECT + Y is NEXT SCENE on every tab (gesture audit G03), but not in this list: here it is the list's Y.
    const int scenes = rig.project().sceneCount();
    rig.key(SELECT, true);
    rig.tap(Y);
    rig.key(SELECT, false);
    CHECK(static_cast<int>(session.revs().size()) == before + 2 && rig.app.song().listingSongs() && rig.project().sceneCount() == scenes);
    // A on the song that is open shows its revs.
    rig.tap(DOWN);
    rig.tap(A);
    CHECK(rig.app.song().listingRevs() && rig.app.song().listCursor() == 0);
    CHECK(session.songName() == name);
    rig.tap(A); // the top row: save a rev
    CHECK(static_cast<int>(session.revs().size()) == before + 3 && rig.app.song().listingRevs());
    rig.tap(X); // X does not
    CHECK(static_cast<int>(session.revs().size()) == before + 3);
    rig.tap(Y); // Y does it here as well, and the list shows the new one
    CHECK(static_cast<int>(session.revs().size()) == before + 4);
    rig.run(DOWN);
    CHECK(rig.app.song().listCursor() == before + 5); // a run stops at the oldest (after SAVE A REV and NEW NAME)
    rig.run(UP);
    CHECK(rig.app.song().listCursor() == 0);
    rig.tap(UP); // a press at the top goes round to the oldest (G35)
    CHECK(rig.app.song().listCursor() == before + 5);
    rig.tap(DOWN);
    CHECK(rig.app.song().listCursor() == 0);
    // B goes back to the songs, not out.
    rig.tap(B);
    CHECK(rig.app.song().listingSongs() && !rig.app.song().listingRevs());
    rig.tap(A);
    CHECK(rig.app.song().listingRevs());
    // A on a rev goes back to it and closes the list. The oldest is rev 1.
    rig.project().tempo = 77.f;
    rig.run(DOWN);
    rig.tap(A);
    CHECK(!rig.app.song().listingSongs() && rig.project().tempo == firstTempo);
    CHECK(songText(rig.project()) == first);
    // SELECT again opens on the songs, not the revs.
    rig.tap(SELECT);
    CHECK(rig.app.song().listingSongs() && !rig.app.song().listingRevs());
    rig.tap(SELECT);

    // Revs belong to their song.
    session.newSong();
    CHECK(session.revs().empty());
    CHECK(session.openSong(name) && session.revs().size() >= 6);

    // An empty song that was never written has nothing to keep.
    session.newSong();
    CHECK(session.saveRev() == 0 && session.revs().empty());

    // With no song folder there is nowhere to keep one.
    Rig loose;
    CHECK(loose.session().saveRev() == 0 && loose.session().revs().empty() && !loose.session().openRev(1));
}

void testASongMadeAMomentAgoIsInTheList() {
    // Nothing has been saved yet when SELECT is pressed: the list must still
    // show the song, so its revs can be reached.
    const std::string folder = tempFolder("test");
    Rig rig(folder);
    fillSong(rig);
    rig.project().playing = false;
    rig.session().view = View::Song;
    CHECK(rig.session().songNames().empty());
    rig.tap(SELECT);
    rig.tap(DOWN);
    CHECK(rig.app.song().listCursor() == 1);
    rig.tap(A);
    CHECK(rig.app.song().listingRevs());
    rig.tap(SELECT);
}

void testRenamingAndDeletingSongs() {
    const std::string folder = tempFolder("test");
    Rig rig(folder);
    Session& session = rig.session();
    SongScreen& song = rig.app.song();
    fillSong(rig);
    rig.project().playing = false;
    session.saveNow();
    const std::string first = session.songName();
    const std::string text = songText(rig.project());
    CHECK(session.saveRev() == 1 && session.saveRev() == 2);
    // A neighbour whose name starts the same way must never be touched.
    writeTextFile(folder + "/" + first + " two.song", text);
    writeTextFile(folder + "/" + first + " two.1.rev", text);

    // ---- a new name: NEW NAME in the open song's revs --------------------------------
    session.view = View::Song;
    // Put the list's cursor on a song, wherever the list has it just now.
    const auto goToSong = [&](const std::string& name) {
        rig.run(UP); // (a run stops at the top)
        for (std::size_t i = 0; i < song.listedSongs().size(); ++i)
            if (song.listedSongs()[i] == name) rig.tap(DOWN, static_cast<int>(i) + 1);
    };
    rig.tap(SELECT);
    goToSong(first);
    rig.tap(Y); // Y on the open song is a rev now, not a name
    CHECK(session.songName() == first && session.revs().size() == 3);
    std::remove((folder + "/" + first + ".3.rev").c_str());
    CHECK(session.revs().size() == 2);
    rig.tap(A); // its revs
    rig.tap(DOWN);
    CHECK(song.listingRevs() && song.listCursor() == 1);
    rig.tap(A); // NEW NAME
    const std::string second = session.songName();
    CHECK(song.listingRevs());
    rig.tap(B); // back to the songs
    CHECK(second != first && !exists(folder + "/" + first + ".song") && exists(folder + "/" + second + ".song"));
    CHECK(exists(folder + "/" + second + ".1.rev") && exists(folder + "/" + second + ".2.rev") && !exists(folder + "/" + first + ".1.rev"));
    CHECK(session.revs() == std::vector<int>({2, 1}));
    std::string last;
    CHECK(readTextFile(folder + "/last.txt", last) && last == second + "\n");
    CHECK(exists(folder + "/" + first + " two.song") && exists(folder + "/" + first + " two.1.rev"));
    CHECK(song.listingSongs() && song.listedSongs()[static_cast<std::size_t>(song.listCursor() - 1)] == second); // the cursor is still on it
    CHECK(songText(rig.project()) == text);
    rig.tap(A); // its revs again, NEW NAME again: another
    rig.tap(DOWN);
    rig.tap(A);
    CHECK(session.songName() != second && session.songName() != first);
    const std::string third = session.songName();
    rig.tap(B);
    CHECK(song.listingSongs() && song.listedSongs()[static_cast<std::size_t>(song.listCursor() - 1)] == third);
    // Y elsewhere names nothing.
    rig.run(UP);
    rig.tap(Y);
    CHECK(session.songName() == third);
    goToSong(first + " two");
    rig.tap(Y);
    CHECK(session.songName() == third && exists(folder + "/" + first + " two.song"));

    // ---- deleting: hold B on a song for a second --------------------------------------
    // A tap of B only closes the list.
    rig.tap(B);
    CHECK(!song.listingSongs() && exists(folder + "/" + first + " two.song"));
    rig.tap(SELECT);
    goToSong(first + " two");
    // Held, but not long enough.
    rig.key(B, true);
    rig.frames(50); // 0.8 s
    CHECK(exists(folder + "/" + first + " two.song") && song.listingSongs());
    rig.key(B, false);
    CHECK(!song.listingSongs());
    // Held, and the cursor moved off it: called off.
    rig.tap(SELECT);
    goToSong(first + " two");
    rig.key(B, true);
    rig.frames(30);
    rig.key(SDLK_i, true); // the stick, up: no button is pressed, but the cursor leaves the row
    rig.frames(2);
    rig.key(SDLK_i, false);
    rig.frames(60);
    rig.key(B, false);
    CHECK(exists(folder + "/" + first + " two.song") && song.listingSongs());
    goToSong(first + " two");
    // Held for the whole second: gone from the list, and moved, not destroyed.
    rig.key(B, true);
    rig.frames(64);
    CHECK(!exists(folder + "/" + first + " two.song") && !exists(folder + "/" + first + " two.1.rev"));
    CHECK(exists(folder + "/deleted/" + first + " two.song") && exists(folder + "/deleted/" + first + " two.1.rev"));
    CHECK(song.listingSongs() && song.listedSongs() == std::vector<std::string>({third}));
    rig.key(B, false); // letting go after that does not also close the list
    CHECK(song.listingSongs());
    CHECK(session.songName() == third && exists(folder + "/" + third + ".song") && exists(folder + "/" + third + ".2.rev"));
    CHECK(readTextFile(folder + "/deleted/" + first + " two.song", last) && last == text);
    // NEW SONG cannot be deleted.
    rig.run(UP);
    rig.key(B, true);
    rig.frames(80);
    rig.key(B, false);
    CHECK(exists(folder + "/" + third + ".song"));

    // Deleting the open song: a new, empty one takes its place, and nothing is written over what was moved.
    // Files that only look like its own stay where they are.
    writeTextFile(folder + "/" + third + "s.song", text);
    writeTextFile(folder + "/" + third + ".old.rev", text);
    writeTextFile(folder + "/" + third + ".7x.rev", text);
    rig.tap(SELECT);
    goToSong(third);
    rig.key(B, true);
    rig.frames(64);
    rig.key(B, false);
    CHECK(!exists(folder + "/" + third + ".song") && exists(folder + "/deleted/" + third + ".song") && exists(folder + "/deleted/" + third + ".1.rev"));
    CHECK(session.songName() != third && rig.project().trackCount() == 1 && rig.project().tracks[0].drums[0][0].empty());
    CHECK(song.listedSongs() == std::vector<std::string>({third + "s"}));
    CHECK(exists(folder + "/" + third + "s.song") && exists(folder + "/" + third + ".old.rev") && exists(folder + "/" + third + ".7x.rev"));
    rig.frames(200); // the autosave comes round: an empty song is still not worth a file
    session.saveNow();
    CHECK(session.songNames().size() == 1 && !exists(folder + "/" + third + ".song"));
    CHECK(readTextFile(folder + "/deleted/" + third + ".song", last) && last == text);
    // At the next start there is no "last song" to come back to.
    Rig next(folder);
    CHECK(next.project().trackCount() == 1 && next.project().tracks[0].drums[0][0].empty());
    // What cannot be deleted.
    CHECK(!session.deleteSong("no such song") && !session.deleteSong(""));
    // A name is never a path: nothing outside the song folder can be reached.
    const std::string outside = folder.substr(folder.rfind('/') + 1) + "-victim";
    writeTextFile(folder + "/../" + outside + ".song", text);
    CHECK(!session.deleteSong("../" + outside) && exists(folder + "/../" + outside + ".song"));
    std::remove((folder + "/../" + outside + ".song").c_str());
    Rig loose;
    CHECK(!loose.session().deleteSong("x") && loose.session().renameSong() == loose.session().songName());
}

void testNamesDoNotRepeat() {
    const std::string folder = tempFolder("test");
    Rig rig(folder, 3);
    std::vector<std::string> seen;
    for (int i = 0; i < 40; ++i) {
        rig.project().playing = true;
        rig.app.drums().setStep(0, i % 16, 1.f);
        rig.project().playing = false;
        rig.session().saveNow();
        for (const std::string& name : seen) CHECK(name != rig.session().songName());
        seen.push_back(rig.session().songName());
        rig.session().newSong();
    }
    CHECK(rig.session().songNames().size() == 40);
}

} // namespace

// A cell made shorter hides its last bars; made longer again they come back as they were. That
// holds through the file (save and open), and through undo, which reads the song from its text.
void testHiddenBarsAreKept() {
    Rig rig;
    Session& session = rig.session();
    Project& project = rig.project();
    CHECK(session.addTrack(TrackKind::Phazed));
    rig.frames(2);
    session.setCellBars(0, 0, 2);
    session.setCellBars(1, 0, 4);
    project.tracks[0].drums[0][0].level[0][0] = 0.9f;
    project.tracks[0].drums[0][1].level[1][4] = 0.7f; // a snare in bar 2 only
    project.tracks[0].drums[0][1].fx[1][4].ratchet = 3;
    session.sendDrumPattern(0, 0);
    project.tracks[0].drums[1][1].level[2][2] = 0.4f; // and in scene 2, a one-bar cell with nothing in its one bar: its hidden bar still goes in the file
    session.sendDrumPattern(0, 1);
    NotePattern& third = project.tracks[1].notes[0][2];
    third.notes[0].step = 2;
    third.notes[0].pitch = 64;
    third.notes[0].length = 20.f; // over the bar line, into the fourth
    third.notes[0].velocity = 0.6f;
    third.chords[0].step = 8;
    third.chords[0].length = 4.f;
    third.chords[0].velocity = 0.5f;
    third.chords[0].root = 60;
    third.chords[0].count = 3;
    third.chords[0].intervals[1] = 4;
    third.chords[0].intervals[2] = 7;
    session.sendNotePattern(1, 0);
    rig.frames(60);
    session.setCellBars(0, 0, 1);
    session.setCellBars(1, 0, 2);
    rig.frames(60);

    const std::string text = songText(project);
    std::unique_ptr<Project> opened(new Project);
    CHECK(parseSong(text, *opened));
    CHECK(opened->tracks[0].bars[0] == 1 && opened->tracks[1].bars[0] == 2);
    CHECK(opened->tracks[0].drums[0][1].level[1][4] == 0.7f && opened->tracks[0].drums[0][1].fx[1][4].ratchet == 3);
    CHECK(opened->tracks[1].notes[0][2].notes[0].velocity == 0.6f && opened->tracks[1].notes[0][2].notes[0].length == 20.f);
    CHECK(opened->tracks[1].notes[0][2].chords[0].velocity == 0.5f && opened->tracks[1].notes[0][2].chords[0].count == 3);
    CHECK(opened->tracks[0].bars[1] == 1 && opened->tracks[0].drums[1][1].level[2][2] == 0.4f);
    CHECK(songText(*opened) == text);
    // Written after a "bar K" past the cell's end: a program from before reads no line of them.
    const std::size_t hidden = text.find("bar 2\nseeds");
    CHECK(hidden != std::string::npos && text.find("hit 2 5 0.7", hidden) != std::string::npos);
    // A song with no hidden bars is written as it always was.
    {
        std::unique_ptr<Project> plain(new Project);
        CHECK(parseSong("apotheca-song 1\ntrack drums\nscene 1\nseeds 0 0 0 0 0 0 0 0\nhit 1 1 0.9 0 1 0\n", *plain));
        CHECK(songText(*plain).find("bar") == std::string::npos);
    }

    // Undo of an edit on the same track leaves the hidden bar where it is.
    project.tracks[0].drums[0][0].level[3][8] = 0.5f;
    session.sendDrumPattern(0, 0);
    rig.frames(60);
    CHECK(session.undo() && project.tracks[0].drums[0][0].level[3][8] == 0.f);
    CHECK(project.tracks[0].drums[0][1].level[1][4] == 0.7f);
    CHECK(project.tracks[1].notes[0][2].notes[0].velocity == 0.6f);

    // Opened again and made longer: the bar comes back as it was, not a copy of the first.
    {
        Rig other;
        other.project() = *opened;
        other.session().applyProject();
        other.frames(2);
        other.session().setCellBars(0, 0, 2);
        other.session().setCellBars(1, 0, 4);
        CHECK(other.project().tracks[0].drums[0][1].level[1][4] == 0.7f && other.project().tracks[0].drums[0][1].level[0][0] == 0.f);
        CHECK(other.project().tracks[1].notes[0][2].notes[0].pitch == 64 && other.project().tracks[1].notes[0][2].notes[0].length == 20.f);
    }
}

// A song (and settings, a rev: everything written by writeTextFile) is on the card before it
// takes the old file's place, and the move is on the card after. Without the first, a flat
// battery could leave the song empty: the card may be given the move before the words.
void testSavedToTheCardBeforeItIsMoved() {
#ifdef __linux__
    char real[PATH_MAX];
    const std::string made = tempFolder("test");
    const std::string folder = realpath(made.c_str(), real) ? real : made;
    const auto steps = [&](const std::string& path) {
        std::lock_guard<std::mutex> hold(gDiskMutex);
        int synced = -1, moved = -1, folderSynced = -1;
        for (int i = 0; i < static_cast<int>(gDisk.size()); ++i) {
            if (gDisk[i] == "fsync " + path + ".part" && synced < 0) synced = i;
            if (gDisk[i] == "rename " + path + ".part > " + path && moved < 0) moved = i;
            if (gDisk[i] == "fsync " + folder && moved >= 0 && folderSynced < 0) folderSynced = i;
        }
        return synced >= 0 && moved > synced && folderSynced > moved;
    };
    {
        std::lock_guard<std::mutex> hold(gDiskMutex);
        gDisk.clear();
    }
    CHECK(writeTextFile(folder + "/a.song", "apotheca-song 1\n"));
    CHECK(steps(folder + "/a.song"));
    std::string back;
    CHECK(readTextFile(folder + "/a.song", back) && back == "apotheca-song 1\n");
    // The autosave goes that way.
    Rig rig(folder);
    rig.project().tempo = 97.f;
    rig.session().saveNow();
    CHECK(steps(folder + "/" + rig.session().songName() + ".song"));
#else
    std::printf("(fsync's order is checked on Linux only)\n");
#endif
}

// A deleted song goes to "deleted" with its revs, under a name nothing there has: new songs reuse
// the names of deleted ones, and the second "ash well" deleted wrote over the first.
void testADeletedSongIsNeverWrittenOver() {
    const std::string folder = tempFolder("test");
    Rig rig(folder);
    Session& session = rig.session();
    const std::string name = session.songName();
    rig.project().tempo = 90.f;
    session.saveNow();
    CHECK(session.saveRev() == 1);
    session.newSong();
    CHECK(session.deleteSong(name));
    // The same name again, with another song in it and a rev of its own.
    CHECK(writeTextFile(folder + "/" + name + ".song", "apotheca-song 1\ntempo 150\n") && writeTextFile(folder + "/" + name + ".3.rev", "apotheca-song 1\ntempo 151\n"));
    CHECK(session.deleteSong(name) && !exists(folder + "/" + name + ".song") && !exists(folder + "/" + name + ".3.rev"));
    std::string text;
    CHECK(readTextFile(folder + "/deleted/" + name + ".song", text) && text.find("tempo 90\n") != std::string::npos);
    CHECK(exists(folder + "/deleted/" + name + ".1.rev") && !exists(folder + "/deleted/" + name + ".3.rev"));
    CHECK(readTextFile(folder + "/deleted/" + name + " 2.song", text) && text == "apotheca-song 1\ntempo 150\n");
    CHECK(readTextFile(folder + "/deleted/" + name + " 2.3.rev", text) && text == "apotheca-song 1\ntempo 151\n");
    // A name whose only trace there is a rev is taken too.
    CHECK(writeTextFile(folder + "/deleted/lone.7.rev", "apotheca-song 1\n") && writeTextFile(folder + "/lone.song", "apotheca-song 1\ntempo 60\n"));
    CHECK(binSong(folder, "lone") && exists(folder + "/deleted/lone 2.song") && !exists(folder + "/deleted/lone.song"));
    CHECK(!binSong(folder, "never was"));
}

// A folder named like a song or a rev is not one: deleting leaves it where it is (audit #8).
void testADeletedSongLeavesFoldersAlone() {
    const std::string folder = tempFolder("test");
    CHECK(writeTextFile(folder + "/x.song", "apotheca-song 1\n") && writeTextFile(folder + "/x.2.rev", "apotheca-song 1\n"));
    mkdir((folder + "/x.1.rev").c_str(), 0755); // a folder named like a rev
    mkdir((folder + "/y.song").c_str(), 0755);  // a folder named like a song
    CHECK(binSong(folder, "x"));
    CHECK(!exists(folder + "/x.song") && !exists(folder + "/x.2.rev"));
    CHECK(exists(folder + "/x.1.rev") && exists(folder + "/deleted/x.song") && exists(folder + "/deleted/x.2.rev"));
    CHECK(!binSong(folder, "y") && exists(folder + "/y.song")); // no song file: nothing to bin
}

// A move that fails halfway is put back: the song is all where it was (audit #7).
void testADeletedSongRollsBack() {
    const std::string folder = tempFolder("test");
    CHECK(writeTextFile(folder + "/x.song", "apotheca-song 1\n") && writeTextFile(folder + "/x.1.rev", "apotheca-song 1\n"));
    mkdir((folder + "/deleted").c_str(), 0755);
    mkdir((folder + "/deleted/x.1.rev").c_str(), 0755); // in the way of the rev's move
    CHECK(!binSong(folder, "x"));
    CHECK(exists(folder + "/x.song") && exists(folder + "/x.1.rev") && !exists(folder + "/deleted/x.song"));
}

// Past the doubles' end, numbers are held to their limits and the line goes on (audit #9).
void testPastDoubleEndNumbersAreHeld() {
    std::unique_ptr<Project> p(new Project);
    CHECK(parseSong("apotheca-song 1\ntempo 1e999\nrepeats 1 1e999 3\ntrack drums\nscene 1\nhit 1 1 1e999\n", *p));
    CHECK(p->tempo == kMaxTempo);
    CHECK(p->repeats[0] == 1 && p->repeats[1] == kMaxRepeats && p->repeats[2] == 3);
    CHECK(p->tracks[0].drums[0][0].level[0][0] == 1.f);
}

// "settings" before "preset" reads as "preset" before "settings": the preset never eats them (audit #33).
void testSettingsBeforePresetAreKept() {
    std::string settings = "settings";
    for (int i = 0; i < 40; ++i) settings += " 5";
    settings += "\n";
    std::unique_ptr<Project> a(new Project), b(new Project), c(new Project);
    CHECK(parseSong("apotheca-song 1\ntrack phazed\npreset 1\n" + settings, *a));
    CHECK(parseSong("apotheca-song 1\ntrack phazed\n" + settings + "preset 1\n", *b));
    CHECK(parseSong("apotheca-song 1\ntrack phazed\npreset 1\n", *c));
    CHECK(songText(*a) == songText(*b)); // the order changes nothing
    CHECK(songText(*a) != songText(*c)); // the settings took, not the bare preset
}

// A note or chord before its scene's "bars" keeps its length; past even the longest cell it is cut (audit #34).
void testNotesBeforeBarsKeepTheirLength() {
    std::unique_ptr<Project> p(new Project);
    CHECK(parseSong("apotheca-song 1\ntrack phazed\nscene 1\nnote 1 60 100 0.8\nbars 8\n", *p));
    CHECK(p->tracks[0].notes[0][0].notes[0].length == 100.f);
    std::unique_ptr<Project> q(new Project);
    CHECK(parseSong("apotheca-song 1\ntrack phazed\nscene 1\nnote 1 60 200 0.8\nbars 1\n", *q));
    CHECK(q->tracks[0].notes[0][0].notes[0].length == 16.f);
    std::unique_ptr<Project> r(new Project);
    CHECK(parseSong("apotheca-song 1\ntrack phazed\nscene 1\nchord 1 100 0.8 0 60 C 0 4 7\nbars 8\n", *r));
    CHECK(r->tracks[0].notes[0][0].chords[0].length == 100.f);
}

// A fractional address is no address: the line is refused, not cut down (audit #35).
void testFractionalAddressesAreRefused() {
    std::unique_ptr<Project> p(new Project);
    CHECK(parseSong("apotheca-song 1\ntrack drums\nscene 1\nhit 1.9 1.9 0.5\nhit 2 3 0.8\n", *p));
    CHECK(p->tracks[0].drums[0][0].level[0][0] == 0.f);  // not lane 1 step 1
    CHECK(p->tracks[0].drums[0][0].level[1][2] == 0.8f); // whole ones land
    std::unique_ptr<Project> q(new Project);
    CHECK(parseSong("apotheca-song 1\ntrack drums\nscene 1.5\nhit 1 1 0.8\n", *q));
    CHECK(q->tracks[0].drums[0][0].level[0][0] == 0.f); // a fractional scene is no scene
}

// The first line is "<word> <version>": the word with anything stuck to it, or with no version,
// is not a song (audit #37).
void testSongHeaders() {
    std::unique_ptr<Project> p(new Project);
    CHECK(!parseSong("apotheca-songXYZ\ntempo 100\n", *p));
    CHECK(!parseSong("apotheca-song", *p));
    CHECK(!parseSong("apotheca-song\n", *p));
    CHECK(!parseSong("apotheca-song \ntempo 100\n", *p));
    CHECK(!parseSong("apotheca-song 1 X\ntempo 100\n", *p));
    CHECK(parseSong("apotheca-song 1\r\ntempo 100\n", *p) && p->tempo == 100.f);
    CHECK(parseSong("apotheca-song 7\ntempo 100\n", *p) && p->tempo == 100.f); // a later version still opens
    std::vector<std::size_t> starts;
    CHECK(!cutSongAt("apotheca-songXYZ\n", starts));
    std::unique_ptr<TrackData> kit(new TrackData);
    CHECK(!readKit("apotheca-kitXYZ\n", *kit) && !readKit("apotheca-kit\n", *kit));
}

// A send to no bus is refused, even as not-a-number through a stream (audit #51: its neighbors' shape).
void testSendWithABadBusIsRefused() {
    EffectData effects[kTrackSlots] = {};
    float send[kBuses] = {};
    std::uint8_t glideFrom = 0;
    ModSettings mods[kModsPerTrack] = {};
    const SoundParts parts{TrackKind::Phazed, effects, send, &glideFrom, mods};
    std::istringstream nan("nan 0.5");
    CHECK(readSoundLine("send", nan, parts) == SoundLine::Refused);
    std::istringstream fract("1.9 0.5");
    CHECK(readSoundLine("send", fract, parts) == SoundLine::Refused);
    std::istringstream whole("2 0.5");
    CHECK(readSoundLine("send", whole, parts) == SoundLine::Taken && send[1] == 0.5f);
}

// A song kept with Windows' line ends (edited on a computer, sent from the page) reads as the same
// song: its recordings, its sampler's sound, its chord pack and its names. They were dropped, as
// a name that ends in the line end's \r is not a name.
void testWindowsLineEnds() {
    const std::string plain = "apotheca-song 1\ntempo 97\npack jazz\ntrack drums\nname BEATS\nsample 1 0 kick\nscene 1\nhit 1 1 0.8\n"
                              "track sampler\nsound pads/warm\n";
    std::string windows;
    for (char c : plain) {
        if (c == '\n') windows += '\r';
        windows += c;
    }
    std::unique_ptr<Project> a(new Project), b(new Project);
    CHECK(parseSong(plain, *a) && parseSong(windows, *b));
    CHECK(std::string(b->tracks[0].laneSample[0]) == "kick" && std::string(b->tracks[1].sample) == "pads/warm");
    CHECK(std::string(b->chordPack) == "jazz" && std::string(b->tracks[0].name) == "BEATS" && b->tracks[0].drums[0][0].level[0][0] == 0.8f);
    CHECK(songText(*a) == songText(*b));
    // A rename follows into such a file, and leaves its line ends as they were.
    std::string renamed = windows;
    CHECK(renameRecordings(renamed, {{"kick", "kicks/808"}, {"pads/warm", "soft"}}));
    CHECK(renamed.find("sample 1 0 kicks/808\r\n") != std::string::npos && renamed.find("sound soft\r\n") != std::string::npos);
    CHECK(renamed.find("tempo 97\r\n") != std::string::npos);
}

// Numbers too big for an int or a float, in a file made by hand or damaged: each is held to its
// limits, the same on every machine. (Made into an int first, "repeats 1e300" read as 1 on the
// desk and as 16 on the handheld, and "preset -1e300" as the last preset.)
void testHugeNumbersAreHeldToTheirLimits() {
    std::unique_ptr<Project> song(new Project);
    CHECK(parseSong("apotheca-song 1\ntempo 1e300\nrepeats 1e300 -1e300 3\nlength 1e300\n"
                    "track drums\nlanes 1e300 -1e300\nsample 1 1e300 kick\nscene 1\nseeds 1e300 -1e300 77\nhit 1 1 1e300 -1e300 1e300 0 1e300\nstepfx 1 1 1e300 1e300 0 0\n"
                    "track phazed\npreset -1e300\nmacros 1e300 -1e300\nsettings 1e300 -1e300\nscene 1\nnote 1 60 1e300 1e300 -1e300\nchord 5 1e300 1e300 -1e300 60 C 0 4 7\n"
                    "track sampler\nsampler 1e300 -1e300\n",
                    *song));
    const TrackData& drums = song->tracks[0];
    const TrackData& synth = song->tracks[1];
    CHECK(song->tempo == kMaxTempo);
    CHECK(song->repeats[0] == kMaxRepeats && song->repeats[1] == 1 && song->repeats[2] == 3);
    CHECK(song->steps[0] == 0); // all of them
    CHECK(drums.laneLevel[0] == 1.f && drums.laneLevel[1] == 0.f && drums.laneFit[0] == 64);
    CHECK(drums.drums[0][0].diceSeed[0] == 4294967295u && drums.drums[0][0].diceSeed[1] == 0u && drums.drums[0][0].diceSeed[2] == 77u);
    CHECK(drums.drums[0][0].level[0][0] == 1.f && drums.drums[0][0].nudge[0][0] == -0.5f && drums.drums[0][0].chance[0][0] == 1.f && drums.drums[0][0].start[0][0] == 1.f);
    CHECK(drums.drums[0][0].fx[0][0].pitch == kMaxStepPitch && drums.drums[0][0].fx[0][0].ratchet == kMaxRatchet);
    CHECK(synth.preset == 0 && synth.macro[0] == 1.f && synth.macro[1] == 0.f);
    const SynthSpec* spec = specFor(TrackKind::Phazed);
    const int* values = spec->values(const_cast<TrackData&>(synth));
    CHECK(values[0] == spec->settingMax(0) && values[1] == spec->settingMin(1));
    CHECK(synth.notes[0][0].notes[0].velocity == 1.f && synth.notes[0][0].notes[0].nudge == -0.5f && synth.notes[0][0].notes[0].length == 16.f);
    CHECK(synth.notes[0][0].chords[0].velocity == 1.f && synth.notes[0][0].chords[0].inversion == -kMaxInversion && synth.notes[0][0].chords[0].length == 12.f);
    CHECK(song->tracks[2].sampler[0] == sampler::settingMax(0) && song->tracks[2].sampler[1] == sampler::settingMin(1));
}

// parseSong runs on the WiFi server's thread too (every song sent is checked), and in undo. It
// keeps a TrackData (821 KB) off the stack: with one there it took a megabyte, and a thread with
// a smaller stack than glibc's eight megabytes crashed. Here it reads a song on a 256 KB stack.
void* readOnASmallStack(void* text) {
    std::unique_ptr<Project> song(new Project);
    const bool read = parseSong(*static_cast<const std::string*>(text), *song) && song->trackCount() == 3 && song->tempo == 99.f;
    return read ? text : nullptr;
}
void testParseSongOnASmallStack() {
    const std::string text = "apotheca-song 1\ntempo 99\ntrack drums\nscene 1\nhit 1 1 0.8\ntrack phazed\nscene 1\nnote 1 60 1 0.8\ntrack sampler\n";
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    CHECK(pthread_attr_setstacksize(&attr, 256 * 1024) == 0);
    pthread_t thread;
    void* result = nullptr;
    CHECK(pthread_create(&thread, &attr, readOnASmallStack, const_cast<std::string*>(&text)) == 0 && pthread_join(thread, &result) == 0);
    CHECK(result == &text);
    pthread_attr_destroy(&attr);
}


// A busy song of twelve tracks: drums and Phazed by turns, every scene, some automation.
void fillBusy(Project& p, Session& session, int scenes, int bars) {
    for (int t = 1; t < kNumTracks; ++t) session.addTrack(t % 2 ? TrackKind::Drums : TrackKind::Phazed);
    for (int t = 0; t < kNumTracks; ++t)
        for (int sc = 0; sc < scenes; ++sc) {
            p.tracks[t].bars[sc] = bars;
            for (int b = 0; b < bars; ++b) {
                if (p.tracks[t].kind == TrackKind::Drums) {
                    DrumPattern& d = p.tracks[t].drums[sc][b];
                    for (int lane = 0; lane < kDrumLanes; ++lane)
                        for (int st = lane % 2; st < kSteps; st += 2) d.level[lane][st] = 90.f / 127.f;
                } else {
                    NotePattern& n = p.tracks[t].notes[sc][b];
                    for (int k = 0; k < 32; ++k) n.notes[k] = NoteEvent{k / 2, 48 + k, 1.f, 0.f, 0.8f};
                }
                for (int i = 0; i < kSteps; ++i) p.tracks[t].automation[sc][0][b * kSteps + i] = 0.123456f;
            }
        }
    session.applyProject();
}

// The autosave comes round every two seconds. With nothing changed it writes no track out as
// text: it used to make the whole song's text each time to find it the same (a 2.5 MB song:
// 70 ms on the desk, every two seconds, with the screen and the buttons waiting).
void testTheAutosaveWritesNothingOutWhenNothingChanged() {
    const std::string folder = tempFolder("test");
    Rig rig(folder);
    Project& p = rig.project();
    fillBusy(p, rig.session(), 4, 2);
    rig.frames(200); // saved, and every edit long settled
    const std::string path = folder + "/" + rig.session().songName() + ".song";
    std::string onDisk;
    CHECK(readTextFile(path, onDisk) && onDisk == songText(p));
    const std::uint64_t before = tracksWritten();
    rig.frames(400); // six seconds: three autosaves
    CHECK(tracksWritten() == before);
    // One track changed: that track is written out again, and the file has the change.
    p.tracks[3].drums[1][1].level[2][3] = 1.f;
    rig.session().saveNow();
    CHECK(tracksWritten() == before + 1);
    CHECK(readTextFile(path, onDisk) && onDisk == songText(p));
    // A change only in a setting of the song (no track): no track is written, the file has it.
    const std::uint64_t then = tracksWritten();
    p.tempo = 101.f;
    rig.session().saveNow();
    CHECK(tracksWritten() == then);
    CHECK(readTextFile(path, onDisk) && onDisk == songText(p) && onDisk.find("tempo 101\n") != std::string::npos);
}

// A SONG FROM THE HANDHELD BUILDS 0.485 TO 0.493 KEEPS ITS SOUND, UNDER ANOTHER PRESET'S NAME (the
// review, 2026-11-15). Those builds went out with JAX-EP and one preset, "Start" in folder START,
// as preset 1. Batch 7 made preset 1 the booklet's A1 String I and took Start off the list, so
// "preset 1" in such a song now names String I. KNOWN, HELD HERE, NOT HIDDEN: a song always wrote
// all 34 settings after its preset, and they are read after it, so the track sounds as it did (the
// start patch: one plain saw); only the name on MAIN is another's, as it is over any sound whose
// knobs were turned after its preset was picked. Mending the name needs Start back on the list (a
// third folder): the owner's call (the plan, section 8).
void testASongFromTheOnePresetBuilds() {
    const Jx3pPatch start = Jx3p::startPatch();
    std::string text = "apotheca-song 1\ntempo 120\ntrack jaxep\npreset 1\nmacros 0.5 0.5 0.5 0.25 0.5 0.5 0.5 0.5\nsettings";
    for (int id = 0; id < jx3p::kSettings; ++id) text += " " + std::to_string(id == jx3p::Velocity ? 0 : id == jx3p::Brilliance ? 81 : start.value[id]);
    text += "\nscene 1\nnote 1 60 2 0.8\n";
    std::unique_ptr<Project> p(new Project);
    CHECK(parseSong(text, *p) && p->trackCount() == 1 && p->tracks[0].kind == TrackKind::Jx3p);
    const TrackData& t = p->tracks[0];
    CHECK(start.value[jx3p::Cutoff] == 100 && start.value[jx3p::VcaLevel] == 50 && Jx3p::presetPatch(0).value[jx3p::Cutoff] != 100);
    for (int id = 0; id < jx3p::kPatchSettings; ++id) CHECK(t.jx3p.value[id] == start.value[id]); // the sound it was saved with, not String I's
    CHECK(t.jx3p.value[jx3p::Velocity] == 0 && t.jx3p.value[jx3p::Brilliance] == 81 && t.macro[3] == 0.25f && t.notes[0][0].at(60, 0) >= 0);
    CHECK(t.preset == 0 && std::string(jx3pSpec().presetName(t.preset)) == "String I"); // KNOWN: the name is A1's now
    // Written again and read again it is the same sound still.
    const std::string again = songText(*p);
    std::unique_ptr<Project> q(new Project);
    CHECK(parseSong(again, *q) && songText(*q) == again);
    for (int id = 0; id < jx3p::kSettings; ++id) CHECK(q->tracks[0].jx3p.value[id] == t.jx3p.value[id]);
}

// AN OLD SONG'S TWIN ANALOG TRACK IS READ AS A JAX-EP TRACK (jx3p-plan.md, section 5; the owner's
// call, section 8). The file is one main wrote before the change (tests/twinsong_main.inc: not to be
// remade). Its sound was another synth's and is not read: no preset, no settings, no macros, no
// automation of the macros. Everything else is: the name, the notes and chords, the scenes, GLIDE
// FROM, the effects, the sends, the mix, and the automation of effects and sends (lanes 8 and up).
// Saved again it is a `track jaxep`.
void testAnOldTwinSong() {
    static const char* const asMainWroteIt =
#include "twinsong_main.inc"
        ;
    const std::string old = asMainWroteIt;
    CHECK(old.find("\ntrack twin\n") != std::string::npos && old.find("\npreset 5\n") != std::string::npos);
    // (Presets of the player's own on the list, so that there is a fifth for the old file's "preset 5" to
    // mean if it were read: it is not.)
    {
        std::vector<UserPreset> own;
        for (int i = 0; i < 5; ++i) own.push_back(UserPreset{"OWN " + std::to_string(i), std::vector<int>(jx3p::kPatchSettings, 1), {}});
        setUserPresets(TrackKind::Jx3p, own);
    }
    std::unique_ptr<Project> p(new Project);
    CHECK(parseSong(old, *p));
    setUserPresets(TrackKind::Jx3p, {});
    CHECK(p->trackCount() == 3 && p->tracks[0].kind == TrackKind::Drums && p->tracks[1].kind == TrackKind::Jx3p && p->tracks[2].kind == TrackKind::Phazed);
    const TrackData& t = p->tracks[1];
    // Its sound: the first preset (A1 once the factory patches are in), the knobs in the middle, a new track's VELOCITY and BRILLIANCE.
    const Jx3pPatch first = Jx3p::presetPatch(0);
    CHECK(t.preset == 0);
    for (int id = 0; id < jx3p::kSettings; ++id) CHECK(t.jx3p.value[id] == first.value[id]);
    CHECK(t.jx3p.value[jx3p::Velocity] == jx3p::kNewTrackVelocity && t.jx3p.value[jx3p::Brilliance] == jx3p::kNewTrackBrilliance);
    for (float m : t.macro) CHECK(m == 0.5f);
    // Lanes 0 to 7 are empty in every scene; lanes 8 and up are whole.
    int low = 0, high = 0;
    for (int scene = 0; scene < kMaxScenes; ++scene)
        for (int lane = 0; lane < kAutoLanes; ++lane)
            for (int step = 0; step < kAutoSteps; ++step)
                if (t.automation[scene][lane][step] != kAutoNone) ++(lane < kSynthMacros ? low : high);
    CHECK(low == 0 && high == 5);
    const auto is = [](float a, float b) { return std::fabs(a - b) < 1e-6f; };
    CHECK(is(t.automation[0][8][0], 0.15f) && is(t.automation[0][8][5], 0.85f) && is(t.automation[0][17][3], 0.55f) &&
          is(t.automation[1][20][2], 0.75f) && is(t.automation[1][21][9], 0.65f));
    // The rest of the track.
    CHECK(std::string(t.name) == "PAD" && t.glideFrom == 1 && is(t.send[0], 0.25f) && is(t.send[1], 0.5f) && t.mixDb == -4 && t.mixPan == 12);
    CHECK(t.effects[0].kind == static_cast<int>(EffectKind::Filter) && is(t.effects[0].param[0], 0.4f) && t.effects[1].kind == 0 &&
          t.effects[2].kind == static_cast<int>(EffectKind::Delay) && is(t.effects[2].param[3], 0.6f));
    const NotePattern& one = t.notes[0][0];
    CHECK(one.at(60, 0) >= 0 && one.at(64, 4) >= 0 && one.at(67, 8) >= 0);
    if (one.at(64, 4) >= 0 && one.at(67, 8) >= 0) {
        const NoteEvent& b = one.notes[one.at(64, 4)];
        const NoteEvent& c = one.notes[one.at(67, 8)];
        CHECK(b.ratchet == 3 && is(b.nudge, -0.25f) && is(b.length, 1.5f) && is(b.velocity, 0.6f) && c.glide == 5 && c.throwTo == 1 && is(c.length, 3.f));
    }
    CHECK(t.bars[0] == 1 && t.bars[1] == 2 && t.notes[1][0].at(72, 12) >= 0);
    const ChordEvent& chord = t.notes[1][1].chords[0];
    CHECK(chord.velocity > 0.f && chord.step == 2 && chord.root == 57 && chord.count == 3 && chord.intervals[1] == 3 && chord.intervals[2] == 7 &&
          std::string(chord.name) == "Am" && chord.play.strum == 1 && chord.play.level == 40);
    // The tracks beside it are read as ever: Phazed's own preset, macros and their automation.
    const TrackData& z = p->tracks[2];
    CHECK(z.preset == 3 && is(z.macro[0], 0.25f) && is(z.automation[0][0][1], 0.33f) && z.patch.value[phazed::Level] == Phazed::presetPatch(3).value[phazed::Level]);
    CHECK(is(p->tracks[0].drums[0][0].level[0][0], 0.8f) && is(p->tracks[0].drums[0][0].level[2][4], 0.6f));

    // Saved again: the old file line for line, but for the track's word, its sound and the macros' lanes.
    const std::string now = songText(*p);
    CHECK(now.find("twin") == std::string::npos && now.find("\ntrack jaxep\n") != std::string::npos);
    std::string expected;
    {
        std::istringstream lines(old);
        std::string line;
        bool inTwin = false;
        while (std::getline(lines, line)) {
            std::istringstream in(line);
            std::string word;
            in >> word;
            if (word == "track") inTwin = line == "track twin";
            if (inTwin) {
                double scene = 0, lane = 0;
                if (line == "track twin") line = "track jaxep";
                else if (word == "auto" && (in >> scene >> lane) && lane < kSynthMacros) continue;
                else if (word == "preset") line = "preset 1";
                else if (word == "macros") line = "macros 0.5 0.5 0.5 0.5 0.5 0.5 0.5 0.5";
                else if (word == "settings") {
                    line = "settings";
                    for (int id = 0; id < jx3p::kSettings; ++id) line += " " + std::to_string(first.value[id]);
                }
            }
            expected += line + "\n";
        }
    }
    CHECK(now == expected);
    // ...and that reads back as itself.
    std::unique_ptr<Project> back(new Project);
    CHECK(parseSong(now, *back) && songText(*back) == now);

    // What else reads a song's text counts the old word as a track, as parseSong does: the cut a
    // step of undo is read by, a track taken out of it, a recording's rename.
    std::string head;
    std::vector<std::string> tracks;
    CHECK(cutSong(old, head, tracks) && tracks.size() == 3 && tracks[1].compare(0, 11, "track twin\n") == 0);
    std::string dropped = old;
    CHECK(dropTrackText(dropped, 1) && dropped.find("track twin") == std::string::npos && dropped.find("track phazed") != std::string::npos && dropped.find("name PAD") == std::string::npos);
    std::string same = old;
    CHECK(!renameRecordings(same, {{"kick", "boom"}}) && same == old);

    // Through the program: the file on the card opens, the track plays, and the autosave writes the new word.
    const std::string folder = tempFolder("test");
    CHECK(writeTextFile(folder + "/old one.song", old));
    Rig rig(folder);
    CHECK(rig.session().openSong("old one"));
    CHECK(rig.project().trackCount() == 3 && rig.project().tracks[1].kind == TrackKind::Jx3p && rig.project().tracks[1].preset == 0);
    rig.frames(2);
    rig.render(4800);
    Command note;
    note.type = Command::NoteOn;
    note.track = 1;
    note.a = 60;
    note.value = 1.f;
    rig.engine->send(note);
    rig.render(9600);
    CHECK(rig.engine->trackPeak(1) > 0.01f);
    rig.project().playing = true; // silent placing
    rig.app.drums().setStep(5, 5, 1.f);
    rig.project().playing = false;
    rig.session().saveNow();
    std::string onDisk;
    CHECK(readTextFile(folder + "/old one.song", onDisk) && onDisk.find("track jaxep") != std::string::npos && onDisk.find("twin") == std::string::npos && onDisk.find("name PAD") != std::string::npos);
}

// The text kept a track at a time is the song's text to the byte, whatever is changed and however.
void testTheTextKeptIsTheSongsText() {
    std::unique_ptr<Project> p(new Project);
    SongTextCache cache;
    std::uint32_t seed = 12345u;
    const auto roll = [&](int n) { seed = seed * 1664525u + 1013904223u; return static_cast<int>((seed >> 8) % static_cast<std::uint32_t>(n)); };
    const TrackKind kinds[] = {TrackKind::Drums, TrackKind::Phazed, TrackKind::Jx3p, TrackKind::Fm6, TrackKind::Sampler, TrackKind::Physic, TrackKind::Acid, TrackKind::Cloud, TrackKind::Morph,
                               TrackKind::Clairaudient, TrackKind::Legion, TrackKind::Torsion, TrackKind::Weave};
    for (int t = 1; t < 12; ++t) {
        p->tracks[t].kind = kinds[t % 13];
        if (const SynthSpec* spec = specFor(p->tracks[t].kind)) spec->loadPreset(p->tracks[t], 0);
    }
    CHECK(cache.text(*p) == songText(*p));
    int checks = 0, wrong = 0;
    for (int round = 0; round < 3000; ++round) {
        TrackData& t = p->tracks[roll(10)];
        const int scene = roll(kMaxScenes), bar = roll(kMaxBars), lane = roll(kDrumLanes), step = roll(kSteps);
        switch (roll(17)) {
        case 0: { // (a level the text does not write: under 0, not a number)
            const float odd[3] = {-0.5f, std::nanf(""), -0.f};
            t.drums[scene][bar].level[lane][step] = roll(3) ? 0.25f * static_cast<float>(1 + roll(4)) : (roll(4) ? 0.f : odd[roll(3)]);
            break;
        }
        case 1: t.drums[scene][bar].fx[lane][step].ratchet = static_cast<std::uint8_t>(roll(4)); break;
        case 2: t.notes[scene][bar].notes[roll(kMaxNotes)] = NoteEvent{step, 40 + roll(40), 1.f, 0.f, roll(2) ? 0.8f : 0.f}; break;
        case 3: { // (and steps written as -0 and as not a number, which the text writes; one under 0 that is not kAutoNone, which it does not)
            const float odd[3] = {-0.f, std::nanf(""), -0.25f};
            t.automation[scene][roll(kAutoLanes)][roll(kAutoSteps)] = roll(2) ? 0.001f * static_cast<float>(roll(1000)) : (roll(4) ? kAutoNone : odd[roll(3)]);
            break;
        }
        case 4: t.bars[scene] = 1 << roll(4); break;
        case 5: t.muted = !t.muted; break;
        case 6: t.solo = !t.solo; break; // not in the text: nothing to see, and nothing wrong
        case 7: std::snprintf(t.name, sizeof t.name, "%s", roll(2) ? "BASS" : ""); break;
        case 8: t.macro[roll(kSynthMacros)] = 0.01f * static_cast<float>(roll(100)); break;
        case 9: t.effects[roll(kTrackSlots)].kind = roll(3); break;
        case 10: t.send[roll(kBuses)] = 0.1f * static_cast<float>(roll(10)); break;
        case 11: t.laneLevel[lane] = 0.1f * static_cast<float>(roll(10)); break;
        case 12: std::snprintf(t.laneSample[lane], sizeof t.laneSample[lane], "%s", roll(2) ? "kicks/808" : ""); break;
        case 13: p->tempo = static_cast<float>(60 + roll(100)); break;
        case 14: p->repeats[scene] = 1 + roll(4); break;
        case 15: { // another instrument, or none: the tracks after it then do not count
            const int k = roll(8);
            t.kind = k < 6 ? kinds[k] : (k == 6 ? TrackKind::None : TrackKind::Drums);
            break;
        }
        default: t.glideFrom = static_cast<std::uint8_t>(roll(4)); break;
        }
        if (roll(3) == 0 || round == 2999) {
            ++checks;
            if (cache.text(*p) != songText(*p)) ++wrong;
            for (int i = 0; i < kNumTracks; ++i)
                if (cache.track(i) != (i < p->trackCount() ? trackText(p->tracks[i]) : std::string())) ++wrong;
        }
    }
    CHECK(checks > 900 && wrong == 0);
    // Asked again with nothing changed: no track written.
    const std::uint64_t before = tracksWritten();
    CHECK(cache.text(*p) == songText(*p) && tracksWritten() == before + static_cast<std::uint64_t>(p->trackCount()));
}

// A song's text cut into its own lines and its tracks', where parseSong cuts it; and not cut where
// a part would not read alone as it reads in the whole (undo then reads the step whole).
void testCuttingASong() {
    std::unique_ptr<Project> p(new Project);
    p->tracks[1].kind = TrackKind::Phazed;
    specFor(TrackKind::Phazed)->loadPreset(p->tracks[1], 0);
    p->tracks[2].kind = TrackKind::Drums;
    p->tracks[0].drums[0][0].level[0][0] = 1.f;
    p->tracks[2].automation[1][3][5] = 0.5f;
    p->masterEffects[0].kind = 1;
    const std::string text = songText(*p);
    std::string head;
    std::vector<std::string> parts;
    CHECK(cutSong(text, head, parts) && parts.size() == 3);
    std::string joined = head;
    for (std::size_t t = 0; t < parts.size(); ++t) {
        joined += parts[t];
        CHECK(parts[t] == trackText(p->tracks[t]));
    }
    CHECK(joined == text && head.compare(0, 13, "apotheca-song") == 0 && head.find("track") == std::string::npos);
    // A "track" line is a word, wherever it stands on its line, as parseSong reads it.
    CHECK(cutSong("apotheca-song 1\n  track drums\nscene 1\n\ttrack\tphazed\n", head, parts) && parts.size() == 2 && parts[1] == "\ttrack\tphazed\n");
    CHECK(cutSong("apotheca-song 1\ntempo 90\ntrack drums", head, parts) && head == "apotheca-song 1\ntempo 90\n" && parts.size() == 1 && parts[0] == "track drums");
    CHECK(cutSong("apotheca-song 1\n", head, parts) && parts.empty());
    CHECK(cutSong("apotheca-song 1\ntrack drums\ntracks 3\n", head, parts) && parts.size() == 1); // (a word that begins "track" is not one)
    // Not cut: a song's own line among a track's, a kind not known, a thirteenth track, not a song.
    for (const char* own : {"tempo 80", "length 3", "steps 5", "repeats 2", "pack x", "busfx 1 none"}) CHECK(!cutSong(std::string("apotheca-song 1\ntrack drums\n") + own + "\n", head, parts));
    CHECK(cutSong("apotheca-song 1\ntrack drums\nfx 1 filter 0.5\nname X\n", head, parts)); // (a track's own)
    CHECK(!cutSong("apotheca-song 1\ntrack drums\ntrack banjo\nscene 1\n", head, parts));
    std::string twelve = "apotheca-song 1\n";
    for (int t = 0; t < kNumTracks; ++t) twelve += "track drums\n";
    CHECK(cutSong(twelve, head, parts) && static_cast<int>(parts.size()) == kNumTracks);
    CHECK(!cutSong(twelve + "track drums\n", head, parts));
    CHECK(!cutSong("track drums\n", head, parts) && !cutSong("", head, parts));
}


// LineIn reads a line as a std::istringstream of it does (song_file.cpp reads every line with it):
// numbers, words, the rest of the line, a failure and what it leaves, clear(). Random lines of the
// characters that matter (digits, signs, points, e, white space, letters), random reads.
static void testALineReadsAsAStreamReadsIt() {
    std::uint64_t seed = 0x9E3779B97F4A7C15ull;
    const auto next = [&] { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return seed; };
    static const char kChars[] = "0123456789000.....eeE++--    \t\r\vxnaif,";
    int wrong = 0;
    for (int round = 0; round < 300000; ++round) {
        std::string line;
        const int length = static_cast<int>(next() % 24);
        for (int i = 0; i < length; ++i) line += kChars[next() % (sizeof kChars - 1)];
        if (round % 7 == 0) line = "hit 1 2 0.5 " + line; // (as the lines are)
        if (round % 11 == 0) line += "1e999 -1e999 1e-999 0x10 1.2.3 1e5e3 .5 5. +.e3 007";
        std::istringstream in(line);
        LineIn mine(line.data(), line.data() + line.size());
        for (int op = 0; op < 8; ++op) {
            const int what = static_cast<int>(next() % 10);
            bool same = true;
            double da = 0, db = 0;
            bool ina = false, mineb = false;
            std::string sa = "?", sb = "?";
            if (what < 5) {
                double a = 12345.25, b = 12345.25;
#ifdef __APPLE__
                const char* pre = mine.position();
#endif
                in >> a;
                mine >> b;
                da = a, db = b, ina = (bool)in, mineb = (bool)mine;
                same = (a == b || (a != a && b != b)) && std::signbit(a) == std::signbit(b);
                // The one way they part on purpose (audit #9, testPastDoubleEndNumbersAreHeld): past the
                // doubles' end the stream fails with the largest double, and LineIn gives the same number
                // without failing, so the line goes on. From there the stream reads nothing more.
                if (same && !in && mine && std::fabs(a) == std::numeric_limits<double>::max()) break;
#ifdef __APPLE__
                // ...where Apple's streams part from GNU's, which LineIn follows: past the end Apple
                // fails with infinity, not the largest double; underflow fails; hex doubles are
                // parsed, not stopped at; garbage after a number fails the whole read; a failed
                // read's value is unreliable (a second failure yields garbage, not zero); and a
                // failed read may still have eaten ("0x0" reads 0 and stops, Apple reads it whole).
                // Where they part, LineIn is checked against strtod instead (correctly rounded on
                // both): what it ate must denote, to the bit, what it gave, infinity held at the
                // largest as LineIn holds it. Then the line is skipped. Anything else falls
                // through: LineIn failing where Apple's stream reads, or a value strtod or the
                // stream disagrees with over the same span, is a bug either way.
                {
                    const bool agreed = same && (bool)in == (bool)mine;
                    const bool spanned = in && in.tellg() == std::streampos(mine.position() - line.data());
                    if (!agreed || !spanned) {
                        std::string token(pre, static_cast<std::size_t>(mine.position() - pre));
                        double ref = token.empty() ? 0.0 : std::strtod(token.c_str(), nullptr);
                        if (ref == std::numeric_limits<double>::infinity()) ref = std::numeric_limits<double>::max();
                        if (ref == -std::numeric_limits<double>::infinity()) ref = -std::numeric_limits<double>::max();
                        const bool valueOk = std::memcmp(&b, &ref, sizeof b) == 0 || (b != b && ref != ref);
                        if (mine && valueOk && (!in || !spanned)) break;
                        if (!mine && !in && b == 0.0) break; // both failed; LineIn fails clean
                    }
                }
#endif
            } else if (what < 8) {
                std::string a = "was", b = "was";
                in >> a;
                mine >> b;
                sa = a, sb = b, ina = (bool)in, mineb = (bool)mine;
                same = a == b;
            } else if (what == 8) {
                std::string a = "was", b = "was";
                std::getline(in >> std::ws, a);
                skipSpace(mine);
                restOfLine(mine, b);
                same = a == b;
            } else {
                in.clear();
                mine.clear();
            }
            same = same && static_cast<bool>(in) == static_cast<bool>(mine);
#ifdef __APPLE__
            // Both failed a number the same way: Apple's stream may still have eaten what GNU's
            // and LineIn's leave (".f", "+.e3"), so later ops would compare different rests.
            if (same && !in && what < 5) break;
#endif
            if (round == 17835 || round == 355 || round == 1342) std::printf("  [r%d op%d w%d] dbl a=%a/%d b=%a/%d str [%s]/[%s]\n", round, op, what, da, (int)ina, db, (int)mineb, sa.c_str(), sb.c_str());
            if (!same) {
                if (++wrong <= 8) std::printf("  \"%s\": read %d, op %d (%d) not as a stream [a=%a in=%d b=%a mine=%d]\n", line.c_str(), round, op, what, da, (int)ina, db, (int)mineb);
                break;
            }
        }
    }
    // Numbers as they are written: every one read to the same bits as the stream reads it.
    for (int round = 0; round < 300000; ++round) {
        char text[64];
        const int kind = round % 5;
        double d;
        std::uint64_t bits = next();
        std::memcpy(&d, &bits, sizeof d);
        if (kind == 0) std::snprintf(text, sizeof text, "%.6g", static_cast<double>(static_cast<float>(next() % 2000001) / 1e6f - 1.f));
        else if (kind == 1) std::snprintf(text, sizeof text, "%.*g", static_cast<int>(next() % 18) + 1, d);
        else if (kind == 2) std::snprintf(text, sizeof text, "%s%llu.%llue%d", next() % 2 ? "-" : "", static_cast<unsigned long long>(next() % 100000000), static_cast<unsigned long long>(next() % 10000000000ull), static_cast<int>(next() % 61) - 30);
        else if (kind == 3) std::snprintf(text, sizeof text, "%.17g", static_cast<double>(next() % 100000) * std::pow(10.0, static_cast<double>(next() % 45) - 22.0));
        else std::snprintf(text, sizeof text, "%llue%d", static_cast<unsigned long long>(next() % 10000000000000000000ull), static_cast<int>(next() % 9)); // (16 to 19 whole digits, mostly)
        std::istringstream in(text);
        LineIn mine(text, text + std::strlen(text));
        double a = 7, b = 7;
        in >> a;
        mine >> b;
        const bool heldPastTheEnd = !in && mine && std::fabs(b) == std::numeric_limits<double>::max() &&
                                      (a == b || (std::isinf(a) && std::signbit(a) == std::signbit(b))); // (audit #9, as above; Apple fails with infinity)
        const bool sameBits = std::memcmp(&a, &b, sizeof a) == 0;
#ifdef __APPLE__
        // Underflow fails Apple's stream (GNU's reads on); the value is still exact.
        const bool states = static_cast<bool>(in) == static_cast<bool>(mine) || (mine && !in && sameBits);
#else
        const bool states = static_cast<bool>(in) == static_cast<bool>(mine);
#endif
        if (!heldPastTheEnd && (!sameBits || !states)) {
            if (++wrong <= 10) std::printf("  \"%s\": %a, the stream %a\n", text, b, a);
        }
    }
    CHECK(wrong == 0);
}

// appendNumber writes what snprintf writes, to the byte (speed plan batch 4: the song's text, and so
// undo's compare and every pinned song file, must not move by a byte). Floats over their whole
// range in steps, the values a song holds most (0..1, steps, levels, 1e-5..1e5), random doubles,
// halves to the even digit, the edges of %g's two styles, denormals, -0, infinities, not a number.
static void testNumbersAsSnprintfWritesThem() {
    int wrong = 0;
    long long tried = 0;
    const auto same = [&](double v) {
        static const char* const formats[] = {"%.0f", "%.4g", "%.6g", "%.1g", "%.9g"};
        static const char conversions[] = {'f', 'g', 'g', 'g', 'g'};
        static const int precisions[] = {0, 4, 6, 1, 9};
        for (int f = 0; f < 5; ++f) {
            char want[400];
            std::snprintf(want, sizeof want, formats[f], v);
            std::string got = "x";
            appendNumber(got, v, conversions[f], precisions[f]);
            ++tried;
            if (got == std::string("x") + want) continue;
            // Apple's snprintf keeps trailing zeros in %g ("2.74810e+06") where the standard
            // strips them ("2.7481e+06", as here and on glibc): the value is the same. Accept
            // the stripped form too; anything else is still wrong.
            std::string stripped = want;
            const std::size_t dot = stripped.find('.');
            if (dot != std::string::npos) {
                const std::size_t e = stripped.find('e');
                std::size_t last = (e == std::string::npos ? stripped.size() : e) - 1;
                while (last > dot && stripped[last] == '0') stripped.erase(last--, 1);
                if (stripped[last] == '.') stripped.erase(last, 1);
            }
            if (got != std::string("x") + stripped) {
                if (++wrong <= 10) std::printf("  appendNumber(%a, %s): \"%s\", snprintf \"%s\"\n", v, formats[f], got.c_str() + 1, want);
            }
        }
    };
    const auto bitsToFloat = [](std::uint32_t bits) { float f; std::memcpy(&f, &bits, sizeof f); return f; };
    const auto bitsToDouble = [](std::uint64_t bits) { double d; std::memcpy(&d, &bits, sizeof d); return d; };
    for (std::uint64_t bits = 0; bits < (1ull << 32); bits += 2147) same(bitsToFloat(static_cast<std::uint32_t>(bits))); // every exponent, both signs
    std::uint64_t seed = 88172645463325252ull;
    const auto next = [&] { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return seed; };
    for (int i = 0; i < 300000; ++i) same(bitsToFloat(static_cast<std::uint32_t>(next() % 0x3f800001u))); // a float in 0..1
    for (int i = 0; i < 200000; ++i) same(bitsToDouble(next()));                                       // any double
    for (int i = 0; i < 200000; ++i) same(std::pow(10.0, -5.0 + 10.0 * static_cast<double>(next() % 1000000) / 1e6)); // 1e-5..1e5
    for (int i = -20000; i <= 20000; ++i) same(i), same(i / 1000.0), same(static_cast<float>(i / 1000.0)), same(i / 7.0), same(i + 0.5);
    for (int k = 0; k < 400; ++k) same(static_cast<double>(k) / kEditUnits), same(k / 10.0), same((static_cast<double>(static_cast<float>(k / 400.0)) + 1.0) * 0.5);
    // Halves on the exact value: to the even digit. And the carry into another digit and another style.
    for (double v : {0.5, 1.5, 2.5, 1234565.0, 1234575.0, 12345650000.0, 0.125, 0.375, 3.0517578125e-05, 999999.5, 9999995.0, 99999.95, 999.95, 9.9995, 99995.0,
                     0.0001, 0.00009999995, 0.000099999995, 1e-5, 1e5, 1e6, 999999.0, 100000.0, 123456.5, 4294967295.0, 4294967296.0, 1e15, 1e16, 9.2e18, 1e19})
        same(v), same(-v);
    for (double v : {0.0, -0.0, 1e-300, 4.9e-324, 2.2250738585072014e-308, 1.4e-45, 1.17549435e-38, 3.4028234663852886e38, 1.7976931348623157e308,
                     std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(), std::nan(""), -std::nan("")})
        same(v), same(-v);
    for (std::uint32_t m = 1; m < (1u << 23); m += 997) same(bitsToFloat(m)); // float denormals
    if (wrong) std::printf("  %d of %lld numbers written otherwise than snprintf\n", wrong, tried);
    CHECK(wrong == 0);
}

// parseSong reads in place: into a project that held another song (twelve busy tracks, the screens
// somewhere, WRITE on), a song reads as it reads into a new one. Every track it does not name is as
// new, its patterns, lanes and settings too; the song's own lines and the screens' places as new.
void testASongReadsInPlaceAsIntoANewOne() {
    std::unique_ptr<Project> busy(new Project), fresh(new Project), small(new Project);
    for (int t = 0; t < kNumTracks; ++t) {
        TrackData& track = busy->tracks[t];
        track.kind = t % 2 ? TrackKind::Phazed : TrackKind::Drums;
        for (int scene = 0; scene < kMaxScenes; ++scene) {
            track.bars[scene] = 2;
            for (int bar = 0; bar < kMaxBars; ++bar) {
                track.drums[scene][bar].level[bar][scene % kSteps] = 0.5f;
                track.drums[scene][bar].chance[1][2] = 0.3f;
                track.notes[scene][bar].notes[bar] = NoteEvent{scene % kSteps, 50 + bar, 1.f, 0.f, 0.7f};
                track.notes[scene][bar].chords[1].root = 70;
            }
            for (int lane = 0; lane < kAutoLanes; ++lane) track.automation[scene][lane][lane] = 0.25f;
        }
        std::snprintf(track.name, sizeof track.name, "OLD");
        track.muted = true;
        track.send[0] = 0.5f;
        track.laneLevel[2] = 0.1f;
    }
    busy->tempo = 99.f;
    busy->repeats[3] = 4;
    busy->steps[2] = 20;
    busy->scene = 5;
    busy->track = 7;
    busy->writing = true;
    busy->masterDb = -6;
    // The song read: two tracks, a drum and a synth, a few things in them.
    small->tracks[1].kind = TrackKind::Jx3p;
    specFor(TrackKind::Jx3p)->loadPreset(small->tracks[1], 2);
    small->tracks[0].drums[1][0].level[3][4] = 0.75f;
    small->tracks[1].notes[0][0].notes[0] = NoteEvent{2, 60, 1.f, 0.f, 0.8f};
    small->tracks[1].automation[0][9][3] = 0.5f;
    small->tempo = 133.f;
    const std::string text = songText(*small);
    CHECK(parseSong(text, *busy) && parseSong(text, *fresh));
    CHECK(songText(*busy) == songText(*fresh) && songText(*busy) == text);
    CHECK(busy->scene == 0 && busy->track == 0 && !busy->writing && busy->masterDb == 0 && busy->repeats[3] == 1 && busy->steps[2] == 0);
    std::unique_ptr<TrackData> blank(new TrackData);
    int unlike = 0;
    for (int t = 0; t < kNumTracks; ++t) {
        const TrackData& u = busy->tracks[t];
        const TrackData& v = fresh->tracks[t];
        unlike += !u.drums.sameAs(v.drums);
        unlike += !u.notes.sameAs(v.notes);
        unlike += !u.automation.sameAs(v.automation);
        unlike += std::memcmp(u.bars, v.bars, sizeof u.bars) != 0 || u.kind != v.kind || u.muted != v.muted || std::strcmp(u.name, v.name) != 0;
        unlike += std::memcmp(u.send, v.send, sizeof u.send) != 0 || std::memcmp(u.laneLevel, v.laneLevel, sizeof u.laneLevel) != 0;
        if (t >= 2) unlike += !u.drums.sameAs(blank->drums) || !u.automation.sameAs(blank->automation) || u.kind != TrackKind::None;
    }
    CHECK(unlike == 0);
}

// SongReader (undo's reading, a part at a time) reads each part as parseSong reads the whole: the
// song's own lines, each track, and what parseSong does last (a MOD aimed at nothing is OFF; an old
// song's "steps" made a length; a length of every step kept as 0). Songs written by hand for it.
void testASongReadInPartsIsAsReadWhole() {
    const char* const songs[] = {
        "apotheca-song 1\ntempo 97.5\nrepeats 2 3\nlength 40 0 13\nfx 1 drive 0.5 0.25\nbusfx 1 ping 0.1\nmaster -3 10\n"
        "track drums\nname KIT\nmod 1 1 8 0.75 4 0 0 0\nscene 1\nbars 2\nhit 1 1 0.5\nauto 1 8 3 0.5\n"
        "track phazed\npreset 3\nfx 2 filter 0.5\nmod 2 1 12 0.25\nscene 3\nbars 4\nnote 1 60 1 0.8\n"
        "track drums\nsend 1 0.5\nscene 2\nhit 2 2 1 0 1 0\n",
        "apotheca-song 1\nsteps 13 4\ntrack drums\nscene 1\nbars 2\nhit 1 1 1\ntrack jaxep\nscene 2\nbars 8\nnote 3 50 2 0.9\n",
        "apotheca-song 1\nlength 16 128 2\ntrack acid\n\r\ntrack drums\r\nscene 2\r\nbars 4\r\n",
    };
    int wrong = 0;
    for (const char* song : songs) {
        const std::string text(song);
        std::unique_ptr<Project> whole(new Project);
        CHECK(parseSong(text, *whole));
        std::vector<std::size_t> starts;
        CHECK(cutSongAt(text, starts) && !starts.empty());
        std::unique_ptr<Project> parts(new Project); // (only as somewhere to put the parts: its tracks are read into one by one)
        TrackData* slots[kNumTracks];
        for (int t = 0; t < kNumTracks; ++t) slots[t] = &parts->tracks[t];
        ProjectHead head;
        head.tempo = 1.f; // (made as new by the reader)
        SongReader reader(text, head, slots);
        reader.readHead(starts[0]);
        int bars[kMaxScenes];
        for (int& b : bars) b = 1;
        for (std::size_t t = 0; t < starts.size(); ++t) {
            reader.readTrack(static_cast<int>(t), starts[t], t + 1 < starts.size() ? starts[t + 1] : text.size());
            for (int s = 0; s < kMaxScenes; ++s) bars[s] = std::max(bars[s], parts->tracks[t].bars[s]);
        }
        reader.finish(bars);
        wrong += songHeadText(head) != songHeadText(*whole) || std::memcmp(head.steps, whole->steps, sizeof head.steps) != 0;
        for (int t = 0; t < whole->trackCount(); ++t) wrong += trackText(parts->tracks[t]) != trackText(whole->tracks[t]);
        wrong += static_cast<int>(starts.size()) != whole->trackCount();
    }
    CHECK(wrong == 0);
}

// A song past sixteen scenes (scenes-plan.md). A track's scenes are pieces made when something is
// written there: a new song holds none, a song read holds them only where its text writes something
// (a kit no notes, automation only where a lane is written). A song of sixteen scenes or fewer is
// written as it always was (sixteen numbers on `repeats` and `length`); one past it gives the numbers
// up to its last scene that is not at its usual, and reads back the same. A copy of a track is its
// fields byte for byte and its pieces piece for piece, and the pieces stand past the fields' last byte.
static void testScenesPastSixteen() {
    std::unique_ptr<Project> fresh(new Project);
    int held = 0;
    for (const TrackData& t : fresh->tracks) held += t.piecesHeld();
    CHECK(held == 0 && fresh->sceneCount() == 1);
    {
        const TrackData& t = fresh->tracks[0];
        CHECK(reinterpret_cast<const char*>(&t.drums) - reinterpret_cast<const char*>(&t) >= static_cast<std::ptrdiff_t>(sizeof(TrackFields)));
        CHECK(t.drums[40][3].empty() && t.automation[63][5][7] == kAutoNone && t.piecesHeld() == 0); // read: the blank piece, none made
    }
    // Hits in scenes 1, 3 and 40 of the kit; a note in scene 64 of a synth; a lane in scene 20.
    std::unique_ptr<Project> p(new Project);
    p->tracks[1].kind = TrackKind::Phazed;
    specFor(TrackKind::Phazed)->loadPreset(p->tracks[1], 0);
    for (int scene : {0, 2, 39}) p->tracks[0].drums[scene][0].level[1][4] = 0.8f;
    p->tracks[1].notes[63][0].notes[0] = NoteEvent{2, 60, 1.f, 0.f, 0.9f};
    p->tracks[1].automation[19][3][5] = 0.5f;
    p->repeats[40] = 3;
    p->steps[30] = 12; // (fewer than its one bar: a scene cut short)
    p->tracks[0].bars[50] = 4; // a cell longer than a bar, in a scene with nothing in it
    CHECK(p->sceneCount() == 64 && p->tracks[0].drums.held() == 3 && p->tracks[0].piecesHeld() == 3 && p->tracks[1].piecesHeld() == 2);
    const std::string text = songText(*p);
    CHECK(text.find("scene 40\n") != std::string::npos && text.find("scene 64\n") != std::string::npos && text.find("auto 20 3") != std::string::npos);
    // repeats up to the 41st (the last past the sixteenth not at 1), length up to the 31st.
    std::string repeats = "repeats", length = "length";
    for (int s = 0; s < 41; ++s) repeats += s == 40 ? " 3" : " 1";
    for (int s = 0; s < 31; ++s) length += s == 30 ? " 12" : " 0";
    CHECK(text.find(repeats + "\n") != std::string::npos && text.find(length + "\n") != std::string::npos);
    std::unique_ptr<Project> back(new Project);
    CHECK(parseSong(text, *back) && songText(*back) == text);
    CHECK(back->tracks[0].drums.held() == 3 && back->tracks[0].notes.held() == 0 && back->tracks[0].automation.held() == 0);
    CHECK(back->tracks[1].notes.held() == 1 && back->tracks[1].drums.held() == 0 && back->tracks[1].automation.held() == 1);
    CHECK(back->tracks[0].drums[39][0].level[1][4] == 0.8f && back->repeats[40] == 3 && back->steps[30] == 12 && back->tracks[0].bars[50] == 4 && back->sceneCount() == 64);
    // Sixteen scenes or fewer: sixteen numbers, as before.
    std::unique_ptr<Project> small(new Project);
    small->repeats[15] = 2;
    small->steps[3] = 9;
    const std::string smallText = songText(*small);
    CHECK(smallText.find("repeats 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 2\n") != std::string::npos);
    CHECK(smallText.find("length 0 0 0 9 0 0 0 0 0 0 0 0 0 0 0 0\n") != std::string::npos);
    // A copy: the fields byte for byte, the pieces as pieces.
    std::unique_ptr<TrackData> copy(new TrackData(back->tracks[0]));
    CHECK(copy->sameFields(back->tracks[0]) && copy->samePatternsAs(back->tracks[0]) && copy->drums.held() == 3);
    copy->drums[39][0].level[1][4] = 0.f; // its own piece, not the original's
    CHECK(back->tracks[0].drums[39][0].level[1][4] == 0.8f && !copy->samePatternsAs(back->tracks[0]));
    *copy = back->tracks[1];
    // (its three drum pieces stay, blank now: an assignment never frees a piece something may hold a bar of)
    CHECK(copy->drums.held() == 3 && copy->drums[39][0].empty() && copy->notes.held() == 1 && copy->samePatternsAs(back->tracks[1]) && copy->sameFields(back->tracks[1]));
    // A piece made by reading through a non-const track is the blank one: the same patterns.
    std::unique_ptr<TrackData> looked(new TrackData(back->tracks[1]));
    CHECK(looked->drums[5][0].empty() && looked->drums.held() == 1 && looked->samePatternsAs(back->tracks[1]));
    // A scene number past 64 is not taken.
    std::unique_ptr<Project> odd(new Project);
    CHECK(parseSong("apotheca-song 1\ntrack drums\nscene 65\nhit 1 1 0.8 0 1 0\nscene 64\nhit 2 1 0.8 0 1 0\n", *odd));
    CHECK(odd->tracks[0].drums.held() == 1 && odd->tracks[0].drums[63][0].level[1][0] == 0.8f && odd->sceneCount() == 64);
}

// A song that cannot be saved is not shut (review 2026-11-23): with the card refusing (here the
// song's file is a folder with something in it, which no rename can write over, even as root), a
// new song or another one opened changes nothing and says why; once the card takes it again, the
// change is saved and the new song made.
void testASongThatCannotBeSavedStaysOpen() {
    const std::string folder = tempFolder("test");
    Rig rig(folder);
    fillSong(rig);
    CHECK(rig.session().saveNow());
    const std::string name = rig.session().songName(), path = folder + "/" + name + ".song";
    rig.session().newSong(); // a second song on the card, to open
    fillSong(rig);
    CHECK(rig.session().saveNow());
    const std::string other = rig.session().songName();
    CHECK(rig.session().openSong(name) && rig.session().songName() == name);
    rig.project().tempo = 133.f; // a change since the last save
    CHECK(std::remove(path.c_str()) == 0 && mkdir(path.c_str(), 0755) == 0);
    const std::string inside = path + "/in the way";
    CHECK(writeTextFile(inside, "x"));
    const unsigned saidBefore = rig.session().saidCount();
    CHECK(!rig.session().newSong());
    CHECK(rig.session().songName() == name && rig.project().tempo == 133.f);
    CHECK(rig.session().saidCount() == saidBefore + 1 && std::string(rig.session().saidText()) == "NOT SAVED: CARD FULL?");
    CHECK(!rig.session().openSong(other));
    CHECK(rig.session().songName() == name && rig.project().tempo == 133.f && rig.session().saidCount() == saidBefore + 2);
    {
        // The words fit the App's box at LARGE (copybar_test's measure).
        Canvas canvas;
        if (canvas.ok) CHECK(canvas.fonts->medium.width(rig.session().saidText()) <= 248.f);
    }
    // The card takes it again: saved first, then the new song.
    CHECK(std::remove(inside.c_str()) == 0 && rmdir(path.c_str()) == 0);
    CHECK(rig.session().newSong() && rig.session().songName() != name);
    std::string kept;
    CHECK(readTextFile(path, kept) && kept.find("\ntempo 133\n") != std::string::npos);
}

// last.txt is written when the song open changes, not with every autosave (review 2026-11-23: two
// fsyncs every two seconds of editing). Written over by hand after the first save, it stays so through
// edits and saves; another song open writes it.
void testLastIsWrittenOnlyWhenTheSongChanges() {
    const std::string folder = tempFolder("test");
    Rig rig(folder);
    fillSong(rig);
    CHECK(rig.session().saveNow());
    const std::string last = folder + "/last.txt";
    std::string said;
    CHECK(readTextFile(last, said) && said == rig.session().songName() + "\n");
    CHECK(writeTextFile(last, "left alone\n"));
    for (int i = 0; i < 5; ++i) {
        rig.project().tempo = 101.f + static_cast<float>(i);
        CHECK(rig.session().saveNow());
    }
    CHECK(readTextFile(last, said) && said == "left alone\n");
    const std::string first = rig.session().songName();
    CHECK(rig.session().newSong());
    fillSong(rig);
    CHECK(rig.session().saveNow());
    CHECK(readTextFile(last, said) && said == rig.session().songName() + "\n" && rig.session().songName() != first);
    CHECK(rig.session().openSong(first) && readTextFile(last, said) && said == first + "\n");
}

int main(int, char**) {
    testScenesPastSixteen();
    testNumbersAsSnprintfWritesThem();
    testALineReadsAsAStreamReadsIt();
    testCuttingASong();
    testTheAutosaveWritesNothingOutWhenNothingChanged();
    testTheTextKeptIsTheSongsText();
    testASongReadsInPlaceAsIntoANewOne();
    testASongReadInPartsIsAsReadWhole();
    testTextRoundTrip();
    testAnOldTwinSong();
    testASongFromTheOnePresetBuilds();
    testBadFiles();
    testASongThatCannotBeSavedStaysOpen();
    testLastIsWrittenOnlyWhenTheSongChanges();
    testSavedAsYouGoAndBackAtTheNextStart();
    testAnOpenedSongSoundsLikeTheOneSaved();
    testNewSongAndTheList();
    testTheSongListOnScreen();
    testFreeNoteLengthsAreKept();
    testChordsEndToEndLoadBack();
    testCondRoundTrip();
    testRatchet8File();
    testSongSwingFile();
    testDivideFile();
    testFrozenFile();
    testHiddenBarsAreKept();
    testSavedToTheCardBeforeItIsMoved();
    testADeletedSongIsNeverWrittenOver();
    testADeletedSongLeavesFoldersAlone();
    testADeletedSongRollsBack();
    testPastDoubleEndNumbersAreHeld();
    testSettingsBeforePresetAreKept();
    testNotesBeforeBarsKeepTheirLength();
    testFractionalAddressesAreRefused();
    testSongHeaders();
    testSendWithABadBusIsRefused();
    testWindowsLineEnds();
    testHugeNumbersAreHeldToTheirLimits();
    testParseSongOnASmallStack();
    testRevs();
    testASongMadeAMomentAgoIsInTheList();
    testRenamingAndDeletingSongs();
    testNamesDoNotRepeat();
    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("save tests passed\n");
    return 0;
}
