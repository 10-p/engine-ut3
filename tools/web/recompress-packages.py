#!/usr/bin/env python3
"""Stores the cooked packages of a page's asset tree with Zstandard where the install has LZO.

A cooked map, script package, startup package or character is stored as compressed chunks: the summary lists, for
each, where its bytes are once uncompressed and where they are in the file, and names the compression. This tool
uncompresses each chunk and writes it again as one Zstandard block (level 19) in the same layout, so the package
the engine sees once loaded is the same byte for byte: only the chunk table's file offsets and sizes and the
compression flag change (COMPRESS_ZSTD, 16, which every build of this engine reads: Core/Src/UnMisc.cpp). A page
keeps what it fetched in its cache as the engine reads it, so the smaller file is what both the transfer and the
cache hold.

    recompress-packages.py <game folder holding CookedPC> [--level N] [--reuse <CookedPC folder of an earlier run>]
    recompress-packages.py web-assets/ut3/UTGame

--reuse takes a package from an earlier run's folder when that one has the same time as the file here and is
stored with Zstandard (the tool keeps a file's time), in place of compressing it again.

Each file is replaced by a new one (written beside it, then renamed): a tree whose files are links to an install
keeps the install untouched. Packages that are not stored compressed, or already have Zstandard, are left alone.
Needs Python's zstandard module and liblzo2.
"""
import multiprocessing, os, struct, sys, time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'dev'))
import upk
import zstandard

COMPRESS_LZO, COMPRESS_ZSTD = 2, 16


def recompress(job):
    """One package. Returns (path, size before, size after) or (path, size, None) when it is left alone."""
    path, level, earlier = job
    size = os.path.getsize(path)
    if earlier and os.path.exists(earlier) and int(os.stat(earlier).st_mtime) == int(os.stat(path).st_mtime):
        try:
            if upk.Package(earlier, tables=False).comp_flags & COMPRESS_ZSTD:
                after = os.path.getsize(earlier); os.replace(earlier, path)
                return path, size, after
        except Exception:
            pass
    with open(path, 'rb') as f: head = f.read(4)
    if head != struct.pack('<I', upk.TAG): return path, size, None
    try:
        p = upk.Package(path, tables=False)
    except Exception:
        return path, size, None
    if not p.chunks or not p.comp_flags & COMPRESS_LZO or p.comp_flags & COMPRESS_ZSTD: return path, size, None
    with open(path, 'rb') as f: data = f.read()
    # The chunks must be all there is behind the summary, in order: nothing else in the file is addressed by
    # where it lies in it. (The summary has a few bytes more behind its chunk table.)
    first = at = p.chunks[0][2]
    if first < p.summary_end: return path, size, None
    for _, _, file_offset, stored in p.chunks:
        if file_offset != at: return path, size, None
        at += stored
    if at != len(data): return path, size, None
    image = p._decompress(data)
    compressor = zstandard.ZstdCompressor(level=level)
    blocks = []
    for offset, length, _, _ in p.chunks:
        frame = compressor.compress(image[offset:offset + length])
        blocks.append(struct.pack('<Iiiiii', upk.TAG, length, len(frame), length, len(frame), length) + frame)
    table = b''; at = first
    for (offset, length, _, _), block in zip(p.chunks, blocks):
        table += struct.pack('<iiii', offset, length, at, len(block)); at += len(block)
    out = (data[:p.comp_flags_at] + struct.pack('<I', (p.comp_flags & ~COMPRESS_LZO) | COMPRESS_ZSTD)
           + struct.pack('<i', len(p.chunks)) + table + data[p.summary_end:first] + b''.join(blocks))
    assert p.comp_flags_at + 8 + len(table) == p.summary_end
    # Read it back before it replaces anything: the package once loaded must be what it was.
    temp = path + '.zstd-new'
    with open(temp, 'wb') as g: g.write(out)
    start = p.chunks[0][0]
    if upk.Package(temp, tables=False)._decompress(out)[start:] != image[start:]:
        os.remove(temp); raise RuntimeError(f'{path}: the recompressed package does not read back')
    st = os.stat(path)
    os.utime(temp, (st.st_atime, st.st_mtime))
    os.replace(temp, path)
    return path, size, len(out)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    level = 19
    if '--level' in sys.argv:
        level = int(sys.argv[sys.argv.index('--level') + 1]); args.remove(str(level))
    reuse = None
    if '--reuse' in sys.argv:
        reuse = os.path.abspath(sys.argv[sys.argv.index('--reuse') + 1]); args.remove(sys.argv[sys.argv.index('--reuse') + 1])
    cooked = os.path.join(os.path.abspath(args[0]), 'CookedPC')
    jobs = []
    for folder, _, names in os.walk(cooked):
        for n in sorted(names):
            if not n.lower().endswith(('.upk', '.ut3', '.u')): continue
            path = os.path.join(folder, n)
            jobs.append((path, level, os.path.join(reuse, os.path.relpath(path, cooked)) if reuse else None))
    started = time.time()
    with multiprocessing.Pool(min(7, os.cpu_count() or 1)) as pool:
        results = pool.map(recompress, jobs, chunksize=1)
    done = [(p, b, a) for p, b, a in results if a is not None]
    before = sum(b for _, b, _ in done); after = sum(a for _, _, a in done)
    print(f'recompress-packages: {len(done)} of {len(jobs)} packages, {before / 1048576:.0f} MB with LZO, '
          f'{after / 1048576:.0f} MB with Zstandard {level}; {time.time() - started:.0f} s')


if __name__ == '__main__':
    main()
