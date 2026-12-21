//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        png_backend.cpp
/// \brief       PNG raster backend implementation.
///
///              Rasterises laid-out pages into an RGBA pixel buffer:
///              - geometry (rectangles, lines, ellipses, rounded corners,
///                dashed strokes) is scan-line self-drawn;
///              - images (placed_image PNG sources: file paths or data
///                URIs) are decoded by png_image.cpp and bilinear-resampled
///                into their boxes;
///              - barcodes reuse barcode_layout and draw as filled rects;
///              - charts (bar/stacked/horizontal/line/pie) are drawn from
///                the aggregated placed_chart data;
///              - the PNG container uses the system zlib (deflate + crc32).
///
///              Glyph rasterisation (the FreeType faces, font resolution
///              and placed-text drawing) lives in png_text.cpp; the shared
///              raster primitives are declared in png_internal.hpp.
///
/// \version     v0.1.2
/// \author      fylu
/// \date        2026-12-13
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-13 | 0.1.0 | fylu | Initial version
/// 2026-12-13 | 0.1.1 | fylu | Split text rasterisation into png_text.cpp
/// 2026-12-16 | 0.1.2 | fylu | Rasterise placed_image (PNG decode +
///                            bilinear resample + borders), closes the
///                            last backend gap vs. SVG/PDF
//********************************************************************
#include "backends/png_backend.hpp"

#include <zlib.h>

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>

#include "backends/barcode_render.hpp"
#include "backends/png_internal.hpp"

namespace scheda {

using namespace png_detail;

namespace {

/* ─── PNG container encoding (zlib deflate + CRC32) ──────────────── */

/// Append a big-endian 32-bit value.
void push_u32(std::vector<unsigned char> &out, unsigned value)
{
    out.push_back(static_cast<unsigned char>((value >> 24) & 0xFF));
    out.push_back(static_cast<unsigned char>((value >> 16) & 0xFF));
    out.push_back(static_cast<unsigned char>((value >> 8) & 0xFF));
    out.push_back(static_cast<unsigned char>(value & 0xFF));
}

/// Append one PNG chunk: length, type, data, CRC32 over type+data.
void push_chunk(std::vector<unsigned char> &out, const char *type,
                const unsigned char *data, unsigned len)
{
    push_u32(out, len);
    const std::size_t start = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data, data + len);
    uLong crc = crc32(0L, Z_NULL, 0);
    crc = crc32(crc, out.data() + start, static_cast<uInt>(out.size() - start));
    push_u32(out, static_cast<unsigned>(crc));
}

/* ─── Shape drawing ───────────────────────────────────────────────── */

void draw_shape(const placed_shape &s, double scale, canvas &cv)
{
    const int x0 = static_cast<int>(std::floor(s.box.x * scale));
    const int y0 = static_cast<int>(std::floor(s.box.y * scale));
    const int x1 = static_cast<int>(std::floor(s.box.right() * scale));
    const int y1 = static_cast<int>(std::floor(s.box.bottom() * scale));
    const int sw = std::max(1, static_cast<int>(std::lround(s.stroke.width * scale)));
    const int fill_a = s.fill.solid ? eff_alpha(s.fill.c, s.opacity) : 0;
    const int stroke_a = s.stroke.style == line_style::none
                             ? 0
                             : eff_alpha(s.stroke.c, s.opacity);

    switch (s.shape)
    {
    case shape_type::horizontal_line:
    {
        const int y = (y0 + y1) / 2;
        if (stroke_a > 0)
            cv.hline_styled(x0, x1, y, s.stroke.c, stroke_a, sw,
                            s.stroke.style);
        break;
    }
    case shape_type::vertical_line:
    {
        const int x = (x0 + x1) / 2;
        if (stroke_a > 0)
            cv.vline_styled(y0, y1, x, s.stroke.c, stroke_a, sw,
                            s.stroke.style);
        break;
    }
    case shape_type::ellipse:
    {
        const int cx = (x0 + x1) / 2;
        const int cy = (y0 + y1) / 2;
        const int rx = std::max(1, (x1 - x0) / 2);
        const int ry = std::max(1, (y1 - y0) / 2);
        if (fill_a > 0)
            cv.fill_ellipse(cx, cy, rx, ry, s.fill.c, fill_a);
        if (stroke_a > 0)
            cv.stroke_ellipse(cx, cy, rx, ry, s.stroke.c, stroke_a, sw);
        break;
    }
    case shape_type::rectangle:
    default:
    {
        const int radius =
            static_cast<int>(std::lround(s.corner_radius * scale));
        if (fill_a > 0)
            cv.fill_round_rect(x0, y0, x1, y1, radius, s.fill.c, fill_a);
        if (stroke_a > 0)
        {
            // Outline: four styled edges (rounded corners degrade to a
            // plain rect outline, matching the SVG backend's corners).
            cv.hline_styled(x0, x1, y0, s.stroke.c, stroke_a, sw,
                            s.stroke.style);
            cv.hline_styled(x0, x1, y1, s.stroke.c, stroke_a, sw,
                            s.stroke.style);
            cv.vline_styled(y0, y1, x0, s.stroke.c, stroke_a, sw,
                            s.stroke.style);
            cv.vline_styled(y0, y1, x1, s.stroke.c, stroke_a, sw,
                            s.stroke.style);
        }
        break;
    }
    }
}

/* ─── Placed image drawing ───────────────────────────────────────── */

/// Bilinear sample of `img` at (sx, sy) into the four channels. Source
/// coordinates are clamped to the pixel edges, so sampling outside the
/// image (from the 0.5-offset mapping) never reads past the buffer.
void sample_bilinear(const decoded_png &img, double sx, double sy, int &r,
                     int &g, int &b, int &a)
{
    const int xf = static_cast<int>(std::floor(sx));
    const int yf = static_cast<int>(std::floor(sy));
    const double fx = sx - xf;
    const double fy = sy - yf;
    const int xa = std::max(0, std::min(img.w - 1, xf));
    const int xb = std::max(0, std::min(img.w - 1, xf + 1));
    const int ya = std::max(0, std::min(img.h - 1, yf));
    const int yb = std::max(0, std::min(img.h - 1, yf + 1));
    const unsigned char *p00 =
        &img.rgba[(static_cast<std::size_t>(ya) * img.w + xa) * 4];
    const unsigned char *p10 =
        &img.rgba[(static_cast<std::size_t>(ya) * img.w + xb) * 4];
    const unsigned char *p01 =
        &img.rgba[(static_cast<std::size_t>(yb) * img.w + xa) * 4];
    const unsigned char *p11 =
        &img.rgba[(static_cast<std::size_t>(yb) * img.w + xb) * 4];
    const auto lerp = [](double v0, double v1, double t) {
        return v0 + (v1 - v0) * t;
    };
    r = static_cast<int>(std::lround(
        lerp(lerp(p00[0], p10[0], fx), lerp(p01[0], p11[0], fx), fy)));
    g = static_cast<int>(std::lround(
        lerp(lerp(p00[1], p10[1], fx), lerp(p01[1], p11[1], fx), fy)));
    b = static_cast<int>(std::lround(
        lerp(lerp(p00[2], p10[2], fx), lerp(p01[2], p11[2], fx), fy)));
    a = static_cast<int>(std::lround(
        lerp(lerp(p00[3], p10[3], fx), lerp(p01[3], p11[3], fx), fy)));
}

/// Draw one placed image: the optional background, the decoded pixels
/// fitted into the box (keep_aspect_ratio/center mirror the PDF backend's
/// fit semantics, otherwise a plain stretch) and the frame borders.
void draw_placed_image(const placed_image &im, double scale, canvas &cv)
{
    if (im.source.empty())
        return;
    decoded_png img;
    string error;
    if (!load_png_pixels(im.source, img, error))
    {
        std::fprintf(stderr, "scheda: PNG image skipped: %s (%s)\n",
                     error.c_str(), im.source.c_str());
        return;
    }

    const int x0 = static_cast<int>(std::floor(im.box.x * scale));
    const int y0 = static_cast<int>(std::floor(im.box.y * scale));
    const int x1 = static_cast<int>(std::floor(im.box.right() * scale));
    const int y1 = static_cast<int>(std::floor(im.box.bottom() * scale));
    const int tw = std::max(1, x1 - x0);
    const int th = std::max(1, y1 - y0);

    if (im.style.background_mode == 1)
        cv.fill_rect(x0, y0, x0 + tw - 1, y0 + th - 1,
                     im.style.background_color,
                     eff_alpha(im.style.background_color, im.style.opacity));

    // Fit: keep_aspect_ratio scales to the largest box-fitting size and
    // optionally centres it; otherwise the pixels stretch to the box.
    int dx = x0;
    int dy = y0;
    int dw = tw;
    int dh = th;
    if (im.keep_aspect_ratio)
    {
        const double s = std::min(static_cast<double>(tw) / img.w,
                                  static_cast<double>(th) / img.h);
        dw = std::max(1, static_cast<int>(std::lround(img.w * s)));
        dh = std::max(1, static_cast<int>(std::lround(img.h * s)));
        if (im.center)
        {
            dx = x0 + (tw - dw) / 2;
            dy = y0 + (th - dh) / 2;
        }
    }

    // Bilinear resample with the item opacity folded into each pixel's
    // source-over blend.
    const int item_a =
        std::max(0, std::min(255, im.style.opacity * 255 / 100));
    const double sx_step = static_cast<double>(img.w) / dw;
    const double sy_step = static_cast<double>(img.h) / dh;
    for (int py = 0; py < dh; ++py)
    {
        const double sy = (py + 0.5) * sy_step - 0.5;
        for (int px = 0; px < dw; ++px)
        {
            const double sx = (px + 0.5) * sx_step - 0.5;
            int r = 0;
            int g = 0;
            int b = 0;
            int a = 0;
            sample_bilinear(img, sx, sy, r, g, b, a);
            const int alpha = a * item_a / 255;
            if (alpha > 0)
                cv.blend(dx + px, dy + py,
                         color{static_cast<unsigned char>(r),
                               static_cast<unsigned char>(g),
                               static_cast<unsigned char>(b), 255},
                         alpha);
        }
    }

    // Borders on the outer box (the same four-edge scheme as the PDF/SVG
    // backends).
    const int ba = eff_alpha(im.style.border_color, im.style.opacity);
    const int bw = std::max(
        1, static_cast<int>(std::lround(im.style.border_line_size * scale)));
    const line_style ls = static_cast<line_style>(im.style.border_style);
    if ((im.style.borders & border_side::top) != 0)
        cv.hline_styled(x0, x0 + tw - 1, y0, im.style.border_color, ba, bw,
                        ls);
    if ((im.style.borders & border_side::bottom) != 0)
        cv.hline_styled(x0, x0 + tw - 1, y0 + th - 1, im.style.border_color,
                        ba, bw, ls);
    if ((im.style.borders & border_side::left) != 0)
        cv.vline_styled(y0, y0 + th - 1, x0, im.style.border_color, ba, bw,
                        ls);
    if ((im.style.borders & border_side::right) != 0)
        cv.vline_styled(y0, y0 + th - 1, x0 + tw - 1, im.style.border_color,
                        ba, bw, ls);
}

/* ─── Placed barcode drawing ──────────────────────────────────────── */

void draw_placed_barcode(const placed_barcode &bc, double scale, canvas &cv,
                         text_raster &raster)
{
    barcode_draw bd;
    string error;
    if (!barcode_layout(bc, bd, error))
        return;
    const color fg = bc.foreground;
    for (const rect &bar : bd.bars)
    {
        cv.fill_rect(static_cast<int>(std::floor(bar.x * scale)),
                     static_cast<int>(std::floor(bar.y * scale)),
                     static_cast<int>(std::floor(bar.right() * scale)),
                     static_cast<int>(std::floor(bar.bottom() * scale)), fg,
                     255);
    }
    if (bc.show_text && !bd.text.empty())
    {
        const double font_px = 7.0 * scale;
        const double adv = raster.measure(bd.text, font_px, false);
        const int tx = static_cast<int>(std::floor(bd.text_area.x * scale) +
                                        (bd.text_area.w * scale - adv) / 2.0);
        const int ty = static_cast<int>(std::floor(bd.text_area.y * scale));
        raster.draw_text(cv, tx, ty, font_px, bd.text, fg, false, false);
    }
}

/* ─── Placed chart drawing ────────────────────────────────────────── */

/// Draw a placed chart from its aggregated data. Bar/stacked/horizontal
/// families draw labelled axes; line draws polylines; pie draws wedges and
/// a swatch legend.
void draw_placed_chart(const placed_chart &ch, double scale, canvas &cv,
                       text_raster &raster)
{
    if (ch.categories.empty() || ch.series.empty())
        return;

    const int bx = static_cast<int>(std::floor(ch.box.x * scale));
    const int by = static_cast<int>(std::floor(ch.box.y * scale));
    const int bw = std::max(1, static_cast<int>(std::floor(ch.box.w * scale)));
    const int bh = std::max(1, static_cast<int>(std::floor(ch.box.h * scale)));

    const color axis_c = color::rgb(90, 90, 90);
    const double label_px = 8.0 * scale;
    const int title_h = ch.title.empty() ? 0 : static_cast<int>(std::lround(14.0 * scale));
    const int legend_h = ch.show_legend && !ch.series.front().name.empty()
                             ? static_cast<int>(ch.series.size()) *
                                   static_cast<int>(std::lround(12.0 * scale))
                             : 0;
    const int axis_label_h = static_cast<int>(std::lround(12.0 * scale));
    const int left_axis_w = 34;

    const int plot_x = bx + left_axis_w;
    const int plot_y = by + title_h;
    // 8 pt right inset, like the PDF/SVG backends: otherwise the longest
    // horizontal_bar sits flush against the box edge (wbar == plot_w at
    // v == max), which reads as the bar overflowing the container.
    const int plot_w = std::max(
        1, bw - left_axis_w - static_cast<int>(std::lround(8.0 * scale)));
    const int plot_h = std::max(1, bh - title_h - legend_h - axis_label_h);
    const int base_y = plot_y + plot_h;

    // Axis lines.
    cv.hline(plot_x - 4, plot_x + plot_w, base_y, axis_c, 255, 1);
    cv.vline(plot_y, base_y, plot_x - 4, axis_c, 255, 1);

    // Series colours: first series uses the item colour, the rest share
    // the palette used by make_chart.
    const color k_palette[] = {
        color::rgb(52, 152, 219),  color::rgb(231, 76, 60),
        color::rgb(46, 204, 113),  color::rgb(155, 89, 182),
        color::rgb(241, 196, 15),  color::rgb(230, 126, 34),
        color::rgb(26, 188, 156),
    };
    const auto series_color = [&](std::size_t i) -> color {
        if (i == 0)
            return ch.series_color;
        return k_palette[(i - 1) % (sizeof(k_palette) / sizeof(k_palette[0]))];
    };

    const std::size_t n_cat = ch.categories.size();
    const std::size_t n_ser = ch.series.size();

    // Global maximum: sum per category for stacked bars, single value
    // maximum for everything else (matches the PDF backend's chart_max /
    // chart_stacked_max semantics so both backends scale identically).
    double max_v = 0.0;
    if (ch.type == chart_type::stacked_bar)
    {
        for (std::size_t c = 0; c < n_cat; ++c)
        {
            double sum = 0.0;
            for (std::size_t s = 0; s < n_ser; ++s)
                sum += ch.series[s].values.size() > c ? ch.series[s].values[c]
                                                      : 0.0;
            if (sum > max_v)
                max_v = sum;
        }
    }
    else
    {
        for (const auto &s : ch.series)
            for (const double v : s.values)
                if (v > max_v)
                    max_v = v;
    }
    if (max_v <= 0.0)
        max_v = 1.0;

    if (ch.type == chart_type::pie)
    {
        // Pie: wedges of the first series around the plot centre.
        const int cx = plot_x + plot_w / 2;
        const int cy = plot_y + plot_h / 2;
        const int radius = std::max(1, std::min(plot_w, plot_h) / 2 - 4);
        double total = 0.0;
        for (double v : ch.series[0].values)
            total += std::max(0.0, v);
        if (total <= 0.0)
            return;
        double angle = 0.0;
        for (std::size_t i = 0; i < ch.series[0].values.size() &&
                                 i < n_cat; ++i)
        {
            const double v = std::max(0.0, ch.series[0].values[i]);
            const double span = v / total * 360.0;
            cv.fill_pie(cx, cy, radius, angle, angle + span,
                        series_color(i), 255);
            angle += span;
        }
    }
    else if (ch.type == chart_type::line)
    {
        // Line: one polyline per series with dot markers.
        const double slot = plot_w / static_cast<double>(n_cat);
        for (std::size_t s = 0; s < n_ser; ++s)
        {
            const color c = series_color(s);
            const auto &vals = ch.series[s].values;
            for (std::size_t i = 0; i < n_cat && i < vals.size(); ++i)
            {
                const int x = plot_x + static_cast<int>((i + 0.5) * slot);
                const int y = base_y - static_cast<int>(vals[i] / max_v * plot_h);
                cv.fill_ellipse(x, y, 2, 2, c, 255);
                if (i + 1 < n_cat && i + 1 < vals.size())
                {
                    const int x2 = plot_x +
                                   static_cast<int>((i + 1.5) * slot);
                    const int y2 = base_y - static_cast<int>(
                                                vals[i + 1] / max_v * plot_h);
                    // Bresenham line.
                    int dx = std::abs(x2 - x);
                    const int sx = x < x2 ? 1 : -1;
                    int dy = -std::abs(y2 - y);
                    const int sy = y < y2 ? 1 : -1;
                    int err = dx + dy;
                    int px = x;
                    int py = y;
                    while (true)
                    {
                        cv.blend(px, py, c, 255);
                        if (px == x2 && py == y2)
                            break;
                        const int e2 = 2 * err;
                        if (e2 >= dy)
                        {
                            err += dy;
                            px += sx;
                        }
                        if (e2 <= dx)
                        {
                            err += dx;
                            py += sy;
                        }
                    }
                }
            }
        }
    }
    else if (ch.type == chart_type::scatter)
    {
        // Scatter: dot per value (x = category slot, y = value), no lines.
        const double slot = plot_w / static_cast<double>(n_cat);
        for (std::size_t s = 0; s < n_ser; ++s)
        {
            const color c = series_color(s);
            const auto &vals = ch.series[s].values;
            for (std::size_t i = 0; i < n_cat && i < vals.size(); ++i)
            {
                const int x = plot_x + static_cast<int>((i + 0.5) * slot);
                const int y = base_y - static_cast<int>(vals[i] / max_v * plot_h);
                cv.fill_ellipse(x, y, 3, 3, c, 255);
            }
        }
    }
    else if (ch.type == chart_type::horizontal_bar)
    {
        // Horizontal grouped bars: categories on the Y axis.
        const double slot = plot_h / static_cast<double>(n_cat);
        const double bar_h =
            std::max(2.0, slot / (n_ser + 1) * 0.8);
        for (std::size_t c = 0; c < n_cat; ++c)
        {
            const int y0 = plot_y + static_cast<int>((c + 0.5) * slot - bar_h / 2);
            for (std::size_t s = 0; s < n_ser; ++s)
            {
                const double v = ch.series[s].values.size() > c
                                     ? ch.series[s].values[c]
                                     : 0.0;
                const int wbar = static_cast<int>(v / max_v * plot_w);
                const int ys = y0 + static_cast<int>((n_ser - 1 - s) * (bar_h / n_ser));
                if (wbar > 0)
                    cv.fill_rect(plot_x, ys, plot_x + wbar - 1,
                                 ys + static_cast<int>(bar_h / n_ser) - 1,
                                 series_color(s), 255);
            }
            raster.draw_text(cv, plot_x - left_axis_w + 2, y0,
                             label_px, ch.categories[c], axis_c, false, false);
        }
    }
    else
    {
        // Vertical bars: grouped (bar) or stacked (stacked_bar).
        const double slot = plot_w / static_cast<double>(n_cat);
        for (std::size_t c = 0; c < n_cat; ++c)
        {
            const double unit =
                ch.type == chart_type::stacked_bar
                    ? slot * 0.6
                    : slot / (n_ser + 1);
            const double bar_w = std::max(2.0, unit * 0.8);
            double acc = 0.0;
            for (std::size_t s = 0; s < n_ser; ++s)
            {
                const double v = ch.series[s].values.size() > c
                                     ? ch.series[s].values[c]
                                     : 0.0;
                const int hbar = static_cast<int>(v / max_v * plot_h);
                const int xb = ch.type == chart_type::stacked_bar
                                   ? plot_x + static_cast<int>((c + 0.5) * slot - bar_w / 2)
                                   : plot_x + static_cast<int>((c + 0.5) * slot -
                                                (n_ser * unit) / 2 + s * unit +
                                                (unit - bar_w) / 2);
                const int yb = base_y - hbar - static_cast<int>(acc / max_v * plot_h);
                if (hbar > 0)
                    cv.fill_rect(xb, yb, xb + static_cast<int>(bar_w) - 1,
                                 base_y - static_cast<int>(acc / max_v * plot_h) - 1,
                                 series_color(s), 255);
                acc += v;
            }
            raster.draw_text(cv, plot_x + static_cast<int>((c + 0.5) * slot - 4),
                             base_y + 2, label_px, ch.categories[c], axis_c,
                             false, false);
        }
    }

    // Title.
    if (!ch.title.empty())
        raster.draw_text(cv, plot_x, by, 12.0 * scale, ch.title, axis_c,
                         false, false);

    // Legend: colour swatch + name, one per series.
    if (ch.show_legend && !ch.series.front().name.empty())
    {
        const int row_h = static_cast<int>(std::lround(12.0 * scale));
        const int ly = plot_y + plot_h + 2;
        for (std::size_t s = 0; s < n_ser; ++s)
        {
            const int y = ly + static_cast<int>(s) * row_h;
            cv.fill_rect(plot_x, y + 1, plot_x + 8, y + 8, series_color(s),
                         255);
            raster.draw_text(cv, plot_x + 12, y, label_px,
                             ch.series[s].name, axis_c, false, false);
        }
    }
}

} // namespace

/* ─── Public API ──────────────────────────────────────────────────── */

bool render_png_pixels(const rendered_page &page, double scale,
                       const string &cjk_font_path,
                       const string &ascii_font_path, int &out_w, int &out_h,
                       std::vector<unsigned char> &out_rgba)
{
    if (scale <= 0.0 || scale > 64.0)
        return false;
    const double pw = page.page_size.w * scale;
    const double ph = page.page_size.h * scale;
    // Preflight in double before any int cast. Cap the pixel budget: a
    // large page at a high scale (e.g. A4 at 64 is ~8 GB of RGBA) would
    // exhaust memory; 50 MP ≈ 200 MB covers A4 up to scale ~10 — far
    // beyond 300 dpi print resolution. A side beyond INT_MAX would
    // overflow the cast, so reject that independently of the budget.
    const double megapixels = pw * ph / 1.0e6;
    if (megapixels > 50.0 || pw > INT_MAX || ph > INT_MAX)
        return false;
    const int w = std::max(1, static_cast<int>(std::ceil(pw)));
    const int h = std::max(1, static_cast<int>(std::ceil(ph)));
    canvas cv(w, h);

    // Opaque white page background.
    cv.fill_rect(0, 0, w - 1, h - 1, color::rgb(255, 255, 255), 255);

    // Font faces: explicit paths first, then well-known system locations.
    const string latin_path =
        resolve_font(ascii_font_path, k_latin_candidates,
                     static_cast<int>(sizeof(k_latin_candidates) /
                                      sizeof(k_latin_candidates[0])));
    const string cjk_path =
        resolve_font(cjk_font_path, k_cjk_candidates,
                     static_cast<int>(sizeof(k_cjk_candidates) /
                                      sizeof(k_cjk_candidates[0])));
    text_raster raster;
    raster.open(latin_path, cjk_path);

    // Draw order mirrors the SVG/PDF backends: shapes first, then images,
    // barcodes, charts and text on top.
    for (const placed_shape &s : page.shapes)
        draw_shape(s, scale, cv);
    for (const placed_image &im : page.images)
        draw_placed_image(im, scale, cv);
    for (const placed_barcode &b : page.barcodes)
        draw_placed_barcode(b, scale, cv, raster);
    for (const placed_chart &c : page.charts)
        draw_placed_chart(c, scale, cv, raster);
    // Plugin-owned elements: dashed placeholder frame + tag label, so a
    // static export keeps the box visible like the SVG/PDF backends.
    for (const placed_plugin &p : page.plugins)
    {
        placed_shape frame;
        frame.box = p.box;
        frame.shape = shape_type::rectangle;
        frame.stroke.c = color::rgb(154, 160, 166);
        frame.stroke.width = 0.5;
        frame.stroke.style = line_style::dashed;
        frame.fill.solid = false;
        draw_shape(frame, scale, cv);
        placed_text label;
        label.box = rect{p.box.x + 2, p.box.y + 1, p.box.w - 4, 10};
        label.content_box = label.box;
        label.text = "[" + p.tag + "]";
        label.plain = label.text;
        label.typeface.size_pt = 8;
        label.foreground = color::rgb(154, 160, 166);
        label.halign = static_cast<int>(alignment::left);
        label.valign = static_cast<int>(alignment::top);
        draw_placed_text(label, scale, cv, raster);
    }
    for (const placed_text &t : page.texts)
        draw_placed_text(t, scale, cv, raster);

    raster.close();

    out_w = w;
    out_h = h;
    out_rgba = std::move(cv.px);
    return true;
}

std::vector<unsigned char> encode_png(int w, int h,
                                      const unsigned char *rgba)
{
    std::vector<unsigned char> out;
    if (w <= 0 || h <= 0 || rgba == nullptr)
        return out;

    // Signature.
    static const unsigned char k_signature[] = {0x89, 'P', 'N', 'G', 0x0D,
                                                0x0A, 0x1A, 0x0A};
    out.insert(out.end(), k_signature, k_signature + sizeof(k_signature));

    // IHDR: width, height, bit depth 8, colour type 6 (RGBA), no
    // interlace.
    unsigned char ihdr[13];
    ihdr[0] = static_cast<unsigned char>((w >> 24) & 0xFF);
    ihdr[1] = static_cast<unsigned char>((w >> 16) & 0xFF);
    ihdr[2] = static_cast<unsigned char>((w >> 8) & 0xFF);
    ihdr[3] = static_cast<unsigned char>(w & 0xFF);
    ihdr[4] = static_cast<unsigned char>((h >> 24) & 0xFF);
    ihdr[5] = static_cast<unsigned char>((h >> 16) & 0xFF);
    ihdr[6] = static_cast<unsigned char>((h >> 8) & 0xFF);
    ihdr[7] = static_cast<unsigned char>(h & 0xFF);
    ihdr[8] = 8;
    ihdr[9] = 6;
    ihdr[10] = 0;
    ihdr[11] = 0;
    ihdr[12] = 0;
    push_chunk(out, "IHDR", ihdr, sizeof(ihdr));

    // Raw scanlines: filter byte 0 + w*4 bytes each.
    const std::size_t row_bytes = static_cast<std::size_t>(w) * 4;
    std::vector<unsigned char> raw(static_cast<std::size_t>(h) *
                                   (row_bytes + 1));
    for (int y = 0; y < h; ++y)
    {
        raw[static_cast<std::size_t>(y) * (row_bytes + 1)] = 0;
        std::memcpy(raw.data() + static_cast<std::size_t>(y) * (row_bytes + 1) + 1,
                    rgba + static_cast<std::size_t>(y) * row_bytes, row_bytes);
    }

    // Deflate (system zlib).
    uLongf bound = compressBound(static_cast<uLong>(raw.size()));
    std::vector<unsigned char> deflated(bound);
    const int zrc = compress2(deflated.data(), &bound, raw.data(),
                              static_cast<uLong>(raw.size()), Z_BEST_SPEED);
    if (zrc != Z_OK)
    {
        out.clear();
        return out;
    }
    deflated.resize(bound);
    push_chunk(out, "IDAT", deflated.data(),
               static_cast<unsigned>(deflated.size()));

    push_chunk(out, "IEND", nullptr, 0);
    return out;
}

bool render_png_page(const rendered_page &page, double scale,
                     const string &cjk_font_path,
                     const string &ascii_font_path, const string &path)
{
    int w = 0;
    int h = 0;
    std::vector<unsigned char> rgba;
    if (!render_png_pixels(page, scale, cjk_font_path, ascii_font_path, w, h,
                           rgba))
        return false;
    const std::vector<unsigned char> png = encode_png(w, h, rgba.data());
    if (png.empty())
        return false;
    std::ofstream out(path.c_str(), std::ios::binary | std::ios::trunc);
    if (!out)
        return false;
    out.write(reinterpret_cast<const char *>(png.data()),
              static_cast<std::streamsize>(png.size()));
    return out.good();
}

} // namespace scheda
