//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        main.cpp
/// \brief       Sample 39: the three Image `source` forms side by side.
///
///              URL / local file / base64 data URI. The local PNG shipped
///              next to the executable is resolved through
///              sample_util::resource and handed to the template as the
///              $V{local_img} variable; the URL and the data URI are
///              declared inside the template itself.
///
///              Exports SVG + PDF + HTML + PNG (built-in backend) so the
///              per-backend behaviour of each source form is observable:
///              PDF embeds local + base64 and skips the URL with a
///              warning (expected); HTML/SVG pass all three through (the
///              URL needs network); the built-in PNG exporter decodes the
///              PNG sources (file + base64) and skips the URL like PDF.
///
///              Usage: sample_04_image_sources [out_dir]
///
/// \version     v0.1.1
/// \author      fylu
/// \date        2026-12-16
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-16 | 0.1.0 | fylu | Initial version
/// 2026-12-16 | 0.1.1 | fylu | PNG caveat removed: the built-in raster
///                            backend draws PNG images (png_image.cpp)
//********************************************************************
#include "scheda.h"

#include "sample_util.hpp"

#include <cstdio>
#include <string>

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
        report, sample_util::resource(argv[0], "04_image_sources.xml").c_str());
    std::printf("load = %d (%s)\n", rc, sc_report_last_error(report));
    if (rc != SC_OK)
    {
        sc_report_close(report);
        return 1;
    }

    const std::string font = sample_util::cjk_font();
    if (!font.empty())
        sc_report_set_cjk_font_path(report, font.c_str());

    // The template resolves source="$V{local_img}" at render time; the
    // variable carries the absolute path of the PNG copied next to the
    // executable (see the CMake helper in samples/CMakeLists.txt).
    rc = sc_report_set_variable(
        report, "local_img",
        sample_util::resource(argv[0], "local_fish.png").c_str());
    std::printf("set_variable(local_img) = %d (%s)\n", rc,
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

    rc = sc_report_export_svg(report, out_dir, "04_image_sources");
    std::printf("export_svg = %d (%s)\n", rc, sc_report_last_error(report));

    char path[512];
    std::snprintf(path, sizeof(path), "%s/04_image_sources.pdf", out_dir);
    rc = sc_report_export_pdf(report, path);
    std::printf("export_pdf = %d (%s)  [URL image skipped with a warning "
                "is expected]\n", rc, sc_report_last_error(report));

    std::snprintf(path, sizeof(path), "%s/04_image_sources.html", out_dir);
    rc = sc_report_export_html(report, path);
    std::printf("export_html = %d (%s)\n", rc, sc_report_last_error(report));

    rc = sc_report_export_png(report, out_dir, 96, "04_image_sources");
    std::printf("export_png = %d (%s)  [URL image skipped with a warning "
                "is expected]\n", rc, sc_report_last_error(report));

    sc_report_close(report);
    return 0;
}
