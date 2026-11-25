# Third-party libraries built from the sources vendored here (see tools/dev/vendor-thirdparty.py).

# C as these libraries were written (definitions in the old style, implicit declarations)
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_EXTENSIONS ON)

add_library(ut3_thirdparty_settings INTERFACE)
if(UNIX)
  target_compile_options(ut3_thirdparty_settings INTERFACE -Wno-everything)
endif()
if(MSVC)
  target_compile_definitions(ut3_thirdparty_settings INTERFACE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
  if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
    target_compile_options(ut3_thirdparty_settings INTERFACE -Wno-everything)
  endif()
endif()

set(_Z zlib/Src)
add_library(zlib STATIC ${_Z}/adler32.c ${_Z}/compress.c ${_Z}/crc32.c ${_Z}/deflate.c ${_Z}/gzio.c ${_Z}/infback.c
  ${_Z}/inffast.c ${_Z}/inflate.c ${_Z}/inftrees.c ${_Z}/trees.c ${_Z}/uncompr.c ${_Z}/zutil.c)
target_include_directories(zlib PUBLIC zlib/Inc PRIVATE zlib/Src)
target_link_libraries(zlib PRIVATE ut3_thirdparty_settings)

set(_P libPNG)
add_library(png STATIC ${_P}/png.c ${_P}/pngerror.c ${_P}/pngget.c ${_P}/pngmem.c ${_P}/pngpread.c ${_P}/pngread.c
  ${_P}/pngrio.c ${_P}/pngrtran.c ${_P}/pngrutil.c ${_P}/pngset.c ${_P}/pngtrans.c ${_P}/pngwio.c ${_P}/pngwrite.c
  ${_P}/pngwtran.c ${_P}/pngwutil.c)
target_include_directories(png PUBLIC libPNG)
target_compile_definitions(png PRIVATE PNG_NO_MMX_CODE)
target_link_libraries(png PUBLIC zlib PRIVATE ut3_thirdparty_settings)

# Zstandard's decoder (the single file its sources generate, zstd 1.5.7): packages and texture levels a page's
# asset tree stores with it are read by every build.
add_library(zstddec STATIC zstd/zstddeclib.c)
target_include_directories(zstddec PUBLIC zstd)
target_link_libraries(zstddec PRIVATE ut3_thirdparty_settings)

file(GLOB _LZO_SOURCES CONFIGURE_DEPENDS lzopro/src/*.c)
add_library(lzopro STATIC ${_LZO_SOURCES})
target_include_directories(lzopro PUBLIC lzopro/include PRIVATE lzopro/src)
target_link_libraries(lzopro PRIVATE ut3_thirdparty_settings)

add_library(ogg STATIC libogg/src/bitwise.c libogg/src/framing.c)
target_include_directories(ogg PUBLIC libogg/include)
target_link_libraries(ogg PRIVATE ut3_thirdparty_settings)

set(_V libvorbis/lib)
add_library(vorbis STATIC ${_V}/analysis.c ${_V}/bitrate.c ${_V}/block.c ${_V}/codebook.c ${_V}/envelope.c
  ${_V}/floor0.c ${_V}/floor1.c ${_V}/info.c ${_V}/lookup.c ${_V}/lpc.c ${_V}/lsp.c ${_V}/mapping0.c ${_V}/mdct.c
  ${_V}/psy.c ${_V}/registry.c ${_V}/res0.c ${_V}/sharedbook.c ${_V}/smallft.c ${_V}/synthesis.c ${_V}/window.c
  ${_V}/vorbisenc.c ${_V}/vorbisfile.c)
target_include_directories(vorbis PUBLIC libvorbis/include PRIVATE libvorbis/lib)
target_link_libraries(vorbis PUBLIC ogg PRIVATE ut3_thirdparty_settings)

add_library(nvtristrip STATIC nvTriStrip/Src/NvTriStrip.cpp nvTriStrip/Src/NvTriStripObjects.cpp)
target_include_directories(nvtristrip PUBLIC nvTriStrip/Inc PRIVATE nvTriStrip/Src)
target_link_libraries(nvtristrip PRIVATE ut3_thirdparty_settings)

# SpeedTreeRT 4.1, the whole runtime (FULL_SPEEDTREE_LIB: no licence key is asked for). See SpeedTree/README.md.
if(UT3_WITH_SPEEDTREE)
  file(GLOB_RECURSE _ST_SOURCES CONFIGURE_DEPENDS SpeedTree/src/*.cpp)
  if(NOT MSVC)
    list(APPEND _ST_SOURCES SpeedTree/msvcrand.c)
  endif()
  add_library(speedtree STATIC ${_ST_SOURCES})
  target_include_directories(speedtree PUBLIC SpeedTree/include PRIVATE SpeedTree/src)
  target_compile_definitions(speedtree PRIVATE FULL_SPEEDTREE_LIB)
  # (the publisher of the source brought parts of it up to C++17; the rest is Visual C++ 2005's dialect)
  set_target_properties(speedtree PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
  if(NOT MSVC)
    target_compile_options(speedtree PRIVATE -fms-extensions)
  endif()
  # (written for Visual C++ 2005, whose headers bring in the C library's by themselves)
  set(_ST_C_HEADERS stddef.h stdlib.h string.h limits.h errno.h math.h)
  if(NOT MSVC)
    # SpeedTree/port.h: no BIG_ENDIAN from the C library, and Visual C++'s rand() for the trees. x87 arithmetic
    # would round differently from Visual C++'s too.
    list(APPEND _ST_C_HEADERS ${CMAKE_CURRENT_SOURCE_DIR}/SpeedTree/port.h)
    if(NOT EMSCRIPTEN AND UT3_TARGET_X86)
      target_compile_options(speedtree PRIVATE -msse2 -mfpmath=sse)
    endif()
  endif()
  foreach(_h ${_ST_C_HEADERS})
    if(MSVC)
      target_compile_options(speedtree PRIVATE /FI${_h})
    else()
      target_compile_options(speedtree PRIVATE "SHELL:-include ${_h}")
    endif()
  endforeach()
  target_link_libraries(speedtree PRIVATE ut3_thirdparty_settings)
endif()

# vkd3d-shader (Wine's vkd3d, LGPL): the HLSL compiler for builds without D3DX. See vkd3d/README.md.
if(UT3_WITH_VKD3D)
  file(GLOB _VKD3D_SOURCES vkd3d/libs/vkd3d-shader/*.c vkd3d/libs/vkd3d-common/*.c vkd3d/generated/*.c)
  add_library(vkd3d_shader STATIC ${_VKD3D_SOURCES} vkd3d/ut3/spirv_stub.c)
  target_include_directories(vkd3d_shader PRIVATE vkd3d/ut3 vkd3d/generated vkd3d/include/private vkd3d/libs/vkd3d-shader)
  target_include_directories(vkd3d_shader PUBLIC vkd3d/include)
  target_compile_definitions(vkd3d_shader PRIVATE _GNU_SOURCE HAVE_CONFIG_H LIBVKD3D_SHADER_SOURCE LIBVKD3D_COMMON_SOURCE)
  target_compile_options(vkd3d_shader PRIVATE -w)
  if(MSVC)
    # (Microsoft's C library has no <unistd.h>: ut3/win has what the sources take from it)
    target_include_directories(vkd3d_shader PRIVATE vkd3d/ut3/win)
    # (M_PI and its like from Microsoft's <math.h>)
    target_compile_definitions(vkd3d_shader PRIVATE _USE_MATH_DEFINES)
  endif()
endif()

# OpenAL 1.1 headers only: the engine loads the OpenAL library at run time.
add_library(openal_headers INTERFACE)
target_include_directories(openal_headers INTERFACE OpenAL/include)

# D3DX 9 (Windows, Direct3D builds): Microsoft's headers from Epic's 2007 drop and an import library for
# d3dx9_35.dll made from DirectX9/d3dx9_35.def. The DLL itself ships with the retail game's DirectX redistributable.
if(WIN32 AND UT3_WITH_D3D9)
  add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/d3dx9_35.lib
    COMMAND ${CMAKE_AR} /def:${CMAKE_CURRENT_SOURCE_DIR}/DirectX9/d3dx9_35.def /machine:x86
            /out:${CMAKE_CURRENT_BINARY_DIR}/d3dx9_35.lib
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/DirectX9/d3dx9_35.def VERBATIM)
  add_custom_target(d3dx9_importlib DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/d3dx9_35.lib)
  add_library(d3dx9 INTERFACE)
  add_dependencies(d3dx9 d3dx9_importlib)
  target_include_directories(d3dx9 SYSTEM INTERFACE DirectX9/Include)
  target_link_libraries(d3dx9 INTERFACE ${CMAKE_CURRENT_BINARY_DIR}/d3dx9_35.lib d3d9 dxguid)
endif()

# PhysX 2.7 (Windows reference build); see PhysX2/README.md. With the PhysX 2.7.3 SDK's headers at
# UT3_PHYSX273_SDK (not in the repository) the build is 2.7.3, the version the retail game ships, linked through
# import libraries made from that game's DLLs (PhysX2/def273); without them it is 2.7.2, AGEIA's headers and
# libraries from Epic's 2007 drop. The double-buffered scene wrapper (Nxd) is in no drop, so it is switched off.
set(UT3_PHYSX273_SDK "${CMAKE_SOURCE_DIR}/../.cache/physx273/linux/root/usr/include/PhysX/v2.7.3/SDKs" CACHE PATH
  "the PhysX 2.7.3 SDK's SDKs folder (headers), for the Windows reference build")
if(WIN32 AND UT3_WITH_PHYSX2)
  add_library(physx2 INTERFACE)
  target_compile_definitions(physx2 INTERFACE SUPPORT_DOUBLE_BUFFERING=0)
  if(EXISTS "${UT3_PHYSX273_SDK}/Physics/include/NxPhysics.h")
    set(UT3_PHYSX2_VERSION 2.7.3 CACHE INTERNAL "the PhysX 2 the Windows reference build is linked with")
    # (NxQuickLoad, a faster way to make convex meshes from cooked data, is a static library of the 2007 drop
    # built for 2.7.2; the meshes are the same made the ordinary way)
    target_compile_definitions(physx2 INTERFACE USE_QUICKLOAD_CONVEX=0)
    target_include_directories(physx2 SYSTEM INTERFACE ${UT3_PHYSX273_SDK}/Foundation/include ${UT3_PHYSX273_SDK}/Physics/include
      ${UT3_PHYSX273_SDK}/Cooking/Include ${UT3_PHYSX273_SDK}/NxCharacter/include ${UT3_PHYSX273_SDK}/PhysXLoader/include)
    foreach(_l PhysXLoader NxCooking NxCharacter)
      add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/${_l}-273.lib
        COMMAND ${CMAKE_AR} /def:${CMAKE_CURRENT_SOURCE_DIR}/PhysX2/def273/${_l}.def /machine:x86
                /out:${CMAKE_CURRENT_BINARY_DIR}/${_l}-273.lib
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/PhysX2/def273/${_l}.def VERBATIM)
      target_link_libraries(physx2 INTERFACE ${CMAKE_CURRENT_BINARY_DIR}/${_l}-273.lib)
      list(APPEND _physx273_libs ${CMAKE_CURRENT_BINARY_DIR}/${_l}-273.lib)
    endforeach()
    add_custom_target(physx273_importlibs DEPENDS ${_physx273_libs})
    add_dependencies(physx2 physx273_importlibs)
  else()
    set(UT3_PHYSX2_VERSION 2.7.2 CACHE INTERNAL "the PhysX 2 the Windows reference build is linked with")
    foreach(_c Foundation Physics Cooking NxCharacter PhysXLoader Quickload)
      target_include_directories(physx2 SYSTEM INTERFACE PhysX2/${_c}/include)
    endforeach()
    foreach(_l PhysXLoader NxCooking NxCharacter NxQuickLoad)
      target_link_libraries(physx2 INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/PhysX2/lib/win32/${_l}.lib)
    endforeach()
  endif()
  message(STATUS "PhysX 2 for the reference build: ${UT3_PHYSX2_VERSION}")
endif()

# rgbcx (bc7enc_rdo's BC1-5 encoder, MIT or public domain; tools/dev/vendor-rgbcx.sh): the DXT encoder of texture
# import and light-map building where nvDXT is not built (UT3_WITH_NVDXT), at its highest quality level.
add_library(rgbcx STATIC rgbcx/rgbcx.cpp)
target_include_directories(rgbcx PUBLIC rgbcx)
target_link_libraries(rgbcx PRIVATE ut3_thirdparty_settings)
set_target_properties(rgbcx PROPERTIES CXX_STANDARD 14 CXX_STANDARD_REQUIRED ON)

# The texture encoders of the OpenGL renderer's S3TC transcoding (a graphics card that reads no S3TC: phones):
# etcpak and ARM's astc-encoder, their codec sources (tools/dev/vendor-texencoders.sh) behind
# texencoders/texencoders.h. Each picks its vector code from the compiler's target macros; the web build gives
# them WebAssembly SIMD through Emscripten's SSE headers, as it gives OpenAL Soft.
if(UT3_WITH_GL AND UNIX)
  file(GLOB _ASTCENC_SOURCES astcenc/Source/astcenc_*.cpp)
  add_library(texencoders STATIC texencoders/texencoders.cpp
    etcpak/ProcessRGB.cpp etcpak/Tables.cpp etcpak/Dither.cpp ${_ASTCENC_SOURCES})
  target_include_directories(texencoders PRIVATE etcpak astcenc/Source PUBLIC texencoders)
  set_target_properties(texencoders PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
  target_compile_options(texencoders PRIVATE -O3 -Wno-everything)
  if(EMSCRIPTEN)
    target_compile_options(texencoders PRIVATE -msimd128 -msse4.1)
    # (the umbrella header of the x86 intrinsics, which Emscripten has not: texencoders/wasm/x86intrin.h)
    target_include_directories(texencoders BEFORE PRIVATE texencoders/wasm)
  elseif(UT3_TARGET_X86)
    # (the encoders' fast code is SSE4.1's; they only run for a graphics card without S3TC, which no PC of a
    # processor older than that has; on ARM they take NEON by themselves)
    target_compile_options(texencoders PRIVATE -msse4.1 -mfpmath=sse)
    if(CMAKE_SIZEOF_VOID_P EQUAL 4)
      # (etcpak stores vectors to plain arrays on the stack, which 64-bit x86 aligns for it: texencoders/unaligned_x86_32.h)
      target_compile_options(texencoders PRIVATE -mstackrealign -include ${CMAKE_CURRENT_SOURCE_DIR}/texencoders/unaligned_x86_32.h)
    endif()
  elseif(UT3_ARM_NO_ADVSIMD)
    # (astc-encoder takes NEON on any 64-bit ARM, whether the compiler may use it or not)
    target_compile_definitions(texencoders PRIVATE ASTCENC_NEON=0)
  endif()
endif()

# PhysX 3.4 from NVIDIA's source (BSD licence; PhysX34/NVIDIA-README.md), one static library: foundation, task,
# common, low level, scene query, simulation controller, cloth, particles, the SDK, extensions and cooking. The
# flags are its Linux makefiles'. On 32-bit x86 it wants doubles aligned to 8 bytes: what includes its headers is
# compiled that way too (physx34's interface option).
if(UT3_WITH_PHYSX3)
  include(PhysX34/sources.cmake)
  if(WIN32)
    # (the foundation's system layer: Windows' files in place of the Linux makefiles' Unix ones)
    list(TRANSFORM PHYSX34_SOURCES REPLACE "foundation/src/unix/PsUnix" "foundation/src/windows/PsWindows")
    list(TRANSFORM PHYSX34_INCLUDE_DIRS REPLACE "foundation/include/unix" "foundation/include/windows")
  endif()
  if(ANDROID)
    # (its thread code asks the NDK's cpufeatures for the processor count; NVIDIA ships that helper with it)
    list(APPEND PHYSX34_SOURCES PxShared/src/foundation/externals/src/android/cpu-features.c)
  endif()
  list(TRANSFORM PHYSX34_SOURCES PREPEND PhysX34/)
  list(TRANSFORM PHYSX34_INCLUDE_DIRS PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/PhysX34/)
  add_library(physx34 STATIC ${PHYSX34_SOURCES})
  target_include_directories(physx34 PRIVATE ${PHYSX34_INCLUDE_DIRS})
  target_include_directories(physx34 SYSTEM INTERFACE PhysX34/Include PhysX34/PxShared/include)
  target_compile_definitions(physx34 PUBLIC PX_PHYSX_STATIC_LIB NDEBUG PX_SUPPORT_PVD=0 PX_FOUNDATION_DLL=0
    PRIVATE PX_COOKING PX_BUILD_NUMBER=0)
  if(MSVC)
    target_compile_options(physx34 PRIVATE /GR- /EHs-c- /O2 /clang:-fno-strict-aliasing)
    target_compile_definitions(physx34 PRIVATE _HAS_EXCEPTIONS=0 WIN32_LEAN_AND_MEAN)
  else()
    target_compile_options(physx34 PRIVATE -fno-exceptions -fno-rtti -fno-strict-aliasing -O3)
  endif()
  if(EMSCRIPTEN)
    # (its vector code is SSE2's, which Emscripten's headers give through WebAssembly SIMD; without it, its scalar code)
    if(UT3_WEB_PHYSX_SIMD)
      target_compile_options(physx34 PUBLIC -msimd128 -msse2)
    endif()
  elseif(MSVC)
    # (the Microsoft ABI aligns doubles to 8 bytes already)
    target_compile_options(physx34 PUBLIC /clang:-msse2 /clang:-mfpmath=sse)
  elseif(UT3_TARGET_X86)
    target_compile_options(physx34 PUBLIC -msse2 -mfpmath=sse)
    if(CMAKE_SIZEOF_VOID_P EQUAL 4)
      target_compile_options(physx34 PUBLIC -malign-double)
    endif()
  endif()
  if(WIN32 OR CMAKE_SIZEOF_VOID_P EQUAL 8)
    # (no CUDA, as on 32-bit Linux and the web: PhysX's GPU module and indicator are NVIDIA's binaries, which it
    # would otherwise call on Windows and 64-bit Linux)
    target_compile_definitions(physx34 PUBLIC DISABLE_CUDA_PHYSX)
  endif()
  set_target_properties(physx34 PROPERTIES CXX_STANDARD 14 UNITY_BUILD OFF)
  target_link_libraries(physx34 PRIVATE ut3_thirdparty_settings)
endif()

# wxWidgets, the editor's window toolkit: on Windows 2.8.9 from the sources here; elsewhere 3.1.5, which the build tree
# builds for itself (cmake/UT3Wx.cmake: GTK 3 on Linux, the WebAssembly port for a page), found through its wx-config.
if(WIN32 AND UT3_WITH_UNREALED)
  add_subdirectory(wxWidgets)
elseif(UT3_WITH_UNREALED)
  include(${CMAKE_SOURCE_DIR}/cmake/UT3Wx.cmake)
  execute_process(COMMAND ${UT3_WX_CONFIG} --cxxflags OUTPUT_VARIABLE _WX_CXXFLAGS OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE _WX_RESULT)
  if(NOT _WX_RESULT EQUAL 0)
    message(FATAL_ERROR "UT3_WITH_UNREALED: no wxWidgets at ${UT3_WX_CONFIG} (cmake/UT3Wx.cmake)")
  endif()
  execute_process(COMMAND ${UT3_WX_CONFIG} --libs std,aui OUTPUT_VARIABLE _WX_LIBS OUTPUT_STRIP_TRAILING_WHITESPACE)
  separate_arguments(_WX_CXXFLAGS)
  # (a toolkit built without exceptions says so to its users too; the editor keeps the engine's exception setting)
  list(REMOVE_ITEM _WX_CXXFLAGS -fno-exceptions)
  separate_arguments(_WX_LIBS)
  add_library(wxwidgets INTERFACE)
  target_compile_options(wxwidgets INTERFACE ${_WX_CXXFLAGS})
  # (wxString hands out 16-bit text, the engine's TCHAR, and never narrow text by itself)
  target_compile_definitions(wxwidgets INTERFACE UT3_WX_STATIC=1 UT3_WX3=1
    wxNO_UNSAFE_WXSTRING_CONV=1 wxNO_NARROW_CSTRDATA_CONV=1)
  target_link_libraries(wxwidgets INTERFACE ${_WX_LIBS})
endif()

# The FaceFX SDK 1.74 (OC3 Entertainment), from the May 2011 drop's External/FaceFX/FxSDK: retail's exe has 1.71, whose
# archives this one reads; its sources only, the engine's glue is Engine/Src/UnFaceFX*.cpp.
if(UT3_WITH_FACEFX)
  file(GLOB _FX_SOURCES FaceFX/FxSDK/Src/*.cpp)
  add_library(facefx STATIC ${_FX_SOURCES})
  target_include_directories(facefx PUBLIC FaceFX/FxSDK/Inc)
  target_link_libraries(facefx PRIVATE ut3_thirdparty_settings)
endif()

# FCollada 1.14 (Feeling Software, MIT) with its libxml2 2.6.19 (MIT): the Editor package's COLLADA import and
# export. From the March 2007 drop, which carried it (External/FCollada-1.14); Epic's later code is written for this
# version. Off Windows its characters are 16-bit like the engine's (FCOLLADA_CHAR16, FUtils/FUChar16.h). An editor
# build's only: the import asks which resources to take in UnrealEd's dialog.
if(UT3_WITH_UNREALED)
  file(GLOB _FC_SOURCES FCollada/FCollada.cpp FCollada/FCDocument/*.cpp FCollada/FMath/*.cpp FCollada/FUtils/*.cpp)
  set(_LX FCollada/LibXML)
  set(_FC_XML_SOURCES ${_LX}/SAX.c ${_LX}/entities.c ${_LX}/encoding.c ${_LX}/error.c ${_LX}/parserInternals.c
    ${_LX}/parser.c ${_LX}/tree.c ${_LX}/hash.c ${_LX}/list.c ${_LX}/xmlIO.c ${_LX}/xmlmemory.c ${_LX}/uri.c ${_LX}/valid.c
    ${_LX}/xlink.c ${_LX}/HTMLparser.c ${_LX}/HTMLtree.c ${_LX}/debugXML.c ${_LX}/xinclude.c ${_LX}/nanohttp.c
    ${_LX}/nanoftp.c ${_LX}/DOCBparser.c ${_LX}/catalog.c ${_LX}/globals.c ${_LX}/threads.c ${_LX}/c14n.c
    ${_LX}/xmlstring.c ${_LX}/xmlregexp.c ${_LX}/xmlunicode.c ${_LX}/xmlreader.c ${_LX}/relaxng.c ${_LX}/dict.c
    ${_LX}/SAX2.c ${_LX}/xmlwriter.c ${_LX}/legacy.c ${_LX}/chvalid.c ${_LX}/pattern.c ${_LX}/xmlsave.c)
  add_library(fcollada STATIC ${_FC_SOURCES} ${_FC_XML_SOURCES})
  target_include_directories(fcollada PUBLIC FCollada FCollada/LibXML/include PRIVATE FCollada/LibXML)
  # (LIBXML_STATIC: libxml2 is in the library, not a DLL; without it its globals are defined in every file on Windows)
  target_compile_definitions(fcollada PUBLIC UNICODE _UNICODE LIBXML_STATIC PRIVATE FCOLLADA_INTERNAL)
  if(NOT WIN32)
    target_compile_definitions(fcollada PUBLIC LINUX FCOLLADA_CHAR16)
    target_compile_options(fcollada PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fms-extensions -fdelayed-template-parsing>)
  endif()
  target_link_libraries(fcollada PRIVATE ut3_thirdparty_settings)
endif()

# John Ratcliff's convex decomposition, for the editor's collision tools
if(UT3_WITH_UNREALED)
  file(GLOB _CD_SOURCES ConvexDecomposition/ConvexDecomposition/*.cpp)
  add_library(convexdecomposition STATIC ${_CD_SOURCES})
  target_include_directories(convexdecomposition PUBLIC ConvexDecomposition/ConvexDecomposition)
  target_link_libraries(convexdecomposition PRIVATE ut3_thirdparty_settings)
  if(NOT WIN32)
    # written for Visual C++: templates are checked when used, and the C library has stricmp
    target_compile_options(convexdecomposition PRIVATE -fms-extensions -fdelayed-template-parsing -fpermissive
      -Wno-everything)
    target_compile_definitions(convexdecomposition PRIVATE stricmp=strcasecmp strnicmp=strncasecmp)
  endif()
endif()
