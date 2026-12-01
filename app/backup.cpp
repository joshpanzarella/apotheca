#include "backup.hpp"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <memory>

namespace apotheca {
namespace backup {

namespace {

constexpr std::size_t kTarBlock = 512;

unsigned long long roundUp(unsigned long long n) { return (n + kTarBlock - 1) / kTarBlock * kTarBlock; }

bool endsWith(const std::string& s, const char* end) {
    const std::size_t n = std::strlen(end);
    return s.size() >= n && s.compare(s.size() - n, n, end) == 0;
}

// The octal number in a header field of `width` bytes: digits, then a NUL.
void octal(char* field, std::size_t width, unsigned long long value) {
    char text[32];
    std::snprintf(text, sizeof text, "%0*llo", static_cast<int>(width - 1), value); // (every value given fits its field: kLargest)
    std::memcpy(field, text, width - 1);
    field[width - 1] = '\0';
}

bool plainAscii(const std::string& s) {
    for (char c : s)
        if (static_cast<unsigned char>(c) >= 128) return false;
    return true;
}

// One ustar header block.
std::string block(const std::string& name, unsigned long long size, long long mtime, char type) {
    std::string h(kTarBlock, '\0');
    char* b = &h[0];
    std::memcpy(b, name.data(), std::min<std::size_t>(name.size(), 100));
    octal(b + 100, 8, type == '5' ? 0755 : 0644);
    octal(b + 108, 8, 0);
    octal(b + 116, 8, 0);
    octal(b + 124, 12, size);
    octal(b + 136, 12, static_cast<unsigned long long>(mtime < 0 ? 0 : mtime));
    b[156] = type;
    std::memcpy(b + 257, "ustar", 6); // with its NUL
    b[263] = '0', b[264] = '0';
    std::memset(b + 148, ' ', 8); // the sum is taken with its own field as spaces
    unsigned sum = 0;
    for (unsigned char c : h) sum += c;
    std::snprintf(b + 148, 8, "%06o", sum); // six digits and a NUL, then the space already there
    b[155] = ' ';
    return h;
}

// A pax record: "LEN path=VALUE\n", LEN counting itself.
std::string paxRecord(const std::string& key, const std::string& value) {
    const std::size_t rest = 1 + key.size() + 1 + value.size() + 1; // " key=value\n"
    std::size_t len = rest + 1;
    while (std::to_string(len).size() + rest != len) len = std::to_string(len).size() + rest;
    return std::to_string(len) + " " + key + "=" + value + "\n";
}

// The name in the ustar field when a pax header carries the real one: plain letters, 100 bytes at most
// (what an old reader that skips pax makes of it).
std::string fallbackName(const std::string& path, bool folder) {
    std::string out;
    for (char c : path) out += static_cast<unsigned char>(c) < 128 ? c : '_';
    const std::size_t room = folder ? 99 : 100;
    if (out.size() > room) {
        if (folder) out.pop_back();
        out.resize(room);
        if (folder) out += '/';
    }
    return out;
}

std::string fullPath(const std::string& path) { return std::string(kTop) + "/" + path; }

struct Walker {
    Plan& plan;
    const Part& part;

    void add(const std::string& path, const std::string& source, const struct stat& info, const std::string& kind) {
        Item item;
        item.path = (part.as.empty() ? "" : part.as + "/") + path;
        item.source = source;
        item.size = static_cast<unsigned long long>(info.st_size);
        item.mtime = static_cast<long long>(info.st_mtime);
        item.kind = kind;
        item.lock = part.lock;
        plan.items.push_back(item);
        auto at = std::find_if(plan.counts.begin(), plan.counts.end(), [&](const Count& c) { return c.kind == kind; });
        if (at == plan.counts.end()) at = plan.counts.insert(plan.counts.end(), Count{kind, 0, 0});
        ++at->files;
        at->bytes += item.size;
    }
    void leave(const std::string& path, const char* why) {
        if (!part.quiet) plan.leftOut.push_back((part.as.empty() ? "" : part.as + "/") + path + why);
    }

    // `inside`: the path inside the part so far ("" or "kicks/"); `level`: how many folders down.
    void walk(const std::string& folder, const std::string& inside, int level) {
        std::vector<std::string> names;
        if (DIR* dir = opendir(folder.c_str())) {
            while (const dirent* entry = readdir(dir)) {
                const std::string name = entry->d_name;
                if (!name.empty() && name[0] != '.') names.push_back(name); // hidden (and . and ..): never
            }
            closedir(dir);
        }
        std::sort(names.begin(), names.end());
        std::vector<std::string> under;
        for (const std::string& name : names) { // the files first, then each folder with what is in it
            const std::string source = folder + "/" + name, path = inside + name;
            struct stat info;
            if (lstat(source.c_str(), &info) != 0) continue;
            if (S_ISDIR(info.st_mode)) {
                under.push_back(name);
                continue;
            }
            if (S_ISLNK(info.st_mode)) {
                leave(path, ": a link");
                continue;
            }
            if (!S_ISREG(info.st_mode) || endsWith(name, ".part")) continue; // a file half written: the program's own
            if (part.quietlyOut && part.quietlyOut(path, source)) continue;
            const std::string kind = part.kindOf ? part.kindOf(path) : "";
            if (kind.empty()) {
                leave(path, ": not a file the handheld takes");
                continue;
            }
            if (static_cast<unsigned long long>(info.st_size) > kLargest) {
                leave(path, ": too big for a backup");
                continue;
            }
            add(path, source, info, kind);
        }
        for (const std::string& name : under) {
            const std::string source = folder + "/" + name, path = inside + name;
            if (level >= part.depth || (part.folderOk && !part.folderOk(path))) {
                leave(path + "/", level >= part.depth ? ": a folder the handheld does not look in" : ": not a folder name the handheld takes");
                continue;
            }
            if (part.folders) {
                struct stat info;
                if (lstat(source.c_str(), &info) != 0) continue;
                Item item;
                item.path = (part.as.empty() ? "" : part.as + "/") + path + "/";
                item.mtime = static_cast<long long>(info.st_mtime);
                plan.items.push_back(item);
                ++plan.folders;
            }
            walk(source, path + "/", level + 1);
        }
    }
};

// CHANGED.txt's text, held to kSaidBytes: spaces after the words, a line's end last.
std::string changedText(const std::vector<std::string>& changed) {
    std::string text;
    if (changed.empty()) {
        text = "Nothing changed while this backup was sent: every file is as it was when it began.\n";
    } else {
        text = "These changed while this backup was sent. Each is in it at the size it had when the backup began:\n"
               "cut where it grew, filled with zero bytes where it shrank or went. Take them from the card again.\n\n";
        std::size_t shown = 0;
        for (const std::string& line : changed) {
            const std::string more = "...and " + std::to_string(changed.size() - shown) + " more\n";
            if (text.size() + line.size() + 1 + 40 > kSaidBytes - 1) {
                text += more;
                break;
            }
            text += line + "\n";
            ++shown;
        }
    }
    if (text.size() > kSaidBytes - 1) text.resize(kSaidBytes - 1);
    text.resize(kSaidBytes - 1, ' ');
    return text + "\n";
}

} // namespace

std::string headerFor(const std::string& path, unsigned long long size, long long mtime, bool folder) {
    const std::string name = fullPath(path);
    const char type = folder ? '5' : '0';
    if (name.size() <= 100 && plainAscii(name)) return block(name, size, mtime, type);
    const std::string record = paxRecord("path", name);
    std::string out = block(std::string(kTop) + "/PaxHeader", record.size(), mtime, 'x');
    out += record;
    out.resize(roundUp(out.size()), '\0');
    return out + block(fallbackName(name, folder), size, mtime, type);
}

unsigned long long Plan::fileBytes() const {
    unsigned long long all = 0;
    for (const Item& item : items) all += item.size;
    return all;
}

unsigned long long Plan::tarBytes(const std::string& said) const {
    unsigned long long all = headerFor("BACKUP.txt", said.size(), 0, false).size() + roundUp(said.size());
    for (const Item& item : items) all += headerFor(item.path, item.size, 0, item.source.empty()).size() + roundUp(item.size);
    all += headerFor("CHANGED.txt", kSaidBytes, 0, false).size() + roundUp(kSaidBytes);
    return all + 2 * kTarBlock; // the two empty blocks that end a tar
}

Plan planBackup(const std::vector<Part>& parts) {
    Plan plan;
    for (const Part& part : parts) {
        struct stat info;
        if (part.folder.empty() || lstat(part.folder.c_str(), &info) != 0 || !S_ISDIR(info.st_mode)) continue;
        if (part.folders && !part.as.empty()) { // the part's own folder, even empty
            Item item;
            item.path = part.as + "/";
            item.mtime = static_cast<long long>(info.st_mtime);
            plan.items.push_back(item);
            ++plan.folders;
        }
        Walker{plan, part}.walk(part.folder, "", 0);
    }
    return plan;
}

std::string sizeWords(unsigned long long bytes) {
    char text[32];
    const double mb = bytes / (1024.0 * 1024.0);
    if (bytes < 1024ull * 1024ull) std::snprintf(text, sizeof text, "%llu KB", (bytes + 1023) / 1024);
    else if (mb < 1024.0) std::snprintf(text, sizeof text, "%.0f MB", mb < 1 ? 1 : mb);
    else std::snprintf(text, sizeof text, "%.1f GB", mb / 1024.0);
    return text;
}

std::string backupText(const Plan& plan, const std::string& build, const std::string& date, const std::vector<std::string>& notes) {
    std::string text = "APOTHECA BACKUP\n\nBuild " + build + ", made " + date + ".\n\nIn it:\n";
    for (const Count& c : plan.counts) text += "  " + std::to_string(c.files) + " " + c.kind + ", " + sizeWords(c.bytes) + "\n";
    text += "  " + std::to_string(plan.folders) + " folders\n  " + sizeWords(plan.fileBytes()) + " in all\n\n";
    text += "The folders are the apotheca folder's own: samples, songs, presets, chords, bounces;\n"
            "settings.txt and volume.txt beside them.\n\n"
            "Never in a backup: the program and its updates, controls.txt (the buttons belong to one\n"
            "handheld), the logs, the WiFi's saved networks, and hidden files.\n\n"
            "To put it back: copy the folders inside apotheca-backup into the apotheca folder on the card.\n"
            "CHANGED.txt, at the end, names any file that changed while this was sent.\n";
    for (const std::string& note : notes) text += "\n" + note + "\n";
    if (!plan.leftOut.empty()) {
        text += "\nLeft out (not something the handheld takes):\n";
        const std::size_t most = 50;
        for (std::size_t i = 0; i < plan.leftOut.size() && i < most; ++i) text += "  " + plan.leftOut[i] + "\n";
        if (plan.leftOut.size() > most) text += "  ...and " + std::to_string(plan.leftOut.size() - most) + " more\n";
    }
    return text;
}

Sent writeTar(const Plan& plan, const std::string& said, const Sink& out, const std::atomic<bool>* stop, std::atomic<unsigned long long>* sentSoFar) {
    Sent sent;
    const auto stopped = [&] { return stop && stop->load(); };
    const auto give = [&](const char* data, std::size_t size) {
        if (size == 0) return true;
        if (stopped() || !out(data, size)) return false;
        sent.bytes += size;
        if (sentSoFar) sentSoFar->store(sent.bytes);
        return true;
    };
    const auto giveText = [&](const std::string& s) { return give(s.data(), s.size()); };
    std::unique_ptr<char[]> buffer(new char[kBlock]); // the one buffer, whatever the files' sizes
    const auto zeros = [&](unsigned long long n) {
        std::memset(buffer.get(), 0, kBlock);
        while (n > 0) {
            const std::size_t now = static_cast<std::size_t>(std::min<unsigned long long>(n, kBlock));
            if (!give(buffer.get(), now)) return false;
            n -= now;
        }
        return true;
    };
    const long long now = static_cast<long long>(std::time(nullptr));
    // A text entry: its header, its bytes, its padding.
    const auto textEntry = [&](const std::string& path, const std::string& text) {
        return giveText(headerFor(path, text.size(), now, false)) && giveText(text) && zeros(roundUp(text.size()) - text.size());
    };

    if (!textEntry("BACKUP.txt", said)) return sent;
    for (const Item& item : plan.items) {
        if (item.source.empty()) {
            if (!giveText(headerFor(item.path, 0, item.mtime, true))) return sent;
            continue;
        }
        int fd = -1;
        struct stat info;
        bool there = false;
        {
            std::unique_lock<std::mutex> hold;
            if (item.lock) hold = std::unique_lock<std::mutex>(*item.lock);
            fd = open(item.source.c_str(), O_RDONLY | O_CLOEXEC);
            there = fd >= 0 && fstat(fd, &info) == 0 && S_ISREG(info.st_mode);
        } // (let go once open: the open file is the file as it was, whatever is renamed over it now)
        const unsigned long long atOpen = there ? static_cast<unsigned long long>(info.st_size) : 0;
        if (!giveText(headerFor(item.path, item.size, item.mtime, false))) {
            if (fd >= 0) close(fd);
            return sent;
        }
        unsigned long long left = item.size, read = 0;
        while (there && left > 0) {
            const std::size_t want = static_cast<std::size_t>(std::min<unsigned long long>(left, kBlock));
            const ssize_t got = ::read(fd, buffer.get(), want);
            if (got < 0 && errno == EINTR) continue;
            if (got <= 0) break; // shorter than its header says: the rest is zeros, below
            if (!give(buffer.get(), static_cast<std::size_t>(got))) {
                close(fd);
                return sent;
            }
            left -= static_cast<unsigned long long>(got);
            read += static_cast<unsigned long long>(got);
        }
#ifdef POSIX_FADV_DONTNEED
        if (fd >= 0) posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED); // read once: no need to keep it in the system's memory
#endif
        if (fd >= 0) close(fd);
        if (!there) sent.changed.push_back(item.path + ": gone, sent as " + std::to_string(item.size) + " zero bytes");
        else if (left > 0) sent.changed.push_back(item.path + ": shrank, " + std::to_string(read) + " of " + std::to_string(item.size) + " bytes, the rest zeros");
        else if (atOpen > item.size) sent.changed.push_back(item.path + ": grew, sent cut to " + std::to_string(item.size) + " bytes");
        if (!zeros(left + roundUp(item.size) - item.size)) return sent;
    }
    if (!textEntry("CHANGED.txt", changedText(sent.changed))) return sent;
    if (!zeros(2 * kTarBlock)) return sent;
    sent.whole = true;
    return sent;
}

} // namespace backup
} // namespace apotheca
