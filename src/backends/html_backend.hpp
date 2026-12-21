//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        html_backend.hpp
/// \brief       HTML render backend for laid-out pages.
///
///              Emits a single self-contained HTML document (one <div> per
///              page, absolutely-positioned text) for browser preview. The
///              chart/model containers it emits are the neutral plugin
///              extension points (container marker + static SVG fallback);
///              the backend itself never learns about any client library.
///
/// \version     v0.2.0
/// \author      fylu
/// \date        2026-12-12
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-12 | 0.1.0 | fylu | Initial version
/// 2026-12-16 | 0.2.0 | fylu | render_preview_html_page: single-page
///                            preview variant (one page per document,
///                            ?page= reload navigation) for reports with
///                            hundreds of pages
//********************************************************************
#ifndef SCHEDA_BACKENDS_HTML_BACKEND_HPP_
#define SCHEDA_BACKENDS_HTML_BACKEND_HPP_

#include "core/types.hpp"
#include "layout/layout.hpp"

namespace scheda {

/// Render a complete layout result to a single HTML document string.
string render_html(const layout_result &result);

/// Render an interactive preview document: one page shown at a time with a
/// built-in toolbar (page navigation, zoom in/out, fit width/page). Pure
/// HTML/CSS/JS, no external dependencies.
string render_preview_html(const layout_result &result);

/// Render an interactive preview document containing exactly one page
/// (0-based `page_index`): same toolbar, but the body holds only that
/// page and the navigation buttons reload the current URL with a `?page=`
/// (1-based) query parameter instead of switching in-DOM. Memory and
/// transfer stay O(one page) no matter how many pages the report has.
string render_preview_html_page(const layout_result &result, int page_index);

} // namespace scheda

#endif /* SCHEDA_BACKENDS_HTML_BACKEND_HPP_ */
