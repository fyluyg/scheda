//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_nested_table.cpp
/// \brief       Tests for nested cell items (plan C): a Table column may
///              carry a nested Table or Text rendered inside every data
///              cell, the data-row height grows to fit it, primitives are
///              clipped to the cell box, recursion stops at depth 4, and
///              the XML round-trip keeps the nesting.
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

/// Two-column table whose second column carries a nested SKU/Qty table.
scheda::table_item *make_nested_table(double w, double h)
{
    auto *tb = new scheda::table_item();
    tb->geometry = scheda::rect{0, 0, w, h};
    tb->row_height = 20.0;
    scheda::table_column name;
    name.header = "Name";
    name.value = "$D{name}";
    name.width = 100.0;
    tb->columns.push_back(std::move(name));

    scheda::table_column details;
    details.header = "Details";
    details.width = 200.0;
    auto sub = std::make_shared<scheda::table_item>();
    sub->geometry = scheda::rect{0, 0, 200, 40};
    sub->row_height = 20.0;
    scheda::table_column sku;
    sku.header = "SKU";
    sku.value = "$D{sku}";
    sku.width = 100.0;
    sub->columns.push_back(std::move(sku));
    scheda::table_column qty;
    qty.header = "Qty";
    qty.value = "$D{qty}";
    qty.width = 100.0;
    sub->columns.push_back(std::move(qty));
    details.cell_items.push_back(sub);
    tb->columns.push_back(std::move(details));
    return tb;
}

rows_source two_rows()
{
    rows_source rows;
    rows.add({{"name", "alpha"}, {"sku", "S1"}, {"qty", "10"}});
    rows.add({{"name", "beta"}, {"sku", "S2"}, {"qty", "20"}});
    return rows;
}

/// ReportFooter fixture: the nested table lists every row.
scheda::layout_result layout_footer(scheda::table_item *tb, double band_h,
                                    rows_source &rows)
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
    footer->items.emplace_back(tb);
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

/// Y of the first text equal to `needle`, or -1.
double y_of(const scheda::layout_result &out, const char *needle)
{
    for (const scheda::rendered_page &page : out.pages)
        for (const scheda::placed_text &t : page.texts)
            if (t.text == needle)
                return t.box.y;
    return -1.0;
}

int test_nested_table_rows_and_row_height()
{
    // 300 wide x 100 high: header (20) + two data rows grown to 40 by the
    // nested table. The second row starts 40 below the first. In a
    // ReportFooter the nested table shares the parent's row set, so both
    // cells show the first row of the nested data.
    rows_source rows = two_rows();
    auto *tb = make_nested_table(300.0, 100.0);
    const scheda::layout_result out = layout_footer(tb, 110.0, rows);
    CHECK(out.pages.size() == 1u);
    CHECK(has_text(out, "Name"));
    CHECK(has_text(out, "Details"));
    CHECK(has_text(out, "alpha"));
    CHECK(has_text(out, "beta"));
    // Nested table header + first row of the nested row set.
    CHECK(has_text(out, "SKU"));
    CHECK(has_text(out, "Qty"));
    CHECK(has_text(out, "S1"));
    CHECK(has_text(out, "10"));
    // The nested box holds one row; it repeats the first row per cell.
    CHECK(!has_text(out, "S2"));
    // Row height grows from 20 to 40 (nested table height).
    const double ya = y_of(out, "alpha");
    const double yb = y_of(out, "beta");
    CHECK(ya > 0.0);
    CHECK_NEAR(yb - ya, 40.0, 1e-6);
    // The nested cells live inside their parent row.
    const double ys1 = y_of(out, "S1");
    CHECK(ys1 >= ya);
    CHECK(ys1 < yb);
    return suite_summary("test_nested_table_rows_and_row_height");
}

int test_nested_table_data_band()
{
    // Inside a Data band the nested table sees the current row only, so
    // each parent row shows its own nested data.
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;
    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->datasource = "rows";
    data->geometry.h = 80.0;
    data->items.emplace_back(make_nested_table(300.0, 60.0));
    model.page_.bands.push_back(std::move(data));

    rows_source rows = two_rows();
    scheda::layout_result out;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, out, error));
    CHECK(has_text(out, "S1"));
    CHECK(has_text(out, "10"));
    CHECK(has_text(out, "S2"));
    CHECK(has_text(out, "20"));
    // The second instance sits below the first: row pairing is per-row.
    const double ys1 = y_of(out, "S1");
    const double ys2 = y_of(out, "S2");
    CHECK(ys1 > 0.0);
    CHECK(ys2 > ys1);
    return suite_summary("test_nested_table_data_band");
}

int test_nested_table_clip()
{
    // The nested table is 300 wide but the cell is 200: the third column
    // is clipped away.
    rows_source rows = two_rows();
    auto *tb = make_nested_table(300.0, 100.0);
    // Add a third nested column reaching x=300.
    for (auto &col : tb->columns)
    {
        if (col.cell_items.empty())
            continue;
        if (const auto *sub =
                dynamic_cast<const scheda::table_item *>(col.cell_items[0].get()))
        {
            scheda::table_column extra;
            extra.header = "Extra";
            extra.value = "$D{name}";
            extra.width = 100.0;
            // cell_items is read-only here; rebuild via copy.
            auto *mutable_sub = const_cast<scheda::table_item *>(sub);
            mutable_sub->columns.push_back(std::move(extra));
            mutable_sub->geometry.w = 300.0;
        }
    }
    const scheda::layout_result out = layout_footer(tb, 110.0, rows);
    CHECK(has_text(out, "SKU"));
    CHECK(has_text(out, "Qty"));
    CHECK(!has_text(out, "Extra"));  // clipped at the cell boundary
    // The clipped column's data text is gone too (alpha lives in Name).
    return suite_summary("test_nested_table_clip");
}

int test_nested_table_depth_limit()
{
    // Six nested table levels: levels 0-4 render; the sixth (inside the
    // depth-4 table's cell) does not — recursion stops at depth 4.
    auto l5 = std::make_shared<scheda::table_item>();
    l5->geometry = scheda::rect{0, 0, 100, 20};
    l5->row_height = 20.0;
    {
        scheda::table_column c;
        c.header = "L5";
        c.value = "$D{v}";
        c.width = 100.0;
        l5->columns.push_back(std::move(c));
    }

    std::shared_ptr<scheda::item> cur = l5;
    for (int i = 4; i >= 1; --i)
    {
        auto tb = std::make_shared<scheda::table_item>();
        // Each level's grown row height accumulates the child height, so
        // the box must grow level by level too (header 20 + one row).
        tb->geometry = scheda::rect{0, 0, 100, 20.0 + 20.0 * (5 - i)};
        tb->row_height = 20.0;
        scheda::table_column c;
        c.header = "L" + std::to_string(i);
        c.width = 100.0;
        c.cell_items.push_back(cur);
        tb->columns.push_back(std::move(c));
        cur = tb;
    }

    // Top level owned by the band.
    auto top = std::make_unique<scheda::table_item>();
    top->geometry = scheda::rect{0, 0, 100, 140};
    top->row_height = 20.0;
    {
        scheda::table_column c;
        c.header = "L0";
        c.width = 100.0;
        c.cell_items.push_back(cur);
        top->columns.push_back(std::move(c));
    }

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
    footer->geometry.h = 220.0;
    footer->items.emplace_back(top.release());
    model.page_.bands.push_back(std::move(footer));

    rows_source rows;
    rows.add({{"v", "x"}});
    scheda::layout_result out;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, out, error));
    CHECK(has_text(out, "L0"));
    CHECK(has_text(out, "L1"));
    CHECK(has_text(out, "L2"));
    CHECK(has_text(out, "L3"));
    CHECK(has_text(out, "L4"));
    CHECK(!has_text(out, "L5"));  // beyond the depth limit
    CHECK(!has_text(out, "x"));   // the leaf column never rendered
    return suite_summary("test_nested_table_depth_limit");
}

int test_nested_table_xml_roundtrip()
{
    const char *xml_text =
        "<Report name=\"Nested\">"
        "  <Page width=\"595\" height=\"842\" marginLeft=\"40\""
        " marginTop=\"40\" marginRight=\"40\" marginBottom=\"40\">"
        "    <ReportFooter geometry=\"0,0,515,200\">"
        "      <Table geometry=\"0,0,300,140\" rowHeight=\"20\">"
        "        <Column header=\"Name\" value=\"$D{name}\" width=\"100\"/>"
        "        <Column header=\"Details\" width=\"200\">"
        "          <Table geometry=\"0,0,200,40\" rowHeight=\"20\">"
        "            <Column header=\"SKU\" value=\"$D{sku}\" width=\"100\"/>"
        "            <Column header=\"Qty\" value=\"$D{qty}\" width=\"100\"/>"
        "          </Table>"
        "        </Column>"
        "      </Table>"
        "    </ReportFooter>"
        "  </Page>"
        "</Report>";
    scheda::report_model model;
    scheda::string error;
    CHECK(scheda::read_report_xml(xml_text, model, error));

    // Locate the parent table and its nested column.
    const scheda::table_item *parent = nullptr;
    for (const auto &b : model.page_.bands)
        for (const auto &it : b->items)
            if (const auto *t =
                    dynamic_cast<const scheda::table_item *>(it.get()))
                parent = t;
    CHECK(parent != nullptr);
    if (parent == nullptr)
        return suite_summary("test_nested_table_xml_roundtrip");
    CHECK_EQ(parent->columns.size(), 2u);
    CHECK_STR(parent->columns[1].header, "Details");
    CHECK_EQ(parent->columns[1].cell_items.size(), 1u);
    const auto *sub = dynamic_cast<const scheda::table_item *>(
        parent->columns[1].cell_items[0].get());
    CHECK(sub != nullptr);
    if (sub == nullptr)
        return suite_summary("test_nested_table_xml_roundtrip");
    CHECK_EQ(sub->columns.size(), 2u);
    CHECK_STR(sub->columns[0].header, "SKU");
    CHECK_STR(sub->columns[1].value, "$D{qty}");

    // The writer keeps the nesting: the Details column opens a body that
    // contains a nested <Table>.
    scheda::string xml_out;
    CHECK(scheda::write_report_xml(model, xml_out));
    CHECK(has(xml_out, "<Column header=\"Details\""));
    const std::size_t col_pos = xml_out.find("<Column header=\"Details\"");
    CHECK(col_pos != scheda::string::npos);
    const scheda::string rest = xml_out.substr(col_pos);
    CHECK(has(rest, "<Table"));
    CHECK(has(rest, "</Column>"));
    // The plain Name column stays self-closing.
    CHECK(has(xml_out, "<Column header=\"Name\" value=\"$D{name}\""));
    return suite_summary("test_nested_table_xml_roundtrip");
}

int test_nested_table_with_summary()
{
    // Plan C composes with plan A: a nested cell table plus a summary
    // column in the same parent.
    rows_source rows = two_rows();
    auto *tb = make_nested_table(300.0, 140.0);
    // Replace the nested Details column with one that also carries a
    // qty summary next to it.
    scheda::table_column qty;
    qty.header = "Total";
    qty.value = "$D{qty}";
    qty.width = 60.0;
    qty.summary = "sum";
    tb->columns.push_back(std::move(qty));
    // 300 wide now: 100 + 200 + 60 exceeds 300, widen the box instead.
    tb->geometry.w = 360.0;
    const scheda::layout_result out = layout_footer(tb, 150.0, rows);
    // Header (20) + two grown rows (40 each) + summary row (20) = 140.
    CHECK(has_text(out, "30"));  // 10 + 20
    const double ys = y_of(out, "30");
    const double ya = y_of(out, "alpha");
    CHECK(ys > 0.0);
    CHECK(ys > ya);  // below the data rows
    // Summary row sits at header (20) + two grown rows (2 x 40) = 100,
    // i.e. 80 below the first data row.
    CHECK_NEAR(ys - ya, 80.0, 1e-6);
    return suite_summary("test_nested_table_with_summary");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_nested_table_rows_and_row_height();
    fails += test_nested_table_data_band();
    fails += test_nested_table_clip();
    fails += test_nested_table_depth_limit();
    fails += test_nested_table_xml_roundtrip();
    fails += test_nested_table_with_summary();
    printf("test_nested_table: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
