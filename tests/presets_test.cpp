// Presets as a track's whole sound (docs/plans/presets-plan.md): the player's own preset files with
// the effects, sends, GLIDE FROM and MODs in them; the built-in data compiled in from app/presets
// (presets added after the engine's own, and a track sound for any built-in); picking one, undo, and
// browsing many without losing a command. `presets_test --print` lists the shipped data's presets.

#include <SDL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#include "apotheca/engine.hpp"
#include "apotheca/fm6.hpp"
#include "app.hpp"
#include "instruments.hpp"
#include "mods.hpp"
#include "presets.hpp"
#include "samples.hpp"
#include "song_file.hpp"
#include "synth_spec.hpp"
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

// `--part K/N` (with a --heard option): only every Nth preset from the Kth, so a synth's heard check
// can be cut into ctest entries that each finish inside the two-minute limit.
int gPart = 0, gParts = 1;
bool inPart(int preset) { return preset % gParts == gPart; }
// Where the added built-ins end: past them come the engine's later ones (FM-6's ROM 2A, 3A and 4A).
int addedEnd(TrackKind kind) { return builtInPresets(kind) - laterEnginePresets(kind); }

const TrackKind kSynths[] = {TrackKind::Phazed, TrackKind::Jx3p, TrackKind::Fm6, TrackKind::Physic, TrackKind::Acid, TrackKind::Cloud, TrackKind::Morph, TrackKind::Clairaudient, TrackKind::Legion, TrackKind::Torsion, TrackKind::Weave};

struct Rig {
    std::unique_ptr<Engine> engine{new Engine};
    Input input;
    App app{*engine};
    Uint32 clock = 1000;

    void frames(int count) { for (int i = 0; i < count; ++i) { clock += 16; app.update(input, clock); } }
    std::vector<float> render(long audioFrames) {
        std::vector<float> all, out(2 * 1000);
        for (; audioFrames > 0; audioFrames -= 1000) {
            const int n = audioFrames < 1000 ? static_cast<int>(audioFrames) : 1000;
            engine->render(out.data(), n);
            all.insert(all.end(), out.begin(), out.begin() + 2 * n);
        }
        return all;
    }
    void settle() { frames(60); render(1000); } // a burst of edits ends; what was sent is taken
    Session& session() { return app.session(); }
    Project& project() { return app.project(); }
};

std::string folderMade() { return tempFolder("presets"); }
void removeFolder(const std::string& folder) {
    const std::string command = "rm -rf '" + folder + "'";
    CHECK(std::system(command.c_str()) == 0);
}

ModSettings mod(int kind, int target, float depth, int shape = kModSquare) {
    ModSettings m;
    m.kind = kind;
    m.target = target;
    m.depth = depth;
    m.shape = shape;
    return m;
}
int effectLane(int slot, int setting) { return kModFirstEffect + slot * 4 + setting; }
std::string soundNow(const TrackData& t) { return trackSoundText(t.kind, trackSoundOf(t)); }

// The engine holds the track's sound as the project does: each slot's kind and settings (a setting's
// lane rests on the knob), each send, and the MODs (run a moment after Play: a SQUARE gives its depth).
bool engineAgrees(Rig& rig, int track) {
    rig.render(2400); // the 10 ms fades done, the commands taken
    const TrackData& t = rig.project().tracks[track];
    bool fine = true;
    for (int slot = 0; slot < kTrackSlots; ++slot) {
        fine = fine && rig.engine->effectKindIn(track, slot) == t.effects[slot].kind;
        const EffectKind kind = static_cast<EffectKind>(t.effects[slot].kind);
        for (int i = 0; i < effectInfo(kind).params; ++i) fine = fine && rig.engine->laneCentre(track, effectLane(slot, i)) == t.effects[slot].param[i];
    }
    for (int bus = 0; bus < kBuses; ++bus) fine = fine && rig.engine->sendGiven(track, bus) == t.send[bus];
    for (int m = 0; m < kSynthMacros; ++m) fine = fine && rig.engine->laneCentre(track, m) == t.macro[m];
    return fine;
}
// What the engine's MODs add to a lane, a moment after Play (then Stop).
float added(Rig& rig, int track, int lane) {
    rig.frames(1);
    rig.render(1000);
    rig.session().togglePlay(false);
    rig.frames(1);
    rig.render(3000);
    const float offset = rig.engine->modOffsetForTests(track, lane);
    rig.session().togglePlay(false);
    rig.frames(1);
    rig.render(1000);
    return offset;
}

// A track sound with something in every part: CHORUS and HALL in slots 1 and 3, both sends, PAIRED,
// a SQUARE LFO on HALL's MIX and a STEPPER with a row on a macro.
void dress(Session& session, int track) {
    session.setEffect(track, 0, EffectKind::Chorus);
    session.setEffectParam(track, 0, 1, 0.75f);
    session.setEffect(track, 2, EffectKind::Hall);
    session.setEffectParam(track, 2, 0, 0.25f);
    session.setEffectParam(track, 2, 3, 0.5f);
    session.setSend(track, 0, 0.2f);
    session.setSend(track, 1, 0.6f);
    session.setGlideFrom(track, kFromPaired);
    CHECK(session.setMod(track, 0, mod(kModLfo, effectLane(2, 3), 0.25f)));
    ModSettings stepper = mod(kModStepper, 2, -0.5f);
    stepper.length = 8;
    stepper.slew = 0.25f;
    for (int i = 0; i < kModSteps; ++i) stepper.steps[i] = (i % 3 - 1) * 0.5f;
    CHECK(session.setMod(track, 1, stepper));
}

// ---- the built-in data as shipped -------------------------------------------------------------

// Every shipped line reads, every added preset is in its folder after the engine's own, holds
// settings in their ranges, and plays: a number every sample, a note heard.
void testTheShippedData(bool print) {
    Rig rig;
    Session& session = rig.session();
    for (TrackKind kind : kSynths) {
        const PresetData& data = builtInData(kind);
        for (const std::string& p : data.problems) std::printf("  %s, %s\n", instrument(kind)->word, p.c_str());
        CHECK(data.problems.empty());
        CHECK(static_cast<int>(data.sounds.size()) == enginePresets(kind));
        CHECK(addedEnd(kind) == enginePresets(kind) + static_cast<int>(data.added.size()));
        CHECK(laterEnginePresets(kind) == (kind == TrackKind::Fm6 ? 96 : 0));
        const SynthSpec& spec = *specFor(kind);
        CHECK(spec.presetCount() == builtInPresets(kind) + static_cast<int>(userPresets(kind).size()));
        CHECK(session.addTrack(kind));
        const int track = rig.project().trackCount() - 1;
        for (int i = 0; i < addedEnd(kind); ++i) {
            const bool isAdded = i >= enginePresets(kind);
            if (print && (isAdded || presetSound(kind, i))) std::printf("  %-6s %3d %-14s %-20s %s\n", instrument(kind)->word, i + 1, spec.presetCategory(i), spec.presetName(i), presetSound(kind, i) ? "with its track sound" : "");
            if (!isAdded) continue;
            const UserPreset& p = data.added[static_cast<std::size_t>(i - enginePresets(kind))];
            CHECK(listedPreset(kind, i) == &p && std::string(spec.presetName(i)) == p.name && std::string(spec.presetCategory(i)) == p.folder);
            CHECK(static_cast<int>(p.values.size()) == presetSettingCount(kind) && p.macros.size() == static_cast<std::size_t>(kSynthMacros));
            for (int id = 0; id < presetSettingCount(kind); ++id) CHECK(p.values[static_cast<std::size_t>(id)] >= spec.settingMin(id) && p.values[static_cast<std::size_t>(id)] <= spec.settingMax(id));
            session.chooseSynthPreset(track, i);
            rig.settle();
            CHECK(engineAgrees(rig, track));
            session.audition(track, 60, 0.8f);
            const std::vector<float> heard = rig.render(24000);
            float most = 0.f;
            bool numbers = true;
            for (float v : heard) numbers = numbers && std::isfinite(v), most = std::fabs(v) > most ? std::fabs(v) : most;
            CHECK(numbers && most > 0.001f);
            rig.render(96000);
        }
    }
    // No two presets of one added folder are the same sound: the synth's settings, the macros and the
    // track sound (as the song file writes it) are never all alike (presets-plan.md, "More presets").
    for (TrackKind kind : kSynths) {
        const PresetData& data = builtInData(kind);
        for (std::size_t i = 0; i < data.added.size(); ++i)
            for (std::size_t j = i + 1; j < data.added.size(); ++j) {
                const UserPreset &a = data.added[i], &b = data.added[j];
                if (a.folder != b.folder) continue;
                const bool same = a.values == b.values && a.macros == b.macros && trackSoundText(kind, a.sound) == trackSoundText(kind, b.sound);
                if (same) std::printf("  %s %s: \"%s\" and \"%s\" are one sound\n", instrument(kind)->word, a.folder.c_str(), a.name.c_str(), b.name.c_str());
                CHECK(!same);
            }
    }
    // An added preset's name is no built-in's before it, capitals not counted: `base NAME` finds one.
    for (TrackKind kind : kSynths) {
        const SynthSpec& spec = *specFor(kind);
        for (int i = enginePresets(kind); i < addedEnd(kind); ++i)
            for (int j = 0; j < i; ++j) {
                const bool same = strcasecmp(spec.presetName(i), spec.presetName(j)) == 0;
                if (same) std::printf("  %s %d %s / %s: the name of %d %s\n", instrument(kind)->word, i + 1, spec.presetCategory(i), spec.presetName(i), j + 1, spec.presetCategory(j));
                CHECK(!same);
            }
    }
    // The added folders come after the engine's: each one's presets side by side, no folder twice
    // (nor one of the engine's later banks).
    for (TrackKind kind : kSynths) {
        const SynthSpec& spec = *specFor(kind);
        for (int i = enginePresets(kind); i < addedEnd(kind); ++i) {
            for (int j = 0; j < enginePresets(kind); ++j) CHECK(std::strcmp(spec.presetCategory(i), spec.presetCategory(j)) != 0);
            for (int j = addedEnd(kind); j < builtInPresets(kind); ++j) CHECK(std::strcmp(spec.presetCategory(i), spec.presetCategory(j)) != 0);
        }
    }
}

// FM-6's later banks (ROM 2A, 3A and 4A, 2026-12-02) are listed after the added presets, so no place a
// song holds moved: the first 160 are the engine's first five banks and the first added preset is
// where it was (161, Suitcase). Each later one is the engine's own voice, held by the app: picked, the
// track and the engine have its values, its macros in the middle and no track sound; a song saves and
// opens on it by its place.
void testFm6sLaterBanks() {
    const TrackKind kind = TrackKind::Fm6;
    const SynthSpec& spec = *specFor(kind);
    CHECK(Fm6::presetCount() == 256 && enginePresets(kind) == 160 && laterEnginePresets(kind) == 96);
    CHECK(std::string(spec.presetCategory(159)) == "ROM 4B" && std::string(spec.presetName(159)) == "EXPLOSION");
    CHECK(std::string(spec.presetCategory(160)) == "KEYS" && std::string(spec.presetName(160)) == "Suitcase");
    const int later = addedEnd(kind);
    CHECK(later == 160 + static_cast<int>(builtInData(kind).added.size()) && later > 160);
    const char* const folders[3] = {"ROM 2A", "ROM 3A", "ROM 4A"};
    const char* const ends[3][2] = {{"PICCOLO", "LOG DRUM"}, {"FLUTE 1", "TAKE OFF"}, {"PICCOLO", "VIBE"}};
    for (int b = 0; b < 3; ++b) {
        CHECK(std::string(spec.presetName(later + b * 32)) == ends[b][0] && std::string(spec.presetName(later + b * 32 + 31)) == ends[b][1]);
        for (int k = 0; k < 32; ++k) CHECK(std::string(spec.presetCategory(later + b * 32 + k)) == folders[b]);
    }
    CHECK(std::string(spec.presetName(later + 11)) == "BRASS 4"); // its gaps closed up, as ROM 1A's
    Rig rig;
    Session& session = rig.session();
    CHECK(session.addTrack(kind));
    const int track = rig.project().trackCount() - 1;
    TrackData& t = rig.project().tracks[track];
    for (int k = 0; k < 96; ++k) {
        const int i = later + k;
        const UserPreset* p = listedPreset(kind, i);
        CHECK(p != nullptr && presetSound(kind, i) == nullptr);
        if (!p) continue;
        const Fm6Patch patch = Fm6::presetPatch(160 + k);
        CHECK(p->name == Fm6::presetName(160 + k) && p->folder == Fm6::presetCategory(160 + k));
        CHECK(p->values == std::vector<int>(patch.value, patch.value + presetSettingCount(kind)) && p->macros == std::vector<float>(kSynthMacros, 0.5f));
        session.setSynthMacro(track, 2, 0.9f);
        session.chooseSynthPreset(track, i);
        rig.settle();
        CHECK(t.preset == i && t.macro[2] == 0.5f && std::vector<int>(t.fm6.value, t.fm6.value + fm6::kSettings) == std::vector<int>(patch.value, patch.value + fm6::kSettings));
        CHECK(engineAgrees(rig, track));
    }
    // Saved and opened again: on its place, its name, its values.
    session.chooseSynthPreset(track, later + 32 + 3); // ROM 3A's BRIGHT BOW
    rig.settle();
    const std::string text = songText(rig.project());
    CHECK(text.find("preset " + std::to_string(later + 32 + 3 + 1) + "\n") != std::string::npos);
    std::unique_ptr<Project> back(new Project);
    CHECK(parseSong(text, *back));
    const TrackData& b = back->tracks[track];
    CHECK(b.preset == later + 32 + 3 && std::string(spec.presetName(b.preset)) == "BRIGHT BOW");
    CHECK(std::vector<int>(b.fm6.value, b.fm6.value + fm6::kSettings) == std::vector<int>(t.fm6.value, t.fm6.value + fm6::kSettings));
    // A player's own comes after all of them.
    CHECK(builtInPresets(kind) == later + 96);
    // An added preset cannot go in one of the later banks' folders (nor the first five's).
    CHECK(readPresetData(kind, "new ROM 3A / Mine\n").problems.size() == 1u && readPresetData(kind, "new ROM 1B / Mine\n").problems.size() == 1u);
    CHECK(readPresetData(kind, "new ROM 5A / Mine\n").problems.empty());
}

// ---- the data's reader -------------------------------------------------------------------------

// What a designer writes: a new preset from a base with settings set, the track sound's lines, notes
// after #, and an engine built-in given a sound.
void testTheDataReads() {
    const std::string text =
        "# notes are passed by\n"
        "\n"
        "new PADS / Warm Pad   # a note after a line too\n"
        "base 2\n"
        "set 27 70 28 60\n"
        "macros 0.4 0.5 0.5 0.5 0.5 0.5 0.5 0.9\n"
        "fx 1 chorus 0.3 0.6 0 0.7\n"
        "fx 3 hall 0.7 0.6 0.45 0.35\n"
        "send 2 0.25\n"
        "glidefrom 2\n"
        "mod 1 1 0 0.6 9 0 0 0\n"
        "mod 2 2 19 0.25 5 0 0 0\n"
        "modsteps 2 4 0 0 1 -1 0.5 -0.5\n"
        "new PADS / Bare\n"
        "base 33\n"            // the one before: an added one, its settings and macros
        "set 16 10\n"
        "new PADS / Empty\n"
        "whole\n"              // a whole sound with nothing in it: picked, it empties the track's
        "preset 3\n"           // an engine built-in, given a sound
        "send 1 0.5\n";
    const PresetData data = readPresetData(TrackKind::Jx3p, text);
    for (const std::string& p : data.problems) std::printf("  %s\n", p.c_str());
    CHECK(data.problems.empty());
    CHECK(data.added.size() == 3 && data.sounds.size() == static_cast<std::size_t>(Jx3p::presetCount()));
    const UserPreset& pad = data.added[0];
    CHECK(pad.folder == "PADS" && pad.name == "Warm Pad");
    const Jx3pPatch two = Jx3p::presetPatch(1);
    for (int id = 0; id < jx3p::kPatchSettings; ++id) CHECK(pad.values[static_cast<std::size_t>(id)] == (id == jx3p::Attack ? 70 : id == jx3p::Decay ? 60 : two.value[id]));
    CHECK(pad.values.size() == static_cast<std::size_t>(jx3p::kPatchSettings));
    CHECK(pad.macros[0] == 0.4f && pad.macros[7] == 0.9f && pad.macros[3] == 0.5f);
    CHECK(pad.sound.whole && pad.sound.effects[0].kind == static_cast<int>(EffectKind::Chorus) && pad.sound.effects[0].param[1] == 0.6f);
    CHECK(pad.sound.effects[1].kind == 0 && pad.sound.effects[2].kind == static_cast<int>(EffectKind::Hall) && pad.sound.effects[2].param[3] == 0.35f);
    CHECK(pad.sound.send[0] == 0.f && pad.sound.send[1] == 0.25f && pad.sound.glideFrom == kFromNearest);
    CHECK(pad.sound.mods[0].kind == kModLfo && pad.sound.mods[0].target == 0 && std::fabs(pad.sound.mods[0].depth - 0.2f) < 1e-6f && pad.sound.mods[0].rate == kModRateTwoBars);
    CHECK(pad.sound.mods[1].kind == kModStepper && pad.sound.mods[1].target == 19 && pad.sound.mods[1].length == 4 && pad.sound.mods[1].steps[1] == -1.f && pad.sound.mods[1].steps[4] == 0.f);
    const UserPreset& bare = data.added[1];
    for (int id = 0; id < jx3p::kPatchSettings; ++id) CHECK(bare.values[static_cast<std::size_t>(id)] == (id == jx3p::Cutoff ? 10 : pad.values[static_cast<std::size_t>(id)]));
    CHECK(bare.macros == pad.macros && !bare.sound.whole); // (the base's settings and macros, not its sound)
    CHECK(data.added[2].sound.whole && trackSoundText(TrackKind::Jx3p, data.added[2].sound).empty());
    CHECK(data.sounds[2].whole && data.sounds[2].send[0] == 0.5f);
    for (int i = 0; i < Jx3p::presetCount(); ++i) CHECK(data.sounds[static_cast<std::size_t>(i)].whole == (i == 2));
}

// What a designer gets wrong: every slip is named with its line, the rest is still read, and nothing
// past a setting's range or not a number gets in.
void testTheDataSaysWhatIsWrong() {
    const std::string text =
        "fx 1 hall 0.5\n"                            // 1 outside a preset
        "new PADS\n"                                 // 2 no " / "
        "new BANK A / Mine\n"                        // 3 an engine folder
        "new USER / Mine\n"                          // 4 the player's folder
        "new A FOLDER FAR TOO LONG / Mine\n"         // 5 a folder too long
        "new PADS / One\n"                           // 6 (fine)
        "set 17 1e300 16 -1e300 99 5 15 -7 3 2.5\n"  // 7 five slips: too big, too small, no such id, under its least (15 HPF: 0), not whole
        "settings 1 2 1\n"                           // (fine: the first three)
        "frobnicate 3\n"                             // 9 a word nobody knows
        "fx 4 hall 0.5\n"                            // 10 no slot 4
        "fx 2 wobbler 0.5\n"                         // 11 no such effect
        "fx 1 chorus 2 0.5\n"                        // 12 a setting past 1 (held to 1)
        "send 1 -3\n"                                // 13 a send under 0
        "mod 1 1 12 0.75 8 0 0 0\n"                  // (aimed at slot 2's first setting: an empty slot)
        "macros 0.5 0.5\n"                           // 15 not eight
        "base 40\n"                                  // 16 no such built-in yet
        "new LEADS / Two\n"                          // 17 (fine; the MOD's slip is named here, as the preset before it ends)
        "new PADS / Three\n"                         // 18 PADS again after LEADS
        "new LEADS / Two\n"                          // 19 a name its folder has
        "preset 0\n"                                 // 20 from 1
        "preset 99\n"                                // 21 past the engine's
        "preset 4\n"
        "set 3 4\n"                                  // 23 an engine built-in takes only the sound's lines
        "glidefrom 1\n"
        "new LAST / Pair\n"                          // 25 (fine)
        "set 3\n";                                   // 26 a pair cut short (twice: and nothing set)
    const PresetData data = readPresetData(TrackKind::Jx3p, text);
    const auto said = [&](int line) {
        const std::string start = "line " + std::to_string(line) + ":";
        int n = 0;
        for (const std::string& p : data.problems) n += p.compare(0, start.size(), start) == 0;
        return n;
    };
    CHECK(said(1) == 1 && said(2) == 1 && said(3) == 1 && said(4) == 1 && said(5) == 1 && said(6) == 0);
    CHECK(said(7) == 5 && said(8) == 0 && said(9) == 1 && said(10) == 1 && said(11) == 1 && said(12) == 1 && said(13) == 1);
    CHECK(said(15) == 1 && said(16) == 1 && said(17) == 1 && said(18) == 1 && said(19) == 1 && said(20) == 1 && said(21) == 1 && said(22) == 0 && said(23) == 1 && said(24) == 0);
    CHECK(said(25) == 0 && said(26) == 2);
    CHECK(data.problems.size() == 25u);
    if (data.problems.size() != 25u)
        for (const std::string& p : data.problems) std::printf("    %s\n", p.c_str());
    CHECK(data.added.size() == 3 && data.added[0].name == "One" && data.added[1].name == "Two");
    CHECK(data.added[0].values[jx3p::Dco2Range] == Jx3p::presetPatch(0).value[jx3p::Dco2Range] && Jx3p::presetPatch(0).value[jx3p::Dco2Range] != Jx3p::presetPatch(1).value[jx3p::Dco2Range]); // no base: the first built-in's
    const UserPreset& one = data.added[0];
    CHECK(one.values[jx3p::Resonance] == 100 && one.values[jx3p::Cutoff] == 0 && one.values[jx3p::Hpf] == 0 && one.values[3] == 1);
    CHECK(one.values[0] == 1 && one.values[1] == 2 && one.values[2] == 1); // settings 1 2 1, after the set
    CHECK(one.sound.effects[0].param[0] == 1.f && one.sound.send[0] == 0.f && one.sound.effects[1].kind == 0 && one.sound.effects[3 - 1].kind == 0);
    CHECK(one.sound.mods[0].kind == kModOff); // aimed at nothing there: OFF
    CHECK(one.macros[0] == 0.5f && one.macros[2] == 0.5f);
    CHECK(data.sounds[3].whole && data.sounds[3].glideFrom == kFromPaired);
}

// A built-in is named by its NAME (capitals not counted), by FOLDER / NAME where two folders share
// it, or by its place: `base` among every built-in before the one being written, `preset` among the
// engine's own. A name nobody has, or one two folders share, is a problem named with its line, and
// nothing is taken from it.
void testABuiltInByItsName() {
    {
        const std::string text =
            "new MINE / By Name\n"
            "base church bell\n"      // 2 capitals not counted
            "new MINE / By Place\n"
            "base 19\n"               // 4 the same, by its place
            "new MINE / Of Mine\n"
            "base  By Name  \n"       // 6 an added one before it, spaces round the name passed by
            "new MINE / In Its Folder\n"
            "base WOOD AND SKIN / Tom\n"
            "preset Wine Glass\n"     // 9 one of the engine's own, given a sound
            "send 2 0.5\n"
            "preset Bells / Crystal\n"
            "send 1 0.25\n";
        const PresetData data = readPresetData(TrackKind::Physic, text);
        for (const std::string& p : data.problems) std::printf("  %s\n", p.c_str());
        CHECK(data.problems.empty() && data.added.size() == 4u);
        int bell = -1, tom = -1, glass = -1, crystal = -1;
        for (int i = 0; i < Physic::presetCount(); ++i) {
            const std::string name = Physic::presetName(i);
            bell = name == "Church Bell" ? i : bell, tom = name == "Tom" ? i : tom, glass = name == "Wine Glass" ? i : glass, crystal = name == "Crystal" ? i : crystal;
        }
        CHECK(bell == 18 && tom >= 0 && glass >= 0 && crystal >= 0);
        const PhysicPatch bellPatch = Physic::presetPatch(bell), tomPatch = Physic::presetPatch(tom);
        const std::vector<int> bellValues(bellPatch.value, bellPatch.value + presetSettingCount(TrackKind::Physic));
        const std::vector<int> tomValues(tomPatch.value, tomPatch.value + presetSettingCount(TrackKind::Physic));
        CHECK(data.added[0].values == bellValues && data.added[1].values == bellValues && data.added[2].values == bellValues && data.added[3].values == tomValues);
        CHECK(data.sounds[static_cast<std::size_t>(glass)].send[1] == 0.5f && data.sounds[static_cast<std::size_t>(crystal)].send[0] == 0.25f);
    }
    {
        const std::string text =
            "new MINE / One\n"
            "base Chruch Bell\n"         // 2 nobody has it
            "base One\n"                 // 3 not itself: only one BEFORE it
            "base BELLS / Tom\n"         // 4 not in that folder
            "base\n"                     // 5 nothing named
            "base 2.5\n"                 // 6 not a place
            "set 4 70\n"
            "preset One\n";              // 8 an added one is not the engine's own
        const PresetData data = readPresetData(TrackKind::Physic, text);
        const auto said = [&](int line) {
            const std::string start = "line " + std::to_string(line) + ":";
            int n = 0;
            for (const std::string& p : data.problems) n += p.compare(0, start.size(), start) == 0;
            return n;
        };
        CHECK(said(1) == 0 && said(2) == 1 && said(3) == 1 && said(4) == 1 && said(5) == 1 && said(6) == 1 && said(7) == 0 && said(8) == 1);
        CHECK(data.problems.size() == 6u && data.problems[0].find("\"Chruch Bell\"") != std::string::npos);
        const PhysicPatch firstPatch = Physic::presetPatch(0);
        const std::vector<int> first(firstPatch.value, firstPatch.value + presetSettingCount(TrackKind::Physic));
        CHECK(data.added.size() == 1u && data.added[0].values[physic::Decay] == 70); // nothing taken from a name not found: the first built-in's, then the set
        CHECK(std::vector<int>(data.added[0].values.begin(), data.added[0].values.begin() + physic::Decay) == std::vector<int>(first.begin(), first.begin() + physic::Decay));
    }
    {
        // FM-6's cartridges share names: the folder says which. (Two of a name whose sounds differ.)
        const int count = presetSettingCount(TrackKind::Fm6);
        int one = -1, two = -1;
        for (int i = 0; i < enginePresets(TrackKind::Fm6) && two < 0; ++i)
            for (int j = i + 1; j < enginePresets(TrackKind::Fm6) && two < 0; ++j) {
                const Fm6Patch a = Fm6::presetPatch(i), b = Fm6::presetPatch(j);
                if (std::string(Fm6::presetName(i)) == Fm6::presetName(j) && std::vector<int>(a.value, a.value + count) != std::vector<int>(b.value, b.value + count)) one = i, two = j;
            }
        CHECK(one >= 0 && two >= 0);
        if (two < 0) return;
        const std::string name = Fm6::presetName(two), folder = Fm6::presetCategory(two);
        const PresetData data = readPresetData(TrackKind::Fm6, "new MINE / Two\nbase " + name + "\nnew MINE / Three\nbase " + folder + " / " + name + "\n");
        CHECK(data.problems.size() == 1u && data.problems[0].find("line 2: 2 built-ins are called \"" + name + "\"") == 0);
        const Fm6Patch twoPatch = Fm6::presetPatch(two), firstPatch = Fm6::presetPatch(0);
        CHECK(data.added.size() == 2u && data.added[1].values == std::vector<int>(twoPatch.value, twoPatch.value + count));
        CHECK(data.added[0].values == std::vector<int>(firstPatch.value, firstPatch.value + count)); // nothing taken from a name two share
    }
}

// ---- the player's own presets ------------------------------------------------------------------

// SAVE writes the track's whole sound, and picking it again puts every part of it back, in the
// project and in the engine; one step of undo takes the pick back.
void testASavedPresetHoldsTheWholeSound() {
    Rig rig;
    Session& session = rig.session();
    const std::string folder = folderMade();
    session.usePresetFolder(folder);
    for (TrackKind kind : kSynths) {
        CHECK(session.addTrack(kind));
        const int track = rig.project().trackCount() - 1;
        TrackData& t = rig.project().tracks[track];
        session.chooseSynthPreset(track, 1);
        session.setSynthMacro(track, 3, 0.8f);
        dress(session, track);
        rig.settle();
        const std::string sound = soundNow(t);
        CHECK(!sound.empty());
        CHECK(session.savePreset(track, "WHOLE"));
        const int mine = builtInPresets(kind);
        CHECK(t.preset == mine);
        std::string file;
        CHECK(readTextFile(folder + "/WHOLE" + instrument(kind)->presetEnding, file));
        // The file: the synth's lines as before, then "whole" and the song file's own lines.
        CHECK(file.find("\nwhole\nfx 1 chorus") != std::string::npos && file.find("\nfx 3 hall") != std::string::npos && file.find("\nsend 2 0.6\n") != std::string::npos);
        CHECK(file.find("\nglidefrom 1\n") != std::string::npos && file.find("\nmod 1 1 ") != std::string::npos && file.find("\nmodsteps 2 8 ") != std::string::npos);
        CHECK(file.substr(file.find("\nwhole\n") + 7) == sound);
        CHECK(file.find("mix") == std::string::npos); // the mixer is the song's balance, not the sound's
        const UserPreset& kept = userPresets(kind)[0];
        CHECK(kept.sound.whole && trackSoundText(kind, kept.sound) == sound && kept.macros[3] == 0.8f);

        // Everything taken off, and the preset picked: all of it back, the engine too.
        for (int slot = 0; slot < kTrackSlots; ++slot) session.setEffect(track, slot, EffectKind::None);
        session.setSend(track, 0, 0.f);
        session.setSend(track, 1, 0.f);
        session.setGlideFrom(track, kFromTop);
        session.setMod(track, 1, ModSettings());
        session.chooseSynthPreset(track, 0);
        rig.settle();
        CHECK(soundNow(t).empty());
        const int steps = session.undoSteps();
        session.chooseSynthPreset(track, mine);
        rig.settle();
        CHECK(soundNow(t) == sound && t.macro[3] == 0.8f);
        CHECK(engineAgrees(rig, track));
        CHECK(added(rig, track, effectLane(2, 3)) == 0.25f);
        // One step of undo: the pick taken back whole. (By the eleventh kind the history is full,
        // kUndoLevels, and a new step pushes the oldest out; the undo below still proves it one step.)
        CHECK(session.undoSteps() == std::min(steps + 1, Session::kUndoLevels));
        CHECK(session.undo());
        rig.settle();
        CHECK(soundNow(t).empty() && t.preset == 0 && t.macro[3] == 0.5f);
        CHECK(engineAgrees(rig, track));
        CHECK(added(rig, track, effectLane(2, 3)) == 0.f);
        setUserPresets(kind, {});
        std::remove((folder + "/WHOLE" + instrument(kind)->presetEnding).c_str());
    }
    removeFolder(folder);
}

// A preset file written before the track sound was saved (no "whole"), or by hand with nothing past
// the synth, is plain: picked, it leaves the track's effects alone. One saved WHOLE with nothing in
// it empties them, as the track was when it was saved.
void testAnOlderFileIsPlain() {
    Rig rig;
    Session& session = rig.session();
    const std::string folder = folderMade();
    CHECK(writeTextFile(folder + "/OLD.fm6", "apotheca-preset 1\nsynth fm6\nmacros 0.5 0.5 0.5 0.5 0.5 0.5 0.5 0.5\nsettings 1 2 3\n"));
    CHECK(writeTextFile(folder + "/BARE.fm6", "apotheca-preset 1\nsynth fm6\nmacros 0.5 0.5 0.5 0.5 0.5 0.5 0.5 0.5\nsettings 1 2 3\nwhole\n"));
    session.usePresetFolder(folder);
    CHECK(session.addTrack(TrackKind::Fm6));
    const int track = 1, first = builtInPresets(TrackKind::Fm6);
    TrackData& t = rig.project().tracks[track];
    CHECK(userPresets(TrackKind::Fm6).size() == 2 && userPresets(TrackKind::Fm6)[1].name == "OLD");
    dress(session, track);
    rig.settle();
    const std::string mine = soundNow(t);
    session.chooseSynthPreset(track, first + 1); // OLD
    rig.settle();
    CHECK(soundNow(t) == mine && t.fm6.value[0] == 1 && t.fm6.value[2] == 3);
    session.chooseSynthPreset(track, first); // BARE: whole, and empty
    rig.settle();
    CHECK(soundNow(t).empty() && t.glideFrom == kFromTop);
    CHECK(engineAgrees(rig, track));
    setUserPresets(TrackKind::Fm6, {});
    removeFolder(folder);
}

// A damaged preset file is read as carefully as a song: numbers held as doubles first, words nobody
// knows passed by, a MOD aimed at nothing OFF, and a file with no settings refused.
void testADamagedFile() {
    UserPreset p;
    const std::string text =
        "apotheca-preset 1\r\n"
        "synth physic\r\n"
        "macros 1e300 -1e300 0.25 0.5 0.5 0.5 0.5 0.5 0.7 nan\r\n" // (a "nan" ends what `>>` reads of a line)
        "macros nan 0.1\r\n"
        "settings 1e300 -1e300 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 nan\r\n"
        "whatever 1 2 3\r\n"
        "fx 1 hall 1e300 -5 0.5 9\r\n"
        "fx 2 chorus nan 0.5\r\n"
        "fx 2 wobbler 0.5\r\n"
        "fx nan chorus 0.5\r\n"
        "fx 1e300 chorus 0.5\r\n"
        "send 1 nan\r\n"
        "send 2 1e300\r\n"
        "send 3 0.5\r\n"
        "glidefrom 1e300\r\n"
        "mod 1 1 17 0.75 1e300 -4 9\r\n"              // aimed at slot 3: empty, so OFF
        "mod 2 1 9 1e300 -3 8 0 0 1e300\r\n"           // HALL's DECAY, depth past the most, rate unknown, speed past the most
        "modsteps 2 1e300 0.5 7 1e300 -1e300 0.5 nan 0.25\r\n"
        "mod 9 1 9 0.5\r\n";
    CHECK(readPresetFile(TrackKind::Physic, text, p));
    CHECK(p.macros.size() == 8u && p.macros[0] == 1.f && p.macros[1] == 0.f && p.macros[2] == 0.25f && p.macros[7] == 0.5f);
    CHECK(static_cast<int>(p.values.size()) == presetSettingCount(TrackKind::Physic));
    CHECK(p.values[0] == 1000000 && p.values[1] == -1000000 && p.values[2] == 3 && p.values[17] == 18);
    CHECK(p.sound.whole);
    const EffectData& hall = p.sound.effects[0];
    CHECK(hall.kind == static_cast<int>(EffectKind::Hall) && hall.param[0] == 1.f && hall.param[1] == 0.f && hall.param[2] == 0.5f && hall.param[3] == 1.f);
    const EffectData& chorus = p.sound.effects[1]; // "nan" read as nothing: its usual settings
    CHECK(chorus.kind == static_cast<int>(EffectKind::Chorus) && chorus.param[0] == effectInfo(EffectKind::Chorus).defaults[0] && chorus.param[1] == effectInfo(EffectKind::Chorus).defaults[1]);
    CHECK(p.sound.effects[2].kind == 0);
    CHECK(p.sound.send[0] == 0.f && p.sound.send[1] == 1.f && p.sound.glideFrom == kFromTop);
    CHECK(p.sound.mods[0].kind == kModOff);
    const ModSettings& m = p.sound.mods[1];
    CHECK(m.kind == kModLfo && m.target == 9 && m.depth == 1.f && m.rate == kModRateBar && m.speed == kModSpeedMost);
    CHECK(m.length == kModSteps && m.slew == 0.5f && m.chance == 1.f && m.steps[0] == 1.f && m.steps[1] == -1.f && m.steps[2] == 0.5f && m.steps[3] == 0.f);
    // ...and a track plays it: every sample a number.
    Rig rig;
    const std::string folder = folderMade();
    CHECK(writeTextFile(folder + "/DAMAGED.physic", text));
    rig.session().usePresetFolder(folder);
    CHECK(rig.session().addTrack(TrackKind::Physic) && userPresets(TrackKind::Physic).size() == 1);
    rig.session().chooseSynthPreset(1, builtInPresets(TrackKind::Physic));
    rig.settle();
    for (int id = 0; id < physic::kSettings; ++id) CHECK(rig.project().tracks[1].physic.value[id] >= physic::settingMin(id) && rig.project().tracks[1].physic.value[id] <= physic::settingMax(id));
    CHECK(engineAgrees(rig, 1));
    rig.session().audition(1, 60, 0.8f);
    bool numbers = true;
    for (float v : rig.render(48000)) numbers = numbers && std::isfinite(v);
    CHECK(numbers);
    setUserPresets(TrackKind::Physic, {});
    removeFolder(folder);
    // Not a preset at all, or no settings: refused.
    UserPreset none;
    CHECK(!readPresetFile(TrackKind::Physic, "apotheca-song 1\nsettings 1 2\n", none));
    CHECK(!readPresetFile(TrackKind::Physic, "apotheca-preset 1\nwhole\nfx 1 hall 0.5\n", none));
    CHECK(!readPresetFile(TrackKind::Physic, "", none));
}

// ---- built-ins with a sound ---------------------------------------------------------------------

// A built-in that carries a track sound puts it in, and undo brings back what was there; a plain one
// leaves the player's own alone; and passing over a whole one onto a plain one gives the player's
// own back, unless something was turned in between.
void testABuiltInWithItsSound() {
    const PresetData shipped = builtInData(TrackKind::Jx3p);
    const std::string text =
        "preset 4\n"
        "fx 2 plate 0.2 0.5 0.6 0.4\n"
        "send 2 0.3\n"
        "mod 1 1 20 0.75 8 4 0 0\n"           // a SQUARE on the ECHO send, +50%
        "preset 6\n"
        "fx 2 plate 0.2 0.5 0.6 0.4\n"
        "send 2 0.3\n"
        "mod 1 1 20 0.9 8 4 0 0\n"           // preset 4's MOD, deeper: +80%
        "new MORE / Added\n"
        "base 5\n"
        "fx 1 shimmer 0.5 0.6 0.6 0.3\n"
        "mod 2 1 11 0.25 8 4 0 0\n"           // a SQUARE on SHIMMER's MIX, -50%
        "new MORE / Plain Added\n"
        "base 6\n";
    useBuiltInDataForTests(TrackKind::Jx3p, readPresetData(TrackKind::Jx3p, text));
    CHECK(builtInData(TrackKind::Jx3p).problems.empty());
    Rig rig;
    Session& session = rig.session();
    CHECK(session.addTrack(TrackKind::Jx3p));
    const int track = 1, engine = Jx3p::presetCount();
    TrackData& t = rig.project().tracks[track];
    CHECK(builtInPresets(TrackKind::Jx3p) == engine + 2 && std::string(jx3pSpec().presetCategory(engine)) == "MORE");
    CHECK(jx3pSpec().folderNote(engine) == kJaxepGuessNote && jx3pSpec().folderNote(0) == kJaxepBankNote); // an added folder's speeds are guesses too
    // The player's own: a FILTER in slot 1, a send, a MOD on it.
    session.setEffect(track, 0, EffectKind::Filter);
    session.setEffectParam(track, 0, 0, 0.3f);
    session.setSend(track, 0, 0.4f);
    CHECK(session.setMod(track, 1, mod(kModLfo, effectLane(0, 0), 0.5f)));
    rig.settle();
    const std::string mine = soundNow(t);
    // A plain built-in: the sound is left.
    session.chooseSynthPreset(track, 2);
    rig.settle();
    CHECK(soundNow(t) == mine && t.preset == 2);
    // A built-in with its sound: PLATE in slot 2, the other slots empty, SPACE 0.3, ECHO 0, the MOD.
    const int steps = session.undoSteps();
    session.chooseSynthPreset(track, 3);
    rig.settle();
    CHECK(t.effects[0].kind == 0 && t.effects[1].kind == static_cast<int>(EffectKind::Plate) && t.effects[1].param[3] == 0.4f && t.effects[2].kind == 0);
    CHECK(t.send[0] == 0.f && t.send[1] == 0.3f && t.mods[0].kind == kModLfo && t.mods[1].kind == kModOff);
    CHECK(engineAgrees(rig, track) && added(rig, track, 20) == 0.5f && added(rig, track, effectLane(0, 0)) == 0.f);
    for (int id = 0; id < jx3p::kPatchSettings; ++id) CHECK(t.jx3p.value[id] == Jx3p::presetPatch(3).value[id]);
    CHECK(session.undoSteps() == steps + 1);
    // Undo: the plain one and the player's own, the engine too.
    CHECK(session.undo());
    rig.settle();
    CHECK(soundNow(t) == mine && t.preset == 2 && engineAgrees(rig, track) && added(rig, track, effectLane(0, 0)) == 0.5f);
    CHECK(session.redo());
    rig.settle();
    CHECK(t.preset == 3 && t.effects[1].kind == static_cast<int>(EffectKind::Plate));
    CHECK(session.undo());
    rig.settle();
    // Passing over it: the whole one, then a plain one, gives the player's own back...
    session.chooseSynthPreset(track, 3);
    session.chooseSynthPreset(track, 4);
    rig.settle();
    CHECK(soundNow(t) == mine && t.preset == 4 && engineAgrees(rig, track));
    // ...across two whole ones too (the added one, then the built-in, then plain)...
    session.chooseSynthPreset(track, engine);
    CHECK(t.effects[0].kind == static_cast<int>(EffectKind::Shimmer) && t.mods[1].target == effectLane(0, 3));
    session.chooseSynthPreset(track, 3);
    session.chooseSynthPreset(track, engine + 1);
    rig.settle();
    CHECK(soundNow(t) == mine && engineAgrees(rig, track));
    // ...but not once anything was turned after the whole one came: the track's sound is the player's then.
    session.chooseSynthPreset(track, 3);
    session.setEffectParam(track, 1, 0, 0.9f);
    const std::string turned = soundNow(t);
    session.chooseSynthPreset(track, 4);
    rig.settle();
    CHECK(soundNow(t) == turned && turned != mine);
    // Saving leaves nothing to give back: the sound is the player's own preset's.
    const std::string folder = folderMade();
    session.usePresetFolder(folder);
    session.chooseSynthPreset(track, 4);
    session.chooseSynthPreset(track, 3);
    const std::string plate = soundNow(t);
    CHECK(session.savePreset(track, "MINE"));
    session.chooseSynthPreset(track, 4);
    CHECK(soundNow(t) == plate);
    setUserPresets(TrackKind::Jx3p, {});
    removeFolder(folder);
    // Another song, another instrument, a track added or taken away: nothing to give back either...
    const auto plainAfter = [&](int on, const std::function<void()>& between) {
        session.chooseSynthPreset(on, 4);
        for (int slot = 0; slot < kTrackSlots; ++slot) session.setEffect(on, slot, EffectKind::None);
        session.setEffect(on, 0, EffectKind::Filter);
        session.chooseSynthPreset(on, 3);
        between();
        session.chooseSynthPreset(on, 4);
        rig.settle();
        return rig.project().tracks[on].effects[1].kind == static_cast<int>(EffectKind::Plate);
    };
    CHECK(plainAfter(track, [&] { session.applyProject(); }));
    CHECK(plainAfter(track, [&] { CHECK(session.setTrackKind(track, TrackKind::Phazed) && session.setTrackKind(track, TrackKind::Jx3p)); }));
    // ...but a track taken away takes its memory with it, and the one after it brings its own.
    CHECK(session.addTrack(TrackKind::Jx3p) && session.addTrack(TrackKind::Jx3p));
    session.chooseSynthPreset(3, 4);
    session.setEffect(3, 0, EffectKind::Filter);
    session.chooseSynthPreset(3, 3); // the whole one on track 4, its FILTER remembered
    CHECK(session.removeTrack(2));   // track 4 is track 3 now
    session.chooseSynthPreset(2, 4);
    rig.settle();
    CHECK(rig.project().tracks[2].effects[0].kind == static_cast<int>(EffectKind::Filter) && rig.project().tracks[2].effects[1].kind == 0);
    CHECK(session.addTrack(TrackKind::Jx3p)); // a new track there has nothing to give back
    session.setEffect(3, 0, EffectKind::Filter);
    session.chooseSynthPreset(3, 4);
    CHECK(rig.project().tracks[3].effects[0].kind == static_cast<int>(EffectKind::Filter));
    // WRITE on and the song playing: a preset's sound is written into no lane (its MOD's DEPTH, its sends).
    session.chooseSynthPreset(track, 3);
    session.setWriting(true);
    session.togglePlay(false);
    rig.frames(2);
    rig.render(4800);
    session.chooseSynthPreset(track, 5); // the MOD stays on, deeper: a turn of DEPTH, were it the knob's
    rig.frames(2);
    rig.render(4800);
    session.togglePlay(false);
    session.setWriting(false);
    bool written = false;
    for (int scene = 0; scene < kMaxScenes; ++scene)
        for (int lane = 0; lane < kAutoLanes; ++lane)
            for (int i = 0; i < kAutoSteps; ++i) written = written || rig.project().tracks[track].automation[scene][lane][i] != kAutoNone;
    CHECK(!written && t.mods[0].kind == kModLfo && std::fabs(t.mods[0].depth - 0.8f) < 1e-6f);
    useBuiltInDataForTests(TrackKind::Jx3p, shipped);
}

// What is heard while browsing is what loads, and browsing many presets each with a sound, fast,
// loses no command: every step's sound is the engine's, the queue never fills.
void testBrowsingMany() {
    const PresetData shipped = builtInData(TrackKind::Fm6);
    std::string text;
    const char* const kinds[] = {"chorus", "hall", "tape", "plate", "fold", "ring"};
    for (int i = 0; i < 200; ++i) {
        char line[200];
        std::snprintf(line, sizeof line, "new MANY %d / Number %d\nbase %d\nfx %d %s 0.%d 0.5 0.5 0.5\nsend %d 0.%d\nmod 1 1 %d 0.75 8 4 0 0\n%s", i / 50, i, i % 160 + 1,
                      i % 3 + 1, kinds[i % 6], i % 10, i % 2 + 1, i % 9, 20 + i % 2, i % 4 == 0 ? "glidefrom 3\n" : "");
        text += line;
    }
    useBuiltInDataForTests(TrackKind::Fm6, readPresetData(TrackKind::Fm6, text));
    CHECK(builtInData(TrackKind::Fm6).problems.empty() && builtInData(TrackKind::Fm6).added.size() == 200u);
    Rig rig;
    Session& session = rig.session();
    CHECK(session.addTrack(TrackKind::Fm6));
    TrackData& t = rig.project().tracks[1];
    const unsigned dropped = rig.engine->dropped();
    // The D-pad held at the list's pace: a preset a frame, a frame's sound between.
    for (int i = 0; i < 200; ++i) {
        session.chooseSynthPreset(1, enginePresets(TrackKind::Fm6) + i);
        rig.frames(1);
        rig.render(256);
        CHECK(t.effects[i % 3].kind == static_cast<int>(effectFromWord(kinds[i % 6])) && (t.send[i % 2] > 0.f) == (i % 9 != 0));
    }
    CHECK(rig.engine->dropped() == dropped);
    rig.settle();
    CHECK(engineAgrees(rig, 1));
    // Back through them two a frame (faster than the stick's ten a second): still nothing lost.
    for (int i = 199; i >= 0; --i) {
        session.chooseSynthPreset(1, enginePresets(TrackKind::Fm6) + i);
        if (i % 2) continue;
        rig.frames(1);
        rig.render(256);
    }
    rig.settle();
    CHECK(rig.engine->dropped() == dropped);
    CHECK(engineAgrees(rig, 1) && t.preset == enginePresets(TrackKind::Fm6));
    // All 200 between two frames (no hand does it) fill the queue; the song is sent again once the
    // engine has caught up, and the engine holds what the track shows.
    for (int i = 0; i < 200; ++i) session.chooseSynthPreset(1, enginePresets(TrackKind::Fm6) + i);
    CHECK(rig.engine->dropped() > dropped);
    for (int f = 0; f < 30; ++f) {
        rig.render(4096);
        rig.frames(1);
    }
    CHECK(engineAgrees(rig, 1) && t.preset == enginePresets(TrackKind::Fm6) + 199);
    useBuiltInDataForTests(TrackKind::Fm6, shipped);
}

// A song file's track lines are written and read as before (the writer and reader the presets
// share): the song's own text, read and written again, is the same.
void testTheSongFileIsAsItWas() {
    Rig rig;
    Session& session = rig.session();
    CHECK(session.addTrack(TrackKind::Jx3p));
    dress(session, 1);
    rig.settle();
    const std::string text = songText(rig.project());
    CHECK(text.find("\nfx 1 chorus") != std::string::npos && text.find("\nmodsteps 2 ") != std::string::npos && text.find("\nglidefrom 1\n") != std::string::npos);
    std::unique_ptr<Project> again(new Project);
    CHECK(parseSong(text, *again) && songText(*again) == text);
    CHECK(trackSoundText(TrackKind::Jx3p, trackSoundOf(again->tracks[1])) == soundNow(rig.project().tracks[1]));
}

// `--show`: every built-in that carries a track sound, as the device reads it, for the presets'
// designers to check what they wrote (docs/plans/presets-plan.md).
std::string targetName(TrackKind kind, const TrackSound& sound, int target) {
    char text[64];
    if (modTargetIsMacro(target)) return std::string("macro ") + specFor(kind)->macroNames[target - kModFirstMacro];
    if (modTargetIsEffect(target)) {
        const EffectKind effect = static_cast<EffectKind>(sound.effects[modTargetSlot(target)].kind);
        std::snprintf(text, sizeof text, "slot %d %s %s", modTargetSlot(target) + 1, effectInfo(effect).name, effectInfo(effect).paramNames[modTargetSetting(target)]);
        return text;
    }
    return target == 20 ? "the ECHO send" : target == 21 ? "the SPACE send" : target == kModTargetLevel ? "LEVEL" : target == kModTargetPan ? "PAN" : "?";
}
void show() {
    for (TrackKind kind : kSynths) {
        const SynthSpec& spec = *specFor(kind);
        for (int i = 0; i < builtInPresets(kind); ++i) {
            const TrackSound* sound = presetSound(kind, i);
            const bool isAdded = i >= enginePresets(kind);
            if (!sound && !isAdded) continue;
            std::printf("%s %d: %s / %s%s\n", instrument(kind)->name, i + 1, spec.presetCategory(i), spec.presetName(i), sound ? "" : " (plain)");
            if (isAdded) {
                const UserPreset& p = *listedPreset(kind, i);
                std::printf("  macros:");
                for (int m = 0; m < kSynthMacros; ++m) {
                    char text[32];
                    spec.macroText(m, p.macros[static_cast<std::size_t>(m)], text, sizeof text);
                    std::printf(" %s %s%s", spec.macroNames[m], text, m + 1 < kSynthMacros ? "," : "\n");
                }
            }
            if (!sound) continue;
            for (int slot = 0; slot < kTrackSlots; ++slot) {
                const EffectKind effect = static_cast<EffectKind>(sound->effects[slot].kind);
                if (effect == EffectKind::None) continue;
                std::printf("  slot %d %s:", slot + 1, effectInfo(effect).name);
                for (int k = 0; k < effectInfo(effect).params; ++k) {
                    char text[32];
                    effectParamText(effect, k, sound->effects[slot].param[k], text, sizeof text, sound->effects[slot].param);
                    std::printf(" %s %s%s", effectInfo(effect).paramNames[k], text, k + 1 < effectInfo(effect).params ? "," : "\n");
                }
            }
            std::printf("  sends: ECHO %.0f%%, SPACE %.0f%%; GLIDE FROM %d\n", sound->send[0] * 100.0, sound->send[1] * 100.0, sound->glideFrom);
            for (int m = 0; m < kModsPerTrack; ++m) {
                const ModSettings& mod = sound->mods[m];
                if (mod.kind == kModOff) continue;
                std::printf("  MOD %d: %s%s, %s, %+.0f%%, on %s\n", m + 1, mod.kind == kModLfo ? "LFO " : "STEPPER", mod.kind == kModLfo ? modShapeName(mod.shape) : "",
                            modRateInfo(mod.rate).name, mod.depth * 100.0, targetName(kind, *sound, mod.target).c_str());
                if (mod.kind == kModStepper) {
                    std::printf("    its row, %d long:", mod.length);
                    for (int k = 0; k < mod.length; ++k) std::printf(" %+.2f", mod.steps[k]);
                    std::printf("\n");
                }
            }
        }
    }
}

// ---- PHYSIC's added presets, heard through their whole sound ---------------------------------------

// What one preset gave, playing the phrase through its synth, its slots, its sends into a new song's
// buses (TAPE on ECHO, HALL on SPACE) and its MODs (docs/plans/physic-plan.md, section 17).
struct Heard {
    double loudestDb = -200.0; // the loudest tenth of a second, RMS of the louder side, dB of full scale
    float peak = 0.f;          // the largest sample, anywhere, the tail too
    double tail = 0.0;         // seconds from Stop to the last tenth over -80 dB
    bool ended = false;        // silent for 12 s before the cap
    bool numbers = true;       // every sample a number
    float modSwing[kModsPerTrack] = {}; // how far what each MOD adds moved while playing (0: did not move)
    double cost = 0.0;         // the engine's time over the sound's while it played: a share of a core (this machine)
};

// The phrase: four notes up, a four-key chord held, a high note, all at the level a note is placed
// at, a bar at 120 BPM played round twice, then Stop and the tail. The chord is loose notes so it
// is four strikes at one moment, as a chord is.
Heard hearPhysicPreset(int preset) {
    Heard h;
    Rig rig;
    Session& session = rig.session();
    CHECK(session.addTrack(TrackKind::Physic));
    const int track = rig.project().trackCount() - 1;
    session.chooseSynthPreset(track, preset);
    rig.settle();
    NotePattern& bar = rig.project().tracks[track].notes[0][0];
    const int phrase[][3] = {{0, 60, 2}, {2, 67, 2}, {4, 64, 2}, {6, 72, 2}, {8, 55, 6}, {8, 60, 6}, {8, 64, 6}, {8, 71, 6}, {14, 79, 2}};
    int slot = 0;
    for (const auto& n : phrase) bar.notes[slot++] = NoteEvent{n[0], n[1], static_cast<float>(n[2]), 0.f, kPlacedLevel};
    session.sendNotePattern(track, 0);
    rig.settle();
    rig.render(48000); // anything the pick sounded, gone by
    const int window = 4800;
    std::vector<float> out(2 * 768);
    double sumL = 0.0, sumR = 0.0;
    int inWindow = 0;
    long frame = 0, lastLoud = 0, stopAt = -1;
    float least[kModsPerTrack], most[kModsPerTrack];
    for (int m = 0; m < kModsPerTrack; ++m) least[m] = 1e9f, most[m] = -1e9f;
    double busy = 0.0;
    const long playFrames = 4 * 48000, cap = playFrames + 120L * 48000;
    session.togglePlay(false);
    rig.frames(1);
    while (frame < cap) {
        if (frame >= playFrames && stopAt < 0) {
            session.togglePlay(false);
            stopAt = frame;
        }
        const auto start = std::chrono::steady_clock::now();
        rig.engine->render(out.data(), 768);
        if (stopAt < 0) busy += std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        rig.frames(1);
        for (int i = 0; i < 768; ++i) {
            const float l = out[2 * i], r = out[2 * i + 1];
            h.numbers = h.numbers && std::isfinite(l) && std::isfinite(r);
            h.peak = std::max(h.peak, std::max(std::fabs(l), std::fabs(r)));
            sumL += static_cast<double>(l) * l, sumR += static_cast<double>(r) * r;
            if (++inWindow == window) {
                const double rms = std::sqrt(std::max(sumL, sumR) / window);
                h.loudestDb = std::max(h.loudestDb, 20.0 * std::log10(rms + 1e-12));
                if (rms > 1e-4) lastLoud = frame + i + 1;
                sumL = sumR = 0.0, inWindow = 0;
            }
        }
        frame += 768;
        if (stopAt < 0)
            for (int m = 0; m < kModsPerTrack; ++m) {
                const float shown = rig.engine->modShown(track, m);
                if (std::isfinite(shown)) least[m] = std::min(least[m], shown), most[m] = std::max(most[m], shown);
            }
        if (stopAt >= 0 && frame - lastLoud > 12L * 48000) {
            h.ended = true;
            break;
        }
    }
    for (int m = 0; m < kModsPerTrack; ++m) h.modSwing[m] = most[m] > least[m] ? most[m] - least[m] : 0.f;
    h.tail = (lastLoud > stopAt ? lastLoud - stopAt : 0) / 48000.0;
    h.cost = busy / (playFrames / 48000.0);
    return h;
}

// The limits every added PHYSIC preset is held to, so an edit by ear cannot break one without a word.
// The window is the engine's own 32 played the same way, with room either side (measured 2026-11-16:
// section 17 of physic-plan.md). Nothing is pinned by checksum: the owner tunes them by ear.
constexpr double kQuietestDb = -28.0, kLoudestDb = -12.0;
constexpr float kPeakMost = 0.9f;
constexpr double kTailMost = 60.0;

void testPhysicPresetsAsHeard(bool measure) {
    const TrackKind kind = TrackKind::Physic;
    const SynthSpec& spec = *specFor(kind);
    const int first = measure ? 0 : enginePresets(kind);
    if (measure) std::printf("  %-3s %-14s %-20s %8s %6s %6s %7s  %s\n", "", "folder", "name", "loudest", "peak", "tail", "cost", "MODs swing");
    for (int i = first; i < builtInPresets(kind); ++i) {
        if (!inPart(i)) continue;
        const Heard h = hearPhysicPreset(i);
        const TrackSound* sound = presetSound(kind, i);
        bool modsMove = true;
        char swing[64] = "";
        for (int m = 0; m < kModsPerTrack; ++m) {
            if (!sound || sound->mods[m].kind == kModOff) continue;
            modsMove = modsMove && h.modSwing[m] > 0.005f;
            char one[24];
            std::snprintf(one, sizeof one, " %d:%.2f", m + 1, h.modSwing[m]);
            std::strcat(swing, one);
        }
        if (measure)
            std::printf("  %-3d %-14s %-20s %6.1f dB %6.3f %5.1fs %6.2f%% %s\n", i + 1, spec.presetCategory(i), spec.presetName(i), h.loudestDb, h.peak, h.tail, h.cost * 100.0, swing);
        if (i < enginePresets(kind)) continue;
        const bool fine = h.numbers && h.loudestDb >= kQuietestDb && h.loudestDb <= kLoudestDb && h.peak < kPeakMost && h.ended && h.tail <= kTailMost && modsMove;
        if (!fine) std::printf("  PHYSIC %d %s / %s: loudest %.1f dB, peak %.3f, tail %.1f s%s%s, MODs%s\n", i + 1, spec.presetCategory(i), spec.presetName(i), h.loudestDb, h.peak, h.tail, h.ended ? "" : " (not ended)", h.numbers ? "" : ", NOT A NUMBER", swing);
        CHECK(h.numbers);
        CHECK(h.loudestDb >= kQuietestDb && h.loudestDb <= kLoudestDb);
        CHECK(h.peak < kPeakMost);
        CHECK(h.ended && h.tail <= kTailMost);
        CHECK(modsMove);
    }
}

// ---- JAX-EP's added presets, heard through their whole sound ---------------------------------------
// The same way as PHYSIC's (above), with a phrase that suits the folder, and one thing more: the
// synth's own VCA clip, counted (Jx3p::samplesClipped), must stay at 0 (the owner's call, 2026-11-15:
// nothing distorts as written). docs/plans/jx3p-plan.md, "The second set of presets".

enum class JaxepPhrase { Notes, Pad, Bass, Lead, Sequence, Count };
const char* const kJaxepPhraseNames[] = {"notes", "pad", "bass", "lead", "seq"};

// Which phrase a folder is heard with: the engine's own 32 with the notes (PHYSIC's phrase).
JaxepPhrase jaxepPhraseFor(const std::string& folder) {
    if (folder == "BASS") return JaxepPhrase::Bass;
    if (folder == "LEAD") return JaxepPhrase::Lead;
    if (folder == "PADS" || folder == "STRINGS" || folder == "ATMOS" || folder == "ORGAN") return JaxepPhrase::Pad;
    if (folder == "SEQUENCE") return JaxepPhrase::Sequence;
    return JaxepPhrase::Notes;
}

struct JaxepHeard {
    Heard heard;
    std::uint64_t clipped = 0; // samples the VCA's clip bent, the whole run
};

// The phrases, {step, key, length in steps}, a bar at 120 BPM played round twice, then Stop and the
// tail, every note at the level a note is placed at (or `level`: a keyboard's full velocity).
//   notes:    four notes up, a four-key chord held six steps, a high note (PHYSIC's phrase)
//   pad:      a four-key chord held fifteen steps, a top note over its second half
//   bass:     a line from key 34 to 48, an octave and more under the notes
//   lead:     a single line from key 72 to 79
//   sequence: sixteen sixteenths, an arpeggio over two chords
JaxepHeard hearJaxepPreset(int preset, JaxepPhrase which, float level = kPlacedLevel) {
    static const int notes[][3] = {{0, 60, 2}, {2, 67, 2}, {4, 64, 2}, {6, 72, 2}, {8, 55, 6}, {8, 60, 6}, {8, 64, 6}, {8, 71, 6}, {14, 79, 2}};
    static const int pad[][3] = {{0, 55, 15}, {0, 60, 15}, {0, 64, 15}, {0, 71, 15}, {8, 76, 7}};
    static const int bass[][3] = {{0, 36, 2}, {3, 36, 1}, {4, 43, 2}, {6, 48, 1}, {8, 34, 2}, {10, 41, 1}, {11, 46, 2}, {14, 36, 2}};
    static const int lead[][3] = {{0, 72, 3}, {3, 74, 1}, {4, 76, 4}, {8, 79, 2}, {10, 77, 2}, {12, 74, 4}};
    static const int seq[16] = {48, 60, 55, 63, 67, 63, 60, 55, 46, 58, 53, 62, 65, 62, 58, 53};
    JaxepHeard out;
    Heard& h = out.heard;
    Rig rig;
    Session& session = rig.session();
    CHECK(session.addTrack(TrackKind::Jx3p));
    const int track = rig.project().trackCount() - 1;
    session.chooseSynthPreset(track, preset);
    rig.settle();
    NotePattern& bar = rig.project().tracks[track].notes[0][0];
    int slot = 0;
    auto put = [&](int step, int key, int length) { bar.notes[slot++] = NoteEvent{step, key, static_cast<float>(length), 0.f, level}; };
    switch (which) {
    case JaxepPhrase::Pad: for (const auto& n : pad) put(n[0], n[1], n[2]); break;
    case JaxepPhrase::Bass: for (const auto& n : bass) put(n[0], n[1], n[2]); break;
    case JaxepPhrase::Lead: for (const auto& n : lead) put(n[0], n[1], n[2]); break;
    case JaxepPhrase::Sequence: for (int s = 0; s < 16; ++s) put(s, seq[s], 1); break;
    default: for (const auto& n : notes) put(n[0], n[1], n[2]); break;
    }
    session.sendNotePattern(track, 0);
    rig.settle();
    rig.render(48000); // anything the pick sounded, gone by
    const int window = 4800;
    std::vector<float> buffer(2 * 768);
    double sumL = 0.0, sumR = 0.0;
    int inWindow = 0;
    long frame = 0, lastLoud = 0, stopAt = -1;
    float least[kModsPerTrack], most[kModsPerTrack];
    for (int m = 0; m < kModsPerTrack; ++m) least[m] = 1e9f, most[m] = -1e9f;
    double busy = 0.0;
    const long playFrames = 4 * 48000, cap = playFrames + 120L * 48000;
    session.togglePlay(false);
    rig.frames(1);
    while (frame < cap) {
        if (frame >= playFrames && stopAt < 0) {
            session.togglePlay(false);
            stopAt = frame;
        }
        const auto start = std::chrono::steady_clock::now();
        rig.engine->render(buffer.data(), 768);
        if (stopAt < 0) busy += std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        rig.frames(1);
        for (int i = 0; i < 768; ++i) {
            const float l = buffer[2 * i], r = buffer[2 * i + 1];
            h.numbers = h.numbers && std::isfinite(l) && std::isfinite(r);
            h.peak = std::max(h.peak, std::max(std::fabs(l), std::fabs(r)));
            sumL += static_cast<double>(l) * l, sumR += static_cast<double>(r) * r;
            if (++inWindow == window) {
                const double rms = std::sqrt(std::max(sumL, sumR) / window);
                h.loudestDb = std::max(h.loudestDb, 20.0 * std::log10(rms + 1e-12));
                if (rms > 1e-4) lastLoud = frame + i + 1;
                sumL = sumR = 0.0, inWindow = 0;
            }
        }
        frame += 768;
        if (stopAt < 0)
            for (int m = 0; m < kModsPerTrack; ++m) {
                const float shown = rig.engine->modShown(track, m);
                if (std::isfinite(shown)) least[m] = std::min(least[m], shown), most[m] = std::max(most[m], shown);
            }
        if (stopAt >= 0 && frame - lastLoud > 12L * 48000) {
            h.ended = true;
            break;
        }
    }
    for (int m = 0; m < kModsPerTrack; ++m) h.modSwing[m] = most[m] > least[m] ? most[m] - least[m] : 0.f;
    h.tail = (lastLoud > stopAt ? lastLoud - stopAt : 0) / 48000.0;
    h.cost = busy / (playFrames / 48000.0);
    const Jx3p* synth = dynamic_cast<const Jx3p*>(rig.engine->synthForTests(track));
    CHECK(synth != nullptr);
    out.clipped = synth ? synth->samplesClipped() : 0;
    return out;
}

// The window: the booklet's 32 played the same way, each phrase (measured 2026-11-16: jx3p-plan.md,
// "The second set of presets"), with room either side. Peak and tail as PHYSIC's.
constexpr double kJaxepQuietestDb = -28.0, kJaxepLoudestDb = -12.0;

void testJaxepPresetsAsHeard(bool measure) {
    const TrackKind kind = TrackKind::Jx3p;
    const SynthSpec& spec = *specFor(kind);
    if (measure) {
        // The engine's own 32 under every phrase: the window's ground.
        std::printf("  the booklet's 32, the loudest tenth (dB) under each phrase:\n  %-3s %-18s", "", "name");
        for (int p = 0; p < static_cast<int>(JaxepPhrase::Count); ++p) std::printf(" %7s", kJaxepPhraseNames[p]);
        std::printf("   peak  clipped\n");
        for (int i = 0; i < enginePresets(kind); ++i) {
            std::printf("  %-3d %-18s", i + 1, spec.presetName(i));
            float peak = 0.f;
            std::uint64_t clipped = 0;
            for (int p = 0; p < static_cast<int>(JaxepPhrase::Count); ++p) {
                const JaxepHeard j = hearJaxepPreset(i, static_cast<JaxepPhrase>(p));
                std::printf(" %7.1f", j.heard.loudestDb);
                peak = std::max(peak, j.heard.peak), clipped += j.clipped;
            }
            std::printf("  %5.3f  %llu\n", peak, static_cast<unsigned long long>(clipped));
        }
        std::printf("\n  %-3s %-14s %-20s %-5s %8s %6s %6s %7s %5s  %s\n", "", "folder", "name", "heard", "loudest", "peak", "tail", "cost", "clip/full", "MODs swing");
    }
    for (int i = enginePresets(kind); i < builtInPresets(kind); ++i) {
        if (!inPart(i)) continue;
        const JaxepPhrase phrase = jaxepPhraseFor(spec.presetCategory(i));
        const JaxepHeard j = hearJaxepPreset(i, phrase);
        const Heard& h = j.heard;
        const TrackSound* sound = presetSound(kind, i);
        bool modsMove = true;
        char swing[64] = "";
        for (int m = 0; m < kModsPerTrack; ++m) {
            if (!sound || sound->mods[m].kind == kModOff) continue;
            modsMove = modsMove && h.modSwing[m] > 0.005f;
            char one[24];
            std::snprintf(one, sizeof one, " %d:%.2f", m + 1, h.modSwing[m]);
            std::strcat(swing, one);
        }
        // VELOCITY is ON for a track: a keyboard's full velocity is 3 dB over a note placed. The VCA's
        // clip is held at 0 there too (every preset's LEVEL was set at the placed level).
        const std::uint64_t clippedFull = hearJaxepPreset(i, phrase, 1.f).clipped;
        const char* phraseName = kJaxepPhraseNames[static_cast<int>(phrase)];
        if (measure)
            std::printf("  %-3d %-14s %-20s %-5s %6.1f dB %6.3f %5.1fs %6.2f%% %3llu/%llu %s\n", i + 1, spec.presetCategory(i), spec.presetName(i), phraseName, h.loudestDb, h.peak, h.tail, h.cost * 100.0, static_cast<unsigned long long>(j.clipped), static_cast<unsigned long long>(clippedFull), swing);
        const bool fine = h.numbers && h.loudestDb >= kJaxepQuietestDb && h.loudestDb <= kJaxepLoudestDb && h.peak < kPeakMost && h.ended && h.tail <= kTailMost && modsMove && j.clipped == 0 && clippedFull == 0;
        if (!fine) std::printf("  JAX-EP %d %s / %s (%s): loudest %.1f dB, peak %.3f, tail %.1f s%s%s, clipped %llu (%llu at full velocity), MODs%s\n", i + 1, spec.presetCategory(i), spec.presetName(i), phraseName, h.loudestDb, h.peak, h.tail, h.ended ? "" : " (not ended)", h.numbers ? "" : ", NOT A NUMBER", static_cast<unsigned long long>(j.clipped), static_cast<unsigned long long>(clippedFull), swing);
        CHECK(h.numbers);
        CHECK(h.loudestDb >= kJaxepQuietestDb && h.loudestDb <= kJaxepLoudestDb);
        CHECK(h.peak < kPeakMost);
        CHECK(h.ended && h.tail <= kTailMost);
        CHECK(modsMove);
        CHECK(j.clipped == 0 && clippedFull == 0);
    }
}

// ---- FM-6's added presets, heard through their whole sound ------------------------------------------
// (docs/plans/fm6-plan.md, section 11.) The same way as PHYSIC's, with a phrase of its own, and one more
// thing held: each MOD is HEARD, not only moving (the phrase played again with that MOD off must differ).

struct Fm6Heard {
    double loudestDb = -200.0; // the loudest tenth of a second, RMS of the louder side, dB of full scale
    float peak = 0.f;          // the largest sample, anywhere, the tail too
    double tail = 0.0;         // seconds from Stop to the last tenth over -80 dB
    bool ended = false;        // silent for 12 s before the cap
    bool numbers = true;       // every sample a number
    float modSwing[kModsPerTrack] = {}; // how far what each MOD adds moved while playing (0: did not move)
    double modHeardDb[kModsPerTrack] = {-200.0, -200.0}; // the phrase with that MOD off, against with it: the
                                                         // difference's RMS over the sound's, in dB
    double cost = 0.0;         // the engine's time over the sound's while it played: a share of a core (this machine)
};

// A bass is played low and as one line; anything else plays keys. (MORPH's are heard the same way.)
// (PHAZED's are heard the same way too: its engine folder "Bass" and the added DEEP BASS.)
bool fm6IsBass(int preset, TrackKind kind = TrackKind::Fm6) {
    const char* folder = specFor(kind)->presetCategory(preset);
    if (kind == TrackKind::Phazed) return std::strcmp(folder, "Bass") == 0 || std::strcmp(folder, "DEEP BASS") == 0;
    return std::strcmp(folder, "BASS") == 0;
}

// The phrase, a bar at 120 BPM played round twice (4 s), then Stop and the tail. Keys: a low note held
// the whole bar under four notes up, a four-key chord held six steps (loose notes: one moment), a high
// note. A bass: a line around C1 and C2 with one long note. All at the level a note is placed at.
// `without` is a MOD put OFF after the pick (-1: none); `out`, when given, keeps the 4 s played.
Fm6Heard hearFm6Preset(int preset, int without = -1, std::vector<float>* out = nullptr, TrackKind kind = TrackKind::Fm6) {
    Fm6Heard h;
    Rig rig;
    Session& session = rig.session();
    CHECK(session.addTrack(kind));
    const int track = rig.project().trackCount() - 1;
    session.chooseSynthPreset(track, preset);
    rig.settle();
    if (without >= 0) {
        CHECK(session.setMod(track, without, ModSettings()));
        rig.settle();
    }
    NotePattern& bar = rig.project().tracks[track].notes[0][0];
    const int keys[][3] = {{0, 48, 16}, {0, 60, 2}, {2, 67, 2}, {4, 64, 2}, {6, 72, 2}, {8, 55, 6}, {8, 60, 6}, {8, 64, 6}, {8, 71, 6}, {14, 79, 2}};
    const int bass[][3] = {{0, 36, 2}, {2, 43, 1}, {3, 36, 1}, {4, 40, 2}, {6, 48, 2}, {8, 31, 6}, {14, 43, 2}};
    int slot = 0;
    if (fm6IsBass(preset, kind))
        for (const auto& n : bass) bar.notes[slot++] = NoteEvent{n[0], n[1], static_cast<float>(n[2]), 0.f, kPlacedLevel};
    else
        for (const auto& n : keys) bar.notes[slot++] = NoteEvent{n[0], n[1], static_cast<float>(n[2]), 0.f, kPlacedLevel};
    session.sendNotePattern(track, 0);
    rig.settle();
    rig.render(48000 * 3); // anything the pick sounded, gone by (FM bells ring)
    const int window = 4800;
    std::vector<float> block(2 * 768);
    double sumL = 0.0, sumR = 0.0;
    int inWindow = 0;
    long frame = 0, lastLoud = 0, stopAt = -1;
    float least[kModsPerTrack], most[kModsPerTrack];
    for (int m = 0; m < kModsPerTrack; ++m) least[m] = 1e9f, most[m] = -1e9f;
    double busy = 0.0;
    const long playFrames = 4 * 48000, cap = playFrames + 120L * 48000;
    session.togglePlay(false);
    rig.frames(1);
    while (frame < cap) {
        if (frame >= playFrames && stopAt < 0) {
            session.togglePlay(false);
            stopAt = frame;
            if (out) break; // a take of the phrase only
        }
        const auto start = std::chrono::steady_clock::now();
        rig.engine->render(block.data(), 768);
        if (stopAt < 0) busy += std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        rig.frames(1);
        if (out) out->insert(out->end(), block.begin(), block.end());
        for (int i = 0; i < 768; ++i) {
            const float l = block[2 * i], r = block[2 * i + 1];
            h.numbers = h.numbers && std::isfinite(l) && std::isfinite(r);
            h.peak = std::max(h.peak, std::max(std::fabs(l), std::fabs(r)));
            sumL += static_cast<double>(l) * l, sumR += static_cast<double>(r) * r;
            if (++inWindow == window) {
                const double rms = std::sqrt(std::max(sumL, sumR) / window);
                h.loudestDb = std::max(h.loudestDb, 20.0 * std::log10(rms + 1e-12));
                if (rms > 1e-4) lastLoud = frame + i + 1;
                sumL = sumR = 0.0, inWindow = 0;
            }
        }
        frame += 768;
        if (stopAt < 0)
            for (int m = 0; m < kModsPerTrack; ++m) {
                const float shown = rig.engine->modShown(track, m);
                if (std::isfinite(shown)) least[m] = std::min(least[m], shown), most[m] = std::max(most[m], shown);
            }
        if (stopAt >= 0 && frame - lastLoud > 12L * 48000) {
            h.ended = true;
            break;
        }
    }
    for (int m = 0; m < kModsPerTrack; ++m) h.modSwing[m] = most[m] > least[m] ? most[m] - least[m] : 0.f;
    h.tail = (lastLoud > stopAt ? lastLoud - stopAt : 0) / 48000.0;
    h.cost = busy / (playFrames / 48000.0);
    return h;
}

// Every MOD of a preset, heard: the phrase with it off against the phrase with both on, sample for sample
// (the engine is fresh both times, so with nothing changed the two are the same to the bit).
void hearFm6Mods(int preset, Fm6Heard& h, TrackKind kind = TrackKind::Fm6) {
    const TrackSound* sound = presetSound(kind, preset);
    if (!sound) return;
    std::vector<float> all;
    hearFm6Preset(preset, -1, &all, kind);
    double signal = 0.0;
    for (float v : all) signal += static_cast<double>(v) * v;
    for (int m = 0; m < kModsPerTrack; ++m) {
        if (sound->mods[m].kind == kModOff) continue;
        std::vector<float> without;
        hearFm6Preset(preset, m, &without, kind);
        double apart = 0.0;
        for (std::size_t i = 0; i < all.size() && i < without.size(); ++i) apart += (static_cast<double>(all[i]) - without[i]) * (static_cast<double>(all[i]) - without[i]);
        h.modHeardDb[m] = 10.0 * std::log10((apart + 1e-30) / (signal + 1e-30));
    }
}

// The limits every added FM-6 preset is held to. The window is the engine's own 160 played the same
// way (measured 2026-11-16, fm6-plan.md section 11), with room either side. Nothing is pinned by
// checksum: the owner tunes them by ear.
constexpr double kFm6QuietestDb = -26.0, kFm6LoudestDb = -10.0;
constexpr float kFm6PeakMost = 0.9f;
constexpr double kFm6TailMost = 60.0;
constexpr double kFm6ModHeardDb = -40.0; // a MOD turned off changes the phrase by at least 1% of its RMS

void testFm6PresetsAsHeard(bool measure) {
    const TrackKind kind = TrackKind::Fm6;
    const SynthSpec& spec = *specFor(kind);
    const int first = measure ? 0 : enginePresets(kind);
    if (measure) std::printf("  %-3s %-14s %-20s %8s %6s %6s %7s  %s\n", "", "folder", "name", "loudest", "peak", "tail", "cost", "MODs swing / heard");
    for (int i = first; i < (measure ? builtInPresets(kind) : addedEnd(kind)); ++i) {
        if (!inPart(i)) continue;
        Fm6Heard h = hearFm6Preset(i);
        hearFm6Mods(i, h);
        const TrackSound* sound = presetSound(kind, i);
        bool modsMove = true;
        char swing[96] = "";
        for (int m = 0; m < kModsPerTrack; ++m) {
            if (!sound || sound->mods[m].kind == kModOff) continue;
            modsMove = modsMove && h.modSwing[m] > 0.005f && h.modHeardDb[m] >= kFm6ModHeardDb;
            char one[40];
            std::snprintf(one, sizeof one, " %d:%.2f/%.0fdB", m + 1, h.modSwing[m], h.modHeardDb[m]);
            std::strcat(swing, one);
        }
        if (measure)
            std::printf("  %-3d %-14s %-20s %6.1f dB %6.3f %5.1fs %6.2f%% %s\n", i + 1, spec.presetCategory(i), spec.presetName(i), h.loudestDb, h.peak, h.tail, h.cost * 100.0, swing);
        if (i < enginePresets(kind) || i >= addedEnd(kind)) continue; // (the engine's own: the factory's, not held to these)
        const bool fine = h.numbers && h.loudestDb >= kFm6QuietestDb && h.loudestDb <= kFm6LoudestDb && h.peak < kFm6PeakMost && h.ended && h.tail <= kFm6TailMost && modsMove;
        if (!fine) std::printf("  FM-6 %d %s / %s: loudest %.1f dB, peak %.3f, tail %.1f s%s%s, MODs%s\n", i + 1, spec.presetCategory(i), spec.presetName(i), h.loudestDb, h.peak, h.tail, h.ended ? "" : " (not ended)", h.numbers ? "" : ", NOT A NUMBER", swing);
        CHECK(h.numbers);
        CHECK(h.loudestDb >= kFm6QuietestDb && h.loudestDb <= kFm6LoudestDb);
        CHECK(h.peak < kFm6PeakMost);
        CHECK(h.ended && h.tail <= kFm6TailMost);
        CHECK(modsMove);
    }
}

// ---- MORPH's presets, heard through their whole sound -------------------------------------------
// (docs/plans/wavetable-plan.md, batch 3.) Played as FM-6's are (a bar of keys, or the bass line for
// BASS, round twice, Stop, the tail), every one of the 32, the engine's own eight too: the loudest tenth
// inside the window, the master's peak under 0.9, a tail that ends, every MOD moving and heard, and the
// loudest and the quietest within kMorphSpreadDb of each other. Nothing is pinned by checksum: the owner
// tunes them by ear.
constexpr double kMorphQuietestDb = -26.0, kMorphLoudestDb = -10.0;
constexpr float kMorphPeakMost = 0.9f;
constexpr double kMorphTailMost = 30.0;
constexpr double kMorphModHeardDb = -40.0; // a MOD turned off changes the phrase by at least 1% of its RMS
constexpr double kMorphSpreadDb = 8.0;
void testMorphPresetsAsHeard(bool measure) {
    const TrackKind kind = TrackKind::Morph;
    const SynthSpec& spec = *specFor(kind);
    if (measure) std::printf("  %-3s %-8s %-16s %8s %6s %6s %7s  %s\n", "", "folder", "name", "loudest", "peak", "tail", "cost", "MODs swing / heard");
    double lo = 1e9, hi = -1e9;
    for (int i = 0; i < builtInPresets(kind); ++i) {
        if (!inPart(i)) continue;
        Fm6Heard h = hearFm6Preset(i, -1, nullptr, kind);
        hearFm6Mods(i, h, kind);
        const TrackSound* sound = presetSound(kind, i);
        bool modsMove = true;
        char swing[96] = "";
        for (int m = 0; m < kModsPerTrack; ++m) {
            if (!sound || sound->mods[m].kind == kModOff) continue;
            modsMove = modsMove && h.modSwing[m] > 0.005f && h.modHeardDb[m] >= kMorphModHeardDb;
            char one[40];
            std::snprintf(one, sizeof one, " %d:%.2f/%.0fdB", m + 1, h.modSwing[m], h.modHeardDb[m]);
            std::strcat(swing, one);
        }
        if (measure)
            std::printf("  %-3d %-8s %-16s %6.1f dB %6.3f %5.1fs %6.2f%% %s\n", i + 1, spec.presetCategory(i), spec.presetName(i), h.loudestDb, h.peak, h.tail, h.cost * 100.0, swing);
        lo = std::min(lo, h.loudestDb), hi = std::max(hi, h.loudestDb);
        const bool fine = h.numbers && h.loudestDb >= kMorphQuietestDb && h.loudestDb <= kMorphLoudestDb && h.peak < kMorphPeakMost && h.ended && h.tail <= kMorphTailMost && modsMove;
        if (!fine) std::printf("  MORPH %d %s / %s: loudest %.1f dB, peak %.3f, tail %.1f s%s%s, MODs%s\n", i + 1, spec.presetCategory(i), spec.presetName(i), h.loudestDb, h.peak, h.tail, h.ended ? "" : " (not ended)", h.numbers ? "" : ", NOT A NUMBER", swing);
        CHECK(h.numbers);
        CHECK(h.loudestDb >= kMorphQuietestDb && h.loudestDb <= kMorphLoudestDb);
        CHECK(h.peak < kMorphPeakMost);
        CHECK(h.ended && h.tail <= kMorphTailMost);
        CHECK(modsMove);
    }
    if (measure) std::printf("  loudest %.1f dB, quietest %.1f dB\n", hi, lo);
    CHECK(hi - lo <= kMorphSpreadDb);
    CHECK(builtInPresets(kind) == 88 && Morph::presetCount() == 8);
}

// ---- PHAZED's added presets, heard through their whole sound ----------------------------------------
// (presets-plan.md, "More presets".) Played as FM-6's are (a bar of keys, or the bass line for a bass
// folder, round twice, Stop, the tail): the loudest tenth inside the window, the master's peak under
// 0.9, a tail that ends, every MOD moving and heard. The window is the engine's own 65 played the same
// way, with room either side (`--measure-phazed` prints them). Nothing is pinned by checksum.
constexpr double kPhazedQuietestDb = -26.0, kPhazedLoudestDb = -10.0;
constexpr float kPhazedPeakMost = 0.9f;
constexpr double kPhazedTailMost = 60.0;
constexpr double kPhazedModHeardDb = -40.0; // a MOD turned off changes the phrase by at least 1% of its RMS
void testPhazedPresetsAsHeard(bool measure) {
    const TrackKind kind = TrackKind::Phazed;
    const SynthSpec& spec = *specFor(kind);
    const int first = measure ? 0 : enginePresets(kind);
    if (measure) std::printf("  %-3s %-14s %-20s %8s %6s %6s %7s  %s\n", "", "folder", "name", "loudest", "peak", "tail", "cost", "MODs swing / heard");
    for (int i = first; i < (measure ? builtInPresets(kind) : addedEnd(kind)); ++i) {
        if (!inPart(i)) continue;
        Fm6Heard h = hearFm6Preset(i, -1, nullptr, kind);
        hearFm6Mods(i, h, kind);
        const TrackSound* sound = presetSound(kind, i);
        bool modsMove = true;
        char swing[96] = "";
        for (int m = 0; m < kModsPerTrack; ++m) {
            if (!sound || sound->mods[m].kind == kModOff) continue;
            modsMove = modsMove && h.modSwing[m] > 0.005f && h.modHeardDb[m] >= kPhazedModHeardDb;
            char one[40];
            std::snprintf(one, sizeof one, " %d:%.2f/%.0fdB", m + 1, h.modSwing[m], h.modHeardDb[m]);
            std::strcat(swing, one);
        }
        if (measure)
            std::printf("  %-3d %-14s %-20s %6.1f dB %6.3f %5.1fs %6.2f%% %s\n", i + 1, spec.presetCategory(i), spec.presetName(i), h.loudestDb, h.peak, h.tail, h.cost * 100.0, swing);
        if (i < enginePresets(kind)) continue;
        const bool fine = h.numbers && h.loudestDb >= kPhazedQuietestDb && h.loudestDb <= kPhazedLoudestDb && h.peak < kPhazedPeakMost && h.ended && h.tail <= kPhazedTailMost && modsMove;
        if (!fine) std::printf("  PHAZED %d %s / %s: loudest %.1f dB, peak %.3f, tail %.1f s%s%s, MODs%s\n", i + 1, spec.presetCategory(i), spec.presetName(i), h.loudestDb, h.peak, h.tail, h.ended ? "" : " (not ended)", h.numbers ? "" : ", NOT A NUMBER", swing);
        CHECK(h.numbers);
        CHECK(h.loudestDb >= kPhazedQuietestDb && h.loudestDb <= kPhazedLoudestDb);
        CHECK(h.peak < kPhazedPeakMost);
        CHECK(h.ended && h.tail <= kPhazedTailMost);
        CHECK(modsMove);
    }
}

// ---- ACID's added presets, heard through their whole sound ------------------------------------------
// (docs/plans/acid-plan.md, batch 4.) As FM-6's: through the synth, its slots, its sends into a new
// song's buses and its MODs, each MOD heard; and as JAX-EP's, the synth's own clip counted
// (Acid::samplesClipped) and held at 0: the phrase has notes at the level a note is placed at and
// accents (100%), so both are heard.

struct AcidHeard {
    double loudestDb = -200.0; // the loudest tenth of a second, RMS of the louder side, dB of full scale
    float peak = 0.f;          // the largest sample at the master, anywhere, the tail too
    double tail = 0.0;         // seconds from Stop to the last tenth over -80 dB
    bool ended = false;        // silent for 12 s before the cap
    bool numbers = true;       // every sample a number
    float modSwing[kModsPerTrack] = {}; // how far what each MOD adds moved while playing
    double modHeardDb[kModsPerTrack] = {-200.0, -200.0}; // the phrase with that MOD off against with it, dB
    long clipped = 0;          // samples the synth's own clip bent
    long ties = 0, strikes = 0; // what the line did: its slides tie
    double cost = 0.0;         // the engine's time over the sound's while it played: a share of a core
};

// THE PHRASE: a 16-step acid line at 120 BPM, played round twice (4 s), then Stop and the tail. Notes
// placed (90%) and accents (100%), four slides of half a step (end to end: each ties), a GLIDE to the
// same key (a tie, one long note), two short notes (a gap under a step: the GLIDE after one still ties).
// {step, key, length in quarter steps, accent, glide}
const int kAcidLine[][5] = {{0, 36, 4, 1, 0}, {1, 36, 4, 0, 0}, {2, 48, 4, 0, 1}, {3, 36, 2, 1, 0}, {4, 39, 4, 0, 1},
                            {5, 36, 4, 0, 0}, {6, 51, 4, 1, 0}, {7, 43, 4, 0, 1}, {8, 43, 4, 0, 1}, {9, 48, 2, 1, 0},
                            {10, 46, 4, 0, 1}, {11, 36, 4, 0, 0}, {12, 34, 4, 1, 0}, {13, 41, 4, 0, 1}, {14, 36, 4, 0, 0},
                            {15, 48, 4, 1, 0}};

AcidHeard hearAcidPreset(int preset, int without = -1, std::vector<float>* out = nullptr) {
    AcidHeard h;
    Rig rig;
    Session& session = rig.session();
    CHECK(session.addTrack(TrackKind::Acid));
    const int track = rig.project().trackCount() - 1;
    session.chooseSynthPreset(track, preset);
    rig.settle();
    if (without >= 0) {
        CHECK(session.setMod(track, without, ModSettings()));
        rig.settle();
    }
    NotePattern& bar = rig.project().tracks[track].notes[0][0];
    int slot = 0;
    for (const auto& n : kAcidLine) {
        NoteEvent& e = bar.notes[slot++];
        e = NoteEvent{n[0], n[1], n[2] / 4.f, 0.f, n[3] ? 1.f : kPlacedLevel};
        e.glide = static_cast<std::uint8_t>(n[4] ? kGlideHalf : kGlideOff);
    }
    session.sendNotePattern(track, 0);
    rig.settle();
    rig.render(48000 * 2); // anything the pick sounded, gone by
    const Acid* synth = dynamic_cast<const Acid*>(rig.engine->synthForTests(track));
    CHECK(synth != nullptr);
    const long clippedBefore = synth ? synth->samplesClipped() : 0, tiesBefore = synth ? synth->ties() : 0, strikesBefore = synth ? synth->strikes() : 0;
    const int window = 4800;
    std::vector<float> block(2 * 768);
    double sumL = 0.0, sumR = 0.0;
    int inWindow = 0;
    long frame = 0, lastLoud = 0, stopAt = -1;
    float least[kModsPerTrack], most[kModsPerTrack];
    for (int m = 0; m < kModsPerTrack; ++m) least[m] = 1e9f, most[m] = -1e9f;
    double busy = 0.0;
    const long playFrames = 4 * 48000, cap = playFrames + 120L * 48000;
    session.togglePlay(false);
    rig.frames(1);
    while (frame < cap) {
        if (frame >= playFrames && stopAt < 0) {
            session.togglePlay(false);
            stopAt = frame;
            if (out) break; // a take of the phrase only
        }
        const auto start = std::chrono::steady_clock::now();
        rig.engine->render(block.data(), 768);
        if (stopAt < 0) busy += std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        rig.frames(1);
        if (out) out->insert(out->end(), block.begin(), block.end());
        for (int i = 0; i < 768; ++i) {
            const float l = block[2 * i], r = block[2 * i + 1];
            h.numbers = h.numbers && std::isfinite(l) && std::isfinite(r);
            h.peak = std::max(h.peak, std::max(std::fabs(l), std::fabs(r)));
            sumL += static_cast<double>(l) * l, sumR += static_cast<double>(r) * r;
            if (++inWindow == window) {
                const double rms = std::sqrt(std::max(sumL, sumR) / window);
                h.loudestDb = std::max(h.loudestDb, 20.0 * std::log10(rms + 1e-12));
                if (rms > 1e-4) lastLoud = frame + i + 1;
                sumL = sumR = 0.0, inWindow = 0;
            }
        }
        frame += 768;
        if (stopAt < 0)
            for (int m = 0; m < kModsPerTrack; ++m) {
                const float shown = rig.engine->modShown(track, m);
                if (std::isfinite(shown)) least[m] = std::min(least[m], shown), most[m] = std::max(most[m], shown);
            }
        if (stopAt >= 0 && frame - lastLoud > 12L * 48000) {
            h.ended = true;
            break;
        }
    }
    for (int m = 0; m < kModsPerTrack; ++m) h.modSwing[m] = most[m] > least[m] ? most[m] - least[m] : 0.f;
    h.tail = (lastLoud > stopAt ? lastLoud - stopAt : 0) / 48000.0;
    h.cost = busy / (playFrames / 48000.0);
    if (synth) h.clipped = synth->samplesClipped() - clippedBefore, h.ties = synth->ties() - tiesBefore, h.strikes = synth->strikes() - strikesBefore;
    return h;
}

// Every MOD of a preset, heard (as FM-6's): the phrase with it off against the phrase with both on.
void hearAcidMods(int preset, AcidHeard& h) {
    const TrackSound* sound = presetSound(TrackKind::Acid, preset);
    if (!sound) return;
    std::vector<float> all;
    hearAcidPreset(preset, -1, &all);
    double signal = 0.0;
    for (float v : all) signal += static_cast<double>(v) * v;
    for (int m = 0; m < kModsPerTrack; ++m) {
        if (sound->mods[m].kind == kModOff) continue;
        std::vector<float> without;
        hearAcidPreset(preset, m, &without);
        double apart = 0.0;
        for (std::size_t i = 0; i < all.size() && i < without.size(); ++i) apart += (static_cast<double>(all[i]) - without[i]) * (static_cast<double>(all[i]) - without[i]);
        h.modHeardDb[m] = 10.0 * std::log10((apart + 1e-30) / (signal + 1e-30));
    }
}

// The limits every ACID preset is held to, the engine's own eight too. The window is grounded on Classic
// Saw and Classic Square played the same way, with room either side as the other synths have (measured
// 2026-11-16: acid-plan.md, batch 4). Nothing is pinned by checksum: the owner tunes them by ear.
constexpr double kAcidQuietestDb = -26.0, kAcidLoudestDb = -10.0;
constexpr float kAcidPeakMost = 0.9f;
constexpr double kAcidTailMost = 60.0;
constexpr double kAcidModHeardDb = -40.0; // a MOD turned off changes the phrase by at least 1% of its RMS
void testAcidPresetsAsHeard(bool measure) {
    const TrackKind kind = TrackKind::Acid;
    const SynthSpec& spec = *specFor(kind);
    const int first = 0; // (every one: the engine's own eight are batch 4's too, CLASSIC)
    if (measure) std::printf("  %-3s %-10s %-18s %8s %6s %6s %7s %5s %s  %s\n", "", "folder", "name", "loudest", "peak", "tail", "cost", "clip", "ties", "MODs swing / heard");
    for (int i = first; i < builtInPresets(kind); ++i) {
        if (!inPart(i)) continue;
        AcidHeard h = hearAcidPreset(i);
        hearAcidMods(i, h);
        const TrackSound* sound = presetSound(kind, i);
        bool modsMove = true;
        char swing[96] = "";
        for (int m = 0; m < kModsPerTrack; ++m) {
            if (!sound || sound->mods[m].kind == kModOff) continue;
            modsMove = modsMove && h.modSwing[m] > 0.005f && h.modHeardDb[m] >= kAcidModHeardDb;
            char one[40];
            std::snprintf(one, sizeof one, " %d:%.2f/%.0fdB", m + 1, h.modSwing[m], h.modHeardDb[m]);
            std::strcat(swing, one);
        }
        if (measure)
            std::printf("  %-3d %-10s %-18s %6.1f dB %6.3f %5.1fs %6.2f%% %5ld %ld/%ld %s\n", i + 1, spec.presetCategory(i), spec.presetName(i), h.loudestDb, h.peak, h.tail, h.cost * 100.0, h.clipped, h.ties, h.strikes, swing);
        CHECK(h.ties == 2 * 6 && h.strikes == 2 * 10); // (every preset: the line's six GLIDEs tie, as the rule says)
        const bool fine = h.numbers && h.loudestDb >= kAcidQuietestDb && h.loudestDb <= kAcidLoudestDb && h.peak < kAcidPeakMost && h.ended && h.tail <= kAcidTailMost && modsMove && h.clipped == 0;
        if (!fine) std::printf("  ACID %d %s / %s: loudest %.1f dB, peak %.3f, tail %.1f s%s%s, clipped %ld, MODs%s\n", i + 1, spec.presetCategory(i), spec.presetName(i), h.loudestDb, h.peak, h.tail, h.ended ? "" : " (not ended)", h.numbers ? "" : ", NOT A NUMBER", h.clipped, swing);
        CHECK(h.numbers);
        CHECK(h.loudestDb >= kAcidQuietestDb && h.loudestDb <= kAcidLoudestDb);
        CHECK(h.peak < kAcidPeakMost);
        CHECK(h.ended && h.tail <= kAcidTailMost);
        CHECK(modsMove);
        CHECK(h.clipped == 0);
    }
}


// ---- CLOUD (granular-plan.md, batch 3) ------------------------------------------------------------

struct CloudHeard {
    double loudestDb = -200.0; // the loudest tenth of a second, RMS of the louder side, dB of full scale
    float peak = 0.f;          // the largest sample at the master, the tail too
    double tail = 0.0;         // seconds from Stop to the last tenth over -80 dB
    bool ended = false;        // silent for 12 s before the cap
    bool numbers = true;
    float modSwing[kModsPerTrack] = {};
    double modHeardDb[kModsPerTrack] = {-200.0, -200.0};
    double cost = 0.0;         // the engine's time over the sound's while it played
};

// THE PHRASE: at 120 BPM, round twice (4 s), then Stop and the tail: a low key held through, a key
// over it, a fifth, an octave up, and one more, overlapping, so a cloud a key and the pool's sharing
// are heard. {step, key, length in steps}
const int kCloudPhrase[][3] = {{0, 48, 8}, {2, 60, 6}, {4, 67, 10}, {8, 72, 6}, {12, 55, 4}};

// The recording the test makes (as a track would hold one): two seconds of a sine rising from 200 Hz to
// 800 Hz, then half a second of noise, at 0.5. With "" the track plays the TONE.
const std::string& cloudRecordingFolder() {
    static std::string folder;
    if (folder.empty()) {
        folder = tempFolder("cloudrec");
        std::vector<float> v(48000 * 5 / 2);
        double phase = 0.0;
        std::uint32_t x = 7;
        for (std::size_t i = 0; i < v.size(); ++i) {
            if (i < 96000) {
                phase += 6.283185307179586 * (200.0 + 600.0 * static_cast<double>(i) / 96000.0) / 48000.0;
                v[i] = static_cast<float>(0.5 * std::sin(phase));
            } else {
                x = x * 1664525u + 1013904223u;
                v[i] = (static_cast<float>(x >> 8) / 8388608.f - 1.f) * 0.5f;
            }
        }
        CHECK(writeWav(folder + "/sweep.wav", v, 48000));
    }
    return folder;
}

CloudHeard hearCloudPreset(int preset, const std::string& recording, int without = -1, std::vector<float>* out = nullptr) {
    CloudHeard h;
    Rig rig;
    Session& session = rig.session();
    session.useSampleFolder(cloudRecordingFolder());
    CHECK(session.addTrack(TrackKind::Cloud));
    const int track = rig.project().trackCount() - 1;
    if (!recording.empty()) session.setTrackSample(track, recording);
    session.chooseSynthPreset(track, preset);
    rig.settle();
    if (without >= 0) {
        CHECK(session.setMod(track, without, ModSettings()));
        rig.settle();
    }
    NotePattern& bar = rig.project().tracks[track].notes[0][0];
    int slot = 0;
    for (const auto& n : kCloudPhrase) bar.notes[slot++] = NoteEvent{n[0], n[1], static_cast<float>(n[2]), 0.f, kPlacedLevel};
    session.sendNotePattern(track, 0);
    rig.settle();
    rig.render(48000 * 2);
    const int window = 4800;
    std::vector<float> block(2 * 768);
    double sumL = 0.0, sumR = 0.0;
    int inWindow = 0;
    long frame = 0, lastLoud = 0, stopAt = -1;
    float least[kModsPerTrack], most[kModsPerTrack];
    for (int m = 0; m < kModsPerTrack; ++m) least[m] = 1e9f, most[m] = -1e9f;
    double busy = 0.0;
    const long playFrames = 4 * 48000, cap = playFrames + 120L * 48000;
    session.togglePlay(false);
    rig.frames(1);
    while (frame < cap) {
        if (frame >= playFrames && stopAt < 0) {
            session.togglePlay(false);
            stopAt = frame;
            if (out) break;
        }
        const auto start = std::chrono::steady_clock::now();
        rig.engine->render(block.data(), 768);
        if (stopAt < 0) busy += std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        rig.frames(1);
        if (out) out->insert(out->end(), block.begin(), block.end());
        for (int i = 0; i < 768; ++i) {
            const float l = block[2 * i], r = block[2 * i + 1];
            h.numbers = h.numbers && std::isfinite(l) && std::isfinite(r);
            h.peak = std::max(h.peak, std::max(std::fabs(l), std::fabs(r)));
            sumL += static_cast<double>(l) * l, sumR += static_cast<double>(r) * r;
            if (++inWindow == window) {
                const double rms = std::sqrt(std::max(sumL, sumR) / window);
                h.loudestDb = std::max(h.loudestDb, 20.0 * std::log10(rms + 1e-12));
                if (rms > 1e-4) lastLoud = frame + i + 1;
                sumL = sumR = 0.0, inWindow = 0;
            }
        }
        frame += 768;
        if (stopAt < 0)
            for (int m = 0; m < kModsPerTrack; ++m) {
                const float shown = rig.engine->modShown(track, m);
                if (std::isfinite(shown)) least[m] = std::min(least[m], shown), most[m] = std::max(most[m], shown);
            }
        if (stopAt >= 0 && frame - lastLoud > 12L * 48000) {
            h.ended = true;
            break;
        }
    }
    for (int m = 0; m < kModsPerTrack; ++m) h.modSwing[m] = most[m] > least[m] ? most[m] - least[m] : 0.f;
    h.tail = (lastLoud > stopAt ? lastLoud - stopAt : 0) / 48000.0;
    h.cost = busy / (playFrames / 48000.0);
    return h;
}

// Every MOD of a preset, heard on the recording (the TONE is too even for a MOD on POSITION to show):
// the phrase with it off against the phrase with both on.
void hearCloudMods(int preset, CloudHeard& h) {
    const TrackSound* sound = presetSound(TrackKind::Cloud, preset);
    if (!sound) return;
    std::vector<float> all;
    hearCloudPreset(preset, "sweep", -1, &all);
    double signal = 0.0;
    for (float v : all) signal += static_cast<double>(v) * v;
    for (int m = 0; m < kModsPerTrack; ++m) {
        if (sound->mods[m].kind == kModOff) continue;
        std::vector<float> without;
        hearCloudPreset(preset, "sweep", m, &without);
        double apart = 0.0;
        for (std::size_t i = 0; i < all.size() && i < without.size(); ++i) apart += (static_cast<double>(all[i]) - without[i]) * (static_cast<double>(all[i]) - without[i]);
        h.modHeardDb[m] = 10.0 * std::log10((apart + 1e-30) / (signal + 1e-30));
    }
}

// The limits every CLOUD preset is held to, the engine's own six too, through the TONE and through
// the recording. Nothing is pinned by checksum: the owner tunes them by ear. (Measured 2026-11-17:
// granular-plan.md, batch 3.)
constexpr double kCloudQuietestDb = -30.0, kCloudLoudestDb = -8.0;
constexpr float kCloudPeakMost = 0.9f;
constexpr double kCloudTailMost = 30.0;
constexpr double kCloudModHeardDb = -40.0;
constexpr double kCloudSpreadDb = 14.0; // the loudest and the quietest presets on one source, apart at most

void testCloudPresetsAsHeard(bool measure) {
    const TrackKind kind = TrackKind::Cloud;
    const SynthSpec& spec = *specFor(kind);
    if (measure) std::printf("  %-3s %-6s %-16s %18s %16s %7s %6s  %s\n", "", "folder", "name", "TONE loud / peak", "rec loud / peak", "tail", "cost", "MODs swing / heard");
    double lo[2] = {1e9, 1e9}, hi[2] = {-1e9, -1e9};
    for (int i = 0; i < builtInPresets(kind); ++i) {
        if (!inPart(i)) continue;
        const CloudHeard tone = hearCloudPreset(i, "");
        CloudHeard rec = hearCloudPreset(i, "sweep");
        hearCloudMods(i, rec);
        const TrackSound* sound = presetSound(kind, i);
        bool modsMove = true;
        char swing[96] = "";
        for (int m = 0; m < kModsPerTrack; ++m) {
            if (!sound || sound->mods[m].kind == kModOff) continue;
            modsMove = modsMove && rec.modSwing[m] > 0.005f && rec.modHeardDb[m] >= kCloudModHeardDb;
            char one[40];
            std::snprintf(one, sizeof one, " %d:%.2f/%.0fdB", m + 1, rec.modSwing[m], rec.modHeardDb[m]);
            std::strcat(swing, one);
        }
        if (measure)
            std::printf("  %-3d %-6s %-16s %8.1f dB %6.3f %7.1f dB %6.3f %5.1fs %5.2f%% %s\n", i + 1, spec.presetCategory(i), spec.presetName(i), tone.loudestDb, tone.peak, rec.loudestDb,
                        rec.peak, std::max(tone.tail, rec.tail), std::max(tone.cost, rec.cost) * 100.0, swing);
        const CloudHeard* both[2] = {&tone, &rec};
        for (const CloudHeard* h : both) {
            const bool fine = h->numbers && h->loudestDb >= kCloudQuietestDb && h->loudestDb <= kCloudLoudestDb && h->peak < kCloudPeakMost && h->ended && h->tail <= kCloudTailMost;
            if (!fine) std::printf("  CLOUD %d %s / %s on %s: loudest %.1f dB, peak %.3f, tail %.1f s%s%s\n", i + 1, spec.presetCategory(i), spec.presetName(i), h == &tone ? "the TONE" : "the recording", h->loudestDb, h->peak, h->tail, h->ended ? "" : " (not ended)", h->numbers ? "" : ", NOT A NUMBER");
            CHECK(fine);
            const int which = h == &tone ? 0 : 1;
            lo[which] = std::min(lo[which], h->loudestDb), hi[which] = std::max(hi[which], h->loudestDb);
        }
        if (!modsMove) std::printf("  CLOUD %d %s / %s: MODs%s\n", i + 1, spec.presetCategory(i), spec.presetName(i), swing);
        CHECK(modsMove);
    }
    for (int which = 0; which < 2; ++which) {
        if (measure) std::printf("  on %s: %.1f to %.1f dB\n", which ? "the recording" : "the TONE", lo[which], hi[which]);
        CHECK(hi[which] - lo[which] <= kCloudSpreadDb);
    }
    CHECK(builtInPresets(kind) == 80 && Cloud::presetCount() == 6);
    // Eight folders of six, then four of eight (2026-12-02), each a run of its own (the folder step walks them).
    const char* const folders[12] = {"STILL", "DRIFT", "DUST", "CHOIR", "PADS", "DRONES", "PLUCKS", "RHYTHM", "TEXTURES", "GLITCH", "AIR", "KEYS"};
    for (int i = 0; i < 80; ++i) CHECK(std::strcmp(spec.presetCategory(i), folders[i < 48 ? i / 6 : 8 + (i - 48) / 8]) == 0);
}

// A player's own CLOUD preset keeps its recording: written with it, read back, and picked it puts it
// in if the card has it (by its name, else by its base name where only one has it); where none or two
// have it, the track keeps its own and RECORDING NOT FOUND is said.
void testACloudPresetBringsItsRecording() {
    Rig rig;
    Session& session = rig.session();
    const std::string folder = folderMade();
    session.useSampleFolder(folder + "/samples");
    session.usePresetFolder(folder + "/presets");
    mkdir((folder + "/samples").c_str(), 0755);
    mkdir((folder + "/samples/pads").c_str(), 0755);
    mkdir((folder + "/samples/old").c_str(), 0755);
    const std::vector<float> wave(4800, 0.25f);
    CHECK(writeWav(folder + "/samples/hum.wav", wave, 48000) && writeWav(folder + "/samples/pads/air.wav", wave, 48000));
    CHECK(session.addTrack(TrackKind::Cloud));
    const int track = rig.project().trackCount() - 1;
    TrackData& t = rig.project().tracks[track];
    session.setTrackSample(track, "hum");
    session.finishStretching();
    rig.settle();
    const std::string text = presetFileText(t);
    CHECK(text.find("\nwhole\nsound hum\n") != std::string::npos);
    UserPreset read;
    CHECK(readPresetFile(TrackKind::Cloud, text, read) && read.recording == "hum" && read.sound.whole);
    UserPreset bad;
    CHECK(readPresetFile(TrackKind::Cloud, "apotheca-preset 1\nsynth cloud\nsettings 1 2\nsound ../x\n", bad) && bad.recording.empty());
    // Saved and picked on a track holding another: it comes back.
    CHECK(session.savePreset(track, "MY HUM"));
    session.setTrackSample(track, "pads/air");
    session.finishStretching();
    const int mine = builtInPresets(TrackKind::Cloud);
    CHECK(std::string(cloudSpec().presetName(mine)) == "MY HUM");
    const unsigned saidBefore = session.saidCount();
    session.chooseSynthPreset(track, mine);
    CHECK(std::string(t.sample) == "hum" && session.saidCount() == saidBefore);
    // Gone from the card but its base name in one folder: that one.
    setUserPresets(TrackKind::Cloud, {UserPreset{"AIR ONCE", {25}, {}, "", TrackSound(), "air"}});
    session.chooseSynthPreset(track, builtInPresets(TrackKind::Cloud));
    CHECK(std::string(t.sample) == "pads/air" && session.saidCount() == saidBefore);
    // Its base name in two folders: no guess; nowhere: the same. The track keeps its own, and it is said.
    CHECK(writeWav(folder + "/samples/old/hum.wav", wave, 48000));
    setUserPresets(TrackKind::Cloud, {UserPreset{"TWO HUMS", {25}, {}, "", TrackSound(), "lost/hum"}, UserPreset{"NONE", {25}, {}, "", TrackSound(), "nowhere"}});
    session.chooseSynthPreset(track, builtInPresets(TrackKind::Cloud));
    CHECK(std::string(t.sample) == "pads/air" && session.saidCount() == saidBefore + 1 && std::string(session.saidText()) == "RECORDING NOT FOUND");
    session.chooseSynthPreset(track, builtInPresets(TrackKind::Cloud) + 1);
    CHECK(std::string(t.sample) == "pads/air" && session.saidCount() == saidBefore + 2);
    // A built-in names none: picking one leaves the track's recording.
    session.chooseSynthPreset(track, 7);
    CHECK(std::string(t.sample) == "pads/air");
    setUserPresets(TrackKind::Cloud, {});
}

// FM-6's `op N` line: one operator's 21 settings in order, refused for another synth or cut short.
void testFm6sOpLine() {
    const std::string text =
        "new MINE / Op\n"
        "op 2 1 2 3 4 5 6 7 8 9 10 11 1 2 3 1 4 50 1 3 9 6\n" // 2 (fine)
        "op 7 1 2 3\n"                                      // 3 no operator 7
        "op 1 1 2 3\n"                                      // 4 cut short
        "op 1 1 2 3 4 5 6 7 8 9 10 11 1 2 3 1 4 50 1 3 9 6 7\n"; // 5 one too many
    const PresetData data = readPresetData(TrackKind::Fm6, text);
    CHECK(data.problems.size() == 3u);
    CHECK(data.added.size() == 1u);
    if (data.added.size() == 1u) {
        const std::vector<int>& v = data.added[0].values;
        CHECK(v[fm6::opSetting(2, fm6::OpR1)] == 1 && v[fm6::opSetting(2, fm6::OpL4)] == 8 && v[fm6::opSetting(2, fm6::OpLevel)] == 50);
        CHECK(v[fm6::opSetting(2, fm6::OpCoarse)] == 3 && v[fm6::opSetting(2, fm6::OpFine)] == 9 && v[fm6::opSetting(2, fm6::OpDetune)] == 6);
    }
    CHECK(readPresetData(TrackKind::Jx3p, "new MINE / Op\nop 1 1 2 3 4 5 6 7 8 9 10 11 1 2 3 1 4 50 1 3 9 6\n").problems.size() == 1u);
}

} // namespace

int main(int argc, char** argv) {
    SDL_SetMainReady();
    bool print = false;
    for (int a = 1; a < argc; ++a) print = print || std::strcmp(argv[a], "--print") == 0;
    for (int a = 1; a + 1 < argc; ++a)
        if (std::strcmp(argv[a], "--part") == 0 && std::sscanf(argv[a + 1], "%d/%d", &gPart, &gParts) == 2 && gParts >= 1 && gPart >= 1 && gPart <= gParts) --gPart;
        else if (std::strcmp(argv[a], "--part") == 0) gPart = 0, gParts = 1;
    for (int a = 1; a < argc; ++a) {
        if (std::strcmp(argv[a], "--show") == 0) {
            show();
            return 0;
        }
        // --heard: PHYSIC's added presets played through their whole sound and held to their limits
        // (its own ctest entry, presets_heard). --measure: every PHYSIC built-in's figures, printed.
        if (std::strcmp(argv[a], "--heard") == 0 || std::strcmp(argv[a], "--measure") == 0) {
            testPhysicPresetsAsHeard(std::strcmp(argv[a], "--measure") == 0);
            std::printf(failures ? "%d check(s) failed\n" : "PHYSIC's presets as heard: passed\n", failures);
            return failures ? 1 : 0;
        }
        // --heard-fm6: FM-6's added presets the same way, each MOD heard too (ctest presets_heard_fm6).
        // --measure-fm6: every FM-6 built-in's figures, printed.
        if (std::strcmp(argv[a], "--heard-fm6") == 0 || std::strcmp(argv[a], "--measure-fm6") == 0) {
            testFm6PresetsAsHeard(std::strcmp(argv[a], "--measure-fm6") == 0);
            std::printf(failures ? "%d check(s) failed\n" : "FM-6's presets as heard: passed\n", failures);
            return failures ? 1 : 0;
        }
        // --heard-acid: ACID's added presets the same way, each MOD heard and the synth's clip counted (its
        // own ctest entry, presets_heard_acid). --measure-acid: every ACID built-in's figures, printed.
        if (std::strcmp(argv[a], "--heard-acid") == 0 || std::strcmp(argv[a], "--measure-acid") == 0) {
            testAcidPresetsAsHeard(std::strcmp(argv[a], "--measure-acid") == 0);
            std::printf(failures ? "%d check(s) failed\n" : "ACID's presets as heard: passed\n", failures);
            return failures ? 1 : 0;
        }
        // --heard-cloud: CLOUD's presets, through the TONE and a recording, each MOD heard (its own ctest
        // entry, presets_heard_cloud). --measure-cloud: every one's figures, printed.
        if (std::strcmp(argv[a], "--heard-cloud") == 0 || std::strcmp(argv[a], "--measure-cloud") == 0) {
            testCloudPresetsAsHeard(std::strcmp(argv[a], "--measure-cloud") == 0);
            std::printf(failures ? "%d check(s) failed\n" : "CLOUD's presets as heard: passed\n", failures);
            return failures ? 1 : 0;
        }
        // --heard-morph: MORPH's 64 the same way (its own ctest entry, presets_heard_morph).
        // --measure-morph: their figures, printed.
        if (std::strcmp(argv[a], "--heard-morph") == 0 || std::strcmp(argv[a], "--measure-morph") == 0) {
            testMorphPresetsAsHeard(std::strcmp(argv[a], "--measure-morph") == 0);
            std::printf(failures ? "%d check(s) failed\n" : "MORPH's presets as heard: passed\n", failures);
            return failures ? 1 : 0;
        }
        // --heard-phazed: PHAZED's added presets the same way (its own ctest entry, presets_heard_phazed).
        // --measure-phazed: every PHAZED built-in's figures, printed.
        if (std::strcmp(argv[a], "--heard-phazed") == 0 || std::strcmp(argv[a], "--measure-phazed") == 0) {
            testPhazedPresetsAsHeard(std::strcmp(argv[a], "--measure-phazed") == 0);
            std::printf(failures ? "%d check(s) failed\n" : "PHAZED's presets as heard: passed\n", failures);
            return failures ? 1 : 0;
        }
        // --heard-jaxep: JAX-EP's added presets the same way, the VCA's clip counted too (its own ctest
        // entry, presets_heard_jaxep). --measure-jaxep: their figures, and the booklet's 32 under every phrase.
        if (std::strcmp(argv[a], "--heard-jaxep") == 0 || std::strcmp(argv[a], "--measure-jaxep") == 0) {
            testJaxepPresetsAsHeard(std::strcmp(argv[a], "--measure-jaxep") == 0);
            std::printf(failures ? "%d check(s) failed\n" : "JAX-EP's presets as heard: passed\n", failures);
            return failures ? 1 : 0;
        }
    }
    testTheShippedData(print);
    testTheDataReads();
    testTheDataSaysWhatIsWrong();
    testABuiltInByItsName();
    testASavedPresetHoldsTheWholeSound();
    testAnOlderFileIsPlain();
    testADamagedFile();
    testABuiltInWithItsSound();
    testBrowsingMany();
    testTheSongFileIsAsItWas();
    testFm6sOpLine();
    testFm6sLaterBanks();
    testACloudPresetBringsItsRecording();
    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("presets tests passed\n");
    return 0;
}
