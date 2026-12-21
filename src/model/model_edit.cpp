//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        model_edit.cpp
/// \brief       Report model: path-based editing operations.
///
///              Split from report_json.cpp (batch 3): every mutating
///              designer operation — adding bands/items, setting
///              properties/geometry, reordering, moving items across
///              bands, removing, and editing connections/queries. Path
///              parsing/walking come from model_path.cpp (declared in
///              model_internal.hpp); serialisation stays in
///              report_json.cpp.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-13
//********************************************************************
#include "model/report_json.hpp"

#include "model/model_internal.hpp"

#include "core/reflection.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

namespace scheda
{

using namespace model_detail;

namespace
{

/// Recompose the accumulated y offsets of a band list so the serialised
/// geometry stays consistent with the visual stack order.
void reflow(std::vector<std::unique_ptr<band>> &container)
{
    double y = 0;
    for (auto &b : container)
    {
        b->geometry.y = y;
        y += b->geometry.h;
    }
}

} // namespace

bool model_add_band(report_model &m, const string &parent_path,
                    const string &type_name, string &new_path, string &error)
{
    band_type type;
    if (!band_type_from_name(type_name, type))
    {
        error = "unknown band type \"" + type_name + "\"";
        return false;
    }

    if (parent_path == "page")
    {
        auto b = std::make_unique<band>();
        b->type = type;
        const double content_w = m.page_.page_size.w - m.page_.margin_left -
                                    m.page_.margin_right;
        // Stack bands below the existing ones so a fresh design reads
        // top-to-bottom instead of overlapping at y=0.
        double y = 0;
        for (const auto &prev : m.page_.bands)
            y += prev->geometry.h; // heights only: each stored y is already
                                    // the accumulated offset
        b->geometry = rect{0, y, content_w, 40};
        const std::size_t idx = m.page_.bands.size();
        m.page_.bands.push_back(std::move(b));
        new_path = "page.bands[" + std::to_string(idx) + "]";
        return true;
    }

    bool is_page = false;
    item *parent = model_resolve(m, parent_path, &is_page);
    band *pb = dynamic_cast<band *>(parent);
    if (pb == nullptr)
    {
        error = "parent is not a band";
        return false;
    }
    // Mirror the XML reader: nested bands only inside a SubDetailBand.
    if (pb->type != band_type::sub_detail_band)
    {
        error = "nested bands are only allowed inside a SubDetailBand";
        return false;
    }
    auto b = std::make_unique<band>();
    b->type = type;
    // Same stacking invariant as page-level bands: y = prefix sum of the
    // sibling heights, so a fresh design reads top-to-bottom.
    double y = 0;
    for (const auto &prev : pb->bands)
        y += prev->geometry.h;
    b->geometry = rect{0, y, pb->geometry.w, 40};
    const std::size_t idx = pb->bands.size();
    pb->bands.push_back(std::move(b));
    new_path = parent_path + ".bands[" + std::to_string(idx) + "]";
    return true;
}

bool model_add_item(report_model &m, const string &parent_path,
                    const string &kind, string &new_path, string &error,
                    const string &upgrade)
{
    bool is_page = false;
    item *parent = model_resolve(m, parent_path, &is_page);
    band *pb = dynamic_cast<band *>(parent);
    if (pb == nullptr)
    {
        error = "parent is not a band";
        return false;
    }
    std::unique_ptr<item> it = make_item(kind);
    if (it == nullptr)
    {
        error = "unknown item kind \"" + kind + "\"";
        return false;
    }
    it->geometry = rect{0, 0, 200, 24};
    // Alias-created items (designer-placed via a plugin alias) keep the
    // authoring tag so the XML writer and the HTML backend reproduce it.
    it->upgrade = upgrade;
    const std::size_t idx = pb->items.size();
    pb->items.push_back(std::move(it));
    new_path = parent_path + ".items[" + std::to_string(idx) + "]";
    return true;
}

bool model_set_prop(report_model &m, const string &path, const string &name,
                    const string &value, string &error)
{
    if (path == "page")
    {
        double d = 0.0;
        if (name == "name")
        {
            m.name = value;
            return true;
        }
        if (name == "width" || name == "height" || name == "marginLeft" ||
            name == "marginTop" || name == "marginRight" ||
            name == "marginBottom")
        {
            char *end = nullptr;
            d = std::strtod(value.c_str(), &end);
            if (end == value.c_str())
            {
                error = "page property \"" + name + "\" expects a number";
                return false;
            }
            // Reject trailing garbage ("100abc") but allow whitespace,
            // matching parse_number in the data-source layer.
            while (*end == ' ' || *end == '\t' || *end == '\r' ||
                    *end == '\n')
                ++end;
            if (*end != '\0')
            {
                error = "page property \"" + name + "\" expects a number";
                return false;
            }
            if (name == "width")
                m.page_.page_size.w = d;
            else if (name == "height")
                m.page_.page_size.h = d;
            else if (name == "marginLeft")
                m.page_.margin_left = d;
            else if (name == "marginTop")
                m.page_.margin_top = d;
            else if (name == "marginRight")
                m.page_.margin_right = d;
            else
                m.page_.margin_bottom = d;
            return true;
        }
        // Watermark properties edit the first watermark (created on demand).
        // The watermarkText/... names keep working for compatibility with
        // older designer versions; the new names match the <Watermark>
        // element attributes.
        if (name == "watermarkText" || name == "watermarkImage" ||
            name == "watermarkFontSize" || name == "watermarkAngle" ||
            name == "watermarkColor" || name == "watermarkOpacity" ||
            name == "watermarkTile" || name == "watermarkAlign" ||
            name == "watermarkOffsetX" || name == "watermarkOffsetY" ||
            name == "watermarkWidth" || name == "watermarkHeight" ||
            name == "watermarkKeepAspectRatio")
        {
            if (m.page_.watermarks.empty())
                m.page_.watermarks.push_back(watermark());
            watermark &wm = m.page_.watermarks.front();
            if (name == "watermarkText")
            {
                wm.text = value;
                return true;
            }
            if (name == "watermarkImage")
            {
                wm.image = value;
                if (!value.empty())
                    wm.text.clear();
                return true;
            }
            if (name == "watermarkFontSize" || name == "watermarkAngle" ||
                name == "watermarkOffsetX" || name == "watermarkOffsetY" ||
                name == "watermarkWidth" || name == "watermarkHeight")
            {
                char *end = nullptr;
                d = std::strtod(value.c_str(), &end);
                if (end == value.c_str())
                {
                    error = "page property \"" + name + "\" expects a number";
                    return false;
                }
                if (name == "watermarkFontSize")
                    wm.font_size = d;
                else if (name == "watermarkAngle")
                    wm.angle = d;
                else if (name == "watermarkOffsetX")
                    wm.offset_x = d;
                else if (name == "watermarkOffsetY")
                    wm.offset_y = d;
                else if (name == "watermarkWidth")
                    wm.width = d;
                else
                    wm.height = d;
                return true;
            }
            if (name == "watermarkColor")
            {
                color c;
                if (!color_from_string(value, c))
                {
                    error = "watermarkColor expects #RRGGBB";
                    return false;
                }
                wm.mark_color = c;
                return true;
            }
            if (name == "watermarkOpacity")
            {
                char *end = nullptr;
                const long iv = std::strtol(value.c_str(), &end, 10);
                if (end == value.c_str())
                {
                    error = "watermarkOpacity expects an integer";
                    return false;
                }
                wm.opacity = std::max(0, std::min(100, static_cast<int>(iv)));
                return true;
            }
            if (name == "watermarkTile")
            {
                wm.tile = value == "true" || value == "1";
                return true;
            }
            if (name == "watermarkKeepAspectRatio")
            {
                wm.keep_aspect_ratio = value == "true" || value == "1";
                return true;
            }
            // watermarkAlign: canonical name, case-insensitive.
            watermark_align a;
            if (!watermark_align_from_name(value, a))
            {
                error = "watermarkAlign expects a 9-grid name (e.g. "
                        "Center, TopLeft, BottomRight)";
                return false;
            }
            wm.align = a;
            return true;
        }
        error = "unknown page property \"" + name + "\"";
        return false;
    }

    bool is_page = false;
    item *it = model_resolve(m, path, &is_page);
    if (it == nullptr)
    {
        error = "invalid path \"" + path + "\"";
        return false;
    }

    // Composite values kept outside the reflection tables.
    if (name == "fontFamily" || name == "fontSize" || name == "bold" ||
        name == "italic" || name == "underline")
    {
        text_item *t = dynamic_cast<text_item *>(it);
        if (t == nullptr)
        {
            error = "font properties apply to Text items only";
            return false;
        }
        if (name == "fontFamily")
            t->typeface.family = value;
        else if (name == "fontSize")
        {
            char *end = nullptr;
            const double d = std::strtod(value.c_str(), &end);
            if (end == value.c_str())
            {
                error = "fontSize expects a number";
                return false;
            }
            t->typeface.size_pt = d;
        }
        else if (name == "bold")
            t->typeface.bold = (value == "true" || value == "1");
        else if (name == "italic")
            t->typeface.italic = (value == "true" || value == "1");
        else
            t->typeface.underline = (value == "true" || value == "1");
        return true;
    }
    if (name == "shape")
    {
        shape_item *s = dynamic_cast<shape_item *>(it);
        if (s == nullptr)
        {
            error = "shape applies to Shape items only";
            return false;
        }
        shape_type st;
        if (!shape_type_from_name(value, st))
        {
            error = "unknown shape \"" + value + "\"";
            return false;
        }
        s->shape = st;
        return true;
    }
    if (name == "type")
    {
        chart_item *c = dynamic_cast<chart_item *>(it);
        if (c == nullptr)
        {
            error = "type applies to Chart items only";
            return false;
        }
        chart_type ct;
        if (!chart_type_from_name(value, ct))
        {
            error = "unknown chart type \"" + value + "\"";
            return false;
        }
        c->type = ct;
        return true;
    }

    // "columns" carries a JSON array of {header,value,width}: parse it up
    // front so a malformed value leaves no partial state, then mirror the
    // typed column vector after the generic path stores the text.
    const bool is_columns =
        name == "columns" && dynamic_cast<table_item *>(it) != nullptr;
    std::vector<table_column> parsed_cols;
    if (is_columns &&
        !table_parse_columns_json(value, parsed_cols, error))
        return false;

    if (!prop_set(it, it->props(), name.c_str(), value))
    {
        error = "unknown property \"" + name + "\" for " + it->kind();
        return false;
    }
    if (is_columns)
        static_cast<table_item *>(it)->columns = std::move(parsed_cols);
    return true;
}

bool model_set_geometry(report_model &m, const string &path, const rect &g,
                        string &error)
{
    bool is_page = false;
    item *it = model_resolve(m, path, &is_page);
    if (it == nullptr)
    {
        error = "invalid path \"" + path + "\"";
        return false;
    }
    it->geometry = g;

    // Resizing a band invalidates the accumulated y offsets of its siblings:
    // recompose them so the canvas stack keeps matching the serialised model.
    if (dynamic_cast<band *>(it) != nullptr)
    {
        std::vector<path_seg> segs;
        if (split_path(path, segs, error) && !segs.empty() &&
            segs.back().name == "bands")
        {
            if (segs.size() == 1)
            {
                reflow(m.page_.bands);
            }
            else
            {
                std::vector<path_seg> parent_segs(segs.begin(),
                                                    segs.end() - 1);
                item *parent = resolve_segs(m, parent_segs, &is_page);
                band *pb = dynamic_cast<band *>(parent);
                if (pb != nullptr)
                    reflow(pb->bands);
            }
        }
    }
    return true;
}

bool model_align_items(report_model &m, const std::vector<string> &paths,
                        const string &mode, string &error)
{
    static const char *const k_modes[] = {"left", "hcenter", "right",
                                            "top", "vcenter", "bottom",
                                            "hdistribute", "vdistribute"};
    bool known = false;
    for (const char *mm : k_modes)
        if (mode == mm)
            known = true;
    if (!known || paths.empty())
    {
        error = "alignItems needs a non-empty paths array and a valid mode";
        return false;
    }

    // Resolve every path first: a failed alignment must not leave a
    // partially moved group behind.
    std::vector<item *> items;
    items.reserve(paths.size());
    for (const string &p : paths)
    {
        bool is_page = false;
        item *it = model_resolve(m, p, &is_page);
        if (it == nullptr || dynamic_cast<band *>(it) != nullptr)
        {
            error = "alignItems: invalid item path \"" + p + "\"";
            return false;
        }
        items.push_back(it);
    }

    // Union bounding box of the group.
    rect bbox = items.front()->geometry;
    for (const item *it : items)
    {
        bbox.x = std::min(bbox.x, it->geometry.x);
        bbox.y = std::min(bbox.y, it->geometry.y);
        bbox.w = std::max(bbox.right(), it->geometry.right()) - bbox.x;
        bbox.h = std::max(bbox.bottom(), it->geometry.bottom()) - bbox.y;
    }

    for (item *it : items)
    {
        const double w = it->geometry.w;
        const double h = it->geometry.h;
        if (mode == "left")
            it->geometry.x = bbox.x;
        else if (mode == "hcenter")
            it->geometry.x = bbox.x + (bbox.w - w) / 2.0;
        else if (mode == "right")
            it->geometry.x = bbox.right() - w;
        else if (mode == "top")
            it->geometry.y = bbox.y;
        else if (mode == "vcenter")
            it->geometry.y = bbox.y + (bbox.h - h) / 2.0;
        else if (mode == "bottom")
            it->geometry.y = bbox.bottom() - h;
    }

    // Even spacing: keep the two outermost items in place and place the
    // remaining items' centres at equal intervals between them (the
    // conventional designer semantics; the sort key is the item centre).
    if (mode == "hdistribute")
    {
        std::sort(items.begin(), items.end(),
                    [](const item *a, const item *b)
                    {
                        return a->geometry.x + a->geometry.w / 2.0 <
                                b->geometry.x + b->geometry.w / 2.0;
                    });
        if (items.size() > 2)
        {
            const double first_c = items.front()->geometry.x +
                                    items.front()->geometry.w / 2.0;
            const double last_c = items.back()->geometry.x +
                                    items.back()->geometry.w / 2.0;
            const double step =
                (last_c - first_c) / static_cast<double>(items.size() - 1);
            for (size_t i = 1; i + 1 < items.size(); ++i)
            {
                const double c = first_c + step * static_cast<double>(i);
                items[i]->geometry.x = c - items[i]->geometry.w / 2.0;
            }
        }
    }
    else if (mode == "vdistribute")
    {
        std::sort(items.begin(), items.end(),
                    [](const item *a, const item *b)
                    {
                        return a->geometry.y + a->geometry.h / 2.0 <
                                b->geometry.y + b->geometry.h / 2.0;
                    });
        if (items.size() > 2)
        {
            const double first_c = items.front()->geometry.y +
                                    items.front()->geometry.h / 2.0;
            const double last_c = items.back()->geometry.y +
                                    items.back()->geometry.h / 2.0;
            const double step =
                (last_c - first_c) / static_cast<double>(items.size() - 1);
            for (size_t i = 1; i + 1 < items.size(); ++i)
            {
                const double c = first_c + step * static_cast<double>(i);
                items[i]->geometry.y = c - items[i]->geometry.h / 2.0;
            }
        }
    }
    return true;
}

bool model_duplicate_item(report_model &m, const string &path,
                            string &new_path, string &error)
{
    bool is_page = false;
    item *src = model_resolve(m, path, &is_page);
    if (src == nullptr || dynamic_cast<band *>(src) != nullptr)
    {
        error = "duplicateItem: invalid item path \"" + path + "\"";
        return false;
    }

    // JSON round-trip = universal deep copy for every item kind (props,
    // font, shape/type sugar and all).
    json_value v;
    item_to_json(*src, m.styles, v);
    std::unique_ptr<item> copy;
    if (!item_from_json(v, copy, &m.styles, error))
        return false;
    copy->geometry.x += 10.0;
    copy->geometry.y += 10.0;

    // Locate the parent band and insert the copy right after the source.
    const std::size_t dot = path.rfind(".items[");
    if (dot == string::npos)
    {
        error = "duplicateItem: cannot locate the parent band";
        return false;
    }
    bool parent_page = false;
    item *parent = model_resolve(m, path.substr(0, dot), &parent_page);
    band *pb = dynamic_cast<band *>(parent);
    if (pb == nullptr)
    {
        error = "duplicateItem: parent is not a band";
        return false;
    }
    std::size_t at = pb->items.size();
    for (std::size_t i = 0; i < pb->items.size(); ++i)
    {
        if (pb->items[i].get() == src)
        {
            at = i + 1;
            break;
        }
    }
    pb->items.insert(pb->items.begin() + at, std::move(copy));
    new_path = path.substr(0, dot) + ".items[" + std::to_string(at) + "]";
    return true;
}

bool model_move_item(report_model &m, const string &path, const string &dir,
                        string &error)
{
    if (dir != "front" && dir != "back")
    {
        error = "moveItem direction must be \"front\" or \"back\"";
        return false;
    }
    std::vector<path_seg> segs;
    if (!split_path(path, segs, error))
        return false;
    if (segs.empty() || segs.back().name != "items")
    {
        error = "moveItem targets an item path";
        return false;
    }
    std::vector<path_seg> parent_segs(segs.begin(), segs.end() - 1);
    bool is_page = false;
    item *parent = resolve_segs(m, parent_segs, &is_page);
    band *pb = dynamic_cast<band *>(parent);
    if (pb == nullptr)
    {
        error = "invalid path \"" + path + "\"";
        return false;
    }
    const std::size_t idx = segs.back().index;
    if (idx >= pb->items.size())
    {
        error = "invalid path \"" + path + "\"";
        return false;
    }
    auto it = pb->items.begin() + static_cast<std::ptrdiff_t>(idx);
    std::unique_ptr<item> moved = std::move(*it);
    pb->items.erase(it);
    if (dir == "front")
        pb->items.push_back(std::move(moved)); // drawn last = on top
    else
        pb->items.insert(pb->items.begin(), std::move(moved)); // below all
    return true;
}

bool model_move_item_to_band(report_model &m, const string &path,
                                const string &band_path, double x, double y,
                                string &error)
{
    std::vector<path_seg> segs;
    if (!split_path(path, segs, error))
        return false;
    if (segs.empty() || segs.back().name != "items")
    {
        error = "moveItemToBand targets an item path";
        return false;
    }
    std::vector<path_seg> parent_segs(segs.begin(), segs.end() - 1);
    bool is_page = false;
    item *parent = resolve_segs(m, parent_segs, &is_page);
    band *src = dynamic_cast<band *>(parent);
    if (src == nullptr)
    {
        error = "invalid path \"" + path + "\"";
        return false;
    }
    const std::size_t idx = segs.back().index;
    if (idx >= src->items.size())
    {
        error = "invalid path \"" + path + "\"";
        return false;
    }
    band *dst = dynamic_cast<band *>(model_resolve(m, band_path, &is_page));
    if (dst == nullptr)
    {
        error = "invalid band path \"" + band_path + "\"";
        return false;
    }
    // src and dst may be the same band (reparent to itself = reorder to the
    // end); the erase only shifts the vector, the band object stays put.
    auto it = src->items.begin() + static_cast<std::ptrdiff_t>(idx);
    std::unique_ptr<item> moved = std::move(*it);
    src->items.erase(it);
    const double w = moved->geometry.w;
    const double h = moved->geometry.h;
    moved->geometry = rect{x, y, w, h};
    dst->items.push_back(std::move(moved));
    return true;
}

bool model_move_band(report_model &m, const string &path, const string &dir,
                        string &error)
{
    if (dir != "up" && dir != "down")
    {
        error = "moveBand direction must be \"up\" or \"down\"";
        return false;
    }
    std::vector<path_seg> segs;
    if (!split_path(path, segs, error))
        return false;
    if (segs.empty() || segs.back().name != "bands")
    {
        error = "moveBand targets a band path";
        return false;
    }

    // Page-level bands live in page_.bands; nested bands in the parent
    // band's `bands` vector.
    const std::size_t idx = segs.back().index;
    std::vector<std::unique_ptr<band>> *container = nullptr;
    if (segs.size() == 1)
    {
        if (idx >= m.page_.bands.size())
        {
            error = "invalid path \"" + path + "\"";
            return false;
        }
        container = &m.page_.bands;
    }
    else
    {
        std::vector<path_seg> parent_segs(segs.begin(), segs.end() - 1);
        bool is_page = false;
        item *parent = resolve_segs(m, parent_segs, &is_page);
        band *pb = dynamic_cast<band *>(parent);
        if (pb == nullptr || idx >= pb->bands.size())
        {
            error = "invalid path \"" + path + "\"";
            return false;
        }
        container = &pb->bands;
    }

    // The band must have a neighbour in the requested direction.
    const std::ptrdiff_t to =
        dir == "up" ? static_cast<std::ptrdiff_t>(idx) - 1
                    : static_cast<std::ptrdiff_t>(idx) + 1;
    if (to < 0 || to >= static_cast<std::ptrdiff_t>(container->size()))
    {
        error = string("band is already at the ") +
                (dir == "up" ? "top" : "bottom");
        return false;
    }
    std::swap((*container)[idx], (*container)[to]);

    // Recompose the accumulated y offsets so the serialised geometry stays
    // consistent with the visual stack order.
    reflow(*container);
    return true;
}

bool model_remove(report_model &m, const string &path, string &error)
{
    if (path == "page")
    {
        error = "the page cannot be removed";
        return false;
    }
    std::vector<path_seg> segs;
    if (!split_path(path, segs, error))
        return false;
    if (segs.empty())
    {
        error = "nothing to remove";
        return false;
    }

    // Page-level band: the parent container is page_.bands.
    if (segs.size() == 1 && segs[0].name == "bands")
    {
        if (segs[0].index >= m.page_.bands.size())
        {
            error = "invalid path \"" + path + "\"";
            return false;
        }
        m.page_.bands.erase(m.page_.bands.begin() +
                            static_cast<std::ptrdiff_t>(segs[0].index));
        reflow(m.page_.bands);
        return true;
    }

    // Otherwise the parent is the band addressed by all but the last segment.
    std::vector<path_seg> parent_segs(segs.begin(), segs.end() - 1);
    bool is_page = false;
    item *parent = resolve_segs(m, parent_segs, &is_page);
    band *pb = dynamic_cast<band *>(parent);
    if (pb == nullptr)
    {
        error = "invalid path \"" + path + "\"";
        return false;
    }
    const path_seg &last = segs.back();
    if (last.name == "items")
    {
        if (last.index >= pb->items.size())
        {
            error = "invalid path \"" + path + "\"";
            return false;
        }
        pb->items.erase(pb->items.begin() + static_cast<std::ptrdiff_t>(last.index));
        return true;
    }
    if (last.name == "bands")
    {
        if (last.index >= pb->bands.size())
        {
            error = "invalid path \"" + path + "\"";
            return false;
        }
        pb->bands.erase(pb->bands.begin() + static_cast<std::ptrdiff_t>(last.index));
        reflow(pb->bands);
        return true;
    }
    error = "invalid path \"" + path + "\"";
    return false;
}

/* ─── Connections & queries editing ─────────────────────────────── */

bool model_set_connection(report_model &m, const json_value &v, string &error)
{
    if (v.type != json_value::kind::object)
    {
        error = "connection must be a JSON object";
        return false;
    }
    data_connection c;
    const json_value *p = member(v, "name");
    if (p != nullptr && p->type == json_value::kind::string)
        c.name = p->string_value;
    p = member(v, "driver");
    if (p != nullptr && p->type == json_value::kind::string)
        c.driver = p->string_value;
    p = member(v, "path");
    if (p != nullptr && p->type == json_value::kind::string)
        c.path = p->string_value;
    p = member(v, "host");
    if (p != nullptr && p->type == json_value::kind::string)
        c.host = p->string_value;
    p = member(v, "port");
    if (p != nullptr && p->type == json_value::kind::number)
    {
        // double → unsigned is UB for NaN/Inf/negative values: validate.
        const double n = p->number;
        if (std::isfinite(n) && n >= 1.0 && n <= 65535.0)
            c.port = static_cast<unsigned int>(n);
    }
    p = member(v, "user");
    if (p != nullptr && p->type == json_value::kind::string)
        c.user = p->string_value;
    p = member(v, "password");
    if (p != nullptr && p->type == json_value::kind::string)
        c.password = p->string_value;
    p = member(v, "database");
    if (p != nullptr && p->type == json_value::kind::string)
        c.database = p->string_value;
    if (c.name.empty())
    {
        error = "connection needs a non-empty name";
        return false;
    }
    if (c.driver != "sqlite" && c.driver != "mariadb" &&
        c.driver != "mysql" && c.driver != "postgresql")
    {
        error = "connection driver must be sqlite, mariadb, mysql or "
                "postgresql";
        return false;
    }
    m.connections[c.name] = c;
    return true;
}

bool model_remove_connection(report_model &m, const string &name,
                                string &error)
{
    const auto it = m.connections.find(name);
    if (it == m.connections.end())
    {
        error = "unknown connection \"" + name + "\"";
        return false;
    }
    m.connections.erase(it);
    return true;
}

bool model_set_query(report_model &m, const json_value &v, string &error)
{
    if (v.type != json_value::kind::object)
    {
        error = "query must be a JSON object";
        return false;
    }
    data_query q;
    const json_value *p = member(v, "name");
    if (p != nullptr && p->type == json_value::kind::string)
        q.name = p->string_value;
    p = member(v, "connection");
    if (p != nullptr && p->type == json_value::kind::string)
        q.connection = p->string_value;
    p = member(v, "sql");
    if (p != nullptr && p->type == json_value::kind::string)
        q.sql = p->string_value;
    if (q.name.empty())
    {
        error = "query needs a non-empty name";
        return false;
    }
    if (q.connection.empty())
    {
        error = "query needs a connection";
        return false;
    }
    if (q.sql.empty())
    {
        error = "query needs a sql attribute";
        return false;
    }
    m.queries[q.name] = q;
    return true;
}

bool model_remove_query(report_model &m, const string &name, string &error)
{
    const auto it = m.queries.find(name);
    if (it == m.queries.end())
    {
        error = "unknown query \"" + name + "\"";
        return false;
    }
    m.queries.erase(it);
    return true;
}

/* ─── Global scripts editing ───────────────────────────────────── */

bool model_set_scripts(report_model &m, const json_value &v, string &error)
{
    // Whole-list replacement: a JSON array of script strings. This is the
    // designer's bulk form (delete + reorder + edit in one op).
    if (v.type == json_value::kind::array)
    {
        std::vector<string> scripts;
        scripts.reserve(v.array.size());
        for (const json_value &e : v.array)
        {
            if (e.type != json_value::kind::string)
            {
                error = "scripts list entries must be strings";
                return false;
            }
            scripts.push_back(e.string_value);
        }
        m.scripts = std::move(scripts);
        return true;
    }
    // Single-script edit: {"index": n, "text": "..."} with a 1-based
    // index; index == size+1 appends a new block.
    if (v.type == json_value::kind::object)
    {
        const json_value *p = member(v, "index");
        const json_value *t = member(v, "text");
        if (p == nullptr || p->type != json_value::kind::number ||
            t == nullptr || t->type != json_value::kind::string)
        {
            error = "setScripts needs an array of strings or {index, text}";
            return false;
        }
        // double → long long is UB for NaN/Inf/out-of-range values:
        // reject before casting.
        if (!std::isfinite(p->number) || p->number > 9.0e18 ||
            p->number < 1.0)
        {
            error = "script index out of range";
            return false;
        }
        const long long idx = static_cast<long long>(p->number);
        if (idx < 1 || idx > static_cast<long long>(m.scripts.size()) + 1)
        {
            error = "script index out of range";
            return false;
        }
        if (idx == static_cast<long long>(m.scripts.size()) + 1)
            m.scripts.push_back(t->string_value);
        else
            m.scripts[static_cast<std::size_t>(idx - 1)] = t->string_value;
        return true;
    }
    error = "setScripts needs an array of strings or {index, text}";
    return false;
}

} // namespace scheda
