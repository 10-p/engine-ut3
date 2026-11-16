#!/usr/bin/env bash
# clipboard-test.sh: the client's clipboard on an X display, both ways. Another program (tools/dev/uclip.c) owns
# the clipboard with a console command; the game's quick console pastes it (Tab, Ctrl+V, Enter) and the command
# runs. Then a line is typed into the console and copied (Ctrl+C), and the clipboard is read back.
#
#   tools/dev/clipboard-test.sh [run tree, default run/ut3-px] [display, default :97]
#
# The keys come from xdotool, so the display is a virtual one (never the desktop's: BUILD.md, input on :0).
set -u
W=/home/ion/WorkUT3
TREE=${1:-run/ut3-px}
D=${2:-:97}
O=$W/.cache/scratch
S=$(dirname "$(readlink -f "$0")")
cd "$W" || exit 1
mkdir -p "$O"
cc -O1 -o "$O/uclip" "$S/uclip.c" $(sdl2-config --cflags --libs) || exit 1
rm -f "$O/clip.out" "$O/clip-get.out"
DISPLAY=$D SDL_VIDEODRIVER=x11 "$O/uclip" set "unsuppress DevLoad" 400 >/dev/null 2>&1 &
OWNER=$!
UT3_DISPLAY=$D bin/capped 6G 420 -- bin/native-run.sh "$TREE" 400 "$O/clip.out" UT3 "DM-Deck?NumPlay=1?QuickStart=1" \
  -seekfreeloading -nosound -nullrhi -log -stdout -windowed -ResX=640 -ResY=480 -nomoviestartup >/dev/null 2>&1 &
GAME=$!
while ! grep -a -q "START MATCH" "$O/clip.out" 2>/dev/null; do sleep 1; kill -0 $GAME 2>/dev/null || { echo "the game ended early"; exit 1; }; done
sleep 3
X="env DISPLAY=$D xdotool"
WINDOW=$($X search --name "UnrealEngine3" 2>/dev/null | tail -1)
$X windowfocus "$WINDOW"; sleep 1
$X key Tab; sleep 0.5; $X key ctrl+v; sleep 0.5; $X key Return; sleep 1
$X key Tab; sleep 0.5; $X type --delay 60 "clipcopy42"; sleep 0.5; $X key ctrl+c; sleep 0.5; $X key Escape; sleep 1
DISPLAY=$D SDL_VIDEODRIVER=x11 "$O/uclip" get > "$O/clip-get.out" 2>&1
pkill -TERM -P $GAME 2>/dev/null; wait $GAME
kill $OWNER 2>/dev/null
RC=0
grep -a -q "Unsuppressed event DevLoad" "$O/clip.out" && echo "paste: the pasted command ran" || { echo "paste: FAILED, the pasted command did not run"; RC=1; }
[ "$(cat "$O/clip-get.out")" = "clipcopy42" ] && echo "copy: the clipboard holds the console's line" || { echo "copy: FAILED, the clipboard holds: $(cat "$O/clip-get.out")"; RC=1; }
exit $RC
