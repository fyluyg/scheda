//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        report_json.cpp
/// \brief       JSON object-model serialisation + designer schema.
///
///              See report_json.hpp for the model shape. Property values
///              travel as canonical strings (the same representation the
///              XML reader/writer uses), so the front-end stays neutral
///              and the engine owns every parse/validation decision.
///
///              Path-based editing was split out in batch 3: path
///              parsing/resolution lives in model_path.cpp, the mutating
///              operations in model_edit.cpp (shared declarations in
///              model_internal.hpp). This file keeps the model<->JSON
///              conversion and the designer schema.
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
/// 2026-12-13 | 0.1.1 | fylu | Split path editing into model_path.cpp /
///                            model_edit.cpp
//********************************************************************
#include "model/report_json.hpp"

#include "model/model_internal.hpp"

#include "core/reflection.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <mutex>

namespace scheda
{

using namespace model_detail;

namespace
{

json_value string_value(const string &s)
{
    json_value v;
    v.type = json_value::kind::string;
    v.string_value = s;
    return v;
}

json_value bool_value(bool b)
{
    json_value v;
    v.type = json_value::kind::boolean;
    v.boolean = b;
    return v;
}

json_value number_value(double d)
{
    json_value v;
    v.type = json_value::kind::number;
    v.number = d;
    return v;
}

json_value geometry_json(const rect &r)
{
    json_value v;
    v.type = json_value::kind::array;
    v.array.push_back(number_value(r.x));
    v.array.push_back(number_value(r.y));
    v.array.push_back(number_value(r.w));
    v.array.push_back(number_value(r.h));
    return v;
}

/// Find a style attribute value by name.
const string *style_attr_json(
    const std::vector<std::pair<string, string>> &attrs, const string &name)
{
    for (const auto &kv : attrs)
    {
        if (kv.first == name)
            return &kv.second;
    }
    return nullptr;
}

/// One default item per kind, built lazily and reused: props_json consults
/// it for the engine default of every styled property instead of allocating
/// a fresh item per property per call.
const item *default_item_for(const string &kind)
{
    static std::map<string, std::unique_ptr<item>> cache;
    static std::mutex mu;
    std::lock_guard<std::mutex> lock(mu);
    auto it = cache.find(kind);
    if (it == cache.end())
        it = cache.emplace(kind, make_default_item(kind.c_str())).first;
    return it->second.get();
}

/// All reflected properties as canonical strings (plus the `style` reference
/// which is not part of the prop tables but must round-trip). Properties a
/// style provides are omitted unless they are real overrides (mirrors the
/// XML serialiser).
json_value props_json(
    const item &it,
    const std::map<string, std::vector<std::pair<string, string>>> &styles)
{
    json_value props;
    props.type = json_value::kind::object;
    if (!it.style.empty())
        props.object["style"] = string_value(it.style);

    const std::vector<std::pair<string, string>> *style = nullptr;
    if (!it.style.empty())
    {
        const auto found = styles.find(it.style);
        if (found != styles.end())
            style = &found->second;
    }
    for (const prop_def &d : it.props())
    {
        string s;
        if (prop_get(&it, it.props(), d.name, s))
        {
            const string *sv =
                style != nullptr ? style_attr_json(*style, d.name) : nullptr;
            if (sv != nullptr && *sv == s)
                continue;
            if (sv != nullptr)
            {
                // A style-provided prop suppresses the engine default: only
                // a real override is emitted. Items do not track which
                // properties were set explicitly, so "equal to the default"
                // means "not overridden" — this keeps unstyled items
                // following style edits.
                const item *dflt = default_item_for(it.kind());
                string dv;
                if (dflt != nullptr &&
                    prop_get(dflt, it.props(), d.name, dv) && dv == s)
                    continue;
            }
            props.object[d.name] = string_value(s);
        }
    }
    return props;
}

/// Whether a text font field must be emitted given the item's style.
bool emit_font_field(const std::vector<std::pair<string, string>> *style,
                        const char *name, const string &value,
                        const string &default_value)
{
    if (style == nullptr)
        return true;
    const string *sv = style_attr_json(*style, name);
    if (sv == nullptr)
        return true;
    return value != default_value && value != *sv;
}

} // namespace

// item_to_json / item_from_json are declared in report_json.hpp (used by
// model_duplicate_item for the universal deep copy); they must live in the
// scheda namespace so the definitions match the declarations.
void item_to_json(const item &it,
                    const std::map<string,
                                    std::vector<std::pair<string, string>>> &styles,
                    json_value &out)
{
    out.type = json_value::kind::object;
    out.object["kind"] = string_value(it.kind());
    out.object["geometry"] = geometry_json(it.geometry);

    // Composite values kept outside the reflection tables (mirrors the XML
    // sugar attributes).
    if (const text_item *t = dynamic_cast<const text_item *>(&it))
    {
        const std::vector<std::pair<string, string>> *style = nullptr;
        if (!it.style.empty())
        {
            const auto found = styles.find(it.style);
            if (found != styles.end())
                style = &found->second;
        }
        json_value f;
        f.type = json_value::kind::object;
        const font dflt_font;
        char dbuf[64];
        std::snprintf(dbuf, sizeof(dbuf), "%g", dflt_font.size_pt);
        char sbuf[64];
        std::snprintf(sbuf, sizeof(sbuf), "%g", t->typeface.size_pt);
        if (emit_font_field(style, "fontFamily", t->typeface.family,
                            dflt_font.family))
            f.object["family"] = string_value(t->typeface.family);
        if (emit_font_field(style, "fontSize", sbuf, dbuf))
            f.object["size"] = number_value(t->typeface.size_pt);
        if (t->typeface.bold ||
            emit_font_field(style, "bold", string("true"), string("false")))
            f.object["bold"] = bool_value(t->typeface.bold);
        if (t->typeface.italic ||
            emit_font_field(style, "italic", string("true"), string("false")))
            f.object["italic"] = bool_value(t->typeface.italic);
        if (t->typeface.underline ||
            emit_font_field(style, "underline", string("true"),
                            string("false")))
            f.object["underline"] = bool_value(t->typeface.underline);
        if (!f.object.empty())
            out.object["font"] = std::move(f);
    }
    else if (const shape_item *s = dynamic_cast<const shape_item *>(&it))
    {
        out.object["shape"] = string_value(shape_type_name(s->shape));
    }
    else if (const chart_item *c = dynamic_cast<const chart_item *>(&it))
    {
        out.object["type"] = string_value(chart_type_name(c->type));
    }
    else if (const table_item *tbl = dynamic_cast<const table_item *>(&it))
    {
        json_value cols;
        cols.type = json_value::kind::array;
        for (const table_column &col : table_resolved_columns(*tbl))
        {
            json_value jc;
            jc.type = json_value::kind::object;
            jc.object["header"] = string_value(col.header);
            jc.object["value"] = string_value(col.value);
            jc.object["width"] = number_value(col.width);
            cols.array.push_back(std::move(jc));
        }
        out.object["columns"] = std::move(cols);
    }

    // Alias authoring tag: serialised so JSON
    // round-trips (designer undo/redo, duplicateItem) keep the marker.
    if (!it.upgrade.empty())
        out.object["upgrade"] = string_value(it.upgrade);

    out.object["props"] = props_json(it, styles);
}

void band_to_json(const band &b,
                    const std::map<string,
                                    std::vector<std::pair<string, string>>> &styles,
                    json_value &out)
{
    item_to_json(b, styles, out);
    out.object["type"] = string_value(band_type_name(b.type));

    json_value items;
    items.type = json_value::kind::array;
    for (const auto &it : b.items)
    {
        json_value v;
        item_to_json(*it, styles, v);
        items.array.push_back(std::move(v));
    }
    out.object["items"] = std::move(items);

    json_value bands;
    bands.type = json_value::kind::array;
    for (const auto &nb : b.bands)
    {
        json_value v;
        band_to_json(*nb, styles, v);
        bands.array.push_back(std::move(v));
    }
    out.object["bands"] = std::move(bands);
}

json_value font_json(const font &f)
{
    json_value v;
    v.type = json_value::kind::object;
    v.object["family"] = string_value(f.family);
    v.object["size"] = number_value(f.size_pt);
    v.object["bold"] = bool_value(f.bold);
    v.object["italic"] = bool_value(f.italic);
    v.object["underline"] = bool_value(f.underline);
    return v;
}

/* ─── Deserialisation ────────────────────────────────────────────── */

bool parse_rect_json(const json_value &v, rect &out, string &error)
{
    if (v.type != json_value::kind::array || v.array.size() != 4)
    {
        error = "geometry must be an [x,y,w,h] array";
        return false;
    }
    double d[4];
    for (int i = 0; i < 4; ++i)
    {
        if (v.array[i].type != json_value::kind::number)
        {
            error = "geometry values must be numbers";
            return false;
        }
        d[i] = v.array[i].number;
    }
    out.x = d[0];
    out.y = d[1];
    out.w = d[2];
    out.h = d[3];
    return true;
}

void apply_font_json(const json_value &v, font &f)
{
    if (v.type != json_value::kind::object)
        return;
    const json_value *family = member(v, "family");
    if (family != nullptr && family->type == json_value::kind::string)
        f.family = family->string_value;
    const json_value *size = member(v, "size");
    if (size != nullptr && size->type == json_value::kind::number)
        f.size_pt = size->number;
    const json_value *bold = member(v, "bold");
    if (bold != nullptr && bold->type == json_value::kind::boolean)
        f.bold = bold->boolean;
    const json_value *italic = member(v, "italic");
    if (italic != nullptr && italic->type == json_value::kind::boolean)
        f.italic = italic->boolean;
    const json_value *underline = member(v, "underline");
    if (underline != nullptr && underline->type == json_value::kind::boolean)
        f.underline = underline->boolean;
}

/// Apply the "props" object through the reflection tables.
void apply_props_json(item &it, const json_value &props)
{
    if (props.type != json_value::kind::object)
        return;
    for (const auto &kv : props.object)
    {
        if (kv.first == "style")
        {
            if (kv.second.type == json_value::kind::string)
                it.style = kv.second.string_value;
            continue;
        }
        if (kv.second.type == json_value::kind::string)
            prop_set(&it, it.props(), kv.first.c_str(), kv.second.string_value);
    }
}

/// Apply a named style's attributes as defaults before the item's explicit
/// props, mirroring the XML reader (apply_style_defaults): the item's own
/// values win over the style. Text font sugar attributes are consumed here
/// as well so styles can set fontSize/bold/italic/underline/fontFamily.
void apply_style_json(
    item &it,
    const std::map<string, std::vector<std::pair<string, string>>> &styles)
{
    if (it.style.empty())
        return;
    const auto found = styles.find(it.style);
    if (found == styles.end())
        return;
    for (const auto &kv : found->second)
    {
        if (kv.first == "fontSize")
        {
            if (text_item *t = dynamic_cast<text_item *>(&it))
                t->typeface.size_pt = std::strtod(kv.second.c_str(), nullptr);
            continue;
        }
        if (kv.first == "bold" || kv.first == "italic" ||
            kv.first == "underline")
        {
            if (text_item *t = dynamic_cast<text_item *>(&it))
            {
                const bool on = (kv.second == "true" || kv.second == "1");
                if (kv.first == "bold")
                    t->typeface.bold = on;
                else if (kv.first == "italic")
                    t->typeface.italic = on;
                else
                    t->typeface.underline = on;
            }
            continue;
        }
        if (kv.first == "fontFamily")
        {
            if (text_item *t = dynamic_cast<text_item *>(&it))
                t->typeface.family = kv.second;
            continue;
        }
        prop_set(&it, it.props(), kv.first.c_str(), kv.second);
    }
}

bool item_from_json(const json_value &v, std::unique_ptr<item> &out,
                    const std::map<string,
                                    std::vector<std::pair<string, string>>> *styles,
                    string &error)
{
    const json_value *kind = member(v, "kind");
    if (kind == nullptr || kind->type != json_value::kind::string)
    {
        error = "item is missing a \"kind\" string";
        return false;
    }

    std::unique_ptr<item> it;
    const string &k = kind->string_value;
    if (k == "Text")
        it = std::make_unique<text_item>();
    else if (k == "Shape")
        it = std::make_unique<shape_item>();
    else if (k == "Image")
        it = std::make_unique<image_item>();
    else if (k == "Chart")
        it = std::make_unique<chart_item>();
    else if (k == "Barcode")
        it = std::make_unique<barcode_item>();
    else if (k == "SubReport")
        it = std::make_unique<subreport_item>();
    else if (k == "Table")
        it = std::make_unique<table_item>();
    else if (k == "CrossTab")
        it = std::make_unique<cross_tab_item>();
    else if (k == "Plugin")
        it = std::make_unique<plugin_item>();
    else
    {
        error = "unknown item kind \"" + k + "\"";
        return false;
    }

    const json_value *geometry = member(v, "geometry");
    if (geometry != nullptr && !parse_rect_json(*geometry, it->geometry, error))
        return false;

    // Style defaults are applied before the explicit props so the item's
    // own values win (mirrors the XML reader's apply_style_defaults).
    const json_value *props = member(v, "props");
    if (styles != nullptr && props != nullptr)
    {
        const json_value *style = member(*props, "style");
        if (style != nullptr && style->type == json_value::kind::string &&
            !style->string_value.empty())
        {
            it->style = style->string_value;
            apply_style_json(*it, *styles);
        }
    }
    if (props != nullptr)
        apply_props_json(*it, *props);

    const json_value *font = member(v, "font");
    if (font != nullptr)
    {
        if (text_item *t = dynamic_cast<text_item *>(it.get()))
            apply_font_json(*font, t->typeface);
    }
    const json_value *shape = member(v, "shape");
    if (shape != nullptr && shape->type == json_value::kind::string)
    {
        if (shape_item *s = dynamic_cast<shape_item *>(it.get()))
        {
            shape_type st;
            if (shape_type_from_name(shape->string_value, st))
                s->shape = st;
        }
    }
    const json_value *type = member(v, "type");
    if (type != nullptr && type->type == json_value::kind::string)
    {
        if (chart_item *c = dynamic_cast<chart_item *>(it.get()))
        {
            chart_type ct;
            if (chart_type_from_name(type->string_value, ct))
                c->type = ct;
        }
    }
    const json_value *columns = member(v, "columns");
    if (columns != nullptr && columns->type == json_value::kind::array)
    {
        if (table_item *t = dynamic_cast<table_item *>(it.get()))
        {
            for (const json_value &c : columns->array)
            {
                table_column col;
                const json_value *h = member(c, "header");
                if (h != nullptr && h->type == json_value::kind::string)
                    col.header = h->string_value;
                const json_value *val = member(c, "value");
                if (val != nullptr && val->type == json_value::kind::string)
                    col.value = val->string_value;
                const json_value *w = member(c, "width");
                if (w != nullptr && w->type == json_value::kind::number)
                    col.width = w->number;
                t->columns.push_back(std::move(col));
            }
        }
    }

    const json_value *upgrade = member(v, "upgrade");
    if (upgrade != nullptr && upgrade->type == json_value::kind::string)
    {
        it->upgrade = upgrade->string_value;
    }

    out = std::move(it);
    return true;
}

bool band_from_json(const json_value &v, std::unique_ptr<band> &out,
                    const std::map<string,
                                    std::vector<std::pair<string, string>>> *styles,
                    string &error)
{
    const json_value *type = member(v, "type");
    if (type == nullptr || type->type != json_value::kind::string)
    {
        error = "band is missing a \"type\" string";
        return false;
    }
    band_type bt;
    if (!band_type_from_name(type->string_value, bt))
    {
        error = "unknown band type \"" + type->string_value + "\"";
        return false;
    }

    auto b = std::make_unique<band>();
    b->type = bt;

    const json_value *geometry = member(v, "geometry");
    if (geometry != nullptr && !parse_rect_json(*geometry, b->geometry, error))
        return false;

    const json_value *props = member(v, "props");
    if (styles != nullptr && props != nullptr)
    {
        const json_value *style = member(*props, "style");
        if (style != nullptr && style->type == json_value::kind::string &&
            !style->string_value.empty())
        {
            b->style = style->string_value;
            apply_style_json(*b, *styles);
        }
    }
    if (props != nullptr)
        apply_props_json(*b, *props);

    const json_value *items = member(v, "items");
    if (items != nullptr)
    {
        if (items->type != json_value::kind::array)
        {
            error = "\"items\" must be an array";
            return false;
        }
        for (const json_value &child : items->array)
        {
            std::unique_ptr<item> it;
            if (!item_from_json(child, it, styles, error))
                return false;
            b->items.push_back(std::move(it));
        }
    }

    const json_value *bands = member(v, "bands");
    if (bands != nullptr)
    {
        if (bands->type != json_value::kind::array)
        {
            error = "\"bands\" must be an array";
            return false;
        }
        for (const json_value &child : bands->array)
        {
            std::unique_ptr<band> nb;
            if (!band_from_json(child, nb, styles, error))
                return false;
            b->bands.push_back(std::move(nb));
        }
    }

    out = std::move(b);
    return true;
}

void model_to_json(const report_model &m, json_value &out)
{
    // Items may carry values inherited from their style; compare against a
    // resolved style table so inherited (not explicitly set) values are not
    // written out again. The styles object below keeps the original basedOn
    // form and is resolved again when loading.
    auto resolved_styles = m.styles;
    string ignore;
    resolve_style_inheritance(resolved_styles, ignore);

    out = json_value();
    out.type = json_value::kind::object;
    out.object["name"] = string_value(m.name);

    json_value page;
    page.type = json_value::kind::object;
    page.object["width"] = number_value(m.page_.page_size.w);
    page.object["height"] = number_value(m.page_.page_size.h);
    page.object["marginLeft"] = number_value(m.page_.margin_left);
    page.object["marginTop"] = number_value(m.page_.margin_top);
    page.object["marginRight"] = number_value(m.page_.margin_right);
    page.object["marginBottom"] = number_value(m.page_.margin_bottom);
    if (!m.page_.watermarks.empty())
    {
        json_value wms;
        wms.type = json_value::kind::array;
        for (const watermark &wm : m.page_.watermarks)
        {
            json_value v;
            v.type = json_value::kind::object;
            if (!wm.text.empty())
            {
                v.object["text"] = string_value(wm.text);
                v.object["fontSize"] = number_value(wm.font_size);
                v.object["color"] =
                    string_value(color_to_string(wm.mark_color));
                v.object["angle"] = number_value(wm.angle);
                if (wm.tile)
                    v.object["tile"] = bool_value(true);
            }
            else
            {
                v.object["image"] = string_value(wm.image);
                v.object["width"] = number_value(wm.width);
                v.object["height"] = number_value(wm.height);
                if (!wm.keep_aspect_ratio)
                    v.object["keepAspectRatio"] = bool_value(false);
            }
            v.object["align"] = string_value(watermark_align_name(wm.align));
            v.object["offsetX"] = number_value(wm.offset_x);
            v.object["offsetY"] = number_value(wm.offset_y);
            v.object["opacity"] = number_value(wm.opacity);
            wms.array.push_back(std::move(v));
        }
        page.object["watermarks"] = std::move(wms);
    }
    // Flat mirror of the first watermark for the designer property grid:
    // schema.props.Page lists the watermarkText/... names and edits go
    // through sc_model_set_prop, which maps them back onto the first
    // entry (created on demand). The reader prefers the "watermarks"
    // array above, so the flat keys never shadow the structured form.
    if (!m.page_.watermarks.empty())
    {
        const watermark &wm = m.page_.watermarks.front();
        if (!wm.text.empty())
        {
            page.object["watermarkText"] = string_value(wm.text);
            page.object["watermarkFontSize"] = number_value(wm.font_size);
            page.object["watermarkColor"] =
                string_value(color_to_string(wm.mark_color));
            page.object["watermarkAngle"] = number_value(wm.angle);
            page.object["watermarkOpacity"] = number_value(wm.opacity);
            if (wm.tile)
                page.object["watermarkTile"] = bool_value(true);
        }
        page.object["watermarkAlign"] =
            string_value(watermark_align_name(wm.align));
    }

    json_value bands;
    bands.type = json_value::kind::array;
    for (const auto &b : m.page_.bands)
    {
        json_value v;
        band_to_json(*b, resolved_styles, v);
        bands.array.push_back(std::move(v));
    }
    page.object["bands"] = std::move(bands);
    out.object["page"] = std::move(page);

    json_value fonts;
    fonts.type = json_value::kind::object;
    for (const auto &kv : m.fonts)
        fonts.object[kv.first] = font_json(kv.second);
    out.object["fonts"] = std::move(fonts);

    json_value styles;
    styles.type = json_value::kind::object;
    for (const auto &kv : m.styles)
    {
        json_value attrs;
        attrs.type = json_value::kind::object;
        for (const auto &p : kv.second)
            attrs.object[p.first] = string_value(p.second);
        styles.object[kv.first] = std::move(attrs);
    }
    out.object["styles"] = std::move(styles);

    json_value translations;
    translations.type = json_value::kind::object;
    for (const auto &lang : m.translations)
    {
        json_value table;
        table.type = json_value::kind::object;
        for (const auto &kv : lang.second)
            table.object[kv.first] = string_value(kv.second);
        translations.object[lang.first] = std::move(table);
    }
    out.object["translations"] = std::move(translations);

    json_value connections;
    connections.type = json_value::kind::array;
    for (const auto &kv : m.connections)
    {
        const data_connection &c = kv.second;
        json_value v;
        v.type = json_value::kind::object;
        v.object["name"] = string_value(c.name);
        v.object["driver"] = string_value(c.driver);
        v.object["path"] = string_value(c.path);
        v.object["host"] = string_value(c.host);
        v.object["port"] = number_value(c.port);
        v.object["user"] = string_value(c.user);
        v.object["password"] = string_value(c.password);
        v.object["database"] = string_value(c.database);
        connections.array.push_back(std::move(v));
    }
    out.object["connections"] = std::move(connections);

    json_value queries;
    queries.type = json_value::kind::array;
    for (const auto &kv : m.queries)
    {
        const data_query &q = kv.second;
            json_value v;
            v.type = json_value::kind::object;
            v.object["name"] = string_value(q.name);
            v.object["connection"] = string_value(q.connection);
            v.object["sql"] = string_value(q.sql);
            queries.array.push_back(std::move(v));
        }
        out.object["queries"] = std::move(queries);

        if (!m.scripts.empty())
        {
            json_value scripts;
            scripts.type = json_value::kind::array;
            for (const string &script : m.scripts)
                scripts.array.push_back(string_value(script));
            out.object["scripts"] = std::move(scripts);
        }
    }

    bool model_from_json(const json_value &v, report_model &out, string &error)
    {
        if (v.type != json_value::kind::object)
        {
            error = "model must be a JSON object";
            return false;
        }

        report_model m;
        const json_value *name = member(v, "name");
        if (name != nullptr && name->type == json_value::kind::string)
            m.name = name->string_value;

        const json_value *page = member(v, "page");
        if (page != nullptr && page->type == json_value::kind::object)
        {
            const json_value *w = member(*page, "width");
            if (w != nullptr && w->type == json_value::kind::number)
                m.page_.page_size.w = w->number;
            const json_value *h = member(*page, "height");
            if (h != nullptr && h->type == json_value::kind::number)
                m.page_.page_size.h = h->number;
            const json_value *ml = member(*page, "marginLeft");
            if (ml != nullptr && ml->type == json_value::kind::number)
                m.page_.margin_left = ml->number;
            const json_value *mt = member(*page, "marginTop");
            if (mt != nullptr && mt->type == json_value::kind::number)
                m.page_.margin_top = mt->number;
            const json_value *mr = member(*page, "marginRight");
            if (mr != nullptr && mr->type == json_value::kind::number)
                m.page_.margin_right = mr->number;
            const json_value *mb = member(*page, "marginBottom");
            if (mb != nullptr && mb->type == json_value::kind::number)
                m.page_.margin_bottom = mb->number;
            // Watermarks: the "watermarks" array is the primary form; the
            // legacy watermarkText/... flat attributes are still accepted and
            // mapped onto the first entry.
            const json_value *wms = member(*page, "watermarks");
            if (wms != nullptr && wms->type == json_value::kind::array)
            {
                for (const json_value &e : wms->array)
                {
                    if (e.type != json_value::kind::object)
                        continue;
                    watermark wm;
                    const json_value *t = member(e, "text");
                    if (t != nullptr && t->type == json_value::kind::string)
                        wm.text = t->string_value;
                    const json_value *im = member(e, "image");
                    if (im != nullptr && im->type == json_value::kind::string)
                        wm.image = im->string_value;
                    const json_value *fs = member(e, "fontSize");
                    if (fs != nullptr && fs->type == json_value::kind::number)
                        wm.font_size = fs->number;
                    const json_value *col = member(e, "color");
                    if (col != nullptr && col->type == json_value::kind::string)
                    {
                        color c;
                        if (color_from_string(col->string_value, c))
                            wm.mark_color = c;
                    }
                    const json_value *an = member(e, "angle");
                    if (an != nullptr && an->type == json_value::kind::number)
                        wm.angle = an->number;
                    const json_value *tl = member(e, "tile");
                    if (tl != nullptr && tl->type == json_value::kind::boolean)
                        wm.tile = tl->boolean;
                    const json_value *wd = member(e, "width");
                    if (wd != nullptr && wd->type == json_value::kind::number)
                        wm.width = wd->number;
                    const json_value *ht = member(e, "height");
                    if (ht != nullptr && ht->type == json_value::kind::number)
                        wm.height = ht->number;
                    const json_value *kar = member(e, "keepAspectRatio");
                    if (kar != nullptr && kar->type == json_value::kind::boolean)
                        wm.keep_aspect_ratio = kar->boolean;
                    const json_value *al = member(e, "align");
                    if (al != nullptr && al->type == json_value::kind::string)
                        wm.align = watermark_align_from_name(al->string_value);
                    const json_value *ox = member(e, "offsetX");
                    if (ox != nullptr && ox->type == json_value::kind::number)
                        wm.offset_x = ox->number;
                    const json_value *oy = member(e, "offsetY");
                    if (oy != nullptr && oy->type == json_value::kind::number)
                        wm.offset_y = oy->number;
                    const json_value *op = member(e, "opacity");
                    if (op != nullptr && op->type == json_value::kind::number)
                    {
                        // Clamp to 0..100; double → int is UB for NaN/Inf.
                        const double n = op->number;
                        if (std::isfinite(n))
                            wm.opacity = n < 0.0 ? 0 : (n > 100.0 ? 100 : static_cast<int>(n));
                    }
                    if (!wm.text.empty() || !wm.image.empty())
                        m.page_.watermarks.push_back(std::move(wm));
                }
            }
            else
            {
                watermark legacy;
                const json_value *wt = member(*page, "watermarkText");
                if (wt != nullptr && wt->type == json_value::kind::string)
                    legacy.text = wt->string_value;
                if (!legacy.text.empty())
                {
                    const json_value *wfs = member(*page, "watermarkFontSize");
                    if (wfs != nullptr &&
                        wfs->type == json_value::kind::number)
                        legacy.font_size = wfs->number;
                    const json_value *wc = member(*page, "watermarkColor");
                    if (wc != nullptr && wc->type == json_value::kind::string)
                    {
                        color c;
                        if (color_from_string(wc->string_value, c))
                            legacy.mark_color = c;
                    }
                    const json_value *wa = member(*page, "watermarkAngle");
                    if (wa != nullptr && wa->type == json_value::kind::number)
                        legacy.angle = wa->number;
                    const json_value *wo = member(*page, "watermarkOpacity");
                    if (wo != nullptr &&
                        wo->type == json_value::kind::number)
                    {
                        // Clamp to 0..100; double → int is UB for NaN/Inf.
                        const double n = wo->number;
                        if (std::isfinite(n))
                            legacy.opacity = n < 0.0 ? 0 : (n > 100.0 ? 100 : static_cast<int>(n));
                    }
                    const json_value *wtl = member(*page, "watermarkTile");
                    if (wtl != nullptr &&
                        wtl->type == json_value::kind::boolean)
                        legacy.tile = wtl->boolean;
                    m.page_.watermarks.push_back(std::move(legacy));
                }
            }
            // Bands are read after the styles below: items may reference a
            // named style whose defaults are applied while parsing.
        }

        const json_value *fonts = member(v, "fonts");
        if (fonts != nullptr && fonts->type == json_value::kind::object)
        {
            for (const auto &kv : fonts->object)
            {
                font f;
                apply_font_json(kv.second, f);
                m.fonts[kv.first] = f;
            }
        }

        const json_value *styles = member(v, "styles");
        if (styles != nullptr && styles->type == json_value::kind::object)
        {
            for (const auto &kv : styles->object)
            {
                if (kv.second.type != json_value::kind::object)
                    continue;
                std::vector<std::pair<string, string>> attrs;
                for (const auto &p : kv.second.object)
                {
                    if (p.second.type == json_value::kind::string)
                        attrs.emplace_back(p.first, p.second.string_value);
                }
                m.styles[kv.first] = std::move(attrs);
            }
        }

        const json_value *connections = member(v, "connections");
        if (connections != nullptr && connections->type == json_value::kind::array)
        {
            for (const json_value &cv : connections->array)
            {
                if (cv.type != json_value::kind::object)
                    continue;
                data_connection c;
                const json_value *p = member(cv, "name");
                if (p != nullptr && p->type == json_value::kind::string)
                    c.name = p->string_value;
                p = member(cv, "driver");
                if (p != nullptr && p->type == json_value::kind::string)
                    c.driver = p->string_value;
                p = member(cv, "path");
                if (p != nullptr && p->type == json_value::kind::string)
                    c.path = p->string_value;
                p = member(cv, "host");
                if (p != nullptr && p->type == json_value::kind::string)
                    c.host = p->string_value;
                p = member(cv, "port");
                if (p != nullptr && p->type == json_value::kind::number)
                    c.port = static_cast<unsigned int>(p->number);
                p = member(cv, "user");
                if (p != nullptr && p->type == json_value::kind::string)
                    c.user = p->string_value;
                p = member(cv, "password");
                if (p != nullptr && p->type == json_value::kind::string)
                    c.password = p->string_value;
                p = member(cv, "database");
                if (p != nullptr && p->type == json_value::kind::string)
                    c.database = p->string_value;
                if (!c.name.empty())
                    m.connections[c.name] = c;
            }
        }

        const json_value *queries = member(v, "queries");
        if (queries != nullptr && queries->type == json_value::kind::array)
        {
            for (const json_value &qv : queries->array)
            {
                if (qv.type != json_value::kind::object)
                    continue;
                data_query q;
                const json_value *p = member(qv, "name");
                if (p != nullptr && p->type == json_value::kind::string)
                    q.name = p->string_value;
                p = member(qv, "connection");
                if (p != nullptr && p->type == json_value::kind::string)
                    q.connection = p->string_value;
                p = member(qv, "sql");
                if (p != nullptr && p->type == json_value::kind::string)
                    q.sql = p->string_value;
                if (!q.name.empty())
                    m.queries[q.name] = q;
            }
        }

        const json_value *scripts = member(v, "scripts");
        if (scripts != nullptr && scripts->type == json_value::kind::array)
        {
            for (const json_value &sv : scripts->array)
            {
                if (sv.type == json_value::kind::string)
                    m.scripts.push_back(sv.string_value);
            }
        }

        const json_value *translations = member(v, "translations");
        if (translations != nullptr && translations->type == json_value::kind::object)
        {
            for (const auto &lang : translations->object)
            {
                if (lang.second.type != json_value::kind::object)
                    continue;
                std::map<string, string> table;
                for (const auto &kv : lang.second.object)
                {
                    if (kv.second.type == json_value::kind::string)
                        table[kv.first] = kv.second.string_value;
                }
                m.translations[lang.first] = std::move(table);
            }
        }

        // Styles may reference each other through "basedOn" (the designer
        // round-trips it in the styles object); resolve before items consume
        // the styles.
        if (!resolve_style_inheritance(m.styles, error))
            return false;

        // Read the bands last: items may reference a named style whose
        // defaults are applied while parsing.
        if (page != nullptr && page->type == json_value::kind::object)
        {
            const json_value *bands = member(*page, "bands");
            if (bands != nullptr)
            {
                if (bands->type != json_value::kind::array)
                {
                    error = "\"bands\" must be an array";
                    return false;
                }
                for (const json_value &child : bands->array)
                {
                    std::unique_ptr<band> b;
                    if (!band_from_json(child, b, &m.styles, error))
                        return false;
                    m.page_.bands.push_back(std::move(b));
                }
            }
        }

        out = std::move(m);
        return true;
    }

    /* ─── Designer schema ──────────────────────────────────────────────── */

    namespace
    {

        json_value prop_def_json(const prop_def &d)
        {
            json_value v;
            v.type = json_value::kind::object;
            v.object["name"] = string_value(d.name);
            switch (d.kind)
            {
            case prop_kind::str:
                v.object["type"] = string_value("str");
                break;
            case prop_kind::i32:
            case prop_kind::i64:
                v.object["type"] = string_value("int");
                break;
            case prop_kind::f64:
                v.object["type"] = string_value("float");
                break;
            case prop_kind::boolean:
                v.object["type"] = string_value("bool");
                break;
            case prop_kind::color:
                v.object["type"] = string_value("color");
                break;
            case prop_kind::enum_val:
            {
                v.object["type"] = string_value("enum");
                json_value values;
                values.type = json_value::kind::array;
                for (int i = 0; i < d.enum_count; ++i)
                    values.array.push_back(string_value(d.enum_names[i]));
                v.object["values"] = std::move(values);
                break;
            }
            }
            return v;
        }

        json_value kind_schema(const item &sample, const prop_table &table)
        {
            json_value arr;
            arr.type = json_value::kind::array;
            for (const prop_def &d : table)
                arr.array.push_back(prop_def_json(d));
            (void)sample;
            return arr;
        }

        json_value string_array(const std::vector<string> &values)
        {
            json_value arr;
            arr.type = json_value::kind::array;
            for (const string &s : values)
                arr.array.push_back(string_value(s));
            return arr;
        }

    } // namespace

    void model_schema_json(json_value &out)
    {
        out = json_value();
        out.type = json_value::kind::object;

        // Item kinds and band types for the insert menus.
        out.object["itemKinds"] =
            string_array({"Text", "Shape", "Image", "Chart", "Barcode",
                          "SubReport", "Table", "CrossTab", "Plugin"});
        std::vector<string> band_names;
        for (int i = 0; i <= static_cast<int>(band_type::page_footer); ++i)
            band_names.push_back(band_type_name(static_cast<band_type>(i)));
        out.object["bandTypes"] = string_array(band_names);
        out.object["shapeTypes"] = string_array(
            {"horizontalLine", "verticalLine", "ellipse", "rectangle"});
        out.object["chartTypes"] = string_array(
            {"bar", "line", "pie", "stacked_bar", "horizontal_bar", "scatter"});

        // Barcode symbologies (name/value pairs for the dropdown).
        json_value syms;
        syms.type = json_value::kind::array;
        for (int i = 1; i <= 71; ++i)
        {
            const char *name = barcode_symbology_name(i);
            if (name == nullptr)
                continue;
            json_value entry;
            entry.type = json_value::kind::object;
            entry.object["name"] = string_value(name);
            entry.object["value"] = number_value(i);
            syms.array.push_back(std::move(entry));
        }
        out.object["symbologies"] = std::move(syms);

        // Per-kind property tables (drives the property inspector).
        json_value props;
        props.type = json_value::kind::object;
        {
            const text_item sample;
            json_value table = kind_schema(sample, sample.props());
            json_value extras;
            extras.type = json_value::kind::object;
            extras.object["name"] = string_value("fontFamily");
            extras.object["type"] = string_value("str");
            table.array.push_back(std::move(extras));
            extras.type = json_value::kind::object;
            extras.object["name"] = string_value("fontSize");
            extras.object["type"] = string_value("float");
            table.array.push_back(std::move(extras));
            for (const char *flag : {"bold", "italic", "underline"})
            {
                extras.type = json_value::kind::object;
                extras.object["name"] = string_value(flag);
                extras.object["type"] = string_value("bool");
                table.array.push_back(std::move(extras));
            }
            props.object["Text"] = std::move(table);
        }
        {
            const shape_item sample;
            json_value table = kind_schema(sample, sample.props());
            json_value extra;
            extra.type = json_value::kind::object;
            extra.object["name"] = string_value("shape");
            extra.object["type"] = string_value("enum");
            extra.object["values"] = string_array(
                {"horizontalLine", "verticalLine", "ellipse", "rectangle"});
            table.array.push_back(std::move(extra));
            props.object["Shape"] = std::move(table);
        }
        {
            const image_item sample;
            props.object["Image"] = kind_schema(sample, sample.props());
        }
        {
            const chart_item sample;
            json_value table = kind_schema(sample, sample.props());
            json_value extra;
            extra.type = json_value::kind::object;
            extra.object["name"] = string_value("type");
            extra.object["type"] = string_value("enum");
            extra.object["values"] =
                string_array({"bar", "line", "pie", "scatter",
                              "stacked_bar", "horizontal_bar"});
            table.array.push_back(std::move(extra));
            props.object["Chart"] = std::move(table);
        }
        {
            const plugin_item sample;
            props.object["Plugin"] = kind_schema(sample, sample.props());
        }
        {
            const barcode_item sample;
            props.object["Barcode"] = kind_schema(sample, sample.props());
        }
        {
            const subreport_item sample;
            props.object["SubReport"] = kind_schema(sample, sample.props());
        }
        {
            const table_item sample;
            props.object["Table"] = kind_schema(sample, sample.props());
        }
        {
            const cross_tab_item sample;
            props.object["CrossTab"] = kind_schema(sample, sample.props());
        }
        {
            const band sample;
            props.object["Band"] = kind_schema(sample, sample.props());
        }
        {
            // Page properties (editable through the "page" path).
            json_value table;
            table.type = json_value::kind::array;
            for (const auto &entry :
                 std::vector<std::pair<const char *, const char *>>{
                     {"name", "str"}, {"width", "float"}, {"height", "float"}, {"marginLeft", "float"}, {"marginTop", "float"}, {"marginRight", "float"}, {"marginBottom", "float"}, {"watermarkText", "str"}, {"watermarkFontSize", "float"}, {"watermarkColor", "color"}, {"watermarkAngle", "float"}, {"watermarkOpacity", "int"}, {"watermarkTile", "bool"}, {"watermarkAlign", "enum"}})
            {
                json_value d;
                d.type = json_value::kind::object;
                d.object["name"] = string_value(entry.first);
                d.object["type"] = string_value(entry.second);
                if (std::string(entry.first) == "watermarkAlign")
                    d.object["values"] = string_array(
                        {"Center", "TopLeft", "TopCenter", "TopRight",
                         "MiddleLeft", "MiddleRight", "BottomLeft",
                         "BottomCenter", "BottomRight"});
                table.array.push_back(std::move(d));
            }
            props.object["Page"] = std::move(table);
        }
        out.object["props"] = std::move(props);
    }

} // namespace scheda

namespace scheda
{
namespace model_detail
{

    /// Object member lookup (nullptr when absent or not an object).
    const json_value *member(const json_value &v, const char *name)
    {
        if (v.type != json_value::kind::object)
            return nullptr;
        const auto it = v.object.find(name);
        return it == v.object.end() ? nullptr : &it->second;
    }

} // namespace model_detail
} // namespace scheda
