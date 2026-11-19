#!/usr/bin/env python3
"""Writes a Windows resource file (.res) holding icons and dialog templates, for the linker: the toolchain has no
resource compiler.

    mkres.py <out.res> [--dialogs <script.rc> <resource.h>] <id> <file.ico> [<id> <file.ico> ...]
    mkres.py build/ut3-icons.res --dialogs Source/Launch/Resources/PCLaunch.rc Source/Launch/Resources/resource.h \
        119 Source/Launch/Resources/Envy.ico 120 Source/Launch/Resources/EnvyEditor.ico

Each icon file becomes one icon group with the number given (Source/Launch/Resources/resource.h has the numbers the
engine asks for) and one icon resource per image in it. The group with the lowest number is the exe's own icon.
With --dialogs, every DIALOGEX template of the script (its STYLE, CAPTION, FONT and PUSHBUTTON, DEFPUSHBUTTON and
LTEXT controls, the forms the engine's script has) becomes a dialog resource, the names numbered by the header.
"""
import re, struct, sys

RT_ICON, RT_DIALOG, RT_GROUP_ICON = 3, 5, 14

# the styles the script names, and what each kind of control adds to them (as the resource compiler adds them)
STYLES = {'DS_SETFONT': 0x40, 'DS_MODALFRAME': 0x80, 'DS_FIXEDSYS': 0x8, 'DS_CENTER': 0x800, 'WS_POPUP': 0x80000000,
          'WS_CAPTION': 0xC00000, 'WS_SYSMENU': 0x80000, 'WS_CHILD': 0x40000000, 'WS_VISIBLE': 0x10000000,
          'WS_TABSTOP': 0x10000, 'WS_GROUP': 0x20000}
CONTROLS = {'PUSHBUTTON': (0x80, 0x0 | 0x10000), 'DEFPUSHBUTTON': (0x80, 0x1 | 0x10000), 'LTEXT': (0x82, 0x0 | 0x20000)}

def utf16z(text):
    return text.encode('utf-16-le') + b'\0\0'

def dialogs(script, header):
    """The DIALOGEX templates of a resource script, as (id, bytes) in the binary form (DLGTEMPLATEEX)."""
    ids = {m.group(1): int(m.group(2)) for m in re.finditer(r'#define\s+(\w+)\s+(\d+)', open(header, encoding='latin-1').read())}
    out = []
    lines = open(script, encoding='latin-1').read().splitlines()
    i = 0
    while i < len(lines):
        m = re.match(r'\s*(\w+)\s+DIALOGEX\s+(-?\d+),\s*(-?\d+),\s*(\d+),\s*(\d+)', lines[i])
        if not m:
            i += 1
            continue
        name, x, y, cx, cy = m.group(1), *map(int, m.groups()[1:])
        style, caption, font, items = 0, '', None, []
        i += 1
        while i < len(lines) and lines[i].strip() != 'BEGIN':
            line = lines[i].strip()
            if line.startswith('STYLE'):
                style = sum(STYLES[s.strip()] for s in line[5:].split('|'))
            elif line.startswith('CAPTION'):
                caption = re.match(r'CAPTION\s+"(.*)"', line).group(1)
            elif line.startswith('FONT'):
                f = re.match(r'FONT\s+(\d+),\s*"(.*)",\s*(\d+),\s*(\d+),\s*(0x[0-9a-fA-F]+|\d+)', line)
                font = (int(f.group(1)), f.group(2), int(f.group(3)), int(f.group(4)), int(f.group(5), 0))
            i += 1
        i += 1
        while i < len(lines) and lines[i].strip() != 'END':
            c = re.match(r'\s*(\w+)\s+"(.*)",\s*(\w+),\s*(-?\d+),\s*(-?\d+),\s*(\d+),\s*(\d+)', lines[i])
            if c:
                kind, text, cid = c.group(1), c.group(2), c.group(3)
                items.append((kind, text, ids.get(cid, int(cid) if cid.isdigit() else 0), *map(int, c.groups()[3:])))
            i += 1
        data = struct.pack('<HHIIIHhhhh', 1, 0xFFFF, 0, 0, style, len(items), x, y, cx, cy)
        data += struct.pack('<HH', 0, 0) + utf16z(caption)
        if style & STYLES['DS_SETFONT'] and font:
            data += struct.pack('<HHBB', font[0], font[2], font[3], font[4]) + utf16z(font[1])
        for kind, text, cid, ix, iy, icx, icy in items:
            data += b'\0' * (-len(data) % 4)
            atom, extra = CONTROLS[kind]
            data += struct.pack('<IIIhhhhI', 0, 0, STYLES['WS_CHILD'] | STYLES['WS_VISIBLE'] | extra, ix, iy, icx, icy, cid)
            data += struct.pack('<HH', 0xFFFF, atom) + utf16z(text) + struct.pack('<H', 0)
        out.append((ids[name], data))
    return out

def entry(kind, name, data, flags=0x1030, language=0x0409):
    header = struct.pack('<HHHH', 0xFFFF, kind, 0xFFFF, name) + struct.pack('<IHHII', 0, flags, language, 0, 0)
    out = struct.pack('<II', len(data), 8 + len(header)) + header + data
    return out + b'\0' * (-len(out) % 4)

def main():
    out = struct.pack('<II', 0, 32) + struct.pack('<HHHH', 0xFFFF, 0, 0xFFFF, 0) + b'\0' * 16
    args = sys.argv[2:]
    if args[:1] == ['--dialogs']:
        for dialog_id, data in dialogs(args[1], args[2]):
            out += entry(RT_DIALOG, dialog_id, data)
        args = args[3:]
    image_id = 1
    for group_id, path in zip(args[0::2], args[1::2]):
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
