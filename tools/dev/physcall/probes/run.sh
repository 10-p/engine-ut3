#!/bin/bash
# Builds one of the measurement programs of this folder against the PhysX 2.7.3 SDK for Linux and runs it. They are
# the programs the laws in docs/porting/analysis/physx-layer.md were read from: each varies one thing and prints
# what the library gives back.
#   tools/dev/physcall/probes/run.sh wheel-suspension
# The SDK's place and the loader's configuration are those of tools/dev/physcall/run.sh.
set -eu
HERE=$(cd "$(dirname "$0")" && pwd); REPO=$(cd "$HERE/../../../.." && pwd); W=$(dirname "$REPO")
source "$W/env.sh"
SDK=${UT3_PHYSX273:-$W/.cache/physx273/linux/root/usr}; INC=$SDK/include/PhysX/v2.7.3/SDKs
OUT=$W/.cache/physcall/probe; mkdir -p "$OUT"
export HOME=$W/.native-home
printf '<?xml version="1.0" ?>\n<PhysXConfig>\n<PhysXCorePath>%s/lib/PhysX</PhysXCorePath>\n<PhysXIncludePath>%s/include/PhysX</PhysXIncludePath>\n</PhysXConfig>\n' "$SDK" "$SDK" > "$HOME/.PhysX.conf"
clang++ -m32 -O1 -w -DPHYSCALL_REAL -DLINUX -DNX32 -DCORELIB -DNX_DISABLE_FLUIDS -DNX_DISABLE_HARDWARE \
  -I"$INC/Physics/include" -I"$INC/Foundation/include" -I"$INC/PhysXLoader/include" -I"$INC/Cooking/Include" \
  "$HERE/$1.cpp" -o "$OUT/$1" "$SDK/lib/libPhysXLoader.so.1" -ldl -lpthread
LD_LIBRARY_PATH=$SDK/lib:$SDK/lib/PhysX/v2.7.3 "$OUT/$1" "${@:2}"
