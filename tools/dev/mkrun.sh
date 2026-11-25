#!/bin/bash
# Assemble a run tree for a Windows build: our binaries, this repo's Engine/ and Source/, and links to the game
# content, which is never written: the big content folders are trees of links to the files, and a tree never holds
# a link to a whole folder of the install, so whatever is created in a tree (local shader caches, a mod's files)
# stays in the tree. Small folders the game or a mod writes beside (localization, inis) are copies.
#
#   tools/dev/mkrun.sh <name> <build-dir>        -> <work>/run/<name>
#   tools/dev/mkrun.sh ut3-min build-windows
#   tools/dev/mkrun.sh --retail ut3-retail-linux build-native    a Linux build's tree: run Binaries/UT3 directly
#   tools/dev/mkrun.sh --retail-exe <name>       the retail install itself as a link tree with its own UT3.exe: the
#                                                reference side of A/B runs against retail (run it -nohomedir so
#                                                its inis and logs stay in the tree)
#   tools/dev/mkrun.sh --demo <name> <build-dir>     the UT3 demo as installed (UT3_DEMO_ASSETS, default
#                                                <work>/../WorkUnreal/assets/ut3-demo-assets, read-only) with the
#                                                engine's own script, which the native build compiles
#                                                (build-native/ScriptPatches/work/base): the demo's script cannot
#                                                run on this engine. The demo's UTGame.u is in the tree as
#                                                UTGameDemo.u, a content donor (Core/Inc/UT3ContentDonors.h), and
#                                                its inis and text are the demo's. Run it with -seekfreeloading.
#   tools/dev/mkrun.sh --retail <name> <build-dir>   the retail game as installed: retail's own script packages,
#                                                inis and cooked content, run with -seekfreeloading. Only
#                                                OnlineSubsystemPC.u is ours (retail has no such package): the
#                                                one every tree carries, Content/UTGame/CookedPC's (UT3_SCRIPT_TREE
#                                                names another folder holding one).
#
# UTGame/ takes the cooked game folder's inis and packages (UT3_ASSETS, default <work>/ut3-assets: tools/cook.py's
# output, read-only) without its script packages: the tree runs the scripts it compiles itself into UTGame/Script
# (UT3.com make). What the cooked folder has not, the retail game's programs (Epic's console launcher, the DirectX
# redistributable's d3dx9_35, AGEIA's PhysX 2.7.3 DLLs), comes from UT3_RETAIL_BIN (default
# <work>/ut3-retail-binaries: the install's Binaries, directx9c, PhysX and OpenAL folders, read-only).
set -eu
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
RETAILBIN=${UT3_RETAIL_BIN:-$W/ut3-retail-binaries}
# The inis the engine writes at its first start from the Default*.ini: per-install state, never taken from a folder.
GENERATED_INIS=" UTEngine.ini UTGame.ini UTInput.ini UTUI.ini UTCompat.ini UTCustomChar.ini UTMapLists.ini UTVote.ini UTWeapon.ini UTWeb.ini UTEditor.ini UTEditorUserSettings.ini "
copy_inis() {   # <from Config folder> <to Config folder>
  for f in "$1"/*.ini; do case "$GENERATED_INIS" in *" $(basename "$f") "*) ;; *) cp "$f" "$2/" ;; esac; done
  chmod 644 "$2"/*.ini
}
RETAIL=0; [ "$1" = --retail ] && { RETAIL=1; shift; }
DEMO=0; [ "$1" = --demo ] && { DEMO=1; RETAIL=1; shift; UT3_ASSETS=${UT3_DEMO_ASSETS:-$(dirname "$W")/WorkUnreal/assets/ut3-demo-assets}; }
if [ "$1" = --retail-exe ]; then
  # (retail's exe reads LZO packages and Bink movies only: this tree needs the game as installed, not the cooked folder)
  ASSETS=${UT3_RETAIL_INSTALL:-}; RUN=$W/run/$2
  [ -f "$ASSETS/Binaries/UT3.exe" ] || { echo "--retail-exe needs UT3_RETAIL_INSTALL=<the game as installed, with Binaries/UT3.exe>"; exit 2; }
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
  copy_inis "$ASSETS/UTGame/Config" "$RUN/UTGame/Config"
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
NAME=$1; BUILD=$REPO/$2; RUN=$W/run/$NAME
ASSETS=${UT3_ASSETS:-$W/ut3-assets}
DROP=${UT3_EPIC_DROP:-$W/epic-sources/ue3-2008-01-main-3717-utgame/UnrealEngine3}
DROP2007=${UT3_EPIC_DROP_2007:-$W/epic-sources/ue3-2007-03-main-3127/UnrealEngine3}

rm -rf "$RUN"; mkdir -p "$RUN/Binaries" "$RUN/Engine" "$RUN/Development" "$RUN/UTGame/Config"
# a Windows build's exes with their debug files, or a Linux build's executables
if ls "$BUILD"/Binaries/*.exe >/dev/null 2>&1; then
  cp "$BUILD"/Binaries/*.exe "$BUILD"/Binaries/*.pdb "$RUN/Binaries/"
  # (OpenAL32.dll, OpenAL Soft's, which the build puts there)
  ls "$BUILD"/Binaries/*.dll >/dev/null 2>&1 && cp "$BUILD"/Binaries/*.dll "$RUN/Binaries/"
else
  cp "$BUILD"/Binaries/* "$RUN/Binaries/"
fi
# A Direct3D build loads d3dx9_35.dll: take it from the retail game's DirectX redistributable.
if grep -q '^UT3_WITH_D3D9:BOOL=ON' "$BUILD/CMakeCache.txt"; then
  7z e -y -o"$RUN/Binaries" "$RETAILBIN/directx9c/AUG2007_d3dx9_35_x86.cab" d3dx9_35.dll >/dev/null
fi
# A PhysX build loads AGEIA's DLLs. Built with the 2.7.3 headers (UT3_PHYSX2_VERSION, Thirdparty/CMakeLists.txt):
# the retail game's own core, cooker, character library and stand-alone loader. Otherwise the 2.7.2 core, cooker
# and character libraries that match the vendored SDK, and the stand-alone loader Epic shipped later. The
# stand-alone loader needs no PhysX system software installed.
if grep -q '^UT3_WITH_PHYSX2:BOOL=ON' "$BUILD/CMakeCache.txt"; then
  mkdir -p "$RUN/Binaries/PhysXLocal"
  if grep -q '^UT3_PHYSX2_VERSION:INTERNAL=2.7.3' "$BUILD/CMakeCache.txt"; then
    for f in PhysXCore.dll NxCooking.dll NxCharacter.dll; do cp "$RETAILBIN/Binaries/$f" "$RUN/Binaries/"; done
    cp "$RETAILBIN/Binaries/PhysXLocal/PhysXLoader.dll" "$RUN/Binaries/PhysXLocal/"
  else
    for f in PhysXCore.dll NxCooking.dll NxCharacter.dll; do cp "$DROP2007/Binaries/$f" "$RUN/Binaries/"; done
    cp "$DROP/Binaries/PhysXLocal/PhysXLoader.dll" "$RUN/Binaries/PhysXLocal/"
  fi
  chmod 644 "$RUN"/Binaries/*.dll "$RUN"/Binaries/PhysXLocal/*.dll
fi
# A build with UnrealEd reads its window layouts and pictures beside the exe: Epic's, kept in Content/.
if grep -q '^UT3_WITH_UNREALED:BOOL=ON' "$BUILD/CMakeCache.txt"; then
  for d in wxRC wxRes EditorRes; do cp -r "$REPO/Content/Binaries/$d" "$RUN/Binaries/$d"; done
  chmod -R u+w "$RUN/Binaries/wxRC" "$RUN/Binaries/wxRes" "$RUN/Binaries/EditorRes"
fi
# Epic's console launchers: <game>.com starts <game>.exe and relays its output to the terminal.
cp "$RETAILBIN/Binaries/UT3.com" "$RUN/Binaries/UT3.com"
for d in Config Shaders Localization; do ln -s "$REPO/Engine/$d" "$RUN/Engine/$d"; done
cp -rs "$DROP/engine/Content" "$RUN/Engine/Content"
ln -s "$REPO/Source" "$RUN/Development/Src"

if [ $RETAIL = 1 ]; then
  # UTGame as retail has it; the engine falls back to OnlineSubsystemPC when GameSpy is not in the build.
  rm -rf "$RUN/Development" "$RUN/Engine/Content"
  # every ini of the folder but the generated ones: the defaults, the Titan Pack's (TitanPack.ini, DLC_MapInfo.ini: its
  # game modes and maps), the installed mods'
  copy_inis "$ASSETS/UTGame/Config" "$RUN/UTGame/Config"
  cp -rs "$ASSETS/UTGame/CookedPC" "$RUN/UTGame/CookedPC"
  # (a shader cache a player's own runs made is theirs: the tree makes its own)
  rm -f "$RUN"/UTGame/CookedPC/LocalShaderCache-*
  cp "${UT3_SCRIPT_TREE:-$REPO/Content/UTGame/CookedPC}/OnlineSubsystemPC.u" "$RUN/UTGame/CookedPC/"
  cp -r "$ASSETS/UTGame/Localization" "$RUN/UTGame/Localization"; chmod -R u+w "$RUN/UTGame/Localization"
  [ -d "$ASSETS/UTGame/Movies" ] && cp -rs "$ASSETS/UTGame/Movies" "$RUN/UTGame/Movies"
  if [ $DEMO = 1 ]; then
    # The engine's own script in place of the demo's, the demo's UTGame.u kept as the donor of the content that
    # only it holds, the demo's inis with the donor named.
    SCRIPT=${UT3_DEMO_SCRIPT:-$REPO/build-native/ScriptPatches/work/base}
    [ -f "$SCRIPT/UTGame.u" ] || { echo "--demo needs the engine's compiled script in $SCRIPT (build the native preset)"; exit 2; }
    find "$RUN/UTGame/CookedPC" -maxdepth 1 -name '*.u' -delete
    ln -s "$(readlink -f "$ASSETS/UTGame/CookedPC/UTGame.u")" "$RUN/UTGame/CookedPC/UTGameDemo.u"
    # (OnlineSubsystemPC.u is the one every tree carries)
    for f in "$SCRIPT"/*.u; do [ "$(basename "$f")" = OnlineSubsystemPC.u ] || cp "$f" "$RUN/UTGame/CookedPC/"; done
    cp "${UT3_SCRIPT_TREE:-$REPO/Content/UTGame/CookedPC}/OnlineSubsystemPC.u" "$RUN/UTGame/CookedPC/"
    printf '\r\n; the content of the demo that only its own UTGame.u holds (Core/Inc/UT3ContentDonors.h)\r\n[ContentDonors]\r\n+Donor=(File=UTGameDemo,Package=UTGame)\r\n' >> "$RUN/UTGame/Config/DefaultEngine.ini"
    echo "$RUN"; exit 0
  fi
  # the script patches the Linux host build made (cmake/UT3Scripts.cmake); UT3_SCRIPT_PATCHES=0: a tree without them
  if [ "${UT3_SCRIPT_PATCHES:-1}" != 0 ] && [ -d "$REPO/build-native/ScriptPatches/out" ]; then
    cp -r "$REPO/build-native/ScriptPatches/out" "$RUN/UTGame/ScriptPatches"
  fi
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
rm -f "$RUN"/UTGame/CookedPC/LocalShaderCache-*
cp -r "$ASSETS/UTGame/Localization" "$RUN/UTGame/Localization"; chmod -R u+w "$RUN/UTGame/Localization"

echo "$RUN"
