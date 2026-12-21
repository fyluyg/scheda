//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        main.cpp
/// \brief       Sample 16: SubReport item. Each order row embeds the
///              external template `28_subreport_detail.xml`, rendered
///              against the named `details` data source and clipped into
///              the item box.
///
///              Usage: sample_28_subreport [out_dir]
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
/// 2026-12-18 | 0.1.1 | fylu | chdir folded into common/plat/plat_util.hpp
//********************************************************************
#include "scheda.h"

#include "sample_util.hpp"

#include <cstdio>

namespace {

} // namespace

int main(int argc, char **argv)
{
    // The SubReport item references the child template by a relative path;
    // resolve it against the directory that also holds this executable.
    if (!scheda::plat::chdir(sample_util::exe_dir(argv[0])))
    {
        std::printf("failed to chdir to the executable directory\n");
        return 1;
    }

    const char *out_dir = argc > 1 ? argv[1] : "out";

    sc_report_t report = sc_report_open();
    if (report == nullptr)
    {
        std::printf("failed to open report\n");
        return 1;
    }

    int rc = sc_report_load_file(
        report, sample_util::resource(argv[0], "28_subreport.xml").c_str());
    std::printf("load = %d (%s)\n", rc, sc_report_last_error(report));
    if (rc != SC_OK)
    {
        sc_report_close(report);
        return 1;
    }

    rc = sc_report_add_datasource_json_file(
        report, "orders", sample_util::resource(argv[0], "orders.json").c_str());
    std::printf("add orders = %d (%s)\n", rc, sc_report_last_error(report));
    if (rc != SC_OK)
    {
        sc_report_close(report);
        return 1;
    }

    rc = sc_report_add_datasource_json_file(
        report, "details",
        sample_util::resource(argv[0], "details.json").c_str());
    std::printf("add details = %d (%s)\n", rc, sc_report_last_error(report));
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

    rc = sc_report_export_svg(report, out_dir, "28_subreport");
    std::printf("export_svg = %d (%s)\n", rc, sc_report_last_error(report));

    char pdf_path[512];
    std::snprintf(pdf_path, sizeof(pdf_path), "%s/report.pdf", out_dir);
    rc = sc_report_export_pdf(report, pdf_path);
    std::printf("export_pdf = %d (%s)\n", rc, sc_report_last_error(report));

    sc_report_close(report);
    return 0;
}
