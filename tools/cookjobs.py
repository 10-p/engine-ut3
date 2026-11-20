#!/usr/bin/env python3
"""cookjobs.py: the cook's jobs, one file each. tools/cook.py runs --jobs of them at once in worker processes; each job
keeps to one processor (Zstandard and ffmpeg are told to use one thread).

    copy     a file copied (a reflink where the file system can), or hard-linked with --link
    package  a package stored again with Zstandard where it is stored compressed, else copied (cookpackages.py)
    movie    a Bink movie as VP9 pictures and Opus sound in WebM (ffmpeg)

A job writes its file as <file>.cook-part and renames it when it is complete, so an interrupted cook leaves no half
file under the real name. It returns what the cook records of the file: size, time and SHA-256.
"""
import hashlib
import os
import shutil
import subprocess
import time

try:
    import fcntl        # reflink copies (Linux)
except ImportError:
    fcntl = None

import cookpackages

FICLONE = 0x40049409

# The movies: VP9 at a constant quality, Opus at 32 kb/s a track (the cinematics carry ten mono tracks, which the
# player mixes as retail's did: every sound track stays a track of its own, in the same order). Pictures wider than
# 1280 are scaled down to 1280. The recipe's name goes into the cook's record: a change of the options must change it.
MOVIE_RECIPE = 'webm-vp9-crf32-good-4-max1280-opus32k'
MOVIE_VIDEO = ['-c:v', 'libvpx-vp9', '-crf', '32', '-b:v', '0', '-deadline', 'good', '-cpu-used', '4', '-row-mt', '0',
               '-tile-columns', '2', '-threads', '1']
MOVIE_AUDIO = ['-c:a', 'libopus', '-b:a', '32k']
MOVIE_FILTER = "scale='min(1280,iw)':-2"


def sha256(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(1 << 22), b''):
            h.update(block)
    return h.hexdigest()


def result(path, kind, note=''):
    st = os.stat(path)
    return {'kind': kind, 'note': note, 'size': st.st_size, 'mtime': int(st.st_mtime), 'sha256': sha256(path)}


def place(src, dst, link=False):
    """dst becomes a copy of src, with its time (a reflink where the file system can), or with link a hard link to
    it (a file never written through: the cook replaces files, it does not write into them)."""
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    part = dst + '.cook-part'
    if os.path.lexists(part):
        os.remove(part)
    if link:
        try:
            os.link(src, part)
            os.replace(part, dst)
            return
        except OSError:
            pass            # another file system, or one without links: a copy
    st = os.stat(src)
    with open(src, 'rb') as f, open(part, 'wb') as g:
        try:
            if fcntl is None:
                raise OSError
            fcntl.ioctl(g.fileno(), FICLONE, f.fileno())
        except OSError:
            shutil.copyfileobj(f, g, 1 << 22)
    os.utime(part, (st.st_atime, st.st_mtime))
    os.chmod(part, 0o644)
    os.replace(part, dst)


def job_copy(src, dst, opts):
    place(src, dst, opts.get('link'))
    return result(dst, 'copy')


def job_package(src, dst, opts):
    kind, note = cookpackages.cook_package(src, dst, opts.get('level', 19), opts.get('lzo'))
    if kind == 'copy':
        place(src, dst, opts.get('link'))
    return result(dst, kind, note)


def probe_streams(ffprobe, path):
    """(type, codec) of each stream of a media file, in order."""
    r = subprocess.run([ffprobe, '-v', 'error', '-show_entries', 'stream=codec_type,codec_name', '-of',
                        'compact=p=0', path], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if r.returncode:
        raise RuntimeError('ffprobe could not read %s: %s' % (path, r.stderr.decode('latin-1').strip()[-300:]))
    streams = []
    for line in r.stdout.decode('latin-1').split():
        fields = dict(f.split('=', 1) for f in line.split('|') if '=' in f)
        streams.append((fields.get('codec_type', ''), fields.get('codec_name', '')))
    return streams


def probe_duration(ffprobe, path):
    r = subprocess.run([ffprobe, '-v', 'error', '-show_entries', 'format=duration', '-of', 'csv=p=0', path],
                       stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    try:
        return float(r.stdout.decode('latin-1').strip())
    except ValueError:
        return 0.0


def movie_command(ffmpeg, src, dst):
    return ([ffmpeg, '-hide_banner', '-loglevel', 'error', '-nostdin', '-y', '-filter_threads', '1',
             '-threads', '1', '-i', src, '-map', '0:v', '-map', '0:a?', '-vf', MOVIE_FILTER]
            + MOVIE_VIDEO + MOVIE_AUDIO + ['-f', 'webm', dst])


def job_movie(src, dst, opts):
    ffmpeg, ffprobe = opts.get('ffmpeg', 'ffmpeg'), opts.get('ffprobe', 'ffprobe')
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    part = dst + '.cook-part'
    t0 = time.time()
    try:
        r = subprocess.run(movie_command(ffmpeg, src, part), stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if r.returncode:
            raise RuntimeError('ffmpeg failed on %s: %s' % (src, r.stdout.decode('latin-1').strip()[-600:]))
        want = probe_streams(ffprobe, src)
        got = probe_streams(ffprobe, part)
        audio = sum(1 for t, _ in want if t == 'audio')
        if [c for t, c in got if t == 'video'] != ['vp9'] or [c for t, c in got if t == 'audio'] != ['opus'] * audio:
            raise RuntimeError('%s: the WebM holds %s, not one VP9 picture and %d Opus tracks' % (
                src, ' '.join(c for _, c in got) or 'nothing', audio))
        os.replace(part, dst)
    except BaseException:
        try:
            os.remove(part)
        except OSError:
            pass
        raise
    length = probe_duration(ffprobe, src)
    return result(dst, 'movie', '%d sound track%s, %.0f s of movie at %.2fx' % (
        audio, '' if audio == 1 else 's', length, length / max(time.time() - t0, 0.001)))


JOBS = {'copy': job_copy, 'package': job_package, 'movie': job_movie}


def work(job):
    """Runs one job: (kind, src, dst, opts). Returns (job, result, seconds)."""
    kind, src, dst, opts = job
    t0 = time.time()
    res = JOBS[kind](src, dst, opts)
    return job, res, time.time() - t0
