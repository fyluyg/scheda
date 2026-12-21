//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        model_path.cpp
/// \brief       Report model: path parsing and resolution.
///
///              Split from report_json.cpp (batch 3): everything that
///              turns a designer path ("page.bands[0].items[2]") into a
///              model pointer — path splitting, segment walking, item
///              creation by kind name — plus the public model_resolve.
///              Serialisation stays in report_json.cpp; the edit
///              operations that consume these helpers live in
///              model_edit.cpp. Shared declarations: model_internal.hpp.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-13
//********************************************************************
#include "model/report_json.hpp"

#include "model/model_internal.hpp"

#include <cstdlib>
#include <memory>
#include <vector>

namespace scheda
{
namespace model_detail
{

bool split_path(const string &path, std::vector<path_seg> &out, string &error)
{
    out.clear();
    if (path == "page")
        return true;
    if (path.rfind("page.", 0) != 0)
    {
        error = "path must start with \"page\"";
        return false;
    }
    std::size_t pos = 5;
    while (pos < path.size())
    {
        const std::size_t bracket = path.find('[', pos);
        if (bracket == string::npos)
        {
            error = "path segment is missing [index]";
            return false;
        }
        path_seg seg;
        seg.name = path.substr(pos, bracket - pos);
        const std::size_t close = path.find(']', bracket);
        if (close == string::npos)
        {
            error = "path segment is missing ']'";
            return false;
        }
        seg.index = static_cast<std::size_t>(
            std::strtoul(path.c_str() + bracket + 1, nullptr, 10));
        out.push_back(seg);
        pos = close + 1;
        if (pos < path.size())
        {
            if (path[pos] != '.')
            {
                error = "path segments must be separated by '.'";
                return false;
            }
            ++pos;
        }
    }
    if (!out.empty() && out[0].name != "bands")
    {
        error = "first path segment must be bands[i]";
        return false;
    }
    return true;
}

/// Walk the segments to the addressed item. "page" (no segments) sets
/// *is_page and returns nullptr.
item *resolve_segs(report_model &m, const std::vector<path_seg> &segs,
                    bool *is_page)
{
    *is_page = false;
    if (segs.empty())
    {
        *is_page = true;
        return nullptr;
    }
    if (segs[0].index >= m.page_.bands.size())
        return nullptr;
    band *current = m.page_.bands[segs[0].index].get();
    item *target = current;
    for (std::size_t i = 1; i < segs.size(); ++i)
    {
        if (current == nullptr)
            return nullptr;
        if (segs[i].name == "items")
        {
            if (segs[i].index >= current->items.size())
                return nullptr;
            target = current->items[segs[i].index].get();
            current = dynamic_cast<band *>(target);
        }
        else if (segs[i].name == "bands")
        {
            if (segs[i].index >= current->bands.size())
                return nullptr;
            band *nb = current->bands[segs[i].index].get();
            target = nb;
            current = nb;
        }
        else
        {
            return nullptr;
        }
    }
    return target;
}

/// Create an item from a kind name; nullptr on unknown kind.
std::unique_ptr<item> make_item(const string &kind)
{
    if (kind == "Text")
        return std::make_unique<text_item>();
    if (kind == "Shape")
        return std::make_unique<shape_item>();
    if (kind == "Image")
        return std::make_unique<image_item>();
    if (kind == "Chart")
        return std::make_unique<chart_item>();
    if (kind == "Barcode")
        return std::make_unique<barcode_item>();
    if (kind == "SubReport")
        return std::make_unique<subreport_item>();
    if (kind == "Table")
        return std::make_unique<table_item>();
    if (kind == "Plugin")
        return std::make_unique<plugin_item>();
    return nullptr;
}

} // namespace model_detail

item *model_resolve(report_model &m, const string &path, bool *is_page)
{
    using namespace model_detail;
    std::vector<path_seg> segs;
    string error;
    if (!split_path(path, segs, error))
        return nullptr;
    return resolve_segs(m, segs, is_page);
}

} // namespace scheda
