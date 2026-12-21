//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        api_util.cpp
/// \brief       JSON helpers shared by the designer handlers.
///
/// \version     v0.1.1
/// \author      fylu
/// \date        2026-12-13
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-13 | 0.1.0 | fylu | Split from main.cpp (designer server refactor)
/// 2026-12-18 | 0.1.1 | fylu | File + base64 helpers moved to common
///                           (plat/plat_util.hpp, util/base64.hpp)
//********************************************************************
#include "designer/api_util.hpp"

#include <cstdio>

namespace scheda_designer {

std::string json_escape(const std::string &s)
{
    std::string out;
    out.reserve(s.size() + 16);
    for (unsigned char c : s)
    {
        switch (c)
        {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (c < 0x20)
            {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                out += buf;
            }
            else
            {
                out += static_cast<char>(c);
            }
            break;
        }
    }
    return out;
}

std::string json_error(const std::string &message)
{
    return "{\"ok\":false,\"error\":\"" + json_escape(message) + "\"}";
}

bool parse_body(const std::string &body, scheda::json_value &root,
                std::string &error)
{
    if (!scheda::json_parse(body, root, error))
        return false;
    if (root.type != scheda::json_value::kind::object)
    {
        error = "request must be a JSON object";
        return false;
    }
    return true;
}

const std::string *str_field(const scheda::json_value &root, const char *name)
{
    const scheda::json_value *v = root.find(name);
    return (v != nullptr && v->type == scheda::json_value::kind::string)
               ? &v->string_value
               : nullptr;
}

double num_field(const scheda::json_value &root, const char *name,
                 double fallback)
{
    const scheda::json_value *v = root.find(name);
    return (v != nullptr && v->type == scheda::json_value::kind::number)
               ? v->number
               : fallback;
}

} // namespace scheda_designer
