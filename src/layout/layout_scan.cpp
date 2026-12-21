//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        layout_scan.cpp
/// \brief       Column scanning, aggregation and the data snapshot.
///
///              Split from layout.cpp (batch 3): everything that walks the
///              template to find referenced data columns (`$D{}` fields,
///              aggregate `$V{sum(...)}` columns, chart/table columns),
///              the Stage-F `$R{}` running totals, and `snapshot_data`
///              which copies those columns from the one-shot cursors so
///              both layout passes share the same rows.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-13
//********************************************************************
#include "layout/layout_internal.hpp"

#include "data/json.hpp"

namespace scheda
{
namespace layout_detail
{

namespace
{

void add_column(std::vector<string> &cols, const string &col)
{
    for (const string &c : cols)
    {
        if (c == col)
            return;
    }
    cols.push_back(col);
}

} // namespace

/// Collect the `$D{...}` column names referenced by a string expression.
void collect_dollar_columns(const string &s, std::vector<string> &cols)
{
    std::size_t i = 0;
    while (i < s.size())
    {
        if (s[i] == '$' && i + 2 < s.size() && s[i + 1] == 'D' &&
            s[i + 2] == '{')
        {
            const std::size_t close = s.find('}', i + 3);
            if (close != string::npos)
            {
                add_column(cols, s.substr(i + 3, close - (i + 3)));
                i = close + 1;
                continue;
            }
        }
        ++i;
    }
}

namespace
{

/// Collect the `$D{...}` column names referenced by a table column's
/// nested cell items (plan C: nested tables/texts need their columns
/// snapshotted too).
void collect_cell_item_columns(
    const std::vector<std::shared_ptr<item>> &items,
    std::vector<string> &cols)
{
    for (const auto &ci : items)
    {
        // Drill JSON params and item-level visibility/highlight rules may
        // reference row columns too.
        collect_dollar_columns(ci->drill, cols);
        collect_dollar_columns(ci->print_when, cols);
        collect_dollar_columns(ci->highlight, cols);
        if (const text_item *t = dynamic_cast<const text_item *>(ci.get()))
        {
            collect_dollar_columns(t->content, cols);
            collect_dollar_columns(t->link, cols);
        }
        else if (const table_item *nt =
                        dynamic_cast<const table_item *>(ci.get()))
        {
            for (const table_column &nc : nt->columns)
            {
                collect_dollar_columns(nc.value, cols);
                collect_cell_item_columns(nc.cell_items, cols);
            }
        }
    }
}

/// Collect the `$D{...}` column names referenced by a band (text, barcode
/// and image items alike).
void collect_data_columns(const band &b, std::vector<string> &cols)
{
    // Band-level visibility expression (Data band, evaluated per row).
    collect_dollar_columns(b.print_when, cols);
    for (const auto &it : b.items)
    {
        // Drill JSON params and item-level visibility/highlight rules may
        // reference row columns too.
        collect_dollar_columns(it->drill, cols);
        collect_dollar_columns(it->print_when, cols);
        collect_dollar_columns(it->highlight, cols);
        if (const text_item *t = dynamic_cast<const text_item *>(it.get()))
        {
            collect_dollar_columns(t->content, cols);
            collect_dollar_columns(t->link, cols);
        }
        else if (const barcode_item *bc =
                        dynamic_cast<const barcode_item *>(it.get()))
            collect_dollar_columns(bc->value, cols);
        else if (const image_item *im =
                        dynamic_cast<const image_item *>(it.get()))
        {
            collect_dollar_columns(im->source, cols);
            collect_dollar_columns(im->link, cols);
        }
        else if (const chart_item *ch =
                        dynamic_cast<const chart_item *>(it.get()))
        {
            collect_dollar_columns(ch->category, cols);
            collect_dollar_columns(ch->series, cols);
            collect_dollar_columns(ch->value, cols);
        }
        else if (const table_item *tb =
                        dynamic_cast<const table_item *>(it.get()))
        {
            for (const table_column &col : tb->columns)
            {
                collect_dollar_columns(col.value, cols);
                collect_cell_item_columns(col.cell_items, cols);
            }
        }
        else if (const cross_tab_item *ct =
                        dynamic_cast<const cross_tab_item *>(it.get()))
        {
            collect_dollar_columns(ct->rows_field, cols);
            collect_dollar_columns(ct->cols_field, cols);
            collect_dollar_columns(ct->value, cols);
        }
        else if (const plugin_item *pi =
                        dynamic_cast<const plugin_item *>(it.get()))
            collect_dollar_columns(pi->xml, cols);
    }
}

/// Collect the `$D{...}` column names referenced by chart items in `b`.
void collect_chart_columns(const band &b, std::vector<string> &cols)
{
    for (const auto &it : b.items)
    {
        if (const chart_item *ch = dynamic_cast<const chart_item *>(it.get()))
        {
            collect_dollar_columns(ch->category, cols);
            collect_dollar_columns(ch->series, cols);
            collect_dollar_columns(ch->value, cols);
        }
    }
}

/// Collect the `$D{...}` column names referenced by table items in `b`
/// (a ReportFooter table lists every row, so its columns must be snapshotted
/// like chart columns).
void collect_table_columns(const band &b, std::vector<string> &cols)
{
    for (const auto &it : b.items)
    {
        if (const table_item *tb = dynamic_cast<const table_item *>(it.get()))
        {
            for (const table_column &col : tb->columns)
            {
                collect_dollar_columns(col.value, cols);
                collect_cell_item_columns(col.cell_items, cols);
            }
            // The designer stores columns as JSON text until first layout.
            if (tb->columns.empty() && !tb->columns_json.empty())
            {
                json_value root;
                string jerr;
                if (json_parse(tb->columns_json, root, jerr) &&
                    root.is_array())
                {
                    for (const json_value &c : root.array)
                    {
                        const auto vi = c.object.find("value");
                        if (vi != c.object.end() &&
                            vi->second.type == json_value::kind::string)
                            collect_dollar_columns(vi->second.string_value,
                                                    cols);
                    }
                }
            }
        }
    }
}

/// Collect the `$D{...}` column names referenced by cross-tab items in `b`
/// (a ReportFooter cross-tab lists every row, so its fields must be
/// snapshotted like table columns).
void collect_crosstab_columns(const band &b, std::vector<string> &cols)
{
    for (const auto &it : b.items)
    {
        if (const cross_tab_item *ct =
                dynamic_cast<const cross_tab_item *>(it.get()))
        {
            collect_dollar_columns(ct->rows_field, cols);
            collect_dollar_columns(ct->cols_field, cols);
            collect_dollar_columns(ct->value, cols);
        }
    }
}

/// Collect the `$V{sum(column)}`-style aggregate columns of a band.
void collect_aggregate_columns(const band *b, std::vector<string> &cols)
{
    if (b == nullptr)
        return;
    for (const auto &it : b->items)
    {
        const text_item *t = dynamic_cast<const text_item *>(it.get());
        if (t == nullptr)
            continue;
        std::size_t i = 0;
        while (i < t->content.size())
        {
            if (t->content[i] == '$' && i + 2 < t->content.size() &&
                (t->content[i + 1] == 'V' || t->content[i + 1] == 'S') &&
                t->content[i + 2] == '{')
            {
                const std::size_t close = t->content.find('}', i + 3);
                if (close != string::npos)
                {
                    const string inner =
                        t->content.substr(i + 3, close - (i + 3));
                    string func;
                    string column;
                    if (is_aggregate(inner, func, column) && !column.empty())
                        add_column(cols, column);
                    i = close + 1;
                    continue;
                }
            }
            ++i;
        }
    }
}

/// Collect every `$R{...}` token from a single string property value.
void scan_running(const string &text, std::set<string> &out)
{
    std::size_t i = 0;
    while (i + 3 < text.size())
    {
        const std::size_t pos = text.find("$R{", i);
        if (pos == string::npos)
            break;
        const std::size_t close = text.find('}', pos + 3);
        if (close == string::npos)
            break;
        out.insert(text.substr(pos + 3, close - (pos + 3)));
        i = close + 1;
    }
}

} // namespace

void collect_running_tokens(const page &p, std::set<string> &out)
{
    std::function<void(const std::vector<std::unique_ptr<band>> &)> walk;
    walk = [&](const std::vector<std::unique_ptr<band>> &bands)
    {
        for (const auto &b : bands)
        {
            for (const auto &it : b->items)
            {
                const prop_table &t = it->props();
                for (const prop_def &pd : t)
                {
                    string v;
                    if (prop_get(it.get(), t, pd.name, v))
                        scan_running(v, out);
                }
            }
            walk(b->bands);
        }
    };
    walk(p.bands);
}

/// Precompute the per-row cumulative values behind `$R{...}`: value[i] is the
/// aggregate over rows 0..i (running totals in statement/ledger style).
void compute_running_totals(layout_data &data, const std::set<string> &needed)
{
    if (data.rows_buf.empty())
        return;
    for (const string &expr : needed)
    {
        string func;
        string column;
        if (!is_aggregate(expr, func, column))
            continue;
        std::vector<double> cum;
        cum.reserve(data.rows_buf.size());
        double acc = 0.0;
        double best = 0.0;
        bool first = true;
        for (const row_snapshot &r : data.rows_buf)
        {
            if (func == "count")
            {
                acc += 1.0;
            }
            else
            {
                const double v = row_number(r, column);
                if (func == "sum" || func == "avg")
                    acc += v;
                else if (first || (func == "min" && v < best) ||
                            (func == "max" && v > best))
                {
                    best = v;
                    first = false;
                }
            }
            const double value = func == "min" || func == "max"
                                        ? best
                                        : (func == "avg"
                                            ? acc / static_cast<double>(
                                                        cum.size() + 1)
                                            : acc);
            cum.push_back(value);
        }
        data.running_totals[func + ":" + column] = std::move(cum);
    }
}

bool snapshot_data(const page &p, const band_set &bs,
                    const std::map<string, row_source *> &sources,
                    layout_data &data, string &error)
{
    // Snapshot the SubDetail's child rows up front so the master loop can
    // filter them without re-iterating a cursor.
    if (bs.sub_detail != nullptr)
    {
        const band *child_data = nullptr;
        for (const auto &nb : bs.sub_detail->bands)
        {
            if (nb->type == band_type::data)
                child_data = nb.get();
        }
        if (child_data != nullptr)
        {
            std::vector<string> child_cols;
            collect_data_columns(*child_data, child_cols);
            if (!bs.sub_detail->detail_field.empty())
                add_column(child_cols, bs.sub_detail->detail_field);

            const auto it = sources.find(bs.sub_detail->datasource);
            if (it == sources.end())
            {
                error = "sub-detail data source not found: " +
                        bs.sub_detail->datasource;
                return false;
            }
            row_source *child_src = it->second;
            while (child_src->next())
            {
                row_snapshot snap;
                for (const string &c : child_cols)
                    snap[c] = child_src->value(c);
                data.child_rows.push_back(std::move(snap));
            }
        }
    }

    if (bs.data != nullptr)
    {
        const auto it = sources.find(bs.data->datasource);
        if (it == sources.end())
        {
            error = "data source not found: " + bs.data->datasource;
            return false;
        }
        row_source *rows = it->second;

        // Snapshot columns referenced by $D{}, grouping and aggregates.
        std::vector<string> cols;
        collect_data_columns(*bs.data, cols);
        for (const band *gh : bs.group_headers)
            collect_aggregate_columns(gh, cols);
        for (const band *gf : bs.group_footers)
            collect_aggregate_columns(gf, cols);
        collect_aggregate_columns(bs.data_footer, cols);
        collect_aggregate_columns(bs.report_footer, cols);
        for (const auto &bp : p.bands)
            collect_chart_columns(*bp, cols);
        for (const auto &bp : p.bands)
            collect_table_columns(*bp, cols);
        for (const auto &bp : p.bands)
            collect_crosstab_columns(*bp, cols);
        if (bs.sub_detail != nullptr && !bs.sub_detail->master_field.empty())
            add_column(cols, bs.sub_detail->master_field);

        // Stage-F: `$R{sum(col)}` running totals need their aggregate
        // columns snapshotted too, or the precomputed cumulatives would
        // read zero values from the snapshot.
        {
            std::set<string> running_tokens;
            collect_running_tokens(p, running_tokens);
            for (const string &expr : running_tokens)
            {
                string func;
                string column;
                if (is_aggregate(expr, func, column) && !column.empty())
                    add_column(cols, column);
            }
        }

        // A SubReport inheriting the parent row forwards the whole row to
        // the child template, whose column needs cannot be known up front;
        // ask the source for its complete column list.
        bool inherit_subreport = false;
        for (const auto &item_ptr : bs.data->items)
        {
            if (const subreport_item *sr =
                    dynamic_cast<const subreport_item *>(item_ptr.get()))
            {
                if (sr->datasource.empty())
                {
                    inherit_subreport = true;
                    break;
                }
            }
        }
        if (inherit_subreport)
        {
            for (const string &c : rows->columns())
                add_column(cols, c);
        }

        // Group keys: the legacy Data groupKey column plus, for plan D,
        // the columns behind each GroupHeader's own groupKey (a plain
        // column name is snapshotted as-is, an expression contributes its
        // $D{} references).
        const bool grouping = (!bs.group_headers.empty() ||
                                !bs.group_footers.empty()) &&
                                !bs.data->group_key.empty();
        if (grouping)
            add_column(cols, bs.data->group_key);
        for (const band *gh : bs.group_headers)
        {
            if (gh->group_key.empty())
                continue;
            if (gh->group_key.find('$') == string::npos)
                add_column(cols, gh->group_key);
            else
                collect_dollar_columns(gh->group_key, cols);
        }

        while (rows->next())
        {
            row_snapshot snap;
            for (const string &c : cols)
                snap[c] = rows->value(c);
            data.rows_buf.push_back(std::move(snap));
        }
        data.has_data = true;
    }
    return true;
}

} // namespace layout_detail
} // namespace scheda
