#!/bin/bash
# Build wxWidgets 3.1.5 for the Linux editor (preset native-ed): the GTK 3 port, 32-bit, static, without RTTI as
# the engine is compiled, with Thirdparty/wxWidgets3's patch that lets wxString take and give 16-bit text, and with
# its own copies of libpng and zlib (their names prefixed: the engine has its own libpng 1.2 and zlib).
#
#   tools/dev/build-wx3.sh            configure (once), build, install into <work>/toolchains/wx315-gtk3-i386
#
# Needs, in the work folder: the release's source in external/wxwidgets-3.1.5/wxWidgets-3.1.5
# (wxWidgets-3.1.5.tar.bz2 of the project's GitHub release v3.1.5) and GTK 3's 32-bit development files in
# toolchains/gtk3-i386/sysroot (BUILD.md, "The editor on Linux").
set -eu
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
SRC=${UT3_WX3_SOURCE:-$W/external/wxwidgets-3.1.5/wxWidgets-3.1.5}
SYSROOT=${UT3_GTK3_SYSROOT:-$W/toolchains/gtk3-i386/sysroot}
OUT=$W/toolchains/wx315-gtk3-i386; BUILD=$W/.cache/wx/gtk3-i386
grep -q AsChar16 "$SRC/include/wx/string.h" || patch -d "$SRC" -p1 < "$REPO/Thirdparty/wxWidgets3/char16-text.patch"
mkdir -p "$BUILD"; cd "$BUILD"
export CC="clang -m32" CXX="clang++ -m32" CFLAGS="-O1 -w" CXXFLAGS="-O1 -w"
export PKG_CONFIG=i686-linux-gnu-pkg-config
export PKG_CONFIG_PATH=$SYSROOT/usr/lib/i386-linux-gnu/pkgconfig:$SYSROOT/usr/share/pkgconfig
# (configure empties the library folder list of a cross build)
export PKG_CONFIG_LIBDIR=/usr/lib/i386-linux-gnu/pkgconfig:/usr/share/pkgconfig:/usr/lib/pkgconfig
if [ ! -e Makefile ] || ! grep -q -- "--enable-no_rtti.*--with-libpng=builtin" config.log; then
  # (objects of another configuration must not stay)
  [ -e Makefile ] && make clean > /dev/null 2>&1
  "$SRC/configure" --host=i686-linux-gnu --build=x86_64-linux-gnu --prefix="$OUT" --with-gtk=3 \
    --disable-shared --enable-unicode --disable-debug --enable-compat28 --enable-no_rtti \
    --without-opengl --without-libtiff --with-libjpeg=builtin --with-libpng=builtin --with-zlib=builtin --with-expat=sys \
    --with-regex=builtin --disable-webview --disable-mediactrl --without-libnotify --without-gtkprint \
    --without-libmspack --without-sdl --disable-stc --disable-ribbon --disable-propgrid --disable-xlocale \
    --without-gnomevfs --without-libxpm --disable-precomp-headers --disable-tests
fi
make -j"${UT3_JOBS:-7}"
make install
