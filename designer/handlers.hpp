//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        handlers.hpp
/// \brief       JSON API endpoints of the designer server.
///
///              Each handler maps one HTTP endpoint to engine calls.
///              All mutable server state is aggregated in server_state;
///              one instance is owned by serve() and passed to every
///              handler by reference (no globals).
///
/// \version     v0.7.0
/// \author      fylu
/// \date        2026-12-18
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-13 | 0.1.0 | fylu | Split from main.cpp (designer server refactor)
/// 2026-12-13 | 0.2.0 | fylu | /api/load endpoint (XML template upload)
/// 2026-12-14 | 0.3.0 | fylu | server_state struct replaces global state
/// 2026-12-16 | 0.4.0 | fylu | plugin fields (--plugin: loaded plugin + asset dir)
/// 2026-12-17 | 0.5.0 | fylu | plugin -> plugins vector (--plugins /
///                            --plugin-dir load several plugins)
/// 2026-12-18 | 0.6.0 | fylu | handle_print: native OS print channel
///                            (POST /api/print)
/// 2026-12-18 | 0.7.0 | fylu | handle_preview_html: engine-rendered
///                            interactive preview of the current model
///                            (GET /api/preview_html)
//********************************************************************
#ifndef SCHEDA_DESIGNER_HANDLERS_HPP
#define SCHEDA_DESIGNER_HANDLERS_HPP

#include <atomic>
#include <map>
#include <string>
#include <vector>

#include "scheda.h"

namespace scheda_plugin {
struct plugin; ///< forward: plugin core loader (avoid the include here)
}

namespace scheda_designer {

/// All mutable state of one running designer server. serve() creates one
/// instance (shared with stop()) and hands it to every handler by
/// reference, so nothing is kept in file/global scope.
struct server_state
{
    sc_report_t report = nullptr; ///< the live model (engine authority)
    std::map<std::string, std::string> data_sources; ///< named JSON data-source texts
    std::string main_source = "rows"; ///< source bound to unnamed $D{} fields
    std::string out_dir;             ///< save/export output directory
    std::vector<std::string> lib_scripts; ///< shared function library (functions.json)
    std::atomic<bool> stop{false};   ///< set by stop() to end the serve loop
    /// Loaded plugins (--plugin/--plugins/--plugin-dir; empty = none),
    /// in load order. Registered on the report at startup; their
    /// assets_dir entries back the /assets route (first match wins).
    std::vector<scheda_plugin::plugin *> plugins;
    std::string plugin_args;  ///< --plugin argument string (single plugin only)
};

/// GET /api/model (without data) or GET /api/data (with the named sources).
std::string handle_get_model(bool with_data, server_state &st);

/// POST /api/model: replace the whole model (undo/redo, New).
std::string handle_replace_model(const std::string &body, server_state &st);

/// POST /api/op: one atomic edit operation (addBand/addItem/placeItem/
/// setProp/setGeometry/remove/moveItem/setPageSize/connection+query
/// editing).
std::string handle_op(const std::string &body, server_state &st);

/// POST /api/render: bind the JSON data sources and render the preview.
std::string handle_render(const std::string &body, server_state &st);

/// POST /api/load: load an XML template (replaces the whole model) and
/// restore the data sources saved next to it.
std::string handle_load(const std::string &body, server_state &st);

/// POST /api/save: persist report.xml + model.json + data files.
std::string handle_save(const std::string &body, server_state &st);

/// POST /api/export: render and export PDF/SVG/PNG (base64 in JSON).
std::string handle_export(const std::string &body, server_state &st);

/// POST /api/export-raw: render and return the export bytes directly
/// (no JSON wrapper, for the browser print channel). Returns true and
/// fills `payload` on success; false and fills `error_json` (a regular
/// JSON envelope) on failure.
bool handle_export_raw(const std::string &body, server_state &st,
                       std::string &payload, std::string &error_json);

/// POST /api/print: native print channel - render and spool the whole
/// report through the OS print dialog (Windows: GDI print DC, every
/// page, no browser header/footer; POSIX: sc_report_print / CUPS).
/// Returns {"ok":true}, {"ok":false,"canceled":true} or json_error.
std::string handle_print(const std::string &body, server_state &st);

/// GET /api/preview_html: render the current model to the engine's
/// interactive preview HTML document (toolbar + pages, one file). The
/// GUI demos' Preview toggle navigates here so the preview shows the
/// loaded template and its Print button reaches POST /api/print
/// same-origin. json_error on failure (e.g. no template loaded yet).
std::string handle_preview_html(server_state &st);

/// GET /api/functions: the shared script library (persisted as
/// functions.json next to the saved report).
std::string handle_get_functions(server_state &st);

/// POST /api/functions: replace the whole library ({"scripts":[...]}) or
/// edit one block ({"index":n,"text":"..."}, 1-based, size+1 appends);
/// persists to functions.json and re-registers the render script prefix.
std::string handle_set_functions(const std::string &body, server_state &st);

/// Load the shared library from st.out_dir/functions.json (called once at
/// server start, after out_dir is known). Missing file = empty library.
void load_library(server_state &st);

} // namespace scheda_designer

#endif // SCHEDA_DESIGNER_HANDLERS_HPP
