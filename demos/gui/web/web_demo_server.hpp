//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        web_demo_server.hpp
/// \brief       Thin HTTP server shared by the Vue/React web demos.
///
///              Serves a demo's static page from its source directory,
///              answers GET /api/preview with the engine-rendered
///              interactive preview HTML and starts the designer server
///              for the page's designer iframe. The demo page itself is
///              a single static file written against a framework global
///              build (Vue 3 / React 18 UMD): no node toolchain, no
///              build step, no CDN — the runtime files are vendored by
///              hand (see the per-demo README).
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-16
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-16 | 0.1.0 | fylu | Initial version
//********************************************************************
#ifndef SCHEDA_GUI_WEB_DEMO_SERVER_HPP
#define SCHEDA_GUI_WEB_DEMO_SERVER_HPP

#include <string>

namespace scheda_gui
{
namespace web
{

/**
 * \brief Start the designer on `designer_port` (child process on
 *        Windows, in-process thread on POSIX — scheda_gui_helpers),
 *        serve `www_dir` on `web_port`, optionally open the default
 *        browser, then block in the accept loop until interrupted.
 *
 * Routes:
 *   - GET /api/preview  render the demo report to interactive preview
 *                       HTML (text/html), 500 with the error text on
 *                       failure
 *   - GET /             the demo page (index.html)
 *   - GET /<file>       static files inside `www_dir` (path traversal
 *                       refused)
 *
 * \return process exit code (0 after a clean interrupt)
 */
int serve(int designer_port, int web_port, const std::string &www_dir,
            bool open_in_browser);

} // namespace web
} // namespace scheda_gui

#endif // SCHEDA_GUI_WEB_DEMO_SERVER_HPP
