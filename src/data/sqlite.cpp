//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        sqlite.cpp
/// \brief       SQLite data source implementation.
///
/// \version     v0.1.2
/// \author      fylu
/// \date        2026-12-16
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-12 | 0.1.0 | fylu | Initial version
/// 2026-12-16 | 0.1.1 | fylu | BLOB columns read via sqlite3_column_blob
///                              and emitted as base64 text; the previous
///                              sqlite3_column_text path truncated binary
///                              values at the first NUL byte
/// 2026-12-18 | 0.1.2 | fylu | Base64 encode folded into common
///                              (util/base64.hpp)
//********************************************************************
#include "data/sqlite.hpp"

#ifdef SCHEDA_WITH_SQLITE

#include "util/base64.hpp"

#include <sqlite3.h>

#include <cstddef>
#include <string>

namespace scheda
{

sqlite_row_source::~sqlite_row_source()
{
    if (stmt_ != nullptr)
        sqlite3_finalize(stmt_);
    if (db_ != nullptr)
        sqlite3_close(db_);
}

bool sqlite_row_source::open(const string &path, const string &sql,
                                string &error)
{
    if (sqlite3_open(path.c_str(), &db_) != SQLITE_OK)
    {
        error = "sqlite: cannot open database: ";
        error += db_ != nullptr ? sqlite3_errmsg(db_) : path;
        sqlite3_close(db_);
        db_ = nullptr;
        return false;
    }

    if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &stmt_, nullptr) != SQLITE_OK)
    {
        error = "sqlite: ";
        error += sqlite3_errmsg(db_);
        sqlite3_finalize(stmt_);
        stmt_ = nullptr;
        return false;
    }

    const int n = sqlite3_column_count(stmt_);
    for (int i = 0; i < n; ++i)
    {
        const char *name = sqlite3_column_name(stmt_, i);
        if (name != nullptr)
            cols_[name] = i;
    }
    return true;
}

bool sqlite_row_source::next()
{
    return stmt_ != nullptr && sqlite3_step(stmt_) == SQLITE_ROW;
}

void sqlite_row_source::rewind()
{
    if (stmt_ != nullptr)
        sqlite3_reset(stmt_);
}

string sqlite_row_source::value(const string &column) const
{
    if (stmt_ == nullptr)
        return string();
    const auto it = cols_.find(column);
    if (it == cols_.end())
        return string();
    const int idx = it->second;
    // BLOB columns: sqlite3_column_text stops at the first NUL byte and
    // corrupts binary values, so read the raw bytes and emit base64 text
    // instead (templates wrap it as `data:...;base64,$D{...}`).
    if (sqlite3_column_type(stmt_, idx) == SQLITE_BLOB)
    {
        const unsigned char *blob = static_cast<const unsigned char *>(
            sqlite3_column_blob(stmt_, idx));
        const int n = sqlite3_column_bytes(stmt_, idx);
        if (blob == nullptr || n <= 0)
            return string();
        return scheda::util::base64_encode(blob, static_cast<std::size_t>(n));
    }
    const unsigned char *v = sqlite3_column_text(stmt_, idx);
    return v != nullptr ? string(reinterpret_cast<const char *>(v))
                        : string();
}

std::vector<string> sqlite_row_source::columns() const
{
    std::vector<string> out;
    out.reserve(cols_.size());
    for (const auto &kv : cols_)
        out.push_back(kv.first);
    return out;
}

} // namespace scheda

#endif // SCHEDA_WITH_SQLITE
