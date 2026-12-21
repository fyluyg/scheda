//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        csv.cpp
/// \brief       Minimal RFC 4180 CSV parser (see csv.hpp).
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-15
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-15 | 0.1.0 | fylu | Initial version
//********************************************************************
#include "data/csv.hpp"

#include <cstdio>

namespace scheda
{
namespace
{

/// One record plus the 1-based line number it starts on (error messages).
struct record
{
    std::vector<string> fields;
    int line = 1;
};

/// Parse the field starting at `pos`; advances `pos` past the field (to
/// the delimiter, the record end, or — for a quoted field — past the
/// closing quote plus any tolerated trailing blanks). A double quote
/// inside a quoted field is escaped as "" (RFC 4180). Quotes inside an
/// unquoted field are accepted literally for tolerance with real-world
/// spreadsheets.
/// \return false when a quoted field is unterminated or followed by stray
///         text (error names `line`, the record's 1-based line number).
bool parse_field(const std::string &text, std::size_t &pos, int line,
                    string &field, string &error)
{
    field.clear();
    if (pos < text.size() && text[pos] == '"')
    {
        ++pos; // opening quote
        while (true)
        {
            if (pos >= text.size())
            {
                char buf[64];
                std::snprintf(buf, sizeof(buf),
                                "line %d: unterminated quoted field", line);
                error = buf;
                return false;
            }
            if (text[pos] == '"')
            {
                if (pos + 1 < text.size() && text[pos + 1] == '"')
                {
                    field.push_back('"'); // escaped quote
                    pos += 2;
                    continue;
                }
                ++pos; // closing quote
                break;
            }
            field.push_back(text[pos++]);
        }
        // A closing quote must be followed by the field delimiter or the
        // record end; stray blanks are tolerated (Excel sometimes pads).
        while (pos < text.size() &&
                (text[pos] == ' ' || text[pos] == '\t'))
            ++pos;
        if (pos < text.size() && text[pos] != ',' && text[pos] != '\r' &&
            text[pos] != '\n')
        {
            char buf[64];
            std::snprintf(buf, sizeof(buf),
                            "line %d: text after closing quote", line);
            error = buf;
            return false;
        }
        return true;
    }

    const std::size_t start = pos;
    while (pos < text.size() && text[pos] != ',' && text[pos] != '\r' &&
            text[pos] != '\n')
        ++pos;
    field = text.substr(start, pos - start);
    return true;
}

/// Parse the record starting at `pos`; on success `pos` is advanced past
/// the record terminator (CRLF, LF, CR, or end of text).
bool parse_record(const std::string &text, std::size_t &pos, int line,
                    record &rec, string &error)
{
    rec.fields.clear();
    rec.line = line;
    while (true)
    {
        string field;
        if (!parse_field(text, pos, line, field, error))
            return false;
        rec.fields.push_back(std::move(field));
        if (pos >= text.size())
            return true; // last record without a trailing newline
        if (text[pos] == '\n')
        {
            ++pos;
            return true;
        }
        if (text[pos] == '\r')
        {
            ++pos;
            if (pos < text.size() && text[pos] == '\n')
                ++pos; // CRLF
            return true;
        }
        ++pos; // ',': next field
    }
}

} // namespace

bool csv_row_source::parse(const std::string &text, bool header,
                            std::string &error)
{
    columns_.clear();
    rows_.clear();
    index_ = -1;

    std::size_t pos = 0;
    // Tolerate a UTF-8 BOM at the very start (Excel writes one).
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF)
        pos = 3;

    std::vector<record> records;
    int line = 1;
    while (pos < text.size())
    {
        record rec;
        if (!parse_record(text, pos, line, rec, error))
            return false;
        records.push_back(std::move(rec));
        ++line;
    }

    if (records.empty())
        return true; // no data at all: an empty source

    if (header)
    {
        columns_ = records.front().fields;
        for (std::size_t i = 0; i < columns_.size(); ++i)
        {
            if (columns_[i].empty())
            {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "c%zu", i);
                columns_[i] = buf;
            }
        }
        for (std::size_t r = 1; r < records.size(); ++r)
            rows_.push_back(std::move(records[r].fields));
    }
    else
    {
        for (std::size_t i = 0; i < records.front().fields.size(); ++i)
        {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "c%zu", i);
            columns_.emplace_back(buf);
        }
        for (record &rec : records)
            rows_.push_back(std::move(rec.fields));
    }
    return true;
}

bool csv_row_source::next()
{
    if (index_ + 1 < static_cast<int>(rows_.size()))
    {
        ++index_;
        return true;
    }
    return false;
}

void csv_row_source::rewind() { index_ = -1; }

string csv_row_source::value(const string &column) const
{
    if (index_ < 0 || index_ >= static_cast<int>(rows_.size()))
        return string();
    for (std::size_t i = 0; i < columns_.size(); ++i)
    {
        if (columns_[i] == column)
        {
            const std::vector<string> &row = rows_[index_];
            return i < row.size() ? row[i] : string();
        }
    }
    return string();
}

std::vector<string> csv_row_source::columns() const
{
    return columns_;
}

} // namespace scheda
