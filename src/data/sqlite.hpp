//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        sqlite.hpp
/// \brief       SQLite data source adapting sqlite3 to the engine cursor.
///
///              SQL-backed data source: the engine only needs forward
///              iteration and named-column lookup, which map directly onto
///              sqlite3_step / sqlite3_column_text.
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
#ifndef SCHEDA_DATA_SQLITE_HPP_
#define SCHEDA_DATA_SQLITE_HPP_

#include <map>

#include "layout/layout.hpp"

struct sqlite3;
struct sqlite3_stmt;

namespace scheda
{

/// SQLite-backed row source: opens a database file, prepares a query and
/// exposes its result set as a forward-only cursor.
class sqlite_row_source : public row_source
{
public:
    ~sqlite_row_source() override;

    /// Open `path` and prepare `sql`.
    /// \return true on success; on failure `error` is set.
    bool open(const string &path, const string &sql, string &error);

    bool next() override;
    void rewind() override;
    string value(const string &column) const override;
    /// All result columns (alphabetical: `cols_` is a std::map).
    std::vector<string> columns() const override;

private:
    sqlite3 *db_ = nullptr;        ///< opened database handle
    sqlite3_stmt *stmt_ = nullptr; ///< prepared query
    std::map<string, int> cols_;   ///< column name -> result index
};

} // namespace scheda

#endif /* SCHEDA_DATA_SQLITE_HPP_ */
