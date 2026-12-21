//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        test_expr_builtins.cpp
/// \brief       Tests for the built-in function library of the script
///              evaluator: math, string, date/time and logic helpers,
///              argument-count validation and the built-in shadowing
///              guard.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-14
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-14 | 0.1.0 | fylu | Initial version
//********************************************************************
#include "test_framework.hpp"

#include "core/expr.hpp"

#include <map>
#include <string>

namespace {

/// Evaluate one script and return its value (empty on failure).
scheda::string run(const char *script, scheda::string *error_out = nullptr)
{
    std::map<scheda::string, scheda::string> vars;
    scheda::string value;
    scheda::string error;
    if (!scheda::eval_script(script, &vars, value, error) && error_out != nullptr)
        *error_out = error;
    return value;
}

bool run_ok(const char *script)
{
    std::map<scheda::string, scheda::string> vars;
    scheda::string value;
    scheda::string error;
    return scheda::eval_script(script, &vars, value, error);
}

int test_math_builtins()
{
    CHECK_STR(run("abs(-3.5)"), "3.5");
    CHECK_STR(run("abs(4)"), "4");
    CHECK_STR(run("round(3.14159, 2)"), "3.14");
    CHECK_STR(run("round(3.14159)"), "3");
    CHECK_STR(run("round(-2.5)"), "-3"); // half away from zero
    CHECK_STR(run("floor(3.9)"), "3");
    CHECK_STR(run("ceil(3.1)"), "4");
    CHECK_STR(run("trunc(-3.9)"), "-3");
    CHECK_STR(run("sqrt(16)"), "4");
    CHECK_STR(run("sqrt(-4)"), "0");
    CHECK_STR(run("pow(2, 10)"), "1024");
    CHECK_STR(run("exp(0)"), "1");
    CHECK_STR(run("log(1)"), "0");
    CHECK_STR(run("log10(1000)"), "3");
    CHECK_STR(run("mod(7, 3)"), "1");
    CHECK_STR(run("mod(7, 0)"), "0");
    CHECK_STR(run("min(3, 1, 2)"), "1");
    CHECK_STR(run("max(3, 1, 2)"), "3");
    CHECK_STR(run("sign(-9)"), "-1");
    CHECK_STR(run("sign(0)"), "0");
    CHECK_STR(run("clamp(15, 0, 10)"), "10");
    CHECK_STR(run("clamp(-5, 0, 10)"), "0");
    CHECK_STR(run("pi()"), "3.141593");

    // Random returns a value in [0, 1).
    const scheda::string r = run("random(42)");
    const double rd = std::strtod(r.c_str(), nullptr);
    CHECK(rd >= 0.0 && rd < 1.0);

    return suite_summary("test_math_builtins");
}

int test_string_builtins()
{
    CHECK_STR(run("len(\"hello\")"), "5");
    CHECK_STR(run("upper(\"aBc\")"), "ABC");
    CHECK_STR(run("lower(\"AbC\")"), "abc");
    CHECK_STR(run("trim(\"  a b  \")"), "a b");
    CHECK_STR(run("ltrim(\"  a  \")"), "a  ");
    CHECK_STR(run("rtrim(\"  a  \")"), "  a");
    CHECK_STR(run("substr(\"abcdef\", 2, 3)"), "bcd");
    CHECK_STR(run("substr(\"abcdef\", 4)"), "def");
    CHECK_STR(run("substr(\"abc\", 9)"), "");
    CHECK_STR(run("replace(\"a-b-a\", \"a\", \"x\")"), "x-b-x");
    CHECK_STR(run("repeat(\"ab\", 3)"), "ababab");
    CHECK_STR(run("concat(\"a\", 1, \"b\")"), "a1b");
    CHECK_STR(run("padLeft(\"7\", 4, \"0\")"), "0007");
    CHECK_STR(run("padRight(\"x\", 3, \".\")"), "x..");
    CHECK_STR(run("padLeft(\"abc\", 2)"), "abc");
    CHECK_STR(run("contains(\"hello\", \"ell\")"), "1");
    CHECK_STR(run("contains(\"hello\", \"zz\")"), "0");
    CHECK_STR(run("startsWith(\"hello\", \"he\")"), "1");
    CHECK_STR(run("endsWith(\"hello\", \"lo\")"), "1");
    CHECK_STR(run("indexOf(\"hello\", \"l\")"), "3");
    CHECK_STR(run("indexOf(\"hello\", \"z\")"), "0");
    CHECK_STR(run("lastIndexOf(\"hello\", \"l\")"), "4");
    CHECK_STR(run("split(\"a,b,c\", \",\", 2)"), "b");
    CHECK_STR(run("split(\"a,b,c\", \",\", 9)"), "");
    CHECK_STR(run("toNumber(\"3.5\") + 1"), "4.5");
    CHECK_STR(run("toString(3.5)"), "3.5");
    CHECK_STR(run("formatNumber(1234567.891, 2)"), "1,234,567.89");
    CHECK_STR(run("formatNumber(-1234.5, 0)"), "-1,235");
    CHECK_STR(run("formatNumber(42)"), "42");

    return suite_summary("test_string_builtins");
}

int test_date_builtins()
{
    // now()/today() carry the canonical shapes.
    CHECK(run("len(today())") == "10");
    CHECK(run("len(now())") == "19");
    CHECK_STR(run("year(\"2026-12-14\")"), "2026");
    CHECK_STR(run("month(\"2026-12-14\")"), "12");
    CHECK_STR(run("day(\"2026-12-14\")"), "14");
    CHECK_STR(run("hour(\"2026-12-14 08:30:45\")"), "8");
    CHECK_STR(run("minute(\"2026-12-14 08:30:45\")"), "30");
    CHECK_STR(run("second(\"2026-12-14 08:30:45\")"), "45");
    // 2026-12-14 is a Monday.
    CHECK_STR(run("weekday(\"2026-12-14\")"), "1");
    CHECK_STR(run("weekday(\"2026-12-13\")"), "7");
    CHECK_STR(run("dayOfYear(\"2026-01-31\")"), "31");
    CHECK_STR(run("quarter(\"2026-12-14\")"), "4");
    CHECK_STR(run("daysInMonth(2026, 2)"), "28");
    CHECK_STR(run("daysInMonth(2024, 2)"), "29");
    CHECK_STR(run("isLeapYear(2024)"), "1");
    CHECK_STR(run("isLeapYear(2026)"), "0");
    CHECK_STR(run("dayName(\"2026-12-14\")"), "Monday");
    CHECK_STR(run("dayName(\"2026-12-14\", \"zh\")"), "星期一");
    CHECK_STR(run("monthName(\"2026-12-14\")"), "December");
    CHECK_STR(run("monthName(\"2026-12-14\", \"zh\")"), "十二月");

    // dateAdd across month/year boundaries (mktime normalisation).
    CHECK_STR(run("dateAdd(\"2026-01-31\", 1, \"month\")"), "2026-03-03");
    CHECK_STR(run("dateAdd(\"2026-12-31\", 1, \"day\")"), "2027-01-01");
    CHECK_STR(run("dateAdd(\"2026-01-01\", -1, \"day\")"), "2025-12-31");
    CHECK_STR(run("dateAdd(\"2026-03-01 00:30:00\", 90, \"minute\")"),
               "2026-03-01 02:00:00");

    CHECK_STR(run("dateDiff(\"2026-01-01\", \"2027-01-01\", \"year\")"), "1");
    CHECK_STR(run("dateDiff(\"2026-01-01\", \"2026-03-01\", \"month\")"), "2");
    CHECK_STR(run("dateDiff(\"2026-01-01\", \"2026-01-03\", \"day\")"), "2");
    CHECK_STR(run("dateDiff(\"2026-01-01 00:00:00\", \"2026-01-01 02:00:00\","
                  " \"hour\")"), "2");

    CHECK_STR(run("formatDate(\"2026-12-14\", \"yyyy年MM月dd日\")"),
              "2026年12月14日");
    CHECK_STR(run("formatDate(\"2026-01-05\", \"yy/M/d\")"), "26/1/5");
    CHECK_STR(run("formatDate(\"2026-12-14 08:05:09\", \"HH:mm:ss\")"),
              "08:05:09");

    // parseDate returns epoch seconds; date() round-trips the date part.
    CHECK(run("parseDate(\"2026-12-14\")") != "0");
    CHECK_STR(run("date(\"2026-12-14 08:00:00\")"), "2026-12-14");

    // Age with and without the birthday having passed this year.
    CHECK_STR(run("age(\"1990-06-15\", \"2026-12-14\")"), "36");
    CHECK_STR(run("age(\"1990-12-20\", \"2026-12-14\")"), "35");
    CHECK_STR(run("age(\"2090-01-01\", \"2026-12-14\")"), "0");

    return suite_summary("test_date_builtins");
}

int test_logic_builtins()
{
    CHECK_STR(run("iif(1, \"yes\", \"no\")"), "yes");
    CHECK_STR(run("iif(0, \"yes\", \"no\")"), "no");
    CHECK_STR(run("isNull(\"\")"), "1");
    CHECK_STR(run("isNull(\"x\")"), "0");
    CHECK_STR(run("nvl(\"\", \"fallback\")"), "fallback");
    CHECK_STR(run("nvl(\"keep\", \"fallback\")"), "keep");
    CHECK_STR(run("coalesce(\"\", \"\", \"third\")"), "third");
    CHECK_STR(run("choose(2, \"a\", \"b\", \"c\")"), "b");
    CHECK_STR(run("choose(9, \"a\", \"b\")"), "");
    CHECK_STR(run("between(5, 1, 10)"), "1");
    CHECK_STR(run("between(15, 1, 10)"), "0");
    CHECK_STR(run("inList(\"b\", \"a\", \"b\", \"c\")"), "1");
    CHECK_STR(run("inList(\"z\", \"a\", \"b\")"), "0");
    CHECK_STR(run("isnum(\"3.5\")"), "1");
    CHECK_STR(run("isnum(\"abc\")"), "0");
    CHECK_STR(run("isblank(\"   \")"), "1");
    CHECK_STR(run("isblank(\" x \")"), "0");

    return suite_summary("test_logic_builtins");
}

int test_builtin_errors()
{
    scheda::string error;

    // Bad argument count is reported, not silently tolerated.
    run("round(1, 2, 3)", &error);
    CHECK(error.find("bad argument count") != scheda::string::npos);

    // Unparseable dates name the offending value.
    run("date(\"not-a-date\")", &error);
    CHECK(error.find("cannot parse") != scheda::string::npos);

    run("dateAdd(\"2026-01-01\", 1, \"century\")", &error);
    CHECK(error.find("unknown unit") != scheda::string::npos);

    // A user function may not shadow a built-in.
    CHECK(!run_ok("function round(x) { return x } round(2)"));

    // Built-ins work even without a user-function table: the call path
    // resolves the registry before consulting user functions.
    std::map<scheda::string, scheda::string> vars;
    scheda::string value;
    scheda::string error2;
    CHECK(scheda::eval_script("abs(-2)", &vars, value, error2, nullptr));
    CHECK_STR(value, "2");

    return suite_summary("test_builtin_errors");
}

} // namespace

int main()
{
    int fails = 0;
    fails += test_math_builtins();
    fails += test_string_builtins();
    fails += test_date_builtins();
    fails += test_logic_builtins();
    fails += test_builtin_errors();
    printf("test_expr_builtins: %d failed\n", fails);
    return fails != 0 ? 1 : 0;
}
