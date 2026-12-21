//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        model_internal.hpp
/// \brief       Report model: shared internal declarations.
///
///              Split from report_json.cpp (batch 3). Carries the helpers
///              the three split halves share: the path segment type and
///              path parsing/walking (model_path.cpp), item creation by
///              kind name (model_path.cpp) and the JSON object member
///              lookup (report_json.cpp). The edit operations themselves
///              live in model_edit.cpp.
///
///              This header is private to the model implementation; the
///              public surface remains model/report_json.hpp.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-13
//********************************************************************
#ifndef SCHEDA_MODEL_MODEL_INTERNAL_HPP_
#define SCHEDA_MODEL_MODEL_INTERNAL_HPP_

#include <cstddef>
#include <memory>
#include <vector>

#include "data/json.hpp"
#include "model/report.hpp"

namespace scheda
{
namespace model_detail
{

/// One path segment: container name + index, e.g. {"bands", 0}.
struct path_seg
{
    string name;
    std::size_t index = 0;
};

/// Split "page.bands[0].items[2]" into segments. "page" yields none.
bool split_path(const string &path, std::vector<path_seg> &out, string &error);

/// Walk the segments to the addressed item. "page" (no segments) sets
/// *is_page and returns nullptr.
item *resolve_segs(report_model &m, const std::vector<path_seg> &segs,
                    bool *is_page);

/// Create an item from a kind name; nullptr on unknown kind.
std::unique_ptr<item> make_item(const string &kind);

/// Object member lookup (nullptr when absent or not an object).
const json_value *member(const json_value &v, const char *name);

} // namespace model_detail
} // namespace scheda

#endif /* SCHEDA_MODEL_MODEL_INTERNAL_HPP_ */
