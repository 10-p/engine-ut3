#!/usr/bin/env python3
"""cooksplitmips.py: the larger levels of every streamed texture of cooked game folders, one file per texture, for
the page (run after tools/cook.py, on its output).

  cooksplitmips.py --in <cooked game folder> [--in <another cook's output>]... --out <dir> [--jobs N] [--dry-run]

A cooked package (a map, a script, startup or character package, a mod's map) carries its textures up to 64x64 and
reads their larger levels from the package each texture came from (Environments/HU_Deck.upk), at the offsets it
recorded. A page keeps whole files, and those levels are a fraction of their packages: the engine of the page
(UTexture2D::CreateResource, FindSplitMipFile) reads a texture's levels from

    UTGame/SplitMips/<package, lower case>/<first 8 hex digits of its identity><offset, 8 hex digits>.mip

where the folder has one: the bytes of the package's file from that offset (the texture's first level stored there)
to the end of its last level, unchanged, so a read at an offset of the package is a read at that offset less the
file's. The identity is the one the reading package recorded, which is what the engine knows the package by. The
file is fetched in the background only, like the package it stands for; other platforms read the packages.

Input: one or more cook outputs (cook.py --out), each holding UTGame/CookedPC and UTGame/Published/CookedPC (mods'
packages, stored with Zstandard by the cook) or either; they are only read. A package of a later --in replaces one
at the same place in an earlier one. Every cooked package is a reader; the package a texture came from is found by its
name, the one whose identity the reader recorded first. A reader cooked against another build of a package (whose
file has other bytes at the recorded offsets) is left to read the package, as is a texture whose package is not
there.

Output: <out>/UTGame/SplitMips/... (each file with its package's modification time), <out>/UTGame/SplitMips/
SplitMips.txt (the engine's sign that the folder is there: the format, the counts and a digest of the input), and
<out>/COOK.txt and MANIFEST.sha256, as cook.py writes them for its own output. The same input gives the same output,
byte for byte and time for time: a run writes only files that differ and removes the ones no reader names any more.

  --jobs N      packages read at once, each on one processor (default: the processors less one)
  --dry-run     read and report, write nothing

Standalone: Python 3.8 or newer with Zstandard (Python 3.14 and newer have it; older ones: pip install zstandard) and
cookpackages.py beside this script (its LZO and Zstandard decoders).
"""
import argparse
import concurrent.futures
import hashlib
import os
import shutil
import struct
import subprocess
import sys
import time
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import cookpackages  # noqa: E402

FORMAT = 'split-mips 1: the package bytes from the first level stored apart to the end of the last'
TAG = cookpackages.TAG
COMPRESS_ZLIB, COMPRESS_LZO, COMPRESS_ZSTD = 1, 2, 16
EF_FORCED_EXPORT = 1
PKG_COOKED = 0x8
BULK_STORED_APART, BULK_UNUSED = 0x01, 0x20
TEXTURES = ('Texture2D', 'LightMapTexture2D', 'ShadowMapTexture2D')
PACKAGE_EXTENSIONS = ('.upk', '.ut3', '.u')
COOKED_FOLDERS = (os.path.join('UTGame', 'CookedPC'), os.path.join('UTGame', 'Published', 'CookedPC'))
SPLIT_FOLDER = os.path.join('UTGame', 'SplitMips')


# ------------------------------------------------------------------------------------------------------------
# Reading a package
# ------------------------------------------------------------------------------------------------------------

class R:
    def __init__(self, data, at=0):
        self.d, self.o = data, at

    def i(self):
        v, = struct.unpack_from('<i', self.d, self.o)
        self.o += 4
        return v

    def u(self):
        v, = struct.unpack_from('<I', self.d, self.o)
        self.o += 4
        return v

    def raw(self, n):
        v = self.d[self.o:self.o + n]
        self.o += n
        return v

    def fstring(self):
        n = self.i()
        if n >= 0:
            return self.raw(n).rstrip(b'\0').decode('latin1')
        return self.raw(-2 * n).decode('utf-16le').rstrip('\0')


_decoders = {}


def decompress(raw, size, compression):
    if compression & COMPRESS_ZSTD:
        if 'zstd' not in _decoders:
            binding = cookpackages.zstd_binding()
            if not binding:
                raise RuntimeError('no Zstandard decoder (Python 3.14 or pip install zstandard)')
            _decoders['zstd'] = binding[2]
        out = _decoders['zstd'](raw)
    elif compression & COMPRESS_LZO:
        if 'lzo' not in _decoders:
            _decoders['lzo'] = cookpackages.lzo_decoder()[1]
        out = _decoders['lzo'](raw, size)
    elif compression & COMPRESS_ZLIB:
        out = zlib.decompress(raw)
    else:
        raise ValueError('compression %d' % compression)
    if len(out) != size:
        raise ValueError('a block gave %d bytes of %d' % (len(out), size))
    return out


class Package:
    """Summary, names and exports of a UE3 package of the UT3 era; `image` is the package once loaded."""

    def __init__(self, path):
        with open(path, 'rb') as f:
            data = f.read()
        r = R(data)
        if len(data) < 12 or r.u() != TAG:
            raise ValueError('not a package')
        v = r.u()
        self.version = v & 0xFFFF
        if not 491 <= self.version <= 542:
            raise ValueError('package version %d' % self.version)
        r.i()                                           # total header size
        r.fstring()                                     # folder
        self.flags = r.u()
        name_count, name_off, export_count, export_off, import_count, import_off = struct.unpack_from('<6i', data, r.o)
        r.o += 24
        r.i()                                           # depends offset
        self.guid = r.raw(16)
        generations = r.i()
        if not 0 <= generations < 100000:
            raise ValueError('bad generation count')
        r.o += 12 * generations
        r.i()                                           # engine version
        r.i()                                           # cooker version
        compression = r.u()
        chunks = [(r.i(), r.i(), r.i(), r.i()) for _ in range(r.i())]
        self.chunked = bool(chunks)
        self.image = self.unpack(data, chunks, compression) if chunks else data
        t = R(self.image, name_off)
        self.names = []
        for _ in range(name_count):
            self.names.append(t.fstring())
            t.o += 8

        def fname():
            index, number = t.i(), t.i()
            name = self.names[index] if 0 <= index < len(self.names) else ''
            return name if number <= 0 else '%s_%d' % (name, number - 1)
        t.o = import_off
        self.imports = []
        for _ in range(import_count):
            fname()
            fname()
            t.i()
            self.imports.append(fname())
        t.o = export_off
        self.exports = []
        for _ in range(export_count):
            e = {'cls': t.i()}
            t.i()                                       # super
            e['outer'] = t.i()
            e['name'] = fname()
            t.i()                                       # archetype
            t.o += 8                                    # object flags
            e['size'] = t.i()
            e['off'] = t.i()
            components = t.i()
            t.o += 12 * components                      # component map
            e['eflags'] = t.u()
            generations = t.i()
            t.o += 4 * generations                      # net objects per generation
            e['guid'] = t.raw(16)
            t.u()                                       # package flags
            self.exports.append(e)

    @staticmethod
    def unpack(data, chunks, compression):
        total = max(u + n for u, n, _, _ in chunks)
        image = bytearray(total)
        image[:chunks[0][0]] = data[:chunks[0][0]]
        for at, _, offset, _ in chunks:
            r = R(data, offset)
            if r.u() != TAG:
                raise ValueError('a chunk without its tag')
            block = r.i()
            r.i()
            size = r.i()
            if block <= 0:
                raise ValueError('a chunk with no block size')
            sizes = [(r.i(), r.i()) for _ in range((size + block - 1) // block)]
            for stored, length in sizes:
                image[at:at + length] = decompress(r.raw(stored), length, compression)
                at += length
        return bytes(image)

    cooked = property(lambda self: bool(self.flags & PKG_COOKED))

    def class_of(self, e):
        c = e['cls']
        if c > 0:
            return self.exports[c - 1]['name']
        if c < 0:
            return self.imports[-c - 1]
        return 'Class'


def skip_properties(p, r):
    """Tagged properties up to None: a bool is four bytes its size does not count, a struct names its type, an enum's
    byte is the value's name. Returns the bool and enum properties met, by name."""
    seen = {}
    while True:
        name = p.names[r.i()]
        r.i()
        if name == 'None':
            return seen
        kind = p.names[r.i()]
        r.i()
        size = r.i()
        r.i()                                           # array index
        if kind == 'StructProperty':
            r.o += 8
        if kind == 'BoolProperty':
            seen[name] = r.i() != 0
        elif kind == 'ByteProperty' and size == 8:
            seen[name] = p.names[r.i()]
            r.i()
        else:
            r.o += size


def bulk(r):
    """One bulk data header, stepping over data stored in place: (flags, size on disk, offset in the file)."""
    flags, _, disk, offset = r.u(), r.i(), r.i(), r.i()
    if not flags & (BULK_STORED_APART | BULK_UNUSED):
        r.o += disk
    return flags, disk, offset


def texture_levels(p):
    """Per texture export: the export, its top-level export, its levels (flags, offset, size on disk) and whether the
    engine streams it (UTexture2D::CreateResource: more than one level, neither NeverStream nor of the UI group)."""
    for e in p.exports:
        if p.class_of(e) not in TEXTURES:
            continue
        top = e
        while top['outer'] > 0:
            top = p.exports[top['outer'] - 1]
        r = R(p.image, e['off'])
        r.i()                                           # net index
        props = skip_properties(p, r)
        bulk(r)                                         # the source art
        levels = []
        count = r.i()
        if not 0 <= count <= 64:
            raise ValueError('%s: %d levels' % (e['name'], count))
        for _ in range(count):
            flags, disk, offset = bulk(r)
            r.o += 8                                    # size in texels
            levels.append((flags, offset, disk))
        streamed = len(levels) > 1 and not props.get('NeverStream') and props.get('LODGroup') != 'TEXTUREGROUP_UI'
        yield e, top, levels, streamed


def read_runs(path):
    """What one cooked package reads from other packages' files: [(source name, its identity as recorded, levels)],
    levels a sorted tuple of (offset, size on disk). (path, runs, error)."""
    try:
        p = Package(path)
        if not p.cooked:
            return path, [], None
        own = os.path.splitext(os.path.basename(path))[0].lower()
        runs = []
        for e, top, levels, streamed in texture_levels(p):
            if not streamed or top is e or not top['eflags'] & EF_FORCED_EXPORT or top['name'].lower() == own:
                continue
            apart = tuple(sorted((off, disk) for flags, off, disk in levels
                                 if flags & BULK_STORED_APART and not flags & BULK_UNUSED))
            if apart:
                runs.append((top['name'].lower(), top['guid'], apart))
        return path, runs, None
    except (ValueError, struct.error, IndexError, KeyError, RuntimeError) as ex:
        return path, [], str(ex)


def read_holds(path):
    """The levels a package's file holds for its own textures: {(offset, size on disk)}, or None when the package is
    stored as compressed chunks (its file offsets are no level's). (path, holds, error)."""
    try:
        p = Package(path)
        if p.chunked:
            return path, None, None
        holds = set()
        for _, _, levels, _ in texture_levels(p):
            holds.update((off, disk) for flags, off, disk in levels if not flags & (BULK_STORED_APART | BULK_UNUSED))
        return path, holds, None
    except (ValueError, struct.error, IndexError, KeyError, RuntimeError) as ex:
        return path, None, str(ex)


def package_guid(path):
    """A package's identity (16 bytes) from its summary, or None."""
    try:
        with open(path, 'rb') as f:
            head = f.read(4096)
        r = R(head)
        if r.u() != TAG:
            return None
        r.u()
        r.i()
        r.fstring()
        r.o += 4 + 24 + 4
        return r.raw(16)
    except (struct.error, UnicodeDecodeError):
        return None


# ------------------------------------------------------------------------------------------------------------
# The run
# ------------------------------------------------------------------------------------------------------------

def find_packages(inputs):
    """{relative path: absolute path} of every package of the inputs' cooked folders, a later input's over an
    earlier one's."""
    found = {}
    for top in inputs:
        for folder in COOKED_FOLDERS:
            base = os.path.join(top, folder)
            for dirpath, dirnames, names in os.walk(base):
                dirnames.sort()
                for n in sorted(names):
                    if n.lower().endswith(PACKAGE_EXTENSIONS):
                        full = os.path.join(dirpath, n)
                        found[os.path.relpath(full, top)] = full
    return found


def input_digest(packages):
    h = hashlib.sha256(FORMAT.encode() + b'\n')
    for rel in sorted(packages):
        st = os.stat(packages[rel])
        h.update(('%s %d %d\n' % (rel.replace(os.sep, '/'), st.st_size, int(st.st_mtime))).encode())
    return h.hexdigest()


def tool_version():
    if os.path.exists(os.path.join(REPO, '.git')) and shutil.which('git'):
        r = subprocess.run(['git', '-C', REPO, 'describe', '--tags', '--always', '--dirty'], stdout=subprocess.PIPE,
                           stderr=subprocess.DEVNULL)
        if r.returncode == 0:
            return 'engine-ut3 ' + r.stdout.decode().strip()
    return 'engine-ut3 (no git)'


def sha256(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            h.update(block)
    return h.hexdigest()


def write_file(target, source, first, end, mtime):
    """The texture's file: the source's bytes [first, end), with the source's modification time. Returns True when it
    was written (False: the file there already is that)."""
    size = end - first
    try:
        st = os.stat(target)
        if st.st_size == size and int(st.st_mtime) == mtime:
            return False
    except FileNotFoundError:
        pass
    with open(source, 'rb') as f:
        f.seek(first)
        data = f.read(size)
    if len(data) != size:
        raise ValueError('%s ends before %d' % (source, end))
    os.makedirs(os.path.dirname(target), exist_ok=True)
    with open(target + '.part', 'wb') as g:
        g.write(data)
    os.utime(target + '.part', (mtime, mtime))
    os.replace(target + '.part', target)
    return True


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('--in', dest='inputs', action='append', required=True, help='a cook output (repeatable)')
    ap.add_argument('--out', required=True)
    ap.add_argument('--jobs', type=int, default=max(1, (os.cpu_count() or 2) - 1))
    ap.add_argument('--dry-run', action='store_true')
    args = ap.parse_args()
    inputs = [os.path.abspath(i) for i in args.inputs]
    out = os.path.abspath(args.out)
    for i in inputs:
        if not os.path.isdir(os.path.join(i, 'UTGame')):
            sys.exit('cooksplitmips.py: %s has no UTGame folder: give cook outputs' % i)
        if out == i or out.startswith(i + os.sep):
            sys.exit('cooksplitmips.py: the output must not be inside an input (%s)' % i)
    started = time.time()
    packages = find_packages(inputs)
    digest = input_digest(packages)
    print('cooksplitmips: %d packages in %d inputs' % (len(packages), len(inputs)), flush=True)

    # 1. What every cooked package reads from other files.
    runs, readers, errors = {}, 0, []
    with concurrent.futures.ProcessPoolExecutor(max_workers=args.jobs) as pool:
        for path, found, error in pool.map(read_runs, [packages[r] for r in sorted(packages)], chunksize=4):
            if error:
                errors.append((path, error))
            readers += bool(found)
            for source, guid, levels in found:
                key = (source, guid, levels[0][0])
                runs[key] = tuple(sorted(set(runs.get(key, ()) + levels)))
    print('  %d textures read by %d cooked packages (%.0f s)' % (len(runs), readers, time.time() - started), flush=True)

    # 2. The package each comes from: by name, the one with the recorded identity first.
    by_name = {}
    for rel in sorted(packages):
        by_name.setdefault(os.path.splitext(os.path.basename(rel))[0].lower(), []).append(packages[rel])
    guids = {}

    def source_of(name, guid):
        candidates = by_name.get(name, [])
        for path in candidates:
            if path not in guids:
                guids[path] = package_guid(path)
            if guids[path] == guid:
                return path
        return candidates[0] if candidates else None
    wanted = {}
    for (name, guid, first) in sorted(runs):
        path = source_of(name, guid)
        wanted[(name, guid, first)] = path
    holds = {}
    sources = sorted({p for p in wanted.values() if p})
    with concurrent.futures.ProcessPoolExecutor(max_workers=args.jobs) as pool:
        for path, held, error in pool.map(read_holds, sources, chunksize=2):
            if error:
                errors.append((path, error))
            holds[path] = held

    # 3. The files.
    jobs, skipped = [], []
    for key in sorted(runs):
        name, guid, first = key
        levels = runs[key]
        path = wanted[key]
        if not path:
            skipped.append((name, first, 'no such package'))
            continue
        held = holds.get(path)
        if held is None:
            skipped.append((name, first, 'its package is stored compressed or unreadable'))
            continue
        # A reader cooked against another build of the package is served only where the file still has each level
        # at the offset the reader recorded; anything else stays with the package.
        if any(level not in held for level in levels):
            skipped.append((name, first, 'its file has other bytes there'))
            continue
        guid_a, = struct.unpack_from('<I', guid, 0)
        target = os.path.join(out, SPLIT_FOLDER, name, '%08x%08x.mip' % (guid_a, first))
        end = max(off + disk for off, disk in levels)
        jobs.append((target, path, first, end, int(os.stat(path).st_mtime)))
    total = sum(end - first for _, _, first, end, _ in jobs)
    in_packages = sum(os.path.getsize(p) for p in sources if holds.get(p) is not None)
    summary = ('%d textures, %d bytes, from %d packages of %d bytes, read by %d cooked packages; %d left to their '
               'packages' % (len(jobs), total, len({j[1] for j in jobs}), in_packages, readers, len(skipped)))
    print('  ' + summary, flush=True)
    if args.dry_run:
        for path, error in errors:
            print('   unreadable: %s: %s' % (path, error))
        return 0

    written = 0
    kept = set()
    for target, source, first, end, mtime in jobs:
        written += write_file(target, source, first, end, mtime)
        kept.add(target)
    split_root = os.path.join(out, SPLIT_FOLDER)
    for dirpath, dirnames, names in os.walk(split_root, topdown=False):
        for n in names:
            full = os.path.join(dirpath, n)
            if (n.endswith('.mip') or n.endswith('.part')) and full not in kept:
                os.remove(full)
        if dirpath != split_root and not os.listdir(dirpath):
            os.rmdir(dirpath)
    os.makedirs(split_root, exist_ok=True)
    # The marker is served too: written only when it says something else, and dated like the newest package read.
    marker = os.path.join(split_root, 'SplitMips.txt')
    text = ('The larger levels of streamed textures, one file per texture (engine-ut3 tools/cooksplitmips.py).\n'
            '%s\n%s\ninput %s\n' % (FORMAT, summary, digest)).encode()
    try:
        with open(marker, 'rb') as f:
            same = f.read() == text
    except OSError:
        same = False
    if not same:
        with open(marker + '.part', 'wb') as g:
            g.write(text)
        os.replace(marker + '.part', marker)
    newest = max([mtime for _, _, _, _, mtime in jobs] or [0])
    os.utime(marker, (newest, newest))

    # The record, as cook.py writes its own.
    lines = ['cooksplitmips.py %s' % ' '.join('"%s"' % a if ' ' in a else a for a in sys.argv[1:]),
             'tools: %s, Python %s' % (tool_version(), sys.version.split()[0])]
    for n, i in enumerate(inputs, 1):
        first_line = ''
        try:
            with open(os.path.join(i, 'COOK.txt')) as f:
                first_line = f.readline().strip()
        except OSError:
            first_line = '(no COOK.txt)'
        lines.append('input %d: %s (%s)' % (n, i, first_line[:200]))
    lines += ['format: %s' % FORMAT, 'output: %s' % summary, 'input digest: %s' % digest]
    lines += ['left to its package: %s at %d: %s' % s for s in skipped]
    lines += ['unreadable: %s: %s' % e for e in errors]
    with open(os.path.join(out, 'COOK.txt'), 'w', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')
    rels = []
    for dirpath, dirnames, names in os.walk(out):
        dirnames.sort()
        for n in sorted(names):
            rel = os.path.relpath(os.path.join(dirpath, n), out)
            if rel not in ('MANIFEST.sha256', 'COOK.txt'):
                rels.append(rel)
    with open(os.path.join(out, 'MANIFEST.sha256'), 'w', newline='\n') as f:
        for rel in sorted(rels):
            f.write('%s  ./%s\n' % (sha256(os.path.join(out, rel)), rel.replace(os.sep, '/')))
    print('cooksplitmips: %d files written, %d as they were, %s (%.0f s)' % (
        written, len(jobs) - written, out, time.time() - started), flush=True)
    for path, error in errors:
        print('   unreadable: %s: %s' % (path, error))
    return 0


if __name__ == '__main__':
    sys.exit(main())
