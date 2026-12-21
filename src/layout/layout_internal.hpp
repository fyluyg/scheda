//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        layout_internal.hpp
/// \brief       Internal declarations shared by the split layout files.
///
///              The layout engine was a single 2300-line translation unit;
///              it is now split by responsibility:
///                layout_classify.cpp  band role classification and heights
///                layout_text.cpp      token substitution / formatting /
///                                     expressions / highlight
///                layout_scan.cpp      column scanning, aggregation and
///                                     running totals + data snapshot
///                layout_decor.cpp     styles, charts, watermark, borders,
///                                     text width estimates
///                layout.cpp           main flow: sections, paging, entries
///
///              Everything here lives in `scheda::layout_detail` and is an
///              implementation detail: the public API stays the
///              `layout_report` / `layout_report_multi` pair in layout.hpp.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-13
//********************************************************************
#ifndef SCHEDA_LAYOUT_LAYOUT_INTERNAL_HPP_
#define SCHEDA_LAYOUT_LAYOUT_INTERNAL_HPP_

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "core/expr.hpp"
#include "data/json.hpp"
#include "layout/layout.hpp"
#include "model/report.hpp"

namespace scheda
{
namespace layout_detail
{

using row_snapshot = variables_map; ///< one data row (column -> value)

/// Per-section substitution context for `$D{}` / `$V{}` expansion.
struct render_ctx
{
    const row_snapshot *row = nullptr;                      ///< current data row ($D{})
    const variables_map *vars = nullptr;                    ///< report variables ($V{})
    const variables_map *params = nullptr;                  ///< report parameters ($P{})
    std::shared_ptr<std::vector<row_snapshot>> group_rows;  ///< current group
    std::shared_ptr<const string> group_key;                ///< value of `$V{groupKey}`
    std::shared_ptr<std::vector<row_snapshot>> report_rows; ///< all rows
    bool zebra_row = false;                                 ///< this Data row gets the zebra fill
    long row_number = 0;                                    ///< 1-based data row index ($V{rowNumber})
    const long *page = nullptr;                             ///< current page number, 1-based
    const long *page_count = nullptr;                       ///< total page count ($V{pageCount})
    std::map<string, string> *script_vars = nullptr;        ///< $E{} assignments
    /// $E{} function definitions (`function name(a, b) { ... }`), shared
    /// across all scripts of one layout pass.
    std::map<string, script_function> *script_fns = nullptr;
    const std::map<string, row_source *> *sources = nullptr; ///< named cursors
    int subreport_depth = 0;                                 ///< SubReport recursion guard
    const report_model *model = nullptr;                     ///< owning model (translations)
    const string *language = nullptr;                        ///< active language tag, may be null
    /// Stage-F: per-row cumulative values keyed by "func:column" (see
    /// compute_running_totals); indexed by row_number - 1.
    const std::map<string, std::vector<double>> *running = nullptr;
    /// Parsed highlight rule specs (key = item's highlight JSON), owned by
    /// layout_data and filled on first use so the per-row loop does not
    /// re-parse the same JSON for every data row.
    std::map<string, json_value> *highlight_cache = nullptr;
    /// SubReport templates parsed so far in this layout pass, keyed by
    /// resolved path. A subreport item repeated on every data row would
    /// otherwise re-read and re-parse the same file for each occurrence.
    /// Owned by layout_data; null when caching is unavailable.
    std::map<string, std::shared_ptr<report_model>> *subreport_cache = nullptr;
};

/// Collect the supported band roles from the page.
struct band_set
{
    const band *page_header = nullptr;
    const band *page_footer = nullptr;
    const band *report_header = nullptr;
    const band *report_footer = nullptr;
    const band *data_header = nullptr;
    const band *data_footer = nullptr;
    /// Group headers/footers in document order (plan D: several pairs nest
    /// level by level; footers may be fewer than headers).
    std::vector<const band *> group_headers;
    std::vector<const band *> group_footers;
    const band *data = nullptr;
    const band *sub_detail = nullptr;
    const band *sub_detail_header = nullptr;
    const band *sub_detail_footer = nullptr;
    const band *tear_off = nullptr;
    /// Model path of every band ("page.bands[i]"), used to build the
    /// stable ids plugin items and .glb images carry into the HTML
    /// containers (data-ext-id) for browser-state matching.
    std::map<const band *, string> paths;
};

/// Data snapshot taken once from the cursors. The second layout pass (page
/// totals) reuses it because cursors may not be rewindable.
struct layout_data
{
    std::vector<row_snapshot> child_rows; ///< SubDetail child snapshots
    std::vector<row_snapshot> rows_buf;   ///< main Data band snapshots
    bool has_data = false;
    /// Stage-F running totals: key "func:column" → per-row cumulative values
    /// (index = row_number - 1), filled by compute_running_totals.
    std::map<string, std::vector<double>> running_totals;
    /// Parsed highlight specs (see render_ctx::highlight_cache).
    std::map<string, json_value> highlight_cache;
    /// Parsed SubReport templates (see render_ctx::subreport_cache).
    std::map<string, std::shared_ptr<report_model>> subreport_cache;
};

// ---- layout_classify.cpp ------------------------------------------------

band_set classify(const page &p);
double band_height(const band &b);

// ---- layout_text.cpp ----------------------------------------------------

string translate_static(const string &text, const render_ctx &ctx);
string format_number(double v);
double to_number(const string &s);
double row_number(const row_snapshot &r, const string &column);
bool is_aggregate(const string &inner, string &func, string &column);
string apply_format(const string &value, const string &mask);
string strip_html(const string &s);
string substitute(const string &text, const render_ctx &ctx);
bool print_when_true(const string &expr, const render_ctx &ctx);
void apply_highlight(placed_text &pt, const string &spec,
                        const render_ctx &ctx);

// ---- layout_scan.cpp ----------------------------------------------------

/// Collect every `$R{...}` token used by the template so running totals are
/// computed only for the expressions the report actually references.
void collect_running_tokens(const page &p, std::set<string> &out);
/// Precompute the per-row cumulative values behind `$R{...}`.
void compute_running_totals(layout_data &data, const std::set<string> &needed);
/// Snapshot every referenced column from the cursors into `data` so the
/// layout passes never re-read the (possibly one-shot) cursors.
bool snapshot_data(const page &p, const band_set &bs,
                    const std::map<string, row_source *> &sources,
                    layout_data &data, string &error);
/// Collect the `$D{...}` column names referenced by a string expression
/// (shared with place_band for the plugin-item row snapshots).
void collect_dollar_columns(const string &s, std::vector<string> &cols);

// ---- layout_decor.cpp ---------------------------------------------------

/// Rough natural width of UTF-8 text in em: ASCII ~0.5em, others ~1.0em.
double estimate_text_em(const string &s);
/// Copy the common style fields from a model item to a placed element.
placed_style make_style(const item &it);
/// Build a placed chart by aggregating the chart's value expression per
/// category (and per series when the series expression is set).
placed_chart make_chart(const chart_item &ch, const render_ctx &ctx);
/// Estimated rendered height of an autoHeight band.
double estimate_auto_height(const band &b, const render_ctx &ctx,
                            double declared);
/// Collapse shared borders between adjacent cells so a grid renders single
/// internal lines instead of doubled 2pt lines.
void collapse_borders(std::vector<rendered_page> &pages);
/// Append the FastReport-style watermarks to a finished page.
void place_watermark(const page &p, const render_ctx &ctx,
                        rendered_page &rp);

} // namespace layout_detail
} // namespace scheda

#endif /* SCHEDA_LAYOUT_LAYOUT_INTERNAL_HPP_ */
