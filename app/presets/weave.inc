R"presets(
# WEAVE's built-in presets past its own table (engine/src/weave.cpp: 38, in BASIC, BASS, BELL, CHORDS, DRUMS, FM, KEYS,
# LEAD, NOISE, PAD, PLUCK and VOICE, the first the module as it comes), and the track sound any built-in carries
# (docs/plans/weave-plan.md). How to write one: docs/plans/presets-plan.md. Settings by id:
# engine/include/apotheca/weave_rule.hpp (0 MODEL (0 ANALOG 1 WAVESHAPE 2 FM 3 FORMANT 4 HARMONIC 5 WAVETABLE
# 6 CHORDS 7 SPEECH 8 SWARM 9 NOISE 10 PARTICLE 11 STRING 12 MODAL 13 KICK 14 SNARE 15 HI-HAT 16 FILTERED 17 PHASE
# 18-20 6-OP A, B, C 21 TERRAIN 22 ENSEMBLE 23 CHIPTUNE), 1 OCTAVE, 2 TUNE, 3 HARMONICS, 4 TIMBRE, 5 MORPH, 6 AMP
# (0 PING 1 GATE 2 DRONE), 7 DECAY, 8 COLOUR, 9 ATTACK, 10 RELEASE, 11 FM ENV, 12 TIMBRE ENV, 13 MORPH ENV, 14 AUX,
# 15 WIDTH, 16 VOICES (0 POLY 1 MONO), 17 LEVEL, 18 VELOCITY). Macro lanes for a MOD: 0 HARMONICS, 1 TIMBRE, 2 MORPH,
# 3 DECAY, 4 COLOUR, 5 TIMBRE ENV, 6 AUX, 7 MODEL.
# A new preset starts from As It Comes. Nobody has heard any of them.
# APPEND ONLY: a preset's place is in songs. Never put one in before another, never move one.
# `ctest -R presets` fails on any line here it cannot read.
# (None added yet: the 38 of the engine's table are the owner's to judge first.)
)presets"
