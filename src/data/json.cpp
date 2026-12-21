//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        json.cpp
/// \brief       Minimal JSON parser implementation.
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
#include "data/json.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace scheda
{

const json_value *json_value::find(const string &key) const
{
    if (type != kind::object)
        return nullptr;
    const auto it = object.find(key);
    return it == object.end() ? nullptr : &it->second;
}

namespace
{

    class parser
    {
    public:
        explicit parser(const string &text) : text_(text) {}

        bool parse_value(json_value &out)
        {
            skip_ws();
            if (pos_ >= text_.size())
                return fail("unexpected end of document");
            const char c = text_[pos_];
            switch (c)
            {
            case '{':
            {
                if (depth_ >= 128)
                    return fail("nesting too deep (max 128)");
                ++depth_;
                out.type = json_value::kind::object;
                const bool ok = parse_object(out);
                --depth_;
                return ok;
            }
            case '[':
            {
                if (depth_ >= 128)
                    return fail("nesting too deep (max 128)");
                ++depth_;
                out.type = json_value::kind::array;
                const bool ok = parse_array(out);
                --depth_;
                return ok;
            }
            case '"':
                out.type = json_value::kind::string;
                return parse_string(out.string_value);
            case 't':
                return parse_literal("true", json_value::kind::boolean, true, out);
            case 'f':
                return parse_literal("false", json_value::kind::boolean, false, out);
            case 'n':
                return parse_literal("null", json_value::kind::null, false, out);
            default:
                if (c == '-' || (c >= '0' && c <= '9'))
                    return parse_number(out);
                return fail("unexpected character");
            }
        }

        const string &error() const { return error_; }

        /// Skip trailing whitespace and report whether the input is consumed.
        bool at_end()
        {
            skip_ws();
            return pos_ == text_.size();
        }

    private:
        const string &text_;
        std::size_t pos_ = 0;
        int depth_ = 0; ///< object/array nesting guard against stack overflow
        string error_;

        bool fail(const string &message)
        {
            // Pin the error to a 1-based line/column so editors can jump to
            // the offending spot instead of hunting through the text.
            std::size_t line = 1;
            std::size_t column = 1;
            const std::size_t upto = pos_ < text_.size() ? pos_ : text_.size();
            for (std::size_t i = 0; i < upto; ++i)
            {
                if (text_[i] == '\n')
                {
                    ++line;
                    column = 1;
                }
                else
                {
                    ++column;
                }
            }
            error_ = message;
            error_ += " (line ";
            error_ += std::to_string(line);
            error_ += ", column ";
            error_ += std::to_string(column);
            error_ += ")";
            return false;
        }

        void skip_ws()
        {
            while (pos_ < text_.size())
            {
                const char c = text_[pos_];
                if (c == ' ' || c == '\t' || c == '\n' || c == '\r')
                    ++pos_;
                else
                    break;
            }
        }

        bool consume(char c)
        {
            if (pos_ < text_.size() && text_[pos_] == c)
            {
                ++pos_;
                return true;
            }
            return false;
        }

        static bool is_digit(char c) { return c >= '0' && c <= '9'; }

        bool parse_literal(const char *lit, json_value::kind k, bool boolean,
                            json_value &out)
        {
            const std::size_t n = std::strlen(lit);
            if (text_.compare(pos_, n, lit) != 0)
                return fail("invalid literal");
            pos_ += n;
            out.type = k;
            out.boolean = boolean;
            return true;
        }

        bool parse_number(json_value &out)
        {
            const std::size_t start = pos_;
            consume('-');
            if (pos_ < text_.size() && text_[pos_] == '0')
            {
                ++pos_;
            }
            else if (pos_ < text_.size() && text_[pos_] >= '1' &&
                        text_[pos_] <= '9')
            {
                while (pos_ < text_.size() && is_digit(text_[pos_]))
                    ++pos_;
            }
            else
            {
                return fail("invalid number");
            }

            if (consume('.'))
            {
                if (pos_ >= text_.size() || !is_digit(text_[pos_]))
                    return fail("invalid fraction");
                while (pos_ < text_.size() && is_digit(text_[pos_]))
                    ++pos_;
            }

            if (pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E'))
            {
                ++pos_;
                consume('+');
                consume('-');
                if (pos_ >= text_.size() || !is_digit(text_[pos_]))
                    return fail("invalid exponent");
                while (pos_ < text_.size() && is_digit(text_[pos_]))
                    ++pos_;
            }

            const string token = text_.substr(start, pos_ - start);
            char *end = nullptr;
            out.number = std::strtod(token.c_str(), &end);
            out.type = json_value::kind::number;
            return true;
        }

        bool hex4(unsigned &out)
        {
            if (pos_ + 4 > text_.size())
                return false;
            unsigned v = 0;
            for (int i = 0; i < 4; ++i)
            {
                const char c = text_[pos_++];
                v <<= 4;
                if (c >= '0' && c <= '9')
                    v += static_cast<unsigned>(c - '0');
                else if (c >= 'a' && c <= 'f')
                    v += static_cast<unsigned>(c - 'a' + 10);
                else if (c >= 'A' && c <= 'F')
                    v += static_cast<unsigned>(c - 'A' + 10);
                else
                    return false;
            }
            out = v;
            return true;
        }

        bool append_utf8(string &out, unsigned cp)
        {
            if (cp <= 0x7F)
            {
                out += static_cast<char>(cp);
            }
            else if (cp <= 0x7FF)
            {
                out += static_cast<char>(0xC0 | (cp >> 6));
                out += static_cast<char>(0x80 | (cp & 0x3F));
            }
            else if (cp <= 0xFFFF)
            {
                out += static_cast<char>(0xE0 | (cp >> 12));
                out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                out += static_cast<char>(0x80 | (cp & 0x3F));
            }
            else if (cp <= 0x10FFFF)
            {
                out += static_cast<char>(0xF0 | (cp >> 18));
                out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
                out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                out += static_cast<char>(0x80 | (cp & 0x3F));
            }
            else
            {
                return false;
            }
            return true;
        }

        bool parse_string(string &out)
        {
            if (!consume('"'))
                return fail("expected string");
            out.clear();
            while (pos_ < text_.size())
            {
                const char c = text_[pos_];
                if (c == '"')
                {
                    ++pos_;
                    return true;
                }
                if (c == '\\')
                {
                    ++pos_;
                    if (pos_ >= text_.size())
                        return fail("unterminated escape");
                    const char e = text_[pos_++];
                    switch (e)
                    {
                    case '"':
                        out += '"';
                        break;
                    case '\\':
                        out += '\\';
                        break;
                    case '/':
                        out += '/';
                        break;
                    case 'b':
                        out += '\b';
                        break;
                    case 'f':
                        out += '\f';
                        break;
                    case 'n':
                        out += '\n';
                        break;
                    case 'r':
                        out += '\r';
                        break;
                    case 't':
                        out += '\t';
                        break;
                    case 'u':
                    {
                        unsigned cp = 0;
                        if (!hex4(cp))
                            return fail("invalid unicode escape");
                        if (cp >= 0xD800 && cp <= 0xDBFF)
                        {
                            if (pos_ + 1 >= text_.size() || text_[pos_] != '\\' ||
                                text_[pos_ + 1] != 'u')
                                return fail("lone surrogate");
                            pos_ += 2;
                            unsigned lo = 0;
                            if (!hex4(lo))
                                return fail("invalid unicode escape");
                            if (lo < 0xDC00 || lo > 0xDFFF)
                                return fail("lone surrogate");
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        }
                        if (!append_utf8(out, cp))
                            return fail("invalid code point");
                        break;
                    }
                    default:
                        return fail("invalid escape");
                    }
                }
                else if (static_cast<unsigned char>(c) < 0x20)
                {
                    return fail("control character in string");
                }
                else
                {
                    out += c;
                    ++pos_;
                }
            }
            return fail("unterminated string");
        }

        bool parse_array(json_value &out)
        {
            if (!consume('['))
                return fail("expected array");
            out.array.clear();
            skip_ws();
            if (consume(']'))
                return true;
            while (true)
            {
                json_value v;
                if (!parse_value(v))
                    return false;
                out.array.push_back(std::move(v));
                skip_ws();
                if (consume(']'))
                    break;
                if (!consume(','))
                    return fail("expected ',' or ']'");
                skip_ws();
            }
            return true;
        }

        bool parse_object(json_value &out)
        {
            if (!consume('{'))
                return fail("expected object");
            out.object.clear();
            skip_ws();
            if (consume('}'))
                return true;
            while (true)
            {
                skip_ws();
                string key;
                if (!parse_string(key))
                    return false;
                skip_ws();
                if (!consume(':'))
                    return fail("expected ':'");
                json_value v;
                if (!parse_value(v))
                    return false;
                out.object[key] = std::move(v);
                skip_ws();
                if (consume('}'))
                    break;
                if (!consume(','))
                    return fail("expected ',' or '}'");
            }
            return true;
        }
    };

} // namespace

bool json_parse(const string &text, json_value &out, string &error)
{
    parser p(text);
    out = json_value();
    if (!p.parse_value(out))
    {
        error = p.error();
        return false;
    }
    if (!p.at_end())
    {
        error = "trailing content after JSON value";
        return false;
    }
    return true;
}

namespace
{

void write_escaped(const string &s, string &out)
{
    out += '\"';
    for (unsigned char c : s)
    {
        switch (c)
        {
        case '\"':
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
    out += '\"';
}

void write_value(const json_value &v, string &out)
{
    switch (v.type)
    {
    case json_value::kind::null:
        out += "null";
        break;
    case json_value::kind::boolean:
        out += v.boolean ? "true" : "false";
        break;
    case json_value::kind::number:
    {
        char buf[40];
        std::snprintf(buf, sizeof(buf), "%.15g", v.number);
        out += buf;
        break;
    }
    case json_value::kind::string:
        write_escaped(v.string_value, out);
        break;
    case json_value::kind::array:
        out += '[';
        for (std::size_t i = 0; i < v.array.size(); ++i)
        {
            if (i != 0)
                out += ',';
            write_value(v.array[i], out);
        }
        out += ']';
        break;
    case json_value::kind::object:
        out += '{';
        bool first = true;
        for (const auto &kv : v.object)
        {
            if (!first)
                out += ',';
            first = false;
            write_escaped(kv.first, out);
            out += ':';
            write_value(kv.second, out);
        }
        out += '}';
        break;
    }
}

} // namespace

string json_write(const json_value &v)
{
    string out;
    write_value(v, out);
    return out;
}

} // namespace scheda
