//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        reflection.cpp
/// \brief       Implementation of the accessor-based property reflection.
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
#include "core/reflection.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace scheda {

namespace {

bool parse_i64(const string &s, std::int64_t &out)
{
    if (s.empty())
        return false;
    char *end = nullptr;
    const long long v = std::strtoll(s.c_str(), &end, 10);
    if (end == s.c_str())
        return false;
    out = static_cast<std::int64_t>(v);
    return true;
}

bool parse_f64(const string &s, double &out)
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

bool parse_bool(const string &s)
{
    return s == "true" || s == "1" || s == "yes" || s == "on";
}

} // namespace

const prop_def *prop_find(const prop_table &table, const char *name)
{
    for (const prop_def &p : table)
    {
        if (std::strcmp(p.name, name) == 0)
            return &p;
    }
    return nullptr;
}

bool color_from_string(const string &s, color &out)
{
    // Accept "#RGB", "#RRGGBB" and "#RRGGBBAA".
    const char *p = s.c_str();
    if (*p == '#')
        ++p;
    const std::size_t n = std::strlen(p);
    if (n != 6 && n != 8)
        return false;
    for (std::size_t i = 0; i < n; ++i)
    {
        const char c = p[i];
        const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                         (c >= 'A' && c <= 'F');
        if (!hex)
            return false;
    }

    auto nibble = [](char c) -> unsigned {
        if (c >= '0' && c <= '9')
            return static_cast<unsigned>(c - '0');
        if (c >= 'a' && c <= 'f')
            return static_cast<unsigned>(c - 'a') + 10u;
        return static_cast<unsigned>(c - 'A') + 10u;
    };
    auto byte = [&](const char *q) -> std::uint8_t {
        return static_cast<std::uint8_t>((nibble(q[0]) << 4) | nibble(q[1]));
    };

    out.r = byte(p);
    out.g = byte(p + 2);
    out.b = byte(p + 4);
    out.a = n == 8 ? byte(p + 6) : 255;
    return true;
}

string color_to_string(const color &c)
{
    char buf[16];
    if (c.a == 255)
        std::snprintf(buf, sizeof(buf), "#%02X%02X%02X", c.r, c.g, c.b);
    else
        std::snprintf(buf, sizeof(buf), "#%02X%02X%02X%02X", c.r, c.g, c.b,
                      c.a);
    return string(buf);
}

bool prop_set(void *obj, const prop_table &table, const char *name,
              const string &value)
{
    const prop_def *p = prop_find(table, name);
    if (p == nullptr)
        return false;

    switch (p->kind)
    {
    case prop_kind::str:
        *static_cast<string *>(p->ptr(obj)) = value;
        return true;
    case prop_kind::i32:
    {
        std::int64_t v = 0;
        if (!parse_i64(value, v))
            return false;
        *static_cast<std::int32_t *>(p->ptr(obj)) =
            static_cast<std::int32_t>(v);
        return true;
    }
    case prop_kind::i64:
    {
        std::int64_t v = 0;
        if (!parse_i64(value, v))
            return false;
        *static_cast<std::int64_t *>(p->ptr(obj)) = v;
        return true;
    }
    case prop_kind::f64:
    {
        double v = 0.0;
        if (!parse_f64(value, v))
            return false;
        *static_cast<double *>(p->ptr(obj)) = v;
        return true;
    }
    case prop_kind::boolean:
        *static_cast<bool *>(p->ptr(obj)) = parse_bool(value);
        return true;
    case prop_kind::color:
    {
        color c;
        if (!color_from_string(value, c))
            return false;
        *static_cast<color *>(p->ptr(obj)) = c;
        return true;
    }
    case prop_kind::enum_val:
    {
        for (int i = 0; i < p->enum_count; ++i)
        {
            if (value == p->enum_names[i])
            {
                *static_cast<std::int32_t *>(p->ptr(obj)) = i;
                return true;
            }
        }
        std::int64_t v = 0;
        if (!parse_i64(value, v))
            return false;
        *static_cast<std::int32_t *>(p->ptr(obj)) =
            static_cast<std::int32_t>(v);
        return true;
    }
    }
    return false;
}

bool prop_get(const void *obj, const prop_table &table, const char *name,
              string &out)
{
    const prop_def *p = prop_find(table, name);
    if (p == nullptr)
        return false;

    switch (p->kind)
    {
    case prop_kind::str:
        out = *static_cast<const string *>(p->cptr(obj));
        return true;
    case prop_kind::i32:
    {
        const std::int32_t v =
            *static_cast<const std::int32_t *>(p->cptr(obj));
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(v));
        out = buf;
        return true;
    }
    case prop_kind::i64:
    {
        const std::int64_t v =
            *static_cast<const std::int64_t *>(p->cptr(obj));
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(v));
        out = buf;
        return true;
    }
    case prop_kind::f64:
    {
        const double v = *static_cast<const double *>(p->cptr(obj));
        char buf[40];
        std::snprintf(buf, sizeof(buf), "%g", v);
        out = buf;
        return true;
    }
    case prop_kind::boolean:
        out = *static_cast<const bool *>(p->cptr(obj)) ? "true" : "false";
        return true;
    case prop_kind::color:
        out = color_to_string(*static_cast<const color *>(p->cptr(obj)));
        return true;
    case prop_kind::enum_val:
    {
        const std::int32_t v =
            *static_cast<const std::int32_t *>(p->cptr(obj));
        if (v >= 0 && v < p->enum_count)
            out = p->enum_names[v];
        else
        {
            char buf[16];
            std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(v));
            out = buf;
        }
        return true;
    }
    }
    return false;
}

} // namespace scheda
