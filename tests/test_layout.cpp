//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_layout.cpp
/// \brief       Layout engine unit tests.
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

#include "layout/layout.hpp"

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

std::unique_ptr<scheda::band> make_data_band()
{
    auto b = std::make_unique<scheda::band>();
    b->type = scheda::band_type::data;
    b->geometry.h = 30.0;
    b->datasource = "rows";

    auto t = std::make_unique<scheda::text_item>();
    t->geometry = scheda::rect{0, 0, 300, 30};
    t->content = "$D{name}";
    t->typeface.size_pt = 10;
    b->items.push_back(std::move(t));
    return b;
}

int test_layout_data_band()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    model.page_.bands.push_back(make_data_band());

    rows_stub rows;
    rows.data = {{{"name", "Alice"}}, {{"name", "Bob"}}, {{"name", "Carol"}}};

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, result, error));
    CHECK_EQ(result.pages.size(), 1u);
    CHECK_EQ(result.pages[0].texts.size(), 3u);
    CHECK_STR(result.pages[0].texts[0].text, "Alice");
    CHECK_STR(result.pages[0].texts[1].text, "Bob");
    CHECK_STR(result.pages[0].texts[2].text, "Carol");
    return suite_summary("test_layout_data_band");
}

int test_layout_missing_source()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;
    model.page_.bands.push_back(make_data_band());

    scheda::layout_result result;
    scheda::string error;
    CHECK(!scheda::layout_report(model, nullptr, nullptr, result, error));
    return suite_summary("test_layout_missing_source");
}

int test_layout_variables()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto b = std::make_unique<scheda::band>();
    b->type = scheda::band_type::report_header;
    b->geometry.h = 30.0;
    auto t = std::make_unique<scheda::text_item>();
    t->geometry = scheda::rect{0, 0, 300, 30};
    t->content = "$V{title}";
    b->items.push_back(std::move(t));
    model.page_.bands.push_back(std::move(b));

    scheda::variables_map vars;
    vars["title"] = "Hello World";

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, nullptr, &vars, result, error));
    CHECK_EQ(result.pages.size(), 1u);
    CHECK_EQ(result.pages[0].texts.size(), 1u);
    CHECK_STR(result.pages[0].texts[0].text, "Hello World");
    return suite_summary("test_layout_variables");
}

int test_layout_shapes_images()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto b = std::make_unique<scheda::band>();
    b->type = scheda::band_type::report_header;
    b->geometry.h = 60.0;

    auto s = std::make_unique<scheda::shape_item>();
    s->geometry = scheda::rect{0, 0, 515, 1};
    s->shape = scheda::shape_type::horizontal_line;
    b->items.push_back(std::move(s));

    auto im = std::make_unique<scheda::image_item>();
    im->geometry = scheda::rect{0, 4, 32, 32};
    im->source = "logo.png";
    b->items.push_back(std::move(im));

    model.page_.bands.push_back(std::move(b));

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, nullptr, nullptr, result, error));
    CHECK_EQ(result.pages.size(), 1u);
    CHECK_EQ(result.pages[0].shapes.size(), 1u);
    CHECK_EQ(result.pages[0].images.size(), 1u);
    CHECK_NEAR(result.pages[0].shapes[0].box.x, 40.0, 1e-9);
    CHECK_NEAR(result.pages[0].shapes[0].box.y, 40.0, 1e-9);
    CHECK_STR(result.pages[0].images[0].source, "logo.png");
    CHECK_NEAR(result.pages[0].images[0].box.x, 40.0, 1e-9);
    CHECK_NEAR(result.pages[0].images[0].box.y, 44.0, 1e-9);
    return suite_summary("test_layout_shapes_images");
}

int test_layout_grouping()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto make_band = [](scheda::band_type type) {
        auto b = std::make_unique<scheda::band>();
        b->type = type;
        b->geometry.h = 24.0;
        return b;
    };
    auto make_text = [](const char *content) {
        auto t = std::make_unique<scheda::text_item>();
        t->geometry = scheda::rect{0, 0, 300, 24};
        t->content = content;
        return t;
    };

    auto gh = make_band(scheda::band_type::group_header);
    gh->items.push_back(make_text("$V{groupKey}"));

    auto data = make_band(scheda::band_type::data);
    data->datasource = "items";
    data->group_key = "category";
    data->items.push_back(make_text("$D{name}"));

    auto gf = make_band(scheda::band_type::group_footer);
    gf->items.push_back(make_text("$V{sum(price)}"));
    gf->items.push_back(make_text("$V{count()}"));

    model.page_.bands.push_back(std::move(gh));
    model.page_.bands.push_back(std::move(data));
    model.page_.bands.push_back(std::move(gf));

    rows_stub rows;
    rows.data = {{{"category", "A"}, {"name", "a1"}, {"price", "10"}},
                 {{"category", "A"}, {"name", "a2"}, {"price", "20"}},
                 {{"category", "B"}, {"name", "b1"}, {"price", "5"}}};

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, result, error));
    CHECK_EQ(result.pages.size(), 1u);

    const auto &texts = result.pages[0].texts;
    CHECK_EQ(texts.size(), 9u);
    CHECK_STR(texts[0].text, "A");
    CHECK_STR(texts[1].text, "a1");
    CHECK_STR(texts[2].text, "a2");
    CHECK_STR(texts[3].text, "30");
    CHECK_STR(texts[4].text, "2");
    CHECK_STR(texts[5].text, "B");
    CHECK_STR(texts[6].text, "b1");
    CHECK_STR(texts[7].text, "5");
    CHECK_STR(texts[8].text, "1");
    return suite_summary("test_layout_grouping");
}

int test_layout_report_totals()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto make_band = [](scheda::band_type type) {
        auto b = std::make_unique<scheda::band>();
        b->type = type;
        b->geometry.h = 24.0;
        return b;
    };
    auto make_text = [](const char *content) {
        auto t = std::make_unique<scheda::text_item>();
        t->geometry = scheda::rect{0, 0, 300, 24};
        t->content = content;
        return t;
    };

    auto gh = make_band(scheda::band_type::group_header);
    gh->items.push_back(make_text("$V{groupKey}"));

    auto data = make_band(scheda::band_type::data);
    data->datasource = "items";
    data->group_key = "category";
    data->items.push_back(make_text("$D{name}"));

    auto gf = make_band(scheda::band_type::group_footer);
    gf->items.push_back(make_text("$V{sum(price)}"));

    auto rf = make_band(scheda::band_type::report_footer);
    rf->items.push_back(make_text("$V{sum(price)}"));
    rf->items.push_back(make_text("$V{count()}"));

    model.page_.bands.push_back(std::move(gh));
    model.page_.bands.push_back(std::move(data));
    model.page_.bands.push_back(std::move(gf));
    model.page_.bands.push_back(std::move(rf));

    rows_stub rows;
    rows.data = {{{"category", "A"}, {"name", "a1"}, {"price", "10"}},
                 {{"category", "A"}, {"name", "a2"}, {"price", "20"}},
                 {{"category", "B"}, {"name", "b1"}, {"price", "5"}}};

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, result, error));
    CHECK_EQ(result.pages.size(), 1u);

    const auto &texts = result.pages[0].texts;
    CHECK_EQ(texts.size(), 9u);
    CHECK_STR(texts[7].text, "35");
    CHECK_STR(texts[8].text, "3");
    return suite_summary("test_layout_report_totals");
}

int test_layout_zebra()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->datasource = "items";
    data->geometry.h = 24.0;
    data->zebra = true;
    data->zebra_color = scheda::color::rgb(238, 238, 238);
    auto t = std::make_unique<scheda::text_item>();
    t->geometry = scheda::rect{0, 0, 300, 24};
    t->content = "$D{name}";
    data->items.push_back(std::move(t));
    model.page_.bands.push_back(std::move(data));

    rows_stub rows;
    rows.data = {{{"name", "a"}}, {{"name", "b"}}, {{"name", "c"}}};

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, result, error));
    CHECK_EQ(result.pages.size(), 1u);

    const auto &texts = result.pages[0].texts;
    CHECK_EQ(texts.size(), 3u);
    CHECK_EQ(texts[0].style.background_mode, 0);
    CHECK_EQ(texts[1].style.background_mode, 0);
    CHECK_EQ(texts[2].style.background_mode, 0);

    // One full-width zebra rectangle behind the second data row (index 1).
    const auto &shapes = result.pages[0].shapes;
    CHECK_EQ(shapes.size(), 1u);
    CHECK_EQ(shapes[0].shape, scheda::shape_type::rectangle);
    CHECK(shapes[0].fill.solid);
    CHECK_EQ(shapes[0].fill.c.r, 238u);
    CHECK_EQ(shapes[0].fill.c.g, 238u);
    CHECK_EQ(shapes[0].fill.c.b, 238u);
    CHECK_NEAR(shapes[0].box.x, 40.0, 1e-9);
    CHECK_NEAR(shapes[0].box.y, 64.0, 1e-9);
    CHECK_NEAR(shapes[0].box.w, 515.0, 1e-9);
    CHECK_NEAR(shapes[0].box.h, 24.0, 1e-9);
    return suite_summary("test_layout_zebra");
}

int test_layout_border_collapse()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->datasource = "items";
    data->geometry.h = 24.0;

    auto cell = [](const char *content, double x) {
        auto t = std::make_unique<scheda::text_item>();
        t->geometry = scheda::rect{x, 0, 200, 24};
        t->content = content;
        t->borders = scheda::border_side::top | scheda::border_side::bottom |
                     scheda::border_side::left | scheda::border_side::right;
        return t;
    };
    data->items.push_back(cell("$D{name}", 0));
    data->items.push_back(cell("$D{phone}", 200));
    model.page_.bands.push_back(std::move(data));

    rows_stub rows;
    rows.data = {{{"name", "a"}, {"phone", "1"}},
                 {{"name", "b"}, {"phone", "2"}}};

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, result, error));
    CHECK_EQ(result.pages.size(), 1u);

    const auto &texts = result.pages[0].texts;
    CHECK_EQ(texts.size(), 4u);
    // top-left cell: left|top (right and bottom collapsed into neighbours)
    CHECK_EQ(texts[0].style.borders, 5);
    // top-right cell: left|top|right (bottom collapsed)
    CHECK_EQ(texts[1].style.borders, 13);
    // bottom-left cell: left|top|bottom (right collapsed)
    CHECK_EQ(texts[2].style.borders, 7);
    // bottom-right cell: all four sides kept
    CHECK_EQ(texts[3].style.borders, 15);
    return suite_summary("test_layout_border_collapse");
}

int test_layout_expression()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->datasource = "items";
    data->geometry.h = 24.0;
    auto t = std::make_unique<scheda::text_item>();
    t->geometry = scheda::rect{0, 0, 300, 24};
    t->content = "$E{if($D{price} >= $V{limit}, \"high\", \"low\")}";
    data->items.push_back(std::move(t));
    model.page_.bands.push_back(std::move(data));

    rows_stub rows;
    rows.data = {{{"price", "5"}}, {{"price", "15"}}};

    scheda::variables_map vars;
    vars["limit"] = "10";

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, &vars, result, error));
    CHECK_EQ(result.pages.size(), 1u);

    const auto &texts = result.pages[0].texts;
    CHECK_EQ(texts.size(), 2u);
    CHECK_STR(texts[0].text, "low");
    CHECK_STR(texts[1].text, "high");
    return suite_summary("test_layout_expression");
}

int test_layout_script_summary()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->datasource = "items";
    data->geometry.h = 24.0;
    auto name = std::make_unique<scheda::text_item>();
    name->geometry = scheda::rect{0, 0, 200, 24};
    name->content = "$D{name}";
    data->items.push_back(std::move(name));
    model.page_.bands.push_back(std::move(data));

    auto footer = std::make_unique<scheda::band>();
    footer->type = scheda::band_type::report_footer;
    footer->geometry.h = 24.0;
    auto total = std::make_unique<scheda::text_item>();
    total->geometry = scheda::rect{0, 0, 200, 24};
    total->content = "$S{sum(price)}";
    footer->items.push_back(std::move(total));
    model.page_.bands.push_back(std::move(footer));

    rows_stub rows;
    rows.data = {{{"name", "a"}, {"price", "10"}},
                 {{"name", "b"}, {"price", "30"}}};

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, result, error));
    CHECK_EQ(result.pages.size(), 1u);

    const auto &texts = result.pages[0].texts;
    CHECK_EQ(texts.size(), 3u);
    CHECK_STR(texts[2].text, "40");
    return suite_summary("test_layout_script_summary");
}

int test_layout_chart()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->datasource = "items";
    data->geometry.h = 24.0;
    model.page_.bands.push_back(std::move(data));

    auto footer = std::make_unique<scheda::band>();
    footer->type = scheda::band_type::report_footer;
    footer->geometry.h = 120.0;
    auto chart = std::make_unique<scheda::chart_item>();
    chart->geometry = scheda::rect{0, 0, 200, 120};
    chart->type = scheda::chart_type::bar;
    chart->category = "$D{cat}";
    chart->value = "$D{amount}";
    footer->items.push_back(std::move(chart));
    model.page_.bands.push_back(std::move(footer));

    rows_stub rows;
    rows.data = {{{"cat", "a"}, {"amount", "10"}},
                 {{"cat", "b"}, {"amount", "20"}},
                 {{"cat", "a"}, {"amount", "5"}}};

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, result, error));
    CHECK_EQ(result.pages.size(), 1u);

    const auto &charts = result.pages[0].charts;
    CHECK_EQ(charts.size(), 1u);
    CHECK_EQ(charts[0].categories.size(), 2u);
    CHECK_EQ(charts[0].series.size(), 1u);
    CHECK_STR(charts[0].categories[0], "a");
    CHECK_EQ(charts[0].series[0].values[0], 15.0);
    CHECK_STR(charts[0].categories[1], "b");
    CHECK_EQ(charts[0].series[0].values[1], 20.0);
    return suite_summary("test_layout_chart");
}

int test_layout_subdetail()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->datasource = "orders";
    data->geometry.h = 24.0;
    auto id = std::make_unique<scheda::text_item>();
    id->geometry = scheda::rect{0, 0, 200, 24};
    id->content = "$D{id}";
    data->items.push_back(std::move(id));
    model.page_.bands.push_back(std::move(data));

    auto sub = std::make_unique<scheda::band>();
    sub->type = scheda::band_type::sub_detail_band;
    sub->datasource = "items";
    sub->master_field = "id";
    sub->detail_field = "order_id";

    auto child = std::make_unique<scheda::band>();
    child->type = scheda::band_type::data;
    child->geometry.h = 20.0;
    auto sku = std::make_unique<scheda::text_item>();
    sku->geometry = scheda::rect{0, 0, 200, 20};
    sku->content = "$D{sku}";
    child->items.push_back(std::move(sku));
    sub->bands.push_back(std::move(child));
    model.page_.bands.push_back(std::move(sub));

    rows_stub orders;
    orders.data = {{{"id", "1"}}, {{"id", "2"}}};
    rows_stub items;
    items.data = {{{"order_id", "1"}, {"sku", "A"}},
                  {{"order_id", "2"}, {"sku", "B"}},
                  {{"order_id", "1"}, {"sku", "C"}}};

    std::map<scheda::string, scheda::row_source *> sources;
    sources["orders"] = &orders;
    sources["items"] = &items;

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report_multi(model, sources, nullptr, nullptr, result, error));
    CHECK_EQ(result.pages.size(), 1u);

    const auto &texts = result.pages[0].texts;
    CHECK_EQ(texts.size(), 5u);
    CHECK_STR(texts[0].text, "1");
    CHECK_STR(texts[1].text, "A");
    CHECK_STR(texts[2].text, "C");
    CHECK_STR(texts[3].text, "2");
    CHECK_STR(texts[4].text, "B");
    return suite_summary("test_layout_subdetail");
}

int test_layout_print_when()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->datasource = "items";
    data->geometry.h = 24.0;
    auto amount = std::make_unique<scheda::text_item>();
    amount->geometry = scheda::rect{0, 0, 200, 24};
    amount->content = "$D{amount}";
    amount->print_when = "$D{amount} > 100";
    data->items.push_back(std::move(amount));
    model.page_.bands.push_back(std::move(data));

    rows_stub rows;
    rows.data = {{{"amount", "50"}}, {{"amount", "200"}}, {{"amount", "150"}}};

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, result, error));
    CHECK_EQ(result.pages.size(), 1u);

    const auto &texts = result.pages[0].texts;
    CHECK_EQ(texts.size(), 2u);
    CHECK_STR(texts[0].text, "200");
    CHECK_STR(texts[1].text, "150");
    return suite_summary("test_layout_print_when");
}

int test_layout_html_item()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto b = std::make_unique<scheda::band>();
    b->type = scheda::band_type::report_header;
    b->geometry.h = 24.0;
    auto t = std::make_unique<scheda::text_item>();
    t->geometry = scheda::rect{0, 0, 300, 24};
    t->content = "<b>bold</b> and <i>italic</i>";
    t->allow_html = true;
    b->items.push_back(std::move(t));
    model.page_.bands.push_back(std::move(b));

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, nullptr, nullptr, result, error));
    CHECK_EQ(result.pages.size(), 1u);

    const auto &texts = result.pages[0].texts;
    CHECK_EQ(texts.size(), 1u);
    CHECK_STR(texts[0].text, "<b>bold</b> and <i>italic</i>");
    CHECK(texts[0].allow_html);
    return suite_summary("test_layout_html_item");
}

int test_layout_tearoff()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->datasource = "items";
    data->geometry.h = 24.0;
    auto name = std::make_unique<scheda::text_item>();
    name->geometry = scheda::rect{0, 0, 200, 24};
    name->content = "$D{name}";
    data->items.push_back(std::move(name));
    model.page_.bands.push_back(std::move(data));

    auto tear = std::make_unique<scheda::band>();
    tear->type = scheda::band_type::tear_off_band;
    tear->geometry.h = 20.0;
    auto marker = std::make_unique<scheda::text_item>();
    marker->geometry = scheda::rect{0, 0, 200, 20};
    marker->content = "TEAR HERE";
    tear->items.push_back(std::move(marker));
    model.page_.bands.push_back(std::move(tear));

    auto footer = std::make_unique<scheda::band>();
    footer->type = scheda::band_type::report_footer;
    footer->geometry.h = 24.0;
    auto total = std::make_unique<scheda::text_item>();
    total->geometry = scheda::rect{0, 0, 200, 24};
    total->content = "TOTAL";
    footer->items.push_back(std::move(total));
    model.page_.bands.push_back(std::move(footer));

    rows_stub rows;
    rows.data = {{{"name", "a"}}, {{"name", "b"}}, {{"name", "c"}}};

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, result, error));
    CHECK_EQ(result.pages.size(), 2u);

    // Page 1 holds the three data rows plus the tear-off band.
    const auto &p0 = result.pages[0].texts;
    CHECK_EQ(p0.size(), 4u);
    CHECK_STR(p0[0].text, "a");
    CHECK_STR(p0[1].text, "b");
    CHECK_STR(p0[2].text, "c");
    CHECK_STR(p0[3].text, "TEAR HERE");

    // Page 2 starts with the report footer.
    const auto &p1 = result.pages[1].texts;
    CHECK_EQ(p1.size(), 1u);
    CHECK_STR(p1[0].text, "TOTAL");
    CHECK_NEAR(p1[0].box.y, 40.0, 1e-9);
    return suite_summary("test_layout_tearoff");
}

int test_layout_barcode()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto b = std::make_unique<scheda::band>();
    b->type = scheda::band_type::report_header;
    b->geometry.h = 60.0;

    auto bc = std::make_unique<scheda::barcode_item>();
    bc->geometry = scheda::rect{0, 0, 200, 60};
    bc->value = "HELLO-123";
    bc->symbology = 20; // Zint BARCODE_CODE128
    bc->scale = 2.0;
    bc->show_text = false;
    bc->foreground = scheda::color::rgb(10, 20, 30);
    bc->border_width = 4;
    b->items.push_back(std::move(bc));

    model.page_.bands.push_back(std::move(b));

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, nullptr, nullptr, result, error));
    CHECK_EQ(result.pages.size(), 1u);

    const auto &barcodes = result.pages[0].barcodes;
    CHECK_EQ(barcodes.size(), 1u);
    CHECK_STR(barcodes[0].value, "HELLO-123");
    CHECK_EQ(barcodes[0].symbology, 20);
    CHECK_NEAR(barcodes[0].scale, 2.0, 1e-9);
    CHECK(!barcodes[0].show_text);
    CHECK_EQ(barcodes[0].foreground.r, 10u);
    CHECK_EQ(barcodes[0].foreground.g, 20u);
    CHECK_EQ(barcodes[0].foreground.b, 30u);
    CHECK_EQ(barcodes[0].border_width, 4);
    CHECK_NEAR(barcodes[0].box.x, 40.0, 1e-9);
    CHECK_NEAR(barcodes[0].box.y, 40.0, 1e-9);
    CHECK_NEAR(barcodes[0].box.w, 200.0, 1e-9);
    CHECK_NEAR(barcodes[0].box.h, 60.0, 1e-9);
    return suite_summary("test_layout_barcode");
}

int test_layout_system_variables()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto header = std::make_unique<scheda::band>();
    header->type = scheda::band_type::report_header;
    header->geometry.h = 24.0;
    auto stamp = std::make_unique<scheda::text_item>();
    stamp->geometry = scheda::rect{0, 0, 300, 24};
    stamp->content = "$V{date} $V{time}";
    header->items.push_back(std::move(stamp));
    model.page_.bands.push_back(std::move(header));

    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->datasource = "items";
    data->geometry.h = 24.0;
    auto name = std::make_unique<scheda::text_item>();
    name->geometry = scheda::rect{0, 0, 300, 24};
    name->content = "$D{name}";
    data->items.push_back(std::move(name));
    model.page_.bands.push_back(std::move(data));

    auto footer = std::make_unique<scheda::band>();
    footer->type = scheda::band_type::page_footer;
    footer->geometry.h = 20.0;
    auto pageno = std::make_unique<scheda::text_item>();
    pageno->geometry = scheda::rect{0, 0, 300, 20};
    pageno->content = "$V{page}/$V{pageCount}";
    footer->items.push_back(std::move(pageno));
    model.page_.bands.push_back(std::move(footer));

    rows_stub rows;
    for (int i = 0; i < 40; ++i)
        rows.data.push_back({{"name", std::to_string(i)}});

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, result, error));
    // The page footer reserves vertical space (body_bottom = 782), so
    // 762pt body / 24pt rows -> 29 rows on page 1, 11 on page 2.
    CHECK_EQ(result.pages.size(), 2u);

    // The page footer is laid out before the body flow, so its text is the
    // first one on every page.
    CHECK_STR(result.pages[0].texts[0].text, "1/2");
    CHECK_STR(result.pages[1].texts[0].text, "2/2");
    CHECK_EQ(result.pages[0].texts.size(), 31u);
    CHECK_EQ(result.pages[1].texts.size(), 12u);

    // $V{date} is YYYY-MM-DD, $V{time} is HH:MM:SS.
    const scheda::string &stamp_text = result.pages[0].texts[1].text;
    CHECK_EQ(stamp_text.size(), 19u);
    CHECK_STR(stamp_text.substr(4, 1), "-");
    CHECK_STR(stamp_text.substr(7, 1), "-");
    CHECK_STR(stamp_text.substr(10, 1), " ");
    CHECK_STR(stamp_text.substr(13, 1), ":");
    CHECK_STR(stamp_text.substr(16, 1), ":");
    return suite_summary("test_layout_system_variables");
}

int test_layout_format_mask()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->datasource = "items";
    data->geometry.h = 24.0;

    auto price = std::make_unique<scheda::text_item>();
    price->geometry = scheda::rect{0, 0, 200, 24};
    price->content = "$D{price}";
    price->format = "#,##0.00";
    data->items.push_back(std::move(price));

    auto percent = std::make_unique<scheda::text_item>();
    percent->geometry = scheda::rect{200, 0, 200, 24};
    percent->content = "$D{ratio}";
    percent->format = "0.0%";
    data->items.push_back(std::move(percent));

    model.page_.bands.push_back(std::move(data));

    rows_stub rows;
    rows.data = {{{"price", "1234.5"}, {"ratio", "0.25"}},
                 {{"price", "42"}, {"ratio", "1"}},
                 // |value|*100 overflows the long long range: the mask
                 // falls back to plain text but must keep the % marker.
                 {{"price", "1"}, {"ratio", "1e17"}}};

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, result, error));
    CHECK_EQ(result.pages.size(), 1u);

    const auto &texts = result.pages[0].texts;
    CHECK_EQ(texts.size(), 6u);
    CHECK_STR(texts[0].text, "1,234.50");
    CHECK_STR(texts[1].text, "25.0%");
    CHECK_STR(texts[2].text, "42.00");
    CHECK_STR(texts[3].text, "100.0%");
    CHECK_STR(texts[4].text, "1.00");
    // The percent mask scales the value by 100 first (0.25 -> "25.0%"), so
    // the overflow fallback prints the scaled value too, plus the marker.
    CHECK_STR(texts[5].text, "10000000000000000000.000000%");
    return suite_summary("test_layout_format_mask");
}

int test_layout_keep_together()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->datasource = "items";
    data->geometry.h = 100.0;
    data->keep_together = true;
    auto name = std::make_unique<scheda::text_item>();
    name->geometry = scheda::rect{0, 0, 200, 100};
    name->content = "$D{name}";
    data->items.push_back(std::move(name));
    model.page_.bands.push_back(std::move(data));

    rows_stub rows;
    for (int i = 0; i < 8; ++i)
        rows.data.push_back({{"name", std::to_string(i)}});

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, result, error));
    CHECK_EQ(result.pages.size(), 2u);

    // keepTogether holds a row and its successor on the same page: 762/100
    // would fit 7 single rows, but the pairwise check packs 6 on page 1 and
    // the remaining 2 on page 2.
    CHECK_EQ(result.pages[0].texts.size(), 6u);
    CHECK_EQ(result.pages[1].texts.size(), 2u);
    CHECK_STR(result.pages[0].texts[0].text, "0");
    CHECK_STR(result.pages[0].texts[5].text, "5");
    CHECK_STR(result.pages[1].texts[0].text, "6");
    CHECK_STR(result.pages[1].texts[1].text, "7");
    return suite_summary("test_layout_keep_together");
}

int test_layout_subdetail_header_footer()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->datasource = "orders";
    data->geometry.h = 24.0;
    auto id = std::make_unique<scheda::text_item>();
    id->geometry = scheda::rect{0, 0, 200, 24};
    id->content = "$D{id}";
    data->items.push_back(std::move(id));
    model.page_.bands.push_back(std::move(data));

    auto sub = std::make_unique<scheda::band>();
    sub->type = scheda::band_type::sub_detail_band;
    sub->datasource = "items";
    sub->master_field = "id";
    sub->detail_field = "order_id";

    auto child = std::make_unique<scheda::band>();
    child->type = scheda::band_type::data;
    child->geometry.h = 20.0;
    auto sku = std::make_unique<scheda::text_item>();
    sku->geometry = scheda::rect{0, 0, 200, 20};
    sku->content = "$D{sku}";
    child->items.push_back(std::move(sku));
    sub->bands.push_back(std::move(child));
    model.page_.bands.push_back(std::move(sub));

    auto sub_hdr = std::make_unique<scheda::band>();
    sub_hdr->type = scheda::band_type::sub_detail_header;
    sub_hdr->geometry.h = 16.0;
    auto hdr_txt = std::make_unique<scheda::text_item>();
    hdr_txt->geometry = scheda::rect{0, 0, 200, 16};
    hdr_txt->content = "items:";
    sub_hdr->items.push_back(std::move(hdr_txt));
    model.page_.bands.push_back(std::move(sub_hdr));

    auto sub_ftr = std::make_unique<scheda::band>();
    sub_ftr->type = scheda::band_type::sub_detail_footer;
    sub_ftr->geometry.h = 16.0;
    auto ftr_txt = std::make_unique<scheda::text_item>();
    ftr_txt->geometry = scheda::rect{0, 0, 200, 16};
    ftr_txt->content = "end";
    sub_ftr->items.push_back(std::move(ftr_txt));
    model.page_.bands.push_back(std::move(sub_ftr));

    rows_stub orders;
    orders.data = {{{"id", "1"}}, {{"id", "2"}}};
    rows_stub items;
    items.data = {{{"order_id", "1"}, {"sku", "A"}},
                  {{"order_id", "2"}, {"sku", "B"}},
                  {{"order_id", "1"}, {"sku", "C"}}};

    std::map<scheda::string, scheda::row_source *> sources;
    sources["orders"] = &orders;
    sources["items"] = &items;

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report_multi(model, sources, nullptr, nullptr, result, error));
    CHECK_EQ(result.pages.size(), 1u);

    // Each master row is followed by SubDetailHeader + child rows +
    // SubDetailFooter.
    const auto &texts = result.pages[0].texts;
    CHECK_EQ(texts.size(), 9u);
    CHECK_STR(texts[0].text, "1");
    CHECK_STR(texts[1].text, "items:");
    CHECK_STR(texts[2].text, "A");
    CHECK_STR(texts[3].text, "C");
    CHECK_STR(texts[4].text, "end");
    CHECK_STR(texts[5].text, "2");
    CHECK_STR(texts[6].text, "items:");
    CHECK_STR(texts[7].text, "B");
    CHECK_STR(texts[8].text, "end");
    return suite_summary("test_layout_subdetail_header_footer");
}

int test_layout_html_multiline()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto b = std::make_unique<scheda::band>();
    b->type = scheda::band_type::report_header;
    b->geometry.h = 60.0;
    auto t = std::make_unique<scheda::text_item>();
    t->geometry = scheda::rect{0, 0, 300, 60};
    t->content = "A<b>B</b><br/>C<br>D";
    t->allow_html = true;
    b->items.push_back(std::move(t));
    model.page_.bands.push_back(std::move(b));

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, nullptr, nullptr, result, error));
    CHECK_EQ(result.pages.size(), 1u);

    const auto &texts = result.pages[0].texts;
    CHECK_EQ(texts.size(), 1u);
    CHECK(texts[0].allow_html);
    // `plain` is the backend-safe rendering: tags dropped, `<br>` as newline.
    CHECK_STR(texts[0].plain, "AB\nC\nD");
    return suite_summary("test_layout_html_multiline");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_layout_data_band();
    fails += test_layout_missing_source();
    fails += test_layout_variables();
    fails += test_layout_shapes_images();
    fails += test_layout_grouping();
    fails += test_layout_report_totals();
    fails += test_layout_zebra();
    fails += test_layout_border_collapse();
    fails += test_layout_tearoff();
    fails += test_layout_html_item();
    fails += test_layout_print_when();
    fails += test_layout_barcode();
    fails += test_layout_chart();
    fails += test_layout_subdetail();
    fails += test_layout_expression();
    fails += test_layout_script_summary();
    fails += test_layout_system_variables();
    fails += test_layout_format_mask();
    fails += test_layout_keep_together();
    fails += test_layout_subdetail_header_footer();
    fails += test_layout_html_multiline();
    printf("test_layout: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
