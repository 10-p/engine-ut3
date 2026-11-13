cmake_minimum_required(VERSION 3.24)
project(engine-ut3 LANGUAGES C CXX)

# Unreal Engine 3 (build 3717) carrying Unreal Tournament 3. One static library per engine package, linked into one
# executable per game, as Epic's Visual Studio projects do. See BUILD.md.

option(UT3_WITH_D3D9   "Direct3D 9 renderer (Windows only; needs d3dx9)" OFF)
option(UT3_WITH_PHYSX2 "PhysX 2.7 physics (Windows only; binary SDK)" OFF)
option(UT3_WITH_OPENAL "OpenAL audio device (ALAudio)" OFF)
option(UT3_WITH_EDITOR_COMMANDLETS "Editor package without its UI: script compiler, cooker and the other commandlets" ON)
option(UT3_USE_PCH "Precompiled headers" ON)

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)

# Settings every package compiles with.
add_library(ut3_settings INTERFACE)
target_include_directories(ut3_settings INTERFACE ${CMAKE_SOURCE_DIR}/Source/Core/Inc/Licensee)
target_compile_definitions(ut3_settings INTERFACE
  UNICODE _UNICODE NDEBUG __UNREAL__
  WITH_NOVODEX=$<BOOL:${UT3_WITH_PHYSX2}>
  WITH_FACEFX=0 WITH_TTS=0 WITH_SPEEDTREE=0 USE_BINK_CODEC=0 WITH_GAMESPY=0 USING_REMOTECONTROL=0
  UT3_WITH_D3D9=$<BOOL:${UT3_WITH_D3D9}>
  UT3_WITH_EDITOR_COMMANDLETS=$<BOOL:${UT3_WITH_EDITOR_COMMANDLETS}>)

if(WIN32)
  target_compile_definitions(ut3_settings INTERFACE _WINDOWS WIN32 _WIN32_WINNT=0x0600 WINVER=0x0600
    _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS _CRT_SECURE_NO_DEPRECATE)
endif()

if(MSVC)
  # Epic's projects: 4-byte struct packing, no RTTI, fast floating point, SSE, C++ exceptions.
  # The 4-byte packing is a force-included #pragma (Clang's /Zp4 cannot be raised again by #pragma pack).
  target_compile_options(ut3_settings INTERFACE /FI${CMAKE_SOURCE_DIR}/Source/Core/Inc/UT3DefaultPack.h
    /GR- /fp:fast /arch:SSE /EHsc /Zc:wchar_t /GF- /Gy)
  if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    # Code written for Visual C++ 2005.
    target_compile_options(ut3_settings INTERFACE -fms-compatibility -fms-extensions -fdelayed-template-parsing
      -Wno-everything)
  endif()
endif()

include(cmake/UT3Package.cmake)

add_subdirectory(Thirdparty)

add_subdirectory(Source/Core)
