//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        main.cpp
/// \brief       Sample 06: MariaDB data source, both usage patterns.
///
///              Default (no template argument) renders 10_mariadb.xml and
///              registers the "customers" data source from a MariaDB
///              server through the C ABI
///              (sc_report_add_datasource_mariadb). Passing
///              "10_mariadb_embedded.xml" renders the template-declared variant:
///              the template carries <Connection driver="mariadb"> and a
///              <Query>, and the engine connects lazily at render time
///              (loading only parses the template), so no data source is
///              registered from code.
///
///              Usage: sample_10_mariadb [out_dir] [template]
///
/// \version     v0.2.0
/// \author      fylu
/// \date        2026-12-12
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-12 | 0.1.0 | fylu | Initial version
/// 2026-12-14 | 0.2.0 | fylu | Merged with sample 10 (template-declared
///                            Connection/Query variant, selectable via argv[2])
//********************************************************************
#include "scheda.h"

#include "sample_util.hpp"

#include <cstdio>
#include <cstring>
#include <string>

namespace {

// Default connection for the code-registered variant. Adjust to your own
// server; the template-declared variant (10_mariadb_embedded.xml) carries its own
// <Connection> instead.
const char *k_host = "127.0.0.1";
const unsigned int k_port = 3306;
const char *k_user = "root";
const char *k_password = "123456";
const char *k_database = "db_test";

} // namespace

int main(int argc, char **argv)
{
    const char *out_dir = argc > 1 ? argv[1] : "out";
    const char *tpl = argc > 2 ? argv[2] : "10_mariadb.xml";

    sc_report_t report = sc_report_open();
    if (report == nullptr)
    {
        std::printf("failed to open report\n");
        return 1;
    }

    int rc = sc_report_load_file(
        report, sample_util::resource(argv[0], tpl).c_str());
    std::printf("load = %d (%s)\n", rc, sc_report_last_error(report));
    if (rc != SC_OK)
    {
        sc_report_close(report);
        return 1;
    }

    rc = sc_report_set_cjk_font_path(report, sample_util::cjk_font().c_str());
    std::printf("set_cjk_font_path = %d (%s)\n", rc, sc_report_last_error(report));

    // The code-registered variant needs the data source injected from
    // here; the template-declared variant (10_mariadb_embedded.xml) connects
    // through its own <Connection>/<Query> while rendering.
    if (std::strstr(tpl, "10_mariadb.xml") != nullptr)
    {
        rc = sc_report_add_datasource_mariadb(
            report, "customers", k_host, k_port, k_user, k_password,
            k_database, "SELECT id, name, addr, telephone FROM customer");
        std::printf("add_mariadb_datasource = %d (%s)\n", rc,
                    sc_report_last_error(report));
        if (rc != SC_OK)
        {
            sc_report_close(report);
            return 1;
        }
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

    // Export under the template's own base name so both variants can run
    // into the same directory without overwriting each other.
    std::string base = tpl;
    const std::size_t dot = base.find_last_of('.');
    if (dot != std::string::npos)
        base.resize(dot);

    rc = sc_report_export_svg(report, out_dir, base.c_str());
    std::printf("export_svg = %d (%s)\n", rc, sc_report_last_error(report));

    rc = sc_report_export_pdf(
        report, (std::string(out_dir) + "/" + base + ".pdf").c_str());
    std::printf("export_pdf = %d (%s)\n", rc, sc_report_last_error(report));

    rc = sc_report_export_html(
        report, (std::string(out_dir) + "/" + base + ".html").c_str());
    std::printf("export_html = %d (%s)\n", rc, sc_report_last_error(report));

    sc_report_close(report);
    return 0;
}
