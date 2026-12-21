//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_model_edit.cpp
/// \brief       Tests for the designer reparent/reorder editing API:
///              moveItemToBand (cross-band drag) and moveBand (stack
///              reordering with accumulated-y recomputation).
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

#include "model/report.hpp"
#include "model/report_json.hpp"

#include <string>

namespace {

/// One page-level band with height h, added via the path API. The width
/// and height are adjusted in place so the accumulated y offset set by
/// model_add_band survives.
void add_band(scheda::report_model &m, const char *type, double h,
              std::string &path, std::string &error)
{
    CHECK(scheda::model_add_band(m, "page", type, path, error));
    scheda::band &b = *m.page_.bands.back();
    b.geometry.w = 515;
    b.geometry.h = h;
}

int test_move_item_to_band()
{
    scheda::report_model model;
    std::string error;
    std::string b0, b1;
    add_band(model, "ReportHeader", 60, b0, error);
    add_band(model, "Data", 40, b1, error);
    CHECK_STR(b0, "page.bands[0]");
    CHECK_STR(b1, "page.bands[1]");

    std::string i0, i1;
    CHECK(scheda::model_add_item(model, b0, "Text", i0, error));
    CHECK(scheda::model_add_item(model, b0, "Shape", i1, error));
    CHECK(scheda::model_set_geometry(model, i0,
                                     scheda::rect{10, 5, 200, 24}, error));
    CHECK(scheda::model_set_geometry(model, i1,
                                     scheda::rect{0, 30, 300, 12}, error));

    // Move item 0 from band 0 to band 1: size kept, position updated.
    CHECK(scheda::model_move_item_to_band(model, i0, b1, 7.5, 2.25, error));
    CHECK_EQ(model.page_.bands[0]->items.size(), 1u);
    CHECK_EQ(model.page_.bands[1]->items.size(), 1u);
    const scheda::item *moved = model.page_.bands[1]->items[0].get();
    CHECK_EQ(moved->geometry.w, 200.0);
    CHECK_EQ(moved->geometry.h, 24.0);
    CHECK_EQ(moved->geometry.x, 7.5);
    CHECK_EQ(moved->geometry.y, 2.25);
    // The remaining item kept its identity: it is the Shape.
    CHECK_STR(model.page_.bands[0]->items[0]->kind(), "Shape");

    // Reparent to itself: allowed, moves to the end of the same band.
    std::string i2;
    CHECK(scheda::model_add_item(model, b0, "Image", i2, error));
    CHECK(scheda::model_move_item_to_band(model, i2, b0, 1, 1, error));
    CHECK_EQ(model.page_.bands[0]->items.size(), 2u);
    CHECK_STR(model.page_.bands[0]->items[1]->kind(), "Image");

    // Failure cases.
    CHECK(!scheda::model_move_item_to_band(model, "page.bands[0]", b1, 0, 0,
                                           error)); // band is not an item leaf
    CHECK(!scheda::model_move_item_to_band(model, "page.bands[0].items[9]",
                                           b1, 0, 0, error)); // bad index
    CHECK(!scheda::model_move_item_to_band(model,
                                           "page.bands[0].items[0]",
                                           "page.bands[9]", 0, 0,
                                           error)); // bad band
    CHECK(!scheda::model_move_item_to_band(model,
                                           "page.bands[0].items[0]",
                                           "page", 0, 0,
                                           error)); // page is not a band

    return suite_summary("test_move_item_to_band");
}

int test_move_band()
{
    scheda::report_model model;
    std::string error;
    std::string b0, b1, b2;
    add_band(model, "ReportHeader", 40, b0, error);
    add_band(model, "DataHeader", 50, b1, error);
    add_band(model, "Data", 30, b2, error);

    // Heights 40/50/30 -> y offsets 0/40/90.
    CHECK_EQ(model.page_.bands[0]->geometry.y, 0.0);
    CHECK_EQ(model.page_.bands[1]->geometry.y, 40.0);
    CHECK_EQ(model.page_.bands[2]->geometry.y, 90.0);

    // Edge cases first: top band cannot go up, bottom band cannot go down.
    CHECK(!scheda::model_move_band(model, b0, "up", error));
    CHECK(!scheda::model_move_band(model, b2, "down", error));
    CHECK(scheda::model_move_band(model, b1, "bogus", error) == false);

    // Move band 0 down: order becomes [DataHeader, ReportHeader, Data].
    CHECK(scheda::model_move_band(model, b0, "down", error));
    CHECK_STR(model.page_.bands[0]->type == scheda::band_type::data_header
                  ? "ok" : "bad", "ok");
    CHECK_EQ(model.page_.bands[0]->geometry.h, 50.0);
    CHECK_EQ(model.page_.bands[1]->geometry.h, 40.0);
    CHECK_EQ(model.page_.bands[2]->geometry.h, 30.0);
    // Recomputed y: 0 / 50 / 90.
    CHECK_EQ(model.page_.bands[0]->geometry.y, 0.0);
    CHECK_EQ(model.page_.bands[1]->geometry.y, 50.0);
    CHECK_EQ(model.page_.bands[2]->geometry.y, 90.0);

    // Move the middle band up: order [ReportHeader, DataHeader, Data].
    CHECK(scheda::model_move_band(model, "page.bands[1]", "up", error));
    CHECK_EQ(model.page_.bands[0]->geometry.h, 40.0);
    CHECK_EQ(model.page_.bands[1]->geometry.h, 50.0);
    CHECK_EQ(model.page_.bands[0]->geometry.y, 0.0);
    CHECK_EQ(model.page_.bands[1]->geometry.y, 40.0);
    CHECK_EQ(model.page_.bands[2]->geometry.y, 90.0);

    // Nested bands inside a SubDetailBand are reordered the same way.
    // Adjust each nested height before adding the next one so the
    // accumulated y offsets stay consistent.
    std::string sd, nb0, nb1;
    CHECK(scheda::model_add_band(model, "page", "SubDetailBand", sd, error));
    CHECK(scheda::model_add_band(model, sd, "DataHeader", nb0, error));
    model.page_.bands[3]->bands[0]->geometry.h = 20;
    CHECK(scheda::model_add_band(model, sd, "Data", nb1, error));
    // Nested add stacks below the previous sibling: y = 20.
    CHECK_EQ(model.page_.bands[3]->bands[1]->geometry.y, 20.0);
    model.page_.bands[3]->bands[1]->geometry.h = 24;
    CHECK(scheda::model_move_band(model, nb0, "down", error));
    const auto &sub = model.page_.bands[3];
    CHECK_EQ(sub->bands[0]->geometry.h, 24.0);
    CHECK_EQ(sub->bands[1]->geometry.h, 20.0);
    CHECK_EQ(sub->bands[0]->geometry.y, 0.0);
    CHECK_EQ(sub->bands[1]->geometry.y, 24.0);
    // The nested bottom edge is also blocked.
    CHECK(!scheda::model_move_band(model, sd + ".bands[1]", "down", error));

    // Failure cases: bad paths and non-band segments.
    CHECK(!scheda::model_move_band(model, "page.bands[9]", "up", error));
    CHECK(!scheda::model_move_band(model, "page.bands[0].items[0]", "up",
                                   error));

    return suite_summary("test_move_band");
}

int test_capi_move()
{
    sc_report_t r = sc_report_open();
    CHECK(r != nullptr);

    const char *b0 = sc_model_add_band(r, "page", "ReportHeader");
    CHECK(b0 != nullptr);
    const std::string band0 = b0;
    const char *b1 = sc_model_add_band(r, "page", "Data");
    CHECK(b1 != nullptr);
    const std::string band1 = b1;
    const char *i0 = sc_model_add_item(r, band0.c_str(), "Text");
    CHECK(i0 != nullptr);
    const std::string item0 = i0;
    CHECK(sc_model_set_geometry(r, item0.c_str(), 4, 5, 120, 20) == SC_OK);

    // C ABI reparent: size kept, position applied.
    CHECK(sc_model_move_item_to_band(r, item0.c_str(), band1.c_str(), 8, 9) ==
          SC_OK);
    const char *json = sc_report_model_json(r);
    CHECK(json != nullptr);
    const std::string s = json;
    CHECK(s.find("Data") != std::string::npos);

    // C ABI band reorder + edge rejection. After the first swap the
    // ReportHeader sits at index 1, so the reverse move addresses index 1.
    CHECK(sc_model_move_band(r, band0.c_str(), "down") == SC_OK);
    CHECK(sc_model_move_band(r, "page.bands[1]", "up") == SC_OK);
    CHECK(sc_model_move_band(r, band0.c_str(), "up") == SC_ERR_INVALID_ARG);
    CHECK(sc_model_move_band(r, "page.bands[1]", "down") ==
          SC_ERR_INVALID_ARG);

    // Null arguments are rejected.
    CHECK(sc_model_move_item_to_band(r, nullptr, band1.c_str(), 0, 0) ==
          SC_ERR_INVALID_ARG);
    CHECK(sc_model_move_item_to_band(r, item0.c_str(), nullptr, 0, 0) ==
          SC_ERR_INVALID_ARG);
    CHECK(sc_model_move_band(r, nullptr, "up") == SC_ERR_INVALID_ARG);
    CHECK(sc_model_move_band(r, band0.c_str(), nullptr) == SC_ERR_INVALID_ARG);

    sc_report_close(r);
    return suite_summary("test_capi_move");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_move_item_to_band();
    fails += test_move_band();
    fails += test_capi_move();
    printf("test_model_edit: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
