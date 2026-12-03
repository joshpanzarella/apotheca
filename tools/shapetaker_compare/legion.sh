#!/bin/sh
# Builds and runs legion.cpp: the owner's Legion voice beside Apotheca's LEGION (legion.cpp says how).
#   tools/shapetaker_compare/legion.sh SHAPETAKER [BUILD]
# SHAPETAKER is the owner's checkout (only read: its src/legion/ headers are Rack-free, so nothing else is
# needed); BUILD is Apotheca's build folder (default: build), whose libapotheca_engine.a it links.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
st=${1:?the Shapetaker checkout}
build=${2:-$root/build}
tree=$(mktemp -d "${TMPDIR:-/tmp}/apotheca-legion-XXXXXX")
trap 'rm -rf "$tree"' EXIT
c++ -std=c++17 -O2 -w -I"$st/src" -I"$root/engine/include" -I"$root/engine/src" \
    "$here/legion.cpp" "$build/libapotheca_engine.a" -o "$tree/legion"
"$tree/legion"
