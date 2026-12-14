# eurorack: the macro oscillator behind WEAVE

The sound models of Mutable Instruments' macro oscillator (its 24 models, firmware 1.2), and the parts of
its DSP library they need. MIT (`LICENSE`; every file says so at its top). The repository's own README says
"Code (STM32F projects): MIT license"; this is one of those.

Copied from:

| Folder | From | Commit |
| --- | --- | --- |
| `plaits/` | https://github.com/pichenettes/eurorack, folder `plaits`: `dsp/` (all but `voice.h` and `voice.cc`, which WEAVE's own key replaces: `engine/src/weave.cpp`) and `resources.h`, `resources.cc` | f4cfa7697095a28d292bff758beb51deb49b5a86 (2026-10-12) |
| `marbles/` (2026-12-14, the melody dice: `docs/plans/marbles-plan.md`) | the same repository, folder `marbles`: `random/random_sequence.h`, `random_stream.h`, `random_generator.h`, `distributions.h`, and of `resources.h` / `resources.cc` only the distribution tables | f4cfa7697095a28d292bff758beb51deb49b5a86 (2026-10-12) |
| `warps/` (2026-12-14, CROSS's FOLD: `docs/plans/eurorack-effects-plan.md`) | the same repository, folder `warps`: of `resources.h` / `resources.cc` only the wavefolder's table, `lut_bipolar_fold` | f4cfa7697095a28d292bff758beb51deb49b5a86 (2026-10-12) |
| `stmlib/` | https://github.com/pichenettes/stmlib: `stmlib.h`, `LICENSE`, and the ten `dsp/` and five `utils/` files the models include (`ring_buffer.h` for the melody dice) | d18def816c51d1da0c108236928b2bbd25c17481 (2023-09-03) |

Left behind: the module's drivers, its panel and settings code, the bootloader, the hardware files, the
resource generators (`resources/*.py`; the tables they made are in `resources.cc`) and the test.

Not copied, but worked again in the house's own code from the same commit (MIT all the same):
RESONATOR's sums (`engine/src/fx/resonator.cpp`) are the modal resonator's in `rings/dsp/` (where each partial sits,
its Q and loss, the input's low-pass, the limiter); CROSS's (`engine/src/fx/cross.cpp`) are the cross-modulator's in
`warps/dsp/modulator.cc` (its six joins, TIMBRE's bend, the carrier's level, the input's follower and gate), all but
the fold table above; `docs/plans/eurorack-effects-plan.md` says which.

Every file changed for Apotheca says APOTHECA where it changed; what and why is in `third_party/CHANGES.md`.
A fresh copy from the addresses above loses those. Nothing of VCV Rack's (the Audible Instruments port) is here.

No maker's or model's name is shown where a player reads (CLAUDE.md): on the device the instrument is WEAVE.
