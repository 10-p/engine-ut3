# The editor's toolkit off Windows, wxWidgets 3.1.5: the build tree's own, built by cmake/deps/wx at the first
# configure of a tree with UnrealEd (about ten minutes; its log is deps/wx-build.log) and again at a configure after
# what it is built from changed (Thirdparty/wxWidgets3's patches, cmake/deps/wx), unless UT3_WX_CONFIG names one built
# elsewhere. Sets UT3_WX_CONFIG to its wx-config.
set(UT3_WX_CONFIG "" CACHE FILEPATH "wx-config of a wxWidgets 3.1.5 built elsewhere; empty: the build tree builds its own")
set(UT3_WX_SOURCE_DIR "" CACHE PATH "a wxWidgets source tree to build from instead of fetching one (cmake/deps/wx)")
set(UT3_GTK3_SYSROOT "" CACHE PATH "32-bit Linux: GTK 3's development files unpacked before; empty: the build tree unpacks its own")
if(EMSCRIPTEN)
  set(_port wasm)
elseif(CMAKE_SIZEOF_VOID_P EQUAL 4)
  set(_port gtk3-i386)
else()
  set(_port gtk3)
endif()
set(_prefix ${CMAKE_BINARY_DIR}/deps/wx-${_port})
if(NOT UT3_WX_CONFIG OR UT3_WX_CONFIG STREQUAL "${_prefix}/bin/wx-config")
  # (what the toolkit is built from, by content: a change to it reconfigures the tree, which builds the toolkit again)
  file(GLOB _inputs ${CMAKE_SOURCE_DIR}/Thirdparty/wxWidgets3/*.patch ${CMAKE_SOURCE_DIR}/cmake/deps/wx/*)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_inputs})
  set(_sums ${_port})
  foreach(_input IN LISTS _inputs)
    file(SHA256 ${_input} _sum)
    string(APPEND _sums " ${_sum}")
  endforeach()
  set(_built "")
  if(EXISTS ${_prefix}/ut3-inputs.txt)
    file(READ ${_prefix}/ut3-inputs.txt _built)
  endif()
  if(NOT EXISTS ${_prefix}/bin/wx-config OR NOT _built STREQUAL _sums)
    message(STATUS "Building wxWidgets 3.1.5 (${_port}) for the editor into ${_prefix}: at the tree's first configure "
      "and when its patches change, about ten minutes (log: ${CMAKE_BINARY_DIR}/deps/wx-build.log)")
    file(REMOVE_RECURSE ${_prefix} ${CMAKE_BINARY_DIR}/deps/wx-build)
    get_filename_component(_em "${CMAKE_C_COMPILER}" DIRECTORY)
    set(_c ${CMAKE_C_COMPILER})
    set(_cxx ${CMAKE_CXX_COMPILER})
    execute_process(
      COMMAND ${CMAKE_COMMAND} -S ${CMAKE_SOURCE_DIR}/cmake/deps/wx -B ${CMAKE_BINARY_DIR}/deps/wx-build
        -G ${CMAKE_GENERATOR} -DWX_PORT=${_port} -DWX_PREFIX=${_prefix} -DUT3_SOURCE=${CMAKE_SOURCE_DIR}
        -DWX_SOURCE_DIR=${UT3_WX_SOURCE_DIR} -DWX_C_COMPILER=${_c} -DWX_CXX_COMPILER=${_cxx}
        -DWX_EMSCRIPTEN_ROOT=${_em} -DWX_GTK3_SYSROOT=${UT3_GTK3_SYSROOT} -DWX_JOBS=${UT3_DEPS_JOBS}
      COMMAND_ERROR_IS_FATAL ANY
      OUTPUT_FILE ${CMAKE_BINARY_DIR}/deps/wx-configure.log ERROR_FILE ${CMAKE_BINARY_DIR}/deps/wx-configure.log)
    execute_process(COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR}/deps/wx-build
      RESULT_VARIABLE _r OUTPUT_FILE ${CMAKE_BINARY_DIR}/deps/wx-build.log ERROR_FILE ${CMAKE_BINARY_DIR}/deps/wx-build.log)
    if(NOT _r EQUAL 0 OR NOT EXISTS ${_prefix}/bin/wx-config)
      message(FATAL_ERROR "wxWidgets for the editor did not build: ${CMAKE_BINARY_DIR}/deps/wx-build.log")
    endif()
    file(WRITE ${_prefix}/ut3-inputs.txt "${_sums}")
  endif()
  # (into the cache: the launcher's folder reads it too, for the web port's page script)
  set(UT3_WX_CONFIG ${_prefix}/bin/wx-config CACHE FILEPATH "wx-config of the wxWidgets the editor is built on" FORCE)
endif()
