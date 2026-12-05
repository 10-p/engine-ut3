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
| `UTGame/Published/**` | the install's mods and maps, and each `--published` one's | where each archive installs them: packages cooked as the game's are, the mods' inis and text copied |
| `<Conversion>/**` | a total conversion's folder, in the install or in a `--published` input | at the same place: packages cooked as the game's are, Bink movies to WebM, the rest copied ([Total conversions](#total-conversions)) |
| `Help/**`, `Misc/**` | what an input has at its root besides the game's folders | documents, and the folders holding one, in `Help`; the rest in `Misc`; names kept |
| `COOK.txt`, `MANIFEST.sha256` | the cook | what it was cooked from and with which tools; every file's SHA-256 |

The engine's binaries are not part of the cook: put a build's into `Binaries/` (`BUILD.md`).

## Mods and custom maps

A mod or a map pack installs into the player's user folder (`My Games\Unreal Tournament 3`): its packages under
`UTGame\Published\CookedPC\<folder>`, its inis in `UTGame\Config`, its text in `UTGame\Localization`, and for a few
mods some files into the game's own `UTGame\CookedPC`. Every build keeps its user files in the game folder (as
retail does with `-nohomedir`), so the cook puts each file at the same place in the game folder. The install's own
`UTGame/Published` is cooked with the rest; a mod that is not installed is given with `--published <folder>`, the
folder holding the mod as its archive installs it (its `UTGame` folder, and the readmes beside it), once for each
mod in the order they are installed:

```bash
python3 tools/cook.py --in "/path/to/Unreal Tournament 3" --out ~/UT3 --published ~/mods/warfareplus --published ~/mods/cbp3-vol1
python3 tools/cook.py --published ~/mods/warfareplus --onto ~/UT3 --out ~/UT3-mods      # the mods alone, for ~/UT3
```

- A later mod's file replaces an earlier one's, as on a player's disk; names are compared regardless of case, and a
  folder keeps the first spelling met.
- A file at the root of `UTGame/Published/CookedPC` goes into its `CustomMaps` folder: a game that keeps its user
  files in its own folder reads that folder by its sub-folders only, each one a mod (`DownloadableContent.cpp`).
- The game folder's inis, text and `UTGame/CookedPC` packages are kept: a mod's copy of one is compared (a package
  by its content once loaded, however it is stored) and left out.
- Programs and Windows' shell files (`.exe`, `.dll`, `.bat`, `.lnk`, `Thumbs.db`, ...) are left out.
- What an input has at its root besides `UTGame` and the total conversions' folders (readmes, manuals, a folder of
  pictures) goes into `Help` (documents, and folders holding one) or `Misc` (the rest), keeping its name: the game
  folder's root holds `Binaries`, `Engine`, `UTGame`, the conversions' folders, `Help`, `Misc` and the cook's record.
- A package that would land anywhere else (an input's root, a folder that is neither `UTGame` nor a conversion's,
  an install's other folders) stops the cook at its input check, so no package is left behind unseen.

Every replacement, comparison, move and package name met in two places is written to `COOK.txt` (and
`.cook-logs/published.log`). Without `--in` the output holds only what the mods add to the game folder `--onto`
names: its `UTGame` folder goes into that game folder, and its record (`COOK.txt`, `MANIFEST.sha256`, `.cook-files`)
stays beside it. The engine reads the shader cache of `--shader-cache` for the materials of mods that retail's cache
lacks.

## Total conversions

A total conversion is a folder beside `UTGame`, run with `UT3.exe -mod=..\<folder> -solomod` (retail 2.1; the engine
does the same, `appModDir`): its packages in `Published` (each folder of it installed as a mod, the whole folder
searched for packages), its inis in `Config` (its `Default*.ini` and `UT*.ini` of the main inis take the place of the
game's, so the engine generates and keeps them in its folder; its other inis are read as the game's of that name and
written back to it), its text in `Localization`, its movies in `Movies` (in place of the game's of the same name), its
local shader cache in `Shaders/ModShaderCache-PC-D3D-SM3.upk`, its splash in `Splash`. The archives install it into
the user folder (`My Games\Unreal Tournament 3\<folder>`), so `--published` takes a folder holding it, laid out the
same way; a conversion in the install's own folder is cooked with `--in`:

```bash
python3 tools/cook.py --published ~/tc/renegade-x --onto ~/UT3 --out ~/UT3-tcs   # ~/tc/renegade-x/Renegade/...
```

A folder is a conversion's when it holds a `Published` folder. Its packages are cooked as the game's are, its Bink
movies made WebM (with the subtitle timings beside them), and everything else copied, but programs, the inis the
engine generates there from a `Default` ini beside them (`UTEngine.ini` beside `DefaultEngine.ini`, ...) and the
Direct3D 10 shader cache. The folders the engine reads are spelled as its code spells them (`Config`, `Localization`
and its language folders, `Movies`, `Published`, `Shaders`, `Splash`); the rest keeps the archive's spelling.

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
| `--published DIR` | a mod as its archive installs it into a user folder, cooked into the same place of the game folder; again for each mod, in install order ([Mods and custom maps](#mods-and-custom-maps)) |
| `--onto DIR` | without `--in`: the cooked game folder the mods go into; the output holds only what they add |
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
