//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        expr_json.cpp
/// \brief       JSON value layer of the expression evaluator.
///
///              The runtime value type, its coercion helpers and the
///              compact JSON serializer / parser shared by the main
///              parser (expr.cpp) and the built-in library
///              (expr_builtins.cpp). Split out of expr.cpp.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-16
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-16 | 0.1.0 | fylu | Split out of expr.cpp (see expr.cpp 0.6.0)
//********************************************************************
#include "core/expr_internal.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace scheda {

namespace {

/// Encode a Unicode code point as UTF-8 (RFC 3629); false when the code
/// point is outside the valid range.
static bool append_utf8(string &s, unsigned cp)
{
    if (cp <= 0x7F)
    {
        s.push_back(static_cast<char>(cp));
        return true;
    }
    if (cp <= 0x7FF)
    {
        s.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        s.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        return true;
    }
    if (cp >= 0xD800 && cp <= 0xDFFF)
        return false; // surrogates must be paired by the caller
    if (cp <= 0xFFFF)
    {
        s.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        s.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        s.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        return true;
    }
    if (cp <= 0x10FFFF)
    {
        s.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        s.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        s.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        s.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        return true;
    }
    return false;
}

} // namespace

namespace expr_detail {

double as_number(const value &v)
{
    if (v.k == value::kind::number)
        return v.num;
    // Arrays and objects read as 0 in numeric contexts (JS coerces them
    // differently, but reporting scripts only ever do arithmetic on
    // numbers and numeric strings).
    if (v.k == value::kind::array || v.k == value::kind::object)
        return 0.0;
    // Strings coerce numerically when they parse as a number (so script
    // variables read back from the map still participate in arithmetic);
    // anything else is 0.
    if (v.str.empty())
        return 0.0;
    char *end = nullptr;
    const double d = std::strtod(v.str.c_str(), &end);
    return end == v.str.c_str() ? 0.0 : d;
}

/// True when the value reads as a full number (a number literal or a
/// string that parses completely, allowing trailing whitespace).
bool parseable_number(const value &v, double &d)
{
    if (v.k == value::kind::number)
    {
        d = v.num;
        return true;
    }
    if (v.str.empty())
        return false;
    char *end = nullptr;
    d = std::strtod(v.str.c_str(), &end);
    if (end == v.str.c_str())
        return false;
    while (*end == ' ' || *end == '\t')
        ++end;
    return *end == '\0';
}

bool truthy(const value &v)
{
    if (v.k == value::kind::number)
        return v.num != 0.0;
    if (v.k == value::kind::array || v.k == value::kind::object)
        return true; // containers are always truthy, like JS
    return !v.str.empty();
}

/// Format a double without trailing zeros or scientific notation.
string fmt_num(double v)
{
    if (std::isnan(v))
        return "NaN";
    if (std::isinf(v))
        return v > 0.0 ? "Inf" : "-Inf";

    char buf[64];
    const int n = std::snprintf(buf, sizeof(buf), "%.6f", v);
    string s;
    if (n < 0 || n >= static_cast<int>(sizeof(buf)))
    {
        // %.6f of a huge magnitude overflows the fixed buffer: widen it
        // instead of silently truncating the number.
        std::vector<char> big(n > 0 ? static_cast<std::size_t>(n) + 1 : 512);
        std::snprintf(big.data(), big.size(), "%.6f", v);
        s.assign(big.data());
    }
    else
        s.assign(buf);
    if (s.find('.') != string::npos)
    {
        while (!s.empty() && s.back() == '0')
            s.pop_back();
        if (!s.empty() && s.back() == '.')
            s.pop_back();
    }
    return s;
}

/// Escape a string for compact JSON output.
string json_escape(const string &s)
{
    string o;
    o.reserve(s.size() + 2);
    for (const char c : s)
    {
        switch (c)
        {
        case '"':
            o += "\\\"";
            break;
        case '\\':
            o += "\\\\";
            break;
        case '\n':
            o += "\\n";
            break;
        case '\r':
            o += "\\r";
            break;
        case '\t':
            o += "\\t";
            break;
        default:
            if (static_cast<unsigned char>(c) < 0x20)
            {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x",
                              static_cast<unsigned char>(c));
                o += buf;
            }
            else
                o.push_back(c);
        }
    }
    return o;
}

/// Serialize a value as compact JSON. Arrays/objects are stored into the
/// variable map in this form, which keeps the map<string, string> ABI and
/// lets later scripts (or humans) read the data back. Depth-capped against
/// self-referential containers (`a[0] = a`).
string value_to_json(const value &v, int depth)
{
    if (depth > 16)
        return "\"<cycle>\"";
    switch (v.k)
    {
    case value::kind::number:
        return fmt_num(v.num);
    case value::kind::string:
        return "\"" + json_escape(v.str) + "\"";
    case value::kind::array:
    {
        string o = "[";
        if (v.arr != nullptr)
            for (std::size_t j = 0; j < v.arr->size(); ++j)
            {
                if (j)
                    o.push_back(',');
                o += value_to_json((*v.arr)[j], depth + 1);
            }
        o.push_back(']');
        return o;
    }
    default:
    {
        string o = "{";
        if (v.obj != nullptr)
        {
            bool first = true;
            for (const auto &kv : *v.obj)
            {
                if (!first)
                    o.push_back(',');
                first = false;
                o += "\"" + json_escape(kv.first) + "\":";
                o += value_to_json(kv.second, depth + 1);
            }
        }
        o.push_back('}');
        return o;
    }
    }
}

/// Parse a JSON value at `p` (objects, arrays, strings, numbers,
/// true/false/null — null and missing become an empty string). Used to
/// revive arrays/objects stored as JSON text in the variable map; a failed
/// parse leaves `err` set and `out` untouched.
bool json_parse_value(const string &t, std::size_t &p, value &out,
                      string &err, int depth)
{
    auto ws = [&]() {
        while (p < t.size() && (t[p] == ' ' || t[p] == '\t' || t[p] == '\n' ||
                                t[p] == '\r'))
            ++p;
    };
    ws();
    if (depth > 32 || p >= t.size())
    {
        err = "invalid JSON";
        return false;
    }
    const char c = t[p];
    if (c == '"')
    {
        ++p;
        string s;
        while (p < t.size() && t[p] != '"')
        {
            if (t[p] == '\\' && p + 1 < t.size())
            {
                ++p;
                const char e = t[p++];
                if (e == 'n')
                    s.push_back('\n');
                else if (e == 't')
                    s.push_back('\t');
                else if (e == 'r')
                    s.push_back('\r');
                else if (e == 'u')
                {
                    if (p + 4 > t.size())
                    {
                        err = "invalid \\u escape in JSON string";
                        return false;
                    }
                    unsigned u = 0;
                    bool hex_ok = true;
                    for (int i = 0; i < 4; ++i)
                    {
                        const char h = t[p + i];
                        u <<= 4;
                        if (h >= '0' && h <= '9')
                            u |= static_cast<unsigned>(h - '0');
                        else if (h >= 'a' && h <= 'f')
                            u |= static_cast<unsigned>(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F')
                            u |= static_cast<unsigned>(h - 'A' + 10);
                        else
                            hex_ok = false;
                    }
                    p += 4;
                    if (!hex_ok)
                    {
                        err = "invalid \\u escape in JSON string";
                        return false;
                    }
                    // \uD800-\uDBFF must be followed by \uDC00-\uDFFF.
                    if (u >= 0xD800 && u <= 0xDBFF)
                    {
                        if (p + 6 > t.size() || t[p] != '\\' || t[p + 1] != 'u')
                        {
                            err = "unpaired surrogate in JSON string";
                            return false;
                        }
                        unsigned lo = 0;
                        bool lo_ok = true;
                        for (int i = 0; i < 4; ++i)
                        {
                            const char h = t[p + 2 + i];
                            lo <<= 4;
                            if (h >= '0' && h <= '9')
                                lo |= static_cast<unsigned>(h - '0');
                            else if (h >= 'a' && h <= 'f')
                                lo |= static_cast<unsigned>(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F')
                                lo |= static_cast<unsigned>(h - 'A' + 10);
                            else
                                lo_ok = false;
                        }
                        if (!lo_ok || lo < 0xDC00 || lo > 0xDFFF)
                        {
                            err = "unpaired surrogate in JSON string";
                            return false;
                        }
                        p += 6;
                        u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    else if (u >= 0xDC00 && u <= 0xDFFF)
                    {
                        err = "unpaired surrogate in JSON string";
                        return false;
                    }
                    if (!append_utf8(s, u))
                    {
                        err = "invalid code point in JSON string";
                        return false;
                    }
                }
                else
                    s.push_back(e);
            }
            else
                s.push_back(t[p++]);
        }
        if (p >= t.size())
        {
            err = "unterminated JSON string";
            return false;
        }
        ++p; // closing quote
        out = value{value::kind::string, 0.0, std::move(s)};
        return true;
    }
    if (c == '[')
    {
        ++p;
        auto a = std::make_shared<std::vector<value>>();
        ws();
        if (p < t.size() && t[p] == ']')
        {
            ++p;
            out = value{value::kind::array, 0.0, string(), a, nullptr};
            return true;
        }
        for (;;)
        {
            value el;
            if (!json_parse_value(t, p, el, err, depth + 1))
                return false;
            a->push_back(std::move(el));
            ws();
            if (p < t.size() && t[p] == ',')
            {
                ++p;
                continue;
            }
            if (p < t.size() && t[p] == ']')
            {
                ++p;
                break;
            }
            err = "expected ',' or ']' in JSON array";
            return false;
        }
        out = value{value::kind::array, 0.0, string(), a, nullptr};
        return true;
    }
    if (c == '{')
    {
        ++p;
        auto m = std::make_shared<std::map<string, value>>();
        ws();
        if (p < t.size() && t[p] == '}')
        {
            ++p;
            out = value{value::kind::object, 0.0, string(), nullptr, m};
            return true;
        }
        for (;;)
        {
            value key;
            if (!json_parse_value(t, p, key, err, depth + 1) ||
                key.k != value::kind::string)
            {
                if (err.empty())
                    err = "expected string key in JSON object";
                return false;
            }
            ws();
            if (p >= t.size() || t[p] != ':')
            {
                err = "expected ':' in JSON object";
                return false;
            }
            ++p;
            value el;
            if (!json_parse_value(t, p, el, err, depth + 1))
                return false;
            (*m)[key.str] = std::move(el);
            ws();
            if (p < t.size() && t[p] == ',')
            {
                ++p;
                continue;
            }
            if (p < t.size() && t[p] == '}')
            {
                ++p;
                break;
            }
            err = "expected ',' or '}' in JSON object";
            return false;
        }
        out = value{value::kind::object, 0.0, string(), nullptr, m};
        return true;
    }
    if (c == '-' || (c >= '0' && c <= '9'))
    {
        char *end = nullptr;
        const double d = std::strtod(t.c_str() + p, &end);
        if (end == t.c_str() + p)
        {
            err = "invalid JSON number";
            return false;
        }
        p = static_cast<std::size_t>(end - t.c_str());
        out = value{value::kind::number, d, string()};
        return true;
    }
    if (t.compare(p, 4, "true") == 0)
    {
        p += 4;
        out = value{value::kind::number, 1.0, string()};
        return true;
    }
    if (t.compare(p, 5, "false") == 0)
    {
        p += 5;
        out = value{value::kind::number, 0.0, string()};
        return true;
    }
    if (t.compare(p, 4, "null") == 0)
    {
        p += 4;
        out = value{value::kind::string, 0.0, string()};
        return true;
    }
    err = "invalid JSON";
    return false;
}

string value_to_string(const value &v)
{
    if (v.k == value::kind::array || v.k == value::kind::object)
        return value_to_json(v, 0);
    return v.k == value::kind::number ? fmt_num(v.num) : v.str;
}

} // namespace expr_detail

} // namespace scheda
