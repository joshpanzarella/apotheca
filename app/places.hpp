#pragma once
// Where the program's files are: one answer, given once at the start (main.cpp), and read by everything that
// opens a folder of the player's (iPhone plan, batch 0: "one file interface").
//
// The handheld and a desk keep everything beside the program, as they always have: songs/, samples/, presets/,
// bounces/, logs/, chords/, settings.txt, volume.txt and controls.txt in the folder the program is in, and an
// update put in place there too. `placesBeside` is that, and nothing in it moved.
//
// The phone keeps the program in its app bundle, which cannot be written, and the player's files in the app's
// Documents folder, which the Files app shows ("On My iPhone > Apotheca"), so songs and recordings go on and off
// with Files and AirDrop. What can be thrown away goes in Library/Caches. No update is put in place there: a new
// program comes through TestFlight. `placesApart` is that; the folders' paths come from app/ios/ios_platform.mm.
//
// No SDL here, so a test needs none.

#include <string>

namespace apotheca {

struct Places {
    std::string program; // the program's folder, ending "/": the lettering, and what ships beside it (chords/)
    std::string data;    // the player's folder, ending "/": songs, recordings, presets, bounces, logs, settings
    std::string caches;  // what may be thrown away, ending "/" (beside the data, where there is no other place)
    bool updates = true; // a new program can be put in place in `program` (the WiFi page's UPDATE)

    // The data apart from the program (the phone): set up on a first start by settleData.
    bool apart() const { return data != program; }

    std::string songs() const { return data + "songs"; }
    std::string samples() const { return data + "samples"; }
    std::string presets() const { return data + "presets"; }
    std::string bounces() const { return data + "bounces"; }
    std::string logs() const { return data + "logs"; }
    std::string controls() const { return data + "controls.txt"; }
    // Where settings.txt and volume.txt are kept (Session::useProgramFolder), with no "/" at its end.
    std::string settings() const { return data.size() > 1 && data.back() == '/' ? data.substr(0, data.size() - 1) : data; }
    // The chord packs a player adds: the data's chords/ when it is there, else the source tree's (a program run
    // from a build folder on a desk), as before.
    std::string chords() const;
};

// The handheld and a desk: everything beside the program. `programFolder` is SDL_GetBasePath()'s answer ("" for
// none: then the working folder, as before).
Places placesBeside(const std::string& programFolder);
// The phone: the program in its bundle, the data in Documents, the caches in Library/Caches. No updates.
Places placesApart(const std::string& programFolder, const std::string& documents, const std::string& caches);

// A first start where the data is apart from the program (the phone): the folders the program writes into are
// made, and what the handheld's port ships beside the program is copied in, never over anything there:
//   chords/   every pack beside the program (the shipped ones are compiled in too; these are for the player to
//             see and copy), copied only when the data has no chords/ yet, so a pack deleted stays deleted;
//   samples/  made with the port's README.txt in it, when there is none.
// Returns how many files it wrote. Nothing is done where the data is the program's folder (the handheld).
int settleData(const Places& places);

// The words of samples/README.txt, as the port ships it (scripts/build-handheld.sh).
extern const char* const kSamplesReadme;

} // namespace apotheca
