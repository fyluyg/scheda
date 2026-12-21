# hello_plugin: the minimal example plugin (protocol self-check).
#
# Builds a shared library that only includes scheda.h / scheda_plugin.h.
# On POSIX it does NOT link the engine - the host supplies every engine
# symbol. On MSVC a DLL cannot leave symbols unresolved, so the plugin
# imports the engine from scheda.dll (the same module the host loads).
# Symbols other than the two protocol entry points are hidden.

add_library(scheda_plugin_hello SHARED hello_plugin.cpp)
if(MSVC)
  target_link_libraries(scheda_plugin_hello PRIVATE scheda_shared)
endif()
target_include_directories(scheda_plugin_hello PRIVATE
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/plugin/core/include)
set_target_properties(scheda_plugin_hello PROPERTIES
  C_VISIBILITY_PRESET hidden
  CXX_VISIBILITY_PRESET hidden
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugin/examples")
