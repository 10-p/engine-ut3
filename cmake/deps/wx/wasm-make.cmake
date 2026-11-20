# make -k for the WebAssembly port of wxWidgets (cmake/deps/wx): the libraries build, wxrc does not link for this port
# and is not used. Fails only when a library the editor links is missing afterwards.
#   cmake -DMAKE=<make> -DEMMAKE=<emmake> -DJOBS=<n> -P wasm-make.cmake      (in the build folder)
execute_process(COMMAND ${EMMAKE} ${MAKE} -k -j${JOBS})
foreach(_lib core aui xrc)
  file(GLOB _found lib/libwx_wasmunivu_${_lib}-3.1*.a)
  if(NOT _found)
    message(FATAL_ERROR "wxWidgets for WebAssembly: lib/libwx_wasmunivu_${_lib}-3.1*.a was not built")
  endif()
endforeach()
