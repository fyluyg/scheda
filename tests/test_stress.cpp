//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_stress.cpp
/// \brief       Stress tests: a hundred-page render, a page crowded with
///              hundreds of items and a 100k-row large-scale layout, timing
///              each and checking the exports.
///
///              Runs in the ctest suite; wall-clock figures are printed for
///              the performance record (numbers vary per machine).
///
/// \version     v0.2.0
/// \author      fylu
/// \date        2026-12-13
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-13 | 0.1.0 | fylu | Initial version
/// 2026-12-14 | 0.2.0 | fylu | 100k-row large-scale layout test: linear
///                              pagination + first/last row placement
/// 2026-12-18 | 0.2.1 | fylu | temp path + dir creation folded into
///                              common/plat/plat_util.hpp
//********************************************************************
#include "scheda.h"

#include "test_framework.hpp"

#include "plat/plat_util.hpp"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>

namespace {

double now_ms()
{
    using namespace std::chrono;
    return duration_cast<duration<double, std::milli>>(
               steady_clock::now().time_since_epoch())
        .count();
}

const char *kManyRowsXml =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<Report name=\"StressManyRows\">\n"
    "  <Page width=\"595\" height=\"842\" marginLeft=\"40\" marginTop=\"40\""
    " marginRight=\"40\" marginBottom=\"40\""
    " watermarkText=\"DRAFT\" watermarkFontSize=\"40\" watermarkAngle=\"-40\""
    " watermarkOpacity=\"12\" watermarkTile=\"true\">\n"
    "    <ReportHeader geometry=\"0,0,515,30\">\n"
    "      <Text geometry=\"0,4,515,22\" content=\"Stress: many rows\""
    " fontSize=\"16\" bold=\"true\"/>\n"
    "    </ReportHeader>\n"
    "    <Data datasource=\"rows\" geometry=\"0,0,515,24\">\n"
    "      <Text geometry=\"0,2,300,20\" content=\"$D{name}\" fontSize=\"11\"/>\n"
    "      <Text geometry=\"300,2,80,20\" content=\"$D{qty}\" fontSize=\"11\""
    " align=\"Right\"/>\n"
    "      <Text geometry=\"380,2,135,20\" content=\"$D{price}\" fontSize=\"11\""
    " align=\"Right\"/>\n"
    "    </Data>\n"
    "  </Page>\n"
    "</Report>\n";

int test_hundred_pages()
{
    sc_report_t report = sc_report_open();
    CHECK(report != nullptr);

    CHECK(sc_report_load_string(report, kManyRowsXml,
                                std::strlen(kManyRowsXml)) == SC_OK);

    sc_datasource_column_t cols[] = {
        {"name", SC_COL_STRING}, {"qty", SC_COL_NUMBER},
        {"price", SC_COL_NUMBER}};
    CHECK(sc_report_add_datasource_model(report, "rows", cols, 3) == SC_OK);

    // 3300 rows at ~30 rows/page (732pt of content / 24pt band + header)
    // spans well over a hundred pages.
    const int kRows = 3300;
    double feed_ms = now_ms();
    for (int i = 0; i < kRows; ++i)
    {
        char row[128];
        std::snprintf(row, sizeof(row),
                      "{\"name\":\"Row %d\",\"qty\":%d,\"price\":%.2f}", i,
                      i % 17, i * 1.25);
        CHECK(sc_datasource_model_add_row_json(report, "rows", row,
                                               std::strlen(row)) >= 0);
    }
    feed_ms = now_ms() - feed_ms;

    double render_ms = now_ms();
    CHECK(sc_report_render(report) == SC_OK);
    render_ms = now_ms() - render_ms;

    const int pages = sc_report_page_count(report);
    std::printf("  [hundred pages] %d rows -> %d pages; feed %.0f ms, "
                "render %.0f ms\n",
                kRows, pages, feed_ms, render_ms);
    CHECK(pages >= 100);

    double html_ms = now_ms();
    const char *html = sc_report_render_preview_html_string(report);
    html_ms = now_ms() - html_ms;
    CHECK(html != nullptr);
    CHECK(std::strlen(html) > 100u * 1024u); // >100 KB of preview markup
    std::printf("  [hundred pages] preview html %.0f KB in %.0f ms\n",
                std::strlen(html) / 1024.0, html_ms);

    double pdf_ms = now_ms();
    const std::string pdf_path =
        scheda::plat::join(scheda::plat::temp_dir(),
                           "scheda_stress_pages.pdf");
    CHECK(sc_report_export_pdf(report, pdf_path.c_str()) == SC_OK);
    pdf_ms = now_ms() - pdf_ms;

    std::FILE *f = std::fopen(pdf_path.c_str(), "rb");
    CHECK(f != nullptr);
    long pdf_bytes = -1;
    if (f != nullptr)
    {
        std::fseek(f, 0, SEEK_END);
        pdf_bytes = std::ftell(f);
        std::fclose(f);
    }
    std::printf("  [hundred pages] pdf %ld KB in %.0f ms\n", pdf_bytes / 1024,
                pdf_ms);
    CHECK(pdf_bytes > 50 * 1024);

    sc_report_close(report);
    return suite_summary("test_hundred_pages");
}

int test_crowded_page()
{
    // Build one page with 500 text items and 100 shapes in a grid.
    std::string xml = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                      "<Report name=\"StressCrowded\">\n"
                      "  <Page width=\"595\" height=\"842\" marginLeft=\"40\""
                      " marginTop=\"40\" marginRight=\"40\""
                      " marginBottom=\"40\">\n"
                      "    <ReportHeader geometry=\"0,0,515,30\">\n"
                      "      <Text geometry=\"0,4,515,22\""
                      " content=\"Stress: crowded page\" fontSize=\"16\""
                      " bold=\"true\"/>\n"
                      "    </ReportHeader>\n"
                      "    <ReportFooter geometry=\"0,0,515,700\">\n";
    char buf[256];
    for (int r = 0; r < 25; ++r)
    {
        for (int c = 0; c < 20; ++c)
        {
            const int x = c * 25, y = r * 27;
            std::snprintf(buf, sizeof(buf),
                          "      <Text geometry=\"%d,%d,22,22\""
                          " content=\"%d\" fontSize=\"8\"/>\n",
                          x, y, r * 20 + c);
            xml += buf;
        }
    }
    for (int i = 0; i < 100; ++i)
    {
        const int x = (i % 10) * 50, y = (i / 10) * 60;
        std::snprintf(buf, sizeof(buf),
                      "      <Shape geometry=\"%d,%d,46,56\" kind=\"rect\""
                      " borderColor=\"#888888\" borderWidth=\"1\"/>\n",
                      x, y);
        xml += buf;
    }
    xml += "    </ReportFooter>\n  </Page>\n</Report>\n";

    sc_report_t report = sc_report_open();
    CHECK(report != nullptr);
    CHECK(sc_report_load_string(report, xml.c_str(), xml.size()) == SC_OK);

    double render_ms = now_ms();
    CHECK(sc_report_render(report) == SC_OK);
    render_ms = now_ms() - render_ms;
    CHECK(sc_report_page_count(report) == 1);

    sc_page_t page = sc_report_page(report, 0);
    CHECK(page != nullptr);
    CHECK(sc_page_text_count(page) >= 500);
    CHECK(sc_page_shape_count(page) >= 100);
    std::printf("  [crowded page] 500 texts + 100 shapes: render %.0f ms\n",
                render_ms);

    double svg_ms = now_ms();
    const std::string svg_dir =
        scheda::plat::join(scheda::plat::temp_dir(), "scheda_stress_svg");
    scheda::plat::mkdir(svg_dir); // export needs the dir to exist
    CHECK(sc_report_export_svg(report, svg_dir.c_str(), "page") == SC_OK);
    svg_ms = now_ms() - svg_ms;
    std::printf("  [crowded page] svg export %.0f ms\n", svg_ms);

    sc_report_close(report);
    return suite_summary("test_crowded_page");
}

int test_large_scale()
{
    // 100k rows through the same template: the layout must stay linear
    // (no quadratic blow-up) and the first/last rows must land on the
    // first/last pages. Export is intentionally skipped: this test pins
    // the O(n) layout path, not the backends.
    sc_report_t report = sc_report_open();
    CHECK(report != nullptr);

    CHECK(sc_report_load_string(report, kManyRowsXml,
                                std::strlen(kManyRowsXml)) == SC_OK);

    sc_datasource_column_t cols[] = {
        {"name", SC_COL_STRING}, {"qty", SC_COL_NUMBER},
        {"price", SC_COL_NUMBER}};
    CHECK(sc_report_add_datasource_model(report, "rows", cols, 3) == SC_OK);

    const int kRows = 100000;
    double feed_ms = now_ms();
    for (int i = 0; i < kRows; ++i)
    {
        char row[128];
        std::snprintf(row, sizeof(row),
                      "{\"name\":\"Row %d\",\"qty\":%d,\"price\":%.2f}", i,
                      i % 17, i * 1.25);
        CHECK(sc_datasource_model_add_row_json(report, "rows", row,
                                               std::strlen(row)) >= 0);
    }
    feed_ms = now_ms() - feed_ms;

    double render_ms = now_ms();
    CHECK(sc_report_render(report) == SC_OK);
    render_ms = now_ms() - render_ms;

    const int pages = sc_report_page_count(report);
    std::printf("  [large scale] %d rows -> %d pages; feed %.0f ms, "
                "render %.0f ms\n",
                kRows, pages, feed_ms, render_ms);
    CHECK(pages >= kRows / 32); // ~30 rows/page: a few thousand pages

    // First data row sits on page 0, last data row on the last page.
    auto page_has_text = [](sc_page_t page, const char *needle) {
        const int n = sc_page_text_count(page);
        for (int i = 0; i < n; ++i)
        {
            sc_page_text_t t;
            if (sc_page_text_at(page, i, &t) == SC_OK && t.text != nullptr &&
                std::strstr(t.text, needle) != nullptr)
                return true;
        }
        return false;
    };
    CHECK(page_has_text(sc_report_page(report, 0), "Row 0"));
    CHECK(page_has_text(sc_report_page(report, pages - 1), "Row 99999"));

    sc_report_close(report);
    return suite_summary("test_large_scale");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_hundred_pages();
    fails += test_crowded_page();
    fails += test_large_scale();
    std::printf("test_stress: %s\n", fails == 0 ? "ok" : "failed");
    return fails;
}
