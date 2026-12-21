//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_advanced.cpp
/// \brief       Tests for the stage-E engine features: static-text
///              translation, style inheritance, right/bottom anchoring,
///              the print API and the preview Print button.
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
/// 2026-12-18 | 0.1.1 | fylu | Print paths folded into common/plat/plat_util.hpp
//********************************************************************
#include "test_framework.hpp"

#include "scheda.h"

#include <algorithm>
#include <fstream>
#include <string>
#include <vector>

#include "backends/html_backend.hpp"
#include "data/json.hpp"
#include "layout/layout.hpp"
#include "model/report.hpp"
#include "model/report_json.hpp"
#include "plat/plat_util.hpp"
#include "xml/report_xml.hpp"

namespace {

scheda::report_model make_header_model()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{400, 300};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto h = std::make_unique<scheda::band>();
    h->type = scheda::band_type::page_header;
    h->geometry.h = 60.0;

    auto t = std::make_unique<scheda::text_item>();
    t->geometry = scheda::rect{10, 10, 100, 20};
    t->content = "Title";
    t->typeface.size_pt = 10;
    h->items.push_back(std::move(t));

    model.page_.bands.push_back(std::move(h));
    return model;
}

int test_translation()
{
    scheda::report_model model = make_header_model();
    model.translations["zh"] = {{"Title", "\xe6\xa0\x87\xe9\xa2\x98"}};

    // No language selected: the text renders verbatim.
    {
        scheda::layout_result result;
        scheda::string error;
        CHECK(scheda::layout_report_multi(model, {}, nullptr, nullptr, result,
                                          error));
        CHECK_EQ(result.pages.size(), 1u);
        CHECK_EQ(result.pages[0].texts.size(), 1u);
        CHECK_STR(result.pages[0].texts[0].text, "Title");
    }

    // Chinese selected: the static text is translated.
    {
        scheda::layout_result result;
        scheda::string error;
        const scheda::string lang("zh");
        CHECK(scheda::layout_report_multi(model, {}, nullptr, &lang, result,
                                          error));
        CHECK_EQ(result.pages.size(), 1u);
        CHECK_STR(result.pages[0].texts[0].text,
                  "\xe6\xa0\x87\xe9\xa2\x98");
    }

    // Unknown language or missing key: fall back to the source text.
    {
        scheda::layout_result result;
        scheda::string error;
        const scheda::string lang("de");
        CHECK(scheda::layout_report_multi(model, {}, nullptr, &lang, result,
                                          error));
        CHECK_STR(result.pages[0].texts[0].text, "Title");
    }

    // XML round-trip keeps the translation table.
    scheda::string xml;
    CHECK(scheda::write_report_xml(model, xml));
    scheda::report_model loaded;
    scheda::string error;
    CHECK(scheda::read_report_xml(xml, loaded, error));
    CHECK_EQ(loaded.translations.size(), 1u);
    const auto zh = loaded.translations.find("zh");
    CHECK(zh != loaded.translations.end());
    CHECK_STR(zh->second.at("Title"), "\xe6\xa0\x87\xe9\xa2\x98");
    return suite_summary("test_translation");
}

int test_style_inheritance()
{
    // Base style plus a derived style referencing it through basedOn.
    scheda::report_model model = make_header_model();
    model.styles["base"] = {{"foreground", "#FF0000"},
                            {"bold", "true"},
                            {"fontSize", "12"}};
    model.styles["derived"] = {{"basedOn", "base"}, {"fontSize", "14"}};
    model.page_.bands[0]->items[0]->style = "derived";

    // Styles are applied to items when a model is loaded, so exercise the
    // full XML round-trip: write -> read (inheritance resolution + style
    // defaults) -> layout.
    scheda::string xml;
    CHECK(scheda::write_report_xml(model, xml));
    CHECK(xml.find("basedOn") != scheda::string::npos);
    scheda::report_model loaded;
    scheda::string error;
    CHECK(scheda::read_report_xml(xml, loaded, error));

    scheda::layout_result result;
    CHECK(scheda::layout_report_multi(loaded, {}, nullptr, nullptr, result,
                                      error));
    CHECK_EQ(result.pages.size(), 1u);
    const scheda::placed_text &pt = result.pages[0].texts[0];
    CHECK_STR(pt.text, "Title");
    // Derived overrides fontSize; inherited bold/foreground survive.
    CHECK_EQ(pt.typeface.size_pt, 14);
    CHECK(pt.typeface.bold);
    CHECK_EQ(pt.foreground.r, 255);
    CHECK_EQ(pt.foreground.g, 0);
    CHECK_EQ(pt.foreground.b, 0);

    // The resolved style keeps the inherited attrs and drops basedOn.
    const auto derived = loaded.styles.find("derived");
    CHECK(derived != loaded.styles.end());
    bool saw_bold = false;
    bool saw_size = false;
    bool saw_based = false;
    for (const auto &kv : derived->second)
    {
        if (kv.first == "bold" && kv.second == "true")
            saw_bold = true;
        if (kv.first == "fontSize" && kv.second == "14")
            saw_size = true;
        if (kv.first == "basedOn")
            saw_based = true;
    }
    CHECK(saw_bold);
    CHECK(saw_size);
    CHECK(!saw_based); // basedOn is consumed by inheritance resolution

    // The same inheritance flows through the JSON model path.
    scheda::json_value model_json;
    scheda::model_to_json(model, model_json);
    const scheda::string json_text = scheda::json_write(model_json);
    scheda::json_value parsed;
    CHECK(scheda::json_parse(json_text, parsed, error));
    scheda::report_model json_loaded;
    CHECK(scheda::model_from_json(parsed, json_loaded, error));
    scheda::layout_result json_result;
    CHECK(scheda::layout_report_multi(json_loaded, {}, nullptr, nullptr,
                                      json_result, error));
    CHECK_EQ(json_result.pages.size(), 1u);
    const scheda::placed_text &jpt = json_result.pages[0].texts[0];
    CHECK_EQ(jpt.typeface.size_pt, 14);
    CHECK(jpt.typeface.bold);
    CHECK_EQ(jpt.foreground.r, 255);

    // Cyclic inheritance terminates cleanly instead of hanging.
    std::map<scheda::string,
             std::vector<std::pair<scheda::string, scheda::string>>> styles;
    styles["a"] = {{"basedOn", "b"}};
    styles["b"] = {{"basedOn", "a"}};
    CHECK(!scheda::resolve_style_inheritance(styles, error));
    return suite_summary("test_style_inheritance");
}

int test_anchors()
{
    scheda::report_model model = make_header_model();

    // Right anchor: distance from the band's right edge is preserved.
    auto r = std::make_unique<scheda::text_item>();
    r->geometry = scheda::rect{10, 10, 40, 20};
    r->content = "Right";
    r->anchor_right = true;
    model.page_.bands[0]->items.push_back(std::move(r));

    // Bottom anchor: distance from the band's bottom edge is preserved.
    auto b = std::make_unique<scheda::text_item>();
    b->geometry = scheda::rect{10, 10, 40, 20};
    b->content = "Bottom";
    b->anchor_bottom = true;
    model.page_.bands[0]->items.push_back(std::move(b));

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report_multi(model, {}, nullptr, nullptr, result,
                                      error));
    CHECK_EQ(result.pages.size(), 1u);
    CHECK_EQ(result.pages[0].texts.size(), 3u);

    // content_width = 400 - 40 - 40 = 320; band_h = 60.
    // Right: x = 40 + 320 - (10 + 40) = 310, y = 40 + 10 = 50.
    // Bottom: x = 50, y = 40 + 60 - (10 + 20) = 70.
    for (const scheda::placed_text &t : result.pages[0].texts)
    {
        if (t.text == "Right")
        {
            CHECK_NEAR(t.box.x, 310.0, 1e-6);
            CHECK_NEAR(t.box.y, 50.0, 1e-6);
        }
        else if (t.text == "Bottom")
        {
            CHECK_NEAR(t.box.x, 50.0, 1e-6);
            CHECK_NEAR(t.box.y, 70.0, 1e-6);
        }
    }

    // Anchor flags survive an XML round-trip.
    scheda::string xml;
    CHECK(scheda::write_report_xml(model, xml));
    CHECK(xml.find("anchorRight") != scheda::string::npos);
    CHECK(xml.find("anchorBottom") != scheda::string::npos);
    return suite_summary("test_anchors");
}

int test_print_api()
{
    const char *k_xml = R"(<?xml version="1.0" encoding="UTF-8"?>
<Report name="Print">
  <Page width="200" height="120" marginLeft="10" marginTop="10"
        marginRight="10" marginBottom="10">
    <ReportHeader geometry="0,0,180,60">
      <Text geometry="0,0,180,24" content="Spool me" fontSize="16"/>
    </ReportHeader>
  </Page>
</Report>
)";

    sc_report_t report = sc_report_open();
    CHECK(report != nullptr);
    CHECK_EQ(sc_report_load_string(report, k_xml, 0), SC_OK);
    CHECK_EQ(sc_report_render(report), SC_OK);

    // Not rendered -> rejected.
    sc_report_t empty = sc_report_open();
    CHECK_EQ(sc_report_print(empty, nullptr), SC_ERR_INVALID_ARG);
    sc_report_close(empty);

    // Malformed options JSON -> invalid argument.
    CHECK_EQ(sc_report_print(report, "{not json"), SC_ERR_INVALID_ARG);

    // dryRun: spool the PDF to a known path without touching the spooler.
    const std::string out =
        scheda::plat::join(scheda::plat::temp_dir(),
                           "scheda_test_print.pdf");
    // JSON strings cannot contain lone backslashes, and Windows
    // temp_dir() returns them. Normalise to forward slashes: they are
    // accepted by every file API used below and are a no-op on POSIX.
    std::string json_path = out;
    std::replace(json_path.begin(), json_path.end(), '\\', '/');
    const std::string opts = "{\"dryRun\":true,\"copies\":2,\"output\":\"" +
                             json_path + "\"}";
    CHECK_EQ(sc_report_print(report, opts.c_str()), SC_OK);
    std::ifstream in(out, std::ios::binary);
    CHECK(in.good());
    std::string head;
    head.resize(4);
    in.read(&head[0], 4);
    CHECK_STR(head, "%PDF");
    CHECK_EQ(sc_report_page_count(report), 1);

    // Default dryRun without output still spools to the fallback path.
    CHECK_EQ(sc_report_print(report, "{\"dryRun\":true}"), SC_OK);
    scheda::plat::stat_t st{};
    const std::string dryrun = scheda::plat::join(
        scheda::plat::temp_dir(), "scheda_print_dryrun.pdf");
    CHECK(scheda::plat::file_stat(dryrun.c_str(), &st) == 0);
    CHECK(st.st_size > 100);

    // A named destination that does not exist is rejected by the spooler.
    const std::string bad_opts =
        "{\"printer\":\"scheda_no_such_queue_xyz\",\"output\":\"" +
        json_path + "\"}";
    CHECK_EQ(sc_report_print(report, bad_opts.c_str()), SC_ERR_PRINT);

    sc_report_close(report);
    return suite_summary("test_print_api");
}

int test_preview_print_button()
{
    scheda::layout_result result;
    scheda::string error;
    scheda::report_model model = make_header_model();
    CHECK(scheda::layout_report_multi(model, {}, nullptr, nullptr, result,
                                      error));

    const scheda::string html = scheda::render_preview_html(result);
    CHECK(html.find("window.print()") != scheda::string::npos);
    CHECK(html.find("@media print") != scheda::string::npos);
    CHECK(html.find(".page.active{display:block;}") !=
          scheda::string::npos);
    return suite_summary("test_preview_print_button");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_translation();
    fails += test_style_inheritance();
    fails += test_anchors();
    fails += test_print_api();
    fails += test_preview_print_button();
    printf("test_advanced: %d test(s) failed\n", fails);
    return fails != 0 ? 1 : 0;
}
