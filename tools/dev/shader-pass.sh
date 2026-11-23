#!/bin/bash
# The shipped shader cache: every map and mod of the corpus played as a game (tools/dev/mod-play.sh with
# MODPLAY_AS=game) on the Windows build under wine, whose D3DX compiles each material no cache has shaders for; the
# tree's local shader cache after the pass is the shipped one (D3DX's code is the one both renderers take, and it
# is shorter than vkd3d's). A second, shorter pass loads every run again and should compile nothing: what it does
# compile is listed. The engine loads the shipped cache when a package of a player's is there (ShaderManager.cpp,
# LoadShippedShaderCache), and what players compile anyway is in their log's "Shaders: materials compiled at
# load" lines, which a page's host reports home.
#
#   tools/dev/shader-pass.sh [run-tree-name] [seconds] [cache] [runs]   default ut3-mods-win (tools/dev/mkrun.sh
#                                         --retail with a Windows build, tools/dev/mods-install-all.sh), 90, none, all
#
# With a shipped cache as the third argument the pass starts from it (the tree's local cache is a copy) and adds the
# materials of the mods in the tree that it lacks, so a mod added later costs only its own runs: the tree then holds
# those mods. The compiled.txt beside that cache is carried over. The fourth argument is mod-play.sh's run pattern
# ('*-*': the maps and the mods' characters, without the three game-mode and mutator runs on stock maps). A character
# family's skinned materials take minutes each to compile under wine: the characters get a pass of their own with
# more seconds ('Mod-Characters', 1200).
#
# Writes <work>/web-shaders/ShippedShaderCache-PC-D3D-SM3.upk and compiled.txt (the materials, one per line),
# which tools/web/page-assemble.sh stages. Takes a couple of hours for the whole corpus.
set -eu
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
TREE=${1:-ut3-mods-win}; SECS=${2:-90}; FROM=${3:-}; RUNS=${4:-*}
C=$W/run/$TREE/UTGame/CookedPC; OUT=$W/.cache/modplay/$TREE; DEST=$W/web-shaders
CACHE=LocalShaderCache-PC-D3D-SM3.upk
compiled() { grep -a -h 'Shaders: materials compiled at load:' "$OUT"/*.log 2>/dev/null | sed 's/^.*at load: //' | sed 's/; /\n/g' | sort -u; }

rm -f "$C/$CACHE" "$C/ShippedShaderCache-PC-D3D-SM3.upk"
[ -z "$FROM" ] || cp "$FROM" "$C/$CACHE"
rm -rf "$OUT"
MODPLAY_AS=game "$REPO/tools/dev/mod-play.sh" "$TREE" "$SECS" "$RUNS" > /dev/null
[ -f "$C/$CACHE" ] || { echo "shader-pass: no local shader cache was written in $C"; exit 1; }
mkdir -p "$DEST"
compiled > "$DEST/compiled.txt.new"
[ -z "$FROM" ] || [ ! -f "$(dirname "$FROM")/compiled.txt" ] || cat "$(dirname "$FROM")/compiled.txt" >> "$DEST/compiled.txt.new"
echo "shader-pass: the first pass compiled $(compiled | wc -l) materials"
sort -u "$DEST/compiled.txt.new" > "$DEST/compiled.txt"; rm "$DEST/compiled.txt.new"

mkdir -p "$OUT.first"; mv "$OUT"/* "$OUT.first/"
MODPLAY_AS=game "$REPO/tools/dev/mod-play.sh" "$TREE" $((SECS / 2)) "$RUNS" > /dev/null
LEFT=$(compiled | wc -l)
echo "shader-pass: the second pass compiled $LEFT more"; compiled | sed 's/^/  /'
cp "$C/$CACHE" "$DEST/ShippedShaderCache-PC-D3D-SM3.upk"
compiled >> "$DEST/compiled.txt"; sort -u -o "$DEST/compiled.txt" "$DEST/compiled.txt"
echo "shader-pass: $DEST/ShippedShaderCache-PC-D3D-SM3.upk, $(stat -c %s "$DEST/ShippedShaderCache-PC-D3D-SM3.upk") bytes, $(wc -l < "$DEST/compiled.txt") materials"
