#!/bin/bash
# Assembles the UT3 page from the engine's page artifacts (build-wasm-perf/web, build-wasm/web for debugging and
# build-wasm-ed/web, the editor, which the page loads with ?editor=1) and the front end working copy
# (<work>/frontend, branch main; target data in targets/ut3), without yarn. The game's files are staged in
# <work>/web-assets/ut3 as links to the cooked game folder (tools/cook.py's output, <work>/ut3-assets).
#   page-assemble.sh            file and dependency manifests + glue bundles + Vite app + assemble serve-web-ut3
#   page-assemble.sh stage      first stage the asset tree (web-assets/ut3) again
#   page-assemble.sh assemble   only re-assemble (a new engine artifact, nothing else changed)
#   page-assemble.sh manifest   the manifests, bundles and app again, then assemble (the staged files changed)
#   page-assemble.sh auto       what a build needs: restage, then the manifests when a file changed,
#                               else re-assemble (run it after the web builds)
# UT3_STAGE=<folder> and UT3_BOOT_ROOT=<folder> name another staging tree and another assembled root (a test page
# beside the served one); UT3_STAGE_MAPS=<folder> adds that
# folder's files to the stage as custom maps (UTGame/CookedPC/CustomMaps), for a page that has a mod map from its
# first load. Demos in <work>/bench-demos (UT3_DEMOS; tools/dev/demo-record.sh makes them) go to UTGame/Demos: a
# page plays one with the console command "demoplay <name>?timedemo", which ends with the frame rate it ran at.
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
# The shaders of the known mods' materials (tools/dev/shader-pass.sh): the engine reads it only when a player has a map
# or mod of their own, so a visit without one never fetches it. The cooked folder carries one; UT3_SHIPPED_SHADERS
# names another to put in its place.
SHIPPED_SHADERS=${UT3_SHIPPED_SHADERS:-}
DEMOS=${UT3_DEMOS:-$W/bench-demos}
SCRIPT_PATCHES=${UT3_SCRIPT_PATCHES_DIR:-$W/engine-ut3/build-native/ScriptPatches/out}
MODE=${1:-}
# The game's files are the cooked game folder (UT3_ASSETS, default <work>/ut3-assets: tools/cook.py's output,
# read-only), all of it as the front end's target takes it (its mods, quick screenshots and split mips among them;
# target.json's manifestExclude leaves out what is not served): the stage is a tree of links to its files, with this
# repository's Engine and Content folders, the inis and the page's extras as copies. Restaging is links only, so
# "auto" always restages, and makes the manifests again only when a file changed.
GENERATED_INIS=" UTEngine.ini UTGame.ini UTInput.ini UTUI.ini UTCompat.ini UTCustomChar.ini UTMapLists.ini UTVote.ini UTWeapon.ini UTWeb.ini UTEditor.ini UTEditorUserSettings.ini "
stage() {
  A=${UT3_ASSETS:-$W/ut3-assets}
  A=$(readlink -f "$A")
  rm -rf "$STAGE"; mkdir -p "$STAGE"
  cp -rs "$A"/. "$STAGE"/
  # (a shader cache a player's own runs made is theirs)
  rm -f "$STAGE"/UTGame/CookedPC/LocalShaderCache-*
  rm -rf "$STAGE/UTGame/Config"; mkdir -p "$STAGE/UTGame/Config"
  for f in "$A"/UTGame/Config/*.ini; do case "$GENERATED_INIS" in *" $(basename "$f") "*) ;; *) cp -p "$f" "$STAGE/UTGame/Config/" ;; esac; done
  for d in Config Shaders Localization; do rm -rf "$STAGE/Engine/$d"; cp -r "$W/engine-ut3/Engine/$d" "$STAGE/Engine/$d"; done
  # (the repository's Content, which the folder had when it was cooked, as it is now; every copy onto the stage
  # replaces a link, never writes through it)
  ( cd "$W/engine-ut3/Content" && find . -type f ! -name README.md | while read -r f; do
      mkdir -p "$STAGE/$(dirname "$f")"; cp --remove-destination "$f" "$STAGE/$f"; done )
  [ ! -e "$PAIRS" ] || { cp --remove-destination "$PAIRS" "$STAGE/UTGame/GLCache/ProgramPairs.bin"; cp --remove-destination "$PAIRS" "$STAGE/UTGame/GLCache/ShippedPairs.bin"; }
  [ -z "$SHIPPED_SHADERS" ] || cp --remove-destination "$SHIPPED_SHADERS" "$STAGE/UTGame/CookedPC/ShippedShaderCache-PC-D3D-SM3.upk"
  # the script patches the Linux host build made (cmake/UT3Scripts.cmake)
  [ ! -d "$SCRIPT_PATCHES" ] || { rm -rf "$STAGE/UTGame/ScriptPatches"; cp -r "$SCRIPT_PATCHES" "$STAGE/UTGame/ScriptPatches"; }
  for f in "$DEMOS"/*.demo; do [ ! -f "$f" ] || { mkdir -p "$STAGE/UTGame/Demos"; cp --remove-destination "$f" "$STAGE/UTGame/Demos/"; }; done
  if [ -n "${UT3_STAGE_MAPS:-}" ]; then
    mkdir -p "$STAGE/UTGame/CookedPC/CustomMaps"
    for f in "$UT3_STAGE_MAPS"/*; do [ ! -f "$f" ] || cp --remove-destination "$(readlink -f "$f")" "$STAGE/UTGame/CookedPC/CustomMaps/"; done
  fi
}
listing() { [ -d "$STAGE" ] && ( cd "$STAGE" && find -L . -type f -printf '%P %s %T@\n' | sort | sha256sum ); }
if [ "$MODE" = auto ]; then
  BEFORE=$(listing)
  stage
  if [ "$BEFORE" = "$(listing)" ]; then MODE=assemble; else MODE=manifest; fi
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
  # (--allow-unresolved: a few packages import a name no file has; README of the target)
  node packages/glue/bin/generate-deps.cjs "$STAGE" targets/ut3/file-manifest.json targets/ut3/dependency-manifest.json --rules-from targets/ut3/target.json --quiet --allow-unresolved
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
# The guide to the port's features and their commands, readable at <page>/FEATURES.txt.
cp "$W/engine-ut3/docs/FEATURES.md" "$OUT/FEATURES.txt"
