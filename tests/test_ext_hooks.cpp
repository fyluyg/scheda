//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_ext_hooks.cpp
/// \brief       Tests for the 0.15.0 extension ABI: lifecycle hooks
///              (sc_report_set_hooks) and the replacement script engine
///              (sc_report_set_script_engine).
///
///              Covers the hook callback order around render/export, the
///              abort semantics of every hook slot (before_render /
///              after_render / before_export / after_export), clearing
///              hooks, and the script engine delegation of $E{} /
///              sc_report_eval including the SC_ERR_NOMEM retry path, the
///              variable-map JSON hand-over and engine failure reporting.
///              Unregistered reports behave exactly as before (built-in
///              evaluator results), which the golden test re-checks on
///              real templates.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-16
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-16 | 0.1.0 | fylu | Initial version
/// 2026-12-18 | 0.1.1 | fylu | Temp path folded into common/plat/plat_util.hpp
//********************************************************************
#include "test_framework.hpp"

#include "scheda.h"

#include "plat/plat_util.hpp"

#include <cstring>
#include <string>
#include <vector>

namespace {

/// Shared state for the hook and engine callbacks under test.
struct hook_state
{
    std::vector<std::string> log; ///< callback invocation order
    int before_render_rc = 0;     ///< 0 = continue, non-zero = abort
    int after_render_rc = 0;
    int before_export_rc = 0;
    int after_export_rc = 0;

    int eval_fail_once = 0;       ///< fail the next engine eval with -4
    int exec_fail_once = 0;       ///< fail the next engine exec with -4
    std::string engine_expr;      ///< last expression handed to the engine
    std::string engine_vars;      ///< last vars_json handed to the engine
    std::string engine_code;      ///< last script block handed to the engine
    std::string engine_result = "42"; ///< canned success result
    std::string engine_error;     ///< last_error() text
};

int on_before_render(sc_report_t, void *user_data)
{
    hook_state *s = static_cast<hook_state *>(user_data);
    s->log.push_back("before_render");
    return s->before_render_rc;
}

int on_after_render(sc_report_t, void *user_data)
{
    hook_state *s = static_cast<hook_state *>(user_data);
    s->log.push_back("after_render");
    return s->after_render_rc;
}

int on_before_export(sc_report_t, const char *format, void *user_data)
{
    hook_state *s = static_cast<hook_state *>(user_data);
    s->log.push_back(std::string("before_export:") +
                     (format != nullptr ? format : "?"));
    return s->before_export_rc;
}

int on_after_export(sc_report_t, const char *format, void *user_data)
{
    hook_state *s = static_cast<hook_state *>(user_data);
    s->log.push_back(std::string("after_export:") +
                     (format != nullptr ? format : "?"));
    return s->after_export_rc;
}

int engine_eval(void *user_data, const char *expr, const char *vars_json,
                char *result_buf, size_t result_cap, int *result_needed)
{
    hook_state *s = static_cast<hook_state *>(user_data);
    s->engine_expr = expr != nullptr ? expr : "";
    s->engine_vars = vars_json != nullptr ? vars_json : "";
    if (s->eval_fail_once)
    {
        s->eval_fail_once = 0;
        return SC_ERR_PARSE;
    }
    const std::size_t need = s->engine_result.size() + 1;
    if (result_buf == nullptr || result_cap < need)
    {
        // The bridge retries with the reported size; this is the natural
        // NOMEM path for results larger than the bridge's initial buffer.
        if (result_needed != nullptr)
            *result_needed = static_cast<int>(need);
        return SC_ERR_NOMEM;
    }
    std::memcpy(result_buf, s->engine_result.c_str(), need);
    return SC_OK;
}

int engine_exec(void *user_data, const char *code)
{
    hook_state *s = static_cast<hook_state *>(user_data);
    s->engine_code = code != nullptr ? code : "";
    if (s->exec_fail_once)
    {
        s->exec_fail_once = 0;
        return SC_ERR_PARSE;
    }
    return SC_OK;
}

const char *engine_last_error(void *user_data)
{
    hook_state *s = static_cast<hook_state *>(user_data);
    return s->engine_error.c_str();
}

/// Build a minimal report: one Text item carrying `$E{2 + 2}` on the
/// default page footer, no data source needed. The built-in evaluator
/// answers "4"; the test engine answers "42".
bool build_expr_report(sc_report_t r)
{
    const std::string band = sc_model_add_band(r, "page", "ReportFooter");
    if (band.empty())
        return false;
    if (sc_model_set_geometry(r, band.c_str(), 0, 0, 515, 30) != SC_OK)
        return false;
    const std::string cell = sc_model_add_item(r, band.c_str(), "Text");
    if (cell.empty())
        return false;
    if (sc_model_set_geometry(r, cell.c_str(), 0, 2, 300, 24) != SC_OK)
        return false;
    if (sc_model_set_prop(r, cell.c_str(), "content", "$E{2 + 2}") != SC_OK)
        return false;
    return true;
}

/// Collect the plain text of every page's text primitives into one string.
std::string all_text(sc_report_t r)
{
    std::string out;
    for (int p = 0; p < sc_report_page_count(r); ++p)
    {
        sc_page_t page = sc_report_page(r, p);
        sc_page_text_t t;
        for (int i = 0; i < sc_page_text_count(page); ++i)
        {
            if (sc_page_text_at(page, i, &t) == SC_OK && t.text != nullptr)
                out += t.text;
        }
    }
    return out;
}

void test_lifecycle_hooks()
{
    sc_report_t r = sc_report_open();
    CHECK(r != nullptr);
    hook_state s;
    sc_report_hooks_t hooks = {on_before_render, on_after_render,
                               on_before_export, on_after_export};
    CHECK(sc_report_set_hooks(r, &hooks, &s) == SC_OK);
    CHECK(build_expr_report(r));

    // Render fires before_render then after_render, in order.
    CHECK(sc_report_render(r) == SC_OK);
    CHECK(sc_report_page_count(r) == 1);
    CHECK_EQ(s.log.size(), 2);
    CHECK_STR(s.log[0], "before_render");
    CHECK_STR(s.log[1], "after_render");
    s.log.clear();

    // Each export entry point fires its format-pair around the payload.
    const char *svg = nullptr;
    CHECK(sc_report_export_svg_string(r, 0, &svg) == SC_OK);
    CHECK(svg != nullptr);
    CHECK_EQ(s.log.size(), 2);
    CHECK_STR(s.log[0], "before_export:svg_string");
    CHECK_STR(s.log[1], "after_export:svg_string");
    s.log.clear();

    const char *html = sc_report_render_html_string(r);
    CHECK(html != nullptr);
    CHECK_EQ(s.log.size(), 2);
    CHECK_STR(s.log[0], "before_export:html_string");
    CHECK_STR(s.log[1], "after_export:html_string");
    s.log.clear();

    const char *pdf = nullptr;
    size_t pdf_len = 0;
    CHECK(sc_report_export_pdf_string(r, &pdf, &pdf_len) == SC_OK);
    CHECK(pdf != nullptr && pdf_len > 0);
    CHECK_EQ(s.log.size(), 2);
    CHECK_STR(s.log[0], "before_export:pdf_string");
    CHECK_STR(s.log[1], "after_export:pdf_string");
    s.log.clear();

    // before_render abort: the code passes through, nothing new is laid
    // out and the render attempt invalidates the previous page set
    // (rendered goes false, so page access and exports are gated off).
    s.before_render_rc = -42;
    CHECK(sc_report_render(r) == -42);
    CHECK(sc_report_page_count(r) == 0);
    CHECK_EQ(s.log.size(), 1);
    CHECK_STR(s.log[0], "before_render");
    CHECK(has(sc_report_last_error(r), "before_render"));
    s.before_render_rc = 0;
    s.log.clear();

    // after_render abort on a fresh report: layout ran but the page set
    // is not published (rendered stays false).
    {
        sc_report_t r2 = sc_report_open();
        CHECK(r2 != nullptr);
        CHECK(sc_report_set_hooks(r2, &hooks, &s) == SC_OK);
        CHECK(build_expr_report(r2));
        s.after_render_rc = -44;
        CHECK(sc_report_render(r2) == -44);
        CHECK(sc_report_page_count(r2) == 0);
        CHECK_EQ(s.log.size(), 2);
        CHECK_STR(s.log[0], "before_render");
        CHECK_STR(s.log[1], "after_render");
        CHECK(has(sc_report_last_error(r2), "after_render"));
        s.after_render_rc = 0;
        s.log.clear();
        sc_report_close(r2);
    }

    // after_render abort on an already-rendered report: the previous page
    // set is invalidated (rendered goes false) instead of staying stale
    // and exportable after a failed render.
    s.after_render_rc = -44;
    CHECK(sc_report_render(r) == -44);
    CHECK(sc_report_page_count(r) == 0);
    CHECK_EQ(s.log.size(), 2);
    CHECK(has(sc_report_last_error(r), "after_render"));
    s.after_render_rc = 0;
    s.log.clear();

    // Render again so the exports below have a page set.
    CHECK(sc_report_render(r) == SC_OK);
    CHECK(sc_report_page_count(r) == 1);
    s.log.clear();

    // before_export abort: no after_export fires, nothing is produced.
    s.before_export_rc = -43;
    const char *svg2 = nullptr;
    CHECK(sc_report_export_svg_string(r, 0, &svg2) == -43);
    CHECK(svg2 == nullptr);
    CHECK_EQ(s.log.size(), 1);
    CHECK_STR(s.log[0], "before_export:svg_string");
    CHECK(has(sc_report_last_error(r), "before_export"));
    s.before_export_rc = 0;
    s.log.clear();

    // after_export abort: the payload exists but the call reports the
    // hook's code instead of success.
    s.after_export_rc = -45;
    const char *svg3 = nullptr;
    CHECK(sc_report_export_svg_string(r, 0, &svg3) == -45);
    CHECK_EQ(s.log.size(), 2);
    CHECK_STR(s.log[1], "after_export:svg_string");
    s.after_export_rc = 0;
    s.log.clear();

    // Clearing the hooks restores the unregistered behaviour.
    CHECK(sc_report_set_hooks(r, nullptr, nullptr) == SC_OK);
    CHECK(sc_report_render(r) == SC_OK);
    const char *svg4 = nullptr;
    CHECK(sc_report_export_svg_string(r, 0, &svg4) == SC_OK);
    CHECK_EQ(s.log.size(), 0);

    CHECK(sc_report_set_hooks(nullptr, &hooks, &s) == SC_ERR_INVALID_ARG);

    sc_report_close(r);
}

void test_script_engine_replacement()
{
    sc_report_t r = sc_report_open();
    CHECK(r != nullptr);
    CHECK(build_expr_report(r));
    CHECK(sc_report_set_variable(r, "greeting", "hi") == SC_OK);

    // Built-in evaluator: 2 + 2 = 4.
    CHECK(sc_report_render(r) == SC_OK);
    CHECK_STR(all_text(r), "4");

    hook_state s;
    sc_script_engine_t engine = {engine_eval, engine_exec, engine_last_error};
    CHECK(sc_report_set_script_engine(r, &engine, &s) == SC_OK);

    // The engine takes over $E{} evaluation: the canned "42" replaces the
    // built-in "4".
    CHECK(sc_report_render(r) == SC_OK);
    CHECK_STR(all_text(r), "42");
    // The engine saw the literalised expression; the variable map of an
    // item evaluation is empty (no scripts assigned anything).
    CHECK_STR(s.engine_expr, "2 + 2");
    CHECK_STR(s.engine_vars, "{}");

    // sc_report_eval delegates to the engine as well; its variable map
    // carries the host-set variables as a JSON object.
    char out[64];
    CHECK(sc_report_eval(r, "1 + 1", out, sizeof(out)) == SC_OK);
    CHECK_STR(out, "42");
    CHECK_STR(s.engine_expr, "1 + 1");
    CHECK(has(s.engine_vars, "{"));
    CHECK(has(s.engine_vars, "\"greeting\":\"hi\""));

    // SC_ERR_NOMEM retry: a result larger than the bridge's initial
    // buffer forces the resize-and-retry path.
    const std::string big(5000, 'x');
    s.engine_result = big;
    std::string bigout(5001, '\0');
    CHECK(sc_report_eval(r, "big", &bigout[0], bigout.size()) == SC_OK);
    CHECK_STR(bigout.substr(0, big.size()), big);
    s.engine_result = "42";

    // Engine failure surfaces through the caller with the engine's own
    // error text.
    s.engine_error = "boom from engine";
    s.eval_fail_once = 1;
    CHECK(sc_report_eval(r, "x", out, sizeof(out)) == SC_ERR_PARSE);
    CHECK(has(sc_report_last_error(r), "boom from engine"));
    // A failing $E{} fragment is skipped silently by the layout (the
    // long-standing semantics for failed expressions), so a render with
    // a failing engine still succeeds and just loses the fragment.
    s.eval_fail_once = 1;
    CHECK(sc_report_render(r) == SC_OK);
    CHECK_STR(all_text(r), "");

    // Clearing the engine restores the built-in evaluator.
    CHECK(sc_report_set_script_engine(r, nullptr, nullptr) == SC_OK);
    CHECK(sc_report_render(r) == SC_OK);
    CHECK_STR(all_text(r), "4");
    CHECK(sc_report_eval(r, "2 + 2", out, sizeof(out)) == SC_OK);
    CHECK_STR(out, "4");

    CHECK(sc_report_set_script_engine(nullptr, &engine, &s) ==
          SC_ERR_INVALID_ARG);

    sc_report_close(r);
}

void test_script_engine_exec_contract()
{
    sc_report_t r = sc_report_open();
    CHECK(r != nullptr);
    CHECK(build_expr_report(r));
    CHECK(sc_model_set_scripts(r, "[\"n = 0\"]") == SC_OK);

    hook_state s;
    sc_script_engine_t engine = {engine_eval, engine_exec, engine_last_error};
    CHECK(sc_report_set_script_engine(r, &engine, &s) == SC_OK);

    // Contract: global <Script> blocks go to exec (no result collected),
    // $E{} expressions still go to eval (they need the value).
    CHECK(sc_report_render(r) == SC_OK);
    CHECK_STR(s.engine_code, "n = 0");
    CHECK_STR(s.engine_expr, "2 + 2");
    CHECK_STR(all_text(r), "42");

    // sc_report_eval replays the global scripts through exec as well.
    char out[64];
    CHECK(sc_report_eval(r, "1 + 1", out, sizeof(out)) == SC_OK);
    CHECK_STR(s.engine_code, "n = 0");
    CHECK_STR(s.engine_expr, "1 + 1");
    CHECK_STR(out, "42");

    // A failing script block aborts the render and surfaces the failure.
    s.exec_fail_once = 1;
    CHECK(sc_report_render(r) == SC_ERR_LAYOUT);
    CHECK(has(sc_report_last_error(r), "global script #1"));

    // An engine without an exec entry point cannot run script blocks:
    // the render fails instead of silently skipping them.
    {
        hook_state s2;
        sc_script_engine_t eval_only = {engine_eval, nullptr,
                                        engine_last_error};
        CHECK(sc_report_set_script_engine(r, &eval_only, &s2) == SC_OK);
        CHECK(sc_report_render(r) == SC_ERR_LAYOUT);
        CHECK(has(sc_report_last_error(r), "global script #1"));
        CHECK(has(sc_report_last_error(r), "no exec entry point"));
    }

    // Clearing the engine restores the built-in parser, which runs the
    // script block itself.
    CHECK(sc_report_set_script_engine(r, nullptr, nullptr) == SC_OK);
    CHECK(sc_report_render(r) == SC_OK);
    CHECK_STR(all_text(r), "4");

    sc_report_close(r);
}

// ── 0.17.0 HTML post-processor ─────────────────────────────────────

/// Callback state for the processor under test.
struct processor_state
{
    std::string format;     ///< last format handed to the callback
    std::string path;       ///< last path handed to the callback ("" = NULL)
    int return_null = 0;    ///< return NULL instead of a replacement
    int call_count = 0;
};

/// Replacement = marker comment + original document: proves both the
/// replacement value and the engine's copy semantics (the static buffer
/// is overwritten on every call).
const char *process_html_cb(sc_report_t, const char *format,
                            const char *html, size_t html_len,
                            const char *path, void *user_data)
{
    processor_state *s = static_cast<processor_state *>(user_data);
    ++s->call_count;
    s->format = format != nullptr ? format : "";
    s->path = path != nullptr ? path : "";
    if (s->return_null)
        return nullptr;
    static std::string repl;
    repl = "<!-- plugin-marker -->";
    repl.append(html, html_len);
    return repl.c_str();
}

void test_html_processor()
{
    sc_report_t r = sc_report_open();
    CHECK(r != nullptr);
    CHECK(build_expr_report(r));
    CHECK(sc_report_render(r) == SC_OK);

    // Unregistered: plain engine documents, no marker.
    const char *plain = sc_report_render_html_string(r);
    CHECK(plain != nullptr);
    CHECK(!has(plain, "plugin-marker"));
    const std::string plain_snapshot = plain;

    processor_state s;
    sc_html_processor_t proc = {process_html_cb};
    CHECK(sc_report_set_html_processor(r, &proc, &s) == SC_OK);

    // String accessors: the replacement is returned and the callback saw
    // the right format; string accessors hand over no path.
    const char *html = sc_report_render_html_string(r);
    CHECK(html != nullptr);
    CHECK_EQ(s.call_count, 1);
    CHECK_STR(s.format, "html_string");
    CHECK_STR(s.path, "");
    CHECK(has(html, "plugin-marker"));
    CHECK(has(html, "<!DOCTYPE html>"));
    CHECK_STR(std::string(html).substr(0, 22), "<!-- plugin-marker -->");

    const char *preview = sc_report_render_preview_html_string(r);
    CHECK(preview != nullptr);
    CHECK_EQ(s.call_count, 2);
    CHECK_STR(s.format, "preview_html_string");
    CHECK(has(preview, "plugin-marker"));
    CHECK(has(preview, "toolbar"));

    // Single-page preview (0.19.0): the processor runs on it too, the
    // document pages via the ?page= reload contract, and an out-of-range
    // page fails without touching the processor.
    const char *page0 = sc_report_render_preview_html_page(r, 0);
    CHECK(page0 != nullptr);
    CHECK_EQ(s.call_count, 3);
    CHECK_STR(s.format, "preview_html_string");
    CHECK(has(page0, "plugin-marker"));
    CHECK(has(page0, "gotoUrl"));
    const int before_bad = s.call_count;
    CHECK(sc_report_render_preview_html_page(r, 999) == nullptr);
    CHECK_EQ(s.call_count, before_bad);

    // NULL return keeps the engine's document unchanged.
    s.return_null = 1;
    const char *kept = sc_report_render_html_string(r);
    CHECK(kept != nullptr);
    CHECK(!has(kept, "plugin-marker"));
    s.return_null = 0;

    // File export: the callback receives the export path, the written
    // file holds the replacement document.
    const std::string out_path = scheda::plat::join(
        scheda::plat::temp_dir(), "scheda_test_plugin_report.html");
    CHECK(sc_report_export_html(r, out_path.c_str()) == SC_OK);
    CHECK_EQ(s.call_count, 5);
    CHECK_STR(s.format, "html");
    CHECK_STR(s.path, out_path);
    {
        const std::string content = scheda::plat::read_file(out_path);
        CHECK(!content.empty());
        CHECK(has(content, "plugin-marker"));
        CHECK(has(content, "<!DOCTYPE html>"));
    }
    std::remove(out_path.c_str());

    // Preview file export goes through the same channel.
    CHECK(sc_report_export_preview_html(r, out_path.c_str()) == SC_OK);
    CHECK_STR(s.format, "preview_html");
    CHECK_STR(s.path, out_path);
    std::remove(out_path.c_str());

    // Clearing the processor restores the byte-identical plain document.
    CHECK(sc_report_set_html_processor(r, nullptr, nullptr) == SC_OK);
    const char *restored = sc_report_render_html_string(r);
    CHECK(restored != nullptr);
    CHECK_STR(std::string(restored), plain_snapshot);

    CHECK(sc_report_set_html_processor(nullptr, &proc, &s) ==
          SC_ERR_INVALID_ARG);

    sc_report_close(r);
}

} // namespace

int main()
{
    test_lifecycle_hooks();
    test_script_engine_replacement();
    test_script_engine_exec_contract();
    test_html_processor();
    return suite_summary("test_ext_hooks");
}
