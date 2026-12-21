//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        pg.cpp
/// \brief       PostgreSQL data source implementation (libpq).
///
///              Compiled in only when SCHEDA_WITH_POSTGRES is defined;
///              CMake defines it automatically when libpq is found.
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
#include "data/pg.hpp"

#ifdef SCHEDA_WITH_POSTGRES

#include <libpq-fe.h>

#include <string>

namespace scheda
{

pg_row_source::~pg_row_source()
{
    if (res_ != nullptr)
    {
        PQclear(res_);
    }
    if (db_ != nullptr)
    {
        PQfinish(db_);
    }
}

bool pg_row_source::open(const string &host, unsigned int port,
                            const string &user, const string &password,
                            const string &database, const string &sql,
                            string &error)
{
    // PQconnectdbParams escapes every value, so passwords containing
    // spaces or quotes connect correctly (unlike a hand-built conninfo).
    // connect_timeout bounds the hang when the server is unreachable:
    // without it libpq blocks for minutes on a silent drop (e.g. WSL
    // localhost forwarding to a port with no listener), which froze the
    // designer/viewer at load time (connections are opened eagerly).
    const char *keys[] = {"host", "port", "user", "password", "dbname",
                            "connect_timeout", nullptr};
    const std::string portstr = std::to_string(port);
    const char *values[] = {host.c_str(),
                            portstr.c_str(),
                            user.c_str(),
                            password.c_str(),
                            database.empty() ? nullptr : database.c_str(),
                            "5",
                            nullptr};
    db_ = PQconnectdbParams(keys, values, 0);
    if (db_ == nullptr || PQstatus(db_) != CONNECTION_OK)
    {
        error = "postgresql: ";
        error += db_ != nullptr ? PQerrorMessage(db_)
                                : "PQconnectdbParams failed";
        return false;
    }

    res_ = PQexec(db_, sql.c_str());
    if (res_ == nullptr || PQresultStatus(res_) != PGRES_TUPLES_OK)
    {
        error = "postgresql: ";
        error += res_ != nullptr ? PQresultErrorMessage(res_)
                                    : PQerrorMessage(db_);
        return false;
    }

    const int n = PQnfields(res_);
    for (int i = 0; i < n; ++i)
    {
        const char *name = PQfname(res_, i);
        if (name != nullptr)
            cols_[name] = i;
    }
    return true;
}

bool pg_row_source::next()
{
    if (res_ == nullptr || row_ + 1 >= PQntuples(res_))
        return false;
    ++row_;
    return true;
}

void pg_row_source::rewind()
{
    // PGresult is fully buffered by libpq: rewinding only needs to reset
    // the row cursor back before the first row.
    row_ = -1;
}

string pg_row_source::value(const string &column) const
{
    if (res_ == nullptr || row_ < 0)
        return string();
    const auto it = cols_.find(column);
    if (it == cols_.end())
        return string();
    if (PQgetisnull(res_, row_, it->second) != 0)
        return string();
    const char *v = PQgetvalue(res_, row_, it->second);
    return v != nullptr ? string(v) : string();
}

std::vector<string> pg_row_source::columns() const
{
    std::vector<string> out;
    out.reserve(cols_.size());
    for (const auto &kv : cols_)
        out.push_back(kv.first);
    return out;
}

} // namespace scheda

#endif // SCHEDA_WITH_POSTGRES
