#!/bin/bash
# Assembles the UT3 page from the engine's page artifacts (build-wasm-perf/web, build-wasm/web for debugging and
# build-wasm-ed/web, the editor, which the page loads with ?editor=1) and the front end working copy
# (<work>/frontend, branch feat/ut3-target; target data in targets/ut3), without yarn. The game's files are staged
# under <work>/web-assets/ut3: hard links to the install, copies of this repo's Engine folder and the compressed
# packages stored again with Zstandard (tools/web/recompress-packages.py).
#   page-assemble.sh            file and dependency manifests + glue bundles + Vite app + assemble serve-web-ut3
#   page-assemble.sh stage      first remake the staging asset tree (web-assets/ut3) from the engine repo and the install
#   page-assemble.sh assemble   only re-assemble (a new engine artifact, nothing else changed)
#   page-assemble.sh manifest   the manifests, bundles and app again, then assemble (the staged files changed)
#   page-assemble.sh auto       what a build needs: stage when the repo's Engine folder or the shader pair list
#                               changed since the last staging, else re-assemble (tools/dev/build-all.sh ends so)
# UT3_STAGE=<folder> and UT3_BOOT_ROOT=<folder> name another staging tree and another assembled root (a test page
# beside the served one); UT3_STAGE_MAPS=<folder> adds that folder's files to the stage as custom maps
# (UTGame/CookedPC/CustomMaps), for a page that has a mod map from its first load. Demos in <work>/bench-demos
# (UT3_DEMOS; tools/dev/demo-record.sh makes them) go to UTGame/Demos: a page plays one with the console command
# "demoplay <name>?timedemo", which ends with the frame rate it ran at.
set -eu
W=/home/ion/WorkUT3
FE=$W/frontend
STAGE=${UT3_STAGE:-$W/web-assets/ut3}
# The page's engine is the shipping build (preset wasm-perf); the build with checks and names (preset wasm) goes
# beside it as the debug engine, which the page loads with ?debug=1.
ARTIFACT=${UT3_ARTIFACT:-$W/engine-ut3/build-wasm-perf/web}
DEBUG_ARTIFACT=${UT3_DEBUG_ARTIFACT:-$W/engine-ut3/build-wasm/web}
# The editor (preset wasm-ed) goes beside them too: the page's "launch the editor" link loads it.
EDITOR_ARTIFACT=${UT3_EDITOR_ARTIFACT:-$W/engine-ut3/build-wasm-ed/web}
# The editor's window layouts and pictures (wxRC, wxRes, EditorRes of the January 2008 drop, which this repo's
# UnrealEd matches), staged under Binaries, where the editor reads them.
DROP=${UT3_EPIC_DROP:-$W/epic-sources/ue3-2008-01-main-3717-utgame/UnrealEngine3}
editor_files() {
  rm -rf "$STAGE/Binaries"; mkdir -p "$STAGE/Binaries"
  for d in wxRC wxRes EditorRes; do cp -r "$DROP/Binaries/$d" "$STAGE/Binaries/$d"; done
  chmod -R u+w "$STAGE/Binaries"
}
OUT=${UT3_BOOT_ROOT:-$FE/serve-web-ut3}
source "$W/env.sh"
export HOME="$W/.native-home"; mkdir -p "$HOME"

PAIRS=${UT3_PAIRS:-$W/run/ut3-retail-linux2/UTGame/GLCache/ProgramPairs.bin}
# The shaders of the known mods' materials (tools/dev/shader-pass.sh): the engine reads it only when a player has a
# map or mod of their own, so a visit without one never fetches it.
SHIPPED_SHADERS=${UT3_SHIPPED_SHADERS:-$W/web-shaders/ShippedShaderCache-PC-D3D-SM3.upk}
DEMOS=${UT3_DEMOS:-$W/bench-demos}
MODE=${1:-}
if [ "$MODE" = auto ]; then
  MODE=assemble
  [ -d "$STAGE/Engine" ] || MODE=stage
  for d in Config Shaders Localization; do diff -rq "$W/engine-ut3/Engine/$d" "$STAGE/Engine/$d" > /dev/null 2>&1 || MODE=stage; done
  [ ! -e "$PAIRS" ] || cmp -s "$PAIRS" "$STAGE/UTGame/GLCache/ShippedPairs.bin" || MODE=stage
  [ ! -e "$SHIPPED_SHADERS" ] || cmp -s "$SHIPPED_SHADERS" "$STAGE/UTGame/CookedPC/ShippedShaderCache-PC-D3D-SM3.upk" || MODE=stage
  # (a stage of before textures were read from their packages again: the files per texture go, the manifests follow)
  [ ! -d "$STAGE/UTGame/SplitMips" ] || { rm -rf "$STAGE/UTGame/SplitMips"; [ "$MODE" = stage ] || MODE=manifest; }
  for f in "$DEMOS"/*.demo; do [ ! -f "$f" ] || cmp -s "$f" "$STAGE/UTGame/Demos/$(basename "$f")" || MODE=stage; done
  [ "$MODE" = stage ] || [ -d "$STAGE/Binaries/wxRC" ] || { editor_files; MODE=manifest; }
  echo "page-assemble: $MODE"
fi

if [ "$MODE" = stage ]; then
  A=$W/ut3-assets; E=$W/engine-ut3
  # What follows from the install alone and takes minutes to make is kept across a restaging: the packages stored
  # with Zstandard (below).
  KEPT=$STAGE.kept; rm -rf "$KEPT"; mkdir -p "$KEPT"
  [ ! -d "$STAGE/UTGame/CookedPC" ] || mv "$STAGE/UTGame/CookedPC" "$KEPT/CookedPC"
  rm -rf "$STAGE"; mkdir -p "$STAGE/Engine" "$STAGE/UTGame/Config"
  # Engine/: ours, real copies (small files the engine may write beside).
  for d in Config Shaders Localization; do cp -r "$E/Engine/$d" "$STAGE/Engine/$d"; done
  editor_files
  # UTGame/Config and Localization: copies of the install's.
  cp "$A"/UTGame/Config/*.ini "$STAGE/UTGame/Config/"; chmod 644 "$STAGE"/UTGame/Config/*.ini
  cp -r "$A/UTGame/Localization" "$STAGE/UTGame/Localization"; chmod -R u+w "$STAGE/UTGame/Localization"
  # UTGame/Movies: the movies as VP9 and Opus in WebM, with their subtitle timings (tools/web/transcode-movies.sh
  # makes them once in <work>/web-movies; hard links). Without them the page plays no movie.
  if [ -d "$W/web-movies" ]; then
    mkdir -p "$STAGE/UTGame/Movies"
    for f in "$W"/web-movies/*.webm; do [ -f "$f" ] && ln "$f" "$STAGE/UTGame/Movies/"; done
    for f in "$W"/web-movies/*.txt; do [ -f "$f" ] && cp "$f" "$STAGE/UTGame/Movies/"; done
  fi
  # UTGame/CookedPC: one hard link per file of the install (never written through), without the Direct3D 10 cache.
  cp -al "$A/UTGame/CookedPC" "$STAGE/UTGame/CookedPC"
  rm -f "$STAGE/UTGame/CookedPC/RefShaderCache-PC-D3D-SM4.upk"
  # The shader pairs play is known to draw with (tools/dev/pairs-census.sh grows the list): the renderer links
  # them while a level loads instead of at their first draw. Under two names: the list a visitor's own play
  # grows and the page keeps for them, and the list that only ever comes from here (a returning visitor's kept
  # list is older than a newer build's).
  [ -e "$PAIRS" ] && { mkdir -p "$STAGE/UTGame/GLCache"; cp "$PAIRS" "$STAGE/UTGame/GLCache/ProgramPairs.bin"; cp "$PAIRS" "$STAGE/UTGame/GLCache/ShippedPairs.bin"; }
  [ -e "$SHIPPED_SHADERS" ] && cp "$SHIPPED_SHADERS" "$STAGE/UTGame/CookedPC/ShippedShaderCache-PC-D3D-SM3.upk"
  if [ -n "${UT3_STAGE_MAPS:-}" ]; then
    mkdir -p "$STAGE/UTGame/CookedPC/CustomMaps"
    for f in "$UT3_STAGE_MAPS"/*; do [ -f "$f" ] && cp "$(readlink -f "$f")" "$STAGE/UTGame/CookedPC/CustomMaps/"; done
  fi
  for f in "$DEMOS"/*.demo; do [ -f "$f" ] && { mkdir -p "$STAGE/UTGame/Demos"; cp "$f" "$STAGE/UTGame/Demos/"; }; done
  # The one package the install lacks: a real copy.
  cp "$(readlink -f "$W/run/ut3-retail-linux/UTGame/CookedPC/OnlineSubsystemPC.u")" "$STAGE/UTGame/CookedPC/OnlineSubsystemPC.u"
  # The packages stored as compressed chunks (maps, script and startup packages, characters) get Zstandard where
  # the install has LZO: a quarter smaller, in the transfer and in what a page keeps. The files become the
  # stage's own; the install's stay as they are.
  python3 "$E/tools/web/recompress-packages.py" "$STAGE/UTGame" --reuse "$KEPT/CookedPC"
  rm -rf "$KEPT"
fi

cd "$FE"
if [ "$MODE" != assemble ]; then
  node packages/glue/bin/generate-manifest.cjs "$STAGE" targets/ut3/file-manifest.json --exclude-from targets/ut3/target.json
  # What each cooked package reads from other files beside it (a map's localized companion): the page fetches
  # those with the package. The packages a map's textures stream from are not among them: the engine asks for
  # each while the game runs (the target's bulk rule).
  node packages/glue/bin/generate-deps.cjs "$STAGE" targets/ut3/file-manifest.json targets/ut3/dependency-manifest.json --rules-from targets/ut3/target.json --quiet
  ( cd packages/glue
    E=../../node_modules/esbuild/bin/esbuild
    node $E src/index.js --bundle --format=iife --global-name=ufrontGlue --outfile=dist/ufront-glue.js
    node $E src/cache-worker-entry.js --bundle --format=iife --outfile=dist/ufront-cache-worker.js
    node $E src/telemetry/inline-entry.js --bundle --format=iife --minify --outfile=dist/ufront-telemetry-inline.js
    node $E src/offline/service-worker.js --bundle --format=iife --outfile=dist/ufront-service-worker.js
    node $E src/portal-inline-entry.js --bundle --format=iife --minify --outfile=dist/ufront-portal-inline.js )
  ( cd packages/frontend && UFRONT_TARGET=ut3 node ../../node_modules/vite/bin/vite.js build && printf ut3 > .ufront-dist-target )
fi
node packages/build/bin/ufront-build.mjs --target ut3 --assets "$STAGE" --engine-artifact "$ARTIFACT" --debug-engine-artifact "$DEBUG_ARTIFACT" --editor-engine-artifact "$EDITOR_ARTIFACT" --skip-build --out "$OUT"
