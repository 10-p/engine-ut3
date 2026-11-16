#!/usr/bin/env bash
# windows-client-test.sh: the Windows build (under wine) joins a Linux dedicated server. The server plays DM-Deck
# with two bots; the Windows game joins 127.0.0.1 on the server's port and is asked which players its world has.
# Passes when it lists three: the two bots and itself (under its profile's name). Both trees need the same
# OnlineSubsystemPC.u: a package that differs between client and server makes the server refuse the client.
#
#   tools/dev/windows-client-test.sh [Linux run tree, default run/ut3-px] [Windows run tree, default run/ut3-retail-ref]
#
# Without a display (null renderer; wine under its own virtual X server). The server listens on port 7799.
set -u
W=/home/ion/WorkUT3
LINUX=${1:-run/ut3-px}
WINDOWS=${2:-run/ut3-retail-ref}
O=$W/.cache/scratch
cd "$W" || exit 1
mkdir -p "$O"
printf '25.0 console getall PlayerReplicationInfo PlayerName\n27.0 quit\n' > "$WINDOWS/Binaries/wincl-test.txt"
rm -f "$O/wincl-server.out" "$O/wincl-client.out" "$WINDOWS/UTGame/Logs/Launch.log"
bin/capped 6G 200 -- bin/native-run.sh "$LINUX" 180 "$O/wincl-server.out" UT3 server "DM-Deck?NumPlay=3?bForceBots=1?MinNetPlayers=1" \
  -seekfreeloading -nosound -nullrhi -log -stdout -unattended -port=7799 >/dev/null 2>&1 &
SERVER=$!
for i in $(seq 90); do grep -aq 'up for play' "$O/wincl-server.out" 2>/dev/null && break; sleep 1; done
sleep 3
bin/capped 6G 170 -- bin/wine-run.sh "$WINDOWS" 150 "$O/wincl-client.out" UT3.exe "127.0.0.1:7799" -seekfreeloading -nosound \
  -nullrhi -log -unattended -nomoviestartup -nohomedir -forcelogflush -phystest=wincl-test.txt >/dev/null 2>&1
pkill -TERM -P $SERVER 2>/dev/null; wait $SERVER
LOG="$WINDOWS/UTGame/Logs/Launch.log"
RC=0
names=$(grep -a '^Log: [0-9]*) .*PlayerName = ' "$LOG" | tr -d '\r' | sed 's/.*PlayerName = //' | sort | tr '\n' ' ')
echo "the Windows client sees: $names"
count=$(echo "$names" | wc -w)
if [ "$count" -lt 3 ]; then echo "FAILED: it lists $count players"; RC=1; fi
grep -a 'Pending connect.*failed' "$LOG" | tr -d '\r' | head -2
grep -a 'Critical\|Assertion failed' "$LOG" "$O/wincl-server.out" | head -3
[ $RC = 0 ] && echo "the Windows build joined the Linux server"
exit $RC
