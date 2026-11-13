#!/bin/bash
# Frame-for-frame A/B against the retail game: both exes run Epic's benchmark mode (-benchmark: a fixed time step
# of 1/30 s; -dumpmovie: every frame saved from the back buffer; -seconds=N: stop after N seconds of game time),
# so frame K is the same moment on both sides and nothing depends on the screen or on when a capture is taken.
#
#   tools/dev/ab-frames.sh <quality 1..5> <game seconds> <url> [switches...]
#   AB_EXEC=pin.txt tools/dev/ab-frames.sh 5 6 "DM-Deck?SpectatorOnly=1?NumPlay=0" -exec=pin.txt
#   UT3_DISPLAY=:0 AB_SET="MaxMultisamples=4" tools/dev/ab-frames.sh 5 6 "DM-Deck?SpectatorOnly=1?NumPlay=0"
#
# Sides: retail's own UT3.exe (run/retail-exe) and our reference build (run/ut3-retail-ref), both set to the given
# quality bucket (AB_SET="Key=Value ..." overrides single settings on both). UT3_DISPLAY=:0 runs on the real
# display and GPU instead of the private X server. Kept per side: one frame per second of game time and the last
# frame, as PNG, in <work>/.cache/ab/frames-<url>-q<quality>/{retail,ours}/; the comparison lists each kept frame.
# Exit status 1 when the last frame differs in more than AB_MAX_BAD percent of pixels (default 0.5).
#
# Our side is the legacy stack, the reference: the Windows client and Direct3D 9 (-windrv -d3d9). AB_OURS names
# another variant of the same exe, whose frames go to a folder of its own beside the others:
#   AB_OURS=sdl-gl    the SDL 2 client with the OpenGL renderer (the exe's default)   -> .../ours-sdl-gl/
#   AB_OURS=sdl-d3d9  the SDL 2 client with Direct3D 9 (-d3d9)                        -> .../ours-sdl-d3d9/
# A variant is compared with retail's frames and, when they are there, with the reference's.
set -u
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
Q=$1; SECS=$2; shift 2
OUT=$W/.cache/ab/frames-$(echo "$1" | tr -c 'A-Za-z0-9\n' _)-q$Q; mkdir -p "$OUT"
export HOME=$W/.wine-home WINEPREFIX=${UT3_WINEPREFIX:-$W/.wine-prefix} WINEDEBUG=-all DISPLAY=${UT3_DISPLAY:-:97}
export WINEDLLOVERRIDES="mscoree,mshtml=;winedbg.exe=d;d3dx9_35,d3dx10_35=n,b"
unset WAYLAND_DISPLAY
[ "$DISPLAY" = ":0" ] || "$W/bin/xvfb-up.sh" "$DISPLAY"

run_side() {  # <side> <run-tree> [extra switches]
  local side=$1 tree=$W/run/$2; shift 2
  [ -n "${AB_EXEC:-}" ] && cp "$AB_EXEC" "$tree/Binaries/"
  [ -e "$tree/UTGame/Config/UTEngine.ini" ] || { echo "$tree: start the game once first (no UTEngine.ini)"; exit 2; }
  python3 "$REPO/tools/dev/set-quality.py" "$tree" "$Q" --res "${AB_RES:-1024x768}" ${AB_SET:-} > /dev/null || exit 2
  rm -rf "$OUT/$side" "$tree/UTGame/ScreenShots"; mkdir -p "$OUT/$side"
  ( cd "$tree/Binaries" && "$W/bin/capped" 6G $((SECS * 40 + 240)) -- wine UT3.exe "${ARGS[@]}" "$@" > "$OUT/$side/run.log" 2>&1 )
  /usr/lib/x86_64-linux-gnu/wine/wineserver -k 2>/dev/null
  cp "$tree/UTGame/Logs/Launch.log" "$OUT/$side/Launch.log" 2>/dev/null
  python3 - "$tree/UTGame/ScreenShots" "$OUT/$side" <<'PY'
import sys, glob, os
from PIL import Image
frames = sorted(glob.glob(sys.argv[1] + '/MovieFrame*.bmp'))
keep = sorted(set(list(range(29, len(frames), 30)) + ([len(frames) - 1] if frames else [])))
for i in keep: Image.open(frames[i]).convert('RGB').save('%s/frame-%04d.png' % (sys.argv[2], i + 1))
for f in frames: os.remove(f)
print('%s: %d frames dumped, %d kept' % (os.path.basename(sys.argv[2]), len(frames), len(keep)))
PY
}

ARGS=("$@" -windowed -nosound -unattended -nopause -nomoviestartup -benchmark -dumpmovie -seconds=$SECS)
[ "${AB_SKIP_RETAIL:-0}" = 1 ] && [ -d "$OUT/retail" ] || run_side retail retail-exe -nohomedir
case "${AB_OURS:-}" in
  "")       OURS=ours;          run_side ours ut3-retail-ref -windrv -d3d9 ;;
  sdl-gl)   OURS=ours-sdl-gl;   run_side $OURS ut3-retail-ref ;;
  sdl-d3d9) OURS=ours-sdl-d3d9; run_side $OURS ut3-retail-ref -d3d9 ;;
  *) echo "AB_OURS: sdl-gl or sdl-d3d9"; exit 2 ;;
esac

rc=0
for f in "$OUT"/retail/frame-*.png; do
  n=$(basename "$f"); [ -e "$OUT/$OURS/$n" ] || { echo "$n: missing on our side"; rc=1; continue; }
  printf '%s against retail: ' "$n"; python3 "$REPO/tools/dev/imgdiff.py" "$f" "$OUT/$OURS/$n" --out "$OUT/diff-$OURS-$n" --max-bad "${AB_MAX_BAD:-0.5}"; last=$?
  if [ "$OURS" != ours ] && [ -e "$OUT/ours/$n" ]; then
    printf '%s against the reference: ' "$n"; python3 "$REPO/tools/dev/imgdiff.py" "$OUT/ours/$n" "$OUT/$OURS/$n" --max-bad "${AB_MAX_BAD:-0.5}"
  fi
done
[ "${last:-1}" = 0 ] && [ $rc = 0 ]
