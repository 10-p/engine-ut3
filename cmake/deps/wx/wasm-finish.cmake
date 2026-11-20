# After the WebAssembly port of wxWidgets is installed (cmake/deps/wx): the headers its install leaves out, the port's
# page script for the editor's page, and its libraries under the names wx-config gives.
#   cmake -DSOURCE=<source> -DPREFIX=<prefix> -P wasm-finish.cmake
# (the install's header list for this port leaves out generic headers its library is built with: the colour dialog's)
file(GLOB_RECURSE _headers RELATIVE ${SOURCE}/include/wx ${SOURCE}/include/wx/*)
foreach(_h ${_headers})
  if(NOT EXISTS ${PREFIX}/include/wx-3.1/wx/${_h})
    get_filename_component(_d ${PREFIX}/include/wx-3.1/wx/${_h} DIRECTORY)
    file(COPY ${SOURCE}/include/wx/${_h} DESTINATION ${_d})
  endif()
endforeach()
# The port's page script with the editor page's element names (a --pre-js of the editor's page build:
# tools/web/editor-shell.js makes the elements). A blit read its source in the canvas's own pixels, not the source
# window's: a window scrolled by copying its pixels (wxUniversal's ScrollWindow) copied its top-level window's corner.
file(READ ${SOURCE}/build/wasm/wx.js _js)
string(REPLACE "window = document.getElementById('main-window');"
  "window = document.getElementById('wx-main-window'); window.style.display = 'block';" _js "${_js}")
string(REGEX REPLACE "getElementById\\('canvas'\\)" "getElementById('wx-canvas')" _js "${_js}")
string(REPLACE "getElementById('window-container')" "getElementById('wx-window-container')" _js "${_js}")
string(REPLACE "Module.canvas.style.cursor" "document.getElementById('wx-canvas').style.cursor" _js "${_js}")
string(REPLACE "dstCtx.drawImage(srcCtx.canvas, sx * sf, sy * sf,"
  "dstCtx.drawImage(srcCtx.canvas, (sx + srcCtx.x) * sf, (sy + srcCtx.y) * sf," _js "${_js}")
file(WRITE ${PREFIX}/share/wx-wasm/wx.js "${_js}")
# (wx-config names the libraries without the host in their names, as installed)
file(GLOB _libs ${PREFIX}/lib/lib*-3.1-wasm32-unknown-emscripten.a)
foreach(_l ${_libs})
  string(REPLACE "-wasm32-unknown-emscripten.a" ".a" _short ${_l})
  get_filename_component(_name ${_l} NAME)
  file(CREATE_LINK ${_name} ${_short} SYMBOLIC)
endforeach()
