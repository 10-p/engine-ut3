#!/usr/bin/env python3
"""Writes the larger levels of every texture the cooked game streams as one small file per texture.

A cooked package (a map, a startup package, a script package, a character) carries its textures' levels up to
64x64 itself and reads the larger ones from the package the texture came from (Environments/HU_Deck.upk), at
the offsets it recorded. A page fetches whole files, so the first map of a visit pulls some 50 of those packages,
about four times the bytes its textures are in. With the files this tool writes, the engine reads a texture's
levels from

    UTGame/SplitMips/<package, lower case>/<first 8 hex digits of the package's identity><offset, 8 hex digits>.mip

which holds the bytes of the package's file from that offset (the texture's first level stored there) to the end
of its last level, unchanged: a read at an offset of the package becomes a read at that offset less the file's.
The identity is the one the reading package recorded, which is what the engine knows the package by.
UTexture2D::UpdateResource (Source/Engine/Src/Texture2D.cpp) looks for the file when UTGame/SplitMips/SplitMips.txt
exists; a texture without one (a mod's, or a package another file has replaced: its identity differs) is read
from its package as before.

    split-mips.py <game folder holding CookedPC> [<output folder, default <game folder>/SplitMips>]
    split-mips.py web-assets/ut3/UTGame

Nothing is written when SplitMips.txt names the same cooked files (names, sizes, times) as last time.
"""
import hashlib, os, struct, sys, time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools'))
import upk

TEXTURES = ('Texture2D', 'LightMapTexture2D', 'ShadowMapTexture2D')
STORED_APART, UNUSED = 0x01, 0x20


def skip_properties(p, r):
    """Tagged properties up to None (this version: a bool is four bytes outside its size, a struct names its type,
    an enum's byte is the value's name). Returns the bool and enum properties met, by name."""
    seen = {}
    while True:
        name = p.names[r.i()]; r.i()
        if name == 'None': return seen
        kind = p.names[r.i()]; r.i()
        size = r.i(); r.i()
        if kind == 'StructProperty': r.o += 8
        if kind == 'BoolProperty': seen[name] = r.i() != 0
        elif kind == 'ByteProperty' and size == 8: seen[name] = p.names[r.i()]; r.i()
        else: r.o += size


def bulk(r):
    """One bulk data header; steps over data stored here. Returns (flags, size on disk, offset in file)."""
    flags, _, disk, off = r.u(), r.i(), r.i(), r.i()
    if not flags & (STORED_APART | UNUSED): r.o += disk
    return flags, disk, off


def texture_levels(p):
    """Per texture export of p: its top-level export and the (flags, offset, size on disk) of each level."""
    for e in p.exports:
        if p.class_of(e) not in TEXTURES: continue
        top = e
        while top['outer'] > 0: top = p.exports[top['outer'] - 1]
        r = upk.R(p.image, e['off']); r.i()      # NetIndex
        props = skip_properties(p, r)
        bulk(r)                                  # the source art
        levels = []
        for _ in range(r.i()):
            flags, disk, off = bulk(r); r.o += 8  # SizeX, SizeY
            levels.append((flags, off, disk))
        # What the engine streams (UTexture2D::CreateResource): the others never read their package's file.
        streamed = len(levels) > 1 and not props.get('NeverStream') and props.get('LODGroup') != 'TEXTUREGROUP_UI'
        yield e, top, levels, streamed


def apart_runs(p, own):
    """(source package, its identity as p recorded it, levels) of every texture of p with levels in another file."""
    for e, top, levels, streamed in texture_levels(p):
        if not streamed or top is e or not top['eflags'] & upk.EF_ForcedExport or top['name'].lower() == own: continue
        apart = tuple(sorted((off, disk) for flags, off, disk in levels if flags & STORED_APART and not flags & UNUSED))
        if apart: yield top['name'].lower(), top['pkg_guid'], apart


def main():
    game = os.path.abspath(sys.argv[1]); cooked = os.path.join(game, 'CookedPC')
    out = os.path.abspath(sys.argv[2]) if len(sys.argv) > 2 else os.path.join(game, 'SplitMips')
    packages = {}
    for folder, _, names in os.walk(cooked):
        for n in sorted(names):
            if n.lower().endswith(('.upk', '.ut3', '.u')): packages[os.path.join(folder, n)] = None
    stamp = hashlib.sha1()
    for path in sorted(packages):
        st = os.stat(path); stamp.update(f'{os.path.relpath(path, cooked)} {st.st_size} {int(st.st_mtime)}\n'.encode())
    stamp = stamp.hexdigest(); marker = os.path.join(out, 'SplitMips.txt')
    if os.path.exists(marker) and f'cooked files {stamp}' in open(marker).read():
        print('split-mips: up to date'); return
    by_name = {os.path.splitext(os.path.basename(path))[0].lower(): path for path in packages}
    started = time.time(); runs = {}; readers = 0
    for path in sorted(packages):
        with open(path, 'rb') as f: head = f.read(4)
        if head != struct.pack('<I', upk.TAG): continue
        p = upk.Package(path)
        if not p.cooked: continue
        found = 0
        for source, guid, levels in apart_runs(p, os.path.splitext(os.path.basename(path))[0].lower()):
            key = (source, guid, levels[0][0]); runs[key] = tuple(sorted(set(runs.get(key, ()) + levels))); found += 1
        readers += found > 0
    written = total = 0; skipped = []; kept = set(); handles = {}
    for (source, guid, first), levels in sorted(runs.items()):
        path = by_name.get(source)
        if not path: skipped.append((source, first, 'no such package')); continue
        if source not in handles:
            # What the package's file holds: its own textures' levels, by offset and size.
            holds = set()
            for _, _, own_levels, _ in texture_levels(upk.Package(path)):
                holds.update((off, disk) for flags, off, disk in own_levels if not flags & (STORED_APART | UNUSED))
            handles[source] = (open(path, 'rb'), holds)
        f, holds = handles[source]
        # A reader cooked against another build of the package is served only where the file still has each
        # level at the offset the reader recorded (a patched package kept them; anything else stays with it).
        if any(level not in holds for level in levels):
            skipped.append((source, first, 'its file has other bytes there')); continue
        end = max(off + disk for off, disk in levels)
        folder = os.path.join(out, source); os.makedirs(folder, exist_ok=True)
        f.seek(first); data = f.read(end - first)
        name = '%08x%08x.mip' % (struct.unpack('<I', bytes.fromhex(guid)[:4])[0], first)
        target = os.path.join(folder, name)
        if not (os.path.exists(target) and os.path.getsize(target) == len(data)):
            with open(target, 'wb') as g: g.write(data)
        written += 1; total += len(data); kept.add(target)
    for f, _ in handles.values(): f.close()
    # Files of an earlier run that no reader names any more.
    for folder, _, names in os.walk(out):
        for n in names:
            if n.endswith('.mip') and os.path.join(folder, n) not in kept: os.remove(os.path.join(folder, n))
    os.makedirs(out, exist_ok=True)
    with open(marker, 'w') as g:
        g.write('The larger levels of streamed textures, one file per texture (engine-ut3 tools/web/split-mips.py).\n'
                f'textures {written}, bytes {total}, from {len(handles)} packages, read by {readers} cooked packages\n'
                f'cooked files {stamp}\n')
    print(f'split-mips: {written} textures, {total / 1048576:.0f} MB, from {len(handles)} packages, read by {readers} '
          f'cooked packages; {len(skipped)} left to their packages; {time.time() - started:.0f} s')
    for source, first, why in skipped: print(f'   left: {source} at {first}: {why}')


main()
