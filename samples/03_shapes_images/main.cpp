//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        main.cpp
/// \brief       Sample 03: shapes + images through the public C ABI.
///
///              Renders a template with Shape items (lines/rect/ellipse),
///              item borders/background and an Image fed by the `logo`
///              variable (a small inline SVG data URI here).
///
///              Usage: sample_03_shapes_images [out_dir]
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

// A tiny blue rectangle as a self-contained SVG data URI.
const char *k_logo =
    "data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' "
    "width='48' height='32'%3E%3Crect width='48' height='32' "
    "fill='%234285f4'/%3E%3C/svg%3E";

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
        report, sample_util::resource(argv[0], "03_shapes_images.xml").c_str());
    std::printf("load = %d (%s)\n", rc, sc_report_last_error(report));
    if (rc != SC_OK)
    {
        sc_report_close(report);
        return 1;
    }

    sc_report_set_variable(report, "logo", k_logo);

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

    rc = sc_report_export_svg(report, out_dir, "03_shapes_images");
    std::printf("export_svg = %d (%s)\n", rc, sc_report_last_error(report));

    char html_path[512];
    std::snprintf(html_path, sizeof(html_path), "%s/report.html", out_dir);
    rc = sc_report_export_html(report, html_path);
    std::printf("export_html = %d (%s)\n", rc, sc_report_last_error(report));

    sc_report_close(report);
    return 0;
}
