#!/usr/bin/env python3
"""Compare two screenshots of the same view.

    tools/dev/imgdiff.py <a.png> <b.png> [--out diff.png] [--tol 2] [--max-bad 0.1]

Prints the mean absolute channel difference, the largest difference and the percentage of pixels that differ by
more than --tol in any channel. Exit status 1 when that percentage is above --max-bad (percent), 2 on a size
mismatch. --out writes the differing pixels in white on black.
"""
import argparse
import sys

from PIL import Image, ImageChops, ImageStat

ap = argparse.ArgumentParser()
ap.add_argument('a')
ap.add_argument('b')
ap.add_argument('--out')
ap.add_argument('--tol', type=int, default=2)
ap.add_argument('--max-bad', type=float, default=0.1)
args = ap.parse_args()

a = Image.open(args.a).convert('RGB')
b = Image.open(args.b).convert('RGB')
if a.size != b.size:
    print(f'size mismatch: {a.size} vs {b.size}')
    sys.exit(2)
diff = ImageChops.difference(a, b)
worst = diff.convert('L', matrix=None)
r, g, bl = diff.split()
worst = ImageChops.lighter(ImageChops.lighter(r, g), bl)
mask = worst.point(lambda v: 255 if v > args.tol else 0)
bad = 100.0 * ImageStat.Stat(mask).sum[0] / 255.0 / (a.size[0] * a.size[1])
mean = sum(ImageStat.Stat(diff).mean) / 3.0
lit = 100.0 * ImageStat.Stat(a.convert('L').point(lambda v: 255 if v > 8 else 0)).sum[0] / 255.0 / (a.size[0] * a.size[1])
print(f'mean={mean:.3f} max={worst.getextrema()[1]} bad={bad:.3f}% (tol {args.tol}) lit={lit:.1f}%')
if args.out:
    mask.save(args.out)
sys.exit(1 if bad > args.max_bad else 0)
