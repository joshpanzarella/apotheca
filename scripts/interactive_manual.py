#!/usr/bin/env python3
"""The interactive manual's data for the website (docs/plans/interactive-manual-plan.md).

    interactive_manual.py WORDS SPOTS_DIR CLIPS_DIR OUT_JSON [BUILD]

WORDS is docs/manual-hotspots.json; SPOTS_DIR holds SCREEN.json, what `apotheca --hotspots` wrote for each screen;
CLIPS_DIR holds NAME.mp4 / .png from scripts/make-clips.sh with WEB=1. Writes OUT_JSON, the site's
src/data/apotheca-manual.json: every screen with its still and its parts, each part's words from WORDS (SCREEN:ID
first, then ID) and its clip. Generated: never edited by hand. Fails on a part with no words, as hotspots_test does.
"""
import json
import os
import subprocess
import sys

TABS = ["SONG", "PTRN", "PADS", "FX", "MOD", "INST", "SET"]  # app/ui.hpp's kTabNames, in order
STILLS = "/apotheca/manual"  # where the site serves them (public/apotheca/manual)


def duration(path):
    out = subprocess.run(["ffprobe", "-v", "error", "-show_entries", "format=duration", "-of", "csv=p=0", path],
                         capture_output=True, text=True, check=True).stdout.strip()
    return round(float(out), 2)


def main():
    words_path, spots_dir, clips_dir, out_path = sys.argv[1:5]
    build = sys.argv[5] if len(sys.argv) > 5 else ""
    with open(words_path) as f:
        words = json.load(f)
    parts, base = words["parts"], words["manualBase"]
    clips_used, screens = {}, []
    for screen in words["screens"]:
        with open(os.path.join(spots_dir, screen["id"] + ".json")) as f:
            drawn = json.load(f)
        spots = []
        for spot in drawn["hotspots"]:
            sid = spot["id"]
            part = parts.get(screen["id"] + ":" + sid) or parts.get(sid)
            if not part:
                sys.exit(f"{screen['id']}: {sid} has no words in {words_path}")
            entry = {
                "id": sid,
                "rect": spot["rect"],
                "title": part["title"],
                "overview": part["overview"],
                "buttons": part["buttons"],
                "tip": part["tip"],
                "manualLink": base + part["manual"],
            }
            clip = part.get("clip")
            if clip:
                if clip not in clips_used:
                    mp4 = os.path.join(clips_dir, clip + ".mp4")
                    if not os.path.exists(mp4):
                        sys.exit(f"no {mp4}: make the clips first")
                    clips_used[clip] = {
                        "id": clip,
                        "mp4": f"{STILLS}/clips/{clip}.mp4",
                        "poster": f"{STILLS}/clips/{clip}.png",
                        "seconds": duration(mp4),
                    }
                entry["clip"] = clips_used[clip]
            spots.append(entry)
        # Bigger parts first: the site lays the smaller over them (hotspots_test holds them nested or apart).
        spots.sort(key=lambda s: -s["rect"][2] * s["rect"][3])
        entry = {
            "id": screen["id"],
            "title": screen["title"],
            "tab": drawn["tab"],
            "about": screen["about"],
            "still": f"{STILLS}/{screen['id']}.png",
            "width": drawn["width"],
            "height": drawn["height"],
            "hotspots": spots,
        }
        entry["group"] = screen["group"]  # the site's row of screens under the tab (an instrument's pages are one)
        if screen.get("section"):
            entry["section"] = screen["section"]  # a row-one button of its own (HELP), not the tab's
        if screen.get("kind"):
            entry["kind"] = screen["kind"]  # a drum track's or a synth's: the site's INST and PTRN tabs keep to the kind
        screens.append(entry)
    out = {
        "generated": "by scripts/interactive-manual.sh in the apotheca repository; do not edit",
        "build": build,
        "tabs": TABS,
        "screens": screens,
    }
    with open(out_path, "w") as f:
        json.dump(out, f, indent=1)
        f.write("\n")
    print(f"{out_path}: {len(screens)} screens, {sum(len(s['hotspots']) for s in screens)} hot spots, {len(clips_used)} clips")


if __name__ == "__main__":
    main()
