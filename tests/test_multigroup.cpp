//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_multigroup.cpp
/// \brief       Multi-level grouping (plan D) unit tests.
///
///              Plan D extends single-level grouping: every GroupHeader
///              carries its own groupKey and headers nest by document
///              order. GroupFooters pair with the headers by position
///              (footer #0 closes the first header's level, and so on;
///              footers may be fewer than headers). Multi-level rows are
///              stable-sorted by the key tuple at layout time, a single
///              level keeps the data-source order (legacy behaviour).
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-14
//********************************************************************
#include "test_framework.hpp"

#include "layout/layout.hpp"

#include <vector>

namespace {

struct rows_stub : scheda::row_source
{
    std::vector<std::vector<std::pair<std::string, std::string>>> data;
    int idx = -1;

    bool next() override
    {
        if (idx + 1 < static_cast<int>(data.size()))
        {
            ++idx;
            return true;
        }
        return false;
    }

    scheda::string value(const scheda::string &column) const override
    {
        for (const auto &kv : data[idx])
        {
            if (kv.first == column)
                return kv.second;
        }
        return scheda::string();
    }
};

std::unique_ptr<scheda::band> make_band(scheda::band_type type)
{
    auto b = std::make_unique<scheda::band>();
    b->type = type;
    b->geometry.h = 24.0;
    return b;
}

std::unique_ptr<scheda::text_item> make_text(const char *content)
{
    auto t = std::make_unique<scheda::text_item>();
    t->geometry = scheda::rect{0, 0, 300, 24};
    t->content = content;
    return t;
}

/// Two levels (region → store), each header carrying its own groupKey.
/// The input rows are interleaved, so the layout-time stable sort must
/// produce nested, contiguous groups.
int test_multigroup_nesting()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto gh_region = make_band(scheda::band_type::group_header);
    gh_region->group_key = "$D{region}";
    gh_region->items.push_back(make_text("$V{groupKey}"));

    auto gh_store = make_band(scheda::band_type::group_header);
    gh_store->group_key = "$D{store}";
    gh_store->items.push_back(make_text("$V{groupKey}"));

    auto data = make_band(scheda::band_type::data);
    data->datasource = "rows";
    data->items.push_back(make_text("$D{name}"));

    // Footers pair by document order: footer #0 closes the outer
    // (region) level, footer #1 the inner (store) level.
    auto gf_region = make_band(scheda::band_type::group_footer);
    gf_region->items.push_back(make_text("$V{sum(price)}"));

    auto gf_store = make_band(scheda::band_type::group_footer);
    gf_store->items.push_back(make_text("$V{sum(price)}"));

    model.page_.bands.push_back(std::move(gh_region));
    model.page_.bands.push_back(std::move(gh_store));
    model.page_.bands.push_back(std::move(data));
    model.page_.bands.push_back(std::move(gf_region));
    model.page_.bands.push_back(std::move(gf_store));

    rows_stub rows;
    rows.data = {{{"region", "E"}, {"store", "s1"}, {"name", "e1"},
                  {"price", "1"}},
                 {{"region", "W"}, {"store", "s1"}, {"name", "w1"},
                  {"price", "2"}},
                 {{"region", "E"}, {"store", "s2"}, {"name", "e2"},
                  {"price", "3"}},
                 {{"region", "W"}, {"store", "s2"}, {"name", "w2"},
                  {"price", "4"}},
                 {{"region", "E"}, {"store", "s1"}, {"name", "e3"},
                  {"price", "5"}}};

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, result, error));
    CHECK_EQ(result.pages.size(), 1u);

    // Sorted by (region, store), nested emission: region header, store
    // headers, data rows, store footer, then region footer.
    const auto &texts = result.pages[0].texts;
    CHECK_EQ(texts.size(), 17u);
    CHECK_STR(texts[0].text, "E");
    CHECK_STR(texts[1].text, "s1");
    CHECK_STR(texts[2].text, "e1");
    CHECK_STR(texts[3].text, "e3");
    CHECK_STR(texts[4].text, "6");  // store s1 subtotal
    CHECK_STR(texts[5].text, "s2");
    CHECK_STR(texts[6].text, "e2");
    CHECK_STR(texts[7].text, "3");  // store s2 subtotal
    CHECK_STR(texts[8].text, "9");  // region E subtotal
    CHECK_STR(texts[9].text, "W");
    CHECK_STR(texts[10].text, "s1");
    CHECK_STR(texts[11].text, "w1");
    CHECK_STR(texts[12].text, "2");
    CHECK_STR(texts[13].text, "s2");
    CHECK_STR(texts[14].text, "w2");
    CHECK_STR(texts[15].text, "4");
    CHECK_STR(texts[16].text, "6"); // region W subtotal
    return suite_summary("test_multigroup_nesting");
}

/// Footers may be fewer than headers: the single footer closes the
/// outermost (first) header's level.
int test_multigroup_footer_pairing()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto gh_region = make_band(scheda::band_type::group_header);
    gh_region->group_key = "$D{region}";
    gh_region->items.push_back(make_text("$V{groupKey}"));

    auto gh_store = make_band(scheda::band_type::group_header);
    gh_store->group_key = "$D{store}";
    gh_store->items.push_back(make_text("$V{groupKey}"));

    auto data = make_band(scheda::band_type::data);
    data->datasource = "rows";
    data->items.push_back(make_text("$D{name}"));

    auto gf = make_band(scheda::band_type::group_footer);
    gf->items.push_back(make_text("$V{sum(price)}"));

    model.page_.bands.push_back(std::move(gh_region));
    model.page_.bands.push_back(std::move(gh_store));
    model.page_.bands.push_back(std::move(data));
    model.page_.bands.push_back(std::move(gf));

    rows_stub rows;
    rows.data = {{{"region", "E"}, {"store", "s1"}, {"name", "e1"},
                  {"price", "1"}},
                 {{"region", "E"}, {"store", "s2"}, {"name", "e2"},
                  {"price", "3"}},
                 {{"region", "W"}, {"store", "s1"}, {"name", "w1"},
                  {"price", "2"}},
                 {{"region", "W"}, {"store", "s2"}, {"name", "w2"},
                  {"price", "4"}}};

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, result, error));
    CHECK_EQ(result.pages.size(), 1u);

    // The single footer aggregates the whole region group.
    const auto &texts = result.pages[0].texts;
    CHECK_EQ(texts.size(), 12u);
    CHECK_STR(texts[0].text, "E");
    CHECK_STR(texts[1].text, "s1");
    CHECK_STR(texts[2].text, "e1");
    CHECK_STR(texts[3].text, "s2");
    CHECK_STR(texts[4].text, "e2");
    CHECK_STR(texts[5].text, "4");  // region E subtotal
    CHECK_STR(texts[6].text, "W");
    CHECK_STR(texts[7].text, "s1");
    CHECK_STR(texts[8].text, "w1");
    CHECK_STR(texts[9].text, "s2");
    CHECK_STR(texts[10].text, "w2");
    CHECK_STR(texts[11].text, "6"); // region W subtotal
    return suite_summary("test_multigroup_footer_pairing");
}

/// Legacy single-level syntax (Data groupKey + a plain GroupHeader) keeps
/// the contiguous scan: interleaved keys stay in data-source order.
int test_multigroup_legacy_unsorted()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto gh = make_band(scheda::band_type::group_header);
    gh->items.push_back(make_text("$V{groupKey}"));

    auto data = make_band(scheda::band_type::data);
    data->datasource = "rows";
    data->group_key = "region";
    data->items.push_back(make_text("$D{name}"));

    auto gf = make_band(scheda::band_type::group_footer);
    gf->items.push_back(make_text("$V{sum(price)}"));

    model.page_.bands.push_back(std::move(gh));
    model.page_.bands.push_back(std::move(data));
    model.page_.bands.push_back(std::move(gf));

    rows_stub rows;
    rows.data = {{{"region", "A"}, {"name", "a1"}, {"price", "10"}},
                 {{"region", "B"}, {"name", "b1"}, {"price", "5"}},
                 {{"region", "A"}, {"name", "a2"}, {"price", "20"}}};

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, result, error));
    CHECK_EQ(result.pages.size(), 1u);

    // No sorting: three groups in data-source order.
    const auto &texts = result.pages[0].texts;
    CHECK_EQ(texts.size(), 9u);
    CHECK_STR(texts[0].text, "A");
    CHECK_STR(texts[1].text, "a1");
    CHECK_STR(texts[2].text, "10");
    CHECK_STR(texts[3].text, "B");
    CHECK_STR(texts[4].text, "b1");
    CHECK_STR(texts[5].text, "5");
    CHECK_STR(texts[6].text, "A");
    CHECK_STR(texts[7].text, "a2");
    CHECK_STR(texts[8].text, "20");
    return suite_summary("test_multigroup_legacy_unsorted");
}

/// New syntax on a single level: the header carries groupKey, the Data
/// band has none. Same contiguous scan, expression-evaluated keys.
int test_multigroup_single_expression()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto gh = make_band(scheda::band_type::group_header);
    gh->group_key = "$D{region}";
    gh->items.push_back(make_text("$V{groupKey}"));

    auto data = make_band(scheda::band_type::data);
    data->datasource = "rows";
    data->items.push_back(make_text("$D{name}"));

    auto gf = make_band(scheda::band_type::group_footer);
    gf->items.push_back(make_text("$V{sum(price)}"));
    gf->items.push_back(make_text("$V{count()}"));

    model.page_.bands.push_back(std::move(gh));
    model.page_.bands.push_back(std::move(data));
    model.page_.bands.push_back(std::move(gf));

    rows_stub rows;
    rows.data = {{{"region", "A"}, {"name", "a1"}, {"price", "10"}},
                 {{"region", "B"}, {"name", "b1"}, {"price", "5"}},
                 {{"region", "A"}, {"name", "a2"}, {"price", "20"}}};

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, result, error));
    CHECK_EQ(result.pages.size(), 1u);

    const auto &texts = result.pages[0].texts;
    CHECK_EQ(texts.size(), 12u);
    CHECK_STR(texts[0].text, "A");
    CHECK_STR(texts[1].text, "a1");
    CHECK_STR(texts[2].text, "10");
    CHECK_STR(texts[3].text, "1");
    CHECK_STR(texts[4].text, "B");
    CHECK_STR(texts[5].text, "b1");
    CHECK_STR(texts[6].text, "5");
    CHECK_STR(texts[7].text, "1");
    CHECK_STR(texts[8].text, "A");
    CHECK_STR(texts[9].text, "a2");
    CHECK_STR(texts[10].text, "20");
    CHECK_STR(texts[11].text, "1");
    return suite_summary("test_multigroup_single_expression");
}

/// A plain column name as the header's groupKey (no $ marker) is
/// snapshotted and looked up directly.
int test_multigroup_plain_column_key()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto gh = make_band(scheda::band_type::group_header);
    gh->group_key = "store";
    gh->items.push_back(make_text("$V{groupKey}"));

    auto data = make_band(scheda::band_type::data);
    data->datasource = "rows";
    data->items.push_back(make_text("$D{name}"));

    model.page_.bands.push_back(std::move(gh));
    model.page_.bands.push_back(std::move(data));

    rows_stub rows;
    rows.data = {{{"store", "s1"}, {"name", "n1"}},
                 {{"store", "s1"}, {"name", "n2"}},
                 {{"store", "s2"}, {"name", "n3"}}};

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, result, error));
    CHECK_EQ(result.pages.size(), 1u);

    const auto &texts = result.pages[0].texts;
    CHECK_EQ(texts.size(), 5u);
    CHECK_STR(texts[0].text, "s1");
    CHECK_STR(texts[1].text, "n1");
    CHECK_STR(texts[2].text, "n2");
    CHECK_STR(texts[3].text, "s2");
    CHECK_STR(texts[4].text, "n3");
    return suite_summary("test_multigroup_plain_column_key");
}

/// A GroupHeader without any groupKey prints nothing (legacy rule): the
/// data rows flow ungrouped and the footer is dropped as well.
int test_multigroup_header_without_key()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto gh = make_band(scheda::band_type::group_header);
    gh->items.push_back(make_text("$V{groupKey}"));

    auto data = make_band(scheda::band_type::data);
    data->datasource = "rows";
    data->items.push_back(make_text("$D{name}"));

    auto gf = make_band(scheda::band_type::group_footer);
    gf->items.push_back(make_text("$V{sum(price)}"));

    model.page_.bands.push_back(std::move(gh));
    model.page_.bands.push_back(std::move(data));
    model.page_.bands.push_back(std::move(gf));

    rows_stub rows;
    rows.data = {{{"name", "a"}, {"price", "1"}},
                 {{"name", "b"}, {"price", "2"}}};

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, result, error));
    CHECK_EQ(result.pages.size(), 1u);

    const auto &texts = result.pages[0].texts;
    CHECK_EQ(texts.size(), 2u);
    CHECK_STR(texts[0].text, "a");
    CHECK_STR(texts[1].text, "b");
    return suite_summary("test_multigroup_header_without_key");
}

/// A lone GroupFooter still groups by the Data band's groupKey (legacy
/// footer-only configuration).
int test_multigroup_footer_only()
{
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    model.page_.margin_left = model.page_.margin_right = 40;
    model.page_.margin_top = model.page_.margin_bottom = 40;

    auto data = make_band(scheda::band_type::data);
    data->datasource = "rows";
    data->group_key = "region";
    data->items.push_back(make_text("$D{name}"));

    auto gf = make_band(scheda::band_type::group_footer);
    gf->items.push_back(make_text("$V{groupKey}"));

    model.page_.bands.push_back(std::move(data));
    model.page_.bands.push_back(std::move(gf));

    rows_stub rows;
    rows.data = {{{"region", "A"}, {"name", "a1"}},
                 {{"region", "B"}, {"name", "b1"}}};

    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, result, error));
    CHECK_EQ(result.pages.size(), 1u);

    const auto &texts = result.pages[0].texts;
    CHECK_EQ(texts.size(), 4u);
    CHECK_STR(texts[0].text, "a1");
    CHECK_STR(texts[1].text, "A");
    CHECK_STR(texts[2].text, "b1");
    CHECK_STR(texts[3].text, "B");
    return suite_summary("test_multigroup_footer_only");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_multigroup_nesting();
    fails += test_multigroup_footer_pairing();
    fails += test_multigroup_legacy_unsorted();
    fails += test_multigroup_single_expression();
    fails += test_multigroup_plain_column_key();
    fails += test_multigroup_header_without_key();
    fails += test_multigroup_footer_only();
    return fails == 0 ? 0 : 1;
}
