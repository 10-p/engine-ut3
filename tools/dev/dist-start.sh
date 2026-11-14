#!/bin/sh
# Starts the Linux build of this folder: ./UT3-linux.sh [map or URL] [switches]
#   ./UT3-linux.sh                                         the menus
#   ./UT3-linux.sh "VCTF-Sandstorm?NumPlay=1?QuickStart=1"  alone on a vehicle map
#   ./UT3-linux.sh "WAR-Torlan?NumPlay=1?QuickStart=1"      a Warfare map with vehicles
cd "$(dirname "$0")/Binaries" && exec ./UT3 "$@"
