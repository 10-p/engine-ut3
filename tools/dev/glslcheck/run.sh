#!/bin/bash
# Builds glslcheck (into the work folder's .cache/glslcheck) and runs it over shader caches.
#
#   tools/dev/glslcheck/run.sh <display> core|es [-link] [-max n] -- <cache.upk> [<cache.upk> ...]
#   tools/dev/glslcheck/run.sh :97 core -- ../ut3-assets/UTGame/CookedPC/RefShaderCache-PC-D3D-SM3.upk
#
# <display> is the X display whose OpenGL driver compiles the GLSL (:97 is the private X server with Mesa's
# software renderer, :0 the machine's GPU).
set -eu
HERE=$(cd "$(dirname "$0")" && pwd); REPO=$(cd "$HERE/../../.." && pwd); W=$(dirname "$REPO")
OUT=$W/.cache/glslcheck; mkdir -p "$OUT/failed"
D=$1; shift
ARGS=(); while [ "$1" != -- ]; do ARGS+=("$1"); shift; done; shift
clang++ -m32 -O1 -std=c++11 -I"$REPO/Source/UT3GLDrv/Inc" -I/usr/include/SDL2 \
  "$HERE/glslcheck.cpp" "$REPO/Source/UT3GLDrv/Src/D3D9ToGLSL.cpp" -o "$OUT/glslcheck" -lSDL2
python3 "$HERE/dump-shaders.py" "$OUT/shaders.bin" "$@"
rm -f "$OUT"/failed/*.glsl
DISPLAY=$D "$W/bin/capped" 3G 3000 -- "$OUT/glslcheck" "$OUT/shaders.bin" "${ARGS[@]}" -save "$OUT/failed"
