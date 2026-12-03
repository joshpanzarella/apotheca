R"presets(
# CLAIRAUDIENT's built-in presets past its own table (engine/src/clairaudient.cpp: ten, BASIC, FORMANT, SYNC, PAD
# and CHARACTER, the first the module as it comes), and the track sound any built-in carries. PHONE ONLY
# (docs/plans/shapetaker-ports-plan.md). How to write one: docs/plans/presets-plan.md. Settings by id:
# engine/include/apotheca/clairaudient_rule.hpp (0 V OCTAVE, 1 Z SEMI, 2 V FINE, 3 Z FINE, 4 V SHAPE, 5 Z SHAPE,
# 6 XFADE, 7 SYNC (0 OFF 1 CROSS 2 REVERSE 3 MUTUAL), 8 CHANCE, 9 DEPTH, 10 RATIO (0 X0.5 1 X1 2 X1.5 3 X2 4 X3
# 5 X4 6 X5 7 X7), 11 ASYM, 12 WIDTH, 13 WAVE (0 SIGMOID 1 PWM), 14 FADE (0 EQUAL 1 SWAP), 15 VINTAGE, 16 NOISE,
# 17 OVERSAMPLE (0 1X 1 2X 2 4X 3 8X), 18-21 ATTACK DECAY SUSTAIN RELEASE, 22 LEVEL). Macro lanes for a MOD: 0 V SHAPE,
# 1 Z SHAPE, 2 XFADE, 3 DEPTH, 4 WIDTH, 5 ASYM, 6 CHANCE, 7 RELEASE.
# A new preset starts from As It Comes. Nobody has heard any of them.
# APPEND ONLY: a preset's place is in songs. Never put one in before another, never move one.
# `ctest -R presets` fails on any line here it cannot read.
# (None added yet: the ten of the engine's table are the owner's to judge first; section 6 of the plan.)
)presets"
