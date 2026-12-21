//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        main.cpp
/// \brief       Sample 29: PostgreSQL data source declared in the template.
///
///              The bundled template carries
///              <Connection driver="postgresql"> and a <Query>; the
///              engine connects and runs the query lazily at render time
///              (loading only parses the template, 5 s connect timeout),
///              so no data source is registered from code here.
///              (For code-side registration use
///              sc_report_add_datasource_postgresql — the same
///              connection + SQL arguments as the MariaDB entry point.)
///              Renders and exports SVG + PDF + HTML.
///
///              The engine must be built with libpq available
///              (SCHEDA_WITH_POSTGRES, enabled automatically by CMake).
///
///              Usage: sample_12_postgresql [out_dir]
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
        report, sample_util::resource(argv[0], "12_postgresql.xml").c_str());
    std::printf("load = %d (%s)\n", rc, sc_report_last_error(report));
    if (rc != SC_OK)
    {
        sc_report_close(report);
        return 1;
    }

    rc = sc_report_set_cjk_font_path(report, sample_util::cjk_font().c_str());
    std::printf("set_cjk_font_path = %d (%s)\n", rc, sc_report_last_error(report));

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

    rc = sc_report_export_svg(report, out_dir, "12_postgresql");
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
