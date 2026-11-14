#!/bin/bash
# GTK 3's 32-bit development files for the Linux editor's toolkit (tools/dev/build-wx3.sh), without installing
# anything: the distribution's -dev packages are downloaded and unpacked into
# <work>/toolchains/gtk3-i386/sysroot. Headers and pkg-config files come from there; the libraries themselves are
# the system's 32-bit ones (libgtk-3-0:i386 and what it needs must be installed), which the unpacked ".so" names
# are pointed at.
#
#   tools/dev/mk-gtk3-sysroot.sh
#
# Needs apt (a Debian or Ubuntu with the i386 architecture enabled) and dpkg-deb. What the packages ask for beyond
# themselves (glib, pango, cairo, X11 development files for i386) is taken from the system: a machine that builds
# the 32-bit game already has most of it.
set -eu
REPO=$(cd "$(dirname "$0")/../.." && pwd); W=$(dirname "$REPO")
OUT=${UT3_GTK3_OUT:-$W/toolchains/gtk3-i386}; ROOT=$OUT/sysroot
mkdir -p "$OUT/debs" "$ROOT"
cd "$OUT/debs"
apt-get download libgtk-3-dev:i386 libgdk-pixbuf-2.0-dev:i386 libatk1.0-dev:i386 libatk-bridge2.0-dev:i386 \
  libatspi2.0-dev:i386 libdbus-1-dev:i386 libepoxy-dev:i386 libxcomposite-dev:i386 libxdamage-dev:i386 libxtst-dev:i386
for deb in *.deb; do dpkg-deb -x "$deb" "$ROOT"; done
LIB=$ROOT/usr/lib/i386-linux-gnu
# The ".so" of a -dev package is a link to the library beside it, which is not in the package: to the system's.
for so in "$LIB"/*.so; do
  [ -L "$so" ] || continue
  target=$(basename "$(readlink "$so")")
  # (a link names the full version; the system has the same library under its soname)
  real=$(ls /usr/lib/i386-linux-gnu/"${target%.so.*}".so.[0-9]* 2>/dev/null | sort | head -1)
  [ -n "$real" ] && ln -sf "$real" "$so"
done
# pkg-config files: the prefix is the sysroot's, and modules this build does not use and the system has no
# 32-bit development files for are not asked for.
for pc in "$LIB"/pkgconfig/*.pc; do
  sed -i -e "s|^prefix=.*|prefix=$ROOT/usr|" -e '/^Requires/s/ glycin-2[^,]*, */ /' -e '/^Requires/s/,\? *glycin-2[^,]*//' -e '/^Requires/s/,\? *xres\b//' "$pc"
done
echo "$ROOT"
