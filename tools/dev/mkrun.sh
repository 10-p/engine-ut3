#!/bin/bash
# Assemble a run tree for a Windows build: our binaries, this repo's Engine/ and Source/, and links to the game
# content, which is never copied or written.
#
#   tools/dev/mkrun.sh <name> <build-dir>        -> <work>/run/<name>
#   tools/dev/mkrun.sh ut3-min build-windows-min
#
# UTGame/ takes the retail game's inis and cooked packages (UT3_ASSETS, default <work>/ut3-assets) without its
# script packages: the tree runs the scripts it compiles itself into UTGame/Script (UT3.com make).
# ExampleGame/ takes Epic's sample content from the source drop (UT3_EPIC_DROP).
set -eu
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
NAME=$1; BUILD=$REPO/$2; RUN=$W/run/$NAME
ASSETS=${UT3_ASSETS:-$W/ut3-assets}
DROP=${UT3_EPIC_DROP:-$W/epic-sources/ue3-2008-01-main-3717-utgame/UnrealEngine3}

rm -rf "$RUN"; mkdir -p "$RUN/Binaries" "$RUN/Engine" "$RUN/Development" "$RUN/UTGame/Config" "$RUN/ExampleGame"
cp "$BUILD"/Binaries/*.exe "$BUILD"/Binaries/*.pdb "$RUN/Binaries/"
# A Direct3D build loads d3dx9_35.dll: take it from the retail game's DirectX redistributable.
if grep -q '^UT3_WITH_D3D9:BOOL=ON' "$BUILD/CMakeCache.txt"; then
  7z e -y -o"$RUN/Binaries" "$ASSETS/directx9c/AUG2007_d3dx9_35_x86.cab" d3dx9_35.dll >/dev/null
fi
# Epic's console launchers: <game>.com starts <game>.exe and relays its output to the terminal.
cp "$ASSETS/Binaries/UT3.com" "$RUN/Binaries/UT3.com"
cp "$DROP/Binaries/ExampleGame.com" "$RUN/Binaries/ExampleGame.com"

for d in Config Shaders Localization; do ln -s "$REPO/Engine/$d" "$RUN/Engine/$d"; done
ln -s "$DROP/engine/Content" "$RUN/Engine/Content"
ln -s "$REPO/Source" "$RUN/Development/Src"

# UTGame: retail inis (the launcher asks for DefaultEngineGameSpy.ini), cooked content beside the loose paths.
cp "$ASSETS"/UTGame/Config/Default*.ini "$RUN/UTGame/Config/"
sed -i -e '/^+EditPackages=UT3Gold/d' -e '/^+EditPackages=UWeb/d' -e '/^+EditPackages=UT3GoldGame/d' \
       -e 's#^+Paths=..\\UTGame\\Content#+Paths=..\\UTGame\\Content\r\n+Paths=..\\UTGame\\CookedPC#' \
       "$RUN/UTGame/Config/DefaultEngine.ini"
cp "$RUN/UTGame/Config/DefaultEngine.ini" "$RUN/UTGame/Config/DefaultEngineGameSpy.ini"
cp -rs "$ASSETS/UTGame/CookedPC" "$RUN/UTGame/CookedPC"
find "$RUN/UTGame/CookedPC" -name '*.u' -delete
ln -s "$ASSETS/UTGame/Localization" "$RUN/UTGame/Localization"

# ExampleGame: Epic's sample game, uncooked.
mkdir -p "$RUN/ExampleGame/Config"
cp "$DROP"/examplegame/Config/Default*.ini "$RUN/ExampleGame/Config/"
ln -s "$DROP/examplegame/Content" "$RUN/ExampleGame/Content"
ln -s "$DROP/examplegame/Localization" "$RUN/ExampleGame/Localization"
echo "$RUN"
