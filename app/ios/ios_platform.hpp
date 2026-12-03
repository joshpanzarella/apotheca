#pragma once
// The phone's own calls (ios_platform.mm, Objective-C++), built for iOS alone (cmake/ios.cmake) and reached only
// through platform.cpp. Nothing here is built or run on the handheld or a desk: keep it to what cannot be shared.

#include <SDL.h>

#include <string>

namespace apotheca {
namespace ios {

// The app's Documents folder (the Files app shows it), and its Library/Caches. Each ends without "/".
std::string documentsFolder();
std::string cachesFolder();

// Ask the audio session for this rate and a buffer of about this many frames (a wish: iOS decides).
void preferBuffer(int rate, int frames);

// Watch the audio session: a call or Siri taking the sound and giving it back, and the headphones pulled out.
// Each comes as an SDL event of type `eventType`, its `user.code` one of app_life.hpp's SoundNews. The notices come
// on threads of iOS's choosing; SDL_PushEvent is safe from any of them, and the program reads them in its own loop.
void watchSound(Uint32 eventType);

// The Taptic Engine, for platform::feel (`what` is platform::Feel's number): UIKit's feedback generators. The main
// thread only (SDL's loop runs there on iOS).
void feel(int what);
void feelSoon(); // every generator prepared: a finger just went down

} // namespace ios
} // namespace apotheca
