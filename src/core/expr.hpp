//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        expr.hpp
/// \brief       Small expression evaluator for report scripting.
///
///              Provides `$E{...}` expression support: arithmetic, string
///              comparison, boolean logic and `if(cond, then, else)`. On top
///              of the single-expression evaluator there is a small script
///              layer: statements separated by `;`, assignments
///              (`name = expr`), `var`/`let` declarations, `if (cond) { ...
///              } [else { ... }]` blocks, `while (cond) { ... }` and
///              `for (init; cond; step) { ... }` loops, `break`/`continue`/
///              `return` and user functions (`function name(a, b) { ... }`
///              called as `name(x, y)`).
///              Function definitions persist in the function table across
///              scripts, like assignment variables persist in `vars`.
///              Array/object literals (`[a, b]`, `{k: v}`), indexing and
///              member access (`a[i]`, `o.k`) plus JS-style string methods
///              (`"x".toUpperCase()`) round out the JavaScript subset.
///              The expression is evaluated after `$D{}`/`$V{}`/`$S{}` tokens
///              have been literalised by the layout engine.
///
/// \version     v0.6.0
/// \author      fylu
/// \date        2026-12-12
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-12 | 0.1.0 | fylu | Initial version
/// 2026-12-12 | 0.2.0 | fylu | Add script layer: assignments, statements,
///                              if/else blocks and persistent variables
/// 2026-12-14 | 0.3.0 | fylu | Add user functions, while/for loops,
///                              break/continue/return and local scopes
/// 2026-12-14 | 0.5.0 | fylu | Array/object literals, indexing/member
///                              access, string methods, var/let declarations
/// 2026-12-14 | 0.6.0 | fylu | Execution step budget (k_default_step_limit):
///                              statements counted across nested blocks and
///                              function calls, runaway scripts fail cleanly
/// 2026-12-16 | 0.7.0 | fylu | Replaceable evaluator: script_engine_bridge +
///                              script_engine_scope let extension modules
///                              take over $E{} / <Script> evaluation
/// 2026-12-16 | 0.7.1 | fylu | exec contract: bridge gains an exec entry
///                              point; exec_script routes <Script> blocks to
///                              it while expressions keep using eval
//********************************************************************
#ifndef SCHEDA_CORE_EXPR_HPP_
#define SCHEDA_CORE_EXPR_HPP_

#include "core/types.hpp"

#include <map>
#include <vector>

namespace scheda {

/// Default statement budget for eval_script: generous for legitimate
/// reports (100k data rows x ~100 statements each) yet far below what a
/// runaway script would burn through before the per-loop iteration cap
/// (k_max_loop_iters, 1M) stops it. The budget is shared across nested
/// blocks and function calls, so no nesting shape can reset it.
constexpr long k_default_step_limit = 10000000;

/// A user-defined `$E{}` function: named parameters and the raw body text
/// between the braces (parsed on every call, which keeps the definition
/// cheap and allows calls to functions defined later).
struct script_function
{
    std::vector<string> params;
    string body;
};

/// Replacement evaluator bridge (\since 0.15.0): while a bridge is active
/// on the calling thread, eval_expression and eval_script delegate to it
/// instead of the built-in parser. Extension modules (a shared-library
/// evaluator) implement this interface; the C ABI registers it per report
/// via sc_report_set_script_engine and pushes it with script_engine_scope
/// around the render.
struct script_engine_bridge
{
    virtual ~script_engine_bridge() = default;
    /// Evaluate `expr` — an expression or a whole script — with the
    /// variable map `vars` (null when none). True on success (an empty
    /// result is still success); false with `error` set otherwise.
    /// Function definitions and step budgets are the bridge's own
    /// concern: `fns`/`step_limit` of eval_script do not apply to it.
    virtual bool eval(const string &expr,
                      const std::map<string, string> *vars,
                      string &value, string &error) = 0;
    /// Execute a script block (statements, function definitions) for its
    /// side effects; the value is discarded and the resulting variable
    /// map stays owned by the bridge. True on success; false with
    /// `error` set otherwise.
    virtual bool exec(const string &code, string &error) = 0;
};

/// Push `bridge` as the active evaluator for the calling thread until
/// destruction (the previously active bridge, usually none, is restored).
/// Nested scopes stack safely, so re-entrant evaluation from a hook keeps
/// working. The engine runs each report on one thread, so thread-local
/// state is sufficient.
class script_engine_scope
{
  public:
    explicit script_engine_scope(script_engine_bridge *bridge);
    ~script_engine_scope();
    script_engine_scope(const script_engine_scope &) = delete;
    script_engine_scope &operator=(const script_engine_scope &) = delete;

  private:
    script_engine_bridge *previous_;
};

/// Evaluate an expression string into a UTF-8 result.
///
/// Grammar: `||` `&&` `==` `!=` `<` `<=` `>` `>=` `+` `-` `*` `/` `%`,
/// unary `-`/`!`, parentheses, number/string literals, array/object
/// literals (`[a, b]`, `{k: v}`), indexing and member access (`a[i]`,
/// `o.k`), method calls (`"x".trim()`), and `if(c, a, b)`.
///
/// \return true on success (an empty result is still success); false with
///         `error` set on a syntax error.
bool eval_expression(const string &expr, string &value, string &error);

/// Evaluate a `$E{...}` script. Statements are separated by `;`; a statement
/// is an assignment (`name = expr`, also `a[i] = v` / `o.k = v` chain
/// writes), a `var`/`let` declaration, an `if (cond) { ... } [else { ... }]`
/// block, a `while`/`for` loop, `break`/`continue`/`return`, a function
/// definition (`function name(a, b) { ... }`), a bare `{ ... }` block or an
/// expression. The script value is the value of the last executed statement
/// (a `return` supplies the value of a function call). Assignment targets
/// persist in `vars` across scripts sharing the same map; inside a function
/// call assignments go to a local frame that shadows `vars`. Function
/// definitions persist in `fns` the same way; reading an unknown name
/// yields an empty string (0 in numeric contexts).
///
/// Arrays/objects serialize to compact JSON when stored into `vars` (the
/// map stays `map<string, string>`), so later statements revive them on
/// read; containers alias only within a single expression (nested literals,
/// call arguments), not across variable storage. String methods follow JS
/// semantics (0-based indices, -1 when not found), unlike the 1-based
/// built-in helpers such as indexOf().
///
/// Execution is bounded: at most `step_limit` statements run (counted
/// across nested blocks and function calls). Exceeding it fails with
/// "script step limit exceeded" instead of hanging on a runaway loop;
/// loops additionally carry their own per-loop iteration cap.
bool eval_script(const string &script, std::map<string, string> *vars,
                 string &value, string &error,
                 std::map<string, script_function> *fns = nullptr,
                 long step_limit = k_default_step_limit);

/// Execute a script block (a global <Script> block or library script) for
/// its side effects — assignments and function definitions persist in
/// `vars`/`fns`, the script value is discarded.
///
/// Script blocks are the exec entry point of the replacement-engine
/// contract: with a bridge active the block goes to bridge::exec (the
/// engine owns its variable map), otherwise the built-in parser runs it.
/// Expression contexts ($E{}, print-when, highlight conditions) keep
/// using eval_script because they need the script value.
bool exec_script(const string &script, std::map<string, string> *vars,
                 string &error, std::map<string, script_function> *fns = nullptr,
                 long step_limit = k_default_step_limit);

} // namespace scheda

#endif /* SCHEDA_CORE_EXPR_HPP_ */
