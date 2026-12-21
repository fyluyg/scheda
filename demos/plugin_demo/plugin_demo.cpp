/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        plugin_demo.cpp
/// \brief       Minimal plugin host demonstration (published): loads a
///              plugin .so through the core loader, registers it on
///              every report and either
///              - serves a preview (no --out): the rendered document on
///                `/` and the plugin's assets_dir on `/assets` (the URLs
///                the plugin injects into the document), or
///              - exports HTML (--out): the plugin's html_processor runs
///                on the export too and deploys its assets next to the
///                document (whole-directory delivery).
///
///              This is the smallest host showing the full protocol
///              round trip (load -> register -> rewrite -> serve/export);
///              production hosts (viewer/designer) add paging, the
///              parameter panel and data-source management on top.
///
/// Usage:
///   scheda_plugin_demo --plugin <plugin.so> --template <tpl.xml|dir>
///                      [--port N] [--out <out_dir>]
///
/// \version     v0.1.1
/// \author      fylu
/// \date        2026-12-16
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-16 | 0.1.0 | fylu | Initial version
/// 2026-12-18 | 0.1.1 | fylu | percent_decode / mime_of / traversal guard /
///              static file responder folded into common/net/http_io;
///              sibling JSON scan folded into common/demo/template_data.hpp
//********************************************************************
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iterator>
#include <string>
#include <vector>

#include "scheda.h"
#include "scheda_plugin.h"
#include "plugin_loader.hpp"
#include "demo/template_data.hpp"
#include "net/http_io.hpp"
#include "net/http_server.hpp"
#include "net/net_sock.hpp"
#include "plat/plat_util.hpp"

namespace fs = std::filesystem;

// ── Render pipeline (the core of every host) ─────────────────────────

/// Sibling *.json files become data sources named by their stem (the
/// sample templates keep their data next to the template). The scan
/// lives in common/demo/template_data.hpp.
static void bind_sibling_json(sc_report_t r, const std::string &tpl)
{
    for (const std::string &file : scheda::demo::sibling_files(tpl, ".json"))
    {
        const std::string name = scheda::demo::basename_stem(file);
        if (sc_report_add_datasource_json_file(r, name.c_str(),
                                               file.c_str()) == SC_OK)
            std::printf("  data  = %s <- %s\n", name.c_str(), file.c_str());
    }
}

/// Load a template, register the plugin, bind sibling data, render.
/// Returns the report (caller closes) or NULL with `err` filled.
static sc_report_t render_one(scheda_plugin::plugin *plug,
                              const std::string &tpl, std::string &err)
{
    sc_report_t r = sc_report_open();
    if (r == nullptr)
    {
        err = "sc_report_open failed";
        return nullptr;
    }
    // The plugin installs its html_processor / script engine / element
    // aliases / XML extension here, BEFORE the template loads: the
    // aliases and the extension callback must be present while the XML
    // is parsed, otherwise an aliased tag (a plugin's authoring tag)
    // falls through to the neutral plugin_item placeholder
    // instead of its built-in kind.
    if (plug != nullptr)
        scheda_plugin::apply(plug, r, nullptr);
    int rc = sc_report_load_file(r, tpl.c_str());
    if (rc != SC_OK)
    {
        err = sc_report_last_error(r);
        sc_report_close(r);
        return nullptr;
    }
    bind_sibling_json(r, tpl);
    rc = sc_report_render(r);
    if (rc != SC_OK)
    {
        err = sc_report_last_error(r);
        sc_report_close(r);
        return nullptr;
    }
    return r;
}

/// Templates to process: the single file, or every *.xml in the dir.
static std::vector<std::string> collect_templates(const std::string &in)
{
    std::vector<std::string> out;
    if (fs::is_directory(in))
    {
        for (const auto &e : fs::directory_iterator(in))
            if (e.path().extension() == ".xml")
                out.push_back(e.path().string());
        std::sort(out.begin(), out.end());
    }
    else
    {
        out.push_back(in);
    }
    return out;
}

// ── Modes ────────────────────────────────────────────────────────────

/// HTML export: the plugin's html_processor runs on the export and
/// deploys the vendored assets next to the document.
static int export_mode(scheda_plugin::plugin *plug,
                       const std::string &tpl, const std::string &out_dir)
{
    std::printf("== %s ==\n", tpl.c_str());
    std::string err;
    sc_report_t r = render_one(plug, tpl, err);
    if (r == nullptr)
    {
        std::printf("  render failed: %s\n", err.c_str());
        return 1;
    }
    fs::create_directories(out_dir);
    const std::string html = out_dir + "/report.html";
    const int rc = sc_report_export_html(r, html.c_str());
    std::printf("  export_html = %d (%s)\n", rc, html.c_str());
    sc_report_close(r);
    return rc == SC_OK ? 0 : 1;
}

/// Preview server: `/` serves the first template's rendered document,
/// `/assets/` serves the plugin asset directory (path traversal
/// refused). Minimal on purpose - keep-alive, params, paging etc. are
/// host features, not protocol features.
static int preview_mode(scheda_plugin::plugin *plug,
                        const std::vector<std::string> &templates,
                        std::uint16_t port)
{
    std::string err;
    std::string doc;
    for (const std::string &tpl : templates)
    {
        sc_report_t r = render_one(plug, tpl, err);
        if (r == nullptr)
        {
            std::printf("render failed: %s\n", err.c_str());
            continue;
        }
        const char *html = sc_report_render_preview_html_string(r);
        if (html != nullptr)
            doc = html; // first renderable template
        sc_report_close(r);
        if (!doc.empty())
            break;
    }
    if (doc.empty())
    {
        std::printf("no template rendered\n");
        return 1;
    }

    const int fd = scheda::net::bind_server("127.0.0.1", port);
    if (fd < 0)
    {
        std::printf("bind failed (port %u)\n", port);
        return 1;
    }
    std::printf("preview: http://127.0.0.1:%u/ (Ctrl-C to stop)\n", port);

    const auto handle = [&](int c)
    {
        scheda::net::http_request req;
        if (!scheda::net::read_request(c, req))
        {
            scheda::net::close_fd(c);
            return;
        }
        const std::string path = req.path;
        if (path == "/" || path == "/index.html")
        {
            scheda::net::send_response(c, 200, "OK",
                                       "text/html; charset=utf-8", doc);
            scheda::net::close_fd(c);
            return;
        }
        if (path.rfind("/assets/", 0) == 0 && plug != nullptr &&
            !plug->assets_dir.empty())
        {
            const std::string rel = scheda::net::percent_decode(path.substr(8));
            if (scheda::net::safe_rel_path(rel) &&
                scheda::net::try_send_file(
                    c, scheda::plat::join(plug->assets_dir, rel)))
                return;
        }
        scheda::net::send_response(c, 404, "Not Found", "text/plain",
                                   "not found");
        scheda::net::close_fd(c);
    };
    scheda::net::serve_loop(fd, nullptr, handle);
    return 0;
}

// ── Main ─────────────────────────────────────────────────────────────

static void usage()
{
    std::printf(
        "usage: scheda_plugin_demo --plugin <plugin.so> "
        "--template <tpl.xml|dir> [--port N] [--out <out_dir>]\n");
}

int main(int argc, char **argv)
{
    std::string plugin_so;
    std::string template_in;
    std::string out_dir;
    std::uint16_t port = 8080;

    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        if (a == "--plugin" && i + 1 < argc)
            plugin_so = argv[++i];
        else if (a == "--template" && i + 1 < argc)
            template_in = argv[++i];
        else if (a == "--out" && i + 1 < argc)
            out_dir = argv[++i];
        else if (a == "--port" && i + 1 < argc)
            port = static_cast<std::uint16_t>(std::atoi(argv[++i]));
        else
        {
            usage();
            return 2;
        }
    }
    if (template_in.empty())
    {
        usage();
        return 2;
    }

    std::string err;
    scheda_plugin::plugin *plug =
        plugin_so.empty() ? nullptr : scheda_plugin::load(plugin_so.c_str(), err);
    if (plugin_so.empty() == false && plug == nullptr)
    {
        std::printf("plugin load failed: %s\n", err.c_str());
        return 1;
    }
    if (plug != nullptr && plug->info != nullptr)
        std::printf("plugin  = %s (%s)\n", plug->info->name,
                    plugin_so.c_str());

    const std::vector<std::string> templates =
        collect_templates(template_in);
    if (templates.empty())
    {
        std::printf("no templates in %s\n", template_in.c_str());
        scheda_plugin::unload(plug);
        return 1;
    }

    int rc = 0;
    if (!out_dir.empty())
    {
        for (const std::string &tpl : templates)
            rc |= export_mode(plug, tpl, out_dir);
    }
    else
    {
        rc = preview_mode(plug, templates, port);
    }

    scheda_plugin::unload(plug);
    return rc;
}
