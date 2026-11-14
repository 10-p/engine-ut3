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
# (the bundled expat's configure does not know Emscripten's host name; the fork's own config.sub does)
cp "$SRC/config.sub" "$SRC/config.guess" "$SRC/src/expat/expat/conftools/"
mkdir -p "$BUILD"; cd "$BUILD"
# (the bundled C libraries are older than what Clang now refuses outright)
export CFLAGS="-O2 -pthread -w -Wno-error=implicit-function-declaration -Wno-error=int-conversion -Wno-error=incompatible-pointer-types" CXXFLAGS="-O2 -pthread -fwasm-exceptions -w" LDFLAGS="-pthread -fwasm-exceptions"
# (the port is chosen by the host: the fork's configure refuses its own --with-wasm. wxUniversal draws the
# controls. The rich text library does not compile for this port and UnrealEd does not use it.)
OPTIONS="--host=wasm32-unknown-emscripten --prefix=$OUT --enable-universal --disable-shared --enable-unicode
  --disable-debug --enable-compat28 --enable-no_rtti --enable-no_exceptions --without-opengl --without-libtiff
  --with-libjpeg=builtin --with-libpng=builtin --with-zlib=builtin --with-expat=builtin --with-regex=builtin
  --disable-webview --disable-mediactrl --disable-stc --disable-ribbon --disable-propgrid --disable-richtext
  --disable-xlocale --disable-precomp-headers --disable-tests"
if [ ! -e Makefile ] || [ "$(cat configured-with.txt 2>/dev/null)" != "$OPTIONS" ]; then
  # (objects of another configuration must not stay)
  [ -e Makefile ] && "$EMSCRIPTEN/emmake" make clean > /dev/null 2>&1
  "$EMSCRIPTEN/emconfigure" "$SRC/configure" $OPTIONS
  echo "$OPTIONS" > configured-with.txt
fi
# The libraries build; wxrc, a command-line helper nothing here uses, does not link for this port (its base
# library names a class of the GUI library). The build goes on past it, and the libraries are what is checked.
"$EMSCRIPTEN/emmake" make -k -j"${UT3_JOBS:-7}" || true
"$EMSCRIPTEN/emmake" make -k install || true
ls "$OUT"/lib/libwx_wasmunivu_core-3.1-*.a "$OUT"/lib/libwx_wasmunivu_aui-3.1-*.a "$OUT"/lib/libwx_wasmunivu_xrc-3.1-*.a "$OUT/bin/wx-config" > /dev/null
echo "wxWidgets for wasm32 is in $OUT"
