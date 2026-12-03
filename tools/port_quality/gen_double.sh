#!/bin/sh
# Makes a double-precision copy of INVOLUTION (a measuring copy only: the shipped code is not touched), so
# render.cpp can run the filter in float as it ships beside the same sums in double.
#   tools/port_quality/gen_double.sh OUT_DIR
# Two copies, each in a namespace of its own:
#   apotheca::shapetaker_dbl       the filters, the smoothers and the resamplers in double; the two Lorenz
#                                  attractors stay the shipped float ones, so both copies move the cutoff the
#                                  same way and only the filters' arithmetic differs
#   apotheca::shapetaker_dbl_all   everything in double, the attractors too (chaos: they part after a while)
# How: every `float` becomes `double`, and every float literal `0.5f` becomes `double(0.5f)`, so each
# constant keeps the float value it ships with (only the arithmetic changes, not the settings).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
src=$(cd "$here/../../engine/src" && pwd)
out=${1:?an output folder}
for variant in dbl dbl_all; do
    dir="$out/$variant"
    mkdir -p "$dir"
    files="house.hpp osc_helper.hpp liquid_filter.hpp involution_core.hpp"
    [ "$variant" = dbl_all ] && files="$files lorenz.hpp"
    for f in $files; do
        perl -pe '
            s/\bfloat\b/double/g;
            s/(?<![\w.])((?:\d+\.\d*|\.\d+)(?:[eE][-+]?\d+)?|\d+[eE][-+]?\d+)f\b/double($1f)/g;
            s/namespace shapetaker \{/namespace shapetaker_'"$variant"' {/;
            s/\bfx::/fx_'"$variant"'::/g;
            s{#include "\.\./fx/halfband\.hpp"}{#include "halfband.hpp"};
            s{#include "\.\./jx3p/ir3109\.hpp"}{#include "jx3p/ir3109.hpp"};
        ' "$src/shapetaker/$f" > "$dir/$f"
    done
    perl -pe '
        s/\bfloat\b/double/g;
        s/(?<![\w.])((?:\d+\.\d*|\.\d+)(?:[eE][-+]?\d+)?|\d+[eE][-+]?\d+)f\b/double($1f)/g;
        s/namespace fx \{/namespace fx_'"$variant"' {/;
    ' "$src/fx/halfband.hpp" > "$dir/halfband.hpp"
    if [ "$variant" = dbl ]; then
        cat > "$dir/lorenz.hpp" <<EOF
#pragma once
// The shipped float attractor, so that only the filters' arithmetic differs (gen_double.sh).
#include "shapetaker/lorenz.hpp"
namespace apotheca { namespace shapetaker_dbl { using ::apotheca::shapetaker::LorenzAttractor; } }
EOF
    fi
done
cat > "$out/involution_double.hpp" <<EOF
#pragma once
// Made by tools/port_quality/gen_double.sh: INVOLUTION in double, for measuring only.
#include "dbl/involution_core.hpp"
#include "dbl_all/involution_core.hpp"
EOF
