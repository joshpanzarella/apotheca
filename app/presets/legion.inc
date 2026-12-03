R"presets(
# LEGION's built-in presets past its own table (engine/src/legion.cpp: ten, BASIC, PAD, SWARM, LOCK and FEEDBACK,
# the first the module as it comes), and the track sound any built-in carries. PHONE ONLY
# (docs/plans/shapetaker-ports-plan.md, "LEGION"). How to write one: docs/plans/presets-plan.md. Settings by id:
# engine/include/apotheca/legion_rule.hpp (0 OCTAVE, 1 TUNE, 2 DETUNE, 3 MIX, 4 WIDTH, 5 DRIFT, 6 COUPLING,
# 7 FEEDBACK, 8 LOCK (0 OFF 1 ON), 9 START (0 FREE 1 SCATTER 2 ALIGN), 10 HIGHPASS (0 OFF 1 ON), 11 OVERSAMPLE
# (0 1X 1 2X 2 4X 3 8X), 12-15 ATTACK DECAY SUSTAIN RELEASE, 16 LEVEL). Macro lanes for a MOD: 0 DETUNE, 1 MIX,
# 2 DRIFT, 3 COUPLING, 4 FEEDBACK, 5 WIDTH, 6 ATTACK, 7 RELEASE.
# A new preset starts from As It Comes. Nobody has heard any of them.
# APPEND ONLY: a preset's place is in songs. Never put one in before another, never move one.
# `ctest -R presets` fails on any line here it cannot read.
# (None added yet: the ten of the engine's table are the owner's to judge first.)
)presets"
