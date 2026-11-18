#!/bin/bash
# Grows the OpenGL renderer's list of shader pairs (GLCache/ProgramPairs.bin) from play, not from still views: a
# bot match per map and quality bucket in which the local player takes every weapon and fires both modes
# (tools/dev/phystest/weapons.txt) while the bots fight, drive and die around. The list of the run tree grows as
# pairs are met; tools/web/page-assemble.sh and tools/dev/mkdist.sh ship that list.
#
#   tools/dev/pairs-census.sh [-t <run tree>] [-q "<buckets>"] [-s <script>] <map>...
#   tools/dev/pairs-census.sh -q "5 3 1" DM-Deck VCTF-Sandstorm WAR-Torlan
#   tools/dev/pairs-census.sh -s driving VCTF-Sandstorm WAR-Torlan      the player calls up and drives every
#                                                                       vehicle (tools/dev/phystest/driving.txt)
#
# The tree is <work>/run/ut3-retail-linux2 unless -t names another; it gets build-native's binary. Runs on the
# machine's GPU (display :0), about two minutes a run. Each line: the pairs the list had and has, and how many
# were compiled at their first draw in that run (what a player without them would have felt).
set -u
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
TREE=ut3-retail-linux2; BUCKETS="5 1"; SCRIPT=weapons
while getopts t:q:s: o; do case $o in t) TREE=$OPTARG;; q) BUCKETS=$OPTARG;; s) SCRIPT=$OPTARG;; esac; done; shift $((OPTIND-1))
T=$W/run/$TREE; OUT=$W/.cache/pairs-census; mkdir -p "$OUT"
cp "$REPO/build-native/Binaries/UT3" "$T/Binaries/UT3" || exit 2
LIST=$T/UTGame/GLCache/ProgramPairs.bin
count() { python3 "$REPO/tools/dev/glpairs.py" count "$LIST" 2>/dev/null | awk '{print $1}'; }
for MAP in "$@"; do for Q in $BUCKETS; do
  python3 "$REPO/tools/dev/set-quality.py" "$T" "$Q" --res 1280x720 > /dev/null || exit 2
  BEFORE=$(count)
  UT3_DISPLAY=${UT3_DISPLAY:-:0} "$W/bin/capped" 6G 400 -- "$W/bin/native-run.sh" "$T" 380 "$OUT/$MAP-q$Q.out" UT3 \
    "$MAP?NumPlay=10?QuickStart=1" -windowed -nosound -unattended -nopause -nomoviestartup -forcelogflush \
    "-phystest=$REPO/tools/dev/phystest/$SCRIPT.txt" "-physlog=$OUT/$MAP-q$Q.phys" > /dev/null 2>&1
  cp "$T/UTGame/Logs/Launch.log" "$OUT/$MAP-q$Q.log" 2>/dev/null
  echo "$MAP bucket $Q: $BEFORE -> $(count) pairs; $(grep -ac 'was compiled at its first draw' "$OUT/$MAP-q$Q.log") compiled at first draw; exit $(grep -a '^rc=' "$OUT/$MAP-q$Q.out" | cut -d= -f2)$(grep -aq 'Critical' "$OUT/$MAP-q$Q.log" && echo ' CRITICAL ERROR')"
done; done
