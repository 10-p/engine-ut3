#!/usr/bin/env bash
# listen-server-test.sh: a listen server (a game that hosts, as Host Game makes it) and a client that joins it by
# address. The host plays DM-Deck with ?listen; a second game joins 127.0.0.1 on the host's port as "JoinPlayer";
# each is then asked which players its world has. Passes when both worlds list the host's player and JoinPlayer.
#
#   tools/dev/listen-server-test.sh [host run tree, default run/ut3-px] [client run tree, default the same]
#
# Without a display (null renderer). The host listens on port 7798.
set -u
W=/home/ion/WorkUT3
HOST=${1:-run/ut3-px}
CLIENT=${2:-$HOST}
O=$W/.cache/scratch
cd "$W" || exit 1
mkdir -p "$O"
printf '80.0 console getall PlayerReplicationInfo PlayerName\n82.0 quit\n' > "$O/listen-host.txt"
printf '18.0 console getall PlayerReplicationInfo PlayerName\n20.0 quit\n' > "$O/listen-client.txt"
rm -f "$O/listen-host.out" "$O/listen-client.out"
bin/capped 6G 160 -- bin/native-run.sh "$HOST" 140 "$O/listen-host.out" UT3 "DM-Deck?listen?NumPlay=1?QuickStart=1" \
  -seekfreeloading -nosound -nullrhi -log -stdout -unattended -nomoviestartup -port=7798 \
  "-phystest=$O/listen-host.txt" "-physlog=$O/listen-host.phys" >/dev/null 2>&1 &
HOSTRUN=$!
for i in $(seq 90); do grep -aq 'up for play' "$O/listen-host.out" 2>/dev/null && break; sleep 1; done
sleep 5
bin/capped 6G 100 -- bin/native-run.sh "$CLIENT" 80 "$O/listen-client.out" UT3 "127.0.0.1:7798?Name=JoinPlayer" -seekfreeloading -nosound \
  -nullrhi -log -stdout -unattended -nomoviestartup "-phystest=$O/listen-client.txt" "-physlog=$O/listen-client.phys" >/dev/null 2>&1
wait $HOSTRUN
RC=0
for side in host client; do
  names=$(grep -a '^Log: [0-9]*) .*PlayerName = ' "$O/listen-$side.out" | sed 's/.*PlayerName = //' | sort | tr '\n' ' ')
  echo "$side sees: $names"
  count=$(echo "$names" | wc -w)
  case "$names" in *JoinPlayer*) [ "$count" = 2 ] || { echo "FAILED: the $side lists $count players"; RC=1; };; *) echo "FAILED: the $side does not list JoinPlayer"; RC=1;; esac
done
grep -a 'Critical\|Assertion failed' "$O/listen-host.out" "$O/listen-client.out" | head -3
[ $RC = 0 ] && echo "listen server: the client joined the host"
exit $RC
