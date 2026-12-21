//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        csv.hpp
/// \brief       Minimal RFC 4180 CSV parser and data source adapter.
///
///              Like JSON, the CSV data source is dependency-free: a small
///              in-house scanner covers RFC 4180 — comma-delimited records,
///              quoted fields with "" escapes, CRLF/LF line endings and an
///              optional UTF-8 BOM. All values stay strings (matching the
///              JSON source), so aggregations over CSV columns treat every
///              value as text unless the expression converts it.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-15
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-15 | 0.1.0 | fylu | Initial version
//********************************************************************
#ifndef SCHEDA_DATA_CSV_HPP_
#define SCHEDA_DATA_CSV_HPP_

#include <string>
#include <vector>

#include "core/types.hpp"
#include "layout/layout.hpp"

namespace scheda {

/// Parses CSV text (RFC 4180) and adapts it to the layout engine's
/// row_source. Records are stored as string vectors; the first record
/// supplies the column names unless `parse(text, false, ...)` is used, in
/// which case the columns are addressed as c0, c1, ... .
class csv_row_source : public row_source
{
public:
    /// Parse `text`. When `header` is true the first record supplies the
    /// column names (a blank name falls back to its cN position); when
    /// false every column is named by its 0-based index: c0, c1, ... .
    /// Extra fields of wider records are ignored and missing trailing
    /// fields read as "", mirroring the tolerant behaviour of the JSON
    /// source.
    /// \return false with `error` filled when a quoted field is
    ///         unterminated.
    bool parse(const std::string &text, bool header, std::string &error);

    bool next() override;
    void rewind() override;
    string value(const string &column) const override;
    std::vector<string> columns() const override;

private:
    std::vector<string> columns_;
    std::vector<std::vector<string>> rows_;
    int index_ = -1;
};

} // namespace scheda

#endif /* SCHEDA_DATA_CSV_HPP_ */
