#!/bin/bash
# The scripted physics test (Source/Engine/Src/UT3PhysTest.cpp) on one build, for comparing the records of two.
#   run.sh px  <script> [map]    the Linux build with the layer over PhysX 3.4 (run tree <work>/run/ut3-px)
#   run.sh ref <script> [map]    the Windows reference build with PhysX 2.7, under wine (<work>/run/ut3-retail-ref)
# <script> is a file of this folder without ".txt". The record goes to <work>/.cache/px/<script>-<side>.log, the
# run's own output beside it as .out. Both sides run a dedicated server with -benchmark (every frame the same
# length; PHYSTEST_ARGS=-benchmarkfps=60 gives another length). NXCOMPAT_LOG=1 sends the messages of PhysX 3.4 and of the layer to the px run's output.
set -u
W=/home/ion/WorkUT3
SIDE=$1; N=$2; MAP=${3:-VCTF-Sandstorm}
S=$(dirname "$(readlink -f "$0")")/$N.txt
OUT=$W/.cache/px; mkdir -p "$OUT"
cd "$W"
if [ "$SIDE" = px ]; then
  bin/capped 6G 160 -- bin/native-run.sh run/ut3-px 140 "$OUT/$N-px.out" UT3 server "$MAP?NumPlay=0" -seekfreeloading -unattended \
    -nullrhi -nosound -log -stdout -benchmark ${PHYSTEST_ARGS:-} "-phystest=$S" "-physlog=$OUT/$N-px.log"
else
  bin/capped 6G 240 -- bin/wine-run.sh run/ut3-retail-ref 210 "$OUT/$N-ref.out" UT3.com server "$MAP?NumPlay=0" -seekfreeloading \
    -unattended -nullrhi -nosound -log -benchmark ${PHYSTEST_ARGS:-} "-phystest=Z:${S//\//\\}" "-physlog=Z:${OUT//\//\\}\\$N-ref.log"
fi
echo "$SIDE rc=$?"
grep -a "PhysTest: spawn\|Critical\|Assert" "$OUT/$N-$SIDE.out" | cut -c1-200 | head -5
