#!/usr/bin/env bash
# pad-rumble-test.sh: does firing a weapon reach a pad's motors? A virtual Xbox 360 pad (tools/dev/upad.c, through
# /dev/uinput) pulls its right trigger ten times once a match on DM-Deck has started; the game runs without a
# display (SDL's dummy video driver, null renderer), where its only window always has the input.
#
#   tools/dev/pad-rumble-test.sh [run tree, default run/ut3-px]
#
# Prints the game's rumble lines (log category Input) and what the pad was asked, with the pad's times. An
# Enforcer shot is 50 % on the strong motor and 60 % on the weak one for 0.12 s, then both stop.
# Pads in the way: a pad already on the machine is port 0 and the virtual pad is then nobody's; name it in
# SDL_GAMECONTROLLER_IGNORE_DEVICES (0xVVVV/0xPPPP) before running.
set -u
W=/home/ion/WorkUT3
TREE=${1:-run/ut3-px}
O=$W/.cache/scratch
S=$(dirname "$(readlink -f "$0")")
cd "$W" || exit 1
mkdir -p "$O"
cc -O1 -o "$O/upad" "$S/upad.c" || exit 1
echo "unsuppress Input" > "$TREE/Binaries/pad-exec.txt"
rm -f "$O/pad.out" "$O/upad.out"
( ( while ! grep -a -q "START MATCH" "$O/pad.out" 2>/dev/null; do sleep 1; done; sleep 3
    echo "sleep 1000"; for i in $(seq 1 10); do echo "trigger right 255"; echo "sleep 1200"; echo "trigger right 0"; echo "sleep 800"; done
    echo "sleep 500" ) | "$O/upad" > "$O/upad.out" 2>&1 & echo $! > "$O/upad.pid" )
sleep 1
SDL_VIDEODRIVER=dummy SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS=1 bin/capped 6G 420 -- bin/native-run.sh "$TREE" 400 "$O/pad.out" UT3 \
  "DM-Deck?NumPlay=1?QuickStart=1" -seekfreeloading -nosound -nullrhi -log -stdout -nomoviestartup -EXEC=pad-exec.txt >/dev/null 2>&1 &
GAME=$!
# (the pad ends when its lines are through; the game is stopped then)
while kill -0 "$(cat "$O/upad.pid")" 2>/dev/null; do sleep 2; done
sleep 2; pkill -TERM -P $GAME 2>/dev/null; wait $GAME
echo "--- the game:"; grep -a "SDL2 pads" "$O/pad.out" | cut -c1-140 | head -12
echo "--- the pad was asked ($(grep -c "rumble strong [1-9]" "$O/upad.out") times with a level above zero):"; head -8 "$O/upad.out"
grep -q "rumble strong [1-9]" "$O/upad.out"
