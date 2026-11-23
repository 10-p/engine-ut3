#!/usr/bin/env python3
"""cookpackages.py: the cook's work on one package (tools/cook.py runs it on --jobs packages at once, each job on one
processor).

A cooked map, script package, startup package or character is stored as compressed chunks: the summary lists, for
each, where its bytes are once uncompressed and where they are in the file, and names the compression (LZO in the
retail game, zlib in some mods). Each chunk is uncompressed and written again as one Zstandard frame in the same
layout, so the package the engine sees once loaded is the same byte for byte: only the chunk table's file offsets and
sizes and the compression flag change (COMPRESS_ZSTD, 16, which every build of this engine reads:
Core/Src/UnMisc.cpp). Every frame is uncompressed again and compared before the file is written, and the written
file is read back whole. A package that is not stored compressed (the texture packages, whose mips are read where
they lie in the file), or whose chunks are not all there is behind its summary, is copied as it is.

    cookpackages.py <package> <out file> [--level N]   one package
    cookpackages.py --selftest <package>...            the LZO decoders against each other on these packages' blocks

LZO is decoded by the python-lzo module when it is installed, else by the system's liblzo2, else by the decoder
below (Python only, a few times slower; Zstandard level 19 takes longer than either). Zstandard comes from Python's
own compression.zstd (Python 3.14 and newer) or from the zstandard module (pip install zstandard).
"""
import ctypes
import ctypes.util
import hashlib
import os
import struct
import sys
import zlib

TAG = 0x9E2A83C1
COMPRESS_ZLIB, COMPRESS_LZO, COMPRESS_ZSTD = 1, 2, 16


# ------------------------------------------------------------------------------------------------------------
# LZO1X
# ------------------------------------------------------------------------------------------------------------

def lzo1x_decompress(src, out_len):
    """LZO1X (the format of lzo1x_1 and lzo1x_999), as lzo1x_decompress_safe reads it. src: bytes."""
    s = src
    out = bytearray()
    ip = 0
    # state: what a token under 16 means. 0: a literal run follows; 4: the previous step copied a literal run of 4
    # or more (a three-byte match from beyond 2 KB); 1-3: a match ended with that many literals (a two-byte match).
    t = s[0]
    state = 0
    if t > 17:
        t -= 17
        out += s[1:1 + t]
        ip = 1 + t
        state = t if t < 4 else 4
    while True:
        t = s[ip]
        ip += 1
        if t < 16:
            if state == 0:
                if t == 0:
                    while s[ip] == 0:
                        t += 255
                        ip += 1
                    t += 15 + s[ip]
                    ip += 1
                t += 3
                out += s[ip:ip + t]
                ip += t
                state = 4
                continue
            if state == 4:
                dist = 0x801 + (t >> 2) + (s[ip] << 2)
                length = 3
            else:
                dist = 1 + (t >> 2) + (s[ip] << 2)
                length = 2
            ip += 1
            nxt = t & 3
        elif t >= 64:
            dist = 1 + ((t >> 2) & 7) + (s[ip] << 3)
            ip += 1
            length = (t >> 5) + 1
            nxt = t & 3
        elif t >= 32:
            length = t & 31
            if length == 0:
                while s[ip] == 0:
                    length += 255
                    ip += 1
                length += 31 + s[ip]
                ip += 1
            length += 2
            b = s[ip]
            dist = 1 + (b >> 2) + (s[ip + 1] << 6)
            ip += 2
            nxt = b & 3
        else:
            length = t & 7
            if length == 0:
                while s[ip] == 0:
                    length += 255
                    ip += 1
                length += 7 + s[ip]
                ip += 1
            length += 2
            b = s[ip]
            dist = ((t & 8) << 11) + (b >> 2) + (s[ip + 1] << 6)
            ip += 2
            if dist == 0:
                break
            dist += 0x4000
            nxt = b & 3
        start = len(out) - dist
        if start < 0:
            raise ValueError('LZO: a match reaches before the start')
        if dist >= length:
            out += out[start:start + length]
        else:
            pattern = out[start:]
            out += (pattern * (length // dist + 1))[:length]
        if nxt:
            out += s[ip:ip + nxt]
            ip += nxt
        state = nxt
    if len(out) != out_len or ip != len(s):
        raise ValueError('LZO: %d bytes out of %d (want %d), %d of %d read' % (len(out), out_len, out_len, ip, len(s)))
    return bytes(out)


_liblzo = None


def _liblzo2():
    global _liblzo
    if _liblzo is None:
        names = [ctypes.util.find_library('lzo2'), 'liblzo2.so.2', 'liblzo2.2.dylib', 'lzo2.dll', 'liblzo2.dll']
        for n in names:
            if not n:
                continue
            try:
                lib = ctypes.CDLL(n)
                lib.__lzo_init_v2(1, *([-1] * 9))      # the version check off: sizes passed as -1
                lib.lzo1x_decompress_safe.argtypes = (ctypes.c_char_p, ctypes.c_size_t, ctypes.c_char_p,
                                                      ctypes.POINTER(ctypes.c_size_t), ctypes.c_void_p)
                _liblzo = lib
                break
            except (OSError, AttributeError):
                continue
        else:
            _liblzo = False
    return _liblzo or None


def _decompress_liblzo2(src, out_len):
    lib = _liblzo2()
    dst = ctypes.create_string_buffer(out_len)
    n = ctypes.c_size_t(out_len)
    rc = lib.lzo1x_decompress_safe(bytes(src), len(src), dst, ctypes.byref(n), None)
    if rc != 0 or n.value != out_len:
        raise ValueError('liblzo2: error %d, %d bytes of %d' % (rc, n.value, out_len))
    return dst.raw


def _decompress_python_lzo(src, out_len):
    import lzo
    out = lzo.decompress(bytes(src), False, out_len)
    if len(out) != out_len:
        raise ValueError('python-lzo: %d bytes of %d' % (len(out), out_len))
    return out


def lzo_decoders():
    """The LZO decoders this Python has, best first: [(name, function(src, out_len))]."""
    found = []
    try:
        import lzo  # noqa: F401
        found.append(('python-lzo', _decompress_python_lzo))
    except ImportError:
        pass
    if _liblzo2():
        found.append(('liblzo2', _decompress_liblzo2))
    found.append(('built-in (Python)', lzo1x_decompress))
    return found


def lzo_decoder(name=None):
    for n, f in lzo_decoders():
        if name is None or n == name:
            return f
    raise ValueError('no LZO decoder %s' % name)


# ------------------------------------------------------------------------------------------------------------
# Zstandard
# ------------------------------------------------------------------------------------------------------------

def zstd_binding():
    """(name, compress(data, level), decompress(data)) of the Zstandard this Python has, or None. Both bindings
    compress on the calling thread only."""
    try:
        from compression import zstd
        return ('compression.zstd (libzstd %s)' % zstd.zstd_version, lambda d, level: zstd.compress(d, level=level),
                zstd.decompress)
    except ImportError:
        pass
    try:
        import zstandard
    except ImportError:
        return None
    compressors = {}

    def compress(d, level):
        c = compressors.get(level)
        if c is None:
            c = compressors[level] = zstandard.ZstdCompressor(level=level, threads=0)
        return c.compress(d)
    dctx = zstandard.ZstdDecompressor()
    return 'zstandard module (libzstd %s)' % zstandard.ZSTD_VERSION_STRING if hasattr(zstandard, 'ZSTD_VERSION_STRING') \
        else 'zstandard module %s' % zstandard.__version__, compress, dctx.decompress


# ------------------------------------------------------------------------------------------------------------
# The package summary
# ------------------------------------------------------------------------------------------------------------

class Summary:
    """The fields of a package's summary that place its chunks. Raises ValueError for a file that is not a package
    of this engine's era."""

    def __init__(self, head):
        o = 0

        def i32():
            nonlocal o
            v, = struct.unpack_from('<i', head, o)
            o += 4
            return v

        def fstring():
            nonlocal o
            n = i32()
            o += n if n >= 0 else -2 * n

        if len(head) < 12 or struct.unpack_from('<I', head, 0)[0] != TAG:
            raise ValueError('not a package')
        o = 4
        v = i32()
        self.version, self.licensee = v & 0xFFFF, (v >> 16) & 0xFFFF
        if not 300 <= self.version <= 600:
            raise ValueError('package version %d' % self.version)
        i32()                               # total header size
        fstring()                           # folder name
        self.flags = i32() & 0xFFFFFFFF
        o += 24                             # names, exports, imports: count and offset
        if self.version >= 415:
            o += 4                          # depends offset
        o += 16                             # guid
        n = i32()
        if not 0 <= n < 100000:
            raise ValueError('bad generation count')
        o += n * (12 if self.version >= 322 else 8)
        self.engine_version = i32()
        i32()                               # cooker version
        self.flags_at = o
        self.compression = i32() & 0xFFFFFFFF
        n = i32()
        if not 0 <= n < 1000000:
            raise ValueError('bad chunk count')
        self.chunks = [struct.unpack_from('<iiii', head, o + 16 * k) for k in range(n)]
        self.end = o + 16 * n
        if self.end > len(head):
            raise ValueError('summary beyond the bytes read')


def read_summary(path):
    size = os.path.getsize(path)
    with open(path, 'rb') as f:
        head = f.read(min(size, 1 << 20))
        try:
            return Summary(head)
        except (ValueError, struct.error):
            if len(head) == size:
                raise
            f.seek(0)
            return Summary(f.read())


def package_engine_version(path):
    """(file version, engine version) of a package, or None."""
    try:
        s = read_summary(path)
    except (ValueError, struct.error, OSError):
        return None
    return s.version, s.engine_version


# ------------------------------------------------------------------------------------------------------------
# One package
# ------------------------------------------------------------------------------------------------------------

def read_chunk(f, offset, stored, flags, lzo, zstd=None):
    """The uncompressed bytes of one compressed chunk (its header, then its blocks). zstd: a Zstandard decompress
    function, for a package this cook wrote."""
    f.seek(offset)
    data = f.read(stored)
    if len(data) != stored:
        raise ValueError('chunk at %d: the file ends' % offset)
    tag, block, _, total = struct.unpack_from('<Iiii', data, 0)
    if tag != TAG or block <= 0:
        raise ValueError('chunk at %d: no chunk header' % offset)
    count = (total + block - 1) // block
    sizes = struct.unpack_from('<%di' % (2 * count), data, 16)
    at = 16 + 8 * count
    parts = []
    for k in range(count):
        cs, us = sizes[2 * k], sizes[2 * k + 1]
        raw = data[at:at + cs]
        at += cs
        if flags & COMPRESS_LZO:
            parts.append(lzo(raw, us))
        elif flags & COMPRESS_ZLIB:
            out = zlib.decompress(raw)
            if len(out) != us:
                raise ValueError('chunk at %d: zlib gave %d bytes of %d' % (offset, len(out), us))
            parts.append(out)
        elif flags & COMPRESS_ZSTD and zstd:
            out = zstd(raw)
            if len(out) != us:
                raise ValueError('chunk at %d: Zstandard gave %d bytes of %d' % (offset, len(out), us))
            parts.append(out)
        else:
            raise ValueError('compression %d' % flags)
    return b''.join(parts)


def content_digest(path, lzo_name=None):
    """SHA-256 of a package as the engine has it once loaded: its summary without the chunk table and the compression
    flag, then each chunk's place and uncompressed bytes. Two files with the same digest are the same package whether
    stored as LZO, zlib or Zstandard chunks. A file that is not a package, or not stored compressed: of its bytes."""
    h = hashlib.sha256()
    try:
        summary = read_summary(path)
    except (ValueError, struct.error):
        summary = None
    flags = summary.compression if summary else 0
    if not summary or not summary.chunks or not flags & (COMPRESS_LZO | COMPRESS_ZLIB | COMPRESS_ZSTD):
        with open(path, 'rb') as f:
            for block in iter(lambda: f.read(1 << 22), b''):
                h.update(block)
        return h.hexdigest()
    binding = zstd_binding() if flags & COMPRESS_ZSTD else None
    if flags & COMPRESS_ZSTD and binding is None:
        raise RuntimeError('no Zstandard for Python: Python 3.14 or newer, or pip install zstandard')
    lzo = lzo_decoder(lzo_name)
    with open(path, 'rb') as f:
        head = f.read(summary.chunks[0][2])
        h.update(head[:summary.flags_at])
        h.update(head[summary.end:])
        for uoffset, length, offset, stored in summary.chunks:
            h.update(struct.pack('<ii', uoffset, length))
            h.update(read_chunk(f, offset, stored, flags, lzo, binding[2] if binding else None))
    return h.hexdigest()


def cook_package(src, dst, level=19, lzo_name=None):
    """Writes the cooked form of the package src to dst (through dst + '.cook-part'). Returns (what, note):
    what is 'zstd' (stored again with Zstandard) or 'copy' (stored as it was: note says why)."""
    try:
        summary = read_summary(src)
    except (ValueError, struct.error):
        return 'copy', 'not a package of this engine'
    flags = summary.compression
    if not summary.chunks or flags & COMPRESS_ZSTD:
        return 'copy', 'already Zstandard' if flags & COMPRESS_ZSTD else 'not stored compressed'
    if not flags & (COMPRESS_LZO | COMPRESS_ZLIB):
        return 'copy', 'compression %d' % flags
    size = os.path.getsize(src)
    first = at = summary.chunks[0][2]
    # The chunks must be all there is behind the summary, in order: nothing else in the file is addressed by where it
    # lies in it.
    if first < summary.end:
        return 'copy', 'chunks inside the summary'
    for _, _, offset, stored in summary.chunks:
        if offset != at:
            return 'copy', 'chunks not in order'
        at += stored
    if at != size:
        return 'copy', 'bytes behind the chunks'
    binding = zstd_binding()
    if binding is None:
        raise RuntimeError('no Zstandard for Python: Python 3.14 or newer, or pip install zstandard')
    _, compress, decompress = binding
    lzo = lzo_decoder(lzo_name)
    os.makedirs(os.path.dirname(os.path.abspath(dst)), exist_ok=True)
    part = dst + '.cook-part'
    digests = []
    table = []
    try:
        with open(src, 'rb') as f, open(part, 'wb') as g:
            head = f.read(first)
            g.write(head)                   # the summary: its chunk table is written again below
            at = first
            for uoffset, length, offset, stored in summary.chunks:
                image = read_chunk(f, offset, stored, flags, lzo)
                if len(image) != length:
                    raise ValueError('chunk at %d: %d bytes, the table says %d' % (offset, len(image), length))
                frame = compress(image, level)
                if decompress(frame) != image:
                    raise ValueError('chunk at %d: Zstandard does not read back' % offset)
                block = struct.pack('<Iiiiii', TAG, length, len(frame), length, len(frame), length) + frame
                g.write(block)
                table.append(struct.pack('<iiii', uoffset, length, at, len(block)))
                digests.append(hashlib.sha1(image).digest())
                at += len(block)
            g.seek(summary.flags_at)
            g.write(struct.pack('<Ii', (flags & ~(COMPRESS_LZO | COMPRESS_ZLIB)) | COMPRESS_ZSTD, len(table)))
            g.write(b''.join(table))
        verify(part, head, summary, digests, decompress)
        st = os.stat(src)
        os.utime(part, (st.st_atime, st.st_mtime))
        os.replace(part, dst)
    except BaseException:
        try:
            os.remove(part)
        except OSError:
            pass
        raise
    return 'zstd', ''


def verify(path, head, summary, digests, decompress):
    """Reads a written package back: the same summary apart from the chunk table and the compression flag, and each
    chunk's bytes as they were."""
    new = read_summary(path)
    if new.chunks and len(new.chunks) != len(summary.chunks):
        raise ValueError('%s: the chunk table does not read back' % path)
    with open(path, 'rb') as f:
        h = f.read(summary.chunks[0][2])
        if h[:summary.flags_at] != head[:summary.flags_at] or h[new.end:] != head[summary.end:]:
            raise ValueError('%s: the summary does not read back' % path)
        for (uoffset, length, offset, stored), (u0, l0, _, _), digest in zip(new.chunks, summary.chunks, digests):
            if (uoffset, length) != (u0, l0) or f.tell() != offset:
                raise ValueError('%s: the chunk table does not read back' % path)
            data = f.read(stored)
            tag, block, cs, us, cs2, us2 = struct.unpack_from('<Iiiiii', data, 0)
            if tag != TAG or us != length or cs + 24 != stored:
                raise ValueError('%s: a chunk header does not read back' % path)
            if hashlib.sha1(decompress(data[24:])).digest() != digest:
                raise ValueError('%s: a chunk does not read back' % path)
        if f.read(1):
            raise ValueError('%s: bytes behind the chunks' % path)


# ------------------------------------------------------------------------------------------------------------

def selftest(paths):
    """Every LZO decoder on every block of these packages, against the first (best) one."""
    decoders = lzo_decoders()
    print('decoders: %s' % ', '.join(n for n, _ in decoders))
    import time
    spent = {n: 0.0 for n, _ in decoders}
    total = 0
    for p in paths:
        s = read_summary(p)
        if not s.chunks or not s.compression & COMPRESS_LZO:
            continue
        with open(p, 'rb') as f:
            for _, length, offset, stored in s.chunks:
                images = []
                for n, fn in decoders:
                    t = time.time()
                    images.append(read_chunk(f, offset, stored, s.compression, fn))
                    spent[n] += time.time() - t
                if any(i != images[0] for i in images[1:]):
                    print('%s: chunk at %d: the decoders differ' % (p, offset))
                    return 1
                total += length
    print('%d MB uncompressed, all decoders equal; %s' % (total >> 20, ', '.join(
        '%s %.1f MB/s' % (n, total / 1048576 / max(spent[n], 1e-6)) for n, _ in decoders)))
    return 0


if __name__ == '__main__':
    a = sys.argv[1:]
    if a and a[0] == '--selftest':
        sys.exit(selftest(a[1:]))
    if len(a) not in (2, 4):
        sys.exit(__doc__)
    what, note = cook_package(a[0], a[1], int(a[3]) if len(a) == 4 else 19)
    if what == 'copy':
        import shutil
        shutil.copyfile(a[0], a[1])
    print('%s: %s%s' % (a[1], what, ' (%s)' % note if note else ''))
