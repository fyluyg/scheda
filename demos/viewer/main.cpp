//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        main.cpp
/// \brief       Report viewer/previewer built on the public C ABI.
///
///              Loads one template (or every `.xml` inside a directory),
///              auto-registers sibling `.json`/`.csv` files as data
///              sources when present and, when built with SQLite support,
///              binds sibling `.db` files to the template's declared
///              datasource (matching table name, or the only table). It
///              sets a default `title` variable and renders every
///              template with the engine. It then starts a temporary
///              HTTP server and opens the interactive preview HTML (page
///              navigation + zoom toolbar) in the default browser.
///              Previews are served one page at a time (the report stays
///              open, ?page= requests render a single-page document), so
///              memory stays O(one page) even for hundreds of pages.
///              `--export` keeps the legacy file export mode.
///
///              Usage: scheda_viewer <template.xml | directory> [options]
///                     (options may also precede the target)
///                --export [out_dir]  export SVG/HTML/PDF instead of preview
///                --port <n>          preview port (default 8899, auto
///                                    increments when busy)
///                --no-browser        serve without opening a browser
///                --plugin <so> [args]
///                                    load a plugin (scheda_plugin.h) and
///                                    register it on every report; its
///                                    assets_dir is served at /assets
///                --plugins <so> ...  load several plugins (space-separated,
///                                    put last on the command line)
///                --plugin-dir <dir>  load every *.so in <dir> (sorted by
///                                    name; non-plugin files are skipped)
///
/// \version     v0.8.3
/// \author      fylu
/// \date        2026-12-12
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-12 | 0.1.0 | fylu | Initial version (file export only)
/// 2026-12-12 | 0.2.0 | fylu | Interactive browser preview via temporary HTTP server; --export keeps legacy export
/// 2026-12-15 | 0.3.0 | fylu | HTTP I/O + accept loop from common/net (scheda::net, shared with designer)
/// 2026-12-15 | 0.4.0 | fylu | Auto-register sibling *.db SQLite files (SCHEDA_WITH_SQLITE builds)
/// 2026-12-16 | 0.5.0 | fylu | --plugin loading (plugin core loader) + /assets route serving the plugin asset directory
/// 2026-12-16 | 0.6.0 | fylu | Paged previews: rendered reports stay open, ?page= serves a single-page document (sc_report_render_preview_html_page) — O(one page) memory instead of one giant inlined HTML document
/// 2026-12-16 | 0.7.0 | fylu | WYSIWYG export: POST /export (preview Export button) bakes the live container state (schedaState) into the exports via sc_report_set_export_param("advanced.state"), + /dl/ download route
/// 2026-12-17 | 0.8.0 | fylu | Multiple plugins (--plugins list, --plugin-dir scan); /assets tries each plugin's assets_dir in load order
/// 2026-12-18 | 0.8.1 | fylu | Platform branches folded into
///              common/plat/plat_util.hpp (stat probes, path join,
///              open_browser)
/// 2026-12-18 | 0.8.2 | fylu | percent_decode / mime / traversal guard /
///              static file responder folded into common/net/http_io;
///              bare dirname_of calls qualified (plat::)
/// 2026-12-18 | 0.8.3 | fylu | Sibling data-file discovery (stem JSON,
///              datasource JSON, dir scans) folded into
///              common/demo/template_data.hpp
//********************************************************************
#include "scheda.h"

#include "demo/dir_util.hpp"
#include "demo/template_data.hpp"
#include "net/http_io.hpp"
#include "net/http_server.hpp"
#include "net/net_sock.hpp"
#include "plat/plat_util.hpp"
#include "plugin_loader.hpp"

#ifdef SCHEDA_WITH_SQLITE
#include <sqlite3.h>
#endif

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

// Portable opendir/readdir (FindFirstFileA on Windows, <dirent.h> on
// POSIX) - shared with samples/common_main.cpp.
#include "demo/dirent_shim.hpp"

namespace
{

typedef struct viewer_context_s
{
    /* ─── Plugin state (--plugin/--plugins/--plugin-dir, shared by
           every render below) ─────────────────────────────────────── */

    /// The loaded plugins in load order (empty = none). Each one is
    /// applied to every report in prepare_and_render; their assets_dir
    /// entries back the /assets route (first match wins).
    std::vector<scheda_plugin::plugin *> plugins;
    std::string plugin_args = ""; ///< optional --plugin argument string

} viewer_context_t;

static viewer_context_t *viewer_context()
{
    static viewer_context_t ctx;

    return &ctx;
}

std::string stem_of(const std::string &path)
{
    // Shared with the other hosts (common/demo/template_data.hpp).
    return scheda::demo::basename_stem(path);
}

/// Directory part of `path`, "" when it has none (plat::dirname_of
/// returns "." there; the drill resolution below wants empty).
std::string dir_of(const std::string &path)
{
    const std::string d = scheda::plat::dirname_of(path);
    return d == "." ? std::string() : d;
}

/// Legacy sibling JSON / datasource JSON / dir scans moved to
/// common/demo/template_data.hpp (scheda::demo::stem_json_path /
/// json_path_for_datasource / sibling_files).

#ifdef SCHEDA_WITH_SQLITE
/// User table names inside `db` (read-only open; sqlite_* system tables
/// skipped). Returns false when the database cannot be opened or has no
/// user tables.
bool db_tables(const std::string &db, std::vector<std::string> &out)
{
    sqlite3 *h = nullptr;
    if (sqlite3_open_v2(db.c_str(), &h, SQLITE_OPEN_READONLY, nullptr) !=
        SQLITE_OK)
    {
        if (h != nullptr)
            sqlite3_close(h);
        return false;
    }
    sqlite3_stmt *st = nullptr;
    const char *sql = "SELECT name FROM sqlite_master WHERE type='table' "
                        "AND name NOT LIKE 'sqlite_%' ORDER BY name";
    if (sqlite3_prepare_v2(h, sql, -1, &st, nullptr) != SQLITE_OK)
    {
        sqlite3_close(h);
        return false;
    }
    while (sqlite3_step(st) == SQLITE_ROW)
    {
        const unsigned char *name = sqlite3_column_text(st, 0);
        if (name != nullptr)
            out.emplace_back(reinterpret_cast<const char *>(name));
    }
    sqlite3_finalize(st);
    sqlite3_close(h);
    return !out.empty();
}
#endif // SCHEDA_WITH_SQLITE

void collect_xml(const std::string &dir, std::vector<std::string> &out)
{
    DIR *d = opendir(dir.c_str());
    if (d == nullptr)
        return;
    struct dirent *e;
    while ((e = readdir(d)) != nullptr)
    {
        const std::string name = e->d_name;
        if (name == "." || name == "..")
            continue;
        const std::string full = scheda::plat::join(dir, name);
        scheda::plat::stat_t st;
        if (scheda::plat::file_stat(full.c_str(), &st) != 0)
            continue;
        if (scheda::plat::isdir(st))
        {
            collect_xml(full, out);
        }
        else
        {
            const std::string ext = ".xml";
            if (name.size() > ext.size() &&
                name.compare(name.size() - ext.size(), ext.size(), ext) == 0)
                out.push_back(full);
        }
    }
    closedir(d);
}

/// Directory part of `path` relative to `root` ("" when at the root).
std::string rel_dir_of(const std::string &root, const std::string &path)
{
    std::string rel = path;
    if (rel.size() >= root.size() && rel.compare(0, root.size(), root) == 0)
        rel = rel.substr(root.size());
    while (!rel.empty() && (rel[0] == '/' || rel[0] == '\\'))
        rel.erase(0, 1);
    const std::string d = scheda::plat::dirname_of(rel);
    return d == "." ? std::string() : d;
}

/// One rendered template. The report stays open after a successful
/// render: preview pages are generated on demand as single-page
/// documents, so the in-memory HTML never exceeds one page. The index
/// render owns the report and closes it at shutdown (temporary
/// per-request renders are closed by their route right after sending).
struct tpl_entry
{
    std::string path;             ///< template file path (shown in the index)
    sc_report_t report = nullptr; ///< open, rendered report (or null)
    std::string error;            ///< render error description (empty on success)
    int pages = 0;
    int param_count = 0; ///< <Parameter> declarations (plan F panel)
};

/// Bind every sibling JSON as a datasource named by its file stem
/// (samples name data files after the datasource, e.g. orders.json /
/// items.json for a SubDetail template); the primary datasource is
/// always bound under its own name afterwards, covering the legacy
/// `<template stem>.json` layout (a single JSON named like the
/// template). A missing file is fine: the template may source data from
/// a database instead. Shared by the preview pipeline and the parameter
/// panel (list parameters read their options from the bound sources).
void bind_sibling_data(sc_report_t r, const std::string &tpl)
{
    const char *ds = sc_report_datasource_name(r);
    const std::vector<std::string> jsons =
        scheda::demo::sibling_files(tpl, ".json");
    const std::vector<std::string> csvs =
        scheda::demo::sibling_files(tpl, ".csv");
    const std::string primary =
        ds != nullptr ? scheda::demo::json_path_for_datasource(tpl, ds)
                      : std::string();
    for (const std::string &json : jsons)
    {
        const std::string name = stem_of(json);
        // Bound under the primary name below, skip the stem-name double
        // bind for that same file.
        if (ds != nullptr && json == primary && name == ds)
            continue;
        const int brc = sc_report_add_datasource_json_file(r, name.c_str(),
                                                            json.c_str());
        if (brc == SC_OK)
            std::printf("  data  = %s <- %s\n", name.c_str(), json.c_str());
    }
    if (ds != nullptr && scheda::plat::is_file(primary))
    {
        const int rc = sc_report_add_datasource_json_file(r, ds,
                                                            primary.c_str());
        if (rc == SC_OK)
            std::printf("  data  = %s <- %s\n", ds, primary.c_str());
        else
            std::printf("  data  = skip (%s)\n", sc_report_last_error(r));
    }
    for (const std::string &csv : csvs)
    {
        const std::string name = stem_of(csv);
        // The first record holds the column names (RFC 4180 convention).
        const int rc = sc_report_add_datasource_csv_file(r, name.c_str(),
                                                            csv.c_str(), 1);
        if (rc == SC_OK)
            std::printf("  data  = %s <- %s\n", name.c_str(), csv.c_str());
    }
#ifdef SCHEDA_WITH_SQLITE
    // SQLite databases: bind the template's declared datasource to the
    // matching table (or the only user table) of each sibling *.db. A
    // sibling JSON bound under the same name takes precedence.
    for (const std::string &db : scheda::demo::sibling_files(tpl, ".db"))
    {
        if (ds != nullptr && scheda::plat::is_file(primary))
            break;
        std::vector<std::string> tables;
        if (!db_tables(db, tables))
            continue;
        std::string table;
        if (ds != nullptr)
        {
            for (const std::string &t : tables)
            {
                if (t == ds)
                {
                    table = t;
                    break;
                }
            }
        }
        if (table.empty() && tables.size() == 1)
            table = tables[0];
        if (table.empty())
        {
            std::printf("  data  = skip (%s: no matching table)\n",
                        db.c_str());
            continue;
        }
        const std::string name = ds != nullptr ? ds : stem_of(db);
        const std::string sql = "SELECT * FROM \"" + table + "\"";
        const int rc = sc_report_add_datasource_sqlite_file(
            r, name.c_str(), db.c_str(), sql.c_str());
        if (rc == SC_OK)
            std::printf("  data  = %s <- %s (table \"%s\")\n", name.c_str(),
                        db.c_str(), table.c_str());
    }
#endif // SCHEDA_WITH_SQLITE
}

/// Shared pipeline for both consumers below: open → register the plugin
/// → load → attach the sibling JSON datasources (when the template
/// declares one) → set the title variable → apply the parameter values
/// (plan F, may be null) → render. Prints the per-step log; returns the
/// open report on success (caller closes it), nullptr on failure with
/// the error captured in `error`.
sc_report_t prepare_and_render(
    const std::string &tpl, int &pages, std::string &error,
    const std::map<std::string, std::string> *params = nullptr,
    int *param_count = nullptr)
{
    error.clear();

    sc_report_t r = sc_report_open();
    if (r == nullptr)
    {
        std::printf("  open: failed\n");
        error = "sc_report_open failed";
        return nullptr;
    }

    viewer_context_t *ctx = viewer_context();

    // Register the plugins on this report BEFORE the template loads:
    // their element aliases and the XML extension must be installed while
    // the XML is parsed — loaded afterwards, an aliased tag falls
    // through to the neutral plugin_item placeholder instead of its
    // built-in kind. The argument string belongs to --plugin's plugin
    // (the first loaded).
    for (std::size_t i = 0; i < ctx->plugins.size(); ++i)
    {
        const char *args = i == 0 && !ctx->plugin_args.empty()
                               ? ctx->plugin_args.c_str()
                               : nullptr;
        const int prc = scheda_plugin::apply(ctx->plugins[i], r, args);
        std::printf("  plugin = %d (%s)\n", prc,
                    ctx->plugins[i]->info != nullptr
                        ? ctx->plugins[i]->info->name
                        : "plugin");
    }

    int rc = sc_report_load_file(r, tpl.c_str());
    std::printf("  load = %d (%s)\n", rc, sc_report_last_error(r));
    if (rc != SC_OK)
    {
        error = sc_report_last_error(r);
        sc_report_close(r);
        return nullptr;
    }

    // Reported even when the render below fails, so the preview route can
    // still show the parameter panel for templates with required params.
    if (param_count != nullptr)
        *param_count = sc_report_parameter_count(r);

    bind_sibling_data(r, tpl);

    sc_report_set_variable(r, "title", stem_of(tpl).c_str());
    if (params != nullptr)
    {
        for (const auto &kv : *params)
            sc_report_set_parameter(r, kv.first.c_str(), kv.second.c_str());
    }

    rc = sc_report_render(r);
    std::printf("  render = %d, pages = %d (%s)\n", rc,
                sc_report_page_count(r), sc_report_last_error(r));
    if (rc != SC_OK)
    {
        error = sc_report_last_error(r);
        sc_report_close(r);
        return nullptr;
    }

    pages = sc_report_page_count(r);
    return r;
}

/// Load + render one template, keeping the rendered report open so pages
/// can be served one at a time (single-page preview documents). The
/// caller owns the report and must close it (the index entries at
/// shutdown, per-request renders right after the response). `params`
/// carries the viewer-supplied parameter values (plan F); null renders
/// with the template defaults only.
tpl_entry render_preview(const std::string &tpl,
                            const std::map<std::string, std::string> *params =
                                nullptr)
{
    tpl_entry e;
    e.path = tpl;

    int pages = 0;
    sc_report_t r =
        prepare_and_render(tpl, pages, e.error, params, &e.param_count);
    if (r == nullptr)
        return e;

    e.pages = pages;
    e.report = r;
    return e;
}

/// Serve one page (1-based `page`) of the open report as a single-page
/// interactive preview document; closes the connection.
// (error_page is defined below with the other HTML builders)
std::string error_page(const std::string &title, const std::string &message);

void send_preview_page(int c, sc_report_t r, int page)
{
    const char *html = sc_report_render_preview_html_page(r, page - 1);
    if (html == nullptr)
        scheda::net::send_response(c, 500, "Render Error",
                                    "text/html; charset=utf-8",
                                    error_page("preview page failed",
                                                sc_report_last_error(r)));
    else
        scheda::net::send_response(c, 200, "OK",
                                    "text/html; charset=utf-8", html);
}

/// Export the four formats of an already rendered report into `out_dir`
/// (created if needed). The report stays open: the caller owns it and
/// closes it. The plugin's before_export hook runs per format and reads
/// any "advanced.state" export param set by the caller (see /export).
int export_report(sc_report_t r, const std::string &tpl,
                    const std::string &out_dir)
{
    if (!scheda::demo::ensure_dir(out_dir))
    {
        std::printf("  mkdir %s: failed\n", out_dir.c_str());
        return 1;
    }

    int rc = sc_report_export_svg(r, out_dir.c_str(), stem_of(tpl).c_str());
    std::printf("  export_svg = %d\n", rc);

    const std::string png =
        scheda::plat::join(out_dir, stem_of(tpl) + "_1.png");
    rc = sc_report_export_png(r, out_dir.c_str(), 96,
                                stem_of(tpl).c_str());
    std::printf("  export_png = %d (%s)\n", rc, png.c_str());

    const std::string html = scheda::plat::join(out_dir, "report.html");
    rc = sc_report_export_html(r, html.c_str());
    std::printf("  export_html = %d (%s)\n", rc, html.c_str());

    const std::string pdf = scheda::plat::join(out_dir, "report.pdf");
    rc = sc_report_export_pdf(r, pdf.c_str());
    std::printf("  export_pdf = %d (%s)\n", rc, pdf.c_str());

    return 0;
}

int export_one(const std::string &tpl, const std::string &out_dir)
{
    std::printf("== %s ==\n", tpl.c_str());

    int pages = 0;
    std::string error;
    sc_report_t r = prepare_and_render(tpl, pages, error);
    if (r == nullptr)
        return 1;

    const int rc = export_report(r, tpl, out_dir);
    sc_report_close(r);
    return rc;
}

/* ─── HTML escaping for the generated pages ──────────────────────── */

std::string escape_html(const std::string &s)
{
    std::string out;
    out.reserve(s.size());
    for (char c : s)
    {
        switch (c)
        {
        case '&':
            out += "&amp;";
            break;
        case '<':
            out += "&lt;";
            break;
        case '>':
            out += "&gt;";
            break;
        default:
            out.push_back(c);
            break;
        }
    }
    return out;
}

/// Directory index listing every rendered template.
std::string build_index(const std::vector<tpl_entry> &tpls)
{
    std::string out =
        "<!DOCTYPE html>\n<html><head><meta charset=\"utf-8\">\n"
        "<title>scheda viewer</title>\n<style>\n"
        "*{box-sizing:border-box;}\n"
        "body{font-family:system-ui,sans-serif;margin:0;color:#1f2937;"
        "background:linear-gradient(160deg,#eef2f7 0%,#e3e9f2 100%);"
        "min-height:100vh;}\n"
        ".wrap{max-width:760px;margin:0 auto;padding:48px 24px 64px;}\n"
        "header{display:flex;align-items:center;gap:14px;margin-bottom:6px;}\n"
        ".logo{width:40px;height:40px;border-radius:10px;flex:0 0 auto;"
        "background:linear-gradient(135deg,#2563eb,#1e40af);color:#fff;"
        "display:flex;align-items:center;justify-content:center;"
        "font-weight:700;font-size:19px;box-shadow:0 4px 10px rgba(37,99,235,.35);}\n"
        "h1{font-size:22px;font-weight:650;margin:0;letter-spacing:.2px;}\n"
        ".sub{color:#64748b;font-size:13px;margin:2px 0 0 54px;}\n"
        "ul{list-style:none;padding:0;margin:26px 0 0;display:flex;"
        "flex-direction:column;gap:10px;}\n"
        "li{margin:0;}\n"
        "a{display:flex;align-items:center;gap:12px;padding:14px 18px;"
        "background:#fff;color:#1d4ed8;text-decoration:none;border-radius:12px;"
        "box-shadow:0 1px 3px rgba(15,23,42,.08),0 1px 2px rgba(15,23,42,.04);"
        "transition:transform .12s ease,box-shadow .12s ease;border:1px solid "
        "#e5eaf1;}\n"
        "a:hover{transform:translateY(-1px);box-shadow:0 6px 16px "
        "rgba(37,99,235,.16);border-color:#bfdbfe;}\n"
        "a .name{font-weight:550;font-size:15px;word-break:break-all;}\n"
        ".meta{margin-left:auto;flex:0 0 auto;font-size:12px;font-weight:550;"
        "color:#475569;background:#f1f5f9;border:1px solid #e2e8f0;"
        "border-radius:999px;padding:4px 12px;}\n"
        ".meta.err{color:#b91c1c;background:#fef2f2;border-color:#fecaca;}\n"
        "</style></head><body>\n"
        "<div class=\"wrap\">\n"
        "<header><div class=\"logo\">S</div><h1>scheda viewer</h1></header>\n"
        "<p class=\"sub\">report templates \u2014 click one to open its "
        "interactive preview</p>\n<ul>\n";
    for (std::size_t i = 0; i < tpls.size(); ++i)
    {
        out += "<li><a href=\"/p/";
        out += std::to_string(i);
        out += "\"><span class=\"name\">";
        out += escape_html(tpls[i].path);
        out += "</span>";
        if (tpls[i].error.empty())
        {
            out += "<span class=\"meta\">";
            out += std::to_string(tpls[i].pages);
            out += " page(s)</span>";
        }
        else
        {
            out += "<span class=\"meta err\">render failed</span>";
        }
        out += "</a></li>\n";
    }
    out += "</ul>\n</div>\n</body></html>\n";
    return out;
}

std::string error_page(const std::string &title, const std::string &message)
{
    return "<!DOCTYPE html>\n<html><head><meta charset=\"utf-8\"><title>" +
            escape_html(title) +
            "</title><style>"
            "*{box-sizing:border-box;}"
            "body{font-family:system-ui,sans-serif;margin:0;color:#1f2937;"
            "background:linear-gradient(160deg,#eef2f7 0%,#e3e9f2 100%);"
            "min-height:100vh;display:flex;align-items:center;"
            "justify-content:center;padding:24px;}"
            ".card{max-width:620px;width:100%;background:#fff;border-radius:14px;"
            "padding:28px 30px;box-shadow:0 10px 30px rgba(15,23,42,.12);"
            "border:1px solid #e5eaf1;}"
            "h1{font-size:19px;font-weight:650;margin:0 0 14px;color:#b91c1c;"
            "display:flex;align-items:center;gap:10px;}"
            "h1::before{content:'!';width:26px;height:26px;border-radius:50%;"
            "background:#fee2e2;color:#b91c1c;font-size:15px;font-weight:700;"
            "display:inline-flex;align-items:center;justify-content:center;}"
            "pre{color:#475569;white-space:pre-wrap;font-family:ui-monospace,"
            "monospace;font-size:13px;line-height:1.6;background:#f8fafc;"
            "border:1px solid #e2e8f0;border-radius:8px;padding:14px;margin:0 0 18px;}"
            "a{display:inline-block;padding:8px 18px;background:#2563eb;color:#fff;"
            "text-decoration:none;border-radius:8px;font-size:14px;font-weight:550;"
            "transition:background .12s;}"
            "a:hover{background:#1d4ed8;}"
            "</style></head><body><div class=\"card\"><h1>" +
            escape_html(title) +
            "</h1><pre>" +
            escape_html(message) +
            "</pre><p style=\"margin:0;\"><a href=\"/\">Back to index</a></p>"
            "</div></body></html>\n";
}

/// Parameter panel (plan F): a small HTML form listing the template's
/// parameters, prefilled with their defaults. `list` parameters backed by
/// a registered data source render as a dropdown of the source's first
/// column; submitting GETs the same route with the values as query params.
std::string parameter_panel(const std::string &route, const std::string &tpl)
{
    sc_report_t r = sc_report_open();
    if (r == nullptr)
        return error_page("Parameter panel", "sc_report_open failed");
    if (sc_report_load_file(r, tpl.c_str()) != SC_OK)
    {
        const std::string err = sc_report_last_error(r);
        sc_report_close(r);
        return error_page("Parameter panel", err);
    }
    // List options come from the sibling JSON data sources.
    bind_sibling_data(r, tpl);

    std::string out =
        "<!DOCTYPE html>\n<html><head><meta charset=\"utf-8\">\n"
        "<title>Report parameters</title>\n<style>\n"
        "*{box-sizing:border-box;}\n"
        "body{font-family:system-ui,sans-serif;margin:0;color:#1f2937;"
        "background:linear-gradient(160deg,#eef2f7 0%,#e3e9f2 100%);"
        "min-height:100vh;display:flex;align-items:flex-start;"
        "justify-content:center;padding:56px 24px;}\n"
        "form{background:#fff;padding:26px 30px 28px;border-radius:14px;"
        "width:100%;max-width:440px;box-shadow:0 10px 30px rgba(15,23,42,.12);"
        "border:1px solid #e5eaf1;}\n"
        "h1{font-size:19px;font-weight:650;color:#1f2937;margin:0 0 4px;"
        "display:flex;align-items:center;gap:10px;}\n"
        "h1::before{content:'\u2699';width:30px;height:30px;border-radius:9px;"
        "background:linear-gradient(135deg,#2563eb,#1e40af);color:#fff;"
        "font-size:16px;display:inline-flex;align-items:center;"
        "justify-content:center;}\n"
        ".sub{color:#64748b;font-size:13px;margin:0 0 8px 40px;}\n"
        "label{display:block;margin:16px 0 5px;color:#374151;font-size:13px;"
        "font-weight:550;}\n"
        "input,select{width:100%;box-sizing:border-box;padding:9px 12px;"
        "border:1px solid #cbd5e1;border-radius:8px;font-size:14px;"
        "background:#f8fafc;color:#1f2937;transition:border-color .12s,"
        "box-shadow .12s;}\n"
        "input:focus,select:focus{outline:none;border-color:#2563eb;"
        "background:#fff;box-shadow:0 0 0 3px rgba(37,99,235,.15);}\n"
        "button{margin-top:22px;width:100%;padding:10px 20px;background:"
        "linear-gradient(135deg,#2563eb,#1d4ed8);color:#fff;border:0;"
        "border-radius:9px;font-size:14px;font-weight:600;cursor:pointer;"
        "letter-spacing:.2px;transition:box-shadow .12s,transform .12s;}\n"
        "button:hover{box-shadow:0 6px 16px rgba(37,99,235,.35);"
        "transform:translateY(-1px);}\n"
        "</style></head><body>\n<form method=\"get\" action=\"" +
        escape_html(route) +
        "\">\n<h1>Report parameters</h1>\n"
        "<p class=\"sub\">set the values, then render</p>\n";

    const int n = sc_report_parameter_count(r);
    for (int i = 0; i < n; ++i)
    {
        const char *name = nullptr;
        const char *prompt = nullptr;
        const char *type = nullptr;
        const char *def = nullptr;
        sc_report_parameter_info(r, i, &name, &prompt, &type, &def, nullptr);
        if (name == nullptr)
            continue;
        out += "<label for=\"p";
        out += std::to_string(i);
        out += "\">";
        out += escape_html((prompt != nullptr && *prompt != '\0') ? prompt
                                                                    : name);
        out += "</label>\n";
        const int opts = sc_report_list_option_count(r, name);
        if (opts >= 0)
        {
            out += "<select id=\"p";
            out += std::to_string(i);
            out += "\" name=\"";
            out += escape_html(name);
            out += "\">\n";
            for (int o = 0; o < opts; ++o)
            {
                const char *opt = sc_report_list_option(r, name, o);
                if (opt == nullptr)
                    continue;
                out += "<option value=\"";
                out += escape_html(opt);
                out += "\">";
                out += escape_html(opt);
                out += "</option>\n";
            }
            out += "</select>\n";
        }
        else
        {
            const char *input_type =
                type != nullptr && std::strcmp(type, "number") == 0 ? "number"
                : type != nullptr && std::strcmp(type, "bool") == 0 ? "checkbox"
                                                                    : "text";
            out += "<input id=\"p";
            out += std::to_string(i);
            out += "\" type=\"";
            out += input_type;
            out += "\" name=\"";
            out += escape_html(name);
            out += "\" value=\"";
            out += escape_html(def != nullptr ? def : "");
            out += "\">\n";
        }
    }
    out += "<button type=\"submit\">Render</button>\n</form>\n</body></html>\n";
    sc_report_close(r);
    return out;
}

/// Percent-decode a URL path (for static file fallback). Moved to
/// scheda::net::percent_decode; the Content-Type table to
/// scheda::net::mime_of.

/// Percent-encode a URL path (letters, digits, `-_.~/` stay literal).
std::string encode_path(const std::string &s)
{
    static const char hex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(s.size());
    for (const unsigned char c : s)
    {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
            c == '~' || c == '/')
            out += static_cast<char>(c);
        else
        {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 0xF];
        }
    }
    return out;
}

/// Form-decode one query component (application/x-www-form-urlencoded):
/// '+' means space, then percent-escapes decode — a literal plus stays
/// reachable as %2B. Paths do NOT go through this (a '+' in a file name
/// is literal there).
std::string form_decode(const std::string &s)
{
    std::string t;
    t.reserve(s.size());
    for (const char c : s)
        t.push_back(c == '+' ? ' ' : c);
    return scheda::net::percent_decode(t);
}

/// Parse a `k=v&…` query into decoded key/value pairs.
std::map<std::string, std::string> parse_query(const std::string &query)
{
    std::map<std::string, std::string> out;
    std::size_t pos = 0;
    while (pos < query.size())
    {
        const std::size_t amp = query.find('&', pos);
        const std::string pair =
            query.substr(pos, amp == std::string::npos
                                    ? std::string::npos
                                    : amp - pos);
        const std::size_t eq = pair.find('=');
        if (eq != std::string::npos)
            out[form_decode(pair.substr(0, eq))] =
                form_decode(pair.substr(eq + 1));
        if (amp == std::string::npos)
            break;
        pos = amp + 1;
    }
    return out;
}

/// Rebuild the query string minus the `report` key (values stay encoded —
/// plan F re-reads the remaining params as $P{} values).
std::string query_without_report(const std::string &query)
{
    std::string out;
    std::size_t pos = 0;
    while (pos < query.size())
    {
        const std::size_t amp = query.find('&', pos);
        const std::string pair =
            query.substr(pos, amp == std::string::npos
                                    ? std::string::npos
                                    : amp - pos);
        if (pair.compare(0, 7, "report=") != 0)
        {
            if (!out.empty())
                out += '&';
            out += pair;
        }
        if (amp == std::string::npos)
            break;
        pos = amp + 1;
    }
    return out;
}

/// Result page of the /export endpoint: lists the produced files under
/// /dl/ links (relative to `out_root`) and links back to the preview.
std::string export_result_page(const std::string &tpl,
                                const std::string &out_root)
{
    (void)out_root;
    
    const std::string stem = stem_of(tpl);
    const char *names[] = {"SVG", "PNG", "HTML", "PDF"};
    const char *files[] = {(stem + ".svg").c_str(),
                            (stem + "_1.png").c_str(),
                            "report.html", "report.pdf"};
    std::string out =
        "<!DOCTYPE html>\n<html><head><meta charset=\"utf-8\">\n"
        "<title>Export complete</title>\n<style>\n"
        "*{box-sizing:border-box;}\n"
        "body{font-family:system-ui,sans-serif;margin:0;color:#1f2937;"
        "background:linear-gradient(160deg,#eef2f7 0%,#e3e9f2 100%);"
        "min-height:100vh;display:flex;align-items:center;"
        "justify-content:center;padding:24px;}\n"
        ".card{max-width:520px;width:100%;background:#fff;border-radius:14px;"
        "padding:28px 30px;box-shadow:0 10px 30px rgba(15,23,42,.12);"
        "border:1px solid #e5eaf1;}\n"
        "h1{font-size:19px;font-weight:650;margin:0 0 6px;color:#1f2937;"
        "display:flex;align-items:center;gap:10px;}\n"
        "h1::before{content:'\u2713';width:26px;height:26px;border-radius:50%;"
        "background:#dcfce7;color:#15803d;font-size:15px;font-weight:700;"
        "display:inline-flex;align-items:center;justify-content:center;}\n"
        ".sub{color:#64748b;font-size:13px;margin:0 0 18px 36px;"
        "word-break:break-all;}\n"
        "ul{list-style:none;padding:0;margin:0 0 20px;display:flex;"
        "flex-direction:column;gap:8px;}\n"
        "li{margin:0;}\n"
        "a{display:block;padding:10px 16px;background:#f8fafc;color:#1d4ed8;"
        "text-decoration:none;border-radius:9px;border:1px solid #e2e8f0;"
        "font-size:14px;font-weight:550;transition:border-color .12s,"
        "background .12s;}\n"
        "a:hover{border-color:#bfdbfe;background:#eff6ff;}\n"
        "a.back{display:inline-block;background:#2563eb;color:#fff;"
        "border:0;padding:9px 18px;}\n"
        "a.back:hover{background:#1d4ed8;}\n"
        "</style></head><body><div class=\"card\"><h1>Export complete</h1>\n"
        "<p class=\"sub\">";
    out += escape_html(tpl);
    out += "</p>\n<ul>\n";
    for (int i = 0; i < 4; ++i)
    {
        out += "<li><a href=\"/dl/";
        out += encode_path(stem + "/" + files[i]);
        out += "\">";
        out += names[i];
        out += "</a></li>\n";
    }
    out += "</ul>\n<a class=\"back\" href=\"javascript:history.back()\">"
            "Back to preview</a>\n</div></body></html>\n";
    return out;
}

/// POST /export (the preview page's Export button): re-render the
/// template of the route in `template` (with its $P{} query values),
/// bake the live container state from `state` into the export via
/// sc_report_set_export_param(r, "advanced.state", …) and run the four
/// exports into out_root/<stem>/.
void handle_export(int c, const std::string &body,
                    const std::vector<tpl_entry> &tpls,
                    const std::string &static_root,
                    const std::string &out_root)
{
    const std::map<std::string, std::string> form = parse_query(body);
    const auto tmpl = form.find("template");
    const auto st = form.find("state");
    if (tmpl == form.end())
    {
        scheda::net::send_response(c, 400, "Bad Request",
                                    "text/plain; charset=utf-8",
                                    "missing template\n");
        scheda::net::close_fd(c);
        return;
    }

    // The route may carry the $P{} values of a parameterised preview
    // (?k=v); `page` is a paging signal, not a $P{} value.
    std::string tpath = tmpl->second;
    std::string tquery;
    const std::size_t q = tpath.find('?');
    if (q != std::string::npos)
    {
        tquery = tpath.substr(q + 1);
        tpath = tpath.substr(0, q);
    }
    std::map<std::string, std::string> params = parse_query(tquery);
    params.erase("page");

    std::string tpl;
    if (tpath.rfind("/p/", 0) == 0)
    {
        const int idx = std::atoi(tpath.c_str() + 3);
        if (idx < 0 || idx >= static_cast<int>(tpls.size()))
        {
            scheda::net::send_response(c, 404, "Not Found",
                                        "text/plain; charset=utf-8",
                                        "no such page\n");
            scheda::net::close_fd(c);
            return;
        }
        tpl = tpls[idx].path;
    }
    else if (tpath.rfind("/t/", 0) == 0 && !static_root.empty())
    {
        const std::string rel = scheda::net::percent_decode(tpath.substr(3));
        if (!scheda::net::safe_rel_path(rel))
        {
            scheda::net::send_response(c, 404, "Not Found",
                                        "text/plain; charset=utf-8",
                                        "no such template\n");
            scheda::net::close_fd(c);
            return;
        }
        tpl = scheda::plat::join(static_root, rel);
    }
    else if ((tpath == "/" || tpath == "/index.html") && tpls.size() == 1)
    {
        tpl = tpls[0].path;
    }
    else
    {
        scheda::net::send_response(c, 404, "Not Found",
                                    "text/plain; charset=utf-8",
                                    "no such template\n");
        scheda::net::close_fd(c);
        return;
    }

    int pages = 0;
    std::string error;
    sc_report_t r = prepare_and_render(tpl, pages, error,
                                        params.empty() ? nullptr : &params);
    if (r == nullptr)
    {
        scheda::net::send_response(c, 500, "Render Error",
                                    "text/html; charset=utf-8",
                                    error_page("export failed: " + tpl,
                                                error));
        scheda::net::close_fd(c);
        return;
    }

    // Bake the live container state (chart library options, 3D camera
    // poses) into the export; the plugin's before_export hook reads it
    // back.
    if (st != form.end() && !st->second.empty())
        sc_report_set_export_param(r, "advanced.state", st->second.c_str());

    const std::string out_dir =
        scheda::plat::join(out_root, stem_of(tpl));
    const int rc = export_report(r, tpl, out_dir);
    sc_report_close(r);

    if (rc != 0)
        scheda::net::send_response(
            c, 500, "Export Error", "text/html; charset=utf-8",
            error_page("export failed: " + tpl,
                        "one or more exports failed"));
    else
        scheda::net::send_response(c, 200, "OK",
                                    "text/html; charset=utf-8",
                                    export_result_page(tpl, out_root));
    scheda::net::close_fd(c);
}

/// Serve one connection: preview pages, the directory index, drill-down
/// navigation (plan E), the canonical /t/ template route, the POST
/// /export WYSIWYG endpoint, the /dl/ download route and a static file
/// fallback rooted at `static_root` (template directory).
void serve_connection(int c, const std::vector<tpl_entry> &tpls,
                        const std::string &index_html,
                        const std::string &static_root,
                        const std::string &out_root)
{
    scheda::net::http_request req;
    if (!scheda::net::read_request(c, req))
    {
        scheda::net::close_fd(c);
        return;
    }

    // POST /export: the preview page's Export button (WYSIWYG state
    // bake); any other non-GET method stays unsupported.
    if (req.method == "POST")
    {
        std::string ppath = req.path;
        const std::size_t pq = ppath.find('?');
        if (pq != std::string::npos)
            ppath = ppath.substr(0, pq);
        if (ppath == "/export")
        {
            handle_export(c, req.body, tpls, static_root, out_root);
            return;
        }
    }
    if (req.method != "GET")
    {
        scheda::net::send_response(c, 404, "Not Found",
                                    "text/plain; charset=utf-8",
                                    "not found\n");
        scheda::net::close_fd(c);
        return;
    }

    std::string path = req.path;
    std::string query;
    const std::size_t q = path.find('?');
    if (q != std::string::npos)
    {
        query = path.substr(q + 1);
        path = path.substr(0, q);
    }

    // Drill-down navigation (plan E): `?report=<template>&k=v…` redirects
    // to the canonical /t/ URL of the target, resolved relative to the
    // directory of the template that rendered the current page. The
    // redirect keeps the remaining params (injected as $P{} by plan F)
    // and strips `report`, so /t/ URLs never re-trigger a drill and
    // chains of any depth resolve against the right directory.
    if (!query.empty() && !static_root.empty())
    {
        const auto params = parse_query(query);
        const auto rep = params.find("report");
        if (rep != params.end())
        {
            std::string base;
            bool have_base = false;
            if (path == "/" || path == "/index.html")
            {
                base = tpls.size() == 1 ? dir_of(tpls[0].path)
                                        : static_root;
                have_base = true;
            }
            else if (path.rfind("/p/", 0) == 0)
            {
                const int idx = std::atoi(path.c_str() + 3);
                if (idx >= 0 && idx < static_cast<int>(tpls.size()))
                {
                    base = dir_of(tpls[idx].path);
                    have_base = true;
                }
            }
            else if (path.rfind("/t/", 0) == 0)
            {
                const std::string rel =
                    scheda::net::percent_decode(path.substr(3));
                if (scheda::net::safe_rel_path(rel))
                {
                    base = scheda::plat::join(static_root, dir_of(rel));
                    have_base = true;
                }
            }
            // Refuse traversal and targets escaping the template root.
            if (have_base && !rep->second.empty() &&
                rep->second.find("..") == std::string::npos)
            {
                const std::string resolved =
                    scheda::plat::join(base, rep->second);
                if (resolved.rfind(static_root, 0) == 0)
                {
                    std::string rel = resolved.substr(static_root.size());
                    while (!rel.empty() && rel[0] == '/')
                        rel.erase(0, 1);
                    const std::string rest = query_without_report(query);
                    std::string loc = "/t/" + encode_path(rel);
                    if (!rest.empty())
                        loc += "?" + rest;
                    std::string head = "HTTP/1.1 302 Found\r\nLocation: " +
                                        loc +
                                        "\r\nContent-Length: 0\r\n"
                                        "Connection: close\r\n\r\n";
                    scheda::net::send_all(c, head);
                    scheda::net::close_fd(c);
                    return;
                }
            }
        }
    }

    // Plan F: the remaining query params (minus `report`, which the drill
    // block above handles) are injected as $P{} values. An empty map means
    // "no parameters supplied": parameterised templates get the panel,
    // plain templates their cached preview.
    std::map<std::string, std::string> params = parse_query(query);
    params.erase("report");
    // The single-page preview toolbar pages via ?page= (1-based); it is
    // a paging signal, not a $P{} value, so strip it before injecting
    // the remaining params.
    int page = 1;
    {
        const auto pg = params.find("page");
        if (pg != params.end())
        {
            const int v = std::atoi(pg->second.c_str());
            if (v >= 1)
                page = v;
            params.erase(pg);
        }
    }
    const bool have_params = !params.empty();

    if (path == "/" || path == "/index.html")
    {
        if (tpls.size() == 1)
        {
            const tpl_entry &e = tpls[0];
            if (have_params)
            {
                // Re-render with the supplied values (drill chains and
                // panel submissions both land here). The temporary
                // report is closed right after the response.
                tpl_entry d = render_preview(e.path, &params);
                if (!d.error.empty())
                    scheda::net::send_response(c, 500, "Render Error",
                                                "text/html; charset=utf-8",
                                                error_page("render failed: " +
                                                                d.path,
                                                            d.error));
                else
                {
                    send_preview_page(c, d.report, page);
                    sc_report_close(d.report);
                    d.report = nullptr;
                }
            }
            else if (e.param_count > 0)
            {
                scheda::net::send_response(c, 200, "OK",
                                            "text/html; charset=utf-8",
                                            parameter_panel(path, e.path));
            }
            else if (!e.error.empty())
                scheda::net::send_response(
                    c, 500, "Render Error", "text/html; charset=utf-8",
                    error_page("render failed: " + e.path, e.error));
            else
                send_preview_page(c, e.report, page);
        }
        else
        {
            scheda::net::send_response(c, 200, "OK",
                                        "text/html; charset=utf-8",
                                        index_html);
        }
        scheda::net::close_fd(c);
        return;
    }

    if (path.rfind("/p/", 0) == 0)
    {
        const int idx = std::atoi(path.c_str() + 3);
        if (idx >= 0 && idx < static_cast<int>(tpls.size()))
        {
            const tpl_entry &e = tpls[idx];
            if (have_params)
            {
                // Re-render with the supplied values; the temporary
                // report is closed right after the response.
                tpl_entry d = render_preview(e.path, &params);
                if (!d.error.empty())
                    scheda::net::send_response(c, 500, "Render Error",
                                                "text/html; charset=utf-8",
                                                error_page("render failed: " +
                                                                d.path,
                                                            d.error));
                else
                {
                    send_preview_page(c, d.report, page);
                    sc_report_close(d.report);
                    d.report = nullptr;
                }
            }
            else if (e.param_count > 0)
            {
                scheda::net::send_response(c, 200, "OK",
                                            "text/html; charset=utf-8",
                                            parameter_panel(path, e.path));
            }
            else if (!e.error.empty())
                scheda::net::send_response(
                    c, 500, "Render Error", "text/html; charset=utf-8",
                    error_page("render failed: " + e.path, e.error));
            else
                send_preview_page(c, e.report, page);
        }
        else
        {
            scheda::net::send_response(c, 404, "Not Found",
                                        "text/plain; charset=utf-8",
                                        "no such page\n");
        }
        scheda::net::close_fd(c);
        return;
    }

    // Canonical drill-target route: render a template under the root by
    // its path relative to it; query params become $P{} values (plan F),
    // completing the drill parameter chain.
    if (path.rfind("/t/", 0) == 0 && !static_root.empty())
    {
        const std::string rel = scheda::net::percent_decode(path.substr(3));
        if (scheda::net::safe_rel_path(rel))
        {
            const std::string fs = scheda::plat::join(static_root, rel);
            tpl_entry e = render_preview(fs, have_params ? &params : nullptr);
            if (!e.error.empty())
                scheda::net::send_response(
                    c, 500, "Render Error", "text/html; charset=utf-8",
                    error_page("render failed: " + e.path, e.error));
            else
            {
                // Per-request render: send the page, then close.
                send_preview_page(c, e.report, page);
                sc_report_close(e.report);
                e.report = nullptr;
            }
            scheda::net::close_fd(c);
            return;
        }
    }

    // Plugin asset route: serve the loaded plugins' assets_dir under
    // /assets/ (the URLs the plugins inject into preview documents).
    // With several plugins loaded, the first directory containing the
    // file wins (identical behaviour for a single plugin).
    viewer_context_t *ctx = viewer_context();
    if (path.rfind("/assets/", 0) == 0)
    {
        const std::string rel = scheda::net::percent_decode(path.substr(8));
        if (scheda::net::safe_rel_path(rel))
        {
            for (const scheda_plugin::plugin *p : ctx->plugins)
            {
                if (p == nullptr || p->assets_dir.empty())
                    continue;
                // Reads the file, sends it and closes the socket on
                // success; the first plugin directory containing the
                // file wins.
                if (scheda::net::try_send_file(
                        c, scheda::plat::join(p->assets_dir, rel)))
                    return;
            }
        }
    }

    // Download route: files produced by the /export endpoint under
    // out_root (the export result page links here). Refuse traversal.
    if (path.rfind("/dl/", 0) == 0)
    {
        const std::string rel = scheda::net::percent_decode(path.substr(4));
        if (scheda::net::safe_rel_path(rel) &&
            scheda::net::try_send_file(c, scheda::plat::join(out_root, rel)))
            return;
    }

    // Static file fallback: serve relative files (e.g. images referenced
    // by path) from the template directory. Refuse path traversal.
    const std::string decoded = scheda::net::percent_decode(path);
    if (!static_root.empty() && scheda::net::safe_rel_path(decoded) &&
        scheda::net::try_send_file(c, scheda::plat::join(static_root, decoded)))
        return;

    scheda::net::send_response(c, 404, "Not Found",
                                "text/plain; charset=utf-8", "not found\n");
    scheda::net::close_fd(c);
}

void print_usage()
{
    std::printf(
        "usage: scheda_viewer <template.xml | directory> [options]\n"
        "  (options may also precede the target)\n"
        "  --export [out_dir]  export SVG/HTML/PDF files instead of preview\n"
        "  --port <n>          preview port (default 8899, auto increments)\n"
        "  --no-browser        serve without opening a browser\n"
        "  --plugin <so> [args]\n"
        "                      load a plugin; its assets are served at /assets\n"
        "  --plugins <so> ...  load several plugins (space-separated,\n"
        "                      put last on the command line)\n"
        "  --plugin-dir <dir>  load every *.so in <dir> (sorted by name;\n"
        "                      non-plugin files are skipped with a warning)\n");
}

} // namespace

int main(int argc, char **argv)
{
    // The positional target is the first non-option argument, wherever
    // it sits: both "scheda_viewer charts --plugin foo.dll" and
    // "scheda_viewer --plugin foo.dll charts" are accepted. The scan
    // skips the options that always consume a value (--port, --plugin,
    // --plugin-dir) and the whole --plugins list; --export's optional
    // out_dir is NOT skipped, so a bare "scheda_viewer --export out
    // charts" still takes "out" as the target.
    const char *target = nullptr;
    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        if (a == "--port" || a == "--plugin" || a == "--plugin-dir")
        {
            ++i; // skip the required value
        }
        else if (a == "--plugins")
        {
            while (i + 1 < argc && argv[i + 1][0] != '-')
                ++i;
        }
        else if (argv[i][0] != '-')
        {
            target = argv[i];
            break;
        }
    }
    if (target == nullptr)
    {
        print_usage();
        return 2;
    }

    bool export_mode = false;
    std::string out_root = "out";
    int port = 8899;
    bool open_browser_flag = true;
    std::string plugin_so;
    std::string plugin_args;
    std::vector<std::string> plugin_sos; ///< --plugins .so list
    std::string plugin_dir;              ///< --plugin-dir scan root
    viewer_context_t *ctx = viewer_context();

    // "Is this token a value I may consume?" — a value never starts
    // with '-' and never is the positional target.
    const auto is_value = [&](int idx) {
        return idx < argc && argv[idx][0] != '-' &&
               std::strcmp(argv[idx], target) != 0;
    };

    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        if (a == target)
            continue; // positional target, already resolved
        if (a == "--export")
        {
            export_mode = true;
            if (is_value(i + 1))
                out_root = argv[++i];
        }
        else if (a == "--port" && i + 1 < argc)
        {
            port = std::atoi(argv[++i]);
        }
        else if (a == "--no-browser")
        {
            open_browser_flag = false;
        }
        else if (a == "--plugin" && i + 1 < argc)
        {
            plugin_so = argv[++i];
            // Optional argument string (one token) for the plugin.
            if (is_value(i + 1))
                plugin_args = argv[++i];
        }
        else if (a == "--plugins")
        {
            // Space-separated .so list: consume every following token
            // that is not an option (so put it last on the command line).
            while (is_value(i + 1))
                plugin_sos.push_back(argv[++i]);
            if (plugin_sos.empty())
            {
                std::fprintf(stderr,
                             "--plugins needs at least one plugin .so\n");
                return 2;
            }
        }
        else if (a == "--plugin-dir" && i + 1 < argc)
        {
            plugin_dir = argv[++i];
        }
        else if (a.size() > 2 && a[0] == '-' && a[1] == '-')
        {
            print_usage();
            return 2;
        }
        else
        {
            // Legacy positional [out_dir]: implies export mode.
            export_mode = true;
            out_root = a;
        }
    }

    // Load the plugins before anything is rendered or exported; their
    // registration applies to every report the viewer creates below.
    // Explicit paths (--plugin, --plugins) fail hard; files discovered
    // in a --plugin-dir may be non-plugin shared objects and are
    // skipped with a warning.
    const auto unload_all = [&ctx]() {
        for (scheda_plugin::plugin *p : ctx->plugins)
            scheda_plugin::unload(p);
        ctx->plugins.clear();
    };
    const auto load_one = [&ctx](const std::string &so) -> bool {
        std::string err;
        scheda_plugin::plugin *p = scheda_plugin::load(so.c_str(), err);
        if (p == nullptr)
        {
            std::fprintf(stderr, "plugin load failed: %s\n", err.c_str());
            return false;
        }
        ctx->plugins.push_back(p);
        std::printf("plugin: %s (assets: %s)\n",
                    p->info != nullptr ? p->info->name : so.c_str(),
                    p->assets_dir.empty() ? "none"
                                          : p->assets_dir.c_str());
        return true;
    };
    if (!plugin_so.empty() && !load_one(plugin_so))
    {
        unload_all();
        return 1;
    }
    for (const std::string &so : plugin_sos)
    {
        if (!load_one(so))
        {
            unload_all();
            return 1;
        }
    }
    if (!plugin_dir.empty())
    {
        std::vector<std::string> dir_sos;
        if (scheda_plugin::list_shared_libraries(plugin_dir.c_str(),
                                                 dir_sos) != 0)
        {
            std::fprintf(stderr, "plugin dir not readable: %s\n",
                         plugin_dir.c_str());
            unload_all();
            return 1;
        }
        for (const std::string &so : dir_sos)
        {
            std::string err;
            scheda_plugin::plugin *p = scheda_plugin::load(so.c_str(), err);
            if (p == nullptr)
            {
                std::fprintf(stderr, "plugin skipped: %s (%s)\n",
                             so.c_str(), err.c_str());
                continue;
            }
            ctx->plugins.push_back(p);
            std::printf("plugin: %s (assets: %s)\n",
                        p->info != nullptr ? p->info->name : so.c_str(),
                        p->assets_dir.empty() ? "none"
                                              : p->assets_dir.c_str());
        }
    }
    ctx->plugin_args = plugin_args;

    /* ─── Export mode (legacy behaviour) ──────────────────────────── */
    if (export_mode)
    {
        if (scheda::plat::dir_exists(target))
        {
            std::vector<std::string> templates;
            collect_xml(target, templates);
            std::sort(templates.begin(), templates.end());
            if (templates.empty())
            {
                std::printf("no .xml templates under %s\n", target);
                unload_all();
                return 1;
            }
            int fails = 0;
            for (const std::string &tpl : templates)
            {
                const std::string rel_dir = rel_dir_of(target, tpl);
                const std::string out =
                    rel_dir.empty() ? std::string(out_root)
                                    : scheda::plat::join(out_root, rel_dir);
                fails += export_one(tpl, out);
            }
            std::printf("done: %zu templates, %d failed\n", templates.size(),
                        fails);
            unload_all();
            return fails != 0 ? 1 : 0;
        }

        const std::string out = scheda::plat::join(out_root, stem_of(target));
        const int rc = export_one(target, out);
        unload_all();
        return rc;
    }

    /* ─── Interactive preview mode ────────────────────────────────── */
    std::vector<tpl_entry> tpls;
    std::string static_root = scheda::plat::dirname_of(target);

    if (scheda::plat::dir_exists(target))
    {
        std::vector<std::string> xmls;
        collect_xml(target, xmls);
        std::sort(xmls.begin(), xmls.end());
        if (xmls.empty())
        {
            std::printf("no .xml templates under %s\n", target);
            unload_all();
            return 1;
        }
        static_root = target;
        for (const std::string &tpl : xmls)
        {
            std::printf("== %s ==\n", tpl.c_str());
            tpls.push_back(render_preview(tpl));
        }
    }
    else
    {
        std::printf("== %s ==\n", target);
        tpls.push_back(render_preview(target));
    }

    const std::string index_html = build_index(tpls);

    int listen_fd = -1;
    int bound_port = 0;
    for (int attempt = 0; attempt < 20; ++attempt)
    {
        const int p = port + attempt;
        listen_fd = scheda::net::bind_server(nullptr,
                                             static_cast<std::uint16_t>(p));
        if (listen_fd >= 0)
        {
            bound_port = p;
            break;
        }
    }
    if (listen_fd < 0)
    {
        std::fprintf(stderr, "no free port in %d..%d\n", port, port + 19);
        return 1;
    }

    const std::string url = "http://127.0.0.1:" + std::to_string(bound_port);
    std::printf("preview server: %s (Ctrl+C to stop)\n", url.c_str());
    std::fflush(stdout);
    if (open_browser_flag)
        scheda::plat::open_browser(url + "/");

    scheda::net::serve_loop(listen_fd, nullptr,
                            [&](int c)
                            {
                                serve_connection(c, tpls, index_html,
                                                 static_root, out_root);
                            });
    // Index reports stayed open for paged previews; close them all.
    for (tpl_entry &e : tpls)
    {
        if (e.report != nullptr)
        {
            sc_report_close(e.report);
            e.report = nullptr;
        }
    }
    unload_all();
    return 0;
}
