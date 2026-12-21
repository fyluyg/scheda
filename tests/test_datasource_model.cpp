//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_datasource_model.cpp
/// \brief       Tests for the in-memory model data source C ABI
///              (sc_report_add_datasource_model + sc_datasource_model_add_row
///              / sc_datasource_model_add_row_json): typed column schema,
///              text/number/bool parsing, JSON rows, aggregation over
///              numeric columns and error paths.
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

#include "scheda.h"

#include <string>
#include <vector>

namespace {

/// Minimal template: a Data band expanding name/qty/active per row plus a
/// ReportFooter grand total over qty.
const char *k_template = R"(<?xml version="1.0" encoding="UTF-8"?>
<Report name="ModelData">
  <Page width="595" height="842" marginLeft="40" marginTop="40"
        marginRight="40" marginBottom="40">
    <Data geometry="0,0,400,24" datasource="items">
      <Text geometry="0,0,150,24" content="$D{name}"/>
      <Text geometry="160,0,80,24" content="$D{qty}"/>
      <Text geometry="250,0,80,24" content="$D{active}"/>
    </Data>
    <ReportFooter geometry="0,0,400,24">
      <Text geometry="0,0,200,24" content="$V{sum(qty)}"/>
    </ReportFooter>
  </Page>
</Report>
)";

/// Open a report with the template above and register the 3-column model
/// source. The caller fills rows afterwards.
sc_report_t make_report_with_model()
{
    sc_report_t report = sc_report_open();
    if (report == nullptr)
        return nullptr;
    if (sc_report_load_string(report, k_template, 0) != SC_OK)
    {
        sc_report_close(report);
        return nullptr;
    }
    const sc_datasource_column_t cols[] = {
        {"name", SC_COL_STRING},
        {"qty", SC_COL_NUMBER},
        {"active", SC_COL_BOOL},
    };
    if (sc_report_add_datasource_model(report, "items", cols, 3) != SC_OK)
    {
        sc_report_close(report);
        return nullptr;
    }
    return report;
}

/// Collect the plain text of every placed text on the first page.
std::vector<std::string> page_texts(sc_report_t report)
{
    std::vector<std::string> texts;
    sc_page_t page = sc_report_page(report, 0);
    if (page == nullptr)
        return texts;
    const int n = sc_page_text_count(page);
    for (int i = 0; i < n; ++i)
    {
        sc_page_text_t t;
        sc_page_text_at(page, i, &t);
        texts.push_back(t.text != nullptr ? t.text : "");
    }
    return texts;
}

int test_model_typed_rows()
{
    sc_report_t report = make_report_with_model();
    CHECK(report != nullptr);
    CHECK_STR(sc_report_datasource_name(report), "items");

    const char *r0[] = {"Alice", "3", "true"};
    const char *r1[] = {"Bob", "4.5", "false"};
    const char *r2[] = {"Carol", "7", "true"};
    CHECK_EQ(sc_datasource_model_add_row(report, "items", r0, 3), 0);
    CHECK_EQ(sc_datasource_model_add_row(report, "items", r1, 3), 1);
    CHECK_EQ(sc_datasource_model_add_row(report, "items", r2, 3), 2);

    CHECK_EQ(sc_report_render(report), SC_OK);
    CHECK_EQ(sc_report_page_count(report), 1);

    const std::vector<std::string> texts = page_texts(report);
    CHECK_EQ(texts.size(), 10u); // 3 rows x 3 columns + 1 footer total
    CHECK_STR(texts[0], "Alice");
    CHECK_STR(texts[1], "3");    // number keeps its compact form
    CHECK_STR(texts[2], "true");
    CHECK_STR(texts[3], "Bob");
    CHECK_STR(texts[4], "4.5");
    CHECK_STR(texts[5], "false");
    CHECK_STR(texts[6], "Carol");
    CHECK_STR(texts[7], "7");
    CHECK_STR(texts[8], "true");
    CHECK_STR(texts[9], "14.5"); // sum over the numeric column

    sc_report_close(report);
    return suite_summary("test_model_typed_rows");
}

int test_model_json_rows_and_types()
{
    sc_report_t report = make_report_with_model();
    CHECK(report != nullptr);

    // JSON rows keep their native types: qty stays a number, so the
    // aggregate over 3 + 9.25 sums to 12.25.
    CHECK_EQ(sc_datasource_model_add_row_json(
                 report, "items",
                 R"({"name":"Dave","qty":9.25,"active":true,"extra":"x"})",
                 0),
             0);
    // Missing columns become empty; unknown columns are ignored.
    CHECK_EQ(sc_datasource_model_add_row_json(report, "items",
                                              R"({"name":"Eve"})", 0),
             1);
    // A length-bounded payload must parse identically.
    const char *row = R"({"name":"Frank","qty":2.5})";
    CHECK_EQ(sc_datasource_model_add_row_json(report, "items", row, 26), 2);

    CHECK_EQ(sc_report_render(report), SC_OK);
    const std::vector<std::string> texts = page_texts(report);
    CHECK_EQ(texts.size(), 10u);
    CHECK_STR(texts[0], "Dave");
    CHECK_STR(texts[1], "9.25");
    CHECK_STR(texts[2], "true");
    CHECK_STR(texts[3], "Eve");
    CHECK_STR(texts[4], "");
    CHECK_STR(texts[5], "");
    CHECK_STR(texts[6], "Frank");
    CHECK_STR(texts[7], "2.5");
    CHECK_STR(texts[8], "");
    CHECK_STR(texts[9], "11.75");

    sc_report_close(report);
    return suite_summary("test_model_json_rows_and_types");
}

int test_model_errors()
{
    sc_report_t report = make_report_with_model();
    CHECK(report != nullptr);

    // Registration argument checks.
    CHECK_EQ(sc_report_add_datasource_model(nullptr, "x", nullptr, 0),
             SC_ERR_INVALID_ARG);
    CHECK_EQ(sc_report_add_datasource_model(report, "", nullptr, 0),
             SC_ERR_INVALID_ARG);
    const sc_datasource_column_t bad[] = {{"", SC_COL_STRING}};
    CHECK_EQ(sc_report_add_datasource_model(report, "bad", bad, 1),
             SC_ERR_INVALID_ARG);

    // Appending to an unregistered / non-model source.
    const char *vals[] = {"a"};
    CHECK(sc_datasource_model_add_row(report, "nope", vals, 1) < 0);
    const char *json_rows =
        R"([{"name":"x","qty":1,"active":true}])";
    CHECK_EQ(sc_report_add_datasource_json(report, "jsonkind", json_rows, 0),
             SC_OK);
    CHECK(sc_datasource_model_add_row(report, "jsonkind", vals, 1) < 0);

    // Row shape errors: too many values, bad number, bad bool.
    const char *many[] = {"a", "b", "c", "d"};
    CHECK_EQ(sc_datasource_model_add_row(report, "items", many, 4),
             SC_ERR_INVALID_ARG);
    const char *bad_number[] = {"a", "not-a-number", "true"};
    CHECK_EQ(sc_datasource_model_add_row(report, "items", bad_number, 3),
             SC_ERR_INVALID_ARG);
    const char *bad_bool[] = {"a", "1", "maybe"};
    CHECK_EQ(sc_datasource_model_add_row(report, "items", bad_bool, 3),
             SC_ERR_INVALID_ARG);

    // JSON row errors: malformed JSON, non-object shape.
    CHECK_EQ(sc_datasource_model_add_row_json(report, "items", "{oops", 0),
             SC_ERR_PARSE);
    CHECK_EQ(sc_datasource_model_add_row_json(report, "items", "[1,2]", 0),
             SC_ERR_PARSE);
    CHECK_EQ(sc_datasource_model_add_row_json(report, "items", nullptr, 0),
             SC_ERR_INVALID_ARG);

    // Failed injections must not have appended rows: still renderable with
    // zero rows and the sum aggregates to 0.
    CHECK_EQ(sc_report_render(report), SC_OK);
    const std::vector<std::string> texts = page_texts(report);
    CHECK_EQ(texts.size(), 1u);
    CHECK_STR(texts[0], "0");

    sc_report_close(report);
    return suite_summary("test_model_errors");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_model_typed_rows();
    fails += test_model_json_rows_and_types();
    fails += test_model_errors();
    printf("test_datasource_model: %d test(s) failed\n", fails);
    return fails != 0 ? 1 : 0;
}
