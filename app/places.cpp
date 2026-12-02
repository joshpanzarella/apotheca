#include "places.hpp"

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <vector>

#include "song_file.hpp"

namespace apotheca {

const char* const kSamplesReadme = "Put .wav files here. Each can go on a drum lane: DEVICE screen of a drum track.\n"
                                   "Up to ten seconds of each is used.\n";

namespace {

std::string withSlash(const std::string& folder) { return folder.empty() || folder.back() == '/' ? folder : folder + "/"; }

bool isFolder(const std::string& path) {
    struct stat info;
    return stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
}

} // namespace

std::string Places::chords() const {
    const std::string mine = data + "chords";
    return isFolder(mine) ? mine : program + "../assets/chords";
}

Places placesBeside(const std::string& programFolder) {
    Places p;
    p.program = programFolder; // (SDL's answer ends in "/" already; "" is the working folder, as it always was)
    p.data = p.program;
    p.caches = p.program;
    p.updates = true;
    return p;
}

Places placesApart(const std::string& programFolder, const std::string& documents, const std::string& caches) {
    Places p;
    p.program = withSlash(programFolder);
    p.data = withSlash(documents);
    p.caches = caches.empty() ? p.data : withSlash(caches);
    p.updates = false;
    return p;
}

int settleData(const Places& places) {
    if (!places.apart() || places.data.empty()) return 0;
    int wrote = 0;
    mkdir(places.data.c_str(), 0755); // (the phone makes Documents itself; a test's folder may not have it)
    for (const std::string& folder : {places.songs(), places.presets(), places.bounces(), places.logs()}) mkdir(folder.c_str(), 0755);
    if (!places.caches.empty()) mkdir(places.caches.c_str(), 0755);
    // Recordings: the folder and the port's word on what goes in it.
    if (!isFolder(places.samples())) {
        mkdir(places.samples().c_str(), 0755);
        if (writeTextFile(places.samples() + "/README.txt", kSamplesReadme)) ++wrote;
    }
    // The chord packs beside the program, the first time only (a pack the player deletes stays deleted).
    const std::string mine = places.data + "chords";
    if (!isFolder(mine)) {
        mkdir(mine.c_str(), 0755);
        std::vector<std::string> names;
        if (DIR* dir = opendir((places.program + "chords").c_str())) {
            while (const dirent* entry = readdir(dir)) {
                const std::string name = entry->d_name;
                if (name.size() > 5 && name.compare(name.size() - 5, 5, ".json") == 0 && name[0] != '.') names.push_back(name);
            }
            closedir(dir);
        }
        std::sort(names.begin(), names.end());
        for (const std::string& name : names) {
            const std::string from = places.program + "chords/" + name, to = mine + "/" + name;
            std::string text;
            if (!readTextFile(from, text)) continue; // (chords/ was just made: nothing in it to write over)
            if (writeTextFile(to, text)) ++wrote;
        }
    }
    return wrote;
}

} // namespace apotheca
