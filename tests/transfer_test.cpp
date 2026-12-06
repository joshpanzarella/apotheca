// Tests for files over WiFi: a real server on this machine, and requests
// made to it the way a browser makes them.

#include <SDL.h>

#include <arpa/inet.h>
#include <dirent.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "app.hpp"
#include "backup.hpp"
#include "chords.hpp"
#include "memory.hpp"
#include "version.hpp"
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

bool exists(const std::string& path) {
    struct stat info;
    return stat(path.c_str(), &info) == 0;
}

struct Answer {
    int status = 0; // 0: could not connect, or nothing came back
    std::string body;
    std::string head; // the status line and what came with it
};

// Send these bytes to the server and read everything it says.
Answer raw(int port, const std::string& request) {
    Answer answer;
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in where = {};
    where.sin_family = AF_INET;
    where.sin_port = htons(static_cast<uint16_t>(port));
    inet_pton(AF_INET, "127.0.0.1", &where.sin_addr);
    if (connect(fd, reinterpret_cast<sockaddr*>(&where), sizeof where) != 0) {
        close(fd);
        return answer;
    }
    std::size_t sent = 0;
    while (sent < request.size()) {
        const ssize_t n = send(fd, request.data() + sent, request.size() - sent, MSG_NOSIGNAL);
        if (n <= 0) break; // the server may refuse a big file before it has all been sent
        sent += static_cast<std::size_t>(n);
    }
    shutdown(fd, SHUT_WR);
    std::string all;
    char block[4096];
    for (ssize_t n = recv(fd, block, sizeof block, 0); n > 0; n = recv(fd, block, sizeof block, 0)) all.append(block, static_cast<std::size_t>(n));
    close(fd);
    // A "100 Continue" may come first; the real answer is the last one.
    std::size_t at = 0;
    while (all.compare(at, 12, "HTTP/1.1 100") == 0) at = all.find("\r\n\r\n", at) + 4;
    if (all.size() > at + 12) answer.status = std::atoi(all.c_str() + at + 9);
    const std::size_t blank = all.find("\r\n\r\n", at);
    if (blank != std::string::npos) answer.body = all.substr(blank + 4);
    if (blank != std::string::npos) answer.head = all.substr(at, blank - at);
    return answer;
}
// The port in an address the handheld says ("10.0.0.2:8080/1234"): none said is 80, which a desk may
// let the program have (a browser asks it itself).
int portOf(const std::string& address) {
    const std::size_t colon = address.find(':'), slash = address.find('/');
    return colon == std::string::npos || colon > slash ? 80 : std::atoi(address.c_str() + colon + 1);
}
Answer get(int port, const std::string& path) { return raw(port, "GET " + path + " HTTP/1.1\r\nHost: x\r\n\r\n"); }
Answer put(int port, const std::string& path, const std::string& body) {
    return raw(port, "PUT " + path + " HTTP/1.1\r\nHost: x\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body);
}

Answer del(int port, const std::string& path) { return raw(port, "DELETE " + path + " HTTP/1.1\r\nHost: x\r\n\r\n"); }
// Rename or move: where it is, and where it is to go (written the way an address is).
Answer post(int port, const std::string& path, const std::string& to) {
    return raw(port, "POST " + path + " HTTP/1.1\r\nHost: x\r\nX-To: " + to + "\r\nContent-Length: 0\r\n\r\n");
}

std::string aWav(float seconds = 0.1f) {
    std::vector<float> v(static_cast<std::size_t>(seconds * 48000.f));
    for (std::size_t i = 0; i < v.size(); ++i) v[i] = 0.3f * std::sin(0.05f * static_cast<float>(i));
    return wavBytes(v, 48000);
}
const char* const kPack = "{\"name\":\"Sent\",\"chords\":[{\"intervals\":[0,4,7],\"root\":{\"degree\":0}}]}";

void testNames() {
    CHECK(safeFileName("kick.wav", ".wav") == "kick.wav");
    CHECK(safeFileName("my%20loop.WAV", ".wav") == "my loop.WAV"); // as a browser sends a space; any case of ending
    CHECK(safeFileName("quiet road.song", ".song") == "quiet road.song");
    const char* bad[] = {"", ".wav", "kick", "kick.mp3", "kick.wav.exe", "../kick.wav", "..%2Fkick.wav", "a/b.wav", "a%2Fb.wav", "a\\b.wav",
                         ".hidden.wav", " space.wav", "a..b.wav", "a:b.wav", "a%00b.wav", "a%0Ab.wav", "a*b.wav", "a?b.wav", "a\"b.wav", "a|b.wav"};
    for (const char* name : bad) CHECK(safeFileName(name, ".wav").empty());
    CHECK(safeFileName(std::string(56, 'a') + ".wav", ".wav").size() == 60);
    CHECK(safeFileName(std::string(57, 'a') + ".wav", ".wav").empty()); // 60 characters at most
    CHECK(safeFileName("kick.wav", ".song").empty());
}

void testTheServer() {
    const std::string root = tempFolder("transfer");
    const std::string samples = root + "/samples", songs = root + "/songs", chords = root + "/chords";
    mkdir(songs.c_str(), 0755);
    writeTextFile(songs + "/quiet road.song", "apotheca-song 1\ntempo 97\n");
    writeTextFile(songs + "/quiet road.1.rev", "apotheca-song 1\n");

    Transfer transfer;
    CHECK(!transfer.running());
    CHECK(transfer.start(samples, songs, chords, 0, 12345));
    CHECK(transfer.running() && transfer.port() > 0 && transfer.pin().size() == 4);
    const int port = transfer.port();
    const std::string door = "/" + transfer.pin();
    CHECK(transfer.address().find(":" + std::to_string(port) + door) != std::string::npos);

    // The page, only with the number from the screen.
    Answer a = get(port, door);
    CHECK(a.status == 200 && a.body.find("APOTHECA") != std::string::npos && a.body.find("<script>") != std::string::npos);
    CHECK(get(port, door + "/").status == 200);
    CHECK(get(port, "/").status == 403 && get(port, "/0000x").status == 403 && get(port, door + "9").status == 403);
    // A browser at the bare address (or a wrong number, nothing after it) is asked for the number on a page of
    // its own, still a 403 (and a wrong number still counted: testTooManyWrongNumbers); anything else, the sentence.
    const std::string sentence = "Open the address shown on the Apotheca screen, with its four-digit number.";
    a = get(port, "/");
    CHECK(a.head.find("text/html") != std::string::npos && a.body.find(sentence) != std::string::npos && a.body.find("<form") != std::string::npos && a.body.find("@@") == std::string::npos);
    CHECK(get(port, door + "9").body.find("<form") != std::string::npos); // (a wrong number: two of the five a minute, with the one above)
    CHECK(get(port, "/0000x").body == sentence + "\n" && get(port, "/favicon.ico").body == sentence + "\n" && get(port, "/0000x/").body == sentence + "\n");
    CHECK(put(port, "/", "x").body == sentence + "\n"); // only a GET is shown the page
    CHECK(get(port, "/list").status == 403 && put(port, "/samples/kick.wav", aWav()).status == 403);
    CHECK(get(port, "/" + std::string(transfer.pin().rbegin(), transfer.pin().rend()) + "x/list").status == 403);
    CHECK(!exists(samples + "/kick.wav"));

    // A recording goes on: checked, saved, listed, and comes back off the same.
    const std::string wav = aWav();
    a = put(port, door + "/samples/kick%20one.wav", wav);
    CHECK(a.status == 200 && a.body == "saved\n" && transfer.received() == 1);
    std::string kept;
    CHECK(readTextFile(samples + "/kick one.wav", kept) && kept == wav); // the folder was made for it
    // Into a folder in a folder: both made for it. Three deep is refused.
    a = put(port, door + "/samples/MULTISAMPLES/JupiPoly/A1.wav", wav);
    CHECK(a.status == 200 && readTextFile(samples + "/MULTISAMPLES/JupiPoly/A1.wav", kept) && kept == wav);
    CHECK(put(port, door + "/samples/Pack/Keys/Poly/A1.wav", wav).status == 400 && !exists(samples + "/Pack/Keys/Poly/A1.wav"));
    a = get(port, door + "/list");
    CHECK(a.status == 200 && a.body.find("{\"version\":\"") == 0 && a.body.find("\"kick one.wav\"") != std::string::npos &&
          a.body.find("\"MULTISAMPLES/JupiPoly/A1.wav\"") != std::string::npos && a.body.find(",\"songs\":[\"quiet road.song\"],\"chords\":[],\"bounces\":[]}") != std::string::npos);
    a = get(port, door + "/samples/kick%20one.wav");
    CHECK(a.status == 200 && a.body == wav);
    CHECK(get(port, door + "/songs/quiet%20road.song").body == "apotheca-song 1\ntempo 97\n");
    CHECK(get(port, door + "/samples/missing.wav").status == 404);
    // A chord pack and a song go on too.
    CHECK(put(port, door + "/chords/sent.json", kPack).status == 200 && exists(chords + "/sent.json"));
    CHECK(put(port, door + "/songs/new%20one.song", "apotheca-song 1\ntrack drums\n").status == 200 && exists(songs + "/new one.song"));
    CHECK(transfer.received() == 4); // kick one, the two-deep A1, the chord pack, the song (the three-deep refusal received nothing)
    {
        // A song sent is taken by its first line, and not parsed on the server's thread (review
        // 2026-11-23): a `preset N` line read the app's preset lists there, which the app thread
        // replaces when a preset is saved. Nothing of it was read (the reader counts what it reads).
        const std::uint64_t read = bytesRead();
        CHECK(put(port, door + "/songs/with%20a%20preset.song", "apotheca-song 1\ntrack fm6\npreset 3\n").status == 200);
        CHECK(put(port, door + "/songs/not%20one.song", "apotheca-song\ntrack fm6\n").status == 400 && !exists(songs + "/not one.song"));
        CHECK(bytesRead() == read);
    }
    // A browser's query string on the end is ignored.
    CHECK(get(port, door + "/list?x=1").status == 200);

    // What is not what it says is refused and nothing is written.
    CHECK(put(port, door + "/samples/fake.wav", "this is not sound").status == 400 && !exists(samples + "/fake.wav"));
    CHECK(put(port, door + "/samples/empty.wav", "").status == 400 && !exists(samples + "/empty.wav"));
    CHECK(put(port, door + "/chords/fake.json", "{\"chords\":[]}").status == 400 && !exists(chords + "/fake.json"));
    CHECK(put(port, door + "/songs/fake.song", "hello").status == 400 && !exists(songs + "/fake.song"));
    CHECK(put(port, door + "/songs/kick.song", wav).status == 400); // a WAV sent as a song
    // Names that are not plain names; folders that are not there to write to.
    CHECK(put(port, door + "/samples/..%2Fescaped.wav", wav).status == 400 && !exists(root + "/escaped.wav"));
    // A recording may go in a folder, one level down: the folder is made for it, and it is listed and fetched from there.
    CHECK(put(port, door + "/samples/kicks/deep%20one.wav", wav).status == 200 && readTextFile(samples + "/kicks/deep one.wav", kept) && kept == wav);
    CHECK(put(port, door + "/samples/breaks%2Famen.wav", wav).status == 200 && exists(samples + "/breaks/amen.wav")); // the slash as a browser may send it
    a = get(port, door + "/list");
    CHECK(a.body.find(",\"samples\":[\"kick one.wav\",\"MULTISAMPLES/JupiPoly/A1.wav\",\"breaks/amen.wav\",\"kicks/deep one.wav\"],") != std::string::npos);
    a = get(port, door + "/samples/kicks/deep%20one.wav");
    CHECK(a.status == 200 && a.body == wav);
    CHECK(get(port, door + "/samples/kicks/missing.wav").status == 404);
    // Two levels down too (owner, 2026-11-14): both folders are made, and it is listed after its folder's own and fetched.
    CHECK(put(port, door + "/samples/kicks/long/boom.wav", wav).status == 200 && readTextFile(samples + "/kicks/long/boom.wav", kept) && kept == wav);
    CHECK(put(port, door + "/samples/new%2Finner%2Fone.wav", wav).status == 200 && exists(samples + "/new/inner/one.wav"));
    a = get(port, door + "/list");
    CHECK(a.body.find(",\"samples\":[\"kick one.wav\",\"MULTISAMPLES/JupiPoly/A1.wav\",\"breaks/amen.wav\",\"kicks/deep one.wav\",\"kicks/long/boom.wav\",\"new/inner/one.wav\"],") != std::string::npos);
    CHECK(a.body.find(",\"folders\":[\"MULTISAMPLES\",\"MULTISAMPLES/JupiPoly\",\"breaks\",\"kicks\",\"kicks/long\",\"new\",\"new/inner\"],") != std::string::npos);
    a = get(port, door + "/samples/kicks/long/boom.wav");
    CHECK(a.status == 200 && a.body == wav && get(port, door + "/samples/kicks/long/missing.wav").status == 404);
    // ...and no deeper, and not by a name that is not a plain one, and only recordings.
    CHECK(put(port, door + "/samples/a/b/c/d.wav", wav).status == 400 && !exists(samples + "/a"));
    CHECK(put(port, door + "/samples/a/.b/c.wav", wav).status == 400 && put(port, door + "/samples/a//c.wav", wav).status == 400 && put(port, door + "/samples/a/b/.c.wav", wav).status == 400 && !exists(samples + "/a"));
    CHECK(put(port, door + "/samples/a/..%2F..%2Fup.wav", wav).status == 400 && put(port, door + "/samples/a/b/..%2F..%2F..%2Fup.wav", wav).status == 400 && !exists(root + "/up.wav"));
    // All of it, without its ending, must be a name a song can keep: 63 letters.
    CHECK(put(port, door + "/samples/twenty%20letters%20long%20a/twenty%20letters%20long%20b/" + std::string(19, 'x') + ".wav", wav).status == 200);
    CHECK(put(port, door + "/samples/twenty%20letters%20long%20a/twenty%20letters%20long%20b/" + std::string(20, 'y') + ".wav", wav).status == 400);
    CHECK(!exists(samples + "/twenty letters long a/twenty letters long b/" + std::string(20, 'y') + ".wav"));
    // One that came to be there some other way is not listed: the page could not ask for it by name.
    writeTextFile(samples + "/twenty letters long a/twenty letters long b/" + std::string(20, 'y') + ".wav", wav);
    a = get(port, door + "/list");
    CHECK(a.body.find(std::string(19, 'x') + ".wav") != std::string::npos && a.body.find(std::string(20, 'y')) == std::string::npos);
    unlink((samples + "/twenty letters long a/twenty letters long b/" + std::string(20, 'y') + ".wav").c_str());
    CHECK(del(port, door + "/samples/twenty%20letters%20long%20a/twenty%20letters%20long%20b/" + std::string(19, 'x') + ".wav").status == 200 && exists(samples + "/twenty letters long a/twenty letters long b"));
    // ITS FOLDERS STAY, EMPTY (owner, 2026-11-15: "Keep them"), and go only when deleted on purpose: an
    // empty one, the inner first (the outer is not empty while the inner is in it).
    CHECK(del(port, door + "/folders/twenty%20letters%20long%20a").status == 409 && exists(samples + "/twenty letters long a/twenty letters long b"));
    CHECK(del(port, door + "/folders/twenty%20letters%20long%20a/twenty%20letters%20long%20b").status == 200 && !exists(samples + "/twenty letters long a/twenty letters long b"));
    CHECK(del(port, door + "/folders/twenty%20letters%20long%20a%2F").status == 400 && del(port, door + "/folders/twenty%20letters%20long%20a").status == 200 && !exists(samples + "/twenty letters long a"));
    // A folder on the way that is a file, or a link out: refused, and nothing made stays.
    writeTextFile(samples + "/afile", "x");
    CHECK(put(port, door + "/samples/afile/in/x.wav", wav).status == 400 && put(port, door + "/samples/fresh/in/x.wav", wav).status == 200);
    CHECK(symlink(root.c_str(), (samples + "/fresh/out").c_str()) == 0);
    CHECK(put(port, door + "/samples/fresh/out/x.wav", wav).status == 400 && !exists(root + "/x.wav"));
    writeTextFile(root + "/x.wav", wav); // nor is one that IS out there deleted or moved through the link
    CHECK(del(port, door + "/samples/fresh/out/x.wav").status == 404 && post(port, door + "/samples/fresh/out/x.wav", "mine.wav").status == 404 && exists(root + "/x.wav") && !exists(samples + "/mine.wav"));
    unlink((root + "/x.wav").c_str());
    CHECK(del(port, door + "/samples/fresh/in/x.wav").status == 200 && exists(samples + "/fresh/in")); // its folder stays
    // A folder is deleted only as itself: not a link (to an empty folder or not), nor one inside a link, nor a file.
    CHECK(mkdir((root + "/elsewhere").c_str(), 0755) == 0 && symlink((root + "/elsewhere").c_str(), (samples + "/fresh/away").c_str()) == 0);
    CHECK(del(port, door + "/folders/fresh/away").status == 404 && exists(root + "/elsewhere") && del(port, door + "/folders/fresh/out").status == 404 && exists(root));
    CHECK(mkdir((root + "/elsewhere/inner").c_str(), 0755) == 0 && symlink((root + "/elsewhere").c_str(), (samples + "/away").c_str()) == 0);
    CHECK(del(port, door + "/folders/away/inner").status == 404 && exists(root + "/elsewhere/inner") && del(port, door + "/folders/afile").status == 404 && exists(samples + "/afile"));
    unlink((samples + "/away").c_str());
    unlink((samples + "/fresh/away").c_str());
    // Nor by a name that is not a plain one, nor three deep, nor by anything but DELETE.
    for (const char* bad : {"/folders/..", "/folders/../songs", "/folders/fresh/..", "/folders/.hid", "/folders/a/b/c", "/folders/", "/folders//in", "/folders/fresh%5Cin"}) CHECK(del(port, door + bad).status == 400);
    CHECK(get(port, door + "/folders/fresh/in").status == 405 && post(port, door + "/folders/fresh/in", "x").status == 405 && exists(samples + "/fresh/in"));
    CHECK(del(port, door + "/folders/fresh/in").status == 200 && !exists(samples + "/fresh/in") && del(port, door + "/folders/fresh/in").status == 404);
    unlink((samples + "/fresh/out").c_str());
    rmdir((samples + "/fresh").c_str());
    unlink((samples + "/afile").c_str());
    CHECK(del(port, door + "/samples/new/inner/one.wav").status == 200 && exists(samples + "/new/inner")); // both folders stay
    CHECK(del(port, door + "/samples/kicks/long/boom.wav").status == 200 && exists(samples + "/kicks/long") && exists(samples + "/kicks/deep one.wav"));
    CHECK(get(port, door + "/list").body.find(",\"folders\":[\"MULTISAMPLES\",\"MULTISAMPLES/JupiPoly\",\"breaks\",\"kicks\",\"kicks/long\",\"new\",\"new/inner\"],") != std::string::npos); // listed, empty
    // A folder holding a file that is no recording is not empty either.
    CHECK(writeTextFile(samples + "/new/inner/notes.txt", "x") && del(port, door + "/folders/new/inner").status == 409 && exists(samples + "/new/inner/notes.txt"));
    unlink((samples + "/new/inner/notes.txt").c_str());
    const unsigned beforeFolders = transfer.received();
    CHECK(del(port, door + "/folders/new/inner").status == 200 && del(port, door + "/folders/new").status == 200 && del(port, door + "/folders/kicks%2Flong").status == 200);
    CHECK(!exists(samples + "/new") && !exists(samples + "/kicks/long") && exists(samples + "/kicks/deep one.wav") && transfer.received() == beforeFolders + 3);
    CHECK(put(port, door + "/samples/../up.wav", wav).status == 400 && put(port, door + "/samples/a/..%2Fup.wav", wav).status == 400 && !exists(root + "/up.wav"));
    CHECK(put(port, door + "/samples/.hid/x.wav", wav).status == 400 && put(port, door + "/samples/a/.x.wav", wav).status == 400 && put(port, door + "/samples//x.wav", wav).status == 400);
    CHECK(put(port, door + "/samples/a/.wav", wav).status == 400 && put(port, door + "/samples/a/b.json", wav).status == 400);
    CHECK(put(port, door + "/samples/a%20folder%20name%20that%20is%20far%20too%20long/b.wav", wav).status == 400);
    CHECK(put(port, door + "/songs/sub/quiet.song", "x").status == 400 && put(port, door + "/chords/sub/p.json", kPack).status == 400);
    CHECK(get(port, door + "/songs/sub/quiet%20road.song").status == 400);
    CHECK(put(port, door + "/samples/kick.json", kPack).status == 400 && put(port, door + "/samples/.hidden.wav", wav).status == 400);
    CHECK(put(port, door + "/elsewhere/kick.wav", wav).status == 400 && put(port, door + "/samples", wav).status == 400);
    CHECK(get(port, door + "/songs/quiet%20road.1.rev").status == 400); // only the three kinds
    CHECK(get(port, door + "/songs/..%2F..%2Fsecret.song").status == 400);
    // Too big is refused on its size alone, before any of it is read.
    a = raw(port, "PUT " + door + "/samples/huge.wav HTTP/1.1\r\nContent-Length: 40000000\r\n\r\nRIFF");
    CHECK(a.status == 413 && !exists(samples + "/huge.wav"));
    // THE MEMORY GUARD: a file the handheld has no memory left to hold (and check) is refused on its size too, and
    // nothing is written; a WAV is counted three times its bytes (its sound as floats while it is checked).
    memory::pretend([&] { return memory::kMargin + 3 * static_cast<long long>(wav.size()) - 1; });
    a = put(port, door + "/samples/tight.wav", wav);
    CHECK(a.status == 503 && a.body.find("not enough memory") != std::string::npos && !exists(samples + "/tight.wav"));
    memory::pretend([&] { return memory::kMargin + 3 * static_cast<long long>(wav.size()); });
    CHECK(put(port, door + "/samples/tight.wav", wav).status == 200 && exists(samples + "/tight.wav"));
    memory::pretend(nullptr);
    unlink((samples + "/tight.wav").c_str());
    // No size given; a file cut off part-way; a method it does not take; rubbish.
    CHECK(raw(port, "PUT " + door + "/samples/x.wav HTTP/1.1\r\n\r\n" + wav).status == 411);
    a = raw(port, "PUT " + door + "/samples/cut.wav HTTP/1.1\r\nContent-Length: " + std::to_string(wav.size()) + "\r\n\r\n" + wav.substr(0, 100));
    CHECK(a.status == 0 && !exists(samples + "/cut.wav") && !exists(samples + "/cut.wav.part"));
    CHECK(raw(port, "PATCH " + door + "/samples/kick%20one.wav HTTP/1.1\r\n\r\n").status == 405 && exists(samples + "/kick one.wav"));
    CHECK(raw(port, "nonsense\r\n\r\n").status == 400);
    CHECK(raw(port, std::string(10000, 'x')).status == 431);
    CHECK(raw(port, "").status == 0);
    // A file sent with more after it than it said: only what it said is kept.
    a = raw(port, "PUT " + door + "/samples/exact.wav HTTP/1.1\r\nContent-Length: " + std::to_string(wav.size()) + "\r\n\r\n" + wav + "EXTRA");
    CHECK(a.status == 200 && readTextFile(samples + "/exact.wav", kept) && kept == wav);
    // The same for a small one that arrives all at once with the headers.
    const std::string tiny = "apotheca-song 1\ntempo 88\n";
    a = raw(port, "PUT " + door + "/songs/tiny.song HTTP/1.1\r\nContent-Length: " + std::to_string(tiny.size()) + "\r\n\r\n" + tiny + "tempo 200\n");
    CHECK(a.status == 200 && readTextFile(songs + "/tiny.song", kept) && kept == tiny);
    // A big honest file, sent the way a browser does: in pieces, and asked to wait for the go-ahead first.
    const std::string big = aWav(9.f);
    a = raw(port, "PUT " + door + "/samples/big.wav HTTP/1.1\r\nExpect: 100-continue\r\nContent-Length: " + std::to_string(big.size()) + "\r\n\r\n" + big);
    CHECK(a.status == 200 && readTextFile(samples + "/big.wav", kept) && kept == big);
    // It still answers after all that.
    CHECK(get(port, door + "/list").status == 200);

    // Off: nobody is listening. On again: a new number.
    const std::string oldPin = transfer.pin();
    transfer.stop();
    CHECK(!transfer.running() && get(port, door).status == 0);
    transfer.stop(); // twice is fine
    CHECK(transfer.start(samples, songs, chords, 0, 999));
    CHECK(transfer.pin() != oldPin && get(transfer.port(), "/" + transfer.pin()).status == 200);
    // A port something else has: it says it could not.
    Transfer second;
    CHECK(!second.start(samples, songs, chords, transfer.port(), 1) && !second.running());
}

// Hungry and slow requests: a chord pack of small values past counting is refused (audit #1),
// a file past reading whole is not fetched (audit #2), and a trickle holds the door only up to
// the request's time (audit #6). The server answers after all of them.
void testHungryAndSlowRequests() {
    const std::string root = tempFolder("transferhungry");
    const std::string samples = root + "/samples", songs = root + "/songs", chords = root + "/chords";
    mkdir(songs.c_str(), 0755);
    Transfer transfer;
    CHECK(transfer.start(samples, songs, chords, 0, 777));
    const int port = transfer.port();
    const std::string door = "/" + transfer.pin();
    // Twenty thousand tiny chords: refused, nothing written.
    std::string many = "{\"name\":\"Many\",\"chords\":[";
    for (int i = 0; i < 20000; ++i) many += std::string(i ? "," : "") + "{\"intervals\":[0],\"root\":{\"degree\":0}}";
    many += "]}";
    CHECK(put(port, door + "/chords/many.json", many).status == 400 && !exists(chords + "/many.json"));
    // Five hundred: a big honest pack, taken.
    std::string hundreds = "{\"name\":\"Hundreds\",\"chords\":[";
    for (int i = 0; i < 500; ++i) hundreds += std::string(i ? "," : "") + "{\"intervals\":[0,4,7],\"root\":{\"degree\":0}}";
    hundreds += "]}";
    CHECK(put(port, door + "/chords/hundreds.json", hundreds).status == 200 && exists(chords + "/hundreds.json"));
    // Sixty-five megabytes on the card: not fetched, and not read whole anywhere.
    const std::string huge = songs + "/huge.song";
    if (std::FILE* f = std::fopen(huge.c_str(), "wb")) {
        std::fseek(f, 65 * 1024 * 1024 - 1, SEEK_SET);
        std::fputc(0, f);
        std::fclose(f);
    }
    CHECK(get(port, door + "/songs/huge.song").status == 413);
    std::string tooBig;
    CHECK(!readTextFile(huge, tooBig) && tooBig.empty());
    const std::string full = songs + "/full.song"; // exactly the most: read whole
    if (std::FILE* f = std::fopen(full.c_str(), "wb")) {
        std::fseek(f, static_cast<long>(kLargestRead) - 1, SEEK_SET);
        std::fputc(0, f);
        std::fclose(f);
    }
    std::string all;
    CHECK(readTextFile(full, all) && all.size() == kLargestRead);
    // A trickle of header bytes: the door shuts at the request's time, with no answer (not at the
    // five-second quiet timeout: about a second here, not six).
    Transfer::requestMs = 400;
    const auto trickledAt = std::chrono::steady_clock::now();
    {
        const int fd = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in where = {};
        where.sin_family = AF_INET;
        where.sin_port = htons(static_cast<uint16_t>(port));
        inet_pton(AF_INET, "127.0.0.1", &where.sin_addr);
        CHECK(connect(fd, reinterpret_cast<sockaddr*>(&where), sizeof where) == 0);
        const std::string head = "GET " + door + "/list HTTP/1.1\r\nHost: x\r\n";
        CHECK(send(fd, head.data(), head.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(head.size()));
        for (int i = 0; i < 10; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            send(fd, " ", 1, MSG_NOSIGNAL); // kept alive past the deadline (may fail: the door shuts)
        }
        char block[256];
        CHECK(recv(fd, block, sizeof block, 0) == 0);
        close(fd);
    }
    Transfer::requestMs = 120000;
    CHECK(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - trickledAt).count() < 3000);
    CHECK(get(port, door + "/list").status == 200);
}

// Deleting, renaming and moving from the page, and what the page is told about the card.
void testDeletingAndMoving() {
    const std::string root = tempFolder("transfer");
    const std::string samples = root + "/samples", songs = root + "/songs", chords = root + "/chords", bounces = root + "/bounces", out = root + "/out";
    for (const std::string& folder : {songs, bounces, out}) mkdir(folder.c_str(), 0755);
    const std::string song = "apotheca-song 1\ntempo 97\n", wav = aWav(), other = aWav(0.2f);
    for (const char* name : {"quiet road.song", "quiet road.1.rev", "quiet road.12.rev", "quiet roadster.song", "quiet roadster.1.rev", "quiet road.x.rev", "loud roads.1.rev"}) writeTextFile(songs + "/" + name, song);
    writeTextFile(bounces + "/mix.wav", wav);
    writeTextFile(bounces + "/mix.mid", wav);
    writeTextFile(root + "/secret.wav", wav); // outside every folder: never to be touched
    writeTextFile(out + "/x.wav", wav);

    Transfer transfer;
    transfer.setBounceFolder(bounces);
    CHECK(transfer.start(samples, songs, chords, 0, 4242));
    const int port = transfer.port();
    const std::string door = "/" + transfer.pin();
    for (const char* name : {"a.wav", "kicks/one.wav", "kicks/two.wav"}) CHECK(put(port, door + "/samples/" + name, wav).status == 200);
    CHECK(put(port, door + "/samples/b.wav", other).status == 200 && put(port, door + "/chords/sent.json", kPack).status == 200);
    mkdir((samples + "/empty").c_str(), 0755);
    unsigned received = transfer.received();
    std::string kept;

    // The list also says how much room is left, which folders there are (empty ones too) and how big each file is.
    Answer a = get(port, door + "/list");
    const std::size_t free = a.body.find("\"free\":");
    CHECK(free != std::string::npos && std::atoll(a.body.c_str() + free + 7) > 0);
    CHECK(a.body.find(",\"folders\":[\"empty\",\"kicks\"],") != std::string::npos);
    const std::string size = std::to_string(wav.size());
    CHECK(a.body.find("\"sizes\":{\"samples\":[" + size + "," + std::to_string(other.size()) + "," + size + "," + size + "],\"songs\":[" + std::to_string(song.size()) + "," + std::to_string(song.size()) + "],\"chords\":[" +
                      std::to_string(std::strlen(kPack)) + "],\"bounces\":[" + size + "," + size + "]}") != std::string::npos);
    CHECK(a.body.find(",\"samples\":[\"a.wav\",\"b.wav\",\"kicks/one.wav\",\"kicks/two.wav\"],\"songs\":[\"quiet road.song\",\"quiet roadster.song\"],\"chords\":[\"sent.json\"],\"bounces\":[\"mix.mid\",\"mix.wav\"]}") != std::string::npos);
    // A recording and a bounce are sent as sound, so a browser can play them; a song is not.
    CHECK(get(port, door + "/samples/a.wav").head.find("Content-Type: audio/wav") != std::string::npos);
    CHECK(get(port, door + "/bounces/mix.wav").head.find("Content-Type: audio/wav") != std::string::npos);
    CHECK(get(port, door + "/bounces/mix.mid").head.find("Content-Type: application/octet-stream") != std::string::npos);
    CHECK(get(port, door + "/songs/quiet%20road.song").head.find("audio") == std::string::npos);

    // ---- deleting ----
    // Not without the number; not what is not there; not by a name that is not a plain one.
    CHECK(del(port, "/samples/a.wav").status == 403 && del(port, "/0000/samples/a.wav").status == 403 && exists(samples + "/a.wav"));
    CHECK(del(port, "/folders/kicks").status == 403 && del(port, "/folders/empty").status == 403 && exists(samples + "/empty")); // a folder too: only behind the number
    CHECK(del(port, door + "/samples/missing.wav").status == 404 && del(port, door + "/samples/kicks/missing.wav").status == 404 && del(port, door + "/samples/nowhere/one.wav").status == 404);
    for (const char* bad : {"/samples/..%2Fsecret.wav", "/samples/../secret.wav", "/samples/kicks/..%2F..%2Fsecret.wav", "/samples/kicks/../../secret.wav", "/samples/..%2Fout/x.wav", "/samples/../out/x.wav",
                            "/samples/kicks%5Cone.wav", "/samples/kicks/sub/more/one.wav", "/samples/.hid/one.wav", "/samples/kicks/.one.wav", "/samples/kicks", "/samples/kicks/", "/samples/", "/samples",
                            "/songs/quiet%20road.1.rev", "/songs/..%2Fsecret.wav", "/songs/deleted/x.song", "/chords/..%2Fsongs%2Fquiet%20road.song", "/bounces/..%2Fsecret.wav", "/bounces/sub/mix.wav",
                            "/elsewhere/a.wav", "/out/x.wav", "/secret.wav", "/samples/a.wav%00.song", "/songs/a.wav"})
        CHECK(del(port, door + bad).status == 400);
    CHECK(exists(root + "/secret.wav") && exists(out + "/x.wav") && exists(samples + "/kicks/one.wav") && exists(songs + "/quiet road.1.rev") && exists(samples + "/a.wav"));
    // Only a file: not a folder with a file's name, not a link to somewhere else, not a file inside a link.
    mkdir((samples + "/dir.wav").c_str(), 0755);
    CHECK(symlink((root + "/secret.wav").c_str(), (samples + "/link.wav").c_str()) == 0 && symlink(out.c_str(), (samples + "/linked").c_str()) == 0);
    CHECK(del(port, door + "/samples/dir.wav").status == 404 && exists(samples + "/dir.wav"));
    CHECK(del(port, door + "/samples/link.wav").status == 404 && exists(samples + "/link.wav") && exists(root + "/secret.wav"));
    CHECK(del(port, door + "/samples/linked/x.wav").status == 404 && exists(out + "/x.wav"));
    CHECK(transfer.received() == received);
    // One that is there goes. Its folder stays, with the last one too.
    a = del(port, door + "/samples/kicks/one.wav");
    CHECK(a.status == 200 && a.body == "deleted\n" && !exists(samples + "/kicks/one.wav") && exists(samples + "/kicks/two.wav") && transfer.received() == received + 1);
    CHECK(del(port, door + "/samples/kicks/one.wav").status == 404); // twice is not there the second time
    CHECK(del(port, door + "/samples/kicks%2Ftwo.wav").status == 200 && exists(samples + "/kicks"));
    CHECK(get(port, door + "/list").body.find("\"kicks\"") != std::string::npos);
    CHECK(del(port, door + "/folders/kicks").status == 200 && !exists(samples + "/kicks") && exists(samples));
    CHECK(get(port, door + "/list").body.find("kicks") == std::string::npos);
    // A song goes where the handheld puts a deleted one, with its revs and nobody else's.
    CHECK(del(port, door + "/songs/quiet%20road.song").status == 200 && !exists(songs + "/quiet road.song") && !exists(songs + "/quiet road.1.rev") && !exists(songs + "/quiet road.12.rev"));
    CHECK(readTextFile(songs + "/deleted/quiet road.song", kept) && kept == song && exists(songs + "/deleted/quiet road.1.rev") && exists(songs + "/deleted/quiet road.12.rev"));
    CHECK(exists(songs + "/quiet roadster.song") && exists(songs + "/quiet roadster.1.rev") && exists(songs + "/quiet road.x.rev") && exists(songs + "/loud roads.1.rev")); // that last name is as long as the deleted song's
    CHECK(del(port, door + "/songs/quiet%20road.song").status == 404);
    // Another "quiet road", sent and deleted: the first one in "deleted" is not written over.
    const std::string second = "apotheca-song 1\ntempo 150\n";
    CHECK(put(port, door + "/songs/quiet%20road.song", second).status == 200);
    CHECK(del(port, door + "/songs/quiet%20road.song").status == 200 && !exists(songs + "/quiet road.song"));
    CHECK(readTextFile(songs + "/deleted/quiet road.song", kept) && kept == song);
    CHECK(readTextFile(songs + "/deleted/quiet road 2.song", kept) && kept == second);
    // A chord pack and a bounce.
    CHECK(del(port, door + "/chords/sent.json").status == 200 && !exists(chords + "/sent.json") && exists(chords));
    CHECK(put(port, door + "/bounces/new.wav", wav).status == 405 && !exists(bounces + "/new.wav")); // nothing is sent there
    CHECK(del(port, door + "/bounces/mix.wav").status == 200 && !exists(bounces + "/mix.wav") && exists(bounces));
    received = transfer.received();

    // ---- renaming and moving a recording ----
    // Refused: no number, nowhere to go, somewhere it may not go, not there, and only recordings.
    CHECK(post(port, "/samples/a.wav", "c.wav").status == 403);
    CHECK(raw(port, "POST " + door + "/samples/a.wav HTTP/1.1\r\nContent-Length: 0\r\n\r\n").status == 400);
    for (const char* bad : {"", "c", "c.json", "c.song", "..%2Fc.wav", "../c.wav", "..%2Fout%2Fc.wav", "../out/c.wav", "/c.wav", "%2Fc.wav", "x/y/z/c.wav", "x//c.wav", "x/.y/c.wav", "x/..%2Fc.wav", "x/../c.wav", ".x/c.wav", "x/.c.wav", "x%5Cc.wav",
                            "x/.wav", "/tmp/c.wav", "a%20folder%20name%20that%20is%20far%20too%20long/c.wav", "c.wav%00", "c%0A.wav", "x:y/c.wav"})
        CHECK(post(port, door + "/samples/a.wav", bad).status == 400);
    CHECK(post(port, door + "/samples/a.wav", "x/" + std::string(57, 'n') + ".wav").status == 400 && !exists(samples + "/x")); // 60 at most, in a folder as out of one
    CHECK(post(port, door + "/samples/a.wav", "kicks/" + std::string(58, 'n') + ".wav").status == 400); // and 63 with its folders
    {
        // A long name the handheld carried into a folder (its list lets any recording go into one, and has no
        // rename): the page lists it, and can move it and delete it. Held to 32 letters in a folder, it was
        // gone from the page, which then answered 400 for it.
        const std::string longer(40, 'm'), there = "kicks/" + longer + ".wav";
        mkdir((samples + "/kicks").c_str(), 0755);
        CHECK(writeTextFile(samples + "/" + there, wav));
        CHECK(get(port, door + "/list").body.find("\"" + there + "\"") != std::string::npos);
        CHECK(post(port, door + "/samples/" + there, longer + ".wav").status == 200 && exists(samples + "/" + longer + ".wav") && !exists(samples + "/" + there));
        CHECK(post(port, door + "/samples/" + longer + ".wav", there).status == 200 && exists(samples + "/" + there));
        CHECK(del(port, door + "/samples/" + there).status == 200 && !exists(samples + "/" + there));
        received = transfer.received();
    }
    for (const char* bad : {"/samples/..%2Fsecret.wav", "/samples/../secret.wav", "/samples/x/y/z/a.wav", "/samples/.a.wav", "/elsewhere/a.wav", "/samples/kicks%5Ca.wav"}) CHECK(post(port, door + bad, "c.wav").status == 400);
    CHECK(post(port, door + "/samples/missing.wav", "c.wav").status == 404 && post(port, door + "/samples/dir.wav", "c.wav").status == 404);
    CHECK(post(port, door + "/samples/link.wav", "c.wav").status == 404 && post(port, door + "/samples/linked/x.wav", "c.wav").status == 404 && exists(out + "/x.wav"));
    CHECK(post(port, door + "/samples/a.wav", "linked/c.wav").status == 400 && !exists(out + "/c.wav")); // not into a link to somewhere else
    CHECK(post(port, door + "/songs/quiet%20roadster.song", "c.wav").status == 405 && exists(songs + "/quiet roadster.song") && !exists(songs + "/c.wav"));
    writeTextFile(bounces + "/mix.wav", wav);
    CHECK(post(port, door + "/bounces/mix.wav", "c.wav").status == 405 && exists(bounces + "/mix.wav"));
    // Nothing is written over.
    a = post(port, door + "/samples/a.wav", "b.wav");
    CHECK(a.status == 409 && readTextFile(samples + "/a.wav", kept) && kept == wav && readTextFile(samples + "/b.wav", kept) && kept == other);
    CHECK(post(port, door + "/samples/a.wav", "dir.wav").status == 409);
    CHECK(exists(samples + "/a.wav") && !exists(samples + "/c.wav") && !exists(root + "/c.wav") && !exists(out + "/c.wav") && !exists(samples + "/x") && transfer.received() == received);
    // A new name; then into a folder that comes into being for it; then to another, and the first folder stays.
    a = post(port, door + "/samples/a.wav", "c%20new.wav");
    CHECK(a.status == 200 && a.body == "moved\n" && !exists(samples + "/a.wav") && readTextFile(samples + "/c new.wav", kept) && kept == wav && transfer.received() == received + 1);
    CHECK(post(port, door + "/samples/c%20new.wav", "new%20place/c.wav").status == 200 && !exists(samples + "/c new.wav") && readTextFile(samples + "/new place/c.wav", kept) && kept == wav);
    CHECK(post(port, door + "/samples/b.wav", "new%20place%2Fb.wav").status == 200 && exists(samples + "/new place/b.wav"));
    CHECK(post(port, door + "/samples/new%20place/c.wav", "empty/c.wav").status == 200 && exists(samples + "/empty/c.wav") && exists(samples + "/new place/b.wav"));
    // Two levels down, both folders coming into being for it; on to another inner folder, and the first inner one stays;
    // then out, and both stay. Not where all of it would be too long a name for a song.
    CHECK(post(port, door + "/samples/empty/c.wav", "drums/kicks/c.wav").status == 200 && readTextFile(samples + "/drums/kicks/c.wav", kept) && kept == wav);
    CHECK(post(port, door + "/samples/drums/kicks/c.wav", "drums%2Fsnares%2Fc.wav").status == 200 && exists(samples + "/drums/snares/c.wav") && exists(samples + "/drums/kicks"));
    CHECK(post(port, door + "/samples/drums/snares/c.wav", "twenty%20letters%20long%20a/twenty%20letters%20long%20b/" + std::string(20, 'c') + ".wav").status == 400 && !exists(samples + "/twenty letters long a"));
    CHECK(post(port, door + "/samples/drums/snares/c.wav", "linked/in/c.wav").status == 400 && !exists(out + "/in"));
    CHECK(post(port, door + "/samples/drums/snares/missing.wav", "c.wav").status == 404);
    CHECK(post(port, door + "/samples/drums/snares/c.wav", "empty/c.wav").status == 200 && exists(samples + "/empty/c.wav") && exists(samples + "/drums/snares") && exists(samples + "/drums/kicks"));
    CHECK(del(port, door + "/folders/drums").status == 409 && del(port, door + "/folders/drums/kicks").status == 200 && del(port, door + "/folders/drums/snares").status == 200 && del(port, door + "/folders/drums").status == 200 && !exists(samples + "/drums"));
    // The header in small letters, with spaces round what it says; and back out to the loose ones.
    a = raw(port, "POST " + door + "/samples/new%20place/b.wav HTTP/1.1\r\nx-to:   B.WAV  \r\nHost: x\r\n\r\n");
    CHECK(a.status == 200 && readTextFile(samples + "/B.WAV", kept) && kept == other && exists(samples + "/new place"));
    CHECK(del(port, door + "/folders/new%20place").status == 200 && !exists(samples + "/new place"));
    // To the name it has: nothing happens, and nothing is lost.
    CHECK(post(port, door + "/samples/empty/c.wav", "empty/c.wav").status == 200 && readTextFile(samples + "/empty/c.wav", kept) && kept == wav);
    a = get(port, door + "/list");
    CHECK(a.body.find(",\"samples\":[\"B.WAV\",\"dir.wav\",\"link.wav\",\"empty/c.wav\",\"linked/x.wav\"],") != std::string::npos);
    CHECK(exists(root + "/secret.wav") && exists(out + "/x.wav"));
}

// The address is asked of the system at most once a second, but a server started again (another PIN)
// is said at once, on the same frame (review 2026-11-23).
void testTheAddressIsKeptAndRenewed() {
    const std::string root = tempFolder("transfer");
    std::unique_ptr<Engine> engine(new Engine);
    App app(*engine);
    Session& session = app.session();
    session.useSongFolder(root + "/songs", 3);
    session.useSampleFolder(root + "/samples");
    CHECK(session.toggleTransfer(5) && session.transferOn());
    const std::string first = session.transferAddress();
    CHECK(!first.empty() && session.transferAddress() == first);
    CHECK(!session.toggleTransfer(5) && !session.transferOn()); // off
    CHECK(session.toggleTransfer(77) && session.transferOn());  // on again: another PIN
    const std::string again = session.transferAddress();
    CHECK(again.substr(again.rfind('/')) != first.substr(first.rfind('/')));
    session.toggleTransfer(5);
}

void testTurningItOnFromTheDevice() {
    const std::string root = tempFolder("transfer");
    std::unique_ptr<Engine> engine(new Engine);
    Input input;
    App app(*engine);
    Session& session = app.session();
    Uint32 clock = 1000;
    const auto key = [&](SDL_Keycode code) {
        for (bool down : {true, false}) {
            SDL_Event event = {};
            event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
            event.key.keysym.sym = code;
            ButtonEvent press;
            if (input.handle(event, press)) app.onButton(press, input);
        }
    };
    // With no folders to put files in, it stays off.
    CHECK(!session.toggleTransfer(1) && !session.transferOn());
    session.useSongFolder(root + "/songs", 3);
    session.useSampleFolder(root + "/samples");
    session.useChordFolder(root + "/chords");
    const std::size_t packsShipped = 1 + shippedPacks().size(); // the built-in one and those compiled in
    CHECK(session.packs.size() == packsShipped);

    // L1 in the song list turns it on.
    session.view = View::Song;
    app.update(input, clock += 16);
    key(SDLK_q); // L1 outside the list: not this
    CHECK(!session.transferOn());
    key(SDLK_BACKSPACE);
    key(SDLK_q);
    CHECK(session.transferOn() && app.song().listingSongs());
    const std::string address = session.transferAddress();
    const std::size_t colon = address.find(':'), slash = address.find('/');
    CHECK(slash != std::string::npos);
    const int port = colon == std::string::npos ? 80 : std::atoi(address.c_str() + colon + 1); // (none on port 80, where a desk lets it: a browser asks it itself)
    const std::string door = address.substr(slash);
    CHECK(get(port, door).status == 200);
    // A recording sent to it lands in the sample folder, where the kit screen looks.
    CHECK(put(port, door + "/samples/sent.wav", aWav()).status == 200);
    CHECK(session.sampleNames() == std::vector<std::string>({"sent"}));
    // A chord pack sent to it is there to pick from on the next frame.
    CHECK(put(port, door + "/chords/sent.json", kPack).status == 200);
    app.update(input, clock += 16);
    CHECK(session.packs.size() == packsShipped + 1);
    bool sentIsThere = false;
    for (const ChordPack& pack : session.packs) sentIsThere = sentIsThere || pack.name == "Sent";
    CHECK(sentIsThere);
    // Deleted from the page, it is gone from the list on the next frame too.
    CHECK(del(port, door + "/chords/sent.json").status == 200);
    app.update(input, clock += 16);
    CHECK(session.packs.size() == packsShipped);
    // A song sent to it is in the list the next time the list is opened.
    CHECK(put(port, door + "/songs/from%20afar.song", "apotheca-song 1\ntrack drums\nscene 1\nhit 1 1 1\n").status == 200);
    bool listed = false;
    for (const std::string& name : session.songNames()) listed = listed || name == "from afar";
    CHECK(listed);
    // L1 again: off, and nobody is listening.
    key(SDLK_q);
    CHECK(!session.transferOn() && get(port, door).status == 0);
    // On, then the session goes away: it is turned off with it.
    int lastPort = 0;
    std::string lastDoor;
    {
        std::unique_ptr<Engine> other(new Engine);
        App second(*other);
        second.session().useSongFolder(root + "/songs", 3);
        second.session().useSampleFolder(root + "/samples");
        CHECK(second.session().toggleTransfer(7));
        const std::string a = second.session().transferAddress();
        lastPort = portOf(a);
        lastDoor = a.substr(a.find('/'));
        CHECK(get(lastPort, lastDoor).status == 200);
    }
    CHECK(get(lastPort, lastDoor).status == 0);
}

// A file that passes for a program on this machine (or another), of a size.
std::string aProgram(unsigned machine, std::size_t size = 200 * 1024) {
    std::string b(size, '\0');
    b[0] = 0x7F; b[1] = 'E'; b[2] = 'L'; b[3] = 'F';
    b[4] = 2;  // 64-bit
    b[5] = 1;  // low byte first
    b[16] = 3; // a program that can be loaded anywhere
    b[18] = static_cast<char>(machine & 255);
    b[19] = static_cast<char>(machine >> 8);
    for (std::size_t i = 64; i < size; ++i) b[i] = static_cast<char>(i * 31);
    return b;
}
#if defined(__aarch64__)
const unsigned kThisMachine = 183, kAnotherMachine = 62;
#else
const unsigned kThisMachine = 62, kAnotherMachine = 183;
#endif

void testUpdatingOverWiFi() {
    // What counts as a program for this machine.
    const std::string program = aProgram(kThisMachine);
    CHECK(isProgramForThisMachine(program));
    CHECK(!isProgramForThisMachine(aProgram(kAnotherMachine)));     // for a different processor
    CHECK(!isProgramForThisMachine(aProgram(kThisMachine, 4000)));  // far too small to be Apotheca
    CHECK(!isProgramForThisMachine("") && !isProgramForThisMachine(std::string(200000, 'x')) && !isProgramForThisMachine(aWav(3.f)));
    for (std::size_t at : {0u, 1u, 3u, 4u, 5u, 16u}) {
        std::string spoiled = program;
        spoiled[at] = 9;
        CHECK(!isProgramForThisMachine(spoiled));
    }

    const std::string root = tempFolder("transfer");
    const std::string programs = root + "/apotheca";
    mkdir(programs.c_str(), 0755);
    writeTextFile(programs + "/apotheca", "the one running now");
    writeTextFile(programs + "/apotheca.pending", "left over from last time");

    std::unique_ptr<Engine> engine(new Engine);
    Input input;
    App app(*engine);
    Session& session = app.session();
    Uint32 clock = 1000;
    const auto key = [&](SDL_Keycode code, bool down) {
        SDL_Event event = {};
        event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        event.key.keysym.sym = code;
        ButtonEvent press;
        if (input.handle(event, press)) app.onButton(press, input);
    };
    const auto tap = [&](SDL_Keycode code) { key(code, true); key(code, false); };
    const auto frames = [&](int count) { for (int i = 0; i < count; ++i) app.update(input, clock += 16); };
    const SDL_Keycode A = SDLK_x, B = SDLK_z, START = SDLK_RETURN;
    session.useSongFolder(root + "/songs", 3);
    session.useSampleFolder(root + "/samples");

    // Before the program's folder is known, an update is refused.
    CHECK(session.toggleTransfer(5));
    std::string address = session.transferAddress();
    int port = portOf(address);
    std::string door = address.substr(address.find('/'));
    CHECK(put(port, door + "/update/apotheca", program).status == 400);
    session.toggleTransfer(5);
    session.useProgramFolder(programs);
    CHECK(!exists(programs + "/apotheca.pending")); // one never answered last time does not linger
    CHECK(session.toggleTransfer(6));
    address = session.transferAddress();
    port = portOf(address);
    door = address.substr(address.find('/'));

    // What is refused: no number, the wrong processor, not a program, too big, the wrong way of asking.
    CHECK(put(port, "/update/apotheca", program).status == 403);
    CHECK(put(port, door + "/update/apotheca", aProgram(kAnotherMachine)).status == 400);
    CHECK(put(port, door + "/update/apotheca", "#!/bin/sh\nrm -rf /\n").status == 400);
    CHECK(put(port, door + "/update/apotheca", aWav()).status == 400);
    CHECK(raw(port, "PUT " + door + "/update/apotheca HTTP/1.1\r\nContent-Length: 40000000\r\n\r\n\x7f" "ELF").status == 413);
    CHECK(raw(port, "PUT " + door + "/update/apotheca HTTP/1.1\r\n\r\n" + program).status == 411);
    CHECK(get(port, door + "/update/apotheca").status == 405);
    CHECK(put(port, door + "/update/other", program).status == 400 && put(port, door + "/update/..%2Fapotheca", program).status == 400);
    frames(2);
    CHECK(!session.updateWaiting() && !exists(programs + "/apotheca.pending") && !exists(programs + "/apotheca.new"));

    // A real one is only set aside. Nothing is in place for the next start yet.
    Answer a = put(port, door + "/update/apotheca", program);
    CHECK(a.status == 200 && a.body.find("hold A") != std::string::npos);
    std::string kept;
    CHECK(readTextFile(programs + "/apotheca.pending", kept) && kept == program);
    CHECK(!exists(programs + "/apotheca.new"));
    CHECK(readTextFile(programs + "/apotheca", kept) && kept == "the one running now");
    frames(1);
    CHECK(session.updateWaiting() && session.updateMegabytes() > 0.19f && session.updateMegabytes() < 0.21f);

    // The handheld asks, and nothing else happens until it is answered.
    session.view = View::Pattern;
    tap(START);
    CHECK(!app.project().playing);
    tap(SDLK_RIGHT);
    CHECK(app.drums().cursorStep() == 0);
    // A tap of A is not enough; nor is holding it for most of a second.
    tap(A);
    frames(80);
    CHECK(session.updateWaiting() && !exists(programs + "/apotheca.new") && app.drums().level(0, 0) == 0.f);
    key(A, true);
    frames(50);
    key(A, false);
    frames(80);
    CHECK(session.updateWaiting() && !exists(programs + "/apotheca.new"));
    // B held a second deletes it (G40: a tap of B threw it away, while accepting took a hold). A tap,
    // or most of a second, is not enough; nor is a hold that another button calls off.
    tap(B);
    frames(80);
    CHECK(session.updateWaiting() && exists(programs + "/apotheca.pending") && !app.updateDeleting());
    key(B, true);
    frames(50);
    CHECK(app.updateDeleting());
    key(B, false);
    frames(80);
    CHECK(session.updateWaiting() && !app.updateDeleting());
    key(B, true);
    frames(30);
    tap(START); // any other press calls the delete off
    frames(60);
    CHECK(session.updateWaiting() && !app.updateDeleting() && !app.project().playing);
    key(B, false);
    // A and B: the one pressed last is the one that fills. A held, then B: A's hold is called off.
    key(A, true);
    frames(30);
    key(B, true);
    frames(50);
    CHECK(session.updateWaiting() && !exists(programs + "/apotheca.new") && app.updateDeleting());
    key(A, false);
    key(B, false);
    frames(80);
    // B held, then A: B's is called off, and A's is not finished either (let go at 0.8 s).
    key(B, true);
    frames(30);
    key(A, true);
    frames(50);
    CHECK(session.updateWaiting() && !app.updateDeleting());
    key(A, false);
    key(B, false);
    frames(80);
    CHECK(session.updateWaiting() && !exists(programs + "/apotheca.new") && exists(programs + "/apotheca.pending"));
    key(B, true);
    frames(61);
    CHECK(session.updateWaiting());
    frames(4);
    CHECK(!session.updateWaiting() && !exists(programs + "/apotheca.pending") && !exists(programs + "/apotheca.new"));
    key(B, false);
    frames(2);
    tap(SDLK_RIGHT); // the buttons are the screen's again
    CHECK(app.drums().cursorStep() == 1 && app.updateSaid() == 0);
    CHECK(!session.updateReady() && !ui::gUpdateReady); // thrown away: nothing waits for a start

    // Sent again, and A held for the whole second: accepted. It is in place
    // for the next start; the one running is untouched.
    const std::string newer = aProgram(kThisMachine, 300 * 1024);
    CHECK(put(port, door + "/update/apotheca", program).status == 200);
    CHECK(put(port, door + "/update/apotheca", newer).status == 200); // a second one before any answer takes the first one's place
    frames(1);
    CHECK(session.updateWaiting());
    key(A, true);
    frames(61);
    CHECK(session.updateWaiting());
    frames(4);
    CHECK(!session.updateWaiting() && app.updateSaid() == 1);
    key(A, false);
    CHECK(readTextFile(programs + "/apotheca.new", kept) && kept == newer && !exists(programs + "/apotheca.pending"));
    CHECK(readTextFile(programs + "/apotheca", kept) && kept == "the one running now");
    CHECK(app.drums().level(0, 1) == 0.f); // letting go of A did not place a hit
    CHECK(session.updateReady());
    frames(320);
    CHECK(app.updateSaid() == 0); // the message goes after a few seconds
    CHECK(session.updateReady() && ui::gUpdateReady); // but the bar says RESTART TO UPDATE until the next start

    // One nobody answers goes when WiFi is turned off.
    CHECK(put(port, door + "/update/apotheca", program).status == 200);
    frames(1);
    CHECK(session.updateWaiting());
    session.toggleTransfer(1);
    CHECK(!session.updateWaiting() && !exists(programs + "/apotheca.pending"));
    CHECK(session.updateReady()); // the one accepted before is still in place
    // The volume is kept beside the program, and comes back at the next start.
    session.loadVolume(0.4f);
    CHECK(std::fabs(session.volume() - 0.4f) < 1e-4f && !exists(programs + "/volume.txt")); // nothing kept yet: the quiet default
    session.setVolume(0.7f);
    session.keepSettingsNow(); // (written once it has stood still a second: kKeepRestMs)
    CHECK(readTextFile(programs + "/volume.txt", kept) && kept == "70\n");
    {
        std::unique_ptr<Engine> next(new Engine);
        App later(*next);
        later.session().useProgramFolder(programs);
        CHECK(!later.session().updateReady()); // a new start: nothing to say
        later.update(input, clock += 16);
        CHECK(!ui::gUpdateReady);
        later.session().loadVolume(0.4f);
        CHECK(std::fabs(later.session().volume() - 0.7f) < 1e-4f);
    }
    writeTextFile(programs + "/volume.txt", "nonsense");
    session.loadVolume(0.4f);
    CHECK(session.volume() == 0.f || std::fabs(session.volume() - 0.4f) < 1e-4f); // rubbish in the file is not loud
    // The program tells the launcher "this start worked" by taking its mark away.
    writeTextFile(programs + "/update-trying", "");
    session.startedFine();
    CHECK(!exists(programs + "/update-trying"));
}

} // namespace

// A card that will not rename a file into another folder: the move still happens, the long way.
static void testMovingWhereRenameIsRefused() {
    const std::string root = tempFolder("transfer"), samples = root + "/samples", songs = root + "/songs", chords = root + "/chords";
    mkdir(samples.c_str(), 0755);
    mkdir((samples + "/kicks").c_str(), 0755);
    const std::string wav = aWav();
    writeTextFile(samples + "/thud.wav", wav);
    writeTextFile(samples + "/kicks/there.wav", wav);
    Transfer transfer;
    CHECK(transfer.start(samples, songs, chords, 0, 4242));
    const int port = transfer.port();
    const std::string door = "/" + transfer.pin();
    Transfer::renameBroken = true;
    Answer a = raw(port, "POST " + door + "/samples/thud.wav HTTP/1.1\r\nX-To: kicks/thud.wav\r\nContent-Length: 0\r\n\r\n");
    std::string kept;
    CHECK(a.status == 200 && a.body.find("moved") == 0);
    CHECK(!exists(samples + "/thud.wav") && readTextFile(samples + "/kicks/thud.wav", kept) && kept == wav);
    // A name that is taken is still refused, and nothing is written over or lost.
    writeTextFile(samples + "/other.wav", wav + "x");
    a = raw(port, "POST " + door + "/samples/other.wav HTTP/1.1\r\nX-To: kicks/there.wav\r\nContent-Length: 0\r\n\r\n");
    CHECK(a.status == 409 && exists(samples + "/other.wav") && readTextFile(samples + "/kicks/there.wav", kept) && kept == wav);
    // Out of a folder, and into a new one: the emptied folder goes, the new one is made.
    a = raw(port, "POST " + door + "/samples/kicks/there.wav HTTP/1.1\r\nX-To: fresh/there.wav\r\nContent-Length: 0\r\n\r\n");
    CHECK(a.status == 200 && exists(samples + "/fresh/there.wav") && !exists(samples + "/kicks/there.wav"));
    Transfer::renameBroken = false;
    transfer.stop();
}


// A recording renamed, moved or deleted from the page while a song that uses it is open.
static void testTheOpenSongFollows() {
    const std::string root = tempFolder("transfer"), samples = root + "/samples";
    mkdir(samples.c_str(), 0755);
    mkdir((samples + "/kicks").c_str(), 0755);
    const auto steady = [](float seconds) { return std::vector<float>(static_cast<std::size_t>(seconds * 48000.f), 0.25f); };
    writeWav(samples + "/thud.wav", steady(0.5f), 48000);
    writeWav(samples + "/kicks/snap.wav", steady(0.2f), 48000);
    writeWav(samples + "/pad.wav", steady(0.3f), 48000);
    std::unique_ptr<Engine> engine(new Engine);
    Input input;
    App app(*engine);
    Session& session = app.session();
    Project& project = app.project();
    Uint32 clock = 1000;
    // A frame of the screen and some sound with it: a test that never renders never empties the queue.
    const auto frames = [&](int count) {
        std::vector<float> out(2 * 512);
        for (int i = 0; i < count; ++i) {
            app.update(input, clock += 16);
            engine->render(out.data(), 512);
        }
    };
    // How long a lane (or, with a key, a sampler track's note) sounds for, in frames of sound.
    const auto sounds = [&](int track, int lane, int key = -1) {
        std::vector<float> out(2 * 100000);
        engine->render(out.data(), 100000); // let anything before die away
        Command c;
        c.type = key < 0 ? Command::Trigger : Command::NoteOn;
        c.track = track;
        c.a = key < 0 ? lane : key;
        c.value = 1.f;
        engine->send(c);
        engine->render(out.data(), 100000);
        int first = -1, last = -1;
        for (int i = 0; i < 100000; ++i) {
            if (out[2 * static_cast<std::size_t>(i)] == 0.f) continue;
            if (first < 0) first = i;
            last = i;
        }
        return first < 0 ? 0 : last - first + 1;
    };
    session.useSongFolder(root + "/songs", 3);
    session.useSampleFolder(samples);
    session.useChordFolder(root + "/chords");
    const int drum0 = sounds(0, 0), drum2 = sounds(0, 2); // the built-in drums on those lanes
    session.setLaneSample(0, 0, "thud");
    session.setLaneSample(0, 1, "thud");
    session.setLaneSample(0, 2, "kicks/snap");
    session.setLaneSample(0, 3, "pad");
    session.setLaneSample(0, 5, "never was");
    session.setLaneSample(0, kDrumLanes - 1, "thud"); // the last lane there is: a loop that stops one short misses it
    CHECK(session.addTrack(TrackKind::Sampler) && session.addTrack(TrackKind::Sampler) && session.addTrack(TrackKind::Phazed));
    session.setTrackSample(1, "pad");
    session.finishStretching();
    session.setTrackSample(2, "thud");
    session.finishStretching();
    std::snprintf(project.tracks[3].laneSample[0], sizeof project.tracks[3].laneSample[0], "thud"); // left over on a track that is no drum machine: not a lane
    std::snprintf(project.tracks[3].sample, sizeof project.tracks[3].sample, "thud");
    frames(4);
    const int thud = sounds(0, 0), snap = sounds(0, 2), pad = sounds(0, 3), padNote = sounds(1, 0, 60);
    CHECK(std::abs(thud - 24000) < 600 && std::abs(snap - 9600) < 600 && std::abs(pad - 14400) < 600 && padNote > 4800);
    CHECK(thud != drum0 && snap != drum2);
    CHECK(session.laneSound(0, 5).missing && !session.laneSound(0, 0).missing);
    const auto lane = [&](int l) { return std::string(project.tracks[0].laneSample[l]); };
    const auto version = [&](int t, int l) { return session.laneSound(t, l).version; };

    CHECK(session.toggleTransfer(9));
    const std::string address = session.transferAddress();
    const int port = portOf(address);
    const std::string door = address.substr(address.find('/'));

    // Moved into a folder under a new name: both lanes and the sampler track that used it use the
    // new name on the next frame. The others are as they were.
    const unsigned v0 = version(0, 0), v1 = version(0, 1), v2 = version(0, 2), vs = version(2, 0);
    const std::shared_ptr<const std::vector<float>> held = session.laneSound(0, 0).recording;
    CHECK(post(port, door + "/samples/thud.wav", "kicks/big%20boom.wav").status == 200);
    CHECK(lane(0) == "thud"); // not from the server's thread: when the program next looks
    frames(1);
    CHECK(lane(0) == "kicks/big boom" && lane(1) == "kicks/big boom" && lane(2) == "kicks/snap" && lane(3) == "pad" && lane(5) == "never was");
    CHECK(std::string(project.tracks[2].sample) == "kicks/big boom" && std::string(project.tracks[1].sample) == "pad");
    CHECK(lane(kDrumLanes - 1) == "kicks/big boom" && !session.laneSound(0, kDrumLanes - 1).missing && sounds(0, kDrumLanes - 1) == thud);
    CHECK(std::string(project.tracks[3].laneSample[0]) == "thud" && std::string(project.tracks[3].sample) == "thud");
    // Nothing was read again: the very sound that was playing plays on.
    CHECK(version(0, 0) == v0 && version(0, 1) == v1 && version(0, 2) == v2 && version(2, 0) == vs && session.laneSound(0, 0).recording == held);
    CHECK(!session.laneSound(0, 0).missing && !session.laneSound(0, 1).missing && !session.trackSound(2).missing);
    CHECK(sounds(0, 0) == thud && sounds(0, 1) == thud && sounds(0, 2) == snap && std::abs(sounds(2, 0, 60) - sounds(1, 0, 60) * 5 / 3) < 2400);
    // The song is kept with the new name, as any change is: within a couple of seconds.
    frames(140);
    std::string kept;
    CHECK(readTextFile(root + "/songs/" + session.songName() + ".song", kept));
    CHECK(kept.find("\nsample 1 0 kicks/big boom\n") != std::string::npos && kept.find("\nsample 2 0 kicks/big boom\n") != std::string::npos);
    CHECK(kept.find("thud") == std::string::npos && kept.find("\nsample 6 0 never was\n") != std::string::npos);
    {
        // Opened afresh, it finds its recordings.
        std::unique_ptr<Engine> otherEngine(new Engine);
        App other(*otherEngine);
        other.session().useSampleFolder(samples);
        other.session().useSongFolder(root + "/songs", 3);
        CHECK(std::string(other.project().tracks[0].laneSample[1]) == "kicks/big boom");
        CHECK(!other.session().laneSound(0, 0).missing && !other.session().laneSound(0, 1).missing && !other.session().trackSound(2).missing);
        CHECK(other.session().laneSound(0, 5).missing);
    }
    // Renamed where it is, then again before the program has looked: it follows both, in order.
    CHECK(post(port, door + "/samples/pad.wav", "warm.wav").status == 200);
    CHECK(post(port, door + "/samples/warm.wav", "pads/warm.wav").status == 200);
    frames(1);
    CHECK(lane(3) == "pads/warm" && std::string(project.tracks[1].sample) == "pads/warm" && lane(0) == "kicks/big boom");
    CHECK(sounds(0, 3) == pad && sounds(1, 0, 60) == padNote && !session.trackSound(1).missing);
    // One that was refused changes nothing.
    CHECK(post(port, door + "/samples/kicks/snap.wav", "pads/warm.wav").status == 409);
    CHECK(post(port, door + "/samples/nothing.wav", "kicks/snap2.wav").status == 404);
    frames(1);
    CHECK(lane(2) == "kicks/snap" && lane(3) == "pads/warm");

    // Deleted from the page: the lane keeps the name and says the file is missing, now and not
    // only when the song is next opened. The built-in drum plays. The sampler track is silent.
    CHECK(del(port, door + "/samples/kicks/snap.wav").status == 200 && del(port, door + "/samples/pads/warm.wav").status == 200);
    frames(1);
    CHECK(lane(2) == "kicks/snap" && session.laneSound(0, 2).missing && sounds(0, 2) == drum2);
    CHECK(lane(3) == "pads/warm" && session.laneSound(0, 3).missing);
    CHECK(std::string(project.tracks[1].sample) == "pads/warm" && session.trackSound(1).missing && sounds(1, 0, 60) == 0);
    CHECK(!session.laneSound(0, 0).missing && sounds(0, 0) == thud && !session.trackSound(2).missing); // the others are untouched
    // Sent again by that name, it is back on the next frame. One sent by another name wakes nothing.
    const unsigned before = version(0, 0), waiting = version(0, 3);
    CHECK(put(port, door + "/samples/kicks/snap.wav", wavBytes(steady(0.1f), 48000)).status == 200);
    CHECK(put(port, door + "/samples/kicks/big%20boom.wav", wavBytes(steady(0.1f), 48000)).status == 200);
    frames(1);
    CHECK(!session.laneSound(0, 2).missing && std::abs(sounds(0, 2) - 4800) < 600);
    CHECK(session.laneSound(0, 3).missing && session.trackSound(1).missing && session.laneSound(0, 5).missing);
    CHECK(version(0, 3) == waiting); // and one still missing is not looked for each time some other file arrives
    // One that is playing is read again when a new file is sent over it: the page said it would take
    // its place. (It played the old sound until the song was opened again, and a bounce, which reads
    // the card, had the new one.) The sampler track that plays it too.
    CHECK(version(0, 0) != before && !session.laneSound(0, 0).missing && std::abs(sounds(0, 0) - 4800) < 600);
    CHECK(std::abs(session.trackSound(2).seconds - 0.1f) < 0.01f);
    CHECK(put(port, door + "/samples/kicks/big%20boom.wav", wavBytes(steady(0.5f), 48000)).status == 200); // and back as it was, for what follows
    frames(1);
    CHECK(sounds(0, 0) == thud);
    // A missing one whose file turns up under its name by a rename is read too.
    CHECK(put(port, door + "/samples/stray.wav", wavBytes(steady(0.4f), 48000)).status == 200);
    CHECK(post(port, door + "/samples/stray.wav", "never%20was.wav").status == 200);
    frames(1);
    CHECK(lane(5) == "never was" && !session.laneSound(0, 5).missing && std::abs(sounds(0, 5) - 19200) < 600);
    // Each change is followed once. A lane put back on the old name by hand stays there when the next thing happens.
    CHECK(put(port, door + "/samples/thud.wav", wavBytes(steady(0.1f), 48000)).status == 200);
    frames(1);
    session.setLaneSample(0, 4, "thud");
    CHECK(put(port, door + "/samples/other.wav", wavBytes(steady(0.1f), 48000)).status == 200);
    frames(1);
    CHECK(lane(4) == "thud" && lane(0) == "kicks/big boom");
    session.setLaneSample(0, 4, "");
    // A file ending .WAV is known by the same name.
    CHECK(post(port, door + "/samples/never%20was.wav", "LOUD.WAV").status == 200);
    frames(1);
    CHECK(lane(5) == "LOUD" && !session.laneSound(0, 5).missing);
    session.toggleTransfer(9);

    // Told directly: names that are no recording's change nothing, and an empty lane is not "sent" one.
    session.recordingChanged("LOUD", "../outside");
    session.recordingChanged("LOUD", "a/b/c/d");
    session.recordingChanged("", "");
    session.recordingChanged("kicks/../x", "fine");
    CHECK(lane(5) == "LOUD" && lane(4).empty() && lane(0) == "kicks/big boom");
    session.setLaneSample(0, 4, "../x"); // however a lane came by such a name, it is not followed out of the folder
    session.recordingChanged("../x", "fine");
    CHECK(lane(4) == "../x");
    session.setLaneSample(0, 4, "");
    const unsigned v4 = version(0, 4);
    session.recordingChanged("", "LOUD");
    session.recordingChanged("", "something");
    CHECK(lane(4).empty() && version(0, 4) == v4 && !session.laneSound(0, 4).missing);
    frames(2);
}

// The page's SPEED TEST: what the timing run prints, behind the number like everything else.
static void testTheSpeedTest() {
    const std::string root = tempFolder("transfer");
    Transfer transfer;
    CHECK(transfer.start(root + "/samples", root + "/songs", root + "/chords", 0, 4242));
    const int port = transfer.port();
    const std::string door = "/" + transfer.pin();
    const std::string was = Transfer::benchCommand;
    CHECK(was.empty()); // as made: this program itself, with --bench (selfCommand)
    {
        // The command runs THIS program through the shell, not the shell (0.534 ran /proc/self/exe
        // under popen, which is /bin/sh there: "Illegal option --").
        const std::string self = Transfer::selfCommand("--say-hello 2>&1");
        CHECK(self.find("/proc/self") == std::string::npos && self.find("transfer_test") != std::string::npos);
        std::string said;
        if (FILE* run = popen(self.c_str(), "r")) {
            char block[256];
            for (std::size_t got; (got = fread(block, 1, sizeof block, run)) > 0;) said.append(block, got);
            CHECK(pclose(run) == 0);
        }
        CHECK(said == "hello from transfer_test\n");
    }
    Transfer::benchCommand = "echo Phazed 4.2; echo JAX-EP 9.9";
    Answer a = raw(port, "GET " + door + "/bench HTTP/1.1\r\n\r\n");
    CHECK(a.status == 200 && a.body.find("Apotheca build ") == 0 && a.body.find("Phazed 4.2\nJAX-EP 9.9\n") != std::string::npos && a.body.find("did not finish") == std::string::npos);
    CHECK(raw(port, "GET /bench HTTP/1.1\r\n\r\n").status == 403); // not without the number
    CHECK(raw(port, "POST " + door + "/bench HTTP/1.1\r\nContent-Length: 0\r\n\r\n").body.find("Phazed") == std::string::npos); // only asked for, never sent to
    {
        // Each row is sent as it comes, not all at the end (0.536 sent nothing for minutes: a blank page).
        Transfer::benchCommand = "echo first row; sleep 3; echo second row";
        const int fd = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in where = {};
        where.sin_family = AF_INET;
        where.sin_port = htons(static_cast<uint16_t>(port));
        inet_pton(AF_INET, "127.0.0.1", &where.sin_addr);
        CHECK(connect(fd, reinterpret_cast<sockaddr*>(&where), sizeof where) == 0);
        const std::string ask = "GET " + door + "/bench HTTP/1.1\r\n\r\n";
        CHECK(send(fd, ask.data(), ask.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(ask.size()));
        const auto began = std::chrono::steady_clock::now();
        std::string got;
        char block[1024];
        while (got.find("first row\n") == std::string::npos) {
            const ssize_t n = recv(fd, block, sizeof block, 0);
            if (n <= 0) break;
            got.append(block, static_cast<std::size_t>(n));
        }
        const double waited = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
        CHECK(got.find("first row\n") != std::string::npos && waited < 2.0);
        CHECK(got.find("about four minutes") != std::string::npos && got.find("second row") == std::string::npos);
        for (ssize_t n = recv(fd, block, sizeof block, 0); n > 0; n = recv(fd, block, sizeof block, 0)) got.append(block, static_cast<std::size_t>(n));
        close(fd);
        CHECK(got.find("second row\n(done)\n") != std::string::npos);
    }
    Transfer::benchCommand = "echo half; exit 3";
    a = raw(port, "GET " + door + "/bench HTTP/1.1\r\n\r\n");
    CHECK(a.status == 200 && a.body.find("half\n") != std::string::npos && a.body.find("did not finish") != std::string::npos);
    Transfer::benchCommand = was;
    const std::string page = raw(port, "GET " + door + "/ HTTP/1.1\r\n\r\n").body;
    CHECK(page.find("/speed") != std::string::npos); // the page has the button: SPEED TEST's own page, which reads /bench
    const std::string speed = raw(port, "GET " + door + "/speed HTTP/1.1\r\n\r\n").body;
    CHECK(speed.find("/bench") != std::string::npos && speed.find("getReader") != std::string::npos && speed.find("@@") == std::string::npos);
    CHECK(page.find("@@") == std::string::npos && page.find("--teal") != std::string::npos); // the look filled in (web_look.cpp)
    // The lettering: none set, none served; set, served whole and kept by the browser. Only behind the number.
    CHECK(raw(port, "GET " + door + "/font.ttf HTTP/1.1\r\n\r\n").status == 404);
    CHECK(raw(port, "GET /font.ttf HTTP/1.1\r\n\r\n").status == 403);
    {
        Transfer lettered;
        lettered.setLettering(std::string("\0\1\0\0 the lettering", 18));
        CHECK(lettered.hasLettering() && lettered.start(root + "/samples", root + "/songs", root + "/chords", 0, 31));
        lettered.setLettering(""); // (not while it runs: the server's thread reads it)
        const Answer font = raw(lettered.port(), "GET /" + lettered.pin() + "/font.ttf HTTP/1.1\r\n\r\n");
        CHECK(font.status == 200 && font.body == std::string("\0\1\0\0 the lettering", 18) && font.head.find("font/ttf") != std::string::npos &&
              font.head.find("max-age=31536000") != std::string::npos);
        CHECK(raw(lettered.port(), "GET /" + lettered.pin() + "/list HTTP/1.1\r\n\r\n").head.find("no-store") != std::string::npos); // the rest is never kept
    }
    // And the parts that take a whole folder (their working is checked in a browser, by hand: see CLAUDE.md).
    CHECK(page.find("webkitdirectory") != std::string::npos && page.find("function planFolders") != std::string::npos && page.find("webkitGetAsEntry") != std::string::npos);
    // A recording sent into a folder that is not there yet makes the folder, spaces in the names and all: what a folder sent whole relies on.
    CHECK(put(port, door + "/samples/Drums%20Kicks/Kick%20808%2001.wav", aWav()).status == 200 && exists(root + "/samples/Drums Kicks/Kick 808 01.wav"));
}

// A song's lines that name a recording, changed where they stand and nothing else.
static void testRenamingInSongText() {
    typedef std::vector<std::pair<std::string, std::string>> Renames;
    const Renames one = {{"thud", "kicks/big boom"}};
    const std::string before = "apotheca-song 1\ntempo 97\nmystery thud\nsound thud\nsample 1 0 thud\ntrack drums\nsample 1 0 thud\nsample 2 16 kicks/snap\n"
                               "sample 8 4 thud\nsample 9 0 thud\nsample 0 0 thud\nsample 3 0 thudx\nsample 4 0 x/thud\nsample 6 0 thud \nsample 7 thud\nsound thud\n"
                               "future 1 2 thud\n\n  sample   5   0   thud\ntrack sampler\nsound thud\nsample 1 0 thud\nsampler 60 0 0\ntrack phazed\nsound thud\n"
                               "sample 1 0 thud\ntrack fromthefuture\nsound thud\nsample 1 0 thud\ntrack sampler\nsound  thud\r\ntrack sampler\nsound\ttwo words/thud\n"
                               "track sampler\nsound thud";
    const std::string after = "apotheca-song 1\ntempo 97\nmystery thud\nsound thud\nsample 1 0 thud\ntrack drums\nsample 1 0 kicks/big boom\nsample 2 16 kicks/snap\n"
                              "sample 8 4 kicks/big boom\nsample 9 0 thud\nsample 0 0 thud\nsample 3 0 thudx\nsample 4 0 x/thud\nsample 6 0 thud \nsample 7 thud\nsound thud\n"
                              "future 1 2 thud\n\n  sample   5   0   kicks/big boom\ntrack sampler\nsound kicks/big boom\nsample 1 0 thud\nsampler 60 0 0\ntrack phazed\nsound thud\n"
                              "sample 1 0 thud\ntrack fromthefuture\nsound thud\nsample 1 0 thud\ntrack sampler\nsound  kicks/big boom\r\ntrack sampler\nsound\ttwo words/thud\n"
                              "track sampler\nsound kicks/big boom"; // and no line end is added to a file that had none
    std::string text = before;
    CHECK(renameRecordings(text, one) && text == after); // ("sound  thud\r": a Windows line end, read as parseSong reads it)
    // What the program reads from it is the same song with the new name.
    std::unique_ptr<Project> was(new Project), now(new Project);
    CHECK(parseSong(before, *was) && parseSong(after, *now));
    CHECK(std::string(was->tracks[0].laneSample[0]) == "thud" && std::string(now->tracks[0].laneSample[0]) == "kicks/big boom");
    CHECK(std::string(now->tracks[0].laneSample[7]) == "kicks/big boom" && now->tracks[0].laneFit[7] == 4 && std::string(now->tracks[0].laneSample[4]) == "kicks/big boom");
    CHECK(std::string(now->tracks[1].sample) == "kicks/big boom" && std::string(now->tracks[0].laneSample[1]) == "kicks/snap" && now->tracks[0].laneFit[1] == 16);
    // Lines with none of the three words are passed over at a glance (review of G04): copied as they are, a
    // Windows line end too, and a word that only begins as one of them is not it. A tab after the word is white space.
    text = "apotheca-song 1\r\ntrack sampler\r\nlevels 1 2\r\nsounds thud\r\nsound\tthud\r\nsamples 1 0 thud\n\ttrack drums\nsample\t1 0 thud\n";
    CHECK(renameRecordings(text, one));
    CHECK(text == "apotheca-song 1\r\ntrack sampler\r\nlevels 1 2\r\nsounds thud\r\nsound\tkicks/big boom\r\nsamples 1 0 thud\n\ttrack drums\nsample\t1 0 kicks/big boom\n");
    // Nothing names it: nothing changes, and it says so.
    text = after;
    CHECK(!renameRecordings(text, one) && text == after);
    CHECK(!renameRecordings(text, Renames()) && text == after);
    // Two in a row are followed in order; one that comes round to where it began is no change.
    text = "apotheca-song 1\ntrack sampler\nsound pad\ntrack sampler\nsound warm\n";
    CHECK(renameRecordings(text, Renames{{"pad", "warm"}, {"warm", "pads/warm"}}));
    CHECK(text == "apotheca-song 1\ntrack sampler\nsound pads/warm\ntrack sampler\nsound pads/warm\n");
    CHECK(!renameRecordings(text, Renames{{"pads/warm", "x"}, {"x", "pads/warm"}}));
    // Not a song: left alone.
    text = "track drums\nsample 1 0 thud\n";
    CHECK(!renameRecordings(text, one) && text == "track drums\nsample 1 0 thud\n");
    text = "";
    CHECK(!renameRecordings(text, one) && text.empty());
    // A thirteenth track is not read, so it is not changed either.
    std::string many = "apotheca-song 1\n";
    for (int t = 0; t < kNumTracks - 1; ++t) many += "track phazed\n";
    const std::string twelve = many + "track sampler\nsound thud\n", thirteen = many + "track phazed\ntrack sampler\nsound thud\n";
    text = twelve;
    CHECK(renameRecordings(text, one) && text == many + "track sampler\nsound kicks/big boom\n");
    text = thirteen;
    CHECK(!renameRecordings(text, one) && text == thirteen);
    // A CLOUD's recording is the sampler's line, and follows too; under another synth the word is no recording.
    text = "apotheca-song 1\ntrack cloud\nsound thud\npreset 3\ntrack phazed\nsound thud\n";
    CHECK(renameRecordings(text, one) && text == "apotheca-song 1\ntrack cloud\nsound kicks/big boom\npreset 3\ntrack phazed\nsound thud\n");
    // A track of a kind this version does not have takes no place among the twelve.
    text = "apotheca-song 1\ntrack fromthefuture\n" + twelve.substr(16);
    CHECK(renameRecordings(text, one) && text.find("sound kicks/big boom\n") != std::string::npos);
}

namespace {
ino_t fileId(const std::string& path) {
    struct stat info;
    return stat(path.c_str(), &info) == 0 ? info.st_ino : 0;
}
time_t fileDate(const std::string& path) {
    struct stat info;
    return stat(path.c_str(), &info) == 0 ? info.st_mtime : 0;
}
std::string contents(const std::string& path) {
    std::string text;
    return readTextFile(path, text) ? text : "<no file>";
}
void setDate(const std::string& path, time_t when) {
    utimbuf times;
    times.actime = times.modtime = when;
    utime(path.c_str(), &times);
}
} // namespace

// A recording moved while its song was shut is found again when the song is opened: by its base
// name, and only if exactly one recording has it.
static void testFoundOnLoad() {
    const std::string root = tempFolder("transfer"), samples = root + "/samples", songs = root + "/songs";
    mkdir(samples.c_str(), 0755);
    for (const char* folder : {"kicks", "a", "b", "x", "y", "od..d", "pads", "solo", "dup"}) mkdir((samples + "/" + folder).c_str(), 0755);
    const auto steady = [](float seconds) { return std::vector<float>(static_cast<std::size_t>(seconds * 48000.f), 0.25f); };
    const auto wav = [&](const std::string& name, float seconds) { CHECK(writeWav(samples + "/" + name + ".wav", steady(seconds), 48000)); };
    const auto move = [&](const std::string& from, const std::string& to) { CHECK(std::rename((samples + "/" + from + ".wav").c_str(), (samples + "/" + to + ".wav").c_str()) == 0); };
    for (const char* name : {"thud", "snap", "gone", "kicks/deep", "bad", "lone", "pad", "odd", "solo/one", "dup/one", "fine"}) wav(name, 0.5f);
    std::string song, clean;
    {
        std::unique_ptr<Engine> engine(new Engine);
        App app(*engine);
        Session& session = app.session();
        session.useSampleFolder(samples);
        session.useSongFolder(songs, 3);
        session.setLaneSample(0, 0, "thud");
        session.setLaneFit(0, 0, 16);
        session.setLaneSample(0, 1, "snap");
        session.setLaneSample(0, 2, "gone");
        session.setLaneSample(0, 3, "kicks/deep");
        session.setLaneSample(0, 4, "bad");
        session.setLaneSample(0, 5, "lone");
        session.setLaneSample(0, 6, "odd");
        session.setLaneSample(0, kDrumLanes - 1, "thud");
        CHECK(session.addTrack(TrackKind::Sampler) && session.addTrack(TrackKind::Sampler) && session.addTrack(TrackKind::Drums) && session.addTrack(TrackKind::Phazed));
        session.setTrackSample(1, "pad");
        session.finishStretching();
        session.setTrackSample(2, "snap");
        session.finishStretching();
        session.setLaneSample(3, 0, "solo/one");
        session.setLaneSample(3, kDrumLanes - 1, "kicks/deep");
        session.finishStretching();
        session.saveNow();
        CHECK(session.saveRev() == 1);
        song = session.songName();
        CHECK(session.sampleLookups() == 0); // nothing was missing: the folder was never listed
        // And a song with every recording where it says.
        session.newSong();
        session.setLaneSample(0, 0, "fine");
        session.saveNow();
        clean = session.songName();
        session.newSong();
    }
    CHECK(contents(songs + "/" + song + ".song").find("\nsample 1 16 thud\n") != std::string::npos);
    // While it is shut, on the card:
    move("thud", "kicks/thud");       // into a folder
    move("kicks/deep", "deep");       // and out of one
    move("pad", "pads/pad");
    move("snap", "a/snap");           // two of this name now: no telling which
    wav("b/snap", 0.2f);
    std::remove((samples + "/gone.wav").c_str()); // none of this name
    CHECK(writeTextFile(samples + "/bad.wav", "not a recording")); // its own file will not read: another of its name is not put in its place
    wav("x/bad", 0.2f);
    std::remove((samples + "/lone.wav").c_str());
    CHECK(writeTextFile(samples + "/y/lone.wav", "not a recording")); // the only one of its name will not read
    move("odd", "od..d/odd");         // in a folder a song may not name
    writeTextFile(root + "/songs/last.txt", song + "\n");
    const std::string asKept = contents(songs + "/" + song + ".song");

    std::unique_ptr<Engine> engine(new Engine);
    Input input;
    App app(*engine);
    Session& session = app.session();
    Project& project = app.project();
    Uint32 clock = 1000;
    const auto frames = [&](int count) {
        std::vector<float> out(2 * 512);
        for (int i = 0; i < count; ++i) {
            app.update(input, clock += 16);
            engine->render(out.data(), 512);
        }
    };
    const auto lane = [&](int l, int t = 0) { return std::string(project.tracks[t].laneSample[l]); };
    const auto missing = [&](int l, int t = 0) { return session.laneSound(t, l).missing; };
    const auto check = [&] {
        CHECK(lane(0) == "kicks/thud" && !missing(0) && std::abs(session.laneSound(0, 0).seconds - 0.5f) < 0.01f && project.tracks[0].laneFit[0] == 16);
        CHECK(lane(kDrumLanes - 1) == "kicks/thud" && !missing(kDrumLanes - 1));
        CHECK(lane(3) == "deep" && !missing(3) && lane(kDrumLanes - 1, 3) == "deep" && !missing(kDrumLanes - 1, 3));
        CHECK(std::string(project.tracks[1].sample) == "pads/pad" && !session.trackSound(1).missing && std::abs(session.trackSound(1).seconds - 0.5f) < 0.01f);
        CHECK(lane(1) == "snap" && missing(1) && std::string(project.tracks[2].sample) == "snap" && session.trackSound(2).missing); // two: left as it is
        CHECK(lane(2) == "gone" && missing(2));  // none
        CHECK(lane(4) == "bad" && missing(4));   // its own file is there, and bad
        CHECK(lane(5) == "lone" && missing(5));  // the one found would not read: the name it had
        CHECK(lane(6) == "odd" && missing(6));   // not into a folder a song cannot name
        CHECK(lane(0, 3) == "solo/one" && !missing(0, 3)); // one that is where it says is not moved to another of its name
    };
    session.useSampleFolder(samples);
    session.useSongFolder(songs, 3);
    CHECK(session.songName() == song);
    check();
    CHECK(session.sampleLookups() == 1); // the folder was listed once for all of them
    CHECK(!session.stretching() || (session.finishStretching(), true));
    // The song is saved with the new names the way any change is: not at once, within a couple of seconds.
    CHECK(contents(songs + "/" + song + ".song") == asKept);
    frames(140);
    const std::string kept = contents(songs + "/" + song + ".song");
    CHECK(kept.find("\nsample 1 16 kicks/thud\n") != std::string::npos && kept.find("\nsample 8 0 kicks/thud\n") != std::string::npos);
    CHECK(kept.find("\nsample 4 0 deep\n") != std::string::npos && kept.find("\nsound pads/pad\n") != std::string::npos);
    CHECK(kept.find("\nsample 2 0 snap\n") != std::string::npos && kept.find("\nsound snap\n") != std::string::npos && kept.find("\nsample 3 0 gone\n") != std::string::npos);
    CHECK(kept.find("\nsample 5 0 bad\n") != std::string::npos && kept.find("\nsample 6 0 lone\n") != std::string::npos && kept.find("\nsample 7 0 odd\n") != std::string::npos);
    // A rev kept before the move asks for the old names: opened, it finds them too.
    CHECK(contents(songs + "/" + song + ".1.rev").find("\nsample 1 16 thud\n") != std::string::npos);
    CHECK(session.openRev(1));
    check();
    CHECK(session.sampleLookups() == 2);
    frames(2);
    // A song with nothing missing does not list the folder: opened, made new, or come back to.
    CHECK(session.openSong(clean) && lane(0) == "fine" && !missing(0));
    session.newSong();
    frames(2);
    CHECK(session.sampleLookups() == 2);
    // One with something still missing lists it once each time it is opened.
    CHECK(session.openSong(song));
    check();
    CHECK(session.sampleLookups() == 3);
    frames(2);

    // Asked directly. A name a song may not have is not looked for, whatever is on the card.
    wav("up", 0.2f);
    session.setLaneSample(0, 6, "x/../../up"); // however a lane came by such a name
    CHECK(missing(6) && session.findMissing() == 0 && lane(6) == "x/../../up");
    session.setLaneSample(0, 6, "odd");
    // Only those of the base name asked for.
    wav("x/gone", 0.3f);
    wav("y/odd", 0.3f);
    CHECK(session.findMissing("odd") == 1 && lane(6) == "y/odd" && !missing(6) && lane(2) == "gone" && missing(2));
    CHECK(session.findMissing("nothing of this name") == 0);
    // One two folders down is found by its base name as well (two levels: owner, 2026-11-14).
    mkdir((samples + "/deep").c_str(), 0755);
    mkdir((samples + "/deep/er").c_str(), 0755);
    wav("deep/er/far", 0.2f);
    session.setLaneSample(0, 6, "far");
    CHECK(missing(6) && session.findMissing("far") == 1 && lane(6) == "deep/er/far" && !missing(6));
    session.setLaneSample(0, 6, "y/odd");
    const int looked = session.sampleLookups();
    CHECK(session.findMissing("fine") == 0 && session.sampleLookups() == looked); // nothing of that name is missing: no listing
    CHECK(session.findMissing() == 1 && lane(2) == "x/gone" && !missing(2) && std::abs(session.laneSound(0, 2).seconds - 0.3f) < 0.01f);
    CHECK(lane(1) == "snap" && missing(1) && session.sampleLookups() == looked + 1);
    session.setLaneSample(0, 2, "gone");
    session.setLaneSample(0, 6, "odd");
    std::remove((samples + "/x/gone.wav").c_str());
    std::remove((samples + "/y/odd.wav").c_str());
    frames(2);

    // With the song open: a recording of a missing one's base name that arrives from the page, in
    // whatever folder, is taken if it is the only one. One of a name that has two is not.
    CHECK(session.toggleTransfer(9));
    const std::string address = session.transferAddress();
    const int port = portOf(address);
    const std::string door = address.substr(address.find('/'));
    const unsigned playing = session.laneSound(0, 0).version;
    // One of another name arriving wakes nothing: a missing one is not looked for each time some file comes.
    wav("y/odd", 0.3f); // put on the card by hand: nobody said
    CHECK(put(port, door + "/samples/late/fine.wav", wavBytes(steady(0.1f), 48000)).status == 200);
    frames(1);
    CHECK(lane(6) == "odd" && missing(6));
    std::remove((samples + "/y/odd.wav").c_str());
    CHECK(put(port, door + "/samples/late/gone.wav", wavBytes(steady(0.1f), 48000)).status == 200);
    CHECK(put(port, door + "/samples/late/snap.wav", wavBytes(steady(0.1f), 48000)).status == 200);
    frames(1);
    CHECK(lane(2) == "late/gone" && !missing(2) && std::abs(session.laneSound(0, 2).seconds - 0.1f) < 0.01f);
    CHECK(lane(1) == "snap" && missing(1) && session.trackSound(2).missing && lane(4) == "bad" && missing(4));
    CHECK(session.laneSound(0, 0).version == playing); // those that are playing are not read again
    // Moved on the page under a missing one's base name: taken too.
    wav("stray", 0.3f);
    CHECK(post(port, door + "/samples/stray.wav", "late/odd.wav").status == 200);
    frames(1);
    CHECK(lane(6) == "late/odd" && !missing(6));
    // Deleted on the page: the lane keeps the name and is missing. It is not given another of that name.
    CHECK(del(port, door + "/samples/solo/one.wav").status == 200);
    frames(1);
    CHECK(lane(0, 3) == "solo/one" && missing(0, 3));
    CHECK(lane(1) == "snap" && lane(4) == "bad" && lane(5) == "lone");
    session.toggleTransfer(9);
    frames(2);
}

// A recording renamed or moved on the page: the songs that are shut are rewritten on the card.
static void testSavedSongsFollow() {
    const std::string root = tempFolder("transfer"), samples = root + "/samples", songs = root + "/songs";
    mkdir(samples.c_str(), 0755);
    mkdir((samples + "/kicks").c_str(), 0755);
    const auto steady = [](float seconds) { return std::vector<float>(static_cast<std::size_t>(seconds * 48000.f), 0.25f); };
    for (const char* name : {"thud", "pad", "kicks/snap", "other"}) CHECK(writeWav(samples + "/" + name + ".wav", steady(0.2f), 48000));
    std::unique_ptr<Engine> engine(new Engine);
    Input input;
    App app(*engine);
    Session& session = app.session();
    Project& project = app.project();
    Uint32 clock = 1000;
    const auto frames = [&](int count) {
        std::vector<float> out(2 * 512);
        for (int i = 0; i < count; ++i) {
            app.update(input, clock += 16);
            engine->render(out.data(), 512);
        }
    };
    // Until the saved songs have followed (a few files a frame); how many frames it took.
    const auto settle = [&] {
        int n = 0;
        for (; session.following() && n < 1000; ++n) frames(1);
        return n;
    };
    session.useSampleFolder(samples);
    session.useSongFolder(songs, 3);
    session.useChordFolder(root + "/chords");
    // The open song, saved, with a rev.
    session.setLaneSample(0, 0, "thud");
    session.setLaneSample(0, 1, "pad");
    session.saveNow();
    CHECK(session.saveRev() == 1);
    const std::string open = session.songName(), openFile = songs + "/" + open + ".song", openRev = songs + "/" + open + ".1.rev";
    const std::string openText = contents(openFile);
    CHECK(openText.find("\nsample 1 0 thud\n") != std::string::npos && contents(openRev) == openText);
    // Songs that are shut. One names the recording among lines this version does not know.
    const std::string usesBefore = "apotheca-song 1\ntempo 97\nmystery thud\ntrack drums\nlanes 1 1 1\nsample 1 0 thud\nsample 2 16 kicks/snap\nsample 8 4 thud\n"
                                   "sound thud\nfuture 1 2 thud\nscene 1\nhit 1 1 1 0 1 0\ntrack sampler\nsound thud\nsample 1 0 thud\ntrack sampler\nsound pad\nzz";
    const std::string usesAfter = "apotheca-song 1\ntempo 97\nmystery thud\ntrack drums\nlanes 1 1 1\nsample 1 0 kicks/big boom\nsample 2 16 kicks/snap\nsample 8 4 kicks/big boom\n"
                                  "sound thud\nfuture 1 2 thud\nscene 1\nhit 1 1 1 0 1 0\ntrack sampler\nsound kicks/big boom\nsample 1 0 thud\ntrack sampler\nsound pad\nzz";
    const std::string notText = "apotheca-song 1\ntrack drums\nsample 1 0 other\nsample 2 0 thudd\nname THUD\ntrack sampler\nsound kicks/snap\n";
    const std::string noSong = "track drums\nsample 1 0 thud\n";
    const std::string uses = songs + "/uses.song", usesRev = songs + "/uses.3.rev", notUsing = songs + "/not using.song", junk = songs + "/junk.song";
    const std::string binned = songs + "/deleted/old.song", hidden = songs + "/.hidden.song", aside = songs + "/uses.txt";
    mkdir((songs + "/deleted").c_str(), 0755);
    CHECK(writeTextFile(uses, usesBefore) && writeTextFile(usesRev, usesBefore) && writeTextFile(notUsing, notText) && writeTextFile(junk, noSong));
    CHECK(writeTextFile(binned, usesBefore) && writeTextFile(hidden, usesBefore) && writeTextFile(aside, usesBefore));
    setDate(uses, 1000000000);
    setDate(usesRev, 1000000500);
    const ino_t usesId = fileId(uses), revId = fileId(usesRev), notId = fileId(notUsing), junkId = fileId(junk), openId = fileId(openFile), openRevId = fileId(openRev);
    const time_t notDate = fileDate(notUsing);

    CHECK(session.toggleTransfer(9));
    const std::string address = session.transferAddress();
    const int port = portOf(address);
    const std::string door = address.substr(address.find('/'));
    frames(1); // the autosave has had its turn: the next is two seconds off
    CHECK(post(port, door + "/samples/thud.wav", "kicks/big%20boom.wav").status == 200);
    CHECK(contents(uses) == usesBefore); // not from the server's thread: when the program next looks
    frames(1);
    CHECK(session.following() && settle() >= 1); // a few files a frame (the page's renames take the handheld's way)
    // The song that names it has the new name on those lines, and is otherwise the same to the byte.
    CHECK(contents(uses) == usesAfter && contents(usesRev) == usesAfter);
    CHECK(fileId(uses) != usesId && fileId(usesRev) != revId); // written beside and moved into place: a new file
    CHECK(fileDate(uses) == 1000000000 && fileDate(usesRev) == 1000000500); // with the date it had: the song list keeps its order, a rev its date
    CHECK(!exists(uses + ".part") && !exists(usesRev + ".part"));
    // One that does not use it is not written at all. Nor is anything that is no song, or not in the song folder itself.
    CHECK(contents(notUsing) == notText && fileId(notUsing) == notId && fileDate(notUsing) == notDate);
    CHECK(contents(junk) == noSong && fileId(junk) == junkId);
    CHECK(contents(binned) == usesBefore && contents(hidden) == usesBefore && contents(aside) == usesBefore);
    // The open song followed in memory, and is written at once by the program's own save (not by
    // the pass over the others, and not left to the autosave: its revs have the new name already,
    // and a flat battery in between would leave the song itself with the old one).
    CHECK(std::string(project.tracks[0].laneSample[0]) == "kicks/big boom");
    CHECK(contents(openFile) != openText && fileId(openFile) != openId && contents(openFile).find("\nsample 1 0 kicks/big boom\n") != std::string::npos);
    // Its older rev is a file like any other: it has the new name, and still matches the song as it was.
    CHECK(fileId(openRev) != openRevId && contents(openRev).find("\nsample 1 0 kicks/big boom\n") != std::string::npos && contents(openRev).find("thud") == std::string::npos);
    frames(140);
    CHECK(contents(openFile).find("\nsample 1 0 kicks/big boom\n") != std::string::npos && contents(openFile) == contents(openRev));
    CHECK(session.revs().size() == 1); // so coming back to the rev needs no new one kept

    // Renamed, then moved, before the program has looked: followed through both.
    const ino_t usesId2 = fileId(uses);
    CHECK(post(port, door + "/samples/pad.wav", "warm.wav").status == 200);
    CHECK(post(port, door + "/samples/warm.wav", "pads/warm.wav").status == 200);
    frames(1);
    settle();
    std::string twice = usesAfter;
    twice.replace(twice.find("sound pad\n"), 10, "sound pads/warm\n");
    CHECK(contents(uses) == twice && fileId(uses) != usesId2 && contents(usesRev) == twice);
    // Refused on the page: nothing on the card changes.
    const ino_t usesId3 = fileId(uses);
    CHECK(post(port, door + "/samples/kicks/snap.wav", "other.wav").status == 409);
    frames(1);
    CHECK(contents(uses) == twice && fileId(uses) == usesId3);
    // Deleting a recording does not touch saved songs. Nor does sending one.
    CHECK(del(port, door + "/samples/kicks/snap.wav").status == 200);
    CHECK(put(port, door + "/samples/new.wav", wavBytes(steady(0.1f), 48000)).status == 200);
    frames(1);
    CHECK(contents(uses) == twice && fileId(uses) == usesId3 && contents(notUsing) == notText && fileId(notUsing) == notId);
    session.toggleTransfer(9);

    // Asked directly: how many files were written. Names that are no recording's change nothing.
    typedef std::vector<std::pair<std::string, std::string>> Renames;
    CHECK(session.savedSongsFollow(Renames{{"kicks/big boom", "../outside"}}) == 0);
    CHECK(session.savedSongsFollow(Renames{{"kicks/big boom", "a/b/c/d"}}) == 0);
    CHECK(session.savedSongsFollow(Renames{{"kicks/big boom", ""}, {"", "kicks/big boom"}}) == 0);
    CHECK(writeTextFile(junk, "apotheca-song 1\ntrack sampler\nsound ../x\n"));
    CHECK(session.savedSongsFollow(Renames{{"../x", "fine"}}) == 0 && contents(junk) == "apotheca-song 1\ntrack sampler\nsound ../x\n");
    CHECK(session.savedSongsFollow(Renames{{"nothing uses this", "fine"}}) == 0);
    CHECK(session.savedSongsFollow(Renames{{"other", "other"}}) == 0 && fileId(notUsing) == notId);
    CHECK(contents(uses) == twice && fileId(uses) == usesId3);
    // The open song's own file is passed over even when it names the recording: uses.song, its rev, and the open song's rev.
    CHECK(contents(openFile).find("kicks/big boom") != std::string::npos);
    CHECK(session.savedSongsFollow(Renames{{"kicks/big boom", "thud"}}) == 3);
    CHECK(contents(openFile).find("kicks/big boom") != std::string::npos && contents(uses).find("\nsample 8 4 thud\n") != std::string::npos);
    // A rewritten song opens, and is the song it was.
    CHECK(session.openSong("uses"));
    CHECK(std::string(project.tracks[0].laneSample[0]) == "thud" && std::string(project.tracks[0].laneSample[kDrumLanes - 1]) == "thud" && project.tracks[0].laneFit[kDrumLanes - 1] == 4);
    CHECK(project.tempo == 97 && std::string(project.tracks[1].sample) == "thud" && std::string(project.tracks[2].sample) == "pads/warm");
    frames(2);
}

// While the session goes through the saved songs it holds a lock; the server waits for it before
// it writes or deletes a song, and for nothing else.
static void testTheServerWaitsForTheSongs() {
    const std::string root = tempFolder("transfer"), songs = root + "/songs";
    mkdir(songs.c_str(), 0755);
    CHECK(writeTextFile(songs + "/old.song", "apotheca-song 1\ntempo 97\n"));
    Transfer transfer;
    CHECK(transfer.start(root + "/samples", songs, root + "/chords", 0, 12345));
    const int port = transfer.port();
    const std::string door = "/" + transfer.pin();
    std::unique_lock<std::mutex> held(transfer.songFiles());
    CHECK(put(port, door + "/samples/kick.wav", aWav()).status == 200); // a recording is not held up
    std::atomic<int> sent{0}, deleted{0};
    std::thread sender([&] { sent = put(port, door + "/songs/new.song", "apotheca-song 1\ntempo 97\n").status; });
    usleep(300000);
    CHECK(sent == 0 && !exists(songs + "/new.song") && !exists(songs + "/new.song.part"));
    held.unlock();
    sender.join();
    CHECK(sent == 200 && exists(songs + "/new.song"));
    held.lock();
    std::thread deleter([&] { deleted = del(port, door + "/songs/old.song").status; });
    usleep(300000);
    CHECK(deleted == 0 && exists(songs + "/old.song"));
    held.unlock();
    deleter.join();
    CHECK(deleted == 200 && !exists(songs + "/old.song") && exists(songs + "/deleted/old.song"));
    transfer.stop();
}

// The song open on the handheld is refused from the page: the autosave would write over it.
static void testTheOpenSongIsRefused() {
    const std::string root = tempFolder("transfer"), songs = root + "/songs";
    mkdir(songs.c_str(), 0755);
    CHECK(writeTextFile(songs + "/quiet road.song", "apotheca-song 1\ntempo 97\n"));
    Transfer transfer;
    CHECK(transfer.start(root + "/samples", songs, root + "/chords", 0, 12345));
    const int port = transfer.port();
    const std::string door = "/" + transfer.pin();
    const std::string sent = "apotheca-song 1\ntempo 120\n";
    CHECK(put(port, door + "/songs/quiet%20road.song", sent).status == 200); // nothing is open yet
    transfer.setOpenSong("quiet road");
    CHECK(writeTextFile(songs + "/quiet road.song", "apotheca-song 1\ntempo 97\n"));
    Answer a = put(port, door + "/songs/quiet%20road.song", sent);
    CHECK(a.status == 409 && a.body == "that song is open on the handheld\n");
    CHECK(put(port, door + "/songs/Quiet%20Road.song", sent).status == 409); // a card may take the two for one
    std::string kept;
    struct stat before, after; // no second file: on a case-insensitive disk the other name is this same file
    const bool sameFile = stat((songs + "/quiet road.song").c_str(), &before) == 0 && stat((songs + "/Quiet Road.song").c_str(), &after) == 0 &&
                          before.st_dev == after.st_dev && before.st_ino == after.st_ino;
    CHECK(readTextFile(songs + "/quiet road.song", kept) && kept == "apotheca-song 1\ntempo 97\n" && (!exists(songs + "/Quiet Road.song") || sameFile));
    CHECK(transfer.received() == 1);
    CHECK(put(port, door + "/songs/quiet%20roads.song", sent).status == 200); // a name beside it is not it
    CHECK(put(port, door + "/samples/quiet%20road.wav", aWav()).status == 200); // nor a recording of that name
    transfer.setOpenSong("other");
    CHECK(put(port, door + "/songs/quiet%20road.song", sent).status == 200);
    transfer.stop();

    // Through the Session: it tells the server which song is open, and again when that changes.
    std::unique_ptr<Engine> engine(new Engine);
    Input input;
    App app(*engine);
    Session& session = app.session();
    session.useSongFolder(root + "/songs2", 3);
    session.useSampleFolder(root + "/samples2");
    CHECK(session.toggleTransfer(5));
    const std::string address = session.transferAddress();
    const int p2 = portOf(address);
    const std::string d2 = address.substr(address.find('/'));
    const std::string first = session.songName();
    std::string url = first;
    for (std::size_t i; (i = url.find(' ')) != std::string::npos;) url.replace(i, 1, "%20");
    a = put(p2, d2 + "/songs/" + url + ".song", sent);
    CHECK(a.status == 409 && a.body == "that song is open on the handheld\n");
    session.newSong();
    app.update(input, 1000);
    CHECK(session.songName() != first && put(p2, d2 + "/songs/" + url + ".song", sent).status == 200);
    url = session.songName();
    for (std::size_t i; (i = url.find(' ')) != std::string::npos;) url.replace(i, 1, "%20");
    CHECK(put(p2, d2 + "/songs/" + url + ".song", sent).status == 409);

    // The autosave holds the song files while it writes, as the server does.
    session.project.tempo = 133.f; // something worth a file
    std::unique_lock<std::mutex> held(session.songFiles());
    std::atomic<bool> saved{false};
    std::thread saver([&] { session.saveNow(); saved = true; });
    usleep(200000);
    CHECK(!saved && !exists(root + "/songs2/" + session.songName() + ".song"));
    held.unlock();
    saver.join();
    CHECK(saved && exists(root + "/songs2/" + session.songName() + ".song"));
}

// Five wrong numbers and every try is refused for a while, then five more.
static void testTooManyWrongNumbers() {
    const std::string root = tempFolder("transfer");
    Transfer::lockoutMs = 700;
    Transfer transfer;
    CHECK(transfer.start(root + "/samples", root + "/songs", root + "/chords", 0, 12345));
    const int port = transfer.port();
    const std::string door = "/" + transfer.pin();
    std::string wrongNumber = transfer.pin();
    wrongNumber[0] = wrongNumber[0] == '9' ? '0' : static_cast<char>(wrongNumber[0] + 1);
    const std::string wrong = "/" + wrongNumber;
    // Not a number: not a try (a browser asks for /favicon.ico by itself).
    for (int i = 0; i < 10; ++i) CHECK(get(port, "/favicon.ico").status == 403 && get(port, "/").status == 403);
    CHECK(get(port, door).status == 200);
    // A right one in between does not start the count again (review, 2026-11-14: the owner's own
    // page asks with it all the time, and a guesser beside it was never stopped).
    for (int i = 0; i < 2; ++i) CHECK(get(port, wrong + "/list").status == 403);
    CHECK(get(port, door + "/list").status == 200);
    for (int i = 0; i < 2; ++i) CHECK(get(port, wrong).status == 403);
    CHECK(get(port, door + "/list").status == 200);
    Answer a = get(port, "/1234567"); // the fifth wrong one: any number
    CHECK(a.status == 429 && a.body == "too many wrong numbers: wait a minute\n");
    // Now every try is refused, the right number too, and it says why.
    a = get(port, door + "/list");
    CHECK(a.status == 429 && a.body == "too many wrong numbers: wait a minute\n");
    CHECK(put(port, door + "/samples/kick.wav", aWav()).status == 429 && !exists(root + "/samples/kick.wav"));
    CHECK(get(port, door).status == 429 && get(port, wrong).status == 429);
    usleep(800000);
    CHECK(get(port, door + "/list").status == 200);
    // Then five more.
    for (int i = 0; i < 4; ++i) CHECK(get(port, wrong).status == 403);
    CHECK(get(port, wrong).status == 429 && get(port, door).status == 429);
    usleep(800000);
    CHECK(get(port, door).status == 200);
    // A quiet spell as long as a lockout does start it again: a slip of the owner's a day is never five.
    for (int i = 0; i < 4; ++i) CHECK(get(port, wrong).status == 403);
    usleep(800000);
    for (int i = 0; i < 4; ++i) CHECK(get(port, wrong).status == 403);
    CHECK(get(port, door).status == 200);
    usleep(800000);
    // Wrong tries count for the whole server, not one browser: and a fresh start (a new number) clears them.
    for (int i = 0; i < 4; ++i) CHECK(get(port, wrong).status == 403);
    transfer.stop();
    CHECK(transfer.start(root + "/samples", root + "/songs", root + "/chords", 0, 12345));
    const int port2 = transfer.port();
    CHECK(get(port2, wrong).status == 403 && get(port2, "/" + transfer.pin()).status == 200);
    transfer.stop();
    Transfer::lockoutMs = 60000;
    CHECK(Transfer::kWrongMost == 5);
}

// Turning the page off never waits on a browser or a speed test (review 2026-11-23: `stop` joined
// the server's thread, which read on while a client sent a byte every few seconds, or until a
// SPEED TEST of minutes ended; the app thread, and the screen, stood still all that while).
static int dialLocal(int port) {
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in where = {};
    where.sin_family = AF_INET;
    where.sin_port = htons(static_cast<uint16_t>(port));
    inet_pton(AF_INET, "127.0.0.1", &where.sin_addr);
    if (connect(fd, reinterpret_cast<sockaddr*>(&where), sizeof where) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}
static double secondsSince(std::chrono::steady_clock::time_point t) { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count(); }

static void testStopNeverWaits() {
    const std::string root = tempFolder("transfer");
    const std::string was = Transfer::benchCommand;
    {
        // A speed test under way: stopped at once, and its process (the shell's group) ended.
        Transfer transfer;
        CHECK(transfer.start(root + "/samples", root + "/songs", root + "/chords", 0, 77));
        Transfer::benchCommand = "echo pid $$; sleep 60; echo never";
        const int fd = dialLocal(transfer.port());
        CHECK(fd >= 0);
        const std::string ask = "GET /" + transfer.pin() + "/bench HTTP/1.1\r\n\r\n";
        CHECK(send(fd, ask.data(), ask.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(ask.size()));
        std::string got;
        char block[1024];
        while (got.find("pid ") == std::string::npos || got.find('\n', got.find("pid ")) == std::string::npos) {
            const ssize_t n = recv(fd, block, sizeof block, 0);
            if (n <= 0) break;
            got.append(block, static_cast<std::size_t>(n));
        }
        const std::size_t at = got.find("pid ");
        const int pid = at == std::string::npos ? 0 : std::atoi(got.c_str() + at + 4);
        CHECK(pid > 0);
        const auto t0 = std::chrono::steady_clock::now();
        transfer.stop();
        const double took = secondsSince(t0);
        if (took >= 1.5) std::printf("  stop during a speed test took %.2f s\n", took);
        CHECK(took < 1.5);
        CHECK(pid > 0 && kill(pid, 0) != 0); // gone, and reaped
        close(fd);
    }
    {
        // A client sending a byte every 300 ms and never finishing its request: stopped at once.
        Transfer transfer;
        CHECK(transfer.start(root + "/samples", root + "/songs", root + "/chords", 0, 78));
        const int fd = dialLocal(transfer.port());
        CHECK(fd >= 0);
        std::atomic<bool> done{false};
        std::thread trickle([&] {
            for (int i = 0; i < 60 && !done.load(); ++i) {
                if (send(fd, "G", 1, MSG_NOSIGNAL) != 1) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(300));
            }
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(700));
        const auto t0 = std::chrono::steady_clock::now();
        transfer.stop();
        const double took = secondsSince(t0);
        if (took >= 1.5) std::printf("  stop with a trickling client took %.2f s\n", took);
        CHECK(took < 1.5);
        done.store(true);
        trickle.join();
        close(fd);
    }
    {
        // A client that has its answer and keeps sending holds the door a second at most: the next
        // browser is answered (it waited for good before).
        Transfer transfer;
        CHECK(transfer.start(root + "/samples", root + "/songs", root + "/chords", 0, 79));
        const int fd = dialLocal(transfer.port());
        CHECK(fd >= 0);
        const std::string ask = "GET /" + transfer.pin() + "/ HTTP/1.1\r\n\r\n";
        CHECK(send(fd, ask.data(), ask.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(ask.size()));
        std::atomic<bool> done{false};
        std::thread chatter([&] {
            for (int i = 0; i < 100 && !done.load(); ++i) {
                if (send(fd, "x", 1, MSG_NOSIGNAL) != 1) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        const auto t0 = std::chrono::steady_clock::now();
        const Answer next = get(transfer.port(), "/" + transfer.pin() + "/");
        const double took = secondsSince(t0);
        if (next.status != 200 || took >= 3.0) std::printf("  the next browser: %d after %.2f s\n", next.status, took);
        CHECK(next.status == 200 && took < 3.0);
        done.store(true);
        chatter.join();
        close(fd);
    }
    Transfer::benchCommand = was;
}

// ---- BACK UP (backup-restore-plan.md, batch 2) ------------------------------------------------------------

std::string fileText(const std::string& path) {
    std::string out;
    readTextFile(path, out);
    return out;
}
void writeFile(const std::string& path, const std::string& bytes) {
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (f) std::fwrite(bytes.data(), 1, bytes.size(), f), std::fclose(f);
}
std::string headerOf(const std::string& head, const char* name) {
    const std::size_t at = head.find(std::string("\r\n") + name + ": ");
    if (at == std::string::npos) return "";
    const std::size_t from = at + 4 + std::strlen(name), end = head.find("\r\n", from);
    return head.substr(from, end == std::string::npos ? std::string::npos : end - from);
}
// The answer's tar unpacked by the desk's own tar into `into`; true if tar was content.
bool untar(const std::string& bytes, const std::string& into) {
    writeFile(into + ".tar", bytes);
    mkdir(into.c_str(), 0755);
    return std::system(("tar -xf '" + into + ".tar' -C '" + into + "'").c_str()) == 0;
}

// The download by itself (no session: nobody answers the save, and BACKUP.txt says so): the plan, the
// tar read back, the name, the length, what is refused.
static void testTheBackup() {
    const std::string root = tempFolder("transfer-backup");
    for (const char* f : {"samples", "samples/kicks", "samples/empty", "songs", "chords", "presets", "bounces"}) mkdir((root + "/" + f).c_str(), 0755);
    const std::string wav = aWav(0.5f), song = "apotheca-song 1\ntrack drums\nscene 1\nhit 1 1 1\n";
    writeFile(root + "/samples/kicks/808.wav", wav);
    writeFile(root + "/samples/notes.txt", "mine");
    writeFile(root + "/songs/Quiet Road.song", song);
    writeFile(root + "/presets/MY PAD.phazed", "phazed preset\n");
    writeFile(root + "/chords/mine.json", kPack);
    writeFile(root + "/settings.txt", "theme 2\n");
    writeFile(root + "/controls.txt", "A button 1 0 0\n");
    writeFile(root + "/bounces/Quiet Road take 1.wav", wav + wav);
    Transfer t;
    t.setProgramFolder(root);
    t.setBounceFolder(root + "/bounces");
    t.setPresetFolder(root + "/presets");
    const int waitWas = Transfer::saveWaitMs;
    Transfer::saveWaitMs = 200;
    CHECK(t.start(root + "/samples", root + "/songs", root + "/chords", 0, 11));
    const int port = t.port();
    const std::string door = "/" + t.pin();
    CHECK(t.backupPart() < 0.f);

    // The plan: counts and sizes, with and without the bounces.
    const Answer plan = get(port, door + "/backup/plan?bounces=0");
    CHECK(plan.status == 200 && plan.head.find("application/json") != std::string::npos);
    CHECK(plan.body.find("{\"kind\":\"recordings\",\"files\":1,\"bytes\":" + std::to_string(wav.size()) + "}") != std::string::npos);
    CHECK(plan.body.find("{\"kind\":\"songs\",\"files\":1,") != std::string::npos);
    CHECK(plan.body.find("{\"kind\":\"settings\",\"files\":1,") != std::string::npos); // settings.txt, never controls.txt
    CHECK(plan.body.find("\"bounces\"") == std::string::npos && plan.body.find("\"bouncesLeft\":{\"files\":1,\"bytes\":" + std::to_string(2 * wav.size()) + "}") != std::string::npos);
    CHECK(plan.body.find("\"leftOut\":1") != std::string::npos); // notes.txt
    CHECK(plan.body.find("\"build\":\"" + std::string(kVersion) + "\"") != std::string::npos);
    const Answer withBounces = get(port, door + "/backup/plan?bounces=1");
    CHECK(withBounces.status == 200 && withBounces.body.find("{\"kind\":\"bounces\",\"files\":1,") != std::string::npos);
    CHECK(withBounces.body.find("\"bouncesLeft\":{\"files\":0,\"bytes\":0}") != std::string::npos);
    // Refused: no bounces said, another method, a date that is not one, no number.
    CHECK(get(port, door + "/backup/plan").status == 400);
    CHECK(get(port, door + "/backup/plan?bounces=2").status == 400);
    CHECK(get(port, door + "/backup?bounces=0").status == 400);
    for (const char* bad : {"2026-13-01", "2026-12-32", "2026-12-0", "2026/12/01", "2026-12-01x", "x026-12-01", "2026-00-10", "2026-12-00"})
        CHECK(get(port, door + "/backup?bounces=0&date=" + bad).status == 400);
    CHECK(raw(port, "PUT " + door + "/backup?bounces=0&date=2026-12-01 HTTP/1.1\r\nContent-Length: 0\r\n\r\n").status == 405);
    CHECK(get(port, "/backup?bounces=0&date=2026-12-01").status == 403);

    // The tar: its length promised and kept, its name, and every byte read back by tar.
    for (const bool bounces : {false, true}) {
        const Answer tar = get(port, door + "/backup?date=2026-12-01&bounces=" + (bounces ? "1" : "0"));
        CHECK(tar.status == 200);
        CHECK(headerOf(tar.head, "Content-Type") == "application/x-tar");
        CHECK(headerOf(tar.head, "Content-Length") == std::to_string(tar.body.size()));
        CHECK(headerOf(tar.head, "Content-Disposition") == "attachment; filename=\"apotheca-backup-2026-12-01-build" + std::string(kVersion) + ".tar\"");
        const std::string into = root + (bounces ? "/with" : "/without");
        CHECK(untar(tar.body, into));
        const std::string top = into + "/apotheca-backup/";
        CHECK(fileText(top + "samples/kicks/808.wav") == wav);
        CHECK(fileText(top + "songs/Quiet Road.song") == song);
        CHECK(fileText(top + "presets/MY PAD.phazed") == "phazed preset\n");
        CHECK(fileText(top + "chords/mine.json") == kPack);
        CHECK(fileText(top + "settings.txt") == "theme 2\n");
        CHECK(exists(top + "samples/empty") && !exists(top + "controls.txt") && !exists(top + "samples/notes.txt"));
        CHECK(exists(top + "bounces/Quiet Road take 1.wav") == bounces);
        const std::string said = fileText(top + "BACKUP.txt");
        CHECK(said.find("Build " + std::string(kVersion) + ", made 2026-12-01.") != std::string::npos);
        CHECK(said.find("did not answer in time") != std::string::npos); // nobody here to save
        CHECK((said.find("Bounces were left out") != std::string::npos) == !bounces);
        CHECK(said.find("samples/notes.txt") != std::string::npos);
        // The plan's size is the tar's, but for BACKUP.txt's own words (the date and the notes).
        const std::string planBytes = (bounces ? withBounces : plan).body;
        const std::size_t at = planBytes.find("\"bytes\":", planBytes.find("\"leftOut\""));
        const long long promised = std::atoll(planBytes.c_str() + at + 8);
        CHECK(std::llabs(promised - static_cast<long long>(tar.body.size())) <= 1024);
    }
    CHECK(t.saveAsked() == 2); // asked once a backup

    // A slow browser holds nothing else up: the page answers meanwhile, a second backup is told to wait,
    // and the handheld can read how far it is.
    std::string big;
    for (int i = 0; i < 40; ++i) big += aWav(1.f); // 3.8 MB: more than the sockets hold
    writeFile(root + "/samples/big.wav", big);
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in where = {};
    where.sin_family = AF_INET;
    where.sin_port = htons(static_cast<uint16_t>(port));
    inet_pton(AF_INET, "127.0.0.1", &where.sin_addr);
    int small = 4096;
    setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &small, sizeof small);
    CHECK(connect(fd, reinterpret_cast<sockaddr*>(&where), sizeof where) == 0);
    const std::string ask = "GET " + door + "/backup?bounces=1&date=2026-12-01 HTTP/1.1\r\nHost: x\r\n\r\n";
    CHECK(send(fd, ask.data(), ask.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(ask.size()));
    char first[1024];
    CHECK(recv(fd, first, sizeof first, 0) > 0); // under way (after the 200 ms the save is waited for)
    const auto asked = std::chrono::steady_clock::now();
    CHECK(get(port, door + "/list").status == 200);
    CHECK(get(port, door + "/backup?bounces=0&date=2026-12-01").status == 409);
    CHECK(std::chrono::steady_clock::now() - asked < std::chrono::seconds(2));
    const float part = t.backupPart();
    CHECK(part >= 0.f && part < 1.f);
    // Read to the end: then it is over.
    std::size_t got = 0;
    char block[65536];
    for (ssize_t n; (n = recv(fd, block, sizeof block, 0)) > 0;) got += static_cast<std::size_t>(n);
    close(fd);
    CHECK(got > big.size());
    for (int i = 0; i < 100 && t.backupPart() >= 0.f; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(t.backupPart() < 0.f);
    CHECK(get(port, door + "/backup/plan?bounces=0").status == 200);

    // Turned off in the middle of one a browser has stopped reading: it does not wait for it.
    const int stuck = socket(AF_INET, SOCK_STREAM, 0);
    setsockopt(stuck, SOL_SOCKET, SO_RCVBUF, &small, sizeof small);
    CHECK(connect(stuck, reinterpret_cast<sockaddr*>(&where), sizeof where) == 0);
    CHECK(send(stuck, ask.data(), ask.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(ask.size()));
    CHECK(recv(stuck, first, sizeof first, 0) > 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(t.backupPart() >= 0.f);
    const auto stopping = std::chrono::steady_clock::now();
    t.stop();
    CHECK(std::chrono::steady_clock::now() - stopping < std::chrono::seconds(2));
    close(stuck);
    CHECK(t.backupPart() < 0.f);
    Transfer::saveWaitMs = waitWas;
}

// With the handheld there: the open song's last change and a setting that has not stood still a second
// are written before the walk, so the backup has them (the app thread saves; the server waits for it).
static void testTheBackupHasWhatIsOwed() {
    const std::string root = tempFolder("transfer-backup-owed");
    std::unique_ptr<Engine> engine(new Engine);
    Input input;
    App app(*engine);
    Session& session = app.session();
    session.useProgramFolder(root);
    session.useSongFolder(root + "/songs", 3);
    session.useSampleFolder(root + "/samples");
    session.useChordFolder(root + "/chords");
    session.usePresetFolder(root + "/presets");
    CHECK(session.toggleTransfer(5));
    const std::string address = session.transferAddress();
    const int port = portOf(address);
    const std::string door = address.substr(address.find('/'));
    Uint32 clock = 1000;
    app.update(input, clock += 16);
    app.project().tempo = 97.f; // a change the autosave has not written yet
    session.setTheme(3);        // and a setting not yet a second old
    std::atomic<bool> done{false};
    Answer tar;
    std::thread asking([&] { tar = get(port, door + "/backup?bounces=0&date=2026-12-02"); done = true; });
    for (int i = 0; i < 2000 && !done.load(); ++i) {
        app.update(input, clock += 16);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    asking.join();
    CHECK(tar.status == 200);
    const std::string into = root + "/back";
    CHECK(untar(tar.body, into));
    const std::string said = fileText(into + "/apotheca-backup/BACKUP.txt");
    CHECK(said.find("did not answer") == std::string::npos);
    const std::string song = fileText(into + "/apotheca-backup/songs/" + session.songName() + ".song");
    CHECK(!song.empty() && song == fileText(root + "/songs/" + session.songName() + ".song"));
    CHECK(song.find("tempo 97") != std::string::npos);
    CHECK(fileText(into + "/apotheca-backup/settings.txt") == fileText(root + "/settings.txt"));
    CHECK(fileText(root + "/settings.txt").find("theme 3") != std::string::npos);
    CHECK(session.backupPart() < 0.f);
    session.toggleTransfer(5);
}

// ---- RESTORE (backup-restore-plan.md, batches 3 and 4) ------------------------------------------------------------

Answer restorePut(int port, const std::string& path, const std::string& body, const std::string& how, const std::string& more = "") {
    std::string address; // spaces written the way an address writes them
    for (char c : path) address += c == ' ' ? std::string("%20") : std::string(1, c);
    return raw(port, "PUT " + address + " HTTP/1.1\r\nHost: x\r\n" + (how.empty() ? "" : "X-Restore: " + how + "\r\n") + more + "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body);
}
bool partsLeft(const std::string& folder) { // a ".restore.part" anywhere two deep
    bool found = false;
    std::function<void(const std::string&, int)> look = [&](const std::string& f, int depth) {
        if (DIR* dir = opendir(f.c_str())) {
            while (const dirent* e = readdir(dir)) {
                const std::string n = e->d_name;
                if (n == "." || n == "..") continue;
                if (n.size() > 13 && n.compare(n.size() - 13, 13, ".restore.part") == 0) found = true;
                if (depth < 3) look(f + "/" + n, depth + 1);
            }
            closedir(dir);
        }
    };
    look(folder, 0);
    return found;
}

static void testTheRestore() {
    const std::string root = tempFolder("transfer-restore");
    for (const char* f : {"samples", "samples/kicks", "songs", "chords", "presets"}) mkdir((root + "/" + f).c_str(), 0755);
    const std::string wav = aWav(0.2f), other = aWav(0.3f), song = "apotheca-song 1\ntempo 90\n";
    writeFile(root + "/samples/kicks/808.wav", wav);
    writeFile(root + "/songs/Quiet Road.song", song);
    writeFile(root + "/songs/Open One.song", song);
    writeFile(root + "/settings.txt", "theme 2\n");
    writeFile(root + "/controls.txt", "apotheca-controls 1\n");
    mkdir((root + "/wifi").c_str(), 0755);
    writeFile(root + "/wifi/networks.conf", "psk=\"secret\"\n");
    Transfer t;
    t.setProgramFolder(root);
    t.setBounceFolder(root + "/bounces");
    t.setPresetFolder(root + "/presets");
    t.setOpenSong("Open One");
    CHECK(t.start(root + "/samples", root + "/songs", root + "/chords", 0, 21));
    const int port = t.port();
    const std::string door = "/" + t.pin(), at = door + "/restore/";

    // What the card has, in the backup's own paths: never controls.txt, never the networks.
    const Answer card = get(port, door + "/restore/card");
    CHECK(card.status == 200 && card.head.find("application/json") != std::string::npos);
    CHECK(card.body.find("[\"samples/kicks/808.wav\"," + std::to_string(wav.size()) + "]") != std::string::npos);
    CHECK(card.body.find("[\"songs/Quiet Road.song\"," + std::to_string(song.size()) + "]") != std::string::npos);
    CHECK(card.body.find("[\"settings.txt\",8]") != std::string::npos);
    CHECK(card.body.find("\"samples/kicks/\"") != std::string::npos && card.body.find("\"open\":\"Open One\"") != std::string::npos);
    CHECK(card.body.find("\".phazed\"") != std::string::npos && card.body.find("\".kit\"") != std::string::npos);
    CHECK(card.body.find("controls") == std::string::npos && card.body.find("networks") == std::string::npos && card.body.find("wifi") == std::string::npos);
    CHECK(raw(port, "PUT " + door + "/restore/card HTTP/1.1\r\nContent-Length: 0\r\n\r\n").status == 405);
    CHECK(get(port, "/restore/card").status == 403); // the number first, as everywhere

    // SAME or not: the card's file's CRC-32, read on the server's thread.
    const Answer sum = get(port, door + "/restore/sum?path=samples%2Fkicks%2F808.wav");
    char want[64];
    std::snprintf(want, sizeof want, "{\"size\":%zu,\"crc\":\"%08x\"}", wav.size(), crc32Of(wav.data(), wav.size()));
    CHECK(sum.status == 200 && sum.body == want);
    CHECK(get(port, door + "/restore/sum?path=settings.txt").status == 200);
    CHECK(get(port, door + "/restore/sum?path=samples%2Fnone.wav").status == 404);
    CHECK(symlink((root + "/samples/kicks/808.wav").c_str(), (root + "/samples/link.wav").c_str()) == 0); // not through a link
    CHECK(get(port, door + "/restore/sum?path=samples%2Flink.wav").status == 404);
    unlink((root + "/samples/link.wav").c_str());
    CHECK(get(port, door + "/restore/sum?path=controls.txt").status == 400);
    CHECK(get(port, door + "/restore/sum?path=wifi%2Fnetworks.conf").status == 400);
    CHECK(get(port, door + "/restore/sum?path=samples%2F..%2F..%2Fcontrols.txt").status == 400);

    // A recording, NEW: in, the session told, nothing beside it.
    const unsigned received = t.received();
    Answer a = restorePut(port, at + "samples/kicks/909.wav", other, "new", "X-Time: 1700000000\r\n");
    CHECK(a.status == 200 && a.body == "restored\n");
    CHECK(fileText(root + "/samples/kicks/909.wav") == other);
    struct stat info;
    CHECK(stat((root + "/samples/kicks/909.wav").c_str(), &info) == 0 && info.st_mtime == 1700000000); // its date kept
    std::vector<Transfer::Change> changes = t.takeChanges();
    CHECK(changes.size() == 1 && changes[0].from.empty() && changes[0].to == "kicks/909");
    CHECK(t.received() == received + 1);
    // NEW never writes over: not the same name, not one in another case.
    CHECK(restorePut(port, at + "samples/kicks/808.wav", other, "new").status == 409);
    CHECK(restorePut(port, at + "samples/kicks/808.WAV", other, "new").status == 409);
    CHECK(fileText(root + "/samples/kicks/808.wav") == wav);
    // REPLACE: in its place, whole.
    a = restorePut(port, at + "samples/kicks/808.wav", other, "replace");
    CHECK(a.status == 200 && a.body == "restored in place of the card's\n" && fileText(root + "/samples/kicks/808.wav") == other);
    // KEEP BOTH is a NEW with the page's "(2)" name: a folder two deep made for it.
    CHECK(restorePut(port, at + "samples/drums/kicks/808 (2).wav", wav, "new").status == 200 && fileText(root + "/samples/drums/kicks/808 (2).wav") == wav);
    // Refused: not a WAV (and the folders made for it go again), no X-Restore, a name the handheld would not take.
    CHECK(restorePut(port, at + "samples/junk/x.wav", "not a wav", "new").status == 400);
    CHECK(!exists(root + "/samples/junk") && !exists(root + "/samples/junk/x.wav"));
    CHECK(restorePut(port, at + "samples/y.wav", wav, "").status == 400 && !exists(root + "/samples/y.wav"));
    CHECK(restorePut(port, at + "samples/y.wav", wav, "both").status == 400);
    CHECK(restorePut(port, at + "samples/a/b/c/y.wav", wav, "new").status == 400);
    CHECK(restorePut(port, at + "samples/..%2F..%2Fy.wav", wav, "new").status == 400 && !exists(root + "/y.wav"));
    CHECK(!partsLeft(root));

    // Never: controls.txt, the saved networks (owner, 2026-12-01), whatever a tar holds.
    a = restorePut(port, at + "controls.txt", "apotheca-controls 1\nA 9\n", "replace");
    CHECK(a.status == 403 && a.body.find("buttons") != std::string::npos);
    CHECK(fileText(root + "/controls.txt") == "apotheca-controls 1\n");
    a = restorePut(port, at + "wifi/networks.conf", "psk=\"theirs\"\n", "replace");
    CHECK(a.status == 403 && a.body.find("WiFi") != std::string::npos);
    CHECK(fileText(root + "/wifi/networks.conf") == "psk=\"secret\"\n");
    CHECK(restorePut(port, at + "networks.conf", "psk=\"theirs\"\n", "new").status == 400 && !exists(root + "/networks.conf"));
    CHECK(restorePut(port, at + "BACKUP.txt", "x", "new").status == 400 && !exists(root + "/BACKUP.txt"));

    // Songs and revs: under songs.lock, the open one never replaced, the session told.
    const unsigned songsWere = t.songsReceived();
    CHECK(restorePut(port, at + "songs/New One.song", song, "new").status == 200 && fileText(root + "/songs/New One.song") == song);
    CHECK(restorePut(port, at + "songs/New One.2.rev", song, "new").status == 200 && exists(root + "/songs/New One.2.rev"));
    CHECK(t.songsReceived() == songsWere + 2);
    CHECK(put(port, door + "/songs/Sent%20Old%20Way.song", song).status == 200 && t.songsReceived() == songsWere + 3); // a song sent or deleted the old way: an open list reads the card again
    CHECK(del(port, door + "/songs/Sent%20Old%20Way.song").status == 200 && t.songsReceived() == songsWere + 4);
    CHECK(restorePut(port, at + "songs/Quiet Road.song", "apotheca-song 1\ntempo 120\n", "replace").status == 200 && fileText(root + "/songs/Quiet Road.song").find("tempo 120") != std::string::npos);
    a = restorePut(port, at + "songs/open one.song", "apotheca-song 1\ntempo 1\n", "replace");
    CHECK(a.status == 409 && a.body == "that song is open on the handheld\n" && fileText(root + "/songs/Open One.song") == song);
    CHECK(restorePut(port, at + "songs/Bad.song", "not a song", "new").status == 400 && !exists(root + "/songs/Bad.song"));
    std::thread late;
    {
        std::lock_guard<std::mutex> hold(t.songFiles()); // the autosave writing: the song waits for it, whole
        late = std::thread([&] { a = restorePut(port, at + "songs/Late.song", song, "new"); });
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        CHECK(!exists(root + "/songs/Late.song"));
    }
    late.join();
    CHECK(a.status == 200 && fileText(root + "/songs/Late.song") == song);

    // Presets and kits (the preset lists read again: presetsReceived), chord packs, bounces.
    const unsigned presetsWere = t.presetsReceived(), chordsWere = t.chordsReceived();
    CHECK(restorePut(port, at + "presets/MY PAD.phazed", "apotheca-preset 1\nsynth phazed\n", "new").status == 200 && exists(root + "/presets/MY PAD.phazed"));
    CHECK(restorePut(port, at + "presets/kit 3.kit", "apotheca-kit 1\n", "new").status == 200 && exists(root + "/presets/kit 3.kit"));
    CHECK(restorePut(port, at + "presets/LOOP.sampler", "apotheca-sampler 1\n", "new").status == 200);
    CHECK(restorePut(port, at + "presets/BAD.phazed", "apotheca-kit 1\n", "new").status == 400 && !exists(root + "/presets/BAD.phazed"));
    CHECK(restorePut(port, at + "presets/BAD.kit", "apotheca-preset 1\n", "new").status == 400);
    CHECK(restorePut(port, at + "presets/BAD.sampler", "apotheca-preset 1\n", "new").status == 400);
    CHECK(t.presetsReceived() == presetsWere + 3);
    CHECK(restorePut(port, at + "chords/mine.json", kPack, "new").status == 200 && fileText(root + "/chords/mine.json") == kPack && t.chordsReceived() == chordsWere + 1);
    CHECK(restorePut(port, at + "chords/bad.json", "{}", "new").status == 400);
    CHECK(restorePut(port, at + "bounces/Song take 1.wav", wav, "new").status == 200 && fileText(root + "/bounces/Song take 1.wav") == wav);
    CHECK(restorePut(port, at + "bounces/Song 1.mid", "MThd\0\0\0\6", "new").status == 200);
    CHECK(restorePut(port, at + "bounces/Bad.mid", "RIFF", "new").status == 400 && !exists(root + "/bounces/Bad.mid"));

    // Settings: never written by the server; the app thread takes them (testTheRestoreReachesTheHandheld).
    const unsigned settingsWere = t.settingsArrived();
    CHECK(restorePut(port, at + "settings.txt", "theme 4\ntext 2\n", "").status == 200);
    CHECK(restorePut(port, at + "volume.txt", "55\n", "replace").status == 200);
    CHECK(restorePut(port, at + "settings.txt", "theme 4\nrm -rf /\n", "").status == 400);
    CHECK(restorePut(port, at + "volume.txt", "500\n", "").status == 400);
    CHECK(restorePut(port, at + "settings.txt", std::string(5000, '\n'), "").status == 413); // refused before it is read
    CHECK(t.settingsArrived() == settingsWere + 2);
    CHECK(fileText(root + "/settings.txt") == "theme 2\n");
    const std::vector<Transfer::SettingsSent> sent = t.takeSettings();
    CHECK(sent.size() == 2 && sent[0].file == "settings.txt" && sent[0].text == "theme 4\ntext 2\n" && sent[1].file == "volume.txt" && sent[1].text == "55\n");
    CHECK(t.takeSettings().empty());

    // Empty folders.
    const unsigned foldersWere = t.foldersReceived();
    a = restorePut(port, at + "samples/empty/inner/", "", "new");
    CHECK(a.status == 200 && a.body == "made\n" && exists(root + "/samples/empty/inner"));
    CHECK(restorePut(port, at + "samples/empty/inner/", "", "new").body == "there already\n");
    CHECK(t.foldersReceived() == foldersWere + 1);
    CHECK(restorePut(port, at + "samples/a/b/c/", "", "new").status == 400 && !exists(root + "/samples/a"));
    CHECK(restorePut(port, at + "songs/sub/", "", "new").status == 400 && !exists(root + "/songs/sub"));

    // Cut off half way (the page stopped, the WiFi went): nothing of it kept, the card's own file whole.
    for (const char* how : {"new", "replace"}) {
        const std::string name = std::string(how) == "new" ? "samples/half/cut.wav" : "samples/kicks/808.wav";
        const std::string was = fileText(root + "/" + name);
        const std::string body = aWav(2.f);
        const int fd = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in where = {};
        where.sin_family = AF_INET;
        where.sin_port = htons(static_cast<uint16_t>(port));
        inet_pton(AF_INET, "127.0.0.1", &where.sin_addr);
        CHECK(connect(fd, reinterpret_cast<sockaddr*>(&where), sizeof where) == 0);
        const std::string ask = "PUT " + at + name + " HTTP/1.1\r\nX-Restore: " + how + "\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body.substr(0, body.size() / 2);
        CHECK(send(fd, ask.data(), ask.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(ask.size()));
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        close(fd);
        CHECK(get(port, door + "/list").status == 200); // (the server has finished with it)
        CHECK(fileText(root + "/" + name) == was);
        CHECK(!partsLeft(root));
    }
    CHECK(!exists(root + "/samples/half"));

    // Too big: a song past the upload cap; any file past 2 GB, refused before a byte of it is taken.
    CHECK(restorePut(port, at + "songs/Big.song", "apotheca-song 1\n" + std::string(Transfer::kLargestFile, '#'), "new").status == 413);
    CHECK(raw(port, "PUT " + at + "samples/huge.wav HTTP/1.1\r\nX-Restore: new\r\nContent-Length: 3000000000\r\n\r\n").status == 413);
    CHECK(!partsLeft(root) && !exists(root + "/samples/huge.wav"));

    // Past the 30 MB cap (a frozen track): the page's upload refuses it; the restore streams it, never holding it
    // whole, so even with almost no memory free it goes; a small recording read whole is held to the memory guard.
    std::vector<float> long_(16u * 1024u * 1024u + 100u);
    for (std::size_t i = 0; i < long_.size(); ++i) long_[i] = 0.2f * std::sin(0.01f * static_cast<float>(i % 6283));
    const std::string frozen = wavBytes(long_, 48000);
    std::vector<float>().swap(long_);
    CHECK(frozen.size() > Transfer::kLargestFile);
    CHECK(put(port, door + "/samples/frozen/big.wav", frozen).status == 413);
    memory::pretend([] { return memory::kMargin + 2 * memory::kMegabyte; }); // 2 MB room
    a = restorePut(port, at + "samples/frozen/big.wav", frozen, "new");
    CHECK(a.status == 200);
    CHECK(fileText(root + "/samples/frozen/big.wav") == frozen);
    CHECK(restorePut(port, at + "samples/small.wav", aWav(8.f), "new").status == 503 && !exists(root + "/samples/small.wav")); // 768 KB, three times over: 2.3 MB
    CHECK(restorePut(port, at + "samples/frozen/notwav.wav", std::string(Transfer::kLargestFile + 10, 'x'), "new").status == 400);
    memory::pretend(nullptr);
    CHECK(!exists(root + "/samples/frozen/notwav.wav") && !partsLeft(root));

    // Refused at once, before a byte of the file comes (a name taken, the open song): the browser is not made
    // to send it all first.
    CHECK(raw(port, "PUT " + at + "samples/kicks/909.wav HTTP/1.1\r\nX-Restore: new\r\nContent-Length: 5000\r\n\r\n").status == 409);
    CHECK(raw(port, "PUT " + at + "songs/Open%20One.song HTTP/1.1\r\nX-Restore: replace\r\nContent-Length: 5000\r\n\r\n").status == 409);
    // ...and again once it has all come: a name taken meanwhile, or the song opened meanwhile, and nothing is written.
    const auto halfThen = [&](const std::string& name, const std::string& how, const std::string& body, const std::function<void()>& meanwhile) {
        const int fd = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in where = {};
        where.sin_family = AF_INET;
        where.sin_port = htons(static_cast<uint16_t>(port));
        inet_pton(AF_INET, "127.0.0.1", &where.sin_addr);
        Answer got;
        if (connect(fd, reinterpret_cast<sockaddr*>(&where), sizeof where) != 0) return got;
        const std::string first = "PUT " + at + name + " HTTP/1.1\r\nX-Restore: " + how + "\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body.substr(0, body.size() / 2);
        send(fd, first.data(), first.size(), MSG_NOSIGNAL);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        meanwhile();
        const std::string rest = body.substr(body.size() / 2);
        send(fd, rest.data(), rest.size(), MSG_NOSIGNAL);
        shutdown(fd, SHUT_WR);
        std::string all;
        char b[4096];
        for (ssize_t n; (n = recv(fd, b, sizeof b, 0)) > 0;) all.append(b, static_cast<std::size_t>(n));
        close(fd);
        if (all.size() > 12) got.status = std::atoi(all.c_str() + 9);
        const std::size_t blank = all.find("\r\n\r\n");
        if (blank != std::string::npos) got.body = all.substr(blank + 4);
        return got;
    };
    a = halfThen("samples/race.wav", "new", wav, [&] { writeFile(root + "/samples/Race.wav", "mine"); });
    CHECK(a.status == 409 && fileText(root + "/samples/Race.wav") == "mine" && !exists(root + "/samples/race.wav"));
    a = halfThen("songs/Quiet%20Road.song", "replace", "apotheca-song 1\ntempo 33\n" + std::string(4000, '#'), [&] { t.setOpenSong("quiet road"); });
    CHECK(a.status == 409 && fileText(root + "/songs/Quiet Road.song").find("tempo 33") == std::string::npos);
    t.setOpenSong("Open One");
    CHECK(!partsLeft(root));

    // The card's list has a shipped pack's copy too (a backup leaves it out; a restore must not take its name).
    writeFile(root + "/chords/shipped.json", shippedPackTexts().front());
    CHECK(get(port, door + "/restore/card").body.find("\"chords/shipped.json\"") != std::string::npos);
    // A sum of a file read in many blocks.
    const std::string longer = aWav(3.f);
    writeFile(root + "/samples/long.wav", longer);
    std::snprintf(want, sizeof want, "{\"size\":%zu,\"crc\":\"%08x\"}", longer.size(), crc32Of(longer.data(), longer.size()));
    CHECK(get(port, door + "/restore/sum?path=samples%2Flong.wav").body == want);

    // Time: a big file is given what it needs at the slowest pace allowed; a trickle under it is given up.
    const int requestWas = Transfer::requestMs;
    Transfer::requestMs = 300;
    const auto paced = [&](const std::string& name, const std::string& body, std::size_t step, int pauseMs) {
        const int fd = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in where = {};
        where.sin_family = AF_INET;
        where.sin_port = htons(static_cast<uint16_t>(port));
        inet_pton(AF_INET, "127.0.0.1", &where.sin_addr);
        int status = 0;
        if (connect(fd, reinterpret_cast<sockaddr*>(&where), sizeof where) != 0) return status;
        const std::string headers = "PUT " + at + name + " HTTP/1.1\r\nX-Restore: new\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n";
        send(fd, headers.data(), headers.size(), MSG_NOSIGNAL);
        for (std::size_t from = 0; from < body.size(); from += step) {
            if (send(fd, body.data() + from, std::min(step, body.size() - from), MSG_NOSIGNAL) <= 0) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(pauseMs));
        }
        shutdown(fd, SHUT_WR);
        char b[512];
        const ssize_t n = recv(fd, b, sizeof b, 0);
        if (n > 12) status = std::atoi(b + 9);
        close(fd);
        return status;
    };
    const std::string body = aWav(6.f); // 576 KB: 9 s allowed at the slowest pace (and 0.3 s more)
    CHECK(paced("samples/paced.wav", body, body.size() / 8, 150) == 200 && fileText(root + "/samples/paced.wav") == body); // 1.2 s: over requestMs, in its time
    const std::string small = aWav(1.f); // 96 KB: 1.8 s allowed
    CHECK(paced("samples/trickle.wav", small, small.size() / 10, 300) == 0 && !exists(root + "/samples/trickle.wav")); // 3 s: given up
    Transfer::requestMs = requestWas;
    CHECK(!partsLeft(root));
    t.stop();
}

// A restore reaches the handheld with no restart: settings set as SET sets them (and written once they stand
// still), the song list, the recordings' lists and the kits read again.
static void testTheRestoreReachesTheHandheld() {
    const std::string root = tempFolder("transfer-restore-app");
    std::unique_ptr<Engine> engine(new Engine);
    Input input;
    App app(*engine);
    Session& session = app.session();
    session.useProgramFolder(root);
    session.useSongFolder(root + "/songs", 3);
    session.useSampleFolder(root + "/samples");
    session.useChordFolder(root + "/chords");
    session.usePresetFolder(root + "/presets");
    CHECK(session.toggleTransfer(9));
    const std::string address = session.transferAddress();
    const int port = portOf(address);
    const std::string at = address.substr(address.find('/')) + "/restore/";
    Uint32 clock = 1000;
    app.update(input, clock += 16);
    const int themeWas = session.theme();
    CHECK(themeWas != 4);
    CHECK(restorePut(port, at + "settings.txt", "theme 4\n", "").status == 200);
    CHECK(restorePut(port, at + "volume.txt", "55\n", "").status == 200);
    app.update(input, clock += 16);
    CHECK(session.theme() == 4);
    CHECK(std::fabs(session.volume() - 0.55f) < 0.03f);
    for (int i = 0; i < 100; ++i) app.update(input, clock += 16); // stood still: kept
    CHECK(fileText(root + "/settings.txt").find("theme 4") != std::string::npos);
    CHECK(fileText(root + "/volume.txt") == "55\n");
    // A song: the list has it; songsArrived moves (an open list reads the card again: SongScreen).
    const unsigned songs = session.songsArrived();
    CHECK(restorePut(port, at + "songs/From Backup.song", "apotheca-song 1\ntempo 90\n", "new").status == 200);
    CHECK(session.songsArrived() == songs + 1);
    const std::vector<std::string> names = session.songNames();
    CHECK(std::find(names.begin(), names.end(), "From Backup") != names.end());
    // With the list of songs open on the handheld, a song restored is in it at the next pass, the cursor kept.
    app.song().onButton({Button::Select, true}, input);
    app.song().onButton({Button::Select, false}, input);
    CHECK(app.song().listingSongs());
    const std::size_t listed = app.song().listedSongs().size();
    CHECK(restorePut(port, at + "songs/Second.song", "apotheca-song 1\ntempo 91\n", "new").status == 200);
    app.song().update(input, clock += 16);
    CHECK(app.song().listedSongs().size() == listed + 1);
    app.song().onButton({Button::Select, true}, input);
    app.song().onButton({Button::Select, false}, input);
    // A recording and a folder: the open lists of recordings read the card again.
    unsigned files = session.sampleFiles();
    CHECK(restorePut(port, at + "samples/kicks/808.wav", aWav(0.1f), "new").status == 200);
    app.update(input, clock += 16);
    CHECK(session.sampleFiles() > files);
    files = session.sampleFiles();
    CHECK(restorePut(port, at + "samples/empty/", "", "new").status == 200);
    app.update(input, clock += 16);
    CHECK(session.sampleFiles() == files + 1);
    // A kit: the kits read again.
    std::size_t kits = session.kits().size();
    CHECK(restorePut(port, at + "presets/kit 7.kit", "apotheca-kit 1\n", "new").status == 200);
    app.update(input, clock += 16);
    CHECK(session.kits().size() == kits + 1);
    session.toggleTransfer(9);
}


// A browser opens a spare connection and says nothing on it (Chrome and Safari both do, to have one
// ready): it must not hold the door while the real request waits behind it (2026-12-06: "page won't
// load"). Nor must a second spare, nor one opened after the request.
static void testAnIdleConnectionDoesNotHoldTheDoor() {
    const std::string root = tempFolder("transferidle");
    Transfer transfer;
    CHECK(transfer.start(root + "/samples", root + "/songs", root + "/chords", 0, 4242));
    const int port = transfer.port();
    const std::string door = "/" + transfer.pin();
    const int spare = dialLocal(port), spare2 = dialLocal(port);
    CHECK(spare >= 0 && spare2 >= 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(50)); // (the server has taken them)
    auto t0 = std::chrono::steady_clock::now();
    CHECK(get(port, door + "/list").status == 200);
    double took = secondsSince(t0);
    if (took >= 0.5) std::printf("  a request behind two quiet connections took %.2f s\n", took);
    CHECK(took < 0.5);
    // Many requests in a row, the spares still open: each at once.
    t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 10; ++i) CHECK(get(port, door + "/list").status == 200);
    took = secondsSince(t0);
    CHECK(took < 1.0);
    // A spare that speaks at last is answered.
    const std::string ask = "GET " + door + "/list HTTP/1.1\r\nHost: x\r\n\r\n";
    CHECK(send(spare, ask.data(), ask.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(ask.size()));
    std::string got;
    char block[4096];
    for (ssize_t n = recv(spare, block, sizeof block, 0); n > 0; n = recv(spare, block, sizeof block, 0)) got.append(block, static_cast<std::size_t>(n));
    CHECK(got.compare(0, 12, "HTTP/1.1 200") == 0);
    close(spare);
    // A crowd of quiet ones (more than it keeps): the oldest are let go, a request still answered.
    std::vector<int> crowd;
    for (int i = 0; i < 40; ++i) crowd.push_back(dialLocal(port));
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    t0 = std::chrono::steady_clock::now();
    CHECK(get(port, door + "/list").status == 200);
    took = secondsSince(t0);
    if (took >= 0.5) std::printf("  a request behind forty quiet connections took %.2f s\n", took);
    CHECK(took < 0.5);
    for (int fd : crowd)
        if (fd >= 0) close(fd);
    close(spare2);
    // Stopping with quiet ones open is at once.
    const int quiet = dialLocal(port);
    t0 = std::chrono::steady_clock::now();
    transfer.stop();
    CHECK(secondsSince(t0) < 1.0);
    if (quiet >= 0) close(quiet);
}

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--say-hello") { std::printf("hello from transfer_test\n"); return 0; } // (testTheSpeedTest runs this program again)
    if (argc > 1 && std::string(argv[1]) == "--idle") { // (just the quiet connections: quick, for trying a change to `serve`)
        testAnIdleConnectionDoesNotHoldTheDoor();
        std::printf(failures ? "%d check(s) failed\n" : "all passed\n", failures);
        return failures ? 1 : 0;
    }
    testTheBackup();
    testTheBackupHasWhatIsOwed();
    testTheRestore();
    testTheRestoreReachesTheHandheld();
    testTheOpenSongIsRefused();
    testTooManyWrongNumbers();
    testTheSpeedTest();
    testStopNeverWaits();
    testAnIdleConnectionDoesNotHoldTheDoor();
    testTheServerWaitsForTheSongs();
    testRenamingInSongText();
    testFoundOnLoad();
    testSavedSongsFollow();
    testTheOpenSongFollows();
    testMovingWhereRenameIsRefused();
    testNames();
    testHungryAndSlowRequests();
    testTheServer();
    testDeletingAndMoving();
    testTurningItOnFromTheDevice();
    testTheAddressIsKeptAndRenewed();
    testUpdatingOverWiFi();
    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("transfer tests passed\n");
    return 0;
}
