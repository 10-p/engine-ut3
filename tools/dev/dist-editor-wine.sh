#!/bin/sh
# Starts UnrealEd (the Windows build, under wine) on this folder's content: ./UnrealEd-wine.sh [map] [switches]
#   ./UnrealEd-wine.sh               an empty map
#   ./UnrealEd-wine.sh DM-Deck.ut3        a map of the game (retail's maps are cooked: they open, they cannot be saved)
# Maps are saved under EditorUser/UTGame/Unpublished/CookedPC/CustomMaps; play one with ./play-map.sh <name>.
# Needs wine with 32-bit support. The wine prefix is .wine in this folder (WINEPREFIX names another); the editor's
# settings, logs and maps are in EditorUser/.
HERE=$(cd "$(dirname "$0")" && pwd)
export WINEPREFIX="${WINEPREFIX:-$HERE/.wine}" WINEDEBUG="${WINEDEBUG:--all}"
export WINEDLLOVERRIDES="${WINEDLLOVERRIDES:-mscoree,mshtml=;winemenubuilder.exe=d;d3dx9_35=n,b}"
mkdir -p "$HERE/EditorUser" "$HERE/UTGame/CookedPC/CustomMaps"
cd "$HERE/Binaries" && exec wine UT3Ed.exe editor "$@" -seekfreeloading '-USERDIR=..\EditorUser' \
  '-ini:Editor:[Directories]:UNR=..\UTGame\CookedPC\CustomMaps\'
