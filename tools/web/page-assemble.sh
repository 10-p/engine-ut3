#!/bin/bash
# Assembles the UT3 page from the engine's page artifacts (build-wasm-perf/web, build-wasm/web for debugging and
# build-wasm-ed/web, the editor, which the page loads with ?editor=1) and the front end working copy
# (<work>/frontend, branch feat/ut3-target; target data in targets/ut3), without yarn. The game's files are the game
# folder tools/cook.py cooks from the install into <work>/web-assets/ut3 (hard links to what it does not change).
#   page-assemble.sh            file and dependency manifests + glue bundles + Vite app + assemble serve-web-ut3
#   page-assemble.sh stage      first cook the staging asset tree (web-assets/ut3) again
#   page-assemble.sh assemble   only re-assemble (a new engine artifact, nothing else changed)
#   page-assemble.sh manifest   the manifests, bundles and app again, then assemble (the staged files changed)
#   page-assemble.sh auto       what a build needs: cook (only what changed), then the manifests when a file changed,
#                               else re-assemble (tools/dev/build-all.sh ends so)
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
OUT=${UT3_BOOT_ROOT:-$FE/serve-web-ut3}
source "$W/env.sh"
export HOME="$W/.native-home"; mkdir -p "$HOME"

PAIRS=${UT3_PAIRS:-$W/run/ut3-retail-linux2/UTGame/GLCache/ProgramPairs.bin}
# The shaders of the known mods' materials (tools/dev/shader-pass.sh): the engine reads it only when a player has a
# map or mod of their own, so a visit without one never fetches it.
SHIPPED_SHADERS=${UT3_SHIPPED_SHADERS:-$W/web-shaders/ShippedShaderCache-PC-D3D-SM3.upk}
DEMOS=${UT3_DEMOS:-$W/bench-demos}
MODE=${1:-}
# The game's files are a cooked game folder (tools/cook.py, BUILD.md "Cooking the game folder"): links to the
# install's files it does not change, the packages stored with Zstandard, the movies as WebM, this repository's Engine
# and Content folders, and the page's extras. A re-cook redoes only what changed, so "auto" always cooks, and makes
# the manifests again only when a file changed (MANIFEST.sha256). A stage of before the cook (no .cook-files) is
# made again from nothing.
stage() {
  [ ! -d "$STAGE" ] || [ -e "$STAGE/.cook-files" ] || rm -rf "$STAGE"
  OPTS=(--in "$W/ut3-assets" --out "$STAGE" --link)
  [ ! -e "$PAIRS" ] || OPTS+=(--program-pairs "$PAIRS")
  [ ! -e "$SHIPPED_SHADERS" ] || OPTS+=(--shader-cache "$SHIPPED_SHADERS")
  [ ! -d "$DEMOS" ] || OPTS+=(--demos "$DEMOS")
  [ -z "${UT3_STAGE_MAPS:-}" ] || OPTS+=(--custom-maps "$UT3_STAGE_MAPS")
  python3 "$W/engine-ut3/tools/cook.py" "${OPTS[@]}"
}
if [ "$MODE" = auto ]; then
  BEFORE=$(cat "$STAGE/MANIFEST.sha256" 2>/dev/null | sha256sum)
  stage
  if [ "$BEFORE" = "$(sha256sum < "$STAGE/MANIFEST.sha256")" ]; then MODE=assemble; else MODE=manifest; fi
  echo "page-assemble: $MODE"
elif [ "$MODE" = stage ]; then
  stage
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
