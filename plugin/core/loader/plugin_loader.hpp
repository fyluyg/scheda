/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        plugin_loader.hpp
/// \brief       Host-side plugin loading (dlopen/dlsym wrapper).
///
///              Shared by every host that wants `--plugin` support
///              (viewer, designer, plugin_demo): load the .so, resolve
///              the protocol entry points, register the plugin on each
///              report instance before render/export, and serve the
///              plugin's assets_dir under the host's `/assets` route.
///
/// \version     v1.2.0
/// \author      fylu
/// \date        2026-12-16
//********************************************************************
#ifndef SCHEDA_PLUGIN_LOADER_HPP_
#define SCHEDA_PLUGIN_LOADER_HPP_

#include <string>
#include <vector>

#include "scheda_plugin.h"

namespace scheda_plugin
{

/// A loaded plugin shared object with its resolved protocol surface.
struct plugin
{
    void *handle = nullptr;   ///< dlopen handle (opaque)
    /// Mandatory register entry point.
    int (*register_fn)(sc_report_t, const char *) = nullptr;
    /// Optional info block (NULL when the .so exports no info symbol).
    const scheda_plugin_info_t *info = nullptr;
    /// Optional teardown entry point (NULL when the .so exports none).
    int (*unregister_fn)(void) = nullptr;
    std::string path;         ///< .so path as given to load()
    /// Normalized assets directory ("" = no assets): an absolute path
    /// (relative assets_dir values are resolved against the .so dir).
    std::string assets_dir;
};

/// dlopen `so_path` and resolve the protocol entry points. Returns NULL
/// and fills `err` on failure (missing file, not a plugin .so, ...).
plugin *load(const char *so_path, std::string &err);

/// Invoke the plugin's register entry point on `report` with `args`
/// (NULL = none). Returns the plugin's own return code (SC_OK on a
/// clean registration; a negative code is the plugin refusing to load).
int apply(plugin *p, sc_report_t report, const char *args);

/// Invoke the plugin's optional unregister entry point (when present),
/// dlclose and free the plugin (NULL is a no-op).
void unload(plugin *&p);

/// List the plugin shared objects in `dir` (*.so on POSIX, *.dll on
/// Windows), sorted by name so hosts load them in a deterministic order.
/// Returns 0 and fills `out` (full paths; empty on an empty directory)
/// when `dir` opens successfully, non-zero otherwise. Backs the
/// --plugin-dir option of the viewer/designer hosts.
int list_shared_libraries(const char *dir, std::vector<std::string> &out);

} // namespace scheda_plugin

#endif /* SCHEDA_PLUGIN_LOADER_HPP_ */
