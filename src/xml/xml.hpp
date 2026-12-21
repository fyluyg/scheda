//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        xml.hpp
/// \brief       Minimal, dependency-free XML DOM reader.
///
///              scheda uses pugixml in the plan; to keep the first
///              milestone self-contained (no third-party vendor), a small
///              recursive-descent parser covers the subset needed by the
///              native report format and `.xml` import: elements,
///              attributes, self-closing tags, comments and the standard
///              five predefined entities.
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
#ifndef SCHEDA_XML_XML_HPP_
#define SCHEDA_XML_XML_HPP_

#include <string>
#include <utility>
#include <vector>

#include "core/types.hpp"

namespace scheda::xml
{

/// A single element node in the document tree.
struct node
{
    string tag;
    std::vector<std::pair<string, string>> attrs;
    std::vector<node> children;
    string text;

    /// Return an attribute value, or nullptr when absent.
    const string *attr(const string &name) const;

    /// Return an attribute value, or a default when absent.
    string attr_or(const string &name, const string &def) const;

    /// First direct child with the given tag, or nullptr.
    const node *child(const string &tag) const;

    /// All direct children with the given tag.
    std::vector<const node *> children_named(const string &tag) const;
};

/// Parsed document (single root element).
struct document
{
    node root;
};

/// Parse an XML string into a document tree.
/// \param xml:   UTF-8 source text
/// \param out:   parsed document on success
/// \param error: human-readable error on failure
/// \return true on success
bool parse(const string &xml, document &out, string &error);

} // namespace scheda::xml

#endif /* SCHEDA_XML_XML_HPP_ */
