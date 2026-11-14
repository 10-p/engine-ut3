#!/bin/bash
# Map census: starts a bot match on every map of a retail-mode run tree with the null renderer and records how
# each one went.
#
#   tools/dev/map-census.sh <run-tree-name> [seconds-per-map] [map-name-pattern]
#   tools/dev/map-census.sh ut3-retail 45
#   tools/dev/map-census.sh ut3-retail 45 'WAR-*'
#
# The tree comes from tools/dev/mkrun.sh --retail; one with a Linux build (Binaries/UT3) is run natively, without a
# display, the others under wine. Every map (*.ut3 in UTGame/CookedPC) is started as
# "<Map>?NumPlay=6?QuickStart=1" in the client with -nullrhi -nosound, stopped after the given time, and its log
# kept in <work>/.cache/census/<tree>/<Map>.log. The summary (summary.tsv there) has one line per map: whether the
# match started, whether the engine stopped on an error, and the number of script warnings, warnings and errors.
# Several trees can run at once, each with its own name pattern.
#
# CENSUS_RENDER=1 draws the maps instead: the tree's renderer (OpenGL in a Linux tree) on the display UT3_DISPLAY
# (default :0, the real one) in a 1024x768 window, with -glcheck, at the quality bucket CENSUS_QUALITY (default 5).
# Two more columns: OpenGL errors and renderer warnings in the log, and the shader pairs the program cache knows
# after the map (the tree's UTGame/GLCache/ProgramPairs.bin grows from map to map: that file is what ships).
# The logs go to <work>/.cache/census/<tree>-gl<quality>/.
set -u
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
TREE=$W/run/$1; SECS=${2:-45}; PAT=${3:-*}
RENDER=${CENSUS_RENDER:-0}; Q=${CENSUS_QUALITY:-5}
OUT=$W/.cache/census/$1; [ "$RENDER" = 1 ] && OUT=$OUT-gl$Q; mkdir -p "$OUT"
if [ "$RENDER" = 1 ]; then
  MODE=(-glcheck -windowed -ResX=1024 -ResY=768 -CompatScale=$Q); export UT3_DISPLAY=${UT3_DISPLAY:-:0}; MEM=6G
else
  MODE=(-nullrhi); MEM=4G
fi
[ "$PAT" = '*' ] && : > "$OUT/summary.tsv"
printf 'map\tstarted\tcrash\tscriptwarn\twarn\terror\t%sfirst problem\n' "$([ "$RENDER" = 1 ] && printf 'glerror\tpairs\t')"
for f in $(find -L "$TREE/UTGame/CookedPC" -name "$PAT.ut3" | sort); do
  map=$(basename "$f" .ut3)
  rm -f "$TREE/UTGame/Logs/Launch.log"
  if [ -x "$TREE/Binaries/UT3" ]; then
    "$W/bin/capped" $MEM $((SECS + 40)) -- "$W/bin/native-run.sh" "$TREE" "$SECS" "$OUT/$map.out" UT3 \
      "$map?NumPlay=6?QuickStart=1" "${MODE[@]}" -nosound -unattended -forcelogflush > /dev/null 2>&1
  else
    "$W/bin/capped" $MEM $((SECS + 40)) -- "$W/bin/wine-run.sh" "$TREE" "$SECS" "$OUT/$map.out" UT3.exe \
      "$map?NumPlay=6?QuickStart=1" "${MODE[@]}" -nosound -unattended -forcelogflush > /dev/null 2>&1
  fi
  log=$OUT/$map.log; cp "$TREE/UTGame/Logs/Launch.log" "$log" 2>/dev/null || : > "$log"
  started=$(grep -a -c 'START MATCH' "$log"); crash=$(grep -a -c 'Critical error' "$log")
  sw=$(grep -a -c '^ScriptWarning' "$log"); wn=$(grep -a -c '^Warning' "$log"); er=$(grep -a -c '^Error' "$log")
  first=$(grep -a -A3 'Critical error' "$log" | sed -n '2,4p' | tr -d '\r' | tr '\n' ' ' | cut -c1-160)
  gl=""; [ "$RENDER" = 1 ] && gl=$(printf '%s\t%s\t' "$(grep -a -c 'OpenGL error\|glcheck:\|not complete' "$log")" "$(grep -a 'OpenGL program cache saved' "$log" | tail -1 | sed 's/.*saved: \([0-9]*\) pairs.*/\1/')")
  printf '%s\t%s\t%s\t%s\t%s\t%s\t%s%s\n' "$map" "$started" "$crash" "$sw" "$wn" "$er" "$gl" "$first" | tee -a "$OUT/summary.tsv"
done
