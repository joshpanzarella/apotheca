# Building for the iPhone

**PAUSED (owner, 2026-12-14): "I want to pause the development of anything related to the iPhone app! I don't really
like the way it looks on device at the moment, so I'd like to figure that out before moving forward. Please assume
that anything I ask for from now on is for the Anbernic handheld version of Apotheca!"** Nothing new is built for the
phone, and its look is not worked on, until the owner opens it again. What is here stays as it was: the phone's code
still builds and its tests still run (`ctest -R phone`), so nothing rots meanwhile.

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
   **If it says `iphoneos is not an iOS SDK`**, the Mac points at the Command Line Tools instead of Xcode (the
   owner's first try, 2026-12-04). Point it at Xcode, then check, then delete `build-ios` and run the command again:
   ```
   sudo xcode-select -s /Applications/Xcode.app/Contents/Developer
   sudo xcodebuild -runFirstLaunch
   xcrun --sdk iphoneos --show-sdk-path
   ```
   The last line prints a path ending in `iPhoneOS18.x.sdk` or newer. If it errors, the iOS part is not in Xcode yet:
   Xcode > Settings > Components > iOS.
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
| Left stick pressed in | L3 (RECORD wherever there is something to record; owner, 2026-12-05) |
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
- **SDL2 is patched for the UIScene life cycle** (`ios/sdl2-uiscene.patch`, applied by FetchContent's
  `PATCH_COMMAND`). Xcode's newer SDKs refuse to launch an app without scenes ("UIScene life cycle is required");
  SDL2 never got them, SDL3 did (commit b46e26e65). The patch backports the part that matters: a scene delegate
  `SDLUIKitSceneDelegate` that starts the program when the scene connects, windows made on that scene, and the
  orientation read from the scene, not the status bar. The app's life (background, foreground) still comes from
  SDL2's UIApplication notifications, which iOS still sends, so nothing arrives twice. `ios/Info.plist.in` names the
  delegate in `UIApplicationSceneManifest`. Moving SDL means re-making the patch (`diff -ruN a/src b/src`).
  Checked by CI's Simulator launch only; not yet on a phone.
- **Every `app/*.cpp` is built**, as `scripts/build-handheld.sh` takes them: a new app file needs no line there.
  `app/ios/` is not in the handheld's glob and not in CMake's Linux list.
- **No tests run on the phone**. `ctest -R phone` holds the shared parts on the desk.
- **The window** is SDL's full-screen one at 640 x 480 logical, stretched, until the crisp drawing at 2.5x (the look
  half of batch 0) lands.

## Built on GitHub (CI)

`.github/workflows/ios.yml` builds the app on GitHub's own Macs on every push to main that touches the code: the same
CMake command as step 5 above, then `xcodebuild` unsigned for the phone (`iphoneos`) and the Simulator, then it checks
the bundle holds the program, `Info.plist`, the lettering, the chord packs (19) and the licences. **Green since
2026-12-03**, so the first build on the owner's Mac should configure and compile as it does there. Its first run found
one real fault (fixed): the packs and licences were copied by a POST_BUILD step to a literal
`Release${EFFECTIVE_PLATFORM_NAME}` folder beside the app; they are now the target's resources. Still not checked by
it: signing, running, the controller, the sound, the screen. Results: the repo's Actions tab, or
`gh api repos/joshpanzarella/apotheca/actions/runs`.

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

---

# The iPhone: the look

The plan: `docs/plans/iphone-plan.md`. The owner's calls (2026-12-02): layout **B** (the handheld's screen at 2.5x
and a side panel in the extra width; C, two screens, later as a setting), 12 tracks, TestFlight first.

## The look (phone only)

**The phone is the refined older sibling; the handheld is limited on purpose** (owner, 2026-12-03: "make
everything look and feel like hardware ... more textured, make the gestures feel more real"). So:

- **The handheld's look is settled and does not change.** The phone's richer look draws only when the frame has a
  panel (`CanvasFrame::panel`); the handheld's frame draws `screen()` and nothing else, and every still stays the
  same to the pixel.
- **On the phone, the canvas round the screen is hardware**: a material faceplate, a bezel, screws, lamps that
  glow, parts that move. The 640 x 480 screen inside it is drawn as everywhere (at 2.5x).
- **Touch on the panel moves like parts**: a switch is held, then pushed (a tap never throws it); a fader's cap
  never jumps to the finger; only a button acts on a tap.
- It still keeps the house's rules: the theme's ten names (a material is grain times a name), text checked at
  XL, the layout, the Backbone's buttons as they are, and no VCV Rack code (the Shapetaker art is licensed).

The plan, the gestures' standards and the mockups: `docs/plans/iphone-hardware-look.md`.

## The look

Built on the desk (batch 0, the shared half). Nothing of it has been seen on a phone yet: only the desk's stills.

### Drawing at a scale (`app/draw_scale.hpp`)

The screens keep their 640 x 480 numbers. The few calls that put pixels down go through `scaled::`: `fillRect`,
`fillRects`, `drawRect`, `line` (and `ui::fill` / `ui::outline` call them); the letters scale in `text.cpp`.
`scaled::gPlace` says where the drawing goes: its scale and where its (0, 0) is in real pixels. main.cpp sets it
between the parts of a frame (the screen, then the panel).

- **At scale 1 with no move every call is SDL's own call**, with the same numbers. The handheld, the port, every
  still and every test draw what they drew before. Checked three ways: (1) all 402 stills of `tests/stills.hpp` were
  drawn in-process, with the engine rendered on the drawing thread so they are the same every run, by the old
  library and the new one, at LARGE in BROWN, XL in LATTE and SMALL in SOLARIZED: all 1206 the same to the pixel
  but the SET page's BUILD number (the old copy had no git); (2) `phone_test` draws 13 screens at scale 1 MOVED
  (through the scaled path) and holds each to the plain picture moved; (3) the full suite.
- **Why not `SDL_RenderSetScale`** (tried on this desk, SDL 2.30, the software renderer): it cuts a scaled box's x
  and its width each to a whole number, so six 1-wide boxes side by side at 2.5 come out `####.####.####.`, a seam
  every fifth pixel; and a slanted line is drawn as one 2 x 2 box a logical pixel, broken stairs with gaps.
- **An edge goes to floor(edge x scale + 0.5)**: a box covers the real pixels between its two edges, so boxes side
  by side meet with no seam and no overlap (a shade laid over its neighbours never doubles). A 16 wide box is 40.
- **A thin line (1 wide, a fill or a line along an axis) is 3 pixels at 2.5x** wherever it falls (`thinPixels`, the
  scale rounded up). By its edges it would be 2 or 3 by turns, and a grid's lines would not match. 3, not 2: a thin
  line never comes out thinner than the space between its two edges, so shapes built of lines side by side (the top
  bar's arrows, the play mark) close with no gap; at 2 they would show stripes. And 3 keeps the weight of the letters
  beside it (the face's strokes come out 3 to 4 real pixels). On the 16 Pro 3 pixels are 0.17 mm; the handheld's one
  pixel is 0.13 mm.
- **A slanted line** (the scopes, waves, the dials' needles, icons) is drawn at the real pixels, from the middle of
  its first logical pixel to the middle of its last, 3 thick: one smooth stroke with feathered edges (moved at scale
  1, 3 SDL lines: stairs, as before). See "Every graphic sharp" below.
- **Two of SDL's own habits are kept** so the moved picture matches: a fill of width or height 0 or less draws a
  hairline (a meter at nothing shows one on the handheld), and a line of no length draws nothing (the top bar's
  arrows' tips).
- **The letters are made at their size times the scale** (`Font::load(..., scale)`, `Fonts::scale`): the sheet
  doubles from 512 x 256 until they fit. Where a letter sits and its sheet are real
  pixels; how far the pen moves is logical, so every width a screen measures is the same at any scale (within a
  quarter of a pixel over a line: `phone_test`). The 1's flag (this face's 1 is a bare stroke) is drawn as the
  handheld's: n logical pixels down to the left from the top of the stem, as thick as the stem.
- Everything slanted or curved is drawn at the real pixels (the dials, next section), and the small marks, the
  dashes, the meters and the level bars at real sizes: "Every graphic sharp" below.

### The knobs' art (`app/knob_art.hpp`, `app/smooth_draw.hpp`)

The owner's ask (2026-12-03): "make the controls look sharper and closer to the VCV rack ones on the iPhone app".
**Above scale 1 every dial (`drawDial`: FX's dials and the synths' macros) is drawn at the real pixels with the
owner's Shapetaker knob art in it. At scale 1 nothing of it runs**: the handheld's dial is the pixel-built one it was
(`drawDial` takes the old path unless `scaled::gPlace.scale > 1`; `knobart_test` holds that no art is read or drawn
and no smooth shape is drawn at scale 1, plain or moved).

- **The art** (`assets/knobs/`, its README): the house knob (`ShapetakerKnobVintage*`) on an ordinary dial, the
  vintage attenuverter on a dial turned from the middle (a macro). Three layers stacked as Shapetaker's SvgKnob
  stacks them: the body still, the turning layer turned about its middle with `SDL_RenderCopyExF`, the cap still on
  top. Its angles are Shapetaker's: the house knob +-0.83 pi (+-149.4 degrees from the top), the attenuverter +-0.75 pi.
  **No screen has a single large control**, so the Davies 1900H (the big one) was not brought over.
- **The PNGs are made on the desk and committed** (`scripts/make-knob-art.py`, cairosvg; the iOS build cannot run
  it), 64, 128 and 256 square; the app takes the smallest at least as big as it draws (`knobArtSize`), so the GPU never
  shrinks one by more than two. At 2.5x an FX dial's knob is 110 real pixels (the 128s), a macro's 82 or 62.
- **As Rack draws them, not as a browser does**: Rack 2.6 fills a gradient with one flat colour, its last stop
  (Shapetaker's `docs/dev/panels.md`, measured); the script does the same, leaves out the house cap's four rings
  whose arcs are written off centre (two grey lobes in a browser, not on screen in Rack) and clips each layer to the
  knob's circle.
- **Read once**, the first time a dial is drawn above scale 1, with `stb_image` (`third_party/`, PNG only) into
  textures with linear scaling. The `KnobArt` belongs to whoever owns the renderer (main.cpp makes it beside the
  letters and lets it go before the renderer); `gKnobArt` points at it. With none (a test's renderer), a dial at a
  scale draws a smooth face and pointer in the theme's colours instead.
- **Apotheca's own marks stay, in the theme's colours, smooth**: the value's ring (lit to the value, the rest in the
  line colour; a macro lit from the top), NEON's glow, VINTAGE's engraved scale, the macro's detent, a choice's dots
  and a MOD's brass tick. They go round the **art's** sweep (`knobScreenAngle`), so the lit end and the knob's
  pointer agree; on the handheld they keep the 270-degree sweep (`kDialFrom`, `kDialSweep`). The value's words, the
  automation's purple and the cursor's box are drawn by the screens as before.
- **Smooth shapes** (`smooth::arc`, `stroke`, `disc`): triangles through `SDL_RenderGeometry`, each edge feathered
  over one real pixel (alpha 0 to full), the renderer's blend mode put back after. The arc has a slice every 2 real
  pixels round its outside.
- **The light themes**: the knobs stay dark, as a black knob on a cream panel; they read (seen on LATTE and
  SOLARIZED). No light variant was made.
- **The iOS bundle**: the PNGs go to the bundle's `knobs/` (cmake/ios.cmake), with Xcode's PNG squeeze off (it
  would write Apple's CgBI form; stb reads that too, as a second guard). The CI checks 18 are there.
- **Seen only on the desk** (`--phone` stills on the software and OpenGL renderers); not on a phone's Metal yet.

### Every graphic sharp (batches 1 to 8 of `docs/plans/iphone-sharp-drawing.md`, 2026-12-03 and 04)

The owner's rule (2026-12-03): "I don't think any graphic should be pixelated on the iPhone version." **Above scale 1
the lines, icons, scopes, curves, row-built shapes and waveforms are drawn at the real pixels with smooth edges; at
scale 1 every one takes its old path**, the same to the pixel. `scaled::sharp()` (scale above 1) is the one test.

- **The shapes** (`app/smooth_draw.*`): `polyline` (float points, one strip with mitred corners; a corner sharper than
  `kMitreMost` gets square ends instead of a spike; first point = last closes it; `cap` runs an open end on),
  `polygon`, `roundRect`, `band` (the area between two lines, for waveforms). **One set of buffers, kept**: no shape
  allocates once warm (`sharp_test`). Every edge is feathered over one real pixel (`kFeather`, half each side).
  **One strip a line**, so a see-through line is one shade: no pixel is covered twice where pieces meet.
- **Slanted lines** (`scaled::line`): one smooth stroke a thin line wide (3 real pixels at 2.5 across its run) from
  the middle of its first 1x pixel to the middle of its last, its ends half a pixel on. `scaled::polyline` is the same
  for many points, a 1x line per piece at scale 1.
- **Icons**: one stroke a piece, **2 wide** (`kIconStrokeW`, the two 1x passes' weight), in one pass; faded, they are
  one shade. The icon table did not change.
- **Scopes** (the strip and SIGNAL's box): one line through every sample's own height, not each rounded to a 1x
  pixel. **FX's curves and the MOD tab's LFO**: a point every real pixel across, at the curve's own height (`kCurveW`
  2 wide); what is under a curve is a `band`; NEON's afterglow a polyline under it. **VINTAGE's dotted grid**: square
  dots a thin line wide, at one pitch of whole real pixels (`kVintagePitch` 3 logical = 8 at 2.5), all one size.
- **Row-built shapes** (batch 4): each is the polygon its rows' outline makes, the same place and size (to the
  corners of its steps): the top bar's arrows and play mark, the hint keys' arrows, the die (`kDieCorner` 2, five
  round pips), the kit's arrows, SONG's AT END arrowhead, the roll's glide corner and ACID accent, the slices' reverse
  arrow, the pads' marks (disc, ring, diamonds, triangle, star; the two boxes are square already).
- **Waveforms** (batch 5, `app/wave_outline.hpp`): the peaks as smooth bands, a point every real pixel across,
  mirrored about the middle; a run of one colour is one band, and two runs meet at the same x, so **no dark seam**
  where the 1x bars' widths round down. Used by `ui::wavePicture`, the kit's lanes, the slices and CLOUD.
- **The open questions, the defaults taken** (each in one constant, the owner's to change):
  - the small square markers (an effect's set point, the envelope's 5 x 5 dot) **stay square**: sharp already;
  - a waveform **interpolates the 512 peaks** (`kWaveBetween = WaveBetween::Interpolated`; `Held` keeps each peak
    flat across its share, the 1x outline);
  - the scale **stays 2.5**.
- **Scale 1 proof (batches 6 to 8)**: the same, main at d9dd982 against the branch, 415 views at each of the three
  settings, the build number held the same: every hash the same, `help-nomenu` included (the same disk both runs).
- **The five that went unseen** (batches 1 to 5's surviving mutants: the MOD LFO, the scope strip, the SIGNAL box,
  the envelope's lines, MORPH's wave) each have a picture test in `sharp_test` that reads that shape's own box in its
  view at 2.5 (`lineInk`): how many of the line's pixels are part lit against fully lit, and how many columns start
  with a hard pixel. The old path's level pieces are boxes on whole pixels; the smooth line is feathered all along.
- **Scale 1 proof (batches 1 to 5)**: every view of `tests/stills.hpp` drawn in process at scale 1 by c7527ae and by this code, with
  the engine on the drawing thread and `SDL_GetTicks` held to the frames' clock (FX's live picture reads it while
  playing, so without that the FX views differ run to run), at LARGE/BROWN, XL/LATTE and SMALL/SOLARIZED: the same to
  the pixel. `sharp_test views` holds that no smooth shape is drawn at scale 1, plain or moved, on every view.
- **The handheld (SDL 2.0.10)**: the geometry calls are behind `SDL_VERSION_ATLEAST(2, 0, 18)`; there the smooth
  shapes draw nothing, and the handheld never draws above scale 1.
- **Small marks** (batch 6, `scaled::rectFor`): above scale 1 a side of 2 to `kMarkMost` (4) logical keeps its own
  size, `ceil(side x scale)`, from its left or top edge, so a row of equal marks is one size: the drum grid's START
  marks were 7 and 8 pixels by turns and are all 8. It never leaves a seam with a box that starts at its right edge,
  and covers at most one pixel of it (`phone_test`'s seam check says so; past `kMarkMost` boxes still meet exactly).
  At 2.5 only a 3 changes (2 and 4 are whole already); on another phone's scale (batch 7) 2 and 4 can too.
- **Marks at a pitch** (`scaled::fillAtPitch`, `ui::fillAtPitch`): above scale 1 they step by whole real pixels
  (`pitchPixels`: 3 logical is 8), every one the same size, as many as fit in the span the 1x run covers, centred in
  it (a whole pitch runs a little long, so a display box's scan lines are 27 where the 1x ones are 29). Used by the
  display boxes' scan lines and the sampler's dashed LOOP START. **The FX pictures' meters** (COMP, DUCK, LIMITER)
  share their cells out in real pixels: every cell within a pixel of the others, every gap one size.
- **The phone's own canvas** (batch 7, `phoneFrameFor` in `phone_layout.hpp`): the iOS shell reads
  `SDL_GetRendererOutputSize` and builds the frame from it, so the canvas is the phone's drawable 1:1 and nothing is
  resampled. The 16 Pro's own size gives `phoneFrame()` to the pixel. Another phone keeps the 16 Pro's margins in
  proportion to its height and takes the biggest scale that fits, **rounded down to `kScaleStep` (0.25)** so marks
  stay regular; what is left is shared out on both sides (a 16 Pro Max is 2.5 with wider margins; a 16 is 2.25). A
  size reported upright is turned. SPEED TEST says the canvas, its scale and what it is drawn to ("the canvas (at
  start)"), so a phone's own report shows whether it is 1:1. `--phone-size WxH` draws a desk still at another
  phone's size. The phone also sets `SDL_HINT_RENDER_LINE_METHOD` to geometry (SDL 2.0.20 and on), a belt for any SDL
  line still drawn above scale 1.
- **Polish** (batch 8): **level bars** (`ui::fillSpan`: the value boxes, MOD's setting bars, the envelope page's
  bars, the drum lanes' names) end at their exact length with the end pixel part lit, so they move by parts of a
  pixel; a bar of no length is still the 1x hairline. **The 1's flag** is one smooth shape, the outline its real rows
  made, run a pixel into the stem so the two join. **SONG's drum dots** are round (`kCellDotR` 1.13 logical, the
  2 x 2 box's area), **each on the middle of the real pixel its step's own place falls in** (`smooth::dot`, 2026-12-04).
  As first built (each disc at its step's own fraction of a pixel) a dot 5.6 real pixels across came out 6 wide in one
  place and 7 in the next, each blurred to its own side: a row read as smeared. Now every dot of a row is one picture
  (`sharp_test`: `testDots` at three scales, moved and not; the twelve-track SONG's lone dots all one width; with the
  old disc they are 6 and 7). Not a 1x pixel: the place is still the step's own, to a real pixel. An empty cell stays
  blank (owner, 2026-12-04). `phone-song-dots.png`.
- **Still boxes at 1x sizes on the phone**: the drum grid's hits and their other marks (the condition corner, the
  effect marks: square, so crisp; the START and condition marks now one size), the FX screen's meter column (a whole
  logical pixel a step), the 5 x 5 markers (open question 2: square), the piano roll's notes and SONG's note lines
  (boxes, crisp). Nothing slanted or curved is left as stairs.
- **Seen only on the desk's software renderer** (`--phone` stills). It rounds a triangle's colour to thirds, so the
  faintest pixel of a feather drops and a line looks a little thinner than on a GPU; the tests allow for it. Nothing
  was seen on a phone.

### The canvas (`app/phone_layout.hpp`)

`CanvasFrame` is the canvas's size, the scale, where the screen's (0, 0) is, and the panel's place and logical size.
`handheldFrame()` is 640 x 480 with no panel; `phoneFrame(islandLeft)` the 16 Pro held sideways:

| | Real pixels | Why |
| --- | --- | --- |
| Canvas | 2622 x 1206 | the 16 Pro's screen, sideways |
| Scale | 2.5 | the owner's call: the screen 1600 x 1200, 3.5 in wide (the RG40XXV's is 3.2) |
| Screen | x 150, y 3 | 150 clear of the Dynamic Island's edge; 3 over and under |
| Gap | 10 | between the screen and the panel (4 logical) |
| Panel | x 1760, 750 x 1200 (300 x 480 logical) | ends 112 from the far edge: clear of the rounded corners |

Turned round (`--phone-right`, the island on the right) it mirrors: the panel at x 112, the screen at x 872. The
iOS shell picks one from the phone's orientation (the platform half).

**The home bar**: at 2.5x the screen is 1200 of the 1206 rows, so nothing can keep 60 pixels clear of it at the
foot; it sits over the hints bar's middle. The iOS shell should hide it (`prefersHomeIndicatorAutoHidden`, and defer
the edge gestures): with a controller in hand nothing touches there.

Only main.cpp knows the frame: `--phone` / `--phone-right` pick it; the window, the still's surface and SDL's
logical size are the canvas's; `drawFrame` (side_panel.hpp) draws a frame (on the handheld's: `app.draw` and
nothing else). No `kScreenW` in the screens changed.

### The side panel (`app/side_panel.hpp`)

Beside the screen, 300 x 480 logical, at the screen's scale, in the theme's ten colours and the app's font:

- **LEVELS**: a cell a track, four to a row (three rows hold twelve), each 68 x 53 logical: 170 x 132 real, 57 x 44
  points, Apple's size for a finger (`phone_test` holds it). In a cell: the track's number and name (SONG's short
  name where the whole one does not fit), its mixer LEVEL as a bar (a dim mark at 0 DB), and what it sounds now as
  a brass meter under it. The track up is outlined and lit in the cursor's colour; a muted one is dim. The heading
  says the track up's name and level.
- **SCOPE**: the track up's newest sound, SIGNAL's own samples (`Engine::readScope`, the 256 newest), bent as the
  screen's SIGNAL line is.
- **SONG**: scenes down, tracks across, as SONG draws them. A cell with something in it is lit (`line`), the cell
  playing purple with its scene outlined, the scene and track up outlined in the cursor's colour, the scenes'
  numbers at the left. Nine rows at twelve tracks and more with fewer parts; `firstScene` keeps the scene up and,
  while playing, the one playing in sight.

**The audio thread is not touched.** The meters are `Engine::trackPeak` (an atomic a track, written once a block);
the scope is the screen's own scope tap. Nothing new on the audio thread.

**It says so to the redraw**: a meter falls 36 dB a second from its last peak (a peak is one block of sound; it
would flicker), so it moves by itself. `SidePanel::readouts` gives each meter's height in its pixels; the redraw
compares them each pass (`Readouts::panel`, stir `kStirPanel`, only with a panel: `Redraw::watchPanel`). The scope
and the cell playing were already stirs (`kStirScope`, `kStirPlace`). `phone_test` holds the rule to the picture as
idle_test does for the screen: a drum hit by hand with the song stopped and another track up, so the meter alone
moves; every pass drawn, every pass left out shows the last picture; and without `kStirPanel` a pass goes wrong.
(It is not in idle_test's own session: that one draws the 640 x 480 screen only.)

**What it costs** (`phone_test --measure`, this desk, software drawing, the 12-track mixer): the screen 2.5 ms at
1x and 17 ms at 2.5x (the fills are 6.25 times the pixels); the panel 9 ms; its readouts 0.2 microseconds. Only
drawn when the redraw wants a picture. On the phone the drawing is SDL on Metal (the GPU), where fills cost next to
nothing: to be timed there (batch 1).

### Touch on the panel (owner, 2026-12-02)

The panel is new, so it has no handheld habits to keep: **it is touched**. The 640 x 480 screen stays the buttons'
(a finger on it is passed over). `SidePanel::handle` takes SDL's events: a finger (its 0..1 place times the canvas)
or the mouse's left button (canvas pixels: SDL's logical size scales it), so the desk can drive it; the mouse SDL
makes from a finger (`SDL_TOUCH_MOUSEID`) is passed over, or one touch would act twice. One finger at a time. Real
pixels go back to the panel's logical ones through the scale (`scaled::logicalX`). main.cpp hands it each event: one
line.

- **LEVELS are faders.** A finger down on a track's cell and moved sideways sets its LEVEL, a dB every 5 logical
  pixels (46 dB across 230: 575 real, 3.2 cm), wherever the finger goes once down, held to the mixer's -40 to +6.
  It is the mixer's own value (`Session::setMix`), so the FX MIX line and the mixer card agree. **One step of undo a
  drag** (`beginHeldUndoStep` / `endHeldUndoStep`, as the step editor's pen). **WRITE on and the song playing**, each
  dB is written into the LEVEL lane (`Session::recordMix`, as the mixer card's turn). **A double tap** (two taps,
  each moved under 4 logical, the second within 350 ms of the first) is 0 DB, its own step of undo. A single tap does
  nothing. While held the cell and the heading are brass (the house's held cursor) and the heading names that track.
- **An open automation lane is drawn by a finger.** While the step editor is open on the screen (a tap of A on a
  knob: `App::openLane`, FX's or a synth's), the panel shows that lane large: its name, the cell's bars (the one
  shown lit), the bar's sixteen steps as columns (a written step purple, as the screen draws automation, brass while
  a finger draws; an empty one a dim line at the knob's value), the cursor's step, the step playing, and the value
  under the cursor in words. A finger down on the steps draws: x is the step, y the value (the top full). Every step
  between two moves is written, the values in a line, so a quick stroke leaves no gaps; a stroke that wanders out
  keeps drawing at the room's edge; a choice's step goes to the choice under the finger. It goes through the
  editor's own write (`AutoEditor::strokeBegin / strokeTo / strokeEnd`): the engine, a frozen track refused, and
  **one step of undo a stroke**. The cursor goes with the finger. A lane closed under a stroke (a button on the
  screen) ends it.
- **Targets**: each level cell is 170 x 132 real pixels, Apple's 44 points or more both ways. The lane's steps are 17
  logical (42 real, 14 points) wide: under 44, but they are drawn through, not tapped.

**Seen only on the desk**: with the mouse and synthetic finger events (`phone_test`: a drag, its ends, undo a drag at
a time, a double tap and two slow taps, the mouse, the mouse SDL makes from a finger, a finger on the screen, WRITE;
a quick stroke's every step, its line, undo, a stroke off the edge, one from outside, the lane closed mid-stroke).
No finger has touched it on a phone.

### The gestures' rules and haptics (batch H1, 2026-12-03)

The plan's section 2 (`docs/plans/iphone-hardware-look.md`): one standard a kind. **A plain tap never changes a
switch, a fader, a knob or a selector; only a button acts on a tap, on its way down.**

- **The rules are `app/touch_gesture.hpp`, with no SDL** (`gesture_test`, built without SDL; mutation-tested, 85 mutants
  killed, none survived): `SwitchGesture`, `FaderGesture`, `KnobGesture`, `SelectorGesture`, `ButtonGesture`. Each is fed
  Down, Move (a switch also `tick`, the time passing with the finger still) and Up, in the panel's LOGICAL pixels and
  ms, and gives back what changed and its **cues** (`Grab`, `Detent`, `Throw`, `EndStop`, `Press`, `Release`). Each Move
  is told the value as it stands, so a button that changes it mid-hold is taken and the drag carries on from there.
- **The fader's drag moved into `FaderGesture`**, as built but for one thing: the cap **holds at 0 DB for
  `kFaderDetentHold` (3 logical) more travel**, the plan's detent. So a drag across 0 DB is 3 logical longer
  (`phone_test`'s second drag: 9 dB, not 10). Felt: the grab, 0 DB landed on or crossed, a bump at -40 and +6.
- **Only the fader is on the panel so far.** The switch, knob, selector and button rules wait for their parts
  (batch H5: which switches is the owner's open question 2).
- **The numbers still open** (question 5) are the plan's defaults, each one constant in the header: a switch held
  `kSwitchHoldMs` 150 ms, thrown at `kSwitchThrowPoints` 12 points (the lever's middle); a selector's stop
  `kSelectorStopPoints` 24 points; a knob's sweep 200 points, a quarter as fast past 40 points sideways. A point is
  1.2 logical (`gesture::points`: 3 real a point on the 16 Pro, 2.5 real a logical pixel).
- **Haptics: `platform::feel(Feel)`** (and `feelSoon()` on every finger down: UIKit's `prepare`). On the phone UIKit's
  feedback generators (`ios_platform.mm`): a selection tick for a detent, light impact for a grab and a press, soft for
  a release, rigid for a throw, medium for an end stop. **Nothing on the handheld or a desk**; there it only counts them
  (`platform::felt`, for the tests). Called from the panel's touch on the main thread, never the audio thread. At most
  one detent each 25 ms (`gesture::FeelPacer`). On always for now (open question 8); iOS's System Haptics switch turns
  them off. **Not felt: nothing here has been on a phone.**
- `--finger X,Y,X2,Y2,MS`: the finger held still MS ms before it moves (to show a held switch, once there is one).

### Motion (batch H2, 2026-12-03)

The plan's section 4. **`app/motion.hpp`, with no SDL** (`motion_test`; 22 mutants killed, 2 survive and are
equivalent: `>=` for `>` where the step equals the distance left, and `target >= at` where they are already equal):

- **`Motor`**: a fader's cap moved by anything but the finger (a button, the mixer card, undo, automation playing).
  One speed (`kMotorTopSpeed`, 4 throws a second), braking by the distance left (`kMotorBrakeSeconds` 20 ms) but
  never under `kMotorLeastSpeed`, so it **lands exactly and never overshoots**, at any pass length; **the first value
  seen is adopted, not travelled to**. The whole throw 278 ms, a tenth 53 (the plan's 280 and 50). Written fresh from
  the owner's motorised fader rules (shapetaker `docs/dev/widgets.md`), not copied (open question 10).
- **`Ease`**: from where it is toward a target at a pace each way, never jumping, so turned round mid-way it carries on
  (a lamp under fast changes holds its light). The paces are named: a lamp 35 ms up and 180 down, a switch's snap 40
  and spring back 80, a cap's lift 60, a button's rise 50, a selector's turn 60.
- **On the panel now: each LEVEL's cap** (`SidePanel::level_`, stepped in `update`). Under a finger it goes where the
  finger takes it (`jump`); a double tap's 0 DB, the mixer card or undo send it travelling. The rest (lamps, the
  lift, switches, buttons, selectors) wait for their parts (H4, H5).
- **It says so to the redraw**: `SidePanel::motionReadouts` gives each cap's lit pixels (none while a lane is open:
  the levels are not drawn), and the redraw compares them (**`kStirMotion`**, the next free bit). `phone_test` holds
  it to the picture as it does the meters: a level moved as a button would, no event, another track up; every pass the
  program would leave out shows the last picture, and without `kStirMotion` a pass goes wrong. It is in `phone_test`,
  not `idle_test`, because idle_test draws the 640 x 480 screen alone (the meters' rule is held the same way).

### The faceplate (batch H3, 2026-12-03)

**Material A, the owner's call (2026-12-03): the Shapetaker leather and brass.** `app/faceplate.hpp`. On a frame with
a panel above scale 1 the canvas round the screen is no longer cleared to `bg`: it is a faceplate.

- **The leather**: `assets/faceplate/leather_grain.png`, a grey crop of the owner's leather (its README; made by
  `scripts/make-faceplate-art.py`), 1311 x 603, scaled up with bilinear filtering. **A material is grain times a
  name**: a dark theme's leather is `bg` toward `panel` (30%) times the grain; a light theme's is `bg` toward `line`
  (25%), its grain softened to 18% (`kLightGrainSoftened`), so LATTE gets pale leather. Light from the upper left,
  +-12% across the canvas (`kLeatherLight`), the same whichever way the phone is turned.
- **The bezel**: 18 real pixels each side of the screen (`kBezelSide`), in bands from the outside in: the rim in its own
  shadow (`brass` x 0.55), `brass`, a bright bevel (`brass` toward the theme's lightest name), darker `brass`, then a
  3-pixel lip of the theme's darkest name the screen sits in. Over and under it is the lip alone: the screen is 1200 of
  the 1206 rows (a whole bezel needs a smaller scale: open question 7, kept at 2.5x). On the panel's side it covers the
  10-pixel gap and 8 of the panel's 20-pixel inset, where the panel draws nothing. Its shadow falls down and right.
- **Screws**: four brass slotted screws (`kScrewRadius` 17), each slot at its own angle, a highlight toward the light,
  a soft shadow down and right. Two 70 from the island's edge, two in the middle of the far margin, at y 230 and 976:
  clear of the rounded corners and the island (`phone_test` holds both ways round). **Drawn in code, not from art**: the
  Shapetaker art the owner licensed has no screw (Rack's own screws are Rack's).
- **The printed words**: LEVELS, SCOPE, SONG (LANE while a lane is open) and their rules are printed on the faceplate
  in `SidePanel::legendColour()` (`text` a quarter toward `brass`: printed cream), and the panel leaves them out and
  fills no background (`draw(..., printed)`), so the leather shows round its parts. **Words that change** (the track
  and its level, SCENE 1 OF 3) are drawn by the panel as before: their windows are batch H4.
- **Baked once.** The material (leather, bezel, screws, shadows) is made on the CPU into a texture: **about 70 ms on this
  desk**, again only when the theme or the way round changes (to be timed on the phone). The printed words go onto a
  copy of it (a render target: SDL's software renderer and Metal both have them) when the text size or their places
  change (a lane opened, a row of level cells added): one copy and three words. Each frame: one copy of the texture.
  Where a renderer has no render targets, the words are drawn over the material each frame. `SDL_RENDER_TARGETS_RESET`
  bakes it again (main.cpp). It is 12.6 MB a texture on the GPU, two of them.
- **The handheld is untouched**: `drawFrame` takes the faceplate only on a frame with a panel; `Faceplate::draw` says no
  at scale 1 or without a panel, before anything is read (`phone_test`: nothing baked or drawn, the 640 x 480 picture
  the same as without it). The stills at scale 1 were compared before and after: the same to the pixel (the report of
  batch H3).
- **Checked**: `phone_test` (the parts' places both ways round, every theme's leather from its names, the bands, the
  screws, the shadows, the screen's pixels untouched, the words printed, when it bakes again); light theme (LATTE) and
  XL seen in the stills. **Seen only on the desk** (the software renderer), not on a phone's Metal.

### The panel's parts dressed (batch H4, 2026-12-03)

The plan's section 1.1, on the faceplate. **Every part is drawn at the phone's own pixels** (owner, 2026-12-03:
"I don't think any graphic should be pixelated on the iPhone version"): smooth shapes through `SDL_RenderGeometry`
(`smooth::roundRect`, `roundFrame`, `glow`, `polyline`, beside H0's `disc`, `stroke`, `arc`), each edge feathered over
one real pixel; nothing built from 1x pixels made bigger. The places of the parts did not move.

- **A level cell**: a plate with round corners; on the track up its edge is a **light pipe** (`teal`, its light spilling
  a little past it), brass while a finger holds it. The name is on **label tape** (`text`-or-`bg`, whichever is lighter,
  a little toward `brass`; the words in the darkest name), in the fixed set's letters: a tight row, the same at XL. The
  **fader** is a dark slot with the 0 DB mark printed over it, the level lit along it, and a **bakelite cap with a brass
  line**; held, the cap **lifts** (60 ms, `kLiftMs`): it moves toward the light and its shadow grows. Under it, **twelve
  lenses** (`SidePanel::kLenses`) are the meter: dark glass in `brass` unlit, the last one `stop`; lit, the lens and a
  glow, each lens lighting in eight steps (`lensesLit`, `lensLight`).
- **The scope's window**: a brass rim with a bevel, dark glass (`bg` toward the darkest name), a faint graticule in
  `line`, the trace with a phosphor's glow (a wide faint line under the thin one, plain alpha: it screens, never adds).
- **The SONG map**: a lens a cell: dark glass empty, warm (`line` toward `brass`) with something in it, `purple` with a
  glow on the one playing; the scene playing and the cursor's cell ringed (`purple`, `teal`).
- **Readout windows**: the words that change (the track and its level, the scope's track, SCENE 1 OF 3) sit in small
  windows of recessed glass with a brass rim, right of the printed word.
- **Light themes**: the glass of a window or the scope is `bg` a tenth toward the darkest name (on a dark theme a third),
  so `text` reads in it on both (seen on LATTE).
- **It says so to the redraw**: the meters' readouts are the lenses as lit; the motion readouts are each cap's place and
  its lift. `phone_test` holds the lift as it holds the motor: a finger down and held, every pass left out the last
  picture, and without `kStirMotion` a pass goes wrong.
- **No hard staircase** (`phone_test`, `testDressed`): a disc and a round corner drawn at 2.5x, and a meter's lens on
  the panel as drawn, have a pixel between the part and what is under it on their rows' ends; the same disc built of
  1x boxes made bigger has a hard step on every row. (The desk's software renderer drops the faintest pixel of a feather
  on a few rows of a shape's right side, its fill rule between triangles; the check allows one row in four.)
- The open lane (a tap of A on a knob) is still drawn in plain boxes: square, so not stepped, but not dressed yet.

### The panel's controls (batch H5, 2026-12-03)

The owner's four (plan section 6, 2026-12-03). **Each does what the keys do, through the keys' own path**; nothing in
undo that the keys leave out of it, and the screen behaves as it does with the keys. Built on `touch_gesture.hpp`'s
rules; every cue is felt (`platform::feel`, the app thread). Drawn with the smooth shapes, at the phone's pixels.

| Control | Gesture | What it calls (the keys' path) |
| --- | --- | --- |
| **PLAY / STOP**, a button with travel and a `purple` lamp (the song playing) | acts on the way down; held while the finger is | **START itself**: `SidePanel::takeKey` → `pressPanelKeys` → `Input::touchKey(Start)` → `App::onButton`, the controller's own path in `main.cpp`. So SONG plays from its cursor, PADS' hold of START arms RECORD, a name being typed is kept, SEL + PLAY is SEL + START. START already held on the controller: PLAY presses nothing more. |
| **WRITE**, a toggle with a red lamp (`stop`) | held `kSwitchHoldMs` (150), then pushed up (on) or down (off) past `kSwitchThrowPoints`; a tap or a swipe: nothing; let go short of the middle it springs back | `App::toggleWrite()`, which SEL + X now calls too: its line (WRITE ON: MOVES ARE RECORDED / WRITE OFF), not in undo, refused in a panic |
| **MUTE**, a toggle under each LEVEL, its red lamp lit when muted | the same as WRITE; up the track sounds | `Session::setMuted`, SONG's Y's own: QUEUED MUTES wait for the bar line as Y's do; not in undo |
| **The SCOPE's source**, a bar selector (brass bar, the owner's black dot behind its tip) | up or down, a stop every `kSelectorStopPoints`; a click a stop, a bump past an end; a tap: nothing | the panel's own: **no key had a master or input scope**, so this is the one new thing. TRACK is the engine's scope (SIGNAL's samples, as before); MASTER is `ScopeRing` written by `main.cpp`'s audio callback after `Engine::render` (no lock, no allocation; only when the panel is on); INPUT is `Session`'s ring, fed where the input is handed to the recorder, so it shows only while a recording is open (WAITING or RECORDING) and otherwise says INPUT  NOT OPEN over a flat line. Not saved, not in undo. |

- **Where**: a strip at the panel's foot (`kStripH` 56), PLAY, WRITE and the selector in thirds; each LEVEL cell grew
  from 53 to 61 (`kFaderRowH` 64) and its foot (`kMuteH` 24, 20 points) is the mute. The fader keeps 37 (31 points).
  Twelve tracks fit, a mute under every fader. **What it cost**: the SONG map shows 4 scenes at nine to twelve tracks
  (it showed 9), 8 or more up to eight; it follows the scene up (`firstScene`). An open lane ends above the strip.
- **A mute's room is under Apple's 44 points** (20 tall): it is a hold, not a tap, so a near miss does nothing, but it
  is an open question for the owner.
- A key that throws a switch while a finger holds it (SEL + X, Y): the switch adopts it and carries on.
- **Motion** (`motion::Travel`, new): a lever snaps over in 40 ms, springs back in 80, PLAY's cap rises in 50, the
  selector's bar turns a stop in 60; the lamps warm and fade as an incandescent's (35 / 180). All in the motion
  readouts (`SidePanel::motionTail`, drawn whether a lane is open or not), and a switch in hand wears a brass ring
  from the moment it is grabbed, with no event: the redraw is told. `phone_test` holds three sessions to the picture:
  WRITE thrown by its key, WRITE held and thrown by a finger, the selector turned; each goes wrong without
  `kStirMotion`. A source other than TRACK puts its samples in the panel's readouts.
- **A clock behind the touch** (a still's clock is behind SDL's, which stamps the touch): `gesture::since` counts it as
  no time. Before, a switch was "held" at once there (a wrap to 49 days).
- **The printed words**: PLAY, WRITE (ON at its lever's top), SCOPE and the selector's stops (TRACK, MASTER, INPUT in a
  column right of it, a tick at each) are on the faceplate; MUTE is drawn beside a mute where the cell has room (at
  four to a row it has not: the lamp says it).
- Not seen on a phone, not felt: the haptics, the hold time and the throw distance are the desk's numbers.

### The screen's own texture and the glass (batch H6, 2026-12-04)

**The screen is drawn into a texture of its own and drawn again only when its redraw wants it; every frame is then
the faceplate's copy, one copy of the screen, and the panel.** `app/screen_texture.hpp` (`ScreenTexture`,
`gScreenTexture`, owned with the renderer in main.cpp as the faceplate is). Phone only: a frame with a panel above
scale 1.

- **The redraw's second answer**: `Redraw::screenWanted()` is `wanted()`'s rule ("after", "margin" and "first"
  included) with the panel's own stirs left out (`Redraw::kPanelOnly`: `kStirPanel` and `kStirMotion`, the meters and
  the moving parts, which the screen does not show). So a pass where only a meter falls, a cap travels or a lamp fades
  draws the frame with the screen kept. Never true when `wanted()` was false; with no panel (the handheld) always what
  `wanted()` was. Anything else (a button, a finger on the panel, the song playing, a stir of the screen's) draws the
  screen too: a finger on a fader still redraws it, because the LEVEL it moves is on the screen as well (the mixer card,
  FX's MIX line).
- **`drawFrame(..., screenFresh)`**: main.cpp passes `screenWanted()` (a still, `--smoke` and `--draw-every-frame`
  always draw it whole; the controls setup, the text-size, theme and hot-spot passes too, through the default `true`).
  On the handheld's frame the flag is never read: `drawFrame` is `screen()` and nothing else.
- **What lies under the screen**: before the screen is drawn into the texture, the faceplate's own pixels under it are
  copied in (`Faceplate::texture()`), or the theme's background without one, so the screen drawn there is the screen
  drawn straight onto the canvas. `phone_test` holds it with the glass off: every pixel of the canvas the same both
  ways.
- **Drawn again though not asked** when the texture is new or lost (`SDL_RENDER_TARGETS_RESET`: main.cpp calls
  `forget()`), the theme or the screen's size changed, or the glass was turned off or on. Where a renderer has no
  render targets, the screen is drawn straight every frame and the glass laid over it (SDL's software renderer and
  Metal have them).
- **The glass** (the plan's 1.1, as mocked in `hw-mocks/mock.py`'s `finish`): a shade in from the left edge (30% of the
  way to the theme's darkest name at the edge, 1/e at 5.6 logical: 14 real) and the top (20%, 4 logical: 10 real),
  where the bezel would shadow it, the light being upper left; and a faint diagonal sheen (3.15% toward the lightest
  name, on the line u 0.9 + v 0.6 = 0.35, fading out 0.18 either side). The two are baked once on the CPU into one
  see-through texture (`glass::bake`: plain alpha, the shade then the sheen as one colour), again only when the theme
  or the size changes, and laid over the screen **inside its texture**, once each time the screen is drawn: a frame
  carries no extra copy for it. Every number is one constant in `glass::` (open question 6: as mocked, fainter, or
  none). Seen on BROWN and LATTE at LARGE (`phone-glass.png`, `phone-glass-corner.png`); at XL the leftmost letters
  sit 2 logical in, under about a fifth of the shade.
- **What it costs on the desk** (`phone_test --measure`, the 12-track mixer, the software renderer, a desk shared
  with other builds, load 15 to 19, three runs): a whole frame 46 ms with the screen drawn straight (as before H6),
  45 to 50 ms drawn into its texture with the glass, **32 to 34 ms with the screen kept** (the panel alone; the panel
  itself is 30 to 32 ms of it on this busy desk). So a pass that only the panel needs saves the screen's drawing
  (10 ms at 2.5x here) and more. `docs/dev/measured.md`. **Not timed on a phone**: there the drawing is Metal's, where
  the screen's fills and the copies cost far less; SPEED TEST does not time a frame yet.
- **The pass rate did not change**: main.cpp still goes round every 16 ms, so on the phone the panel moves at 60 frames
  a second, now without the screen's drawing. 120 Hz (ProMotion) needs an 8 ms pass while only the panel moves: not
  done (an open question; App::update and the held keys' paces are timed by the clock, so it should be safe, but it is
  not tried).
- **Checked**: `phone_test` (`testGlass`: the sums, the baked colour laid over four colours in BROWN and LATTE within 2;
  `testScreenTexture`: nothing on the handheld's frame, the texture path the straight picture to the pixel without the
  glass, the glass laid exactly (within 3: the desk's renderer blends by 256ths) and nothing outside the screen
  touched, a kept screen the last picture even after the screen moved, drawn again when forgotten, on a new theme,
  at another phone's size; `testScreenWanted`: the panel's meter alone keeps the screen, a press draws it, its "after"
  and its margin, "first", the handheld's answer the frame's; `testScreenKept`: a session of meters and presses
  drawn as main.cpp draws it is the whole canvas drawn afresh on every frame, and without the press's stir it goes
  wrong). The handheld: 417 views at LARGE/BROWN, XL/LATTE and SMALL/SOLARIZED drawn in process through
  `drawFrame(handheldFrame())` by main (ad41d05) and by this code: all 1251 the same to the pixel.

### The stills

`--phone` (or `--phone-right`) with any `--view`: a 2622 x 1206 still. Kept in `docs/plans/iphone/`:
`phone-ptrn.png` (the drum grid), `phone-song-latte.png` (SONG on LATTE, a light theme), `phone-fx-xl.png`
(FX at XL), `phone-mixer-12.png` (twelve tracks: the panel at its fullest), `phone-fader.png` (a finger dragging
track 2's LEVEL, held mid-drag: `--view song --phone --finger 2042,138,2142,138`), `phone-lane.png` (the step editor
open on Phazed's TONE, a finger mid-stroke drawing it: `--view auto-lane --phone --finger 1901,378,2326,953`).
`--finger X,Y,X2,Y2` puts a finger down at X,Y (real pixels) on the first pass, moves it to X2,Y2 on the next, and
holds it there. Batch H6: `phone-glass.png` (`--view song --phone`: the glass over the screen), `phone-glass-corner.png`
(its top left at 3x, before and after) and `phone-song-dots.png` (SONG's drum dots on twelve tracks at 6x, before and
after: every dot one picture).
