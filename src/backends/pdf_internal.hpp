//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        pdf_internal.hpp
/// \brief       Internal declarations shared by the split PDF backend.
///
///              The PDF backend was a single 1670-line translation unit;
///              it is now split by responsibility (batch 3):
///                pdf_backend.cpp  content-stream generation, object graph
///                                 assembly, the render_pdf entry point
///                pdf_font.cpp     FreeType-backed CJK font loading and the
///                                 embedded CIDFontType2/ToUnicode objects
///
///              Everything here lives in `scheda::pdf_detail`; the public
///              API stays the `render_pdf` entry in pdf_backend.hpp.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-13
//********************************************************************
#ifndef SCHEDA_BACKENDS_PDF_INTERNAL_HPP_
#define SCHEDA_BACKENDS_PDF_INTERNAL_HPP_

#include <cstddef>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "backends/backend_text.hpp"
#include "core/types.hpp"

namespace scheda {
namespace pdf_detail {

/// FreeType-backed metrics for the embedded CJK font; the definition moved
/// to backend_text.hpp so the cairo backend shares the same measurement.
using backend_text::ttf_font;

/// Emit the embedded CJK font object cluster (FontDescriptor, CIDFontType2,
/// Type0 with Identity-H, /FontFile2 stream and the ToUnicode CMap) into
/// `out` at the given object numbers, recording their file offsets in
/// `offsets`. `gids`/`gid_to_cp` restrict the /W and /ToUnicode tables to
/// the glyphs actually used.
void emit_cjk_objects(const ttf_font &cjk, const std::set<unsigned> &gids,
                      const std::map<unsigned, unsigned> &gid_to_cp,
                      int f5_obj, int cjk_cid_obj, int cjk_desc_obj,
                      int cjk_file_obj, int cjk_toc_obj, string &out,
                      std::vector<std::size_t> &offsets);

/// A raster image prepared for embedding as a PDF image XObject.
struct image_xobject
{
    std::vector<unsigned char> data; ///< raw stream bytes
    int width = 0;                   ///< pixels
    int height = 0;                  ///< pixels
    int colors = 3;                  ///< 1 = gray, 3 = RGB
    bool jpeg = false; ///< true: /Filter /DCTDecode; false: PNG passthrough
                       ///< (/FlateDecode + /Predictor 15)
};

/// Load a placed_image source into an embeddable XObject. `source` may be a
/// file path or a data URI (data:image/png;base64,... / data:image/jpeg;...).
/// PNG passthrough supports 8-bit gray/RGB, non-interlaced; other PNG
/// variants and unreadable files fail with `error` set.
bool load_image_xobject(const string &source, image_xobject &out,
                        string &error);

} // namespace pdf_detail
} // namespace scheda

#endif /* SCHEDA_BACKENDS_PDF_INTERNAL_HPP_ */
