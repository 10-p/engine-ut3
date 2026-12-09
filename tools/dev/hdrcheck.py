#!/usr/bin/env python3
"""Checks an HDR DUMP of the game (docs/porting/analysis/hdr.md) against the formulas of the encode pass.

  hdrcheck.py <base>            <base>-back.pfm, -preview.pfm, -hdr10.pfm, -scrgb.pfm, -extsrgb.pfm
              [--paper-white 203] [--max 1000] [--gamma 2.2] [--step 7]
              [--pattern [--desktop-white N]] [--view <png> [--display-peak N] [--view-step N]]

The back buffer holds colours encoded with the display's gamma, 1.0 the paper white. For every <step>th pixel the
encoded pictures must be what the formulas give for the back buffer's colour: paper white at its nits, nothing
above the peak, HDR10 as BT.2020 and PQ, scRGB as nits / 80, extended sRGB as the colour up to 1 and sRGB's curve
above. Says how many pixels are above paper white, the brightest in nits, and the largest error of each picture.
With --pattern the dump is of the test pattern (HDR PATTERN 1, Source/Engine/Src/UT3HDR.cpp's layout; the
desktop's white where the platform gave one): the gradient's ends and middle, the boxes and the whites are checked
in nits, and the rest of the frame against the back buffer. Exit status 1 when a picture is off.
--view writes the extended sRGB picture as a display whose SDR white is paper white and whose peak is
--display-peak nits would show it: nits clipped at that peak, the peak white, gamma 2.2.
"""
import argparse, array, math, struct, sys, zlib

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

def pattern_layout(w, h, whites):
    """UT3HDR.cpp HDRGetPatternLayout: the gradient, boxes and whites as (x, y, width, height) in pixels, top first."""
    margin, gap, gradient, box, white = 0.8, 0.5, 2.4, 6.0, 2.8
    line = max(h * 0.028, 12.0)
    rows = 2 * margin + 6 + 4 * gap + gradient + box + (white + gap if whites else 0.0)
    pw = min(w * 0.51, line * 34.0); ph = line * rows
    px = w * 0.01 + (w * 0.51 - pw) * 0.5; py = max((h - ph) * 0.5, 0.0)
    inner = pw - 2 * margin * line; tx = px + margin * line
    y = py + margin * line + line
    parts = {'gradient': (tx, y, inner, line * gradient)}
    y += line * gradient + 2 * (line + gap * line)
    parts['box'] = (tx + (inner - line * box) * 0.5, y, line * box, line * box)
    y += line * box + gap * line + line
    if whites:
        y += gap * line
        parts['whites'] = (tx + (inner - line * white * 2) * 0.5, y, line * white * 2, line * white)
    return parts

def write_png(path, w, h, rows):
    """rows: h lists of w (r, g, b) bytes, top first."""
    raw = b''.join(b'\0' + bytes(v for px in row for v in px) for row in rows)
    chunk = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
                           + chunk(b'IDAT', zlib.compress(raw, 6)) + chunk(b'IEND', b''))

def srgb_inverse(c):
    return c / 12.92 if c < 0.04045 else ((c + 0.055) / 1.055) ** 2.4

def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('base'); ap.add_argument('--paper-white', type=float, default=203.0)
    ap.add_argument('--max', type=float, default=1000.0); ap.add_argument('--gamma', type=float, default=2.2)
    ap.add_argument('--step', type=int, default=7); ap.add_argument('--pattern', action='store_true')
    ap.add_argument('--desktop-white', type=float, default=0.0)
    ap.add_argument('--view'); ap.add_argument('--display-peak', type=float, default=1000.0)
    ap.add_argument('--view-step', type=int, default=1)
    args = ap.parse_args()
    pw, peak, g = args.paper_white, max(args.max, args.paper_white), args.gamma
    w, h, back = read(args.base + '-back.pfm')
    pictures = {n: read('%s-%s.pfm' % (args.base, n))[2] for n in ('preview', 'hdr10', 'scrgb', 'extsrgb')}
    bad = False

    if args.view:
        # (the extended sRGB picture's rows are bottom first, as the format has them)
        e = pictures['extsrgb']; rows = []; s = args.view_step
        for y in range(h - 1, -1, -s):
            row = []
            for x in range(0, w, s):
                i = (y * w + x) * 3; px = []
                for c in range(3):
                    v = max(e[i + c], 0.0); l = srgb_inverse(v) if v > 1.0 else v ** g
                    px.append(int(round(255 * (min(l * pw, args.display_peak) / args.display_peak) ** (1 / 2.2))))
                row.append(px)
            rows.append(row)
        write_png(args.view, len(rows[0]), len(rows), rows)
        print('wrote %s: %dx%d as a %g nit display with its SDR white at %g nits shows it' % (args.view, len(rows[0]), len(rows), args.display_peak, pw))

    parts = pattern_layout(w, h, args.desktop_white > 0.0) if args.pattern else {}
    def in_part(x, y):
        # (a pixel is in a part when its centre is, as the encode pass decides)
        return any(px <= x + 0.5 < px + pw_ and py <= y + 0.5 < py + ph for px, py, pw_, ph in parts.values())

    if args.pattern:
        def nits_at(name, fx, fy):
            # fx, fy: fractions of the frame from its top left
            x = min(int(w * fx), w - 1); y = h - 1 - min(int(h * fy), h - 1)
            v = pictures[name][(y * w + x) * 3]
            return pq_inverse(v) if name == 'hdr10' else v * 80.0
        def frac(part, fx, fy):
            px, py, pw_, ph = parts[part]; return (px + pw_ * fx) / w, (py + ph * fy) / h
        middle = pq_inverse((pq(pw) + pq(peak)) / 2)
        checks = [('gradient start', frac('gradient', 0.002, 0.5), pw), ('gradient middle', frac('gradient', 0.5, 0.5), middle),
                  ('gradient end', frac('gradient', 0.998, 0.5), peak), ('inner box', frac('box', 0.5, 0.5), peak),
                  ('outer box', frac('box', 0.1, 0.5), 10000.0)]
        if 'whites' in parts:
            checks += [('paper white', frac('whites', 0.25, 0.5), pw), ('desktop white', frac('whites', 0.75, 0.5), args.desktop_white)]
        for where, (fx, fy), nits in checks:
            for name in ('hdr10', 'scrgb'):
                # (the grey of BT.709 is the grey of BT.2020: the matrix's rows add up to 1)
                value = nits_at(name, fx, fy)
                ok = abs(value - nits) <= nits * 0.02 + 0.5
                bad |= not ok
                print('%s, %s: %.1f nits, should be %.1f%s' % (where, name, value, nits, '' if ok else '  WRONG'))

    above = 0; brightest = 0.0; errors = dict.fromkeys(pictures, 0.0); count = 0
    for i in range(0, w * h, args.step):
        # (the pattern's parts do not come from the back buffer; rows are bottom first)
        if parts and in_part(i % w, h - 1 - i // w):
            continue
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
