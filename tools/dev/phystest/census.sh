#!/bin/bash
# The physics census (E8 of docs/porting/analysis/physics-closing.md): census.txt on every map of a run tree, as a
# bot match of six players, on the Linux build and on the Windows reference; the census lines of each map's
# record side by side in <work>/.cache/census-physics/summary.tsv.
#
#   tools/dev/phystest/census.sh [map-name-pattern]        e.g.  census.sh 'VCTF-*'
set -u
W=/home/ion/WorkUT3
PAT=${1:-*}
OUT=$W/.cache/census-physics; mkdir -p "$OUT"
cd "$W/engine-ut3"
for f in $(find -L "$W/run/ut3-px/UTGame/CookedPC" -name "$PAT.ut3" | sort); do
  map=$(basename "$f" .ut3)
  for side in px ref; do
    PHYSTEST_CLIENT=1 PHYSTEST_NUMPLAY=6 tools/dev/phystest/run.sh $side census "$map" > /dev/null 2>&1
    cp "$W/.cache/px/census-$side.log" "$OUT/$map-$side.log" 2>/dev/null || : > "$OUT/$map-$side.log"
  done
  for side in px ref; do
    printf '%s\t%s\t%s\n' "$map" "$side" "$(grep -a '^[CK] ' "$OUT/$map-$side.log" | tr -d '\r' | tr '\n' ';')"
  done | tee -a "$OUT/summary.tsv"
done
echo done >> "$OUT/summary.tsv"
