//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_subreport.cpp
/// \brief       Tests for the SubReport item: recursive layout of an
///              external template into the item box, inheriting the parent
///              data row or a named data source, clipping and error notes.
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
/// 2026-12-18 | 0.1.1 | fylu | Temp paths folded into common/plat/plat_util.hpp
//********************************************************************
#include "test_framework.hpp"

#include "layout/layout.hpp"
#include "model/report.hpp"
#include "plat/plat_util.hpp"
#include "xml/report_xml.hpp"

#include <cstdio>
#include <fstream>
#include <map>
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

    std::vector<scheda::string> columns() const override
    {
        std::vector<scheda::string> names;
        if (!rows_.empty())
            for (const auto &kv : rows_.front())
                names.push_back(kv.first);
        return names;
    }

private:
    std::vector<scheda::variables_map> rows_;
    int index_ = -1;  ///< engine convention: next() pre-increments
};

/// Write the child template (a Data band showing $D{name}) to `path`.
bool write_child_template(const std::string &path)
{
    scheda::report_model child;
    child.name = "Child";
    child.page_.page_size = scheda::size{200, 100};
    // Zero margins keep the coordinate assertions simple: the child's text
    // lands exactly at the parent margin plus the item box origin.
    child.page_.margin_left = 0;
    child.page_.margin_top = 0;
    child.page_.margin_right = 0;
    child.page_.margin_bottom = 0;

    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->geometry = scheda::rect{0, 0, 180, 24};

    auto name = std::make_unique<scheda::text_item>();
    name->geometry = scheda::rect{0, 0, 180, 24};
    name->content = "$D{name}";
    data->items.push_back(std::move(name));
    child.page_.bands.push_back(std::move(data));

    scheda::string xml;
    scheda::write_report_xml(child, xml);
    std::ofstream out(path, std::ios::binary);
    out.write(xml.c_str(), static_cast<std::streamsize>(xml.size()));
    return out.good();
}

/// Parent report: a Data band holding one SubReport item at `sr_box`.
scheda::report_model make_parent(const std::string &child_path,
                                 const std::string &datasource,
                                 const scheda::rect &sr_box)
{
    scheda::report_model model;
    model.name = "Parent";
    model.page_.page_size = scheda::size{595, 842};

    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->geometry = scheda::rect{0, 0, 515, 60};
    data->datasource = "rows";

    auto sr = std::make_unique<scheda::subreport_item>();
    sr->geometry = sr_box;
    sr->source = child_path;
    sr->datasource = datasource;
    data->items.push_back(std::move(sr));
    model.page_.bands.push_back(std::move(data));
    return model;
}

int test_subreport_inherit_row()
{
    const std::string path =
        scheda::plat::join(scheda::plat::temp_dir(),
                           "scheda_test_sub_child.xml");
    CHECK(write_child_template(path));

    scheda::report_model model = make_parent(path, "", scheda::rect{0, 0, 200, 60});
    rows_source rows;
    rows.add({{"name", "Alice"}});
    rows.add({{"name", "Bob"}});

    scheda::layout_result out;
    scheda::string error;
    CHECK(scheda::layout_report_multi(model, {{"rows", &rows}}, nullptr, nullptr, out,
                                      error));
    CHECK(out.pages.size() == 1);

    // The child template's $D{name} expanded to both parent rows, translated
    // into the item box (band at margin 40; item at band x=0,y=0).
    bool saw_alice = false;
    bool saw_bob = false;
    for (const scheda::placed_text &t : out.pages[0].texts)
    {
        if (t.text == "Alice")
        {
            saw_alice = true;
            CHECK(t.box.x >= 40.0 && t.box.x < 41.0);   // margin + item x
            CHECK(t.box.y >= 40.0 && t.box.y < 41.0);   // margin + item y
        }
        if (t.text == "Bob")
            saw_bob = true;
    }
    CHECK(saw_alice);
    CHECK(saw_bob);
    return suite_summary("test_subreport_inherit_row");
}

int test_subreport_named_source()
{
    const std::string path =
        scheda::plat::join(scheda::plat::temp_dir(),
                           "scheda_test_sub_child.xml");
    CHECK(write_child_template(path));

    // The SubReport names a source; the child Data band must resolve against
    // it even though the child template declares no datasource.
    scheda::report_model model = make_parent(path, "details",
                                             scheda::rect{0, 0, 200, 60});
    rows_source rows;
    rows.add({{"name", "master"}});
    rows_source details;
    details.add({{"name", "d1"}});
    details.add({{"name", "d2"}});

    scheda::layout_result out;
    scheda::string error;
    CHECK(scheda::layout_report_multi(model, {{"rows", &rows}, {"details", &details}},
                                      nullptr, nullptr, out, error));
    CHECK(out.pages.size() == 1);
    int children = 0;
    for (const scheda::placed_text &t : out.pages[0].texts)
    {
        if (t.text == "d1" || t.text == "d2")
            ++children;
    }
    CHECK(children == 2);
    return suite_summary("test_subreport_named_source");
}

int test_subreport_errors()
{
    // Missing template: an explanatory note is placed instead of failing
    // the whole report.
    scheda::report_model model =
        make_parent("/nonexistent/no_such_template.xml", "",
                    scheda::rect{0, 0, 200, 40});
    rows_source rows;
    rows.add({{"name", "A"}});

    scheda::layout_result out;
    scheda::string error;
    CHECK(scheda::layout_report_multi(model, {{"rows", &rows}}, nullptr, nullptr, out,
                                      error));
    CHECK(out.pages.size() == 1);
    bool saw_note = false;
    for (const scheda::placed_text &t : out.pages[0].texts)
    {
        if (t.text.rfind("SubReport:", 0) == 0)
            saw_note = true;
    }
    CHECK(saw_note);

    // Unknown named source: reported through the note as well. A fresh
    // cursor is needed because the first layout consumed `rows`.
    scheda::report_model model2 =
        make_parent("/nonexistent/no_such_template.xml", "ghost",
                    scheda::rect{0, 0, 200, 40});
    rows_source rows2;
    rows2.add({{"name", "A"}});
    scheda::layout_result out2;
    CHECK(scheda::layout_report_multi(model2, {{"rows", &rows2}}, nullptr, nullptr, out2,
                                      error));
    bool saw_source_note = false;
    for (const scheda::placed_text &t : out2.pages[0].texts)
    {
        if (t.text.find("data source not found") != scheda::string::npos)
            saw_source_note = true;
    }
    CHECK(saw_source_note);
    return suite_summary("test_subreport_errors");
}

int test_subreport_recursion_guard()
{
    // A template whose SubReport references itself must terminate with the
    // depth guard note rather than recursing forever.
    scheda::report_model self;
    self.name = "Self";
    self.page_.page_size = scheda::size{300, 200};
    self.page_.margin_left = 10;
    self.page_.margin_top = 10;
    self.page_.margin_right = 10;
    self.page_.margin_bottom = 10;

    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->geometry = scheda::rect{0, 0, 280, 40};
    data->datasource = "rows";
    auto sr = std::make_unique<scheda::subreport_item>();
    sr->geometry = scheda::rect{0, 0, 280, 40};
    const std::string self_path =
        scheda::plat::join(scheda::plat::temp_dir(),
                           "scheda_test_sub_self.xml");
    sr->source = self_path;
    data->items.push_back(std::move(sr));
    self.page_.bands.push_back(std::move(data));

    scheda::string xml;
    scheda::write_report_xml(self, xml);
    {
        std::ofstream out(self_path, std::ios::binary);
        out.write(xml.c_str(), static_cast<std::streamsize>(xml.size()));
        CHECK(out.good());
    }

    scheda::report_model parent =
        make_parent(self_path, "", scheda::rect{0, 0, 280, 40});
    rows_source rows;
    rows.add({{"name", "x"}});

    scheda::layout_result out;
    scheda::string error;
    CHECK(scheda::layout_report_multi(parent, {{"rows", &rows}}, nullptr, nullptr, out,
                                      error));
    bool saw_guard = false;
    for (const scheda::placed_text &t : out.pages[0].texts)
    {
        if (t.text.find("nesting too deep") != scheda::string::npos)
            saw_guard = true;
    }
    CHECK(saw_guard);
    std::remove(self_path.c_str());
    return suite_summary("test_subreport_recursion_guard");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_subreport_inherit_row();
    fails += test_subreport_named_source();
    fails += test_subreport_errors();
    fails += test_subreport_recursion_guard();
    printf("test_subreport: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
