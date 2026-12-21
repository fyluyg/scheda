//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        html_backend.cpp
/// \brief       HTML render backend implementation.
///
///              Emits a single self-contained HTML document (one <div> per
///              page) with absolutely-positioned text, shapes and images.
///              Shared styles (text, shape and image) are deduplicated into
///              CSS classes so the document does not repeat identical
///              declarations; only per-element geometry stays inline.
///
///              The backend is a class hierarchy over string_document:
///              html_document owns the shared-style registry and the
///              page-body primitives (Builder pattern); the two final
///              classes differ only in their chrome — html_export_document
///              emits a print-ready static page stack, html_preview_document
///              adds the interactive toolbar and paging script (Template
///              Method: do_build() drives the shared skeleton, the variants
///              fill in emit_styles/emit_chrome/emit_footer).
///
/// \version     v0.8.0
/// \author      fylu
/// \date        2026-12-12
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-16 | 0.5.0 | fylu | Single-page preview variant
///                              (page_only_ + render_preview_html_page):
///                              one page per document, toolbar pages via
///                              ?page= reload — memory/transfer O(1 page)
///                              for hundreds-of-pages reports
/// 2026-12-16 | 0.6.0 | fylu | Image neutral container: every image is
///                              wrapped in div.scheda-image (data-src +
///                              data-ext-id) with a plain <img> fallback;
///                              the .glb special case is dropped — the
///                              engine no longer knows the media type, a
///                              plugin upgrades by source convention
/// 2026-12-16 | 0.7.0 | fylu | Element-alias markers: aliased chart/table
///                              containers carry data-upgrade (authoring tag,
///                              e.g. a plugin's alias tag) so a
///                              plugin upgrades only marked elements while a
///                              plain <Table> stays static; every neutral
///                              container also carries data-name (objectName)
///                              for a plugin-side declarative directive
///                              targeting
/// 2026-12-18 | 0.8.0 | fylu | Print button prefers the native host
///                              print channel (POST /api/print: OS print
///                              dialog, every page, no browser URL footer);
///                              hosts without the endpoint fall back to
///                              window.print()
//********************************************************************
#include "backends/html_backend.hpp"

#include "backends/barcode_render.hpp"
#include "backends/chart_render.hpp"
#include "backends/string_document.hpp"

#include "plat/plat_util.hpp"

#include <cstdio>
#include <map>
#include <vector>

namespace scheda
{

/// HTML document builder. The two flavours (static export, interactive
/// preview) share the style registry and the page-body primitives.
///
/// Template Method: do_build() drives the shared skeleton (document head
/// -> variant style rules -> shared class definitions -> variant chrome
/// -> page loop -> variant footer); the variants only fill in their own
/// chrome hooks.
class html_document : public string_document
{
public:
    explicit html_document(const layout_result &result) : result_(result) {}

    /// When >= 0, only that single page (0-based) is emitted into the
    /// document body (the single-page preview variant); -1 emits every
    /// page. Must be set before build().
    void set_page_only(int page) { page_only_ = page; }

protected:
    /// Template Method skeleton shared by both flavours.
    void do_build() final;

    /// Variant hooks: style rules (emitted before the shared class
    /// definitions), body chrome (toolbar/stage), closing footer.
    virtual void emit_styles() = 0;
    virtual void emit_chrome() = 0;
    virtual void emit_footer() = 0;

    const layout_result &result_;

    /// Single-page filter (see set_page_only): -1 emits all pages.
    int page_only_ = -1;

    // ── Shared-style registry: the first pass collects the distinct CSS
    //    declarations, the page pass looks them up by class id. ──
    std::map<string, int> ids_;
    std::vector<string> defs_;
    void collect_styles();
    int class_id(const string &css);

    // ── Page primitives (Builder: everything appends to out_). ──
    void emit_page(const rendered_page &page);
    void emit_page_body(const rendered_page &page);
    string emit_shape(const placed_shape &s, int cls, double dx = 0.0,
                        double dy = 0.0);
    void emit_image(const placed_image &im, int cls);
    void emit_barcode(const placed_barcode &bc);
    void emit_text(const placed_text &t, double dx = 0.0, double dy = 0.0);
    void emit_chart(const placed_chart &ch, int seq,
                    const rendered_page &page);
    void emit_table(const placed_table &t, const rendered_page &page);
    void emit_plugin(const placed_plugin &p);

    // ── Style-declaration helpers (write into a scratch string that
    //    class_id() deduplicates; the emit_* primitives reuse them). ──
    static const char *justify_content(const placed_text &t);
    static const char *align_items(const placed_text &t);
    static const char *line_style_css(int style);
    static void emit_css_opacity(int opacity, string &out);
    static void emit_css_borders(const placed_style &s, string &out);
    static void emit_css_background(const placed_style &s, string &out);
    static void text_shared_css(const placed_text &t, string &out);
    static void shape_css(const placed_shape &s, string &out);
    static void image_css(const placed_image &im, string &out);

    // ── Plugin extension-point helpers:
    //    the engine stays library-neutral — it only marks chart/image/
    //    table regions with neutral containers a plugin may upgrade. ──
    static string attr_escape(const string &s);
    static string table_json_escape(const string &s);
    static void table_snapshot_json(const placed_table &t, string &out);
    static void plugin_snapshot_json(const placed_plugin &p, string &out);
};

/// Static export document: one page after another, print-ready.
class html_export_document final : public html_document
{
public:
    using html_document::html_document;

protected:
    void emit_styles() override;
    void emit_chrome() override {}
    void emit_footer() override;
};

/// Interactive preview document: one page shown at a time with a fixed
/// toolbar (page navigation, zoom, fit-width, fit-page). Pure HTML/CSS/JS,
/// no external dependencies.
class html_preview_document final : public html_document
{
public:
    using html_document::html_document;

protected:
    void emit_styles() override;
    void emit_chrome() override;
    void emit_footer() override;
};

// ── Style-declaration helpers ──────────────────────────────────────

const char *html_document::justify_content(const placed_text &t)
{
    switch (t.halign)
    {
    case static_cast<int>(alignment::hcenter):
        return "center";
    case static_cast<int>(alignment::right):
        return "flex-end";
    default:
        return "flex-start";
    }
}

const char *html_document::align_items(const placed_text &t)
{
    switch (t.valign)
    {
    case static_cast<int>(alignment::vcenter):
        return "center";
    case static_cast<int>(alignment::bottom):
        return "flex-end";
    default:
        return "flex-start";
    }
}

const char *html_document::line_style_css(int style)
{
    switch (style)
    {
    case static_cast<int>(line_style::dashed):
        return "dashed";
    case static_cast<int>(line_style::dotted):
        return "dotted";
    case static_cast<int>(line_style::doubled):
        return "double";
    default:
        return "solid";
    }
}

void html_document::emit_css_opacity(int opacity, string &out)
{
    if (opacity >= 0 && opacity < 100)
    {
        out += "opacity:";
        out += format(opacity / 100.0);
        out += ";";
    }
}

void html_document::emit_css_borders(const placed_style &s, string &out)
{
    if (s.borders == 0)
        return;
    const char *style = line_style_css(s.border_style);
    auto side = [&](int flag, const char *name)
    {
        if ((s.borders & flag) != 0)
        {
            out += "border-";
            out += name;
            out += ":";
            out += format(s.border_line_size);
            out += "pt ";
            out += style;
            out += " ";
            out += color_to_string(s.border_color);
            out += ";";
        }
    };
    side(border_side::top, "top");
    side(border_side::bottom, "bottom");
    side(border_side::left, "left");
    side(border_side::right, "right");
}

void html_document::emit_css_background(const placed_style &s, string &out)
{
    if (s.background_mode == 1)
    {
        out += "background-color:";
        out += color_to_string(s.background_color);
        out += ";";
    }
}

/// Shared text declarations: everything except left/top/width/height, which
/// are unique per element and therefore kept inline. The cell is a flexbox so
/// the text fills the full item rect and honours both alignments.
void html_document::text_shared_css(const placed_text &t, string &out)
{
    out += "position:absolute;box-sizing:border-box;display:flex;"
            "justify-content:";
    out += justify_content(t);
    out += ";align-items:";
    out += align_items(t);
    out += ";font-family:";
    out += escape_xml(t.typeface.family);
    out += ";font-size:";
    out += format(t.typeface.size_pt);
    out += "pt;color:";
    out += color_to_string(t.foreground);
    out += ";white-space:nowrap;overflow:hidden;";
    if (t.typeface.bold)
        out += "font-weight:bold;";
    if (t.typeface.italic)
        out += "font-style:italic;";
    if (t.typeface.underline)
        out += "text-decoration:underline;";
    emit_css_background(t.style, out);
    emit_css_borders(t.style, out);
    emit_css_opacity(t.style.opacity, out);
}

/// Register a shared declaration, returning its 0-based class id.
int html_document::class_id(const string &css)
{
    const auto it = ids_.find(css);
    if (it != ids_.end())
        return it->second;
    const int id = static_cast<int>(defs_.size());
    ids_[css] = id;
    defs_.push_back(".c" + std::to_string(id) + "{" + css + "}\n");
    return id;
}

/// Shared shape declarations (line/rect/ellipse), excluding geometry.
void html_document::shape_css(const placed_shape &s, string &out)
{
    out += "position:absolute;box-sizing:border-box;";
    switch (s.shape)
    {
    case shape_type::horizontal_line:
        if (s.stroke.style == line_style::none)
            break;
        out += "height:0;border-top:";
        out += format(s.stroke.width);
        out += "pt ";
        out += line_style_css(static_cast<int>(s.stroke.style));
        out += " ";
        out += color_to_string(s.stroke.c);
        out += ";";
        break;
    case shape_type::vertical_line:
        if (s.stroke.style == line_style::none)
            break;
        out += "width:0;border-left:";
        out += format(s.stroke.width);
        out += "pt ";
        out += line_style_css(static_cast<int>(s.stroke.style));
        out += " ";
        out += color_to_string(s.stroke.c);
        out += ";";
        break;
    case shape_type::ellipse:
    case shape_type::rectangle:
    default:
        if (s.fill.solid)
        {
            out += "background-color:";
            out += color_to_string(s.fill.c);
            out += ";";
        }
        if (s.stroke.style != line_style::none)
        {
            out += "border:";
            out += format(s.stroke.width);
            out += "pt ";
            out += line_style_css(static_cast<int>(s.stroke.style));
            out += " ";
            out += color_to_string(s.stroke.c);
            out += ";";
        }
        if (s.shape == shape_type::ellipse)
            out += "border-radius:50%;";
        else
        {
            out += "border-radius:";
            out += format(s.corner_radius);
            out += "pt;";
        }
        break;
    }
    emit_css_opacity(s.opacity, out);
}

/// Shared image declarations (object-fit/background/borders), excluding
/// geometry and the source URL.
void html_document::image_css(const placed_image &im, string &out)
{
    out += "position:absolute;box-sizing:border-box;object-fit:";
    out += im.keep_aspect_ratio ? "contain" : "fill";
    out += ";";
    emit_css_background(im.style, out);
    emit_css_borders(im.style, out);
    emit_css_opacity(im.style.opacity, out);
}

// ── Page primitives ────────────────────────────────────────────────

/// Emit one placed shape. Returns the emitted fragment so the caller can
/// wrap drilled shapes into a navigation anchor before appending it.
string html_document::emit_shape(const placed_shape &s, int cls,
                                    double dx, double dy)
{
    string out;
    switch (s.shape)
    {
    case shape_type::horizontal_line:
    {
        out += "    <div class=\"c";
        out += std::to_string(cls);
        out += "\" style=\"left:";
        out += format(s.box.x + dx);
        out += "pt;top:";
        out += format(s.box.y + dy + s.box.h / 2.0 - s.stroke.width / 2.0);
        out += "pt;width:";
        out += format(s.box.w);
        out += "pt;\"></div>\n";
        break;
    }
    case shape_type::vertical_line:
    {
        out += "    <div class=\"c";
        out += std::to_string(cls);
        out += "\" style=\"left:";
        out += format(s.box.x + dx + s.box.w / 2.0 -
                        s.stroke.width / 2.0);
        out += "pt;top:";
        out += format(s.box.y + dy);
        out += "pt;height:";
        out += format(s.box.h);
        out += "pt;\"></div>\n";
        break;
    }
    case shape_type::ellipse:
    case shape_type::rectangle:
    default:
    {
        out += "    <div class=\"c";
        out += std::to_string(cls);
        out += "\" style=\"left:";
        out += format(s.box.x + dx);
        out += "pt;top:";
        out += format(s.box.y + dy);
        out += "pt;width:";
        out += format(s.box.w);
        out += "pt;height:";
        out += format(s.box.h);
        out += "pt;\"></div>\n";
        break;
    }
    }
    return out;
}

/// Normalise an image source for use as a URI reference (img src /
/// data-src); the implementation lives in plat_util.hpp.
void html_document::emit_image(const placed_image &im, int cls)
{
    if (im.source.empty())
        return;
    // A linked image becomes one big anchor; the new tab keeps the
    // viewer preview state (the link target replaces the preview tab
    // otherwise).
    const bool linked = !im.link.empty();
    if (linked)
    {
        out_ += "    <a href=\"";
        out_ += escape_xml(im.link);
        out_ += "\" target=\"_blank\">";
    }
    // Neutral image container: every image is wrapped in
    // div.scheda-image (data-src + stable data-ext-id) with a plain
    // <img> inside as the no-plugin fallback. A plugin upgrades the
    // container by source convention (e.g. a plugin-side bridge turns a
    // *.glb source into an interactive 3D viewport); the engine
    // itself has no knowledge of the media type.
    out_ += "    <div class=\"scheda-image\" data-src=\"";
    out_ += attr_escape(plat::uri_source(im.source));
    out_ += "\" data-ext-id=\"";
    out_ += attr_escape(im.id);
    out_ += '\"';
    if (!im.name.empty())
    {
        out_ += " data-name=\"";
        out_ += attr_escape(im.name);
        out_ += '\"';
    }
    out_ += " style=\"position:absolute;left:";
    out_ += format(im.box.x);
    out_ += "pt;top:";
    out_ += format(im.box.y);
    out_ += "pt;width:";
    out_ += format(im.box.w);
    out_ += "pt;height:";
    out_ += format(im.box.h);
    out_ += "pt;overflow:hidden;\"><img class=\"c";
    out_ += std::to_string(cls);
    out_ += "\" src=\"";
    out_ += escape_xml(plat::uri_source(im.source));
    out_ += "\" style=\"width:100%;height:100%;\" alt=\"\"></div>\n";
    if (linked)
        out_ += "    </a>\n";
}

/// Render a barcode as absolutely-positioned bars plus its human-readable
/// text. Inline styles are used because every bar has unique geometry.
void html_document::emit_barcode(const placed_barcode &bc)
{
    barcode_draw d;
    string err;
    if (!barcode_layout(bc, d, err))
        return;

    if (bc.style.background_mode == 1)
    {
        out_ += "    <div style=\"position:absolute;left:";
        out_ += format(bc.box.x);
        out_ += "pt;top:";
        out_ += format(bc.box.y);
        out_ += "pt;width:";
        out_ += format(bc.box.w);
        out_ += "pt;height:";
        out_ += format(bc.box.h);
        out_ += "pt;background-color:";
        out_ += color_to_string(bc.style.background_color);
        out_ += ";\"></div>\n";
    }

    const string fg = color_to_string(bc.foreground);
    for (const rect &r : d.bars)
    {
        out_ += "    <div style=\"position:absolute;left:";
        out_ += format(r.x);
        out_ += "pt;top:";
        out_ += format(r.y);
        out_ += "pt;width:";
        out_ += format(r.w);
        out_ += "pt;height:";
        out_ += format(r.h);
        out_ += "pt;background-color:";
        out_ += fg;
        out_ += ";\"></div>\n";
    }

    if (!d.text.empty())
    {
        out_ += "    <div style=\"position:absolute;left:";
        out_ += format(d.text_area.x);
        out_ += "pt;top:";
        out_ += format(d.text_area.y);
        out_ += "pt;width:";
        out_ += format(d.text_area.w);
        out_ += "pt;height:";
        out_ += format(d.text_area.h);
        out_ += "pt;display:flex;justify-content:center;align-items:flex-end;"
                "font-family:monospace;font-size:8pt;color:";
        out_ += fg;
        out_ += ";white-space:nowrap;overflow:hidden;\">";
        out_ += escape_xml(d.text);
        out_ += "</div>\n";
    }
}

/// Emit one placed text as an absolutely-positioned div. `dx`/`dy`
/// shift the coordinates (table primitives are emitted inside a
/// container positioned at the table box, so they subtract its origin).
void html_document::emit_text(const placed_text &t, double dx, double dy)
{
    string css;
    text_shared_css(t, css);
    out_ += "    <div class=\"c";
    out_ += std::to_string(ids_.at(css));
    out_ += "\" style=\"left:";
    out_ += format(t.box.x + dx);
    out_ += "pt;top:";
    out_ += format(t.box.y + dy);
    out_ += "pt;width:";
    out_ += format(t.box.w);
    out_ += "pt;height:";
    out_ += format(t.box.h);
    out_ += "pt;";
    // CSS rotation defaults to transform-origin at the element
    // centre, which is exactly the item box centre used by every
    // other backend.
    if (t.angle != 0.0)
    {
        out_ += "transform:rotate(";
        out_ += format(t.angle);
        out_ += "deg);";
    }
    const double pl = t.content_box.x - t.box.x;
    const double ptop = t.content_box.y - t.box.y;
    const double pr = t.box.right() - t.content_box.right();
    const double pbot = t.box.bottom() - t.content_box.bottom();
    if (pl != 0.0 || ptop != 0.0 || pr != 0.0 || pbot != 0.0)
    {
        out_ += "padding:";
        out_ += format(ptop);
        out_ += "pt ";
        out_ += format(pr);
        out_ += "pt ";
        out_ += format(pbot);
        out_ += "pt ";
        out_ += format(pl);
        out_ += "pt;";
    }
    out_ += "\">";
    // Drill-down navigation (plan E) takes precedence over the plain
    // hyperlink — the two would produce nested anchors. The drill URL
    // is a bare query (`report=…&params…`): a relative link keeps the
    // current preview page and lets the viewer swap the template.
    if (!t.drill.empty())
    {
        out_ += "<a href=\"?";
        out_ += escape_xml(t.drill);
        out_ += "\">";
    }
    else if (!t.link.empty())
    {
        // Linked text: wrap the (already HTML-escaped or raw-html)
        // content in an anchor opening in a new tab.
        out_ += "<a href=\"";
        out_ += escape_xml(t.link);
        out_ += "\" target=\"_blank\">";
    }
    out_ += t.allow_html ? t.text : escape_xml(t.text);
    if (!t.drill.empty() || !t.link.empty())
        out_ += "</a>";
    out_ += "</div>\n";
}

/// Neutral chart container: the per-page index lets a plugin pair each div
/// with sc_page_chart_at(page, index); the static SVG inside stays the
/// no-plugin fallback. The SVG keeps drawing in page coordinates, so it is
/// shifted back to the page origin by the negative box offset while the
/// div marks the chart box. The drill URL rides along as a neutral data
/// attribute.
void html_document::emit_chart(const placed_chart &ch, int seq,
                                const rendered_page &page)
{
    out_ += "<div class=\"scheda-chart\" data-chart-id=\"";
    out_ += std::to_string(seq);
    out_ += '\"';
    if (!ch.upgrade.empty())
    {
        out_ += " data-upgrade=\"";
        out_ += attr_escape(ch.upgrade);
        out_ += '\"';
    }
    if (!ch.name.empty())
    {
        out_ += " data-name=\"";
        out_ += attr_escape(ch.name);
        out_ += '\"';
    }
    if (!ch.drill.empty())
    {
        out_ += " data-drill='";
        out_ += attr_escape(ch.drill);
        out_ += '\'';
    }
    out_ += " style=\"position:absolute;left:";
    out_ += format(ch.box.x);
    out_ += "pt;top:";
    out_ += format(ch.box.y);
    out_ += "pt;width:";
    out_ += format(ch.box.w);
    out_ += "pt;height:";
    out_ += format(ch.box.h);
    out_ += "pt;\">";
    if (!ch.drill.empty())
    {
        // The anchor fills the container box (the SVG below spans the
        // whole page and ignores pointer events, so the clickable area
        // must come from the <a> itself).
        out_ += "<a href=\"?";
        out_ += escape_xml(ch.drill);
        out_ += "\" style=\"text-decoration:none;display:block;"
                "width:100%;height:100%\">";
    }
    // The static SVG keeps drawing in page coordinates, so it spans the
    // whole page and is shifted back to the page origin. It must never
    // take pointer events: embedded <svg> roots hit-test their whole CSS
    // box, so a page-sized SVG would swallow the mouse over every chart
    // rendered earlier in the document (e.g. upgraded plugin containers).
    out_ += "<svg style=\"position:absolute;left:";
    out_ += format(-ch.box.x);
    out_ += "pt;top:";
    out_ += format(-ch.box.y);
    out_ += "pt;overflow:visible;pointer-events:none\" width=\"";
    out_ += format(page.page_size.w);
    out_ += "pt\" height=\"";
    out_ += format(page.page_size.h);
    out_ += "pt\" viewBox=\"0 0 ";
    out_ += format(page.page_size.w);
    out_ += ' ';
    out_ += format(page.page_size.h);
    out_ += "\">";
    render_chart_svg(ch, out_);
    out_ += "</svg>";
    if (!ch.drill.empty())
        out_ += "</a>";
    out_ += "</div>\n";
}

/// Neutral table container: wraps the table's static grid in
/// div.scheda-table carrying the semantic snapshot (data-table). The grid
/// primitives keep page coordinates, so the container offsets them by the
/// table box origin. A plugin may replace the container's contents with an
/// interactive grid; without a plugin the static grid renders untouched.
void html_document::emit_table(const placed_table &t,
                                const rendered_page &page)
{
    out_ += "<div class=\"scheda-table\"";
    if (!t.upgrade.empty())
    {
        out_ += " data-upgrade=\"";
        out_ += attr_escape(t.upgrade);
        out_ += '\"';
    }
    if (!t.name.empty())
    {
        out_ += " data-name=\"";
        out_ += attr_escape(t.name);
        out_ += '\"';
    }
    out_ += " data-table='";
    table_snapshot_json(t, out_);
    out_ += "' style=\"position:absolute;left:";
    out_ += format(t.box.x);
    out_ += "pt;top:";
    out_ += format(t.box.y);
    out_ += "pt;width:";
    out_ += format(t.box.w);
    out_ += "pt;height:";
    out_ += format(t.box.h);
    out_ += "pt;overflow:hidden;\">\n";
    const double dx = -t.box.x;
    const double dy = -t.box.y;
    for (std::size_t i = t.shapes_begin;
            i < t.shapes_end && i < page.shapes.size(); ++i)
    {
        string css;
        shape_css(page.shapes[i], css);
        out_ += emit_shape(page.shapes[i], ids_.at(css), dx, dy);
    }
    for (std::size_t i = t.texts_begin;
            i < t.texts_end && i < page.texts.size(); ++i)
        emit_text(page.texts[i], dx, dy);
    out_ += "</div>\n";
}

/// Neutral plugin-element container: wraps a plugin_item in a
/// div.scheda-extension carrying the substituted fragment and the row
/// snapshot (data-json). A plugin upgrades the container into its
/// interactive element (per the plugin's alias tag); without a plugin the
/// dashed placeholder frame with the element tag stays visible.
void html_document::emit_plugin(const placed_plugin &p)
{
    out_ += "<div class=\"scheda-extension\" data-ext=\"";
    out_ += attr_escape(p.tag);
    out_ += "\" data-ext-id=\"";
    out_ += attr_escape(p.id);
    out_ += '\"';
    if (!p.name.empty())
    {
        out_ += " data-name=\"";
        out_ += attr_escape(p.name);
        out_ += '\"';
    }
    out_ += " data-json='";
    plugin_snapshot_json(p, out_);
    out_ += "' style=\"position:absolute;left:";
    out_ += format(p.box.x);
    out_ += "pt;top:";
    out_ += format(p.box.y);
    out_ += "pt;width:";
    out_ += format(p.box.w);
    out_ += "pt;height:";
    out_ += format(p.box.h);
    out_ += "pt;overflow:hidden;border:0.5pt dashed #c0c4c8;\">";
    out_ += "<div style=\"position:absolute;left:2pt;top:2pt;font:8pt sans-serif;color:#9aa0a6;\">";
    out_ += escape_xml(p.tag);
    out_ += "</div>";
    out_ += "</div>\n";
}

/// Compact JSON snapshot of a placed plugin element (single-quoted
/// attribute payload): {"tag":...,"xml":...,"drill":...,"cols":[..],
/// "rows":[[..]]}. Library-neutral: a plugin maps it onto its own
/// element semantics; the placeholder frame is the no-plugin fallback.
void html_document::plugin_snapshot_json(const placed_plugin &p, string &out)
{
    out += "{\"tag\":\"";
    out += table_json_escape(p.tag);
    out += "\",\"xml\":\"";
    out += table_json_escape(p.xml);
    out += "\",\"drill\":\"";
    out += table_json_escape(p.drill);
    out += "\",\"cols\":[";
    for (std::size_t i = 0; i < p.cols.size(); ++i)
    {
        if (i != 0)
            out += ',';
        out += '"';
        out += table_json_escape(p.cols[i]);
        out += '"';
    }
    out += "],\"rows\":[";
    for (std::size_t r = 0; r < p.rows.size(); ++r)
    {
        if (r != 0)
            out += ',';
        out += '[';
        for (std::size_t i = 0; i < p.rows[r].size(); ++i)
        {
            if (i != 0)
                out += ',';
            out += '"';
            out += table_json_escape(p.rows[r][i]);
            out += '"';
        }
        out += ']';
    }
    out += "]}";
}

// ── Plugin extension-point helpers ─────

/// Escape for a single-quoted HTML attribute: escape_xml plus the
/// apostrophe itself (URLs like the drill query may contain raw quotes).
string html_document::attr_escape(const string &s)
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
        case '\'':
            out += "&#39;";
            break;
        default:
            out += c;
            break;
        }
    }
    return out;
}

/// Escape a string for the JSON inside a single-quoted HTML attribute:
/// standard JSON escapes plus the apostrophe itself (as \u0027, which
/// JSON decodes back to ' and keeps the attribute quoting intact) and
/// the ampersand (as \u0026, so an XML entity inside the payload —
/// e.g. &quot; in a rebuilt plugin fragment — survives the HTML
/// attribute parsing as \u0026quot; and only resolves when the consumer
/// parses the fragment as XML).
string html_document::table_json_escape(const string &s)
{
    string out;
    out.reserve(s.size() + 2);
    for (const char c : s)
    {
        switch (c)
        {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\'':
            out += "\\u0027";
            break;
        case '&':
            out += "\\u0026";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (static_cast<unsigned char>(c) < 0x20)
            {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x",
                                static_cast<unsigned char>(c));
                out += buf;
            }
            else
                out += c;
        }
    }
    return out;
}

/// Compact JSON snapshot of a placed table (single-quoted attribute
/// payload): {"h":[headers],"w":[widths],"r":[{"c":[cells],"d":drill,
/// "s":is_summary}]}. Library-neutral: a plugin maps it onto an
/// interactive grid; the wrapped primitives stay the static fallback.
void html_document::table_snapshot_json(const placed_table &t, string &out)
{
    out += "{\"h\":[";
    for (std::size_t i = 0; i < t.headers.size(); ++i)
    {
        if (i != 0)
            out += ',';
        out += '"';
        out += table_json_escape(t.headers[i]);
        out += '"';
    }
    out += "],\"w\":[";
    for (std::size_t i = 0; i < t.col_widths.size(); ++i)
    {
        if (i != 0)
            out += ',';
        out += format(t.col_widths[i]);
    }
    out += "],\"r\":[";
    for (std::size_t r = 0; r < t.rows.size(); ++r)
    {
        if (r != 0)
            out += ',';
        const placed_table_row &row = t.rows[r];
        out += "{\"c\":[";
        for (std::size_t i = 0; i < row.cells.size(); ++i)
        {
            if (i != 0)
                out += ',';
            out += '"';
            out += table_json_escape(row.cells[i]);
            out += '"';
        }
        out += "],\"d\":\"";
        out += table_json_escape(row.drill);
        out += "\"";
        if (row.is_summary)
            out += ",\"s\":true";
        out += '}';
    }
    out += "]}";
}

// ── Document assembly ──────────────────────────────────────────────

/// Emit the page's primitives (shapes, images, texts, barcodes, charts)
/// inside an already-open page container. Shared between the plain export
/// and the interactive preview. Chart, image and table regions are wrapped
/// in neutral containers (class + per-page index + box) that plugins may
/// upgrade via sc_report_set_html_processor; without a plugin the static
/// fallback content renders untouched.
void html_document::emit_page_body(const rendered_page &page)
{
    // Table grouping: each top-level table owns a contiguous span of
    // the page's shapes/texts (see placed_table); those primitives are
    // emitted inside the table's neutral container at the end, so the
    // plain loops below skip them.
    std::vector<int> shape_table(page.shapes.size(), -1);
    std::vector<int> text_table(page.texts.size(), -1);
    for (std::size_t ti = 0; ti < page.tables.size(); ++ti)
    {
        const placed_table &t = page.tables[ti];
        for (std::size_t i = t.shapes_begin;
                i < t.shapes_end && i < page.shapes.size(); ++i)
            shape_table[i] = static_cast<int>(ti);
        for (std::size_t i = t.texts_begin;
                i < t.texts_end && i < page.texts.size(); ++i)
            text_table[i] = static_cast<int>(ti);
    }

    for (std::size_t si = 0; si < page.shapes.size(); ++si)
    {
        if (shape_table[si] != -1)
            continue;
        const placed_shape &s = page.shapes[si];
        string css;
        shape_css(s, css);
        const string body = emit_shape(s, ids_.at(css));
        if (s.drill.empty())
        {
            out_ += body;
            continue;
        }
        // A drilled shape becomes one big navigation link (plan E).
        out_ += "    <a href=\"?";
        out_ += escape_xml(s.drill);
        out_ += "\" style=\"text-decoration:none\">";
        out_ += body;
        out_ += "</a>\n";
    }
    for (const placed_image &im : page.images)
    {
        if (im.source.empty())
            continue;
        // Every image goes through the neutral scheda-image container
        // (emit_image); the media type is a plugin concern only.
        string css;
        image_css(im, css);
        emit_image(im, ids_.at(css));
    }
    for (std::size_t ti = 0; ti < page.texts.size(); ++ti)
    {
        if (text_table[ti] != -1)
            continue;
        emit_text(page.texts[ti]);
    }
    for (const placed_barcode &bc : page.barcodes)
        emit_barcode(bc);
    int chart_seq = 0;
    for (const placed_chart &ch : page.charts)
        emit_chart(ch, chart_seq++, page);
    for (const placed_table &t : page.tables)
        emit_table(t, page);
    for (const placed_plugin &p : page.plugins)
        emit_plugin(p);
}

/// Collect the distinct shared styles for every page of the result.
void html_document::collect_styles()
{
    for (const rendered_page &page : result_.pages)
    {
        for (const placed_text &t : page.texts)
        {
            string css;
            text_shared_css(t, css);
            class_id(css);
        }
        for (const placed_shape &s : page.shapes)
        {
            string css;
            shape_css(s, css);
            class_id(css);
        }
        for (const placed_image &im : page.images)
        {
            if (im.source.empty())
                continue;
            string css;
            image_css(im, css);
            class_id(css);
        }
    }
}

/// Template Method: the skeleton both flavours agree on — document head,
/// variant style rules, shared class definitions, variant chrome, the
/// page loop, variant footer.
void html_document::do_build()
{
    // First pass: collect the distinct shared styles.
    collect_styles();

    out_ += "<!DOCTYPE html>\n<html><head><meta charset=\"utf-8\">\n<style>\n";
    emit_styles();
    for (const string &d : defs_)
        out_ += d;
    out_ += "</style></head><body>\n";
    emit_chrome();
    for (std::size_t i = 0; i < result_.pages.size(); ++i)
    {
        if (page_only_ >= 0 && static_cast<int>(i) != page_only_)
            continue;
        emit_page(result_.pages[i]);
    }
    emit_footer();
}

/// Emit one page: an absolutely-positioned box with the page's
/// primitives inside (identical in both flavours).
void html_document::emit_page(const rendered_page &page)
{
    out_ += "<div class=\"page\" style=\"width:";
    out_ += format(page.page_size.w);
    out_ += "pt;height:";
    out_ += format(page.page_size.h);
    out_ += "pt;\">\n";
    emit_page_body(page);
    out_ += "</div>\n";
}

// ── Static export flavour ──────────────────────────────────────────

void html_export_document::emit_styles()
{
    out_ += "body{background:#eceff1;margin:0;padding:24px;font-family:sans-serif;}\n";
    out_ += ".page{position:relative;background:#fff;margin:0 auto 24px;"
            "box-shadow:0 2px 8px rgba(0,0,0,.18);}\n";
    // Browser printing: without these rules the browser re-paginates the
    // absolutely-positioned page boxes on its own paper size, cutting rows
    // in half and emitting blank pages. The first page's size drives the
    // sheet; each .page becomes exactly one printed page (the designer's
    // Print button and Ctrl+P on an exported HTML both land here).
    if (!result_.pages.empty())
    {
        out_ += "@page{size:";
        out_ += format(result_.pages[0].page_size.w);
        out_ += "pt ";
        out_ += format(result_.pages[0].page_size.h);
        out_ += "pt;margin:0;}\n";
    }
    out_ += "@media print{body{background:#fff;padding:0;}"
            ".page{margin:0;box-shadow:none;break-inside:avoid;"
            "page-break-after:always;break-after:page;}"
            ".page:last-child{page-break-after:auto;break-after:auto;}}\n";
}

void html_export_document::emit_footer()
{
    out_ += "</body></html>\n";
}

// ── Interactive preview flavour ────────────────────────────────────

void html_preview_document::emit_styles()
{
    // Light chrome: a white floating toolbar with pill buttons and a soft
    // gradient backdrop, matching the viewer's index / parameter pages.
    out_ += "body{margin:0;font-family:system-ui,sans-serif;color:#1f2937;"
            "background:linear-gradient(160deg,#eef2f7 0%,#e3e9f2 100%);"
            "min-height:100vh;}\n";
    out_ += ".toolbar{position:fixed;top:12px;left:50%;z-index:10;"
            "transform:translateX(-50%);display:flex;align-items:center;"
            "gap:4px;padding:6px 10px;background:rgba(255,255,255,.92);"
            "backdrop-filter:blur(8px);border:1px solid #e2e8f0;"
            "border-radius:999px;box-shadow:0 8px 24px rgba(15,23,42,.12);"
            "max-width:calc(100vw - 24px);flex-wrap:wrap;"
            "justify-content:center;}\n";
    out_ += ".toolbar button{background:#f1f5f9;color:#334155;border:1px solid "
            "#e2e8f0;border-radius:999px;padding:6px 12px;cursor:pointer;"
            "font-size:13px;font-family:inherit;transition:background .15s,"
            "color .15s,border-color .15s;}\n";
    out_ += ".toolbar button:hover{background:#dbeafe;color:#1d4ed8;"
            "border-color:#bfdbfe;}\n";
    out_ += ".toolbar button:disabled{opacity:.4;cursor:default;}\n";
    out_ += ".toolbar .spacer{flex:1;}\n";
    out_ += ".toolbar .group{display:flex;align-items:center;gap:4px;"
            "padding:0 8px;}\n";
    out_ += ".toolbar .group+.group{border-left:1px solid #e2e8f0;}\n";
    out_ += ".toolbar .pagebox{display:flex;align-items:center;gap:6px;"
            "color:#64748b;font-size:13px;}\n";
    out_ += ".toolbar input{width:44px;text-align:center;border:1px solid "
            "#cbd5e1;border-radius:999px;background:#fff;padding:5px 4px;"
            "font-size:13px;font-family:inherit;color:#1f2937;}\n";
    out_ += ".toolbar input:focus{outline:none;border-color:#2563eb;"
            "box-shadow:0 0 0 3px rgba(37,99,235,.15);}\n";
    out_ += ".toolbar #zoomlabel{min-width:44px;text-align:center;color:#475569;"
            "font-size:13px;font-weight:550;}\n";
    out_ += ".toolbar .print{background:linear-gradient(135deg,#2563eb,#1e40af);"
            "color:#fff;border:1px solid transparent;}\n";
    out_ += ".toolbar .print:hover{background:linear-gradient(135deg,#1d4ed8,"
            "#1e3a8a);color:#fff;}\n";
    out_ += ".stage{margin-top:72px;padding:20px;display:flex;"
            "justify-content:center;align-items:flex-start;}\n";
    out_ += ".page{display:none;position:relative;background:#fff;"
            "transform-origin:top left;box-shadow:0 10px 32px rgba(15,23,42,.22);"
            "border-radius:2px;}\n";
    out_ += ".page.active{display:block;}\n";
    // Browser printing: hide the chrome, print only the active page at its
    // natural size.
    out_ += "@media print{body{background:#fff;}.toolbar{display:none;}"
            ".stage{margin:0;padding:0;}.page{display:none;box-shadow:none;"
            "transform:none !important;}.page.active{display:block;}}\n";
}

void html_preview_document::emit_chrome()
{
    out_ += "<div class=\"toolbar\">\n";
    out_ += "  <div class=\"group\">\n";
    out_ += "  <button onclick=\"nav(-9999)\" title=\"First\">&#171;</button>\n";
    out_ += "  <button onclick=\"nav(-1)\" title=\"Previous\">&#8249;</button>\n";
    out_ += "  <span class=\"pagebox\"><input id=\"cur\" type=\"number\" min=\"1\" "
            "value=\"1\" onchange=\"gotoPage(parseInt(this.value))\"> / "
            "<span id=\"total\">";
    out_ += format(static_cast<double>(result_.pages.size()));
    out_ += "</span></span>\n";
    out_ += "  <button onclick=\"nav(1)\" title=\"Next\">&#8250;</button>\n";
    out_ += "  <button onclick=\"nav(9999)\" title=\"Last\">&#187;</button>\n";
    out_ += "  </div>\n";
    out_ += "  <div class=\"group\">\n";
    out_ += "  <button onclick=\"setZoom(curZoom()/1.25)\" title=\"Zoom out\">-</button>\n";
    out_ += "  <span id=\"zoomlabel\">100%</span>\n";
    out_ += "  <button onclick=\"setZoom(curZoom()*1.25)\" title=\"Zoom in\">+</button>\n";
    out_ += "  <button onclick=\"fitWidth()\">Fit width</button>\n";
    out_ += "  <button onclick=\"fitPage()\">Fit page</button>\n";
    out_ += "  <button onclick=\"setZoom(1)\">100%</button>\n";
    out_ += "  </div>\n";
    out_ += "  <div class=\"group\">\n";
    out_ += "  <button class=\"print\" onclick=\"hostPrint()\" title=\"Print\">"
            "Print</button>\n";
    // WYSIWYG export: POSTs the
    // live schedaState() to the viewer's /export endpoint, which bakes
    // it into the export through the "advanced.state" export param.
    out_ += "  <button class=\"print\" onclick=\"doExport()\" title=\"Export\">"
            "Export</button>\n";
    out_ += "  </div>\n";
    out_ += "</div>\n";
    out_ += "<div class=\"stage\" id=\"stage\">\n";
}

void html_preview_document::emit_footer()
{
    out_ += "</div>\n";
    out_ += "<script>\n";
    if (page_only_ >= 0)
    {
        // Single-page variant: the body holds exactly one page and the
        // toolbar pages by reloading the current URL with ?page=
        // (1-based). The serving side must return the matching
        // single-page document for that parameter.
        out_ += "var total=";
        out_ += format(static_cast<double>(result_.pages.size()));
        out_ += ";\n";
        out_ += "var cur=";
        out_ += format(page_only_);
        out_ += ";\n";
        out_ += "var zoom=1;\n";
        out_ += "var pageEl=document.querySelector('.page');\n";
        out_ += "function show(){\n";
        out_ += "  if(pageEl){pageEl.classList.add('active');"
                "pageEl.style.transform='scale('+zoom+')';}\n";
        out_ += "  document.getElementById('cur').value=cur+1;\n";
        out_ += "  document.getElementById('zoomlabel').textContent="
                "Math.round(zoom*100)+'%';\n";
        out_ += "}\n";
        out_ += "function gotoUrl(m){\n";
        out_ += "  var u=new URL(location.href);\n";
        out_ += "  u.searchParams.set('page',String(m));\n";
        out_ += "  location.href=u.toString();\n";
        out_ += "}\n";
        out_ += "function nav(d){\n";
        out_ += "  var n=cur+d;\n";
        out_ += "  if(n<0)n=0;\n";
        out_ += "  if(n>=total)n=total-1;\n";
        out_ += "  if(n!==cur)gotoUrl(n+1);\n";
        out_ += "}\n";
        out_ += "function gotoPage(n){\n";
        out_ += "  if(!isNaN(n)&&n>=1&&n<=total&&n!==cur+1)gotoUrl(n);\n";
        out_ += "  else show();\n";
        out_ += "}\n";
        out_ += "function curZoom(){return zoom;}\n";
        out_ += "function setZoom(z){\n";
        out_ += "  if(z<0.1)z=0.1;\n";
        out_ += "  if(z>8)z=8;\n";
        out_ += "  zoom=z;\n";
        out_ += "  show();\n";
        out_ += "}\n";
        out_ += "function fitWidth(){\n";
        out_ += "  if(!pageEl)return;\n";
        out_ += "  setZoom(Math.max(0.1,(window.innerWidth-40)/"
                "pageEl.offsetWidth));\n";
        out_ += "}\n";
        out_ += "function fitPage(){\n";
        out_ += "  if(!pageEl)return;\n";
        out_ += "  var kw=(window.innerWidth-40)/pageEl.offsetWidth;\n";
        out_ += "  var kh=(window.innerHeight-80)/pageEl.offsetHeight;\n";
        out_ += "  setZoom(Math.max(0.1,Math.min(kw,kh)));\n";
        out_ += "}\n";
        out_ += "document.addEventListener('keydown',function(e){\n";
        out_ += "  if(e.key==='ArrowLeft'||e.key==='PageUp'){nav(-1);"
                "e.preventDefault();}\n";
        out_ += "  else if(e.key==='ArrowRight'||e.key==='PageDown'){nav(1);"
                "e.preventDefault();}\n";
        out_ += "  else if(e.key==='Home'){if(cur!==0)gotoUrl(1);}\n";
        out_ += "  else if(e.key==='End'){if(cur!==total-1)gotoUrl(total);}\n";
        out_ += "});\n";
        out_ += "show();\n";
    }
    else
    {
        // All-pages variant: every page is in the DOM, navigation just
        // toggles the active one.
        out_ += "var pages=document.querySelectorAll('.page');\n";
        out_ += "var total=pages.length;\n";
        out_ += "var cur=0;\n";
        out_ += "var zoom=1;\n";
        out_ += "document.getElementById('total').textContent=total;\n";
        out_ += "function show(){\n";
        out_ += "  for(var i=0;i<pages.length;i++)pages[i].classList.toggle('active',i===cur);\n";
        out_ += "  document.getElementById('cur').value=cur+1;\n";
        out_ += "  var p=pages[cur];\n";
        out_ += "  if(p)p.style.transform='scale('+zoom+')';\n";
        out_ += "  document.getElementById('zoomlabel').textContent=Math.round(zoom*100)+'%';\n";
        out_ += "}\n";
        out_ += "function nav(d){\n";
        out_ += "  var n=cur+d;\n";
        out_ += "  if(n<0)n=0;\n";
        out_ += "  if(n>=total)n=total-1;\n";
        out_ += "  if(n!==cur){cur=n;show();}\n";
        out_ += "}\n";
        out_ += "function gotoPage(n){\n";
        out_ += "  if(!isNaN(n)&&n>=1&&n<=total){cur=n-1;show();}\n";
        out_ += "  else show();\n";
        out_ += "}\n";
        out_ += "function curZoom(){return zoom;}\n";
        out_ += "function setZoom(z){\n";
        out_ += "  if(z<0.1)z=0.1;\n";
        out_ += "  if(z>8)z=8;\n";
        out_ += "  zoom=z;\n";
        out_ += "  show();\n";
        out_ += "}\n";
        out_ += "function fitWidth(){\n";
        out_ += "  var p=pages[cur];\n";
        out_ += "  if(!p)return;\n";
        out_ += "  setZoom(Math.max(0.1,(window.innerWidth-40)/p.offsetWidth));\n";
        out_ += "}\n";
        out_ += "function fitPage(){\n";
        out_ += "  var p=pages[cur];\n";
        out_ += "  if(!p)return;\n";
        out_ += "  var kw=(window.innerWidth-40)/p.offsetWidth;\n";
        out_ += "  var kh=(window.innerHeight-80)/p.offsetHeight;\n";
        out_ += "  setZoom(Math.max(0.1,Math.min(kw,kh)));\n";
        out_ += "}\n";
        out_ += "document.addEventListener('keydown',function(e){\n";
        out_ += "  if(e.key==='ArrowLeft'||e.key==='PageUp'){nav(-1);e.preventDefault();}\n";
        out_ += "  else if(e.key==='ArrowRight'||e.key==='PageDown'){nav(1);e.preventDefault();}\n";
        out_ += "  else if(e.key==='Home'){nav(-9999);}\n";
        out_ += "  else if(e.key==='End'){nav(9999);}\n";
        out_ += "});\n";
        out_ += "show();\n";
    }
    // WYSIWYG export: collect the live state of the upgraded containers
    // (chart library options, 3D camera poses) and hand it to the server-side
    // /export endpoint. The server bakes it into every exported format
    // via sc_report_set_export_param(r,"advanced.state",state); without
    // a plugin or containers the state is empty and the export degrades
    // to a plain render. Degrades to a reload on browsers without
    // fetch() (everything below ES6 already does).
    out_ += "function doExport(){\n";
    out_ += "  if(typeof fetch!=='function'){alert('Export needs a newer "
            "browser');return;}\n";
    out_ += "  var st=(typeof schedaState==='function')?schedaState()"
            ":{charts:{},models:{}};\n";
    out_ += "  fetch('/export',{method:'POST',headers:{'Content-Type':"
            "'application/x-www-form-urlencoded'},body:'template='+"
            "encodeURIComponent(location.pathname+location.search)+'&state='+"
            "encodeURIComponent(JSON.stringify(st))}).then(function(r){\n";
    out_ += "    if(!r.ok)throw new Error('HTTP '+r.status);\n";
    out_ += "    return r.text();\n";
    out_ += "  }).then(function(html){document.open();document.write(html);"
            "document.close();}).catch(function(err){alert('Export failed: '"
            "+err.message);});\n";
    out_ += "}\n";
    // Native print channel: the serving host spools the whole report
    // through the OS print dialog (every page, no browser header/footer
    // like the URL). Hosts without a /api/print endpoint - and plain
    // browsers - fall back to window.print().
    out_ += "function hostPrint(){\n";
    out_ += "  if(typeof fetch!=='function'){window.print();return;}\n";
    out_ += "  fetch('/api/print',{method:'POST',headers:{'Content-Type':"
            "'application/json'},body:'{}'})\n";
    out_ += "    .then(function(r){if(!r.ok)throw new Error('HTTP '+"
            "r.status);return r.json();})\n";
    out_ += "    .then(function(out){if(!(out&&(out.ok||out.canceled)))"
            "window.print();})\n";
    out_ += "    .catch(function(){window.print();});\n";
    out_ += "}\n";
    out_ += "</script>\n";
    out_ += "</body></html>\n";
}

// ── Public thin wrappers (the header API is unchanged) ─────────────

string render_html(const layout_result &result)
{
    return html_export_document(result).build();
}

string render_preview_html(const layout_result &result)
{
    return html_preview_document(result).build();
}

string render_preview_html_page(const layout_result &result, int page_index)
{
    html_preview_document doc(result);
    doc.set_page_only(page_index);
    return doc.build();
}

} // namespace scheda
