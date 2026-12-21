//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        cairo_backend.cpp
/// \brief       Cairo render backend implementation.
///
///              One drawing path serves two outputs:
///                - cairo_pdf_surface   -> print-grade PDF (multi-page)
///                - cairo_image_surface -> PNG raster for screen
///                  preview on embedded targets (no window system
///                  required: draw, memcpy, show).
///
///              Text geometry intentionally reuses the shared metrics
///              in backend_text.hpp (the same approximate widths the
///              layout engine and the PDF backend use), so the three
///              outputs agree. ASCII is drawn with the cairo toy font
///              (which the PDF surface maps onto the standard-14
///              Helvetica family, so ASCII is not embedded); CJK text
///              is shaped by cairo-ft itself from the run's original
///              UTF-8 (cairo's glyph indices are not FreeType glyph
///              ids), and the PDF surface embeds a subset of that
///              font automatically.
///
///              cairo itself is LGPL-2.1 OR MPL-1.1: the build links
///              libcairo.so dynamically (never statically) so the end
///              user can replace the library - the LGPL-compliant
///              consumption mode for a closed-source binary.
///
/// \version     v0.1.4
/// \author      fylu
/// \date        2026-12-14
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-14 | 0.1.0 | fylu | Initial version
/// 2026-12-18 | 0.1.1 | fylu | Base64 decode folded into common
///                           (util/base64.hpp)
/// 2026-12-21 | 0.1.2 | fylu | include <cmath>: std::cos/std::sin
///                           (page curl effect) were relying on a
///                           transitive header
/// 2026-12-21 | 0.1.3 | fylu | cairo preview parity with the native PNG
///                           backend: NEAREST filter for tiny image
///                           sources (solid swatches, no radial fade)
///                           and L-shaped bar/line chart axis lines
/// 2026-12-21 | 0.1.4 | fylu | CJK runs draw through cairo_show_text on
///                           the run's original UTF-8: cairo-ft glyph
///                           indices are not FreeType glyph ids, so the
///                           hand-built show_glyphs painted blanks
//********************************************************************
#include "backends/cairo_backend.hpp"

#ifdef SCHEDA_BACKEND_CAIRO
#include "util/base64.hpp"

#include <cairo.h>
#include <cairo-ft.h>
#include <cairo-pdf.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>

#include "backends/backend_text.hpp"
#include "backends/barcode_render.hpp"

namespace scheda {

using backend_text::anchor_x;
using backend_text::baseline_y;
using backend_text::plain_text;
using backend_text::runs_total_width;
using backend_text::split_runs;
using backend_text::text_run;
using backend_text::ttf_font;

namespace {

// ── helpers ─────────────────────────────────────────────────────────

/// Source colour: `alpha01` folds the element opacity into the colour.
void cr_rgba(cairo_t *cr, const color &c, double alpha01)
{
    cairo_set_source_rgba(cr, c.r / 255.0, c.g / 255.0, c.b / 255.0,
                          alpha01 * (c.a / 255.0));
}

/// Stroke setup for a pen: width plus the PDF backend's dash patterns.
void cr_pen(cairo_t *cr, const pen &p)
{
    cairo_set_line_width(cr, p.width);
    switch (p.style)
    {
    case line_style::dashed:
    {
        const double d[] = {4.0, 3.0};
        cairo_set_dash(cr, d, 2, 0.0);
        break;
    }
    case line_style::dotted:
    {
        const double d[] = {1.0, 2.0};
        cairo_set_dash(cr, d, 2, 0.0);
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        break;
    }
    case line_style::dash_dot:
    {
        const double d[] = {5.0, 3.0, 1.0, 3.0};
        cairo_set_dash(cr, d, 4, 0.0);
        break;
    }
    case line_style::dash_dot_dot:
    {
        const double d[] = {5.0, 3.0, 1.0, 3.0, 1.0, 3.0};
        cairo_set_dash(cr, d, 6, 0.0);
        break;
    }
    default:
        cairo_set_dash(cr, nullptr, 0, 0.0);
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
        break;
    }
}

/// Stroke setup for a plain line width (borders, underlines).
void cr_line_width(cairo_t *cr, double w)
{
    cairo_set_line_width(cr, w);
    cairo_set_dash(cr, nullptr, 0, 0.0);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
}

/// Rounded-rectangle path (r <= 0 falls back to a plain rectangle).
void cr_rect_path(cairo_t *cr, double x, double y, double w, double h,
                  double r)
{
    if (r <= 0.0)
    {
        cairo_rectangle(cr, x, y, w, h);
        return;
    }
    const double rr =
        r < (w < h ? w : h) / 2.0 ? r : (w < h ? w : h) / 2.0;
    const double x0 = x, x1 = x + w, y0 = y, y1 = y + h;
    cairo_move_to(cr, x0 + rr, y0);
    cairo_line_to(cr, x1 - rr, y0);
    cairo_arc(cr, x1 - rr, y0 + rr, rr, -3.141592653589793 / 2.0, 0.0);
    cairo_line_to(cr, x1, y1 - rr);
    cairo_arc(cr, x1 - rr, y1 - rr, rr, 0.0, 3.141592653589793 / 2.0);
    cairo_line_to(cr, x0 + rr, y1);
    cairo_arc(cr, x0 + rr, y1 - rr, rr, 3.141592653589793 / 2.0,
              3.141592653589793);
    cairo_line_to(cr, x0, y0 + rr);
    cairo_arc(cr, x0 + rr, y0 + rr, rr, 3.141592653589793,
              3.141592653589793 * 1.5);
    cairo_close_path(cr);
}

/// Ellipse path: unit circle under a non-uniform scale transform.
void cr_ellipse_path(cairo_t *cr, double cx, double cy, double rx,
                     double ry)
{
    cairo_save(cr);
    cairo_translate(cr, cx, cy);
    cairo_scale(cr, rx, ry);
    cairo_arc(cr, 0.0, 0.0, 1.0, 0.0, 2.0 * 3.141592653589793);
    cairo_restore(cr);
}

/// Background fill (background_mode 1 = opaque, else transparent).
void cr_background(cairo_t *cr, const rect &box, const placed_style &s,
                   double alpha01)
{
    if (s.background_mode != 1)
        return;
    cr_rgba(cr, s.background_color, alpha01);
    cairo_rectangle(cr, box.x, box.y, box.w, box.h);
    cairo_fill(cr);
}

/// Border lines for the four sides selected by `borders`.
void cr_borders(cairo_t *cr, const rect &box, const placed_style &s,
                double alpha01)
{
    if (s.borders == 0)
        return;
    cr_rgba(cr, s.border_color, alpha01);
    cr_line_width(cr, s.border_line_size);
    const double x0 = box.x;
    const double x1 = box.right();
    const double y0 = box.y;
    const double y1 = box.bottom();
    auto line = [&](double ax, double ay, double bx, double by) {
        cairo_move_to(cr, ax, ay);
        cairo_line_to(cr, bx, by);
        cairo_stroke(cr);
    };
    if ((s.borders & border_side::top) != 0)
        line(x0, y0, x1, y0);
    if ((s.borders & border_side::bottom) != 0)
        line(x0, y1, x1, y1);
    if ((s.borders & border_side::left) != 0)
        line(x0, y0, x0, y1);
    if ((s.borders & border_side::right) != 0)
        line(x1, y0, x1, y1);
}

// ── text ────────────────────────────────────────────────────────────

/// Draw one visual line of `t` at baseline `line_y` (top-origin).
/// ASCII runs use the cairo toy font (standard-14 Helvetica in the PDF
/// surface); CJK runs hand their original UTF-8 to cairo_show_text, so
/// cairo-ft shapes them itself - only the metrics come from
/// backend_text, keeping the line in agreement with the layout engine.
/// Returns the line's geometry (for the underline pass).
void cr_text_line(cairo_t *cr, const placed_text &t, const ttf_font *cjk,
                  cairo_font_face_t *cjk_face, const string &line,
                  double line_y, double &out_x, double &out_width,
                  double &out_y)
{
    const std::vector<text_run> runs = split_runs(t, cjk, line);
    const double width = runs_total_width(runs);
    const double x = anchor_x(t, width);
    out_x = x;
    out_width = width;
    out_y = line_y;

    const double em = t.typeface.size_pt;
    double run_x = 0.0;
    for (const text_run &run : runs)
    {
        if (run.cjk)
        {
            cairo_set_font_face(cr, cjk_face);
            cairo_set_font_size(cr, em);
            // cairo-ft glyph indices are not FreeType glyph ids, so a
            // hand-built show_glyphs array would paint nothing (or
            // .notdef boxes). Hand the run's original UTF-8 to cairo
            // and let it shape the text itself.
            cairo_move_to(cr, x + run_x, line_y);
            cairo_show_text(cr, run.utf8.c_str());
        }
        else
        {
            cairo_select_font_face(
                cr, "sans",
                t.typeface.italic ? CAIRO_FONT_SLANT_ITALIC
                                  : CAIRO_FONT_SLANT_NORMAL,
                t.typeface.bold ? CAIRO_FONT_WEIGHT_BOLD
                                : CAIRO_FONT_WEIGHT_NORMAL);
            cairo_set_font_size(cr, em);
            cairo_move_to(cr, x + run_x, line_y);
            cairo_show_text(cr, run.payload.c_str());
        }
        run_x += run.width_pt;
    }
}

/// Draw a placed text element: background, lines (rotated around the
/// box centre when angled), underline, borders. The whole element is
/// painted as one translucency group when opacity < 100, matching the
/// native PDF backend's per-element ExtGState wrapping.
void cr_text(cairo_t *cr, const placed_text &t, const ttf_font *cjk,
             cairo_font_face_t *cjk_face)
{
    const double alpha01 = t.style.opacity / 100.0;
    const bool group = t.style.opacity < 100;
    if (group)
        cairo_push_group(cr);

    cr_background(cr, t.box, t.style, 1.0);

    const string &plain = plain_text(t);
    std::vector<string> lines;
    {
        std::size_t start = 0;
        while (start <= plain.size())
        {
            const std::size_t nl = plain.find('\n', start);
            lines.push_back(
                plain.substr(start, nl == string::npos ? string::npos
                                                       : nl - start));
            if (nl == string::npos)
                break;
            start = nl + 1;
        }
    }

    const double line_h = t.typeface.size_pt * 1.4;
    double line_y = baseline_y(t);
    if (lines.size() > 1)
    {
        // Multi-line block: align the whole block inside the box.
        const double asc = t.typeface.size_pt * 0.72;
        const double block_h = lines.size() * line_h;
        if (t.valign == static_cast<int>(alignment::vcenter))
            line_y = t.content_box.y + t.content_box.h / 2.0 - block_h / 2.0 +
                     asc;
        else if (t.valign == static_cast<int>(alignment::bottom))
            line_y = t.content_box.y + t.content_box.h - block_h + asc;
        else
            line_y = t.content_box.y + asc;
    }

    struct line_geo
    {
        double x = 0.0;
        double width = 0.0;
        double y = 0.0;
    };
    std::vector<line_geo> geos;
    geos.reserve(lines.size());

    // Rotation around the item box centre: T(c) * R(a) * T(-c).
    const double rad = t.angle * 3.14159265358979323846 / 180.0;
    if (t.angle != 0.0)
    {
        cairo_translate(cr, t.box.x + t.box.w / 2.0,
                        t.box.y + t.box.h / 2.0);
        cairo_rotate(cr, rad);
        cairo_translate(cr, -(t.box.x + t.box.w / 2.0),
                        -(t.box.y + t.box.h / 2.0));
    }

    cr_rgba(cr, t.foreground, 1.0);
    for (const string &line : lines)
    {
        line_geo g;
        cr_text_line(cr, t, cjk, cjk_face, line, line_y, g.x, g.width,
                     g.y);
        geos.push_back(g);
        line_y += line_h;
    }

    if (t.typeface.underline)
    {
        cr_rgba(cr, t.foreground, 1.0);
        cr_line_width(cr, t.typeface.size_pt * 0.06);
        for (const line_geo &g : geos)
        {
            const double uy = g.y + t.typeface.size_pt * 0.12;
            cairo_move_to(cr, g.x, uy);
            cairo_line_to(cr, g.x + g.width, uy);
            cairo_stroke(cr);
        }
    }

    cr_borders(cr, t.box, t.style, 1.0);

    if (group)
    {
        cairo_pop_group_to_source(cr);
        cairo_paint_with_alpha(cr, alpha01);
    }
}

// ── shapes ──────────────────────────────────────────────────────────

void cr_shape(cairo_t *cr, const placed_shape &s)
{
    const double alpha01 = s.opacity / 100.0;
    cairo_save(cr);

    switch (s.shape)
    {
    case shape_type::horizontal_line:
    {
        if (s.stroke.style != line_style::none)
        {
            const double y = s.box.y + s.box.h / 2.0;
            cr_rgba(cr, s.stroke.c, alpha01);
            cr_pen(cr, s.stroke);
            cairo_move_to(cr, s.box.x, y);
            cairo_line_to(cr, s.box.right(), y);
            cairo_stroke(cr);
        }
        cairo_restore(cr);
        return;
    }
    case shape_type::vertical_line:
    {
        if (s.stroke.style != line_style::none)
        {
            const double x = s.box.x + s.box.w / 2.0;
            cr_rgba(cr, s.stroke.c, alpha01);
            cr_pen(cr, s.stroke);
            cairo_move_to(cr, x, s.box.y);
            cairo_line_to(cr, x, s.box.bottom());
            cairo_stroke(cr);
        }
        cairo_restore(cr);
        return;
    }
    default:
        break;
    }

    const bool do_fill = s.fill.solid;
    const bool do_stroke = s.stroke.style != line_style::none;
    if (!do_fill && !do_stroke)
    {
        cairo_restore(cr);
        return;
    }

    if (s.shape == shape_type::ellipse)
        cr_ellipse_path(cr, s.box.x + s.box.w / 2.0,
                        s.box.y + s.box.h / 2.0, s.box.w / 2.0,
                        s.box.h / 2.0);
    else
        cr_rect_path(cr, s.box.x, s.box.y, s.box.w, s.box.h,
                     s.corner_radius);

    if (do_fill)
        cr_rgba(cr, s.fill.c, alpha01);
    if (do_stroke)
    {
        cr_rgba(cr, s.stroke.c, alpha01);
        cr_pen(cr, s.stroke);
    }
    if (do_fill && do_stroke)
        cairo_fill_preserve(cr);
    else if (do_fill)
    {
        cairo_fill(cr);
        cairo_restore(cr);
        return;
    }
    cairo_stroke(cr);
    cairo_restore(cr);
}

// ── barcodes ────────────────────────────────────────────────────────

/// Small centered ASCII label drawn with the toy font (CJK collapses to
/// '?', matching the native PDF backend's HRT treatment).
void cr_ascii_label(cairo_t *cr, double cx, double y, double size,
                    const string &s, const color &c)
{
    string ascii;
    ascii.reserve(s.size());
    for (unsigned char ch : s)
        ascii.push_back((ch >= 0x20 && ch <= 0x7E) ? static_cast<char>(ch)
                                                    : '?');
    const double width = 0.5 * size * static_cast<double>(ascii.size());
    cr_rgba(cr, c, 1.0);
    cairo_select_font_face(cr, "sans", CAIRO_FONT_SLANT_NORMAL,
                           CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, size);
    cairo_move_to(cr, cx - width / 2.0, y);
    cairo_show_text(cr, ascii.c_str());
}

void cr_barcode(cairo_t *cr, const placed_barcode &bc)
{
    barcode_draw d;
    string err;
    if (!barcode_layout(bc, d, err))
        return;

    const double alpha01 = bc.style.opacity / 100.0;
    const bool group = bc.style.opacity < 100;
    if (group)
        cairo_push_group(cr);

    cr_background(cr, bc.box, bc.style, 1.0);

    cr_rgba(cr, bc.foreground, 1.0);
    for (const rect &r : d.bars)
    {
        cairo_rectangle(cr, r.x, r.y, r.w, r.h);
        cairo_fill(cr);
    }

    if (!d.text.empty())
        cr_ascii_label(cr, d.text_area.x + d.text_area.w / 2.0,
                       d.text_area.y + d.text_area.h - 2.0, 8.0, d.text,
                       bc.foreground);

    cr_borders(cr, bc.box, bc.style, 1.0);

    if (group)
    {
        cairo_pop_group_to_source(cr);
        cairo_paint_with_alpha(cr, alpha01);
    }
}

// ── charts ──────────────────────────────────────────────────────────

color chart_palette(std::size_t i)
{
    static const color palette[] = {
        color::rgb(52, 152, 219),  color::rgb(231, 76, 60),
        color::rgb(46, 204, 113),  color::rgb(241, 196, 15),
        color::rgb(155, 89, 182),  color::rgb(230, 126, 34),
        color::rgb(26, 188, 156),  color::rgb(149, 165, 166),
    };
    return palette[i % (sizeof(palette) / sizeof(palette[0]))];
}

double chart_max(const placed_chart &c)
{
    double m = 1.0;
    for (const chart_series &s : c.series)
        for (const double v : s.values)
            if (v > m)
                m = v;
    return m;
}

double chart_stacked_max(const placed_chart &c)
{
    double m = 1.0;
    for (std::size_t i = 0; i < c.categories.size(); ++i)
    {
        double total = 0.0;
        for (const chart_series &s : c.series)
            if (i < s.values.size())
                total += s.values[i];
        if (total > m)
            m = total;
    }
    return m;
}

/// Pie slice: line from the centre to the start angle, arc to the end
/// angle, close back through the centre.
void cr_pie_slice(cairo_t *cr, double cx, double cy, double radius,
                  double a0, double a1)
{
    cairo_move_to(cr, cx, cy);
    cairo_arc(cr, cx, cy, radius, a0, a1);
    cairo_close_path(cr);
}

/// Device pixels for a 0-100 pseudo-3D depth value (clamped at 100).
double depth_px(double depth)
{
    return (depth > 100.0 ? 100.0 : depth) * 0.16;
}

/// Colour blended 25% toward white (pseudo-3D top faces).
color lighten(const color &c)
{
    color out;
    out.a = c.a;
    out.r = static_cast<unsigned char>(c.r + (255 - c.r) * 0.25);
    out.g = static_cast<unsigned char>(c.g + (255 - c.g) * 0.25);
    out.b = static_cast<unsigned char>(c.b + (255 - c.b) * 0.25);
    return out;
}

/// Colour blended 35% toward black (pseudo-3D side faces).
color darken(const color &c)
{
    color out;
    out.a = c.a;
    out.r = static_cast<unsigned char>(c.r * 0.65);
    out.g = static_cast<unsigned char>(c.g * 0.65);
    out.b = static_cast<unsigned char>(c.b * 0.65);
    return out;
}

/// Fill a polygon from `n` x/y pairs in `pts` (top-origin coordinates).
void cr_poly_fill(cairo_t *cr, const double *pts, int n)
{
    cairo_move_to(cr, pts[0], pts[1]);
    for (int i = 2; i < n; i += 2)
        cairo_line_to(cr, pts[i], pts[i + 1]);
    cairo_close_path(cr);
    cairo_fill(cr);
}

/// Elliptical arc band: top rim along the ellipse from `a0` to `a1`,
/// bottom rim extruded downward by `d`, closed.
void cr_pie_side(cairo_t *cr, double cx, double cy, double rx, double ry,
                 double a0, double a1, double d)
{
    const int steps = 32;
    for (int k = 0; k <= steps; ++k)
    {
        const double a = a0 + (a1 - a0) * static_cast<double>(k) / steps;
        const double px = cx + rx * std::cos(a);
        const double py = cy + ry * std::sin(a);
        if (k == 0)
            cairo_move_to(cr, px, py);
        else
            cairo_line_to(cr, px, py);
    }
    for (int k = steps; k >= 0; --k)
    {
        const double a = a0 + (a1 - a0) * static_cast<double>(k) / steps;
        cairo_line_to(cr, cx + rx * std::cos(a),
                      cy + ry * std::sin(a) + d);
    }
    cairo_close_path(cr);
}

/// Elliptical sector: centre to the ellipse rim from `a0` to `a1`.
void cr_ellipse_slice(cairo_t *cr, double cx, double cy, double rx,
                      double ry, double a0, double a1)
{
    cairo_move_to(cr, cx, cy);
    const int steps = 32;
    for (int k = 0; k <= steps; ++k)
    {
        const double a = a0 + (a1 - a0) * static_cast<double>(k) / steps;
        cairo_line_to(cr, cx + rx * std::cos(a), cy + ry * std::sin(a));
    }
    cairo_close_path(cr);
}

/// Chart drawing ported from the native PDF backend (same geometry,
/// cairo top-origin coordinates so no y flip is needed). Legend names,
/// the title and axis labels are ASCII (matching the PDF backend).
void cr_chart(cairo_t *cr, const placed_chart &c)
{
    if (c.categories.empty() || c.series.empty())
        return;

    const double alpha01 = c.style.opacity / 100.0;
    const bool group = c.style.opacity < 100;
    if (group)
        cairo_push_group(cr);

    cr_background(cr, c.box, c.style, 1.0);

    if (!c.title.empty())
        cr_ascii_label(cr, c.box.x + c.box.w / 2.0, c.box.y + 12.0, 9.0,
                       c.title, color::rgb(51, 51, 51));

    const double pi = 3.14159265358979323846;
    const bool is_pie = c.type == chart_type::pie;
    const bool has_legend = c.show_legend && c.series.size() > 1 && !is_pie;
    const double top = c.title.empty() ? 6.0 : 22.0;
    const double legend_h = has_legend ? 14.0 : 0.0;
    const double bottom = is_pie ? 6.0 : 24.0;
    rect plot = c.box;
    plot.x += 26.0;
    plot.y += top + legend_h;
    plot.w -= 26.0 + 8.0;
    plot.h -= top + legend_h + bottom;
    if (plot.w < 8.0)
        plot.w = 8.0;
    if (plot.h < 8.0)
        plot.h = 8.0;

    const double n = static_cast<double>(c.categories.size());
    const double base_y = plot.bottom();

    if (has_legend)
    {
        double lx = c.box.x + 26.0;
        const double ly = c.box.y + top;
        for (std::size_t si = 0; si < c.series.size(); ++si)
        {
            cr_rgba(cr, c.series[si].fill, 1.0);
            cairo_rectangle(cr, lx, ly, 8.0, 8.0);
            cairo_fill(cr);
            cr_ascii_label(cr, lx + 12.0, ly + 7.0, 7.0,
                           c.series[si].name.substr(0, 14),
                           color::rgb(51, 51, 51));
            lx += 20.0 +
                  static_cast<double>(std::min<std::size_t>(
                      c.series[si].name.size(), 14)) * 4.4;
        }
    }

    // Axis lines (L-shaped baseline + left axis), matching the native
    // PNG backend's draw_placed_chart so bar/line/scatter charts agree
    // across backends. Drawn before the marks sit on top of nothing but
    // the plot frame; the marks are painted over the axis afterwards.
    cr_rgba(cr, color::rgb(90, 90, 90), 1.0);
    cr_line_width(cr, 1.0);
    cairo_move_to(cr, plot.x - 4.0, base_y);
    cairo_line_to(cr, plot.x + plot.w, base_y);
    cairo_move_to(cr, plot.x - 4.0, plot.y);
    cairo_line_to(cr, plot.x - 4.0, base_y);
    cairo_stroke(cr);

    if (is_pie)
    {
        const chart_series &s0 = c.series.front();
        double total = 0.0;
        for (const double v : s0.values)
            total += v;
        if (total > 0.0)
        {
            const double cx = plot.x + plot.w / 2.0;
            const double cy = plot.y + plot.h / 2.0;
            const double radius = std::min(plot.w, plot.h) / 2.0;
            // Pseudo-3D: elliptical disc with a dark side band extruded
            // downward; depth = 0 keeps the flat circular slice identical.
            const double d = c.depth > 0.0 ? depth_px(c.depth) : 0.0;
            const double ry = d > 0.0 ? std::max(2.0, radius - d) : radius;
            double angle = -pi / 2.0;
            for (std::size_t i = 0; i < c.categories.size(); ++i)
            {
                const double v =
                    i < s0.values.size() ? s0.values[i] : 0.0;
                const double sweep = v / total * 2.0 * pi;
                const color slice = chart_palette(i);
                if (d > 0.0)
                {
                    cr_rgba(cr, darken(slice), 1.0);
                    cr_pie_side(cr, cx, cy, radius, ry, angle, angle + sweep,
                                d);
                    cairo_fill(cr);
                    cr_rgba(cr, slice, 1.0);
                    cr_ellipse_slice(cr, cx, cy, radius, ry, angle,
                                     angle + sweep);
                    cairo_fill(cr);
                }
                else
                {
                    cr_rgba(cr, slice, 1.0);
                    cr_pie_slice(cr, cx, cy, radius, angle, angle + sweep);
                    cairo_fill(cr);
                }
                angle += sweep;
            }
        }
        if (group)
        {
            cairo_pop_group_to_source(cr);
            cairo_paint_with_alpha(cr, alpha01);
        }
        return;
    }

    if (c.type == chart_type::line)
    {
        const double slot = plot.w / n;
        const double cmax = chart_max(c);
        // Pseudo-3D ribbon offset (downward on screen).
        const double d = c.depth > 0.0 ? depth_px(c.depth) : 0.0;
        for (const chart_series &s : c.series)
        {
            if (d > 0.0 && c.categories.size() > 1)
            {
                cr_rgba(cr, lighten(s.fill), 1.0);
                for (std::size_t i = 0; i < c.categories.size(); ++i)
                {
                    const double v = i < s.values.size() ? s.values[i] : 0.0;
                    const double x =
                        plot.x + slot * (static_cast<double>(i) + 0.5);
                    const double y = base_y - v / cmax * plot.h;
                    if (i == 0)
                        cairo_move_to(cr, x, y);
                    else
                        cairo_line_to(cr, x, y);
                }
                for (std::size_t k = c.categories.size(); k-- > 0;)
                {
                    const double v = k < s.values.size() ? s.values[k] : 0.0;
                    const double x =
                        plot.x + slot * (static_cast<double>(k) + 0.5);
                    const double y = base_y - v / cmax * plot.h + d;
                    cairo_line_to(cr, x, y);
                }
                cairo_close_path(cr);
                cairo_fill(cr);
            }
            cr_rgba(cr, s.fill, 1.0);
            cr_line_width(cr, 1.5);
            for (std::size_t i = 0; i < c.categories.size(); ++i)
            {
                const double v = i < s.values.size() ? s.values[i] : 0.0;
                const double x =
                    plot.x + slot * (static_cast<double>(i) + 0.5);
                const double y = base_y - v / cmax * plot.h;
                if (i == 0)
                    cairo_move_to(cr, x, y);
                else
                    cairo_line_to(cr, x, y);
            }
            cairo_stroke(cr);
            for (std::size_t i = 0; i < c.categories.size(); ++i)
            {
                const double v = i < s.values.size() ? s.values[i] : 0.0;
                const double x =
                    plot.x + slot * (static_cast<double>(i) + 0.5);
                const double y = base_y - v / cmax * plot.h;
                cr_rgba(cr, s.fill, 1.0);
                cr_ellipse_path(cr, x, y, 2.5, 2.5);
                cairo_fill(cr);
            }
        }
    }
    else if (c.type == chart_type::scatter)
    {
        const double slot = plot.w / n;
        const double cmax = chart_max(c);
        // Pseudo-3D cylinders (side + bottom + top ellipse).
        const double d = c.depth > 0.0 ? depth_px(c.depth) : 0.0;
        for (const chart_series &s : c.series)
        {
            for (std::size_t i = 0; i < c.categories.size(); ++i)
            {
                const double v = i < s.values.size() ? s.values[i] : 0.0;
                const double x =
                    plot.x + slot * (static_cast<double>(i) + 0.5);
                const double y = base_y - v / cmax * plot.h;
                if (d > 0.0)
                {
                    const double ry = 2.8 * 0.55;
                    cr_rgba(cr, darken(s.fill), 1.0);
                    cr_ellipse_path(cr, x, y + d, 2.8, ry);
                    cairo_fill(cr);
                    cairo_rectangle(cr, x - 2.8, y - ry, 5.6, d + 2.0 * ry);
                    cairo_fill(cr);
                    cr_rgba(cr, s.fill, 1.0);
                    cr_ellipse_path(cr, x, y, 2.8, ry);
                    cairo_fill(cr);
                }
                else
                {
                    cr_rgba(cr, s.fill, 1.0);
                    cr_ellipse_path(cr, x, y, 2.8, 2.8);
                    cairo_fill(cr);
                }
            }
        }
    }
    else if (c.type == chart_type::stacked_bar)
    {
        const double slot = plot.w / n;
        const double bar_w = slot * 0.7;
        const double mx = chart_stacked_max(c);
        // Pseudo-3D (top-origin coordinates, dy points downward).
        const double d = c.depth > 0.0 ? depth_px(c.depth) : 0.0;
        const double dx = d * 0.5;
        const double dy = d * 0.6;
        for (std::size_t i = 0; i < c.categories.size(); ++i)
        {
            const double x =
                plot.x + slot * (static_cast<double>(i) + 0.5) - bar_w / 2.0;
            double acc = 0.0;
            color top_fill = c.series.front().fill;
            bool top_valid = false;
            for (const chart_series &s : c.series)
            {
                const double v = i < s.values.size() ? s.values[i] : 0.0;
                const double h = v / mx * plot.h;
                const double face_h = std::max(0.0, h - dy);
                const double fy = base_y + acc + dy;
                if (d > 0.0 && face_h > 0.0)
                {
                    const double side[8] = {x + bar_w, fy,
                                            x + bar_w + dx, fy - dy,
                                            x + bar_w + dx, fy + face_h,
                                            x + bar_w, fy + face_h + dy};
                    cr_rgba(cr, darken(s.fill), 1.0);
                    cr_poly_fill(cr, side, 8);
                    cr_rgba(cr, s.fill, 1.0);
                    cairo_rectangle(cr, x, fy, bar_w, face_h);
                    cairo_fill(cr);
                }
                else
                {
                    cr_rgba(cr, s.fill, 1.0);
                    cairo_rectangle(cr, x, base_y + acc, bar_w, face_h);
                    cairo_fill(cr);
                }
                acc += h;
                if (face_h > 0.0)
                {
                    top_fill = s.fill;
                    top_valid = true;
                }
            }
            if (d > 0.0 && top_valid)
            {
                const double top[8] = {x, base_y + acc,
                                       x + dx, base_y + acc - dy,
                                       x + bar_w + dx, base_y + acc - dy,
                                       x + bar_w, base_y + acc};
                cr_rgba(cr, lighten(top_fill), 1.0);
                cr_poly_fill(cr, top, 8);
            }
        }
    }
    else if (c.type == chart_type::horizontal_bar)
    {
        const double slot_h = plot.h / n;
        const double mx = chart_max(c);
        const double m = static_cast<double>(c.series.size());
        const double group_h = slot_h * 0.8;
        const double bar_h = group_h / m;
        // Pseudo-3D (top-origin coordinates, dy points downward).
        const double d = c.depth > 0.0 ? depth_px(c.depth) : 0.0;
        const double dx = d * 0.5;
        const double dy = d * 0.6;
        for (std::size_t i = 0; i < c.categories.size(); ++i)
        {
            const double group_y = plot.y + slot_h * static_cast<double>(i) +
                                   (slot_h - group_h) / 2.0;
            for (std::size_t si = 0; si < c.series.size(); ++si)
            {
                const double v = i < c.series[si].values.size()
                                     ? c.series[si].values[i]
                                     : 0.0;
                const double w = v / mx * plot.w;
                const double face_w = std::max(0.0, w - dx);
                const double y = group_y + bar_h * static_cast<double>(si);
                if (d > 0.0 && face_w > 0.0)
                {
                    const double top[8] = {plot.x, y,
                                           plot.x + dx, y + dy,
                                           plot.x + face_w + dx, y + dy,
                                           plot.x + face_w, y};
                    const double end[8] = {plot.x + face_w, y,
                                           plot.x + face_w, y + bar_h,
                                           plot.x + face_w + dx,
                                           y + bar_h + dy,
                                           plot.x + face_w + dx, y + dy};
                    cr_rgba(cr, c.series[si].fill, 1.0);
                    cairo_rectangle(cr, plot.x, y, face_w, bar_h);
                    cairo_fill(cr);
                    cr_rgba(cr, darken(c.series[si].fill), 1.0);
                    cr_poly_fill(cr, end, 8);
                    cr_rgba(cr, lighten(c.series[si].fill), 1.0);
                    cr_poly_fill(cr, top, 8);
                }
                else
                {
                    cr_rgba(cr, c.series[si].fill, 1.0);
                    cairo_rectangle(cr, plot.x, y, face_w, bar_h);
                    cairo_fill(cr);
                }
            }
            cr_ascii_label(cr, plot.x - 4.0,
                           group_y + group_h / 2.0 + 2.0, 7.0,
                           c.categories[i].substr(0, 12),
                           color::rgb(51, 51, 51));
        }
    }
    else
    {
        // Grouped vertical bars, one sub-bar per series.
        const double slot = plot.w / n;
        const double m = static_cast<double>(c.series.size());
        const double group_w = slot * 0.8;
        const double bar_w = group_w / m;
        const double mx = chart_max(c);
        // Pseudo-3D (top-origin coordinates, dy points downward).
        const double d = c.depth > 0.0 ? depth_px(c.depth) : 0.0;
        const double dx = d * 0.5;
        const double dy = d * 0.6;
        for (std::size_t i = 0; i < c.categories.size(); ++i)
        {
            const double group_x = plot.x + slot * static_cast<double>(i) +
                                   (slot - group_w) / 2.0;
            for (std::size_t si = 0; si < c.series.size(); ++si)
            {
                const double v = i < c.series[si].values.size()
                                     ? c.series[si].values[i]
                                     : 0.0;
                const double vh = v / mx * plot.h;
                const double face_h = std::max(0.0, vh - dy);
                const double x = group_x + bar_w * static_cast<double>(si);
                const double fy = base_y - face_h;
                if (d > 0.0 && face_h > 0.0)
                {
                    const double side[8] = {x + bar_w, fy,
                                            x + bar_w + dx, fy - dy,
                                            x + bar_w + dx, base_y - dy,
                                            x + bar_w, base_y};
                    cr_rgba(cr, darken(c.series[si].fill), 1.0);
                    cr_poly_fill(cr, side, 8);
                    cr_rgba(cr, c.series[si].fill, 1.0);
                    cairo_rectangle(cr, x, fy, bar_w, face_h);
                    cairo_fill(cr);
                    const double top[8] = {x, fy,
                                           x + dx, fy - dy,
                                           x + bar_w + dx, fy - dy,
                                           x + bar_w, fy};
                    cr_rgba(cr, lighten(c.series[si].fill), 1.0);
                    cr_poly_fill(cr, top, 8);
                }
                else
                {
                    cr_rgba(cr, c.series[si].fill, 1.0);
                    cairo_rectangle(cr, x, fy, bar_w, face_h);
                    cairo_fill(cr);
                }
            }
        }
    }

    // Axis labels (ASCII only).
    if (c.type != chart_type::horizontal_bar)
    {
        const double slot = plot.w / n;
        for (std::size_t i = 0; i < c.categories.size(); ++i)
        {
            const double cx = plot.x + slot * (static_cast<double>(i) + 0.5);
            cr_ascii_label(cr, cx, plot.bottom() + 9.0, 7.0,
                           c.categories[i], color::rgb(51, 51, 51));
        }
    }

    if (group)
    {
        cairo_pop_group_to_source(cr);
        cairo_paint_with_alpha(cr, alpha01);
    }
}

// ── images ──────────────────────────────────────────────────────────

/// Load a placed_image source (file path or data URI, PNG only) into a
/// cairo image surface. JPEG is not decoded (the native PNG backend is
/// the JPEG-free path too); returns nullptr with a warning instead.
cairo_surface_t *load_png_surface(const string &source)
{
    // data:image/png;base64,.... -> decoded bytes in memory
    std::vector<unsigned char> mem;
    if (source.compare(0, 5, "data:") == 0)
    {
        const std::size_t comma = source.find(',');
        if (comma == string::npos ||
            source.compare(0, comma, "data:image/png;base64") != 0)
            return nullptr;
        if (!scheda::util::base64_decode(source.substr(comma + 1), mem))
            return nullptr;
        return cairo_image_surface_create_from_png_stream(
            [](void *closure, unsigned char *buf, unsigned int length)
                -> cairo_status_t {
                std::vector<unsigned char> *m =
                    static_cast<std::vector<unsigned char> *>(closure);
                if (m->size() < length)
                    return CAIRO_STATUS_READ_ERROR;
                std::memcpy(buf, m->data(), length);
                m->erase(m->begin(), m->begin() + length);
                return CAIRO_STATUS_SUCCESS;
            },
            &mem);
    }
    // File path: hand cairo the file content through a memory stream so
    // both loading modes share the same reader.
    std::FILE *f = std::fopen(source.c_str(), "rb");
    if (f == nullptr)
        return nullptr;
    std::fseek(f, 0, SEEK_END);
    const long sz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (sz <= 0)
    {
        std::fclose(f);
        return nullptr;
    }
    mem.resize(static_cast<std::size_t>(sz));
    if (std::fread(mem.data(), 1, mem.size(), f) != mem.size())
    {
        std::fclose(f);
        return nullptr;
    }
    std::fclose(f);
    cairo_surface_t *surf = cairo_image_surface_create_from_png_stream(
        [](void *closure, unsigned char *buf, unsigned int length)
            -> cairo_status_t {
            std::vector<unsigned char> *m =
                static_cast<std::vector<unsigned char> *>(closure);
            if (m->size() < length)
                return CAIRO_STATUS_READ_ERROR;
            std::memcpy(buf, m->data(), length);
            m->erase(m->begin(), m->begin() + length);
            return CAIRO_STATUS_SUCCESS;
        },
        &mem);
    if (cairo_surface_status(surf) != CAIRO_STATUS_SUCCESS)
    {
        cairo_surface_destroy(surf);
        return nullptr;
    }
    return surf;
}

void cr_image(cairo_t *cr, const placed_image &im)
{
    if (im.source.empty())
        return;
    cairo_surface_t *surf = load_png_surface(im.source);
    if (surf == nullptr)
    {
        std::fprintf(stderr,
                     "cairo backend: image skipped (PNG only): %s\n",
                     im.source.c_str());
        return;
    }

    const double alpha01 = im.style.opacity / 100.0;
    const bool group = im.style.opacity < 100;
    if (group)
        cairo_push_group(cr);

    cr_background(cr, im.box, im.style, 1.0);

    double x = im.box.x;
    double y = im.box.y;
    double w = im.box.w;
    double h = im.box.h;
    const int iw = cairo_image_surface_get_width(surf);
    const int ih = cairo_image_surface_get_height(surf);
    if (im.keep_aspect_ratio && iw > 0 && ih > 0)
    {
        const double sx = w / static_cast<double>(iw);
        const double sy = h / static_cast<double>(ih);
        const double s = std::min(sx, sy);
        const double dw = static_cast<double>(iw) * s;
        const double dh = static_cast<double>(ih) * s;
        if (im.center)
        {
            x += (w - dw) / 2.0;
            y += (h - dh) / 2.0;
        }
        w = dw;
        h = dh;
    }

    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, w / static_cast<double>(iw), h / static_cast<double>(ih));
    cairo_set_source_surface(cr, surf, 0.0, 0.0);
    // A sub-2px source is a solid colour swatch, not a photograph:
    // bilinear sampling reads transparent texels just outside a 1x1
    // image and fades the fill into a radial blob. Use nearest for tiny
    // sources so the swatch stays a solid rectangle (matching the native
    // PNG backend), bilinear for real images.
    const cairo_filter_t filter =
        (iw <= 2 || ih <= 2) ? CAIRO_FILTER_NEAREST : CAIRO_FILTER_BILINEAR;
    cairo_pattern_set_filter(cairo_get_source(cr), filter);
    cairo_paint(cr);
    cairo_restore(cr);

    cr_borders(cr, im.box, im.style, 1.0);

    if (group)
    {
        cairo_pop_group_to_source(cr);
        cairo_paint_with_alpha(cr, alpha01);
    }
    cairo_surface_destroy(surf);
}

/// Placeholder for a plugin-owned element (matches the other backends):
/// dashed grey frame + tag label, keeping the box visible in static
/// exports where the plugin's semantics are unavailable.
void cr_plugin_placeholder(cairo_t *cr, const placed_plugin &p)
{
    const double dashes[] = {3.0, 2.0};
    cairo_save(cr);
    cairo_set_source_rgb(cr, 154.0 / 255.0, 160.0 / 255.0, 166.0 / 255.0);
    cairo_set_line_width(cr, 0.5);
    cairo_set_dash(cr, dashes, 2, 0.0);
    cairo_rectangle(cr, p.box.x, p.box.y, p.box.w, p.box.h);
    cairo_stroke(cr);
    cr_ascii_label(cr, p.box.x + p.box.w / 2.0, p.box.y + 9.0, 8.0,
                   "[" + p.tag + "]", color::rgb(154, 160, 166));
    cairo_restore(cr);
}

/// One fully laid-out page through the shared drawing path.
void draw_page(cairo_t *cr, const rendered_page &page, const ttf_font *cjk,
               cairo_font_face_t *cjk_face)
{
    for (const placed_shape &s : page.shapes)
        cr_shape(cr, s);

    for (const placed_image &im : page.images)
        cr_image(cr, im);

    for (const placed_text &t : page.texts)
        cr_text(cr, t, cjk, cjk_face);

    for (const placed_barcode &bc : page.barcodes)
        cr_barcode(cr, bc);

    for (const placed_chart &ch : page.charts)
        cr_chart(cr, ch);

    for (const placed_plugin &p : page.plugins)
        cr_plugin_placeholder(cr, p);
}

/// PDF stream writer: append cairo's output into a std::string.
cairo_status_t pdf_write(void *closure, const unsigned char *data,
                         unsigned int length)
{
    string *out = static_cast<string *>(closure);
    out->append(reinterpret_cast<const char *>(data), length);
    return CAIRO_STATUS_SUCCESS;
}

/// PNG stream writer for cairo_surface_write_to_png_stream.
cairo_status_t png_write(void *closure, const unsigned char *data,
                         unsigned int length)
{
    std::vector<unsigned char> *out =
        static_cast<std::vector<unsigned char> *>(closure);
    out->insert(out->end(), data, data + length);
    return CAIRO_STATUS_SUCCESS;
}

} // namespace

bool render_pdf_cairo(const layout_result &result,
                      const string &cjk_font_path, string &out,
                      string &error)
{
    if (result.pages.empty())
    {
        error = "no pages to render";
        return false;
    }

    ttf_font cjk;
    bool cjk_ok = false;
    if (!cjk_font_path.empty())
        cjk_ok = cjk.load(cjk_font_path);
    const ttf_font *cjk_ptr = cjk_ok ? &cjk : nullptr;

    // The FreeType face outlives every cairo font face created from it
    // (both die at the end of this function, after surface destroy).
    cairo_font_face_t *cjk_face = nullptr;
    if (cjk_ok)
        cjk_face = cairo_ft_font_face_create_for_ft_face(cjk.face,
                                                         FT_LOAD_NO_HINTING);

    const size &page_size = result.pages.front().page_size;
    out.clear();
    cairo_surface_t *surf = cairo_pdf_surface_create_for_stream(
        pdf_write, &out, page_size.w, page_size.h);
    if (cairo_surface_status(surf) != CAIRO_STATUS_SUCCESS)
    {
        if (cjk_face != nullptr)
            cairo_font_face_destroy(cjk_face);
        error = "cairo: cannot create the PDF surface";
        return false;
    }
    // Match the native backend's PDF 1.4: no object streams, so the
    // object graph stays inspectable (and old embedded viewers cope).
    cairo_pdf_surface_restrict_to_version(surf, CAIRO_PDF_VERSION_1_4);
    cairo_t *cr = cairo_create(surf);

    for (const rendered_page &page : result.pages)
    {
        draw_page(cr, page, cjk_ptr, cjk_face);
        cairo_show_page(cr);
    }

    const cairo_status_t st = cairo_status(cr);
    cairo_destroy(cr);
    cairo_surface_destroy(surf);
    if (cjk_face != nullptr)
        cairo_font_face_destroy(cjk_face);

    if (st != CAIRO_STATUS_SUCCESS)
    {
        error = "cairo: PDF generation failed (";
        error += cairo_status_to_string(st);
        error += ')';
        return false;
    }
    return true;
}

bool render_png_cairo(const layout_result &result, std::size_t page_index,
                      const string &cjk_font_path, int dpi,
                      std::vector<unsigned char> &out, string &error)
{
    if (result.pages.empty())
    {
        error = "no pages to render";
        return false;
    }
    if (page_index >= result.pages.size())
    {
        error = "page index out of range";
        return false;
    }
    if (dpi < 24 || dpi > 1200)
    {
        error = "dpi out of range";
        return false;
    }

    ttf_font cjk;
    bool cjk_ok = false;
    if (!cjk_font_path.empty())
        cjk_ok = cjk.load(cjk_font_path);
    const ttf_font *cjk_ptr = cjk_ok ? &cjk : nullptr;

    cairo_font_face_t *cjk_face = nullptr;
    if (cjk_ok)
        cjk_face = cairo_ft_font_face_create_for_ft_face(cjk.face,
                                                         FT_LOAD_NO_HINTING);

    const size &page_size = result.pages[page_index].page_size;
    const double scale = static_cast<double>(dpi) / 72.0;
    const int w = static_cast<int>(page_size.w * scale + 0.5);
    const int h = static_cast<int>(page_size.h * scale + 0.5);

    cairo_surface_t *surf =
        cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    cairo_t *cr = cairo_create(surf);
    cairo_scale(cr, scale, scale);
    cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
    cairo_paint(cr);

    draw_page(cr, result.pages[page_index], cjk_ptr, cjk_face);

    const cairo_status_t st = cairo_status(cr);
    out.clear();
    if (st == CAIRO_STATUS_SUCCESS)
        cairo_surface_write_to_png_stream(surf, png_write, &out);

    cairo_destroy(cr);
    cairo_surface_destroy(surf);
    if (cjk_face != nullptr)
        cairo_font_face_destroy(cjk_face);

    if (st != CAIRO_STATUS_SUCCESS || out.empty())
    {
        error = "cairo: PNG generation failed (";
        error += st != CAIRO_STATUS_SUCCESS ? cairo_status_to_string(st)
                                            : "empty output";
        error += ')';
        return false;
    }
    return true;
}

bool render_page_cairo(cairo_t *cr, const rendered_page &page,
                       const string &cjk_font_path, double scale,
                       string &error)
{
    if (cr == nullptr)
    {
        error = "null cairo context";
        return false;
    }
    if (scale <= 0.0)
    {
        error = "scale must be positive";
        return false;
    }

    ttf_font cjk;
    bool cjk_ok = false;
    if (!cjk_font_path.empty())
        cjk_ok = cjk.load(cjk_font_path);
    const ttf_font *cjk_ptr = cjk_ok ? &cjk : nullptr;

    cairo_font_face_t *cjk_face = nullptr;
    if (cjk_ok)
        cjk_face = cairo_ft_font_face_create_for_ft_face(cjk.face,
                                                         FT_LOAD_NO_HINTING);

    // save/restore: the host context's transform and state survive the
    // call untouched (the host draws its own chrome around the page).
    cairo_save(cr);
    cairo_scale(cr, scale, scale);
    draw_page(cr, page, cjk_ptr, cjk_face);
    const cairo_status_t st = cairo_status(cr);
    cairo_restore(cr);
    if (cjk_face != nullptr)
        cairo_font_face_destroy(cjk_face);

    if (st != CAIRO_STATUS_SUCCESS)
    {
        error = "cairo: page rendering failed (";
        error += cairo_status_to_string(st);
        error += ')';
        return false;
    }
    return true;
}

} // namespace scheda

#else // !SCHEDA_BACKEND_CAIRO

namespace scheda {

// Empty-TU stub: without cairo the functions report the feature as
// unavailable instead of failing to link.

bool render_pdf_cairo(const layout_result &, const string &, string &,
                      string &error)
{
    error = "built without the cairo backend (SCHEDA_BACKEND_CAIRO=OFF)";
    return false;
}

bool render_png_cairo(const layout_result &, std::size_t, const string &,
                      int, std::vector<unsigned char> &, string &error)
{
    error = "built without the cairo backend (SCHEDA_BACKEND_CAIRO=OFF)";
    return false;
}

bool render_page_cairo(cairo_t *, const rendered_page &, const string &,
                       double, string &error)
{
    error = "built without the cairo backend (SCHEDA_BACKEND_CAIRO=OFF)";
    return false;
}

} // namespace scheda

#endif // SCHEDA_BACKEND_CAIRO
