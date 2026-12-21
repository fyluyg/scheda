//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_link.cpp
/// \brief       Tests for hyperlinks on report items: the link attribute
///              is substituted at layout time and rendered by the HTML
///              (<a target="_blank">), SVG (<a xlink:href>) and PDF
///              (/Subtype /Link annotations) backends. PNG/Cairo have no
///              interaction and simply ignore the link.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-14
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-14 | 0.1.0 | fylu | Initial version
//********************************************************************
#include "test_framework.hpp"

#include "backends/html_backend.hpp"
#include "backends/pdf_backend.hpp"
#include "backends/svg_backend.hpp"
#include "layout/layout.hpp"
#include "model/report.hpp"
#include "xml/report_xml.hpp"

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

/// One page with a linked text, a plain text and a linked image.
scheda::layout_result make_fixture()
{
    scheda::rendered_page page;
    page.page_size = scheda::size{595.0, 842.0};

    scheda::placed_text link;
    link.text = "Visit example";
    link.plain = "Visit example";
    link.box = scheda::rect{10.0, 10.0, 120.0, 20.0};
    link.typeface.family = "Helvetica";
    link.typeface.size_pt = 12.0;
    link.foreground = scheda::color::rgb(0, 0, 0);
    link.link = "https://example.com/orders/42";
    page.texts.push_back(link);

    scheda::placed_text plain;
    plain.text = "No link here";
    plain.plain = "No link here";
    plain.box = scheda::rect{10.0, 35.0, 120.0, 20.0};
    plain.typeface.family = "Helvetica";
    plain.typeface.size_pt = 12.0;
    plain.foreground = scheda::color::rgb(0, 0, 0);
    page.texts.push_back(plain);

    scheda::placed_image img;
    img.box = scheda::rect{10.0, 60.0, 80.0, 80.0};
    img.source = "https://example.com/logo.png";
    img.link = "https://example.com/";
    page.images.push_back(img);

    scheda::layout_result result;
    result.pages.push_back(page);
    return result;
}

int test_layout_link_substitution()
{
    // The link expression goes through the same $D{} substitution as the
    // content, and lands on the placed primitive.
    scheda::report_model model;
    model.page_.page_size = scheda::size{595, 842};
    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->datasource = "rows";
    data->geometry.h = 30.0;
    auto txt = std::make_unique<scheda::text_item>();
    txt->geometry = scheda::rect{0, 0, 150, 20};
    txt->content = "order";
    txt->link = "https://example.com/order/$D{id}";
    data->items.push_back(std::move(txt));
    model.page_.bands.push_back(std::move(data));

    rows_source rows;
    rows.add({{"id", "A-7"}});

    scheda::layout_result out;
    scheda::string error;
    CHECK(scheda::layout_report(model, &rows, nullptr, out, error));
    bool saw = false;
    for (const scheda::rendered_page &page : out.pages)
    {
        for (const scheda::placed_text &t : page.texts)
        {
            if (t.text == "order")
            {
                saw = true;
                CHECK_STR(t.link, "https://example.com/order/A-7");
            }
        }
    }
    CHECK(saw);
    return suite_summary("test_layout_link_substitution");
}

int test_html_links()
{
    const scheda::string html = scheda::render_html(make_fixture());

    // Linked text: anchor opens a new tab so the preview state survives.
    CHECK(has(html,
              "<a href=\"https://example.com/orders/42\" target=\"_blank\">"));
    // Linked image: wrapped too.
    CHECK(has(html, "<a href=\"https://example.com/\" target=\"_blank\">"));
    CHECK(has(html, "No link here"));
    // Exactly the two anchors: the plain text must not be wrapped.
    CHECK_EQ(count_occurrences(html, "<a href"), 2);
    return suite_summary("test_html_links");
}

int test_svg_links()
{
    const scheda::string svg = scheda::render_svg(make_fixture().pages[0]);

    CHECK(has(svg, "<a xlink:href=\"https://example.com/orders/42\">"));
    CHECK(has(svg, "<a xlink:href=\"https://example.com/\">"));
    CHECK_EQ(count_occurrences(svg, "<a xlink:href"), 2);
    return suite_summary("test_svg_links");
}

int test_pdf_links()
{
    const scheda::string pdf = scheda::render_pdf(make_fixture(), "");

    CHECK(has(pdf, "/Annots ["));
    CHECK(has(pdf, "/Subtype /Link"));
    CHECK(has(pdf, "/URI (https://example.com/orders/42)"));
    CHECK(has(pdf, "/URI (https://example.com/)"));
    CHECK_EQ(count_occurrences(pdf, "/Subtype /Link"), 2);
    return suite_summary("test_pdf_links");
}

int test_pdf_uri_escaping()
{
    // Parentheses and backslashes must not corrupt the PDF literal.
    scheda::layout_result result = make_fixture();
    result.pages[0].texts[0].link = "https://example.com/a(b)\\c";
    const scheda::string pdf = scheda::render_pdf(result, "");
    CHECK(has(pdf, "/URI (https://example.com/a\\(b\\)\\\\c)"));
    return suite_summary("test_pdf_uri_escaping");
}

int test_xml_roundtrip_link()
{
    // The link attribute survives the native XML write/read cycle.
    scheda::report_model model;
    auto band = std::make_unique<scheda::band>();
    band->type = scheda::band_type::report_header;
    band->geometry.h = 30.0;
    auto txt = std::make_unique<scheda::text_item>();
    txt->geometry = scheda::rect{0, 0, 150, 20};
    txt->content = "click";
    txt->link = "https://example.com/";
    band->items.push_back(std::move(txt));
    model.page_.bands.push_back(std::move(band));

    scheda::string xml;
    CHECK(scheda::write_report_xml(model, xml));
    CHECK(has(xml, "link=\"https://example.com/\""));

    scheda::report_model again;
    scheda::string error;
    CHECK(scheda::read_report_xml(xml, again, error));
    bool saw = false;
    for (const auto &b : again.page_.bands)
    {
        for (const auto &it : b->items)
        {
            if (const auto *t =
                    dynamic_cast<const scheda::text_item *>(it.get()))
            {
                saw = true;
                CHECK_STR(t->link, "https://example.com/");
            }
        }
    }
    CHECK(saw);
    return suite_summary("test_xml_roundtrip_link");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_layout_link_substitution();
    fails += test_html_links();
    fails += test_svg_links();
    fails += test_pdf_links();
    fails += test_pdf_uri_escaping();
    fails += test_xml_roundtrip_link();
    printf("test_link: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
