//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        svg_backend.cpp
/// \brief       SVG render backend implementation.
///
///              Shared presentation (fill/stroke/font/opacity) is deduplicated
///              into a <style> block grouped by role (background, shape,
///              border, text) and referenced by semantic classes. Only the
///              per-element geometry stays inline, mirroring a Bootstrap-style
///              separation of concern between layout and skin.
///
/// \version     v0.2.0
/// \author      fylu
/// \date        2026-12-12
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-12 | 0.1.0 | fylu | Initial version
/// 2026-12-16 | 0.2.0 | fylu | Class-based refactor: svg_document over the
///                              string_document base — the style registries
///                              become members and the emit primitives
///                              append to the inherited buffer; the
///                              duplicated border-drawing blocks merge into
///                              one primitive; output bytes unchanged
//********************************************************************
#include "backends/svg_backend.hpp"

#include "backends/barcode_render.hpp"
#include "backends/chart_render.hpp"
#include "backends/string_document.hpp"

#include "plat/plat_util.hpp"

#include <map>
#include <vector>

namespace scheda {

namespace {

/// Approximate baseline Y for the given vertical alignment.
double baseline_y(const placed_text &t)
{
    // Helvetica-style metrics: ascent 0.72em, descent 0.21em.
    const double asc = t.typeface.size_pt * 0.72;
    const double desc = t.typeface.size_pt * 0.21;
    switch (t.valign)
    {
    case static_cast<int>(alignment::vcenter):
        return t.content_box.y + t.content_box.h / 2.0 + (asc - desc) / 2.0;
    case static_cast<int>(alignment::bottom):
        return t.content_box.y + t.content_box.h - desc;
    default: // top
        return t.content_box.y + asc;
    }
}

double anchor_x(const placed_text &t)
{
    switch (t.halign)
    {
    case static_cast<int>(alignment::hcenter):
        return t.content_box.x + t.content_box.w / 2.0;
    case static_cast<int>(alignment::right):
        return t.content_box.x + t.content_box.w;
    default: // left / justify
        return t.content_box.x;
    }
}

const char *anchor_name(const placed_text &t)
{
    switch (t.halign)
    {
    case static_cast<int>(alignment::hcenter):
        return "middle";
    case static_cast<int>(alignment::right):
        return "end";
    default:
        return "start";
    }
}

const char *line_style_dasharray(int style)
{
    switch (style)
    {
    case static_cast<int>(line_style::dashed):
        return "4,3";
    case static_cast<int>(line_style::dotted):
        return "1,2";
    case static_cast<int>(line_style::dash_dot):
        return "5,3,1,3";
    case static_cast<int>(line_style::dash_dot_dot):
        return "5,3,1,3,1,3";
    default:
        return nullptr;
    }
}

void css_opacity(int opacity, string &out)
{
    if (opacity >= 0 && opacity < 100)
    {
        out += "opacity:";
        out += format(opacity / 100.0);
        out += ";";
    }
}

void css_stroke(const pen &p, string &out)
{
    if (p.style == line_style::none)
        return;
    out += "stroke:";
    out += color_to_string(p.c);
    out += ";stroke-width:";
    out += format(p.width);
    out += ";";
    const char *dash = line_style_dasharray(static_cast<int>(p.style));
    if (dash != nullptr)
    {
        out += "stroke-dasharray:";
        out += dash;
        out += ";";
    }
}

void css_fill(const brush &b, string &out)
{
    out += "fill:";
    out += b.solid ? color_to_string(b.c) : "none";
    out += ";";
}

void shape_css(const placed_shape &s, string &out)
{
    if (s.shape == shape_type::horizontal_line ||
        s.shape == shape_type::vertical_line)
    {
        css_stroke(s.stroke, out);
        css_opacity(s.opacity, out);
        return;
    }
    css_fill(s.fill, out);
    css_stroke(s.stroke, out);
    css_opacity(s.opacity, out);
}

void text_css(const placed_text &t, string &out)
{
    out += "text-anchor:";
    out += anchor_name(t);
    out += ";font-family:";
    out += escape_xml(t.typeface.family);
    out += ";font-size:";
    out += format(t.typeface.size_pt);
    out += "pt;fill:";
    out += color_to_string(t.foreground);
    out += ";";
    if (t.typeface.bold)
        out += "font-weight:bold;";
    if (t.typeface.italic)
        out += "font-style:italic;";
    if (t.typeface.underline)
        out += "text-decoration:underline;";
    css_opacity(t.style.opacity, out);
}

void border_css(const placed_style &s, string &out)
{
    out += "stroke:";
    out += color_to_string(s.border_color);
    out += ";stroke-width:";
    out += format(s.border_line_size);
    out += ";";
    const char *dash = line_style_dasharray(s.border_style);
    if (dash != nullptr)
    {
        out += "stroke-dasharray:";
        out += dash;
        out += ";";
    }
    css_opacity(s.opacity, out);
}

void background_css(const placed_style &s, string &out)
{
    out += "fill:";
    out += color_to_string(s.background_color);
    out += ";";
    css_opacity(s.opacity, out);
}

/// Role-scoped registry that deduplicates CSS declarations into classes with
/// a Bootstrap-like prefix (tx = text, sh = shape, br = border, bg = fill).
struct class_registry
{
    std::map<string, int> ids;
    std::vector<string> defs;
    const char *prefix;

    explicit class_registry(const char *p) : prefix(p) {}

    /// Idempotent: returns the class id for `css`, registering on first use.
    int add(const string &css)
    {
        const auto it = ids.find(css);
        if (it != ids.end())
            return it->second;
        const int id = static_cast<int>(defs.size());
        ids[css] = id;
        defs.push_back("." + string(prefix) + std::to_string(id) + "{" +
                       css + "}\n");
        return id;
    }
};

void emit_style_section(const char *label, const std::vector<string> &defs,
                        string &out)
{
    if (defs.empty())
        return;
    out += "/* ";
    out += label;
    out += " */\n";
    for (const string &d : defs)
        out += d;
}

} // namespace

/// SVG document builder over string_document (single page).
///
/// Template Method: do_build() drives the skeleton — collect the shared
/// style declarations by role, emit the document head and the style
/// block, then walk the page primitives (Builder pattern: every emit
/// call appends to the inherited out_ buffer). The four role-scoped
/// class registries (background/shape/border/text) are members instead
/// of render-time locals.
class svg_document : public string_document
{
public:
    explicit svg_document(const rendered_page &page) : page_(page) {}

protected:
    void do_build() override;

private:
    const rendered_page &page_;
    class_registry bg_{"bg-"};
    class_registry sh_{"sh-"};
    class_registry br_{"br-"};
    class_registry tx_{"tx-"};

    void collect_styles();
    void emit_shape(const placed_shape &s);
    void emit_image(const placed_image &im);
    void emit_border_lines(const placed_style &s, const rect &box, int cls);
    void emit_text(const placed_text &t);
    void emit_barcode(const placed_barcode &bc);
    void emit_plugin(const placed_plugin &p);
};

/// Render a barcode element: background, bars and human-readable text.
/// Barcodes are self-contained (inline fill) since their geometry is unique.
void svg_document::emit_barcode(const placed_barcode &bc)
{
    barcode_draw d;
    string err;
    if (!barcode_layout(bc, d, err))
        return;

    if (bc.style.background_mode == 1)
    {
        out_ += "  <rect fill=\"";
        out_ += color_to_string(bc.style.background_color);
        out_ += "\" x=\"";
        out_ += format(bc.box.x);
        out_ += "\" y=\"";
        out_ += format(bc.box.y);
        out_ += "\" width=\"";
        out_ += format(bc.box.w);
        out_ += "\" height=\"";
        out_ += format(bc.box.h);
        out_ += "\"/>\n";
    }

    const string fg = color_to_string(bc.foreground);
    for (const rect &r : d.bars)
    {
        out_ += "  <rect fill=\"";
        out_ += fg;
        out_ += "\" x=\"";
        out_ += format(r.x);
        out_ += "\" y=\"";
        out_ += format(r.y);
        out_ += "\" width=\"";
        out_ += format(r.w);
        out_ += "\" height=\"";
        out_ += format(r.h);
        out_ += "\"/>\n";
    }

    if (!d.text.empty())
    {
        out_ += "  <text text-anchor=\"middle\" font-family=\"monospace\" "
                "font-size=\"8pt\" fill=\"";
        out_ += fg;
        out_ += "\" x=\"";
        out_ += format(d.text_area.x + d.text_area.w / 2.0);
        out_ += "\" y=\"";
        out_ += format(d.text_area.y + d.text_area.h);
        out_ += "\">";
        out_ += escape_xml(d.text);
        out_ += "</text>\n";
    }
}

/// First pass: collect the distinct shared styles by role.
void svg_document::collect_styles()
{
    for (const placed_shape &s : page_.shapes)
    {
        string css;
        shape_css(s, css);
        sh_.add(css);
    }
    for (const placed_image &im : page_.images)
    {
        if (im.source.empty())
            continue;
        if (im.style.background_mode == 1)
        {
            string css;
            background_css(im.style, css);
            bg_.add(css);
        }
        if (im.style.borders != 0)
        {
            string css;
            border_css(im.style, css);
            br_.add(css);
        }
    }
    for (const placed_text &t : page_.texts)
    {
        if (t.style.background_mode == 1)
        {
            string css;
            background_css(t.style, css);
            bg_.add(css);
        }
        string css;
        text_css(t, css);
        tx_.add(css);
        if (t.style.borders != 0)
        {
            string bcss;
            border_css(t.style, bcss);
            br_.add(bcss);
        }
    }
}

/// Template Method: shared styles, document head, the page primitives.
void svg_document::do_build()
{
    collect_styles();

    out_ += "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    out_ += "<svg xmlns=\"http://www.w3.org/2000/svg\" "
            "xmlns:xlink=\"http://www.w3.org/1999/xlink\" width=\"";
    out_ += format(page_.page_size.w);
    out_ += "pt\" height=\"";
    out_ += format(page_.page_size.h);
    out_ += "pt\" viewBox=\"0 0 ";
    out_ += format(page_.page_size.w);
    out_ += " ";
    out_ += format(page_.page_size.h);
    out_ += "\">\n";
    if (!bg_.defs.empty() || !sh_.defs.empty() || !br_.defs.empty() ||
        !tx_.defs.empty())
    {
        out_ += "<style>\n";
        emit_style_section("background", bg_.defs, out_);
        emit_style_section("shapes", sh_.defs, out_);
        emit_style_section("borders", br_.defs, out_);
        emit_style_section("text", tx_.defs, out_);
        out_ += "</style>\n";
    }

    for (const placed_shape &s : page_.shapes)
        emit_shape(s);

    for (const placed_image &im : page_.images)
        emit_image(im);

    for (const placed_barcode &bc : page_.barcodes)
        emit_barcode(bc);

    for (const placed_chart &ch : page_.charts)
        render_chart_svg(ch, out_);

    for (const placed_plugin &p : page_.plugins)
        emit_plugin(p);

    for (const placed_text &t : page_.texts)
        emit_text(t);

    out_ += "</svg>\n";
}

/// Placeholder for a plugin-owned element: the engine knows nothing about
/// the element's semantics, so static exports draw a dashed grey frame
/// with the element tag; the HTML backend hands the fragment to a plugin.
void svg_document::emit_plugin(const placed_plugin &p)
{
    out_ += "  <rect x=\"";
    out_ += format(p.box.x);
    out_ += "\" y=\"";
    out_ += format(p.box.y);
    out_ += "\" width=\"";
    out_ += format(p.box.w);
    out_ += "\" height=\"";
    out_ += format(p.box.h);
    out_ += "\" fill=\"none\" stroke=\"#9aa0a6\" stroke-width=\"0.5\" "
            "stroke-dasharray=\"3,2\"/>\n";
    out_ += "  <text font-family=\"sans-serif\" font-size=\"8pt\" "
            "fill=\"#9aa0a6\" x=\"";
    out_ += format(p.box.x + 2.0);
    out_ += "\" y=\"";
    out_ += format(p.box.y + 9.0);
    out_ += "\">[";
    out_ += escape_xml(p.tag);
    out_ += "]</text>\n";
}

/// Emit one placed shape (line/rect/ellipse), sharing its style class.
void svg_document::emit_shape(const placed_shape &s)
{
    string css;
    shape_css(s, css);
    const int cls = sh_.add(css);
    switch (s.shape)
    {
    case shape_type::horizontal_line:
    {
        const double y = s.box.y + s.box.h / 2.0;
        out_ += "  <line class=\"sh-";
        out_ += std::to_string(cls);
        out_ += "\" x1=\"";
        out_ += format(s.box.x);
        out_ += "\" y1=\"";
        out_ += format(y);
        out_ += "\" x2=\"";
        out_ += format(s.box.right());
        out_ += "\" y2=\"";
        out_ += format(y);
        out_ += "\"/>\n";
        break;
    }
    case shape_type::vertical_line:
    {
        const double x = s.box.x + s.box.w / 2.0;
        out_ += "  <line class=\"sh-";
        out_ += std::to_string(cls);
        out_ += "\" x1=\"";
        out_ += format(x);
        out_ += "\" y1=\"";
        out_ += format(s.box.y);
        out_ += "\" x2=\"";
        out_ += format(x);
        out_ += "\" y2=\"";
        out_ += format(s.box.bottom());
        out_ += "\"/>\n";
        break;
    }
    case shape_type::ellipse:
    {
        out_ += "  <ellipse class=\"sh-";
        out_ += std::to_string(cls);
        out_ += "\" cx=\"";
        out_ += format(s.box.x + s.box.w / 2.0);
        out_ += "\" cy=\"";
        out_ += format(s.box.y + s.box.h / 2.0);
        out_ += "\" rx=\"";
        out_ += format(s.box.w / 2.0);
        out_ += "\" ry=\"";
        out_ += format(s.box.h / 2.0);
        out_ += "\"/>\n";
        break;
    }
    case shape_type::rectangle:
    default:
    {
        out_ += "  <rect class=\"sh-";
        out_ += std::to_string(cls);
        out_ += "\" x=\"";
        out_ += format(s.box.x);
        out_ += "\" y=\"";
        out_ += format(s.box.y);
        out_ += "\" width=\"";
        out_ += format(s.box.w);
        out_ += "\" height=\"";
        out_ += format(s.box.h);
        out_ += "\"";
        if (s.corner_radius > 0)
        {
            out_ += " rx=\"";
            out_ += format(s.corner_radius);
            out_ += "\"";
        }
        out_ += "/>\n";
        break;
    }
    }
}

/// Emit the four border lines for a framed element.
void svg_document::emit_border_lines(const placed_style &s, const rect &box,
                                     int cls)
{
    auto line = [&](double x1, double y1, double x2, double y2) {
        out_ += "  <line class=\"br-";
        out_ += std::to_string(cls);
        out_ += "\" x1=\"";
        out_ += format(x1);
        out_ += "\" y1=\"";
        out_ += format(y1);
        out_ += "\" x2=\"";
        out_ += format(x2);
        out_ += "\" y2=\"";
        out_ += format(y2);
        out_ += "\"/>\n";
    };
    if ((s.borders & border_side::top) != 0)
        line(box.x, box.y, box.right(), box.y);
    if ((s.borders & border_side::bottom) != 0)
        line(box.x, box.bottom(), box.right(), box.bottom());
    if ((s.borders & border_side::left) != 0)
        line(box.x, box.y, box.x, box.bottom());
    if ((s.borders & border_side::right) != 0)
        line(box.right(), box.y, box.right(), box.bottom());
}

/// Emit one image: linked anchor, optional background, the <image>
/// element and the frame borders.
void svg_document::emit_image(const placed_image &im)
{
    if (im.source.empty())
        return;
    // Linked image: background + <image> become one clickable anchor.
    const bool linked = !im.link.empty();
    if (linked)
    {
        out_ += "  <a xlink:href=\"";
        out_ += escape_xml(im.link);
        out_ += "\">";
    }
    if (im.style.background_mode == 1)
    {
        string css;
        background_css(im.style, css);
        out_ += "  <rect class=\"bg-";
        out_ += std::to_string(bg_.add(css));
        out_ += "\" x=\"";
        out_ += format(im.box.x);
        out_ += "\" y=\"";
        out_ += format(im.box.y);
        out_ += "\" width=\"";
        out_ += format(im.box.w);
        out_ += "\" height=\"";
        out_ += format(im.box.h);
        out_ += "\"/>\n";
    }
    out_ += "  <image x=\"";
    out_ += format(im.box.x);
    out_ += "\" y=\"";
    out_ += format(im.box.y);
    out_ += "\" width=\"";
    out_ += format(im.box.w);
    out_ += "\" height=\"";
    out_ += format(im.box.h);
    out_ += "\" xlink:href=\"";
    out_ += escape_xml(plat::uri_source(im.source));
    out_ += "\" preserveAspectRatio=\"";
    out_ += im.keep_aspect_ratio
                ? (im.center ? "xMidYMid meet" : "xMinYMin meet")
                : "none";
    out_ += "\"/>\n";
    if (linked)
        out_ += "  </a>\n";
    if (im.style.borders != 0)
    {
        string css;
        border_css(im.style, css);
        emit_border_lines(im.style, im.box, br_.add(css));
    }
}

/// Emit one text element: linked anchor, optional background, one
/// <text> per visual line and the frame borders.
void svg_document::emit_text(const placed_text &t)
{
    const double x = anchor_x(t);
    const double y = baseline_y(t);

    // Linked text: background box + all text lines share one anchor.
    const bool linked = !t.link.empty();
    if (linked)
    {
        out_ += "  <a xlink:href=\"";
        out_ += escape_xml(t.link);
        out_ += "\">";
    }

    if (t.style.background_mode == 1)
    {
        string css;
        background_css(t.style, css);
        out_ += "  <rect class=\"bg-";
        out_ += std::to_string(bg_.add(css));
        out_ += "\" x=\"";
        out_ += format(t.box.x);
        out_ += "\" y=\"";
        out_ += format(t.box.y);
        out_ += "\" width=\"";
        out_ += format(t.box.w);
        out_ += "\" height=\"";
        out_ += format(t.box.h);
        out_ += "\"/>\n";
    }

    string css;
    text_css(t, css);
    const string cls = std::to_string(tx_.add(css));

    // Split into visual lines; `<br>` in allowHtml content already
    // became '\n' during layout. Hand-built display lists may only
    // fill `text`, so fall back when `plain` is empty.
    const string &plain = t.plain.empty() ? t.text : t.plain;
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
    const double ascent = t.typeface.size_pt * 0.72;
    double line_y = y;
    if (lines.size() > 1)
    {
        // Multi-line block: align the whole block inside the box.
        const double block_h = lines.size() * line_h;
        if (t.valign == static_cast<int>(alignment::vcenter))
            line_y = t.content_box.y + t.content_box.h / 2.0 -
                     block_h / 2.0 + ascent;
        else if (t.valign == static_cast<int>(alignment::bottom))
            line_y = t.content_box.y + t.content_box.h - block_h + ascent;
        else
            line_y = t.content_box.y + ascent;
    }

    for (const string &line : lines)
    {
        out_ += "  <text class=\"tx-";
        out_ += cls;
        out_ += "\" x=\"";
        out_ += format(x);
        out_ += "\" y=\"";
        out_ += format(line_y);
        out_ += "\"";
        if (t.angle != 0.0)
        {
            // Rotate around the item box centre so the text stays
            // inside its frame (mirrors the designer canvas and the
            // HTML/PDF/PNG backends).
            out_ += " transform=\"rotate(";
            out_ += format(t.angle);
            out_ += " ";
            out_ += format(t.box.x + t.box.w / 2.0);
            out_ += " ";
            out_ += format(t.box.y + t.box.h / 2.0);
            out_ += ")\"";
        }
        out_ += ">";
        out_ += escape_xml(line);
        out_ += "</text>\n";
        line_y += line_h;
    }

    if (linked)
        out_ += "  </a>\n";

    if (t.style.borders != 0)
    {
        string bcss;
        border_css(t.style, bcss);
        emit_border_lines(t.style, t.box, br_.add(bcss));
    }
}

/// Public entry point: build the single-page SVG document.
string render_svg(const rendered_page &page)
{
    return svg_document(page).build();
}

} // namespace scheda
