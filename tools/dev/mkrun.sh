#!/bin/bash
# Assemble a run tree for a Windows build: our binaries, this repo's Engine/ and Source/, and links to the game
# content, which is never written: the big content folders are trees of links to the files, and a tree never holds
# a link to a whole folder of the install, so whatever is created in a tree (local shader caches, a mod's files)
# stays in the tree. Small folders the game or a mod writes beside (localization, inis) are copies.
#
#   tools/dev/mkrun.sh <name> <build-dir>        -> <work>/run/<name>
#   tools/dev/mkrun.sh ut3-min build-windows-min
#   tools/dev/mkrun.sh --retail ut3-retail-linux build-native    a Linux build's tree: run Binaries/UT3 directly
#   tools/dev/mkrun.sh --retail-exe <name>       the retail install itself as a link tree with its own UT3.exe: the
#                                                reference side of A/B runs against retail (run it -nohomedir so
#                                                its inis and logs stay in the tree)
#   tools/dev/mkrun.sh --retail <name> <build-dir>   the retail game as installed: retail's own script packages,
#                                                inis and cooked content, run with -seekfreeloading. Only
#                                                OnlineSubsystemPC.u is ours (retail has no such package): it is
#                                                taken from a tree whose scripts are compiled (UT3_SCRIPT_TREE,
#                                                default <work>/run/ut3-min).
#   tools/dev/mkrun.sh epic-ref epic             the same tree around Epic's prebuilt January 2008 binaries, with
#                                                Epic's own Engine/ and Source: the reference side of A/B runs
#
# UTGame/ takes the retail game's inis and cooked packages (UT3_ASSETS, default <work>/ut3-assets) without its
# script packages: the tree runs the scripts it compiles itself into UTGame/Script (UT3.com make).
# ExampleGame/ takes Epic's sample content from the source drop (UT3_EPIC_DROP).
set -eu
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
RETAIL=0; [ "$1" = --retail ] && { RETAIL=1; shift; }
if [ "$1" = --retail-exe ]; then
  ASSETS=${UT3_ASSETS:-$W/ut3-assets}; RUN=$W/run/$2
  rm -rf "$RUN"; mkdir -p "$RUN"
  # Only the cooked content and the movies are links (9 GB the game never writes to). Everything else is a copy:
  # the game writes beside its files (inis, temporary shader sources in Engine/Shaders), and a write through a
  # link would land in the install.
  cp -r "$ASSETS/Binaries" "$ASSETS/Engine" "$RUN/"; chmod -R u+w "$RUN/Binaries" "$RUN/Engine"
  mkdir -p "$RUN/UTGame/Config"
  cp -rs "$ASSETS/UTGame/CookedPC" "$RUN/UTGame/CookedPC"
  [ -d "$ASSETS/UTGame/Movies" ] && cp -rs "$ASSETS/UTGame/Movies" "$RUN/UTGame/Movies"
  cp -r "$ASSETS/UTGame/Localization" "$RUN/UTGame/Localization"; chmod -R u+w "$RUN/UTGame/Localization"
  [ -d "$ASSETS/UTGame/Splash" ] && cp -r "$ASSETS/UTGame/Splash" "$RUN/UTGame/Splash"
  cp "$ASSETS"/UTGame/Config/*.ini "$RUN/UTGame/Config/"; chmod 644 "$RUN"/UTGame/Config/*.ini
  # Valve's own Steam library, where the install keeps it aside as steam_api.dll.bak: without a Steam client it
  # reports failure and the game goes on offline.
  if [ -e "$ASSETS/Binaries/steam_api.dll.bak" ]; then
    rm "$RUN/Binaries/steam_api.dll"; cp "$ASSETS/Binaries/steam_api.dll.bak" "$RUN/Binaries/steam_api.dll"
  fi
  # The game compiles shaders of mod materials with d3dx9_35.dll, which the DirectX redistributable of the install
  # puts into the system folder: without the native one wine's own is used, and its HLSL compiler fails on them.
  7z e -y -o"$RUN/Binaries" "$ASSETS/directx9c/AUG2007_d3dx9_35_x86.cab" d3dx9_35.dll >/dev/null
  echo "$RUN"; exit 0
fi
NAME=$1; BUILD=$REPO/$2; RUN=$W/run/$NAME; EPIC=0; [ "$2" = epic ] && EPIC=1
ASSETS=${UT3_ASSETS:-$W/ut3-assets}
DROP=${UT3_EPIC_DROP:-$W/epic-sources/ue3-2008-01-main-3717-utgame/UnrealEngine3}
DROP2007=${UT3_EPIC_DROP_2007:-$W/epic-sources/ue3-2007-03-main-3127/UnrealEngine3}

rm -rf "$RUN"; mkdir -p "$RUN/Binaries" "$RUN/Engine" "$RUN/Development" "$RUN/UTGame/Config" "$RUN/ExampleGame"
if [ $EPIC = 1 ]; then
  rmdir "$RUN/Binaries" "$RUN/Engine"
  cp -rs "$DROP/Binaries" "$RUN/Binaries"
  cp -rs "$DROP/engine" "$RUN/Engine"
  cp -rs "$DROP/Development/Src" "$RUN/Development/Src"
  7z e -y -o"$RUN/Binaries" "$ASSETS/directx9c/AUG2007_d3dx9_35_x86.cab" d3dx9_35.dll >/dev/null
else
  # a Windows build's exes with their debug files, or a Linux build's executables
  if ls "$BUILD"/Binaries/*.exe >/dev/null 2>&1; then
    cp "$BUILD"/Binaries/*.exe "$BUILD"/Binaries/*.pdb "$RUN/Binaries/"
    # (SDL2.dll, in the builds that have the SDL 2 client)
    ls "$BUILD"/Binaries/*.dll >/dev/null 2>&1 && cp "$BUILD"/Binaries/*.dll "$RUN/Binaries/"
  else
    cp "$BUILD"/Binaries/* "$RUN/Binaries/"
  fi
  # A Direct3D build loads d3dx9_35.dll: take it from the retail game's DirectX redistributable.
  if grep -q '^UT3_WITH_D3D9:BOOL=ON' "$BUILD/CMakeCache.txt"; then
    7z e -y -o"$RUN/Binaries" "$ASSETS/directx9c/AUG2007_d3dx9_35_x86.cab" d3dx9_35.dll >/dev/null
  fi
  # A PhysX build loads AGEIA's DLLs: the 2.7.2 core, cooker and character libraries that match the vendored SDK,
  # and the stand-alone loader Epic shipped later, which needs no PhysX system software installed.
  if grep -q '^UT3_WITH_PHYSX2:BOOL=ON' "$BUILD/CMakeCache.txt"; then
    for f in PhysXCore.dll NxCooking.dll NxCharacter.dll; do cp "$DROP2007/Binaries/$f" "$RUN/Binaries/"; done
    mkdir -p "$RUN/Binaries/PhysXLocal"; cp "$DROP/Binaries/PhysXLocal/PhysXLoader.dll" "$RUN/Binaries/PhysXLocal/"
    chmod 644 "$RUN"/Binaries/*.dll "$RUN"/Binaries/PhysXLocal/*.dll
  fi
  # A build with UnrealEd reads its window layouts and pictures beside the exe: Epic's, from the source drop.
  if grep -q '^UT3_WITH_UNREALED:BOOL=ON' "$BUILD/CMakeCache.txt"; then
    for d in wxRC wxRes EditorRes; do cp -r "$DROP/Binaries/$d" "$RUN/Binaries/$d"; done
    chmod -R u+w "$RUN/Binaries/wxRC" "$RUN/Binaries/wxRes" "$RUN/Binaries/EditorRes"
  fi
  # Epic's console launchers: <game>.com starts <game>.exe and relays its output to the terminal.
  cp "$ASSETS/Binaries/UT3.com" "$RUN/Binaries/UT3.com"
  cp "$DROP/Binaries/ExampleGame.com" "$RUN/Binaries/ExampleGame.com"
  for d in Config Shaders Localization; do ln -s "$REPO/Engine/$d" "$RUN/Engine/$d"; done
  cp -rs "$DROP/engine/Content" "$RUN/Engine/Content"
  ln -s "$REPO/Source" "$RUN/Development/Src"
fi

if [ $RETAIL = 1 ]; then
  # UTGame as retail has it; the engine falls back to OnlineSubsystemPC when GameSpy is not in the build.
  rm -rf "$RUN/ExampleGame" "$RUN/Development" "$RUN/Engine/Content"
  # every ini of the install: the defaults, and the Titan Pack's (TitanPack.ini, DLC_MapInfo.ini: its game modes and maps)
  cp "$ASSETS"/UTGame/Config/*.ini "$RUN/UTGame/Config/"; chmod 644 "$RUN"/UTGame/Config/*.ini
  cp -rs "$ASSETS/UTGame/CookedPC" "$RUN/UTGame/CookedPC"
  cp "${UT3_SCRIPT_TREE:-$W/run/ut3-min}/UTGame/Script/OnlineSubsystemPC.u" "$RUN/UTGame/CookedPC/"
  cp -r "$ASSETS/UTGame/Localization" "$RUN/UTGame/Localization"; chmod -R u+w "$RUN/UTGame/Localization"
  [ -d "$ASSETS/UTGame/Movies" ] && cp -rs "$ASSETS/UTGame/Movies" "$RUN/UTGame/Movies"
  echo "$RUN"; exit 0
fi

# UTGame: retail inis (the launcher asks for DefaultEngineGameSpy.ini), cooked content beside the loose paths.
cp "$ASSETS"/UTGame/Config/Default*.ini "$RUN/UTGame/Config/"
# OnlineSubsystemPC is added to the script packages: it is the online subsystem a build without GameSpy runs on.
sed -i \
       -e 's#^+Paths=..\\UTGame\\Content#+Paths=..\\UTGame\\Content\r\n+Paths=..\\UTGame\\CookedPC#' \
       -e 's#^+EditPackages=OnlineSubsystemGameSpy#&\r\n+EditPackages=OnlineSubsystemPC#' \
       "$RUN/UTGame/Config/DefaultEngine.ini"
cp "$RUN/UTGame/Config/DefaultEngine.ini" "$RUN/UTGame/Config/DefaultEngineGameSpy.ini"
cp -rs "$ASSETS/UTGame/CookedPC" "$RUN/UTGame/CookedPC"
find "$RUN/UTGame/CookedPC" -name '*.u' -delete
cp -r "$ASSETS/UTGame/Localization" "$RUN/UTGame/Localization"; chmod -R u+w "$RUN/UTGame/Localization"

# ExampleGame: Epic's sample game, uncooked.
mkdir -p "$RUN/ExampleGame/Config"
cp "$DROP"/examplegame/Config/Default*.ini "$RUN/ExampleGame/Config/"
cp -rs "$DROP/examplegame/Content" "$RUN/ExampleGame/Content"
cp -r "$DROP/examplegame/Localization" "$RUN/ExampleGame/Localization"; chmod -R u+w "$RUN/ExampleGame/Localization"
echo "$RUN"
