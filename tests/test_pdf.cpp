//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_pdf.cpp
/// \brief       Tests for the dependency-free PDF render backend.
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
/// 2026-12-13 | 0.2.0 | fylu | Image embedding tests (PNG/JPEG XObjects)
//********************************************************************
#include "test_framework.hpp"

#include "backends/pdf_backend.hpp"
#include "core/types.hpp"
#include "demo/cjk_font.hpp"
#include "layout/layout.hpp"

#include <cstdint>
#include <cstring>

namespace {

scheda::layout_result make_fixture()
{
    scheda::rendered_page page;
    page.page_size = scheda::size{595.0, 842.0};

    scheda::placed_shape rect;
    rect.box = scheda::rect{10.0, 10.0, 200.0, 80.0};
    rect.shape = scheda::shape_type::rectangle;
    rect.fill.c = scheda::color::rgb(240, 240, 240);
    rect.fill.solid = true;
    rect.stroke.c = scheda::color::rgb(0, 0, 0);
    rect.stroke.width = 1.0;
    rect.stroke.style = scheda::line_style::solid;
    page.shapes.push_back(rect);

    scheda::placed_text text;
    text.text = "Hello (PDF) \\ World";
    text.box = scheda::rect{10.0, 10.0, 200.0, 20.0};
    text.typeface.family = "Helvetica";
    text.typeface.size_pt = 12.0;
    text.typeface.bold = true;
    text.foreground = scheda::color::rgb(0, 0, 0);
    text.halign = static_cast<int>(scheda::alignment::left);
    text.valign = static_cast<int>(scheda::alignment::top);
    text.style.background_mode = 1;
    text.style.background_color = scheda::color::rgb(255, 255, 255);
    text.style.borders = scheda::border_side::top | scheda::border_side::bottom;
    page.texts.push_back(text);

    scheda::layout_result result;
    result.pages.push_back(page);
    return result;
}

int test_pdf_structure()
{
    const scheda::string pdf = scheda::render_pdf(make_fixture(), "");

    CHECK(has(pdf, "%PDF-1.5"));
    CHECK(has(pdf, "/Type /Catalog"));
    CHECK(has(pdf, "/Type /Pages"));
    CHECK(has(pdf, "/Type /Page"));
    CHECK(has(pdf, "/Type /Font"));
    CHECK(has(pdf, "/Helvetica-Bold"));
    CHECK(has(pdf, "BT"));
    CHECK(has(pdf, "ET"));
    CHECK(has(pdf, "Hello \\(PDF\\) \\\\ World"));
    CHECK(has(pdf, "re f"));
    CHECK(has(pdf, "xref"));
    CHECK(has(pdf, "trailer"));
    CHECK(has(pdf, "startxref"));
    CHECK(has(pdf, "%%EOF"));

    return suite_summary("test_pdf_structure");
}

int test_pdf_multi_page()
{
    scheda::layout_result result = make_fixture();
    result.pages.push_back(result.pages.front());

    const scheda::string pdf = scheda::render_pdf(result, "");

    CHECK(has(pdf, "/Count 2"));
    // Two /Page entries and two content streams.
    const std::size_t first = pdf.find("/Type /Page");
    CHECK(first != scheda::string::npos);
    CHECK(pdf.find("/Type /Page", first + 1) != scheda::string::npos);
    CHECK(has(pdf, "endstream"));

    return suite_summary("test_pdf_multi_page");
}

int test_pdf_chinese()
{
    scheda::rendered_page page;
    page.page_size = scheda::size{595.0, 842.0};

    scheda::placed_text text;
    text.text = "\xE4\xB8\xAD\xE6\x96\x87\xE6\xB5\x8B\xE8\xAF\x95"; // 中文测试
    text.box = scheda::rect{10.0, 10.0, 200.0, 20.0};
    text.typeface.family = "sans-serif";
    text.typeface.size_pt = 12.0;
    text.foreground = scheda::color::rgb(0, 0, 0);
    text.halign = static_cast<int>(scheda::alignment::left);
    text.valign = static_cast<int>(scheda::alignment::top);
    text.style.background_mode = 0;
    text.style.borders = 0;
    page.texts.push_back(text);

    scheda::layout_result result;
    result.pages.push_back(page);

    const scheda::string pdf = scheda::render_pdf(
        result, scheda::demo::find_cjk_font());

    CHECK(has(pdf, "/Type0"));
    CHECK(has(pdf, "/Identity-H"));
    CHECK(has(pdf, "/FontFile2"));
    CHECK(has(pdf, "/ToUnicode"));
    // CJK is emitted as a hex glyph string, not collapsed to WinAnsi '?':
    // a plain <...> Tj without HarfBuzz, a kerning-capable [...] TJ array
    // when shaping is built in.
    CHECK(has(pdf, "> Tj") || has(pdf, "] TJ"));
    CHECK(!has(pdf, "(????"));

    return suite_summary("test_pdf_chinese");
}

// --- Image embedding tests: self-contained PNG/JPEG generators. ----------
// The PNG uses a single stored (uncompressed) deflate block inside a zlib
// stream, so no compressor is needed; CRC32/adler32 are computed here.

uint32_t crc32_table[256];
bool crc32_ready = false;

void crc32_init()
{
    for (uint32_t i = 0; i < 256; ++i)
    {
        uint32_t c = i;
        for (int k = 0; k < 8; ++k)
            c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crc32_table[i] = c;
    }
    crc32_ready = true;
}

uint32_t crc32(const unsigned char *data, std::size_t n)
{
    if (!crc32_ready)
        crc32_init();
    uint32_t crc = 0xFFFFFFFFu;
    for (std::size_t i = 0; i < n; ++i)
        crc = crc32_table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

uint32_t adler32(const unsigned char *data, std::size_t n)
{
    uint32_t a = 1;
    uint32_t b = 0;
    for (std::size_t i = 0; i < n; ++i)
    {
        a = (a + data[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

void append_chunk(scheda::string &out, const char type[4],
                  const unsigned char *data, std::size_t n)
{
    out += static_cast<char>((n >> 24) & 0xFF);
    out += static_cast<char>((n >> 16) & 0xFF);
    out += static_cast<char>((n >> 8) & 0xFF);
    out += static_cast<char>(n & 0xFF);

    unsigned char buf[4096];
    std::memcpy(buf, type, 4);
    if (n)
        std::memcpy(buf + 4, data, n);
    const uint32_t crc = crc32(buf, 4 + n);

    out.append(type, 4);
    out.append(reinterpret_cast<const char *>(data), n);
    out += static_cast<char>((crc >> 24) & 0xFF);
    out += static_cast<char>((crc >> 16) & 0xFF);
    out += static_cast<char>((crc >> 8) & 0xFF);
    out += static_cast<char>(crc & 0xFF);
}

/// A valid 1x1 RGB PNG (8-bit, non-interlaced) of the given colour.
scheda::string make_png_1x1(unsigned char r, unsigned char g, unsigned char b)
{
    scheda::string out;
    out.append("\x89PNG\r\n\x1a\n", 8);

    const unsigned char ihdr[13] = {0, 0, 0, 1, 0, 0, 0, 1, 8, 2, 0, 0, 0};
    append_chunk(out, "IHDR", ihdr, sizeof(ihdr));

    // IDAT: zlib header + one stored deflate block + adler32 checksum.
    const unsigned char raw[4] = {0, r, g, b}; // filter 0 + one RGB pixel
    scheda::string idat;
    idat += '\x78';
    idat += '\x01';
    idat += '\x01'; // BFINAL=1, BTYPE=00 (stored)
    const unsigned n = sizeof(raw);
    idat += static_cast<char>(n & 0xFF);
    idat += static_cast<char>((n >> 8) & 0xFF);
    const unsigned nn = static_cast<unsigned>(~n);
    idat += static_cast<char>(nn & 0xFF);
    idat += static_cast<char>((nn >> 8) & 0xFF);
    idat.append(reinterpret_cast<const char *>(raw), sizeof(raw));
    const uint32_t adler = adler32(raw, sizeof(raw));
    idat += static_cast<char>((adler >> 24) & 0xFF);
    idat += static_cast<char>((adler >> 16) & 0xFF);
    idat += static_cast<char>((adler >> 8) & 0xFF);
    idat += static_cast<char>(adler & 0xFF);
    append_chunk(out, "IDAT",
                 reinterpret_cast<const unsigned char *>(idat.data()),
                 idat.size());

    append_chunk(out, "IEND", nullptr, 0);
    return out;
}

/// A minimal 1x1 RGB JPEG: SOI + SOF0 (dimensions, 3 components) + EOI.
scheda::string make_jpeg_1x1()
{
    scheda::string out;
    out += '\xFF';
    out += '\xD8'; // SOI
    out += '\xFF';
    out += '\xC0'; // SOF0
    out += '\x00';
    out += '\x11'; // length 17 (2 + 15)
    out += '\x08'; // precision
    out += '\x00';
    out += '\x01'; // height 1
    out += '\x00';
    out += '\x01'; // width 1
    out += '\x03'; // 3 components
    out += '\x01';
    out += '\x11';
    out += '\x00'; // Y
    out += '\x02';
    out += '\x11';
    out += '\x01'; // Cb
    out += '\x03';
    out += '\x11';
    out += '\x01'; // Cr
    out += '\xFF';
    out += '\xD9'; // EOI
    return out;
}

scheda::string b64_encode(const scheda::string &in)
{
    static const char *tbl =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    scheda::string out;
    const unsigned char *p =
        reinterpret_cast<const unsigned char *>(in.data());
    std::size_t i = 0;
    while (i + 2 < in.size())
    {
        const unsigned v = (p[i] << 16) | (p[i + 1] << 8) | p[i + 2];
        out += tbl[(v >> 18) & 63];
        out += tbl[(v >> 12) & 63];
        out += tbl[(v >> 6) & 63];
        out += tbl[v & 63];
        i += 3;
    }
    const std::size_t rem = in.size() - i;
    if (rem == 1)
    {
        const unsigned v = p[i] << 16;
        out += tbl[(v >> 18) & 63];
        out += tbl[(v >> 12) & 63];
        out += "==";
    }
    else if (rem == 2)
    {
        const unsigned v = (p[i] << 16) | (p[i + 1] << 8);
        out += tbl[(v >> 18) & 63];
        out += tbl[(v >> 12) & 63];
        out += tbl[(v >> 6) & 63];
        out += '=';
    }
    return out;
}

scheda::layout_result image_fixture(const scheda::string &source)
{
    scheda::rendered_page page;
    page.page_size = scheda::size{595.0, 842.0};

    scheda::placed_image im;
    im.source = source;
    im.box = scheda::rect{50.0, 60.0, 120.0, 90.0};
    im.keep_aspect_ratio = true;
    im.center = true;
    page.images.push_back(im);

    scheda::layout_result result;
    result.pages.push_back(page);
    return result;
}

int test_pdf_image_png()
{
    const scheda::string png = make_png_1x1(255, 0, 0);
    const scheda::string uri = "data:image/png;base64," + b64_encode(png);
    const scheda::string pdf = scheda::render_pdf(image_fixture(uri), "");

    CHECK(has(pdf, "/Type /XObject"));
    CHECK(has(pdf, "/Subtype /Image"));
    CHECK(has(pdf, "/FlateDecode"));
    CHECK(has(pdf, "/Predictor 15"));
    CHECK(has(pdf, "/Colors 3"));
    CHECK(has(pdf, "/XObject << /Im1"));
    CHECK(has(pdf, "cm /Im1 Do"));

    return suite_summary("test_pdf_image_png");
}

int test_pdf_image_jpeg()
{
    const scheda::string uri =
        "data:image/jpeg;base64," + b64_encode(make_jpeg_1x1());
    const scheda::string pdf = scheda::render_pdf(image_fixture(uri), "");

    CHECK(has(pdf, "/Type /XObject"));
    CHECK(has(pdf, "/DCTDecode"));
    CHECK(has(pdf, "/DeviceRGB"));
    CHECK(has(pdf, "/Im1 Do"));

    return suite_summary("test_pdf_image_jpeg");
}

int test_pdf_image_dedup()
{
    const scheda::string uri =
        "data:image/png;base64," + b64_encode(make_png_1x1(0, 128, 0));
    scheda::layout_result result = image_fixture(uri);
    // The same source twice on page 1, and the whole page copied to page 2:
    // four draws must still embed exactly one image object.
    scheda::placed_image second = result.pages[0].images[0];
    second.box = scheda::rect{200.0, 200.0, 40.0, 40.0};
    result.pages[0].images.push_back(second);
    result.pages.push_back(result.pages[0]);

    const scheda::string pdf = scheda::render_pdf(result, "");

    const std::size_t first = pdf.find("/Subtype /Image");
    CHECK(first != scheda::string::npos);
    CHECK(pdf.find("/Subtype /Image", first + 1) == scheda::string::npos);
    const std::size_t draw = pdf.find("/Im1 Do");
    CHECK(draw != scheda::string::npos);
    CHECK(pdf.find("/Im1 Do", draw + 1) != scheda::string::npos);

    return suite_summary("test_pdf_image_dedup");
}

int test_pdf_image_missing()
{
    const scheda::string pdf = scheda::render_pdf(
        image_fixture("no_such_image_anywhere.png"), "");

    // The image is dropped with a stderr warning; the PDF stays valid.
    CHECK(has(pdf, "%PDF-1.5"));
    CHECK(has(pdf, "startxref"));
    CHECK(!has(pdf, "/XObject"));

    return suite_summary("test_pdf_image_missing");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_pdf_structure();
    fails += test_pdf_multi_page();
    fails += test_pdf_chinese();
    fails += test_pdf_image_png();
    fails += test_pdf_image_jpeg();
    fails += test_pdf_image_dedup();
    fails += test_pdf_image_missing();
    printf("test_pdf: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
