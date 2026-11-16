#!/bin/bash
# Warning census: every map of a run tree as a dedicated server with bots for a set time, on retail's own exe
# (under wine) or on ours, each map's log kept; tools/dev/warning-diff.py then compares two such folders by the
# text of their warnings.
#
#   tools/dev/warning-census.sh <run-tree-name> [seconds-per-map] [map-name-pattern]
#   tools/dev/warning-census.sh retail-exe 60          retail's UT3.exe (tools/dev/mkrun.sh --retail-exe)
#   tools/dev/warning-census.sh ut3-retail-linux2 60   our Linux build on the same content
#
# A tree with a Linux build (Binaries/UT3) runs natively, the others under wine with -nohomedir (retail's exe then
# keeps its inis and its log inside the tree). The logs go to <work>/.cache/warnings/<tree>/<Map>.log, with one
# line per map in summary.tsv there: the game's lines, script warnings, warnings, errors, and whether it stopped
# on an error (a map whose crash column is not 0 has no census: its log ends at the error). Two trees can run at
# once.
set -u
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
TREE=$W/run/$1; SECS=${2:-60}; PAT=${3:-*}
OUT=$W/.cache/warnings/$1; mkdir -p "$OUT"
[ "$PAT" = '*' ] && : > "$OUT/summary.tsv"
printf 'map\tlines\tscriptwarn\twarn\terror\tcrash\n'
for f in $(find -L "$TREE/UTGame/CookedPC" -name "$PAT.ut3" | sort); do
  map=$(basename "$f" .ut3)
  case "$map" in UTFrontEnd|UTCin-*|EnvyEntry|*_LOC_*) continue;; esac
  rm -f "$TREE/UTGame/Logs/Launch.log"
  if [ -x "$TREE/Binaries/UT3" ]; then
    "$W/bin/capped" 4G $((SECS + 40)) -- "$W/bin/native-run.sh" "$TREE" "$SECS" "$OUT/$map.out" UT3 server \
      "$map?NumPlay=6?bForceBots=1?QuickStart=1" -nullrhi -nosound -unattended -forcelogflush > /dev/null 2>&1
  else
    "$W/bin/capped" 4G $((SECS + 60)) -- "$W/bin/wine-run.sh" "$TREE" "$SECS" "$OUT/$map.out" UT3.com server \
      "$map?NumPlay=6?bForceBots=1?QuickStart=1" -nohomedir -nosound -unattended -forcelogflush > /dev/null 2>&1
  fi
  log=$OUT/$map.log; cp "$TREE/UTGame/Logs/Launch.log" "$log" 2>/dev/null || : > "$log"
  printf '%s\t%s\t%s\t%s\t%s\t%s\n' "$map" "$(wc -l < "$log")" "$(grep -a -c '^ScriptWarning' "$log")" "$(grep -a -c '^Warning' "$log")" \
    "$(grep -a -c '^Error' "$log")" "$(grep -a -c '^Critical: \(appError\|Assertion\)\|Critical error' "$log")" | tee -a "$OUT/summary.tsv"
done
