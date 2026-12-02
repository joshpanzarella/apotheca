#include "app_life.hpp"

#include <cstdio>

#include "app.hpp"
#include "crash_report.hpp"

namespace apotheca {

LifeNews lifeNewsOf(const SDL_Event& event, Uint32 soundType) {
    switch (event.type) {
    case SDL_APP_WILLENTERBACKGROUND: return LifeNews::Leaving;
    case SDL_APP_DIDENTERBACKGROUND: return LifeNews::Away;
    case SDL_APP_DIDENTERFOREGROUND: return LifeNews::Back;
    case SDL_APP_TERMINATING: return LifeNews::Ending;
    case SDL_APP_LOWMEMORY: return LifeNews::LowMemory;
    default: break;
    }
    if (event.type != soundType) return LifeNews::None; // (soundType 0, none yet: no event has type 0)
    switch (static_cast<SoundNews>(event.user.code)) {
    case SoundNews::Taken: return LifeNews::SoundTaken;
    case SoundNews::Given: return LifeNews::SoundGiven;
    case SoundNews::OutGone: return LifeNews::OutGone;
    default: return LifeNews::None;
    }
}

const char* lifeWords(LifeNews news) {
    switch (news) {
    case LifeNews::None: return "nothing";
    case LifeNews::Leaving: return "leaving";
    case LifeNews::Away: return "away";
    case LifeNews::Back: return "back";
    case LifeNews::Ending: return "ending";
    case LifeNews::LowMemory: return "low memory";
    case LifeNews::SoundTaken: return "sound taken";
    case LifeNews::SoundGiven: return "sound given back";
    case LifeNews::OutGone: return "the way out gone";
    }
    return "?";
}

LifeSteps AppLife::take(LifeNews news) {
    LifeSteps s;
    switch (news) {
    case LifeNews::None: break;
    case LifeNews::Leaving: // (also Control Centre pulled down: the song plays on)
        s.save = true;
        break;
    case LifeNews::Away:
        s.finishRecording = s.stopSong = s.save = true;
        s.pauseSound = !away_;
        away_ = true;
        break;
    case LifeNews::Back:
        s.resumeSound = away_;
        s.redraw = true;
        away_ = false;
        break;
    case LifeNews::Ending:
        s.finishRecording = s.save = true;
        break;
    case LifeNews::LowMemory:
        s.save = true;
        break;
    case LifeNews::SoundTaken:
        s.finishRecording = s.stopSong = true;
        taken_ = true;
        break;
    case LifeNews::SoundGiven:
        taken_ = false;
        break;
    case LifeNews::OutGone:
        s.stopSong = true;
        break;
    }
    return s;
}

bool LifeWatch::handle(const SDL_Event& event) {
    const LifeNews news = lifeNewsOf(event, soundType_);
    if (news == LifeNews::None) return false;
    apply(news, life_.take(news));
    return true;
}

int SDLCALL LifeWatch::filter(void* watch, SDL_Event* event) {
    if (!watch || !event) return 1;
    switch (event->type) {
    case SDL_APP_WILLENTERBACKGROUND:
    case SDL_APP_DIDENTERBACKGROUND:
    case SDL_APP_DIDENTERFOREGROUND:
    case SDL_APP_TERMINATING:
    case SDL_APP_LOWMEMORY:
        static_cast<LifeWatch*>(watch)->handle(*event);
        return 0;
    default:
        return 1;
    }
}

void LifeWatch::apply(LifeNews news, const LifeSteps& steps) {
    std::printf("life: %s\n", lifeWords(news));
    crash::note("life: %s", lifeWords(news));
    Session& session = app_.session();
    if (steps.finishRecording && session.recordingNow()) session.toggleRecording(0, 0); // (on a recording: finishes it)
    if (steps.stopSong && session.project.playing) session.togglePlay(!session.project.playLoop); // (as START: the loop kept)
    if (steps.save) {
        session.saveNow();
        session.keepSettingsNow();
    }
    const SDL_AudioDeviceID device = device_ ? *device_ : 0;
    if (steps.pauseSound && device) SDL_PauseAudioDevice(device, 1);
    if (steps.resumeSound && device) SDL_PauseAudioDevice(device, 0);
    if (steps.redraw) redraw_ = true;
}

} // namespace apotheca
