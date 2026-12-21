//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        scheda_gui_helpers.hpp
/// \brief       Shared glue for the scheda GUI demos.
///
///              Every GUI demo (GTK, Qt, Win32, MFC, DuiLib) does the same
///              three things: load a sample report, render it to the
///              interactive preview HTML, and run the designer server for an
///              embedded web view. This header wraps all three so each demo
///              stays small and comparable.
///
///              The designer server is a singleton (`designer_server`): a
///              process hosts at most one server (one thread on POSIX, one
///              child process on Windows), so the demos share one instance
///              instead of managing their own threads/processes. The
///              free-function API below delegates to the singleton and is
///              kept for source compatibility.
///
/// \version     v0.4.2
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
/// 2026-12-16 | 0.3.0 | fylu | demo_preview_html_page for the web
///                            demos' single-page preview API
/// 2026-12-18 | 0.4.0 | fylu | demo_print: native print of the built-in
///                            report (pair for demo_preview_html's print
///                            bridge)
/// 2026-12-19 | 0.4.1 | fylu | designer_has_model: probe the designer's
///                            model state (GUI demos' Preview toggle)
/// 2026-12-19 | 0.4.2 | fylu | wait_port replaces designer_has_model:
///                            the Preview toggle now always navigates to
///                            /api/preview_html - with no template the
///                            engine renders an empty report (a blank A4
///                            page with the preview toolbar)
//********************************************************************
#ifndef SCHEDA_GUI_HELPERS_HPP
#define SCHEDA_GUI_HELPERS_HPP

#include <memory>
#include <string>

namespace scheda_gui {

/// Sample report template: page header + data band + tiled "DRAFT" watermark.
const char *demo_report_xml();

/// Render the sample report with a small built-in data set and return the
/// self-contained interactive preview HTML. Empty on failure (error set).
/// The HTML carries a print bridge: when hosted in a WebView2 with a
/// WebMessage handler, its print button posts 'scheda-print' to the host
/// instead of opening the browser print dialog (pair with demo_print).
std::string demo_preview_html(std::string &error);

/// Print the sample report natively: the OS print dialog, every page
/// spooled, no browser header/footer. Returns 0 when the job was spooled,
/// 1 when the user cancelled the dialog, -1 on failure (error set).
int demo_print(std::string &error);

/// Render a single page (0-based `page`) of the sample report as an
/// interactive preview document; page_count receives the total page
/// count. Empty on failure (error set).
std::string demo_preview_html_page(int page, int &page_count,
                                   std::string &error);

/// URL of the designer once start_designer() has been called.
std::string designer_url(int port);

/// Block until 127.0.0.1:port accepts a connection (the spawned designer
/// process needs a moment to bind its listen socket; navigating before it
/// answers lands on an error page). Returns false after timeout_ms. The
/// demos call this before navigating to the designer or the preview.
bool wait_port(int port, int timeout_ms);

/// Singleton hosting the designer server: on POSIX it runs
/// scheda_designer::serve() on a background thread (in-process); on Windows
/// it spawns scheda_designer.exe as a child process. The instance owns the
/// thread/process handle, stops the server on destruction (so a demo exiting
/// without calling stop_designer() never leaves a joinable thread behind)
/// and serialises start/stop pairs: starting again stops the previous
/// server first.
class designer_server
{
public:
    /// The process-wide instance (Meyers singleton).
    static designer_server &instance();

    ~designer_server();

    designer_server(const designer_server &) = delete;
    designer_server &operator=(const designer_server &) = delete;

    /// Start the server: on POSIX `exe_path` is unused; on Windows it is the
    /// scheda_designer.exe path (empty = sibling next to the demo binary).
    /// Returns false when the process/thread could not be started.
    bool start(int port, const std::string &out_dir,
               const std::string &exe_path = std::string());

    /// Stop a server started by start() (no-op when not running).
    void stop();

    /// Whether a server is currently running.
    bool running() const noexcept;

private:
    designer_server();

    struct impl;
    std::unique_ptr<impl> p_;
};

/// Start the designer server (delegates to designer_server::instance()).
bool start_designer(int port, const std::string &out_dir,
                    const std::string &exe_path = std::string());

/// Stop a designer server started by start_designer() (no-op if not running).
void stop_designer();

} // namespace scheda_gui

#endif // SCHEDA_GUI_HELPERS_HPP
