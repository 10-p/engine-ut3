#!/bin/bash
# FaceFX test: starts DM-Deck with the mutator UT3NativesTest.FaceFXTest (Source/UT3NativesTest) under retail's
# UT3.exe (wine) and under our Linux build, both as a game with -BENCHMARK (every frame 1/30 s), and compares the
# face bones the two logs give frame by frame. The mutator plays a line of Reaper's from the campaign intro on his
# cinematic mesh: retail's FaceFX 1.71 against our FaceFX 1.74 from source. Retail's side draws (on the private X
# server; with -nullrhi its rendering thread dies under wine), ours runs on the null renderer. Not a dedicated
# server: a server reads -BENCHMARK only after it has run, so its frames follow the clock.
#
#   tools/dev/facefx-test.sh [our tree, default ut3-px] [compiled package, default run/ut3-min-linux's]
#
# The package is compiled as for tools/dev/natives-test.sh and copied into both trees' CookedPC. Logs in
# <work>/.cache/facefx-test/{retail,ours}.txt. A position may differ by FX_TOL thousandths of a unit and a rotation
# by FX_TOL ten-thousandths, the clock by FX_TOL ms (default 2: last-digit rounding). Exit status: the number of
# lines that differ by more, or 255 when a side played nothing.
set -u
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
OURS=${1:-ut3-px}
PKG=${2:-$W/run/ut3-min-linux/UTGame/Script/UT3NativesTest.u}
OUT=$W/.cache/facefx-test; mkdir -p "$OUT"
[ -f "$PKG" ] || { echo "no $PKG: compile it first"; exit 255; }
cp "$PKG" "$W/run/retail-exe/UTGame/CookedPC/UT3NativesTest.u"
cp "$PKG" "$W/run/$OURS/UTGame/CookedPC/UT3NativesTest.u"
URL="DM-Deck?Mutator=UT3NativesTest.FaceFXTest?NumPlay=1"
ARGS=(-BENCHMARK -nosound -unattended -nopause -forcelogflush -nomoviestartup)
rm -f "$W/run/retail-exe/UTGame/Logs/Launch.log"
SHOT_EVERY=30 "$W/bin/capped" 6G 400 -- "$W/bin/wine-client.sh" "$W/run/retail-exe" 360 "$OUT/retail-run" UT3.exe "$URL" \
  "${ARGS[@]}" -windowed -ResX=640 -ResY=480 -nohomedir > /dev/null 2>&1
tr -d '\r' < "$W/run/retail-exe/UTGame/Logs/Launch.log" > "$OUT/retail.log"
rm -f "$W/run/$OURS/UTGame/Logs/Launch.log"
"$W/bin/capped" 4G 260 -- "$W/bin/native-run.sh" "$W/run/$OURS" 240 "$OUT/ours.out" UT3 "$URL" "${ARGS[@]}" -nullrhi \
  > /dev/null 2>&1
tr -d '\r' < "$W/run/$OURS/UTGame/Logs/Launch.log" > "$OUT/ours.log"
for s in retail ours; do
  grep -a '^ScriptLog: FX \|FaceFX\|^Error: \|^Warning: .*FaceFX' "$OUT/$s.log" | grep -av 'Bound to \|Loading:' \
    | sed 's/^ScriptLog: //' > "$OUT/$s.txt"
done
python3 - "$OUT/retail.txt" "$OUT/ours.txt" "${FX_TOL:-2}" <<'EOF'
import sys
a, b = (open(p).read().split('\n') for p in sys.argv[1:3]); tol = int(sys.argv[3])
isframe = lambda l: l.startswith('FX ') and (l.split()[1].isdigit() or l.split()[1] == 'frame')
frames = lambda L: [l for l in L if isframe(l)]
fa, fb = frames(a), frames(b)
playing = lambda L: any(l.split()[3] == 'True' for l in L if l.startswith('FX frame'))
if not playing(fa) or not playing(fb):
    print(f'retail {len(fa)} frame lines, ours {len(fb)}: a side played nothing'); sys.exit(255)
bad = 0; worst = 0
for la, lb in zip(fa, fb):
    ta, tb = la.split(), lb.split()
    same = len(ta) == len(tb) and all(x == y or (x.lstrip('-').isdigit() and y.lstrip('-').isdigit()
                                       and abs(int(x) - int(y)) <= tol) for x, y in zip(ta, tb))
    if len(ta) == len(tb):
        worst = max([worst] + [abs(int(x) - int(y)) for x, y in zip(ta, tb) if x.lstrip('-').isdigit() and y.lstrip('-').isdigit()])
    if not same:
        bad += 1
        if bad <= 20: print('retail:', la, '\nours:  ', lb)
bad += abs(len(fa) - len(fb))
print(f'retail {len(fa)} lines, ours {len(fb)} lines, {bad} differ beyond {tol}, largest difference {worst}')
print('retail:', *[l for l in a if l and not isframe(l)], sep='\n  ')
print('ours:', *[l for l in b if l and not isframe(l)], sep='\n  ')
sys.exit(min(bad, 254))
EOF
