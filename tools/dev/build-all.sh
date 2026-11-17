#!/bin/bash
# Builds the presets' trees one after the other and, when both web builds are good, assembles the page again, so
# that the HTTPS server on all interfaces (tools/web/page-serve.sh) serves what was just built.
#
#   tools/dev/build-all.sh                    every preset: Linux, web (shipping, checked and the editor, which the page
#                                             ships beside the game), the Linux editor, Windows (its build has the editor
#                                             in it)
#   tools/dev/build-all.sh build-native ...   only these trees (the page is assembled when a web tree is among them)
#
# One line per tree in <work>/.cache/scratch/build-all.status ("<tree> ok" or "<tree> FAILED"), then "page ok",
# "page FAILED" or "page skipped", then "done"; each tree's output in <work>/.cache/scratch/build-<tree>.log, the
# page's in page-assemble.log. Nothing in Source/ is to be edited while this runs.
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
cd "$REPO" && source "$W/env.sh"
S=$W/.cache/scratch/build-all.status; mkdir -p "$W/.cache/scratch"; : > "$S"
[ $# -gt 0 ] || set -- build-native build-wasm-perf build-wasm build-wasm-ed build-native-ed build-windows-ref build-windows-min
WEB=0; BAD=0
for b in "$@"; do
  case $b in build-wasm|build-wasm-perf|build-wasm-ed) WEB=1;; esac
  if cmake --build "$b" -j 7 > "$W/.cache/scratch/build-$b.log" 2>&1; then echo "$b ok" >> "$S"; else echo "$b FAILED" >> "$S"; BAD=1; fi
done
if [ $WEB = 1 ] && ! grep -q "^build-wasm.* FAILED" "$S"; then
  if "$REPO/tools/web/page-assemble.sh" auto > "$W/.cache/scratch/page-assemble.log" 2>&1; then echo "page ok" >> "$S"; else echo "page FAILED" >> "$S"; BAD=1; fi
else
  echo "page skipped" >> "$S"
fi
echo done >> "$S"
exit $BAD
