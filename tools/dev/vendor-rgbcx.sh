#!/bin/bash
# Takes rgbcx (Richard Geldreich's BC1-5 block encoder, MIT or public domain) into Thirdparty/rgbcx: the DXT encoder
# of texture import and light-map building where nvDXT is not built (UT3_WITH_NVDXT), at the pinned commit of
# bc7enc_rdo:
#   bc7enc_rdo    b9438627eef73a1157e84201b6fa6eb2ffd6d9f0 (rgbcx 1.13)
#
#   tools/dev/vendor-rgbcx.sh <bc7enc_rdo tree>
#
# The tree is a checkout of https://github.com/richgel999/bc7enc_rdo at that commit. Refuses to overwrite.
set -eu
REPO=$(cd "$(dirname "$0")/../.." && pwd)
SRC=$1; R=$REPO/Thirdparty/rgbcx
[ ! -e "$R" ] || { echo "Thirdparty/rgbcx exists already"; exit 1; }
[ "$(git -C "$SRC" rev-parse HEAD)" = b9438627eef73a1157e84201b6fa6eb2ffd6d9f0 ] || { echo "$SRC is not at the pinned commit"; exit 1; }
mkdir -p "$R"
for f in LICENSE rgbcx.h rgbcx.cpp rgbcx_table4.h rgbcx_table4_small.h; do
  cp "$SRC/$f" "$R/"
done
echo "rgbcx: $(ls "$R" | wc -l) files"
