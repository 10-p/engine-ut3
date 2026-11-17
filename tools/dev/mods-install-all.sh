#!/bin/bash
# Installs the whole mod corpus (../ut3-mods, its README) into a run tree as a player following each mod's readme
# would with a game that keeps its user files in its own folder (retail's exe with -nohomedir, ours as it is): into
# <tree>/UTGame/Published/CookedPC and <tree>/UTGame, CBP3 volume 3's game-folder part into <tree>/UTGame too.
# Volumes go in the order they were released, so a later copy of a file replaces an earlier one, as on a player's
# disk. Inis and localization files are copied (the game writes beside them), everything else is linked; nothing in
# the corpus is touched.
#
#   tools/dev/mods-install-all.sh <run-tree-name>
#   tools/dev/mods-install-all.sh retail-mods        (a tree from tools/dev/mkrun.sh --retail-exe)
#   tools/dev/mods-install-all.sh ut3-mods-all-linux (a tree from tools/dev/mkrun.sh --retail ... build-native)
set -eu
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
TREE=$W/run/$1; M=$W/ut3-mods
[ -d "$TREE/UTGame" ] || { echo "no run tree $TREE" >&2; exit 2; }
U=$TREE/UTGame; P=$U/Published/CookedPC

# put <source folder>'s files under <destination folder>, keeping the source's own sub-folders
put() {
  local src=$1 dst=$2 n=0 f rel
  while IFS= read -r -d '' f; do
    rel=${f#"$src"/}
    case "$rel" in *.txt|*.TXT) continue ;; esac
    mkdir -p "$dst/$(dirname "$rel")"
    case "$(realpath "$dst/$(dirname "$rel")")" in
      "$TREE"/*) ;;
      *) echo "$dst/$(dirname "$rel") leads outside the run tree: not installing $rel" >&2; exit 3 ;;
    esac
    case "${rel,,}" in
      *.ini|*.int|*.deu|*.fra|*.ita|*.esn|*.rus|*.pol|*.cze|*.hun|*.jpn|*.kor|*.chn)
        rm -f "$dst/$rel"; cp "$f" "$dst/$rel"; chmod 644 "$dst/$rel" ;;
      *) ln -sfn "$f" "$dst/$rel" ;;
    esac
    n=$((n + 1))
  done < <(find "$src" -type f -print0)
  echo "${src#"$M"/} -> ${dst#"$TREE"/} ($n files)"
}

put "$M/cbp3-vol1" "$P/CustomMaps"
for d in CustomChars CustomMaps Script; do put "$M/cbp3-vol2/$d" "$P/$d"; done
put "$M/cbp3-extra-maps/DM-CBP3-Radiant_Cooked" "$P/CustomMaps"
put "$M/cbp3-extra-maps/DM-CBP3-Maidenlike" "$P/CustomMaps"
put "$M/cbp3-extra-maps/DM-CBP3-Suraj/UTGame" "$U"
put "$M/cbp3-extra-maps/CTF-CBP3-Andhera/UTGame" "$U"
put "$M/cbp3-vol3/UT3 INSTALL DIR/UTGame" "$TREE/UTGame"
put "$M/cbp3-vol3/UT3 USER DIR/UTGame" "$U"
put "$M/cbp3-vol4/UTGame" "$U"
put "$M/cbp3-vol5/UTGame" "$U"
put "$M/jailbreak-beta2/Jailbreak" "$P/Jailbreak"
put "$M/mutator-warfareplus/UTGame" "$U"
put "$M/mutator-excessive/UTGame" "$U"
put "$M/characters-spartan-pack/UT3_Model_Spartan_BONUS/UTGame" "$U"
put "$M/characters-extendedbots-portraits/Unreal Tournament 3/UTGame" "$U"
