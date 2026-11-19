#!/bin/bash
# Samples the memory of the headless browser that tools/web/page-boot.sh runs (start it beside a page-boot run): every
# 5 s, per Chromium process type, the proportional set size (anonymous, file, shared memory) from smaps_rollup. The
# cgroup's figure that page-boot prints also counts the file cache of what a page stores, a first visit's packages.
#   tools/web/page-memory.sh <out-file> [seconds]    one line every 5 s; the peak of each process type is the figure
OUT=$1; SECS=${2:-120}; : > "$OUT"
end=$(( $(date +%s) + SECS ))
while [ "$(date +%s)" -lt "$end" ]; do
  root=$(ps -eo pid,args | awk '/chrome-linux64\/chrome/ && /user-data-dir=\/home\/ion\/WorkUT3\/.cache\/web-boot/ && !/--type=/ {print $1; exit}')
  pids=""
  if [ -n "$root" ]; then
    todo="$root"
    while [ -n "$todo" ]; do
      next=""
      for q in $todo; do pids="$pids $q"; next="$next $(pgrep -P "$q" | tr '\n' ' ')"; done
      todo=$(echo $next)
    done
  fi
  declare -A pss anon file shm
  pss=(); anon=(); file=(); shm=()
  for p in $pids; do
    a=$(tr '\0' ' ' < /proc/$p/cmdline 2>/dev/null) || continue
    t=$(echo "$a" | grep -o -- '--type=[a-z-]*' | head -1 | cut -d= -f2); t=${t:-browser}
    case "$a" in *--utility-sub-type=*) t="$t:$(echo "$a" | grep -o -- '--utility-sub-type=[a-zA-Z.]*' | cut -d= -f2 | sed 's/.*\.//')";; esac
    r=$(cat /proc/$p/smaps_rollup 2>/dev/null) || continue
    v() { echo "$r" | awk -v k="$1:" '$1==k {print $2}'; }
    pss[$t]=$(( ${pss[$t]:-0} + $(v Pss) )); anon[$t]=$(( ${anon[$t]:-0} + $(v Pss_Anon) ))
    file[$t]=$(( ${file[$t]:-0} + $(v Pss_File) )); shm[$t]=$(( ${shm[$t]:-0} + $(v Pss_Shmem) ))
  done
  line="$(date +%T)"
  for t in "${!pss[@]}"; do line="$line | $t pss=$(( ${pss[$t]} / 1024 )) anon=$(( ${anon[$t]} / 1024 )) file=$(( ${file[$t]} / 1024 )) shm=$(( ${shm[$t]} / 1024 ))"; done
  echo "$line" >> "$OUT"
  sleep 5
done
