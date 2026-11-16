#!/usr/bin/env bash
# demo-client-test.sh: a demo recorded by a network client and played back. A dedicated server runs DM-Deck with
# bots, a client joins it, records twelve seconds (demorec) and leaves; the demo is then played and the playback
# is asked what it is: the world must know it is a playback (WorldInfo.bWithinDemoPlayback, which script sets
# from the recording) and must have the recorded player's controller with a HUD.
#
#   tools/dev/demo-client-test.sh [run tree, default run/ut3-px]
#
# Without a display (null renderer). The server listens on port 7797.
set -u
W=/home/ion/WorkUT3
TREE=${1:-run/ut3-px}
O=$W/.cache/scratch
cd "$W" || exit 1
mkdir -p "$O"
printf '14.0 console demorec democlienttest\n26.0 console demostop\n28.0 quit\n' > "$O/demo-client-rec.txt"
printf '1.0 console demoplay democlienttest\n9.0 console getall WorldInfo bWithinDemoPlayback\n9.2 console getall PlayerController myHUD\n9.4 console getall PlayerController bDemoOwner\n14.0 quit\n' > "$O/demo-client-play.txt"
rm -f "$O/demo-client-srv.out" "$O/demo-client-rec.out" "$O/demo-client-play.out" "$TREE/UTGame/Demos/democlienttest.demo"
bin/capped 6G 120 -- bin/native-run.sh "$TREE" 100 "$O/demo-client-srv.out" UT3 server "DM-Deck?NumPlay=4?bForceBots=1" \
  -seekfreeloading -nosound -nullrhi -log -stdout -unattended -port=7797 >/dev/null 2>&1 &
SERVER=$!
sleep 12
bin/capped 6G 100 -- bin/native-run.sh "$TREE" 80 "$O/demo-client-rec.out" UT3 "127.0.0.1:7797" -seekfreeloading -nosound -nullrhi -log -stdout \
  -unattended -nomoviestartup "-phystest=$O/demo-client-rec.txt" "-physlog=$O/demo-client-rec.phys" >/dev/null 2>&1
pkill -TERM -P $SERVER 2>/dev/null; wait $SERVER
grep -a "Demo .*stopped at frame" "$O/demo-client-rec.out" || { echo "FAILED: the client recorded no demo"; exit 1; }
bin/capped 6G 200 -- bin/native-run.sh "$TREE" 180 "$O/demo-client-play.out" UT3 "DM-Deck?NumPlay=1?QuickStart=1" -seekfreeloading -nosound -nullrhi -log \
  -stdout -unattended -nomoviestartup "-phystest=$O/demo-client-play.txt" "-physlog=$O/demo-client-play.phys" >/dev/null 2>&1
grep -a "^Log: [0-9]*) " "$O/demo-client-play.out" | cut -c1-170
RC=0
grep -a -q "WorldInfo DM-Deck.*bWithinDemoPlayback = True" "$O/demo-client-play.out" || { echo "FAILED: the playback does not know it is one (or ended early)"; RC=1; }
grep -a -q "PlayerController DM-Deck.*myHUD = [A-Za-z]*HUD'" "$O/demo-client-play.out" || { echo "FAILED: the playback has no player controller with a HUD"; RC=1; }
grep -a -q "Critical\|Assertion failed" "$O/demo-client-play.out" && { echo "FAILED: the playback crashed"; RC=1; }
[ $RC = 0 ] && echo "the client's demo plays"
exit $RC
