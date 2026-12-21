//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        mariadb.hpp
/// \brief       MariaDB data source adapting Connector/C to the engine cursor.
///
///              SQL-backed data source: connect, execute a query and expose
///              the buffered result set as a forward-only cursor with
///              named-column lookup.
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
#ifndef SCHEDA_DATA_MARIADB_HPP_
#define SCHEDA_DATA_MARIADB_HPP_

#include <map>

#include "layout/layout.hpp"

struct st_mysql;     ///< MYSQL
struct st_mysql_res; ///< MYSQL_RES

namespace scheda
{

/// MariaDB/MySQL-backed row source backed by the vendored Connector/C
/// library (the MariaDB client library speaks the MySQL wire protocol, so
/// the same implementation serves both servers).
class mariadb_row_source : public row_source
{
public:
    ~mariadb_row_source() override;

    /// Connect to `host:port` and execute `sql` on `database`.
    /// `flavor` is the server family name used in error prefixes
    /// ("mariadb" or "mysql").
    /// \return true on success; on failure `error` is set.
    bool open(const string &host, unsigned int port, const string &user,
                const string &password, const string &database,
                const string &sql, string &error,
                const char *flavor = "mariadb");

    bool next() override;
    void rewind() override;
    string value(const string &column) const override;
    /// All result columns (alphabetical: `cols_` is a std::map).
    std::vector<string> columns() const override;

private:
    st_mysql *db_ = nullptr;      ///< connection handle
    st_mysql_res *res_ = nullptr; ///< buffered result set
    char **row_ = nullptr;        ///< current row (MYSQL_ROW)
    std::map<string, int> cols_;  ///< column name -> result index
};

} // namespace scheda

#endif /* SCHEDA_DATA_MARIADB_HPP_ */
