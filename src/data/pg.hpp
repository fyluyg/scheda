//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        pg.hpp
/// \brief       PostgreSQL data source adapting libpq to the engine cursor.
///
///              SQL-backed data source: connect, execute a query and expose
///              the buffered result set as a forward-only cursor with
///              named-column lookup. Compiled in only when
///              SCHEDA_WITH_POSTGRES is defined (CMake auto-detects libpq).
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-14
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-14 | 0.1.0 | fylu | Initial version
//********************************************************************
#ifndef SCHEDA_DATA_PG_HPP_
#define SCHEDA_DATA_PG_HPP_

#include <map>

#include "layout/layout.hpp"

#ifdef SCHEDA_WITH_POSTGRES

struct pg_conn;   ///< PGconn
struct pg_result; ///< PGresult

namespace scheda
{

/// PostgreSQL-backed row source backed by libpq. libpq returns a fully
/// buffered result set for SELECT queries, so the cursor model matches
/// mariadb_row_source: connect, execute, buffer, then iterate rows by
/// index with named-column lookup.
class pg_row_source : public row_source
{
public:
    ~pg_row_source() override;

    /// Connect to `host:port` and execute `sql` on `database`.
    /// \return true on success; on failure `error` is set.
    bool open(const string &host, unsigned int port, const string &user,
                const string &password, const string &database,
                const string &sql, string &error);

    bool next() override;
    void rewind() override;
    string value(const string &column) const override;
    /// All result columns (alphabetical: `cols_` is a std::map).
    std::vector<string> columns() const override;

private:
    pg_conn *db_ = nullptr;      ///< connection handle
    pg_result *res_ = nullptr;   ///< buffered result set
    int row_ = -1;               ///< current row index (-1 = before first)
    std::map<string, int> cols_; ///< column name -> result index
};

} // namespace scheda

#endif // SCHEDA_WITH_POSTGRES

#endif /* SCHEDA_DATA_PG_HPP_ */
