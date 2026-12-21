//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_text_shaping.cpp
/// \brief       HarfBuzz text shaping consistency tests.
///
///              The shared shaping layer (backend_text.hpp) must agree
///              with FreeType, whether or not HarfBuzz is built in:
///                - with SCHEDA_WITH_HARFBUZZ=ON a CJK run shapes through
///                  the hb_font_funcs bridge and the glyph ids / advances
///                  must match the per-character FreeType metrics (CJK
///                  glyphs carry no kerning in the test fonts);
///                - with SCHEDA_WITH_HARFBUZZ=OFF the legacy hex-gid
///                  payload path keeps the same numbers.
///
///              A minimal Data-band report with a CJK label then checks
///              the PDF backend output: shaped runs emit a TJ array,
///              the fallback emits a plain hex <...> Tj.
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

#include "backends/backend_text.hpp"
#include "backends/pdf_backend.hpp"
#include "layout/layout.hpp"

#include <fstream>
#include <string>

#ifndef SCHEDA_SOURCE_DIR
#define SCHEDA_SOURCE_DIR ".."
#endif

namespace {

/// First installed CJK font, or "" when none is present. The DejaVu entry
/// is a last-resort fallback so the ASCII paths still run on machines
/// without any CJK font.
const char *cjk_font()
{
    static const char *const candidates[] = {
        "C:\\Windows\\Fonts\\msyh.ttc",   // Windows: MS YaHei
        "C:\\Windows\\Fonts\\simsun.ttc", // Windows: SimSun
        "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf",
        "/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc",
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    };
    for (const char *c : candidates)
    {
        std::ifstream f(c, std::ios::binary);
        if (f)
            return c;
    }
    return "";
}

/// A text item with the given size, otherwise defaulted.
scheda::placed_text make_text(double size_pt)
{
    scheda::placed_text t;
    t.typeface.size_pt = size_pt;
    return t;
}

/// Load the CJK font once per suite call; null on failure.
bool load_font(scheda::backend_text::ttf_font &cjk)
{
    const char *path = cjk_font();
    return path[0] != '\0' && cjk.load(path);
}

/// Shared measurement assertions that must hold in BOTH build modes.
/// `run` is a CJK run from splitting `text`.
void check_run_agrees(const scheda::backend_text::text_run &run,
                      const scheda::backend_text::ttf_font &cjk,
                      const scheda::string &text, double em)
{
    // One glyph per code point in the test fonts (no CJK ligatures), and
    // the FreeType advance per glyph: shaping must not invent different
    // geometry than the per-character path.
    const std::vector<unsigned> cps =
        scheda::backend_text::decode_utf8(text);
    double expected = 0.0;
    for (unsigned cp : cps)
        expected += cjk.advance_em(cjk.glyph_for(cp)) * em;
    CHECK_NEAR(run.width_pt, expected, 1e-6);
}

int test_split_runs_cjk()
{
    scheda::backend_text::ttf_font cjk;
    if (!load_font(cjk))
    {
        printf("test_text_shaping: SKIP split_runs (no CJK font)\n");
        return 0;
    }
    const double em = 12.0;
    const scheda::placed_text t = make_text(em);

    // A single ideograph: shaped output and FreeType must agree exactly.
    const scheda::string one = "\xE5\x8D\x95"; // U+5355
    {
        const std::vector<scheda::backend_text::text_run> runs =
            scheda::backend_text::split_runs(t, &cjk, one);
        CHECK_EQ(static_cast<int>(runs.size()), 1);
        if (g_fails != 0)
            return suite_summary("split_runs_cjk");
        CHECK(runs[0].cjk);
        check_run_agrees(runs[0], cjk, one, em);
#ifdef SCHEDA_WITH_HARFBUZZ
        CHECK_EQ(static_cast<int>(runs[0].gids.size()), 1);
        CHECK_EQ(runs[0].gids[0], cjk.glyph_for(0x5355u));
        CHECK_EQ(runs[0].gid_cps[0], 0x5355u);
        CHECK_NEAR(runs[0].glyph_x_em[0], 0.0, 1e-9);
#else
        CHECK_EQ(runs[0].payload.size(), 4u); // one 4-hex-char gid
#endif
    }

    // A short CJK string: width is the sum of the per-character advances
    // (no kerning in the test fonts), glyph count equals code points.
    const scheda::string many = "\xE8\xAE\xA2\xE5\x8D\x95\xE7\xBC\x96\xE5\x8F\xB7";
    {
        const std::vector<scheda::backend_text::text_run> runs =
            scheda::backend_text::split_runs(t, &cjk, many);
        CHECK_EQ(static_cast<int>(runs.size()), 1);
        if (g_fails != 0)
            return suite_summary("split_runs_cjk");
        CHECK(runs[0].cjk);
        check_run_agrees(runs[0], cjk, many, em);
#ifdef SCHEDA_WITH_HARFBUZZ
        CHECK_EQ(static_cast<int>(runs[0].gids.size()), 4);
        // The per-glyph pen positions advance monotonically and the
        // final position matches the run width (em -> pt via `em`).
        CHECK_NEAR((runs[0].glyph_x_em[3] +
                    cjk.advance_em(runs[0].gids[3])) *
                       em,
                   runs[0].width_pt, 1e-6);
#else
        CHECK_EQ(runs[0].payload.size(), 16u); // four 4-hex-char gids
#endif
    }

    return suite_summary("split_runs_cjk");
}

int test_split_runs_mixed()
{
    scheda::backend_text::ttf_font cjk;
    if (!load_font(cjk))
    {
        printf("test_text_shaping: SKIP mixed runs (no CJK font)\n");
        return 0;
    }
    const double em = 10.0;
    const scheda::placed_text t = make_text(em);

    // "ABC" + CJK pair + "123": three alternating runs, ASCII payloads
    // verbatim, CJK run shaped the same way in both build modes.
    const scheda::string text =
        "ABC\xE8\xAE\xA2\xE5\x8D\x95"
        "123";
    const std::vector<scheda::backend_text::text_run> runs =
        scheda::backend_text::split_runs(t, &cjk, text);
    CHECK_EQ(static_cast<int>(runs.size()), 3);
    if (g_fails != 0)
        return suite_summary("split_runs_mixed");
    CHECK(!runs[0].cjk);
    CHECK(runs[1].cjk);
    CHECK(!runs[2].cjk);
    CHECK_STR(runs[0].payload, "ABC");
    CHECK_STR(runs[2].payload, "123");
    // ASCII width stays the 0.5em-per-character approximation.
    CHECK_NEAR(runs[0].width_pt, 1.5 * em, 1e-9);
    // The CJK run width matches FreeType in both modes.
    check_run_agrees(runs[1], cjk, "\xE8\xAE\xA2\xE5\x8D\x95", em);

    // Without a CJK font the whole line collapses to one ASCII run and
    // non-ASCII becomes '?'.
    const std::vector<scheda::backend_text::text_run> fallback =
        scheda::backend_text::split_runs(t, nullptr, text);
    CHECK_EQ(static_cast<int>(fallback.size()), 1);
    if (g_fails != 0)
        return suite_summary("split_runs_mixed");
    CHECK(!fallback[0].cjk);
    CHECK_STR(fallback[0].payload, "ABC??123");

    return suite_summary("split_runs_mixed");
}

/// Assemble the minimal Data-band report with a CJK label and a
/// substituted order id, then render the native PDF.
int test_pdf_shaped_output()
{
    sc_report_t r = sc_report_open();
    CHECK(r != nullptr);
    if (r == nullptr)
        return suite_summary("pdf_shaped_output");

    const std::string band = sc_model_add_band(r, "page", "Data");
    CHECK(!band.empty());
    CHECK(sc_model_set_geometry(r, band.c_str(), 0, 0, 515, 30) == SC_OK);
    const std::string cell = sc_model_add_item(r, band.c_str(), "Text");
    CHECK(!cell.empty());
    CHECK(sc_model_set_geometry(r, cell.c_str(), 0, 2, 200, 24) == SC_OK);
    // Static CJK label + substituted ASCII: the line mixes both run kinds.
    const char *content = "\xE8\xAE\xA2\xE5\x8D\x95\xEF\xBC\x9A$D{order}";
    CHECK(sc_model_set_prop(r, cell.c_str(), "content", content) == SC_OK);
    const char *orders =
        "[{\"order\":\"A-1\"},{\"order\":\"A-2\"},{\"order\":\"A-3\"}]";
    CHECK(sc_report_add_datasource_json(r, "orders", orders, 0) == SC_OK);
    CHECK(sc_report_set_cjk_font_path(r, cjk_font()) == SC_OK);
    CHECK(sc_report_render(r) == SC_OK);

    const char *buf = nullptr;
    size_t len = 0;
    CHECK(sc_report_export_pdf_string(r, &buf, &len) == SC_OK);
    if (g_fails != 0 || buf == nullptr)
    {
        sc_report_close(r);
        return suite_summary("pdf_shaped_output");
    }
    const scheda::string pdf(buf, len);
    sc_report_close(r);

    // The embedded font cluster exists and stays extractable.
    CHECK(pdf.find("/Type0") != scheda::string::npos);
    CHECK(pdf.find("/ToUnicode") != scheda::string::npos);
#ifdef SCHEDA_WITH_HARFBUZZ
    // Shaped CJK runs draw through a TJ array (kerning-capable).
    CHECK(pdf.find("] TJ") != scheda::string::npos);
#else
    // Fallback path draws hex-gid runs with plain Tj.
    CHECK(pdf.find("> Tj") != scheda::string::npos);
#endif

    return suite_summary("pdf_shaped_output");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_split_runs_cjk();
    fails += test_split_runs_mixed();
    fails += test_pdf_shaped_output();
    printf("test_text_shaping: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
