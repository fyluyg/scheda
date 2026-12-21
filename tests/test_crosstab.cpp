//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_crosstab.cpp
/// \brief       Tests for the CrossTabItem: row x column grid expansion
///              with sum/avg/count aggregation, first-appearance key
///              ordering, row/column totals, box clipping and the XML
///              round-trip.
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

/// Six rows: products appear interleaved so the grid must keep
/// first-appearance order instead of sorting.
rows_source sum_rows()
{
    rows_source rows;
    rows.add({{"product", "Widget"}, {"month", "Jan"}, {"qty", "10"}});
    rows.add({{"product", "Widget"}, {"month", "Feb"}, {"qty", "20"}});
    rows.add({{"product", "Gadget"}, {"month", "Jan"}, {"qty", "30"}});
    rows.add({{"product", "Gadget"}, {"month", "Feb"}, {"qty", "40"}});
    rows.add({{"product", "Gadget"}, {"month", "Jan"}, {"qty", "50"}});
    rows.add({{"product", "Widget"}, {"month", "Jan"}, {"qty", "60"}});
    return rows;
}

scheda::cross_tab_item *make_crosstab(double w, double h)
{
    auto *ct = new scheda::cross_tab_item();
    ct->geometry = scheda::rect{0, 0, w, h};
    ct->rows_field = "$D{product}";
    ct->cols_field = "$D{month}";
    ct->value = "$D{qty}";
    ct->row_header_width = 80.0;
    ct->col_width = 50.0;
    ct->cell_height = 20.0;
    return ct;
}

/// Data band feeds the row set; the ReportFooter cross-tab aggregates it.
scheda::layout_result layout_crosstab(scheda::cross_tab_item *ct,
                                      double band_h, rows_source &rows)
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;
    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->datasource = "rows";
    data->geometry.h = 20.0;
    model.page_.bands.push_back(std::move(data));
    auto footer = std::make_unique<scheda::band>();
    footer->type = scheda::band_type::report_footer;
    footer->geometry.h = band_h;
    footer->items.emplace_back(ct);
    model.page_.bands.push_back(std::move(footer));

    scheda::layout_result out;
    scheda::string error;
    if (!scheda::layout_report(model, &rows, nullptr, out, error))
        printf("  layout failed: %s\n", error.c_str());
    return out;
}

std::vector<scheda::string> all_texts(const scheda::layout_result &out)
{
    std::vector<scheda::string> texts;
    for (const scheda::rendered_page &page : out.pages)
        for (const scheda::placed_text &t : page.texts)
            texts.push_back(t.text);
    return texts;
}

bool has_text(const scheda::layout_result &out, const char *needle)
{
    for (const auto &t : all_texts(out))
        if (t == needle)
            return true;
    return false;
}

int count_text(const scheda::layout_result &out, const char *needle)
{
    int n = 0;
    for (const auto &t : all_texts(out))
        if (t == needle)
            ++n;
    return n;
}

int index_of(const scheda::layout_result &out, const char *needle)
{
    const std::vector<scheda::string> texts = all_texts(out);
    for (std::size_t i = 0; i < texts.size(); ++i)
        if (texts[i] == needle)
            return static_cast<int>(i);
    return -1;
}

int test_crosstab_sum_grid()
{
    rows_source rows = sum_rows();
    auto *ct = make_crosstab(230.0, 80.0);
    ct->label = "Region";
    const scheda::layout_result out = layout_crosstab(ct, 90.0, rows);
    CHECK(out.pages.size() == 1u);
    // Header (4 cells) + 2 data rows (4 cells each) + totals row (4 cells).
    CHECK_EQ(out.pages[0].texts.size(), 16u);
    // Shapes: every cell has an edge; only header/totals/label cells have a
    // background fill (12) — the 4 plain data cells have none.
    CHECK_EQ(out.pages[0].shapes.size(), 28u);
    // Cross cells: sum per (row key, column key).
    CHECK(has_text(out, "70"));  // Widget x Jan (10 + 60)
    CHECK(has_text(out, "20"));  // Widget x Feb
    CHECK(has_text(out, "80"));  // Gadget x Jan (30 + 50)
    CHECK(has_text(out, "40"));  // Gadget x Feb
    // Row totals / column totals / grand total.
    CHECK(has_text(out, "90"));   // Widget total
    CHECK(has_text(out, "120"));  // Gadget total
    CHECK(has_text(out, "150"));  // Jan column total
    CHECK(has_text(out, "60"));   // Feb column total
    CHECK(has_text(out, "210"));  // grand total
    CHECK_EQ(count_text(out, "Total"), 2);
    // Keys keep first-appearance order (no sorting).
    const int iw = index_of(out, "Widget");
    const int ig = index_of(out, "Gadget");
    CHECK(iw >= 0);
    CHECK(ig >= 0);
    CHECK_EQ(iw < ig, 1);
    const int ij = index_of(out, "Jan");
    const int ifb = index_of(out, "Feb");
    CHECK(ij >= 0);
    CHECK(ifb >= 0);
    CHECK_EQ(ij < ifb, 1);
    CHECK(has_text(out, "Region"));
    return suite_summary("test_crosstab_sum_grid");
}

int test_crosstab_avg_and_count()
{
    // avg: per-cell mean of the matching rows.
    {
        rows_source rows = sum_rows();
        auto *ct = make_crosstab(230.0, 80.0);
        ct->op = "avg";
        const scheda::layout_result out = layout_crosstab(ct, 90.0, rows);
        CHECK(has_text(out, "35"));    // Widget x Jan (10+60)/2
        CHECK(has_text(out, "20"));    // Widget x Feb 20/1
        CHECK(has_text(out, "40"));    // Gadget x Jan (30+50)/2
        CHECK(has_text(out, "37.5"));  // Jan column avg (10+60+30+50)/4
        CHECK(has_text(out, "30"));    // Feb column avg (20+40)/2
        CHECK(has_text(out, "35"));    // grand avg 210/6
    }
    // count: per-cell row count; `value` is ignored.
    {
        rows_source rows = sum_rows();
        auto *ct = make_crosstab(230.0, 80.0);
        ct->op = "count";
        const scheda::layout_result out = layout_crosstab(ct, 90.0, rows);
        CHECK(has_text(out, "2"));  // Widget x Jan
        CHECK(has_text(out, "1"));  // Widget x Feb
        CHECK(has_text(out, "3"));  // Widget row total
        CHECK(has_text(out, "4"));  // Jan column total
        CHECK(has_text(out, "6"));  // grand total
    }
    return suite_summary("test_crosstab_avg_and_count");
}

int test_crosstab_totals_toggle()
{
    // Column totals off: no "Total" head, no totals row; row totals stay.
    {
        rows_source rows = sum_rows();
        auto *ct = make_crosstab(230.0, 80.0);
        ct->show_col_totals = false;
        const scheda::layout_result out = layout_crosstab(ct, 90.0, rows);
        CHECK_EQ(count_text(out, "Total"), 0);
        CHECK(has_text(out, "90"));    // row totals still rendered
        CHECK(!has_text(out, "210"));  // no grand total
        // Header (3 cells, no "Total" head) + 2 data rows (4 cells each:
        // row key + 2 cross cells + row total) = 11 texts.
        CHECK_EQ(out.pages[0].texts.size(), 11u);
    }
    // Row totals off: no per-row total column; column totals stay but the
    // grand-total corner is gone.
    {
        rows_source rows = sum_rows();
        auto *ct = make_crosstab(230.0, 80.0);
        ct->show_row_totals = false;
        const scheda::layout_result out = layout_crosstab(ct, 90.0, rows);
        // Column-total head + totals-row label.
        CHECK_EQ(count_text(out, "Total"), 2);
        CHECK(!has_text(out, "90"));
        CHECK(has_text(out, "150"));
        CHECK(!has_text(out, "210"));
    }
    return suite_summary("test_crosstab_totals_toggle");
}

int test_crosstab_clip()
{
    // 130 wide x 40 high: one data column and one data row fit; totals
    // still aggregate the full row set (all columns/rows).
    rows_source rows;
    rows.add({{"product", "Widget"}, {"month", "Jan"}, {"qty", "10"}});
    rows.add({{"product", "Widget"}, {"month", "Feb"}, {"qty", "20"}});
    rows.add({{"product", "Widget"}, {"month", "Mar"}, {"qty", "30"}});
    rows.add({{"product", "Gadget"}, {"month", "Jan"}, {"qty", "40"}});
    auto *ct = make_crosstab(130.0, 40.0);
    const scheda::layout_result out = layout_crosstab(ct, 90.0, rows);
    CHECK(has_text(out, "Widget"));
    CHECK(!has_text(out, "Gadget"));  // second row clipped
    CHECK(has_text(out, "Jan"));
    CHECK(!has_text(out, "Feb"));  // second column clipped
    CHECK(!has_text(out, "Mar"));  // third column clipped
    CHECK(has_text(out, "10"));    // Widget x Jan
    CHECK(has_text(out, "60"));    // Widget row total: all three columns
    CHECK(has_text(out, "50"));    // Jan column total: all four rows
    CHECK(has_text(out, "100"));   // grand total
    return suite_summary("test_crosstab_clip");
}

int test_crosstab_empty_keys()
{
    // Rows with an empty row or column key are skipped entirely.
    rows_source rows;
    rows.add({{"product", "Widget"}, {"month", "Jan"}, {"qty", "10"}});
    rows.add({{"product", ""}, {"month", "Jan"}, {"qty", "99"}});
    rows.add({{"product", "Gadget"}, {"month", ""}, {"qty", "88"}});
    rows.add({{"product", "Gadget"}, {"month", "Jan"}, {"qty", "5"}});
    auto *ct = make_crosstab(180.0, 80.0);
    const scheda::layout_result out = layout_crosstab(ct, 90.0, rows);
    CHECK(!has_text(out, "99"));
    CHECK(!has_text(out, "88"));
    CHECK(has_text(out, "5"));    // Gadget x Jan
    CHECK(has_text(out, "15"));   // Jan column total (10 + 5)
    CHECK(has_text(out, "15"));   // grand total
    CHECK_EQ(count_text(out, "Total"), 2);
    return suite_summary("test_crosstab_empty_keys");
}

int test_crosstab_xml_roundtrip()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    auto band = std::make_unique<scheda::band>();
    band->type = scheda::band_type::report_footer;
    band->geometry.h = 100.0;
    auto ct = std::make_unique<scheda::cross_tab_item>();
    ct->geometry = scheda::rect{0, 0, 400, 90};
    ct->rows_field = "$D{product}";
    ct->cols_field = "$D{month}";
    ct->value = "$D{qty}";
    ct->op = "avg";
    ct->show_row_totals = false;
    ct->show_col_totals = false;
    ct->row_header_width = 100.0;
    ct->col_width = 60.0;
    ct->cell_height = 24.0;
    ct->label = "Pivot";
    band->items.push_back(std::move(ct));
    model.page_.bands.push_back(std::move(band));

    scheda::string xml;
    CHECK(scheda::write_report_xml(model, xml));
    CHECK(has(xml, "<CrossTab"));
    CHECK(has(xml, "rowsField=\"$D{product}\""));
    CHECK(has(xml, "colsField=\"$D{month}\""));
    CHECK(has(xml, "value=\"$D{qty}\""));
    CHECK(has(xml, "op=\"avg\""));
    CHECK(has(xml, "label=\"Pivot\""));

    scheda::report_model again;
    scheda::string error;
    CHECK(scheda::read_report_xml(xml, again, error));
    bool saw = false;
    for (const auto &b : again.page_.bands)
    {
        for (const auto &it : b->items)
        {
            if (const auto *c =
                    dynamic_cast<const scheda::cross_tab_item *>(it.get()))
            {
                saw = true;
                CHECK_STR(c->rows_field, "$D{product}");
                CHECK_STR(c->cols_field, "$D{month}");
                CHECK_STR(c->value, "$D{qty}");
                CHECK_STR(c->op, "avg");
                CHECK(!c->show_row_totals);
                CHECK(!c->show_col_totals);
                CHECK_NEAR(c->row_header_width, 100.0, 1e-9);
                CHECK_NEAR(c->col_width, 60.0, 1e-9);
                CHECK_NEAR(c->cell_height, 24.0, 1e-9);
                CHECK_STR(c->label, "Pivot");
            }
        }
    }
    CHECK(saw);
    return suite_summary("test_crosstab_xml_roundtrip");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_crosstab_sum_grid();
    fails += test_crosstab_avg_and_count();
    fails += test_crosstab_totals_toggle();
    fails += test_crosstab_clip();
    fails += test_crosstab_empty_keys();
    fails += test_crosstab_xml_roundtrip();
    printf("test_crosstab: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
