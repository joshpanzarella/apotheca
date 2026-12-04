#!/bin/sh
# Builds and runs torsion.cpp: the owner's Torsion module beside Apotheca's TORSION (torsion.cpp says how).
#   tools/shapetaker_compare/torsion.sh SHAPETAKER RACK_DSP_HEADER [BUILD]
# SHAPETAKER is the owner's checkout (only read); RACK_DSP_HEADER a header of your own with Rack's DSP helpers in a
# namespace `rackdsp` (run.sh says what it needs: the module's decimators and 2^x are Rack's); BUILD is Apotheca's
# build folder (default: build), whose libapotheca_engine.a it links. The copies go in a folder of its own, deleted
# at the end.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
st=${1:?the Shapetaker checkout}
rackdsp=$(cd "$(dirname "${2:?a header with Rack\'s DSP helpers in namespace rackdsp}")" && pwd)/$(basename "$2")
build=${3:-$root/build}
tree=$(mktemp -d "${TMPDIR:-/tmp}/apotheca-torsion-XXXXXX")
trap 'rm -rf "$tree"' EXIT
mkdir -p "$tree/dsp" "$tree/torsion" "$tree/ui"
for f in oscillators delays audio pitch polyphony parameters; do cp "$st/src/dsp/$f.hpp" "$tree/dsp/"; done
cp "$st/src/torsion/dsp.hpp" "$tree/torsion/"
cp "$here/fake/plugin.hpp" "$here/fake/utilities.hpp" "$tree/"
cp "$here/fake/ui/"*.hpp "$tree/ui/"
# The module struct only: everything before the widgets.
end=$(grep -n '^struct TorsionThemedSlider' "$st/src/torsion.cpp" | cut -d: -f1)
head -n $((end - 1)) "$st/src/torsion.cpp" > "$tree/torsion_module.inc"
c++ -std=c++17 -O2 -w -DRACK_DSP_HEADER="\"$rackdsp\"" -I"$tree" -I"$here/fake" -I"$root/engine/include" -I"$root/engine/src" \
    "$here/torsion.cpp" "$build/libapotheca_engine.a" -o "$tree/torsion_compare"
"$tree/torsion_compare"
