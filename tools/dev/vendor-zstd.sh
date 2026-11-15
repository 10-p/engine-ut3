#!/bin/bash
# Takes Zstandard's decoder into Thirdparty/zstd: the single file its sources generate (build/single_file_libs),
# the two public headers and the licence (BSD-3-Clause; Meta Platforms). The engine only reads Zstandard: the page's
# asset tree is written by tools/web/recompress-packages.py and split-mips.py with Python's zstandard module.
#
#   tools/dev/vendor-zstd.sh <zstd tree>
#
# The tree is a checkout of https://github.com/facebook/zstd at v1.5.7 (f8745da6ff1ad1e7bab384bd1f9d742439278e99).
# Refuses to overwrite.
set -eu
REPO=$(cd "$(dirname "$0")/../.." && pwd)
Z=$1; T=$REPO/Thirdparty/zstd
[ ! -e "$T" ] || { echo "Thirdparty/zstd exists already"; exit 1; }
[ "$(git -C "$Z" rev-parse HEAD)" = f8745da6ff1ad1e7bab384bd1f9d742439278e99 ] || { echo "$Z is not at v1.5.7"; exit 1; }
( cd "$Z/build/single_file_libs" && ./create_single_file_decoder.sh > /dev/null )
mkdir -p "$T"
cp "$Z/build/single_file_libs/zstddeclib.c" "$Z/lib/zstd.h" "$Z/lib/zstd_errors.h" "$Z/LICENSE" "$T/"
ls -la "$T"
