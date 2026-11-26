# Window, keyboard and mouse on SDL 2: the client of every build that has it (on Windows too, where WinDrv stays as
# the legacy client behind -windrv).
if(WIN32)
  # SDL 2 from its source, the release the sibling engines build, linked in statically: no DLL beside the exe.
  include(FetchContent)
  set(UT3_SDL2_GIT "https://github.com/libsdl-org/SDL.git" CACHE STRING "SDL's repository, for the Windows builds")
  set(UT3_SDL2_TAG "release-2.32.10" CACHE STRING "SDL's release tag")
  FetchContent_Declare(SDL2 GIT_REPOSITORY ${UT3_SDL2_GIT} GIT_TAG ${UT3_SDL2_TAG} GIT_SHALLOW TRUE)
  foreach(_opt SDL_SHARED SDL_TEST SDL2_DISABLE_SDL2MAIN SDL_INSTALL_TESTS)
    set(${_opt} OFF CACHE BOOL "" FORCE)
  endforeach()
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(SDL2)
  set(UT3_SDL2_INCLUDE_DIR "")
  set(UT3_SDL2_LIBRARY SDL2::SDL2-static)
elseif(ANDROID)
  # SDL 2 from the source the Android app's build names (FETCHCONTENT_SOURCE_DIR_SDL2: SDLActivity's Java classes
  # come from the same tree, Android/README.md), a shared library as SDL's activity loads it.
  include(FetchContent)
  FetchContent_Declare(SDL2 GIT_REPOSITORY "https://github.com/libsdl-org/SDL.git" GIT_TAG "release-2.32.10" GIT_SHALLOW TRUE)
  foreach(_opt SDL_STATIC SDL_TEST SDL_INSTALL_TESTS)
    set(${_opt} OFF CACHE BOOL "" FORCE)
  endforeach()
  set(SDL_SHARED ON CACHE BOOL "" FORCE)
  set(SDL2_DISABLE_SDL2MAIN ON CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(SDL2)
  set(UT3_SDL2_INCLUDE_DIR "")
  set(UT3_SDL2_LIBRARY SDL2::SDL2)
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
    Src/SDL2Android.cpp
    Src/SDL2Client.cpp
    Src/SDL2Drv.cpp
    Src/SDL2Pads.cpp
    Src/SDL2Splash.cpp
    Src/SDL2Viewport.cpp
  INCLUDES ${UT3_SDL2_INCLUDE_DIR}
  DEPENDS Engine NullAudio
)
if(UNIX AND NOT EMSCRIPTEN AND NOT APPLE AND NOT ANDROID)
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
