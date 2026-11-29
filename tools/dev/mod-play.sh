#!/bin/bash
# Mods at play: every map of the mod corpus as a dedicated server with eight bots for a set time, with the mutator
# UT3NativesTest.PlayCensus logging the play (kills, suicides, objectives, pawns, vehicles, team scores every 10 s),
# on retail's exe (under wine, -nohomedir) or on ours. Jailbreak, Domination, Snowreal and Road Rage maps get their
# game classes (the DOM maps Domination installs into the game's own CookedPC too), The Crucible's DM-Cx maps its
# weapons mutator; three
# more runs play the game-mode and mutator mods on stock maps: WarfarePlus on WAR-Torlan, Excessive Overkill on
# DM-Deck, MultiTeam on DM-CBP3-Rothem. When the mods add characters (the Characters entries of their
# UTCustomChar.ini), Mod-Characters puts one character of each family in DM-Deck as a bot (AddNamedBot, from an exec
# file the run writes into Binaries; a game takes 32 players at most), so every family's materials are loaded: a map's
# run meets only the characters its bots pick. The tree comes from tools/dev/mkrun.sh (--retail-exe, or --retail
# with a Linux build) with tools/dev/mods-install-all.sh, and needs UT3NativesTest.u in UTGame/CookedPC.
#
#   tools/dev/mod-play.sh <run-tree-name> [seconds] [run-name-pattern]
#   tools/dev/mod-play.sh retail-mods 100
#   tools/dev/mod-play.sh ut3-mods-all-linux 100
#
# Logs in <work>/.cache/modplay/<tree>/<run>.log, one line per run in summary.tsv there; tools/dev/mod-play-diff.py
# sets two trees' summaries side by side. A tree with a Linux build runs natively, the others under wine; two trees
# can run at once. MODPLAY_AS=game plays each run as a game without a renderer instead of a dedicated server: a
# game compiles the materials no shader cache has (a server never does), which tools/dev/shader-pass.sh collects.
set -u
shopt -s extglob    # (a run pattern may be an extended one: '@(SR-*|Mod-Characters)')
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
TREE=$W/run/$1; SECS=${2:-100}; PAT=${3:-*}
OUT=$W/.cache/modplay/$1; mkdir -p "$OUT"
[ -f "$TREE/UTGame/CookedPC/UT3NativesTest.u" ] || { echo "no UT3NativesTest.u in $TREE/UTGame/CookedPC"; exit 2; }
BOTS="NumPlay=8?bForceBots=1?QuickStart=1"
AS=${MODPLAY_AS:-server}
C=UT3NativesTest.PlayCensus

chars() { find -L "$TREE/UTGame/Published" -iname UTCustomChar.ini -exec grep -a -h -o 'CharName="[^"]*".*FamilyID="[^"]*"' {} + \
  2>/dev/null | sed 's/^CharName="\([^"]*\)".*FamilyID="\([^"]*\)"$/\2\t\1/' | sort -t "$(printf '\t')" -k1,1 -u | cut -f2; }

runs() {
  { find -L "$TREE/UTGame/Published" -name '*.ut3' -printf '%f\n'
    find -L "$TREE/UTGame/CookedPC" -regex '.*/V?[CD]?DOM-[^/]*\.ut3' -printf '%f\n'; } | sed 's/\.ut3$//' | sort -u | while read -r map; do
    case "$map" in
      JB-*) echo "$map|$map?Game=Jailbreak.Jailbreak?$BOTS?Mutator=$C" ;;
      DOM-*|CDOM-*|DDOM-*|VDOM-*|VDDOM-*) echo "$map|$map?Game=UTDom.Domination?$BOTS?Mutator=$C" ;;
      SR-*) echo "$map|$map?Game=Snowreal.UTSnowreal?$BOTS?Mutator=$C" ;;
      RR-*) echo "$map|$map?Game=CxGame.CXRoadRage?$BOTS?Mutator=$C" ;;
      *-Cx-*) echo "$map|$map?$BOTS?Mutator=CxGame.UTMutator_CrucibleWeaps,$C" ;;
      *) echo "$map|$map?$BOTS?Mutator=$C" ;;
    esac
  done
  echo "WarfarePlus|WAR-Torlan?Game=WarfarePlus.LP_Game_WarfarePlus?$BOTS?Mutator=WarfarePlus.LP_KeyVehicleMutator,WarfarePlus.LP_SuperNodeMutator,WarfarePlus.LP_VehicleExplosionMutator,$C"
  echo "Excessive|DM-Deck?$BOTS?Mutator=Excessive.UTMutator_Excessive,$C"
  echo "MultiTeam|DM-CBP3-Rothem?Game=UTMultiTeamContent.UTMultiTeamGame?$BOTS?Mutator=$C"
  [ -z "$(chars)" ] || echo "Mod-Characters|DM-Deck?NumPlay=1?QuickStart=1?Mutator=$C|-EXEC=modchars.txt"
}

[ "$PAT" = '*' ] && : > "$OUT/summary.tsv"
printf 'run\tgame\tstarted\tcrash\terror\twarn\tscriptwarn\tnone\tkills\tsuicides\tobjectives\tpawns\tvehicles\tteams\n'
chars | sed 's/.*/AddNamedBot "&"/' | tr -d '\r' | sed 's/$/\r/' > "$TREE/Binaries/modchars.txt"
runs | while IFS='|' read -r name url extra; do
  case "$name" in $PAT) ;; *) continue ;; esac
  rm -f "$TREE/UTGame/Logs/Launch.log"
  if [ -x "$TREE/Binaries/UT3" ]; then
    "$W/bin/capped" 4G $((SECS + 60)) -- "$W/bin/native-run.sh" "$TREE" "$SECS" "$OUT/$name.out" UT3 \
      $([ "$AS" = game ] || echo server) "$url" $extra -nullrhi -nosound -unattended -forcelogflush < /dev/null > /dev/null 2>&1
  else
    # (a game lets go of its .com launcher once it is up, unless it benchmarks, and the run would end there: the
    # exe itself, whose log is the same file)
    "$W/bin/capped" 4G $((SECS + 80)) -- "$W/bin/wine-run.sh" "$TREE" "$SECS" "$OUT/$name.out" \
      $([ "$AS" = game ] && echo "UT3.exe $url -nullrhi -seekfreeloading" || echo "UT3.com server $url") \
      $extra -nohomedir -nosound -unattended -forcelogflush < /dev/null > /dev/null 2>&1
  fi
  log=$OUT/$name.log; tr -d '\r' < "$TREE/UTGame/Logs/Launch.log" > "$log" 2>/dev/null || : > "$log"
  game=$(grep -a -m1 '^ScriptLog: PC start' "$log" | awk '{print $5}')
  last=$(grep -a '^ScriptLog: PC [0-9]' "$log" | tail -1)
  field() { echo "$last" | awk -v k="$1" '{for (i = 1; i < NF; i++) if ($i == k) print $(i + 1)}'; }
  printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$name" "${game:--}" \
    "$(grep -a -c 'START MATCH' "$log")" "$(grep -a -c '^Critical: \(appError\|Assertion\)\|Critical error' "$log")" \
    "$(grep -a -c '^Error' "$log")" "$(grep -a -c '^Warning' "$log")" "$(grep -a -c '^ScriptWarning' "$log")" \
    "$(grep -a -c 'Accessed None' "$log")" "$(field kills)" "$(field suicides)" "$(field objectives)" \
    "$(field pawns)" "$(field vehicles)" "$(field teams)" | tee -a "$OUT/summary.tsv"
done
