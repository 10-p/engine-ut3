#!/bin/bash
# The game server's own web server (UWeb), tried with its test application: a dedicated server on DM-Deck with
# UWeb.HelloWeb at /Hello on port 8197 (retail's inis leave the web server off; the switches below turn it on for
# this run only), then pages are fetched with the application's user and password (test, test).
#   tools/dev/uweb-test.sh [run tree, default <work>/run/ut3-px]
# Expected: the form page, the form's answer with the values sent, the front page, a redirect for a path no
# application has, and "401 Unauthorized" without the password.
W=/home/ion/WorkUT3; TREE=${1:-$W/run/ut3-px}; O=$W/.cache/scratch; mkdir -p "$O"; rm -f "$O/uweb.out"
cd "$W"
(bin/capped 6G 100 -- bin/native-run.sh "$TREE" 70 "$O/uweb.out" UT3 server "DM-Deck?NumPlay=0" -seekfreeloading -unattended -nullrhi \
  -nosound -log -stdout '-ini:Web:[UWeb.WebServer]:bEnabled=True' '-ini:Web:[UWeb.WebServer]:ListenPort=8197' \
  '-ini:Web:[UWeb.WebServer]:Applications[0]=UWeb.HelloWeb' '-ini:Web:[UWeb.WebServer]:ApplicationPaths[0]=/Hello' \
  '-ini:Web:[UWeb.WebServer]:Applications[1]=' > /dev/null 2>&1 &)
S=$(date +%s)
until grep -a -q "Web Server Created\|Unable to bind\|not enabled" "$O/uweb.out" 2>/dev/null || [ $(( $(date +%s) - S )) -ge 60 ]; do sleep 1; done
grep -a 'Web Server Created\|Unable to bind\|not enabled' "$O/uweb.out" | cut -c1-120
sleep 2
for u in "/Hello/form.html" "/Hello/submit.html?TestEdit=abc&selecter=two&selecter=three" "/Hello/" "/nothing"; do
  echo "== GET $u"; curl -sS -m 6 -i -u test:test "http://127.0.0.1:8197$u" 2>&1 | head -14 | cut -c1-200
done
echo "== GET /Hello/ without the password"; curl -sS -m 6 -i "http://127.0.0.1:8197/Hello/" 2>&1 | head -2
until [ $(( $(date +%s) - S )) -ge 73 ]; do sleep 2; done
bin/strays.sh | tail -1
echo "faults in the server's log: $(grep -a -c 'Critical\|Assert failed' "$O/uweb.out")"
