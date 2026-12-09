#!/usr/bin/env python3
"""cook.py: cook the game folder the engine runs from (every build: Windows, Linux and the page), out of an installed
Unreal Tournament 3 patched to 2.1.

  cook.py --in <UT3 folder> --out <dir> [--jobs N] [--skip packages,movies] [--link] [--published <dir>]...
  cook.py --published <dir>... --out <dir> [--onto <game folder>]   mods only: what they add to a cooked game folder
  cook.py --check [--in <UT3 folder>]   a dry run of the tools (and the input's checks), nothing written
  cook.py --ask [--in <UT3 folder>]     checks the tools, then asks for the folders not given
  cook.cmd [<options> | <UT3 folder>]   Windows: runs cook.py with Python 3.8+ from PATH, with the options, or with
                                        --ask (and the folder dropped on it)

Input: the game's folder as installed (Steam, the DVD, the Black edition) and patched to 2.1, with or without the Titan
Pack: Engine/ and UTGame/ (CookedPC, Config, Localization, Movies, Splash, and the mods and maps installed in it,
Published). It is only read.

Mods and maps (--published, as many as there are, in the order they were installed): each is a folder holding a mod
as its archive installs it into a user folder (My Games\\Unreal Tournament 3): UTGame/Published/CookedPC/<folder>/...
(packages, the mod's inis and text), UTGame/Config/*.ini, UTGame/Localization/<LANG>/..., the readmes beside them,
and for the few mods that install into the game's own folder, UTGame/CookedPC/.... The game folder is the user folder
of every build (the game keeps its user files in its own folder, as retail does with -nohomedir), so each file goes
to the same place in it:
  - a later input's file replaces an earlier one's (names compared as Windows compares them, regardless of case;
    folder names take the first spelling met);
  - a file at the root of UTGame/Published/CookedPC goes into its CustomMaps folder: such a game reads that folder only
    by its sub-folders, one mod each (DownloadableContent.cpp);
  - the game folder's own inis, text and UTGame/CookedPC packages stay: a mod's copy of one is compared and left out
    (the install's with --in, the cooked folder's with --onto);
  - programs and Windows' shell files (.exe, .dll, .lnk, Thumbs.db, ...) are left out;
  - what an input has at its root besides the game's folders goes into Help (documents, and folders holding one) or
    Misc (the rest), keeping its name: the game folder's root holds the game's folders only.
Total conversions: a folder beside UTGame that holds a Published folder, as retail 2.1 runs one (UT3.exe
-mod=..\\<folder> -solomod: its packages in Published, its inis in Config, its text in Localization, its movies, shader
caches and splash in Movies, Shaders and Splash), in an input's user folder or in the install, is cooked into the same
place of the game folder: its packages as the game's are, its Bink movies to WebM, everything else copied but
programs, the inis the engine generates there (UTEngine.ini beside DefaultEngine.ini, ...) and the Direct3D 10 shader
cache. A package of an input that would land nowhere the engine reads (the install's other folders, an input's
Help or Misc) stops the cook.
Every replacement, comparison, move and package name met twice is written to COOK.txt.
Without --in the output holds only what the mods add (--onto names the cooked game folder it goes into); it gets its
own COOK.txt, MANIFEST.sha256 and record, and its UTGame/ folder is what goes into the game folder.

Standalone: Python 3.8 or newer with Zstandard (Python 3.14 and newer have it; older ones: pip install zstandard), the
scripts beside this one, the repository they are in (its Engine/ and Content/ folders), and ffmpeg with
ffprobe, with Bink decoding and the libvpx-vp9 and libopus encoders, for the movies. LZO is read by python-lzo or
the system's liblzo2 when there is one, else by the cook's own decoder.

Steps
  1. tools: Python, Zstandard, the LZO decoder, the scripts beside this one and the repository's folders, ffmpeg and
     ffprobe (each encoder tried on a generated picture and sound). What is missing is listed with how to get it.
  2. input: recognised and its version checked (2.1: engine version 3809); ffmpeg tried on its smallest movie; the
     space the output needs.
  3. files: Engine/Config, Shaders and Localization from the repository (the engine's own, not the install's),
     Engine/Stats, UTGame/Config/*.ini, UTGame/Localization and UTGame/Splash from the install, and the repository's
     Content/ folder, which holds what every game folder adds to the install, at the place it goes
     (Content/README.md): the editors' window layouts and pictures (Binaries/wxRC, wxRes, EditorRes), our script
     package UTGame/CookedPC/OnlineSubsystemPC.u (every game folder must carry the same one) and the OpenGL
     renderer's shader pair list (UTGame/GLCache/ProgramPairs.bin, also as ShippedPairs.bin).
  4. packages and movies, --jobs at once, each on one processor (cookjobs.py), the longest first:
     - UTGame/CookedPC: every package; one stored as LZO chunks (maps, script, startup and character packages) is
       stored again with Zstandard, level 19, the package once loaded unchanged byte for byte and read back before it
       is kept (cookpackages.py); the others are copied. The Direct3D 10 shader cache is left out (no build has that
       renderer).
     - UTGame/Movies: each Bink movie as VP9 and Opus in WebM, every sound track kept (the native builds play Bink
       too; the page plays only WebM), with the subtitle timings (*.txt).
     - UTGame/Published: the install's mods and maps, then each --published one's, their packages cooked as the
       game's are, their other files copied (the mods' inis, text and readmes, which stage 3 copies outside it).
     - the total conversions' folders: their packages and movies as the game's are (their other files in stage 3).
  5. COOK.txt (what was cooked from what, with which tools) and MANIFEST.sha256.

The output folder is created, or must be one cook.py made: it keeps what it wrote in .cook-files, with the size and
time of each file's source. A re-cook does again only what changed (its source, or how it is made) and removes the
files it no longer writes; it leaves everything else (the engine's own inis, logs, saves) alone. An interrupted cook
keeps what it finished: running it again goes on from there. Each step's full log is in <out>/.cook-logs/.

  --jobs N              how many packages and movies are converted at once, each on one processor (default: the
                        processors less one)
  --skip packages,movies  leave those steps out (an earlier cook's files stay)
  --link                hard links instead of copies for the files the cook does not change (the install's then
                        are the output's: editing one edits the other; the cook itself replaces, never writes into)
  --level N             the Zstandard level (default 19)
  --shader-cache FILE   a shader cache of mods' materials (ShippedShaderCache-PC-D3D-SM3.upk, made under Windows by
                        tools/dev/shader-pass.sh), put into UTGame/CookedPC: the engine reads it for a map or mod
                        whose materials retail's cache lacks
  --program-pairs FILE  another shader pair list than the repository's (Content/UTGame/GLCache/ProgramPairs.bin)
  --custom-maps DIR     maps of one's own, cooked like the game's packages into UTGame/CookedPC/CustomMaps
  --demos DIR           recorded demos (*.demo) into UTGame/Demos
  --published DIR       a mod as its archive installs it into a user folder (DIR holds its UTGame folder, or a total
                        conversion's folder), cooked like the game's packages into the same place of the game folder;
                        again for each mod, in the order they are installed
  --onto DIR            without --in: the cooked game folder the mods go into, whose files they leave as they are
"""

import argparse
import concurrent.futures
import datetime
import errno
import json
import os
import platform
import shutil
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

try:
    import cookprogress
    import cookjobs
    import cookpackages
except ImportError as ex:
    sys.exit('cook.py: %s: the scripts beside it (cookjobs.py, cookpackages.py, cookprogress.py) are missing' % ex)

RECORD_VERSION = 1
# Retail 2.1's packages carry engine version 3809 (2.0: 3601; the DVD's 1.0: 3487, which some 2.1 maps still carry).
RETAIL_ENGINE = 3809
SCRIPT_PACKAGES = ('Core.u', 'Engine.u', 'GameFramework.u', 'UTGame.u', 'UTGameContent.u', 'IpDrv.u')
# What no build of this engine reads, and what a player's own runs made (a local shader cache of their GPU's driver).
LEFT_OUT = ('RefShaderCache-PC-D3D-SM4.upk',)
LEFT_OUT_PREFIX = ('LocalShaderCache-',)
# The inis the engine writes at its first start from the Default*.ini: per-install state, never cooked.
GENERATED_INIS = {'utengine.ini', 'utgame.ini', 'utinput.ini', 'utui.ini', 'utcompat.ini', 'utcustomchar.ini',
                  'utmaplists.ini', 'utvote.ini', 'utweapon.ini', 'utweb.ini', 'uteditor.ini', 'uteditorusersettings.ini'}
GAME_NAME = 'ut'        # (the generated inis' prefix: UTEngine.ini from DefaultEngine.ini)
PACKAGE_EXT = ('.u', '.upk', '.ut3', '.umap')
# The repository's folders the cook takes: Engine/'s, and Content/, which mirrors the game folder.
REPO_ENGINE = ('Config', 'Shaders', 'Localization')
CONTENT = os.path.join(REPO, 'Content')
CONTENT_NEEDS = ('Binaries/wxRC', 'Binaries/wxRes', 'Binaries/EditorRes', 'UTGame/CookedPC/OnlineSubsystemPC.u',
                 'UTGame/GLCache/ProgramPairs.bin')
PAIRS = 'UTGame/GLCache/ProgramPairs.bin'
# The folders of a user folder the engine reads, spelled as retail spells them (archives spell them every way).
SPELLING = {'': {'utgame': 'UTGame', 'help': 'Help', 'misc': 'Misc'},
            'utgame': {'published': 'Published', 'cookedpc': 'CookedPC', 'config': 'Config',
                       'localization': 'Localization'},
            'utgame/published': {'cookedpc': 'CookedPC'},
            'utgame/published/cookedpc': {'custommaps': 'CustomMaps'}}
PUBLISHED = 'UTGame/Published/CookedPC/'
# What a mod's archive carries that no build reads: programs and Windows' shell files.
NEVER_EXT = ('.exe', '.dll', '.com', '.bat', '.cmd', '.lnk', '.url', '.msi', '.scr', '.pif')
NEVER_NAMES = ('thumbs.db', 'desktop.ini', '.ds_store')
# The game folder's root: the game's folders, and the folders the root's other files go into (documents and the
# folders holding one into Help, the rest into Misc).
GAME_FOLDERS = ('binaries', 'engine', 'utgame')
HELP, MISC = 'Help', 'Misc'
HELP_EXT = ('.txt', '.pdf', '.htm', '.html', '.rtf', '.doc', '.docx', '.md', '.nfo', '.odt')
# A total conversion's folders the engine reads (retail 2.1's -mod=<folder>), spelled as its code spells them.
TC_SPELLING = {'config': 'Config', 'localization': 'Localization', 'movies': 'Movies', 'published': 'Published',
               'unpublished': 'Unpublished', 'shaders': 'Shaders', 'splash': 'Splash'}
# The Direct3D 10 shader caches, which no build reads.
NO_BUILD_READS_SUFFIX = 'shadercache-pc-d3d-sm4.upk'


def is_tc_folder(path):
    """Whether a folder beside UTGame is a total conversion's: it holds a Published folder (what -mod= reads)."""
    published = find_ci(path, 'Published')
    return bool(published and os.path.isdir(published))


def tc_movies(root):
    """Whether a total conversion's folder at root holds a Bink movie."""
    for name in tc_folders(root):
        movies = find_ci(os.path.join(root, name), 'Movies')
        if movies and any(r.lower().endswith('.bik') for _, r in walk_files(movies)):
            return True
    return False


def tc_folders(root):
    """The total conversions' folders at the root of a user folder or an install, by name."""
    try:
        names = sorted(os.listdir(root))
    except OSError:
        return []
    return [n for n in names if n.lower() not in GAME_FOLDERS and os.path.isdir(os.path.join(root, n))
            and is_tc_folder(os.path.join(root, n))]

FFMPEG_NEEDS = [('decoder', 'binkvideo', 'the Bink movies\' pictures'),
                ('decoder', 'binkaudio_dct', 'the Bink movies\' sound'),
                ('demuxer', 'bink', 'the Bink movies'),
                ('encoder', 'libvpx-vp9', 'VP9 pictures'),
                ('encoder', 'libopus', 'Opus sound'),
                ('muxer', 'webm', 'the WebM files')]


class CookError(Exception):
    pass


class Tee:
    """The console and the cook's log, written together."""

    def __init__(self, stream):
        self.stream, self.log = stream, None

    def write(self, text):
        self.stream.write(text)
        if self.log:
            self.log.write(text)

    def flush(self):
        self.stream.flush()
        if self.log:
            self.log.flush()

    def reconfigure(self, **kw):
        if hasattr(self.stream, 'reconfigure'):
            self.stream.reconfigure(**kw)


def say(msg=''):
    print(msg, flush=True)


class Stages:
    TITLES = ('tools', 'input', 'files', 'packages and movies', 'COOK.txt, MANIFEST.sha256')

    def __init__(self):
        self.n, self.since, self.t0 = 0, None, time.time()

    def start(self, n, note=''):
        self.end()
        self.n, self.since = n, time.time()
        say('stage %d of %d: %s%s' % (n, len(self.TITLES), self.TITLES[n - 1], note))

    def end(self):
        if self.since is not None:
            say('  stage %d of %d done in %s' % (self.n, len(self.TITLES),
                                                  cookprogress.duration(time.time() - self.since)))
            self.since = None

    def total(self):
        return cookprogress.duration(time.time() - self.t0)


STAGES = Stages()
# The progress lines are the console's own here: indented, without the prefix the step tools of other cooks use.
cookprogress.PREFIX = '  '


# ------------------------------------------------------------------------------------------------------------
# Help with the system
# ------------------------------------------------------------------------------------------------------------

def distro():
    """'debian', 'fedora', 'arch', 'suse', 'macos', 'windows' or ''."""
    if sys.platform == 'darwin':
        return 'macos'
    if sys.platform.startswith(('win', 'cygwin', 'msys')):
        return 'windows'
    try:
        text = open('/etc/os-release').read().lower()
    except OSError:
        return ''
    ids = ' '.join(l.split('=', 1)[1].strip('"') for l in text.splitlines() if l.startswith(('id=', 'id_like=')))
    for name, keys in (('debian', ('debian', 'ubuntu')), ('fedora', ('fedora', 'rhel')), ('arch', ('arch',)),
                       ('suse', ('suse',))):
        if any(k in ids.split() for k in keys):
            return name
    return ''


def install_hint(debian=(), fedora=(), arch=(), suse=(), macos=(), windows=''):
    d = distro()
    if d == 'windows':
        return windows or 'see the tool\'s website'
    cmd = {'debian': ('sudo apt install', debian), 'fedora': ('sudo dnf install', fedora),
           'arch': ('sudo pacman -S', arch), 'suse': ('sudo zypper install', suse),
           'macos': ('brew install', macos)}.get(d)
    if cmd and cmd[1]:
        return '%s %s' % (cmd[0], ' '.join(cmd[1]))
    return 'Debian/Ubuntu: sudo apt install %s; Fedora: sudo dnf install %s; Arch: sudo pacman -S %s' % (
        ' '.join(debian), ' '.join(fedora), ' '.join(arch))


def ffmpeg_hint():
    return install_hint(['ffmpeg'], ['ffmpeg (RPM Fusion)'], ['ffmpeg'], ['ffmpeg-7 (Packman)'], ['ffmpeg'],
                        'winget install Gyan.FFmpeg, or a full ffmpeg build from https://ffmpeg.org/download.html with '
                        'ffmpeg.exe and ffprobe.exe on PATH; then open a new window')


def pip_hint(module):
    py = 'py -3' if distro() == 'windows' else sys.executable or 'python3'
    return '%s -m pip install %s' % (py, module)


def os_error_help(ex):
    msg = str(ex.strerror or ex)
    if ex.filename2:
        msg += ': %s -> %s' % (ex.filename, ex.filename2)
    elif ex.filename:
        msg += ': %s' % ex.filename
    win = getattr(ex, 'winerror', None)
    tips = []
    if win in (32, 33):
        tips = ['another program has the file open: close the game, the editor and any Explorer window showing the '
                'folder, then run the cook again']
    elif isinstance(ex, PermissionError):
        tips = ['the output folder has to be one you can write to (not under C:\\Program Files)',
                'an antivirus can hold a file it is scanning: run the cook again']
    elif ex.errno == errno.ENOSPC or win in (39, 112):
        tips = ['the disk is full: the cooked folder takes about 7 GB']
    elif ex.errno == errno.ENAMETOOLONG or win == 206:
        tips = ['the path is too long for Windows: use a short folder such as C:\\UT3']
    return msg + ''.join('\n  - ' + t for t in tips)


# ------------------------------------------------------------------------------------------------------------
# Tools
# ------------------------------------------------------------------------------------------------------------

def ffmpeg_features(kind):
    flag = {'encoder': '-encoders', 'decoder': '-decoders', 'demuxer': '-demuxers', 'muxer': '-muxers'}[kind]
    r = subprocess.run(['ffmpeg', '-hide_banner', flag], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    names = set()
    for line in r.stdout.decode('latin-1').splitlines():
        parts = line.split()
        if len(parts) >= 2 and parts[0] != '--' and not parts[0].endswith('='):
            names.update(parts[1].split(','))
    return names


def ffmpeg_try(tmp):
    """Encodes a generated picture and sound as the movies are encoded and reads it back: None, or what failed."""
    out = os.path.join(tmp, 'try.webm')
    r = subprocess.run(['ffmpeg', '-hide_banner', '-loglevel', 'error', '-nostdin', '-y', '-f', 'lavfi', '-i',
                        'testsrc=size=64x64:rate=10', '-f', 'lavfi', '-i', 'sine=r=48000', '-t', '0.5', '-map', '0:v',
                        '-map', '1:a'] + cookjobs.MOVIE_VIDEO + cookjobs.MOVIE_AUDIO + ['-f', 'webm', out],
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if r.returncode or not os.path.isfile(out):
        err = (r.stdout.decode('latin-1').strip().splitlines() or ['?'])[-1]
        return None if 'lavfi' in err else 'ffmpeg could not encode a WebM: %s' % err
    try:
        got = [c for _, c in cookjobs.probe_streams('ffprobe', out)]
    except RuntimeError as ex:
        return str(ex)
    return None if got == ['vp9', 'opus'] else 'ffprobe read %s back, not vp9 and opus' % (' '.join(got) or 'nothing')


def check_tools(args):
    """A dry run of what the cook uses. Returns the problems: (what is missing, what for, how to get it)."""
    problems = []
    if sys.version_info < (3, 8):
        problems.append(('Python 3.8 or newer (this is %s)' % platform.python_version(), 'every step',
                         install_hint(['python3'], ['python3'], ['python'], ['python3'], ['python'],
                                      'https://www.python.org/downloads/ (tick "Add python.exe to PATH")')))
    if 'packages' not in args.skip and cookpackages.zstd_binding() is None:
        problems.append(('Zstandard for Python', 'the packages', '%s (or Python 3.14 or newer, which has it)'
                         % pip_hint('zstandard')))
    for d in ('Engine/' + e for e in REPO_ENGINE):
        if not os.path.isdir(os.path.join(REPO, *d.split('/'))):
            problems.append(('the repository\'s %s' % d, 'the engine\'s inis, shaders and text',
                             'cook.py run from its place in the engine-ut3 repository (tools/)'))
    for d in CONTENT_NEEDS:
        if not os.path.exists(os.path.join(CONTENT, *d.split('/'))):
            problems.append(('the repository\'s Content/%s' % d, 'the game folder', 'the whole repository checked out'))
    for opt, path in (('--shader-cache', args.shader_cache), ('--program-pairs', args.program_pairs)):
        if path and not os.path.isfile(path):
            problems.append(('%s %s' % (opt, path), 'what was asked', 'the right file'))
    for opt, path in (('--custom-maps', args.custom_maps), ('--demos', args.demos)):
        if path and not os.path.isdir(path):
            problems.append(('%s %s' % (opt, path), 'what was asked', 'the right folder'))
    if 'movies' not in args.skip:
        if not shutil.which('ffmpeg') or not shutil.which('ffprobe'):
            problems.append(('ffmpeg and ffprobe', 'the movies (or --skip movies)', ffmpeg_hint()))
        else:
            have = {k: ffmpeg_features(k) for k in ('encoder', 'decoder', 'demuxer', 'muxer')}
            for kind, name, why in FFMPEG_NEEDS:
                if name not in have[kind]:
                    problems.append(('ffmpeg\'s %s %s' % (kind, name), why, 'an ffmpeg build with it: ' +
                                     ffmpeg_hint()))
            if not problems:
                tmp = tempfile.mkdtemp(prefix='ut3-cook-')
                try:
                    err = ffmpeg_try(tmp)
                finally:
                    shutil.rmtree(tmp, ignore_errors=True)
                if err:
                    problems.append(('an ffmpeg that encodes VP9 and Opus into WebM (%s)' % err, 'the movies',
                                     ffmpeg_hint()))
    return problems


def tools_line(args):
    z = cookpackages.zstd_binding()
    parts = ['Python %s' % platform.python_version(),
             'Zstandard: %s' % (z[0] if z else 'none'),
             'LZO: %s' % cookpackages.lzo_decoders()[0][0]]
    if 'movies' not in args.skip and shutil.which('ffmpeg'):
        v = subprocess.run(['ffmpeg', '-version'], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        parts.append((v.stdout.decode('latin-1').splitlines() or ['ffmpeg'])[0].split(' Copyright')[0])
    return ', '.join(parts)


# ------------------------------------------------------------------------------------------------------------
# Input
# ------------------------------------------------------------------------------------------------------------

def find_ci(root, rel):
    """The path of rel below root, matched case-insensitively, or None."""
    cur = root
    for part in rel.split('/'):
        if os.path.exists(os.path.join(cur, part)):
            cur = os.path.join(cur, part)
            continue
        try:
            match = [e for e in os.listdir(cur) if e.lower() == part.lower()]
        except OSError:
            return None
        if not match:
            return None
        cur = os.path.join(cur, match[0])
    return cur


def walk_files(top):
    """(path, path below top with '/') of every file below top, sorted."""
    out = []
    for dirpath, dirs, files in os.walk(top):
        dirs.sort()
        for f in sorted(files):
            p = os.path.join(dirpath, f)
            out.append((p, os.path.relpath(p, top).replace(os.sep, '/')))
    return out


def stray_packages(root, published=False):
    """The packages below root that would land nowhere the engine reads: outside UTGame and the total conversions'
    folders (an input's root files, an install's other folders). Each folder is named once, with its first one."""
    problems = []
    try:
        names = sorted(os.listdir(root))
    except OSError:
        return problems
    for name in names:
        p = os.path.join(root, name)
        if name.lower() in GAME_FOLDERS or (os.path.isdir(p) and is_tc_folder(p)):
            continue
        stray = [r for _, r in walk_files(p)] if os.path.isdir(p) else ([name] if published else [])
        stray = [r for r in stray if r.lower().endswith(PACKAGE_EXT)]
        if stray:
            problems.append('%s holds %d package(s) the cook would place nowhere the engine reads (%s): a mod\'s '
                            'packages go under UTGame, a total conversion\'s folder holds a Published folder' % (
                                p, len(stray), stray[0]))
    return problems


def check_input(args):
    """The inputs' problems, and what the cook notes of them."""
    problems, notes = [], []
    if args.input:
        problems, notes = check_install(args)
    out = os.path.abspath(args.out) if args.out else None
    for d in args.published:
        p = os.path.abspath(d)
        if not os.path.isdir(p):
            problems.append('--published %s: there is no such folder' % p)
        elif not find_ci(p, 'UTGame') and not tc_folders(p):
            problems.append('--published %s holds no UTGame folder and no total conversion\'s (a folder holding a '
                            'Published folder): give the folder the mod\'s archive puts its UTGame or conversion '
                            'folder in (laid out as it installs into My Games\\Unreal Tournament 3)' % p)
        elif out and (out == p or out.startswith(p + os.sep)):
            problems.append('the output folder is inside --published %s: give another one' % p)
        else:
            problems += stray_packages(p, published=True)
    if args.onto:
        p = os.path.abspath(args.onto)
        if not find_ci(p, 'UTGame/CookedPC'):
            problems.append('--onto %s has no UTGame/CookedPC: give a cooked game folder' % p)
        elif out and (out == p or out.startswith(p + os.sep)):
            problems.append('the output folder is inside --onto %s: give another one' % p)
    return problems, notes


def check_install(args):
    """The install's problems, and what the cook notes of it."""
    src = os.path.abspath(args.input)
    problems, notes = [], []
    cooked = find_ci(src, 'UTGame/CookedPC')
    if not cooked:
        return ['%s has no UTGame/CookedPC: give the folder UT3 is installed in (the one holding Binaries, Engine and '
                'UTGame)' % src], notes
    missing = [p for p in SCRIPT_PACKAGES if not find_ci(cooked, p)]
    if missing:
        problems.append('UTGame/CookedPC lacks %s: the install is not complete' % ', '.join(missing))
        return problems, notes
    v = cookpackages.package_engine_version(find_ci(cooked, 'UTGame.u'))
    if not v:
        problems.append('UTGame/CookedPC/UTGame.u is not a package this cook reads')
    elif v[1] < RETAIL_ENGINE:
        problems.append('the install is not patched to 2.1 (its UTGame.u is of engine version %d, 2.1\'s is %d): '
                        'install patch 2.1 (Steam installs have it), then cook again' % (v[1], RETAIL_ENGINE))
    elif v[1] > RETAIL_ENGINE:
        notes.append('UTGame.u is of engine version %d, newer than 2.1\'s %d: cooked as it is' % (v[1], RETAIL_ENGINE))
    else:
        notes.append('version: 2.1 (engine version %d)' % v[1])
    titan = find_ci(cooked, 'UT3Gold.u') and find_ci(cooked, 'UT3G')
    notes.append('Titan Pack: %s' % ('yes' if titan else 'no (the game runs without it)'))
    for rel in ('UTGame/Config', 'UTGame/Localization/INT'):
        if not find_ci(src, rel):
            problems.append('%s has no %s' % (src, rel))
    movies = find_ci(src, 'UTGame/Movies')
    biks = [p for p, r in walk_files(movies) if r.lower().endswith(('.bik', '.webm'))] if movies else []
    if not biks and 'movies' not in args.skip:
        notes.append('no movies (UTGame/Movies/*.bik): the game plays none')
    out = os.path.abspath(args.out) if args.out else None
    if out and (out == src or out.startswith(src + os.sep)):
        problems.append('the output folder is inside the install: give another one')
    for name in tc_folders(src):
        notes.append('total conversion: %s (UT3.exe -mod=..\\%s)' % (name, name))
    problems += stray_packages(src)
    return problems, notes


def try_movie(args):
    """ffmpeg reads the smallest movie (the install's, else a total conversion's): None, or why not."""
    folders = [find_ci(os.path.abspath(args.input), 'UTGame/Movies')] if args.input else []
    for root in [os.path.abspath(d) for d in args.published] + ([os.path.abspath(args.input)] if args.input else []):
        folders += [find_ci(os.path.join(root, n), 'Movies') for n in tc_folders(root)]
    biks = sorted((os.path.getsize(p), p) for m in folders if m for p, r in walk_files(m)
                  if r.lower().endswith('.bik'))
    if not biks:
        return None
    r = subprocess.run(['ffmpeg', '-hide_banner', '-loglevel', 'error', '-nostdin', '-threads', '1', '-i', biks[0][1],
                        '-t', '1', '-map', '0', '-f', 'null', '-'], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if r.returncode:
        return (r.stdout.decode('latin-1').strip().splitlines() or ['?'])[-1]
    return None


# ------------------------------------------------------------------------------------------------------------
# Output
# ------------------------------------------------------------------------------------------------------------

def output_problem(path):
    p = os.path.abspath(path)
    if os.path.isdir(p) and os.listdir(p) and not os.path.isfile(os.path.join(p, '.cook-files')):
        return '%s holds other files: give a new or empty folder, or one the cook made before' % p
    try:
        os.makedirs(p, exist_ok=True)
        test = os.path.join(p, '.cook-write-test')
        with open(test, 'w') as f:
            f.write('cook')
        os.remove(test)
    except OSError as ex:
        return os_error_help(ex)
    return None


class Output:
    """The output folder, what the previous cook wrote in it (.cook-files) and what this one writes."""

    def __init__(self, path):
        self.path = path
        self.list_path = os.path.join(path, '.cook-files')
        self.logs = os.path.join(path, '.cook-logs')
        self.old = {}
        self.new = {}

    def open(self):
        err = output_problem(self.path)
        if err:
            raise CookError(err)
        if os.path.isfile(self.list_path):
            try:
                with open(self.list_path) as f:
                    data = json.load(f)
                if data.get('version') == RECORD_VERSION:
                    self.old = data.get('files', {})
            except (ValueError, OSError):
                self.old = {}
        shutil.rmtree(self.logs, ignore_errors=True)
        os.makedirs(self.logs)
        # What an interrupted cook left half written.
        for p, _ in walk_files(self.path):
            if p.endswith('.cook-part'):
                os.remove(p)

    def abs(self, rel):
        return os.path.join(self.path, *rel.split('/'))

    def log(self, step):
        return open(os.path.join(self.logs, step + '.log'), 'a', encoding='utf-8', newline='\n')

    def current(self, rel, source, recipe):
        """The previous cook's record of rel when it was made from this source in this way and is still there."""
        old = self.old.get(rel)
        if not old or old.get('source') != source or old.get('recipe') != recipe:
            return None
        try:
            st = os.stat(self.abs(rel))
        except OSError:
            return None
        if st.st_size != old.get('size') or int(st.st_mtime) != old.get('mtime'):
            return None
        return old

    def keep(self, prefixes):
        """Keeps the previous cook's files below these folders (a skipped step)."""
        for rel, rec in self.old.items():
            if rel.startswith(prefixes) and rel not in self.new and os.path.isfile(self.abs(rel)):
                self.new[rel] = rec

    def save(self, finished):
        """Writes .cook-files: this cook's files, and with finished=False (an interrupted or failed cook) the previous
        cook's too, which a next run may still use; finished removes the files the cook no longer writes."""
        files = dict(self.new)
        if finished:
            for rel in sorted(set(self.old) - set(self.new)):
                p = self.abs(rel)
                if os.path.isfile(p):
                    os.remove(p)
            self.prune()
        else:
            for rel, rec in self.old.items():
                files.setdefault(rel, rec)
        part = self.list_path + '.cook-part'
        with open(part, 'w', newline='\n') as f:
            json.dump({'version': RECORD_VERSION, 'files': files}, f, indent=0, sort_keys=True)
        os.replace(part, self.list_path)

    def prune(self):
        """Removes the folders left empty by removed files."""
        for dirpath, dirs, files in sorted(os.walk(self.path), key=lambda e: -len(e[0])):
            if dirpath != self.path and not os.listdir(dirpath) and not dirpath.startswith(self.logs):
                try:
                    os.rmdir(dirpath)
                except OSError:
                    pass


# ------------------------------------------------------------------------------------------------------------
# The cook's work
# ------------------------------------------------------------------------------------------------------------

def same_content(a, b):
    """Whether two files hold the same: the same package once loaded (cookpackages.content_digest: LZO, zlib or
    Zstandard chunks alike), or the same bytes."""
    if a.lower().endswith(PACKAGE_EXT) and b.lower().endswith(PACKAGE_EXT):
        return cookpackages.content_digest(a) == cookpackages.content_digest(b)
    return os.path.getsize(a) == os.path.getsize(b) and cookjobs.sha256(a) == cookjobs.sha256(b)


class Entry:
    def __init__(self, place, src, n, tc=False):
        self.place, self.src, self.n, self.tc = place, src, n, tc

    @property
    def area(self):
        """'published', 'config', 'localization', 'game' (the game's own UTGame/CookedPC), 'tc' (a total conversion's
        folder), 'help' (Help or Misc) or 'other'."""
        low = self.place.lower()
        if self.tc:
            return 'tc'
        for prefix, area in (('utgame/published/', 'published'), ('utgame/config/', 'config'),
                             ('utgame/localization/', 'localization'), ('utgame/cookedpc/', 'game'),
                             (HELP.lower() + '/', 'help'), (MISC.lower() + '/', 'help')):
            if low.startswith(prefix):
                return area
        return 'other'


class Installed:
    """The mods and maps installed one after the other into one user folder (the game folder): the place of each
    file, the source it came from, and the cook's notes on the way (COOK.txt)."""

    def __init__(self):
        self.files = {}         # place, lower case -> Entry
        self.spelling = {}      # folder, lower case -> its spelling
        self.inputs = []        # what each input is called in the notes
        self.notes = []
        self.tcs = {}           # a total conversion's folder, lower case -> its spelling
        self.problems = []      # packages that would land nowhere the engine reads

    def place(self, rel):
        parts = rel.split('/')
        out = []
        for i, part in enumerate(parts[:-1]):
            key = '/'.join(p.lower() for p in parts[:i + 1])
            if key not in self.spelling:
                parent = '/'.join(p.lower() for p in parts[:i])
                name = SPELLING.get(parent, {}).get(part.lower(), part)
                if parent in self.tcs:
                    name = TC_SPELLING.get(part.lower(), part)
                if parent == 'utgame/localization' or (i == 2 and parts[0].lower() in self.tcs
                                                       and parts[1].lower() == 'localization'):
                    name = part.upper()          # (INT, DEU: the language folders)
                self.spelling[key] = name
            out.append(self.spelling[key])
        return '/'.join(out + parts[-1:])

    @staticmethod
    def root_place(rel, help_folders):
        """Where a file outside the game's folders goes: Help (a document, or a folder holding one) or Misc."""
        top = rel.split('/')[0]
        if '/' not in rel:
            return '%s/%s' % (HELP if os.path.splitext(rel)[1].lower() in HELP_EXT else MISC, rel)
        return '%s/%s' % (HELP if top.lower() in help_folders else MISC, rel)

    @staticmethod
    def generated_ini(rel, lows):
        """Whether rel is an ini the engine generates in a total conversion's folder (its Config, else its root) from
        the Default ini beside it."""
        parts = rel.split('/')
        name = parts[-1].lower()
        folder = '/'.join(parts[:-1]).lower()
        if name not in GENERATED_INIS or not (len(parts) == 2 or (len(parts) == 3 and parts[1].lower() == 'config')):
            return False
        return '%s/default%s' % (folder, name[len(GAME_NAME):]) in lows

    def add(self, label, files, tcs=()):
        """Installs one input: files is [(path, its place below the user folder)], tcs the total conversions'
        folders at its root."""
        n = len(self.inputs)
        self.inputs.append(label)
        for name in tcs:
            self.tcs.setdefault(name.lower(), name)
            self.notes.append('total conversion: %s of %s (UT3.exe -mod=..\\%s)' % (name, label, self.tcs[name.lower()]))
        lows = {rel.lower() for _, rel in files}
        help_folders = {rel.split('/')[0].lower() for _, rel in files
                        if '/' in rel and os.path.splitext(rel)[1].lower() in HELP_EXT}
        for path, rel in files:
            low = rel.split('/')[-1].lower()
            if low in NEVER_NAMES or os.path.splitext(low)[1] in NEVER_EXT:
                self.notes.append('left out: %s of %s (no build reads it)' % (rel, label))
                continue
            top = rel.split('/')[0].lower()
            tc = '/' in rel and top in self.tcs
            if tc and low.endswith(NO_BUILD_READS_SUFFIX):
                self.notes.append('left out: %s of %s (the Direct3D 10 shader cache: no build reads it)' % (rel, label))
                continue
            if tc and self.generated_ini(rel, lows):
                self.notes.append('left out: %s of %s (the engine makes it there from Default%s at its first start)' % (
                    rel, label, rel.split('/')[-1][len(GAME_NAME):]))
                continue
            if top not in GAME_FOLDERS and not tc:
                moved = self.root_place(rel, help_folders)
                if rel.lower().endswith(PACKAGE_EXT):
                    self.problems.append('%s of %s: a package outside UTGame and the total conversions\' folders, '
                                         'which the engine never reads' % (rel, label))
                if top not in (HELP.lower(), MISC.lower()):
                    self.notes.append('moved: %s of %s to %s (the game folder\'s root holds the game\'s folders)' % (
                        rel, label, moved))
                    rel = moved
            place = self.place(rel)
            if place.lower().startswith(PUBLISHED.lower()) and '/' not in place[len(PUBLISHED):]:
                moved = self.place(PUBLISHED + 'CustomMaps/' + place[len(PUBLISHED):])
                self.notes.append('moved: %s of %s to %s (a game folder reads Published/CookedPC by its '
                                  'sub-folders only)' % (place, label, moved))
                place = moved
            old = self.files.get(place.lower())
            if old:
                self.notes.append('replaced: %s of %s by %s\'s (%s)' % (
                    old.place, self.inputs[old.n], label, 'the same' if same_content(old.src, path) else 'different'))
                place = old.place
            self.files[place.lower()] = Entry(place, path, n, tc)

    def against(self, game, cooked, first):
        """Leaves out the files of input first and later that the game folder (game) has: a mod's copy of one of its
        inis, texts or packages. cooked: game is a cooked game folder, whose every file stays; else an install,
        whose Config, Localization and CookedPC stay (its Published is input 0)."""
        for key in sorted(self.files):
            e = self.files[key]
            if e.n < first or (not cooked and e.area not in ('config', 'localization', 'game')):
                continue
            there = find_ci(game, e.place)
            if not there or not os.path.isfile(there):
                continue
            del self.files[key]
            self.notes.append('in the game folder: %s of %s: %s' % (
                e.place, self.inputs[e.n], 'the same file is there' if same_content(e.src, there) else
                'the game folder\'s is kept, the mod\'s differs'))

    def package_names(self, game_packages):
        """Notes the package names met in more than one place, the game folder's packages (game_packages: their
        places) among them: the engine finds a package by its name."""
        names = {}
        for e in self.files.values():
            if e.place.lower().endswith(PACKAGE_EXT):
                names.setdefault(os.path.splitext(e.place.split('/')[-1])[0].lower(), []).append(e.place)
        mods = set(names)
        for rel in game_packages:
            stem = os.path.splitext(rel.split('/')[-1])[0].lower()
            if stem in mods:
                names[stem].append(rel)
        for stem in sorted(names):
            places = sorted({p.lower(): p for p in names[stem]}.values())
            # (two total conversions' packages never load in one run: only the game's and one conversion's meet)
            tcs = {p.split('/')[0].lower() for p in places} & set(self.tcs)
            plain = [p for p in places if p.split('/')[0].lower() not in tcs]
            runs = [plain] + [plain + [p for p in places if p.split('/')[0].lower() == t] for t in tcs]
            if any(len(run) > 1 for run in runs):
                game = [p for p in places if p.lower().startswith('utgame/cookedpc/')]
                self.notes.append('package name %s in %s: %s' % (stem, ', '.join(places), (
                    'the engine loads %s (UTGame/CookedPC comes before the mods\' folders)' % game[0]) if len(game) == 1
                    else 'which one the engine loads depends on the order it finds them'))

    def entries(self):
        return [self.files[k] for k in sorted(self.files)]


def install_mods(args):
    """The install's own mods and maps (UTGame/Published), then each --published input's, as installing them in that
    order into the game folder leaves them."""
    inst = Installed()
    src = os.path.abspath(args.input) if args.input else None
    if src:
        published = find_ci(src, 'UTGame/Published')
        files = [(p, 'UTGame/Published/' + r) for p, r in walk_files(published)] if published else []
        tcs = tc_folders(src)
        for name in tcs:
            files += [(p, name + '/' + r) for p, r in walk_files(os.path.join(src, name))]
        inst.add('the install', files, tcs)
    for k, d in enumerate(args.published):
        inst.add('published %d' % (k + 1), walk_files(os.path.abspath(d)), tc_folders(os.path.abspath(d)))
    game = src or (os.path.abspath(args.onto) if args.onto else None)
    if game and args.published:
        inst.against(game, cooked=not src, first=1 if src else 0)
    if inst.files:
        packages = []
        for sub in ('UTGame/CookedPC', 'UTGame/Published') if game else ():
            there = find_ci(game, sub)
            packages += [sub + '/' + r for _, r in walk_files(there) if r.lower().endswith(PACKAGE_EXT)] if there else []
        inst.package_names(packages)
    return inst


class Job:
    def __init__(self, kind, src, rel, source, recipe, opts, cost):
        self.kind, self.src, self.rel, self.source, self.recipe, self.opts, self.cost = \
            kind, src, rel, source, recipe, opts, cost


def plan(args, out):
    """Every file of the game folder as a job, by stage, and the notes on the mods' files: (files, converted, notes).
    Without --in, only the mods' files."""
    src = os.path.abspath(args.input) if args.input else None
    files, conv = [], []
    link = bool(args.link)
    copy_recipe = 'link' if link else 'copy'

    def add(lst, kind, path, rel, recipe, cost, opts=None, origin='in'):
        if origin == 'in':
            source = 'in:' + os.path.relpath(path, src).replace(os.sep, '/')
        elif origin == 'repo':
            source = 'repo:' + os.path.relpath(path, REPO).replace(os.sep, '/')
        else:
            source = 'file:' + os.path.abspath(path)
        st = os.stat(path)
        source += ':%d:%d' % (st.st_size, int(st.st_mtime))
        o = {'link': link and origin != 'repo'}
        o.update(opts or {})
        lst.append(Job(kind, path, rel, source, recipe, o, cost))

    # Stage 3: the small files.
    if src:
        for d in REPO_ENGINE:
            for p, r in walk_files(os.path.join(REPO, 'Engine', d)):
                add(files, 'copy', p, 'Engine/%s/%s' % (d, r), 'copy', 0, origin='repo')
        for p, r in walk_files(CONTENT):
            if r == 'README.md':
                continue
            if r == PAIRS and args.program_pairs:
                p = args.program_pairs
            add(files, 'copy', p, r, 'copy', 0, origin='file' if p == args.program_pairs else 'repo')
            if r == PAIRS:
                # (the list a player's own play grows and the page keeps for them, and the list that only ever comes
                # from the cook: a returning visitor's kept list is older than a newer build's)
                add(files, 'copy', p, 'UTGame/GLCache/ShippedPairs.bin', 'copy', 0,
                    origin='file' if p == args.program_pairs else 'repo')
        stats = find_ci(src, 'Engine/Stats')
        if stats:
            for p, r in walk_files(stats):
                add(files, 'copy', p, 'Engine/Stats/' + r, 'copy', 0, {'link': False})
        config = find_ci(src, 'UTGame/Config')
        for f in sorted(os.listdir(config)):
            if f.lower().endswith('.ini') and f.lower() not in GENERATED_INIS:
                add(files, 'copy', os.path.join(config, f), 'UTGame/Config/' + f, 'copy', 0, {'link': False})
        for sub in ('Localization', 'Splash'):
            d = find_ci(src, 'UTGame/' + sub)
            if d:
                for p, r in walk_files(d):
                    add(files, 'copy', p, 'UTGame/%s/%s' % (sub, r), 'copy', 0, {'link': False})
    if args.demos:
        for p, r in walk_files(args.demos):
            if r.lower().endswith('.demo') and '/' not in r:
                add(files, 'copy', p, 'UTGame/Demos/' + r, 'copy', 0, origin='file')

    # Stage 4: the packages and the movies; the mods' inis, text and readmes outside Published are stage 3's.
    recipe = 'zstd-%d' % args.level
    opts = {'level': args.level}
    mods = install_mods(args)
    if mods.problems:
        raise CookError('%d package(s) of the inputs would land nowhere the engine reads (a total conversion\'s '
                        'folder holds a Published folder):\n  %s' % (len(mods.problems), '\n  '.join(mods.problems)))
    ffmpeg = {'ffmpeg': shutil.which('ffmpeg'), 'ffprobe': shutil.which('ffprobe')}
    for e in mods.entries():
        origin = 'in' if e.n == 0 and src else 'file'
        low = e.place.lower()
        if e.area == 'tc' and low.endswith(PACKAGE_EXT):
            if 'packages' not in args.skip:
                add(conv, 'package', e.src, e.place, recipe, os.path.getsize(e.src), opts, origin=origin)
        elif e.area == 'tc' and low.endswith('.bik'):
            if 'movies' not in args.skip:
                add(conv, 'movie', e.src, e.place[:-4] + '.webm', cookjobs.MOVIE_RECIPE, os.path.getsize(e.src) * 40,
                    ffmpeg, origin=origin)
        elif e.area == 'tc' and low.endswith('.webm') and low[:-5] + '.bik' in mods.files:
            continue        # (the movie's own WebM is made from its Bink)
        elif e.area not in ('published', 'game'):
            add(files, 'copy', e.src, e.place, 'copy', 0, {'link': False}, origin=origin)
        elif 'packages' in args.skip:
            continue
        elif e.place.lower().endswith(PACKAGE_EXT):
            add(conv, 'package', e.src, e.place, recipe, os.path.getsize(e.src), opts, origin=origin)
        else:
            add(conv, 'copy', e.src, e.place, copy_recipe, os.path.getsize(e.src) // 20, origin=origin)
    if 'packages' not in args.skip:
        if src:
            cooked = find_ci(src, 'UTGame/CookedPC')
            for p, r in walk_files(cooked):
                if r.split('/')[-1] in LEFT_OUT or os.path.exists(os.path.join(CONTENT, 'UTGame', 'CookedPC',
                                                                               *r.split('/'))):
                    continue        # (what no build reads, and what Content/ replaces)
                size = os.path.getsize(p)
                if r.lower().endswith(PACKAGE_EXT):
                    add(conv, 'package', p, 'UTGame/CookedPC/' + r, recipe, size, opts)
                else:
                    add(conv, 'copy', p, 'UTGame/CookedPC/' + r, copy_recipe, size // 20)
        if args.shader_cache:
            add(conv, 'copy', args.shader_cache, 'UTGame/CookedPC/ShippedShaderCache-PC-D3D-SM3.upk', 'copy', 0,
                origin='file')
        if args.custom_maps:
            for p, r in walk_files(args.custom_maps):
                if '/' not in r:
                    add(conv, 'package', p, 'UTGame/CookedPC/CustomMaps/' + r, recipe, os.path.getsize(p), opts,
                        origin='file')
    if 'movies' not in args.skip and src:
        movies = find_ci(src, 'UTGame/Movies')
        names = {r.lower() for _, r in walk_files(movies)} if movies else set()
        for p, r in walk_files(movies) if movies else []:
            low = r.lower()
            if low.endswith('.webm') and low[:-5] + '.bik' not in names:
                # (a folder cooked before: its movies are WebM already)
                add(conv, 'copy', p, 'UTGame/Movies/' + r, copy_recipe, 0)
            elif low.endswith('.bik'):
                # (VP9 at this quality takes far longer per byte than Zstandard: the movies start first)
                add(conv, 'movie', p, 'UTGame/Movies/' + r[:-4] + '.webm', cookjobs.MOVIE_RECIPE,
                    os.path.getsize(p) * 40, {'ffmpeg': shutil.which('ffmpeg'), 'ffprobe': shutil.which('ffprobe')})
            elif low.endswith('.txt'):
                add(files, 'copy', p, 'UTGame/Movies/' + r, 'copy', 0, {'link': False})
    notes = ['%s: %s' % (label, os.path.abspath(d)) for label, d in zip(mods.inputs[1 if src else 0:], args.published)]
    args.tc_names = sorted(mods.tcs.values())
    return files, conv, notes + mods.notes


def space_problem(args, out, conv):
    """Whether the disk has room for what this cook writes anew."""
    need = 0
    for j in conv:
        if out.current(j.rel, j.source, j.recipe):
            continue
        size = os.path.getsize(j.src)
        if j.kind == 'movie':
            need += size // 3
        elif not j.opts.get('link') or j.kind == 'package':
            need += size
    need += 64 << 20
    free = shutil.disk_usage(out.path).free
    if free < need:
        return 'the output\'s disk has %.1f GB free, the cook needs about %.1f GB' % (free / 1e9, need / 1e9)
    return None


def run_files(out, jobs, log):
    """Stage 3, in this process: small copies."""
    done = 0
    for j in jobs:
        rec = out.current(j.rel, j.source, j.recipe)
        if rec is None:
            _, res, _ = cookjobs.work((j.kind, j.src, out.abs(j.rel), j.opts))
            rec = {'source': j.source, 'recipe': j.recipe, 'size': res['size'], 'mtime': res['mtime'],
                   'sha256': res['sha256']}
            done += 1
        out.new[j.rel] = rec
    say('  %d files, %d of them new or changed' % (len(jobs), done))
    log.write('files: %d, %d new or changed\n' % (len(jobs), done))


def size_text(n):
    """'512 KB', '3.4 MB'."""
    return '%d KB' % max(1, round(n / 1024)) if n < 1048576 else '%.1f MB' % (n / 1048576)


def run_conversions(args, out, jobs, log):
    """Stage 4: the packages and movies, --jobs at once in worker processes, the costliest first. Returns the
    failures."""
    todo, kept = [], 0
    for j in jobs:
        rec = out.current(j.rel, j.source, j.recipe)
        if rec is None:
            todo.append(j)
        else:
            out.new[j.rel] = rec
            kept += 1
    if kept:
        say('  %d of %d files are as an earlier cook made them' % (kept, len(jobs)))
    todo.sort(key=lambda j: -j.cost)
    counts = {k: cookprogress.Count(k, sum(1 for j in todo if j.kind == k)) for k in ('package', 'movie', 'copy')}
    names = {'package': 'package', 'movie': 'movie', 'copy': 'file'}
    for k, c in counts.items():
        c.what = names[k]
    failures = []
    stats = {'package': [0, 0, 0], 'movie': [0, 0, 0], 'copy': [0, 0, 0]}   # count, bytes before, bytes after
    packages_log = out.log('packages')
    logs = {'package': packages_log, 'movie': out.log('movies'), 'copy': packages_log}
    pool = concurrent.futures.ProcessPoolExecutor(max_workers=args.jobs)
    running = {}
    pending = list(todo)
    try:
        while pending or running:
            while pending and len(running) < args.jobs:
                j = pending.pop(0)
                counts[j.kind].start(j.rel)
                running[pool.submit(cookjobs.work, (j.kind, j.src, out.abs(j.rel), j.opts))] = j
            done, _ = concurrent.futures.wait(running, return_when=concurrent.futures.FIRST_COMPLETED)
            for fut in done:
                j = running.pop(fut)
                try:
                    _, res, secs = fut.result()
                except Exception as ex:
                    failures.append((j.rel, str(ex)))
                    logs[j.kind].write('%s: FAILED: %s\n' % (j.rel, ex))
                    cookprogress.line('FAILED %s: %s' % (j.rel, ex))
                    continue
                out.new[j.rel] = {'source': j.source, 'recipe': j.recipe, 'size': res['size'], 'mtime': res['mtime'],
                                  'sha256': res['sha256']}
                before = os.path.getsize(j.src)
                s = stats[j.kind]
                s[0] += 1
                s[1] += before
                s[2] += res['size']
                note = res['note'] or ''
                if res['kind'] == 'zstd':
                    note = '%s -> %s' % (size_text(before), size_text(res['size']))
                elif j.kind == 'movie':
                    note = '%s -> %s, %s' % (size_text(before), size_text(res['size']), note)
                logs[j.kind].write('%s: %s (%s), %.1f s\n' % (j.rel, res['kind'], note, secs))
                counts[j.kind].end(j.rel, secs, note)
    except BaseException:
        for fut in running:
            fut.cancel()
        pool.shutdown(wait=True, cancel_futures=True)
        raise
    pool.shutdown(wait=True)
    for f in set(logs.values()):
        f.close()
    for k, (n, before, after) in stats.items():
        if n:
            line = '%s: %d, %.0f MB -> %.0f MB' % ({'package': 'packages', 'movie': 'movies', 'copy': 'other files'}[k],
                                                    n, before / 1048576, after / 1048576)
            say('  ' + line)
            log.write(line + '\n')
    return failures


def tool_version():
    if os.path.exists(os.path.join(REPO, '.git')) and shutil.which('git'):     # (a file in a worktree)
        r = subprocess.run(['git', '-C', REPO, 'describe', '--tags', '--always', '--dirty'], stdout=subprocess.PIPE,
                           stderr=subprocess.DEVNULL)
        if r.returncode == 0:
            return 'engine-ut3 ' + r.stdout.decode().strip()
    return 'engine-ut3 (no git)'


def write_record(args, out, notes, tools):
    lines = ['cook.py %s' % ' '.join('"%s"' % a if ' ' in a else a for a in args.rest),
             'input: %s' % (os.path.abspath(args.input) if args.input else 'none: the mods below, for the cooked game '
                            'folder %s' % (os.path.abspath(args.onto) if args.onto else '(not named)')),
             'date: %s' % datetime.datetime.now().isoformat(timespec='seconds'),
             'tools: %s, %s' % (tool_version(), tools)] + notes
    with open(out.abs('COOK.txt'), 'w', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')
    rels = sorted(r for r in out.new if r not in ('MANIFEST.sha256', 'COOK.txt'))
    with open(out.abs('MANIFEST.sha256'), 'w', newline='\n') as f:
        for rel in rels:
            f.write('%s  ./%s\n' % (out.new[rel]['sha256'], rel))
    for rel in ('COOK.txt', 'MANIFEST.sha256'):
        st = os.stat(out.abs(rel))
        out.new[rel] = {'source': 'cook', 'recipe': 'record', 'size': st.st_size, 'mtime': int(st.st_mtime),
                        'sha256': cookjobs.sha256(out.abs(rel))}


def report(problems):
    for what, why, how in problems:
        say('  missing: %s\n    for: %s\n    get it: %s' % (what, why, how))


def check_tools_step(args):
    STAGES.start(1)
    problems = check_tools(args)
    report(problems)
    if problems:
        raise CookError('%d tool(s) missing: install them and run again' % len(problems))
    say('  %s: ok' % tools_line(args))


def ask(args):
    while not args.input:
        say()
        p = input('Drag the folder UT3 is installed in into this window and press Enter (Enter alone quits): ') \
            .strip().strip('"')
        if not p:
            return False
        if os.path.isdir(p):
            args.input = p
        else:
            say('  there is no folder %s' % p)
    default = os.path.join(REPO, 'UT3')
    while not args.out and not args.check:
        say()
        p = input('The game folder to make (Enter: %s): ' % default).strip().strip('"') or default
        err = output_problem(p)
        if err:
            say('  ' + err)
        else:
            args.out = p
    say()
    return True


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--in', dest='input', help='the folder UT3 is installed in')
    ap.add_argument('--out', help='the game folder to write')
    ap.add_argument('--jobs', type=int, default=max(1, (os.cpu_count() or 2) - 1))
    ap.add_argument('--skip', default='', help='comma list of steps to leave out: packages, movies')
    ap.add_argument('--link', action='store_true', help='hard links for the files the cook does not change')
    ap.add_argument('--level', type=int, default=19, help='the Zstandard level')
    ap.add_argument('--shader-cache', default='', help='ShippedShaderCache-PC-D3D-SM3.upk to put into CookedPC')
    ap.add_argument('--program-pairs', default='', help='another shader pair list than Content/\'s')
    ap.add_argument('--custom-maps', default='', help='a folder of maps for UTGame/CookedPC/CustomMaps')
    ap.add_argument('--demos', default='', help='a folder of demos for UTGame/Demos')
    ap.add_argument('--published', action='append', default=[],
                    help='a mod as its archive installs it into a user folder (again for each, in install order)')
    ap.add_argument('--onto', default='', help='without --in: the cooked game folder the mods go into')
    ap.add_argument('--check', action='store_true', help='a dry run of the tools and the input\'s checks')
    ap.add_argument('--ask', action='store_true', help='ask for the folders not given (cook.cmd does this)')
    args = ap.parse_args()
    args.skip = {s for s in args.skip.split(',') if s}
    if args.skip - {'packages', 'movies'}:
        ap.error('--skip takes packages and movies')
    if args.jobs < 1:
        ap.error('--jobs is at least 1')
    if not 1 <= args.level <= 22:
        ap.error('--level is 1 to 22')
    if args.onto and args.input:
        ap.error('--onto is for a cook of mods alone, without --in')
    if not args.input and not args.ask and (args.program_pairs or args.onto and not args.published):
        ap.error('--program-pairs needs --in; --onto needs --published')
    if not args.check and not args.ask and not (args.out and (args.input or args.published)):
        ap.error('--in and --out are needed (or --published and --out, or --check, or --ask)')
    if not args.input and not args.ask and not any(tc_movies(os.path.abspath(d)) for d in args.published):
        args.skip.add('movies')         # (only an install and a total conversion have movies)
    args.rest = [a for a in sys.argv[1:]]
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, 'reconfigure'):
            stream.reconfigure(errors='replace')
    tee = Tee(sys.stdout)
    sys.stdout = tee
    try:
        if args.ask:
            check_tools_step(args)
            if not ask(args):
                return 0
        else:
            check_tools_step(args)
        if not args.input and not args.published:
            say('check: ok (--in <UT3 folder> checks the input too)')
            return 0
        STAGES.start(2)
        problems, notes = check_input(args)
        if not problems and 'movies' not in args.skip:
            err = try_movie(args)
            if err:
                problems.append('ffmpeg could not read the movies: %s (%s)' % (err, ffmpeg_hint()))
        for n in notes:
            say('  ' + n)
        for p in problems:
            say('  problem: ' + p)
        if problems:
            raise CookError('the input does not fit')
        if args.input:
            say('  input: %s' % os.path.abspath(args.input))
        for k, d in enumerate(args.published):
            say('  published %d: %s' % (k + 1, os.path.abspath(d)))
        if args.check:
            say('check: ok')
            return 0

        out = Output(os.path.abspath(args.out))
        out.open()
        tee.log = out.log('cook')
        tee.log.write('cook.py %s\n' % ' '.join(args.rest))
        files, conv, mod_notes = plan(args, out)
        if mod_notes:
            with out.log('published') as log:
                log.write(''.join(n + '\n' for n in mod_notes))
            counts = ['%s %d' % (k, sum(1 for n in mod_notes if n.startswith(k))) for k in
                      ('replaced', 'in the game folder', 'moved', 'left out', 'package name')]
            say('  mods: %s (%s)' % (', '.join(c for c in counts if not c.endswith(' 0')),
                                     os.path.join(out.logs, 'published.log')))
        notes += mod_notes
        err = space_problem(args, out, conv)
        if err:
            raise CookError(err)
        finished = False
        try:
            STAGES.start(3)
            with out.log('files') as log:
                run_files(out, files, log)
            STAGES.start(4, ' (%d at once)' % args.jobs if not args.skip >= {'packages', 'movies'} else
                         ' (skipped: an earlier cook\'s files stay)')
            tcs = tuple(n + '/' for n in args.tc_names)
            if 'packages' in args.skip:
                out.keep(('UTGame/CookedPC/', 'UTGame/Published/') + tcs)
            if 'movies' in args.skip:
                out.keep(('UTGame/Movies/',) + tuple(n + 'Movies/' for n in tcs))
            with out.log('summary') as log:
                failures = run_conversions(args, out, conv, log)
            if failures:
                for rel, why in failures:
                    say('  failed: %s: %s' % (rel, why))
                raise CookError('%d file(s) failed (logs: %s); the rest is kept: run the cook again' % (
                    len(failures), out.logs))
            STAGES.start(5)
            write_record(args, out, notes + ['jobs: %d at once' % args.jobs], tools_line(args))
            finished = True
            STAGES.end()
        finally:
            out.save(finished)
        say('done in %s: %s (%d files)' % (STAGES.total(), out.path, len(out.new)))
        return 0
    except CookError as ex:
        say('cook.py: %s' % ex)
        return 1
    except OSError as ex:
        say('cook.py: ' + os_error_help(ex))
        return 1
    except (KeyboardInterrupt, EOFError):
        say()
        say('cook.py: stopped; what was finished is kept, and the next run goes on from there')
        return 1
    finally:
        sys.stdout = tee.stream
        if tee.log:
            tee.log.close()


if __name__ == '__main__':
    sys.exit(main())
