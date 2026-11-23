#!/usr/bin/env python3
"""Checks an HDR DUMP of the game (docs/porting/analysis/hdr.md) against the formulas of the encode pass.

  hdrcheck.py <base>            <base>-back.pfm, -preview.pfm, -hdr10.pfm, -scrgb.pfm, -extsrgb.pfm
              [--paper-white 203] [--max 1000] [--gamma 2.2] [--step 7] [--pattern]

The back buffer holds colours encoded with the display's gamma, 1.0 the paper white. For every <step>th pixel the
encoded pictures must be what the formulas give for the back buffer's colour: paper white at its nits, nothing
above the peak, HDR10 as BT.2020 and PQ, scRGB as nits / 80, extended sRGB as the colour up to 1 and sRGB's curve
above. Says how many pixels are above paper white, the brightest in nits, and the largest error of each picture.
With --pattern the dump is of the calibration picture (HDR PATTERN 1), whose encoded pictures do not come from the
back buffer: its boxes' nits are checked instead. Exit status 1 when a picture is off.
"""
import argparse, array, math, sys

def read(path):
    f = open(path, 'rb'); assert f.readline().strip() == b'PF', path
    w, h = map(int, f.readline().split()); scale = float(f.readline())
    a = array.array('f'); a.frombytes(f.read())
    if (scale > 0) != (sys.byteorder == 'big'): a.byteswap()
    return w, h, a      # rows bottom first, three values a pixel

M2020 = ((0.627404, 0.329283, 0.043313), (0.069097, 0.919540, 0.011362), (0.016391, 0.088013, 0.895595))

def pq(nits):
    p = min(max(nits / 10000.0, 0.0), 1.0) ** 0.1593017578125
    return ((0.8359375 + 18.8515625 * p) / (1.0 + 18.6875 * p)) ** 78.84375

def pq_inverse(signal):
    p = max(signal, 0.0) ** (1 / 78.84375)
    return 10000.0 * (max(p - 0.8359375, 0.0) / (18.8515625 - 18.6875 * p)) ** (1 / 0.1593017578125)

def srgb(c):
    return 12.92 * c if c < 0.0031308 else 1.055 * c ** (1 / 2.4) - 0.055

def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('base'); ap.add_argument('--paper-white', type=float, default=203.0)
    ap.add_argument('--max', type=float, default=1000.0); ap.add_argument('--gamma', type=float, default=2.2)
    ap.add_argument('--step', type=int, default=7); ap.add_argument('--pattern', action='store_true')
    args = ap.parse_args()
    pw, peak, g = args.paper_white, max(args.max, args.paper_white), args.gamma
    w, h, back = read(args.base + '-back.pfm')
    pictures = {n: read('%s-%s.pfm' % (args.base, n))[2] for n in ('preview', 'hdr10', 'scrgb', 'extsrgb')}
    bad = False

    if args.pattern:
        # the centre is the inner box (the peak that is set), a little beside it the outer one (the most a signal says)
        def at(name, fx, fy):
            i = (int(h * fy) * w + int(w * fx)) * 3; return pictures[name][i]
        for where, fx, nits in (('inner box', 0.5, peak), ('outer box', 0.5 + 0.18 * h / w, 10000.0)):
            got = {'hdr10': pq_inverse(at('hdr10', fx, 0.5)), 'scrgb': at('scrgb', fx, 0.5) * 80.0}
            for name, value in got.items():
                # (the grey of BT.709 is the grey of BT.2020: the matrix's rows add up to 1)
                ok = abs(value - nits) <= nits * 0.02
                bad |= not ok
                print('%s, %s: %.1f nits, should be %.1f%s' % (where, name, value, nits, '' if ok else '  WRONG'))
        return 1 if bad else 0

    above = 0; brightest = 0.0; errors = dict.fromkeys(pictures, 0.0); count = 0
    for i in range(0, w * h, args.step):
        v = [max(back[i * 3 + c], 0.0) for c in range(3)]
        nits = [min(x ** g * pw, peak) for x in v]
        if max(v) > 1.0005: above += 1
        brightest = max(brightest, max(nits))
        want = {
            'preview': [min((n / pw) ** (1 / g), 1.0) for n in nits],
            'hdr10': [pq(sum(M2020[r][c] * nits[c] for c in range(3))) for r in range(3)],
            'scrgb': [n / 80.0 for n in nits],
            'extsrgb': [srgb(n / pw) if n / pw >= 1.0 else (n / pw) ** (1 / g) for n in nits],
        }
        for name, values in want.items():
            for c in range(3):
                got = pictures[name][i * 3 + c]
                # (half floats: about three decimal digits)
                errors[name] = max(errors[name], abs(got - values[c]) / max(abs(values[c]), 0.05))
        count += 1
    print('%dx%d, %d pixels checked: %d above paper white (%.3f%%), the brightest %.1f nits of %.0f allowed' % (
        w, h, count, above, 100.0 * above / count, brightest, peak))
    for name, e in errors.items():
        ok = e < 0.01
        bad |= not ok
        print('  %-8s largest error %.4f%%%s' % (name, 100 * e, '' if ok else '  WRONG'))
    if brightest > peak * 1.001:
        print('  a pixel is brighter than the peak  WRONG'); bad = True
    return 1 if bad else 0

if __name__ == '__main__':
    sys.exit(main())
