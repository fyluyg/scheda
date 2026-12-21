//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        barcode_render.hpp
/// \brief       Shared Zint barcode encoding shared by all render backends.
///
///              Encodes a value into a Zint bitmap and collapses it into a
///              set of black rectangles in page coordinates so every backend
///              (SVG/HTML/PDF) draws the exact same geometry.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-12
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-12 | 0.1.0 | fylu | Initial version
//********************************************************************
#ifndef SCHEDA_BACKENDS_BARCODE_RENDER_HPP_
#define SCHEDA_BACKENDS_BARCODE_RENDER_HPP_

#include <vector>

#include "core/types.hpp"
#include "layout/layout.hpp"

namespace scheda {

/// A black rectangle in bitmap (module) coordinates.
struct barcode_rect
{
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
};

/// Rasterised barcode: bitmap dimensions plus collapsed black rectangles.
struct barcode_bars
{
    int width = 0;
    int height = 0;
    bool linear = false;              ///< true when every row is identical
    std::vector<barcode_rect> rects;  ///< black cells/runs in bitmap units
};

/// Encode `bc.value` as `bc.symbology` and collapse the raster to rectangles.
/// \return true on success; on failure `error` is set.
bool barcode_encode(const placed_barcode &bc, barcode_bars &out, string &error);

/// Black rectangles scaled into page coordinates plus the human-readable text
/// area. `bars` carries absolute page coordinates; `text`/`text_area` are
/// populated only when `bc.show_text` is true.
struct barcode_draw
{
    std::vector<rect> bars; ///< black bars (absolute page coordinates)
    rect text_area;         ///< human-readable text area (may be empty)
    string text;            ///< human-readable text
};

/// Encode + scale a barcode into page coordinates.
/// \return true on success; on failure `error` is set.
bool barcode_layout(const placed_barcode &bc, barcode_draw &out, string &error);

} // namespace scheda

#endif /* SCHEDA_BACKENDS_BARCODE_RENDER_HPP_ */
