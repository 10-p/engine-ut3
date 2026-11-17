#!/bin/bash
# A test mutator of Source/UT3NativesTest in a game on retail's UT3.exe (wine) and on our Linux build, both with
# -BENCHMARK (every frame 1/30 s), and a comparison of the lines it logs, number by number. Retail's side draws (on
# the private X server; with -nullrhi its rendering thread dies under wine), ours runs on the null renderer; a
# dedicated server would not do, since it reads -BENCHMARK only after it has run.
#
#   tools/dev/world-ab.sh <mutator class> <line prefix> [map] [our tree, default ut3-px]
#   tools/dev/world-ab.sh SlowFieldTest SF
#
# The package is compiled by `UT3 make` in run/ut3-min-linux (EditPackages=UT3NativesTest) and copied into both
# trees' CookedPC. Logs in <work>/.cache/world-ab/<mutator>/{retail,ours}.txt. Numbers may differ by AB_TOL
# (default 2: last-digit rounding). AB_SECS is the time retail's side gets (default 450: it draws under wine).
# UT3_WINEPREFIX names another wine prefix when one is busy. Exit status: the number of lines that differ by more,
# or 255 when a side logged nothing.
set -u
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
MUT=$1; PRE=$2; MAP=${3:-DM-Deck}; OURS=${4:-ut3-px}
PKG=$W/run/ut3-min-linux/UTGame/Script/UT3NativesTest.u
OUT=$W/.cache/world-ab/$MUT; mkdir -p "$OUT"
[ -f "$PKG" ] || { echo "no $PKG: compile it first"; exit 255; }
cp "$PKG" "$W/run/retail-exe/UTGame/CookedPC/UT3NativesTest.u"
cp "$PKG" "$W/run/$OURS/UTGame/CookedPC/UT3NativesTest.u"
URL="$MAP?Mutator=UT3NativesTest.$MUT?NumPlay=1"
ARGS=(-BENCHMARK -nosound -unattended -nopause -forcelogflush -nomoviestartup)
rm -f "$W/run/retail-exe/UTGame/Logs/Launch.log"
SECS=${AB_SECS:-450}
SHOT_EVERY=30 "$W/bin/capped" 6G $((SECS + 30)) -- "$W/bin/wine-client.sh" "$W/run/retail-exe" "$SECS" "$OUT/retail-run" UT3.exe "$URL" \
  "${ARGS[@]}" -windowed -ResX=640 -ResY=480 -nohomedir > /dev/null 2>&1
tr -d '\r' < "$W/run/retail-exe/UTGame/Logs/Launch.log" > "$OUT/retail.log"
rm -f "$W/run/$OURS/UTGame/Logs/Launch.log"
"$W/bin/capped" 4G 300 -- "$W/bin/native-run.sh" "$W/run/$OURS" 280 "$OUT/ours.out" UT3 "$URL" "${ARGS[@]}" -nullrhi \
  > /dev/null 2>&1
tr -d '\r' < "$W/run/$OURS/UTGame/Logs/Launch.log" > "$OUT/ours.log"
for s in retail ours; do
  grep -a "^ScriptLog: $PRE \|^Critical\|^Error: " "$OUT/$s.log" | sed 's/^ScriptLog: //' > "$OUT/$s.txt"
done
python3 - "$OUT/retail.txt" "$OUT/ours.txt" "$PRE" "${AB_TOL:-2}" <<'EOF'
import sys
pa, pb, pre, tol = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4])
lines = lambda p: [l.split() for l in open(p) if l.startswith(pre + ' ')]
a, b = lines(pa), lines(pb)
if not a or not b:
    print(f'retail {len(a)} lines, ours {len(b)}: a side logged nothing'); sys.exit(255)
isnum = lambda x: x.lstrip('-').isdigit()
bad = worst = 0
for ta, tb in zip(a, b):
    diffs = [abs(int(x) - int(y)) for x, y in zip(ta, tb) if isnum(x) and isnum(y)]
    worst = max([worst] + diffs)
    if len(ta) != len(tb) or any(x != y and not (isnum(x) and isnum(y)) for x, y in zip(ta, tb)) or any(d > tol for d in diffs):
        bad += 1
        if bad <= 15: print('retail:', ' '.join(ta), '\nours:  ', ' '.join(tb))
bad += abs(len(a) - len(b))
print(f'retail {len(a)} lines, ours {len(b)} lines, {bad} differ beyond {tol}, largest difference {worst}')
sys.exit(min(bad, 254))
EOF
