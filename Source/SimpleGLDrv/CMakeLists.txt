# The simple OpenGL renderer (-SIMPLEGLRENDERER): UT3GLDrv's device with Epic's hand-built mobile shaders for the base
# pass of meshes, for weak graphics hardware.
ut3_package(SimpleGLDrv
  SOURCES
    Src/SimpleGLDrv.cpp
  DEPENDS Engine SDL2Drv UT3GLDrv
)
