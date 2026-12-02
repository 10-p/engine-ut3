#!/bin/bash
# Builds physcall (tools/dev/physcall/physcall.cpp) three ways and compares them case by case:
#   - for Windows against PhysX 2.7.3, run under wine on the retail game's own DLLs: the reference (273w.txt);
#   - against the PhysX 2.7.3 SDK for Linux, run once as it is (273.txt), once with gravity nudged by a
#     hundred-thousandth (273n.txt) and once with the ragdoll made a tenth of a game unit away (273s.txt, as the
#     certificate's ragdoll is judged against the reference started so): the same library built by another
#     compiler, and the same library given a change below anything a game would notice. How far these stray from
#     the reference is what the library itself leaves undetermined, and compare.py allows the layer that much;
#   - over the layer (Source/NxCompat, the native build's physcall target): layer.txt.
#
#   tools/dev/physcall/run.sh [-v] [case-prefix...]        e.g.  run.sh drive dominance
#   PHYSCALL_REF=linux tools/dev/physcall/run.sh ...       the Linux library as the reference, without wine
#   UT3_BUILD=build-wasm tools/dev/physcall/run.sh ...     the layer as the page has it, run under node
#
# The SDK is not in the repository (evaluation licence): unpack PhysX_2.7.3_SDK_CoreLinux_deb.tar.gz of
# <work>/epic-sources/phys-x-sdk.zip into <work>/.cache/physx273/linux/root (dpkg-deb -x each package) and link
# libPhysXCore.so, libNxCooking.so and libNxCharacter.so to their ".so.1" files beside them. The loader finds the
# core library through $HOME/.PhysX.conf, written here. The Windows build takes the same SDK's headers (they hold
# both platforms) and its run tree copies of the retail game's PhysXCore.dll, NxCooking.dll and
# PhysXLocal/PhysXLoader.dll. Outputs land in <work>/.cache/physcall.
set -eu
REPO=$(cd "$(dirname "$0")/../../.." && pwd); W=$(dirname "$REPO")
source "$W/env.sh"
SDK=${UT3_PHYSX273:-$W/.cache/physx273/linux/root/usr}; INC=$SDK/include/PhysX/v2.7.3/SDKs
OUT=$W/.cache/physcall; mkdir -p "$OUT"
export HOME=$W/.native-home; mkdir -p "$HOME"
printf '<?xml version="1.0" ?>\n<PhysXConfig>\n<PhysXCorePath>%s/lib/PhysX</PhysXCorePath>\n<PhysXIncludePath>%s/include/PhysX</PhysXIncludePath>\n</PhysXConfig>\n' "$SDK" "$SDK" > "$HOME/.PhysX.conf"
VERBOSE=; [ "${1:-}" = -v ] && { VERBOSE=-v; shift; }
clang++ -m32 -O1 -w -DPHYSCALL_REAL -DLINUX -DNX32 -DCORELIB -DNX_DISABLE_FLUIDS -DNX_DISABLE_HARDWARE \
  -I"$INC/Physics/include" -I"$INC/Foundation/include" -I"$INC/PhysXLoader/include" -I"$INC/Cooking/Include" \
  "$REPO/tools/dev/physcall/physcall.cpp" -o "$OUT/physcall-273" "$SDK/lib/libPhysXLoader.so.1" -ldl -lpthread
cmake --build "$REPO/${UT3_BUILD:-build-native}" --target physcall -j 7 > "$OUT/build.log" 2>&1 || { tail -20 "$OUT/build.log"; exit 1; }
LD_LIBRARY_PATH=$SDK/lib:$SDK/lib/PhysX/v2.7.3 timeout 300 "$OUT/physcall-273" "$@" > "$OUT/273.txt" 2> "$OUT/273-err.txt"
PHYSCALL_NUDGE=0.00001 LD_LIBRARY_PATH=$SDK/lib:$SDK/lib/PhysX/v2.7.3 timeout 300 "$OUT/physcall-273" "$@" > "$OUT/273n.txt" 2> "$OUT/273n-err.txt"
PHYSCALL_SHIFT=0.002 LD_LIBRARY_PATH=$SDK/lib:$SDK/lib/PhysX/v2.7.3 timeout 300 "$OUT/physcall-273" "$@" > "$OUT/273s.txt" 2> "$OUT/273s-err.txt"
# (the page's build is a program for node: UT3_BUILD=build-wasm)
LAYER=("$REPO/${UT3_BUILD:-build-native}/tools/physcall"); [ -f "${LAYER[0]}.js" ] && LAYER=(node "${LAYER[0]}.js")
timeout 300 "${LAYER[@]}" "$@" > "$OUT/layer.txt" 2> "$OUT/layer-err.txt"
REF=$OUT/273w.txt; SPREAD="$OUT/273.txt $OUT/273n.txt $OUT/273s.txt"
if [ "${PHYSCALL_REF:-windows}" = windows ]; then
  WB=$W/.cache/physcall-win273; WT=$WB/tree/Binaries; mkdir -p "$WT"
  [ -f "$WB/build/build.ninja" ] || cmake -S "$REPO/tools/dev/physcall/windows" -B "$WB/build" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$REPO/cmake/toolchain-clang-msvc.cmake" -DCMAKE_BUILD_TYPE=Release -DPHYSX273_SDK="$INC" > "$OUT/build-win.log" 2>&1
  cmake --build "$WB/build" -j 7 >> "$OUT/build-win.log" 2>&1 || { tail -20 "$OUT/build-win.log"; exit 1; }
  for f in PhysXCore.dll NxCooking.dll PhysXLocal/PhysXLoader.dll; do [ -f "$WT/$(basename $f)" ] || cp "${UT3_RETAIL_BIN:-$W/ut3-retail-binaries}/Binaries/$f" "$WT/"; done
  cp "$WB/build/physcall273w.exe" "$WT/"
  # (a wine prefix of its own: a game under wine may be running beside it, and each run stops its prefix's server)
  UT3_WINEPREFIX=$W/.wine-physcall "$W/bin/wine-run.sh" "$WB/tree" 1200 "$OUT/273w.raw" physcall273w.exe "$@" || true
  grep -a '^[a-z][A-Za-z0-9.-]* [0-9-]' "$OUT/273w.raw" | tr -d '\r' > "$REF"
else
  REF=$OUT/273.txt; SPREAD="$OUT/273n.txt $OUT/273s.txt"
fi
python3 "$REPO/tools/dev/physcall/compare.py" "$REF" "$OUT/layer.txt" $VERBOSE $(for s in $SPREAD; do echo "--spread $s"; done)
