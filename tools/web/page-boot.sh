#!/bin/bash
# Boots the assembled UT3 page (page-assemble.sh) in headless Chromium on the GPU, under the memory-capped runner,
# and keeps the console log and a screenshot in <work>/.cache/web-boot. Exit status 0: a world came up, no crash.
#   run-boot.sh                       front end map, null renderer
#   UT3_BOOT_MAP=DM-Deck UT3_BOOT_TRAVEL='NumPlay=1' run-boot.sh
# Variables: see boot.cjs. UT3_BOOT_CAP (default 8G) and UT3_BOOT_LIMIT (default 600 s) are the runner's.
set -u
W=/home/ion/WorkUT3
source "$W/env.sh"
export HOME="$W/.native-home"; mkdir -p "$HOME"
export PLAYWRIGHT_BROWSERS_PATH=/home/ion/WorkUnreal/.cache/ms-playwright
export PLAYWRIGHT_HOST_PLATFORM_OVERRIDE="${PLAYWRIGHT_HOST_PLATFORM_OVERRIDE:-ubuntu24.04-x64}"
export XDG_CONFIG_HOME="$HOME/.config" XDG_CACHE_HOME="$HOME/.cache"
exec "$W/bin/capped" "${UT3_BOOT_CAP:-8G}" "${UT3_BOOT_LIMIT:-600}" -- /usr/bin/node "$(dirname "$(readlink -f "$0")")/page-boot.cjs"
