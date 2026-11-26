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
- **Window.** Landscape only (`SDL_HINT_ORIENTATIONS`). Android has one window, the game's: the OpenGL renderer
  makes its context on it, not on a hidden window of its own.
- **The background.** Android takes the window's surface away while the app is out of sight; SDL's event pump holds
  the engine's thread until it is back, then makes the OpenGL context current on that thread with the new surface.
  The rendering thread therefore stops at `SDL_APP_WILLENTERBACKGROUND` (the context comes to the engine's thread)
  and starts again at `SDL_APP_DIDENTERFOREGROUND` (`SDL2Android.cpp`); a context it kept would stay on the old
  surface, and the screen black. OpenAL Soft's output is paused meanwhile (`ALC_SOFT_pause_device`,
  `ALAudioDevice.cpp`), as engine-uc2's is. A launcher Android puts over a running game (the app first opened by
  adb or an installer, then by its icon) closes at once, so the icon brings the game back.
- **Renderer.** OpenGL ES 3 (`GOpenGLES`). A GPU without S3TC, a phone's, gets the textures encoded again as ASTC
  (else ETC2) when they are uploaded, on other threads, and kept in `UTGame/GLCache/Encoded`.

## Playing on a phone

After engine-uc2's (`Source/SDL2Drv/Src/SDL2Android.cpp`, `Android/app/src/main/java/com/ut3/android/`):

- **The on-screen pad** (`PadOverlayView`): an Xbox pad over the game in play, a virtual SDL controller in the engine
  (`SDL_JoystickAttachVirtualEx`), read as any pad: the PC game's pad bindings (RT fires, LT the alternate fire, A
  jumps, RB the next weapon, LB the weapon picker, Start the menu, Back the scores), and a TALK key of its own for
  chat, which the game binds to a keyboard's key only (it runs `Talk`; the screen keyboard comes for the line). The
  move stick (left half) and
  the look stick (right half) appear where the finger lands. A press is held for a frame at least, however short the
  tap. It is player one's (port 0) while no real pad is: a real pad takes port 0 from it, gives it back when it goes,
  and its input hides the overlay until the screen is touched. SDL lists every Android device with a D-pad as a
  joystick, keyboards and TV remotes among them; one with neither a stick nor a hat is no pad. `[SDL2Drv.SDL2Client]
  TouchPad=False` leaves the pad out.
- **The menus** take touches as the mouse (SDL's touch-to-mouse events): the PC game's menus are made for one, and
  the overlay draws nothing there. A touch moves the pointer, presses and lets go within one frame, while the UI
  finds the control under the pointer once a frame: the press reaches the game a client tick after the move, the
  release a tick after the press (`FSDL2Viewport::ReplayTouchEvents`; touches only, on every platform). The overlay
  also stands aside during a movie (a touch skips it) and while the engine loads (it has not ticked for a quarter of
  a second).
- **Gyro aiming** (`GyroAim`), off unless the launcher's switch is on, with a horizontal and a vertical sensitivity
  (view degrees per device degree): in play the device's turn turns player one's controller rotation, slowed by the
  zoom as the pad's and the mouse's turns are; the script's `UpdateRotation` adds the sticks and limits the pitch.
- **The screen keyboard** comes for the console and for an edit box that is tapped (a field the menus' navigation
  lands on does not cover half the screen by itself); a tap on the field brings it back after Back hid it. SDL is told
  where the field is, and the window pans to keep it above the keyboard (`adjustPan`). Text typed on a hardware
  keyboard arrives whether the screen keyboard is up or not.
- **Back** is Escape, except on the front end's main menu, which has no Back of its own (`bSupportBackButton` is
  false): there it asks whether to exit (`GameActivity.showExitDialog`, which quits through SDL).

## HDR output

The encode pass (`hdr.md`) draws into the window's own surface, as Android composes HDR video: a ten bit surface for
HDR10, a half float one for scRGB, and the window is told its dataspace (`ADATASPACE_BT2020_PQ`,
`ADATASPACE_SCRGB_LINEAR`) and, for HDR10, the light levels (`ANativeWindow_setBuffersDataSpace` from Android 9,
the SMPTE 2086 and CTA 861.3 metadata from Android 10, looked up at run time). It is taken when Android calls the
display an HDR10 one (`Display.getHdrCapabilities`) and EGL has the colour space
(`EGL_EXT_gl_colorspace_bt2020_pq`, `_scrgb_linear`) and a matching window config; otherwise `HDR` says why. A
dataspace Android refuses (it takes BT.2020 PQ only for a display that shows HDR) leaves the frame shown cut off at
paper white. `-HDRFORCE` skips the display's and EGL's answers and takes an eight bit surface where there is no ten
bit one, to try the path. A new surface after the background is told again.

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
`/sdcard/UT3`, only the files missing there or with another size or time, each with `adb push`: overwriting a file
on shared storage runs at tens of kilobytes a second, a new one at megabytes, and one tar stream through
`adb exec-in` stalled twice on retail's folder), `internal` (copied into the app's own storage), `install <apk>`,
`run <seconds> <out> <command line>` (logcat, the game's log and a screenshot), `stop`. The demo's run tree
(`tools/dev/mkrun.sh --demo`, 0.9 GB) is the usual game folder; retail's (7.2 GB with its movies) runs too. The
AVD's data partition is 20 GB for that (raising `disk.dataPartition.size` gives the AVD a fresh, empty one).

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
- **Missing localization files.** A game remembers the localization files it found missing
  (`FConfigCacheIni::Find`): they do not appear while a game runs. Inis (the engine writes them), the editor, the
  commandlets and the web (whose files arrive while it runs) ask as before. In the demo's first four minutes from
  `/sdcard/UT3` that was 22,456 lookups of 31 names (`a_character_footsteps.int` 4,608 times), each a few FUSE round
  trips.
- **Now.** From `/sdcard/UT3` the demo's front end is up 47 s after the game starts, against 23 s from the app's
  internal storage (the launcher's "Copy to internal storage", `tools/dev/android-emu.sh internal`); it was over
  four minutes. The rest is FUSE's reading on Android 11, which Android 12 passes through to the file system. The
  app's own folder on shared storage (`Android/data/com.ut3.android/files/UT3`, which the launcher reads in place
  without any permission) is not FUSE at all.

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

- **Leaving the app and coming back** (Home, then the icon), on the front end, during the startup movies and in a
  match: the game draws again, the movie or the match goes on; the log has the rendering thread stopping and
  starting and the sound paused and resumed. The icon brings the game back with no launcher.
- **The on-screen pad**, in a match: its sticks moved the player (`WHEREAMI` -1428, 150 to -956, -1) and turned the
  view (yaw 62305 to 18809); RT starts the match, Back shows the in-game menu (the overlay stands aside) and closes
  it. The emulator's keyboard, which SDL lists as a joystick, takes no port.
- **Gyro aiming** with the emulator's sensors: 0.5 rad/s for about 2 s turned the view 12516 units left (with the
  gravity of a device held landscape) and 10951 units down; a twist with the screen upright turns nothing.
- **Taps in the menus:** Settings, the Player tab and a field open by taps.
- **The screen keyboard:** the console's line (the window pans it above the keyboard; `WHEREAMI` typed on it ran),
  and the Clan Tag field: no keyboard when the page opens, a tap brings it, "AbC" typed lands in the field, Back hides
  it, another tap brings it back.
- **TALK** in a match opens the chat line with the screen keyboard; "hello from Android" typed on it shows in the
  HUD.
- **Back on the main menu** asks "Exit game?"; Exit shuts the engine down in order and ends the game's process.
- **Home during a map load:** the load finishes, the engine waits in the background (after
  `SDL_APP_DIDENTERBACKGROUND` it pumps SDL's events itself, so nothing more of the frame is drawn without a
  surface), and the map is drawn after the return.
- **`armeabi-v7a` and `arm64-v8a`** (the phone's and the emulator's APK, translated): the move stick moved the player
  (-693, 2114 to -1705, 3032; -1798, 1116 to -1267, 1968), the look stick turned the view, the console's keyboard,
  gyro aiming and Home and back in a match work as on `x86_64`.
- **Retail's folder** (`run/ut3-retail-linux64`, 7.2 GB), `x86_64` from internal storage: the front end comes up
  27 s after the start (58 s with the startup movies); DM-Deck with four bots precaches, starts on RT and plays;
  no fault or OpenGL error. Its inis came from a windowed desktop run (1024x768): the game had come up as a 4:3
  window between the system bars until the client made Android's window always fullscreen at the display's size.
- **Network play**, `x86_64` demo against this machine's Linux build of the same tree: the phone joins a dedicated
  server (`10.0.2.2`, the emulator's way to the host) and plays; the phone hosts a listen server and the Linux
  build joins it (the scoreboard shows both players). The emulator's UDP forward answers from another port than the
  one it forwards, which a game's connection does not take: for that direction a relay on the host
  (`.cache/scratch/udprelay.py`) sent the answers back from the forwarded port. A phone on a LAN has no such NAT.
- **HDR** on the emulator, whose display is SDR and whose EGL has no ten bit or half float window config: `-HDR`
  says "Android calls the display no HDR10 one"; `-HDR -HDRFORCE` makes an eight bit PQ surface, Android refuses
  the dataspace, and the frame is shown cut off at paper white (`HDR` reports it).

## Open

- **A device.** The emulator's GPU is the host's through a translator; a phone's GPU, its storage and its memory
  are untested.
- **HDR on a phone:** no HDR display has shown the frame; the emulator stops where Android refuses the dataspace.
- **A real pad** taking port 0 from the on-screen pad and giving it back is untested (the emulator has none).
- **Finding servers:** a LAN's broadcast does not cross the emulator's NAT; direct addresses work.
- **A context Android loses** in the background (SDL then makes a new one, and every texture and buffer would have
  to be made again) is not handled: Android keeps it on current devices.
