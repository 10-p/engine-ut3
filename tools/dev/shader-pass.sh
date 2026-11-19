#!/bin/bash
# The shipped shader cache: every map and mod of the corpus played as a game (tools/dev/mod-play.sh with
# MODPLAY_AS=game) on the Windows build under wine, whose D3DX compiles each material no cache has shaders for; the
# tree's local shader cache after the pass is the shipped one (D3DX's code is the one both renderers take, and it
# is shorter than vkd3d's). A second, shorter pass loads every run again and should compile nothing: what it does
# compile is listed. The engine loads the shipped cache when a package of a player's is there (ShaderManager.cpp,
# LoadShippedShaderCache), and what players compile anyway is in their log's "Shaders: materials compiled at
# load" lines, which a page's host reports home.
#
#   tools/dev/shader-pass.sh [run-tree-name] [seconds]     default ut3-mods-win (tools/dev/mkrun.sh --retail with a
#                                                          Windows build, tools/dev/mods-install-all.sh), 90
#
# Writes <work>/web-shaders/ShippedShaderCache-PC-D3D-SM3.upk and compiled.txt (the materials, one per line),
# which tools/web/page-assemble.sh stages. Takes a couple of hours for the whole corpus.
set -eu
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
TREE=${1:-ut3-mods-win}; SECS=${2:-90}
C=$W/run/$TREE/UTGame/CookedPC; OUT=$W/.cache/modplay/$TREE; DEST=$W/web-shaders
CACHE=LocalShaderCache-PC-D3D-SM3.upk
compiled() { grep -a -h 'Shaders: materials compiled at load:' "$OUT"/*.log 2>/dev/null | sed 's/^.*at load: //' | sed 's/; /\n/g' | sort -u; }

rm -f "$C/$CACHE" "$C/ShippedShaderCache-PC-D3D-SM3.upk"
rm -rf "$OUT"
MODPLAY_AS=game "$REPO/tools/dev/mod-play.sh" "$TREE" "$SECS" > /dev/null
[ -f "$C/$CACHE" ] || { echo "shader-pass: no local shader cache was written in $C"; exit 1; }
mkdir -p "$DEST"
compiled > "$DEST/compiled.txt"
echo "shader-pass: the first pass compiled $(wc -l < "$DEST/compiled.txt") materials"

mkdir -p "$OUT.first"; mv "$OUT"/* "$OUT.first/"
MODPLAY_AS=game "$REPO/tools/dev/mod-play.sh" "$TREE" $((SECS / 2)) > /dev/null
LEFT=$(compiled | wc -l)
echo "shader-pass: the second pass compiled $LEFT more"; compiled | sed 's/^/  /'
cp "$C/$CACHE" "$DEST/ShippedShaderCache-PC-D3D-SM3.upk"
compiled >> "$DEST/compiled.txt"; sort -u -o "$DEST/compiled.txt" "$DEST/compiled.txt"
echo "shader-pass: $DEST/ShippedShaderCache-PC-D3D-SM3.upk, $(stat -c %s "$DEST/ShippedShaderCache-PC-D3D-SM3.upk") bytes, $(wc -l < "$DEST/compiled.txt") materials"
