//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_table.cpp
/// \brief       Tests for the TableItem: layout expansion into header and
///              data cells, per-row expansion inside a Data band, whole-row
///              listing inside a ReportFooter, row truncation, zebra fill
///              and XML/JSON round-trips.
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

#include "layout/layout.hpp"
#include "model/report.hpp"
#include "model/report_json.hpp"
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

scheda::table_item *make_two_col_table(double h)
{
    auto *tb = new scheda::table_item();
    tb->geometry = scheda::rect{0, 0, 200, h};
    tb->row_height = 20.0;
    tb->columns.push_back({"Name", "$D{name}", 100.0, "", {}});
    tb->columns.push_back({"Qty", "$D{qty}", 60.0, "", {}});
    return tb;
}

int test_table_data_band_per_row()
{
    // A Table inside a Data band renders one data row per band instance.
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;
    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->datasource = "rows";
    data->geometry.h = 50.0;
    data->items.emplace_back(make_two_col_table(50.0));
    model.page_.bands.push_back(std::move(data));

    rows_source rows;
    rows.add({{"name", "alpha"}, {"qty", "1"}});
    rows.add({{"name", "beta"}, {"qty", "2"}});

    scheda::layout_result out;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, out, error));
    CHECK(out.pages.size() == 1u);
    // Two rows, each with a header cell pair (2 texts) and a data cell pair.
    CHECK_EQ(out.pages[0].texts.size(), 8u);
    bool saw_alpha = false;
    bool saw_beta = false;
    for (const scheda::placed_text &t : out.pages[0].texts)
    {
        if (t.text == "alpha")
            saw_alpha = true;
        if (t.text == "beta")
            saw_beta = true;
    }
    CHECK(saw_alpha);
    CHECK(saw_beta);
    // Cell primitives per instance: header bg+edge (2 cells x 2) and one
    // edge per data cell (2 cells), twice for the two rows = 12 shapes.
    CHECK_EQ(out.pages[0].shapes.size(), 12u);
    return suite_summary("test_table_data_band_per_row");
}

int test_table_footer_full_rows_and_truncate()
{
    // A ReportFooter table lists every row; rows beyond the item height are
    // truncated.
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
    footer->geometry.h = 60.0;
    // 60 high with a 20 row height: header + floor(40/20)=2 data rows.
    footer->items.emplace_back(make_two_col_table(60.0));
    model.page_.bands.push_back(std::move(footer));

    rows_source rows;
    rows.add({{"name", "a"}, {"qty", "1"}});
    rows.add({{"name", "b"}, {"qty", "2"}});
    rows.add({{"name", "c"}, {"qty", "3"}});

    scheda::layout_result out;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, out, error));
    CHECK(out.pages.size() == 1u);
    // Footer: header (2 texts) + 2 data rows (2 texts each) = 6 texts.
    bool saw_a = false;
    bool saw_b = false;
    bool saw_c = false;
    for (const scheda::placed_text &t : out.pages[0].texts)
    {
        if (t.text == "a")
            saw_a = true;
        if (t.text == "b")
            saw_b = true;
        if (t.text == "c")
            saw_c = true;
    }
    CHECK(saw_a);
    CHECK(saw_b);
    CHECK(!saw_c); // third row truncated
    return suite_summary("test_table_footer_full_rows_and_truncate");
}

int test_table_zebra_fill()
{
    // zebra=true paints the second data row's cells with zebraColor.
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
    footer->geometry.h = 80.0;
    auto *tb = make_two_col_table(80.0);
    tb->zebra = true;
    tb->zebra_color = scheda::color::rgb(240, 240, 240);
    footer->items.emplace_back(tb);
    model.page_.bands.push_back(std::move(footer));

    rows_source rows;
    rows.add({{"name", "a"}, {"qty", "1"}});
    rows.add({{"name", "b"}, {"qty", "2"}});

    scheda::layout_result out;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, out, error));
    // Zebra shapes: 2 cells in the second data row.
    int zebra_shapes = 0;
    for (const scheda::placed_shape &s : out.pages[0].shapes)
    {
        if (s.fill.solid && s.fill.c.r == 240 && s.fill.c.g == 240 &&
            s.fill.c.b == 240)
            ++zebra_shapes;
    }
    CHECK_EQ(zebra_shapes, 2);
    return suite_summary("test_table_zebra_fill");
}

int test_table_xml_json_roundtrip()
{
    const char *xml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<Report name=\"T\">\n"
        "  <Page width=\"595\" height=\"842\">\n"
        "    <ReportFooter geometry=\"0,0,300,80\">\n"
        "      <Table geometry=\"0,0,220,80\" rowHeight=\"22\" zebra=\"true\""
        " zebraColor=\"#EEEEEE\">\n"
        "        <Column header=\"Name\" value=\"$D{name}\" width=\"120\"/>\n"
        "        <Column header=\"Qty\" value=\"$D{qty}\" width=\"60\"/>\n"
        "      </Table>\n"
        "    </ReportFooter>\n"
        "  </Page>\n"
        "</Report>\n";

    scheda::report_model m;
    scheda::string err;
    CHECK(scheda::read_report_xml(xml, m, err));
    const scheda::band &footer = *m.page_.bands[0];
    CHECK_EQ(footer.items.size(), 1u);
    const scheda::table_item *tb =
        dynamic_cast<const scheda::table_item *>(footer.items[0].get());
    CHECK(tb != nullptr);
    CHECK_EQ(tb->columns.size(), 2u);
    CHECK_STR(tb->columns[0].header, "Name");
    CHECK_STR(tb->columns[0].value, "$D{name}");
    CHECK_EQ(static_cast<int>(tb->columns[0].width), 120);
    CHECK_STR(tb->columns[1].value, "$D{qty}");
    CHECK(tb->zebra);

    // Write back and re-read (XML keeps the <Column> children).
    scheda::string out_xml;
    CHECK(scheda::write_report_xml(m, out_xml));
    CHECK(out_xml.find("<Column header=\"Name\"") != scheda::string::npos);

    // JSON round-trip keeps the columns array.
    scheda::json_value j;
    scheda::model_to_json(m, j);
    scheda::report_model m2;
    CHECK(scheda::model_from_json(j, m2, err));
    const scheda::table_item *tb2 = dynamic_cast<const scheda::table_item *>(
        m2.page_.bands[0]->items[0].get());
    CHECK(tb2 != nullptr);
    CHECK_EQ(tb2->columns.size(), 2u);
    CHECK_STR(tb2->columns[1].header, "Qty");
    return suite_summary("test_table_xml_json_roundtrip");
}

int test_table_summary_row()
{
    // Columns with summary="sum/avg/count" append one bold summary row at
    // the table bottom, aggregating the whole row set.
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
    footer->geometry.h = 110.0;
    auto *tb = new scheda::table_item();
    tb->geometry = scheda::rect{0, 0, 300, 100}; // 5 rows of 20
    tb->row_height = 20.0;
    tb->columns.push_back({"Item", "$D{item}", 100.0, "", {}});
    tb->columns.push_back({"Qty", "$D{qty}", 60.0, "sum", {}});
    tb->columns.push_back({"Price", "$D{price}", 70.0, "avg", {}});
    tb->columns.push_back({"Cnt", "$D{item}", 70.0, "count", {}});
    footer->items.emplace_back(tb);
    model.page_.bands.push_back(std::move(footer));

    rows_source rows;
    rows.add({{"item", "a"}, {"qty", "10"}, {"price", "5"}});
    rows.add({{"item", "b"}, {"qty", "20"}, {"price", "9"}});
    rows.add({{"item", "c"}, {"qty", "30"}, {"price", "19"}});

    scheda::layout_result out;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, out, error));
    bool saw_label = false, saw_sum = false, saw_avg = false;
    bool saw_count = false;
    for (const scheda::rendered_page &page : out.pages)
    {
        for (const scheda::placed_text &t : page.texts)
        {
            if (t.text == "Total")
                saw_label = true;
            else if (t.text == "60") // 10 + 20 + 30
                saw_sum = true;
            else if (t.text == "11") // (5 + 9 + 19) / 3
                saw_avg = true;
            else if (t.text == "3") // row count
                saw_count = true;
        }
    }
    CHECK(saw_label);
    CHECK(saw_sum);
    CHECK(saw_avg);
    CHECK(saw_count);
    return suite_summary("test_table_summary_row");
}

int test_table_summary_row_skipped_when_no_room()
{
    // The summary row only renders when the table box leaves room for it:
    // with three data rows filling the capacity exactly, it is skipped.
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
    footer->geometry.h = 90.0;
    auto *tb = new scheda::table_item();
    tb->geometry = scheda::rect{0, 0, 300, 80}; // header + 3 data rows
    tb->row_height = 20.0;
    tb->columns.push_back({"Item", "$D{item}", 100.0, "", {}});
    tb->columns.push_back({"Qty", "$D{qty}", 60.0, "sum", {}});
    footer->items.emplace_back(tb);
    model.page_.bands.push_back(std::move(footer));

    rows_source rows;
    rows.add({{"item", "a"}, {"qty", "1"}});
    rows.add({{"item", "b"}, {"qty", "2"}});
    rows.add({{"item", "c"}, {"qty", "3"}});

    scheda::layout_result out;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, out, error));
    for (const scheda::rendered_page &page : out.pages)
    {
        for (const scheda::placed_text &t : page.texts)
            CHECK(t.text != "Total");
    }
    return suite_summary("test_table_summary_row_skipped_when_no_room");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_table_data_band_per_row();
    fails += test_table_footer_full_rows_and_truncate();
    fails += test_table_zebra_fill();
    fails += test_table_xml_json_roundtrip();
    fails += test_table_summary_row();
    fails += test_table_summary_row_skipped_when_no_room();
    printf("test_table: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
