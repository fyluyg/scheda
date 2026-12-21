//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        main.cpp
/// \brief       Sample 30: programmatic report building.
///
///              Builds a complete report from an empty sc_report_open()
///              handle using only the Designer model API
///              (sc_model_add_band / sc_model_add_item /
///              sc_model_set_prop / sc_model_set_geometry) — no XML or
///              JSON template. The data source is still supplied through
///              the regular sc_report_add_datasource_json_file entry
///              point, and the built model is persisted with
///              sc_report_save_string to show the XML round-trip.
///
///              Usage: sample_40_programmatic [out_dir]
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-14
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-14 | 0.1.0 | fylu | Initial version
//********************************************************************
#include "scheda.h"

#include "sample_util.hpp"

#include <cstdio>
#include <cstring>
#include <string>

namespace {

/// The path returned by sc_model_add_* / sc_model_duplicate_item points
/// into engine-owned storage that the next engine call may overwrite, so
/// every path used by a later call is copied out immediately.
std::string keep(const char *engine_owned)
{
    return engine_owned != nullptr ? std::string(engine_owned)
                                   : std::string();
}

/// add_band + add_item + set_prop + set_geometry chained with a check;
/// prints the failing call on error.
bool set(const char *what, int rc, sc_report_t report)
{
    if (rc != SC_OK)
    {
        std::printf("FAILED %s: %s\n", what, sc_report_last_error(report));
        return false;
    }
    return true;
}

/// Build the report model: ReportHeader title, Data band with three
/// columns per row, ReportFooter table over the whole row set, and a
/// PageFooter with page numbers.
bool build_report(sc_report_t report)
{
    // ── Page setup (A4 with the engine-default margins kept) ───────
    if (!set("set page name", sc_model_set_prop(report, "page", "name",
                                                "ProgrammaticReport"),
             report))
        return false;

    // ── ReportHeader: report title ─────────────────────────────────
    const std::string header = keep(sc_model_add_band(report, "page",
                                                      "ReportHeader"));
    if (header.empty())
    {
        std::printf("FAILED add ReportHeader: %s\n",
                    sc_report_last_error(report));
        return false;
    }
    const std::string title = keep(sc_model_add_item(report, header.c_str(),
                                                     "Text"));
    if (title.empty() ||
        !set("title geometry",
             sc_model_set_geometry(report, title.c_str(), 0, 2, 515, 30),
             report) ||
        !set("title content",
             sc_model_set_prop(report, title.c_str(), "content",
                               "Orders built from pure C API calls"),
             report) ||
        !set("title fontSize",
             sc_model_set_prop(report, title.c_str(), "fontSize", "16"),
             report) ||
        !set("title bold",
             sc_model_set_prop(report, title.c_str(), "bold", "true"),
             report) ||
        !set("title halign",
             sc_model_set_prop(report, title.c_str(), "halign", "hcenter"),
             report))
        return false;

    // ── Data band: one row per order ───────────────────────────────
    const std::string data = keep(sc_model_add_band(report, "page", "Data"));
    if (data.empty() ||
        !set("data datasource",
             sc_model_set_prop(report, data.c_str(), "datasource", "orders"),
             report) ||
        !set("data zebra",
             sc_model_set_prop(report, data.c_str(), "zebra", "true"),
             report))
    {
        std::printf("FAILED setting up the Data band: %s\n",
                    sc_report_last_error(report));
        return false;
    }
    // Three columns: order, item, amount (formatted as money).
    struct column
    {
        const char *content;
        const char *format;
    };
    const column columns[] = {
        {"$D{order}", ""},
        {"$D{item}", ""},
        {"$D{amount}", "#,##0.00"},
    };
    const double x[] = {0.0, 130.0, 340.0};
    const double w[] = {110.0, 190.0, 110.0};
    for (int i = 0; i < 3; ++i)
    {
        const std::string cell =
            keep(sc_model_add_item(report, data.c_str(), "Text"));
        if (cell.empty() ||
            !set("cell geometry",
                 sc_model_set_geometry(report, cell.c_str(), x[i], 2, w[i],
                                       22),
                 report) ||
            !set("cell content",
                 sc_model_set_prop(report, cell.c_str(), "content",
                                   columns[i].content),
                 report))
            return false;
        if (columns[i].format[0] != '\0' &&
            !set("cell format",
                 sc_model_set_prop(report, cell.c_str(), "format",
                                   columns[i].format),
                 report))
            return false;
    }

    // ── ReportFooter: full listing as a built-in table ─────────────
    const std::string footer =
        keep(sc_model_add_band(report, "page", "ReportFooter"));
    if (footer.empty())
    {
        std::printf("FAILED add ReportFooter: %s\n",
                    sc_report_last_error(report));
        return false;
    }
    const std::string table =
        keep(sc_model_add_item(report, footer.c_str(), "Table"));
    if (table.empty() ||
        !set("table geometry",
             sc_model_set_geometry(report, table.c_str(), 0, 0, 450, 110),
             report) ||
        !set("table columns",
             sc_model_set_prop(
                 report, table.c_str(), "columns",
                 "[{\"header\":\"Order\",\"value\":\"$D{order}\","
                 "\"width\":120},"
                 "{\"header\":\"Item\",\"value\":\"$D{item}\","
                 "\"width\":200},"
                 "{\"header\":\"Amount\",\"value\":\"$D{amount}\","
                 "\"width\":90}]"),
             report) ||
        !set("table zebra",
             sc_model_set_prop(report, table.c_str(), "zebra", "true"),
             report))
        return false;

    // ── PageFooter: page numbers on every page ─────────────────────
    const std::string page_footer =
        keep(sc_model_add_band(report, "page", "PageFooter"));
    if (page_footer.empty())
    {
        std::printf("FAILED add PageFooter: %s\n",
                    sc_report_last_error(report));
        return false;
    }
    const std::string page_no =
        keep(sc_model_add_item(report, page_footer.c_str(), "Text"));
    if (page_no.empty() ||
        !set("page_no geometry",
             sc_model_set_geometry(report, page_no.c_str(), 0, 0, 515, 20),
             report) ||
        !set("page_no content",
             sc_model_set_prop(report, page_no.c_str(), "content",
                               "Page $V{page} / $V{pageCount}"),
             report) ||
        !set("page_no halign",
             sc_model_set_prop(report, page_no.c_str(), "halign", "right"),
             report))
        return false;

    return true;
}

/// Print one laid-out page's text primitives as a smoke assertion that
/// the built report actually produced content.
void dump_page(sc_report_t report, int index)
{
    sc_page_t page = sc_report_page(report, index);
    double w = 0.0, h = 0.0;
    sc_page_size(page, &w, &h);
    std::printf("page %d: %.0fx%.0f pt, %d text primitives\n", index + 1, w,
                h, sc_page_text_count(page));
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

    sc_report_t report = sc_report_open();
    if (report == nullptr)
    {
        std::printf("failed to open report\n");
        return 1;
    }

    const std::string font = sample_util::cjk_font();
    if (!font.empty())
        sc_report_set_cjk_font_path(report, font.c_str());

    if (!build_report(report))
    {
        sc_report_close(report);
        return 1;
    }

    int rc = sc_report_add_datasource_json_file(
        report, "orders",
        sample_util::resource(argv[0], "orders.json").c_str());
    std::printf("add_datasource_json_file = %d (%s)\n", rc,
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
    for (int i = 0; i < sc_report_page_count(report); ++i)
        dump_page(report, i);

    rc = sc_report_export_svg(report, out_dir, "programmatic");
    std::printf("export_svg = %d (%s)\n", rc, sc_report_last_error(report));
    rc = sc_report_export_pdf(report,
                              (std::string(out_dir) + "/programmatic.pdf")
                                  .c_str());
    std::printf("export_pdf = %d (%s)\n", rc, sc_report_last_error(report));
    rc = sc_report_export_html(
        report, (std::string(out_dir) + "/programmatic.html").c_str());
    std::printf("export_html = %d (%s)\n", rc, sc_report_last_error(report));

    // The built model round-trips through the native XML template format.
    const char *xml = sc_report_save_string(report);
    if (xml == nullptr)
    {
        std::printf("save_string failed: %s\n",
                    sc_report_last_error(report));
        sc_report_close(report);
        return 1;
    }
    const std::string xml_path = std::string(out_dir) + "/programmatic.xml";
    FILE *f = std::fopen(xml_path.c_str(), "wb");
    if (f == nullptr)
    {
        std::printf("failed to write %s\n", xml_path.c_str());
        sc_report_close(report);
        return 1;
    }
    std::fputs(xml, f);
    std::fclose(f);
    std::printf("saved template: %s (%zu bytes)\n", xml_path.c_str(),
                std::strlen(xml));

    sc_report_close(report);
    return 0;
}
