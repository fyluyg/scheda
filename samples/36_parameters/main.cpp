//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        main.cpp
/// \brief       Sample 36: report parameters (plan F).
///
///              Renders the parameterised template twice with one
///              sc_report_t handle: first with the template defaults
///              (no set_parameter calls), then with every parameter
///              overridden through sc_report_set_parameter (title,
///              region list value, numeric minQty). Each pass exports
///              SVG + PDF + HTML under its own prefix so the effect of
///              the $P{} substitution and the band printWhen filter is
///              visible side by side. The viewer uses the same C ABI
///              calls when a parameter-panel form or a drill URL
///              arrives.
///
///              Usage: sample_36_parameters [out_dir]
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-15
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-15 | 0.1.0 | fylu | Initial version
//********************************************************************
#include "scheda.h"

#include "sample_util.hpp"

#include <cstdio>
#include <cstring>
#include <string>

namespace {

/// Render + export under `prefix`. \return 0 on success, 1 on failure.
int render_and_export(sc_report_t report, const std::string &out_dir,
                      const std::string &prefix)
{
    const int rc = sc_report_render(report);
    std::printf("[%s] render = %d, pages = %d (%s)\n", prefix.c_str(), rc,
                sc_report_page_count(report), sc_report_last_error(report));
    if (rc != SC_OK)
        return 1;

    int out = sc_report_export_svg(report, out_dir.c_str(), prefix.c_str());
    std::printf("[%s] export_svg = %d (%s)\n", prefix.c_str(), out,
                sc_report_last_error(report));

    out = sc_report_export_pdf(report, (out_dir + "/" + prefix + ".pdf").c_str());
    std::printf("[%s] export_pdf = %d (%s)\n", prefix.c_str(), out,
                sc_report_last_error(report));

    out = sc_report_export_html(report,
                                (out_dir + "/" + prefix + ".html").c_str());
    std::printf("[%s] export_html = %d (%s)\n", prefix.c_str(), out,
                sc_report_last_error(report));
    return 0;
}

} // namespace

int main(int argc, char **argv)
{
    const char *out_dir = argc > 1 ? argv[1] : "out";
    if (!sample_util::ensure_dir(out_dir))
    {
        std::printf("failed to create output dir: %s\n", out_dir);
        return 1;
    }

    const std::string dir = sample_util::exe_dir(argv[0]);

    sc_report_t report = sc_report_open();
    if (report == nullptr)
    {
        std::printf("failed to open report\n");
        return 1;
    }

    int failed = 0;
    int rc = sc_report_load_file(report, (dir + "/36_parameters.xml").c_str());
    std::printf("load = %d (%s)\n", rc, sc_report_last_error(report));
    failed += rc != SC_OK;

    const std::string font = sample_util::cjk_font();
    if (!font.empty())
        sc_report_set_cjk_font_path(report, font.c_str());

    rc = sc_report_add_datasource_json_file(report, "sales",
                                            (dir + "/sales.json").c_str());
    std::printf("add_json_file(sales) = %d (%s)\n", rc,
                sc_report_last_error(report));
    failed += rc != SC_OK;

    rc = sc_report_add_datasource_json_file(report, "regions",
                                            (dir + "/regions.json").c_str());
    std::printf("add_json_file(regions) = %d (%s)\n", rc,
                sc_report_last_error(report));
    failed += rc != SC_OK;

    // Pass 1: template defaults (title=Orders, region=East, minQty=0).
    failed += render_and_export(report, out_dir, "36_parameters_default");

    // Pass 2: the same handle with every parameter overridden — the West
    // region at minQty 5 keeps only the qty-6 coffee row.
    rc = sc_report_set_parameter(report, "title", "Orders - West");
    std::printf("set_parameter(title) = %d (%s)\n", rc,
                sc_report_last_error(report));
    failed += rc != SC_OK;
    rc = sc_report_set_parameter(report, "region", "West");
    std::printf("set_parameter(region) = %d (%s)\n", rc,
                sc_report_last_error(report));
    failed += rc != SC_OK;
    rc = sc_report_set_parameter(report, "minQty", "5");
    std::printf("set_parameter(minQty) = %d (%s)\n", rc,
                sc_report_last_error(report));
    failed += rc != SC_OK;

    failed += render_and_export(report, out_dir, "36_parameters_west");

    sc_report_close(report);
    return failed == 0 ? 0 : 1;
}
