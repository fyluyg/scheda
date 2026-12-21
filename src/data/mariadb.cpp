//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        mariadb.cpp
/// \brief       MariaDB data source implementation.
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
#include "data/mariadb.hpp"

#ifdef SCHEDA_WITH_MARIADB

#include <mysql.h>

namespace scheda
{

mariadb_row_source::~mariadb_row_source()
{
    if (res_ != nullptr)
    {
        mysql_free_result(res_);
    }
    if (db_ != nullptr)
    {
        mysql_close(db_);
    }
}

bool mariadb_row_source::open(const string &host, unsigned int port,
                                const string &user, const string &password,
                                const string &database, const string &sql,
                                string &error, const char *flavor)
{
    db_ = mysql_init(nullptr);
    if (db_ == nullptr)
    {
        error = string(flavor) + ": mysql_init failed";
        return false;
    }

    // Connector/C 3.4 forces TLS by default. Allow a plaintext connection so
    // servers without TLS (e.g. a local 127.0.0.1 instance) can be used.
    my_bool verify = 0;
    mysql_options(db_, MYSQL_OPT_SSL_VERIFY_SERVER_CERT, &verify);

    // Bound the hang on unreachable servers (same rationale as pg.cpp's
    // connect_timeout: eager open at load time must not block the host).
    const unsigned int timeout = 5;
    mysql_options(db_, MYSQL_OPT_CONNECT_TIMEOUT, &timeout);

    if (mysql_real_connect(db_, host.c_str(), user.c_str(), password.c_str(),
                            database.empty() ? nullptr : database.c_str(), port,
                            nullptr, 0) == nullptr)
    {
        error = string(flavor) + ": ";
        error += mysql_error(db_);
        return false;
    }

    if (mysql_query(db_, sql.c_str()) != 0)
    {
        error = string(flavor) + ": ";
        error += mysql_error(db_);
        return false;
    }

    res_ = mysql_store_result(db_);
    if (res_ == nullptr)
    {
        error = string(flavor) + ": query returned no result set";
        return false;
    }

    const unsigned int n = mysql_num_fields(res_);
    MYSQL_FIELD *fields = mysql_fetch_fields(res_);
    for (unsigned int i = 0; i < n; ++i)
    {
        if (fields[i].name != nullptr)
            cols_[fields[i].name] = static_cast<int>(i);
    }
    return true;
}

bool mariadb_row_source::next()
{
    if (res_ == nullptr)
    {
        return false;
    }
    row_ = mysql_fetch_row(res_);
    return row_ != nullptr;
}

void mariadb_row_source::rewind()
{
    // MYSQL_RES is fully buffered by Connector/C, so rewinding only needs
    // to seek the row cursor back and invalidate the current row.
    if (res_ != nullptr)
        mysql_data_seek(res_, 0);
    row_ = nullptr;
}

string mariadb_row_source::value(const string &column) const
{
    if (row_ == nullptr)
    {
        return string();
    }
    const auto it = cols_.find(column);
    if (it == cols_.end())
    {
        return string();
    }
    const char *v = row_[it->second];
    return v != nullptr ? string(v) : string();
}

std::vector<string> mariadb_row_source::columns() const
{
    std::vector<string> out;
    out.reserve(cols_.size());
    for (const auto &kv : cols_)
        out.push_back(kv.first);
    return out;
}

} // namespace scheda

#endif // SCHEDA_WITH_MARIADB
