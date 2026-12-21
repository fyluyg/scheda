//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_pdf_a.cpp
/// \brief       Tests for the PDF/A-2b output of the PDF backend:
///              XMP pdfaid identification, sRGB OutputIntent, MarkInfo
///              and the device colour-space constraint.
///
///              When run with an output path argument the test also
///              writes the PDF/A sample file; the CMake test list pairs
///              it with a veraPDF validation test whenever the veraPDF
///              CLI is found on the host.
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

#include "backends/pdf_backend.hpp"
#include "core/types.hpp"
#include "layout/layout.hpp"

#include <fstream>
#include <string>

namespace {

/// A page with a filled rectangle and a text line: exercises the
/// DeviceRGB rg/RG operators and the standard-14 font path.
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
    text.text = "archive me";
    text.box = scheda::rect{10.0, 10.0, 200.0, 20.0};
    text.typeface.family = "Helvetica";
    text.typeface.size_pt = 12.0;
    text.typeface.bold = true;
    text.foreground = scheda::color::rgb(0, 0, 0);
    text.halign = static_cast<int>(scheda::alignment::left);
    text.valign = static_cast<int>(scheda::alignment::top);
    page.texts.push_back(text);

    scheda::layout_result result;
    result.pages.push_back(page);
    return result;
}

int test_pdfa_structure()
{
    const scheda::string pdf = scheda::render_pdf(make_fixture(), "", true);

    // Plain PDF skeleton is unchanged (header 1.5, see pdf_backend.cpp).
    CHECK(has(pdf, "%PDF-1.5"));
    CHECK(has(pdf, "/Type /Catalog"));
    CHECK(has(pdf, "xref"));
    CHECK(has(pdf, "%%EOF"));

    // Catalog carries the PDF/A-2b identification.
    CHECK(has(pdf, "/Metadata "));
    CHECK(has(pdf, "/OutputIntents ["));
    CHECK(has(pdf, "/S /GTS_PDFA1"));
    CHECK(has(pdf, "/OutputConditionIdentifier (sRGB IEC61966-2.1)"));
    CHECK(has(pdf, "/DestOutputProfile "));
    CHECK(has(pdf, "/MarkInfo << /Marked false >>"));

    // The XMP stream identifies PDF/A-2 level B.
    CHECK(has(pdf, "/Type /Metadata /Subtype /XML"));
    CHECK(has(pdf, "xmlns:pdfaid=\"http://www.aiim.org/pdfa/ns/id/\""));
    CHECK(has(pdf, "<pdfaid:part>2</pdfaid:part>"));
    CHECK(has(pdf, "<pdfaid:conformance>B</pdfaid:conformance>"));
    CHECK(has(pdf, "xpacket end"));

    // The OutputIntent profile is an RGB ICC stream with an sRGB
    // alternate (the embedded profile starts with the ICC "acsp" magic).
    CHECK(has(pdf, "/N 3 /Alternate /DeviceRGB"));
    CHECK(has(pdf, "acsp"));

    // Device colour check: content only ever sets DeviceRGB; no CMYK
    // (or other calibrated space) operators may appear anywhere.
    CHECK(!has(pdf, "/DeviceCMYK"));
    CHECK(has(pdf, "rg\n"));
    CHECK(has(pdf, "RG\n"));

    // Trailer file identifier (ISO 19005-2 clause 6.1.3): the /ID entry
    // carries the MD5 of the file content; veraPDF flags its absence.
    CHECK(has(pdf, "/ID [<"));

    // Font embedding (clause 6.2.11.4): the standard-14 Helvetica face
    // used by the fixture must be backed by an embedded TrueType program
    // (Liberation Sans substitute); a naked Base14 name is rejected.
    CHECK(has(pdf, "/FontFile2"));
    CHECK(has(pdf, "/Type /FontDescriptor"));
    CHECK(has(pdf, "/Encoding /WinAnsiEncoding"));

    // Stream EOL marker (clause 6.1.7.1): every stream ends with an EOL
    // before `endstream` so /Length stays exact; without it veraPDF
    // reports an off-by-one and the last byte is lost to the EOL read.
    CHECK(has(pdf, "\nendstream"));

    return suite_summary("test_pdfa_structure");
}

int test_plain_pdf_untouched()
{
    // Without the PDF/A switch the document stays the classic plain
    // PDF: no metadata stream, no output intent.
    const scheda::string pdf = scheda::render_pdf(make_fixture(), "", false);
    CHECK(!has(pdf, "/Metadata "));
    CHECK(!has(pdf, "/OutputIntents"));
    CHECK(!has(pdf, "pdfaid"));
    CHECK(has(pdf, "/Type /Catalog"));

    return suite_summary("test_plain_pdf_untouched");
}

/// C ABI path: sc_report_set_pdfa toggles the PDF/A-2b output at runtime
/// (the compile-time SCHEDA_PDF_PDFA default is OFF in the CI builds).
int test_pdfa_runtime_switch()
{
    sc_report_t r = sc_report_open();
    if (r == nullptr)
        return 1;

    const std::string band = sc_model_add_band(r, "page", "ReportHeader");
    if (band.empty())
    {
        sc_report_close(r);
        return 1;
    }
    const std::string text = sc_model_add_item(r, band.c_str(), "Text");
    if (text.empty())
    {
        sc_report_close(r);
        return 1;
    }
    sc_model_set_geometry(r, text.c_str(), 10, 10, 200, 24);
    sc_model_set_prop(r, text.c_str(), "content", "archive me");
    if (sc_report_render(r) != SC_OK)
    {
        sc_report_close(r);
        return 1;
    }

    const char *data = nullptr;
    size_t len = 0;

    // Default (compile-time OFF): classic plain PDF, no archive markers.
    CHECK(sc_report_export_pdf_string(r, &data, &len) == SC_OK);
    CHECK(data != nullptr && len > 0);
    if (data != nullptr)
        CHECK(!has(std::string(data, len), "pdfaid"));

    // Runtime switch on: PDF/A-2b markers appear.
    CHECK(sc_report_set_pdfa(r, 1) == SC_OK);
    CHECK(sc_report_export_pdf_string(r, &data, &len) == SC_OK);
    CHECK(data != nullptr && len > 0);
    if (data != nullptr)
    {
        CHECK(has(std::string(data, len), "pdfaid"));
        CHECK(has(std::string(data, len), "/OutputIntents"));
    }

    // And back off: plain PDF again.
    CHECK(sc_report_set_pdfa(r, 0) == SC_OK);
    CHECK(sc_report_export_pdf_string(r, &data, &len) == SC_OK);
    if (data != nullptr)
        CHECK(!has(std::string(data, len), "pdfaid"));

    sc_report_close(r);
    return suite_summary("test_pdfa_runtime_switch");
}

/// Write the PDF/A sample for the veraPDF validation step (optional).
void emit_sample(const char *path)
{
    const scheda::string pdf = scheda::render_pdf(make_fixture(), "", true);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(pdf.data(), static_cast<std::streamsize>(pdf.size()));
}

} // namespace

int main(int argc, char **argv)
{
    int fails = 0;
    fails += test_pdfa_structure();
    fails += test_plain_pdf_untouched();
    fails += test_pdfa_runtime_switch();
    if (argc > 1)
        emit_sample(argv[1]);
    printf("test_pdf_a: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
