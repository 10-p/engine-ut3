#!/bin/bash
# Plays a scripted walk through the game's menus: starts a client on the private X server and feeds it the steps
# of a file (keys, text, waits, screenshots). The same file played on retail's exe and on ours gives named
# screenshots to compare.
#
#   tools/dev/ui-walk.sh <run-tree-name> <out-dir> <steps-file> [game switches...]
#   tools/dev/ui-walk.sh ut3-retail-ref ../.cache/walk/ours  tools/dev/walks/main-menu.walk
#   tools/dev/ui-walk.sh retail-exe     ../.cache/walk/retail tools/dev/walks/main-menu.walk -nohomedir
#
# Steps, one per line ('#' starts a comment):
#   wait <seconds>            let the game run
#   shot <name>               save the screen as <out-dir>/<name>.png
#   key <keysym> [count]      press a key (xdotool names: Return, Escape, Up, Down, Left, Right, Tab, F10 ...)
#   type <text>               type text
#   typefile <file>           type the first line of a file: for text that must not be written into a walk or a log
#   typeparts <file> <keysym> the same, split at '-', with the key pressed between the parts (a product key typed
#                             into four boxes: typeparts ../../.ut3-cdkey Tab)
#   click <x> <y>             move the pointer there (screen pixels) and click
# The game runs windowed with -nosound -unattended -nomoviestartup. Its log is copied to <out-dir>/Launch.log.
# UT3_WINEPREFIX and UT3_DISPLAY choose another wine prefix and display for a second walk at the same time.
# UT3_DISPLAY=:0 runs on the real display and GPU; 'shot' reads the private server's screen, so there use the
# game's own screenshot key instead ("key F9": a .bmp in UTGame/ScreenShots, copied to <out-dir> at the end).
set -u
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
TREE=$W/run/$1; OUT=$(mkdir -p "$2" && cd "$2" && pwd); STEPS=$(realpath "$3"); STEPDIR=$(dirname "$STEPS"); shift 3
export HOME=$W/.wine-home WINEPREFIX=${UT3_WINEPREFIX:-$W/.wine-prefix} WINEDEBUG=${WINEDEBUG:--all} DISPLAY=${UT3_DISPLAY:-:97}
export WINEDLLOVERRIDES="${WINEDLLOVERRIDES:-mscoree,mshtml=;winedbg.exe=d;d3dx9_35,d3dx10_35=n,b}"
unset WAYLAND_DISPLAY
# UT3_DISPLAY may be the real display (":0": the machine's GPU); the private X server is started for any other
[ "$DISPLAY" = ":0" ] || "$W/bin/xvfb-up.sh" "$DISPLAY"
rm -f "$OUT"/*.png "$TREE/UTGame/Logs/Launch.log"
shot() { python3 -W ignore "$W/tools/xwd2png.py" "$W/.cache/xvfb/Xvfb_screen0" "$OUT/$1.png" > /dev/null; }
cd "$TREE/Binaries" || exit 2
wine UT3.exe -windowed -nosound -unattended -nopause -forcelogflush -nomoviestartup "$@" > "$OUT/run.log" 2>&1 &
PID=$!
while IFS= read -r line || [ -n "$line" ]; do
  set -- $line; [ $# = 0 ] && continue
  kill -0 $PID 2>/dev/null || { echo "the game ended before: $line" | tee -a "$OUT/run.log"; break; }
  case $1 in
    \#*) ;;
    wait) sleep "$2" ;;
    shot) shot "$2" ;;
    key) for _ in $(seq "${3:-1}"); do xdotool key --delay 80 "$2"; sleep 0.25; done ;;
    type) xdotool type --delay 80 "${line#type }" ;;
    typefile) xdotool type --delay 80 "$(head -1 "$2")" ;;
    typeparts)
      IFS=- read -r -a parts < "$2"; n=0
      for part in "${parts[@]}"; do
        [ $n -gt 0 ] && { xdotool key --delay 80 "$3"; sleep 0.3; }
        xdotool type --delay 80 "$part"; sleep 0.3; n=$((n + 1))
      done ;;
    click) xdotool mousemove "$2" "$3"; sleep 0.6; xdotool mousedown 1; sleep 0.2; xdotool mouseup 1 ;;
    *) echo "unknown step: $line" | tee -a "$OUT/run.log" ;;
  esac
done < "$STEPS"
kill $PID 2>/dev/null
/usr/lib/x86_64-linux-gnu/wine/wineserver -k 2>/dev/null
for l in "$TREE/UTGame/Logs/Launch.log" "$TREE/User/UTGame/Logs/Launch.log"; do [ -e "$l" ] && cp "$l" "$OUT/Launch.log"; done
for d in "$TREE/UTGame/ScreenShots" "$TREE/User/UTGame/ScreenShots"; do
  [ -d "$d" ] && for f in "$d"/*.bmp; do [ -e "$f" ] && python3 -c "import sys; from PIL import Image; Image.open(sys.argv[1]).save(sys.argv[2])" "$f" "$OUT/$(basename "${f%.bmp}").png" && rm "$f"; done
done
ls "$OUT"/*.png 2>/dev/null | wc -l | sed 's/$/ screenshots/'
