#!/bin/bash
# Builds compile (into the work folder's .cache/glslcheck) and compiles every <name>.vert/<name>.frag pair of a
# folder with the display's OpenGL ES 3.0 driver.
#   tools/dev/glslcheck/compile.sh <display> <folder>
#   tools/dev/glslcheck/compile.sh :97 ../.cache/mobileglsl
set -eu
HERE=$(cd "$(dirname "$0")" && pwd); REPO=$(cd "$HERE/../../.." && pwd); W=$(dirname "$REPO")
OUT=$W/.cache/glslcheck; mkdir -p "$OUT"
clang++ -m32 -O1 -std=c++11 -I/usr/include/SDL2 "$HERE/compile.cpp" -o "$OUT/compile" -lSDL2
NAMES=(); for f in "$2"/*.vert; do NAMES+=("${f%.vert}"); done
DISPLAY=$1 "$W/bin/capped" 2G 300 -- "$OUT/compile" "${NAMES[@]}"
