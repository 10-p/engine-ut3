#!/bin/bash
# Builds physcall (tools/dev/physcall/physcall.cpp) against the PhysX 2.7.3 SDK for Linux and over the layer
# (Source/NxCompat), runs both and compares them case by case.
#
#   tools/dev/physcall/run.sh [-v] [case-prefix...]        e.g.  run.sh drive dominance
#
# The SDK is not in the repository (evaluation licence): unpack PhysX_2.7.3_SDK_CoreLinux_deb.tar.gz of
# <work>/epic-sources/phys-x-sdk.zip into <work>/.cache/physx273/linux/root (dpkg-deb -x each package) and link
# libPhysXCore.so, libNxCooking.so and libNxCharacter.so to their ".so.1" files beside them. The loader finds the
# core library through $HOME/.PhysX.conf, written here. Outputs land in <work>/.cache/physcall.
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
timeout 300 "$REPO/${UT3_BUILD:-build-native}/tools/physcall" "$@" > "$OUT/layer.txt" 2> "$OUT/layer-err.txt"
python3 "$REPO/tools/dev/physcall/compare.py" "$OUT/273.txt" "$OUT/layer.txt" $VERBOSE
