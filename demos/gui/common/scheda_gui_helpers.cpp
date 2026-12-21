//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        scheda_gui_helpers.cpp
/// \brief       Shared glue for the scheda GUI demos (see the header).
///
///              The designer server state lives in the designer_server
///              singleton; the free functions delegate to it. On POSIX the
///              server runs scheda_designer::serve() on a background thread
///              owned by the singleton; on Windows it is spawned as a child
///              process and terminated on stop().
///
/// \version     v0.4.7
/// \author      fylu
/// \date        2026-12-19
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-13 | 0.1.0 | fylu | Initial version
/// 2026-12-13 | 0.2.0 | fylu | designer_server singleton owning the
///                            server thread/process state
/// 2026-12-16 | 0.3.0 | fylu | demo_preview_html registers the "rows"
///                            model source before appending rows
/// 2026-12-16 | 0.4.0 | fylu | demo_preview_html_page: single-page
///                            preview (shared render_demo_report
///                            pipeline) for the web demos' paged API
/// 2026-12-18 | 0.4.1 | fylu | <windows.h> moved to the include block
///                            (was mid-file, before the server impl)
/// 2026-12-18 | 0.4.2 | fylu | Windows designer spawn resolves the exe
///                            next to the module (GetModuleFileNameA) when
///                            no path is given, so launching from a foreign
///                            working directory no longer fails to find it
/// 2026-12-18 | 0.4.3 | fylu | demo_print: native print of the built-in
///                            report (GDI on Windows, engine on POSIX);
///                            demo_preview_html injects a print bridge
///                            (window.print -> chrome.webview.postMessage)
///                            for hosts with a WebView2 WebMessage
///                            handler; $F{} field tokens fixed to $D{}
///                            ($F is not an engine token)
/// 2026-12-19 | 0.4.4 | fylu | designer_has_model: probe GET /api/model
///                            (WinHTTP on Windows, plain socket on POSIX)
///                            so every GUI demo's Preview toggle can pick
///                            between the live /api/preview_html document
///                            and an empty page
/// 2026-12-19 | 0.4.5 | fylu | designer_server::running (Windows) asks
///                            the OS whether the child process is still
///                            alive: a handle stays non-null after an
///                            external kill, which would wrongly skip the
///                            re-spawn on the next toggle
/// 2026-12-19 | 0.4.6 | fylu | designer_has_model/http_get_body removed;
///                            wait_port (TCP connect probe, moved here
///                            from the DuiLib demo) replaces them: the
///                            Preview toggle always navigates to
///                            /api/preview_html, where an empty template
///                            renders as a blank A4 page
/// 2026-12-19 | 0.4.7 | fylu | The Windows designer spawn delegates to
///                            scheda::plat: exe_dir/exe_suffix resolve the
///                            child next to the module, spawn_process /
///                            process_alive / kill_process own its
///                            lifecycle (CreateProcess / handle checks /
///                            TerminateProcess move into plat_util, where
///                            the same API maps to fork+execvp on POSIX)
//********************************************************************
#include "scheda_gui_helpers.hpp"

#include "scheda.h"

#ifdef _WIN32
// winsock2.h must precede windows.h (the latter would pull in the
// incompatible winsock.h otherwise); it serves the wait_port readiness
// probe (connect to 127.0.0.1:port) and Sleep. The child-process spawn
// itself lives in plat_util.hpp.
#include <winsock2.h>
#include <ws2tcpip.h>          // InetPtonA (wait_port)
#include <windows.h>
#include "designer/gdi_print.hpp" // native print channel (PrintDlg + GDI)
#else
#include "designer/designer_lib.hpp"
#include <arpa/inet.h>   // inet_pton (wait_port)
#include <netinet/in.h>  // sockaddr_in
#include <sys/socket.h>  // socket/connect
#include <unistd.h>      // close/usleep
#endif

#include "plat/plat_util.hpp" // exe_dir/spawn_process/process_alive/...

#include <cstddef>  // size_t
#include <cstdint>  // uint16_t
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

namespace scheda_gui
{

const char *demo_report_xml()
{
    // Page header + data band over "rows"; a tiled "DRAFT" watermark covers
    // the whole page behind the content (the <Watermark> element form).
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<Report name=\"GuiDemo\">\n"
            "  <Page width=\"595\" height=\"842\" marginLeft=\"40\" marginTop=\"40\""
            " marginRight=\"40\" marginBottom=\"40\">\n"
            "    <Watermark text=\"DRAFT\" fontSize=\"44\""
            " angle=\"-40\" opacity=\"18\" tile=\"true\"/>\n"
            "    <ReportHeader geometry=\"0,0,515,48\">\n"
            "      <Text geometry=\"0,4,515,32\" content=\"Scheda GUI Demo\""
            " fontSize=\"22\" bold=\"true\" align=\"Center\"/>\n"
            "    </ReportHeader>\n"
            "    <Data datasource=\"rows\" geometry=\"0,0,515,26\">\n"
            "      <Text geometry=\"0,3,300,20\" content=\"$D{name}\""
            " fontSize=\"12\"/>\n"
            "      <Text geometry=\"310,3,90,20\" content=\"$D{qty}\""
            " fontSize=\"12\" align=\"Right\"/>\n"
            "      <Text geometry=\"410,3,105,20\" content=\"$D{price}\""
            " fontSize=\"12\" align=\"Right\"/>\n"
            "    </Data>\n"
            "  </Page>\n"
            "</Report>\n";
}

namespace
{

/// Shared pipeline: open -> load the demo template -> register the "rows"
/// model source -> append the demo rows -> render. Returns the open,
/// rendered report on success (caller closes it), nullptr on failure with
/// the engine's error text in `error`.
sc_report_t render_demo_report(std::string &error)
{
    sc_report_t report = sc_report_open();
    if (report == nullptr)
    {
        error = "sc_report_open failed";
        return nullptr;
    }

    const char *xml = demo_report_xml();
    if (sc_report_load_string(report, xml, std::strlen(xml)) != SC_OK)
    {
        error = sc_report_last_error(report);
        sc_report_close(report);
        return nullptr;
    }

    // Register the model data source before appending rows: the C ABI
    // requires an explicit add_datasource_model (schema) first.
    const sc_datasource_column_t cols[] = {
        {"name", SC_COL_STRING},
        {"qty", SC_COL_NUMBER},
        {"price", SC_COL_NUMBER},
    };
    if (sc_report_add_datasource_model(report, "rows", cols, 3) != SC_OK)
    {
        error = sc_report_last_error(report);
        sc_report_close(report);
        return nullptr;
    }

    static const char *rows[] = {
        "{\"name\":\"Alice\",\"qty\":3,\"price\":19.90}",
        "{\"name\":\"Bob\",\"qty\":1,\"price\":45.00}",
        "{\"name\":\"Carol\",\"qty\":7,\"price\":8.25}",
        "{\"name\":\"Dave\",\"qty\":2,\"price\":99.50}",
        "{\"name\":\"Erin\",\"qty\":5,\"price\":12.40}",
    };
    for (const char *row : rows)
    {
        if (sc_datasource_model_add_row_json(report, "rows", row,
                                                std::strlen(row)) < 0)
        {
            error = sc_report_last_error(report);
            sc_report_close(report);
            return nullptr;
        }
    }

    if (sc_report_render(report) != SC_OK)
    {
        error = sc_report_last_error(report);
        sc_report_close(report);
        return nullptr;
    }

    return report;
}

} // namespace

std::string demo_preview_html(std::string &error)
{
    sc_report_t report = render_demo_report(error);
    if (report == nullptr)
        return std::string();

    const char *html = sc_report_render_preview_html_string(report);
    std::string out = html != nullptr ? html : std::string();
    if (out.empty())
    {
        error = sc_report_last_error(report);
    }
    sc_report_close(report);
    if (out.empty())
        return out;

    // Print bridge: the engine preview's print button tries fetch() to
    // the hosting server first and falls back to window.print(). A page
    // hosted with NavigateToString (about:blank origin) has no server,
    // so without this the browser print dialog would take over (with its
    // URL/date header and footer). Hosts that registered a WebView2
    // WebMessage handler get the click as postMessage('scheda-print')
    // and print natively (GDI) instead; plain browsers keep window.print.
    static const char *kPrintBridge =
        "<script>(function(){if(window.chrome&&window.chrome.webview&&"
        "typeof window.chrome.webview.postMessage==='function'){"
        "window.print=function(){"
        "window.chrome.webview.postMessage('scheda-print');};}})();"
        "</script>";
    const std::string::size_type pos = out.rfind("</body>");
    if (pos != std::string::npos)
        out.insert(pos, kPrintBridge);
    else
        out += kPrintBridge;
    return out;
}

int demo_print(std::string &error)
{
    sc_report_t report = render_demo_report(error);
    if (report == nullptr)
        return -1;

#ifdef _WIN32
    // Native print channel: OS print dialog, every page spooled, no
    // browser header/footer. 0 = spooled, 1 = user cancelled, -1 failed.
    const int rc = scheda_designer::print_report_gdi(report, error);
#else
    // POSIX: the engine prints (CUPS); 0 on success.
    const int rc = sc_report_print(report, nullptr) == SC_OK ? 0 : -1;
    if (rc != 0)
        error = sc_report_last_error(report);
#endif
    sc_report_close(report);
    return rc;
}

std::string demo_preview_html_page(int page, int &page_count,
                                   std::string &error)
{
    page_count = 0;
    sc_report_t report = render_demo_report(error);
    if (report == nullptr)
        return std::string();

    page_count = sc_report_page_count(report);
    const char *html = sc_report_render_preview_html_page(report, page);
    std::string out = html != nullptr ? html : std::string();
    if (out.empty())
    {
        error = sc_report_last_error(report);
    }
    sc_report_close(report);
    return out;
}

std::string designer_url(int port)
{
    return "http://127.0.0.1:" + std::to_string(port) + "/";
}

// --- designer server readiness --------------------------------------------

bool wait_port(int port, int timeout_ms)
{
#ifdef _WIN32
    WSADATA wsa;
    const bool wsa_init = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
    if (!wsa_init)
        return true; // cannot probe: assume ready, navigate anyway
    bool ready = false;
    for (int elapsed = 0; elapsed < timeout_ms && !ready; elapsed += 50)
    {
        SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
        if (s != INVALID_SOCKET)
        {
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_port = htons(static_cast<u_short>(port));
            InetPtonA(AF_INET, "127.0.0.1", &addr.sin_addr);
            ready = connect(s, reinterpret_cast<sockaddr *>(&addr),
                            sizeof(addr)) == 0;
            closesocket(s);
        }
        if (!ready)
            Sleep(50);
    }
    WSACleanup();
    return ready;
#else
    bool ready = false;
    for (int elapsed = 0; elapsed < timeout_ms && !ready; elapsed += 50)
    {
        const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
        if (fd >= 0)
        {
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_port = htons(static_cast<std::uint16_t>(port));
            inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
            ready = ::connect(fd, reinterpret_cast<sockaddr *>(&addr),
                              sizeof(addr)) == 0;
            ::close(fd);
        }
        if (!ready)
            usleep(50 * 1000);
    }
    return ready;
#endif
}

// --- designer_server singleton -------------------------------------------

#ifdef _WIN32
// Windows: the designer server is a POSIX-socket program; run it as a child
// process. Spawn scheda_designer.exe and terminate it on stop().

struct designer_server::impl
{
    scheda::plat::child_process proc;
};

designer_server::designer_server() : p_(std::make_unique<impl>())
{
}

designer_server::~designer_server()
{
    stop();
}

designer_server &designer_server::instance()
{
    static designer_server s;
    return s;
}

bool designer_server::start(int port, const std::string &out_dir,
                            const std::string &exe_path)
{
    stop();

    std::string exe = exe_path;
    if (exe.empty())
    {
        // "next to the demo binary": resolve it against the module path
        // rather than a bare file name. CreateProcess searches the bare
        // name against the CURRENT WORKING DIRECTORY, so launching the
        // demo from elsewhere (a shortcut with a different "start in", a
        // shell in another folder) would fail to find the designer. The
        // module directory is where the deploy step drops it.
        const std::string dir = scheda::plat::exe_dir(nullptr);
        const std::string name =
            "scheda_designer" + std::string(scheda::plat::exe_suffix());
        // Fall back to the search path when the module path cannot be
        // resolved.
        exe = dir.empty() ? name : scheda::plat::join(dir, name);
    }

    std::string err;
    const std::vector<std::string> args = {std::to_string(port), out_dir};
    return scheda::plat::spawn_process(exe, args, p_->proc, err, true);
}

void designer_server::stop()
{
    scheda::plat::kill_process(p_->proc);
}

bool designer_server::running() const noexcept
{
    return scheda::plat::process_alive(p_->proc);
}
#else
// POSIX: run the designer server in-process on a background thread.

struct designer_server::impl
{
    std::thread thread;
};

designer_server::designer_server() : p_(std::make_unique<impl>())
{
}

designer_server::~designer_server()
{
    stop();
}

designer_server &designer_server::instance()
{
    static designer_server s;
    return s;
}

bool designer_server::start(int port, const std::string &out_dir,
                            const std::string &)
{
    stop();
    // Loopback only, matching the CLI default: the designer API can edit
    // models and export files, so it stays off the network by default.
    // The lambda pins the parameter list (serve() takes optional plugin
    // parameters, which a std::thread function pointer cannot default).
    p_->thread = std::thread([port, out_dir]()
                                { scheda_designer::serve(static_cast<std::uint16_t>(port),
                                                        out_dir.c_str(), "127.0.0.1"); });
    return true;
}

void designer_server::stop()
{
    if (!p_->thread.joinable())
        return;
    scheda_designer::stop();
    p_->thread.join();
}

bool designer_server::running() const noexcept
{
    return p_->thread.joinable();
}
#endif

// --- Free-function API (delegates to the singleton) -----------------------

bool start_designer(int port, const std::string &out_dir,
                    const std::string &exe_path)
{
    return designer_server::instance().start(port, out_dir, exe_path);
}

void stop_designer()
{
    designer_server::instance().stop();
}

} // namespace scheda_gui
