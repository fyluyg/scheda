# GUI demos: embed the designer server + the engine's interactive preview in
# a native window, one demo per GUI toolkit.
#
#   gtk_webkit  GTK3 + WebKit2GTK        (Linux; built and verified here)
#   qt          Qt5/Qt6 WebEngine         (built when the Qt dev packages exist)
#   win32       Win32 API + WebView2      (Windows; built and run-verified)
#   mfc         MFC + WebView2            (Windows; built and run-verified)
#   duilib      DuiLib + WebView2         (Windows; built and run-verified)
#   wpf         WPF + WebView2 (managed)  (Windows; C# P/Invoke over the C
#               ABI - a dotnet build, not a CMake target; see wpf/README.md)
#
# Preview demos (engine cairo render, no designer involved):
#   gtk    GTK3 window + render_page_cairo (needs the DESKTOP cairo)
#   fb     bare Linux framebuffer /dev/fb0 (image surface only)
#   lvgl   LVGL 9.x screen (image surface only)
#
# Web demos (browser-only; a thin C++ server serves each static page plus
# GET /api/preview, the designer runs behind an iframe):
#   web/vue    Vue 3 global build    (no node build step; the runtime
#              file is vendored by hand, see the per-demo README)
#   web/react  React 18 UMD builds   (same)
#   web/fcgi   FastCGI adapter for nginx/apache deployment (php-fpm
#              style; UNIX only, see web/fcgi/README.md)
#
# Rust demos (cargo builds, NOT CMake targets; see the per-demo README):
#   tauri  Tauri 2 + system web view   (designer iframe + C ABI preview
#          through a Tauri command)
#   gpui   Zed's GPU UI, preview-only  (engine PNG pages; no web view
#          widget, designer opens in the system browser)
#
# The Windows demos spawn scheda_designer.exe for the designer; POSIX demos
# run the designer server in-process on a background thread.

# ── Bare-graphics previews (no desktop toolkit involved) ────────────
# fb: pure Linux framebuffer preview - opens /dev/fb0, mmaps the video
# memory and blits frames into it. Only the cairo IMAGE surface is
# used, so it works with BOTH cairo flavours (vendored on the device,
# system on the host). WSL has no fb device: verify with --dump out.png.
#
# lvgl: LVGL 9.x screen preview. Builds only when the lvgl and
# lv_drivers sources are unpacked (see lvgl/README.md); the render
# side is the same image-surface path.
if(SCHEDA_BACKEND_CAIRO AND UNIX)
  add_executable(scheda_fb_demo fb/fb_demo.cpp)
  target_link_libraries(scheda_fb_demo PRIVATE scheda ${CAIRO_TARGET})
  target_include_directories(scheda_fb_demo PRIVATE ${CMAKE_SOURCE_DIR}/common)
  target_compile_definitions(scheda_fb_demo PRIVATE
    SCHEDA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  # Sibling *.db auto-registration (demo/data_sources.hpp) needs the
  # SQLite C API when the engine is built with the SQLite data source.
  if(SCHEDA_WITH_SQLITE)
    target_link_libraries(scheda_fb_demo PRIVATE ${SQLITE_TARGET})
    target_compile_definitions(scheda_fb_demo PRIVATE SCHEDA_WITH_SQLITE)
  endif()
  set_target_properties(scheda_fb_demo PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/demos/gui/fb")

  set(_LVGL_DIR "${CMAKE_SOURCE_DIR}/3rdparty/lvgl-9.3.0")
  if(EXISTS "${_LVGL_DIR}/lvgl.h")
    find_package(SDL2 QUIET)
    if(SDL2_FOUND)
      add_executable(scheda_lvgl_demo
        lvgl/lvgl_demo.cpp)
      target_include_directories(scheda_lvgl_demo PRIVATE
        "${_LVGL_DIR}" "${_LVGL_DIR}/src" ${CMAKE_SOURCE_DIR}/common)
      target_compile_definitions(scheda_lvgl_demo PRIVATE
        LV_CONF_INCLUDE_SIMPLE
        SCHEDA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
      target_link_libraries(scheda_lvgl_demo PRIVATE
        scheda ${CAIRO_TARGET} SDL2::SDL2)
      set_target_properties(scheda_lvgl_demo PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY
          "${CMAKE_BINARY_DIR}/demos/gui/lvgl")
    else()
      message(STATUS
        "scheda_lvgl_demo: lvgl present but SDL2 not found, skipped")
    endif()
  else()
    message(STATUS "scheda_lvgl_demo: 3rdparty/lvgl-9.3.0/ missing, "
                   "skipped (see demos/gui/lvgl/README.md)")
  endif()
endif()

# With the vendored cairo build (SCHEDA_BACKEND_CAIRO=ON without
# SCHEDA_CAIRO_SYSTEM) the engine links the TRIMMED libcairo.so built
# without xlib/fontconfig - while every desktop toolkit here (GTK3, Qt
# WebEngine) pulls the system cairo with those surfaces. Linking both
# would leave cairo_xlib_surface_* symbols unresolved. Vendored cairo is
# the embedded flavour, GUI demos are the desktop flavour: skip the layer.
if(CAIRO_VENDORED)
  message(STATUS "GUI demos: skipped (vendored cairo build; the embedded "
                 "libcairo has no xlib/fontconfig for desktop toolkits)")
  return()
endif()

# ── gtk: GTK3 window drawing report pages through
# render_page_cairo (the host-context preview path). Needs the DESKTOP
# cairo, so it lives below the vendored-cairo return above.
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
  pkg_check_modules(GTK3 QUIET gtk+-3.0)
  if(GTK3_FOUND)
    add_executable(scheda_gtk_demo gtk/gtk_demo.cpp)
    target_link_libraries(scheda_gtk_demo PRIVATE scheda)
    target_include_directories(scheda_gtk_demo PRIVATE
      ${GTK3_INCLUDE_DIRS} ${CMAKE_SOURCE_DIR}/common)
    target_compile_options(scheda_gtk_demo PRIVATE
      ${GTK3_CFLAGS_OTHER})
    target_link_libraries(scheda_gtk_demo PRIVATE
      ${GTK3_LIBRARIES})
    target_compile_definitions(scheda_gtk_demo PRIVATE
      SCHEDA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    set_target_properties(scheda_gtk_demo PROPERTIES
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/demos/gui/gtk")
  else()
    message(STATUS "scheda_gtk_demo: gtk+-3.0 not found, skipped")
  endif()
endif()

# ── Shared helpers ──────────────────────────────────────────────────
add_library(scheda_gui_helpers STATIC common/scheda_gui_helpers.cpp)
if(MSVC)
  # Same shared-engine contract as scheda_designer_lib: the GUI demos
  # embed the designer server and load plugins importing scheda.dll.
  target_link_libraries(scheda_gui_helpers PUBLIC
    scheda_shared scheda_designer_lib)
else()
  target_link_libraries(scheda_gui_helpers PUBLIC scheda scheda_designer_lib)
endif()
if(WIN32)
  # wait_port probes the designer's listen socket through Winsock.
  target_link_libraries(scheda_gui_helpers PUBLIC ws2_32)
endif()
target_include_directories(scheda_gui_helpers PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/common
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/common)

# ── GTK + WebKit2GTK (Linux) ────────────────────────────────────────
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
  pkg_check_modules(GTK3 QUIET gtk+-3.0)
  pkg_check_modules(WEBKITGTK QUIET webkit2gtk-4.1)
  if(GTK3_FOUND AND WEBKITGTK_FOUND)
    add_executable(scheda_gui_gtk_webkit gtk_webkit/gtk_webkit_demo.cpp)
    target_link_libraries(scheda_gui_gtk_webkit PRIVATE scheda_gui_helpers)
    target_include_directories(scheda_gui_gtk_webkit PRIVATE
      ${GTK3_INCLUDE_DIRS} ${WEBKITGTK_INCLUDE_DIRS})
    target_compile_options(scheda_gui_gtk_webkit PRIVATE ${GTK3_CFLAGS_OTHER})
    target_link_libraries(scheda_gui_gtk_webkit PRIVATE
      ${GTK3_LIBRARIES} ${WEBKITGTK_LIBRARIES})
    set_target_properties(scheda_gui_gtk_webkit PROPERTIES
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/demos/gui/gtk_webkit")
  else()
    message(STATUS "scheda_gui_gtk_webkit: gtk+-3.0 / webkit2gtk-4.1 not found, skipped")
  endif()
endif()

# ── Qt WebView (Qt5 or Qt6, cross-platform) ─────────────────────────
find_package(QT NAMES Qt6 Qt5 QUIET COMPONENTS Widgets WebView)
if(QT_FOUND)
  find_package(Qt${QT_VERSION_MAJOR} QUIET COMPONENTS Widgets WebView)
  if(Qt${QT_VERSION_MAJOR}Widgets_FOUND AND
     Qt${QT_VERSION_MAJOR}WebView_FOUND)
    set(CMAKE_AUTOMOC ON)
    add_executable(scheda_gui_qt qt/qt_demo.cpp)
    target_link_libraries(scheda_gui_qt PRIVATE
      scheda_gui_helpers
      Qt${QT_VERSION_MAJOR}::Widgets
      Qt${QT_VERSION_MAJOR}::WebView)
    if(WIN32)
      # exe file icon: same single .rc as the other demos.
      target_link_libraries(scheda_gui_qt PRIVATE scheda_icon_rc)
    endif()
    set_target_properties(scheda_gui_qt PROPERTIES
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/demos/gui/qt")
    # The demo spawns scheda_designer.exe from its own directory
    # (scheda_gui::start_designer uses a binary-relative path).
    if(WIN32)
      add_custom_command(TARGET scheda_gui_qt POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
          $<TARGET_FILE:scheda_designer> $<TARGET_FILE_DIR:scheda_gui_qt>
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
          $<TARGET_FILE:scheda_shared> $<TARGET_FILE_DIR:scheda_gui_qt>
        COMMENT "Deploying scheda_designer.exe + scheda.dll next to scheda_gui_qt")
    endif()
  else()
    message(STATUS "scheda_gui_qt: Qt WebView not found, skipped "
                   "(Linux: install qt6-webview-dev)")
  endif()
endif()

# ── Windows demos (WebView2) ────────────────────────────────────────
if(WIN32)
  # WebView2 SDK: pass -DWEBVIEW2_SDK=<nupkg root>, or auto-detect the
  # NuGet package cache. find_path does NOT recurse into subdirectories,
  # so the include dir (build/native/include inside the package root) is
  # resolved explicitly and the matching loader lib sits one level up.
  set(_WV2_INCLUDE_HINTS)
  if(WEBVIEW2_SDK)
    list(APPEND _WV2_INCLUDE_HINTS "${WEBVIEW2_SDK}/build/native/include")
  endif()
  file(GLOB _WV2_VER_DIRS
       "$ENV{USERPROFILE}/.nuget/packages/microsoft.web.webview2/*")
  foreach(_d IN LISTS _WV2_VER_DIRS)
    if(EXISTS "${_d}/build/native/include/WebView2.h")
      list(APPEND _WV2_INCLUDE_HINTS "${_d}/build/native/include")
    endif()
  endforeach()
  find_path(WEBVIEW2_SDK_INCLUDE WebView2.h HINTS ${_WV2_INCLUDE_HINTS})
  if(WEBVIEW2_SDK_INCLUDE)
    set(WEBVIEW2_LIB_DIR
        "${WEBVIEW2_SDK_INCLUDE}/../${CMAKE_VS_PLATFORM_NAME}/")

    # Pure Win32.
    add_executable(scheda_gui_win32 WIN32 win32/win32_demo.cpp)
    target_link_libraries(scheda_gui_win32 PRIVATE
      scheda_gui_helpers
      scheda_icon_rc
      "${WEBVIEW2_LIB_DIR}/WebView2LoaderStatic.lib"
      ole32)
    target_include_directories(scheda_gui_win32 PRIVATE
      "${WEBVIEW2_SDK_INCLUDE}"
      "${CMAKE_CURRENT_SOURCE_DIR}/windows_common")
    target_compile_definitions(scheda_gui_win32 PRIVATE UNICODE _UNICODE)
    # The demo spawns scheda_designer.exe from its own directory
    # (scheda_gui::start_designer uses a binary-relative path).
    add_custom_command(TARGET scheda_gui_win32 POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:scheda_designer> $<TARGET_FILE_DIR:scheda_gui_win32>
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:scheda_shared> $<TARGET_FILE_DIR:scheda_gui_win32>
      COMMENT "Deploying scheda_designer.exe + scheda.dll next to scheda_gui_win32")

    # MFC: lives in its own subdirectory so CMAKE_MFC_FLAG (a directory
    # variable) does not leak onto the plain-Win32 targets above/below.
    if(MSVC AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.25)
      add_subdirectory(mfc)
    endif()

    # DuiLib (external dependency): -DDUILIB_DIR=path/to/DuiLib
    if(EXISTS "${DUILIB_DIR}/DuiLib/UIlib.h" AND
       EXISTS "${DUILIB_DIR}/CMakeLists.txt")
      add_subdirectory("${DUILIB_DIR}" "${CMAKE_BINARY_DIR}/duilib-build")
      add_executable(scheda_gui_duilib WIN32 duilib/duilib_demo.cpp)
      target_link_libraries(scheda_gui_duilib PRIVATE
        scheda_gui_helpers DuiLib
        scheda_icon_rc
        "${WEBVIEW2_LIB_DIR}/WebView2LoaderStatic.lib"
        ole32)
      target_include_directories(scheda_gui_duilib PRIVATE
        "${WEBVIEW2_SDK_INCLUDE}" "${DUILIB_DIR}" "${DUILIB_DIR}/DuiLib"
        "${CMAKE_CURRENT_SOURCE_DIR}/windows_common")
      # DuiLib is built UNICODE (its CMakeLists adds the definitions);
      # the demo must match so CDuiString/_T line up across the DLL.
      target_compile_definitions(scheda_gui_duilib PRIVATE UNICODE _UNICODE)
      set_target_properties(scheda_gui_duilib PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/demos/gui/duilib")
      # Runtime assets: the designer child process, the DuiLib DLL, the
      # engine DLL and the skin folder all live next to the demo binary.
      add_custom_command(TARGET scheda_gui_duilib POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
          $<TARGET_FILE:scheda_designer> $<TARGET_FILE_DIR:scheda_gui_duilib>
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
          $<TARGET_FILE:scheda_shared> $<TARGET_FILE_DIR:scheda_gui_duilib>
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
          $<TARGET_FILE:DuiLib> $<TARGET_FILE_DIR:scheda_gui_duilib>
        COMMAND ${CMAKE_COMMAND} -E copy_directory
          ${CMAKE_CURRENT_SOURCE_DIR}/duilib/skin
          $<TARGET_FILE_DIR:scheda_gui_duilib>/skin
        COMMENT "Deploying designer/DuiLib/skin next to scheda_gui_duilib")
    else()
      message(STATUS "scheda_gui_duilib: -DDUILIB_DIR not set, skipped")
    endif()
  else()
    message(STATUS "Windows GUI demos: WebView2 SDK not found, skipped "
                   "(install NuGet package Microsoft.Web.WebView2 and pass "
                   "-DWEBVIEW2_SDK=...)")
  endif()
endif()

# ── Web demos (Vue 3 / React 18; no node build step) ───────────────
# A thin C++ server (web/web_demo_server.cpp) serves each demo's static
# page plus GET /api/preview (the same engine pipeline as the desktop
# demos); the designer iframe is served by scheda_designer, started
# through scheda_gui_helpers like the desktop demos. The framework
# runtime files are vendored by hand (see the per-demo README); a demo
# builds only when its runtime files are present.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/web/vue/vue.global.prod.js")
  add_executable(scheda_web_vue web/web_main.cpp web/web_demo_server.cpp)
  target_link_libraries(scheda_web_vue PRIVATE scheda_gui_helpers scheda_net)
  target_compile_definitions(scheda_web_vue PRIVATE
    SCHEDA_WEB_DEMO_PORT=8081
    SCHEDA_WEB_DEMO_DIR="${CMAKE_CURRENT_SOURCE_DIR}/web/vue")
  set_target_properties(scheda_web_vue PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/demos/gui/web_vue")
else()
  message(STATUS "scheda_web_vue: web/vue/vue.global.prod.js missing, "
                 "skipped (see demos/gui/web/vue/README.md)")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/web/react/react.production.min.js" AND
   EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/web/react/react-dom.production.min.js")
  add_executable(scheda_web_react web/web_main.cpp web/web_demo_server.cpp)
  target_link_libraries(scheda_web_react PRIVATE scheda_gui_helpers scheda_net)
  target_compile_definitions(scheda_web_react PRIVATE
    SCHEDA_WEB_DEMO_PORT=8082
    SCHEDA_WEB_DEMO_DIR="${CMAKE_CURRENT_SOURCE_DIR}/web/react")
  set_target_properties(scheda_web_react PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/demos/gui/web_react")
else()
  message(STATUS "scheda_web_react: web/react react UMD files missing, "
                 "skipped (see demos/gui/web/react/README.md)")
endif()

# The web demo servers spawn scheda_designer.exe from their own directory
# on Windows (scheda_gui::start_designer uses a binary-relative path).
if(WIN32)
  foreach(_t scheda_web_vue scheda_web_react)
    if(TARGET ${_t})
      add_custom_command(TARGET ${_t} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
          $<TARGET_FILE:scheda_designer> $<TARGET_FILE_DIR:${_t}>
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
          $<TARGET_FILE:scheda_shared> $<TARGET_FILE_DIR:${_t}>
        COMMENT "Deploying scheda_designer.exe + scheda.dll next to ${_t}")
    endif()
  endforeach()
endif()

# FastCGI adapter (nginx/apache deployment, php-fpm style): a standalone
# FastCGI server whose SCRIPT_FILENAME contract maps URL paths to template
# files and answers with the engine's single-page preview documents
# (?page=, X-Scheda-Page/X-Scheda-Pages headers). The protocol layer is
# self-contained in web/fcgi/fcgi_io.cpp (no third-party dependency).
# UNIX only: the sibling data scan and the path check use opendir/realpath
# and the deployment targets are nginx/apache. See web/fcgi/README.md.
if(UNIX)
  add_executable(scheda_web_fcgi web/fcgi/fcgi_demo_server.cpp
                                  web/fcgi/fcgi_io.cpp)
  target_link_libraries(scheda_web_fcgi PRIVATE scheda scheda_net)
  set_target_properties(scheda_web_fcgi PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/demos/gui/web_fcgi")
else()
  message(STATUS "scheda_web_fcgi: skipped (UNIX only: nginx/apache "
                 "deployment, see demos/gui/web/fcgi/README.md)")
endif()
