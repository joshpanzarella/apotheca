// THE LOADING MARK (app/loading.hpp; docs/dev/screens.md, "The loading mark"): one mark wherever the player waits.
//
//   loading_test            the tests
//   loading_test --measure  every wait the app has, timed on the desk (measured.md)
//
// A song with long recordings holds the screen's thread while it is opened: the mark is drawn first, and the song
// opened on the next pass; a short one opens at once, as before. A recording read off the thread shows the mark in
// its picture's room once it has gone on kLoadingAfterMs.

#include <SDL.h>

#include <sys/stat.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "apotheca/drum_synth.hpp"
#include "apotheca/engine.hpp"
#include "apotheca/morph.hpp"
#include "app.hpp"
#include "canvas.hpp"
#include "draw_scale.hpp"
#include "kit_screen.hpp"
#include "song_screen.hpp"
#include "redraw.hpp"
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

const SDL_Keycode A = SDLK_x, B = SDLK_z, SELECT = SDLK_BACKSPACE, DOWN = SDLK_DOWN, Y = SDLK_a;

std::vector<float> tone(float seconds, float level) {
    std::vector<float> out(static_cast<std::size_t>(seconds * 48000.f));
    for (std::size_t i = 0; i < out.size(); ++i) out[i] = level * std::sin(0.5f + 6.2831853f * 220.f * static_cast<float>(i) / 48000.f);
    return out;
}

struct Rig {
    std::unique_ptr<Engine> engine{new Engine};
    Input input;
    App app{*engine};
    Uint32 clock = 1000;
    Rig(const std::string& samples, const std::string& songs) {
        if (!samples.empty()) app.session().useSampleFolder(samples);
        if (!songs.empty()) app.session().useSongFolder(songs, 7);
        frames(1);
    }
    Session& session() { return app.session(); }
    Project& project() { return app.project(); }
    void key(SDL_Keycode code, bool down) {
        SDL_Event event = {};
        event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        event.key.keysym.sym = code;
        ButtonEvent press;
        if (input.handle(event, press)) app.onButton(press, input);
    }
    void tap(SDL_Keycode code, int times = 1) {
        for (int i = 0; i < times; ++i) key(code, true), key(code, false);
    }
    void frames(int count) {
        for (int i = 0; i < count; ++i) clock += 16, app.update(input, clock);
    }
    void drain() { // the engine takes what it was sent (as the audio thread would): a song sent is thousands of commands
        std::vector<float> out(2 * 256);
        for (int i = 0; i < 64; ++i) engine->render(out.data(), 256);
    }
};

// The samples folder: eight long recordings and eight short ones, a set of two notes.
std::string makeSamples() {
    const std::string folder = tempFolder("loading");
    mkdir((folder + "/long").c_str(), 0755);
    mkdir((folder + "/short").c_str(), 0755);
    mkdir((folder + "/set").c_str(), 0755);
    const char* const names[] = {"kick", "snare", "ch", "oh", "clap", "tom", "rim", "crash"};
    const std::vector<float> longOne = tone(20.f, 0.3f), shortOne = tone(0.25f, 0.3f);
    for (const char* name : names) {
        writeWav(folder + "/long/" + name + ".wav", longOne, 48000);
        writeWav(folder + "/short/" + name + ".wav", shortOne, 48000);
    }
    writeWav(folder + "/set/Q C3.wav", tone(2.f, 0.3f), 48000);
    writeWav(folder + "/set/Q C4.wav", tone(2.f, 0.3f), 48000);
    return folder;
}

// A song of one drum track whose eight lanes play `folder`'s recordings, saved as `name`; then a new song is open.
void saveKitSong(Rig& rig, const std::string& folder, const std::string& name, const std::string& songs) {
    Session& s = rig.session();
    CHECK(s.newSong());
    const char* const lanes[] = {"kick", "snare", "ch", "oh", "clap", "tom", "rim", "crash"};
    for (int lane = 0; lane < kDrumLanes; ++lane) s.setLaneSample(0, lane, folder + "/" + lanes[lane]);
    CHECK(s.saveNow());
    const std::string was = s.songName();
    CHECK(s.newSong());
    CHECK(s.saveNow());
    // (named as asked: the song list is newest first, so the test finds it by name)
    CHECK(std::rename((songs + "/" + was + ".song").c_str(), (songs + "/" + name + ".song").c_str()) == 0);
}

int rowOf(Rig& rig, const std::string& name) {
    const std::vector<std::string> names = rig.session().songNames();
    for (std::size_t i = 0; i < names.size(); ++i)
        if (names[i] == name) return static_cast<int>(i) + 1; // (row 0 is NEW SONG)
    return -1;
}

// The list of songs open, on `name`.
void openListOn(Rig& rig, const std::string& name) {
    rig.session().view = View::Song;
    rig.frames(1);
    rig.tap(SELECT); // the list of songs
    rig.frames(1);
    const int row = rowOf(rig, name);
    CHECK(row > 0);
    rig.tap(DOWN, row);
    rig.frames(1);
}

// The box above the bar, where the mark is drawn: its bar's middle row.
const int kBoxX = (ui::kScreenW - ui::kLoadingBoxW) / 2;
const int kBoxY = ui::kScreenH - ui::kHintsH - ui::kLoadingBoxH - 12;
const int kBarRow = kBoxY + 9 + ui::kLoadingBarDy + ui::kLoadingBarH / 2;

std::string barInk(const Canvas& c, SDL_Color colour) {
    std::string marks;
    for (int x = kBoxX + 12; x < kBoxX + ui::kLoadingBoxW - 12; ++x) marks += c.is(x, kBarRow, colour) ? '#' : '.';
    return marks;
}

// ---- the mark itself ---------------------------------------------------------------------------------------------

void testTheWordsAndTheWait() {
    Loading l;
    CHECK(!l.waiting() && ui::loadingWords(l) == "LOADING");
    l.what = "SONG";
    CHECK(ui::loadingWords(l) == "LOADING SONG");
    l.since = 1000;
    CHECK(l.waiting());
    CHECK(!loadingDue(l, 1000) && !loadingDue(l, 1000 + kLoadingAfterMs - 1) && loadingDue(l, 1000 + kLoadingAfterMs));
    CHECK(!loadingDue(l, 900)); // (a clock before it began: not yet, never a wrapped huge wait)
    CHECK(!loadingDue(Loading(), 100000));
    // The piece: from the left, at the right end half way through the sweep, back at the left at its end.
    CHECK(ui::loadingPiece(0) == 0.f && ui::loadingPiece(kLoadingSweepMs / 2) == 1.f && ui::loadingPiece(kLoadingSweepMs) == 0.f);
    CHECK(std::fabs(ui::loadingPiece(kLoadingSweepMs / 4) - 0.5f) < 1e-6f && std::fabs(ui::loadingPiece(3 * kLoadingSweepMs / 4) - 0.5f) < 1e-6f);
    // Worth a mark: what the handheld, 20 times the desk at worst, would take kLoadingAfterMs or more for.
    CHECK(!Session::markWorth(0.0) && !Session::markWorth(kLoadingAfterMs / 20.0 - 0.01) && Session::markWorth(kLoadingAfterMs / 20.0));
}

// The box: the panel and its edge, the words, the bar in the line's colour; a count fills it, none runs a piece.
// In every theme's colours (a light one too), and at XL every word inside the box.
void testTheBoxDrawn() {
    for (int theme : {static_cast<int>(kThemeBrown), kDarkThemes}) { // BROWN, and the first light theme
        ui::useTheme(theme);
        for (int size : {static_cast<int>(kTextLarge), static_cast<int>(kTextXl)}) {
            Canvas c;
            CHECK(c.ok);
            if (!c.ok) return;
            c.fonts->load(c.r, loadFontFile(), size);
            c.clear();
            Loading l;
            l.what = "SONG";
            l.since = 1000;
            ui::loadingBox(c.r, *c.fonts, l, 1000);
            CHECK(c.is(kBoxX, kBoxY, ui::kLine) && c.is(kBoxX + 1, kBoxY + 1, ui::kPanel)); // the box: its edge, its inside
            const std::string lit = barInk(c, ui::kTeal), line = barInk(c, ui::kLine);
            const int piece = (ui::kLoadingBoxW - 24) / kLoadingPieceParts;
            CHECK(lit.find('#') == 0 && lit.rfind('#') == static_cast<std::size_t>(piece - 1)); // the piece at the left, at the start
            CHECK(line.find('#') == static_cast<std::size_t>(piece) && line.rfind('#') == line.size() - 1); // the rest of the bar
            // The words: inside the box above the bar, in the text's colour, nothing past the box's inside.
            int textAt = 0;
            for (int y = kBoxY + 2; y < kBarRow - ui::kLoadingBarH / 2 - 1; ++y)
                for (int x = kBoxX + 2; x < kBoxX + ui::kLoadingBoxW - 2; ++x) textAt += c.is(x, y, ui::kText);
            CHECK(textAt > 40);
            const float wordsW = c.fonts->within(&Fonts::small, "LOADING SONG", ui::kLoadingBoxW - 24.f).width("LOADING SONG");
            CHECK(wordsW <= ui::kLoadingBoxW - 24.f);
            // A count: 1 of 4 lights a quarter of the bar, and says 1/4 at the right.
            c.clear();
            l.done = 1, l.total = 4;
            ui::loadingBox(c.r, *c.fonts, l, 5000);
            const std::string quarter = barInk(c, ui::kTeal);
            CHECK(quarter.find('#') == 0 && quarter.rfind('#') == static_cast<std::size_t>((ui::kLoadingBoxW - 24) / 4 - 1));
            l.done = 9; // (more done than to do: held full)
            c.clear();
            ui::loadingBox(c.r, *c.fonts, l, 5000);
            CHECK(barInk(c, ui::kTeal).find('.') == std::string::npos);
            CHECK(c.is(kBoxX + ui::kLoadingBoxW - 6, kBarRow, ui::kPanel)); // ...and not past the bar's end
            // The bar's rows: kLoadingBarH of them, kLoadingBarDy under the words' top (9 inside the box).
            const int barX = kBoxX + ui::kLoadingBoxW - 14, barTop = kBoxY + 9 + ui::kLoadingBarDy;
            CHECK(c.is(barX, barTop - 1, ui::kPanel) && c.is(barX, barTop, ui::kTeal));
            CHECK(c.is(barX, barTop + ui::kLoadingBarH - 1, ui::kTeal) && c.is(barX, barTop + ui::kLoadingBarH, ui::kPanel));
        }
    }
    ui::useTheme(kThemeBrown);
}

// The piece runs by itself: a moment later it is elsewhere, the same size; across and back.
void testThePieceRuns() {
    Canvas a, b, c;
    CHECK(a.ok && b.ok && c.ok);
    if (!a.ok || !b.ok || !c.ok) return;
    Loading l;
    l.since = 1000;
    ui::loadingBox(a.r, *a.fonts, l, 1000 + kLoadingSweepMs / 4);
    ui::loadingBox(b.r, *b.fonts, l, 1000 + kLoadingSweepMs / 2);
    ui::loadingBox(c.r, *c.fonts, l, 1000 + kLoadingSweepMs * 3 / 4);
    const std::string at = barInk(a, ui::kTeal), end = barInk(b, ui::kTeal), back = barInk(c, ui::kTeal);
    const int piece = (ui::kLoadingBoxW - 24) / kLoadingPieceParts;
    CHECK(end.rfind('#') == end.size() - 1 && end.find('#') == end.size() - piece); // at the right end
    CHECK(at == back && at != end && at.find('#') > 0);                              // half way, both ways
    CHECK(at.rfind('#') - at.find('#') == static_cast<std::size_t>(piece - 1));
}

// ---- a song opened ----------------------------------------------------------------------------------------------

// What opening a song holds the thread for, guessed: recordings by their bytes, a multisample's other notes, the
// DRUM SYNTH voices made on this thread, a frozen track's file; nothing for the built-in drum or a missing file.
void testTheGuess() {
    const std::string samples = makeSamples(), songs = tempFolder("loading-songs");
    Rig rig(samples, songs);
    Session& s = rig.session();
    std::unique_ptr<Project> song(new Project);
    const double nothing = s.projectLoadMs(*song);
    CHECK(nothing > 0.0 && !Session::markWorth(nothing)); // a new song: never a mark
    WavSize longFile, shortFile;
    CHECK(wavSize(samples + "/long/kick.wav", longFile) && wavSize(samples + "/short/kick.wav", shortFile));
    std::snprintf(song->tracks[0].laneSample[0], kSampleNameRoom, "long/kick");
    const double one = s.projectLoadMs(*song);
    CHECK(one > nothing);
    std::snprintf(song->tracks[0].laneSample[1], kSampleNameRoom, "long/snare");
    const double two = s.projectLoadMs(*song);
    CHECK(std::fabs((two - one) - (one - nothing)) < 1e-9); // each recording its own bytes
    std::snprintf(song->tracks[0].laneSample[2], kSampleNameRoom, "short/ch");
    const double three = s.projectLoadMs(*song);
    CHECK(three > two && (three - two) * longFile.readBytes < (two - one) * shortFile.readBytes * 1.0001 + 1e-9 + (two - one) * longFile.readBytes); // (by bytes)
    CHECK(std::fabs((three - two) / (two - one) - static_cast<double>(shortFile.readBytes) / static_cast<double>(longFile.readBytes)) < 1e-9);
    std::snprintf(song->tracks[0].laneSample[3], kSampleNameRoom, "not/there");
    CHECK(s.projectLoadMs(*song) == three); // a missing file: nothing read
    // Eight long recordings: a mark.
    for (int lane = 0; lane < kDrumLanes; ++lane) std::snprintf(song->tracks[0].laneSample[lane], kSampleNameRoom, "long/kick");
    CHECK(Session::markWorth(s.projectLoadMs(*song)));
    // A DRUM SYNTH voice made here counts by its work; the recording under it is not read.
    std::unique_ptr<Project> voiced(new Project);
    drumsynth::Voice kick;
    kick.model = drumsynth::kKick;
    CHECK(kick.on() && drumsynth::work(kick, kSampleRate) <= drumsynth::kWorkInAFrame);
    voiced->tracks[0].laneSynth[0] = kick;
    std::snprintf(voiced->tracks[0].laneSample[0], kSampleNameRoom, "long/kick");
    CHECK(std::fabs(s.projectLoadMs(*voiced) - nothing - drumsynth::work(kick, kSampleRate) * 2.5e-6) < 1e-9);
    // A voice too costly for a frame is made on the helper thread: it holds nothing here.
    drumsynth::Voice longest = drumsynth::usualVoice(drumsynth::kCymbal);
    longest.dial[drumsynth::kDecay] = 100;
    CHECK(drumsynth::work(longest, kSampleRate) > drumsynth::kWorkInAFrame);
    voiced->tracks[0].laneSynth[0] = longest;
    CHECK(s.projectLoadMs(*voiced) == nothing);
    // A sampler's set: every note's file (the two of set/), not the picked one alone.
    std::unique_ptr<Project> sampled(new Project);
    sampled->tracks[1].kind = TrackKind::Sampler;
    std::snprintf(sampled->tracks[1].sample, kSampleNameRoom, "set/Q C3");
    const double set = s.projectLoadMs(*sampled);
    sampled->tracks[1].kind = TrackKind::Cloud; // (CLOUD reads the one file)
    const double single = s.projectLoadMs(*sampled);
    CHECK(single > nothing && std::fabs((set - nothing) - 2.0 * (single - nothing)) < 1e-9);
    // A frozen track's file.
    std::unique_ptr<Project> frozen(new Project);
    frozen->tracks[0].frozen = true;
    frozen->tracks[0].frozenFile = "long/kick";
    CHECK(std::fabs(s.projectLoadMs(*frozen) - one) < 1e-9);
    // songLoadMs reads the saved song; a song that will not read is 0.
    saveKitSong(rig, "long", "heavy", songs);
    CHECK(std::fabs(s.songLoadMs("heavy") - s.projectLoadMs(*song)) < 1e-9 || s.songLoadMs("heavy") > 0.0);
    CHECK(Session::markWorth(s.songLoadMs("heavy")) && s.songLoadMs("no such song") == 0.0);
}

// A song with long recordings: A draws the mark and opens nothing; the next pass after the mark is drawn opens it.
// Without a picture drawn it waits (the mark must be on the screen first). A short song opens at once, no mark.
void testALongSongDrawsTheMarkFirst() {
    const std::string samples = makeSamples(), songs = tempFolder("loading-songs");
    Rig rig(samples, songs);
    Session& s = rig.session();
    saveKitSong(rig, "long", "heavy", songs);
    saveKitSong(rig, "short", "light", songs);
    CHECK(Session::markWorth(s.songLoadMs("heavy")) && !Session::markWorth(s.songLoadMs("light")));
    // The short one: at once.
    openListOn(rig, "light");
    rig.tap(A);
    CHECK(s.songName() == "light" && !s.markedLoad().waiting() && !rig.app.song().listingSongs());
    CHECK((s.stirring() & kStirLoading) == 0);
    // The long one: the mark, and nothing opened yet.
    openListOn(rig, "heavy");
    rig.tap(A);
    CHECK(s.songName() == "light" && s.markedLoad().waiting() && rig.app.song().listingSongs());
    CHECK(std::string(s.markedLoad().what) == "SONG");
    CHECK(s.stirring() & kStirLoading);
    rig.frames(3); // not drawn: it waits
    CHECK(s.songName() == "light" && s.markedLoad().waiting());
    Canvas c;
    CHECK(c.ok);
    if (!c.ok) return;
    rig.app.draw(c.r, *c.fonts);
    CHECK(barInk(c, ui::kTeal).find('#') != std::string::npos); // the mark, in the box above the bar
    CHECK(s.songName() == "light");                             // (drawing opens nothing)
    rig.frames(1);                                              // the next pass: opened
    CHECK(s.songName() == "heavy" && !s.markedLoad().waiting() && !rig.app.song().listingSongs());
    CHECK(std::string(rig.project().tracks[0].laneSample[0]) == "long/kick" && !s.laneSound(0, 0).missing);
    CHECK((s.stirring() & kStirLoading) == 0);
    Canvas after;
    CHECK(after.ok);
    if (!after.ok) return;
    rig.app.draw(after.r, *after.fonts);
    CHECK(barInk(after, ui::kTeal) != barInk(c, ui::kTeal)); // the mark gone
}

// A track deleted, copied or given another instrument sends the whole song again (every recording read again): in a
// song of long recordings the mark first, done on the next pass. (In a short song at once: app_test's own.)
void testATrackChangedInALongSongDrawsTheMark() {
    const std::string samples = makeSamples(), songs = tempFolder("loading-songs");
    Rig rig(samples, songs);
    Session& s = rig.session();
    saveKitSong(rig, "long", "heavy", songs);
    CHECK(s.openSong("heavy"));
    CHECK(s.addTrack(TrackKind::Phazed) && s.addTrack(TrackKind::Phazed));
    s.view = View::Song;
    rig.frames(2);
    SongScreen& song = rig.app.song();
    Canvas c;
    CHECK(c.ok);
    if (!c.ok) return;
    // Copy track 2 (hold L1 on its head + R1).
    song.moveCursorTo(0, 1);
    rig.tap(SDLK_UP); // onto the heads
    rig.frames(1);
    rig.key(SDLK_q, true);
    rig.tap(SDLK_w);
    rig.key(SDLK_q, false);
    CHECK(s.markedLoad().waiting() && rig.project().trackCount() == 3);
    rig.app.draw(c.r, *c.fonts);
    rig.frames(1);
    CHECK(!s.markedLoad().waiting() && rig.project().trackCount() == 4);
    // Delete it again (hold B on its head).
    rig.key(B, true);
    rig.frames(160); // the hold (two seconds: a track) and more
    CHECK(s.markedLoad().waiting() && rig.project().trackCount() == 4);
    rig.app.draw(c.r, *c.fonts);
    rig.frames(1);
    rig.key(B, false);
    rig.frames(1);
    CHECK(!s.markedLoad().waiting() && rig.project().trackCount() == 3);
    CHECK(std::string(rig.project().tracks[0].laneSample[0]) == "long/kick" && !s.laneSound(0, 0).missing);
}

// One at a time: a second load asked while one waits runs the first at once; a pretended one (a still) never runs.
void testOneAtATime() {
    const std::string songs = tempFolder("loading-songs");
    Rig rig("", songs);
    Session& s = rig.session();
    int first = 0, second = 0;
    s.loadWithMark("SONG", 100.0, [&] { ++first; });
    CHECK(s.markedLoad().waiting() && first == 0);
    CHECK(!s.runMarkedLoad() && first == 0); // not drawn yet
    s.loadWithMark("KIT", 100.0, [&] { ++second; });
    CHECK(first == 1 && second == 0 && std::string(s.markedLoad().what) == "KIT");
    s.markDrawn();
    CHECK(s.runMarkedLoad() && second == 1 && !s.markedLoad().waiting());
    CHECK(!s.runMarkedLoad() && second == 1);
    s.loadWithMark("SONG", 0.0, [&] { ++first; }); // short: at once, no mark
    CHECK(first == 2 && !s.markedLoad().waiting());
    Loading shown;
    shown.what = "SONG";
    shown.since = 5;
    s.pretendMarkedLoad(shown);
    s.markDrawn();
    CHECK(!s.runMarkedLoad() && s.markedLoad().waiting());
}

// A rev of a song with long recordings is opened the same way.
void testARevDrawsTheMarkFirst() {
    const std::string samples = makeSamples(), songs = tempFolder("loading-songs");
    Rig rig(samples, songs);
    Session& s = rig.session();
    saveKitSong(rig, "long", "heavy", songs);
    CHECK(s.openSong("heavy"));
    const int rev = s.saveRev();
    CHECK(rev == 1 && Session::markWorth(s.revLoadMs(rev)));
    for (int lane = 0; lane < kDrumLanes; ++lane) s.setLaneSample(0, lane, "short/kick");
    CHECK(s.saveNow());
    s.view = View::Song;
    rig.frames(1);
    rig.tap(SELECT); // the list, on the song open
    rig.frames(1);
    rig.tap(DOWN, rowOf(rig, "heavy"));
    rig.tap(A); // the song open: its revs
    CHECK(rig.app.song().listingRevs());
    rig.tap(DOWN, 2); // past KEEP and NEW NAME: rev 1 (the list's kRevsFirst)
    rig.tap(A);
    CHECK(s.markedLoad().waiting() && std::string(rig.project().tracks[0].laneSample[0]) == "short/kick");
    Canvas c;
    CHECK(c.ok);
    if (!c.ok) return;
    rig.app.draw(c.r, *c.fonts);
    rig.frames(1);
    CHECK(!s.markedLoad().waiting() && std::string(rig.project().tracks[0].laneSample[0]) == "long/kick" && !rig.app.song().listingSongs());
}

// A folder of long recordings stepped onto as a kit (hold A on the KIT stop + UP): the mark first, put on the next
// pass. A short one at once. B with A held while one waits calls it off: the kit as it was when A went down.
void testALongFolderKitDrawsTheMarkFirst() {
    const std::string samples = makeSamples();
    Rig rig(samples, "");
    Session& s = rig.session();
    s.view = View::Device;
    rig.frames(2);
    KitScreen& kit = rig.app.kit();
    TrackData& track = rig.project().tracks[0];
    const std::vector<std::string> folders = s.kitFolders();
    const int kits = static_cast<int>(s.kits().size());
    CHECK(folders.size() == 3 && folders[0] == "long" && folders[1] == "set" && folders[2] == "short");
    std::unique_ptr<TrackData> data(new TrackData);
    CHECK(s.folderKitData("long", *data) && Session::markWorth(s.kitLoadMs(0, *data)));
    CHECK(s.folderKitData("short", *data) && !Session::markWorth(s.kitLoadMs(0, *data)));
    CHECK(s.kitData(1, *data) && !Session::markWorth(s.kitLoadMs(0, *data))); // a built-in kit: its voices, never long
    CHECK(!s.folderKitData("none", *data) && !s.kitData(kits, *data));
    // A kit put on reads only the lanes whose sound changes: LONG again over LONG reads nothing.
    CHECK(s.folderKitData("long", *data));
    CHECK(s.putKit(0, *data));
    s.finishStretching();
    rig.frames(2);
    CHECK(s.kitLoadMs(0, *data) == 0.0);
    kit.goToKit();
    s.loadKit(0, kits - 1);
    rig.frames(2);
    rig.key(A, true);
    rig.frames(1);
    rig.tap(SDLK_UP); // the first folder: LONG, eight 20 s recordings
    CHECK(s.markedLoad().waiting() && std::string(s.markedLoad().what) == "KIT" && s.kitOf(0) == kits - 1);
    Canvas c;
    CHECK(c.ok);
    if (!c.ok) return;
    rig.app.draw(c.r, *c.fonts);
    CHECK(barInk(c, ui::kTeal).find('#') != std::string::npos);
    rig.frames(1);
    CHECK(!s.markedLoad().waiting() && s.folderKitOf(0) == "long" && std::string(track.laneSample[0]) == "long/kick");
    // Two steps before a picture: the first is put on before the second is worked out, so it steps on from it.
    rig.tap(SDLK_DOWN); // back to the last kit: short, at once
    CHECK(s.kitOf(0) == kits - 1 && !s.markedLoad().waiting());
    rig.tap(SDLK_UP);   // LONG again: waiting
    rig.tap(SDLK_UP);   // SET: LONG put on first, then SET (two short notes: at once)
    CHECK(!s.markedLoad().waiting() && s.folderKitOf(0) == "set");
    rig.tap(SDLK_DOWN); // LONG: waiting...
    CHECK(s.markedLoad().waiting());
    rig.tap(B);         // ...called off: the kit as it was when A went down
    CHECK(!s.markedLoad().waiting() && s.kitOf(0) == kits - 1);
    rig.app.draw(c.r, *c.fonts);
    rig.frames(2);
    CHECK(s.kitOf(0) == kits - 1); // (and never put on after)
    rig.key(A, false);
    rig.frames(1);
}

// A recording read off the thread stirs LOADING (not FITTING): its mark comes by itself, its piece runs, it lands.
void testAReadStirsLoading() {
    const std::string samples = makeSamples();
    Rig rig(samples, "");
    Session& s = rig.session();
    CHECK(s.addTrack(TrackKind::Sampler));
    s.finishStretching();
    CHECK((s.stirring() & (kStirLoading | kStirFitting)) == 0);
    s.holdLoads(true);
    s.setTrackSample(1, "set/Q C3");
    CHECK(s.trackLoading(1));
    CHECK((s.stirring() & kStirLoading) && !(s.stirring() & kStirFitting));
    const Loading l = s.trackLoad(1);
    CHECK(l.waiting() && l.since == rig.clock && l.total == 2 && std::string(l.what).empty());
    CHECK(!s.trackLoad(0).waiting()); // (another track: none)
    rig.frames(5);
    CHECK(s.trackLoading(1)); // held back
    s.holdLoads(false);
    for (int i = 0; i < 500 && s.trackLoading(1); ++i) rig.frames(1), SDL_Delay(1);
    CHECK(!s.trackLoading(1) && !s.trackLoad(1).waiting() && (s.stirring() & kStirLoading) == 0);
    CHECK(s.trackSound(1).zones == 2);
}

// ---- measured on the desk (measured.md) ---------------------------------------------------------------------------

double msSince(std::chrono::steady_clock::time_point from) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
}

void measure() {
    {
        // MORPH's sixteen tables, made the first time (this process has not made them yet).
        const auto t = std::chrono::steady_clock::now();
        Morph::makeTables();
        std::printf("MORPH's built-in tables made: %.1f ms\n", msSince(t));
    }
    const std::string samples = tempFolder("loading-measure");
    for (const char* folder : {"/long", "/longst", "/short", "/multi"}) mkdir((samples + folder).c_str(), 0755);
    const char* const names[] = {"kick", "snare", "ch", "oh", "clap", "tom", "rim", "crash"};
    const std::vector<float> longOne = tone(20.f, 0.3f), shortOne = tone(0.25f, 0.3f);
    for (const char* name : names) {
        writeWav(samples + "/long/" + name + ".wav", longOne, 48000);
        writeWav(samples + "/longst/" + name + ".wav", Clip(longOne, longOne), 48000);
        writeWav(samples + "/short/" + name + ".wav", shortOne, 48000);
    }
    const char* const notes[] = {"C2", "D2", "E2", "F2", "G2", "A2", "B2", "C3", "D3", "E3", "F3", "G3"};
    const std::vector<float> note = tone(5.f, 0.3f);
    for (const char* n : notes) writeWav(samples + "/multi/Pad " + n + ".wav", Clip(note, note), 48000);
    const std::string songs = tempFolder("loading-measure-songs");
    Rig rig(samples, songs);
    Session& s = rig.session();
    // The songs: an empty one; twelve drum tracks on the built-in kits (DRUM SYNTH voices); one drum track of eight
    // 20 s recordings, mono and stereo; eight short ones; a sampler on a 12-note stereo multisample.
    const auto save = [&](const std::string& name, const std::function<void()>& fill) {
        CHECK(s.newSong());
        fill();
        s.finishStretching();
        rig.drain();
        CHECK(s.saveNow());
        const std::string was = s.songName();
        CHECK(s.newSong());
        CHECK(std::rename((songs + "/" + was + ".song").c_str(), (songs + "/" + name + ".song").c_str()) == 0);
    };
    save("empty", [&] { s.setTempo(121.f); });
    save("kits", [&] {
        for (int t = 1; t < kNumTracks; ++t) s.addTrack(TrackKind::Drums);
        for (int t = 0; t < kNumTracks; ++t) s.loadKit(t, t % static_cast<int>(s.kits().size()));
    });
    const auto lanes = [&](const char* folder) {
        for (int lane = 0; lane < kDrumLanes; ++lane) s.setLaneSample(0, lane, std::string(folder) + "/" + names[lane]);
    };
    save("long", [&] { lanes("long"); });
    save("longst", [&] { lanes("longst"); });
    save("short", [&] { lanes("short"); });
    save("multi", [&] {
        s.addTrack(TrackKind::Sampler);
        s.setTrackSample(1, "multi/Pad C3");
        s.finishStretching();
    });
    std::printf("\nA song opened (Session::openSong: holds the screen's thread), the best of 5; the guess (songLoadMs) and its own cost:\n");
    for (const char* name : {"empty", "kits", "short", "long", "longst", "multi"}) {
        double best = 1e9, guessCost = 1e9, guess = 0.0;
        for (int round = 0; round < 5; ++round) {
            CHECK(s.newSong());
            s.finishStretching();
            rig.drain();
            auto t = std::chrono::steady_clock::now();
            guess = s.songLoadMs(name);
            guessCost = std::min(guessCost, msSince(t));
            t = std::chrono::steady_clock::now();
            CHECK(s.openSong(name));
            best = std::min(best, msSince(t));
            s.finishStretching();
            rig.drain();
        }
        std::printf("  %-7s %7.2f ms   guess %7.2f ms (%s)   the guess itself %.2f ms\n", name, best, guess, Session::markWorth(guess) ? "MARK" : "no mark", guessCost);
    }
    // A track deleted from a song of long recordings (sendSong: every recording read again), the best of 5.
    {
        double best = 1e9;
        for (int round = 0; round < 5; ++round) {
            CHECK(s.openSong("long"));
            s.finishStretching();
            rig.drain();
            CHECK(s.addTrack(TrackKind::Phazed));
            rig.drain();
            const auto t = std::chrono::steady_clock::now();
            CHECK(s.removeTrack(1));
            best = std::min(best, msSince(t));
            s.finishStretching();
            rig.drain();
        }
        std::printf("\nA track deleted from the song of eight 20 s recordings (every recording read again): %.1f ms\n", best);
    }
    // A folder put on as a kit (putKit: the screen's thread), eight 20 s and eight short.
    {
        CHECK(s.newSong());
        double best[2] = {1e9, 1e9};
        for (int round = 0; round < 6; ++round) {
            const auto t = std::chrono::steady_clock::now();
            CHECK(s.loadFolderKit(0, round % 2 ? "long" : "short"));
            best[round % 2] = std::min(best[round % 2], msSince(t));
            rig.drain();
        }
        std::printf("\nA folder as a kit (putKit): 8 x 20 s %.1f ms, 8 x 0.25 s %.1f ms\n", best[1], best[0]);
    }
    // The sampler's read, off the thread: from the pick until it lands (the multisample, and one 20 s file).
    {
        CHECK(s.newSong());
        rig.drain();
        CHECK(s.addTrack(TrackKind::Sampler));
        double best[2] = {1e9, 1e9};
        for (int round = 0; round < 6; ++round) {
            s.setTrackSample(1, "short/kick");
            s.finishStretching();
            rig.drain();
            const auto t = std::chrono::steady_clock::now();
            s.setTrackSample(1, round % 2 ? "multi/Pad C3" : "long/kick");
            while (s.trackLoading(1)) rig.frames(1), rig.drain(), SDL_Delay(1);
            best[round % 2] = std::min(best[round % 2], msSince(t));
        }
        std::printf("The sampler's read, off the thread (to the pass it lands on, a pass about 1 ms): a 12-note stereo set of 5 s %.1f ms, one 20 s file %.1f ms\n", best[1], best[0]);
    }
    // A new drum track's built-in kit, and a kit preset (DRUM SYNTH voices made on the thread).
    {
        CHECK(s.newSong());
        rig.drain();
        double best = 1e9, add = 1e9;
        for (int round = 0; round < 5; ++round) {
            auto t = std::chrono::steady_clock::now();
            CHECK(s.loadKit(0, round + 1));
            best = std::min(best, msSince(t));
            t = std::chrono::steady_clock::now();
            CHECK(s.addTrack(TrackKind::Drums));
            add = std::min(add, msSince(t));
            s.removeTrack(1);
            s.finishStretching();
            rig.drain();
        }
        std::printf("A kit preset put on %.2f ms; a drum track added %.2f ms (the best of 5)\n", best, add);
    }
}

// THE MARK MOVES: while a marked song opens, the painter is called now and then (not more often than kMarkPaintMs),
// with the box still up and its count rising toward the whole; a load that is not marked paints nothing.
void testTheMarkMoves() {
    const std::string samples = makeSamples(), songs = tempFolder("loading-moves");
    Rig rig(samples, songs);
    Session& s = rig.session();
    saveKitSong(rig, "long", "heavy", songs);
    saveKitSong(rig, "short", "light", songs);
    Uint32 clock = 1000;
    int clockCalls = 0;
    struct Paint { Uint32 at; int done, total; bool waiting; };
    std::vector<Paint> paints;
    s.paintMarkWith([&](Uint32 at) { paints.push_back({at, s.markedLoad().done, s.markedLoad().total, s.markedLoad().waiting()}); },
                    [&] { ++clockCalls; return clock += Session::kMarkPaintMs; });
    openListOn(rig, "light");
    rig.tap(A);
    CHECK(s.songName() == "light" && paints.empty()); // not marked: nothing painted
    openListOn(rig, "heavy");
    rig.tap(A);
    Canvas c;
    CHECK(c.ok);
    if (!c.ok) return;
    rig.app.draw(c.r, *c.fonts);
    rig.frames(1);
    CHECK(s.songName() == "heavy" && !s.markedLoad().waiting());
    CHECK(paints.size() >= 3);
    int last = 0;
    for (const Paint& p : paints) {
        CHECK(p.waiting && p.total >= 2 && p.done >= 1 && p.done <= p.total && p.done >= last);
        last = p.done;
    }
    CHECK(!paints.empty() && paints.back().done > paints.front().done);
    // The rate: with a clock that moves less than kMarkPaintMs between steps, fewer paints.
    const size_t fast = paints.size();
    paints.clear();
    s.paintMarkWith([&](Uint32 at) { paints.push_back({at, 0, 0, true}); }, [&] { return clock += 1; });
    openListOn(rig, "light");
    rig.tap(A);
    openListOn(rig, "heavy");
    rig.tap(A);
    rig.app.draw(c.r, *c.fonts);
    rig.frames(1);
    CHECK(s.songName() == "heavy" && paints.size() < fast);
    s.paintMarkWith(nullptr, nullptr);
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--measure") == 0) {
        measure();
        return failures ? 1 : 0;
    }
    testTheWordsAndTheWait();
    testTheBoxDrawn();
    testThePieceRuns();
    testTheGuess();
    testALongSongDrawsTheMarkFirst();
    testTheMarkMoves();
    testATrackChangedInALongSongDrawsTheMark();
    testOneAtATime();
    testARevDrawsTheMarkFirst();
    testALongFolderKitDrawsTheMarkFirst();
    testAReadStirsLoading();
    std::printf(failures ? "loading_test: %d FAILED\n" : "loading_test: all passed\n", failures);
    return failures ? 1 : 0;
}
