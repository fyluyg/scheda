//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        main.cpp
/// \brief       Sample 19: PNG export.
///
///              Renders the mixed Latin/CJK page to PNG bitmaps at 96 dpi
///              (sc_report_export_png, FreeType rasterisation + zlib PNG
///              encoder), alongside SVG/PDF/HTML for comparison.
///
///              Usage: sample_39_png [out_dir]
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
        report, sample_util::resource(argv[0], "39_png.xml").c_str());
    std::printf("load = %d (%s)\n", rc, sc_report_last_error(report));
    if (rc != SC_OK)
    {
        sc_report_close(report);
        return 1;
    }

    // The CJK face is auto-probed (NotoSansCJK on this machine); setting the
    // path explicitly skips the probe. The Latin face falls back to DejaVu.
    rc = sc_report_set_cjk_font_path(
        report, "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc");
    std::printf("set_cjk_font = %d (%s)\n", rc, sc_report_last_error(report));

    rc = sc_report_add_datasource_json(
        report, "items",
        R"([{"name":"Apple","category":"Fruit","amount":12},
            {"name":"Pear","category":"Fruit","amount":7},
            {"name":"Kale","category":"Vegetable","amount":4}])",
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

    if (!sample_util::ensure_dir(out_dir))
    {
        std::printf("failed to create output dir: %s\n", out_dir);
        sc_report_close(report);
        return 1;
    }

    rc = sc_report_export_png(report, out_dir, 96, "39_png");
    std::printf("export_png = %d (%s)\n", rc, sc_report_last_error(report));

    rc = sc_report_export_svg(report, out_dir, "39_png");
    std::printf("export_svg = %d (%s)\n", rc, sc_report_last_error(report));

    char pdf_path[512];
    std::snprintf(pdf_path, sizeof(pdf_path), "%s/report.pdf", out_dir);
    rc = sc_report_export_pdf(report, pdf_path);
    std::printf("export_pdf = %d (%s)\n", rc, sc_report_last_error(report));

    sc_report_close(report);
    return 0;
}
