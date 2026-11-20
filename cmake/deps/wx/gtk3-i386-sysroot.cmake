# GTK 3's 32-bit development files for the Linux editor's toolkit (cmake/deps/wx, port gtk3-i386), without installing
# anything: the distribution's -dev packages are downloaded with apt and unpacked into ROOT. Headers and pkg-config
# files come from there; the libraries themselves are the system's 32-bit ones (libgtk-3-0:i386 and what it needs must
# be installed), which the unpacked ".so" names are pointed at. Needs a Debian or Ubuntu with the i386 architecture
# enabled (packages already in WORK are used as they are); what the packages ask for beyond themselves (glib, pango, cairo, X11 development files for i386) is the
# system's: a machine that builds the 32-bit game already has most of it.
#   cmake -DROOT=<sysroot> -DWORK=<folder for the packages> -P gtk3-i386-sysroot.cmake
if(EXISTS ${ROOT}/usr/lib/i386-linux-gnu/pkgconfig/gtk+-3.0.pc)
  return()
endif()
find_program(APT_GET apt-get REQUIRED)
find_program(DPKG_DEB dpkg-deb REQUIRED)
file(MAKE_DIRECTORY ${WORK} ${ROOT})
file(GLOB _debs ${WORK}/*.deb)
if(NOT _debs)
execute_process(COMMAND ${APT_GET} download libgtk-3-dev:i386 libgdk-pixbuf-2.0-dev:i386 libatk1.0-dev:i386
    libatk-bridge2.0-dev:i386 libatspi2.0-dev:i386 libdbus-1-dev:i386 libepoxy-dev:i386 libxcomposite-dev:i386
    libxdamage-dev:i386 libxtst-dev:i386
  WORKING_DIRECTORY ${WORK} COMMAND_ERROR_IS_FATAL ANY)
endif()
file(GLOB _debs ${WORK}/*.deb)
foreach(_deb ${_debs})
  execute_process(COMMAND ${DPKG_DEB} -x ${_deb} ${ROOT} COMMAND_ERROR_IS_FATAL ANY)
endforeach()
set(_lib ${ROOT}/usr/lib/i386-linux-gnu)
# The ".so" of a -dev package is a link to the library beside it, which is not in the package: to the system's (a link
# names the full version; the system has the same library under its soname).
file(GLOB _sos ${_lib}/*.so)
foreach(_so ${_sos})
  if(IS_SYMLINK ${_so})
    file(READ_SYMLINK ${_so} _target)
    get_filename_component(_target ${_target} NAME)
    string(REGEX REPLACE "\\.so\\..*$" "" _stem ${_target})
    file(GLOB _real /usr/lib/i386-linux-gnu/${_stem}.so.[0-9]*)
    if(_real)
      list(SORT _real)
      list(GET _real 0 _real)
      file(REMOVE ${_so})
      file(CREATE_LINK ${_real} ${_so} SYMBOLIC)
    endif()
  endif()
endforeach()
# pkg-config files: the prefix is the sysroot's, and modules this build does not use and the system has no 32-bit
# development files for are not asked for.
file(GLOB _pcs ${_lib}/pkgconfig/*.pc)
foreach(_pc ${_pcs})
  file(STRINGS ${_pc} _lines)
  set(_out "")
  foreach(_l IN LISTS _lines)
    if(_l MATCHES "^prefix=")
      set(_l "prefix=${ROOT}/usr")
    elseif(_l MATCHES "^Requires")
      string(REGEX REPLACE " glycin-2[^,]*, *" " " _l "${_l}")
      string(REGEX REPLACE ",? *glycin-2[^,]*" "" _l "${_l}")
      string(REGEX REPLACE ",? *xres([^a-z0-9_-]|$)" "\\1" _l "${_l}")
    endif()
    string(APPEND _out "${_l}\n")
  endforeach()
  file(WRITE ${_pc} "${_out}")
endforeach()
