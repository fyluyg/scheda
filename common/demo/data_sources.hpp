//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        data_sources.hpp
/// \brief       Sibling data-file registration shared by C++-API hosts
///              (fb_demo and friends): every *.json / *.csv / *.db file
///              next to a template is bound as a named data source for
///              layout_report_multi, following the same conventions as
///              the C ABI viewer (demos/viewer/main.cpp).
///
///                - *.json  through scheda::json_row_source; the file
///                  stem (orders.json -> "orders") names the source;
///                - *.csv   through scheda::csv_row_source (RFC 4180,
///                  first record is the header);
///                - *.db    through scheda::sqlite_row_source when
///                  SCHEDA_WITH_SQLITE is on: the table named after the
///                  file stem is preferred, the only user table is the
///                  fallback (SELECT * FROM it).
///
///              The returned ownership holder must outlive the
///              layout_report_multi call: the engine keeps raw
///              row_source pointers.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-21
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-21 | 0.1.0 | fylu | Initial version (db table discovery
///                           lifted from demos/viewer/main.cpp)
//********************************************************************
#ifndef SCHEDA_COMMON_DEMO_DATA_SOURCES_HPP_
#define SCHEDA_COMMON_DEMO_DATA_SOURCES_HPP_

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "data/csv.hpp"
#include "data/json.hpp"
#include "demo/template_data.hpp"
#include "layout/layout.hpp"
#include "plat/plat_util.hpp"

#ifdef SCHEDA_WITH_SQLITE
#include <sqlite3.h>
#include "data/sqlite.hpp"
#endif

namespace scheda
{
namespace demo
{

/// Owns every data source built by attach_sibling_sources(); keep one
/// alive until layout_report_multi returns.
struct sibling_sources
{
    std::vector<std::unique_ptr<json_row_source>> json;
    std::vector<std::unique_ptr<csv_row_source>> csv;
#ifdef SCHEDA_WITH_SQLITE
    std::vector<std::unique_ptr<sqlite_row_source>> db;
#endif
};

/// Enumerate the user tables of a SQLite file (sqlite_master minus the
/// sqlite_* bookkeeping tables), sorted by name. False when the file is
/// not a readable database or holds no user table.
inline bool db_tables(const std::string &path, std::vector<std::string> &out)
{
#ifdef SCHEDA_WITH_SQLITE
    sqlite3 *h = nullptr;
    if (sqlite3_open_v2(path.c_str(), &h, SQLITE_OPEN_READONLY, nullptr) !=
        SQLITE_OK)
    {
        if (h != nullptr)
            sqlite3_close(h);
        return false;
    }
    sqlite3_stmt *st = nullptr;
    const char *sql = "SELECT name FROM sqlite_master WHERE type='table' "
                        "AND name NOT LIKE 'sqlite_%' ORDER BY name";
    if (sqlite3_prepare_v2(h, sql, -1, &st, nullptr) != SQLITE_OK)
    {
        sqlite3_close(h);
        return false;
    }
    while (sqlite3_step(st) == SQLITE_ROW)
    {
        const unsigned char *name = sqlite3_column_text(st, 0);
        if (name != nullptr)
            out.emplace_back(reinterpret_cast<const char *>(name));
    }
    sqlite3_finalize(st);
    sqlite3_close(h);
    return !out.empty();
#else
    (void)path;
    (void)out;
    return false;
#endif
}

/// Register every sibling data file of `tpl` in `sources` under the
/// viewer naming conventions (see the file header). Files that cannot
/// be parsed are skipped and reported through `notes` (each entry one
/// "skip <file>: <reason>" line).
inline void attach_sibling_sources(const std::string &tpl,
                                    std::map<std::string, row_source *> &sources,
                                    sibling_sources &owners,
                                    std::vector<std::string> &notes)
{
    for (const std::string &json : sibling_files(tpl, ".json"))
    {
        auto source = std::make_unique<json_row_source>();
        std::string text;
        std::string error;
        if (!scheda::plat::read_file(json, text))
        {
            notes.push_back("skip " + json + ": unreadable");
            continue;
        }
        if (!source->load(text, error))
        {
            notes.push_back("skip " + json + ": " + error);
            continue;
        }
        sources[basename_stem(json)] = source.get();
        owners.json.push_back(std::move(source));
    }

    for (const std::string &csv : sibling_files(tpl, ".csv"))
    {
        auto source = std::make_unique<csv_row_source>();
        std::string text;
        std::string error;
        if (!scheda::plat::read_file(csv, text))
        {
            notes.push_back("skip " + csv + ": unreadable");
            continue;
        }
        if (!source->parse(text, true, error))
        {
            notes.push_back("skip " + csv + ": " + error);
            continue;
        }
        sources[basename_stem(csv)] = source.get();
        owners.csv.push_back(std::move(source));
    }

#ifdef SCHEDA_WITH_SQLITE
    for (const std::string &db : sibling_files(tpl, ".db"))
    {
        std::vector<std::string> tables;
        if (!db_tables(db, tables))
        {
            notes.push_back("skip " + db + ": no user table");
            continue;
        }
        // Table named after the file stem first, the only user table as
        // the fallback (data.db / one table is the common sample shape).
        const std::string stem = basename_stem(db);
        std::string table;
        for (const std::string &t : tables)
        {
            if (t == stem)
            {
                table = t;
                break;
            }
        }
        if (table.empty() && tables.size() == 1)
            table = tables[0];
        if (table.empty())
        {
            notes.push_back("skip " + db + ": no matching table");
            continue;
        }
        auto source = std::make_unique<sqlite_row_source>();
        std::string error;
        if (!source->open(db, "SELECT * FROM \"" + table + "\"", error))
        {
            notes.push_back("skip " + db + ": " + error);
            continue;
        }
        sources[stem] = source.get();
        owners.db.push_back(std::move(source));
    }
#endif
}

} // namespace demo
} // namespace scheda

#endif /* SCHEDA_COMMON_DEMO_DATA_SOURCES_HPP_ */
