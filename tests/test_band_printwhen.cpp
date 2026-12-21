//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_band_printwhen.cpp
/// \brief       Tests for band-level `printWhen`: whole Data rows hidden
///              before placement and aggregation, `$V{row}` renumbering,
///              XML round-trip and the model edit path.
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
#include "model/report_json.hpp"
#include "xml/report_xml.hpp"

#include <memory>
#include <string>
#include <vector>

namespace {

/// Three data rows with qty 3 / 8 / 6.
struct rows_source : scheda::row_source
{
    std::vector<scheda::variables_map> rows_;
    int index_ = -1;

    bool next() override { return ++index_ < 3; }
    scheda::string value(const scheda::string &column) const override
    {
        const auto it = rows_[static_cast<std::size_t>(index_)].find(column);
        return it != rows_[static_cast<std::size_t>(index_)].end()
                   ? it->second
                   : scheda::string();
    }
};

/// Build a model: Data band (printWhen) + DataFooter with $S{sum(qty)}.
scheda::report_model make_model(const scheda::string &print_when)
{
    scheda::report_model model;
    model.name = "BandPrintWhen";
    model.page_.page_size = scheda::size{595, 842};

    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->geometry = scheda::rect{0, 0, 515, 24};
    data->datasource = "rows";
    data->print_when = print_when;

    auto qty = std::make_unique<scheda::text_item>();
    qty->geometry = scheda::rect{0, 0, 100, 24};
    qty->content = "$D{qty}";
    data->items.push_back(std::move(qty));

    auto rowno = std::make_unique<scheda::text_item>();
    rowno->geometry = scheda::rect{100, 0, 100, 24};
    rowno->content = "r$V{row}";
    data->items.push_back(std::move(rowno));

    model.page_.bands.push_back(std::move(data));

    auto footer = std::make_unique<scheda::band>();
    footer->type = scheda::band_type::data_footer;
    footer->geometry = scheda::rect{0, 0, 515, 24};
    auto total = std::make_unique<scheda::text_item>();
    total->geometry = scheda::rect{0, 0, 200, 24};
    total->content = "sum:$S{sum(qty)}";
    footer->items.push_back(std::move(total));
    model.page_.bands.push_back(std::move(footer));

    return model;
}

int test_band_filter_and_aggregation()
{
    rows_source source;
    source.rows_ = {{{"qty", "3"}}, {{"qty", "8"}}, {{"qty", "6"}}};

    // qty >= 5 hides the first row (qty 3) entirely.
    scheda::report_model model = make_model("$D{qty} >= 5");
    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, &source, nullptr, result, error));
    CHECK(result.pages.size() >= 1);

    std::vector<scheda::string> texts;
    for (const auto &t : result.pages[0].texts)
        texts.push_back(t.text);

    // Hidden row leaves no trace: neither its qty nor its row label.
    int qty8 = 0;
    int qty6 = 0;
    int qty3 = 0;
    scheda::string footer_text;
    for (const auto &t : texts)
    {
        if (t == "8")
            ++qty8;
        if (t == "6")
            ++qty6;
        if (t == "3")
            ++qty3;
        if (t.rfind("sum:", 0) == 0)
            footer_text = t;
    }
    CHECK_EQ(qty8, 1);
    CHECK_EQ(qty6, 1);
    CHECK_EQ(qty3, 0); // the hidden row
    // 2 visible rows x 2 items + 1 footer text.
    CHECK_EQ(texts.size(), 5u);
    // Aggregation skips the hidden row: 8 + 6, not 3 + 8 + 6.
    CHECK_STR(footer_text, "sum:14");

    // $V{row} renumbers the visible subset: r1 then r2.
    int r1 = 0;
    int r2 = 0;
    int r3 = 0;
    for (const auto &t : texts)
    {
        if (t == "r1")
            ++r1;
        if (t == "r2")
            ++r2;
        if (t == "r3")
            ++r3;
    }
    CHECK_EQ(r1, 1);
    CHECK_EQ(r2, 1);
    CHECK_EQ(r3, 0);

    return suite_summary("test_band_filter_and_aggregation");
}

int test_band_filter_uses_builtins()
{
    rows_source source;
    source.rows_ = {{{"qty", "3"}}, {{"qty", "8"}}, {{"qty", "6"}}};

    // A printWhen may use the built-in library: between() keeps only the
    // rows in [4, 8] (qty 8 and 6).
    scheda::report_model model = make_model("between($D{qty}, 4, 8)");
    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, &source, nullptr, result, error));
    CHECK(result.pages.size() >= 1);

    std::vector<scheda::string> texts;
    for (const auto &t : result.pages[0].texts)
        texts.push_back(t.text);
    int qty3 = 0;
    scheda::string footer_text;
    for (const auto &t : texts)
    {
        if (t == "3")
            ++qty3;
        if (t.rfind("sum:", 0) == 0)
            footer_text = t;
    }
    CHECK_EQ(qty3, 0);
    CHECK_STR(footer_text, "sum:14");

    return suite_summary("test_band_filter_uses_builtins");
}

int test_band_printwhen_xml_roundtrip()
{
    // The band property serialises as a plain attribute on the <Data> tag
    // and reads back through the shared props table.
    scheda::report_model model;
    scheda::string error;
    const char *xml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
        "<Report name=\"BandPrintWhen\">"
        "<Page width=\"595\" height=\"842\">"
        "<Data geometry=\"0,0,515,24\" datasource=\"rows\""
        " printWhen=\"$D{qty} &lt; 5\">"
        "<Text geometry=\"0,0,100,24\" content=\"$D{qty}\"/>"
        "</Data>"
        "</Page>"
        "</Report>";
    CHECK(scheda::read_report_xml(xml, model, error));
    CHECK_EQ(model.page_.bands.size(), 1u);
    CHECK_STR(model.page_.bands[0]->print_when, "$D{qty} < 5");

    scheda::string out;
    CHECK(scheda::write_report_xml(model, out));
    CHECK(out.find("printWhen=\"$D{qty} &lt; 5\"") != scheda::string::npos);

    return suite_summary("test_band_printwhen_xml_roundtrip");
}

int test_band_printwhen_model_edit()
{
    scheda::report_model model = make_model("");
    scheda::string error;

    CHECK(scheda::model_set_prop(model, "page.bands[0]", "printWhen",
                                 "$D{qty} > 2", error));
    CHECK_STR(model.page_.bands[0]->print_when, "$D{qty} > 2");

    return suite_summary("test_band_printwhen_model_edit");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_band_filter_and_aggregation();
    fails += test_band_filter_uses_builtins();
    fails += test_band_printwhen_xml_roundtrip();
    fails += test_band_printwhen_model_edit();
    printf("test_band_printwhen: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
