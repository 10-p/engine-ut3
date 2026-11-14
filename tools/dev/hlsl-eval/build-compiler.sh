#!/bin/bash
# Builds vkd3d's command line compiler from the library vendored in Thirdparty/vkd3d, as a 32-bit program like
# the engine, for trying one shader text outside the game (a text the game dumped as Logs/FailedShader-*.hlsl):
#
#   tools/dev/hlsl-eval/build-compiler.sh                 -> <work>/.cache/vkd3d-eval/vkd3d-compiler
#   vkd3d-compiler -x hlsl -b d3dbc -p ps_3_0 -e Main --allow-half-globals -o out.bin FailedShader-0-....hlsl
#   vkd3d-compiler -x d3dbc -b d3d-asm out.bin            (the listing of a compiled shader)
#
# The program's main.c is not vendored: it comes from the vkd3d source tree (<work>/external/vkd3d, or $1).
set -eu
REPO=$(cd "$(dirname "$0")/../../.." && pwd); W=$(dirname "$REPO")
SRC=${1:-$W/external/vkd3d}; V=$REPO/Thirdparty/vkd3d; OUT=$W/.cache/vkd3d-eval; mkdir -p "$OUT"
${CC:-clang} -m32 -O1 -g -w -D_GNU_SOURCE -DHAVE_CONFIG_H -DLIBVKD3D_SHADER_SOURCE -DLIBVKD3D_COMMON_SOURCE \
  -I"$V/ut3" -I"$V/generated" -I"$V/include/private" -I"$V/include" -I"$V/libs/vkd3d-shader" \
  "$V"/libs/vkd3d-shader/*.c "$V"/libs/vkd3d-common/*.c "$V"/generated/hlsl.tab.c "$V"/generated/hlsl.yy.c \
  "$V"/generated/preproc.tab.c "$V"/generated/preproc.yy.c "$V/ut3/spirv_stub.c" "$SRC/programs/vkd3d-compiler/main.c" \
  -lm -o "$OUT/vkd3d-compiler"
echo "$OUT/vkd3d-compiler"
