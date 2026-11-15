#!/usr/bin/env python3
"""Turns the largest image of a Windows icon file into a C array of RGBA bytes, for the window icon of the SDL client.

    ico2c.py <file.ico> <name> > <header>
    ico2c.py Source/Launch/Resources/Envy.ico GUT3Icon > Source/SDL2Drv/Src/SDL2Icon.h

Reads icons whose image is an uncompressed bitmap of 24 or 32 bits with its mask (Epic's are).
"""
import struct, sys

def main():
    data = open(sys.argv[1], 'rb').read(); name = sys.argv[2]
    _, _, count = struct.unpack('<HHH', data[:6])
    best = None
    for i in range(count):
        w, h, _, _, _, _, size, off = struct.unpack('<BBBBHHII', data[6 + 16 * i:22 + 16 * i])
        if best is None or (w or 256) > best[0]: best = (w or 256, h or 256, off)
    w, h, off = best
    hs, bw, bh, _, bpp, comp = struct.unpack('<IiiHHI', data[off:off + 20])
    assert comp == 0 and bpp in (24, 32) and bw == w, 'an uncompressed bitmap of 24 or 32 bits is expected'
    row = (w * bpp // 8 + 3) & ~3; pixels = off + hs; mask = pixels + row * h; mrow = ((w + 31) // 32) * 4
    out = bytearray()
    for y in range(h - 1, -1, -1):                      # bitmaps are stored bottom row first
        for x in range(w):
            p = pixels + y * row + x * (bpp // 8); b, g, r = data[p], data[p + 1], data[p + 2]
            if bpp == 32: a = data[p + 3]
            else: a = 0 if data[mask + y * mrow + x // 8] & (0x80 >> (x & 7)) else 255
            out += bytes((r, g, b, a))
    print(f'// The game\'s icon ({sys.argv[1].split("/")[-1]} of Epic\'s Launch resources), {w}x{h} RGBA: made by tools/dev/ico2c.py.')
    print(f'static const int {name}Size = {w};')
    print(f'static const unsigned char {name}[{len(out)}] =\n{{')
    for i in range(0, len(out), 24): print('\t' + ','.join(str(v) for v in out[i:i + 24]) + ',')
    print('};')

if __name__ == '__main__':
    main()
