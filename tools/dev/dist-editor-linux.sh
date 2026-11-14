#!/bin/sh
# Starts UnrealEd, the Linux build, on this folder's content: ./UnrealEd.sh [map] [switches]
#   ./UnrealEd.sh                    an empty map
#   ./UnrealEd.sh DM-Deck.ut3        a map of the game (retail's maps are cooked: they open, they cannot be saved)
# Maps are saved under EditorUser/UTGame/Unpublished/CookedPC/CustomMaps (the Save dialog shows
# UTGame/CookedPC/CustomMaps: the editor's folder stands for it); play one with ./play-map.sh <name>.
# Needs the system's 32-bit GTK 3 and SDL 2 libraries. The windows are X11 windows (on a Wayland desktop they go
# through its X server). The editor's settings, logs and maps are in EditorUser/.
#
# GTK decodes its icons in helper processes, in a sandbox (bwrap) that the 32-bit library sets up for helpers
# that are 64-bit programs on this kind of system; that pairing is untested here. The editor is started so that
# GTK finds no sandbox tool and runs the helpers plainly, which is what was tested (they read the system's icon
# theme). UT3_ED_SANDBOXED_ICONS=1 leaves GTK to itself.
HERE=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$HERE/EditorUser" "$HERE/UTGame/CookedPC/CustomMaps"
[ "${UT3_ED_SANDBOXED_ICONS:-0}" = 1 ] || PATH="$HERE/Binaries/gtk-helpers:$PATH"
# (X11 for SDL and GTK: the editor's views are X11 child windows; the program says so itself too)
export PATH LC_NUMERIC=C SDL_VIDEODRIVER=x11 GDK_BACKEND=x11
cd "$HERE/Binaries" && exec ./UT3Ed editor "$@" -seekfreeloading '-USERDIR=../EditorUser' \
  '-ini:Editor:[Directories]:UNR=..\UTGame\CookedPC\CustomMaps\'
