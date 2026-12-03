# Apotheca on the iPhone: the plan

Planned 2026-12-02. Owner: "I want to make the iPhone version more powerful. Especially from a DSP perspective ...
determine how it will look on the iPhone since the visual aspect of the RG40XXV might be the best part about it."
The phone: **iPhone 16 Pro** (USB-C, 2622 x 1206 pixels, 460 per inch, 120 Hz). Held in a clip-on controller
(**Backbone One**: it has a 3.5 mm headphone jack, so sound goes out through the controller with no
delay; the GameSir G8 Plus has none. Any controller iOS supports works for the keys).

Nothing here is built. The owner's open calls are in section 7.

## 1. What stays the same

- **One code base.** The engine, the screens, the song files, the tests. The iPhone is a second way to run them,
  like the port and the card are now.
- **The look.** The same 640 x 480 screens, the same font, the theme's ten colours, the same marks. The phone draws
  them bigger and sharper; it does not restyle them.
- **The buttons.** The controller is the handheld's keys (D-pad, A B X Y, L1 R1 L2 R2, the left stick, Menu for
  START, Options for SEL). Mapped by POSITION, not by the letter printed on the button, with a remap as
  `controls.txt` has now.
- **Songs move both ways.** A song made on the phone opens on the handheld (section 4).

## 2. How it looks

The phone's screen is 2.17:1; the handheld's is 4:3. Three ways to use the width
(pictures in `docs/plans/iphone/`, made from the app's own stills):

| | Picture | Size of the handheld screen | What the extra width does |
| --- | --- | --- | --- |
| A. One screen, big | `mock-a.png` | 2.5x: 3.5 in wide (the RG40XXV's is 3.2) | nothing: black sides |
| **B. One screen + a side panel** | `mock-b.png` | 2.5x, the same | a panel beside it: levels, a scope, the song's map |
| C. Two screens | `mock-c.png` | 1.85x: 2.6 in wide (80%) | a second full screen you choose (SONG while on PTRN) |

**Recommended: B first, C as a setting later.** B keeps the screen the size the owner knows and adds what is
otherwise a tab away. C is the same drawing code run twice, so it costs little once B works.

### Sharp, not stretched

Today the app draws at 640 x 480 and SDL stretches the picture to the window. On the phone that blurs the text.
The fix: **draw at the phone's own pixels with a scale of 2.5** (rectangles and lines times 2.5, the font made at
2.5 times its size). The screens' code keeps its 640 x 480 numbers; only the drawing helpers know the scale.
The stills and every test keep running at 1x, unchanged.

### The edges

- The **Dynamic Island** (the black pill) sits on one short edge in landscape. Nothing that matters is drawn under
  it; the layout moves away from it when the phone is turned round.
- The **home bar** at the bottom: kept clear (about 60 pixels).
- **120 Hz**: the screen redraws as now (only when something changed); the phone's own frame rate is used for the
  moving parts.

## 3. More DSP: what the phone can do that the handheld cannot

The handheld's cores are Cortex-A53s at 1.5 GHz; the 16 Pro's A18 Pro is roughly **10 times faster per core**
(an estimate from published single-core scores; SPEED TEST on the phone will measure it), with six cores and a
Neural Engine. Everything the handheld needs FREEZE for, the phone plays live.

Ranked by how much they add for the work:

### 3a. The same sounds, better (no new screens)
1. **Oversampling** (running a part of the sound at 2 to 8 times the rate, so it makes no harsh, false tones) on every
   drive, filter, FM feedback and the master's top. The single biggest step in quality.
2. **More voices and longer tails**: more polyphony per synth, UNISON up to 16, denser reverbs (more lines).
3. **No helper juggling**: every track live, FREEZE only by choice.
4. **96 kHz** as a choice (the engine is 48 kHz now).

These change the sound slightly, so the phone has its own checksums in `effects_test` (a QUALITY setting:
HANDHELD or FULL). The handheld stays at HANDHELD.

### 3b. New effects (phone only)
- **Convolution reverb**: real rooms, halls, plates and springs from recorded impulse responses.
- **Spectral effects** (working on the sound's frequencies): FREEZE a moment and hold it, BLUR, SMEAR.
- **A vocoder**: one track's sound shaped by another's (a voice through a synth).
- **Time-stretch and pitch at full quality** (`third_party/signalsmith` is already in the code).
- **Multiband dynamics** on the master: MASTER split into three bands.
- **Tape and analog filters, fully modelled**.

### 3c. New instruments (phone only)
- **A sampler that warps**: a loop follows the song's tempo without changing its pitch.
- **Resynthesis**: a recording turned into hundreds of sine waves you can play and bend.
- **PHYSIC with many more modes**, FM-6 with 16 voices, a polyphonic analog synth with modelled filters.

### 3d. The Neural Engine (Apple's chip for machine learning)
- **Stem split**: a recording pulled apart into drums, bass, voice and the rest, each a sample to use. Models such as
  Demucs are MIT-licensed; the size and speed on the phone must be measured.
- **Audio to notes**: a hummed or played line turned into PTRN notes.

### 3e. The phone itself
- **Sound out**: the Backbone's headphone jack (no delay). Bluetooth headphones add about 0.15 to 0.25 s: fine to
  hear a song, poor for playing pads or hearing with X; the app shifts what it draws by the delay iOS reports.
- **A USB-C audio interface, later**: the clip-on controller takes the phone's only USB-C port (its own port is for
  charging), so an interface needs a Bluetooth controller instead, or a hub.
- **MIDI** over USB and Bluetooth (keyboards, the Ableton Move).
- **Ableton Link**: tempo shared with other apps and devices on the WiFi.
- **Files and AirDrop** for songs, samples and bounces (the WiFi page still works while the app is open).
- Later, maybe: Apotheca as an **AUv3** (a plug-in inside other music apps), or hosting AUv3s inside Apotheca.

## 4. Songs on both devices

The handheld cannot play a phone-only effect or instrument. The rule:

- **Every id stays appended** (`files.md`): a phone-only kind has its own number, so the handheld knows what it is
  and that it cannot play it.
- **The phone freezes phone-only tracks when a song goes to the handheld** (the freeze files are 32-bit float WAVs
  already). The handheld plays the frozen sound and says PHONE ONLY on the track. The notes and settings stay in the
  song, so it goes back to the phone whole.
- A phone-only effect on the master is printed into a frozen master, or left out with a message (the owner's call).

## 5. What I can and cannot do from here

- **Here (Linux)**: everything in the shared code. The scale-aware drawing, the side panel, the file layer, the DSP
  (with its tests, checksums and mutants), the song rules. Stills of the side panel at 2.5x, as now.
- **Only on the owner's Mac**: building for iOS in Xcode, running it on the 16 Pro, TestFlight. The owner builds,
  I fix what breaks from the error text. Slower than the handheld's loop.
- **Needed from the owner**: an Apple Developer account ($99 a year), Xcode, the controller.

## 6. Batches

0. **Prep, shared, all testable here.** The drawing scale (crisp at 2.5x), the canvas width as a number not a
   constant, the side panel's area, one file interface (the iOS sandbox, the app's private folder), sound
   interruptions (a call, headphones out), buttons by position, the QUALITY setting. The handheld's stills and
   checksums do not move.
   **Done (2026-12-02, the look): the drawing scale, the canvas as a number (`CanvasFrame`), the side panel (LEVELS,
   SCOPE, SONG) and `--phone` stills; the panel TOUCHED (owner, same day): LEVELS as faders, an open automation lane
   drawn by a finger. `docs/dev/ios.md`, "The look". The platform half is another agent's.**
1. **The iOS shell.** An Xcode project from CMake, SDL2 on Metal, the controller through GameController, the audio
   session, Files. First goal: the demo song playing on the 16 Pro, with the controller.
2. **The side panel** (B): levels, scope, the song's map; which one shows on which screen.
3. **FULL quality** (3a): oversampling, voices, tails. Timed on the phone.
4. **The phone-only sounds** (3b, 3c), one at a time, each with its own plan, as every instrument has had.
5. **Songs both ways** (section 4).
6. **The platform** (3e): MIDI, Link; the audio interface with a Bluetooth controller.
7. **The Neural Engine** (3d).
8. **A thin touch layer**: tap a tab, a fallback button bar when no controller is in.
9. **TestFlight**, then maybe the App Store.

## 7. The owner's calls

1. **The look: B, C, or A?** (recommended: B, with C as a setting later).
2. **Which of 3b, 3c, 3d first?** (recommended: oversampling, then the warping sampler and convolution reverb).
3. **More than 12 tracks on the phone?** (the owner's rule is "up to 12"; the phone could carry 16 or 24).
4. **A phone-only effect on the master** when the song goes to the handheld: printed, or left out?
5. **The App Store, or only the owner's phone** (TestFlight)?
