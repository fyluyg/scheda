//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        fcgi_demo_server.cpp
/// \brief       FastCGI adapter: the engine's paged preview behind
///              nginx/apache (php-fpm style).
///
///              A standalone FastCGI server that turns template files
///              into paged report endpoints. The web server forwards
///              matching URLs as FastCGI requests whose SCRIPT_FILENAME
///              is the template path (mapped by the web server, never
///              taken from the client). The adapter loads the template,
///              binds its sibling *.json / *.csv data files (the same
///              convention as the viewer), renders, and answers with
///              the single-page preview document for ?page= (1-based)
///              — the same paging contract as the viewer and the web
///              demos: X-Scheda-Page / X-Scheda-Pages headers, toolbar
///              reloads the current URL with ?page=.
///
///              Rendered reports stay open in a per-path cache, so a
///              page request costs O(one page) of memory and transfer
///              regardless of the report size. The cache is flushed by
///              a restart (no mtime hot-reload).
///
///              Usage: scheda_web_fcgi --templates <dir> [--port <n>]
///
/// \version     v0.1.2
/// \author      fylu
/// \date        2026-12-16
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-16 | 0.1.0 | fylu | Initial version
/// 2026-12-18 | 0.1.1 | fylu | stat probe folded into
///                            common/plat/plat_util.hpp
/// 2026-12-21 | 0.1.2 | fylu | include net/net_sock.hpp (close_fd)
//********************************************************************
#include "fcgi_io.hpp"

#include "scheda.h"

#include "net/http_server.hpp"
#include "net/net_sock.hpp"

#include "plat/plat_util.hpp"

#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <dirent.h>
#include <map>
#include <string>
#include <vector>

namespace scheda_gui
{
namespace web
{
namespace fcgi
{

namespace
{

/// Template root: every SCRIPT_FILENAME must resolve inside it.
std::string g_templates_dir;

/// One rendered template. The report stays open after render: page
/// requests generate single-page documents on demand, so memory never
/// exceeds one page. Entry removed on render failure.
struct tpl_entry
{
    std::string path;            ///< canonical template path (cache key)
    sc_report_t report = nullptr; ///< open, rendered report
    int pages = 0;               ///< sc_report_page_count after render
};

/// Per-path cache. The server is single-threaded (one request at a
/// time), so a plain map needs no locking.
std::map<std::string, tpl_entry> g_cache;

// ── File helpers (same semantics as the viewer's sibling scan) ─────

std::string dirname_of(const std::string &p)
{
    const std::size_t slash = p.find_last_of('/');
    return slash == std::string::npos ? std::string() : p.substr(0, slash);
}

std::string stem_of(const std::string &p)
{
    std::string base = p;
    const std::size_t slash = base.find_last_of('/');
    if (slash != std::string::npos)
        base = base.substr(slash + 1);
    const std::size_t dot = base.find_last_of('.');
    return dot == std::string::npos ? base : base.substr(0, dot);
}

bool file_exists(const std::string &p)
{
    scheda::plat::stat_t st;
    return scheda::plat::file_stat(p.c_str(), &st) == 0;
}

/// SCRIPT_FILENAME must be a real file inside g_templates_dir. Rejects
/// ".." and resolves symlinks (realpath), so a mapped URL cannot escape
/// the template root. Outputs the canonical path.
bool resolve_in_templates(const std::string &script, std::string &out)
{
    if (script.find("..") != std::string::npos)
        return false;
    char file[PATH_MAX];
    if (::realpath(script.c_str(), file) == nullptr)
        return false;
    char root[PATH_MAX];
    if (::realpath(g_templates_dir.c_str(), root) == nullptr)
        return false;
    const std::string f(file);
    const std::string r(root);
    if (f.size() <= r.size() || f.compare(0, r.size(), r) != 0 ||
        f[r.size()] != '/')
        return false;
    out = f;
    return true;
}

/// Bind the template's sibling *.json / *.csv files as data sources
/// (the viewer convention: a file is named after its datasource, the
/// primary datasource also accepts the template-stem name). Failures
/// are ignored — a template may source data elsewhere.
void bind_sibling_data(sc_report_t r, const std::string &tpl)
{
    const std::string dir = dirname_of(tpl);
    if (dir.empty())
        return;
    DIR *d = opendir(dir.c_str());
    if (d == nullptr)
        return;
    std::vector<std::string> jsons;
    std::vector<std::string> csvs;
    struct dirent *e;
    while ((e = readdir(d)) != nullptr)
    {
        const std::string name = e->d_name;
        const std::size_t len = name.size();
        if (len > 5 && name.compare(len - 5, 5, ".json") == 0)
            jsons.push_back(dir + "/" + name);
        else if (len > 4 && name.compare(len - 4, 4, ".csv") == 0)
            csvs.push_back(dir + "/" + name);
    }
    closedir(d);

    // Primary datasource: prefer <ds>.json, fall back to the legacy
    // <template stem>.json layout.
    const char *ds = sc_report_datasource_name(r);
    std::string primary;
    if (ds != nullptr)
    {
        const std::string by_ds = dir + "/" + ds + ".json";
        primary = file_exists(by_ds) ? by_ds : dir + "/" + stem_of(tpl) + ".json";
        if (!file_exists(primary))
            primary.clear();
    }

    for (const std::string &json : jsons)
    {
        const std::string name = stem_of(json);
        // Bound under the primary name below; skip the stem-name double
        // bind for that same file.
        if (ds != nullptr && json == primary && name == ds)
            continue;
        sc_report_add_datasource_json_file(r, name.c_str(), json.c_str());
    }
    if (!primary.empty())
        sc_report_add_datasource_json_file(r, ds, primary.c_str());
    for (const std::string &csv : csvs)
        sc_report_add_datasource_csv_file(r, stem_of(csv).c_str(),
                                          csv.c_str(), 1);
}

/// Open → load → bind sibling data → render. On success the report
/// stays open in `e`; on failure it is closed and the error captured.
bool load_and_render(const std::string &path, tpl_entry &e,
                     std::string &error)
{
    sc_report_t r = sc_report_open();
    if (r == nullptr)
    {
        error = "sc_report_open failed";
        return false;
    }
    if (sc_report_load_file(r, path.c_str()) != SC_OK)
    {
        error = sc_report_last_error(r);
        sc_report_close(r);
        return false;
    }
    bind_sibling_data(r, path);
    if (sc_report_render(r) != SC_OK)
    {
        error = sc_report_last_error(r);
        sc_report_close(r);
        return false;
    }
    e.path = path;
    e.report = r;
    e.pages = sc_report_page_count(r);
    return true;
}

// ── Response plumbing ──────────────────────────────────────────────

/// Send a CGI-style response (header lines + blank line + body) as
/// chunked STDOUT records and finish with END_REQUEST (appStatus 0,
/// REQUEST_COMPLETE). nginx/apache turn the header lines into HTTP
/// headers — that is how X-Scheda-Page / X-Scheda-Pages reach the
/// browser.
void send_cgi_response(int fd, std::uint16_t request_id,
                       const std::string &payload)
{
    std::size_t off = 0;
    while (off < payload.size())
    {
        const std::size_t n =
            std::min(kMaxRecordContent, payload.size() - off);
        if (!write_record(fd, kStdout, request_id, payload.substr(off, n)))
            return; // client vanished: stop streaming
        off += n;
    }
    std::string end;
    end.reserve(8);
    end.append(4, '\0');                     // appStatus = 0
    end += static_cast<char>(kRequestComplete);
    end.append(3, '\0');
    write_record(fd, kEndRequest, request_id, end);
}

/// Plain-text error page; the Status header carries the code.
void send_error(int fd, std::uint16_t request_id, const char *status,
                const std::string &message)
{
    const std::string payload =
        std::string("Status: ") + status + "\r\n"
        "Content-Type: text/plain; charset=utf-8\r\n"
        "\r\n" + message;
    send_cgi_response(fd, request_id, payload);
}

// ── Request handling ───────────────────────────────────────────────

/// One incoming request: PARAMS and STDIN have both reached their
/// terminating empty records.
struct request
{
    std::uint16_t id = 0;
    bool keep_conn = false;                  ///< BEGIN_REQUEST KEEP_CONN
    std::map<std::string, std::string> params;
    std::string body;                        ///< POST data (unused today)
    bool params_done = false;
    bool stdin_done = false;
};

/// Extract ?page= from the query string (1-based, default 1). Invalid
/// values fall back to page 1.
int page_of(const std::string &query)
{
    const std::size_t eq = query.find("page=");
    if (eq == std::string::npos)
        return 1;
    const int v = std::atoi(query.c_str() + eq + 5);
    return v >= 1 ? v : 1;
}

/// Answer one complete request: resolve the template, render the asked
/// page, stream the single-page preview document back.
void handle_request(int fd, const request &req)
{
    const auto it = req.params.find("SCRIPT_FILENAME");
    if (it == req.params.end())
    {
        send_error(fd, req.id, "400 Bad Request",
                   "SCRIPT_FILENAME missing\n");
        return;
    }

    std::string path;
    if (!resolve_in_templates(it->second, path))
    {
        send_error(fd, req.id, "404 Not Found",
                   "template not found: " + it->second + "\n");
        return;
    }

    // Per-path cache: reuse the rendered report, render the page on
    // demand. Load failures remove the entry so the next request
    // retries (e.g. after fixing the template).
    tpl_entry &e = g_cache[path];
    if (e.report == nullptr || e.path != path)
    {
        std::string error;
        if (!load_and_render(path, e, error))
        {
            g_cache.erase(path);
            send_error(fd, req.id, "500 Internal Server Error",
                       error + "\n");
            return;
        }
    }

    int page = 1;
    const auto q = req.params.find("QUERY_STRING");
    if (q != req.params.end())
        page = page_of(q->second);

    const char *html = sc_report_render_preview_html_page(e.report,
                                                          page - 1);
    if (html == nullptr)
    {
        const char *err = sc_report_last_error(e.report);
        send_error(fd, req.id, "404 Not Found",
                   std::string(err != nullptr ? err : "page out of range") +
                       "\n");
        return;
    }

    const std::string payload =
        "Status: 200 OK\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "X-Scheda-Page: " + std::to_string(page) + "\r\n" +
        "X-Scheda-Pages: " + std::to_string(e.pages) + "\r\n"
        "\r\n" + html;
    send_cgi_response(fd, req.id, payload);
}

/// Serve one connection: read the record stream, collect each request's
/// input, answer it. Sequential requests on one connection are
/// supported (KEEP_CONN); interleaved multiplexing is not (the web
/// servers do not send it). A receive timeout or EOF ends the
/// connection.
void serve_connection(int fd)
{
    std::map<std::uint16_t, request> pending;
    for (;;)
    {
        record rec;
        if (!read_record(fd, rec))
            break;

        // Management records (request id 0): ignore. nginx/apache do
        // not require a GET_VALUES answer.
        if (rec.request_id == 0)
            continue;

        if (rec.type == kBeginRequest)
        {
            if (rec.content.size() < 8)
                break; // malformed
            request req;
            req.id = rec.request_id;
            const std::uint16_t role =
                static_cast<std::uint16_t>(
                    (static_cast<unsigned char>(rec.content[0]) << 8) |
                    static_cast<unsigned char>(rec.content[1]));
            req.keep_conn =
                (rec.content[2] & kFlagKeepConn) != 0;
            if (role != kRoleResponder)
            {
                std::string end;
                end.reserve(8);
                end.append(4, '\0');         // appStatus = 0
                end += static_cast<char>(kUnknownRole);
                end.append(3, '\0');
                write_record(fd, kEndRequest, req.id, end);
                continue;
            }
            pending[req.id] = req;
            continue;
        }

        const auto it = pending.find(rec.request_id);
        if (it == pending.end())
            continue; // stale record of an unknown request: ignore

        request &req = it->second;
        if (rec.type == kParams)
        {
            if (rec.content.empty())
                req.params_done = true;
            else
            {
                const std::map<std::string, std::string> chunk =
                    parse_params(rec.content);
                for (const auto &kv : chunk)
                    req.params[kv.first] = kv.second;
            }
        }
        else if (rec.type == kStdin)
        {
            if (rec.content.empty())
                req.stdin_done = true;
            else
                req.body += rec.content;
        }
        else if (rec.type == kAbortRequest)
        {
            pending.erase(it);
            continue;
        }
        else
            continue; // DATA / unknown: ignore

        if (req.params_done && req.stdin_done)
        {
            handle_request(fd, req);
            pending.erase(it);
            if (!req.keep_conn)
                break; // one request per connection
        }
    }
    scheda::net::close_fd(fd);
}

/// Shut down: close every cached report.
void clear_cache()
{
    for (const auto &kv : g_cache)
        if (kv.second.report != nullptr)
            sc_report_close(kv.second.report);
    g_cache.clear();
}

} // namespace

} // namespace fcgi
} // namespace web
} // namespace scheda_gui

int main(int argc, char *argv[])
{
    using namespace scheda_gui::web::fcgi;

    std::string templates_dir;
    int port = 9000;
    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        if ((a == "--templates" || a == "-t") && i + 1 < argc)
            templates_dir = argv[++i];
        else if ((a == "--port" || a == "-p") && i + 1 < argc)
            port = std::atoi(argv[++i]);
        else
        {
            std::printf("usage: scheda_web_fcgi --templates <dir> "
                        "[--port <n>] (default port 9000)\n");
            return 0;
        }
    }
    if (templates_dir.empty())
    {
        std::fprintf(stderr, "scheda_web_fcgi: --templates <dir> is "
                             "required\n");
        return 1;
    }
    g_templates_dir = templates_dir;

    const int listen_fd =
        scheda::net::bind_server(nullptr,
                                 static_cast<std::uint16_t>(port));
    if (listen_fd < 0)
    {
        std::fprintf(stderr, "scheda_web_fcgi: cannot bind port %d\n",
                     port);
        return 1;
    }
    std::printf("scheda_web_fcgi: FastCGI on 127.0.0.1:%d, templates in "
                "%s (Ctrl+C to stop)\n",
                port, templates_dir.c_str());
    std::fflush(stdout);

    scheda::net::serve_loop(listen_fd, nullptr, serve_connection);

    clear_cache();
    scheda::net::close_fd(listen_fd);
    return 0;
}
