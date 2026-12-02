#!/bin/bash
# The interactive manual on the website (docs/plans/interactive-manual-plan.md): every screen docs/manual-hotspots.json
# names drawn by the desk build as a still with its hot spots (--hotspots), every clips/manual-*.clip recorded
# (scripts/make-clips.sh, WEB=1: MP4 and a poster; no WebM: owner, 2026-12-01), and all of it written into the website's checkout:
#
#   SITE/public/apotheca/manual/SCREEN.png            the stills (640x480; the page doubles them, nearest-neighbour)
#   SITE/public/apotheca/manual/clips/NAME.mp4  the clips (1280x1120, sound), and NAME.png their posters
#   SITE/src/data/apotheca-manual.json                the screens, their parts and their words (generated)
#
#   scripts/interactive-manual.sh ~/src/shapetaker-site
#   STILLS_ONLY=1 scripts/interactive-manual.sh SITE    the stills and the data, the clips already there kept
#   BUILD_NUMBER=1153 scripts/interactive-manual.sh SITE  the build number the page says (see below); for the stills
#                                                         to say it too, configure the desk build with
#                                                         -DAPOTHECA_CHANGES=1152 first (N is that plus one)
#
# Build the desk program first (cmake --build build). Nothing of the desk's own songs, settings or recordings is
# touched: each still and clip runs as a still does. Run it again whenever a screen in the manual changes, then
# look at the page (npm run dev in SITE, /projects/apotheca/manual) and commit both repositories.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
build=${BUILD:-$root/build}
site=${1:?usage: interactive-manual.sh SITE_CHECKOUT}
site=$(cd "$site" && pwd)
[ -x "$build/apotheca" ] || { echo "no $build/apotheca: build it first"; exit 1; }
[ -f "$site/package.json" ] || { echo "$site is not the website's checkout"; exit 1; }
words=$root/docs/manual-hotspots.json
work=$(mktemp -d "${TMPDIR:-/tmp}/apotheca-manual-XXXXXX")
trap 'rm -rf "$work"' EXIT
public=$site/public/apotheca/manual
mkdir -p "$public/clips" "$work/spots" "$work/clips"

# ---- the stills and their hot spots ----------------------------------------------------------------------------
# (Read on its own handle: the program and ffmpeg each read what is waiting on the usual one. No mapfile: a Mac's bash is 3.2.)
# A screen with "samples" is drawn with the manual's own recordings (assets/manual-samples, made by
# scripts/manual_samples.py), so the kit's EDIT column, the slices and the sampler have something to show.
while read -r id view samples <&3; do
    echo "== $id: --view $view${samples:+ --samples}"
    extra=()
    [ -n "$samples" ] && extra=(--samples "$root/assets/manual-samples")
    mkdir -p "$work/songs-$id"
    SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy "$build/apotheca" --demo --view "$view" "${extra[@]}" --songs "$work/songs-$id" --hotspots "$work/spots/$id.json" \
        --shot "$work/$id.bmp" < /dev/null > "$work/$id.log" 2>&1 || { cat "$work/$id.log"; echo "$id: the still failed"; exit 1; }
    rm -rf "$work/songs-$id"
    ffmpeg -nostdin -hide_banner -loglevel error -y -i "$work/$id.bmp" -compression_level 100 "$public/$id.png"
    echo "   $public/$id.png ($(du -h "$public/$id.png" | cut -f1))"
done 3< <(python3 -c 'import json,sys; [print(s["id"], s["view"], "samples" if s.get("samples") else "") for s in json.load(open(sys.argv[1]))["screens"]]' "$words")

# ---- the clips --------------------------------------------------------------------------------------------------
if [ "${STILLS_ONLY:-0}" = 1 ]; then
    cp "$public"/clips/*.mp4 "$work/clips/" 2>/dev/null || true
else
    WEB=1 VIDEOS="$work/clips" BUILD="$build" "$root/scripts/make-clips.sh" manual-
    rm -f "$public"/clips/manual-*.mp4 "$public"/clips/manual-*.png # (a clip taken out of the manual goes)
    for f in "$work"/clips/manual-*.mp4; do
        name=$(basename "$f" .mp4)
        cp "$work/clips/$name.mp4" "$work/clips/$name.png" "$public/clips/"
    done
fi

# ---- the data ---------------------------------------------------------------------------------------------------
# The build number the page shows: BUILD_NUMBER if given (the shipped build, e.g. BUILD_NUMBER=1153: a desk build
# counts its own commits, so its N runs ahead of what the owner shipped), else the desk program's own.
version=${BUILD_NUMBER:-}
[ -n "$version" ] || version=$(SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy "$build/apotheca" --demo --view song --hotspots /dev/null < /dev/null 2>/dev/null | sed -n 's/^Apotheca build \([0-9]*\).*/\1/p' | head -1)
python3 "$root/scripts/interactive_manual.py" "$words" "$work/spots" "$work/clips" "$site/src/data/apotheca-manual.json" "$version"
echo "public/apotheca/manual: $(du -sh "$public" | cut -f1) ($(du -ch "$public"/*.png | tail -1 | cut -f1) stills, $(du -ch "$public"/clips/* | tail -1 | cut -f1) clips)"
