#!/bin/bash
# A/B run against the retail game: the same command line on retail's own UT3.exe (run/retail-exe) and on our
# reference build in a retail-mode tree (run/ut3-retail-ref), both at one of the game's quality buckets, then a
# screenshot diff of matching frames.
#
#   tools/dev/ab-retail.sh <quality 1..5> <seconds> <url> [switches...]
#   tools/dev/ab-retail.sh 1 90 "DM-Deck?SpectatorOnly=1?NumPlay=0" -exec=pin.txt
#   tools/dev/ab-retail.sh 5 90 "DM-Deck?SpectatorOnly=1?NumPlay=0" -exec=pin.txt
#
# Graphics checks are run at 1 (lowest) and 5 (highest): the lowest bucket has post-processing, dynamic shadows
# and decals off, so it exercises a fraction of the renderer.
# An exec file is looked up in the Binaries folder of each tree; AB_EXEC=<file> copies one there first.
# A pinned, still view needs the game paused (a Pause line in the exec file): lights, fog and pickups animate.
# The comparison passes below 0.5% of differing pixels (AB_MAX_BAD); two frames of one exe differ by more than
# 0.1% even paused, from what runs on real time.
# Results go to <work>/.cache/ab/retail-<url>-q<quality>/{retail,ours}/ plus diff.png. Exit status is imgdiff's.
# AB_SET="Key=Value ..." overrides single settings of the bucket on both sides. AB_SKIP_RETAIL=1 reuses the last
# retail run. Both trees come from tools/dev/mkrun.sh (--retail-exe, --retail).
set -u
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
Q=$1; SECS=$2; shift 2
OUT=$W/.cache/ab/retail-$(echo "$1" | tr -c 'A-Za-z0-9\n' _)-q$Q; mkdir -p "$OUT"
RES=${AB_RES:-1024x768}
ARGS=("$@" -windowed -nosound -unattended -nopause -forcelogflush -nomoviestartup)

run_side() {  # <side> <run-tree> [extra switches]
  local side=$1 tree=$W/run/$2; shift 2
  [ -n "${AB_EXEC:-}" ] && cp "$AB_EXEC" "$tree/Binaries/"
  # the first start writes UTEngine.ini; the quality bucket is set in it afterwards
  if [ ! -e "$tree/UTGame/Config/UTEngine.ini" ]; then
    "$W/bin/capped" 6G 120 -- "$W/bin/wine-client.sh" "$tree" 40 "$OUT/$side-first" UT3.exe "${ARGS[@]}" "$@"
  fi
  python3 "$REPO/tools/dev/set-quality.py" "$tree" "$Q" --res "$RES" ${AB_SET:-} || exit 2
  rm -rf "$OUT/$side"
  SHOT_EVERY=${SHOT_EVERY:-15} "$W/bin/capped" 6G $((SECS + 120)) -- \
    "$W/bin/wine-client.sh" "$tree" "$SECS" "$OUT/$side" UT3.exe "${ARGS[@]}" "$@"
  cp "$tree/UTGame/Logs/Launch.log" "$OUT/$side/Launch.log"
}

[ "${AB_SKIP_RETAIL:-0}" = 1 ] && [ -d "$OUT/retail" ] || run_side retail retail-exe -nohomedir
run_side ours ut3-retail-ref

# The frame before the last one of each side: the last may be taken while the game is being stopped.
frame() { ls "$OUT/$1"/shot-*.png | tail -2 | head -1; }
python3 "$REPO/tools/dev/imgdiff.py" "$(frame retail)" "$(frame ours)" --out "$OUT/diff.png" --max-bad "${AB_MAX_BAD:-0.5}"
