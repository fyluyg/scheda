//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        main.cpp
/// \brief       Sample 05: SQLite data source through the public C ABI.
///
///              Loads the bundled template and registers the "customers"
///              data source from a SQLite database file via
///              sc_report_add_datasource_sqlite_file, then renders and
///              exports SVG + PDF + HTML.
///
///              Usage: sample_07_sqlite [out_dir]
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
#include "scheda.h"

#include "sample_util.hpp"

#include <cstdio>

namespace {

} // namespace

int main(int argc, char **argv)
{
    const char *out_dir = argc > 1 ? argv[1] : "out";

    sc_report_t report = sc_report_open();
    if (report == nullptr)
    {
        std::printf("failed to open report\n");
        return 1;
    }

    int rc = sc_report_load_file(
        report, sample_util::resource(argv[0], "07_sqlite.xml").c_str());
    std::printf("load = %d (%s)\n", rc, sc_report_last_error(report));
    if (rc != SC_OK)
    {
        sc_report_close(report);
        return 1;
    }

    rc = sc_report_set_cjk_font_path(report, sample_util::cjk_font().c_str());
    std::printf("set_cjk_font_path = %d (%s)\n", rc, sc_report_last_error(report));

    rc = sc_report_add_datasource_sqlite_file(
        report, "customers", sample_util::resource(argv[0], "data.db").c_str(),
        "SELECT id, name, addr, telephone FROM customer");
    std::printf("add_sqlite_datasource = %d (%s)\n", rc,
                sc_report_last_error(report));
    if (rc != SC_OK)
    {
        sc_report_close(report);
        return 1;
    }

    rc = sc_report_render(report);
    std::printf("render = %d, pages = %d (%s)\n", rc,
                sc_report_page_count(report), sc_report_last_error(report));
    if (rc != SC_OK)
    {
        sc_report_close(report);
        return 1;
    }

    if (!sample_util::ensure_dir(out_dir))
    {
        std::printf("failed to create output dir: %s\n", out_dir);
        sc_report_close(report);
        return 1;
    }

    rc = sc_report_export_svg(report, out_dir, "07_sqlite");
    std::printf("export_svg = %d (%s)\n", rc, sc_report_last_error(report));

    char pdf_path[512];
    std::snprintf(pdf_path, sizeof(pdf_path), "%s/report.pdf", out_dir);
    rc = sc_report_export_pdf(report, pdf_path);
    std::printf("export_pdf = %d (%s)\n", rc, sc_report_last_error(report));

    char html_path[512];
    std::snprintf(html_path, sizeof(html_path), "%s/report.html", out_dir);
    rc = sc_report_export_html(report, html_path);
    std::printf("export_html = %d (%s)\n", rc, sc_report_last_error(report));

    sc_report_close(report);
    return 0;
}
