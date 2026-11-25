cmake_minimum_required(VERSION 3.24)
project(engine-ut3 LANGUAGES C CXX)

# Unreal Engine 3 (build 3717) carrying Unreal Tournament 3. One static library per engine package, linked into one
# executable per game, as Epic's Visual Studio projects do. See BUILD.md.

option(UT3_WITH_D3D9   "Direct3D 9 renderer (Windows only; needs d3dx9)" OFF)
option(UT3_WITH_D3D10  "Direct3D 10 renderer (Windows only; needs d3dx10)" OFF)
option(UT3_WITH_PHYSX2 "PhysX 2.7 physics (Windows only; binary SDK), the A/B arm of preset windows-ref, in place of PhysX 3.4" OFF)
option(UT3_WITH_VKD3D  "The HLSL compiler of vkd3d (Thirdparty/vkd3d), for compiling shaders without D3DX" OFF)
option(UT3_WEB_PERF "The web build as it is shipped: highest optimization, no runtime checks of Emscripten's (preset wasm-perf)" OFF)
option(UT3_WEB_SIMD "The web build's own code compiled for WebAssembly SIMD (-msimd128); off: it stays out unless it measures faster" OFF)
option(UT3_WEB_PHYSX_SIMD "PhysX in the web build uses its SSE2 vector code, through WebAssembly SIMD" ON)
option(UT3_WITH_PHYSX3 "Physics on PhysX 3.4 from source (Thirdparty/PhysX34) behind the engine's PhysX 2 calls (Source/NxCompat); every build's physics but the PhysX 2 arm's" ON)
option(UT3_WITH_SPEEDTREE "SpeedTree trees (the SpeedTreeRT 4.1 runtime, from source in Thirdparty/SpeedTree)" ON)
option(UT3_WITH_FACEFX "FaceFX facial animation (the FaceFX SDK 1.74, from source in Thirdparty/FaceFX)" ON)
option(UT3_WITH_NVDXT  "nvDXT texture compression for light building and texture import instead of the engine's own DXT encoder (Windows only; binary library)" OFF)
option(UT3_WITH_GL     "OpenGL renderer (needs UT3_WITH_SDL2)" OFF)
option(UT3_WITH_SDL2   "Window and input on SDL 2 (every preset's client; on Windows WinDrv stays behind -windrv)" OFF)
option(UT3_WITH_EDITOR_COMMANDLETS "Editor package without its UI: script compiler, cooker and the other commandlets" ON)
option(UT3_WITH_UNREALED "UnrealEd, the editor with its windows (wxWidgets 2.8.9 from Thirdparty/wxWidgets on Windows, 3.1.5 built by cmake/UT3Wx.cmake elsewhere)" OFF)
option(UT3_WITH_POSTFX "The port's experimental post-processing: a soft bloom, motion blur strength and samples, tone mappers (Source/Engine/Inc/UT3PostFX.h); OFF builds retail's post-processing only" ON)
option(UT3_WITH_HDR "HDR display output, off until [HDR] Enabled (Source/Engine/Inc/UT3HDR.h); needs UT3_WITH_POSTFX" ON)
option(UT3_WITH_VULKAN_PRESENT "The HDR frame is shown through a Vulkan swap chain (Source/UT3GLDrv/Src/UT3GLPresentVulkan.cpp): Linux and Windows; the library is loaded only when HDR is on" ON)
option(UT3_WITH_LIBAV "Movies on FFmpeg's decoders: Bink, Theora, VP8, VP9, AV1 (Source/LibavMovie; FFmpeg and dav1d built by cmake/UT3Libav.cmake)" ON)
option(UT3_USE_PCH "Precompiled headers" ON)
set(UT3_DOWNLOAD_DIR "${CMAKE_SOURCE_DIR}/.downloads" CACHE PATH
  "Where the source archives the build fetches are kept, shared by the build trees")
cmake_host_system_information(RESULT _UT3_CORES QUERY NUMBER_OF_LOGICAL_CORES)
set(UT3_DEPS_JOBS "${_UT3_CORES}" CACHE STRING "Parallel jobs of the libraries' own builds (FFmpeg, wxWidgets)")
set(UT3_WEB_OPT "-O2;-g2" CACHE STRING "The web builds' optimisation and debug information (preset wasm-debug: -O0;-g); wasm-perf links at -O3")
if(UT3_WITH_PHYSX2 AND UT3_WITH_PHYSX3)
  # (both give the engine the same PhysX 2 calls)
  message(FATAL_ERROR "UT3_WITH_PHYSX2 and UT3_WITH_PHYSX3 exclude each other: the PhysX 2 arm sets UT3_WITH_PHYSX3=OFF")
endif()

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)

# Settings every package compiles with.
add_library(ut3_settings INTERFACE)
target_include_directories(ut3_settings INTERFACE ${CMAKE_SOURCE_DIR}/Source/Core/Inc/Licensee)
target_compile_definitions(ut3_settings INTERFACE
  UNICODE _UNICODE NDEBUG
  WITH_NOVODEX=$<OR:$<BOOL:${UT3_WITH_PHYSX2}>,$<BOOL:${UT3_WITH_PHYSX3}>>
  UT3_WITH_PHYSX3=$<BOOL:${UT3_WITH_PHYSX3}>
  WITH_FACEFX=$<BOOL:${UT3_WITH_FACEFX}> WITH_FACEFX_STUDIO=0 WITH_COLLADA=$<BOOL:${UT3_WITH_UNREALED}> WITH_TTS=0 USE_BINK_CODEC=0 WITH_GAMESPY=0 USING_REMOTECONTROL=0
  WITH_SPEEDTREE=$<BOOL:${UT3_WITH_SPEEDTREE}> WITH_SPEEDTREE_EXPORT=0 WITH_SPEEDTREE_MANGLE=0 UT3_SPEEDTREE_FROM_SOURCE=1
  UT3_WITH_D3D9=$<BOOL:${UT3_WITH_D3D9}>
  UT3_WITH_VKD3D=$<BOOL:${UT3_WITH_VKD3D}>
  UT3_WITH_D3D10=$<BOOL:${UT3_WITH_D3D10}>
  UT3_WITH_NVDXT=$<BOOL:${UT3_WITH_NVDXT}>
  UT3_WITH_EDITOR_COMMANDLETS=$<BOOL:${UT3_WITH_EDITOR_COMMANDLETS}>
  UT3_WITH_SDL2=$<BOOL:${UT3_WITH_SDL2}>
  UT3_WITH_GL=$<BOOL:${UT3_WITH_GL}>
  UT3_WITH_UNREALED=$<BOOL:${UT3_WITH_UNREALED}>
  UT3_WITH_POSTFX=$<BOOL:${UT3_WITH_POSTFX}>
  UT3_WITH_HDR=$<AND:$<BOOL:${UT3_WITH_HDR}>,$<BOOL:${UT3_WITH_POSTFX}>>)

# Whether the build is for an x86 processor: the SSE2 math the game's results were measured with is x86's. Another
# processor (ARM: Android) builds the same code without it.
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^([iI][3-6]86|x86|x86_64|[aA][mM][dD]64)$")
  set(UT3_TARGET_X86 TRUE)
else()
  set(UT3_TARGET_X86 FALSE)
endif()

# 64-bit ARM code without Advanced SIMD (NEON), for the Android emulator's ARM translation, which lacks some of its
# instructions (fcvtzs into a vector register). Floating point stays; the libraries take their plain C paths.
option(UT3_ARM_NO_ADVSIMD "64-bit ARM code without Advanced SIMD, for the Android emulator's ARM translation" OFF)
if(UT3_ARM_NO_ADVSIMD AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
  string(APPEND CMAKE_C_FLAGS " -march=armv8-a+nosimd")
  string(APPEND CMAKE_CXX_FLAGS " -march=armv8-a+nosimd")
endif()

if(WIN32)
  target_compile_definitions(ut3_settings INTERFACE _WINDOWS WIN32 _WIN32_WINNT=0x0600 WINVER=0x0600
    _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS _CRT_SECURE_NO_DEPRECATE)
endif()

if(MSVC)
  # Epic's projects: 4-byte struct packing, no RTTI, SSE, C++ exceptions. The 4-byte packing is a force-included
  # #pragma (Clang's /Zp4 cannot be raised again by #pragma pack). Floating point is precise, not Epic's fast: the
  # same results as the Linux and web builds, so that a timer or a random draw of the game falls on the same frame
  # in each (the physics comparisons run the two in step).
  # A 64-bit build takes the natural layout, as on 64-bit Linux: the script lays 8-byte members out on 8 there.
  if(CMAKE_SIZEOF_VOID_P EQUAL 4)
    target_compile_options(ut3_settings INTERFACE /FI${CMAKE_SOURCE_DIR}/Source/Core/Inc/UT3DefaultPack.h)
  endif()
  target_compile_options(ut3_settings INTERFACE
    /GR- /fp:precise /arch:SSE2 /EHsc /Zc:wchar_t /GF- /Gy /Oy-
    # The engine replaces operator delete(void*); C++14 sized deallocation would bypass it.
    /Zc:sizedDealloc-)
  if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    # Code written for Visual C++ 2005.
    # The engine calls member functions through null pointers and tests `this` inside them
    # (UStruct::IsChildOf, UObject::IsA): keep those tests.
    target_compile_options(ut3_settings INTERFACE -fms-compatibility -fms-extensions -fdelayed-template-parsing
      -fno-delete-null-pointer-checks -fno-strict-aliasing -Wno-everything)
    # Properties are destroyed and re-initialized in place (UArrayProperty::DestroyValue calls ~FArray and the
    # nulled pointer is read again): the stores a destructor makes must survive it.
    target_compile_options(ut3_settings INTERFACE -fno-lifetime-dse)
  endif()
endif()

if(UNIX)
  # The same language rules as the Windows build (code written for Visual C++ 2005), in GNU spelling.
  # i386 lays structs out with 4-byte alignment for 8-byte members, which is the 4-byte packing Epic's projects ask
  # of Visual C++, so no packing is forced here (wasm32 and 32-bit ARM do not: see the 8-byte types in
  # Core/Inc/UnUnix.h).
  target_compile_options(ut3_settings INTERFACE
    -fno-rtti
    -fms-extensions -fdelayed-template-parsing
    -fno-delete-null-pointer-checks -fno-strict-aliasing
    -fno-sized-deallocation -fwrapv -Wno-everything)
  # (the stores a destructor makes must survive it, as above; a compiler without the switch, the NDK's clang 19,
  # does not drop them)
  include(CheckCXXCompilerFlag)
  check_cxx_compiler_flag(-fno-lifetime-dse UT3_HAVE_NO_LIFETIME_DSE)
  if(UT3_HAVE_NO_LIFETIME_DSE)
    target_compile_options(ut3_settings INTERFACE -fno-lifetime-dse)
  endif()
  if(EMSCRIPTEN)
    # Threads are pthreads on workers; C++ exceptions are WebAssembly's own (no Asyncify in this build to clash
    # with them). The flags go to every object, third-party ones included.
    add_compile_options(-pthread -fwasm-exceptions)
    add_link_options(-pthread -fwasm-exceptions)
    # One optimisation level, and function names without DWARF: Binaryen takes most of an hour to optimise a
    # module of this size that carries DWARF.
    foreach(_cfg DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
      set(CMAKE_C_FLAGS_${_cfg} "")
      set(CMAKE_CXX_FLAGS_${_cfg} "")
    endforeach()
    add_compile_options(${UT3_WEB_OPT})
    add_link_options(${UT3_WEB_OPT})
    if(UT3_WEB_SIMD)
      add_compile_options(-msimd128)
    endif()
  else()
    if(UT3_TARGET_X86)
      # SSE2 math like the Windows build.
      target_compile_options(ut3_settings INTERFACE -msse2 -mfpmath=sse)
    else()
      # (ARM: a char is signed, as on x86, which the code expects; no multiply and add fused into one rounding,
      # which x86's SSE2 math does not do either)
      target_compile_options(ut3_settings INTERFACE -fsigned-char -ffp-contract=off)
    endif()
    target_compile_options(ut3_settings INTERFACE -fexceptions)
    if(ANDROID)
      # (bionic has threads in its C library; logcat and the native activity's libraries)
      target_link_libraries(ut3_settings INTERFACE dl m log android)
      # (the NDK's linker, lld, would link the libraries Epic's "#pragma comment(lib)" lines name for Visual C++)
      target_link_options(ut3_settings INTERFACE -Wl,--no-dependent-libraries)
    else()
      target_link_libraries(ut3_settings INTERFACE pthread dl m)
    endif()
  endif()
endif()

# The web build's sound: OpenAL Soft linked in, from the fork that has a Web Audio backend (the mixer on a thread
# of its own fills a ring in the shared memory, an AudioWorklet plays it), built as engine-uc2 builds it: its own
# options (C++20, SIMD through Emscripten's SSE headers, none of the engine's dialect flags), no wave writer, no
# dlopen, no EAX, no C++ modules (its web backend is written against the headers). Its exceptions are
# WebAssembly's, as the engine's are.
if(EMSCRIPTEN)
  include(FetchContent)
  set(OPENALSOFT_GIT_REPOSITORY "https://github.com/10-p/openal-soft-web.git"
      CACHE STRING "openal-soft git remote; its ufront/web branch carries the Web Audio backend")
  set(OPENALSOFT_GIT_TAG "ufront/web" CACHE STRING "openal-soft git ref")
  FetchContent_Declare(OpenALSoft GIT_REPOSITORY ${OPENALSOFT_GIT_REPOSITORY} GIT_TAG ${OPENALSOFT_GIT_TAG} GIT_SHALLOW TRUE)
  set(_UT3_SAVED_CXX_STANDARD "${CMAKE_CXX_STANDARD}")
  set(CMAKE_CXX_STANDARD 20)
  set(LIBTYPE STATIC CACHE STRING "" FORCE)
  foreach(opt ALSOFT_UTILS ALSOFT_EXAMPLES ALSOFT_TESTS ALSOFT_INSTALL ALSOFT_INSTALL_CONFIG
              ALSOFT_INSTALL_HRTF_DATA ALSOFT_INSTALL_AMBDEC_PRESETS ALSOFT_UPDATE_BUILD_VERSION
              ALSOFT_BACKEND_WAVE ALSOFT_CPUEXT_NEON ALSOFT_DLOPEN ALSOFT_EAX ALSOFT_ENABLE_MODULES)
    set(${opt} OFF CACHE BOOL "" FORCE)
  endforeach()
  set(ALSOFT_BACKEND_WEB ON CACHE BOOL "" FORCE)
  set(ALSOFT_BACKEND_NULL ON CACHE BOOL "" FORCE)
  set(ALSOFT_REQUIRE_SSE4_1 ON CACHE BOOL "" FORCE)
  set(CMAKE_POLICY_VERSION_MINIMUM 3.10)
  get_directory_property(_UT3_SAVED_DEFS COMPILE_DEFINITIONS)
  get_directory_property(_UT3_SAVED_OPTS COMPILE_OPTIONS)
  set_directory_properties(PROPERTIES COMPILE_DEFINITIONS "" COMPILE_OPTIONS "-O2;-g2")
  set(_UT3_SAVED_C_FLAGS "${CMAKE_C_FLAGS}")
  set(_UT3_SAVED_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
  string(APPEND CMAKE_C_FLAGS " -pthread -msimd128 -msse4.1")
  string(APPEND CMAKE_CXX_FLAGS " -pthread -fwasm-exceptions -msimd128 -msse4.1")
  FetchContent_MakeAvailable(OpenALSoft)
  set(CMAKE_C_FLAGS "${_UT3_SAVED_C_FLAGS}")
  set(CMAKE_CXX_FLAGS "${_UT3_SAVED_CXX_FLAGS}")
  set_directory_properties(PROPERTIES COMPILE_DEFINITIONS "${_UT3_SAVED_DEFS}" COMPILE_OPTIONS "${_UT3_SAVED_OPTS}")
  unset(CMAKE_POLICY_VERSION_MINIMUM)
  set(CMAKE_CXX_STANDARD "${_UT3_SAVED_CXX_STANDARD}")
  if(NOT TARGET OpenAL)
    message(FATAL_ERROR "openal-soft: expected target 'OpenAL' was not created")
  endif()
endif()

# Android's sound: the same OpenAL Soft fork as a shared library with the OpenSL ES backend (the NDK's own audio),
# which ALAudio loads with dlopen as it loads the system's on Linux, built as engine-uc2 builds it: its source is
# the one the app's build names (FETCHCONTENT_SOURCE_DIR_OPENALSOFT, Android/README.md); C++20 without the engine's
# flags; no C++ modules (the NDK's clang rejects libc++'s range adaptors across a module) and no RTKit (no D-Bus).
if(ANDROID)
  include(FetchContent)
  FetchContent_Declare(OpenALSoft GIT_REPOSITORY "https://github.com/10-p/openal-soft-web.git" GIT_TAG "ufront/web" GIT_SHALLOW TRUE)
  set(_UT3_SAVED_CXX_STANDARD "${CMAKE_CXX_STANDARD}")
  set(CMAKE_CXX_STANDARD 20)
  set(LIBTYPE SHARED CACHE STRING "" FORCE)
  foreach(opt ALSOFT_UTILS ALSOFT_EXAMPLES ALSOFT_TESTS ALSOFT_INSTALL ALSOFT_INSTALL_CONFIG
              ALSOFT_INSTALL_HRTF_DATA ALSOFT_INSTALL_AMBDEC_PRESETS ALSOFT_UPDATE_BUILD_VERSION
              ALSOFT_EAX ALSOFT_ENABLE_MODULES ALSOFT_RTKIT
              ALSOFT_BACKEND_PIPEWIRE ALSOFT_BACKEND_PULSEAUDIO ALSOFT_BACKEND_ALSA ALSOFT_BACKEND_OSS
              ALSOFT_BACKEND_JACK ALSOFT_BACKEND_SNDIO)
    set(${opt} OFF CACHE BOOL "" FORCE)
  endforeach()
  foreach(opt ALSOFT_BACKEND_OPENSL ALSOFT_REQUIRE_OPENSL ALSOFT_BACKEND_NULL ALSOFT_BACKEND_WAVE)
    set(${opt} ON CACHE BOOL "" FORCE)
  endforeach()
  set(CMAKE_POLICY_VERSION_MINIMUM 3.10)
  get_directory_property(_UT3_SAVED_DEFS COMPILE_DEFINITIONS)
  get_directory_property(_UT3_SAVED_OPTS COMPILE_OPTIONS)
  set_directory_properties(PROPERTIES COMPILE_DEFINITIONS "" COMPILE_OPTIONS "")
  FetchContent_MakeAvailable(OpenALSoft)
  set_directory_properties(PROPERTIES COMPILE_DEFINITIONS "${_UT3_SAVED_DEFS}" COMPILE_OPTIONS "${_UT3_SAVED_OPTS}")
  unset(CMAKE_POLICY_VERSION_MINIMUM)
  set(CMAKE_CXX_STANDARD "${_UT3_SAVED_CXX_STANDARD}")
  if(NOT TARGET OpenAL)
    message(FATAL_ERROR "openal-soft: expected target 'OpenAL' was not created")
  endif()
  if(UT3_ARM_NO_ADVSIMD AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$" AND TARGET alsoft.common)
    # (its FFT takes NEON on any 64-bit ARM, whether the compiler may use it or not)
    target_compile_definitions(alsoft.common PRIVATE PFFFT_SIMD_DISABLE)
  endif()
endif()

include(cmake/UT3Package.cmake)

add_subdirectory(Thirdparty)

if(UT3_WITH_PHYSX3)
  add_subdirectory(Source/NxCompat)
  if(NOT ANDROID)
    add_subdirectory(tools/dev/physcall)
  endif()
endif()
add_subdirectory(Source/Core)
add_subdirectory(Source/Engine)
add_subdirectory(Source/GameFramework)
add_subdirectory(Source/IpDrv)
add_subdirectory(Source/UWeb)
add_subdirectory(Source/UTGame)
add_subdirectory(Source/UnrealScriptTest)
add_subdirectory(Source/OnlineSubsystemPC)
add_subdirectory(Source/OnlineSubsystemGameSpy)
add_subdirectory(Source/NullAudio)
add_subdirectory(Source/ALAudio)
if(WIN32)
  include(cmake/UT3OpenALWindows.cmake)
endif()
if(UT3_WITH_LIBAV)
  include(cmake/UT3Libav.cmake)
  add_subdirectory(Source/LibavMovie)
endif()
if(WIN32)
  add_subdirectory(Source/WinDrv)
endif()
if(UT3_WITH_SDL2)
  add_subdirectory(Source/SDL2Drv)
endif()
if(UT3_WITH_GL)
  add_subdirectory(Source/UT3GLDrv)
  add_subdirectory(Source/SimpleGLDrv)
endif()
if(WIN32 AND UT3_WITH_D3D9)
  add_subdirectory(Source/D3D9Drv)
endif()
if(EMSCRIPTEN)
  add_subdirectory(Source/WebRTCDrv)
endif()
if(UT3_WITH_EDITOR_COMMANDLETS)
  add_subdirectory(Source/Editor)
endif()
if(UT3_WITH_UNREALED)
  add_subdirectory(Source/UnrealEd)
  add_subdirectory(Source/UTEditor)
endif()
add_subdirectory(Source/Launch)

# The script patches of patches/ (cmake/UT3Scripts.cmake).
include(cmake/UT3Scripts.cmake)

# The Android app's process set-up (Android/app/src/main/cpp/android_bridge.cpp): a small JNI library its
# GameActivity calls before SDL starts, to give the engine its game folder (UT3_ANDROID_BASEDIR, the working
# directory, $HOME).
if(ANDROID)
  add_library(ut3_android_bridge SHARED ${CMAKE_SOURCE_DIR}/Android/app/src/main/cpp/android_bridge.cpp)
  target_link_libraries(ut3_android_bridge PRIVATE android log)
endif()
