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
#ifndef SCHEDA_DATA_JSON_HPP_
#define SCHEDA_DATA_JSON_HPP_

#include <map>
#include <string>
#include <vector>

#include "core/types.hpp"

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

} // namespace scheda

#endif /* SCHEDA_DATA_JSON_HPP_ */
