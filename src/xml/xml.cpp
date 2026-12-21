//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        xml.cpp
/// \brief       Minimal XML DOM parser implementation.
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
#include "xml/xml.hpp"

#include <cctype>
#include <utility>

namespace scheda::xml
{

namespace
{

void skip_ws(const string &s, std::size_t &i)
{
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i])))
        ++i;
}

/// Append `cp` as UTF-8. `cp` must be a valid, non-surrogate code point.
void append_utf8(string &out, unsigned long cp)
{
    if (cp < 0x80)
        out.push_back(static_cast<char>(cp));
    else if (cp < 0x800)
    {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
    else if (cp < 0x10000)
    {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
    else
    {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

string decode_entities(const string &in)
{
    string out;
    out.reserve(in.size());
    for (std::size_t i = 0; i < in.size();)
    {
        if (in[i] != '&')
        {
            out.push_back(in[i++]);
            continue;
        }
        if (in.compare(i, 5, "&amp;") == 0)
        {
            out.push_back('&');
            i += 5;
        }
        else if (in.compare(i, 4, "&lt;") == 0)
        {
            out.push_back('<');
            i += 4;
        }
        else if (in.compare(i, 4, "&gt;") == 0)
        {
            out.push_back('>');
            i += 4;
        }
        else if (in.compare(i, 6, "&quot;") == 0)
        {
            out.push_back('"');
            i += 6;
        }
        else if (in.compare(i, 6, "&apos;") == 0)
        {
            out.push_back('\'');
            i += 6;
        }
        else if (i + 1 < in.size() && in[i + 1] == '#')
        {
            // Numeric character reference: "&#123;" (decimal) or
            // "&#x1F;" (hexadecimal), terminated by ';'.
            std::size_t j = i + 2;
            int base = 10;
            if (j < in.size() && (in[j] == 'x' || in[j] == 'X'))
            {
                base = 16;
                ++j;
            }
            const std::size_t digits_start = j;
            while (j < in.size())
            {
                const unsigned char c = static_cast<unsigned char>(in[j]);
                if (base == 16 ? std::isxdigit(c) != 0 : std::isdigit(c) != 0)
                    ++j;
                else
                    break;
            }
            // Needs at least one digit and a terminating ';'; anything else
            // is left verbatim.
            if (j > digits_start && j < in.size() && in[j] == ';')
            {
                unsigned long cp = 0;
                bool ok = true;
                for (std::size_t k = digits_start; k < j; ++k)
                {
                    const unsigned char c = static_cast<unsigned char>(in[k]);
                    unsigned d = 255;
                    if (c >= '0' && c <= '9')
                        d = c - '0';
                    else if (c >= 'a' && c <= 'f')
                        d = c - 'a' + 10;
                    else if (c >= 'A' && c <= 'F')
                        d = c - 'A' + 10;
                    if (d >= static_cast<unsigned>(base) ||
                        cp > (0x10FFFFUL - d) /
                                    static_cast<unsigned>(base))
                    {
                        ok = false;
                        break;
                    }
                    cp = cp * static_cast<unsigned>(base) + d;
                }
                // Reject NUL, surrogates and C0 controls other than the
                // three whitespace characters XML allows.
                if (ok && cp != 0 && !(cp >= 0xD800 && cp <= 0xDFFF) &&
                    !(cp < 0x20 && cp != 0x9 && cp != 0xA && cp != 0xD))
                {
                    append_utf8(out, cp);
                    i = j + 1;
                    continue;
                }
            }
            out.push_back('&');
            ++i;
        }
    }
    return out;
}

bool parse_name(const string &s, std::size_t &i, string &out)
{
    const std::size_t start = i;
    while (i < s.size())
    {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (std::isalnum(c) || c == '_' || c == '-' || c == ':' || c == '.')
            ++i;
        else
            break;
    }
    if (i == start)
        return false;
    out = s.substr(start, i - start);
    return true;
}

/// Recursion guard: deeply nested documents must not exhaust the stack.
constexpr int k_max_depth = 256;

bool parse_element(const string &s, std::size_t &i, node &out, string &error,
                    int depth = 0);

/// Consume a comment "<!-- ... -->"; cursor must be at "<!--".
bool parse_comment(const string &s, std::size_t &i, string &error)
{
    const std::size_t end = s.find("-->", i);
    if (end == string::npos)
    {
        error = "unterminated comment";
        return false;
    }
    i = end + 3;
    return true;
}

/// Consume an XML declaration / processing instruction "<? ... ?>".
bool parse_pi(const string &s, std::size_t &i, string &error)
{
    const std::size_t end = s.find("?>", i);
    if (end == string::npos)
    {
        error = "unterminated processing instruction";
        return false;
    }
    i = end + 2;
    return true;
}

/// Parse "key = \"value\"" (or single quotes) starting after a name.
bool parse_attr(const string &s, std::size_t &i, string &name, string &value,
                string &error)
{
    skip_ws(s, i);
    if (!parse_name(s, i, name))
    {
        error = "expected attribute name";
        return false;
    }
    skip_ws(s, i);
    if (i >= s.size() || s[i] != '=')
    {
        error = "expected '=' in attribute";
        return false;
    }
    ++i;
    skip_ws(s, i);
    if (i >= s.size() || (s[i] != '"' && s[i] != '\''))
    {
        error = "expected quoted attribute value";
        return false;
    }
    const char quote = s[i++];
    const std::size_t start = i;
    while (i < s.size() && s[i] != quote)
        ++i;
    if (i >= s.size())
    {
        error = "unterminated attribute value";
        return false;
    }
    value = decode_entities(s.substr(start, i - start));
    ++i;
    return true;
}

bool parse_element(const string &s, std::size_t &i, node &out, string &error,
                    int depth)
{
    if (depth > k_max_depth)
    {
        error = "maximum element nesting depth exceeded";
        return false;
    }
    // Cursor is at '<'.
    ++i;
    if (!parse_name(s, i, out.tag))
    {
        error = "expected element name";
        return false;
    }

    for (;;)
    {
        skip_ws(s, i);
        if (i >= s.size())
        {
            error = "unterminated start tag";
            return false;
        }
        if (s[i] == '>')
        {
            ++i;
            break;
        }
        if (s[i] == '/')
        {
            // Self-closing tag "<tag/>".
            if (i + 1 < s.size() && s[i + 1] == '>')
            {
                i += 2;
                return true;
            }
            error = "expected '>' after '/'";
            return false;
        }
        string name;
        string value;
        if (!parse_attr(s, i, name, value, error))
            return false;
        for (const auto &kv : out.attrs)
        {
            if (kv.first == name)
            {
                error = "duplicate attribute '" + name + "'";
                return false;
            }
        }
        out.attrs.emplace_back(std::move(name), std::move(value));
    }

    // Content: child elements, comments/PIs, CDATA and text. Text is kept
    // in segments so CDATA raw spans skip entity decoding.
    std::vector<std::pair<std::string, bool>> segs; // (text, raw)
    for (;;)
    {
        if (i >= s.size())
        {
            error = "unterminated element <" + out.tag + ">";
            return false;
        }
        if (s[i] == '<')
        {
            if (s.compare(i, 4, "<!--") == 0)
            {
                if (!parse_comment(s, i, error))
                    return false;
                continue;
            }
            if (s.compare(i, 9, "<![CDATA[") == 0)
            {
                const std::size_t end = s.find("]]>", i + 9);
                if (end == string::npos)
                {
                    error = "unterminated CDATA section";
                    return false;
                }
                segs.emplace_back(s.substr(i + 9, end - (i + 9)), true);
                i = end + 3;
                continue;
            }
            if (i + 1 < s.size() && s[i + 1] == '?')
            {
                if (!parse_pi(s, i, error))
                    return false;
                continue;
            }
            if (s.compare(i, 9, "</") == 0 ||
                (i + 1 < s.size() && s[i + 1] == '/'))
            {
                break;
            }
            node child;
            if (!parse_element(s, i, child, error, depth + 1))
                return false;
            out.children.push_back(std::move(child));
            continue;
        }
        const std::size_t start = i;
        while (i < s.size() && s[i] != '<')
            ++i;
        if (i > start)
            segs.emplace_back(s.substr(start, i - start), false);
    }

    // Closing tag "</tag>".
    i += 2;
    string close;
    if (!parse_name(s, i, close))
    {
        error = "expected closing tag name";
        return false;
    }
    if (close != out.tag)
    {
        error = "mismatched closing tag </" + close + "> for <" + out.tag +
                ">";
        return false;
    }
    skip_ws(s, i);
    if (i >= s.size() || s[i] != '>')
    {
        error = "expected '>' in closing tag";
        return false;
    }
    ++i;

    string text;
    for (const auto &sg : segs)
        text += sg.second ? sg.first : decode_entities(sg.first);
    out.text = std::move(text);
    return true;
}

} // namespace

const string *node::attr(const string &name) const
{
    for (const auto &kv : attrs)
    {
        if (kv.first == name)
            return &kv.second;
    }
    return nullptr;
}

string node::attr_or(const string &name, const string &def) const
{
    const string *v = attr(name);
    return v != nullptr ? *v : def;
}

const node *node::child(const string &tag_name) const
{
    for (const node &c : children)
    {
        if (c.tag == tag_name)
            return &c;
    }
    return nullptr;
}

std::vector<const node *> node::children_named(const string &tag_name) const
{
    std::vector<const node *> out;
    for (const node &c : children)
    {
        if (c.tag == tag_name)
            out.push_back(&c);
    }
    return out;
}

bool parse(const string &xml, document &out, string &error)
{
    std::size_t i = 0;
    // Skip BOM, XML declaration, comments and whitespace.
    for (;;)
    {
        skip_ws(xml, i);
        if (i >= xml.size())
        {
            error = "no root element";
            return false;
        }
        if (xml[i] == '<' && xml.compare(i, 4, "<!--") == 0)
        {
            if (!parse_comment(xml, i, error))
                return false;
            continue;
        }
        if (xml[i] == '<' && i + 1 < xml.size() && xml[i + 1] == '?')
        {
            if (!parse_pi(xml, i, error))
                return false;
            continue;
        }
        if (xml[i] == '<')
            break;
        error = "unexpected content before root element";
        return false;
    }

    if (!parse_element(xml, i, out.root, error))
        return false;

    // Trailing content other than whitespace is not allowed for this subset.
    skip_ws(xml, i);
    if (i != xml.size())
    {
        error = "unexpected content after root element";
        return false;
    }
    return true;
}

} // namespace scheda::xml
