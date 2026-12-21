//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_global_scripts.cpp
/// \brief       Tests for global <Script> blocks: `$E{}` function
///              definitions and variable seeding executed once per layout
///              pass, error attribution ("global script #N"), and the
///              XML/JSON round-trip (including CDATA safety for "]]>").
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-14
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version> |       \<Author> |       \<Description>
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

/// Two data rows with qty 2 / 5.
struct rows_source : scheda::row_source
{
    std::vector<scheda::variables_map> rows_;
    int index_ = -1;

    bool next() override { return ++index_ < 2; }
    scheda::string value(const scheda::string &column) const override
    {
        const auto it = rows_[static_cast<std::size_t>(index_)].find(column);
        return it != rows_[static_cast<std::size_t>(index_)].end()
                   ? it->second
                   : scheda::string();
    }
};

/// Build a model from XML text: one Script block plus a Data band whose
/// single Text item carries `content`.
bool build_from_xml(const char *xml, scheda::report_model &model,
                    scheda::string &error)
{
    if (!scheda::read_report_xml(xml, model, error))
        return false;
    return true;
}

/// Run the layout over the qty rows and collect the placed texts.
bool render_texts(const scheda::report_model &model,
                  std::vector<scheda::string> &texts, scheda::string &error)
{
    rows_source source;
    source.rows_ = {{{"qty", "2"}}, {{"qty", "5"}}};
    scheda::layout_result result;
    if (!scheda::layout_report(model, &source, nullptr, result, error))
        return false;
    for (const auto &page : result.pages)
        for (const auto &t : page.texts)
            texts.push_back(t.text);
    return true;
}

int test_global_script_function()
{
    // A <Script> block defines a function that the Data band's `$E{}`
    // expression calls per row: dbl(2)=4, dbl(5)=10.
    scheda::report_model model;
    scheda::string error;
    const char *xml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
        "<Report name=\"GlobalScript\">"
        "<Script><![CDATA[function dbl(x) { x * 2 }]]></Script>"
        "<Page width=\"595\" height=\"842\">"
        "<Data geometry=\"0,0,515,24\" datasource=\"rows\">"
        "<Text geometry=\"0,0,100,24\" content=\"$E{dbl($D{qty})}\"/>"
        "</Data>"
        "</Page>"
        "</Report>";
    CHECK(build_from_xml(xml, model, error));
    CHECK_EQ(model.scripts.size(), 1u);
    CHECK_STR(model.scripts[0], "function dbl(x) { x * 2 }");

    std::vector<scheda::string> texts;
    CHECK(render_texts(model, texts, error));
    CHECK_EQ(texts.size(), 2u);
    CHECK_STR(texts[0], "4");
    CHECK_STR(texts[1], "10");

    return suite_summary("test_global_script_function");
}

int test_global_script_variable()
{
    // Script assignments seed `$E{}` variables shared by every band: the
    // item reads `base` and the footer combines it with an aggregate.
    scheda::report_model model;
    scheda::string error;
    const char *xml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
        "<Report name=\"GlobalScriptVar\">"
        "<Script><![CDATA[base = 10]]></Script>"
        "<Page width=\"595\" height=\"842\">"
        "<Data geometry=\"0,0,515,24\" datasource=\"rows\">"
        "<Text geometry=\"0,0,100,24\" content=\"$E{base + $D{qty}}\"/>"
        "</Data>"
        "<DataFooter geometry=\"0,0,515,24\">"
        "<Text geometry=\"0,0,100,24\" content=\"$E{base + $S{sum(qty)}}\"/>"
        "</DataFooter>"
        "</Page>"
        "</Report>";
    CHECK(build_from_xml(xml, model, error));

    std::vector<scheda::string> texts;
    CHECK(render_texts(model, texts, error));
    // Row items: base+qty = 12 and 15; footer: base+sum = 10+7 = 17.
    CHECK_EQ(texts.size(), 3u);
    CHECK_STR(texts[0], "12");
    CHECK_STR(texts[1], "15");
    CHECK_STR(texts[2], "17");

    return suite_summary("test_global_script_variable");
}

int test_global_script_error_location()
{
    // A syntax error in a global script aborts layout and is attributed to
    // the script's document position so the author knows which one broke.
    scheda::report_model model;
    scheda::string error;
    const char *xml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
        "<Report name=\"GlobalScriptErr\">"
        "<Script><![CDATA[function ok(x) { x + 1 }]]></Script>"
        "<Script><![CDATA[function broken( {]]></Script>"
        "<Page width=\"595\" height=\"842\">"
        "<Data geometry=\"0,0,515,24\" datasource=\"rows\">"
        "<Text geometry=\"0,0,100,24\" content=\"x\"/>"
        "</Data>"
        "</Page>"
        "</Report>";
    CHECK(build_from_xml(xml, model, error));

    std::vector<scheda::string> texts;
    CHECK(!render_texts(model, texts, error));
    CHECK(error.find("global script #2") != scheda::string::npos);

    return suite_summary("test_global_script_error_location");
}

int test_global_script_xml_roundtrip()
{
    // Round-trip preserves the raw script text; a "]]>" inside the body is
    // split across two CDATA parts on write and rejoined on read.
    const scheda::string script = "function cmp(x) { x > 0 ? 'pos' : 'neg' }\n";
    const scheda::string tricky = "a = \"]]>\"; b = a;";

    scheda::report_model model;
    model.name = "RoundTrip";
    model.scripts.push_back(script);
    model.scripts.push_back(tricky);
    scheda::report_model model2;
    scheda::string error;

    scheda::string xml;
    CHECK(scheda::write_report_xml(model, xml));
    // The emitted CDATA must not contain a raw "]]>" that would terminate
    // the section early: it is split as "]]]]><![CDATA[>".
    CHECK(xml.find("]]]]><![CDATA[>") != scheda::string::npos);

    CHECK(scheda::read_report_xml(xml, model2, error));
    CHECK_EQ(model2.scripts.size(), 2u);
    CHECK_STR(model2.scripts[0], script);
    CHECK_STR(model2.scripts[1], tricky);

    return suite_summary("test_global_script_xml_roundtrip");
}

int test_global_script_json_roundtrip()
{
    // The JSON model carries scripts as a string array and reads them back.
    scheda::report_model model;
    model.name = "JsonRoundTrip";
    model.scripts.push_back("function f(x) { x * 3 }");
    model.scripts.push_back("k = 1");

    scheda::json_value v;
    scheda::model_to_json(model, v);
    const scheda::string json = scheda::json_write(v);

    scheda::report_model model2;
    scheda::string error;
    CHECK(scheda::model_from_json(v, model2, error));
    CHECK_EQ(model2.scripts.size(), 2u);
    CHECK_STR(model2.scripts[0], "function f(x) { x * 3 }");
    CHECK_STR(model2.scripts[1], "k = 1");

    // The serialised form contains the scripts array.
    CHECK(json.find("\"scripts\"") != scheda::string::npos);

    return suite_summary("test_global_script_json_roundtrip");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_global_script_function();
    fails += test_global_script_variable();
    fails += test_global_script_error_location();
    fails += test_global_script_xml_roundtrip();
    fails += test_global_script_json_roundtrip();
    printf("test_global_scripts: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
