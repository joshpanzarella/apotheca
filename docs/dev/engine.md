# The engine and its threads

The audio thread's rules, the queue, helpers, buses, THROW, tails, MODs on the engine side, the JAX-EP's insides, effects' house rules.
Moved here word for word from CLAUDE.md on 2026-11-24 (it had grown to 3,139 lines); CLAUDE.md is the index.

### The engine and its threads
- **The audio thread never allocates, locks for long, or frees.** Things it
  is done with go to the trash queue (`bin()`); `collectGarbage()` frees them,
  once a frame. What finds it full waits with the audio thread and is handed
  on at the end of a chunk (`binHeld`). **Nothing is kept in the engine for
  want of room**: a synth kept so played the next song's notes.
- **A multisample set over `kFreeAtOnceBytes` (8 MB) frees in slices across
  frames** (`Engine::freeBig`, multisample-and-folders-plan.md job 1; the owner's 3 s stall freeing a 12-note
  stereo set on the app thread, crash.txt 2026-11-29). `collectGarbage` frees small trash at once, as always, and
  up to the threshold's worth of zones (at least one: progress every call) from the sets waiting (`big_`). The
  guard's counts move with each zone freed (`sampleBytes` down, `sampleBytesFreed` up), so a song sent again still
  waits for the old one's by them; the destructor drains what is left (no frames to come). A single recording never
  passes 20 s stereo, 7.7 MB: under the threshold, freed at once as always. The audio thread is untouched: it only
  bins. `sample_test testBigSetsFreeInSlices` (some freed by one call, the counts exact over the next). **Not run
  on the handheld** (the desk frees either way in microseconds; only the handheld can show the stall gone).
- **Commands go through a queue that can fill.** `Engine::send` returns false
  and counts the loss (`dropped()`). `Session::update` notices and sends the
  whole song again (`applyProject`). Callers that hand over a pointer must
  check the return themselves. **Every push goes through `send()`**, the
  ones that carry a recording or an effect too: a loss it does not count is
  never mended.
- **A test that never renders never empties the queue.** Render alongside
  frames (`rig.frames(n); rig.render(...)`), or commands pile up and drop.
- **Helper threads** (`useWorkers`): tracks are rendered side by side and
  mixed in track order, so the result is the same to the last bit with any
  number of helpers. **Anything a helper waits on is set with `wakeMutex_`
  held.** Setting the stop flag without it hung the quit. The helpers take
  the tracks from `taken_`, in track order, or heaviest first by last chunk's
  times (`setHeaviestFirst`); the mix always walks `active_`. `speed_test` holds both to
  the bit. **The program asks for heaviest first** (main.cpp, owner 2026-11-28: "yes", on the
  freeze measurement's model, the busiest song about 56% of a handheld block in track order and
  49% heaviest first with 3 helpers). It was "off: only the SPEED TEST's rows ask for it, speed
  plan batch 0", left for the handheld's SPEED TEST to decide; its rows still time both orders,
  so the device's own figures can overrule this. An Engine made anywhere else (tests, bench,
  a bounce) keeps track order unless it asks.
- **A helper takes a track by ONE atomic that holds the chunk's count and the next place** (`claims_`:
  count << 16 | place, 0 shut). Read apart, a helper that took a place past one chunk's end and then read
  the next chunk's larger count rendered a track another thread was rendering (review 2026-11-23).
- **The sound card holds 16 ms: blocks of 384 frames, two of them** (owner, 2026-11-27: "whatever you
  recommend", on the recommendation of three of the old 256-frame blocks for headroom; `kCardBlockFrames` in
  `app/late_blocks.hpp`, main.cpp). **It adds about 5.3 ms of delay** to everything heard (10.7 ms of card before,
  16 ms now). Why: app 0.981's `logs/sound.log` showed the sound thread woken 11 to 15 ms after the block before on
  the FX screen (once 32 ms), with the card holding 10.7: each a click. How SDL2 makes the card (read in SDL 2.32.10's
  `src/audio/alsa/SDL_alsa_audio.c`, `ALSA_set_buffer_size`, and 2.0.10's, the same): the period is the nearest ALSA
  has to `samples`, then `periods_min(2)` and `periods_first`, so **always two periods**; `avail_min` is a period and
  writing blocks until one is free. There is no hint for a third period, so the only way through SDL to a bigger card
  is a bigger block: 384 x 2 = 768 frames. The engine makes a block in its own 64-frame pieces (`kMaxBlock`), so a
  384-frame call sounds as 256 did; commands are taken once a call, so a press waits up to 8 ms to be taken, inside
  the same delay. A wake-up up to about 8 ms late (on top of the block's own 8) is not heard now, against 5.3 before.
  **Open it with flags 0, never `SDL_AUDIO_ALLOW_SAMPLES_CHANGE`**: SDL 2.30 on the desk (its dummy driver rounds a
  block up to a power of two: 384 to 512) then hands the callback 512 frames in a buffer made for 384 and the heap
  is overwritten (valgrind, 2026-11-27). With 0 the callback is always asked for 384 and SDL puts a stream between
  if the card took another period. SDL 2.32's ALSA driver takes 384 as it is (`SupportsNonPow2Samples`); a driver
  that rounds (the stock firmware's SDL may) makes 512 x 2, 21 ms, and still works. main.cpp sets
  `SDL_AUDIO_ALSA_DEBUG`, so SDL's ALSA driver writes "ALSA: period size = 384, periods = 2, buffer size = 768" to the
  log (`apotheca.log`); `logs/sound.log`'s first line says the block and what the card holds. The SPEED TEST still
  plays 256-frame blocks (`bench_run.cpp`): a stricter test, the same share of a core. **Not yet seen on the
  handheld**: the next logs confirm the period and whether the clicks went.
- **Late sound blocks are written down on the handheld** (`app/late_blocks.hpp`, main.cpp; owner, 2026-11-25:
  "a noticeable click in the audio when I am moving between the parameters of the filter", FX screen, FILTER, firmware
  app 0.975). The audio callback times itself and the gap since the call before began (a steady clock, three atomics
  and a count: nothing made, freed or locked). LATE (since 2026-11-27): the gap and the call's own time together are
  more than the card holds, two blocks: the card, full when the call before wrote, ran dry, so it was heard (it was
  "more than 1.5 blocks, or a call longer than its sound", which wrote lines no one could hear). The screen's thread takes a new one each pass and writes a line
  to `logs/sound.log` (beside `crash.txt`; only where `crash::install` runs, never for a still or a check; at most 1000
  lines a run) and to the crash trail: the gap, the call's own time, the block's length and the card's, how many since the line
  before and this run, the view, playing or stopped, on FX the track, line, effect and dial (`FxScreen::cursorWords`),
  and the pass before's time (update, drawing and present) and its drawing alone. The log's first line says the rate,
  the block, what the card holds and SDL's driver, and whether realtime priority was granted to the sound and to how
  many helpers.
  **Reading it**: a click with a late line at that moment is the sound falling behind (a long gap with a short call:
  the thread was not run in time; a long call: the work, or a helper not run). **A click with no late line is not a
  missed block**: look at the sound itself, or the hardware.
  What a FILTER dial move does, found on the desk (2026-11-25): **it sends the engine nothing and writes no device**
  (`FxScreen::goTo` moves the cursor; `late_test`'s `testFilterDialsSendNothing` holds the queue empty over 18
  moves, playing and stopped; `lights_test`'s `testFilterDialsWriteNoLight` holds the ring's line and the backlight
  unwritten). The screens share no lock with the sound (`SDL_LockAudioDevice` only in the stills' paths; the helpers'
  `wakeMutex_` is the audio thread's and theirs). Text is drawn from one letter sheet, so no texture is made on a move.
  While the song plays every pass is drawn anyway (`kStirPlaying`), so a move adds no frame; it costs the pass about
  what a pass with the cursor still costs (`measured.md`). The cause was not found on the desk: the record is for the
  handheld's next test.
- **The built-in drum kit is built once per sample rate** and shared
  (`DrumKit::builtIn`). It never changes after that.
- **A track taken away while it sounds fades for 5 ms first** (`RemoveInstrument`,
  `Track::going`, `kGoneFadeSeconds`; owner, 2026-11-14): its instrument, its
  effects' tails and its thrown hits go down together, then `takeAway` does
  what the command always did. Silent in its last block (`kGoneQuiet`, -100 dB):
  at once, as before. **What was sent after waits for the fade** (`held_`,
  `takeCommands`), and comes at the chunk the fade ends on, in the order sent;
  other takings away fade beside it (a new song takes all twelve at once).
  `caughtUp()` counts the held command. A test that takes a sounding track away
  and wants the next thing at once renders 5 ms first (`engine_test`
  `testATrackTakenAwayFades` holds it beside a second engine, sample for sample).
- **Every cut of a chunk is made before anything is moved on by its length** (`render()`: the steps,
  waiting notes and hits, the MOD tick, the fade of a track taken away). The fade's cut came after the
  clocks had moved, and every step after it came up to 63 samples early (review 2026-11-23;
  `engine_test` `testATrackTakenAwayKeepsTheClock`).
- **A lane with nothing written in a scene goes back to the knob** (`Track::autoBase`, read in `fireStep`
  and by `settleAutomation` at Stop), not to the last value written. So a FILTER's CUTOFF automated in
  the last scene only opens up at the wrap when the knob is more open, which sounds like the filter
  left (owner's report, 2026-11-14). That is the design; whether an unwritten scene should HOLD the last
  value instead is the owner's call, not made. **Whatever changes a knob in the engine sets its rest
  too**: `SetMacro`, `SetEffectParam`, `SetSend`, and `SelectPreset`, which puts all eight macros' rest
  at the middle as the synth does (it left the old sound's knobs as the rest, and the song played the
  old sound's macros after every wrap into a scene with none written: `engine_test`
  `testAPresetPutsTheMacrosRestBack`). The app sends the macros after a built-in preset too
  (`chooseSynthPreset`), as `sendSong` does: the engine is told the project's knobs, never left to agree
  by itself (`app_test` `testABuiltInPresetRestsTheMacrosWhereTheyShow`).
- **A key an audition holds is the player's until its own NoteOff** (review of gesture audit G33,
  2026-11-25; drums-and-samples.md): `NoteOn` / `NoteOff` with `e = 1` set and clear `Track::auditioned`;
  `fireNoteOffs` passes such a key by, and an audition's NoteOff on a key the song still plays leaves it to
  the song's note-off. `letGoOfNotes` and a track taken away clear it. With no audition nothing differs.
- **Auditions outliving the app are let go** (2026-11-29: a stuck note held loud through a freeze and a
  reboot, twice, with no trace). The app marks itself alive every frame (`Engine::noteMainAlive`, no queue
  traffic for it); taking commands counts too (a sender that sends is alive). Past `kOrphanAuditionMs`
  (2 s) without either, `letGoOfAuditions` releases every key `auditioned` holds, as its NoteOff would
  (a song's note on the key plays on). Only synth auditions: the song plays on from its stored patterns,
  MIDI notes (their own thread) and one-shot drums and samples are untouched, and an engine that never
  heard a heartbeat (a bounce, an old test) never lets anything go. `engine_test testOrphanAuditionsLetGo`
  (3 mutants killed) and `hear_test testXHeldPastTwoSecondsStaysHeld` (a 2.6 s hold sounds: the heartbeat
  flows).
- **Which bar of a cell plays is `slotOf(track, scene, bar, atFillTime)`, by `fill_rule.hpp`** (the FILL,
  2026-11-25; songs-and-undo.md "The FILL"): the cell's own `bar % bars`, or its eighth bar (`kFillSlot`)
  in the scene's last bar on its last time round where `SceneStore::fill` is on. `fireStep` works out the
  FILL's moment for the bar playing and the bar after (`fillTimeAt`: a song's round is `repeat_`, a looped
  scene's `loopPass_`, which counts round its REPEATS while `repeat_` stays 0 as it always did), and
  `askAgain` for what was asked ahead. **`SetSceneRepeats` and `SetCellFill` ask again** (a change on a
  bar's last step changes the bar that follows). A FILL's slices begin their runs in it (`schedule`'s `fill`).
  A cell with no FILL takes the old path: `effects_test --print` the same before and after.
- **A tempo change keeps every place in the step** (`SetTempo`): what is left
  of the step, an arpeggio's wait, notes waiting, notes' ends and drum hits
  waiting are all scaled by the same amount, so the arpeggio stays on the beat.
- **An effect going into or out of a slot fades for 10 ms**
  (`Engine::swapEffect`, `runSlot`): the old one and the new both run, and
  the sound slides between them. Outside a fade a slot runs exactly as it did.
  The old effect goes to the trash from `renderChunk` after the helpers are
  done, never from `renderTrack`: **the trash queue takes from one thread.**
  A test that wants an effect in place at once uses the setup call
  `setTrackEffect`, or renders 10 ms before it listens.
- **Two send buses, ECHO and SPACE** (`kEchoBus` -2, `kSpaceBus` -3: "track"
  numbers beside `kMasterTrack`, one slot each; `slotsOf(track)` says how many
  slots anything has: tracks 3, master 2, a bus 1). A track's send is taken
  after its level and mute and glides for 5 ms. The buses are fed and run on
  the audio thread **after the helpers are done, in track order**
  (`feedBuses`, `runBuses`), and join the mix before the master's slots. Keep
  it there: that is what holds the output to the bit on any helper count.
- **THROW: a thrown drum hit is written twice, a thrown note opens the
  track's send.** The drum machine writes a thrown voice a second time into
  `thrown_[track][bus]` (`DrumMachine::render`'s two extra ways out), so the
  bus gets that hit alone, before the track's slots, at the track's level and
  mute. A thrown note holds `Track::throwLeft` for its length and
  `feedBuses` slides `throwNow` open and shut over 5 ms; a ratchet's first
  piece holds it for the whole note (`Note::hold`). "In full" is a send of 1:
  the knob's share is topped up, never added to (`now + open * (1 - now)`;
  a thrown hit gets the `1 - now` the knob leaves).
  - **The voice loop is built twice** (`renderVoice<true / false>`): with
    THROW's check inside the one loop, twelve unthrown drum tracks cost half
    as much again (1.46% to 2.18%). The line that adds to `left` is as it
    was; the thrown copy is worked out again beside it, not taken from it.
  - **A voice's plain stretches are runs** (speed plan batch 2; `plainRun`,
    drums.cpp): forward at speed 1, its level, rise, fade and THROW at rest,
    up to the sound's end, its part's end or the sample its cut falls on. A
    run is a plain loop with the same sum written the same way; every other
    sample goes the long way. **Anything new that moves in a voice from one
    sample to the next makes `plainRun` say 0 while it moves**, or the run
    skips it. `speed_test` (`testDrumRuns`) holds the two ways side by side
    (`setRunsForTests`). Twelve drum tracks 1.47% to 0.43% of a desk core.
  - **STEREO recordings (2026-11-28)**: `SampleData::right` (empty: mono) reaches a lane as `ownRight_`, the
    sampler as `Voice::right` (a zone's `SampleZone::right` too), CLOUD as `State::right`. Each render does
    **every mono voice first, exactly as before, then the copy to `right`, then the stereo voices**
    (`renderVoice<kThrown, true>`, `Sampler::renderVoice<true>`, `runGrain<kPlain, true>`), so a block with no
    stereo voice sounding is the old block to the bit, and a stereo voice whose two sides are the same writes
    the same bits as the mono one (both tested). A stereo drum voice's THROW is its two sides mixed to one
    (`0.5 * (L + R)`): the buses are fed one sound. A CLOUD grain reads both sides at the same place through
    the same window; its pan (gl, gr) weighs them. The track's PAN is unchanged (equal power, after the
    instrument), so on a stereo sound it acts as a balance with +3 dB on the side it turns to at the end.
  - **A track that throws nothing takes the old loop in `feedBuses`**, which
    is why a song without throws is the same to the bit (the pinned song).
  - `letGoOfNotes` shuts every send a THROW held (Play, Stop, panic), as do
    `prepare` and a track taken away. Anything new that lets notes go in
    another way calls `closeThrows`.
  - In a command THROW rides with the cut (`StepFx::cutAndThrow`: cut plus 4
    times THROW, in `extra` of `SetStepFx` and `Trigger`); a note's is 512
    (ECHO) and 1024 (SPACE) added to `SetNote`'s `e`.
  - A hit that carries a lane's sound on hands on its own THROW, and the
    sound slides into the bus or out of it over a millisecond.
  - Its tests are their own two programs, each a few seconds:
    `tests/throw_test.cpp` (the engine) and `tests/throwapp_test.cpp` (the
    gesture, the song file, undo, a bounce).
  - **A thrown drum hit is not ducked, a thrown note is.** The hit's copy
    leaves before the slots; a note's THROW is a send, taken after them. A
    DUCK on the master dips what the buses give back. `throw_test` holds all
    three; do not move the thrown copy after the slots.
  - **A bounce ends the song with Stop, and Stop shuts a thrown note's send**
    but not a thrown drum hit, which rings out into its bus. The tail after
    a last-step throw is kept by the bounce's own rule (seven seconds of
    quiet); `throwapp_test` bounces a hit, a note and a howling TAPE there.
- **A bus at rest is skipped whole and adds nothing, not even zeros.** That is
  why a song with no sends is the same to the last bit as before there were
  buses (`effects_test` holds the old song's checksum with an effect waiting
  on each bus). A bus rests when it has been sent nothing and has put out
  nothing above `kBusQuiet` (1e-6) for `kBusRestSeconds` (10 s); its effect is
  then `reset()`. Ten seconds must stay longer than the longest silence
  between two echoes of anything a bus can hold (`effects_test` measures each
  delay and reverb at 40 BPM: DELAY 3.0 s). A bus with no effect is not run.
- **A bus's LEVEL waits for a swap's fade** (`held` in `runBuses`): another
  effect put on a ringing bus sets where LEVEL is going (full), but it stays
  where it was for the 10 ms the old one fades out. Set at once, a bus turned
  down had its old tail turned UP as it left.
- **A bus's LEVEL is the engine's, not the effect's** (`busLevel_`, applied in
  `runBuses` after the rest rule has listened, gliding like a send). The
  effect on a bus keeps its MIX at full. Listened to after LEVEL, a bus
  parked at LEVEL 0 with echoes in it was cleared after ten seconds.
  `setEffect` says which setting is the LEVEL (`effectMixParam`); an effect
  handed over whole (`setBusEffect`, a setup call) keeps its own MIX.
- **`Engine::setEffect` refuses an effect that is not the bus's kind**
  (returns false), as the Session does. A FILTER on ECHO would give the
  track's sound back a second time.
- **What is sent to a bus is sound or it is silence**: not-a-number, infinity
  and anything beyond `kBusLoudest` are zeroed in `feedBuses`: the old
  DELAY and REVERB could not look after themselves and held it for good (both call `soundOnly()` since 2026-12-01;
  the bus's guard stays).
- **What reaches the master's slots is sound or silence too** (`renderChunk`, the same test as
  `feedBuses`), and `ceiling` gives silence for not-a-number: one such sample from any track stayed in an
  old DELAY or REVERB on the master for good (review 2026-11-23; `testNotANumberNeverStays`).
- **A tail always ends** (owner, 2026-11-12). `kLongestTailSeconds` (450) is
  the promise: from the last sound a bus is sent to the bus at rest, at every
  setting of every effect a bus can hold, at 40 BPM. `effects_test`
  (`testATailAlwaysEnds`) measures every delay and reverb in the table at 0,
  50% and 100% of each setting and fails one that takes longer, so **a new
  delay or reverb whose loop can hold at 1 or over needs its own way down**.
  TAPE's: left alone 30 s (nothing over `kFedLevel` coming in), a FEEDBACK
  over 90% eases to 90% (`tire_`); at 90% or under it is multiplied by exactly
  1 (`tapeTire` compares the SETTING, 0.75 and a hair, not what it reads:
  `1.2f * 0.75f` is a float over `0.9f`). The count, the ease down
  (`tapeTireStep`), falling asleep and waking are each on their own SAMPLE,
  never a block's edge. **The promise is for one effect.**
  Effects in a row (two TAPEs: a slot into a bus, or two slots) each count
  from the last sound coming IN, so one keeps the next fed and the tail can
  pass 450 s; the bounce's cap is what ends that one. DELAY, PING and REVERB cannot ring for good (0.9, 0.9 and 0.98 at
  most round the loop) and are not capped from outside.
- **An effect on a bus is told so** (`Effect::setOnBus`, by `Engine::setEffect`
  and `setBusEffect`), gives back no dry sound, and starts with its MIX, which
  reads LEVEL there, at full (`effectDefault(kind, i, true)`).
- **Flush-to-zero is ON in the program and in a bounce** (owner, 2026-11-11;
  `Engine::setFlushDenormals(true)` in `main.cpp` and `bounce.cpp`), set for
  each `render()` and on the helpers. It changes the last vanishing samples of
  a tail (all below 1e-30). **The tests leave it off**, which is why the
  pinned checksums still match: do not turn it on in `effects_test`. TAPE and HALL do not
  rely on it: they look after themselves (next rule).
- **A new effect glides its settings and looks after its own small numbers**
  (`fx/glide.hpp`; TAPE and HALL are the pattern). Every setting goes through
  a `Glide` (20 to 30 ms, and it lands exactly); anything worked out from a
  setting (HALL's eight gains) slides sample by sample too, never a step a
  block. Anything that fades is fed a floor of 1e-18 or gated at `kQuiet`, and
  the effect goes to sleep (exact zeros, no work) when its memory is empty: it
  must make **no number too small to hold with flush-to-zero off**, and
  `TooSmall` in `effects_test` checks that without a clock. HALL with its
  floor taken out ran 10 times slower two seconds into a tail and 40 times
  slower for good. A delay or a reverb reads `Unit::bus_` in one place for
  the bus call (TAPE and HALL had their own `wetOnly_`; it is gone).
- **A silent track costs nothing** (speed plan #13, 2026-12-01; `Engine::quietChunk`, `renderTrack`). A
  track is SKIPPED for a chunk (no slots, no level loop, no peak, nothing added to the mix or sent) when
  ALL of these hold: its instrument's chunk is exact zeros, +0 or -0 (`exactZeros`: a bit sweep; a
  denormal or not-a-number is sound); every slot is empty or its effect says `asleep()`, no swap is fading
  and no drum hit is due (a DUCK must be told); no THROW was written; it is not going; it is not the
  scope's or CATCH's track (they keep its zeros sign and all); its mute has arrived and its level and pan
  are still (a MOD on LEVEL or PAN moves them: then it runs). It stays the same to the bit because
  zeros through a sleeping effect are zeros, zeros times a level are zeros, a peak of zeros changes no
  peak, and the mix starts at +0, so adding a zero of either sign changes no sum. A sending track is
  still looked at by `feedBuses` while its send glides. **The contract an effect signs with
  `asleep()`**: given a block of exact zeros, `process()` would put out zeros and change nothing in the
  effect but what `restFor(frames)` does instead (the TICK moved on, `tick_ = (tick_ + frames) % kTick`,
  since the tick counts asleep too; a meter set to what it would read). **The default is false: an
  effect that does not answer is always run.** CHORUS never sleeps (its waves run on); COMP and DUCK
  answer though they have no sleep of their own (let go, detector still, glides landed; back up and not
  hit). **A new effect with a sleep answers too**, with a `restFor` that mirrors its asleep branch and its
  `process()`'s early return word for word, and `speed_test testEffectsRestAsTheyWould` holds it to the
  effect fed the zeros (it fails a kind that never falls asleep, CHORUS excepted). **A new instrument
  needs nothing**: the engine looks at what it wrote. A track whose instrument rests with tiny numbers
  instead of zeros is simply never skipped. `gSkipSilentTracks` off works every track whole (the tests'
  old way).
- **A new effect calls `soundOnly()` first thing in `process()`**
  (`fx/glide.hpp`): a sample that is not a number, infinite or beyond 1e8 is
  taken as silence. One such sample used to stay in a delay line, a filter or
  COMP's level reading for good. **Every effect does since 2026-12-01** (ROOM since its rebuild; FILTER, DRIVE,
  DELAY and CRUSH since they were made to glide, `docs/plans/drive-quality.md`). `effects_test` (`testNotSound`)
  tries every effect, each choice of each setting, and fails one that forgets.
- **A one-pole that lands exactly must land further out than a float can
  step.** Heading for 1, a 1 ms smoothing at 48 kHz stops moving 1.4e-6 short
  (k times the gap is under half a float step there), so a landing at 1e-6
  never came and the JX-3P's voice was never freed. Its hold lands at 1e-5
  (`jx3p::kHoldLands`); a new smoother picks its gap the same way. **And it
  lands when a step no longer moves it** (`Hold::next`): a float's step grows
  with the value, so a fixed gap is right only near 1. The HPF's hold, over 4,
  stuck 1.1e-5 short and the HPF and chorus ran on silence for good.
- **A minimum-phase BLEP makes the jumps late (2.23 samples at the bottom), so
  every slope of the wave carries the same lateness** (`kBlampCarry` in
  `Dco::take`, the saw's too). A saw that did not had a mean of 4.47 x dt:
  37% of its peak at the top keys. **A test that takes the mean off cannot
  see an offset**: `testNoOffset` reads the mean itself.
- **A `Glide` always lands, at any block length** (never slower than `kLeast`
  a sample). A fraction of what is left falls below what a float can add in
  blocks of 8 frames and under, and `moving()` then stayed true for good.
- **A gain or a filter's numbers turned at once set off gently and slide
  sample by sample** (`fx/svf.hpp`, COMB, VOWEL, EQ): what glides is worked
  out on the TICK (every 16 samples counted from the effect's start, so the
  sound is the same to the bit however it is cut into blocks, moving or
  not), `Slide` reaches each tick's numbers sample by sample, and `Gentle`
  is two Glides one after the other. EQ's LOW turned from +12 to -12 dB at
  once made a corner 790 times a 100 Hz sine's (0.28, a click) stepped a tick
  at a time; slid, 34; with `Gentle`, 2.2. `holdsTheRules` in `effects_test`
  turns every setting of a new filter at once and holds the numbers.
- **A change of curve waits for the fade before it** (SATURATE's TYPE: one
  fade at a time, the last one asked for wins). Starting a second fade inside
  the first cut the fading curve off: a click.
- **A sleeping effect that wakes starts as a fresh one** (settings snap, the
  wow and the bend start again), so a render does not depend on how long ago
  the last sound was. **So one whose sound hangs on a clock that runs on
  (RING's carrier; WEAR's sway and its dice, rolled by the count of samples)
  sleeps only after `kRestSeconds` (4 s) of nothing.** It
  slept after a third of a millisecond of exact zeros at first: every drum hit
  met the carrier at its top, and a slow ring did nothing, unlike the same
  hits with sound too faint to hear between them. **One exception, kept (review 2026-11-14): a setting
  turned within a glide of waking.** The TICK counts from the effect's start,
  asleep too (`tickCountsAsleep` pins it), so its 16-sample grid falls where
  the silence's length put it, and such a glide moves on ticks up to 15
  samples apart from a fresh one's (WEAR 1e-4, SNAP 0.002, LIMITER 0.02 apart;
  RING, COMB and FUZZ alike). With settings at rest, exact.
- **A DRIVE type that evens out its loudness does it without its gate**
  (FUZZ: GATE only takes away), and **a fuzz is matched where it lands**, a
  sine at 0.18, not half scale: it brings everything to about one level, and
  matched at half scale a quiet note came out 17 dB over DRIVE. A tone's
  make-up is for the share squares A1 to A7 keep, averaged, not one pitch
  (made up for 220 Hz alone, a high note came out 14 dB louder).
- **DUCK is told the hits, it does not listen** (`Effect::drumHits`, bit 0 is
  lane 1). A hit always lands on a chunk's first sample (`render()` ends a
  chunk where the next is due), so the engine marks it where it triggers the
  drum (`Track::hitsNow`), and `renderChunk` copies the first drum track's
  marks to `chunkHits_` and clears them **before the tracks are shared out**;
  helpers only read it. Keep it that way: written during the chunk, a ducked
  track would depend on which helper got to the drums first. A new way to
  trigger a drum must set the mark too. Every trigger counts (ratchet pieces,
  hits by hand); a bus's slot is not told.
- **A lane's value goes out through `Engine::giveLane`, and only there**
  (MOD, `docs/plans/modulation-plan.md`; `engine/include/apotheca/mod_rule.hpp`
  is the rule, no SDL, `tests/mod_test.cpp`). Automation, Stop and
  the knob's own commands (`SetMacro`, `SetEffectParam`, `SetSend`) all set the
  lane's CENTRE (`autoNow`, `autoBase`) and call it; it gives
  `modGiven(centre, Track::modOffset[lane])`. **An offset of exactly 0 gives
  the centre as it is, in the same call as before** (not even clamped): that
  is why a song with no MOD is the same to the bit (`effects_test --print`
  identical, 2026-11-14). The centre is never the wobble: automation and Stop
  compare with it. A new way to set a macro, an effect setting or a send of a
  track goes through it, or a MOD on that lane is lost until its next tick.
  Only `runMods` sets an offset, and `stillLane` puts it back to 0.
- **A MOD runs on a tick, and only while one is on** (batch 1, 2026-11-14;
  `Engine::runMods`, `Track::mods`, `SetMod` / `SetModStep` / `ModAudition`).
  The tick is every `kModTick` (64) samples **counted from each step's first
  sample** (`sinceStep_`), the position read before the chunk is taken off
  `untilStep_`; a synth's macros every `kModMacroTicks`'th tick (512), effect
  settings and sends on each. `render()` cuts the chunk on the tick **only
  while playing with `anyMod_`, or stopped with an audition**: a song with none
  is cut as it always was, to the bit. `runMods` runs on the audio thread
  before the tracks are shared out; a lane is given only when its offset
  changed; two on one lane add. It passes by a slot held by the FX screen
  (`autoWaits`) and a setting that is a choice (`slotChoices`, told in
  `InstallEffect` by `Engine::setEffect`). **Stop, Panic, a MOD aimed
  elsewhere or OFF, the hold, an effect put in a slot and a track taken away
  let go** (`stillLane`: offset 0, the centre given); a track taken away has
  its MODs OFF. **Anything new that stops the song, or changes what a lane
  belongs to, lets go of the offset**, or the old wobble stays frozen on the
  knob. `ModAudition` (X held while stopped) runs a track's MODs from the
  moment X went down; it is not taken while playing. `mod_test` holds all of
  it; `mod_test --measure` prints the figures.
- **Under a MOD, an effect that glides a setting a CALL at a time is not the
  same to the bit in other blocks** (CHORUS, COMP, DUCK, HALL, PING, PLATE,
  SPRING, TAPE: `Glide::begin` in each `process()`; SATURATE too until it moved onto the tick, 2026-12-01). At most 0.0024
  apart (about 46 dB down), held under 0.005 by `mod_test`. The TICK effects (FILTER, DRIVE, SATURATE, DELAY and CRUSH
  among them since 2026-12-01), the sends and the macros are exact, and helpers never change
  a bit. Not mended (it would change those eight's glide): the owner's call. A
  fast MOD on them is also mostly smoothed away (a 1/2 STEP SINE keeps 31 to
  43% of its swing; the plan's section 13 has every rate).
- **A song is the same to the bit in any blocks only at a tempo whose step is
  a whole number of samples** (120 BPM: 6000), MOD or none, as on `main`
  (review, 2026-11-14: it was blamed on Phazed). At 133 (5413.5) a note that
  ends or waits, a nudge, a ratchet or a glide can land a sample apart by how
  the sound is cut. A block-exact test says its tempo: `mod_test` runs blocks
  of 1 with Phazed at 120, and without it at 133.
- **A preset chosen puts the eight macro lanes' centre at the middle**
  (`Command::SelectPreset`, `kPresetMacro`): every synth's `selectPreset` puts
  its macros there, and the engine's centre must agree or a MOD moves about
  the old knob. A lane a MOD is adding to is given at once; with nothing
  added no macro is given. **A new `Instrument` keeps that promise**
  (`selectPreset`: macros to 0.5), or the engine's centre is wrong for it.
- **The JX-3P's `allNotesOff` hands every sounding voice to a tail**
  (`kTailVoices`, `engine/src/jx3p.cpp`): it rings out its release beside the
  six, which start again as from fresh, so Play from the top is the same
  performance after Stop however long the release (`jx3p_test`
  `testPlayFromTheTopWhileRinging`). Play and Stop let notes go, never cut
  them; a fresh voice is `State::Voice()`, so anything new a voice remembers
  is put back with it. Its steal takes a key let go before a key held
  (`kStealLetGoFirst`).
- **The JX-3P's VCF bends only its feedback** (`engine/src/jx3p/ir3109.hpp`):
  four trapezoidal one-poles solved as one sum, the feedback's soft clip (no
  flat top) taken as a gain **at where the feedback is going: read ahead from
  its last three samples as a steady part plus a sine at the cutoff**
  (`VcfCoef::turn`; the owner's report, 2026-11-15, "it just squeals").
  Taken from the sample before, the gain was a sample late where the filter
  sings: 30 cents sharp at 4 kHz, 3 dB louder at 10 kHz, and a bass note beat
  the sine into a buzz. **Keep the read-ahead**: a line from the last two, or
  the tangent at the last, were tried and are worse. RESONANCE is straight to
  the edge (4) at 9.5, then climbs to 5 at 10 (`kResEdgeDial`, `kResTop`):
  **straight to 4.21 left Organ I's sine so weak that DCO-2's harmonic, 27
  cents flat, held it**. Half the low end the feedback takes is given back
  outside the loop (`kBassKept` 0.5, two plain one-poles at a quarter of the
  cutoff), so the octave under the cutoff keeps its loss and Organ I's sine
  stays 13 dB over its 16' DCO. At RESONANCE 0 the bend's sum is not worked
  out (y4 is the stages' sum). A bend in each stage was tried and taken
  out: it moved the singing's pitch with its level (16 cents off over Organ
  I's three octaves; the plan holds 5). Its coefficient is worked out only on
  a sample its CV moved, from polynomials (`exp2Poly`, `sinPoly`, `cosPoly`:
  no `floor`, `ldexp`, `tan`, and **no division by a constant**, which the
  compiler does not turn into a multiply; together with the bend's division
  folded into the filter's own, taking them out brought the moving-cutoff
  bench row from 2.1% to 1.6%). The cutoff's hold lands 1e-3 of an octave
  from its step (`kVcfCvLands`): landing at the VCA's 1e-5 it slid on into
  the last part of the tick (`testTheCvSteps` fails), and the coefficient is
  worked out on every sample it slides.
- **The JX-3P's LFO is one for the synth, on a 10 ms tick counted from
  allNotesOff, and it runs whether anything sounds or not** (`engine/src/jx3p/lfo.hpp`).
  `Jx3p::render` cuts its block into pieces that end where the LFO ticks, so a
  voice's own tick reads it as of its sample however the sound is cut
  (`jx3p_lfo_test` `testBlocks`). Anything new the synth works out once for all
  voices on a tick goes in that loop, never once a block. A voice reads the LFO
  only on its tick; a key with no other key held starts the DELAY again, and the
  LFO reads 0 from that sample (`startDelay`). RANDOM is a hash of the count of
  cycles (`kLfoSeed`, pinned): never a generator walked.
- **The JX-3P's chorus sweeps from the synth's clock, and is switched at once
  before the first sample** (`engine/src/jx3p/chorus.hpp`). Its place is the
  samples since allNotesOff, counted whole, so it is the same however the
  sound is cut, Play from the top is the same sweep, and it can sleep (exact
  zeros, skipped) and wake as a fresh one. **It is not skipped while its fade
  is under way**, or a switch in silence would wait for the next sound. Until
  the synth's first sample after it is made, set up or allNotesOff'd
  (`sounded`), a switch of CHORUS lands at once. The tests that measure
  another part turn it off (`held()` and the plain patches); the house rules'
  tests keep it on. Tails hear its sweep start again, as they hear the LFO.
- **The JX-3P's DCOs correct every jump and every bend where it falls in the
  sample** (`engine/src/jx3p/dco.hpp`): minimum-phase BLEP and BLAMP tables, so
  nothing is late and a key still sounds on its own sample. The tables are
  numbers written by `tools/jx3p_blep.py` (`blep_table.hpp`): change the
  script and run it, never the numbers. A bend's correction leaves a constant
  (`kBlampCarry`), kept as a state worked out from the slope, never summed.
  **A jump or a bend worked out to a hair past the sample's end is still that
  sample's** (passed by, the wave jumped raw: `testAnEdgeOnTheSamplesEnd`).
  A wave, DCO-2's start phase and the noise seed are each a voice's own; what
  a free voice starts with comes from the count of keys, as batch 1's phase.
- **The step clock walks only the places that may hold something** (speed
  plan batch 1; `PlaceBits` in engine.hpp: `Track::notesWaiting`, `keysHeld`,
  `hitsWaiting`). **Whatever fills a waiting note's place, sets a key's
  `offIn` or fills a drum hit's place sets its bit**; an emptied place may keep
  its bit (the next walk takes it off). A walk visits the bits lowest first,
  the order a walk of every place had. `speed_test` (`testStepClockPlaces`)
  holds it beside an engine that walks every place (`gWalkEveryPlace`).
- **The MIDI thread only uses `sendLive`** (notes and drum hits, its own queue).
- **A hit written into a cell sends that one hit** (`Session::sendDrumHit`),
  never the whole cell again: a keyboard's eight pads at once on a busy
  eight-bar cell filled the command queue (`midi_test`).
- **What an effect shows goes through `Engine::effectMeter(track, slot)`**
  (COMP: the dB it is turning down). The audio thread reads the effect's
  `meter()` after each chunk and keeps it in an atomic; the screen asks the
  engine. **Nothing on the app thread may hold or call an `Effect` that is in
  a slot**: the audio thread can swap it out at any chunk. The FX screen draws
  it three ways (MASTER: two meters, `secondMeter`, on GLUE and LOUD; its section below): on the row `effectMeterParam(kind)` names (COMP: THRESHOLD; DUCK: AMOUNT; LIMITER: GAIN), as a
  strip under the bar from the right, full at `kMeterFullDb` (24); in words in
  the heading (`FxScreen::meterWords`: TURNING DOWN 7 DB, DIPPING 3 DB); and
  as a brass mark on the effect's line of the list.
- **A new effect's sound does not depend on how it is cut into blocks**, to
  the bit, once its settings are at rest (each has a test). So what an effect
  does "between blocks" (snapping vanishing numbers to zero) is done sample by
  sample, or on the TICK (16 samples counted from its start; SATURATE worked on every 64th it had been
  given until 2026-12-01), never "at the end of this call". The same goes for anything slow
  that moves by itself: TAPE's wow was a sine worked out at each end of a
  call, and its count of time left alone went up a block at a time; both
  made a bounce differ from live play. **TAPE's test cuts 150 s four ways**
  (`testTapeAlwaysEnds`); a new effect with a tail gets the same, through its
  sleep and its waking (PING: 70 s, three settings, both sides, in `testPing`). **HALL passes it since 2026-11-25**
  (`testHall`: 150 s four ways, four rooms, one on a bus; until then it was apart from 0.02 s in blocks of 64 and of
  48: its bend was worked out at each end of a call, and it fell asleep and woke at a call's edge). PLATE does (`testPlate`:
  its sleep, its waking and its bend are each on their own sample, as TAPE's).
- **PING (`fx/ping.cpp`) is the plain pattern for a delay**: two lines, the
  sound in on the left one (both sides halved and added, so a mono sound
  bounces), each line's echo on to the other through a high cut and FEEDBACK.
  **Nothing under `kQuiet` goes on a line; an exact zero does**, so "asleep"
  is "both lines are zeros from end to end" and waking is a fresh effect to
  the bit (TAPE leaves what is under 240 dB down on its tape: 1e-9 apart).
  So a steady sine's samples at its zero crossings (under 1e-12) are not
  echoed. **Its tail leans left** (each right echo is FEEDBACK of the left before it:
  7.8 dB over a tail at FEEDBACK 50%, each echo 0.45 of the last; a sound hard right echoes first on
  the left; the owner's call, pinned in `testPing`). **Its FEEDBACK reads 0 to 100% and does nine
  tenths of it, exactly as CLEAN's** (owner, 2026-11-14; it read 0 to 90%, and the D-pad's stops read
  5, 9, 14, 18...). Only the reading changed: the same setting does what it did, so old songs sound
  as they did. CLEAN and PING are one scale (carried to the bit); TAPE reads to 120% (carried as it
  reads, 50% to 0.42). Its loop is still 0.9 at most: the tail always ends.
- **A filter state does not reach zero by itself**: with a coefficient over a
  half it sticks at the smallest number there is. Snap it (`< 1e-20f`), or
  "silence in, silence out" fails and a processor without flush-to-zero crawls.
- **A wet sound that comes out late is never mixed with the plain sound as it
  came in.** Two samples late is half a wave at 12 kHz, and the two cancel (a
  comb filter). The DRIVE family does this (2x or 4x and the average); its plain sound goes through
  `Shaper::plain` (`fx/bend.hpp`: up, half a sample late, down) first, except at MIX 0 exactly (the sound as it came)
  and MIX 100% at rest (not heard: skipped, and made again from the last 128 samples when MIX moves). Test a new effect's
  response at MIX 50%, not only at 0 and 100%.
- **An effect that is late by design has no MIX** (LIMITER: always exactly
  3 ms late, `kLookSeconds`, 144 samples at 48 kHz; a MIX would lay the plain
  sound 3 ms early under it). Its "untouched" is the sound as it came in, 3 ms
  later, to the bit (`testLimiter`, `engine_test`); `holdsTheRules` skips its
  MIX-0 check. **On a track it puts that track 3 ms behind the others**: it is
  meant for the master, where everything is late alike. A swap into or out of
  it lays the sine over itself 3 ms apart for the fade (2.10 of a step,
  allowed 2.3 in `testSwapFade`).
- **An effect with a wave that runs by itself sleeps by the rest rule** (RING,
  WEAR, and MOD's four: `kModRestSeconds`, 4 s of nothing, AND its memory
  exact zeros). FLANGER's, ENSEMBLE's and PHASER's sweeps and TREMOLO's wave
  start again from their start when they wake. **FLANGER's reach (DEPTH,
  narrowed above 2 Hz) moves at most its whole way a second, and the sweep
  goes only as fast as that reach allows** (`reach_` x Hz <= 2): with the
  narrowing worked out at once, RATE thrown from slow to 8 Hz bent the pitch
  five semitones for 25 ms as the sweep closed up (review, 2026-11-14). **TREMOLO is in time, not on
  the beat**: an effect is told the tempo, not where the bar is, so its wave
  starts where the first sound after a rest is.
- **DELAY's newer types (DUB, REVERSE, STUTTER) keep the TICK and count
  time in samples** (`fx/echo.hpp`). **DUB goes to 150% and has its own way
  down** (TAPE's rule: left alone 30 s, a FEEDBACK over 85% eases to 85%,
  `dubTireOf`; 85% or under is never touched, to the bit): its loop is a band
  (Q 0.7) at TONE, so its howl is a roar about TONE, one echo for both sides.
  **REVERSE plays each window of TIME backwards through the next**; the sound
  that wakes it is put in the middle of a window, so THAT hit's backwards echo
  peaks exactly one TIME after it (`T - 1` for an even T); a later hit comes
  back 0 to 2 TIMEs after it, by where it fell in its window. **Its longest
  gap is two windows** (6 s at 1/2 and 40 BPM: `kLongestEchoGapSeconds` in
  engine.hpp), so a bounce's quiet is 7 s (`kBounceQuietSeconds`; it was 4 and
  cut REVERSE's last echo off) and a bus's rest 10. Its windows fade 4 ms
  at each edge; TIME is taken at a window's start. **STUTTER's splices END on
  a slice's edge** (into its start through the 4 ms before it, kept in a
  ring), so a hit's attack is heard whole every repeat; **its slice edges are
  the whole sample at or before the exact edge, counted from waking**, never
  a sum of rounded slices (those drifted off the steps: at 133 BPM the
  offbeat was caught from 9.7 s on); its dice roll a place
  (REPEATS slices) by its number since waking, mixed with the TAKE since 2026-12-15 (`stutterRoll`); on ECHO it gives
  back only the repeats. A slot's output there is `in * (1 - mix * a) + mix *
  rep`, never `in + mix * (rep - in)`: that one is not the slice to the bit.
- **GRAIN (40, 2026-12-14) is a module's grain cloud, sum for sum, inside the house's own frame** (`fx/grains.cpp`;
  `docs/plans/eurorack-effects-plan.md`, "3. GRAIN"). The module's: a grain's length from SIZE (its curve; the left
  third backwards), the random side of its pulse train (the rate, the gap's dice through its `LogOneMinusX`, the late
  start `t`), the bell envelope (half up, two samples held, half down, 0.5 ms and 10 ms at least), loudness `1 /
  sqrt(n + 1)` and the pan law, DelayGrain's trims and its STOP policy with the 256-sample fade near the head, the
  Hermite read, the voice-stealing fade. `effects_test` `testGrains` builds the module's cloud again from its code
  (`moduleCloud`) and holds GRAIN to it within a float's grain (1.2e-7 of the loudest, seven settings, and crowded:
  76 grains taken, the reference taking them by GRAIN's rule). The house's:
  no TIME (a grain starts at a random place in the last second, `kReachSeconds`), 16 grains, **DENSITY held so that
  about ten sound at once on average** (`heldTo`; long grains at a high DENSITY were 29 dB quiet without it, from
  the `1 / sqrt(n + 1)`), and **the grain taken for the next fades by the time the next is due** when that is sooner
  than the module's 5 ms (the module may cut one short with a step: 8.41 x a steady step before, 1.92 after). A line of
  4 s a side, a power of two (2 x 1 MB at 48 kHz, set in `prepare`); grains added 64 samples at a time, from one start
  to the next. **Its dice roll per grain number since waking, through `takeSeed(what, take_)`**: the first effect to
  take the TAKE (`Effect::setTake`, wifi-and-bounce.md). It sleeps once nothing has come in for as long as it holds
  (4 s), when every grain reads exact zeros.
- **BLOOM and SHIMMER on the 16-line engine, 2026-12-01** (`fx/fdn.hpp`, voiced as ROOM and HALL are;
  `docs/plans/reverb-quality.md`, "BLOOM and SHIMMER as built"; owner: "move BLOOM and SHIMMER onto the new reverb
  engine for a denser, smoother tail, keeping their character"). Kinds 31 and 32, words, places, setting names and
  scales are the old ones (TYPE carries), the sound is new. `fx/tank.hpp`, the 8-line tank they were built on, is
  deleted (nothing else used it).
  - **What is kept, and why**: BLOOM's swell to its taps (64 over the last BLOOM seconds, a straight rise, squares
    adding to 1, `bloomTaps`), mono in as it was (a stereo swell would double its 0.75 MB ring and its cost), turned
    at most half a sample a sample. SHIMMER's shifter as it was (40 Hz and 7 kHz cuts, four poles; two grains of 60
    ms read at twice the speed on whole samples, sin^2 windows adding to 1; the lost quarter given back; the wait in
    the shifter paid for in DECAY), now on one group of four of the sixteen lines (lines 3, 7, 11, 15, worked side
    by side), SHIMMER's share at full 0.45 (it was 0.3 of four of eight: a quarter of the lines go round now).
  - **What the engine gives them**: HALL's sixteen lines at its SIZE 80% (21 to 98 ms), bent 0.2 ms (HALL 0.3: at
    0.3 a held note's octave smeared more, `reverb_metrics.py`'s sidebands -2.6 dB against the old -3.8; at 0.2,
    -3.9), six smearing stages a side, no gap and no early echoes (BLOOM's would answer at once; SHIMMER never had
    them). TONE as the old ones (corner 1.2 to 18 kHz), the highs lasting half of DECAY (the old 0.4: the 16 lines'
    straight-line reads dull the top a little each trip), the lows as the middle. The feed (0.46 BLOOM, 0.49 SHIMMER at
    2 s) sets the study's chord as loud as the old ones' on average.
  - **Their settings glide a TICK at a time** (`awakeTicked`: `kFdnTick` 64 samples counted from waking, each slide
    a step a sample across it, whatever calls cut it), in two steps (`pre_` then the glide, 15 ms each, as SIZE's and
    svf.hpp's Gentle), TONE's corner slid too: so they are **the same to the bit however the blocks are cut, settings
    moving too**, as the tank was (ROOM and HALL: settings at rest; their path is untouched, `--print` the same).
    One step, DECAY turned up read 2.9 times the sharpest corner held still, TONE 3.9, MIX 4.0; in two, 1.4 at most.
  - **Asleep** as ROOM and HALL: a quarter of a second of nothing coming in and nothing over kQuiet going round,
    BLOOM's swell ring (4 s and a stretch) besides: **BLOOM sleeps 4.25 s after its tail** (the tank: 5.5 s). Until
    then the engine's floor (360 dB down) keeps the output from exact zeros. **Woken, they are fresh within 1e-9, not
    to the bit** (the lines keep what is under kQuiet, as ROOM's and HALL's; holdsTheRules' `room`), and asleep at a
    MIX over 0 sound too faint to be sound is none, as awake. SHIMMER's shifter filters are made exact zeros under
    kTiny on the bends' ticks and fed the floor, so nothing in them is too small to hold (TooSmall, flush on and off).
  - **SHIMMER's way round**: what goes up an octave is mixed with what stays at equal power, as before; the
    octaves climb out past 7 kHz sooner than on the tank (shorter lines, more trips), so at SHIMMER full a 20 s tail
    is 0.44 as long (the tank 0.58; tested). No ceiling on a line (the tank had 64, a guard): every way round loses
    what DECAY says.
  - **The four lanes splice together.** Staggering them an eighth of a window apart measured no better (a held note's
    octave flutter at the splices' rate 24.7 dB staggered, 24.6 in step; the tank 33.7: it is the sixteen bent lines
    that smooth it) and cost gathers (36.0 M instructions a second against 33.2 M, before the 20 Hz cut below).
  - **No steady offset goes into their lines** (a one-pole high-pass at `kFdnDcHz`, 20 Hz, a side, on the way in): the
    sixteen lines add a held offset up in step, +15.7 dB (BLOOM) and +17.4 (SHIMMER) over itself without it, and an
    FM-6 pad's offset (Bloom Strings) came out 9.6 dB louder than on the old BLOOM. **ROOM and HALL have the same cut**
    (owner, 2026-12-01: they added it up +12.3 and +14.1 dB), on what goes into the room only; the dry sound passes
    untouched. `testBloomShimmerQuality` holds all four to no offset out.
  - **Cost**: BLOOM 88.7 M to 40.6 M instructions a second, SHIMMER 64.1 M to 34.7 M (callgrind, a second of noise,
    `reverb_study --one`); the swell at rest is two weights a tap worked over a stretch four at a time (9.7 M of
    BLOOM's), moving it is worked tap by tap a sample, as before. Memory a copy: BLOOM 1,177 KB to 928 KB (the swell's
    ring its own length, not a power of two), SHIMMER 228 KB to 253 KB. `measured.md` has the rest.
- **WAH (FILTER) and PITCH (MOD), 2026-11-24.** WAH's level is followed every sample (louder of left
  and right, in fast, back slowly) but its corner is aimed once a TICK from the level then and slid to
  (`Slide`), as VOWEL's; its low-pass is made up by `1/sqrt(Q)` so RESONANCE does not make it much
  louder. It sleeps after a tick with nothing in and the filters under kQuiet, the level with them, and
  wakes with the level at zero. **PITCH plays one head at a time; at a splice the next starts where its sound
  matches** (2026-11-24, after 0.877 shipped two heads half a GRAIN apart with triangle fades: out of step on
  some notes, 35 of 216 held notes dipped over 6 dB, 784 Hz an octave down 19.2; `testPitch` played only 440 Hz,
  a lucky one). The next head starts a GRAIN on and up to 25 ms more (`kReachSeconds`), at the best correlation (rough
  on sums of 8 over every 8th place, then fine within 4 at full rate, left and right added), and the two cross
  in 5 ms. **The search is spread over ticks**: it starts 32 ticks before the splice and does a 32nd a tick,
  three at most (in one go, 10.8 us on the desk); late, a head shifting down waits for it (and for its place to
  be behind the newest sample: GRAIN turned shorter put it at the line's start, -6.8 dB), one shifting up takes
  the best so far. The spreading changes no sample, so `testPitchMatched` holds it by the clock (the slowest
  tick against the middle one). **Shifting up, the line is fed through a 4-pole low-pass** (wet only) whose
  corner reaches the top of the band as the speed comes to 1, so it comes on with no step (at 0.45 of the rate
  it read a corner 5 times the steady one). The speed is worked out once a TICK from where PITCH and FINE are
  gliding to, in semitones, so a click of PITCH slides. Its line holds 0.17 s (8192 samples, as before); it
  sleeps only after 4 s of nothing AND once every place in the line has been written as zero and the low-pass
  is at rest, and wakes with the write place at 0 and the head half a GRAIN back, so a render is the same however
  long the silence was. At 0 shift the wet is the dry half a GRAIN late: a comb against the dry, as any shifter.
  `testPitch` measures the new pitch by band level against the input (a zero-crossing count is thrown by the
  splices); `testPitchMatched` the held level, the fold-back, the house rules (PITCH had not been through
  `holdsTheRules`). 10 mutants killed. **A search is kept only while its splice is near** (review, 2026-11-25):
  sent more than twice as far off as a search starts (GRAIN turned longer, the speed slowed) it is dropped, and at
  a stop (PITCH and FINE at 0) it is forgotten. Kept, a note played since crossed out of step at the next splice,
  9.4 to 9.9 dB, and a search caught half done by the stop went on reading a line written over since, 11.8
  (`testPitchStaleSearch`). The review's own test, one note held through the stop, could not see it: a place
  found on a held note stays in step with it. A held setting renders the same to the bit as before. 4 of 5
  mutants killed; dropping at once at 34 ticks (not twice that) lives: a search started again is paced to the
  speed then, which only fell, so it still finishes in time; the two only saves the work.
- **BAND (FILTER), 2026-11-24: one EQ band anywhere**, EQ's state-variable filter and Simper's sums per
  SHAPE (BELL with proportional Q, k = 1 / (Q A), so a cut is the lift upside down; NOTCH m1 = -k; the shelves
  with g over / times the root of A, so FREQ is the shelf's middle, half the gain there). **A shelf's Q is held
  at 2** (at 30 full-scale noise came out 19 times as loud) and its reading says so; NOTCH's GAIN reads "-". A
  change of SHAPE fades the numbers (g, k, m0..m2: each step between is a filter that holds) over 30 ticks, one
  fade at a time. At 0 dB a BELL or a shelf is the sound to the bit, so the generic "every setting does
  something" check exempts FREQ, Q and SHAPE (testBand moves each). 15 mutants killed.
  **The BELL is matched** (Vicanek 2016, `bellOf`; 2026-11-24, after 0.883 shipped it plain). On g = tan(pi f /
  rate) a bell's gain at 24 kHz is held at 1, so one set high was squeezed back to 0 dB there ("cramping": 16 kHz
  Q 1.5 was 6.0 dB off the analogue up to 20 kHz, 20 kHz Q 4 7.0; now 0.8 and 1.0, the worst anywhere 2.1). Its
  poles are the analogue's own and its gain the analogue's at 0 Hz, FREQ and 24 kHz, written in the same g, k,
  m0..m2 (Slide and the SHAPE fade untouched); a cut is the matched lift upside down; 0 dB is the plain numbers to
  the bit. **Double, on the tick only** (nothing at rest; Vicanek's own sums cancel in float). It keeps svfG's 0.45
  ceiling (past half the rate a cut runs away). A song's BELL moves under 0.1 dB at 1 kHz and below (Q 0.7 up), up
  to 7.7 dB at 20 kHz, toward the analogue curve the FX picture already drew. `testBandMatched`; 6 mutants killed.
  - **FREQ's D-pad push is a thirtieth of its range, and it starts on one** (gesture audit G19, 2026-11-25;
    `pushes` 30 in its row). FREQ is 20 * 1000^v, so a twentieth was 1000^0.05 = 1.41 times, HALF an octave,
    not the third the comment said: the points near hum were 39.9, 56.4 and 79.6 Hz, and the start, 0.5663,
    was on none, so the D-pad could not come back to 1 kHz. A thirtieth is 10^0.1, the decade third octave
    (0.08% off 2^(1/3)): the points are 20 * 10^(k/10), 50.2, 63.2, 79.6, 100 ... 1002 Hz. **The start is
    17/30** (1002 Hz, reading 1.0 KHZ), so B's usual value and the D-pad's point are one number. 60 Hz falls
    between 50 and 63 (the stick, or a semitone step if exact 60 Hz hum ever matters more than the series).
    BAND had shipped that day, so its start could move; a song file writes every setting, so a saved BAND
    keeps its own. 17/30 does not survive the song file's %.6g to the bit, as a twentieth does: it comes back
    a hair off, which reads the same, steps the same (the push's 0.001 slack) and is `sameAsText` to undo.
    The picture's fallback reads the table's default (it was a copy of 0.5663). No other row has `pushes`, so
    no other setting's push moved.
- **LIMITER's hold and SNAP's window, 2026-11-25** (`docs/plans/effect-quality.md`; the owner approved the change
  to old songs and presets that use them). Both read a level through `SlidingMost` (`fx/most.hpp`): the most of the
  last N pushes, a queue of the ones that could still be the most, in a fixed array that is the effect's own (made
  with it, never on the audio thread); each push the same work on average. LIMITER's own queue was that code; it
  moved there unchanged: with the hold at 0 it renders the old LIMITER to the bit (that mutant gives back every old
  figure in testLimiter).
  - **LIMITER holds the turn-down 10 ms after each peak** (`kHoldSeconds`): the need is held at its most over the
    3 ms look ahead, one more and 480 samples, then lets go at RELEASE. **Still exactly 3 ms late** (the line is not
    touched). A wave with its peaks (either way up) under 13 ms apart, any note over about 39 Hz, is never let go between
    them. A sine at half scale 12 dB into a ceiling at -6 dB, harmonics 2 to 9 under the note: 50 Hz at RELEASE 20 ms
    -26.9 dB (4.5%, a buzz on a sub) before, -171 after; 100 Hz -41.8 / -52.7 / -71.8 (20 ms / 96 ms / 1 s) before,
    -165 at all three. A note slower than the hold is still let go between its peaks, so RELEASE still bends it, less:
    20 Hz -17.2 / -24.9 / -42.0 before, -25.5 / -31.8 / -48.3. **testLimiter's `shareFast > share` was rewritten to
    what the hold means**: at 100 and 50 Hz every RELEASE is clean; at 20 Hz, past the hold, the short RELEASE still
    bends more than 96 ms, and 96 ms more than 1 s. The hold is pinned to the sample (480, an offset under one click).
    **The price, at the same GAIN** (+6 dB into -2 dB): a dark mix 0.60 dB quieter at RELEASE 20 ms, 0.31 at 96 ms;
    bright hits four a second 1.32 and 0.48 (the model said 0.3 to 1.3). **A click more GAIN (+7 dB) wins little
    of it back**: dark 0.01 and 0.02 dB, hits 0.27 and 0.09; the extra goes into the turn-down (testLimiter pins it). `kHoldRing` 4096 (the 3 ms and the hold up
    to 314 kHz: `SlidingMost` takes `back` up to N - 2, since a push writes before the oldest is dropped;
    `testSlidingMost`): the queue is 32 KB a LIMITER where it was 8 KB. Its sleep is as it was: `down_` at 0 means all the
    hold holds is zeros; `clear()` (sleep and `reset()`) empties it.
  - **SNAP reads the level as the biggest of the last 14 ms** (`kWindowSeconds`; its peak reading lets go, 20 ms,
    only after that). On a note over 36 Hz the reading holds still: harmonics 2 to 9 of a steady 50 Hz sine at
    SUSTAIN +100% -27.5 dB before, -175 after (40 Hz -22.7 to -28.5 before at the four corners, -169 to -171 after;
    100 Hz -32.5 to -36.2, now -165 to -167; 1 kHz -69 to -71, now -151 to -160). An 808's tail (50 Hz at half scale falling
    29 dB a second, SUSTAIN +100%) moved 2.26 dB within each turn, now 0.19 (100 Hz 0.93, now 0.07). Under 36 Hz it
    still bends, less (30 Hz -23.6 before, -49 now). A hit on its own is within 0.27 dB of before at every stretch
    (testSnap's table, now to 0.01 dB). **14 ms is Claude's pick, 2026-11-25, open to the owner**: the research named
    15 to 20; at 15 the 20 to 40 ms stretch of a hit at ATTACK +100% moved 0.32 dB, over the 0.3 the brief pinned, and
    at 14 every stretch is within 0.27 and a note's peaks are in view down to D1 (36.7 Hz); 12 and 13 ms gave 0.20 and
    0.24 dB but reach only 42 and 38 Hz. **What it costs a player**: hits under 14 ms apart are read as one (the second
    of two equal 3 ms bursts turns its first ms up 0.08 to 0.24 dB beyond the first's, where it was 0.51 to 1.37); and
    in a busy pattern each hit starts over a tail read 14 ms late, so a little louder, and cracks less. Sixteenths at
    120 BPM of a drum falling 60 dB in 0.3 s, the first ms of each hit: +3.33 dB at ATTACK +100% (+4.33 before), +1.58
    at +50% (+2.07); eighths +10.52 (+11.00). The manual's SNAP line says so. `kWindowRing` 2048 (up to 146 kHz):
    16 KB a SNAP. Asleep it forgets the window: it can fall asleep within 14 ms of sound under kQuiet, so `endTick`
    clears it, and so does `reset()` (testSnap wakes one with sound fainter still and holds it to a fresh one).
  - **Nothing else moved**: `effects_test --print` the same before and after (the 40 pinned renders, the maths line,
    the song). `--measure` before and after: only LIMITER's and SNAP's lines moved (testLimiter, testSnap, their
    glide, sweep and swept rows, and each fade into SNAP in testSwapFade, 0.01 of a step more: from NONE 1.34 now
    1.35, held still 1.04), besides the clock's timings. Pinned figures that moved: testSnap's "turned at once" table (corners 0.86 to
    0.94 now 0.99 to 1.00: the steady sound under them no longer wobbles), LIMITER's GAIN turned at once (down
    1.02 / 1.03 now 1.00 / 1.00, up 1.07 now 1.09; within testLimiter's 10%).
  - **Factory presets whose sound changes**: the three with a SNAP, HARD / Snap Acid (ACID), BASS / Slap Snap
    (FM-6), PREPARED / Rubber Mute (PHYSIC); not measured one by one. No preset holds a LIMITER; `bench`'s typical
    song has one on its master (a timing only). Any song with a SNAP or a LIMITER turning down changes.
  - **Cost** (`bench`'s `effect()` in a scratch program linked against the engine before and after, 60 rounds in
    turns, best / middle, % of one desk core): LIMITER at its defaults 0.050 / 0.057 before, 0.047 / 0.057 after; at
    +20 dB 0.13 / 0.15 and 0.12 / 0.15; on a 55 Hz bass at +20 dB 0.175 / 0.196 and 0.171 / 0.197: **no change** (the queue was there;
    a longer one does the same work a sample). SNAP 0.084 / 0.093 before, 0.108 / 0.123 after (ATTACK turned all the
    while the same); on a 55 Hz bass 0.118 / 0.132, 0.143 / 0.174: **+0.025 to 0.04%**, so +0.3 to 0.8% of a handheld
    core a SNAP (x13 to 20; not timed there). Both stay under the 0.15% line.
  - testLimiter and testSnap together run in about a second, as before (`underTheNote` reads harmonics 2 to 9 against
    the note; harmonicShare sums every harmonic to 24 kHz for its "all", 1,200 of them at 20 Hz, and with it the new
    low notes took the two to 10 s). 13 mutants, 13 killed
    (the hold at 0, at half, doubled, without the look ahead; the window at 0, 10 and 20 ms; `clear()` without the hold,
    `reset()` and the sleep without the window; the queue's window one shorter, its back not popped, its front not
    returned); the sleep one lived until the faint-wake check was written.
- **FUZZ's average, 2026-11-25** (`docs/plans/effect-quality.md`; the owner approved the change to old songs and
  presets that use it). Each sample at twice the rate is bent by the clip's AVERAGE between where the sound is and
  where it was the sample before, (F(u) - F(was)) / (u - was), F the clip's area from 0: first-order antiderivative
  anti-aliasing (ADAA). The area is FUZZ's own (`fuzzArea` beside `fuzz` in `fx/fuzz.cpp`; nothing else bends by that
  curve), and so is the side that averages (`BendSide` in `fx/bend.hpp`: only FUZZ used it). FOLD's `BendSide4`,
  SATURATE's halfbands and `bendLevel` are not touched; FUZZ's level is still evened out on the clip itself
  (`bendLevel`): the reference sine reads as it did to 0.01 dB, a held 220 Hz note at half scale 0.01 dB quieter; what
  is high moves (8 kHz through TONE 0.3 dB down, noise 0.15 across 0.4 dB down: the top's cosine).
  - **What it does** (`testFuzz`: a saw about 0.3 at its peaks with its harmonics under 20 kHz, as the scratch model
    had (Claude's pick, 2026-11-25, of what to pin: the full saw is pinned beside it), at FUZZ's usual settings;
    everything that is not a harmonic, under 19 kHz, against the harmonics): 887 Hz -27.8 dB before, -46.6 after
    (under 12 kHz -30.1, -52.7; the scratch model, before TONE: -30.6 and -49.7, four times the rate -39.3); 223 Hz
    -37.4 / -56.1; 443 Hz -32.5 / -51.3; 1777 Hz -25.8 / -44.7; 887 Hz at FUZZ 35% -32.5 / -50.1, at 100% -25.6 /
    -44.1. **A saw with every harmonic to 24 kHz gains less: -26.1 / -33.5.** Its harmonics over 19.2 kHz come out of
    the way up (`halfband.hpp`) as images between 24 and 28.8 kHz, only partly taken out there, and the clip mixes
    them with the note's own harmonics down between them (the loudest, at 10746 Hz, is 48 kHz less 42 x 887). No
    average of the clip reaches those; only less of the input over 19.2 kHz would (a steeper way up, or a low-pass
    before it). Not built: it is the owner's question, not this batch's.
  - **In double, divided in float.** Far out the area is as big as u (up to about 300 after the push), so in float the
    difference of two areas is lost to rounding; in double it is good to about 1e-9 over `kBendNear` (1e-4), under
    which the clip at the middle of the two is used instead (the two agree to about 1e-9 there). The difference is
    then divided in float (good to 1e-7; the quicker division). **A GATE that glides changes the curve**, so the area
    to the last point is taken again on the new curve (`shape`): two areas of two curves over a small distance are
    anything.
  - **The plain sound is kept in step** (Claude's pick, 2026-11-25, open to the owner: the all-pass, not the plain
    sound averaged as the wet one is). The average is half a sample late at twice the rate (a quarter at the plain
    rate). The plain sound goes up, through an all-pass half a sample late (Thiran's, 1/3) and down: in step within
    0.9 degrees at 12 kHz and 4.5 at 20 kHz, and as loud at every pitch. `testFuzz`'s MIX 50% check at 12 kHz reads
    0.02 dB from "in step" (0.01 before), and is now held to 0.06 (it was 0.3): the plain sound as it was, a quarter
    of a sample early, reads 0.16 out; the plain sound averaged as the wet one is reads 0.26 out, in step but 0.69 dB
    quieter at 12 kHz (2 dB at 20 kHz), which the plain half of a MIX should not be. **The wet sound is that much
    softer at the very top**: the price of the average (0.7 dB at 12 kHz, 2 dB at 20 kHz).
  - **Small numbers** (Claude's pick, 2026-11-25, open to the owner: every sample, for about 0.07% of a desk core,
    over settling only the stages that were seen to need it). The side's stages are settled every SAMPLE now, as
    `BendSide4`'s are; on the tick, a stage whose input stopped at once fell from a difference far under 1e-20 to a
    number too small for a float to hold (the plain sound's way down; holdsTheRules' TooSmall saw it). And the middle
    of two points under kNothing is nothing before the clip's lower side squares it (far apart the areas are in double
    and need no such care; a flush of what comes in as well was tried and is not needed: that mutant lives). **At GATE
    0 the clip did that before the average**: a click, a click in sound too small to hold, and noise then silence each
    made a number too small for a float, at FUZZ 0, 70% and 100%, MIX 50% and 100% (all 18 cases, `testFuzz`;
    holdsTheRules turns GATE to 50%, where the step hid it). Now none does.
  - **What moved**: `effects_test --print` the same before and after (the 40 pinned renders and the maths line).
    `--measure`: only FUZZ's lines moved (testFuzz's own; the sweep, swap and "bounded" lines with FUZZ in them; the
    rest differ only in clock timings). The sweep table's FUZZ row: FUZZ turned 21.3 to 18.8, TONE 14.7 to 14.4, GATE
    11.1 to 10.8, MIX 10.1 to 9.7, held still 10.3 to 9.9 (the average rounds the clip's corners). testFuzz's tables
    (old -> new, dB): TONE's scoop at 8 kHz -18.8 -> -19.1 (TONE 0%), +1.2 -> +0.9 (50%), +5.2 -> +4.9 (100%), at 3 kHz
    +0.2 -> +0.1 (50%), +4.4 -> +4.3 (100%): the average's cosine; across the keyboard A6 / A7 at TONE 50% -5.8 / -4.4
    -> -5.9 / -4.5, at TONE 100% -1.5 / -0.3 -> -1.6 / -0.4. LOPSIDED and QUIET OR LOUD did not move at their one
    decimal. The fold-back under 12 kHz on the 887 Hz saw (-30.1 -> -52.7) is pinned now (`under12k < -50`). **Presets that
    change** (FUZZ in slot 1): ACID's Fuzz Line, Dub Smash and Fuzz Square; FM-6's Wasp; JAX-EP's Sync Scream and Fuzz
    Lead; PHAZED's Fuzz Lead; PHYSIC's Broken Kalimba. No kit or built-in song holds a FUZZ.
  - **Cost** (`bench`'s `effect()` copied into a scratch program linked against the engine before and after, six
    rounds in turns on a quiet desk, the best of each; `bench` has a FUZZ, GATE TURNING row now): FUZZ at its usual
    settings 0.186% of a desk core before, 0.425% after; TONE turning 0.236 / 0.475; GATE turning (the area taken
    twice a point) 0.277 / 0.504; quiet sound (noise at 0.02, so the lower side's logarithm at every other point)
    0.270 / 0.547; FUZZ 0 0.256 / 0.543. **+0.23 to +0.29% of a desk core: at 9 to 16 times for an effect
    (measured.md), +2 to +5% of a handheld core per FUZZ, about twice the research's +0.8 to 2%.** Where it goes (a
    scratch variant of each, the same desk): settling every sample about 0.07, the plain sound's own way up and down
    about 0.07, the rest the areas and the divisions (cachegrind: 90 M instructions to 171 M for 3000 blocks, the
    mispredicted branches the same, 0.65 M: the clip branched as much). Tried and not kept: a settle without branches
    (more instructions on the desk), `__restrict` on the block (the same instructions: the four halfbands do not fit
    in registers whatever the compiler is told). Not tried: leaving the plain sound out at MIX 100% (half the
    presets): it would have to start again from nothing when MIX moves, under the glide.
  - **Tests** (`testFuzz`): the fold-back table above; the area's slope against the clip and its joins; `BendSide` by
    itself (its average far apart and near, a curve turned between two points, its plain sound's lateness and level
    against a straight line's average at 12 kHz); MIX 50% in step to 0.06 dB; nothing too small to hold at GATE 0;
    reset() in the middle of a note plays on as a fresh one. The new tests fail on the old FUZZ (linked in by hand):
    the area (none), the fold-back pins, and all 18 small-number cases. 20 mutants: 18 killed (the area's four pieces
    and its lower side's square; the curve turned and not taken again; `kBendNear` at 0.1 and at 0; the near case at
    the end, not the middle; the last point not kept, or kept through reset(); the plain sound with no half sample, or
    a third of one; each per-sample settle left out; the middle not flushed; the division off). One lives: halfOut
    left out of loudest() (lateDown follows it, as the dcOut note says), kept so the side is right by itself. One
    lived and its line was taken out: a flush of what comes into the clip as well as of the middle (the middle's alone
    holds every small-number case).
- **HALL bends every line, 2026-11-25** (history: HALL was rebuilt on the 16-line engine on 2026-12-01, next to last
  bullet of this file; what follows is the 8-line HALL) (`docs/plans/effect-quality.md`; the owner approved the change to old songs
  and presets that use it, and HALL is on the SPACE bus of every new song, so every song that sends there changes).
  All eight lines are bent, not two: 0.4 ms either way as the two were, each at its own rate (`kBendHz`, 0.31 to 0.67
  Hz, none a whole multiple of another) and from its own place on waking (an eighth of a turn apart), so no two move
  together. The tank's way (`tank.hpp`): each bend is a turning pair, worked out every `kBendEvery` (8) samples counted
  from waking, with the four weights of each line's read, held till the next.
  - **What it does: a long tail no longer rings on the same notes.** A reverb that stands still is a set of notes (its
    modes); the same few stand out of its spectrum second after second, and are heard ringing on. The usual measure,
    the loudest note against its neighbours in one window, reads 10 to 13 dB in any tail, standing still or not (the
    effects plan found that it says nothing). What does tell is `ringOnOf` (`tests/measure.hpp`, new): the spectrum's
    fine structure (each 0.73 Hz bin against its neighbours within 40 Hz) in windows of a second at 1 to 5 s, and how
    alike every two of them are (1: the same notes stand out a second or more later; 0: others do), and how far over
    their neighbours the 20 that stood out most in one still stand in a later one. SIZE 60%, TONE 50%, a click:

    | 200 Hz to 3 kHz (100 to 600 Hz) | DECAY 2 s | 5 s | 20 s |
    | --- | --- | --- | --- |
    | no line bent (a scratch copy of HALL) | 0.85 (0.89), 9.1 dB | 0.93 (0.94), 9.8 dB | 0.95 (0.95), 10.0 dB |
    | two lines, until now (the old HALL in this test) | 0.26 (0.62), 3.6 dB | 0.29 (0.65), 4.0 dB | 0.30 (0.65), 4.4 dB |
    | **all eight** | **0.06 (0.31), 1.0 dB** | **0.07 (0.32), 1.3 dB** | **0.07 (0.33), 1.8 dB** |

    Unrelated windows read about 0 and 1.5 dB. It hardly depends on DECAY: it is how far the notes move, not how long
    they last. `testHall` holds the new row (under 0.12, 0.45, 2.5 and 5 dB, which two lines fail every one of).
  - **How deep: Claude's pick, 2026-11-25, open to the owner** (one number, `kBendMs`). Measured on a scratch copy at
    every eight-line depth: 0.05 ms 0.51 to 0.54 alike, 0.1 ms 0.28 to 0.33, 0.2 ms 0.14 to 0.17, 0.3 ms 0.09 to 0.10,
    0.4 ms 0.06 to 0.07 (the low notes 0.84 to 0.88, 0.75 to 0.78, 0.53 to 0.54, 0.38 to 0.40, 0.31 to 0.33). Two lines
    bent 0.4 ms and the other six a little (0.03 to 0.1 ms) read 0.13 to 0.27: no better than eight at 0.2. 0.4 ms
    (the two lines' depth, kept) is the one that halves the low notes' ringing, where a piano's and a pad's notes are.
    **The price is the held sine's wander** (`kHallWander`): a held sine sits between the room's notes, and a room whose
    notes move moves them past it, so its level there rises and falls. At the usual 2 s, 1 kHz, it was 4.86 dB (34
    times up in 40 s) and is 30.6 dB (60 times). How far does not grow with the depth once the ringing goes: 0.12 ms
    reads 31.7 dB, 0.2 ms 34.4, 0.4 ms 30.6 (at 440 Hz 6.6, 10.1 and 23 dB; at 220 Hz 12 dB at 0.4 ms). Under 4.86 at
    2 s needs about 0.03 ms on all eight (0.05 ms already reads 6.7 dB), and 0.05 ms still reads 0.51 alike: twice
    the ringing two lines had. For the eye: the old
    HALL already wandered 26 to 39 dB at DECAY 7 to 20 s, BLOOM and SHIMMER (every line bent 0.12 ms) 13 dB at their
    usual 2 s and 24 to 43 dB at long DECAY, PLATE 7 dB. The pitch: each line's bend moves at most 2.9 cents a trip
    (0.67 Hz).
  - **Every 8 samples, held: Claude's pick, 2026-11-25, open to the owner.** A held read moves in steps, and the steps
    are a faint buzz either side of a held tone, at the rate they come (TONE 100%, 1 to 8 kHz, against the tone):
    every 16 (the TICK, as the tank) 51 to 68 dB down, **every 8 56 to 74**, every 4 61 to 81; the weights slid sample
    by sample (worked out at both ends of 16 on the same whole samples, the middle held where it crosses one) 85 to 95,
    the measure's floor. Desk cost of HALL, the same runs (best of seven, `bench`'s way): before 0.177%, every 16
    0.194%, **every 8 0.200%**, every 4 0.23%, slid 0.245 to 0.250% (laid out tap by tap no quicker), the bend worked out
    every sample 0.312%. Slid was a quarter more again for 20 dB under a buzz already 56 dB down.
  - **The same however it is cut into blocks, settings at rest** (the rule above): the bends count from waking (8 at a
    time), and the room falls asleep and wakes on its own SAMPLE (a quarter of a second of nothing coming in and
    nothing over kQuiet going round, counted a sample at a time; woken by the first sample worth the name). A call can
    start part way through 8 (its weights are the effect's, not the call's). A setting turned still glides a call at a
    time (the owner's call on HALL and eight others, above: not changed; an owner question whether HALL's should move
    to the tick now its sound has changed anyway).
  - **What else moved, all HALL's own** (`--measure`; `--print` the same before and after: the 40 pinned renders, the
    maths line and the song line). Each line is read between samples now, which dulls the very top a hair each trip
    (Lagrange's cubic: 0.2 dB at 8 kHz at worst, by where it reads), so the top of a long tail dies a little sooner:
    TONE's table at 14 kHz 0.59 / 0.66 / 1.16 s became 0.52 / 0.58 / 0.94; at 8 kHz and under within 5%; at 8 kHz
    against DECAY 0.23 to 0.46 as long (0.31 to 0.45), the smallest room at 20 s the most (it makes the most trips).
    Held white noise comes out 0.3 to 0.7 dB quieter (2.1 to 4.4 dB under it, from 1.6 to 4.2). The 80 Hz RT60 of the
    smallest room at 0.86 s reads 12% short (its band holds about seven notes, and bent they beat as they fall: the
    check there is 13%). Echoes in the first 100 ms 640 to 1210 (650 to 1270). A held sine at 39 pitches, MIX 50%:
    -10.5 to +2.3 dB (-15.9 to +2.9: the moving room evens its notches out). The 500 Hz fall strays 1.4 dB from a
    straight line (0.6). The sweep row: DECAY 0.96 to 0.91, TONE 0.80 to 0.77, held still 0.69 to 0.67; the loudest
    sample from full-scale noise 2.6 to 2.4.
  - **Tests changed, and why.** The turn test (`kHallTurn`) now takes "steady" as the roughest of before, after, AND
    the same room held all along where the setting was turned to: at DECAY 20 s a held 100 Hz sine's largest step
    wanders 0.0018 to 0.0112 by itself, and DECAY turned up read 1.47 "of the steady one" from that alone (0.87 now).
    SIZE LANDS is held against two rooms large all along with the same past (all four woke on the same sample, so
    their bends are alike), for half a second, not against a fresh room up to the first bent line: it now covers
    every line, 7.5e-9 apart.
  - **Presets that change: 68 hold a HALL** (DECAY 2.0 to 8.6 s): CLOUD's Slow Swell; FM-6's Motor Vibes, Clang Ring,
    Chime Cluster, Glass Pad, Vowel Choir, Harp Mirror, Laser Rain, Wind Organ, Descent Space, Backwards Garden, Church
    Pipes, Section, String Drone, Pipe Drone; JAX-EP's Warm Pad, Velvet Fifths, Choir Of Saws, Tidal Pad, Dark Matter,
    Sunrise Swell, Ensemble Strings, Tremolo Strings, Cinema Strings, Octave Strings, Distant Section, Soft Horns,
    Fanfare Fifths, Low Brass, Swell Brass, Bell Keys, Reverse Pluck, Metal Bells, Sync Pad, Gong Metal, Night Wind,
    Frozen Choir, Static Drift, Night Drive, Video Strings, Power Ballad, Swell And Fall, Slow Morph, Pipe Organ,
    Church Organ, Metal Bell; MORPH's Slow Vowels, Glass Bell, Comb Drone; PHAZED's Night Flute, Choir Hall, Bell
    Hall, Organ Drone, Wind Drone; PHYSIC's Tine Pad, Breath Choir, Ghost Harp, Gong Wash, Bonang, Gong Ageng, Ombak,
    Slenthem Dub, Koto Rain, Backwards Chimes, Phaser Marimba, Warp Bells, Filter Tide, Glass Keys. **40 more send to
    SPACE without holding a HALL**: ACID's Space Line; CLOUD's Backwards River, Cathedral, Bloom Choir, Warm Grain Pad,
    Hall Pad; FM-6's Suitcase, Reed Piano, Worn Celeste, Dub Sub, Shimmer Bells, Glass Bowl, Pan Dub, Saw Drift,
    Breathy Flute, Radio Ghost, Pitch Steps, Feedback Tide, Soft Horns, Chime Drone, Orchestra Drone; JAX-EP's Singing
    Lead; MORPH's Warm Strings, Drift Bells, Ratio Tremble, Ratio Bell; PHAZED's Dusty Keys, Bell Piano, Velvet Pad,
    Slow Sweep, Harp Space, Vibe Tremolo; PHYSIC's Bowed Glass, Singing Bowl, Fold Bell, Gender, Hand Pan, Dub
    Kalimba, Worn Music Box, Timbre Walk. They change in any song whose SPACE holds a HALL, as every new song's does.
    (47 send to SPACE in all; the other 7, FM-6 1, JAX-EP 4, PHYSIC 2, hold a HALL too and are in the 68.)
  - **Cost.** Desk, `bench`'s `effect()` copied into a scratch program linked against the engine, the old HALL and
    the new in turns, best of seven: at its usual settings 0.175 to 0.181% of a core before, 0.197 to 0.204% after;
    TONE above 50% 0.193 to 0.198%, 0.228 to 0.235%. `bench` itself, two runs each in turns on a desk at load 5 to 14:
    HALL 0.29 / 0.18% before, 0.20 / 0.20% after; the whole-song rows moved more with the load than with HALL (the
    busiest song on the audio thread alone 16.6 / 19.4% of a block before, 21.7 / 18.0% after; with 3 helpers 13.6 /
    14.6%, 13.3 / 13.3%). **So instructions** (callgrind, `bench --profile NAME 1`, one second of sound, desk -O3):
    the busiest song 1,404.9 M before, 1,437.3 M after (+2.3%), its six HALLs 168.1 M to 201.7 M (+20%); the typical
    song 417.0 M to 422.4 M (+1.3%), its HALL 27.8 M to 33.3 M. **Not run on the handheld.** At 13 to 20 times the
    desk, +0.02% of a desk core is +0.3 to 0.5% of a handheld core a HALL; by instructions, if the busiest song is the
    plan's guessed 150% of a core at 1,405 M, +0.6% a HALL and +3.5% for the busiest song (the research guessed +0.3
    to 1.3% and +2 to 8%). The memory is what it was (the lines' ring already held the bend).
  - **Tests that fail on the old HALL** (linked into effects_test by hand): 18 checks: the ringing at all three
    DECAYs, all four rooms cut four ways, the wander, the 14 kHz TONE pins, the turns, SIZE landing (6.2e-6 apart).
    **Mutants**: 20. 19 killed: two lines bent, half the depth, one rate for all, all from one place, the bends not
    started again on waking, a sound not starting the quiet count again (`testHall`'s click 100 samples before a
    faint-woken room would sleep: it lived until that test was written), waking at the call's start, a step of the
    bends at every call, a read a sample further, whole samples only, the count started again each stretch, the
    asleep MIX-0 test turned over, no bend while SIZE glides, the bends every 16 samples (it lived until the buzz test
    was written), and three in `ringOnOf` (the later window not read, the neighbours not taken out, only the windows
    next to each other compared: it lived until the sliding notes), and **the turning pairs never put back on their
    circles** (it lived until the twenty-minute test) and the count to the next putting back never started again. A float pair turned for ever drifts off it: 0.97 to 1.01 of its
    depth after 150 s, 0.82 to 1.05 after 20 minutes, 0.51 to 1.31 after an hour awake. Every bend rate is a whole
    hundredth of a hertz, so the room comes round every 100 s: `testHall` holds a 1 kHz sine 20 minutes and 50 s
    and holds seconds 1210 to 1250 against 10 to 50. Put back, 2.0e-4 apart (the sound 0.14 across); never put back,
    0.24 (and the wander 28.8 dB). About 3 s of the desk. **One lives**: the pair put back by 1 / (c^2 + s^2), not its root
    (3.3e-4): it keeps each pair within a step of its circle, which is all the putting back is for.
- **ROOM and HALL on one 16-line engine, 2026-12-01** (`fx/fdn.hpp`; the study and its numbers:
  `docs/plans/reverb-quality.md`, R1 and R2; owner: "go with the best version", no song owed its old sound). Both were
  rebuilt IN PLACE: kinds 4 and 7, words `reverb` and `hall`, places, setting names and scales are the old ones, so
  TYPE carries and saved settings land as before; the sound is new. `kNewSongBus` still names `Hall`, so the SPACE
  bus of a new song has the new one with no change there.
  - **The engine**: gap (pre-delay) -> six smearing stages a side (0.8 to 8.4 ms, gain 0.65) -> eight early echoes
    a side read from the smeared sound (each a burst), six from their own side and two crossed (`kFdnCrossed`), so a
    sound's side is heard first (2.3 to 3.8 dB in the first 50 ms) and the late sound fills both alike. The lines:
    16, a geometric spread (HALL 23.75 to 111 ms at SIZE full, x 0.4 to 1 by SIZE; ROOM 14.5 to 61.8 ms, x 0.35 to
    1), each bent by its own turning pair (rates whole hundredths of a hertz, 0.31 to 1.01: the room comes round
    every 100 s), read between two samples on a straight line; two shelves each (highs above the shape's corner last
    `highs` of the time, lows under 250 Hz `lows` of it: Jot); a 16 x 16 Hadamard; the sound fed in L to the even
    lines, R to the odd, signs mixed; the tail out of two rows of the mix (lines 5 and 10: unrelated, ICC 0.0).
    **A voice (`FdnVoice`) and a shape function are all that make a ROOM a room and a HALL a hall.**
  - **Bends: HALL 0.3 ms, ROOM 0.2 ms (Claude's pick, open to the owner).** The trade is the one of 2026-11-25:
    deeper bends move the tail's notes more (`ringOnOf` alike 0.20 at 0.15 ms, 0.16 at 0.2, 0.13 at 0.25, 0.10 at
    0.3; the 8-line HALL 0.06) and widen a held note (a 1 kHz sine 2.0, 2.0, 2.7, 3.3 Hz; the 8-line HALL 5.3).
    Averaged over eight clicks at other bend phases, 0.3 ms also read best on the study's ringing (5.81 dB) and
    flutter (7.9). The fall's bumpiness (env SD) is 1.0 to 1.05 at every depth (the study's line is 1.0; the old
    HALL 1.09). ROOM's shorter lines make more trips, so 0.3 ms there read 6.7 Hz wide: 0.2 ms, 3.3 to 3.7 Hz.
  - **Levels**: the tail's level and the feed are per voice (`out`, `feed`), the feed times sqrt(2 s / the time)
    and the lines' share of full size to the half (a held sound about as loud at any setting: HALL's held noise
    -5.9 to -8.9 dB, a 3 dB spread). The study's chord at the usual settings: HALL -0.7, ROOM -1.1 dB against what
    went in (the old HALL -1.0); ROOM at SIZE full peaks -1.9 dBFS (the old ROOM +0.4: it clipped).
  - **What follows from SIZE glides**, and SIZE itself sets off gently (two Glides one after the other, 0.05 s
    each, as `svf.hpp`'s `Gentle`): a plain Glide moves fastest at once, and ROOM's longest line then moved 20
    samples in the first 64, a kink in the pitch bend that the study's click test read +4.3 dB over steady. Gently,
    -2.1 to +0.1 dB. The early echoes' places slide too (`tap_`, whole samples at rest, as the lengths and the gap):
    read at the exact place only while moving, each jumped up to half a sample as a glide began and ended.
  - **MIX at 0 is the sound as it came, to the bit**; at any other MIX the dry sound is the cleaned one (under
    kNothing: none), so a sound too small to hold never reaches the output through the dry path.
  - **How it is cheap**: F4 (GCC's and clang's 16-byte vector type: SSE here, NEON on the handheld, checked by a
    cross-compile with the handheld's clang flags: `fmla`, `zip1`/`zip2`, lane loads and stores) for the 16 lines
    four at a time; the mix as 4 x 4 across the groups, a transpose (8 shuffles), 4 x 4 again, written back turned
    over (each line is stored by itself anyway). **The way in (gap, smearing, early echoes) does not hear the
    lines**, so it is worked a stretch of up to 64 samples at a time, each smearing stage over the stretch in pieces
    no longer than its own length (no sample of a piece waits on another: the compiler does four at a time). A
    stretch never runs past the first sample the room could fall asleep on, so it falls asleep on a stretch's
    last sample and the way in has not gone past it. Each line's ring is its own length, read and written through
    pointers between the bends' ticks; a stretch ends where any ring would go round. The older of each line's two
    read samples is the newer one of the sample before (one read a line a sample). The bend's `floor` is a cast and
    a compare (`floor` is a call on the desk's x86-64). Before these: 42.6 M instructions a second; after: 29.2 M.
    **The lines are floats on purpose**: half floats (16 bits) were tried on 2026-12-01 for them and PLATE's loops
    (speed-plan.md, "16-bit lines"; branch `lines16-experiment`): 14% fewer L2 misses on the busiest song, 9% more desk
    instructions, no gain on the desk's measure. Not kept until the handheld can time it.
  - **The same however it is cut** (testRoom: 60 s four ways, three rooms; testHall's 150 s four ways), asleep with
    no work and exact zeros (0.14 us a block), no number too small to hold (TooSmall), the same with flush-to-zero on
    or off (`sameFlushed`; the old ROOM made about 11,800 denormals in 30 s).
  - **Tests**: testReverbQuality (the study's measures as bounds, `tests/measure.hpp`'s `echoDensity`, `fineOf`,
    `bumpsOf`, `c80Of`, `fallOf`; the click test; the 1 kHz width; ROOM's balance and headroom; both levels), testRoom
    (the gap, SIZE's times, DAMPING, the side, MIX, sleep, cuts, waking, flush), testHall and testReverbTail
    remade on the new numbers (each old figure kept in its comment). Run against the old engine the two new tests
    fail 64 checks. Mutants: `docs/plans/reverb-quality.md`, "As built".
- **A per-sample loop works on locals** (WEAR's `stretch`: up to the tick's
  end, everything the samples change copied in, worked on, copied back).
  Written straight on the effect's own numbers WEAR cost 0.40% of a core; the
  same arithmetic on locals, 0.15% (the compiler cannot keep members in
  registers across the writes to the block). A new effect over about 0.15%
  is looked at this way before it is called costly.
- **A new effect glides every setting** (`fx::Glide` in `fx/glide.hpp`, the one such helper): a
  turned setting slides for about 20 ms and then arrives exactly, so MIX at 0
  is still the sound untouched to the sample. The first block after it is
  made or reset starts where the settings are (`snap`), with no slide. **The old five glide too since 2026-12-01**
  (ROOM rebuilt; FILTER, DRIVE, DELAY, CRUSH: `docs/plans/drive-quality.md`, and the drive family's bullet below).
- **CATCH's memory** (batch S3, 2026-11-25; the whole of it in `drums-and-samples.md`): two 25 s rings made with the
  engine (the mix, and one track named by `setCatchTrack`, fed in `renderTrack` beside the scope), and the last 8 bar
  lines (`barLine`). Nothing is allocated on the audio thread; following no track costs nothing; following one is one
  store a frame (`measured.md`).
- **The drive family on one `Shaper`, and the old FILTER, DELAY, CRUSH gliding (2026-12-01,
  `docs/plans/drive-quality.md`)** (owner: "after the reverbs, do the drive family next"; no song is owed its sound).
  - **The method**: every type is worked at twice the rate (FUZZ: four times, `Shaper4`), each point bent by the
    curve's **average** since the point before, (F(u) - F(was)) / (u - was), F its area (first-order antiderivative
    anti-aliasing). FUZZ had it since 2026-11-25; DRIVE, SATURATE and FOLD since now. **Every curve's area is a
    polynomial in pieces, in double** (no `log` or `exp` a point): DRIVE's, TAPE's, TUBE's and FUZZ's lower side are
    `soft` (tanh within 0.34%, flat from 3.24 with no corner), FOLD's area is as periodic as the folder. A curve that
    can change (FOLD's SYMMETRY, FUZZ's GATE, SATURATE's TYPE) has the last point's area taken again when it does.
  - **The target** (`testDriveQuality`): under 18 kHz, a 1009 Hz sine at 0.8 at least 55 dB under the harmonics and a
    3011 Hz one at 0.25 at least 50, at every DRIVE; the reverb study's 4987 Hz at 0.8 at least 45 at the usual
    settings. Every type meets it; before, DRIVE (-27 / -23 at full), SATURATE HARD and FUZZ did not.
  - **The level rule** (`bendLevel`): a sine at half scale comes out as loud as it went in at every DRIVE, DRIVE
    included now (it fell 7 dB at full); FUZZ at 0.18. Quiet material comes up as DRIVE rises.
  - **Both sides four lanes at once** (`BendF4`, GCC's and clang's vector type: SSE here, NEON on the handheld), lanes
    {left even, right even, left odd, right odd}: the half-band's two chains side by side. The first stage of each
    pair (numbers 0.08 and 0.28) is settled every sample, the second on the tick (a stage shrinks what it holds by
    its number a step: at 0.08, 32 steps from 1e-20 is far under a float; at 0.55, 2e-9 a tick).
  - **The plain sound is skipped at MIX 100% at rest** (every type's usual): `Shaper::hold` keeps the last 128 samples,
    `warmPlain` makes the plain path's memory again from them when MIX leaves 100% (from 64 it was 3e-6 off; from
    128 the same to the bit in testFuzz's case). Decided on the tick, so the same however cut. It was a sixth of SATURATE's cost.
  - **Costs** (callgrind, one copy, a second): DRIVE 13.1 → 19.8 M, SATURATE TAPE 20.8 → 20.8, FOLD 68.9 → 23.0, FUZZ
    41.6 → 38.6, FILTER 3.2 → 8.7, DELAY 2.8 → 6.7, CRUSH 2.7 → 4.7; the busiest song 1,421.8 → 1,421.2 M. Not run on
    the handheld.
  - **FILTER**: CUTOFF and RESONANCE `Gentle` on the tick into a `Slide` of the filter's numbers; MIX a Glide; **a new
    TYPE is a 10 ms fade from the old filter, as it stood, to the new one starting from its memory** (one at a time,
    the last asked for wins); **the DJ filter turns side only where it is not heard** (`heard_` slides to 0 in 6 ms,
    the numbers jump, it comes in again). Not heard and staying so, it forgets, as before.
  - **DELAY**: FEEDBACK, TONE, MIX glide on the tick; **a new TIME or tempo is a 30 ms crossfade** between the old
    read and the new (one at a time, the last wins), so at rest it is the old DELAY to the bit. Nothing under kQuiet
    goes on its line; a line of zeros end to end is asleep (decided each sample).
  - **CRUSH**: BITS, RATE, MIX glide on the tick (BITS as a number of steps); it sleeps by the rest rule (4 s: its
    count is a clock). At rest the old CRUSH to the bit.
  - **Checksums**: FILTER's 16, DRIVE's 6, "delay, moving", "crush, moving" and the whole song remade on purpose; the
    other 19 and the maths line the same.

## The master's order and its top (2026-12-02)

- **The master LEVEL and pan run BEFORE the master's slots** (`Engine::runMaster`, called ahead of the slot loop).
  After them, LEVEL up to x4 pushed a LIMITER's held peaks back over its CEILING into the soft ceiling.
- **`Effect::topsOut()`**: true promises nothing out of `process()` is ever over 1.0. LIMITER says so (its CEILING is
  at most 0 dB). When the master's last slot tops out (an empty slot passes on what came before; during a swap's
  fade both sides must top out), the output takes `hardTop` (a 1.0 guard and NaN to 0) in place of `ceiling()`'s
  tanh from 0.8, so a LIMITER's CEILING is the real top. `engine_test testMasterLimiterIsTheTop`.
- **A frozen file is 32-bit float** (`app/freeze_file.hpp`): nothing clipped at 1.0, nothing rounded to 16 bits. 16-bit
  ones from before still read. `app_test testFrozenFileKeepsEverySample`.
- **Bounces are dithered** (`WavFile::write`, TPDF of one step, the same dice every bounce so a take bounced twice is
  the same file), only on what is sound (one step or more, `kBounceFloor`): under it a sample rounds as before, so a
  file still ends on its last sound and its quiet end stays as quiet (`app_test testBouncing`, `throwapp_test`).

## MASTER: a glue compressor into a limiter in one slot (2026-12-02)

**The owner's calls (2026-12-02):** the device word is **MASTER** (the FX list reads "LEVEL MASTER"); LEVEL's five
types showing "..." in the TYPE row at LARGE is fine; switching TYPE between LIMITER and MASTER carries no settings
(CEILING is a choice in one and an amount in the other). Do not re-propose these.

Owner: "master comp would be cool, but would be nice to turn either side on or off." `fx/master.cpp`, kind 36, song
word `mastercomp` ("master" is a song-file line's own word), a TYPE of LEVEL after SNAP. **Nothing here has been heard
or run on the handheld.**

| Setting | Reads | Does |
| --- | --- | --- |
| GLUE | OFF, 5% to 100% (starts 30%) | the compressor's amount: threshold -4 to -24 dB and slope 0.75 x GLUE^0.6 (1:1 to 4:1) on one curve, a 10 dB knee. **OFF is the compressor out, to the bit** (once what it was turning down has let go and the make-up is back at 0 dB) |
| PUNCH | 0.3 MS to 30 MS (starts 3.0 MS) | the attack; the release is the music's (below) |
| LOUD | 0 DB to +12 DB, **half a dB a push** (`pushes` 24; starts +3 DB) | the limiter's drive, the only setting meant to make it louder. Reads OFF with CEILING OFF (it is the limiter's) |
| CEILING | OFF, -3, -2, -1, -0.5, -0.3 DB (a choice; starts -1 DB) | the limiter's top. **OFF is the limiter out, to the bit** |

- **Always exactly 3 ms late**, whichever side is on, so switching a side never moves the timing. Both OFF: the sound
  3 ms later, to the bit (`testMaster`, `engine_test`).
- **The compressor uses the limiter's look ahead**: it reads the sound as it comes in and turns down what goes out
  3 ms later. So at a short PUNCH a hit is caught before it plays. Its level is COMP's (louder side, 60 Hz high-pass,
  dB); a top's turn-down is **held 15 ms** (COMP holds 12; 15 also covers a 33 Hz C1: at 12 a 40 Hz sine read -67 dB
  of harmonics, at 15 -159), then two followers, the larger wins: FAST (in at PUNCH, out in 60 ms) and SLOW (in over
  1.5 s, out over 1 s). A 50 ms hit lets go in 160 ms; three loud seconds in 2.3 s. Each lets its last half dB go in
  at most one release, so it arrives.
- **Level matched**: the loudness into and out of the compressor (mean squares over 1.5 s, read only while there is
  sound, so a rest is not quiet music) give the make-up, which glides there (1 s, at least 1 dB a second, so it lands;
  12 dB at most). GLUE 30% / 60% on a steady mix peaking at -1 dB: 2.6 / 7.2 dB turned down, out within 0.02 dB as
  loud. At 100% it turns that mix down 15.8 dB and the cap gives back 12: 3.1 dB quieter. **The make-up survives a
  rest and a sleep, on purpose** (a break in a song should not come back un-made-up and swell): `holdsTheRules` skips
  its "a setting turned while it slept is simply there" check for MASTER, and waking is otherwise a fresh one's.
- **The limiter is LIMITER's `TopTurn`** (`fx/top.hpp`): need held 10 ms after a peak, let go in 100 ms, two boxes.
  Its need for a sample is worked out as it comes in, **minus the least the compressor can be turning it down by when it
  goes out** (`surely`: each follower let go at its fastest for the 3 ms), so it never counts on a turn-down that is not
  there; while the compressor lets go it turns down a hair more than it must, never less. The last clip at the ceiling
  catches only roundings. One `exp` a sample for the two (their dB add).
- **`topsOut()` only while the limiter is on**, and only once the sound put in while it was off has come out (3 ms);
  CEILING turned OFF says false at once (the engine asks before the block).
- **Two meters** (`Effect::secondMeter`, `Engine::effectMeter(track, slot, 1)`: each slot keeps two atomics,
  `showMeters`). The FX heading says GLUE n DB  LIMIT n DB while either is half a dB or more; GLUE's dial has the
  compressor's strip, LOUD's the limiter's (`effectSecondMeterParam`); the list's mark is the two added; the picture
  has two columns of cells and the in/out curve (`masterShape`: the compressor's static curve, LOUD, the ceiling).
- **TYPE carries nothing**: CEILING is a choice here and an amount in LIMITER (`effectCarryFrom` needs both alike).
  LEVEL's five types no longer fit the TYPE row with its key at LARGE: "..." as MOD, DELAY, REVERB and FILTER.
- Cost (`bench`, a desk, two runs): 0.13 to 0.14% at its usual settings, 0.14% at GLUE 100%, 0.20 to 0.22% at LOUD
  +12 dB (the limiter's log every sample), 0.11 to 0.12% with CEILING OFF, 0.18% with GLUE turning. COMP 0.08%,
  LIMITER 0.05% (+20 dB 0.13 to 0.14%) in the same runs: MASTER is about the two together.

**And the two it is built from, sound changes on purpose (2026-12-02):**
- **LIMITER turns down along an S**: two boxes of half the look ahead one after the other (`TopTurn`), in place of one
  box of all of it, reaching back as far (a + b - 1 = look). The sharpest bend in the gain before a click is 0.027 of
  the one box's corner (`testLimiter`); its hold now reads 482 samples flat to a millionth (it sets off so gently);
  every other number in `testLimiter` (loudness, harmonics, release) is as it was to 0.01 dB.
- **COMP holds a top 12 ms before it lets go** (effect-quality.md option A: a counter, no cost). The hold is inside
  the release SPEED reads (the release after it is 12 ms shorter), so the pinned 51 / 119 / 431 ms still hold. A steady
  100 Hz at SPEED 0% moved its gain 0.251 dB and made a -48 dB third harmonic; now 0.000 dB and -168. 40 Hz at SPEED
  0%: -123 dB of harmonics.

## Pinning: the sound alone on its core (2026-12-02)

The owner's SPEED TEST on BUILD 1238 (our firmware, 1416 MHz) showed the busiest songs' blocks at about 4 ms
typically, but 1 to 3 in 937 late at 9 to 10 ms against a 5.33 ms block: spikes, not load. So (`app/realtime.hpp`):

- On four or more cores **the audio thread runs alone on the last core** (`audioCoreFor`), pinned on its first callback.
- **Every other thread is kept off that core**: `main()` calls `keepThisThreadOff` before anything starts a thread, and
  threads inherit it (SDL's, the screen's, MORPH's tables, the WiFi page, the jobs).
- **Each helper has a core of its own** among the rest (`helperCoreFor`: 0, 1, 2).
- **On our firmware the devices' interrupts are kept off it too** (`S02modules`: the default and every IRQ at boot to
  mask 7; `qemu-test.py` checks it). That part needs a new card image; the app file alone pins the threads.
- The log says it: `pinning: the audio thread alone on its core, 3 helpers on cores of their own, the rest kept off it`.
- SPEED TEST times the busiest song pinned (as the program is) and, beside it, **NOT pinned** (every thread free, as
  before): the owner's next run says whether it helped. `bench_test` `testPinning` holds the numbers and the calls.
- Nothing pinned on fewer than four cores, or off Linux (the iPhone's own scheduler decides there).
- MORPH's 16 tables are made one a thread (`makeBuiltInTables`), the same to the bit: 2.4 s on the handheld one after
  another (that SPEED TEST); about a third of that on three cores (desk: 220 to 80 ms).

## The hand-off: helpers woken once a block, not once a chunk (2026-12-03)

The owner's SPEED TEST on BUILD 1256 (pinned, device interrupts off the sound's core): the busiest song's plain rows
**0 late blocks, the MOD rows 3** (13 to 16 a run before pinning). The cause, found on the desk:

- **Every chunk woke the helpers**: `renderChunk` took `wakeMutex_` and called `notify_all` (a system call), and each
  helper then had to wake on its own core before it could take a track. A MOD's tick cuts a chunk every 64 samples
  counted from the step, so a block is cut on the ticks AND at its own end: **6.86 chunks a block with any MOD against
  5.50 without, and twice the chunks under 16 frames (1.68 a block against 0.84)**, each with a full wake. One MOD
  does it as much as 24 (the MODs' own work is small: `bench`'s "working MODs out" rows).
- Measured inside the busiest song (desk, pinned and realtime as the program, 3 helpers): the lock and wake alone
  were **0.21 to 0.23 ms of a 0.64 to 0.75 ms block**, and the worst blocks were the wake (6 to 8 ms in one call).
- **Now (`workerLoop`, `wakeHelpers`)**: `render()` wakes the sleeping helpers once, as it begins (only when two or
  more tracks will be shared out), and sets `inBlock_`. Between that block's chunks the helpers stay awake and watch
  `claims_` (a `pause`/`yield` instruction a turn); each list that opens is taken at once, with no system call. When
  `render()` ends (`inBlock_` false) they sleep. A helper that finds nothing for `kSpinMost` (1 ms: a stalled block)
  sleeps too, and `renderChunk` wakes any sleeping helper when it opens a list (so a track the block's own commands
  bring is shared out at once). A wake missed (a helper just going to sleep as the list opens) only costs help, never
  sound: the audio thread always works the list through itself, and waits only for tracks a helper has taken.
- **Flush-to-zero is read again before each list a helper takes** (it was set on each wake, once a chunk). Awake
  across blocks, a helper kept the old setting after `setFlushDenormals(false)`; `effects_test` part 3 caught it.
- **The sound is the same to the bit** (the chunks are cut exactly as before; the mix is in track order):
  `speed_test testHandOff` holds the busiest song with 24 MODs on 1 and 3 helpers against none, and counts the wakes
  (`Engine::helperWakes`: under one in three chunks; one track wakes no one; a track brought mid-block is shared out), and
  that the helpers did take tracks (`Engine::helperTracks`). Mutants (10): 6 killed; 4 live, each costing time and never
  sound: no wake at `render()`'s start (renderChunk's wake does it a moment later), `inBlock_` never cleared and the 1 ms
  cap ignored (helpers spin longer; only a clock could tell), and a helper claiming from a shut list (`<=` for `<`: its
  claims are thrown away each list; the guard is what keeps them from piling up).
- **The cost**: a helper's core is kept busy for the whole of `render()` (it was asleep in the gaps between chunks:
  the audio thread's mix, buses and master). The screen and the rest share those three cores, so they lose those
  gaps; nothing else changes.
- SPEED TEST's busiest-song and MOD rows say `wakes a block` (about 1 with helpers; it was one a chunk, 5.5 and 6.9)
  beside the late count.
