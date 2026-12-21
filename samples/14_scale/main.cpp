//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        main.cpp
/// \brief       Sample 42: large-volume pagination on SQLite.
///
///              Generates a SQLite file at run time (default 20000 rows,
///              --rows N scales it up or down), binds it as the "orders"
///              datasource and renders/export a template whose Data band
///              spans hundreds of pages. Timings are printed for the data
///              generation, the render and the PDF export, so the
///              pagination path can be eyeballed for performance (the db
///              itself is never committed to the repository).
///
///              Usage: sample_14_scale [out_dir] [--rows N]
///
/// \version     v0.1.1
/// \author      fylu
/// \date        2026-12-17
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-17 | 0.1.0 | fylu | Initial version
/// 2026-12-21 | 0.1.1 | fylu | created buffer 32 bytes: silence
///                            -Wformat-truncation on the date snprintf
//********************************************************************
#include "scheda.h"

#include "sample_util.hpp"

#include <sqlite3.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>

namespace
{

/// Wall-clock milliseconds since the given start point.
double elapsed_ms(std::chrono::steady_clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - start)
        .count();
}

/// File size in bytes, 0 when the file is missing.
long file_size(const std::string &path)
{
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    return in ? static_cast<long>(in.tellg()) : 0L;
}

/// A few customer names cycled through the rows.
const char *k_customers[] = {"Acme Corp", "Globex", "Initech",
                                "Umbrella", "Stark Ind.", "Wayne Ent.",
                                "Wonka", "Cyberdyne", "Tyrell",
                                "Oscorp", "Hooli", "Pied Piper",
                                "Aperture", "Black Mesa", "Vandelay",
                                "Dunder Mif.", "Soylent", "Gringotts",
                                "Los Pollos", "Virtucon"};
constexpr int k_customer_count =
    static_cast<int>(sizeof(k_customers) / sizeof(k_customers[0]));

/// Build <db_path>/orders (id, customer, amount, created) with `rows`
/// rows inside one transaction. Returns false and prints to stderr when
/// SQLite reports an error.
bool generate_db(const std::string &db_path, int rows)
{
    std::printf("generating %d rows into %s ...\n", rows, db_path.c_str());
    const auto t0 = std::chrono::steady_clock::now();

    sqlite3 *db = nullptr;
    if (sqlite3_open(db_path.c_str(), &db) != SQLITE_OK)
    {
        std::fprintf(stderr, "sqlite3_open failed: %s\n",
                        db != nullptr ? sqlite3_errmsg(db) : "?");
        if (db != nullptr)
            sqlite3_close(db);
        return false;
    }
    char *err = nullptr;
    const char *setup =
        "PRAGMA journal_mode=OFF;"
        "PRAGMA synchronous=OFF;"
        "CREATE TABLE orders ("
        " id INTEGER PRIMARY KEY,"
        " customer TEXT NOT NULL,"
        " amount TEXT NOT NULL,"
        " created TEXT NOT NULL);"
        "BEGIN;";
    if (sqlite3_exec(db, setup, nullptr, nullptr, &err) != SQLITE_OK)
    {
        std::fprintf(stderr, "sqlite3_exec(setup) failed: %s\n", err);
        sqlite3_free(err);
        sqlite3_close(db);
        return false;
    }

    sqlite3_stmt *stmt = nullptr;
    const int prc = sqlite3_prepare_v2(
        db, "INSERT INTO orders (id, customer, amount, created) "
            "VALUES (?, ?, ?, ?)",
        -1, &stmt, nullptr);
    if (prc != SQLITE_OK)
    {
        std::fprintf(stderr, "sqlite3_prepare_v2 failed: %s\n",
                     sqlite3_errmsg(db));
        sqlite3_close(db);
        return false;
    }

    char amount[16];
    // Worst-case "2026-%02d-%02d" with a full-range int directive is
    // 28 chars + NUL, so 32 silences -Wformat-truncation.
    char created[32];
    for (int i = 0; i < rows; ++i)
    {
        // Deterministic pseudo-random values: two-decimal amount text
        // (avoids REAL formatting surprises) and one day per row
        // (2026 has 365 days).
        std::snprintf(amount, sizeof(amount), "%.2f",
                        100.0 + (i * 7919) % 9900 + 0.99);
        const int day = i % 365;
        const int month_day[13] = {0, 31, 59, 90, 120, 151, 181,
                                    212, 243, 273, 304, 334, 365};
        int m = 1;
        while (m < 12 && day >= month_day[m + 1])
            ++m;
        std::snprintf(created, sizeof(created), "2026-%02d-%02d",
                        m, day - month_day[m] + 1);

        sqlite3_bind_int(stmt, 1, i + 1);
        sqlite3_bind_text(stmt, 2, k_customers[i % k_customer_count], -1,
                            SQLITE_STATIC);
        sqlite3_bind_text(stmt, 3, amount, -1, SQLITE_STATIC);
        sqlite3_bind_text(stmt, 4, created, -1, SQLITE_STATIC);
        if (sqlite3_step(stmt) != SQLITE_DONE)
        {
            std::fprintf(stderr, "sqlite3_step failed: %s\n",
                         sqlite3_errmsg(db));
            sqlite3_finalize(stmt);
            sqlite3_close(db);
            return false;
        }
        sqlite3_reset(stmt);
    }
    sqlite3_finalize(stmt);

    if (sqlite3_exec(db, "COMMIT;", nullptr, nullptr, &err) != SQLITE_OK)
    {
        std::fprintf(stderr, "sqlite3_exec(COMMIT) failed: %s\n", err);
        sqlite3_free(err);
        sqlite3_close(db);
        return false;
    }
    sqlite3_close(db);

    std::printf("  db ready: %.0f ms, %ld bytes\n", elapsed_ms(t0),
                file_size(db_path));
    return true;
}

} // namespace

int main(int argc, char **argv)
{
    const char *out_dir = "out";
    int rows = 20000;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--rows") == 0 && i + 1 < argc)
        {
            rows = std::atoi(argv[++i]);
            if (rows < 1)
            {
                std::printf("invalid --rows value\n");
                return 2;
            }
        }
        else if (i == 1 && argv[i][0] != '-')
        {
            out_dir = argv[i];
        }
    }

    if (!sample_util::ensure_dir(out_dir))
    {
        std::printf("failed to create output dir: %s\n", out_dir);
        return 1;
    }

    // The generated db lives in the output dir (the exe dir may be
    // read-only, e.g. an installed binary).
    const std::string db_path = std::string(out_dir) + "/scale_data.db";
    if (!generate_db(db_path, rows))
        return 1;

    sc_report_t report = sc_report_open();
    if (report == nullptr)
    {
        std::printf("failed to open report\n");
        return 1;
    }

    int rc = sc_report_load_file(
        report, sample_util::resource(argv[0], "14_scale.xml").c_str());
    std::printf("load = %d (%s)\n", rc, sc_report_last_error(report));
    if (rc != SC_OK)
    {
        sc_report_close(report);
        return 1;
    }

    rc = sc_report_add_datasource_sqlite_file(
        report, "orders", db_path.c_str(),
        "SELECT id, customer, amount, created FROM orders");
    std::printf("add_datasource_sqlite_file = %d (%s)\n", rc,
                sc_report_last_error(report));
    if (rc != SC_OK)
    {
        sc_report_close(report);
        return 1;
    }

    auto t0 = std::chrono::steady_clock::now();
    rc = sc_report_render(report);
    const double render_ms = elapsed_ms(t0);
    std::printf("render = %d, pages = %d (%.0f ms) (%s)\n", rc,
                sc_report_page_count(report), render_ms,
                sc_report_last_error(report));
    if (rc != SC_OK)
    {
        sc_report_close(report);
        return 1;
    }

    t0 = std::chrono::steady_clock::now();
    const std::string pdf_path = std::string(out_dir) + "/14_scale.pdf";
    rc = sc_report_export_pdf(report, pdf_path.c_str());
    const double pdf_ms = elapsed_ms(t0);
    std::printf("export_pdf = %d (%.0f ms, %ld bytes) (%s)\n", rc, pdf_ms,
                file_size(pdf_path), sc_report_last_error(report));

    sc_report_close(report);
    return 0;
}
