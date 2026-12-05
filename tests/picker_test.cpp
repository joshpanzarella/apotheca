// The list of recordings changing the card itself (picker plan, batch 2): + NEW FOLDER, carrying a
// recording to another folder with hold R1 (the open song, the saved songs and the revs follow),
// and hold B on an empty folder. With real files, in a folder of its own under /tmp.
// (The columns, the pace and hold B on a recording: sample_test.)

#include <SDL.h>

#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <thread>
#include <cmath>
#include <functional>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "app.hpp"
#include "canvas.hpp"
#include "samples.hpp"
#include "song_file.hpp"
#include "transfer.hpp"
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

const SDL_Keycode A = SDLK_x, B = SDLK_z, X = SDLK_s, Y = SDLK_a, START = SDLK_RETURN, R1 = SDLK_w, L1 = SDLK_q;
const SDL_Keycode UP = SDLK_UP, DOWN = SDLK_DOWN, LEFT = SDLK_LEFT, RIGHT = SDLK_RIGHT;
const SDL_Keycode STICK_DOWN = SDLK_k, STICK_RIGHT = SDLK_l;
typedef SamplePicker::Kind Kind;
typedef Session::FileJob Job;

bool exists(const std::string& path) {
    struct stat info;
    return lstat(path.c_str(), &info) == 0;
}
std::string contents(const std::string& path) {
    std::string text;
    readTextFile(path, text);
    return text;
}

// A card: `root`/samples and `root`/songs.
struct Card {
    std::string root = tempFolder("picker"), samples = root + "/samples", songs = root + "/songs";
    Card() {
        mkdir(samples.c_str(), 0755);
        mkdir(songs.c_str(), 0755);
    }
    void folder(const std::string& name) const { mkdir((samples + "/" + name).c_str(), 0755); }
    // A recording `frames` long: they are told apart by how long they sound.
    void wav(const std::string& name, int frames, const char* ending = ".wav") const {
        std::vector<float> made(static_cast<std::size_t>(frames));
        for (std::size_t n = 0; n < made.size(); ++n) made[n] = 0.5f * std::sin(0.05f * static_cast<float>(n));
        CHECK(writeWav(samples + "/" + name + ending, made, 48000));
    }
    bool has(const std::string& file) const { return exists(samples + "/" + file); }
    // Two names for the one file (a card that does not tell capitals apart): the same device and inode.
    bool sameFile(const std::string& a, const std::string& b) const {
        struct stat x, y;
        return stat((samples + "/" + a).c_str(), &x) == 0 && stat((samples + "/" + b).c_str(), &y) == 0 && x.st_dev == y.st_dev && x.st_ino == y.st_ino;
    }
};

struct Rig {
    std::unique_ptr<Engine> engine{new Engine};
    Input input;
    App app{*engine};
    Uint32 clock = 1000;

    explicit Rig(const Card& card) {
        app.session().useSampleFolder(card.samples);
        app.session().useSongFolder(card.songs, 3);
        app.session().view = View::Device;
        app.kit().goTo(5, KitScreen::kSound);
        frames(1);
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
    // How many frames of sound come out of the next `n`.
    int sounding(int n) {
        std::vector<float> out(2 * static_cast<std::size_t>(n));
        engine->render(out.data(), n);
        int first = -1, last = -1;
        for (std::size_t i = 0; i < out.size(); i += 2) {
            if (out[i] == 0.f) continue;
            if (first < 0) first = static_cast<int>(i / 2);
            last = static_cast<int>(i / 2);
        }
        return first < 0 ? 0 : last - first + 1;
    }
    // Frames until the saved songs have followed a move (a few files a frame); how many it took.
    int settle() {
        int n = 0;
        for (; app.session().following() && n < 1000; ++n) frames(1);
        return n;
    }
    // Frames until a carry being copied (a card that will not rename) has ended, the copy's own time between.
    void copied() {
        for (int n = 0; n < 2000 && app.session().carryCopying(); ++n) {
            usleep(1000);
            frames(1);
        }
    }
    SamplePicker& list() { return app.kit().picker(); }
    Session& session() { return app.session(); }
    std::string lane(int n = 5) { return app.project().tracks[0].laneSample[n]; }
    bool on(Kind kind, const char* name, int count = 0) {
        const SamplePicker::Row* row = list().under();
        return row && row->kind == kind && row->name == name && row->count == count;
    }
    // Type on the keys: from the first key (where they open), by the D-pad, A on each.
    void type(const char* word, int* at) {
        for (const char* c = word; *c; ++c) {
            const int to = static_cast<int>(std::strchr(SamplePicker::kKeys, *c) - SamplePicker::kKeys);
            for (; *at / 10 != to / 10; *at = (*at + 10) % 40) tap(DOWN);
            for (; *at % 10 != to % 10; *at = *at / 10 * 10 + (*at % 10 + 1) % 10) tap(RIGHT);
            tap(A);
        }
    }
    void type(const char* word) {
        int at = 0;
        type(word, &at);
    }
    // The cursor onto the row of this kind and name, in the column showing.
    bool goTo(Kind kind, const std::string& name) {
        tap(L1, 20);
        for (int i = 0; i < list().count(); ++i, tap(DOWN))
            if (list().under() && list().under()->kind == kind && list().under()->name == name) return true;
        return false;
    }
    // Drawn, the hints bar holds every hint.
    bool hintsFit(Canvas& canvas) {
        app.draw(canvas.r, *canvas.fonts);
        if (ui::gHintsOver != 0.f) std::printf("    the hints are %.0f pixels over\n", static_cast<double>(ui::gHintsOver));
        return ui::gHintsOver == 0.f;
    }
};

// + NEW FOLDER: the last row of SAMPLES and of a first-level folder. A: the keys; Y or START keeps.
void testMakingAFolder() {
    Card card;
    card.wav("one", 2000);
    card.wav("two", 3000);
    Rig rig(card);
    SamplePicker& list = rig.list();
    rig.tap(A);
    // No folders yet: the recordings themselves, and + NEW FOLDER after them.
    CHECK(list.isOpen() && list.flat() && list.count() == 4 && list.rows()[3].kind == Kind::NewFolder);
    rig.tap(DOWN);
    CHECK(rig.lane() == "one");
    rig.sounding(96000);
    rig.tap(DOWN, 2);
    // On it nothing goes on the lane and nothing is heard, X or no X.
    rig.tap(X);
    CHECK(rig.on(Kind::NewFolder, "") && rig.lane() == "two");
    rig.tap(UP);
    rig.sounding(96000);
    rig.tap(DOWN);
    CHECK(rig.on(Kind::NewFolder, "") && rig.sounding(20000) == 0 && !list.typing());
    // A: the keys. Every button is theirs: nothing typed, B leaves, and the list is still open (its let-go is no tap).
    rig.tap(A);
    CHECK(list.typing() && list.typed().empty() && list.isOpen());
    rig.tap(B);
    CHECK(!list.typing() && list.isOpen() && rig.on(Kind::NewFolder, ""));
    // Y with nothing typed deletes nothing and stays; START with nothing typed makes nothing.
    rig.tap(A);
    rig.tap(Y);
    CHECK(list.typing() && list.typed().empty());
    rig.tap(START);
    CHECK(!list.typing() && list.isOpen() && rig.session().sampleFolders().empty() && !rig.app.project().playing);
    // Typed: no space first, no two together, Y deletes the last (owner, 2026-11-15; it was B), twelve at most.
    rig.tap(A);
    {
        int at = 0;
        rig.type(" K  ", &at);
        CHECK(list.typed() == "K ");
        rig.tap(Y, 2);
        CHECK(list.typed().empty() && list.typing());
        rig.type("ABCDEFGHIJKLMNOP", &at);
        CHECK(list.typed() == "ABCDEFGHIJKL" && SamplePicker::kFolderNameLength == 12);
        // Y held deletes on at a list's pace, as wherever a name is typed (gesture audit G48): one at
        // once, the rest in one hold.
        rig.key(Y, true);
        CHECK(list.typed() == "ABCDEFGHIJK");
        rig.frames(90);
        rig.key(Y, false);
        CHECK(list.typed().empty() && list.typing());
        // The keys go round at their edges; the stick moves over them, and a held direction runs.
        rig.tap(B); // (leave, and come back: the first key again)
        rig.tap(A);
        rig.tap(LEFT);
        rig.tap(UP);
        rig.tap(A);
        CHECK(list.typed().empty()); // the last key is a space: not first
        rig.tap(LEFT);
        rig.tap(A);
        CHECK(list.typed() == "_");
        rig.tap(Y);
        rig.tap(DOWN);
        rig.tap(RIGHT, 2);
        rig.key(STICK_RIGHT, true);
        rig.frames(1);
        rig.key(STICK_RIGHT, false);
        rig.frames(1);
        rig.tap(A);
        CHECK(list.typed() == "B");
        rig.key(DOWN, true);
        rig.frames(34); // 544 ms: one at once, then three more at the list's pace: round the four rows
        rig.key(DOWN, false);
        rig.tap(A);
        CHECK(list.typed() == "BB");
        rig.tap(Y, 2);
        rig.tap(B);
        CHECK(!list.typing() && rig.session().sampleFolders().empty());
    }
    // KICKS, and a space after it that is not kept. B leaves keeping it: the folder is made (owner, 2026-11-15).
    rig.tap(A);
    rig.type("KICKS ");
    CHECK(list.typed() == "KICKS ");
    rig.tap(B);
    CHECK(!list.typing() && list.isOpen() && !rig.app.project().playing);
    // Made, in small letters; the list has folders now (the loose ones are UNSORTED), and the cursor is on the new one.
    struct stat info;
    CHECK(lstat((card.samples + "/kicks").c_str(), &info) == 0 && S_ISDIR(info.st_mode) && !card.has("KICKS "));
    CHECK(rig.session().sampleFolders() == std::vector<std::string>({"kicks"}));
    CHECK(!list.flat() && list.depth() == 0 && list.count() == 4 && list.cursor() == 2 && rig.on(Kind::Folder, "kicks") && list.said() == "MADE KICKS");
    CHECK(list.rows()[1].kind == Kind::Folder && list.rows()[1].name.empty() && list.rows()[1].count == 2 && list.rows()[3].kind == Kind::NewFolder);
    CHECK(rig.lane() == "two"); // the lane keeps what it had
    rig.frames(SamplePicker::kSaidMs / 16 + 2);
    CHECK(list.said().empty());
    // The same name again, capitals or not: refused, said, and the keys stay for another.
    rig.tap(DOWN);
    rig.tap(A);
    rig.type("KICKS");
    rig.tap(START); // START makes it too, and does not start the song: here it is refused
    CHECK(list.typing() && list.said() == "THERE IS ONE OF THAT NAME" && rig.session().sampleFolders().size() == 1 && !rig.app.project().playing);
    rig.tap(B); // B the same
    CHECK(list.typing() && list.typed() == "KICKS" && rig.session().sampleFolders().size() == 1);
    rig.tap(Y, 5);
    rig.tap(B);
    CHECK(!list.typing());
    // UNSORTED holds no folders: no + NEW FOLDER in it.
    CHECK(rig.goTo(Kind::Folder, ""));
    rig.tap(RIGHT);
    CHECK(list.depth() == 1 && list.count() == 2 && list.rows()[1].kind == Kind::Recording);
    rig.tap(LEFT);
    // In KICKS: it is empty but for + NEW FOLDER. A folder made there is in it.
    CHECK(rig.goTo(Kind::Folder, "kicks"));
    rig.tap(RIGHT);
    CHECK(list.depth() == 1 && list.count() == 1 && rig.on(Kind::NewFolder, ""));
    rig.tap(A);
    rig.type("LONG 1");
    rig.tap(B);
    CHECK(!list.typing() && lstat((card.samples + "/kicks/long 1").c_str(), &info) == 0 && S_ISDIR(info.st_mode));
    CHECK(list.depth() == 1 && list.count() == 2 && list.cursor() == 0 && rig.on(Kind::Folder, "kicks/long 1") && list.said() == "MADE LONG 1");
    // Two levels and no further: none is offered in a folder in a folder.
    rig.tap(RIGHT);
    CHECK(list.depth() == 2 && list.count() == 0);
    rig.tap(A); // (nothing under the cursor: nothing happens)
    CHECK(list.isOpen() && !list.typing());
    rig.tap(LEFT);
    rig.tap(LEFT);
    CHECK(list.depth() == 0 && rig.on(Kind::Folder, "kicks"));
    rig.tap(B);
    CHECK(!list.isOpen() && rig.lane().empty()); // B's tap: as it was when the list opened

    // A folder whose name leaves no room for a recording's is not made, and it says so.
    const std::string wide = "a folder with a name that is fifty letters long ab";
    CHECK(wide.size() == 50);
    card.folder(wide);
    Rig other(card);
    other.tap(A);
    other.tap(LEFT); // (the song the first left behind may have a loose recording on: out of UNSORTED)
    CHECK(other.goTo(Kind::Folder, wide));
    other.tap(RIGHT);
    other.tap(A);
    other.type("ABCDEFGHIJKL");
    other.tap(START);
    CHECK(other.list().typing() && other.list().said() == "THAT NAME IS TOO LONG HERE" && other.session().sampleFolders().size() == 3);
    other.tap(Y, 11);
    other.tap(START); // one letter fits
    CHECK(!other.list().typing() && other.session().sampleFolders().size() == 4 && exists(card.samples + "/" + wide + "/a"));

    // Asked directly: only a plain new name, in a real folder of the first level.
    Session& session = rig.session();
    CHECK(session.makeSampleFolder("") == Job::Failed && session.makeSampleFolder("../out") == Job::Failed && session.makeSampleFolder(".hidden") == Job::Failed);
    CHECK(session.makeSampleFolder("kicks/long 1/deeper") == Job::Failed && session.makeSampleFolder("nowhere/in") == Job::Failed);
    CHECK(session.makeSampleFolder("KICKS") == Job::Taken && session.makeSampleFolder("kicks/Long 1") == Job::Taken);
    CHECK(writeTextFile(card.samples + "/a file", "x") && session.makeSampleFolder("a file") == Job::Taken);
    CHECK(session.makeSampleFolder(std::string(62, 'x')) == Job::TooLong && session.makeSampleFolder(std::string(61, 'x')) == Job::Done);
    CHECK(symlink(card.root.c_str(), (card.samples + "/link").c_str()) == 0 && session.makeSampleFolder("link/in") == Job::Failed && !exists(card.root + "/in"));
    CHECK(session.makeSampleFolder("kicks/short") == Job::Done && exists(card.samples + "/kicks/short"));
    CHECK(!exists(card.root + "/out") && !exists(card.samples + "/.hidden"));
}

// Hold R1 on a recording carries it: steer, let go, and it is in that folder. The open song, the
// saved songs and the revs follow.
void testCarrying() {
    Card card;
    for (const char* dir : {"kicks", "drums", "drums/snares", "void"}) card.folder(dir);
    card.wav("tom", 2000);
    card.wav("kicks/808", 3000);
    card.wav("kicks/909", 4000);
    card.wav("drums/snares/rim", 5000);
    card.wav("drums/Clap", 6000, ".WAV");
    // A saved song and a rev that name them.
    const std::string before = "apotheca-song 1\ntempo 97\ntrack drums\nsample 1 0 kicks/808\nsample 2 0 kicks/909\ntrack sampler\nsound kicks/808\n";
    const std::string saved = card.songs + "/saved.song", rev = card.songs + "/saved.2.rev";
    CHECK(writeTextFile(saved, before) && writeTextFile(rev, before));
    Rig rig(card);
    Session& session = rig.session();
    SamplePicker& list = rig.list();
    session.setLaneSample(0, 5, "kicks/808");
    session.setLaneSample(0, 6, "kicks/808");
    session.saveNow();
    const std::string openFile = card.songs + "/" + session.songName() + ".song";
    CHECK(contents(openFile).find("kicks/808") != std::string::npos);
    rig.frames(1);
    rig.tap(A);
    CHECK(list.isOpen() && list.depth() == 1 && list.folderName() == "kicks" && list.count() == 3 && rig.on(Kind::Recording, "kicks/808"));

    // A tap of R1 is still a page (when it is let go): to the end, and nothing is carried.
    rig.key(R1, true);
    CHECK(list.cursor() == 0);
    rig.frames(5);
    CHECK(list.carried().empty());
    rig.key(R1, false);
    CHECK(list.cursor() == 2 && rig.on(Kind::NewFolder, "") && list.carried().empty());
    // On a row that is no recording R1 pages at once, and held there carries nothing.
    rig.tap(L1);
    rig.tap(LEFT);
    CHECK(list.depth() == 0 && list.cursor() == 3);
    rig.key(R1, true);
    CHECK(list.cursor() == list.count() - 1);
    rig.frames(40);
    CHECK(list.carried().empty());
    rig.key(R1, false);
    CHECK(list.cursor() == list.count() - 1);
    CHECK(rig.goTo(Kind::Folder, "kicks"));
    rig.tap(RIGHT);
    CHECK(rig.on(Kind::Recording, "kicks/808") && rig.lane() == "kicks/808");

    // Held: after kCarryHoldMs it is carried. The top line says so, and where it would go.
    rig.sounding(96000);
    rig.key(R1, true);
    rig.frames(static_cast<int>(SamplePicker::kCarryHoldMs / 16)); // (the first frame starts the count: 16 ms short)
    CHECK(list.carried().empty());
    rig.frames(2);
    CHECK(list.carried() == "kicks/808" && list.carryTo() == "kicks" && SamplePicker::kCarryHoldMs == 300);
    // Steering: the rows go by and nothing goes on the lane, nothing is heard; A and X do nothing.
    rig.tap(DOWN);
    rig.frames(10);
    CHECK(list.cursor() == 1 && rig.lane() == "kicks/808" && rig.sounding(20000) == 0);
    rig.tap(A);
    rig.tap(X);
    rig.tap(Y);
    CHECK(list.isOpen() && list.carried() == "kicks/808" && rig.lane() == "kicks/808" && rig.sounding(20000) == 0);
    // Out, onto the folder it is in; down to another: that is where it would go.
    rig.tap(LEFT);
    CHECK(list.depth() == 0 && list.carryTo() == "kicks");
    rig.tap(DOWN);
    CHECK(rig.on(Kind::Folder, "void") && list.carryTo() == "void" && card.has("kicks/808.wav"));
    // Let go: it is there. The lanes that had it have it by its new name, and play on; the list stays.
    rig.key(R1, false);
    CHECK(list.carried().empty() && list.isOpen() && card.has("void/808.wav") && !card.has("kicks/808.wav"));
    CHECK(rig.lane(5) == "void/808" && rig.lane(6) == "void/808" && !session.laneSound(0, 5).missing && !session.laneSound(0, 6).missing);
    // The saved songs follow a few a frame: MOVING until they have, then MOVED.
    CHECK(list.said() == "MOVING TO VOID..." && list.moving() && session.following() && rig.on(Kind::Folder, "void", 1) && list.depth() == 0);
    CHECK(contents(saved) == before && contents(rev) == before && exists(card.songs + "/" + Session::kOwedFile)); // not yet: what is owed is written down first
    CHECK(rig.settle() >= 1);
    rig.frames(1);
    CHECK(list.said() == "MOVED TO VOID" && !list.moving() && !exists(card.songs + "/" + Session::kOwedFile));
    CHECK(session.sampleNames() == std::vector<std::string>({"tom", "drums/Clap", "drums/snares/rim", "kicks/909", "void/808"}));
    // The saved song and its rev name it where it is now, the rest of them as it was; the open song is written at once.
    std::string after = before;
    after.replace(after.find("sample 1 0 kicks/808"), 20, "sample 1 0 void/808");
    after.replace(after.find("sound kicks/808"), 15, "sound void/808");
    CHECK(contents(saved) == after && contents(rev) == after);
    CHECK(contents(openFile).find("kicks/808") == std::string::npos && contents(openFile).find("sample 6 0 void/808") != std::string::npos);
    // B's tap puts back what was on when the list opened: the same recording, where it is now.
    rig.tap(RIGHT);
    CHECK(list.depth() == 1 && rig.on(Kind::Recording, "void/808") && rig.lane() == "void/808");
    rig.tap(LEFT);
    CHECK(rig.goTo(Kind::Folder, "kicks"));
    rig.tap(RIGHT);
    CHECK(rig.lane() == "kicks/909" && list.count() == 2);
    rig.tap(B);
    CHECK(!list.isOpen() && rig.lane() == "void/808");
    rig.frames(2);
    rig.tap(A);
    CHECK(list.isOpen() && list.folderName() == "void" && rig.on(Kind::Recording, "void/808"));

    // A direction with R1 carries at once, with no wait. Out of every folder: let go on SAMPLES
    // on a row that is no folder (or on UNSORTED).
    rig.key(R1, true);
    rig.tap(LEFT);
    CHECK(list.carried() == "void/808" && list.depth() == 0 && list.carryTo() == "void");
    rig.tap(L1);
    CHECK(list.cursor() == 0 && rig.on(Kind::First, "") && list.carryTo().empty());
    rig.tap(DOWN);
    CHECK(rig.on(Kind::Folder, "", 1) && list.carryTo().empty());
    rig.key(R1, false);
    rig.settle();
    rig.frames(1);
    CHECK(card.has("808.wav") && !card.has("void/808.wav") && rig.lane() == "808" && list.said() == "MOVED TO UNSORTED" && rig.on(Kind::Folder, "", 2));
    CHECK(exists(card.samples + "/void")); // the folder it left stays, empty
    after.replace(after.find("sample 1 0 void/808"), 19, "sample 1 0 808");
    after.replace(after.find("sound void/808"), 14, "sound 808");
    CHECK(contents(saved) == after && contents(rev) == after);

    // Into a folder in a folder, steering INTO it: let go inside, and the cursor is on it there, and it is on the lane.
    rig.tap(RIGHT);
    CHECK(list.depth() == 1 && list.folderName().empty() && rig.on(Kind::Recording, "808"));
    // (The stick with R1 held carries at once too, before the hold is up. Called off: what the cursor came to is on.)
    rig.key(R1, true);
    rig.key(STICK_DOWN, true);
    rig.frames(2);
    rig.key(STICK_DOWN, false);
    CHECK(list.carried() == "808" && list.cursor() == 1 && rig.lane() == "808");
    rig.tap(B);
    rig.key(R1, false);
    CHECK(list.carried().empty() && list.cursor() == 1 && rig.lane() == "tom" && card.has("808.wav"));
    rig.key(R1, true);
    rig.tap(UP);
    CHECK(list.carried() == "tom" && list.cursor() == 0 && rig.lane() == "tom");
    rig.tap(LEFT);
    CHECK(rig.goTo(Kind::Folder, "drums"));
    rig.tap(RIGHT);
    CHECK(list.depth() == 1 && rig.on(Kind::Folder, "drums/snares", 1) && list.carryTo() == "drums/snares");
    rig.tap(RIGHT);
    CHECK(list.depth() == 2 && rig.on(Kind::Recording, "drums/snares/rim") && list.carryTo() == "drums/snares" && rig.lane() == "tom");
    rig.sounding(96000);
    rig.key(R1, false);
    rig.settle();
    rig.frames(1);
    CHECK(card.has("drums/snares/tom.wav") && !card.has("tom.wav") && list.said() == "MOVED TO SNARES");
    CHECK(list.depth() == 2 && list.count() == 2 && rig.on(Kind::Recording, "drums/snares/tom") && rig.lane() == "drums/snares/tom" && rig.sounding(20000) > 1500);

    // B with R1 held calls it off: nothing moves, neither let-go does anything, and what the cursor is on is on.
    rig.key(R1, true);
    rig.frames(25);
    CHECK(list.carried() == "drums/snares/tom");
    rig.tap(UP);
    rig.tap(LEFT);
    rig.tap(DOWN);
    CHECK(rig.on(Kind::Recording, "drums/Clap") && list.carryTo() == "drums" && rig.lane() == "drums/snares/tom");
    rig.key(B, true);
    CHECK(list.carried().empty() && list.isOpen() && rig.lane() == "drums/Clap");
    rig.key(B, false);
    rig.key(R1, false);
    rig.frames(2);
    CHECK(list.isOpen() && card.has("drums/snares/tom.wav") && !card.has("drums/tom.wav") && rig.on(Kind::Recording, "drums/Clap") && list.said() != "MOVED TO DRUMS");

    // Let go where it is already: nothing happens, and the top line says so. Its file ends .WAV and keeps that.
    rig.frames(SamplePicker::kSaidMs / 16 + 2);
    rig.key(R1, true);
    rig.frames(25);
    rig.key(R1, false);
    CHECK(list.said() == "LEFT WHERE IT WAS" && card.has("drums/Clap.WAV") && rig.on(Kind::Recording, "drums/Clap"));
    rig.key(R1, true);
    rig.tap(LEFT);
    CHECK(rig.goTo(Kind::Folder, "void"));
    rig.key(R1, false);
    CHECK(card.has("void/Clap.WAV") && (!card.has("void/Clap.wav") || card.sameFile("void/Clap.WAV", "void/Clap.wav")) && !card.has("drums/Clap.WAV") &&
          rig.lane() == "void/Clap" && !session.laneSound(0, 5).missing);

    // One of that name is there already (capitals not counted): refused, and it says so. Nothing is written over.
    card.wav("void/RIM", 7000);
    CHECK(rig.goTo(Kind::Folder, "drums"));
    rig.tap(RIGHT);
    rig.tap(RIGHT);
    CHECK(rig.on(Kind::Recording, "drums/snares/rim"));
    rig.key(R1, true);
    rig.tap(LEFT);
    rig.tap(LEFT);
    CHECK(rig.goTo(Kind::Folder, "void"));
    rig.key(R1, false);
    CHECK(list.said() == "NOT MOVED: ONE OF THAT NAME IS THERE" && card.has("drums/snares/rim.wav") && card.has("void/RIM.wav") &&
          (!card.has("void/rim.wav") || card.sameFile("void/RIM.wav", "void/rim.wav")));
    CHECK(session.sampleNames().size() == 6);

    // A name that would not fit where it is going (kSampleNameRoom, folders and all): refused, said.
    const std::string wide = "a folder with a name that is fifty letters long ab", longName = "a recording of twenty";
    card.folder(wide);
    card.wav(longName, 2000);
    rig.tap(B);
    rig.tap(A);
    rig.tap(LEFT);
    CHECK(rig.goTo(Kind::Folder, ""));
    rig.tap(RIGHT);
    CHECK(rig.goTo(Kind::Recording, longName));
    rig.key(R1, true);
    rig.tap(LEFT);
    CHECK(rig.goTo(Kind::Folder, wide));
    rig.key(R1, false);
    CHECK(list.said() == "NOT MOVED: ITS NAME WOULD BE TOO LONG THERE" && card.has(longName + ".wav") && !card.has(wide + "/" + longName + ".wav"));
    rig.tap(B);

    // A card that will not rename from one folder to another: moved the long way, the same, but copied off
    // the screen's thread (review 2026-11-23: seconds for a large one). Until the copy ends nothing has
    // changed for the song, and a second carry waits its turn (Busy).
    Transfer::renameBroken = true;
    const unsigned carriesBefore = session.carriesDone();
    CHECK(session.moveSample("808", "kicks/808") == Job::Copying && session.carryCopying());
    // Asked while the copy is under way, any move is told Busy (even one that would fail): the copy
    // stays under way until the next frame finishes it, whatever its thread has done meanwhile.
    CHECK(session.moveSample("void/rim", "rim") == Job::Busy && session.moveSample("drums/snares/rim", "rim") == Job::Busy && session.carryCopying());
    rig.copied();
    CHECK(!session.carryCopying() && session.carriesDone() == carriesBefore + 1);
    CHECK((session.carryResult() == Job::Moving || session.carryResult() == Job::Done) && card.has("kicks/808.wav") && !card.has("808.wav") && !card.has("kicks/808.wav.part"));
    Transfer::renameBroken = false;
    rig.settle();
    std::vector<float> read;
    CHECK(readWav(card.samples + "/kicks/808.wav", read) && read.size() == 3000);
    after.replace(after.find("sample 1 0 808"), 14, "sample 1 0 kicks/808");
    after.replace(after.find("sound 808"), 9, "sound kicks/808");
    CHECK(contents(saved) == after && contents(rev) == after);
    // Asked directly: only a recording that is there, to a real folder that is there, under a name a recording may have.
    CHECK(session.moveSample("kicks/808", "kicks/808") == Job::Same);
    CHECK(session.moveSample("no such", "kicks/no such") == Job::Failed && session.moveSample("../x", "kicks/x") == Job::Failed);
    CHECK(session.moveSample("kicks/808", "../808") == Job::Failed && session.moveSample("kicks/808", "a/b/c/808") == Job::Failed && session.moveSample("kicks/808", "") == Job::Failed);
    CHECK(session.moveSample("kicks/808", "nowhere/808") == Job::Failed && !exists(card.samples + "/nowhere"));
    CHECK(symlink(card.root.c_str(), (card.samples + "/link").c_str()) == 0 && session.moveSample("kicks/808", "link/808") == Job::Failed && !exists(card.root + "/808.wav"));
    CHECK(session.moveSample("kicks/808", "kicks/909") == Job::Taken && session.moveSample("kicks/808", "void/rim") == Job::Taken);
    CHECK(writeTextFile(card.samples + "/void/808.WAV", "x") && session.moveSample("kicks/808", "void/808") == Job::Taken && contents(card.samples + "/void/808.WAV") == "x");
    CHECK(session.moveSample("kicks/808", std::string(64, 'x')) == Job::TooLong);
    card.folder("void/909.wav"); // (a folder, of all things, where its file would go: not listed as a recording, and in the way)
    CHECK(session.moveSample("kicks/909", "void/909") == Job::Taken && card.has("kicks/909.wav"));
    CHECK(card.has("kicks/808.wav") && contents(saved) == after);
}

// The list by itself, with jobs that only count: what it asks for, and what it does not.
void testTheListByItself() {
    SamplePicker list;
    Input input;
    int used = 0;
    std::vector<std::pair<std::string, std::string>> moves;
    SamplePicker::Jobs jobs;
    jobs.use = [&](const std::string&) { ++used; };
    jobs.move = [&](const std::string& from, const std::string& to) {
        moves.push_back({from, to});
        return Job::Done;
    };
    Uint32 clock = 1000;
    const auto key = [&](SDL_Keycode code, bool down, bool seen = true) {
        SDL_Event event = {};
        event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        event.key.keysym.sym = code;
        ButtonEvent press;
        if (input.handle(event, press) && seen) list.onButton(press, true);
    };
    const auto frames = [&](int count) { for (int i = 0; i < count; ++i) list.update(input, clock += 16, true); };
    list.open({"kicks/808", "kicks/909"}, {"kicks", "void"}, "kicks/808", "TITLE", "FIRST", jobs);
    frames(1);
    // With no way to make a folder there is no + NEW FOLDER.
    CHECK(list.depth() == 1 && list.count() == 2 && list.cursor() == 0);
    // Carried onto another folder: asked for once, by its whole names. Nothing is put on the lane for it,
    // and B's tap after it puts nothing on either: what was on is what is on, under its new name.
    key(R1, true);
    key(LEFT, true);
    key(LEFT, false);
    key(DOWN, true);
    key(DOWN, false);
    CHECK(list.carryTo() == "void");
    key(R1, false);
    CHECK(moves.size() == 1 && moves[0].first == "kicks/808" && moves[0].second == "void/808" && used == 0);
    key(B, true);
    key(B, false);
    CHECK(!list.isOpen() && used == 0);
    // R1's let-go never seen (another screen took it): called off. Nothing is moved, and no page is turned later.
    list.open({"kicks/808", "kicks/909"}, {"kicks", "void"}, "kicks/808", "TITLE", "FIRST", jobs);
    key(R1, true);
    frames(25);
    CHECK(list.carried() == "kicks/808");
    key(R1, false, false);
    frames(1);
    CHECK(list.carried().empty() && moves.size() == 1);
    key(R1, true, false);
    key(R1, false);
    CHECK(list.cursor() == 0 && moves.size() == 1);
    // With no way to move, R1 on a recording is a page at once, and nothing is ever carried.
    jobs.move = nullptr;
    list.open({"kicks/808", "kicks/909"}, {"kicks", "void"}, "kicks/808", "TITLE", "FIRST", jobs);
    key(R1, true);
    CHECK(list.cursor() == 1);
    frames(25);
    CHECK(list.carried().empty());
    key(R1, false);
}

// B is a TAP only where holding it deletes (gesture audit G42): let go within kTapMs with nothing pressed meanwhile, the
// list closes and what was on before goes back on. Held longer (a delete called off by letting go early), or with
// another button pressed meanwhile, nothing happens: the list stays, on its row, with what is on. Where holding B does
// nothing (the first row), B is the tap however it is let go, as it was. With nothing at all on the card, Y closes
// the list as the tap does and catches a bar, as its words say (L3 records: recordKey); anywhere else Y is as it was.
// R1 records nothing anywhere (2026-12-05: L3 is the only record key).
void testBIsATapAndTheEmptyList() {
    SamplePicker list;
    Input input;
    std::vector<std::string> used;
    int removed = 0, caught = 0, recorded = 0;
    SamplePicker::Jobs jobs;
    jobs.use = [&](const std::string& name) { used.push_back(name); };
    jobs.remove = [&](const std::string&) { ++removed; return true; };
    jobs.catchBar = [&] { ++caught; };
    jobs.record = [&] { ++recorded; };
    Uint32 clock = 1000;
    const auto key = [&](SDL_Keycode code, bool down) {
        SDL_Event event = {};
        event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        event.key.keysym.sym = code;
        ButtonEvent press;
        if (input.handle(event, press)) list.onButton(press, true);
    };
    const auto frames = [&](int count) { for (int i = 0; i < count; ++i) list.update(input, clock += 16, true); };
    const std::vector<std::string> names = {"take 1", "take 2", "take 3"}; // (no folders: one column)
    const auto openOnTake2 = [&] {
        list.open(names, {}, "take 1", "TITLE", "FIRST", jobs);
        frames(1);
        key(DOWN, true), key(DOWN, false);
        frames(1);
        CHECK(list.isOpen() && list.under() && list.under()->name == "take 2" && !used.empty() && used.back() == "take 2");
        used.clear();
    };
    // A quick tap: what was on goes back on, and the list closes.
    openOnTake2();
    key(B, true);
    frames(10);
    key(B, false);
    CHECK(!list.isOpen() && used.size() == 1 && used[0] == "take 1");
    // Held past kTapMs, let go before the bar is full: nothing is deleted, nothing put back, the list stays on its row.
    openOnTake2();
    key(B, true);
    frames(20);
    CHECK(list.deletePart() > 0.2f);
    key(B, false);
    CHECK(list.isOpen() && used.empty() && list.deletePart() == 0.f && list.under()->name == "take 2");
    frames(80);
    CHECK(list.isOpen() && removed == 0 && list.count() == 4);
    // The edge, by the clock: kTapMs after the press is no tap; a moment before it, a tap.
    key(B, true);
    list.update(input, clock += SamplePicker::kTapMs, true);
    key(B, false);
    CHECK(list.isOpen() && used.empty());
    key(B, true);
    list.update(input, clock += SamplePicker::kTapMs - 1, true);
    key(B, false);
    CHECK(!list.isOpen() && used.size() == 1 && used[0] == "take 1");
    // Another button while B is down: its let-go is no tap, however quick (the bar was called off by it).
    openOnTake2();
    key(B, true);
    key(UP, true), key(UP, false);
    key(B, false);
    CHECK(list.isOpen() && list.under()->name == "take 1" && removed == 0);
    used.clear();
    key(B, true);
    key(X, true), key(X, false);
    key(B, false);
    CHECK(list.isOpen() && used.empty());
    // ...and the next B, alone and quick, is a tap again.
    key(B, true), key(B, false);
    CHECK(!list.isOpen());
    // On the first row holding B does nothing, so B is the tap however long, and with another button between.
    openOnTake2();
    key(UP, true), key(UP, false);
    key(UP, true), key(UP, false);
    CHECK(list.under() && list.under()->kind == Kind::First && !used.empty() && used.back().empty());
    key(B, true);
    frames(30);
    key(B, false);
    CHECK(!list.isOpen() && used.back() == "take 1");
    openOnTake2();
    key(UP, true), key(UP, false);
    key(UP, true), key(UP, false);
    key(B, true);
    key(X, true), key(X, false);
    key(B, false);
    CHECK(!list.isOpen() && used.back() == "take 1");
    // A hold that deleted: its let-go is no tap either (as it was).
    openOnTake2();
    key(B, true);
    frames(70);
    CHECK(removed == 1);
    key(B, false);
    CHECK(list.isOpen());

    // Nothing on the card: Y closes the list as the tap does, then catches; L3 the same, then records. R1 records
    // nothing.
    used.clear();
    caught = recorded = 0;
    jobs.makeFolder = [&](const std::string&) { return Job::Done; }; // (+ NEW FOLDER: a second row to move to)
    list.open({}, {}, "gone", "TITLE", "FIRST", jobs);
    frames(1);
    CHECK(list.count() == 2);
    key(DOWN, true), key(DOWN, false);
    key(UP, true), key(UP, false); // the first row goes on: "" is on, not "gone"
    CHECK(!used.empty() && used.back().empty());
    key(Y, true);
    CHECK(!list.isOpen() && caught == 1 && recorded == 0 && used.back() == "gone"); // put back, then caught
    key(Y, false);
    list.open({}, {}, "", "TITLE", "FIRST", jobs);
    frames(1);
    key(R1, true), key(R1, false);
    CHECK(list.isOpen() && recorded == 0);
    CHECK(list.recordKey());
    CHECK(!list.isOpen() && recorded == 1 && caught == 1);
    // Anything on the card, a recording or only a folder: Y does nothing and R1 pages, as before.
    list.open(names, {}, "take 1", "TITLE", "FIRST", jobs);
    frames(1);
    key(Y, true), key(Y, false);
    key(R1, true), key(R1, false);
    CHECK(list.isOpen() && caught == 1 && recorded == 1 && list.cursor() == list.count() - 1);
    list.open({}, {"kicks"}, "", "TITLE", "FIRST", jobs);
    frames(1);
    key(Y, true), key(Y, false);
    key(R1, true), key(R1, false);
    CHECK(list.isOpen() && caught == 1 && recorded == 1);
    // A list given no way to catch or record: Y nothing, R1 a page, though the card is empty.
    jobs.catchBar = nullptr;
    jobs.record = nullptr;
    list.open({}, {}, "", "TITLE", "FIRST", jobs);
    frames(1);
    key(Y, true), key(Y, false);
    key(R1, true), key(R1, false);
    CHECK(list.isOpen() && list.cursor() == 1 && caught == 1 && recorded == 1);
}

// The kit's list with nothing on the card: its hints say Y catch and L3 record, and they do what the lane's Y and L3
// do (nothing played: NOTHING TO CATCH; no input here: NO INPUT FOUND), the list closed. Anywhere else, the page.
void testTheEmptyListCatchesAndRecords() {
    const SDL_Keycode L3 = SDLK_3;
    Card card;
    Rig rig(card);
    Canvas canvas, want;
    CHECK(canvas.ok && want.ok);
    if (!canvas.ok || !want.ok) return;
    const auto barIs = [&](const ui::Hint* hints, int count) {
        canvas.clear();
        rig.app.draw(canvas.r, *canvas.fonts);
        want.clear();
        ui::hints(want.r, *want.fonts, hints, count);
        const int y = ui::kScreenH - ui::kHintsH;
        return canvas.part(0, y, ui::kScreenW, ui::kHintsH) == want.part(0, y, ui::kScreenW, ui::kHintsH);
    };
    rig.tap(A);
    CHECK(rig.list().isOpen() && rig.on(Kind::First, ""));
    const ui::Hint empty[] = {{"A", "keep it"}, {"B", "as it was"}, {"Y", "catch"}, {"L3", "record"}};
    CHECK(barIs(empty, 4) && rig.hintsFit(canvas));
    rig.tap(Y);
    rig.frames(1);
    CHECK(!rig.list().isOpen() && rig.app.kit().said() == "NOTHING TO CATCH: PLAY SOMETHING FIRST");
    rig.tap(A);
    CHECK(rig.list().isOpen());
    rig.tap(L3);
    rig.frames(1);
    CHECK(!rig.list().isOpen() && rig.app.kit().said().find("NO INPUT FOUND") == 0);
    // The sampler's list (A on SOUND) and CLOUD's (A on RECORDING): the same, each with its own screen's words.
    Session& session = rig.session();
    CHECK(session.addTrack(TrackKind::Sampler) && session.addTrack(TrackKind::Cloud));
    rig.app.project().track = 1;
    rig.frames(2);
    rig.app.sampler().goTo(0);
    rig.tap(A);
    SamplePicker& sampled = rig.app.sampler().picker();
    CHECK(sampled.isOpen() && barIs(empty, 4));
    rig.tap(Y);
    rig.frames(1);
    CHECK(!sampled.isOpen() && rig.app.sampler().said() == "NOTHING TO CATCH: PLAY SOMETHING FIRST");
    rig.tap(A);
    CHECK(sampled.isOpen());
    rig.tap(L3);
    rig.frames(1);
    CHECK(!sampled.isOpen() && rig.app.sampler().said().find("NO INPUT FOUND") == 0);
    rig.app.project().track = 2;
    rig.frames(2);
    rig.app.cloud().goTo(1, 0);
    rig.tap(A);
    SamplePicker& clouded = rig.app.cloud().picker();
    CHECK(clouded.isOpen() && barIs(empty, 4));
    rig.tap(Y);
    rig.frames(1);
    CHECK(!clouded.isOpen() && rig.app.cloud().said() == "NOTHING TO CATCH: PLAY SOMETHING FIRST");
    rig.tap(A);
    CHECK(clouded.isOpen());
    rig.tap(L3);
    rig.frames(1);
    CHECK(!clouded.isOpen() && rig.app.cloud().said().find("NO INPUT FOUND") == 0);
    // A recording on the card: the page, as before.
    card.wav("one", 2000);
    Rig full(card);
    full.tap(A);
    const ui::Hint some[] = {{"A", "keep it"}, {"B", "as it was"}, {"L1 / R1", "page"}};
    CHECK(full.list().isOpen() && full.on(Kind::First, ""));
    canvas.clear();
    full.app.draw(canvas.r, *canvas.fonts);
    want.clear();
    ui::hints(want.r, *want.fonts, some, 3);
    const int y = ui::kScreenH - ui::kHintsH;
    CHECK(canvas.part(0, y, ui::kScreenW, ui::kHintsH) == want.part(0, y, ui::kScreenW, ui::kHintsH));
    full.tap(Y);
    CHECK(full.list().isOpen() && full.app.kit().said().empty());
}

// Hold B on an EMPTY folder deletes it. Nothing else of a folder is ever deleted.
void testDeletingAnEmptyFolder() {
    Card card;
    for (const char* dir : {"drums", "drums/snares", "junk", "kicks", "void"}) card.folder(dir);
    card.wav("kicks/808", 3000);
    card.wav("tom", 2000);
    CHECK(writeTextFile(card.samples + "/junk/notes.txt", "not a recording"));
    Rig rig(card);
    Session& session = rig.session();
    SamplePicker& list = rig.list();
    rig.tap(A);
    CHECK(list.depth() == 0 && list.count() == 7);
    const auto hold = [&](int frames) {
        rig.key(B, true);
        rig.frames(frames);
    };
    // A folder with a recording in it, one with a folder in it, and UNSORTED: nothing fills. A tap is B's tap.
    // Held past kTapMs, letting go is no tap: the list stays (gesture audit G42; it was a tap until kHoldSaysMs).
    // Held (kHoldSaysMs): the top line says why nothing is deleted.
    for (const char* name : {"kicks", "drums", ""}) {
        CHECK(rig.goTo(Kind::Folder, name));
        hold(10);
        CHECK(list.isOpen() && list.deletePart() == 0.f && list.said().empty() && SamplePicker::kHoldSaysMs == 400);
        rig.key(B, false);
        CHECK(!list.isOpen() && session.sampleFolders().size() == 5);
        rig.tap(A);
        CHECK(rig.goTo(Kind::Folder, name));
        hold(20);
        rig.key(B, false);
        CHECK(list.isOpen() && list.said().empty() && rig.on(Kind::Folder, name, name[0] == 'd' ? 0 : 1));
        hold(24);
        CHECK(list.said().empty());
        rig.frames(56);
        CHECK(list.isOpen() && list.deletePart() == 0.f && list.count() == 7 && list.said() == "NOT DELETED: IT IS NOT EMPTY");
        rig.key(B, false);
        CHECK(list.isOpen() && session.sampleFolders().size() == 5 && rig.on(Kind::Folder, name, name[0] == 'd' ? 0 : 1));
        rig.frames(SamplePicker::kSaidMs / 16 + 2); // the words go
        CHECK(list.said().empty());
        // Another button, or the stick, before it has said so calls it off: nothing is said, and B let go is no tap
        // (G42: it was the tap it would have been).
        hold(10);
        rig.tap(X); // (one that does not move the cursor)
        rig.frames(60);
        CHECK(list.said().empty());
        rig.key(B, false);
        CHECK(list.isOpen());
        CHECK(rig.goTo(Kind::Folder, name));
        hold(10);
        rig.key(STICK_DOWN, true);
        rig.frames(2);
        rig.key(STICK_DOWN, false);
        CHECK(!rig.on(Kind::Folder, name, name[0] == 'd' ? 0 : 1));
        rig.frames(60);
        CHECK(list.said().empty());
        rig.key(B, false);
        CHECK(list.isOpen() && list.depth() == 0);
    }
    // The empty one: the bar fills. Let go before the second is up: nothing happens (G42: it was a tap), it is still
    // there and the list stays on it.
    CHECK(rig.goTo(Kind::Folder, "void"));
    hold(30);
    CHECK(list.isOpen() && list.deletePart() > 0.3f && list.deletePart() < 0.6f);
    rig.key(B, false);
    CHECK(list.isOpen() && exists(card.samples + "/void") && rig.on(Kind::Folder, "void") && list.deletePart() == 0.f);
    // Another button calls it off.
    CHECK(rig.goTo(Kind::Folder, "void"));
    hold(30);
    rig.tap(UP);
    rig.frames(60);
    CHECK(list.deletePart() == 0.f && exists(card.samples + "/void") && rig.on(Kind::Folder, "kicks", 1));
    rig.key(B, false);
    CHECK(list.isOpen());
    // Held for the second: it is gone, from the card and the list; letting go is no tap. The cursor is on the row that took its place.
    CHECK(rig.goTo(Kind::Folder, "void"));
    hold(62);
    CHECK(list.deletePart() > 0.9f && exists(card.samples + "/void") && SamplePicker::kDeleteHoldMs == 1000);
    rig.frames(3);
    CHECK(!exists(card.samples + "/void") && list.count() == 6 && list.deletePart() == 0.f && rig.on(Kind::NewFolder, ""));
    rig.key(B, false);
    CHECK(list.isOpen() && session.sampleFolders().size() == 4);
    // One with a file in it that is no recording reads as empty, and is NOT deleted: it says why.
    CHECK(rig.goTo(Kind::Folder, "junk"));
    hold(70);
    rig.key(B, false);
    CHECK(list.isOpen() && exists(card.samples + "/junk/notes.txt") && list.said() == "NOT DELETED: OTHER FILES ARE IN IT" && list.count() == 6 && rig.on(Kind::Folder, "junk"));
    // The folder in a folder first, from inside; then the one it was in.
    CHECK(rig.goTo(Kind::Folder, "drums"));
    rig.tap(RIGHT);
    CHECK(rig.on(Kind::Folder, "drums/snares"));
    hold(70);
    rig.key(B, false);
    CHECK(!exists(card.samples + "/drums/snares") && exists(card.samples + "/drums") && list.depth() == 1 && list.count() == 1 && rig.on(Kind::NewFolder, ""));
    rig.tap(LEFT);
    CHECK(rig.on(Kind::Folder, "drums"));
    hold(70);
    rig.key(B, false);
    CHECK(!exists(card.samples + "/drums") && list.isOpen() && session.sampleFolders() == std::vector<std::string>({"junk", "kicks"}));
    // Nothing of a recording went with any of it.
    CHECK(session.sampleNames() == std::vector<std::string>({"tom", "kicks/808"}));

    // Asked directly.
    CHECK(session.deleteSampleFolder("kicks") == Job::NotEmpty && session.deleteSampleFolder("junk") == Job::NotEmpty && card.has("kicks/808.wav"));
    CHECK(session.deleteSampleFolder("") == Job::Failed && session.deleteSampleFolder("no such") == Job::Failed && session.deleteSampleFolder("../songs") == Job::Failed && exists(card.songs));
    CHECK(session.deleteSampleFolder("tom.wav") == Job::Failed && card.has("tom.wav"));
    const std::string elsewhere = card.root + "/elsewhere";
    mkdir(elsewhere.c_str(), 0755);
    mkdir((elsewhere + "/in").c_str(), 0755);
    CHECK(symlink(elsewhere.c_str(), (card.samples + "/link").c_str()) == 0);
    CHECK(session.deleteSampleFolder("link") == Job::Failed && session.deleteSampleFolder("link/in") == Job::Failed && exists(elsewhere + "/in") && exists(card.samples + "/link"));
    card.folder("gone");
    CHECK(session.deleteSampleFolder("gone") == Job::Done && !exists(card.samples + "/gone"));
}

// The hints bar holds every hint in every state, and says what the buttons do there.
void testTheHintsFit() {
    Card card;
    for (const char* dir : {"kicks", "void"}) card.folder(dir);
    card.wav("kicks/808", 3000);
    card.wav("tom", 2000);
    Rig rig(card);
    SamplePicker& list = rig.list();
    Canvas canvas;
    CHECK(canvas.ok);
    if (!canvas.ok) return;
    rig.tap(A);
    CHECK(rig.on(Kind::First, "") && rig.hintsFit(canvas));
    CHECK(rig.goTo(Kind::Folder, "kicks") && rig.hintsFit(canvas));
    CHECK(rig.goTo(Kind::Folder, "void") && rig.hintsFit(canvas));
    CHECK(rig.goTo(Kind::NewFolder, "") && rig.hintsFit(canvas));
    rig.tap(A);
    CHECK(list.typing() && rig.hintsFit(canvas));
    // The bar says the keys (owner, 2026-11-15): nothing typed, A type and B leave; typed, Y delete and B make it.
    Canvas want;
    const auto barIs = [&](const ui::Hint* hints, int count) {
        canvas.clear();
        rig.app.draw(canvas.r, *canvas.fonts);
        want.clear();
        ui::hints(want.r, *want.fonts, hints, count);
        const int y = ui::kScreenH - ui::kHintsH;
        return canvas.part(0, y, ui::kScreenW, ui::kHintsH) == want.part(0, y, ui::kScreenW, ui::kHintsH);
    };
    const ui::Hint none[] = {{"A", "type"}, {"B", "leave"}}, typed[] = {{"A", "type"}, {"Y", "delete"}, {"B", "make it"}};
    CHECK(barIs(none, 2) && !barIs(typed, 3));
    rig.type("AB");
    CHECK(rig.hintsFit(canvas) && barIs(typed, 3));
    rig.tap(Y, 2);
    rig.tap(B);
    CHECK(rig.goTo(Kind::Folder, "void"));
    rig.tap(RIGHT);
    CHECK(list.count() == 1 && rig.on(Kind::NewFolder, "") && rig.hintsFit(canvas));
    rig.tap(LEFT);
    CHECK(rig.goTo(Kind::Folder, "kicks"));
    rig.tap(RIGHT);
    CHECK(rig.on(Kind::Recording, "kicks/808") && rig.hintsFit(canvas));
    rig.key(R1, true);
    rig.frames(25);
    CHECK(!list.carried().empty() && rig.hintsFit(canvas));
    rig.tap(LEFT);
    CHECK(rig.hintsFit(canvas));
    rig.key(B, true);
    rig.key(B, false);
    rig.key(R1, false);
    rig.tap(RIGHT);
    rig.key(B, true);
    rig.frames(10);
    CHECK(list.deletePart() > 0.f && rig.hintsFit(canvas));
    rig.tap(UP);
    rig.key(B, false);

    // With no folders the list is one column: a recording there, and + NEW FOLDER.
    Card plain;
    plain.wav("one", 2000);
    Rig flat(plain);
    flat.tap(A);
    flat.tap(DOWN);
    CHECK(flat.list().flat() && flat.on(Kind::Recording, "one") && flat.hintsFit(canvas));
    flat.tap(DOWN);
    CHECK(flat.on(Kind::NewFolder, "") && flat.hintsFit(canvas));
}

// Big moves (the review, 2026-11-15: the 500th recording took 33 seconds by any way there was).
// A list by itself, 500 in one folder, at the stick's setting a new handheld has.
void testBigMoves() {
    const float stickWas = ui::gStickSpeed;
    ui::gStickSpeed = 0.75f;
    std::vector<std::string> names;
    char name[32];
    for (int i = 0; i < 500; ++i) {
        std::snprintf(name, sizeof name, "many/take %03d", i);
        names.push_back(name);
    }
    int used = 0;
    SamplePicker::Jobs jobs;
    jobs.use = [&](const std::string&) { ++used; };
    jobs.move = [&](const std::string&, const std::string&) { return Job::Done; };
    for (int way = 0; way < 4; ++way) {
        SamplePicker list;
        Input input;
        Uint32 clock = 1000;
        const auto key = [&](SDL_Keycode code, bool down) {
            SDL_Event event = {};
            event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
            event.key.keysym.sym = code;
            ButtonEvent press;
            if (input.handle(event, press)) list.onButton(press, true);
        };
        // The stick pushed up or down (-1..1, before the dead zone), as a gamepad does; 0 lets it go. (`sideways`: across.)
        const auto stickOn = [&](SDL_GameControllerAxis axis, float v) {
            SDL_Event event = {};
            event.type = SDL_CONTROLLERAXISMOTION;
            event.caxis.axis = static_cast<Uint8>(axis);
            event.caxis.value = static_cast<Sint16>(v * 32767.f);
            ButtonEvent press;
            if (input.handle(event, press)) list.onButton(press, true);
        };
        const auto stick = [&](float y) { stickOn(SDL_CONTROLLER_AXIS_LEFTY, y); };
        const auto sideways = [&](float x) { stickOn(SDL_CONTROLLER_AXIS_LEFTX, x); };
        // How many seconds until the cursor is on `row` (30 if it never is).
        const auto secondsTo = [&](int row) {
            for (int frame = 0; frame < 1875; ++frame) {
                list.update(input, clock += 16, true);
                if (list.cursor() == row) return (frame + 1) * 0.016;
            }
            return 30.0;
        };
        const bool flat = way == 3;
        if (flat) for (std::string& each : names) each = each.substr(5); // no folders at all: the one list
        list.open(names, {}, names[0], "TITLE", "FIRST", jobs);
        list.update(input, clock += 16, true);
        CHECK(list.count() == (flat ? 501 : 500) && list.cursor() == (flat ? 1 : 0) && list.flat() == flat);
        const int last = list.count() - 1;
        double took = 0.0;
        if (way == 0) {
            // The stick: 60 rows a second as set (80 times the setting), however far it is pushed (owner, 2026-11-25: it
            // was by the square of the push; before the review, 15). In 62 frames one at once, then 58.56: 59.
            stick(0.25f); // just past the dead zone (0.0625 of the way)
            for (int i = 0; i < 62; ++i) list.update(input, clock += 16, true);
            CHECK(list.cursor() == 59);
            stick(0.f);
            list.update(input, clock += 16, true);
            key(STICK_DOWN, true); // all the way: the same
            for (int i = 0; i < 62; ++i) list.update(input, clock += 16, true);
            CHECK(list.cursor() == 118);
            key(STICK_DOWN, false);
            list.update(input, clock += 16, true);
            // Pushed sideways with a drift down (raw 0.5: 0.375 of the way, under half the push): no rows. Only up and
            // down count here, and not by a sideways push that drifts (ui::stickAxes).
            sideways(1.f);
            stick(0.5f);
            for (int i = 0; i < 62; ++i) list.update(input, clock += 16, true);
            CHECK(list.cursor() == 118);
            sideways(0.f);
            stick(0.f);
            list.update(input, clock += 16, true);
            key(STICK_DOWN, true);
            took = 2.0 + secondsTo(last);
            key(STICK_DOWN, false);
            CHECK(took > 7.5 && took < 9.5);
        } else if (way == 1) {
            // DOWN held: exact first (a dozen in the first second and a half), then faster, then fastest
            // (kFastestEveryMs after kFastestAfterMs: fifty a second).
            used = 0;
            key(DOWN, true);
            for (int i = 0; i < 93; ++i) list.update(input, clock += 16, true); // 1.49 s
            const int slow = list.cursor();
            CHECK(slow >= 11 && slow <= 13 && used == slow);
            for (int i = 0; i < 125; ++i) list.update(input, clock += 16, true); // to 3.49 s
            const int faster = list.cursor() - slow;
            CHECK(faster >= 31 && faster <= 35);
            for (int i = 0; i < 62; ++i) list.update(input, clock += 16, true); // the next second
            const int fastest = list.cursor() - slow - faster;
            CHECK(fastest >= 46 && fastest <= 52 && SamplePicker::kFastestAfterMs == 3500 && SamplePicker::kFastestEveryMs == 20);
            took = 4.5 + secondsTo(last);
            key(DOWN, false);
            CHECK(took > 11.0 && took < 14.0);
            // Let go: the one it rests on goes on, once.
            used = 0;
            for (int i = 0; i < 10; ++i) list.update(input, clock += 16, true);
            CHECK(used == 1);
        } else if (way == 2) {
            // L1 held: page after page, at the list's pace. (It moved one page however long it was held.)
            key(STICK_DOWN, true);
            secondsTo(last);
            key(STICK_DOWN, false);
            key(L1, true);
            CHECK(list.cursor() == last - SamplePicker::kPage);
            took = secondsTo(0);
            key(L1, false);
            CHECK(took > 4.5 && took < 6.5);
            const int at = list.cursor();
            for (int i = 0; i < 30; ++i) list.update(input, clock += 16, true);
            CHECK(list.cursor() == at); // let go: it stops
        } else {
            // With no folders there is nowhere to carry to: R1 on a recording is a page at once, and held it
            // pages on. Nothing is carried and the top line never says so.
            key(R1, true);
            CHECK(list.cursor() == 1 + SamplePicker::kPage && list.carried().empty());
            took = secondsTo(last);
            CHECK(took > 4.5 && took < 6.5 && list.carried().empty() && list.said().empty());
            key(R1, false);
            CHECK(list.cursor() == last && list.said().empty());
            // ...and a direction with R1 held carries nothing there either.
            key(R1, true);
            key(UP, true);
            key(UP, false);
            CHECK(list.carried().empty());
            key(R1, false);
        }
        std::printf("    500 rows, %s: %.1f s\n", way == 0 ? "the stick all the way" : way == 1 ? "DOWN held" : way == 2 ? "L1 held (back up)" : "R1 held, no folders", took);
    }
    ui::gStickSpeed = stickWas;
}

// The guards the review found no test for (their mutants lived), on a list by itself with jobs that count.
void testTheGuards() {
    SamplePicker list;
    Input input;
    int removed = 0;
    std::vector<std::string> used;
    SamplePicker::Jobs jobs;
    jobs.use = [&](const std::string& name) { used.push_back(name); };
    jobs.remove = [&](const std::string&) { ++removed; return true; };
    jobs.move = [&](const std::string&, const std::string&) { return Job::Same; };
    Uint32 clock = 1000;
    const auto key = [&](SDL_Keycode code, bool down, bool seen = true) {
        SDL_Event event = {};
        event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        event.key.keysym.sym = code;
        ButtonEvent press;
        if (input.handle(event, press) && seen) list.onButton(press, true);
    };
    const auto frames = [&](int count) { for (int i = 0; i < count; ++i) list.update(input, clock += 16, true); };
    const std::vector<std::string> names = {"kicks/808", "kicks/909", "kicks/a", "kicks/b", "kicks/c", "kicks/d"};
    // B let go with the list not seeing it (another screen took the let-go): nothing is deleted, however long after.
    list.open(names, {"kicks", "void"}, "kicks/808", "TITLE", "FIRST", jobs);
    frames(1);
    key(B, true);
    frames(30);
    CHECK(list.deletePart() > 0.3f);
    key(B, false, false);
    frames(90);
    CHECK(removed == 0 && list.deletePart() == 0.f && list.count() == 6);
    key(B, true, false); // (and its let-go, seen: long after the press the list saw, so no tap; the list is opened again below)
    key(B, false);
    // R1 pressed while B's bar fills calls the delete off: the recording is carried, never deleted.
    list.open(names, {"kicks", "void"}, "kicks/808", "TITLE", "FIRST", jobs);
    frames(1);
    key(B, true);
    frames(30);
    key(R1, true);
    CHECK(list.deletePart() == 0.f);
    frames(125);
    CHECK(removed == 0 && list.deletePart() == 0.f && list.carried() == "kicks/808" && list.count() == 6);
    key(R1, false);
    CHECK(list.said() == "LEFT WHERE IT WAS" && removed == 0); // let go in its own folder: said, not a mystery
    key(B, false);
    // LEFT with a row still waiting to go on (the stick was moving fast): it never goes on, and neither does
    // the folder the cursor is then on.
    std::vector<std::string> many;
    for (int i = 0; i < 40; ++i) many.push_back("kicks/take " + std::to_string(10 + i));
    list.open(many, {"kicks", "void"}, many[0], "TITLE", "FIRST", jobs);
    frames(1);
    key(STICK_DOWN, true);
    frames(8);
    key(STICK_DOWN, false);
    const std::size_t before = used.size();
    CHECK(list.cursor() > 3 && list.under() && (used.empty() || used.back() != list.under()->name)); // moving fast: the one under the cursor is not on yet
    key(LEFT, true);
    key(LEFT, false);
    CHECK(list.depth() == 0 && list.under() && list.under()->kind == Kind::Folder);
    frames(20);
    CHECK(used.size() == before);
    // The program held up for three seconds with DOWN held: no burst of rows to catch up afterwards.
    key(RIGHT, true);
    key(RIGHT, false);
    key(L1, true);
    key(L1, false);
    key(DOWN, true);
    frames(30);
    const int at = list.cursor();
    list.update(input, clock += 3000, true);
    CHECK(list.cursor() >= at && list.cursor() <= at + 1);
    key(DOWN, false);
}

// A move whose songs could not be written says so: the file HAS moved, and a song still names the old place.
void testAMoveThatCouldNotBeSaved() {
    Card card;
    for (const char* dir : {"kicks", "void"}) card.folder(dir);
    card.wav("kicks/808", 3000);
    card.wav("kicks/909", 4000);
    card.wav("kicks/707", 2000);
    const std::string before = "apotheca-song 1\ntempo 97\ntrack drums\nsample 1 0 kicks/808\nsample 2 0 kicks/909\n";
    const std::string saved = card.songs + "/saved.song";
    CHECK(writeTextFile(saved, before));
    Rig rig(card);
    Session& session = rig.session();
    SamplePicker& list = rig.list();
    session.setLaneSample(0, 5, "kicks/808");
    CHECK(session.saveNow());
    const std::string openFile = card.songs + "/" + session.songName() + ".song";
    // A saved song that cannot be written (a folder where its new text would be written first: a full card's stand-in).
    mkdir((saved + ".part").c_str(), 0755);
    const int failedBefore = session.followFailures();
    CHECK(session.moveSample("kicks/808", "void/808") == Job::Moving);
    rig.settle();
    CHECK(session.followFailures() == failedBefore + 1); // found when its turn came
    CHECK(card.has("void/808.wav") && !card.has("kicks/808.wav") && rig.lane() == "void/808" && contents(saved) == before);
    CHECK(contents(openFile).find("void/808") != std::string::npos); // (the open song's own file was written)
    rmdir((saved + ".part").c_str());
    // One that names no recording moved is not counted, though it could not be written either.
    mkdir((saved + ".part").c_str(), 0755);
    CHECK(session.moveSample("kicks/707", "void/707") == Job::Moving && card.has("void/707.wav"));
    rig.settle();
    CHECK(session.followFailures() == failedBefore + 1);
    rmdir((saved + ".part").c_str());
    // The open song's own file not written: the same answer. Through the list: it says so, and shows the recording where it now is.
    mkdir((openFile + ".part").c_str(), 0755);
    rig.frames(1);
    rig.tap(A);
    CHECK(list.isOpen() && list.folderName() == "void" && rig.on(Kind::Recording, "void/808"));
    rig.key(R1, true);
    rig.tap(LEFT);
    CHECK(rig.goTo(Kind::Folder, "kicks") && list.carryTo() == "kicks");
    rig.key(R1, false);
    CHECK(list.said() == "MOVED, BUT A SONG COULD NOT BE SAVED WITH ITS NEW PLACE");
    {
        // The longest thing the top line says fits it whole, beside the longest count (at LARGE; held there at XL).
        Canvas canvas;
        CHECK(canvas.ok);
        if (canvas.ok) CHECK(canvas.fonts->small.width(list.said().c_str()) <= SamplePicker::kW - 24.f - canvas.fonts->small.width("1000 OF 1000") - 12.f);
    }
    CHECK(card.has("kicks/808.wav") && !card.has("void/808.wav") && rig.lane() == "kicks/808" && rig.on(Kind::Folder, "kicks", 2));
    CHECK(contents(openFile).find("void/808") != std::string::npos && !session.saveNow());
    rmdir((openFile + ".part").c_str());
    CHECK(session.saveNow() && contents(openFile).find("kicks/808") != std::string::npos); // with room again the autosave follows
    rig.tap(B);
}

// What is on the card but cannot be a name or a folder is not listed; the columns beside the cursor's are
// not worked out again every frame; and while a folder's name is typed the tabs are the list's too.
void testTheRest() {
    Card card;
    for (const char* dir : {"kicks", "drums", "drums/snares", "bad..one", "kicks/bad..two"}) card.folder(dir);
    card.wav("kicks/808", 3000);
    card.wav("drums/snares/rim", 2000);
    card.wav("tom", 2000);
    const std::string longest(63, 'k'), over(64, 'x');
    card.wav(longest, 1000);
    card.wav(over, 1000); // too long to be a name: resting on it put a cut name on the lane, which is no file
    card.wav("kicks/" + std::string(60, 'y'), 1000);
    Rig rig(card);
    Session& session = rig.session();
    SamplePicker& list = rig.list();
    CHECK(session.sampleNames() == std::vector<std::string>({longest, "tom", "drums/snares/rim", "kicks/808"}));
    CHECK(session.sampleFolders() == std::vector<std::string>({"drums", "drums/snares", "kicks"}));
    Canvas canvas;
    CHECK(canvas.ok);
    if (!canvas.ok) return;
    rig.tap(A);
    CHECK(list.depth() == 0 && list.count() == 5); // the first row, UNSORTED, two folders, + NEW FOLDER
    // Drawn again and again, at rest: no column's rows are made again (they were, two columns, every frame).
    for (const char* place : {"drums", "kicks"}) {
        CHECK(rig.goTo(Kind::Folder, place));
        rig.app.draw(canvas.r, *canvas.fonts);
        const int made = list.rowsMade();
        for (int i = 0; i < 5; ++i) rig.frames(1), rig.app.draw(canvas.r, *canvas.fonts);
        CHECK(list.rowsMade() == made);
        rig.tap(RIGHT);
        rig.app.draw(canvas.r, *canvas.fonts);
        const int inside = list.rowsMade();
        CHECK(inside > made);
        for (int i = 0; i < 5; ++i) rig.frames(1), rig.app.draw(canvas.r, *canvas.fonts);
        CHECK(list.rowsMade() == inside);
        rig.tap(LEFT);
    }
    // ...and they are made again when the card changes: a recording carried out of KICKS, and the column beside says so.
    CHECK(rig.goTo(Kind::Folder, "kicks") && rig.on(Kind::Folder, "kicks", 1));
    rig.tap(RIGHT);
    rig.key(R1, true);
    rig.tap(LEFT);
    CHECK(rig.goTo(Kind::Folder, "drums"));
    rig.app.draw(canvas.r, *canvas.fonts);
    rig.key(R1, false);
    CHECK(list.said() == "MOVED TO DRUMS" && rig.on(Kind::Folder, "drums", 2));
    const int moved = list.rowsMade();
    rig.app.draw(canvas.r, *canvas.fonts);
    CHECK(list.rowsMade() == moved + 1); // DRUMS' rows, in the column beside: the one more recording in it
    CHECK(list.rowsAt(1, "drums").size() == 3 && list.rowsAt(0, "")[3].count == 0);

    // A name being typed: R2 and L2 do not change the tab, nor does MENU's help come up over the keys.
    CHECK(rig.goTo(Kind::NewFolder, ""));
    rig.tap(A);
    rig.type("AB");
    CHECK(list.typing() && session.view == View::Device);
    rig.tap(SDLK_2);
    rig.tap(SDLK_1);
    rig.tap(SDLK_1);
    CHECK(session.view == View::Device && list.typing() && list.typed() == "AB");
    rig.tap(Y, 2);
    rig.tap(B);
    CHECK(!list.typing() && list.isOpen());
    rig.tap(SDLK_2); // (and with no name being typed they are the tabs, as ever: INST, then SET)
    CHECK(session.view == View::Settings);
    rig.tap(SDLK_1);
    CHECK(session.view == View::Device);

    // The SAMPLER's list: START while a name is typed keeps the name, and does not start the song.
    CHECK(session.addTrack(TrackKind::Sampler));
    rig.app.project().track = 1;
    rig.frames(2);
    rig.app.sampler().goTo(0);
    CHECK(rig.app.project().current().kind == TrackKind::Sampler);
    rig.tap(A);
    SamplePicker& other = rig.app.sampler().picker();
    CHECK(other.isOpen());
    rig.tap(L1, 3);
    for (int i = 0; i < other.count() && !(other.under() && other.under()->kind == Kind::NewFolder); ++i) rig.tap(DOWN);
    rig.tap(A);
    CHECK(other.typing());
    rig.type("ZZ");
    rig.tap(START);
    rig.frames(2);
    CHECK(!other.typing() && !rig.app.project().playing && exists(card.samples + "/zz") && other.said() == "MADE ZZ");
    rig.tap(START); // (with no name being typed START plays, to hear a recording in the beat)
    rig.frames(2);
    CHECK(rig.app.project().playing);
    rig.tap(START);
    rig.tap(B);

    // CLOUD's list (A on SOURCE's RECORDING): L2 / R2 are the list's while a name is typed, as the others'.
    CHECK(session.addTrack(TrackKind::Cloud));
    rig.app.project().track = 2;
    rig.frames(2);
    rig.app.cloud().goTo(1, 0);
    rig.tap(A);
    SamplePicker& cloudList = rig.app.cloud().picker();
    CHECK(cloudList.isOpen());
    rig.tap(L1, 3);
    for (int i = 0; i < cloudList.count() && !(cloudList.under() && cloudList.under()->kind == Kind::NewFolder); ++i) rig.tap(DOWN);
    rig.tap(A);
    rig.type("CL");
    CHECK(cloudList.typing() && session.view == View::Device);
    rig.tap(SDLK_2);
    CHECK(session.view == View::Device);
    rig.tap(SDLK_1);
    CHECK(session.view == View::Device && cloudList.typing() && cloudList.typed() == "CL");
    rig.tap(Y, 2);
    rig.tap(B);
    CHECK(!cloudList.typing() && cloudList.isOpen());
    rig.tap(B);
}


// HOW LONG A CARRY'S LET-GO STOPS THE SCREEN (--measure; not run by ctest): a card of 40 songs
// with 10 revs each, one of them a big one, and every song naming the recording carried or none.
double msOf(const std::function<void()>& f) {
    const auto t0 = std::chrono::steady_clock::now();
    f();
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}
std::string songOf(int tracks, int scenes, bool names) {
    std::unique_ptr<Engine> engine(new Engine);
    App app(*engine);
    Session& session = app.session();
    const TrackKind kinds[4] = {TrackKind::Drums, TrackKind::Phazed, TrackKind::Jx3p, TrackKind::Fm6};
    for (int t = 1; t < tracks; ++t) session.addTrack(kinds[t % 4]);
    Project& p = app.project();
    for (int t = 0; t < tracks; ++t)
        for (int scene = 0; scene < scenes; ++scene) {
            for (int step = 0; step < kSteps; step += 2) p.tracks[t].drums[scene][0].level[step % kDrumLanes][step] = 0.8f;
            for (int n = 0; n < 12; ++n) p.tracks[t].notes[scene][0].notes[n] = NoteEvent{n, 48 + n, 1.f, 0.f, 0.8f};
            for (int i = 0; i < kSteps; ++i) p.tracks[t].automation[scene][t % 8][i] = 0.5f;
        }
    for (int lane = 0; lane < 8; ++lane) std::snprintf(p.tracks[0].laneSample[lane], 64, "%s", names && lane == 0 ? "kicks/808" : ("loose" + std::to_string(lane)).c_str());
    return songText(p);
}
void measure() {
    const std::string typical = songOf(4, 4, true), big = songOf(kNumTracks, 8, true), typicalNot = songOf(4, 4, false), bigNot = songOf(kNumTracks, 8, false);
    std::printf("a typical song %zu KB, the big one %zu KB\n", typical.size() / 1024, big.size() / 1024);
    for (int named = 0; named < 2; ++named) {
        Card card;
        card.folder("kicks");
        card.folder("drums");
        card.wav("kicks/808", 2000);
        std::size_t bytes = 0;
        for (int song = 0; song < 40; ++song) {
            const std::string& text = song == 0 ? (named ? big : bigNot) : (named ? typical : typicalNot);
            const std::string name = card.songs + "/song " + std::to_string(song);
            writeTextFile(name + ".song", text);
            for (int rev = 1; rev <= 10; ++rev) writeTextFile(name + "." + std::to_string(rev) + ".rev", text);
            bytes += 11 * text.size();
        }
        Rig rig(card);
        Session& session = rig.session();
        int behind = 0;
        const double first = msOf([&] { session.savedSongsFollow({{"kicks/808", "drums/808"}}, &behind); });
        const double back = msOf([&] { session.savedSongsFollow({{"drums/808", "kicks/808"}}, &behind); });
        std::printf("%s: 440 files, %.1f MB: all at once %.0f ms, and back %.0f ms\n", named ? "every song names it" : "no song names it", bytes / 1048576.0, first, back);
        // A few a frame: the let-go itself, and the frames after it.
        double worst = 0.0, all = 0.0;
        int frames = 0;
        const double letGo = msOf([&] { session.followLater({{"kicks/808", "drums/808"}}); });
        while (session.following()) {
            const double f = msOf([&] { rig.frames(1); });
            worst = std::max(worst, f), all += f, ++frames;
        }
        std::printf("  a few a frame: the let-go %.1f ms, then %d frames, the longest %.1f ms, %.0f ms in all\n", letGo, frames, worst, all);
    }
}

// THE SAVED SONGS FOLLOW A MOVE A FEW FILES A FRAME (owner, 2026-11-15: the let-go of a carry froze
// the screen while every saved song and rev was read and written). What is owed is written down
// before any song is touched, a program stopped part-way finishes it the next time it starts,
// before a song is opened, and nothing is renamed twice.
void testSpreadOverFrames() {
    Card card;
    for (const char* dir : {"kicks", "void"}) card.folder(dir);
    card.wav("kicks/808", 3000);
    const std::string names = "apotheca-song 1\ntempo 97\ntrack drums\nsample 1 0 kicks/808\nsample 2 0 kicks/8080\ntrack sampler\nsound kicks/808\n";
    const std::string other = "apotheca-song 1\ntempo 120\ntrack drums\nsample 1 0 snare\n";
    std::string moved = names, back = names;
    moved.replace(moved.find("sample 1 0 kicks/808"), 20, "sample 1 0 void/808");
    moved.replace(moved.find("sound kicks/808"), 15, "sound void/808");
    // Twenty songs that name it, each with two revs, and ten that do not.
    std::vector<std::string> naming, plain;
    for (int i = 0; i < 20; ++i) {
        const std::string base = card.songs + "/song " + std::to_string(i);
        for (const std::string& file : {base + ".song", base + ".1.rev", base + ".2.rev"}) {
            CHECK(writeTextFile(file, names));
            naming.push_back(file);
        }
    }
    for (int i = 0; i < 10; ++i) {
        plain.push_back(card.songs + "/zz other " + std::to_string(i) + ".song"); // (after the others: the frames' count below is exact)
        CHECK(writeTextFile(plain.back(), other));
    }
    const std::string owed = card.songs + "/" + Session::kOwedFile;
    const auto count = [&](const std::string& text) {
        int n = 0;
        for (const std::string& file : naming) n += contents(file) == text;
        return n;
    };
    {
        Rig rig(card);
        Session& session = rig.session();
        // Let go: the file has moved, nothing saved is touched yet, and what is owed is on the card.
        CHECK(session.moveSample("kicks/808", "void/808") == Job::Moving && card.has("void/808.wav") && session.following());
        CHECK(count(names) == 60 && contents(owed) == "apotheca-owed 1\njob\nkicks/808\tvoid/808\n");
        // A frame writes one file at most.
        rig.frames(1);
        CHECK(count(moved) == 1);
        rig.frames(9);
        CHECK(count(moved) == 10 && session.following());
        // Carried back before they are done: owed in order, both.
        CHECK(session.moveSample("void/808", "kicks/808") == Job::Moving);
        CHECK(contents(owed) == "apotheca-owed 1\njob\nkicks/808\tvoid/808\njob\nvoid/808\tkicks/808\n");
        rig.frames(30);
        CHECK(count(moved) == 40 && count(names) == 20); // the first batch through 40 of 60
        // ...and the handheld is switched off here.
    }
    CHECK(exists(owed));
    {
        // Started again: finished before any song is opened, in order (back where it was), and the list gone.
        Rig rig(card);
        CHECK(!rig.session().following() && !exists(owed) && count(names) == 60);
        for (const std::string& file : plain) CHECK(contents(file) == other);
        // A song that is not a song's text, or an owed file that is not one, is let be.
    }
    // The whole way, with nothing in between: byte for byte, the songs that do not name it never written.
    {
        std::vector<ino_t> ids;
        for (const std::string& file : plain) {
            struct stat info;
            lstat(file.c_str(), &info);
            ids.push_back(info.st_ino);
        }
        Rig rig(card);
        Session& session = rig.session();
        SamplePicker& list = rig.list();
        session.setLaneSample(0, 5, "kicks/808");
        rig.frames(1);
        rig.tap(A);
        CHECK(list.isOpen() && list.folderName() == "kicks" && rig.on(Kind::Recording, "kicks/808"));
        rig.key(R1, true);
        rig.tap(LEFT);
        CHECK(rig.goTo(Kind::Folder, "void"));
        rig.key(R1, false);
        CHECK(list.said() == "MOVING TO VOID..." && list.moving());
        const int took = rig.settle();
        CHECK(took >= 60 && took <= 62); // one written a frame: 60, and the ten plain ones read beside them
        rig.frames(1);
        CHECK(list.said() == "MOVED TO VOID" && count(moved) == 60 && !exists(owed));
        for (std::size_t i = 0; i < plain.size(); ++i) {
            struct stat info;
            lstat(plain[i].c_str(), &info);
            CHECK(contents(plain[i]) == other && info.st_ino == ids[i]);
        }
        // One that cannot be written (a full card's stand-in): said when its turn has come.
        const std::string blocked = card.songs + "/song 7.song.part";
        mkdir(blocked.c_str(), 0755);
        rig.tap(RIGHT);
        CHECK(list.folderName() == "void" && rig.on(Kind::Recording, "void/808"));
        rig.key(R1, true);
        rig.tap(LEFT);
        CHECK(rig.goTo(Kind::Folder, "kicks"));
        rig.key(R1, false);
        CHECK(list.said() == "MOVING TO KICKS...");
        rig.settle();
        rig.frames(1);
        CHECK(list.said() == "MOVED, BUT A SONG COULD NOT BE SAVED WITH ITS NEW PLACE" && count(names) == 59);
        rmdir(blocked.c_str());
        CHECK(session.moveSample("kicks/808", "void/808") == Job::Moving);
        rig.settle();
        CHECK(count(moved) == 60);
        // A song opened part-way has followed: what is owed is finished first.
        CHECK(session.moveSample("void/808", "kicks/808") == Job::Moving);
        rig.frames(2);
        CHECK(count(names) == 2 && session.openSong("song 19") && !session.following() && count(names) == 60 && !exists(owed));
        CHECK(std::string(rig.app.project().tracks[0].laneSample[0]) == "kicks/808");
        // The open song renamed part-way: its revs (on the list by their old names) have followed first.
        CHECK(session.moveSample("kicks/808", "void/808") == Job::Moving);
        rig.frames(1);
        const std::string renamed = session.renameSong();
        CHECK(renamed != "song 19" && !session.following() && contents(card.songs + "/" + renamed + ".1.rev") == moved && contents(card.songs + "/" + renamed + ".2.rev") == moved);
        for (int rev : {1, 2}) CHECK(std::rename((card.songs + "/" + renamed + "." + std::to_string(rev) + ".rev").c_str(), (card.songs + "/song 19." + std::to_string(rev) + ".rev").c_str()) == 0);
        CHECK(session.moveSample("void/808", "kicks/808") == Job::Moving);
        rig.settle();
        CHECK(count(names) == 59); // (song 19.song itself is gone: renamed with the open song)
        // A rev opened part-way, and a song deleted part-way, have followed first. (A second 808
        // elsewhere, so a rev still naming the old place would not be mended by its base name.)
        card.folder("other");
        card.wav("other/808", 1000);
        CHECK(session.saveRev() == 1);
        CHECK(session.moveSample("kicks/808", "void/808") == Job::Moving);
        CHECK(session.openRev(1) && !session.following() && std::string(rig.app.project().tracks[0].laneSample[0]) == "void/808");
        CHECK(session.moveSample("void/808", "kicks/808") == Job::Moving);
        CHECK(session.deleteSong("song 3") && !session.following() && contents(card.songs + "/deleted/song 3.song") == names);
        for (const char* file : {"/song 3.song", "/song 3.1.rev", "/song 3.2.rev"}) CHECK(contents(card.songs + "/deleted" + file) == names && writeTextFile(card.songs + file, names));
        for (int rev : session.revs()) std::remove((card.songs + "/" + renamed + "." + std::to_string(rev) + ".rev").c_str()); // (the open song's own, as the others were)
        CHECK(count(names) == 59);
        // Where what is owed cannot be written down, it is done at once, as before.
        mkdir((owed + ".part").c_str(), 0755);
        CHECK(session.moveSample("kicks/808", "void/808") == Job::Done && !session.following() && count(moved) == 59 && !exists(owed));
        rmdir((owed + ".part").c_str());
    }
    // An owed file in another hand's words is let be (not read, and not deleted).
    CHECK(writeTextFile(owed, "something else\njob\nvoid/808\tkicks/808\n"));
    {
        Rig rig(card);
        CHECK(count(moved) == 59 && exists(owed));
    }
}

// ---- multisample folders (job 2) ----

// A card with sets to pick: a 12-note folder two deep, a 2-note layered one, a 30-note one
// (past the 24-note cap), an un-noted one, and two loose noted files.
void multisampleCard(Card& card) {
    card.folder("multisamples");
    card.folder("multisamples/jupipoly");
    for (const char* note : {"C3", "C#3", "D3", "D#3", "E3", "F3", "F#3", "G3", "G#3", "A3", "A#3", "B3"})
        card.wav(std::string("multisamples/jupipoly/Jupi ") + note, 480);
    card.folder("ep");
    for (const char* name : {"EP C4", "EP C4 soft", "EP C4 loud", "EP D4"}) card.wav(std::string("ep/") + name, 480);
    card.folder("big");
    const char* names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    for (int i = 0; i < 30; ++i) {
        const int note = 36 + i;
        card.wav("big/N" + std::to_string(i) + " " + names[note % 12] + std::to_string(note / 12 - 1), 240);
    }
    card.folder("kicks");
    card.wav("kicks/808", 480);
    card.wav("kicks/909", 480);
    card.folder("lone");
    card.wav("lone/Only C4", 480); // one noted file, nothing beside it: no set
    card.wav("Solo C4", 480);
    card.wav("Solo G4", 480);
}

struct SRig {
    std::unique_ptr<Engine> engine{new Engine};
    Input input;
    App app{*engine};
    Uint32 clock = 1000;

    explicit SRig(const Card& card) {
        app.session().useSampleFolder(card.samples);
        app.session().useSongFolder(card.songs, 3);
        CHECK(app.session().addTrack(TrackKind::Sampler));
        app.project().track = 1;
        app.session().view = View::Device;
        app.sampler().goTo(0);
        frames(1);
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
    SamplePicker& list() { return app.sampler().picker(); }
    Session& session() { return app.session(); }
    std::string sample() { return app.project().tracks[1].sample; }
    void loaded() {
        // By the clock, not by a count of frames: a frame here does not wait, and a busy desk took longer to
        // read a set's twelve files than 600 frames took to run (picker failed so, now and then, in a full run).
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        while (session().trackLoading(1) && std::chrono::steady_clock::now() < until) {
            frames(1);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    bool goTo(Kind kind, const std::string& name) {
        tap(L1, 20);
        for (int i = 0; i < list().count(); ++i, tap(DOWN))
            if (list().under() && list().under()->kind == kind && list().under()->name == name) return true;
        return false;
    }
    bool hintsFit(Canvas& canvas, Fonts& fonts) {
        app.draw(canvas.r, fonts);
        if (ui::gHintsOver != 0.f) std::printf("    the hints are %.0f pixels over\n", static_cast<double>(ui::gHintsOver));
        return ui::gHintsOver == 0.f;
    }
};

// Drawn just now, somewhere on the screen.
bool drawnHas(Canvas& canvas, App& app, Fonts& fonts, const char* words) {
    DrawLog log;
    gDrawLog = &log;
    app.draw(canvas.r, fonts);
    gDrawLog = nullptr;
    for (const DrawLog::Text& drawn : log.texts)
        if (drawn.words.find(words) != std::string::npos) return true;
    return false;
}

void testMultisampleMarks() {
    Card card;
    multisampleCard(card);
    SRig rig(card);
    SamplePicker& list = rig.list();
    rig.tap(A);
    CHECK(list.isOpen());
    const SamplePicker::FolderSet* jupi = list.folderSet("multisamples/jupipoly");
    CHECK(jupi && jupi->plan.notes.size() == 12 && jupi->from == "multisamples/jupipoly/Jupi B3"); // B3: nearest middle C
    const SamplePicker::FolderSet* ep = list.folderSet("ep");
    CHECK(ep && ep->plan.notes.size() == 2 && ep->from == "ep/EP C4");
    if (ep) {
        int layers = 0;
        for (const std::vector<Session::ZoneCandidate>& note : ep->plan.notes)
            layers = static_cast<int>(note.size()) > layers ? static_cast<int>(note.size()) : layers;
        CHECK(layers == 3);
    }
    const SamplePicker::FolderSet* big = list.folderSet("big");
    CHECK(big && big->plan.notes.size() == 24); // the cap, the 24 nearest middle C itself
    if (big) CHECK(big->from == "big/N24 C4");
    CHECK(list.folderSet("kicks") == nullptr);
    CHECK(list.folderSet("lone") == nullptr);         // one noted file, nothing beside it
    CHECK(list.folderSet("multisamples") == nullptr); // its notes are in the folder below, none beside
    CHECK(list.folderSet("") == nullptr);             // UNSORTED is never a set
    Canvas canvas;
    CHECK(canvas.ok);
    if (!canvas.ok) return;
    CHECK(drawnHas(canvas, rig.app, *canvas.fonts, "2 NOTES, 3 LAYERS"));
    CHECK(drawnHas(canvas, rig.app, *canvas.fonts, "24 NOTES"));
    CHECK(rig.goTo(Kind::Folder, "multisamples"));
    rig.tap(RIGHT); // in: the set two deep is marked where it sits
    CHECK(drawnHas(canvas, rig.app, *canvas.fonts, "12 NOTES"));
}

void testMultisamplePick() {
    Card card;
    multisampleCard(card);
    SRig rig(card);
    SamplePicker& list = rig.list();
    rig.tap(A);
    CHECK(rig.goTo(Kind::Folder, "multisamples"));
    rig.tap(RIGHT);
    CHECK(list.depth() == 1);
    CHECK(rig.goTo(Kind::Folder, "multisamples/jupipoly"));
    Canvas canvas;
    CHECK(canvas.ok);
    if (!canvas.ok) return;
    CHECK(drawnHas(canvas, rig.app, *canvas.fonts, "MULTISAMPLE"));
    CHECK(drawnHas(canvas, rig.app, *canvas.fonts, "12 NOTES"));
    CHECK(drawnHas(canvas, rig.app, *canvas.fonts, "12 FILES PLAY"));
    rig.tap(A); // the set whole, in one press
    CHECK(!list.isOpen());
    CHECK(rig.sample() == "multisamples/jupipoly/Jupi B3");
    rig.loaded();
    CHECK(!rig.session().trackLoading(1));
    CHECK(rig.session().trackSound(1).zones == 12);
    // RIGHT still goes in: one file kept from inside the set. (It reopens inside the
    // set just picked: out twice to SAMPLES first.)
    rig.tap(A);
    CHECK(list.depth() == 2);
    rig.tap(LEFT);
    rig.tap(LEFT);
    CHECK(rig.goTo(Kind::Folder, "multisamples"));
    rig.tap(RIGHT);
    CHECK(rig.goTo(Kind::Folder, "multisamples/jupipoly"));
    rig.tap(RIGHT);
    CHECK(list.depth() == 2);
    CHECK(rig.goTo(Kind::Recording, "multisamples/jupipoly/Jupi C3"));
    rig.tap(A);
    CHECK(!list.isOpen() && rig.sample() == "multisamples/jupipoly/Jupi C3");
    rig.loaded();
    CHECK(rig.session().trackSound(1).zones == 12); // twelve notes, whichever one is picked
    // A layered set: every layer plays.
    rig.tap(A);
    rig.tap(LEFT);
    rig.tap(LEFT);
    CHECK(rig.goTo(Kind::Folder, "ep"));
    rig.tap(A);
    CHECK(!list.isOpen() && rig.sample() == "ep/EP C4");
    rig.loaded();
    CHECK(rig.session().trackSound(1).zones == 4);
}

void testPartOf() {
    Card card;
    multisampleCard(card);
    SRig rig(card);
    SamplePicker& list = rig.list();
    Canvas canvas;
    CHECK(canvas.ok);
    if (!canvas.ok) return;
    rig.tap(A);
    CHECK(rig.goTo(Kind::Folder, "multisamples"));
    rig.tap(RIGHT);
    CHECK(rig.goTo(Kind::Folder, "multisamples/jupipoly"));
    rig.tap(RIGHT);
    CHECK(rig.goTo(Kind::Recording, "multisamples/jupipoly/Jupi C3"));
    CHECK(drawnHas(canvas, rig.app, *canvas.fonts, "PART OF 12 NOTES"));
    // A file with no note says nothing of sets.
    rig.tap(LEFT);
    rig.tap(LEFT);
    CHECK(rig.goTo(Kind::Folder, "kicks"));
    rig.tap(RIGHT);
    CHECK(rig.goTo(Kind::Recording, "kicks/808"));
    CHECK(!drawnHas(canvas, rig.app, *canvas.fonts, "PART OF"));
    // Loose noted files are a set too.
    rig.tap(LEFT);
    CHECK(rig.goTo(Kind::Folder, ""));
    rig.tap(RIGHT);
    CHECK(rig.goTo(Kind::Recording, "Solo C4"));
    CHECK(drawnHas(canvas, rig.app, *canvas.fonts, "PART OF 2 NOTES"));
    // One noted file, nothing beside it: it plays alone, and says nothing of sets.
    rig.tap(LEFT);
    CHECK(rig.goTo(Kind::Folder, "lone"));
    rig.tap(RIGHT);
    CHECK(rig.goTo(Kind::Recording, "lone/Only C4"));
    CHECK(!drawnHas(canvas, rig.app, *canvas.fonts, "PART OF"));
}

void testMultisampleHints() {
    Card card;
    multisampleCard(card);
    SRig rig(card);
    SamplePicker& list = rig.list();
    Canvas canvas;
    CHECK(canvas.ok);
    if (!canvas.ok) return;
    std::unique_ptr<Fonts> xl(new Fonts);
    xl->fixedSet = canvas.fonts.get();
    CHECK(xl->load(canvas.r, loadFontFile(), kTextXl));
    rig.tap(A);
    CHECK(rig.goTo(Kind::Folder, "multisamples"));
    rig.tap(RIGHT);
    CHECK(rig.goTo(Kind::Folder, "multisamples/jupipoly"));
    CHECK(list.isOpen() && rig.hintsFit(canvas, *canvas.fonts) && rig.hintsFit(canvas, *xl));
    // The bar itself: A picks the set.
    Canvas want;
    const auto barIs = [&](const ui::Hint* hints, int count) {
        canvas.clear();
        rig.app.draw(canvas.r, *canvas.fonts);
        want.clear();
        ui::hints(want.r, *want.fonts, hints, count);
        const int y = ui::kScreenH - ui::kHintsH;
        return canvas.part(0, y, ui::kScreenW, ui::kHintsH) == want.part(0, y, ui::kScreenW, ui::kHintsH);
    };
    const ui::Hint pick[] = {{"A", "pick it"}, {"B", "as it was"}, {"LEFT / RIGHT", "out, in"}, {"L1 / R1", "page"}};
    const ui::Hint open[] = {{"A", "open"}, {"B", "as it was"}, {"LEFT / RIGHT", "out, in"}, {"L1 / R1", "page"}};
    CHECK(barIs(pick, 4) && !barIs(open, 4));
    rig.tap(LEFT);
    CHECK(rig.goTo(Kind::Folder, "multisamples"));
    CHECK(barIs(open, 4) && rig.hintsFit(canvas, *canvas.fonts) && rig.hintsFit(canvas, *xl));
}

void testKitSeesNoSets() {
    Card card;
    multisampleCard(card);
    Rig rig(card);
    SamplePicker& list = rig.list();
    rig.tap(A);
    CHECK(list.isOpen());
    CHECK(list.folderSet("multisamples/jupipoly") == nullptr);
    CHECK(list.folderSet("ep") == nullptr);
    CHECK(rig.goTo(Kind::Folder, "multisamples"));
    rig.tap(A); // opens, as ever: a lane takes one recording
    CHECK(list.isOpen() && list.depth() == 1);
}

} // namespace

// A recording sent, deleted or moved over WiFi while the list is open: on the list (or off
// it) at once, the cursor kept where it was. Nothing is read again while the card stands still.
void testWifiChangesAppearAtOnce() {
    using Kind = SamplePicker::Kind;
    Card card;
    card.folder("kicks");
    card.wav("kicks/808", 2000);
    Rig rig(card);
    Session& session = rig.session();
    SamplePicker& list = rig.list();
    rig.tap(A); // the list, on lane 5's SOUND
    rig.frames(1);
    CHECK(list.isOpen());
    CHECK(rig.goTo(Kind::Folder, "kicks"));
    const int idle = list.rowsMade();
    rig.frames(10);
    CHECK(list.rowsMade() == idle); // still: nothing read again
    // Sent: into the folder showing, and a whole new folder with one in it. The card as the
    // page would leave it, the changes as the page would tell them (noteChange, as its thread does).
    card.wav("kicks/909", 100);
    card.folder("snares");
    card.wav("snares/909", 3000);
    session.transfer().noteChange("", "kicks/909.wav");
    session.transfer().noteChange("", "snares/909.wav");
    rig.frames(2);
    CHECK(list.rowsMade() > idle);
    CHECK(rig.on(Kind::Folder, "kicks", 2)); // the cursor kept, the count up
    bool snares = false;
    for (const SamplePicker::Row& row : list.rows())
        if (row.kind == Kind::Folder && row.name == "snares" && row.count == 1) snares = true;
    CHECK(snares);
    // Deleted: off the list, the cursor kept.
    CHECK(std::remove((card.samples + "/kicks/808.wav").c_str()) == 0);
    session.transfer().noteChange("kicks/808.wav", "");
    rig.frames(2);
    CHECK(rig.on(Kind::Folder, "kicks", 1));
    // Moved: there under its new name.
    CHECK(std::rename((card.samples + "/kicks/909.wav").c_str(), (card.samples + "/kicks/707.wav").c_str()) == 0);
    session.transfer().noteChange("kicks/909.wav", "kicks/707.wav");
    rig.frames(2);
    rig.tap(A); // into kicks
    rig.frames(1);
    bool moved = false, gone = true;
    for (const SamplePicker::Row& row : list.rows()) {
        if (row.kind == Kind::Recording && row.name == "kicks/707") moved = true;
        if (row.kind == Kind::Recording && row.name == "kicks/909") gone = false;
    }
    CHECK(moved && gone);
    // The row under the cursor deleted: the cursor where rows still are.
    CHECK(std::remove((card.samples + "/kicks/707.wav").c_str()) == 0);
    session.transfer().noteChange("kicks/707.wav", "");
    rig.frames(2);
    CHECK(list.count() == 1 && list.under() && list.under()->kind == Kind::NewFolder);
    // A rescan in the middle of hold-B calls the delete off: the recording WiFi took is not
    // replaced by whatever slid under the cursor, and letting go is no tap (audit #5).
    card.wav("snares/606", 100);
    session.transfer().noteChange("", "snares/606.wav");
    rig.frames(2);
    rig.tap(LEFT);
    rig.frames(1);
    CHECK(rig.goTo(Kind::Folder, "snares"));
    rig.tap(A);
    rig.frames(1);
    for (int i = 0; i < 3 && !(list.under() && list.under()->kind == Kind::Recording && list.under()->name == "snares/606"); ++i) rig.tap(DOWN);
    CHECK(list.under() && list.under()->name == "snares/606");
    rig.key(B, true);
    rig.frames(30);
    CHECK(list.deletePart() > 0.3f);
    CHECK(std::remove((card.samples + "/snares/606.wav").c_str()) == 0);
    session.transfer().noteChange("snares/606.wav", "");
    rig.frames(2); // rescan: the hold is called off (snares/909 slid under the cursor)
    CHECK(list.deletePart() == 0.f && list.isOpen());
    rig.frames(70); // held past the second all the same: nothing goes
    CHECK(exists(card.samples + "/snares/909.wav") && list.isOpen());
    rig.key(B, false);
    CHECK(list.isOpen()); // swallowed, not B's tap (which closes)
}

// A carry where the card will not rename, through the list: copied off the screen's thread. Until the
// copy ends the list shows it where it was and says MOVING TO; then the list, the lane and the saved
// song follow, as a carry that renamed does (review 2026-11-23: the copy held the screen).
void testCarryingTheLongWay() {
    Card card;
    card.folder("kicks");
    card.wav("tom", 48000 * 4);
    Rig rig(card);
    Session& session = rig.session();
    SamplePicker& list = rig.list();
    session.setLaneSample(0, 5, "tom");
    session.saveNow();
    rig.frames(1);
    rig.tap(A);
    CHECK(list.isOpen() && rig.on(Kind::Recording, "tom"));
    Transfer::renameBroken = true;
    rig.key(R1, true);
    rig.frames(25);
    CHECK(list.carried() == "tom");
    rig.tap(LEFT); // (out of UNSORTED, to the folders)
    CHECK(rig.goTo(Kind::Folder, "kicks"));
    rig.key(R1, false);
    const bool waited = session.carryCopying();
    CHECK(list.copying() || !waited);
    if (waited) CHECK(list.said() == "MOVING TO KICKS..." && rig.lane() == "tom" && card.has("tom.wav"));
    rig.copied();
    rig.frames(1);
    Transfer::renameBroken = false;
    rig.settle();
    rig.frames(1);
    CHECK(!list.copying() && card.has("kicks/tom.wav") && !card.has("tom.wav") && rig.lane() == "kicks/tom");
    CHECK(list.said() == "MOVED TO KICKS");
    rig.tap(B);
}

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--measure") {
        measure();
        return 0;
    }
    testMakingAFolder();
    testCarrying();
    testCarryingTheLongWay();
    testTheListByItself();
    testDeletingAnEmptyFolder();
    testTheHintsFit();
    testBigMoves();
    testTheGuards();
    testBIsATapAndTheEmptyList();
    testTheEmptyListCatchesAndRecords();
    testAMoveThatCouldNotBeSaved();
    testSpreadOverFrames();
    testTheRest();
    testWifiChangesAppearAtOnce();
    testMultisampleMarks();
    testMultisamplePick();
    testPartOf();
    testMultisampleHints();
    testKitSeesNoSets();
    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("picker tests passed\n");
    return 0;
}
