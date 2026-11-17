#!/bin/bash
# Assembles a page with the web editor (preset wasm-ed) beside the game's served page: the game's page put together
# again with the editor's engine (page-assemble.sh assemble), Epic's window layouts and pictures under Binaries
# (wxRC, wxRes, EditorRes from the January 2008 drop, in <work>/web-assets/ut3-ed), and the game's file manifest
# with those added. The game's staging tree and the front end's own manifests are not changed.
#
#   tools/web/editor-page.sh            -> <work>/frontend/serve-web-ut3-ed
#   UT3_BOOT_ROOT=<work>/frontend/serve-web-ut3-ed UT3_BOOT_OPTS='editor -log' tools/web/page-boot.sh
#
# The page starts the editor when the engine options begin with "editor" and the map field is empty.
set -eu
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO"); FE=$W/frontend
OUT=${UT3_EDITOR_ROOT:-$FE/serve-web-ut3-ed}
STAGE=${UT3_STAGE:-$W/web-assets/ut3}
ED_STAGE=$W/web-assets/ut3-ed
DROP=${UT3_EPIC_DROP:-$W/epic-sources/ue3-2008-01-main-3717-utgame/UnrealEngine3}
[ -e "$REPO/build-wasm-ed/web/SDLLaunch.wasm" ] || { echo "no build-wasm-ed/web: cmake --build build-wasm-ed"; exit 2; }
UT3_ARTIFACT=$REPO/build-wasm-ed/web UT3_DEBUG_ARTIFACT=$REPO/build-wasm-ed/web UT3_BOOT_ROOT=$OUT \
  "$REPO/tools/web/page-assemble.sh" assemble
# The editor's files: Binaries with the drop's files, served from the page's root, and their entries added to the
# game's manifest there.
rm -rf "$ED_STAGE"; mkdir -p "$ED_STAGE/Binaries"
for d in wxRC wxRes EditorRes; do cp -r "$DROP/Binaries/$d" "$ED_STAGE/Binaries/$d"; chmod -R u+w "$ED_STAGE/Binaries/$d"; done
rm -f "$OUT/Binaries"; ln -s "$ED_STAGE/Binaries" "$OUT/Binaries"
( cd "$FE" && node packages/glue/bin/generate-manifest.cjs "$ED_STAGE" "$ED_STAGE.manifest.json" )
python3 - "$OUT/file-manifest.json" "$ED_STAGE.manifest.json" <<'PY'
import json, sys
game, extra = (json.load(open(p)) for p in sys.argv[1:3])
game.update({k: v for k, v in extra.items() if not k.startswith('_')})
json.dump(game, open(sys.argv[1], 'w'), separators=(',', ':'))
PY
echo "editor page in $OUT"
