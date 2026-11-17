#!/bin/bash
# FFmpeg's decoding libraries and dav1d for the engine's movie player: static libraries for one target.
#   native   32-bit Linux (clang -m32), for the native presets
#   windows  32-bit Windows (clang-cl, lld-link, the static C runtime), for the windows presets
#   wasm     Emscripten with pthreads, for the wasm presets
# Decoders: Bink video and audio, Theora, VP8, VP9, AV1 (dav1d), Vorbis, Opus, FLAC, PCM. Containers: Bink, Ogg,
# Matroska and WebM, WAV. Plus libswscale and libswresample (any picture or sound format to the engine's). An LGPL
# build: no --enable-gpl, nothing non-free. No assembly files (nasm is not used); inline assembly on Linux only (with
# clang-cl it runs out of 32-bit registers).
#
#   tools/dev/build-ffmpeg.sh native|windows|wasm
#
# Needs, in the work folder: external/ffmpeg-8.0.1/ffmpeg-8.0.1 (ffmpeg-8.0.1.tar.xz of ffmpeg.org/releases) and
# external/dav1d-1.5.1/dav1d-1.5.1 (dav1d-1.5.1.tar.xz of downloads.videolan.org); for windows, toolchains/xwin and
# toolchains/llvm (BUILD.md); for wasm, the Emscripten SDK of env.sh. Installs into <work>/toolchains/ffmpeg-<target>,
# where CMake finds it (UT3_WITH_LIBAV); builds in <work>/.cache/ffmpeg/<target>.
set -eu
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
TARGET=${1:?native, windows or wasm}
FFSRC=${UT3_FFMPEG_SOURCE:-$W/external/ffmpeg-8.0.1/ffmpeg-8.0.1}
DAVSRC=${UT3_DAV1D_SOURCE:-$W/external/dav1d-1.5.1/dav1d-1.5.1}
OUT=$W/toolchains/ffmpeg-$TARGET; BUILD=$W/.cache/ffmpeg/$TARGET
JOBS=${UT3_JOBS:-7}
source "$W/env.sh"
mkdir -p "$BUILD/dav1d" "$BUILD/ffmpeg" "$OUT"

# --- dav1d (CMake, tools/dev/ffmpeg/dav1d) ---
case $TARGET in
  native)  TC=$REPO/cmake/toolchain-clang-linux32.cmake ;;
  windows) TC=$REPO/cmake/toolchain-clang-msvc.cmake ;;
  wasm)    TC=$EMSDK/upstream/emscripten/cmake/Modules/Platform/Emscripten.cmake ;;
  *) echo "unknown target $TARGET"; exit 2 ;;
esac
# (CMAKE_C_FLAGS given here replaces the toolchain's own: -m32 for native, the CRT's include folders for windows)
DAVFLAGS=()
[ "$TARGET" = wasm ] && DAVFLAGS=(-DCMAKE_C_FLAGS=-pthread)
[ "$TARGET" = native ] && DAVFLAGS=("-DCMAKE_C_FLAGS=-m32 -fPIC")
cmake -S "$REPO/tools/dev/ffmpeg/dav1d" -B "$BUILD/dav1d" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$TC" \
  -DCMAKE_BUILD_TYPE=Release "${DAVFLAGS[@]}" -DDAV1D_SOURCE="$DAVSRC" -DCMAKE_INSTALL_PREFIX="$OUT" > "$BUILD/dav1d.cmake.log"
cmake --build "$BUILD/dav1d" -j "$JOBS" > "$BUILD/dav1d.build.log"
cmake --install "$BUILD/dav1d" > /dev/null

# --- FFmpeg (its configure and make) ---
COMMON=(--prefix="$OUT" --enable-static --disable-shared --disable-programs --disable-doc --disable-network
  --disable-autodetect --disable-everything --disable-avdevice --disable-avfilter --disable-x86asm
  --enable-avformat --enable-avcodec --enable-avutil --enable-swscale --enable-swresample
  --enable-decoder=bink,binkaudio_dct,binkaudio_rdft,theora,vp8,vp9,libdav1d,vorbis,opus,flac,pcm_s16le,pcm_f32le
  --enable-demuxer=bink,binka,ogg,matroska,wav --enable-parser=vp3,vp8,vp9,av1,vorbis,opus,flac
  --enable-protocol=file --enable-libdav1d --pkg-config=pkg-config --pkg-config-flags=--static)
export PKG_CONFIG_PATH=$OUT/lib/pkgconfig PKG_CONFIG_LIBDIR=$OUT/lib/pkgconfig
cd "$BUILD/ffmpeg"
case $TARGET in
  native)
    "$FFSRC/configure" "${COMMON[@]}" --arch=x86_32 --target-os=linux --enable-cross-compile --enable-pic \
      --cc="clang -m32" --cxx="clang++ -m32" --ar=llvm-ar --ranlib=llvm-ranlib --nm=llvm-nm --enable-pthreads \
      > "$BUILD/ffmpeg.configure.log" ;;
  windows)
    X=$UT3_XWIN
    INC="-imsvc $X/crt/include -imsvc $X/sdk/include/ucrt -imsvc $X/sdk/include/um -imsvc $X/sdk/include/shared"
    LIB="-libpath:$X/crt/lib/x86 -libpath:$X/sdk/lib/ucrt/x86 -libpath:$X/sdk/lib/um/x86"
    "$FFSRC/configure" "${COMMON[@]}" --arch=x86 --target-os=win32 --toolchain=msvc --enable-cross-compile \
      --cc="clang-cl --target=i686-pc-windows-msvc" --cxx="clang-cl --target=i686-pc-windows-msvc" --ld=lld-link \
      --ar=llvm-ar --ranlib=llvm-ranlib --nm=llvm-nm --enable-w32threads --disable-inline-asm \
      --extra-cflags="$INC -MT" --extra-ldflags="$LIB" > "$BUILD/ffmpeg.configure.log" ;;
  wasm)
    E=$EMSDK/upstream/emscripten
    "$FFSRC/configure" "${COMMON[@]}" --arch=x86_32 --target-os=none --enable-cross-compile --disable-asm \
      --cc="$E/emcc" --cxx="$E/em++" --ar="$E/emar" --ranlib="$E/emranlib" --nm="$EMSDK/upstream/bin/llvm-nm" \
      --enable-pthreads --extra-cflags="-pthread -O3" --extra-ldflags="-pthread" > "$BUILD/ffmpeg.configure.log" ;;
esac
make -j"$JOBS" > "$BUILD/ffmpeg.build.log"
make install > /dev/null
echo "ffmpeg-$TARGET: $(ls "$OUT/lib" | tr '\n' ' ')"
