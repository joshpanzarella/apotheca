R"presets(
# TORSION's built-in presets past its own table (engine/src/torsion.cpp: As It Comes, then the owner's 25 factory
# presets from the module, in BASS, BELLS, KEYS, LEADS and PADS), and the track sound any built-in carries. PHONE ONLY
# (docs/plans/shapetaker-ports-plan.md, "TORSION"). How to write one: docs/plans/presets-plan.md. Settings by id:
# engine/include/apotheca/torsion_rule.hpp (0 OCTAVE, 1 TUNE, 2 RATIO (0 1:2 1 1:1 2 3:2 3 2:1 4 3:1), 3 DETUNE,
# 4-5 SHAPE A, B (0 SINE 1 RESONANT 2 DOUBLE 3 SAW PULSE 4 PULSE), 6 SYNC (0 OFF 1 A > B 2 B > A), 7 SUB, 8 TORSION,
# 9 SYMMETRY, 10 FEEDBACK, 11 INTERACTION (0 INDEPENDENT 1 CROSS MOD 2 B FOLLOWS A 3 RING MOD), 12 RELATION
# (0 PARALLEL 1 OPPOSED 2 A ONLY 3 B ONLY), 13 KEY FOLLOW, 14 VELOCITY, 15 FB SOURCE (0 CLEAN 1 CLASSIC),
# 16-21 STAGE 1-6, 22 SUSTAIN, 23 END (1-6), 24 TIME, 25-30 RATE 1-6, 31 LOOP, 32 CHORUS, 33 VINTAGE, 34 PHASE
# (0 FREE 1 RESET), 35 OVERSAMPLE (0 1X 1 2X 2 4X), 36 LEVEL). Macro lanes for a MOD: 0 TORSION, 1 FEEDBACK,
# 2 TIME, 3 SYMMETRY, 4 SUB, 5 DETUNE, 6 RATE 1, 7 STAGE 3.
# A new preset starts from As It Comes. Nobody has heard any of them in Apotheca.
# APPEND ONLY: a preset's place is in songs. Never put one in before another, never move one.
# `ctest -R presets` fails on any line here it cannot read.
# (None added yet: the 26 of the engine's table are the owner's own.)
)presets"
