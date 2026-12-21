//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        c_api_model.cpp
/// \brief       C ABI: page inspection and the designer model API.
///
///              Split from c_api.cpp (batch 3): the sc_page_* inspection
///              functions over rendered pages and the sc_model_* editing
///              API used by the WYSIWYG designer (band/item add, property
///              and geometry set, remove, reorder, connections/queries,
///              JSON/XML serialisation).
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-13
//********************************************************************
#include "bindings/c_api_internal.hpp"

#include <exception>
#include <mutex>
#include <string>

#include "data/json.hpp"
#include "model/report_json.hpp"
#include "xml/report_xml.hpp"

namespace
{

/// Translate the opaque page handle back to the laid-out page it points at.
/// sc_report_page hands out a reinterpret_cast of rendered_page; the handle
/// is only ever dereferenced here, never by the caller.
scheda::rendered_page *page_ptr(sc_page_t page)
{
    return reinterpret_cast<scheda::rendered_page *>(page);
}

} // namespace

extern "C"
{

/* ─── Page-level API ──────────────────────────────────────────────── */

int sc_page_size(sc_page_t page, double *width, double *height)
{
    const scheda::rendered_page *p = page_ptr(page);
    if (p == nullptr)
        return SC_ERR_INVALID_ARG;
    if (width != nullptr)
        *width = p->page_size.w;
    if (height != nullptr)
        *height = p->page_size.h;
    return SC_OK;
}

int sc_page_text_count(sc_page_t page)
{
    const scheda::rendered_page *p = page_ptr(page);
    return p == nullptr ? 0 : static_cast<int>(p->texts.size());
}

int sc_page_text_at(sc_page_t page, int index, sc_page_text_t *out)
{
    const scheda::rendered_page *p = page_ptr(page);
    if (p == nullptr || out == nullptr || index < 0 ||
        index >= static_cast<int>(p->texts.size()))
        return SC_ERR_INVALID_ARG;
    const scheda::placed_text &t = p->texts[index];
    out->text = t.plain.empty() ? t.text.c_str() : t.plain.c_str();
    out->html = t.allow_html ? t.text.c_str() : nullptr;
    out->box = {t.box.x, t.box.y, t.box.w, t.box.h};
    out->content_box = {t.content_box.x, t.content_box.y, t.content_box.w,
                        t.content_box.h};
    out->font.family = t.typeface.family.c_str();
    out->font.size_pt = t.typeface.size_pt;
    out->font.bold = t.typeface.bold ? 1 : 0;
    out->font.italic = t.typeface.italic ? 1 : 0;
    out->font.underline = t.typeface.underline ? 1 : 0;
    out->foreground = {t.foreground.r, t.foreground.g, t.foreground.b,
                        t.foreground.a};
    out->halign = t.halign;
    out->valign = t.valign;
    out->angle = t.angle;
    out->allow_html = t.allow_html ? 1 : 0;
    out->style.borders = t.style.borders;
    out->style.border_color = {t.style.border_color.r, t.style.border_color.g,
                                t.style.border_color.b, t.style.border_color.a};
    out->style.border_line_size = t.style.border_line_size;
    out->style.border_style = t.style.border_style;
    out->style.background_color = {t.style.background_color.r,
                                    t.style.background_color.g,
                                    t.style.background_color.b,
                                    t.style.background_color.a};
    out->style.background_mode = t.style.background_mode;
    out->style.opacity = t.style.opacity;
    return SC_OK;
}

int sc_page_shape_count(sc_page_t page)
{
    const scheda::rendered_page *p = page_ptr(page);
    return p == nullptr ? 0 : static_cast<int>(p->shapes.size());
}

int sc_page_shape_at(sc_page_t page, int index, sc_page_shape_t *out)
{
    const scheda::rendered_page *p = page_ptr(page);
    if (p == nullptr || out == nullptr || index < 0 ||
        index >= static_cast<int>(p->shapes.size()))
        return SC_ERR_INVALID_ARG;
    const scheda::placed_shape &s = p->shapes[index];
    out->box = {s.box.x, s.box.y, s.box.w, s.box.h};
    out->shape = static_cast<int>(s.shape);
    out->stroke_style = static_cast<int>(s.stroke.style);
    out->stroke_width = s.stroke.width;
    out->stroke_color = {s.stroke.c.r, s.stroke.c.g, s.stroke.c.b,
                            s.stroke.c.a};
    out->fill_solid = s.fill.solid ? 1 : 0;
    out->fill_color = {s.fill.c.r, s.fill.c.g, s.fill.c.b, s.fill.c.a};
    out->corner_radius = s.corner_radius;
    out->opacity = s.opacity;
    return SC_OK;
}

int sc_page_image_count(sc_page_t page)
{
    const scheda::rendered_page *p = page_ptr(page);
    return p == nullptr ? 0 : static_cast<int>(p->images.size());
}

int sc_page_image_at(sc_page_t page, int index, sc_page_image_t *out)
{
    const scheda::rendered_page *p = page_ptr(page);
    if (p == nullptr || out == nullptr || index < 0 ||
        index >= static_cast<int>(p->images.size()))
        return SC_ERR_INVALID_ARG;
    const scheda::placed_image &im = p->images[index];
    out->box = {im.box.x, im.box.y, im.box.w, im.box.h};
    out->source = im.source.c_str();
    out->keep_aspect_ratio = im.keep_aspect_ratio ? 1 : 0;
    return SC_OK;
}

int sc_page_chart_count(sc_page_t page)
{
    const scheda::rendered_page *p = page_ptr(page);
    return p == nullptr ? 0 : static_cast<int>(p->charts.size());
}

int sc_page_chart_at(sc_page_t page, int index, sc_page_chart_t *out)
{
    const scheda::rendered_page *p = page_ptr(page);
    if (p == nullptr || out == nullptr || index < 0 ||
        index >= static_cast<int>(p->charts.size()))
        return SC_ERR_INVALID_ARG;
    const scheda::placed_chart &c = p->charts[index];
    out->box = {c.box.x, c.box.y, c.box.w, c.box.h};
    out->title = c.title.c_str();
    out->type = static_cast<int>(c.type);
    out->show_legend = c.show_legend ? 1 : 0;
    out->show_labels = c.show_labels ? 1 : 0;
    out->category_count = static_cast<int>(c.categories.size());
    out->series_count = static_cast<int>(c.series.size());
    out->series_color = {c.series_color.r, c.series_color.g, c.series_color.b,
                            c.series_color.a};
    out->depth = c.depth;
    return SC_OK;
}

const char *sc_page_chart_category(sc_page_t page, int index, int category)
{
    const scheda::rendered_page *p = page_ptr(page);
    if (p == nullptr || index < 0 || category < 0 ||
        index >= static_cast<int>(p->charts.size()))
        return nullptr;
    const scheda::placed_chart &c = p->charts[index];
    if (category >= static_cast<int>(c.categories.size()))
        return nullptr;
    return c.categories[static_cast<std::size_t>(category)].c_str();
}

int sc_page_chart_series(sc_page_t page, int index, int series,
                            const char **name, sc_color_t *color,
                            const double **values)
{
    const scheda::rendered_page *p = page_ptr(page);
    if (p == nullptr || index < 0 || series < 0 ||
        index >= static_cast<int>(p->charts.size()))
        return SC_ERR_INVALID_ARG;
    const scheda::placed_chart &c = p->charts[index];
    if (series >= static_cast<int>(c.series.size()))
        return SC_ERR_INVALID_ARG;
    const scheda::chart_series &s = c.series[static_cast<std::size_t>(series)];
    if (name != nullptr)
        *name = s.name.c_str();
    if (color != nullptr)
        *color = {s.fill.r, s.fill.g, s.fill.b, s.fill.a};
    if (values != nullptr)
        *values = s.values.empty() ? nullptr : s.values.data();
    return SC_OK;
}

/* ─── Designer model API ──────────────────────────────────────────── */

const char *sc_report_model_json(sc_report_t report)
{
    if (report == nullptr)
        return nullptr;
    try
    {
        if (report->model_dirty)
        {
            scheda::json_value v;
            scheda::model_to_json(report->model, v);
            report->model_cache = scheda::json_write(v);
            report->model_dirty = false;
        }
        return report->model_cache.c_str();
    }
    catch (const std::exception &e)
    {
        report->last_error = e.what();
        return nullptr;
    }
    catch (...)
    {
        report->last_error = "unknown error serialising the model";
        return nullptr;
    }
}

int sc_report_load_model_json(sc_report_t report, const char *json,
                                size_t json_len)
{
    using namespace scheda::capi_detail;

    if (report == nullptr || json == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        const std::string text =
            json_len == 0 ? std::string(json) : std::string(json, json_len);
        scheda::json_value v;
        std::string error;
        if (!scheda::json_parse(text, v, error))
        {
            report->last_error = error;
            return SC_ERR_PARSE;
        }
        scheda::report_model model;
        if (!scheda::model_from_json(v, model, error))
        {
            report->last_error = error;
            return SC_ERR_PARSE;
        }
        report->model = std::move(model);
        report->datasources.clear();
        // Same lazy-DB policy as the XML loaders: embedded connections
        // open at render time, never here.
        report->rendered = false;
        report->model_dirty = true;
        return SC_OK;
    }
    catch (const std::exception &e)
    {
        report->last_error = e.what();
        return SC_ERR_PARSE;
    }
    catch (...)
    {
        report->last_error = "unknown error loading the model";
        return SC_ERR_PARSE;
    }
}

const char *sc_report_save_string(sc_report_t report)
{
    if (report == nullptr)
        return nullptr;
    try
    {
        if (!scheda::write_report_xml(report->model, report->xml_cache))
        {
            report->last_error = "failed to serialise the report model";
            return nullptr;
        }
        return report->xml_cache.c_str();
    }
    catch (const std::exception &e)
    {
        report->last_error = e.what();
        return nullptr;
    }
    catch (...)
    {
        report->last_error = "unknown error serialising the XML";
        return nullptr;
    }
}

const char *sc_report_model_schema(sc_report_t report)
{
    try
    {
        static std::string cached;
        // One-time initialisation: concurrent callers (the C ABI is built as
        // a shared library for the language bindings) must not race on a
        // check-then-set, and the returned pointer must stay stable.
        static std::once_flag once;
        std::call_once(once, [&]()
                        {
        scheda::json_value v;
        scheda::model_schema_json(v);
        cached = scheda::json_write(v); });

        // Element aliases are per-report (plugins register on the report
        // they serve): expose them as "aliasKinds" so a designer palette
        // can offer the plugin's authoring tags. The base schema stays
        // static; the composed JSON is memoised per report.
        if (report == nullptr || report->element_aliases.empty())
            return cached.c_str();
        std::string key;
        for (const report_element_alias &a : report->element_aliases)
        {
            key += a.tag;
            key += '\x1f';
        }
        if (report->schema_cache_key != key)
        {
            scheda::json_value v;
            std::string error;
            if (!scheda::json_parse(cached, v, error))
            {
                report->last_error = "schema parse failed: " + error;
                return nullptr;
            }
            scheda::json_value kinds;
            kinds.type = scheda::json_value::kind::array;
            for (const report_element_alias &a : report->element_aliases)
            {
                scheda::json_value tag;
                tag.type = scheda::json_value::kind::string;
                tag.string_value = a.tag;
                kinds.array.push_back(std::move(tag));
            }
            v.object["aliasKinds"] = std::move(kinds);
            report->schema_cache = scheda::json_write(v);
            report->schema_cache_key = key;
        }
        return report->schema_cache.c_str();
    }
    catch (...)
    {
        return nullptr;
    }
}

const char *sc_model_add_band(sc_report_t report, const char *parent_path,
                                const char *type)
{
    if (report == nullptr || parent_path == nullptr || type == nullptr)
        return nullptr;
    try
    {
        std::string new_path;
        std::string error;
        if (!scheda::model_add_band(report->model, parent_path, type,
                                    new_path, error))
        {
            report->last_error = error;
            return nullptr;
        }
        report->rendered = false;
        report->model_dirty = true;
        report->path_cache = std::move(new_path);
        return report->path_cache.c_str();
    }
    catch (...)
    {
        report->last_error = "unknown error adding band";
        return nullptr;
    }
}

const char *sc_model_add_item(sc_report_t report, const char *parent_path,
                                const char *kind)
{
    if (report == nullptr || parent_path == nullptr || kind == nullptr)
        return nullptr;
    try
    {
        // Declarative element alias (sc_report_register_element_alias):
        // a designer-placed alias tag creates the aliased
        // built-in kind with the authoring tag kept as the upgrade marker,
        // so the XML writer reproduces the tag and the HTML
        // backend emits data-upgrade for the plugin. The gate
        // attribute is ignored here: placing the widget from the palette
        // states the intent explicitly, and "type" is edited afterwards
        // through the ordinary Chart property panel.
        std::string real_kind = kind;
        std::string upgrade;
        for (const report_element_alias &a : report->element_aliases)
        {
            if (a.tag == kind)
            {
                real_kind = a.as_kind;
                upgrade = a.tag;
                break;
            }
        }
        std::string new_path;
        std::string error;
        if (!scheda::model_add_item(report->model, parent_path, real_kind,
                                    new_path, error, upgrade))
        {
            report->last_error = error;
            return nullptr;
        }
        report->rendered = false;
        report->model_dirty = true;
        report->path_cache = std::move(new_path);
        return report->path_cache.c_str();
    }
    catch (...)
    {
        report->last_error = "unknown error adding item";
        return nullptr;
    }
}

int sc_model_set_prop(sc_report_t report, const char *path, const char *name,
                        const char *value)
{
    if (report == nullptr || path == nullptr || name == nullptr ||
        value == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        std::string error;
        if (!scheda::model_set_prop(report->model, path, name, value, error))
        {
            report->last_error = error;
            return SC_ERR_INVALID_ARG;
        }
        report->rendered = false;
        report->model_dirty = true;
        return SC_OK;
    }
    catch (...)
    {
        report->last_error = "unknown error setting property";
        return SC_ERR_NOMEM;
    }
}

int sc_model_set_geometry(sc_report_t report, const char *path, double x,
                            double y, double w, double h)
{
    if (report == nullptr || path == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        std::string error;
        if (!scheda::model_set_geometry(report->model, path,
                                        scheda::rect{x, y, w, h}, error))
        {
            report->last_error = error;
            return SC_ERR_INVALID_ARG;
        }
        report->rendered = false;
        report->model_dirty = true;
        return SC_OK;
    }
    catch (...)
    {
        report->last_error = "unknown error setting geometry";
        return SC_ERR_NOMEM;
    }
}

int sc_model_align_items(sc_report_t report, const char *const *paths,
                            size_t count, const char *mode)
{
    if (report == nullptr || paths == nullptr || mode == nullptr ||
        count == 0)
        return SC_ERR_INVALID_ARG;
    try
    {
        std::vector<std::string> list;
        list.reserve(count);
        for (size_t i = 0; i < count; ++i)
        {
            if (paths[i] == nullptr)
                return SC_ERR_INVALID_ARG;
            list.emplace_back(paths[i]);
        }
        std::string error;
        if (!scheda::model_align_items(report->model, list, mode, error))
        {
            report->last_error = error;
            return SC_ERR_INVALID_ARG;
        }
        report->rendered = false;
        report->model_dirty = true;
        return SC_OK;
    }
    catch (...)
    {
        report->last_error = "unknown error aligning items";
        return SC_ERR_NOMEM;
    }
}

const char *sc_model_duplicate_item(sc_report_t report, const char *path)
{
    if (report == nullptr || path == nullptr)
        return nullptr;
    try
    {
        std::string new_path;
        std::string error;
        if (!scheda::model_duplicate_item(report->model, path, new_path,
                                            error))
        {
            report->last_error = error;
            return nullptr;
        }
        report->rendered = false;
        report->model_dirty = true;
        report->path_cache = std::move(new_path);
        return report->path_cache.c_str();
    }
    catch (...)
    {
        report->last_error = "unknown error duplicating item";
        return nullptr;
    }
}

int sc_model_remove(sc_report_t report, const char *path)
{
    if (report == nullptr || path == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        std::string error;
        if (!scheda::model_remove(report->model, path, error))
        {
            report->last_error = error;
            return SC_ERR_INVALID_ARG;
        }
        report->rendered = false;
        report->model_dirty = true;
        return SC_OK;
    }
    catch (...)
    {
        report->last_error = "unknown error removing object";
        return SC_ERR_NOMEM;
    }
}

int sc_model_move_item(sc_report_t report, const char *path, const char *dir)
{
    if (report == nullptr || path == nullptr || dir == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        std::string error;
        if (!scheda::model_move_item(report->model, path, dir, error))
        {
            report->last_error = error;
            return SC_ERR_INVALID_ARG;
        }
        report->rendered = false;
        report->model_dirty = true;
        return SC_OK;
    }
    catch (...)
    {
        report->last_error = "unknown error reordering item";
        return SC_ERR_NOMEM;
    }
}

int sc_model_move_item_to_band(sc_report_t report, const char *path,
                                const char *band_path, double x, double y)
{
    if (report == nullptr || path == nullptr || band_path == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        std::string error;
        if (!scheda::model_move_item_to_band(report->model, path, band_path,
                                                x, y, error))
        {
            report->last_error = error;
            return SC_ERR_INVALID_ARG;
        }
        report->rendered = false;
        report->model_dirty = true;
        return SC_OK;
    }
    catch (...)
    {
        report->last_error = "unknown error moving item to band";
        return SC_ERR_NOMEM;
    }
}

int sc_model_move_band(sc_report_t report, const char *path, const char *dir)
{
    if (report == nullptr || path == nullptr || dir == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        std::string error;
        if (!scheda::model_move_band(report->model, path, dir, error))
        {
            report->last_error = error;
            return SC_ERR_INVALID_ARG;
        }
        report->rendered = false;
        report->model_dirty = true;
        return SC_OK;
    }
    catch (...)
    {
        report->last_error = "unknown error reordering band";
        return SC_ERR_NOMEM;
    }
}

int sc_model_set_connection(sc_report_t report, const char *json)
{
    if (report == nullptr || json == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        scheda::json_value v;
        std::string error;
        if (!scheda::json_parse(json, v, error))
        {
            report->last_error = error;
            return SC_ERR_PARSE;
        }
        if (!scheda::model_set_connection(report->model, v, error))
        {
            report->last_error = error;
            return SC_ERR_INVALID_ARG;
        }
        report->rendered = false;
        report->model_dirty = true;
        return SC_OK;
    }
    catch (const std::exception &e)
    {
        report->last_error = e.what();
        return SC_ERR_PARSE;
    }
    catch (...)
    {
        report->last_error = "unknown error setting connection";
        return SC_ERR_NOMEM;
    }
}

int sc_model_remove_connection(sc_report_t report, const char *name)
{
    if (report == nullptr || name == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        std::string error;
        if (!scheda::model_remove_connection(report->model, name, error))
        {
            report->last_error = error;
            return SC_ERR_INVALID_ARG;
        }
        report->rendered = false;
        report->model_dirty = true;
        return SC_OK;
    }
    catch (...)
    {
        report->last_error = "unknown error removing connection";
        return SC_ERR_NOMEM;
    }
}

int sc_model_set_query(sc_report_t report, const char *json)
{
    if (report == nullptr || json == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        scheda::json_value v;
        std::string error;
        if (!scheda::json_parse(json, v, error))
        {
            report->last_error = error;
            return SC_ERR_PARSE;
        }
        if (!scheda::model_set_query(report->model, v, error))
        {
            report->last_error = error;
            return SC_ERR_INVALID_ARG;
        }
        report->rendered = false;
        report->model_dirty = true;
        return SC_OK;
    }
    catch (const std::exception &e)
    {
        report->last_error = e.what();
        return SC_ERR_PARSE;
    }
    catch (...)
    {
        report->last_error = "unknown error setting query";
        return SC_ERR_NOMEM;
    }
}

int sc_model_remove_query(sc_report_t report, const char *name)
{
    if (report == nullptr || name == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        std::string error;
        if (!scheda::model_remove_query(report->model, name, error))
        {
            report->last_error = error;
            return SC_ERR_INVALID_ARG;
        }
        report->rendered = false;
        report->model_dirty = true;
        return SC_OK;
    }
    catch (...)
    {
        report->last_error = "unknown error removing query";
        return SC_ERR_NOMEM;
    }
}

int sc_model_set_scripts(sc_report_t report, const char *json)
{
    if (report == nullptr || json == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        scheda::json_value v;
        std::string error;
        if (!scheda::json_parse(json, v, error))
        {
            report->last_error = error;
            return SC_ERR_PARSE;
        }
        if (!scheda::model_set_scripts(report->model, v, error))
        {
            report->last_error = error;
            return SC_ERR_INVALID_ARG;
        }
        report->rendered = false;
        report->model_dirty = true;
        return SC_OK;
    }
    catch (const std::exception &e)
    {
        report->last_error = e.what();
        return SC_ERR_PARSE;
    }
    catch (...)
    {
        report->last_error = "unknown error setting scripts";
        return SC_ERR_NOMEM;
    }
}

int sc_report_set_script_prefix(sc_report_t report, const char *json)
{
    if (report == nullptr || json == nullptr)
        return SC_ERR_INVALID_ARG;
    try
    {
        scheda::json_value v;
        std::string error;
        if (!scheda::json_parse(json, v, error))
        {
            report->last_error = error;
            return SC_ERR_PARSE;
        }
        // Same contract as the whole-list branch of model_set_scripts:
        // a JSON array of script strings replaces the prefix wholesale.
        if (v.type != scheda::json_value::kind::array)
        {
            report->last_error = "script prefix must be a JSON array";
            return SC_ERR_INVALID_ARG;
        }
        std::vector<std::string> scripts;
        scripts.reserve(v.array.size());
        for (const scheda::json_value &e : v.array)
        {
            if (e.type != scheda::json_value::kind::string)
            {
                report->last_error =
                    "script prefix entries must be strings";
                return SC_ERR_INVALID_ARG;
            }
            scripts.push_back(e.string_value);
        }
        report->prefix_scripts = std::move(scripts);
        report->rendered = false;
        return SC_OK;
    }
    catch (const std::exception &e)
    {
        report->last_error = e.what();
        return SC_ERR_PARSE;
    }
    catch (...)
    {
        report->last_error = "unknown error setting script prefix";
        return SC_ERR_NOMEM;
    }
}

} // extern "C"
