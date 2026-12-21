//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        pdf_backend.hpp
/// \brief       PDF render backend for laid-out pages.
///
///              Emits a valid multi-page PDF 1.4 document with no external
///              dependencies. ASCII text uses the standard-14 Helvetica
///              family (WinAnsi encoding); CJK text is drawn with a host
///              TrueType font embedded as CIDFontType2 + Identity-H plus a
///              ToUnicode CMap, so Chinese renders and stays copy-pasteable.
///              Images are embedded as XObjects (JPEG passthrough, PNG
///              deflate passthrough).
///              With `pdfa` set, the document is tagged PDF/A-2b:
///              XMP metadata (pdfaid:part=2, conformance=B), a sRGB
///              OutputIntent, /MarkInfo /Marked false, plus the PDF/A
///              check that every content colour is DeviceRGB/Gray.
///
/// \version     v0.3.0
/// \author      fylu
/// \date        2026-12-12
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-12 | 0.1.0 | fylu | Initial version
/// 2026-12-12 | 0.2.0 | fylu | Embed a CJK TrueType font for Chinese text
/// 2026-12-14 | 0.3.0 | fylu | PDF/A-2b output (XMP + OutputIntent)
//********************************************************************
#ifndef SCHEDA_BACKENDS_PDF_BACKEND_HPP_
#define SCHEDA_BACKENDS_PDF_BACKEND_HPP_

#include "core/types.hpp"
#include "layout/layout.hpp"

namespace scheda {

/// Render a complete layout result to a single multi-page PDF document.
///
/// \param cjk_font_path  path to a CJK TrueType font to embed for non-ASCII
///                       text; empty disables embedding and CJK falls back to
///                       '?' placeholders.
/// \param pdfa           emit PDF/A-2b conforming output (XMP metadata
///                       stream, sRGB OutputIntent, no transparency beyond
///                       what A-2b allows)
string render_pdf(const layout_result &result, const string &cjk_font_path,
                  bool pdfa = false);

} // namespace scheda

#endif /* SCHEDA_BACKENDS_PDF_BACKEND_HPP_ */
