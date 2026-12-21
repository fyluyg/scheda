//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        report_xml_read.cpp
/// \brief       Native XML reading for the report model.
///
///              Split from report_xml.cpp (batch 3): the reader half —
///              attribute parsing (geometry/padding/borders/fonts/styles),
///              item/band/page tree walking, <Include>/<Connection>/<Query>
///              definition collection and the three public read entry
///              points. The writer half lives in report_xml_write.cpp; the
///              few helpers both halves share are declared in
///              report_xml_internal.hpp.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-13
//********************************************************************
#include "xml/report_xml.hpp"
#include "xml/report_xml_internal.hpp"

#include "core/reflection.hpp"
#include "plat/plat_util.hpp"

#include <cstdlib>
#include <cstring>

namespace scheda
{

namespace
{

bool parse_rect(const string &s, rect &out)
{
    // Format: "x,y,w,h"
    if (s.empty())
        return false;
    double v[4];
    std::size_t start = 0;
    for (int i = 0; i < 4; ++i)
    {
        const std::size_t comma = s.find(',', start);
        const string part = s.substr(start, comma == string::npos
                                                ? string::npos
                                                : comma - start);
        if (part.empty())
            return false;
        char *end = nullptr;
        v[i] = std::strtod(part.c_str(), &end);
        if (end == part.c_str())
            return false;
        if (comma == string::npos)
        {
            if (i != 3)
                return false;
            break;
        }
        start = comma + 1;
    }
    out.x = v[0];
    out.y = v[1];
    out.w = v[2];
    out.h = v[3];
    return true;
}

bool parse_double(const string &s, double &out)
{
    if (s.empty())
        return false;
    char *end = nullptr;
    const double v = std::strtod(s.c_str(), &end);
    if (end == s.c_str())
        return false;
    out = v;
    return true;
}

int border_bits_from_string(const string &s)
{
    if (s.empty() || s == "none")
        return 0;
    if (s == "all")
        return border_side::top | border_side::bottom | border_side::left |
                border_side::right;

    int bits = 0;
    std::size_t start = 0;
    while (start <= s.size())
    {
        const std::size_t sep = s.find('|', start);
        const string token =
            s.substr(start, sep == string::npos ? string::npos : sep - start);
        if (token == "top")
            bits |= border_side::top;
        else if (token == "bottom")
            bits |= border_side::bottom;
        else if (token == "left")
            bits |= border_side::left;
        else if (token == "right")
            bits |= border_side::right;
        if (sep == string::npos)
            break;
        start = sep + 1;
    }
    return bits;
}

bool parse_padding(const string &s, int out[4])
{
    if (s.empty())
        return false;
    int v[4] = {0, 0, 0, 0};
    std::size_t start = 0;
    for (int i = 0; i < 4; ++i)
    {
        const std::size_t comma = s.find(',', start);
        const string part = s.substr(start, comma == string::npos
                                                ? string::npos
                                                : comma - start);
        if (part.empty())
            return false;
        char *end = nullptr;
        v[i] = static_cast<int>(std::strtol(part.c_str(), &end, 10));
        if (end == part.c_str())
            return false;
        if (comma == string::npos)
        {
            if (i != 3)
                return false;
            break;
        }
        start = comma + 1;
    }
    for (int i = 0; i < 4; ++i)
        out[i] = v[i];
    return true;
}

bool attr_true(const xml::node &n, const char *name)
{
    const string *v = n.attr(name);
    return v != nullptr && (*v == "true" || *v == "1" || *v == "yes");
}

/// Parse a `<Font id="..." name="..." size="..." .../>` definition.
bool parse_font_def(const xml::node &n, string &id, font &f)
{
    const string *p = n.attr("id");
    if (p == nullptr || p->empty())
        return false;
    id = *p;

    const string *family = n.attr("name");
    if (family != nullptr)
        f.family = *family;
    double size = 0.0;
    if (parse_double(n.attr_or("size", ""), size))
        f.size_pt = size;
    f.bold = attr_true(n, "bold");
    f.italic = attr_true(n, "italic");
    f.underline = attr_true(n, "underline");
    return true;
}

/// Canonicalise a style attribute value so the writer can diff an item's
/// serialised value against it (colour case, boolean spellings, ...).
string normalize_style_value(const string &name, const string &value)
{
    (void)name;
    if (!value.empty() && value[0] == '#')
    {
        color c;
        if (color_from_string(value, c))
            return color_to_string(c);
    }
    // Normalise only the word aliases. "0"/"1" are left untouched because
    // they are valid integer/float literals for props such as backgroundMode
    // or borderLineSize (prop_set parses those numerically, not as booleans).
    if (value == "yes" || value == "on")
        return "true";
    if (value == "no" || value == "off")
        return "false";
    return value;
}

void apply_item_attrs(const xml::node &n, item &it)
{
    const string *geom = n.attr("geometry");
    if (geom != nullptr)
    {
        rect r;
        if (parse_rect(*geom, r))
            it.geometry = r;
    }
    const string *borders = n.attr("borders");
    if (borders != nullptr)
        it.borders = border_bits_from_string(*borders);

    // Reflected scalar attributes; composite/special keys are handled above.
    for (const auto &kv : n.attrs)
    {
        if (kv.first == "geometry" || kv.first == "borders" ||
            kv.first == "fontFamily" || kv.first == "fontSize" ||
            kv.first == "bold" || kv.first == "italic" ||
            kv.first == "underline" || kv.first == "shape" ||
            kv.first == "type" || kv.first == "style" || kv.first == "font" ||
            kv.first == "text" || kv.first == "content" ||
            kv.first == "padding" || kv.first == "autocalcwidth" ||
            // Plugin items store the element name and raw fragment in
            // these fields; a same-named attribute must not overwrite
            // them (it stays in the fragment for the plugin).
            kv.first == "tag" || kv.first == "xml")
            continue;
        prop_set(&it, it.props(), kv.first.c_str(), kv.second);
    }
}

void apply_font_attrs(const xml::node &n, font &f)
{
    const string *family = n.attr("fontFamily");
    if (family != nullptr)
        f.family = *family;
    double size = 0.0;
    if (parse_double(n.attr_or("fontSize", ""), size))
        f.size_pt = size;
    const string *bold = n.attr("bold");
    if (bold != nullptr)
        f.bold = (*bold == "true" || *bold == "1");
    const string *italic = n.attr("italic");
    if (italic != nullptr)
        f.italic = (*italic == "true" || *italic == "1");
    const string *underline = n.attr("underline");
    if (underline != nullptr)
        f.underline = (*underline == "true" || *underline == "1");
}

void apply_padding(item &it, const xml::node &n);

/// Apply a named style's attributes as defaults; the item's explicit
/// attributes are applied afterwards, so they win over the style.
void apply_style_defaults(
    item &it, const string &name,
    const std::map<string, std::vector<std::pair<string, string>>> &styles)
{
    if (name.empty())
        return;
    const auto found = styles.find(name);
    if (found == styles.end())
        return;
    xml::node n;
    n.attrs = found->second;
    apply_item_attrs(n, it);
    apply_padding(it, n);
    if (text_item *t = dynamic_cast<text_item *>(&it))
    {
        apply_font_attrs(n, t->typeface);
        t->auto_width = attr_true(n, "autocalcwidth");
    }
}

/// Read `padding="l,t,r,b"` into an item.
void apply_padding(item &it, const xml::node &n)
{
    const string *pad = n.attr("padding");
    if (pad == nullptr)
        return;
    int v[4] = {0, 0, 0, 0};
    if (parse_padding(*pad, v))
    {
        it.padding_left = v[0];
        it.padding_top = v[1];
        it.padding_right = v[2];
        it.padding_bottom = v[3];
    }
}

/// The plugin XML extension frame (see xml_extension_scope): consulted by
/// the unknown-element branch of read_item while a template is parsed.
thread_local xml_extension_element_fn g_extension_fn = nullptr;
thread_local void *g_extension_user_data = nullptr;

/// The declarative element-alias table (see element_alias_scope): consulted
/// by the unknown-element branch before the extension callback.
thread_local const std::vector<xml_element_alias> *g_aliases = nullptr;

} // namespace

// The scope frame members live in scheda (declared in report_xml.hpp);
// the frame itself is the anonymous-namespace state above.
xml_extension_scope::xml_extension_scope(xml_extension_element_fn element,
                                         void *user_data)
    : previous_fn_(g_extension_fn), previous_user_data_(g_extension_user_data)
{
    g_extension_fn = element;
    g_extension_user_data = user_data;
}

xml_extension_scope::~xml_extension_scope()
{
    g_extension_fn = previous_fn_;
    g_extension_user_data = previous_user_data_;
}

element_alias_scope::element_alias_scope(
    const std::vector<xml_element_alias> *aliases)
    : previous_(g_aliases)
{
    g_aliases = aliases;
}

element_alias_scope::~element_alias_scope()
{
    g_aliases = previous_;
}

namespace
{

/// Whether an attribute of a plugin element belongs to the engine (it is
/// consumed by apply_item_attrs / apply_padding / the item's own style)
/// and therefore must not be repeated inside the stored fragment: the
/// writer re-emits those attributes from the item itself.
bool plugin_fragment_skip(const string &name)
{
    if (name == "geometry" || name == "borders" || name == "padding" ||
        name == "style")
    {
        return true;
    }
    const plugin_item sample;
    for (const prop_def &p : sample.props())
    {
        if (name == std::string(p.name))
        {
            return true;
        }
    }
    return false;
}

/// Rebuild the raw XML of a plugin element from its parse tree. Attributes
/// the engine consumes are skipped (they live on the plugin_item itself);
/// everything else — semantic attributes, text and children — is
/// serialised verbatim so the plugin sees the element as written. The
/// original text offsets are not kept by the parser, hence the rebuild.
string serialize_plugin_fragment(const xml::node &n)
{
    string out = "<";
    out += n.tag;
    for (const auto &kv : n.attrs)
    {
        if (plugin_fragment_skip(kv.first))
        {
            continue;
        }
        out += " ";
        out += kv.first;
        out += "=\"";
        out += xml_detail::escape_xml(kv.second);
        out += "\"";
    }
    if (n.children.empty() && n.text.empty())
    {
        out += "/>";
        return out;
    }
    out += ">";
    out += xml_detail::escape_xml(n.text);
    for (const xml::node &c : n.children)
    {
        out += serialize_plugin_fragment(c);
    }
    out += "</";
    out += n.tag;
    out += ">";
    return out;
}

bool read_item(const xml::node &n, const std::map<string, font> &fonts,
               const std::map<string, std::vector<std::pair<string, string>>> &styles,
               std::unique_ptr<item> &out, string &error)
{
    if (n.tag == "Text")
    {
        auto t = std::make_unique<text_item>();
        const string *style = n.attr("style");
        if (style != nullptr)
        {
            t->style = *style;
        }
        apply_style_defaults(*t, t->style, styles);
        apply_item_attrs(n, *t);

        const string *font_id = n.attr("font");
        if (font_id != nullptr)
        {
            const auto found = fonts.find(*font_id);
            if (found != fonts.end())
            {
                t->typeface = found->second;
            }
        }
        apply_font_attrs(n, t->typeface);

        const string *text = n.attr("text");
        if (text != nullptr)
        {
            t->content = *text;
        }
        else
        {
            const string *content = n.attr("content");
            if (content != nullptr)
                t->content = *content;
        }
        apply_padding(*t, n);
        t->auto_width = attr_true(n, "autocalcwidth");
        out = std::move(t);
        return true;
    }
    if (n.tag == "Shape")
    {
        auto s = std::make_unique<shape_item>();
        const string *style = n.attr("style");
        if (style != nullptr)
        {
            s->style = *style;
        }
        apply_style_defaults(*s, s->style, styles);
        apply_item_attrs(n, *s);
        apply_padding(*s, n);
        const string *shape = n.attr("shape");
        if (shape != nullptr)
        {
            shape_type st;
            if (shape_type_from_name(*shape, st))
                s->shape = st;
        }
        out = std::move(s);
        return true;
    }
    if (n.tag == "Image")
    {
        auto im = std::make_unique<image_item>();
        const string *style = n.attr("style");
        if (style != nullptr)
        {
            im->style = *style;
        }
        apply_style_defaults(*im, im->style, styles);
        apply_item_attrs(n, *im);
        apply_padding(*im, n);
        out = std::move(im);
        return true;
    }
    if (n.tag == "Barcode")
    {
        auto bc = std::make_unique<barcode_item>();
        const string *style = n.attr("style");
        if (style != nullptr)
        {
            bc->style = *style;
        }
        apply_style_defaults(*bc, bc->style, styles);
        apply_item_attrs(n, *bc);
        apply_padding(*bc, n);

        const string *sym = n.attr("symbology");
        if (sym != nullptr)
        {
            int v = 0;
            if (barcode_symbology_from_name(*sym, v))
            {
                bc->symbology = v;
            }
        }
        out = std::move(bc);
        return true;
    }
    if (n.tag == "Chart")
    {
        auto ch = std::make_unique<chart_item>();
        const string *style = n.attr("style");
        if (style != nullptr)
        {
            ch->style = *style;
        }
        apply_style_defaults(*ch, ch->style, styles);
        apply_item_attrs(n, *ch);
        apply_padding(*ch, n);

        const string *type = n.attr("type");
        if (type != nullptr)
        {
            chart_type ct;
            if (chart_type_from_name(*type, ct))
            {
                ch->type = ct;
            }
        }
        out = std::move(ch);
        return true;
    }
    if (n.tag == "SubReport")
    {
        auto sr = std::make_unique<subreport_item>();
        const string *style = n.attr("style");
        if (style != nullptr)
            sr->style = *style;
        apply_style_defaults(*sr, sr->style, styles);
        apply_item_attrs(n, *sr);
        apply_padding(*sr, n);
        out = std::move(sr);
        return true;
    }
    if (n.tag == "Table")
    {
        auto tb = std::make_unique<table_item>();
        const string *style = n.attr("style");
        if (style != nullptr)
            tb->style = *style;
        apply_style_defaults(*tb, tb->style, styles);
        apply_item_attrs(n, *tb);
        apply_padding(*tb, n);

        // Columns are <Column header="..." value="..." width="..."/> child
        // elements; the `columns` attribute (JSON text) is the fallback
        // used by the designer round-trips. A Column may carry nested cell
        // items (Table/Text only, plan C) rendered inside each data cell.
        for (const xml::node &c : n.children)
        {
            if (c.tag != "Column")
                continue;
            table_column col;
            col.header = c.attr_or("header", "");
            col.value = c.attr_or("value", "");
            col.summary = c.attr_or("summary", "");
            double w = 0.0;
            if (parse_double(c.attr_or("width", ""), w))
                col.width = w;
            for (const xml::node &ci : c.children)
            {
                if (ci.tag != "Table" && ci.tag != "Text")
                {
                    error = "unsupported nested cell item <" + ci.tag + ">";
                    return false;
                }
                std::unique_ptr<item> cell_item;
                if (!read_item(ci, fonts, styles, cell_item, error))
                    return false;
                col.cell_items.push_back(std::move(cell_item));
            }
            tb->columns.push_back(std::move(col));
        }
        out = std::move(tb);
        return true;
    }
    if (n.tag == "CrossTab")
    {
        auto ct = std::make_unique<cross_tab_item>();
        const string *style = n.attr("style");
        if (style != nullptr)
            ct->style = *style;
        apply_style_defaults(*ct, ct->style, styles);
        apply_item_attrs(n, *ct);
        apply_padding(*ct, n);
        out = std::move(ct);
        return true;
    }
    // Declarative element alias (0.21.0): a plugin-registered authoring tag
    // reuses a built-in kind's parse so the
    // engine lays out and renders it natively (Chromium-free offline), and
    // records the tag as the item's upgrade marker. An entry gated on an
    // attribute only applies when the element carries it, so an
    // aliased element without the gate attribute falls through to the extension
    // callback below. Consulted before the extension callback.
    if (g_aliases != nullptr)
    {
        for (const xml_element_alias &a : *g_aliases)
        {
            if (a.tag != n.tag)
                continue;
            if (!a.gate_attr.empty() && n.attr(a.gate_attr) == nullptr)
                continue;
            if (a.as_kind == "Table")
            {
                auto tb = std::make_unique<table_item>();
                const string *style = n.attr("style");
                if (style != nullptr)
                    tb->style = *style;
                apply_style_defaults(*tb, tb->style, styles);
                apply_item_attrs(n, *tb);
                apply_padding(*tb, n);
                for (const xml::node &c : n.children)
                {
                    if (c.tag != "Column")
                        continue;
                    table_column col;
                    col.header = c.attr_or("header", "");
                    col.value = c.attr_or("value", "");
                    col.summary = c.attr_or("summary", "");
                    double w = 0.0;
                    if (parse_double(c.attr_or("width", ""), w))
                        col.width = w;
                    for (const xml::node &ci : c.children)
                    {
                        if (ci.tag != "Table" && ci.tag != "Text")
                        {
                            error = "unsupported nested cell item <" +
                                    ci.tag + ">";
                            return false;
                        }
                        std::unique_ptr<item> cell_item;
                        if (!read_item(ci, fonts, styles, cell_item, error))
                            return false;
                        col.cell_items.push_back(std::move(cell_item));
                    }
                    tb->columns.push_back(std::move(col));
                }
                tb->upgrade = a.tag;
                out = std::move(tb);
                return true;
            }
            if (a.as_kind == "Chart")
            {
                auto ch = std::make_unique<chart_item>();
                const string *style = n.attr("style");
                if (style != nullptr)
                    ch->style = *style;
                apply_style_defaults(*ch, ch->style, styles);
                apply_item_attrs(n, *ch);
                apply_padding(*ch, n);
                const string *type = n.attr("type");
                if (type != nullptr)
                {
                    chart_type ct;
                    if (chart_type_from_name(*type, ct))
                        ch->type = ct;
                }
                ch->upgrade = a.tag;
                out = std::move(ch);
                return true;
            }
        }
    }
    // Extension elements (0.20.0): an installed plugin may claim unknown
    // items through the XML extension callback; a claimed element becomes
    // a plugin_item carrying the rebuilt fragment, with the universal
    // attributes parsed exactly like a built-in item. Without a callback
    // (no plugin installed) the element is kept as a neutral plugin_item
    // as well — its placeholder frames keep it visible instead of
    // failing the load. A callback
    // returning 0 still means "not recognised" → the standard error;
    // negative = the plugin rejects the template.
    if (g_extension_fn != nullptr)
    {
        const string fragment = serialize_plugin_fragment(n);
        const int rc =
            g_extension_fn(n.tag.c_str(), fragment.c_str(),
                           g_extension_user_data);
        if (rc < 0)
        {
            error = "extension element <" + n.tag + "> rejected by plugin";
            return false;
        }
        if (rc == 0)
        {
            error = "unsupported item <" + n.tag + ">";
            return false;
        }
    }
    {
        auto pi = std::make_unique<plugin_item>();
        pi->tag = n.tag;
        pi->xml = serialize_plugin_fragment(n);
        const string *style = n.attr("style");
        if (style != nullptr)
            pi->style = *style;
        apply_style_defaults(*pi, pi->style, styles);
        apply_item_attrs(n, *pi);
        apply_padding(*pi, n);
        out = std::move(pi);
        return true;
    }
}

bool read_band(const xml::node &n, const std::map<string, font> &fonts,
                const std::map<string, std::vector<std::pair<string, string>>> &styles,
                std::unique_ptr<band> &out, string &error)
{
    band_type type;
    if (!band_type_from_name(n.tag, type))
    {
        error = "unknown band <" + n.tag + ">";
        return false;
    }
    auto b = std::make_unique<band>();
    b->type = type;
    const string *style = n.attr("style");
    if (style != nullptr)
        b->style = *style;
    apply_style_defaults(*b, b->style, styles);
    apply_item_attrs(n, *b);
    for (const xml::node &c : n.children)
    {
        // A SubDetail band nests its own DataHeader/Data/DataFooter bands.
        band_type nested_type;
        if (type == band_type::sub_detail_band &&
            band_type_from_name(c.tag, nested_type))
        {
            std::unique_ptr<band> nested;
            if (!read_band(c, fonts, styles, nested, error))
                return false;
            b->bands.push_back(std::move(nested));
            continue;
        }
        std::unique_ptr<item> child;
        if (!read_item(c, fonts, styles, child, error))
            return false;
        b->items.push_back(std::move(child));
    }
    out = std::move(b);
    return true;
}

/// Parse one <Watermark text="..." .../> or <Watermark image="..." .../>.
bool read_watermark(const xml::node &n, watermark &wm, string &error);

bool read_page(const xml::node &n, const std::map<string, font> &fonts,
                const std::map<string, std::vector<std::pair<string, string>>> &styles,
                page &p, string &error)
{
    p.name = n.attr_or("name", "Page1");
    double v = 0.0;
    if (parse_double(n.attr_or("width", ""), v))
        p.page_size.w = v;
    if (parse_double(n.attr_or("height", ""), v))
        p.page_size.h = v;
    if (parse_double(n.attr_or("marginLeft", ""), v))
        p.margin_left = v;
    if (parse_double(n.attr_or("marginTop", ""), v))
        p.margin_top = v;
    if (parse_double(n.attr_or("marginRight", ""), v))
        p.margin_right = v;
    if (parse_double(n.attr_or("marginBottom", ""), v))
        p.margin_bottom = v;
    // Stage-F watermark: the <Watermark> child elements below are the
    // primary form; the legacy watermarkText="..." page attributes are
    // still accepted and mapped onto the first watermark entry.
    {
        watermark legacy;
        legacy.text = n.attr_or("watermarkText", "");
        if (!legacy.text.empty())
        {
            if (parse_double(n.attr_or("watermarkFontSize", ""), v))
                legacy.font_size = v;
            color c;
            if (color_from_string(n.attr_or("watermarkColor", ""), c))
                legacy.mark_color = c;
            if (parse_double(n.attr_or("watermarkAngle", ""), v))
                legacy.angle = v;
            const string op = n.attr_or("watermarkOpacity", "");
            if (!op.empty())
            {
                char *end = nullptr;
                const long iv = std::strtol(op.c_str(), &end, 10);
                if (end != op.c_str())
                    legacy.opacity = static_cast<int>(iv);
            }
            legacy.tile = attr_true(n, "watermarkTile");
            p.watermarks.insert(p.watermarks.begin(), std::move(legacy));
        }
    }

    for (const xml::node &c : n.children)
    {
        if (c.tag == "Watermark")
        {
            watermark wm;
            if (!read_watermark(c, wm, error))
                return false;
            p.watermarks.push_back(std::move(wm));
            continue;
        }
        std::unique_ptr<band> b;
        if (!read_band(c, fonts, styles, b, error))
            return false;
        p.bands.push_back(std::move(b));
    }
    return true;
}

/// Parse one <Watermark text="..." .../> or <Watermark image="..." .../>.
/// The 9-point align grid and offsets place the mark inside the content
/// area; text marks may additionally be tiled (align is ignored then).
bool read_watermark(const xml::node &n, watermark &wm, string &error)
{
    wm.text = n.attr_or("text", "");
    wm.image = n.attr_or("image", "");
    if (wm.text.empty() && wm.image.empty())
    {
        error = "<Watermark> needs a text or an image attribute";
        return false;
    }
    wm.align = watermark_align_from_name(n.attr_or("align", ""));
    double v = 0.0;
    if (parse_double(n.attr_or("offsetX", ""), v))
        wm.offset_x = v;
    if (parse_double(n.attr_or("offsetY", ""), v))
        wm.offset_y = v;
    if (parse_double(n.attr_or("fontSize", ""), v))
        wm.font_size = v;
    color c;
    if (color_from_string(n.attr_or("color", ""), c))
        wm.mark_color = c;
    if (parse_double(n.attr_or("angle", ""), v))
        wm.angle = v;
    {
        const string op = n.attr_or("opacity", "");
        if (!op.empty())
        {
            char *end = nullptr;
            const long iv = std::strtol(op.c_str(), &end, 10);
            if (end != op.c_str())
                wm.opacity = std::max(0, std::min(100, static_cast<int>(iv)));
        }
    }
    wm.tile = attr_true(n, "tile");
    if (parse_double(n.attr_or("width", ""), v))
        wm.width = v;
    if (parse_double(n.attr_or("height", ""), v))
        wm.height = v;
    const string keep = n.attr_or("keepAspectRatio", "");
    if (!keep.empty())
        wm.keep_aspect_ratio = keep == "true" || keep == "1";
    return true;
}

bool read_text_file(const string &path, string &out, string &error)
{
    // Shared file read (common/plat/plat_util.hpp); the error text stays
    // engine-specific.
    if (!scheda::plat::read_file(path, out))
    {
        error = "cannot open " + path;
        return false;
    }
    return true;
}

string dirname_of(const string &path)
{
    const std::size_t p = path.find_last_of("/\\");
    return p == string::npos ? string() : path.substr(0, p);
}

string join_path(const string &base, const string &rel)
{
    if (base.empty())
        return rel;
    return base + "/" + rel;
}

bool is_absolute_path(const string &p)
{
    if (!p.empty() && p[0] == '/')
        return true;
    // Windows drive letter ("C:\...") — harmless to accept on POSIX.
    return p.size() > 1 && p[1] == ':';
}

/// Lexically normalise a path (collapse ".", ".." and "//") so that two
/// spellings of the same template compare equal in the include stack.
/// Never touches the file system: symlink aliases are not resolved.
string normalize_path(const string &p)
{
    std::vector<string> parts;
    for (std::size_t i = 0; i < p.size();)
    {
        while (i < p.size() && (p[i] == '/' || p[i] == '\\'))
            ++i;
        std::size_t j = i;
        while (j < p.size() && p[j] != '/' && p[j] != '\\')
            ++j;
        if (j > i)
        {
            const string part = p.substr(i, j - i);
            if (part == "..")
            {
                if (!parts.empty() && parts.back() != "..")
                    parts.pop_back();
                else if (!is_absolute_path(p))
                    parts.push_back(part);
            }
            else if (part != ".")
                parts.push_back(part);
        }
        i = j;
    }
    string out;
    // Drive-qualified Windows paths ("C:\...") keep their leading part
    // verbatim: prefixing "/" would yield "/C:/...", which the Win32 file
    // APIs cannot open. POSIX-style absolute paths still get the slash.
    const bool drive_qualified = p.size() > 1 && p[1] == ':';
    if (is_absolute_path(p) && !drive_qualified)
        out += "/";
    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        if (i)
            out += "/";
        out += parts[i];
    }
    return out;
}

/// Parse a `<Connection name="..." driver="sqlite|mariadb|mysql|postgresql" .../>`.
bool parse_connection(const xml::node &n, const string &base_dir,
                        data_connection &out, string &error)
{
    const string name = n.attr_or("name", "");
    const string driver = n.attr_or("driver", "");
    if (name.empty())
    {
        error = "<Connection> needs a non-empty name";
        return false;
    }
    if (driver != "sqlite" && driver != "mariadb" && driver != "mysql" &&
        driver != "postgresql")
    {
        error = "<Connection " + name + "> has unsupported driver \"" +
                driver + "\"";
        return false;
    }

    out.name = name;
    out.driver = driver;
    if (driver == "sqlite")
    {
        const string path = n.attr_or("path", "");
        if (path.empty())
        {
            error = "<Connection " + name + "> needs a path";
            return false;
        }
        out.path = (!base_dir.empty() && !is_absolute_path(path))
                        ? join_path(base_dir, path)
                        : path;
    }
    else
    {
        out.host = n.attr_or("host", "127.0.0.1");
        out.user = n.attr_or("user", "");
        out.password = n.attr_or("password", "");
        out.database = n.attr_or("database", "");
        // PostgreSQL listens on 5432 by default; the MySQL protocol
        // families on 3306.
        const bool is_pg = driver == "postgresql";
        const string port = n.attr_or("port", is_pg ? "5432" : "3306");
        char *end = nullptr;
        const long p = std::strtol(port.c_str(), &end, 10);
        out.port = (end != port.c_str() && p >= 0)
                        ? static_cast<unsigned int>(p)
                        : (is_pg ? 5432u : 3306u);
    }
    return true;
}

/// Parse a `<Query name="..." connection="..." sql="..."/>`.
bool parse_query(const xml::node &n, data_query &out, string &error)
{
    const string name = n.attr_or("name", "");
    const string connection = n.attr_or("connection", "");
    const string sql = n.attr_or("sql", "");
    if (name.empty())
    {
        error = "<Query> needs a non-empty name";
        return false;
    }
    if (connection.empty())
    {
        error = "<Query " + name + "> needs a connection";
        return false;
    }
    if (sql.empty())
    {
        error = "<Query " + name + "> needs a sql attribute";
        return false;
    }
    out.name = name;
    out.connection = connection;
    out.sql = sql;
    return true;
}

/// Walk a node tree collecting <Font>, <Style>/<Default>, <Include>,
/// <Connection> and <Query> definitions into the model. <Page> is left to the
/// caller. `stack` holds the absolute paths of the templates being walked so
/// that an <Include> cycle fails fast instead of recursing forever; `depth`
/// caps the total nesting (a chain of 32 nested includes is already absurd).
bool collect_defs(const xml::node &n, report_model &m, const string &base_dir,
                    string &error, std::vector<string> *stack = nullptr,
                    int depth = 0)
{
    if (depth > 32)
    {
        error = "<Include> nesting is too deep (possible cycle)";
        return false;
    }
    for (const xml::node &c : n.children)
    {
        if (c.tag == "Include")
        {
            const string source = c.attr_or("source", "");
            if (source.empty())
            {
                error = "<Include> needs a source attribute";
                return false;
            }
            const string path =
                normalize_path(join_path(base_dir, source));
            std::vector<string> local_stack;
            std::vector<string> &active = stack ? *stack : local_stack;
            for (const string &s : active)
            {
                if (s == path)
                {
                    error = "<Include> cycle: " + source +
                            " is already being included";
                    return false;
                }
            }
            string text;
            if (!read_text_file(path, text, error))
                return false;
            xml::document d;
            if (!xml::parse(text, d, error))
                return false;
            active.push_back(path);
            const bool ok =
                collect_defs(d.root, m, dirname_of(path), error, &active,
                                depth + 1);
            active.pop_back();
            if (!ok)
                return false;
        }
        else if (c.tag == "Font")
        {
            string id;
            font f;
            if (!parse_font_def(c, id, f))
            {
                error = "<Font> needs a non-empty id";
                return false;
            }
            m.fonts[id] = f;
        }
        else if (c.tag == "Style" || c.tag == "Default")
        {
            const string name = c.attr_or("name", "");
            if (name.empty())
            {
                error = "<" + c.tag + "> needs a name";
                return false;
            }
            std::vector<std::pair<string, string>> attrs;
            for (const auto &kv : c.attrs)
            {
                if (kv.first == "name" || kv.first == "shared" ||
                    kv.first == "default")
                    continue;
                if (kv.first == "basedOn")
                {
                    // Kept verbatim: resolve_style_inheritance consumes it
                    // after every style has been collected.
                    attrs.push_back(std::make_pair("basedOn", kv.second));
                    continue;
                }
                attrs.push_back(
                    std::make_pair(kv.first, normalize_style_value(kv.first, kv.second)));
            }
            m.styles[name] = attrs;
        }
        else if (c.tag == "Translation")
        {
            const string language = c.attr_or("language", "");
            if (language.empty())
            {
                error = "<Translation> needs a language";
                return false;
            }
            auto &table = m.translations[language];
            for (const xml::node &child : c.children)
            {
                if (child.tag != "String")
                    continue;
                const string key = child.attr_or("key", "");
                const string value = child.attr_or("value", "");
                if (key.empty())
                    continue;
                table[key] = value;
            }
        }
        else if (c.tag == "Connection")
        {
            data_connection conn;
            if (!parse_connection(c, base_dir, conn, error))
                return false;
            m.connections[conn.name] = conn;
        }
        else if (c.tag == "Query")
        {
            data_query query;
            if (!parse_query(c, query, error))
                return false;
            m.queries[query.name] = query;
        }
        else if (c.tag == "Script")
        {
            // Global script: raw text (usually a CDATA section). Executed
            // in document order before layout.
            m.scripts.push_back(c.text);
        }
        else if (c.tag == "Parameter")
        {
            // Report parameter (plan F): name/prompt/type/default, used to
            // expand $P{name} and to build the viewer parameter panel.
            report_parameter p;
            p.name = c.attr_or("name", "");
            p.prompt = c.attr_or("prompt", "");
            p.default_value = c.attr_or("defaultValue", "");
            p.data_type = c.attr_or("dataType", "string");
            p.list_source = c.attr_or("listSource", "");
            if (p.name.empty())
            {
                error = "<Parameter> needs a non-empty name";
                return false;
            }
            m.parameters.push_back(std::move(p));
        }
        else if (c.tag != "Page")
        {
            if (!collect_defs(c, m, base_dir, error))
                return false;
        }
    }
    return true;
}

} // namespace

bool read_report_xml_with_base(const string &xml, const string &base_dir,
                                report_model &out, string &error)
{
    // Reset the model so repeated loads do not accumulate bands/fonts/styles
    // from a previous document.
    out = report_model{};

    xml::document doc;
    if (!xml::parse(xml, doc, error))
        return false;
    if (doc.root.tag != "Report")
    {
        error = "root element must be <Report>";
        return false;
    }
    out.name = doc.root.attr_or("name", "");

    const xml::node *page_node = doc.root.child("Page");
    if (page_node == nullptr)
    {
        error = "missing <Page> element";
        return false;
    }
    if (!collect_defs(doc.root, out, base_dir, error))
        return false;
    if (!resolve_style_inheritance(out.styles, error))
        return false;
    return read_page(*page_node, out.fonts, out.styles, out.page_, error);
}

bool read_report_xml(const string &xml, report_model &out, string &error)
{
    return read_report_xml_with_base(xml, string(), out, error);
}

bool read_report_xml_file(const string &path, report_model &out, string &error)
{
    string text;
    if (!read_text_file(path, text, error))
        return false;
    return read_report_xml_with_base(text, dirname_of(path), out, error);
}

} // namespace scheda
