# The OpenGL renderer (OpenGL 3.3 core, on SDL 2's window): runs the game's Direct3D 9 shader bytecode as GLSL.
ut3_package(UT3GLDrv
  SOURCES
    Src/D3D9ToGLSL.cpp
    Src/UT3GLBuffers.cpp
    Src/UT3GLCommands.cpp
    Src/UT3GLDevice.cpp
    Src/UT3GLDrv.cpp
    Src/UT3GLPresent.cpp
    Src/UT3GLRenderTarget.cpp
    Src/UT3GLShaders.cpp
    Src/UT3GLState.cpp
    Src/UT3GLTexture.cpp
    Src/UT3GLTranscode.cpp
  DEPENDS Engine SDL2Drv
)
# (the HDR frame through a Vulkan swap chain: headers only, the library is loaded through SDL when HDR is on)
if(UT3_WITH_HDR AND UT3_WITH_POSTFX AND UT3_WITH_VULKAN_PRESENT AND NOT EMSCRIPTEN AND NOT ANDROID)
  target_sources(UT3GLDrv PRIVATE Src/UT3GLPresentVulkan.cpp)
  target_include_directories(UT3GLDrv PRIVATE ${CMAKE_SOURCE_DIR}/Thirdparty/Vulkan-Headers)
  target_compile_definitions(UT3GLDrv PRIVATE UT3_WITH_VULKAN_PRESENT=1)
endif()
# (whether the display shows HDR, for the menu: DXGI on Windows, the Wayland compositor's colour management on Linux)
if(UT3_WITH_HDR AND UT3_WITH_POSTFX AND WIN32)
  target_sources(UT3GLDrv PRIVATE Src/UT3GLHDRDisplayDXGI.cpp)
elseif(UT3_WITH_HDR AND UT3_WITH_POSTFX AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT ANDROID)
  target_sources(UT3GLDrv PRIVATE Src/UT3GLHDRDisplayWayland.cpp)
endif()
# (S3TC textures for a graphics card that reads none: see Src/UT3GLTranscode.cpp)
if(TARGET texencoders)
  target_link_libraries(UT3GLDrv PRIVATE texencoders)
  target_compile_definitions(UT3GLDrv PRIVATE UT3GL_TRANSCODE=1)
endif()

if(EMSCRIPTEN)
  # the context is WebGL 2's, or WebGL 1's for the simple renderer built on this one, and the renderer looks its
  # functions up by name
  target_link_options(UT3GLDrv PUBLIC -sMIN_WEBGL_VERSION=1 -sMAX_WEBGL_VERSION=2 -sGL_ENABLE_GET_PROC_ADDRESS=1)
endif()
