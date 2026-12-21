//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        chart_render.cpp
/// \brief       Shared SVG chart renderer (used by the SVG and HTML backends).
///
///              Bars and lines use the item's single series colour; pie slices
///              rotate the series hue so every category stays distinguishable.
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
#include "backends/chart_render.hpp"

#include "core/reflection.hpp"

#include <cmath>
#include <cstdio>

namespace scheda {

namespace {

string format(double v)
{
    char buf[40];
    std::snprintf(buf, sizeof(buf), "%.6f", v);
    string s(buf);
    const std::size_t dot = s.find('.');
    if (dot != string::npos)
    {
        const std::size_t end = s.find_last_not_of('0');
        if (end != string::npos && end >= dot)
            s.erase(end + 1);
    }
    if (!s.empty() && s.back() == '.')
        s.pop_back();
    return s;
}

string escape_xml(const string &s)
{
    string out;
    out.reserve(s.size());
    for (char c : s)
    {
        switch (c)
        {
        case '&':
            out += "&amp;";
            break;
        case '<':
            out += "&lt;";
            break;
        case '>':
            out += "&gt;";
            break;
        case '"':
            out += "&quot;";
            break;
        default:
            out.push_back(c);
            break;
        }
    }
    return out;
}

string short_label(const string &s, std::size_t max_chars)
{
    if (s.size() <= max_chars)
        return s;
    return s.substr(0, max_chars) + "...";
}

void text(string &out, double x, double y, const string &s, double size_pt,
          const string &fill, const char *anchor)
{
    out += "<text x=\"";
    out += format(x);
    out += "\" y=\"";
    out += format(y);
    out += "\" font-family=\"sans-serif\" font-size=\"";
    out += format(size_pt);
    out += "pt\" fill=\"";
    out += fill;
    out += "\" text-anchor=\"";
    out += anchor;
    out += "\">";
    out += escape_xml(s);
    out += "</text>\n";
}

void rgb_to_hsl(const color &c, double &h, double &s, double &l)
{
    const double r = c.r / 255.0;
    const double g = c.g / 255.0;
    const double b = c.b / 255.0;
    const double mx = std::max(r, std::max(g, b));
    const double mn = std::min(r, std::min(g, b));
    l = (mx + mn) / 2.0;
    if (mx == mn)
    {
        h = 0.0;
        s = 0.0;
        return;
    }
    const double d = mx - mn;
    s = l > 0.5 ? d / (2.0 - mx - mn) : d / (mx + mn);
    if (mx == r)
        h = (g - b) / d + (g < b ? 6.0 : 0.0);
    else if (mx == g)
        h = (b - r) / d + 2.0;
    else
        h = (r - g) / d + 4.0;
    h *= 60.0;
}

double hue_to_rgb(double p, double q, double t)
{
    if (t < 0.0)
        t += 1.0;
    if (t > 1.0)
        t -= 1.0;
    if (t < 1.0 / 6.0)
        return p + (q - p) * 6.0 * t;
    if (t < 1.0 / 2.0)
        return q;
    if (t < 2.0 / 3.0)
        return p + (q - p) * (2.0 / 3.0 - t) * 6.0;
    return p;
}

color hsl_to_rgb(double h, double s, double l)
{
    h = std::fmod(h, 360.0);
    if (h < 0.0)
        h += 360.0;
    if (s > 1.0)
        s = 1.0;
    if (l > 1.0)
        l = 1.0;

    color out;
    out.a = 255;
    if (s == 0.0)
    {
        const auto v = static_cast<unsigned char>(std::lround(l * 255.0));
        out.r = out.g = out.b = v;
        return out;
    }
    const double q = l < 0.5 ? l * (1.0 + s) : l + s - l * s;
    const double p = 2.0 * l - q;
    out.r = static_cast<unsigned char>(
        std::lround(hue_to_rgb(p, q, h / 360.0 + 1.0 / 3.0) * 255.0));
    out.g = static_cast<unsigned char>(
        std::lround(hue_to_rgb(p, q, h / 360.0) * 255.0));
    out.b = static_cast<unsigned char>(
        std::lround(hue_to_rgb(p, q, h / 360.0 - 1.0 / 3.0) * 255.0));
    return out;
}

double max_value(const placed_chart &c)
{
    double m = 1.0;
    for (const chart_series &s : c.series)
        for (const double v : s.values)
            if (v > m)
                m = v;
    return m;
}

/// Maximum per-category stacked total (stacked bars).
double stacked_max(const placed_chart &c)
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

/// Y-axis tick labels (0 / mid / max) along the left edge of the plot.
void emit_y_ticks(const rect &plot, double mx, string &out)
{
    text(out, plot.x - 4.0, plot.bottom() + 3.0, "0", 6.5, "#888888", "end");
    text(out, plot.x - 4.0, plot.bottom() - plot.h / 2.0 + 2.0,
         format(mx / 2.0), 6.5, "#888888", "end");
    text(out, plot.x - 4.0, plot.y + 3.0, format(mx), 6.5, "#888888", "end");
}

/// Category labels under the plot.
void emit_category_labels(const placed_chart &c, const rect &plot, string &out)
{
    const double n = static_cast<double>(c.categories.size());
    if (n <= 0.0)
        return;
    const double slot = plot.w / n;
    for (std::size_t i = 0; i < c.categories.size(); ++i)
    {
        text(out, plot.x + slot * (static_cast<double>(i) + 0.5),
             plot.bottom() + 10.0, short_label(c.categories[i], 12), 7.0,
             "#333333", "middle");
    }
}

/// Legend row of colour swatches for multi-series charts.
void emit_legend(const placed_chart &c, double x, double y, string &out)
{
    if (!c.show_legend || c.series.size() <= 1)
        return;
    double lx = x;
    for (const chart_series &s : c.series)
    {
        out += "<rect x=\"";
        out += format(lx);
        out += "\" y=\"";
        out += format(y);
        out += "\" width=\"8\" height=\"8\" fill=\"";
        out += color_to_string(s.fill);
        out += "\"/>";
        text(out, lx + 12.0, y + 8.0, short_label(s.name, 14), 7.5,
             "#333333", "start");
        lx += 20.0 + static_cast<double>(
                          std::min<std::size_t>(s.name.size(), 14)) *
                          4.4;
    }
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

/// Emit an SVG polygon from `n` x/y pairs in `pts`.
void emit_polygon(string &out, const string &fill, const double *pts, int n)
{
    out += "<polygon fill=\"";
    out += fill;
    out += "\" points=\"";
    for (int i = 0; i < n; ++i)
    {
        if (i > 0)
            out += ' ';
        out += format(pts[i]);
    }
    out += "\"/>";
}

/// Emit an SVG ellipse element.
void emit_ellipse(string &out, double cx, double cy, double rx, double ry,
                  const string &fill)
{
    out += "<ellipse cx=\"";
    out += format(cx);
    out += "\" cy=\"";
    out += format(cy);
    out += "\" rx=\"";
    out += format(rx);
    out += "\" ry=\"";
    out += format(ry);
    out += "\" fill=\"";
    out += fill;
    out += "\"/>";
}

void emit_bar(const placed_chart &c, const rect &plot, string &out)
{
    const double n = static_cast<double>(c.categories.size());
    const double m = static_cast<double>(c.series.size());
    if (n <= 0.0 || m <= 0.0)
        return;
    const double slot = plot.w / n;
    const double group_w = slot * 0.8;
    const double bar_w = group_w / m;
    const double mx = max_value(c);
    // Pseudo-3D: top face is lifted dx to the right and dy upward; the
    // front face is shortened by dy so the lifted top stays in the plot.
    // With depth = 0 every value below degrades to the flat path and the
    // emitted SVG is byte-identical to the previous output.
    const double d = c.depth > 0.0 ? depth_px(c.depth) : 0.0;
    const double dx = d * 0.5;
    const double dy = d * 0.6;

    for (std::size_t i = 0; i < c.categories.size(); ++i)
    {
        const double group_x = plot.x + slot * static_cast<double>(i) +
                               (slot - group_w) / 2.0;
        for (std::size_t si = 0; si < c.series.size(); ++si)
        {
            const chart_series &s = c.series[si];
            const double v = i < s.values.size() ? s.values[i] : 0.0;
            const double x = group_x + bar_w * static_cast<double>(si);
            const double vh = v / mx * plot.h;
            const double face_h = std::max(0.0, vh - dy);
            const double fy = plot.bottom() - face_h;
            const double pts_side[8] = {x + bar_w, fy,
                                        x + bar_w + dx, fy - dy,
                                        x + bar_w + dx, fy - dy + face_h,
                                        x + bar_w, fy + face_h};
            const double pts_top[8] = {x, fy,
                                       x + dx, fy - dy,
                                       x + bar_w + dx, fy - dy,
                                       x + bar_w, fy};
            if (d > 0.0 && face_h > 0.0)
            {
                emit_polygon(out, color_to_string(darken(s.fill)), pts_side, 8);
                out += "<rect x=\"";
                out += format(x);
                out += "\" y=\"";
                out += format(fy);
                out += "\" width=\"";
                out += format(bar_w);
                out += "\" height=\"";
                out += format(face_h);
                out += "\" fill=\"";
                out += color_to_string(s.fill);
                out += "\"/>";
                emit_polygon(out, color_to_string(lighten(s.fill)), pts_top, 8);
            }
            else
            {
                out += "<rect x=\"";
                out += format(x);
                out += "\" y=\"";
                out += format(fy);
                out += "\" width=\"";
                out += format(bar_w);
                out += "\" height=\"";
                out += format(face_h);
                out += "\" fill=\"";
                out += color_to_string(s.fill);
                out += "\"/>";
            }
            if (c.show_labels && c.series.size() == 1)
                text(out, x + bar_w / 2.0 + dx / 2.0, fy - dy - 2.0,
                     format(v), 7.0, color_to_string(s.fill), "middle");
        }
    }
}

void emit_stacked_bar(const placed_chart &c, const rect &plot, string &out)
{
    const double n = static_cast<double>(c.categories.size());
    if (n <= 0.0)
        return;
    const double slot = plot.w / n;
    const double bar_w = slot * 0.7;
    const double mx = stacked_max(c);
    // Pseudo-3D (see emit_bar for the depth = 0 byte-identity rationale).
    const double d = c.depth > 0.0 ? depth_px(c.depth) : 0.0;
    const double dx = d * 0.5;
    const double dy = d * 0.6;

    for (std::size_t i = 0; i < c.categories.size(); ++i)
    {
        const double x = plot.x + slot * (static_cast<double>(i) + 0.5) -
                         bar_w / 2.0;
        double acc = 0.0;
        double last_top = plot.bottom();
        color top_fill = c.series.front().fill;
        bool top_valid = false;
        for (const chart_series &s : c.series)
        {
            const double v = i < s.values.size() ? s.values[i] : 0.0;
            const double h = v / mx * plot.h;
            const double face_h = std::max(0.0, h - dy);
            const double fy = plot.bottom() - acc - face_h;
            if (d > 0.0 && face_h > 0.0)
            {
                const double pts[8] = {x + bar_w, fy,
                                       x + bar_w + dx, fy - dy,
                                       x + bar_w + dx, fy - dy + face_h,
                                       x + bar_w, fy + face_h};
                emit_polygon(out, color_to_string(darken(s.fill)), pts, 8);
                out += "<rect x=\"";
                out += format(x);
                out += "\" y=\"";
                out += format(fy);
                out += "\" width=\"";
                out += format(bar_w);
                out += "\" height=\"";
                out += format(face_h);
                out += "\" fill=\"";
                out += color_to_string(s.fill);
                out += "\"/>";
            }
            else
            {
                out += "<rect x=\"";
                out += format(x);
                out += "\" y=\"";
                out += format(fy);
                out += "\" width=\"";
                out += format(bar_w);
                out += "\" height=\"";
                out += format(face_h);
                out += "\" fill=\"";
                out += color_to_string(s.fill);
                out += "\"/>";
            }
            if (c.show_labels && face_h > 9.0)
                text(out, x + bar_w / 2.0 + dx / 2.0,
                     fy + face_h / 2.0 + 2.0 - dy / 2.0, format(v), 6.5,
                     "#FFFFFF", "middle");
            acc += h;
            last_top = fy;
            if (face_h > 0.0)
            {
                top_fill = s.fill;
                top_valid = true;
            }
        }
        if (d > 0.0 && top_valid)
        {
            const double pts[8] = {x, last_top,
                                   x + dx, last_top - dy,
                                   x + bar_w + dx, last_top - dy,
                                   x + bar_w, last_top};
            emit_polygon(out, color_to_string(lighten(top_fill)), pts, 8);
        }
    }
}

void emit_hbar(const placed_chart &c, const rect &plot, string &out)
{
    const double n = static_cast<double>(c.categories.size());
    const double m = static_cast<double>(c.series.size());
    if (n <= 0.0 || m <= 0.0)
        return;
    const double slot_h = plot.h / n;
    const double group_h = slot_h * 0.8;
    const double bar_h = group_h / m;
    const double mx = max_value(c);
    // Pseudo-3D (see emit_bar for the depth = 0 byte-identity rationale).
    const double d = c.depth > 0.0 ? depth_px(c.depth) : 0.0;
    const double dx = d * 0.5;
    const double dy = d * 0.6;

    for (std::size_t i = 0; i < c.categories.size(); ++i)
    {
        const double group_y = plot.y + slot_h * static_cast<double>(i) +
                               (slot_h - group_h) / 2.0;
        for (std::size_t si = 0; si < c.series.size(); ++si)
        {
            const chart_series &s = c.series[si];
            const double v = i < s.values.size() ? s.values[i] : 0.0;
            const double w = v / mx * plot.w;
            const double face_w = std::max(0.0, w - dx);
            const double y = group_y + bar_h * static_cast<double>(si);
            if (d > 0.0 && face_w > 0.0)
            {
                const double pts_top[8] = {plot.x, y,
                                           plot.x + dx, y + dy,
                                           plot.x + face_w + dx, y + dy,
                                           plot.x + face_w, y};
                const double pts_end[8] = {plot.x + face_w, y,
                                           plot.x + face_w, y + bar_h,
                                           plot.x + face_w + dx,
                                           y + bar_h + dy,
                                           plot.x + face_w + dx, y + dy};
                out += "<rect x=\"";
                out += format(plot.x);
                out += "\" y=\"";
                out += format(y);
                out += "\" width=\"";
                out += format(face_w);
                out += "\" height=\"";
                out += format(bar_h);
                out += "\" fill=\"";
                out += color_to_string(s.fill);
                out += "\"/>";
                emit_polygon(out, color_to_string(darken(s.fill)), pts_end, 8);
                emit_polygon(out, color_to_string(lighten(s.fill)), pts_top, 8);
            }
            else
            {
                out += "<rect x=\"";
                out += format(plot.x);
                out += "\" y=\"";
                out += format(y);
                out += "\" width=\"";
                out += format(face_w);
                out += "\" height=\"";
                out += format(bar_h);
                out += "\" fill=\"";
                out += color_to_string(s.fill);
                out += "\"/>";
            }
            if (c.show_labels && c.series.size() == 1)
                text(out, plot.x + w + 3.0, y + bar_h / 2.0 + 2.0, format(v),
                     6.5, "#333333", "start");
        }
        // Category label sits left of the bar group.
        text(out, plot.x - 4.0, group_y + group_h / 2.0 + 2.0,
             short_label(c.categories[i], 12), 7.0, "#333333", "end");
    }
}

void emit_line(const placed_chart &c, const rect &plot, string &out)
{
    const double n = static_cast<double>(c.categories.size());
    if (n <= 0.0)
        return;
    const double slot = plot.w / n;
    const double mx = max_value(c);
    // Pseudo-3D: a filled ribbon between the line and its copy offset
    // downward (depth = 0 emits no ribbon, byte-identical to the flat path).
    const double d = c.depth > 0.0 ? depth_px(c.depth) : 0.0;

    for (const chart_series &s : c.series)
    {
        const string fill = color_to_string(s.fill);
        if (d > 0.0 && c.categories.size() > 1)
        {
            out += "<polygon fill=\"";
            out += color_to_string(lighten(s.fill));
            out += "\" points=\"";
            for (std::size_t i = 0; i < c.categories.size(); ++i)
            {
                const double v = i < s.values.size() ? s.values[i] : 0.0;
                const double x = plot.x + slot * (static_cast<double>(i) + 0.5);
                const double y = plot.bottom() - v / mx * plot.h;
                if (i > 0)
                    out += ' ';
                out += format(x);
                out += ',';
                out += format(y);
            }
            for (std::size_t k = c.categories.size(); k-- > 0;)
            {
                const double v = k < s.values.size() ? s.values[k] : 0.0;
                const double x = plot.x + slot * (static_cast<double>(k) + 0.5);
                const double y = plot.bottom() - v / mx * plot.h + d;
                out += ' ';
                out += format(x);
                out += ',';
                out += format(y);
            }
            out += "\"/>";
        }
        // Emit the whole polyline first so the points attribute stays
        // closed; circles and value labels come afterwards.
        out += "<polyline fill=\"none\" stroke=\"";
        out += fill;
        out += "\" stroke-width=\"1.5\" points=\"";
        for (std::size_t i = 0; i < c.categories.size(); ++i)
        {
            const double v = i < s.values.size() ? s.values[i] : 0.0;
            const double x = plot.x + slot * (static_cast<double>(i) + 0.5);
            const double y = plot.bottom() - v / mx * plot.h;
            if (i > 0)
                out += ' ';
            out += format(x);
            out += ',';
            out += format(y);
        }
        out += "\"/>";
        for (std::size_t i = 0; i < c.categories.size(); ++i)
        {
            const double v = i < s.values.size() ? s.values[i] : 0.0;
            const double x = plot.x + slot * (static_cast<double>(i) + 0.5);
            const double y = plot.bottom() - v / mx * plot.h;
            out += "<circle cx=\"";
            out += format(x);
            out += "\" cy=\"";
            out += format(y);
            out += "\" r=\"2.5\" fill=\"";
            out += fill;
            out += "\"/>";
            if (c.show_labels && c.series.size() == 1)
                text(out, x, y - 4.0, format(v), 6.5, fill, "middle");
        }
    }
}

void emit_scatter(const placed_chart &c, const rect &plot, string &out)
{
    const double n = static_cast<double>(c.categories.size());
    if (n <= 0.0)
        return;
    const double slot = plot.w / n;
    const double mx = max_value(c);
    // Pseudo-3D: each point becomes a cylinder (side + bottom + top
    // ellipse); depth = 0 keeps the plain circle byte-identical.
    const double d = c.depth > 0.0 ? depth_px(c.depth) : 0.0;

    for (const chart_series &s : c.series)
    {
        const string fill = color_to_string(s.fill);
        for (std::size_t i = 0; i < c.categories.size(); ++i)
        {
            const double v = i < s.values.size() ? s.values[i] : 0.0;
            const double x = plot.x + slot * (static_cast<double>(i) + 0.5);
            const double y = plot.bottom() - v / mx * plot.h;
            if (d > 0.0)
            {
                const double ry = 3.0 * 0.55;
                emit_ellipse(out, x, y + d, 3.0, ry,
                             color_to_string(darken(s.fill)));
                out += "<rect x=\"";
                out += format(x - 3.0);
                out += "\" y=\"";
                out += format(y - ry);
                out += "\" width=\"6\" height=\"";
                out += format(d + ry);
                out += "\" fill=\"";
                out += color_to_string(darken(s.fill));
                out += "\"/>";
                emit_ellipse(out, x, y, 3.0, ry, fill);
            }
            else
            {
                out += "<circle cx=\"";
                out += format(x);
                out += "\" cy=\"";
                out += format(y);
                out += "\" r=\"3\" fill=\"";
                out += fill;
                out += "\"/>";
            }
            if (c.show_labels && c.series.size() == 1)
                text(out, x, y - 5.0 - d, format(v), 6.5, fill, "middle");
        }
    }
}

void emit_pie(const placed_chart &c, const rect &plot, string &out)
{
    const double n = static_cast<double>(c.categories.size());
    if (n <= 0.0 || c.series.empty())
        return;
    const chart_series &s0 = c.series.front();

    double total = 0.0;
    for (const double v : s0.values)
        total += v;
    if (total <= 0.0)
        return;

    const double cx = plot.x + plot.w / 2.0;
    const double cy = plot.y + plot.h / 2.0;
    const double radius = std::min(plot.w, plot.h) / 2.0;
    // Pseudo-3D: the disc becomes an ellipse (ry shortened) with a dark
    // side band extruded downward by d; depth = 0 keeps the flat circular
    // slice path byte-identical.
    const double d = c.depth > 0.0 ? depth_px(c.depth) : 0.0;
    const double ry = d > 0.0 ? std::max(2.0, radius - d) : radius;

    double base_h = 0.0;
    double base_s = 0.0;
    double base_l = 0.0;
    rgb_to_hsl(c.series_color, base_h, base_s, base_l);

    const double pi = 3.14159265358979323846;
    double start = -90.0; // 12 o'clock
    for (std::size_t i = 0; i < c.categories.size(); ++i)
    {
        const double v = i < s0.values.size() ? s0.values[i] : 0.0;
        const double sweep = v / total * 360.0;
        const double end = start + sweep;
        const double a0 = start * pi / 180.0;
        const double a1 = end * pi / 180.0;

        const double x0 = cx + radius * std::cos(a0);
        const double y0 = cy + ry * std::sin(a0);
        const double x1 = cx + radius * std::cos(a1);
        const double y1 = cy + ry * std::sin(a1);
        const int large = sweep > 180.0 ? 1 : 0;

        color slice = hsl_to_rgb(base_h + i * 360.0 / n, base_s,
                                 base_l > 0.85 ? 0.75 : base_l);

        if (d > 0.0)
        {
            // Side band first, then the elliptical top face.
            if (sweep > 0.0)
            {
                out += "<path d=\"M ";
                out += format(x0);
                out += ' ';
                out += format(y0);
                out += " A ";
                out += format(radius);
                out += ' ';
                out += format(ry);
                out += " 0 ";
                out += std::to_string(large);
                out += " 1 ";
                out += format(x1);
                out += ' ';
                out += format(y1);
                out += " L ";
                out += format(x1);
                out += ' ';
                out += format(y1 + d);
                out += " A ";
                out += format(radius);
                out += ' ';
                out += format(ry);
                out += " 0 ";
                out += std::to_string(large);
                out += " 0 ";
                out += format(x0);
                out += ' ';
                out += format(y0 + d);
                out += " Z\" fill=\"";
                out += color_to_string(darken(slice));
                out += "\"/>";
            }
            out += "<path d=\"M ";
            out += format(cx);
            out += ' ';
            out += format(cy);
            out += " L ";
            out += format(x0);
            out += ' ';
            out += format(y0);
            out += " A ";
            out += format(radius);
            out += ' ';
            out += format(ry);
            out += " 0 ";
            out += std::to_string(large);
            out += " 1 ";
            out += format(x1);
            out += ' ';
            out += format(y1);
            out += " Z\" fill=\"";
            out += color_to_string(slice);
            out += "\"/>";
        }
        else
        {
            out += "<path d=\"M ";
            out += format(cx);
            out += ' ';
            out += format(cy);
            out += " L ";
            out += format(x0);
            out += ' ';
            out += format(y0);
            out += " A ";
            out += format(radius);
            out += ' ';
            out += format(radius);
            out += " 0 ";
            out += std::to_string(large);
            out += " 1 ";
            out += format(x1);
            out += ' ';
            out += format(y1);
            out += " Z\" fill=\"";
            out += color_to_string(slice);
            out += "\"/>";
        }
        start = end;
    }
}

} // namespace

void render_chart_svg(const placed_chart &c, string &out)
{
    if (c.categories.empty() || c.series.empty())
        return;

    if (c.style.background_mode == 1)
    {
        out += "<rect fill=\"";
        out += color_to_string(c.style.background_color);
        out += "\" x=\"";
        out += format(c.box.x);
        out += "\" y=\"";
        out += format(c.box.y);
        out += "\" width=\"";
        out += format(c.box.w);
        out += "\" height=\"";
        out += format(c.box.h);
        out += "\"/>";
    }

    if (!c.title.empty())
        text(out, c.box.x + c.box.w / 2.0, c.box.y + 12.0, c.title, 9.0,
             "#333333", "middle");

    const bool is_pie = c.type == chart_type::pie;
    const bool has_legend = c.show_legend && c.series.size() > 1 && !is_pie;
    const double top = c.title.empty() ? 6.0 : 22.0;
    const double legend_h = has_legend ? 14.0 : 0.0;
    const double bottom = is_pie
                              ? 14.0 * static_cast<double>(c.categories.size()) +
                                    6.0
                              : 24.0;
    rect plot = c.box;
    plot.x += 26.0; // room for the Y-axis tick labels
    plot.y += top + legend_h;
    plot.w -= 26.0 + 8.0;
    plot.h -= top + legend_h + bottom;
    if (plot.w < 8.0)
        plot.w = 8.0;
    if (plot.h < 8.0)
        plot.h = 8.0;

    if (has_legend)
        emit_legend(c, c.box.x + 26.0, c.box.y + top + 2.0, out);

    switch (c.type)
    {
    case chart_type::line:
        emit_line(c, plot, out);
        emit_y_ticks(plot, max_value(c), out);
        emit_category_labels(c, plot, out);
        break;
    case chart_type::scatter:
        emit_scatter(c, plot, out);
        emit_y_ticks(plot, max_value(c), out);
        emit_category_labels(c, plot, out);
        break;
    case chart_type::pie:
        emit_pie(c, plot, out);
        {
            double base_h = 0.0;
            double base_s = 0.0;
            double base_l = 0.0;
            rgb_to_hsl(c.series_color, base_h, base_s, base_l);
            const double n = static_cast<double>(c.categories.size());
            double ly = c.box.bottom() - 14.0 * n - 4.0;
            for (std::size_t i = 0; i < c.categories.size(); ++i)
            {
                color slice = hsl_to_rgb(base_h + i * 360.0 / n, base_s,
                                         base_l > 0.85 ? 0.75 : base_l);
                out += "<rect x=\"";
                out += format(c.box.x + 12.0);
                out += "\" y=\"";
                out += format(ly);
                out += "\" width=\"8\" height=\"8\" fill=\"";
                out += color_to_string(slice);
                out += "\"/>";
                text(out, c.box.x + 24.0, ly + 8.0,
                     short_label(c.categories[i], 16) + " (" +
                         format(i < c.series.front().values.size()
                                    ? c.series.front().values[i]
                                    : 0.0) +
                         ")",
                     8.0, "#333333", "start");
                ly += 14.0;
            }
        }
        break;
    case chart_type::stacked_bar:
        emit_stacked_bar(c, plot, out);
        emit_y_ticks(plot, stacked_max(c), out);
        emit_category_labels(c, plot, out);
        break;
    case chart_type::horizontal_bar:
        emit_hbar(c, plot, out);
        break;
    case chart_type::bar:
    default:
        emit_bar(c, plot, out);
        emit_y_ticks(plot, max_value(c), out);
        emit_category_labels(c, plot, out);
        break;
    }
}

} // namespace scheda
