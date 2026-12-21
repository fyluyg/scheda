//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        main.cpp
/// \brief       Sample 18: in-memory model data source.
///
///              Registers a typed table through the model data source C ABI
///              (sc_report_add_datasource_model with a column schema, then
///              sc_datasource_model_add_row / _add_row_json), so numbers
///              stay numeric for the $V{sum()} grand total.
///
///              Usage: sample_13_model_data [out_dir]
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

    sc_report_t report = sc_report_open();
    if (report == nullptr)
    {
        std::printf("failed to open report\n");
        return 1;
    }

    int rc = sc_report_load_file(
        report, sample_util::resource(argv[0], "13_model_data.xml").c_str());
    std::printf("load = %d (%s)\n", rc, sc_report_last_error(report));
    if (rc != SC_OK)
    {
        sc_report_close(report);
        return 1;
    }

    // Typed schema: name is text, qty a number, active a bool. Numbers
    // injected through sc_datasource_model_add_row are parsed (not kept as
    // strings), so $V{sum(qty)} aggregates them numerically.
    const sc_datasource_column_t columns[] = {
        {"name", SC_COL_STRING},
        {"qty", SC_COL_NUMBER},
        {"active", SC_COL_BOOL},
    };
    rc = sc_report_add_datasource_model(report, "items", columns, 3);
    std::printf("add_datasource_model = %d (%s)\n", rc,
                sc_report_last_error(report));
    if (rc != SC_OK)
    {
        sc_report_close(report);
        return 1;
    }

    const char *r0[] = {"Alice", "3", "true"};
    const char *r1[] = {"Bob", "4.5", "false"};
    const char *r2[] = {"Carol", "7", "true"};
    std::printf("row = %d\n",
                sc_datasource_model_add_row(report, "items", r0, 3));
    std::printf("row = %d\n",
                sc_datasource_model_add_row(report, "items", r1, 3));
    std::printf("row = %d\n",
                sc_datasource_model_add_row(report, "items", r2, 3));
    // A JSON row keeps its native types as well.
    std::printf("row = %d\n",
                sc_datasource_model_add_row_json(
                    report, "items",
                    R"({"name":"Dave","qty":9.25,"active":true})", 0));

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

    rc = sc_report_export_svg(report, out_dir, "13_model_data");
    std::printf("export_svg = %d (%s)\n", rc, sc_report_last_error(report));

    char html_path[512];
    std::snprintf(html_path, sizeof(html_path), "%s/report.html", out_dir);
    rc = sc_report_export_html(report, html_path);
    std::printf("export_html = %d (%s)\n", rc, sc_report_last_error(report));

    sc_report_close(report);
    return 0;
}
