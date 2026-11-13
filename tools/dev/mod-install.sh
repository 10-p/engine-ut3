#!/bin/bash
# Installs a mod from the corpus into a run tree the way a player would: its files are linked into the tree's
# user folder (<tree>/User, where the game looks for Published content, inis and localization of mods), or with
# --game into the game folder itself. Config files are copied, everything else is linked; nothing in the corpus is
# touched.
#
#   tools/dev/mod-install.sh <run-tree-name> [--game] <folder that contains UTGame/> ...
#   tools/dev/mod-install.sh ut3-retail ../ut3-mods/mutator-warfareplus
#   tools/dev/mod-install.sh ut3-retail --game "../ut3-mods/cbp3-vol3/UT3 INSTALL DIR" "../ut3-mods/cbp3-vol3/UT3 USER DIR"
#
# --game applies to the next folder only. Run the game with -USERDIR=..\User to make the user folder count:
#   UT3.exe "WAR-Torlan?Mutator=WarfarePlus.UTMutator_WarfarePlus" -USERDIR=..\User
set -eu
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
TREE=$W/run/$1; shift
[ -d "$TREE/UTGame" ] || { echo "no run tree $TREE" >&2; exit 2; }
game=0
for src in "$@"; do
  if [ "$src" = --game ]; then game=1; continue; fi
  src=$(cd "$src" && pwd)
  [ -d "$src/UTGame" ] || { echo "$src has no UTGame folder" >&2; exit 2; }
  if [ $game = 1 ]; then dst=$TREE; else dst=$TREE/User; fi
  n=0
  while IFS= read -r -d '' f; do
    rel=${f#"$src"/}; mkdir -p "$dst/$(dirname "$rel")"
    # never through a link that leaves the tree (a folder linked to the install)
    case "$(realpath "$dst/$(dirname "$rel")")" in "$TREE"/*|"$TREE") ;; *) echo "$dst/$(dirname "$rel") leads outside the run tree: not installing $rel" >&2; exit 3 ;; esac
    case "$rel" in
      UTGame/Config/*) cp -f "$f" "$dst/$rel"; chmod 644 "$dst/$rel" ;;
      *) ln -sf "$f" "$dst/$rel" ;;
    esac
    n=$((n + 1))
  done < <(find "$src/UTGame" -type f -print0)
  echo "$src -> $dst ($n files)"
  game=0
done
