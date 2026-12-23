# wxWidgets 3.1.5, the toolkit of UnrealEd off Windows, built for one port and installed into WX_PREFIX. The engine's
# configure runs this project once per build tree (cmake/UT3Wx.cmake); it is not a part of the engine's build.
#
#   gtk3-i386  the GTK 3 port for 32-bit Linux (preset native-ed): the release's sources (tag v3.1.5), GTK 3's 32-bit
#              development files unpacked from the distribution's packages into a sysroot of the build tree
#              (gtk3-i386-sysroot.cmake; nothing is installed), built static, without RTTI as the engine is
#              compiled, with its own copies of libpng and zlib, their names prefixed
#   gtk3       the same for the host's own architecture, on the system's GTK 3 development files
#   wasm       the WebAssembly port (ahilss/wxWidgets-wasm: wxUniversal drawn on canvases; preset wasm-ed), built as the
#              engine's web build is: threads, WebAssembly exceptions, no RTTI
#
# Both take Thirdparty/wxWidgets3/char16-text.patch (wxString takes and gives 16-bit text, the engine's TCHAR); the
# web port also wasm-port.patch (what the port lacks for a program on a worker: modal loops, page element names,
# input and double clicks, menus, scrolling, the file dialog's Enter and OK on folders, 2.8's constructors),
# wasm-async-drawing.patch, wasm-title-bars.patch and wasm-windows.patch (the order windows lie in, sizing them by
# their edges, a frame's bars and the controls on them, painting in long tasks, Ctrl+A in text boxes).
# WX_SOURCE_DIR names a source tree to copy instead of fetching one (for the web port: the fork with its bundled
# libraries in src/png, src/zlib, src/expat, src/jpeg).
cmake_minimum_required(VERSION 3.24)
project(ut3_wx NONE)
include(ExternalProject)

set(WX_PORT "" CACHE STRING "gtk3-i386, gtk3 or wasm")
set(WX_PREFIX "" CACHE PATH "where the toolkit is installed")
set(UT3_SOURCE "" CACHE PATH "engine-ut3's source folder")
set(WX_SOURCE_DIR "" CACHE PATH "a source tree to copy instead of fetching one")
set(WX_GTK3_SYSROOT "" CACHE PATH "gtk3-i386: GTK 3's 32-bit development files unpacked before (gtk3-i386-sysroot.cmake)")
set(WX_C_COMPILER "" CACHE FILEPATH "the engine's C compiler")
set(WX_CXX_COMPILER "" CACHE FILEPATH "the engine's C++ compiler")
set(WX_EMSCRIPTEN_ROOT "" CACHE PATH "Emscripten's folder (emconfigure, emmake), for the web port")
set(WX_UPSTREAM_GIT "https://github.com/wxWidgets/wxWidgets.git" CACHE STRING "wxWidgets' repository")
set(WX_UPSTREAM_TAG "v3.1.5" CACHE STRING "the release")
set(WX_WASM_GIT "https://github.com/ahilss/wxWidgets-wasm.git" CACHE STRING "the WebAssembly port's repository")
set(WX_WASM_COMMIT "293bd9febaea31375447a83f0aec79f022135ac1" CACHE STRING "the port's commit the patches are made for")
find_program(WX_MAKE NAMES gmake make REQUIRED)
find_program(WX_PATCH NAMES patch REQUIRED)
cmake_host_system_information(RESULT _cores QUERY NUMBER_OF_LOGICAL_CORES)
set(WX_JOBS ${_cores} CACHE STRING "parallel jobs of its make")
set(_P ${UT3_SOURCE}/Thirdparty/wxWidgets3)

if(WX_SOURCE_DIR)
  set(_fetch DOWNLOAD_COMMAND ${CMAKE_COMMAND} -E copy_directory ${WX_SOURCE_DIR} <SOURCE_DIR>)
elseif(WX_PORT STREQUAL "wasm")
  set(_fetch GIT_REPOSITORY ${WX_WASM_GIT} GIT_TAG ${WX_WASM_COMMIT} GIT_SUBMODULES src/png src/zlib src/expat src/jpeg
    GIT_PROGRESS TRUE UPDATE_DISCONNECTED TRUE)
else()
  set(_fetch GIT_REPOSITORY ${WX_UPSTREAM_GIT} GIT_TAG ${WX_UPSTREAM_TAG} GIT_SHALLOW TRUE
    GIT_SUBMODULES src/png src/zlib src/expat src/jpeg GIT_PROGRESS TRUE UPDATE_DISCONNECTED TRUE)
endif()

# What both builds leave out: what UnrealEd does not use, and what the toolkit would take from the system.
set(_common --disable-shared --enable-unicode --disable-debug --enable-compat28 --enable-no_rtti --without-opengl
  --without-libtiff --with-libjpeg=builtin --with-libpng=builtin --with-zlib=builtin --with-regex=builtin
  --disable-webview --disable-mediactrl --disable-stc --disable-ribbon --disable-propgrid --disable-xlocale
  --disable-precomp-headers --disable-tests --prefix=${WX_PREFIX})

if(WX_PORT MATCHES "^gtk3")
  set(_env CC=${WX_C_COMPILER} CXX=${WX_CXX_COMPILER} "CFLAGS=-O1 -w" "CXXFLAGS=-O1 -w")
  set(_host)
  set(_deps)
  if(WX_PORT STREQUAL "gtk3-i386")
    if(WX_GTK3_SYSROOT)
      set(_root ${WX_GTK3_SYSROOT})
    else()
      set(_root ${CMAKE_BINARY_DIR}/gtk3-i386-sysroot)
      ExternalProject_Add(gtk3_sysroot
        DOWNLOAD_COMMAND "" CONFIGURE_COMMAND "" INSTALL_COMMAND ""
        BUILD_COMMAND ${CMAKE_COMMAND} -DROOT=${_root} -DWORK=${CMAKE_BINARY_DIR}/gtk3-i386-debs
          -P ${UT3_SOURCE}/cmake/deps/wx/gtk3-i386-sysroot.cmake
        USES_TERMINAL_BUILD TRUE)
      set(_deps DEPENDS gtk3_sysroot)
    endif()
    set(_env "CC=${WX_C_COMPILER} -m32" "CXX=${WX_CXX_COMPILER} -m32" "CFLAGS=-O1 -w" "CXXFLAGS=-O1 -w"
      PKG_CONFIG=i686-linux-gnu-pkg-config
      PKG_CONFIG_PATH=${_root}/usr/lib/i386-linux-gnu/pkgconfig:${_root}/usr/share/pkgconfig
      # (configure empties the library folder list of a cross build)
      PKG_CONFIG_LIBDIR=/usr/lib/i386-linux-gnu/pkgconfig:/usr/share/pkgconfig:/usr/lib/pkgconfig)
    set(_host --host=i686-linux-gnu --build=x86_64-linux-gnu)
  endif()
  ExternalProject_Add(wx
    ${_fetch}
    ${_deps}
    PREFIX ${CMAKE_BINARY_DIR}/wx
    PATCH_COMMAND ${WX_PATCH} -p1 -N -i ${_P}/char16-text.patch
    CONFIGURE_COMMAND ${CMAKE_COMMAND} -E env ${_env} <SOURCE_DIR>/configure ${_host} --with-gtk=3 ${_common}
      --with-expat=sys --without-libnotify --without-gtkprint --without-libmspack --without-sdl --without-gnomevfs
      --without-libxpm
    BUILD_COMMAND ${WX_MAKE} -j${WX_JOBS}
    INSTALL_COMMAND ${WX_MAKE} install
    USES_TERMINAL_CONFIGURE TRUE USES_TERMINAL_BUILD TRUE)
elseif(WX_PORT STREQUAL "wasm")
  set(_E ${WX_EMSCRIPTEN_ROOT})
  # (the bundled C libraries are older than what Clang now refuses outright; WebAssembly exceptions as the engine has
  # them, which also make libpng's setjmp and longjmp WebAssembly's)
  set(_env "CFLAGS=-O2 -pthread -fwasm-exceptions -w -Wno-error=implicit-function-declaration -Wno-error=int-conversion -Wno-error=incompatible-pointer-types"
    "CXXFLAGS=-O2 -pthread -fwasm-exceptions -w" "LDFLAGS=-pthread -fwasm-exceptions")
  ExternalProject_Add(wx
    ${_fetch}
    PREFIX ${CMAKE_BINARY_DIR}/wx
    PATCH_COMMAND ${WX_PATCH} -p1 -N -i ${_P}/char16-text.patch
      COMMAND ${WX_PATCH} -p1 -N -i ${_P}/wasm-port.patch
      COMMAND ${WX_PATCH} -p1 -N -i ${_P}/wasm-async-drawing.patch
      COMMAND ${WX_PATCH} -p1 -N -i ${_P}/wasm-title-bars.patch
      COMMAND ${WX_PATCH} -p1 -N -i ${_P}/wasm-windows.patch
      # (the bundled expat's configure does not know Emscripten's host name; the port's own config.sub does)
      COMMAND ${CMAKE_COMMAND} -E copy <SOURCE_DIR>/config.sub <SOURCE_DIR>/config.guess <SOURCE_DIR>/src/expat/expat/conftools/
    # (the port is chosen by the host: the fork's configure refuses its own --with-wasm; wxUniversal draws the
    # controls; the rich text library does not compile for this port and UnrealEd does not use it)
    CONFIGURE_COMMAND ${CMAKE_COMMAND} -E env ${_env} ${_E}/emconfigure <SOURCE_DIR>/configure
      --host=wasm32-unknown-emscripten --enable-universal ${_common} --enable-no_exceptions --with-expat=builtin
      --disable-richtext
    # The libraries build; wxrc, a command-line helper nothing here uses, does not link for this port (its base
    # library names a class of the GUI library): the build goes on past it (make -k), and the install leaves it out.
    BUILD_COMMAND ${CMAKE_COMMAND} -DMAKE=${WX_MAKE} -DEMMAKE=${_E}/emmake -DJOBS=${WX_JOBS}
      -P ${UT3_SOURCE}/cmake/deps/wx/wasm-make.cmake
    INSTALL_COMMAND ${_E}/emmake ${WX_MAKE} install __install_wxrc___depname=
      COMMAND ${CMAKE_COMMAND} -DSOURCE=<SOURCE_DIR> -DPREFIX=${WX_PREFIX} -P ${UT3_SOURCE}/cmake/deps/wx/wasm-finish.cmake
    USES_TERMINAL_CONFIGURE TRUE USES_TERMINAL_BUILD TRUE)
else()
  message(FATAL_ERROR "WX_PORT: gtk3-i386, gtk3 or wasm")
endif()
