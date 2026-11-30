#!/bin/bash
# The shipped shader cache: every map and mod of the corpus played as a game (tools/dev/mod-play.sh with
# MODPLAY_AS=game) on the Windows build under wine, whose D3DX compiles each material no cache has shaders for; the
# tree's local shader cache after the pass is the shipped one (D3DX's code is the one both renderers take, and it
# is shorter than vkd3d's). A second, shorter pass loads every run again and should compile nothing. The pass fails,
# naming the runs, when a second-pass run compiles, or when a first-pass run compiled after its last "compiled at
# load" line: that run ended before the tick that saves the cache and reports (a load longer than its seconds), so
# those materials are in neither, and the run wants more seconds. The engine loads the shipped cache when a package
# of a player's is there (ShaderManager.cpp, LoadShippedShaderCache), and what players compile anyway is in their
# log's "Shaders: materials compiled at load" lines, which a page's host reports home.
#
#   tools/dev/shader-pass.sh [run-tree-name] [seconds] [cache] [runs]   default ut3-mods-win (tools/dev/mkrun.sh
#                                         --retail with a Windows build, tools/dev/mods-install-all.sh), 90, none, all
#   tools/dev/shader-pass.sh --check <first-pass logs> <second-pass logs>   the same checks on a pass's saved logs
#
# With a shipped cache as the third argument the pass starts from it (the tree's local cache is a copy) and adds the
# materials of the mods in the tree that it lacks, so a mod added later costs only its own runs: the tree then holds
# those mods. The compiled.txt beside that cache is carried over. The fourth argument is mod-play.sh's run pattern
# ('*-*': the maps and the mods' characters, without the three game-mode and mutator runs on stock maps). A character
# family's skinned materials take minutes each to compile under wine: the characters get a pass of their own with
# more seconds ('Mod-Characters', 1200).
#
# Writes <work>/web-shaders/ShippedShaderCache-PC-D3D-SM3.upk and compiled.txt (the materials, one per line),
# which tools/web/page-assemble.sh stages; a failed pass writes them too, for a rerun of the named runs to start
# from. Takes a couple of hours for the whole corpus.
set -eu
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")

# runs (log names) of a folder whose last material compile comes after their last "compiled at load" line
unsaved() { for f in "$1"/*.log; do [ -e "$f" ] || continue; awk -v r="$(basename "$f" .log)" \
  '/^DevShaders: \tCompiling /{c=NR} /Shaders: materials compiled at load:/{s=NR} END{if (c > s) print r}' "$f"; done; }
# runs of a folder that compiled any material
recompiled() { for f in "$1"/*.log; do [ -e "$f" ] || continue; awk -v r="$(basename "$f" .log)" \
  '/^DevShaders: \tCompiling /{print r; exit}' "$f"; done; }
check() {
  local lost again; lost=$(unsaved "$1"); again=$(recompiled "$2")
  [ -z "$lost" ] || { echo "shader-pass: FAILED: first-pass runs whose compiles were neither saved nor reported" \
    "(the run ended first: rerun them with more seconds):"; echo "$lost" | sed 's/^/  /'; }
  [ -z "$again" ] || { echo "shader-pass: FAILED: second-pass runs that compiled materials the cache lacks:"; \
    echo "$again" | sed 's/^/  /'; }
  [ -z "$lost$again" ]
}
if [ "${1:-}" = --check ]; then check "$2" "$3" && echo "shader-pass: the checks pass"; exit; fi

TREE=${1:-ut3-mods-win}; SECS=${2:-90}; FROM=${3:-}; RUNS=${4:-*}
C=$W/run/$TREE/UTGame/CookedPC; OUT=$W/.cache/modplay/$TREE; DEST=$W/web-shaders
CACHE=LocalShaderCache-PC-D3D-SM3.upk
compiled() { grep -a -h 'Shaders: materials compiled at load:' "$OUT"/*.log 2>/dev/null | sed 's/^.*at load: //' | sed 's/; /\n/g' | sort -u; }

rm -f "$C/$CACHE" "$C/ShippedShaderCache-PC-D3D-SM3.upk"
[ -z "$FROM" ] || cp "$FROM" "$C/$CACHE"
rm -rf "$OUT" "$OUT.first"
MODPLAY_AS=game "$REPO/tools/dev/mod-play.sh" "$TREE" "$SECS" "$RUNS" > /dev/null
[ -f "$C/$CACHE" ] || { echo "shader-pass: no local shader cache was written in $C"; exit 1; }
mkdir -p "$DEST"
compiled > "$DEST/compiled.txt.new"
[ -z "$FROM" ] || [ ! -f "$(dirname "$FROM")/compiled.txt" ] || cat "$(dirname "$FROM")/compiled.txt" >> "$DEST/compiled.txt.new"
echo "shader-pass: the first pass compiled $(compiled | wc -l) materials"
sort -u "$DEST/compiled.txt.new" > "$DEST/compiled.txt"; rm "$DEST/compiled.txt.new"

mkdir -p "$OUT.first"; mv "$OUT"/* "$OUT.first/"
MODPLAY_AS=game "$REPO/tools/dev/mod-play.sh" "$TREE" $((SECS / 2)) "$RUNS" > /dev/null
cp "$C/$CACHE" "$DEST/ShippedShaderCache-PC-D3D-SM3.upk"
compiled >> "$DEST/compiled.txt"; sort -u -o "$DEST/compiled.txt" "$DEST/compiled.txt"
echo "shader-pass: $DEST/ShippedShaderCache-PC-D3D-SM3.upk, $(stat -c %s "$DEST/ShippedShaderCache-PC-D3D-SM3.upk") bytes, $(wc -l < "$DEST/compiled.txt") materials"
check "$OUT.first" "$OUT" || { compiled | sed 's/^/  reported by the second pass: /'; exit 1; }
echo "shader-pass: the second pass compiled nothing"
