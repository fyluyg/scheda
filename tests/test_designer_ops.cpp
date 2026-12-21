//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_designer_ops.cpp
/// \brief       Solidified designer-op smoke assertions: duplicateItem
///              deep copy + offset, hdistribute/vdistribute even spacing,
///              scatter chart rendering across backends, the demo seed
///              data policy (SubDetail sources, per-source numeric
///              columns, registered sources never overwritten), and the
///              connections/queries editing contract (set/remove ops
///              behind the designer data panel's Apply/Delete buttons).
///
///              Originally verified through the designer HTTP API
///              (smoke scripts); re-hosted here on the model / C ABI
///              level so CTest covers them without a running service.
///
/// \version     v0.1.2
/// \author      fylu
/// \date        2026-12-14
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-14 | 0.1.0 | fylu | Initial version
/// 2026-12-18 | 0.1.1 | fylu | Temp paths folded into common/plat/plat_util.hpp
/// 2026-12-18 | 0.1.2 | fylu | read_file folded into
///                            common/plat/plat_util.hpp
//********************************************************************
#include "test_framework.hpp"

#include "scheda.h"

#include "backends/chart_render.hpp"
#include "data/json.hpp"
#include "demo/dir_util.hpp"
#include "model/report.hpp"
#include "model/report_json.hpp"
#include "plat/plat_util.hpp"
#include "xml/report_xml.hpp"

#include <string>
#include <vector>

#ifndef SCHEDA_SOURCE_DIR
#define SCHEDA_SOURCE_DIR ".."
#endif

namespace {

const char *k_golden = SCHEDA_SOURCE_DIR "/samples/42_golden/42_golden.xml";

/// SubDetail template used by the seed tests (mirrors the designer smoke):
/// the SubDetail band owns source "d1" without a nested Data band, its
/// header references $D{col_a} and $D{total}, and ReportFooter aggregates
/// $S{sum(total)} over the main source.
const char *k_subdetail = R"(<?xml version="1.0" encoding="UTF-8"?>
<Report name="SubDetailSeed">
  <Page width="595" height="842">
    <Data geometry="0,0,515,30" datasource="main">
      <Text geometry="0,0,200,30" content="$D{total}"/>
    </Data>
    <ReportFooter geometry="0,0,515,20">
      <Text geometry="0,0,200,20" content="$S{sum(total)}"/>
    </ReportFooter>
    <SubDetailBand datasource="d1">
      <SubDetailHeader geometry="0,0,515,20">
        <Text geometry="0,0,200,20" content="$D{col_a} $D{total}"/>
      </SubDetailHeader>
    </SubDetailBand>
  </Page>
</Report>)";

/// Index of the first band of type `t` (used to build item paths).
int band_index(const scheda::report_model &m, scheda::band_type t)
{
    for (std::size_t i = 0; i < m.page_.bands.size(); ++i)
        if (m.page_.bands[i]->type == t)
            return static_cast<int>(i);
    return -1;
}

int test_duplicate_item()
{
    scheda::report_model model;
    std::string xml, error;
    CHECK(scheda::plat::read_file(k_golden, xml));
    CHECK(scheda::read_report_xml(xml, model, error));

    const int di = band_index(model, scheda::band_type::data);
    CHECK(di >= 0);
    const int hi = band_index(model, scheda::band_type::page_header);
    CHECK(hi >= 0);

    // Duplicate the first Data item: deep copy offset by +10,+10, inserted
    // right after the source.
    const std::string src_path =
        "page.bands[" + std::to_string(di) + "].items[0]";
    const scheda::item &src = *model.page_.bands[di]->items[0];
    std::string new_path;
    CHECK(scheda::model_duplicate_item(model, src_path, new_path, error));
    CHECK_STR(new_path, "page.bands[" + std::to_string(di) + "].items[1]");
    CHECK_EQ(model.page_.bands[di]->items.size(), 4u);

    const scheda::item &dup = *model.page_.bands[di]->items[1];
    CHECK_STR(dup.kind(), src.kind());
    CHECK_NEAR(dup.geometry.x, src.geometry.x + 10.0, 0.001);
    CHECK_NEAR(dup.geometry.y, src.geometry.y + 10.0, 0.001);
    CHECK_NEAR(dup.geometry.w, src.geometry.w, 0.001);
    CHECK_NEAR(dup.geometry.h, src.geometry.h, 0.001);
    // Content deep-copied (not aliased): the text must survive.
    const auto *src_text = dynamic_cast<const scheda::text_item *>(&src);
    const auto *dup_text = dynamic_cast<const scheda::text_item *>(&dup);
    CHECK(src_text != nullptr && dup_text != nullptr);
    CHECK_STR(dup_text->content, src_text->content);

    // Duplicating a barcode keeps its kind and value.
    const scheda::item &bc = *model.page_.bands[hi]->items[2];
    CHECK_STR(bc.kind(), "Barcode");
    const std::string bc_path =
        "page.bands[" + std::to_string(hi) + "].items[2]";
    CHECK(scheda::model_duplicate_item(model, bc_path, new_path, error));
    CHECK_STR(new_path, "page.bands[" + std::to_string(hi) + "].items[3]");
    const scheda::item &bc_dup = *model.page_.bands[hi]->items[3];
    CHECK_STR(bc_dup.kind(), "Barcode");
    const auto *bc_src = dynamic_cast<const scheda::barcode_item *>(&bc);
    const auto *bc_cpy = dynamic_cast<const scheda::barcode_item *>(&bc_dup);
    CHECK(bc_src != nullptr && bc_cpy != nullptr);
    CHECK_STR(bc_cpy->value, bc_src->value);

    return suite_summary("test_duplicate_item");
}

int test_distribute()
{
    // hdistribute: outer items stay put, centres at equal intervals.
    {
        scheda::report_model model;
        std::string xml, error;
        CHECK(scheda::plat::read_file(k_golden, xml));
        CHECK(scheda::read_report_xml(xml, model, error));
        const int di = band_index(model, scheda::band_type::data);
        const std::string b = "page.bands[" + std::to_string(di) + "]";
        const std::vector<scheda::string> paths = {
            b + ".items[0]", b + ".items[1]", b + ".items[2]"};
        CHECK(scheda::model_align_items(model, paths, "hdistribute", error));

        const auto &its = model.page_.bands[di]->items;
        // Sorted by centre: Image c=30, Text0 c=90 -> moved, Text1 c=275.
        const double c0 = its[2]->geometry.x + its[2]->geometry.w / 2.0;
        const double c1 = its[0]->geometry.x + its[0]->geometry.w / 2.0;
        const double c2 = its[1]->geometry.x + its[1]->geometry.w / 2.0;
        CHECK_NEAR(c0, 30.0, 0.001);
        CHECK_NEAR(c2, 275.0, 0.001);
        CHECK_NEAR(c1 - c0, c2 - c1, 0.001);
        CHECK(c1 > c0);
        // Outermost items never moved.
        CHECK_NEAR(its[2]->geometry.x, 0.0, 0.001);
        CHECK_NEAR(its[1]->geometry.x, 190.0, 0.001);
    }
    // vdistribute: same invariant along y.
    {
        scheda::report_model model;
        std::string xml, error;
        CHECK(scheda::plat::read_file(k_golden, xml));
        CHECK(scheda::read_report_xml(xml, model, error));
        const int di = band_index(model, scheda::band_type::data);
        const std::string b = "page.bands[" + std::to_string(di) + "]";
        const std::vector<scheda::string> paths = {
            b + ".items[0]", b + ".items[1]", b + ".items[2]"};
        CHECK(scheda::model_align_items(model, paths, "vdistribute", error));

        const auto &its = model.page_.bands[di]->items;
        // Sorted by centre: the two Texts c=11, Image c=46 stays last.
        const double c_last = its[2]->geometry.y + its[2]->geometry.h / 2.0;
        CHECK_NEAR(c_last, 46.0, 0.001);
        // The moved text sits at the midpoint 28.5 -> y = 28.5 - 11.
        const double y0 = its[0]->geometry.y;
        const double y1 = its[1]->geometry.y;
        const bool mid_ok = std::abs(y0 - 17.5) < 0.001 ||
                            std::abs(y1 - 17.5) < 0.001;
        CHECK(mid_ok);
        // Outermost items never moved.
        CHECK_NEAR(its[2]->geometry.y, 26.0, 0.001);
        CHECK((std::abs(y0 - 0.0) < 0.001 || std::abs(y1 - 0.0) < 0.001));
    }
    return suite_summary("test_distribute");
}

int test_scatter_chart()
{
    const std::string dir =
        scheda::plat::join(scheda::plat::temp_dir(), "scheda_test_ops");
    CHECK(scheda::demo::ensure_dir(dir));

    sc_report_t report = sc_report_open();
    CHECK(report != nullptr);
    std::string xml;
    CHECK(scheda::plat::read_file(k_golden, xml));
    CHECK_EQ(sc_report_load_string(report, xml.c_str(), xml.size()), SC_OK);

    // Switch the ReportFooter chart to scatter through the designer prop
    // API (the same call the web client issues). 42_golden bands: 0=PageHeader,
    // 1=Data, 2=ReportFooter, 3=PageFooter.
    CHECK_EQ(sc_model_set_prop(report, "page.bands[2].items[0]", "type",
                               "scatter"),
             SC_OK);

    // Register the rows the template references.
    CHECK_EQ(sc_report_add_datasource_json(
                 report, "golden",
                 "[{\"item\":\"alpha\",\"amount\":3},"
                 "{\"item\":\"beta\",\"amount\":7}]",
                 0),
             SC_OK);
    CHECK_EQ(sc_report_render(report), SC_OK);
    CHECK(sc_report_page_count(report) >= 1);

    CHECK_EQ(sc_report_export_svg(report, dir.c_str(), "ops"), SC_OK);
    CHECK_EQ(sc_report_export_html(
                 report, scheda::plat::join(dir, "ops.html").c_str()),
             SC_OK);
    CHECK_EQ(sc_report_export_png(report, dir.c_str(), 96, "ops"), SC_OK);
    CHECK_EQ(sc_report_export_pdf(
                 report, scheda::plat::join(dir, "ops.pdf").c_str()),
             SC_OK);

    // The scatter marks appear in the vector backends (shared renderer).
    std::string svg;
    CHECK(scheda::plat::read_file(scheda::plat::join(dir, "ops_1.svg"), svg));
    CHECK(svg.find("<circle") != std::string::npos);
    std::string html;
    CHECK(scheda::plat::read_file(scheda::plat::join(dir, "ops.html"), html));
    CHECK(html.find("<circle") != std::string::npos);

    // The raster/print backends exported a non-trivial file.
    {
        std::string png;
        CHECK(scheda::plat::read_file(scheda::plat::join(dir, "ops_1.png"), png));
        CHECK(png.size() > 100u);
    }
    {
        std::string pdf;
        CHECK(scheda::plat::read_file(scheda::plat::join(dir, "ops.pdf"), pdf));
        CHECK(pdf.size() > 100u);
    }
    sc_report_close(report);
    return suite_summary("test_scatter_chart");
}

/// Parse the seed snapshot JSON and return the rows array for `source`.
bool seed_rows(const char *json, const char *source,
               scheda::json_value &rows)
{
    scheda::json_value snap;
    std::string error;
    if (!scheda::json_parse(json, snap, error) || !snap.is_object())
        return false;
    const scheda::json_value *sources = snap.find("sources");
    if (sources == nullptr || !sources->is_object())
        return false;
    const scheda::json_value *text = sources->find(source);
    if (text == nullptr || text->type != scheda::json_value::kind::string)
        return false;
    if (!scheda::json_parse(text->string_value, rows, error))
        return false;
    return rows.is_array();
}

int test_seed_subdetail()
{
    sc_report_t report = sc_report_open();
    CHECK(report != nullptr);
    CHECK_EQ(sc_report_load_string(report, k_subdetail, 0), SC_OK);

    const char *snap = sc_report_seed_demo_data(report);
    CHECK(snap != nullptr);

    // The SubDetail source is seeded even without a nested Data band.
    scheda::json_value main_rows, d1_rows;
    CHECK(seed_rows(snap, "main", main_rows));
    CHECK(seed_rows(snap, "d1", d1_rows));
    CHECK_EQ(main_rows.array.size(), 3u);
    CHECK_EQ(d1_rows.array.size(), 3u);

    // total is numeric in the main source (aggregate argument) ...
    const scheda::json_value *total = main_rows.array[0].find("total");
    CHECK(total != nullptr &&
          total->type == scheda::json_value::kind::number);
    // ... but stays a string in d1 (per-source numeric columns).
    const scheda::json_value *d1_col = d1_rows.array[0].find("col_a");
    const scheda::json_value *d1_total = d1_rows.array[0].find("total");
    CHECK(d1_col != nullptr &&
          d1_col->type == scheda::json_value::kind::string);
    CHECK(d1_total != nullptr &&
          d1_total->type == scheda::json_value::kind::string);

    sc_report_close(report);
    return suite_summary("test_seed_subdetail");
}

int test_seed_skips_registered()
{
    const std::string dir =
        scheda::plat::join(scheda::plat::temp_dir(), "scheda_test_ops");
    CHECK(scheda::demo::ensure_dir(dir));

    sc_report_t report = sc_report_open();
    CHECK(report != nullptr);
    std::string xml;
    CHECK(scheda::plat::read_file(k_golden, xml));
    CHECK_EQ(sc_report_load_string(report, xml.c_str(), xml.size()), SC_OK);

    // A user-registered source must win over demo rows.
    CHECK_EQ(sc_report_add_datasource_json(
                 report, "golden",
                 "[{\"item\":\"CUSTOM-X\",\"amount\":1}]", 0),
             SC_OK);

    const char *snap = sc_report_seed_demo_data(report);
    CHECK(snap != nullptr);
    // The registered source is skipped: the snapshot has no "golden" key.
    scheda::json_value parsed;
    std::string error;
    CHECK(scheda::json_parse(snap, parsed, error));
    const scheda::json_value *sources = parsed.find("sources");
    CHECK(sources != nullptr);
    CHECK(sources->find("golden") == nullptr);

    CHECK_EQ(sc_report_render(report), SC_OK);
    CHECK_EQ(sc_report_export_svg(report, dir.c_str(), "seed"), SC_OK);

    std::string svg;
    CHECK(scheda::plat::read_file(scheda::plat::join(dir, "seed_1.svg"), svg));
    CHECK(svg.find("CUSTOM-X") != std::string::npos);
    CHECK(svg.find("item-1") == std::string::npos);

    sc_report_close(report);
    return suite_summary("test_seed_skips_registered");
}

/// sc_report_eval: expression evaluation over the report context —
/// variables set through the C ABI, functions from global <Script>
/// blocks, error attribution and buffer truncation.
int test_report_eval()
{
    // 1. Variables only: set_variable seeds, eval reads them back.
    sc_report_t report = sc_report_open();
    CHECK(report != nullptr);
    CHECK_EQ(sc_report_set_variable(report, "a", "2"), SC_OK);
    CHECK_EQ(sc_report_set_variable(report, "b", "3"), SC_OK);
    char buf[64] = {};
    CHECK_EQ(sc_report_eval(report, "a + b", buf, sizeof(buf)), SC_OK);
    CHECK_STR(buf, "5");
    CHECK_EQ(sc_report_eval(report, "if(a > b, 'big', 'small')", buf,
                            sizeof(buf)), SC_OK);
    CHECK_STR(buf, "small");

    // 2. Global <Script> blocks register functions and seed variables
    //    for the eval context, exactly as during layout.
    sc_report_close(report);
    report = sc_report_open();
    const char *xml = R"(<?xml version="1.0" encoding="UTF-8"?>
<Report name="Eval"><Script><![CDATA[
function twice(x) { x * 2 }
seed = 7
]]></Script><Page width="595" height="842"></Page></Report>)";
    CHECK_EQ(sc_report_load_string(report, xml, 0), SC_OK);
    CHECK_EQ(sc_report_eval(report, "twice(seed)", buf, sizeof(buf)), SC_OK);
    CHECK_STR(buf, "14");
    CHECK_EQ(sc_report_eval(report, "twice(21)", buf, sizeof(buf)), SC_OK);
    CHECK_STR(buf, "42");

    // 3. Syntax errors report SC_ERR_PARSE with a message.
    CHECK_EQ(sc_report_eval(report, "1 +", buf, sizeof(buf)), SC_ERR_PARSE);
    CHECK(std::strlen(sc_report_last_error(report)) > 0);

    // 4. The result is truncated to the buffer and NUL-terminated.
    char tiny[4] = {};
    CHECK_EQ(sc_report_eval(report, "'abcdef'", tiny, sizeof(tiny)), SC_OK);
    CHECK_STR(tiny, "abc");

    // 5. Argument validation.
    CHECK_EQ(sc_report_eval(nullptr, "1", buf, sizeof(buf)),
             SC_ERR_INVALID_ARG);
    CHECK_EQ(sc_report_eval(report, nullptr, buf, sizeof(buf)),
             SC_ERR_INVALID_ARG);
    CHECK_EQ(sc_report_eval(report, "1", nullptr, sizeof(buf)),
             SC_ERR_INVALID_ARG);
    CHECK_EQ(sc_report_eval(report, "1", buf, 0), SC_ERR_INVALID_ARG);

    sc_report_close(report);
    return suite_summary("test_report_eval");
}

/// Connections & queries editing: the designer data panel's Apply /
/// Delete buttons exercise sc_model_set/remove_{connection,query}. The
/// designer used to save every field on change with no Apply button and
/// no test coverage at all; this solidifies the model-level contract
/// behind both forms (valid edits, error paths, model JSON round-trip).
int test_connections_queries()
{
    sc_report_t report = sc_report_open();
    CHECK(report != nullptr);

    // A full connection object round-trips into the model JSON.
    const char *conn_json =
        "{\"name\":\"db1\",\"driver\":\"sqlite\",\"path\":\"/tmp/a.db\","
        "\"host\":\"\",\"port\":0,\"user\":\"\",\"password\":\"\","
        "\"database\":\"\"}";
    CHECK_EQ(sc_model_set_connection(report, conn_json), SC_OK);

    // Error paths: non-object, empty name, unknown driver.
    CHECK_EQ(sc_model_set_connection(report, "\"not an object\""),
             SC_ERR_INVALID_ARG);
    CHECK(std::strlen(sc_report_last_error(report)) > 0);
    CHECK_EQ(sc_model_set_connection(report,
                                     "{\"driver\":\"sqlite\"}"),
             SC_ERR_INVALID_ARG);
    CHECK_EQ(sc_model_set_connection(report,
                                     "{\"name\":\"x\",\"driver\":\"oracle\"}"),
             SC_ERR_INVALID_ARG);

    // Port validation: NaN / out-of-range values are ignored (kept 0),
    // not blindly cast to unsigned.
    CHECK_EQ(sc_model_set_connection(report,
                                     "{\"name\":\"db2\",\"driver\":\"mariadb\","
                                     "\"port\":70000}"), SC_OK);

    // A query must reference an existing connection and carry SQL.
    const char *query_json =
        "{\"name\":\"q1\",\"connection\":\"db1\","
        "\"sql\":\"select * from t\"}";
    CHECK_EQ(sc_model_set_query(report, query_json), SC_OK);

    CHECK_EQ(sc_model_set_query(report, "\"not an object\""),
             SC_ERR_INVALID_ARG);
    CHECK_EQ(sc_model_set_query(report,
                                "{\"connection\":\"db1\",\"sql\":\"x\"}"),
             SC_ERR_INVALID_ARG);
    CHECK_EQ(sc_model_set_query(report,
                                "{\"name\":\"q2\",\"sql\":\"x\"}"),
             SC_ERR_INVALID_ARG);
    CHECK_EQ(sc_model_set_query(report,
                                "{\"name\":\"q2\",\"connection\":\"db1\"}"),
             SC_ERR_INVALID_ARG);

    // The model JSON carries both arrays with the edited values.
    {
        const char *mj = sc_report_model_json(report);
        CHECK(mj != nullptr);
        scheda::json_value m;
        std::string error;
        CHECK(scheda::json_parse(mj, m, error));
        const scheda::json_value *conns = m.find("connections");
        CHECK(conns != nullptr && conns->is_array());
        CHECK_EQ(conns->array.size(), 2u);
        const scheda::json_value *q = m.find("queries");
        CHECK(q != nullptr && q->is_array());
        CHECK_EQ(q->array.size(), 1u);
        const scheda::json_value *q0 = q->array[0].find("sql");
        CHECK(q0 != nullptr && q0->type == scheda::json_value::kind::string);
        CHECK_STR(q0->string_value.c_str(), "select * from t");
    }

    // Removal: existing entries go away, unknown names are errors.
    CHECK_EQ(sc_model_remove_query(report, "q1"), SC_OK);
    CHECK_EQ(sc_model_remove_query(report, "q1"), SC_ERR_INVALID_ARG);
    CHECK(std::strlen(sc_report_last_error(report)) > 0);
    CHECK_EQ(sc_model_remove_connection(report, "db1"), SC_OK);
    CHECK_EQ(sc_model_remove_connection(report, "db1"), SC_ERR_INVALID_ARG);

    sc_report_close(report);
    return suite_summary("test_connections_queries");
}

/// Programmatic report building: a report assembled purely through the
/// sc_model_* C ABI (no XML or JSON template) renders and exports exactly
/// like a template-built report.
int test_build_api()
{
    const std::string dir =
        scheda::plat::join(scheda::plat::temp_dir(), "scheda_test_ops");
    CHECK(scheda::demo::ensure_dir(dir));

    sc_report_t report = sc_report_open();
    CHECK(report != nullptr);

    // Page properties.
    CHECK_EQ(sc_model_set_prop(report, "page", "name", "BuiltInCode"), SC_OK);
    CHECK_EQ(sc_model_set_prop(report, "page", "width", "595"), SC_OK);
    CHECK_EQ(sc_model_set_prop(report, "page", "height", "842"), SC_OK);

    // Bands stack top-to-bottom, each defaulting to 40pt high. The
    // returned path is engine-owned and only valid until the next engine
    // call, so copy it out immediately (the ABI contract).
    std::string header = sc_model_add_band(report, "page", "ReportHeader");
    CHECK(!header.empty());
    CHECK_STR(header, "page.bands[0]");
    std::string data = sc_model_add_band(report, "page", "Data");
    CHECK(!data.empty());
    CHECK_STR(data, "page.bands[1]");
    std::string footer = sc_model_add_band(report, "page", "ReportFooter");
    CHECK(!footer.empty());
    CHECK_STR(footer, "page.bands[2]");

    // Error paths: unknown types, non-band parents, bad properties.
    CHECK(sc_model_add_band(report, "page", "NotABand") == nullptr);
    CHECK(std::strlen(sc_report_last_error(report)) > 0);
    CHECK(sc_model_add_band(report, "page.bands[0]", "Data") == nullptr);
    CHECK(sc_model_add_item(report, "page", "Text") == nullptr);
    CHECK(sc_model_add_item(report, header.c_str(), "Widget") == nullptr);
    CHECK_EQ(sc_model_set_prop(report, header.c_str(), "noSuchProp", "1"),
             SC_ERR_INVALID_ARG);
    CHECK_EQ(sc_model_set_prop(report, "page.bands[99].items[0]", "content",
                               "x"), SC_ERR_INVALID_ARG);

    // Band heights via set_geometry; the accumulated y offsets reflow.
    CHECK_EQ(sc_model_set_geometry(report, header.c_str(), 0, 0, 515, 30),
             SC_OK);
    CHECK_EQ(sc_model_set_geometry(report, data.c_str(), 0, 0, 515, 30),
             SC_OK);
    CHECK_EQ(sc_model_set_geometry(report, footer.c_str(), 0, 0, 515, 24),
             SC_OK);
    {
        const char *mj = sc_report_model_json(report);
        CHECK(mj != nullptr);
        scheda::json_value m;
        std::string error;
        CHECK(scheda::json_parse(mj, m, error));
        const scheda::json_value *page = m.find("page");
        CHECK(page != nullptr);
        const scheda::json_value *bands = page->find("bands");
        CHECK(bands != nullptr && bands->is_array());
        CHECK_EQ(bands->array.size(), 3u);
        // Footer y = 30 (header) + 30 (data) = 60.
        const scheda::json_value *g2 = bands->array[2].find("geometry");
        CHECK(g2 != nullptr && g2->is_array() && g2->array.size() == 4);
        CHECK_NEAR(g2->array[1].number, 60.0, 0.001);
    }

    // Items: title in the header, a data-driven text in the Data band,
    // an aggregate in the footer.
    const char *title = sc_model_add_item(report, header.c_str(), "Text");
    CHECK(title != nullptr);
    CHECK_STR(title, "page.bands[0].items[0]");
    CHECK_EQ(sc_model_set_prop(report, title, "content", "Invoice lines"),
             SC_OK);
    CHECK_EQ(sc_model_set_prop(report, title, "fontSize", "16"), SC_OK);
    CHECK_EQ(sc_model_set_prop(report, title, "bold", "true"), SC_OK);
    CHECK_EQ(sc_model_set_geometry(report, title, 0, 2, 300, 24), SC_OK);

    const char *row = sc_model_add_item(report, data.c_str(), "Text");
    CHECK(row != nullptr);
    CHECK_EQ(sc_model_set_prop(report, row, "content",
                               "$D{item} x $D{qty}"), SC_OK);
    CHECK_EQ(sc_model_set_geometry(report, row, 0, 2, 300, 24), SC_OK);

    const char *total = sc_model_add_item(report, footer.c_str(), "Text");
    CHECK(total != nullptr);
    CHECK_EQ(sc_model_set_prop(report, total, "content",
                               "total $S{sum(amount)}"), SC_OK);
    CHECK_EQ(sc_model_set_geometry(report, total, 0, 2, 300, 20), SC_OK);

    // Data source + render + export.
    CHECK_EQ(sc_model_set_prop(report, data.c_str(), "datasource", "lines"),
             SC_OK);
    CHECK_EQ(sc_report_add_datasource_json(
                 report, "lines",
                 "[{\"item\":\"apple\",\"qty\":2,\"amount\":10},"
                 "{\"item\":\"pear\",\"qty\":5,\"amount\":35}]", 0),
             SC_OK);
    CHECK_EQ(sc_report_render(report), SC_OK);
    CHECK(sc_report_page_count(report) >= 1);
    CHECK_EQ(sc_report_export_svg(report, dir.c_str(), "built"), SC_OK);

    // The SVG carries the built content: title, data rows, aggregate.
    std::string svg;
    CHECK(scheda::plat::read_file(scheda::plat::join(dir, "built_1.svg"), svg));
    CHECK(svg.find("Invoice lines") != std::string::npos);
    CHECK(svg.find("apple x 2") != std::string::npos);
    CHECK(svg.find("pear x 5") != std::string::npos);
    CHECK(svg.find("total 45") != std::string::npos);

    // Removal keeps the model consistent and renderable.
    CHECK_EQ(sc_model_remove(report, "page.bands[0].items[0]"), SC_OK);
    CHECK_EQ(sc_model_remove(report, "page.bands[0]"), SC_OK);
    CHECK_EQ(sc_report_render(report), SC_OK);

    sc_report_close(report);
    return suite_summary("test_build_api");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_duplicate_item();
    fails += test_distribute();
    fails += test_scatter_chart();
    fails += test_seed_subdetail();
    fails += test_seed_skips_registered();
    fails += test_report_eval();
    fails += test_connections_queries();
    fails += test_build_api();
    printf("test_designer_ops: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
