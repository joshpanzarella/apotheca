#!/bin/sh
# Builds the sound-quality tool (render.cpp says what it renders; analyze.py runs it and does the sums).
#   tools/port_quality/build.sh OUT_DIR [SHAPETAKER RACK_DSP_HEADER] [BUILD]
# OUT_DIR gets the binary `port_quality` and the double copy of INVOLUTION (gen_double.sh). It links
# BUILD/libapotheca_engine.a (default: build; `cmake --build build --target apotheca_engine` first).
# Given the owner's Shapetaker checkout and a header with Rack's DSP helpers in namespace `rackdsp` (as
# tools/shapetaker_compare/run.sh takes them), the modules themselves are built in too (clairmod, invmod).
# Neither is kept in Apotheca: without them the ports alone are measured.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${1:?an output folder}
mkdir -p "$out"
out=$(cd "$out" && pwd)
"$here/gen_double.sh" "$out"
st=${2:-}
hdr=${3:-}
build=${4:-$root/build}
set --
if [ -n "$st" ]; then
    rackdsp=$(cd "$(dirname "${hdr:?a header with Rack's DSP helpers in namespace rackdsp}")" && pwd)/$(basename "$hdr")
    cmp="$root/tools/shapetaker_compare"
    tree="$out/module"
    mkdir -p "$tree/dsp" "$tree/involution" "$tree/ui"
    for f in oscillators delays audio pitch polyphony parameters; do cp "$st/src/dsp/$f.hpp" "$tree/dsp/"; done
    cp "$st/src/involution/liquid_filter.hpp" "$st/src/involution/dsp.hpp" "$tree/involution/"
    cp "$cmp/fake/plugin.hpp" "$cmp/fake/utilities.hpp" "$tree/"
    cp "$cmp/fake/ui/"*.hpp "$tree/ui/"
    end=$(grep -n '^/\* The collared knobs' "$st/src/clairaudient.cpp" | cut -d: -f1)
    head -n $((end - 1)) "$st/src/clairaudient.cpp" > "$tree/clairaudient_module.inc"
    end=$(grep -n '^#include "involution/chaos_visualizer.hpp"' "$st/src/involution.cpp" | cut -d: -f1)
    head -n $((end - 1)) "$st/src/involution.cpp" > "$tree/involution_module.inc"
    set -- -DPQ_MODULE "-DRACK_DSP_HEADER=\"$rackdsp\"" -I"$tree" -I"$cmp/fake"
fi
c++ -std=c++17 -O2 -w "$@" -I"$out" -I"$root/engine/include" -I"$root/engine/src" \
    "$here/render.cpp" "$build/libapotheca_engine.a" "$build/libmsfa.a" "$build/libeasycz.a" -lm -o "$out/port_quality"
echo "built $out/port_quality${st:+ (with the modules)}"
