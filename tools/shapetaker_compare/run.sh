#!/bin/sh
# Builds and runs compare.cpp: the Shapetaker modules beside Apotheca's ports (compare.cpp says how).
#   tools/shapetaker_compare/run.sh SHAPETAKER RACK_DSP_HEADER [BUILD]
# SHAPETAKER is the owner's checkout (only read); BUILD is Apotheca's build folder (default: build), whose
# libapotheca_engine.a it links. The copies go in a folder of its own, deleted at the end.
# RACK_DSP_HEADER: the modules call VCV Rack's own DSP helpers, which Apotheca does not keep (GPL, not the
# owner's; docs/plans/shapetaker-ports-plan.md section 1). Give a header of your own that supplies them in a
# namespace `rackdsp` (clamp, crossfade, exp2_taylor5, Decimator<OS, Q>, Upsampler<OS, Q>), from a Rack SDK:
#   #include <dsp/resampler.hpp>   (with -I to the SDK's include and dep/include; not tried on this desk)
#   namespace rackdsp { using rack::math::clamp; ... using rack::dsp::Decimator; ... }
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
st=${1:?the Shapetaker checkout}
rackdsp=$(cd "$(dirname "${2:?a header with Rack's DSP helpers in namespace rackdsp}")" && pwd)/$(basename "$2")
build=${3:-$root/build}
tree=$(mktemp -d "${TMPDIR:-/tmp}/apotheca-stcompare-XXXXXX")
trap 'rm -rf "$tree"' EXIT
mkdir -p "$tree/dsp" "$tree/involution" "$tree/ui"
for f in oscillators delays audio pitch polyphony parameters; do cp "$st/src/dsp/$f.hpp" "$tree/dsp/"; done
cp "$st/src/involution/liquid_filter.hpp" "$st/src/involution/dsp.hpp" "$tree/involution/"
cp "$here/fake/plugin.hpp" "$here/fake/utilities.hpp" "$tree/"
cp "$here/fake/ui/"*.hpp "$tree/ui/"
# The module structs only: everything before the widgets.
end=$(grep -n '^/\* The collared knobs' "$st/src/clairaudient.cpp" | cut -d: -f1)
head -n $((end - 1)) "$st/src/clairaudient.cpp" > "$tree/clairaudient_module.inc"
end=$(grep -n '^#include "involution/chaos_visualizer.hpp"' "$st/src/involution.cpp" | cut -d: -f1)
head -n $((end - 1)) "$st/src/involution.cpp" > "$tree/involution_module.inc"
c++ -std=c++17 -O2 -w -DRACK_DSP_HEADER="\"$rackdsp\"" -I"$tree" -I"$here/fake" -I"$root/engine/include" -I"$root/engine/src" \
    "$here/compare.cpp" "$build/libapotheca_engine.a" -o "$tree/compare"
"$tree/compare"
