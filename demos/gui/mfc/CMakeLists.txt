# MFC demo: an MFC frame hosting WebView2 for the designer + preview.
#
# CMAKE_MFC_FLAG is a directory variable (NOT a target property): the
# Visual Studio generator reads it per target at generate time. It lives
# in this subdirectory's own scope so the Win32 / DuiLib demos in the
# parent directory stay plain-Win32 targets.

set(CMAKE_MFC_FLAG 2) # Use MFC in a Shared DLL

add_executable(scheda_gui_mfc WIN32
  mfc_demo.cpp mfc_demo.rc resource.h)
target_link_libraries(scheda_gui_mfc PRIVATE
  scheda_gui_helpers
  scheda_icon_rc
  "${WEBVIEW2_LIB_DIR}/WebView2LoaderStatic.lib"
  ole32)
target_include_directories(scheda_gui_mfc PRIVATE
  "${WEBVIEW2_SDK_INCLUDE}" "${CMAKE_CURRENT_SOURCE_DIR}"
  "${CMAKE_CURRENT_SOURCE_DIR}/../windows_common")
# _AFXDLL: shared-DLL MFC (CMAKE_MFC_FLAG 2) links the CRT dynamically
# (/MD) and must match the MFC runtime model.
target_compile_definitions(scheda_gui_mfc PRIVATE
  UNICODE _UNICODE _AFXDLL)
set_target_properties(scheda_gui_mfc PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/demos/gui/mfc")
# The demo spawns scheda_designer.exe from its own directory
# (scheda_gui::start_designer uses a binary-relative path); scheda.dll
# (engine) must sit alongside as the helpers import it.
add_custom_command(TARGET scheda_gui_mfc POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
    $<TARGET_FILE:scheda_designer> $<TARGET_FILE_DIR:scheda_gui_mfc>
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
    $<TARGET_FILE:scheda_shared> $<TARGET_FILE_DIR:scheda_gui_mfc>
  COMMENT "Deploying scheda_designer.exe + scheda.dll next to scheda_gui_mfc")
