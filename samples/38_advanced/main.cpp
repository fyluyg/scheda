//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        main.cpp
/// \brief       Sample 20: stage-E features.
///
///              Renders the same template twice — once in the default
///              language, once with sc_report_set_language("zh") — showing
///              style inheritance, translation and anchored items, then
///              spools the report through sc_report_print (dryRun, so no
///              printer is required).
///
///              Usage: sample_38_advanced [out_dir]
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

int run_report(const char *template_path, const char *language,
               const char *out_dir, const char *base)
{
    sc_report_t report = sc_report_open();
    if (report == nullptr)
    {
        std::printf("failed to open report\n");
        return 1;
    }

    int rc = sc_report_load_file(report, template_path);
    std::printf("[%s] load = %d (%s)\n", base, rc,
                sc_report_last_error(report));
    if (rc != SC_OK)
    {
        sc_report_close(report);
        return 1;
    }

    rc = sc_report_add_datasource_json(
        report, "items",
        R"([{"name":"Apple","amount":12},
            {"name":"Pear","amount":7},
            {"name":"Kale","amount":4}])",
        0);
    std::printf("[%s] add_datasource_json = %d (%s)\n", base, rc,
                sc_report_last_error(report));

    if (language != nullptr)
    {
        rc = sc_report_set_language(report, language);
        std::printf("[%s] set_language(%s) = %d\n", base, language, rc);
    }

    rc = sc_report_render(report);
    std::printf("[%s] render = %d, pages = %d (%s)\n", base, rc,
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

    rc = sc_report_export_svg(report, out_dir, base);
    std::printf("[%s] export_svg = %d (%s)\n", base, rc,
                sc_report_last_error(report));

    char pdf_path[512];
    std::snprintf(pdf_path, sizeof(pdf_path), "%s/%s.pdf", out_dir, base);
    rc = sc_report_export_pdf(report, pdf_path);
    std::printf("[%s] export_pdf = %d (%s)\n", base, rc,
                sc_report_last_error(report));

    // Spool the report as PDF without touching a real printer.
    char opts[640];
    std::snprintf(opts, sizeof(opts),
                  "{\"dryRun\":true,\"copies\":2,\"output\":\"%s/%s_spool.pdf\"}",
                  out_dir, base);
    rc = sc_report_print(report, opts);
    std::printf("[%s] print(dryRun) = %d (%s)\n", base, rc,
                sc_report_last_error(report));

    sc_report_close(report);
    return rc == SC_OK ? 0 : 1;
}

} // namespace

int main(int argc, char **argv)
{
    const char *out_dir = argc > 1 ? argv[1] : "out";
    const std::string tmpl =
        sample_util::resource(argv[0], "38_advanced.xml");

    int fails = 0;
    fails += run_report(tmpl.c_str(), nullptr, out_dir, "20_en");
    fails += run_report(tmpl.c_str(), "zh", out_dir, "20_zh");
    std::printf("sample_38_advanced: %s\n", fails == 0 ? "ok" : "failed");
    return fails;
}
