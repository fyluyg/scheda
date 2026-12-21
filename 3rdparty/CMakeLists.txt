# Vendored third-party libraries built as static libraries.
#
# FreeType2 (glyph rasterisation), Zint (barcode encoding), MariaDB
# Connector/C (MariaDB data source) and SQLite (amalgamation, SQLite data
# source). Each is configured with the smallest viable feature set so the
# engine stays lean and the build needs no system packages.
#
# License policy: LGPL dependencies are NEVER linked statically (the static
# LGPL clause is contagious for closed-source binaries); they must stay a
# shared library the end user can replace. MIT/FTL/zlib-licensed libraries
# are safe to vendor statically. Cairo (LGPL-2.1 OR MPL-1.1) is therefore
# built/linked as libcairo.so, while HarfBuzz (MIT) is a static lib.
#
# Source acquisition: every dependency lives in 3rdparty/ under a fixed,
# version-less directory name (freetype/, zint/, cairo/, ...). An existing
# tree is used as-is; when missing, the official release tarball is
# downloaded into 3rdparty/ and unpacked under that fixed name
# (scheda_use_vendored below). Version bumps therefore touch this file
# only - no path appears anywhere else in the build scripts.

# ── Vendored source acquisition ─────────────────────────────────────
# Download is a configure-time fallback only: a tree already present in
# 3rdparty/ (offline, inspectable) always wins. Every download is SHA-256
# checked for build reproducibility, and a tarball already placed in
# 3rdparty/ is reused instead of re-downloaded. SCHEDA_3P_AUTO_DOWNLOAD=OFF
# turns the fallback into a FATAL_ERROR with an unpacking hint.
option(SCHEDA_3P_AUTO_DOWNLOAD
  "Download missing third-party sources into 3rdparty/" ON)

if(MSVC)
  # Everything below is vendored third-party code, not ours to fix; the
  # inherited /W4 would flood the build log with its warnings and any
  # per-target "/w" override would trigger D9025 rewrite notices against
  # it. Compile this directory at /W0 instead — the explicit level keeps
  # MSBuild's default /W1 from colliding with those overrides — while
  # keeping /utf-8 so any UTF-8 source text still parses. (Semicolon
  # list: a single "/W0 /utf-8" string would be quoted verbatim into
  # AdditionalOptions and /W0 would no longer map to the WarningLevel
  # tag.)
  set_directory_properties(PROPERTIES COMPILE_OPTIONS "/W0;/utf-8")
  # Note: project(scheda CXX) enables C only inside 3rdparty subdirectory
  # scopes (zlib/freetype/...), so the CMAKE_MSVC_RUNTIME_LIBRARY default
  # never reaches this directory scope; targets created directly here
  # (sqlite3_vendored below) would get an empty <RuntimeLibrary>, cl
  # falls back to the static /MT CRT and its /DEFAULTLIB:LIBCMT record
  # triggers LNK4098 in every consumer. That target therefore pins its
  # runtime with an explicit /MD flag (see the SQLite section).
endif()

function(scheda_use_vendored pkg dir url hash)
  # hash: "ALGO=<hex>" (e.g. "SHA3_256=...") or a bare hex value whose
  # algorithm CMake infers from its length.
  string(TOUPPER "${pkg}" pkg)
  set(src_dir "${CMAKE_CURRENT_SOURCE_DIR}/${dir}")
  if(EXISTS "${src_dir}")
    message(STATUS "${pkg}: vendored 3rdparty/${dir}/")
    set(${pkg}_SRC_DIR "${src_dir}" PARENT_SCOPE)
    return()
  endif()
  if(NOT SCHEDA_3P_AUTO_DOWNLOAD)
    message(FATAL_ERROR
      "${pkg}: 3rdparty/${dir}/ is missing; unpack the tarball there or "
      "set SCHEDA_3P_AUTO_DOWNLOAD=ON")
  endif()

  # Sourceforge serves files through a /download endpoint; strip it so
  # the tarball keeps its real file name in 3rdparty/.
  string(REGEX REPLACE "/download$" "" url "${url}")
  get_filename_component(tarball "${url}" NAME)
  set(archive "${CMAKE_CURRENT_SOURCE_DIR}/${tarball}")
  if(NOT EXISTS "${archive}")
    message(STATUS "${pkg}: downloading ${tarball} ...")
    file(DOWNLOAD "${url}" "${archive}"
      EXPECTED_HASH ${hash} STATUS status TLS_VERIFY ON SHOW_PROGRESS)
    list(GET status 0 code)
    if(NOT code EQUAL 0)
      list(GET status 1 why)
      file(REMOVE "${archive}")
      message(FATAL_ERROR
        "${pkg}: download failed (${why}); fetch ${url} manually and "
        "place it in 3rdparty/")
    endif()
  else()
    message(STATUS "${pkg}: reusing existing 3rdparty/${tarball}")
  endif()

  # Unpack into a scratch dir and move the single top-level tree into
  # place under the version-less dir name; release top-level names vary
  # (e.g. mariadb-connector-c-3.4.12-src -> 3rdparty/mariadb-connector-c).
  set(scratch "${CMAKE_CURRENT_SOURCE_DIR}/.unpack-${dir}")
  file(REMOVE_RECURSE "${scratch}")
  file(MAKE_DIRECTORY "${scratch}")
  # cmake -E tar handles .tar.gz/.tar.xz/.zip alike; RESULT_VARIABLE is
  # used because file(ARCHIVE_EXTRACT) failures are not fatal and would
  # let a half-unpacked tree through.
  execute_process(COMMAND ${CMAKE_COMMAND} -E tar xf "${archive}"
    WORKING_DIRECTORY "${scratch}"
    RESULT_VARIABLE _arc_status
    ERROR_VARIABLE _arc_error)
  if(NOT _arc_status EQUAL 0)
    file(REMOVE_RECURSE "${scratch}")
    file(REMOVE "${archive}")
    message(FATAL_ERROR
      "${pkg}: failed to extract ${tarball} (${_arc_error}); "
      "the archive was removed - re-run configure to fetch it again")
  endif()
  file(GLOB entries LIST_DIRECTORIES true "${scratch}/*")
  list(LENGTH entries n)
  if(NOT n EQUAL 1)
    file(REMOVE_RECURSE "${scratch}")
    message(FATAL_ERROR
      "${pkg}: unexpected layout in ${tarball} (expected a single "
      "top-level directory)")
  endif()
  file(RENAME "${entries}" "${src_dir}")
  file(REMOVE_RECURSE "${scratch}")
  message(STATUS "${pkg}: unpacked 3rdparty/${dir}/")
  set(${pkg}_SRC_DIR "${src_dir}" PARENT_SCOPE)
endfunction()

# ── FreeType2 ───────────────────────────────────────────────────────
# Static build (BUILD_SHARED_LIBS defaults to OFF); no optional backends
# so no zlib/bzip2/png/brotli/harfbuzz dependency is pulled in. The engine
# does its own shaping, so HarfBuzz integration is disabled entirely
# (2.15 would otherwise dlopen() a system libharfbuzz at runtime for
# autofit hinting; FT_DISABLE_HARFBUZZ skips the whole probe block).
# DISABLE_FORCE_DEBUG_POSTFIX keeps the global CMAKE_DEBUG_POSTFIX clean
# (2.15 still appends 'd' to every later target otherwise).
scheda_use_vendored(freetype freetype
  https://download.savannah.gnu.org/releases/freetype/freetype-2.15.0.tar.gz
  9186627467a616d9a9e3e574748ac0c45fa77398e6364edef3041a8ba8d92f64)
set(DISABLE_FORCE_DEBUG_POSTFIX TRUE CACHE BOOL "" FORCE)
set(FT_DISABLE_ZLIB TRUE CACHE BOOL "" FORCE)
set(FT_DISABLE_BZIP2 TRUE CACHE BOOL "" FORCE)
set(FT_DISABLE_PNG TRUE CACHE BOOL "" FORCE)
set(FT_DISABLE_HARFBUZZ TRUE CACHE BOOL "" FORCE)
set(FT_DISABLE_BROTLI TRUE CACHE BOOL "" FORCE)
add_subdirectory("${FREETYPE_SRC_DIR}" EXCLUDE_FROM_ALL)

# ── Zint ────────────────────────────────────────────────────────────
# Core encoder only: no PNG output, no Qt frontends, no tests, no
# shared library (2.16 builds libzint.so by default unless disabled).
set(ZINT_STATIC ON CACHE BOOL "" FORCE)
set(ZINT_SHARED OFF CACHE BOOL "" FORCE)
set(ZINT_USE_PNG OFF CACHE BOOL "" FORCE)
set(ZINT_USE_QT OFF CACHE BOOL "" FORCE)
set(ZINT_TEST OFF CACHE BOOL "" FORCE)
scheda_use_vendored(zint zint
  https://sourceforge.net/projects/zint/files/zint/2.16.0/zint-2.16.0-src.tar.gz/download
  37e767afada2403bb9ae49b93a19eb0a9e944a0c278d9f23522746b3d08a3c4b)
add_subdirectory("${ZINT_SRC_DIR}" EXCLUDE_FROM_ALL)

# ── zlib ────────────────────────────────────────────────────────────
# PNG export needs deflate + CRC32. Linux systems ship a zlib dev
# package; Windows does not, so the official release tarball is the
# fallback (decided by the top-level CMakeLists.txt before this
# subdirectory runs). zlib is zlib-licensed - safe to vendor statically.
# Built BEFORE mariadb: the connector's WITH_EXTERNAL_ZLIB=ON path takes
# its zlib from the MariaDB::zlib target pointing at zlibstatic.
if(ZLIB_VENDORED_FALLBACK)
  scheda_use_vendored(zlib zlib
    https://www.zlib.net/fossils/zlib-1.3.1.tar.gz
    9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23)
  # zlib 1.3.x CMake builds zlibstatic (and a shared zlib when asked).
  set(ZLIB_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  add_subdirectory("${ZLIB_SRC_DIR}" EXCLUDE_FROM_ALL)
  message(STATUS "zlib: vendored static (no system zlib found)")
else()
  message(STATUS "zlib: system library (${ZLIB_VERSION_STRING})")
endif()

# ── MariaDB Connector/C ─────────────────────────────────────────────
# Minimal client: no curl, dynamic columns, tools or tests. SSL is
# Schannel on Windows (native, no extra dependency) and OpenSSL
# elsewhere. The connector's bundled zlib (external/zlib) is skipped
# (WITH_EXTERNAL_ZLIB=ON) because it defines a target named `zlib`,
# which clashes with the engine's vendored zlib above (CMP0002);
# instead we hand it our zlibstatic through the MariaDB::zlib hook the
# connector provides for the MariaDB server tree (on platforms with a
# system zlib dev package the connector finds that one itself).
# Optional: SCHEDA_WITH_MARIADB=OFF drops the connector build entirely
# (the engine's mariadb.cpp compiles to an empty TU then).
if(SCHEDA_WITH_MARIADB)
set(WITH_UNIT_TESTS OFF CACHE BOOL "" FORCE)
set(WITH_DYNCOL OFF CACHE BOOL "" FORCE)
set(WITH_CURL OFF CACHE BOOL "" FORCE)
if(WIN32)
  set(WITH_SSL SCHANNEL CACHE STRING "" FORCE)
else()
  set(WITH_SSL OPENSSL CACHE STRING "" FORCE)
endif()
set(WITH_EXTERNAL_ZLIB ON CACHE BOOL "" FORCE)
set(WITH_TOOLS OFF CACHE BOOL "" FORCE)
set(WITH_MYSQLCOMPAT OFF CACHE BOOL "" FORCE)
set(WITH_DOCS OFF CACHE BOOL "" FORCE)
# As a subproject the connector leaves INSTALL_PLUGINDIR empty, which makes
# the dynamic auth/compress plugin INSTALL() rules fail. Provide a valid path
# (install rules are never invoked here; only the static lib is consumed).
set(INSTALL_PLUGINDIR "lib/mariadb/plugin" CACHE STRING "" FORCE)
# WITH_EXTERNAL_ZLIB=ON: the connector searches for a system zlib unless
# the MariaDB::zlib target already exists (its server-tree hook). On
# systems without a zlib dev package (Windows) point it at the vendored
# zlibstatic built above.
if(TARGET zlibstatic)
  add_library(MariaDB::zlib INTERFACE IMPORTED GLOBAL)
  target_link_libraries(MariaDB::zlib INTERFACE zlibstatic)
  target_include_directories(MariaDB::zlib INTERFACE
    ${ZLIB_SRC_DIR} ${CMAKE_CURRENT_BINARY_DIR}/zlib)
endif()
scheda_use_vendored(mariadb mariadb-connector-c
  https://archive.mariadb.org/connector-c-3.4.12/mariadb-connector-c-3.4.12-src.tar.gz
  212f15c99175e4b167c765576bec69f893809099957f78fca29b4f1b921c09d7)
add_subdirectory("${MARIADB_SRC_DIR}" EXCLUDE_FROM_ALL)
# schannel.c includes <windows.h> before the connector's winsock2.h
# (via ma_schannel.h); without _WINSOCKAPI_ windows.h drags in winsock.h
# first and every sockaddr/fd_set/timeval definition collides (C2011).
if(MSVC)
  target_compile_definitions(mariadb_obj PRIVATE _WINSOCKAPI_)
  # The directory-level /W0 above silences the C4005 noise that the
  # _WINSOCKAPI_ re-definition would otherwise print.
endif()
else()
message(STATUS "MariaDB: disabled (SCHEDA_WITH_MARIADB=OFF)")
endif()

# ── Cairo (LGPL-2.1 OR MPL-1.1) ─────────────────────────────────────
# LGPL => shared library only (see the license policy above). The engine
# links libcairo.so dynamically so the end user can replace it, which is
# what keeps a closed-source binary LGPL-compliant.
#
# Source layout (version-less fixed dirs, see scheda_use_vendored):
#   3rdparty/cairo/   3rdparty/pixman/
#
# Resolution order for SCHEDA_BACKEND_CAIRO=ON:
#   1. SCHEDA_CAIRO_SYSTEM=ON -> system cairo (pkg-config), the
#      development-machine path (desktop/WSL builds where GTK needs the
#      full cairo: the vendored build is trimmed - no xlib/fontconfig -
#      and would conflict with the desktop toolkits)
#   2. otherwise vendored      -> meson-built libcairo.so from
#      3rdparty/cairo/ (the cross-compilation path; needs meson + ninja,
#      and a meson cross file generated for the CMake toolchain). The
#      tree is downloaded when missing (scheda_use_vendored).
# The SCHEDA_BACKEND_CAIRO option itself lives in the top-level
# CMakeLists.txt (before the engine target is created).

if(SCHEDA_BACKEND_CAIRO)
  if(NOT SCHEDA_CAIRO_SYSTEM)
    # ── Vendored build (embedded / cross-compile) ───────────────────
    scheda_use_vendored(cairo cairo
      https://www.cairographics.org/releases/cairo-1.18.6.tar.xz
      1c767308174337a74694da0f3ec069c271452163a1ef4540964c50c301f157d4)
    scheda_use_vendored(pixman pixman
      https://www.cairographics.org/releases/pixman-0.46.4.tar.xz
      a098c33924754ad43f981b740f6d576c70f9ed1006e12221b1845431ebce1239)
    # cairo 1.18 dropped autotools; the official build system is meson.
    # Embedded feature set: image + pdf + svg surfaces, freetype font
    # backend only. fontconfig and glib/gobject integration are disabled
    # (no font configuration daemon on embedded targets, and glib is
    # LGPL - see policy).
    find_program(MESON_BIN meson REQUIRED)
    find_program(NINJA_BIN ninja REQUIRED)

    # pixman (MIT) is a cairo dependency; statically linking it INSIDE
    # libcairo.so is fine (MIT is not contagious), so build it first as
    # a static library the meson project can find via PKG_CONFIG_PATH.
    # NOTE: the meson-private/ pixman-1.pc is the INSTALLED flavour
    # (prefix=/usr/local, no real files) and the `foo-uninstalled.pc`
    # priority rule only applies WITHIN one directory - across separate
    # PKG_CONFIG_PATH dirs the system pixman-1.pc would still win and
    # cairo would silently link the system .so. So we generate our own
    # pixman-1.pc pointing straight at the static archive.
    include(ExternalProject)
    set(CAIRO_3P_PREFIX "${CMAKE_CURRENT_BINARY_DIR}/cairo-3p")
    set(_PIXMAN_PC_DIR "${CAIRO_3P_PREFIX}/pixman/pc")
    file(MAKE_DIRECTORY "${_PIXMAN_PC_DIR}")
    file(WRITE "${_PIXMAN_PC_DIR}/pixman-1.pc"
      "prefix=${CAIRO_3P_PREFIX}/pixman/build\n"
      "includedir=\${prefix}/pixman\n"
      "libdir=\${prefix}/pixman\n"
      "srcdir=${PIXMAN_SRC_DIR}\n"
      "\n"
      "Name: Pixman\n"
      "Description: The pixman library (static, baked into libcairo.so)\n"
      "Version: 0.46.4\n"
      "Libs: -L\${libdir} -lpixman-1 -lm -pthread\n"
      "Cflags: -I\${includedir} -I\${srcdir}/pixman -pthread\n")
    ExternalProject_Add(pixman_3p
      SOURCE_DIR "${PIXMAN_SRC_DIR}"
      PREFIX "${CAIRO_3P_PREFIX}/pixman"
      CONFIGURE_COMMAND ${MESON_BIN} setup --default-library=static
        # PIC is required: the archive is baked into the shared libcairo.so
        # (meson's plain static build is non-PIC and its link test inside
        # the cairo configure would silently fall back to the system .so).
        -Db_staticpic=true
        -Dtests=disabled -Ddemos=disabled
        "${CAIRO_3P_PREFIX}/pixman/build"
        "${PIXMAN_SRC_DIR}"
      BUILD_COMMAND ${NINJA_BIN} -C "${CAIRO_3P_PREFIX}/pixman/build"
      INSTALL_COMMAND "")

    # Cross-compiling note: meson needs its own cross file. Point
    # MESON_CROSS_FILE at one (e.g. generated from CMAKE_TOOLCHAIN_FILE)
    # when building for an embedded target.
    set(_CAIRO_CROSS_ARGS "")
    if(DEFINED MESON_CROSS_FILE AND MESON_CROSS_FILE)
      set(_CAIRO_CROSS_ARGS --cross-file "${MESON_CROSS_FILE}")
    endif()

    ExternalProject_Add(cairo_3p
      DEPENDS pixman_3p
      SOURCE_DIR "${CAIRO_SRC_DIR}"
      PREFIX "${CAIRO_3P_PREFIX}/cairo"
      CONFIGURE_COMMAND ${CMAKE_COMMAND} -E env
        # No quotes around the value: ExternalProject execs directly
        # (no shell), so quotes would become part of the env value and
        # pkg-config would miss the directory.
        PKG_CONFIG_PATH=${_PIXMAN_PC_DIR}
        ${MESON_BIN} setup ${_CAIRO_CROSS_ARGS}
        --default-library=shared
        -Dfontconfig=disabled -Dglib=disabled
        -Dxlib=disabled -Dxcb=disabled -Dquartz=disabled
        -Dtests=disabled -Dgtk2-utils=disabled
        "${CAIRO_3P_PREFIX}/cairo/build"
        "${CAIRO_SRC_DIR}"
      BUILD_COMMAND ${NINJA_BIN} -C "${CAIRO_3P_PREFIX}/cairo/build"
      INSTALL_COMMAND ""
      # --default-library=shared above is the LGPL guard: declare the .so
      # as a build product so any build failure surfaces here at once.
      BUILD_BYPRODUCTS "${CAIRO_3P_PREFIX}/cairo/build/src/libcairo.so")

    add_library(cairo_vendored SHARED IMPORTED GLOBAL)
    add_dependencies(cairo_vendored cairo_3p)
    set_target_properties(cairo_vendored PROPERTIES
      IMPORTED_LOCATION
        "${CAIRO_3P_PREFIX}/cairo/build/src/libcairo.so")
    target_include_directories(cairo_vendored INTERFACE
      "${CAIRO_SRC_DIR}/src"
      # cairo-features.h is generated by meson into the build tree.
      "${CAIRO_3P_PREFIX}/cairo/build/src")
    # PARENT_SCOPE: the engine target in the top-level CMakeLists.txt
    # consumes this variable after add_subdirectory(3rdparty).
    set(CAIRO_TARGET cairo_vendored PARENT_SCOPE)
    # The demos/gui layer needs the DESKTOP cairo (xlib/fontconfig that
    # GTK3/Qt link against); the vendored build is the trimmed embedded
    # flavour, so the GUI demos are skipped in this mode.
    set(CAIRO_VENDORED ON PARENT_SCOPE)
    # CMake validates imported-target include dirs at generate time, but
    # the meson build tree (cairo-features.h etc.) only appears when the
    # ExternalProject runs later: pre-create the directory.
    file(MAKE_DIRECTORY "${CAIRO_3P_PREFIX}/cairo/build/src")
    message(STATUS "Cairo: vendored meson build (shared library, LGPL)")
  else()
    # ── System cairo (development machine) ──────────────────────────
    find_package(PkgConfig REQUIRED)
    # GLOBAL: the imported target is created inside this subdirectory; the
    # engine target in the top-level CMakeLists.txt links it afterwards and
    # would not see a directory-scoped imported target.
    pkg_check_modules(CAIRO_SYS REQUIRED IMPORTED_TARGET GLOBAL cairo>=1.16)
    # The LGPL policy requires a REPLACEABLE shared library, but pkg-config
    # only guarantees the version - a sysroot may ship libcairo.a alone. A
    # static cairo would be silently linked and make the engine's licence
    # contagious, so refuse to build instead of degrading to static.
    find_library(_CAIRO_LIB cairo)
    if(_CAIRO_LIB MATCHES "\\.a$")
      message(FATAL_ERROR
        "cairo: only a static archive found (${_CAIRO_LIB}); the LGPL "
        "policy requires libcairo.so - install the shared cairo package "
        "or vendor 3rdparty/cairo/")
    endif()
    set(CAIRO_TARGET PkgConfig::CAIRO_SYS PARENT_SCOPE)
    set(CAIRO_VENDORED OFF PARENT_SCOPE)
    message(STATUS "Cairo: system libcairo.so")
  endif()
else()
  message(STATUS "Cairo: disabled (SCHEDA_BACKEND_CAIRO=OFF)")
endif()

# ── HarfBuzz (MIT) ──────────────────────────────────────────────────
# MIT is not contagious, so HarfBuzz is vendored statically - no shared
# library burden on the device. Only the shaping core is built: no ICU,
# no glib, no freetype integration (the engine drives FT itself), no
# subsetting, no utilities/tests.
#
# Source layout: 3rdparty/harfbuzz/
# The SCHEDA_WITH_HARFBUZZ option itself lives in the top-level
# CMakeLists.txt (before the engine target is created).

if(SCHEDA_WITH_HARFBUZZ)
  scheda_use_vendored(harfbuzz harfbuzz
    https://github.com/harfbuzz/harfbuzz/releases/download/15.2.0/harfbuzz-15.2.0.tar.xz
    e2ec49090744383cdbe7df808c1cedaafba06a97be8dc4211fe546ba585f12cb)
  # 15.x additions: raster/vector/gpu are separate addon libraries with
  # their own dependencies; the engine only needs the shaping core.
  set(HB_BUILD_SUBSET OFF CACHE BOOL "" FORCE)
  set(HB_BUILD_RASTER OFF CACHE BOOL "" FORCE)
  set(HB_BUILD_VECTOR OFF CACHE BOOL "" FORCE)
  set(HB_BUILD_GPU OFF CACHE BOOL "" FORCE)
  set(HB_BUILD_UTILS OFF CACHE BOOL "" FORCE)
  set(HB_HAVE_FREETYPE OFF CACHE BOOL "" FORCE)
  set(HB_HAVE_GLIB OFF CACHE BOOL "" FORCE)
  set(HB_HAVE_ICU OFF CACHE BOOL "" FORCE)
  set(HB_HAVE_CAIRO OFF CACHE BOOL "" FORCE)
  add_subdirectory("${HARFBUZZ_SRC_DIR}" EXCLUDE_FROM_ALL)
  # Hidden visibility: the vendored symbols must not leak into the
  # dynamic symbol table of any executable/shared library that links
  # this archive. A GTK/pango process also loads the SYSTEM
  # libharfbuzz.so; global vendored hb_* symbols would take over
  # pango's calls with an ABI-mismatched face object and crash.
  set_target_properties(harfbuzz PROPERTIES CXX_VISIBILITY_PRESET hidden
    C_VISIBILITY_PRESET hidden)
  message(STATUS "HarfBuzz: vendored static lib (MIT, hidden symbols)")
else()
  message(STATUS "HarfBuzz: disabled (SCHEDA_WITH_HARFBUZZ=OFF)")
endif()

# ── SQLite (public domain) ──────────────────────────────────────────
# The amalgamation ships no upstream CMakeLists: build the single
# sqlite3.c TU as a static library. Public domain - safe to vendor
# statically. SQLITE_VENDORED is decided by the top-level CMakeLists.txt
# before this subdirectory runs (no system SQLite3 dev package on
# Windows). The zip holds one top-level dir (sqlite-amalgamation-<ver>),
# so scheda_use_vendored handles it directly. The official download page
# publishes SHA3-256 checksums; the hash carries the explicit algorithm
# prefix so CMake cannot mis-infer SHA256 from the 64-hex length.
if(SQLITE_VENDORED)
  scheda_use_vendored(sqlite sqlite
    https://sqlite.org/2026/sqlite-amalgamation-3550000.zip
    SHA3_256=d1ae05ff834bde94ce8d795034d3727ea12fae09711b96703539ba580b824214)
  add_library(sqlite3_vendored STATIC "${SQLITE_SRC_DIR}/sqlite3.c")
  target_include_directories(sqlite3_vendored PUBLIC "${SQLITE_SRC_DIR}")
  # The amalgamation is warning-heavy under -Wall/-Wextra/-W4; silence it
  # (third-party code, not ours to fix). The MSVC case is covered by the
  # directory-level /W0 above, so only the GNU case needs its own -w.
  if(NOT MSVC)
    target_compile_options(sqlite3_vendored PRIVATE -w)
  endif()
  if(MSVC)
    # See the note at the top of this file: this target is created in a
    # scope where CMAKE_MSVC_RUNTIME_LIBRARY was never initialised, so
    # pin the DLL runtime with an explicit flag — the VS generator picks
    # it up and writes <RuntimeLibrary> instead of leaving it empty.
    target_compile_options(sqlite3_vendored PRIVATE
      $<$<CONFIG:Debug>:/MDd>$<$<NOT:$<CONFIG:Debug>>:/MD>)
  endif()
  set(SQLITE_TARGET sqlite3_vendored PARENT_SCOPE)
  message(STATUS "SQLite: vendored amalgamation 3.55.0 (no system sqlite3)")
elseif(SCHEDA_WITH_SQLITE)
  message(STATUS "SQLite: system library")
  set(SQLITE_TARGET SQLite::SQLite3 PARENT_SCOPE)
endif()
