//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        png_backend.hpp
/// \brief       PNG raster render backend for laid-out pages.
///
///              Rasterises a page into an RGBA pixel buffer with no heavy
///              dependency: glyphs come from FreeType (a Latin face and an
///              optional CJK face), geometry is scan-line self-drawn, PNG
///              images are decoded with zlib and bilinear-resampled, and
///              the PNG container is encoded with the system zlib (deflate
///              + CRC32), so neither cairo nor stb_image is required.
///
/// \version     v0.2.0
/// \author      fylu
/// \date        2026-12-13
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-13 | 0.1.0 | fylu | Initial version
/// 2026-12-16 | 0.2.0 | fylu | placed_image rasterisation (PNG decode +
///                            bilinear resample in png_image.cpp)
//********************************************************************
#ifndef SCHEDA_BACKENDS_PNG_BACKEND_HPP_
#define SCHEDA_BACKENDS_PNG_BACKEND_HPP_

#include <vector>

#include "core/types.hpp"
#include "layout/layout.hpp"

namespace scheda {

/// Render one laid-out page into an RGBA pixel buffer (row-major, top-down,
/// 8 bits per channel). `scale` is pixels per point (dpi / 72.0).
///
/// `cjk_font_path` / `ascii_font_path` select the FreeType faces; empty
/// paths fall back to a couple of well-known system font locations and then
/// to each other, so single-face deployments still rasterise. Text that
/// cannot be rasterised (no usable face) is skipped; everything else
/// (shapes, barcodes, charts) always draws.
///
/// \return true on success; false when `scale` is invalid
bool render_png_pixels(const rendered_page &page, double scale,
                       const string &cjk_font_path,
                       const string &ascii_font_path, int &out_w, int &out_h,
                       std::vector<unsigned char> &out_rgba);

/// Encode an RGBA buffer (row-major, top-down) as a complete PNG file
/// (zlib deflate + CRC32). `rgba` must hold w*h*4 bytes.
std::vector<unsigned char> encode_png(int w, int h,
                                      const unsigned char *rgba);

/// Render one page to a PNG file (pixels at `scale` per point, then
/// `encode_png`). \return true when the file was written
bool render_png_page(const rendered_page &page, double scale,
                     const string &cjk_font_path,
                     const string &ascii_font_path, const string &path);

} // namespace scheda

#endif /* SCHEDA_BACKENDS_PNG_BACKEND_HPP_ */
