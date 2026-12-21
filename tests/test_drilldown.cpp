//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_drilldown.cpp
/// \brief       Tests for drill-down navigation (plan E): an item's drill
///              JSON resolves at layout time into a `report=…&k=v…` query
///              with $D{} params substituted and URL-encoded; the HTML
///              backend renders it as a viewer navigation link (bare `?`
///              query, no new tab). SVG/PDF/PNG have no interaction and
///              ignore the drill. Drill wins over the plain hyperlink.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-15
//********************************************************************
#include "test_framework.hpp"

#include "backends/html_backend.hpp"
#include "backends/pdf_backend.hpp"
#include "backends/svg_backend.hpp"
#include "layout/layout.hpp"
#include "model/report.hpp"
#include "xml/report_xml.hpp"

#include <memory>
#include <string>
#include <vector>

namespace {

/// In-memory row source over a small table.
class rows_source : public scheda::row_source
{
public:
    void add(std::initializer_list<std::pair<const char *, const char *>> row)
    {
        scheda::variables_map m;
        for (const auto &kv : row)
            m[kv.first] = kv.second;
        rows_.push_back(std::move(m));
    }

    bool next() override
    {
        if (index_ + 1 < static_cast<int>(rows_.size()))
        {
            ++index_;
            return true;
        }
        return false;
    }

    scheda::string value(const scheda::string &column) const override
    {
        const auto it = rows_[index_].find(column);
        return it != rows_[index_].end() ? it->second : scheda::string();
    }

private:
    std::vector<scheda::variables_map> rows_;
    int index_ = -1;
};

std::unique_ptr<scheda::band> make_data_band()
{
    auto b = std::make_unique<scheda::band>();
    b->type = scheda::band_type::data;
    b->datasource = "rows";
    b->geometry.h = 40.0;
    return b;
}

/// A Text drill resolves the report and its $D{} params into the query
/// carried by the placed primitive (values URL-encoded).
int test_drill_text_resolution()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto data = make_data_band();
    auto txt = std::make_unique<scheda::text_item>();
    txt->geometry = scheda::rect{0, 0, 150, 20};
    txt->content = "order";
    txt->drill =
        "{\"report\": \"detail.xml\", \"params\": {\"order\": \"$D{id}\", "
        "\"label\": \"$D{name}\"}}";
    data->items.push_back(std::move(txt));
    model.page_.bands.push_back(std::move(data));

    rows_source rows;
    rows.add({{"id", "A-7"}, {"name", "Al&Co"}});

    scheda::layout_result out;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, out, error));
    CHECK_EQ(out.pages.size(), 1u);
    bool saw = false;
    for (const scheda::placed_text &t : out.pages[0].texts)
    {
        if (t.text != "order")
            continue;
        saw = true;
        // `&` and specials are URL-encoded before the backend HTML-escapes;
        // params iterate in JSON key order (the parser uses a sorted map).
        CHECK_STR(t.drill, "report=detail.xml&label=Al%26Co&order=A-7");
    }
    CHECK(saw);
    return suite_summary("test_drill_text_resolution");
}

/// A TableItem drill turns every data cell into a link carrying that
/// cell's row; header and summary cells stay plain.
int test_drill_table_cells()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto data = make_data_band();
    data->geometry.h = 60.0;
    auto table = std::make_unique<scheda::table_item>();
    table->geometry = scheda::rect{0, 0, 300, 60};
    table->row_height = 20.0;
    table->drill = "{\"report\": \"detail.xml\", \"params\": {\"order\": "
                   "\"$D{id}\"}}";
    scheda::table_column col;
    col.header = "Order";
    col.value = "$D{id}";
    col.width = 150.0;
    table->columns.push_back(col);
    data->items.push_back(std::move(table));
    model.page_.bands.push_back(std::move(data));

    rows_source rows;
    rows.add({{"id", "A-1"}});
    rows.add({{"id", "B-2"}});

    scheda::layout_result out;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, out, error));

    // Two data rows, each a band with a table: header cell (no drill) +
    // one data cell (drill with that row's id).
    std::vector<scheda::string> drills;
    for (const scheda::rendered_page &page : out.pages)
    {
        for (const scheda::placed_text &t : page.texts)
        {
            if (!t.drill.empty())
                drills.push_back(t.drill);
        }
    }
    CHECK_EQ(drills.size(), 2u);
    CHECK_STR(drills[0], "report=detail.xml&order=A-1");
    CHECK_STR(drills[1], "report=detail.xml&order=B-2");
    return suite_summary("test_drill_table_cells");
}

/// Shape and Chart items carry the drill on their placed primitives too.
int test_drill_shape_chart()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto header = std::make_unique<scheda::band>();
    header->type = scheda::band_type::report_header;
    header->geometry.h = 60.0;

    auto shape = std::make_unique<scheda::shape_item>();
    shape->geometry = scheda::rect{0, 0, 60, 60};
    shape->shape = scheda::shape_type::rectangle;
    shape->drill = "{\"report\": \"shapes.xml\"}";
    header->items.push_back(std::move(shape));

    auto chart = std::make_unique<scheda::chart_item>();
    chart->geometry = scheda::rect{70, 0, 200, 60};
    chart->category = "$D{cat}";
    chart->value = "$D{val}";
    chart->drill = "{\"report\": \"chart.xml\", \"params\": {\"c\": "
                   "\"$D{cat}\"}}";
    header->items.push_back(std::move(chart));
    model.page_.bands.push_back(std::move(header));

    scheda::layout_result out;
    scheda::string error;
    CHECK(scheda::layout_report(model, nullptr, nullptr, out, error));
    CHECK_EQ(out.pages.size(), 1u);

    CHECK_EQ(out.pages[0].shapes.size(), 1u);
    CHECK_STR(out.pages[0].shapes[0].drill, "report=shapes.xml");

    bool saw_chart = false;
    for (const scheda::placed_chart &pc : out.pages[0].charts)
    {
        saw_chart = true;
        // No rows: the $D{} param substitutes to the empty string.
        CHECK_STR(pc.drill, "report=chart.xml&c=");
    }
    CHECK(saw_chart);
    return suite_summary("test_drill_shape_chart");
}

/// Empty, malformed or report-less drill JSON disables the drill.
int test_drill_invalid()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto data = make_data_band();
    for (const char *spec : {"",
                             "not json",
                             "{\"params\": {\"x\": \"1\"}}",
                             "{\"report\": \"\"}"})
    {
        auto txt = std::make_unique<scheda::text_item>();
        txt->geometry = scheda::rect{0, 0, 150, 20};
        txt->content = "x";
        txt->drill = spec;
        data->items.push_back(std::move(txt));
    }
    model.page_.bands.push_back(std::move(data));

    rows_source rows;
    rows.add({{"id", "A-1"}});

    scheda::layout_result out;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, out, error));
    for (const scheda::placed_text &t : out.pages[0].texts)
        CHECK(t.drill.empty());
    return suite_summary("test_drill_invalid");
}

/// HTML: a drilled text renders as a navigation link with a bare query
/// (no new tab); when both link and drill are set the drill wins. A
/// drilled shape becomes one big anchor.
int test_html_drill()
{
    scheda::rendered_page page;
    page.page_size = scheda::size{595.0, 842.0};

    scheda::placed_text drilled;
    drilled.text = "Drill me";
    drilled.plain = "Drill me";
    drilled.box = scheda::rect{10.0, 10.0, 120.0, 20.0};
    drilled.drill = "report=detail.xml&order=A-7";
    drilled.link = "https://example.com/"; // drill takes precedence
    page.texts.push_back(drilled);

    scheda::placed_text linked;
    linked.text = "Link me";
    linked.plain = "Link me";
    linked.box = scheda::rect{10.0, 35.0, 120.0, 20.0};
    linked.link = "https://example.com/";
    page.texts.push_back(linked);

    scheda::placed_shape shape;
    shape.box = scheda::rect{10.0, 60.0, 60.0, 60.0};
    shape.shape = scheda::shape_type::rectangle;
    shape.drill = "report=shapes.xml";
    page.shapes.push_back(shape);

    scheda::layout_result result;
    result.pages.push_back(page);
    const scheda::string html = scheda::render_html(result);

    // HTML attribute escaping turns & into &amp;.
    CHECK(has(html, "<a href=\"?report=detail.xml&amp;order=A-7\">"));
    CHECK(has(html, "<a href=\"?report=shapes.xml\""));
    // The plain link still opens a new tab.
    CHECK(has(html, "<a href=\"https://example.com/\" target=\"_blank\">"));
    // Exactly three anchors: drilled text, drilled shape, linked text.
    CHECK_EQ(count_occurrences(html, "<a href"), 3);
    return suite_summary("test_html_drill");
}

/// SVG/PDF have no drill interaction: the drill never becomes a link.
int test_svg_pdf_ignore_drill()
{
    scheda::rendered_page page;
    page.page_size = scheda::size{595.0, 842.0};

    scheda::placed_text drilled;
    drilled.text = "Drill me";
    drilled.plain = "Drill me";
    drilled.box = scheda::rect{10.0, 10.0, 120.0, 20.0};
    drilled.drill = "report=detail.xml&order=A-7";
    page.texts.push_back(drilled);

    const scheda::string svg = scheda::render_svg(page);
    CHECK(!has(svg, "report="));
    CHECK_EQ(count_occurrences(svg, "<a xlink:href"), 0);

    scheda::layout_result result;
    result.pages.push_back(page);
    const scheda::string pdf = scheda::render_pdf(result, "");
    CHECK(!has(pdf, "/Subtype /Link"));
    return suite_summary("test_svg_pdf_ignore_drill");
}

/// The drill attribute survives the native XML write/read cycle.
int test_xml_roundtrip_drill()
{
    scheda::report_model model;
    auto band = std::make_unique<scheda::band>();
    band->type = scheda::band_type::report_header;
    band->geometry.h = 30.0;
    auto txt = std::make_unique<scheda::text_item>();
    txt->geometry = scheda::rect{0, 0, 150, 20};
    txt->content = "click";
    txt->drill = "{\"report\": \"detail.xml\"}";
    band->items.push_back(std::move(txt));
    model.page_.bands.push_back(std::move(band));

    scheda::string xml;
    CHECK(scheda::write_report_xml(model, xml));
    // The JSON quotes are XML-escaped inside the attribute.
    CHECK(has(xml, "drill=\"{&quot;report&quot;: &quot;detail.xml&quot;}\""));

    scheda::report_model again;
    scheda::string error;
    CHECK(scheda::read_report_xml(xml, again, error));
    bool saw = false;
    for (const auto &b : again.page_.bands)
    {
        for (const auto &it : b->items)
        {
            if (const auto *t =
                    dynamic_cast<const scheda::text_item *>(it.get()))
            {
                saw = true;
                CHECK_STR(t->drill, "{\"report\": \"detail.xml\"}");
            }
        }
    }
    CHECK(saw);
    return suite_summary("test_xml_roundtrip_drill");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_drill_text_resolution();
    fails += test_drill_table_cells();
    fails += test_drill_shape_chart();
    fails += test_drill_invalid();
    fails += test_html_drill();
    fails += test_svg_pdf_ignore_drill();
    fails += test_xml_roundtrip_drill();
    printf("test_drilldown: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
