//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        png_text.cpp
/// \brief       PNG backend: text rasterisation helpers.
///
///              Split from png_backend.cpp (batch 3): the text side of the
///              raster backend — UTF-8 decoding, font path resolution and
///              placed-text drawing (alignment, line splitting, rotated
///              splatting, plus the item box background and borders the
///              other backends paint). The FreeType plumbing it builds on
///              (`canvas`, `glyph_face`, `text_raster`) is shared through
///              png_internal.hpp; geometry, barcodes, charts and the PNG
///              container stay in png_backend.cpp.
///
/// \version     v0.1.1
/// \author      fylu
/// \date        2026-12-16
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-13 | 0.1.0 | fylu | Initial split from png_backend.cpp
/// 2026-12-16 | 0.1.1 | fylu | draw_placed_text paints the item box
///                              background (backgroundMode) and the four
///                              styled border edges (borders mask), like
///                              the SVG/PDF/HTML backends — restores the
///                              data-header bar and row separators in
///                              built-in PNG output
//********************************************************************
#include "backends/png_internal.hpp"

#include <cmath>
#include <fstream>
#include <vector>

namespace scheda {
namespace png_detail {

/* ─── Text rasterisation (FreeType) ───────────────────────────────── */

std::vector<unsigned> decode_utf8(const string &s)
{
    std::vector<unsigned> cps;
    cps.reserve(s.size());
    std::size_t i = 0;
    while (i < s.size())
    {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80)
        {
            cps.push_back(c);
            ++i;
            continue;
        }
        unsigned cp = 0;
        int extra = 0;
        if ((c & 0xE0) == 0xC0)
        {
            cp = c & 0x1F;
            extra = 1;
        }
        else if ((c & 0xF0) == 0xE0)
        {
            cp = c & 0x0F;
            extra = 2;
        }
        else if ((c & 0xF8) == 0xF0)
        {
            cp = c & 0x07;
            extra = 3;
        }
        else
        {
            cp = 0xFFFD;
            extra = 0;
        }
        bool ok = extra > 0;
        ++i;
        for (int k = 0; k < extra && i < s.size(); ++k, ++i)
        {
            const unsigned char cc = static_cast<unsigned char>(s[i]);
            if ((cc & 0xC0) != 0x80)
            {
                ok = false;
                --i;
                break;
            }
            cp = (cp << 6) | (cc & 0x3F);
        }
        cps.push_back(ok ? cp : 0xFFFDu);
    }
    return cps;
}

/* ─── Font path resolution ───────────────────────────────────────── */

bool file_exists(const string &path)
{
    std::ifstream in(path.c_str(), std::ios::binary);
    return in.good();
}

/// Well-known Latin font locations probed when no path is configured.
const char *k_latin_candidates[] = {
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/liberation/LiberationSans-Regular.ttf",
    "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
    "/System/Library/Fonts/Helvetica.ttc",
    "C:\\Windows\\Fonts\\arial.ttf",
};

/// Well-known CJK font locations probed when no path is configured.
const char *k_cjk_candidates[] = {
    "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
    "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc",
    "/usr/share/fonts/opentype/noto/NotoSansCJKsc-Regular.otf",
    "/usr/share/fonts/wqy-microhei/wqy-microhei.ttc",
    "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc",
    "/System/Library/Fonts/PingFang.ttc",
    "C:\\Windows\\Fonts\\msyh.ttc",
};

string resolve_font(const string &explicit_path, const char *const *candidates,
                    int count)
{
    if (!explicit_path.empty() && file_exists(explicit_path))
        return explicit_path;
    for (int i = 0; i < count; ++i)
    {
        if (file_exists(candidates[i]))
            return candidates[i];
    }
    return string();
}

/* ─── Placed text drawing ────────────────────────────────────────── */

void draw_placed_text(const placed_text &t, double scale, canvas &cv,
                      text_raster &raster)
{
    if (!raster.usable || t.plain.empty())
        return;
    const double font_px = t.typeface.size_pt * scale;
    const int box_x = static_cast<int>(std::floor(t.content_box.x * scale));
    const int box_y = static_cast<int>(std::floor(t.content_box.y * scale));
    const int box_w = static_cast<int>(std::ceil(t.content_box.w * scale));
    const int box_h = static_cast<int>(std::ceil(t.content_box.h * scale));
    if (box_w <= 0 || box_h <= 0)
        return;

    // Item box background and borders, the same scheme as the SVG/PDF/
    // HTML backends: the background fills the whole outer box, the styled
    // border lines sit on its four edges. The text itself stays in
    // content_box (the outer box inset by padding).
    const int ob_x = static_cast<int>(std::floor(t.box.x * scale));
    const int ob_y = static_cast<int>(std::floor(t.box.y * scale));
    const int ob_r = static_cast<int>(std::floor(t.box.right() * scale));
    const int ob_b = static_cast<int>(std::floor(t.box.bottom() * scale));
    if (t.style.background_mode == 1)
        cv.fill_rect(ob_x, ob_y, ob_r - 1, ob_b - 1,
                     t.style.background_color,
                     eff_alpha(t.style.background_color, t.style.opacity));
    if (t.style.borders != 0)
    {
        const int ba = eff_alpha(t.style.border_color, t.style.opacity);
        const int bw = std::max(
            1, static_cast<int>(std::lround(t.style.border_line_size * scale)));
        const line_style ls = static_cast<line_style>(t.style.border_style);
        if ((t.style.borders & border_side::top) != 0)
            cv.hline_styled(ob_x, ob_r - 1, ob_y, t.style.border_color, ba,
                            bw, ls);
        if ((t.style.borders & border_side::bottom) != 0)
            cv.hline_styled(ob_x, ob_r - 1, ob_b - 1, t.style.border_color, ba,
                            bw, ls);
        if ((t.style.borders & border_side::left) != 0)
            cv.vline_styled(ob_y, ob_b - 1, ob_x, t.style.border_color, ba,
                            bw, ls);
        if ((t.style.borders & border_side::right) != 0)
            cv.vline_styled(ob_y, ob_b - 1, ob_r - 1, t.style.border_color, ba,
                            bw, ls);
    }

    const int line_h = std::max(1, static_cast<int>(std::lround(font_px * 1.2)));

    // Rotation centre: the item box centre in pixel coordinates.
    const double rad = t.angle * 3.14159265358979323846 / 180.0;
    const double rca = std::cos(rad);
    const double rsa = std::sin(rad);
    const double rcx = (t.box.x + t.box.w / 2.0) * scale;
    const double rcy = (t.box.y + t.box.h / 2.0) * scale;

    // Split into lines (\n only; no word wrap in this first cut).
    std::vector<string> lines;
    std::size_t start = 0;
    while (true)
    {
        const std::size_t nl = t.plain.find('\n', start);
        if (nl == string::npos)
        {
            lines.push_back(t.plain.substr(start));
            break;
        }
        lines.push_back(t.plain.substr(start, nl - start));
        start = nl + 1;
    }

    // Vertical placement of the block.
    const int block_h = static_cast<int>(lines.size()) * line_h;
    int top = box_y;
    if (t.valign == static_cast<int>(alignment::vcenter))
        top = box_y + (box_h - block_h) / 2;
    else if (t.valign == static_cast<int>(alignment::bottom))
        top = box_y + box_h - block_h;

    const color fg = t.foreground;
    const int alpha = std::max(0, std::min(255, t.style.opacity * 255 / 100));
    for (const string &line : lines)
    {
        const double adv = raster.measure(line, font_px, t.typeface.bold);
        int x = box_x;
        if (t.halign == static_cast<int>(alignment::hcenter))
            x = box_x + static_cast<int>((box_w - adv) / 2.0);
        else if (t.halign == static_cast<int>(alignment::right))
            x = box_x + static_cast<int>(box_w - adv);
        if (t.angle != 0.0)
        {
            // Rasterise the line into a small offscreen buffer, then paint
            // each pixel at its rotated position (anchor offset + pixel
            // offset both rotated around the box centre).
            const int lw = std::max(1, static_cast<int>(std::ceil(adv))) + 6;
            const int lh = line_h + 6;
            const int pad = 3;
            canvas line_cv(lw, lh);
            raster.draw_text(line_cv, pad, pad, font_px, line, fg,
                             t.typeface.bold, t.typeface.underline, alpha);
            const double ax = x - rcx; // line anchor relative to centre
            const double ay = top - rcy;
            for (int dy = 0; dy < lh; ++dy)
            {
                for (int dx = 0; dx < lw; ++dx)
                {
                    const unsigned char *s =
                        &line_cv.px[(static_cast<std::size_t>(dy) * lw + dx) * 4];
                    const int a = s[3];
                    if (a == 0)
                        continue;
                    const double ox = dx - pad;
                    const double oy = dy - pad;
                    const double tx = rcx + ax * rca - ay * rsa +
                                     ox * rca - oy * rsa;
                    const double ty = rcy + ax * rsa + ay * rca +
                                     ox * rsa + oy * rca;
                    cv.blend(static_cast<int>(std::lround(tx)),
                             static_cast<int>(std::lround(ty)),
                             color{s[0], s[1], s[2], 255}, a);
                }
            }
        }
        else
        {
            raster.draw_text(cv, x, top, font_px, line, fg,
                             t.typeface.bold, t.typeface.underline, alpha);
        }
        top += line_h;
    }
}

} // namespace png_detail
} // namespace scheda
