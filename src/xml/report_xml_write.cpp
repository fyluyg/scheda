//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        report_xml_write.cpp
/// \brief       Native XML writing for the report model.
///
///              Split from report_xml.cpp (batch 3): the writer half —
///              item/band attribute emission, font/style/connection/query
///              serialisation and the public write_report_xml — plus the
///              shared text/format/style-diff helpers the writer needs
///              (implemented here, declared in report_xml_internal.hpp).
///              The reader half lives in report_xml_read.cpp.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-13
//********************************************************************
#include "xml/report_xml.hpp"

#include "xml/report_xml_internal.hpp"

#include "core/reflection.hpp"

#include <cstdio>

namespace scheda
{
namespace xml_detail
{

/// Escape user-controlled text for use inside a double-quoted XML attribute
/// or a text node. The parser decodes the same entities on read.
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
        case '\'':
            out += "&apos;";
            break;
        default:
            out.push_back(c);
            break;
        }
    }
    return out;
}

/// Make script text safe as CDATA content: a literal "]]>" would close the
/// section early, so it is split across two CDATA parts that the parser
/// joins back into the original text.
string cdata_safe(const string &s)
{
    string out;
    std::size_t last = 0;
    for (std::size_t pos = s.find("]]>"); pos != string::npos;
            pos = s.find("]]>", last))
    {
        out.append(s, last, pos - last);
        out += "]]]]><![CDATA[>";
        last = pos + 3;
    }
    out.append(s, last, string::npos);
    return out;
}

/// Format a rect as "x,y,w,h".
string format_rect(const rect &r)
{
    char buf[96];
    std::snprintf(buf, sizeof(buf), "%g,%g,%g,%g", r.x, r.y, r.w, r.h);
    return string(buf);
}

/// Format an item's padding as "l,t,r,b".
string format_padding(const item &it)
{
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%d,%d,%d,%d", it.padding_left, it.padding_top,
                    it.padding_right, it.padding_bottom);
    return string(buf);
}

/// Format a border bitmask as "none"/"all"/"top|left"/...
string border_bits_to_string(int bits)
{
    if (bits == 0)
        return "none";
    const int all = border_side::top | border_side::bottom | border_side::left |
                    border_side::right;
    if (bits == all)
        return "all";

    string out;
    auto add = [&](int flag, const char *name)
    {
        if ((bits & flag) != 0)
        {
            if (!out.empty())
                out += "|";
            out += name;
        }
    };
    add(border_side::top, "top");
    add(border_side::bottom, "bottom");
    add(border_side::left, "left");
    add(border_side::right, "right");
    return out;
}

/// Find a style attribute value by name (used when serialising overrides).
const string *style_attr(
    const std::vector<std::pair<string, string>> &attrs, const string &name)
{
    for (const auto &kv : attrs)
    {
        if (kv.first == name)
            return &kv.second;
    }
    return nullptr;
}

/// Whether an explicit attribute must be emitted given the item's style:
/// without a style (or without the attribute in the style) the legacy
/// behaviour applies (always emit); a style providing the attribute
/// suppresses the value unless it is a real override (neither the engine
/// default nor the styled value).
bool emit_attr(const std::vector<std::pair<string, string>> *style,
                const char *name, const string &value,
                const string &default_value)
{
    if (style == nullptr)
        return true;
    const string *sv = style_attr(*style, name);
    if (sv == nullptr)
        return true;
    return value != default_value && value != *sv;
}

} // namespace xml_detail

using namespace xml_detail;

namespace
{

void write_common_attrs(const item &it,
                        const std::map<string,
                                        std::vector<std::pair<string, string>>> &styles,
                        string &out)
{
    out += " name=\"";
    out += escape_xml(it.name);
    out += "\"";
    out += " geometry=\"";
    out += format_rect(it.geometry);
    out += "\"";

    if (!it.style.empty())
    {
        out += " style=\"";
        out += escape_xml(it.style);
        out += "\"";
    }
    if (it.padding_left || it.padding_top || it.padding_right || it.padding_bottom)
    {
        out += " padding=\"";
        out += format_padding(it);
        out += "\"";
    }
    if (it.borders != 0)
    {
        out += " borders=\"";
        out += border_bits_to_string(it.borders);
        out += "\"";
    }

    // Style attrs already applied to the item are not re-emitted; explicit
    // overrides (values that differ from the style) are.
    const std::vector<std::pair<string, string>> *style = nullptr;
    if (!it.style.empty())
    {
        const auto found = styles.find(it.style);
        if (found != styles.end())
            style = &found->second;
    }

    const prop_table &t = it.props();
    for (const prop_def &p : t)
    {
        if (p.name == std::string("name") ||
            p.name == std::string("borders") ||
            p.name == std::string("content") ||
            p.name == std::string("symbology") ||
            p.name == std::string("columns") ||
            p.name == std::string("depth") ||
            // Plugin items: `tag` is the element name itself and `xml` is
            // the serialised fragment; both are emitted by write_plugin.
            p.name == std::string("tag") ||
            p.name == std::string("xml"))
            continue;
        string v;
        if (prop_get(&it, t, p.name, v))
        {
            if (v.empty())
                continue;
            // visible defaults to true: only an explicit hide is written.
            if (p.name == std::string("visible") && v == "true")
                continue;
            const string *sv = style != nullptr ? style_attr(*style, p.name) : nullptr;
            if (sv != nullptr && *sv == v)
                continue;
            // A style-provided prop suppresses the engine default: only a
            // real override (neither default nor styled value) is emitted.
            // Items do not track which properties were set explicitly, so
            // "equal to the default" is taken to mean "not overridden" —
            // this keeps unstyled items following style edits.
            if (sv != nullptr)
            {
                std::unique_ptr<item> dflt = make_default_item(it.kind());
                string dv;
                if (dflt != nullptr && prop_get(dflt.get(), t, p.name, dv) &&
                    dv == v)
                    continue;
            }
            out += " ";
            out += p.name;
            out += "=\"";
            out += escape_xml(v);
            out += "\"";
        }
    }
}

bool font_equal(const font &a, const font &b)
{
    return a.family == b.family && a.size_pt == b.size_pt && a.bold == b.bold &&
            a.italic == b.italic && a.underline == b.underline;
}

const string *find_font_id(const report_model &model, const font &f)
{
    for (const auto &kv : model.fonts)
    {
        if (font_equal(kv.second, f))
            return &kv.first;
    }
    return nullptr;
}

void write_text(const text_item &t, const report_model &model,
                const std::map<string,
                                std::vector<std::pair<string, string>>> &styles,
                string &out, int indent)
{
    string pad(static_cast<std::size_t>(indent), ' ');
    out += pad;
    out += "<Text";
    write_common_attrs(t, styles, out);
    out += " text=\"";
    out += escape_xml(t.content);
    out += "\"";

    const string *font_id = find_font_id(model, t.typeface);
    // The style table resolved by write_report_xml (may be null when the
    // item has no style).
    const std::vector<std::pair<string, string>> *style = nullptr;
    if (!t.style.empty())
    {
        const auto f = styles.find(t.style);
        if (f != styles.end())
            style = &f->second;
    }
    const font dflt_font;
    char dbuf[64];
    std::snprintf(dbuf, sizeof(dbuf), "%g", dflt_font.size_pt);
    if (font_id != nullptr)
    {
        out += " font=\"";
        out += escape_xml(*font_id);
        out += "\"";
    }
    else
    {
        char buf[64];
        if (emit_attr(style, "fontFamily", t.typeface.family,
                        dflt_font.family))
        {
            out += " fontFamily=\"";
            out += escape_xml(t.typeface.family);
            out += "\"";
        }
        std::snprintf(buf, sizeof(buf), "%g", t.typeface.size_pt);
        if (emit_attr(style, "fontSize", buf, dbuf))
        {
            out += " fontSize=\"";
            out += buf;
            out += "\"";
        }
        if (t.typeface.bold &&
            emit_attr(style, "bold", string("true"), string("false")))
            out += " bold=\"true\"";
        if (t.typeface.italic &&
            emit_attr(style, "italic", string("true"), string("false")))
            out += " italic=\"true\"";
        if (t.typeface.underline &&
            emit_attr(style, "underline", string("true"), string("false")))
            out += " underline=\"true\"";
    }
    if (t.auto_width)
        out += " autocalcwidth=\"true\"";
    out += "/>\n";
}

void write_shape(const shape_item &s,
                    const std::map<string,
                                std::vector<std::pair<string, string>>> &styles,
                    string &out, int indent)
{
    string pad(static_cast<std::size_t>(indent), ' ');
    out += pad;
    out += "<Shape";
    write_common_attrs(s, styles, out);
    out += " shape=\"";
    out += shape_type_name(s.shape);
    out += "\"/>\n";
}

void write_image(const image_item &im,
                    const std::map<string,
                                std::vector<std::pair<string, string>>> &styles,
                    string &out, int indent)
{
    string pad(static_cast<std::size_t>(indent), ' ');
    out += pad;
    out += "<Image";
    write_common_attrs(im, styles, out);
    out += "/>\n";
}

void write_barcode(const barcode_item &bc,
                    const std::map<string,
                                    std::vector<std::pair<string, string>>> &styles,
                    string &out, int indent)
{
    string pad(static_cast<std::size_t>(indent), ' ');
    out += pad;
    out += "<Barcode";
    write_common_attrs(bc, styles, out);
    out += " symbology=\"";
    const char *name = barcode_symbology_name(bc.symbology);
    if (name != nullptr)
        out += name;
    else
    {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%d", bc.symbology);
        out += buf;
    }
    out += "\"/>\n";
}

void write_chart(const chart_item &ch,
                    const std::map<string,
                                std::vector<std::pair<string, string>>> &styles,
                    string &out, int indent)
{
    string pad(static_cast<std::size_t>(indent), ' ');
    out += pad;
    out += ch.upgrade.empty() ? "<Chart" : ("<" + ch.upgrade);
    write_common_attrs(ch, styles, out);
    if (ch.depth > 0.0)
    {
        char buf[40];
        std::snprintf(buf, sizeof(buf), "%g", ch.depth);
        out += " depth=\"";
        out += buf;
        out += "\"";
    }
    out += " type=\"";
    out += chart_type_name(ch.type);
    out += "\"/>\n";
}

void write_subreport(const subreport_item &sr,
                        const std::map<string,
                                    std::vector<std::pair<string, string>>> &styles,
                        string &out, int indent)
{
    string pad(static_cast<std::size_t>(indent), ' ');
    out += pad;
    out += "<SubReport";
    write_common_attrs(sr, styles, out);
    out += "/>\n";
}

void write_plugin(const plugin_item &pi,
                    const std::map<string,
                                std::vector<std::pair<string, string>>> &styles,
                    string &out, int indent)
{
    string pad(static_cast<std::size_t>(indent), ' ');
    out += pad;
    out += "<";
    out += pi.tag.empty() ? string("Plugin") : pi.tag;
    write_common_attrs(pi, styles, out);
    // The stored fragment is the full element rebuilt by the reader
    // (`<tag semantic-attr="...">children</tag>`); splice everything from
    // the end of its start tag after the universal attributes. Attribute
    // values are entity-escaped during the rebuild, so the first raw '>'
    // is the end of the start tag.
    if (!pi.xml.empty() && pi.xml[0] == '<')
    {
        const std::size_t gt = pi.xml.find('>');
        if (gt != string::npos)
        {
            out += pi.xml.substr(gt);
            out += "\n";
            return;
        }
    }
    out += "/>\n";
}

void write_table(const table_item &tb, const report_model &model,
                    const std::map<string,
                                std::vector<std::pair<string, string>>> &styles,
                    string &out, int indent)
{
    string pad(static_cast<std::size_t>(indent), ' ');
    const string tname = tb.upgrade.empty() ? string("Table") : tb.upgrade;
    out += pad;
    out += "<";
    out += tname;
    write_common_attrs(tb, styles, out);
    out += ">\n";
    for (const table_column &col : table_resolved_columns(tb))
    {
        out += pad;
        out += "  <Column header=\"";
        out += escape_xml(col.header);
        out += "\" value=\"";
        out += escape_xml(col.value);
        out += "\" width=\"";
        {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%g", col.width);
            out += buf;
        }
        if (!col.summary.empty())
        {
            out += "\" summary=\"";
            out += escape_xml(col.summary);
        }
        if (col.cell_items.empty())
        {
            out += "\"/>\n";
            continue;
        }
        // Nested cell items (Table/Text only, plan C).
        out += "\">\n";
        for (const auto &ci : col.cell_items)
        {
            if (const text_item *t =
                    dynamic_cast<const text_item *>(ci.get()))
                write_text(*t, model, styles, out, indent + 4);
            else if (const table_item *nt =
                            dynamic_cast<const table_item *>(ci.get()))
                write_table(*nt, model, styles, out, indent + 4);
        }
        out += pad;
        out += "  </Column>\n";
    }
    out += pad;
    out += "</";
    out += tname;
    out += ">\n";
}

void write_cross_tab(const cross_tab_item &ct,
                        const std::map<string,
                                    std::vector<std::pair<string, string>>> &styles,
                        string &out, int indent)
{
    string pad(static_cast<std::size_t>(indent), ' ');
    out += pad;
    out += "<CrossTab";
    write_common_attrs(ct, styles, out);
    out += "/>\n";
}

void write_band(const band &b, const report_model &model,
                const std::map<string,
                                std::vector<std::pair<string, string>>> &styles,
                string &out, int indent)
{
    string pad(static_cast<std::size_t>(indent), ' ');
    out += pad;
    out += "<";
    out += band_type_name(b.type);
    write_common_attrs(b, styles, out);
    out += ">\n";
    for (const auto &it : b.items)
    {
        if (const text_item *t = dynamic_cast<const text_item *>(it.get()))
            write_text(*t, model, styles, out, indent + 2);
        else if (const shape_item *s =
                        dynamic_cast<const shape_item *>(it.get()))
            write_shape(*s, styles, out, indent + 2);
        else if (const image_item *im =
                        dynamic_cast<const image_item *>(it.get()))
            write_image(*im, styles, out, indent + 2);
        else if (const barcode_item *bc =
                        dynamic_cast<const barcode_item *>(it.get()))
            write_barcode(*bc, styles, out, indent + 2);
        else if (const chart_item *ch =
                        dynamic_cast<const chart_item *>(it.get()))
            write_chart(*ch, styles, out, indent + 2);
        else if (const subreport_item *sr =
                        dynamic_cast<const subreport_item *>(it.get()))
            write_subreport(*sr, styles, out, indent + 2);
        else if (const table_item *tb =
                        dynamic_cast<const table_item *>(it.get()))
            write_table(*tb, model, styles, out, indent + 2);
        else if (const cross_tab_item *ct =
                        dynamic_cast<const cross_tab_item *>(it.get()))
            write_cross_tab(*ct, styles, out, indent + 2);
        else if (const plugin_item *pi =
                        dynamic_cast<const plugin_item *>(it.get()))
            write_plugin(*pi, styles, out, indent + 2);
    }
    for (const auto &nested : b.bands)
        write_band(*nested, model, styles, out, indent + 2);
    out += pad;
    out += "</";
    out += band_type_name(b.type);
    out += ">\n";
}

} // namespace

bool write_report_xml(const report_model &model, string &out)
{
    // Items may carry values inherited from their style; compare against a
    // resolved style table so inherited (not explicitly set) values are not
    // written out again. The <Style> elements below keep the original
    // basedOn form and are resolved again at load time.
    auto resolved_styles = model.styles;
    string ignore;
    resolve_style_inheritance(resolved_styles, ignore);

    out = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    out += "<Report name=\"";
    out += escape_xml(model.name);
    out += "\">\n";

    for (const auto &kv : model.fonts)
    {
        out += "  <Font id=\"";
        out += escape_xml(kv.first);
        out += "\" name=\"";
        out += escape_xml(kv.second.family);
        out += "\"";
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%g", kv.second.size_pt);
        out += " size=\"";
        out += buf;
        out += "\"";
        if (kv.second.bold)
            out += " bold=\"true\"";
        if (kv.second.italic)
            out += " italic=\"true\"";
        if (kv.second.underline)
            out += " underline=\"true\"";
        out += "/>\n";
    }
    for (const auto &kv : model.styles)
    {
        out += "  <Style name=\"";
        out += escape_xml(kv.first);
        out += "\"";
        for (const auto &attr : kv.second)
        {
            out += " ";
            out += attr.first;
            out += "=\"";
            out += escape_xml(attr.second);
            out += "\"";
        }
        out += "/>\n";
    }
    for (const auto &lang : model.translations)
    {
        out += "  <Translation language=\"";
        out += escape_xml(lang.first);
        out += "\">\n";
        for (const auto &kv : lang.second)
        {
            out += "    <String key=\"";
            out += escape_xml(kv.first);
            out += "\" value=\"";
            out += escape_xml(kv.second);
            out += "\"/>\n";
        }
        out += "  </Translation>\n";
    }
    for (const auto &kv : model.connections)
    {
        const data_connection &c = kv.second;
        out += "  <Connection name=\"";
        out += escape_xml(c.name);
        out += "\" driver=\"";
        out += escape_xml(c.driver);
        out += "\"";
        if (c.driver == "sqlite")
        {
            out += " path=\"";
            out += escape_xml(c.path);
            out += "\"";
        }
        else
        {
            char buf[32];
            out += " host=\"";
            out += escape_xml(c.host);
            out += "\" port=\"";
            std::snprintf(buf, sizeof(buf), "%u", c.port);
            out += buf;
            out += "\" user=\"";
            out += escape_xml(c.user);
            out += "\" password=\"";
            out += escape_xml(c.password);
            out += "\" database=\"";
            out += escape_xml(c.database);
            out += "\"";
        }
        out += "/>\n";
    }
    for (const auto &kv : model.queries)
    {
        const data_query &q = kv.second;
        out += "  <Query name=\"";
        out += escape_xml(q.name);
        out += "\" connection=\"";
        out += escape_xml(q.connection);
        out += "\" sql=\"";
        out += escape_xml(q.sql);
        out += "\"/>\n";
    }
    for (const string &script : model.scripts)
    {
        // Global scripts keep their raw text verbatim; CDATA lets the
        // expression syntax pass through without entity escaping.
        out += "  <Script><![CDATA[";
        out += cdata_safe(script);
        out += "]]></Script>\n";
    }
    for (const report_parameter &par : model.parameters)
    {
        out += "  <Parameter name=\"";
        out += escape_xml(par.name);
        out += "\" prompt=\"";
        out += escape_xml(par.prompt);
        out += "\" dataType=\"";
        out += escape_xml(par.data_type);
        out += "\"";
        if (!par.default_value.empty())
        {
            out += " defaultValue=\"";
            out += escape_xml(par.default_value);
            out += "\"";
        }
        if (!par.list_source.empty())
        {
            out += " listSource=\"";
            out += escape_xml(par.list_source);
            out += "\"";
        }
        out += "/>\n";
    }

    const page &p = model.page_;
    out += "  <Page";
    if (!p.name.empty())
    {
        out += " name=\"";
        out += escape_xml(p.name);
        out += "\"";
    }
    char buf[96];
    std::snprintf(buf, sizeof(buf), "%g", p.page_size.w);
    out += " width=\"";
    out += buf;
    out += "\"";
    std::snprintf(buf, sizeof(buf), "%g", p.page_size.h);
    out += " height=\"";
    out += buf;
    out += "\"";
    std::snprintf(buf, sizeof(buf), "%g", p.margin_left);
    out += " marginLeft=\"";
    out += buf;
    out += "\"";
    std::snprintf(buf, sizeof(buf), "%g", p.margin_top);
    out += " marginTop=\"";
    out += buf;
    out += "\"";
    std::snprintf(buf, sizeof(buf), "%g", p.margin_right);
    out += " marginRight=\"";
    out += buf;
    out += "\"";
    std::snprintf(buf, sizeof(buf), "%g", p.margin_bottom);
    out += " marginBottom=\"";
    out += buf;
    out += "\"";
    out += ">\n";

    // Watermark layers (omitted while unused). One element per mark: text
    // marks carry the FastReport-style attributes, image marks a picture.
    for (const watermark &wm : p.watermarks)
    {
        out += "    <Watermark";
        if (!wm.text.empty())
        {
            out += " text=\"";
            out += escape_xml(wm.text);
            out += "\"";
            std::snprintf(buf, sizeof(buf), "%g", wm.font_size);
            out += " fontSize=\"";
            out += buf;
            out += "\"";
            out += " color=\"";
            out += color_to_string(wm.mark_color);
            out += "\"";
            std::snprintf(buf, sizeof(buf), "%g", wm.angle);
            out += " angle=\"";
            out += buf;
            out += "\"";
            if (wm.tile)
                out += " tile=\"true\"";
        }
        else
        {
            out += " image=\"";
            out += escape_xml(wm.image);
            out += "\"";
            std::snprintf(buf, sizeof(buf), "%g", wm.width);
            out += " width=\"";
            out += buf;
            out += "\"";
            std::snprintf(buf, sizeof(buf), "%g", wm.height);
            out += " height=\"";
            out += buf;
            out += "\"";
            if (!wm.keep_aspect_ratio)
                out += " keepAspectRatio=\"false\"";
        }
        if (wm.align != watermark_align::center)
        {
            out += " align=\"";
            out += watermark_align_name(wm.align);
            out += "\"";
        }
        if (wm.offset_x != 0.0)
        {
            std::snprintf(buf, sizeof(buf), "%g", wm.offset_x);
            out += " offsetX=\"";
            out += buf;
            out += "\"";
        }
        if (wm.offset_y != 0.0)
        {
            std::snprintf(buf, sizeof(buf), "%g", wm.offset_y);
            out += " offsetY=\"";
            out += buf;
            out += "\"";
        }
        out += " opacity=\"";
        out += std::to_string(wm.opacity);
        out += "\"/>";
        out += "\n";
    }

    for (const auto &b : p.bands)
        write_band(*b, model, resolved_styles, out, 4);

    out += "  </Page>\n";
    out += "</Report>\n";
    return true;
}

} // namespace scheda
