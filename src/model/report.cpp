//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        report.cpp
/// \brief       Report object model: band names and reflection tables.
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
#include "model/report.hpp"

#include "data/json.hpp"

#include <cstring>

namespace scheda
{

const char *band_type_name(band_type t)
{
    switch (t)
    {
    case band_type::page_header:
        return "PageHeader";
    case band_type::report_header:
        return "ReportHeader";
    case band_type::data_header:
        return "DataHeader";
    case band_type::group_header:
        return "GroupHeader";
    case band_type::data:
        return "Data";
    case band_type::sub_detail_header:
        return "SubDetailHeader";
    case band_type::sub_detail_band:
        return "SubDetailBand";
    case band_type::sub_detail_footer:
        return "SubDetailFooter";
    case band_type::group_footer:
        return "GroupFooter";
    case band_type::data_footer:
        return "DataFooter";
    case band_type::report_footer:
        return "ReportFooter";
    case band_type::tear_off_band:
        return "TearOffBand";
    case band_type::page_footer:
        return "PageFooter";
    }
    return "Unknown";
}

bool band_type_from_name(const string &name, band_type &out)
{
    for (int i = 0; i <= static_cast<int>(band_type::page_footer); ++i)
    {
        const band_type t = static_cast<band_type>(i);
        if (name == band_type_name(t))
        {
            out = t;
            return true;
        }
    }
    return false;
}

const char *shape_type_name(shape_type t)
{
    switch (t)
    {
    case shape_type::horizontal_line:
        return "horizontalLine";
    case shape_type::vertical_line:
        return "verticalLine";
    case shape_type::ellipse:
        return "ellipse";
    case shape_type::rectangle:
        return "rectangle";
    }
    return "rectangle";
}

bool shape_type_from_name(const string &name, shape_type &out)
{
    for (int i = 0; i <= static_cast<int>(shape_type::rectangle); ++i)
    {
        const shape_type t = static_cast<shape_type>(i);
        if (name == shape_type_name(t))
        {
            out = t;
            return true;
        }
    }
    return false;
}

const char *chart_type_name(chart_type t)
{
    switch (t)
    {
    case chart_type::bar:
        return "bar";
    case chart_type::line:
        return "line";
    case chart_type::pie:
        return "pie";
    case chart_type::stacked_bar:
        return "stacked_bar";
    case chart_type::horizontal_bar:
        return "horizontal_bar";
    case chart_type::scatter:
        return "scatter";
    }
    return "bar";
}

bool chart_type_from_name(const string &name, chart_type &out)
{
    for (int i = 0; i <= static_cast<int>(chart_type::scatter); ++i)
    {
        const chart_type t = static_cast<chart_type>(i);
        if (name == chart_type_name(t))
        {
            out = t;
            return true;
        }
    }
    return false;
}

namespace
{

    struct symbology_entry
    {
        const char *name;
        int value;
    };

    /// Curated subset of Zint symbologies with friendly names. Integer ids outside
    /// this table still round-trip (they are written back as a number).
    const symbology_entry k_symbologies[] = {
        {"code11", 1},
        {"itf", 3},
        {"code39", 8},
        {"ean13", 13},
        {"codabar", 18},
        {"code128", 20},
        {"code93", 25},
        {"telepen", 32},
        {"upca", 34},
        {"upce", 37},
        {"msi", 47},
        {"pdf417", 55},
        {"qrcode", 58},
        {"code128b", 60},
        {"datamatrix", 71},
    };

} // namespace

const char *barcode_symbology_name(int symbology)
{
    for (const symbology_entry &e : k_symbologies)
    {
        if (e.value == symbology)
            return e.name;
    }
    return nullptr;
}

bool barcode_symbology_from_name(const string &name, int &out)
{
    for (const symbology_entry &e : k_symbologies)
    {
        if (name == e.name)
        {
            out = e.value;
            return true;
        }
    }
    return false;
}

const char *const halign_names[] = {"left", "hcenter", "right", "justify"};
const char *const valign_names[] = {"top", "vcenter", "bottom"};

const prop_table &text_item::props() const
{
    static const prop_table table = {
        make_prop("name", prop_kind::str, &item::name),
        make_prop("visible", prop_kind::boolean, &item::visible),
        make_prop("anchorRight", prop_kind::boolean, &item::anchor_right),
        make_prop("anchorBottom", prop_kind::boolean, &item::anchor_bottom),
        make_prop("printWhen", prop_kind::str, &item::print_when),
        make_prop("borders", prop_kind::i32, &item::borders),
        make_prop("borderColor", prop_kind::color, &item::border_color),
        make_prop("borderLineSize", prop_kind::f64, &item::border_line_size),
        make_prop("borderStyle", prop_kind::i32, &item::border_style),
        make_prop("backgroundColor", prop_kind::color,
                    &item::background_color),
        make_prop("backgroundMode", prop_kind::i32, &item::background_mode),
        make_prop("opacity", prop_kind::i32, &item::opacity),
        make_prop("highlight", prop_kind::str, &item::highlight),
        make_prop("content", prop_kind::str, &text_item::content),
        make_prop("foreground", prop_kind::color, &text_item::foreground),
        make_enum_prop("halign", &text_item::halign, halign_names, 4),
        make_enum_prop("valign", &text_item::valign, valign_names, 3),
        make_prop("angle", prop_kind::f64, &text_item::angle),
        make_prop("allowHtml", prop_kind::boolean, &text_item::allow_html),
        make_prop("format", prop_kind::str, &text_item::format),
        make_prop("link", prop_kind::str, &item::link),
        make_prop("drill", prop_kind::str, &item::drill),
    };
    return table;
}

const prop_table &shape_item::props() const
{
    static const prop_table table = {
        make_prop("name", prop_kind::str, &item::name),
        make_prop("visible", prop_kind::boolean, &item::visible),
        make_prop("anchorRight", prop_kind::boolean, &item::anchor_right),
        make_prop("anchorBottom", prop_kind::boolean, &item::anchor_bottom),
        make_prop("printWhen", prop_kind::str, &item::print_when),
        make_prop("opacity", prop_kind::i32, &item::opacity),
        make_prop("strokeColor", prop_kind::color, &shape_item::stroke_color),
        make_prop("strokeWidth", prop_kind::f64, &shape_item::stroke_width),
        make_prop("strokeStyle", prop_kind::i32, &shape_item::stroke_style),
        make_prop("fillColor", prop_kind::color, &shape_item::fill_color),
        make_prop("filled", prop_kind::boolean, &shape_item::filled),
        make_prop("cornerRadius", prop_kind::i32, &shape_item::corner_radius),
        make_prop("drill", prop_kind::str, &item::drill),
    };
    return table;
}

const prop_table &image_item::props() const
{
    static const prop_table table = {
        make_prop("name", prop_kind::str, &item::name),
        make_prop("visible", prop_kind::boolean, &item::visible),
        make_prop("anchorRight", prop_kind::boolean, &item::anchor_right),
        make_prop("anchorBottom", prop_kind::boolean, &item::anchor_bottom),
        make_prop("borders", prop_kind::i32, &item::borders),
        make_prop("borderColor", prop_kind::color, &item::border_color),
        make_prop("borderLineSize", prop_kind::f64, &item::border_line_size),
        make_prop("borderStyle", prop_kind::i32, &item::border_style),
        make_prop("backgroundColor", prop_kind::color,
                    &item::background_color),
        make_prop("backgroundMode", prop_kind::i32, &item::background_mode),
        make_prop("opacity", prop_kind::i32, &item::opacity),
        make_prop("printWhen", prop_kind::str, &item::print_when),
        make_prop("source", prop_kind::str, &image_item::source),
        make_prop("scale", prop_kind::boolean, &image_item::scale),
        make_prop("keepAspectRatio", prop_kind::boolean,
                    &image_item::keep_aspect_ratio),
        make_prop("center", prop_kind::boolean, &image_item::center),
        make_prop("link", prop_kind::str, &item::link),
    };
    return table;
}

const prop_table &barcode_item::props() const
{
    static const prop_table table = {
        make_prop("name", prop_kind::str, &item::name),
        make_prop("visible", prop_kind::boolean, &item::visible),
        make_prop("anchorRight", prop_kind::boolean, &item::anchor_right),
        make_prop("anchorBottom", prop_kind::boolean, &item::anchor_bottom),
        make_prop("borders", prop_kind::i32, &item::borders),
        make_prop("borderColor", prop_kind::color, &item::border_color),
        make_prop("borderLineSize", prop_kind::f64, &item::border_line_size),
        make_prop("borderStyle", prop_kind::i32, &item::border_style),
        make_prop("backgroundColor", prop_kind::color,
                    &item::background_color),
        make_prop("backgroundMode", prop_kind::i32, &item::background_mode),
        make_prop("opacity", prop_kind::i32, &item::opacity),
        make_prop("printWhen", prop_kind::str, &item::print_when),
        make_prop("value", prop_kind::str, &barcode_item::value),
        make_prop("symbology", prop_kind::i32, &barcode_item::symbology),
        make_prop("scale", prop_kind::f64, &barcode_item::scale),
        make_prop("showText", prop_kind::boolean, &barcode_item::show_text),
        make_prop("foreground", prop_kind::color, &barcode_item::foreground),
        make_prop("borderWidth", prop_kind::i32, &barcode_item::border_width),
    };
    return table;
}

const prop_table &chart_item::props() const
{
    static const prop_table table = {
        make_prop("name", prop_kind::str, &item::name),
        make_prop("visible", prop_kind::boolean, &item::visible),
        make_prop("anchorRight", prop_kind::boolean, &item::anchor_right),
        make_prop("anchorBottom", prop_kind::boolean, &item::anchor_bottom),
        make_prop("borders", prop_kind::i32, &item::borders),
        make_prop("borderColor", prop_kind::color, &item::border_color),
        make_prop("borderLineSize", prop_kind::f64, &item::border_line_size),
        make_prop("borderStyle", prop_kind::i32, &item::border_style),
        make_prop("backgroundColor", prop_kind::color,
                    &item::background_color),
        make_prop("backgroundMode", prop_kind::i32, &item::background_mode),
        make_prop("opacity", prop_kind::i32, &item::opacity),
        make_prop("printWhen", prop_kind::str, &item::print_when),
        make_prop("title", prop_kind::str, &chart_item::title),
        make_prop("category", prop_kind::str, &chart_item::category),
        make_prop("series", prop_kind::str, &chart_item::series),
        make_prop("value", prop_kind::str, &chart_item::value),
        make_prop("seriesColor", prop_kind::color, &chart_item::series_color),
        make_prop("showLegend", prop_kind::boolean, &chart_item::show_legend),
        make_prop("showLabels", prop_kind::boolean, &chart_item::show_labels),
        make_prop("depth", prop_kind::f64, &chart_item::depth),
        make_prop("drill", prop_kind::str, &item::drill),
    };
    return table;
}

const prop_table &plugin_item::props() const
{
    static const prop_table table = {
        make_prop("name", prop_kind::str, &item::name),
        make_prop("visible", prop_kind::boolean, &item::visible),
        make_prop("anchorRight", prop_kind::boolean, &item::anchor_right),
        make_prop("anchorBottom", prop_kind::boolean, &item::anchor_bottom),
        make_prop("borders", prop_kind::i32, &item::borders),
        make_prop("borderColor", prop_kind::color, &item::border_color),
        make_prop("borderLineSize", prop_kind::f64, &item::border_line_size),
        make_prop("borderStyle", prop_kind::i32, &item::border_style),
        make_prop("backgroundColor", prop_kind::color,
                  &item::background_color),
        make_prop("backgroundMode", prop_kind::i32, &item::background_mode),
        make_prop("opacity", prop_kind::i32, &item::opacity),
        make_prop("printWhen", prop_kind::str, &item::print_when),
        make_prop("tag", prop_kind::str, &plugin_item::tag),
        make_prop("xml", prop_kind::str, &plugin_item::xml),
        make_prop("drill", prop_kind::str, &item::drill),
    };
    return table;
}

const prop_table &band::props() const
{
    static const prop_table table = {
        make_prop("name", prop_kind::str, &item::name),
        make_prop("visible", prop_kind::boolean, &item::visible),
        make_prop("anchorRight", prop_kind::boolean, &item::anchor_right),
        make_prop("anchorBottom", prop_kind::boolean, &item::anchor_bottom),
        make_prop("datasource", prop_kind::str, &band::datasource),
        make_prop("groupKey", prop_kind::str, &band::group_key),
        make_prop("masterField", prop_kind::str, &band::master_field),
        make_prop("detailField", prop_kind::str, &band::detail_field),
        make_prop("autoHeight", prop_kind::boolean, &band::auto_height),
        make_prop("printIfEmpty", prop_kind::boolean, &band::print_if_empty),
        make_prop("keepTogether", prop_kind::boolean, &band::keep_together),
        make_prop("zebra", prop_kind::boolean, &band::zebra),
        make_prop("zebraColor", prop_kind::color, &band::zebra_color),
        make_prop("printWhen", prop_kind::str, &band::print_when),
    };
    return table;
}

const prop_table &subreport_item::props() const
{
    static const prop_table table = {
        make_prop("name", prop_kind::str, &item::name),
        make_prop("visible", prop_kind::boolean, &item::visible),
        make_prop("anchorRight", prop_kind::boolean, &item::anchor_right),
        make_prop("anchorBottom", prop_kind::boolean, &item::anchor_bottom),
        make_prop("borders", prop_kind::i32, &item::borders),
        make_prop("borderColor", prop_kind::color, &item::border_color),
        make_prop("borderLineSize", prop_kind::f64, &item::border_line_size),
        make_prop("borderStyle", prop_kind::i32, &item::border_style),
        make_prop("backgroundColor", prop_kind::color,
                    &item::background_color),
        make_prop("backgroundMode", prop_kind::i32, &item::background_mode),
        make_prop("opacity", prop_kind::i32, &item::opacity),
        make_prop("printWhen", prop_kind::str, &item::print_when),
        make_prop("source", prop_kind::str, &subreport_item::source),
        make_prop("datasource", prop_kind::str, &subreport_item::datasource),
    };
    return table;
}

const prop_table &table_item::props() const
{
    static const prop_table table = {
        make_prop("name", prop_kind::str, &item::name),
        make_prop("visible", prop_kind::boolean, &item::visible),
        make_prop("anchorRight", prop_kind::boolean, &item::anchor_right),
        make_prop("anchorBottom", prop_kind::boolean, &item::anchor_bottom),
        make_prop("borders", prop_kind::i32, &item::borders),
        make_prop("borderColor", prop_kind::color, &item::border_color),
        make_prop("borderLineSize", prop_kind::f64, &item::border_line_size),
        make_prop("borderStyle", prop_kind::i32, &item::border_style),
        make_prop("backgroundColor", prop_kind::color,
                    &item::background_color),
        make_prop("backgroundMode", prop_kind::i32, &item::background_mode),
        make_prop("opacity", prop_kind::i32, &item::opacity),
        make_prop("printWhen", prop_kind::str, &item::print_when),
        make_prop("rowHeight", prop_kind::f64, &table_item::row_height),
        make_prop("zebra", prop_kind::boolean, &table_item::zebra),
        make_prop("zebraColor", prop_kind::color, &table_item::zebra_color),
        make_prop("summaryLabel", prop_kind::str, &table_item::summary_label),
        make_prop("columns", prop_kind::str, &table_item::columns_json),
        make_prop("drill", prop_kind::str, &item::drill),
    };
    return table;
}

const prop_table &cross_tab_item::props() const
{
    static const prop_table table = {
        make_prop("name", prop_kind::str, &item::name),
        make_prop("visible", prop_kind::boolean, &item::visible),
        make_prop("anchorRight", prop_kind::boolean, &item::anchor_right),
        make_prop("anchorBottom", prop_kind::boolean, &item::anchor_bottom),
        make_prop("printWhen", prop_kind::str, &item::print_when),
        make_prop("borders", prop_kind::i32, &item::borders),
        make_prop("borderColor", prop_kind::color, &item::border_color),
        make_prop("borderLineSize", prop_kind::f64, &item::border_line_size),
        make_prop("borderStyle", prop_kind::i32, &item::border_style),
        make_prop("backgroundColor", prop_kind::color,
                    &item::background_color),
        make_prop("backgroundMode", prop_kind::i32, &item::background_mode),
        make_prop("opacity", prop_kind::i32, &item::opacity),
        make_prop("highlight", prop_kind::str, &item::highlight),
        make_prop("rowsField", prop_kind::str, &cross_tab_item::rows_field),
        make_prop("colsField", prop_kind::str, &cross_tab_item::cols_field),
        make_prop("value", prop_kind::str, &cross_tab_item::value),
        make_prop("op", prop_kind::str, &cross_tab_item::op),
        make_prop("showRowTotals", prop_kind::boolean,
                    &cross_tab_item::show_row_totals),
        make_prop("showColTotals", prop_kind::boolean,
                    &cross_tab_item::show_col_totals),
        make_prop("rowHeaderWidth", prop_kind::f64,
                    &cross_tab_item::row_header_width),
        make_prop("colWidth", prop_kind::f64, &cross_tab_item::col_width),
        make_prop("cellHeight", prop_kind::f64, &cross_tab_item::cell_height),
        make_prop("label", prop_kind::str, &cross_tab_item::label),
    };
    return table;
}

bool resolve_style_inheritance(
    std::map<string, std::vector<std::pair<string, string>>> &styles,
    string &error)
{
    // Depth-first merge with cycle detection. The merged list of `name`
    // starts with the base's resolved list (bases first) and appends the
    // style's own attributes, so own values win over inherited ones. The
    // readers keep the base reference as a "basedOn" attribute; it is
    // dropped from the merged result.
    std::map<string, bool> visiting;
    std::map<string, bool> resolved;

    const auto merge = [&](auto &&self, const string &name) -> bool
    {
        if (resolved[name])
            return true;
        if (visiting[name])
        {
            error = "style inheritance cycle at \"" + name + "\"";
            return false;
        }
        visiting[name] = true;

        std::vector<std::pair<string, string>> &attrs = styles[name];
        string base;
        std::vector<std::pair<string, string>> own;
        for (const auto &kv : attrs)
        {
            if (kv.first == "basedOn")
                base = kv.second;
            else
                own.push_back(kv);
        }
        if (!base.empty())
        {
            if (styles.find(base) == styles.end())
            {
                error = "style \"" + name + "\" references unknown base \"" +
                        base + "\"";
                visiting[name] = false;
                return false;
            }
            if (!self(self, base))
            {
                visiting[name] = false;
                return false;
            }
            std::vector<std::pair<string, string>> merged = styles[base];
            for (auto &kv : own)
            {
                // Own attributes replace inherited ones with the same
                // name instead of duplicating the key.
                auto it = std::find_if(
                    merged.begin(), merged.end(),
                    [&](const std::pair<string, string> &p)
                    {
                        return p.first == kv.first;
                    });
                if (it != merged.end())
                    it->second = kv.second;
                else
                    merged.push_back(std::move(kv));
            }
            attrs = std::move(merged);
        }

        visiting[name] = false;
        resolved[name] = true;
        return true;
    };

    // Iterate a snapshot of the keys: merge touches other entries, but
    // std::map iterators stay valid and the key set never changes.
    std::vector<string> keys;
    keys.reserve(styles.size());
    for (const auto &kv : styles)
        keys.push_back(kv.first);
    for (const string &key : keys)
    {
        if (!merge(merge, key))
            return false;
    }
    return true;
}

std::unique_ptr<item> make_default_item(const char *kind)
{
    if (std::strcmp(kind, "Text") == 0)
        return std::make_unique<text_item>();
    if (std::strcmp(kind, "Shape") == 0)
        return std::make_unique<shape_item>();
    if (std::strcmp(kind, "Image") == 0)
        return std::make_unique<image_item>();
    if (std::strcmp(kind, "Chart") == 0)
        return std::make_unique<chart_item>();
    if (std::strcmp(kind, "Barcode") == 0)
        return std::make_unique<barcode_item>();
    if (std::strcmp(kind, "SubReport") == 0)
        return std::make_unique<subreport_item>();
    if (std::strcmp(kind, "Table") == 0)
        return std::make_unique<table_item>();
    if (std::strcmp(kind, "CrossTab") == 0)
        return std::make_unique<cross_tab_item>();
    if (std::strcmp(kind, "Plugin") == 0)
        return std::make_unique<plugin_item>();
    return std::unique_ptr<item>();
}

bool table_parse_columns_json(const string &text,
                                std::vector<table_column> &out, string &error)
{
    json_value root;
    if (!json_parse(text, root, error))
        return false;
    if (!root.is_array())
    {
        error = "columns expects a JSON array of {header, value, width} "
                "objects";
        return false;
    }
    for (const json_value &c : root.array)
    {
        if (c.type != json_value::kind::object)
            continue;
        table_column col;
        const auto hi = c.object.find("header");
        if (hi != c.object.end() && hi->second.type == json_value::kind::string)
            col.header = hi->second.string_value;
        const auto vi = c.object.find("value");
        if (vi != c.object.end() && vi->second.type == json_value::kind::string)
            col.value = vi->second.string_value;
        const auto wi = c.object.find("width");
        if (wi != c.object.end() && wi->second.type == json_value::kind::number)
            col.width = wi->second.number;
        const auto si = c.object.find("summary");
        if (si != c.object.end() && si->second.type == json_value::kind::string)
            col.summary = si->second.string_value;
        out.push_back(std::move(col));
    }
    return true;
}

std::vector<table_column> table_resolved_columns(const table_item &tb)
{
    std::vector<table_column> cols = tb.columns;
    if (!cols.empty() || tb.columns_json.empty())
        return cols;
    string jerr;
    table_parse_columns_json(tb.columns_json, cols, jerr);
    return cols;
}

} // namespace scheda
