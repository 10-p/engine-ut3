#!/bin/bash
# Assembles the UT3 page from the engine's page artifacts (build-wasm-perf/web, and build-wasm/web for debugging) and the front end working copy
# (<work>/frontend, branch feat/ut3-target; target data in targets/ut3), without yarn. The game's files are staged
# under <work>/web-assets/ut3 (hard links to the install, copies of this repo's Engine folder).
#   page-assemble.sh            manifest + glue bundles + Vite app + assemble serve-web-ut3
#   page-assemble.sh stage      first remake the staging asset tree (web-assets/ut3) from the engine repo and the install
#   page-assemble.sh assemble   only re-assemble (a new engine artifact, nothing else changed)
# UT3_STAGE=<folder> and UT3_BOOT_ROOT=<folder> name another staging tree and another assembled root (a test page
# beside the served one); UT3_STAGE_MAPS=<folder> adds that folder's files to the stage as custom maps
# (UTGame/CookedPC/CustomMaps), for a page that has a mod map from its first load.
set -eu
W=/home/ion/WorkUT3
FE=$W/frontend
STAGE=${UT3_STAGE:-$W/web-assets/ut3}
# The page's engine is the shipping build (preset wasm-perf); the build with checks and names (preset wasm) goes
# beside it as the debug engine, which the page loads with ?debug=1.
ARTIFACT=${UT3_ARTIFACT:-$W/engine-ut3/build-wasm-perf/web}
DEBUG_ARTIFACT=${UT3_DEBUG_ARTIFACT:-$W/engine-ut3/build-wasm/web}
OUT=${UT3_BOOT_ROOT:-$FE/serve-web-ut3}
source "$W/env.sh"
export HOME="$W/.native-home"; mkdir -p "$HOME"

if [ "${1:-}" = stage ]; then
  A=$W/ut3-assets; E=$W/engine-ut3
  rm -rf "$STAGE"; mkdir -p "$STAGE/Engine" "$STAGE/UTGame/Config"
  # Engine/: ours, real copies (small files the engine may write beside).
  for d in Config Shaders Localization; do cp -r "$E/Engine/$d" "$STAGE/Engine/$d"; done
  # UTGame/Config and Localization: copies of the install's.
  cp "$A"/UTGame/Config/*.ini "$STAGE/UTGame/Config/"; chmod 644 "$STAGE"/UTGame/Config/*.ini
  cp -r "$A/UTGame/Localization" "$STAGE/UTGame/Localization"; chmod -R u+w "$STAGE/UTGame/Localization"
  # UTGame/CookedPC: one hard link per file of the install (never written through), without the Direct3D 10 cache.
  cp -al "$A/UTGame/CookedPC" "$STAGE/UTGame/CookedPC"
  rm -f "$STAGE/UTGame/CookedPC/RefShaderCache-PC-D3D-SM4.upk"
  # The shader pairs the maps are known to draw (the map census wrote the list): the renderer links them while a
  # level loads instead of at their first draw.
  PAIRS=${UT3_PAIRS:-$W/run/ut3-retail-linux2/UTGame/GLCache/ProgramPairs.bin}
  [ -e "$PAIRS" ] && { mkdir -p "$STAGE/UTGame/GLCache"; cp "$PAIRS" "$STAGE/UTGame/GLCache/ProgramPairs.bin"; }
  if [ -n "${UT3_STAGE_MAPS:-}" ]; then
    mkdir -p "$STAGE/UTGame/CookedPC/CustomMaps"
    for f in "$UT3_STAGE_MAPS"/*; do [ -f "$f" ] && cp "$(readlink -f "$f")" "$STAGE/UTGame/CookedPC/CustomMaps/"; done
  fi
  # The one package the install lacks: a real copy.
  cp "$(readlink -f "$W/run/ut3-retail-linux/UTGame/CookedPC/OnlineSubsystemPC.u")" "$STAGE/UTGame/CookedPC/OnlineSubsystemPC.u"
fi

cd "$FE"
if [ "${1:-}" != assemble ]; then
  node packages/glue/bin/generate-manifest.cjs "$STAGE" targets/ut3/file-manifest.json --exclude-from targets/ut3/target.json
  ( cd packages/glue
    E=../../node_modules/esbuild/bin/esbuild
    node $E src/index.js --bundle --format=iife --global-name=ufrontGlue --outfile=dist/ufront-glue.js
    node $E src/cache-worker-entry.js --bundle --format=iife --outfile=dist/ufront-cache-worker.js
    node $E src/telemetry/inline-entry.js --bundle --format=iife --minify --outfile=dist/ufront-telemetry-inline.js
    node $E src/offline/service-worker.js --bundle --format=iife --outfile=dist/ufront-service-worker.js
    node $E src/portal-inline-entry.js --bundle --format=iife --minify --outfile=dist/ufront-portal-inline.js )
  ( cd packages/frontend && UFRONT_TARGET=ut3 node ../../node_modules/vite/bin/vite.js build && printf ut3 > .ufront-dist-target )
fi
node packages/build/bin/ufront-build.mjs --target ut3 --assets "$STAGE" --engine-artifact "$ARTIFACT" --debug-engine-artifact "$DEBUG_ARTIFACT" --skip-build --out "$OUT"
