//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        expr_internal.hpp
/// \brief       Shared internals of the expression evaluator.
///
///              expr.cpp was split into four translation units (main
///              parser, JSON layer, built-in library, script bridge);
///              the types and functions they share live in
///              scheda::expr_detail — internal to the library, never
///              installed, never referenced by the public expr.hpp.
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
#ifndef SCHEDA_CORE_EXPR_INTERNAL_HPP_
#define SCHEDA_CORE_EXPR_INTERNAL_HPP_

#include "core/expr.hpp"
#include "core/types.hpp"

#include <map>
#include <memory>
#include <vector>

namespace scheda
{
namespace expr_detail
{

/// Runtime value: number, string, or a shared array/object container.
struct value
{
    enum class kind
    {
        number,
        string,
        array, ///< shared vector<value> (reference semantics, like JS)
        object ///< shared map<string, value>
    } k = kind::string;

    double num = 0.0;
    string str;
    /// Containers default to null and are shared on copy, so `b = a` for an
    /// array/object aliases the same container (JS reference semantics) and
    /// mutations through `a[i] = x` are visible through both names.
    std::shared_ptr<std::vector<value>> arr = nullptr;
    std::shared_ptr<std::map<string, value>> obj = nullptr;
};

double as_number(const value &v);
bool parseable_number(const value &v, double &d);
bool truthy(const value &v);
string fmt_num(double v);
string value_to_string(const value &v);
string json_escape(const string &s);
string value_to_json(const value &v, int depth);
bool json_parse_value(const string &t, std::size_t &p, value &out, string &err,
                        int depth = 0);

/// Built-in library table (implemented in expr_builtins.cpp); the parser
/// resolves built-ins before user functions.
using builtin_fn = value (*)(const std::vector<value> &args, string &err);

struct builtin
{
    const char *name;
    int min_args;
    int max_args; ///< -1 = unlimited
    builtin_fn fn;
};

const builtin *builtin_lookup(const string &name);
value v_num(double d);
value v_str(string s);
string arg_str(const std::vector<value> &args, std::size_t i);
double arg_num(const std::vector<value> &args, std::size_t i);
long arg_int(const std::vector<value> &args, std::size_t i);
string str_upper(const string &s);
string str_lower(const string &s);
string str_trim(const string &s, bool left, bool right);

/// Built-in parser entry points (implemented in expr.cpp, called by the
/// script bridge in expr_script.cpp when no replacement engine is active).
bool eval_expression_builtin(const string &expr, string &value, string &error);
bool eval_script_builtin(const string &script, std::map<string, string> *vars,
                            string &value, string &error,
                            std::map<string, script_function> *fns,
                            long step_limit);

} // namespace expr_detail
} // namespace scheda

#endif /* SCHEDA_CORE_EXPR_INTERNAL_HPP_ */
