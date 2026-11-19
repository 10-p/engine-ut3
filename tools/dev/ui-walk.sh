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
#   click <x> <y>             move the pointer there and click; pixels of the game's window (which is the screen on
#                             the private X server)
#   double <x> <y>            the same with a double click (opens an item of a list, as in the editor's browser)
#   move <dx> <dy>            move the pointer by that much (steering, where the game has the mouse)
#   point <x> <y>             move the pointer there without clicking
#   mousedown <n>, mouseup <n>  hold and release a mouse button (1 left, 2 middle, 3 right): a drag is point,
#                             mousedown, move ..., mouseup (xdotool input only)
#   keydown <keysym>, keyup <keysym>   hold and release a key (alt+Return is "key alt+Return")
#   focus away|back           give the keyboard to another window (an xmessage), or back to the game's window
#   focus switcher            Alt+Tab: the window manager's switcher takes the keyboard for a moment
#   size <w> <h>              ask the window manager to give the game's window this size
#   resize <title> <w> <h>    give the window with that title this size (the Windows editor's browsers under wine)
#   xfocus [title]            give the game's window (or the window with that title) the X server's keyboard focus:
#                             a GTK window, the Linux editor, takes no keys on the private X server otherwise
#                             (there is no window manager)
#   windows <name>            write the top-level windows' titles and places to <out-dir>/<name>.txt
#   raise <title> [x y]       bring the window with that title to the front, to x y, and give it the keyboard (the
#                             private X server has no window manager to do it)
#   exec <console command>    type a command into the game's console (Tab opens the typing bar)
# The game runs windowed with -nosound -unattended -nomoviestartup (UT3_SOUND=1: with sound, for audio-capture.sh;
# UT3_MOVIES=1: with movies, the startup sequence and the loading movies). Its log is copied to <out-dir>/Launch.log.
# A tree with a Linux build (Binaries/UT3) is run as it is, the others under wine.
# UT3_WINEPREFIX and UT3_DISPLAY choose another wine prefix and display for a second walk at the same time.
# UT3_WINE_DESKTOP=<W>x<H> runs a Windows build inside a wine desktop. Without it, a window that is shown and hidden
# again stays on the screen: wine 10 waits for a window manager to confirm the showing before it hides the window,
# and the private X server has none (the editor's "Please Wait..." after a map load).
# UT3_DISPLAY=:0 runs on the real display and GPU, under the desktop's window manager. 'shot' reads the private
# server's screen; on the real display it asks the desktop for a picture of the screen (KDE's spectacle) and keeps
# the part the game's window covers.
# UT3_INPUT=uinput sends the keys and the mouse through a virtual keyboard and mouse (tools/dev/uinject): real
# input, which a Wayland desktop needs (xdotool reaches no window there). Since real input goes to whatever window
# has the keyboard, every step first checks that this is the game's window and the walk stops when it is not.
# 'type', 'typefile', 'typeparts' and 'exec' need xdotool.
set -u
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
TREE=$W/run/$1; OUT=$(mkdir -p "$2" && cd "$2" && pwd); STEPS=$(realpath "$3"); STEPDIR=$(dirname "$STEPS"); shift 3
export HOME=$W/.wine-home WINEPREFIX=${UT3_WINEPREFIX:-$W/.wine-prefix} WINEDEBUG=${WINEDEBUG:--all} DISPLAY=${UT3_DISPLAY:-:97}
export WINEDLLOVERRIDES="${WINEDLLOVERRIDES:-mscoree,mshtml=;winedbg.exe=d;d3dx9_35,d3dx10_35=n,b}"
DESKTOP_WAYLAND=${WAYLAND_DISPLAY:-wayland-0}
unset WAYLAND_DISPLAY
# UT3_DISPLAY may be the real display (":0": the machine's GPU); the private X server is started for any other
[ "$DISPLAY" = ":0" ] || "$W/bin/xvfb-up.sh" "$DISPLAY"
rm -f "$OUT"/*.png "$TREE/UTGame/Logs/Launch.log"
shot() {
  if [ "$DISPLAY" = ":97" ]; then python3 -W ignore "$W/tools/xwd2png.py" "$W/.cache/xvfb/Xvfb_screen0" "$OUT/$1.png" > /dev/null
  else
    winpos
    WAYLAND_DISPLAY=$DESKTOP_WAYLAND timeout 20 spectacle -b -n -f -o "$OUT/.screen.png" > /dev/null 2>&1
    python3 -c "import sys; from PIL import Image; x, y, w, h = map(int, sys.argv[3:7]); im = Image.open(sys.argv[1]); (im.crop((x, y, x + w, y + h)) if w and h else im).save(sys.argv[2])" "$OUT/.screen.png" "$OUT/$1.png" $WX $WY $WW $WH
    rm -f "$OUT/.screen.png"
  fi
}
# The game's window, and its place and size on the screen (at 0 0 without a window manager).
# (UT3_WINDOW_NAME: another title, as a regular expression: the editor's frame is 'Unreal')
gamewindow() { xdotool search --onlyvisible --name "${UT3_WINDOW_NAME:-^UnrealEngine3\$}" 2>/dev/null | tail -1; }
winpos() { WX=0; WY=0; WW=0; WH=0; local id; id=$(gamewindow); [ -n "$id" ] && eval "$(xdotool getwindowgeometry --shell "$id" | sed -n 's/^X=/WX=/p; s/^Y=/WY=/p; s/^WIDTH=/WW=/p; s/^HEIGHT=/WH=/p')"; }
INPUT=${UT3_INPUT:-xdotool}
if [ "$INPUT" = uinput ]; then
  mkdir -p "$W/.cache/uinject"
  [ "$W/.cache/uinject/uinject" -nt "$REPO/tools/dev/uinject/uinject.c" ] || cc -O1 -o "$W/.cache/uinject/uinject" "$REPO/tools/dev/uinject/uinject.c" || exit 2
  coproc UINJECT { "$W/.cache/uinject/uinject"; }
  read -r _ <&"${UINJECT[0]}"            # "ready"
  SCREEN=$(xdotool getdisplaygeometry)
fi
btnname() { case $1 in 3) echo right ;; 2) echo middle ;; *) echo left ;; esac; }
# One input step. With real input: only while the game's window has the keyboard.
ABORT=0
inject() {
  if [ "$INPUT" = uinput ]; then
    local id; id=$(gamewindow)
    if [ -z "$id" ] || [ "$(xdotool getactivewindow 2>/dev/null)" != "$id" ]; then
      echo "the game's window does not have the keyboard: stopping before '$*'" | tee -a "$OUT/run.log"; ABORT=1; return 1
    fi
    if [ "$1" = double ]; then
      echo "click left" >&"${UINJECT[1]}"; read -r _ <&"${UINJECT[0]}"; echo "click left" >&"${UINJECT[1]}"; read -r _ <&"${UINJECT[0]}"; return
    fi
    echo "$*" >&"${UINJECT[1]}"; read -r _ <&"${UINJECT[0]}"
  else
    case $1 in
      key) xdotool key --delay 80 "$2" ;;
      down) xdotool keydown "$2" ;;
      up) xdotool keyup "$2" ;;
      move) xdotool mousemove_relative -- "$2" "$3" ;;
      abs) xdotool mousemove "$2" "$3" ;;
      click) xdotool mousedown 1; sleep 0.2; xdotool mouseup 1 ;;
      double) xdotool click --repeat 2 --delay 100 1 ;;
      btndown) xdotool mousedown "$2" ;;
      btnup) xdotool mouseup "$2" ;;
    esac
  fi
}
cd "$TREE/Binaries" || exit 2
rm -rf "$TREE/UTGame/ScreenShots"
# a map or URL to start in comes first on the game's command line (or "editor <map>": every word before the first switch)
URL=(); while [ $# -gt 0 ]; do case $1 in -*) break ;; *) URL+=("$1"); shift ;; esac; done
NOSOUND=(-nosound); [ "${UT3_SOUND:-0}" = 1 ] && NOSOUND=()
# (any switch containing "nomovie" leaves the engine without a movie player)
NOMOVIES=(-nomoviestartup); [ "${UT3_MOVIES:-0}" = 1 ] && NOMOVIES=()
# UT3_GDB=1 (a Linux build): the game runs under gdb; an interrupt (kill -INT <the game's pid>) prints every
# thread's stack into run.log and ends the game: for a hang
WRAP=(); [ "${UT3_GDB:-0}" = 1 ] && WRAP=(gdb -batch -ex "handle SIGPIPE nostop noprint" -ex run -ex "thread apply all bt 40" --args)
if [ -x UT3 ] && [ ! -e UT3.exe ]; then
  HOME=$W/.native-home "${WRAP[@]}" ./UT3 "${URL[@]}" -windowed "${NOSOUND[@]}" -unattended -nopause -forcelogflush "${NOMOVIES[@]}" "$@" > "$OUT/run.log" 2>&1 &
else
  # UT3_WINE_DESKTOP=<W>x<H>: inside a wine desktop of that size, where wine itself frames, moves and stacks the
  # windows (the private X server has no window manager): for a program with several windows, the editor
  # (wine 10's explorer starts the program only by its Windows path)
  DESK=(); [ -n "${UT3_WINE_DESKTOP:-}" ] && DESK=(explorer "/desktop=ut3,$UT3_WINE_DESKTOP")
  wine "${DESK[@]}" "$(winepath -w "$PWD/UT3.exe")" "${URL[@]}" -windowed "${NOSOUND[@]}" -unattended -nopause -forcelogflush "${NOMOVIES[@]}" "$@" > "$OUT/run.log" 2>&1 &
fi
PID=$!
while IFS= read -r line || [ -n "$line" ]; do
  set -- $line; [ $# = 0 ] && continue
  kill -0 $PID 2>/dev/null || { echo "the game ended before: $line" | tee -a "$OUT/run.log"; break; }
  [ $ABORT = 1 ] && break
  case $1 in
    \#*) ;;
    wait) sleep "$2" ;;
    shot) shot "$2" ;;
    key) for _ in $(seq "${3:-1}"); do inject key "$2"; sleep 0.25; done ;;
    type) xdotool type --delay 80 "${line#type }" ;;
    typefile) xdotool type --delay 80 "$(head -1 "$2")" ;;
    typeparts)
      IFS=- read -r -a parts < "$2"; n=0
      for part in "${parts[@]}"; do
        [ $n -gt 0 ] && { xdotool key --delay 80 "$3"; sleep 0.3; }
        xdotool type --delay 80 "$part"; sleep 0.3; n=$((n + 1))
      done ;;
    click) winpos; inject abs $((WX + $2 - 1)) $((WY + $3)) ${SCREEN:-}; sleep 0.2; inject abs $((WX + $2)) $((WY + $3)) ${SCREEN:-}; sleep 0.6; inject click left ;;
    double) winpos; inject abs $((WX + $2 - 1)) $((WY + $3)) ${SCREEN:-}; sleep 0.2; inject abs $((WX + $2)) $((WY + $3)) ${SCREEN:-}; sleep 0.6; inject double ;;
    move) inject move "$2" "$3" ;;
    point) winpos; inject abs $((WX + $2)) $((WY + $3)) ${SCREEN:-} ;;
    mousedown) if [ "$INPUT" = uinput ]; then inject btndown "$(btnname "$2")"; else inject btndown "$2"; fi ;;
    mouseup) if [ "$INPUT" = uinput ]; then inject btnup "$(btnname "$2")"; else inject btnup "$2"; fi ;;
    keydown) inject down "$2" ;;
    keyup) inject up "$2" ;;
    # away: the desktop's window switcher takes the keyboard to another window; back: the game's window is asked for again
    focus) if [ "$2" = away ]; then xmessage -geometry +0+0 "ui-walk: the keyboard is here for a moment" & AWAY=$!; sleep 1.5
           elif [ "$2" = switcher ]; then inject key alt+Tab
           else [ -n "${AWAY:-}" ] && kill "$AWAY" 2>/dev/null; AWAY=; id=$(gamewindow); [ -n "$id" ] && xdotool windowactivate "$id" 2>/dev/null; sleep 1; fi ;;
    size) id=$(gamewindow); [ -n "$id" ] && xdotool windowsize "$id" "$2" "$3" ;;
    # (no window manager on the private X server: a toolkit window gets the keyboard only when it is given)
    xfocus) if [ -n "${2:-}" ]; then id=$(xdotool search --onlyvisible --name "$2" 2>/dev/null | tail -1); else id=$(gamewindow); fi
            [ -n "$id" ] && xdotool windowfocus "$id" 2>/dev/null ;;
    windows) xwininfo -root -tree 2>/dev/null | grep -E '^ +0x[0-9a-f]+ "' | grep -v 'has no name' > "$OUT/$2.txt" ;;
    raise) id=$(xdotool search --onlyvisible --name "$2" 2>/dev/null | tail -1); [ -n "$id" ] && { xdotool windowraise "$id"; xdotool windowmove "$id" "${3:-0}" "${4:-0}"; xdotool windowfocus "$id"; } 2>/dev/null ;;
    resize) id=$(xdotool search --onlyvisible --name "$2" 2>/dev/null | tail -1); [ -n "$id" ] && xdotool windowsize "$id" "$3" "$4" 2>/dev/null ;;
    exec) xdotool key --delay 80 Tab; sleep 0.4; xdotool type --delay 40 "${line#exec }"; sleep 0.2; xdotool key --delay 80 Return ;;
    *) echo "unknown step: $line" | tee -a "$OUT/run.log" ;;
  esac
done < "$STEPS"
kill $PID 2>/dev/null; sleep 1
[ "$INPUT" = uinput ] && { exec {UINJECT[1]}>&-; wait "$UINJECT_PID" 2>/dev/null; }
/usr/lib/x86_64-linux-gnu/wine/wineserver -k 2>/dev/null
for l in "$TREE/UTGame/Logs/Launch.log" "$TREE/User/UTGame/Logs/Launch.log"; do [ -e "$l" ] && cp "$l" "$OUT/Launch.log"; done
for d in "$TREE/UTGame/ScreenShots" "$TREE/User/UTGame/ScreenShots"; do
  [ -d "$d" ] && for f in "$d"/*.bmp; do [ -e "$f" ] && python3 -c "import sys; from PIL import Image; Image.open(sys.argv[1]).save(sys.argv[2])" "$f" "$OUT/$(basename "${f%.bmp}").png" && rm "$f"; done
done
ls "$OUT"/*.png 2>/dev/null | wc -l | sed 's/$/ screenshots/'
