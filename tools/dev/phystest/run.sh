#!/bin/bash
# The scripted physics test (Source/Engine/Src/UT3PhysTest.cpp) on one build, for comparing the records of two.
#   run.sh px  <script> [map]    the Linux build with the layer over PhysX 3.4 (run tree <work>/run/ut3-px)
#   run.sh ref <script> [map]    the Windows reference build with PhysX 2.7, under wine (<work>/run/ut3-retail-ref)
#   run.sh refn <script> [map]   the reference again with the script's TELEPORT (or spawnat) a tenth of a unit further east: how
#                                far the reference's own record moves for so small a change (certify-physics.py
#                                allows the layer that much)
#   run.sh pxn <script> [map]    the same for the Linux build: how far the layer's own record moves
# The map is VCTF-Sandstorm unless the script has a line "# map <name>" or one is given here.
# <script> is a file of this folder without ".txt". The record goes to <work>/.cache/px/<script>-<side>.log, the
# run's own output beside it as .out. Both sides run a dedicated server with -benchmark (every frame the same
# length: -benchmarkfps=30, since a server ignores -benchmark and would step by the clock, each run a little
# differently; PHYSTEST_FPS=60 gives another length). NXCOMPAT_LOG=1 sends the messages of PhysX 3.4 and of the
# layer to the px run's output.
# Both sides run at compatibility level 5 (-CompatScale=5: the top settings, whatever a run before left in the
# tree's ini): the detail level decides which actors a level makes and what the game does with them (shadows
# turned off when driving at low detail draw random numbers), so the two must be the same.
# PHYSTEST_CLIENT=1 runs a client with one player and the null renderer instead of a server: for scripts that act
# as the player ("player", "console", "hold": hoverboard.txt). PHYSTEST_NUMPLAY=<n> makes it a match of n players,
# bots filling (census.txt).
set -u
# (the work folder is the repository's parent, as for tools/dev/physcall/run.sh)
W=$(dirname "$(cd "$(dirname "$(readlink -f "$0")")/../../.." && pwd)")
SIDE=$1; N=$2
S=$(dirname "$(readlink -f "$0")")/$N.txt
if [ "$SIDE" = refn ] || [ "$SIDE" = pxn ]; then
  mkdir -p "$W/.cache/px"
  # (a TELEPORT, or a spawnat's offset east of its actor, a tenth of a unit further east)
  awk '$2 == "console" && $3 == "TELEPORT" { $4 = $4 + 0.1 } $2 == "spawnat" && NF >= 8 { $8 = $8 + 0.1 } { print }' "$S" > "$W/.cache/px/$N-nudged.txt"
  S=$W/.cache/px/$N-nudged.txt
fi
# (a script names its map in a comment line "# map <name>"; a map on the command line goes first)
MAP=${3:-$(sed -n 's/^# map \([A-Za-z0-9_-]*\).*/\1/p' "$S" | head -1)}
MAP=${MAP:-VCTF-Sandstorm}
OUT=$W/.cache/px; mkdir -p "$OUT"
cd "$W"
if [ "${PHYSTEST_CLIENT:-0}" = 1 ]; then MODE=; URL="$MAP?NumPlay=${PHYSTEST_NUMPLAY:-1}?QuickStart=1"; else MODE=server; URL="$MAP?NumPlay=0"; fi
if [ "$SIDE" = px ] || [ "$SIDE" = pxn ]; then
  bin/capped 6G 160 -- bin/native-run.sh run/ut3-px 140 "$OUT/$N-$SIDE.out" UT3 $MODE "$URL" -seekfreeloading -unattended \
    -nullrhi -nosound -log -stdout -CompatScale=5 -benchmark -benchmarkfps=${PHYSTEST_FPS:-30} -fixedseed ${PHYSTEST_ARGS:-} "-phystest=$S" "-physlog=$OUT/$N-$SIDE.log"
else
  bin/capped 6G 240 -- bin/wine-run.sh run/ut3-retail-ref 210 "$OUT/$N-$SIDE.out" UT3.com $MODE "$URL" -seekfreeloading \
    -unattended -nullrhi -nosound -log -CompatScale=5 -benchmark -benchmarkfps=${PHYSTEST_FPS:-30} -fixedseed ${PHYSTEST_ARGS:-} "-phystest=Z:${S//\//\\}" "-physlog=Z:${OUT//\//\\}\\$N-$SIDE.log"
fi
echo "$SIDE rc=$?"
grep -a "PhysTest: spawn\|Critical\|Assert" "$OUT/$N-$SIDE.out" | cut -c1-200 | head -5
