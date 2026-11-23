#!/bin/bash
# Takes Khronos' Vulkan headers into Thirdparty/Vulkan-Headers: the C headers the HDR presenter is compiled with
# (Source/UT3GLDrv/Src/UT3GLPresentVulkan.cpp), and nothing to link: the Vulkan library is loaded through SDL at
# run time, only when HDR output is on. Apache-2.0: each header carries its notice.
#
#   tools/dev/vendor-vulkan-headers.sh <SDL tree>
#
# The headers are the set SDL ships for its own Vulkan support (src/video/khronos, Vulkan 1.3.275), from a tree of
# https://github.com/libsdl-org/SDL at release-2.32.10: the release the Windows builds fetch and build and
# Emscripten's SDL2 port unpacks. Refuses to overwrite, and a tree of another release.
set -eu
REPO=$(cd "$(dirname "$0")/../.." && pwd)
S=$1; T=$REPO/Thirdparty/Vulkan-Headers
[ ! -e "$T" ] || { echo "Thirdparty/Vulkan-Headers exists already"; exit 1; }
grep -q '#define SDL_PATCHLEVEL *10' "$S/include/SDL_version.h" && grep -q '#define SDL_MINOR_VERSION *32' "$S/include/SDL_version.h" \
  || { echo "$S is not SDL 2.32.10"; exit 1; }
K=$S/src/video/khronos
grep -q '#define VK_HEADER_VERSION 275' "$K/vulkan/vulkan_core.h" || { echo "$K is not Vulkan-Headers 1.3.275"; exit 1; }
mkdir -p "$T/vulkan" "$T/vk_video"
cp "$K/vulkan/vulkan.h" "$K/vulkan/vulkan_core.h" "$K/vulkan/vk_platform.h" "$K/vulkan/vulkan_win32.h" "$T/vulkan/"
cp "$K"/vk_video/*.h "$T/vk_video/"
cat > "$T/README.md" <<'README'
Khronos' Vulkan C headers, version 1.3.275 (Apache-2.0, as each header says), as SDL 2.32.10 ships them in
`src/video/khronos`: `vulkan.h`, `vulkan_core.h`, `vk_platform.h`, `vulkan_win32.h` and the `vk_video` headers
`vulkan_core.h` includes. Taken by `tools/dev/vendor-vulkan-headers.sh`. Headers only: nothing here is linked.
README
du -sh "$T"; ls "$T" "$T/vulkan"
