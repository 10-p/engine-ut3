# Window, keyboard and mouse on SDL 2: the client of the builds that are not Windows-only.
find_library(UT3_SDL2_LIBRARY NAMES SDL2 REQUIRED)
find_path(UT3_SDL2_INCLUDE_DIR NAMES SDL.h PATH_SUFFIXES SDL2 REQUIRED)

ut3_package(SDL2Drv
  SOURCES
    Src/SDL2Client.cpp
    Src/SDL2Drv.cpp
    Src/SDL2Viewport.cpp
  INCLUDES ${UT3_SDL2_INCLUDE_DIR}
  DEPENDS Engine NullAudio
)
target_include_directories(SDL2Drv PUBLIC ${UT3_SDL2_INCLUDE_DIR})
target_link_libraries(SDL2Drv PUBLIC ${UT3_SDL2_LIBRARY})
