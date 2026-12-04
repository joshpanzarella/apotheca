#include "redraw.hpp"

#include <cstring>

#include "app.hpp"
#include "side_panel.hpp"

namespace apotheca {

const char* stirName(unsigned bit) {
    switch (bit) {
    case kStirEvent: return "event";
    case kStirHeld: return "held";
    case kStirStick: return "stick";
    case kStirPlaying: return "playing";
    case kStirPlace: return "place";
    case kStirScope: return "scope";
    case kStirMeters: return "meters";
    case kStirMidi: return "midi";
    case kStirVolume: return "volume";
    case kStirSaid: return "said";
    case kStirPanicNote: return "panic note";
    case kStirUpdateSaid: return "update said";
    case kStirFitting: return "fitting";
    case kStirRecording: return "recording";
    case kStirBouncing: return "bouncing";
    case kStirWifi: return "wifi";
    case kStirScreenSaid: return "screen said";
    case kStirPlayhead: return "playhead";
    case kStirPicker: return "picker";
    case kStirButtonTest: return "button test";
    case kStirAfter: return "after";
    case kStirMargin: return "margin";
    case kStirFirst: return "first";
    case kStirLoad: return "load";
    case kStirGrains: return "grains";
    case kStirPanel: return "panel";
    case kStirMotion: return "motion";
    case kStirLoading: return "loading";
    }
    return "?";
}

namespace {
bool same(const std::vector<float>& a, const std::vector<float>& b) {
    return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0); // to the bit
}
} // namespace

bool Redraw::wanted(const App& app, const Input& input, bool stirred, Uint32 nowMs) {
    unsigned stirs = app.stirring();
    if (stirred) stirs |= kStirEvent;
    if (input.anyHeld()) stirs |= kStirHeld;
    if (input.stickX() != 0.f || input.stickY() != 0.f) stirs |= kStirStick;
    app.readouts(now_);
    if (std::memcmp(now_.place, shown_.place, sizeof now_.place) != 0) stirs |= kStirPlace;
    if (!same(now_.scope, shown_.scope)) stirs |= kStirScope;
    if (!same(now_.meters, shown_.meters)) stirs |= kStirMeters;
    if (!same(now_.grains, shown_.grains)) stirs |= kStirGrains;
    if (panel_) panel_->readouts(app.session(), panelW_, panelH_, now_.panel);
    if (!same(now_.panel, shown_.panel)) stirs |= kStirPanel;
    if (panel_) panel_->motionReadouts(app, panelW_, panelH_, now_.motion);
    if (!same(now_.motion, shown_.motion)) stirs |= kStirMotion;
    if (std::memcmp(now_.midi, shown_.midi, sizeof now_.midi) != 0) stirs |= kStirMidi;
    if (std::memcmp(now_.load, shown_.load, sizeof now_.load) != 0) stirs |= kStirLoad;
    stirs &= ~ignored_;

    unsigned why = stirs;
    if (before_) why |= kStirAfter;
    if (keepMs_ > 0 && stirredAt_ != 0 && nowMs - stirredAt_ < keepMs_) why |= kStirMargin;
    if (first_) why |= kStirFirst;
    why &= ~ignored_;
    // The screen's own answer: the same rule without the panel's stirs (it does not show them).
    const unsigned screenStirs = stirs & ~kPanelOnly;
    unsigned screenWhy = screenStirs;
    if (screenBefore_) screenWhy |= kStirAfter;
    if (keepMs_ > 0 && screenStirredAt_ != 0 && nowMs - screenStirredAt_ < keepMs_) screenWhy |= kStirMargin;
    if (first_) screenWhy |= kStirFirst;
    screenWhy &= ~ignored_;
    if (screenStirs) screenStirredAt_ = nowMs ? nowMs : 1;
    screenBefore_ = screenStirs;
    screenWhy_ = screenWhy;
    if (stirs) stirredAt_ = nowMs ? nowMs : 1;
    before_ = stirs;
    first_ = false;
    why_ = why;
    if (why) std::swap(shown_, now_); // what this picture shows (now_ is filled afresh next pass)
    return why != 0;
}

} // namespace apotheca
