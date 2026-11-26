# FFmpeg's decoding libraries and dav1d for the movie player (Source/LibavMovie), built by this build from their
# release archives for its target: static, LGPL (no --enable-gpl, nothing non-free; dav1d is BSD). dav1d by a CMake
# description of ours (cmake/deps/dav1d), FFmpeg by its own configure and make, which need a POSIX shell, make and
# pkg-config on the build machine. Decoders: Bink video and audio, Theora, VP8, VP9, AV1 (dav1d), Vorbis, Opus, FLAC,
# PCM; containers: Bink, Ogg, Matroska and WebM, WAV; libswscale and libswresample. No x86 assembly files (they need
# nasm); x86 inline assembly on Linux and Android only (with clang-cl it runs out of 32-bit registers). On ARM FFmpeg
# keeps its assembly, which the compiler assembles, NEON chosen at run time; none with UT3_ARM_NO_ADVSIMD. dav1d is
# its C code everywhere.
#
# Defines the target ut3_libav (include folders and libraries). UT3_LIBAV_DIR names FFmpeg and dav1d built elsewhere
# (its include/ and lib/) instead.

include(ExternalProject)

set(UT3_FFMPEG_URL "https://ffmpeg.org/releases/ffmpeg-8.0.1.tar.xz" CACHE STRING "FFmpeg's release archive")
set(UT3_FFMPEG_SHA256 "05ee0b03119b45c0bdb4df654b96802e909e0a752f72e4fe3794f487229e5a41" CACHE STRING "its SHA-256")
set(UT3_DAV1D_URL "https://downloads.videolan.org/pub/videolan/dav1d/1.5.1/dav1d-1.5.1.tar.xz" CACHE STRING
  "dav1d's release archive")
set(UT3_DAV1D_SHA256 "401813f1f89fa8fd4295805aa5284d9aed9bc7fc1fdbe554af4292f64cbabe21" CACHE STRING "its SHA-256")
set(UT3_LIBAV_DIR "" CACHE PATH "FFmpeg and dav1d built outside this build (include/, lib/); empty: built here")

add_library(ut3_libav INTERFACE)

if(UT3_LIBAV_DIR)
  set(_prefix "${UT3_LIBAV_DIR}")
else()
  set(_prefix "${CMAKE_BINARY_DIR}/deps/libav")
endif()
set(_L "${_prefix}/lib")
if(MSVC)
  set(_dav1d_lib "${_L}/dav1d.lib")
else()
  set(_dav1d_lib "${_L}/libdav1d.a")
endif()
set(_libs "${_L}/libavformat.a" "${_L}/libavcodec.a" "${_L}/libswscale.a" "${_L}/libswresample.a" "${_L}/libavutil.a")

# (64-bit ARM without Advanced SIMD, as the engine: UT3_ARM_NO_ADVSIMD)
set(_nosimd "")
if(UT3_ARM_NO_ADVSIMD AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
  set(_nosimd " -march=armv8-a+nosimd")
endif()

if(NOT UT3_LIBAV_DIR)
  find_program(UT3_MAKE NAMES gmake make REQUIRED)
  find_program(UT3_PKG_CONFIG NAMES pkg-config pkgconf REQUIRED)
  get_filename_component(_cc_dir "${CMAKE_C_COMPILER}" DIRECTORY)
  # (the compiler's own LLVM tools; Emscripten keeps them one folder up and has its own archiver)
  find_program(UT3_LLVM_NM NAMES llvm-nm HINTS "${_cc_dir}" "${_cc_dir}/../bin" "${_cc_dir}/../../bin" REQUIRED)
  if(EMSCRIPTEN)
    set(_ar ${CMAKE_AR})
    set(_ranlib ${CMAKE_RANLIB})
  else()
    find_program(UT3_LLVM_AR NAMES llvm-ar HINTS "${_cc_dir}" REQUIRED)
    find_program(UT3_LLVM_RANLIB NAMES llvm-ranlib HINTS "${_cc_dir}" REQUIRED)
    set(_ar ${UT3_LLVM_AR})
    set(_ranlib ${UT3_LLVM_RANLIB})
  endif()

  # dav1d: its archive with our CMake description put in, built with this build's toolchain.
  set(_dav1d_args -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=${_prefix} -DCMAKE_POLICY_VERSION_MINIMUM=3.16)
  if(CMAKE_TOOLCHAIN_FILE)
    list(APPEND _dav1d_args -DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE})
  endif()
  if(UT3_XWIN)
    list(APPEND _dav1d_args -DUT3_XWIN=${UT3_XWIN} -DUT3_MSVC_ARCH=${UT3_MSVC_ARCH})
  endif()
  # (CMAKE_C_FLAGS given here replaces the toolchain's own: -m32 for 32-bit Linux)
  if(EMSCRIPTEN)
    list(APPEND _dav1d_args "-DCMAKE_C_FLAGS=-pthread")
  elseif(ANDROID)
    # (the NDK's toolchain file makes the compiler's target from the ABI and the platform)
    list(APPEND _dav1d_args -DANDROID_ABI=${ANDROID_ABI} -DANDROID_PLATFORM=${ANDROID_PLATFORM}
      -DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM} "-DCMAKE_C_FLAGS=-fPIC${_nosimd}")
  elseif(UNIX AND CMAKE_SIZEOF_VOID_P EQUAL 4)
    list(APPEND _dav1d_args "-DCMAKE_C_FLAGS=-m32 -fPIC")
  elseif(UNIX)
    list(APPEND _dav1d_args "-DCMAKE_C_FLAGS=-fPIC")
  endif()
  ExternalProject_Add(ut3_dav1d
    URL ${UT3_DAV1D_URL}
    URL_HASH SHA256=${UT3_DAV1D_SHA256}
    DOWNLOAD_DIR ${UT3_DOWNLOAD_DIR}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    PREFIX ${CMAKE_BINARY_DIR}/deps/dav1d
    PATCH_COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_SOURCE_DIR}/cmake/deps/dav1d/CMakeLists.txt <SOURCE_DIR>/CMakeLists.txt
    CMAKE_ARGS ${_dav1d_args} -DDAV1D_SOURCE=<SOURCE_DIR>
    INSTALL_BYPRODUCTS ${_dav1d_lib}
    USES_TERMINAL_BUILD TRUE)

  # FFmpeg: its configure for the target, then make.
  set(_ff --prefix=${_prefix} --enable-static --disable-shared --disable-programs --disable-doc --disable-network
    --disable-autodetect --disable-everything --disable-avdevice --disable-avfilter --disable-x86asm
    --enable-avformat --enable-avcodec --enable-avutil --enable-swscale --enable-swresample
    --enable-decoder=bink,binkaudio_dct,binkaudio_rdft,theora,vp8,vp9,libdav1d,vorbis,opus,flac,pcm_s16le,pcm_f32le
    --enable-demuxer=bink,binka,ogg,matroska,wav --enable-parser=vp3,vp8,vp9,av1,vorbis,opus,flac
    --enable-protocol=file --enable-libdav1d --pkg-config=${UT3_PKG_CONFIG} --pkg-config-flags=--static
    --ar=${_ar} --ranlib=${_ranlib} --nm=${UT3_LLVM_NM})
  if(EMSCRIPTEN)
    list(APPEND _ff --arch=x86_32 --target-os=none --enable-cross-compile --disable-asm --cc=${CMAKE_C_COMPILER}
      --cxx=${CMAKE_CXX_COMPILER} --enable-pthreads "--extra-cflags=-pthread -O3"
      --extra-ldflags=-pthread)
  elseif(MSVC)
    if(UT3_MSVC_ARCH STREQUAL "x86")
      set(_arch x86)
      set(_triple i686-pc-windows-msvc)
    else()
      set(_arch x86_64)
      set(_triple x86_64-pc-windows-msvc)
    endif()
    set(_X ${UT3_XWIN})
    list(APPEND _ff --arch=${_arch} --target-os=win32 --toolchain=msvc --enable-cross-compile
      "--cc=${CMAKE_C_COMPILER} --target=${_triple}" "--cxx=${CMAKE_CXX_COMPILER} --target=${_triple}"
      --ld=${CMAKE_LINKER} --enable-w32threads --disable-inline-asm
      "--extra-cflags=-imsvc ${_X}/crt/include -imsvc ${_X}/sdk/include/ucrt -imsvc ${_X}/sdk/include/um -imsvc ${_X}/sdk/include/shared -MT"
      "--extra-ldflags=-libpath:${_X}/crt/lib/${UT3_MSVC_ARCH} -libpath:${_X}/sdk/lib/ucrt/${UT3_MSVC_ARCH} -libpath:${_X}/sdk/lib/um/${UT3_MSVC_ARCH}")
  elseif(ANDROID)
    # (the NDK's clang for the ABI)
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
      set(_arch aarch64)
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^arm")
      set(_arch arm)
    else()
      set(_arch ${CMAKE_SYSTEM_PROCESSOR})
    endif()
    set(_target "--sysroot=${CMAKE_SYSROOT}")
    list(APPEND _ff --arch=${_arch} --target-os=android --enable-cross-compile --enable-pic --enable-pthreads
      "--cc=${CMAKE_C_COMPILER} --target=${CMAKE_C_COMPILER_TARGET} ${_target}"
      "--cxx=${CMAKE_CXX_COMPILER} --target=${CMAKE_CXX_COMPILER_TARGET} ${_target}")
    # (hidden: the game is a shared library, and FFmpeg's ARM assembly reaches its tables PC-relative)
    list(APPEND _ff "--extra-cflags=-fvisibility=hidden${_nosimd}")
    if(_nosimd)
      list(APPEND _ff --disable-asm)
    endif()
  else()
    if(CMAKE_SIZEOF_VOID_P EQUAL 4)
      list(APPEND _ff --arch=x86_32 "--cc=${CMAKE_C_COMPILER} -m32" "--cxx=${CMAKE_CXX_COMPILER} -m32")
    else()
      list(APPEND _ff --arch=x86_64 --cc=${CMAKE_C_COMPILER} --cxx=${CMAKE_CXX_COMPILER})
    endif()
    list(APPEND _ff --target-os=linux --enable-cross-compile --enable-pic --enable-pthreads)
  endif()
  ExternalProject_Add(ut3_ffmpeg
    URL ${UT3_FFMPEG_URL}
    URL_HASH SHA256=${UT3_FFMPEG_SHA256}
    DOWNLOAD_DIR ${UT3_DOWNLOAD_DIR}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    PREFIX ${CMAKE_BINARY_DIR}/deps/ffmpeg
    DEPENDS ut3_dav1d
    CONFIGURE_COMMAND ${CMAKE_COMMAND} -E env PKG_CONFIG_PATH=${_L}/pkgconfig PKG_CONFIG_LIBDIR=${_L}/pkgconfig
      <SOURCE_DIR>/configure ${_ff}
    BUILD_COMMAND ${UT3_MAKE} -j${UT3_DEPS_JOBS}
    INSTALL_COMMAND ${UT3_MAKE} install
    INSTALL_BYPRODUCTS ${_libs}
    USES_TERMINAL_CONFIGURE TRUE
    USES_TERMINAL_BUILD TRUE)
  add_dependencies(ut3_libav ut3_ffmpeg)
  file(MAKE_DIRECTORY "${_prefix}/include")
endif()

target_include_directories(ut3_libav INTERFACE "${_prefix}/include")
if(WIN32)
  target_link_libraries(ut3_libav INTERFACE ${_libs} ${_dav1d_lib} bcrypt ole32 user32)
elseif(EMSCRIPTEN)
  target_link_libraries(ut3_libav INTERFACE ${_libs} ${_dav1d_lib})
elseif(ANDROID)
  # (threads are in Android's C library)
  target_link_libraries(ut3_libav INTERFACE ${_libs} ${_dav1d_lib} m atomic)
else()
  target_link_libraries(ut3_libav INTERFACE ${_libs} ${_dav1d_lib} m atomic pthread)
endif()
