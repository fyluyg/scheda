# Plugin core framework: the protocol header (include/scheda_plugin.h)
# and the host-side loader (loader/) shared by viewer/designer/
# plugin_demo. Header-only consumers just add the include directory;
# hosts with --plugin support link scheda_plugin_loader.

add_library(scheda_plugin_loader STATIC loader/plugin_loader.cpp)
# Hosts consume the protocol header (include/) and the loader wrapper
# (loader/); the protocol header alone is installed for plugin authors.
target_include_directories(scheda_plugin_loader PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/include
  ${CMAKE_CURRENT_SOURCE_DIR}/loader)
# The engine header only (sc_result_t codes / sc_report_t); the loader
# does not link the engine - hosts pass it the reports they own.
target_include_directories(scheda_plugin_loader PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  # Header-only platform shims (plat/plat_util.hpp).
  ${CMAKE_SOURCE_DIR}/common)
target_link_libraries(scheda_plugin_loader PUBLIC ${CMAKE_DL_LIBS})

# Install the protocol header so third-party plugin authors can build
# against the published engine without the full source tree.
include(GNUInstallDirs)
install(FILES include/scheda_plugin.h
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
