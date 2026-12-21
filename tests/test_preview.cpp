//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_preview.cpp
/// \brief       Tests for the interactive preview API and the page-level
///              primitive access (sc_page_*) exposed by the C ABI.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-12
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-12 | 0.1.0 | fylu | Initial version
//********************************************************************
#include "test_framework.hpp"

#include "scheda.h"

#include "plat/plat_util.hpp"

#include <cstdio>
#include <string>
#include <vector>

namespace {

const char *k_template =
    "<Report name=\"PreviewTest\">"
    "<Page width=\"595\" height=\"842\" marginLeft=\"40\" marginTop=\"40\" "
    "marginRight=\"40\" marginBottom=\"40\">"
    "<ReportHeader geometry=\"0,0,515,64\">"
    "<Text geometry=\"0,0,300,24\" content=\"Preview title\"/>"
    "<Shape geometry=\"0,28,515,1\" shape=\"horizontalLine\" strokeWidth=\"1\"/>"
    "<Shape geometry=\"0,32,120,32\" shape=\"rectangle\"/>"
    "<Image geometry=\"130,32,32,32\" source=\"data:image/png;base64,x\"/>"
    "</ReportHeader>"
    "<Data geometry=\"0,0,515,24\" datasource=\"rows\">"
    "<Text geometry=\"0,0,300,24\" content=\"$D{name}\"/>"
    "</Data>"
    "</Page></Report>";

/// 40 rows -> several pages (24pt rows inside a 762pt body).
std::string rows_json()
{
    std::string json = "[";
    for (int i = 0; i < 40; ++i)
    {
        if (i > 0)
            json += ",";
        json += "{\"name\":\"row-";
        json += std::to_string(i);
        json += "\"}";
    }
    json += "]";
    return json;
}

/// Open + render the standard template (multi-page, with a shape and an
/// image). Returns the open report, or nullptr.
sc_report_t render_standard()
{
    sc_report_t r = sc_report_open();
    if (r == nullptr)
        return nullptr;
    if (sc_report_load_string(r, k_template, 0) != SC_OK)
        return r;
    if (sc_report_add_datasource_json(r, "rows", rows_json().c_str(), 0) !=
        SC_OK)
        return r;
    if (sc_report_render(r) != SC_OK)
        return r;
    return r;
}

int test_preview_html_string()
{
    sc_report_t r = render_standard();
    CHECK(r != nullptr);
    CHECK(sc_report_page_count(r) >= 2);

    const char *html = sc_report_render_preview_html_string(r);
    CHECK(html != nullptr);
    if (html != nullptr)
    {
        const std::string doc(html);
        // Toolbar with page navigation and zoom controls.
        CHECK(doc.find("toolbar") != std::string::npos);
        CHECK(doc.find("nav(") != std::string::npos);
        CHECK(doc.find("Fit width") != std::string::npos);
        CHECK(doc.find("Fit page") != std::string::npos);
        // One <div class="page"> per page.
        CHECK(doc.find("class=\"page\"") != std::string::npos);
        // Content from both pages is present.
        CHECK(doc.find("Preview title") != std::string::npos);
        CHECK(doc.find("row-0") != std::string::npos);
        CHECK(doc.find("row-39") != std::string::npos);
    }

    // Unrendered report: NULL result, no crash.
    sc_report_t fresh = sc_report_open();
    CHECK(fresh != nullptr);
    CHECK(sc_report_render_preview_html_string(fresh) == nullptr);
    sc_report_close(fresh);

    sc_report_close(r);
    return suite_summary("test_preview_html_string");
}

int test_preview_html_export()
{
    sc_report_t r = render_standard();
    CHECK(r != nullptr);

    const char *path = "preview_export_test.html";
    std::remove(path);
    CHECK(sc_report_export_preview_html(r, path) == SC_OK);

    std::string doc;
    CHECK(scheda::plat::read_file(path, doc));
    CHECK(doc.find("toolbar") != std::string::npos);
    CHECK(doc.find("row-39") != std::string::npos);
    std::remove(path);

    // NULL path is rejected.
    CHECK(sc_report_export_preview_html(r, nullptr) == SC_ERR_INVALID_ARG);

    sc_report_close(r);
    return suite_summary("test_preview_html_export");
}

int test_page_size_and_texts()
{
    sc_report_t r = render_standard();
    CHECK(r != nullptr);
    const int pages = sc_report_page_count(r);
    CHECK(pages >= 2);

    for (int i = 0; i < pages; ++i)
    {
        sc_page_t page = sc_report_page(r, i);
        CHECK(page != nullptr);
        if (page == nullptr)
            continue;

        double w = 0.0;
        double h = 0.0;
        CHECK(sc_page_size(page, &w, &h) == SC_OK);
        CHECK_NEAR(w, 595.0, 1e-6);
        CHECK_NEAR(h, 842.0, 1e-6);

        // NULL output pointers are optional.
        CHECK(sc_page_size(page, nullptr, nullptr) == SC_OK);

        const int count = sc_page_text_count(page);
        CHECK(count > 0);
    }

    // Page 0 starts with the report header text.
    sc_page_t p0 = sc_report_page(r, 0);
    CHECK(p0 != nullptr);
    sc_page_text_t t;
    CHECK(sc_page_text_at(p0, 0, &t) == SC_OK);
    CHECK_STR(t.text, "Preview title");
    CHECK_NEAR(t.box.w, 300.0, 1e-6);
    CHECK_NEAR(t.box.h, 24.0, 1e-6);
    CHECK_NEAR(t.box.x, 40.0, 1e-6);
    CHECK(t.allow_html == 0);
    CHECK(t.font.size_pt > 0.0);
    CHECK(t.foreground.a > 0);

    // Out-of-range and NULL arguments are rejected.
    CHECK(sc_page_text_at(p0, -1, &t) == SC_ERR_INVALID_ARG);
    CHECK(sc_page_text_at(p0, sc_page_text_count(p0), &t) ==
          SC_ERR_INVALID_ARG);
    CHECK(sc_page_text_at(p0, 0, nullptr) == SC_ERR_INVALID_ARG);
    CHECK(sc_page_text_at(nullptr, 0, &t) == SC_ERR_INVALID_ARG);
    CHECK(sc_page_text_count(nullptr) == 0);

    // The last page carries the final data row.
    sc_page_t plast = sc_report_page(r, pages - 1);
    CHECK(plast != nullptr);
    bool found_last_row = false;
    for (int i = 0; i < sc_page_text_count(plast); ++i)
    {
        sc_page_text_t dt;
        if (sc_page_text_at(plast, i, &dt) == SC_OK &&
            std::string(dt.text) == "row-39")
            found_last_row = true;
    }
    CHECK(found_last_row);

    sc_report_close(r);
    return suite_summary("test_page_size_and_texts");
}

int test_page_shapes_images()
{
    sc_report_t r = render_standard();
    CHECK(r != nullptr);

    sc_page_t p0 = sc_report_page(r, 0);
    CHECK(p0 != nullptr);
    if (p0 == nullptr)
    {
        sc_report_close(r);
        return suite_summary("test_page_shapes_images");
    }

    // Two shapes: horizontalLine (0) then rectangle (3).
    CHECK(sc_page_shape_count(p0) == 2);
    sc_page_shape_t s;
    CHECK(sc_page_shape_at(p0, 0, &s) == SC_OK);
    CHECK_EQ(s.shape, 0);
    CHECK_NEAR(s.box.w, 515.0, 1e-6);
    CHECK_NEAR(s.stroke_width, 1.0, 1e-6);
    CHECK(sc_page_shape_at(p0, 1, &s) == SC_OK);
    CHECK_EQ(s.shape, 3);
    CHECK_NEAR(s.box.w, 120.0, 1e-6);
    CHECK_NEAR(s.box.h, 32.0, 1e-6);
    CHECK(sc_page_shape_at(p0, 2, &s) == SC_ERR_INVALID_ARG);
    CHECK(sc_page_shape_count(nullptr) == 0);

    // One image with a data-URI source.
    CHECK(sc_page_image_count(p0) == 1);
    sc_page_image_t im;
    CHECK(sc_page_image_at(p0, 0, &im) == SC_OK);
    CHECK_STR(im.source, "data:image/png;base64,x");
    CHECK_NEAR(im.box.w, 32.0, 1e-6);
    CHECK(im.keep_aspect_ratio == 1);
    CHECK(sc_page_image_at(p0, 1, &im) == SC_ERR_INVALID_ARG);
    CHECK(sc_page_image_count(nullptr) == 0);

    sc_report_close(r);
    return suite_summary("test_page_shapes_images");
}

int test_page_out_of_range()
{
    sc_report_t r = render_standard();
    CHECK(r != nullptr);

    CHECK(sc_report_page(r, -1) == nullptr);
    CHECK(sc_report_page(r, sc_report_page_count(r)) == nullptr);

    // A report that never rendered has no pages.
    sc_report_t fresh = sc_report_open();
    CHECK(fresh != nullptr);
    CHECK(sc_report_page(fresh, 0) == nullptr);
    CHECK(sc_report_page_count(fresh) == 0);
    sc_report_close(fresh);

    sc_report_close(r);
    return suite_summary("test_page_out_of_range");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_preview_html_string();
    fails += test_preview_html_export();
    fails += test_page_size_and_texts();
    fails += test_page_shapes_images();
    fails += test_page_out_of_range();
    printf("test_preview: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
