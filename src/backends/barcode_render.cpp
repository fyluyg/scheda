//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        barcode_render.cpp
/// \brief       Shared Zint barcode encoding implementation.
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
#include "backends/barcode_render.hpp"

#include <algorithm>
#include <cstring>

#include <zint.h>

namespace scheda {

bool barcode_encode(const placed_barcode &bc, barcode_bars &out, string &error)
{
    zint_symbol *sym = ZBarcode_Create();
    if (sym == nullptr)
    {
        error = "zint: unable to create symbol";
        return false;
    }

    sym->symbology = bc.symbology;
    sym->scale = static_cast<float>(bc.scale);
    sym->border_width = bc.border_width;
    sym->height = 50.0f; // bar height in modules; scaled to the box later
    sym->show_hrt = 0;   // bars only; the HRT is drawn separately
    std::strncpy(sym->fgcolour, "000000", sizeof(sym->fgcolour) - 1);
    std::strncpy(sym->bgcolour, "FFFFFF", sizeof(sym->bgcolour) - 1);

    if (ZBarcode_Encode(sym,
                        reinterpret_cast<const unsigned char *>(bc.value.c_str()),
                        static_cast<int>(bc.value.size())) != 0)
    {
        error = "zint: ";
        error += sym->errtxt;
        ZBarcode_Delete(sym);
        return false;
    }
    if (ZBarcode_Buffer(sym, 0) != 0)
    {
        error = "zint: unable to rasterise barcode";
        ZBarcode_Delete(sym);
        return false;
    }

    const int w = sym->bitmap_width;
    const int h = sym->bitmap_height;
    out.width = w;
    out.height = h;
    out.rects.clear();

    if (w <= 0 || h <= 0 || sym->bitmap == nullptr)
    {
        error = "zint: empty barcode bitmap";
        ZBarcode_Delete(sym);
        return false;
    }

    // Zint stores RGB triplets (one pixel per 3 bytes). Foreground is black,
    // background white, so a pixel is "ink" when its red channel is dark.
    const unsigned char *bm = sym->bitmap;
    auto is_ink = [&](int x, int y) {
        const int p = (y * w + x) * 3;
        return bm[p] < 128;
    };

    // Linear barcodes have identical rows and collapse to vertical bars.
    bool linear = true;
    for (int y = 1; y < h && linear; ++y)
        for (int x = 0; x < w; ++x)
            if (is_ink(x, y) != is_ink(x, 0))
            {
                linear = false;
                break;
            }
    out.linear = linear;

    if (linear)
    {
        for (int x = 0; x < w;)
        {
            if (is_ink(x, 0))
            {
                const int x0 = x;
                while (x < w && is_ink(x, 0))
                    ++x;
                out.rects.push_back(barcode_rect{x0, 0, x - x0, h});
            }
            else
            {
                ++x;
            }
        }
    }
    else
    {
        for (int y = 0; y < h; ++y)
        {
            for (int x = 0; x < w;)
            {
                if (is_ink(x, y))
                {
                    const int x0 = x;
                    while (x < w && is_ink(x, y))
                        ++x;
                    out.rects.push_back(barcode_rect{x0, y, x - x0, 1});
                }
                else
                {
                    ++x;
                }
            }
        }
    }

    ZBarcode_Delete(sym);
    return true;
}

bool barcode_layout(const placed_barcode &bc, barcode_draw &out, string &error)
{
    barcode_bars bars;
    if (!barcode_encode(bc, bars, error))
        return false;

    const double text_h = bc.show_text ? 12.0 : 0.0;
    double bar_h = bc.box.h - text_h;
    if (bar_h < 2.0)
        bar_h = bc.box.h;

    double sx = 0.0;
    double sy = 0.0;
    double ox = bc.box.x;
    double oy = bc.box.y;

    if (bars.linear)
    {
        sx = bc.box.w / static_cast<double>(bars.width);
        sy = bar_h / static_cast<double>(bars.height);
    }
    else
    {
        const double s = std::min(bc.box.w / static_cast<double>(bars.width),
                                  bar_h / static_cast<double>(bars.height));
        sx = s;
        sy = s;
        ox += (bc.box.w - bars.width * s) / 2.0;
        oy += (bar_h - bars.height * s) / 2.0;
    }

    out.bars.clear();
    out.bars.reserve(bars.rects.size());
    for (const barcode_rect &r : bars.rects)
    {
        rect pr;
        pr.x = ox + r.x * sx;
        pr.y = oy + r.y * sy;
        pr.w = r.w * sx;
        pr.h = r.h * sy;
        out.bars.push_back(pr);
    }

    if (bc.show_text)
    {
        out.text_area.x = bc.box.x;
        out.text_area.y = bc.box.y + bar_h;
        out.text_area.w = bc.box.w;
        out.text_area.h = bc.box.h - bar_h;
        out.text = bc.value;
    }
    else
    {
        out.text_area = rect{};
        out.text.clear();
    }
    return true;
}

} // namespace scheda
