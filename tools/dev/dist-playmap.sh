#!/bin/sh
# Plays a map saved by the editor (./UnrealEd.sh) with the Linux build: ./play-map.sh <map name> [switches]
#   ./play-map.sh DM-MyMap
#   ./play-map.sh "DM-MyMap?NumPlay=4"
HERE=$(cd "$(dirname "$0")" && pwd)
[ $# -ge 1 ] || { echo "usage: $0 <map name> [switches]"; exit 2; }
MAP=$1; shift
cd "$HERE/Binaries" && exec ./UT3 "$MAP" -USERDIR=../EditorUser -useunpublished "$@"
