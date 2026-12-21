//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        main.cpp
/// \brief       Sample 01: the basics in one report - static text, report
///              variables, a Data band and page chrome.
///
///              Merges the former 01_static_text / 02_data_band /
///              03_variables / 04_page_chrome samples: a callback data
///              source feeds 60 rows into the Data band (three pages, so
///              the PageHeader/PageFooter repetition and the $V{page} /
///              $V{pageCount} counters are visible), the `title` variable
///              reaches the template via sc_report_set_variable, and the
///              ReportHeader holds plain static text.
///
///              Usage: sample_01_basics [out_dir]
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-17
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-17 | 0.1.0 | fylu | Initial version (01-04 merged: static
///                            text + data band + variables + page chrome)
//********************************************************************
#include "scheda.h"

#include "sample_util.hpp"

#include <cstdio>
#include <cstring>

namespace {

/// Enough rows to span three pages: the PageHeader/PageFooter repeat and
/// the $V{page} / $V{pageCount} counters only become visible past page 1.
constexpr int k_rows = 60;

struct data_source
{
    int idx = -1;
    char value[32];
};

int next_cb(void *user_data)
{
    data_source *d = static_cast<data_source *>(user_data);
    if (d->idx + 1 < k_rows)
    {
        ++d->idx;
        return 0;
    }
    return 1;
}

const char *value_cb(void *user_data, const char *column)
{
    data_source *d = static_cast<data_source *>(user_data);
    if (std::strcmp(column, "name") == 0)
    {
        std::snprintf(d->value, sizeof(d->value), "Item %02d", d->idx + 1);
        return d->value;
    }
    return "";
}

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
        report, sample_util::resource(argv[0], "01_basics.xml").c_str());
    std::printf("load = %d (%s)\n", rc, sc_report_last_error(report));
    if (rc != SC_OK)
    {
        sc_report_close(report);
        return 1;
    }

    // Report variable: consumed by the template as $V{title} (page header).
    sc_report_set_variable(report, "title", "Basics Sample");

    data_source ds;
    sc_datasource_callbacks_t cb = {};
    cb.user_data = &ds;
    cb.next = next_cb;
    cb.value = value_cb;
    rc = sc_report_add_datasource(report, "items", &cb);
    std::printf("add_datasource = %d (%s)\n", rc, sc_report_last_error(report));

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

    rc = sc_report_export_svg(report, out_dir, "01_basics");
    std::printf("export_svg = %d (%s)\n", rc, sc_report_last_error(report));

    char path[512];
    std::snprintf(path, sizeof(path), "%s/01_basics.pdf", out_dir);
    rc = sc_report_export_pdf(report, path);
    std::printf("export_pdf = %d (%s)\n", rc, sc_report_last_error(report));

    std::snprintf(path, sizeof(path), "%s/01_basics.html", out_dir);
    rc = sc_report_export_html(report, path);
    std::printf("export_html = %d (%s)\n", rc, sc_report_last_error(report));

    sc_report_close(report);
    return 0;
}
