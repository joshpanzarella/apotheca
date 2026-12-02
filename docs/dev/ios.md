# Building for the iPhone

How to build Apotheca for the iPhone 16 Pro on a Mac, run it with the Backbone One, and move files on and off.
Then what the phone does differently, and why. The plan is `docs/plans/iphone-plan.md`.

**Nothing here has been built on a Mac yet** (2026-12-02). Everything shared is built and tested on the Linux desk
(`ctest -R phone`). The iOS-only parts were written from SDL's source and Apple's documentation. The first Xcode build
is the first real test: see "When it fails" below.

## What you need

| Thing | Notes |
| --- | --- |
| A Mac | Apple silicon or Intel, with a recent macOS |
| Xcode 16 or newer | From the Mac App Store. It holds the iOS 18 SDK |
| CMake 3.24 or newer | `brew install cmake` (Homebrew: brew.sh). CMake makes the Xcode project |
| An Apple Account in Xcode | Free is enough to run on your own phone (the app stops opening after 7 days; build again). TestFlight needs the paid Apple Developer Program ($99 a year) |
| The iPhone 16 Pro | iOS 18 or newer, and a USB-C cable to the Mac |
| The Backbone One | The phone's sound comes out of its headphone jack |

## Build and run: the first time

1. **Install Xcode** and open it once. Say yes to the extra parts it offers (the iOS platform).
2. **Sign in**: Xcode > Settings > Accounts > the + button > Apple Account. Your "team" appears there. A free
   account's team is called "Your Name (Personal Team)".
3. **Get CMake**: in Terminal, `brew install cmake`. Check with `cmake --version` (3.24 or newer).
4. **Get the code** (the branch with this file on it), then in Terminal go into the folder:
   ```
   cd apotheca
   ```
5. **Make the Xcode project.** Pick a bundle id: a name no other app uses, written backwards like a web address,
   for example `com.joshpanzarella.apotheca`. Then:
   ```
   cmake -S . -B build-ios -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_ARCHITECTURES=arm64 -DAPOTHECA_BUNDLE_ID=com.yourname.apotheca
   ```
   The first time it downloads SDL2 2.32.10 (the library that talks to the screen, the sound and the controller)
   from SDL's GitHub page. That takes a minute. It ends with `-- Build files have been written to: .../build-ios`.
6. **Open it**: `open build-ios/apotheca.xcodeproj`
7. **Pick your team.** In Xcode's left column click the blue `apotheca` project icon, then the `Apotheca` target,
   then the "Signing & Capabilities" tab. Tick "Automatically manage signing" if it is not ticked, and choose your
   team. (To skip this step next time, add `-DAPOTHECA_TEAM=ABCDE12345` to step 5: the ten-letter id shown at
   developer.apple.com > Account > Membership.)
8. **Plug the phone into the Mac** with the cable (take it out of the Backbone: the Backbone uses the phone's only
   port). On the phone, tap "Trust" and enter the passcode.
9. **Turn on Developer Mode** on the phone: Settings > Privacy & Security > Developer Mode > on. The phone restarts
   and asks once more. (The switch only appears after the phone has been plugged into Xcode once.)
10. **Choose what to run**: at the top of Xcode's window, the scheme menu says `Apotheca`; next to it, pick your
    iPhone (not a simulator).
11. **Run**: the ▶ button, or Cmd-R. The first build takes a few minutes (SDL and the whole engine).
    With a free account the phone may refuse to open it the first time: Settings > General > VPN & Device
    Management > your account > Trust.
12. **Into the Backbone**: unplug the cable, put the phone in the Backbone, open Apotheca from the home screen,
    headphones into the Backbone's jack.

To build without the cable after the first time: Xcode > Window > Devices and Simulators > your phone > tick
"Connect via network". The phone and Mac must be on the same WiFi.

### Next times

- Code changed, no new files: just Run in Xcode.
- A file added or removed, or `CMakeLists.txt` / `cmake/ios.cmake` changed: run step 5's command again, then Run.
  (Xcode may say the project changed on disk: choose "Revert".)
- Starting clean: delete the `build-ios` folder and do steps 5 to 7 again.

## When it fails: what to send back

Copy the text, not a screenshot, and paste it to Claude.

| Where it failed | What to copy |
| --- | --- |
| Step 5 (CMake) | Everything in Terminal from the first `CMake Error` to the end |
| The build in Xcode | Open the Issue navigator (Cmd-5). For each red error: right-click > Copy. Paste all of them, with the file and line each names. The first error matters most |
| Signing ("requires a development team", "no profiles") | The whole message. Usually: step 7, or a bundle id someone else has taken (pick another in step 5) |
| It starts and then closes | Xcode's console: View > Debug Area > Activate Console (Shift-Cmd-C). Copy everything in it. Also `logs/crash.txt` from the Files app (below) |
| It runs but something is wrong | What you did, what you saw, and the console's text from the start (Apotheca writes what it found there: the controller, the sound, the folders) |

## The buttons

The Backbone is read by **position**, laid out as the RG40XXV's buttons (iPhone plan, section 1). The letters
printed on the Backbone do not matter.

| Backbone control | Handheld key |
| --- | --- |
| Right face button (B, or ○) | A |
| Bottom face button (A, or ✕) | B |
| Top face button (Y, or △) | X |
| Left face button (X, or □) | Y |
| D-pad | D-pad |
| Left stick | the stick |
| Left stick pressed in | L3 (MASTER from any screen) |
| Right stick pressed in | R3 |
| L1, R1 (the bumpers) | L1, R1 |
| L2, R2 (the triggers) | L2, R2: a pull past half presses, under a quarter lets go |
| Menu (the right small button, ☰) | START |
| Options (the left small button, ⧉) | SEL |
| Home (Backbone logo) | not used: iOS and the Backbone app keep it |
| Screenshot button | not used: the Backbone app keeps it |

- There is no MENU button: **hold SEL** for the help card, as on a handheld whose firmware keeps MENU.
- **The four-shoulder panic** works: L1 + R1 + both triggers.
- **SEL + START does not quit** on the phone (an iOS app never closes itself). Swipe up from the bottom to leave;
  the song is saved as you leave.
- **To move a button**: edit `controls.txt` in the Files app (below). Each line is a key, then `pad` and the
  number of SDL's gamepad button by position (A 0 bottom, B 1 right, X 2 left, Y 3 top, BACK 4, GUIDE 5,
  START 6, LEFTSTICK 7, RIGHTSTICK 8, LEFTSHOULDER 9, RIGHTSHOULDER 10, DPAD UP 11, DOWN 12, LEFT 13, RIGHT 14),
  or `padaxis` and an axis (LEFTX 0, LEFTY 1, RIGHTX 2, RIGHTY 3, TRIGGERLEFT 4, TRIGGERRIGHT 5) with its way (1).
  Delete `controls.txt` to get the layout above back. SET > CONTROLS (hold A) also works: it asks for each button, as on the
  handheld, and keeps what it learns in `controls.txt`.

## Files on and off the phone

Everything you make is in the app's own folder, which the **Files** app shows: Files > Browse > On My iPhone >
Apotheca. (It appears once Apotheca has started once.)

| Folder or file | Holds |
| --- | --- |
| `songs/` | the songs and their revs |
| `samples/` | recordings (WAV); your own recordings in `samples/recorded/` |
| `presets/` | sounds made on the designer page and kits |
| `bounces/` | bounced songs (WAV, MIDI) |
| `chords/` | chord packs (JSON). The shipped ones are copied here on the first start |
| `logs/` | `crash.txt`, `sound.log`, `heartbeat`: send these when something went wrong |
| `settings.txt`, `volume.txt` | the SET page's settings |
| `controls.txt` | the buttons (above) |

Ways to move files:

- **AirDrop from the Mac**: drop a WAV on the phone in AirDrop. On the phone choose "Save to Files" (or Options >
  Save to Files), then On My iPhone > Apotheca > samples.
- **AirDrop to the Mac**: in Files, press and hold a file (a bounce, a song) > Share > AirDrop.
- **Finder, with the cable**: plug the phone in, click it in Finder's sidebar, the **Files** tab, open Apotheca.
  Drag files in and out.
- **The WiFi page** works as on the handheld while Apotheca is open in front: SET > WIFI PAGE. The phone joins
  networks itself (iOS Settings), so there are no NETWORK or HOTSPOT rows. The page's address ends in `:8080`. The
  first time, iOS asks to allow "devices on your local network": allow it. A recording or song sent while Apotheca
  is in the background does not arrive (iOS stops the program there).

## What the phone does differently (decisions, 2026-12-02)

### Where files live (`app/places.hpp`)
One answer at the start, `platform::places()`, read by `main.cpp` for every folder: songs, samples, presets,
bounces, logs, chords, controls.txt and the settings. The handheld and a desk: everything beside the program, as
before (`placesBeside`; the same paths to the letter, `ctest -R phone`). The phone (`placesApart`): the program in
its bundle (read only), the player's files in Documents, caches in Library/Caches. The first start makes the
folders, writes `samples/README.txt` as the port does, and copies the shipped chord packs, never over a file there
(`settleData`). Info.plist's `UIFileSharingEnabled` and `LSSupportsOpeningDocumentsInPlace` make Files show it.

### The controller (`ControlMap::byPosition`, `app/controls.*`, `app/input.cpp`)
controls.txt learned two new kinds, `pad` and `padaxis`: SDL's gamepad buttons and axes, which SDL numbers by
position (its A is the bottom button). On the phone's first start the map above is written to controls.txt, and
`main.cpp` then opens the controller as a gamepad, not as a raw joystick (`ControlMap::usesPad`). The raw
joystick events SDL also sends for it are not read, so nothing is pressed twice. A map the setup learns is raw as
on the handheld. iOS: SDL's MFi driver maps Menu to START, Options to BACK, Home to GUIDE
(`SDL_mfijoystick.m`); `SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS` is 0 so no pad is read by its labels.
Tested with SDL's make-believe gamepad (`testAMakeBelieveController`).

### Sent away, brought back, the sound taken (`app/app_life.hpp`)
The table at the top of `app_life.hpp` says what each piece of news does. In short: leaving saves (as the firmware's
power-off does); in the background a recording is finished, the song stopped, the sound paused, nothing drawn;
back, the sound runs and the screen is drawn again; ending and low memory save. A call or Siri stops the song (SDL
pauses and restarts its own sound queue); the headphones or the controller taken off stops the song, as a music app
does. SDL's own news is handled in SDL's event filter, at once (iOS may never give the loop another turn); the audio
session's comes as an SDL event from `app/ios/ios_platform.mm` and is read in the loop.

### The sound
- **48 kHz asked for, 384-frame blocks** (8 ms, the handheld's `kCardBlockFrames`), and a buffer of that length asked
  of the audio session. iOS decides: the log says what it gave ("audio session: ... Hz, a buffer of ... ms, out
  through ..."). SDL converts if the rate differs.
- **The category is SDL's own**: PLAYBACK (sound with the silent switch on), and PLAY AND RECORD only while a
  recording has the microphone open. Do not set `SDL_HINT_AUDIO_CATEGORY` to "playback": SDL would then never open
  the microphone. Starting and stopping a recording switches the category, which pauses the sound for a moment.
- **No background audio**: the song stops when Apotheca leaves the screen. (Playing on in the background would be
  `UIBackgroundModes audio`; not asked for.)

### What drops out on the phone
| Handheld part | On the phone |
| --- | --- |
| Power off, the idle turn-off (`power_off.hpp`) | gone: those come from our firmware's environment, which the phone has not got |
| SEL + START quit, and its help-card row | gone (`App::setQuitHere`): an iOS app does not close itself |
| HOTSPOT and NETWORK rows | not shown: the phone joins WiFi in iOS Settings (`Wifi::here()` is false) |
| The WiFi page's UPDATE and SPEED TEST | hidden and refused (`Transfer::setProgramParts`): iOS runs no program the app was sent, and no second copy of it. New builds come through Xcode or TestFlight. SPEED TEST on the phone is a later batch (the timings run inside the program) |
| TURBO, BRIGHTNESS, the stick light (`turbo.hpp`, `lights.hpp`) | not shown: they are our firmware's |
| The battery | iOS's own level (`platform::battery`, through SDL); the status bar is hidden, so the help card's is the one you see. The battery log is not kept |
| The memory guard | reads iOS's `os_proc_available_memory()`: what the app may still take before iOS ends it |
| The WiFi page | kept: it works while the app is open in front |

## The project files

| File | What it is |
| --- | --- |
| `cmake/ios.cmake` | the app target, SDL2 fetched and built, the Xcode settings, the bundle's extra files |
| `ios/Info.plist.in` | landscape only, full screen, no status bar, dark, the controller keys, the microphone and local-network questions, the Files keys, the build number (`CFBundleVersion` is BUILD N) |
| `ios/Assets.xcassets` | the app icon (a placeholder: replace `AppIcon.appiconset/icon-1024.png`, 1024 x 1024, no transparency) and the launch screen's colour |
| `app/platform.hpp/.cpp` | everything that differs by machine, in one place; `APOTHECA_PHONE` |
| `app/ios/ios_platform.mm` | the only Objective-C++: the folders, the audio session's wishes and its news |

- **SDL2 is pinned** to release 2.32.10 by URL and SHA-256 in `cmake/ios.cmake`. To move it, change both. Built
  without HIDAPI (it would ask for Bluetooth); with Metal (`SDL_HINT_RENDER_DRIVER`), landscape
  (`SDL_HINT_ORIENTATIONS`), the home bar hidden (`SDL_HINT_IOS_HIDE_HOME_INDICATOR` 1).
- **Every `app/*.cpp` is built**, as `scripts/build-handheld.sh` takes them: a new app file needs no line there.
  `app/ios/` is not in the handheld's glob and not in CMake's Linux list.
- **No tests run on the phone**. `ctest -R phone` holds the shared parts on the desk.
- **The window** is SDL's full-screen one at 640 x 480 logical, stretched, until the crisp drawing at 2.5x (the look
  half of batch 0) lands.

## Not yet checked on a Mac (the first-run list)

1. That CMake's Xcode generator configures SDL2 2.32.10 for iOS. SDL's own CI builds its CMake for iOS with Ninja, not
   Xcode; `CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY` is set so its checks need no signing.
2. That `ios_platform.mm` compiles (it was never compiled: no iOS SDK here).
3. That the app's C++ compiles with Apple's clang for iOS (it builds on Linux with GCC; the handheld build uses clang;
   a Mac desk build has worked before).
4. That the extra bundle files land (`$<TARGET_BUNDLE_DIR>` in a POST_BUILD step, before Xcode signs).
5. That Info.plist's `UILaunchScreen` with a named colour from the asset catalogue shows a dark launch screen.
6. That the Backbone One shows up as an extended gamepad with Menu, Options and both stick clicks.
7. That pulling headphones out of the Backbone's jack is a route change at all. The jack is the Backbone's own sound
   device, which stays plugged in: iOS may never hear of it. Taking the phone out of the Backbone should be heard.
8. What rate and buffer iOS gives through the Backbone (the log line).
9. The microphone question coming up on the first recording, and the first take after a "yes" (it may be silent if
   the answer came after the recording began).
10. That the WiFi page's address is the WiFi's (en0), and that the local-network question comes up.
11. The 16 Pro's speed: SPEED TEST is not on the phone yet; the help card's SOUND and CPU figures are the guide.
12. That a sound helper thread at normal priority (no realtime on iOS, `realtime.cpp`) keeps up.
