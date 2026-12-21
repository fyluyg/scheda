//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        designer_lib.hpp
/// \brief       Embeddable scheda designer server.
///
///              The designer HTTP server (designer SPA + JSON API, see
///              main.cpp) exposed as a library so GUI applications can run
///              it on a background thread and point an embedded web view at
///              http://127.0.0.1:<port>/. The command-line tool
///              (scheda_designer) is a thin wrapper over serve().
///
/// \version     v0.3.0
/// \author      fylu
/// \date        2026-12-13
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-13 | 0.1.0 | fylu | Initial version
/// 2026-12-16 | 0.2.0 | fylu | plugin_so/plugin_args parameters (--plugin)
/// 2026-12-17 | 0.3.0 | fylu | plugin_dir/plugin_sos parameters
///                            (--plugin-dir, --plugins)
//********************************************************************
#ifndef SCHEDA_DESIGNER_LIB_HPP
#define SCHEDA_DESIGNER_LIB_HPP

#include <cstdint>

namespace scheda_designer {

/// Serve the designer SPA + JSON API on `host`:`port`, writing exports to
/// `out_dir`. `host` defaults to "127.0.0.1" (loopback only); pass
/// "0.0.0.0" explicitly to expose the server on the local network.
/// Plugins (null/empty = none) are loaded before the server starts and
/// registered on the report; each plugin's assets_dir is served at
/// /assets (first match wins). The load order is: `plugin_so`, then the
/// `plugin_sos` array, then the shared objects found in `plugin_dir`
/// (sorted by name). `plugin_args` is the optional argument string for
/// `plugin_so` only; the other plugins register with none.
/// `plugin_sos` is a NULL-terminated array of paths (pass a
/// std::vector<const char*>/<string> + nullptr). A plugin that fails to
/// load from `plugin_so`/`plugin_sos` aborts serve() with non-zero;
/// files from `plugin_dir` that fail to load are skipped with a warning
/// (the directory may contain non-plugin .so files).
/// Blocking: run it on any thread. Returns 0 when asked to stop via
/// stop(), non-zero if the socket could not be opened or `host` is not a
/// valid IPv4 address.
int serve(std::uint16_t port, const char *out_dir,
          const char *host = "127.0.0.1",
          const char *plugin_so = nullptr,
          const char *plugin_args = nullptr,
          const char *plugin_dir = nullptr,
          const char *const *plugin_sos = nullptr);

/// Ask a running serve() loop to exit. Thread-safe; serve() returns within
/// about half a second. Does nothing when no serve() is running.
void stop();

} // namespace scheda_designer

#endif // SCHEDA_DESIGNER_LIB_HPP
