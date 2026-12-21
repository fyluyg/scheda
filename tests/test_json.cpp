//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_json.cpp
/// \brief       Tests for the minimal JSON parser and JSON data source.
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

#include "data/json.hpp"
#include "scheda.h"

namespace {

int test_json_parse_scalars()
{
    scheda::json_value v;
    scheda::string error;

    CHECK(scheda::json_parse("null", v, error));
    CHECK(v.is_null());

    CHECK(scheda::json_parse("true", v, error));
    CHECK(v.type == scheda::json_value::kind::boolean);
    CHECK(v.boolean);

    CHECK(scheda::json_parse("-12.5e2", v, error));
    CHECK(v.type == scheda::json_value::kind::number);
    CHECK_NEAR(v.number, -1250.0, 1e-9);

    CHECK(scheda::json_parse("\"hi\\n\\u0041\"", v, error));
    CHECK(v.type == scheda::json_value::kind::string);
    CHECK_STR(v.string_value, "hi\nA");

    // Surrogate pair U+1F600 (grinning face) = F0 9F 98 80.
    CHECK(scheda::json_parse("\"\\uD83D\\uDE00\"", v, error));
    CHECK_STR(v.string_value, "\xF0\x9F\x98\x80");

    return suite_summary("test_json_parse_scalars");
}

int test_json_parse_containers()
{
    scheda::json_value v;
    scheda::string error;

    CHECK(scheda::json_parse("[1,2,3]", v, error));
    CHECK(v.is_array());
    CHECK_EQ(v.array.size(), 3u);
    CHECK_NEAR(v.array[1].number, 2.0, 1e-9);

    CHECK(scheda::json_parse("{\"a\":1,\"b\":[true,null]}", v, error));
    CHECK(v.is_object());
    CHECK_EQ(v.object.size(), 2u);
    const scheda::json_value *b = v.find("b");
    CHECK(b != nullptr);
    CHECK(b->is_array());
    CHECK_EQ(b->array.size(), 2u);
    CHECK(b->array[0].boolean);

    return suite_summary("test_json_parse_containers");
}

int test_json_parse_errors()
{
    scheda::json_value v;
    scheda::string error;

    CHECK(!scheda::json_parse("", v, error));
    CHECK(!scheda::json_parse("{", v, error));
    CHECK(!scheda::json_parse("[1,]", v, error));
    CHECK(!scheda::json_parse("{\"a\":}", v, error));
    CHECK(!scheda::json_parse("\"unterminated", v, error));
    CHECK(!scheda::json_parse("01", v, error));
    CHECK(!scheda::json_parse("true false", v, error));

    return suite_summary("test_json_parse_errors");
}

const char *k_template =
    "<Report name=\"JsonTest\"><Page width=\"595\" height=\"842\">"
    "<Data geometry=\"0,0,515,24\" datasource=\"customers\">"
    "<Text geometry=\"0,0,300,24\" content=\"$D{name}\"/>"
    "</Data></Page></Report>";

int test_json_datasource()
{
    sc_report_t r = sc_report_open();
    CHECK(r != nullptr);

    const char *json =
        "[{\"name\":\"Alice\",\"qty\":2},{\"name\":\"Bob\",\"qty\":3}]";

    CHECK(sc_report_load_string(r, k_template, 0) == SC_OK);
    CHECK(sc_report_add_datasource_json(r, "customers", json, 0) == SC_OK);
    CHECK(sc_report_render(r) == SC_OK);
    CHECK(sc_report_page_count(r) >= 1);

    // Malformed JSON is rejected with SC_ERR_PARSE.
    CHECK(sc_report_add_datasource_json(r, "bad", "{not json", 0) ==
          SC_ERR_PARSE);

    // A non array/object shape is rejected.
    CHECK(sc_report_add_datasource_json(r, "bad", "42", 0) == SC_ERR_PARSE);

    sc_report_close(r);
    return suite_summary("test_json_datasource");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_json_parse_scalars();
    fails += test_json_parse_containers();
    fails += test_json_parse_errors();
    fails += test_json_datasource();
    printf("test_json: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
