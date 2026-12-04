#include "platform.hpp"

#include <csignal>

#include "battery.hpp"

#if APOTHECA_PHONE
#include "ios/ios_platform.hpp"
#endif

namespace apotheca {
namespace platform {

namespace {
Uint32 gSoundEvent = 0;
unsigned long gFelt[kFeels] = {};

std::string basePath() {
    char* base = SDL_GetBasePath();
    const std::string path = base ? base : "";
    if (base) SDL_free(base);
    return path;
}
} // namespace

void beforeSdl() {
#if APOTHECA_PHONE
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "metal");                     // (SDL falls back to OpenGL ES if it must)
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight"); // as Info.plist: landscape, either way round
    SDL_SetHint(SDL_HINT_IOS_HIDE_HOME_INDICATOR, "1");               // the home bar hides until the screen is touched
    // Anything still drawn as an SDL line above scale 1 is drawn as triangles, as the smooth shapes are, not by Metal's own
    // line rule (docs/plans/iphone-sharp-drawing.md, batch 7). (The hint came in SDL 2.0.20.)
#ifdef SDL_HINT_RENDER_LINE_METHOD
    SDL_SetHint(SDL_HINT_RENDER_LINE_METHOD, "3");
#endif
    // The controller's face buttons by where they are, never by the letter on them (SDL's mapping of an MFi pad is by
    // position already; this keeps it so for a pad SDL would otherwise read by its labels).
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");
    // A browser that goes away mid-answer (the WiFi page) must not end the program: iOS sends SIGPIPE, as Linux does.
    std::signal(SIGPIPE, SIG_IGN);
    // No SDL_HINT_AUDIO_CATEGORY: SDL's own choice is the one wanted. It plays in the PLAYBACK category (sound with the
    // ring switch on silent) and moves to PLAY AND RECORD only while the microphone is open (a recording), and back.
    // Naming "playback" would keep it there and the microphone would never open (SDL_coreaudio.m, update_audio_session).
#endif
}

Uint32 windowFlags() {
#if APOTHECA_PHONE
    return SDL_WINDOW_FULLSCREEN | SDL_WINDOW_ALLOW_HIGHDPI; // full screen hides the status bar (SDL_uikitviewcontroller.m)
#else
    return 0;
#endif
}

Places places() {
#if APOTHECA_PHONE
    const Places p = placesApart(basePath(), ios::documentsFolder(), ios::cachesFolder());
    settleData(p);
    return p;
#else
    return placesBeside(basePath());
#endif
}

void soundOpened(int rate, int frames) {
    if (gSoundEvent == 0) {
        const Uint32 first = SDL_RegisterEvents(1);
        if (first != static_cast<Uint32>(-1)) gSoundEvent = first;
    }
#if APOTHECA_PHONE
    ios::preferBuffer(rate, frames);
    if (gSoundEvent) ios::watchSound(gSoundEvent);
#else
    (void)rate, (void)frames;
#endif
}

Uint32 soundEventType() { return gSoundEvent; }

int battery(bool* charging) {
#if APOTHECA_PHONE
    // iOS's own figure (SDL asks UIDevice): there is no /sys on the phone.
    int percent = -1;
    const SDL_PowerState state = SDL_GetPowerInfo(nullptr, &percent);
    if (charging) *charging = state == SDL_POWERSTATE_CHARGING || state == SDL_POWERSTATE_CHARGED;
    return state == SDL_POWERSTATE_NO_BATTERY || state == SDL_POWERSTATE_UNKNOWN || percent < 0 || percent > 100 ? -1 : percent;
#else
    return batteryPercent(charging);
#endif
}

void feel(Feel what) {
    const int k = static_cast<int>(what);
    if (k < 0 || k >= kFeels) return;
    ++gFelt[k];
#if APOTHECA_PHONE
    ios::feel(k);
#endif
}

void feelSoon() {
#if APOTHECA_PHONE
    ios::feelSoon();
#endif
}

unsigned long felt(Feel what) {
    const int k = static_cast<int>(what);
    return k >= 0 && k < kFeels ? gFelt[k] : 0;
}

} // namespace platform
} // namespace apotheca
