#!/bin/bash
# A frame rate comparison of web builds: each engine folder (a build tree's "web") runs the same two scenes in the
# headless browser with frames as fast as they come (no display pacing), and one line per engine and scene says
# what the engine's FPS log lines gave: the median of the intervals' frame rates and of their average frame times.
#
#   tools/web/page-bench.sh <name>=<web folder>...
#   tools/web/page-bench.sh base=build-wasm-perf/web simd=../.cache/wt-ab/build-simd/web
#
# Scenes on DM-Deck at 1280x720: "view" (a spectator put at one place, BENCH_VIEW, nobody playing: drawing alone) and "match"
# (eight bots, the player standing among them, unhurt). BENCH_SECONDS (default 40) is how long each is measured
# after 25 s of settling; BENCH_SCENES picks scenes ("view match"); BENCH_REPEAT (default 1) runs each that often.
# BENCH_OPTS adds engine switches (-SIMPLEGLRENDERER: the simple renderer; name the engine after it) and
# BENCH_VIEWPORT is the picture's size (default 1280x720).
# Results and logs: <work>/.cache/web-bench/<name>-<scene>-<n>.
set -u
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
SECS=${BENCH_SECONDS:-40}; SCENES=${BENCH_SCENES:-view match}; REPEAT=${BENCH_REPEAT:-1}
for n in $(seq 1 "$REPEAT"); do for scene in $SCENES; do for arg in "$@"; do
  name=${arg%%=*}; dir=$(cd "${arg#*=}" && pwd) || exit 2
  case $scene in
    view)  travel='SpectatorOnly=1?NumPlay=0'; steps="exec BugItGo ${BENCH_VIEW:-64 -768 -300 0 0 0};wait $((SECS + 7))";;
    match) travel='NumPlay=8?QuickStart=1'; steps="exec God;wait $((SECS + 2))";;
  esac
  out=$W/.cache/web-bench/$name-$scene-$n
  UT3_BOOT_ENGINE=$dir UT3_BOOT_CHROME_ARGS='--disable-gpu-vsync --disable-frame-rate-limit' UT3_BOOT_MAP=DM-Deck UT3_BOOT_TRAVEL=$travel \
    UT3_BOOT_OPTS="-nosound -unattended -log -ini:Engine:[Engine.GameEngine]:FpsLogSeconds=5 ${BENCH_OPTS:-}" UT3_BOOT_VIEWPORT=${BENCH_VIEWPORT:-1280x720} \
    UT3_BOOT_AFTER=25 UT3_BOOT_SECS=420 UT3_BOOT_STEPS=$steps UT3_BOOT_OUT=$out "$REPO/tools/web/page-boot.sh" > "$out.out" 2>&1
  python3 - "$name" "$scene" "$n" "$out" "$SECS" <<'PY'
import sys, glob, re, statistics
name, scene, n, out, secs = sys.argv[1:6]
logs = sorted(glob.glob(out + '/boot-*.log'))
rows = []
world = None
for line in open(logs[-1], errors='replace') if logs else []:
    m = re.match(r'\+([\d.]+)s ', line)
    if not m: continue
    t = float(m.group(1))
    if 'Bringing World' in line: world = t
    f = re.search(r'FPS: [\d.]+ s \d+ frames ([\d.]+) fps; frame ms avg ([\d.]+) min [\d.]+ max ([\d.]+) p99 ([\d.]+)', line)
    if f and world is not None and t > world + 31:
        rows.append(tuple(float(x) for x in f.groups()))
rows = rows[:max(1, int(float(secs) / 5))]
if not rows:
    print('%-10s %-6s %s: no frame rate lines' % (name, scene, n))
else:
    print('%-10s %-6s %s: %6.1f fps (median of %d intervals; %.1f to %.1f), frame %.2f ms, p99 %.1f ms, longest %.0f ms' % (
        name, scene, n, statistics.median(r[0] for r in rows), len(rows), min(r[0] for r in rows), max(r[0] for r in rows),
        statistics.median(r[1] for r in rows), statistics.median(r[3] for r in rows), max(r[2] for r in rows)))
PY
done; done; done
