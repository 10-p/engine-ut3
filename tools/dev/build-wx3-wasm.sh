#!/bin/bash
# Build the WebAssembly port of wxWidgets 3.1.5 (ahilss/wxWidgets-wasm: wxUniversal drawn on a canvas) for the
# web editor preset, into <work>/toolchains/wx315-wasm32. It is a toolkit of its own beside the Linux editor's
# (tools/dev/build-wx3.sh) and Windows' (Thirdparty/wxWidgets): nothing here touches either.
#
#   tools/dev/build-wx3-wasm.sh
#
# Needs, in the work folder: a clone of the fork in external/wxwidgets-wasm, and the upstream release's source
# (external/wxwidgets-3.1.5/wxWidgets-3.1.5) for the bundled libraries the clone has as empty submodules. Built
# as the engine's web build is: threads, WebAssembly exceptions, no RTTI; with the same text patch as the Linux
# toolkit and its own prefixed libpng and zlib.
set -eu
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
SRC=${UT3_WX3_WASM_SOURCE:-$W/external/wxwidgets-wasm}
UPSTREAM=${UT3_WX3_SOURCE:-$W/external/wxwidgets-3.1.5/wxWidgets-3.1.5}
OUT=$W/toolchains/wx315-wasm32; BUILD=$W/.cache/wx/wasm32
EMSCRIPTEN=$EMSDK/upstream/emscripten
for lib in png zlib expat jpeg; do
  [ -n "$(ls -A "$SRC/src/$lib" 2>/dev/null)" ] || cp -r "$UPSTREAM/src/$lib/." "$SRC/src/$lib/"
done
grep -q AsChar16 "$SRC/include/wx/string.h" || patch -d "$SRC" -p1 < "$REPO/Thirdparty/wxWidgets3/char16-text.patch"
# (a line of the fork's defs.h lacks its continuation)
sed -i 's/^\(         !defined(__WXWASM__)\)$/\1  \&\& \\/' "$SRC/include/wx/defs.h"
# (the fork's configure links the system's libpng and zlib, which its author's Emscripten had; this build uses
# the bundled, prefixed ones)
sed -i -e 's/^        GUI_TK_LIBRARY="-lpng"$/        GUI_TK_LIBRARY=""/' -e 's/^        LIBS="\$LIBS -lz"$/        :/' "$SRC/configure"
# (the port's wxFont declares SetWeight again, which hides the base class's overloads for the 2.8 constants: wxBOLD)
grep -q 'using wxFontBase::SetWeight' "$SRC/include/wx/wasm/font.h" || \
  sed -i 's/^\(    virtual void SetWeight(wxFontWeight weight);\)$/\1\n    using wxFontBase::SetWeight;/' "$SRC/include/wx/wasm/font.h"
# (the port declares the 2.8 brush and pen constructors with an int style but does not define them)
grep -q 'wxBrush::wxBrush(const wxColour& col, int style)' "$SRC/src/wasm/brush.cpp" || \
  printf '\nwxBrush::wxBrush(const wxColour& col, int style)\n{\n    m_refData = new wxBrushRefData(col, (wxBrushStyle)style);\n}\n' >> "$SRC/src/wasm/brush.cpp"
grep -q 'wxPen::wxPen(const wxColour& col, int width, int style)' "$SRC/src/wasm/pen.cpp" || \
  printf '\nwxPen::wxPen(const wxColour& col, int width, int style)\n{\n    m_refData = new wxPenRefData();\n    SetColour(col);\n    SetWidth(width);\n    SetStyle((wxPenStyle)style);\n}\n' >> "$SRC/src/wasm/pen.cpp"
# (the port has no wxFindWindowAtPointer, which the context help of the core library calls: GTK's, as it is)
grep -q 'wxFindWindowAtPointer' "$SRC/src/wasm/window.cpp" || \
  printf '\nwxWindow* wxFindWindowAtPointer(wxPoint& pt)\n{\n    pt = wxGetMousePosition();\n    return wxFindWindowAtPoint(pt);\n}\n' >> "$SRC/src/wasm/window.cpp"
# The page runs the program on a worker, the engine's thread: what the port asks of the page (its EM_ASM calls)
# runs on the page's main thread, where the document is. Its page elements have names of their own beside the
# engine's canvas (#canvas is the engine's there): #wx-canvas, #wx-main-window, #wx-window-container.
for f in "$SRC"/src/wasm/*.cpp "$SRC/src/common/intl.cpp" "$SRC/src/univ/dialog.cpp"; do
  sed -i -E 's/(^|[^_A-Za-z])EM_ASM(_INT|_DOUBLE|_PTR)?\(/\1MAIN_THREAD_EM_ASM\2(/g' "$f"
done
sed -i 's/"#canvas"/"#wx-canvas"/g' "$SRC/src/wasm/app.cpp"
sed -i "s/\bmainWindow\./document.getElementById('wx-main-window')./g" "$SRC/src/wasm/app.cpp" "$SRC/src/wasm/evtloop.cpp" "$SRC/src/wasm/display.cpp"
# (the port leaves wxBitmap::LoadFile unimplemented: it is GTK's, through wxImage, which reads the formats)
perl -0pi -e 's/bool wxBitmap::LoadFile\(const wxString &WXUNUSED\(filename\), wxBitmapType WXUNUSED\(type\)\)\n\{\n    \/\/ TODO: implement\n    wxFAIL_MSG\(wxT\("LoadFile is not implemented"\)\);\n    return false;\n\}/bool wxBitmap::LoadFile(const wxString &filename, wxBitmapType type)\n{\n    wxImage image;\n    if ( !image.LoadFile(filename, type) || !image.IsOk() )\n        return false;\n    *this = wxBitmap(image);\n    return IsOk();\n}/' "$SRC/src/wasm/bitmap.cpp"
# (the page's input reaches the program as calls queued to its thread, and a call that ran a modal loop held up the
# rest: a thread does not take its queued calls inside one of them, and the dialog never had its input. Each input
# callback hands its event to the application's pending events instead, which the main loop and a modal loop both run)
grep -q 'ut3 deferred input' "$SRC/src/wasm/app.cpp" || {
  perl -0pi -e 's/EM_BOOL (Key|Mouse|Touch|Wheel)Callback\(/EM_BOOL $1CallbackNow(/g' "$SRC/src/wasm/app.cpp"
  perl -0pi -e 's/(\nconst char \*UnloadCallback\()/\n\/\/ ut3 deferred input: the event, copied, is handled from the pending events\n#define UT3_DEFERRED_CALLBACK(Name, EventType) \\\nEM_BOOL Name##Callback(int eventType, const EventType* emscriptenEvent, void* userData) \\\n{ \\\n    const EventType copy = *emscriptenEvent; \\\n    static_cast<wxApp*>(userData)->CallAfter([=]() { Name##CallbackNow(eventType, &copy, userData); }); \\\n    return true; \\\n}\nUT3_DEFERRED_CALLBACK(Key, EmscriptenKeyboardEvent)\nUT3_DEFERRED_CALLBACK(Mouse, EmscriptenMouseEvent)\nUT3_DEFERRED_CALLBACK(Touch, EmscriptenTouchEvent)\nUT3_DEFERRED_CALLBACK(Wheel, EmscriptenWheelEvent)\n$1/' "$SRC/src/wasm/app.cpp"
}
# (wxUniversal sent a menu item's command and closed the menu after it, so a dialog the command opened ran its loop
# under the open menu; native menus close first, and so do these now)
grep -q 'ut3 menu closes first' "$SRC/src/univ/menu.cpp" || perl -0pi -e 's|    m_menu->ClickItem\(item\);\n\n    // close all menus\n    DismissAndNotify\(\);|    // ut3 menu closes first: a command may open a dialog\n    wxMenu *menu = m_menu;\n    DismissAndNotify();\n    menu->ClickItem(item);|' "$SRC/src/univ/menu.cpp"
# (the port's PopupMenu returned at once; UnrealEd's context menus are its callers' locals, gone when it returns. On
# the worker it waits for the menu to close, as other ports' PopupMenu does)
grep -q 'ut3 popup loop' "$SRC/src/univ/menu.cpp" || perl -0pi -e 's|#endif // __WXWASM__\n\n    return true;\n\}\n\nvoid wxWindow::DoPopupMenu\(wxMenu \*menu, int x, int y, std::function|#endif // __WXWASM__\n\n#ifdef __WXWASM__\n    // ut3 popup loop: the menu takes the page\x27s input until it closes\n    while ( menu->IsShown() )\n    {\n        emscripten_current_thread_process_queued_calls();\n        wxTheApp->ProcessPendingEvents();\n        static_cast<wxApp*>(wxTheApp)->Paint();\n        wxTheApp->ProcessIdle();\n        if ( menu->IsShown() )\n            emscripten_thread_sleep(10);\n    }\n#endif\n    return true;\n}\n\nvoid wxWindow::DoPopupMenu(wxMenu *menu, int x, int y, std::function|' "$SRC/src/univ/menu.cpp"
grep -q 'ut3 popup loop' "$SRC/include/wx/univ/menu.h" || perl -0pi -e 's|    // return true if the menu is currently shown on screen\n    bool IsShown\(\) const;\n|public:\n    // return true if the menu is currently shown on screen (ut3 popup loop: the window waits on it)\n    bool IsShown() const;\nprotected:\n|' "$SRC/include/wx/univ/menu.h"
grep -q 'emscripten/threading.h' "$SRC/src/univ/menu.cpp" || sed -i '0,/^#include "wx\/menu.h"$/s//#include "wx\/menu.h"\n#ifdef __WXWASM__\n#include "wx\/app.h"\n#include <emscripten\/threading.h>\n#endif/' "$SRC/src/univ/menu.cpp"
# (wxUniversal scrolls a window by copying its pixels and drawing the uncovered part; in a page that left copies
# where they did not belong. The scrolled window is drawn again instead)
grep -q 'ut3 scroll redraws' "$SRC/src/univ/winuniv.cpp" || perl -0pi -e 's!    if \( size.x <= 0 \|\| size.y <= 0 \)\n    \{\n        // just redraw everything as nothing of the displayed image will stay!#ifdef __WXWASM__\n    // ut3 scroll redraws: the whole window, with no pixels copied\n    size.x = 0;\n#endif\n    if ( size.x <= 0 || size.y <= 0 )\n    {\n        // just redraw everything as nothing of the displayed image will stay!' "$SRC/src/univ/winuniv.cpp"
# (the port's windows have no native window and their handle was NULL: a window's handle is the window, which is
# what UnrealEd gives the engine as a viewport's parent)
sed -i 's/    virtual WXWidget GetHandle() const wxOVERRIDE { return NULL; }/    virtual WXWidget GetHandle() const wxOVERRIDE { return (WXWidget)const_cast<wxWindowWasm*>(this); }/' "$SRC/include/wx/wasm/window.h"
# (the port's ShowModal showed the dialog and returned Cancel at once: a browser's main thread cannot wait. The
# program runs on a worker here, which can: the dialog's loop takes the page's input, paints and idles until
# EndModal)
grep -q 'ut3 modal loop' "$SRC/src/univ/dialog.cpp" || perl -0pi -e 's|    m_isShowingModal = true;\n\n    //int result = startModal\(\);\n\n    return wxID_CANCEL;|    m_isShowingModal = true;\n\n    // ut3 modal loop: on a worker the program can wait for EndModal\n    {\n        wxWindowDisabler disabler(this);\n        while ( m_isShowingModal )\n        {\n            emscripten_current_thread_process_queued_calls();\n            wxTheApp->ProcessPendingEvents();\n            static_cast<wxApp*>(wxTheApp)->Paint();\n            wxTheApp->ProcessIdle();\n            if ( m_isShowingModal )\n                emscripten_thread_sleep(10);\n        }\n    }\n    return GetReturnCode();|' "$SRC/src/univ/dialog.cpp"
grep -q 'emscripten/threading.h' "$SRC/src/univ/dialog.cpp" || sed -i '0,/^int wxDialog::ShowModal()$/s//#include <emscripten\/threading.h>\n\nint wxDialog::ShowModal()/' "$SRC/src/univ/dialog.cpp"
# (the port asks the page's main thread for every drawing call: those that return nothing are queued without waiting,
# a top-level window that only moves keeps its pixels and leaves its owner alone, a text's width is measured once)
grep -q 'ut3 async drawing' "$SRC/src/wasm/dc.cpp" || patch -d "$SRC" -p1 < "$REPO/Thirdparty/wxWidgets3/wasm-async-drawing.patch"
# (a window with a caption has the port's title bar, to be moved and closed by, also one kept off the task bar, as the
# editor's floating frames are; a new title is drawn in it)
grep -q 'ut3 title bars' "$SRC/src/wasm/toplevel.cpp" || patch -d "$SRC" -p1 < "$REPO/Thirdparty/wxWidgets3/wasm-title-bars.patch"
# (the bundled expat's configure does not know Emscripten's host name; the fork's own config.sub does)
cp "$SRC/config.sub" "$SRC/config.guess" "$SRC/src/expat/expat/conftools/"
mkdir -p "$BUILD"; cd "$BUILD"
# (the bundled C libraries are older than what Clang now refuses outright; WebAssembly exceptions as the engine has
# them, which also make libpng's setjmp and longjmp WebAssembly's)
export CFLAGS="-O2 -pthread -fwasm-exceptions -w -Wno-error=implicit-function-declaration -Wno-error=int-conversion -Wno-error=incompatible-pointer-types" CXXFLAGS="-O2 -pthread -fwasm-exceptions -w" LDFLAGS="-pthread -fwasm-exceptions"
# (the port is chosen by the host: the fork's configure refuses its own --with-wasm. wxUniversal draws the
# controls. The rich text library does not compile for this port and UnrealEd does not use it.)
OPTIONS="--host=wasm32-unknown-emscripten --prefix=$OUT --enable-universal --disable-shared --enable-unicode
  --disable-debug --enable-compat28 --enable-no_rtti --enable-no_exceptions --without-opengl --without-libtiff
  --with-libjpeg=builtin --with-libpng=builtin --with-zlib=builtin --with-expat=builtin --with-regex=builtin
  --disable-webview --disable-mediactrl --disable-stc --disable-ribbon --disable-propgrid --disable-richtext
  --disable-xlocale --disable-precomp-headers --disable-tests"
if [ ! -e Makefile ] || [ "$(cat configured-with.txt 2>/dev/null)" != "$OPTIONS $CFLAGS $CXXFLAGS" ]; then
  # (objects of another configuration must not stay)
  [ -e Makefile ] && "$EMSCRIPTEN/emmake" make clean > /dev/null 2>&1
  "$EMSCRIPTEN/emconfigure" "$SRC/configure" $OPTIONS
  echo "$OPTIONS $CFLAGS $CXXFLAGS" > configured-with.txt
fi
# The libraries build; wxrc, a command-line helper nothing here uses, does not link for this port (its base
# library names a class of the GUI library). The build goes on past it, and the install leaves it out (the headers
# are installed by the install rule itself, which waits for every prerequisite).
"$EMSCRIPTEN/emmake" make -k -j"${UT3_JOBS:-7}" || true
"$EMSCRIPTEN/emmake" make install __install_wxrc___depname=
# (the install's header list for this port leaves out generic headers its library is built with: the colour dialog's)
cp -r --update=none "$SRC/include/wx/." "$OUT/include/wx-3.1/wx/"
# The port's page script, with the same names (a --pre-js of the editor's page build: tools/web/editor-shell.js
# makes the elements). A blit read its source in the canvas's own pixels, not the source window's: a window scrolled
# by copying its pixels (wxUniversal's ScrollWindow) copied its top-level window's corner instead.
mkdir -p "$OUT/share/wx-wasm"
sed -e "s/window = document.getElementById('main-window');/window = document.getElementById('wx-main-window'); window.style.display = 'block';/" -e "s/getElementById('canvas')/getElementById('wx-canvas')/" \
  -e "s/getElementById('window-container')/getElementById('wx-window-container')/g" \
  -e "s/Module\.canvas\.style\.cursor/document.getElementById('wx-canvas').style.cursor/g" \
  -e "s/dstCtx.drawImage(srcCtx.canvas, sx \* sf, sy \* sf,/dstCtx.drawImage(srcCtx.canvas, (sx + srcCtx.x) * sf, (sy + srcCtx.y) * sf,/" \
  "$SRC/build/wasm/wx.js" > "$OUT/share/wx-wasm/wx.js"
# (wx-config names the libraries without the host in their names, as installed)
for f in "$OUT"/lib/lib*-3.1-wasm32-unknown-emscripten.a; do ln -sf "$(basename "$f")" "${f%-wasm32-unknown-emscripten.a}.a"; done
ls "$OUT"/lib/libwx_wasmunivu_core-3.1-*.a "$OUT"/lib/libwx_wasmunivu_aui-3.1-*.a "$OUT"/lib/libwx_wasmunivu_xrc-3.1-*.a "$OUT/bin/wx-config" \
  "$OUT/include/wx-3.1/wx/wxprec.h" > /dev/null
echo "wxWidgets for wasm32 is in $OUT"
