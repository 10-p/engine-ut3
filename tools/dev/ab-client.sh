#!/bin/bash
# A/B run of a game client: the same command line on Epic's prebuilt January 2008 exe (run/epic-ref) and on our
# build (run/<tree>), then a screenshot diff of the last frame and a diff of the two engine logs.
#
#   tools/dev/ab-client.sh <tree> <game> <seconds> <url-and-switches...>
#   tools/dev/ab-client.sh ut3-ref ExampleGame 45 ExampleEntry
#
# Results go to <work>/.cache/ab/<tree>-<game>-<map>/{epic,ours}/ (screenshots, run.log, launch.txt) plus diff.png
# and log.diff. Exit status is imgdiff's: 0 when the frames match. AB_SKIP_EPIC=1 reuses the last reference run.
# Both run trees must exist (tools/dev/mkrun.sh) and have their scripts compiled (<game>.com make).
set -u
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
TREE=$1; GAME=$2; SECS=$3; shift 3
OUT=$W/.cache/ab/$TREE-$GAME-$(echo "$1" | tr -c 'A-Za-z0-9\n' _); mkdir -p "$OUT"
ARGS=("$@" -windowed -ResX=1024 -ResY=768 -nosound -unattended -nopause -forcelogflush)

run_side() {  # <side> <run-tree>
  local side=$1 tree=$W/run/$2
  rm -rf "$OUT/$side"
  SHOT_EVERY=${SHOT_EVERY:-15} "$W/bin/capped" 6G $((SECS + 120)) -- \
    "$W/bin/wine-client.sh" "$tree" "$SECS" "$OUT/$side" "$GAME.exe" "${ARGS[@]}"
  # The engine log without what differs between any two runs: timestamps, timings, paths, build identity.
  sed -e 's/^\[[0-9:. ]*\]//' "$tree/$GAME/Logs/Launch.log" | tr -d '\r' |
    grep -a -v -e 'Log file open' -e 'Compiled (' -e 'Base directory' -e 'Bringing World' -e 'took' \
      -e 'Version:' -e 'Command line' -e 'seconds' -e 'Initial startup' -e 'MeasuredPerformanceTime' \
      -e 'memory allocation size' > "$OUT/$side/launch.txt"
}

[ "${AB_SKIP_EPIC:-0}" = 1 ] && [ -d "$OUT/epic" ] || run_side epic epic-ref
run_side ours "$TREE"

last() { ls "$OUT/$1"/shot-*.png | tail -1; }
diff "$OUT/epic/launch.txt" "$OUT/ours/launch.txt" > "$OUT/log.diff"
echo "log: $(grep -c '^<' "$OUT/log.diff") lines only in Epic's, $(grep -c '^>' "$OUT/log.diff") only in ours ($OUT/log.diff)"
python3 "$REPO/tools/dev/imgdiff.py" "$(last epic)" "$(last ours)" --out "$OUT/diff.png"
