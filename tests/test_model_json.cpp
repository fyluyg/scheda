//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_model_json.cpp
/// \brief       Tests for the designer JSON object-model API: round-trip
///              serialisation, path-based editing and the C ABI surface.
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

#include "scheda.h"

#include "model/report.hpp"
#include "model/report_json.hpp"

#include <string>

namespace {

int test_model_roundtrip()
{
    scheda::report_model model;
    model.name = "RoundTrip";
    model.page_.page_size = scheda::size{595, 842};

    auto header = std::make_unique<scheda::band>();
    header->type = scheda::band_type::report_header;
    header->geometry = scheda::rect{0, 0, 515, 60};
    auto title = std::make_unique<scheda::text_item>();
    title->geometry = scheda::rect{0, 0, 300, 24};
    title->content = "Hello $D{name}";
    title->typeface.size_pt = 14;
    title->typeface.bold = true;
    title->borders = scheda::border_side::bottom;
    header->items.push_back(std::move(title));
    auto line = std::make_unique<scheda::shape_item>();
    line->geometry = scheda::rect{0, 28, 515, 1};
    line->shape = scheda::shape_type::horizontal_line;
    header->items.push_back(std::move(line));
    model.page_.bands.push_back(std::move(header));

    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->geometry = scheda::rect{0, 0, 515, 24};
    data->datasource = "rows";
    auto cell = std::make_unique<scheda::text_item>();
    cell->geometry = scheda::rect{0, 0, 300, 24};
    cell->content = "$D{name}";
    data->items.push_back(std::move(cell));
    model.page_.bands.push_back(std::move(data));

    // Serialise and parse back; compare the serialised JSON strings.
    scheda::json_value v;
    scheda::model_to_json(model, v);
    const std::string json = scheda::json_write(v);

    scheda::json_value parsed;
    std::string error;
    CHECK(scheda::json_parse(json, parsed, error));

    scheda::report_model copy;
    CHECK(scheda::model_from_json(parsed, copy, error));
    CHECK_STR(copy.name, "RoundTrip");
    CHECK_EQ(copy.page_.bands.size(), 2u);

    scheda::json_value v2;
    scheda::model_to_json(copy, v2);
    CHECK_STR(scheda::json_write(v2), json);

    return suite_summary("test_model_roundtrip");
}

int test_model_editing()
{
    scheda::report_model model;
    std::string error;

    // Add a page-level band and an item inside it.
    std::string band_path;
    CHECK(scheda::model_add_band(model, "page", "ReportHeader", band_path,
                                 error));
    CHECK_STR(band_path, "page.bands[0]");

    std::string item_path;
    CHECK(scheda::model_add_item(model, band_path, "Text", item_path, error));
    CHECK_STR(item_path, "page.bands[0].items[0]");

    std::string item2_path;
    CHECK(scheda::model_add_item(model, band_path, "Shape", item2_path,
                                 error));
    CHECK_STR(item2_path, "page.bands[0].items[1]");

    // Set properties through the path API.
    CHECK(scheda::model_set_prop(model, item_path, "content", "Hello", error));
    CHECK(scheda::model_set_prop(model, item_path, "fontSize", "14", error));
    CHECK(scheda::model_set_prop(model, item2_path, "shape", "ellipse",
                                 error));
    CHECK(scheda::model_set_prop(model, "page", "marginLeft", "30", error));

    // Unknown property / path are rejected.
    CHECK(!scheda::model_set_prop(model, item_path, "noSuchProp", "1", error));
    CHECK(!scheda::model_set_prop(model, "page.bands[9].items[0]", "content",
                                  "x", error));
    // shape only applies to Shape items.
    CHECK(!scheda::model_set_prop(model, item_path, "shape", "ellipse",
                                  error));

    // Geometry.
    CHECK(scheda::model_set_geometry(model, item_path,
                                     scheda::rect{10, 10, 200, 20}, error));

    // Resolve and verify.
    bool is_page = false;
    scheda::item *it = scheda::model_resolve(model, item_path, &is_page);
    CHECK(it != nullptr);
    CHECK(!is_page);
    CHECK(it != nullptr && it->geometry.x == 10.0);
    const scheda::text_item *t = dynamic_cast<const scheda::text_item *>(it);
    CHECK(t != nullptr);
    CHECK(t != nullptr && t->content == "Hello");
    CHECK(t != nullptr && t->typeface.size_pt == 14.0);
    CHECK_NEAR(model.page_.margin_left, 30.0, 1e-9);

    scheda::item *page_it = scheda::model_resolve(model, "page", &is_page);
    CHECK(page_it == nullptr);
    CHECK(is_page);
    CHECK(scheda::model_resolve(model, "page.bands[5]", &is_page) == nullptr);

    // Remove the Shape item; the Text item remains at index 0.
    CHECK(scheda::model_remove(model, item2_path, error));
    CHECK_EQ(model.page_.bands[0]->items.size(), 1u);

    // Remove the band itself.
    CHECK(scheda::model_remove(model, band_path, error));
    CHECK_EQ(model.page_.bands.size(), 0u);
    CHECK(!scheda::model_remove(model, "page", error));

    return suite_summary("test_model_editing");
}

int test_model_subdetail_nesting()
{
    scheda::report_model model;
    std::string error;

    std::string sub_path;
    CHECK(scheda::model_add_band(model, "page", "SubDetailBand", sub_path,
                                 error));
    CHECK_STR(sub_path, "page.bands[0]");

    // Nested bands are only allowed inside a SubDetailBand.
    std::string nested_path;
    CHECK(scheda::model_add_band(model, sub_path, "DataHeader", nested_path,
                                 error));
    CHECK_STR(nested_path, "page.bands[0].bands[0]");
    std::string bad_path;
    CHECK(!scheda::model_add_band(model, nested_path, "Data", bad_path,
                                  error));

    std::string item_path;
    CHECK(scheda::model_add_item(model, nested_path, "Text", item_path,
                                 error));
    CHECK_STR(item_path, "page.bands[0].bands[0].items[0]");

    // Resolve the nested item.
    bool is_page = false;
    scheda::item *it = scheda::model_resolve(model, item_path, &is_page);
    CHECK(it != nullptr);
    CHECK(it != nullptr && std::string(it->kind()) == "Text");

    // Remove the nested band.
    CHECK(scheda::model_remove(model, nested_path, error));
    CHECK_EQ(model.page_.bands[0]->bands.size(), 0u);

    return suite_summary("test_model_subdetail_nesting");
}

const char *k_template_json = R"JSON({
  "name": "CapiModel",
  "page": {
    "width": 595, "height": 842,
    "marginLeft": 40, "marginTop": 40, "marginRight": 40, "marginBottom": 40,
    "bands": [
      {
        "type": "ReportHeader", "geometry": [0, 0, 515, 40],
        "props": {},
        "items": [
          {
            "kind": "Text", "geometry": [0, 0, 300, 24],
            "props": {"content": "Model API"}, "font": {"size": 12}
          }
        ],
        "bands": []
      },
      {
        "type": "Data", "geometry": [0, 0, 515, 24],
        "props": {"datasource": "rows"},
        "items": [
          {"kind": "Text", "geometry": [0, 0, 300, 24],
           "props": {"content": "$D{name}"}, "font": {}}
        ],
        "bands": []
      }
    ]
  }
})JSON";

int test_capi_model()
{
    sc_report_t r = sc_report_open();
    CHECK(r != nullptr);

    // Load a model from JSON, render it with a JSON data source.
    CHECK(sc_report_load_model_json(r, k_template_json, 0) == SC_OK);
    CHECK(sc_report_add_datasource_json(
              r, "rows", "[{\"name\":\"A\"},{\"name\":\"B\"}]", 0) == SC_OK);
    CHECK(sc_report_render(r) == SC_OK);
    CHECK(sc_report_page_count(r) == 1);

    // Serialise back and verify round-trip through the C ABI.
    const char *json = sc_report_model_json(r);
    CHECK(json != nullptr);
    CHECK(std::string(json).find("\"CapiModel\"") != std::string::npos);
    CHECK(std::string(json).find("\"Model API\"") != std::string::npos);

    sc_report_t r2 = sc_report_open();
    CHECK(r2 != nullptr);
    CHECK(sc_report_load_model_json(r2, json, 0) == SC_OK);
    const char *json2 = sc_report_model_json(r2);
    CHECK(json2 != nullptr);
    CHECK_STR(json2, json);

    // Invalid JSON is rejected.
    CHECK(sc_report_load_model_json(r2, "{not json", 0) == SC_ERR_PARSE);

    // Editing through the C ABI. Engine-owned path strings are copied
    // immediately: the next sc_model_add_* call overwrites the cache.
    const char *band_path = sc_model_add_band(r2, "page", "ReportFooter");
    CHECK(band_path != nullptr);
    CHECK_STR(band_path, "page.bands[2]");
    const std::string band = band_path;
    const char *item_path = sc_model_add_item(r2, band.c_str(), "Text");
    CHECK(item_path != nullptr);
    CHECK_STR(item_path, "page.bands[2].items[0]");
    const std::string item = item_path;
    CHECK(sc_model_set_prop(r2, item.c_str(), "content", "Footer") == SC_OK);
    CHECK(sc_model_set_geometry(r2, item.c_str(), 5, 5, 100, 20) == SC_OK);
    CHECK(sc_model_set_prop(r2, item.c_str(), "nope", "x") ==
          SC_ERR_INVALID_ARG);
    CHECK(sc_model_remove(r2, item.c_str()) == SC_OK);
    CHECK(sc_model_remove(r2, band.c_str()) == SC_OK);
    CHECK(sc_model_remove(r2, "page") == SC_ERR_INVALID_ARG);

    // Connections: valid sqlite entry is stored, bad driver rejected.
    CHECK(sc_model_set_connection(r2, "{\"name\":\"db1\",\"driver\":"
                                     "\"sqlite\",\"path\":\"orders.db\"}") ==
          SC_OK);
    CHECK(sc_model_set_connection(r2, "{\"name\":\"bad\",\"driver\":"
                                     "\"oracle\"}") == SC_ERR_INVALID_ARG);
    CHECK(sc_model_set_connection(r2, "{\"driver\":\"sqlite\"}") ==
          SC_ERR_INVALID_ARG);
    CHECK(sc_model_remove_connection(r2, "ghost") == SC_ERR_INVALID_ARG);
    CHECK(sc_model_remove_connection(r2, "db1") == SC_OK);

    // Queries: all three fields required, removal validated.
    CHECK(sc_model_set_query(r2, "{\"name\":\"q1\",\"connection\":"
                                "\"db1\",\"sql\":\"select * from t\"}") ==
          SC_OK);
    CHECK(sc_model_set_query(r2, "{\"name\":\"q1\",\"sql\":\"select 1\"}") ==
          SC_ERR_INVALID_ARG);
    CHECK(sc_model_remove_query(r2, "nope") == SC_ERR_INVALID_ARG);
    CHECK(sc_model_remove_query(r2, "q1") == SC_OK);

    // Connections/queries round-trip through model JSON serialisation.
    CHECK(sc_model_set_connection(r2, "{\"name\":\"db1\",\"driver\":"
                                     "\"mariadb\",\"host\":\"localhost\","
                                     "\"port\":3306,\"user\":\"u\","
                                     "\"password\":\"p\","
                                     "\"database\":\"d\"}") == SC_OK);
    CHECK(sc_model_set_query(r2, "{\"name\":\"q1\",\"connection\":"
                                "\"db1\",\"sql\":\"select 1\"}") == SC_OK);
    const char *json3 = sc_report_model_json(r2);
    CHECK(json3 != nullptr);
    CHECK(std::string(json3).find("\"db1\"") != std::string::npos);
    CHECK(std::string(json3).find("\"mariadb\"") != std::string::npos);
    CHECK(std::string(json3).find("\"q1\"") != std::string::npos);

    // Adding a band to an invalid parent fails.
    CHECK(sc_model_add_band(r2, "page.bands[9]", "Data") == nullptr);

    // Schema is non-empty and mentions the kinds.
    const char *schema = sc_report_model_schema(r2);
    CHECK(schema != nullptr);
    CHECK(std::string(schema).find("\"Text\"") != std::string::npos);
    CHECK(std::string(schema).find("\"bandTypes\"") != std::string::npos);
    CHECK(std::string(schema).find("\"code128\"") != std::string::npos);

    sc_report_close(r);
    sc_report_close(r2);
    return suite_summary("test_capi_model");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_model_roundtrip();
    fails += test_model_editing();
    fails += test_model_subdetail_nesting();
    fails += test_capi_model();
    printf("test_model_json: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
