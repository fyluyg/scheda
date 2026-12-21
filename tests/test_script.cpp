//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_script.cpp
/// \brief       Tests for the `$E{}` script layer: assignments, multi-
///              statement scripts, if/else blocks, variable persistence
///              across items of the same layout pass, and the JavaScript
///              subset (array/object literals, chain writes, var/let,
///              string methods).
///
/// \version     v0.3.0
/// \author      fylu
/// \date        2026-12-13
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-13 | 0.1.0 | fylu | Initial version
/// 2026-12-14 | 0.2.0 | fylu | JS literals, chain writes, var/let and
///                              string method coverage
/// 2026-12-14 | 0.3.0 | fylu | Execution step budget tests: runaway loops
///                              (top-level and inside called functions)
///                              fail cleanly within a small budget
//********************************************************************
#include "test_framework.hpp"

#include "core/expr.hpp"
#include "model/report.hpp"
#include "layout/layout.hpp"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace {

int test_script_basics()
{
    std::map<scheda::string, scheda::string> vars;
    scheda::string value;
    scheda::string error;

    // Assignment returns the assigned value and persists it.
    CHECK(scheda::eval_script("x = 2 + 3", &vars, value, error));
    CHECK_STR(value, "5");
    CHECK_STR(vars["x"], "5");

    // Multi-statement script: value of the last statement.
    CHECK(scheda::eval_script("x = 1; y = 2; x + y", &vars, value, error));
    CHECK_STR(value, "3");

    // Reading an unknown variable yields an empty string / zero.
    CHECK(scheda::eval_script("z + 10", &vars, value, error));
    CHECK_STR(value, "10");

    // if/else blocks.
    CHECK(scheda::eval_script("if (x > 0) { \"pos\" } else { \"neg\" }", &vars,
                              value, error));
    CHECK_STR(value, "pos");
    CHECK(scheda::eval_script("if (x < 0) { \"neg\" } else { \"pos\" }", &vars,
                              value, error));
    CHECK_STR(value, "pos");

    // Block-local flow: an if without else yields an empty value.
    CHECK(scheda::eval_script("if (x < 0) { \"hidden\" }", &vars, value,
                              error));
    CHECK_STR(value, "");

    // The classic if(c, a, b) function form still parses.
    CHECK(scheda::eval_script("if(1, 42, 0)", &vars, value, error));
    CHECK_STR(value, "42");

    // Assignments mutate the shared map, so later reads see them.
    CHECK(scheda::eval_script("counter = counter + 1", &vars, value, error));
    CHECK_STR(value, "1");
    CHECK(scheda::eval_script("counter = counter + 1", &vars, value, error));
    CHECK_STR(value, "2");

    // Nested blocks.
    CHECK(scheda::eval_script(
              "if (1) { if (0) { \"a\" } else { \"b\" } }", &vars, value,
              error));
    CHECK_STR(value, "b");

    // Syntax errors are still reported.
    CHECK(!scheda::eval_script("if (1) {", &vars, value, error));
    CHECK(!scheda::eval_script("x = ", &vars, value, error));

    return suite_summary("test_script_basics");
}

int test_script_functions()
{
    std::map<scheda::string, scheda::string> vars;
    std::map<scheda::string, scheda::script_function> fns;
    scheda::string value;
    scheda::string error;

    // Definition registers the function and yields an empty value.
    CHECK(scheda::eval_script("function twice(x) { x * 2 }", &vars, value,
                              error, &fns));
    CHECK_STR(value, "");
    CHECK_EQ(fns.size(), 1u);

    // Calling it evaluates the body with the argument bound.
    CHECK(scheda::eval_script("twice(21)", &vars, value, error, &fns));
    CHECK_STR(value, "42");

    // Multi-argument functions and arithmetic mixing params with globals.
    CHECK(scheda::eval_script("function add(a, b) { a + b }", &vars, value,
                              error, &fns));
    CHECK(scheda::eval_script("add(2, 3)", &vars, value, error, &fns));
    CHECK_STR(value, "5");
    CHECK(scheda::eval_script("base = 10; add(base, 5)", &vars, value, error,
                              &fns));
    CHECK_STR(value, "15");

    // Local frames shadow globals; parameters do not leak out.
    CHECK(scheda::eval_script("x = 100", &vars, value, error, &fns));
    CHECK(scheda::eval_script("function f(x) { x = x + 1; x }", &vars, value,
                              error, &fns));
    CHECK(scheda::eval_script("f(1)", &vars, value, error, &fns));
    CHECK_STR(value, "2");
    CHECK_STR(vars["x"], "100");

    // `return` supplies the value; recursion works within the depth guard.
    CHECK(scheda::eval_script("function fact(n) { "
                              "if (n <= 1) { return 1 } "
                              "n * fact(n - 1) }",
                              &vars, value, error, &fns));
    CHECK(scheda::eval_script("fact(5)", &vars, value, error, &fns));
    CHECK_STR(value, "120");

    // Missing arguments default to empty (0 in arithmetic).
    CHECK(scheda::eval_script("function g(a, b) { a + b }", &vars, value,
                              error, &fns));
    CHECK(scheda::eval_script("g(7)", &vars, value, error, &fns));
    CHECK_STR(value, "7");

    // Unknown calls are errors, not silent empty values.
    CHECK(!scheda::eval_script("nosuch(1)", &vars, value, error, &fns));

    // Excessive recursion is caught.
    CHECK(scheda::eval_script("function loop(n) { loop(n + 1) }", &vars, value,
                              error, &fns));
    CHECK(!scheda::eval_script("loop(0)", &vars, value, error, &fns));

    return suite_summary("test_script_functions");
}

int test_script_loops()
{
    std::map<scheda::string, scheda::string> vars;
    scheda::string value;
    scheda::string error;

    // while: accumulate into a persistent variable.
    CHECK(scheda::eval_script("sum = 0; i = 0; "
                              "while (i < 5) { sum = sum + i; i = i + 1 } "
                              "sum",
                              &vars, value, error));
    CHECK_STR(value, "10");

    // break stops the loop early.
    CHECK(scheda::eval_script("sum = 0; i = 0; "
                              "while (1) { i = i + 1; "
                              "if (i == 3) { break } sum = sum + i } "
                              "sum",
                              &vars, value, error));
    CHECK_STR(value, "3"); // 1 + 2

    // continue skips an iteration.
    CHECK(scheda::eval_script("sum = 0; i = 0; "
                              "while (i < 4) { i = i + 1; "
                              "if (i == 2) { continue } sum = sum + i } "
                              "sum",
                              &vars, value, error));
    CHECK_STR(value, "8"); // 1 + 3 + 4

    // for: init / condition / step, and the final value of the body.
    CHECK(scheda::eval_script("sum = 0; "
                              "for (i = 1; i <= 5; i = i + 1) { "
                              "sum = sum + i } sum",
                              &vars, value, error));
    CHECK_STR(value, "15");

    // A for loop without a condition runs until break.
    CHECK(scheda::eval_script("sum = 0; "
                              "for (i = 0; ; i = i + 1) { "
                              "if (i == 4) { break } sum = sum + i } sum",
                              &vars, value, error));
    CHECK_STR(value, "6"); // 0 + 1 + 2 + 3

    // return exits the enclosing script.
    CHECK(scheda::eval_script("sum = 0; i = 0; "
                              "while (i < 10) { i = i + 1; "
                              "if (i == 3) { return 99 } } sum",
                              &vars, value, error));
    CHECK_STR(value, "99");

    // The iteration limit guards runaway loops.
    CHECK(!scheda::eval_script("while (1) { i = 0 }", &vars, value, error));

    return suite_summary("test_script_loops");
}

int test_script_elseif_chain()
{
    std::map<scheda::string, scheda::string> vars;
    std::map<scheda::string, scheda::script_function> fns;
    scheda::string value;
    scheda::string error;

    // else-if chains: each alternative tests in order, the first match
    // wins, and skipped alternatives never execute.
    CHECK(scheda::eval_script(
              "function rank(q) { "
              "if (q >= 10) { 'high' } else if (q >= 5) { 'ok' } "
              "else { 'low' } }",
              &vars, value, error, &fns));
    CHECK(scheda::eval_script("rank(12)", &vars, value, error, &fns));
    CHECK_STR(value, "high");
    CHECK(scheda::eval_script("rank(6)", &vars, value, error, &fns));
    CHECK_STR(value, "ok");
    CHECK(scheda::eval_script("rank(2)", &vars, value, error, &fns));
    CHECK_STR(value, "low");

    // Skipped branches must not run: the taken then-branch wins and the
    // rest of the chain stays inert.
    CHECK(scheda::eval_script(
              "function t(x) { r = 'then'; "
              "if (x > 0) { r = 'pos' } else if (x < 0) { r = 'neg' } "
              "else { r = 'zero' }; r }",
              &vars, value, error, &fns));
    CHECK(scheda::eval_script("t(5)", &vars, value, error, &fns));
    CHECK_STR(value, "pos");
    CHECK(scheda::eval_script("t(-5)", &vars, value, error, &fns));
    CHECK_STR(value, "neg");
    CHECK(scheda::eval_script("t(0)", &vars, value, error, &fns));
    CHECK_STR(value, "zero");

    // A deeper chain, and chains without a trailing else.
    CHECK(scheda::eval_script(
              "function g(x) { if (x == 1) { 'a' } else if (x == 2) "
              "{ 'b' } else if (x == 3) { 'c' } else { 'z' } }",
              &vars, value, error, &fns));
    CHECK(scheda::eval_script("g(3)", &vars, value, error, &fns));
    CHECK_STR(value, "c");
    CHECK(scheda::eval_script("g(9)", &vars, value, error, &fns));
    CHECK_STR(value, "z");
    CHECK(scheda::eval_script(
              "function h(x) { if (x == 1) { 'a' } else if (x == 2) "
              "{ 'b' } }",
              &vars, value, error, &fns));
    CHECK(scheda::eval_script("h(2)", &vars, value, error, &fns));
    CHECK_STR(value, "b");
    CHECK(scheda::eval_script("h(7)", &vars, value, error, &fns));
    CHECK_STR(value, ""); // no branch matched, no trailing else

    // The chain may appear at script top level as well.
    CHECK(scheda::eval_script(
              "r = 'then'; if (5 > 0) { r = 'pos' } else if (5 < 0) "
              "{ r = 'neg' } else { r = 'zero' }; r",
              &vars, value, error, &fns));
    CHECK_STR(value, "pos");

    // Comments are whitespace: line comments run to end of line, block
    // comments nest-free, and braces inside them never count.
    CHECK(scheda::eval_script(
              "// leading comment\nx = 1; /* inline */ y = 2; x + y",
              &vars, value, error, &fns));
    CHECK_STR(value, "3");
    CHECK(scheda::eval_script(
              "function c(x) { // brace in comment: {\n"
              "  if (x > 0) { 'pos' } /* } */ else { 'neg' } }\n"
              "c(1); c(-1)",
              &vars, value, error, &fns));
    CHECK_STR(value, "neg"); // last statement value; both calls parsed fine
    // An unterminated block comment is reported, not silently ignored.
    CHECK(!scheda::eval_script("x = 1; /* never closed", &vars, value, error,
                               &fns));

    return suite_summary("test_script_elseif_chain");
}

int test_script_in_layout()
{
    // One Data band with two Text items: the first accumulates a running
    // counter via $E{}, the second classifies the row. The DataFooter reads
    // the final counter, proving variables persist across sections of the
    // same layout pass.
    scheda::report_model model;
    model.name = "ScriptLayout";
    model.page_.page_size = scheda::size{595, 842};

    auto data = std::make_unique<scheda::band>();
    data->type = scheda::band_type::data;
    data->geometry = scheda::rect{0, 0, 515, 24};
    data->datasource = "rows";

    auto counter = std::make_unique<scheda::text_item>();
    counter->geometry = scheda::rect{0, 0, 100, 24};
    counter->content = "$E{n = n + 1; n}";
    data->items.push_back(std::move(counter));

    auto bucket = std::make_unique<scheda::text_item>();
    bucket->geometry = scheda::rect{100, 0, 200, 24};
    bucket->content =
        "$E{if ($D{qty} > 5) { \"big\" } else { \"small\" }}";
    data->items.push_back(std::move(bucket));
    model.page_.bands.push_back(std::move(data));

    auto footer = std::make_unique<scheda::band>();
    footer->type = scheda::band_type::data_footer;
    footer->geometry = scheda::rect{0, 0, 515, 24};
    auto total = std::make_unique<scheda::text_item>();
    total->geometry = scheda::rect{0, 0, 200, 24};
    total->content = "rows: $E{n}";
    footer->items.push_back(std::move(total));
    model.page_.bands.push_back(std::move(footer));

    // Row source: three rows with qty 3 / 8 / 6.
    struct rows_source : scheda::row_source
    {
        std::vector<scheda::variables_map> rows_;
        int index_ = -1;

        bool next() override { return ++index_ < 3; }
        scheda::string value(const scheda::string &column) const override
        {
            const auto it = rows_[static_cast<std::size_t>(index_)].find(
                column);
            return it != rows_[static_cast<std::size_t>(index_)].end()
                       ? it->second
                       : scheda::string();
        }
    } source;
    source.rows_ = {{{"qty", "3"}}, {{"qty", "8"}}, {{"qty", "4"}}};
    // Expect one "big" (qty 8) and two "small" (qty 3 and 4).
    scheda::layout_result result;
    scheda::string error;
    CHECK(scheda::layout_report(model, &source, nullptr, result, error));
    CHECK(result.pages.size() >= 1);

    // Collect every placed text on page 0.
    std::vector<scheda::string> texts;
    for (const auto &t : result.pages[0].texts)
        texts.push_back(t.text);

    CHECK_EQ(texts.size(), 7u); // 3 rows x 2 items + 1 footer text
    // The Data band renders per row: 3 counters + 3 buckets, then the
    // footer. Find the footer text and the bucket values.
    scheda::string footer_text;
    int big = 0;
    int small = 0;
    for (const auto &t : texts)
    {
        if (t == "big")
            ++big;
        if (t == "small")
            ++small;
        if (t.rfind("rows: ", 0) == 0)
            footer_text = t;
    }
    CHECK_EQ(big, 1);   // qty 8 only
    CHECK_EQ(small, 2); // qty 3 and 6
    CHECK_STR(footer_text, "rows: 3");

    return suite_summary("test_script_in_layout");
}

int test_script_js_literals()
{
    std::map<scheda::string, scheda::string> vars;
    std::map<scheda::string, scheda::script_function> fns;
    scheda::string value;
    scheda::string error;

    // Array literal + indexing + length.
    CHECK(scheda::eval_script("a = [10, 20, 30]", &vars, value, error));
    CHECK_STR(value, "[10,20,30]");
    CHECK_STR(vars["a"], "[10,20,30]"); // stored as JSON text
    CHECK(scheda::eval_script("a[0]", &vars, value, error));
    CHECK_STR(value, "10");
    CHECK(scheda::eval_script("a[1] + a[2]", &vars, value, error));
    CHECK_STR(value, "50");
    CHECK(scheda::eval_script("a.length", &vars, value, error));
    CHECK_STR(value, "3");
    // Out-of-range reads yield an empty string (undefined).
    CHECK(scheda::eval_script("a[9]", &vars, value, error));
    CHECK_STR(value, "");

    // Nested literals, mixed element types, trailing commas.
    CHECK(scheda::eval_script(
              "b = [[1, 2], {x: 3}, \"s\", ]", &vars, value, error));
    CHECK_STR(value, "[[1,2],{\"x\":3},\"s\"]");
    CHECK(scheda::eval_script("b[0][1]", &vars, value, error));
    CHECK_STR(value, "2");
    CHECK(scheda::eval_script("b[1].x", &vars, value, error));
    CHECK_STR(value, "3");

    // Element writes (append at the end) and member writes.
    CHECK(scheda::eval_script("a[3] = 40", &vars, value, error));
    CHECK_STR(value, "40");
    CHECK_STR(vars["a"], "[10,20,30,40]");
    CHECK(scheda::eval_script("a[0] = 1", &vars, value, error));
    CHECK_STR(vars["a"], "[1,20,30,40]");
    CHECK(scheda::eval_script("b[1].y = 4", &vars, value, error));
    CHECK_STR(vars["b"], "[[1,2],{\"x\":3,\"y\":4},\"s\"]");
    // Sparse writes are rejected.
    CHECK(!scheda::eval_script("a[9] = 1", &vars, value, error));

    // Fresh variables shape themselves from the first segment.
    CHECK(scheda::eval_script("fresh[0] = 7", &vars, value, error));
    CHECK_STR(vars["fresh"], "[7]");
    CHECK(scheda::eval_script("o.name = \"n\"", &vars, value, error));
    CHECK_STR(vars["o"], "{\"name\":\"n\"}");

    // Object literals: quoted keys, shorthand, dynamic key reads.
    CHECK(scheda::eval_script("k = \"dyn\"; c = {a: 1, \"b c\": 2, k}",
                              &vars, value, error));
    CHECK_STR(value, "{\"a\":1,\"b c\":2,\"k\":\"dyn\"}");
    CHECK(scheda::eval_script("c.a", &vars, value, error));
    CHECK_STR(value, "1");
    CHECK(scheda::eval_script("c[\"b c\"]", &vars, value, error));
    CHECK_STR(value, "2");
    CHECK(scheda::eval_script("c.k", &vars, value, error));
    CHECK_STR(value, "dyn");

    // Arrays/objects are truthy and pass through function calls.
    CHECK(scheda::eval_script("if ([]) { \"t\" } else { \"f\" }", &vars,
                              value, error));
    CHECK_STR(value, "t");
    CHECK(scheda::eval_script("function first(x) { x[0] }", &vars, value,
                              error, &fns));
    CHECK(scheda::eval_script("first([9, 8])", &vars, value, error, &fns));
    CHECK_STR(value, "9");

    // Variable storage is a JSON snapshot (value semantics across
    // statements); containers only alias within one expression, e.g.
    // through nested literals or function parameters.
    CHECK(scheda::eval_script("d = [1]; e = d; e[0] = 2", &vars, value,
                              error));
    CHECK_STR(vars["d"], "[1]");
    CHECK_STR(vars["e"], "[2]");
    CHECK(scheda::eval_script("g = [7]; h = [g]; h[0][0] = 8", &vars, value,
                              error));
    CHECK_STR(value, "8");       // the statement value is the assigned 8
    CHECK_STR(vars["h"], "[[8]]"); // aliasing inside one expression

    return suite_summary("test_script_js_literals");
}

int test_script_js_declarations()
{
    std::map<scheda::string, scheda::string> vars;
    scheda::string value;
    scheda::string error;

    // var/let with initializers behave like assignments.
    CHECK(scheda::eval_script("var x = 5", &vars, value, error));
    CHECK_STR(value, "5");
    CHECK_STR(vars["x"], "5");
    CHECK(scheda::eval_script("let y = x + 1", &vars, value, error));
    CHECK_STR(vars["y"], "6");

    // Declarations without initializers bind an empty string.
    CHECK(scheda::eval_script("var z", &vars, value, error));
    CHECK_STR(vars["z"], "");
    CHECK(scheda::eval_script("z = z + 1", &vars, value, error));
    CHECK_STR(vars["z"], "1");

    // Comma-separated declarations.
    CHECK(scheda::eval_script("var a = 1, b = 2, c", &vars, value, error));
    CHECK_STR(vars["a"], "1");
    CHECK_STR(vars["b"], "2");
    CHECK_STR(vars["c"], "");

    // `var` in a for-init works like in JS.
    CHECK(scheda::eval_script("for (var i = 0; i < 3; i = i + 1) { last = i }",
                              &vars, value, error));
    CHECK_STR(vars["last"], "2");

    // `var`/`let` as plain variable names still parse (fallback path).
    CHECK(scheda::eval_script("var = 9", &vars, value, error));
    CHECK_STR(vars["var"], "9");
    CHECK(scheda::eval_script("var + 1", &vars, value, error));
    CHECK_STR(value, "10");

    return suite_summary("test_script_js_declarations");
}

int test_script_string_methods()
{
    std::map<scheda::string, scheda::string> vars;
    scheda::string value;
    scheda::string error;

    // Case, whitespace and indexing (JS 0-based semantics).
    CHECK(scheda::eval_script("\"Ab\".toUpperCase()", &vars, value, error));
    CHECK_STR(value, "AB");
    CHECK(scheda::eval_script("\"Ab\".toLowerCase()", &vars, value, error));
    CHECK_STR(value, "ab");
    CHECK(scheda::eval_script("\"  x \".trim()", &vars, value, error));
    CHECK_STR(value, "x");
    CHECK(scheda::eval_script("\"abc\"[0]", &vars, value, error));
    CHECK_STR(value, "a");
    CHECK(scheda::eval_script("\"abc\".length", &vars, value, error));
    CHECK_STR(value, "3");

    // Slicing: substring/substr/slice.
    CHECK(scheda::eval_script("\"hello\".substring(1, 3)", &vars, value,
                              error));
    CHECK_STR(value, "el");
    CHECK(scheda::eval_script("\"hello\".substring(3)", &vars, value, error));
    CHECK_STR(value, "lo");
    CHECK(scheda::eval_script("\"hello\".substr(2, 3)", &vars, value, error));
    CHECK_STR(value, "llo");
    CHECK(scheda::eval_script("\"hello\".substr(-2)", &vars, value, error));
    CHECK_STR(value, "lo");
    CHECK(scheda::eval_script("\"hello\".slice(1, 4)", &vars, value, error));
    CHECK_STR(value, "ell");
    CHECK(scheda::eval_script("\"hello\".slice(-3)", &vars, value, error));
    CHECK_STR(value, "llo");

    // Search: 0-based and -1 for missing, like JS.
    CHECK(scheda::eval_script("\"banana\".indexOf(\"na\")", &vars, value,
                              error));
    CHECK_STR(value, "2");
    CHECK(scheda::eval_script("\"banana\".lastIndexOf(\"na\")", &vars,
                              value, error));
    CHECK_STR(value, "4");
    CHECK(scheda::eval_script("\"banana\".indexOf(\"zz\")", &vars, value,
                              error));
    CHECK_STR(value, "-1");
    CHECK(scheda::eval_script("\"banana\".includes(\"nan\")", &vars, value,
                              error));
    CHECK_STR(value, "1");
    CHECK(scheda::eval_script("\"abc\".startsWith(\"ab\")", &vars, value,
                              error));
    CHECK_STR(value, "1");
    CHECK(scheda::eval_script("\"abc\".endsWith(\"bc\")", &vars, value,
                              error));
    CHECK_STR(value, "1");

    // Transformations.
    CHECK(scheda::eval_script("\"a-b-c\".replace(\"-\", \"+\")", &vars,
                              value, error));
    CHECK_STR(value, "a+b+c");
    CHECK(scheda::eval_script("\"ab\".repeat(3)", &vars, value, error));
    CHECK_STR(value, "ababab");
    CHECK(scheda::eval_script("\"5\".padStart(3, \"0\")", &vars, value,
                              error));
    CHECK_STR(value, "005");
    CHECK(scheda::eval_script("\"5\".padEnd(3, \".\")", &vars, value, error));
    CHECK_STR(value, "5..");

    // split returns a real array; join works on arrays.
    CHECK(scheda::eval_script("\"a,b,c\".split(\",\")[1]", &vars, value,
                              error));
    CHECK_STR(value, "b");
    CHECK(scheda::eval_script("\"abc\".split(\"\").length", &vars, value,
                              error));
    CHECK_STR(value, "3");
    CHECK(scheda::eval_script("[1, 2, 3].join(\"-\")", &vars, value, error));
    CHECK_STR(value, "1-2-3");

    // Methods chain and work on variables / results.
    CHECK(scheda::eval_script("s = \"  Hello World \"; s.trim().toUpperCase()",
                              &vars, value, error));
    CHECK_STR(value, "HELLO WORLD");
    CHECK(scheda::eval_script("\"abc\".charAt(1)", &vars, value, error));
    CHECK_STR(value, "b");

    // Unknown methods are errors.
    CHECK(!scheda::eval_script("\"x\".nope()", &vars, value, error));

    return suite_summary("test_script_string_methods");
}

int test_script_step_limit()
{
    std::map<scheda::string, scheda::string> vars;
    std::map<scheda::string, scheda::script_function> fns;
    scheda::string value;
    scheda::string error;

    // A runaway loop must fail cleanly instead of hanging the render.
    CHECK(!scheda::eval_script("while (1) { x = x + 1; }", &vars, value,
                               error, nullptr, 100));
    CHECK(error.find("step limit") != scheda::string::npos);

    // The budget is shared across nested function calls: a loop inside a
    // called function cannot reset the counter and run unbounded.
    error.clear();
    CHECK(!scheda::eval_script("function f() { while (1) { y = y + 1; } } f();",
                               &vars, value, error, &fns, 100));
    CHECK(error.find("step limit") != scheda::string::npos);

    // Legitimate scripts stay within their budget and still succeed.
    CHECK(scheda::eval_script("x = 1; x = x + 1; x = x + 1; x", &vars, value,
                              error, nullptr, 100));
    CHECK_STR(value, "3");

    // A normal script also passes under the default (generous) budget.
    CHECK(scheda::eval_script("for (i = 0; i < 10; i = i + 1) { x = x + i; } x",
                              &vars, value, error));
    CHECK_STR(value, "48");

    return suite_summary("test_script_step_limit");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_script_basics();
    fails += test_script_functions();
    fails += test_script_loops();
    fails += test_script_elseif_chain();
    fails += test_script_in_layout();
    fails += test_script_js_literals();
    fails += test_script_js_declarations();
    fails += test_script_string_methods();
    fails += test_script_step_limit();
    printf("test_script: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
