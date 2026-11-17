#!/bin/bash
# The page's movies: retail's Bink movies (<install>/UTGame/Movies/*.bik) as VP9 pictures and Opus sound in WebM,
# made with the host's ffmpeg (libvpx-vp9, libopus), with the subtitle timings (*.txt) beside them. Every sound track
# stays a track of its own, in the same order (the player mixes them as retail's player did: LibavMovie.cpp).
# Pictures wider than 1280 are scaled down to 1280. A movie whose WebM is newer than its Bink file is not made again.
# page-assemble.sh stage links the results into the page's files (UTGame/Movies).
#
#   tools/web/transcode-movies.sh [out-dir]      default <work>/web-movies
set -eu
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
IN=$W/ut3-assets/UTGame/Movies
OUT=${1:-$W/web-movies}
mkdir -p "$OUT"
for f in "$IN"/*.bik; do
  n=$(basename "$f" .bik)
  o=$OUT/$n.webm
  [ "$o" -nt "$f" ] && continue
  # (VP9 at a constant quality; Opus at 32 kb/s a track: the cinematics carry ten mono tracks)
  "$W/bin/capped" 4G 3600 -- ffmpeg -v error -nostdin -y -i "$f" -map 0:v -map "0:a?" \
    -vf "scale='min(1280,iw)':-2" -c:v libvpx-vp9 -crf 32 -b:v 0 -deadline good -cpu-used 4 -row-mt 1 -tile-columns 2 \
    -threads "${UT3_JOBS:-7}" -c:a libopus -b:a 32k "$OUT/$n.part.webm"
  mv "$OUT/$n.part.webm" "$o"
  echo "$n: $(stat -c %s "$o") bytes"
done
for f in "$IN"/*.txt; do
  cp "$f" "$OUT/"
done
