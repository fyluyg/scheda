//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        json.hpp
/// \brief       Minimal, dependency-free JSON parser.
///
///              scheda keeps its first milestone self-contained, so JSON
///              data sources use a small recursive-descent parser instead
///              of a third-party library. It covers the standard JSON
///              grammar (RFC 8259): objects, arrays, strings with
///              escapes, numbers, booleans and null.
///
/// \version     v0.1.1
/// \author      fylu
/// \date        2026-12-12
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-12 | 0.1.0 | fylu | Initial version
/// 2026-12-21 | 0.1.1 | fylu | json_row_source lifted from the C ABI's
///                           private adapter (bindings/c_api_data.cpp)
///                           so C++ hosts can bind JSON files directly
//********************************************************************
#ifndef SCHEDA_DATA_JSON_HPP_
#define SCHEDA_DATA_JSON_HPP_

#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "core/types.hpp"
#include "layout/layout.hpp"

namespace scheda
{

/// A parsed JSON value (DOM tree, value semantics).
struct json_value
{
    enum class kind
    {
        null,
        boolean,
        number,
        string,
        array,
        object
    };

    kind type = kind::null;
    bool boolean = false;
    double number = 0.0;
    string string_value;
    std::vector<json_value> array;
    std::map<string, json_value> object;

    // Explicit defaulted special members. The noexcept move is what
    // matters for performance: without it std::vector<json_value> growth
    // falls back to the copy constructor and deep-copies every member
    // map (a 10k-row feed spends ~9% of its time there).
    json_value() = default;
    json_value(const json_value &) = default;
    json_value &operator=(const json_value &) = default;
    json_value(json_value &&) noexcept = default;
    json_value &operator=(json_value &&) noexcept = default;

    bool is_null() const { return type == kind::null; }
    bool is_array() const { return type == kind::array; }
    bool is_object() const { return type == kind::object; }

    /// Look up an object member; nullptr when absent or not an object.
    const json_value *find(const string &key) const;
};

/// Parse a UTF-8 JSON document into a value tree.
/// \return true on success; on failure `error` carries a description.
bool json_parse(const string &text, json_value &out, string &error);

/// Serialise a value tree back into a compact JSON document (RFC 8259).
string json_write(const json_value &v);

/// Adapts a parsed JSON array of objects (or a single object) into the
/// layout engine's row_source. Lifted from the C ABI's private adapter
/// (src/bindings/c_api_data.cpp) so C++ hosts can bind JSON files
/// directly through layout_report_multi.
class json_row_source : public row_source
{
public:
    /// Parse `json` text: a top-level array of objects (one record per
    /// element) or a single object (one record).
    bool load(const string &json, string &error)
    {
        json_value root;
        if (!json_parse(json, root, error))
            return false;
        if (root.is_array())
            rows_ = std::move(root.array);
        else if (root.is_object())
            rows_.push_back(std::move(root));
        else
        {
            error = "JSON data source must be an array of objects or a "
                    "single object";
            return false;
        }
        return true;
    }

    bool next() override
    {
        if (index_ + 1 < static_cast<int>(rows_.size()))
        {
            ++index_;
            return true;
        }
        return false;
    }

    void rewind() override { index_ = -1; }

    string value(const string &column) const override
    {
        if (index_ < 0 || index_ >= static_cast<int>(rows_.size()))
            return string();
        const json_value *v = rows_[index_].find(column);
        return v != nullptr ? scalar_to_string(*v) : string();
    }

    std::vector<string> columns() const override
    {
        std::vector<string> names;
        if (rows_.empty() || !rows_.front().is_object())
            return names;
        for (const auto &kv : rows_.front().object)
            names.push_back(kv.first);
        return names;
    }

private:
    std::vector<json_value> rows_;
    int index_ = -1;

    static string scalar_to_string(const json_value &v)
    {
        switch (v.type)
        {
        case json_value::kind::string:
            return v.string_value;
        case json_value::kind::number:
            return format_number(v.number);
        case json_value::kind::boolean:
            return v.boolean ? "true" : "false";
        case json_value::kind::null:
        default:
            return string();
        }
    }

    static string format_number(double d)
    {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.15g", d);
        return string(buf);
    }
};

} // namespace scheda

#endif /* SCHEDA_DATA_JSON_HPP_ */
