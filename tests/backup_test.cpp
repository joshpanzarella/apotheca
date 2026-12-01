// BACK UP's tar writer (app/backup.hpp; docs/plans/backup-restore-plan.md, batch 1): a made-up apotheca
// folder walked by the page's own rules (backupParts), written as a tar, and read back by the desk's
// own `tar -x` (and bsdtar's, where it is installed: the reader of macOS and Windows 11), every byte
// compared. Long and UTF-8 names, empty folders, what is left out, a file that grows, shrinks or goes
// while it is sent, the one buffer (no allocation the size of a file), the lock let go once a song is
// open, and the callback or `stop` ending it. backup_test NAME... runs just those.

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <new>
#include <string>
#include <thread>
#include <vector>

#include "backup.hpp"
#include "song_file.hpp"
#include "temp_folder.hpp"
#include "transfer.hpp"

using namespace apotheca;

// ---- every allocation counted, the largest kept (THE MEMORY GUARD's pin) -----------------------------
static std::atomic<bool> gCounting{false};
static std::atomic<std::size_t> gLargest{0}, gAllocated{0};
static void noteAllocation(std::size_t n) {
    if (!gCounting.load()) return;
    gAllocated += n;
    std::size_t was = gLargest.load();
    while (n > was && !gLargest.compare_exchange_weak(was, n)) {}
}
void* operator new(std::size_t n) {
    noteAllocation(n);
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) {
    noteAllocation(n);
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

static int failures = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);    \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

namespace {

std::string bytesOf(std::size_t n, unsigned seed) {
    std::string s(n, '\0');
    unsigned x = seed * 2654435761u + 1;
    for (char& c : s) x = x * 1664525u + 1013904223u, c = static_cast<char>(x >> 24);
    return s;
}

void put(const std::string& path, const std::string& bytes) {
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) {
        std::printf("could not write %s\n", path.c_str());
        std::exit(1);
    }
    std::fwrite(bytes.data(), 1, bytes.size(), f);
    std::fclose(f);
}

std::string get(const std::string& path, bool* there = nullptr) {
    std::string out;
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (there) *there = f != nullptr;
    if (!f) return out;
    char block[65536];
    std::size_t n;
    while ((n = std::fread(block, 1, sizeof block, f)) > 0) out.append(block, n);
    std::fclose(f);
    return out;
}

bool isFolder(const std::string& path) {
    struct stat info;
    return lstat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
}
bool isThere(const std::string& path) {
    struct stat info;
    return lstat(path.c_str(), &info) == 0;
}

std::string quote(const std::string& s) {
    std::string q = "'";
    for (char c : s) q += c == '\'' ? std::string("'\\''") : std::string(1, c);
    return q + "'";
}

int run(const std::string& command) {
    const int status = std::system(command.c_str());
    return status;
}

// The made-up card: an apotheca folder with every kind in it, and what must be left out.
struct Card {
    std::string root, samples, songs, presets, chords, bounces;
    std::vector<std::pair<std::string, std::string>> in; // path in the backup, bytes
};

// 24 letters (the most a folder takes) twice, and a 30-letter file: past ustar's 100 bytes with the
// backup's own folders before it. And a name in more than plain ASCII.
const std::string kLongOuter = "ABCDEFGHIJKLMNOPQRSTUVWX", kLongInner = "abcdefghijklmnopqrstuvwx", kLongFile = "a long recording name here 01";
const std::string kUtf8 = "Caf\xC3\xA9 \xC3\xBCn\xC3\xAF \xE2\x99\xAA";

Card makeCard(const char* name) {
    Card c;
    c.root = tempFolder(name);
    c.samples = c.root + "/samples", c.songs = c.root + "/songs", c.presets = c.root + "/presets", c.chords = c.root + "/chords", c.bounces = c.root + "/bounces";
    for (const std::string& f : {c.samples, c.songs, c.presets, c.chords, c.bounces, c.root + "/logs"}) mkdir(f.c_str(), 0755);
    const auto file = [&](const std::string& inBackup, const std::string& onCard, std::size_t size, unsigned seed) {
        const std::string b = bytesOf(size, seed);
        put(onCard, b);
        if (!inBackup.empty()) c.in.push_back({inBackup, b});
    };
    // Recordings: loose, one and two folders down, a long name, a UTF-8 name, an empty folder at each level.
    file("samples/loose.wav", c.samples + "/loose.wav", 70001, 1);
    mkdir((c.samples + "/kicks").c_str(), 0755);
    file("samples/kicks/808.WAV", c.samples + "/kicks/808.WAV", 512, 2); // (a size exactly a block)
    mkdir((c.samples + "/drums").c_str(), 0755);
    mkdir((c.samples + "/drums/kicks").c_str(), 0755);
    file("samples/drums/kicks/deep.wav", c.samples + "/drums/kicks/deep.wav", 3, 3);
    mkdir((c.samples + "/" + kLongOuter).c_str(), 0755);
    mkdir((c.samples + "/" + kLongOuter + "/" + kLongInner).c_str(), 0755);
    // (the whole name, without .wav, must be 63 at most: 24 + 1 + 24 + 1 + 13)
    file("samples/" + kLongOuter + "/" + kLongInner + "/long name 01.wav", c.samples + "/" + kLongOuter + "/" + kLongInner + "/long name 01.wav", 1000, 4);
    file("samples/" + kUtf8 + ".wav", c.samples + "/" + kUtf8 + ".wav", 2000, 5);
    mkdir((c.samples + "/empty").c_str(), 0755);
    mkdir((c.samples + "/drums/empty inside").c_str(), 0755);
    mkdir((c.samples + "/frozen").c_str(), 0755);
    file("samples/frozen/BASS 1.wav", c.samples + "/frozen/BASS 1.wav", 9216, 6); // (18 blocks exactly)
    // Left out of the recordings.
    file("", c.samples + "/README.txt", 10, 7);                // not a recording
    file("", c.samples + "/.hidden.wav", 10, 8);               // hidden
    file("", c.samples + "/half.wav.part", 10, 9);             // half written
    mkdir((c.samples + "/drums/kicks/third").c_str(), 0755);    // a third level: not looked in
    file("", c.samples + "/drums/kicks/third/x.wav", 10, 10);
    mkdir((c.samples + "/.cache").c_str(), 0755);               // a hidden folder
    file("", c.samples + "/.cache/y.wav", 10, 11);
    if (symlink((c.root + "/logs").c_str(), (c.samples + "/linked").c_str()) != 0) std::printf("could not make a link\n"); // a link: never followed
    file("", c.samples + "/" + std::string(61, 'n') + ".wav", 10, 12); // a name past 60
    mkdir((c.samples + "/" + std::string(25, 'F')).c_str(), 0755);       // a folder's name past 24
    file("", c.samples + "/" + std::string(25, 'F') + "/in.wav", 10, 13);
    // Songs and revs; last.txt and the deleted folder are not songs.
    file("songs/Quiet Road.song", c.songs + "/Quiet Road.song", 4321, 20);
    file("songs/Quiet Road.1.rev", c.songs + "/Quiet Road.1.rev", 4000, 21);
    file("", c.songs + "/last.txt", 11, 22);
    mkdir((c.songs + "/deleted").c_str(), 0755);
    file("", c.songs + "/deleted/old.song", 100, 23);
    // Presets and kits; an old Twin preset is unlisted, so out.
    file("presets/MY PAD.phazed", c.presets + "/MY PAD.phazed", 300, 30);
    file("presets/BIG KEYS.jaxep", c.presets + "/BIG KEYS.jaxep", 300, 31);
    file("presets/kit 1.kit", c.presets + "/kit 1.kit", 300, 32);
    file("presets/LOOPS.sampler", c.presets + "/LOOPS.sampler", 300, 33);
    file("", c.presets + "/OLD.twin", 300, 34);
    // Chord packs: the player's own in; a shipped one's copy (as the card image puts there) out.
    file("chords/mine.json", c.chords + "/mine.json", 500, 40);
    put(c.chords + "/afterglow.json", get(std::string(APOTHECA_SOURCE_DIR) + "/assets/chords/afterglow.json"));
    // Settings beside the program; never controls.txt, the program, its updates, the logs.
    file("settings.txt", c.root + "/settings.txt", 200, 50);
    file("volume.txt", c.root + "/volume.txt", 5, 51);
    file("", c.root + "/controls.txt", 200, 52);
    file("", c.root + "/apotheca", 5000, 53);
    file("", c.root + "/apotheca.new", 5000, 54);
    file("", c.root + "/logs/crash.txt", 50, 55);
    // Bounces (only when asked for).
    file("bounces/Quiet Road take 1.wav", c.bounces + "/Quiet Road take 1.wav", 30000, 60);
    file("bounces/Quiet Road 261201-101500.mid", c.bounces + "/Quiet Road 261201-101500.mid", 300, 61);
    return c;
}

std::vector<backup::Part> partsOf(const Card& c, bool bounces, std::mutex* lock = nullptr) {
    return backupParts(c.songs, c.presets, c.chords, c.root, c.samples, bounces ? c.bounces : "", lock);
}

// The tar written to a file; its size checked against the promise.
backup::Sent writeTo(const std::string& path, const backup::Plan& plan, const std::string& said) {
    std::FILE* f = std::fopen(path.c_str(), "wb");
    const backup::Sent sent = backup::writeTar(plan, said, [f](const char* d, std::size_t n) { return std::fwrite(d, 1, n, f) == n; });
    std::fclose(f);
    return sent;
}

long long fileSize(const std::string& path) {
    struct stat info;
    return stat(path.c_str(), &info) == 0 ? static_cast<long long>(info.st_size) : -1;
}

std::vector<std::string> listed(const std::string& tool, const std::string& tar) {
    std::vector<std::string> names;
    if (FILE* p = popen((tool + " -tf " + quote(tar) + " 2>&1").c_str(), "r")) {
        char line[1024];
        while (std::fgets(line, sizeof line, p)) {
            std::string s = line;
            while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
            names.push_back(s);
        }
        pclose(p);
    }
    return names;
}

bool haveBsdtar() { return run("command -v bsdtar > /dev/null 2>&1") == 0; }

// ---- the tests ---------------------------------------------------------------------------------------

void testRoundTrip() {
    for (const bool bounces : {false, true}) {
        const Card c = makeCard("backup");
        const backup::Plan plan = backup::planBackup(partsOf(c, bounces));
        const std::string said = backup::backupText(plan, "1104", "2026-12-01", {});
        const std::string tar = c.root + "/out.tar";
        const backup::Sent sent = writeTo(tar, plan, said);
        CHECK(sent.whole);
        CHECK(sent.changed.empty());
        CHECK(static_cast<long long>(sent.bytes) == fileSize(tar));
        CHECK(static_cast<unsigned long long>(fileSize(tar)) == plan.tarBytes(said)); // the Content-Length kept
        CHECK(fileSize(tar) % 512 == 0);
        std::vector<std::string> tools = {"tar"};
        if (haveBsdtar()) tools.push_back("bsdtar");
        for (const std::string& tool : tools) {
            const std::vector<std::string> names = listed(tool, tar);
            CHECK(!names.empty() && names.front() == "apotheca-backup/BACKUP.txt");
            CHECK(!names.empty() && names.back() == "apotheca-backup/CHANGED.txt");
            // The recordings' own folder is an entry (so an empty one comes back too), and in name order.
            const auto at = [&](const std::string& n) { return std::find(names.begin(), names.end(), "apotheca-backup/" + n) - names.begin(); };
            CHECK(at("samples/") < static_cast<long>(names.size()));
            CHECK(at("songs/Quiet Road.1.rev") < at("songs/Quiet Road.song"));
            CHECK(at("presets/BIG KEYS.jaxep") < at("presets/LOOPS.sampler") && at("presets/LOOPS.sampler") < at("presets/MY PAD.phazed") && at("presets/MY PAD.phazed") < at("presets/kit 1.kit"));
            CHECK(at("samples/drums/") < at("samples/empty/") && at("samples/empty/") < at("samples/frozen/") && at("samples/frozen/") < at("samples/kicks/"));
            for (const std::string& n : names) CHECK(n.find("PaxHeader") == std::string::npos); // read as pax, not as files
            const std::string into = c.root + "/x-" + tool;
            mkdir(into.c_str(), 0755);
            CHECK(run(tool + " -xf " + quote(tar) + " -C " + quote(into)) == 0);
            const std::string top = into + "/apotheca-backup/";
            for (const auto& f : c.in) {
                if (!bounces && f.first.compare(0, 8, "bounces/") == 0) {
                    CHECK(!isThere(top + f.first));
                    continue;
                }
                bool there = false;
                const std::string back = get(top + f.first, &there);
                if (!there || back != f.second) std::printf("  (%s: %s)\n", tool.c_str(), f.first.c_str());
                CHECK(there && back == f.second);
            }
            // Empty folders kept, at both levels; the folders of the parts too.
            CHECK(isFolder(top + "samples/empty"));
            CHECK(isFolder(top + "samples/drums/empty inside"));
            CHECK(isFolder(top + "samples/" + kLongOuter + "/" + kLongInner));
            // Left out.
            for (const char* out : {"samples/README.txt", "samples/.hidden.wav", "samples/half.wav.part", "samples/drums/kicks/third", "samples/.cache", "samples/linked",
                                    "songs/last.txt", "songs/deleted", "presets/OLD.twin", "chords/afterglow.json", "controls.txt", "apotheca", "apotheca.new", "logs"})
                CHECK(!isThere(top + out));
            CHECK(!isThere(top + "samples/" + std::string(61, 'n') + ".wav"));
            CHECK(!isThere(top + "samples/" + std::string(25, 'F')));
            CHECK(get(top + "BACKUP.txt") == said);
            CHECK(get(top + "CHANGED.txt").size() == backup::kSaidBytes);
            CHECK(get(top + "CHANGED.txt").find("Nothing changed") == 0);
        }
        // The counts, kind by kind.
        const auto count = [&](const char* kind) {
            for (const backup::Count& k : plan.counts)
                if (k.kind == kind) return k.files;
            return 0;
        };
        CHECK(count("recordings") == 6);
        CHECK(count("songs") == 1 && count("revs") == 1);
        CHECK(count("presets") == 3 && count("kits") == 1);
        CHECK(count("chord packs") == 1);
        CHECK(count("settings") == 2);
        CHECK(count("bounces") == (bounces ? 2 : 0));
        CHECK(plan.items.front().path.compare(0, 6, "songs/") == 0); // the songs first, a moment after the save
        // BACKUP.txt names what was left out (not hidden or half-written files, not the program's own).
        CHECK(said.find("samples/README.txt") != std::string::npos);
        CHECK(said.find("OLD.twin") != std::string::npos);
        CHECK(said.find("samples/drums/kicks/third/") != std::string::npos);
        CHECK(said.find("samples/linked: a link") != std::string::npos);
        CHECK(said.find(".hidden") == std::string::npos && said.find(".part") == std::string::npos);
        CHECK(said.find("controls.txt:") == std::string::npos && said.find("afterglow") == std::string::npos);
        CHECK(said.find("Build 1104, made 2026-12-01") != std::string::npos);
    }
}

// Names past ustar's 100 bytes (none the page takes today; a rule may change), deep folders and UTF-8 in
// them, through tar and back.
void testLongNames() {
    const std::string root = tempFolder("backup-long");
    const std::string a = std::string(60, 'f') + " \xC3\xA9", b = std::string(70, 'g'), file = std::string(90, 'h') + ".wav";
    mkdir((root + "/in").c_str(), 0755);
    mkdir((root + "/in/" + a).c_str(), 0755);
    mkdir((root + "/in/" + a + "/" + b).c_str(), 0755);
    mkdir((root + "/in/" + a + "/" + b + "/empty " + std::string(80, 'e')).c_str(), 0755);
    const std::string bytes = bytesOf(5000, 77);
    put(root + "/in/" + a + "/" + b + "/" + file, bytes);
    backup::Part p;
    p.folder = root + "/in", p.as = "samples", p.depth = 3, p.folders = true;
    p.kindOf = [](const std::string&) { return std::string("recordings"); };
    const backup::Plan plan = backup::planBackup({p});
    const std::string tar = root + "/out.tar";
    CHECK(writeTo(tar, plan, "said").whole);
    CHECK(static_cast<unsigned long long>(fileSize(tar)) == plan.tarBytes("said"));
    std::vector<std::string> tools = {"tar"};
    if (haveBsdtar()) tools.push_back("bsdtar");
    for (const std::string& tool : tools) {
        const std::string into = root + "/x-" + tool;
        mkdir(into.c_str(), 0755);
        CHECK(run(tool + " -xf " + quote(tar) + " -C " + quote(into)) == 0);
        const std::string top = into + "/apotheca-backup/samples/" + a + "/" + b;
        CHECK(get(top + "/" + file) == bytes);
        CHECK(isFolder(top + "/empty " + std::string(80, 'e')));
    }
}

// The pax header is used for a long name and for a name past plain ASCII, and only then.
void testHeaders() {
    CHECK(backup::headerFor("samples/a.wav", 5, 0, false).size() == 512);
    // The longest recording the page takes is 91 bytes with the top folder (63 letters and ".wav"): one block.
    const std::string longest = "samples/" + kLongOuter + "/" + kLongInner + "/long name 012.wav";
    CHECK(16 + longest.size() == 91 && backup::headerFor(longest, 5, 0, false).size() == 512);
    CHECK(backup::headerFor("samples/" + kUtf8 + ".wav", 5, 0, false).size() == 512 * 3);
    // Exactly 100 bytes in all fits the field; 101 does not.
    const std::string at100 = std::string(100 - 16, 'a'); // "apotheca-backup/" is 16
    CHECK(backup::headerFor(at100, 5, 0, false).size() == 512);
    CHECK(backup::headerFor(at100 + "a", 5, 0, false).size() == 512 * 3);
    const std::string h = backup::headerFor("x.wav", 1234, 0, false);
    CHECK(h.compare(257, 6, std::string("ustar\0", 6)) == 0);
    CHECK(std::strtoull(h.substr(124, 11).c_str(), nullptr, 8) == 1234);
    CHECK(h[156] == '0');
    CHECK(backup::headerFor("samples/empty/", 0, 0, true)[156] == '5');
    unsigned sum = 0;
    for (std::size_t i = 0; i < 512; ++i) sum += i >= 148 && i < 156 ? ' ' : static_cast<unsigned char>(h[i]);
    CHECK(std::strtoul(h.substr(148, 6).c_str(), nullptr, 8) == sum);
    CHECK(backup::sizeWords(1500) == "2 KB");
    CHECK(backup::sizeWords(5ull * 1024 * 1024) == "5 MB");
    CHECK(backup::sizeWords(1932735283ull) == "1.8 GB");
}

// A file that grows, one that shrinks and one that goes between the walk and its turn: the promise
// kept to the byte, each said in CHANGED.txt.
void testChangedWhileSent() {
    const Card c = makeCard("backup-changed");
    const backup::Plan plan = backup::planBackup(partsOf(c, false));
    const std::string said = backup::backupText(plan, "1104", "2026-12-01", {});
    const std::string grown = bytesOf(4321 + 777, 90), shrunk = bytesOf(100, 91);
    put(c.songs + "/Quiet Road.song", grown);
    put(c.samples + "/loose.wav", shrunk);
    unlink((c.samples + "/kicks/808.WAV").c_str());
    put(c.samples + "/frozen/BASS 1.wav", bytesOf(9216 - 1, 6)); // one byte short: one zero byte, and no more
    const std::string tar = c.root + "/out.tar";
    const backup::Sent sent = writeTo(tar, plan, said);
    CHECK(sent.whole);
    CHECK(static_cast<unsigned long long>(fileSize(tar)) == plan.tarBytes(said));
    CHECK(sent.changed.size() == 4);
    const std::string into = c.root + "/x";
    mkdir(into.c_str(), 0755);
    CHECK(run("tar -xf " + quote(tar) + " -C " + quote(into)) == 0);
    const std::string top = into + "/apotheca-backup/";
    CHECK(get(top + "songs/Quiet Road.song") == grown.substr(0, 4321));
    CHECK(get(top + "samples/loose.wav") == shrunk + std::string(70001 - 100, '\0'));
    CHECK(get(top + "samples/kicks/808.WAV") == std::string(512, '\0'));
    CHECK(get(top + "samples/frozen/BASS 1.wav") == bytesOf(9216 - 1, 6) + std::string(1, '\0'));
    const std::string changed = get(top + "CHANGED.txt");
    CHECK(changed.size() == backup::kSaidBytes);
    CHECK(changed.find("songs/Quiet Road.song: grew, sent cut to 4321 bytes") != std::string::npos);
    CHECK(changed.find("samples/loose.wav: shrank, 100 of 70001 bytes") != std::string::npos);
    CHECK(changed.find("samples/kicks/808.WAV: gone") != std::string::npos);
    // Many changed: as many as fit, then a count, and still the one length.
    backup::Plan many;
    for (int i = 0; i < 60; ++i) {
        backup::Item item;
        item.path = "samples/gone " + std::to_string(i) + ".wav", item.source = c.root + "/nothing here", item.size = 1, item.kind = "recordings";
        many.items.push_back(item);
    }
    std::string all;
    const backup::Sent manySent = backup::writeTar(many, "x", [&](const char* d, std::size_t n) { all.append(d, n); return true; });
    CHECK(manySent.changed.size() == 60);
    CHECK(all.size() == many.tarBytes("x"));
    const std::size_t at = all.find("These changed");
    CHECK(at != std::string::npos && all.find("more\n", at) != std::string::npos && all.find("more\n", at) < at + backup::kSaidBytes);
}

// Nothing the size of a file is ever held: the largest allocation while a 40 MB file goes is the one
// buffer, and all that is allocated is about the same for a 4 MB file and a 40 MB one.
void testOneBuffer() {
    const std::string root = tempFolder("backup-memory");
    std::size_t largest[2] = {}, allocated[2] = {};
    for (int i = 0; i < 2; ++i) {
        const std::string folder = root + "/" + std::to_string(i);
        mkdir(folder.c_str(), 0755);
        put(folder + "/big.wav", bytesOf(i ? 40u << 20 : 4u << 20, 7));
        backup::Part p;
        p.folder = folder, p.as = "samples", p.kindOf = [](const std::string&) { return std::string("recordings"); };
        const backup::Plan plan = backup::planBackup({p});
        unsigned long long seen = 0;
        gLargest = 0, gAllocated = 0, gCounting = true;
        const backup::Sent sent = backup::writeTar(plan, "said", [&](const char*, std::size_t n) { seen += n; return n <= backup::kBlock; });
        gCounting = false;
        CHECK(sent.whole && seen == plan.tarBytes("said"));
        largest[i] = gLargest.load(), allocated[i] = gAllocated.load();
    }
    std::printf("  the largest allocation: %zu and %zu bytes; all told %zu and %zu (4 MB, 40 MB)\n", largest[0], largest[1], allocated[0], allocated[1]);
    CHECK(largest[1] <= backup::kBlock + 4096);
    CHECK(allocated[1] < allocated[0] + 64 * 1024);
}

// A song is opened under the songs' lock, and the lock is let go before its bytes are sent.
void testTheLock() {
    const Card c = makeCard("backup-lock");
    std::mutex songs;
    const backup::Plan plan = backup::planBackup(partsOf(c, false, &songs));
    const std::string said = backup::backupText(plan, "1104", "2026-12-01", {});
    // Held elsewhere: the backup waits at the first song.
    std::atomic<unsigned long long> soFar{0};
    std::atomic<bool> lockFreeWhileSending{true}, released{false};
    songs.lock();
    std::thread t([&] {
        backup::writeTar(plan, said, [&](const char*, std::size_t) {
            if (!released.load()) return true; // (held here, by the test)
            bool free = false; // asked from another thread (a try_lock by the one holding it is undefined)
            std::thread([&] { free = songs.try_lock(); if (free) songs.unlock(); }).join();
            if (!free) lockFreeWhileSending = false;
            return true;
        }, nullptr, &soFar);
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    const unsigned long long waiting = soFar.load();
    CHECK(waiting > 0 && waiting < plan.tarBytes(said) / 2); // BACKUP.txt went; the first song did not
    released = true;
    songs.unlock();
    t.join();
    CHECK(soFar.load() == plan.tarBytes(said));
    CHECK(lockFreeWhileSending.load());
}

// The callback saying no, or `stop`, ends it; it says it is not whole.
void testStopping() {
    const Card c = makeCard("backup-stop");
    const backup::Plan plan = backup::planBackup(partsOf(c, true));
    std::size_t calls = 0;
    backup::Sent sent = backup::writeTar(plan, "said", [&](const char*, std::size_t) { return ++calls < 5; });
    CHECK(!sent.whole && calls == 5);
    std::atomic<bool> stop{false};
    calls = 0;
    sent = backup::writeTar(plan, "said", [&](const char*, std::size_t) { if (++calls == 7) stop = true; return true; }, &stop);
    CHECK(!sent.whole && calls == 7);
    // A plan with nothing in it is still a tar: BACKUP.txt and CHANGED.txt.
    std::string all;
    sent = backup::writeTar(backup::Plan(), "nothing", [&](const char* d, std::size_t n) { all.append(d, n); return true; });
    CHECK(sent.whole && all.size() == backup::Plan().tarBytes("nothing") && all.size() == 512 * 2 + 512 + 1024 + 1024);
}

// Every pack the card image and the port copy beside the program is known for a shipped one's copy; one
// changed by a letter, or a space inside a name, is the player's own.
void testShippedPacks() {
    const std::string folder = std::string(APOTHECA_SOURCE_DIR) + "/assets/chords";
    int seen = 0;
    if (DIR* dir = opendir(folder.c_str())) {
        while (const dirent* e = readdir(dir)) {
            const std::string n = e->d_name;
            if (n.size() < 6 || n.compare(n.size() - 5, 5, ".json") != 0) continue;
            const std::string text = get(folder + "/" + n);
            CHECK(isShippedPackCopy(text));
            ++seen;
            std::string changed = text;
            const std::size_t at = changed.find("\"name\"");
            CHECK(at != std::string::npos);
            changed.insert(changed.find('"', at + 7) + 1, " ");
            CHECK(!isShippedPackCopy(changed));
            CHECK(isShippedPackCopy("\n " + text + "\n\n")); // spaces between the parts are not the pack
        }
        closedir(dir);
    }
    CHECK(seen >= 19);
    CHECK(!isShippedPackCopy("{}"));
}

} // namespace

// The owner's rule (2026-12-01): the WiFi's saved networks (wifi/networks.conf, with their passwords) are never in a
// backup, and a restore never writes them, whatever a tar holds. Nor controls.txt. Pinned both ways: the walk of the
// program's folder leaves them out without a word, and the restore's one rule (backupKindOf) takes neither.
void testNeverTheNetworks() {
    const std::string root = tempFolder("backup-wifi");
    for (const char* f : {"wifi", "samples", "songs"}) mkdir((root + "/" + f).c_str(), 0755);
    writeTextFile(root + "/wifi/networks.conf", "network={\n ssid=\"home\"\n psk=\"secret words\"\n}\n");
    writeTextFile(root + "/networks.conf", "psk=\"secret words\"\n");
    writeTextFile(root + "/controls.txt", "apotheca-controls 1\n");
    writeTextFile(root + "/settings.txt", "theme 2\n");
    const backup::Plan plan = backup::planBackup(backupParts(root + "/songs", "", "", root, root + "/samples", "", nullptr));
    bool settings = false;
    for (const backup::Item& item : plan.items) {
        CHECK(item.path.find("networks") == std::string::npos && item.path.find("wifi") == std::string::npos);
        CHECK(item.path != "controls.txt");
        settings = settings || item.path == "settings.txt";
    }
    CHECK(settings);
    for (const std::string& left : plan.leftOut) CHECK(left.find("networks") == std::string::npos); // not even named
    std::string tar;
    backup::writeTar(plan, backup::backupText(plan, "1", "2026-12-01", {}), [&](const char* d, std::size_t n) { tar.append(d, n); return true; });
    CHECK(tar.find("secret words") == std::string::npos && tar.find("networks.conf") == std::string::npos);
    // The restore's rule: never these, whatever the tar says.
    for (const char* never : {"wifi/networks.conf", "networks.conf", "wifi/", "wifi", "controls.txt", "apotheca-backup/wifi/networks.conf", "BACKUP.txt", "CHANGED.txt",
                              "logs/crash.txt", "apotheca", "apotheca.pending", "power.txt", "songs/deleted/a.song", "samples/a/b/c/x.wav", "samples/.x.wav",
                              "samples/../x.wav", "songs/a.txt", "presets/a.txt", "chords/a.song", "bounces/a.song", "settings.txt/", "songs/", "presets/x/", "samples/", "samples//", "samples/a//"})
        CHECK(backupKindOf(never).empty());
    const struct { const char* path; const char* kind; } kinds[] = {
        {"samples/808.wav", "recordings"}, {"samples/kicks/808.WAV", "recordings"}, {"samples/drums/kicks/808.wav", "recordings"}, {"samples/kicks/", "folders"},
        {"samples/drums/kicks/", "folders"}, {"songs/Quiet Road.song", "songs"}, {"songs/Quiet Road.3.rev", "revs"}, {"presets/kit 2.kit", "kits"},
        {"presets/MY PAD.phazed", "presets"}, {"presets/LOOP.sampler", "presets"}, {"chords/mine.json", "chord packs"}, {"settings.txt", "settings"},
        {"volume.txt", "settings"}, {"bounces/a take 1.wav", "bounces"}, {"bounces/a 261128.mid", "bounces"}};
    for (const auto& k : kinds) {
        CHECK(backupKindOf(k.path) == k.kind);
        if (backupKindOf(k.path) != k.kind) std::printf("  %s: \"%s\"\n", k.path, backupKindOf(k.path).c_str());
    }
    CHECK(backupKindOf("samples/" + std::string(25, 'a') + "/").empty()); // a folder name past 24
    CHECK(backupKindOf("samples/aaaaaaaaaaaaaaaaaaaaaaaa/" + std::string(40, 'b') + ".wav").empty()); // past 63 with its folder
    CHECK(backupKindOf("samples/aaaaaaaaaaaaaaaaaaaaaaaa/" + std::string(38, 'b') + ".wav") == "recordings");
}

// RESTORE's SAME check: the CRC-32 the page works out too (tests/wifi_restore.js holds the page's to zlib's).
void testRestoreSums() {
    CHECK(crc32Of("123456789", 9) == 0xCBF43926u); // the standard check value
    CHECK(crc32Of("", 0) == 0u);
    CHECK(crc32Of("6789", 4, crc32Of("12345", 5)) == 0xCBF43926u); // carried on, block by block
    CHECK(crc32Of("123456780", 9) != 0xCBF43926u);
    // What the page may send back as settings: the handheld's own lines, nothing else.
    CHECK(settingsTextOk("stick 100\noctaves 2\nmidirec 0\ntext 1\ntheme 3\n"));
    CHECK(settingsTextOk("theme 3"));
    CHECK(settingsTextOk("ringlevel -5\n"));
    for (const char* bad : {"", "theme\n", "theme three\n", "Theme 3\n", "theme 3 4\n", "theme 1234567\n", " theme 3\n", "theme  3\n", "theme 3\r\n",
                            "aaaaaaaaaaaaaaaaaaaaaaaaa 1\n", "theme -\n", "the-me 3\n", "them~ 3\n", "the{me 3\n"})
        CHECK(!settingsTextOk(bad));
    CHECK(settingsTextOk("aaaaaaaaaaaaaaaaaaaaaaaa 1\n")); // 24 letters
    CHECK(!settingsTextOk(std::string(4097, '\n')));
    CHECK(volumeTextOk("40\n") && volumeTextOk("0") && volumeTextOk("100\n"));
    for (const char* bad : {"", "\n", "101\n", "-1\n", "4 0\n", "40\n\n", "1000", "x"}) CHECK(!volumeTextOk(bad));
}

// For tests/wifi_restore.js: the folder ROOT (the program's folder: samples, songs, presets, chords, bounces and the
// settings) as a backup's tar, written to OUT by the handheld's own writer.
int writeTarFor(const std::string& root, const std::string& out) {
    const backup::Plan plan = backup::planBackup(backupParts(root + "/songs", root + "/presets", root + "/chords", root, root + "/samples", root + "/bounces", nullptr));
    std::FILE* f = std::fopen(out.c_str(), "wb");
    if (!f) return 1;
    const backup::Sent sent = backup::writeTar(plan, backup::backupText(plan, "1", "2026-12-01", {}), [&](const char* d, std::size_t n) { return std::fwrite(d, 1, n, f) == n; });
    return std::fclose(f) == 0 && sent.whole ? 0 : 1;
}

int main(int argc, char** argv) {
    if (argc == 4 && std::strcmp(argv[1], "--write-tar") == 0) return writeTarFor(argv[2], argv[3]);
    const struct {
        const char* name;
        void (*run)();
    } tests[] = {{"roundtrip", testRoundTrip}, {"headers", testHeaders}, {"longnames", testLongNames}, {"changed", testChangedWhileSent}, {"onebuffer", testOneBuffer},
                 {"lock", testTheLock},        {"stopping", testStopping}, {"shipped", testShippedPacks}, {"never", testNeverTheNetworks}, {"sums", testRestoreSums}};
    for (const auto& t : tests) {
        bool wanted = argc < 2;
        for (int i = 1; i < argc; ++i) wanted = wanted || std::strcmp(argv[i], t.name) == 0;
        if (!wanted) continue;
        std::printf("%s\n", t.name);
        t.run();
    }
    if (!haveBsdtar()) std::printf("(no bsdtar here: read by GNU tar only)\n");
    std::printf(failures ? "backup_test: %d FAILED\n" : "backup_test: all passed\n", failures);
    return failures ? 1 : 0;
}
