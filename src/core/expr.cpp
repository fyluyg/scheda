//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        expr.cpp
/// \brief       Recursive-descent expression evaluator.
///
///              Kept dependency-free: numbers are doubles, strings are UTF-8
///              and every binary operator coerces its operands numerically
///              (empty/non-numeric strings become 0). Comparison switches to
///              lexicographic string comparison when either side is a string.
///
/// \version     v0.5.0
/// \author      fylu
/// \date        2026-12-14
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-12 | 0.1.0 | fylu | Initial version
/// 2026-12-14 | 0.3.0 | fylu | User functions, loops, break/continue/return
/// 2026-12-14 | 0.4.0 | fylu | Built-in library: math, string, date/time, logic
/// 2026-12-14 | 0.5.0 | fylu | JS literals (array/object), indexing/member
///                              access, string methods, var/let declarations
/// 2026-12-16 | 0.6.0 | fylu | Split into four TUs: the JSON layer,
///                              built-in library and script bridge move
///                              to expr_json/expr_builtins/expr_script.cpp
///                              behind the expr_detail internal header;
///                              behaviour unchanged
//********************************************************************
#include "core/expr.hpp"
#include "core/expr_internal.hpp"

#include <cctype>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <utility>
#include <vector>

namespace scheda {

using namespace expr_detail;

namespace {

/// Control flow of a statement list; `return_` carries the function value
/// (or ends the top-level script early).
enum class flow
{
    normal,
    break_,
    continue_,
    return_
};

/// Guards against runaway scripts: call depth and loop iterations.
constexpr int k_max_call_depth = 32;
constexpr long k_max_loop_iters = 1000000;


struct parser
{
    const string &s;
    std::size_t i = 0;
    string err;
    std::map<string, string> *vars = nullptr; ///< persistent script variables
    std::map<string, script_function> *fns = nullptr; ///< defined functions
    /// Local frames, innermost last: function parameters and locals shadow
    /// `vars` on both read and write. Shared across nested parsers (blocks
    /// and calls) so assignments inside them stay visible to the caller.
    std::vector<std::map<string, string>> *frames = nullptr;
    int depth = 0; ///< nested function-call depth (recursion guard)
    long loop_iters = 0; ///< iterations executed in the current loop
    /// Shared execution-step counter (owned by the top-level eval_script
    /// parser, shared through every nested block/call parser so a runaway
    /// loop in any nested script is still counted). nullptr = uncounted.
    long *steps = nullptr;
    long step_limit = 0; ///< max statements before "step limit exceeded"

    parser(const string &src, std::map<string, string> *v,
           std::map<string, script_function> *f,
           std::vector<std::map<string, string>> *fr, int d,
           long *st = nullptr, long sl = 0)
        : s(src), vars(v), fns(f), frames(fr), depth(d), steps(st),
          step_limit(sl)
    {
    }

    bool eof() const { return i >= s.size(); }
    char peek() const { return i < s.size() ? s[i] : '\0'; }
    char take() { return i < s.size() ? s[i++] : '\0'; }

    void skip_ws()
    {
        for (;;)
        {
            while (i < s.size() &&
                   (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' ||
                    s[i] == '\r'))
                ++i;
            // Line comment: "//" to the end of the line.
            if (i + 1 < s.size() && s[i] == '/' && s[i + 1] == '/')
            {
                i += 2;
                while (i < s.size() && s[i] != '\n')
                    ++i;
                continue;
            }
            // Block comment: "/* ... */"; unterminated is a syntax error.
            if (i + 1 < s.size() && s[i] == '/' && s[i + 1] == '*')
            {
                i += 2;
                const std::size_t end = s.find("*/", i);
                if (end == string::npos)
                {
                    err = "unterminated block comment";
                    return;
                }
                i = end + 2;
                continue;
            }
            return;
        }
    }

    /// Is the upcoming word (no whitespace skip) equal to `w`?
    bool word_at(const char *w)
    {
        const std::size_t len = std::strlen(w);
        if (i + len > s.size() || s.compare(i, len, w) != 0)
            return false;
        if (i + len < s.size())
        {
            const char c = s[i + len];
            if (std::isalnum(static_cast<unsigned char>(c)) || c == '_')
                return false;
        }
        return true;
    }

    /// Variable lookup: innermost frame first, then the persistent map.
    string lookup(const string &name) const
    {
        if (frames != nullptr)
        {
            for (auto it = frames->rbegin(); it != frames->rend(); ++it)
            {
                const auto found = it->find(name);
                if (found != it->end())
                    return found->second;
            }
        }
        if (vars != nullptr)
        {
            const auto found = vars->find(name);
            if (found != vars->end())
                return found->second;
        }
        return string();
    }

    /// Assignment target: the innermost frame when inside a function, the
    /// persistent map otherwise.
    void assign(const string &name, const string &text)
    {
        if (frames != nullptr && !frames->empty())
            frames->back()[name] = text;
        else if (vars != nullptr)
            (*vars)[name] = text;
    }

    /// One segment of an lvalue chain: `[expr]` (text holds the index
    /// expression source) or `.name` (text holds the member name).
    struct lv_seg
    {
        bool is_index = false;
        string text;
    };

    /// Evaluate an index expression (from an lvalue or postfix read) in a
    /// nested parser sharing the same variables and frames.
    bool eval_index_expr(const string &text, value &out)
    {
        parser ip(text, vars, fns, frames, depth, steps, step_limit);
        if (!ip.parse_or(out))
        {
            err = ip.err;
            return false;
        }
        return true;
    }

    bool eval(value &out)
    {
        skip_ws();
        if (!parse_or(out))
            return false;
        skip_ws();
        if (!eof())
        {
            err = "unexpected trailing characters";
            return false;
        }
        return true;
    }

    /* ── Statement layer ─────────────────────────────────────────── */

    /// Statement list terminated by '}' (inside a block) or EOF. `out` is
    /// the value of the last executed statement (empty when none ran).
    /// Non-normal flow (break/continue/return) propagates to the caller.
    flow parse_statements(value &out)
    {
        bool ran = false;
        for (;;)
        {
            skip_ws();
            if (eof() || peek() == '}')
            {
                if (!ran)
                    out = value{value::kind::string, 0.0, string()};
                return flow::normal;
            }
            if (peek() == ';')
            {
                take();
                continue;
            }
            flow f = flow::normal;
            if (!parse_statement(out, f))
                return flow::normal;
            if (f != flow::normal)
                return f;
            ran = true;
            // One step per executed statement; a runaway loop (in this or
            // any nested block/call sharing the counter) fails cleanly
            // instead of hanging the render.
            if (steps != nullptr)
            {
                if (++*steps > step_limit)
                {
                    err = "script step limit exceeded";
                    return flow::normal;
                }
            }
            skip_ws();
            if (peek() == ';')
                take();
        }
    }

    /// Parse a `{ ... }` block (the opening brace), propagating control
    /// flow. On break/continue/return the closing brace is still consumed.
    flow parse_block(value &out)
    {
        skip_ws();
        if (peek() != '{')
        {
            err = "expected '{'";
            return flow::normal;
        }
        take();
        const flow f = parse_statements(out);
        skip_ws();
        // parse_statements returns without consuming the ';' that may
        // terminate a return/break/continue, so skip it before the brace.
        if (peek() == ';')
        {
            take();
            skip_ws();
        }
        if (peek() != '}')
        {
            if (err.empty())
                err = "expected '}'";
            return flow::normal;
        }
        take();
        return f;
    }

    bool parse_statement(value &out, flow &f)
    {
        f = flow::normal;
        skip_ws();
        if (eof())
        {
            out = value{value::kind::string, 0.0, string()};
            return true;
        }

        // Bare block.
        if (peek() == '{')
        {
            f = parse_block(out);
            return err.empty();
        }

        // `if (cond) { ... } [else { ... }]` — detected before the
        // expression path; a plain `if(a, b, c)` function call has no `{`
        // after the condition and falls back to the expression parser.
        // A non-empty err means the shape matched but execution failed
        // (syntax error inside the branch, step/iteration limit, ...):
        // that must propagate instead of degrading to "unknown function".
        if (word_at("if"))
        {
            const std::size_t save = i;
            if (parse_if_statement(out, f))
                return true;
            i = save;
            if (!err.empty())
                return false;
        }

        // `while (cond) { ... }`.
        if (word_at("while"))
        {
            const std::size_t save = i;
            if (parse_while(out, f))
                return true;
            i = save;
            if (!err.empty())
                return false;
        }

        // `for (init; cond; step) { ... }`.
        if (word_at("for"))
        {
            const std::size_t save = i;
            if (parse_for(out, f))
                return true;
            i = save;
            if (!err.empty())
                return false;
        }

        // `function name(a, b) { ... }` definition.
        if (word_at("function"))
            return parse_function_def(out);

        // `break` / `continue` / `return`.
        if (word_at("break"))
        {
            i += 5;
            out = value{value::kind::string, 0.0, string()};
            f = flow::break_;
            return true;
        }
        if (word_at("continue"))
        {
            i += 8;
            out = value{value::kind::string, 0.0, string()};
            f = flow::continue_;
            return true;
        }
        if (word_at("return"))
        {
            i += 6;
            value v;
            if (!parse_or(v))
                return false;
            out = v;
            f = flow::return_;
            return true;
        }

        // `var name = expr;` / `let name = expr;` declarations, comma
        // separated; a declaration without an initializer binds an empty
        // string. Detected before the assignment path; when the keyword is
        // not followed by an identifier the text falls back to the
        // expression parser (so a variable literally named `var` works).
        if (word_at("var") || word_at("let"))
        {
            const std::size_t save = i;
            i += 3;
            skip_ws();
            std::string n;
            if (parse_identifier(n))
            {
                for (;;)
                {
                    skip_ws();
                    if (peek() == '=')
                    {
                        take();
                        value v;
                        if (!parse_or(v))
                            return false;
                        assign(n, value_to_string(v));
                        out = v;
                    }
                    else
                    {
                        assign(n, string());
                        out = value{value::kind::string, 0.0, string()};
                    }
                    skip_ws();
                    if (peek() == ',')
                    {
                        take();
                        skip_ws();
                        if (!parse_identifier(n))
                        {
                            err = "expected name after ',' in declaration";
                            return false;
                        }
                        continue;
                    }
                    return true;
                }
            }
            i = save;
            err.clear();
        }

        // Assignment: `name = expr` (`==` is comparison, not assignment),
        // plus a chain write `a[i] = v` / `o.k = v`. The postfix chain is
        // scanned first and only committed when an assignment `=` follows;
        // otherwise the text falls back to the expression parser, which
        // handles the same chains as reads.
        const char c0 = peek();
        if (std::isalpha(static_cast<unsigned char>(c0)) || c0 == '_')
        {
            const std::size_t save = i;
            std::string name;
            parse_identifier(name);
            std::vector<lv_seg> segs;
            for (;;)
            {
                skip_ws();
                if (peek() == '[')
                {
                    take();
                    const std::size_t es = i;
                    int brackets = 1;
                    while (!eof() && brackets > 0)
                    {
                        const char ch = s[i];
                        if (ch == '"' || ch == '\'')
                        {
                            const char q = ch;
                            ++i;
                            while (!eof() && s[i] != q)
                            {
                                if (s[i] == '\\' && i + 1 < s.size())
                                    ++i;
                                ++i;
                            }
                        }
                        else if (ch == '[')
                            ++brackets;
                        else if (ch == ']')
                            --brackets;
                        if (brackets > 0)
                            ++i;
                    }
                    if (brackets != 0)
                    {
                        err = "expected ']'";
                        return false;
                    }
                    segs.push_back({true, s.substr(es, i - es)});
                    ++i; // consume ']'
                }
                else if (peek() == '.')
                {
                    take();
                    skip_ws();
                    std::string m;
                    if (!parse_identifier(m))
                    {
                        err = "expected member name after '.'";
                        return false;
                    }
                    segs.push_back({false, m});
                }
                else
                    break;
            }
            skip_ws();
            if (peek() == '=' && (i + 1 >= s.size() || s[i + 1] != '='))
            {
                take();
                value v;
                if (!parse_or(v))
                    return false;
                if (segs.empty())
                {
                    assign(name, value_to_string(v));
                    out = v;
                }
                else if (!assign_chain(name, segs, v, out))
                    return false;
                return true;
            }
            i = save;
        }

        return parse_or(out);
    }

    /// Perform a chain write `name[i].k = v`. The stored value is revived
    /// from JSON (an empty variable becomes an empty container shaped by
    /// the first segment), descended recursively to the innermost container
    /// and written, then the root is serialized back. String intermediates
    /// holding JSON are revived in place, so a fresh slot can grow into a
    /// container when the chain continues; the write is visible through the
    /// parent (the recursion operates on container-element references).
    bool assign_chain(const string &name, const std::vector<lv_seg> &segs,
                      const value &v, value &out)
    {
        const string stored = lookup(name);
        value root;
        if (!stored.empty())
        {
            if (stored[0] != '[' && stored[0] != '{')
            {
                err = "cannot assign through a non-container value";
                return false;
            }
            std::size_t p = 0;
            string jerr;
            if (!json_parse_value(stored, p, root, jerr, 0))
            {
                err = "stored value is not a valid array/object: " + jerr;
                return false;
            }
            while (p < stored.size() &&
                   (stored[p] == ' ' || stored[p] == '\t' ||
                    stored[p] == '\n' || stored[p] == '\r'))
                ++p;
            if (p != stored.size())
            {
                err = "stored value is not a valid array/object";
                return false;
            }
        }
        else if (segs[0].is_index)
            root = value{value::kind::array, 0.0, string(),
                         std::make_shared<std::vector<value>>(), nullptr};
        else
            root = value{value::kind::object, 0.0, string(), nullptr,
                         std::make_shared<std::map<string, value>>()};

        if (!chain_set(root, segs, 0, v))
            return false;
        assign(name, value_to_json(root, 0));
        out = v;
        return true;
    }

    /// Recursive step of a chain write: navigate one segment of `segs[k]`
    /// and descend; the last segment performs the write. `cur` is a
    /// reference to a container element, so reviving a string into a
    /// container updates the parent in place.
    bool chain_set(value &cur, const std::vector<lv_seg> &segs,
                   std::size_t k, const value &v)
    {
        // Revive a string slot into a container before indexing it
        // (fresh empty slots grow into the shape the chain needs).
        if (cur.k == value::kind::string)
        {
            value revived;
            if (cur.str.empty())
                revived = segs[k].is_index
                              ? value{value::kind::array, 0.0, string(),
                                      std::make_shared<std::vector<value>>(),
                                      nullptr}
                              : value{value::kind::object, 0.0, string(),
                                      nullptr,
                                      std::make_shared<
                                          std::map<string, value>>()};
            else if (!revive_json(cur.str, revived))
            {
                err = "cannot index into a non-container value";
                return false;
            }
            cur = revived;
        }

        const lv_seg &seg = segs[k];
        if (seg.is_index)
        {
            value idx;
            if (!eval_index_expr(seg.text, idx))
                return false;
            if (cur.k == value::kind::array)
            {
                const long li = array_index(idx);
                if (li < 0)
                {
                    err = "array index must be a number";
                    return false;
                }
                if (k + 1 == segs.size())
                {
                    // Write: append at the end, overwrite inside.
                    if (li == static_cast<long>(cur.arr->size()))
                        cur.arr->push_back(v);
                    else if (li < static_cast<long>(cur.arr->size()))
                        (*cur.arr)[static_cast<std::size_t>(li)] = v;
                    else
                    {
                        err = "index out of range in assignment";
                        return false;
                    }
                    return true;
                }
                if (li >= static_cast<long>(cur.arr->size()))
                {
                    err = "index out of range in assignment";
                    return false;
                }
                return chain_set((*cur.arr)[static_cast<std::size_t>(li)],
                                 segs, k + 1, v);
            }
            if (cur.k == value::kind::object)
            {
                const string key = value_to_string(idx);
                if (k + 1 == segs.size())
                {
                    (*cur.obj)[key] = v;
                    return true;
                }
                return chain_set((*cur.obj)[key], segs, k + 1, v);
            }
            err = "cannot index a non-container in assignment";
            return false;
        }

        if (cur.k == value::kind::object)
        {
            if (k + 1 == segs.size())
            {
                (*cur.obj)[seg.text] = v;
                return true;
            }
            return chain_set((*cur.obj)[seg.text], segs, k + 1, v);
        }
        if (cur.k == value::kind::array && seg.text == "length")
        {
            err = "array length is read-only";
            return false;
        }
        err = "cannot set a member of a non-object";
        return false;
    }

    /// Array index of a value: a number or a fully numeric string.
    static long array_index(const value &v)
    {
        double d = 0.0;
        if (!parseable_number(v, d))
            return -1;
        return static_cast<long>(d);
    }

    /// `if` statement; assumes `word_at("if")` held at entry. Returns false
    /// (position untouched semantics handled by the caller) when the text is
    /// not an if-statement shape; a real syntax error inside the shape sets
    /// `err` and returns false as well. Only the taken branch executes, so
    /// side effects (assignments, break/return) respect the condition.
    ///
    /// `execute` is false when an outer if already picked its branch: the
    /// chain is then parsed for syntax errors only, without running any
    /// body. This keeps else-if chains (`else if (...) { ... }`) correct:
    /// the taken branch must not run the skipped alternatives.
    bool parse_if_statement(value &out, flow &f, bool execute = true)
    {
        f = flow::normal;
        i += 2; // consume "if"
        skip_ws();
        if (peek() != '(')
        {
            err = "expected '(' after if";
            return false;
        }
        take();
        value cond;
        if (!parse_or(cond))
            return false; // condition syntax error
        skip_ws();
        if (peek() != ')')
            return false; // not an if-statement: fall back to if()
        take();
        skip_ws();
        if (peek() != '{')
            return false; // no block: fall back to if()

        // Extract the then-block text (brace pairing, strings skipped).
        const std::string then_text = take_braced_block();
        if (!err.empty())
            return false;

        skip_ws();
        std::string else_text;
        bool else_if = false;
        if (word_at("else"))
        {
            i += 4;
            skip_ws();
            if (word_at("if"))
                else_if = true; // else-if chain: parsed recursively below
            else if (peek() != '{')
            {
                err = "expected '{' after else";
                return false;
            }
            else
            {
                else_text = take_braced_block();
                if (!err.empty())
                    return false;
            }
        }

        const bool take_then = truthy(cond);
        const bool run_then = execute && take_then;
        const bool run_else = execute && !take_then;

        if (else_if)
        {
            // The nested if consumes the rest of the chain. Execute it only
            // when the condition failed; otherwise validate it and keep the
            // then-branch result.
            if (run_else)
                return parse_if_statement(out, f);
            if (run_then)
            {
                parser body_p(then_text, vars, fns, frames, depth, steps,
                              step_limit);
                value body_v;
                const flow bf = body_p.parse_statements(body_v);
                if (!body_p.err.empty())
                {
                    err = body_p.err;
                    return false;
                }
                out = body_v;
                f = bf;
                if (f != flow::normal)
                    return true; // break/return: the chain never runs
                value chain_v;
                flow chain_f;
                return parse_if_statement(chain_v, chain_f, false);
            }
            value chain_v;
            flow chain_f;
            return parse_if_statement(chain_v, chain_f, false);
        }

        if (run_then || run_else)
        {
            // Only the taken branch executes (assignments, break/return).
            const string branch = run_then ? then_text : else_text;
            parser body_p(branch, vars, fns, frames, depth, steps,
                          step_limit);
            value body_v;
            const flow bf = body_p.parse_statements(body_v);
            if (!body_p.err.empty())
            {
                err = body_p.err;
                return false;
            }
            out = body_v;
            f = bf;
            return true;
        }
        // Parse-only mode, or a failed condition without else: no branch
        // runs and the statement value is empty.
        out = value{value::kind::string, 0.0, string()};
        return true;
    }

    /// Consume `{ ... }` (opening brace at the cursor) and return the text
    /// between the braces; leaves the cursor after the closing brace. Sets
    /// `err` on an unterminated body.
    string take_braced_block()
    {
        take(); // '{'
        const std::size_t start = i;
        std::size_t brace_depth = 1;
        while (!eof() && brace_depth > 0)
        {
            const char ch = s[i];
            if (ch == '"' || ch == '\'')
            {
                const char q = ch;
                ++i;
                while (!eof() && s[i] != q)
                {
                    if (s[i] == '\\' && i + 1 < s.size())
                        ++i;
                    ++i;
                }
            }
            else if (ch == '/' && i + 1 < s.size() && s[i + 1] == '/')
            {
                // Line comment: braces inside it never count.
                while (!eof() && s[i] != '\n')
                    ++i;
                continue;
            }
            else if (ch == '/' && i + 1 < s.size() && s[i + 1] == '*')
            {
                // Block comment: skip to the closing marker.
                i += 2;
                const std::size_t end = s.find("*/", i);
                if (end == string::npos)
                {
                    err = "unterminated block comment";
                    return string();
                }
                i = end + 2;
                continue;
            }
            else if (ch == '{')
                ++brace_depth;
            else if (ch == '}')
                --brace_depth;
            if (brace_depth > 0)
                ++i;
        }
        if (brace_depth != 0)
        {
            err = "unterminated block";
            return string();
        }
        const std::string body = s.substr(start, i - start);
        ++i; // consume '}'
        return body;
    }

    /// `while (cond) { ... }`; the caller guarantees `word_at("while")`.
    /// The condition is re-parsed from its source span every iteration so
    /// assignments inside the body affect the next check.
    bool parse_while(value &out, flow &f)
    {
        f = flow::normal;
        i += 5; // consume "while"
        skip_ws();
        if (peek() != '(')
            return false; // not a while shape: fall back to expression
        take();
        const std::size_t cond_start = i;
        value cond;
        if (!parse_or(cond))
            return false;
        skip_ws();
        if (peek() != ')')
            return false;
        const std::size_t cond_end = i;
        take(); // ')'
        skip_ws();
        if (peek() != '{')
        {
            err = "expected '{' after while condition";
            return false;
        }

        const string body_text = take_braced_block();
        if (!err.empty())
            return false;

        out = value{value::kind::string, 0.0, string()};
        loop_iters = 0;
        // Re-parsed from its source span every iteration (assignments
        // inside the body affect the next check). The span text lives in a
        // named string: `parser` keeps a reference to its source, so a
        // temporary would dangle after the constructor.
        const string cond_text =
            s.substr(cond_start, cond_end - cond_start);
        for (;;)
        {
            parser cond_p(cond_text, vars, fns, frames, depth, steps,
                          step_limit);
            value c;
            if (!cond_p.parse_or(c))
            {
                err = cond_p.err;
                return false;
            }
            if (!truthy(c))
                break;
            if (++loop_iters > k_max_loop_iters)
            {
                err = "loop iteration limit exceeded";
                return false;
            }
            parser body_p(body_text, vars, fns, frames, depth, steps,
                          step_limit);
            value body_v;
            const flow bf = body_p.parse_statements(body_v);
            if (!body_p.err.empty())
            {
                err = body_p.err;
                return false;
            }
            if (bf == flow::break_)
                break;
            if (bf == flow::return_)
            {
                out = body_v;
                f = flow::return_;
                return true;
            }
            // continue_ falls through to the next iteration
            out = body_v;
        }
        return true;
    }

    /// `for (init; cond; step) { ... }`; the caller guarantees
    /// `word_at("for")`. `init` runs once before the loop, `cond` and
    /// `step` are re-parsed from their source spans every iteration.
    /// Header spans are extracted as text (never executed while scanning)
    /// so side effects happen only at the right time.
    bool parse_for(value &out, flow &f)
    {
        f = flow::normal;
        i += 3; // consume "for"
        skip_ws();
        if (peek() != '(')
            return false; // not a for shape: fall back to expression
        take();

        // init span: up to the top-level ';' (strings and parentheses
        // skipped so `foo(1)` or `i = 1` stay intact).
        skip_ws();
        const std::size_t init_start = i;
        std::size_t paren = 0;
        while (!eof())
        {
            const char ch = s[i];
            if (ch == '"' || ch == '\'')
            {
                const char q = ch;
                ++i;
                while (!eof() && s[i] != q)
                {
                    if (s[i] == '\\' && i + 1 < s.size())
                        ++i;
                    ++i;
                }
            }
            else if (ch == '(')
                ++paren;
            else if (ch == ')' && paren > 0)
                --paren;
            else if (ch == ';' && paren == 0)
                break;
            ++i;
        }
        if (eof() || s[i] != ';')
        {
            err = "expected ';' after for-init";
            return false;
        }
        const string init_text = s.substr(init_start, i - init_start);
        take(); // ';'

        skip_ws();
        const std::size_t cond_start = i;
        if (peek() != ';')
        {
            value cond;
            if (!parse_or(cond))
                return false;
            skip_ws();
            if (peek() != ';')
            {
                err = "expected ';' after for condition";
                return false;
            }
        }
        const std::size_t cond_end = i;
        take(); // ';'

        // step span: up to the matching ')' of the header.
        skip_ws();
        const std::size_t step_start = i;
        paren = 0;
        while (!eof())
        {
            const char ch = s[i];
            if (ch == '"' || ch == '\'')
            {
                const char q = ch;
                ++i;
                while (!eof() && s[i] != q)
                {
                    if (s[i] == '\\' && i + 1 < s.size())
                        ++i;
                    ++i;
                }
            }
            else if (ch == '(')
                ++paren;
            else if (ch == ')' && paren > 0)
                --paren;
            else if (ch == ')')
                break;
            ++i;
        }
        if (eof() || s[i] != ')')
        {
            err = "expected ')' after for step";
            return false;
        }
        const string step_text = s.substr(step_start, i - step_start);
        take(); // ')'

        skip_ws();
        if (peek() != '{')
        {
            err = "expected '{' after for header";
            return false;
        }

        const string body_text = take_braced_block();
        if (!err.empty())
            return false;
        const string cond_text = s.substr(cond_start, cond_end - cond_start);

        // init runs exactly once, before the first condition check.
        if (!init_text.empty())
        {
            parser init_p(init_text, vars, fns, frames, depth, steps,
                          step_limit);
            value init_v;
            const flow inf = init_p.parse_statements(init_v);
            if (!init_p.err.empty())
            {
                err = init_p.err;
                return false;
            }
            if (inf != flow::normal)
            {
                err = "unexpected control flow in for-init";
                return false;
            }
        }

        out = value{value::kind::string, 0.0, string()};
        loop_iters = 0;
        for (;;)
        {
            if (!cond_text.empty())
            {
                parser cond_p(cond_text, vars, fns, frames, depth, steps,
                          step_limit);
                value c;
                if (!cond_p.parse_or(c))
                {
                    err = cond_p.err;
                    return false;
                }
                if (!truthy(c))
                    break;
            }
            if (++loop_iters > k_max_loop_iters)
            {
                err = "loop iteration limit exceeded";
                return false;
            }
            parser body_p(body_text, vars, fns, frames, depth, steps,
                          step_limit);
            value body_v;
            const flow bf = body_p.parse_statements(body_v);
            if (!body_p.err.empty())
            {
                err = body_p.err;
                return false;
            }
            if (bf == flow::break_)
                break;
            if (bf == flow::return_)
            {
                out = body_v;
                f = flow::return_;
                return true;
            }
            out = body_v; // continue_ falls through
            if (!step_text.empty())
            {
                // The step is usually an assignment (`i = i + 1`), so it
                // runs through the statement path.
                parser step_p(step_text, vars, fns, frames, depth, steps,
                              step_limit);
                value step_v;
                const flow sf = step_p.parse_statements(step_v);
                if (!step_p.err.empty())
                {
                    err = step_p.err;
                    return false;
                }
                if (sf != flow::normal)
                {
                    err = "unexpected control flow in for-step";
                    return false;
                }
            }
        }
        return true;
    }

    /// `function name(a, b) { ... }`; registers the definition in `fns`
    /// and yields an empty value. Returns false with `err` set on a
    /// malformed definition (the caller has already matched the word).
    bool parse_function_def(value &out)
    {
        i += 8; // consume "function"
        skip_ws();
        std::string name;
        if (!parse_identifier(name))
        {
            err = "expected function name";
            return false;
        }
        skip_ws();
        if (peek() != '(')
        {
            err = "expected '(' in function definition";
            return false;
        }
        take();
        std::vector<string> params;
        skip_ws();
        while (peek() != ')')
        {
            std::string p;
            if (!parse_identifier(p))
            {
                err = "expected parameter name";
                return false;
            }
            params.push_back(p);
            skip_ws();
            if (peek() == ',')
            {
                take();
                skip_ws();
            }
            else if (peek() != ')')
            {
                err = "expected ',' or ')' in parameter list";
                return false;
            }
        }
        take(); // ')'
        skip_ws();
        if (peek() != '{')
        {
            err = "expected '{' before function body";
            return false;
        }
        const string body = take_braced_block();
        if (!err.empty())
            return false;

        // A user function may not shadow a built-in: the call sites
        // resolve built-ins first, so a same-named definition would be
        // silently dead.
        if (builtin_lookup(name) != nullptr)
        {
            err = "function \"" + name + "\" is built-in";
            return false;
        }

        if (fns != nullptr)
            (*fns)[name] = script_function{std::move(params), body};
        out = value{value::kind::string, 0.0, string()};
        return true;
    }



    /// Parse `(a, b, ...)`; the opening parenthesis has not been consumed
    /// yet. Shared by plain calls and postfix method calls.
    bool parse_arg_list(std::vector<value> &args)
    {
        skip_ws();
        if (peek() != '(')
        {
            err = "expected '(' in argument list";
            return false;
        }
        take();
        skip_ws();
        while (peek() != ')')
        {
            value arg;
            if (!parse_or(arg))
                return false;
            args.push_back(std::move(arg));
            skip_ws();
            if (peek() == ',')
            {
                take();
                skip_ws();
            }
            else if (peek() != ')')
            {
                err = "expected ',' or ')' in argument list";
                return false;
            }
        }
        take(); // ')'
        return true;
    }

    /// Call `name(a, b, ...)`; the opening parenthesis has not been
    /// consumed yet. Builds a fresh frame from the arguments and evaluates
    /// the stored body in a nested parser sharing `vars`/`fns`.
    bool parse_call(const string &name, value &out)
    {
        std::vector<value> args;
        if (!parse_arg_list(args))
            return false;

        // Built-ins are resolved before user functions so a script
        // cannot silently shadow e.g. round().
        const builtin *bi = builtin_lookup(name);
        if (bi != nullptr)
        {
            if (static_cast<int>(args.size()) < bi->min_args ||
                (bi->max_args >= 0 &&
                 static_cast<int>(args.size()) > bi->max_args))
            {
                err = string("bad argument count for ") + name + "()";
                return false;
            }
            out = bi->fn(args, err);
            return err.empty();
        }

        if (fns == nullptr)
        {
            err = "unknown function: " + name;
            return false;
        }
        const auto found = fns->find(name);
        if (found == fns->end())
        {
            err = "unknown function: " + name;
            return false;
        }
        if (depth >= k_max_call_depth)
        {
            err = "function call depth exceeded";
            return false;
        }

        std::map<string, string> frame;
        for (std::size_t pi = 0; pi < found->second.params.size(); ++pi)
            frame[found->second.params[pi]] =
                pi < args.size() ? value_to_string(args[pi]) : string();

        if (frames == nullptr)
        {
            err = "function call without a variable stack";
            return false;
        }
        frames->push_back(std::move(frame));
        parser body_p(found->second.body, vars, fns, frames, depth + 1,
                      steps, step_limit);
        value body_v;
        const flow bf = body_p.parse_statements(body_v);
        frames->pop_back();
        if (!body_p.err.empty())
        {
            err = body_p.err;
            return false;
        }
        // A return supplies the value; falling off the end yields the
        // value of the last statement.
        (void)bf;
        out = body_v;
        return true;
    }

    bool parse_or(value &out)
    {
        if (!parse_and(out))
            return false;
        for (;;)
        {
            skip_ws();
            if (peek() == '|' && i + 1 < s.size() && s[i + 1] == '|')
            {
                take();
                take();
                value rhs;
                if (!parse_and(rhs))
                    return false;
                out = {value::kind::number, truthy(out) || truthy(rhs) ? 1.0 : 0.0,
                       string()};
            }
            else
                return true;
        }
    }

    bool parse_and(value &out)
    {
        if (!parse_cmp(out))
            return false;
        for (;;)
        {
            skip_ws();
            if (peek() == '&' && i + 1 < s.size() && s[i + 1] == '&')
            {
                take();
                take();
                value rhs;
                if (!parse_cmp(rhs))
                    return false;
                out = {value::kind::number, truthy(out) && truthy(rhs) ? 1.0 : 0.0,
                       string()};
            }
            else
                return true;
        }
    }

    bool parse_cmp(value &out)
    {
        if (!parse_add(out))
            return false;
        for (;;)
        {
            skip_ws();
            const char c = peek();
            const char c2 = i + 1 < s.size() ? s[i + 1] : '\0';
            int op = 0; // 1 ==, 2 !=, 3 <, 4 <=, 5 >, 6 >=
            if (c == '=' && c2 == '=')
                op = 1;
            else if (c == '!' && c2 == '=')
                op = 2;
            else if (c == '<' && c2 == '=')
                op = 4;
            else if (c == '>' && c2 == '=')
                op = 6;
            else if (c == '<')
                op = 3;
            else if (c == '>')
                op = 5;
            else
                return true;

            take();
            if (op == 1 || op == 2 || op == 4 || op == 6)
                take();

            value rhs;
            if (!parse_add(rhs))
                return false;

            bool r = false;
            // Numeric comparison when both sides can be read as numbers
            // (a number literal or a fully numeric string such as a data
            // column or variable); string comparison otherwise. `i < 10`
            // with i = "0" must compare numerically, like JavaScript.
            double da = 0.0;
            double db = 0.0;
            const bool num_cmp = parseable_number(out, da) &&
                                 parseable_number(rhs, db);
            if (num_cmp)
            {
                switch (op)
                {
                case 1:
                    r = da == db;
                    break;
                case 2:
                    r = da != db;
                    break;
                case 3:
                    r = da < db;
                    break;
                case 4:
                    r = da <= db;
                    break;
                case 5:
                    r = da > db;
                    break;
                default:
                    r = da >= db;
                    break;
                }
            }
            else
            {
                const string a = value_to_string(out);
                const string b = value_to_string(rhs);
                switch (op)
                {
                case 1:
                    r = a == b;
                    break;
                case 2:
                    r = a != b;
                    break;
                case 3:
                    r = a < b;
                    break;
                case 4:
                    r = a <= b;
                    break;
                case 5:
                    r = a > b;
                    break;
                default:
                    r = a >= b;
                    break;
                }
            }
            out = {value::kind::number, r ? 1.0 : 0.0, string()};
        }
    }

    bool parse_add(value &out)
    {
        if (!parse_mul(out))
            return false;
        for (;;)
        {
            skip_ws();
            const char c = peek();
            if (c != '+' && c != '-')
                return true;
            take();
            value rhs;
            if (!parse_mul(rhs))
                return false;
            const double a = as_number(out);
            const double b = as_number(rhs);
            out = {value::kind::number, c == '+' ? a + b : a - b, string()};
        }
    }

    bool parse_mul(value &out)
    {
        if (!parse_unary(out))
            return false;
        for (;;)
        {
            skip_ws();
            const char c = peek();
            if (c != '*' && c != '/' && c != '%')
                return true;
            take();
            value rhs;
            if (!parse_unary(rhs))
                return false;
            const double a = as_number(out);
            const double b = as_number(rhs);
            double r = 0.0;
            if (c == '*')
                r = a * b;
            else if (c == '/' )
                r = b == 0.0 ? 0.0 : a / b;
            else
                r = b == 0.0 ? 0.0 : std::fmod(a, b);
            out = {value::kind::number, r, string()};
        }
    }

    bool parse_unary(value &out)
    {
        skip_ws();
        const char c = peek();
        if (c == '-')
        {
            take();
            value v;
            if (!parse_unary(v))
                return false;
            out = {value::kind::number, -as_number(v), string()};
            return true;
        }
        if (c == '!')
        {
            take();
            value v;
            if (!parse_unary(v))
                return false;
            out = {value::kind::number, truthy(v) ? 0.0 : 1.0, string()};
            return true;
        }
        return parse_primary(out);
    }

    bool parse_primary(value &out)
    {
        skip_ws();
        if (eof())
        {
            err = "unexpected end of expression";
            return false;
        }
        const char c = peek();
        // `[a, b, ...]` array literal (only reached in expression
        // position; a statement-leading `{` is already a block).
        if (c == '[')
        {
            if (!parse_array_literal(out))
                return false;
            return parse_postfix(out);
        }
        // `{k: v, ...}` object literal.
        if (c == '{')
        {
            if (!parse_object_literal(out))
                return false;
            return parse_postfix(out);
        }
        if (parse_number(out))
            return parse_postfix(out);
        if (parse_string(out))
            return parse_postfix(out);

        std::string word;
        if (parse_identifier(word))
        {
            skip_ws();
            // A call shape `name(...)` (except the built-in `if`):
            // user functions defined anywhere in the shared table.
            if (peek() == '(' && word != "if")
            {
                if (!parse_call(word, out))
                    return false;
                return parse_postfix(out);
            }
            if (word == "if")
            {
                if (!parse_if(out))
                    return false;
                return parse_postfix(out);
            }
            if (word == "true" || word == "false")
            {
                out = {value::kind::number, word == "true" ? 1.0 : 0.0, string()};
                return parse_postfix(out);
            }
            // Script variables: unknown names read as empty strings, so
            // `counter = counter + 1` starts from zero. Inside a function
            // call the local frame shadows the persistent map.
            out = {value::kind::string, 0.0, lookup(word)};
            return parse_postfix(out);
        }

        if (peek() == '(')
        {
            take();
            if (!parse_or(out))
                return false;
            skip_ws();
            if (peek() != ')')
            {
                err = "expected ')'";
                return false;
            }
            take();
            return parse_postfix(out);
        }

        err = "unexpected character";
        return false;
    }

    /// `[a, b, ...]` literal (opening bracket at the cursor); trailing
    /// commas are allowed. Elements share the container on copy.
    bool parse_array_literal(value &out)
    {
        take(); // '['
        auto a = std::make_shared<std::vector<value>>();
        skip_ws();
        if (peek() == ']')
        {
            take();
            out = value{value::kind::array, 0.0, string(), a, nullptr};
            return true;
        }
        for (;;)
        {
            value el;
            if (!parse_or(el))
                return false;
            a->push_back(std::move(el));
            skip_ws();
            if (peek() == ',')
            {
                take();
                skip_ws();
                if (peek() == ']')
                {
                    take();
                    break;
                }
                continue;
            }
            if (peek() == ']')
            {
                take();
                break;
            }
            err = "expected ',' or ']' in array literal";
            return false;
        }
        out = value{value::kind::array, 0.0, string(), a, nullptr};
        return true;
    }

    /// `{k: v, ...}` literal (opening brace at the cursor); keys are
    /// identifiers or quoted strings and a bare key `{k}` is shorthand
    /// for `{k: k}` (the variable's current value). Trailing commas are
    /// allowed.
    bool parse_object_literal(value &out)
    {
        take(); // '{'
        auto m = std::make_shared<std::map<string, value>>();
        skip_ws();
        if (peek() == '}')
        {
            take();
            out = value{value::kind::object, 0.0, string(), nullptr, m};
            return true;
        }
        for (;;)
        {
            skip_ws();
            string key;
            if (peek() == '"' || peek() == '\'')
            {
                value kv;
                if (!parse_string(kv))
                    return false;
                key = kv.str;
            }
            else if (!parse_identifier(key))
            {
                err = "expected object key";
                return false;
            }
            skip_ws();
            value v;
            if (peek() == ':')
            {
                take();
                if (!parse_or(v))
                    return false;
            }
            else
            {
                // Shorthand `{key}` binds the variable's current value.
                v = value{value::kind::string, 0.0, lookup(key)};
            }
            (*m)[key] = std::move(v);
            skip_ws();
            if (peek() == ',')
            {
                take();
                skip_ws();
                if (peek() == '}')
                {
                    take();
                    break;
                }
                continue;
            }
            if (peek() == '}')
            {
                take();
                break;
            }
            err = "expected ',' or '}' in object literal";
            return false;
        }
        out = value{value::kind::object, 0.0, string(), nullptr, m};
        return true;
    }

    /// Postfix chain after an atom: `[i]` indexing, `.name` member access,
    /// `.method(args)` calls. A string base that looks like stored JSON is
    /// revived as an array/object first; otherwise it indexes as a byte
    /// string (JS-style `"abc"[0]`).
    bool parse_postfix(value &out)
    {
        for (;;)
        {
            skip_ws();
            if (peek() == '[')
            {
                take();
                value idx;
                if (!parse_or(idx))
                    return false;
                skip_ws();
                if (peek() != ']')
                {
                    err = "expected ']'";
                    return false;
                }
                take();
                if (!index_value(out, idx, out))
                    return false;
            }
            else if (peek() == '.')
            {
                take();
                skip_ws();
                std::string name;
                if (!parse_identifier(name))
                {
                    err = "expected property name after '.'";
                    return false;
                }
                skip_ws();
                if (peek() == '(')
                {
                    std::vector<value> args;
                    if (!parse_arg_list(args))
                        return false;
                    if (!call_method(out, name, args, out))
                        return false;
                }
                else if (!property_value(out, name, out))
                    return false;
            }
            else
                return true;
        }
    }

    /// Revive a string as stored JSON (`[`/`{` prefix, fully consumed);
    /// returns false when the text is not JSON at all, in which case the
    /// caller applies plain string semantics. `err` stays untouched.
    bool revive_json(const string &text, value &out) const
    {
        if (text.empty() || (text[0] != '[' && text[0] != '{'))
            return false;
        std::size_t p = 0;
        string jerr;
        if (!json_parse_value(text, p, out, jerr, 0))
            return false;
        while (p < text.size() &&
               (text[p] == ' ' || text[p] == '\t' || text[p] == '\n' ||
                text[p] == '\r'))
            ++p;
        return p == text.size();
    }

    /// `base[idx]` read: array element (missing = empty), object member by
    /// string key, or a single byte of a string.
    bool index_value(const value &base, const value &idx, value &out)
    {
        if (base.k == value::kind::array)
        {
            const long li = array_index(idx);
            if (li < 0 || base.arr == nullptr ||
                li >= static_cast<long>(base.arr->size()))
            {
                out = value{value::kind::string, 0.0, string()};
                return true; // JS: out-of-range reads yield undefined
            }
            out = (*base.arr)[static_cast<std::size_t>(li)];
            return true;
        }
        if (base.k == value::kind::object)
        {
            if (base.obj != nullptr)
            {
                const auto found = base.obj->find(value_to_string(idx));
                if (found != base.obj->end())
                {
                    out = found->second;
                    return true;
                }
            }
            out = value{value::kind::string, 0.0, string()};
            return true;
        }
        if (base.k == value::kind::number)
        {
            err = "cannot index a number";
            return false;
        }
        // String: stored JSON first, then byte indexing.
        value revived;
        if (revive_json(base.str, revived))
            return index_value(revived, idx, out);
        const long li = array_index(idx);
        if (li < 0 || li >= static_cast<long>(base.str.size()))
        {
            out = value{value::kind::string, 0.0, string()};
            return true;
        }
        out = value{value::kind::string, 0.0,
                    base.str.substr(static_cast<std::size_t>(li), 1)};
        return true;
    }

    /// `base.name` read: object member (missing = empty), `length` of an
    /// array or string.
    bool property_value(const value &base, const string &name, value &out)
    {
        if (base.k == value::kind::object)
        {
            if (base.obj != nullptr)
            {
                const auto found = base.obj->find(name);
                if (found != base.obj->end())
                {
                    out = found->second;
                    return true;
                }
            }
            out = value{value::kind::string, 0.0, string()};
            return true;
        }
        if (base.k == value::kind::array)
        {
            if (name == "length")
            {
                out = value{value::kind::number,
                            base.arr == nullptr
                                ? 0.0
                                : static_cast<double>(base.arr->size()),
                            string()};
                return true;
            }
            err = "unknown array property: " + name;
            return false;
        }
        if (base.k == value::kind::number)
        {
            err = "cannot access a property of a number";
            return false;
        }
        value revived;
        if (revive_json(base.str, revived))
            return property_value(revived, name, out);
        if (name == "length")
        {
            out = value{value::kind::number,
                        static_cast<double>(base.str.size()), string()};
            return true;
        }
        err = "unknown string property: " + name;
        return false;
    }

    /// Clamp an index/position into `[0, n]` (JS substring/slice rules).
    static long clamp_pos(long x, long n)
    {
        if (x < 0)
            return 0;
        return x > n ? n : x;
    }

    /// String methods (JS semantics: 0-based indices, -1 for "not found")
    /// and `join()` on arrays; a numeric base boxes to its text. Unlike the
    /// plain built-ins (`indexOf` reports 1-based), these follow JavaScript
    /// exactly so ported scripts behave the same.
    bool call_method(const value &base, const string &name,
                     const std::vector<value> &args, value &out)
    {
        if (base.k == value::kind::array)
        {
            if (name == "join")
            {
                const string sep =
                    args.empty() ? "," : value_to_string(args[0]);
                string o;
                if (base.arr != nullptr)
                    for (std::size_t j = 0; j < base.arr->size(); ++j)
                    {
                        if (j)
                            o += sep;
                        o += value_to_string((*base.arr)[j]);
                    }
                out = value{value::kind::string, 0.0, std::move(o)};
                return true;
            }
            err = "unknown array method: " + name;
            return false;
        }
        if (base.k == value::kind::object)
        {
            err = "unknown object method: " + name;
            return false;
        }

        const string str = value_to_string(base);
        const long n = static_cast<long>(str.size());
        if (name == "toUpperCase")
        {
            out = v_str(str_upper(str));
            return true;
        }
        if (name == "toLowerCase")
        {
            out = v_str(str_lower(str));
            return true;
        }
        if (name == "trim")
        {
            out = v_str(str_trim(str, true, true));
            return true;
        }
        if (name == "trimStart")
        {
            out = v_str(str_trim(str, true, false));
            return true;
        }
        if (name == "trimEnd")
        {
            out = v_str(str_trim(str, false, true));
            return true;
        }
        if (name == "charAt")
        {
            const long p = arg_int(args, 0);
            out = v_str(p >= 0 && p < n
                            ? str.substr(static_cast<std::size_t>(p), 1)
                            : string());
            return true;
        }
        if (name == "substring")
        {
            long a = clamp_pos(arg_int(args, 0), n);
            long b = args.size() > 1 ? clamp_pos(arg_int(args, 1), n) : n;
            if (a > b)
                std::swap(a, b);
            out = v_str(str.substr(static_cast<std::size_t>(a),
                                   static_cast<std::size_t>(b - a)));
            return true;
        }
        if (name == "substr")
        {
            long a = arg_int(args, 0);
            if (a < 0)
                a = std::max(0L, n + a);
            const long len = args.size() > 1
                                 ? std::max(0L, arg_int(args, 1))
                                 : n;
            const long b = std::min(n, a + len);
            out = v_str(a >= n ? string()
                               : str.substr(static_cast<std::size_t>(a),
                                          static_cast<std::size_t>(b - a)));
            return true;
        }
        if (name == "slice")
        {
            long a = arg_int(args, 0);
            if (a < 0)
                a = std::max(0L, n + a);
            long b = args.size() > 1 ? arg_int(args, 1) : n;
            if (b < 0)
                b = std::max(0L, n + b);
            a = clamp_pos(a, n);
            b = clamp_pos(b, n);
            out = v_str(a >= b ? string()
                               : str.substr(static_cast<std::size_t>(a),
                                          static_cast<std::size_t>(b - a)));
            return true;
        }
        if (name == "indexOf" || name == "lastIndexOf")
        {
            // args hold only the method's own parameters (the base is the
            // receiver), so the needle is argument 0.
            const string needle = arg_str(args, 0);
            const std::size_t at =
                name == "indexOf" ? str.find(needle) : str.rfind(needle);
            out = v_num(at == string::npos ? -1.0
                                           : static_cast<double>(at));
            return true;
        }
        if (name == "includes")
        {
            out = v_num(str.find(arg_str(args, 0)) != string::npos ? 1.0 : 0.0);
            return true;
        }
        if (name == "startsWith" || name == "endsWith")
        {
            const string part = arg_str(args, 0);
            const bool ok =
                name == "startsWith"
                    ? (str.size() >= part.size() &&
                       str.compare(0, part.size(), part) == 0)
                    : (str.size() >= part.size() &&
                       str.compare(str.size() - part.size(), part.size(),
                                   part) == 0);
            out = v_num(ok ? 1.0 : 0.0);
            return true;
        }
        if (name == "replace")
        {
            // All occurrences, unlike JS (reporting convention, matching
            // the built-in replace()).
            string t = str;
            const string old = arg_str(args, 0);
            const string repl = arg_str(args, 1);
            if (!old.empty())
                for (std::size_t at = t.find(old); at != string::npos;
                     at = t.find(old, at + repl.size()))
                    t.replace(at, old.size(), repl);
            out = v_str(std::move(t));
            return true;
        }
        if (name == "repeat")
        {
            const long c = std::max(0L, arg_int(args, 0));
            // Same data-driven cap as the repeat() built-in.
            constexpr long k_max_repeat = 1000000; // 1M chars
            if (!str.empty() &&
                c > k_max_repeat / static_cast<long>(str.size()))
                return false; // rejected: result too large
            string t;
            t.reserve(str.size() * static_cast<std::size_t>(c));
            for (long j = 0; j < c; ++j)
                t += str;
            out = v_str(std::move(t));
            return true;
        }
        if (name == "padStart" || name == "padEnd")
        {
            const long width = arg_int(args, 0);
            string pad = args.size() > 1 ? value_to_string(args[1]) : " ";
            if (pad.empty())
                pad = " ";
            if (width <= 0 || n >= width)
            {
                out = v_str(str);
                return true;
            }
            const std::size_t need =
                static_cast<std::size_t>(width) - str.size();
            constexpr std::size_t k_max_pad = 1000000; // 1M chars
            if (need > k_max_pad)
                return false; // rejected: result too large
            string fill;
            fill.reserve(need);
            while (fill.size() < need)
                fill += pad;
            fill.resize(need);
            out = v_str(name == "padStart" ? fill + str : str + fill);
            return true;
        }
        if (name == "split")
        {
            // Returns a real array (JS semantics); the optional second
            // argument caps the element count.
            const string sep = arg_str(args, 0);
            const long limit =
                args.size() > 1 ? std::max(0L, arg_int(args, 1)) : -1;
            auto a = std::make_shared<std::vector<value>>();
            if (sep.empty())
            {
                for (std::size_t j = 0;
                     j < str.size() && (limit < 0 ||
                                      static_cast<long>(a->size()) < limit);
                     ++j)
                    a->push_back(
                        value{value::kind::string, 0.0, str.substr(j, 1)});
            }
            else
            {
                std::size_t b = 0;
                for (;;)
                {
                    if (limit >= 0 &&
                        static_cast<long>(a->size()) >= limit)
                        break;
                    const std::size_t at = str.find(sep, b);
                    if (at == string::npos)
                    {
                        a->push_back(value{value::kind::string, 0.0,
                                            str.substr(b)});
                        break;
                    }
                    a->push_back(value{value::kind::string, 0.0,
                                        str.substr(b, at - b)});
                    b = at + sep.size();
                }
            }
            out = value{value::kind::array, 0.0, string(), a, nullptr};
            return true;
        }
        err = "unknown method: " + name;
        return false;
    }

    bool parse_if(value &out)
    {
        skip_ws();
        if (peek() != '(')
        {
            err = "expected '(' after if";
            return false;
        }
        take();

        value cond;
        value then_v;
        value else_v;
        if (!parse_or(cond))
            return false;
        skip_ws();
        if (peek() != ',')
        {
            err = "expected ',' in if()";
            return false;
        }
        take();
        if (!parse_or(then_v))
            return false;
        skip_ws();
        if (peek() != ',')
        {
            err = "expected ',' in if()";
            return false;
        }
        take();
        if (!parse_or(else_v))
            return false;
        skip_ws();
        if (peek() != ')')
        {
            err = "expected ')' in if()";
            return false;
        }
        take();

        out = truthy(cond) ? then_v : else_v;
        return true;
    }

    bool parse_number(value &out)
    {
        skip_ws();
        const char c = peek();
        if (!std::isdigit(static_cast<unsigned char>(c)) && c != '.')
            return false;
        char *end = nullptr;
        const double v = std::strtod(s.c_str() + i, &end);
        if (end == s.c_str() + i)
            return false;
        i = static_cast<std::size_t>(end - s.c_str());
        out = {value::kind::number, v, string()};
        return true;
    }

    bool parse_string(value &out)
    {
        skip_ws();
        const char q = peek();
        if (q != '"' && q != '\'')
            return false;
        take();

        string t;
        while (!eof())
        {
            const char c = take();
            if (c == q)
            {
                out = {value::kind::string, 0.0, std::move(t)};
                return true;
            }
            if (c == '\\' && !eof())
            {
                const char n = take();
                if (n == 'n')
                    t.push_back('\n');
                else if (n == 't')
                    t.push_back('\t');
                else
                    t.push_back(n);
            }
            else
                t.push_back(c);
        }
        err = "unterminated string literal";
        return false;
    }

    bool parse_identifier(std::string &word)
    {
        skip_ws();
        if (eof())
            return false;
        const char c = s[i];
        if (!(std::isalpha(static_cast<unsigned char>(c)) || c == '_'))
            return false;
        const std::size_t start = i;
        while (i < s.size() &&
               (std::isalnum(static_cast<unsigned char>(s[i])) || s[i] == '_'))
            ++i;
        word = s.substr(start, i - start);
        return true;
    }
};

} // namespace


namespace expr_detail {

/// Built-in parser entry: evaluate a single expression. The public
/// eval_expression lives in expr_script.cpp, where the replacement-engine
/// bridge is consulted first.
bool eval_expression_builtin(const string &expr, string &value, string &error)
{
    parser p(expr, nullptr, nullptr, nullptr, 0);
    expr_detail::value result;
    if (!p.eval(result))
    {
        error = p.err;
        return false;
    }
    value = value_to_string(result);
    return true;
}

bool eval_script_builtin(const string &script, std::map<string, string> *vars,
                         string &value, string &error,
                         std::map<string, script_function> *fns,
                         long step_limit)
{
    std::vector<std::map<string, string>> frames;
    long steps = 0;
    parser p(script, vars, fns, &frames, 0, &steps, step_limit);
    expr_detail::value result;
    const flow f = p.parse_statements(result);
    if (!p.err.empty())
    {
        error = p.err;
        return false;
    }
    (void)f; // break/continue/return at the top level simply end the script
    value = value_to_string(result);
    return true;
}

} // namespace expr_detail
} // namespace scheda
