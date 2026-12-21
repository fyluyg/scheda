//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        layout.cpp
/// \brief       Layout engine: main flow (sections, paging, entries).
///
///              First milestone supported PageHeader/PageFooter,
///              ReportHeader/ReportFooter, DataHeader/DataFooter and Data.
///              This revision adds GroupHeader/GroupFooter plus per-group
///              aggregation (`$V{sum()/count()/avg()/min()/max()}`) driven
///              by the Data band's `groupKey` column. The same aggregate
///              functions also work over the whole report in DataFooter and
///              ReportFooter (grand totals). Plan D extends grouping to
///              multiple levels: every GroupHeader may carry its own
///              groupKey, headers nest by document order, footers pair with
///              them by position, and multi-level rows are stable-sorted by
///              the key tuple at layout time.
///
///              Plan E adds drill-down: an item's `drill` JSON
///              (`{"report":…, "params":{…}}`) resolves at layout time
///              into a `report=…&k=v…` query carried on placed
///              text/shape/chart primitives (TableItem drills cover every
///              data cell). The HTML backend turns it into a viewer
///              navigation link; other backends ignore it.
///
///              Since the batch-3 split this file holds only the main
///              pipeline: band/section building, page flowing, the
///              `layout_report*` entry points and the SubReport / table
///              / item placement helpers. Token substitution and
///              formatting live in layout_text.cpp, column scanning and
///              the data snapshot in layout_scan.cpp, decoration (charts,
///              watermark, borders) in layout_decor.cpp and band role
///              classification in layout_classify.cpp. See
///              layout_internal.hpp for the shared declarations.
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
/// 2026-12-13 | 0.1.0 | fylu | Split text/scan/decor/classify into their
///                            own translation units (batch 3, pure
///                            refactoring - no behaviour change)
//********************************************************************
#include "layout/layout_internal.hpp"

#include "core/expr.hpp"
#include "data/json.hpp"
#include "xml/report_xml.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace scheda 
{
namespace layout_detail 
{

namespace 
{

/// Adapts one row snapshot into a row_source so a SubReport inheriting the
/// parent data context renders a single Data-band row.
class single_row_source : public row_source
{
public:
    explicit single_row_source(const row_snapshot *row) : row_(row)
    {
    }

    bool next() override
    {
        if (done_)
            return false;
        done_ = true;
        return true;
    }

    void rewind() override { done_ = false; }

    string value(const string &column) const override
    {
        if (row_ == nullptr)
            return string();
        const auto it = row_->find(column);
        return it != row_->end() ? it->second : string();
    }

private:
    const row_snapshot *row_;
    bool done_ = false;
};

} // namespace

/// True when any item of the page references `$V{pageCount}` (needs a second
/// layout pass because the total page count is only known after paging).
/// Every text-bearing field is checked — not just Text content: printWhen,
/// highlight rules, table columns, chart/barcode/image expressions and
/// subreport sources can all carry the token.
bool uses_page_count(const page &p)
{
    const auto refs = [](const string &s)
    {
        return s.find("$V{pageCount}") != string::npos;
    };
    for (const auto &b : p.bands)
    {
        for (const auto &it : b->items)
        {
            if (refs(it->print_when) || refs(it->highlight))
                return true;
            if (const content_item *c =
                    dynamic_cast<const content_item *>(it.get()))
            {
                if (refs(c->content))
                    return true;
            }
            if (const table_item *tb =
                    dynamic_cast<const table_item *>(it.get()))
            {
                if (refs(tb->columns_json))
                    return true;
                for (const table_column &col : tb->columns)
                {
                    if (refs(col.header) || refs(col.value))
                        return true;
                }
            }
            if (const cross_tab_item *ct =
                    dynamic_cast<const cross_tab_item *>(it.get()))
            {
                if (refs(ct->rows_field) || refs(ct->cols_field) ||
                    refs(ct->value) || refs(ct->label))
                    return true;
            }
            if (const chart_item *ch =
                    dynamic_cast<const chart_item *>(it.get()))
            {
                if (refs(ch->title) || refs(ch->category) ||
                    refs(ch->series) || refs(ch->value))
                    return true;
            }
            if (const barcode_item *bc =
                    dynamic_cast<const barcode_item *>(it.get()))
            {
                if (refs(bc->value))
                    return true;
            }
            if (const image_item *im =
                    dynamic_cast<const image_item *>(it.get()))
            {
                if (refs(im->source))
                    return true;
            }
            if (const subreport_item *sr =
                    dynamic_cast<const subreport_item *>(it.get()))
            {
                if (refs(sr->source))
                    return true;
            }
        }
    }
    return false;
}

// Forward declarations (defined below): place_subreport recurses into the
// whole layout pipeline for the child template.
bool layout_flow(const report_model &model, const band_set &bs,
                 layout_data &data, const variables_map *variables,
                 const variables_map *params, const string *language,
                 const long *page_count,
                 const std::map<string, row_source *> *sources,
                 int subreport_depth, layout_result &out, string &error);
void place_subreport(const subreport_item &sr, double left, double top,
                     const render_ctx &ctx, rendered_page &page);

/// Place one grid cell: optional background rectangle, border rectangle
/// and one line of text. Shared by the Table and CrossTab expansions so
/// both produce identical cell primitives.
void place_grid_cell(rendered_page &page, const rect &box, const string &text,
                     const font &typeface, const color &foreground,
                     bool bg_opaque, const color &bgc, const color &border_c,
                     double border_w, const string &drill = string())
{
    if (bg_opaque)
    {
        placed_shape bg;
        bg.box = box;
        bg.shape = shape_type::rectangle;
        bg.fill.solid = true;
        bg.fill.c = bgc;
        bg.stroke.style = line_style::none;
        bg.corner_radius = 0;
        page.shapes.push_back(std::move(bg));
    }
    placed_shape edge;
    edge.box = box;
    edge.shape = shape_type::rectangle;
    edge.stroke.c = border_c;
    edge.stroke.width = border_w;
    edge.stroke.style = line_style::solid;
    edge.fill.solid = false;
    edge.corner_radius = 0;
    page.shapes.push_back(std::move(edge));

    placed_text pt;
    pt.text = text;
    pt.plain = text;
    pt.box = box;
    pt.content_box = box;
    pt.content_box.x += 3.0;
    pt.content_box.y += 1.0;
    pt.content_box.w -= 6.0;
    pt.content_box.h -= 2.0;
    pt.typeface = typeface;
    pt.foreground = foreground;
    pt.halign = static_cast<int>(alignment::left);
    pt.valign = static_cast<int>(alignment::vcenter);
    pt.drill = drill;
    page.texts.push_back(std::move(pt));
}

/// Clip `r` to the cell box `cb`; false when the intersection is empty.
bool clip_rect(rect &r, const rect &cb)
{
    const double x0 = std::max(r.x, cb.x);
    const double y0 = std::max(r.y, cb.y);
    const double x1 = std::min(r.right(), cb.right());
    const double y1 = std::min(r.bottom(), cb.bottom());
    if (x1 <= x0 || y1 <= y0)
        return false;
    r.x = x0;
    r.y = y0;
    r.w = x1 - x0;
    r.h = y1 - y0;
    return true;
}

/// Parsed drill-down spec (plan E): the sub-report template name plus the
/// parameter expressions carried by the navigation URL.
struct drill_spec
{
    string report;
    std::vector<std::pair<string, string>> params; ///< name, expression
};

/// Percent-encode a value for the navigation URL's query part.
string url_encode(const string &s)
{
    static const char hex[] = "0123456789ABCDEF";
    string out;
    out.reserve(s.size() * 3);
    for (const unsigned char c : s)
    {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
            c == '~')
            out += static_cast<char>(c);
        else
        {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 0xF];
        }
    }
    return out;
}

/// Parse an item's drill JSON. Empty text, an invalid document or a
/// missing/empty `report` yield a disabled spec (no drill).
drill_spec parse_drill(const string &drill_json)
{
    drill_spec spec;
    if (drill_json.empty())
        return spec;
    json_value jv;
    string err;
    if (!json_parse(drill_json, jv, err) || !jv.is_object())
        return spec;
    const json_value *rep = jv.find("report");
    if (rep != nullptr && rep->type == json_value::kind::string)
        spec.report = rep->string_value;
    if (spec.report.empty())
        return spec;
    const json_value *par = jv.find("params");
    if (par != nullptr && par->is_object())
    {
        for (const auto &kv : par->object)
        {
            if (kv.second.type == json_value::kind::string)
                spec.params.push_back(
                    std::make_pair(kv.first, kv.second.string_value));
        }
    }
    return spec;
}

/// Build the navigation query of a parsed drill spec against the current
/// context: `report=…&k=v&…` with the report name and every param
/// expression substituted and URL-encoded. The HTML backend prefixes a
/// bare `?` so the viewer route receives `?report=…&params…`. A disabled
/// spec resolves to "".
string resolve_drill(const drill_spec &spec, const render_ctx &ctx)
{
    if (spec.report.empty())
        return string();
    string url = "report=";
    url += url_encode(substitute(spec.report, ctx));
    for (const auto &p : spec.params)
    {
        url += '&';
        url += url_encode(p.first);
        url += '=';
        url += url_encode(substitute(p.second, ctx));
    }
    return url;
}

// Forward declaration (defined below): place_cell_items recurses into
// place_table for nested cell tables.
void place_table(const table_item &tb, double left, double top,
                 const render_ctx &ctx, rendered_page &page, int depth);

/// Place a nested cell Text (plan C): the band-level text branch minus the
/// auto-width resize, positioned inside the cell (its geometry is
/// cell-relative).
void place_nested_text(const text_item &t, double cell_x, double cell_y,
                       const render_ctx &ctx, rendered_page &page)
{
    placed_text pt;
    pt.text = translate_static(substitute(t.content, ctx), ctx);
    if (!t.format.empty())
        pt.text = apply_format(pt.text, t.format);
    pt.plain = t.allow_html ? strip_html(pt.text) : pt.text;
    pt.box = t.geometry;
    pt.box.x = cell_x + t.geometry.x;
    pt.box.y = cell_y + t.geometry.y;
    pt.content_box = pt.box;
    pt.content_box.x += t.padding_left;
    pt.content_box.y += t.padding_top;
    pt.content_box.w -= t.padding_left + t.padding_right;
    pt.content_box.h -= t.padding_top + t.padding_bottom;
    if (pt.content_box.w < 0.0)
        pt.content_box.w = 0.0;
    if (pt.content_box.h < 0.0)
        pt.content_box.h = 0.0;
    pt.typeface = t.typeface;
    pt.foreground = t.foreground;
    pt.halign = t.halign;
    pt.valign = t.valign;
    pt.angle = t.angle;
    pt.allow_html = t.allow_html;
    pt.style = make_style(t);
    pt.link = substitute(t.link, ctx);
    pt.drill = resolve_drill(parse_drill(t.drill), ctx);
    apply_highlight(pt, t.highlight, ctx);
    page.texts.push_back(std::move(pt));
}

/// Render a column's nested cell items (Table/Text only, plan C) inside
/// the cell box and clip the emitted primitives to it, so nothing draws
/// past the column boundary. `depth` guards the recursion (limit 4).
void place_cell_items(const std::vector<std::shared_ptr<item>> &items,
                      double cell_x, double cell_y, double cell_w,
                      double cell_h, const render_ctx &ctx,
                      rendered_page &page, int depth)
{
    if (depth >= 4)
        return;
    const std::size_t t0 = page.texts.size();
    const std::size_t s0 = page.shapes.size();
    for (const auto &it : items)
    {
        if (!it->visible)
            continue;
        if (!print_when_true(it->print_when, ctx))
            continue;
        if (const text_item *t = dynamic_cast<const text_item *>(it.get()))
            place_nested_text(*t, cell_x, cell_y, ctx, page);
        else if (const table_item *nt =
                     dynamic_cast<const table_item *>(it.get()))
            place_table(*nt, cell_x + it->geometry.x, cell_y + it->geometry.y,
                        ctx, page, depth + 1);
        // Other kinds are rejected at template load time.
    }
    // Clip the new primitives to the cell box (nothing may draw past the
    // column boundary). Skip self-moves when nothing was removed yet.
    const rect cb{cell_x, cell_y, cell_w, cell_h};
    std::size_t w = t0;
    for (std::size_t i = t0; i < page.texts.size(); ++i)
    {
        if (clip_rect(page.texts[i].box, cb) &&
            clip_rect(page.texts[i].content_box, cb))
        {
            if (i != w)
                page.texts[w] = std::move(page.texts[i]);
            ++w;
        }
    }
    page.texts.resize(w);
    w = s0;
    for (std::size_t i = s0; i < page.shapes.size(); ++i)
    {
        if (clip_rect(page.shapes[i].box, cb))
        {
            if (i != w)
                page.shapes[w] = std::move(page.shapes[i]);
            ++w;
        }
    }
    page.shapes.resize(w);
}

/// Expand a TableItem into placed header/data cells (text + cell
/// backgrounds + border shapes). The data rows come from the band's
/// context: the current row inside a Data band, otherwise the whole row
/// set (group rows in a GroupFooter, all rows elsewhere). Rows that do not
/// fit the item box are truncated. `depth` guards the nested-cell
/// recursion (plan C limit: 4).
void place_table(const table_item &tb, double left, double top,
                 const render_ctx &ctx, rendered_page &page, int depth = 0)
{
    // Primitive span of this table (header/data/summary cells only; the
    // nested-cell recursion also pushes inside this window): recorded so
    // the HTML backend can wrap the table in a neutral scheda-table
    // container carrying the semantic snapshot.
    const std::size_t t0 = page.texts.size();
    const std::size_t s0 = page.shapes.size();

    // Shared resolution: typed columns win, columns_json is the lazy
    // designer/building-API entry point.
    std::vector<table_column> cols = table_resolved_columns(tb);
    if (cols.empty())
        return;

    const double rh = tb.row_height > 0.0 ? tb.row_height : 20.0;
    const color header_bg = tb.background_mode == 1
                                ? tb.background_color
                                : color::rgb(237, 237, 237);
    const color border_c = tb.border_color;
    const double border_w = tb.border_line_size > 0.0 ? tb.border_line_size : 1.0;

    // Data-row height: the base row height, raised to fit the tallest
    // nested cell item (plan C). Nested item geometries are cell-relative.
    double row_h = rh;
    for (const table_column &col : cols)
    {
        for (const auto &ci : col.cell_items)
        {
            const double bottom = ci->geometry.y + ci->geometry.h;
            if (bottom > row_h)
                row_h = bottom;
        }
    }

    const auto place_cell = [&](double x, double y, double w, double h,
                                const string &text, const font &typeface,
                                bool bg_opaque, const color &bgc,
                                const string &drill = string())
    {
        place_grid_cell(page, rect{x, y, w, h}, text, typeface,
                        color::rgb(0, 0, 0), bg_opaque, bgc, border_c,
                        border_w, drill);
    };

    // A drill on the table item turns every data cell into a navigation
    // link resolved against the cell's row (plan E); header and summary
    // cells stay plain.
    const drill_spec cell_drill = parse_drill(tb.drill);

    font cell_font; // sans-serif 10
    font header_font;
    header_font.bold = true;

    // Header row.
    double x = left;
    placed_table snap;
    snap.box = rect{left, top, tb.geometry.w, tb.geometry.h};
    // Carry the authoring tag (element alias upgrade marker) and objectName
    // through to the HTML container (data-upgrade / data-name).
    snap.upgrade = tb.upgrade;
    snap.name = tb.name;
    for (const table_column &col : cols)
    {
        string header = translate_static(substitute(col.header, ctx), ctx);
        if (header.empty())
            header = col.header;
        place_cell(x, top, col.width, rh, header, header_font, true,
                   header_bg);
        snap.headers.push_back(header);
        snap.col_widths.push_back(col.width);
        x += col.width;
    }

    // Data rows.
    const std::vector<row_snapshot> *rows = ctx.group_rows != nullptr
                                                ? ctx.group_rows.get()
                                                : ctx.report_rows.get();
    std::vector<row_snapshot> single_row;
    if (rows == nullptr && ctx.row != nullptr)
    {
        single_row.push_back(*ctx.row);
        rows = &single_row;
    }
    if (rows == nullptr)
        return;

    const std::size_t max_rows = static_cast<std::size_t>(
        std::max(0.0, std::floor((tb.geometry.h - rh) / row_h)));
    const std::size_t nrows =
        max_rows < rows->size() ? max_rows : rows->size();

    // Reserve once for the whole table: every cell pushes one text and
    // one or two shapes, nested cell items and the summary row add more,
    // so the exact worst case avoids reallocation entirely (a 100k-row
    // stress profile showed ~6% of render time in vector growth).
    std::size_t cell_slots = (nrows + 1) * cols.size() + cols.size();
    for (const table_column &col : cols)
        cell_slots += col.cell_items.size();
    page.texts.reserve(page.texts.size() + cell_slots);
    page.shapes.reserve(page.shapes.size() + 2 * cell_slots);

    for (std::size_t i = 0; i < nrows; ++i)
    {
        render_ctx row_ctx = ctx;
        row_ctx.row = &(*rows)[i];
        row_ctx.row_number = static_cast<long>(i + 1);
        const bool zebra_fill = tb.zebra && (i % 2 == 1);
        const double cy = top + rh + row_h * static_cast<double>(i);
        const string drill = resolve_drill(cell_drill, row_ctx);
        placed_table_row snap_row;
        snap_row.drill = drill;
        double cx = left;
        for (const table_column &col : cols)
        {
            if (col.cell_items.empty())
            {
                const string value = substitute(col.value, row_ctx);
                place_cell(cx, cy, col.width, row_h, value, cell_font,
                           zebra_fill, tb.zebra_color, drill);
                snap_row.cells.push_back(value);
            }
            else
            {
                // Empty text keeps the cell frame/background; the nested
                // items carry the content.
                place_cell(cx, cy, col.width, row_h, "", cell_font,
                           zebra_fill, tb.zebra_color, drill);
                place_cell_items(col.cell_items, cx, cy, col.width, row_h,
                                 row_ctx, page, depth);
                snap_row.cells.push_back("");
            }
            cx += col.width;
        }
        snap.rows.push_back(std::move(snap_row));
    }

    // Summary row: columns with a non-empty `summary` append one bold row
    // (header background) aggregating the row set. The table box must
    // leave room for it — the data-row capacity formula is unchanged, so
    // the summary row only renders when it fits below the data rows.
    bool has_summary = false;
    for (const table_column &col : cols)
        has_summary = has_summary || !col.summary.empty();
    if (has_summary && nrows < max_rows)
    {
        // Evaluate the column's value expression per row and aggregate:
        // sum / avg / min / max use the numeric value, count ignores it.
        const auto summary_number = [&](const table_column &col,
                                        const std::vector<row_snapshot> &rs)
        {
            double acc = 0.0;
            double best = 0.0;
            for (std::size_t i = 0; i < rs.size(); ++i)
            {
                render_ctx row_ctx = ctx;
                row_ctx.row = &rs[i];
                row_ctx.row_number = static_cast<long>(i + 1);
                const double v =
                    to_number(substitute(col.value, row_ctx));
                if (col.summary == "min" || col.summary == "max")
                {
                    if (i == 0 || (col.summary == "min" && v < best) ||
                        (col.summary == "max" && v > best))
                        best = v;
                }
                else
                    acc += v;
            }
            if (col.summary == "avg")
                acc /= static_cast<double>(rs.size());
            return col.summary == "min" || col.summary == "max" ? best
                                                                : acc;
        };

        const double sy = top + rh + row_h * static_cast<double>(nrows);
        double cx = left;
        bool leading = true;
        placed_table_row snap_row;
        snap_row.is_summary = true;
        for (const table_column &col : cols)
        {
            string text;
            if (col.summary.empty())
            {
                // The leading un-aggregated column carries the summary
                // label (Crystal Reports style).
                if (leading)
                    text = translate_static(
                        substitute(tb.summary_label, ctx), ctx);
            }
            else if (col.summary == "count")
                text = std::to_string(rows->size());
            else if (col.summary == "sum" || col.summary == "avg" ||
                     col.summary == "min" || col.summary == "max")
                text = format_number(summary_number(col, *rows));
            leading = false;
            place_cell(cx, sy, col.width, rh, text, header_font, true,
                       header_bg);
            snap_row.cells.push_back(text);
            cx += col.width;
        }
        snap.rows.push_back(std::move(snap_row));
    }

    // Record the semantic snapshot for the HTML backend's neutral
    // scheda-table container. Nested cell tables (plan C: a Table inside
    // a data cell) stay fully static: their primitives are interleaved
    // with the outer table's, so no clean span exists. Nested tables
    // (depth > 0) likewise keep the static rendering.
    const bool plain_cells =
        std::all_of(cols.begin(), cols.end(),
                    [](const table_column &c)
                    { return c.cell_items.empty(); });
    if (depth == 0 && plain_cells)
    {
        snap.shapes_begin = s0;
        snap.shapes_end = page.shapes.size();
        snap.texts_begin = t0;
        snap.texts_end = page.texts.size();
        page.tables.push_back(std::move(snap));
    }
}

/// Expand a CrossTabItem into a row x column grid: row keys come from
/// rows_field, column keys from cols_field, and each cell aggregates
/// op(value) over the matching rows. Keys keep first-appearance order (no
/// sorting — same strategy as single-level grouping). The grid clips to
/// the item box; keys beyond the visible rows/columns are dropped, while
/// the row/column totals still aggregate the full row set.
void place_cross_tab(const cross_tab_item &ct, double left, double top,
                     const render_ctx &ctx, rendered_page &page)
{
    // Row set: same resolution as place_table (Data band = current group
    // rows, elsewhere = the whole row set, single row as a fallback).
    const std::vector<row_snapshot> *rows = ctx.group_rows != nullptr
                                                ? ctx.group_rows.get()
                                                : ctx.report_rows.get();
    std::vector<row_snapshot> single_row;
    if (rows == nullptr && ctx.row != nullptr)
    {
        single_row.push_back(*ctx.row);
        rows = &single_row;
    }
    if (rows == nullptr)
        return;

    const double rh = ct.cell_height > 0.0 ? ct.cell_height : 20.0;
    const double rw = ct.row_header_width > 0.0 ? ct.row_header_width : 80.0;
    const double cw = ct.col_width > 0.0 ? ct.col_width : 50.0;
    const color header_bg = ct.background_mode == 1
                                ? ct.background_color
                                : color::rgb(237, 237, 237);
    const color border_c = ct.border_color;
    const double border_w = ct.border_line_size > 0.0 ? ct.border_line_size : 1.0;

    const auto place_cell = [&](double x, double y, double w,
                                const string &text, const font &typeface,
                                bool bg_opaque, const color &bgc)
    {
        place_grid_cell(page, rect{x, y, w, rh}, text, typeface,
                        color::rgb(0, 0, 0), bg_opaque, bgc, border_c,
                        border_w);
    };

    font cell_font; // sans-serif 10
    font header_font;
    header_font.bold = true;

    // One pass over the row set: collect ordered keys and per-cell
    // aggregates. Rows whose row or column key is empty are skipped.
    const bool count_only = ct.op == "count";
    std::vector<string> row_keys;
    std::vector<string> col_keys;
    std::set<string> seen_rows;
    std::set<string> seen_cols;
    std::map<string, double> cell_sum;
    std::map<string, long long> cell_cnt;
    std::map<string, double> row_sum;
    std::map<string, long long> row_cnt;
    std::map<string, double> col_sum;
    std::map<string, long long> col_cnt;
    long long grand_cnt = 0;
    double grand_sum = 0.0;
    for (std::size_t i = 0; i < rows->size(); ++i)
    {
        render_ctx row_ctx = ctx;
        row_ctx.row = &(*rows)[i];
        row_ctx.row_number = static_cast<long>(i + 1);
        const string rk = substitute(ct.rows_field, row_ctx);
        const string ck = substitute(ct.cols_field, row_ctx);
        if (rk.empty() || ck.empty())
            continue;
        if (seen_rows.insert(rk).second)
            row_keys.push_back(rk);
        if (seen_cols.insert(ck).second)
            col_keys.push_back(ck);
        const string key = rk + '\x1f' + ck;
        cell_cnt[key] += 1;
        row_cnt[rk] += 1;
        col_cnt[ck] += 1;
        grand_cnt += 1;
        if (!count_only)
        {
            const double v = to_number(substitute(ct.value, row_ctx));
            cell_sum[key] += v;
            row_sum[rk] += v;
            col_sum[ck] += v;
            grand_sum += v;
        }
    }
    if (row_keys.empty() || col_keys.empty())
        return;

    // Visible extent: header row + as many data rows/columns as fit the
    // item box.
    const std::size_t max_cols = static_cast<std::size_t>(
        std::max(0.0, std::floor((ct.geometry.w - rw) / cw)));
    const std::size_t max_rows = static_cast<std::size_t>(
        std::max(0.0, std::floor((ct.geometry.h - rh) / rh)));
    if (max_cols == 0 || max_rows == 0)
        return;
    const std::size_t ncols =
        max_cols < col_keys.size() ? max_cols : col_keys.size();
    const std::size_t nrows =
        max_rows < row_keys.size() ? max_rows : row_keys.size();

    // Aggregated value of one cell / one total: count ignores `value`.
    const auto total_text = [&](double sum, long long n)
    {
        if (count_only)
            return std::to_string(n);
        if (n == 0)
            return string("0");
        return ct.op == "avg" ? format_number(sum / static_cast<double>(n))
                              : format_number(sum);
    };
    const auto cell_text = [&](const string &rk, const string &ck)
    {
        const string key = rk + '\x1f' + ck;
        const auto ci = cell_cnt.find(key);
        const long long n = ci == cell_cnt.end() ? 0 : ci->second;
        if (count_only)
            return std::to_string(n);
        const auto si = cell_sum.find(key);
        const double s = si == cell_sum.end() ? 0.0 : si->second;
        if (n == 0)
            return string("0");
        return ct.op == "avg" ? format_number(s / static_cast<double>(n))
                              : format_number(s);
    };

    // Header row: label + column keys (+ a "Total" head for column totals).
    {
        const string label =
            translate_static(substitute(ct.label, ctx), ctx);
        double x = left;
        place_cell(x, top, rw, label, header_font, true, header_bg);
        x += rw;
        for (std::size_t c = 0; c < ncols; ++c)
        {
            place_cell(x, top, cw, col_keys[c], header_font, true, header_bg);
            x += cw;
        }
        if (ct.show_col_totals)
            place_cell(x, top, cw, "Total", header_font, true, header_bg);
    }

    // Data rows: row key + aggregated cells (+ row total).
    for (std::size_t r = 0; r < nrows; ++r)
    {
        const double y = top + rh * static_cast<double>(r + 1);
        double x = left;
        place_cell(x, y, rw, row_keys[r], header_font, true, header_bg);
        x += rw;
        for (std::size_t c = 0; c < ncols; ++c)
        {
            place_cell(x, y, cw, cell_text(row_keys[r], col_keys[c]),
                       cell_font, false, color::rgb(0, 0, 0));
            x += cw;
        }
        if (ct.show_row_totals)
        {
            const auto ri = row_cnt.find(row_keys[r]);
            const long long n = ri == row_cnt.end() ? 0 : ri->second;
            const auto si = row_sum.find(row_keys[r]);
            place_cell(x, y, cw,
                       total_text(si == row_sum.end() ? 0.0 : si->second, n),
                       header_font, true, header_bg);
        }
    }

    // Column totals row (+ grand total in the corner when both totals are
    // on).
    if (ct.show_col_totals)
    {
        const double y = top + rh * static_cast<double>(nrows + 1);
        double x = left;
        place_cell(x, y, rw, "Total", header_font, true, header_bg);
        x += rw;
        for (std::size_t c = 0; c < ncols; ++c)
        {
            const auto ci = col_cnt.find(col_keys[c]);
            const long long n = ci == col_cnt.end() ? 0 : ci->second;
            const auto si = col_sum.find(col_keys[c]);
            place_cell(x, y, cw,
                       total_text(si == col_sum.end() ? 0.0 : si->second, n),
                       header_font, true, header_bg);
            x += cw;
        }
        if (ct.show_row_totals)
            place_cell(x, y, cw, total_text(grand_sum, grand_cnt),
                       header_font, true, header_bg);
    }
}

/// Place a band's items into `page` with the band top-left at (left, top).
void place_band(const band &b, double left, double top, double band_w,
                double band_h, const string &band_path,
                const render_ctx &ctx, rendered_page &page)
{
    // Note: no reserve here on purpose. A band holds only a handful of
    // items, so an exact reserve would reallocate and move the whole
    // vector on every band (several per page) and defeat the amortised
    // doubling of push_back. place_table does its own one-shot reserve
    // where the row count is known.
    for (std::size_t item_i = 0; item_i < b.items.size(); ++item_i)
    {
        const auto &it = b.items[item_i];
        if (!it->visible)
            continue;
        if (!print_when_true(it->print_when, ctx))
            continue;

        // Anchored items keep their distance from the band's right/bottom
        // edge instead of the left/top, so they follow container resizes.
        const double ix = left + (it->anchor_right
                                      ? band_w - it->geometry.right()
                                      : it->geometry.x);
        const double iy = top + (it->anchor_bottom
                                     ? band_h - it->geometry.bottom()
                                     : it->geometry.y);

        if (const text_item *t = dynamic_cast<const text_item *>(it.get()))
        {
            placed_text pt;
            pt.text = translate_static(substitute(t->content, ctx), ctx);
            if (!t->format.empty())
                pt.text = apply_format(pt.text, t->format);
            pt.plain = t->allow_html ? strip_html(pt.text) : pt.text;
            pt.box = t->geometry;
            pt.box.x = ix;
            pt.box.y = iy;
            if (t->auto_width)
            {
                const double w = estimate_text_em(pt.text) * t->typeface.size_pt +
                                 t->padding_left + t->padding_right;
                const double old_w = pt.box.w;
                pt.box.w = w;
                if (t->halign == static_cast<int>(alignment::hcenter))
                    pt.box.x -= (w - old_w) / 2.0;
                else if (t->halign == static_cast<int>(alignment::right))
                    pt.box.x -= (w - old_w);
            }
            pt.content_box = pt.box;
            pt.content_box.x += t->padding_left;
            pt.content_box.y += t->padding_top;
            pt.content_box.w -= t->padding_left + t->padding_right;
            pt.content_box.h -= t->padding_top + t->padding_bottom;
            if (pt.content_box.w < 0.0)
                pt.content_box.w = 0.0;
            if (pt.content_box.h < 0.0)
                pt.content_box.h = 0.0;
            pt.typeface = t->typeface;
            pt.foreground = t->foreground;
            pt.halign = t->halign;
            pt.valign = t->valign;
            pt.angle = t->angle;
            pt.allow_html = t->allow_html;
            pt.style = make_style(*t);
            pt.link = substitute(t->link, ctx);
            pt.drill = resolve_drill(parse_drill(t->drill), ctx);
            apply_highlight(pt, t->highlight, ctx);
            page.texts.push_back(std::move(pt));
        }
        else if (const shape_item *s =
                     dynamic_cast<const shape_item *>(it.get()))
        {
            placed_shape ps;
            ps.box = s->geometry;
            ps.box.x = ix;
            ps.box.y = iy;
            ps.shape = s->shape;
            ps.stroke.c = s->stroke_color;
            ps.stroke.width = s->stroke_width;
            ps.stroke.style = static_cast<line_style>(s->stroke_style);
            ps.fill.c = s->fill_color;
            ps.fill.solid = s->filled;
            ps.corner_radius = s->corner_radius;
            ps.opacity = s->opacity;
            ps.drill = resolve_drill(parse_drill(s->drill), ctx);
            page.shapes.push_back(std::move(ps));
        }
        else if (const image_item *im =
                     dynamic_cast<const image_item *>(it.get()))
        {
            placed_image pi;
            pi.box = im->geometry;
            pi.box.x = ix;
            pi.box.y = iy;
            pi.source = substitute(im->source, ctx);
            pi.scale = im->scale;
            pi.keep_aspect_ratio = im->keep_aspect_ratio;
            pi.center = im->center;
            pi.style = make_style(*im);
            pi.link = substitute(im->link, ctx);
            // Stable model id: the HTML 3D container carries it as
            // data-ext-id so a plugin can match browser state (camera)
            // against this model item.
            pi.id = band_path + ".items[" + std::to_string(item_i) + "]";
            pi.name = im->name;
            page.images.push_back(std::move(pi));
        }
        else if (const barcode_item *bc =
                     dynamic_cast<const barcode_item *>(it.get()))
        {
            placed_barcode pb;
            pb.box = bc->geometry;
            pb.box.x = ix;
            pb.box.y = iy;
            pb.value = substitute(bc->value, ctx);
            pb.symbology = bc->symbology;
            pb.scale = bc->scale;
            pb.show_text = bc->show_text;
            pb.foreground = bc->foreground;
            pb.border_width = bc->border_width;
            pb.style = make_style(*bc);
            page.barcodes.push_back(std::move(pb));
        }
        else if (const chart_item *ch =
                     dynamic_cast<const chart_item *>(it.get()))
        {
            placed_chart pc = make_chart(*ch, ctx);
            pc.box.x = ix;
            pc.box.y = iy;
            pc.drill = resolve_drill(parse_drill(ch->drill), ctx);
            page.charts.push_back(std::move(pc));
        }
        else if (const subreport_item *sr =
                     dynamic_cast<const subreport_item *>(it.get()))
        {
            place_subreport(*sr, ix, iy, ctx, page);
        }
        else if (const table_item *tb =
                     dynamic_cast<const table_item *>(it.get()))
        {
            place_table(*tb, ix, iy, ctx, page);
        }
        else if (const cross_tab_item *ct =
                     dynamic_cast<const cross_tab_item *>(it.get()))
        {
            place_cross_tab(*ct, ix, iy, ctx, page);
        }
        else if (const plugin_item *pl =
                     dynamic_cast<const plugin_item *>(it.get()))
        {
            // Plugin-owned element: the fragment is substituted like any
            // item string; the referenced $D{} columns ride along as a
            // row snapshot (current row inside a Data band, every row
            // otherwise) so plugins can rebuild aggregate semantics.
            placed_plugin pp;
            pp.box = pl->geometry;
            pp.box.x = ix;
            pp.box.y = iy;
            pp.tag = pl->tag;
            pp.xml = substitute(pl->xml, ctx);
            pp.drill = resolve_drill(parse_drill(pl->drill), ctx);
            pp.style = make_style(*pl);
            // Stable model id (see placed_plugin::id): the HTML
            // container's data-ext-id, the state key a plugin matches
            // browser-collected charts/models against.
            pp.id = band_path + ".items[" + std::to_string(item_i) + "]";
            pp.name = pl->name;
            collect_dollar_columns(pl->xml, pp.cols);
            const auto add_row = [&](const row_snapshot &r)
            {
                std::vector<string> vals;
                vals.reserve(pp.cols.size());
                for (const string &c : pp.cols)
                {
                    const auto found = r.find(c);
                    vals.push_back(found != r.end() ? found->second
                                                    : string());
                }
                pp.rows.push_back(std::move(vals));
            };
            if (ctx.row != nullptr)
                add_row(*ctx.row);
            else if (ctx.report_rows != nullptr)
            {
                for (const row_snapshot &r : *ctx.report_rows)
                    add_row(r);
            }
            page.plugins.push_back(std::move(pp));
        }
    }
}

/// A body section that flows vertically across pages.
struct section
{
    const band *b = nullptr;
    double height = 0.0;
    render_ctx ctx;
    bool break_after = false; ///< TearOffBand: force a page break afterwards
    string path;              ///< model path of the band (band_set::paths)
};

/// Lay out a SubReport item: load the external template, render it against
/// the current data context and translate the child primitives into the
/// item box (clipped to its height). Failures leave an explanatory note
/// instead of silently disappearing.
void place_subreport(const subreport_item &sr, double left, double top,
                     const render_ctx &ctx, rendered_page &page)
{
    // `left`/`top` are absolute page coordinates (place_band already folded
    // in the item geometry and anchor adjustments); the geometry's own x/y
    // must not be added again.
    rect box = sr.geometry;
    box.x = left;
    box.y = top;

    // A dashed outline + message marks a broken reference on the page.
    auto note = [&](const string &msg)
    {
        placed_shape ps;
        ps.box = box;
        ps.shape = shape_type::rectangle;
        ps.stroke.c = color::rgb(192, 57, 43);
        ps.stroke.width = 0.8;
        ps.stroke.style = line_style::dashed;
        ps.fill.solid = false;
        page.shapes.push_back(ps);
        placed_text pt;
        pt.text = msg;
        pt.plain = msg;
        pt.box = rect{box.x + 3, box.y + 2, box.w - 6, box.h - 4};
        pt.content_box = pt.box;
        pt.foreground = color::rgb(192, 57, 43);
        pt.halign = static_cast<int>(alignment::left);
        pt.valign = static_cast<int>(alignment::top);
        page.texts.push_back(std::move(pt));
    };

    if (ctx.subreport_depth >= 8)
    {
        note("SubReport: nesting too deep");
        return;
    }
    if (ctx.sources == nullptr)
    {
        note("SubReport: no data sources available");
        return;
    }

    // Resolve the named source before touching the template so a broken
    // reference reports the data problem rather than a file error.
    row_source *named = nullptr;
    if (!sr.datasource.empty())
    {
        const auto found = ctx.sources->find(sr.datasource);
        if (found == ctx.sources->end())
        {
            note("SubReport: data source not found: " + sr.datasource);
            return;
        }
        named = found->second;
    }

    const string path = substitute(sr.source, ctx);
    if (path.empty())
    {
        note("SubReport: empty template path");
        return;
    }
    // Parse the child template once per path and reuse it for later rows:
    // a subreport repeated on every data row must not re-read the file.
    string err;
    std::shared_ptr<report_model> child_model;
    if (ctx.subreport_cache != nullptr)
    {
        const auto cached = ctx.subreport_cache->find(path);
        if (cached != ctx.subreport_cache->end())
            child_model = cached->second;
    }
    if (child_model == nullptr)
    {
        child_model = std::make_shared<report_model>();
        if (!read_report_xml_file(path, *child_model, err))
        {
            note("SubReport: " + err);
            return;
        }
        if (ctx.subreport_cache != nullptr)
            (*ctx.subreport_cache)[path] = child_model;
    }
    const report_model &child = *child_model;

    // Child data: a named source from the parent registry, the parent row
    // when no source is given, or the parent registry as a fallback so the
    // child template may declare its own Data band datasource.
    // Keep the full parent registry and override the three conventional
    // keys so the child may reference any source by its real name too.
    std::map<string, row_source *> child_sources;
    single_row_source row_src(ctx.row);
    if (named != nullptr)
    {
        child_sources = *ctx.sources;
        child_sources[sr.datasource] = named;
        child_sources[""] = named;
        child_sources["rows"] = named;
    }
    else if (ctx.row != nullptr)
    {
        child_sources[""] = &row_src;
        child_sources["rows"] = &row_src;
    }
    else
    {
        child_sources = *ctx.sources;
    }

    // The parent snapshot (layout_report_multi) has already consumed every
    // cursor to exhaustion; rewind the ones the child is about to read so
    // the subreport actually sees its rows. The parent layout works from the
    // snapshot afterwards, so rewinding is safe. Single-row cursors are
    // created fresh per row above and need no reset.
    for (auto &kv : child_sources)
        kv.second->rewind();

    const band_set cbs = classify(child.page_);
    layout_data cdata;
    if (!snapshot_data(child.page_, cbs, child_sources, cdata, err))
    {
        note("SubReport: " + err);
        return;
    }

    // Stage-F: precompute `$R{}` running totals for the child template too.
    // layout_report_multi does this at the top level; the subreport path
    // reaches layout_flow directly and must not skip it.
    {
        std::set<string> needed;
        collect_running_tokens(child.page_, needed);
        compute_running_totals(cdata, needed);
    }

    render_ctx child_ctx = ctx;
    child_ctx.subreport_depth = ctx.subreport_depth + 1;
    // Plan F: the child template sees the parent's effective parameters,
    // its own defaults filling in any name the parent did not supply. A
    // child parameter with neither is reported like a parent one.
    variables_map child_params;
    if (ctx.params != nullptr)
        child_params = *ctx.params;
    for (const report_parameter &p : child.parameters)
    {
        if (!p.default_value.empty() &&
            child_params.find(p.name) == child_params.end())
            child_params[p.name] = p.default_value;
    }
    for (const report_parameter &p : child.parameters)
    {
        if (child_params.find(p.name) == child_params.end())
        {
            note("SubReport: parameter \"" + p.name + "\" is required");
            return;
        }
    }
    child_ctx.params = &child_params;
    layout_result cres;
    if (!layout_flow(child, cbs, cdata, ctx.vars, &child_params,
                     ctx.language, ctx.page_count, &child_sources,
                     child_ctx.subreport_depth, cres, err))
    {
        note("SubReport: " + err);
        return;
    }
    if (cres.pages.empty())
        return;

    // Translate the child's first page into the item box and clip to it.
    const rendered_page &cp = cres.pages.front();
    const double dx = box.x;
    const double dy = box.y;
    const double bottom = box.y + box.h;
    const double right = box.x + box.w;

    auto clip_box = [&](rect &r)
    {
        r.x += dx;
        r.y += dy;
        if (r.x > right || r.y > bottom)
            return false;
        if (r.x + r.w > right)
            r.w = right - r.x;
        if (r.y + r.h > bottom)
            r.h = bottom - r.y;
        return r.w > 0.5 && r.h > 0.5;
    };

    for (const placed_shape &s : cp.shapes)
    {
        placed_shape c = s;
        if (clip_box(c.box))
            page.shapes.push_back(std::move(c));
    }
    for (const placed_image &im : cp.images)
    {
        placed_image c = im;
        // Prefix the child model id so a subreport container cannot
        // collide with a same-path item of the parent template (the
        // browser state key stays unique per container).
        if (!c.id.empty())
            c.id = "subreport:" + c.id;
        if (clip_box(c.box))
            page.images.push_back(std::move(c));
    }
    for (const placed_barcode &bc : cp.barcodes)
    {
        placed_barcode c = bc;
        if (clip_box(c.box))
            page.barcodes.push_back(std::move(c));
    }
    for (const placed_chart &ch : cp.charts)
    {
        placed_chart c = ch;
        if (clip_box(c.box))
            page.charts.push_back(std::move(c));
    }
    for (const placed_plugin &pl : cp.plugins)
    {
        placed_plugin c = pl;
        if (!c.id.empty())
            c.id = "subreport:" + c.id;
        if (clip_box(c.box))
            page.plugins.push_back(std::move(c));
    }
    for (const placed_text &t : cp.texts)
    {
        placed_text c = t;
        // Failure notes ("SubReport: ...") are diagnostics, not content:
        // let them pass the item clip so a broken nested reference stays
        // visible all the way up the recursion chain.
        if (c.text.rfind("SubReport:", 0) == 0)
        {
            c.box.x += dx;
            c.box.y += dy;
            c.content_box.x += dx;
            c.content_box.y += dy;
            page.texts.push_back(std::move(c));
            continue;
        }
        if (!clip_box(c.box))
            continue;
        c.content_box.x += dx;
        c.content_box.y += dy;
        if (c.content_box.y + c.content_box.h > bottom)
            c.content_box.h = bottom - c.content_box.y;
        if (c.content_box.h > 0.5)
            page.texts.push_back(std::move(c));
    }
}

/// Build sections and flow them into pages. Free of cursor access so the
/// second (page-totals) pass can re-run over the same snapshot. `page_count`
/// may be nullptr on the first pass; `$V{pageCount}` then expands to "".
/// `sources` is the named cursor registry SubReport items resolve against;
/// `subreport_depth` carries the SubReport nesting level so self-referencing
/// templates terminate (see place_subreport).
bool layout_flow(const report_model &model, const band_set &bs,
                 layout_data &data, const variables_map *variables,
                 const variables_map *params, const string *language,
                 const long *page_count,
                 const std::map<string, row_source *> *sources,
                 int subreport_depth, layout_result &out, string &error)
{
    const page &p = model.page_;
    const double content_left = p.margin_left;
    const double content_width =
        p.page_size.w - p.margin_left - p.margin_right;
    if (content_width <= 0.0)
    {
        error = "non-positive content width (check page margins)";
        return false;
    }

    const double header_h =
        bs.page_header != nullptr ? band_height(*bs.page_header) : 0.0;
    const double footer_h =
        bs.page_footer != nullptr ? band_height(*bs.page_footer) : 0.0;

    const double body_top = p.margin_top + header_h;
    const double body_bottom = p.page_size.h - p.margin_bottom - footer_h;
    const double body_height = body_bottom - body_top;
    if (body_height <= 0.0)
    {
        error = "non-positive body height (page too small)";
        return false;
    }

    // Resolve the SubDetail's nested band roles (DataHeader/Data/DataFooter).
    const band *child_header = nullptr;
    const band *child_data = nullptr;
    const band *child_footer = nullptr;
    if (bs.sub_detail != nullptr)
    {
        for (const auto &nb : bs.sub_detail->bands)
        {
            switch (nb->type)
            {
            case band_type::data_header:
                child_header = nb.get();
                break;
            case band_type::data:
                child_data = nb.get();
                break;
            case band_type::data_footer:
                child_footer = nb.get();
                break;
            default:
                break;
            }
        }
    }

    // Build the ordered body sections. Each section's ctx.row points into
    // data.rows_buf (or a pooled child-filter / band-filter vector), so all
    // of them must survive until the page-flow loop below.
    std::vector<section> sections;
    std::shared_ptr<std::vector<row_snapshot>> all_rows;
    std::vector<std::shared_ptr<std::vector<row_snapshot>>> child_filter_pool;
    // Rows kept by the band-level printWhen filter: declared at function
    // scope because section ctx.row pointers reference them after the
    // data-block below goes out of scope.
    std::vector<row_snapshot> visible_buf;
    long current_page = 1;
    render_ctx base;
    base.vars = variables;
    base.params = params;
    base.page = &current_page;
    base.page_count = page_count;
    // One variable table per layout pass: `$E{}` assignments persist across
    // items and sections of the same pass, and each pass restarts clean.
    std::map<string, string> script_vars;
    base.script_vars = &script_vars;
    // One function table per layout pass: `$E{}` function definitions
    // persist alongside the variables.
    std::map<string, script_function> script_fns;
    base.script_fns = &script_fns;
    base.sources = sources;
    base.subreport_depth = subreport_depth;
    base.model = &model;
    base.language = language;
    // Stage-F: `$R{}` running totals, indexed by data row number.
    base.running = &data.running_totals;
    base.highlight_cache = &data.highlight_cache;
    base.subreport_cache = &data.subreport_cache;
    // Global <Script> blocks: executed once per layout pass, in document
    // order, before any band is built. They register `$E{}` functions and
    // seed `$E{}` variables used by every band and item of the report.
    // Script blocks are the exec entry point of the replacement-engine
    // contract; the built-in parser runs them otherwise.
    for (std::size_t i = 0; i < model.scripts.size(); ++i)
    {
        if (!exec_script(model.scripts[i], &script_vars, error, &script_fns))
        {
            error = "global script #" + std::to_string(i + 1) + ": " +
                    error;
            return false;
        }
    }
    const std::vector<row_snapshot> &rows_buf = data.rows_buf;

    auto push_band = [&](const band *b, const render_ctx &ctx)
    {
        if (b == nullptr)
            return;
        double h = band_height(*b);
        if (b->auto_height)
            h = estimate_auto_height(*b, ctx, h);
        if (h > 0.0)
        {
            string path;
            const auto found = bs.paths.find(b);
            if (found != bs.paths.end())
                path = found->second;
            sections.push_back(section{b, h, ctx, false, path});
        }
    };
    push_band(bs.report_header, base);
    push_band(bs.data_header, base);

    auto push_sub_detail = [&](const row_snapshot &master)
    {
        if (bs.sub_detail == nullptr || child_data == nullptr)
            return;

        const bool linked = !bs.sub_detail->master_field.empty() &&
                            !bs.sub_detail->detail_field.empty();
        const string master_key =
            linked ? (master.find(bs.sub_detail->master_field) != master.end()
                          ? master.at(bs.sub_detail->master_field)
                          : string())
                   : string();

        auto filtered = std::make_shared<std::vector<row_snapshot>>();
        for (const row_snapshot &c : data.child_rows)
        {
            if (!linked)
            {
                filtered->push_back(c);
                continue;
            }
            const auto it = c.find(bs.sub_detail->detail_field);
            if (it != c.end() && it->second == master_key)
                filtered->push_back(c);
        }
        // An empty child set suppresses the whole SubDetail (header, rows and
        // footer) unless printIfEmpty is set.
        if (filtered->empty() && !bs.sub_detail->print_if_empty)
            return;
        child_filter_pool.push_back(filtered);

        if (bs.sub_detail_header != nullptr)
            push_band(bs.sub_detail_header, base);
        push_band(child_header, base);

        std::size_t child_index = 0;
        for (const row_snapshot &snap : *filtered)
        {
            render_ctx ctx = base;
            ctx.row = &snap;
            ctx.row_number = static_cast<long>(child_index + 1);
            ctx.zebra_row = (child_index % 2 == 1);
            ++child_index;
            push_band(child_data, ctx);
        }

        if (child_footer != nullptr)
        {
            render_ctx ctx = base;
            ctx.report_rows = filtered;
            push_band(child_footer, ctx);
        }
        if (bs.sub_detail_footer != nullptr)
            push_band(bs.sub_detail_footer, base);
    };

    if (bs.data != nullptr && data.has_data)
    {
        // Band-level printWhen hides whole rows BEFORE placement and
        // aggregation: hidden rows neither occupy space nor count in
        // $S{} totals. The visible subset also renumbers $V{row} and
        // the zebra stripes.
        const bool band_filter = !bs.data->print_when.empty();
        visible_buf.clear();
        if (band_filter)
        {
            visible_buf.reserve(rows_buf.size());
            for (const row_snapshot &snap : rows_buf)
            {
                render_ctx ctx = base;
                ctx.row = &snap;
                if (print_when_true(bs.data->print_when, ctx))
                    visible_buf.push_back(snap);
            }
        }
        const std::vector<row_snapshot> &shown =
            band_filter ? visible_buf : rows_buf;

        all_rows =
            std::make_shared<std::vector<row_snapshot>>(shown);

        // Plan D: multi-level grouping. Each GroupHeader in document order
        // opens one nesting level; a header without its own groupKey
        // inherits the Data band's group_key (legacy single-level syntax),
        // and footers pair with headers by position (they may be fewer).
        struct group_level
        {
            string key_expr;
            const band *header = nullptr;
            const band *footer = nullptr;
        };
        std::vector<group_level> levels;
        for (const band *gh : bs.group_headers)
        {
            group_level lv;
            lv.key_expr =
                gh->group_key.empty() ? bs.data->group_key : gh->group_key;
            lv.header = gh;
            levels.push_back(std::move(lv));
        }
        // A lone GroupFooter (legacy templates pair it with the Data
        // groupKey) still forms one level.
        if (levels.empty() && !bs.group_footers.empty())
        {
            group_level lv;
            lv.key_expr = bs.data->group_key;
            levels.push_back(std::move(lv));
        }
        for (std::size_t li = 0;
             li < levels.size() && li < bs.group_footers.size(); ++li)
            levels[li].footer = bs.group_footers[li];
        // Levels without a usable key never group (a GroupHeader with no
        // groupKey prints nothing — legacy behaviour).
        std::size_t lc = 0;
        for (std::size_t li = 0; li < levels.size(); ++li)
        {
            if (!levels[li].key_expr.empty())
                levels[lc++] = levels[li];
        }
        levels.resize(lc);

        std::size_t data_row_index = 0;
        if (levels.empty())
        {
            for (const row_snapshot &snap : shown)
            {
                render_ctx ctx = base;
                ctx.row = &snap;
                ctx.row_number = static_cast<long>(data_row_index + 1);
                ctx.zebra_row = (data_row_index % 2 == 1);
                ++data_row_index;
                push_band(bs.data, ctx);
                push_sub_detail(snap);
            }
        }
        else
        {
            // Resolve one level's key for a row: a plain column name is
            // looked up directly (legacy behaviour), anything containing a
            // `$` marker goes through the expression pipeline.
            const auto key_of = [&](const group_level &lv,
                                    const row_snapshot &snap)
            {
                if (lv.key_expr.find('$') == string::npos)
                {
                    const auto it = snap.find(lv.key_expr);
                    return it != snap.end() ? it->second : string();
                }
                render_ctx ctx = base;
                ctx.row = &snap;
                return substitute(lv.key_expr, ctx);
            };

            // Multi-level nesting needs contiguous runs, so the rows are
            // stable-sorted by the key tuple (§4 decision 1); a single
            // level keeps the data-source order (legacy behaviour).
            std::vector<std::size_t> order(shown.size());
            std::vector<std::vector<string>> keys(shown.size());
            for (std::size_t i = 0; i < shown.size(); ++i)
            {
                order[i] = i;
                for (const group_level &lv : levels)
                    keys[i].push_back(key_of(lv, shown[i]));
            }
            if (levels.size() > 1)
            {
                std::stable_sort(order.begin(), order.end(),
                                 [&](std::size_t a, std::size_t b)
                                 {
                                     return keys[a] < keys[b];
                                 });
            }

            // Recursive emission: level 0 groups → nested level 1 groups →
            // … → data rows → the footers in reverse level order.
            std::function<void(std::size_t, std::size_t, std::size_t)>
                emit_level;
            emit_level = [&](std::size_t li, std::size_t begin,
                             std::size_t end)
            {
                if (li >= levels.size())
                {
                    for (std::size_t j = begin; j < end; ++j)
                    {
                        const row_snapshot &snap = shown[order[j]];
                        render_ctx ctx = base;
                        ctx.row = &snap;
                        ctx.row_number =
                            static_cast<long>(data_row_index + 1);
                        ctx.zebra_row = (data_row_index % 2 == 1);
                        ++data_row_index;
                        push_band(bs.data, ctx);
                        push_sub_detail(snap);
                    }
                    return;
                }
                std::size_t j = begin;
                while (j < end)
                {
                    std::size_t k = j + 1;
                    while (k < end &&
                           keys[order[k]][li] == keys[order[j]][li])
                        ++k;
                    auto key =
                        std::make_shared<string>(keys[order[j]][li]);
                    auto group =
                        std::make_shared<std::vector<row_snapshot>>();
                    group->reserve(k - j);
                    for (std::size_t m = j; m < k; ++m)
                        group->push_back(shown[order[m]]);
                    if (levels[li].header != nullptr)
                    {
                        render_ctx ctx = base;
                        ctx.group_key = key;
                        ctx.group_rows = group;
                        push_band(levels[li].header, ctx);
                    }
                    emit_level(li + 1, j, k);
                    if (levels[li].footer != nullptr)
                    {
                        render_ctx ctx = base;
                        ctx.group_key = key;
                        ctx.group_rows = group;
                        push_band(levels[li].footer, ctx);
                    }
                    j = k;
                }
            };
            emit_level(0, 0, order.size());
        }
    }
    render_ctx footer_ctx = base;
    footer_ctx.report_rows = all_rows;
    // TearOffBand prints right after the data and forces a page break, so the
    // data footer and report footer start on a fresh page.
    if (bs.tear_off != nullptr)
    {
        string path;
        const auto found = bs.paths.find(bs.tear_off);
        if (found != bs.paths.end())
            path = found->second;
        sections.push_back(
            section{bs.tear_off, band_height(*bs.tear_off), footer_ctx, true,
                    std::move(path)});
    }
    push_band(bs.data_footer, footer_ctx);
    push_band(bs.report_footer, footer_ctx);

    // Flow sections into pages.
    std::size_t consumed = 0;
    auto path_of = [&](const band *b) -> string
    {
        const auto found = bs.paths.find(b);
        return found != bs.paths.end() ? found->second : string();
    };
    while (consumed < sections.size())
    {
        rendered_page rp;
        rp.page_size = p.page_size;

        if (bs.page_header != nullptr)
            place_band(*bs.page_header, content_left, p.margin_top,
                       content_width, header_h, path_of(bs.page_header),
                       base, rp);
        if (bs.page_footer != nullptr)
            place_band(*bs.page_footer, content_left, body_bottom,
                       content_width, footer_h, path_of(bs.page_footer),
                       base, rp);

        double y = body_top;
        bool placed_any = false;
        while (consumed < sections.size())
        {
            const section &sec = sections[consumed];
            double needed = sec.height;
            // keepTogether tries to hold this section and the next one on the
            // same page; when they do not fit together, both move to a new
            // page.
            if (sec.b->keep_together && consumed + 1 < sections.size())
                needed += sections[consumed + 1].height;
            const bool fits = (y + needed <= body_bottom + 1e-9);
            if (!fits && placed_any)
                break;

            // Alternate row: one full-width band background behind the row,
            // rather than painting every cell.
            if (sec.b->zebra && sec.ctx.zebra_row)
            {
                placed_shape bg;
                bg.shape = shape_type::rectangle;
                bg.box = rect{content_left, y, content_width, sec.height};
                bg.fill.solid = true;
                bg.fill.c = sec.b->zebra_color;
                bg.stroke.style = line_style::none;
                bg.corner_radius = 0;
                bg.opacity = 100;
                rp.shapes.push_back(std::move(bg));
            }
            place_band(*sec.b, content_left, y, content_width, sec.height,
                       sec.path, sec.ctx, rp);
            y += sec.height;
            ++consumed;
            placed_any = true;

            // TearOffBand ends the current page; any remaining sections start
            // on a new one.
            if (sec.break_after && consumed < sections.size())
                break;
        }

        place_watermark(p, base, rp);
        out.pages.push_back(std::move(rp));
        ++current_page;
    }

    // A report with no body content still yields a single page.
    if (out.pages.empty())
    {
        rendered_page rp;
        rp.page_size = p.page_size;
        if (bs.page_header != nullptr)
            place_band(*bs.page_header, content_left, p.margin_top,
                       content_width, header_h, path_of(bs.page_header),
                       base, rp);
        if (bs.page_footer != nullptr)
            place_band(*bs.page_footer, content_left, body_bottom,
                       content_width, footer_h, path_of(bs.page_footer),
                       base, rp);
        place_watermark(p, base, rp);
        out.pages.push_back(std::move(rp));
    }

    collapse_borders(out.pages);

    return true;
}

} // namespace layout_detail

bool layout_report_multi(const report_model &model,
                         const std::map<string, row_source *> &sources,
                         const variables_map *variables,
                         const string *language, layout_result &out,
                         string &error, const variables_map *params)
{
    using namespace layout_detail;

    const band_set bs = classify(model.page_);

    // Plan F: merge the supplied parameter values over the model defaults;
    // a parameter with neither a default nor a supplied value is an error
    // (empty strings count as supplied).
    variables_map effective_params;
    for (const report_parameter &p : model.parameters)
    {
        if (!p.default_value.empty())
            effective_params[p.name] = p.default_value;
    }
    if (params != nullptr)
    {
        for (const auto &kv : *params)
            effective_params[kv.first] = kv.second;
    }
    for (const report_parameter &p : model.parameters)
    {
        if (effective_params.find(p.name) == effective_params.end())
        {
            error = "parameter \"" + p.name +
                    "\" is required (set it before rendering)";
            return false;
        }
    }
    const variables_map *eff = &effective_params;

    layout_data data;
    if (!snapshot_data(model.page_, bs, sources, data, error))
        return false;

    // Stage-F: precompute `$R{}` running totals over the data snapshot.
    {
        std::set<string> needed;
        collect_running_tokens(model.page_, needed);
        compute_running_totals(data, needed);
    }

    // `$V{pageCount}` needs the total page count: run a first pass to count
    // pages, then a second pass with the total known.
    if (uses_page_count(model.page_))
    {
        layout_result first;
        if (!layout_flow(model, bs, data, variables, eff, language, nullptr,
                         &sources, 0, first, error))
            return false;
        const long total = static_cast<long>(first.pages.size());
        return layout_flow(model, bs, data, variables, eff, language, &total,
                           &sources, 0, out, error);
    }
    return layout_flow(model, bs, data, variables, eff, language, nullptr,
                       &sources, 0, out, error);
}

bool layout_report(const report_model &model, row_source *rows,
                   const variables_map *variables, layout_result &out,
                   string &error, const variables_map *params)
{
    std::map<string, row_source *> sources;
    if (rows != nullptr)
    {
        string name;
        for (const auto &b : model.page_.bands)
        {
            if (b->type == band_type::data)
            {
                name = b->datasource;
                break;
            }
        }
        sources[name] = rows;
    }
    return layout_report_multi(model, sources, variables, nullptr, out,
                               error, params);
}

} // namespace scheda
