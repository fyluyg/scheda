# Plugin system: protocol header + host loader (core), example plugins
# (examples) and the closed-source advanced plugin (advanced).
#
# Publishing boundary: core and
# examples ship with the open-source engine; the advanced directory is
# an add-on that is simply absent from a published source tree. The
# EXISTS guard below keeps the root build working either way - a
# published tree drops the directory and the option has no effect.

option(SCHEDA_PLUGINS "Build the plugin framework (core + examples)" ON)
if(SCHEDA_PLUGINS)
  add_subdirectory(core)
  add_subdirectory(examples)

  option(SCHEDA_PLUGIN_ADVANCED
         "Build the advanced plugin (closed-source add-on)" ON)
  if(SCHEDA_PLUGIN_ADVANCED AND
     EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/advanced/CMakeLists.txt)
    add_subdirectory(advanced)
  endif()
endif()
