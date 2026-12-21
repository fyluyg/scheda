//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_png.cpp
/// \brief       Tests for the PNG raster backend: pixel-accurate geometry
///              and text rasterisation, PNG container encoding (signature,
///              IHDR, inflatable IDAT) and the sc_report_export_png C ABI.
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
/// 2026-12-18 | 0.1.1 | fylu | temp dir + mkdir folded into
///                              common/plat/plat_util.hpp
//********************************************************************
#include "test_framework.hpp"

#include "scheda.h"

#include <zlib.h>

#include <string>
#include <vector>

#include "backends/png_backend.hpp"
#include "layout/layout.hpp"
#include "plat/plat_util.hpp"

namespace {

/// Read a pixel from an RGBA buffer (row-major, top-down).
void pixel_at(const std::vector<unsigned char> &rgba, int w, int x, int y,
              unsigned char &r, unsigned char &g, unsigned char &b,
              unsigned char &a)
{
    const unsigned char *p = rgba.data() + (static_cast<std::size_t>(y) * w + x) * 4;
    r = p[0];
    g = p[1];
    b = p[2];
    a = p[3];
}

/// Count non-white pixels in a sub-rectangle (used to detect text ink).
int non_white(const std::vector<unsigned char> &rgba, int w, int x0, int y0,
              int x1, int y1)
{
    int n = 0;
    for (int y = y0; y <= y1; ++y)
    {
        for (int x = x0; x <= x1; ++x)
        {
            unsigned char r;
            unsigned char g;
            unsigned char b;
            unsigned char a;
            pixel_at(rgba, w, x, y, r, g, b, a);
            if (r < 240 || g < 240 || b < 240)
                ++n;
        }
    }
    return n;
}

scheda::placed_shape make_rect(double x, double y, double w, double h,
                               const scheda::color &fill,
                               bool outline, const scheda::color &stroke)
{
    scheda::placed_shape s;
    s.box = scheda::rect{x, y, w, h};
    s.shape = scheda::shape_type::rectangle;
    s.fill.solid = true;
    s.fill.c = fill;
    if (outline)
    {
        s.stroke.style = scheda::line_style::solid;
        s.stroke.width = 1.0;
        s.stroke.c = stroke;
    }
    else
    {
        s.stroke.style = scheda::line_style::none;
    }
    return s;
}

/// A simple page: red filled rect, blue outlined rect, green ellipse and a
/// Latin text line.
scheda::rendered_page make_sample_page()
{
    scheda::rendered_page page;
    page.page_size = scheda::size{200, 100};

    scheda::placed_shape red =
        make_rect(10, 10, 80, 40, scheda::color::rgb(220, 40, 40), false,
                  scheda::color::rgb(0, 0, 0));
    scheda::placed_shape blue =
        make_rect(110, 10, 80, 40, scheda::color::rgb(255, 255, 255), true,
                  scheda::color::rgb(30, 60, 200));
    blue.fill.solid = false;
    scheda::placed_shape ellipse;
    ellipse.box = scheda::rect{20, 60, 60, 30};
    ellipse.shape = scheda::shape_type::ellipse;
    ellipse.fill.solid = true;
    ellipse.fill.c = scheda::color::rgb(30, 180, 80);
    ellipse.stroke.style = scheda::line_style::none;

    scheda::placed_text text;
    text.text = "Hello PNG";
    text.plain = "Hello PNG";
    text.box = scheda::rect{100, 55, 90, 30};
    text.content_box = scheda::rect{100, 55, 90, 30};
    text.typeface.size_pt = 14.0;
    text.typeface.bold = true;
    text.foreground = scheda::color::rgb(20, 20, 20);
    text.halign = static_cast<int>(scheda::alignment::left);
    text.valign = static_cast<int>(scheda::alignment::top);

    page.shapes.push_back(red);
    page.shapes.push_back(blue);
    page.shapes.push_back(ellipse);
    page.texts.push_back(text);
    return page;
}

int test_png_pixels()
{
    const scheda::rendered_page page = make_sample_page();
    int w = 0;
    int h = 0;
    std::vector<unsigned char> rgba;
    CHECK(scheda::render_png_pixels(page, 2.0, "", "", w, h, rgba));

    // Page 200x100 pt at scale 2 -> 400x200 px.
    CHECK_EQ(w, 400);
    CHECK_EQ(h, 200);
    CHECK_EQ(rgba.size(), 400u * 200u * 4u);

    unsigned char r;
    unsigned char g;
    unsigned char b;
    unsigned char a;

    // Red rect centre (50, 30) pt -> (100, 60) px.
    pixel_at(rgba, w, 100, 60, r, g, b, a);
    CHECK_EQ(r, 220);
    CHECK_EQ(g, 40);
    CHECK_EQ(b, 40);

    // Blue outline top edge (150, 10) pt -> (300, 20) px.
    pixel_at(rgba, w, 300, 20, r, g, b, a);
    CHECK_EQ(r, 30);
    CHECK_EQ(g, 60);
    CHECK_EQ(b, 200);

    // White interior of the outlined rect (centre, far from the edges).
    pixel_at(rgba, w, 300, 60, r, g, b, a);
    CHECK_EQ(r, 255);

    // Green ellipse centre (50, 75) pt -> (100, 150) px.
    pixel_at(rgba, w, 100, 150, r, g, b, a);
    CHECK_EQ(r, 30);
    CHECK_EQ(g, 180);
    CHECK_EQ(b, 80);

    // Text ink inside the "Hello PNG" box.
    CHECK(non_white(rgba, w, 200, 110, 380, 170) > 20);

    // Corner outside every element stays the white page background.
    pixel_at(rgba, w, 1, 1, r, g, b, a);
    CHECK_EQ(r, 255);
    CHECK_EQ(g, 255);
    CHECK_EQ(b, 255);
    CHECK_EQ(a, 255);

    // Invalid scale is rejected.
    std::vector<unsigned char> bad;
    CHECK(!scheda::render_png_pixels(page, 0.0, "", "", w, h, bad));
    CHECK(!scheda::render_png_pixels(page, -1.0, "", "", w, h, bad));

    return suite_summary("test_png_pixels");
}

int test_png_encoding()
{
    const scheda::rendered_page page = make_sample_page();
    int w = 0;
    int h = 0;
    std::vector<unsigned char> rgba;
    CHECK(scheda::render_png_pixels(page, 1.0, "", "", w, h, rgba));
    CHECK_EQ(w, 200);
    CHECK_EQ(h, 100);

    const std::vector<unsigned char> png = scheda::encode_png(w, h, rgba.data());
    CHECK(png.size() > 100);

    // PNG signature.
    static const unsigned char k_sig[] = {0x89, 'P', 'N', 'G', 0x0D,
                                          0x0A, 0x1A, 0x0A};
    CHECK(std::memcmp(png.data(), k_sig, 8) == 0);

    // IHDR is the first chunk: length 13, type "IHDR", width/height follow.
    CHECK(std::memcmp(png.data() + 12, "IHDR", 4) == 0);
    const unsigned char *ihdr = png.data() + 16;
    CHECK_EQ(ihdr[0], 0);
    CHECK_EQ(ihdr[1], 0);
    CHECK_EQ(ihdr[2], 0);
    CHECK_EQ(ihdr[3], 200); // width
    CHECK_EQ(ihdr[7], 100); // height
    CHECK_EQ(ihdr[8], 8);   // bit depth
    CHECK_EQ(ihdr[9], 6);   // RGBA

    // Locate IDAT and inflate it: the raw stream is h*(1 + w*4) bytes with
    // a zero filter byte at the start of every scanline.
    std::size_t pos = 8;
    std::vector<unsigned char> idat;
    while (pos + 8 <= png.size())
    {
        const unsigned len = (static_cast<unsigned>(png[pos]) << 24) |
                             (static_cast<unsigned>(png[pos + 1]) << 16) |
                             (static_cast<unsigned>(png[pos + 2]) << 8) |
                             static_cast<unsigned>(png[pos + 3]);
        if (std::memcmp(png.data() + pos + 4, "IDAT", 4) == 0)
        {
            idat.insert(idat.end(), png.data() + pos + 8,
                        png.data() + pos + 8 + len);
        }
        pos += 12 + len;
    }
    CHECK(!idat.empty());

    const std::size_t raw_size = static_cast<std::size_t>(h) * (w * 4 + 1);
    std::vector<unsigned char> raw(raw_size);
    uLongf dest_len = static_cast<uLongf>(raw.size());
    CHECK(uncompress(raw.data(), &dest_len, idat.data(),
                     static_cast<uLong>(idat.size())) == Z_OK);
    CHECK_EQ(dest_len, raw_size);
    for (int y = 0; y < h; ++y)
        CHECK_EQ(raw[static_cast<std::size_t>(y) * (w * 4 + 1)], 0);

    // Null/invalid inputs are rejected.
    CHECK(scheda::encode_png(0, 10, rgba.data()).empty());
    CHECK(scheda::encode_png(10, 10, nullptr).empty());

    return suite_summary("test_png_encoding");
}

int test_png_c_api_export()
{
    sc_report_t report = sc_report_open();
    CHECK(report != nullptr);

    const char *k_xml = R"(<?xml version="1.0" encoding="UTF-8"?>
<Report name="Png">
  <Page width="200" height="120" marginLeft="10" marginTop="10"
        marginRight="10" marginBottom="10">
    <ReportHeader geometry="0,0,180,60">
      <Text geometry="0,0,180,24" content="PNG export" fontSize="16"/>
      <Shape geometry="0,30,80,20" shape="rect" fillColor="#3366CC"/>
    </ReportHeader>
  </Page>
</Report>
)";
    CHECK_EQ(sc_report_load_string(report, k_xml, 0), SC_OK);
    CHECK_EQ(sc_report_render(report), SC_OK);
    CHECK_EQ(sc_report_page_count(report), 1);

    // Not rendered -> export rejected.
    sc_report_t empty = sc_report_open();
    CHECK_EQ(sc_report_export_png(empty, scheda::plat::temp_dir().c_str(), 96,
                                  "x"),
             SC_ERR_INVALID_ARG);
    sc_report_close(empty);

    // Portable temp dir (forwarded to the common platform layer):
    // %TEMP%/scheda_test_png on Windows, /tmp/scheda_test_png on POSIX.
    const std::string dir =
        scheda::plat::join(scheda::plat::temp_dir(), "scheda_test_png");
    scheda::plat::mkdir(dir);
    CHECK_EQ(sc_report_export_png(report, dir.c_str(), 72, "test"), SC_OK);

    std::string bytes;
    CHECK(scheda::plat::read_file(scheda::plat::join(dir, "test_1.png"),
                                  bytes));
    CHECK(bytes.size() > 100);
    static const unsigned char k_sig[] = {0x89, 'P', 'N', 'G', 0x0D,
                                          0x0A, 0x1A, 0x0A};
    CHECK(std::memcmp(bytes.data(), k_sig, 8) == 0);
    // 200x120 pt at 72 dpi -> 200x120 px.
    CHECK(std::memcmp(bytes.data() + 12, "IHDR", 4) == 0);
    CHECK_EQ(static_cast<unsigned char>(bytes[19]), 200);
    CHECK_EQ(static_cast<unsigned char>(bytes[23]), 120);

    sc_report_close(report);
    return suite_summary("test_png_c_api_export");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_png_pixels();
    fails += test_png_encoding();
    fails += test_png_c_api_export();
    printf("test_png: %d test(s) failed\n", fails);
    return fails != 0 ? 1 : 0;
}
