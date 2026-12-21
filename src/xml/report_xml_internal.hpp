//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        report_xml_internal.hpp
/// \brief       Native XML: shared internal declarations.
///
///              Split from report_xml.cpp (batch 3). Carries the helpers
///              the writer half (report_xml_write.cpp) reuses from the
///              reader's side of the old file: XML escaping, rect/padding/
///              border formatting and the style-diff helpers that decide
///              whether an explicit attribute must be emitted. All of them
///              are implemented in report_xml_write.cpp; the reader half
///              (report_xml_read.cpp) does not need them.
///
///              This header is private to the XML implementation; the
///              public surface remains xml/report_xml.hpp.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-13
//********************************************************************
#ifndef SCHEDA_XML_REPORT_XML_INTERNAL_HPP_
#define SCHEDA_XML_REPORT_XML_INTERNAL_HPP_

#include <string>
#include <utility>
#include <vector>

#include "core/types.hpp"

namespace scheda
{
namespace xml_detail
{

/// Escape user-controlled text for use inside a double-quoted XML attribute
/// or a text node. The parser decodes the same entities on read.
string escape_xml(const string &s);

/// Format a rect as "x,y,w,h".
string format_rect(const rect &r);

/// Format an item's padding as "l,t,r,b".
string format_padding(const item &it);

/// Format a border bitmask as "none"/"all"/"top|left"/...
string border_bits_to_string(int bits);

/// Find a style attribute value by name (used when serialising overrides).
const string *style_attr(
    const std::vector<std::pair<string, string>> &attrs, const string &name);

/// Whether an explicit attribute must be emitted given the item's style:
/// without a style (or without the attribute in the style) the legacy
/// behaviour applies (always emit); a style providing the attribute
/// suppresses the value unless it is a real override (neither the engine
/// default nor the styled value).
bool emit_attr(const std::vector<std::pair<string, string>> *style,
                const char *name, const string &value,
                const string &default_value);

} // namespace xml_detail
} // namespace scheda

#endif /* SCHEDA_XML_REPORT_XML_INTERNAL_HPP_ */
