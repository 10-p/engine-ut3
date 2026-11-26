# The Android app

`Android/` is a Gradle project (Android Gradle plugin 9.4.0, Gradle 9.6.0 through the wrapper) whose
`externalNativeBuild` is the repository's root `CMakeLists.txt`, built with the NDK for `x86_64`, `armeabi-v7a` and
`arm64-v8a`. The APK (`com.ut3.android`, "UT3") holds the game (`libUT3.so`, CMake target `launch-UT3`), `libSDL2.so`,
`libopenal.so` (target `OpenAL`, packaged but not linked: the engine dlopens it) and the process set-up bridge
(`libut3_android_bridge.so`, `app/src/main/cpp/android_bridge.cpp`); the game folder stays on the device's storage.

## Building

The build runs offline. Its Gradle home is `../.cache/gradle` beside the repository (the Gradle 9.6.0 distribution, the
plugin's and its dependencies' modules, and a `gradle.properties` that puts Gradle on JDK 17); its Android user home,
where the debug key is created, is `../.android`:

```
cd engine-ut3/Android
export GRADLE_USER_HOME=/home/ion/WorkUT3/.cache/gradle ANDROID_USER_HOME=/home/ion/WorkUT3/.android
../../bin/capped 6G 3600 -- ./gradlew --offline assembleDebug -Pabis=x86_64
#   -> app/build/outputs/apk/debug/app-debug.apk
```

| Variable | Value |
| --- | --- |
| `GRADLE_USER_HOME` | `/home/ion/WorkUT3/.cache/gradle` |
| `ANDROID_USER_HOME` | `/home/ion/WorkUT3/.android` (`debug.keystore`) |
| `SDL2_SOURCE_DIR` | an SDL 2 source tree, as `-Psdl2Dir` |
| `OPENALSOFT_SOURCE_DIR` | an OpenAL Soft source tree, as `-PopenalDir` |
| `UE_ANDROID_SIGNING` | a signing properties file, as `-PueAndroidSigning` |

`local.properties` (not tracked) names this machine's SDK and CMake:

```
sdk.dir=/usr/lib/android-sdk
cmake.dir=/usr
```

The properties of a build:

- `-Pabis=<list>`: the ABIs to build, comma-separated (`x86_64`, `armeabi-v7a`, `arm64-v8a`); all three without it.
- `-Psdl2Dir=<dir>`: the SDL 2 source tree. One tree gives both halves of SDL, the C library CMake builds
  (`FETCHCONTENT_SOURCE_DIR_SDL2`) and the Java classes of `SDLActivity` (its `android-project` sources, compiled into
  the app), so the two always match. Without it the build takes the SDL 2.32.10 release in
  `../.cache/emscripten/ports/sdl2/SDL-release-2.32.10`, read-only; a directory that is not an SDL tree stops the
  build with its name.
- `-PopenalDir=<dir>`: the OpenAL Soft source tree (`FETCHCONTENT_SOURCE_DIR_OPENALSOFT`); without it the web build's
  checkout, `../build-wasm/_deps/openalsoft-src`.
- `-PnativeDebug`: the engine at the Gradle variant's own build type; without it every variant builds the engine
  `RelWithDebInfo`.
- `-PnativeJobs=<n>`: how many compiles and links run at once (7 without it): Gradle runs ninja without `-j`, so a
  CMake job pool holds it.
- `-PnoAdvSimd`: `arm64-v8a` without Advanced SIMD (`UT3_ARM_NO_ADVSIMD`), for the Android emulator's ARM translation,
  which lacks some of its instructions. A phone's build leaves it off.
- `-PueAndroidSigning=<file>`: a properties file kept outside the repository (`storeFile`, `storePassword`, `keyAlias`,
  `keyPassword`) whose key signs every variant, so each APK installs over the last. Without it the debug key signs.

CMake gets `-DANDROID_STL=c++_shared`, the two source trees, the job pool (also FFmpeg's make, `UT3_DEPS_JOBS`) and
`-DUT3_WITH_GL=ON -DUT3_WITH_SDL2=ON -DUT3_WITH_PHYSX3=ON -DUT3_WITH_LIBAV=ON -DUT3_WITH_EDITOR_COMMANDLETS=OFF
-DUT3_WITH_UNREALED=OFF -DUT3_SCRIPT_PATCHES=OFF -DUT3_WITH_VULKAN_PRESENT=OFF`, and builds the targets `launch-UT3`, `ut3_android_bridge` and
`OpenAL`. The SDK parts are `compileSdk` 36, build-tools 36.0.0 and NDK 28.2.13676358; `targetSdk` is 34 and `minSdk`
24 (Android 7). The Gradle daemon runs on an installed JDK 17 (`gradle/gradle-daemon-jvm.properties`).

## The game folder

A folder named `UT3`, laid out as the game is installed on a PC: `Binaries/`, `Engine/`, `UTGame/Config`,
`UTGame/CookedPC`, `UTGame/Localization`, `UTGame/Movies`. It is a game folder when `UTGame/CookedPC/Engine.u`
exists. The engine reads it by path, so the launcher (`MainActivity`) offers:

- the app's internal copy (`/data/data/com.ut3.android/files/UT3`, fast, deleted with the app), made from a folder
  chosen with Android's folder picker ("Choose the UT3 folder") by "Copy to internal storage" (only what is new or
  changed; with no folder chosen yet it opens the picker first);
- the game in place on shared storage: in the app's own folder (`Android/data/com.ut3.android/files/UT3`) with no
  permission, or at `/sdcard/UT3` or the top of an SD card with All files access, which the launcher asks for when
  the game starts from there without it.

It also clears the internal copy, copies the inis the game derived (`UTGame/Config`, all but `Default*.ini`) and
`UTGame/SaveData` back to the chosen folder, and offers the renderer: the game's choice, `-UT3GLRENDERER`,
`-SIMPLEGLRENDERER` or `-NULLRENDERER`, added after any command line the launcher was started with, and gyro aiming
(on or off, and its two sensitivities, `GyroAim`). Start game (or the end of a ten-second countdown that the first
touch or key stops) opens `GameActivity`, SDL's activity, in a process of its own, with the on-screen pad
(`PadOverlayView`) over SDL's surface. The app's icon while the game runs brings the game back.

Before SDL starts the engine, the bridge (`nativePrepareProcess`) sets `HOME` to the app's private `files/home`,
`UT3_ANDROID_DATA` to the game folder and `UT3_ANDROID_BASEDIR` to its `Binaries` (created if missing), and changes
into `Binaries`. The engine writes its logs, inis and saves under the folder's `UTGame` itself.

An engine command line from adb goes to the launcher (the game's activity is not exported), whose countdown then
starts the game; the string is split at white space into the engine's arguments:

```
adb shell am start -n com.ut3.android/.MainActivity --es com.ut3.android.ARGS 'DM-HeatRay?NumPlay=4 -seekfreeloading'
```

`--es com.ut3.android.STORAGE_MODE internal` (or `external`) chooses the game folder as the launcher's switch does.
The log tags are `UT3` (the game's log and the app), `UT3-stdio` (standard output and error: crash reports, the
libraries' messages) and `UT3Bridge` (the bridge): `adb logcat -s UT3 UT3-stdio UT3Bridge SDL`.
`tools/dev/android-emu.sh` does all of this on the emulator (`docs/porting/analysis/android.md`).
