#!/bin/bash
# Assembles a game folder to hand over: our Windows binaries with the retail game's content, complete and
# self-contained, to be copied to a Windows machine and started from Binaries\UT3.exe.
#
#   tools/dev/mkdist.sh [name] [build-dir]        -> <work>/dist/<name>
#   tools/dev/mkdist.sh                           -> <work>/dist/UT3-engine-ut3-win32 from build-windows-ref
#
# Binaries: UT3.exe (Direct3D 9, PhysX) with its .pdb, Epic's console launcher UT3.com, d3dx9_35.dll, the PhysX
# 2.7.2 DLLs the build was made against, and the install's OpenAL. Engine: this repository's Config, Shaders and
# Localization. UTGame: the install's inis, cooked content, localization, movies and splash, plus our
# OnlineSubsystemPC.u (from a development tree whose scripts are compiled: UT3_SCRIPT_TREE, default run/ut3-min).
# Everything is a copy (9 GB): the folder is independent of the install and can be moved, changed or deleted. The
# retail exe, the Steam libraries and the editor's files are left out.
set -eu
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
NAME=${1:-UT3-engine-ut3-win32}; BUILD=$REPO/${2:-build-windows-ref}; OUT=$W/dist/$NAME
ASSETS=${UT3_ASSETS:-$W/ut3-assets}
DROP=${UT3_EPIC_DROP:-$W/epic-sources/ue3-2008-01-main-3717-utgame/UnrealEngine3}
DROP2007=${UT3_EPIC_DROP_2007:-$W/epic-sources/ue3-2007-03-main-3127/UnrealEngine3}
SCRIPTS=${UT3_SCRIPT_TREE:-$W/run/ut3-min}

rm -rf "$OUT"; mkdir -p "$OUT/Binaries/PhysXLocal" "$OUT/Engine" "$OUT/UTGame/Config" "$OUT/UTGame/Published/CookedPC"
cp "$BUILD/Binaries/UT3.exe" "$BUILD/Binaries/UT3.pdb" "$ASSETS/Binaries/UT3.com" "$OUT/Binaries/"
7z e -y -o"$OUT/Binaries" "$ASSETS/directx9c/AUG2007_d3dx9_35_x86.cab" d3dx9_35.dll >/dev/null
if grep -q '^UT3_WITH_PHYSX2:BOOL=ON' "$BUILD/CMakeCache.txt"; then
  for f in PhysXCore.dll NxCooking.dll NxCharacter.dll; do cp "$DROP2007/Binaries/$f" "$OUT/Binaries/"; done
  cp "$DROP/Binaries/PhysXLocal/PhysXLoader.dll" "$OUT/Binaries/PhysXLocal/"
fi
for f in OpenAL32.dll wrap_oal.dll; do [ -e "$ASSETS/Binaries/$f" ] && cp "$ASSETS/Binaries/$f" "$OUT/Binaries/"; done
chmod 644 "$OUT"/Binaries/*.dll "$OUT"/Binaries/PhysXLocal/*.dll 2>/dev/null || true

for d in Config Shaders Localization; do cp -r "$REPO/Engine/$d" "$OUT/Engine/$d"; done
cp "$ASSETS"/UTGame/Config/*.ini "$OUT/UTGame/Config/"; chmod 644 "$OUT"/UTGame/Config/*.ini
cp -r "$ASSETS/UTGame/CookedPC" "$OUT/UTGame/CookedPC"
chmod -R u+w "$OUT/UTGame"
cp "$SCRIPTS/UTGame/Script/OnlineSubsystemPC.u" "$OUT/UTGame/CookedPC/"
[ -d "$ASSETS/UTGame/Movies" ] && cp -r "$ASSETS/UTGame/Movies" "$OUT/UTGame/Movies"
cp -rL "$ASSETS/UTGame/Localization" "$OUT/UTGame/Localization"
[ -d "$ASSETS/UTGame/Splash" ] && cp -r "$ASSETS/UTGame/Splash" "$OUT/UTGame/Splash"
sed 's/$/\r/' "$REPO/tools/dev/dist-readme.txt" | sed "s/@COMMIT@/$(git -C "$REPO" rev-parse --short HEAD)/; s/@DATE@/$(date -u +%Y-%m-%d)/" > "$OUT/README.txt"
du -sh "$OUT" | sed "s|$W/||"
