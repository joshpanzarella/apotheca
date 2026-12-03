#pragma once
// What differs between the machines the program runs on, said in one place (iPhone plan, batches 0 and 1).
//
//   the handheld and a desk   Linux (or a Mac desk): files beside the program, the buttons as learned
//                             (controls.txt), the sound card through SDL, a window of 640 x 480.
//   the phone                 iOS (an iPhone in a clip-on controller): files in the app's Documents, the
//                             controller by position (ControlMap::byPosition), the sound through iOS's audio
//                             session, full screen, landscape only. APOTHECA_PHONE is 1 there.
//
// Everything the phone does differently that can be tested is shared code with its tests (places.hpp, the
// controller's map in controls.hpp, app_life.hpp). Only the calls into iOS itself are in app/ios/, built for the
// phone alone; they are reached through here.

#include <SDL.h>

#include <string>

#include "places.hpp"

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif
#if defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
#define APOTHECA_PHONE 1
#else
#define APOTHECA_PHONE 0
#endif

namespace apotheca {
namespace platform {

constexpr bool kPhone = APOTHECA_PHONE != 0;

// Before SDL_Init: the phone's hints (Metal, landscape, the home bar hidden, the controller's buttons by
// position). Nothing on the handheld or a desk.
void beforeSdl();
// The window's flags: 0 on the handheld and a desk (as ever); full screen on the phone, which hides the status bar.
Uint32 windowFlags();
// Where the files are (places.hpp): beside the program, or the phone's Documents. On the phone, a first start
// also sets the Documents folder up (settleData).
Places places();
// After the sound is open: the phone's audio session told what the program would like (48 kHz, a short buffer)
// and watched for a call, Siri or the headphones pulled out (app_life.hpp: kSoundEvent). Nothing elsewhere.
void soundOpened(int rate, int frames);
// The SDL event the phone's audio session news comes as (app_life.hpp); registered once, 0 before soundOpened.
Uint32 soundEventType();
// The battery, 0..100, and whether it is charging; -1 for none to read. The handheld's /sys (battery.hpp);
// on the phone, iOS's own figure (it hides the status bar, so the program's is the one in view).
int battery(bool* charging);

// What a finger feels on the phone's panel (touch_gesture.hpp's cues, in the same order; docs/dev/ios.md, "Haptics").
enum class Feel { Grab, Detent, Throw, EndStop, Press, Release };
constexpr int kFeels = 6;
// The Taptic Engine (UIKit's feedback generators): a light tick, a detent, a firm click, a bump. Nothing on the handheld
// or a desk (it only counts them, for the tests). THE APP THREAD ONLY: never from the audio thread. iOS's own
// Settings (Sounds & Haptics, System Haptics) turns them off, and UIKit obeys it by itself.
void feel(Feel what);
// A finger went down: the generators woken (prepare), so the first click is not late. Nothing elsewhere.
void feelSoon();
// How many of a kind have been asked for this run (on every machine: the tests read it).
unsigned long felt(Feel what);

} // namespace platform
} // namespace apotheca
