#!/bin/bash
# Assembles a game folder to hand over: our Windows and Linux binaries with the retail game's content, complete
# and self-contained. On Windows it is started from Binaries\UT3.exe, on Linux from Binaries/UT3; both use the
# same content and the same inis.
#
#   tools/dev/mkdist.sh [name] [windows-build-dir] [linux-build-dir]     -> <work>/dist/<name>
#   tools/dev/mkdist.sh                           -> <work>/dist/UT3-engine-ut3 from build-windows-ref and build-native
#   tools/dev/mkdist.sh all                       -> that, and UT3-engine-ut3-windows and UT3-engine-ut3-linux
#
# UT3_DIST=windows or linux: only that system's binaries and scripts (default both). UT3_DIST_SHARE=<another
# hand-over folder>: the content every folder has the same (UTGame/CookedPC, UTGame/Movies) is hard-linked from
# there instead of copied ("all" makes the two single-system folders that way, 0.7 GB more instead of 19 GB).
# Binaries: UT3.exe (the game and the editor; SDL 2 and OpenGL by default, Direct3D 9, the Windows client and PhysX
# for comparison) with its .pdb, Epic's console launcher UT3.com, SDL2.dll, d3dx9_35.dll, the PhysX 2.7.2 DLLs the build was made
# against, and the install's OpenAL; UT3, the Linux binary (left out when the Linux build folder has none).
# Engine: this repository's Config, Shaders and Localization. UTGame: the install's inis, cooked content,
# localization, movies and splash, our OnlineSubsystemPC.u (Content/UTGame/CookedPC, the one every game folder
# carries), and the OpenGL renderer's list of shader pairs (UT3_PAIRS, default the
# one the rendering census grew in run/ut3-retail-linux2).
# Everything is a copy or a hard link (9 GB): the folder is independent of the install and of the other folders and
# can be moved, changed or deleted (the game writes nothing into the linked content: what it writes there, a local
# shader cache, it saves as a new file). The retail exe, the Steam libraries and the editor's files are left out.
set -eu
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
if [ "${1:-}" = all ]; then
  rm -rf "$W/dist/UT3-engine-ut3" "$W/dist/UT3-engine-ut3-windows" "$W/dist/UT3-engine-ut3-linux"
  UT3_DIST=both "$0" UT3-engine-ut3
  UT3_DIST=windows UT3_DIST_SHARE=$W/dist/UT3-engine-ut3 "$0" UT3-engine-ut3-windows
  UT3_DIST=linux UT3_DIST_SHARE=$W/dist/UT3-engine-ut3 "$0" UT3-engine-ut3-linux
  du -sh "$W/dist" | sed "s|$W/||"
  exit 0
fi
NAME=${1:-UT3-engine-ut3}; BUILD=$REPO/${2:-build-windows-ref}; LINUX=$REPO/${3:-build-native}; OUT=$W/dist/$NAME
SYS=${UT3_DIST:-both}; WIN=0; LIN=0
case $SYS in both) WIN=1; LIN=1 ;; windows) WIN=1 ;; linux) LIN=1 ;; *) echo "UT3_DIST: both, windows or linux"; exit 2 ;; esac
SHARE=${UT3_DIST_SHARE:-}
[ -z "$SHARE" ] || [ -d "$SHARE/UTGame/CookedPC" ] || { echo "UT3_DIST_SHARE: no hand-over folder at $SHARE"; exit 2; }
PAIRS=${UT3_PAIRS:-$W/run/ut3-retail-linux2/UTGame/GLCache/ProgramPairs.bin}
ASSETS=${UT3_ASSETS:-$W/ut3-assets}
RETAILBIN=${UT3_RETAIL_BIN:-$W/ut3-retail-binaries}
DROP=${UT3_EPIC_DROP:-$W/epic-sources/ue3-2008-01-main-3717-utgame/UnrealEngine3}
DROP2007=${UT3_EPIC_DROP_2007:-$W/epic-sources/ue3-2007-03-main-3127/UnrealEngine3}

rm -rf "$OUT"; mkdir -p "$OUT/Binaries" "$OUT/Engine" "$OUT/UTGame/Config" "$OUT/UTGame/Published/CookedPC"
if [ $WIN = 1 ]; then
  mkdir -p "$OUT/Binaries/PhysXLocal"
  cp "$BUILD/Binaries/UT3.exe" "$BUILD/Binaries/UT3.pdb" "$RETAILBIN/Binaries/UT3.com" "$OUT/Binaries/"
  7z e -y -o"$OUT/Binaries" "$RETAILBIN/directx9c/AUG2007_d3dx9_35_x86.cab" d3dx9_35.dll >/dev/null
  if grep -q '^UT3_WITH_PHYSX2:BOOL=ON' "$BUILD/CMakeCache.txt"; then
    for f in PhysXCore.dll NxCooking.dll NxCharacter.dll; do cp "$DROP2007/Binaries/$f" "$OUT/Binaries/"; done
    cp "$DROP/Binaries/PhysXLocal/PhysXLoader.dll" "$OUT/Binaries/PhysXLocal/"
  fi
  # (OpenAL Soft, which the build puts beside the exe; else the install's)
  if [ -e "$BUILD/Binaries/OpenAL32.dll" ]; then cp "$BUILD/Binaries/OpenAL32.dll" "$OUT/Binaries/"
  else for f in OpenAL32.dll wrap_oal.dll; do [ -e "$RETAILBIN/Binaries/$f" ] && cp "$RETAILBIN/Binaries/$f" "$OUT/Binaries/"; done; fi
  [ -e "$BUILD/Binaries/SDL2.dll" ] && cp "$BUILD/Binaries/SDL2.dll" "$OUT/Binaries/"
  chmod 644 "$OUT"/Binaries/*.dll "$OUT"/Binaries/PhysXLocal/*.dll 2>/dev/null || true
fi
[ $LIN = 1 ] && [ -x "$LINUX/Binaries/UT3" ] && cp "$LINUX/Binaries/UT3" "$OUT/Binaries/UT3"

for d in Config Shaders Localization; do cp -r "$REPO/Engine/$d" "$OUT/Engine/$d"; done
# (the inis the engine writes from the Default*.ini at its first start are left out)
for f in "$ASSETS"/UTGame/Config/*.ini; do case " UTEngine.ini UTGame.ini UTInput.ini UTUI.ini UTCompat.ini UTCustomChar.ini UTMapLists.ini UTVote.ini UTWeapon.ini UTWeb.ini UTEditor.ini UTEditorUserSettings.ini " in *" $(basename "$f") "*) ;; *) cp "$f" "$OUT/UTGame/Config/" ;; esac; done; chmod 644 "$OUT"/UTGame/Config/*.ini
if [ -n "$SHARE" ]; then
  cp -al "$SHARE/UTGame/CookedPC" "$OUT/UTGame/CookedPC"
  [ -d "$SHARE/UTGame/Movies" ] && cp -al "$SHARE/UTGame/Movies" "$OUT/UTGame/Movies"
else
  cp -r "$ASSETS/UTGame/CookedPC" "$OUT/UTGame/CookedPC"
  [ -d "$ASSETS/UTGame/Movies" ] && cp -r "$ASSETS/UTGame/Movies" "$OUT/UTGame/Movies"
fi
chmod -R u+w "$OUT/UTGame"
# (removed first: copied onto a hard link it would be written into the other folders' file)
rm -f "$OUT/UTGame/CookedPC/OnlineSubsystemPC.u"; cp "$REPO/Content/UTGame/CookedPC/OnlineSubsystemPC.u" "$OUT/UTGame/CookedPC/"
[ -e "$PAIRS" ] && { mkdir -p "$OUT/UTGame/GLCache"; cp "$PAIRS" "$OUT/UTGame/GLCache/ProgramPairs.bin"; cp "$PAIRS" "$OUT/UTGame/GLCache/ShippedPairs.bin"; }
cp -rL "$ASSETS/UTGame/Localization" "$OUT/UTGame/Localization"
[ -d "$ASSETS/UTGame/Splash" ] && cp -r "$ASSETS/UTGame/Splash" "$OUT/UTGame/Splash"
case $SYS in
  both) TITLE="Windows and Linux"; NOTE="" ;;
  windows) TITLE="Windows"; NOTE="This folder holds the Windows build only (UT3-engine-ut3 holds both); what is said below about Linux applies to the Linux folder, UT3-engine-ut3-linux." ;;
  linux) TITLE="Linux"; NOTE="This folder holds the Linux build only (UT3-engine-ut3 holds both); what is said below about Windows applies to the Windows folder, UT3-engine-ut3-windows." ;;
esac
{ T="Unreal Tournament 3 on engine-ut3 ($TITLE, 32-bit)"; echo "$T"; printf '%*s\n' ${#T} '' | tr ' ' '='
  [ -z "$NOTE" ] || echo "$NOTE" | fold -s -w 115 | sed 's/ $//'
  sed "s/@COMMIT@/$(git -C "$REPO" rev-parse --short HEAD)/; s/@DATE@/$(date -u +%Y-%m-%d)/" "$REPO/tools/dev/dist-readme.txt"
} | sed 's/$/\r/' > "$OUT/README.txt"
[ $LIN = 1 ] && { cp "$REPO/tools/dev/dist-start.sh" "$OUT/UT3-linux.sh"; chmod +x "$OUT/UT3-linux.sh"; }
# The Windows editor, when the Windows build has UnrealEd in it (UT3.exe editor): Epic's window layouts and pictures,
# UnrealEd.bat and PlayMap.bat, and (with the Linux build) the scripts that start it under wine and play a saved map.
if [ $WIN = 1 ] && grep -q '^UT3_WITH_UNREALED:BOOL=ON' "$BUILD/CMakeCache.txt"; then
  for d in wxRC wxRes EditorRes; do cp -r "$REPO/Content/Binaries/$d" "$OUT/Binaries/$d"; done
  chmod -R u+w "$OUT/Binaries/wxRC" "$OUT/Binaries/wxRes" "$OUT/Binaries/EditorRes"
  sed 's/$/\r/' "$REPO/tools/dev/dist-editor-windows.bat" > "$OUT/UnrealEd.bat"
  sed 's/$/\r/' "$REPO/tools/dev/dist-playmap-windows.bat" > "$OUT/PlayMap.bat"
  if [ $LIN = 1 ]; then
    cp "$REPO/tools/dev/dist-editor-wine.sh" "$OUT/UnrealEd-wine.sh"; cp "$REPO/tools/dev/dist-playmap.sh" "$OUT/play-map.sh"
    chmod +x "$OUT/UnrealEd-wine.sh" "$OUT/play-map.sh"
  fi
fi
# The Linux editor, when there is a Linux build with UnrealEd (UT3_ED_LINUX_BUILD, default build-native-ed): its
# executable as UT3Ed, the same layouts and pictures, the script that starts it, and what that script puts in
# GTK's way instead of the sandbox tool (the script says why).
EDL=$REPO/${UT3_ED_LINUX_BUILD:-build-native-ed}
if [ $LIN = 1 ] && [ -x "$EDL/Binaries/UT3" ]; then
  cp "$EDL/Binaries/UT3" "$OUT/Binaries/UT3Ed"
  for d in wxRC wxRes EditorRes; do
    [ -d "$OUT/Binaries/$d" ] || { cp -r "$REPO/Content/Binaries/$d" "$OUT/Binaries/$d"; chmod -R u+w "$OUT/Binaries/$d"; }
  done
  mkdir -p "$OUT/Binaries/gtk-helpers"; cp "$REPO/tools/dev/dist-bwrap-absent.sh" "$OUT/Binaries/gtk-helpers/bwrap"
  cp "$REPO/tools/dev/dist-editor-linux.sh" "$OUT/UnrealEd.sh"; cp "$REPO/tools/dev/dist-playmap.sh" "$OUT/play-map.sh"
  chmod +x "$OUT/UnrealEd.sh" "$OUT/play-map.sh" "$OUT/Binaries/gtk-helpers/bwrap"
fi
du -sh "$OUT" | sed "s|$W/||"
