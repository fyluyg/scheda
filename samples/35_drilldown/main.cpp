//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        main.cpp
/// \brief       Sample 35: drill-down navigation (plans E + F).
///
///              Renders the order-list template and the drill target:
///              detail.xml declares a required <Parameter name="order">
///              (dataType="list", options fed by the orders data source),
///              so the headless sample sets it through
///              sc_report_set_parameter before rendering — the same call
///              the viewer performs when a drill URL (?order=A-7) or a
///              parameter-panel form arrives. The exported detail page
///              shows only the drilled order (B-2).
///
///              Usage: sample_35_drilldown [out_dir]
///
/// \version     v0.1.1
/// \author      fylu
/// \date        2026-12-15
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-15 | 0.1.0 | fylu | Initial version (plan F parameter loop)
/// 2026-12-18 | 0.1.1 | fylu | strip_suffix moved to samples/sample_util.hpp
//********************************************************************
#include "scheda.h"

#include "sample_util.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// Portable opendir/readdir (FindFirstFileA on Windows, <dirent.h> on
// POSIX) - shared with samples/common_main.cpp.
#include "demo/dirent_shim.hpp"

namespace {

/// Sorted names of the entries in `dir` ending in `suffix`.
std::vector<std::string> list_with_suffix(const std::string &dir,
                                          const char *suffix)
{
    std::vector<std::string> out;
    DIR *d = opendir(dir.c_str());
    if (d == nullptr)
        return out;
    const std::size_t n = std::strlen(suffix);
    while (struct dirent *e = readdir(d))
    {
        const std::string name = e->d_name;
        if (name.size() < n || name.compare(name.size() - n, n, suffix) != 0)
            continue;
        out.push_back(name);
    }
    closedir(d);
    std::sort(out.begin(), out.end());
    return out;
}

/// Load `tpl`, register the data files, render and export everything.
/// detail.xml carries the required "order" parameter, which the drill URL
/// / parameter panel supplies in the viewer; the headless run sets it to
/// B-2 so the export shows a single filtered row.
/// \return 0 on success, 1 on any failure (the loop keeps going).
int run_template(const std::string &dir, const std::string &tpl,
                 const std::vector<std::string> &data_files,
                 const std::string &out_dir)
{
    sc_report_t report = sc_report_open();
    if (report == nullptr)
    {
        std::printf("[%s] failed to open report\n", tpl.c_str());
        return 1;
    }

    int rc = sc_report_load_file(report, (dir + "/" + tpl).c_str());
    std::printf("[%s] load = %d (%s)\n", tpl.c_str(), rc,
                sc_report_last_error(report));
    if (rc != SC_OK)
    {
        sc_report_close(report);
        return 1;
    }

    const std::string font = sample_util::cjk_font();
    if (!font.empty())
        sc_report_set_cjk_font_path(report, font.c_str());

    for (const std::string &f : data_files)
    {
        rc = sc_report_add_datasource_json_file(
            report, sample_util::strip_suffix(f).c_str(),
            (dir + "/" + f).c_str());
        std::printf("[%s] add_json_file(%s) = %d (%s)\n", tpl.c_str(),
                    f.c_str(), rc, sc_report_last_error(report));
        if (rc != SC_OK)
        {
            sc_report_close(report);
            return 1;
        }
    }

    if (tpl == "detail.xml")
    {
        rc = sc_report_set_parameter(report, "order", "B-2");
        std::printf("[%s] set_parameter(order, B-2) = %d (%s)\n", tpl.c_str(),
                    rc, sc_report_last_error(report));
        if (rc != SC_OK)
        {
            sc_report_close(report);
            return 1;
        }
    }

    rc = sc_report_render(report);
    std::printf("[%s] render = %d, pages = %d (%s)\n", tpl.c_str(), rc,
                sc_report_page_count(report), sc_report_last_error(report));
    if (rc != SC_OK)
    {
        sc_report_close(report);
        return 1;
    }

    const std::string base = sample_util::strip_suffix(tpl);
    rc = sc_report_export_svg(report, out_dir.c_str(), base.c_str());
    std::printf("[%s] export_svg = %d (%s)\n", tpl.c_str(), rc,
                sc_report_last_error(report));

    rc = sc_report_export_pdf(report, (out_dir + "/" + base + ".pdf").c_str());
    std::printf("[%s] export_pdf = %d (%s)\n", tpl.c_str(), rc,
                sc_report_last_error(report));

    rc = sc_report_export_html(report,
                               (out_dir + "/" + base + ".html").c_str());
    std::printf("[%s] export_html = %d (%s)\n", tpl.c_str(), rc,
                sc_report_last_error(report));

    sc_report_close(report);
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
    const std::vector<std::string> templates = list_with_suffix(dir, ".xml");
    const std::vector<std::string> data_files = list_with_suffix(dir, ".json");

    if (templates.empty())
    {
        std::printf("no *.xml template found next to the executable\n");
        return 1;
    }

    int failed = 0;
    for (const std::string &tpl : templates)
        failed += run_template(dir, tpl, data_files, out_dir);
    return failed == 0 ? 0 : 1;
}
