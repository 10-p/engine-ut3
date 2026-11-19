#!/bin/bash
# The physics census (E8 of docs/porting/analysis/physics-closing.md): census.txt on every map of a run tree, as a
# bot match of six players, on the Linux build and on the Windows reference; the census lines of each map's
# record side by side in <work>/.cache/census-physics/summary.tsv. The hulls each map asks the layer for are
# cooked again on PhysX 2.7.3 and on the layer (physcall "hulls", tools/dev/physcall/hulls.py: how many are equal
# and the furthest apart) into hulls.tsv beside it; that needs physcall built both ways (tools/dev/physcall/run.sh).
#
#   tools/dev/phystest/census.sh [map-name-pattern]        e.g.  census.sh 'VCTF-*'
set -u
W=/home/ion/WorkUT3
PAT=${1:-*}
OUT=$W/.cache/census-physics; mkdir -p "$OUT"
SDK=$W/.cache/physx273/linux/root/usr; P273=$W/.cache/physcall/physcall-273
cd "$W/engine-ut3"
for f in $(find -L "$W/run/ut3-px/UTGame/CookedPC" -name "$PAT.ut3" | sort); do
  map=$(basename "$f" .ut3)
  rm -f "$OUT/$map-hulls.txt"
  for side in px ref; do
    H=; [ $side = px ] && H=$OUT/$map-hulls.txt
    env ${H:+NXCOMPAT_HULLS=$H} PHYSTEST_CLIENT=1 PHYSTEST_NUMPLAY=6 tools/dev/phystest/run.sh $side census "$map" > /dev/null 2>&1
    cp "$W/.cache/px/census-$side.log" "$OUT/$map-$side.log" 2>/dev/null || : > "$OUT/$map-$side.log"
  done
  for side in px ref; do
    printf '%s\t%s\t%s\n' "$map" "$side" "$(grep -a '^[CK] ' "$OUT/$map-$side.log" | tr -d '\r' | tr '\n' ';')"
  done | tee -a "$OUT/summary.tsv"
  if [ -s "$OUT/$map-hulls.txt" ] && [ -x "$P273" ]; then
    PHYSCALL_HULLS=$OUT/$map-hulls.txt HOME=$W/.native-home LD_LIBRARY_PATH=$SDK/lib:$SDK/lib/PhysX/v2.7.3 "$P273" hulls > "$OUT/$map-hulls-273.txt" 2> /dev/null
    PHYSCALL_HULLS=$OUT/$map-hulls.txt "$W/engine-ut3/${UT3_BUILD:-build-native}/tools/physcall" hulls > "$OUT/$map-hulls-layer.txt" 2> /dev/null
    printf '%s\t%s\n' "$map" "$(python3 tools/dev/physcall/hulls.py "$OUT/$map-hulls.txt" "$OUT/$map-hulls-273.txt" "$OUT/$map-hulls-layer.txt" | sed -n '1p;4p;6p' | tr -s ' ' | tr '\n' ';')" | tee -a "$OUT/hulls.tsv"
  fi
done
echo done >> "$OUT/summary.tsv"
