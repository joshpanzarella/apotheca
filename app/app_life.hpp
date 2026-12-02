#pragma once
// The program sent away and brought back, and its sound taken and given back (iPhone plan, batch 0).
//
// On the phone iOS can send the program to the background at any moment (the home bar, a call answered), end it
// there without a word, take its sound for a call or Siri, and lose the way out (headphones pulled out, the
// controller taken off). What the program does then:
//
//   news                         from                                     what is done
//   LEAVING (resigning, Control  SDL_APP_WILLENTERBACKGROUND              the song and the settings saved, as the
//     Centre, a call coming in)                                           firmware's power-off saves them
//   AWAY (in the background)     SDL_APP_DIDENTERBACKGROUND               saved; a recording finished (its take kept);
//                                                                         the song stopped; the sound paused; nothing
//                                                                         drawn (iOS refuses the GPU there)
//   BACK                         SDL_APP_DIDENTERFOREGROUND               the sound let go again, the screen redrawn
//   ENDING                       SDL_APP_TERMINATING                      a recording finished, then saved
//   LOW MEMORY                   SDL_APP_LOWMEMORY                        saved (iOS may end the program next); the
//                                                                         memory guard reads iOS's own figure
//                                                                         (memory.cpp) so no load runs it out
//   SOUND TAKEN (a call, Siri)   the audio session (ios_platform.mm)      the song stopped, a recording finished; SDL
//                                                                         pauses its own sound queue
//   SOUND GIVEN BACK             the audio session                        nothing: SDL starts its queue again, and the
//                                                                         song waits for START
//   THE WAY OUT GONE             the audio session's route change         the song stopped, as a music app's does
//
// SDL's own events come through SDL's event filter, at once (`LifeWatch::filter`): on iOS they are sent from the
// app's delegate on the main thread while the program's loop is inside SDL_PumpEvents, and the loop may never run
// again after AWAY or ENDING. The audio session's news comes from any thread as an SDL event of the program's own
// type and is read in the loop like a button (`LifeWatch::handle`). On the handheld and a desk none of these come.
//
// What to do is worked out apart from SDL and the Session (`AppLife::take`), so a test holds every row of the table.

#include <SDL.h>

namespace apotheca {

class App;

// The audio session's news (ios_platform.mm puts it in the SDL event's `user.code`).
enum class SoundNews : int { None = 0, Taken = 1, Given = 2, OutGone = 3 };

enum class LifeNews { None, Leaving, Away, Back, Ending, LowMemory, SoundTaken, SoundGiven, OutGone };

// What an SDL event is, as news of the program's life. `soundType` is the program's own event type (0: none yet).
LifeNews lifeNewsOf(const SDL_Event& event, Uint32 soundType);
const char* lifeWords(LifeNews news); // for the log: "away", "sound taken"...

struct LifeSteps {
    bool finishRecording = false; // a recording finished as R1 would, its take kept
    bool stopSong = false;        // the song stopped, as START would
    bool save = false;            // the song, and the settings, written now
    bool pauseSound = false;      // the sound device paused (nothing rendered)
    bool resumeSound = false;     // ...and let go again
    bool redraw = false;          // the whole screen drawn again
};

class AppLife {
public:
    LifeSteps take(LifeNews news);
    bool away() const { return away_; }           // in the background: nothing is drawn
    bool soundTaken() const { return taken_; }    // a call or Siri has the sound

private:
    bool away_ = false;
    bool taken_ = false;
};

// main.cpp's: the steps done to the App and the sound device.
class LifeWatch {
public:
    LifeWatch(App& app, const SDL_AudioDeviceID* device, Uint32 soundType) : app_(app), device_(device), soundType_(soundType) {}

    // One event: true if it was news of the program's life, now handled (it goes no further).
    bool handle(const SDL_Event& event);
    // For SDL_SetEventFilter(LifeWatch::filter, &watch): SDL's own news of the app handled the moment it is sent, and
    // not queued (0); everything else queued as usual (1). The audio session's news is left for the loop: it can be
    // pushed from another thread, where the App must not be touched.
    static int SDLCALL filter(void* watch, SDL_Event* event);

    bool away() const { return life_.away(); }
    bool takeRedraw() { const bool owed = redraw_; redraw_ = false; return owed; }
    void setSoundType(Uint32 type) { soundType_ = type; }

private:
    void apply(LifeNews news, const LifeSteps& steps);
    App& app_;
    const SDL_AudioDeviceID* device_;
    Uint32 soundType_;
    AppLife life_;
    bool redraw_ = false;
};

} // namespace apotheca
