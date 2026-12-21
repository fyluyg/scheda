//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        api_util.hpp
/// \brief       JSON helpers shared by the designer handlers.
///
/// \version     v0.1.1
/// \author      fylu
/// \date        2026-12-13
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-13 | 0.1.0 | fylu | Split from main.cpp (designer server refactor)
/// 2026-12-18 | 0.1.1 | fylu | File + base64 helpers moved to common
///                           (plat/plat_util.hpp, util/base64.hpp)
//********************************************************************
#ifndef SCHEDA_DESIGNER_API_UTIL_HPP
#define SCHEDA_DESIGNER_API_UTIL_HPP

#include <string>

#include "data/json.hpp"

namespace scheda_designer {

/// Escape a string for embedding inside a JSON double-quoted literal.
std::string json_escape(const std::string &s);

/// Build the standard error envelope `{"ok":false,"error":...}`.
std::string json_error(const std::string &message);

/// Parse a request body as a JSON object; sets `error` on failure.
bool parse_body(const std::string &body, scheda::json_value &root,
                std::string &error);

/// Read a string field by name; nullptr when absent or not a string.
const std::string *str_field(const scheda::json_value &root, const char *name);

/// Read a numeric field by name; `fallback` when absent or not a number.
double num_field(const scheda::json_value &root, const char *name,
                 double fallback);

} // namespace scheda_designer

#endif // SCHEDA_DESIGNER_API_UTIL_HPP
