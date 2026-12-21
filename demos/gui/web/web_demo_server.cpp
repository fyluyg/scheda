//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        web_demo_server.cpp
/// \brief       Thin HTTP server shared by the Vue/React web demos
///              (see the header). Static file serving mirrors the
///              viewer's fallback route; /api/preview renders the
///              demo report one page at a time (?page=, paging state
///              in X-Scheda-Page/X-Scheda-Pages headers) so the front
///              ends exercise the same paged-preview contract as the
///              viewer.
///
/// \version     v0.2.2
/// \author      fylu
/// \date        2026-12-16
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-16 | 0.1.0 | fylu | Initial version
/// 2026-12-16 | 0.2.0 | fylu | /api/preview serves single-page preview
///                            documents (?page=, X-Scheda-Page/Pages)
/// 2026-12-18 | 0.2.1 | fylu | open_browser folded into
///                            common/plat/plat_util.hpp
/// 2026-12-18 | 0.2.2 | fylu | percent_decode / mime_of / traversal guard /
///                            static file responder folded into
///                            common/net/http_io
//********************************************************************
#include "web_demo_server.hpp"

#include "scheda_gui_helpers.hpp"

#include "net/http_io.hpp"
#include "net/http_server.hpp"
#include "plat/plat_util.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace scheda_gui
{
namespace web
{

namespace
{

/// Serve one connection: /api/preview, the demo page, static files.
void serve_connection(int c, const std::string &www_dir)
{
    scheda::net::http_request req;
    if (!scheda::net::read_request(c, req))
    {
        scheda::net::close_fd(c);
        return;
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
    const std::size_t q = path.find('?');
    if (q != std::string::npos)
        path = path.substr(0, q);

    // Engine preview: the same pipeline as the desktop GUI demos
    // (template + "rows" model source + render). The response is the
    // single-page preview document for ?page= (1-based, default 1); the
    // X-Scheda-Page / X-Scheda-Pages headers carry the paging state so
    // the front end can drive its Prev/Next buttons.
    if (path == "/api/preview")
    {
        int page = 1;
        if (q != std::string::npos)
        {
            // Extract page=<digits> up to '&' or the end of the query.
            const std::string query = req.path.substr(q + 1);
            const std::size_t eq = query.find("page=");
            if (eq != std::string::npos)
            {
                const int v = std::atoi(query.c_str() + eq + 5);
                if (v >= 1)
                    page = v;
            }
        }
        std::string error;
        int pages = 0;
        const std::string html =
            scheda_gui::demo_preview_html_page(page - 1, pages, error);
        if (html.empty())
        {
            scheda::net::send_response(c, 500, "Preview Error",
                                        "text/plain; charset=utf-8",
                                        error + "\n");
        }
        else
        {
            const std::string head =
                "HTTP/1.1 200 OK\r\n"
                "Content-Type: text/html; charset=utf-8\r\n"
                "X-Scheda-Page: " + std::to_string(page) + "\r\n" +
                "X-Scheda-Pages: " + std::to_string(pages) + "\r\n" +
                "Content-Length: " + std::to_string(html.size()) + "\r\n"
                "Connection: close\r\n\r\n";
            scheda::net::send_all(c, head + html);
        }
        scheda::net::close_fd(c);
        return;
    }

    if (path == "/")
        path = "/index.html";

    // Static file fallback rooted at www_dir; refuse path traversal.
    const std::string decoded = scheda::net::percent_decode(path);
    if (!scheda::net::safe_rel_path(decoded))
    {
        scheda::net::send_response(c, 403, "Forbidden",
                                    "text/plain; charset=utf-8",
                                    "forbidden\n");
        scheda::net::close_fd(c);
        return;
    }

    // Sends the file and closes the socket on success.
    if (scheda::net::try_send_file(
            c, scheda::plat::join(www_dir, decoded)))
        return;
    scheda::net::send_response(c, 404, "Not Found",
                                "text/plain; charset=utf-8",
                                "not found\n");
    scheda::net::close_fd(c);
}

/// Open the default browser (fork+xdg-open on POSIX, ShellExecute on
/// Windows); best-effort, failures are ignored.
void open_browser(const std::string &url)
{
    scheda::plat::open_browser(url);
}

} // namespace

int serve(int designer_port, int web_port, const std::string &www_dir,
            bool open_in_browser)
{
    if (!scheda_gui::start_designer(designer_port, "designer_out"))
    {
        std::fprintf(stderr, "web demo: designer failed to start on "
                                "port %d\n",
                        designer_port);
        return 1;
    }

    const int listen_fd =
        scheda::net::bind_server(nullptr, static_cast<std::uint16_t>(web_port));
    if (listen_fd < 0)
    {
        scheda_gui::stop_designer();
        std::fprintf(stderr, "web demo: cannot bind port %d\n", web_port);
        return 1;
    }

    const std::string url =
        "http://127.0.0.1:" + std::to_string(web_port) + "/";
    std::printf("web demo: %s (designer on port %d, Ctrl+C to stop)\n",
                url.c_str(), designer_port);
    std::fflush(stdout);
    if (open_in_browser)
    {
        open_browser(url);
    }

    scheda::net::serve_loop(listen_fd, nullptr, [&](int c)
                            { serve_connection(c, www_dir); });

    scheda_gui::stop_designer();
    return 0;
}

} // namespace web
} // namespace scheda_gui
