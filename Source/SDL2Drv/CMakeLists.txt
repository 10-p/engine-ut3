# Window, keyboard and mouse on SDL 2: the client of every build that has it (on Windows too, where WinDrv stays as
# the legacy client behind -windrv).
if(WIN32)
  # the vendored headers, import library and DLL (Thirdparty/SDL2/README.md); the DLL goes beside the exes
  set(UT3_SDL2_INCLUDE_DIR ${CMAKE_SOURCE_DIR}/Thirdparty/SDL2/include/SDL2)
  set(UT3_SDL2_LIBRARY ${CMAKE_SOURCE_DIR}/Thirdparty/SDL2/lib/Win32/SDL2.lib)
  file(COPY ${CMAKE_SOURCE_DIR}/Thirdparty/SDL2/lib/Win32/SDL2.dll DESTINATION ${CMAKE_BINARY_DIR}/Binaries)
elseif(EMSCRIPTEN)
  # Emscripten's own port of SDL 2 (built into the Emscripten cache on first use), with threads
  set(UT3_SDL2_INCLUDE_DIR "")
  set(UT3_SDL2_LIBRARY "")
else()
  find_library(UT3_SDL2_LIBRARY NAMES SDL2 REQUIRED)
  find_path(UT3_SDL2_INCLUDE_DIR NAMES SDL.h PATH_SUFFIXES SDL2 REQUIRED)
endif()

ut3_package(SDL2Drv
  SOURCES
    Src/SDL2Client.cpp
    Src/SDL2Drv.cpp
    Src/SDL2Pads.cpp
    Src/SDL2Splash.cpp
    Src/SDL2Viewport.cpp
  INCLUDES ${UT3_SDL2_INCLUDE_DIR}
  DEPENDS Engine NullAudio
)
if(UNIX AND NOT EMSCRIPTEN AND NOT APPLE)
  # viewports inside the windows of a toolkit (the editor's): X11 child windows
  find_library(UT3_X11_LIBRARY NAMES X11 REQUIRED)
  target_sources(SDL2Drv PRIVATE Src/SDL2ChildWindowX11.cpp)
  target_compile_definitions(SDL2Drv PRIVATE SDL2_CHILD_WINDOWS=1)
  target_link_libraries(SDL2Drv PUBLIC ${UT3_X11_LIBRARY})
endif()
if(EMSCRIPTEN)
  target_compile_options(SDL2Drv PUBLIC -sUSE_SDL=2)
  target_link_options(SDL2Drv PUBLIC -sUSE_SDL=2)
  # the page's paste events (SDL2Paste.js), for every program that links the client
  target_link_options(SDL2Drv PUBLIC "SHELL:--js-library ${CMAKE_CURRENT_SOURCE_DIR}/Src/SDL2Paste.js")
  set_property(TARGET SDL2Drv APPEND PROPERTY INTERFACE_LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/Src/SDL2Paste.js)
else()
  target_include_directories(SDL2Drv PUBLIC ${UT3_SDL2_INCLUDE_DIR})
  target_link_libraries(SDL2Drv PUBLIC ${UT3_SDL2_LIBRARY})
endif()
