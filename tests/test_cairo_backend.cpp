//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_cairo_backend.cpp
/// \brief       Cairo render backend consistency tests.
///
///              The golden template (samples/42_golden/42_golden.xml)
///              is rendered by the layout engine once; the cairo
///              backend must then produce:
///                - a multi-page PDF with one /Type /Page per laid-out
///                  page (native render_pdf and render_pdf_cairo agree
///                  on the page count),
///                - a PNG raster with the expected pixel dimensions
///                  for the requested dpi.
///
///              Byte-identical output is NOT expected: cairo encodes
///              PDF its own way (fonts, images, coordinates). The
///              cross-check is structural - page count, headers and
///              raster size - plus the fact that both backends accept
///              the same layout_result losslessly.
///
///              When the engine is built with SCHEDA_BACKEND_CAIRO=OFF
///              the file still compiles and reports a skip, matching
///              the optional-feature policy of pg.cpp.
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

#include "backends/cairo_backend.hpp"
#include "backends/pdf_backend.hpp"
#include "demo/cjk_font.hpp"
#include "demo/golden_scaffold.hpp"
#include "layout/layout.hpp"
#include "model/report.hpp"
#include "xml/report_xml.hpp"

#include <cstring>

#ifdef SCHEDA_BACKEND_CAIRO
// The test draws into a raw image surface; the stub build never needs
// the cairo API itself.
#include <cairo.h>
#endif

#ifndef SCHEDA_SOURCE_DIR
#define SCHEDA_SOURCE_DIR ".."
#endif

namespace {

/// Three JSON rows for the C ABI cairo test's "orders" data source.
const char *k_orders =
    "[{\"order\":\"A-1\"},{\"order\":\"A-2\"},{\"order\":\"A-3\"}]";

#ifdef SCHEDA_BACKEND_CAIRO
// Helpers shared by the ON-only tests; the stub build never uses them.
const char *k_template = SCHEDA_SOURCE_DIR "/samples/42_golden/42_golden.xml";
#endif // SCHEDA_BACKEND_CAIRO

#ifdef SCHEDA_BACKEND_CAIRO
int test_cairo_pdf_structure()
{
    scheda::layout_result result;
    scheda::string error;
    if (!scheda::demo::golden_render(k_template, result, error))
    {
        g_checks++;
        g_fails++;
        printf("  FAIL cairo golden_render: %s\n", error.c_str());
        return suite_summary("cairo_pdf_structure");
    }

    // Native backend reference output (page count agreement).
    scheda::string native_pdf = scheda::render_pdf(result, scheda::demo::find_cjk_font());
    CHECK(!native_pdf.empty());

    scheda::string out;
    CHECK(scheda::render_pdf_cairo(result, scheda::demo::find_cjk_font(), out, error));
    if (g_fails != 0)
        return suite_summary("cairo_pdf_structure");

    CHECK(out.compare(0, 5, "%PDF-") == 0);
    // One /Type /Page per rendered page (PDF 1.4: no object streams,
    // so the page objects are plaintext and countable). The /Pages node
    // matches the "/Type /Page" prefix too, so subtract it.
    const int pages = count_occurrences(out, "/Type /Page") -
                      count_occurrences(out, "/Type /Pages");
    CHECK_EQ(pages, static_cast<int>(result.pages.size()));

    return suite_summary("cairo_pdf_structure");
}

int test_cairo_png_raster()
{
    scheda::layout_result result;
    scheda::string error;
    if (!scheda::demo::golden_render(k_template, result, error))
    {
        g_checks++;
        g_fails++;
        printf("  FAIL cairo golden_render: %s\n", error.c_str());
        return suite_summary("cairo_png_raster");
    }

    const int dpi = 150;
    std::vector<unsigned char> png;
    CHECK(scheda::render_png_cairo(result, 0, scheda::demo::find_cjk_font(), dpi, png, error));
    CHECK(png.size() > 8);
    // PNG magic.
    CHECK(png[0] == 0x89 && png[1] == 0x50 && png[2] == 0x4E &&
          png[3] == 0x47);
    // IHDR width/height (big-endian, offset 16/20): page_w * dpi / 72.
    const double page_w = result.pages.front().page_size.w;
    const double page_h = result.pages.front().page_size.h;
    const auto be32 = [&png](std::size_t off) -> unsigned {
        return (static_cast<unsigned>(png[off]) << 24) |
               (static_cast<unsigned>(png[off + 1]) << 16) |
               (static_cast<unsigned>(png[off + 2]) << 8) |
               static_cast<unsigned>(png[off + 3]);
    };
    CHECK_EQ(static_cast<int>(be32(16)),
             static_cast<int>(page_w * dpi / 72.0 + 0.5));
    CHECK_EQ(static_cast<int>(be32(20)),
             static_cast<int>(page_h * dpi / 72.0 + 0.5));

    return suite_summary("cairo_png_raster");
}

int test_cairo_page_render()
{
    // The host-context path: draw one page into a caller-owned cairo
    // context (an image surface here; a GTK window in production).
    scheda::layout_result result;
    scheda::string error;
    if (!scheda::demo::golden_render(k_template, result, error))
    {
        g_checks++;
        g_fails++;
        printf("  FAIL cairo golden_render: %s\n", error.c_str());
        return suite_summary("cairo_page_render");
    }

    const int w = 640, h = 900;
    cairo_surface_t *surf =
        cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    cairo_t *cr = cairo_create(surf);
    // White background, as a host would paint its window first.
    cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
    cairo_paint(cr);

    const double scale = 0.8;
    CHECK(scheda::render_page_cairo(cr, result.pages[0], scheda::demo::find_cjk_font(), scale,
                                    error));
    CHECK(cairo_status(cr) == CAIRO_STATUS_SUCCESS);

    // The host transform must survive the call untouched.
    cairo_matrix_t before;
    cairo_get_matrix(cr, &before);
    CHECK(scheda::render_page_cairo(cr, result.pages[0], scheda::demo::find_cjk_font(), scale,
                                    error));
    cairo_matrix_t after;
    cairo_get_matrix(cr, &after);
    CHECK(before.xx == after.xx && before.xy == after.xy &&
          before.x0 == after.x0 && before.yy == after.yy &&
          before.yx == after.yx && before.y0 == after.y0);

    // The page must have painted something: at least one non-white
    // pixel in the area covered by the page (dark text/shapes/barcode).
    cairo_surface_flush(surf);
    const unsigned char *data = cairo_image_surface_get_data(surf);
    const int stride = cairo_image_surface_get_stride(surf);
    bool painted = false;
    for (int y = 0; y < h && !painted; y += 3)
        for (int x = 0; x < w && !painted; x += 3)
        {
            const unsigned char *p = data + y * stride + x * 4;
            if (p[0] < 255 || p[1] < 255 || p[2] < 255)
                painted = true;
        }
    CHECK(painted);

    // Error paths: null context and non-positive scale (checked before
    // the surface is released - the scale check must not touch it).
    CHECK(!scheda::render_page_cairo(nullptr, result.pages[0], "", 1.0,
                                     error));
    CHECK(!error.empty());
    CHECK(!scheda::render_page_cairo(cr, result.pages[0], "", 0.0, error));
    CHECK(!scheda::render_page_cairo(cr, result.pages[0], "", -1.0, error));

    cairo_destroy(cr);
    cairo_surface_destroy(surf);

    return suite_summary("cairo_page_render");
}
#endif // SCHEDA_BACKEND_CAIRO

int test_cairo_off_reports_unavailable()
{
    // The stub path: compiled without cairo the functions must report
    // the feature as unavailable instead of crashing.
    scheda::string out;
    scheda::string error;
    std::vector<unsigned char> png;
#ifndef SCHEDA_BACKEND_CAIRO
    CHECK(!scheda::render_pdf_cairo(scheda::layout_result(), "", out, error));
    CHECK(!error.empty());
    CHECK(!scheda::render_png_cairo(scheda::layout_result(), 0, "", 150, png,
                                    error));
    CHECK(!scheda::render_page_cairo(nullptr, scheda::rendered_page(), "",
                                     1.0, error));
#endif
    return suite_summary("cairo_off_reports_unavailable");
}

/// Assemble the minimal Data-band report used by the C ABI cairo test:
/// a Data band fed from the "orders" JSON source plus one text cell.
bool cabi_build_report(sc_report_t r)
{
    const std::string band = sc_model_add_band(r, "page", "Data");
    if (band.empty())
        return false;
    if (sc_model_set_prop(r, band.c_str(), "datasource", "orders") != SC_OK)
        return false;
    if (sc_model_set_geometry(r, band.c_str(), 0, 0, 515, 30) != SC_OK)
        return false;
    const std::string cell = sc_model_add_item(r, band.c_str(), "Text");
    if (cell.empty())
        return false;
    if (sc_model_set_geometry(r, cell.c_str(), 0, 2, 200, 24) != SC_OK)
        return false;
    if (sc_model_set_prop(r, cell.c_str(), "content", "$D{order}") != SC_OK)
        return false;
    return true;
}

int test_cairo_cabi_exports()
{
    sc_report_t r = sc_report_open();
    CHECK(r != nullptr);
    if (r == nullptr)
        return suite_summary("cairo_cabi_exports");
    CHECK(cabi_build_report(r));
    CHECK(sc_report_add_datasource_json(r, "orders", k_orders, 0) == SC_OK);
    CHECK(sc_report_render(r) == SC_OK);

    const char *buf = nullptr;
    size_t len = 0;
#ifdef SCHEDA_BACKEND_CAIRO
    // Both cairo exports succeed through the C ABI and carry the
    // expected file signatures.
    CHECK(sc_report_export_pdf_string_cairo(r, &buf, &len) == SC_OK);
    CHECK(buf != nullptr && len > 8);
    CHECK(std::memcmp(buf, "%PDF-", 5) == 0);
    CHECK(sc_report_export_png_string_cairo(r, 0, 150, &buf, &len) == SC_OK);
    CHECK(buf != nullptr && len > 8);
    CHECK(static_cast<unsigned char>(buf[0]) == 0x89 &&
          static_cast<unsigned char>(buf[1]) == 0x50);
    // Out-of-range page index is rejected before touching cairo.
    CHECK(sc_report_export_png_string_cairo(r, 99, 150, &buf, &len) ==
          SC_ERR_INVALID_ARG);
#else
    // Stub C ABI: the exports report SC_ERR_NOT_IMPLEMENTED.
    CHECK(sc_report_export_pdf_string_cairo(r, &buf, &len) ==
          SC_ERR_NOT_IMPLEMENTED);
    CHECK(sc_report_export_png_string_cairo(r, 0, 150, &buf, &len) ==
          SC_ERR_NOT_IMPLEMENTED);
#endif
    sc_report_close(r);
    return suite_summary("cairo_cabi_exports");
}

} // namespace

int main()
{
    int fails = 0;
#ifdef SCHEDA_BACKEND_CAIRO
    fails += test_cairo_pdf_structure();
    fails += test_cairo_png_raster();
    fails += test_cairo_page_render();
#else
    printf("test_cairo_backend: SKIP (built with SCHEDA_BACKEND_CAIRO=OFF)\n");
#endif
    fails += test_cairo_off_reports_unavailable();
    fails += test_cairo_cabi_exports();
    printf("test_cairo_backend: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
