#!/bin/bash
# Natives test: runs UT3NativesTest.UT3NativesTestCommandlet (Source/UT3NativesTest) under retail's UT3.exe (wine)
# and under our Linux build, and compares what the two log. The commandlet calls UTProfileSettings' profile and
# achievement natives, many of them reconstructions, with fixed arguments and logs every answer ("NT ..." lines);
# the errors and warnings the natives log are compared too, and the award lock's lines. It then gives settings to
# the advanced video page's natives and reads them back (each tree's UTEngine.ini is put back afterwards), and last
# turns a cheat on and calls every achievement native again.
#
#   tools/dev/natives-test.sh [our tree, default ut3-px] [compiled package, default run/ut3-min-linux's]
#
# The package is compiled by our script compiler in a tree that compiles scripts (add EditPackages=UT3NativesTest
# to its [Editor.EditorEngine] and run "UT3 make"); it is copied into both trees' CookedPC. Logs in
# <work>/.cache/natives-test/{retail,ours}.txt. Exit status: the number of lines that differ.
set -u
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
OURS=${1:-ut3-px}
PKG=${2:-$W/run/ut3-min-linux/UTGame/Script/UT3NativesTest.u}
OUT=$W/.cache/natives-test; mkdir -p "$OUT"
[ -f "$PKG" ] || { echo "no $PKG: compile it first"; exit 255; }
cp "$PKG" "$W/run/retail-exe/UTGame/CookedPC/UT3NativesTest.u"
cp "$PKG" "$W/run/$OURS/UTGame/CookedPC/UT3NativesTest.u"
CMD=UT3NativesTest.UT3NativesTestCommandlet
for t in retail-exe "$OURS"; do cp "$W/run/$t/UTGame/Config/UTEngine.ini" "$OUT/$t-UTEngine.ini"; done
rm -f "$W/run/retail-exe/UTGame/Logs/Launch.log"
"$W/bin/capped" 4G 200 -- "$W/bin/wine-run.sh" "$W/run/retail-exe" 180 "$OUT/retail.out" UT3.com run "$CMD" \
  -unattended -nopause -forcelogflush -nohomedir > /dev/null 2>&1
tr -d '\r' < "$W/run/retail-exe/UTGame/Logs/Launch.log" | grep -a '^ScriptLog: NT \|^Error: \|^Warning: \|^Log: A cheat \|^Log: Award progress \|^Log: A mod has ' > "$OUT/retail.txt"
"$W/bin/capped" 4G 200 -- "$W/bin/native-run.sh" "$W/run/$OURS" 180 "$OUT/ours.out" UT3 run "$CMD" \
  -unattended -nopause -forcelogflush > /dev/null 2>&1
tr -d '\r' < "$W/run/$OURS/UTGame/Logs/Launch.log" | grep -a '^ScriptLog: NT \|^Error: \|^Warning: \|^Log: A cheat \|^Log: Award progress \|^Log: A mod has ' > "$OUT/ours.txt"
for t in retail-exe "$OURS"; do cp "$OUT/$t-UTEngine.ini" "$W/run/$t/UTGame/Config/UTEngine.ini"; done
n=$(diff "$OUT/retail.txt" "$OUT/ours.txt" | grep -c '^[<>]')
printf 'retail %d lines, ours %d lines, %d differ\n' "$(wc -l < "$OUT/retail.txt")" "$(wc -l < "$OUT/ours.txt")" "$n"
diff "$OUT/retail.txt" "$OUT/ours.txt" | head -40
exit "$n"
