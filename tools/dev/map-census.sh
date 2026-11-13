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
set -u
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
TREE=$W/run/$1; SECS=${2:-45}; PAT=${3:-*}
OUT=$W/.cache/census/$1; mkdir -p "$OUT"
[ "$PAT" = '*' ] && : > "$OUT/summary.tsv"
printf 'map\tstarted\tcrash\tscriptwarn\twarn\terror\tfirst problem\n'
for f in $(find -L "$TREE/UTGame/CookedPC" -name "$PAT.ut3" | sort); do
  map=$(basename "$f" .ut3)
  rm -f "$TREE/UTGame/Logs/Launch.log"
  if [ -x "$TREE/Binaries/UT3" ]; then
    "$W/bin/capped" 4G $((SECS + 40)) -- "$W/bin/native-run.sh" "$TREE" "$SECS" "$OUT/$map.out" UT3 \
      "$map?NumPlay=6?QuickStart=1" -nullrhi -nosound -unattended -forcelogflush > /dev/null 2>&1
  else
    "$W/bin/capped" 4G $((SECS + 40)) -- "$W/bin/wine-run.sh" "$TREE" "$SECS" "$OUT/$map.out" UT3.exe \
      "$map?NumPlay=6?QuickStart=1" -nullrhi -nosound -unattended -forcelogflush > /dev/null 2>&1
  fi
  log=$OUT/$map.log; cp "$TREE/UTGame/Logs/Launch.log" "$log" 2>/dev/null || : > "$log"
  started=$(grep -a -c 'START MATCH' "$log"); crash=$(grep -a -c 'Critical error' "$log")
  sw=$(grep -a -c '^ScriptWarning' "$log"); wn=$(grep -a -c '^Warning' "$log"); er=$(grep -a -c '^Error' "$log")
  first=$(grep -a -A3 'Critical error' "$log" | sed -n '2,4p' | tr -d '\r' | tr '\n' ' ' | cut -c1-160)
  printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$map" "$started" "$crash" "$sw" "$wn" "$er" "$first" | tee -a "$OUT/summary.tsv"
done
