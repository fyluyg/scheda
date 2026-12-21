//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        main.cpp
/// \brief       Sample 26: the golden sample — one template rendered by
///              every backend.
///
///              Loads 42_golden.xml, feeds the "golden" model data source
///              and the "gimg" PNG data URI, renders once, prints the
///              layout signature (page count + primitive counts) and
///              exports PDF / SVG / PNG / HTML. tests/test_golden.cpp
///              asserts the same signature and each backend's output.
///
///              Usage: sample_42_golden [out_dir]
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

/// A 1x1 red PNG (8-bit RGB, stored deflate block) as a data URI. The
/// golden template embeds it three times (one per data row).
const char *k_gimg =
    "data:image/png;base64,"
    "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAIAAACQd1PeAAAAD0lEQVR4AQEEAPv/"
    "AP8AAAMBAQCNHeWCAAAAAElFTkSuQmCC";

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
        report, sample_util::resource(argv[0], "42_golden.xml").c_str());
    std::printf("load = %d (%s)\n", rc, sc_report_last_error(report));
    if (rc != SC_OK)
    {
        sc_report_close(report);
        return 1;
    }

    const sc_datasource_column_t columns[] = {
        {"item", SC_COL_STRING},
        {"amount", SC_COL_NUMBER},
    };
    rc = sc_report_add_datasource_model(report, "golden", columns, 2);
    std::printf("add_datasource_model = %d (%s)\n", rc,
                sc_report_last_error(report));
    if (rc != SC_OK)
    {
        sc_report_close(report);
        return 1;
    }
    static const char *const rows[] = {
        "{\"item\":\"Apple\",\"amount\":10}",
        "{\"item\":\"Banana\",\"amount\":20}",
        "{\"item\":\"Cherry\",\"amount\":30}",
    };
    for (const char *row : rows)
    {
        rc = sc_datasource_model_add_row_json(report, "golden", row, 0);
        if (rc < 0)
        {
            std::printf("add_row_json = %d (%s)\n", rc,
                        sc_report_last_error(report));
            sc_report_close(report);
            return 1;
        }
    }
    std::printf("rows = %d\n", 3);

    rc = sc_report_set_variable(report, "gimg", k_gimg);
    std::printf("set_variable = %d (%s)\n", rc, sc_report_last_error(report));

    rc = sc_report_render(report);
    std::printf("render = %d (%s)\n", rc, sc_report_last_error(report));
    if (rc != SC_OK)
    {
        sc_report_close(report);
        return 1;
    }

    // Layout signature: pages + the primitive counts exposed by the page
    // C ABI (barcodes/charts are asserted in tests/test_golden.cpp, which
    // drives the C++ layout layer directly). Keep in sync with that test.
    const int pages = sc_report_page_count(report);
    std::printf("pages = %d\n", pages);
    for (int i = 0; i < pages; ++i)
    {
        sc_page_t page = sc_report_page(report, i);
        std::printf("page %d: texts=%d shapes=%d images=%d\n", i,
                    sc_page_text_count(page), sc_page_shape_count(page),
                    sc_page_image_count(page));
    }

    if (!sample_util::ensure_dir(out_dir))
    {
        std::printf("failed to create output dir: %s\n", out_dir);
        sc_report_close(report);
        return 1;
    }

    char pdf_path[512];
    std::snprintf(pdf_path, sizeof(pdf_path), "%s/golden.pdf", out_dir);
    rc = sc_report_export_pdf(report, pdf_path);
    std::printf("export_pdf = %d (%s)\n", rc, sc_report_last_error(report));

    rc = sc_report_export_svg(report, out_dir, "golden");
    std::printf("export_svg = %d (%s)\n", rc, sc_report_last_error(report));

    rc = sc_report_export_png(report, out_dir, 96, "golden");
    std::printf("export_png = %d (%s)\n", rc, sc_report_last_error(report));

    char html_path[512];
    std::snprintf(html_path, sizeof(html_path), "%s/golden.html", out_dir);
    rc = sc_report_export_html(report, html_path);
    std::printf("export_html = %d (%s)\n", rc, sc_report_last_error(report));

    sc_report_close(report);
    return 0;
}
