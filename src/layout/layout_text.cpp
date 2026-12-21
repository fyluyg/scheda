//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        layout_text.cpp
/// \brief       Text substitution, formatting and expression evaluation.
///
///              Split from layout.cpp (batch 3): everything that turns a
///              template string into a rendered string — `$D`/`$V`/`$S`/
///              `$R`/`$E` token expansion, numeric format masks, HTML
///              stripping, translations, `printWhen` and conditional
///              highlight rules.
///
/// \version     v0.1.1
/// \author      fylu
/// \date        2026-12-13
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-13 | 0.1.0 | fylu | Split from layout.cpp (batch 3)
/// 2026-12-18 | 0.1.1 | fylu | localtime_s/localtime_r folded into
///              common/plat/plat_util.hpp (plat::local_time)
//********************************************************************
#include "layout/layout_internal.hpp"

#include "core/expr.hpp"
#include "core/reflection.hpp"
#include "data/json.hpp"
#include "plat/plat_util.hpp"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>

namespace scheda
{
namespace layout_detail
{

namespace
{

/// Current date as `YYYY-MM-DD` (local time).
string system_date()
{
    const std::time_t t = std::time(nullptr);
    std::tm tmv;
    scheda::plat::local_time(t, tmv);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d", &tmv);
    return string(buf);
}

/// Current time as `HH:MM:SS` (local time).
string system_time()
{
    const std::time_t t = std::time(nullptr);
    std::tm tmv;
    scheda::plat::local_time(t, tmv);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%H:%M:%S", &tmv);
    return string(buf);
}

/// Format a numeric value with a "#,##0.00"-style mask. Recognised pattern
/// characters: '0' (mandatory digit), '#' (optional digit), ',' (thousands
/// grouping), '.' (decimal point), '%' (multiply by 100, append '%'); every
/// other character is literal prefix/suffix text.
string format_masked(double value, const string &mask)
{
    string m = mask;
    bool percent = false;
    std::size_t pct = m.find('%');
    while (pct != string::npos)
    {
        percent = true;
        value *= 100.0;
        m.erase(pct, 1);
        pct = m.find('%');
    }

    const std::size_t first = m.find_first_of("#0");
    if (first == string::npos)
        return mask; // no digit placeholders: nothing to format
    const std::size_t last = m.find_last_of("#0");
    const string prefix = m.substr(0, first);
    const string digits = m.substr(first, last - first + 1);
    const string suffix = m.substr(last + 1);

    const std::size_t dot = digits.find('.');
    // Cap the decimal places: the fractional part is printed into a fixed
    // 24-byte buffer, so anything past 18 digits would truncate anyway.
    const int decimals =
        dot == string::npos ? 0
                            : std::min(18, static_cast<int>(digits.size() - dot - 1));
    const bool thousands = digits.find(',') != string::npos;

    const double scale = std::pow(10.0, decimals);
    const double scaled = std::fabs(value) * scale;
    // A large value combined with a many-decimal mask overflows the long
    // long range (casting such a double is UB): fall back to the plain
    // decimal text instead of producing garbage digits. The fallback still
    // honours the mask's prefix/suffix and the percent marker.
    if (scaled >= 9.2e18)
        return prefix + std::to_string(value) + suffix +
                (percent ? "%" : "");
    const long long fixed = static_cast<long long>(std::llround(scaled));
    const long long int_part = fixed / static_cast<long long>(scale);
    const long long frac = fixed % static_cast<long long>(scale);

    string out;
    if (value < 0.0)
        out += '-';
    out += prefix;
    if (thousands)
    {
        const string ds = std::to_string(int_part);
        for (std::size_t i = 0; i < ds.size(); ++i)
        {
            if (i > 0 && (ds.size() - i) % 3 == 0)
                out += ',';
            out += ds[i];
        }
    }
    else
        out += std::to_string(int_part);
    if (decimals > 0)
    {
        // Zero-pad the fractional part to the mask width. Built by string
        // concatenation instead of snprintf because GCC cannot prove the
        // *-precision argument (capped at 18 above) fits a fixed buffer.
        const string ds = std::to_string(frac);
        const bool neg = !ds.empty() && ds[0] == '-';
        out += '.';
        if (neg)
            out += '-';
        const string body = neg ? ds.substr(1) : ds;
        for (int i = static_cast<int>(body.size()); i < decimals; ++i)
            out += '0';
        out += body;
    }
    out += suffix;
    if (percent)
        out += '%';
    return out;
}

/// True when the whole string parses as a number (used for format masking
/// and for literalising `$D`/`$V` values inside expressions).
bool is_numeric_text(const string &s)
{
    if (s.empty())
        return false;
    char *end = nullptr;
    std::strtod(s.c_str(), &end);
    return end != s.c_str() && *end == '\0';
}

/// Aggregate over a row set: `sum`/`avg`/`min`/`max` over a column or
/// `count()` over rows; the result is formatted for direct substitution.
string aggregate_value(const string &func, const string &column,
                        const std::vector<row_snapshot> &rows)
{
    if (func == "count")
        return std::to_string(rows.size());

    if (rows.empty())
        return format_number(0.0);

    double acc = 0.0;
    if (func == "min")
        acc = row_number(rows[0], column);
    else if (func == "max")
        acc = row_number(rows[0], column);

    for (const row_snapshot &r : rows)
    {
        const double v = row_number(r, column);
        if (func == "sum" || func == "avg")
            acc += v;
        else if (func == "min" && v < acc)
            acc = v;
        else if (func == "max" && v > acc)
            acc = v;
    }
    if (func == "avg")
        acc /= static_cast<double>(rows.size());
    return format_number(acc);
}

/// Resolve one `$D`/`$P`/`$V`/`$S`/`$R` token to its raw string value. `kind`
/// is 'D', 'P', 'V', 'S' or 'R'. Always returns true; an absent value
/// resolves to "".
bool resolve_token(char kind, const string &inner, const render_ctx &ctx,
                    string &out)
{
    // Stage-F running totals ($R{sum(col)} / $R{count()} / $R{avg(col)} /
    // $R{min(col)} / $R{max(col)}): the cumulative value up to and including
    // the current data row (statement-style running balance).
    if (kind == 'R')
    {
        string func;
        string column;
        if (is_aggregate(inner, func, column) && ctx.running != nullptr &&
            ctx.row_number > 0)
        {
            const auto it = ctx.running->find(func + ":" + column);
            if (it != ctx.running->end())
            {
                const std::size_t idx =
                    static_cast<std::size_t>(ctx.row_number - 1);
                if (idx < it->second.size())
                {
                    out = func == "count"
                                ? std::to_string(
                                    static_cast<long>(it->second[idx]))
                                : format_number(it->second[idx]);
                    return true;
                }
            }
        }
        out.clear();
        return true;
    }

    if (kind == 'D')
    {
        if (ctx.row != nullptr)
        {
            const auto it = ctx.row->find(inner);
            out = it != ctx.row->end() ? it->second : string();
        }
        else
            out.clear();
        return true;
    }

    // Report parameters (plan F): the effective value (supplied value or
    // the model default, merged by the layout entry point).
    if (kind == 'P')
    {
        if (ctx.params != nullptr)
        {
            const auto it = ctx.params->find(inner);
            out = it != ctx.params->end() ? it->second : string();
        }
        else
            out.clear();
        return true;
    }

    // System pseudo-variables ($V{...}) take precedence over user variables.
    if (kind == 'V')
    {
        if (inner == "page" && ctx.page != nullptr)
        {
            out = std::to_string(*ctx.page);
            return true;
        }
        if (inner == "pageCount" && ctx.page_count != nullptr)
        {
            out = std::to_string(*ctx.page_count);
            return true;
        }
        if (inner == "date")
        {
            out = system_date();
            return true;
        }
        if (inner == "time")
        {
            out = system_time();
            return true;
        }
        // Total number of data rows of the current set (all rows of the
        // main source, or the group rows inside a group section).
        if (inner == "rows")
        {
            const std::vector<row_snapshot> *all =
                ctx.group_rows != nullptr ? ctx.group_rows.get()
                                            : ctx.report_rows.get();
            out = all != nullptr ? std::to_string(all->size()) : string();
            return true;
        }
        if (inner == "row")
        {
            out = ctx.row_number > 0 ? std::to_string(ctx.row_number)
                                        : string();
            return true;
        }
    }

    if (inner == "groupKey")
    {
        out = ctx.group_key != nullptr ? *ctx.group_key : string();
        return true;
    }
    if (inner == "rowNumber")
    {
        out = ctx.row_number > 0 ? std::to_string(ctx.row_number) : string();
        return true;
    }

    string func;
    string column;
    if (is_aggregate(inner, func, column))
    {
        // Group aggregates win inside GroupHeader/Footer; otherwise fall back
        // to the whole-report set (grand totals in DataFooter/ReportFooter).
        const std::vector<row_snapshot> *agg =
            ctx.group_rows != nullptr ? ctx.group_rows.get()
                                        : ctx.report_rows.get();
        out = agg != nullptr ? aggregate_value(func, column, *agg) : string();
        return true;
    }

    if (ctx.vars != nullptr)
    {
        const auto it = ctx.vars->find(inner);
        out = it != ctx.vars->end() ? it->second : string();
    }
    else
        out.clear();
    return true;
}

string quote_literal(const string &s)
{
    string out = "\"";
    for (char c : s)
    {
        if (c == '\\' || c == '"')
            out.push_back('\\');
        out.push_back(c);
    }
    out.push_back('"');
    return out;
}

/// Position of the `}` matching the `{` at `open`, counting nested braces.
/// Expressions may contain `$D{...}` tokens, so a bare `find('}')` would stop
/// at the first field's closing brace instead of the expression's.
std::size_t matching_close(const string &s, std::size_t open)
{
    int depth = 0;
    for (std::size_t i = open; i < s.size(); ++i)
    {
        if (s[i] == '{')
            ++depth;
        else if (s[i] == '}')
        {
            --depth;
            if (depth == 0)
                return i;
        }
    }
    return string::npos;
}

/// Expand `$D`/`$P`/`$V`/`$S`/`$R` tokens into expression literals: numbers
/// stay bare, everything else is double-quoted so the expression evaluator
/// sees strings.
string literalize(const string &text, const render_ctx &ctx)
{
    string out;
    out.reserve(text.size());
    std::size_t i = 0;
    while (i < text.size())
    {
        if (text[i] == '$' && i + 2 < text.size() && text[i + 2] == '{' &&
            (text[i + 1] == 'D' || text[i + 1] == 'P' || text[i + 1] == 'V' ||
                text[i + 1] == 'S' || text[i + 1] == 'R'))
        {
            const char kind = text[i + 1];
            const std::size_t close = text.find('}', i + 3);
            if (close != string::npos)
            {
                string value;
                resolve_token(kind, text.substr(i + 3, close - (i + 3)), ctx,
                                value);
                out += is_numeric_text(value) ? value : quote_literal(value);
                i = close + 1;
                continue;
            }
        }
        out.push_back(text[i++]);
    }
    return out;
}

} // namespace

/// Translate a static string when the report carries a translation table for
/// the active language; keys missing from the table fall back to the text.
string translate_static(const string &text, const render_ctx &ctx)
{
    if (ctx.model == nullptr || ctx.language == nullptr ||
        ctx.language->empty() || text.empty())
        return text;
    const auto lang = ctx.model->translations.find(*ctx.language);
    if (lang == ctx.model->translations.end())
        return text;
    const auto kv = lang->second.find(text);
    if (kv == lang->second.end())
        return text;
    return kv->second;
}

string format_number(double v)
{
    if (std::isnan(v))
        return "NaN";
    if (std::isinf(v))
        return v > 0 ? "Inf" : "-Inf";
    const double a = v < 0 ? -v : v;
    if (a < 1e15)
    {
        // Fixed-point with trailing zeros trimmed: %g switches to
        // scientific notation (1e+06) which looks alien on a report.
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.15f", v);
        string s(buf);
        const std::size_t dot = s.find('.');
        if (dot != string::npos)
        {
            const std::size_t end = s.find_last_not_of('0');
            if (end != string::npos && end >= dot)
                s.resize(end + 1);
            if (!s.empty() && s.back() == '.')
                s.pop_back();
        }
        // Only when every significant digit fell below the fixed-point
        // precision (e.g. 1e-16) fall back to %g.
        if (s != "0" && s != "-0")
            return s;
    }
    char buf[40] = {0};
    std::snprintf(buf, sizeof(buf), "%.10g", v);
    return string(buf);
}

double to_number(const string &s)
{
    if (s.empty())
        return 0.0;
    char *end = nullptr;
    const double v = std::strtod(s.c_str(), &end);
    return (end == s.c_str()) ? 0.0 : v;
}

double row_number(const row_snapshot &r, const string &column)
{
    const auto it = r.find(column);
    return it != r.end() ? to_number(it->second) : 0.0;
}

/// Recognise `sum(price)`, `avg(price)`, `min(price)`, `max(price)`,
/// `count()` inside a `$V{...}` token.
bool is_aggregate(const string &inner, string &func, string &column)
{
    const std::size_t open = inner.find('(');
    const std::size_t close = inner.rfind(')');
    if (open == string::npos || close != inner.size() - 1)
        return false;
    func = inner.substr(0, open);
    column = inner.substr(open + 1, close - open - 1);
    if (func == "sum" || func == "avg" || func == "min" || func == "max")
        return !column.empty();
    return func == "count" && column.empty();
}

/// Apply a text item's `format` mask to the substituted value; non-numeric
/// input passes through unchanged.
string apply_format(const string &value, const string &mask)
{
    if (mask.empty() || !is_numeric_text(value))
        return value;
    return format_masked(to_number(value), mask);
}

/// Strip the supported inline-HTML subset for backends that cannot emit
/// HTML: `<br>` becomes a newline, common entities are decoded, every other
/// tag is dropped keeping its text content.
string strip_html(const string &s)
{
    string out;
    out.reserve(s.size());
    std::size_t i = 0;
    while (i < s.size())
    {
        if (s[i] == '<')
        {
            const std::size_t close = s.find('>', i);
            if (close == string::npos)
                break;
            string tag = s.substr(i + 1, close - i - 1);
            const std::size_t name_end = tag.find_first_of(" \t/");
            string name = tag.substr(0, name_end);
            for (char &c : name)
                c = static_cast<char>(
                    std::tolower(static_cast<unsigned char>(c)));
            if (name == "br")
                out += '\n';
            i = close + 1;
            continue;
        }
        if (s[i] == '&')
        {
            if (s.compare(i, 6, "&nbsp;") == 0)
            {
                out += ' ';
                i += 6;
                continue;
            }
            if (s.compare(i, 5, "&amp;") == 0)
            {
                out += '&';
                i += 5;
                continue;
            }
            if (s.compare(i, 4, "&lt;") == 0)
            {
                out += '<';
                i += 4;
                continue;
            }
            if (s.compare(i, 4, "&gt;") == 0)
            {
                out += '>';
                i += 4;
                continue;
            }
            if (s.compare(i, 6, "&quot;") == 0)
            {
                out += '"';
                i += 6;
                continue;
            }
        }
        out += s[i++];
    }
    return out;
}

/// Expand `$D{column}`, `$V{...}`, `$S{...}` and `$E{expression}` tokens.
string substitute(const string &text, const render_ctx &ctx)
{
    string out;
    out.reserve(text.size());
    std::size_t i = 0;
    while (i < text.size())
    {
        if (text[i] == '$' && i + 2 < text.size() && text[i + 2] == '{' &&
            (text[i + 1] == 'D' || text[i + 1] == 'P' || text[i + 1] == 'V' ||
                text[i + 1] == 'S' || text[i + 1] == 'E' ||
                text[i + 1] == 'R'))
        {
            const char kind = text[i + 1];
            const std::size_t close =
                kind == 'E' ? matching_close(text, i + 2)
                            : text.find('}', i + 3);
            if (close != string::npos)
            {
                const string inner = text.substr(i + 3, close - (i + 3));
                if (kind == 'E')
                {
                    string value;
                    string err;
                    if (eval_script(literalize(inner, ctx), ctx.script_vars,
                                    value, err, ctx.script_fns))
                        out += value;
                }
                else
                {
                    string value;
                    resolve_token(kind, inner, ctx, value);
                    out += value;
                }
                i = close + 1;
                continue;
            }
        }
        out.push_back(text[i++]);
    }
    return out;
}

/// Evaluate an item's `printWhen` expression. The layout engine literalises
/// `$D`/`$V`/`$S` tokens first, then asks the expression evaluator; a missing
/// or failed expression hides the item.
bool print_when_true(const string &expr, const render_ctx &ctx)
{
    if (expr.empty())
        return true;
    string value;
    string err;
    if (!eval_script(literalize(expr, ctx), ctx.script_vars, value, err,
                        ctx.script_fns))
        return false;
    // A successful-but-empty result (unknown $D/$V/$S token or a blank
    // expression) is treated as missing: hide the item, matching the
    // pre-split eval_expression behaviour.
    if (value.empty())
        return false;
    return value != "0" && value != "false" && value != "False" &&
            value != "FALSE";
}

/// Apply a Stage-F conditional highlight (Crystal Reports Highlighting
/// Expert / FastReport Highlight) to a placed text. `spec` is a JSON array
/// of rules `{"when":expr, "foreground":..., "background":..., "bold":...,
/// "italic":..., "underline":...}`; the first rule whose `when` evaluates
/// true wins and overrides the text's foreground/background/typeface.
void apply_highlight(placed_text &pt, const string &spec, const render_ctx &ctx)
{
    if (spec.empty())
        return;

    // Parse the rule list once per spec: the Data-band loop calls this for
    // every row, but the spec text is a static item property.
    const json_value *root = nullptr;
    json_value local;
    string err;
    if (ctx.highlight_cache != nullptr)
    {
        auto it = ctx.highlight_cache->find(spec);
        if (it == ctx.highlight_cache->end())
        {
            json_value parsed;
            if (!json_parse(spec, parsed, err) || !parsed.is_array())
                return;
            it = ctx.highlight_cache->emplace(spec, std::move(parsed)).first;
        }
        root = &it->second;
    }
    else
    {
        if (!json_parse(spec, local, err) || !local.is_array())
            return;
        root = &local;
    }

    for (const json_value &rule : root->array)
    {
        const json_value *when = rule.find("when");
        if (when == nullptr || when->type != json_value::kind::string)
            continue;
        string value;
        if (!eval_script(literalize(when->string_value, ctx), ctx.script_vars,
                            value, err, ctx.script_fns))
            continue;
        if (value == "0" || value == "false" || value == "False" ||
            value == "FALSE")
            continue;

        // Rule matched: apply its overrides, then stop (first hit wins).
        const json_value *fg = rule.find("foreground");
        if (fg != nullptr && fg->type == json_value::kind::string)
        {
            color c;
            if (color_from_string(fg->string_value, c))
                pt.foreground = c;
        }
        const json_value *bg = rule.find("background");
        if (bg != nullptr && bg->type == json_value::kind::string)
        {
            color c;
            if (color_from_string(bg->string_value, c))
            {
                pt.style.background_color = c;
                pt.style.background_mode = 1;
            }
        }
        const json_value *bold = rule.find("bold");
        if (bold != nullptr && bold->type == json_value::kind::boolean)
            pt.typeface.bold = bold->boolean;
        const json_value *italic = rule.find("italic");
        if (italic != nullptr && italic->type == json_value::kind::boolean)
            pt.typeface.italic = italic->boolean;
        const json_value *underline = rule.find("underline");
        if (underline != nullptr && underline->type == json_value::kind::boolean)
            pt.typeface.underline = underline->boolean;
        return;
    }
}

} // namespace layout_detail
} // namespace scheda
