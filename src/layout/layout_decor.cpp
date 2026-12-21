//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        layout_decor.cpp
/// \brief       Styles, charts, watermark, border collapsing and text
///              width estimates.
///
///              Split from layout.cpp (batch 3): the decorative helpers
///              used by the main flow — common style capture, chart
///              aggregation, auto-height estimation, border collapsing
///              and the FastReport-style watermark.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-13
//********************************************************************
#include "layout/layout_internal.hpp"

#include <algorithm>
#include <cmath>

namespace scheda
{
namespace layout_detail
{

namespace
{

/// Palette for chart series beyond the first (which uses the item's
/// seriesColor). Seven distinguishable hues.
const color k_series_palette[] = {
    color::rgb(52, 152, 219), // blue
    color::rgb(231, 76, 60),  // red
    color::rgb(46, 204, 113), // green
    color::rgb(155, 89, 182), // purple
    color::rgb(241, 196, 15), // yellow
    color::rgb(230, 126, 34), // orange
    color::rgb(26, 188, 156), // teal
};

bool nearly(double a, double b)
{
    return std::fabs(a - b) < 1e-6;
}

bool same_border(const placed_style &a, const placed_style &b)
{
    return a.border_color.r == b.border_color.r &&
            a.border_color.g == b.border_color.g &&
            a.border_color.b == b.border_color.b &&
            a.border_color.a == b.border_color.a &&
            nearly(a.border_line_size, b.border_line_size) &&
            a.border_style == b.border_style;
}

/// Approximate rendered width of `text` at `size_pt` in points. CJK (and
/// other wide) glyphs count ~1 em, Latin glyphs ~0.62 em. Close enough for
/// watermark tiling; the exact metrics come from FreeType at render time.
double approx_text_width(const string &text, double size_pt)
{
    double ems = 0.0;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c >= 0xE0) // 3-byte sequence: CJK / full width
        {
            ems += 1.0;
            i += 2;
        }
        else if (c >= 0xC0) // 2-byte sequence
        {
            ems += 0.9;
            i += 1;
        }
        else
            ems += 0.62;
    }
    return ems * size_pt;
}

} // namespace

/// Rough natural width of UTF-8 text in em: ASCII ~0.5em, others ~1.0em.
double estimate_text_em(const string &s)
{
    double em = 0.0;
    std::size_t i = 0;
    while (i < s.size())
    {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80)
        {
            em += 0.5;
            i += 1;
        }
        else if ((c & 0xE0) == 0xC0)
        {
            em += 1.0;
            i += 2;
        }
        else if ((c & 0xF0) == 0xE0)
        {
            em += 1.0;
            i += 3;
        }
        else if ((c & 0xF8) == 0xF0)
        {
            em += 1.0;
            i += 4;
        }
        else
        {
            em += 0.5;
            i += 1;
        }
    }
    return em;
}

/// Copy the common style fields from a model item to a placed element.
placed_style make_style(const item &it)
{
    placed_style s;
    s.borders = it.borders;
    s.border_color = it.border_color;
    s.border_line_size = it.border_line_size;
    s.border_style = it.border_style;
    s.background_color = it.background_color;
    s.background_mode = it.background_mode;
    s.opacity = it.opacity;
    return s;
}

/// Build a placed chart by aggregating the chart's value expression per
/// category (and per series when the series expression is set) over the
/// active row set (group rows in a GroupFooter, all rows elsewhere). An
/// empty value expression counts rows (1 per row).
placed_chart make_chart(const chart_item &ch, const render_ctx &ctx)
{
    placed_chart pc;
    pc.box = ch.geometry;
    pc.title = translate_static(substitute(ch.title, ctx), ctx);
    pc.type = ch.type;
    pc.series_color = ch.series_color;
    pc.show_legend = ch.show_legend;
    pc.show_labels = ch.show_labels;
    pc.style = make_style(ch);
    pc.depth = ch.depth;
    // Carry the authoring tag (element alias upgrade marker) and objectName
    // through to the HTML container (data-upgrade / data-name).
    pc.upgrade = ch.upgrade;
    pc.name = ch.name;

    const std::vector<row_snapshot> *rows = ctx.group_rows != nullptr
                                                ? ctx.group_rows.get()
                                                : ctx.report_rows.get();
    // Inside a Data band the report-wide row set is not available; fall
    // back to the current row so per-row charts still render.
    std::vector<row_snapshot> single_row;
    if (rows == nullptr && ctx.row != nullptr)
    {
        single_row.push_back(*ctx.row);
        rows = &single_row;
    }
    if (rows == nullptr)
        return pc;

    const bool multi = !ch.series.empty();

    std::vector<string> cat_order;
    std::vector<string> ser_order;
    std::map<string, double> totals;                  // single-series totals
    std::map<string, std::map<string, double>> cells; // series x category
    long index = 0;
    for (const row_snapshot &snap : *rows)
    {
        render_ctx row_ctx = ctx;
        row_ctx.row = &snap;
        row_ctx.row_number = index + 1;

        string cat = substitute(ch.category, row_ctx);
        if (cat.empty())
            cat = std::to_string(index + 1);
        const double num = ch.value.empty()
                                ? 1.0
                                : to_number(substitute(ch.value, row_ctx));

        if (multi)
        {
            string ser = substitute(ch.series, row_ctx);
            if (ser.empty())
                ser = "-";
            if (std::find(cat_order.begin(), cat_order.end(), cat) ==
                cat_order.end())
                cat_order.push_back(cat);
            if (std::find(ser_order.begin(), ser_order.end(), ser) ==
                ser_order.end())
                ser_order.push_back(ser);
            cells[cat][ser] += num;
        }
        else
        {
            if (totals.find(cat) == totals.end())
                cat_order.push_back(cat);
            totals[cat] += num;
        }
        ++index;
    }

    pc.categories = cat_order;
    if (!multi)
    {
        chart_series s;
        s.fill = ch.series_color;
        for (const string &c : cat_order)
            s.values.push_back(totals[c]);
        pc.series.push_back(std::move(s));
    }
    else
    {
        const std::size_t palette_n =
            sizeof(k_series_palette) / sizeof(k_series_palette[0]);
        for (std::size_t si = 0; si < ser_order.size(); ++si)
        {
            chart_series s;
            s.name = ser_order[si];
            s.fill = (si == 0) ? ch.series_color
                                : k_series_palette[si % palette_n];
            for (const string &c : cat_order)
            {
                const auto cit = cells.find(c);
                if (cit == cells.end())
                {
                    s.values.push_back(0.0);
                    continue;
                }
                const auto sit = cit->second.find(ser_order[si]);
                s.values.push_back(sit != cit->second.end() ? sit->second
                                                            : 0.0);
            }
            pc.series.push_back(std::move(s));
        }
    }
    return pc;
}

/// Estimated rendered height of an autoHeight band: the tallest item's
/// wrapped text height (em-based estimate), never smaller than the declared
/// geometry height.
double estimate_auto_height(const band &b, const render_ctx &ctx,
                            double declared)
{
    double max_h = declared;
    for (const auto &it : b.items)
    {
        const text_item *t = dynamic_cast<const text_item *>(it.get());
        if (t == nullptr)
            continue;
        string text = substitute(t->content, ctx);
        if (t->allow_html)
            text = strip_html(text);
        const double avail = t->geometry.w - t->padding_left - t->padding_right;
        const double line_w = estimate_text_em(text) * t->typeface.size_pt;
        double lines = 1.0;
        if (avail > 0.0 && line_w > avail)
            lines = std::ceil(line_w / avail);
        const double h = lines * t->typeface.size_pt * 1.4 +
                            t->padding_top + t->padding_bottom;
        if (h > max_h)
            max_h = h;
    }
    return max_h;
}

/// Collapse shared borders between adjacent cells so a grid renders single
/// internal lines instead of doubled 2pt lines. Only edges with an identical
/// border style are merged; each shared edge keeps the neighbour's side and
/// drops the current item's matching side.
void collapse_borders(std::vector<rendered_page> &pages)
{
    for (rendered_page &page : pages)
    {
        auto &texts = page.texts;
        for (std::size_t i = 0; i < texts.size(); ++i)
        {
            placed_text &a = texts[i];

            if ((a.style.borders & border_side::right) != 0)
            {
                for (std::size_t j = 0; j < texts.size(); ++j)
                {
                    if (i == j)
                        continue;
                    placed_text &b = texts[j];
                    if ((b.style.borders & border_side::left) == 0 ||
                        !same_border(a.style, b.style))
                        continue;
                    if (!nearly(a.box.right(), b.box.x))
                        continue;
                    if (a.box.y < b.box.bottom() && b.box.y < a.box.bottom())
                    {
                        a.style.borders &= ~border_side::right;
                        break;
                    }
                }
            }

            if ((a.style.borders & border_side::bottom) != 0)
            {
                for (std::size_t j = 0; j < texts.size(); ++j)
                {
                    if (i == j)
                        continue;
                    placed_text &b = texts[j];
                    if ((b.style.borders & border_side::top) == 0 ||
                        !same_border(a.style, b.style))
                        continue;
                    if (!nearly(a.box.bottom(), b.box.y))
                        continue;
                    if (a.box.x < b.box.right() && b.box.x < a.box.right())
                    {
                        a.style.borders &= ~border_side::bottom;
                        break;
                    }
                }
            }
        }
    }
}

/// Append the FastReport-style watermarks to a finished page, placed first
/// in the text/image lists so every band's content paints over them. Each
/// mark is anchored on a 9-point grid inside the content area (plus an
/// optional offset); tiled text marks repeat on a diagonal grid covering
/// the whole content area instead (their align is ignored). Image marks
/// become placed_image entries, so every backend that handles images (SVG/
/// HTML today, PDF once raster images are embedded) honours them. Text and
/// image source are expanded like item content, so $V{} tokens work (e.g.
/// a per-page $V{page} mark or a $V{wmlogo} path).
void place_watermark(const page &p, const render_ctx &ctx, rendered_page &rp)
{
    if (p.watermarks.empty())
        return;
    const rect area{p.margin_left, p.margin_top,
                    p.page_size.w - p.margin_left - p.margin_right,
                    p.page_size.h - p.margin_top - p.margin_bottom};

    // Anchor point of the 9-point grid inside the content area.
    const auto anchor = [&](watermark_align a, double &ax, double &ay)
    {
        switch (a)
        {
        case watermark_align::top_left:
            ax = area.x;
            ay = area.y;
            break;
        case watermark_align::top_center:
            ax = area.x + area.w / 2.0;
            ay = area.y;
            break;
        case watermark_align::top_right:
            ax = area.x + area.w;
            ay = area.y;
            break;
        case watermark_align::middle_left:
            ax = area.x;
            ay = area.y + area.h / 2.0;
            break;
        case watermark_align::middle_right:
            ax = area.x + area.w;
            ay = area.y + area.h / 2.0;
            break;
        case watermark_align::bottom_left:
            ax = area.x;
            ay = area.y + area.h;
            break;
        case watermark_align::bottom_center:
            ax = area.x + area.w / 2.0;
            ay = area.y + area.h;
            break;
        case watermark_align::bottom_right:
            ax = area.x + area.w;
            ay = area.y + area.h;
            break;
        case watermark_align::center:
        default:
            ax = area.x + area.w / 2.0;
            ay = area.y + area.h / 2.0;
            break;
        }
    };

    const auto make_text = [&](const watermark &wm, const rect &box,
                                const string &text)
    {
        placed_text pt;
        pt.text = text;
        pt.plain = text;
        pt.box = box;
        pt.content_box = box;
        pt.typeface.size_pt = wm.font_size;
        pt.foreground = wm.mark_color;
        pt.halign = static_cast<int>(alignment::hcenter);
        pt.valign = static_cast<int>(alignment::vcenter);
        pt.angle = wm.angle;
        pt.style.opacity = wm.opacity;
        return pt;
    };

    std::vector<placed_text> texts;
    std::vector<placed_image> images;
    for (const watermark &wm : p.watermarks)
    {
        if (!wm.text.empty())
        {
            // Expand $V{} tokens like item content (also $V{page}).
            const string text = substitute(wm.text, ctx);
            if (text.empty())
                continue;
            if (wm.tile)
            {
                // Tiled mode: grid cells sized so the (possibly rotated)
                // mark fits.
                const double w = approx_text_width(text, wm.font_size);
                const double cell_w = std::max(w * 1.25, 60.0);
                const double cell_h = wm.font_size * 2.0;
                for (double y = area.y; y + cell_h <= area.y + area.h + 0.5;
                        y += cell_h)
                {
                    const double h =
                        std::min(cell_h, area.y + area.h - y);
                    for (double x = area.x;
                            x + cell_w <= area.x + area.w + 0.5; x += cell_w)
                    {
                        const double wd =
                            std::min(cell_w, area.x + area.w - x);
                        texts.push_back(
                            make_text(wm, rect{x, y, wd, h}, text));
                    }
                }
                continue;
            }

            // Single mark: a tight box whose centre sits on the grid
            // anchor (plus the offset).
            const double w =
                std::max(approx_text_width(text, wm.font_size), 1.0);
            const double h = wm.font_size * 1.2;
            double ax = 0.0;
            double ay = 0.0;
            anchor(wm.align, ax, ay);
            texts.push_back(make_text(
                wm, rect{ax - w / 2.0 + wm.offset_x, ay - h / 2.0 + wm.offset_y, w, h},
                text));
            continue;
        }
        if (!wm.image.empty())
        {
            const string source = substitute(wm.image, ctx);
            if (source.empty())
                continue;
            double ax = 0.0;
            double ay = 0.0;
            anchor(wm.align, ax, ay);
            placed_image pi;
            pi.box = rect{ax - wm.width / 2.0 + wm.offset_x,
                            ay - wm.height / 2.0 + wm.offset_y, wm.width,
                            wm.height};
            pi.source = source;
            pi.scale = true;
            pi.keep_aspect_ratio = wm.keep_aspect_ratio;
            pi.center = true;
            pi.style.opacity = wm.opacity;
            images.push_back(std::move(pi));
        }
    }
    rp.texts.insert(rp.texts.begin(),
                    std::make_move_iterator(texts.begin()),
                    std::make_move_iterator(texts.end()));
    rp.images.insert(rp.images.begin(),
                        std::make_move_iterator(images.begin()),
                        std::make_move_iterator(images.end()));
}

} // namespace layout_detail
} // namespace scheda
