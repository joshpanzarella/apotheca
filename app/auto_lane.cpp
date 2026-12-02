// One automation lane, as the step editor sees it: auto_lane.hpp says how a new kind is plugged in.

#include "auto_lane.hpp"

#include <cstdio>

#include "apotheca/fill_rule.hpp"
#include "lock_pick.hpp"
#include "session.hpp"
#include "synth_spec.hpp"

namespace apotheca {

namespace {
bool trackLaneThere(const Project& p, const LaneAddress& at) {
    if (at.track < 0 || at.track >= kNumTracks || at.scene < 0 || at.scene >= kMaxScenes || at.lane < 0 || at.lane >= kAutoLanes) return false;
    const TrackData& t = p.tracks[at.track];
    if (t.kind == TrackKind::None) return false;
    if (modTargetIsMacro(at.lane)) return specFor(t.kind) != nullptr;
    if (modTargetIsEffect(at.lane)) {
        const int kind = t.effects[modTargetSlot(at.lane)].kind;
        return kind > 0 && kind < static_cast<int>(kEffectKinds) && modTargetSetting(at.lane) < effectInfo(static_cast<EffectKind>(kind)).params;
    }
    return true; // a send, a MOD's DEPTH: every track has them
}
EffectKind slotKind(const TrackData& t, int lane) { return static_cast<EffectKind>(t.effects[modTargetSlot(lane)].kind); }
float held(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }
} // namespace

bool laneThere(const Project& project, const LaneAddress& at) {
    switch (at.store) {
    case LaneStore::TrackLane: return trackLaneThere(project, at);
    case LaneStore::None: break;
    }
    return false;
}

void laneName(const Project& project, const LaneAddress& at, char* out, int size) {
    if (size <= 0) return;
    out[0] = 0;
    if (!laneThere(project, at)) return;
    switch (at.store) {
    case LaneStore::TrackLane: {
        const TrackData& t = project.tracks[at.track];
        if (at.lane >= kModDepthLane) std::snprintf(out, static_cast<std::size_t>(size), "MOD %d DEPTH", at.lane - kModDepthLane + 1);
        else lockName(t, at.lane, out, size); // (LOCK mode's names: one way of calling a lane)
        return;
    }
    case LaneStore::None: break;
    }
}

float laneKnob(const Project& project, const LaneAddress& at) {
    if (!laneThere(project, at)) return 0.5f;
    switch (at.store) {
    case LaneStore::TrackLane: {
        const TrackData& t = project.tracks[at.track];
        if (at.lane >= kModDepthLane) return modDepthToLane(t.mods[at.lane - kModDepthLane].depth);
        return lockKnob(t, at.lane);
    }
    case LaneStore::None: break;
    }
    return 0.5f;
}

int laneChoices(const Project& project, const LaneAddress& at) {
    if (!laneThere(project, at)) return 0;
    switch (at.store) {
    case LaneStore::TrackLane: {
        const TrackData& t = project.tracks[at.track];
        return modTargetIsEffect(at.lane) ? effectChoices(slotKind(t, at.lane), modTargetSetting(at.lane)) : 0;
    }
    case LaneStore::None: break;
    }
    return 0;
}

void laneValueText(const Project& project, const LaneAddress& at, float value, char* out, int size) {
    if (size <= 0) return;
    value = held(value);
    std::snprintf(out, static_cast<std::size_t>(size), "%d%%", static_cast<int>(value * 100.f + 0.5f));
    if (!laneThere(project, at)) return;
    switch (at.store) {
    case LaneStore::TrackLane: {
        const TrackData& t = project.tracks[at.track];
        if (modTargetIsMacro(at.lane)) {
            const SynthSpec* spec = specFor(t.kind);
            if (spec && spec->macroText) spec->macroText(at.lane - kModFirstMacro, value, out, size);
        } else if (modTargetIsEffect(at.lane)) {
            float all[kEffectParams];
            for (int i = 0; i < kEffectParams; ++i) all[i] = t.effects[modTargetSlot(at.lane)].param[i];
            all[modTargetSetting(at.lane)] = value;
            effectParamText(slotKind(t, at.lane), modTargetSetting(at.lane), value, out, size, all);
        } else if (at.lane >= kModDepthLane) {
            std::snprintf(out, static_cast<std::size_t>(size), "%+d%%", static_cast<int>(std::lround(modDepthFromLane(value) * 100.f)));
        }
        return;
    }
    case LaneStore::None: break;
    }
}

int laneBars(const Project& project, const LaneAddress& at, int* bars, int most) {
    if (!laneThere(project, at) || most <= 0) return 0;
    switch (at.store) {
    case LaneStore::TrackLane: {
        const TrackData& t = project.tracks[at.track];
        const int own = t.bars[at.scene] < 1 ? 1 : (t.bars[at.scene] > kMaxBars ? kMaxBars : t.bars[at.scene]);
        int n = 0;
        for (int b = 0; b < own && n < most; ++b) bars[n++] = b;
        if (t.fillOn(at.scene) && n < most) bars[n++] = kFillSlot; // its FILL, after its own bars
        return n;
    }
    case LaneStore::None: break;
    }
    return 0;
}

int laneMeter(const Project& project, const LaneAddress& at) { return project.meterOf(at.scene); }

float laneStep(const Project& project, const LaneAddress& at, int index) {
    if (!laneThere(project, at) || index < 0 || index >= kAutoSteps) return kAutoNone;
    switch (at.store) {
    case LaneStore::TrackLane: {
        const TrackData& t = project.tracks[at.track];
        return t.automation.has(at.scene) ? t.automation[at.scene][at.lane][index] : kAutoNone;
    }
    case LaneStore::None: break;
    }
    return kAutoNone;
}

int lanePlaying(const Project& project, const LaneAddress& at) {
    if (!project.playing || project.playScene != at.scene || project.playStep < 0 || !laneThere(project, at)) return -1;
    switch (at.store) {
    case LaneStore::TrackLane: {
        const int bar = project.cellBarPlaying(at.track);
        return bar < 0 ? -1 : bar * kSteps + project.playStep;
    }
    case LaneStore::None: break;
    }
    return -1;
}

void laneWrite(Session& session, const LaneAddress& at, int index, float value) {
    if (!laneThere(session.project, at)) return;
    switch (at.store) {
    case LaneStore::TrackLane: session.setAutomation(at.track, at.scene, at.lane, index, value < 0.f ? kAutoNone : held(value)); return;
    case LaneStore::None: break;
    }
}

void laneClear(Session& session, const LaneAddress& at) {
    if (!laneThere(session.project, at)) return;
    switch (at.store) {
    case LaneStore::TrackLane: session.clearAutomation(at.track, at.scene, at.lane); return;
    case LaneStore::None: break;
    }
}

} // namespace apotheca
