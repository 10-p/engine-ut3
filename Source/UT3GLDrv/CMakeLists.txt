# The OpenGL renderer (OpenGL 3.3 core, on SDL 2's window): runs the game's Direct3D 9 shader bytecode as GLSL.
ut3_package(UT3GLDrv
  SOURCES
    Src/D3D9ToGLSL.cpp
    Src/UT3GLBuffers.cpp
    Src/UT3GLCommands.cpp
    Src/UT3GLDevice.cpp
    Src/UT3GLDrv.cpp
    Src/UT3GLRenderTarget.cpp
    Src/UT3GLShaders.cpp
    Src/UT3GLSimple.cpp
    Src/UT3GLState.cpp
    Src/UT3GLTexture.cpp
  DEPENDS Engine SDL2Drv
)

if(EMSCRIPTEN)
  # the context is WebGL 2's, and the renderer looks its functions up by name
  target_link_options(UT3GLDrv PUBLIC -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sGL_ENABLE_GET_PROC_ADDRESS=1)
endif()
