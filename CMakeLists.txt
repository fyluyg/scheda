cmake_minimum_required(VERSION 3.16)
project(scheda CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug)
endif()

if(MSVC)
  # Sources are UTF-8 (no BOM); the default ANSI codepage (e.g. GBK)
  # mis-decodes Chinese string literals/comments and breaks parsing.
  add_compile_options(/W4 /utf-8)
  # The codebase deliberately uses the portable C runtime API (fopen,
  # sscanf, strncpy, getenv); the _s variants are Windows-only and would
  # fork every call site for no portability gain.
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
else()
  add_compile_options(-Wall -Wextra)
endif()

# Position-independent code: the shared engine library (language bindings:
# Python/Rust/Lua/Java samples) links the vendored static libraries.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ── Engine library ──────────────────────────────────────────────────
#
# Optional backends (switches live here so SCHEDA_SOURCES can react to
# them before add_library; the 3rdparty/CMakeLists.txt builds the libs):
#   SCHEDA_BACKEND_CAIRO  - cairo render backend. cairo is LGPL-2.1 OR
#                           MPL-1.1, so it is ONLY ever linked as a
#                           shared library (libcairo.so) the end user can
#                           replace - static linking would be contagious
#                           for a closed-source binary.
#   SCHEDA_WITH_HARFBUZZ  - HarfBuzz text shaping (MIT, vendored static).
#   SCHEDA_WITH_SQLITE    - SQLite data source (system SQLite3 preferred,
#                           vendored amalgamation auto-download fallback).
#   SCHEDA_WITH_MARIADB   - MariaDB data source (vendored Connector/C).
#   SCHEDA_CAIRO_SYSTEM   - force the SYSTEM cairo even when the vendored
#                           source tree is unpacked (desktop/WSL builds
#                           where GTK needs the full-featured libcairo).
option(SCHEDA_BACKEND_CAIRO "Cairo render backend (LGPL, linked as .so)" OFF)
option(SCHEDA_WITH_HARFBUZZ "HarfBuzz text shaping (MIT, static)" OFF)
option(SCHEDA_WITH_SQLITE "SQLite data source (system SQLite3, vendored fallback)" ON)
option(SCHEDA_WITH_MARIADB "MariaDB data source (vendored Connector/C)" ON)
option(SCHEDA_CAIRO_SYSTEM "Force system cairo (desktop builds)" OFF)
# PDF/A-2b archive output: tags every built-in PDF export with the XMP
# pdfaid identification + a sRGB OutputIntent (see src/backends/pdf_backend.cpp).
option(SCHEDA_PDF_PDFA "Export PDFs as PDF/A-2b" OFF)
if(SCHEDA_PDF_PDFA)
  add_compile_definitions(SCHEDA_PDF_PDFA)
endif()

set(SCHEDA_SOURCES
  src/core/reflection.cpp
  src/core/expr.cpp
  src/core/expr_builtins.cpp
  src/core/expr_json.cpp
  src/core/expr_script.cpp
  src/core/secure_template.cpp
  src/model/report.cpp
  src/model/report_json.cpp
  src/model/model_path.cpp
  src/model/model_edit.cpp
  src/xml/xml.cpp
  src/xml/report_xml_read.cpp
  src/xml/report_xml_write.cpp
  src/data/json.cpp
  src/data/csv.cpp
  src/data/sqlite.cpp
  src/data/mariadb.cpp
  src/data/pg.cpp
  src/layout/layout.cpp
  src/layout/layout_classify.cpp
  src/layout/layout_text.cpp
  src/layout/layout_scan.cpp
  src/layout/layout_decor.cpp
  src/backends/barcode_render.cpp
  src/backends/chart_render.cpp
  src/backends/svg_backend.cpp
  src/backends/html_backend.cpp
  src/backends/pdf_backend.cpp
  src/backends/pdf_font.cpp
  src/backends/pdf_image.cpp
  src/backends/png_backend.cpp
  src/backends/png_text.cpp
  src/backends/png_image.cpp
  src/bindings/c_api.cpp
  src/bindings/c_api_data.cpp
  src/bindings/c_api_model.cpp
  src/bindings/c_api_export.cpp
  # Always compiled: with SCHEDA_BACKEND_CAIRO=OFF the TU builds a stub
  # whose functions report the feature as unavailable (no cairo symbols).
  src/backends/cairo_backend.cpp
  # Embedded application icon (see the "Embedded application icon"
  # block below: the byte arrays are generated at build time).
  src/core/scheda_icon.cpp
)

add_library(scheda STATIC ${SCHEDA_SOURCES})

# ── Embedded application icon ────────────────────────────────────────
# resources/scheda_icon.png is the single source of truth; the .ico is
# generated from it (tools/make_icon_ico.ps1). Both are baked into
# scheda_icon.cpp as byte arrays at build time, and on Windows the .rc
# below exports the icon as a resource every executable linked against
# libscheda picks up as its file icon.
set(SCHEDA_GEN_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
set(SCHEDA_ICON_DATA ${SCHEDA_GEN_DIR}/scheda_icon_data.inc)
add_custom_command(
  OUTPUT ${SCHEDA_ICON_DATA}
  COMMAND ${CMAKE_COMMAND}
    -DINPUT_PNG=${CMAKE_CURRENT_SOURCE_DIR}/resources/scheda_icon.png
    -DINPUT_ICO=${CMAKE_CURRENT_SOURCE_DIR}/resources/scheda_icon.ico
    -DOUTPUT=${SCHEDA_ICON_DATA}
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/gen_icon_data.cmake
  DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/resources/scheda_icon.png
    ${CMAKE_CURRENT_SOURCE_DIR}/resources/scheda_icon.ico
  COMMENT "Embedding scheda icon bytes (scheda_icon_data.inc)")
add_custom_target(scheda_icon_gen DEPENDS ${SCHEDA_ICON_DATA})

target_include_directories(scheda PRIVATE ${SCHEDA_GEN_DIR})
add_dependencies(scheda scheda_icon_gen)

# The .rc cannot live inside the static library on MSVC: link.exe only
# extracts archive members that resolve symbols, and a .res object has
# none. Expose the script as an INTERFACE target instead - executables
# that link scheda_icon_rc compile the same single .rc themselves and
# get IDI_SCHEDA_ICON as their file icon.
add_library(scheda_icon_rc INTERFACE)
target_sources(scheda_icon_rc INTERFACE
  ${CMAKE_CURRENT_SOURCE_DIR}/resources/scheda.rc)

target_include_directories(scheda PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/include
  ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Shared engine library (build/lib/libscheda.so) for the language-binding
# samples: Python ctypes, Rust FFI, LuaJIT FFI and Java JNI all dlopen it.
option(SCHEDA_BUILD_SHARED "Build the shared engine library" ON)
if(SCHEDA_BUILD_SHARED)
  add_library(scheda_shared SHARED ${SCHEDA_SOURCES})
  # Embedded icon byte arrays (generated by scheda_icon_gen above).
  target_include_directories(scheda_shared PRIVATE ${SCHEDA_GEN_DIR})
  add_dependencies(scheda_shared scheda_icon_gen)
  target_include_directories(scheda_shared PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/src)
  # Windows: the C ABI sources carry no __declspec(dllexport), so the
  # export surface of scheda.dll is defined here. MSVC exports every
  # symbol (C ABI + internal C++ API): hosts that use the internal API
  # (the designer server, GUI demos) must link the shared engine so
  # plugins importing scheda.dll share one engine instance with the
  # host - the explicit C-ABI-only surface is not enough for them. The
  # C ABI symbols keep their undecorated names, so C# P/Invoke and Rust
  # FFI still bind them. Non-MSVC keeps the explicit module definition
  # file (kept in sync with include/scheda.h).
  if(MSVC)
    set_target_properties(scheda_shared PROPERTIES
      WINDOWS_EXPORT_ALL_SYMBOLS TRUE)
  elseif(WIN32)
    target_sources(scheda_shared PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/src/bindings/scheda.def)
  endif()
  set_target_properties(scheda_shared PROPERTIES
    OUTPUT_NAME scheda
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib
    # The import library would otherwise land in the per-config directory
    # under the same name as the static engine (scheda.lib) and overwrite
    # it - every consumer linking the static target would then resolve
    # against the DLL's C-ABI-only export surface. Keep both archives
    # apart: static scheda.lib stays in the per-config dir, the import
    # library follows the DLL into lib/.
    ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
endif()

# ── Vendored third-party libraries ─────────────────────────────────
# zlib resolution is decided before the subdirectory: a system zlib is
# preferred, and the vendored static zlib is the fallback (Windows has
# no system dev package). ZLIB_VENDORED_FALLBACK is consumed by
# 3rdparty/CMakeLists.txt.
find_package(ZLIB QUIET)
if(NOT ZLIB_FOUND)
  set(ZLIB_VENDORED_FALLBACK ON)
endif()
# SQLite resolution is decided here too: a system SQLite3 dev package is
# preferred; the vendored amalgamation is the fallback (Windows has no
# system SQLite3). SQLITE_VENDORED / SQLITE_TARGET are set by
# 3rdparty/CMakeLists.txt and consumed by the engine targets below.
if(SCHEDA_WITH_SQLITE)
  find_package(SQLite3 QUIET)
  if(NOT SQLite3_FOUND)
    set(SQLITE_VENDORED ON)
  endif()
endif()
add_subdirectory(3rdparty)

# freetype's own CMake forces a 'd' debug postfix (libfreetyped.a under
# our default Debug build). Normalise to libfreetype.a so the installed
# name matches the -lfreetype in scheda.pc (Libs.private).
set_target_properties(freetype PROPERTIES DEBUG_POSTFIX "")

target_link_libraries(scheda PRIVATE freetype zint-static)
target_include_directories(scheda PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/zint/backend
  # Header-only platform shims (plat/plat_util.hpp) shared by the
  # bindings and core sources.
  ${CMAKE_CURRENT_SOURCE_DIR}/common)
if(SCHEDA_WITH_MARIADB)
  target_compile_definitions(scheda PRIVATE SCHEDA_WITH_MARIADB)
  target_link_libraries(scheda PRIVATE mariadbclient)
  target_include_directories(scheda PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/mariadb-connector-c/include
    ${CMAKE_CURRENT_BINARY_DIR}/3rdparty/mariadb-connector-c/include)
endif()

if(SCHEDA_BACKEND_CAIRO)
  target_compile_definitions(scheda PRIVATE SCHEDA_BACKEND_CAIRO)
  target_link_libraries(scheda PRIVATE ${CAIRO_TARGET})
endif()
if(SCHEDA_WITH_HARFBUZZ)
  target_compile_definitions(scheda PRIVATE SCHEDA_WITH_HARFBUZZ)
  target_link_libraries(scheda PRIVATE harfbuzz)
endif()

# SQLite data source: system library preferred, vendored amalgamation
# fallback (SQLITE_TARGET is set by 3rdparty/CMakeLists.txt).
if(SCHEDA_WITH_SQLITE)
  target_link_libraries(scheda PRIVATE ${SQLITE_TARGET})
  target_compile_definitions(scheda PRIVATE SCHEDA_WITH_SQLITE)
else()
  message(STATUS "SQLite data source: disabled (SCHEDA_WITH_SQLITE=OFF)")
endif()

# PostgreSQL data source (libpq). Optional: disabled automatically when
# libpq is not installed, with pg.cpp compiling to an empty TU and the
# API reporting "built without PostgreSQL support".
option(SCHEDA_WITH_POSTGRES "Build the PostgreSQL data source (needs libpq)"
       ON)
if(SCHEDA_WITH_POSTGRES)
  find_package(PostgreSQL QUIET)
endif()
if(SCHEDA_WITH_POSTGRES AND PostgreSQL_FOUND)
  target_compile_definitions(scheda PRIVATE SCHEDA_WITH_POSTGRES)
  target_link_libraries(scheda PRIVATE PostgreSQL::PostgreSQL)
  message(STATUS
    "PostgreSQL data source: enabled (libpq ${PostgreSQL_VERSION_STRING})")
else()
  message(STATUS
    "PostgreSQL data source: disabled (libpq not found or SCHEDA_WITH_POSTGRES=OFF)")
endif()

# System zlib (PNG export deflate + CRC32); the vendored static
# fallback was built by 3rdparty/ when no system zlib exists.
if(ZLIB_FOUND)
  target_link_libraries(scheda PRIVATE ZLIB::ZLIB)
else()
  target_link_libraries(scheda PRIVATE zlibstatic)
endif()

if(SCHEDA_BUILD_SHARED)
  target_link_libraries(scheda_shared PRIVATE freetype zint-static)
  target_include_directories(scheda_shared PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/zint/backend
    # Header-only platform shims (plat/plat_util.hpp) shared by the
    # bindings and core sources.
    ${CMAKE_CURRENT_SOURCE_DIR}/common)
  if(ZLIB_FOUND)
    target_link_libraries(scheda_shared PRIVATE ZLIB::ZLIB)
  else()
    target_link_libraries(scheda_shared PRIVATE zlibstatic)
  endif()
  if(SCHEDA_WITH_MARIADB)
    target_compile_definitions(scheda_shared PRIVATE SCHEDA_WITH_MARIADB)
    target_link_libraries(scheda_shared PRIVATE mariadbclient)
    target_include_directories(scheda_shared PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/mariadb-connector-c/include
      ${CMAKE_CURRENT_BINARY_DIR}/3rdparty/mariadb-connector-c/include)
  endif()
  if(SCHEDA_WITH_SQLITE)
    target_compile_definitions(scheda_shared PRIVATE SCHEDA_WITH_SQLITE)
    target_link_libraries(scheda_shared PRIVATE ${SQLITE_TARGET})
  endif()
  if(SCHEDA_BACKEND_CAIRO)
    target_compile_definitions(scheda_shared PRIVATE SCHEDA_BACKEND_CAIRO)
    target_link_libraries(scheda_shared PRIVATE ${CAIRO_TARGET})
  endif()
  if(SCHEDA_WITH_HARFBUZZ)
    target_compile_definitions(scheda_shared PRIVATE SCHEDA_WITH_HARFBUZZ)
    target_link_libraries(scheda_shared PRIVATE harfbuzz)
  endif()
  if(SCHEDA_WITH_POSTGRES AND PostgreSQL_FOUND)
    target_compile_definitions(scheda_shared PRIVATE SCHEDA_WITH_POSTGRES)
    target_link_libraries(scheda_shared PRIVATE PostgreSQL::PostgreSQL)
  endif()
endif()

# ── Sub-projects ────────────────────────────────────────────────────
enable_testing()

add_subdirectory(tests)
add_subdirectory(fuzz)
add_subdirectory(demos)
add_subdirectory(plugin)
add_subdirectory(samples)
add_subdirectory(tools)

# ── Install (cmake --install <build-dir> [--prefix <dir>]) ─────────
# Ships the engine for third-party integration: scheda.h, the static
# library and (when built) the shared library, plus the vendored static
# libraries the static engine links - so that `pkg-config --static
# --libs scheda` yields a complete link line for a static consumer.
include(GNUInstallDirs)

install(TARGETS scheda
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(TARGETS freetype zint-static
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})
if(NOT ZLIB_FOUND)
  install(TARGETS zlibstatic
          ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
          LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})
endif()
if(SCHEDA_WITH_MARIADB)
  install(TARGETS mariadbclient
          ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
          LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})
endif()
if(SCHEDA_WITH_HARFBUZZ)
  install(TARGETS harfbuzz
          ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
          LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})
endif()
if(SCHEDA_BUILD_SHARED)
  install(TARGETS scheda_shared
          LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})
endif()
install(FILES include/scheda.h
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

# pkg-config metadata (scheda.pc). Libs.private covers the static link
# line: the vendored static libraries above, their system dependencies
# (freetype needs zlib/bzip2/png, mariadbclient needs ssl/crypto), and
# the C++ runtime for consumers that link with a C compiler driver.
set(SCHEDA_VERSION "0.13.0")   # keep in sync with SCHEDA_VERSION_STRING
set(SCHEDA_PC_PRIVATE_LIBS "-lfreetype -lzint-static -lz -lpng -lbz2 -lpthread -ldl -lm -lstdc++")
set(SCHEDA_PC_REQUIRES "")
if(SCHEDA_WITH_MARIADB)
  string(APPEND SCHEDA_PC_PRIVATE_LIBS " -lmariadbclient -lssl -lcrypto")
endif()
if(SCHEDA_WITH_HARFBUZZ)
  string(APPEND SCHEDA_PC_PRIVATE_LIBS " -lharfbuzz")
endif()
# Requires sqlite3 only when the SYSTEM library is used; the vendored
# amalgamation is baked into the engine archives and needs no system dev
# package on the consumer side.
if(SCHEDA_WITH_SQLITE AND NOT SQLITE_VENDORED)
  string(APPEND SCHEDA_PC_REQUIRES " sqlite3")
endif()
if(SCHEDA_WITH_POSTGRES AND PostgreSQL_FOUND)
  string(APPEND SCHEDA_PC_REQUIRES " libpq")
endif()
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/scheda.pc.in
               ${CMAKE_CURRENT_BINARY_DIR}/scheda.pc @ONLY)

# ── Configuration summary ──────────────────────────────────────────
# Echo every SCHEDA_* cache option with its effective value at the end
# of configure. The same list (with help text) is available any time
# via `cmake -LH <build-dir>`.
get_cmake_property(_scheda_cache_vars CACHE_VARIABLES)
list(SORT _scheda_cache_vars)
message(STATUS "SCHEDA options (override with -D<name>=<value>):")
foreach(_v IN LISTS _scheda_cache_vars)
  if(_v MATCHES "^SCHEDA_")
    message(STATUS "  ${_v} = ${${_v}}")
  endif()
endforeach()
unset(_scheda_cache_vars)
unset(_v)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/scheda.pc
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)
