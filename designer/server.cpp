//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        server.cpp
/// \brief       scheda_designer::serve() - designer HTTP server loop.
///
///              Creates the server_state shared with handlers.cpp and
///              stop(), then runs the shared accept loop (common/net,
///              500 ms poll wakeups so stop() ends it without a new
///              connection); each request is parsed by scheda::net and
///              routed to an API handler or the static SPA asset
///              resolver.
///
/// \version     v0.9.1
/// \author      fylu
/// \date        2026-12-18
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-17 | 0.8.0 | fylu | Multiple plugins (--plugins list,
///                            --plugin-dir scan); /assets tries each
///                            plugin's assets_dir in load order
/// 2026-12-18 | 0.8.1 | fylu | percent_decode / mime / traversal guard /
///                            path join folded into common (net/http_io,
///                            plat/plat_util)
/// 2026-12-18 | 0.9.0 | fylu | POST /api/print route (native OS print
///                            channel, see handle_print)
/// 2026-12-18 | 0.9.1 | fylu | GET /api/preview_html route: engine-
///                            rendered interactive preview of the current
///                            model (GUI demos' Preview toggle)
//********************************************************************
#include "designer/designer_lib.hpp"

#include "designer/designer_assets.hpp"
#include "designer/handlers.hpp"
#include "designer/api_util.hpp"
#include "net/http_io.hpp"
#include "net/http_server.hpp"
#include "net/net_sock.hpp"
#include "plat/plat_util.hpp"
#include "plugin_loader.hpp"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>

namespace {

/// The state of the running serve() loop (nullptr when idle), held as a
/// shared_ptr so stop() can safely set the stop flag even when serve()
/// returns concurrently; active_guard clears it on every exit path.
std::shared_ptr<scheda_designer::server_state> g_active;

/// Clears g_active when serve() returns (errors included) so a late
/// stop() is a no-op instead of touching a destroyed instance.
struct active_guard
{
    ~active_guard()
    {
        std::atomic_store(&g_active,
                          std::shared_ptr<scheda_designer::server_state>{});
    }
};

/// Dispatch one request; fills `status`/`reason`/`type`/`body`.
void route(const scheda::net::http_request &req,
           scheda_designer::server_state &st, int &status,
           const char *&reason, std::string &type, std::string &body)
{
    if (req.method == "GET" && req.path == "/api/schema")
    {
        const char *s = sc_report_model_schema(st.report);
        body = s != nullptr ? s : scheda_designer::json_error(
                                      sc_report_last_error(st.report));
        return;
    }
    if (req.method == "GET" && req.path == "/api/model")
    {
        body = scheda_designer::handle_get_model(false, st);
        return;
    }
    if (req.method == "GET" && req.path == "/api/data")
    {
        body = scheda_designer::handle_get_model(true, st);
        return;
    }
    if (req.method == "POST" && req.path == "/api/model")
    {
        body = scheda_designer::handle_replace_model(req.body, st);
        return;
    }
    if (req.method == "POST" && req.path == "/api/op")
    {
        body = scheda_designer::handle_op(req.body, st);
        return;
    }
    if (req.method == "POST" && req.path == "/api/render")
    {
        body = scheda_designer::handle_render(req.body, st);
        return;
    }
    if (req.method == "POST" && req.path == "/api/save")
    {
        body = scheda_designer::handle_save(req.body, st);
        return;
    }
    if (req.method == "POST" && req.path == "/api/load")
    {
        body = scheda_designer::handle_load(req.body, st);
        return;
    }
    if (req.method == "POST" && req.path == "/api/export")
    {
        body = scheda_designer::handle_export(req.body, st);
        return;
    }
    if (req.method == "POST" && req.path == "/api/print")
    {
        // Native print channel: the OS print dialog, every engine page
        // (no browser header/footer, no browser page-count surprises).
        body = scheda_designer::handle_print(req.body, st);
        return;
    }
    if (req.method == "GET" && req.path == "/api/preview_html")
    {
        // Engine-rendered interactive preview document of the current
        // model (GUI demos' Preview toggle). Same-origin, so its Print
        // button POSTs /api/print above (native OS print dialog).
        body = scheda_designer::handle_preview_html(st);
        type = "text/html; charset=utf-8";
        return;
    }
    if (req.method == "POST" && req.path == "/api/export-raw")
    {
        // Browser print channel: raw bytes straight back, no JSON.
        std::string error_json;
        if (scheda_designer::handle_export_raw(req.body, st, body,
                                               error_json))
        {
            type = "application/pdf";
            return;
        }
        body = error_json;
        return;
    }
    if (req.method == "GET" && req.path == "/api/functions")
    {
        body = scheda_designer::handle_get_functions(st);
        return;
    }
    if (req.method == "POST" && req.path == "/api/functions")
    {
        body = scheda_designer::handle_set_functions(req.body, st);
        return;
    }
    // Plugin asset route: serve the loaded plugins' assets_dir under
    // /assets/ (the URLs the plugins inject into preview documents).
    // With several plugins loaded, the first directory containing the
    // file wins (identical behaviour for a single plugin).
    if (req.method == "GET" && req.path.rfind("/assets/", 0) == 0)
    {
        const std::string rel =
            scheda::net::percent_decode(req.path.substr(8));
        if (scheda::net::safe_rel_path(rel))
        {
            for (const scheda_plugin::plugin *p : st.plugins)
            {
                if (p == nullptr || p->assets_dir.empty())
                    continue;
                const std::string fs = scheda::plat::join(p->assets_dir, rel);
                if (scheda::plat::read_file(fs, body))
                {
                    type = scheda::net::mime_of(fs);
                    return;
                }
            }
        }
    }
    // Static SPA assets (disk designer/web/ first, embedded fallback).
    if (req.method == "GET" &&
        scheda_designer::lookup_asset(req.path, body, type))
        return;
    status = 404;
    reason = "Not Found";
    type = "text/plain; charset=utf-8";
    body = "not found\n";
}

} // namespace

int scheda_designer::serve(std::uint16_t port, const char *out_dir,
                           const char *host, const char *plugin_so,
                           const char *plugin_args, const char *plugin_dir,
                           const char *const *plugin_sos)
{
    // One state instance per run: handlers get it by reference and
    // stop() finds it through g_active. The guard clears the slot when
    // this function returns (every error path included).
    auto st = std::make_shared<server_state>();
    st->out_dir = out_dir != nullptr ? out_dir : "";
    st->plugin_args = plugin_args != nullptr ? plugin_args : "";
    std::atomic_store(&g_active, st);
    active_guard guard;

    // Unload everything loaded so far (every early-exit path below).
    const auto unload_all = [&st]() {
        for (scheda_plugin::plugin *p : st->plugins)
            scheda_plugin::unload(p);
        st->plugins.clear();
    };

    // Load the plugins before the report exists; they register on the
    // report right after sc_report_open below. Explicit paths (--plugin,
    // --plugins) fail hard; files discovered in a --plugin-dir may be
    // non-plugin shared objects and are skipped with a warning.
    const auto load_one = [&st](const std::string &so) -> bool {
        std::string err;
        scheda_plugin::plugin *p = scheda_plugin::load(so.c_str(), err);
        if (p == nullptr)
        {
            std::fprintf(stderr, "plugin load failed: %s\n", err.c_str());
            return false;
        }
        st->plugins.push_back(p);
        std::printf("plugin: %s (assets: %s)\n",
                    p->info != nullptr ? p->info->name : so.c_str(),
                    p->assets_dir.empty() ? "none"
                                          : p->assets_dir.c_str());
        return true;
    };
    if (plugin_so != nullptr && *plugin_so != '\0')
    {
        if (!load_one(plugin_so))
        {
            unload_all();
            return 1;
        }
    }
    if (plugin_sos != nullptr)
    {
        for (const char *const *it = plugin_sos; *it != nullptr; ++it)
        {
            if (!load_one(*it))
            {
                unload_all();
                return 1;
            }
        }
    }
    if (plugin_dir != nullptr && *plugin_dir != '\0')
    {
        std::vector<std::string> dir_sos;
        if (scheda_plugin::list_shared_libraries(plugin_dir, dir_sos) != 0)
        {
            std::fprintf(stderr, "plugin dir not readable: %s\n", plugin_dir);
            unload_all();
            return 1;
        }
        for (const std::string &so : dir_sos)
        {
            std::string err;
            scheda_plugin::plugin *p =
                scheda_plugin::load(so.c_str(), err);
            if (p == nullptr)
            {
                std::fprintf(stderr, "plugin skipped: %s (%s)\n",
                             so.c_str(), err.c_str());
                continue;
            }
            st->plugins.push_back(p);
            std::printf("plugin: %s (assets: %s)\n",
                        p->info != nullptr ? p->info->name : so.c_str(),
                        p->assets_dir.empty() ? "none"
                                              : p->assets_dir.c_str());
        }
    }

    st->report = sc_report_open();
    if (st->report == nullptr)
    {
        std::fprintf(stderr, "sc_report_open failed\n");
        unload_all();
        return 1;
    }

    // Register the plugins on the live report before any preview/export
    // is produced (each plugin installs its callbacks here). The
    // argument string belongs to --plugin's plugin (the first loaded).
    for (std::size_t i = 0; i < st->plugins.size(); ++i)
    {
        const char *args =
            i == 0 && !st->plugin_args.empty() ? st->plugin_args.c_str()
                                               : nullptr;
        const int prc = scheda_plugin::apply(st->plugins[i], st->report,
                                             args);
        std::printf("  plugin = %d\n", prc);
    }

    // Restore the shared script library (functions.json next to the
    // saved report) and register it as the render script prefix, so
    // library functions work in every report preview and export.
    scheda_designer::load_library(*st);

    // Loopback by default (the bind address is only overridden through
    // serve()'s `host` parameter): the API can edit models, save files and
    // export, so it must not be reachable from the LAN unless asked for.
    const int fd = scheda::net::bind_server(host, port);
    if (fd < 0)
    {
        sc_report_close(st->report);
        st->report = nullptr;
        unload_all();
        return 1;
    }

    // Port 0 asks the kernel for an ephemeral port: print the one that
    // was actually bound, not the request value. The address is the one
    // serve() actually bound (`host`), not a hard-coded loopback.
    const std::uint16_t bound = scheda::net::bound_port(fd);
    const std::string bound_host =
        host != nullptr && *host != '\0' ? host : "127.0.0.1";
    const std::string url = "http://" + bound_host + ":" +
        std::to_string(bound != 0u ? bound : port) + "/";
    std::printf("scheda designer listening on %s\n", url.c_str());
    std::printf("output dir: %s\n", st->out_dir.c_str());
    if (scheda_designer::find_web_root().empty())
    {
#ifdef SCHEDA_DESIGNER_EMBED_WEB
        std::printf("no designer/web on disk - serving embedded assets\n");
#else
        std::fprintf(stderr,
                     "WARNING: built with SCHEDA_DESIGNER_EMBED_WEB=OFF and no "
                     "designer/web directory found; the SPA will not load\n");
#endif
    }
    std::fflush(stdout);

    scheda::net::serve_loop(fd, &st->stop, [&st](int c) {
        scheda::net::http_request req;
        if (!scheda::net::read_request(c, req))
        {
            scheda::net::close_fd(c);
            return;
        }

        std::string body;
        int status = 200;
        const char *reason = "OK";
        std::string type = "application/json; charset=utf-8";
        route(req, *st, status, reason, type, body);

        const auto oi = req.headers.find("origin");
        const char *origin =
            oi != req.headers.end() ? oi->second.c_str() : nullptr;
        scheda::net::send_response(c, status, reason, type.c_str(), body,
                                   origin);
        scheda::net::close_fd(c);
    });

    sc_report_close(st->report);
    unload_all();
    scheda::net::close_fd(fd);
    return 0;
}

void scheda_designer::stop()
{
    // Hold a shared_ptr so the state outlives this call even if serve()
    // returns concurrently; when no serve() is running this is a no-op.
    auto st = std::atomic_load(&g_active);
    if (st != nullptr)
        st->stop = true;
}
