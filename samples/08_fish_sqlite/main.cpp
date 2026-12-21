//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        main.cpp
/// \brief       Sample 40: images stored in SQLite (BLOB) served to the
///              report.
///
///              fish.db holds 10 fish as PNG BLOBs (plus name/desc, see
///              gen_fish.py). The engine's SQLite data source reads BLOB
///              columns through sqlite3_column_blob and emits them as
///              base64 text (src/data/sqlite.cpp 0.1.1), so the template
///              renders <Image source="data:image/png;base64,$D{image}">
///              per row — no host-side bridge, no sibling JSON needed.
///              The generic viewer (demos/viewer) binds fish.db the same
///              way and shows the images too.
///
///              Usage: sample_08_fish_sqlite [out_dir]
///
/// \version     v0.2.0
/// \author      fylu
/// \date        2026-12-16
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-16 | 0.2.0 | fylu | Engine SQLite data source emits BLOB
///                            columns as base64, so the host-side BLOB
///                            bridge and the fish.json sibling binding
///                            are removed: the sample binds fish.db
///                            directly, like sample 08
/// 2026-12-16 | 0.1.1 | fylu | Data binding follows the viewer sibling
///                            convention (named-after-datasource JSON next
///                            to the template takes precedence, the same
///                            JSON the viewer prefers over fish.db)
/// 2026-12-16 | 0.1.2 | fylu | PNG caveat removed: the built-in raster
///                            backend draws the fish images (png_image.cpp)
/// 2026-12-16 | 0.1.0 | fylu | Initial version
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

    const std::string template_path =
        sample_util::resource(argv[0], "08_fish_sqlite.xml");
    int rc = sc_report_load_file(report, template_path.c_str());
    std::printf("load = %d (%s)\n", rc, sc_report_last_error(report));
    if (rc != SC_OK)
    {
        sc_report_close(report);
        return 1;
    }

    const std::string font = sample_util::cjk_font();
    if (!font.empty())
        sc_report_set_cjk_font_path(report, font.c_str());

    // Bind fish.db to the declared "fish" datasource. BLOB columns reach
    // the template as base64 text (engine sqlite data source), which the
    // template wraps in a data-URI prefix.
    rc = sc_report_add_datasource_sqlite_file(
        report, "fish", sample_util::resource(argv[0], "fish.db").c_str(),
        "SELECT id, name, desc, image FROM fish");
    std::printf("add_datasource_sqlite_file = %d (%s)\n", rc,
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

    rc = sc_report_export_svg(report, out_dir, "08_fish_sqlite");
    std::printf("export_svg = %d (%s)\n", rc, sc_report_last_error(report));

    char path[512];
    std::snprintf(path, sizeof(path), "%s/08_fish_sqlite.pdf", out_dir);
    rc = sc_report_export_pdf(report, path);
    std::printf("export_pdf = %d (%s)\n", rc, sc_report_last_error(report));

    std::snprintf(path, sizeof(path), "%s/08_fish_sqlite.html", out_dir);
    rc = sc_report_export_html(report, path);
    std::printf("export_html = %d (%s)\n", rc, sc_report_last_error(report));

    rc = sc_report_export_png(report, out_dir, 96, "08_fish_sqlite");
    std::printf("export_png = %d (%s)\n", rc, sc_report_last_error(report));

    sc_report_close(report);
    return 0;
}
