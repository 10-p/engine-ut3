# Cooking the game folder

The engine runs from a game folder: the retail game's packages, settings, text and movies in the formats every build
reads (Windows, Linux and the page), and the engine's own files. `cook.py` makes that folder from your installed copy
of Unreal Tournament 3: Steam, the DVD or the Black edition, **patched to 2.1**, with or without the Titan Pack. The
install is only read.

## What you need

- **Python 3.8 or newer** with Zstandard: Python 3.14 and newer have it built in; for an older Python,
  `python3 -m pip install zstandard` (Windows: `py -3 -m pip install zstandard`).
- **ffmpeg and ffprobe** on PATH, with Bink decoding and the libvpx-vp9 and libopus encoders (the usual builds have
  them: Debian/Ubuntu `sudo apt install ffmpeg`, Fedora `ffmpeg` from RPM Fusion, Arch `sudo pacman -S ffmpeg`,
  macOS `brew install ffmpeg`, Windows `winget install Gyan.FFmpeg`). Only the movies need it (`--skip movies`).
- **This repository**: the cook takes the engine's `Engine/` folders and `Content/` from it, so it runs from its
  place in `tools/`.
- About **7 GB** free for the game folder.

Optional: `python-lzo` (`pip install python-lzo`) or the system's liblzo2 reads LZO faster than the cook's own
decoder; the result is the same.

## Quick steps

Linux and macOS:

```bash
python3 tools/cook.py --check --in "/path/to/Unreal Tournament 3"     # the tools and the install; writes nothing
python3 tools/cook.py --in "/path/to/Unreal Tournament 3" --out ~/UT3
```

Windows: double-click `tools\cook.cmd`, or drop the folder UT3 is installed in onto it. It checks Python and ffmpeg
first and names what is missing, then asks for the install folder (drag it into the window) and the game folder
(Enter: `UT3` in the repository), and cooks. In a Command Prompt, `tools\cook.cmd --in "C:\Program Files
(x86)\Steam\steamapps\common\Unreal Tournament 3" --out C:\UT3` takes the options below.

The cook shows each stage and every file it works on (`processing package 12 of 455: ...`). It runs `--jobs` files at
once, each on one processor, the longest first (the campaign's cinematics, then the largest packages). With seven
jobs it takes about 35 minutes, most of it the campaign's intro, which alone takes half an hour to encode on one
processor; fewer processors take longer.

## What it makes

| In the game folder | From | How |
|---|---|---|
| `UTGame/CookedPC/**` | the install's packages | the packages stored as LZO chunks (maps, script, startup and character packages) stored again with Zstandard, level 19: once loaded, the package is the same byte for byte, and every one is read back before it is kept. The others are copied. The Direct3D 10 shader cache is left out. |
| `UTGame/Movies/*.webm`, `*.txt` | the install's Bink movies | VP9 pictures and Opus sound in WebM, every sound track kept, pictures at most 1280 wide; the subtitle timings copied. The native builds play Bink too, the page only WebM. |
| `UTGame/Config`, `Localization`, `Splash`, `Engine/Stats` | the install | copied |
| `Engine/Config`, `Shaders`, `Localization` | this repository | copied: the engine's own, not the install's |
| `Binaries/wxRC`, `wxRes`, `EditorRes`, `UTGame/CookedPC/OnlineSubsystemPC.u`, `UTGame/GLCache/` | this repository's `Content/` | copied (`Content/README.md`) |
| `COOK.txt`, `MANIFEST.sha256` | the cook | what it was cooked from and with which tools; every file's SHA-256 |

The engine's binaries are not part of the cook: put a build's into `Binaries/` (`BUILD.md`).

## Cooking again

The output folder keeps the cook's record (`.cook-files`). A second cook into it does again only what changed: a
source file, the repository's files, or how a file is made. It removes the files it no longer makes and leaves the
rest alone (the inis, logs and saves the engine writes). A cook stopped half way (Ctrl+C, a closed window, a full
disk) keeps what it finished: run the same command again and it goes on. Logs of the last cook are in `.cook-logs/`.

## Options

| Option | |
|---|---|
| `--jobs N` | files converted at once, each on one processor (default: the processors less one) |
| `--skip movies` / `--skip packages` | leave that step out; an earlier cook's files stay |
| `--link` | hard links instead of copies for the files the cook does not change: the game folder then shares them with the install (editing one edits the other) |
| `--level N` | the Zstandard level (default 19) |
| `--shader-cache FILE` | a shader cache of mods' materials (`ShippedShaderCache-PC-D3D-SM3.upk`, `tools/dev/shader-pass.sh`) into `UTGame/CookedPC` |
| `--program-pairs FILE` | another shader pair list than the repository's |
| `--custom-maps DIR` | maps of your own, cooked like the game's packages, into `UTGame/CookedPC/CustomMaps` |
| `--demos DIR` | recorded demos (`*.demo`) into `UTGame/Demos` |
| `--check` | the tools (and, with `--in`, the install) only; nothing is written |
| `--ask` | asks for the folders not given (what `cook.cmd` does without options) |

## The textures' own files, for the page

A cooked package keeps its textures up to 64x64 and reads their larger levels from the packages they came from. A
page keeps whole files, so the page's game folder also holds those levels as one file per texture, which
`cooksplitmips.py` makes from cook outputs, after `cook.py`:

```
python3 tools/cooksplitmips.py --in ~/UT3 [--in <a mods' cook>]... --out <folder> [--jobs N] [--dry-run]
```

It reads every cooked package of the inputs' `UTGame/CookedPC` and `UTGame/Published/CookedPC` (a later `--in` over an
earlier one at the same place) and writes `<folder>/UTGame/SplitMips/<package>/<identity><offset>.mip`: the bytes of
the package a texture came from, from its first level stored there to the end of its last, with that package's
modification time; `SplitMips/SplitMips.txt`, which tells the page's engine the folder is there; and `COOK.txt` and
`MANIFEST.sha256` as `cook.py` writes them. The package is found by name, the one with the identity the reader
recorded first; a reader whose package has other bytes at the recorded offsets (cooked against another build of it)
is left to read the package, and `COOK.txt` lists those. The same inputs give the same files: a second run writes only
what differs and removes what no reader names. The folder goes beside `UTGame/CookedPC` in the page's game folder;
only the page reads it (`UTexture2D::CreateResource`, `FindSplitMipFile`), and only once the page has the file.

## The files

`cook.py` (the stages), `cookjobs.py` (one job: a copy, a package, a movie), `cookpackages.py` (the package format:
the chunk table, LZO, Zstandard; `cookpackages.py --selftest <packages>` compares the LZO decoders),
`cookprogress.py` (the progress lines), `cook.cmd` (Windows), `cooksplitmips.py` (the textures' own files).
