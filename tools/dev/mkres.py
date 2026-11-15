#!/usr/bin/env python3
"""Writes a Windows resource file (.res) holding icons, for the linker: the toolchain has no resource compiler.

    mkres.py <out.res> <id> <file.ico> [<id> <file.ico> ...]
    mkres.py build/ut3-icons.res 119 Source/Launch/Resources/Envy.ico 120 Source/Launch/Resources/EnvyEditor.ico

Each icon file becomes one icon group with the number given (Source/Launch/Resources/resource.h has the numbers the
engine asks for) and one icon resource per image in it. The group with the lowest number is the exe's own icon.
"""
import struct, sys

RT_ICON, RT_GROUP_ICON = 3, 14

def entry(kind, name, data, flags=0x1030, language=0x0409):
    header = struct.pack('<HHHH', 0xFFFF, kind, 0xFFFF, name) + struct.pack('<IHHII', 0, flags, language, 0, 0)
    out = struct.pack('<II', len(data), 8 + len(header)) + header + data
    return out + b'\0' * (-len(out) % 4)

def main():
    out = struct.pack('<II', 0, 32) + struct.pack('<HHHH', 0xFFFF, 0, 0xFFFF, 0) + b'\0' * 16
    image_id = 1
    for group_id, path in zip(sys.argv[2::2], sys.argv[3::2]):
        data = open(path, 'rb').read()
        _, _, count = struct.unpack('<HHH', data[:6])
        group = struct.pack('<HHH', 0, 1, count)
        for i in range(count):
            w, h, colors, _, planes, bits, size, off = struct.unpack('<BBBBHHII', data[6 + 16 * i:22 + 16 * i])
            image = data[off:off + size]
            if planes == 0 or bits == 0:        # the directory may leave them out: the bitmap's own header has them
                planes, bits = struct.unpack('<HH', image[12:16])
            group += struct.pack('<BBBBHHIH', w, h, colors, 0, planes, bits, size, image_id)
            out += entry(RT_ICON, image_id, image, flags=0x1010)
            image_id += 1
        out += entry(RT_GROUP_ICON, int(group_id), group)
    open(sys.argv[1], 'wb').write(out)

if __name__ == '__main__':
    main()
