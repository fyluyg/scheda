//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        main.cpp
/// \brief       Sample 21: stage-F features (watermark, running totals,
///              conditional highlighting).
///
///              Renders the template against an inline JSON data source,
///              then exports SVG (interactive), PDF and PNG outputs.
///
///              Usage: sample_37_features [out_dir]
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-13
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-13 | 0.1.0 | fylu | Initial version
//********************************************************************
#include "scheda.h"

#include "sample_util.hpp"

#include <cstdio>

namespace {

} // namespace

int main(int argc, char **argv)
{
    const char *out_dir = argc > 1 ? argv[1] : "out";
    if (!sample_util::ensure_dir(out_dir))
    {
        std::printf("failed to create output dir: %s\n", out_dir);
        return 1;
    }

    sc_report_t report = sc_report_open();
    if (report == nullptr)
    {
        std::printf("failed to open report\n");
        return 1;
    }

    const std::string tmpl =
        sample_util::resource(argv[0], "37_features.xml");

    int rc = sc_report_load_file(report, tmpl.c_str());
    std::printf("load = %d (%s)\n", rc, sc_report_last_error(report));
    if (rc != SC_OK)
    {
        sc_report_close(report);
        return 1;
    }

    // Includes one negative amount (red/bold rule) and one above 20
    // (green/italic rule) to exercise both highlight rules.
    rc = sc_report_add_datasource_json(
        report, "items",
        R"([{"name":"Widget","amount":12.50},
            {"name":"Gadget","amount":-3.25},
            {"name":"Sprocket","amount":27.80},
            {"name":"Gizmo","amount":8.00},
            {"name":"Doohickey","amount":15.75}])",
        0);
    std::printf("add_datasource_json = %d (%s)\n", rc,
                sc_report_last_error(report));

    rc = sc_report_render(report);
    std::printf("render = %d, pages = %d (%s)\n", rc,
                sc_report_page_count(report), sc_report_last_error(report));
    if (rc != SC_OK)
    {
        sc_report_close(report);
        return 1;
    }

    rc = sc_report_export_svg(report, out_dir, "37_features");
    std::printf("export_svg = %d (%s)\n", rc, sc_report_last_error(report));

    char pdf_path[512];
    std::snprintf(pdf_path, sizeof(pdf_path), "%s/37_features.pdf", out_dir);
    rc = sc_report_export_pdf(report, pdf_path);
    std::printf("export_pdf = %d (%s)\n", rc, sc_report_last_error(report));

    rc = sc_report_export_png(report, out_dir, 0, "37_features");
    std::printf("export_png = %d (%s)\n", rc, sc_report_last_error(report));

    sc_report_close(report);
    std::printf("sample_37_features: %s\n", rc == SC_OK ? "ok" : "failed");
    return rc == SC_OK ? 0 : 1;
}
