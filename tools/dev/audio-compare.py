#!/usr/bin/env python3
"""Describe one recording, or compare two (audio-capture.sh makes them): 16-bit WAV files of what a build played.

    tools/dev/audio-compare.py a.wav            length, level, when sound starts, level per band
    tools/dev/audio-compare.py a.wav b.wav      the same for both, and how alike they are
    tools/dev/audio-compare.py --tail 25 a.wav b.wav    over the last 25 seconds of each (recordings of a walk end together)

Two runs never start their sounds at the same instant, so b is slid against a until their loudness curves fit
best (50 ms steps), and then compared over the part both have:
  loudness curve   correlation of the two curves (1 = same shape) and the mean difference in dB
  bands            level per octave band, and the difference; a missing filter or reverb shows here
  waveform         the best correlation of the samples themselves over a few seconds, slid finely. Music from
                   the same stream gives close to 1; sounds started by the game at slightly different moments,
                   or random ones, do not, and the first two measures are what counts for them.
Exit status 1 when the loudness curves correlate below --min-curve (default 0.8) or a band differs by more than
--max-band dB (default 6). Standard library only: a comparison takes about a minute.
"""
import sys, wave, array, math, cmath, argparse
from operator import mul

WIN = 0.05                      # seconds per step of the loudness curve
BANDS = [44, 88, 177, 354, 707, 1414, 2828, 5657, 11314, 22050]   # edges of the octave bands around 63 .. 16000 Hz


def load(path, tail=0.0):
    w = wave.open(path)
    if w.getsampwidth() != 2:
        sys.exit('%s: not 16-bit' % path)
    ch, rate = w.getnchannels(), w.getframerate()
    # (a writer that was stopped, not closed, leaves no length in the header: everything after the header is sound)
    raw = open(path, 'rb').read()
    at = raw.find(b'data'); raw = raw[at + 8:] if at >= 0 else raw[44:]
    raw = raw[:len(raw) - len(raw) % (2 * ch)]
    if tail > 0:
        raw = raw[-int(tail * rate) * 2 * ch:]
    a = array.array('h'); a.frombytes(raw)
    mono = array.array('f', (sum(a[i:i + ch]) / (32768.0 * ch) for i in range(0, len(a), ch))) if ch > 1 else array.array('f', (x / 32768.0 for x in a))
    return mono, rate


def curve(mono, rate):
    step = int(rate * WIN)
    return [math.sqrt(sum(map(mul, s, s)) / len(s)) for s in (mono[i:i + step] for i in range(0, len(mono) - step + 1, step))]


def db(x):
    return 20 * math.log10(max(x, 1e-6))


def fft(x):
    n = len(x); j = 0
    for i in range(1, n):
        bit = n >> 1
        while j & bit:
            j ^= bit; bit >>= 1
        j |= bit
        if i < j:
            x[i], x[j] = x[j], x[i]
    size = 2
    while size <= n:
        wstep = cmath.exp(-2j * math.pi / size); half = size // 2
        for start in range(0, n, size):
            wk = 1 + 0j
            for k in range(start, start + half):
                t = x[k + half] * wk; u = x[k]
                x[k] = u + t; x[k + half] = u - t; wk *= wstep
        size *= 2
    return x


def bands(mono, rate, start, seconds):
    """Mean level per octave band over a stretch, from 2048-point spectra (one every 0.2 s)."""
    n = 2048; hann = [0.5 - 0.5 * math.cos(2 * math.pi * i / n) for i in range(n)]
    power = [0.0] * (n // 2); count = 0
    pos = int(start * rate); end = min(len(mono), int((start + seconds) * rate)) - n
    while pos < end:
        spec = fft([complex(mono[pos + i] * hann[i]) for i in range(n)])
        for k in range(n // 2):
            power[k] += spec[k].real * spec[k].real + spec[k].imag * spec[k].imag
        count += 1; pos += int(rate * 0.2)
    out = []
    for lo, hi in zip(BANDS, BANDS[1:]):
        ks = [k for k in range(1, n // 2) if lo <= k * rate / n < hi]
        out.append(10 * math.log10(max(sum(power[k] for k in ks) / max(count, 1) / (n * n / 4), 1e-12)) if ks else float('-inf'))
    return out


def corr(a, b):
    n = min(len(a), len(b))
    if n < 2:
        return 0.0
    a, b = a[:n], b[:n]
    ma, mb = sum(a) / n, sum(b) / n
    sa = math.sqrt(sum((x - ma) ** 2 for x in a)); sb = math.sqrt(sum((x - mb) ** 2 for x in b))
    return sum((x - ma) * (y - mb) for x, y in zip(a, b)) / (sa * sb) if sa > 0 and sb > 0 else 0.0


def describe(name, mono, rate, cv):
    loud = [i for i, v in enumerate(cv) if db(v) > -60]
    onset = loud[0] * WIN if loud else None
    total = math.sqrt(sum(map(mul, mono, mono)) / max(len(mono), 1))
    print('%s: %.1f s, %d Hz, level %.1f dBFS, peak %.1f dBFS, sound from %s' % (
        name, len(mono) / rate, rate, db(total), db(max(max(mono), -min(mono)) if len(mono) else 0), 'never (silent)' if onset is None else '%.2f s' % onset))
    return onset


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('a'); p.add_argument('b', nargs='?')
    p.add_argument('--min-curve', type=float, default=0.8); p.add_argument('--max-band', type=float, default=6.0)
    p.add_argument('--tail', type=float, default=0.0, help='use only the last so many seconds of each recording')
    o = p.parse_args()
    ma, ra = load(o.a, o.tail); ca = curve(ma, ra); oa = describe(o.a, ma, ra, ca)
    if not o.b:
        if oa is not None:
            span = min(20.0, len(ma) / ra - oa)
            print('bands 63..16k Hz (dBFS): ' + ' '.join('%6.1f' % v for v in bands(ma, ra, oa, span)))
        sys.exit(0 if oa is not None else 1)
    mb, rb = load(o.b, o.tail); cb = curve(mb, rb); ob = describe(o.b, mb, rb, cb)
    if oa is None or ob is None or ra != rb:
        print('one side is silent, or the rates differ'); sys.exit(1)

    # slide b against a: the lag (in steps) where the loudness curves fit best, around the difference of the onsets
    guess = round((ob - oa) / WIN); best = (-2.0, guess)
    for lag in range(guess - 60, guess + 61):
        xa = ca[max(0, -lag):]; xb = cb[max(0, lag):]
        n = min(len(xa), len(xb))
        if n > 100:
            c = corr([db(v) for v in xa[:n]], [db(v) for v in xb[:n]])
            if c > best[0]:
                best = (c, lag)
    ccurve, lag = best
    xa = ca[max(0, -lag):]; xb = cb[max(0, lag):]; n = min(len(xa), len(xb))
    first = max(int(oa / WIN) - max(0, -lag), 0)          # compare from where a has sound
    diffs = [db(xb[i]) - db(xa[i]) for i in range(first, n) if db(xa[i]) > -60 or db(xb[i]) > -60]
    mean = sum(diffs) / max(len(diffs), 1); spread = math.sqrt(sum((d - mean) ** 2 for d in diffs) / max(len(diffs), 1))
    print('b starts %.2f s %s a; compared over %.1f s' % (abs(lag) * WIN, 'after' if lag > 0 else 'before', (n - first) * WIN))
    print('loudness curve: correlation %.3f, b is %+.1f dB against a (spread %.1f dB)' % (ccurve, mean, spread))

    ta = oa + 1.0; tb = ta + lag * WIN; span = min(20.0, (n - first) * WIN - 2.0)
    ba = bands(ma, ra, ta, span); bb = bands(mb, rb, tb, span)
    print('bands 63..16k Hz, a (dBFS): ' + ' '.join('%6.1f' % v for v in ba))
    print('bands 63..16k Hz, b - a   : ' + ' '.join('%+6.1f' % (y - x) for x, y in zip(ba, bb)))
    worst = max(abs(y - x) for x, y in zip(ba, bb) if x > -70 or y > -70)

    # the samples themselves: 3 s of a, from 2 s after its onset, at a quarter of the rate, slid over b
    q = 4; r = ra // q
    def quarter(m, t0, secs):
        s = int(t0 * ra); e = min(len(m), int((t0 + secs) * ra)) // q * q
        return [sum(m[i:i + q]) / q for i in range(s - s % q, e, q)]
    ref = quarter(ma, oa + 2.0, 3.0); other = quarter(mb, oa + 2.0 + lag * WIN - 0.3, 3.6)
    wave_best = 0.0
    if len(ref) > r and len(other) > len(ref):
        ea = math.sqrt(sum(map(mul, ref, ref)))
        for s in range(0, len(other) - len(ref)):
            seg = other[s:s + len(ref)]
            eb = math.sqrt(sum(map(mul, seg, seg)))
            if ea > 0 and eb > 0:
                wave_best = max(wave_best, sum(map(mul, ref, seg)) / (ea * eb))
    print('waveform: best correlation %.3f' % wave_best)
    ok = ccurve >= o.min_curve and worst <= o.max_band
    print('alike' if ok else 'DIFFERENT (curve correlation below %.2f or a band off by more than %.0f dB)' % (o.min_curve, o.max_band))
    sys.exit(0 if ok else 1)


if __name__ == '__main__':
    main()
