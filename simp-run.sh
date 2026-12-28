#!/usr/bin/env bash
# Run one SIM.P scene headless. usage: simp-run.sh <scene.lua> <name> [ENV=val ...]
set -u
B=/home/rajah/development/stratagus-sim-p-glm
SCENE=$1; NAME=$2; shift 2
OUT=$B/evidence/SIMP/$NAME
rm -rf "$OUT"; mkdir -p "$OUT/user/wc2"
printf 'wc2 = wc2 or {}\nwc2.preferences = wc2.preferences or {}\nwc2.preferences.ShowTips = false\nwc2.preferences.MusicEnabled = false\nwc2.preferences.VideoFullScreen = false\nwc2.preferences.VideoHeight = 800\nwc2.preferences.VideoWidth = 1280\n' > "$OUT/user/wc2/preferences.lua"
cd /home/rajah/development/stratagus-builder/build/data/timeless-tales || exit 1
env "$@" SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy timeout -k 5 240 \
  "$B/bld/stratagus" -d "$PWD" -u "$OUT/user" -W 1280x800 -v 1280x800 -g -V classic \
  -c "$SCENE" > "$OUT/stdout.txt" 2>&1
rc=$?
echo "rc=$rc" | tee "$OUT/rc.txt"
grep -E "SIMPGAP|SIMPSTOP|SIMPCROSS|SIMPMINE" "$OUT/stdout.txt" | tail -15
