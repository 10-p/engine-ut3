#!/bin/bash
# Frames of the Linux build's OpenGL renderer, comparable with the Direct3D frames of ab-frames.sh: the game runs
# in Epic's benchmark mode (-benchmark: a fixed time step of 1/30 s; -dumpmovie: every frame saved from the back
# buffer through the renderer's own read-back; -seconds=N), one frame per second is kept as PNG.
#
#   tools/dev/gl-frames.sh <display> <quality 1..5> <game seconds> <url> [switches]
#   AB_EXEC=pin.txt tools/dev/gl-frames.sh :0 5 8 "DM-Deck?SpectatorOnly=1?NumPlay=0" -exec=pin.txt
#   tools/dev/gl-frames.sh :97 1 3 "DM-Deck?NumPlay=6?QuickStart=1" -glcheck
#
# <display> is the X display: :0 is the machine's GPU, :97 the private X server with Mesa's software renderer
# (../bin/xvfb-up.sh), which is slow on the first frame (it compiles the shaders of the view) and rasterizes like
# the Direct3D reference under wine. The tree is ../run/ut3-retail-linux (GL_TREE=<name> for another), set to
# one of the game's five quality buckets by set-quality.py (AB_RES, AB_SET as in ab-frames.sh). The frames go to
# <work>/.cache/ab/gl-<quality>; when ab-frames.sh has frames for the same url and quality (AB_REF=<frame number>
# of them, default the last full second), each kept frame from GL_FROM on (default the same number) is compared
# with it. At the higher buckets textures stream in over the first seconds: compare late frames.
#
# Renderer debugging switches: -glcheck (OpenGL errors, texture read-back checks), -gltrace=N (the first N frames'
# render targets and draw calls; the console's GLTRACE <frames> [<x> <y>] does it later in a run),
# -glsource=<hash> (the GLSL of the shader the trace names so, written to the tree's log folder), -onethread (no
# rendering thread).
set -u
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
D=$1; Q=$2; SECS=$3; URL=$4; shift 4
T=$W/run/${GL_TREE:-ut3-retail-linux}; OUT=$W/.cache/ab/gl-$Q
[ -x "$T/Binaries/UT3" ] || { echo "no Linux run tree $T (tools/dev/mkrun.sh --retail ut3-retail-linux build-native)"; exit 2; }
[ -e "$T/UTGame/Config/UTEngine.ini" ] || { echo "$T: start the game once first (no UTEngine.ini)"; exit 2; }
[ -n "${AB_EXEC:-}" ] && cp "$AB_EXEC" "$T/Binaries/"
python3 "$REPO/tools/dev/set-quality.py" "$T" "$Q" --res "${AB_RES:-1024x768}" ${AB_SET:-} > /dev/null || exit 2
rm -rf "$OUT" "$T/UTGame/ScreenShots" "$T/UTGame/Logs/Launch.log"; mkdir -p "$OUT"
UT3_DISPLAY=$D "$W/bin/capped" 6G $((SECS * 40 + 200)) -- "$W/bin/native-run.sh" "$T" $((SECS * 40 + 180)) "$OUT/run.log" UT3 \
  "$URL" "$@" -windowed -nosound -unattended -nopause -nomoviestartup -benchmark -dumpmovie -seconds=$SECS -forcelogflush > /dev/null 2>&1
echo "exit status $?"
cp "$T/UTGame/Logs/Launch.log" "$OUT/Launch.log" 2>/dev/null
python3 - "$T/UTGame/ScreenShots" "$OUT" <<'PY'
import sys, glob, os
from PIL import Image
frames = sorted(glob.glob(sys.argv[1] + '/MovieFrame*.bmp'))
keep = sorted(set(list(range(29, len(frames), 30)) + ([len(frames) - 1] if frames else [])))
for i in keep: Image.open(frames[i]).convert('RGB').save('%s/frame-%04d.png' % (sys.argv[2], i + 1))
for f in frames: os.remove(f)
print('%d frames dumped, %d kept in %s' % (len(frames), len(keep), sys.argv[2]))
PY
grep -a "OpenGL renderer\|OpenGL error\|glcheck\|Critical\|does not\|cannot be" "$OUT/Launch.log" | cut -c1-200 | awk '!seen[substr($0,1,70)]++' | head -12

# Against the Direct3D frames of ab-frames.sh, when there are any for this url and quality.
REFDIR=$W/.cache/ab/frames-$(echo "$URL" | tr -c 'A-Za-z0-9\n' _)-q$Q
[ -d "$REFDIR/ours" ] || exit 0
REF=${AB_REF:-$(ls "$REFDIR/ours" | grep -o 'frame-[0-9]*0\.png' | tail -1 | tr -dc 0-9)}
FROM=${GL_FROM:-$REF}
for f in "$OUT"/frame-*.png; do
  n=$(basename "$f" .png | tr -dc 0-9); [ "$((10#$n))" -ge "$((10#$FROM))" ] || continue
  for side in ours retail; do
    [ -e "$REFDIR/$side/frame-$REF.png" ] || continue
    printf 'frame %s against %s frame %s: ' "$n" "$( [ $side = ours ] && echo 'our Direct3D build' || echo "retail's exe" )" "$REF"
    python3 "$REPO/tools/dev/imgdiff.py" "$REFDIR/$side/frame-$REF.png" "$f" --out "$OUT/diff-$side-$n.png" --max-bad "${AB_MAX_BAD:-0.5}"
  done
done
exit 0
