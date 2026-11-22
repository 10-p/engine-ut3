#!/bin/bash
# Takes the two texture encoders the OpenGL renderer transcodes S3TC (DXT) textures with, where the graphics card
# reads none, into Thirdparty: etcpak (ETC2; Bartosz Taudul, BSD-3-Clause) and ARM's astc-encoder (ASTC;
# Apache-2.0), the codec sources only, at the commits the gl4es fork of the sibling engines pins
# (cmake/texencoders.cmake there):
#   etcpak        3d716e1550023dc5ff8b602636af8b76584e0b66
#   astc-encoder  baff485b0ff36d2f95d28961605106502c653966 (5.7.0)
#
#   tools/dev/vendor-texencoders.sh <etcpak tree> <astc-encoder tree>
#
# The trees are checkouts of https://github.com/wolfpld/etcpak and https://github.com/ARM-software/astc-encoder
# at those commits (a sibling engine's web build has both under build-wasm-perf/_deps). Refuses to overwrite.
#
# Ours since, to carry over to a newer astc-encoder unless it has its own: astcenc_entry.cpp, a context made with a
# parent keeps the parent's error limit, which is turned into a per-texel error already (turned twice it was 0, and
# a child encoded differently from its parent; Thirdparty/texencoders makes a child per thread).
set -eu
REPO=$(cd "$(dirname "$0")/../.." && pwd)
ETCPAK=$1; ASTCENC=$2
E=$REPO/Thirdparty/etcpak; A=$REPO/Thirdparty/astcenc
[ ! -e "$E" ] && [ ! -e "$A" ] || { echo "Thirdparty/etcpak or Thirdparty/astcenc exists already"; exit 1; }
[ "$(git -C "$ETCPAK" rev-parse HEAD)" = 3d716e1550023dc5ff8b602636af8b76584e0b66 ] || { echo "$ETCPAK is not at the pinned commit"; exit 1; }
[ "$(git -C "$ASTCENC" rev-parse HEAD)" = baff485b0ff36d2f95d28961605106502c653966 ] || { echo "$ASTCENC is not at the pinned commit"; exit 1; }
mkdir -p "$E" "$A/Source"
for f in LICENSE.txt AUTHORS.txt ProcessRGB.cpp ProcessRGB.hpp Tables.cpp Tables.hpp Dither.cpp Dither.hpp ForceInline.hpp Math.hpp ProcessCommon.hpp Vector.hpp; do
  cp "$ETCPAK/$f" "$E/"
done
cp "$ASTCENC/LICENSE.txt" "$A/"
for f in "$ASTCENC"/Source/astcenc.h "$ASTCENC"/Source/astcenc_*.cpp "$ASTCENC"/Source/astcenc_*.h; do
  cp "$f" "$A/Source/"
done
echo "etcpak: $(ls "$E" | wc -l) files; astcenc: $(ls "$A/Source" | wc -l) files"
