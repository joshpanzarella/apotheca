#pragma once
// THE LANE ADDRESS (auto-reach, 2026-12-02): every automation lane a song holds, named one way, for whatever reads
// or writes one lane a step at a time (the step editor, LOCK mode, WRITE). docs/dev/notes-and-mods.md, "Automation's
// reach".
//
// There are two stores, and a lane is in one of them:
//   - A TRACK's (owner 0..kNumTracks-1): lanes 0..kAutoLanes-1 (the engine's kAutoLanes: macros, its effects'
//     settings, its sends, its MODs' DEPTH, its LEVEL and PAN), in each scene its cell's, a step = the CELL's bar * 16 +
//     step (its FILL's bar is kFillSlot). Session::setAutomation.
//   - The SCENE's (owner kSceneOwner): lanes 0..kSceneLanes-1 (the master's two slots, its LEVEL and PAN, ECHO's and
//     SPACE's effect), in each scene one set, a step = the SCENE's bar * 16 + step (the scene's longest cell, no
//     FILL: that is a cell's). Session::setSceneAutomation.
// Session's laneStep / setLaneStep / clearLane / laneKnob / laneNow / recordLane take an AutoLane and go to the one
// or the other; what is here needs only the song (no Session, no SDL).
//
// THE STEP EDITOR (app/auto_editor.hpp; auto-join, 2026-12-02) reads a lane only through this file and the Session's
// lane calls: laneFits (is it there to edit), laneName, laneKnob, laneChoices, laneNotches, laneValueText, laneBars,
// laneStepIn, Session::setLaneStep / clearLane / lanePlaying. A new kind of lane is plugged in here, never in the editor.

#include <cstdio>

#include "mods.hpp"
#include "project.hpp"
#include "synth_spec.hpp"

namespace apotheca {

constexpr int kSceneOwner = -4; // not a track (below zero), and not kMasterTrack, kEchoBus or kSpaceBus: the scene's lanes

struct AutoLane {
    int owner = 0; // a track (0..11), or kSceneOwner
    int lane = 0;  // its lane: 0..kAutoLanes-1 on a track, 0..kSceneLanes-1 on the scene
    bool ofScene() const { return owner == kSceneOwner; }
    bool operator==(const AutoLane& o) const { return owner == o.owner && lane == o.lane; }
    bool operator!=(const AutoLane& o) const { return !(*this == o); }
};
inline AutoLane trackLane(int track, int lane) { return AutoLane{track, lane}; }
inline AutoLane sceneLane(int lane) { return AutoLane{kSceneOwner, lane}; }
// The lane of a setting of an effect in a slot of a track, the master or a bus ("track" as the engine's: kMasterTrack,
// kEchoBus, kSpaceBus): the track's own lane, or the scene's. Out of range: a lane laneKnown says no to.
inline AutoLane effectLane(int track, int slot, int setting) {
    if (track >= 0) return trackLane(track, slot >= 0 && slot < kTrackSlots && setting >= 0 && setting < 4 ? autoLaneOfEffect(slot, setting) : -1);
    return sceneLane(sceneLaneOfEffect(track, slot, setting));
}

// Is it a lane at all (an owner and a number in range)? Whether the song has its knob is laneFits.
inline bool laneKnown(const AutoLane& l) {
    if (l.ofScene()) return l.lane >= 0 && l.lane < kSceneLanes;
    return l.owner >= 0 && l.owner < kNumTracks && l.lane >= 0 && l.lane < kAutoLanes;
}

// The effect a scene lane's setting belongs to (the master's slot, or the bus's), or nullptr for LEVEL and PAN.
inline const EffectData* sceneLaneEffect(const ProjectHead& song, int lane) {
    if (!sceneLaneIsEffect(lane)) return nullptr;
    const int track = sceneLaneTrack(lane);
    return track == kMasterTrack ? &song.masterEffects[sceneLaneSlot(lane)] : &song.busEffects[busOfTrack(track)];
}
inline const EffectData* sceneLaneEffect(const Project& song, int lane) { return sceneLaneEffect(static_cast<const ProjectHead&>(song), lane); }

// Does the song have the lane's knob: an effect in the slot with that setting, a MOD whose DEPTH it is, a track with an
// instrument? `choices`: a setting that is a choice (a filter's TYPE) counts too (WRITE writes one; LOCK and a MOD
// leave them be: modTargetFits).
inline bool laneFits(const Project& song, const AutoLane& l, bool choices = true) {
    if (!laneKnown(l)) return false;
    if (l.ofScene()) {
        const EffectData* e = sceneLaneEffect(song, l.lane);
        if (!e) return true; // the master's LEVEL and PAN
        if (e->kind <= 0 || e->kind >= static_cast<int>(kEffectKinds)) return false;
        const EffectKind kind = static_cast<EffectKind>(e->kind);
        const int setting = sceneLaneSetting(l.lane);
        return setting < effectInfo(kind).params && (choices || effectChoices(kind, setting) == 0);
    }
    const TrackData& t = song.tracks[l.owner];
    if (t.kind == TrackKind::None) return false;
    if (l.lane == kAutoLevelLane || l.lane == kAutoPanLane) return true;
    if (l.lane >= kModDepthLane && l.lane < kModDepthLane + kModsPerTrack) return t.mods[l.lane - kModDepthLane].kind != kModOff;
    if (choices && modTargetIsEffect(l.lane)) {
        const int kind = t.effects[modTargetSlot(l.lane)].kind;
        return kind > 0 && kind < static_cast<int>(kEffectKinds) && modTargetSetting(l.lane) < effectInfo(static_cast<EffectKind>(kind)).params;
    }
    if (choices && modTargetIsMacro(l.lane)) return specFor(t.kind) != nullptr;
    return modTargetFits(t, l.lane);
}

// What it is called, short and upper case: "TONE", "CUTOFF, FX 1", "ECHO SEND", "MOD 1 DEPTH", "LEVEL", "PAN";
// on the scene "GLUE, MASTER 2", "MASTER LEVEL", "MASTER PAN", "TIME, ECHO", "SIZE, SPACE".
inline void laneName(const Project& song, const AutoLane& l, char* out, int size) {
    const std::size_t n = size > 0 ? static_cast<std::size_t>(size) : 0;
    if (n == 0) return;
    if (!laneKnown(l)) {
        std::snprintf(out, n, "%s", "?");
        return;
    }
    const auto paramName = [](const EffectData& e, int setting) {
        return e.kind > 0 && e.kind < static_cast<int>(kEffectKinds) ? effectInfo(static_cast<EffectKind>(e.kind)).paramNames[setting] : "?";
    };
    if (l.ofScene()) {
        if (l.lane == kSceneLevelLane) std::snprintf(out, n, "%s", "MASTER LEVEL");
        else if (l.lane == kScenePanLane) std::snprintf(out, n, "%s", "MASTER PAN");
        else if (sceneLaneTrack(l.lane) == kMasterTrack) std::snprintf(out, n, "%s, MASTER %d", paramName(*sceneLaneEffect(song, l.lane), sceneLaneSetting(l.lane)), sceneLaneSlot(l.lane) + 1);
        else std::snprintf(out, n, "%s, %s", paramName(*sceneLaneEffect(song, l.lane), sceneLaneSetting(l.lane)), sceneLaneTrack(l.lane) == kEchoBus ? "ECHO" : "SPACE");
        return;
    }
    const TrackData& t = song.tracks[l.owner];
    if (modTargetIsMacro(l.lane)) {
        const SynthSpec* spec = specFor(t.kind);
        std::snprintf(out, n, "%s", spec ? spec->macroNames[l.lane - kModFirstMacro] : "MACRO");
    } else if (modTargetIsEffect(l.lane)) {
        std::snprintf(out, n, "%s, FX %d", paramName(t.effects[modTargetSlot(l.lane)], modTargetSetting(l.lane)), modTargetSlot(l.lane) + 1);
    } else if (modTargetIsSend(l.lane)) {
        std::snprintf(out, n, "%s SEND", l.lane == kModFirstSend ? "ECHO" : "SPACE");
    } else if (l.lane >= kModDepthLane && l.lane < kModDepthLane + kModsPerTrack) {
        std::snprintf(out, n, "MOD %d DEPTH", l.lane - kModDepthLane + 1);
    } else {
        std::snprintf(out, n, "%s", l.lane == kAutoLevelLane ? "LEVEL" : "PAN");
    }
}

// Where its knob is, as a lane's 0..1 (what an unwritten step rests at; a first lock starts from here).
inline float laneKnob(const Project& song, const AutoLane& l) {
    if (!laneKnown(l)) return 0.f;
    float at = 0.5f;
    if (l.ofScene()) {
        if (l.lane == kSceneLevelLane) at = mixLaneOfDb(static_cast<float>(song.masterDb));
        else if (l.lane == kScenePanLane) at = panLaneOf(static_cast<float>(song.masterPan) / static_cast<float>(kPanMost));
        else at = sceneLaneEffect(song, l.lane)->param[sceneLaneSetting(l.lane)];
    } else {
        const TrackData& t = song.tracks[l.owner];
        if (modTargetIsMacro(l.lane)) at = t.macro[l.lane - kModFirstMacro];
        else if (modTargetIsEffect(l.lane)) at = t.effects[modTargetSlot(l.lane)].param[modTargetSetting(l.lane)];
        else if (modTargetIsSend(l.lane)) at = t.send[l.lane - kModFirstSend];
        else if (l.lane >= kModDepthLane && l.lane < kModDepthLane + kModsPerTrack) at = modDepthToLane(t.mods[l.lane - kModDepthLane].depth);
        else if (l.lane == kAutoLevelLane) at = mixLaneOfDb(static_cast<float>(t.mixDb));
        else at = panLaneOf(static_cast<float>(t.mixPan) / static_cast<float>(kPanMost));
    }
    return at < 0.f ? 0.f : (at > 1.f ? 1.f : at);
}

// How many of its steps play in scene `scene` (an editor's width): a track's, its cell's own bars (its FILL's are
// in bar kFillSlot, past them); the scene's, the scene's bars (its longest cell).
inline int laneSteps(const Project& song, const AutoLane& l, int scene) {
    if (!laneKnown(l) || scene < 0 || scene >= kMaxScenes) return 0;
    const int bars = l.ofScene() ? song.sceneBars(scene) : song.tracks[l.owner].bars[scene];
    return (bars < 1 ? 1 : (bars > kMaxBars ? kMaxBars : bars)) * kSteps;
}

// The lane's step `index` in `scene`, as written (kAutoNone: nothing there). Reads; makes no piece.
inline float laneStepIn(const Project& song, const AutoLane& l, int scene, int index) {
    if (!laneKnown(l) || scene < 0 || scene >= kMaxScenes || index < 0 || index >= kAutoSteps) return kAutoNone;
    if (l.ofScene()) return song.sceneAuto.has(scene) ? song.sceneAuto[scene][l.lane][index] : kAutoNone;
    const TrackData& t = song.tracks[l.owner];
    return t.automation.has(scene) ? t.automation[scene][l.lane][index] : kAutoNone;
}

// Is anything written on the lane in `scene`?
inline bool laneWrittenIn(const Project& song, const AutoLane& l, int scene) {
    for (int i = 0; i < kAutoSteps; ++i)
        if (laneStepIn(song, l, scene, i) >= 0.f) return true;
    return false;
}

// ---- what the step editor asks besides (auto_lane.cpp) ------------------------------------------------------------

// How many choices it clicks through (a filter's TYPE: 4), or 0 for an amount.
int laneChoices(const Project& song, const AutoLane& l);
// How many pushes of the D-pad cross an amount, 0 to 1: a twentieth, but LEVEL a whole dB (as the mixer's UP / DOWN).
int laneNotches(const AutoLane& l);
// How a value of it reads, as its knob reads it: "35%", "810 HZ", "1/8 DOT", "-6 DB", "L 20", "+40%".
void laneValueText(const Project& song, const AutoLane& l, float value, char* out, int size);
// Its bars in scene `scene`, in order, each a place in the store (bar * 16 is its first step): a track's, the cell's
// own and then kFillSlot for its FILL; the scene's, the scene's bars (no FILL: that is a cell's). Returns how many.
int laneBars(const Project& song, const AutoLane& l, int scene, int* bars, int most);

} // namespace apotheca
