//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        expr_script.cpp
/// \brief       Script bridge of the expression evaluator.
///
///              The public entry points (eval_expression / eval_script /
///              exec_script) route to the replacement engine when a
///              script_engine_scope is active on the calling thread,
///              and to the built-in parser otherwise. Split out of
///              expr.cpp.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-16
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-16 | 0.1.0 | fylu | Split out of expr.cpp (see expr.cpp 0.6.0)
//********************************************************************
#include "core/expr.hpp"
#include "core/expr_internal.hpp"

namespace scheda {

namespace {

/// Active replacement evaluator for the calling thread (see
/// script_engine_scope); null = built-in parser.
thread_local script_engine_bridge *g_bridge = nullptr;

} // namespace

script_engine_scope::script_engine_scope(script_engine_bridge *bridge)
    : previous_(g_bridge)
{
    g_bridge = bridge;
}

script_engine_scope::~script_engine_scope()
{
    g_bridge = previous_;
}

bool eval_expression(const string &expr, string &value, string &error)
{
    if (g_bridge != nullptr)
        return g_bridge->eval(expr, nullptr, value, error);
    return expr_detail::eval_expression_builtin(expr, value, error);
}

bool eval_script(const string &script, std::map<string, string> *vars,
                 string &value, string &error,
                 std::map<string, script_function> *fns, long step_limit)
{
    // Extension engines own their function table and budgets, so the
    // bridge sees only the script text and the variable map. Expression
    // contexts keep using eval_script because they need the value;
    // script blocks use exec_script below instead.
    if (g_bridge != nullptr)
        return g_bridge->eval(script, vars, value, error);
    return expr_detail::eval_script_builtin(script, vars, value, error, fns,
                                            step_limit);
}

bool exec_script(const string &script, std::map<string, string> *vars,
                 string &error, std::map<string, script_function> *fns,
                 long step_limit)
{
    // Script blocks are the exec entry point of the replacement-engine
    // contract: the bridge owns its variable map, so it gets the raw
    // script text and no result is collected. The built-in parser runs
    // the block for its side effects with the value discarded.
    if (g_bridge != nullptr)
        return g_bridge->exec(script, error);
    string unused;
    return eval_script(script, vars, unused, error, fns, step_limit);
}

} // namespace scheda
