//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        report_xml.hpp
/// \brief       Native XML serialisation for the report model.
///
///              Reads and writes the scheda native format (a `.xml` file),
///              borrowing Dui-like sugar: <Include>, <Font id>, <Style>,
///              `style="..."`, `font="id"`, `text="..."`, `padding="..."` and
///              `autocalcwidth`.
///
///                <Report name="...">
///                  <Include source="styles.xml"/>
///                  <Font id="0" name="微软雅黑" size="12"/>
///                  <Style name="hdr" foreground="#333" bold="true"/>
///                  <Connection name="main" driver="sqlite" path="data.db"/>
///                  <Query name="customers" connection="main"
///                         sql="SELECT * FROM customer"/>
///                  <Page width="595" height="842" ...>
///                    <Data geometry="0,0,515,40">
///                      <Text geometry="..." style="hdr" font="0"
///                            text="标题" padding="4,2,4,2"/>
///                    </Data>
///                  </Page>
///                </Report>
///
///              Item/band scalar attributes are serialised through the
///              reflection tables; geometry, fonts, styles and the sugar
///              attributes are handled here.
///
/// \version     v0.2.0
/// \author      fylu
/// \date        2026-12-12
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-12 | 0.1.0 | fylu | Initial version
/// 2026-12-12 | 0.2.0 | fylu | Add Dui-like style/font/text/padding sugar
/// 2026-12-16 | 0.3.0 | fylu | Plugin XML extension: xml_extension_scope pushes a host-registered claim callback while a template is parsed
/// 2026-12-16 | 0.4.0 | fylu | Declarative element alias: element_alias_scope pushes the report's alias table so an authoring tag can reuse a built-in kind's parse/render with a data-upgrade marker
//********************************************************************
#ifndef SCHEDA_XML_REPORT_XML_HPP_
#define SCHEDA_XML_REPORT_XML_HPP_

#include "model/report.hpp"
#include "xml/xml.hpp"

#include <string>
#include <vector>

namespace scheda
{

/// Parse a native XML string into a report model.
/// \return true on success; on failure `error` is set.
bool read_report_xml(const string &xml, report_model &out, string &error);

/// Parse a native XML file into a report model. Relative <Include> paths and
/// SQLite connection paths are resolved against the file's directory.
bool read_report_xml_file(const string &path, report_model &out, string &error);

/// Parse a native XML string, resolving relative <Include> and SQLite
/// connection paths against `base_dir` (empty = current directory).
bool read_report_xml_with_base(const string &xml, const string &base_dir,
                                report_model &out, string &error);

/// Serialise a report model into the native XML string.
bool write_report_xml(const report_model &model, string &out);

/// Signature of a plugin element claim callback: called with an unknown
/// band item's tag and its serialised fragment; 1 = claimed (the element
/// becomes a plugin_item), 0 = not recognised (the reader reports the
/// standard "unsupported item" error), negative = the plugin rejects the
/// template and loading fails. Mirrors sc_xml_extension_t::element in
/// scheda.h; the C ABI passes that callback through unchanged. With no
/// extension installed, unknown elements become neutral plugin_items
/// (placeholder frames) instead of failing the load.
typedef int (*xml_extension_element_fn)(const char *tag,
                                        const char *xml_fragment,
                                        void *user_data);

/// Thread-local frame pushing a host-registered XML extension while a
/// template is being parsed (see sc_report_set_xml_extension). The
/// reader's unknown-element branch consults the top frame; scopes nest
/// and restoring is automatic on destruction.
class xml_extension_scope
{
  public:
    xml_extension_scope(xml_extension_element_fn element, void *user_data);
    ~xml_extension_scope();
    xml_extension_scope(const xml_extension_scope &) = delete;
    xml_extension_scope &operator=(const xml_extension_scope &) = delete;

  private:
    xml_extension_element_fn previous_fn_;
    void *previous_user_data_;
};

/// One declarative element alias (see sc_report_register_element_alias):
/// an authoring tag mapped to a built-in item kind, optionally gated on
/// the presence of an attribute. The engine never interprets the tag or
/// marker as a library name — it only reuses the built-in kind's parsing
/// and records the tag as the item's upgrade marker.
struct xml_element_alias
{
    std::string tag;       ///< authoring element name (the plugin's tag)
    std::string as_kind;   ///< built-in kind to reuse ("Table" | "Chart")
    std::string gate_attr; ///< optional gate attribute name ("" = always)
};

/// Thread-local frame pushing the report's element-alias table while a
/// template is being parsed. The reader's unknown-element branch consults
/// the top frame before the XML extension callback; scopes nest and
/// restore automatically on destruction. `aliases` may be null (no alias).
class element_alias_scope
{
  public:
    explicit element_alias_scope(const std::vector<xml_element_alias> *aliases);
    ~element_alias_scope();
    element_alias_scope(const element_alias_scope &) = delete;
    element_alias_scope &operator=(const element_alias_scope &) = delete;

  private:
    const std::vector<xml_element_alias> *previous_;
};

} // namespace scheda
#endif /* SCHEDA_XML_REPORT_XML_HPP_ */
