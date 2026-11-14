# wxWidgets 2.8.9 with Epic's changes (marked @UE3 in its headers), as the 2011 drop of the engine has it: the
# editor's window toolkit. A static library, as Epic's 2008 projects linked it (lib\mswu): the engine replaces
# operator new, so the toolkit and the editor must share one allocator. zlib and libpng are the engine's.
include(${CMAKE_CURRENT_SOURCE_DIR}/sources-msw.cmake)
add_library(wxwidgets STATIC ${WX_MSW_SOURCES} ${WX_3RD_SOURCES})
target_include_directories(wxwidgets PUBLIC include PRIVATE src/regex src/expat/lib src/jpeg)
target_compile_definitions(wxwidgets PUBLIC __WXMSW__ _UNICODE UNICODE WIN32 wxNO_EXCEPTIONS UT3_WX_STATIC=1
  PRIVATE WXBUILDING wxUSE_BASE=1 COMPILED_FROM_DSP _CRT_SECURE_NO_DEPRECATE _CRT_NONSTDC_NO_DEPRECATE
          wxUSE_ZLIB_H_IN_PATH NEED_PBT_H)
target_link_libraries(wxwidgets PUBLIC zlib png PRIVATE ut3_thirdparty_settings)
