#pragma once
// Files over WiFi: a small web server inside Apotheca. Turn it on, open the
// address the device shows in a browser on the same network, and drop files
// on the page: recordings (.wav), chord packs (.json) and songs (.song) go
// on; anything already there can be fetched back off.
//
// It is off until turned on, and off again when Apotheca closes. The address
// ends in a four-digit number made up each time it is turned on; a request
// without it is refused. That keeps out anyone on the network who has not
// seen the device's screen. It is not encryption: use it on a network you trust.
//
// What is checked before a file is kept:
//   - its name is a plain name with the right ending: no "..", nothing
//     hidden, 60 characters at most. A recording may be one folder down
//     or two ("kicks/808.wav", "drums/kicks/808.wav": each folder 24, name 36
//     at most, and all of it without the ending 63); nothing else may.
//   - it is 30 MB at most
//   - it is what it says: a WAV this can read, a chord pack with chords in
//     it, a song this can open. Anything else is refused and not written.
//
// From the page a file can also be deleted (DELETE to its address) and a
// recording renamed or moved (POST to its address, "X-To: <where it goes>").
// Both hold names to the rules above and only touch a real file that is
// there: not a link, and not through one. A move writes over nothing. A
// deleted song goes to "deleted" in the song folder with its revs, as on the
// handheld; bounces are fetched and deleted, never sent. A folder inside the
// recordings goes with its last file.
//
// The Session is told through `received()`, and for a recording through
// `takeChanges()`: which one arrived, went, or was renamed or moved. The
// server never touches the song. The session reads the list on its own thread
// and makes the open song follow (Session::recordingChanged).
//
// Updating Apotheca itself the same way: the page takes a new program file.
// It must be a program for this kind of processor, and it is only SET ASIDE
// (as "apotheca.pending" beside the program). Nothing is installed by the
// network alone: someone holding the handheld has to accept it there, and
// then it is used at the next start. See session.hpp and scripts/Apotheca.sh.
//
// It runs on its own thread and only ever touches files. No SDL, no engine.

#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace apotheca {

namespace backup { struct Part; }

// The sound-designer page talks to the program through one of these. The
// server only passes text along; what it means is the session's business
// (designer.hpp). Every call may come from the server's thread.
struct DesignDesk {
    virtual ~DesignDesk() = default;
    virtual std::string spec() = 0;  // JSON: what the synth on the track being worked on has
    virtual std::string state() = 0; // JSON: its values now
    virtual bool ask(const std::string& line) = 0; // "set 12 40", "note 60 1"...: false if it makes no sense
};

class Transfer {
public:
    ~Transfer() { stop(); }

    // Start listening. `port` 0 picks any free one. False if it could not.
    bool start(const std::string& sampleFolder, const std::string& songFolder, const std::string& chordFolder, int port, unsigned seed);
    void stop();
    // Where the program lives. Until this is set, updates are refused.
    void setProgramFolder(const std::string& folder) { program_ = folder; }
    // The program's own parts of the page: UPDATE (a new program put in place) and the SPEED TEST (the program run
    // again by itself). Off on the phone, where iOS allows neither: the page shows neither and refuses both. Set
    // before `start`.
    void setProgramParts(bool on) { programParts_ = on; }
    // The sound-designer page is served only when there is one of these.
    void setDesk(DesignDesk* desk) { desk_ = desk; }
    // The device's lettering (the .ttf's bytes), served to the pages at /PIN/font.ttf. Set before `start`
    // (the server's thread only reads it); none: the pages use the browser's own letters.
    void setLettering(std::string ttf) { if (!running()) lettering_ = std::move(ttf); }
    bool hasLettering() const { return !lettering_.empty(); }
    // Where bounced songs are: listed on the page, to be fetched (and nothing is sent there).
    void setBounceFolder(const std::string& folder) { bounces_ = folder; }
    // Where the player's presets and kits are: only read, for BACK UP.
    void setPresetFolder(const std::string& folder) { presets_ = folder; }

    // ---- BACK UP (backup.hpp; docs/plans/backup-restore-plan.md) ----
    // GET /PIN/backup/plan?bounces=0|1: what a backup holds (JSON). GET /PIN/backup?bounces=0|1&date=YYYY-MM-DD:
    // the tar, streamed on a thread of its own (the server goes on answering), one at a time.
    // Before it is walked the app thread is asked to write what it owes (the open song, the settings):
    // `saveAsked` goes up; the session saves and says `savedFor(that number)`; the backup waits for it
    // `saveWaitMs` at most, and BACKUP.txt says so if no answer came.
    unsigned saveAsked() const { return saveAsked_.load(); }
    void savedFor(unsigned asked) { saveDone_.store(asked); }
    static int saveWaitMs; // 10000; tests make it short
    // A backup going out: how much of it has gone, 0 to 1; -1 when none is. Any thread.
    float backupPart() const;

    // ---- RESTORE (docs/plans/backup-restore-plan.md, batches 3 and 4) ----
    // The page reads the backup in the browser and sends back only what the player chose, one file at a time:
    //   GET /PIN/restore/card               every file a backup would hold, bounces too, with its size (JSON)
    //   GET /PIN/restore/sum?path=P         one of them: its size and CRC-32, read on this thread (SAME or not)
    //   PUT /PIN/restore/P                  a file ("X-Restore: new" or "replace"; "X-Time: seconds", its date kept)
    //   PUT /PIN/restore/samples/A/B/       a folder of the recordings, empty ones too
    // P is the path inside the backup ("samples/kicks/808.wav", "songs/a.3.rev", "settings.txt"): only what a
    // backup holds (backupKindOf). Never controls.txt, never the WiFi's saved networks.
    // A file is written beside its place (".restore.part", never held whole) and renamed into it once it is whole
    // and checked: a restore cut off leaves the card's file as it was. "new" never writes over anything.
    // Settings are not written here: the app thread takes them (takeSettings) and sets them as SET does.
    struct SettingsSent { std::string file, text; }; // "settings.txt" or "volume.txt", and what it said
    std::vector<SettingsSent> takeSettings();
    unsigned settingsArrived() const { return settingsArrived_.load(); } // goes up for each, before received()
    unsigned presetsReceived() const { return presetsReceived_.load(); } // presets and kits restored: the lists read again
    unsigned songsReceived() const { return songsReceived_.load(); }     // songs and revs sent, restored or deleted
    unsigned foldersReceived() const { return foldersReceived_.load(); } // folders of recordings made by a restore
    // The most a recording or a bounce restored may be (a frozen track can pass kLargestFile: it is streamed,
    // never held); and the slowest a restore's upload may come before it is given up.
    static constexpr unsigned long long kLargestRestore = 2048ull * 1024ull * 1024ull;
    static constexpr unsigned long long kSlowestBytesPerSecond = 64ull * 1024ull;
    // Goes up each time a new program has been set aside for confirming.
    unsigned updatesArrived() const { return updates_.load(); }
    bool running() const { return listening_ >= 0; }
    int port() const { return port_; }
    const std::string& pin() const { return pin_; }
    // "apotheca.local/4821" (port 80 asks itself; "192.168.1.23:8080/4821"
    // where 80 would not bind): what to type into a browser. Without the
    // numbers before the colon if the device is on no network.
    std::string address() const;
    // Goes up each time a file is received, deleted or moved, so the screen can look again.
    unsigned received() const { return received_.load(); }
    unsigned chordsReceived() const { return chordsReceived_.load(); } // of those, chord packs sent or deleted
    // What has happened to recordings since this was last asked, oldest first. Names are as a
    // song keeps them: no ".wav", and "kicks/808" in a folder. Sent: only `to`. Deleted: only
    // `from`. Renamed or moved: both. Safe to call from another thread than the server's; each
    // one is on the list before `received()` goes up for it.
    struct Change { std::string from, to; };
    std::vector<Change> takeChanges();
    void noteChange(const std::string& fromFile, const std::string& toFile); // file names, with their ".wav". The server's thread; tests put one in by hand (it locks)
    // Held by the server while it writes or deletes a song file, and by the session while it
    // goes through the saved songs (Session::savedSongsFollow): neither undoes the other's work.
    std::mutex& songFiles() { return songFiles_; }
    // The song open on the handheld (its name, no ".song"): a song sent under that name is refused,
    // since the autosave would write over it a moment later. Set by the session; any thread.
    void setOpenSong(const std::string& name);
    // Wrong numbers: after kWrongMost of them, counted for the whole server, every request is
    // refused for lockoutMs (then kWrongMost more). A right number in between does not start the
    // count again; lockoutMs with no wrong number does.
    static constexpr int kWrongMost = 5;
    static int lockoutMs; // 60000; tests make it short
    // For tests: behave as a card does that will not rename a file into another folder, so the
    // long way round (write it again, then take the old one away) is the one that runs.
    static bool renameBroken;
    static std::string benchCommand; // what the page's SPEED TEST runs; empty (as made): this program with --bench (tests put something small here)
    // A shell command that runs THIS program with `args`. The program's path is read here, in this
    // process: popen runs the command through /bin/sh, where /proc/self/exe is the shell itself (the
    // SPEED TEST failed that way on the handheld: "/proc/self/exe: 0: Illegal option --", 0.534).
    static std::string selfCommand(const std::string& args);

    static constexpr std::size_t kLargestFile = 30u * 1024u * 1024u;
    // Connections a browser opened and has not said anything on yet: kept this many, this long
    // (`serve`). Only the one that speaks is answered, so a quiet one never holds the door.
    static constexpr int kQuietMost = 16, kQuietSeconds = 20;
    static int requestMs; // 120000: a request that takes longer is closed; tests make it short

private:
    void serve();
    void serveOne(int connection); // one request, start to end
    void answer(int connection);
    void sendBackup(int connection, bool bounces, std::string date); // on backupThread_
    std::string backupPlanJson(bool bounces);
    std::string folderFor(const std::string& kind) const;
    // RESTORE's answers (above); `body` is what came after the headers, `started` when the request did.
    void answerRestore(int fd, const std::string& method, const std::string& path, const std::string& query, const std::string& head, std::string body,
                       std::chrono::steady_clock::time_point started);
    std::string restoreCardJson();
    std::vector<backup::Part> restoreParts(); // backupParts with the bounces, every chord pack on the card

    std::string samples_, songs_, chords_, pin_, program_, bounces_, presets_, lettering_;
    std::atomic<unsigned> saveAsked_{0}, saveDone_{0};
    std::thread backupThread_;
    std::atomic<bool> backingUp_{false};
    std::atomic<unsigned long long> backupSent_{0}, backupTotal_{0};
    int backupConnection_ = -1; // under servingMutex_: the backup's connection, shut by `stop`
    int handedOff_ = -1;        // the server's thread only: the connection `answer` gave to the backup's thread
    std::atomic<unsigned> updates_{0};
    bool programParts_ = true;
    DesignDesk* desk_ = nullptr;
    int port_ = 0;
    int listening_ = -1;
    std::atomic<bool> stopping_{false};
    // What `stop` cuts short, so it never waits on a browser or a speed test (review 2026-11-23: a
    // trickle of bytes, or a SPEED TEST under way, held the app thread in `stop` for minutes):
    // the connection being answered (shut down under `servingMutex_`, so a number closed and given
    // to another file is never touched) and the speed test's process group (killed).
    std::mutex servingMutex_;
    int serving_ = -1;               // under servingMutex_
    std::atomic<int> benchGroup_{0}; // the speed test's process group, while it runs
    bool stopped() const { return stopping_.load(); }
    std::atomic<unsigned> received_{0}, chordsReceived_{0};
    std::atomic<unsigned> settingsArrived_{0}, presetsReceived_{0}, songsReceived_{0}, foldersReceived_{0};
    std::vector<SettingsSent> settingsSent_; // under changesMutex_
    std::mutex changesMutex_, songFiles_, openMutex_;
    std::string openSong_; // under openMutex_
    int wrong_ = 0;                // wrong numbers since the last lockout or quiet spell (the server's thread only)
    long long lastWrongMs_ = 0;    // when the last one came, on the steady clock
    long long lockedUntilMs_ = 0;  // on the steady clock
    std::vector<Change> changes_;
    std::thread thread_;
};

// True if these bytes are a program this machine could run: the right file
// format, 64-bit, for this processor, and not suspiciously small.
bool isProgramForThisMachine(const std::string& bytes);

// A file's name as it came in a web address, made safe: "" if it is not a
// plain name ending in `ending` (".wav", ".json" or ".song").
std::string safeFileName(const std::string& fromAddress, const std::string& ending);

// A chord pack's text that is a shipped pack's own (the copies the card image and the port put in the
// chords folder): left out of a backup.
bool isShippedPackCopy(const std::string& text);

// BACK UP's parts and their rules (transfer.cpp), in the order sent; `bounces` "" leaves them out.
std::vector<backup::Part> backupParts(const std::string& songs, const std::string& presets, const std::string& chords, const std::string& program,
                                      const std::string& samples, const std::string& bounces, std::mutex* songLock);

// RESTORE: what kind of file a path inside a backup is, by the backup's own rules ("samples/kicks/808.wav" is
// "recordings", "samples/kicks/" "folders", "songs/a.3.rev" "revs", "settings.txt" "settings"...); "" for
// anything a backup never holds and a restore never writes: controls.txt, the WiFi's saved networks
// (wifi/networks.conf, with their passwords: owner, 2026-12-01), BACKUP.txt, a name the handheld refuses.
std::string backupKindOf(const std::string& path);
// Whether the page's address may be an interface's of this name (Transfer::address): not the phone's mobile data,
// a VPN's or AirDrop's, whose address no other device on the WiFi can reach.
bool pageCanBeReachedOn(const std::string& interfaceName);
// The files page with its program parts hidden (setProgramParts(false), the phone): the SPEED TEST link and the
// UPDATE button get the page's `hid` class.
std::string withoutProgramParts(const std::string& page);
// The CRC-32 (the one zip and PNG use) of `size` bytes, carried on from `crc` (0 to begin).
unsigned crc32Of(const void* data, std::size_t size, unsigned crc = 0);
// settings.txt's text as the page may send it back: short lines of a word and a number, nothing else.
bool settingsTextOk(const std::string& text);
// volume.txt's: a whole number 0 to 100.
bool volumeTextOk(const std::string& text);

} // namespace apotheca
