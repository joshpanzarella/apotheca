#pragma once
// BACK UP on the WiFi page (docs/plans/backup-restore-plan.md): the player's part of the program's
// folder as one .tar, written as it is sent. No SDL, no engine, no Project: only files.
//
// The walk (`planBackup`) lists what goes in, part by part, with each file's size; the whole tar's
// size is known from it before a byte is sent (`Plan::tarBytes`), so the page can be given a
// Content-Length. `writeTar` then sends it through a callback, a block of at most kBlock bytes at a
// time: nothing the size of a file is ever held (THE MEMORY GUARD, drums-and-samples.md).
//
// The tar: POSIX ustar. A name of more than 100 bytes, or one with any letter past plain ASCII, is
// given in a pax header ('x', "path=") before its own, which GNU tar, bsdtar (macOS, Windows 11's tar,
// the Mac's Archive Utility: libarchive) and 7-Zip all read. Everything is under one folder,
// "apotheca-backup/", and the first entry is "apotheca-backup/BACKUP.txt" (what it is, in plain
// words); the last is "apotheca-backup/CHANGED.txt", always kSaidBytes long (see below).
//
// A file that changes size between the walk and its turn: its header (sent at its turn) still says
// the size the walk found, because the Content-Length is a promise. A file that GREW is sent cut to
// that size; one that SHRANK, or went, is sent whole and then padded with zero bytes. Either way it is
// named in CHANGED.txt, which is why that one is always there and always the same length: it is the
// only place left to say so once BACKUP.txt has gone. The songs and the small files go first, just
// after the save asked for, so the window is a moment for them.
//
// A file is opened under its part's lock (songs: Transfer::songFiles), and the lock is let go once it
// is open: every song is written as a new file renamed over the old (writeTextFile), so the open file
// is the whole song as it was, and a slow browser never holds the autosave.

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace apotheca {
namespace backup {

constexpr const char* kTop = "apotheca-backup";      // the one folder everything is in
constexpr std::size_t kBlock = 64 * 1024;           // the most handed to the callback at once, and the one buffer
constexpr std::size_t kSaidBytes = 1024;             // CHANGED.txt's length, always
constexpr unsigned long long kLargest = 077777777777ull; // ustar's largest size (8 GB less a byte): a file past it is left out

// One part of the program's folder: a folder on the card and the rules for what in it goes in.
struct Part {
    std::string folder;   // on the card; one that is not there gives nothing
    std::string as;       // its place in the backup ("samples"); "" for files beside the program
    int depth = 0;        // folder levels walked inside it (the recordings: 2); 0: its own files only
    bool folders = false; // folders are kept as entries, empty ones too
    // What kind a file is ("recordings", "songs"...), from its path inside the part ("kicks/808.wav").
    // "" leaves it out, and it is named in BACKUP.txt as left out (unless `quiet`).
    std::function<std::string(const std::string& path)> kindOf;
    // A folder's path inside the part ("kicks", "drums/kicks"): walked and kept? None: every one.
    std::function<bool(const std::string& path)> folderOk;
    // Left out without a word (a chord pack that is a shipped one's copy). None: nothing.
    std::function<bool(const std::string& path, const std::string& onCard)> quietlyOut;
    bool quiet = false;         // what `kindOf` leaves out is not named (the program's folder: its own files)
    std::mutex* lock = nullptr; // held while each file is opened
};

struct Item {
    std::string path;   // after "apotheca-backup/": "samples/kicks/808.wav", a folder "samples/kicks/"
    std::string source; // on the card ("" for a folder)
    unsigned long long size = 0;
    long long mtime = 0;
    std::string kind;   // "" for a folder
    std::mutex* lock = nullptr;
};

struct Count {
    std::string kind;
    int files = 0;
    unsigned long long bytes = 0;
};

struct Plan {
    std::vector<Item> items;           // in the order sent
    std::vector<Count> counts;         // a kind each, in the order first met
    int folders = 0;
    std::vector<std::string> leftOut;  // "samples/notes.txt" and the like: named in BACKUP.txt
    unsigned long long fileBytes() const; // the files' own bytes, all told
    // The whole tar's length in bytes, with BACKUP.txt's `said` (its text) first and CHANGED.txt last.
    unsigned long long tarBytes(const std::string& said) const;
};

// The walk: every part in turn. Hidden names (a dot first), links, and half-written files (".part")
// are never in it; nor is a folder past a part's depth.
Plan planBackup(const std::vector<Part>& parts);

// BACKUP.txt's text. `date` and `build` as the caller gives them; `notes`, lines added at its end
// (bounces left out, the handheld not answering the save).
std::string backupText(const Plan& plan, const std::string& build, const std::string& date, const std::vector<std::string>& notes);

// What happened while it was sent.
struct Sent {
    unsigned long long bytes = 0;     // handed to the callback
    std::vector<std::string> changed; // "songs/a.song: grew, sent cut to 812 bytes" and the like
    bool whole = false;               // every byte promised went (false: the callback said stop, or `stop` was set)
};

// The tar, `plan.tarBytes(said)` bytes exactly, through `out` (false from it: stop). `stop` is looked at
// between blocks. `sent` (if given) goes up as it goes, for a progress line on another thread.
using Sink = std::function<bool(const char* data, std::size_t size)>;
Sent writeTar(const Plan& plan, const std::string& said, const Sink& out, const std::atomic<bool>* stop = nullptr,
              std::atomic<unsigned long long>* sent = nullptr);

// A tar header block (or a pax header and its block, then the header) for `path` inside the backup:
// for tests and `tarBytes`. `folder`: a folder's entry (path ends in '/').
std::string headerFor(const std::string& path, unsigned long long size, long long mtime, bool folder);

// "1.8 GB", "412 MB", "12 KB": a size the way the page and BACKUP.txt say it.
std::string sizeWords(unsigned long long bytes);

} // namespace backup
} // namespace apotheca
