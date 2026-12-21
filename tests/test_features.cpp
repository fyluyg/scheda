//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_features.cpp
/// \brief       Tests for the stage-F features: page watermark, running
///              totals ($R{}), and conditional highlighting (Crystal
///              Reports Highlighting Expert style).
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
//********************************************************************
#include "test_framework.hpp"

#include "backends/html_backend.hpp"
#include "backends/svg_backend.hpp"
#include "layout/layout.hpp"
#include "model/report.hpp"
#include "xml/report_xml.hpp"

#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace {

struct rows_stub : scheda::row_source
{
    std::vector<std::vector<std::pair<std::string, std::string>>> data;
    int idx = -1;

    bool next() override
    {
        if (idx + 1 < static_cast<int>(data.size()))
        {
            ++idx;
            return true;
        }
        return false;
    }

    scheda::string value(const scheda::string &column) const override
    {
        for (const auto &kv : data[idx])
        {
            if (kv.first == column)
                return kv.second;
        }
        return scheda::string();
    }
};

scheda::report_model make_model()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{400, 500};
    model.page_.margin_left = model.page_.margin_right = 20;
    model.page_.margin_top = model.page_.margin_bottom = 20;
    return model;
}

int test_watermark_xml_roundtrip()
{
    scheda::report_model model = make_model();
    scheda::watermark wm;
    wm.text = "CONFIDENTIAL";
    wm.font_size = 56.0;
    wm.mark_color = scheda::color::rgb(200, 10, 10);
    wm.angle = -30.0;
    wm.opacity = 25;
    wm.tile = true;
    model.page_.watermarks.push_back(wm);

    scheda::string xml;
    CHECK(scheda::write_report_xml(model, xml));
    CHECK(xml.find("text=\"CONFIDENTIAL\"") != scheda::string::npos);
    CHECK(xml.find("angle=\"-30\"") != scheda::string::npos);
    CHECK(xml.find("tile=\"true\"") != scheda::string::npos);

    scheda::report_model back;
    scheda::string error;
    CHECK(scheda::read_report_xml(xml, back, error));
    CHECK_EQ(back.page_.watermarks.size(), 1u);
    CHECK_STR(back.page_.watermarks[0].text, "CONFIDENTIAL");
    CHECK_EQ(back.page_.watermarks[0].font_size, 56.0);
    CHECK_EQ(back.page_.watermarks[0].mark_color.r, 200);
    CHECK_EQ(back.page_.watermarks[0].mark_color.g, 10);
    CHECK_EQ(back.page_.watermarks[0].mark_color.b, 10);
    CHECK_EQ(back.page_.watermarks[0].angle, -30.0);
    CHECK_EQ(back.page_.watermarks[0].opacity, 25);
    CHECK(back.page_.watermarks[0].tile);

    // A watermark-free page round-trips with no watermarks at all.
    scheda::report_model plain = make_model();
    scheda::string plain_xml;
    CHECK(scheda::write_report_xml(plain, plain_xml));
    scheda::report_model plain_back;
    CHECK(scheda::read_report_xml(plain_xml, plain_back, error));
    CHECK(plain_back.page_.watermarks.empty());
    return suite_summary("test_watermark_xml_roundtrip");
}

int test_watermark_multi_and_image()
{
    // Two text marks (one tiled, one pinned bottom-right with an offset)
    // plus an image mark top-left. Round-trips through XML and lays out in
    // the same order: texts first, then the image.
    scheda::report_model model = make_model();
    scheda::watermark tiled;
    tiled.text = "DRAFT";
    tiled.tile = true;
    tiled.opacity = 15;
    model.page_.watermarks.push_back(tiled);
    scheda::watermark corner;
    corner.text = "Page 1";
    corner.align = scheda::watermark_align::bottom_right;
    corner.offset_x = -8.0;
    corner.offset_y = -4.0;
    corner.angle = 0.0;
    model.page_.watermarks.push_back(corner);
    scheda::watermark logo;
    logo.image = "logo.png";
    logo.align = scheda::watermark_align::top_left;
    logo.width = 60.0;
    logo.height = 24.0;
    logo.opacity = 40;
    model.page_.watermarks.push_back(logo);

    scheda::string xml;
    CHECK(scheda::write_report_xml(model, xml));
    CHECK(xml.find("tile=\"true\"") != scheda::string::npos);
    CHECK(xml.find("align=\"BottomRight\"") != scheda::string::npos);
    CHECK(xml.find("image=\"logo.png\"") != scheda::string::npos);
    CHECK(xml.find("align=\"TopLeft\"") != scheda::string::npos);

    scheda::report_model back;
    scheda::string error;
    CHECK(scheda::read_report_xml(xml, back, error));
    CHECK_EQ(back.page_.watermarks.size(), 3u);
    CHECK_STR(back.page_.watermarks[0].text, "DRAFT");
    CHECK(back.page_.watermarks[0].tile);
    CHECK_STR(back.page_.watermarks[1].text, "Page 1");
    CHECK(back.page_.watermarks[1].align == scheda::watermark_align::bottom_right);
    CHECK_EQ(back.page_.watermarks[1].offset_x, -8.0);
    CHECK_EQ(back.page_.watermarks[1].offset_y, -4.0);
    CHECK_STR(back.page_.watermarks[2].image, "logo.png");
    CHECK(back.page_.watermarks[2].align == scheda::watermark_align::top_left);
    CHECK_EQ(back.page_.watermarks[2].width, 60.0);
    CHECK_EQ(back.page_.watermarks[2].height, 24.0);
    CHECK_EQ(back.page_.watermarks[2].opacity, 40);

    auto h = std::make_unique<scheda::band>();
    h->type = scheda::band_type::page_header;
    h->geometry.h = 30.0;
    back.page_.bands.push_back(std::move(h));

    scheda::layout_result result;
    CHECK(scheda::layout_report_multi(back, {}, nullptr, nullptr, result,
                                      error));
    CHECK_EQ(result.pages.size(), 1u);
    CHECK_EQ(result.pages[0].images.size(), 1u);
    CHECK_STR(result.pages[0].images[0].source, "logo.png");
    CHECK_EQ(result.pages[0].images[0].style.opacity, 40);
    // Content area: 360x460 at (20,20). Top-left logo centre = (20,20) +
    // (30,12); its box starts at (20-30+0, 20-12+0) = (-10, 8)?? No: the
    // centre sits ON the corner anchor, so the box starts at (20-30, 20-12)
    // = (-10, 8). The box is intentionally allowed to stick out of the
    // content area (an offset can push it anywhere).
    CHECK_EQ(result.pages[0].images[0].box.x, -10.0);
    CHECK_EQ(result.pages[0].images[0].box.y, 8.0);
    CHECK_EQ(result.pages[0].images[0].box.w, 60.0);
    CHECK_EQ(result.pages[0].images[0].box.h, 24.0);
    // Tiled texts come first (placed behind the pinned mark): every entry
    // is a watermark text, then the band content follows.
    CHECK(result.pages[0].texts.size() >= 2u);
    CHECK_STR(result.pages[0].texts[0].text, "DRAFT");
    bool saw_corner = false;
    for (const scheda::placed_text &pt : result.pages[0].texts)
    {
        if (pt.text == "Page 1")
        {
            saw_corner = true;
            CHECK_EQ(pt.angle, 0.0);
            // Centre of the mark: bottom-right corner minus (8,4) plus the
            // half-size shift left/up by the box centre.
            CHECK_EQ(pt.box.x + pt.box.w / 2.0, 380.0 - 8.0);
            CHECK_EQ(pt.box.y + pt.box.h / 2.0, 480.0 - 4.0);
        }
    }
    CHECK(saw_corner);
    return suite_summary("test_watermark_multi_and_image");
}

int test_watermark_legacy_attrs()
{
    // Old-style watermarkText="..." page attributes still read as the
    // first watermark entry.
    const char *legacy_xml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<Report>\n"
        "  <Page width=\"595\" height=\"842\" watermarkText=\"OLD\""
        " watermarkFontSize=\"60\" watermarkAngle=\"-45\""
        " watermarkOpacity=\"20\" watermarkTile=\"true\">\n"
        "  </Page>\n"
        "</Report>\n";
    scheda::report_model m;
    scheda::string error;
    CHECK(scheda::read_report_xml(legacy_xml, m, error));
    CHECK_EQ(m.page_.watermarks.size(), 1u);
    CHECK_STR(m.page_.watermarks[0].text, "OLD");
    CHECK_EQ(m.page_.watermarks[0].font_size, 60.0);
    CHECK_EQ(m.page_.watermarks[0].angle, -45.0);
    CHECK_EQ(m.page_.watermarks[0].opacity, 20);
    CHECK(m.page_.watermarks[0].tile);
    // Writing the model back produces the new <Watermark> element form.
    scheda::string xml;
    CHECK(scheda::write_report_xml(m, xml));
    CHECK(xml.find("<Watermark text=\"OLD\"") != scheda::string::npos);
    CHECK(xml.find("watermarkText") == scheda::string::npos);
    return suite_summary("test_watermark_legacy_attrs");
}

int test_watermark_layout()
{
    scheda::report_model model = make_model();
    scheda::watermark wm;
    wm.text = "DRAFT";
    model.page_.watermarks.push_back(wm);

    auto h = std::make_unique<scheda::band>();
    h->type = scheda::band_type::page_header;
    h->geometry.h = 30.0;
    model.page_.bands.push_back(std::move(h));

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report_multi(model, {}, nullptr, nullptr, result,
                                      error));
    CHECK_EQ(result.pages.size(), 1u);
    CHECK(result.pages[0].texts.size() >= 1u);
    // The watermark is placed behind everything (texts[0]).
    CHECK_STR(result.pages[0].texts[0].text, "DRAFT");
    CHECK_EQ(result.pages[0].texts[0].style.opacity, 30);
    CHECK_EQ(result.pages[0].texts[0].angle, -40.0);
    // Centred mark: the box centre sits on the content-area centre.
    CHECK_EQ(result.pages[0].texts[0].box.x +
                 result.pages[0].texts[0].box.w / 2.0,
             200.0);
    CHECK_EQ(result.pages[0].texts[0].box.y +
                 result.pages[0].texts[0].box.h / 2.0,
             250.0);
    return suite_summary("test_watermark_layout");
}

int test_watermark_tile_layout()
{
    // A4 page: 555x802pt content area with 20pt margins.
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 20;
    model.page_.margin_top = model.page_.margin_bottom = 20;
    scheda::watermark wm;
    wm.text = "DRAFT";
    wm.font_size = 48.0;
    wm.tile = true;
    model.page_.watermarks.push_back(wm);

    auto h = std::make_unique<scheda::band>();
    h->type = scheda::band_type::page_header;
    h->geometry.h = 30.0;
    model.page_.bands.push_back(std::move(h));

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report_multi(model, {}, nullptr, nullptr, result,
                                      error));
    CHECK_EQ(result.pages.size(), 1u);
    // Tiled mode repeats the mark over the whole content area:
    // cell ~= max(48*0.62*5*1.25, 60) x (48*2.0) = 186x96 -> ~2x8 marks.
    CHECK(result.pages[0].texts.size() > 10u);
    for (const scheda::placed_text &pt : result.pages[0].texts)
    {
        CHECK_STR(pt.text, "DRAFT");
        CHECK_EQ(pt.angle, -40.0);
        CHECK_EQ(pt.style.opacity, 30);
    }
    // Marks must not spill outside the content area (margins 20pt).
    for (const scheda::placed_text &pt : result.pages[0].texts)
    {
        CHECK(pt.box.x >= 20.0 - 0.01);
        CHECK(pt.box.y >= 20.0 - 0.01);
        CHECK(pt.box.x + pt.box.w <= 595.0 - 20.0 + 0.01);
        CHECK(pt.box.y + pt.box.h <= 842.0 - 20.0 + 0.01);
    }

    // The same model without tile keeps the single centred mark.
    scheda::report_model single;
    single.page_.page_size = scheda::size{595, 842};
    single.page_.margin_left = single.page_.margin_right = 20;
    single.page_.margin_top = single.page_.margin_bottom = 20;
    scheda::watermark swm;
    swm.text = "DRAFT";
    swm.font_size = 48.0;
    single.page_.watermarks.push_back(swm);
    auto h2 = std::make_unique<scheda::band>();
    h2->type = scheda::band_type::page_header;
    h2->geometry.h = 30.0;
    single.page_.bands.push_back(std::move(h2));
    scheda::layout_result single_result;
    CHECK(scheda::layout_report_multi(single, {}, nullptr, nullptr,
                                      single_result, error));
    CHECK_EQ(single_result.pages[0].texts.size(), 1u);
    return suite_summary("test_watermark_tile_layout");
}

int test_running_total()
{
    scheda::report_model model = make_model();
    model.page_.page_size = scheda::size{400, 900};

    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->datasource = "rows";
    data->geometry.h = 24.0;

    auto sum = std::make_unique<scheda::text_item>();
    sum->geometry = scheda::rect{0, 0, 120, 24};
    sum->content = "$R{sum(amount)}";
    data->items.push_back(std::move(sum));

    auto cnt = std::make_unique<scheda::text_item>();
    cnt->geometry = scheda::rect{130, 0, 80, 24};
    cnt->content = "$R{count()}";
    data->items.push_back(std::move(cnt));

    auto avg = std::make_unique<scheda::text_item>();
    avg->geometry = scheda::rect{220, 0, 120, 24};
    avg->content = "$R{avg(amount)}";
    data->items.push_back(std::move(avg));

    model.page_.bands.push_back(std::move(data));

    rows_stub rows;
    rows.data = {{{"amount", "10"}}, {{"amount", "20"}}, {{"amount", "30"}}};
    std::map<scheda::string, scheda::row_source *> sources;
    sources["rows"] = &rows;

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report_multi(model, sources, nullptr, nullptr,
                                      result, error));
    CHECK_EQ(result.pages.size(), 1u);
    CHECK_EQ(result.pages[0].texts.size(), 9u); // 3 rows x 3 items

    // Row 1: sum=10, count=1, avg=10.
    CHECK_STR(result.pages[0].texts[0].text, "10");
    CHECK_STR(result.pages[0].texts[1].text, "1");
    CHECK_STR(result.pages[0].texts[2].text, "10");
    // Row 2: sum=30, count=2, avg=15.
    CHECK_STR(result.pages[0].texts[3].text, "30");
    CHECK_STR(result.pages[0].texts[4].text, "2");
    CHECK_STR(result.pages[0].texts[5].text, "15");
    // Row 3: sum=60, count=3, avg=20.
    CHECK_STR(result.pages[0].texts[6].text, "60");
    CHECK_STR(result.pages[0].texts[7].text, "3");
    CHECK_STR(result.pages[0].texts[8].text, "20");
    return suite_summary("test_running_total");
}

int test_highlight()
{
    scheda::report_model model = make_model();

    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->datasource = "rows";
    data->geometry.h = 24.0;

    auto amount = std::make_unique<scheda::text_item>();
    amount->geometry = scheda::rect{0, 0, 200, 24};
    amount->content = "$D{amount}";
    // First matching rule wins: negative amounts go red/bold, large amounts
    // go green, everything else keeps the design.
    amount->highlight =
        "[{\"when\":\"$D{amount} < 0\",\"foreground\":\"#C0392B\","
        "\"bold\":true,\"background\":\"#FADBD8\"},"
        "{\"when\":\"$D{amount} > 20\",\"foreground\":\"#1E8449\","
        "\"italic\":true}]";
    data->items.push_back(std::move(amount));

    model.page_.bands.push_back(std::move(data));

    rows_stub rows;
    rows.data = {{{"amount", "-5"}}, {{"amount", "7"}}, {{"amount", "50"}}};
    std::map<scheda::string, scheda::row_source *> sources;
    sources["rows"] = &rows;

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report_multi(model, sources, nullptr, nullptr,
                                      result, error));
    CHECK_EQ(result.pages.size(), 1u);
    CHECK_EQ(result.pages[0].texts.size(), 3u);

    // Row -5: first rule matches -> red, bold, opaque background.
    CHECK_EQ(result.pages[0].texts[0].foreground.r, 192);
    CHECK_EQ(result.pages[0].texts[0].foreground.g, 57);
    CHECK_EQ(result.pages[0].texts[0].foreground.b, 43);
    CHECK(result.pages[0].texts[0].typeface.bold);
    CHECK(!result.pages[0].texts[0].typeface.italic);
    CHECK_EQ(result.pages[0].texts[0].style.background_mode, 1);
    CHECK_EQ(result.pages[0].texts[0].style.background_color.r, 250);

    // Row 7: no rule matches -> design defaults.
    CHECK_EQ(result.pages[0].texts[1].foreground.r, 0);
    CHECK(!result.pages[0].texts[1].typeface.bold);
    CHECK_EQ(result.pages[0].texts[1].style.background_mode, 0);

    // Row 50: second rule matches -> green, italic, no bold.
    CHECK_EQ(result.pages[0].texts[2].foreground.r, 30);
    CHECK_EQ(result.pages[0].texts[2].foreground.g, 132);
    CHECK_EQ(result.pages[0].texts[2].foreground.b, 73);
    CHECK(!result.pages[0].texts[2].typeface.bold);
    CHECK(result.pages[0].texts[2].typeface.italic);

    // The highlight spec survives an XML round-trip.
    scheda::string xml;
    CHECK(scheda::write_report_xml(model, xml));
    CHECK(xml.find("highlight=") != scheda::string::npos);
    scheda::report_model back;
    CHECK(scheda::read_report_xml(xml, back, error));
    CHECK(!back.page_.bands[0]->items[0]->highlight.empty());
    return suite_summary("test_highlight");
}

/// Text rotation (Crystal Reports TextRotation style): the angle survives
/// the XML round-trip, reaches the placed text, and every export backend
/// rotates around the item box centre.
int test_rotation()
{
    scheda::report_model model = make_model();

    auto h = std::make_unique<scheda::band>();
    h->type = scheda::band_type::page_header;
    h->geometry.h = 40.0;

    auto t = std::make_unique<scheda::text_item>();
    t->geometry = scheda::rect{0, 0, 160, 30};
    t->content = "WATERMARK";
    t->angle = 45.0;
    h->items.push_back(std::move(t));
    model.page_.bands.push_back(std::move(h));

    // XML round-trip preserves the angle attribute.
    scheda::string xml;
    CHECK(scheda::write_report_xml(model, xml));
    CHECK(xml.find("angle=\"45\"") != scheda::string::npos);
    scheda::report_model back;
    scheda::string error;
    CHECK(scheda::read_report_xml(xml, back, error));
    const auto *back_t = dynamic_cast<const scheda::text_item *>(
        back.page_.bands[0]->items[0].get());
    CHECK(back_t != nullptr);
    CHECK_EQ(back_t->angle, 45.0);

    // Layout propagates the angle to the placed text.
    scheda::layout_result result;
    CHECK(scheda::layout_report_multi(model, {}, nullptr, nullptr, result,
                                      error));
    CHECK_EQ(result.pages.size(), 1u);
    CHECK_EQ(result.pages[0].texts.size(), 1u);
    const scheda::placed_text &pt = result.pages[0].texts[0];
    CHECK_EQ(pt.angle, 45.0);
    // Box: page margin 20pt + band offset; the rotation centre must be the
    // box centre for the visual frame to stay put.
    const double cx = pt.box.x + pt.box.w / 2.0;
    const double cy = pt.box.y + pt.box.h / 2.0;

    // SVG: rotate(45 cx cy) around the box centre.
    scheda::string svg = scheda::render_svg(result.pages[0]);
    std::ostringstream want;
    want << "rotate(45 " << cx << " " << cy << ")";
    CHECK(svg.find(want.str()) != scheda::string::npos);

    // HTML preview: CSS rotate() (transform-origin defaults to the centre).
    scheda::string html = scheda::render_preview_html(result);
    CHECK(html.find("transform:rotate(45deg)") != scheda::string::npos);
    return suite_summary("test_rotation");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_watermark_xml_roundtrip();
    fails += test_watermark_multi_and_image();
    fails += test_watermark_legacy_attrs();
    fails += test_watermark_layout();
    fails += test_watermark_tile_layout();
    fails += test_running_total();
    fails += test_highlight();
    fails += test_rotation();
    std::printf("test_features: %s\n", fails == 0 ? "ok" : "failed");
    return fails;
}
