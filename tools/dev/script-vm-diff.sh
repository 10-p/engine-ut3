#!/bin/bash
# Script VM differential: runs the test commandlets of retail's UnrealScriptTest.u under retail's UT3.exe and
# under ours, and compares what each one logs.
#
#   tools/dev/script-vm-diff.sh [our-tree] [commandlet...]
#   tools/dev/script-vm-diff.sh ut3-retail
#
# Both sides load the same retail script packages: retail's exe from run/retail-exe (mkrun.sh --retail-exe), ours
# from a retail-mode tree (mkrun.sh --retail, default ut3-retail). The logs are reduced to what the script and
# the commandlet print (times, paths, start-up lines and the lines of parts one side lacks, FaceFX, removed) and kept in <work>/.cache/vmdiff/<commandlet>.
# {retail,ours}.txt. Exit status: the number of commandlets whose output differs.
set -u
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
OURS=${1:-ut3-retail}; shift || true
CMDS=("$@"); [ ${#CMDS[@]} = 0 ] && CMDS=(Test0003_Commandlet Test0005_Commandlet Test0010_Commandlet
  Test0011_Commandlet Test0020_Commandlet Test0021_Commandlet Test0022_Commandlet Test0024_Commandlet TestCommandlet)
OUT=$W/.cache/vmdiff; mkdir -p "$OUT"; bad=0

run_side() {  # <side> <tree> <commandlet> [switches]
  local side=$1 tree=$W/run/$2 cmd=$3; shift 3
  rm -f "$tree/UTGame/Logs/Launch.log"
  "$W/bin/capped" 4G 150 -- "$W/bin/wine-run.sh" "$tree" 120 "$OUT/$cmd.$side.out" UT3.com run \
    "UnrealScriptTest.$cmd" -unattended -nopause -forcelogflush "$@" > /dev/null 2>&1
  # from the commandlet's start to its end, without what differs between any two runs
  tr -d '\r' < "$tree/UTGame/Logs/Launch.log" | sed -n '/Executing Class/,$p' |
    grep -a -v -e 'Execution of commandlet took' -e '^Log: GConfig' -e 'Log file closed' -e 'seconds' \
      -e '^Exit:' -e '^Init:' -e 'memory' -e 'FaceFX' -e 'Loaded shader cache' > "$OUT/$cmd.$side.txt"
}

for cmd in "${CMDS[@]}"; do
  run_side retail retail-exe "$cmd" -nohomedir
  run_side ours "$OURS" "$cmd"
  n=$(diff "$OUT/$cmd.retail.txt" "$OUT/$cmd.ours.txt" | grep -c '^[<>]')
  printf '%-24s retail %4d lines, ours %4d lines, %d differ\n' "$cmd" \
    "$(wc -l < "$OUT/$cmd.retail.txt")" "$(wc -l < "$OUT/$cmd.ours.txt")" "$n"
  [ "$n" = 0 ] || bad=$((bad + 1))
done
exit $bad
