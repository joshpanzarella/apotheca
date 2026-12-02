// What the step editor asks of a lane besides what auto_lane.hpp says inline: its choices, its notches, how a value
// reads, its bars. A track's lanes and the scene's, one AutoLane each.

#include "auto_lane.hpp"

#include <cmath>
#include <cstdio>

#include "apotheca/fill_rule.hpp"
#include "song_screen.hpp" // (mixLevelWords, mixPanWords: what the mixer card says)

namespace apotheca {

namespace {
float held01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }
bool isLevel(const AutoLane& l) { return l.ofScene() ? l.lane == kSceneLevelLane : l.lane == kAutoLevelLane; }
bool isPan(const AutoLane& l) { return l.ofScene() ? l.lane == kScenePanLane : l.lane == kAutoPanLane; }
// The effect a lane's setting is on, and which setting (nullptr: not an effect's setting).
const EffectData* effectOf(const Project& song, const AutoLane& l, int* setting) {
    if (l.ofScene()) {
        *setting = sceneLaneSetting(l.lane);
        return sceneLaneEffect(song, l.lane);
    }
    if (!modTargetIsEffect(l.lane)) return nullptr;
    *setting = modTargetSetting(l.lane);
    return &song.tracks[l.owner].effects[modTargetSlot(l.lane)];
}
} // namespace

int laneChoices(const Project& song, const AutoLane& l) {
    if (!laneFits(song, l)) return 0;
    int setting = 0;
    const EffectData* e = effectOf(song, l, &setting);
    return e ? effectChoices(static_cast<EffectKind>(e->kind), setting) : 0;
}

int laneNotches(const AutoLane& l) { return isLevel(l) ? kMixMostDb - kMixLeastDb : 20; }

void laneValueText(const Project& song, const AutoLane& l, float value, char* out, int size) {
    if (size <= 0) return;
    value = held01(value);
    std::snprintf(out, static_cast<std::size_t>(size), "%d%%", static_cast<int>(value * 100.f + 0.5f));
    if (!laneFits(song, l)) return;
    if (isLevel(l)) {
        mixLevelWords(static_cast<int>(std::lround(mixDbOfLane(value))), out, size);
        return;
    }
    if (isPan(l)) {
        mixPanWords(static_cast<int>(std::lround(panOfLane(value) * static_cast<float>(kPanMost))), out, size);
        return;
    }
    int setting = 0;
    if (const EffectData* e = effectOf(song, l, &setting)) {
        float all[kEffectParams];
        for (int i = 0; i < kEffectParams; ++i) all[i] = e->param[i];
        all[setting] = value;
        effectParamText(static_cast<EffectKind>(e->kind), setting, value, out, size, all);
        return;
    }
    const TrackData& t = song.tracks[l.owner];
    if (modTargetIsMacro(l.lane)) {
        const SynthSpec* spec = specFor(t.kind);
        if (spec && spec->macroText) spec->macroText(l.lane - kModFirstMacro, value, out, size);
    } else if (l.lane >= kModDepthLane && l.lane < kModDepthLane + kModsPerTrack) {
        std::snprintf(out, static_cast<std::size_t>(size), "%+d%%", static_cast<int>(std::lround(modDepthFromLane(value) * 100.f)));
    }
}

int laneBars(const Project& song, const AutoLane& l, int scene, int* bars, int most) {
    if (!laneKnown(l) || scene < 0 || scene >= kMaxScenes || most <= 0) return 0;
    const int own = laneSteps(song, l, scene) / kSteps;
    int n = 0;
    for (int b = 0; b < own && n < most; ++b) bars[n++] = b;
    if (!l.ofScene() && song.tracks[l.owner].fillOn(scene) && n < most) bars[n++] = kFillSlot; // its FILL, after its own bars
    return n;
}

} // namespace apotheca
