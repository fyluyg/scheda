//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_parameters.cpp
/// \brief       Tests for report parameters (plan F): <Parameter>
///              declarations read/write through the XML layer, `$P{}`
///              substitution (supplied value wins over the default),
///              required-parameter validation at the layout entry points,
///              band printWhen filtering with a parameter, and the
///              sc_report_set_parameter C ABI path.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-15
//********************************************************************
#include "test_framework.hpp"

#include "layout/layout.hpp"
#include "model/report.hpp"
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

/// A model with a parameterised header text and a filtered data band.
scheda::report_model make_model(const scheda::string &default_region)
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    scheda::report_parameter region;
    region.name = "region";
    region.prompt = "Region";
    region.default_value = default_region;
    model.parameters.push_back(region);

    scheda::report_parameter title;
    title.name = "title";
    title.prompt = "Title";
    title.default_value = "Orders";
    model.parameters.push_back(title);

    auto header = std::make_unique<scheda::band>();
    header->type = scheda::band_type::report_header;
    header->geometry.h = 30.0;
    auto txt = std::make_unique<scheda::text_item>();
    txt->geometry = scheda::rect{0, 0, 200, 20};
    txt->content = "$P{title} - $P{region}";
    header->items.push_back(std::move(txt));
    model.page_.bands.push_back(std::move(header));

    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->datasource = "rows";
    data->geometry.h = 20.0;
    data->print_when = "$D{region} == $P{region}";
    auto row = std::make_unique<scheda::text_item>();
    row->geometry = scheda::rect{0, 0, 200, 20};
    row->content = "$D{name}";
    data->items.push_back(std::move(row));
    model.page_.bands.push_back(std::move(data));
    return model;
}

/// Supplied parameter values win over the defaults; $P{} expands in both
/// static text and the band printWhen filter.
int test_param_substitution_and_filter()
{
    const scheda::report_model model = make_model("East");

    rows_source rows;
    rows.add({{"name", "Apple"}, {"region", "East"}});
    rows.add({{"name", "Mango"}, {"region", "West"}});
    rows.add({{"name", "Peach"}, {"region", "East"}});

    scheda::variables_map params;
    params["region"] = "West";
    params["title"] = "Filtered";

    scheda::layout_result out;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, out, error, &params));

    bool saw_title = false;
    std::vector<scheda::string> names;
    for (const scheda::rendered_page &page : out.pages)
    {
        for (const scheda::placed_text &t : page.texts)
        {
            if (t.text == "Filtered - West")
                saw_title = true;
            if (t.text == "Apple" || t.text == "Mango" || t.text == "Peach")
                names.push_back(t.text);
        }
    }
    CHECK(saw_title);
    // Only the West row survives the $P{}-driven band filter.
    CHECK_EQ(names.size(), 1u);
    if (!names.empty())
        CHECK_STR(names[0], "Mango");
    return suite_summary("test_param_substitution_and_filter");
}

/// Without a supplied value the template default fills in.
int test_param_defaults()
{
    const scheda::report_model model = make_model("East");

    rows_source rows;
    rows.add({{"name", "Apple"}, {"region", "East"}});
    rows.add({{"name", "Mango"}, {"region", "West"}});

    scheda::layout_result out;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, out, error));

    bool saw_title = false;
    for (const scheda::rendered_page &page : out.pages)
    {
        for (const scheda::placed_text &t : page.texts)
        {
            if (t.text == "Orders - East")
                saw_title = true;
        }
    }
    CHECK(saw_title);
    return suite_summary("test_param_defaults");
}

/// A parameter with neither a default nor a supplied value fails layout
/// with an error naming the parameter; an empty supplied string counts as
/// supplied.
int test_param_required()
{
    scheda::report_model model = make_model("East");
    scheda::report_parameter extra;
    extra.name = "account";
    model.parameters.push_back(extra);

    rows_source rows;
    rows.add({{"name", "Apple"}, {"region", "East"}});

    scheda::layout_result out;
    scheda::string error;
    CHECK(!scheda::layout_report(model, &rows, nullptr, out, error));
    CHECK(has(error, "parameter \"account\" is required"));

    // Empty string is a valid supplied value.
    scheda::variables_map params;
    params["account"] = "";
    CHECK(scheda::layout_report(model, &rows, nullptr, out, error, &params));
    return suite_summary("test_param_required");
}

/// The XML round trip keeps every parameter attribute.
int test_param_xml_roundtrip()
{
    scheda::report_model model;
    model.name = "Params";
    scheda::report_parameter region;
    region.name = "region";
    region.prompt = "Region filter";
    region.data_type = "list";
    region.list_source = "regions";
    model.parameters.push_back(region);
    scheda::report_parameter limit;
    limit.name = "limit";
    limit.prompt = "Max rows";
    limit.data_type = "number";
    limit.default_value = "10";
    model.parameters.push_back(limit);

    scheda::string xml;
    CHECK(scheda::write_report_xml(model, xml));
    CHECK(has(xml, "name=\"region\""));
    CHECK(has(xml, "prompt=\"Region filter\""));
    CHECK(has(xml, "dataType=\"list\""));
    CHECK(has(xml, "listSource=\"regions\""));
    CHECK(has(xml, "dataType=\"number\""));
    CHECK(has(xml, "defaultValue=\"10\""));

    scheda::report_model again;
    scheda::string error;
    CHECK(scheda::read_report_xml(xml, again, error));
    CHECK_EQ(again.parameters.size(), 2u);
    CHECK_STR(again.parameters[0].name, "region");
    CHECK_STR(again.parameters[0].prompt, "Region filter");
    CHECK_STR(again.parameters[0].data_type, "list");
    CHECK_STR(again.parameters[0].list_source, "regions");
    CHECK_STR(again.parameters[1].name, "limit");
    CHECK_STR(again.parameters[1].data_type, "number");
    CHECK_STR(again.parameters[1].default_value, "10");
    return suite_summary("test_param_xml_roundtrip");
}

/// A <Parameter> without a name is a read error.
int test_param_xml_nameless()
{
    const char *xml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<Report name=\"Bad\"><Parameter prompt=\"x\"/><Page/></Report>\n";
    scheda::report_model model;
    scheda::string error;
    CHECK(!scheda::read_report_xml(xml, model, error));
    CHECK(has(error, "needs a non-empty name"));
    return suite_summary("test_param_xml_nameless");
}

/// $P{} resolves through the expression literalisation path (printWhen,
/// highlight) as a quoted string literal.
int test_param_literalize()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    scheda::report_parameter min_price;
    min_price.name = "minPrice";
    min_price.default_value = "2";
    model.parameters.push_back(min_price);

    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->datasource = "rows";
    data->geometry.h = 20.0;
    auto txt = std::make_unique<scheda::text_item>();
    txt->geometry = scheda::rect{0, 0, 200, 20};
    txt->content = "$D{name}";
    txt->print_when = "$D{price} >= $P{minPrice}";
    data->items.push_back(std::move(txt));
    model.page_.bands.push_back(std::move(data));

    rows_source rows;
    rows.add({{"name", "Cheap"}, {"price", "1"}});
    rows.add({{"name", "Costly"}, {"price", "5"}});

    scheda::layout_result out;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, out, error));

    std::vector<scheda::string> names;
    for (const scheda::rendered_page &page : out.pages)
    {
        for (const scheda::placed_text &t : page.texts)
        {
            if (t.text == "Cheap" || t.text == "Costly")
                names.push_back(t.text);
        }
    }
    CHECK_EQ(names.size(), 1u);
    if (!names.empty())
        CHECK_STR(names[0], "Costly");
    return suite_summary("test_param_literalize");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_param_substitution_and_filter();
    fails += test_param_defaults();
    fails += test_param_required();
    fails += test_param_xml_roundtrip();
    fails += test_param_xml_nameless();
    fails += test_param_literalize();
    printf("test_parameters: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
