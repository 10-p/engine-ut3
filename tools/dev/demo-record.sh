#!/bin/bash
# Records a demo of a bot match in which the scripted player of the shader pair census fires every weapon
# (tools/dev/phystest/weapons.txt), for use as a benchmark: played back, a demo shows the same actors, shots and
# effects every time, which a live bot match does not.
#
#   tools/dev/demo-record.sh <map> <name> [seconds, default 58]      -> <work>/bench-demos/<name>.demo
#   tools/dev/demo-record.sh DM-Deck benchdeck
#
# Runs the Linux build in <work>/run/ut3-retail-linux on the machine's display (DEMO_TREE names another tree).
# That tree's script packages must be the ones of where the demo is played: a demo names every script package it
# was recorded with, by identity, and refuses others (the page takes its OnlineSubsystemPC.u from this tree).
# Played with the console command "demoplay <name>?timedemo": every recorded frame once, as fast as they come, and
# the log ends with "Demo ... ended: N frames in S seconds". tools/web/page-assemble.sh puts the demos of
# <work>/bench-demos into the page.
set -eu
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
MAP=$1; NAME=$2; SECS=${3:-58}; T=$W/run/${DEMO_TREE:-ut3-retail-linux}
cp "$REPO/build-native/Binaries/UT3" "$T/Binaries/UT3"
python3 "$REPO/tools/dev/set-quality.py" "$T" 5 --res 1280x720 > /dev/null
S=$W/.cache/scratch/demo-record-$NAME.txt
{ echo "1.0 player A"; echo "1.5 console God"; echo "1.6 console AllWeapons"; echo "1.7 console AllAmmo"; echo "2.0 console demorec $NAME"
  grep -v '^#' "$REPO/tools/dev/phystest/weapons.txt" | awk -v end="$SECS" '$1+0 >= 2.5 && $1+0 < end+2'
  echo "$((SECS + 2)).0 console demostop"; echo "$((SECS + 4)).0 quit"; } > "$S"
UT3_DISPLAY=${UT3_DISPLAY:-:0} "$W/bin/capped" 6G $((SECS + 120)) -- "$W/bin/native-run.sh" "$T" $((SECS + 100)) "$W/.cache/scratch/demo-record-$NAME.out" UT3 \
  "$MAP?NumPlay=8?QuickStart=1" -windowed -nosound -unattended -nopause -nomoviestartup "-phystest=$S" "-physlog=$W/.cache/scratch/demo-record-$NAME.phys" > /dev/null 2>&1 || true
grep -a "Demo .*stopped at frame" "$T/UTGame/Logs/Launch.log" || { echo "no demo was recorded: see $T/UTGame/Logs/Launch.log"; exit 1; }
mkdir -p "$W/bench-demos"; cp "$T/UTGame/Demos/$NAME.demo" "$W/bench-demos/$NAME.demo"
ls -la "$W/bench-demos/$NAME.demo"
