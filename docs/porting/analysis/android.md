# Android

The game builds as an Android app (`Android/`, a Gradle project after engine-uc2's) for `x86_64`, `armeabi-v7a`
and `arm64-v8a`, and plays the UT3 demo's maps on the Android emulator. Android is a Linux (`PLATFORM_LINUX`) without
its desktop: `PLATFORM_ANDROID` marks what differs.

## The app

- **Libraries.** `libUT3.so` is the game (CMake target `launch-UT3`, FFmpeg's decoders and dav1d linked in for the
  movies), `libSDL2.so` SDL 2.32.10 with its
  `SDLActivity` classes from the same source tree, `libopenal.so` OpenAL Soft (the web build's fork) with its OpenSL
  ES backend, which ALAudio loads by name as it loads the system's on Linux, and `libut3_android_bridge.so`.
- **Start.** `MainActivity` is the launcher (game folder, renderer, a ten-second countdown); `GameActivity`, SDL's
  activity, runs the game in a process of its own. Before SDL starts the engine, the bridge
  (`Android/app/src/main/cpp/android_bridge.cpp`) sets `HOME` to the app's private storage, `UT3_ANDROID_BASEDIR` to
  the game folder's `Binaries` (the engine's base folder, `appBaseDir`) and changes into it.
- **Engine thread.** SDL calls `SDL_main` (`Launch.cpp`) on its own thread with Android's 1 MB stack; the engine runs
  on a thread with the 8 MB a Linux main thread has, as engine-uc2's does.
- **Log and crashes.** The log goes to logcat (tag `UT3`, an entry per line, `UnMisc.cpp`); standard output and
  error (tag `UT3-stdio`) through a pipe. A crash prints the whole stack, as on Linux: Android's C library has no
  `backtrace()` before Android 13, so `Core/Inc/UnUnixBacktraceAndroid.h` walks the stack with the NDK's unwinder. A
  stack protector's failure is reported the same way (the engine's own `__stack_chk_fail`, `UnUnix.cpp`): the C
  library's would abort past the engine's handler under the emulator's ARM translation.
  The frames name the engine's library and the offset in it (`llvm-addr2line -f -C -i -e libUT3.so <offset>` on the
  unstripped library under `Android/app/build/intermediates/cxx`).
- **Window.** Landscape only (`SDL_HINT_ORIENTATIONS`); Back is the game's Escape. Android has one window, the
  game's: the OpenGL renderer makes its context on it, not on a hidden window of its own.
- **Renderer.** OpenGL ES 3 (`GOpenGLES`). A GPU without S3TC, a phone's, gets the textures encoded again as ASTC
  (else ETC2) when they are uploaded, on other threads, and kept in `UTGame/GLCache/Encoded`.

## Building

```
cd Android
export GRADLE_USER_HOME=<work>/.cache/gradle ANDROID_USER_HOME=<work>/.android
../../bin/capped 16G 7200 -- ./gradlew --offline assembleRelease -Pabis=x86_64
```

`Android/README.md` has the properties (`-Pabis`, `-PnativeJobs`, `-PnoAdvSimd`, the SDL and OpenAL source trees,
signing). Gradle runs the repository's root `CMakeLists.txt` with the NDK (r28c, clang 19); its `ANDROID` branches
make the libraries above. What the NDK needed of the build:

| | |
|---|---|
| x86's SSE2 math (`-msse2 -mfpmath=sse`) | x86 only (`UT3_TARGET_X86`); ARM gets `-fsigned-char` (x86's `char`) and `-ffp-contract=off` (no fused multiply-add, which SSE2 has not either) |
| `-fno-lifetime-dse` | the NDK's clang 19 has no such switch: passed when the compiler takes it (clang 19, like 21, keeps a destructor's stores) |
| Epic's `#pragma comment(lib, ...)` | lld, the NDK's linker, links the libraries they name: `--no-dependent-libraries` |
| PhysX's thread code | asks the NDK's `cpufeatures` for the processor count: NVIDIA's copy of it is built with PhysX |
| `getpwent`, `aligned_alloc` | not in Android's C library before Android 8 and 9: `getpwuid`, `posix_memalign` |
| 32-bit ARM | `__arm__` is a 32-bit platform; its 8-byte types are aligned to 4, as on wasm32 and i386, so the classes the script lays out match; PhysX's NEON lane splats keep an index clang can check |
| Texture encoders, SpeedTree, PhysX | their SSE options for x86 only; on ARM each takes its NEON or plain C code by itself |
| FFmpeg, dav1d (the movies) | FFmpeg's configure for Android with the NDK's clang (`cmake/UT3Libav.cmake`), its ARM assembly kept (NEON chosen at run time; the compiler assembles it) and its symbols hidden: the game is a shared library, which may not reach exported tables PC-relative as that assembly does (lld: "relocation R_AARCH64_ADR_PREL_PG_HI21 cannot be used against symbol"); dav1d's C code; threads are in the C library (no `-lpthread`) |

## The emulator

`tools/dev/android-emu.sh` drives the AVD `ut3-emu` (Android 11, x86_64 with Google's ARM translation), with
everything inside the work folder: `start` (headless, the host's GPU), `push <run tree>` (the game folder to
`/sdcard/UT3`, only the files missing there or with another size or time: overwriting a file on shared storage runs
at tens of kilobytes a second, a new one at megabytes), `internal` (copied into the app's own storage), `install <apk>`, `run <seconds> <out> <command
line>` (logcat, the game's log and a screenshot), `stop`. The demo's run tree (`tools/dev/mkrun.sh --demo`) is the
game folder: 0.9 GB against retail's 20.

What the emulator lacks, and what the game does about it:

- **16-bit normalized textures** (`EXT_texture_norm16`): the scene's effects draw to `A16B16G16R16` targets, which
  OpenGL ES can only draw to with it. Without it those targets, as the two-channel ones before, are half floats.
- **Resolving a multisampled buffer into a texture:** its OpenGL ES translator answers `GL_INVALID_OPERATION` for
  a resolve whose formats and rectangles match. The first resolve tells; from then on the resolve goes through a
  renderbuffer with one sample per pixel, then a plain copy (`CopyToResolveTarget`).
- **S3TC:** the textures are encoded as ASTC (the host's GPU decodes it in software, slowly).
- **Some of 64-bit ARM's Advanced SIMD** in its ARM translator (`fcvtzs` into a vector register: engine-ut2004,
  engine-uc2 and engine-ut99 stop on it). `-PnoAdvSimd` (`UT3_ARM_NO_ADVSIMD`) builds `arm64-v8a` without Advanced
  SIMD (`-march=armv8-a+nosimd`): floating point stays, the libraries take their plain C paths (astc-encoder, which
  takes NEON on any 64-bit ARM, is told so; FFmpeg is built without its assembly). It is the emulator's exception
  only: a phone's build leaves it off and keeps NEON everywhere. `armeabi-v7a` needs nothing of the kind (the
  translation runs 32-bit ARM's NEON).

The other two gaps are found at run time, so a phone's build carries nothing for them.

## Shared storage

Android 11's shared storage (`/sdcard`) is a FUSE file system: each file lookup is a round trip to the media
provider. The engine asks for files that are not there all the time: every object with localized properties looks
its package's `.int` file up through the config cache (`FConfigCacheIni::Find`), which asks the file manager again
for each missing one, and each such ask is five to eight lookups (the exact name, the folders, another case of the
name).

- **Folder listings.** The Unix file manager keeps each folder's listing while the folder's modification time stays
  the same (a folder changed within the last two seconds is listed again: unpacked folders have whole-second
  times), adds the files it makes itself, and looks for another case of a name only in a folder that does not exist
  as spelled. That made the front end come up: the encoded-texture cache gains a file at a time, and each new file
  had listed the whole folder.
- **What is left.** From `/sdcard/UT3` the demo still takes over four minutes to reach its first map, against 25 s
  from the app's internal storage (the launcher's "Copy to internal storage", `tools/dev/android-emu.sh internal`).
  The time is in those repeated lookups of missing files. Remembering that a file is missing would need care on the
  web, whose files arrive while the game runs; it is open.

## Checks

On the emulator, from the app's internal storage:

- **`x86_64`:**
  - the front end comes up with the demo's main menu;
  - DM-HeatRay, DM-ShangriLa and VCTF-Suspense with bots load, cook their physics and come up for play, with the
    HUD, flags and minimap;
  - DM-HeatRay: the match starts ("START MATCH") on a tap, the player spawns and dies; seven minutes without a
    fault; 2340x1080 with 4 samples per pixel, OpenGL ES 3.1, no OpenGL error with `-glcheck`;
  - the engine's class sizes match the script's ("CheckNativeClassSizes completed with no errors");
  - OpenAL Soft opens its OpenSL ES device; a tap is the mouse's click (fire).
- **`armeabi-v7a`** (`--abi armeabi-v7a`, through the ARM translation): DM-HeatRay comes up for play in 1.5
  minutes, the match starts, the scene, the characters and the HUD are drawn; seven minutes without a fault.
- **`arm64-v8a`** (`-PnoAdvSimd`, through the ARM translation): the same, nine minutes without a fault, once the
  64-bit GUID overrun (`LOG.md`) was fixed: before, the stack protector stopped it as the level's lights checked their
  GUIDs.
- **Movies**, on all three: the six startup movies (Bink, 1280x720 and 1920x1200) play in turn at their own pace,
  16:9 in the middle of the 2340x1080 screen with black bars at the sides, then the front end comes up. Translated,
  `armeabi-v7a` (FFmpeg with NEON) and `arm64-v8a` (without) keep up too. The emulator runs without sound
  (`-no-audio`): that their sound tracks are mixed is only in the log ("1 sound tracks, 1 mixed").

## Open

- **A device.** The emulator's GPU is the host's through a translator; a phone's GPU, its storage and its memory
  are untested.
- **Touch controls.** A tap fires; there is no on-screen pad (engine-uc2 has one) and no aiming by touch.
- **The on-screen keyboard.** SDL starts text input without it, and nothing asks for it: the menus' text fields
  (the player's name, an address, chat) need a hardware keyboard.
- **Leaving the app and coming back.** After Home and the app's icon (`x86_64`) the engine runs on but the screen
  stays black: Android destroys the window's surface and makes a new one, SDL makes the context current again on
  the thread that polls events, the game's, while the rendering thread holds it, and the rendering thread goes on
  drawing to the old surface. With `-ONETHREAD` the front end comes back. The rendering thread has to give the
  context up when the app goes to the background and take it with the new surface when it returns. The sound is not
  paused either (engine-uc2 pauses its OpenAL device on `SDL_APP_DIDENTERBACKGROUND`), and the icon brings the
  launcher's countdown up before the game.
- **Back on the main menu** is Escape; engine-uc2 asks there whether to leave the game.
- **The retail game.** Only the demo's folder has been played; retail's 20 GB folder would run the same way.
