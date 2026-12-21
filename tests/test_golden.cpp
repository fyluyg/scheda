//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_golden.cpp
/// \brief       Golden-sample consistency tests (external review item 8):
///              one template (samples/42_golden/42_golden.xml) rendered
///              once by the layout engine, then every backend must consume
///              the resulting page set losslessly.
///
///              1. layout signature: page count and primitive counts per
///                 page act as a tripwire against layout regressions;
///              2. backend consistency: SVG/PDF/PNG/HTML each emit their
///                 share of the primitives — the embedded image appears as
///                 <image>, an image XObject, red pixels and an <img> tag
///                 respectively.
///
/// \version     v0.1.1
/// \author      fylu
/// \date        2026-12-13
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-13 | 0.1.0 | fylu | Initial version
/// 2026-12-16 | 0.1.1 | fylu | PNG red-pixel assertion enabled: the
///                            raster backend now draws placed_image
//********************************************************************
#include "test_framework.hpp"

#include "backends/html_backend.hpp"
#include "backends/pdf_backend.hpp"
#include "backends/png_backend.hpp"
#include "backends/svg_backend.hpp"
#include "demo/golden_scaffold.hpp"
#include "layout/layout.hpp"
#include "model/report.hpp"
#include "xml/report_xml.hpp"

#include <string>
#include <vector>

#ifndef SCHEDA_SOURCE_DIR
#define SCHEDA_SOURCE_DIR ".."
#endif

namespace {

const char *k_template = SCHEDA_SOURCE_DIR "/samples/42_golden/42_golden.xml";

int fail_setup(const char *name, const scheda::string &msg)
{
    g_checks++;
    g_fails++;
    printf("  FAIL golden_render: %s\n", msg.c_str());
    return suite_summary(name);
}

int test_golden_layout_signature()
{
    scheda::layout_result result;
    scheda::string error;
    if (!scheda::demo::golden_render(k_template, result, error))
        return fail_setup("test_golden_layout_signature", error);

    // The tripwire: any layout change that alters these numbers is a
    // deliberate feature change — update the golden template and both this
    // test and samples/42_golden/main.cpp together.
    CHECK_EQ(static_cast<int>(result.pages.size()), 1);
    if (!result.pages.empty())
    {
        const scheda::rendered_page &page = result.pages.front();
        CHECK_EQ(static_cast<int>(page.texts.size()), 9);    // 1 header + 3x2 data + 1 footer + 1 watermark
        CHECK_EQ(static_cast<int>(page.shapes.size()), 1);   // header divider line
        CHECK_EQ(static_cast<int>(page.images.size()), 3);   // one per data row
        CHECK_EQ(static_cast<int>(page.barcodes.size()), 1); // code128 in the header
        CHECK_EQ(static_cast<int>(page.charts.size()), 1);   // bar chart in the footer
        // The watermark is the front-most text (inserted before the rest).
        CHECK(!page.texts.empty());
        CHECK(has(page.texts.front().text, "GOLDEN"));
    }

    return suite_summary("test_golden_layout_signature");
}

int test_golden_backend_consistency()
{
    scheda::layout_result result;
    scheda::string error;
    if (!scheda::demo::golden_render(k_template, result, error))
        return fail_setup("test_golden_backend_consistency", error);
    CHECK(!result.pages.empty());
    const scheda::rendered_page &page = result.pages.front();

    // --- SVG: the image must appear as an <image> element. ---
    const scheda::string svg = scheda::render_svg(page);
    CHECK(has(svg, "<svg"));
    CHECK_EQ(count_occurrences(svg, "<image"), 3);
    CHECK(has(svg, "data:image/png;base64"));
    CHECK(has(svg, "<text")); // header/footer text

    // --- PDF: the image must appear as an image XObject. ---
    const scheda::string pdf = scheda::render_pdf(result, "");
    CHECK(has(pdf, "%PDF-1.5"));
    CHECK(has(pdf, "/Type /XObject"));
    CHECK(has(pdf, "/Subtype /Image"));
    CHECK(has(pdf, "/Predictor 15")); // PNG passthrough
    CHECK_EQ(count_occurrences(pdf, "/Im1 Do"), 3); // deduplicated, drawn 3x
    CHECK(has(pdf, "startxref"));

    // --- PNG: rasterisation must consume the same page set. ---
    int w = 0;
    int h = 0;
    std::vector<unsigned char> rgba;
    CHECK(scheda::render_png_pixels(page, 1.0, "", "", w, h, rgba));
    CHECK_EQ(w, 400);
    CHECK_EQ(h, 500);
    // Bar chart in the ReportFooter: box (20,196 360x150); look for the
    // #3498DB series colour inside that area.
    int blue = 0;
    for (int y = 200; y < 340 && y < h; ++y)
    {
        for (int x = 25; x < 375 && x < w; ++x)
        {
            const unsigned char *p =
                rgba.data() + (static_cast<std::size_t>(y) * w + x) * 4;
            if (p[2] > 150 && p[0] < 100 && p[1] < 210)
                ++blue;
        }
    }
    CHECK(blue > 100);
    // The three 40x40 red squares (one per data row): the 1x1 red data URI
    // is fitted into the 60x40 image boxes, so the content lands at
    // x 10..50, y 82..202 at scale 1.0. Sample the interior only.
    int red = 0;
    for (int y = 87; y < 197 && y < h; ++y)
    {
        for (int x = 15; x < 45 && x < w; ++x)
        {
            const unsigned char *p =
                rgba.data() + (static_cast<std::size_t>(y) * w + x) * 4;
            if (p[0] > 150 && p[1] < 100 && p[2] < 100)
                ++red;
        }
    }
    CHECK(red > 100);

    // --- HTML: the image must appear as an <img> tag. ---
    const scheda::string html = scheda::render_html(result);
    CHECK(has(html, "<img"));
    CHECK(has(html, "data:image/png;base64"));
    CHECK(has(html, "Apple"));

    return suite_summary("test_golden_backend_consistency");
}

int test_golden_image_dedup_across_backends()
{
    // All three backends embed the repeated source exactly once per draw
    // set: SVG emits three <image> tags (URLs, no embedding), PDF embeds a
    // single XObject drawn three times, HTML emits three <img> tags. The
    // counts double-check that every backend consumed every placed image.
    scheda::layout_result result;
    scheda::string error;
    if (!scheda::demo::golden_render(k_template, result, error))
        return fail_setup("test_golden_image_dedup_across_backends", error);
    const scheda::rendered_page &page = result.pages.front();

    const scheda::string svg = scheda::render_svg(page);
    CHECK_EQ(count_occurrences(svg, "<image"), 3);

    const scheda::string pdf = scheda::render_pdf(result, "");
    CHECK_EQ(count_occurrences(pdf, "/Subtype /Image"), 1);
    CHECK_EQ(count_occurrences(pdf, "/Im1 Do"), 3);

    const scheda::string html = scheda::render_html(result);
    CHECK_EQ(count_occurrences(html, "<img"), 3);

    return suite_summary("test_golden_image_dedup_across_backends");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_golden_layout_signature();
    fails += test_golden_backend_consistency();
    fails += test_golden_image_dedup_across_backends();
    printf("test_golden: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
