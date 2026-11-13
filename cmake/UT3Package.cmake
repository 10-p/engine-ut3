# ut3_package(<Name> [PCH <header>] SOURCES <files...> [INCLUDES <dirs...>] [DEPENDS <packages...>])
#
# One static library per engine package, as Epic's projects build them. A package's Inc/ is public; its Src/ and
# the extra INCLUDES are private. DEPENDS are other packages whose Inc/ this one includes.
function(ut3_package NAME)
  cmake_parse_arguments(P "" "PCH" "SOURCES;INCLUDES;DEPENDS" ${ARGN})
  add_library(${NAME} STATIC ${P_SOURCES})
  target_include_directories(${NAME} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/Inc
                                     PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Src ${P_INCLUDES})
  target_link_libraries(${NAME} PUBLIC ut3_settings ${P_DEPENDS})
  if(P_PCH AND UT3_USE_PCH)
    target_precompile_headers(${NAME} PRIVATE ${P_PCH})
  endif()
  set_property(GLOBAL APPEND PROPERTY UT3_BUILT_PACKAGES ${NAME})
endfunction()
