//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_chart.cpp
/// \brief       Tests for the enhanced chart engine: multi-series
///              aggregation, stacked and horizontal bars, legend and label
///              switches in the SVG renderer.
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

#include "backends/chart_render.hpp"
#include "layout/layout.hpp"
#include "model/report.hpp"
#include "scheda.h"
#include "xml/report_xml.hpp"

#include <cstring>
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

/// Report with one ReportFooter chart over a Data band. Takes ownership
/// of the chart item.
scheda::report_model make_chart_report(std::unique_ptr<scheda::chart_item> chart)
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->datasource = "rows";
    data->geometry.h = 24.0;
    model.page_.bands.push_back(std::move(data));

    auto footer = std::make_unique<scheda::band>();
    footer->type = scheda::band_type::report_footer;
    footer->geometry.h = 160.0;
    footer->items.push_back(std::move(chart));
    model.page_.bands.push_back(std::move(footer));
    return model;
}

int test_chart_multi_series_aggregation()
{
    // Rows: category x series with repeated entries; the engine must group
    // by (category, series) and sum values, preserving first-seen order.
    auto chart = std::make_unique<scheda::chart_item>();
    chart->geometry = scheda::rect{0, 0, 300, 160};
    chart->type = scheda::chart_type::bar;
    chart->category = "$D{cat}";
    chart->series = "$D{region}";
    chart->value = "$D{amount}";
    chart->series_color = scheda::color::rgb(10, 20, 30);

    scheda::report_model model = make_chart_report(std::move(chart));

    rows_source rows;
    rows.add({{"cat", "a"}, {"region", "north"}, {"amount", "10"}});
    rows.add({{"cat", "b"}, {"region", "north"}, {"amount", "20"}});
    rows.add({{"cat", "a"}, {"region", "south"}, {"amount", "5"}});
    rows.add({{"cat", "a"}, {"region", "north"}, {"amount", "7"}});

    scheda::layout_result out;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, out, error));
    CHECK_EQ(out.pages[0].charts.size(), 1u);

    const scheda::placed_chart &c = out.pages[0].charts[0];
    CHECK_EQ(c.categories.size(), 2u);
    CHECK_STR(c.categories[0], "a");
    CHECK_STR(c.categories[1], "b");
    CHECK_EQ(c.series.size(), 2u);
    CHECK_STR(c.series[0].name, "north");
    CHECK_STR(c.series[1].name, "south");
    // First series keeps the item's seriesColor.
    CHECK_EQ(static_cast<int>(c.series[0].fill.r), 10);
    // The second series comes from the palette, not the item colour.
    CHECK(!(c.series[1].fill.r == 10 && c.series[1].fill.g == 20 &&
            c.series[1].fill.b == 30));
    CHECK_EQ(c.series[0].values[0], 17.0); // 10 + 7
    CHECK_EQ(c.series[0].values[1], 20.0);
    CHECK_EQ(c.series[1].values[0], 5.0);
    CHECK_EQ(c.series[1].values[1], 0.0); // south has no "b" row
    return suite_summary("test_chart_multi_series_aggregation");
}

/// Build a placed chart directly (bypassing layout) for renderer checks.
scheda::placed_chart sample_chart(scheda::chart_type type,
                                  std::size_t series_count)
{
    scheda::placed_chart c;
    c.box = scheda::rect{40, 40, 300, 160};
    c.title = "Sales";
    c.type = type;
    c.series_color = scheda::color::rgb(52, 152, 219);
    c.categories = {"a", "b", "c"};
    for (std::size_t si = 0; si < series_count; ++si)
    {
        scheda::chart_series s;
        s.name = si == 0 ? "first" : "second";
        s.fill = si == 0 ? scheda::color::rgb(52, 152, 219)
                         : scheda::color::rgb(231, 76, 60);
        s.values = {10.0 + si * 10.0, 20.0, 15.0};
        c.series.push_back(std::move(s));
    }
    return c;
}

int count_substr(const std::string &s, const char *needle)
{
    int n = 0;
    std::size_t pos = 0;
    while ((pos = s.find(needle, pos)) != std::string::npos)
    {
        ++n;
        pos += std::strlen(needle);
    }
    return n;
}

int test_chart_render_variants()
{
    // Stacked bars: one rect per (category, series).
    {
        scheda::placed_chart c = sample_chart(scheda::chart_type::stacked_bar, 2);
        scheda::string svg;
        scheda::render_chart_svg(c, svg);
        CHECK(count_substr(svg, "<rect") >= 6); // 2 series x 3 categories
        CHECK(svg.find("Sales") != scheda::string::npos);
    }
    // Horizontal bars: category labels rendered to the left; the first bar
    // of the first series has a width proportional to its value.
    {
        scheda::placed_chart c =
            sample_chart(scheda::chart_type::horizontal_bar, 1);
        scheda::string svg;
        scheda::render_chart_svg(c, svg);
        CHECK(svg.find("<rect") != scheda::string::npos);
        CHECK(svg.find(">a</text>") != scheda::string::npos ||
              svg.find(">b</text>") != scheda::string::npos);
    }
    // Multi-series bar: legend swatches (8x8 rects) and no per-bar labels.
    {
        scheda::placed_chart c = sample_chart(scheda::chart_type::bar, 2);
        scheda::string svg;
        scheda::render_chart_svg(c, svg);
        CHECK(svg.find("width=\"8\" height=\"8\"") != scheda::string::npos);
        CHECK(svg.find(">first</text>") != scheda::string::npos);
    }
    // showLegend=false removes the legend row; showLabels=false removes the
    // value labels of the single-series bar chart.
    {
        scheda::placed_chart c = sample_chart(scheda::chart_type::bar, 2);
        c.show_legend = false;
        scheda::string svg;
        scheda::render_chart_svg(c, svg);
        CHECK(svg.find("width=\"8\" height=\"8\"") == scheda::string::npos);
    }
    {
        // The Y-axis always renders a "10" tick (mid of 0..20), so count
        // occurrences: with value labels there are two, without only the
        // tick remains.
        scheda::placed_chart c = sample_chart(scheda::chart_type::bar, 1);
        c.show_labels = true;
        scheda::string svg;
        scheda::render_chart_svg(c, svg);
        CHECK(count_substr(svg, ">10</text>") == 2);

        scheda::placed_chart d = sample_chart(scheda::chart_type::bar, 1);
        d.show_labels = false;
        scheda::string svg2;
        scheda::render_chart_svg(d, svg2);
        CHECK(count_substr(svg2, ">10</text>") == 1);
    }
    return suite_summary("test_chart_render_variants");
}

int test_chart_multi_series_line()
{
    // Multi-series line chart: one polyline per series.
    auto chart = std::make_unique<scheda::chart_item>();
    chart->geometry = scheda::rect{0, 0, 300, 160};
    chart->type = scheda::chart_type::line;
    chart->category = "$D{cat}";
    chart->series = "$D{region}";
    chart->value = "$D{amount}";

    scheda::report_model model = make_chart_report(std::move(chart));
    rows_source rows;
    rows.add({{"cat", "a"}, {"region", "north"}, {"amount", "10"}});
    rows.add({{"cat", "b"}, {"region", "north"}, {"amount", "20"}});
    rows.add({{"cat", "a"}, {"region", "south"}, {"amount", "5"}});

    scheda::layout_result out;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, out, error));
    CHECK_EQ(out.pages[0].charts.size(), 1u);

    scheda::string svg;
    scheda::render_chart_svg(out.pages[0].charts[0], svg);
    CHECK(count_substr(svg, "<polyline") == 2);
    return suite_summary("test_chart_multi_series_line");
}

int test_chart_data_band_single_row()
{
    // A chart inside a Data band has no report-wide row set; it must fall
    // back to the current row and still aggregate.
    auto chart = std::make_unique<scheda::chart_item>();
    chart->geometry = scheda::rect{0, 0, 100, 60};
    chart->type = scheda::chart_type::bar;
    chart->category = "$D{cat}";
    chart->value = "$D{amount}";

    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;
    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->datasource = "rows";
    data->geometry.h = 70.0;
    data->items.push_back(std::move(chart));
    model.page_.bands.push_back(std::move(data));

    rows_source rows;
    rows.add({{"cat", "a"}, {"amount", "7"}});
    rows.add({{"cat", "b"}, {"amount", "9"}});

    scheda::layout_result out;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, out, error));
    CHECK_EQ(out.pages[0].charts.size(), 2u); // one chart per data row
    CHECK_EQ(out.pages[0].charts[0].categories.size(), 1u);
    CHECK_STR(out.pages[0].charts[0].categories[0], "a");
    CHECK_EQ(out.pages[0].charts[1].categories.size(), 1u);
    CHECK_STR(out.pages[0].charts[1].categories[0], "b");
    return suite_summary("test_chart_data_band_single_row");
}

int test_chart_pseudo3d()
{
    // --- XML round-trip: depth is reflected; the default 0 is not
    // written out, so flat templates round-trip unchanged. ---
    static const char *k_template = R"xml(
<?xml version="1.0" encoding="UTF-8"?>
<Report name="Depth">
  <Page width="595" height="842" marginLeft="40" marginTop="40"
        marginRight="40" marginBottom="40">
    <ReportFooter geometry="0,0,515,160">
      <Chart geometry="0,0,165,145" type="bar" title="Deep"
             category="$D{c}" value="$D{v}" depth="30"/>
      <Chart geometry="175,0,165,145" type="bar" title="Flat"
             category="$D{c}" value="$D{v}"/>
    </ReportFooter>
  </Page>
</Report>
)xml";
    scheda::report_model model;
    scheda::string error;
    CHECK(scheda::read_report_xml(k_template, model, error));
    CHECK_EQ(model.page_.bands.size(), 1u);
    CHECK_EQ(model.page_.bands[0]->items.size(), 2u);
    {
        const scheda::chart_item *deep =
            dynamic_cast<const scheda::chart_item *>(
                model.page_.bands[0]->items[0].get());
        const scheda::chart_item *flat =
            dynamic_cast<const scheda::chart_item *>(
                model.page_.bands[0]->items[1].get());
        CHECK(deep != nullptr && flat != nullptr);
        CHECK_EQ(deep->depth, 30.0);
        CHECK_EQ(flat->depth, 0.0);
    }
    scheda::string xml;
    CHECK(scheda::write_report_xml(model, xml));
    CHECK(count_substr(xml, "depth=\"30\"") == 1);
    CHECK(xml.find("depth=\"0\"") == scheda::string::npos);

    // --- Layout passes the depth through to the placed chart. ---
    {
        auto chart = std::make_unique<scheda::chart_item>();
        chart->geometry = scheda::rect{0, 0, 300, 160};
        chart->type = scheda::chart_type::bar;
        chart->category = "$D{cat}";
        chart->value = "$D{amount}";
        chart->depth = 30.0;
        scheda::report_model m = make_chart_report(std::move(chart));
        rows_source rows;
        rows.add({{"cat", "a"}, {"amount", "10"}});
        rows.add({{"cat", "b"}, {"amount", "20"}});
        scheda::layout_result out;
        CHECK(scheda::layout_report(m, &rows, nullptr, out, error));
        CHECK_EQ(out.pages[0].charts.size(), 1u);
        CHECK_EQ(out.pages[0].charts[0].depth, 30.0);
    }

    // --- Flat rendering (depth = 0) never emits pseudo-3D shapes. ---
    {
        const scheda::chart_type types[] = {
            scheda::chart_type::bar, scheda::chart_type::line,
            scheda::chart_type::pie, scheda::chart_type::stacked_bar,
            scheda::chart_type::horizontal_bar, scheda::chart_type::scatter};
        for (const scheda::chart_type t : types)
        {
            scheda::placed_chart c = sample_chart(t, 1);
            scheda::string svg;
            scheda::render_chart_svg(c, svg);
            CHECK(svg.find("<polygon") == scheda::string::npos);
            CHECK(svg.find("<ellipse") == scheda::string::npos);
        }
    }

    // --- depth > 0 emits the expected pseudo-3D shapes per type. ---
    {
        // bar: one dark side face + one light top face per bar (3 cats).
        scheda::placed_chart c = sample_chart(scheda::chart_type::bar, 1);
        c.depth = 30.0;
        scheda::string svg;
        scheda::render_chart_svg(c, svg);
        CHECK(count_substr(svg, "<polygon") == 6);
        CHECK(count_substr(svg, "<rect") == 3);
        // darken(#3498DB) = #21628E, lighten = #66B1E4 (byte truncation).
        CHECK(svg.find("#21628E") != scheda::string::npos);
        CHECK(svg.find("#66B1E4") != scheda::string::npos);
    }
    {
        // stacked_bar: side face per segment (2 series x 3 cats = 6), one
        // top cap per category, fronts for every segment and 2 legend
        // swatches.
        scheda::placed_chart c =
            sample_chart(scheda::chart_type::stacked_bar, 2);
        c.depth = 30.0;
        scheda::string svg;
        scheda::render_chart_svg(c, svg);
        CHECK(count_substr(svg, "<rect") == 8);
        CHECK(count_substr(svg, "<polygon") == 9);
    }
    {
        // horizontal_bar: top + end face per bar.
        scheda::placed_chart c =
            sample_chart(scheda::chart_type::horizontal_bar, 1);
        c.depth = 30.0;
        scheda::string svg;
        scheda::render_chart_svg(c, svg);
        CHECK(count_substr(svg, "<polygon") == 6);
        CHECK(count_substr(svg, "<rect") == 3);
    }
    {
        // line: one filled ribbon under the polyline.
        scheda::placed_chart c = sample_chart(scheda::chart_type::line, 1);
        c.depth = 25.0;
        scheda::string svg;
        scheda::render_chart_svg(c, svg);
        CHECK(count_substr(svg, "<polygon") == 1);
        CHECK(count_substr(svg, "<polyline") == 1);
    }
    {
        // scatter: cylinders (bottom + top ellipse per point, no circles).
        scheda::placed_chart c =
            sample_chart(scheda::chart_type::scatter, 1);
        c.depth = 30.0;
        scheda::string svg;
        scheda::render_chart_svg(c, svg);
        CHECK(count_substr(svg, "<ellipse") == 6);
        CHECK(svg.find("<circle") == scheda::string::npos);
    }
    {
        // pie: one dark side band + one elliptical top per slice.
        scheda::placed_chart c = sample_chart(scheda::chart_type::pie, 1);
        c.depth = 30.0;
        scheda::string svg;
        scheda::render_chart_svg(c, svg);
        CHECK(count_substr(svg, "<path") == 6);
        CHECK(svg.find("A ") != scheda::string::npos);
    }
    return suite_summary("test_chart_pseudo3d");
}

int test_chart_page_primitives()
{
    // The sc_page_chart_* page primitives expose the aggregated chart data
    // to C ABI consumers (extension adapters). Two charts: one
    // single-series, one multi-series, both aggregated over a Data band.
    static const char *k_template = R"xml(
<?xml version="1.0" encoding="UTF-8"?>
<Report name="ChartApi">
  <Page width="595" height="842" marginLeft="40" marginTop="40"
        marginRight="40" marginBottom="40">
    <Data geometry="0,0,515,24" datasource="spend">
      <Text geometry="0,0,120,24" content="$D{category}"/>
    </Data>
    <ReportFooter geometry="0,0,515,300">
      <Chart geometry="0,0,165,145" type="bar" title="By category"
             category="$D{category}" value="$D{amount}" seriesColor="#3498DB"/>
      <Chart geometry="175,0,165,145" type="bar" title="By region"
             category="$D{category}" series="$D{region}" value="$D{amount}"
             seriesColor="#2ECC71"/>
    </ReportFooter>
  </Page>
</Report>
)xml";
    static const char *k_json =
        "[{\"category\":\"a\",\"region\":\"north\",\"amount\":10},"
        "{\"category\":\"b\",\"region\":\"north\",\"amount\":20},"
        "{\"category\":\"a\",\"region\":\"south\",\"amount\":5}]";

    sc_report_t r = sc_report_open();
    CHECK(r != nullptr);
    CHECK_EQ(sc_report_load_string(r, k_template, 0), SC_OK);
    CHECK_EQ(sc_report_add_datasource_json(r, "spend", k_json, 0), SC_OK);
    CHECK_EQ(sc_report_render(r), SC_OK);

    sc_page_t page = sc_report_page(r, 0);
    CHECK(page != nullptr);
    CHECK_EQ(sc_page_chart_count(page), 2);

    // Single-series chart: one unnamed series, totals per category.
    sc_page_chart_t c;
    CHECK_EQ(sc_page_chart_at(page, 0, &c), SC_OK);
    CHECK_EQ(c.type, 0); // bar
    CHECK_STR(c.title, "By category");
    CHECK_EQ(c.category_count, 2);
    CHECK_EQ(c.series_count, 1);
    CHECK_EQ(c.show_legend, 1);
    CHECK_STR(sc_page_chart_category(page, 0, 0), "a");
    CHECK_STR(sc_page_chart_category(page, 0, 1), "b");
    const char *name = nullptr;
    sc_color_t color{};
    const double *values = nullptr;
    CHECK_EQ(sc_page_chart_series(page, 0, 0, &name, &color, &values), SC_OK);
    CHECK(name != nullptr);
    CHECK_STR(name, "");
    CHECK(values != nullptr);
    CHECK_EQ(values[0], 15.0);
    CHECK_EQ(values[1], 20.0);
    CHECK_EQ(color.r, 0x34); // #3498DB series colour

    // Multi-series chart: one series per region, zero-filled gaps.
    CHECK_EQ(sc_page_chart_at(page, 1, &c), SC_OK);
    CHECK_EQ(c.category_count, 2);
    CHECK_EQ(c.series_count, 2);
    CHECK_EQ(sc_page_chart_series(page, 1, 0, &name, nullptr, &values), SC_OK);
    CHECK_STR(name, "north");
    CHECK_EQ(values[0], 10.0);
    CHECK_EQ(values[1], 20.0);
    CHECK_EQ(sc_page_chart_series(page, 1, 1, &name, nullptr, &values), SC_OK);
    CHECK_STR(name, "south");
    CHECK_EQ(values[0], 5.0);
    CHECK_EQ(values[1], 0.0);

    // Out-of-range indices are rejected without touching the engine.
    CHECK_EQ(sc_page_chart_at(page, 99, &c), SC_ERR_INVALID_ARG);
    CHECK(sc_page_chart_category(page, 0, 99) == nullptr);
    CHECK_EQ(sc_page_chart_series(page, 0, 99, nullptr, nullptr, nullptr),
             SC_ERR_INVALID_ARG);
    CHECK_EQ(sc_page_chart_count(nullptr), 0);

    sc_report_close(r);
    return suite_summary("test_chart_page_primitives");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_chart_multi_series_aggregation();
    fails += test_chart_render_variants();
    fails += test_chart_multi_series_line();
    fails += test_chart_data_band_single_row();
    fails += test_chart_pseudo3d();
    fails += test_chart_page_primitives();
    printf("test_chart: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
