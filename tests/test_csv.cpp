//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_csv.cpp
/// \brief       Tests for the RFC 4180 CSV parser and CSV data source.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-15
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-15 | 0.1.0 | fylu | Initial version
//********************************************************************
#include "test_framework.hpp"

#include "data/csv.hpp"
#include "scheda.h"

#include <cstdio>
#include <cstring>

namespace {

int test_csv_parse_basic()
{
    scheda::csv_row_source src;
    scheda::string error;
    CHECK(src.parse("name,phone,city\n"
                    "Alice,+1 555 0100,New York\n"
                    "Bob,+1 555 0142,London\n",
                    true, error));
    CHECK_STR(error, "");

    const std::vector<scheda::string> cols = src.columns();
    CHECK_EQ(cols.size(), 3u);
    CHECK_STR(cols[0], "name");
    CHECK_STR(cols[2], "city");

    CHECK(src.next());
    CHECK_STR(src.value("name"), "Alice");
    CHECK_STR(src.value("city"), "New York");
    CHECK(src.next());
    CHECK_STR(src.value("name"), "Bob");
    CHECK(!src.next());

    // rewind restarts the cursor for a second render pass.
    src.rewind();
    CHECK(src.next());
    CHECK_STR(src.value("name"), "Alice");

    // Unknown columns read as "".
    CHECK_STR(src.value("nope"), "");

    return suite_summary("test_csv_parse_basic");
}

int test_csv_parse_quoting()
{
    scheda::csv_row_source src;
    scheda::string error;
    // Embedded commas, escaped quotes and an embedded newline inside a
    // quoted field; CRLF and LF line endings mixed.
    CHECK(src.parse("name,note\r\n"
                    "Alice,\"likes \"\"pie\"\", a lot\"\n"
                    "\"Bob\",\"line 1\nline 2\"\n",
                    true, error));
    CHECK_STR(error, "");

    CHECK(src.next());
    CHECK_STR(src.value("name"), "Alice");
    CHECK_STR(src.value("note"), "likes \"pie\", a lot");
    CHECK(src.next());
    CHECK_STR(src.value("name"), "Bob");
    CHECK_STR(src.value("note"), "line 1\nline 2");

    // Empty quoted fields stay empty but present.
    scheda::csv_row_source s2;
    CHECK(s2.parse("a,b\n\"\",x\n", true, error));
    CHECK(s2.next());
    CHECK_STR(s2.value("a"), "");

    return suite_summary("test_csv_parse_quoting");
}

int test_csv_headerless()
{
    scheda::csv_row_source src;
    scheda::string error;
    CHECK(src.parse("Alice,42\nBob,7\n", false, error));

    const std::vector<scheda::string> cols = src.columns();
    CHECK_EQ(cols.size(), 2u);
    CHECK_STR(cols[0], "c0");
    CHECK_STR(cols[1], "c1");

    CHECK(src.next());
    CHECK_STR(src.value("c0"), "Alice");
    CHECK_STR(src.value("c1"), "42");

    return suite_summary("test_csv_headerless");
}

int test_csv_ragged_records()
{
    scheda::csv_row_source src;
    scheda::string error;
    // A wider record is truncated to the header width; a narrower one
    // reads its missing trailing fields as "".
    CHECK(src.parse("a,b,c\n1,2,3,4,5\nx,y\n", true, error));
    CHECK(src.next());
    CHECK_STR(src.value("a"), "1");
    CHECK_STR(src.value("c"), "3");
    CHECK(src.next());
    CHECK_STR(src.value("a"), "x");
    CHECK_STR(src.value("b"), "y");
    CHECK_STR(src.value("c"), "");
    return suite_summary("test_csv_ragged_records");
}

int test_csv_bom_and_edges()
{
    scheda::csv_row_source src;
    scheda::string error;
    // UTF-8 BOM + CRLF + no trailing newline on the last record.
    CHECK(src.parse("\xEF\xBB\xBFname,age\r\nAnn,30\r\nBen,40",
                    true, error));
    CHECK(src.next());
    CHECK_STR(src.value("name"), "Ann");
    CHECK(src.next());
    CHECK_STR(src.value("name"), "Ben");
    CHECK(!src.next());

    // Empty text yields a source with no columns and no rows.
    scheda::csv_row_source empty;
    CHECK(empty.parse("", true, error));
    CHECK(!empty.next());
    CHECK_EQ(empty.columns().size(), 0u);

    // A header-only file has columns but no data rows.
    scheda::csv_row_source header_only;
    CHECK(header_only.parse("a,b\n", true, error));
    CHECK(!header_only.next());
    CHECK_EQ(header_only.columns().size(), 2u);

    return suite_summary("test_csv_bom_and_edges");
}

int test_csv_parse_errors()
{
    scheda::csv_row_source src;
    scheda::string error;

    CHECK(!src.parse("a,b\n\"unterminated,c\n", true, error));
    CHECK(has(error, "line 2"));

    CHECK(!src.parse("a,b\n\"x\" junk,c\n", true, error));
    CHECK(has(error, "line 2"));

    // Failure resets the source: no stale rows survive.
    CHECK(!src.next());
    CHECK_EQ(src.columns().size(), 0u);

    return suite_summary("test_csv_parse_errors");
}

const char *k_template =
    "<Report name=\"CsvTest\"><Page width=\"595\" height=\"842\">"
    "<Data geometry=\"0,0,515,24\" datasource=\"customers\">"
    "<Text geometry=\"0,0,300,24\" content=\"$D{name}\"/>"
    "<Text geometry=\"300,0,200,24\" content=\"$D{city}\"/>"
    "</Data></Page></Report>";

const char *k_template_headerless =
    "<Report name=\"CsvTest\"><Page width=\"595\" height=\"842\">"
    "<Data geometry=\"0,0,515,24\" datasource=\"customers\">"
    "<Text geometry=\"0,0,300,24\" content=\"$D{c0}\"/>"
    "</Data></Page></Report>";

/// Write `text` next to the test binary and load it through the C ABI.
int test_csv_datasource()
{
    const char *path = "test_csv_tmp.csv";
    {
        FILE *f = std::fopen(path, "wb");
        CHECK(f != nullptr);
        if (f == nullptr)
            return suite_summary("test_csv_datasource");
        std::fputs("name,city\n"
                   "\"Alice Smith\",\"New York, NY\"\n"
                   "Bob Jones,London\n",
                   f);
        std::fclose(f);
    }

    sc_report_t r = sc_report_open();
    CHECK(r != nullptr);
    CHECK(sc_report_load_string(r, k_template, 0) == SC_OK);
    CHECK(sc_report_add_datasource_csv_file(r, "customers", path, 1) == SC_OK);
    CHECK(sc_report_render(r) == SC_OK);
    CHECK(sc_report_page_count(r) >= 1);

    const char *svg = nullptr;
    CHECK(sc_report_export_svg_string(r, 0, &svg) == SC_OK);
    CHECK(svg != nullptr);
    CHECK(has(svg, "Alice Smith"));
    CHECK(has(svg, "New York, NY"));

    // Headerless mode addresses columns as c0, c1, ... .
    CHECK(sc_report_load_string(r, k_template_headerless, 0) == SC_OK);
    CHECK(sc_report_add_datasource_csv_file(r, "customers", path, 0) == SC_OK);
    CHECK(sc_report_render(r) == SC_OK);
    CHECK(sc_report_export_svg_string(r, 0, &svg) == SC_OK);
    CHECK(has(svg, "Alice Smith"));

    // A missing file reports IO; a malformed one reports PARSE.
    CHECK(sc_report_add_datasource_csv_file(r, "x", "no_such_file.csv", 1) ==
          SC_ERR_IO);
    {
        FILE *f = std::fopen("test_csv_bad.csv", "wb");
        CHECK(f != nullptr);
        if (f != nullptr)
        {
            std::fputs("a,b\n\"oops\n", f);
            std::fclose(f);
        }
    }
    CHECK(sc_report_add_datasource_csv_file(r, "x", "test_csv_bad.csv", 1) ==
          SC_ERR_PARSE);
    CHECK(has(sc_report_last_error(r), "line 2"));

    sc_report_close(r);
    std::remove("test_csv_tmp.csv");
    std::remove("test_csv_bad.csv");
    return suite_summary("test_csv_datasource");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_csv_parse_basic();
    fails += test_csv_parse_quoting();
    fails += test_csv_headerless();
    fails += test_csv_ragged_records();
    fails += test_csv_bom_and_edges();
    fails += test_csv_parse_errors();
    fails += test_csv_datasource();
    printf("test_csv: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
