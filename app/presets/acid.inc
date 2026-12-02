R"presets(
# ACID's built-in presets past its own table (Classic Saw, Classic Square), and the track sound any
# built-in carries. How to write one: docs/plans/presets-plan.md. Settings by id:
# engine/include/apotheca/acid_rule.hpp (0 WAVE, 1 OCTAVE, 2 TUNE, 3 CUTOFF, 4 RESONANCE, 5 ENV MOD,
# 6 DECAY, 7 ACCENT, 8 SWEEP, 9 DRIVE, 10 AMP DECAY, 11 SLIDE, 12 VELOCITY, 13 LEVEL).
# APPEND ONLY: a preset's place is in songs. Never put one in before another, never move one.
# `ctest -R presets` fails on any line here it cannot read.
# (The 24 of the plan's section 5 past CLASSIC, batch 4: names made up, no artist's, record's or maker's.)
# Ids: 0 WAVE (0 SAW 1 SQUARE), 1 OCTAVE, 2 TUNE, 3 CUTOFF, 4 RESONANCE, 5 ENV MOD, 6 DECAY, 7 ACCENT,
# 8 SWEEP, 9 DRIVE, 10 AMP DECAY, 11 SLIDE (0 NOTE 1 FIXED), 12 VELOCITY, 13 LEVEL. A new preset
# starts from Classic Saw. Every one plays the acid line of `presets_test --heard-acid` inside its
# limits (loudness, peak, no sample into the synth's clip at 90% or accented, a tail that ends, its
# MODs moving and heard). Figures: acid-plan.md, batch 4. Nobody has heard any of them.

# ---- CLASSIC: the engine's own eight (engine/src/acid.cpp); two of them send into ECHO ---------------
preset Echo Line
send 1 0.25                     # into ECHO (a new song's TAPE)
preset Echo Square
send 1 0.3

# ---- SQUELCH: resonance and envelope up, short decays, the sweep climbing --------------------------
new SQUELCH / Squelch
set 3 15  4 90  5 85  6 20  7 70  8 80  13 -6
new SQUELCH / Rubber Duck
base Classic Square
set 3 12  4 92  5 90  6 15  7 70  8 70  13 -3
new SQUELCH / Wet Snap
set 3 20  4 88  5 80  6 10  7 80  8 90  13 -10
new SQUELCH / Screamer
set 3 25  4 96  5 95  6 25  7 90  8 70  13 -16
new SQUELCH / Step Squelch
set 3 15  4 88  5 80  6 20  7 70  8 80  13 -13
mod 1 2 0 0.75 1 0 0 0          # MOD 1: a STEPPER on CUTOFF, +50%, a step each
modsteps 1 16 0 0 0 0.6 -0.4 1 0 0.3 -0.6 0.8 0 -0.2 0.5 1 -0.5 0 0.7 0.2
new SQUELCH / Gurgle Steps
base Classic Square
set 3 14  4 90  5 85  6 18  7 70  8 75  13 -11
mod 1 2 0 0.8 3 0 0 0           # a STEPPER on CUTOFF, +60%, an eighth each, sliding into each step
modsteps 1 8 0.5 0 -0.5 0.5 1 -1 0.2 0.8 -0.3 0 0 0 0 0 0 0 0
new SQUELCH / Chance Squelch
set 3 18  4 89  5 80  6 22  7 75  8 85  13 -15
mod 1 2 0 0.75 1 0 0 0          # a STEPPER on CUTOFF, +50%, a third of its steps rolled afresh
modsteps 1 16 0 0.3 0.5 0 -0.5 0 1 0 -0.3 0 0.5 0 -0.8 0 0.2 0 0.9 0
new SQUELCH / Long Squelch
set 3 15  4 90  5 75  6 60  7 70  8 90  13 -14
mod 1 2 0 0.7 1 0 0 0           # a STEPPER of seven against the bar of sixteen: the line shifts
modsteps 1 7 0.2 0 1 0 -0.5 0.5 -1 0 0.3 0 0 0 0 0 0 0 0 0

# ---- DEEP: low cutoff, little envelope, an octave down, a long amp ---------------------------------
new DEEP / Sub Line
set 1 -1  3 15  4 20  5 15  10 95
new DEEP / Deep Square
base Classic Square
set 1 -1  3 18  4 35  5 20  10 90  13 3
new DEEP / Warm Floor
set 1 -1  3 22  4 45  5 25  6 60  10 90
new DEEP / Dark Round
base Classic Square
set 1 -1  3 12  4 50  5 30  7 30  10 90  13 4
new DEEP / Low Murmur
set 1 -1  3 25  4 30  5 10  10 95  11 1
new DEEP / Velvet Bass
set 1 -1  3 20  4 40  5 20  10 90  12 1

# ---- DISTORTED: DRIVE up, and DRIVE, SATURATE or FUZZ in slot 1 ------------------------------------
new DISTORTED / Driven
set 3 25  4 70  5 60  9 50  13 -3
fx 1 drive 0.4 0.6 1 0.5         # DRIVE, TONE, MIX, OUTPUT
new DISTORTED / Saturated
set 3 15  4 85  5 80  6 20  9 30  13 -3
fx 1 saturate 0.5 0 0.7 1        # DRIVE, TYPE (TAPE), TONE, MIX
new DISTORTED / Fuzz Line
base Classic Square
set 3 30  4 60  5 50
fx 1 fuzz 0.6 0.5 0.1 1          # FUZZ, TONE, GATE, MIX
send 1 0.15
new DISTORTED / Tube Acid
set 3 22  4 75  5 65  9 30
fx 1 saturate 0.4 0.25 0.6 1     # TYPE TUBE
new DISTORTED / Burnt Rubber
set 3 18  4 92  5 90  6 20  9 70  8 80  13 -8
fx 1 drive 0.5 0.5 1 0.45
send 1 0.2
new DISTORTED / Dub Smash
base Classic Square
set 3 25  4 70  5 60  9 40
fx 1 fuzz 0.5 0.4 0.1 1
fx 2 dub 0.5625 0.4 0.45 0.25    # TIME (a dotted eighth), FEEDBACK, TONE, MIX

# ---- MOVING: a MOD does the playing ----------------------------------------------------------------
new MOVING / Breathing
set 3 22  4 75  5 50  13 -9
mod 1 1 0 0.7 9 0 0 0            # an LFO on CUTOFF, +40%, 2 BARS, SINE
new MOVING / Wobble Reso
base Classic Square
set 3 25  4 70  5 55
mod 1 1 1 0.7 5 1 0 0            # an LFO on RESONANCE, +40%, a quarter, TRIANGLE
new MOVING / Semitone Steps
set 3 25  4 75  5 60  13 -7
mod 1 2 7 1 1 0 0 0              # a STEPPER on TUNE, +100%: a semitone up or down, a step each
modsteps 1 16 0 0 0 0 1 0 0 -1 0 1 0 0 0 -1 0 0 1 0
mod 2 1 0 0.65 8 0 0 0           # and CUTOFF, +30%, a bar
new MOVING / Drift
set 3 20  4 82  5 70  6 25  13 -12
mod 1 1 0 0.75 10 6 0 0          # an LFO on CUTOFF, +50%, 4 BARS, DRIFT
mod 2 1 2 0.7 7 5 0 0            # ENV MOD, +40%, a half, RANDOM
# ---- More presets (2026-11-17, presets-plan.md, "More presets") --------------------------------------
# Macro lanes for a MOD: 0 CUTOFF 1 RESONANCE 2 ENV MOD 3 DECAY 4 ACCENT 5 DRIVE 6 SWEEP 7 TUNE.

# ---- CLEAN: round lines, the resonance low, nothing in the slots but a little ---------------------
new CLEAN / Plain Saw
set 3 35  4 30  5 40  13 -2
new CLEAN / Plain Square
base Classic Square
set 3 40  4 25  5 35  13 -3
new CLEAN / Muted Pluck
set 3 15  4 40  5 50  6 10  10 30  13 2
new CLEAN / Soft Round
base Classic Square
set 1 -1  3 25  4 15  5 20  10 70  12 1  13 2
new CLEAN / Glassy Saw
set 3 55  4 40  5 20  6 60  13 -6
fx 1 chorus 0.3 0.35 0.125 0.3      # RATE, DEPTH, TYPE, MIX
new CLEAN / Short Stab
set 3 25  4 50  5 70  6 15  10 15  13 -2
new CLEAN / Fixed Glide
set 3 30  4 55  5 45  11 1  13 -2   # SLIDE FIXED: every slide one length
new CLEAN / Held Line
set 3 30  4 45  5 45  13 -2
fx 1 comp 0.4 0.4167 0.3 1          # THRESHOLD, RATIO, SPEED, MIX: held level

# ---- LEADS: an octave up, over the bass, with somewhere to go -------------------------------------
new LEADS / High Squelch
set 1 1  3 30  4 85  5 75  6 25  13 -3
fx 1 ping 0.3125 0.35 0.45 0.25     # TIME 1/8, FEEDBACK, TONE, MIX
new LEADS / Lead Square
base Classic Square
set 1 1  3 40  4 55  5 45  13 2
fx 1 chorus 0.35 0.45 0.125 0.4
new LEADS / Tape Saw
set 1 1  3 35  4 65  5 55  13 0
fx 1 tape 0.5625 0.4 0.35 0.3       # TIME 1/8 DOT, FEEDBACK, AGE, MIX
new LEADS / Screech
set 1 1  3 20  4 94  5 90  6 20  7 80  13 -8
new LEADS / Ring Lead
set 1 1  3 35  4 60  5 50  13 4
fx 1 ring 0.45 0.1667 0.3 0.4       # FREQ, SINE, SPREAD, MIX
new LEADS / Flanged Lead
base Classic Square
set 1 1  3 35  4 70  5 60  13 2
fx 1 flanger 0.3 0.6 0.6 0.5        # RATE, DEPTH, FEEDBACK, MIX
new LEADS / Vowel Lead
set 1 1  3 40  4 50  5 40  13 0
fx 1 vowel 0.3 0.5 0.6 0.7          # VOWEL, SHIFT, RESONANCE, MIX
mod 1 1 8 0.85 8 1 0 0              # MOD 1: an LFO on the VOWEL, +70%, a bar, TRIANGLE: it talks
new LEADS / Phase Lead
set 1 1  3 30  4 75  5 65  13 0
fx 1 phaser 0.35 0.7 0.5 0.5        # RATE, DEPTH, FEEDBACK, MIX

# ---- DUB: the line into the delays and the spaces ---------------------------------------------------
new DUB / Dub Echo
set 3 25  4 70  5 55  13 -3
fx 1 dub 0.5625 0.5 0.4 0.3         # TIME 1/8 DOT, FEEDBACK, TONE, MIX
new DUB / Space Line
base Classic Square
set 3 30  4 60  5 50  13 -2
send 2 0.4                          # into SPACE (a new song's HALL)
new DUB / Tape Drift
set 3 25  4 65  5 55  13 -4
fx 1 tape 0.6875 0.4 0.5 0.3        # TIME 1/4
mod 1 1 9 0.7 9 6 0 0               # TAPE's FEEDBACK, +40%, 2 BARS, DRIFT
new DUB / Reverse Echo
set 3 30  4 70  5 55  13 -4
fx 1 reverse 0.6875 0.35 0.3        # TIME 1/4, FEEDBACK, MIX
new DUB / Spring Acid
base Classic Square
set 3 30  4 75  5 60  13 -3
fx 1 spring 0.5 0.55 0.5 0.3        # DRIP, DECAY, TONE, MIX
new DUB / Ping Pong
set 3 22  4 80  5 70  6 25  13 -6
fx 1 ping 0.5625 0.45 0.4 0.3       # TIME 1/8 DOT
new DUB / Plate Squelch
set 3 18  4 88  5 80  6 20  8 80  13 -4
fx 1 plate 0.2 0.6 0.45 0.3         # PRE, DECAY, TONE, MIX
new DUB / Stutter Line
base Classic Square
set 3 28  4 70  5 55  13 -4
fx 1 stutter 0.5625 0.5 0.35 0.5    # LENGTH 1/8, REPEATS, CHANCE, MIX
send 1 0.2

# ---- HARD: bent, folded, crushed --------------------------------------------------------------------
new HARD / Fold Acid
set 3 25  4 70  5 60  13 -4
fx 1 fold 0.5 0.5 0.45 0.7          # DRIVE, SYMMETRY, TONE, MIX
mod 1 1 8 0.7 8 1 0 0               # FOLD's DRIVE, +40%, a bar, TRIANGLE
new HARD / Crushed
base Classic Square
set 3 30  4 65  5 55  13 -3
fx 1 crush 0.4 0.55 0.6             # BITS, RATE, MIX
new HARD / Hard Clip
set 3 22  4 80  5 70  9 40  13 -9
fx 1 saturate 0.55 0.875 0.5 0.8    # DRIVE, HARD, TONE, MIX
new HARD / Fuzz Square
base Classic Square
set 3 25  4 60  5 55
fx 1 fuzz 0.65 0.45 0.15 1          # FUZZ, TONE, GATE, MIX
new HARD / Ring Acid
set 3 25  4 75  5 65  13 -4
fx 1 ring 0.3 0.8333 0.2 0.5        # FREQ, SQUARE, SPREAD, MIX
mod 1 1 8 0.7 5 5 0 0               # RING's FREQ, +40%, a quarter, RANDOM
new HARD / Overdrive
set 3 20  4 85  5 80  6 20  9 90  13 -12
fx 1 drive 0.5 0.45 1 0.4           # DRIVE, TONE, MIX, OUTPUT
new HARD / Worn Acid
set 3 25  4 75  5 65  9 30  13 -5
fx 1 wear 0.4 0.6 0.3 0.4           # WOW, DIRT, DROPS, TONE
new HARD / Snap Acid
base Classic Square
set 3 20  4 85  5 85  6 15  9 20  13 -20
fx 1 snap 0.75 0.3 1                # ATTACK, SUSTAIN, MIX: the front of each note harder
mod 1 1 0 0.7 9 0 0 0               # CUTOFF, +40%, 2 BARS, SINE

# ---- More presets (2026-12-02, presets-plan.md, "More presets (2026-12-02)") -------------------------

# ---- MINIMAL: low resonance, short amp, little sweep, room around it ----------------------------------
new MINIMAL / Dry Pulse
set 3 30  4 40  5 35  6 15  7 40  8 30  10 15  13 6
new MINIMAL / Click Line
base Classic Square
set 3 35  4 35  5 45  6 10  7 50  10 8  13 0
fx 1 snap 0.8 0.35 1                # ATTACK, SUSTAIN, MIX: a click at the front of each note
new MINIMAL / Dub Minimal
set 3 26  4 55  5 40  6 25  7 45  8 40  10 20  13 4
fx 1 dub 0.5625 0.5 0.4 0.3         # TIME 1/8 DOT, FEEDBACK, TONE, MIX
new MINIMAL / Room Line
set 3 32  4 50  5 45  6 20  10 25  13 1
fx 1 reverb 0.35 0.6 0.25           # SIZE, DAMPING, MIX: a small room
new MINIMAL / Hollow Pulse
base Classic Square
set 1 -1  3 28  4 45  5 35  6 30  10 30  13 2
fx 1 band 0.45 0.3 0.4 0.125        # FREQ 400 HZ, GAIN -5 DB, Q, BELL: a scoop out of the middle
new MINIMAL / Slow Filter
set 3 18  4 60  5 30  6 30  10 25  13 -14
mod 1 1 0 0.75 10 0 0 0             # CUTOFF, +50%, 4 BARS, SINE: it opens over four bars
new MINIMAL / Tick Steps
base Classic Square
set 3 30  4 50  5 40  6 12  10 10  13 5
mod 1 2 3 0.8 1 0 0 0               # a STEPPER on DECAY, +60%, a step each: long and short notes
modsteps 1 16 0 0 -1 -1 1 -1 -1 0.5 -1 -1 1 -1 -1 -1 0.5 -1 1 -1
new MINIMAL / Space Bleep
set 3 34  4 55  5 50  6 18  10 18  13 0
send 1 0.3                          # into ECHO
send 2 0.25                         # into SPACE

# ---- RAVE: driven hard, an octave on, the room big ---------------------------------------------------
new RAVE / Warehouse
set 3 20  4 85  5 75  6 30  7 80  8 75  9 60  13 -16
fx 1 saturate 0.5 0.125 0.6 0.8     # DRIVE, WARM, TONE, MIX
send 2 0.2
new RAVE / Siren Line
set 3 22  4 88  5 70  6 25  7 75  8 85  13 -10
fx 1 dub 0.3125 0.8 0.55 0.35       # TIME 1/8, FEEDBACK, TONE, MIX: echoes that ring on
mod 1 1 11 0.7 9 1 0 0              # DUB's TONE, +40%, 2 BARS, TRIANGLE: the echoes swept
new RAVE / Octave Rush
set 3 25  4 80  5 70  6 25  7 80  8 70  9 40  13 -10
fx 1 pitch 0.02 0.5 0.4 0.4         # PITCH -12 ST, FINE, GRAIN, MIX: an octave under it
new RAVE / Phase Storm
set 3 20  4 85  5 80  6 25  7 80  8 80  9 50  13 -15
fx 1 phaser 0.4 0.85 0.75 0.8       # RATE, DEPTH, FEEDBACK, MIX
fx 2 drive 0.4 0.6 1 0.45           # DRIVE, TONE, MIX, OUTPUT
new RAVE / Strobe Line
base Classic Square
set 3 24  4 80  5 70  6 20  7 75  9 40  13 -11
fx 1 tremolo 0.25 0.9 0.375 0.6     # RATE 1/16, DEPTH, SQUARE, SPREAD: chopped side to side
new RAVE / Folded Rave
set 3 22  4 75  5 65  6 25  7 80  8 75  13 -11
fx 1 fold 0.6 0.6 0.55 0.8          # DRIVE, SYMMETRY, TONE, MIX
mod 1 1 9 0.7 8 3 0 0               # FOLD's SYMMETRY, +40%, a bar, RAMP DOWN
new RAVE / Fuzz Stab
base Classic Square
set 3 30  4 70  5 60  6 15  7 85  10 25  13 -6
fx 1 fuzz 0.75 0.55 0.2 0.9         # FUZZ, TONE, GATE, MIX
send 2 0.25
new RAVE / Peak Time
set 3 18  4 90  5 85  6 30  7 90  8 90  9 70  13 -22
fx 1 limiter 0.3 0.75 0.3           # GAIN, CEILING, RELEASE: pressed flat
mod 1 1 1 0.7 10 6 0 0              # RESONANCE, +40%, 4 BARS, DRIFT

# ---- BLEEPS: an octave or two up, short and bright, echoes in time ---------------------------------
new BLEEPS / First Bleep
base Classic Square
set 1 1  3 45  4 45  5 40  6 10  10 10  13 4
fx 1 ping 0.3125 0.4 0.6 0.3        # TIME 1/8, FEEDBACK, TONE, MIX
new BLEEPS / Sine Bleep
base Classic Square
set 1 1  3 20  4 30  5 20  6 20  10 12  13 6
fx 1 tape 0.5625 0.35 0.3 0.25      # TIME 1/8 DOT, FEEDBACK, AGE, MIX
new BLEEPS / Comb Bleep
set 1 1  3 35  4 50  5 45  6 12  10 10  13 6
fx 1 comb 0.7 0.75 0.6 0.4          # PITCH, FEEDBACK, TONE, MIX
new BLEEPS / Fifth Bleep
base Classic Square
set 1 1  3 50  4 40  5 45  6 10  10 10  13 5
fx 1 pitch 0.78 0.5 0.3 0.4         # PITCH +7 ST, FINE, GRAIN, MIX: a fifth over it
new BLEEPS / Ring Bleep
set 1 1  3 50  4 45  5 45  6 10  10 8  13 1
fx 1 ring 0.55 0.1667 0.4 0.4       # FREQ, SINE, SPREAD, MIX
mod 1 1 8 0.7 8 1 0 0               # RING's FREQ, +40%, a bar, TRIANGLE
new BLEEPS / Shimmer Bleep
base Classic Square
set 1 1  3 30  4 40  5 30  6 10  10 10  13 6
fx 1 shimmer 0.5 0.45 0.55 0.25     # SHIMMER, DECAY, TONE, MIX
new BLEEPS / Step Bleep
set 1 1  3 35  4 50  5 45  6 10  10 8  13 5
mod 1 2 7 0.75 1 4 0 0              # a STEPPER on TUNE, +50%, a step each: some notes pulled off key
modsteps 1 8 0 0 0 1 0 -1 0 0.5 0 -0.5 0 0 0 0 0 0 0 0
fx 1 ping 0.0625 0.35 0.55 0.25     # TIME 1/16, FEEDBACK, TONE, MIX
new BLEEPS / Stutter Bleep
base Classic Square
set 1 1  3 40  4 45  5 40  6 10  10 10  13 6
fx 1 stutter 0.3125 0.5 0.4 0.8     # LENGTH 1/16, REPEATS, CHANCE, MIX
)presets"
