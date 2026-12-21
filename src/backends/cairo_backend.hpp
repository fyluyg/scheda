//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        cairo_backend.hpp
/// \brief       Cairo render backend (optional, SCHEDA_BACKEND_CAIRO).
///
///              Renders the same layout_result as the hand-written
///              PDF/PNG backends but through libcairo. Purpose:
///                - one drawing path for print (PDF) AND screen
///                  rasterisation (image surface) on embedded targets,
///                - an independent implementation to cross-check the
///                  native backends against.
///
///              Licensing: cairo is LGPL-2.1 OR MPL-1.1, so the build
///              links libcairo.so DYNAMICALLY only (the end user can
///              replace it); there is deliberately no static option.
///
/// \version     v0.2.0
/// \author      fylu
/// \date        2026-12-14
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-14 | 0.1.0 | fylu | Initial version: PDF + PNG raster
///                              (image surface), shared text metrics
/// 2026-12-14 | 0.2.0 | fylu | render_page_cairo: draw one page into a
///                              host-provided context (GUI preview)
//********************************************************************
#ifndef SCHEDA_BACKENDS_CAIRO_BACKEND_HPP_
#define SCHEDA_BACKENDS_CAIRO_BACKEND_HPP_

#include <vector>

#include "core/types.hpp"
#include "layout/layout.hpp"

// cairo_t is only forwarded here: the public header must not force a
// cairo.h dependency on every consumer (the engine TU does include it).
typedef struct _cairo cairo_t;

namespace scheda {

/// Render a complete layout result to a multi-page PDF through cairo.
/// Same semantics as render_pdf(): `cjk_font_path` is a host TrueType
/// font used for non-ASCII text ("" falls back to '?' placeholders).
/// Returns false and fills `error` when compiled without the cairo
/// backend (SCHEDA_BACKEND_CAIRO=OFF).
bool render_pdf_cairo(const layout_result &result,
                      const string &cjk_font_path, string &out,
                      string &error);

/// Rasterise the report through a cairo image surface and encode it as
/// PNG bytes (screen preview / thumbnails on embedded targets).
/// `page_index` selects the page (matching sc_report_export_png_string);
/// `dpi` is the raster resolution (e.g. 150); the page size in points
/// is scaled by dpi/72.
bool render_png_cairo(const layout_result &result, std::size_t page_index,
                      const string &cjk_font_path, int dpi,
                      std::vector<unsigned char> &out, string &error);

/// Render one page into a host-provided cairo context - the embedded
/// GUI preview path: the host toolkit (GTK/Qt/EFL) supplies the
/// cairo_t of its window and the engine draws the page into it.
/// `scale` maps page points to context device units (1.0 = 1 pt per
/// unit, so a 96 dpi screen reads ~96/72). The context state is
/// saved/restored around the call. Note: the CJK font is loaded per
/// call; fine for demos, add a session API before per-frame use in
/// production.
bool render_page_cairo(cairo_t *cr, const rendered_page &page,
                       const string &cjk_font_path, double scale,
                       string &error);

} // namespace scheda

#endif /* SCHEDA_BACKENDS_CAIRO_BACKEND_HPP_ */
