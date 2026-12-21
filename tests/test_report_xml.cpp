//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_report_xml.cpp
/// \brief       XML parser + report serialisation round-trip tests.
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
/// 2026-12-18 | 0.1.1 | fylu | Temp paths folded into common/plat/plat_util.hpp
//********************************************************************
#include "test_framework.hpp"

#include "plat/plat_util.hpp"

#include <cstdio>
#include <fstream>

#include "xml/report_xml.hpp"

namespace {

const char *k_template =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<Report name=\"demo\">\n"
    "  <Page width=\"595\" height=\"842\" marginLeft=\"40\" marginTop=\"40\" "
    "marginRight=\"40\" marginBottom=\"40\">\n"
    "    <PageHeader geometry=\"0,0,515,40\">\n"
    "      <Text name=\"title\" geometry=\"0,0,515,30\" content=\"Report\" "
    "fontFamily=\"sans-serif\" fontSize=\"16\" bold=\"true\" halign=\"1\"/>\n"
    "    </PageHeader>\n"
    "    <Data geometry=\"0,0,515,30\" datasource=\"rows\">\n"
    "      <Text geometry=\"0,0,300,30\" content=\"$D{name}\"/>\n"
    "    </Data>\n"
    "  </Page>\n"
    "</Report>\n";

int test_xml_parse()
{
    scheda::xml::document doc;
    scheda::string error;
    CHECK(scheda::xml::parse(k_template, doc, error));
    CHECK_STR(doc.root.tag, "Report");
    const scheda::xml::node *page = doc.root.child("Page");
    CHECK(page != nullptr);
    CHECK_STR(page->attr_or("width", ""), "595");
    CHECK_EQ(page->children_named("PageHeader").size(), 1u);
    return suite_summary("test_xml_parse");
}

int test_xml_hardening()
{
    scheda::xml::document doc;
    scheda::string error;

    // Numeric character references: decimal and hexadecimal, decoded to
    // UTF-8; unterminated / invalid references stay verbatim.
    const char *k_num =
        "<A x=\"&#65;\"><![CDATA[]]><B>&#x4E2D;&#65&#66;</B></A>";
    if (!scheda::xml::parse(k_num, doc, error))
    {
        CHECK(false);
        return suite_summary("test_xml_hardening");
    }
    CHECK_STR(doc.root.attr_or("x", ""), "A");
    const scheda::xml::node *b = doc.root.child("B");
    CHECK(b != nullptr);
    // "&#x4E2D;" decodes to 中 (UTF-8); "&#65" lacks the terminating
    // ';' and stays verbatim; "&#66;" is a valid reference and decodes.
    CHECK_STR(b->text, "\xE4\xB8\xAD&#65B");

    // CDATA content is raw: entity-looking spans are not decoded.
    const char *k_cdata =
        "<A><![CDATA[<b> &amp; &#65; raw</b>]]><C>x &amp; y</C></A>";
    if (!scheda::xml::parse(k_cdata, doc, error))
    {
        CHECK(false);
        return suite_summary("test_xml_hardening");
    }
    CHECK_STR(doc.root.text, "<b> &amp; &#65; raw</b>");
    const scheda::xml::node *c = doc.root.child("C");
    CHECK(c != nullptr);
    CHECK_STR(c->text, "x & y");

    // Duplicate attributes are rejected.
    const char *k_dup = "<A x=\"1\" x=\"2\"/>";
    CHECK(!scheda::xml::parse(k_dup, doc, error));
    CHECK(error.find("duplicate") != scheda::string::npos);

    // Nesting deeper than the recursion guard is rejected, not crashed.
    scheda::string deep;
    const int k_n = 600;
    for (int i = 0; i < k_n; ++i)
        deep += "<L>";
    for (int i = 0; i < k_n; ++i)
        deep += "</L>";
    CHECK(!scheda::xml::parse(deep, doc, error));
    CHECK(error.find("nesting") != scheda::string::npos);

    // CDATA terminated properly but with an unterminated section rejected.
    const char *k_bad_cdata = "<A><![CDATA[oops</A>";
    CHECK(!scheda::xml::parse(k_bad_cdata, doc, error));
    CHECK(error.find("CDATA") != scheda::string::npos);

    return suite_summary("test_xml_hardening");
}

int test_report_roundtrip()
{
    scheda::report_model model;
    scheda::string error;
    CHECK(scheda::read_report_xml(k_template, model, error));
    CHECK_STR(model.name, "demo");
    CHECK_EQ(model.page_.bands.size(), 2u);
    CHECK_EQ(static_cast<int>(model.page_.bands[0]->type),
             static_cast<int>(scheda::band_type::page_header));
    CHECK_STR(model.page_.bands[1]->datasource, "rows");

    const auto &data_band = model.page_.bands[1];
    CHECK_EQ(data_band->items.size(), 1u);
    const auto *t =
        dynamic_cast<const scheda::text_item *>(data_band->items[0].get());
    CHECK(t != nullptr);
    CHECK_STR(t->content, "$D{name}");

    scheda::string out;
    CHECK(scheda::write_report_xml(model, out));

    // Re-read the serialised form and check it is still parseable.
    scheda::report_model again;
    CHECK(scheda::read_report_xml(out, again, error));
    CHECK_EQ(again.page_.bands.size(), 2u);
    return suite_summary("test_report_roundtrip");
}

const char *k_shapes_template =
    "<Report name=\"shapes\">"
    "<Page width=\"595\" height=\"842\" marginLeft=\"40\" marginTop=\"40\" "
    "marginRight=\"40\" marginBottom=\"40\">"
    "<ReportHeader geometry=\"0,0,515,80\">"
    "<Text geometry=\"0,0,200,20\" content=\"Title\" borders=\"all\" "
    "backgroundColor=\"#FFE0B2\" backgroundMode=\"1\"/>"
    "<Shape geometry=\"0,24,515,1\" shape=\"horizontalLine\" "
    "strokeColor=\"#000000\" strokeWidth=\"1\"/>"
    "<Shape geometry=\"0,30,60,24\" shape=\"rectangle\" "
    "strokeColor=\"#FF0000\" fillColor=\"#00FF00\" filled=\"true\" "
    "cornerRadius=\"4\"/>"
    "<Shape geometry=\"70,30,24,24\" shape=\"ellipse\" "
    "strokeColor=\"#0000FF\" fillColor=\"#FFFF00\" filled=\"true\"/>"
    "<Image geometry=\"110,30,32,32\" source=\"logo.png\" "
    "keepAspectRatio=\"true\" center=\"true\"/>"
    "</ReportHeader>"
    "</Page>"
    "</Report>";

int test_chart_roundtrip()
{
    const char *xml =
        "<Report name=\"c\"><Page width=\"595\" height=\"842\">"
        "<ReportFooter geometry=\"0,0,515,150\">"
        "<Chart geometry=\"0,0,165,150\" type=\"pie\" title=\"Share\" "
        "category=\"$D{cat}\" value=\"$D{amount}\" seriesColor=\"#2ECC71\"/>"
        "</ReportFooter></Page></Report>";

    scheda::report_model model;
    scheda::string error;
    CHECK(scheda::read_report_xml(xml, model, error));
    CHECK_EQ(model.page_.bands.size(), 1u);
    const scheda::band *footer = model.page_.bands[0].get();
    CHECK_EQ(footer->items.size(), 1u);
    const scheda::chart_item *ch =
        dynamic_cast<const scheda::chart_item *>(footer->items[0].get());
    CHECK(ch != nullptr);
    CHECK_EQ(static_cast<int>(ch->type), static_cast<int>(scheda::chart_type::pie));
    CHECK_STR(ch->title, "Share");
    CHECK_STR(ch->category, "$D{cat}");
    CHECK_STR(ch->value, "$D{amount}");

    scheda::string out;
    CHECK(scheda::write_report_xml(model, out));
    CHECK(out.find("type=\"pie\"") != scheda::string::npos);

    scheda::report_model again;
    CHECK(scheda::read_report_xml(out, again, error));
    CHECK_EQ(again.page_.bands.size(), 1u);
    const scheda::chart_item *again_ch = dynamic_cast<const scheda::chart_item *>(
        again.page_.bands[0]->items[0].get());
    CHECK(again_ch != nullptr);
    CHECK_EQ(static_cast<int>(again_ch->type),
             static_cast<int>(scheda::chart_type::pie));
    return suite_summary("test_chart_roundtrip");
}

int test_subdetail_roundtrip()
{
    const char *xml =
        "<Report name=\"sd\"><Page width=\"595\" height=\"842\">"
        "<Data geometry=\"0,0,515,24\" datasource=\"orders\"/>"
        "<SubDetailBand datasource=\"items\" masterField=\"id\" "
        "detailField=\"order_id\">"
        "<Data geometry=\"0,0,515,20\">"
        "<Text geometry=\"0,0,200,20\" content=\"$D{sku}\"/>"
        "</Data></SubDetailBand></Page></Report>";

    scheda::report_model model;
    scheda::string error;
    CHECK(scheda::read_report_xml(xml, model, error));
    CHECK_EQ(model.page_.bands.size(), 2u);

    const scheda::band *sub = model.page_.bands[1].get();
    CHECK_EQ(static_cast<int>(sub->type),
             static_cast<int>(scheda::band_type::sub_detail_band));
    CHECK_STR(sub->datasource, "items");
    CHECK_STR(sub->master_field, "id");
    CHECK_STR(sub->detail_field, "order_id");
    CHECK_EQ(sub->bands.size(), 1u);
    CHECK_EQ(static_cast<int>(sub->bands[0]->type),
             static_cast<int>(scheda::band_type::data));
    CHECK_EQ(sub->bands[0]->items.size(), 1u);

    scheda::string out;
    CHECK(scheda::write_report_xml(model, out));
    CHECK(out.find("<SubDetailBand") != scheda::string::npos);
    CHECK(out.find("masterField=\"id\"") != scheda::string::npos);

    scheda::report_model again;
    CHECK(scheda::read_report_xml(out, again, error));
    CHECK_EQ(again.page_.bands[1]->bands.size(), 1u);
    return suite_summary("test_subdetail_roundtrip");
}

int test_shapes_images_roundtrip()
{
    scheda::report_model model;
    scheda::string error;
    CHECK(scheda::read_report_xml(k_shapes_template, model, error));
    CHECK_EQ(model.page_.bands.size(), 1u);

    const auto &band = model.page_.bands[0];
    CHECK_EQ(band->items.size(), 5u);

    const auto *text =
        dynamic_cast<const scheda::text_item *>(band->items[0].get());
    CHECK(text != nullptr);
    CHECK_EQ(text->borders, 15);
    CHECK_EQ(text->background_mode, 1);

    const auto *hline =
        dynamic_cast<const scheda::shape_item *>(band->items[1].get());
    CHECK(hline != nullptr);
    CHECK_EQ(static_cast<int>(hline->shape),
             static_cast<int>(scheda::shape_type::horizontal_line));

    const auto *rect =
        dynamic_cast<const scheda::shape_item *>(band->items[2].get());
    CHECK(rect != nullptr);
    CHECK_EQ(static_cast<int>(rect->shape),
             static_cast<int>(scheda::shape_type::rectangle));
    CHECK(rect->filled);
    CHECK_EQ(rect->corner_radius, 4);

    const auto *ellipse =
        dynamic_cast<const scheda::shape_item *>(band->items[3].get());
    CHECK(ellipse != nullptr);
    CHECK_EQ(static_cast<int>(ellipse->shape),
             static_cast<int>(scheda::shape_type::ellipse));

    const auto *image =
        dynamic_cast<const scheda::image_item *>(band->items[4].get());
    CHECK(image != nullptr);
    CHECK_STR(image->source, "logo.png");
    CHECK(image->keep_aspect_ratio);
    CHECK(image->center);

    scheda::string out;
    CHECK(scheda::write_report_xml(model, out));

    scheda::report_model again;
    CHECK(scheda::read_report_xml(out, again, error));
    CHECK_EQ(again.page_.bands[0]->items.size(), 5u);
    return suite_summary("test_shapes_images_roundtrip");
}

int test_embedded_sql()
{
    const char *xml =
        "<Report name=\"emb\">"
        "<Connection name=\"main\" driver=\"sqlite\" path=\"data.db\"/>"
        "<Connection name=\"db2\" driver=\"mariadb\" host=\"127.0.0.1\" "
        "port=\"3307\" user=\"u\" password=\"p\" database=\"d\"/>"
        "<Connection name=\"db3\" driver=\"mysql\" host=\"10.0.0.8\" "
        "port=\"3306\" user=\"u2\" password=\"p2\" database=\"d2\"/>"
        "<Query name=\"customers\" connection=\"main\" "
        "sql=\"SELECT * FROM customer\"/>"
        "<Page width=\"595\" height=\"842\">"
        "<Data geometry=\"0,0,515,24\" datasource=\"customers\"/>"
        "</Page>"
        "</Report>";

    scheda::report_model model;
    scheda::string error;
    CHECK(scheda::read_report_xml(xml, model, error));

    CHECK_EQ(model.connections.size(), 3u);
    CHECK_STR(model.connections["main"].driver, "sqlite");
    CHECK_STR(model.connections["main"].path, "data.db");
    CHECK_STR(model.connections["db2"].driver, "mariadb");
    CHECK_EQ(model.connections["db2"].port, 3307u);
    CHECK_STR(model.connections["db2"].host, "127.0.0.1");
    CHECK_STR(model.connections["db2"].user, "u");
    CHECK_STR(model.connections["db2"].password, "p");
    CHECK_STR(model.connections["db2"].database, "d");
    CHECK_STR(model.connections["db3"].driver, "mysql");
    CHECK_EQ(model.connections["db3"].port, 3306u);
    CHECK_STR(model.connections["db3"].host, "10.0.0.8");
    CHECK_STR(model.connections["db3"].user, "u2");
    CHECK_STR(model.connections["db3"].password, "p2");
    CHECK_STR(model.connections["db3"].database, "d2");

    CHECK_EQ(model.queries.size(), 1u);
    CHECK_STR(model.queries["customers"].connection, "main");
    CHECK_STR(model.queries["customers"].sql, "SELECT * FROM customer");

    scheda::string out;
    CHECK(scheda::write_report_xml(model, out));
    CHECK(out.find("<Connection name=\"main\" driver=\"sqlite\"") !=
          scheda::string::npos);
    CHECK(out.find("<Query name=\"customers\" connection=\"main\"") !=
          scheda::string::npos);

    scheda::report_model again;
    CHECK(scheda::read_report_xml(out, again, error));
    CHECK_EQ(again.connections.size(), 3u);
    CHECK_EQ(again.queries.size(), 1u);
    return suite_summary("test_embedded_sql");
}

int test_halign_valign_names()
{
    const char *xml =
        "<Report name=\"align\">"
        "<Page width=\"595\" height=\"842\">"
        "<PageHeader geometry=\"0,0,515,30\">"
        "<Text geometry=\"0,0,515,30\" content=\"Title\" "
        "halign=\"hcenter\" valign=\"vcenter\"/>"
        "</PageHeader>"
        "</Page>"
        "</Report>";

    scheda::report_model model;
    scheda::string error;
    CHECK(scheda::read_report_xml(xml, model, error));
    const auto *t = dynamic_cast<const scheda::text_item *>(
        model.page_.bands[0]->items[0].get());
    CHECK(t != nullptr);
    CHECK_EQ(t->halign, static_cast<int>(scheda::alignment::hcenter));
    CHECK_EQ(t->valign, static_cast<int>(scheda::alignment::vcenter));

    scheda::string out;
    CHECK(scheda::write_report_xml(model, out));
    CHECK(out.find("halign=\"hcenter\"") != scheda::string::npos);
    CHECK(out.find("valign=\"vcenter\"") != scheda::string::npos);
    return suite_summary("test_halign_valign_names");
}

int test_dui_sugar()
{
    const char *xml =
        "<Report name=\"sugar\">"
        "<Font id=\"0\" name=\"sans-serif\" size=\"14\" bold=\"true\"/>"
        "<Style name=\"hdr\" foreground=\"#FF0000\" halign=\"hcenter\"/>"
        "<Page width=\"595\" height=\"842\">"
        "<PageHeader geometry=\"0,0,515,40\">"
        "<Text geometry=\"0,0,515,30\" style=\"hdr\" font=\"0\" text=\"Title\" "
        "padding=\"4,2,4,2\" autocalcwidth=\"true\"/>"
        "</PageHeader>"
        "</Page>"
        "</Report>";

    scheda::report_model model;
    scheda::string error;
    CHECK(scheda::read_report_xml(xml, model, error));

    CHECK_EQ(model.fonts.size(), 1u);
    CHECK_STR(model.fonts["0"].family, "sans-serif");
    CHECK_EQ(model.fonts["0"].size_pt, 14.0);
    CHECK(model.fonts["0"].bold);

    CHECK_EQ(model.styles.size(), 1u);
    CHECK_EQ(model.styles["hdr"].size(), 2u);

    const auto *t = dynamic_cast<const scheda::text_item *>(
        model.page_.bands[0]->items[0].get());
    CHECK(t != nullptr);
    CHECK_STR(t->content, "Title");
    CHECK_STR(t->style, "hdr");
    CHECK_EQ(t->typeface.size_pt, 14.0);
    CHECK(t->typeface.bold);
    CHECK_EQ(t->halign, static_cast<int>(scheda::alignment::hcenter));
    CHECK_EQ(t->foreground.r, 255);
    CHECK_EQ(t->foreground.g, 0);
    CHECK_EQ(t->foreground.b, 0);
    CHECK_EQ(t->padding_left, 4);
    CHECK_EQ(t->padding_top, 2);
    CHECK_EQ(t->padding_right, 4);
    CHECK_EQ(t->padding_bottom, 2);
    CHECK(t->auto_width);

    scheda::string out;
    CHECK(scheda::write_report_xml(model, out));
    CHECK(out.find("<Font id=\"0\"") != scheda::string::npos);
    CHECK(out.find("<Style name=\"hdr\"") != scheda::string::npos);
    CHECK(out.find("style=\"hdr\"") != scheda::string::npos);
    CHECK(out.find("font=\"0\"") != scheda::string::npos);
    CHECK(out.find("text=\"Title\"") != scheda::string::npos);
    CHECK(out.find("padding=\"4,2,4,2\"") != scheda::string::npos);
    CHECK(out.find("autocalcwidth=\"true\"") != scheda::string::npos);

    scheda::report_model again;
    CHECK(scheda::read_report_xml(out, again, error));
    const auto *t2 = dynamic_cast<const scheda::text_item *>(
        again.page_.bands[0]->items[0].get());
    CHECK(t2 != nullptr);
    CHECK_STR(t2->content, "Title");
    CHECK_EQ(t2->halign, static_cast<int>(scheda::alignment::hcenter));
    CHECK_EQ(t2->foreground.r, 255);
    CHECK(t2->auto_width);
    return suite_summary("test_dui_sugar");
}

int test_include_sugar()
{
    const std::string style_path =
        scheda::plat::join(scheda::plat::temp_dir(), "scheda_inc_style.xml");
    const std::string main_path =
        scheda::plat::join(scheda::plat::temp_dir(), "scheda_inc_main.xml");

    std::ofstream sf(style_path);
    sf << "<Styles><Font id=\"9\" name=\"serif\" size=\"20\"/>"
          "<Style name=\"big\" foreground=\"#00FF00\"/></Styles>";
    sf.close();

    std::ofstream mf(main_path);
    mf << "<Report name=\"inc\"><Include source=\"scheda_inc_style.xml\"/>"
          "<Page width=\"595\" height=\"842\">"
          "<PageHeader geometry=\"0,0,515,40\">"
          "<Text geometry=\"0,0,515,30\" style=\"big\" font=\"9\" text=\"inc\"/>"
          "</PageHeader>"
          "</Page>"
          "</Report>";
    mf.close();

    scheda::report_model model;
    scheda::string error;
    if (!scheda::read_report_xml_file(main_path.c_str(), model, error))
    {
        CHECK(false);
        return suite_summary("test_include_sugar");
    }
    CHECK_EQ(model.fonts.size(), 1u);
    CHECK_EQ(model.styles.size(), 1u);

    const auto *t = dynamic_cast<const scheda::text_item *>(
        model.page_.bands[0]->items[0].get());
    CHECK(t != nullptr);
    CHECK_STR(t->content, "inc");
    CHECK_EQ(t->typeface.size_pt, 20.0);
    CHECK_STR(t->typeface.family, "serif");
    CHECK_EQ(t->foreground.g, 255);

    std::remove(style_path.c_str());
    std::remove(main_path.c_str());
    return suite_summary("test_include_sugar");
}

} // namespace

int main()
{
    int fails = 0;
    printf("test_report_xml: start\n");
    fflush(stdout);
    printf("  test_xml_parse...\n");
    fflush(stdout);
    fails += test_xml_parse();
    printf("  test_xml_hardening...\n");
    fflush(stdout);
    fails += test_xml_hardening();
    printf("  test_report_roundtrip...\n");
    fflush(stdout);
    fails += test_report_roundtrip();
    printf("  test_shapes_images_roundtrip...\n");
    fflush(stdout);
    fails += test_shapes_images_roundtrip();
    printf("  test_subdetail_roundtrip...\n");
    fflush(stdout);
    fails += test_subdetail_roundtrip();
    printf("  test_chart_roundtrip...\n");
    fflush(stdout);
    fails += test_chart_roundtrip();
    printf("  test_embedded_sql...\n");
    fflush(stdout);
    fails += test_embedded_sql();
    printf("  test_halign_valign_names...\n");
    fflush(stdout);
    fails += test_halign_valign_names();
    printf("  test_dui_sugar...\n");
    fflush(stdout);
    fails += test_dui_sugar();
    printf("  test_include_sugar...\n");
    fflush(stdout);
    fails += test_include_sugar();
    printf("test_report_xml: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
