//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_programmatic.cpp
/// \brief       Tests for the programmatic report building API: a report
///              assembled from an empty sc_report_open() handle with
///              sc_model_add_band / sc_model_add_item / sc_model_set_prop
///              / sc_model_set_geometry renders like a template-loaded
///              one, and the built model round-trips through the native
///              XML serialisation.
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
#include "test_framework.hpp"

#include "scheda.h"

#include <string>
#include <vector>

namespace {

const char *const k_orders = "["
                             "{\"order\":\"A-1\",\"item\":\"Widget\","
                             "\"amount\":19.95},"
                             "{\"order\":\"A-2\",\"item\":\"Gadget\","
                             "\"amount\":49.50},"
                             "{\"order\":\"A-3\",\"item\":\"Gizmo\","
                             "\"amount\":7.25}"
                             "]";

/// Build a minimal Data-band report through the C ABI. On success the
/// engine-owned band/item paths are copied into the out strings (they are
/// valid until the next engine call only).
bool build_report(sc_report_t r, std::string &data_band,
                  std::string &order_cell, std::string &table)
{
    data_band = sc_model_add_band(r, "page", "Data");
    if (data_band.empty())
        return false;
    if (sc_model_set_prop(r, data_band.c_str(), "datasource", "orders") !=
        SC_OK)
        return false;
    if (sc_model_set_geometry(r, data_band.c_str(), 0, 0, 515, 30) != SC_OK)
        return false;

    order_cell = sc_model_add_item(r, data_band.c_str(), "Text");
    if (order_cell.empty())
        return false;
    if (sc_model_set_geometry(r, order_cell.c_str(), 0, 2, 200, 24) != SC_OK)
        return false;
    if (sc_model_set_prop(r, order_cell.c_str(), "content", "$D{order}") !=
        SC_OK)
        return false;
    if (sc_model_set_prop(r, order_cell.c_str(), "fontSize", "12") != SC_OK)
        return false;
    if (sc_model_set_prop(r, order_cell.c_str(), "bold", "true") != SC_OK)
        return false;

    const std::string footer = sc_model_add_band(r, "page", "ReportFooter");
    if (footer.empty())
        return false;
    table = sc_model_add_item(r, footer.c_str(), "Table");
    if (table.empty())
        return false;
    if (sc_model_set_geometry(r, table.c_str(), 0, 0, 400, 70) != SC_OK)
        return false;
    if (sc_model_set_prop(r, table.c_str(), "columns",
                          "[{\"header\":\"Order\",\"value\":\"$D{order}\","
                          "\"width\":120},"
                          "{\"header\":\"Amount\",\"value\":\"$D{amount}\","
                          "\"width\":90}]") != SC_OK)
        return false;
    return true;
}

/// Collect the plain text of every page's text primitives into one string.
std::string all_text(sc_report_t r)
{
    std::string out;
    for (int p = 0; p < sc_report_page_count(r); ++p)
    {
        sc_page_t page = sc_report_page(r, p);
        sc_page_text_t t;
        for (int i = 0; i < sc_page_text_count(page); ++i)
        {
            if (sc_page_text_at(page, i, &t) == SC_OK && t.text != nullptr)
                out += t.text;
        }
    }
    return out;
}

int test_build_and_render()
{
    sc_report_t r = sc_report_open();
    CHECK(r != nullptr);
    if (r == nullptr)
        return suite_summary("test_build_and_render");

    std::string data_band, order_cell, table;
    CHECK(build_report(r, data_band, order_cell, table));

    // The returned paths follow the documented shape.
    CHECK_STR(data_band, "page.bands[0]");
    CHECK_STR(order_cell, "page.bands[0].items[0]");

    // Failure cases: unknown band type / item kind / property.
    CHECK(sc_model_add_band(r, "page", "Nope") == nullptr);
    CHECK(sc_model_add_item(r, data_band.c_str(), "Nope") == nullptr);
    CHECK(sc_model_add_item(r, "page", "Text") == nullptr);
    CHECK(sc_model_set_prop(r, order_cell.c_str(), "noSuchProp", "1") !=
          SC_OK);

    // Feed data and render: three rows in the Data band, a table listing
    // the whole row set in the ReportFooter.
    CHECK(sc_report_add_datasource_json(r, "orders", k_orders, 0) == SC_OK);
    CHECK(sc_report_render(r) == SC_OK);
    CHECK(sc_report_page_count(r) >= 1);

    const std::string text = all_text(r);
    // Data-band rows plus the table cells.
    CHECK(text.find("A-1") != std::string::npos);
    CHECK(text.find("A-3") != std::string::npos);
    // Table headers.
    CHECK(text.find("Order") != std::string::npos);
    CHECK(text.find("Amount") != std::string::npos);

    sc_report_close(r);
    return suite_summary("test_build_and_render");
}

int test_xml_roundtrip()
{
    sc_report_t r = sc_report_open();
    CHECK(r != nullptr);
    if (r == nullptr)
        return suite_summary("test_xml_roundtrip");

    std::string data_band, order_cell, table;
    CHECK(build_report(r, data_band, order_cell, table));
    CHECK(sc_report_add_datasource_json(r, "orders", k_orders, 0) == SC_OK);
    CHECK(sc_report_render(r) == SC_OK);
    const int pages_before = sc_report_page_count(r);
    const std::string text_before = all_text(r);

    // Persist the built model and rebuild it from the saved template: the
    // XML writer and reader must agree on every property the builder set.
    const char *xml = sc_report_save_string(r);
    CHECK(xml != nullptr);
    if (xml == nullptr)
    {
        sc_report_close(r);
        return suite_summary("test_xml_roundtrip");
    }
    const std::string saved = xml;

    sc_report_t r2 = sc_report_open();
    CHECK(r2 != nullptr);
    if (r2 == nullptr)
    {
        sc_report_close(r);
        return suite_summary("test_xml_roundtrip");
    }
    CHECK(sc_report_load_string(r2, saved.c_str(), saved.size()) == SC_OK);
    CHECK(sc_report_add_datasource_json(r2, "orders", k_orders, 0) == SC_OK);
    CHECK(sc_report_render(r2) == SC_OK);
    CHECK_EQ(sc_report_page_count(r2), pages_before);

    // The saved XML carries the model: band datasource, cell content and
    // the table columns all survive the round-trip.
    const std::string text_after = all_text(r2);
    CHECK(text_after.find("A-1") != std::string::npos);
    CHECK(text_after.find("Order") != std::string::npos);
    CHECK_STR(text_after, text_before);

    sc_report_close(r2);
    sc_report_close(r);
    return suite_summary("test_xml_roundtrip");
}

int test_empty_model_renders()
{
    // A freshly opened handle has no bands; rendering must succeed (the
    // building API starts from this state). The engine emits a single
    // blank page for an empty model, like template-based engines do for
    // a template without content.
    sc_report_t r = sc_report_open();
    CHECK(r != nullptr);
    if (r == nullptr)
        return suite_summary("test_empty_model_renders");
    CHECK(sc_report_render(r) == SC_OK);
    CHECK_EQ(sc_report_page_count(r), 1);
    CHECK_EQ(sc_page_text_count(sc_report_page(r, 0)), 0);
    sc_report_close(r);
    return suite_summary("test_empty_model_renders");
}

int test_in_memory_exports()
{
    sc_report_t r = sc_report_open();
    CHECK(r != nullptr);
    if (r == nullptr)
        return suite_summary("test_in_memory_exports");

    std::string data_band, order_cell, table;
    CHECK(build_report(r, data_band, order_cell, table));
    CHECK(sc_report_add_datasource_json(r, "orders", k_orders, 0) == SC_OK);
    CHECK(sc_report_render(r) == SC_OK);

    // Version entry point (also exercised through the FFI-less path).
    // Compare against the public macro instead of a hardcoded literal so
    // a version bump in scheda.h cannot leave this assertion stale again.
    CHECK(sc_report_version() != nullptr);
    CHECK_STR(sc_report_version(), SCHEDA_VERSION_STRING);

    // PDF in memory: binary buffer with a plausible header.
    const char *pdf = nullptr;
    size_t pdf_len = 0;
    CHECK(sc_report_export_pdf_string(r, &pdf, &pdf_len) == SC_OK);
    CHECK(pdf != nullptr);
    CHECK(pdf_len > 8);
    CHECK(std::memcmp(pdf, "%PDF-", 5) == 0);

    // SVG in memory: one page, XML text.
    const char *svg = nullptr;
    CHECK(sc_report_export_svg_string(r, 0, &svg) == SC_OK);
    CHECK(svg != nullptr);
    CHECK(std::string(svg).find("<svg") != std::string::npos);
    CHECK(sc_report_export_svg_string(r, 1, &svg) != SC_OK); // out of range

    // PNG in memory: binary buffer with the PNG signature.
    const char *png = nullptr;
    size_t png_len = 0;
    CHECK(sc_report_export_png_string(r, 0, 96, &png, &png_len) == SC_OK);
    CHECK(png != nullptr);
    CHECK(png_len > 8);
    CHECK(std::memcmp(png, "\x89PNG\r\n\x1a\n", 8) == 0);

    sc_report_close(r);
    return suite_summary("test_in_memory_exports");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_build_and_render();
    fails += test_xml_roundtrip();
    fails += test_empty_model_renders();
    fails += test_in_memory_exports();
    printf("test_programmatic: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
